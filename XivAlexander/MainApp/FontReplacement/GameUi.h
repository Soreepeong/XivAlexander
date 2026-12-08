#pragma once

namespace XivAlexander::Apps::MainApp::FontReplacement::GameUi {
	constexpr int TextNodeType = 3;
	constexpr int FirstComponentNodeType = 1000;

	[[nodiscard]] uintptr_t Stage();

	void ResolveStage();
	void ResolveUnits();
	void ResolveResourceHandles();
	void ResolveTextures();

	[[nodiscard]] std::vector<uintptr_t> GetLoadedUnits();
	[[nodiscard]] uintptr_t GetUnitUld(uintptr_t unit);
	[[nodiscard]] int GetNodeCount(uintptr_t uld);
	[[nodiscard]] uintptr_t GetNode(uintptr_t uld, int index);
	[[nodiscard]] uint16_t GetNodeType(uintptr_t node);
	[[nodiscard]] uintptr_t GetComponentUld(uintptr_t componentNode);
	[[nodiscard]] std::string GetFileName(uintptr_t handle);
	[[nodiscard]] uintptr_t GetD3D11Texture(uintptr_t kernelTexture);
}
