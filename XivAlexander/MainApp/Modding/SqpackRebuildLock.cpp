#include "pch.h"
#include "MainApp/Modding/SqpackRebuildLock.h"

namespace XivAlexander::Apps::MainApp::Features::Modding {
	SqpackRebuildLock::ReadGuard::ReadGuard(SqpackRebuildLock& owner)
		: m_owner(&owner)
		, m_lock(owner.m_rwLock) {
		m_owner->m_lastRequestTimestamp.store(GetTickCount64(), std::memory_order_release);
		m_owner->m_requestEvent.Set();
	}

	SqpackRebuildLock::ReadGuard::~ReadGuard() {
		m_owner->m_lastRequestTimestamp.store(GetTickCount64(), std::memory_order_release);
		m_owner->m_requestEvent.Set();
	}

	SqpackRebuildLock::ReadGuard SqpackRebuildLock::BeginRead() {
		return ReadGuard(*this);
	}

	xivres::util::on_dtor SqpackRebuildLock::Hold() {
		constexpr uint64_t QuietPeriodMs = 100;
		while (true) {
			m_requestEvent.Reset();
			const auto last = m_lastRequestTimestamp.load(std::memory_order_acquire);
			const auto now = GetTickCount64();
			if (last != 0 && now < last + QuietPeriodMs) {
				(void)m_requestEvent.Wait(static_cast<DWORD>(last + QuietPeriodMs - now));
				continue;
			}

			std::unique_lock lock(m_rwLock);
			const auto lockedLast = m_lastRequestTimestamp.load(std::memory_order_acquire);
			if (lockedLast == 0 || GetTickCount64() >= lockedLast + QuietPeriodMs) {
				lock.release();
				return xivres::util::on_dtor([this] { m_rwLock.unlock(); });
			}
		}
	}
}
