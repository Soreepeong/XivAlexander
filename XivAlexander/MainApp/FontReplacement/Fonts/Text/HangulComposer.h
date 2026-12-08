#pragma once

// Composes conjoining jamo into NFC syllables since DirectWrite lacks Hangul shaping.
namespace XivAlexander::Apps::MainApp::FontReplacement::HangulComposer {
	// Composes the first count UTF-16 code units in place, recording absorbed jamo byte offsets paired with their syllable's byte offset.
	int Compose(std::span<wchar_t> text, std::span<int> textToByte, int count, std::vector<std::pair<int, int>>& absorbed);
}
