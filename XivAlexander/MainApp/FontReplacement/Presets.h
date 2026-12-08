#pragma once

#include <FontChanger.Presets/Structs.h>

#include "MainApp/FontReplacement/Utilities/Misc.h"

namespace XivAlexander {
	class Config;
}

namespace XivAlexander::Apps::MainApp::FontReplacement::Presets {
	using Fonts = std::map<std::string, std::shared_ptr<const FontChanger::Structs::Font>, LessIgnoringCase>;

	// <configuration folder>\FontPresets, created if missing.
	[[nodiscard]] std::filesystem::path Folder(Config& config);

	[[nodiscard]] std::filesystem::path Resolve(const std::filesystem::path& folder, const std::string& preset);
	[[nodiscard]] std::vector<std::filesystem::path> RelativeGlyphImageFolders(const std::filesystem::path& path);

	// True if relative lies strictly inside the preset's folder.
	[[nodiscard]] bool IsCopyableGlyphImageFolder(const std::filesystem::path& relative);

	// Copies the preset (and any glyph image folders into a dedicated subfolder) into folder and returns its relative path.
	std::filesystem::path Import(const std::filesystem::path& path, const std::filesystem::path& folder, const std::vector<std::filesystem::path>& glyphImageFolders);

	// Loads the first font per name across sets and resolves relative glyph image folders.
	[[nodiscard]] Fonts Load(const std::filesystem::path& path);

	void Combine(Fonts& into, const Fonts& from);

	// Appends from's elements over into's per font, scaled to into's first element.
	void Overlay(Fonts& into, const Fonts& from);

	[[nodiscard]] std::string FamilyOf(std::string_view fontName);
	[[nodiscard]] Fonts FontsOfFamily(const Fonts& fonts, std::string_view family);
	[[nodiscard]] std::vector<std::filesystem::path> GlyphImageFolders(const Fonts& fonts);
}
