#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Game/OwnedKernelTexture.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	using AtlasTextureFormat = FontReplacementAtlasTextureFormat;

	// Packs glyph coverage into B8G8R8A8 or B4G4R4A4 pages (odd width marks subpixel pages for FontSubpixelPS).
	class GlyphAtlas {
	public:
		static constexpr int PlanesPerPage = 4;
		static constexpr int SubpixelPlane = 3;

		// Maximum pages per atlas, reserving one copy texture slot for BlankSlot.
		[[nodiscard]] static int MaxTextureSlots();

		[[nodiscard]] static uint8_t Get4444(uint16_t texel, int plane);
		[[nodiscard]] static int BgraOffset(int plane);

		struct Allocation {
			int Page = 0;
			int Plane = 0;
			int X = 0;
			int Y = 0;
			uint32_t Generation = 0;
		};

		enum class AllocationResult {
			Placed,
			PlacedOnNewPage,
			Full,
		};

	private:
		struct RowCursor {
			int X = 0;
			int Y = 0;
			int Height = 0;
		};

		struct Page {
			int Width;
			int Height;
			OwnedKernelTexture Texture;
			std::vector<uint8_t> Shadow;

			RowCursor CursorsPerPlane[PlanesPerPage]{};
			uint32_t Generations[PlanesPerPage]{};

			// True when reused or cleared so newly allocated rects are zeroed before writing.
			bool Recycled[PlanesPerPage]{};

			uint64_t Drawn[PlanesPerPage]{};

			int DirtyLeft;
			int DirtyTop;
			int DirtyRight = 0;
			int DirtyBottom = 0;

			Page(int width, int height, AtlasTextureFormat format);

			void MarkDirty(int left, int top, int right, int bottom);
			void ClearDirty();
		};

		const int m_width;
		const int m_height;
		const std::string m_name;
		const bool m_subpixel;
		const AtlasTextureFormat m_format;
		const int m_bytesPerPixel;
		const int m_maxPages;

		std::vector<std::unique_ptr<Page>> m_pages;
		ID3D11DeviceContextPtr m_context;

		int m_current = 0;
		// Planes from m_frontier on are untouched since Clear.
		int m_frontier = 1;

	public:
		GlyphAtlas(int width, int height, int maxPages, std::string name, bool subpixel, AtlasTextureFormat format);
		GlyphAtlas(const GlyphAtlas&) = delete;
		GlyphAtlas& operator=(const GlyphAtlas&) = delete;
		~GlyphAtlas();

		void Dispose();

		[[nodiscard]] int Width() const { return m_width; }
		[[nodiscard]] const std::string& Name() const { return m_name; }
		[[nodiscard]] bool Subpixel() const { return m_subpixel; }
		[[nodiscard]] int MaxPlanes() const { return m_maxPages * PlanesPerPage; }
		[[nodiscard]] int PageCount() const { return static_cast<int>(m_pages.size()); }

		// Texture slot holding the shared blank texture for spacer boxes without atlas pixels.
		[[nodiscard]] int BlankSlot() const { return m_maxPages; }

		[[nodiscard]] uintptr_t GetKernelTexture(int page) const { return m_pages[page]->Texture.Kernel(); }
		[[nodiscard]] bool CanHold(int width, int height) const;

		// Resets cursors and bumps plane generations between frames while keeping texture objects alive.
		void Clear();

		// Evicts the least recently drawn plane and returns page * PlanesPerPage + plane.
		int RecycleLeastRecentlyDrawn();

		AllocationResult TryAllocate(int width, int height, uint64_t frame, Allocation& res);

		// Marks the plane drawn in frame, or returns false if its generation changed.
		bool Touch(int page, int plane, uint32_t generation, uint64_t frame);

		// Writes alpha at alphaX inside the box (and 3-byte lcd into R, G, B on subpixel atlases).
		void Write(int page, int plane, int x, int y, int width, int height, std::span<const uint8_t> alpha, int alphaStride, int alphaX, std::span<const uint8_t> lcd = {});

		void Upload();

		bool TryEnsurePages(int count);

	private:
		[[nodiscard]] int Pitch() const { return m_width * m_bytesPerPixel; }
		[[nodiscard]] int FirstPlane() const { return m_subpixel ? SubpixelPlane : 0; }
		[[nodiscard]] int PlaneStep() const { return m_subpixel ? PlanesPerPage : 1; }
		[[nodiscard]] uint64_t DrawnOf(int plane) const { return m_pages[plane / PlanesPerPage]->Drawn[plane % PlanesPerPage]; }

		void SetChannel(uint8_t* texel, int plane, uint8_t value) const;
		void ZeroRect(Page& p, int plane, int x, int y, int width, int height);
	};
}
