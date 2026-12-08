#pragma once

#include "LoaderApp/Arguments.h"

namespace XivAlexander::LoaderApp::Actions {
	class RunLauncher {
		const Arguments& m_args;

	public:
		RunLauncher(const Arguments& args);

		bool SelectAndRunLauncher();

		int Run();
	};
}
