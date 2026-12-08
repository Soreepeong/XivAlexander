#pragma once

#include "Config/Enums.h"

namespace XivAlexander::LoaderApp {
	// Loader preferences stored in <config>\loader.json while config.runtime.json stays per game.
	struct LoaderSettings {
		std::optional<Language> UiLanguage;
		std::optional<ThemeMode> UiThemeMode;
		bool Advanced = false;
		std::vector<std::filesystem::path> AddedPaths;

		static LoaderSettings Load(const std::filesystem::path& configDir);

		// Preserves unrecognized JSON keys.
		void Save(const std::filesystem::path& configDir) const;

		[[nodiscard]] Language EffectiveLanguage(const std::filesystem::path& configDir) const;
		[[nodiscard]] ThemeMode EffectiveThemeMode(const std::filesystem::path& configDir) const;
	};

	[[nodiscard]] WORD LangIdOf(Language language);
}
