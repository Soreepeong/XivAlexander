#pragma once

#include "Config/FontReplacementConfigs.h"
#include "MainApp/FontReplacement/Fonts/GlyphAtlas.h"
#include "MainApp/FontReplacement/Utilities/Misc.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Isolates glyph atlases per game font family so one family cannot evict another.
	class FamilyAtlases {
		std::function<bool()> m_supports4444;
		std::map<std::string, std::shared_ptr<GlyphAtlas>, LessIgnoringCase> m_atlases;
		FontReplacementAtlasConfig m_settings = FontReplacementAtlasConfig{}.Clamped();
		bool m_subpixel = false;

	public:
		explicit FamilyAtlases(std::function<bool()> supports4444)
			: m_supports4444(std::move(supports4444)) {}

		FamilyAtlases(const FamilyAtlases&) = delete;
		FamilyAtlases& operator=(const FamilyAtlases&) = delete;

		[[nodiscard]] const FontReplacementAtlasConfig& Settings() const { return m_settings; }
		void SetSettings(const FontReplacementAtlasConfig& value) { m_settings = value; }
		void SetSubpixel(bool value) { m_subpixel = value; }

		[[nodiscard]] auto All() const { return m_atlases | std::views::values | std::views::transform([](const auto& a) { return a.get(); }); }

		std::shared_ptr<GlyphAtlas> Get(const std::string& family);

		void Upload();
		void ClearAll();

		// Releases pages on existing atlases so the next Get creates fresh ones.
		void Dispose();
	};
}
