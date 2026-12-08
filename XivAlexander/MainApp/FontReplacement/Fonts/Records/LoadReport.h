#pragma once

#include "MainApp/FontReplacement/Fonts/Records/WatchList.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct LoadReport {
		std::string Status;
		std::optional<WatchList> Watch;
	};
}
