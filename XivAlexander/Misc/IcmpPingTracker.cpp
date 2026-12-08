#include "pch.h"
#include "IcmpPingTracker.h"

#include "Utils/NumericStatisticsTracker.h"
#include "Utils/Win32/Closeable.h"

#include "Config.h"
#include "Misc/Logger.h"
#include "resource.h"

namespace Utils::Win32 {
	using Icmp = Closeable<HANDLE, IcmpCloseHandle>;
}

struct ConnectionPair {
	in_addr Source;
	in_addr Destination;

	bool operator <(const ConnectionPair& r) const {
		return (Source.S_un.S_addr < r.Source.S_un.S_addr)
			|| (Source.S_un.S_addr == r.Source.S_un.S_addr && Destination.S_un.S_addr < r.Destination.S_un.S_addr);
	}
};

struct XivAlexander::Misc::IcmpPingTracker::Implementation {
	struct SingleTracker;

	const std::shared_ptr<Logger> m_logger;
	const std::shared_ptr<Config> m_config;

	std::mutex m_trackersMtx;
	std::map<ConnectionPair, std::shared_ptr<SingleTracker>> m_trackers;

	struct SingleTracker {
		IcmpPingTracker& m_icmpPingTracker;
		const std::shared_ptr<Utils::NumericStatisticsTracker> m_tracker;
		const Utils::Win32::Event m_exitEvent;
		const ConnectionPair m_pair;
		// Keep last so initialization finishes before starting the thread.
		const Utils::Win32::Thread m_workerThread;

		SingleTracker(Misc::IcmpPingTracker& icmpPingTracker, const ConnectionPair& pair)
			: m_icmpPingTracker(icmpPingTracker)
			, m_tracker(std::make_shared<Utils::NumericStatisticsTracker>(8, INT64_MAX, 60 * 1000 * 1000))
			, m_exitEvent(Utils::Win32::Event::Create())
			, m_pair(pair)
			, m_workerThread(std::format(L"XivAlexander::App::Network::IcmpPingTracker({:x})::SingleTracker({:x}: {} <-> {})",
					reinterpret_cast<size_t>(&icmpPingTracker), reinterpret_cast<size_t>(this),
					Utils::ToString(pair.Source), Utils::ToString(pair.Destination)
				), [this] { Run(); }) {
		}

		~SingleTracker() {
			m_exitEvent.Set();
			m_workerThread.Wait();
		}

	private:
		void Run() {

			const auto& logger = m_icmpPingTracker.m_pImpl->m_logger;
			const auto& config = m_icmpPingTracker.m_pImpl->m_config;
			try {
				const auto hIcmp = Utils::Win32::Icmp(IcmpCreateFile(), INVALID_HANDLE_VALUE);

				unsigned char sendBuf[32]{};
				unsigned char replyBuf[sizeof(ICMP_ECHO_REPLY) + sizeof sendBuf + 8]{};

				logger->Format(LogCategory::SocketHook,
					config->Runtime.GetLangId(),
					IDS_PINGTRACKER_START,
					Utils::ToString(m_pair.Source),
					Utils::ToString(m_pair.Destination));
				size_t consecutiveFailureCount = 0;
				do {
					const auto intervalUs = std::max<DWORD>(static_cast<DWORD>(Utils::SecondToMicrosecondMultiplier), static_cast<DWORD>(std::min<uint64_t>(INT32_MAX, m_tracker->NextBlankInUs())));
					const auto startUs = Utils::QpcUs();
					const auto ok = IcmpSendEcho2Ex(hIcmp, nullptr, nullptr, nullptr, m_pair.Source.s_addr, m_pair.Destination.s_addr, sendBuf, sizeof sendBuf, nullptr, replyBuf, sizeof replyBuf, 5000);
					const auto endUs = Utils::QpcUs();
					const auto latencyUs = endUs - startUs;
					auto waitTimeUs = static_cast<DWORD>(intervalUs - latencyUs);

					if (ok) {
						consecutiveFailureCount = 0;

						const auto latest = m_tracker->Latest();
						m_tracker->AddValue(latencyUs);

						// Confirm >=10% latency shifts immediately with another sample.
						if (latencyUs > 0 && 100 * std::abs(latest - latencyUs) / latencyUs >= 10)
							waitTimeUs = 1;
					} else
						consecutiveFailureCount++;

					if (m_exitEvent.Wait(waitTimeUs / 1000) != WAIT_TIMEOUT) {
						logger->Format(LogCategory::SocketHook,
							config->Runtime.GetLangId(),
							IDS_PINGTRACKER_END,
							Utils::ToString(m_pair.Source),
							Utils::ToString(m_pair.Destination));
						break;
					}

					if (consecutiveFailureCount >= 10) {
						logger->Format<LogLevel::Warning>(LogCategory::SocketHook,
							config->Runtime.GetLangId(),
							IDS_PINGTRACKER_END_FAILURE_COUNT,
							Utils::ToString(m_pair.Source),
							Utils::ToString(m_pair.Destination),
							10);
						break;
					}
				} while (true);
			} catch (const std::exception& e) {
				logger->Format<LogLevel::Error>(LogCategory::SocketHook,
					config->Runtime.GetLangId(),
					IDS_PINGTRACKER_END_ERROR,
					Utils::ToString(m_pair.Source),
					Utils::ToString(m_pair.Destination),
					e.what());
			}
		}
	};

	Implementation()
		: m_logger(Logger::Acquire())
		, m_config(Config::Acquire()) {
	}
};

XivAlexander::Misc::IcmpPingTracker::IcmpPingTracker()
	: m_pImpl(std::make_unique<Implementation>()) {
}

XivAlexander::Misc::IcmpPingTracker::~IcmpPingTracker() = default;

xivres::util::on_dtor XivAlexander::Misc::IcmpPingTracker::Track(const in_addr& source, const in_addr& destination) {
	const auto pair = ConnectionPair{source, destination};
	std::lock_guard lock(m_pImpl->m_trackersMtx);
	if (const auto it = m_pImpl->m_trackers.find(pair); it == m_pImpl->m_trackers.end())
		m_pImpl->m_trackers.emplace(pair, std::make_shared<Implementation::SingleTracker>(*this, pair));
	return xivres::util::on_dtor([this, pair] {
		std::lock_guard lock(m_pImpl->m_trackersMtx);
		m_pImpl->m_trackers.erase(pair);
	});
}

const Utils::NumericStatisticsTracker* XivAlexander::Misc::IcmpPingTracker::GetTrackerUs(const in_addr& source, const in_addr& destination) const {
	const auto pair = ConnectionPair{source, destination};
	std::lock_guard lock(m_pImpl->m_trackersMtx);
	if (const auto it = m_pImpl->m_trackers.find(pair); it != m_pImpl->m_trackers.end())
		return it->second->m_tracker.get();
	return nullptr;
}
