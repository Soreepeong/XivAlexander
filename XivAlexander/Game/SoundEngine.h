#pragma once

#include <cstdint>
#include <string>

#include "Game/DynamicStruct.h"

namespace XivAlexander::Game {
	enum class VoiceFormat : int32_t {
		None = 0,
		Int16 = 1,
		Float = 2,
	};

	// Voice resampling resolves only when init and submit match these limits.
	constexpr int32_t VoiceMaxQueuedBuffers = 2;
	constexpr int32_t VoiceMaxChannels = 16;
	constexpr uint32_t VoiceFailure = 0xFFFFFFFF;

	enum class SoundVoiceState : uint32_t {
		None = 0,
		Created = 1,
		Stopped = 2,
		Playing = 3,
		Flushed = 4,
	};

	constexpr SoundVoiceState operator &(SoundVoiceState a, SoundVoiceState b) {
		return static_cast<SoundVoiceState>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
	}

	constexpr SoundVoiceState operator ~(SoundVoiceState a) {
		return static_cast<SoundVoiceState>(~static_cast<uint32_t>(a));
	}

	// Game-allocated sound voice.
	struct SoundVoice : DynamicVirtualStruct<64, 0xA48> {
		struct Layout {
			size_t State{};
			size_t QueuedBuffers{};
		};

		[[nodiscard]] SoundVoiceState State(const Layout& layout) const { return Field<SoundVoiceState>(layout.State); }
		[[nodiscard]] int32_t QueuedBuffers(const Layout& layout) const { return Field<int32_t>(layout.QueuedBuffers); }
	};

	// Game-allocated sound voice callback.
	struct SoundVoiceCallback : DynamicVirtualStruct<4, 0x328> {
		struct Layout {
			size_t EndOfData{};
		};

		[[nodiscard]] const uint8_t* EndOfData(const Layout& layout) const { return &Field<uint8_t>(layout.EndOfData); }
	};

	/// Voice state offsets and mix rate address read during rendering.
	struct SoundVoiceRenderInfo {
		size_t State{};
		size_t QueuedBuffers{};
		uint32_t* MixRate{};
	};

	struct SoundVoiceFunctions {
		uint32_t(*Init)(void* voice, int32_t rate, int32_t channels, VoiceFormat format,
			const SoundVoiceCallback* callback, uint64_t sends, uint64_t sendCount, uint64_t outputs, uint64_t outputCount,
			uint64_t layout, uint64_t flag) {};
		uint32_t(*Submit)(void* voice, const void* data, uint64_t bytes, uint64_t context, int32_t startFrame) {};
		uint32_t(*Flush)(void* voice) {};
		uint32_t(*SetMarker)(void* voice, int32_t frame) {};
		void*(*Destructor)(void* voice, uint64_t flags) {};
		SoundVoice::Layout Layout;
	};

	struct SoundBufferEndInfo {
		void(*Handler)(void* callback) {};
		SoundVoiceCallback::Layout CallbackLayout;
	};

	[[nodiscard]] std::string to_string(const SoundVoiceRenderInfo& value);
	[[nodiscard]] std::string to_string(const SoundVoiceFunctions& value);
	[[nodiscard]] std::string to_string(const SoundBufferEndInfo& value);
}
