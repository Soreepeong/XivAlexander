#include "pch.h"
#include "MainApp/Windows/MainWindow.h"
#include "MainApp/Windows/MainWindow.Internal.h"

#include "Utils/Win32/Resource.h"

#include "resource.h"
#include "XivAlexander.h"

namespace {
	// First command ID added to the window menu, below SC_* (0xF000).
	constexpr UINT SystemMenuCommandBase = 0x1000;

	std::wstring GetMenuTextById(HMENU hParentMenu, UINT commandId) {
		std::wstring res(static_cast<size_t>(1) + GetMenuStringW(hParentMenu, commandId, nullptr, 0, MF_BYCOMMAND), '\0');
		GetMenuStringW(hParentMenu, commandId, res.data(), static_cast<int>(res.size()), MF_BYCOMMAND);
		return res;
	}
}

void XivAlexander::Apps::MainApp::Window::MainWindow::RepopulateMenu() {
	if (GetWindowThreadProcessId(m_hWnd, nullptr) != GetCurrentThreadId()) {
		PostMessageW(m_hWnd, WmRepopulateMenu, 0, 0);
		return;
	}

	auto menu = Utils::Win32::Menu(Dll::Module(), RT_MENU, MAKEINTRESOURCE(IDR_TRAY_MENU), m_config->Runtime.GetLangId());

	const auto title = std::format(L"{}: {}, {}, {}",
		m_config->Runtime.GetStringRes(IDS_APP_NAME), GetCurrentProcessId(), m_gameReleaseInfo.CountryCode, m_gameReleaseInfo.GameVersion);
	ModifyMenuW(menu, ID_FILE_CURRENTINFO, MF_BYCOMMAND, ID_FILE_CURRENTINFO, title.c_str());

	// Keep only the File submenu. The settings view covers the rest.
	while (GetMenuItemCount(menu) > 1)
		DeleteMenu(menu, 1, MF_BYPOSITION);
	m_menu = std::move(menu);

	RepopulateSystemMenu();
}

void XivAlexander::Apps::MainApp::Window::MainWindow::RepopulateSystemMenu() {
	// Reset to the stock window menu. Commands step by 16 because Windows reserves the low 4 bits.
	GetSystemMenu(m_hWnd, TRUE);
	const auto hSystemMenu = GetSystemMenu(m_hWnd, FALSE);
	const auto hFileMenu = GetSubMenu(m_menu, 0);
	m_systemMenuCommands.clear();
	if (!hSystemMenu || !hFileMenu)
		return;

	AppendMenuW(hSystemMenu, MF_SEPARATOR, 0, nullptr);
	for (int i = 0, count = GetMenuItemCount(hFileMenu); i < count; ++i) {
		const auto commandId = GetMenuItemID(hFileMenu, i);
		if (commandId == ID_FILE_CURRENTINFO)
			continue;
		if (commandId == 0 || commandId == static_cast<UINT>(-1)) {
			if (!m_systemMenuCommands.empty())
				AppendMenuW(hSystemMenu, MF_SEPARATOR, 0, nullptr);
			continue;
		}
		m_systemMenuCommands.push_back(commandId);
		AppendMenuW(hSystemMenu, MF_STRING, SystemMenuCommandBase + (m_systemMenuCommands.size() - 1) * 16, GetMenuTextById(hFileMenu, commandId).c_str());
	}
}

LRESULT XivAlexander::Apps::MainApp::Window::MainWindow::OnSysCommand(WPARAM commandId, short xPos, short yPos) {
	const auto id = commandId & 0xFFF0;
	if (id >= SystemMenuCommandBase && (id - SystemMenuCommandBase) / 16 < m_systemMenuCommands.size()) {
		SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(m_systemMenuCommands[(id - SystemMenuCommandBase) / 16], 0), 0);
		return 0;
	}
	return BaseWindow::OnSysCommand(commandId, xPos, yPos);
}

void XivAlexander::Apps::MainApp::Window::MainWindow::SetMenuStates() const {
	const auto hMenu = static_cast<HMENU>(m_menu);
	const auto& config = m_config->Runtime;

	Utils::Win32::SetMenuState(hMenu, ID_FILE_SHOWCONTROLWINDOW, config.Ui.MainWindow.Show, true);
	Utils::Win32::SetMenuState(hMenu, ID_FILE_SHOWLOGGINGWINDOW, config.Ui.LogWindow.Show, true);
	if (const auto hSystemMenu = GetSystemMenu(m_hWnd, FALSE)) {
		for (size_t i = 0; i < m_systemMenuCommands.size(); ++i) {
			const auto state = GetMenuState(hMenu, m_systemMenuCommands[i], MF_BYCOMMAND);
			if (state == static_cast<UINT>(-1))
				continue;
			const auto id = static_cast<UINT>(SystemMenuCommandBase + i * 16);
			CheckMenuItem(hSystemMenu, id, MF_BYCOMMAND | (state & MF_CHECKED ? MF_CHECKED : MF_UNCHECKED));
			EnableMenuItem(hSystemMenu, id, MF_BYCOMMAND | (state & (MF_DISABLED | MF_GRAYED) ? MF_GRAYED : MF_ENABLED));
		}
	}
}

void XivAlexander::Apps::MainApp::Window::MainWindow::ShowContextMenu(const BaseWindow* parent) const {
	if (!parent)
		parent = this;

	SetMenuStates();
	POINT curPoint;
	GetCursorPos(&curPoint);

	BOOL result;

	{
		const auto temporaryFocus = parent->WithTemporaryFocus();
		result = TrackPopupMenu(
			GetSubMenu(m_menu, 0),
			TPM_RETURNCMD | TPM_NONOTIFY,
			curPoint.x,
			curPoint.y,
			0,
			parent->Handle(),
			nullptr
		);
	}

	if (result)
		SendMessageW(m_hWnd, WM_COMMAND, MAKEWPARAM(result, 0), 0);
}
