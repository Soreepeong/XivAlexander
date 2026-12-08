#include "pch.h"

#include <XivAlexander/XivAlexander.h>
#include "Game/CommandLine.h"
#include "Utils/Win32/Resource.h"
#include "Utils/Win32/TaskDialogBuilder.h"

#include "Config.h"
#include "LoaderInterface.h"
#include "MainApp/Features/LoginSessions.h"
#include "Misc/CrashMessageBoxHandler.h"
#include "Misc/GameInstallationDetector.h"
#include "Misc/Hooks.h"
#include "Misc/Logger.h"
#include "resource.h"

namespace Game = XivAlexander::Game;
namespace LoaderInterface = XivAlexander::LoaderInterface;

namespace {
	Utils::Win32::LoadedModule s_hModule;
	Utils::Win32::ActivationContext s_hActivationContext;
	std::string s_dllUnloadDisableReason;
	std::unique_ptr<XivAlexander::Misc::CrashMessageBoxHandler> s_crashMessageBoxHandler;

	std::mutex s_initializeMtx;
	bool s_initialized = false;
	LoaderInterface::LoaderInfo s_loaderInfo{};

	std::wstring s_originalCommandLine;
	bool s_originalCommandLineIsObfuscated;

	std::wstring s_gameCommandLineW;
	std::string s_gameCommandLineA;
	std::string s_commandLineError;

	[[nodiscard]] bool IsGameProcess() {
		return lstrcmpiW(Utils::Win32::Process::Current().PathOf().filename().wstring().c_str(), Dll::GameExecutableNameW) == 0;
	}

	void SetGameCommandLine(XivAlexander::Game::CommandLine::ArgumentList params) {
		if (Dll::IsLanguageRegionModifiable()) {
			auto config = XivAlexander::Config::Acquire();
			Game::CommandLine::WellKnown::SetLanguage(params, config->Runtime.Launch.RememberedLanguage);
			Game::CommandLine::WellKnown::SetRegion(params, config->Runtime.Launch.RememberedRegion);
			OutputDebugStringW(std::format(L"Parameters modified (language={} region={})\n",
				static_cast<int>(config->Runtime.Launch.RememberedLanguage.Value()),
				static_cast<int>(config->Runtime.Launch.RememberedRegion.Value())).c_str());
		}

		s_gameCommandLineW = std::format(L"\"{}\" {}", Utils::Win32::Process::Current().PathOf().wstring(), Game::CommandLine::ToString(params, false));
		s_gameCommandLineA = Utils::ToAnsi(s_gameCommandLineW);
	}

	// Re-obfuscate child game launch arguments when the game spawns itself.
	const wchar_t* __stdcall FilterCreateProcessArguments(const wchar_t* applicationPath, const wchar_t* arguments) {
		thread_local std::wstring s_arguments;
		try {
			if (!s_originalCommandLineIsObfuscated || !applicationPath || !arguments)
				return nullptr;
			const auto path = std::filesystem::path(applicationPath);
			std::error_code ec;
			if (lstrcmpiW(path.filename().c_str(), Dll::GameExecutableNameW) != 0 || !equivalent(path, Utils::Win32::Process::Current().PathOf(), ec))
				return nullptr;
			s_arguments = Game::CommandLine::ToString(Game::CommandLine::FromString(std::format(L"unused.exe {}", arguments)), true);
			return s_arguments.c_str();
		} catch (...) {
			return nullptr;
		}
	}

	void CheckObfuscatedArguments() {
		if (!IsGameProcess())
			return;

		try {
			SetGameCommandLine(Game::CommandLine::FromString(Dll::GetOriginalCommandLine(), &s_originalCommandLineIsObfuscated));

			static XivAlexander::Misc::Hooks::ImportedFunction<LPWSTR> s_getCommandLineW("kernel32!GetCommandLineW", "kernel32.dll", "GetCommandLineW");
			static const auto h1 = s_getCommandLineW.SetHook([]() -> LPWSTR {
				return s_gameCommandLineW.data();
			});

			static XivAlexander::Misc::Hooks::ImportedFunction<LPSTR> s_getCommandLineA("kernel32!GetCommandLineA", "kernel32.dll", "GetCommandLineA");
			static const auto h2 = s_getCommandLineA.SetHook([]() -> LPSTR {
				return s_gameCommandLineA.data();
			});

			if (XA_LOADERINFO_HAS(&s_loaderInfo, SetCreateProcessArgumentFilter) && s_loaderInfo.SetCreateProcessArgumentFilter)
				s_loaderInfo.SetCreateProcessArgumentFilter(&FilterCreateProcessArguments);
		} catch (const std::exception& e) {
			s_commandLineError = *e.what() ? e.what() : "unknown error";
			OutputDebugStringW(std::format(L"Error in CheckObfuscatedArguments: {}\n", e.what()).c_str());
		}
	}

	void AskAboutCommandLineError() {
		const auto config = XivAlexander::Config::Acquire();
		const auto& runtime = config->Runtime;
		XivAlexander::Misc::Logger::Acquire()->Format<XivAlexander::LogLevel::Warning>(XivAlexander::LogCategory::General,
			"Could not read the game's command line; the remembered language and region, restarting the game, login sessions, the display language, and text merging stay off: {}",
			s_commandLineError);

		static constexpr int IdContinue = 1001;
		static constexpr int IdExit = 1002;
		auto dialog = Utils::Win32::TaskDialog::Builder()
			.WithWindowTitle(Dll::GetGenericMessageBoxTitle())
			.WithInstance(Dll::Module())
			.WithAllowDialogCancellation()
			.WithMainIcon(IDI_TRAY_ICON)
			.WithMainInstruction(std::wstring(runtime.GetStringRes(IDS_COMMANDLINE_ERROR_TITLE)))
			.WithContent(runtime.FormatStringRes(IDS_COMMANDLINE_ERROR_CONTENT, xivres::util::unicode::convert<std::wstring>(s_commandLineError)))
			.WithButton({.IdSet = true, .Id = IdContinue, .Text = std::wstring(runtime.GetStringRes(IDS_COMMANDLINE_ERROR_CONTINUE))})
			.WithButton({.IdSet = true, .Id = IdExit, .Text = std::wstring(runtime.GetStringRes(IDS_COMMANDLINE_ERROR_EXIT))})
			.WithButtonCommandLinks()
			.WithButtonDefault(IdContinue)
			.Build();
		// Bring dialog to front because no game window exists yet.
		dialog.OnCreated = [](Utils::Win32::TaskDialog& d) { SetForegroundWindow(d.GetHwnd()); };
		if (dialog.Show().Button == IdExit)
			TerminateProcess(GetCurrentProcess(), 0);
	}

	void InitializeGameBeforeEntryPoint() {
		static xivres::util::on_dtor::multi s_hooks;

		static XivAlexander::Misc::Hooks::ImportedFunction<HANDLE, DWORD, BOOL, LPCSTR> s_openMutexA("kernel32!OpenMutexA", "kernel32.dll", "OpenMutexA");
		static XivAlexander::Misc::Hooks::ImportedFunction<HANDLE, LPSECURITY_ATTRIBUTES, BOOL, LPCSTR> s_createMutexA("kernel32!CreateMutexA", "kernel32.dll", "CreateMutexA");
		s_hooks += s_openMutexA.SetHook([](DWORD dwDesiredAccess, BOOL bInheritHandle, LPCSTR lpName) {
			if (lpName && std::string_view(lpName).starts_with("Global\\6AA83AB5-BAC4-4a36-9F66-A309770760CB_ffxiv_"))
				return static_cast<HANDLE>(0);

			return s_openMutexA.bridge(dwDesiredAccess, bInheritHandle, lpName);
			});
		s_hooks += s_createMutexA.SetHook([](LPSECURITY_ATTRIBUTES lpMutexAttributes, BOOL bInitialOwner, LPCSTR lpName) {
			if (lpName && std::string_view(lpName).starts_with("Global\\6AA83AB5-BAC4-4a36-9F66-A309770760CB_ffxiv_"))
				return s_createMutexA.bridge(lpMutexAttributes, bInitialOwner, nullptr);

			return s_createMutexA.bridge(lpMutexAttributes, bInitialOwner, lpName);
			});

		// Prevent the game from restarting to "fix" ACL
		static XivAlexander::Misc::Hooks::ImportedFunction<HANDLE, DWORD, BOOL, DWORD> s_openProcessForXiv("kernel32!OpenProcess", "kernel32.dll", "OpenProcess");
		static XivAlexander::Misc::Hooks::PointerFunction<HANDLE, DWORD, BOOL, DWORD> s_openProcess("OpenProcess", OpenProcess);
		if (s_openProcessForXiv) {
			s_hooks += s_openProcessForXiv.SetHook([](DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwProcessId) {
				if (dwProcessId == GetCurrentProcessId()) {
					if (dwDesiredAccess & PROCESS_VM_WRITE) {
						SetLastError(ERROR_ACCESS_DENIED);
						return HANDLE{};
					}
				}
				return s_openProcess ? s_openProcess.bridge(dwDesiredAccess, bInheritHandle, dwProcessId) : OpenProcess(dwDesiredAccess, bInheritHandle, dwProcessId);
				});
		}
		if (s_openProcess) {
			s_hooks += s_openProcess.SetHook([](DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwProcessId) {
				if (dwProcessId == GetCurrentProcessId()) {
					// Prevent Reloaded from tripping
					if (HANDLE h{}; DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &h, dwDesiredAccess, bInheritHandle, 0))
						return h;
					return HANDLE{};
				}
				return s_openProcess.bridge(dwDesiredAccess, bInheritHandle, dwProcessId);
				});
		}

		// When launched directly without arguments, apply the most recent stored login session.
		try {
			if (s_commandLineError.empty() && Game::CommandLine::FromString(Dll::GetOriginalCommandLine()).empty()) {
				if (auto stored = XivAlexander::Apps::MainApp::Features::LoginSessions::GetMostRecentlyStoredArguments()) {
					XivAlexander::Misc::Logger::Acquire()->Format(XivAlexander::LogCategory::General, "Started without arguments; using login session \"{}\"", stored->first);
					if (Dll::IsLanguageRegionModifiable()) {
						const auto& launch = XivAlexander::Config::Acquire()->Runtime.Launch;
						if (launch.RememberedLanguage != xivres::game_language::Unspecified)
							Game::CommandLine::WellKnown::SetLanguage(stored->second, launch.RememberedLanguage);
						if (launch.RememberedRegion != xivres::game_publisher::Unspecified)
							Game::CommandLine::WellKnown::SetRegion(stored->second, launch.RememberedRegion);
					}
					Dll::ReplaceOriginalCommandLine(std::move(stored->second));
				}
			}
		} catch (const std::exception& e) {
			XivAlexander::Misc::Logger::Acquire()->Format<XivAlexander::LogLevel::Warning>(XivAlexander::LogCategory::General, "Cannot use a stored login session: {}", e.what());
		}

		if (XivAlexander::Config::Acquire()->Runtime.FramerateControl.UseMoreCpuTime) {
			static XivAlexander::Misc::Hooks::ImportedFunction<DWORD_PTR, HANDLE, DWORD_PTR> s_setThreadAffinityMask("kernel32!SetThreadAffinityMask", "kernel32.dll", "SetThreadAffinityMask");
			static XivAlexander::Misc::Hooks::ImportedFunction<void, LPSYSTEM_INFO> s_getSystemInfo("kernel32!GetSystemInfo", "kernel32.dll", "GetSystemInfo");
			if (s_setThreadAffinityMask) {
				s_hooks += s_setThreadAffinityMask.SetHook([](HANDLE h, DWORD_PTR d) { return static_cast<DWORD_PTR>(-1); });
			}
			if (s_getSystemInfo) {
				s_hooks += s_getSystemInfo.SetHook([&](LPSYSTEM_INFO i) {
					s_getSystemInfo.bridge(i);
					i->dwNumberOfProcessors = std::min(192UL, i->dwNumberOfProcessors * 8);
					});
			}
		}
	}

	// Copy LoaderInfo safely across loader/feature DLL version skew.
	void StoreLoaderInfo(const LoaderInterface::LoaderInfo& info) {
		s_loaderInfo = {};
		memcpy(&s_loaderInfo, &info, (std::min<size_t>)(info.Size, sizeof s_loaderInfo));
		s_loaderInfo.Size = static_cast<uint32_t>((std::min<size_t>)(info.Size, sizeof s_loaderInfo));

		s_loaderInfo.LoaderPath = nullptr;
		s_loaderInfo.ProgramDirectory = nullptr;
		if (s_loaderInfo.OriginalCommandLine)
			s_originalCommandLine = s_loaderInfo.OriginalCommandLine;
		s_loaderInfo.OriginalCommandLine = nullptr;
	}
}

const Utils::Win32::LoadedModule& Dll::Module() {
	return s_hModule;
}

const Utils::Win32::ActivationContext& Dll::ActivationContext() {
	return s_hActivationContext;
}

BOOL WINAPI DllMain(HINSTANCE hInstance, DWORD fdwReason, LPVOID lpReserved) {
	switch (fdwReason) {
		case DLL_PROCESS_ATTACH: {
			// Fallback when loaded by an older loader that does not pass the original command line.
			s_originalCommandLine = GetCommandLineW();

			try {
				s_hModule.Attach(hInstance, Utils::Win32::LoadedModule::Null, false, "Instance attach failed <cannot happen>");
				s_hActivationContext = Utils::Win32::ActivationContext(ACTCTXW{
					.cbSize = static_cast<ULONG>(sizeof ACTCTXW),
					.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID,
					.lpResourceName = MAKEINTRESOURCE(IDR_RT_MANIFEST_LATE_ACTIVATION),
					.hModule = Dll::Module(),
				});

				MH_Initialize();

			} catch (const std::exception& e) {
				Utils::Win32::DebugPrint(L"DllMain({:x}, DLL_PROCESS_ATTACH, {}) Error: {}",
					reinterpret_cast<size_t>(hInstance), reinterpret_cast<size_t>(lpReserved), e.what());
				return FALSE;
			}

			return TRUE;
		}

		case DLL_PROCESS_DETACH: {
			s_crashMessageBoxHandler.reset();

			if (const auto res = MH_Uninitialize(); res != MH_OK && res != MH_ERROR_NOT_INITIALIZED) {
				Utils::Win32::DebugPrint(L"MH_Uninitialize error: {}", MH_StatusToString(res));
				TerminateProcess(GetCurrentProcess(), -1);
			}
			return TRUE;
		}
	}
	return TRUE;
}

extern "C" int32_t __stdcall XA_Initialize(const LoaderInterface::LoaderInfo* pInfo) {
	if (!pInfo || pInfo->Size < offsetof(LoaderInterface::LoaderInfo, EnableInjectOnCreateProcess) || pInfo->Version < LoaderInterface::MinimumVersion) {
		Utils::Win32::DebugPrint(L"XA_Initialize: loader interface {} (size {}) is not supported; need {} or newer",
			pInfo ? pInfo->Version : 0, pInfo ? pInfo->Size : 0, LoaderInterface::MinimumVersion);
		return LoaderInterface::Incompatible;
	}

	try {
		const auto lock = std::lock_guard(s_initializeMtx);
		if (s_initialized)
			return Dll::EnableXivAlexander(1) == 0 ? LoaderInterface::Initialized : LoaderInterface::Failed;

		StoreLoaderInfo(*pInfo);

		const auto activationContextCleanup = Dll::ActivationContext().With();
		CheckObfuscatedArguments();
		if (!s_commandLineError.empty()) {
			try {
				AskAboutCommandLineError();
			} catch (const std::exception& e) {
				Utils::Win32::DebugPrint(L"XA_Initialize: could not ask about the command line: {}", e.what());
			}
		}
		s_crashMessageBoxHandler = std::make_unique<XivAlexander::Misc::CrashMessageBoxHandler>();

		if (Dll::IsLoadedFromEntryPoint() && IsGameProcess())
			InitializeGameBeforeEntryPoint();

		if (Dll::EnableXivAlexander(1) != 0) {
			s_crashMessageBoxHandler.reset();
			return LoaderInterface::Failed;
		}
		s_initialized = true;
		return LoaderInterface::Initialized;
	} catch (const std::exception& e) {
		s_crashMessageBoxHandler.reset();
		Utils::Win32::DebugPrint(L"XA_Initialize error: {}", e.what());
		return LoaderInterface::Failed;
	}
}

// Legacy compatibility wrapper for old game-folder XivAlexander64.dll installations.
void Dll::InjectEntryPoint(InjectEntryPointParameters* pParam) {
	try {
		const auto loader = Utils::Win32::LoadedModule(Module().PathOf().parent_path() / XivAlexLoaderDll64NameW);
		loader.SetPinned();
		loader.GetProcAddress<decltype(&InjectEntryPoint)>("XA_InjectEntryPoint")(pParam);
	} catch (const std::exception& e) {
		Utils::Win32::DebugPrint(L"InjectEntryPoint: cannot hand over to {}: {}", XivAlexLoaderDll64NameW, e.what());
		Utils::Win32::Process::Current().WriteMemory(pParam->EntryPoint, pParam->EntryPointOriginalBytes, pParam->EntryPointOriginalLength, true);
	}
}

size_t Dll::EnableInjectOnCreateProcess(size_t flags) {
	if (!s_loaderInfo.EnableInjectOnCreateProcess)
		return -1;
	return s_loaderInfo.EnableInjectOnCreateProcess(flags);
}

size_t Dll::DisableAllApps(void*) {
	if (const auto res = EnableXivAlexander(0))
		return res;

	EnableInjectOnCreateProcess(0);
	// Loaded entry-point/proxy hosts keep filtering arguments even when apps are disabled.
	if (s_loaderInfo.Mode == LoaderInterface::LoadMode::Remote && XA_LOADERINFO_HAS(&s_loaderInfo, SetCreateProcessArgumentFilter) && s_loaderInfo.SetCreateProcessArgumentFilter)
		s_loaderInfo.SetCreateProcessArgumentFilter(nullptr);
	if (s_loaderInfo.ReleaseFeatures)
		s_loaderInfo.ReleaseFeatures();
	return 0;
}

void Dll::CallFreeLibrary(void*) {
	FreeLibraryAndExitThread(Module(), 0);
}

size_t Dll::DisableUnloading(const char* pszReason) {
	s_dllUnloadDisableReason = pszReason ? pszReason : "(reason not specified)";
	Module().SetPinned();
	return 0;
}

const char* Dll::GetUnloadDisabledReason() {
	return s_dllUnloadDisableReason.empty() ? nullptr : s_dllUnloadDisableReason.c_str();
}

LPCWSTR Dll::GetStringResFromId(UINT resId) {
	try {
		const auto conf = XivAlexander::Config::Acquire();
		return conf->Runtime.GetStringRes(resId);
	} catch (...) {
		return 1 + FindStringResourceEx(Module(), resId);
	}
}

std::wstring Dll::GetOriginalCommandLine() {
	return s_originalCommandLine;
}

std::wstring Dll::GetGameCommandLine() {
	return s_gameCommandLineW.empty() ? s_originalCommandLine : s_gameCommandLineW;
}

bool Dll::IsOriginalCommandLineObfuscated() {
	return s_originalCommandLineIsObfuscated;
}

void Dll::ReplaceOriginalCommandLine(XivAlexander::Game::CommandLine::ArgumentList params) {
	s_originalCommandLine = std::format(L"\"{}\" {}", Utils::Win32::Process::Current().PathOf().wstring(), Game::CommandLine::ToString(params, false));
	s_originalCommandLineIsObfuscated = false;
	SetGameCommandLine(std::move(params));
}

const std::string& Dll::GetCommandLineError() {
	return s_commandLineError;
}

bool Dll::IsLanguageRegionModifiable() {
	if (!s_commandLineError.empty())
		return false;
	static std::mutex s_mtx;
	static std::optional<bool> s_modifiable;
	std::lock_guard lock(s_mtx);
	if (!s_modifiable.has_value()) {
		try {
			s_modifiable = XivAlexander::Misc::GameInstallationDetector::GetGameReleaseInfo().Region == xivres::game_release_publisher::SquareEnix;
		} catch (...) {
			s_modifiable = false;
		}
	}
	return *s_modifiable;
}

bool Dll::IsLoadedFromEntryPoint() {
	return s_loaderInfo.Mode == LoaderInterface::LoadMode::EntryPoint || s_loaderInfo.Mode == LoaderInterface::LoadMode::Proxy;
}

HWND Dll::FindGameMainWindow(bool throwOnError) {
	HWND hwnd = nullptr;
	while ((hwnd = FindWindowExW(nullptr, hwnd, L"FFXIVGAME", nullptr))) {
		DWORD pid;
		GetWindowThreadProcessId(hwnd, &pid);

		if (pid == GetCurrentProcessId())
			break;
	}
	if (hwnd == nullptr && throwOnError)
		throw std::runtime_error(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_ERROR_GAME_WINDOW_NOT_FOUND) + 1));
	return hwnd;
}
