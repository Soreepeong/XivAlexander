#pragma once

#include "MainApp/FontReplacement/Presets.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct FontSettings {
		Presets::Fonts Preset;
		bool SystemFallback = true;
	};
}
