#include "pch.h"
#include "MainApp/Modding/PathRewriter.h"

#include "MainApp/Modding/MergedText.h"
#include "MainApp/Modding/VirtualSqPacks.h"
#include "Config.h"

namespace XivAlexander::Apps::MainApp::Features::Modding {
	PathRewriter::PathRewriter(std::filesystem::path gamePath, const std::atomic<const VirtualSqPacks*>& sqpacks)
		: m_config(Config::Acquire())
		, m_sqpacks(sqpacks)
		, m_speakers(std::move(gamePath)) {}

	PathRewriter::~PathRewriter() = default;

	std::string PathRewriter::DescribeSource(const std::string& path) const {
		const auto* sqpacks = m_sqpacks.load(std::memory_order_acquire);
		return sqpacks ? sqpacks->DescribeEntrySource(xivres::path_spec(path)) : std::string();
	}

	std::string PathRewriter::Rewrite(const std::string& original, std::string& description) const {
		const auto* sqpacks = m_sqpacks.load(std::memory_order_acquire);
		auto name = original;
		std::string replacedFrom;
		const auto rules = m_config->Runtime.Modding.PathReplacements.Snapshot();
		for (const auto& rule : *rules) {
			if (!rule.Enabled || rule.From.empty())
				continue;
			auto replaced = srell::regex_replace(name, rule.Regex(), rule.To);
			if (replaced == name)
				continue;

			if (replacedFrom.empty())
				replacedFrom = name;
			name = std::move(replaced);
			if (rule.Stop)
				break;
		}

		if (name.ends_with(".scd")) {
			if (auto spoken = m_speakers.ForceLanguageForSpeaker(name); !spoken.empty() && spoken != name) {
				if (replacedFrom.empty())
					replacedFrom = name;
				name = std::move(spoken);
			}
		}

		std::string ext, rest;
		if (const auto i1 = name.find_first_of('.'); i1 != std::string::npos) {
			ext = name.substr(i1);
			name.resize(i1);
			if (const auto i2 = ext.find_first_of('.', 1); i2 != std::string::npos) {
				rest = ext.substr(i2);
				ext.resize(i2);
			}
		}

		const auto nameLower = xivres::util::unicode::convert<std::string>(name, &xivres::util::unicode::lower);
		const auto extLower = xivres::util::unicode::convert<std::string>(ext, &xivres::util::unicode::lower);

		auto overrideLanguage = xivres::game_language::Unspecified;
		if (extLower == ".scd") {
			if (nameLower.starts_with("cut/") || nameLower.starts_with("sound/voice/vo_line"))
				overrideLanguage = m_config->Runtime.Modding.Languages.VoiceResourceOverride;
		} else {
			overrideLanguage = m_config->Runtime.Modding.Languages.ResourceOverride;
		}

		if (overrideLanguage != xivres::game_language::Unspecified) {
			const auto targetLanguageCode = xivres::game_language_code(overrideLanguage);

			std::string newName;
			if (nameLower.starts_with("ui/uld/logo")) {
				// Overriding the logo often freezes the game.
			} else {
				for (const auto lang : AllLanguages) {
					const auto languageCode = xivres::game_language_code(lang);
					char t[16];
					sprintf_s(t, "_%s", languageCode);
					if (nameLower.ends_with(t)) {
						newName = name.substr(0, name.size() - strlen(languageCode)) + targetLanguageCode;
						break;
					}
					sprintf_s(t, "/%s/", languageCode);
					if (const auto pos = nameLower.find(t); pos != std::string::npos) {
						newName = std::format("{}/{}/{}", name.substr(0, pos), targetLanguageCode, name.substr(pos + strlen(t)));
						break;
					}
					sprintf_s(t, "_%s_", languageCode);
					if (const auto pos = nameLower.find(t); pos != std::string::npos) {
						newName = std::format("{}_{}_{}", name.substr(0, pos), targetLanguageCode, name.substr(pos + strlen(t)));
						break;
					}
				}
			}
			if (!newName.empty() && name != newName && sqpacks && sqpacks->EntryExists(std::format("{}{}", newName, ext))) {
				auto newStr = std::format("{}{}{}", newName, ext, rest);
				description = std::format("{} => {}", original, newStr);
				return newStr;
			}
		}

		if (!replacedFrom.empty()) {
			auto newStr = std::format("{}{}{}", name, ext, rest);
			if (newStr != original) {
				if (sqpacks && rest.empty()) {
					if (auto standIn = sqpacks->ReserveCrossSqpack(original, newStr); !standIn.empty()) {
						description = std::format("{} => {} (as {})", replacedFrom, newStr, standIn);
						return standIn;
					}
				}

				description = std::format("{} => {}", replacedFrom, newStr);
				return newStr;
			}
		}

		if (sqpacks) {
			auto resolved = std::format("{}{}{}", name, ext, rest);
			if (auto rsv = sqpacks->FindFutureReservationFor(resolved); !rsv.empty()) {
				description = std::format("{} => {}", replacedFrom.empty() ? original : replacedFrom, rsv);
				return rsv;
			}
		}

		return {};
	}
}
