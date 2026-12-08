#include "pch.h"
#include "Enums.h"

void XivAlexander::to_json(nlohmann::json& j, const Language& value) {
	switch (value) {
		case Language::English:
			j = "English";
			break;

		case Language::Korean:
			j = "Korean";
			break;

		case Language::Japanese:
			j = "Japanese";
			break;

		case Language::SystemDefault:
		default:
			j = "SystemDefault";
	}
}

void XivAlexander::from_json(const nlohmann::json& it, Language& value) {
	value = Language::SystemDefault;
	if (!it.is_string())
		return;

	const auto s = it.get<std::string>();
	if (Utils::StartsWithI(s, "english"))
		value = Language::English;
	else if (Utils::StartsWithI(s, "korean"))
		value = Language::Korean;
	else if (Utils::StartsWithI(s, "japanese"))
		value = Language::Japanese;
}

void XivAlexander::to_json(nlohmann::json& j, const ThemeMode& value) {
	switch (value) {
		case ThemeMode::Light:
			j = "Light";
			break;
		case ThemeMode::Dark:
			j = "Dark";
			break;
		case ThemeMode::System:
		default:
			j = "System";
	}
}

void XivAlexander::from_json(const nlohmann::json& it, ThemeMode& value) {
	value = ThemeMode::System;
	if (!it.is_string())
		return;

	const auto s = it.get<std::string>();
	if (Utils::StartsWithI(s, "light"))
		value = ThemeMode::Light;
	else if (Utils::StartsWithI(s, "dark"))
		value = ThemeMode::Dark;
}

void XivAlexander::to_json(nlohmann::json& j, const HighLatencyMitigationMode& value) {
	switch (value) {
		case HighLatencyMitigationMode::SubtractLatency:
			j = "SubtractLatency";
			break;

		case HighLatencyMitigationMode::SimulateRtt:
			j = "SimulateRtt";
			break;

		case HighLatencyMitigationMode::SimulateNormalizedRttAndLatency:
		default:
			j = "SimulateNormalizedRttAndLatency";
	}
}

void XivAlexander::from_json(const nlohmann::json& it, HighLatencyMitigationMode& value) {
	value = HighLatencyMitigationMode::SimulateNormalizedRttAndLatency;
	if (!it.is_string())
		return;

	const auto s = it.get<std::string>();
	if (Utils::StartsWithI(s, "simulatenormalizedrttandlatency") || Utils::StartsWithI(s, "subtractnormalizedrttandlatency"))
		value = HighLatencyMitigationMode::SimulateNormalizedRttAndLatency;
	else if (Utils::StartsWithI(s, "simulatertt"))
		value = HighLatencyMitigationMode::SimulateRtt;
	else if (Utils::StartsWithI(s, "subtractlatency"))
		value = HighLatencyMitigationMode::SubtractLatency;
}

void XivAlexander::to_json(nlohmann::json& j, const GameWindowTitleMode& value) {
	switch (value) {
		case GameWindowTitleMode::None:
		default:
			j = "None";
			break;

		case GameWindowTitleMode::Prefix:
			j = "Prefix";
			break;

		case GameWindowTitleMode::Suffix:
			j = "Suffix";
			break;
	}
}

void XivAlexander::from_json(const nlohmann::json& it, GameWindowTitleMode& value) {
	if (it.is_string()) {
		const auto s = it.get<std::string>();
		if (s == "Prefix")
			value = GameWindowTitleMode::Prefix;
		else if (s == "Suffix")
			value = GameWindowTitleMode::Suffix;
		else
			value = GameWindowTitleMode::None;
	} else if (it.is_boolean()) {
		value = it.get<bool>() ? GameWindowTitleMode::Suffix : GameWindowTitleMode::None;
	} else {
		value = GameWindowTitleMode::None;
	}
}

void XivAlexander::to_json(nlohmann::json& j, const TalkLineCount& value) {
	switch (value) {
		case TalkLineCount::Three:
			j = "Three";
			break;

		case TalkLineCount::Four:
			j = "Four";
			break;

		case TalkLineCount::Automatic:
		default:
			j = "Automatic";
			break;
	}
}

void XivAlexander::from_json(const nlohmann::json& it, TalkLineCount& value) {
	const auto s = it.is_string() ? it.get<std::string>() : std::string();
	if (s == "Three")
		value = TalkLineCount::Three;
	else if (s == "Four")
		value = TalkLineCount::Four;
	else
		value = TalkLineCount::Automatic;
}
