// ReSharper disable CppUninitializedNonStaticDataMember,CppClassNeedsConstructorBecauseOfUninitializedMember
#pragma once

#include <cstddef>
#include <cstdint>

namespace XivAlexander::Game {
	template<size_t TMaxVtblSlots, size_t TSize>
	struct DynamicVirtualStruct {
		static constexpr auto MaxVtblSlots = TMaxVtblSlots;
		void* const* Vtbl;

	private:
		[[maybe_unused]] uint8_t m_data[TSize - sizeof Vtbl];

	protected:
		template<typename T>
		[[nodiscard]] const T& Field(size_t offset) const {
			return *reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this) + offset);
		}
	};
}
