#pragma once

namespace XivAlexander::Apps::MainApp::FontReplacement {
	struct RasterizeOptions {
		float OriginX = 0;
		std::optional<int> Advance;

		// Horizontal narrowing factor for monospacing.
		float SqueezeX = 1;
	};
}
