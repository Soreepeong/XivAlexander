#pragma once

#include <FontChanger.FixedSizeFont/freetype_fixed_size_font.h>

#include "MainApp/FontReplacement/Fonts/Enums/SubpixelOrder.h"
#include "MainApp/FontReplacement/Fonts/Records/RasterGlyph.h"
#include "MainApp/FontReplacement/Utilities/Misc.h"
#include "MainApp/FontReplacement/Utilities/Matrix2x2.h"

struct FT_LibraryRec_;
struct FT_FaceRec_;
struct FT_GlyphSlotRec_;

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct FreeTypeParams {
		int LoadFlags = 0;
		int RenderMode = 1;

		static FreeTypeParams Of(const FontChanger::FixedSizeFont::freetype_fixed_size_font::create_struct& c) {
			return {c.LoadFlags, static_cast<int>(c.RenderMode)};
		}
	};

	// Rasterizes outlines, LCD_V subpixels, and bitmap-only fonts from DirectWrite's backing font files.
	class FreeTypeGlyphRasterizer {
		struct Axis {
			uint32_t Tag;
			long Min;
			long Default;
			long Max;
		};

		struct LibraryCloser {
			void operator()(FT_LibraryRec_* library) const;
		};
		struct FaceCloser {
			void operator()(FT_FaceRec_* face) const;
		};

		// Guards m_library and all open faces across loader and game threads.
		std::mutex m_mutex;
		std::unique_ptr<FT_LibraryRec_, LibraryCloser> m_library;
		std::map<std::pair<std::wstring, uint32_t>, std::unique_ptr<FT_FaceRec_, FaceCloser>> m_faces;

		std::map<FT_FaceRec_*, float> m_faceSizes;

		// Variation axes keyed by DWRITE_FONT_AXIS_TAG in 16.16 fixed point.
		std::map<FT_FaceRec_*, std::vector<Axis>> m_faceAxes;
		std::map<FT_FaceRec_*, std::vector<long>> m_faceCoordinates;

		SubpixelOrder m_subpixelOrder = SubpixelOrder::None;

	public:
		FreeTypeGlyphRasterizer();
		FreeTypeGlyphRasterizer(const FreeTypeGlyphRasterizer&) = delete;
		FreeTypeGlyphRasterizer& operator=(const FreeTypeGlyphRasterizer&) = delete;

		// Opens and caches the local font file backing fontFace, or returns nullptr if unavailable.
		FT_FaceRec_* Open(IDWriteFontFace* fontFace);

		static bool IsScalable(FT_FaceRec_* face);

		void SetSubpixelOrder(SubpixelOrder order) { m_subpixelOrder = order; }

		// Returns per-pixel mean coverage and swaps R and B in lcd when blueFirst is set.
		[[nodiscard]] static std::vector<uint8_t> TakeSubpixelMean(std::span<uint8_t> lcd, bool blueFirst);

		RasterGlyph RasterizeRun(
			FT_FaceRec_* face,
			float px,
			const uint16_t* glyphs,
			const float* advances,
			const DWRITE_GLYPH_OFFSET* offsets,
			uint32_t count,
			float originX,
			int advance,
			const FreeTypeParams& parameters,
			const Matrix2x2& transform,
			const std::map<uint32_t, float>* axes,
			float embolden,
			float originY = 0);

	private:
		void SetAxes(FT_FaceRec_* face, const std::map<uint32_t, float>* values);

		// Selects the face size and returns the bitmap resample factor (1 for scalable faces).
		float SetSize(FT_FaceRec_* face, float px);

		RasterGlyph ReadBitmap(FT_GlyphSlotRec_* slot);
	};
}
