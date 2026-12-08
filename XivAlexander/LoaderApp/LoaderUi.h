#pragma once

#include "Utils/Win32/Closeable.h"

// Shared dialog helpers used by the loader without depending on Config or BaseWindow.
namespace XivAlexander::LoaderApp::Ui {
	class Strings {
		WORD m_langId;

	public:
		explicit Strings(WORD langId) : m_langId(langId) {}

		[[nodiscard]] WORD LangId() const { return m_langId; }

		[[nodiscard]] LPCWSTR operator()(UINT id) const;

		template<typename... TArgs>
		[[nodiscard]] std::wstring Format(UINT id, TArgs&&... args) const {
			return std::vformat((*this)(id), std::make_wformat_args(args...));
		}
	};

	[[nodiscard]] const DLGTEMPLATE* LoadDialogTemplate(UINT id, WORD langId);

	class DialogTheme {
		bool m_dark = false;
		Utils::Win32::Brush m_brush;

	public:
		[[nodiscard]] bool Dark() const { return m_dark; }

		void Apply(HWND hDlg, bool dark);

		// Handles WM_CTLCOLOR* and checkbox custom draw, returning a dialog proc result if handled.
		std::optional<INT_PTR> HandleMessage(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam) const;
	};

	void CenterOnMonitorOf(HWND hWnd, HWND hReference);

	[[nodiscard]] int MeasureTextWidth(HWND hControl);

	[[nodiscard]] std::wstring FormatSize(uint64_t bytes);

	// Shows a popup menu below hButton and returns the chosen command ID, or 0 if cancelled.
	[[nodiscard]] UINT TrackMenuUnder(HWND hButton, HMENU hMenu);
}
