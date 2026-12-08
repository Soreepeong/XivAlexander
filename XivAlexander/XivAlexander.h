#pragma once

#ifndef XIVALEXANDER_DLLEXPORT

#include <minwindef.h>
#include "Game/CommandLine.h"
#include "Utils/Win32/Process.h"

#ifdef XIVALEXANDER_DLLEXPORT_SET
#define XIVALEXANDER_DLLEXPORT __declspec(dllexport)
#else
#define XIVALEXANDER_DLLEXPORT
#endif

namespace Utils {
	namespace Win32 {
		class ActivationContext;
		class LoadedModule;
	}
}

namespace Dll {
	HWND FindGameMainWindow(bool throwOnError = true);

	const Utils::Win32::LoadedModule& Module();
	const Utils::Win32::ActivationContext& ActivationContext();
	size_t DisableUnloading(const char* pszReason);
	const char* GetUnloadDisabledReason();

	const wchar_t* GetGenericMessageBoxTitle();

	int MessageBoxF(HWND hWnd, UINT uType, const std::wstring& text);
	int MessageBoxF(HWND hWnd, UINT uType, const std::string& text);
	int MessageBoxF(HWND hWnd, UINT uType, const wchar_t* text);
	int MessageBoxF(HWND hWnd, UINT uType, const char* text);

	LPCWSTR GetStringResFromId(UINT resId);

	int MessageBoxF(HWND hWnd, UINT uType, UINT stringResId);

	template <typename ... TArgs>
	int MessageBoxF(HWND hWnd, UINT uType, UINT formatStringResId, TArgs&& ... args) {
		return MessageBoxF(hWnd, uType, std::vformat(GetStringResFromId(formatStringResId), std::make_wformat_args(std::forward<TArgs&>(args)...)).c_str());
	}

	template <typename ... TArgs>
	int MessageBoxF(HWND hWnd, UINT uType, const wchar_t* format, TArgs&& ... args) {
		return MessageBoxF(hWnd, uType, std::vformat(format, std::make_wformat_args(std::forward<TArgs&>(args)...)).c_str());
	}

	template <typename ... TArgs>
	int MessageBoxF(HWND hWnd, UINT uType, const char* format, TArgs&& ... args) {
		return MessageBoxF(hWnd, uType, xivres::util::unicode::convert<std::wstring>(std::vformat(format, std::make_format_args(std::forward<TArgs&>(args)...))).c_str());
	}

	std::wstring GetOriginalCommandLine();
	// Game-visible command line with remembered language and region applied.
	std::wstring GetGameCommandLine();
	[[nodiscard]] bool IsOriginalCommandLineObfuscated();
	void ReplaceOriginalCommandLine(XivAlexander::Game::CommandLine::ArgumentList params);
	// False when language or region cannot be overridden, or when command-line parsing failed.
	[[nodiscard]] bool IsLanguageRegionModifiable();
	// Empty on success, otherwise explains why command-line-dependent features are disabled.
	[[nodiscard]] const std::string& GetCommandLineError();

	void SetLoadedFromEntryPoint();
	[[nodiscard]] bool IsLoadedFromEntryPoint();

#ifdef XIVALEXANDER_LOADER
	// Directory containing XivAlexanderLoader64.exe, loader DLLs, and XivAlexander64.dll.
	std::filesystem::path ProgramDirectory();
#endif

	struct InjectEntryPointParameters;

	enum class LoaderAction : int {
		Interactive,
		Web,
		Ask,
		Load,
		Unload,
		Launcher,
		UpdateCheck,
		Install,
		Uninstall,
		Internal_Update_DependencyDllMode,
		Internal_Update_Step2_ReplaceFiles,
		Internal_Update_Step3_CleanupFiles,
		Internal_Inject_HookEntryPoint,
		Internal_Inject_LoadXivAlexanderImmediately,
		Internal_Inject_UnloadFromHandle,
		Count_,
	};

	XIVALEXANDER_DLLEXPORT const char* LoaderActionToString(LoaderAction val);

	XIVALEXANDER_DLLEXPORT DWORD LaunchXivAlexLoaderWithTargetHandles(
		const std::vector<Utils::Win32::Process>& hSources,
		LoaderAction action,
		bool wait,
		const Utils::Win32::Process& waitForBeforeStarting = {},
		const std::filesystem::path& loaderPath = {});

	// Injects the matching-bitness loader DLL at the target process entry point.
	XIVALEXANDER_DLLEXPORT InjectEntryPointParameters* PatchEntryPointForInjection(HANDLE hProcess);

	class InjectOnCreateProcessAppFlags {
	public:
		enum : size_t {
			Use = 1 << 0,
			InjectAll = 1 << 1,
			InjectGameOnly = 1 << 2,
		};
	};

	extern "C" XIVALEXANDER_DLLEXPORT size_t EnableInjectOnCreateProcess(size_t flags);

	struct InjectEntryPointParameters {
		void* EntryPoint;
		void* EntryPointOriginalBytes;
		size_t EntryPointOriginalLength;
		void* TrampolineAddress;
		bool LoadedAsProxy;
	};

	extern "C" XIVALEXANDER_DLLEXPORT void InjectEntryPoint(InjectEntryPointParameters* pParam);
	// Loads and enables XivAlexander64.dll, or disables and releases it from the loader DLL.
	extern "C" XIVALEXANDER_DLLEXPORT size_t EnableXivAlexander(size_t bEnable);
	extern "C" XIVALEXANDER_DLLEXPORT size_t DisableAllApps(void* lpReserved);
	extern "C" XIVALEXANDER_DLLEXPORT void CallFreeLibrary(void*);

	enum class CheckPackageVersionResult {
		OK = 0,
		MissingFiles = 1,
		VersionMismatch = 2,
	};

	[[nodiscard]] XIVALEXANDER_DLLEXPORT CheckPackageVersionResult CheckPackageVersion();

	// Parses command-line arguments and executes the requested XivAlexanderLoader64 action.
	int LoaderAppMain();

	struct VersionInformation {
		std::string Name;
		std::string Body;
		std::chrono::zoned_time<std::chrono::seconds> PublishDate;
		std::string DownloadLink;
		size_t DownloadSize{};
	};

	VersionInformation CheckUpdates();

	bool IsXivAlexanderDll(const std::filesystem::path& dllPath);
	
	const wchar_t GameExecutable64NameW[] = L"ffxiv_dx11.exe";
	const wchar_t GameExecutableNameW[] = L"ffxiv_dx11.exe";
	const wchar_t XivAlexLoader64NameW[] = L"XivAlexanderLoader64.exe";
	const wchar_t XivAlexLoaderDll32NameW[] = L"XivAlexanderLoader32.dll";
	const wchar_t XivAlexLoaderDll64NameW[] = L"XivAlexanderLoader64.dll";
	const wchar_t XivAlexDll64NameW[] = L"XivAlexander64.dll";

	// Single 64-bit loader binary handles both bitnesses.
	const wchar_t XivAlexLoaderNameW[] = L"XivAlexanderLoader64.exe";

#if INTPTR_MAX != INT64_MAX && INTPTR_MAX != INT32_MAX
#error "Environment not x86 or x64."
#endif
}

#endif
