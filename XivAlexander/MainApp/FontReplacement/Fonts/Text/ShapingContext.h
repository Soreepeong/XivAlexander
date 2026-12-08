#pragma once

#include "MainApp/FontReplacement/Fonts/Records/FontAlignment.h"
#include "MainApp/FontReplacement/Fonts/Records/GlyphOffset.h"
#include "MainApp/FontReplacement/Fonts/Records/RasterGlyph.h"
#include "MainApp/FontReplacement/Fonts/Records/ShapedCluster.h"
#include "MainApp/FontReplacement/Fonts/Records/TextRun.h"
#include "MainApp/FontReplacement/Fonts/SizedFont.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class IFaceSource;
	struct PlacedCluster;

	// Cache key for an unpadded cluster raster (global settings like edge margin and subpixel order invalidate the whole cache).
	struct RasterKey {
		float Px;
		const LoadedFontElement* Element;
		const IFaceSource* Source;
		float EmSize;
		float Origin;
		int RawAdvance;
		FontAlignment Alignment;

		std::vector<uint32_t> Glyphs;
		std::vector<float> Advances;
		std::vector<GlyphOffset> Offsets;

		std::strong_ordering operator<=>(const RasterKey& r) const noexcept;
		bool operator==(const RasterKey& r) const noexcept { return *this <=> r == 0; }

		[[nodiscard]] static RasterKey Of(const SizedFont& sized, const PlacedCluster& c);
	};

	struct PlacedCluster {
		IFaceSource* Source{};
		float Px{};

		std::vector<uint32_t> GlyphIds;
		std::vector<float> Advances;
		std::vector<GlyphOffset> Offsets;

		int RawAdvance{};
		float Kerning{};
		std::optional<FontReplacement::RasterKey> Key;
		std::shared_ptr<const RasterGlyph> Raster;
		float Origin{};
		int X0{};
		int X1{};

		int TextStart{};
		int TextEnd{};
		std::optional<GlyphPick> Pick;
		bool RealItalic{};

		[[nodiscard]] bool Missing() const { return !Source; }
		[[nodiscard]] std::optional<RasterGlyph> Rasterize() const;
		[[nodiscard]] PlacedCluster MovedBy(float start, float end) const;
	};

	class ShapingContext {
	public:
		static constexpr int MaxRunBytes = 4096;
		static constexpr float SubpixelSteps = 4;

		SizedFont* Sized = nullptr;

		// UTF-16 run text (-1 in TextToByte marks low surrogates or invalid bytes that produce no glyph).
		std::vector<wchar_t> Text = std::vector<wchar_t>(256);
		std::vector<int> TextToByte = std::vector<int>(256);
		std::vector<std::optional<GlyphPick>> TextSource = std::vector<std::optional<GlyphPick>>(256);
		std::vector<uint8_t> TextItalic = std::vector<uint8_t>(256);
		std::array<uint8_t, MaxRunBytes> ByteItalic{};
		std::vector<std::pair<int, int>> Absorbed;

		std::vector<PlacedCluster> Clusters;
		std::vector<TextRun> TextRuns;
		std::vector<ShapedCluster> Shaped;
		std::vector<int> ElementStarts;

		void EnsureCapacity(int n);

		[[nodiscard]] int NextGrapheme(int t, int end) const;
		[[nodiscard]] std::optional<std::pair<char32_t, int>> DecodeAt(int u, int end) const;
	};
}
