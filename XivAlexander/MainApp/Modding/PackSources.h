#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include <xivres/sqpack.generator.h>
#include <xivres/stream.h>

#include "MainApp/Modding/TtmpLibrary.h"

namespace XivAlexander {
	class Config;
}

namespace XivAlexander::Misc {
	class Logger;
}

namespace XivAlexander::Apps::MainApp::Features::Modding {
	class FutureReservations;

	class PackSources {
	public:
		struct VoiceDirHashes {
			uint32_t Battle;
			uint32_t Cm;
			uint32_t Emote;
			uint32_t Line;
			std::array<uint32_t, 4> All;
		};

		struct ReplacementFile {
			std::filesystem::path File;
			std::shared_ptr<const xivres::packed_stream> Stream;
		};

		using ReplacementFiles = std::map<xivres::path_spec, ReplacementFile, xivres::path_spec::AllHashComparator>;

	private:
		const std::shared_ptr<Config> m_config;
		const std::shared_ptr<Misc::Logger> m_logger;
		const std::vector<std::filesystem::path> m_additionalGameDirectories;

		mutable std::mutex m_replacementMtx;
		std::vector<std::filesystem::path> m_replacementRoots;
		uint64_t m_replacementGeneration = 0;
		mutable std::map<std::string, std::shared_ptr<const ReplacementFiles>> m_replacementFiles;

		std::vector<std::shared_ptr<xivres::packed_stream>> m_excelEntries;

	public:
		PackSources();
		~PackSources();

		[[nodiscard]] static const VoiceDirHashes& VoiceDirectories();
		[[nodiscard]] static std::vector<std::filesystem::path> AdditionalGameDirectories(const Config& config);

		std::shared_ptr<const xivres::stream> Populate(
			xivres::sqpack::generator& creator,
			const std::filesystem::path& indexFile,
			const TtmpLibrary::Reservations& modpackReservations,
			FutureReservations& futureReservations) const;

		[[nodiscard]] std::shared_ptr<const ReplacementFiles> GetReplacementFiles(const std::string& packKey, const std::filesystem::path& indexPath) const;
		void RescanReplacementRoots();

		/// Sets ExcelMerger entries for ffxiv/0a0000. Call before any pack is built.
		void SetExcelEntries(std::vector<std::shared_ptr<xivres::packed_stream>> entries) { m_excelEntries = std::move(entries); }

	private:
		[[nodiscard]] std::vector<std::filesystem::path> CollectReplacementRoots() const;
		[[nodiscard]] ReplacementFiles ScanReplacementFiles(const std::vector<std::filesystem::path>& roots, const std::string& packKey, const std::filesystem::path& indexPath) const;
	};
}
