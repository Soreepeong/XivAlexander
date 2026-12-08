#pragma once

#include "MainApp/FontReplacement/Fonts/Faces/IFaceSource.h"
#include "MainApp/FontReplacement/Fonts/Faces/Sources/Outline/ResolvedSystemFont.h"

struct FT_FaceRec_;

namespace FontChanger::FixedSizeFont {
	class fixed_size_font;
}

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class DirectWriteServices;

	// A font's glyphs, shaped by DirectWrite and drawn by DirectWrite or FreeType (xivres directwrite_ and freetype_fixed_size_font).
	class OutlineFaceSource final : public IFaceSource {
		class TextFont;

		DirectWriteServices& m_services;
		FontChanger::Structs::FontElement m_def;
		std::unique_ptr<ResolvedSystemFont> m_font;
		FT_FaceRec_* m_freeTypeFace;

		std::optional<std::vector<uint8_t>> m_gamma;
		std::string m_fontName;
		Matrix2x2 m_transform;
		DWRITE_MEASURING_MODE m_measureMode = DWRITE_MEASURING_MODE_NATURAL;
		std::optional<std::set<char32_t>> m_codepoints;
		std::unique_ptr<OutlineFaceSource> m_italic;
		bool m_italicMade = false;
		std::unique_ptr<OutlineFaceSource> m_bold;
		bool m_boldMade = false;
		std::optional<bool> m_isSlanted;
		std::optional<std::map<uint32_t, int>> m_baselines;
		std::optional<std::vector<DWRITE_FONT_FEATURE>> m_features;

		OutlineFaceSource(DirectWriteServices& services, FontChanger::Structs::FontElement def, std::unique_ptr<ResolvedSystemFont> font, FT_FaceRec_* freeTypeFace, std::string fontName);

	public:
		OutlineFaceSource(const OutlineFaceSource&) = delete;
		OutlineFaceSource& operator=(const OutlineFaceSource&) = delete;
		~OutlineFaceSource() override;

		static std::unique_ptr<OutlineFaceSource> Create(DirectWriteServices& services, const FontChanger::Structs::FontElement& def, const std::string& fontName);

		void SetMeasureMode(DWRITE_MEASURING_MODE value) override;

		const std::set<char32_t>& Codepoints() override;
		uint32_t GetGlyphId(char32_t codepoint) override;
		float GetAdvance(float px, uint32_t glyphId) override;
		float GetScreenAdvance(float px, const GlyphRun& run) override;
		LineMetrics GetLineMetrics(float px) override { return GetLineMetrics(px, m_transform); }
		std::optional<float> TryGetBaseline(float px, Baseline baseline) override;
		std::pair<IFaceSource*, bool> GetItalic() override;

		// Next weight up following CSS bolder rules.
		IFaceSource* GetBold() override;

		int Shape(float px, std::wstring_view text, const ScriptToken& script, std::vector<ShapedCluster>& clusters) override;
		std::optional<RasterGlyph> Rasterize(float px, const GlyphRun& run, const RasterizeOptions& options = {}) override;

		// DirectWrite faces synchronize internally, whereas FreeType shares a single rasterizer lock.
		bool RasterizesConcurrently() const override { return !m_freeTypeFace; }

		// Replaces the element transform with transform while keeping synthesis's transform.
		[[nodiscard]] std::shared_ptr<FontChanger::FixedSizeFont::fixed_size_font> CreateMergeTextFont(float size, const Matrix2x2& transform);

		[[nodiscard]] static uint32_t GetBaselineTag(Baseline baseline);

	private:
		static std::unique_ptr<OutlineFaceSource> FromFont(DirectWriteServices& services, FontChanger::Structs::FontElement def, std::unique_ptr<ResolvedSystemFont> font, const std::string& fontName);

		[[nodiscard]] static bool IsRealItalic(IDWriteFontFace5* face);
		[[nodiscard]] bool IsSlanted();
		[[nodiscard]] bool IsBolder(const ResolvedSystemFont& font) const;

		std::unique_ptr<OutlineFaceSource> MakeVariant(FontChanger::Structs::FontElement def, const std::function<bool(const ResolvedSystemFont&)>& differs, std::string_view what);

		// Compares backing font files and face indices, ignoring simulations and variation axes.
		[[nodiscard]] static bool SameFont(IDWriteFontFace5* a, IDWriteFontFace5* b);

		[[nodiscard]] LineMetrics GetLineMetrics(float px, const Matrix2x2& transform) const;

		// Extra advance from FreeType emboldening not included in DirectWrite layout.
		[[nodiscard]] float GetExtraAdvance(float px) const;

		// Rasterizes at post-transform screen originX and baseline originY.
		[[nodiscard]] RasterGlyph RasterizeRun(
			float size,
			const uint16_t* glyphs,
			const float* advances,
			const DWRITE_GLYPH_OFFSET* offsets,
			uint32_t count,
			float originX,
			int advance,
			const Matrix2x2& transform,
			float originY = 0);

		[[nodiscard]] std::pair<float, float> GetInkExtent(float size, uint16_t glyph, const Matrix2x2& transform);

		// Explicit OpenType feature list including DirectWrite's default horizontal features unless overridden.
		const std::vector<DWRITE_FONT_FEATURE>* GetFeatures();

		[[nodiscard]] bool IsKerningOn() const;
	};
}
