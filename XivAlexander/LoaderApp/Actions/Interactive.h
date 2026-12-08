#pragma once

#include "LoaderApp/Arguments.h"

namespace XivAlexander::LoaderApp::Actions {
	// Loader window kept unelevated while child processes elevate per operation as needed.
	class Interactive {
		const Arguments& m_args;

	public:
		Interactive(const Arguments& args);

		int Run();
	};
}
