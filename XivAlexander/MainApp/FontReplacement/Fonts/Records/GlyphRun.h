#pragma once

#include "MainApp/FontReplacement/Fonts/Records/GlyphOffset.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct GlyphRun {
		std::span<const uint32_t> GlyphIds;
		std::span<const float> Advances;
		std::span<const GlyphOffset> Offsets;
	};
}
