#pragma once

#include "MainApp/FontReplacement/Utilities/Misc.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Caches full GPU texture readbacks on the Present thread.
	class GameTextureReader {
		struct TextureCopy {
			int Width = 0;
			int Height = 0;
			int BytesPerTexel = 0;
			DXGI_FORMAT Format = DXGI_FORMAT_UNKNOWN;
			std::vector<uint8_t> Texels;
		};

		std::map<uintptr_t, TextureCopy> m_copies;

	public:
		GameTextureReader() = default;
		GameTextureReader(const GameTextureReader&) = delete;
		GameTextureReader& operator=(const GameTextureReader&) = delete;

		[[nodiscard]] static bool CanRead(uintptr_t texture);

		[[nodiscard]] std::vector<uint8_t> Read(uintptr_t texture, int x, int y, int width, int height, int plane);

		void Clear() { m_copies.clear(); }

	private:
		const TextureCopy& GetCopy(uintptr_t texture);

		[[nodiscard]] static TextureCopy ReadAll(ID3D11Texture2D* resource, const D3D11_TEXTURE2D_DESC& desc, int bytes);
	};
}
