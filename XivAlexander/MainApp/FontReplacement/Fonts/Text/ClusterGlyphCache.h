#pragma once

#include "MainApp/FontReplacement/Fonts/Text/ShapingContext.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class GlyphFactory;
	class GlyphStore;

	class ClusterGlyphCache {
		GlyphStore& m_store;
		GlyphFactory& m_factory;

		// Keyed by SizedFont as well since families sharing a LoadedFont use distinct atlases and metrics.
		AgedMap<std::tuple<RasterKey, const SizedFont*, int, int>, GameGlyph*> m_cells;
		AgedMap<std::pair<const SizedFont*, int>, GameGlyph*> m_spacers;
		AgedMap<RasterKey, std::shared_ptr<const RasterGlyph>> m_rasters;

	public:
		ClusterGlyphCache(GlyphStore& store, GlyphFactory& factory, const FrameState& state);
		ClusterGlyphCache(const ClusterGlyphCache&) = delete;
		ClusterGlyphCache& operator=(const ClusterGlyphCache&) = delete;

		GameGlyph* GetSpacer(const SizedFont& sized, int advance);
		[[nodiscard]] int GetEdgeMargin(const SizedFont& sized) const;
		const RasterKey& KeyOf(const SizedFont& sized, PlacedCluster& c);
		bool NeedsRaster(const SizedFont& sized, PlacedCluster& c);

		// Pen-relative raster (Advance is final only for monospaced clusters).
		const RasterGlyph& GetRaster(const SizedFont& sized, PlacedCluster& c);
		const RasterGlyph& AddRaster(const SizedFont& sized, PlacedCluster& c, std::optional<RasterGlyph> raw);
		GameGlyph* GetCell(const SizedFont& sized, PlacedCluster& c, const uint8_t* bytes, int b, int pad, int advance);

		void Sweep();

		void Clear();
	};
}
