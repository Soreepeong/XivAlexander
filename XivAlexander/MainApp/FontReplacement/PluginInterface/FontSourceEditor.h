#pragma once

#include "MainApp/FontReplacement/Fonts/FontSetLoader.h"
#include "Utils/Win32/Closeable.h"

namespace XivAlexander {
	class Config;
}

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Reloads fonts on config or watched-file changes on the game thread.
	class FontSourceEditor {
		using FolderWatch = Utils::Win32::Closeable<HANDLE, FindCloseChangeNotification>;

		const std::shared_ptr<Config> m_config;
		FontSetLoader& m_loader;
		const std::filesystem::path m_presetFolder;

		// Failed watches stay as empty handles to avoid retrying every poll.
		std::map<std::filesystem::path, FolderWatch> m_presetWatchers;
		std::map<std::filesystem::path, FolderWatch> m_folderWatchers;

		std::map<std::filesystem::path, std::optional<std::filesystem::file_time_type>> m_watchedPresets;

		uint64_t m_editedAt = 0;
		uint64_t m_lastPoll = 0;

		bool m_settingsChanged = true;
		FontRequest m_current;
		std::optional<FontRequest> m_requested;
		std::string m_status;

	public:
		FontSourceEditor(std::shared_ptr<Config> config, FontSetLoader& loader);
		FontSourceEditor(const FontSourceEditor&) = delete;
		FontSourceEditor& operator=(const FontSourceEditor&) = delete;

		void SettingsChanged() { m_settingsChanged = true; }

		std::unique_ptr<LoadedFontSet> Update();

	private:
		void SetStatus(std::string value);

		void Watch(WatchList watch);

		void PollWatchers();
	};
}
