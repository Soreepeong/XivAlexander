#pragma once

#include "XivAlexander/XivAlexander.h"

namespace XivAlexander::LoaderApp {
	enum class LauncherType : int {
		Auto,
		Select,
		SquareEnix,
		ActozSoft,
		ShengquGames,
		UserjoyGames,
		Count_,
	};

	enum class InstallMode : int {
		D3D,
		DInput8,
		Dxgi,
		Count_,
	};

	class Arguments {
	public:
		argparse::ArgumentParser argp;

		Dll::LoaderAction m_action = Dll::LoaderAction::Interactive;
		LauncherType m_launcherType = LauncherType::Auto;
		InstallMode m_installMode = InstallMode::D3D;
		bool m_quiet = false;
		bool m_help = false;
		bool m_disableAutoRunAs = true;
		std::set<DWORD> m_targetPids{};
		std::vector<Utils::Win32::Process> m_targetProcessHandles{};
		std::set<std::wstring> m_targetSuffix{};
		std::wstring m_runProgram;
		std::wstring m_runProgramArgs;

		// Passed to an elevated child so it uses the invoking user's folders.
		std::filesystem::path m_configDir;
		std::filesystem::path m_programDir;
		std::filesystem::path m_workingDir;
		bool m_gameFilesOnly = false;

		bool m_debugUpdate = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_MENU) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);

		Arguments();

		void Parse();

		[[nodiscard]] std::wstring GetHelpMessage() const;

		[[nodiscard]] std::set<DWORD> GetTargetPidList() const;
	};
}
