#pragma once

// Minimal Win32 loader helpers with no CRT, C++ exceptions, RTTI, or global destructors.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <winternl.h>
#include <intrin.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <new>

#if INTPTR_MAX == INT64_MAX
#define XA_LOADER64 1
#else
#define XA_LOADER64 0
#endif

namespace Loader {
	constexpr wchar_t GameExecutableName[] = L"ffxiv_dx11.exe";
	constexpr wchar_t LoaderExeName[] = L"XivAlexanderLoader64.exe";
	constexpr wchar_t LoaderDll32Name[] = L"XivAlexanderLoader32.dll";
	constexpr wchar_t FeatureDllName[] = L"XivAlexander64.dll";

	// Matches Dll::InjectEntryPointParameters in XivAlexander.h across process boundaries.
	struct InjectEntryPointParameters {
		void* EntryPoint;
		void* EntryPointOriginalBytes;
		size_t EntryPointOriginalLength;
		void* TrampolineAddress;
		bool LoadedAsProxy;
	};

	namespace InjectFlags {
		enum : size_t {
			Use = 1 << 0,
			InjectAll = 1 << 1,
			InjectGameOnly = 1 << 2,
		};
	}

	void* Alloc(size_t size);
	void Free(void* p);
	// Seeds the /GS cookie before any stack-checked code executes in DllMain.
	void InitSecurityCookie();
	size_t Length(const wchar_t* s);
	size_t Length(const char* s);

	// Growable null-terminated wide string that fast-fails on allocation failure.
	class Str {
		wchar_t* m_p = nullptr;
		size_t m_len = 0;
		size_t m_cap = 0;

	public:
		Str() = default;
		Str(const wchar_t* s);
		Str(const wchar_t* s, size_t n);
		Str(const Str& r);
		Str(Str&& r) noexcept;
		~Str();
		Str& operator=(const Str& r);
		Str& operator=(Str&& r) noexcept;

		[[nodiscard]] const wchar_t* CStr() const { return m_p ? m_p : L""; }
		[[nodiscard]] size_t Size() const { return m_len; }
		[[nodiscard]] bool Empty() const { return !m_len; }
		wchar_t operator[](size_t i) const { return m_p[i]; }

		// Returns a writable buffer for at least n chars plus terminator before calling Resize.
		wchar_t* Buffer(size_t n);
		void Resize(size_t n);
		void Clear() { Resize(0); }

		Str& Append(const wchar_t* s, size_t n);
		Str& Append(const wchar_t* s) { return Append(s, Length(s)); }
		Str& Append(const Str& s) { return Append(s.CStr(), s.Size()); }
		Str& Append(wchar_t c) { return Append(&c, 1); }
		Str& AppendDec(uint32_t n);
		Str& AppendHex(uintptr_t n);

		static Str Dec(uint32_t n) { return Str().AppendDec(n); }
	};

	struct Bytes {
		char* Data = nullptr;
		size_t Size = 0;
		Bytes() = default;
		Bytes(const Bytes&) = delete;
		Bytes& operator=(const Bytes&) = delete;
		~Bytes() { Free(Data); }
	};

	inline const wchar_t* CStr(const wchar_t* s) { return s ? s : L"(null)"; }
	inline const wchar_t* CStr(const Str& s) { return s.CStr(); }

	// Replaces each "{}" of fmt by the next argument.
	Str FormatArgs(const wchar_t* fmt, const wchar_t* const* args, size_t count);

	template<typename... TArgs>
	Str Format(const wchar_t* fmt, const TArgs&... args) {
		const wchar_t* list[sizeof...(TArgs) + 1]{CStr(args)...};
		return FormatArgs(fmt, list, sizeof...(TArgs));
	}

	void DebugPrintText(const Str& s);

	template<typename... TArgs>
	void DebugPrint(const wchar_t* fmt, const TArgs&... args) {
		DebugPrintText(Format(fmt, args...));
	}

	// "context: code (system message)"
	Str ErrorText(const wchar_t* context, DWORD code);
	Str LastErrorText(const wchar_t* context);

	[[nodiscard]] bool IEquals(const wchar_t* a, const wchar_t* b);
	[[nodiscard]] const wchar_t* FileNameOf(const wchar_t* path);
	[[nodiscard]] Str DirectoryOf(const wchar_t* path);
	[[nodiscard]] Str Join(const Str& dir, const wchar_t* name);
	[[nodiscard]] bool Exists(const wchar_t* path);
	[[nodiscard]] bool SameFile(const wchar_t* a, const wchar_t* b);
	[[nodiscard]] bool IsAbsolutePath(const wchar_t* path);
	[[nodiscard]] bool GetFullPath(const wchar_t* path, Str& out);
	// Expands environment variables, resolves relative to relativeTo, and normalizes the path.
	[[nodiscard]] Str TranslatePath(const wchar_t* path, const wchar_t* relativeTo);
	[[nodiscard]] Str FromUtf8(const char* s, size_t n);
	[[nodiscard]] Str ModulePath(HMODULE hModule);
	[[nodiscard]] Str ProcessImagePath(HANDLE hProcess, DWORD flags = 0);
	[[nodiscard]] Str SystemDirectory();
	[[nodiscard]] Str KnownFolder(const GUID& id);
	[[nodiscard]] bool ReadWholeFile(const wchar_t* path, Bytes& out, size_t maxSize);
	[[nodiscard]] bool IsProcess64(HANDLE hProcess);
	[[nodiscard]] bool IsEnvironmentVariableSet(const wchar_t* name);
	[[nodiscard]] Str QuoteArgument(const wchar_t* arg);
	// Matches FileDescription for a loader DLL or pre-split XivAlexander64.dll.
	[[nodiscard]] bool IsXivAlexanderDll(const wchar_t* path);
	void PinModule(HMODULE hModule);
	HWND FindGameMainWindow();

	const wchar_t* LoadStr(UINT id);
	Str ButtonText(int id);
	int ShowMessageBox(HWND hwnd, const wchar_t* text, UINT type);
	void OpenUrl(const wchar_t* url);

	extern HMODULE g_module;
	extern const wchar_t* g_modulePath;
	extern const wchar_t* g_moduleDirectory;
	extern const wchar_t* g_originalCommandLine;

	void* PatchEntryPoint(HANDLE hProcess, Str& error);
	void RestoreEntryPoint(const InjectEntryPointParameters* p);

	extern bool g_loadedFromEntryPoint;
	void RemoveFollowHooks();

	Str ProgramDirectory();
#if XA_LOADER64
	Str ConfigDirectory();
	struct PathList {
		Str* Items = nullptr;
		size_t Count = 0;
		void Add(Str s);
		void Reset();
	};
	// Reads ChainLoad entries for the given slot from the game's section in config.runtime.json.
	void ReadChainLoadDlls(const char* configName, const char* legacyConfigName, PathList& out);

	void LoadFeaturesBeforeEntryPoint(bool asProxy);
	bool ReleaseSelfReference();
	const wchar_t* FilterCreateProcessArguments(const wchar_t* applicationPath, const wchar_t* arguments);

	void AttachAsProxyIfApplicable(bool staticLoad);
	void InitializeAsProxyBeforeEntryPoint();
#endif
}

extern "C" size_t EnableInjectOnCreateProcess(size_t flags);
#if XA_LOADER64
extern "C" size_t EnableXivAlexander(size_t bEnable);
#endif
