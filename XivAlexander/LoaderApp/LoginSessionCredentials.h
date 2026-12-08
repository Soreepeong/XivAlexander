#pragma once

#include <string>
#include <vector>

#include <xivres/common.h>

// Reads Windows Credential Manager login sessions without depending on Config or MainApp.
namespace XivAlexander::LoaderApp::LoginSessionCredentials {
	inline constexpr auto CredentialTargetPrefix = L"XivAlexander/LoginSession/";

	struct StoredSession {
		std::wstring TargetName;
		std::string Alias;
		xivres::game_release_publisher Publisher = xivres::game_release_publisher::Unspecified;
	};

	std::vector<StoredSession> Enumerate();
}
