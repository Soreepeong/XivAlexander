#pragma once

#include "Base.h"

// jsmn's functions are compiled into Json.cpp only.
#define JSMN_STRICT
#ifndef XA_JSON_IMPLEMENTATION
#define JSMN_HEADER
#endif
#include <jsmn.h>

// Minimal jsmn-backed JSON reader for loader settings. Non-conforming documents yield nothing.
namespace Loader::Json {
	class Document {
		const char* m_text = nullptr;
		jsmntok_t* m_tokens = nullptr;
		int m_count = 0;

		friend struct Value;

	public:
		Document() = default;
		Document(const Document&) = delete;
		Document& operator=(const Document&) = delete;
		~Document() { Free(m_tokens); }

		[[nodiscard]] bool Parse(const char* data, size_t size);
		[[nodiscard]] Value Root() const;
	};

	struct Value {
		const Document* Doc = nullptr;
		int Index = -1;

		[[nodiscard]] bool Exists() const { return Doc && Index >= 0; }
		[[nodiscard]] bool Is(jsmntype_t type) const { return Exists() && Doc->m_tokens[Index].type == type; }
		[[nodiscard]] bool IsObject() const { return Is(JSMN_OBJECT); }
		[[nodiscard]] bool IsArray() const { return Is(JSMN_ARRAY); }
		[[nodiscard]] bool IsString() const { return Is(JSMN_STRING); }

		// Returns the token index immediately following this value and its children.
		[[nodiscard]] int Next() const;

		// Bounds decoded UTF-8 length because no unescaped form is longer than the raw slice.
		[[nodiscard]] size_t RawLength() const;

		// Decodes a JSON string into out (sized at least RawLength bytes), returning false on invalid escapes.
		bool DecodeUtf8(char* out, size_t& length) const;
		[[nodiscard]] Str DecodeWide() const;
		[[nodiscard]] bool Equals(const char* utf8) const;
	};

	void ForEachMember(const Value& obj, void(*f)(void* ctx, const Value& key, const Value& value), void* ctx);
	void ForEachElement(const Value& arr, void(*f)(void* ctx, const Value& value), void* ctx);

	// Returns the last matching key to mirror nlohmann::json duplicate-key handling.
	[[nodiscard]] Value Find(const Value& obj, const char* key);
}
