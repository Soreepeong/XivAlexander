#pragma once

#include <dwrite_3.h>

#include <FontChanger.Presets/ElementFonts.h>

#include "MainApp/FontReplacement/Utilities/Matrix2x2.h"
#include "MainApp/FontReplacement/Utilities/Misc.h"

_COM_SMARTPTR_TYPEDEF(IDWriteFontResource, __uuidof(IDWriteFontResource));

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class DirectWriteServices;

	// Resolves a system font lookup, variable axes, and synthesis parameters into IDWriteFontFace5 instances.
	class ResolvedSystemFont {
		IDWriteFont3Ptr m_font;
		IDWriteFontFace5Ptr m_face;
		DWRITE_FONT_METRICS m_metrics{};
		Matrix2x2 m_transform;
		float m_embolden = 0;
		DWRITE_FONT_SIMULATIONS m_simulations = DWRITE_FONT_SIMULATIONS_NONE;
		IDWriteFontResourcePtr m_resource;

		// Excludes optical size when auto-tracking text size.
		std::vector<DWRITE_FONT_AXIS_VALUE> m_axes;

		// Guards m_sizedFaces across concurrent cluster rasterization.
		std::mutex m_sizedFacesMutex;
		std::map<float, IDWriteFontFace5Ptr> m_sizedFaces;
		DWRITE_FONT_AXIS_RANGE m_opticalSizeRange{};
		bool m_autoOpticalSize = false;
		bool m_hasPairKerning = false;

		std::map<uint32_t, float> m_axisValues;

		ResolvedSystemFont(IDWriteFont3Ptr font, const FontChanger::Structs::LookupStruct& lookup, FontChanger::Structs::ElementSourceEnum renderer);

	public:
		ResolvedSystemFont(const ResolvedSystemFont&) = delete;
		ResolvedSystemFont& operator=(const ResolvedSystemFont&) = delete;

		static std::unique_ptr<ResolvedSystemFont> Create(DirectWriteServices& services, const FontChanger::Structs::LookupStruct& lookup, FontChanger::Structs::ElementSourceEnum renderer);

		// Base face for file identity and design metrics (use GetFace for size-dependent optical-size faces).
		[[nodiscard]] IDWriteFontFace5* Face() const { return m_face; }

		[[nodiscard]] const DWRITE_FONT_METRICS& Metrics() const { return m_metrics; }
		[[nodiscard]] const Matrix2x2& Transform() const { return m_transform; }

		// Synthetic emboldening in ems (negative thins strokes).
		[[nodiscard]] float Embolden() const { return m_embolden; }

		// True when the font has a kern table without GPOS kern.
		[[nodiscard]] bool HasPairKerning() const { return m_hasPairKerning; }

		[[nodiscard]] IDWriteFontFace5* GetFace(float px);
		[[nodiscard]] std::map<uint32_t, float> GetAxisValues(float px) const;

	private:
		[[nodiscard]] bool IsVariable() const { return !!m_resource; }
		[[nodiscard]] static bool HasGposKerning(IDWriteFontFace5* face);
		static IDWriteFontFace5Ptr WithSimulations(IDWriteFontFace5* face, DWRITE_FONT_SIMULATIONS simulations);
		static IDWriteFont3Ptr GetRealFont(IDWriteFont3* font);
	};
}
