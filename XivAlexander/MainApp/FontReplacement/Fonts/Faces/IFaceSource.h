#pragma once

#include "MainApp/FontReplacement/Fonts/Enums/Baseline.h"
#include "MainApp/FontReplacement/Fonts/Records/GlyphRun.h"
#include "MainApp/FontReplacement/Fonts/Records/RasterGlyph.h"
#include "MainApp/FontReplacement/Fonts/Records/RasterizeOptions.h"
#include "MainApp/FontReplacement/Fonts/Records/ScriptToken.h"
#include "MainApp/FontReplacement/Fonts/Records/ShapedCluster.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct LineMetrics {
		int Ascent = 0;
		int LineHeight = 0;
	};

	// Unwrapped face source producing baseline-relative glyphs at element pixel sizes.
	class IFaceSource {
	public:
		virtual ~IFaceSource() = default;

		[[nodiscard]] virtual const std::set<char32_t>& Codepoints() = 0;

		virtual void SetMeasureMode(DWRITE_MEASURING_MODE mode) {}

		// Returns glyph index for outline fonts or codepoint otherwise (0 when missing).
		[[nodiscard]] virtual uint32_t GetGlyphId(char32_t codepoint) = 0;

		// Layout advance before source transform and emboldening.
		[[nodiscard]] virtual float GetAdvance(float px, uint32_t glyphId) = 0;

		// Advance after source transform and emboldening.
		[[nodiscard]] virtual float GetScreenAdvance(float px, const GlyphRun& run) {
			auto sum = 0.f;
			for (const auto a : run.Advances)
				sum += a;
			return sum;
		}

		[[nodiscard]] virtual LineMetrics GetLineMetrics(float px) = 0;

		// Baseline offset from the BASE table in pixels above the glyph origin.
		[[nodiscard]] virtual std::optional<float> TryGetBaseline(float px, Baseline baseline) = 0;

		[[nodiscard]] virtual std::pair<IFaceSource*, bool> GetItalic() { return {this, false}; }
		[[nodiscard]] virtual IFaceSource* GetBold() { return this; }

		// Shapes logical clusters up to the first missing glyph and returns the UTF-16 code units consumed.
		virtual int Shape(float px, std::wstring_view text, const ScriptToken& script, std::vector<ShapedCluster>& clusters) = 0;

		[[nodiscard]] virtual std::optional<RasterGlyph> Rasterize(float px, const GlyphRun& run, const RasterizeOptions& options = {}) = 0;

		// Whether Rasterize may run on several threads at once, while nothing else uses the source.
		[[nodiscard]] virtual bool RasterizesConcurrently() const { return false; }

		// Whether its glyphs are bitmaps already, which drawing only scales.
		[[nodiscard]] virtual bool DrawsBitmaps() const { return false; }
	};
}
