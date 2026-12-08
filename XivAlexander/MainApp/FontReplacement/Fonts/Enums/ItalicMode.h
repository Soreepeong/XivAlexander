#pragma once

namespace XivAlexander::Apps::MainApp::FontReplacement {
	enum class ItalicMode : uint8_t {
		Upright,

		// Italic macro visible to both measuring and drawing.
		Real,

		// Node-level italic invisible to measuring, spaced to match the upright run's width.
		Images,
	};
}
