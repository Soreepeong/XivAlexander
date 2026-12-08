#include "pch.h"
#include "MainApp/Features/CrowdFix.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <mutex>
#include <span>
#include <unordered_map>
#include <vector>

#include <xivres/util.on_dtor.h>

#include "Config.h"
#include "Game/SignatureDefinitions.h"
#include "Misc/Hooks.h"
#include "Misc/Logger.h"

namespace XivAlexander::Apps::MainApp::Features {
	namespace {
		namespace Resolved = Game::Resolved::CrowdFix;
		using FixState = CrowdFix::FixState;
		using FixStatus = CrowdFix::FixStatus;
		using Game::Signatures::ComplexSignature;
		using Game::Signatures::ResolveError;
		using Misc::Hooks::PointerFunctionOf;
		using Misc::Hooks::WriteAtomically;

		// FFXIVClientStructs VisibilityFlags.Model.
		constexpr uint64_t VisibilityFlagsModel = 1 << 1;

		template<typename T>
		T& At(void* base, ptrdiff_t offset) {
			return *reinterpret_cast<T*>(static_cast<uint8_t*>(base) + offset);
		}

		template<typename T>
		const T& At(const void* base, ptrdiff_t offset) {
			return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(base) + offset);
		}

		template<typename TFn>
		TFn VirtualFunction(void* object, size_t slot) {
			return reinterpret_cast<TFn>((*static_cast<void* const* const*>(object))[slot]);
		}

		void WriteCode(void* address, std::span<const uint8_t> bytes) {
			Utils::Win32::Process::Current().WriteMemory(address, bytes.data(), bytes.size(), true);
		}

		struct FrameState {
			void* TaskManager{};
			uint64_t Index{};
		};

		class FixBase {
			mutable std::mutex m_statusMtx;
			FixStatus m_status;
			std::function<void()> m_onStateChange;

		protected:
			bool m_available = false;
			bool m_waiting = false;

			void SetStatus(FixState state, std::string detail = {}) {
				{
					const auto lock = std::lock_guard(m_statusMtx);
					if (m_status.State == state) {
						m_status.Detail = std::move(detail);
						return;
					}
					m_status = {state, std::move(detail)};
				}
				if (m_onStateChange)
					m_onStateChange();
			}

			template<typename T>
			bool Resolve(const ComplexSignature<T>& signature, T& out) {
				if (const auto status = signature.Resolve(out); status != ResolveError::Ok) {
					SetStatus(FixState::Unavailable, status.Detail);
					return false;
				}
				return true;
			}

		public:
			FixBase() = default;
			FixBase(const FixBase&) = delete;
			FixBase& operator=(const FixBase&) = delete;
			virtual ~FixBase() = default;

			// Must be set once after construction before toggling or updating.
			void SetStateChangeCallback(std::function<void()> fn) {
				m_onStateChange = std::move(fn);
			}

			[[nodiscard]] bool Available() const { return m_available; }

			// True when enabling is waiting for a game object that does not exist yet.
			[[nodiscard]] bool Waiting() const { return m_waiting; }

			[[nodiscard]] FixStatus Status() const {
				const auto lock = std::lock_guard(m_statusMtx);
				return m_status;
			}

			[[nodiscard]] virtual bool Enabled() const = 0;

			// Called on the game main thread before frame tasks run.
			virtual void SetEnabled(bool enabled, const FrameState& frame) = 0;

			// Called on the game main thread each frame before tasks run.
			virtual void Update(const FrameState& frame) {}
		};

		class ToggledFix : public FixBase {
		protected:
			bool m_enabled = false;

			// Throws on failure so m_enabled and status stay unchanged.
			virtual void Apply(bool enabled) = 0;

		public:
			[[nodiscard]] bool Enabled() const final { return m_enabled; }

			void SetEnabled(bool enabled, const FrameState&) final {
				if (!m_available || enabled == m_enabled)
					return;

				Apply(enabled);
				m_enabled = enabled;
				SetStatus(enabled ? FixState::On : FixState::Off);
			}
		};

		class UnavailableFix final : public FixBase {
		public:
			explicit UnavailableFix(std::string reason) {
				SetStatus(FixState::Unavailable, reason);
			}

			[[nodiscard]] bool Enabled() const override { return false; }
			void SetEnabled(bool, const FrameState&) override {}
		};

		// Patches DeviceDX11::PostTick notifier loops to run only notifiers tracked as active.
		class IdleNotifierFilter final : public FixBase {
			static constexpr auto VerifyInterval = std::chrono::seconds(10);
			static constexpr size_t CallCodeLength = 24;
			static constexpr size_t MaxLoopLength = CallCodeLength + 0x7F;

			const std::shared_ptr<Misc::Logger> m_logger;
			Resolved::SkipIdleNotifiersFunctions m_list;
			std::optional<PointerFunctionOf<Resolved::NotifierLinkFn>> m_link;
			std::optional<PointerFunctionOf<Resolved::NotifierLinkFn>> m_unlink;

			// Changed only under the notifier lock, which PostTick holds while it walks them.
			std::vector<void*> m_active;
			std::unordered_map<void*, size_t> m_activeIndex;
			std::vector<void*> m_snapshot;

			std::vector<uint8_t> m_prePresentOriginal;
			std::vector<uint8_t> m_postKickOriginal;
			std::chrono::steady_clock::time_point m_nextVerify;

			xivres::util::on_dtor::multi m_hooks;

		public:
			explicit IdleNotifierFilter(std::shared_ptr<Misc::Logger> logger)
				: m_logger(std::move(logger)) {
				if (!Resolve(Resolved::SkipIdleNotifiers, m_list))
					return;

				if (m_list.PrePresentLoopLength < CallCodeLength || m_list.PrePresentLoopLength > MaxLoopLength
					|| m_list.PostKickLoopLength < CallCodeLength || m_list.PostKickLoopLength > MaxLoopLength) {
					SetStatus(FixState::Unavailable, "unexpected notifier loop length");
					return;
				}

				m_link.emplace("Kernel::Notifier::Link", m_list.Link);
				m_unlink.emplace("Kernel::Notifier::Unlink", m_list.Unlink);
				m_available = true;
			}

			[[nodiscard]] bool Enabled() const override { return !m_prePresentOriginal.empty(); }

			// Runs outside PostTick because patching from Present would overwrite executing code.
			void SetEnabled(bool enabled, const FrameState&) override {
				if (!m_available || enabled == Enabled())
					return;

				if (enabled)
					Enable();
				else
					Disable(FixState::Off);
			}

			// Periodically audits the full list and disables the patch if tracking drifts.
			void Update(const FrameState&) override {
				if (!Enabled() || std::chrono::steady_clock::now() < m_nextVerify)
					return;

				m_nextVerify = std::chrono::steady_clock::now() + VerifyInterval;
				size_t missing = 0;
				size_t stale;

				// Runs under the game's notifier lock without allocating.
				EnterCriticalSection(m_list.Lock);
				{
					size_t found = 0;
					for (auto node = *m_list.Head; node; node = At<void*>(node, m_list.NextOffset)) {
						if (m_activeIndex.contains(node))
							found++;
						else if (CanDoWork(node))
							missing++;
					}
					stale = m_active.size() - found;
				}
				LeaveCriticalSection(m_list.Lock);

				if (missing || stale) {
					Disable(FixState::Failed, std::format("verification found {} missing and {} stale notifiers", missing, stale));
					m_logger->Format<LogLevel::Warning>(LogCategory::General, "CrowdFix: idle notifier filter disabled: verification found {} missing and {} stale notifiers", missing, stale);
				}
			}

		private:
			void Enable() {
				EnterCriticalSection(m_list.Lock);
				m_active.clear();
				m_activeIndex.clear();
				for (auto node = *m_list.Head; node; node = At<void*>(node, m_list.NextOffset)) {
					if (CanDoWork(node))
						Add(node);
				}

				m_hooks += m_link->SetHook([this](void* node) { LinkDetour(node); });
				m_hooks += m_unlink->SetHook([this](void* node) { UnlinkDetour(node); });
				LeaveCriticalSection(m_list.Lock);

				try {
					m_prePresentOriginal = WriteCall(m_list.PrePresentLoop, m_list.PrePresentLoopLength, &CallActivePrePresent);
					m_postKickOriginal = WriteCall(m_list.PostKickLoop, m_list.PostKickLoopLength, &CallActivePostKick);
				} catch (const std::exception& e) {
					m_logger->Format<LogLevel::Warning>(LogCategory::General, "CrowdFix: idle notifier filter could not patch the notifier loops: {}", e.what());
					try {
						Disable(FixState::Failed, e.what());
					} catch (const std::exception&) {
						m_prePresentOriginal.clear();
						m_postKickOriginal.clear();
						m_hooks.clear();
						SetStatus(FixState::Failed, e.what());
					}
					return;
				}
				m_nextVerify = std::chrono::steady_clock::now() + VerifyInterval;
				SetStatus(FixState::On);
			}

			void Disable(FixState state, std::string detail = {}) {
				if (!m_prePresentOriginal.empty())
					WriteCode(m_list.PrePresentLoop, m_prePresentOriginal);
				if (!m_postKickOriginal.empty())
					WriteCode(m_list.PostKickLoop, m_postKickOriginal);

				m_prePresentOriginal.clear();
				m_postKickOriginal.clear();
				m_hooks.clear();
				SetStatus(state, std::move(detail));
			}

			[[nodiscard]] bool CanDoWork(void* node) const {
				const auto vtable = *static_cast<void* const* const*>(node);
				return CallbackMayWork(node, vtable[m_list.PostKickSlot]) || CallbackMayWork(node, vtable[m_list.PrePresentSlot]);
			}

			[[nodiscard]] bool CallbackMayWork(const void* node, const void* callback) const {
				const auto code = static_cast<const uint8_t*>(callback);
				if (code[0] == 0xC3 || (code[0] == 0xC2 && code[1] == 0 && code[2] == 0))
					return false;

				for (const auto& t : m_list.CallbackTests) {
					if (t.Function != callback)
						continue;

					const auto flags = At<uint32_t>(node, t.FlagsOffset);
					switch (t.Test) {
						case Resolved::NotifierWorkTest::BufferFlags:
						case Resolved::NotifierWorkTest::ConstantBufferFlags:
							return flags & t.Mask;

						case Resolved::NotifierWorkTest::IndexBufferFlags:
							return (flags & t.Mask) && !(flags & t.SecondMask);

						case Resolved::NotifierWorkTest::TextureMappedFlags:
							return (flags & t.Mask) == t.Mask;

						case Resolved::NotifierWorkTest::TextureMappedOrUploadFlags:
							return (flags & t.Mask) == t.Mask || (flags & t.SecondMask);
					}
				}

				return true;
			}

			void Add(void* node) {
				if (m_activeIndex.try_emplace(node, m_active.size()).second)
					m_active.push_back(node);
			}

			void Remove(void* node) {
				const auto it = m_activeIndex.find(node);
				if (it == m_activeIndex.end())
					return;

				const auto index = it->second;
				m_activeIndex.erase(it);
				const auto last = m_active.back();
				m_active.pop_back();
				if (index != m_active.size()) {
					m_active[index] = last;
					m_activeIndex[last] = index;
				}
			}

			void LinkDetour(void* node) {
				EnterCriticalSection(m_list.Lock);
				m_link->bridge(node);
				if (CanDoWork(node))
					Add(node);
				LeaveCriticalSection(m_list.Lock);
			}

			void UnlinkDetour(void* node) {
				EnterCriticalSection(m_list.Lock);
				// Before the original, so PostTick can never reach a node that is being destroyed.
				Remove(node);
				m_unlink->bridge(node);
				LeaveCriticalSection(m_list.Lock);
			}

			void CallActive(size_t slot) {
				// Snapshot because a callback may link or unlink notifiers.
				m_snapshot.assign(m_active.begin(), m_active.end());
				for (const auto node : m_snapshot)
					VirtualFunction<void(*)(void*)>(node, slot)(node);
			}

			static void CallActivePrePresent(IdleNotifierFilter* self) {
				self->CallActive(self->m_list.PrePresentSlot);
			}

			static void CallActivePostKick(IdleNotifierFilter* self) {
				self->CallActive(self->m_list.PostKickSlot);
			}

			// Emits a call to target followed by a short jump to the loop end.
			std::vector<uint8_t> WriteCall(uint8_t* site, size_t length, void(*target)(IdleNotifierFilter*)) {
				if (length < CallCodeLength || length - CallCodeLength > 0x7F)
					throw std::out_of_range("notifier loop length out of range for short jump");

				std::vector<uint8_t> original(site, site + length);

				std::vector<uint8_t> code;
				const auto append = [&code](uint64_t value) {
					for (size_t i = 0; i < sizeof value; i++)
						code.push_back(static_cast<uint8_t>(value >> (i * 8)));
				};
				code.insert(code.end(), {0x48, 0xB9});
				append(reinterpret_cast<uint64_t>(this));
				code.insert(code.end(), {0x48, 0xB8});
				append(reinterpret_cast<uint64_t>(target));
				code.insert(code.end(), {0xFF, 0xD0, 0xEB, static_cast<uint8_t>(length - CallCodeLength)});
				WriteCode(site, code);
				return original;
			}
		};

		// Hooks a HANDLE-first import only for matching handles so unrelated threads bypass the detour.
		class HandleFilteredImport final : public Misc::Hooks::Function<DWORD, HANDLE, DWORD> {
			using Super = Misc::Hooks::Function<DWORD, HANDLE, DWORD>;

			std::vector<uint8_t, Utils::Win32::HeapAllocator<uint8_t>> m_stub;

			static Utils::Win32::HeapAllocator<uint8_t>& ExecutableAllocator() {
				static Utils::Win32::HeapAllocator<uint8_t> allocator(HEAP_CREATE_ENABLE_EXECUTE);
				return allocator;
			}

		public:
			HandleFilteredImport(const char* name, const char* dllName, const char* functionName)
				: Super(name, reinterpret_cast<FunctionType>(Utils::Win32::Process::Current().FindImportedFunction(GetModuleHandleW(nullptr), dllName, functionName, 0).first))
				, m_stub(ExecutableAllocator()) {
				if (m_pAddress)
					m_bridge = *reinterpret_cast<FunctionType*>(m_pAddress);
			}

			// Must be called once before SetHook. The stub reads the handles array in place.
			void SetHandles(std::span<const HANDLE> handles) {
				auto& code = m_stub;
				code.clear();
				const auto append = [&code](uint64_t value, size_t size) {
					for (size_t i = 0; i < size; i++)
						code.push_back(static_cast<uint8_t>(value >> (i * 8)));
				};
				code.insert(code.end(), {0x49, 0xBA});  // mov r10, handles
				append(reinterpret_cast<uint64_t>(handles.data()), 8);
				code.insert(code.end(), {0x41, 0xBB});  // mov r11d, count
				append(handles.size(), 4);
				code.insert(code.end(), {
					0x45, 0x85, 0xDB,  // loop: test r11d, r11d
					0x74, 0x1C,  // jz other
					0x49, 0x3B, 0x0A,  // cmp rcx, [r10]
					0x74, 0x09,  // je filtered
					0x49, 0x83, 0xC2, 0x08,  // add r10, 8
					0x41, 0xFF, 0xCB,  // dec r11d
					0xEB, 0xED,  // jmp loop
					0xFF, 0x25, 0x00, 0x00, 0x00, 0x00,  // filtered: jmp [rip]
				});
				append(m_binder.GetBinder<uint64_t>(), 8);
				code.insert(code.end(), {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00});  // other: jmp [rip]
				append(reinterpret_cast<uint64_t>(m_bridge), 8);
			}

			DWORD operator()(HANDLE handle, DWORD milliseconds) const override {
				return (*reinterpret_cast<FunctionType*>(m_pAddress))(handle, milliseconds);
			}

		protected:
			void HookEnable() override {
				if (m_stub.empty())
					throw std::logic_error("HandleFilteredImport: SetHandles was not called");
				WriteAtomically(reinterpret_cast<void*>(m_pAddress), static_cast<void*>(m_stub.data()));
			}

			void HookDisable() override {
				try {
					WriteAtomically(reinterpret_cast<void*>(m_pAddress), reinterpret_cast<void*>(m_bridge));
				} catch (...) {
					// Best-effort restore from a destructor.
				}
			}
		};

		// Wakes one sleeping worker on submit and chains wakeups while queued work remains.
		class JobWakeChain final : public FixBase {
			static constexpr int32_t MaxWorkers = 256;  // a larger count is from a pool that is not set up yet

			Resolved::ChainWorkerWakeupsFunctions m_functions;
			std::optional<PointerFunctionOf<Resolved::JobPoolWakeAllFn>> m_wakeAll;
			HandleFilteredImport m_wait{"kernel32!WaitForSingleObject", "kernel32.dll", "WaitForSingleObject"};

			// Filled once because the wait stub reads it in place, even after unhooking.
			std::vector<HANDLE> m_workerEvents;
			void* m_pool{};

			xivres::util::on_dtor::multi m_hooks;

		public:
			JobWakeChain() {
				if (!Resolve(Resolved::ChainWorkerWakeups, m_functions))
					return;

				if (!m_wait) {
					SetStatus(FixState::Unavailable, "WaitForSingleObject is not imported");
					return;
				}

				m_wakeAll.emplace("TaskManager::JobPool::WakeAll", m_functions.WakeAll);
				m_available = true;
			}

			[[nodiscard]] bool Enabled() const override { return !!m_pool; }

			void SetEnabled(bool enabled, const FrameState& frame) override {
				m_waiting = false;
				if (!m_available || enabled == Enabled())
					return;

				if (!enabled) {
					m_hooks.clear();

					// Wake sleeping workers out of the wait detour.
					(*m_wakeAll)(m_pool);
					m_pool = nullptr;
					SetStatus(FixState::Off);
					return;
				}

				const auto pool = frame.TaskManager ? static_cast<uint8_t*>(frame.TaskManager) + m_functions.Layout.TaskManagerJobPool : nullptr;
				if (!pool || !PoolReady(pool)) {
					m_waiting = true;
					SetStatus(FixState::Waiting, "the job pool");
					return;
				}

				if (m_workerEvents.empty()) {
					const auto& layout = m_functions.Layout;
					const auto threads = At<uint8_t**>(pool, layout.Threads);
					for (int32_t i = 0, count = At<int32_t>(pool, layout.ThreadCount); i < count; i++)
						m_workerEvents.push_back(At<HANDLE>(threads[i], layout.ThreadEvent));
					m_wait.SetHandles(m_workerEvents);
				}

				m_pool = pool;
				m_hooks += m_wait.SetHook([this](HANDLE handle, DWORD milliseconds) { return WaitDetour(handle, milliseconds); });
				m_hooks += m_wakeAll->SetHook([this](void* jobPool) { WakeOne(jobPool, true); });
				SetStatus(FixState::On, std::format("{} workers", m_workerEvents.size()));
			}

		private:
			// Checks that all worker threads and events are initialized before hooking.
			[[nodiscard]] bool PoolReady(const uint8_t* pool) const {
				const auto& layout = m_functions.Layout;
				const auto threads = At<uint8_t* const*>(pool, layout.Threads);
				const auto count = At<int32_t>(pool, layout.ThreadCount);
				if (!threads || count <= 0 || count > MaxWorkers)
					return false;

				return std::all_of(threads, threads + count, [&layout](const uint8_t* thread) { return thread && At<HANDLE>(thread, layout.ThreadEvent); });
			}

			// Wakes at most one sleeper, optionally bumping already-awake workers.
			int WakeOne(void* jobPool, bool bumpAwake) const {
				const auto& layout = m_functions.Layout;
				const auto threads = At<uint8_t**>(jobPool, layout.Threads);
				int woken = 0;

				for (int32_t i = 0, count = At<int32_t>(jobPool, layout.ThreadCount); i < count; i++) {
					const auto worker = threads[i];
					if (worker[layout.ThreadSkip])
						continue;

					const auto wakeCount = std::atomic_ref(At<int32_t>(worker, layout.ThreadWakeCount));
					const auto current = wakeCount.load();
					if (current >= layout.ThreadWakeLimit)
						continue;

					// Leave additional sleepers to the wake chain and only bump awake workers on submit.
					if (current == 0 ? woken > 0 : !bumpAwake)
						continue;

					if (wakeCount.fetch_add(1) == 0) {
						SetEvent(At<HANDLE>(worker, layout.ThreadEvent));
						woken++;
					}
				}

				return woken;
			}

			DWORD WaitDetour(HANDLE handle, DWORD milliseconds) {
				const auto result = m_wait.bridge(handle, milliseconds);
				const auto queue = static_cast<const volatile uint32_t*>(m_functions.QueueIndices);
				if (result == WAIT_OBJECT_0 && milliseconds == INFINITE && queue[1] != queue[0])
					WakeOne(m_pool, false);

				return result;
			}
		};

		// Runs only the first pose sync walk per frame since later RenderView walks find nothing dirty.
		class SkeletonSyncDedupe final : public ToggledFix {
			std::optional<PointerFunctionOf<Resolved::SkeletonPoseSyncWalkFn>> m_syncWalk;

			// the walks run on the main thread too
			uint64_t m_frame = 0;
			uint64_t m_lastSyncedFrame = UINT64_MAX;

			xivres::util::on_dtor::multi m_hooks;

		public:
			SkeletonSyncDedupe() {
				Resolved::DedupeSkeletonSyncsFunctions functions;
				if (!Resolve(Resolved::DedupeSkeletonSyncs, functions))
					return;

				m_syncWalk.emplace("Render::SkeletonPoseSyncWalk", functions.SyncWalk);
				m_available = true;
			}

			void Update(const FrameState& frame) override {
				m_frame = frame.Index;
			}

		private:
			void Apply(bool enabled) override {
				if (enabled)
					m_hooks += m_syncWalk->SetHook([this](void* skeletonList) { SyncWalkDetour(skeletonList); });
				else
					m_hooks.clear();
			}

			void SyncWalkDetour(void* skeletonList) {
				if (m_lastSyncedFrame == m_frame)
					return;

				m_lastSyncedFrame = m_frame;
				m_syncWalk->bridge(skeletonList);
			}
		};

		// Trims the view visibility clear count to the highest object slot ever occupied.
		class CullingClearTrim final : public ToggledFix {
			static constexpr int ObjectsPerWord = 32;

			Resolved::TrimCullingClearFunctions m_clear;
			int m_highestWord = -1;

		public:
			CullingClearTrim() {
				if (!Resolve(Resolved::TrimCullingClear, m_clear))
					return;

				if (*m_clear.ClearCount != m_clear.FullCount || m_clear.ObjectMaskWords * ObjectsPerWord != m_clear.FullCount) {
					SetStatus(FixState::Unavailable, "unexpected clear count");
					return;
				}

				m_available = true;
			}

			void Update(const FrameState&) override {
				if (!m_enabled)
					return;

				const auto cullingManager = *m_clear.CullingManager;
				if (!cullingManager)
					return;

				const auto mask = At<const uint32_t*>(cullingManager, m_clear.ObjectMask);
				if (!mask)
					return;

				// High-water mark that never shrinks so previously occupied slots stay cleared.
				for (auto word = static_cast<int>(m_clear.ObjectMaskWords) - 1; word > m_highestWord; word--) {
					if (mask[word]) {
						m_highestWord = word;
						break;
					}
				}

				// One spare word of margin for objects added later in the frame.
				const auto count = static_cast<uint32_t>(std::min((m_highestWord + 2) * ObjectsPerWord, static_cast<int>(m_clear.FullCount)));
				if (count != *m_clear.ClearCount) {
					try {
						WriteAtomically(m_clear.ClearCount, count);
					} catch (const std::exception& e) {
						// Restore full clear count on write failure if possible.
						m_enabled = false;
						SetStatus(FixState::Failed, e.what());
						try {
							WriteAtomically(m_clear.ClearCount, m_clear.FullCount);
						} catch (const std::exception&) {
						}
						return;
					}
					SetStatus(FixState::On, std::format("clearing {} of {} slots", count, m_clear.FullCount));
				}
			}

		private:
			// Culling setup also runs only on the main thread.
			void Apply(bool enabled) override {
				if (!enabled)
					WriteAtomically(m_clear.ClearCount, m_clear.FullCount);
			}
		};

		// Moves non-slab backing frees outside the small-object allocator lock.
		class AllocatorFreeLock final : public ToggledFix {
			// A wrong layout would hand slab blocks to the backing allocator and corrupt the heap.
			Resolved::GraphicsAllocatorLayout m_layout;
			std::optional<PointerFunctionOf<Resolved::GraphicsAllocatorFreeFn>> m_free;

			xivres::util::on_dtor::multi m_hooks;

		public:
			AllocatorFreeLock() {
				Resolved::ShortenAllocatorLockFunctions functions;
				if (!Resolve(Resolved::ShortenAllocatorLock, functions))
					return;

				m_layout = functions.Layout;
				m_free.emplace("Graphics::SmallObjectAllocator::Free", functions.Free);
				m_available = true;
			}

		private:
			void Apply(bool enabled) override {
				if (enabled)
					m_hooks += m_free->SetHook([this](void* allocator, void* block) { FreeDetour(allocator, block); });
				else
					m_hooks.clear();
			}

			void FreeDetour(void* allocator, void* block) {
				if (!block)
					return;

				const auto criticalSection = &At<CRITICAL_SECTION>(allocator, m_layout.Lock);
				EnterCriticalSection(criticalSection);
				if (IsSlabBlock(allocator, block)) {
					// takes the (recursive) lock again
					m_free->bridge(allocator, block);
					LeaveCriticalSection(criticalSection);
					return;
				}

				LeaveCriticalSection(criticalSection);
				const auto backing = At<void*>(allocator, m_layout.Backing);
				VirtualFunction<void(*)(void*, void*)>(backing, m_layout.BackingFreeSlot)(backing, block);
			}

			// Requires the allocator lock because the chunk table reallocates on growth.
			[[nodiscard]] bool IsSlabBlock(void* allocator, void* block) const {
				const auto page = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(block) & ~static_cast<uintptr_t>(m_layout.PageMask));
				const auto index = At<uint32_t>(page, m_layout.PageIndex);
				if (index >= At<uint32_t>(allocator, m_layout.ChunkCount))
					return false;

				const auto chunk = At<uint8_t*>(At<uint8_t*>(allocator, m_layout.ChunkTable), m_layout.ChunkBase + index * m_layout.ChunkStride);
				return chunk && static_cast<uint64_t>(static_cast<uint8_t*>(block) - chunk) < m_layout.ChunkSpan;
			}
		};

		// Pools freed graphics staging blocks in power-of-two buckets via vtable hooks.
		class StagingPool final : public FixBase {
			// Backing-allocator direct-block header marker.
			static constexpr ptrdiff_t DirectMarkerOffset = -0x10;
			static constexpr uint16_t DirectMarker = 0xFFFF;

			static constexpr int MinClassShift = 6;  // 64 B
			static constexpr int MaxClassShift = 16;  // 64 KB
			static constexpr size_t ClassBudgetBytes = 2 * 1024 * 1024;
			static constexpr uint64_t PoolAlignment = 0x10;

			using TerminateFn = void(*)(void* allocator);
			using AllocFn = void*(*)(void* allocator, uint64_t size, uint64_t alignment);
			using FreeFn = void(*)(void* allocator, void* block);
			using SizeFn = uint64_t(*)(void* allocator, void* block);

			class Bucket {
				std::mutex m_mtx;
				std::vector<void*> m_blocks;
				size_t m_count = 0;

			public:
				explicit Bucket(size_t capacity)
					: m_blocks(capacity) {}

				bool TryPush(void* block) {
					const auto lock = std::lock_guard(m_mtx);
					if (m_count == m_blocks.size())
						return false;

					m_blocks[m_count++] = block;
					return true;
				}

				bool TryPop(void*& block) {
					const auto lock = std::lock_guard(m_mtx);
					if (!m_count)
						return false;

					block = m_blocks[--m_count];
					return true;
				}

				void Clear() {
					const auto lock = std::lock_guard(m_mtx);
					m_count = 0;
				}
			};

			// Vtable slots are plain function pointers, so only one instance is active.
			static inline std::atomic<StagingPool*> s_instance;
			static inline std::atomic<int32_t> s_inFlight{0};
			static inline std::atomic<AllocFn> s_originalAlloc{};
			static inline std::atomic<FreeFn> s_originalFree{};
			static inline std::atomic<TerminateFn> s_originalTerminate{};

			Resolved::PoolStagingBlocksFunctions m_allocatorManager;
			std::vector<std::unique_ptr<Bucket>> m_buckets;

			void** m_vtable{};
			bool m_enabled = false;
			bool m_patchedTerminate = false;
			bool m_patchedFree = false;
			bool m_patchedAlloc = false;
			TerminateFn m_originalTerminate{};
			AllocFn m_originalAlloc{};
			FreeFn m_originalFree{};
			SizeFn m_blockSize{};
			std::atomic<void*> m_target{};

		public:
			StagingPool() {
				for (auto i = MinClassShift; i <= MaxClassShift; i++)
					m_buckets.emplace_back(std::make_unique<Bucket>(std::max<size_t>(16, ClassBudgetBytes >> i)));

				if (!Resolve(Resolved::PoolStagingBlocks, m_allocatorManager))
					return;

				s_instance = this;
				m_available = true;
			}

			~StagingPool() override {
				RestoreBestEffort();
				const auto allocator = m_target.exchange(nullptr);
				StagingPool* expected = this;
				s_instance.compare_exchange_strong(expected, nullptr, std::memory_order_seq_cst);
				WaitForInFlight();
				Drain(allocator);
			}

			[[nodiscard]] bool Enabled() const override { return m_enabled; }

			void SetEnabled(bool enabled, const FrameState&) override {
				m_waiting = false;
				if (!m_available || enabled == Enabled())
					return;

				if (!enabled) {
					Restore();
					m_enabled = false;
					const auto allocator = m_target.exchange(nullptr);
					WaitForInFlight();
					Drain(allocator);
					SetStatus(FixState::Off);
					return;
				}

				const auto manager = *m_allocatorManager.AllocatorManager;
				const auto allocator = manager ? At<void*>(manager, m_allocatorManager.AllocatorOffset) : nullptr;
				if (!allocator) {
					m_waiting = true;
					SetStatus(FixState::Waiting, "the graphics allocator");
					return;
				}

				// The slots are only known for the class whose vtable they were read from.
				const auto table = *static_cast<void***>(allocator);
				if (table != m_allocatorManager.Vtable) {
					m_available = false;
					SetStatus(FixState::Unavailable, "unexpected allocator class");
					return;
				}

				const auto& slots = m_allocatorManager;
				m_target = allocator;
				m_originalTerminate = reinterpret_cast<TerminateFn>(table[slots.TerminateSlot]);
				m_originalAlloc = reinterpret_cast<AllocFn>(table[slots.AllocSlot]);
				m_originalFree = reinterpret_cast<FreeFn>(table[slots.FreeSlot]);
				m_blockSize = reinterpret_cast<SizeFn>(table[slots.SizeSlot]);
				s_originalTerminate.store(m_originalTerminate, std::memory_order_release);
				s_originalAlloc.store(m_originalAlloc, std::memory_order_release);
				s_originalFree.store(m_originalFree, std::memory_order_release);
				m_vtable = table;
				try {
					WriteSlot(table, slots.TerminateSlot, &TerminateDetour);
					m_patchedTerminate = true;
					WriteSlot(table, slots.FreeSlot, &FreeDetour);
					m_patchedFree = true;
					WriteSlot(table, slots.AllocSlot, &AllocDetour);
					m_patchedAlloc = true;
					m_enabled = true;
				} catch (const std::exception& e) {
					RestoreBestEffort();
					const auto target = m_target.exchange(nullptr);
					WaitForInFlight();
					Drain(target);
					SetStatus(FixState::Failed, e.what());
					return;
				}
				SetStatus(FixState::On);
			}

		private:
			template<typename TFn>
			static void WriteSlot(void** table, size_t slot, TFn function) {
				WriteAtomically(&table[slot], reinterpret_cast<void*>(function), PAGE_READWRITE);
			}

			static void WaitForInFlight() {
				for (int i = 0; s_inFlight.load(std::memory_order_seq_cst) != 0; i++) {
					if (i < 64)
						YieldProcessor();
					else
						SwitchToThread();
				}
			}

			static void* AllocDetour(void* allocator, uint64_t size, uint64_t alignment) {
				s_inFlight.fetch_add(1, std::memory_order_seq_cst);
				const auto guard = xivres::util::on_dtor([] { s_inFlight.fetch_sub(1, std::memory_order_release); });
				if (const auto self = s_instance.load(std::memory_order_seq_cst))
					return self->Alloc(allocator, size, alignment);
				if (const auto orig = s_originalAlloc.load(std::memory_order_acquire))
					return orig(allocator, size, alignment);
				return nullptr;
			}

			static void FreeDetour(void* allocator, void* block) {
				s_inFlight.fetch_add(1, std::memory_order_seq_cst);
				const auto guard = xivres::util::on_dtor([] { s_inFlight.fetch_sub(1, std::memory_order_release); });
				if (const auto self = s_instance.load(std::memory_order_seq_cst))
					self->Free(allocator, block);
				else if (const auto orig = s_originalFree.load(std::memory_order_acquire))
					orig(allocator, block);
			}

			static void TerminateDetour(void* allocator) {
				s_inFlight.fetch_add(1, std::memory_order_seq_cst);
				const auto guard = xivres::util::on_dtor([] { s_inFlight.fetch_sub(1, std::memory_order_release); });
				if (const auto self = s_instance.load(std::memory_order_seq_cst))
					self->Terminate(allocator);
				else if (const auto orig = s_originalTerminate.load(std::memory_order_acquire))
					orig(allocator);
			}

			void* Alloc(void* allocator, uint64_t size, uint64_t alignment) {
				if (allocator != m_target.load(std::memory_order_relaxed) || alignment > PoolAlignment || size > (1ULL << MaxClassShift))
					return m_originalAlloc(allocator, size, alignment);

				const auto sizeClass = std::max(MinClassShift, static_cast<int>(std::bit_width(std::max<uint64_t>(size, 1) - 1))) - MinClassShift;
				if (void* block; m_buckets[sizeClass]->TryPop(block)) {
					// as the original wrapper does
					std::atomic_ref(At<int32_t>(allocator, m_allocatorManager.AllocCounter)).fetch_add(1);
					return block;
				}

				// Round misses up to the class size so the block comes back to the same class when freed.
				return m_originalAlloc(allocator, 1ULL << (sizeClass + MinClassShift), PoolAlignment);
			}

			void Free(void* allocator, void* block) {
				if (block && allocator == m_target.load(std::memory_order_relaxed)
					&& !(reinterpret_cast<uintptr_t>(block) & (PoolAlignment - 1))
					&& At<uint16_t>(block, DirectMarkerOffset) != DirectMarker) {
					// Pool blocks into the largest fitting class up to twice the top class size.
					const auto size = m_blockSize(allocator, block);
					if (size >= (1ULL << MinClassShift) && size < (2ULL << MaxClassShift)) {
						const auto sizeClass = std::min(static_cast<int>(std::bit_width(size)) - 1, MaxClassShift) - MinClassShift;
						if (m_buckets[sizeClass]->TryPush(block))
							return;
					}
				}

				m_originalFree(allocator, block);
			}

			void Terminate(void* allocator) {
				if (allocator == m_target.load()) {
					// Drop pooled references because the allocator is releasing everything.
					m_target = nullptr;
					for (const auto& bucket : m_buckets)
						bucket->Clear();
					SetStatus(FixState::Off, "allocator terminated");
				}

				m_originalTerminate(allocator);
			}

			void Restore() {
				if (!m_vtable)
					return;

				if (m_patchedAlloc) {
					WriteSlot(m_vtable, m_allocatorManager.AllocSlot, m_originalAlloc);
					m_patchedAlloc = false;
				}
				if (m_patchedFree) {
					WriteSlot(m_vtable, m_allocatorManager.FreeSlot, m_originalFree);
					m_patchedFree = false;
				}
				if (m_patchedTerminate) {
					WriteSlot(m_vtable, m_allocatorManager.TerminateSlot, m_originalTerminate);
					m_patchedTerminate = false;
				}
				m_vtable = nullptr;
			}

			void RestoreBestEffort() noexcept {
				if (!m_vtable)
					return;

				const auto tryRestore = [this](bool& patched, size_t slot, auto original) {
					if (!patched)
						return;
					try {
						WriteSlot(m_vtable, slot, original);
						patched = false;
					} catch (...) {
					}
				};
				tryRestore(m_patchedAlloc, m_allocatorManager.AllocSlot, m_originalAlloc);
				tryRestore(m_patchedFree, m_allocatorManager.FreeSlot, m_originalFree);
				tryRestore(m_patchedTerminate, m_allocatorManager.TerminateSlot, m_originalTerminate);
				if (!m_patchedAlloc && !m_patchedFree && !m_patchedTerminate)
					m_vtable = nullptr;
			}

			void Drain(void* allocator) {
				for (const auto& bucket : m_buckets) {
					for (void* block; bucket->TryPop(block);) {
						if (allocator)
							m_originalFree(allocator, block);
					}
				}
			}
		};

		// Skips follow AI for hidden minions since Companion::Update still warps them when far.
		class HiddenMinionFreeze final : public ToggledFix {
			size_t m_renderFlagsOffset{};
			std::optional<PointerFunctionOf<Resolved::CompanionFollowFn>> m_follow;

			xivres::util::on_dtor::multi m_hooks;

		public:
			HiddenMinionFreeze() {
				Resolved::FreezeHiddenMinionsFunctions follow;
				if (!Resolve(Resolved::FreezeHiddenMinions, follow))
					return;

				m_renderFlagsOffset = follow.RenderFlagsOffset;
				m_follow.emplace("Companion::Follow", follow.Follow);
				m_available = true;
			}

		private:
			void Apply(bool enabled) override {
				if (enabled)
					m_hooks += m_follow->SetHook([this](void* companion) { FollowDetour(companion); });
				else
					m_hooks.clear();
			}

			void FollowDetour(void* companion) {
				if (At<uint64_t>(companion, m_renderFlagsOffset) & VisibilityFlagsModel)
					return;

				m_follow->bridge(companion);
			}
		};

		// Skips the redundant second wait on Prepare's manual-reset event.
		class PrepareWaitSkip final : public ToggledFix {
			static constexpr uint16_t CallIndirect = 0x15FF;
			static constexpr uint16_t JumpOver = 0x04EB;  // Short jump over the remaining 4 bytes of the 6-byte call.

			Resolved::SkipPrepareWaitFunctions m_sites;

		public:
			PrepareWaitSkip() {
				m_available = Resolve(Resolved::SkipPrepareWait, m_sites);
			}

		private:
			// Atomic 2-byte write so Prepare executes either the original call or the jump.
			void Apply(bool enabled) override {
				for (const auto site : {m_sites.ArrayList, m_sites.SingleItemList})
					WriteAtomically(site, enabled ? JumpOver : CallIndirect);
			}
		};

		// Runs RenderView's BG instancing prep job inline at kick time.
		class BgPrepInline final : public FixBase {
			// Queue entry passed between Describe and job workers.
			struct JobDescriptor {
				void* Claim;
				void* Owner;
				uint8_t State[0x10];
			};

			using ClaimFn = void*(*)(void* owner, void* state, void*** argument, int32_t* remaining);

			Resolved::InlineBgPrepFunctions m_prep;
			std::optional<PointerFunctionOf<Resolved::JobListKickFn>> m_kick;

			void* m_prepList{};
			void* m_taskManager{};
			uint8_t* m_context{};
			DWORD m_mainThreadId{};

			xivres::util::on_dtor::multi m_hooks;
			bool m_enabled = false;

		public:
			BgPrepInline() {
				if (!Resolve(Resolved::InlineBgPrep, m_prep))
					return;

				m_kick.emplace("TaskManager::KickJobList", m_prep.Kick);
				m_available = true;
			}

			[[nodiscard]] bool Enabled() const override { return m_enabled; }

			// Inline execution only runs on the main thread inside RenderView, never concurrently with toggling.
			void SetEnabled(bool enabled, const FrameState& frame) override {
				m_waiting = false;
				if (!m_available || enabled == m_enabled)
					return;

				if (!enabled) {
					m_hooks.clear();
					m_enabled = false;
					SetStatus(FixState::Off);
					return;
				}

				const auto manager = *m_prep.RenderManager;
				if (!manager) {
					m_waiting = true;
					SetStatus(FixState::Waiting, "the render manager");
					return;
				}

				// Worker task context obtained from the job pool.
				const auto& pool = m_prep.Pool;
				const auto jobPool = frame.TaskManager ? static_cast<uint8_t*>(frame.TaskManager) + pool.TaskManagerJobPool : nullptr;
				const auto threads = jobPool ? At<uint8_t* const*>(jobPool, pool.Threads) : nullptr;
				if (!threads || At<int32_t>(jobPool, pool.ThreadCount) <= 0 || !threads[0]) {
					m_waiting = true;
					SetStatus(FixState::Waiting, "the job pool");
					return;
				}

				if (At<uint8_t*>(threads[0], m_prep.Run.ThreadPool) != jobPool) {
					m_available = false;
					SetStatus(FixState::Unavailable, "the job pool workers belong to another pool");
					return;
				}

				m_taskManager = frame.TaskManager;
				m_context = jobPool + m_prep.Run.PoolContext;
				m_prepList = static_cast<uint8_t*>(manager) + m_prep.PrepListOffset;
				m_mainThreadId = GetCurrentThreadId();
				m_hooks += m_kick->SetHook([this](void* taskManager, void* jobList) { return KickDetour(taskManager, jobList); });
				m_enabled = true;
				SetStatus(FixState::On);
			}

		private:
			// Hot path called from multiple threads, so keep the fast filter cheap.
			uint32_t KickDetour(void* taskManager, void* jobList) {
				if (jobList != m_prepList || taskManager != m_taskManager || GetCurrentThreadId() != m_mainThreadId)
					return m_kick->bridge(taskManager, jobList);

				// Mirrors stock kick sequence (count, prepare, describe).
				if (!VirtualFunction<uint32_t(*)(void*)>(jobList, m_prep.ListCountSlot)(jobList))
					return 0;

				VirtualFunction<void(*)(void*)>(jobList, m_prep.ListPrepareSlot)(jobList);
				JobDescriptor descriptor{};
				VirtualFunction<JobDescriptor*(*)(void*, JobDescriptor*)>(jobList, m_prep.ListDescribeSlot)(jobList, &descriptor);

				// Claims and runs each task with the pool context.
				const auto& run = m_prep.Run;
				while (true) {
					void** argument = nullptr;
					int32_t remaining = 0;
					const auto task = reinterpret_cast<ClaimFn>(descriptor.Claim)(descriptor.Owner, descriptor.State, &argument, &remaining);
					if (!task)
						break;

					if (argument)
						VirtualFunction<void(*)(void*, void*, void*)>(task, run.TaskRunWithArgumentSlot)(task, m_context, *argument);
					else
						VirtualFunction<void(*)(void*, void*)>(task, run.TaskRunSlot)(task, m_context);

					if (!remaining)
						break;
				}

				return 1;
			}
		};

		// Skips PrepareSlotForRender for hidden hotbars until they become visible.
		class HiddenHotbarSkip final : public ToggledFix {
			Resolved::SkipHiddenHotbarsFunctions m_sites;
			uint16_t m_barOriginal{};
			uint16_t m_crossBarOriginal{};

		public:
			HiddenHotbarSkip() {
				if (!Resolve(Resolved::SkipHiddenHotbars, m_sites))
					return;

				if (m_sites.Length < 2 || m_sites.Length - 2 > 0x7F) {
					SetStatus(FixState::Unavailable, "unexpected code");
					return;
				}

				m_barOriginal = *reinterpret_cast<const uint16_t*>(m_sites.Bar);
				m_crossBarOriginal = *reinterpret_cast<const uint16_t*>(m_sites.CrossBar);
				m_available = true;
			}

		private:
			// Hotbar update runs on the main thread, never concurrently with patching.
			void Apply(bool enabled) override {
				const auto jump = static_cast<uint16_t>(0xEB | (m_sites.Length - 2) << 8);
				WriteAtomically(m_sites.Bar, enabled ? jump : m_barOriginal);
				WriteAtomically(m_sites.CrossBar, enabled ? jump : m_crossBarOriginal);
			}
		};

		// Runs each animation tail attach-depth level in parallel on the submit group.
		class AnimTailParallel final : public ToggledFix {
			static constexpr int32_t MinParallel = 16;

			// Animation tail entry.
			struct Entry {
				void* Skeleton;
				int32_t Depth;
			};

			// TailJob is a plain function pointer, so only one instance is active.
			static inline std::atomic<AnimTailParallel*> s_instance;
			static inline float s_jobDeltaTime;
			static inline thread_local bool s_inUpdate;
			static inline thread_local int s_tailCalls;

			Resolved::ParallelAnimTailFunctions m_functions;
			std::optional<PointerFunctionOf<Resolved::AnimationUpdateFn>> m_update;
			std::optional<PointerFunctionOf<Resolved::AnimationTailFn>> m_tail;
			// Capacity limit before the game's single-thread append overflows past the last chunk.
			int32_t m_maxSkeletons{};
			std::vector<void*> m_mainOnly;

			xivres::util::on_dtor::multi m_hooks;

		public:
			AnimTailParallel() {
				if (!Resolve(Resolved::ParallelAnimTail, m_functions))
					return;

				const auto& group = m_functions.Group;
				m_maxSkeletons = static_cast<int32_t>(group.ChunkCount * group.ChunkBlocks * group.BlockItems);
				m_mainOnly.resize(m_maxSkeletons);
				m_update.emplace("Animation::Update", m_functions.Update);
				m_tail.emplace("Animation::FinishSkeleton", m_functions.Tail);
				s_instance = this;
				m_available = true;
			}

			~AnimTailParallel() override {
				if (s_instance == this)
					s_instance = nullptr;
			}

		private:
			// Animation update runs on the main thread, never concurrently with toggling.
			void Apply(bool enabled) override {
				if (enabled) {
					m_hooks += m_tail->SetHook([this](void* skeleton, float deltaTime) { TailDetour(skeleton, deltaTime); });
					m_hooks += m_update->SetHook([this](void* skeletons, float deltaTime) { UpdateDetour(skeletons, deltaTime); });
				} else {
					m_hooks.clear();
				}
			}

			void UpdateDetour(void* skeletons, float deltaTime) {
				s_inUpdate = true;
				s_tailCalls = 0;
				m_update->bridge(skeletons, deltaTime);
				s_inUpdate = false;
			}

			// First call in the loop runs the whole sorted batch and skips subsequent calls.
			void TailDetour(void* skeleton, float deltaTime) {
				if (!s_inUpdate)
					return m_tail->bridge(skeleton, deltaTime);

				if (s_tailCalls++)
					return;

				const auto count = *m_functions.EntryCount;
				const auto entries = static_cast<const Entry*>(m_functions.Entries);
				const auto base = *m_functions.SubmitBase;
				if (count <= 0 || count > m_maxSkeletons || entries[0].Skeleton != skeleton || !base) {
					s_inUpdate = false;
					return m_tail->bridge(skeleton, deltaTime);
				}

				const auto group = static_cast<uint8_t*>(base) + m_functions.GroupOffset;
				for (int32_t start = 0, end; start < count; start = end) {
					const auto depth = entries[start].Depth;
					for (end = start; end < count && entries[end].Depth == depth; end++) {}

					if (end - start < MinParallel) {
						for (auto i = start; i < end; i++)
							m_tail->bridge(entries[i].Skeleton, deltaTime);
					} else {
						RunLevel(group, start, end, deltaTime);
					}
				}
			}

			void RunLevel(uint8_t* group, int32_t start, int32_t end, float deltaTime) {
				const auto entries = static_cast<const Entry*>(m_functions.Entries);
				size_t mainCount = 0;
				size_t jobCount = 0;
				for (auto i = start; i < end; i++) {
					const auto skeleton = entries[i].Skeleton;
					if (NeedsMainThread(skeleton)) {
						m_mainOnly[mainCount++] = skeleton;
					} else {
						m_functions.Append(*m_functions.SubmitBase, skeleton);
						jobCount++;
					}
				}

				if (jobCount) {
					// Mirrors the stock animation submit sequence (flush, arm, kick, help, wait, reset).
					const auto& layout = m_functions.Group;
					FlushWriters(group);
					s_jobDeltaTime = deltaTime;
					At<void*>(group, layout.JobContext) = nullptr;
					At<void*>(group, layout.Job) = reinterpret_cast<void*>(&TailJob);
					std::atomic_ref(At<int32_t>(group, layout.ClaimCounters[0])).exchange(0);
					std::atomic_ref(At<int32_t>(group, layout.ClaimCounters[1])).exchange(0);
					if (std::atomic_ref(At<int32_t>(group, layout.BlocksClaimed)).load()) {
						const auto jobList = At<void*>(group, layout.JobList);
						m_functions.Kick(*m_functions.TaskManager, jobList);
						for (size_t i = 0; i < mainCount; i++)
							m_tail->bridge(m_mainOnly[i], deltaTime);

						mainCount = 0;
						if (At<uint8_t>(group, layout.PerItemClaims))
							m_functions.HelpPerItem(group);
						else
							m_functions.HelpBlocks(group);

						VirtualFunction<void(*)(void*)>(jobList, layout.JobListWaitSlot)(jobList);
					} else {
						for (auto i = start; i < end; i++) {
							if (const auto skeleton = entries[i].Skeleton; !NeedsMainThread(skeleton))
								m_tail->bridge(skeleton, deltaTime);
						}
					}

					At<void*>(group, layout.JobContext) = nullptr;
					At<void*>(group, layout.Job) = nullptr;
					ResetWriters(group);
					for (size_t i = 0; i < layout.ChunkCount; i++) {
						if (const auto chunk = At<uint32_t*>(group, layout.Chunks + i * sizeof(void*)))
							*chunk = 0;
					}

					At<uint32_t>(group, layout.BlocksClaimed) = 0;
				}

				for (size_t i = 0; i < mainCount; i++)
					m_tail->bridge(m_mainOnly[i], deltaTime);
			}

			void FlushWriters(uint8_t* group) const {
				const auto& layout = m_functions.Group;
				auto writer = At<uint8_t*>(group, layout.Writers);
				for (uint32_t i = 0, writers = At<uint32_t>(group, layout.WriterCount); i < writers; i++, writer += layout.WriterSize) {
					if (const auto block = At<uint32_t*>(writer, layout.WriterBlock))
						*block = At<uint32_t>(writer, layout.WriterItems);
				}
			}

			// Marks every writer full without a block so the next append claims a fresh block.
			void ResetWriters(uint8_t* group) const {
				FlushWriters(group);
				const auto& layout = m_functions.Group;
				auto writer = At<uint8_t*>(group, layout.Writers);
				for (uint32_t i = 0, writers = At<uint32_t>(group, layout.WriterCount); i < writers; i++, writer += layout.WriterSize) {
					At<uint32_t>(writer, layout.WriterItems) = static_cast<uint32_t>(layout.BlockItems);
					At<void*>(writer, layout.WriterBlock) = nullptr;
				}
			}

			// Ground ray casts and pending control removals must stay on the main thread.
			[[nodiscard]] bool NeedsMainThread(void* skeleton) const {
				// Matches the tail's main-thread test without ScheduleManagement.
				if (const auto ground = At<const void*>(skeleton, m_functions.SkeletonGround); ground && m_functions.GroundRayActive(ground))
					return true;

				const auto& layout = m_functions.Partials;
				const auto partials = At<uint8_t*>(skeleton, layout.Array);
				for (size_t i = 0, count = At<uint16_t>(skeleton, layout.Count); i < count; i++) {
					// the tail only updates partial skeletons with a pose, which applies the removals
					if (const auto partial = partials + i * layout.Stride; At<void*>(partial, layout.Pose) && At<uint64_t>(partial, m_functions.PartialPendingRemovals))
						return true;
				}

				return false;
			}

			// Worker callback processing one skeleton per item.
			static void TailJob(void* context, void** item) {
				if (const auto self = s_instance.load(std::memory_order_relaxed))
					self->m_tail->bridge(*item, s_jobDeltaTime);
			}
		};

		// Splits camera culling's single character item into chunks shared with idle workers.
		class CharacterCullSplit final : public ToggledFix {
			static constexpr size_t MaxItemSize = 0x80;
			static constexpr int32_t Chunk = 16;

			enum class CullState : int32_t {
				Idle,
				Claiming,
				Active,
			};

			// Shared state for the active character cull item.
			struct Shared {
				void* CullingManager{};
				uint8_t Item[MaxItemSize]{};
				int32_t Total{};
				std::atomic<int32_t> Next{0};
				std::atomic<CullState> State{CullState::Idle};
				std::atomic<int32_t> Helpers{0};
			};

			Resolved::SplitCharacterCullingFunctions m_functions;
			std::optional<PointerFunctionOf<Resolved::CameraCullJobFn>> m_cullJob;
			Shared m_shared;

			xivres::util::on_dtor::multi m_hooks;

		public:
			CharacterCullSplit() {
				if (!Resolve(Resolved::SplitCharacterCulling, m_functions))
					return;

				if (m_functions.ItemSize > MaxItemSize) {
					SetStatus(FixState::Unavailable, std::format("unexpected item size {}", m_functions.ItemSize));
					return;
				}

				m_cullJob.emplace("CameraCulling::Job", m_functions.CullJob);
				m_available = true;
			}

			~CharacterCullSplit() override {
				m_hooks.clear();
				for (int i = 0; m_shared.State.load(std::memory_order_acquire) != CullState::Idle || m_shared.Helpers.load(std::memory_order_acquire) != 0; i++) {
					if (i < 64)
						YieldProcessor();
					else
						SwitchToThread();
				}
			}

		private:
			// Disabling stops new help while any active owner still drains its chunks.
			void Apply(bool enabled) override {
				if (enabled)
					m_hooks += m_cullJob->SetHook([this](void* cullingManager, uint8_t* item) { return CullJobDetour(cullingManager, item); });
				else
					m_hooks.clear();
			}

			// Runs on job workers and the main thread help loop.
			int64_t CullJobDetour(void* cullingManager, uint8_t* item) {
				if (item[0] == m_functions.CharacterItemType && At<uint32_t>(item, m_functions.CountOffset) > Chunk) {
					auto expected = CullState::Idle;
					if (m_shared.State.compare_exchange_strong(expected, CullState::Claiming, std::memory_order_acq_rel)) {
						std::memcpy(m_shared.Item, item, m_functions.ItemSize);
						m_shared.CullingManager = cullingManager;
						m_shared.Total = static_cast<int32_t>(At<uint32_t>(item, m_functions.CountOffset));
						m_shared.Next.store(0, std::memory_order_relaxed);
						m_shared.State.store(CullState::Active, std::memory_order_release);
						Help();
						m_shared.State.store(CullState::Claiming, std::memory_order_seq_cst);
						for (int i = 0; m_shared.Helpers.load(std::memory_order_seq_cst) != 0; i++) {
							if (i < 64)
								YieldProcessor();
							else
								SwitchToThread();
						}
						m_shared.State.store(CullState::Idle, std::memory_order_release);
						return 0;
					}
				}

				const auto result = m_cullJob->bridge(cullingManager, item);
				if (m_shared.State.load(std::memory_order_acquire) == CullState::Active) {
					m_shared.Helpers.fetch_add(1, std::memory_order_seq_cst);
					if (m_shared.State.load(std::memory_order_seq_cst) == CullState::Active)
						Help();
					m_shared.Helpers.fetch_sub(1, std::memory_order_release);
				}

				return result;
			}

			void Help() {
				uint8_t local[MaxItemSize];
				std::memcpy(local, m_shared.Item, m_functions.ItemSize);
				const auto cullingManager = m_shared.CullingManager;
				const auto start = At<uint32_t>(local, m_functions.StartOffset);
				const auto total = m_shared.Total;
				while (true) {
					const auto i = m_shared.Next.fetch_add(Chunk);
					if (i >= total)
						break;

					At<uint32_t>(local, m_functions.StartOffset) = start + static_cast<uint32_t>(i);
					At<uint32_t>(local, m_functions.CountOffset) = static_cast<uint32_t>(std::min(Chunk, total - i));
					m_cullJob->bridge(cullingManager, local);
				}
			}
		};

		// Routes culling cell and setup block help to the engine's per-item claim variant.
		class CullPerItemClaim final : public ToggledFix {
			Resolved::PerItemCullingClaimsFunctions m_groups;
			std::optional<PointerFunctionOf<Resolved::ParallelForHelpFn>> m_cellHelp;
			std::optional<PointerFunctionOf<Resolved::ParallelForHelpFn>> m_setupHelp;

			xivres::util::on_dtor::multi m_hooks;

		public:
			CullPerItemClaim() {
				if (!Resolve(Resolved::PerItemCullingClaims, m_groups))
					return;

				m_cellHelp.emplace("CullingManager::CellGroup::HelpBlocks", m_groups.CellHelpBlocks);
				m_setupHelp.emplace("CullingManager::SetupGroup::HelpBlocks", m_groups.SetupHelpBlocks);
				m_available = true;
			}

		private:
			// Safe to toggle at frame start because these fork-join groups only run during rendering.
			void Apply(bool enabled) override {
				if (enabled) {
					m_hooks += m_cellHelp->SetHook([this](void* group) { HelpDetour(group, m_groups.CellGroupOffset, m_groups.CellHelpPerItem, *m_cellHelp); });
					m_hooks += m_setupHelp->SetHook([this](void* group) { HelpDetour(group, m_groups.SetupGroupOffset, m_groups.SetupHelpPerItem, *m_setupHelp); });
				} else {
					m_hooks.clear();
				}
			}

			void HelpDetour(void* group, size_t groupOffset, Resolved::ParallelForHelpFn perItem, PointerFunctionOf<Resolved::ParallelForHelpFn>& blocks) {
				if (const auto cullingManager = *m_groups.CullingManager; cullingManager && group == static_cast<uint8_t*>(cullingManager) + groupOffset)
					perItem(group);
				else
					blocks.bridge(group);
			}
		};

		// Copies only used command list entries and skips sorting when already ordered.
		class GatherUsedBytes final : public ToggledFix {
			Resolved::GatherUsedCommandsFunctions m_functions;
			std::optional<PointerFunctionOf<Resolved::CommandListGatherFn>> m_gather;

			xivres::util::on_dtor::multi m_hooks;

		public:
			GatherUsedBytes() {
				if (!Resolve(Resolved::GatherUsedCommands, m_functions))
					return;

				m_gather.emplace("DeviceDX11::GatherCommandList", m_functions.Gather);
				m_available = true;
			}

		private:
			// Safe to toggle anytime because output matches the stock gather.
			void Apply(bool enabled) override {
				if (enabled) {
					m_hooks += m_gather->SetHook([this](void* device, uint32_t list, uint8_t** cursor, uint32_t* remaining, uint8_t** results, uint32_t* counts, uint32_t* total) {
						return GatherDetour(device, list, cursor, remaining, results, counts, total);
					});
				} else {
					m_hooks.clear();
				}
			}

			// Runs on the main thread in PostTick after producers join.
			uint64_t GatherDetour(void* device, uint32_t list, uint8_t** cursor, uint32_t* remaining, uint8_t** results, uint32_t* counts, uint32_t* total) {
				if (!*cursor)
					return m_gather->bridge(device, list, cursor, remaining, results, counts, total);

				const auto& layout = m_functions.Layout;
				const auto entriesPerBlock = static_cast<uint32_t>(layout.BlockSize / layout.EntrySize);
				const auto contexts = At<uint32_t>(device, layout.ContextCount);
				const auto contextArray = At<uint8_t*>(device, layout.ContextArray);
				*total = 0;
				for (uint32_t i = 0; i < contexts; i++) {
					const auto descriptor = contextArray + i * layout.ContextSize + layout.Lists + list * layout.ListSize;
					const auto blocks = At<uint32_t>(descriptor, layout.ListBlocks);
					counts[i] = 0;
					if (!blocks) {
						results[i] = nullptr;
						continue;
					}

					const auto count = blocks * entriesPerBlock - At<uint32_t>(descriptor, layout.ListFreeSlots);
					const auto destination = *cursor;
					auto block = At<uint8_t*>(descriptor, layout.ListFirstBlock);
					auto output = destination;
					for (uint32_t b = 1; b < blocks; b++) {
						std::memcpy(output, block, layout.BlockSize);
						block = At<uint8_t*>(block, layout.NextBlock);
						output += layout.BlockSize;
					}

					std::memcpy(output, block, count * layout.EntrySize - static_cast<size_t>(output - destination));

					if (!IsSorted(destination, count)) {
						// the same scratch area the stock gather uses, right after this context's reserved blocks
						const auto scratch = destination + static_cast<size_t>(blocks) * layout.BlockSize;
						std::memcpy(scratch, destination, count * layout.EntrySize);
						m_functions.Sort(destination, scratch, 0, static_cast<int32_t>(count) - 1);
					}

					counts[i] = count;
					results[i] = destination;
					*total += count;
					*cursor = destination + count * layout.EntrySize;
					*remaining -= static_cast<uint32_t>(count * layout.EntrySize);
				}

				return contexts;
			}

			[[nodiscard]] bool IsSorted(const uint8_t* entries, uint32_t count) const {
				if (count <= 1)
					return true;

				const auto entrySize = m_functions.Layout.EntrySize;
				auto previous = At<uint32_t>(entries, 0);
				for (uint32_t i = 1; i < count; i++) {
					const auto key = At<uint32_t>(entries, i * entrySize);
					if (key < previous)
						return false;

					previous = key;
				}

				return true;
			}
		};
	}
}

struct XivAlexander::Apps::MainApp::Features::CrowdFix::Implementation {
	static constexpr auto FixCount = static_cast<size_t>(Fix::Count);

	const std::shared_ptr<Misc::Logger> Logger;
	const std::function<void()> NotifyStatusChange;

	std::array<std::unique_ptr<FixBase>, FixCount> Fixes;
	std::optional<Misc::Hooks::PointerFunctionOf<Resolved::TaskManagerExecuteAllTasksFn>> ExecuteAllTasks;
	std::optional<std::string> Unusable;

	mutable std::mutex DesiredMtx;
	std::array<bool, FixCount> Desired{};
	std::array<bool, FixCount> Pending{};
	std::atomic_bool AnyPending = true;

	// Serializes fix toggles and updates across main thread and teardown.
	std::mutex ApplyMtx;
	FrameState Frame;
	std::atomic<DWORD> MainThreadId{};
	bool EverEnabled = false;

	xivres::util::on_dtor::multi Cleanup;

	Implementation(const std::function<bool(Fix)>& initiallyEnabled, std::function<void()> notifyStatusChange)
		: Logger(Misc::Logger::Acquire())
		, NotifyStatusChange(std::move(notifyStatusChange)) {
		for (size_t i = 0; i < FixCount; i++)
			Desired[i] = initiallyEnabled(static_cast<Fix>(i));
		Pending.fill(true);

		Create<IdleNotifierFilter>(Fix::SkipIdleNotifiers, Logger);
		Create<JobWakeChain>(Fix::ChainWorkerWakeups);
		Create<SkeletonSyncDedupe>(Fix::DedupeSkeletonSyncs);
		Create<CullingClearTrim>(Fix::TrimCullingClear);
		Create<AllocatorFreeLock>(Fix::ShortenAllocatorLock);
		Create<StagingPool>(Fix::PoolStagingBlocks);
		Create<HiddenMinionFreeze>(Fix::FreezeHiddenMinions);
		Create<PrepareWaitSkip>(Fix::SkipPrepareWait);
		Create<BgPrepInline>(Fix::InlineBgPrep);
		Create<HiddenHotbarSkip>(Fix::SkipHiddenHotbars);
		Create<AnimTailParallel>(Fix::ParallelAnimTail);
		Create<CharacterCullSplit>(Fix::SplitCharacterCulling);
		Create<CullPerItemClaim>(Fix::PerItemCullingClaims);
		Create<GatherUsedBytes>(Fix::GatherUsedCommands);

		// Runs on the main thread before frame tasks and outside DeviceDX11::PostTick.
		Resolved::FixDriverFunctions driver;
		if (const auto status = Resolved::FixDriver.Resolve(driver); status != ResolveError::Ok) {
			Unusable = status.Detail;
			Logger->Format<LogLevel::Warning>(LogCategory::General, "CrowdFix fixes are left off: {}", status.Detail);
			return;
		}

		ExecuteAllTasks.emplace("TaskManager::ExecuteAllTasks", driver.ExecuteAllTasks);
		Cleanup += ExecuteAllTasks->SetHook([this](void* taskManager, float* deltaTime) { OnFrame(taskManager, deltaTime); });
	}

	~Implementation() {
		{
			const auto lock = std::lock_guard(DesiredMtx);
			Desired.fill(false);
			Pending.fill(true);
			AnyPending = true;
		}

		if (const auto mainThreadId = MainThreadId.load(); ExecuteAllTasks && mainThreadId && mainThreadId != GetCurrentThreadId()) {
			for (auto i = 0; i < 100 && AnyPending; i++)
				Sleep(10);
		}

		Cleanup.clear();

		{
			const auto lock = std::lock_guard(ApplyMtx);
			if (AnyPending.exchange(false))
				Apply();
		}

		// Allow threads still inside detours or patched code to exit.
		if (EverEnabled)
			Sleep(200);

		ExecuteAllTasks.reset();
		for (auto& fix : Fixes)
			fix.reset();
	}

	template<typename T, typename... TArgs>
	void Create(Fix fix, TArgs&&... args) {
		auto& slot = Fixes[static_cast<size_t>(fix)];
		try {
			slot = std::make_unique<T>(std::forward<TArgs>(args)...);
		} catch (const std::exception& e) {
			Logger->Format<LogLevel::Warning>(LogCategory::General, "CrowdFix: fix {} is unavailable: {}", static_cast<size_t>(fix), e.what());
			slot = std::make_unique<UnavailableFix>(e.what());
		}
		slot->SetStateChangeCallback(NotifyStatusChange);
	}

	void OnFrame(void* taskManager, float* deltaTime) {
		MainThreadId = GetCurrentThreadId();
		{
			const auto lock = std::lock_guard(ApplyMtx);
			Frame.TaskManager = taskManager;
			Frame.Index++;
			if (AnyPending.exchange(false))
				Apply();

			for (size_t i = 0; i < FixCount; i++) {
				try {
					Fixes[i]->Update(Frame);
				} catch (const std::exception& e) {
					Logger->Format<LogLevel::Warning>(LogCategory::General, "CrowdFix: fix {} failed to update: {}", i, e.what());
				}
			}
		}

		ExecuteAllTasks->bridge(taskManager, deltaTime);
	}

	void Apply() {
		std::array<bool, FixCount> desired;
		std::array<bool, FixCount> pending;
		{
			const auto lock = std::lock_guard(DesiredMtx);
			desired = Desired;
			pending = Pending;
			Pending.fill(false);
		}

		for (size_t i = 0; i < FixCount; i++) {
			if (!pending[i])
				continue;

			auto& fix = *Fixes[i];
			try {
				fix.SetEnabled(desired[i], Frame);
			} catch (const std::exception& e) {
				Logger->Format<LogLevel::Warning>(LogCategory::General, "CrowdFix: fix {} could not be turned {}: {}", i, desired[i] ? "on" : "off", e.what());
			}
			EverEnabled |= fix.Enabled();

			// Keep retrying fixes waiting on game objects not created until after login.
			if (desired[i] && !fix.Enabled() && fix.Waiting()) {
				const auto lock = std::lock_guard(DesiredMtx);
				Pending[i] = true;
				AnyPending = true;
			}
		}
	}
};

XivAlexander::Apps::MainApp::Features::CrowdFix::CrowdFix(const std::function<bool(Fix)>& initiallyEnabled)
	: m_pImpl(std::make_unique<Implementation>(initiallyEnabled, [this] { OnStatusChange(); })) {
}

XivAlexander::Apps::MainApp::Features::CrowdFix::~CrowdFix() = default;

XivAlexander::ConfigItem<bool>& XivAlexander::Apps::MainApp::Features::CrowdFix::ConfigItemOf(RuntimeConfigRepository& runtime, Fix fix) {
	auto& fixes = runtime.CrowdFix.Fixes;
	switch (fix) {
		case Fix::SkipIdleNotifiers: return fixes.SkipIdleNotifiers;
		case Fix::ChainWorkerWakeups: return fixes.ChainWorkerWakeups;
		case Fix::DedupeSkeletonSyncs: return fixes.DedupeSkeletonSyncs;
		case Fix::TrimCullingClear: return fixes.TrimCullingClear;
		case Fix::ShortenAllocatorLock: return fixes.ShortenAllocatorLock;
		case Fix::PoolStagingBlocks: return fixes.PoolStagingBlocks;
		case Fix::FreezeHiddenMinions: return fixes.FreezeHiddenMinions;
		case Fix::SkipPrepareWait: return fixes.SkipPrepareWait;
		case Fix::InlineBgPrep: return fixes.InlineBgPrep;
		case Fix::SkipHiddenHotbars: return fixes.SkipHiddenHotbars;
		case Fix::ParallelAnimTail: return fixes.ParallelAnimTail;
		case Fix::SplitCharacterCulling: return fixes.SplitCharacterCulling;
		case Fix::PerItemCullingClaims: return fixes.PerItemCullingClaims;
		case Fix::GatherUsedCommands: return fixes.GatherUsedCommands;
		default: throw std::out_of_range("CrowdFix::ConfigItemOf: invalid fix");
	}
}

void XivAlexander::Apps::MainApp::Features::CrowdFix::SetEnabled(Fix fix, bool enabled) {
	const auto lock = std::lock_guard(m_pImpl->DesiredMtx);
	m_pImpl->Desired[static_cast<size_t>(fix)] = enabled;
	m_pImpl->Pending[static_cast<size_t>(fix)] = true;
	m_pImpl->AnyPending = true;
}

bool XivAlexander::Apps::MainApp::Features::CrowdFix::IsEnabled(Fix fix) const {
	const auto lock = std::lock_guard(m_pImpl->DesiredMtx);
	return m_pImpl->Desired[static_cast<size_t>(fix)];
}

bool XivAlexander::Apps::MainApp::Features::CrowdFix::IsAvailable(Fix fix) const {
	return !m_pImpl->Unusable && m_pImpl->Fixes[static_cast<size_t>(fix)]->Available();
}

auto XivAlexander::Apps::MainApp::Features::CrowdFix::GetStatus(Fix fix) const -> FixStatus {
	if (m_pImpl->Unusable)
		return GetStatus();
	return m_pImpl->Fixes[static_cast<size_t>(fix)]->Status();
}

auto XivAlexander::Apps::MainApp::Features::CrowdFix::GetStatus() const -> FixStatus {
	if (m_pImpl->Unusable)
		return {FixState::Unavailable, *m_pImpl->Unusable};
	return {FixState::On};
}
