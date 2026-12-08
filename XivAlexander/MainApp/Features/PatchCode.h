#pragma once

namespace XivAlexander::Apps::MainApp::Features {
	class PatchCode {
		struct Implementation;
		std::unique_ptr<Implementation> m_pImpl;

	public:
		PatchCode();
		~PatchCode();
	};
}
