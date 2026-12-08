#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace XivAlexander {
	class Config;
}

namespace XivAlexander::Apps::MainApp::Features::Modding {
	/// Filters paths against configured rules and suppresses recent duplicates per call site.
	class PathLogFilter {
		const std::shared_ptr<Config> m_config;
		std::mutex m_mtx;
		std::map<size_t, std::vector<std::string>> m_recent;

		[[nodiscard]] bool Wants(const std::string& path, bool replaced) const;
		[[nodiscard]] bool IsFresh(size_t site, const std::string& path);

	public:
		PathLogFilter();
		~PathLogFilter();

		[[nodiscard]] bool ShouldLog(const std::string& path, bool replaced, size_t site);
	};
}
