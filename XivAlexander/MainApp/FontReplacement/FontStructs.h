#pragma once

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct GameFont;
	struct GameFontSet;

	// AtkFontManager.
	struct GameFontManager {
		GameFontManager() = delete;

		[[nodiscard]] static int FontSetCount();
		[[nodiscard]] static GameFontManager* Instance();

		[[nodiscard]] GameFontSet* FontSets() const;
		[[nodiscard]] GameFont* Fonts() const;
		[[nodiscard]] uint16_t FontCount() const;
		[[nodiscard]] GameFontSet* LoadedFontSet(int index) const;
		[[nodiscard]] GameFont* Font(int index) const;
		[[nodiscard]] int IndexOf(const GameFont* font) const;

		static void Resolve();
	};

	void ResolveGameFontStructs();

	struct GameFontSet {
		GameFontSet() = delete;

		[[nodiscard]] static int StructSize();

		[[nodiscard]] float ScaledSizeY() const;
		float& NodeScaleX();
		float& NodeScaleY();
		GameFont*& CurrentFont();
		float& CurrentFontSize();

		static void Resolve();
	};

	struct GameGlyph {
		// Big-endian UTF-8 bytes (U+3013 is 0xE38093).
		uint32_t Utf8Value;

		// Channel 0..3 selects R, G, B, A of a B8G8R8A8 texel.
		uint32_t Packed;

		uint8_t Width;
		uint8_t Height;
		int8_t OffsetX;
		int8_t OffsetY;

		[[nodiscard]] int X() const { return static_cast<int>(Packed & 0xFFF); }
		[[nodiscard]] int Y() const { return static_cast<int>((Packed >> 12) & 0xFFF); }
		[[nodiscard]] int Channel() const { return static_cast<int>((Packed >> 24) & 3); }
		[[nodiscard]] int TextureIndex() const { return static_cast<int>(Packed >> 26); }

		static uint32_t Pack(int x, int y, int channel, int textureIndex) {
			return static_cast<uint32_t>(x & 0xFFF) | (static_cast<uint32_t>(y & 0xFFF) << 12) | (static_cast<uint32_t>(channel & 3) << 24) | (static_cast<uint32_t>(textureIndex) << 26);
		}
	};
	static_assert(sizeof(GameGlyph) == 0x0C);

	// MSVC std::unordered_map layout.
	struct GameGlyphMap {
		struct Node {
			Node* Next;
			Node* Prev;
			uint32_t Key;
			GameGlyph* Value;
		};

		float MaxLoadFactor;
		Node* Head;
		uint64_t Count;
		Node** Buckets;
		uint64_t Unknown20;
		uint64_t Unknown28;
		uint64_t Mask;
		uint64_t MaxIndex;

		[[nodiscard]] Node* Find(uint32_t key) const;
	};
	static_assert(sizeof(GameGlyphMap) == 0x40);
	static_assert(sizeof(GameGlyphMap::Node) == 0x20);

	struct GameFont {
		GameFont() = delete;

		[[nodiscard]] static int StructSize();
		[[nodiscard]] static int MaxTextures();

		uint32_t& KerningCount();
		uint16_t& TextureWidth();
		uint16_t& TextureHeight();

		// Rendered quads scale by requested size / Size.
		float& Size();
		int& LineHeight();
		int& Ascent();

		[[nodiscard]] GameGlyphMap* GlyphMap() const;

		// Used instead when its glyph times SecondaryRatio is narrower.
		GameFont*& Secondary();
		float& SecondaryRatio();
		uint16_t& TextureCount();

		[[nodiscard]] bool IsReady() const;

		// Extra advance after italics for sheared overhang.
		void SetItalicCorrection(int8_t value);

		[[nodiscard]] uintptr_t GetTextureResourceHandle(int index) const;

		// Kernel::Texture* bound by the renderer.
		[[nodiscard]] uintptr_t GetTexture(int index) const;
		void SetTexture(int index, uintptr_t texture);

		void CopyFrom(const GameFont* source);

		[[nodiscard]] GameGlyph* FindGlyph(char32_t codepoint) const;
		[[nodiscard]] bool HasGlyph(char32_t codepoint) const { return FindGlyph(codepoint) != nullptr; }

		static void Resolve();
	};
}
