#pragma once

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct GameFont;

	namespace GameFontTable {
		[[nodiscard]] const std::vector<std::string>& Families();

		void Initialize();

		[[nodiscard]] std::vector<std::pair<std::string, float>> FontNamesOf(std::string_view family);
		[[nodiscard]] std::optional<std::string> TryGetFontName(GameFont* font);

		// Returns the active game or lobby font matching fontName.
		[[nodiscard]] GameFont* TryFindFont(std::string_view fontName);
	}
}
