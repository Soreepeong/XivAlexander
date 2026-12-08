#pragma once

#include <xivres/util.on_dtor.h>
#include "Utils/Win32/HeapAllocator.h"
#include "Utils/Win32/Process.h"
#include "Game/Signatures.h"

namespace XivAlexander::Misc::Hooks {

	using namespace XivAlexander::Game::Signatures;

	// Writes a single value atomically after changing page protection. Throws without modifying memory if protection fails.
	template<typename T> requires std::is_trivially_copyable_v<T> && (sizeof(T) <= sizeof(uint64_t))
	void WriteAtomically(void* address, T value, DWORD writableProtect = PAGE_EXECUTE_READWRITE) {
		const auto& process = Utils::Win32::Process::Current();
		{
			const auto protect = process.WithVirtualProtect(address, 0, sizeof value, writableProtect);
			*static_cast<volatile T*>(address) = value;
		}
		if (writableProtect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))
			process.FlushInstructionsCache(address, sizeof value);
	}

	class Binder {
	public:
#if INTPTR_MAX == INT32_MAX

		static constexpr size_t DummyAddress = 0xFF00FF00U;

#elif INTPTR_MAX == INT64_MAX

		static constexpr size_t DummyAddress = 0xFF00FF00FF00FF00ULL;

#else
#error "Environment not x86 or x64."
#endif

	private:
		static std::vector<char, Utils::Win32::HeapAllocator<char>> CreateThunkBody(void* this_, void* templateMethod, std::optional<size_t>& functionTable);

		std::optional<size_t> m_functionTable;
		const std::vector<char, Utils::Win32::HeapAllocator<char>> m_impl;

#if INTPTR_MAX == INT64_MAX
		[[nodiscard]] PRUNTIME_FUNCTION GetFunctionTable() const;
#endif

	public:
		Binder(void* this_, void* templateMethod);
		Binder(const Binder&) = delete;
		Binder& operator=(const Binder&) = delete;
		~Binder();

		template<typename TFunc = void*>
		[[nodiscard]] TFunc GetBinder() const {
			return reinterpret_cast<TFunc>(const_cast<void*>(reinterpret_cast<const void*>(m_impl.data())));
		}
	};

	// Calling convention applies only to x86 Win32 API hooks.
	template<typename TRet, typename ...TArgs>
	class Function : public Signature<TRet(__stdcall*)(TArgs...)> {
	protected:
		typedef TRet(__stdcall* FunctionType)(TArgs...);

		FunctionType m_bridge = nullptr;
		std::function<std::remove_pointer_t<FunctionType>> m_detour = nullptr;

		static TRet __stdcall DetouredGatewayTemplateFunction(TArgs...args) {
			const volatile auto target = reinterpret_cast<Function<TRet, TArgs...>*>(Binder::DummyAddress);
			return target->DetouredGateway(args...);
		}

		const Binder m_binder{ this, DetouredGatewayTemplateFunction };

		std::shared_ptr<bool> m_destructed = std::make_shared<bool>(false);

	public:
		using Signature<FunctionType>::Signature;
		~Function() override {
			if (m_detour)
				std::abort();

			while (m_hookCounter)
				Sleep(1);

			*m_destructed = true;
		}

		virtual TRet bridge(TArgs ...args) {
			return m_bridge(std::forward<TArgs&>(args)...);
		}

		virtual TRet operator()(TArgs...args) const = 0;

		[[nodiscard]] virtual bool IsDisableable() const {
			return true;
		}

		xivres::util::on_dtor SetHook(std::function<std::remove_pointer_t<FunctionType>> pfnDetour) {
			if (!pfnDetour)
				throw std::invalid_argument("pfnDetour cannot be null");
			if (m_detour)
				throw std::runtime_error("Cannot add multiple hooks");
			m_detour = std::move(pfnDetour);
			try {
				HookEnable();
			} catch (...) {
				m_detour = nullptr;
				throw;
			}

			return xivres::util::on_dtor([this, m_destructed = m_destructed] {
				if (*m_destructed)
					return;

				HookDisable();
				m_detour = nullptr;
			});
		}

	protected:
		std::atomic_size_t m_hookCounter{};

		xivres::util::on_dtor AcquireHookCounter() {
			m_hookCounter++;
			return { [this] {
				m_hookCounter--;
			} };
		}

		// Kept virtual so the copied thunk dispatches to the derived class.
		virtual TRet DetouredGateway(TArgs...args) {
			const auto _hookCounterRelease = AcquireHookCounter();
			if (m_detour)
				return m_detour(std::forward<TArgs&>(args)...);
			else
				return bridge(std::forward<TArgs&>(args)...);
		}

		virtual void HookEnable() = 0;
		virtual void HookDisable() = 0;
	};

	template<typename TRet, typename ...TArgs>
	class PointerFunction : public Function<TRet, TArgs...> {
		using Function<TRet, TArgs...>::FunctionType;

	public:
		PointerFunction(const char* szName, FunctionType pAddress)
			: Function<TRet, TArgs...>(szName, pAddress) {
			void* bridge;
			const auto res = MH_CreateHook(this->m_pAddress, this->m_binder.GetBinder(), &bridge);
			if (res != MH_OK)
				throw std::runtime_error(std::format("SetupHook error for {}: {}", this->m_sName, static_cast<int>(res)));
			this->m_bridge = static_cast<FunctionType>(bridge);
		}

		~PointerFunction() override {
			// Drain in-flight calls before removing the MinHook trampoline.
			MH_DisableHook(this->m_pAddress);
			while (this->m_hookCounter)
				Sleep(1);
			MH_RemoveHook(this->m_pAddress);
		}

		TRet operator()(TArgs...args) const override {
			return this->m_pAddress(std::forward<TArgs&>(args)...);
		}

	protected:
		void HookEnable() final {
			MH_EnableHook(this->m_pAddress);
		}

		void HookDisable() final {
			MH_DisableHook(this->m_pAddress);
		}
	};

	template<typename TFunctionPointer>
	struct PointerFunctionOfImpl;

	template<typename TRet, typename ...TArgs>
	struct PointerFunctionOfImpl<TRet(*)(TArgs...)> {
		using Type = PointerFunction<TRet, TArgs...>;
	};

	template<typename TFunctionPointer>
	using PointerFunctionOf = typename PointerFunctionOfImpl<std::remove_cvref_t<TFunctionPointer>>::Type;

	// Redirects a single call rel32 through a reachable jump stub via an atomic displacement swap.
	class CallSitePatch {
		uint8_t* const m_call;
		const int32_t m_original;
		int32_t m_redirected{};
		uint8_t* m_stub{};
		const bool m_split;

	public:
		[[nodiscard]] static void* TargetOf(const void* callInstruction);

		CallSitePatch(void* callInstruction, void* destination);
		CallSitePatch(const CallSitePatch&) = delete;
		CallSitePatch& operator=(const CallSitePatch&) = delete;
		~CallSitePatch();

		[[nodiscard]] bool IsRedirected() const;

		// True if the call target still points to the original target or our stub.
		[[nodiscard]] bool IsRestorable() const;

		// Redirects the call unless modified externally, returning true on success.
		bool Redirect();

		// Restores the call, or retargets and leaks the stub if chained by an external patch.
		void Restore();

	private:
		[[nodiscard]] int32_t Current() const;
		bool Exchange(int32_t from, int32_t to);
		void SetStubDestination(const void* destination);
	};

	// Hooks a single call rel32 site without disturbing other callers or inline hooks.
	template<typename TRet, typename ...TArgs>
	class CallSiteFunction : public Function<TRet, TArgs...> {
		using Function<TRet, TArgs...>::FunctionType;

		CallSitePatch m_patch;

	public:
		CallSiteFunction(const char* szName, void* callInstruction)
			: Function<TRet, TArgs...>(szName, reinterpret_cast<FunctionType>(CallSitePatch::TargetOf(callInstruction)))
			, m_patch(callInstruction, this->m_binder.GetBinder()) {
			this->m_bridge = this->m_pAddress;
		}

		~CallSiteFunction() override {
			m_patch.Restore();
			while (this->m_hookCounter)
				Sleep(1);
		}

		TRet operator()(TArgs...args) const override {
			return this->m_pAddress(std::forward<TArgs&>(args)...);
		}

		[[nodiscard]] bool IsDisableable() const final {
			return m_patch.IsRestorable();
		}

		[[nodiscard]] bool IsEnabled() const {
			return m_patch.IsRedirected();
		}

	protected:
		void HookEnable() final {
			if (!m_patch.Redirect())
				throw std::runtime_error(std::format("Failed to redirect call site for {}", this->m_sName));
		}

		void HookDisable() final {
			m_patch.Restore();
		}
	};

	template<typename TRet, typename ...TArgs>
	class ImportedFunction : public Function<TRet, TArgs...> {
		using Function<TRet, TArgs...>::FunctionType;

	public:
		ImportedFunction(const char* szName, const char* szDllName, const char* szFunctionName, uint32_t hintOrOrdinal = 0, HMODULE hModule = nullptr)
			: Function<TRet, TArgs...>(szName, reinterpret_cast<FunctionType>(Utils::Win32::Process::Current().FindImportedFunction(hModule ? hModule : GetModuleHandleW(nullptr), szDllName, szFunctionName, hintOrOrdinal).first)) {
			if (this->m_pAddress)
				this->m_bridge = static_cast<FunctionType>(*reinterpret_cast<void**>(this->m_pAddress));
		}

		[[nodiscard]] bool IsDisableable() const final {
			if (!this->m_pAddress)
				return true;
			return *reinterpret_cast<void**>(this->m_pAddress) == this->m_binder.GetBinder()
				|| *reinterpret_cast<void**>(this->m_pAddress) == this->m_bridge;
		}

		TRet operator()(TArgs...args) const override {
			if (!this->m_pAddress)
				throw std::runtime_error(std::format("Imported function {} not resolved", this->m_sName));
			return (*reinterpret_cast<FunctionType*>(this->m_pAddress))(std::forward<TArgs&>(args)...);
		}

	protected:
		void HookEnable() final {
			if (!this->m_pAddress)
				throw std::runtime_error(std::format("Imported function {} not resolved", this->m_sName));
			WriteAtomically(reinterpret_cast<void*>(this->m_pAddress), this->m_binder.template GetBinder<void*>());
		}

		void HookDisable() final {
			if (!this->m_pAddress)
				return;
			try {
				WriteAtomically(reinterpret_cast<void*>(this->m_pAddress), reinterpret_cast<void*>(this->m_bridge));
			} catch (...) {
				// Leave hooked if IAT cannot be made writable during teardown.
			}
		}
	};

	class WndProcFunction : public Function<LRESULT, HWND, UINT, WPARAM, LPARAM> {
		using Super = Function<LRESULT, HWND, UINT, WPARAM, LPARAM>;

		HWND const m_hWnd;
		bool m_windowDestroyed = false;

		LONG_PTR m_prevProc;

	public:
		WndProcFunction(const char* szName, HWND hWnd);
		~WndProcFunction() override;

		[[nodiscard]] bool IsDisableable() const final;

		LRESULT bridge(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) final;

		LRESULT operator()(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) const final {
			return SendMessageW(hwnd, msg, wParam, lParam);
		}

	protected:
		void HookEnable() final;
		void HookDisable() final;
	};
}
