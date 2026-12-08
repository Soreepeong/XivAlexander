#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Fonts/FrameState.h"
#include "MainApp/FontReplacement/Fonts/Shaders/EdgeShader.h"
#include "MainApp/FontReplacement/Fonts/Shaders/SubpixelShaders.h"
#include "MainApp/FontReplacement/PluginInterface/SubpixelSettingsSource.h"

namespace XivAlexander {
	class Config;
}

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FontSetLoader;
	class FontReplacer;
	class LineBreaker;
	class NamePlateText;
	class FontSourceEditor;

	// Coordinates per-frame settings updates, font reloads, and pre-Present uploads on the game thread.
	class FrameCoordinator {
	public:
		struct Settings {
			FontReplacementAtlasConfig Atlas;
			FontReplacementEdgeConfig Edge;
			FontReplacementSubpixelMode Subpixel{};
			FontReplacementClearTypeConfig ClearType;
			FontReplacementVerticalSubpixelRenderer VerticalSubpixel{};
			FontReplacementNamePlateMode NamePlates{};
		};

	private:
		FrameState m_state;
		SubpixelShaders m_subpixel{m_state};
		SubpixelSettingsSource m_subpixelSource;
		SubpixelShaders::SettingsRecord m_appliedSubpixel;
		EdgeShader m_edge;
		std::unique_ptr<FontReplacer> m_replacer;

		// Null when unsupported by this game version.
		std::unique_ptr<NamePlateText> m_namePlates;
		std::unique_ptr<LineBreaker> m_lineBreaker;

		std::unique_ptr<FontSetLoader> m_loader;
		std::unique_ptr<FontSourceEditor> m_presets;

	public:
		FrameCoordinator(std::shared_ptr<Config> config, const Settings& settings, HWND window);
		FrameCoordinator(const FrameCoordinator&) = delete;
		FrameCoordinator& operator=(const FrameCoordinator&) = delete;
		~FrameCoordinator();

		[[nodiscard]] FontSourceEditor& Presets() const { return *m_presets; }

		void OnUpdate(const Settings& settings, HWND window);
		void OnPresent();

	private:
		// Detaches hooks while keeping live glyphs and font copies valid.
		void Unhook();
	};
}
