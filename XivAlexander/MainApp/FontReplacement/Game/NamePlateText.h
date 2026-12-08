#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Host.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FontReplacer;
	struct GameFontSet;

	// Rebakes nameplate text at its 100%-distance on-screen scale instead of unscaled.
	class NamePlateText {
		FontReplacer& m_replacer;
		std::map<uintptr_t, float> m_bakeScales;

		int m_addonBakePlate = 0;
		int m_addonObjects = 0;
		int m_objectSize = 0;
		int m_objectCount = 0;

		int m_objectNameText = 0;
		int m_objectTextW = 0;
		int m_objectTextH = 0;
		int m_objectNeedsToBeBaked = 0;
		int m_bakeTextYOffset = 0;
		int m_bakeAlpha = 0;

		int m_rendererCurrentBakeData = 0;
		int m_rendererFixedFontResolution = 0;

		int m_nodeTransform = 0;
		int m_nodeWidth = 0;
		int m_nodeHeight = 0;
		int m_nodeParent = 0;
		int m_nodeScaleX = 0;

		uintptr_t m_lastRenderer = 0;
		bool m_rebakePending = false;

		FontReplacementNamePlateMode m_mode = FontReplacementNamePlateMode::BakedAtFullSize;

		std::optional<Host::Hook<uint8_t, uintptr_t, uintptr_t>> m_allocateBakeHook;
		std::optional<Host::Hook<void, uintptr_t, float*, GameFontSet*, uintptr_t>> m_prepareHook;
		std::optional<Host::Hook<void, uintptr_t, uintptr_t, uintptr_t>> m_drawBakedHook;

		// Empty when unresolved, falling back to BakedAtFullSize.
		std::optional<Host::Hook<void, uintptr_t, uintptr_t>> m_bakePlateDrawHook;

	public:
		explicit NamePlateText(FontReplacer& replacer);
		NamePlateText(const NamePlateText&) = delete;
		NamePlateText& operator=(const NamePlateText&) = delete;
		~NamePlateText();

		// Marks all plates for rebaking on the next draw.
		void Rebake();

		void SetMode(FontReplacementNamePlateMode mode);

		// Returns false until a hook has observed the renderer.
		[[nodiscard]] bool IsPlateText(uintptr_t node) const;

	private:
		[[nodiscard]] FontReplacementNamePlateMode GetEffectiveMode() const;
		[[nodiscard]] uintptr_t FindAddon() const;

		void SeeRenderer(uintptr_t renderer);

		[[nodiscard]] bool NeedsToBeBaked(uintptr_t obj) const;
		void SetNeedsToBeBaked(uintptr_t obj) const;
		[[nodiscard]] float& Transform(uintptr_t node, int index) const;
		[[nodiscard]] std::optional<float> GetFullSizeScale(uintptr_t obj) const;

		uint8_t AllocateBakeDetour(uintptr_t renderer, uintptr_t obj);
		void PrepareDetour(uintptr_t renderer, float* rect, GameFontSet* set, uintptr_t node);
		void DrawBakedDetour(uintptr_t renderer, uintptr_t node, uintptr_t bake);
		void BakePlateDrawDetour(uintptr_t renderer, uintptr_t node);
	};
}
