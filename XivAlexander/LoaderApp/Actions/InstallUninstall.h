#pragma once
#include "Config.h"
#include "LoaderApp/Arguments.h"

namespace XivAlexander::LoaderApp::Actions {
	class InstallUninstall {
		const Arguments& m_args;

	public:
		struct Paths {
			std::filesystem::path ConfigDir;
			std::filesystem::path ProgramDir;
			std::filesystem::path SourceDir;
			bool Quiet = false;

			static Paths ForCurrentUser();
			static Paths FromArguments(const Arguments& args);
		};

		InstallUninstall(const Arguments& args);

		int Run();

		// Elevates a child process when the game folder is not writable, returning false if cancelled.
		static bool Install(const std::filesystem::path& gamePath, InstallMode installMode, const Paths& paths, bool allowElevation);
		static bool Uninstall(const std::filesystem::path& gamePath, const Paths& paths, bool allowElevation);

		// Operates on the game folder and its ChainLoad config section (may require elevation).
		static void InstallGameFiles(const std::filesystem::path& gamePath, InstallMode installMode, const Paths& paths);
		static void UninstallGameFiles(const std::filesystem::path& gamePath, const Paths& paths);

		static void InstallProgramFiles(const Paths& paths);

		[[nodiscard]] static bool IsDirectoryWritable(const std::filesystem::path& dir);

		[[nodiscard]] static const wchar_t* SlotNameOf(InstallMode installMode);

	private:
		enum class GameFilesAction {
			Install,
			Uninstall,
		};

		static bool RunGameFilesPart(GameFilesAction action, const std::filesystem::path& gamePath, InstallMode installMode, const Paths& paths, bool allowElevation);

		static void RevertChainLoadDlls(
			const std::filesystem::path& gamePath,
			const bool& success,
			xivres::util::on_dtor::multi& revert,
			RuntimeConfigRepository& config64);
		static void RemoveTemporaryFiles(const std::filesystem::path& gamePath);
	};
}
