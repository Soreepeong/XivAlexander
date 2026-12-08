#pragma once

#include "MainApp/FontReplacement/Utilities/Misc.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Swaps a pass's ID3D11PixelShader slot and tracks reloads that replace or free the shader object.
	class PixelShaderSwap {
		ID3D11PixelShaderPtr m_pluginShader;
		ID3D11PixelShader* m_originalShader = nullptr;
		uintptr_t m_target = 0;

	public:
		PixelShaderSwap() = default;
		PixelShaderSwap(const PixelShaderSwap&) = delete;
		PixelShaderSwap& operator=(const PixelShaderSwap&) = delete;
		~PixelShaderSwap();

		static void Resolve();
		[[nodiscard]] static uintptr_t GetServer();
		[[nodiscard]] static int FindPass(uintptr_t server, const char* file);
		[[nodiscard]] static uintptr_t GetShaderObject(uintptr_t server, int pass);
		[[nodiscard]] static uintptr_t GetShaderResource(uintptr_t server, int pass);

		[[nodiscard]] bool IsIn(uintptr_t target) const;

		// Installs the patched embedded shader into current when resource matches file.
		void Ensure(uintptr_t current, uintptr_t resource, const char* file, int code, const char* codeFile, std::initializer_list<std::pair<uint32_t, float>> constants);

		void Release(uintptr_t current);

	private:
		[[nodiscard]] static ID3D11PixelShaderPtr CreateShader(ID3D11PixelShader* game, std::span<const uint8_t> code);
		[[nodiscard]] static std::vector<uint8_t> ReadShaderCode(int resourceId);

		// Replaces each float-bit sentinel in the DXBC bytecode and returns true if each appeared once.
		static bool PatchConstants(std::span<uint8_t> dxbc, std::initializer_list<std::pair<uint32_t, float>> values);

		[[nodiscard]] static ID3D11PixelShader** Slot(uintptr_t target);

		// Releases our held reference to the original shader once the game overwrote the slot.
		void Forget();
	};
}
