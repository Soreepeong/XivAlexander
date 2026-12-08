#pragma once

// Glyphs are keyed by UTF-8 bytes packed big-endian (GameGlyph::Utf8Value).
namespace XivAlexander::Apps::MainApp::FontReplacement::GameUtf8 {
	// Fallback glyph keys tried on a missing glyph (U+3013, '-', U+3400).
	constexpr uint32_t MissingGlyphSubstitutes[]{0xE38093, 0x2D, 0xE39080};

	[[nodiscard]] uint32_t Pack(const uint8_t* p);
	[[nodiscard]] bool TryDecode(const uint8_t* p, int length, char32_t& codepoint);
	[[nodiscard]] bool TryUnpack(uint32_t value, char32_t& codepoint);
	[[nodiscard]] int CharacterLength(const uint8_t* p);
	[[nodiscard]] bool TryReadInteger(const uint8_t* p, int& value, int& length);

	// Byte length of the STX..ETX macro at p, or 0 if malformed or truncated.
	[[nodiscard]] int MacroLength(const uint8_t* p);
}
