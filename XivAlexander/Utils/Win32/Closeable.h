#pragma once

#include "Utils/Win32.h"

namespace Utils::Win32 {
	template <typename T, auto CloserFunction, T NullValue = T()>
	class Closeable {
	public:
		static constexpr T Null = NullValue;

	protected:
		T m_object;
		bool m_bOwnership;

	public:
		Closeable() noexcept : m_object(Null), m_bOwnership(false) {}
		Closeable(std::nullptr_t) noexcept : m_object(Null), m_bOwnership(false) {}

		Closeable(T object, bool ownership) noexcept
			: m_object(object)
			, m_bOwnership(object != Null && ownership) {
		}

		Closeable(T object, T invalidValue) noexcept
			: m_object(object == invalidValue ? Null : object)
			, m_bOwnership(object != invalidValue) {
		}

		Closeable(T object, T invalidValue, const std::string& errorMessage)
			: m_object(object == invalidValue ? Null : object)
			, m_bOwnership(object != invalidValue) {
			if (object == invalidValue)
				throw Error(errorMessage);
		}

		template <typename ... TArgs>
		Closeable(T object, T invalidValue, const char* errorMessageFormat, TArgs&& ... args)
			: m_object(object == invalidValue ? Null : object)
			, m_bOwnership(object != invalidValue) {
			if (object == invalidValue)
				throw Error(std::vformat(errorMessageFormat, std::make_format_args(std::forward<TArgs&>(args)...)));
		}

		template <typename ... TArgs>
		Closeable(T object, T invalidValue, const wchar_t* errorMessageFormat, TArgs&& ... args)
			: Closeable(object, invalidValue, xivres::util::unicode::convert<std::string>(std::vformat(errorMessageFormat, std::make_wformat_args(std::forward<TArgs&>(args)...)))) {
		}

		Closeable(Closeable&& r) noexcept
			: m_object(std::move(r.m_object))
			, m_bOwnership(std::move(r.m_bOwnership)) {
			r.m_object = Null;
			r.m_bOwnership = false;
		}

		Closeable& operator=(Closeable&& r) noexcept {
			if (&r == this)
				return *this;

			Clear();
			m_object = r.m_object;
			m_bOwnership = r.m_bOwnership;
			r.m_object = Null;
			r.m_bOwnership = false;
			return *this;
		}

		virtual Closeable& operator=(nullptr_t) noexcept {
			Clear();
			return *this;
		}

		Closeable(const Closeable&) = delete;
		virtual Closeable& operator=(const Closeable&) = delete;

		virtual ~Closeable() noexcept {
			ClearInternal();
		}

		Closeable& Attach(T r, T invalidValue, bool ownership, const std::string& errorMessage) {
			if (r == invalidValue)
				throw Error(errorMessage);
			
			Clear();
			m_object = r;
			m_bOwnership = ownership;
			return *this;
		}

		virtual T Detach() {
			const auto prev = m_object;
			m_object = Null;
			m_bOwnership = false;
			return prev;
		}

		virtual void Clear() noexcept {
			ClearInternal();
		}
		
		T operator*() const { return m_object; }

		operator bool() const { return !!m_object; }

		virtual operator T() const { return m_object; }
		
		template<typename = std::enable_if_t<std::is_pointer_v<T>>>
		[[nodiscard]] auto Value() const { return reinterpret_cast<size_t>(m_object); }

		[[nodiscard]] bool HasOwnership() const { return m_object && m_bOwnership; }

	private:
		void ClearInternal() noexcept {
			if (m_object && m_bOwnership)
				CloserFunction(m_object);
			m_object = Null;
			m_bOwnership = false;
		}
	};

	using Brush = Closeable<HBRUSH, DeleteObject>;
	using Icon = Closeable<HICON, DestroyIcon>;
	using CreatedDC = Closeable<HDC, DeleteDC>;
	using FindFile = Closeable<HANDLE, FindClose>;
}
