#include "pch.h"

#include <xivres/util.on_dtor.h>
#include "Game/SignatureDefinitions.h"

#include "Config.h"
#include "MainApp/App.h"
#include "MainApp/Features/MainThreadTimingHandler.h"
#include "MainApp/Features/NetworkTimingHandler.h"
#include "Misc/Hooks.h"
#include "Misc/Logger.h"

struct XivAlexander::Apps::MainApp::Features::MainThreadTimingHandler::Implementation {
	App& App;
	const std::shared_ptr<Config> Config;
	const std::shared_ptr<Misc::Logger> Logger;

	std::deque<int64_t> LastMessagePumpCounterUs;
	std::mutex MessagePumpGuaranteeMtx;
	std::set<int64_t> MessagePumpGuaranteeCounterUs;
	Utils::NumericStatisticsTracker MessagePumpIntervalTrackerUs{ 1024, 0 };

	UINT LastPeekMessageHadRemoveMsg{};
	int64_t LastLockedFramerateRenderIntervalUs{};
	int64_t LastLockedFramerateRenderDriftUs{};
	Utils::Win32::Handle HighResTimer{};

	int64_t LastOtherGameWindowCheckUs{};
	bool OtherGameWindowExists{};

	// Declared after detour state so destruction waits for active detour calls first.
	std::optional<Misc::Hooks::PointerFunctionOf<Game::Resolved::MessageLoopFn>> SingleMessageLoop;
	Misc::Hooks::ImportedFunction<BOOL, LPMSG, HWND, UINT, UINT, UINT> PeekMessageW{ "user32!PeekMessageW", "user32.dll", "PeekMessageW" };
	Misc::Hooks::ImportedFunction<void, DWORD> Sleep{ "kernel32!Sleep", "kernel32.dll", "Sleep" };
	Misc::Hooks::ImportedFunction<DWORD, DWORD, BOOL> SleepEx{ "kernel32!SleepEx", "kernel32.dll", "SleepEx" };

	xivres::util::on_dtor::multi Cleanup;

	Implementation(MainApp::App& app)
		: App(app)
		, Config(Config::Acquire())
		, Logger(Misc::Logger::Acquire()) {

		try {
			Game::Resolved::MainThreadTimingHandlerFunctions functions;
			if (const auto status = Game::Resolved::MainThreadTimingHandler.Resolve(functions); status != Game::Signatures::ResolveError::Ok)
				throw std::runtime_error(status.Detail);
			SingleMessageLoop.emplace("SingleMessageLoop", functions.SingleMessageLoop);
			Cleanup += SingleMessageLoop->SetHook([this]() { BeforePeekMessage(); return SingleMessageLoop->bridge(); });

		} catch (const std::exception& e) {
			Logger->Format<LogLevel::Info>(LogCategory::General, L"Hooking PeekMessageW instead of message loop: {}", e.what());

			Cleanup += PeekMessageW.SetHook([this](LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) mutable->BOOL {
				if (App.IsRunningOnGameMainThread()) {
					if (LastPeekMessageHadRemoveMsg == wRemoveMsg)
						BeforePeekMessage();
					else
						LastPeekMessageHadRemoveMsg = wRemoveMsg;
				}
				return PeekMessageW.bridge(lpMsg, hWnd, wMsgFilterMin, wMsgFilterMax, wRemoveMsg);
				});
		}

		Cleanup += Sleep.SetHook([this](DWORD dwMilliseconds) {
			if (!ShouldSkipSleep(dwMilliseconds))
				Sleep.bridge(dwMilliseconds);
			});

		Cleanup += SleepEx.SetHook([this](DWORD dwMilliseconds, BOOL bAlertable) -> DWORD {
			// Note: if the user have conditional frame rate limit, then SleepEx(50) will be called.
			if (bAlertable || !ShouldSkipSleep(dwMilliseconds))
				return SleepEx.bridge(dwMilliseconds, bAlertable);

			return 0;
			});

		HighResTimer = Utils::Win32::Handle(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS), HANDLE());
	}

	~Implementation() {
		Cleanup.clear();
	}

	bool ShouldSkipSleep(DWORD dwMilliseconds) const {
		static std::atomic<uint16_t> s_counter{0};
		if (dwMilliseconds > 1)
			return false;
		if (!Config->Runtime.FramerateControl.UseMoreCpuTime)
			return false;
		if (GetForegroundWindow() != App.GetGameWindowHandle())
			return false;
		if (!++s_counter)
			SwitchToThread();
		return true;
	}

	bool DoesOtherGameWindowExist(int64_t nowUs) {
		if (LastOtherGameWindowCheckUs && nowUs - LastOtherGameWindowCheckUs < Utils::SecondToMicrosecondMultiplier)
			return OtherGameWindowExists;
		LastOtherGameWindowCheckUs = nowUs;

		OtherGameWindowExists = false;
		for (HWND hwnd = nullptr; (hwnd = FindWindowExW(nullptr, hwnd, L"FFXIVGAME", nullptr));) {
			DWORD pid;
			GetWindowThreadProcessId(hwnd, &pid);
			if (pid != GetCurrentProcessId()) {
				OtherGameWindowExists = true;
				break;
			}
		}
		return OtherGameWindowExists;
	}

	bool ShouldLimitBackgroundFramerate(int64_t nowUs) {
		const auto& fc = Config->Runtime.FramerateControl;
		if (!fc.UseBackgroundLimit || fc.BackgroundLimit <= 0 || App.IsGameWindowFocused())
			return false;
		return !fc.BackgroundLimitOnlyWithMultipleInstances || DoesOtherGameWindowExist(nowUs);
	}

	void BeforePeekMessage() {
		const auto& rt = Config->Runtime;

		auto nowUs = Utils::QpcUs();

		int64_t waitUntilCounterUs = 0;
		{
			const auto lock = std::lock_guard(MessagePumpGuaranteeMtx);
			while (!MessagePumpGuaranteeCounterUs.empty() && *MessagePumpGuaranteeCounterUs.begin() <= nowUs)
				MessagePumpGuaranteeCounterUs.erase(MessagePumpGuaranteeCounterUs.begin());

			if (!MessagePumpGuaranteeCounterUs.empty() && *MessagePumpGuaranteeCounterUs.begin() - nowUs <= MessagePumpIntervalTrackerUs.Latest()) {
				waitUntilCounterUs = *MessagePumpGuaranteeCounterUs.begin();
				MessagePumpGuaranteeCounterUs.erase(MessagePumpGuaranteeCounterUs.begin());
			}
		}

		auto recordPumpInterval = false;
		if (!waitUntilCounterUs) {
			uint64_t waitForUs, waitForDrift;
			if (const auto networkingHelper = App.GetNetworkTimingHandler(); networkingHelper && rt.FramerateControl.Lock.Automatic) {
				const auto& group = networkingHelper->GetCooldownGroup(NetworkTimingHandler::CooldownGroup::Id_Gcd);
				if (group.DurationUs != UINT64_MAX) {
					const auto frameInterval = static_cast<int64_t>(RuntimeConfigRepository::CalculateLockFramerateIntervalUs(
						rt.FramerateControl.Lock.TargetFramerateRangeFrom,
						rt.FramerateControl.Lock.TargetFramerateRangeTo,
						group.DurationUs,
						rt.FramerateControl.Lock.MaximumRenderIntervalDeviation
					));
					if (frameInterval && LastLockedFramerateRenderIntervalUs && LastLockedFramerateRenderIntervalUs != frameInterval) {
						// The first frame on the new interval comes one new interval after the last on the old (or ASAP if that passed).
						const auto lastRenderUs = (nowUs - LastLockedFramerateRenderDriftUs) / LastLockedFramerateRenderIntervalUs * LastLockedFramerateRenderIntervalUs + LastLockedFramerateRenderDriftUs;
						const auto nextRenderUs = std::max(lastRenderUs + frameInterval, nowUs + 1);
						LastLockedFramerateRenderDriftUs = nextRenderUs % frameInterval;
					}
					waitForUs = LastLockedFramerateRenderIntervalUs = frameInterval;
					waitForDrift = LastLockedFramerateRenderDriftUs;
				} else {
					waitForUs = LastLockedFramerateRenderIntervalUs = static_cast<uint64_t>(1000000. / std::min(1000000., std::max(1., rt.FramerateControl.Lock.TargetFramerateRangeTo.Value())));
					waitForDrift = 0;
				}
			} else {
				waitForUs = rt.FramerateControl.Lock.Interval;
				waitForDrift = 0;
			}
			if (waitForUs) {
				recordPumpInterval = true;
				waitUntilCounterUs = (1 + (nowUs - waitForDrift) / waitForUs) * waitForUs + waitForDrift;
			}
		}

		const auto maxMsgWaitDuration = static_cast<DWORD>(
			ShouldLimitBackgroundFramerate(nowUs)
				? 1000 / rt.FramerateControl.BackgroundLimit
				: 0);
		if (maxMsgWaitDuration)
			(void)MsgWaitForMultipleObjectsEx(0, nullptr, maxMsgWaitDuration, QS_ALLINPUT, MWMO_INPUTAVAILABLE);

		if (waitUntilCounterUs > 0 && !LastMessagePumpCounterUs.empty()) {
			if (rt.FramerateControl.UseMoreCpuTime) {
				while (waitUntilCounterUs > Utils::QpcUs())
					(void)0;
			} else {
				const auto remainingUs = waitUntilCounterUs - Utils::QpcUs();
				if (remainingUs > 0) {
					// 100-nanosecond intervals, negative for relative time
					const auto li = LARGE_INTEGER{.QuadPart = remainingUs * -10 };
					SetWaitableTimer(HighResTimer, &li, 0, nullptr, nullptr, FALSE);
					WaitForSingleObject(HighResTimer, INFINITE);
				}
			}
			LastMessagePumpCounterUs.push_back(Utils::QpcUs());
		} else {
			LastMessagePumpCounterUs.push_back(maxMsgWaitDuration ? Utils::QpcUs() : nowUs);
			recordPumpInterval = true;
		}
		if (recordPumpInterval && LastMessagePumpCounterUs.size() >= 2)
			MessagePumpIntervalTrackerUs.AddValue(LastMessagePumpCounterUs[LastMessagePumpCounterUs.size() - 1] - LastMessagePumpCounterUs[LastMessagePumpCounterUs.size() - 2]);
		if (LastMessagePumpCounterUs.size() > 2 && LastMessagePumpCounterUs.back() - LastMessagePumpCounterUs.front() >= Utils::SecondToMicrosecondMultiplier)
			LastMessagePumpCounterUs.pop_front();
	}
};

XivAlexander::Apps::MainApp::Features::MainThreadTimingHandler::MainThreadTimingHandler(App& app)
	: m_pImpl(std::make_unique<Implementation>(app)) {

}

const Utils::NumericStatisticsTracker& XivAlexander::Apps::MainApp::Features::MainThreadTimingHandler::GetMessagePumpIntervalTrackerUs() const {
	return m_pImpl->MessagePumpIntervalTrackerUs;
}

void XivAlexander::Apps::MainApp::Features::MainThreadTimingHandler::GuaranteePumpBeginCounterAt(int64_t counterUs) {
	const auto lock = std::lock_guard(m_pImpl->MessagePumpGuaranteeMtx);
	m_pImpl->MessagePumpGuaranteeCounterUs.insert(counterUs);
}

XivAlexander::Apps::MainApp::Features::MainThreadTimingHandler::~MainThreadTimingHandler() = default;
