#pragma once

#include "MainApp/FontReplacement/Fonts/Hooks/UiScaleWrapMeasurer.h"
#include "MainApp/FontReplacement/FontStructs.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class GlyphAtlasPlacer;
	class ReplacementFontTable;
	class ReplacementFont;
	class FrameState;
	class ShapedRunCache;
	class GlyphFactory;
	class GlyphStore;
	class LayoutContext;
	class SizedFont;
	class SizedFontRegistry;

	class ReplacementGlyphLookup {
	public:
		using GameGlyphFunction = std::function<GameGlyph*(GameFontSet* set, uint32_t utf8Value, GameFont* font)>;

	private:
		SizedFontRegistry& m_sized;
		ShapedRunCache& m_layout;
		GlyphFactory& m_factory;
		GlyphAtlasPlacer& m_placer;
		GlyphStore& m_store;
		const FrameState& m_state;
		LayoutContext& m_context;
		GameGlyphFunction m_gameGlyph;
		UiScaleWrapMeasurer m_wrap;

	public:
		ReplacementGlyphLookup(
			SizedFontRegistry& sized, ShapedRunCache& layout, GlyphFactory& factory, GlyphAtlasPlacer& placer, GlyphStore& store, const FrameState& state,
			LayoutContext& context, GameGlyphFunction gameGlyph);

		GameGlyph* Get(GameFontSet* set, uint32_t utf8Value, ReplacementFont& info);

		// Looks up utf8Value in font (shaping the active run first when shape is set).
		GameGlyph* GetCopyGlyph(GameFontSet* set, uint32_t utf8Value, ReplacementFont& info, SizedFont& font, bool shape);

	private:
		GameGlyph* WithPixels(GameGlyph* glyph);
		GameGlyph* MakeGlyph(GameFontSet* set, uint32_t utf8Value, ReplacementFont& info, SizedFont& font);
		SizedFont* GetDrawnSized(ReplacementFont& info);

		// Returns a copy-owned fallback glyph so the caller never falls back to raw game-map texture indices.
		GameGlyph* GetMissingGlyph(GameFontSet* set, uint32_t utf8Value, ReplacementFont& info, SizedFont& drawn);
	};
}
