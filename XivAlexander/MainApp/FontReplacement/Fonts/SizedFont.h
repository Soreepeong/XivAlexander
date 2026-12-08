#pragma once

#include "MainApp/FontReplacement/FontStructs.h"
#include "MainApp/FontReplacement/Fonts/Records/GlyphPick.h"
#include "MainApp/FontReplacement/Utilities/AgedMap.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class GlyphAtlas;
	class LoadedFont;

	// Shared per-size font state across a family's copies (bold variants reuse upright line metrics).
	class SizedFont {
		const std::shared_ptr<GlyphAtlas> m_atlas;

	public:
		LoadedFont* const Font;
		GlyphAtlas* const Atlas;
		GameFont* const Game;
		const float Px;
		const int Ascent;
		const int LineHeight;
		const bool Bold;

		// Candidates ordered largest first (single entry on an exact size match).
		const std::vector<std::pair<LoadedFont*, GameFont*>> Fonts;

		// Per-codepoint glyph cache swept against SizedFontRegistry's shared capacity.
		AgedMap<uint32_t, GameGlyph*> Glyphs;

		std::unordered_map<char32_t, GlyphPick> Picks;

		SizedFont(
			LoadedFont* font, float px, int ascent, int lineHeight, GameFont* game, std::shared_ptr<GlyphAtlas> atlas,
			std::vector<std::pair<LoadedFont*, GameFont*>> fonts, bool bold, const FrameState& state);
		SizedFont(const SizedFont&) = delete;
		SizedFont& operator=(const SizedFont&) = delete;

		// Picks the largest candidate with a non-game element for grapheme, falling back to a game element.
		GlyphPick Pick(std::span<const char32_t> grapheme);
	};
}
