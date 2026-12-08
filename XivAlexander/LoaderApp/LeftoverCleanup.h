#pragma once

#include <xivres/common.h>

// Clean up leftover files and saved sessions without following directory links.
namespace XivAlexander::LoaderApp::LeftoverCleanup {
	enum Item : uint32_t {
		Caches = 1 << 0,
		ProgramFiles = 1 << 1,
		Sessions = 1 << 2,
		Settings = 1 << 3,
		UserContent = 1 << 4,
	};

	struct Scope {
		std::filesystem::path ConfigDir;
		std::filesystem::path ProgramDir;

		// False when other regions remain installed, so only that region's sessions are offered.
		bool LastInstallation = true;

		// Region whose sessions to remove, or empty for all regions.
		std::optional<xivres::game_release_publisher> SessionsPublisher;

		bool IncludeUnknownSessions = true;

		[[nodiscard]] uint32_t OfferedItems() const;
	};

	struct Result {
		size_t SessionsRemoved = 0;
		size_t EntriesLeft = 0;
		std::wstring Error;
	};

	[[nodiscard]] size_t CountSessions(const Scope& scope);
	[[nodiscard]] uint64_t MeasureItem(const Scope& scope, Item item);

	// Requires COM initialized on the calling thread for Recycle Bin deletion.
	Result Perform(const Scope& scope, uint32_t items);

	// Returns chosen Item flags, or 0 if cancelled.
	uint32_t ShowDialog(HWND hParent, WORD langId, bool dark, const Scope& scope);
}
