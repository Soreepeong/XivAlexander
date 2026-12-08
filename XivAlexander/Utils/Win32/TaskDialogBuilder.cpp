#include "pch.h"
#include "Utils/Win32/TaskDialogBuilder.h"

Utils::Win32::TaskDialog::TaskDialog() = default;

Utils::Win32::TaskDialog::Result Utils::Win32::TaskDialog::Show() {
	m_dialogConfig.lpCallbackData = reinterpret_cast<LONG_PTR>(this);
	m_dialogConfig.pfCallback = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LONG_PTR refData) -> HRESULT {
		return reinterpret_cast<TaskDialog*>(refData)->TaskDialogProc(hwnd, msg, wParam, lParam);
	};

	Result result{};
	if (const auto hr = TaskDialogIndirect(&m_dialogConfig, &result.Button, nullptr, nullptr);
		FAILED(hr))
		throw Error(_com_error(hr));
	return result;
}

HRESULT Utils::Win32::TaskDialog::TaskDialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	m_currentHwnd = hwnd;

	switch (msg) {
		case TDN_BUTTON_CLICKED: {
			if (const auto it = std::ranges::find_if(m_buttons, [wParam](const auto& r) { return r.Id == static_cast<int>(wParam); }); it != m_buttons.end() && it->Callback)
				return it->Callback(*this);
			break;
		}
		case TDN_CREATED: {
			if (OnCreated)
				OnCreated(*this);
			break;
		}
		case TDN_DESTROYED: {
			if (OnDestroyed)
				OnDestroyed(*this);
			m_currentHwnd = nullptr;
			break;
		}
		case TDN_TIMER: {
			if (OnTimer)
				return OnTimer(*this, static_cast<DWORD>(wParam));
			break;
		}
	}
	return S_OK;
}

Utils::Win32::TaskDialog Utils::Win32::TaskDialog::Builder::Build() {
	if (m_dialog.m_mainIcon.Icon) {
		m_dialog.m_dialogConfig.hMainIcon = m_dialog.m_mainIcon.Icon;
		m_dialog.m_dialogConfig.dwFlags |= TDF_USE_HICON_MAIN;
	} else {
		m_dialog.m_dialogConfig.pszMainIcon = m_dialog.m_mainIcon.IconRes;
		m_dialog.m_dialogConfig.dwFlags &= ~TDF_USE_HICON_MAIN;
	}

	m_dialog.m_dialogConfig.pszWindowTitle = m_dialog.m_windowTitle.StringRes ? m_dialog.m_windowTitle.StringRes : m_dialog.m_windowTitle.Text.c_str();
	m_dialog.m_dialogConfig.pszMainInstruction = m_dialog.m_mainInstruction.StringRes ? m_dialog.m_mainInstruction.StringRes : m_dialog.m_mainInstruction.Text.c_str();
	m_dialog.m_dialogConfig.pszContent = m_dialog.m_content.StringRes ? m_dialog.m_content.StringRes : m_dialog.m_content.Text.c_str();
	m_dialog.m_dialogConfig.pszFooter = m_dialog.m_footer.StringRes ? m_dialog.m_footer.StringRes : m_dialog.m_footer.Text.c_str();

	for (const auto& button : m_dialog.m_buttons)
		m_dialog.m_buttonBuffer.emplace_back(button.Id, button.Text.StringRes ? button.Text.StringRes : button.Text.Text.c_str());
	m_dialog.m_dialogConfig.cButtons = static_cast<UINT>(m_dialog.m_buttonBuffer.size());
	m_dialog.m_dialogConfig.pButtons = m_dialog.m_buttonBuffer.data();

	return std::move(m_dialog);
}
