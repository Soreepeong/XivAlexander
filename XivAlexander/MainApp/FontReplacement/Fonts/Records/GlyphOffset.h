#pragma once

#include <dwrite.h>

#include "MainApp/FontReplacement/Utilities/Misc.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Laid out as DWRITE_GLYPH_OFFSET.
	struct GlyphOffset {
		float Advance = 0;
		float Ascender = 0;

		std::strong_ordering operator<=>(const GlyphOffset& r) const noexcept {
			if (const auto c = CompareFloat(Advance, r.Advance); c != 0)
				return c;
			return CompareFloat(Ascender, r.Ascender);
		}

		bool operator==(const GlyphOffset& r) const noexcept { return *this <=> r == 0; }
	};

	static_assert(sizeof(GlyphOffset) == sizeof(DWRITE_GLYPH_OFFSET));
}
