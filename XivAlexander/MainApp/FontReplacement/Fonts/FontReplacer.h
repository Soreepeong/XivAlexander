#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Fonts/Enums/SubpixelOrder.h"
#include "MainApp/FontReplacement/Fonts/Enums/ResetScope.h"
#include "MainApp/FontReplacement/Game/OwnedKernelTexture.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	class FamilyAtlases;
	class GlyphAtlasPlacer;
	class ReplacementFontTable;
	class TextLayoutHooks;
	class GameFontBuildHooks;
	class DirectWriteServices;
	class LoadedFontSet;
	class FrameState;
	class ShapedRunCache;
	class GlyphFactory;
	class GlyphStore;
	class LayoutContext;
	class SizedFontRegistry;
	class SystemFallbackFonts;

	// Owns font replacement subsystems, applies incremental ResetScopes, and uploads atlases at Present.
	class FontReplacer {
		static constexpr int BlankTextureSize = 4;

		FrameState& m_state;
		std::unique_ptr<DirectWriteServices> m_services;
		std::unique_ptr<SystemFallbackFonts> m_fallbackFonts;
		std::unique_ptr<LayoutContext> m_context;
		std::unique_ptr<GlyphStore> m_store;

		// Fills unused copy texture slots and is zeroed on the first Present when the immediate context is free.
		std::optional<OwnedKernelTexture> m_blankTexture;
		bool m_blankCleared = false;

		std::unique_ptr<FamilyAtlases> m_atlases;
		std::unique_ptr<SizedFontRegistry> m_sized;
		std::unique_ptr<ReplacementFontTable> m_copies;
		std::unique_ptr<GlyphAtlasPlacer> m_placer;
		std::unique_ptr<GlyphFactory> m_factory;
		std::unique_ptr<ShapedRunCache> m_layout;

		std::unique_ptr<TextLayoutHooks> m_fontHooks;
		std::unique_ptr<GameFontBuildHooks> m_lifecycleHooks;

		std::optional<bool> m_supports4444;
		std::optional<bool> m_enabled;

	public:
		explicit FontReplacer(FrameState& state);
		FontReplacer(const FontReplacer&) = delete;
		FontReplacer& operator=(const FontReplacer&) = delete;
		~FontReplacer();

		[[nodiscard]] DirectWriteServices& Services() const { return *m_services; }
		[[nodiscard]] SystemFallbackFonts& FallbackFonts() const { return *m_fallbackFonts; }
		[[nodiscard]] bool IsEnabled() const;
		[[nodiscard]] bool Supports4444();

		void SetNamePlateTest(std::function<bool(uintptr_t node)> value);

		// Re-applies whenever the requested state changes even after a runtime failure disabled replacement.
		ResetScope SetEnabled(bool value);

		// Rebuilds glyphs only when edge margins change to avoid blanking text for a frame.
		ResetScope SetEdge(const FontReplacementEdgeConfig& value);

		ResetScope SetAtlas(const FontReplacementAtlasConfig& value);
		ResetScope SetSubpixel(SubpixelOrder order);
		ResetScope SetVerticalSubpixel(FontReplacementVerticalSubpixelRenderer value);

		void Reset(ResetScope scope, std::unique_ptr<LoadedFontSet> fonts = nullptr);

		// Runs at Present after draws finish so unreferenced glyphs can be swept safely.
		void Present();

		void Unhook();
	};
}
