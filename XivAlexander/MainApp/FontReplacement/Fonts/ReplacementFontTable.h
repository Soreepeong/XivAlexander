#pragma once

#include "MainApp/FontReplacement/FontStructs.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FrameState;
	class GlyphAtlas;
	class OwnedKernelTexture;
	class SizedFont;
	class SizedFontRegistry;

	class ReplacementFont {
		// Kept shared so MarkStale can still read it after SizedFontRegistry clears.
		std::shared_ptr<SizedFont> m_sized;
		SizedFont* m_bold = nullptr;
		bool m_boldFailed = false;

		std::vector<SizedFont*> m_wrapSizes;
		float m_wrapSizeY = 0;
		bool m_wrapBold = false;

	public:
		GameFont* const Original;
		const int HalfPx;
		int Generation = 0;

		ReplacementFont(GameFont* original, int halfPx, std::shared_ptr<SizedFont> sized)
			: m_sized(std::move(sized))
			, Original(original)
			, HalfPx(halfPx) {}

		[[nodiscard]] SizedFont* Sized() const { return m_sized.get(); }

		void Resize(std::shared_ptr<SizedFont> value);
		void ForgetBorrowed();
		void BoldFailed() { m_boldFailed = true; }
		SizedFont* GetBold(SizedFontRegistry& registry);

		// Returns cached sized fonts for scales * sizeY (with drawn last for the largest scale).
		std::span<SizedFont* const> GetWrapSizes(SizedFontRegistry& registry, std::span<const float> scales, float sizeY, bool bold, SizedFont* drawn);
	};

	// Manages per-size GameFont copies and lazy resyncing after MarkStale.
	class ReplacementFontTable {
	public:
		static constexpr int MinHalfPx = 8;
		static constexpr int MaxHalfPx = 2 * 255;

	private:
		// Glyph height is a uint8_t, so taller lines pick a smaller copy scaled up by the renderer.
		static constexpr int MaxDrawnLineHeight = 255;

		// Sizes requested for fewer consecutive frames borrow the nearest existing copy to avoid churn during scale animations.
		static constexpr int SettleFrames = 4;

		struct PickedCopy {
			GameFont* Copy;
			int HalfPx;
		};

		struct Unsettled {
			uint64_t Frame;
			int Streak;
		};

		SizedFontRegistry& m_sized;
		OwnedKernelTexture& m_blankTexture;
		const FrameState& m_state;

		std::map<std::pair<GameFont*, int>, GameFont*> m_byKey;
		std::map<GameFont*, ReplacementFont> m_copies;
		std::map<std::pair<GameFont*, int>, PickedCopy> m_picks;
		std::map<std::pair<GameFont*, int>, Unsettled> m_unsettled;
		std::map<GameFont*, std::vector<int>> m_madeSizes;

		int m_generation = 0;

		GameFont* m_lastCopy = nullptr;
		ReplacementFont* m_lastInfo = nullptr;

	public:
		ReplacementFontTable(SizedFontRegistry& sized, OwnedKernelTexture& blankTexture, const FrameState& state)
			: m_sized(sized)
			, m_blankTexture(blankTexture)
			, m_state(state) {}

		ReplacementFontTable(const ReplacementFontTable&) = delete;
		ReplacementFontTable& operator=(const ReplacementFontTable&) = delete;
		~ReplacementFontTable();

		[[nodiscard]] static int HalfPxOf(float px);
		static void ForgetPicked();

		ReplacementFont* TryGet(GameFont* copy);
		[[nodiscard]] GameFont* OriginalOf(GameFont* font) const;

		// Picks the copy for px (using a stand-in while unsettled if mayStandIn is set) and reports its halfPx and whether it differs from asked.
		GameFont* Pick(GameFont* original, float px, bool mayStandIn, int& halfPx, bool& clamped);

		GameFont* GetOrCreate(GameFont* original, int halfPx);

		// Immediately refreshes borrowed GameFont fields on all copies and defers SizedFont lookup to next use.
		void MarkStale();

		void SyncAll();
		void ApplyPages(GlyphAtlas* atlas);

	private:
		bool TryStandIn(const std::pair<GameFont*, int>& key, PickedCopy& pick);

		void Resync(GameFont* copy, ReplacementFont& info);
		void Sync(GameFont* copy, const ReplacementFont& info);

		// Fills unused texture slots with the blank texture so every texture index has a valid binding.
		void ApplyPages(GameFont* copy, const GlyphAtlas& atlas) const;
	};
}
