#pragma once

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct WatchList {
		std::map<std::filesystem::path, std::optional<std::filesystem::file_time_type>> Presets;
		std::set<std::filesystem::path> PresetFolders;
		std::set<std::filesystem::path> GlyphImageFolders;

		[[nodiscard]] static std::optional<std::filesystem::file_time_type> LastWriteOf(const std::filesystem::path& path) {
			std::error_code ec;
			const auto time = last_write_time(path, ec);
			return ec ? std::nullopt : std::optional(time);
		}

		[[nodiscard]] static WatchList Of(std::map<std::filesystem::path, std::optional<std::filesystem::file_time_type>> presets, const std::vector<std::filesystem::path>& glyphImageFolders);
	};
}
