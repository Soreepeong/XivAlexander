#pragma once

#include <FontChanger.Presets/Structs.h>

#include "MainApp/FontReplacement/Fonts/Faces/IFaceSource.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Deduplicates IFaceSource instances across elements within a LoadedFontSet.
	class FaceSourceCache {
		std::map<std::string, std::weak_ptr<IFaceSource>> m_sources;

	public:
		// Serializes source-level fields of def (excluding element-level codepoints, offsets, merge mode, and glyph merging).
		[[nodiscard]] static std::string KeyOf(const FontChanger::Structs::FontElement& def, DWRITE_MEASURING_MODE measureMode);

		std::shared_ptr<IFaceSource> GetOrCreate(const std::string& key, const std::function<std::unique_ptr<IFaceSource>()>& make);
	};
}
