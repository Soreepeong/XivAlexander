#include "pch.h"
#include "MainApp/Windows/MainWindow.h"

#include "resource.h"
#include "XivAlexander.h"
#include "MainApp/App.h"
#include "MainApp/Features/SocketHook.h"

void XivAlexander::Apps::MainApp::Window::MainWindow::OnCommand_Menu_Network(int menuId) {
	auto& config = m_config->Runtime;

	switch (menuId) {
		case ID_NETWORK_HIGHLATENCYMITIGATION_USELOGGING:
			config.NetworkTiming.UseHighLatencyMitigationLogging.Toggle();
			return;

		case ID_NETWORK_HIGHLATENCYMITIGATION_PREVIEWMODE:
			config.NetworkTiming.UseHighLatencyMitigationPreviewMode.Toggle();
			return;

		case ID_NETWORK_RESETALLCONNECTIONS:
			if (Dll::MessageBoxF(m_hWnd, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2, m_config->Runtime.GetStringRes(IDS_CONFIRM_RESET_ALL_CONNECTIONS)) == IDYES)
				m_app.RunOnGameLoop([this] { m_app.GetSocketHook().ResetAllConnections(); });
			return;
	}
}
