#pragma once

#include <dxgi.h>

#include "MainApp/FontReplacement/Utilities/Misc.h"
#include "Misc/Hooks.h"
#include "Misc/Logger.h"

_COM_SMARTPTR_TYPEDEF(IDXGISwapChain, __uuidof(IDXGISwapChain));

namespace XivAlexander::Apps::MainApp::FontReplacement::Host {
	void Log(LogLevel level, std::string message);

	template<typename... TArgs>
	void Information(std::format_string<TArgs...> format, TArgs&&... args) {
		Log(LogLevel::Info, std::format(format, std::forward<TArgs>(args)...));
	}

	template<typename... TArgs>
	void Warning(std::format_string<TArgs...> format, TArgs&&... args) {
		Log(LogLevel::Warning, std::format(format, std::forward<TArgs>(args)...));
	}

	template<typename... TArgs>
	void Error(std::format_string<TArgs...> format, TArgs&&... args) {
		Log(LogLevel::Error, std::format(format, std::forward<TArgs>(args)...));
	}

	template<typename TResult, typename... TArgs>
	class Hook {
		std::optional<Misc::Hooks::PointerFunction<TResult, TArgs...>> m_hook;
		xivres::util::on_dtor m_unhook;

	public:
		Hook(const char* name, uintptr_t address, std::function<TResult(TArgs...)> detour) {
			m_hook.emplace(name, reinterpret_cast<TResult(*)(TArgs...)>(address));
			m_unhook = m_hook->SetHook(std::move(detour));
		}

		Hook(const Hook&) = delete;
		Hook& operator=(const Hook&) = delete;

		TResult Original(TArgs... args) {
			return m_hook->bridge(args...);
		}
	};

	class PresentHook {
		HWND m_window;
		std::function<void()> m_beforePresent;
		std::optional<Hook<HRESULT, IDXGISwapChain*, UINT, UINT>> m_hook;

	public:
		PresentHook(HWND window, std::function<void()> beforePresent);
		PresentHook(const PresentHook&) = delete;
		PresentHook& operator=(const PresentHook&) = delete;

	private:
		HRESULT PresentDetour(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags);
	};

	// Hooks the game's Present call site so immediate-context uploads avoid colliding with IDXGISwapChain::Present overlays.
	class PresentCallHook {
		std::function<void()> m_beforePresent;
		std::optional<Misc::Hooks::CallSiteFunction<void, void*>> m_hook;

		// Restores the call site before m_hook drains any in-flight Present.
		xivres::util::on_dtor m_unhook;

	public:
		explicit PresentCallHook(std::function<void()> beforePresent);
		PresentCallHook(const PresentCallHook&) = delete;
		PresentCallHook& operator=(const PresentCallHook&) = delete;

	private:
		void PresentDetour(void* swapChain);
	};
}
