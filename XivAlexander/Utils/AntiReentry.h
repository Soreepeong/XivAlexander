#pragma once

#include <mutex>
#include <set>

namespace Utils {
	class AntiReentry {
		std::mutex m_lock;
		std::set<DWORD> m_tids;

	public:
		class Lock {
			AntiReentry& m_parent;
			bool m_reentered = false;

		public:
			explicit Lock(AntiReentry& parent)
				: m_parent(parent) {
				const auto tid = GetCurrentThreadId();

				std::lock_guard lock(m_parent.m_lock);
				m_reentered = m_parent.m_tids.find(tid) != m_parent.m_tids.end();
				if (!m_reentered)
					m_parent.m_tids.insert(tid);
			}

			Lock(const Lock&) = delete;
			Lock& operator=(const Lock&) = delete;
			Lock(Lock&& r) = delete;
			Lock& operator=(Lock&&) = delete;

			~Lock() {
				if (!m_reentered) {
					std::lock_guard lock(m_parent.m_lock);
					m_parent.m_tids.erase(GetCurrentThreadId());
				}
			}

			// True when this is the outermost entry on the current thread.
			operator bool() const {
				return !m_reentered;
			}
		};
	};
}
