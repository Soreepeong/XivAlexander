#pragma once

#include <dwrite_3.h>
#include <FontChanger.Presets/Structs.h>

_COM_SMARTPTR_TYPEDEF(IDWriteFontFallback, __uuidof(IDWriteFontFallback));

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class DirectWriteServices;

	class SystemFallbackFonts {
	public:
		static constexpr auto DefaultBaseFamily = "Segoe UI";

	private:
		DirectWriteServices& m_services;
		IDWriteFontFallbackPtr m_fallback;

	public:
		explicit SystemFallbackFonts(DirectWriteServices& services);
		SystemFallbackFonts(const SystemFallbackFonts&) = delete;
		SystemFallbackFonts& operator=(const SystemFallbackFonts&) = delete;

		// Maps the start of text to a fallback font and scale factor relative to baseFamily.
		[[nodiscard]] std::optional<std::pair<FontChanger::Structs::LookupStruct, float>> Find(std::wstring_view text, std::string_view baseFamily);
	};
}
