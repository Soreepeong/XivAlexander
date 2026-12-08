#pragma once

#include <cstddef>
#include <cstdint>
#include <minwindef.h>

// ABI contract between loader and XivAlexander64.dll (append-only fields bounded by Size on each side).
namespace XivAlexander::LoaderInterface {
	constexpr uint32_t Version = 2;

	// Oldest loader protocol version still supported by XivAlexander64.dll.
	constexpr uint32_t MinimumVersion = 1;

	// Returns replacement arguments for applicationPath or nullptr, valid until the next call on this thread.
	using CreateProcessArgumentFilter = const wchar_t*(__stdcall*)(const wchar_t* applicationPath, const wchar_t* arguments);

	enum class LoadMode : uint32_t {
		EntryPoint = 1,
		Proxy = 2,
		Remote = 3,
	};

	struct LoaderInfo {
		uint32_t Size;  // sizeof(LoaderInfo) known to the loader
		uint32_t Version;
		LoadMode Mode;
		uint32_t Reserved;

		HMODULE LoaderModule;
		const wchar_t* LoaderPath;
		const wchar_t* ProgramDirectory;
		const wchar_t* OriginalCommandLine;

		// Sets child-process injection flags, or nullptr.
		size_t(__stdcall* EnableInjectOnCreateProcess)(size_t flags);

		// Notifies the loader when features are disabled so it can free the DLL, or nullptr.
		void(__stdcall* ReleaseFeatures)();

		// Sets child-process argument filter (Version 2), or nullptr.
		void(__stdcall* SetCreateProcessArgumentFilter)(CreateProcessArgumentFilter filter);
	};

	enum InitializeResult : int32_t {
		Initialized = 0,
		Failed = -1,
		Incompatible = -2,
	};

	using InitializeFunction = int32_t(__stdcall*)(const LoaderInfo* pInfo);
	constexpr char InitializeExportName[] = "XA_Initialize";

	[[nodiscard]] constexpr bool HasField(const LoaderInfo& info, size_t offsetEnd) {
		return info.Size >= offsetEnd;
	}
}

// Checks whether the LoaderInfo at p contains field.
#define XA_LOADERINFO_HAS(p, field) (::XivAlexander::LoaderInterface::HasField(*(p), offsetof(::XivAlexander::LoaderInterface::LoaderInfo, field) + sizeof((p)->field)))
