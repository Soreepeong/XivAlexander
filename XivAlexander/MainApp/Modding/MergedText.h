#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <xivres/common.h>

namespace XivAlexander::Apps::MainApp::Features::Modding {
	inline constexpr xivres::game_language AllLanguages[]{
		xivres::game_language::Japanese,
		xivres::game_language::English,
		xivres::game_language::German,
		xivres::game_language::French,
		xivres::game_language::ChineseSimplified,
		xivres::game_language::ChineseTraditional,
		xivres::game_language::Korean,
		xivres::game_language::TraditionalChinese,
	};

	/// Name text ExcelMerger replaced, kept alongside base text so outgoing chat can revert it.
	class MergedText {
	public:
		struct StringHash {
			using is_transparent = void;
			size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
		};

		struct LanguageTable {
			// Merged text that maps uniquely to one base text.
			std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> ToBase;
			// Merged text that does not match any base-language name cell.
			std::unordered_set<std::string, StringHash, std::equal_to<>> Merged;
		};

		xivres::game_language BaseLanguage = xivres::game_language::Unspecified;

		// By row id, in the base language, as the game words them in links.
		std::unordered_map<uint32_t, std::string> ItemNames;
		std::unordered_map<uint32_t, std::string> EventItemNames;
		std::unordered_map<uint32_t, std::string> QuestNames;

		std::map<xivres::game_language, LanguageTable> Languages;

		[[nodiscard]] const LanguageTable* Find(xivres::game_language language) const;

		/// Merged text produced by this session, or null when nothing was replaced.
		[[nodiscard]] static std::shared_ptr<const MergedText> Current();
		static void SetCurrent(std::shared_ptr<const MergedText> value);

		/// Converts sheet text to plain chat text, returning nullopt if unsupported macros appear.
		[[nodiscard]] static std::optional<std::string> ToPlainText(std::string_view sheetText);

	};

	class MergedTextBuilder {
		struct Candidate {
			std::string Base;
			uint8_t Rank{};
			bool Ambiguous{};
		};

		std::shared_ptr<MergedText> m_result = std::make_shared<MergedText>();
		std::map<xivres::game_language, std::unordered_map<std::string, Candidate>> m_candidates;
		std::unordered_set<std::string> m_baseTexts;

	public:
		explicit MergedTextBuilder(xivres::game_language baseLanguage);

		MergedText& Result() { return *m_result; }

		/// Records base-language text so matching merged text is not treated as foreign.
		void AddBase(std::string_view text);

		/// Records a replaced cell. Lower rank wins conflicts, and ties become ambiguous.
		void Add(xivres::game_language language, std::string_view merged, std::string_view base, uint8_t rank);

		/// Null if nothing was replaced.
		std::shared_ptr<const MergedText> Finish();
	};

	inline constexpr size_t MaxChatMessageBytes = 0x3FF;

	/// Rewrites merged names in outgoing chat links back to the base language, or returns nullopt if unchanged.
	/// Skips whole links that would push the message past maxBytes.
	[[nodiscard]] std::optional<std::string> RewriteOutgoingText(std::string_view text, const MergedText& names, const MergedText::LanguageTable& table, size_t maxBytes = MaxChatMessageBytes);

	enum class OutgoingMessageKind {
		Other,
		ZoneChat,
		Tell,
		Channel,
		Alliance,
		CrossWorld,
	};

	struct OutgoingMessageFindings {
		OutgoingMessageKind Kind = OutgoingMessageKind::Other;
		uint16_t ChatType{};  // for ZoneChat
		std::vector<std::string> Texts;
	};

	/// Finds merged text remaining in chat links within an outgoing IPC payload.
	[[nodiscard]] OutgoingMessageFindings FindMergedText(std::span<const uint8_t> ipcData, uint16_t opcode, const MergedText::LanguageTable& table);
}
