#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Fonts/Glyphs/GlyphStore.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FrameState;
	class SizedFont;

	// Makes glyphs, whose pixels are placed only once they are drawn. Every glyph returned is held once by the caller, unless it is nullptr.
	class GlyphFactory {
		GlyphStore& m_store;
		const FrameState& m_state;

	public:
		GlyphFactory(GlyphStore& store, const FrameState& state)
			: m_store(store)
			, m_state(state) {}

		[[nodiscard]] static int GetEdgeMargin(const FontReplacementEdgeConfig& edge, float px);

		[[nodiscard]] int GetEdgeMargin(const SizedFont& sized) const;

		// Adds empty margins for a wide edge, as the edge is only drawn within a glyph's box and the pixel around it.
		[[nodiscard]] RasterGlyph Finish(const SizedFont& sized, RasterGlyph r) const;

		// With source, r is blank and its pixels are read from the game's texture once placed.
		GameGlyph* FromRaster(const SizedFont& sized, RasterGlyph r, uint32_t utf8Value, std::optional<GameTextureSource> source = std::nullopt);
		GameGlyph* Spacer(const SizedFont& sized, int advance, uint32_t utf8Value = 0);
		GameGlyph* FromCodepoint(SizedFont& sized, uint32_t utf8Value);

		// Copies the glyph from the largest candidate game font into the atlas so edge texel steps match.
		GameGlyph* GameGlyphOf(const SizedFont& sized, uint32_t utf8Value);

		GameGlyph* Convert(const SizedFont& sized, GameFont* font, const GameGlyph* game, uint32_t utf8Value);

	private:
		// 1 within the half-pixel rounding of copy sizes.
		[[nodiscard]] static float GetGameScale(const SizedFont& sized, GameFont* font);

		GameGlyph* FromGameGlyph(const SizedFont& sized, GameFont* font, const GameGlyph* game, uint32_t utf8Value);
	};
}
