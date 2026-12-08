#pragma once
#include "LoaderApp/Arguments.h"

namespace XivAlexander::LoaderApp::Actions {
	class Inject {
		const Arguments& m_args;
		const std::filesystem::path m_loaderDllPath;

	public:
		Inject(const Arguments& args);

		int Run();

	private:
		enum class Operation {
			Inject,
			Cleanup,
		};

		void HookEntryPoint();
		void InjectOrCleanup(Operation operation);
	};
}
