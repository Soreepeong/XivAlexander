#pragma once

#include "MainApp/FontReplacement/Fonts/Enums/SubpixelOrder.h"
#include "MainApp/FontReplacement/Fonts/Shaders/PixelShaderSwap.h"
#include "MainApp/FontReplacement/Host.h"

namespace XivAlexander {
	enum class FontReplacementSubpixelMode : uint8_t;
	struct FontReplacementClearTypeConfig;
}

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FrameState;

	// Swaps text, highlight, and emboss pixel shaders and stages dual-source SRC1_COLOR blending for subpixel atlases.
	class SubpixelShaders {
	public:
		struct SettingsRecord {
			SubpixelOrder Order = SubpixelOrder::None;
			float Level = 1;

			// k in coverage * (k + 1) / (coverage * k + 1).
			float Contrast = 0.5f;

			float Gamma = 1.8f;
			float GrayscaleContrast = 1;

			[[nodiscard]] static SettingsRecord FromWindow(HWND window);
			[[nodiscard]] static SettingsRecord From(FontReplacementSubpixelMode mode, const FontReplacementClearTypeConfig& clearType, HWND window);

			bool operator==(const SettingsRecord&) const = default;

		private:
			[[nodiscard]] static SettingsRecord FromMonitor(HMONITOR monitor);
		};

	private:
		struct DrawState {
			uint32_t Blend;
			uint32_t Padding;
			uintptr_t Texture;
			uint32_t Unknown10;
			uint32_t Unknown14;
		};

		struct PassShader {
			int Pass = -1;
			const char* File;
			int Code;
			const char* CodeFile;
			PixelShaderSwap Swap;
		};

		int m_textureWidth = 0;
		int m_renderingToTexture = 0;

		std::optional<Host::Hook<void, uintptr_t, int, uint8_t>> m_bindShadersHook;
		std::optional<Host::Hook<void, uintptr_t, DrawState*, uint8_t>> m_setDrawStateHook;

		struct DrawStateMemo {
			bool Has = false;
			uintptr_t Server = 0;
			DrawState State{};
			uint8_t Divisor = 1;
			bool SubpixelTexture = false;
			uint32_t Staged = 0;
		};

		FrameState& m_state;
		std::array<PassShader, 3> m_passes;
		SettingsRecord m_settings;
		bool m_alternate = false;
		bool m_passActive = false;

		DrawStateMemo m_last;
		bool m_warnedBlend = false;

	public:
		explicit SubpixelShaders(FrameState& state);
		SubpixelShaders(const SubpixelShaders&) = delete;
		SubpixelShaders& operator=(const SubpixelShaders&) = delete;
		~SubpixelShaders();

		[[nodiscard]] bool Active() const { return m_settings.Order != SubpixelOrder::None; }

		void TryApply(const SettingsRecord& value);

		// Re-installs shaders after UI shader reloads and disables subpixel rendering on failure.
		void Ensure();

		// Clears the cached draw state at Present before its texture can be freed.
		void ForgetDrawState() { m_last.Has = false; }

	private:
		void Apply(const SettingsRecord& value);
		void Resolve();

		[[nodiscard]] PassShader* FindPass(int pass);

		void BindShadersDetour(uintptr_t server, int pass, uint8_t alternate);
		void SetDrawStateDetour(uintptr_t server, DrawState* state, uint8_t divisor);

		[[nodiscard]] uint32_t Decide(uintptr_t server, const DrawState& state, bool subpixelTexture);

		void Fail(const std::exception& e);
		void RestoreAndReleaseAll();
	};
}
