#include "pch.h"
#include "MainApp/Modding/GamePause.h"

#include "MainApp/App.h"

namespace XivAlexander::Apps::MainApp::Features::Modding {
	GamePause::GamePause(App& app)
		: m_resume(Utils::Win32::Event::Create()) {
		const auto stalled = Utils::Win32::Event::Create();
		m_staller = Utils::Win32::Thread(L"Staller", [&app, stalled, resume = m_resume] {
			const auto signalOnExit = xivres::util::on_dtor([stalled] { stalled.Set(); });
			app.RunOnGameLoop([stalled, resume] {
				stalled.Set();
				resume.Wait();
			});
		});
		try {
			(void)stalled.Wait(false, {m_staller});
		} catch (...) {
			m_resume.Set();
			m_staller.Wait();
			throw;
		}
	}

	GamePause::~GamePause() {
		m_resume.Set();
		if (m_staller)
			m_staller.Wait();
	}
}
