#pragma once

#include "MainApp/FontReplacement/Fonts/Glyphs/GlyphStore.h"
#include "MainApp/FontReplacement/Game/GameTextureReader.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class ReplacementFontTable;

	// Allocates atlas rects on draw, queues game-texture glyph reads for Present, and recycles full planes.
	class GlyphAtlasPlacer {
		static constexpr uint64_t EvictIntervalMs = 1000;

		GlyphStore& m_store;
		ReplacementFontTable& m_copies;
		std::set<GlyphAtlas*> m_full;
		std::map<GlyphAtlas*, uint64_t> m_lastEviction;
		GameTextureReader m_textures;
		std::vector<GameGlyph*> m_pendingReads;

	public:
		GlyphAtlasPlacer(GlyphStore& store, ReplacementFontTable& copies)
			: m_store(store)
			, m_copies(copies) {}

		GlyphAtlasPlacer(const GlyphAtlasPlacer&) = delete;
		GlyphAtlasPlacer& operator=(const GlyphAtlasPlacer&) = delete;

		// Places or re-places glyph in its atlas (drawing blank until the next Present if the atlas is full).
		GameGlyph* WithPixels(GameGlyph* glyph, uint64_t frame);

		void ReadGameGlyphs();

		// Recycles the least recently drawn plane on full atlases at Present and returns true if any plane was reused.
		bool EvictFull();

		void Clear();
		void ClearAll();

	private:
		[[nodiscard]] static RasterGlyph WithSourcePixels(const RasterGlyph& box, const GameTextureSource& s, std::vector<uint8_t> sourceAlpha);
	};
}
