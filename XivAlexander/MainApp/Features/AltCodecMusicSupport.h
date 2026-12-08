#pragma once

#include <memory>

namespace XivAlexander::Apps::MainApp::Features {
	class AltCodecMusicSupport {
		struct Implementation;
		std::unique_ptr<Implementation> m_pImpl;

	public:
		AltCodecMusicSupport();
		~AltCodecMusicSupport();

		void Enable();
		void Disable();
	};
}
