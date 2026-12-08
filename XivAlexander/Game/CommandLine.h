#pragma once

#include <vector>
#include <string>

#include <xivres/common.h>

namespace XivAlexander::Game::CommandLine {
	using ArgumentList = std::vector<std::pair<std::string, std::string>>;

	extern const char ObfuscationHead[13];

	namespace WellKnown {
		namespace Keys {
			static constexpr const char* Language = "language";
			static constexpr const char* LanguageAlternative = "SYS.Language";
			static constexpr const char* Region = "SYS.Region";
			static constexpr const char* UserPath = "UserPath";
		}

		void SetRegion(ArgumentList& args, xivres::game_publisher region);
		xivres::game_publisher GetRegion(const ArgumentList& args, xivres::game_publisher fallback = xivres::game_publisher::Unspecified);

		void SetLanguage(ArgumentList& args, xivres::game_language language);
		/// Returns the last language argument, matching game precedence.
		xivres::game_language GetLanguage(const ArgumentList& args, xivres::game_language fallback = xivres::game_language::Unspecified);

		/// Returns Square Enix launch language from arguments, FFXIV.cfg, or Japanese.
		xivres::game_language GetEffectiveLanguage(const ArgumentList& args);
	}

	ArgumentList FromString(const std::wstring& source, bool* wasObfuscated = nullptr);
	std::wstring ToString(const ArgumentList& args, bool obfuscate);
	void ModifyParameter(ArgumentList& args, const std::string& key, std::string value);
}
