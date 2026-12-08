#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>

namespace Utils {
	template<typename T, size_t TCapacity>
	class RingBuffer {
		static_assert(TCapacity > 0);
		static_assert(TCapacity <= (std::numeric_limits<size_t>::max)());

		std::array<T, TCapacity> m_storage{};
		size_t m_head = 0;
		size_t m_size = 0;

	public:
		[[nodiscard]] std::span<T> Buffer() { return {m_storage.data(), Capacity()}; }

		[[nodiscard]] std::span<const T> Buffer() const { return {m_storage.data(), Capacity()}; }

		[[nodiscard]] static constexpr size_t Capacity() { return TCapacity; }

		[[nodiscard]] size_t Readable() const { return m_size; }

		[[nodiscard]] size_t Writable() const { return Capacity() - m_size; }

		[[nodiscard]] std::span<const T> Head() const { return {m_storage.data() + m_head, HeadSize()}; }

		[[nodiscard]] std::span<T> Tail() { return {m_storage.data() + TailIndex(), TailSize()}; }

		void Consume(size_t count) {
			m_head = (m_head + count) % Capacity();
			m_size -= count;
		}

		void Commit(size_t count) { m_size += count; }

		void Clear() { m_head = m_size = 0; }

		void Compact() {
			if (m_head == 0)
				return;
			if (m_size == 0) {
				m_head = 0;
				return;
			}
			if (m_head + m_size <= Capacity())
				std::move(m_storage.begin() + m_head, m_storage.begin() + m_head + m_size, m_storage.begin());
			else
				std::rotate(m_storage.begin(), m_storage.begin() + m_head, m_storage.end());
			m_head = 0;
		}

		size_t Splice(size_t index, size_t count) {
			if (count == 0)
				return 0;

			if (const auto behind = m_size - index - count; index <= behind) {
				MoveUp(count, 0, index);
				m_head = (m_head + count) % Capacity();
			} else {
				MoveDown(index, index + count, behind);
			}

			m_size -= count;
			return count;
		}

		[[nodiscard]] const T& operator[](size_t index) const {
			return m_storage[(m_head + index) % Capacity()];
		}

		[[nodiscard]] T& operator[](size_t index) {
			return m_storage[(m_head + index) % Capacity()];
		}

		bool ReadExactlyAt(size_t index, std::span<T> dst) const {
			if (index >= Readable() || dst.size() > Readable() - index)
				return false;
			const auto start = (m_head + index) % Capacity();
			const auto first = std::min(dst.size(), static_cast<size_t>(Capacity() - start));
			std::memcpy(dst.data(), m_storage.data() + start, first * sizeof(T));
			if (first < dst.size())
				std::memcpy(dst.data() + first, m_storage.data(), (dst.size() - first) * sizeof(T));
			return true;
		}

	private:
		// Copies contiguous non-wrapping runs forward.
		void MoveDown(size_t to, size_t from, size_t length) {
			while (length) {
				const auto run = RunUp(to, from, length);
				std::memmove(&(*this)[to], &(*this)[from], run * sizeof(T));
				to = to + run;
				from = from + run;
				length -= run;
			}
		}

		// Copies contiguous non-wrapping runs backward.
		void MoveUp(size_t to, size_t from, size_t length) {
			while (length) {
				const auto run = RunDown(to, from, length);
				length -= run;
				std::memmove(&(*this)[to + length], &(*this)[from + length], run * sizeof(T));
			}
		}

		// Longest forward run from a and b without wrapping.
		[[nodiscard]] size_t RunUp(size_t a, size_t b, size_t length) const {
			return std::min<size_t>({
				length,
				(Capacity() - (m_head + a) % Capacity()),
				(Capacity() - (m_head + b) % Capacity()),
			});
		}

		// Longest backward run from the end of a and b without wrapping.
		[[nodiscard]] size_t RunDown(size_t a, size_t b, size_t length) const {
			return std::min<size_t>({
				length,
				((m_head + a + length - 1) % Capacity() + 1),
				((m_head + b + length - 1) % Capacity() + 1),
			});
		}

		[[nodiscard]] size_t HeadSize() const {
			return std::min<size_t>(m_size, Capacity() - m_head);
		}

		[[nodiscard]] size_t TailSize() const {
			return std::min<size_t>(Writable(), Capacity() - TailIndex());
		}

		[[nodiscard]] size_t TailIndex() const {
			return (m_head + m_size) % Capacity();
		}
	};
}
