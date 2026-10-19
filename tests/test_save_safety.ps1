# Save-safety integration test (SPEC V1/V2/V10, T5/T6/T11).
#
# Drives the real editor against a throwaway copy of a reference map:
#   kill    - kill the process mid-write, then restart and assert the previous
#             generation still loads, keeps its SHA256, and the staged *.tmp is
#             gone after the startup recovery.
#   cancel  - cancel through the progress dialog; assert the dialog closes
#             within 250 ms, the canonical file is untouched and no *.tmp / ~
#             remains.
#   success - save to completion; assert no *.tmp / ~ remains and the map
#             reloads.
#
# The user's map directory is never written: everything happens under %TEMP%.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests/test_save_safety.ps1 -Mode kill
#   ... -Mode cancel -BuildDir build-vs2022\Release -MapSource C:\maps\world.otbm
param(
	[ValidateSet('kill', 'cancel', 'success', 'readonly')]
	[string]$Mode = 'kill',
	[string]$BuildDir = (Join-Path $PSScriptRoot '..\build-vs2022\Release'),
	[string]$MapSource = (Join-Path $env:TEMP 'opencode\mapref\world.otbm'),
	[string]$ExeName = 'rme.exe',
	[double]$KillAfterSeconds = 2.5,
	[switch]$KeepWorkDir
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class SaveSafety {
  public delegate bool EP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EP cb, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EP cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder t, int m);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder c, int m);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  public static string Txt(IntPtr h){ var t = new StringBuilder(512); GetWindowText(h, t, 512); return t.ToString(); }
  public static string Cls(IntPtr h){ var c = new StringBuilder(128); GetClassName(h, c, 128); return c.ToString(); }
  public static IntPtr ByTitle(uint pid, string frag){
    IntPtr found = IntPtr.Zero;
    EnumWindows((h,l) => {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && IsWindowVisible(h) && Txt(h).Contains(frag)) found = h;
      return true;
    }, IntPtr.Zero);
    return found;
  }
  public static int Dismiss(uint pid){
    int clicks = 0;
    EnumWindows((h,l) => {
      uint p; GetWindowThreadProcessId(h, out p);
      if (p != pid || !IsWindowVisible(h) || Cls(h) != "#32770") return true;
      IntPtr pick = IntPtr.Zero;
      EnumChildWindows(h, (b,l2) => {
        if (!Cls(b).Contains("Button") || !IsWindowVisible(b) || !IsWindowEnabled(b)) return true;
        string s = Txt(b);
        if (s == "No" || s == "&No") { pick = b; return false; }
        if (pick == IntPtr.Zero && (s == "OK" || s == "&OK")) pick = b;
        return true;
      }, IntPtr.Zero);
      if (pick != IntPtr.Zero) { PostMessage(pick, 0x00F5, IntPtr.Zero, IntPtr.Zero); clicks++; }
      return true;
    }, IntPtr.Zero);
    return clicks;
  }
  public static bool ClickButton(IntPtr parent, string text){
    IntPtr pick = IntPtr.Zero;
    EnumChildWindows(parent, (b,l) => {
      if (Cls(b).Contains("Button") && Txt(b) == text) { pick = b; return false; }
      return true;
    }, IntPtr.Zero);
    if (pick == IntPtr.Zero) return false;
    PostMessage(pick, 0x00F5, IntPtr.Zero, IntPtr.Zero);
    return true;
  }
}
"@

function Wait-MainWindow([System.Diagnostics.Process]$Process, [int]$TimeoutSeconds = 120) {
	$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
	while ((Get-Date) -lt $deadline) {
		$main = [SaveSafety]::ByTitle([uint32]$Process.Id, 'Map Editor')
		if ($main -ne [IntPtr]::Zero) { return $main }
		[void][SaveSafety]::Dismiss([uint32]$Process.Id)
		Start-Sleep -Milliseconds 200
	}
	return [IntPtr]::Zero
}

function Wait-Loaded([System.Diagnostics.Process]$Process, [string]$NameFragment, [IntPtr]$Main) {
	$deadline = (Get-Date).AddSeconds(180)
	while ((Get-Date) -lt $deadline) {
		[void][SaveSafety]::Dismiss([uint32]$Process.Id)
		if ([SaveSafety]::Txt($Main) -match [regex]::Escape($NameFragment)) { return $true }
		Start-Sleep -Milliseconds 200
	}
	return $false
}

function Start-Editor([string]$MapPath) {
	return Start-Process (Join-Path $BuildDir $ExeName) -WorkingDirectory $BuildDir -ArgumentList "`"$MapPath`"" -PassThru
}

function Stop-Editor([System.Diagnostics.Process]$Process) {
	if ($Process -and -not $Process.HasExited) {
		Stop-Process -Id $Process.Id -Force -ErrorAction SilentlyContinue
	}
}

function Assert([bool]$Condition, [string]$Message) {
	if (-not $Condition) { throw "FAIL: $Message" }
	Write-Output "PASS: $Message"
}

# --- prepare an isolated copy ------------------------------------------------
$sourceDir = Split-Path -Parent $MapSource
$mapName = Split-Path -Leaf $MapSource
$mapBase = [IO.Path]::GetFileNameWithoutExtension($mapName)
$workRoot = Join-Path $env:TEMP ("rme-save-safety-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force $workRoot | Out-Null
Copy-Item $MapSource (Join-Path $workRoot $mapName) -Force
Get-ChildItem $sourceDir -File -Filter "$mapBase-*" | Copy-Item -Destination $workRoot -Force
$map = Join-Path $workRoot $mapName

Write-Output "MODE=$Mode"
Write-Output "MAP=$map"
Write-Output "EXE=$(Join-Path $BuildDir $ExeName)"

$before = (Get-FileHash -Algorithm SHA256 $map).Hash
Write-Output "BEFORE_SHA=$before"

$process = Start-Editor $map
try {
	$main = Wait-MainWindow $process
	Assert ($main -ne [IntPtr]::Zero) 'main window found'
	Assert (Wait-Loaded $process $mapBase $main) 'map loaded'

	if ($Mode -eq 'readonly') {
		Set-ItemProperty -Path $map -Name IsReadOnly -Value $true
	}

	[void][SaveSafety]::PostMessage($main, 0x0111, [IntPtr]6003, [IntPtr]::Zero)
	$saving = [IntPtr]::Zero
	$deadline = (Get-Date).AddSeconds(20)
	while ((Get-Date) -lt $deadline) {
		$saving = [SaveSafety]::ByTitle([uint32]$process.Id, 'Saving')
		if ($saving -ne [IntPtr]::Zero) { break }
		Start-Sleep -Milliseconds 20
	}
	Assert ($saving -ne [IntPtr]::Zero) 'save progress dialog appeared'

	if ($Mode -eq 'kill') {
		Start-Sleep -Seconds $KillAfterSeconds
		$tmpDuring = @(Get-ChildItem $workRoot -Filter '*.tmp')
		Assert ($tmpDuring.Count -gt 0) 'staged *.tmp exists before the kill'
		Stop-Editor $process
		Start-Sleep -Milliseconds 500
		Assert ((Get-FileHash -Algorithm SHA256 $map).Hash -eq $before) 'canonical map unchanged after the kill'

		# Restarting must remove the staged file and keep the map loadable.
		$process = Start-Editor $map
		$main = Wait-MainWindow $process
		Assert ($main -ne [IntPtr]::Zero) 'restart: main window found'
		Assert (Wait-Loaded $process $mapBase $main) 'restart: previous map loads'
		Start-Sleep -Seconds 1
		Assert (@(Get-ChildItem $workRoot -Filter '*.tmp').Count -eq 0) 'restart: no orphan *.tmp'
		Assert ((Get-FileHash -Algorithm SHA256 $map).Hash -eq $before) 'restart: canonical SHA256 unchanged'
	} elseif ($Mode -eq 'cancel') {
		$watch = [System.Diagnostics.Stopwatch]::StartNew()
		$clicked = [SaveSafety]::ClickButton($saving, 'Cancel')
		if (-not $clicked) { $clicked = [SaveSafety]::ClickButton($saving, '&Cancel') }
		Assert $clicked 'cancel button clicked'
		$deadline = (Get-Date).AddSeconds(10)
		while ((Get-Date) -lt $deadline -and [SaveSafety]::ByTitle([uint32]$process.Id, 'Saving') -ne [IntPtr]::Zero) {
			Start-Sleep -Milliseconds 10
		}
		$acknowledged = $watch.ElapsedMilliseconds
		Assert ([SaveSafety]::ByTitle([uint32]$process.Id, 'Saving') -eq [IntPtr]::Zero) 'cancel acknowledged (dialog closed)'
		Assert ($acknowledged -le 250) "cancel acknowledged in $acknowledged ms (<= 250 ms)"
		Start-Sleep -Milliseconds 500
		Assert ((Get-FileHash -Algorithm SHA256 $map).Hash -eq $before) 'cancel: canonical map unchanged'
		Assert (@(Get-ChildItem $workRoot -Filter '*.tmp').Count -eq 0) 'cancel: no *.tmp'
		Assert (@(Get-ChildItem $workRoot -Filter '*~').Count -eq 0) 'cancel: no "~" backup'
	} elseif ($Mode -eq 'success') {
		$deadline = (Get-Date).AddSeconds(300)
		while ((Get-Date) -lt $deadline) {
			[void][SaveSafety]::Dismiss([uint32]$process.Id)
			if ([SaveSafety]::ByTitle([uint32]$process.Id, 'Saving') -eq [IntPtr]::Zero) { break }
			Start-Sleep -Milliseconds 100
		}
		Start-Sleep -Milliseconds 500
		Assert (@(Get-ChildItem $workRoot -Filter '*.tmp').Count -eq 0) 'success: no *.tmp'
		Assert (@(Get-ChildItem $workRoot -Filter '*~').Count -eq 0) 'success: no "~" backup'
		Stop-Editor $process
		$process = Start-Editor $map
		$main = Wait-MainWindow $process
		Assert ($main -ne [IntPtr]::Zero) 'reload: main window found'
		Assert (Wait-Loaded $process $mapBase $main) 'reload: saved map loads'
	} else {
		# The target is read-only, so the atomic replace must fail. The path is
		# reported, the canonical file stays as it was and the staged file is
		# removed instead of being left behind.
		$failed = [IntPtr]::Zero
		$deadline = (Get-Date).AddSeconds(60)
		while ((Get-Date) -lt $deadline) {
			$failed = [SaveSafety]::ByTitle([uint32]$process.Id, 'Save failed')
			if ($failed -ne [IntPtr]::Zero) { break }
			Start-Sleep -Milliseconds 100
		}
		Assert ($failed -ne [IntPtr]::Zero) 'replacement failure reported'
		Assert ((Get-FileHash -Algorithm SHA256 $map).Hash -eq $before) 'failure: canonical map unchanged'
		Assert (@(Get-ChildItem $workRoot -Filter '*.tmp').Count -eq 0) 'failure: no *.tmp'
		Assert (@(Get-ChildItem $workRoot -Filter '*~').Count -eq 0) 'failure: no "~" backup'
		[void][SaveSafety]::ClickButton($failed, 'OK')
	}
} finally {
	Stop-Editor $process
	if ($Mode -eq 'readonly') {
		Set-ItemProperty -Path $map -Name IsReadOnly -Value $false -ErrorAction SilentlyContinue
	}
	if (-not $KeepWorkDir) {
		Remove-Item $workRoot -Recurse -Force -ErrorAction SilentlyContinue
	}
}

Write-Output "RESULT=PASS"
