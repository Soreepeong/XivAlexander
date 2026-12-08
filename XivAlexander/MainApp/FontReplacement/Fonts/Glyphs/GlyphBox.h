#pragma once

#include "MainApp/FontReplacement/FontStructs.h"
#include "MainApp/FontReplacement/Fonts/Records/RasterGlyph.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Fits a RasterGlyph into GameGlyph's non-negative left bearing, line-high box, and byte-sized fields.
	struct GlyphBox {
		int Left;
		int Top;
		int Width;
		int Height;
		int InkTop;
		int OffsetX;

		[[nodiscard]] bool HasBox() const { return Width != 0; }
		[[nodiscard]] static int InkLeftOfPen(const RasterGlyph& r) { return r.Width > 0 && r.Left < 0 ? -r.Left : 0; }
		[[nodiscard]] static GlyphBox Fit(const RasterGlyph& r, int ascent, int lineHeight);

		void WriteTo(GameGlyph* glyph) const;
	};
}
