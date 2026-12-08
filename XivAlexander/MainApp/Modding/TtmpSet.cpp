#include "pch.h"
#include "MainApp/Modding/TtmpSet.h"

#include <xivres/packed_stream.h>
#include <xivres/stream.oplocking.h>
#include <xivres/unpacked_stream.h>

#include "Config.h"
#include "Utils/StringUtils.h"

namespace XivAlexander::Apps::MainApp::Features::Modding {
	void TtmpSet::FixChoices() {
		if (!Choices.is_array())
			Choices = nlohmann::json::array();
		for (size_t pageObjectIndex = 0; pageObjectIndex < List.ModPackPages.size(); ++pageObjectIndex) {
			const auto& modGroups = List.ModPackPages[pageObjectIndex].ModGroups;
			if (modGroups.empty())
				continue;

			while (Choices.size() <= pageObjectIndex)
				Choices.emplace_back(nlohmann::json::array());

			auto& pageChoices = Choices.at(pageObjectIndex);
			if (!pageChoices.is_array())
				pageChoices = nlohmann::json::array();

			for (size_t modGroupIndex = 0; modGroupIndex < modGroups.size(); ++modGroupIndex) {
				const auto& modGroup = modGroups[modGroupIndex];

				while (pageChoices.size() <= modGroupIndex)
					pageChoices.emplace_back(modGroup.SelectionType == "Multi" ? nlohmann::json::array() : nlohmann::json::array({0}));

				auto& modGroupChoice = pageChoices.at(modGroupIndex);
				if (modGroup.OptionList.empty()) {
					modGroupChoice = nlohmann::json::array();
					continue;
				}

				if (!modGroupChoice.is_array())
					modGroupChoice = nlohmann::json::array({modGroupChoice});

				for (auto& e : modGroupChoice) {
					if (!e.is_number_unsigned())
						e = 0;
					else if (e.get<size_t>() >= modGroup.OptionList.size())
						e = modGroup.OptionList.size() - 1;
				}
				modGroupChoice = modGroupChoice.get<std::set<size_t>>();
			}
		}
	}

	bool TtmpSet::ForEachEntryInterruptible(bool choiceOnly, std::function<bool(const xivres::textools::mods_json&)> cb) const {
		return List.for_each_breakable(cb, choiceOnly ? Choices : nlohmann::json{});
	}

	void TtmpSet::ForEachEntry(bool choiceOnly, std::function<void(const xivres::textools::mods_json&)> cb) const {
		List.for_each(cb, choiceOnly ? Choices : nlohmann::json{});
	}

	std::string TtmpSet::DisplayName() const {
		if (!List.Name.empty())
			return List.Name;
		return Utils::ToUtf8(ListPath.parent_path().filename());
	}

	xivres::textools::metafile TtmpSet::ReadMetafile(const xivres::textools::mods_json& entry) const {
		if (!DataStream)
			throw std::runtime_error("modpack data stream is not open");

		const auto packed = std::make_shared<xivres::stream_as_packed_stream>(
			entry.FullPath,
			std::shared_ptr<const xivres::stream>(DataStream->substream(entry.ModOffset, entry.ModSize))
		);
		const auto metaData = xivres::unpacked_stream(packed).read_vector<uint8_t>();
		if (metaData.size() <= sizeof(uint32_t)) {
			throw std::runtime_error(std::format(
				"metadata read {} bytes at offset {} of {} from a {} byte file",
				metaData.size(), entry.ModOffset, entry.ModSize, DataStream->size()));
		}
		return xivres::textools::metafile(entry.FullPath, xivres::memory_stream(std::span(metaData)));
	}

	void TtmpSet::TryCleanupUnusedFiles() {
		// The built sqpacks may still refer to the stream until they are reapplied, which would keep the file open.
		if (const auto stream = dynamic_cast<const xivres::oplocking_file_stream*>(DataStream.get()))
			stream->release();
		DataStream.reset();
		std::vector paths{
			ListPath.parent_path() / "TTMPD.mpd",
			ListPath.parent_path() / "compression",
		};
		for (const auto& profile : Config::Acquire()->Runtime.Modding.Ttmp.ChoicesFiles.Value()) {
			if (profile.FileName.empty())
				continue;
			paths.emplace_back(ListPath.parent_path() / profile.FileName);
			for (const auto& name : DisableMarkerNames(profile.FileName))
				paths.emplace_back(ListPath.parent_path() / name);
		}
		for (const auto& name : DisableMarkerNames())
			paths.emplace_back(ListPath.parent_path() / name);
		paths.emplace_back(ListPath.parent_path());
		for (const auto& path : paths) {
			try {
				remove(path);
			} catch (...) {
			}
		}
	}

	std::vector<std::string> TtmpSet::DisableMarkerNames(const std::string& choicesFileName) {
		if (choicesFileName.empty())
			return {"disable", "disabled"};
		return {choicesFileName + ".disable", choicesFileName + ".disabled"};
	}
}
