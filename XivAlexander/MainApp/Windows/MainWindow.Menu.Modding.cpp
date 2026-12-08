#include "pch.h"
#include "MainApp/Windows/MainWindow.h"

#include "resource.h"
#include "XivAlexander.h"
#include "MainApp/App.h"
#include "MainApp/Modding/ResourceOverrider.h"
#include "MainApp/Modding/VirtualSqPacks.h"
#include "MainApp/Windows/ProgressPopupWindow.h"

void XivAlexander::Apps::MainApp::Window::MainWindow::OnCommand_Menu_Modding(int menuId) {
	switch (menuId) {
		case ID_MODDING_TTMP_IMPORT: {
			const COMDLG_FILTERSPEC fileTypes[] = {
				{.pszName = m_config->Runtime.GetStringRes(IDS_FILTERSPEC_TTMP), .pszSpec = L"*.ttmp; *.ttmp2; *.mpl"},
				{.pszName = m_config->Runtime.GetStringRes(IDS_FILTERSPEC_ALLFILES), .pszSpec = L"*"},
			};
			const auto paths = ChooseFileToOpen(std::span(fileTypes), IDS_TITLE_IMPORT_TTMP);
			switch (paths.size()) {
				case 0:
					return;

				case 1: {
					ProgressPopupWindow progress(m_hWnd);
					progress.UpdateMessage(m_config->Runtime.GetStringRes(IDS_TITLE_IMPORTING));
					progress.Show();

					std::string resultMessage;
					std::string errorMessage;
					const auto adderThread = Utils::Win32::Thread(L"TTMP Importer", [&] {
						try {
							resultMessage = InstallTtmp(paths[0], progress);
						} catch (const std::exception& e) {
							errorMessage = e.what();
							progress.Cancel();
						}
						});

					while (WAIT_TIMEOUT == progress.DoModalLoop(100, { adderThread })) {
					}
					adderThread.Wait();

					if (!errorMessage.empty())
						Dll::MessageBoxF(m_hWnd, MB_OK | MB_ICONERROR, IDS_ERROR_UNEXPECTED, errorMessage);
					else if (!resultMessage.empty())
						Dll::MessageBoxF(m_hWnd, MB_OK | MB_ICONINFORMATION, xivres::util::unicode::convert<std::wstring>(resultMessage));
					return;
				}

				default:
					InstallMultipleFiles(paths);
			}

			return;
		}

		case ID_MODDING_TTMP_REFRESH: {
			std::lock_guard lock(m_backgroundWorkerMtx);
			if (m_backgroundWorkerThread) {
				m_ttmpRescanPending = true;
				return;
			}
			if (!m_app.GetResourceOverrider().GetVirtualSqPacks())
				return;

			m_backgroundWorkerThread = Utils::Win32::Thread(L"RescanTtmpOnOtherThread", [this] {
				{
					std::lock_guard lifetimeLock(m_lifetime->Mtx);
					if (!m_lifetime->Window)
						return;
				}

				const auto progressWindow = std::make_shared<ProgressPopupWindow>(nullptr);
				{
					std::lock_guard workerLock(m_backgroundWorkerMtx);
					m_backgroundWorkerProgressWindow = progressWindow;
				}

				std::string errorMessage;
				const auto workerThread = Utils::Win32::Thread(L"RescanTtmp", [&] {
					try {
						if (auto& sqpacks = m_app.GetResourceOverrider().GetVirtualSqPacks())
							sqpacks->RescanTtmp(*progressWindow);
					} catch (const std::exception& e) {
						errorMessage = e.what();
						progressWindow->Cancel();
					}
					});

				progressWindow->UpdateMessage(m_config->Runtime.GetStringRes(IDS_TITLE_DISCOVERINGFILES));
				// A rescan is usually quick enough that showing this at once only flashes it.
				progressWindow->Show(std::chrono::seconds(3));
				while (WAIT_TIMEOUT == progressWindow->DoModalLoop(100, { workerThread })) {
				}
				workerThread.Wait();

				{
					std::lock_guard workerLock(m_backgroundWorkerMtx);
					m_backgroundWorkerProgressWindow.reset();
					m_backgroundWorkerThread = nullptr;
				}

				if (!errorMessage.empty()) {
					RunOnUiThread([this, errorMessage = std::move(errorMessage)] {
						Dll::MessageBoxF(m_hWnd, MB_OK | MB_ICONERROR, IDS_ERROR_UNEXPECTED, errorMessage);
					}, false);
				}
				if (m_ttmpRescanPending.exchange(false))
					PostMessageW(m_hWnd, WM_COMMAND, ID_MODDING_TTMP_REFRESH, 0);
				});
			return;
		}
	}
}
