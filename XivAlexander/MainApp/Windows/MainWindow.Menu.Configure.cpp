#include "pch.h"
#include "MainApp/Windows/MainWindow.h"

#include "resource.h"
#include "XivAlexander.h"
#include "MainApp/Windows/ConfigWindow.h"
#include "MainApp/Windows/Dialog/FramerateLockingDialog.h"
#include "Misc/GameInstallationDetector.h"
#include "Misc/Logger.h"
#include "Utils/WinHttp.h"

namespace {
	enum class RemoteConfigUpdateResult {
		NotFound,
		NotChanged,
		Changed,
	};

	RemoteConfigUpdateResult UpdateConfigFromRemote(XivAlexander::BaseConfigRepository& repository, const std::string& url) {
		std::string prev;
		try {
			const auto prevFile = Utils::Win32::Handle::FromCreateFile(repository.GetConfigPath(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING);
			prev.resize(prevFile.GetFileSize());
			prevFile.Read(0, prev.data(), prev.size());
			prev = nlohmann::json::parse(prev).dump();
		} catch (...) {
			prev.clear();
		}

		std::string updated;
		{
			const auto response = Utils::Win32::WinHttp::Get(url);

			switch (static_cast<int>(response.StatusCode)) {
				case 200:
					updated = nlohmann::json::parse(response.Body).dump();
					break;

				case 404:
					return RemoteConfigUpdateResult::NotFound;

				default:
					throw std::runtime_error(XivAlexander::Config::Acquire()->Runtime.FormatStringResUtf8(IDS_ERROR_HTTP, response.StatusCode));
			}
		}

		if (updated == prev)
			return RemoteConfigUpdateResult::NotChanged;

		Utils::SaveToFile(repository.GetConfigPath(), updated);
		repository.Reload();
		return RemoteConfigUpdateResult::Changed;
	}

	size_t UpdatePatchCodesFromRemote(const std::filesystem::path& directory) {
		const auto listing = Utils::Win32::WinHttp::Get("https://api.github.com/repos/Soreepeong/XivAlexander/contents/StaticData/PatchCode?ref=main");
		if (listing.StatusCode != 200)
			throw std::runtime_error(XivAlexander::Config::Acquire()->Runtime.FormatStringResUtf8(IDS_ERROR_HTTP, listing.StatusCode));

		size_t changed = 0;
		for (const auto& item : nlohmann::json::parse(listing.Body)) {
			const auto name = item.value("name", "");
			if (item.value("type", "") != "file" || !name.ends_with(".json") || name.find_first_of("/\\:") != std::string::npos)
				continue;

			const auto response = Utils::Win32::WinHttp::Get(item.at("download_url").get<std::string>());
			if (response.StatusCode != 200)
				throw std::runtime_error(std::format("{}: {}", name, XivAlexander::Config::Acquire()->Runtime.FormatStringResUtf8(IDS_ERROR_HTTP, response.StatusCode)));
			const auto updated = nlohmann::json::parse(response.Body);

			const auto path = directory / xivres::util::unicode::convert<std::wstring>(name);
			try {
				if (Utils::ParseJsonFromFile(path) == updated)
					continue;
			} catch (...) {
			}
			Utils::SaveJsonToFile(path, updated);
			changed++;
		}
		return changed;
	}
}

void XivAlexander::Apps::MainApp::Window::MainWindow::OnCommand_Menu_Configure(int menuId) {
	switch (menuId) {
		case ID_CONFIGURE_EDITRUNTIMECONFIGURATION:
			if (m_runtimeConfigEditor && !m_runtimeConfigEditor->IsDestroyed())
				SetForegroundWindow(m_runtimeConfigEditor->Handle());
			else {
				m_runtimeConfigEditor.reset();
				m_runtimeConfigEditor = std::make_unique<ConfigWindow>(IDS_WINDOW_RUNTIME_CONFIG_EDITOR, &m_config->Runtime);
			}
			return;

		case ID_CONFIGURE_EDITOPCODECONFIGURATION:
			if (m_gameConfigEditor && !m_gameConfigEditor->IsDestroyed())
				SetForegroundWindow(m_gameConfigEditor->Handle());
			else {
				m_gameConfigEditor.reset();
				m_gameConfigEditor = std::make_unique<ConfigWindow>(IDS_WINDOW_OPCODE_CONFIG_EDITOR, &m_config->Game);
			}
			return;

		case ID_CONFIGURE_GAMEFIX_OPENDIRECTORY:
			EnsureAndOpenDirectory(m_config->PatchCode.GetDirectory());
			return;

		case ID_CONFIGURE_CHECKFORUPDATEDOPCODES:
			CheckUpdatedOpcodes(true);
			return;

		case ID_CONFIGURE_LOCKFRAMERATE:
			m_cleanupFramerateLockDialog = Dialog::FramerateLockingDialog::Show(m_app, m_hWnd);
			return;

		case ID_CONFIGURE_OPENCONFIGURATIONDIRECTORY:
			EnsureAndOpenDirectory(m_config->Init.ResolveConfigStorageDirectoryPath());
			return;

		case ID_CONFIGURE_RELOAD:
			m_config->Reload();
			return;
	}
}

void XivAlexander::Apps::MainApp::Window::MainWindow::CheckUpdatedOpcodes(bool showResultMessageBox) {
	void(Utils::Win32::Thread(L"CheckUpdatedOpcodes", [lifetime = m_lifetime, config = m_config, logger = m_logger, showResultMessageBox] {
		auto opcodes = RemoteConfigUpdateResult::NotFound;
		size_t patchCodesChanged = 0;
		std::string error;

		try {
			const auto releaseInfo = Misc::GameInstallationDetector::GetGameReleaseInfo();
			opcodes = UpdateConfigFromRemote(config->Game, std::format("https://raw.githubusercontent.com/Soreepeong/XivAlexander/main/StaticData/OpcodeDefinition/game.{}.{}.json", releaseInfo.CountryCode, releaseInfo.GameVersion));
			switch (opcodes) {
				case RemoteConfigUpdateResult::NotFound:
					logger->Log(LogCategory::General, "No updates to opcodes yet.");
					break;
				case RemoteConfigUpdateResult::NotChanged:
					logger->Log(LogCategory::General, "No updates to opcodes.");
					break;
				case RemoteConfigUpdateResult::Changed:
					logger->Log(LogCategory::General, "Opcodes updated.");
					break;
			}
		} catch (const std::exception& e) {
			logger->Format<LogLevel::Error>(LogCategory::General, "Opcode update check failed: {}", e.what());
			error = e.what();
		}

		try {
			patchCodesChanged = UpdatePatchCodesFromRemote(config->PatchCode.GetDirectory());
			if (patchCodesChanged) {
				config->PatchCode.Reload();
				logger->Format(LogCategory::General, "Patch codes updated ({} files).", patchCodesChanged);
			} else {
				logger->Log(LogCategory::General, "No updates to patch codes.");
			}
		} catch (const std::exception& e) {
			logger->Format<LogLevel::Error>(LogCategory::General, "Patch code update check failed: {}", e.what());
			if (error.empty())
				error = e.what();
		}

		if (!showResultMessageBox)
			return;

		std::lock_guard lock(lifetime->Mtx);
		if (!lifetime->Window)
			return;

		lifetime->Window->RunOnUiThread([hWnd = lifetime->Window->Handle(), config, opcodes, patchCodesChanged, error = std::move(error)] {
			if (!error.empty())
				Dll::MessageBoxF(hWnd, MB_OK | MB_ICONERROR, IDS_ERROR_UNEXPECTED, error);
			else if (opcodes == RemoteConfigUpdateResult::Changed || patchCodesChanged)
				Dll::MessageBoxF(hWnd, MB_OK, config->Runtime.FormatStringRes(IDS_OPCODEUPDATE_OK_CHANGED));
			else if (opcodes == RemoteConfigUpdateResult::NotFound)
				Dll::MessageBoxF(hWnd, MB_OK, config->Runtime.FormatStringRes(IDS_OPCODEUPDATE_ERROR_404));
			else
				Dll::MessageBoxF(hWnd, MB_OK, config->Runtime.FormatStringRes(IDS_OPCODEUPDATE_OK_NOTCHANGED));
		}, false);
	}, Utils::Win32::LoadedModule::LoadMore(Dll::Module())));
}
