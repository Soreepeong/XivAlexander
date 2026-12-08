#pragma once

#include <memory>

namespace XivAlexander::Apps::MainApp {
	class App;
}

namespace XivAlexander::Apps::MainApp::Features {
	/// Prevents merged text from being sent to the server.
	/// Rewrites chat links back to the game language and holds any remaining merged text for confirmation.
	class OutgoingText {
		struct Implementation;
		const std::unique_ptr<Implementation> m_pImpl;

	public:
		/// Rewriting chat hooks the game and requires version-sensitive features. Network inspection does not.
		OutgoingText(App& app, bool rewriteChat);
		~OutgoingText();
	};
}
