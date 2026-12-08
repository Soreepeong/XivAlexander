#pragma once

#include "MainApp/FontReplacement/Fonts/Enums/ItalicMode.h"
#include "MainApp/FontReplacement/Fonts/Text/ShapingContext.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class ClusterGlyphCache;
	class DirectWriteTextAnalyzer;

	class Shaper {
	public:
		static constexpr int Missing = -1;

	private:
		enum class ScanMode {
			LengthOnly,
			Decode,
		};

		static constexpr int MaxGraphemeRunes = 16;

		DirectWriteTextAnalyzer& m_analyzer;
		ClusterGlyphCache& m_cells;
		GameGlyph* m_emptyGlyph;
		ShapingContext m_ctx;
		std::vector<PlacedCluster*> m_pending;
		std::set<RasterKey> m_seen;

	public:
		Shaper(DirectWriteTextAnalyzer& analyzer, ClusterGlyphCache& cells, GameGlyph* emptyGlyph)
			: m_analyzer(analyzer)
			, m_cells(cells)
			, m_emptyGlyph(emptyGlyph) {}

		Shaper(const Shaper&) = delete;
		Shaper& operator=(const Shaper&) = delete;

		[[nodiscard]] std::span<const uint8_t> ByteItalic() const { return m_ctx.ByteItalic; }

		[[nodiscard]] int FindRunLength(const uint8_t* p, ItalicMode italic);

		// Decodes the run at p into m_ctx, sets its byte length, and returns the UTF-16 code unit count.
		int DecodeRun(const uint8_t* p, ItalicMode italic, int& length);

		void Shape(SizedFont& sized, const uint8_t* p, int count, std::span<GameGlyph*> glyphs, ItalicMode italic);

		// Computes per-byte advances without rasterizing (Missing marks bytes left to the game).
		void Measure(SizedFont& sized, int count, std::span<int> advances, ItalicMode italic);

	private:
		int ScanRun(const uint8_t* p, ItalicMode italic, ScanMode mode, int& length);

		void ClusterRun(SizedFont& sized, int count, ItalicMode italic);
		void AssignSources(int count);

		[[nodiscard]] static float GetOwnWidth(IFaceSource& source, float px, std::span<const uint32_t> glyphs, std::span<const GlyphOffset> offsets);

		void AddMissing(int start, int end, float pen);
		void Collect(int count, bool italicImages);
		void CollectPiece(const std::optional<GlyphPick>& glyphSource, int start, int end, const TextRun& run, bool inItalic, bool italicImages, float& pen);
		void AddCluster(const GlyphPick& glyphSource, IFaceSource* source, float px, const ShapedCluster& shaped, int textOffset, bool realItalic, bool italicImages, float& pen);

		// Shapes node-level italics as real italics stretched to the upright run's width when cluster boundaries match.
		bool CollectSpreadItalics(int count);

		// Shifts overhanging cells left into the previous cluster's advance since GameGlyph has no left bearing.
		void PlaceClusters(const uint8_t* bytes, std::span<GameGlyph*> glyphs);

		void MeasureClusters(std::span<int> advances);

		// Rasterizes uncached concurrent-capable clusters in parallel on the thread pool.
		void RasterizeConcurrently();
	};
}
