#pragma once

#include "MainApp/FontReplacement/Fonts/Enums/ResetScope.h"
#include "MainApp/FontReplacement/Host.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FrameState;

	// Resets SizedFonts immediately when the game rebuilds or unloads fonts so borrowed glyph maps never dangle.
	class GameFontBuildHooks {
		std::function<void(ResetScope)> m_reset;
		FrameState& m_state;
		std::optional<Host::Hook<int, uintptr_t, uint16_t>> m_buildFontHook;
		std::optional<Host::Hook<uintptr_t, uintptr_t>> m_unloadFontsHook;

	public:
		GameFontBuildHooks(std::function<void(ResetScope)> reset, FrameState& state);
		GameFontBuildHooks(const GameFontBuildHooks&) = delete;
		GameFontBuildHooks& operator=(const GameFontBuildHooks&) = delete;

	private:
		int BuildFontDetour(uintptr_t manager, uint16_t index);
		uintptr_t UnloadFontsDetour(uintptr_t manager);
		void FontsChanged(const char* failure);
	};
}
