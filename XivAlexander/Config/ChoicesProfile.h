#pragma once

#include <string>

#include <nlohmann/json_fwd.hpp>

namespace XivAlexander {
	struct ChoicesProfile {
		static constexpr auto DefaultName = "Default";

		std::string Name;
		std::string FileName;
		bool Active = true;

		bool operator==(const ChoicesProfile&) const = default;
	};

	void to_json(nlohmann::json&, const ChoicesProfile&);
	void from_json(const nlohmann::json&, ChoicesProfile&);
}
