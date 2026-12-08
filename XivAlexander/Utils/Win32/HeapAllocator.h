#pragma once

#include <heapapi.h>
#include <memory>
#include "Utils/Win32/Closeable.h"

namespace Utils::Win32 {

	using Heap = Closeable<HANDLE, HeapDestroy>;

	template<typename T>
	class HeapAllocator {
		template<typename TOther>
		friend class HeapAllocator;

	public:
		typedef T value_type;

	private:
		std::shared_ptr<Heap> m_heap;

	public:
		explicit HeapAllocator(_In_ DWORD flOptions,
			_In_ SIZE_T dwInitialSize = 0,
			_In_ SIZE_T dwMaximumSize = 0)
			: m_heap(std::make_shared<Heap>(HeapCreate(flOptions, dwInitialSize, dwMaximumSize), Heap::Null,
				"HeapCreate(0x{:X}, 0x{:X}, 0x{:X})", flOptions, dwInitialSize, dwMaximumSize)) {
		}

		HeapAllocator(std::shared_ptr<Heap> heap = nullptr)
			: m_heap(std::move(heap)) {
		}

		template<typename TOther>
		HeapAllocator(HeapAllocator<TOther>&& r)
			: m_heap(r.m_heap) {
		}

		template<typename TOther>
		HeapAllocator& operator=(HeapAllocator<TOther>&& r) {
			m_heap = r.m_heap;
			return *this;
		}

		template<typename TOther>
		HeapAllocator(const HeapAllocator<TOther>& r)
			: m_heap(r.m_heap) {
		}

		template<typename TOther>
		HeapAllocator& operator=(const HeapAllocator<TOther>& r) {
			m_heap = r.m_heap;
			return *this;
		}

		~HeapAllocator() = default;

		[[nodiscard]] T* allocate(std::size_t n) {
			if (n > std::numeric_limits<std::size_t>::max() / sizeof(T))
				throw std::bad_array_new_length();

			if (auto p = static_cast<T*>(HeapAlloc(GetCurrentAllocatorHeap(), 0, n * sizeof(T))))
				return p;

			throw std::bad_alloc();
		}

		void deallocate(T* p, std::size_t) noexcept {
			HeapFree(GetCurrentAllocatorHeap(), 0, p);
		}

		[[nodiscard]] auto GetCurrentAllocatorHeap() const {
			if (m_heap)
				return static_cast<HANDLE>(*m_heap);
			return GetProcessHeap();
		}
	};

	template<typename T, typename TOther>
	bool operator==(const HeapAllocator<T>& l, const HeapAllocator<TOther>& r) {
		return l.m_heap == r.m_heap;
	}
}
