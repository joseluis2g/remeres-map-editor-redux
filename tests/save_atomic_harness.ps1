# End-to-end checks for the atomic OTBM save (SPEC T5/T6/T11/T12).
#
# Runs the real editor against a throw-away copy of the reference map and
# asserts the canonical file survives success, cancel, kill and backup paths.
# Never point -ReferenceDir at the user's live map directory (C8).
#
# Requires the redux-harness Win32 helpers (RmeAuto.ps1). Run from a machine
# with no other build/harness touching rme.exe: a concurrent `Stop-Process rme`
# invalidates the run.
param(
	[ValidateSet('success', 'cancel', 'kill', 'backup')]
	[string]$Mode = 'success',
	[string]$BuildDir = (Join-Path $PSScriptRoot '..\build-vs2022\Release'),
	[string]$ReferenceDir = (Join-Path $env:TEMP 'opencode\mapfresh'),
	[string]$RmeAuto = (Join-Path $env:USERPROFILE '.config\opencode\skills\redux-harness\scripts\RmeAuto.ps1'),
	[string]$ExeName = 'rme.exe'
)

$ErrorActionPreference = 'Stop'
. $RmeAuto

$BuildDir = (Resolve-Path $BuildDir).Path
$Exe = Join-Path $BuildDir $ExeName
$RunDir = Join-Path $env:TEMP "opencode\p1-harness-$Mode"
$Config = Join-Path $BuildDir 'config.toml'
$ConfigBackup = "$Config.p1-harness-backup"

function Invoke-Check([bool]$Condition, [string]$Message) {
	if (-not $Condition) {
		throw "FAILED: $Message"
	}
}

function Reset-Run([int]$Retention = 5) {
	if (Test-Path $RunDir) {
		# A just-killed editor may still hold its staged file for a moment.
		for ($attempt = 0; $attempt -lt 50; ++$attempt) {
			try {
				Remove-Item $RunDir -Recurse -Force -ErrorAction Stop
				break
			} catch {
				Start-Sleep -Milliseconds 200
			}
		}
	}
	New-Item -ItemType Directory -Path $RunDir | Out-Null
	Copy-Item (Join-Path $ReferenceDir '*') $RunDir -Recurse
	return (Join-Path $RunDir 'world.otbm')
}

function Set-BackupConfig([bool]$Enabled, [int]$Retention) {
	$text = Get-Content $Config -Raw
	$text = $text -replace 'always_make_backup = (true|false)', "always_make_backup = $($Enabled.ToString().ToLower())"
	$text = $text -replace '(?m)^backup_retention_count\s*=\s*\d+\s*$', "backup_retention_count = $Retention"
	if ($text -notmatch 'backup_retention_count') {
		$text = $text -replace '(?m)^always_make_backup\s*=\s*.+$', "`$0`nbackup_retention_count = $Retention"
	}
	Set-Content $Config $text -NoNewline
}

function Start-Editor([string]$Map) {
	$process = Start-Process $Exe -WorkingDirectory $BuildDir -ArgumentList "`"$Map`"" -PassThru
	$deadline = (Get-Date).AddSeconds(90)
	$main = [IntPtr]::Zero
	while ((Get-Date) -lt $deadline) {
		$window = [Rme]::GetMain([uint32]$process.Id)
		if ($window -ne [IntPtr]::Zero) {
			$main = $window
		}
		if ($window -ne [IntPtr]::Zero -and [Rme]::Txt($window) -match '\.otbm') {
			break
		}
		[void][Rme]::Dismiss([uint32]$process.Id)
		Start-Sleep -Milliseconds 250
	}
	Invoke-Check ($main -ne [IntPtr]::Zero) 'the editor did not open the map'
	return @{ Process = $process; Main = $main }
}

function Start-Save([hashtable]$Editor, [string]$Map) {
	# A modal load/save dialog swallows WM_COMMAND, so a post issued too early
	# does nothing. Confirm the command was accepted by watching for the OTBM
	# staging file instead of hammering the UI thread with window probes.
	$deadline = (Get-Date).AddSeconds(10)
	while ((Get-Date) -lt $deadline) {
		$busy = ([Rme]::ByTitle([uint32]$Editor.Process.Id, 'Loading') -ne [IntPtr]::Zero) -or
			([Rme]::ByTitle([uint32]$Editor.Process.Id, 'Saving') -ne [IntPtr]::Zero)
		if (-not $busy -and [Rme]::IsWindowEnabled($Editor.Main)) {
			break
		}
		[void][Rme]::Dismiss([uint32]$Editor.Process.Id)
		Start-Sleep -Milliseconds 200
	}

	for ($attempt = 1; $attempt -le 3; ++$attempt) {
		[void][Rme]::PostMessage($Editor.Main, 0x0111, [IntPtr]6003, [IntPtr]::Zero)
		$deadline = (Get-Date).AddSeconds(8)
		while ((Get-Date) -lt $deadline) {
			if (Test-Path "$Map.tmp") {
				return
			}
			if ([Rme]::ByTitle([uint32]$Editor.Process.Id, 'Save failed') -ne [IntPtr]::Zero) {
				throw 'the save failed before staging a file'
			}
			Start-Sleep -Milliseconds 100
		}
	}
	throw 'the Save command was not accepted (no staging file appeared)'
}

function Wait-Save([hashtable]$Editor, [string]$Map, [int]$TimeoutSeconds = 300) {
	# The staged OTBM disappears only after the atomic replace (or discard), so
	# polling the file system avoids injecting window messages into the write.
	$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
	while ((Get-Date) -lt $deadline) {
		if (-not (Get-Process -Id $Editor.Process.Id -ErrorAction SilentlyContinue)) {
			return $false
		}
		if (-not (Test-Path "$Map.tmp")) {
			Start-Sleep -Milliseconds 500
			if ([Rme]::ByTitle([uint32]$Editor.Process.Id, 'Save failed') -ne [IntPtr]::Zero) {
				return $false
			}
			return $true
		}
		Start-Sleep -Milliseconds 200
	}
	return $false
}

function Get-Hash([string]$Path) {
	return (Get-FileHash $Path -Algorithm SHA256).Hash
}

function Find-Staged {
	return @(Get-ChildItem $RunDir -Filter '*.tmp' -ErrorAction SilentlyContinue)
}

function Find-Rollback {
	return @(Get-ChildItem $RunDir -Filter '*~' -ErrorAction SilentlyContinue)
}

function Assert-NoLeftovers([string]$Context) {
	Invoke-Check ((Find-Staged).Count -eq 0) "$Context left a *.tmp"
	Invoke-Check ((Find-Rollback).Count -eq 0) "$Context left a '~' rollback file"
}

if (Test-Path $ConfigBackup) {
	Remove-Item $ConfigBackup -Force
}

try {
	switch ($Mode) {
		'success' {
			$map = Reset-Run
			$editor = Start-Editor $map
			Start-Save $editor $map
			Invoke-Check (Wait-Save $editor $map) 'the save did not finish'
			Start-Sleep -Seconds 1
			Assert-NoLeftovers 'successful save'
			Invoke-Check ((Get-Item $map).Length -gt 0) 'the canonical map is empty'
			Stop-Process -Id $editor.Process.Id -Force
			"PASS success: canonical map written, no staging leftovers"
		}
		'cancel' {
			$map = Reset-Run
			$before = Get-Hash $map
			$editor = Start-Editor $map
			Start-Save $editor $map
			Start-Sleep -Seconds 2
			$dialog = [Rme]::ByTitle([uint32]$editor.Process.Id, 'Saving')
			Invoke-Check ($dialog -ne [IntPtr]::Zero) 'the Saving dialog never appeared'
			Start-Sleep -Seconds 2
			$clicked = [Rme]::ClickButton($dialog, 'Cancel')
			Invoke-Check ($clicked -eq 'ok') 'the Cancel button was not found'
			$cancelClock = Get-Date
			$deadline = (Get-Date).AddSeconds(10)
			while ((Get-Date) -lt $deadline) {
				if ([Rme]::ByTitle([uint32]$editor.Process.Id, 'Saving') -eq [IntPtr]::Zero) {
					break
				}
				Start-Sleep -Milliseconds 20
			}
			$latency = ((Get-Date) - $cancelClock).TotalMilliseconds
			Invoke-Check ($latency -le 250) "cancel acknowledgement took $([math]::Round($latency)) ms (> 250 ms)"
			Start-Sleep -Seconds 1
			Invoke-Check ((Get-Hash $map) -eq $before) 'cancel changed the canonical map'
			Assert-NoLeftovers 'cancelled save'
			Stop-Process -Id $editor.Process.Id -Force
			"PASS cancel: canonical unchanged, no leftovers, $([math]::Round($latency)) ms"
		}
		'kill' {
			$map = Reset-Run
			$before = Get-Hash $map
			$editor = Start-Editor $map
			Start-Save $editor $map
			Start-Sleep -Seconds 2
			$dialog = [Rme]::ByTitle([uint32]$editor.Process.Id, 'Saving')
			Invoke-Check ($dialog -ne [IntPtr]::Zero) 'the Saving dialog never appeared'
			Start-Sleep -Seconds 2
			Stop-Process -Id $editor.Process.Id -Force
			Start-Sleep -Milliseconds 500
			Invoke-Check ((Get-Hash $map) -eq $before) 'kill changed the canonical map'
			Invoke-Check ((Find-Staged).Count -gt 0) 'the kill did not happen mid-write (no *.tmp)'

			# A restart consumes the staged-file marker and removes the orphan.
			$editor = Start-Editor $map
			Start-Sleep -Seconds 1
			Invoke-Check ((Find-Staged).Count -eq 0) 'startup recovery left a *.tmp'
			Invoke-Check ((Get-Hash $map) -eq $before) 'recovery changed the canonical map'
			Stop-Process -Id $editor.Process.Id -Force
			"PASS kill: canonical unchanged, staged file recovered on restart"
		}
		'backup' {
			$retention = 2
			Copy-Item $Config $ConfigBackup -Force
			Set-BackupConfig $true $retention
			$map = Reset-Run
			$editor = Start-Editor $map
			for ($i = 1; $i -le ($retention + 1); ++$i) {
				Start-Save $editor $map
				Invoke-Check (Wait-Save $editor $map) "save $i did not finish"
				Start-Sleep -Milliseconds 500
			}
			$backups = @(Get-ChildItem $RunDir -Filter 'world.*.otbm' | Where-Object {
				$_.Name -match '^world\.\d{4}-\d\d-\d\d-\d\d-\d\d-\d\d\.otbm$'
			})
			Invoke-Check ($backups.Count -eq $retention) "retention kept $($backups.Count) backups, expected $retention"
			Assert-NoLeftovers 'backup save'
			Stop-Process -Id $editor.Process.Id -Force
			"PASS backup: $retention timestamped copies kept, oldest pruned"
		}
	}
} finally {
	if (Test-Path $ConfigBackup) {
		Move-Item $ConfigBackup $Config -Force
	}
	if ($editor -and (Get-Process -Id $editor.Process.Id -ErrorAction SilentlyContinue)) {
		Stop-Process -Id $editor.Process.Id -Force
	}
}
