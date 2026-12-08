#include "pch.h"
#include "Game/CommandLine.h"

#include <charconv>

#include "Utils/Crypt.h"
#include "Utils/Win32.h"

using namespace Utils;

const char XivAlexander::Game::CommandLine::ObfuscationHead[13] = "//**sqex0003";

namespace {
	using XivAlexander::Game::CommandLine::ArgumentList;
	using XivAlexander::Game::CommandLine::ObfuscationHead;

	constexpr char ChecksumTable[17] = "fX1pGtdS5CAP4_VL";
	constexpr char ObfuscationTail[5] = "**//";

	void ReverseEvery4Bytes(std::string& s) {
		if (s.size() % 4)
			throw std::invalid_argument("string length % 4 != 0");
		for (auto& i : std::span(reinterpret_cast<uint32_t*>(s.data()), s.size() / 4))
			i = _byteswap_ulong(i);
	}

	std::vector<std::string> SplitPreserveDelimiter(const std::string& source, char delimiter, size_t maxCount) {
		std::vector<std::string> split;
		split.resize(1);
		auto begin = false;
		for (const auto c : source) {
			if (c != ' ')
				begin = true;
			else if (!begin)
				continue;

			if (c == delimiter)
				split.emplace_back();
			split.back().push_back(c);
		}
		for (size_t i = 1; i < split.size();) {
			const auto nonspace = split[i - 1].find_last_not_of(' ');
			if (i > maxCount || nonspace == std::string::npos || (split[i - 1].size() - nonspace - 1) % 2 == 0) {
				split[i - 1] += split[i];
				split.erase(std::next(split.begin(), static_cast<decltype(split)::difference_type>(i)));
			} else {
				++i;
			}
		}
		for (auto& s : split) {
			const auto off = !s.empty() && s.front() == delimiter ? 1 : 0;
			const auto to = !s.empty() && s.back() == ' ' ? s.size() - 1 : s.size();
			s = s.substr(off, to - off);
		}
		return split;
	}

	uint64_t CreationTickCount() {
		FILETIME ct, xt, kt, ut, nft;
		if (!GetProcessTimes(GetCurrentProcess(), &ct, &xt, &kt, &ut))
			throw Win32::Error("GetProcessTimes(GetCurrentProcess(), ...)");
		GetSystemTimeAsFileTime(&nft);
		return GetTickCount64() - (ULARGE_INTEGER{{nft.dwLowDateTime, nft.dwHighDateTime}}.QuadPart - ULARGE_INTEGER{{ct.dwLowDateTime, ct.dwHighDateTime}}.QuadPart) / 10000;
	}

	void DecodeObfuscatedTo(ArgumentList& res, const std::string& arg) {
		constexpr auto headLength = sizeof ObfuscationHead - 1;

		const auto endPos = arg.find(ObfuscationTail, headLength);
		if (endPos == std::string::npos || endPos == headLength)
			throw std::invalid_argument("bad encoded string");
		auto source = arg.substr(headLength, endPos - headLength);

		const auto chksum = static_cast<uint32_t>(std::find(ChecksumTable, ChecksumTable + 16, source.back()) - ChecksumTable);
		if (chksum >= 16)
			throw std::invalid_argument("bad encoded string checksum");
		source.pop_back();

		// Launchers pad with '*' and the game stops reading base64 at '*' or '='.
		if (const auto padding = source.find_first_of("*="); padding != std::string::npos)
			source.resize(padding);

		{
			const auto decoded = Crypt::Base64UrlDecode(source);
			source.assign(reinterpret_cast<const char*>(decoded.data()), decoded.size());
			if (source.empty() || source.size() % 8)
				throw std::invalid_argument("bad encoded string length");
			ReverseEvery4Bytes(source);
		}

		// The key combines the tick upper bits with the checksum nibble, searching backwards before process creation.
		const auto creationTop = static_cast<uint32_t>(CreationTickCount()) >> 20;
		for (uint32_t back = 0; back < 0x1000; ++back) {
			const auto key = std::format("{:08x}", ((creationTop - back) & 0xFFF) << 20 | chksum << 16);

			std::string decrypted = source;
			Crypt::BlowfishEcbDecrypt(std::span(key), std::span(decrypted));
			if (!decrypted.starts_with("= T ") && !decrypted.starts_with(" T/ "))
				continue;

			ReverseEvery4Bytes(decrypted);
			while (!decrypted.empty() && !decrypted.back())
				decrypted.pop_back();

			// The last value lacks the space a following " /" brings, without which its escaped trailing spaces get trimmed.
			decrypted.push_back(' ');

			const auto unescape = [](const std::string& s) {
				return xivres::util::replace(xivres::util::unicode::convert<std::string>(FromAnsi(s)), std::string("  "), std::string(" "));
			};
			for (const auto& item : SplitPreserveDelimiter(decrypted, '/', SIZE_MAX)) {
				const auto keyValue = SplitPreserveDelimiter(item, '=', 1);
				res.emplace_back(unescape(keyValue[0]), keyValue.size() == 1 ? std::string() : unescape(keyValue[1]));
			}
			return;
		}
		throw std::invalid_argument("bad encoded string");
	}
}

XivAlexander::Game::CommandLine::ArgumentList XivAlexander::Game::CommandLine::FromString(const std::wstring& source, bool* wasObfuscated) {
	const auto args = Win32::CommandLineToArgsU8(source);
	ArgumentList res;
	auto obfuscated = false;

	// Like the game, take plain arguments as they are and decode any obfuscated block among them.
	for (size_t i = 1; i < args.size(); ++i) {
		if (args[i].starts_with(ObfuscationHead) && args[i].find(ObfuscationTail, sizeof ObfuscationHead - 1) != std::string::npos) {
			DecodeObfuscatedTo(res, args[i]);
			obfuscated = true;
		} else if (const auto eq = args[i].find('='); eq == std::string::npos) {
			res.emplace_back(args[i], "");
		} else {
			res.emplace_back(args[i].substr(0, eq), args[i].substr(eq + 1));
		}
	}

	if (wasObfuscated)
		*wasObfuscated = obfuscated;
	return res;
}

std::wstring XivAlexander::Game::CommandLine::ToString(const ArgumentList& args, bool obfuscate) {
	if (obfuscate) {
		const auto tick = static_cast<DWORD>(GetTickCount64() & 0xFFFFFFFF);
		const auto key = std::format("{:08x}", tick & 0xFFFF0000);
		const auto chksum = ChecksumTable[(tick >> 16) & 0xF];

		std::string encrypted;
		{
			std::ostringstream plain;
			plain << " T =" << tick;
			for (const auto& [k, v] : args) {
				if (k == "T")
					continue;

				plain << " /" << xivres::util::replace(ToAnsi(xivres::util::unicode::convert<std::wstring>(k)), std::string(" "), std::string("  "))
					<< " =" << xivres::util::replace(ToAnsi(xivres::util::unicode::convert<std::wstring>(v)), std::string(" "), std::string("  "));
			}
			encrypted = plain.str();
		}
		encrypted.resize((encrypted.size() + 7) / 8 * 8, '\0');
		{
			ReverseEvery4Bytes(encrypted);
			Crypt::BlowfishEcbEncrypt(std::span(key), std::span(encrypted));
			ReverseEvery4Bytes(encrypted);
		}
		encrypted = Crypt::Base64UrlEncode(xivres::util::span_cast<const uint8_t>(std::span(encrypted)));

		return xivres::util::unicode::convert<std::wstring>(std::format("{}{}{}{}", ObfuscationHead, encrypted, chksum, ObfuscationTail));

	} else {
		std::vector<std::wstring> res;
		for (const auto& pair : args) {
			if (pair.first == "T")
				continue;
			res.emplace_back(std::format(L"{}={}", pair.first, pair.second));
		}
		return Win32::ReverseCommandLineToArgv(res);
	}
}

void XivAlexander::Game::CommandLine::ModifyParameter(ArgumentList& args, const std::string& key, std::string value) {
	for (auto& pair : args) {
		if (pair.first == key) {
			pair.second = std::move(value);
			return;
		}
	}
	args.emplace_back(key, std::move(value));
}

void XivAlexander::Game::CommandLine::WellKnown::SetRegion(ArgumentList& args, xivres::game_publisher region) {
	if (region != xivres::game_publisher::Unspecified)
		ModifyParameter(args, Keys::Region, std::format("{}", static_cast<int>(region)));
}

xivres::game_publisher XivAlexander::Game::CommandLine::WellKnown::GetRegion(const ArgumentList& args, xivres::game_publisher fallback) {
	for (const auto& pair : args) {
		if (pair.first != Keys::Region || pair.second.empty())
			continue;
		char* end = nullptr;
		errno = 0;
		const auto value = std::strtol(pair.second.c_str(), &end, 0);
		if (errno == 0 && end != pair.second.c_str() && *end == '\0')
			return static_cast<xivres::game_publisher>(value);
	}
	return fallback;
}

void XivAlexander::Game::CommandLine::WellKnown::SetLanguage(ArgumentList& args, xivres::game_language language) {
	if (language == xivres::game_language::Unspecified)
		return;
	const auto value = std::format("{}", static_cast<int>(language) - 1);
	const auto hasStandard = std::ranges::any_of(args, [](const auto& pair) { return pair.first == Keys::Language; });
	const auto hasAlternative = std::ranges::any_of(args, [](const auto& pair) { return pair.first == Keys::LanguageAlternative; });
	if (hasAlternative && !hasStandard) {
		ModifyParameter(args, Keys::LanguageAlternative, value);
		return;
	}
	// The game takes the last of either, so the other one can't be left to override this.
	std::erase_if(args, [](const auto& pair) { return pair.first == Keys::LanguageAlternative; });
	ModifyParameter(args, Keys::Language, value);
}

xivres::game_language XivAlexander::Game::CommandLine::WellKnown::GetLanguage(const ArgumentList& args, xivres::game_language fallback) {
	auto language = fallback;
	for (const auto& pair : args) {
		if (pair.first != Keys::Language && pair.first != Keys::LanguageAlternative)
			continue;
		long value = 0;
		const auto [ptr, ec] = std::from_chars(pair.second.data(), pair.second.data() + pair.second.size(), value, 10);
		// Values past 7 make the game ignore the argument.
		if (ec == std::errc() && ptr == pair.second.data() + pair.second.size() && value >= 0 && value <= 7)
			language = static_cast<xivres::game_language>(1 + value);
		else
			language = fallback;
	}
	return language;
}

xivres::game_language XivAlexander::Game::CommandLine::WellKnown::GetEffectiveLanguage(const ArgumentList& args) {
	if (const auto language = GetLanguage(args); language != xivres::game_language::Unspecified)
		return language;

	try {
		// Launchers may name the folder holding it.
		std::filesystem::path folder;
		for (const auto& [key, value] : args) {
			if (key == Keys::UserPath)
				folder = xivres::util::unicode::convert<std::wstring>(value);
		}
		if (folder.empty())
			folder = Win32::EnsureKnownFolderPath(FOLDERID_Documents) / L"My Games" / L"FINAL FANTASY XIV - A Realm Reborn";
		std::ifstream in(folder / L"FFXIV.cfg");
		for (std::string line; std::getline(in, line);) {
			if (!line.starts_with("Language\t"))
				continue;
			// The game reads 7 as 0.
			long value = 0;
			const auto [ptr, ec] = std::from_chars(line.data() + 9, line.data() + line.size(), value, 10);
			if (ec == std::errc() && value > 0 && value < 7)
				return static_cast<xivres::game_language>(1 + value);
			break;
		}
	} catch (...) {
	}
	return xivres::game_language::Japanese;
}
