#pragma once

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>
#include <srell.hpp>

namespace XivAlexander {
	/// Case-insensitive regex compiled lazily and cached by pattern.
	class LazyRegex {
		struct Entry {
			std::string Pattern;
			srell::u8cregex Regex;
		};

		mutable std::atomic<std::shared_ptr<const Entry>> m_entry;

	public:
		LazyRegex() = default;
		LazyRegex(const LazyRegex& r) : m_entry(r.m_entry.load()) {}
		LazyRegex& operator=(const LazyRegex& r) {
			m_entry.store(r.m_entry.load());
			return *this;
		}

		[[nodiscard]] const srell::u8cregex& Get(const std::string& pattern) const;
	};

	struct PathReplacementRule {
		bool Enabled = true;
		std::string From;
		std::string To;
		bool Stop = true;

		[[nodiscard]] const srell::u8cregex& Regex() const;

		bool operator==(const PathReplacementRule& r) const;

	private:
		LazyRegex m_regex;
	};

	void to_json(nlohmann::json&, const PathReplacementRule&);
	void from_json(const nlohmann::json&, PathReplacementRule&);

	struct LogPathFilter {
		bool Enabled = true;
		std::string Pattern;
		bool Include = true;

		[[nodiscard]] const srell::u8cregex& Regex() const;

		bool operator==(const LogPathFilter& r) const;

	private:
		LazyRegex m_regex;
	};

	void to_json(nlohmann::json&, const LogPathFilter&);
	void from_json(const nlohmann::json&, LogPathFilter&);

	/// Voice language suffix override for a cutscene speaker, or empty Name for unnamed speakers.
	struct ForcedCharacterLanguage {
		bool Enabled = true;
		std::string Name;
		std::string Language;

		bool operator==(const ForcedCharacterLanguage&) const = default;
	};

	void to_json(nlohmann::json&, const ForcedCharacterLanguage&);
	void from_json(const nlohmann::json&, ForcedCharacterLanguage&);

	/// Path entry with an enabled toggle. Also deserializes from a plain path string.
	struct ToggledPath {
		bool Enabled = true;
		std::filesystem::path Path;

		bool operator==(const ToggledPath&) const = default;

		[[nodiscard]] static std::vector<std::filesystem::path> EnabledOf(const std::vector<ToggledPath>& list);
	};

	void to_json(nlohmann::json&, const ToggledPath&);
	void from_json(const nlohmann::json&, ToggledPath&);
}
