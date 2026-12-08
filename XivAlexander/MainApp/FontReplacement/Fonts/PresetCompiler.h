#pragma once

#include "MainApp/FontReplacement/Fonts/Records/FontRequest.h"
#include "MainApp/FontReplacement/Fonts/Records/FontSettings.h"
#include "MainApp/FontReplacement/Fonts/Records/LoadReport.h"

namespace XivAlexander::Apps::MainApp::FontReplacement::PresetCompiler {
	// Compiles request into per-font settings and watched paths (returns nullopt settings when policy is KeepPrevious and a source fails).
	[[nodiscard]] std::pair<std::optional<FontSettings>, LoadReport> Compile(const FontRequest& request, FailurePolicy policy);
}
