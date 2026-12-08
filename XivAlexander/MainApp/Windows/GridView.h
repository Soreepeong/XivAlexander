#pragma once

#include "Utils/Win32/Closeable.h"

namespace XivAlexander::Apps::MainApp::Window {
	/// Report list view with inline cell editing, checkboxes, and row reordering.
	class GridView {
	public:
		enum class CellKind {
			ReadOnly,
			Check,
			Text,
			ComboEdit,
			ComboChoice,
		};

		struct Column {
			std::wstring Title;
			CellKind Kind = CellKind::Text;
			int Width = 100;  // Width at 100% zoom, and minimum width for the fill column.
			bool Fill = false;  // Defaults to the last column if none is set.
			std::function<std::vector<std::wstring>(size_t row)> GetChoices;
		};

		struct Source {
			std::function<size_t()> GetRowCount;
			std::function<std::wstring(size_t row, size_t column)> GetText;
			std::function<std::wstring(size_t row, size_t column)> GetEditText;  // Initial editor text when different from GetText.
			std::function<bool(size_t row, size_t column)> GetChecked;
			std::function<bool(size_t row, size_t column)> IsEditable;  // Defaults to all non-read-only cells.

			// Return false to reject the edit.
			std::function<bool(size_t row, size_t column, const std::wstring& text)> SetText;
			std::function<void(size_t row, size_t column, bool checked)> SetChecked;

			// Moves a row to before index `to` (row count means end). Disables reordering when unset.
			std::function<void(size_t from, size_t to)> MoveRow;

			// Invoked on row double-click or Enter on non-editable cells. Defaults to editing.
			std::function<void(size_t row)> Activate;

			// Return true if handled. When set, single-click editing waits past the double-click time.
			std::function<bool(size_t row, size_t column)> DoubleClick;

			std::function<void(size_t row, POINT ptScreen)> ShowContextMenu;

			std::function<void(std::optional<size_t> row)> SelectionChanged;

			// Toggling a selected row's checkbox applies to all selected rows.
			bool MultiSelect = false;
			// Batch checkbox toggle. Falls back to per-row SetChecked.
			std::function<void(const std::vector<size_t>& rows, size_t column, bool checked)> SetCheckedRows;

			// Return true if handled.
			std::function<bool(UINT vk)> KeyDown;

			// Empty-state text. Call Refresh after it changes.
			std::function<std::wstring()> GetEmptyText;
		};

	private:
		using Brush = Utils::Win32::Brush;
		using Theme = Utils::Win32::Closeable<HTHEME, CloseThemeData>;

		const std::vector<Column> m_columns;
		const Source m_source;

		HWND m_hWnd{};
		HWND m_hList{};
		HFONT m_hFont{};
		double m_zoom = 1;
		bool m_dark = false;
		Brush m_backgroundBrush;
		Brush m_foregroundBrush;
		Theme m_buttonTheme;
		std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

		size_t m_row = 0;
		size_t m_column = 0;

		struct Editor {
			HWND Window{};
			HWND Input{};  // Keyboard target (the editor itself, or the edit child of an editable combo box).
			size_t Row{};
			size_t Column{};
		};
		std::optional<Editor> m_editor;
		bool m_endingEdit = false;
		std::optional<std::pair<size_t, size_t>> m_clickEditCell;  // Edited once the double-click timer expires.

		std::optional<size_t> m_dragRow;
		std::optional<size_t> m_dropBefore;  // Insertion index for the dragged row (row count means end).
		bool m_selectionChangePosted = false;

		HWND m_hTip{};
		std::optional<std::pair<size_t, size_t>> m_tipCell;
		std::wstring m_tipText;

	public:
		GridView(HWND hParent, UINT id, std::vector<Column> columns, Source source);
		GridView(const GridView&) = delete;
		GridView& operator=(const GridView&) = delete;
		~GridView();

		[[nodiscard]] HWND Handle() const { return m_hWnd; }
		[[nodiscard]] bool IsEditing() const { return m_editor.has_value(); }

		void Refresh();

		[[nodiscard]] std::optional<size_t> GetSelectedRow() const;
		[[nodiscard]] std::vector<size_t> GetSelectedRows() const;
		void Select(size_t row);
		void ClearSelection();
		void BeginEdit(size_t row, size_t column, std::optional<wchar_t> typed = std::nullopt);

		/// Cancels the edit if SetText refuses it.
		void CommitEdit();

		void ApplyTheme(bool dark);
		void SetZoom(double zoom, HFONT hFont);

	private:
		enum class EndEditMode {
			Cancel,
			Apply,  // Keeps editing if refused.
			ApplyOrCancel,  // Cancels on refusal when the editor is losing focus.
		};

		enum class EndDragMode {
			Cancel,
			Drop,
		};

		static LRESULT CALLBACK ListSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR ref);
		static LRESULT CALLBACK EditorSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR ref);
		LRESULT ContainerProc(UINT uMsg, WPARAM wParam, LPARAM lParam);
		LRESULT ListProc(UINT uMsg, WPARAM wParam, LPARAM lParam);
		LRESULT EditorProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
		std::optional<LRESULT> OnCustomDraw(NMLVCUSTOMDRAW& nmcd);

		bool EndEdit(EndEditMode mode);
		void CancelClickEdit();
		void MoveCurrent(size_t row, size_t column);
		void Toggle(size_t row, size_t column);
		void MoveRow(size_t from, size_t to);
		void UpdateColumnWidths();
		[[nodiscard]] bool IsEditable(size_t row, size_t column) const;
		[[nodiscard]] RECT GetCellRect(size_t row, size_t column) const;
		[[nodiscard]] std::optional<std::pair<size_t, size_t>> HitTest(POINT ptClient) const;
		[[nodiscard]] size_t GetDropTarget(POINT ptClient) const;
		void EndDrag(EndDragMode mode);
		void UpdateTip(POINT ptClient);
		void HideTip();
		[[nodiscard]] size_t GetRowCount() const { return m_source.GetRowCount ? m_source.GetRowCount() : 0; }
	};
}
