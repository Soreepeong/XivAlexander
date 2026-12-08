#pragma once

#include "MainApp/FontReplacement/Fonts/Enums/ItalicMode.h"
#include "MainApp/FontReplacement/Fonts/Text/ClusterGlyphCache.h"
#include "MainApp/FontReplacement/Fonts/Text/Shaper.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class DirectWriteServices;
	class GlyphFactory;
	class GlyphStore;

	// Shapes full text runs on the first uncached character and serves subsequent per-character lookups from the cached run.
	class ShapedRunCache {
		static constexpr size_t MaxActiveRuns = 8;
		static constexpr size_t CachedRuns = 65536;

		using RunKey = std::tuple<uint64_t, int, const SizedFont*, ItalicMode>;

		struct ShapedRun {
			std::vector<GameGlyph*> Glyphs;
			std::vector<uint8_t> Bytes;
			ItalicMode Italic = ItalicMode::Upright;
			std::optional<std::vector<uint8_t>> ItalicBytes;

			ShapedRun(std::vector<GameGlyph*> glyphs, std::vector<uint8_t> bytes, ItalicMode italic, std::span<const uint8_t> italicBytes);

			[[nodiscard]] ItalicMode ItalicAt(size_t b) const;
		};

		// Address-keyed run valid for the current frame while the underlying text buffer stays unchanged.
		class ActiveRun {
			const uint8_t* m_start = nullptr;
			const uint8_t* m_end = nullptr;
			const uint8_t* m_last = nullptr;
			std::shared_ptr<const ShapedRun> m_shaped;

			// Includes the terminating byte after the run in case a newly appended character would join the final cluster.
			size_t m_compareLength = 0;
			uint8_t m_endByte = 0;

		public:
			const SizedFont* Sized = nullptr;
			bool Wrap = false;

			void Set(const uint8_t* start, int length, const SizedFont* sized, bool wrap, std::shared_ptr<const ShapedRun> shaped);

			[[nodiscard]] bool Overlaps(const uint8_t* start, int length) const { return start < m_end && start + length > m_start; }
			std::optional<GameGlyph*> TryGet(const uint8_t* p, ItalicMode italic);

		private:
			[[nodiscard]] bool Matches() const;
		};

		GlyphStore& m_store;
		GameGlyph* m_emptyGlyph;
		ClusterGlyphCache m_cells;
		Shaper m_shaper;
		AgedMap<RunKey, std::shared_ptr<const ShapedRun>> m_runs;
		AgedMap<RunKey, std::shared_ptr<const ShapedRun>> m_wrapRuns;

		std::vector<std::unique_ptr<ActiveRun>> m_active;
		std::vector<std::unique_ptr<ActiveRun>> m_freeActive;

	public:
		ShapedRunCache(DirectWriteServices& services, GlyphStore& store, GlyphFactory& factory, const FrameState& state);
		ShapedRunCache(const ShapedRunCache&) = delete;
		ShapedRunCache& operator=(const ShapedRunCache&) = delete;

		GameGlyph* TryGetGlyph(SizedFont& sized, const uint8_t* p, ItalicMode italic);

		// Returns spacers at the largest scale advancing by the furthest scaled pen across all UI scales (sizes/scales ordered largest last).
		GameGlyph* TryGetWrapGlyph(std::span<SizedFont* const> sizes, std::span<const float> scales, const uint8_t* p, ItalicMode italic);

		GameGlyph* GetSpacer(const SizedFont& sized, int advance) { return m_cells.GetSpacer(sized, advance); }

		void Clear();
		void Sweep();

	private:
		[[nodiscard]] static uint64_t HashBytes(const uint8_t* p, size_t length);

		void ClearActive();

		void Hold(const ShapedRun& run);
		void Drop(const ShapedRun& run);

		GameGlyph* LookUp(SizedFont& sized, std::span<SizedFont* const> sizes, std::span<const float> scales, const uint8_t* p, ItalicMode italic);

		// Looks up the hashed run at p without UTF-16 decoding, evicting any hash collision.
		std::shared_ptr<const ShapedRun> FindRun(AgedMap<RunKey, std::shared_ptr<const ShapedRun>>& runs, const SizedFont& sized, const uint8_t* p, ItalicMode italic, RunKey& key, int& length);

		std::shared_ptr<const ShapedRun> GetShapedRun(SizedFont& sized, const uint8_t* p, ItalicMode italic, int& length);

		std::shared_ptr<const ShapedRun> GetWrapRun(std::span<SizedFont* const> sizes, std::span<const float> scales, const uint8_t* p, ItalicMode italic, int& length);

		std::shared_ptr<const ShapedRun> Cache(AgedMap<RunKey, std::shared_ptr<const ShapedRun>>& runs, const RunKey& key, std::shared_ptr<const ShapedRun> run);
	};
}
