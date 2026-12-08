#pragma once

#include "MainApp/FontReplacement/FontStructs.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class ReplacementFont;
	class ShapedRunCache;
	class ReplacementGlyphLookup;
	class GlyphStore;
	class LayoutContext;
	class SizedFont;
	class SizedFontRegistry;

	// Measures wrapped text across all High Resolution UI scales and uses each character's widest advance.
	class UiScaleWrapMeasurer {
		static constexpr float Scales[]{1.f, 1.5f, 2.f, 3.f};

		SizedFontRegistry& m_sized;
		ShapedRunCache& m_layout;
		GlyphStore& m_store;
		LayoutContext& m_context;

	public:
		static constexpr float LargestScale = Scales[std::size(Scales) - 1];

		UiScaleWrapMeasurer(SizedFontRegistry& sized, ShapedRunCache& layout, GlyphStore& store, LayoutContext& context)
			: m_sized(sized)
			, m_layout(layout)
			, m_store(store)
			, m_context(context) {}

		GameGlyph* GetRunGlyph(GameFontSet* set, uint32_t utf8Value, ReplacementFont& info, SizedFont* drawn);

		// Returns a spacer widened to the maximum scaled advance of utf8Value across UI scales.
		GameGlyph* Widen(ReplacementGlyphLookup& lookup, GameFontSet* set, uint32_t utf8Value, ReplacementFont& info, SizedFont* drawn, GameGlyph* glyph);

	private:
		std::span<SizedFont* const> GetSizes(GameFontSet* set, ReplacementFont& info, SizedFont* drawn);
	};
}
