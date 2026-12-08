#pragma once

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include <xivres/packed_stream.hotswap.h>
#include <xivres/sqpack.generator.h>

namespace XivAlexander::Misc {
	class Logger;
}

namespace XivAlexander::Apps::MainApp::Features::Modding {
	class FutureReservations {
	public:
		using Streams = std::map<xivres::path_spec, std::shared_ptr<const xivres::packed_stream>, xivres::path_spec::AllHashComparator>;

		FutureReservations();
		~FutureReservations();

		void Reserve(xivres::sqpack::generator& generator);

		/// Updates unplaced entries for \p packKeys and releases stand-ins no longer needed.
		void SetUnplaced(const std::set<std::string>& packKeys, Streams unplaced);

		/// \returns Stand-in path for \p pathSpec (allocating one if pending), or empty if none.
		std::string Find(const xivres::path_spec& pathSpec) const;

		/// Lends a stand-in in \p requested's pack for \p target, shared per (pack, target).
		std::string Lend(const xivres::path_spec& requested, const xivres::path_spec& target, const std::shared_ptr<const xivres::packed_stream>& stream) const;

		[[nodiscard]] bool HasStandIn(const xivres::path_spec& pathSpec, uint64_t size) const;

		static std::string PackKey(const xivres::path_spec& pathSpec);
		static std::string PackKey(const xivres::sqpack::generator& generator);

	private:
		using Slot = std::shared_ptr<xivres::hotswap_packed_stream>;
		using Pool = std::map<uint32_t, std::deque<Slot>>;

		std::string Install(const xivres::path_spec& pathSpec, const std::shared_ptr<const xivres::packed_stream>& stream) const;
		void Release(const xivres::path_spec& pathSpec) const;

		static std::pair<uint32_t, Slot> Take(Pool& pool, uint64_t size);

		const std::shared_ptr<Misc::Logger> m_logger;

		mutable std::mutex m_mtx;
		mutable std::map<std::string, Pool> m_pools;
		mutable std::map<xivres::path_spec, std::pair<uint32_t, Slot>, xivres::path_spec::AllHashComparator> m_held;
		mutable Streams m_pending;

		mutable std::map<std::string, std::pair<uint32_t, Slot>> m_lent;
	};
}
