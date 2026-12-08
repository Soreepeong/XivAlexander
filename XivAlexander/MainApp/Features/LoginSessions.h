#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <xivres/util.listener_manager.h>

#include "Game/CommandLine.h"

namespace XivAlexander::Apps::MainApp::Features {
	class LoginSessions {
	public:
		static constexpr auto CredentialTargetPrefix = L"XivAlexander/LoginSession/";

		static constexpr UINT ReloadMessage = WM_APP + 0x100;

		struct Session {
			std::string Alias;
			XivAlexander::Game::CommandLine::ArgumentList Parameters;

			bool Expired = false;

			bool operator==(const Session&) const = default;
		};

		enum class RenameResult {
			Renamed,
			Unchanged,
			NotFound,
			InvalidAlias,
			AlreadyExists,
		};

	private:
		struct Implementation;
		std::unique_ptr<Implementation> m_pImpl;

		void NotifyChanged();
		RenameResult StoreLaunchSession(const std::string& newAlias);

	public:
		LoginSessions();
		~LoginSessions();

		xivres::util::listener_manager<LoginSessions, void> OnChange;

		[[nodiscard]] std::vector<Session> GetSessions() const;
		[[nodiscard]] size_t GetSelectedIndex() const;
		void Select(size_t index);

		void Reload(bool selectMostRecentlyWritten = false);

		/// Removes every session stored in Credential Manager, leaving the launch arguments session.
		/// Returns how many sessions were removed.
		size_t ForgetStoredSessions();

		/// Removes the session for the alias from Credential Manager.
		/// Returns whether it existed.
		bool ForgetStoredSession(const std::string& alias);

		/// Renames the session for the alias in Credential Manager while keeping the remaining stored fields.
		/// Throws on a Win32 error.
		RenameResult RenameStoredSession(const std::string& alias, const std::string& newAlias);

		[[nodiscard]] static std::optional<std::pair<std::string, XivAlexander::Game::CommandLine::ArgumentList>> GetMostRecentlyStoredArguments();

		void ApplySelectedTo(XivAlexander::Game::CommandLine::ArgumentList& args);
	};
}
