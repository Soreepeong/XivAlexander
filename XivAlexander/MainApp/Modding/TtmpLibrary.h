#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "MainApp/Modding/NestedTtmp.h"

namespace XivAlexander {
	class Config;
}

namespace XivAlexander::Misc {
	class Logger;
}

namespace XivAlexander::Apps::MainApp::Window {
	class ProgressPopupWindow;
}

namespace XivAlexander::Apps::MainApp::Features::Modding {
	class TtmpLibrary {
		const std::shared_ptr<Config> m_config;
		const std::shared_ptr<Misc::Logger> m_logger;
		const std::filesystem::path m_sqpackPath;
		std::shared_ptr<NestedTtmp> m_root;

	public:
		using Reservations = std::map<std::string, std::vector<std::pair<xivres::path_spec, uint32_t>>>;

		explicit TtmpLibrary(std::filesystem::path sqpackPath);
		~TtmpLibrary();

		[[nodiscard]] const std::shared_ptr<NestedTtmp>& Root() const { return m_root; }

		void Scan(Window::ProgressPopupWindow& progressWindow);
		void Rescan(Window::ProgressPopupWindow& progressWindow);
		[[nodiscard]] Reservations CollectReservations(Window::ProgressPopupWindow& progressWindow) const;

		NestedTtmp* Add(const std::filesystem::path& ttmplPath);
		void Delete(const std::filesystem::path& ttmplPath);
		void ReconcileFiles();
		void SaveChoices(NestedTtmp& ttmp) const;
		void ReloadChoices();

		[[nodiscard]] std::vector<std::filesystem::path> SearchDirectories() const;

		// Tree mutations require the tree lock and throw std::invalid_argument on invalid input. Rename and Move also require pack reads stopped.

		void ValidateRename(const NestedTtmp& item, const std::wstring& newName) const;

		/// Keeps the item's place among its siblings. \returns Whether anything changed.
		bool Rename(const std::shared_ptr<NestedTtmp>& item, const std::wstring& newName);

		void ValidateMove(const NestedTtmp& item, const std::filesystem::path& folderDir) const;

		/// Moves \p item to the end of \p folderDir (a folder, search directory, or empty subdirectory). \returns Whether anything changed.
		bool Move(const std::shared_ptr<NestedTtmp>& item, const std::filesystem::path& folderDir);

		/// The new directory shows up in the tree once something is moved into it. \returns Its path.
		std::filesystem::path CreateFolder(const std::filesystem::path& parentDir, const std::wstring& name) const;

		void ValidateOrder(const NestedTtmp& folder, const std::vector<std::shared_ptr<NestedTtmp>>& children) const;

		void SetOrder(const std::shared_ptr<NestedTtmp>& folder, const std::vector<std::shared_ptr<NestedTtmp>>& children);

	private:
		struct FolderChain {
			std::filesystem::path Root;
			// Directories from Root down to the folder, folder first (empty if Root).
			std::vector<std::filesystem::path> Dirs;
		};

		[[nodiscard]] std::string ResolveChoicesFileName() const;
		[[nodiscard]] bool IsDisabled(const std::filesystem::path& dir) const;

		void RescanTree(const std::filesystem::path& path, std::shared_ptr<NestedTtmp> parent, Window::ProgressPopupWindow& progressWindow);
		std::shared_ptr<NestedTtmp> AddFromTtmpl(const std::filesystem::path& ttmplPath, const std::shared_ptr<NestedTtmp>& parent);
		std::shared_ptr<NestedTtmp> FindContainer(const std::filesystem::path& ttmpl, bool create);
		std::shared_ptr<NestedTtmp> FindFolder(const FolderChain& chain, bool create);
		void ValidateMove(const NestedTtmp& item, const std::filesystem::path& folderDir, const std::optional<FolderChain>& chain) const;
		[[nodiscard]] std::optional<FolderChain> ResolveFolderChain(const std::filesystem::path& dir) const;
		[[nodiscard]] bool Contains(const NestedTtmp& item) const;
		[[nodiscard]] uint64_t LookupOrderIndex(const NestedTtmp& folder, const std::filesystem::path& name) const;
		void Relocate(NestedTtmp& item, const std::filesystem::path& newPath);

		void WriteOrder(const std::shared_ptr<NestedTtmp>& folder, const std::vector<std::shared_ptr<NestedTtmp>>& children);
		void AppendLast(const std::shared_ptr<NestedTtmp>& folder, const std::shared_ptr<NestedTtmp>& item);
		void ForgetMissingInOrder(const NestedTtmp& folder) const;
	};
}
