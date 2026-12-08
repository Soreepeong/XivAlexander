#pragma once

#include <FontChanger.Presets/Structs.h>

#include "MainApp/FontReplacement/Fonts/Faces/IFaceSource.h"
#include "MainApp/FontReplacement/Fonts/Records/FontAlignment.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Scales an element's size and wrap offsets relative to the font's first element size.
	class LoadedFontElement {
		FontChanger::Structs::FontElement m_def;
		std::shared_ptr<IFaceSource> m_source;

		float m_referenceSize;
		std::map<float, float> m_referenceAdvances;

	public:
		LoadedFontElement(FontChanger::Structs::FontElement def, std::shared_ptr<IFaceSource> source, float referenceSize);
		LoadedFontElement(const LoadedFontElement&) = delete;
		LoadedFontElement& operator=(const LoadedFontElement&) = delete;
		~LoadedFontElement();

		[[nodiscard]] const FontChanger::Structs::FontElement& Def() const { return m_def; }
		[[nodiscard]] IFaceSource* Source() const { return m_source.get(); }
		[[nodiscard]] bool DrawsGame() const { return !m_source; }

		[[nodiscard]] bool Contains(char32_t codepoint) const;
		[[nodiscard]] bool Has(char32_t codepoint) const;
		[[nodiscard]] char32_t GetDrawnCodepoint(char32_t codepoint) const;

		[[nodiscard]] float GetPx(float fontPx) const { return fontPx * m_def.Size / m_referenceSize; }
		[[nodiscard]] int GetLetterSpacing(float fontPx) const { return ScalePixels(m_def.WrapModifiers.LetterSpacing, fontPx); }
		[[nodiscard]] LineMetrics GetLineMetrics(float fontPx) const;
		[[nodiscard]] float GetRomanBaselineY(float fontPx, int ascent) const;
		[[nodiscard]] float GetIdeographicCenterY(float fontPx, int ascent, int lineHeight) const;

		// Applies monospacing, letter spacing, and alignment offsets (re-rasterizing narrower if monospacing requires).
		[[nodiscard]] RasterGlyph Wrap(RasterGlyph glyph, float fontPx, const FontAlignment& font, IFaceSource& source, const GlyphRun& run, float originX = 0);

	private:
		[[nodiscard]] int ScalePixels(float value, float fontPx) const { return static_cast<int>(std::round(value * fontPx / m_referenceSize)); }
		[[nodiscard]] int GetVerticalShift(float fontPx, const FontAlignment& font) const;
		[[nodiscard]] RasterGlyph Monospace(float fontPx, RasterGlyph glyph, IFaceSource& source, const GlyphRun& run, float originX);
		[[nodiscard]] float GetReferenceAdvance(float fontPx, char32_t codepoint);
	};
}
