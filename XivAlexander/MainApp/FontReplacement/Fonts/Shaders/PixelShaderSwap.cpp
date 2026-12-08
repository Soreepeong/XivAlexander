#include "pch.h"
#include "MainApp/FontReplacement/Fonts/Shaders/PixelShaderSwap.h"

#include "MainApp/FontReplacement/FontStructs.h"
#include "MainApp/FontReplacement/GameCode.h"
#include "MainApp/FontReplacement/GameUi.h"
#include "MainApp/FontReplacement/Host.h"
#include "Utils/StringUtils.h"
#include "XivAlexander.h"

namespace FontReplacement = XivAlexander::Apps::MainApp::FontReplacement;

namespace {
	struct ServerOffsets {
		int ModuleFontManager;
		int ModuleServer;
		int ShaderCount;
		int PixelShaderFiles;
		int PixelShaders;
	};

	std::optional<ServerOffsets> s_offsets;

	uint32_t ReadU32(const uint8_t* p) {
		uint32_t v;
		std::memcpy(&v, p, sizeof v);
		return v;
	}

	void WriteU32(uint8_t* p, uint32_t v) {
		std::memcpy(p, &v, sizeof v);
	}

	constexpr std::array<int, 64> Shifts{
		7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
		5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
		4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
		6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
	};

	constexpr std::array<uint32_t, 64> Sines{
		0xD76AA478, 0xE8C7B756, 0x242070DB, 0xC1BDCEEE, 0xF57C0FAF, 0x4787C62A, 0xA8304613, 0xFD469501,
		0x698098D8, 0x8B44F7AF, 0xFFFF5BB1, 0x895CD7BE, 0x6B901122, 0xFD987193, 0xA679438E, 0x49B40821,
		0xF61E2562, 0xC040B340, 0x265E5A51, 0xE9B6C7AA, 0xD62F105D, 0x02441453, 0xD8A1E681, 0xE7D3FBC8,
		0x21E1CDE6, 0xC33707D6, 0xF4D50D87, 0x455A14ED, 0xA9E3E905, 0xFCEFA3F8, 0x676F02D9, 0x8D2A4C8A,
		0xFFFA3942, 0x8771F681, 0x6D9D6122, 0xFDE5380C, 0xA4BEEA44, 0x4BDECFA9, 0xF6BB4B60, 0xBEBFBC70,
		0x289B7EC6, 0xEAA127FA, 0xD4EF3085, 0x04881D05, 0xD9D4D039, 0xE6DB99E5, 0x1FA27CF8, 0xC4AC5665,
		0xF4292244, 0x432AFF97, 0xAB9423A7, 0xFC93A039, 0x655B59C3, 0x8F0CCC92, 0xFFEFF47D, 0x85845DD1,
		0x6FA87E4F, 0xFE2CE6E0, 0xA3014314, 0x4E0811A1, 0xF7537E82, 0xBD3AF235, 0x2AD7D2BB, 0xEB86D391,
	};

	void Transform(std::array<uint32_t, 4>& state, const uint8_t* block) {
		std::array<uint32_t, 16> m{};
		for (size_t i = 0; i < m.size(); i++)
			m[i] = ReadU32(block + 4 * i);

		auto [a, b, c, d] = state;
		for (int i = 0; i < 64; i++) {
			uint32_t f;
			int g;
			switch (i >> 4) {
				case 0:
					f = (b & c) | (~b & d);
					g = i;
					break;
				case 1:
					f = (d & b) | (~d & c);
					g = (5 * i + 1) & 15;
					break;
				case 2:
					f = b ^ c ^ d;
					g = (3 * i + 5) & 15;
					break;
				default:
					f = c ^ (b | ~d);
					g = (7 * i) & 15;
					break;
			}
			f += a + Sines[i] + m[g];
			a = d;
			d = c;
			c = b;
			b += std::rotl(f, Shifts[i]);
		}
		state[0] += a;
		state[1] += b;
		state[2] += c;
		state[3] += d;
	}

	// DXBC container checksum.
	std::array<uint8_t, 16> ComputeChecksum(std::span<const uint8_t> dxbc) {
		const auto data = dxbc.subspan(20);
		const auto bits = static_cast<uint32_t>(data.size() * 8);
		std::array<uint32_t, 4> state{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476};
		const auto full = data.size() / 64 * 64;
		for (size_t i = 0; i < full; i += 64)
			Transform(state, data.data() + i);

		const auto last = data.subspan(full);
		std::array<uint8_t, 64> block{};
		if (last.size() >= 56) {
			std::ranges::copy(last, block.begin());
			block[last.size()] = 0x80;
			Transform(state, block.data());
			block.fill(0);
			WriteU32(block.data(), bits);
		} else {
			WriteU32(block.data(), bits);
			std::ranges::copy(last, block.begin() + 4);
			block[4 + last.size()] = 0x80;
		}
		WriteU32(block.data() + 60, (bits >> 2) | 1);
		Transform(state, block.data());

		std::array<uint8_t, 16> res{};
		for (size_t i = 0; i < state.size(); i++)
			WriteU32(res.data() + 4 * i, state[i]);
		return res;
	}

	std::span<uint8_t> FindCode(std::span<uint8_t> dxbc) {
		if (dxbc.size() < 32 || ReadU32(dxbc.data()) != 0x43425844)
			throw std::runtime_error("Not a DXBC container");
		const auto chunks = ReadU32(dxbc.data() + 28);
		for (uint32_t i = 0; i < chunks && 32 + 4 * (i + 1) <= dxbc.size(); i++) {
			const auto at = ReadU32(dxbc.data() + 32 + 4 * i);
			if (at + 8 > dxbc.size())
				break;
			const auto fourCc = ReadU32(dxbc.data() + at);
			if (fourCc == 0x58454853 || fourCc == 0x52444853)
				return dxbc.subspan(at + 8, (std::min<size_t>)(ReadU32(dxbc.data() + at + 4), dxbc.size() - at - 8));
		}
		throw std::runtime_error("The shader has no code chunk");
	}
}

FontReplacement::PixelShaderSwap::~PixelShaderSwap() {
	Forget();
	m_pluginShader = nullptr;
}

ID3D11PixelShader** FontReplacement::PixelShaderSwap::Slot(uintptr_t target) {
	static const auto s_offset = ResolveGameCode(Game::Resolved::Fonts::ShaderTables).D3DShader;
	return reinterpret_cast<ID3D11PixelShader**>(target + s_offset);
}

void FontReplacement::PixelShaderSwap::Resolve() {
	if (s_offsets)
		return;
	GameFontManager::Resolve();
	GameUi::ResolveResourceHandles();
	const auto functions = ResolveGameCode(Game::Resolved::Fonts::EdgeShader);
	const auto tables = ResolveGameCode(Game::Resolved::Fonts::ShaderTables);
	s_offsets = ServerOffsets{functions.ModuleFontManager, functions.ModuleServer, tables.ShaderCount, tables.PixelShaderFiles, tables.PixelShaders};
}

uintptr_t FontReplacement::PixelShaderSwap::GetServer() {
	if (!s_offsets)
		return 0;
	const auto fontManager = GameFontManager::Instance();
	return fontManager ? *reinterpret_cast<const uintptr_t*>(reinterpret_cast<uintptr_t>(fontManager) - s_offsets->ModuleFontManager + s_offsets->ModuleServer) : 0;
}

int FontReplacement::PixelShaderSwap::FindPass(uintptr_t server, const char* file) {
	if (!server || !s_offsets)
		return -1;
	for (int i = 0; i < s_offsets->ShaderCount; i++) {
		if (const auto res = GetShaderResource(server, i); res && Utils::EndsWithI(GameUi::GetFileName(res), file))
			return i;
	}
	return -1;
}

uintptr_t FontReplacement::PixelShaderSwap::GetShaderObject(uintptr_t server, int pass) {
	return server && pass >= 0 ? *reinterpret_cast<const uintptr_t*>(server + s_offsets->PixelShaders + static_cast<size_t>(pass) * 8) : 0;
}

uintptr_t FontReplacement::PixelShaderSwap::GetShaderResource(uintptr_t server, int pass) {
	return server && pass >= 0 ? *reinterpret_cast<const uintptr_t*>(server + s_offsets->PixelShaderFiles + static_cast<size_t>(pass) * 8) : 0;
}

ID3D11PixelShaderPtr FontReplacement::PixelShaderSwap::CreateShader(ID3D11PixelShader* game, std::span<const uint8_t> code) {
	ID3D11PixelShaderPtr shader;
	ThrowOnError(GetDevice(game)->CreatePixelShader(code.data(), code.size(), nullptr, &shader), "CreatePixelShader");
	return shader;
}

bool FontReplacement::PixelShaderSwap::IsIn(uintptr_t target) const {
	return target && target == m_target && *Slot(target) == m_pluginShader.GetInterfacePtr();
}

void FontReplacement::PixelShaderSwap::Ensure(
	uintptr_t current, uintptr_t resource, const char* file, int code, const char* codeFile, std::initializer_list<std::pair<uint32_t, float>> constants) {
	// A UI shader reload drops the object (a new one may take its address) or makes it bind another shader.
	if (m_target && !IsIn(current))
		Forget();
	if (!current || IsIn(current))
		return;

	const auto slot = Slot(current);
	const auto game = *slot;
	if (!game || !resource || !Utils::EndsWithI(GameUi::GetFileName(resource), file))
		return;

	if (!m_pluginShader) {
		auto bytes = ReadShaderCode(code);
		if (!PatchConstants(bytes, constants))
			Host::Warning("Placeholder variables missing or repeated: {}", codeFile);
		m_pluginShader = CreateShader(game, bytes);
	}

	// The object owns a reference to what it binds, so it gets one of ours.
	m_target = current;
	m_originalShader = game;
	m_pluginShader->AddRef();
	*slot = m_pluginShader.GetInterfacePtr();
}

void FontReplacement::PixelShaderSwap::Release(uintptr_t current) {
	if (IsIn(current)) {
		*Slot(current) = std::exchange(m_originalShader, nullptr);
		m_pluginShader->Release();
	}
	Forget();
	m_pluginShader = nullptr;
}

void FontReplacement::PixelShaderSwap::Forget() {
	m_target = 0;
	if (m_originalShader)
		m_originalShader->Release();
	m_originalShader = nullptr;
}

std::vector<uint8_t> FontReplacement::PixelShaderSwap::ReadShaderCode(int resourceId) {
	const auto module = static_cast<HMODULE>(Dll::Module());
	const auto resource = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
	if (!resource)
		throw std::runtime_error(std::format("Shader resource {} isn't embedded.", resourceId));
	const auto begin = static_cast<const uint8_t*>(LockResource(LoadResource(module, resource)));
	return {begin, begin + SizeofResource(module, resource)};
}

bool FontReplacement::PixelShaderSwap::PatchConstants(std::span<uint8_t> dxbc, std::initializer_list<std::pair<uint32_t, float>> values) {
	const auto code = FindCode(dxbc);
	std::vector<int> counts(values.size());
	auto any = false;
	for (size_t i = 0; i + 4 <= code.size(); i += 4) {
		const auto word = ReadU32(code.data() + i);
		size_t j = 0;
		for (const auto& [sentinel, value] : values) {
			if (word == sentinel) {
				WriteU32(code.data() + i, std::bit_cast<uint32_t>(value));
				counts[j]++;
				any = true;
				break;
			}
			j++;
		}
	}
	if (any) {
		const auto checksum = ComputeChecksum(dxbc);
		std::ranges::copy(checksum, dxbc.begin() + 4);
	}
	return std::ranges::all_of(counts, [](int count) { return count == 1; });
}
