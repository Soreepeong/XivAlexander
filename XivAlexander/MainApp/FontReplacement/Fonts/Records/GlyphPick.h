#pragma once

#include "MainApp/FontReplacement/FontStructs.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class LoadedFont;
	class LoadedFontElement;

	struct GlyphPick {
		LoadedFont* Font = nullptr;
		GameFont* Game = nullptr;
		LoadedFontElement* Element = nullptr;

		bool operator==(const GlyphPick&) const = default;
	};
}
