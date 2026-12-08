#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

#include "MainApp/Modding/DialogueSpeakers.h"

namespace XivAlexander {
	class Config;
}

namespace XivAlexander::Apps::MainApp::Features::Modding {
	class VirtualSqPacks;

	class PathRewriter {
		const std::shared_ptr<Config> m_config;
		const std::atomic<const VirtualSqPacks*>& m_sqpacks;
		DialogueSpeakers m_speakers;

	public:
		PathRewriter(std::filesystem::path gamePath, const std::atomic<const VirtualSqPacks*>& sqpacks);
		~PathRewriter();

		[[nodiscard]] std::string Rewrite(const std::string& original, std::string& description) const;
		[[nodiscard]] std::string DescribeSource(const std::string& path) const;
	};
}
