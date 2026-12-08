#include "Base.h"

#include "../XivAlexander/LoaderInterface.h"
#include "resource.h"

// How XivAlexanderLoader64.dll finds, loads and talks to XivAlexander64.dll.

namespace LoaderInterface = XivAlexander::LoaderInterface;

namespace {
	// Guards state fields and is never held across calls into XivAlexander64.dll or FreeLibrary.
	SRWLOCK s_lock = SRWLOCK_INIT;

	// Serializes loading XivAlexander64.dll.
	SRWLOCK s_loadLock = SRWLOCK_INIT;

	HMODULE s_feature;
	LoaderInterface::LoadMode s_mode;

	// Held while XivAlexander64.dll may call back into this loader DLL.
	HMODULE s_selfReference;

	LoaderInterface::CreateProcessArgumentFilter volatile s_argumentFilter;
	volatile LONG s_inArgumentFilter;

	LoaderInterface::LoaderInfo s_info;
	wchar_t* s_programDirectory;

	struct Lock {
		SRWLOCK* L;
		explicit Lock(SRWLOCK* l) : L(l) { AcquireSRWLockExclusive(L); }
		~Lock() { ReleaseSRWLockExclusive(L); }
	};

	HMODULE AddReference(HMODULE hModule) {
		HMODULE h{};
		return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(hModule), &h) ? h : nullptr;
	}

	size_t __stdcall CallbackEnableInjectOnCreateProcess(size_t flags) {
		return EnableInjectOnCreateProcess(flags);
	}

	void __stdcall CallbackSetCreateProcessArgumentFilter(LoaderInterface::CreateProcessArgumentFilter filter) {
		InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&s_argumentFilter), reinterpret_cast<void*>(filter));
	}

	void DrainArgumentFilter() {
		while (s_inArgumentFilter)
			Sleep(1);
	}

	void __stdcall CallbackReleaseFeatures() {
		HMODULE released{};
		{
			const Lock lock(&s_lock);
			// Startup loads keep XivAlexander64.dll mapped because hooks installed before entry point may stay referenced.
			if (s_mode == LoaderInterface::LoadMode::Remote) {
				CallbackSetCreateProcessArgumentFilter(nullptr);
				released = s_feature;
				s_feature = nullptr;
			}
		}
		if (released) {
			DrainArgumentFilter();
			FreeLibrary(released);
		}
	}

	void Adopt(HMODULE hModule, LoaderInterface::LoadMode mode) {
		HMODULE previous;
		{
			const Lock lock(&s_lock);
			previous = s_feature;
			s_feature = hModule;
			s_mode = mode;
		}
		if (previous)
			FreeLibrary(previous);
	}

	const LoaderInterface::LoaderInfo& MakeLoaderInfo(LoaderInterface::LoadMode mode) {
		using namespace Loader;
		if (!s_programDirectory) {
			const auto dir = ProgramDirectory();
			s_programDirectory = static_cast<wchar_t*>(Alloc((dir.Size() + 1) * sizeof(wchar_t)));
			memcpy(s_programDirectory, dir.CStr(), dir.Size() * sizeof(wchar_t));
		}
		s_info = {
			.Size = static_cast<uint32_t>(sizeof s_info),
			.Version = LoaderInterface::Version,
			.Mode = mode,
			.LoaderModule = g_module,
			.LoaderPath = g_modulePath,
			.ProgramDirectory = s_programDirectory,
			.OriginalCommandLine = g_originalCommandLine,
			.EnableInjectOnCreateProcess = &CallbackEnableInjectOnCreateProcess,
			.ReleaseFeatures = &CallbackReleaseFeatures,
			.SetCreateProcessArgumentFilter = &CallbackSetCreateProcessArgumentFilter,
		};
		return s_info;
	}

	// Returns false with error text on load failure, or true with result set to LoaderInterface::InitializeResult.
	bool LoadAndInitialize(const Loader::Str& path, LoaderInterface::LoadMode mode, int32_t& result, Loader::Str& error) {
		using namespace Loader;
		const auto hModule = LoadLibraryW(path.CStr());
		if (!hModule) {
			error = LastErrorText(L"LoadLibraryW");
			return false;
		}

		if (const auto initialize = reinterpret_cast<LoaderInterface::InitializeFunction>(GetProcAddress(hModule, LoaderInterface::InitializeExportName))) {
			result = initialize(&MakeLoaderInfo(mode));
			// Retain XivAlexander64.dll on startup init failure because partial early hooks may already be live.
			if (result == LoaderInterface::Initialized || (result == LoaderInterface::Failed && mode != LoaderInterface::LoadMode::Remote)) {
				Adopt(hModule, mode);
			} else {
				if (result == LoaderInterface::Incompatible)
					DebugPrint(L"{} does not support loader interface version {}; XivAlexander is not loaded.", path, Str::Dec(LoaderInterface::Version));
				FreeLibrary(hModule);
			}
			return true;
		}

		// Legacy pre-split XivAlexander64.dll without loader interface exports.
		if (mode == LoaderInterface::LoadMode::Remote) {
			const auto enable = reinterpret_cast<size_t(*)(size_t)>(GetProcAddress(hModule, "EnableXivAlexander"));
			if (!enable) {
				error = LastErrorText(L"GetProcAddress(EnableXivAlexander)");
				FreeLibrary(hModule);
				return false;
			}
			if (enable(1) != 0) {
				FreeLibrary(hModule);
				result = LoaderInterface::Failed;
				return true;
			}
		} else {
			const auto injectEntryPoint = reinterpret_cast<void(*)(void*)>(GetProcAddress(hModule, "XA_InjectEntryPoint"));
			if (!injectEntryPoint) {
				error = LastErrorText(L"GetProcAddress(XA_InjectEntryPoint)");
				FreeLibrary(hModule);
				return false;
			}
			EnableInjectOnCreateProcess(0);
			PinModule(hModule);
			const auto params = PatchEntryPoint(GetCurrentProcess(), error);
			if (!params) {
				FreeLibrary(hModule);
				return false;
			}
			injectEntryPoint(params);
		}
		Adopt(hModule, mode);
		result = LoaderInterface::Initialized;
		return true;
	}
}

const wchar_t* Loader::FilterCreateProcessArguments(const wchar_t* applicationPath, const wchar_t* arguments) {
	InterlockedIncrement(&s_inArgumentFilter);
	const auto filter = s_argumentFilter;
	const auto result = filter ? filter(applicationPath, arguments) : nullptr;
	InterlockedDecrement(&s_inArgumentFilter);
	return result;
}

void Loader::LoadFeaturesBeforeEntryPoint(bool asProxy) {
	const Lock loadLock(&s_loadLock);
	const auto dir = ProgramDirectory();
	const auto path = dir.Empty() ? Str() : Join(dir, FeatureDllName);
	Str error;
	if (!path.Empty()) {
		int32_t result;
		if (LoadAndInitialize(path, asProxy ? LoaderInterface::LoadMode::Proxy : LoaderInterface::LoadMode::EntryPoint, result, error))
			return;
	}

	const auto pathText = path.Empty() ? Str(LoadStr(IDS_ERROR_LOAD_INSTALLED_NOPATH)) : Format(LoadStr(IDS_ERROR_LOAD_INSTALLED_PATH), path);
	const auto text = Format(LoadStr(IDS_ERROR_LOAD_INSTALLED), pathText, error, ButtonText(IDABORT), ButtonText(IDRETRY), ButtonText(IDIGNORE));
	while (true) {
		switch (ShowMessageBox(nullptr, text.CStr(), MB_ICONWARNING | MB_ABORTRETRYIGNORE)) {
			case IDRETRY:
				OpenUrl(LoadStr(IDS_URL_HELP));
				break;

			case IDIGNORE:
				return;

			case IDABORT:
				TerminateProcess(GetCurrentProcess(), static_cast<UINT>(-1));
		}
	}
}

extern "C" size_t EnableXivAlexander(size_t bEnable) {
	using namespace Loader;
	using EnableFn = size_t(*)(size_t);

	// Invoke XivAlexander64.dll without s_lock held because shutdown threads call back into this DLL.
	HMODULE feature{};
	auto mode = LoaderInterface::LoadMode::Remote;
	{
		const Lock lock(&s_lock);
		if (s_feature) {
			feature = AddReference(s_feature);
			mode = s_mode;
		}
	}

	if (bEnable) {
		if (feature) {
			const auto enable = reinterpret_cast<EnableFn>(GetProcAddress(feature, "EnableXivAlexander"));
			const auto result = enable ? enable(1) : static_cast<size_t>(-1);
			FreeLibrary(feature);
			return result;
		}

		const Lock loadLock(&s_loadLock);
		{
			const Lock lock(&s_lock);
			if (s_feature)
				feature = AddReference(s_feature);
		}
		if (feature) {
			const auto enable = reinterpret_cast<EnableFn>(GetProcAddress(feature, "EnableXivAlexander"));
			const auto result = enable ? enable(1) : static_cast<size_t>(-1);
			FreeLibrary(feature);
			return result;
		}
		int32_t result;
		const auto dir = ProgramDirectory();
		if (Str error; dir.Empty() || !LoadAndInitialize(Join(dir, FeatureDllName), LoaderInterface::LoadMode::Remote, result, error)) {
			DebugPrint(L"EnableXivAlexander(1) error: {}", error);
			return static_cast<size_t>(-1);
		}
		if (result != LoaderInterface::Initialized)
			return static_cast<size_t>(static_cast<intptr_t>(result));
		const Lock lock(&s_lock);
		if (!s_selfReference)
			s_selfReference = AddReference(g_module);
		return 0;
	}

	// Another loader instance (e.g. proxy DLL in the game folder) may already hold the feature DLL loaded.
	if (!feature) {
		const auto path = Join(ProgramDirectory(), FeatureDllName);
		if (!GetModuleHandleExW(0, path.CStr(), &feature))
			return 0;
	}

	const auto disable = reinterpret_cast<EnableFn>(GetProcAddress(feature, "EnableXivAlexander"));
	if (!disable) {
		FreeLibrary(feature);
		return static_cast<size_t>(-1);
	}
	if (const auto result = disable(0)) {
		FreeLibrary(feature);
		return result;
	}
	FreeLibrary(feature);

	if (mode == LoaderInterface::LoadMode::Remote) {
		HMODULE releasedFeature, releasedSelf;
		{
			const Lock lock(&s_lock);
			CallbackSetCreateProcessArgumentFilter(nullptr);
			releasedFeature = s_feature;
			s_feature = nullptr;
			// The caller holds a reference on this DLL through InjectedModule until returning.
			releasedSelf = s_selfReference;
			s_selfReference = nullptr;
		}
		DrainArgumentFilter();
		if (releasedFeature)
			FreeLibrary(releasedFeature);
		if (releasedSelf)
			FreeLibrary(releasedSelf);
	}
	return 0;
}

bool Loader::ReleaseSelfReference() {
	HMODULE released;
	bool noFeature;
	{
		const Lock lock(&s_lock);
		released = s_selfReference;
		s_selfReference = nullptr;
		noFeature = !s_feature;
	}
	if (released)
		FreeLibrary(released);
	// Keep this loader DLL pinned while startup-loaded features can still invoke its callbacks.
	return noFeature;
}
