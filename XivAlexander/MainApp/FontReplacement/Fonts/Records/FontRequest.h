#pragma once

#include "Config/FontReplacementConfigs.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	enum class FailurePolicy {
		ApplyAvailable,
		KeepPrevious,
	};

	struct FontRequest {
		std::map<std::string, FontReplacementFamily> Families;
		bool SystemFallback = true;
		std::filesystem::path PresetFolder;

		bool operator==(const FontRequest&) const = default;
	};
}
