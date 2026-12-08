#pragma once

#include "MainApp/FontReplacement/Fonts/LoadedFontSet.h"
#include "MainApp/FontReplacement/Fonts/Records/FontRequest.h"
#include "MainApp/FontReplacement/Fonts/Records/FontSettings.h"
#include "MainApp/FontReplacement/Fonts/Records/LoadReport.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	// Compiles presets and builds LoadedFontSets asynchronously, superseding older requests.
	class FontSetLoader {
		struct Pending {
			FontRequest Request;
			FailurePolicy Policy;
			uint64_t Serial;
		};

		struct Unbuilt {
			FontSettings Settings;
			std::optional<WatchList> Watch;
		};

		DirectWriteServices& m_services;
		SystemFallbackFonts& m_fallbackFonts;

		std::mutex m_mutex;
		std::condition_variable m_wake;
		std::optional<Pending> m_request;
		std::unique_ptr<LoadedFontSet> m_ready;
		std::optional<std::string> m_error;
		std::optional<LoadReport> m_report;
		std::atomic<uint64_t> m_serial = 0;

		// Preserves ApplyAvailable across a superseding KeepPrevious request before compilation starts.
		bool m_mustApply = false;

		// Settings whose build was preempted by a superseding request.
		std::optional<Unbuilt> m_unbuilt;
		std::atomic<bool> m_stopped = false;
		std::thread m_thread;

	public:
		struct Taken {
			std::unique_ptr<LoadedFontSet> Fonts;
			std::optional<std::string> Error;
			std::optional<LoadReport> Report;
		};

		FontSetLoader(DirectWriteServices& services, SystemFallbackFonts& fallbackFonts)
			: m_services(services)
			, m_fallbackFonts(fallbackFonts) {}

		FontSetLoader(const FontSetLoader&) = delete;
		FontSetLoader& operator=(const FontSetLoader&) = delete;
		~FontSetLoader();

		// Atomically claims any completed font set and enqueues request if present.
		Taken Take(std::optional<FontRequest> request, FailurePolicy policy);

	private:
		void ThreadBody();

		void Load(const FontRequest& value, FailurePolicy policy, uint64_t serial);

		[[nodiscard]] static std::unique_ptr<LoadedFontSet> Build(DirectWriteServices& services, SystemFallbackFonts& fallbackFonts, const FontSettings& value, const std::function<bool()>& stale);
	};
}
