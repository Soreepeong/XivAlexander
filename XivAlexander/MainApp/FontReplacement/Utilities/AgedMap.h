#pragma once

#include "MainApp/FontReplacement/Fonts/FrameState.h"

namespace XivAlexander::Apps::MainApp::FontReplacement {
	namespace AgedMaps {
		constexpr size_t DefaultCapacity = 8192;
		constexpr float KeptShare = 0.75f;

		// Returns the frame cutoff to trim used to KeptShare of capacity, never evicting the current frame.
		[[nodiscard]] inline uint64_t Threshold(std::vector<uint64_t>& used, size_t capacity, uint64_t frame) {
			const auto kept = static_cast<size_t>(static_cast<float>(capacity) * KeptShare);
			if (used.size() <= kept)
				return 0;
			const auto excess = used.size() - kept;
			if (excess >= used.size())
				return frame;
			std::ranges::nth_element(used, used.begin() + static_cast<ptrdiff_t>(excess));
			return (std::min)(used[excess], frame);
		}

		[[nodiscard]] inline size_t NextSweepAt(size_t count, size_t capacity) {
			return (std::max)(capacity, count + capacity / 4);
		}
	}

	// LRU cache keyed by frame number that sweeps down to AgedMaps::KeptShare of capacity.
	template<typename TKey, typename TValue>
	class AgedMap {
		struct Entry {
			TValue Value;
			uint64_t Used;
		};

		const FrameState* m_state;
		size_t m_capacity;
		size_t m_sweepAt;
		std::map<TKey, Entry> m_entries;

	public:
		explicit AgedMap(const FrameState& state, size_t capacity = AgedMaps::DefaultCapacity)
			: m_state(&state)
			, m_capacity(capacity)
			, m_sweepAt(capacity) {}

		AgedMap(AgedMap&&) = default;
		AgedMap& operator=(AgedMap&&) = default;
		AgedMap(const AgedMap&) = delete;
		AgedMap& operator=(const AgedMap&) = delete;

		[[nodiscard]] size_t Size() const { return m_entries.size(); }

		TValue* Find(const TKey& key) {
			const auto it = m_entries.find(key);
			if (it == m_entries.end())
				return nullptr;
			it->second.Used = m_state->Frame();
			return &it->second.Value;
		}

		TValue& Add(const TKey& key, TValue value) {
			return m_entries.emplace(key, Entry{std::move(value), m_state->Frame()}).first->second.Value;
		}

		template<typename TDrop>
		void Remove(const TKey& key, TDrop&& drop) {
			const auto it = m_entries.find(key);
			if (it == m_entries.end())
				return;
			auto value = std::move(it->second.Value);
			m_entries.erase(it);
			drop(value);
		}

		template<typename TDrop>
		void Clear(TDrop&& drop) {
			for (auto& e : m_entries | std::views::values)
				drop(e.Value);
			m_entries.clear();
			m_sweepAt = m_capacity;
		}

		template<typename TCanDrop, typename TDrop>
		void Sweep(TCanDrop&& canDrop, TDrop&& drop) {
			if (m_entries.size() <= m_sweepAt)
				return;

			std::vector<uint64_t> used;
			used.reserve(m_entries.size());
			CollectUsed(used);
			DropUsedBefore(AgedMaps::Threshold(used, m_capacity, m_state->Frame()), canDrop, drop);
			m_sweepAt = AgedMaps::NextSweepAt(m_entries.size(), m_capacity);
		}

		template<typename TDrop>
		void Sweep(TDrop&& drop) {
			Sweep([](const TValue&) { return true; }, std::forward<TDrop>(drop));
		}

		void CollectUsed(std::vector<uint64_t>& used) const {
			for (const auto& e : m_entries | std::views::values)
				used.push_back(e.Used);
		}

		template<typename TCanDrop, typename TDrop>
		void DropUsedBefore(uint64_t frame, TCanDrop&& canDrop, TDrop&& drop) {
			for (auto it = m_entries.begin(); it != m_entries.end();) {
				if (it->second.Used >= frame || !canDrop(it->second.Value)) {
					++it;
					continue;
				}
				drop(it->second.Value);
				it = m_entries.erase(it);
			}
		}
	};
}
