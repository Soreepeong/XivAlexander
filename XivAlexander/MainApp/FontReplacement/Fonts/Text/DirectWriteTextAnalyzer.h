#pragma once

#include <dwrite_3.h>

#include "MainApp/FontReplacement/Fonts/Records/TextRun.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class DirectWriteServices;

	class DirectWriteTextAnalyzer {
		DirectWriteServices& m_services;

	public:
		explicit DirectWriteTextAnalyzer(DirectWriteServices& services)
			: m_services(services) {}

		DirectWriteTextAnalyzer(const DirectWriteTextAnalyzer&) = delete;
		DirectWriteTextAnalyzer& operator=(const DirectWriteTextAnalyzer&) = delete;

		void Itemize(std::span<const wchar_t> text, std::vector<TextRun>& runs) const;
	};
}
