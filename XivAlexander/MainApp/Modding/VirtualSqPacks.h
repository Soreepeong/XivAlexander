#pragma once

#include <mutex>

#include <xivres/stream.h>
#include <xivres/sqpack.h>
#include "MainApp/Modding/NestedTtmp.h"

#include <xivres/util.listener_manager.h>

namespace XivAlexander::Apps::MainApp {
	class App;
}

namespace XivAlexander::Apps::MainApp::Window {
	class ProgressPopupWindow;
}

namespace XivAlexander::Apps::MainApp::Features::Modding {
	class SqpackRebuildLock;

	class VirtualSqPacks {
		struct Implementation;
		const std::unique_ptr<Implementation> m_pImpl;

	public:
		/// \param hCancelEvent When signalled, the initial scan stops and the constructor throws.
		VirtualSqPacks(App& app, std::filesystem::path sqpackPath, SqpackRebuildLock& ioGate, HANDLE hCancelEvent = nullptr);
		~VirtualSqPacks();

		std::shared_ptr<xivres::stream> OpenStream(const std::filesystem::path& path);

		bool EntryExists(const xivres::path_spec& pathSpec) const;
		[[nodiscard]] std::string DescribeEntrySource(const xivres::path_spec& pathSpec) const;
		std::string FindFutureReservationFor(const xivres::path_spec& pathSpec) const;

		std::string ReserveCrossSqpack(const xivres::path_spec& requested, const xivres::path_spec& target) const;

		std::shared_ptr<NestedTtmp> GetTtmps() const;

		[[nodiscard]] std::unique_lock<std::recursive_mutex> LockTtmps() const;

		void AddNewTtmp(const std::filesystem::path& ttmpl, bool reflectImmediately);
		void DeleteTtmp(const std::filesystem::path& ttmpl, bool reflectImmediately = true);
		void RescanTtmp(Window::ProgressPopupWindow& progressWindow);
		void ApplyTtmpChanges(NestedTtmp& nestedTtmp, bool announce = true);

		// Call the tree-mutation methods below without LockTtmps, off the game's main thread. They pause the game, update Paths, and fire OnTtmpSetsChanged.

		[[nodiscard]] std::vector<std::filesystem::path> GetTtmpSearchDirectories() const;

		/// Keeps the item's place among its siblings.
		void RenameTtmp(const std::shared_ptr<NestedTtmp>& item, const std::wstring& newName);

		/// Moves items to the end of folderDir one by one, skipping items nested in another moved item.
		void MoveTtmps(const std::vector<std::shared_ptr<NestedTtmp>>& items, const std::filesystem::path& folderDir);

		/// Creates a folder in parentDir and moves items into it, removing the folder if nothing moves in.
		std::filesystem::path CreateTtmpFolder(const std::filesystem::path& parentDir, const std::wstring& name, const std::vector<std::shared_ptr<NestedTtmp>>& items = {});

		/// Saves child order to order.json. Later packs win when replacing the same file.
		/// \param children Every child of folder exactly once.
		void SetTtmpOrder(const std::shared_ptr<NestedTtmp>& folder, const std::vector<std::shared_ptr<NestedTtmp>>& children);

		xivres::util::listener_manager<Implementation, void> OnTtmpSetsChanged;
	};
}
