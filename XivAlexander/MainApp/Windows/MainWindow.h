#pragma once

#include "Config.h"
#include "Game/CommandLine.h"
#include "Misc/GameInstallationDetector.h"
#include "MainApp/Windows/BaseWindow.h"

namespace XivAlexander::Apps::MainApp {
	class App;
}

namespace XivAlexander::Apps::MainApp::Window {
	class ConfigWindow;
	class SettingsView;
	class ProgressPopupWindow;
	enum class LaunchMode;
	struct RestartChoiceState;

	class MainWindow : public BaseWindow {
		struct Lifetime {
			std::mutex Mtx;
			MainWindow* Window;

			explicit Lifetime(MainWindow* window) : Window(window) {}
		};

		App& m_app;
		const std::function<void()> m_triggerUnload;
		const uint32_t m_uTaskbarRestartMessage;
		const std::shared_ptr<Lifetime> m_lifetime = std::make_shared<Lifetime>(this);

		std::unique_ptr<ConfigWindow> m_runtimeConfigEditor;
		std::unique_ptr<ConfigWindow> m_gameConfigEditor;
		std::unique_ptr<SettingsView> m_settingsView;

		std::filesystem::path m_path;
		Misc::GameInstallationDetector::GameReleaseInfo m_gameReleaseInfo;

		uint64_t m_lastTrayIconLeftButtonUp = 0;
		DWORD m_copiedLaunchCommandLineClipboardSequence = 0;

		bool m_bUseXivAlexander = true;
		bool m_bUseParameterObfuscation = false;
		bool m_bUseElevation;
		xivres::game_language m_gameLanguage = xivres::game_language::Unspecified;
		xivres::game_publisher m_gameRegion = xivres::game_publisher::Unspecified;
		const XivAlexander::Game::CommandLine::ArgumentList m_launchParameters;

		std::mutex m_backgroundWorkerMtx;
		Utils::Win32::Thread m_backgroundWorkerThread;
		std::shared_ptr<ProgressPopupWindow> m_backgroundWorkerProgressWindow;
		std::atomic<bool> m_ttmpRescanPending = false;  // Queued while the worker is busy and run when it finishes.

		// Submenu 0 is used for the tray menu and appended to the window system menu.
		Utils::Win32::Menu m_menu;
		std::vector<UINT> m_systemMenuCommands;

		xivres::util::on_dtor::multi m_cleanup;
		xivres::util::on_dtor m_cleanupFramerateLockDialog;

	public:
		MainWindow(App& app, std::function<void()> unloadFunction);
		~MainWindow() override;

		void ShowContextMenu(const BaseWindow* parent = nullptr) const;

		[[nodiscard]] bool IsDialogLike() const override;

	protected:
		void ApplyLanguage(WORD languageId) final;
		std::vector<std::filesystem::path> ResolveDirectories(const std::vector<std::filesystem::path>& configured) const;
		std::filesystem::path ResolvePrimaryDirectory(const std::vector<std::filesystem::path>& configured, const wchar_t* defaultName) const;
		void EnsureAndOpenDirectory(const std::filesystem::path& path);

		LRESULT WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) override;
		void OnLayout(double zoom, double width, double height, int resizeType) override;
		void OnDestroy() override;
		void OnThemeChanged() override;
		void PaintStatus(HDC hdc, const RECT& rect) const;
		void RegisterTrayIcon();
		void HideToTray();
		void RemoveTrayIcon();

		void RepopulateMenu();
		void RepopulateSystemMenu();
		LRESULT OnSysCommand(WPARAM commandId, short xPos, short yPos) override;
		void SetMenuStates() const;

		void OnCommand_Menu_File(int menuId);

		[[nodiscard]] std::filesystem::path GameExecutablePath() const;
		bool WarnIfLaunchParametersMissing();
		[[nodiscard]] std::wstring MakeLaunchArguments() const;
		void CopyLaunchCommandLine();
		void ClearCopiedLaunchCommandLine();
		void AskRestartGame();
		void LaunchGame(LaunchMode mode);
		void OnCommand_Menu_Restart(int menuId);
		void ChooseForRestart(UINT commandId);
		[[nodiscard]] RestartChoiceState GetRestartChoiceState(UINT commandId) const;

		void OnCommand_Menu_Network(int menuId);

		void OnCommand_Menu_Modding(int menuId);

		[[nodiscard]] std::vector<std::filesystem::path> ChooseFileToOpen(std::span<const COMDLG_FILTERSPEC> fileTypes, UINT nTitleResId) const;
		std::string InstallTtmp(const std::filesystem::path& path, ProgressPopupWindow& progressWindow);
		std::pair<std::filesystem::path, std::string> InstallAnyFile(const std::filesystem::path& path, ProgressPopupWindow& progressWindow);
		void InstallMultipleFiles(const std::vector<std::filesystem::path>& paths);

		void OnCommand_Menu_Configure(int menuId);
		void CheckUpdatedOpcodes(bool showResultMessageBox);

		void OnCommand_Menu_View(int menuId);

		void OnCommand_Menu_Help(int menuId);
	};
}
