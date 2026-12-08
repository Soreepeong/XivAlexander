#pragma once

#include "MainApp/FontReplacement/Host.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FontReplacer;

	class LineBreaker {
		// Word unit (character or zero-width macro) with its UTF-16 end offset in m_text.
		struct Unit {
			bool IsMacro;
			int TextEnd;
		};

		FontReplacer& m_replacer;
		using FitUnitsFn = int(*)(uintptr_t wrapper, const uint8_t* measuredWord, int width, int maxUnits, int* bytes);
		FitUnitsFn m_fitUnits = nullptr;

		int m_consumedUnitsOffset = 0;
		int m_maxUnitsOffset = 0;
		int m_usedUnitsOffset = 0;

		std::wstring m_text;
		std::vector<Unit> m_units;
		std::vector<uint8_t> m_clusterEnd;
		std::vector<uint8_t> m_wrapAfter;

		// Locked in at a word's first split.
		bool m_splittingOwnWord = false;

		std::optional<Host::Hook<uint32_t, uintptr_t, int, int, const uint8_t*, const uint8_t*, uint8_t>> m_splitWordHook;

	public:
		explicit LineBreaker(FontReplacer& replacer);
		LineBreaker(const LineBreaker&) = delete;
		LineBreaker& operator=(const LineBreaker&) = delete;

	private:
		// True if the word contains cluster-joining or complex-context (SA) characters.
		static bool NeedsClusters(const uint8_t* p);

		// Marks boundary i (after i UTF-16 code units) in pre-zeroed spans of size text.size() + 1.
		static void GetBreaks(std::wstring_view text, std::span<uint8_t> clusterEnd, std::span<uint8_t> wrapAfter);

		uint32_t SplitWordDetour(uintptr_t wrapper, int width, int unused, const uint8_t* word, const uint8_t* measuredWord, uint8_t lineStart);

		uint32_t Split(uintptr_t wrapper, int width, const uint8_t* word, const uint8_t* measuredWord, bool lineStart);

		void Decode(const uint8_t* p);
	};
}
