#pragma once

#include <xivres/util.on_dtor.h>

#include "MainApp/Windows/GridView.h"
#include "Utils/Win32/Closeable.h"
#include "Utils/Win32/LoadedModule.h"

namespace XivAlexander {
	struct ToggledPath;
	class Config;
	class ConfigGroup;
	class ConfigItemBase;
	class ConfigNode;
	template<typename T> class ConfigItem;
	struct FontReplacementFamilyFont;
}

namespace XivAlexander::Apps::MainApp::Features::Modding {
	struct NestedTtmp;
}

namespace XivAlexander::Apps::MainApp {
	class App;
}

namespace XivAlexander::Apps::MainApp::Window {
	class ConfigWindow;

	enum class LaunchMode {
		Restart,
		NewInstance,
	};

	struct RestartChoiceState {
		bool Checked = false;
		bool Enabled = false;
	};

	/// Tree-and-page view of status and runtime configuration.
	class SettingsView {
	public:
		/// Host-managed restart options, keyed by menu command ID.
		struct RestartChoices {
			std::function<RestartChoiceState(UINT commandId)> GetState;
			std::function<void(UINT commandId)> Choose;
			std::function<void(LaunchMode mode)> Launch;
		};

	private:
		struct Row;
		struct PopupMenuItem;
		using Font = Utils::Win32::Closeable<HFONT, DeleteObject>;
		using Theme = Utils::Win32::Closeable<HTHEME, CloseThemeData>;

		enum class ChoiceKind {
			Radio,
			Check,
		};

		enum class SelectionMode {
			Single,
			Multi,
		};

		/// An item without a label is shown with its key.
		struct ItemInfo {
			UINT LabelId = 0;
			UINT MenuId = 0;
			UINT MenuCommand = 0;
			const wchar_t* FixedLabel = nullptr;
			UINT DescriptionId = 0;
			UINT TooltipId = 0;
			bool Hidden = false;
			bool VersionSensitive = false;

			// Shown on its parent's page under a heading instead of in the tree.
			bool Inline = false;
			// Checkbox item used as an inline group's heading.
			const ConfigItemBase* HeadingItem = nullptr;
			// Lays out descriptionless checkboxes side by side.
			bool Flow = false;
			// Placed in a tab at the end of its page.
			bool Tabbed = false;
			bool AfterInlineGroups = false;
			// Placed inline after the preceding checkbox with its label as the unit.
			bool BesideCheck = false;
			// Top-of-page buttons as (label string ID or 0 for menu text, owner command ID).
			std::vector<std::pair<UINT, UINT>> Actions;
			const ConfigNode* AppendNode = nullptr;
			UINT AppendHeadingId = 0;
			UINT AppendDescriptionId = 0;
			UINT NoteId = 0;
			// Live status text shown beside a checkbox in the weak color.
			std::function<std::wstring()> Status;

			enum class FileKind : uint8_t { None, Dll } PickFiles = FileKind::None;
		};

		App& m_app;
		const std::shared_ptr<Config> m_config;

		const HWND m_hWndOwner;
		const std::function<double()> m_getZoom;
		const std::function<bool()> m_isDarkMode;
		const std::function<void(HDC, const RECT&)> m_paintStatus;
		const RestartChoices m_restartChoices;

		HWND m_hWnd{};
		std::optional<int> m_dividerDragOffset;
		std::optional<int> m_draggedTreeWidth;  // In pixels at 96 DPI, saved to config on release.
		HWND m_hStatus{};

		HWND m_hTree{};
		HWND m_hPage{};
		HWND m_hTooltip{};  // Shared tooltip for "(?)" buttons (hover and tracked click/focus).
		HWND m_trackedHelp{};
		bool m_populatingTree = false;
		Font m_font;
		Font m_boldFont;
		Font m_strikeFont;
		Font m_underlineFont;
		double m_fontZoom = 0;
		Theme m_buttonTheme;
		Utils::Win32::Brush m_backgroundBrush;
		Utils::Win32::Brush m_backgroundWeakBrush;
		Utils::Win32::LoadedModule m_richEditModule;

		std::map<const ConfigItemBase*, ItemInfo> m_itemInfo;

		struct TreeNode {
			enum class NodeKind {
				Groups,
				Status,
				PatchCodes,
				Restart,
				FramerateLocking,
				FontFamily,
				TtmpFolder,
				TtmpPack,
			};

			NodeKind Kind = NodeKind::Groups;

			// Uses LabelId, then MenuPosition, then the first group's label.
			UINT LabelId = 0;
			int MenuPosition = -1;

			// Empty Groups delegates the page to the first child.
			std::vector<const ConfigGroup*> Groups;
			bool Headings = false;

			// Single-group nodes prepend non-inline subgroups before these children.
			std::vector<TreeNode> Children;

			std::string Family;

			// Empty for the root TexTools ModPacks folder.
			std::filesystem::path TtmpPath;

			std::function<void()> AddFirst;
			std::function<void()> AddLast;
		};
		std::vector<TreeNode> m_tree;

		struct TtmpPage;
		bool m_listeningToTtmps = false;
		std::vector<std::filesystem::path> m_ttmpNodePaths;
		std::set<std::filesystem::path> m_ttmpDisabled;
		std::vector<std::filesystem::path> m_ttmpPagePacks;
		std::shared_ptr<TtmpPage> m_ttmpPage;
		std::wstring m_ttmpFilter;
		std::filesystem::path m_ttmpPackToSelect;
		std::filesystem::path m_ttmpToReselect;
		bool m_ttmpRenameAfterSelect = false;
		bool m_ttmpRenameAfterReselect = false;
		std::vector<std::string> m_fontFamilies;
		// Key is the English family name. Display is localized and disambiguated with Key if needed.
		struct SystemFontFamily {
			std::wstring Key;
			std::wstring Display;
		};
		std::vector<SystemFontFamily> m_systemFontFamilies;
		int m_systemFontFamiliesLanguage = -1;  // Ui.Language value cached for (-1 before first read).
		std::filesystem::path m_fontPresetFolder;

		// Background region/version detection for additional game folders, cached per resolved path.
		struct GameDirectoryDetection;
		std::shared_ptr<GameDirectoryDetection> m_gameDirectories;

		struct TextTransformationInfo {
			std::wstring Name;
			std::wstring Description;
		};
		std::map<std::filesystem::path, TextTransformationInfo> m_textTransformationInfo;

		const TreeNode* m_pNode{};
		std::vector<std::unique_ptr<ConfigWindow>> m_patchCodeEditors;
		std::vector<std::unique_ptr<Row>> m_rows;
		std::vector<ConfigItemBase*> m_deferredTabbed;
		std::map<const ConfigItemBase*, int> m_activeTabs;
		xivres::util::on_dtor::multi m_rowCleanup;
		int m_scrollY = 0;
		int m_pageFreezes = 0;
		int m_modalDepth = 0;
		bool m_pendingPopulateTree = false;
		bool m_pendingTtmpSetsChanged = false;
		bool m_pendingRebuildPage = false;
		std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

		struct CooldownSample {
			uint64_t DurationUs;
			int64_t DriftUs;
		};
		std::deque<CooldownSample> m_cooldownHistory;
		xivres::util::on_dtor m_cooldownListener;
		xivres::util::on_dtor m_crowdFixListener;
		int m_contentHeight = 0;

		xivres::util::on_dtor::multi m_cleanup;

	public:
		SettingsView(App& app, HWND hWndParent, HWND hWndOwner, std::function<double()> getZoom, std::function<bool()> isDarkMode, std::function<void(HDC, const RECT&)> paintStatus, RestartChoices restartChoices);
		SettingsView(const SettingsView&) = delete;
		SettingsView& operator=(const SettingsView&) = delete;
		~SettingsView();

		[[nodiscard]] HWND Handle() const { return m_hWnd; }

		/// Posted to run after the current control notification completes.
		void ApplyLanguage();
		void ApplyTheme();

		void CommitTypedText();

		void InvalidateStatus() const;

	private:
		void RefreshRowStatuses();

		void InitializeItemInfo();

		LRESULT PageProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
		void OnPageCommand(int controlId, int notification);
		std::optional<LRESULT> OnControlColor(UINT uMsg, HDC hdc, HWND hControl);

		void PopulateTree();
		void ExpandTree(std::vector<TreeNode>& nodes) const;
		[[nodiscard]] std::wstring GetNodeLabel(const TreeNode& node) const;
		void ClearRows();
		[[nodiscard]] xivres::util::on_dtor FreezePage();
		[[nodiscard]] xivres::util::on_dtor DeferPageRebuild();
		void ShowPopupMenu(POINT ptScreen, const std::vector<PopupMenuItem>& items, UINT flags = TPM_RIGHTBUTTON);
		void ShowPage(const TreeNode* pNode);
		void ListenToCrowdFix();
		void AddGroupSection(const ConfigGroup& group, bool heading);
		void AddGroupRows(const ConfigNode& node);
		void AddPatchCodeRows();
		void AddRestartRows();
		void AddSessionRows();
		void BeginSessionRename(Row& row, const std::string& alias);

		void LaunchSession(const std::string& alias, LaunchMode mode, const std::wstring& label);
		void AddFramerateLockingRows();
		void CreateValueRow(const std::wstring& label, std::function<std::wstring()> getText);
		void CreateNumberRow(const std::wstring& label, std::function<std::wstring()> getText, std::function<void(const std::wstring&)> setText);
		void CreateComboRow(const std::wstring& label, const std::vector<std::wstring>& choices, std::function<int()> getChoice, std::function<void(int)> setChoice);
		void CreateListRow(const std::wstring& label, const std::wstring& buttonLabel, std::function<std::vector<std::wstring>()> getItems, std::function<void()> onButton);
		void CreateChoiceRow(const std::wstring& label, bool enabled, std::function<bool()> isChosen, std::function<void()> choose, ChoiceKind kind = ChoiceKind::Radio, int flowGroup = 0);
		void CreateRow(ConfigItemBase& item);
		void CreateHeadingRow(const std::wstring& text);
		void CreateHeadingRow(const std::wstring& text, const std::wstring& checkLabel, bool enabled, std::function<bool()> isChecked, std::function<void()> toggle,
			const std::wstring& linkLabel = {}, std::function<void()> link = {});
		void CreateNoteRow(const std::wstring& text);
		void AddHelp(size_t rowIndex, const std::wstring& text);
		void AddHelp(size_t rowIndex, UINT tooltipId);
		void ShowHelp(HWND hHelp);
		void HideHelp();
		void AddTabbedRows();
		void CreateRichTextRow(const std::wstring& text);
		void CreateEnabledRow(std::function<bool()> isChecked, std::function<void()> toggle, std::vector<std::pair<std::wstring, std::function<void()>>> actions);
		void CreateActionRow(std::vector<std::pair<std::wstring, std::function<void()>>> buttons);
		GridView& CreateGridRow(const std::wstring& label, UINT descriptionId, int height, std::vector<GridView::Column> columns, GridView::Source source);
		GridView& CreateListGridRow(ConfigItemBase& item, UINT descriptionId, int height, std::vector<GridView::Column> columns, GridView::Source source);
		template<typename T> void PostOnChange(T& source, UINT message);
		void CreateSliderRow(const std::wstring& label, double minimum, double maximum, double step, std::function<double()> getValue, std::function<void(double)> setValue, bool applyOnRelease = false);
		bool CreateSpecialRows(const ConfigItemBase& item);
		void AddPathReplacementRows();
		void AddPathFilterRows();
		void AddFallbackPriorityRows();
		void AddForcedLanguageRows();
		void AddChoicesFileRows();
		void AddDirectoryListRows(ConfigItem<std::vector<ToggledPath>>& item, std::vector<ToggledPath> defaults, UINT descriptionId);
		void AddSqpackRootRows();
		void AddTextTransformationRows();
		void AddEdgeRows();
		void AddSubpixelRows();
		void AddAtlasRows();
		void AddFontFamilyRows(const std::string& family);
		[[nodiscard]] RECT GetDividerRect() const;
		void DragWindow() const;
		void ListenToTtmps();
		bool AttachTtmpNodes(bool force);
		void SelectNode(const std::function<bool(const TreeNode&)>& predicate);
		void OnTtmpSetsChanged();
		void AddTtmpFolderRows(const std::filesystem::path& folder);
		void FilterTtmps();
		void AddTtmpPackRows(const std::filesystem::path& path);
		void AddTtmpProfileRow();
		[[nodiscard]] std::shared_ptr<Features::Modding::NestedTtmp> FindTtmp(const std::filesystem::path& path) const;
		bool RunTtmpOperation(const std::function<void()>& operation, std::filesystem::path reselect = {});
		void ShowTtmpMoveMenu(std::vector<std::shared_ptr<Features::Modding::NestedTtmp>> items);
		void MoveTtmpToNewFolder(const std::vector<std::shared_ptr<Features::Modding::NestedTtmp>>& items);
		void RenameTtmpInTree(const std::filesystem::path& path);
		void RenameShownTtmp();
		void AddTtmpDetailRows(const std::shared_ptr<Features::Modding::NestedTtmp>& pack);
		void SetTtmpEnabled(Features::Modding::NestedTtmp& nestedTtmp, bool enabled);
		void ChooseTtmpOption(const std::shared_ptr<Features::Modding::NestedTtmp>& pack, size_t pageIndex, size_t groupIndex, size_t optionIndex, SelectionMode selectionMode);
		void DeleteTtmps(const std::vector<std::shared_ptr<Features::Modding::NestedTtmp>>& packs);
		void TruncateRows(size_t count);
		const std::filesystem::path& GetFontPresetFolder();
		[[nodiscard]] std::vector<std::wstring> ListPresets();
		/// Prompts to import or use in place when outside the presets folder.
		std::optional<std::string> ChooseFontPreset();
		const std::vector<SystemFontFamily>& ListSystemFontFamilies();
		[[nodiscard]] std::wstring SystemFontDisplayName(const std::string& key);
		[[nodiscard]] std::wstring SystemFontKey(const std::wstring& typed);
		std::optional<FontReplacementFamilyFont> ChooseSystemFont(const FontReplacementFamilyFont& current);
		bool RenamePatchCode(const std::filesystem::path& path, const std::wstring& text);
		bool RenamePatchCodeName(const std::filesystem::path& path, const std::string& digest, const std::wstring& text);
		void DeletePatchCode(const std::string& digest, const std::filesystem::path& path);
		void OpenPatchCodeEditor(const std::wstring& name, const std::filesystem::path& path);
		void CreatePatchCode();
		HWND CreateRowControl(int part, DWORD exStyle, LPCWSTR className, const std::wstring& text, DWORD style, std::optional<size_t> rowIndex = std::nullopt);
		void AddDescription(size_t rowIndex, UINT descriptionId);
		void RefreshRows();
		void LayoutPage();
		void ScrollPageTo(int y);
		void ScrollIntoView(HWND hControl);

		LRESULT ContainerProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
		LRESULT StatusProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
		void Layout();
		void RefreshTheme();

		[[nodiscard]] double GetZoom() const { return m_getZoom(); }
		[[nodiscard]] bool IsDarkModeEnabled() const { return m_isDarkMode(); }

		void UpdateFont(double zoom);
		void ApplyThemeToControl(HWND hControl) const;

		[[nodiscard]] const ItemInfo* FindItemInfo(const ConfigItemBase& item) const;
		[[nodiscard]] std::wstring GetMenuText(UINT menuId, UINT commandId) const;
		[[nodiscard]] std::wstring GetTopLevelMenuText(int position) const;
		[[nodiscard]] std::wstring GetItemLabel(const ConfigItemBase& item) const;
	};
}
