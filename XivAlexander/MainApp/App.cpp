#include "pch.h"
#include "MainApp/App.h"

#include <XivAlexander/XivAlexander.h>
#include "Utils/Win32/Resource.h"
#include "Utils/Win32/TaskDialogBuilder.h"

#include "Config.h"

#include "resource.h"
#include "MainApp/Features/AllIpcMessageLogger.h"
#include "MainApp/Features/AltCodecMusicSupport.h"
#include "MainApp/Features/AudioResampler.h"
#include "MainApp/Features/CrowdFix.h"
#include "MainApp/Features/DisplayLanguage.h"
#include "MainApp/Features/FontReplacement.h"
#include "MainApp/Features/ImeModeIndicator.h"
#include "MainApp/Features/IpcTypeFinder.h"
#include "MainApp/Features/LoginSessions.h"
#include "MainApp/Features/MainThreadTimingHandler.h"
#include "MainApp/Features/NetworkTimingHandler.h"
#include "MainApp/Features/OutgoingText.h"
#include "MainApp/Features/PatchCode.h"
#include "MainApp/Features/SocketHook.h"
#include "MainApp/Modding/ResourceOverrider.h"
#include "MainApp/Modding/VirtualSqPacks.h"
#include "MainApp/Windows/LogWindow.h"
#include "MainApp/Windows/MainWindow.h"
#include "Misc/DebuggerDetectionDisabler.h"
#include "Misc/FreeGameMutex.h"
#include "Misc/GameInstallationDetector.h"
#include "Misc/Hooks.h"
#include "Misc/Logger.h"
#include "Misc/OpcodeGuesser.h"

struct XivAlexander::Apps::MainApp::App::Implementation_GameWindow final {
	App& App;
	const std::shared_ptr<Config> Config;

	std::mutex RunOnGameLoopMtx;
	std::queue<std::function<void()>> RunOnGameLoopQueue{};
	std::atomic<bool> HasPendingGameLoopWork{};

	std::atomic<HWND> Handle{};
	std::atomic<DWORD> ThreadId{};
	std::atomic<bool> IsFocused{};
	std::shared_ptr<Misc::Hooks::WndProcFunction> SubclassHook{};

	std::mutex TitleMtx;
	std::string TitleAlias;
	std::wstring OriginalTitle;
	std::wstring AppliedTitle;

	xivres::util::on_dtor::multi Cleanup;

	const Utils::Win32::Event ReadyEvent = Utils::Win32::Event::Create();
	const Utils::Win32::Event StopEvent = Utils::Win32::Event::Create();
	const Utils::Win32::Thread InitThread;  // Must be the last member variable

	Implementation_GameWindow(MainApp::App& app);
	~Implementation_GameWindow();

	void InitializeThreadBody();

	[[nodiscard]] HWND GetHwnd(bool wait = false) const;
	[[nodiscard]] DWORD GetThreadId(bool wait = false) const;

	void RunOnGameLoop(std::function<void()> f);

	void SetTitleAlias(std::string alias);
	void UpdateWindowTitle(bool removeDecoration = false);

	LRESULT CALLBACK SubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

struct XivAlexander::Apps::MainApp::App::Implementation {
	App& App;
	const Utils::Win32::LoadedModule MyModule;
	const std::shared_ptr<Misc::DebuggerDetectionDisabler> DebuggerDetectionDisabler;
	const std::shared_ptr<Misc::Logger> Logger;
	const std::shared_ptr<Config> Config;

	xivres::util::on_dtor::multi Cleanup;
	std::recursive_mutex FeatureMtx;

	bool WindowGhostingDisabled = false;

	std::optional<Features::PatchCode> PatchCode;
	std::optional<Features::AudioResampler> AudioResampler;
	std::optional<Misc::OpcodeGuesser> OpcodeGuesser;
	
	// Mandatory, but initialize late
	std::optional<Features::SocketHook> SocketHook;
	std::optional<Features::Modding::ResourceOverrider> ResourceOverrider;
	std::optional<Features::AltCodecMusicSupport> AltCodecMusicSupport;

	// Read by other threads through the getters. Set with Make and cleared with Remove.
	std::atomic<std::shared_ptr<Features::LoginSessions>> LoginSessions;
	std::atomic<std::shared_ptr<Features::CrowdFix>> CrowdFix;
	std::atomic<std::shared_ptr<Features::NetworkTimingHandler>> NetworkTimingHandler;
	std::atomic<std::shared_ptr<Features::MainThreadTimingHandler>> MainThreadTimingHandler;

	std::optional<Features::ImeModeIndicator> ImeModeIndicator;
	std::optional<Features::DisplayLanguage> DisplayLanguage;
	std::optional<Features::FontReplacement> FontReplacement;
	std::optional<Features::OutgoingText> OutgoingText;
	std::optional<Features::IpcTypeFinder> IpcTypeFinder;
	std::optional<Features::AllIpcMessageLogger> AllIpcMessageLogger;

	std::optional<Window::LogWindow> LogWindow;
	std::optional<Window::MainWindow> MainWindow;

	Misc::Hooks::ImportedFunction<void, UINT> ExitProcess{ "kernel32!ExitProcess", "kernel32.dll", "ExitProcess" };

	void SetupMainWindow() {
		if (MainWindow)
			return;

		MainWindow.emplace(App, [this] {
			if (this->App.m_bInternalUnloadInitiated)
				return;

			if (const auto err = App.IsUnloadable(); !err.empty()) {
				Dll::MessageBoxF(MainWindow->Handle(), MB_ICONERROR, Config->Runtime.FormatStringRes(IDS_ERROR_UNLOAD_XIVALEXANDER, err));
				return;
			}

			this->App.m_bInternalUnloadInitiated = true;
			void(Utils::Win32::Thread(L"XivAlexander::MainApp::App::Implementation::SetupMainWindow::Unloader", [] {
				Dll::DisableAllApps(nullptr);
				}, Utils::Win32::LoadedModule::LoadMore(Dll::Module())));
			});
	}

	Implementation(MainApp::App& app)
		: App(app)
		, MyModule(Utils::Win32::LoadedModule::LoadMore(Dll::Module()))
		, DebuggerDetectionDisabler(Misc::DebuggerDetectionDisabler::Acquire())
		, Logger(Misc::Logger::Acquire())
		, Config(Config::Acquire()) {

		Cleanup += Config->Runtime.GameWindow.DisableGhosting.AddAndCallOnChange([this] {
			if (Config->Runtime.GameWindow.DisableGhosting)
				DisableProcessWindowsGhosting();
			else if (WindowGhostingDisabled)
				Logger->Log(LogCategory::General, "Window ghosting stays disabled until the game restarts.");
			WindowGhostingDisabled |= Config->Runtime.GameWindow.DisableGhosting.Value();
		});

		Cleanup += [&app] {
			if (const auto hwnd = app.m_pGameWindow->GetHwnd(false)) {
				// Make sure our window procedure hook isn't in progress
				SendMessageW(hwnd, WM_NULL, 0, 0);
			}
		};
	}

	~Implementation() {
		Cleanup.clear();
	}

	template<typename TFeature, typename... TArgs>
	void Make(std::atomic<std::shared_ptr<TFeature>>& slot, TArgs&&... args) {
		std::lock_guard lock(FeatureMtx);
		Remove(slot);
		slot.store(std::make_shared<TFeature>(std::forward<TArgs>(args)...));
	}

	// Destroys the feature on this thread once callers holding it from a getter finish.
	template<typename TFeature>
	void Remove(std::atomic<std::shared_ptr<TFeature>>& slot) {
		std::lock_guard lock(FeatureMtx);
		auto feature = slot.exchange(nullptr);
		while (feature && feature.use_count() > 1)
			Sleep(1);
	}

	[[nodiscard]] std::vector<std::wstring> GetEnabledVersionSensitiveFeatures() const {
		const auto& runtime = Config->Runtime;
		std::vector<std::wstring> features;
		if (runtime.Modding.Enabled)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_MODDING));
		if (runtime.Launch.UseLoginSessionSwitching)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_LOGINSESSIONS));
		{
			const auto& digests = runtime.Opcodes.EnabledPatchCodes.Value();
			for (const auto& entry : *Config->PatchCode.GetEntries()) {
				if (std::ranges::find(digests, entry.Digest) != digests.end())
					features.emplace_back(runtime.FormatStringRes(IDS_VERSIONSENSITIVE_PATCHCODE, xivres::util::unicode::convert<std::wstring>(entry.Patch.Name)));
			}
		}
		if (runtime.Audio.OutputSamplingRate != Features::AudioResampler::GameDefault)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_SAMPLINGRATE));
		if (runtime.Audio.SoxrResampler.Enabled)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_SOXR));
		if (runtime.Modding.UseAltCodecMusicSupport)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_ALTCODEC));
		if (runtime.GameWindow.UseImeModeIndicator)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_IMEMODEINDICATOR));
		if (runtime.CrowdFix.Enabled)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_CROWDFIX));
		if (Features::DisplayLanguage::IsNeeded())
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_DISPLAYLANGUAGE));
		if (runtime.FontReplacement.Enabled)
			features.emplace_back(runtime.GetStringRes(IDS_VERSIONSENSITIVE_FONTREPLACEMENT));
		return features;
	}

	void AskVersionSensitiveFeatures(HWND hParent, bool onStartup) {
		using Decision = RuntimeConfigRepository::VersionSensitiveFeaturesDecision;
		auto& runtime = Config->Runtime;

		const auto features = GetEnabledVersionSensitiveFeatures();
		if (features.empty()) {
			runtime.DecideVersionSensitiveFeatures(Decision::Keep);
			return;
		}

		std::wstring gameVersion;
		try {
			gameVersion = xivres::util::unicode::convert<std::wstring>(Misc::GameInstallationDetector::GetGameReleaseInfo().GameVersion);
		} catch (...) {
		}

		std::wstring list;
		for (const auto& feature : features)
			list += std::format(L"\n• {}", feature);

		static constexpr int IdKeep = 1001;
		static constexpr int IdKeepTemporarily = 1002;
		static constexpr int IdDisableTemporarily = 1003;
		static constexpr int IdDisable = 1004;
		const auto choice = Utils::Win32::TaskDialog::Builder()
			.WithWindowTitle(Dll::GetGenericMessageBoxTitle())
			.WithParentWindow(hParent)
			.WithInstance(Dll::Module())
			.WithAllowDialogCancellation()
			.WithMainIcon(IDI_TRAY_ICON)
			.WithMainInstruction(std::wstring(runtime.GetStringRes(IDS_VERSIONSENSITIVE_TITLE)))
			.WithContent(runtime.FormatStringRes(IDS_VERSIONSENSITIVE_CONTENT, gameVersion, list))
			.WithButton({.IdSet = true, .Id = IdKeep, .Text = std::wstring(runtime.GetStringRes(IDS_VERSIONSENSITIVE_KEEP))})
			.WithButton({.IdSet = true, .Id = IdKeepTemporarily, .Text = std::wstring(runtime.GetStringRes(IDS_VERSIONSENSITIVE_KEEPTEMPORARILY))})
			.WithButton({.IdSet = true, .Id = IdDisableTemporarily, .Text = std::wstring(runtime.GetStringRes(IDS_VERSIONSENSITIVE_DISABLETEMPORARILY))})
			.WithButton({.IdSet = true, .Id = IdDisable, .Text = std::wstring(runtime.GetStringRes(IDS_VERSIONSENSITIVE_DISABLE))})
			.WithButtonCommandLinks()
			.WithButtonDefault(IdDisableTemporarily)
			.Build()
			.Show()
			.Button;

		switch (choice) {
			case IdKeep:
				runtime.DecideVersionSensitiveFeatures(Decision::Keep);
				break;
			case IdKeepTemporarily:
				runtime.DecideVersionSensitiveFeatures(Decision::KeepTemporarily);
				break;
			case IdDisable:
				runtime.DecideVersionSensitiveFeatures(Decision::Disable);
				break;
			case IdDisableTemporarily:
				runtime.DecideVersionSensitiveFeatures(Decision::DisableTemporarily);
				break;
			default:
				if (onStartup)
					runtime.DecideVersionSensitiveFeatures(Decision::DisableTemporarily);
				break;
		}
	}

	void BindVersionSensitive(ConfigItemBase& item, const std::function<void()>& update, std::function<void()> onUnbind) {
		Cleanup += item.AddAndCallOnChange(update, std::move(onUnbind));
		Cleanup += Config->Runtime.OnVersionSensitiveFeaturesAllowedChange(update);
	}

	void LoadAfterThisConstruct() {
		if (!Config->Runtime.IsVersionSensitiveFeaturesDecided()) {
			try {
				AskVersionSensitiveFeatures(nullptr, true);
			} catch (const std::exception& e) {
				Logger->Format<LogLevel::Error>(LogCategory::General, "Failed to ask about game-version-sensitive features: {}", e.what());
			}
		}

		PatchCode.emplace();
		// Must be set up before the game initializes audio.
		AudioResampler.emplace();
		Cleanup += [this] { AudioResampler.reset(); };

		OpcodeGuesser.emplace();
		
		SocketHook.emplace(App);
		Cleanup += [this] { SocketHook.reset(); };

		ResourceOverrider.emplace(App);
		Cleanup += [this] { ResourceOverrider.reset(); };

		AltCodecMusicSupport.emplace();
		Cleanup += [this] { AltCodecMusicSupport.reset(); };

		// Before the main window, which lists and receives sessions.
		Make(LoginSessions);
		Cleanup += [this] { Remove(LoginSessions); };
		{
			const auto showSelectedAlias = [this] {
				const auto loginSessions = LoginSessions.load();
				if (!loginSessions)
					return;
				const auto sessions = loginSessions->GetSessions();
				const auto selected = loginSessions->GetSelectedIndex();
				App.m_pGameWindow->SetTitleAlias(selected < sessions.size() ? sessions[selected].Alias : std::string());
			};
			Cleanup += LoginSessions.load()->OnChange(showSelectedAlias);
			showSelectedAlias();
		}

		Scintilla_RegisterClasses(Dll::Module());
		Cleanup += [] { Scintilla_ReleaseResources(); };

		SetupMainWindow();
		Cleanup += [this] { MainWindow.reset(); };

		Cleanup += ExitProcess.SetHook([this](UINT exitCode) {
			if (this->MainWindow)
				SendMessageW(this->MainWindow->Handle(), WM_CLOSE, exitCode, 2);
			TerminateProcess(GetCurrentProcess(), exitCode);
			});

		Cleanup += Config->Runtime.NetworkTiming.Enabled.AddAndCallOnBoolChange(
			[this] { Make(NetworkTimingHandler, App); },
			[this] { Remove(NetworkTimingHandler); });

		Cleanup += Config->Runtime.FramerateControl.UseMainThreadTimingHandler.AddAndCallOnBoolChange(
			[this] { Make(MainThreadTimingHandler, App); },
			[this] { Remove(MainThreadTimingHandler); });

		Cleanup += Config->Runtime.Opcodes.UseOpcodeFinder.AddAndCallOnBoolChange(
			[this] {
				std::lock_guard lock(FeatureMtx);
				IpcTypeFinder.emplace(App);
			},
			[this] {
				std::lock_guard lock(FeatureMtx);
				IpcTypeFinder.reset();
			});

		Cleanup += Config->Runtime.Opcodes.UseAllIpcMessageLogger.AddAndCallOnBoolChange(
			[this] {
				std::lock_guard lock(FeatureMtx);
				AllIpcMessageLogger.emplace(App);
			},
			[this] {
				std::lock_guard lock(FeatureMtx);
				AllIpcMessageLogger.reset();
			});

		Cleanup += Config->Runtime.Ui.LogWindow.Show.AddAndCallOnBoolChange(
			[this] {
				std::lock_guard lock(FeatureMtx);
				LogWindow.emplace();
			},
			[this] {
				std::lock_guard lock(FeatureMtx);
				LogWindow.reset();
			});

		{
			const auto updateAltCodecMusicSupport = [this] {
				std::lock_guard lock(FeatureMtx);
				if (Config->Runtime.Modding.UseAltCodecMusicSupport && Config->Runtime.AreVersionSensitiveFeaturesAllowed(LogCategory::AltCodecMusic, "Alternate codecs for musics"))
					AltCodecMusicSupport->Enable();
				else
					AltCodecMusicSupport->Disable();
			};
			BindVersionSensitive(Config->Runtime.Modding.UseAltCodecMusicSupport, updateAltCodecMusicSupport, [this] {
				std::lock_guard lock(FeatureMtx);
				AltCodecMusicSupport->Disable();
			});
		}

		{
			const auto updateImeModeIndicator = [this] {
				std::lock_guard lock(FeatureMtx);
				if (Config->Runtime.GameWindow.UseImeModeIndicator && Config->Runtime.AreVersionSensitiveFeaturesAllowed(LogCategory::General, "IME mode indicator for Korean and Chinese IMEs")) {
					if (!ImeModeIndicator)
						ImeModeIndicator.emplace();
				} else {
					ImeModeIndicator.reset();
				}
			};
			BindVersionSensitive(Config->Runtime.GameWindow.UseImeModeIndicator, updateImeModeIndicator, [this] {
				std::lock_guard lock(FeatureMtx);
				ImeModeIndicator.reset();
			});
		}

		{
			const auto updateDisplayLanguage = [this] {
				std::lock_guard lock(FeatureMtx);
				if (Features::DisplayLanguage::IsNeeded() && Config->Runtime.AreVersionSensitiveFeaturesAllowed(LogCategory::GameResourceOverrider, "Display language")) {
					if (DisplayLanguage)
						DisplayLanguage->Update();
					else
						DisplayLanguage.emplace();
				} else {
					DisplayLanguage.reset();
				}
			};
			auto& languages = Config->Runtime.Modding.Languages;
			BindVersionSensitive(languages.ResourceOverride, updateDisplayLanguage, [this] {
				std::lock_guard lock(FeatureMtx);
				DisplayLanguage.reset();
			});
			Cleanup += languages.TalkLines.OnChange(updateDisplayLanguage);
			Cleanup += Config->Runtime.Modding.Enabled.OnChange(updateDisplayLanguage);
		}

		{
			using Fix = Features::CrowdFix::Fix;
			auto& runtime = Config->Runtime;
			const auto updateCrowdFix = [this] {
				std::lock_guard lock(FeatureMtx);
				auto& rt = Config->Runtime;
				if (rt.CrowdFix.Enabled && rt.AreVersionSensitiveFeaturesAllowed(LogCategory::General, "CrowdFix")) {
					if (!CrowdFix.load())
						Make(CrowdFix, [&rt](Fix fix) { return Features::CrowdFix::ConfigItemOf(rt, fix).Value(); });
				} else {
					Remove(CrowdFix);
				}
			};
			BindVersionSensitive(runtime.CrowdFix.Enabled, updateCrowdFix, [this] { Remove(CrowdFix); });
			for (size_t i = 0; i < static_cast<size_t>(Fix::Count); i++) {
				const auto fix = static_cast<Fix>(i);
				auto& item = Features::CrowdFix::ConfigItemOf(runtime, fix);
				Cleanup += item.OnChange([this, fix, &item] {
					if (const auto crowdFix = CrowdFix.load())
						crowdFix->SetEnabled(fix, item.Value());
				});
			}
		}

		{
			const auto updateOutgoingText = [this] {
				std::lock_guard lock(FeatureMtx);
				OutgoingText.reset();
				if (Config->Runtime.Modding.Enabled)
					OutgoingText.emplace(App, Config->Runtime.AreVersionSensitiveFeaturesAllowed(LogCategory::SocketHook, "Changing merged names in chat back"));
			};
			BindVersionSensitive(Config->Runtime.Modding.Enabled, updateOutgoingText, [this] {
				std::lock_guard lock(FeatureMtx);
				OutgoingText.reset();
			});
		}

		{
			// Runs off the game thread, which waits for it.
			const auto updateFontReplacement = [this] {
				std::lock_guard lock(FeatureMtx);
				if (Config->Runtime.FontReplacement.Enabled && Config->Runtime.AreVersionSensitiveFeaturesAllowed(LogCategory::FontReplacement, "Font replacement")) {
					if (!FontReplacement) {
						try {
							FontReplacement.emplace(App);
						} catch (const std::exception& e) {
							Logger->Format<LogLevel::Error>(LogCategory::FontReplacement, "Font replacement is off: {}", e.what());
						}
					}
				} else {
					FontReplacement.reset();
				}
			};
			BindVersionSensitive(Config->Runtime.FontReplacement.Enabled, updateFontReplacement, [this] {
				std::lock_guard lock(FeatureMtx);
				FontReplacement.reset();
			});
		}
	}
};

XivAlexander::Apps::MainApp::App::Implementation_GameWindow::Implementation_GameWindow(MainApp::App& app)
	: App(app)
	, Config(Config::Acquire())
	, InitThread(Utils::Win32::Thread(L"XivAlexander::MainApp::App::Implementation_GameWindow::Initializer", [this] { InitializeThreadBody(); })) {
}

XivAlexander::Apps::MainApp::App::Implementation_GameWindow::~Implementation_GameWindow() {
	StopEvent.Set();
	ReadyEvent.Set();
	InitThread.Wait();
	Cleanup.clear();
}

void XivAlexander::Apps::MainApp::App::Implementation_GameWindow::InitializeThreadBody() {
	HWND hWnd{};
	do {
		if (StopEvent.Wait(100) == WAIT_OBJECT_0)
			return;
		hWnd = Dll::FindGameMainWindow(false);
	} while (!hWnd);

	ThreadId.store(GetWindowThreadProcessId(hWnd, nullptr));
	SubclassHook = std::make_shared<Misc::Hooks::WndProcFunction>("GameMainWindow", hWnd);
	IsFocused.store(GetForegroundWindow() == hWnd);
	Handle.store(hWnd);

	Cleanup += SubclassHook->SetHook([this](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
		return SubclassProc(hwnd, msg, wParam, lParam);
		});

	Cleanup += Config->Runtime.GameWindow.AlwaysOnTop.AddAndCallOnChange([this] {
		SetWindowPos(Handle.load(), Config->Runtime.GameWindow.AlwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	});
	Cleanup += [this] { SetWindowPos(Handle.load(), HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); };

	Cleanup += Config->Runtime.GameWindow.TitleMode.AddAndCallOnChange([this] { UpdateWindowTitle(); });
	Cleanup += Config->Runtime.GameWindow.TitlePrefixFormat.OnChange([this] { UpdateWindowTitle(); });
	Cleanup += Config->Runtime.GameWindow.TitleSuffixFormat.OnChange([this] { UpdateWindowTitle(); });
	Cleanup += [this] { UpdateWindowTitle(true); };

	ReadyEvent.Set();
	RunOnGameLoop([this] {
		Window::SetWindowAppUserModelId(Handle.load(), L"SquareEnix.FFXIV", *App.m_pImpl->Logger, "the game window");
	});
}

void XivAlexander::Apps::MainApp::App::Implementation_GameWindow::RunOnGameLoop(std::function<void()> f) {
	if (App.m_bInternalUnloadInitiated)
		return f();

	ReadyEvent.Wait();
	const auto hWnd = Handle.load();
	if (!hWnd)
		return f();

	const auto hEvent = Utils::Win32::Event::Create();
	{
		std::lock_guard lock(RunOnGameLoopMtx);
		RunOnGameLoopQueue.emplace([this, &f, &hEvent] {
			try {
				try {
					f();
				} catch (const _com_error& e) {
					if (e.Error() != HRESULT_FROM_WIN32(ERROR_CANCELLED))
						throw Utils::Win32::Error(e);
				}
			} catch (const std::exception& e) {
				App.m_pImpl->Logger->Log(LogCategory::General, App.m_pImpl->Config->Runtime.FormatStringRes(IDS_ERROR_UNEXPECTED, e.what()), LogLevel::Error);
			} catch (...) {
				App.m_pImpl->Logger->Log(LogCategory::General, App.m_pImpl->Config->Runtime.FormatStringRes(IDS_ERROR_UNEXPECTED, L"?"), LogLevel::Error);
			}
			hEvent.Set();
			});
		HasPendingGameLoopWork.store(true, std::memory_order_release);
	}

	SendMessageW(hWnd, WM_NULL, 0, 0);
	hEvent.Wait();
}

void XivAlexander::Apps::MainApp::App::Implementation_GameWindow::SetTitleAlias(std::string alias) {
	{
		const auto lock = std::lock_guard(TitleMtx);
		if (TitleAlias == alias)
			return;
		TitleAlias = std::move(alias);
	}
	UpdateWindowTitle();
}

void XivAlexander::Apps::MainApp::App::Implementation_GameWindow::UpdateWindowTitle(bool removeDecoration) {
	const auto lock = std::lock_guard(TitleMtx);
	const auto hWnd = Handle.load();
	if (!hWnd)
		return;

	auto current = Utils::Win32::GetWindowString(hWnd);

	if (AppliedTitle.empty() || current != AppliedTitle) {
		OriginalTitle = std::move(current);

		const auto pid = GetCurrentProcessId();
		if (const auto prefix = std::format(L"{} - ", pid); OriginalTitle.starts_with(prefix))
			OriginalTitle.erase(0, prefix.length());
		if (const auto suffix = std::format(L" ({})", pid); OriginalTitle.ends_with(suffix))
			OriginalTitle.resize(OriginalTitle.size() - suffix.length());
	}

	std::string format;
	if (!removeDecoration) {
		switch (Config->Runtime.GameWindow.TitleMode) {
			case GameWindowTitleMode::None:
				break;
			case GameWindowTitleMode::Prefix:
				format = Config->Runtime.GameWindow.TitlePrefixFormat.Value();
				break;
			case GameWindowTitleMode::Suffix:
				format = Config->Runtime.GameWindow.TitleSuffixFormat.Value();
				break;
		}
	}

	if (format.empty()) {
		if (AppliedTitle.empty())
			return;
		AppliedTitle.clear();
		SetWindowTextW(hWnd, OriginalTitle.c_str());
		return;
	}

	const auto pid = std::to_wstring(GetCurrentProcessId());
	const auto alias = xivres::util::unicode::convert<std::wstring>(TitleAlias);
	const std::pair<std::wstring_view, std::wstring_view> placeholders[]{
		{L"{title}", OriginalTitle},
		{L"{pid}", pid},
		{L"{alias}", alias},
		{L"{alias_or_pid}", alias.empty() ? std::wstring_view(pid) : std::wstring_view(alias)},
	};
	const auto formatW = xivres::util::unicode::convert<std::wstring>(format);
	std::wstring title;
	for (size_t i = 0; i < formatW.size();) {
		const auto it = std::ranges::find_if(placeholders, [&](const auto& p) { return std::wstring_view(formatW).substr(i).starts_with(p.first); });
		if (it == std::end(placeholders)) {
			title += formatW[i++];
		} else {
			title += it->second;
			i += it->first.size();
		}
	}

	AppliedTitle = title;
	SetWindowTextW(hWnd, title.c_str());
}

HWND XivAlexander::Apps::MainApp::App::Implementation_GameWindow::GetHwnd(bool wait) const {
	if (wait && ReadyEvent.Wait(false, { StopEvent }) == WAIT_OBJECT_0 + 1)
		return nullptr;
	return Handle.load();
}

DWORD XivAlexander::Apps::MainApp::App::Implementation_GameWindow::GetThreadId(bool wait) const {
	if (wait && ReadyEvent.Wait(false, { StopEvent }) == WAIT_OBJECT_0 + 1)
		return 0;
	return ThreadId.load();
}

bool XivAlexander::Apps::MainApp::App::IsGameWindowFocused() const {
	return m_pGameWindow && m_pGameWindow->IsFocused.load();
}

LRESULT CALLBACK XivAlexander::Apps::MainApp::App::Implementation_GameWindow::SubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	if (HasPendingGameLoopWork.load(std::memory_order_acquire)) {
		for (;;) {
			std::function<void()> fn;
			{
				std::lock_guard lock(RunOnGameLoopMtx);
				if (RunOnGameLoopQueue.empty()) {
					HasPendingGameLoopWork.store(false, std::memory_order_release);
					break;
				}
				fn = std::move(RunOnGameLoopQueue.front());
				RunOnGameLoopQueue.pop();
			}
			fn();
		}
	}

	switch (msg) {
		case WM_SETFOCUS:
			IsFocused.store(true);
			break;
		case WM_KILLFOCUS:
			IsFocused.store(false);
			break;
	}

	return SubclassHook->bridge(hwnd, msg, wParam, lParam);
}

xivres::util::listener_manager<XivAlexander::Apps::MainApp::App, void, XivAlexander::Apps::MainApp::App&> XivAlexander::Apps::MainApp::App::OnAppCreated;

XivAlexander::Apps::MainApp::App::App()
	: m_pImpl(std::make_unique<Implementation>(*this))
	, m_pGameWindow(std::make_unique<Implementation_GameWindow>(*this))
	, m_loadCompleteEvent(Utils::Win32::Event::Create())
	, m_myLoop(L"XivAlexander::MainApp::App::CustomMessageLoopBody", [this] { CustomMessageLoopBody(); }) {
	m_loadCompleteEvent.Wait();
}

XivAlexander::Apps::MainApp::App::~App() {
	m_loadCompleteEvent.Set();

	if (!IsUnloadable().empty()) {
		// Force-terminate if unloading while IsUnloadable is still set.
		TerminateProcess(GetCurrentProcess(), 0);
	}

	if (m_pImpl->MainWindow)
		SendMessageW(m_pImpl->MainWindow->Handle(), WM_CLOSE, 0, 1);

	m_myLoop.Wait();

	if (!m_bInternalUnloadInitiated) {
		// Force-terminate on ungraceful DllMain process detach to avoid teardown errors.
		TerminateProcess(GetCurrentProcess(), 0);
	}

	// Keep m_pImpl valid until every feature's destructor finishes unhooking game threads.
	delete m_pImpl.get();
	(void)m_pImpl.release();
}

void XivAlexander::Apps::MainApp::App::CustomMessageLoopBody() {
	const auto activationContextCleanup = Dll::ActivationContext().With();

	// File dialogs require an STA instead of the game's MTA.
	const auto comInitialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
	const auto comCleanup = xivres::util::on_dtor([comInitialized] {
		if (comInitialized)
			CoUninitialize();
	});

	m_pImpl->LoadAfterThisConstruct();

	m_pImpl->Logger->Log(LogCategory::General, m_pImpl->Config->Runtime.GetLangId(), IDS_LOG_XIVALEXANDER_INITIALIZED);

	try {
		Misc::FreeGameMutex::FreeGameMutex();
	} catch (const std::exception& e) {
		m_pImpl->Logger->Format<LogLevel::Warning>(LogCategory::General, m_pImpl->Config->Runtime.GetLangId(), IDS_ERROR_FREEGAMEMUTEX, e.what());
	}

	m_loadCompleteEvent.Set();
	OnAppCreated(*this);

	MSG msg;
	while (GetMessageW(&msg, nullptr, 0, 0)) {
		auto processed = false;

		for (const auto pWindow : Window::BaseWindow::All()) {
			if (!pWindow || pWindow->IsDestroyed())
				continue;

			const auto hWnd = pWindow->Handle();

			if (const auto hAccel = pWindow->GetThreadAcceleratorTable()) {
				if (TranslateAcceleratorW(hWnd, hAccel, &msg)) {
					processed = true;
					break;
				}
			}

			if (hWnd != msg.hwnd && !IsChild(hWnd, msg.hwnd))
				continue;

			if (const auto hAccel = pWindow->GetWindowAcceleratorTable()) {
				if (TranslateAcceleratorW(hWnd, hAccel, &msg)) {
					processed = true;
					break;
				}
			}

			if (pWindow->IsDialogLike() && ((processed = IsDialogMessageW(hWnd, &msg))))
				break;
		}

		if (!processed) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}
}

HWND XivAlexander::Apps::MainApp::App::GetGameWindowHandle(bool wait) const {
	return m_pGameWindow->GetHwnd(wait);
}

HWND XivAlexander::Apps::MainApp::App::GetMainWindowHandle() const {
	return m_pImpl->MainWindow ? m_pImpl->MainWindow->Handle() : nullptr;
}

DWORD XivAlexander::Apps::MainApp::App::GetGameWindowThreadId(bool wait) const {
	return m_pGameWindow->GetThreadId(wait);
}

bool XivAlexander::Apps::MainApp::App::IsRunningOnGameMainThread() const {
	return GetCurrentThreadId() == m_pGameWindow->ThreadId.load();
}

void XivAlexander::Apps::MainApp::App::RunOnGameLoop(std::function<void()> f) {
	m_pGameWindow->RunOnGameLoop(std::move(f));
}

std::string XivAlexander::Apps::MainApp::App::IsUnloadable() const {
	if (const auto pszDisabledReason = Dll::GetUnloadDisabledReason())
		return pszDisabledReason;

	if (m_pImpl == nullptr || m_pGameWindow == nullptr)
		return "";

	if (m_pImpl->ResourceOverrider && m_pImpl->ResourceOverrider->GetVirtualSqPacks())
		return xivres::util::unicode::convert<std::string>(m_pImpl->Config->Runtime.GetStringRes(IDS_NOUNLOADREASON_MODACTIVE));

	if (m_pImpl->SocketHook && !m_pImpl->SocketHook->IsUnloadable())
		return xivres::util::unicode::convert<std::string>(m_pImpl->Config->Runtime.GetStringRes(IDS_NOUNLOADREASON_SOCKET));

	if (m_pGameWindow->SubclassHook && !m_pGameWindow->SubclassHook->IsDisableable())
		return xivres::util::unicode::convert<std::string>(m_pImpl->Config->Runtime.GetStringRes(IDS_NOUNLOADREASON_WNDPROC));

	return "";
}

XivAlexander::Apps::MainApp::Features::SocketHook& XivAlexander::Apps::MainApp::App::GetSocketHook() {
	return *m_pImpl->SocketHook;
}

XivAlexander::Apps::MainApp::Features::Modding::ResourceOverrider& XivAlexander::Apps::MainApp::App::GetResourceOverrider() {
	return *m_pImpl->ResourceOverrider;
}

std::shared_ptr<XivAlexander::Apps::MainApp::Features::NetworkTimingHandler> XivAlexander::Apps::MainApp::App::GetNetworkTimingHandler() const {
	return m_pImpl->NetworkTimingHandler.load();
}

std::shared_ptr<XivAlexander::Apps::MainApp::Features::MainThreadTimingHandler> XivAlexander::Apps::MainApp::App::GetMainThreadTimingHelper() const {
	return m_pImpl->MainThreadTimingHandler.load();
}

std::shared_ptr<XivAlexander::Apps::MainApp::Features::LoginSessions> XivAlexander::Apps::MainApp::App::GetLoginSessions() const {
	return m_pImpl->LoginSessions.load();
}

std::shared_ptr<XivAlexander::Apps::MainApp::Features::CrowdFix> XivAlexander::Apps::MainApp::App::GetCrowdFix() const {
	return m_pImpl->CrowdFix.load();
}

void XivAlexander::Apps::MainApp::App::AskVersionSensitiveFeatures(HWND hParent) {
	m_pImpl->AskVersionSensitiveFeatures(hParent, false);
}

size_t Dll::EnableXivAlexander(size_t bEnable) {
	static std::unique_ptr<XivAlexander::Apps::MainApp::App> s_app;

	if (!!bEnable == !!s_app)
		return 0;
	try {
		if (s_app && !bEnable) {
			if (const auto reason = s_app->IsUnloadable(); !reason.empty()) {
				Utils::Win32::DebugPrint(L"Cannot unload: {}", reason);
				return -2;
			}
		}
		s_app = bEnable ? std::make_unique<XivAlexander::Apps::MainApp::App>() : nullptr;
		return 0;
	} catch (const std::exception& e) {
		Utils::Win32::DebugPrint(L"LoadXivAlexander error: {}\n", e.what());
		if (bEnable)
			MessageBoxF(nullptr, MB_ICONERROR | MB_OK,
				FindStringResourceEx(Module(), IDS_ERROR_LOAD) + 1,
				e.what());
		return -1;
	}
}
