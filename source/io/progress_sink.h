//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RME_IO_PROGRESS_SINK_H_
#define RME_IO_PROGRESS_SINK_H_

#include <cstdio>
#include <string>
#include <string_view>

namespace io {

// Minimal progress surface for the map I/O. The editor adapts this to
// LoadingManager; the CLI prints to stderr. Keeping it here is what lets the
// sector tool link without wxWidgets or g_gui.
class ProgressSink {
public:
	virtual ~ProgressSink() = default;

	virtual void SetText(std::string_view text) {
		(void)text;
	}
	virtual void SetPercent(int percent) {
		(void)percent;
	}
	[[nodiscard]] virtual bool Cancelled() {
		return false;
	}
};

class NullProgressSink final : public ProgressSink { };

class ConsoleProgressSink final : public ProgressSink {
public:
	void SetText(std::string_view text) override {
		if (text == last_text_) {
			return;
		}
		last_text_ = text;
		std::fprintf(stderr, "%s\n", std::string(text).c_str());
		std::fflush(stderr);
	}

	void SetPercent(int percent) override {
		percent = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
		if (percent / 10 == last_decile_) {
			return;
		}
		last_decile_ = percent / 10;
		std::fprintf(stderr, "%3d%%\n", percent);
		std::fflush(stderr);
	}

private:
	std::string last_text_;
	int last_decile_ = -1;
};

} // namespace io

#endif // RME_IO_PROGRESS_SINK_H_
