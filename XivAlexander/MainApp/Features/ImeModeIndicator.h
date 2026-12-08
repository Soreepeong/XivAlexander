#pragma once

namespace XivAlexander::Apps::MainApp::Features {
	/// Fixes the chat IME indicator and full-width mode for Korean and Chinese IMEs on non-KR/CN clients.
	class ImeModeIndicator {
		struct Implementation;
		const std::unique_ptr<Implementation> m_pImpl;

	public:
		ImeModeIndicator();
		~ImeModeIndicator();
	};
}
