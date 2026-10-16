#include <iostream>
#include "ingame_preview/ingame_preview_manager.h"
#include "ingame_preview/ingame_preview_window.h"
#include "util/image_manager.h"

#include "app/settings.h"
#include "ui/gui.h"
#include "editor/editor.h"
#include <wx/frame.h>
#include <wx/sizer.h>

IngamePreview::IngamePreviewManager g_preview;

namespace IngamePreview {

	IngamePreviewManager::IngamePreviewManager() {
	}

	IngamePreviewManager::~IngamePreviewManager() {
		Destroy();
	}

	void IngamePreviewManager::Create() {
		if (frame) {
			frame->Show();
			frame->Raise();
			g_settings.setInteger(Config::INGAME_PREVIEW_VISIBLE, 1);
			return;
		}

		// The preview is a standalone top-level window, not a docked pane, so it
		// can be used as a real "play" window next to the editor. Explicit style
		// keeps minimize/maximize/resize available.
		frame = new wxFrame(
			nullptr, wxID_ANY, "In-game Preview", wxDefaultPosition, wxWindow::FromDIP(wxSize(1024, 768), g_gui.root),
			wxDEFAULT_FRAME_STYLE
		);
		frame->SetMinSize(wxWindow::FromDIP(wxSize(640, 480), g_gui.root));

		// Restore the last size (saved as "WxH" in the layout setting).
		const std::string saved = g_settings.getString(Config::INGAME_PREVIEW_LAYOUT);
		const size_t separator = saved.find('x');
		if (separator != std::string::npos) {
			const int width = std::atoi(saved.substr(0, separator).c_str());
			const int height = std::atoi(saved.substr(separator + 1).c_str());
			if (width >= 640 && height >= 480 && width <= 7680 && height <= 4320) {
				frame->SetSize(wxWindow::FromDIP(wxSize(width, height), g_gui.root));
			}
		}

		window = new IngamePreviewWindow(frame);
		auto* sizer = new wxBoxSizer(wxVERTICAL);
		sizer->Add(window, 1, wxEXPAND);
		frame->SetSizer(sizer);
		frame->Layout();

		frame->Bind(wxEVT_CLOSE_WINDOW, &IngamePreviewManager::OnFrameClose, this);
		frame->Bind(wxEVT_DESTROY, &IngamePreviewManager::OnWindowDestroy, this);

		frame->Show();
		frame->Raise();
		g_settings.setInteger(Config::INGAME_PREVIEW_VISIBLE, 1);
	}

	void IngamePreviewManager::Hide() {
		if (frame) {
			SaveSize();
			frame->Hide();
			g_settings.setInteger(Config::INGAME_PREVIEW_VISIBLE, 0);
		}
	}

	void IngamePreviewManager::Destroy() {
		if (!frame) {
			return;
		}
		frame->Unbind(wxEVT_CLOSE_WINDOW, &IngamePreviewManager::OnFrameClose, this);
		frame->Unbind(wxEVT_DESTROY, &IngamePreviewManager::OnWindowDestroy, this);

		wxFrame* to_destroy = frame;
		frame = nullptr;
		window = nullptr;
		to_destroy->Destroy();
	}

	void IngamePreviewManager::OnWindowDestroy(wxWindowDestroyEvent& e) {
		if (e.GetEventObject() == frame) {
			frame = nullptr;
			window = nullptr;
		}
		e.Skip();
	}

	void IngamePreviewManager::OnFrameClose(wxCloseEvent& e) {
		// Keep the frame alive so it can be reopened without rebuilding its GL
		// context; hiding is what "close" means for this auxiliary window.
		if (frame) {
			SaveSize();
			frame->Hide();
		}
		g_settings.setInteger(Config::INGAME_PREVIEW_VISIBLE, 0);
		if (e.CanVeto()) {
			e.Veto();
		}
	}

	void IngamePreviewManager::Update() {
		if (window && IsVisible()) {
			window->UpdateState();
		}
	}

	bool IngamePreviewManager::IsVisible() const {
		return frame && frame->IsShown();
	}

	void IngamePreviewManager::SaveSize() {
		if (!frame || !g_gui.root) {
			return;
		}
		const wxSize size = frame->GetSize();
		const wxSize dip = frame->ToDIP(size);
		g_settings.setString(Config::INGAME_PREVIEW_LAYOUT, std::to_string(dip.x) + "x" + std::to_string(dip.y));
	}

} // namespace IngamePreview
