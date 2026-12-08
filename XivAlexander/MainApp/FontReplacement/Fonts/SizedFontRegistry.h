#pragma once

#include "MainApp/FontReplacement/Fonts/LoadedFontSet.h"
#include "MainApp/FontReplacement/Fonts/SizedFont.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FamilyAtlases;
	class GlyphStore;

	class SizedFontRegistry {
		static constexpr size_t GlyphCapacity = 16384;

		std::unique_ptr<LoadedFontSet> m_fonts;
		FamilyAtlases& m_atlases;
		GlyphStore& m_store;
		const FrameState& m_state;
		std::map<std::tuple<LoadedFont*, int, std::string, bool>, std::shared_ptr<SizedFont>> m_sizedFonts;
		size_t m_sweepAt = GlyphCapacity;

		// Memoizes family resolution per request, which wrapping queries per character.
		std::map<std::tuple<GameFont*, int, bool>, std::shared_ptr<SizedFont>> m_byRequest;

	public:
		SizedFontRegistry(std::unique_ptr<LoadedFontSet> fonts, FamilyAtlases& atlases, GlyphStore& store, const FrameState& state);
		SizedFontRegistry(const SizedFontRegistry&) = delete;
		SizedFontRegistry& operator=(const SizedFontRegistry&) = delete;

		[[nodiscard]] LoadedFontSet& Fonts() const { return *m_fonts; }
		[[nodiscard]] auto All() const { return m_sizedFonts | std::views::values | std::views::transform([](const auto& s) { return s.get(); }); }

		// Inexact family sizes pick per codepoint from the largest face with a non-game element.
		const std::shared_ptr<SizedFont>& Get(GameFont* original, int halfPx, bool bold);

		void Sweep();
		void ReleaseAllGlyphs();
		void Clear();
		void SwapFonts(std::unique_ptr<LoadedFontSet> fonts);

	private:
		[[nodiscard]] size_t CountGlyphs() const;
	};
}
