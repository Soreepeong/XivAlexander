#pragma once

#include <memory>

namespace XivAlexander::Misc {
	class OpcodeGuesser {
		struct Implementation;
		std::unique_ptr<Implementation> m_pImpl;

	public:
		OpcodeGuesser();
		~OpcodeGuesser();

		OpcodeGuesser(const OpcodeGuesser&) = delete;
		OpcodeGuesser& operator=(const OpcodeGuesser&) = delete;
	};
}
