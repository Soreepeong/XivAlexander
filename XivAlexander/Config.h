#pragma once

#include "Config/GameConfigRepository.h"
#include "Config/InitConfigRepository.h"
#include "Config/PatchCodeRepository.h"
#include "Config/RuntimeConfigRepository.h"

namespace XivAlexander {
	class Config {
	public:
		class ConfigCreator;

		static std::filesystem::path TranslatePath(const std::filesystem::path& path, const std::filesystem::path& relativeTo = {});

		// Leading directory tokens that cannot occur in a real path.
		static constexpr std::wstring_view ConfigDirectoryToken = L"<config>";
		static constexpr std::wstring_view SqpackDirectoryToken = L"<sqpack>";

	protected:
		static std::weak_ptr<Config> s_instance;

		Config(std::filesystem::path initializationConfigPath);

	public:
		InitConfigRepository Init;
		RuntimeConfigRepository Runtime;
		GameConfigRepository Game;
		PatchCodeRepository PatchCode;

		virtual ~Config();

		void Reload();

		/// Translates path after replacing any leading token, defaulting sqpackPath to the running game's.
		std::filesystem::path TranslateDirectoryPath(const std::filesystem::path& path, const std::filesystem::path& sqpackPath = {});

		static std::shared_ptr<Config> Acquire();
	};
}
