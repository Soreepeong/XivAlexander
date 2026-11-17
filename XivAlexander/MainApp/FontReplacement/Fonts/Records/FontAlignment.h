#pragma once

#include <FontChanger.FixedSizeFont/merged_fixed_size_font.h>

#include "MainApp/FontReplacement/Utilities/Misc.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct FontAlignment {
		int Ascent = 0;
		int LineHeight = 0;
		float RomanBaselineY = 0;
		float IdeographicCenterY = 0;
		FontChanger::FixedSizeFont::vertical_alignment Mode = FontChanger::FixedSizeFont::vertical_alignment::Baseline;

		std::strong_ordering operator<=>(const FontAlignment& r) const noexcept {
			if (const auto c = std::tie(Ascent, LineHeight, Mode) <=> std::tie(r.Ascent, r.LineHeight, r.Mode); c != 0)
				return c;
			if (const auto c = CompareFloat(RomanBaselineY, r.RomanBaselineY); c != 0)
				return c;
			return CompareFloat(IdeographicCenterY, r.IdeographicCenterY);
		}

		bool operator==(const FontAlignment& r) const noexcept { return *this <=> r == 0; }
	};
}
