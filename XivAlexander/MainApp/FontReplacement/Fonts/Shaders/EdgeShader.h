#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Fonts/Shaders/PixelShaderSwap.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class EdgeShader {
		PixelShaderSwap m_swap;
		std::optional<float> m_softness;
		int m_pass = -1;

	public:
		EdgeShader() = default;
		EdgeShader(const EdgeShader&) = delete;
		EdgeShader& operator=(const EdgeShader&) = delete;
		~EdgeShader();

		// Installs the round-disc edge shader when custom outlines are enabled, falling back to the game's shader.
		void Apply(const FontReplacementEdgeConfig& value);

		// Re-installs the shader after UI shader reloads.
		void Ensure();

	private:
		void SetSoftness(std::optional<float> value);
	};
}
