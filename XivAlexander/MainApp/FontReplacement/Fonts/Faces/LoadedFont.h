#pragma once

#include <FontChanger.Presets/FontsFromSystemFont.h>

#include "MainApp/FontReplacement/Fonts/Faces/LoadedFontElement.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FaceSourceCache;
	class DirectWriteServices;
	class SystemFallbackFonts;
	struct GameFont;

	// Evaluates font elements in merge-mode order (AddNew, AddAll, Replace) with optional system font fallback.
	class LoadedFont {
		DirectWriteServices& m_services;
		std::shared_ptr<const FontChanger::Structs::Font> m_def;
		SystemFallbackFonts& m_fallbackFonts;
		bool m_systemFallback;
		std::shared_ptr<FaceSourceCache> m_sources;
		float m_referenceSize;
		std::vector<std::unique_ptr<LoadedFontElement>> m_elements;
		std::unique_ptr<LoadedFontElement> m_gameElement;

		// First installed outline element, providing the base family for fallback and the shared measuring mode.
		LoadedFontElement* m_primary = nullptr;
		DWRITE_MEASURING_MODE m_measureMode = DWRITE_MEASURING_MODE_NATURAL;

		std::map<std::tuple<std::string, int, int, int, float>, std::unique_ptr<LoadedFontElement>> m_fallbackElements;

		// m_drawnProbe borrows from m_probes and must be destroyed first.
		std::map<std::tuple<std::string, int, int, int>, std::vector<std::unique_ptr<LoadedFontElement>>> m_fittedFallback;
		std::map<std::tuple<std::string, DWRITE_FONT_WEIGHT, DWRITE_FONT_STRETCH, DWRITE_FONT_STYLE>, std::optional<FontChanger::FontsFromSystemFont::FontInfo>> m_probes;
		std::unique_ptr<FontChanger::FontsFromSystemFont::FontProbe> m_drawnProbe;
		std::optional<std::shared_ptr<FontChanger::FixedSizeFont::fixed_size_font>> m_gameProbe;

		std::map<std::pair<GameFont*, char32_t>, LoadedFontElement*> m_elementCache;
		std::map<std::pair<float, GameFont*>, FontAlignment> m_alignments;
		std::optional<size_t> m_ownCodepointCount;

	public:
		LoadedFont(DirectWriteServices& services, std::shared_ptr<const FontChanger::Structs::Font> def, bool systemFallback, SystemFallbackFonts& fallbackFonts, std::shared_ptr<FaceSourceCache> sources);
		LoadedFont(const LoadedFont&) = delete;
		LoadedFont& operator=(const LoadedFont&) = delete;
		~LoadedFont();

		static std::unique_ptr<LoadedFont> CreateGame(DirectWriteServices& services, bool systemFallback, SystemFallbackFonts& fallbackFonts, std::shared_ptr<FaceSourceCache> sources);

		// Precomputes codepoint counts and fallback fitting probes on the loader thread.
		void Prepare();

		void ForgetGameFonts();

		[[nodiscard]] size_t OwnCodepointCount() {
			if (!m_ownCodepointCount)
				m_ownCodepointCount = CountOwnCodepoints();
			return *m_ownCodepointCount;
		}

		[[nodiscard]] LoadedFontElement* TryGetElement(std::span<const char32_t> grapheme, GameFont* game);
		[[nodiscard]] LineMetrics GetLineMetrics(float px, GameFont* game);
		[[nodiscard]] FontAlignment GetAlignment(float px, GameFont* game);
		[[nodiscard]] std::optional<RasterGlyph> TryRasterize(char32_t codepoint, float px, GameFont* game, bool bold);

	private:
		std::shared_ptr<IFaceSource> CreateSource(const FontChanger::Structs::FontElement& def);
		[[nodiscard]] float GetGameSize() const;

		void OpenFittingProbes();

		[[nodiscard]] static LineMetrics GetElementMetrics(const LoadedFontElement& element, float px, GameFont* game);
		[[nodiscard]] static bool Has(const LoadedFontElement& element, std::span<const char32_t> grapheme, GameFont* game);
		[[nodiscard]] size_t CountOwnCodepoints() const;

		LoadedFontElement* FindElement(std::span<const char32_t> grapheme, GameFont* game);
		LoadedFontElement* FindAssigned(std::span<const char32_t> grapheme, GameFont* game);
		LoadedFontElement* GetFallbackElement(std::span<const char32_t> grapheme);
		const std::vector<std::unique_ptr<LoadedFontElement>>& GetFittedFallback(const FontChanger::Structs::LookupStruct& lookup);
		const FontChanger::FontsFromSystemFont::FontInfo* OpenProbe(const FontChanger::Structs::LookupStruct& lookup);
	};
}
