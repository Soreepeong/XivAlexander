#include "pch.h"
#include "Utils/Win32.h"

#include "Utils/Win32/Closeable.h"
#include "Utils/Win32/Handle.h"
#include "Utils/Win32/Process.h"
#include "Utils/Win32/Resource.h"

std::string Utils::Win32::FormatWindowsErrorMessage(unsigned int errorCode, int languageId) {
	std::set<std::string> messages;
	for (const auto langId : {
			languageId,
			MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
#ifdef _DEBUG
		MAKELANGID(LANG_JAPANESE, SUBLANG_JAPANESE_JAPAN),
		MAKELANGID(LANG_KOREAN, SUBLANG_KOREAN),
#endif
		}) {
		LPWSTR errorText = nullptr;
		FormatMessageW(
			FORMAT_MESSAGE_FROM_SYSTEM
			| FORMAT_MESSAGE_ALLOCATE_BUFFER
			| FORMAT_MESSAGE_IGNORE_INSERTS,
			nullptr,
			errorCode,
			langId,
			reinterpret_cast<LPWSTR>(&errorText), // output 
			0, // minimum size for output buffer
			nullptr);  // arguments - see note 
		if (nullptr != errorText) {
			messages.insert(xivres::util::unicode::convert<std::string>(errorText));
			LocalFree(errorText);
		}
	}
	std::string res;
	for (const auto& message : messages) {
		if (!res.empty())
			res += " / ";
		res += xivres::util::trim(message);
	}
	return res;
}

std::pair<std::string, std::string> Utils::Win32::FormatModuleVersionString(const void* pBlock) {
	UINT size = 0;
	LPVOID lpBuffer = nullptr;
	if (!VerQueryValueW(pBlock, L"\\", &lpBuffer, &size))
		throw std::runtime_error("Failed to query version information.");
	const VS_FIXEDFILEINFO& versionInfo = *static_cast<const VS_FIXEDFILEINFO*>(lpBuffer);
	if (versionInfo.dwSignature != 0xfeef04bd)
		throw std::runtime_error("Invalid version info found.");
	return std::make_pair<>(
		std::format("{}.{}.{}.{}",
			(versionInfo.dwFileVersionMS >> 16) & 0xFFFF,
			(versionInfo.dwFileVersionMS >> 0) & 0xFFFF,
			(versionInfo.dwFileVersionLS >> 16) & 0xFFFF,
			(versionInfo.dwFileVersionLS >> 0) & 0xFFFF),
		std::format("{}.{}.{}.{}",
			(versionInfo.dwProductVersionMS >> 16) & 0xFFFF,
			(versionInfo.dwProductVersionMS >> 0) & 0xFFFF,
			(versionInfo.dwProductVersionLS >> 16) & 0xFFFF,
			(versionInfo.dwProductVersionLS >> 0) & 0xFFFF));
}

std::pair<std::string, std::string> Utils::Win32::FormatModuleVersionString(const std::filesystem::path& path) {
	const auto pathw = path.wstring();
	DWORD verHandle = 0;
	std::vector<BYTE> buf;
	buf.resize(GetFileVersionInfoSizeW(pathw.c_str(), &verHandle));
	if (buf.empty())
		throw Error("GetFileVersionInfoSizeW");
	if (!GetFileVersionInfoW(pathw.c_str(), 0, static_cast<DWORD>(buf.size()), buf.data()))
		throw Error("GetFileVersionInfoW");
	return FormatModuleVersionString(buf.data());
}

std::pair<std::string, std::string> Utils::Win32::FormatModuleVersionString(HMODULE hModule) {
	const auto hDllVersion = FindResourceW(hModule, MAKEINTRESOURCE(VS_VERSION_INFO), RT_VERSION);
	if (hDllVersion == nullptr)
		throw std::runtime_error("Failed to find version resource.");
	const auto hVersionResource = GlobalResource(LoadResource(hModule, hDllVersion),
		nullptr,
		"FormatModuleVersionString: Failed to load version resource.");
	const auto lpVersionInfo = LockResource(hVersionResource);
	return FormatModuleVersionString(lpVersionInfo);
}

bool Utils::Win32::EnableTokenPrivilege(HANDLE hToken, LPCTSTR Privilege, bool bEnablePrivilege) {
	TOKEN_PRIVILEGES tp;
	LUID luid;
	TOKEN_PRIVILEGES tpPrevious;
	DWORD cbPrevious = sizeof(TOKEN_PRIVILEGES);

	if (!LookupPrivilegeValue(nullptr, Privilege, &luid)) return false;

	tp.PrivilegeCount = 1;
	tp.Privileges[0].Luid = luid;
	tp.Privileges[0].Attributes = 0;

	AdjustTokenPrivileges(
		hToken,
		FALSE,
		&tp,
		sizeof(TOKEN_PRIVILEGES),
		&tpPrevious,
		&cbPrevious
	);

	if (GetLastError() != ERROR_SUCCESS) return false;

	tpPrevious.PrivilegeCount = 1;
	tpPrevious.Privileges[0].Luid = luid;

	if (bEnablePrivilege)
		tpPrevious.Privileges[0].Attributes |= (SE_PRIVILEGE_ENABLED);
	else
		tpPrevious.Privileges[0].Attributes ^= (SE_PRIVILEGE_ENABLED & tpPrevious.Privileges[0].Attributes);

	AdjustTokenPrivileges(hToken, FALSE, &tpPrevious, cbPrevious, nullptr, nullptr);

	if (GetLastError() != ERROR_SUCCESS) return false;

	return true;
}

std::wstring Utils::Win32::TryGetThreadDescription(HANDLE hThread) {
	static decltype(&GetThreadDescription) pfnGetThreadDescription = nullptr;

	if (!pfnGetThreadDescription) {
		if (const auto hMod = LoadedModule(L"kernel32.dll", LOAD_LIBRARY_SEARCH_SYSTEM32, false))
			pfnGetThreadDescription = hMod.GetProcAddress<decltype(pfnGetThreadDescription)>("GetThreadDescription");
		else if (const auto hBase = LoadedModule(L"KernelBase.dll", LOAD_LIBRARY_SEARCH_SYSTEM32, false))
			pfnGetThreadDescription = hBase.GetProcAddress<decltype(pfnGetThreadDescription)>("GetThreadDescription");
	}

	if (!pfnGetThreadDescription)
		return L"(unsupported)";

	wchar_t* pName = nullptr;
	if (const auto hr = pfnGetThreadDescription(hThread, &pName); FAILED(hr))
		return std::format(L"(failed to read thread description: {})", Error(_com_error(hr)).what());

	const auto freeName = xivres::util::on_dtor([pName] { LocalFree(pName); });
	return pName ? std::wstring(pName) : std::wstring();
}

void Utils::Win32::SetThreadDescription(HANDLE hThread, const std::wstring& description) {
	static decltype(&::SetThreadDescription) pfnSetThreadDescription = nullptr;

	if (!pfnSetThreadDescription) {
		if (const auto hMod = LoadedModule(L"kernel32.dll", LOAD_LIBRARY_SEARCH_SYSTEM32, false))
			pfnSetThreadDescription = hMod.GetProcAddress<decltype(pfnSetThreadDescription)>("SetThreadDescription");
		else if (const auto hBase = LoadedModule(L"KernelBase.dll", LOAD_LIBRARY_SEARCH_SYSTEM32, false))
			pfnSetThreadDescription = hBase.GetProcAddress<decltype(pfnSetThreadDescription)>("SetThreadDescription");
	}

	if (pfnSetThreadDescription)
		pfnSetThreadDescription(hThread, description.data());
	else
		DebugPrint(L"SetThreadDescription not supported");
}

int Utils::Win32::MessageBoxF(HWND hWnd, UINT uType, const wchar_t* lpCaption, const std::wstring& text) {
	return MessageBoxF(hWnd, uType, lpCaption, text.c_str());
}

int Utils::Win32::MessageBoxF(HWND hWnd, UINT uType, const wchar_t* lpCaption, const std::string& text) {
	return MessageBoxF(hWnd, uType, lpCaption, xivres::util::unicode::convert<std::wstring>(text));
}

int Utils::Win32::MessageBoxF(HWND hWnd, UINT uType, const wchar_t* lpCaption, const wchar_t* text) {
	return MessageBoxW(hWnd, text, lpCaption, uType);
}

int Utils::Win32::MessageBoxF(HWND hWnd, UINT uType, const wchar_t* lpCaption, const char* text) {
	return MessageBoxF(hWnd, uType, lpCaption, xivres::util::unicode::convert<std::wstring>(text));
}

std::filesystem::path Utils::Win32::TranslatePath(const std::filesystem::path& path, const std::filesystem::path& relativeTo) {
	if (path.empty())
		return {};
	std::wstring buf;
	buf.resize(PATHCCH_MAX_CCH);
	buf.resize(ExpandEnvironmentStringsW(path.wstring().c_str(), buf.data(), PATHCCH_MAX_CCH));
	if (!buf.empty())
		buf.resize(buf.size() - 1);

	auto pathbuf = std::filesystem::path(buf);
	if (pathbuf.is_relative())
		pathbuf = relativeTo / pathbuf;
	return pathbuf.lexically_normal();
}

std::filesystem::path Utils::Win32::EnsureDirectory(const std::filesystem::path& path) {
	if (!is_directory(path)) {
		if (const auto res = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
			res != ERROR_SUCCESS && res != ERROR_ALREADY_EXISTS)
			throw Error(res, "SHCreateDirectoryExW");
		if (!is_directory(path))
			throw std::runtime_error(std::format("Path \"{}\" is not a directory", path));
	}
	return canonical(path);
}

std::wstring Utils::Win32::GetWindowString(HWND hWnd) {
	std::wstring text(static_cast<size_t>(GetWindowTextLengthW(hWnd)) + 1, L'\0');
	text.resize(GetWindowTextW(hWnd, text.data(), static_cast<int>(text.size())));
	return text;
}

void Utils::Win32::SetMenuState(HMENU hMenu, DWORD nMenuId, bool bChecked, bool bEnabled, std::wstring newText) {
	MENUITEMINFOW mii = {sizeof(MENUITEMINFOW)};
	mii.fMask = MIIM_STATE | (!newText.empty() ? MIIM_STRING : 0);

	GetMenuItemInfoW(hMenu, nMenuId, false, &mii);
	mii.fState &= ~(MFS_CHECKED | MFS_ENABLED | MFS_DISABLED);
	mii.fState |= (bChecked ? MFS_CHECKED : 0) | (bEnabled ? MFS_ENABLED : MFS_DISABLED);
	if (!newText.empty()) {
		mii.dwTypeData = newText.data();
		mii.cch = static_cast<UINT>(newText.size());
	}
	SetMenuItemInfoW(hMenu, nMenuId, false, &mii);
}

void Utils::Win32::AddDebugPrivilege() {
	Handle token;
	{
		HANDLE hToken;
		if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken))
			throw Error("AddDebugPrivilege: OpenProcessToken");
		token = Handle(hToken, INVALID_HANDLE_VALUE, "AddDebugPrivilege: Invalid");
	}

	if (!EnableTokenPrivilege(token, SE_DEBUG_NAME, true))
		throw Error("AddDebugPrivilege/EnableTokenPrivilege(SeDebugPrivilege)");
}

bool Utils::Win32::IsUserAnAdmin() {
	SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
	PSID adminGroup;
	if (!AllocateAndInitializeSid(
		&authority,
		2,
		SECURITY_BUILTIN_DOMAIN_RID,
		DOMAIN_ALIAS_RID_ADMINS,
		0, 0, 0, 0, 0, 0,
		&adminGroup))
		return false;
	const auto cleanup = xivres::util::on_dtor([adminGroup]() { FreeSid(adminGroup); });

	if (BOOL b = FALSE; CheckTokenMembership(nullptr, adminGroup, &b) && b)
		return true;
	return false;
}

std::filesystem::path Utils::Win32::EnsureKnownFolderPath(_In_ REFKNOWNFOLDERID rfid) {
	PWSTR pszPath;
	const auto result = SHGetKnownFolderPath(rfid, KF_FLAG_CREATE | KF_FLAG_INIT, nullptr, &pszPath);
	if (result != S_OK)
		throw Error(_com_error(result));

	const auto freepath = xivres::util::on_dtor([pszPath]() { CoTaskMemFree(pszPath); });
	return std::filesystem::path(pszPath);
}

void Utils::Win32::ShellExecutePathOrThrow(const std::filesystem::path& path, HWND hwndOwner) {
	SHELLEXECUTEINFOW shex{
		.cbSize = sizeof shex,
		.hwnd = hwndOwner,
		.lpFile = path.c_str(),
		.nShow = SW_SHOW,
	};
	if (!ShellExecuteExW(&shex))
		throw Error("ShellExecuteExW");
}

std::vector<std::wstring> Utils::Win32::CommandLineToArgs(const std::wstring& cmdLine) {
	std::vector<std::wstring> args;
	if (int nArgs; LPWSTR* szArgList = CommandLineToArgvW(cmdLine.empty() ? GetCommandLineW() : cmdLine.c_str(), &nArgs)) {
		if (szArgList) {
			for (int i = 0; i < nArgs; i++)
				args.emplace_back(szArgList[i]);
			LocalFree(szArgList);
		}
	}
	return args;
}

std::vector<std::string> Utils::Win32::CommandLineToArgsU8(const std::wstring& cmdLine) {
	std::vector<std::string> args;
	if (int nArgs; LPWSTR* szArgList = CommandLineToArgvW(cmdLine.empty() ? GetCommandLineW() : cmdLine.c_str(), &nArgs)) {
		if (szArgList) {
			for (int i = 0; i < nArgs; i++)
				args.emplace_back(xivres::util::unicode::convert<std::string>(szArgList[i]));
			LocalFree(szArgList);
		}
	}
	return args;
}

std::pair<std::wstring, std::wstring> Utils::Win32::SplitCommandLineIntoNameAndArgs(std::wstring line) {
	if (line.empty())
		line = GetCommandLineW();
	auto inQuote = false;
	auto ptr = line.c_str();
	for (; *ptr && ((*ptr != L' ' && *ptr != L'\t') || inQuote); ++ptr) {
		if (*ptr == L'\"')
			inQuote = !inQuote;
	}
	std::wstring namePart = CommandLineToArgs(line).front();
	if (*ptr)
		++ptr;
	return {std::move(namePart), ptr};
}

namespace {
	// https://docs.microsoft.com/en-us/archive/blogs/twistylittlepassagesallalike/everyone-quotes-command-line-arguments-the-wrong-way
	template<typename TChar>
	std::basic_string<TChar> QuoteArgument(const std::basic_string<TChar>& arg) {
		constexpr TChar Quote = '"';
		constexpr TChar Backslash = '\\';
		constexpr TChar Special[]{' ', '\t', '\n', '\v', Quote, 0};

		std::basic_string<TChar> res;
		if (!arg.empty() && arg.find_first_of(Special) == std::basic_string<TChar>::npos)
			res.append(arg);
		else {
			res.push_back(Quote);
			for (auto it = arg.begin(); ; ++it) {
				size_t bsCount = 0;

				while (it != arg.end() && *it == Backslash) {
					++it;
					++bsCount;
				}

				if (it == arg.end()) {
					res.append(bsCount * 2, Backslash);
					break;
				} else if (*it == Quote) {
					res.append(bsCount * 2 + 1, Backslash);
					res.push_back(*it);
				} else {
					res.append(bsCount, Backslash);
					res.push_back(*it);
				}
			}

			res.push_back(Quote);
		}
		return res;
	}

	template<typename TChar>
	std::basic_string<TChar> QuoteArguments(std::span<const std::basic_string<TChar>> argv) {
		std::basic_string<TChar> res;
		for (const auto& arg : argv) {
			if (!res.empty())
				res.push_back(' ');
			res += QuoteArgument(arg);
		}
		return res;
	}
}

std::wstring Utils::Win32::ReverseCommandLineToArgv(const std::wstring& arg) {
	return QuoteArgument(arg);
}

std::wstring Utils::Win32::ReverseCommandLineToArgv(const std::span<const std::wstring>& argv) {
	return QuoteArguments(argv);
}

std::wstring Utils::Win32::ReverseCommandLineToArgv(const std::initializer_list<const std::wstring>& argv) {
	return QuoteArguments(std::span(argv.begin(), argv.end()));
}

std::string Utils::Win32::ReverseCommandLineToArgv(const std::string& arg) {
	return QuoteArgument(arg);
}

std::string Utils::Win32::ReverseCommandLineToArgv(const std::span<const std::string>& argv) {
	return QuoteArguments(argv);
}

std::string Utils::Win32::ReverseCommandLineToArgv(const std::initializer_list<const std::string>& argv) {
	return QuoteArguments(std::span(argv.begin(), argv.end()));
}

std::vector<DWORD> Utils::Win32::GetProcessList() {
	std::vector<DWORD> res;
	DWORD cb = 0;
	do {
		res.resize(res.size() + 1024);
		EnumProcesses(res.data(), static_cast<DWORD>(sizeof(DWORD) * res.size()), &cb);
	} while (cb == sizeof(DWORD) * res.size());
	res.resize(cb / sizeof(DWORD));
	return res;
}

bool Utils::Win32::CopyTextToClipboard(HWND hWnd, std::wstring_view text) {
	const auto bytes = (text.size() + 1) * sizeof(wchar_t);
	const auto hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
	if (!hMem)
		return false;
	if (const auto p = static_cast<wchar_t*>(GlobalLock(hMem))) {
		std::wmemcpy(p, text.data(), text.size());
		p[text.size()] = L'\0';
		GlobalUnlock(hMem);
	} else {
		GlobalFree(hMem);
		return false;
	}
	if (!OpenClipboard(hWnd)) {
		GlobalFree(hMem);
		return false;
	}
	const auto closeClipboard = xivres::util::on_dtor([] { CloseClipboard(); });
	EmptyClipboard();
	if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
		GlobalFree(hMem);
		return false;
	}
	return true;
}

int Utils::Win32::Error::DefaultLanguageId = MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT);

Utils::Win32::Error::Error(DWORD errorCode, const std::string& msg)
	: std::runtime_error(std::format("{}: {} ({})", msg, errorCode, FormatWindowsErrorMessage(errorCode, DefaultLanguageId)))
	, m_nErrorCode(errorCode) {
}

Utils::Win32::Error::Error(const std::string& msg)
	: Error(GetLastError(), msg) {
}

Utils::Win32::Error::Error(const _com_error& e)
	: std::runtime_error(
		std::format("[0x{:08x}] {} ({})",
			static_cast<uint32_t>(e.Error()),
			xivres::util::unicode::convert<std::string>(e.ErrorMessage()),
			xivres::util::unicode::convert<std::string>(e.Description().length() ? static_cast<const wchar_t*>(e.Description()) : L""))
	)
	, m_nErrorCode(e.Error()) {
}

void Utils::Win32::Error::ThrowIfFailed(HRESULT hresult, bool expectCancel) {
	if (expectCancel && hresult == HRESULT_FROM_WIN32(ERROR_CANCELLED))
		throw CancelledError(_com_error(hresult));
	if (FAILED(hresult))
		throw Error(_com_error(hresult));
}
