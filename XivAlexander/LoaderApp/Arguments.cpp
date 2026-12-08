#include "pch.h"
#include "Arguments.h"

#include "Utils/Win32/Resource.h"

#include "LoaderApp/App.h"
#include "resource.h"
#include "XivAlexander.h"

using namespace Dll;

namespace {
	bool MatchesPrefixI(std::wstring_view a, std::wstring_view b) {
		const auto len = std::min(a.size(), b.size());
		return Utils::EqualsI(a.substr(0, len), b.substr(0, len));
	}
}

XivAlexander::LoaderApp::Arguments::Arguments()
	: argp("XivAlexanderLoader") {

	argp.add_argument("--action", "-a")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_ACTION) + 1))
		.required()
		.nargs(1)
		.default_value(LoaderAction::Interactive)
		.action([](const std::string& val_) {
			if (val_.empty())
				return LoaderAction::Interactive;
			const auto val = xivres::util::unicode::convert<std::wstring>(val_);
			for (size_t i = 0; i < static_cast<size_t>(LoaderAction::Count_); ++i) {
				const auto compare = xivres::util::unicode::convert<std::wstring>(LoaderActionToString(static_cast<LoaderAction>(i)));
				if (MatchesPrefixI(val, compare))
					return static_cast<LoaderAction>(i);
			}
			throw std::runtime_error("invalid LoaderAction");
		});
	argp.add_argument("--launcher", "-l")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_LAUNCHER) + 1))
		.required()
		.nargs(1)
		.default_value(LauncherType::Auto)
		.action([](const std::string& val_) {
			const auto val = xivres::util::unicode::convert<std::wstring>(val_);
			for (size_t i = 0; i < static_cast<size_t>(LauncherType::Count_); ++i) {
				const auto compare = xivres::util::unicode::convert<std::wstring>(argparse::details::repr(static_cast<LauncherType>(i)));
				if (MatchesPrefixI(val, compare))
					return static_cast<LauncherType>(i);
			}

			// Legacy region aliases used before publisher names were adopted.
			for (const auto& [alias, type] : std::initializer_list<std::pair<std::wstring_view, LauncherType>>{
					{L"international", LauncherType::SquareEnix},
					{L"korean", LauncherType::ActozSoft},
					{L"chinese", LauncherType::ShengquGames},
				}) {
				if (MatchesPrefixI(val, alias))
					return type;
			}

			if (!val.empty()) {
				switch (std::towlower(val.front())) {
					case L'e':
					case L'd':
					case L'g':
					case L'f':
					case L'j':
						return LauncherType::SquareEnix;
				}
			}

			throw std::runtime_error(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_ERROR_INVALID_LAUNCHER_TYPE) + 1));
		});
	argp.add_argument("--install-mode", "-i")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_INSTALL_MODE) + 1))
		.required()
		.nargs(1)
		.default_value(InstallMode::D3D)
		.action([](const std::string& val_) {
			const auto val = xivres::util::unicode::convert<std::wstring>(val_);
			for (size_t i = 0; i < static_cast<size_t>(InstallMode::Count_); ++i) {
				const auto compare = xivres::util::unicode::convert<std::wstring>(argparse::details::repr(static_cast<InstallMode>(i)));
				if (MatchesPrefixI(val, compare))
					return static_cast<InstallMode>(i);
			}

			throw std::runtime_error(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_ERROR_INVALID_INSTALL_MODE) + 1));
		});
	argp.add_argument("--quiet", "-q")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_QUIET) + 1))
		.default_value(false)
		.implicit_value(true);
	argp.add_argument("--disable-runas", "-d")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_DISABLE_RUNAS) + 1))
		.default_value(false)
		.implicit_value(true);

	argp.add_argument("--handle-instead-of-pid")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_INTERNAL_USE_ONLY) + 1))
		.required()
		.default_value(false)
		.implicit_value(true);
	argp.add_argument("--config-dir")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_INTERNAL_USE_ONLY) + 1))
		.required()
		.nargs(1)
		.default_value(std::string());
	argp.add_argument("--program-dir")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_INTERNAL_USE_ONLY) + 1))
		.required()
		.nargs(1)
		.default_value(std::string());
	argp.add_argument("--working-dir")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_INTERNAL_USE_ONLY) + 1))
		.required()
		.nargs(1)
		.default_value(std::string());
	argp.add_argument("--game-files-only")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_INTERNAL_USE_ONLY) + 1))
		.default_value(false)
		.implicit_value(true);
	argp.add_argument("--wait-process")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_INTERNAL_USE_ONLY) + 1))
		.required()
		.nargs(1)
		.default_value(Utils::Win32::Process())
		.action([](const std::string& val) {
			return Utils::Win32::Process(reinterpret_cast<HANDLE>(std::stoull(val, nullptr, 0)), true);
		});

	argp.add_argument("targets")
		.help(xivres::util::unicode::convert<std::string>(FindStringResourceEx(Module(), IDS_HELP_TARGETS) + 1))
		.remaining();
}

void XivAlexander::LoaderApp::Arguments::Parse() {
	std::vector<std::string> args;

	if (int nArgs; LPWSTR* szArgList = CommandLineToArgvW(GetOriginalCommandLine().data(), &nArgs)) {
		for (int i = 0; i < nArgs; i++)
			args.emplace_back(xivres::util::unicode::convert<std::string>(szArgList[i]));
		LocalFree(szArgList);
	}

	// Prevent argparse from intercepting --help.
	if (std::find(args.begin() + 1, args.end(), std::string("-h")) != args.end()
		|| std::find(args.begin() + 1, args.end(), std::string("-help")) != args.end()) {
		m_help = true;
		return;
	}

	argp.parse_args(args);

	m_action = argp.get<LoaderAction>("--action");
	m_installMode = argp.get<InstallMode>("--install-mode");
	m_launcherType = argp.get<LauncherType>("--launcher");
	m_quiet = argp.get<bool>("--quiet");
	m_disableAutoRunAs = argp.get<bool>("--disable-runas");
	m_configDir = xivres::util::unicode::convert<std::wstring>(argp.get<std::string>("--config-dir"));
	m_programDir = xivres::util::unicode::convert<std::wstring>(argp.get<std::string>("--program-dir"));
	m_workingDir = xivres::util::unicode::convert<std::wstring>(argp.get<std::string>("--working-dir"));
	m_gameFilesOnly = argp.get<bool>("--game-files-only");
	if (const auto waitHandle = argp.get<Utils::Win32::Process>("--wait-process"))
		waitHandle.Wait();

	if (argp.present("targets")) {
		const auto targets = argp.get<std::vector<std::string>>("targets");
		if (argp.get<bool>("--handle-instead-of-pid")) {
			for (const auto& target : targets) {
				m_targetProcessHandles.emplace_back(reinterpret_cast<HANDLE>(std::stoull(target, nullptr, 0)), true);
			}

		} else {
			if (!targets.empty()) {
				m_runProgram = xivres::util::unicode::convert<std::wstring>(targets[0]);
				m_runProgramArgs = xivres::util::unicode::convert<std::wstring>(Utils::Win32::ReverseCommandLineToArgv(std::span(targets.begin() + 1, targets.end())));
			}

			// Other actions treat targets as a program path and its arguments.
			const auto targetsAreProcesses = m_action == LoaderAction::Ask || m_action == LoaderAction::Load || m_action == LoaderAction::Unload;
			if (targetsAreProcesses) {
				for (const auto& target : targets) {
					size_t idx = 0;
					DWORD pid = 0;

					try {
						pid = std::stoi(target, &idx);
					} catch (const std::invalid_argument&) {
					} catch (const std::out_of_range&) {
					}
					if (idx != target.length()) {
						auto buf = xivres::util::unicode::convert<std::wstring>(target);
						CharLowerW(buf.data());
						m_targetSuffix.emplace(std::move(buf));
					} else {
						m_targetPids.insert(pid);
					}
				}
			}
		}
	}

	if (m_targetPids.empty() && m_targetSuffix.empty()) {
		m_targetSuffix.emplace(GameExecutable64NameW);
	}
}

std::wstring XivAlexander::LoaderApp::Arguments::GetHelpMessage() const {
	const auto s = argp.help().str();
	return std::vformat(FindStringResourceEx(Module(), IDS_APP_DESCRIPTION) + 1, std::make_wformat_args(s));
}

std::set<DWORD> XivAlexander::LoaderApp::Arguments::GetTargetPidList() const {
	std::set<DWORD> pids;
	if (!m_targetPids.empty()) {
		auto list = Utils::Win32::GetProcessList();
		std::ranges::sort(list);
		std::ranges::set_intersection(list, m_targetPids, std::inserter(pids, pids.end()));
		pids.insert(m_targetPids.begin(), m_targetPids.end());
	}
	if (!m_targetSuffix.empty()) {
		std::ranges::copy_if(Utils::Win32::GetProcessList(), std::inserter(pids, pids.end()), [this](DWORD pid) {
			try {
				const auto hProcess = OpenProcessForInformation(pid);
				auto pathbuf = hProcess.PathOf().wstring();
				CharLowerW(pathbuf.data());
				for (const auto& suffix : m_targetSuffix) {
					if (pathbuf.ends_with(suffix))
						return true;
				}
			} catch (const std::exception& e) {
				OutputDebugStringW(std::format(L"Error for PID {}: {}\n", pid, e.what()).c_str());
			}
			return false;
		});
	}
	return pids;
}
