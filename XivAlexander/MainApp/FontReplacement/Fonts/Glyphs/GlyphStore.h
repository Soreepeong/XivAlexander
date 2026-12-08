#pragma once

#include "MainApp/FontReplacement/FontStructs.h"
#include "MainApp/FontReplacement/Fonts/GlyphAtlas.h"
#include "MainApp/FontReplacement/Fonts/Records/RasterGlyph.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// A rect of a game font texture's plane, whose top left is at (0, Top) from the pen in the game font's pixels.
	struct GameTextureSource {
		uintptr_t Texture;
		int X;
		int Y;
		int Width;
		int Height;
		int Plane;
		int Top;
		float Scale;
	};

	enum class GlyphPixelStage : uint8_t {
		Empty,
		Pending,
		AwaitingRead,
		Placed,
		Dropped,
	};

	// Tracks a glyph slot's atlas placement, reference count, and grace-frame lifetime (unplaced boxes sample BlankSlot).
	struct GlyphSlotState {
		GlyphPixelStage Stage = GlyphPixelStage::Empty;
		GlyphAtlas* Atlas = nullptr;

		// Retained after placement so the glyph can be re-placed if its plane is recycled.
		RasterGlyph Raster;

		int BoxLeft = 0;
		int InkTop = 0;
		std::optional<GameTextureSource> Source;
		uint32_t Generation = 0;
		bool RealItalic = false;
		int Refs = 0;
		uint64_t Handed = 0;
		bool Queued = false;

		[[nodiscard]] bool IsPlaced() const { return Stage == GlyphPixelStage::Placed || Stage == GlyphPixelStage::AwaitingRead; }

		void Pend(GameGlyph* glyph, GlyphAtlas* atlas, RasterGlyph raster, int boxLeft, int inkTop, std::optional<GameTextureSource> source);
		void Place(GameGlyph* glyph, const GlyphAtlas::Allocation& a);
		void PixelsRead(GameGlyph* glyph, RasterGlyph raster);
		void MarkStale(GameGlyph* glyph);
		void Drop(GameGlyph* glyph);
		[[nodiscard]] bool Touch(const GameGlyph* glyph, uint64_t frame) const;

	private:
		void PointAtBlank(GameGlyph* glyph) const;
		void Write(const GameGlyph* glyph) const;
	};

	// Stable-address pool of GameGlyphs kept alive while referenced or within GraceFrames of being handed to the game.
	class GlyphStore {
	public:
		static constexpr uint64_t GraceFrames = 8;

	private:
		static constexpr int SlotBlockSize = 1024;

		struct GlyphSlot {
			GameGlyph Glyph;
			int Id;
		};

		// Fixed-size blocks keep GameGlyph addresses stable across growth.
		std::vector<std::unique_ptr<GlyphSlot[]>> m_slotBlocks;
		std::vector<GlyphSlotState> m_cells;
		std::vector<int> m_freeIds;
		std::vector<int> m_unreferenced;

		GlyphSlot m_emptyGlyph{{}, -1};

	public:
		GlyphStore() = default;
		GlyphStore(const GlyphStore&) = delete;
		GlyphStore& operator=(const GlyphStore&) = delete;

		[[nodiscard]] GameGlyph* EmptyGlyph() { return &m_emptyGlyph.Glyph; }
		[[nodiscard]] static bool IsOwn(const GameGlyph* glyph) { return glyph && SlotOf(glyph).Id >= 0; }

		GameGlyph* Allocate();
		void Keep(GameGlyph* glyph);
		void Release(GameGlyph* glyph);

		[[nodiscard]] bool HeldOnce(const GameGlyph* glyph) const { return IsOwn(glyph) && CellOf(glyph).Refs == 1; }

		void Hand(GameGlyph* glyph, uint64_t frame);

		[[nodiscard]] GlyphSlotState& CellOf(const GameGlyph* glyph) { return m_cells[static_cast<size_t>(SlotOf(glyph).Id)]; }
		[[nodiscard]] const GlyphSlotState& CellOf(const GameGlyph* glyph) const { return m_cells[static_cast<size_t>(SlotOf(glyph).Id)]; }

		void FreeUnreferenced(uint64_t frame);

	private:
		[[nodiscard]] static const GlyphSlot& SlotOf(const GameGlyph* glyph) { return *CONTAINING_RECORD(glyph, const GlyphSlot, Glyph); }

		[[nodiscard]] GlyphSlot& SlotAt(int id) { return m_slotBlocks[id / SlotBlockSize][id % SlotBlockSize]; }
	};
}
