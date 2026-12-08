#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Fonts/Enums/PluginFeature.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Shared frame counter, active edge settings, and cross-hook notifications drained at OnUpdate.
	class FrameState {
		std::set<PluginFeature> m_failed;
		bool m_gameFontsChanged = false;
		bool m_planeReused = false;
		uint64_t m_frame = 0;
		bool m_isOn = true;
		FontReplacementEdgeConfig m_edge;

	public:
		struct Snapshot {
			bool GameFontsChanged;
			bool PlaneReused;
		};

		[[nodiscard]] uint64_t Frame() const { return m_frame; }
		[[nodiscard]] bool IsOn() const { return m_isOn; }
		void SetOn(bool value) { m_isOn = value; }

		[[nodiscard]] const FontReplacementEdgeConfig& Edge() const { return m_edge; }
		void SetEdge(const FontReplacementEdgeConfig& value) { m_edge = value; }

		void EndFrame() { m_frame++; }
		void GameFontChanged() { m_gameFontsChanged = true; }
		void PlaneReused() { m_planeReused = true; }

		void Fail(std::string_view message, const std::exception& e);
		void Fail(PluginFeature part, std::string_view message, const std::exception& e);
		[[nodiscard]] bool Failed(PluginFeature part) const { return m_failed.contains(part); }

		Snapshot Drain();
	};
}
