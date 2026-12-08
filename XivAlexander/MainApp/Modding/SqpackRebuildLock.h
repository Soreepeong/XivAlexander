#pragma once

#include <atomic>
#include <shared_mutex>

#include <xivres/util.on_dtor.h>

#include "Utils/Win32/Handle.h"

namespace XivAlexander::Apps::MainApp::Features::Modding {
	class SqpackRebuildLock {
		std::shared_mutex m_rwLock;
		std::atomic<uint64_t> m_lastRequestTimestamp = 0;
		Utils::Win32::Event m_requestEvent = Utils::Win32::Event::Create();

	public:
		class ReadGuard {
			SqpackRebuildLock* m_owner;
			std::shared_lock<std::shared_mutex> m_lock;

		public:
			explicit ReadGuard(SqpackRebuildLock& owner);
			ReadGuard(const ReadGuard&) = delete;
			ReadGuard& operator=(const ReadGuard&) = delete;
			~ReadGuard();
		};

		[[nodiscard]] ReadGuard BeginRead();
		[[nodiscard]] xivres::util::on_dtor Hold();
	};
}
