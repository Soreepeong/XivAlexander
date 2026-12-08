#include "pch.h"
#include "SocketHook.h"

#include <xivres/network.h>
#include "Game/Oodle.h"
#include <xivres/util.zlib_wrapper.h>

#include "MainApp/App.h"
#include "Config.h"
#include "Misc/IcmpPingTracker.h"
#include "Misc/Logger.h"
#include "resource.h"

using namespace xivres::network;

class XivAlexander::Apps::MainApp::Features::SingleConnection::SingleStream {
	Misc::Logger& m_logger;
	const std::string m_name;
	xivres::util::zlib_deflater m_deflater;
	xivres::util::zlib_inflater m_inflater;
	Game::Oodle::Oodler m_oodler, m_unoodler;

	std::vector<uint8_t> m_buffer{};
	size_t m_pointer = 0;

public:
	class SingleStreamWriter {
		SingleStream& m_stream;
		const size_t m_offset;
		size_t m_commitLength = 0;

	public:
		SingleStreamWriter(SingleStream& stream)
			: m_stream(stream)
			, m_offset(stream.m_buffer.size()) {
		}

		template<typename T>
		T* Allocate(size_t length) {
			m_stream.m_buffer.resize(m_offset + m_commitLength + length);
			return reinterpret_cast<T*>(&m_stream.m_buffer[m_offset + m_commitLength]);
		}

		size_t Write(size_t length) {
			m_commitLength += length;
			return length;
		}

		~SingleStreamWriter() {  // NOLINT(bugprone-exception-escape)
			m_stream.m_buffer.resize(m_offset + m_commitLength);
		}
	};

	SingleStream(Misc::Logger& logger, std::string name, const Game::Oodle::OodleModule& oodleModule, bool oodleTcp)
		: m_logger(logger)
		, m_name(std::move(name))
		, m_oodler(oodleModule, oodleTcp ? Game::Oodle::Transport::Tcp : Game::Oodle::Transport::Udp)
		, m_unoodler(oodleModule, oodleTcp ? Game::Oodle::Transport::Tcp : Game::Oodle::Transport::Udp) {
	}

	SingleStreamWriter Write() {
		return { *this };
	}

	void Write(const void* buf, size_t length) {
		const auto uint8buf = static_cast<const uint8_t*>(buf);
		m_buffer.insert(m_buffer.end(), uint8buf, uint8buf + length);
	}

	template<typename T, typename = std::enable_if_t<std::is_standard_layout_v<T>>>
	void Write(const T& data) {
		Write(&data, sizeof data);
	}

	template<typename T = uint8_t, typename = std::enable_if_t<std::is_standard_layout_v<T>>>
	void Write(const std::span<T>& data) {
		Write(data.data(), data.size_bytes());
	}

	template<typename T = uint8_t, typename = std::enable_if_t<std::is_standard_layout_v<T>>>
	[[nodiscard]] std::span<const T> Peek(size_t count = SIZE_MAX) const {
		if (m_buffer.empty())
			return {};
		return {
			reinterpret_cast<const T*>(&m_buffer[m_pointer]),
			count == SIZE_MAX ? (m_buffer.size() - m_pointer) / sizeof(T) : count
		};
	}

	template<typename T = uint8_t, typename = std::enable_if_t<std::is_standard_layout_v<T>>>
	void Consume(size_t count) {
		m_pointer += count * sizeof(T);
		if (m_pointer == m_buffer.size()) {
			m_buffer.clear();
			m_pointer = 0;
		} else if (m_pointer > m_buffer.size()) {
			m_buffer.clear();
			m_pointer = 0;
			m_logger.Log(LogCategory::SocketHook, "SingleStream: overconsuming", LogLevel::Warning);
		}
	}

	template<typename T, typename = std::enable_if_t<std::is_standard_layout_v<T>>>
	size_t Read(T* buf, size_t count) {
		count = std::min(count, (m_buffer.size() - m_pointer) / sizeof(T));
		std::memcpy(buf, &m_buffer[m_pointer], count * sizeof(T));
		Consume<T>(count);
		return count;
	}

	template<typename T = uint8_t, typename = std::enable_if_t<std::is_standard_layout_v<T>>>
	[[nodiscard]] size_t Available() const {
		return (m_buffer.size() - m_pointer) / sizeof(T);
	}

	enum class TunnelAction {
		Keep,
		Drop,
		Hold,
	};

	using TunnelHandler = std::function<TunnelAction(message*)>;

private:
	// The decoders' state has moved past a decoded bundle, so its messages are kept until all are handled.
	struct PendingBundle {
		std::vector<uint8_t> Raw;
		std::vector<std::vector<uint8_t>> Messages;
		size_t Next = 0;
		bool Held = false;
	};

	std::optional<PendingBundle> m_pending;

public:
	[[nodiscard]] bool HasPending() const {
		return m_pending.has_value();
	}

	[[nodiscard]] bool IsHolding() const {
		return m_pending && m_pending->Held;
	}

	// Keeps or drops the held message so the next tunnel resumes at the following message.
	void ReleaseHeld(HeldOutgoingAction action) {
		if (!IsHolding())
			return;
		if (action == HeldOutgoingAction::Drop)
			reinterpret_cast<message*>(m_pending->Messages[m_pending->Next].data())->Length = 0;
		m_pending->Next++;
		m_pending->Held = false;
	}

	void TunnelXivStream(SingleStream& target, const TunnelHandler& handler) {
		while (true) {
			if (m_pending) {
				if (!FinishPending(target, handler))
					break;
				continue;
			}

			auto buf = Peek();
			if (buf.empty())
				break;

			if (const auto trash = bundle::extract_front_trash(buf); !trash.empty()) {
				target.Write(trash);
				Consume(trash.size_bytes());
				buf = buf.subspan(trash.size_bytes());
			}

			// Incomplete header
			if (buf.size_bytes() < sizeof bundle_header)
				break;

			const auto* pGamePacket = reinterpret_cast<const bundle*>(buf.data());

			// Invalid TotalLength
			if (pGamePacket->TotalLength == 0) {
				target.Write(buf.subspan(0, 1));
				Consume(1);
				continue;
			}

			// Incomplete data
			if (buf.size_bytes() < pGamePacket->TotalLength)
				break;

			try {
				auto messages = pGamePacket->get_messages(
					[this](std::span<const uint8_t> src) { return m_inflater(src); },
					[this](std::span<const uint8_t> src, size_t decodedLength) { return m_unoodler.Decode(src, decodedLength); });
				m_pending.emplace(PendingBundle{
					.Raw = std::vector<uint8_t>(buf.begin(), buf.begin() + pGamePacket->TotalLength),
					.Messages = std::move(messages),
				});
			} catch (const std::exception& e) {
				m_logger.Format<LogLevel::Warning>(LogCategory::SocketHook, "{}: Error: {}\n{}", m_name, e.what(), pGamePacket->represent());
				target.Write(pGamePacket, pGamePacket->TotalLength);
			}

			Consume(pGamePacket->TotalLength);
		}
	}

private:
	// Returns false while a handler holds a message in the pending bundle.
	bool FinishPending(SingleStream& target, const TunnelHandler& handler) {
		auto& pending = *m_pending;
		// Wait for ReleaseHeld before resuming so handlers are not invoked twice.
		if (pending.Held)
			return false;
		for (; pending.Next < pending.Messages.size(); pending.Next++) {
			const auto pMessage = reinterpret_cast<message*>(pending.Messages[pending.Next].data());
			if (!pMessage->Length)
				continue;
			auto action = TunnelAction::Keep;
			try {
				action = handler(pMessage);
			} catch (const std::exception& e) {
				m_logger.Format<LogLevel::Warning>(LogCategory::SocketHook, "{}: Handler error: {}", m_name, e.what());
			}
			switch (action) {
				case TunnelAction::Keep:
					break;
				case TunnelAction::Drop:
					pMessage->Length = 0;
					break;
				case TunnelAction::Hold:
					pending.Held = true;
					return false;
			}
		}

		const auto* pGamePacket = reinterpret_cast<const bundle*>(pending.Raw.data());
		try {
			auto header = static_cast<bundle_header>(*pGamePacket);
			header.TotalLength = static_cast<uint32_t>(sizeof bundle_header);
			header.MessageCount = 0;
			header.DecodedBodyLength = 0;

			std::vector<uint8_t> body;
			for (const auto& msg : pending.Messages) {
				if (const auto length = reinterpret_cast<const message*>(msg.data())->Length) {
					header.DecodedBodyLength += length;
					header.MessageCount += 1;
					body.insert(body.end(), msg.begin(), msg.end());
				}
			}

			std::span<uint8_t> encoded;
			switch (header.CompressionType) {
				case compression_type::None:
					encoded = { body };
					break;
				case compression_type::Deflate:
					encoded = m_deflater(body);
					break;
				case compression_type::Oodle:
					encoded = m_oodler.Encode(body);
					break;
				default:
					throw std::runtime_error("Unsupported compression method");
			}

			header.TotalLength += static_cast<uint32_t>(encoded.size());
			target.Write(&header, sizeof bundle_header);
			target.Write(encoded);
		} catch (const std::exception& e) {
			m_logger.Format<LogLevel::Warning>(LogCategory::SocketHook, "{}: Error: {}\n{}", m_name, e.what(), pGamePacket->represent());
			target.Write(pending.Raw.data(), pending.Raw.size());
		}
		m_pending.reset();
		return true;
	}
};

struct XivAlexander::Apps::MainApp::Features::SingleConnection::Implementation {
	SingleConnection& SingleConnection;
	SocketHook& SocketHook;
	std::atomic_bool Detaching = false;

	std::map<size_t, std::vector<MessageMangler>> IncomingHandlers{};
	std::map<size_t, std::vector<MessageMangler>> OutgoingHandlers{};
	std::map<size_t, std::vector<OutgoingInspector>> OutgoingInspectors{};

	std::deque<uint64_t> KeepAliveRequestTimestampsUs{};
	std::deque<uint64_t> ObservedServerResponseList{};
	std::deque<int64_t> ObservedConnectionLatencyList{};

	SingleStream RecvRaw;
	SingleStream RecvProcessed;
	SingleStream SendRaw;
	SingleStream SendProcessed;

	mutable std::mutex AddressMtx;
	sockaddr_storage LocalAddress = { AF_UNSPEC };
	sockaddr_storage RemoteAddress = { AF_UNSPEC };

	xivres::util::on_dtor PingTrackKeeper;

	mutable std::atomic<int> IoctlTcpInfoFailureCount{0};
	uint64_t NextTcpDelaySetAttempt = 0;

	Implementation(Features::SingleConnection& singleConnection, Features::SocketHook& socketHook);

	[[nodiscard]] std::pair<sockaddr_storage, sockaddr_storage> GetAddresses() const {
		const auto lock = std::lock_guard(AddressMtx);
		return {LocalAddress, RemoteAddress};
	}

	void SetTCPDelay() {
		if (NextTcpDelaySetAttempt > GetTickCount64())
			return;

		DWORD buf = 0, cb = 0;

		// SIO_TCP_SET_ACK_FREQUENCY: Controls ACK delay every x ACK. Default delay is 40 or 200ms. Default value is 2 ACKs, set to 1 to disable ACK delay.
		int freq = 1;
		if (SOCKET_ERROR == WSAIoctl(SingleConnection.m_socket, SIO_TCP_SET_ACK_FREQUENCY, &freq, sizeof freq, &buf, sizeof buf, &cb, nullptr, nullptr)) {
			NextTcpDelaySetAttempt = GetTickCount64() + 1000;
			throw Utils::Win32::Error(WSAGetLastError(), "WSAIoctl(SIO_TCP_SET_ACK_FREQUENCY, 1, 0)");
		}

		// TCP_NODELAY: if enabled, sends packets as soon as possible instead of waiting for ACK or large packet.
		int optval = 1;
		if (SOCKET_ERROR == setsockopt(SingleConnection.m_socket, SOL_SOCKET, TCP_NODELAY, reinterpret_cast<char*>(&optval), sizeof optval)) {
			NextTcpDelaySetAttempt = GetTickCount64() + 1000;
			throw Utils::Win32::Error(WSAGetLastError(), "setsockopt(TCP_NODELAY, 1)");
		}

		NextTcpDelaySetAttempt = GetTickCount64();
	}

	void ResolveAddresses();

	void AttemptReceive() {
		if (auto write = RecvRaw.Write();
			!write.Write(std::max(0, SocketHook.recv.bridge(SingleConnection.m_socket, write.Allocate<char>(65536), 65536, 0))))
			return;

		ProcessRecvData();
	}

	void AttemptSend() {
		const auto data = SendProcessed.Peek<char>();
		if (data.empty())
			return;

		const auto sent = SocketHook.send.bridge(SingleConnection.m_socket, data.data(), static_cast<int>(data.size_bytes()), 0);
		if (sent == SOCKET_ERROR)
			return;

		SendProcessed.Consume(sent);
	}

	void ProcessRecvData() {
		RecvRaw.TunnelXivStream(RecvProcessed, [&](auto* pMessage) {
			using enum SingleStream::TunnelAction;
			auto use = true;

			switch (pMessage->Type) {
				case message_type::ServerKeepAlive:
					if (!KeepAliveRequestTimestampsUs.empty()) {
						int64_t delayUs;
						do {
							delayUs = static_cast<int64_t>(Utils::QpcUs() - KeepAliveRequestTimestampsUs.front());
							KeepAliveRequestTimestampsUs.pop_front();
						} while (!KeepAliveRequestTimestampsUs.empty() && delayUs > 5000000);

						// Add statistics sample
						SingleConnection.ApplicationLatencyUs.AddValue(delayUs);
						if (const auto latency = SingleConnection.FetchSocketLatencyUs())
							SingleConnection.SocketLatencyUs.AddValue(*latency);
					}
					break;

				case message_type::Ipc:
					for (const auto& cbs : IncomingHandlers) {
						for (const auto& cb : cbs.second) {
							use &= cb(pMessage);
						}
					}
			}

			return use ? Keep : Drop;
			});
	}

	void ProcessSendData() {
		SendRaw.TunnelXivStream(SendProcessed, [&](auto* pMessage) {
			using enum SingleStream::TunnelAction;
			auto use = true;

			switch (pMessage->Type) {
				case message_type::ClientKeepAlive:
					KeepAliveRequestTimestampsUs.push_back(Utils::QpcUs());
					break;

				case message_type::Ipc:
					for (const auto& cbs : OutgoingHandlers) {
						for (const auto& cb : cbs.second) {
							use &= cb(pMessage);
						}
					}
					if (!use)
						return Drop;
					for (const auto& cbs : OutgoingInspectors) {
						for (const auto& cb : cbs.second) {
							if (cb(pMessage) == OutgoingVerdict::Hold)
								return Hold;
						}
					}
			}

			return use ? Keep : Drop;
			});
	}

	bool CanCompleteDetach() const {
		return !RecvRaw.Available() && !RecvProcessed.Available() && !RecvRaw.HasPending()
			&& !SendRaw.Available() && !SendProcessed.Available() && !SendRaw.HasPending()
			&& Detaching;
	}
};

struct XivAlexander::Apps::MainApp::Features::SocketHook::Implementation {
	const std::shared_ptr<Config> Config;
	SocketHook& SocketHook;
	App& App;
	const DWORD GameMainThreadId;
	Misc::IcmpPingTracker PingTracker;
	mutable std::mutex SocketsMtx;
	std::map<SOCKET, std::unique_ptr<SingleConnection>> Sockets;
	std::set<SOCKET> NonGameSockets;
	std::vector<std::pair<uint32_t, uint32_t>> AllowedIpRange;
	std::vector<std::pair<uint32_t, uint32_t>> AllowedPortRange;
	xivres::util::on_dtor::multi Cleanup;

	Game::Oodle::OodleModule OodleModule;

	Implementation(Features::SocketHook& socketHook, MainApp::App& app)
		: Config(Config::Acquire())
		, SocketHook(socketHook)
		, App(app)
		, GameMainThreadId(app.GetGameWindowThreadId()) {
		auto reparse = [this]() {
			ParseTakeOverAddresses();
			SocketHook.ReleaseSockets();
		};
		Cleanup += Config->Game.Server_IpRange.OnChange(reparse);
		Cleanup += Config->Game.Server_PortRange.OnChange(reparse);
		Cleanup += Config->Runtime.Socket.TakeOverAllAddresses.OnChange(reparse);
		Cleanup += Config->Runtime.Socket.TakeOverPrivateAddresses.OnChange(reparse);
		Cleanup += Config->Runtime.Socket.TakeOverLoopbackAddresses.OnChange(reparse);
		Cleanup += Config->Runtime.Socket.TakeOverAllPorts.OnChange(reparse);
		ParseTakeOverAddresses();
	}

	~Implementation() = default;

	void ParseTakeOverAddresses() {
		const auto& game = Config->Game;
		const auto& runtime = Config->Runtime;
		try {
			AllowedIpRange = Utils::ParseIpRange(game.Server_IpRange, runtime.Socket.TakeOverAllAddresses, runtime.Socket.TakeOverPrivateAddresses, runtime.Socket.TakeOverLoopbackAddresses);
		} catch (const std::exception& e) {
			SocketHook.m_logger->Format<LogLevel::Error>(LogCategory::SocketHook, e.what());
		}
		try {
			AllowedPortRange = Utils::ParsePortRange(game.Server_PortRange, runtime.Socket.TakeOverAllPorts);
		} catch (const std::exception& e) {
			SocketHook.m_logger->Format<LogLevel::Error>(LogCategory::SocketHook, e.what());
		}
	}

	enum class TestRemoteAddressResult {
		Pass = 0,
		RegisterIgnore = 1,
		TakeOver = 2,
	};

	TestRemoteAddressResult TestRemoteAddressAndLog(SOCKET s) {
		sockaddr_in addr{};
		int namelen = sizeof addr;
		if (0 != getpeername(s, reinterpret_cast<sockaddr*>(&addr), &namelen))
			return TestRemoteAddressResult::Pass;  // Not interested if not connected yet

		if (addr.sin_family != AF_INET) {
			SocketHook.m_logger->Format(LogCategory::SocketHook, Config->Runtime.GetLangId(), IDS_SOCKETHOOK_SOCKET_IGNORED_NOT_IPV4, s);
			return TestRemoteAddressResult::RegisterIgnore;
		}

		if (!AllowedIpRange.empty()) {
			const uint32_t ip = ntohl(addr.sin_addr.s_addr);
			bool pass = false;
			for (const auto& range : AllowedIpRange) {
				if (range.first <= ip && ip <= range.second) {
					pass = true;
					break;
				}
			}
			if (!pass) {
				SocketHook.m_logger->Format(LogCategory::SocketHook, Config->Runtime.GetLangId(), IDS_SOCKETHOOK_SOCKET_IGNORED_IP, s, Utils::ToString(addr));
				return TestRemoteAddressResult::RegisterIgnore;
			}
		}
		if (!AllowedPortRange.empty()) {
			const uint16_t port = ntohs(addr.sin_port);
			bool pass = false;
			for (const auto& range : AllowedPortRange) {
				if (range.first <= port && port <= range.second) {
					pass = true;
					break;
				}
			}
			if (!pass) {
				SocketHook.m_logger->Format(LogCategory::SocketHook, Config->Runtime.GetLangId(), IDS_SOCKETHOOK_SOCKET_IGNORED_PORT, s, Utils::ToString(addr));
				return TestRemoteAddressResult::RegisterIgnore;
			}
		}
		return TestRemoteAddressResult::TakeOver;
	}

	SingleConnection* FindOrCreateSingleConnection(SOCKET s, bool existingOnly = false) {
		SingleConnection* existing = nullptr;
		{
			const auto lock = std::lock_guard(SocketsMtx);
			if (const auto found = Sockets.find(s); found != Sockets.end())
				existing = found->second.get();
			else if (SocketHook.m_unloading || existingOnly || NonGameSockets.contains(s))
				return nullptr;
		}
		if (existing) {
			existing->ResolveAddresses();
			return existing;
		}

		switch (TestRemoteAddressAndLog(s)) {
			case TestRemoteAddressResult::Pass:
				return nullptr;
			case TestRemoteAddressResult::RegisterIgnore: {
				const auto lock = std::lock_guard(SocketsMtx);
				NonGameSockets.emplace(s);
				return nullptr;
			}
			case TestRemoteAddressResult::TakeOver:
				break;
		}

		auto conn = std::make_unique<SingleConnection>(SocketHook, s);
		const auto ptr = conn.get();
		{
			const auto lock = std::lock_guard(SocketsMtx);
			Sockets.emplace(s, std::move(conn));
		}
		SocketHook.OnSocketFound(*ptr);
		return ptr;
	}

	void CleanupSocket(SOCKET s) {
		SingleConnection* ptr = nullptr;
		{
			const auto lock = std::lock_guard(SocketsMtx);
			if (const auto it = Sockets.find(s); it != Sockets.end())
				ptr = it->second.get();
		}
		if (!ptr)
			return;
		SocketHook.OnSocketGone(*ptr);
		std::unique_ptr<SingleConnection> removed;
		{
			const auto lock = std::lock_guard(SocketsMtx);
			if (const auto it = Sockets.find(s); it != Sockets.end()) {
				removed = std::move(it->second);
				Sockets.erase(it);
			}
		}
	}
};

void XivAlexander::Apps::MainApp::Features::SingleConnection::Implementation::ResolveAddresses() {
	sockaddr_storage local{}, remote{};
	bool localChanged = false;
	bool remoteChanged = false;
	sockaddr_storage currentLocal{}, currentRemote{};

	socklen_t addrlen = sizeof local;
	const auto hasLocal = 0 == getsockname(SingleConnection.m_socket, reinterpret_cast<sockaddr*>(&local), &addrlen);
	addrlen = sizeof remote;
	const auto hasRemote = 0 == getpeername(SingleConnection.m_socket, reinterpret_cast<sockaddr*>(&remote), &addrlen);

	{
		const auto lock = std::lock_guard(AddressMtx);
		if (hasLocal && Utils::CompareSockaddr(&LocalAddress, &local)) {
			LocalAddress = local;
			localChanged = true;
		}
		if (hasRemote && Utils::CompareSockaddr(&RemoteAddress, &remote)) {
			RemoteAddress = remote;
			remoteChanged = true;
		}
		currentLocal = LocalAddress;
		currentRemote = RemoteAddress;
	}

	if (localChanged) {
		SocketHook.m_logger->Format(LogCategory::SocketHook, "{:x}: Local={}", SingleConnection.m_socket, Utils::ToString(local));

		// Set TCP delay here because SIO_TCP_SET_ACK_FREQUENCY seems to work only when localAddress is not 0.0.0.0.
		if (SocketHook.m_pImpl->Config->Runtime.Socket.ReducePacketDelay && reinterpret_cast<sockaddr_in*>(&local)->sin_addr.s_addr != INADDR_ANY) {
			try {
				SetTCPDelay();
			} catch (const Utils::Win32::Error&) {
				// don't print error
			}
		}
	}
	if (remoteChanged)
		SocketHook.m_logger->Format(LogCategory::SocketHook, "{:x}: Remote={}", SingleConnection.m_socket, Utils::ToString(remote));

	const auto& local4 = *reinterpret_cast<const sockaddr_in*>(&currentLocal);
	const auto& remote4 = *reinterpret_cast<const sockaddr_in*>(&currentRemote);
	if (local4.sin_family == AF_INET && remote4.sin_family == AF_INET && local4.sin_addr.s_addr && remote4.sin_addr.s_addr && !PingTrackKeeper)
		PingTrackKeeper = SocketHook.m_pImpl->PingTracker.Track(
			local4.sin_addr,
			remote4.sin_addr
		);
}

XivAlexander::Apps::MainApp::Features::SingleConnection::Implementation::Implementation(Features::SingleConnection& singleConnection, Features::SocketHook& socketHook)
	: SingleConnection(singleConnection)
	, SocketHook(socketHook)
	, RecvRaw(*socketHook.m_logger, "S2C_Raw", socketHook.m_pImpl->OodleModule, socketHook.m_pImpl->Config->Game.Common_UseOodleTcp)
	, RecvProcessed(*socketHook.m_logger, "S2C_Processed", socketHook.m_pImpl->OodleModule, socketHook.m_pImpl->Config->Game.Common_UseOodleTcp)
	, SendRaw(*socketHook.m_logger, "C2S_Raw", socketHook.m_pImpl->OodleModule, socketHook.m_pImpl->Config->Game.Common_UseOodleTcp)
	, SendProcessed(*socketHook.m_logger, "C2S_Processed", socketHook.m_pImpl->OodleModule, socketHook.m_pImpl->Config->Game.Common_UseOodleTcp) {
	socketHook.m_logger->Format(LogCategory::SocketHook, socketHook.m_pImpl->Config->Runtime.GetLangId(), IDS_SOCKETHOOK_SOCKET_FOUND, SingleConnection.m_socket);
	ResolveAddresses();
}

XivAlexander::Apps::MainApp::Features::SingleConnection::SingleConnection(SocketHook& hook, SOCKET s)
	: m_socket(s)
	, m_pImpl(std::make_unique<Implementation>(*this, hook)) {
}

XivAlexander::Apps::MainApp::Features::SingleConnection::~SingleConnection() = default;

void XivAlexander::Apps::MainApp::Features::SingleConnection::AddIncomingFFXIVMessageHandler(void* token, MessageMangler cb) {
	m_pImpl->IncomingHandlers[reinterpret_cast<size_t>(token)].emplace_back(std::move(cb));
}

void XivAlexander::Apps::MainApp::Features::SingleConnection::AddOutgoingFFXIVMessageHandler(void* token, MessageMangler cb) {
	m_pImpl->OutgoingHandlers[reinterpret_cast<size_t>(token)].emplace_back(std::move(cb));
}

void XivAlexander::Apps::MainApp::Features::SingleConnection::AddOutgoingFFXIVMessageInspector(void* token, OutgoingInspector cb) {
	m_pImpl->OutgoingInspectors[reinterpret_cast<size_t>(token)].emplace_back(std::move(cb));
}

void XivAlexander::Apps::MainApp::Features::SingleConnection::RemoveMessageHandlers(void* token) {
	m_pImpl->IncomingHandlers.erase(reinterpret_cast<size_t>(token));
	m_pImpl->OutgoingHandlers.erase(reinterpret_cast<size_t>(token));
	m_pImpl->OutgoingInspectors.erase(reinterpret_cast<size_t>(token));
}

bool XivAlexander::Apps::MainApp::Features::SingleConnection::IsHoldingOutgoing() const {
	return m_pImpl->SendRaw.IsHolding();
}

void XivAlexander::Apps::MainApp::Features::SingleConnection::ReleaseHeldOutgoing(HeldOutgoingAction action) {
	if (!m_pImpl->SendRaw.IsHolding())
		return;
	m_pImpl->SendRaw.ReleaseHeld(action);
	m_pImpl->ProcessSendData();
	m_pImpl->AttemptSend();
}

void XivAlexander::Apps::MainApp::Features::SingleConnection::ResolveAddresses() {
	m_pImpl->ResolveAddresses();
}

std::optional<int64_t> XivAlexander::Apps::MainApp::Features::SingleConnection::FetchSocketLatencyUs() {
	// Give up after 5 consecutive failures on measuring socket latency
	if (m_pImpl->IoctlTcpInfoFailureCount >= 5)
		return {};

	TCP_INFO_v0 info{};
	DWORD tcpInfoVersion = 0, cb = 0;
	if (0 != WSAIoctl(m_socket, SIO_TCP_INFO, &tcpInfoVersion, sizeof tcpInfoVersion, &info, sizeof info, &cb, nullptr, nullptr)) {
		const auto err = WSAGetLastError();
		m_pImpl->SocketHook.m_logger->Format<LogLevel::Info>(LogCategory::SocketHook, "{:x}: WSAIoctl SIO_TCP_INFO v0: {:08x} ({})", m_socket,
			err, Utils::Win32::FormatWindowsErrorMessage(err));
		m_pImpl->IoctlTcpInfoFailureCount++;
		return {};

	} else if (cb != sizeof info) {
		m_pImpl->SocketHook.m_logger->Format<LogLevel::Warning>(LogCategory::SocketHook, "{:x}: WSAIoctl SIO_TCP_INFO v0: buffer size mismatch ({} != {})", m_socket, cb, sizeof info);
		m_pImpl->IoctlTcpInfoFailureCount++;
		return {};

	} else {
		const auto latency = static_cast<int64_t>(info.RttUs);
		SocketLatencyUs.AddValue(latency);
		return std::make_optional(latency);
	}
};

const Utils::NumericStatisticsTracker* XivAlexander::Apps::MainApp::Features::SingleConnection::GetPingLatencyTrackerUs() const {
	const auto [localAddr, remoteAddr] = m_pImpl->GetAddresses();
	if (localAddr.ss_family != AF_INET || remoteAddr.ss_family != AF_INET)
		return nullptr;
	const auto& local = *reinterpret_cast<const sockaddr_in*>(&localAddr);
	const auto& remote = *reinterpret_cast<const sockaddr_in*>(&remoteAddr);
	if (!local.sin_addr.s_addr || !remote.sin_addr.s_addr)
		return nullptr;
	return m_pImpl->SocketHook.m_pImpl->PingTracker.GetTrackerUs(local.sin_addr, remote.sin_addr);
}

XivAlexander::Apps::MainApp::Features::SocketHook::SocketHook(App & app)
	: m_logger(Misc::Logger::Acquire())
	, OnSocketFound([this](const auto& cb) {
		if (!m_pImpl)
			return;
		const auto lock = std::lock_guard(m_pImpl->SocketsMtx);
		for (const auto& val : m_pImpl->Sockets | std::views::values)
			cb(*val);
	}) {

	m_hThreadSetupHook = Utils::Win32::Thread(L"SocketHook::SocketHook/WaitGameWindow", [this, &app]() {
		m_logger->Log(LogCategory::SocketHook, "Waiting for game window to stabilize before setting up redirecting network operations.");
		app.RunOnGameLoop([&]() {
			m_pImpl = std::make_unique<Implementation>(*this, app);

			if (m_unloading)
				return;

			void(Utils::Win32::Thread(L"SocketHook::SocketHook/InitRunner", [this, &app]() {
				if (!m_pImpl->OodleModule.ErrorStep.empty())
					m_logger->Format<LogLevel::Warning>(LogCategory::SocketHook, "Oodle signatures could not be found: {}", m_pImpl->OodleModule.ErrorStep);
				Game::Oodle::Oodler(m_pImpl->OodleModule, Game::Oodle::Transport::Tcp);

				app.RunOnGameLoop([&]() {
					try {
						m_pImpl->Cleanup += std::move(socket.SetHook([&](_In_ int af, _In_ int type, _In_ int protocol) {
							const auto result = socket.bridge(af, type, protocol);
							if (GetCurrentThreadId() == m_pImpl->GameMainThreadId) {
								m_logger->Format(LogCategory::SocketHook, "{:x}: API(socket)", result);
								m_pImpl->FindOrCreateSingleConnection(result);
							}
							return result;
							}).wrap([&app](auto fn) { app.RunOnGameLoop(std::move(fn)); }));

						m_pImpl->Cleanup += std::move(closesocket.SetHook([&](SOCKET s) {
							if (GetCurrentThreadId() != m_pImpl->GameMainThreadId)
								return closesocket.bridge(s);

							m_pImpl->CleanupSocket(s);
							m_logger->Format(LogCategory::SocketHook, "{:x}: API(closesocket)", s);
							{
								const auto lock = std::lock_guard(m_pImpl->SocketsMtx);
								m_pImpl->NonGameSockets.erase(s);
							}
							return closesocket.bridge(s);
							}).wrap([&app](auto fn) { app.RunOnGameLoop(std::move(fn)); }));

						m_pImpl->Cleanup += std::move(send.SetHook([&](SOCKET s, const char* buf, int len, int flags) {
							if (GetCurrentThreadId() != m_pImpl->GameMainThreadId)
								return send.bridge(s, buf, len, flags);

							const auto conn = m_pImpl->FindOrCreateSingleConnection(s);
							if (conn == nullptr)
								return send.bridge(s, buf, len, flags);

							conn->m_pImpl->SendRaw.Write(buf, len);
							conn->m_pImpl->ProcessSendData();
							conn->m_pImpl->AttemptSend();
							return len;
							}).wrap([&app](auto fn) { app.RunOnGameLoop(std::move(fn)); }));

						m_pImpl->Cleanup += std::move(recv.SetHook([&](SOCKET s, char* buf, int len, int flags) {
							if (GetCurrentThreadId() != m_pImpl->GameMainThreadId)
								return recv.bridge(s, buf, len, flags);

							const auto conn = m_pImpl->FindOrCreateSingleConnection(s);
							if (conn == nullptr)
								return recv.bridge(s, buf, len, flags);

							conn->m_pImpl->AttemptReceive();

							const auto result = conn->m_pImpl->RecvProcessed.Read(reinterpret_cast<uint8_t*>(buf), len);
							if (conn->m_pImpl->CanCompleteDetach())
								m_pImpl->CleanupSocket(s);

							return static_cast<int>(result);
							}).wrap([&app](auto fn) { app.RunOnGameLoop(std::move(fn)); }));

						m_pImpl->Cleanup += std::move(select.SetHook([&](int nfds, fd_set* readfds, fd_set* writefds, fd_set* exceptfds, const timeval* timeout) {
							if (GetCurrentThreadId() != m_pImpl->GameMainThreadId)
								return select.bridge(nfds, readfds, writefds, exceptfds, timeout);

							const fd_set readfds_original = *readfds;
							fd_set readfds_temp = *readfds;

							select.bridge(nfds, &readfds_temp, writefds, exceptfds, timeout);

							FD_ZERO(readfds);
							for (size_t i = 0; i < readfds_original.fd_count; ++i) {
								const auto s = readfds_original.fd_array[i];
								const auto conn = m_pImpl->FindOrCreateSingleConnection(s);
								if (conn == nullptr) {
									if (FD_ISSET(s, &readfds_temp))
										FD_SET(s, readfds);
									continue;
								}

								if (FD_ISSET(s, &readfds_temp))
									conn->m_pImpl->AttemptReceive();

								if (conn->m_pImpl->RecvProcessed.Available())
									FD_SET(s, readfds);

								if (conn->m_pImpl->CanCompleteDetach())
									m_pImpl->CleanupSocket(s);
							}

							std::vector<std::pair<SOCKET, SingleConnection*>> activeSockets;
							{
								const auto lock = std::lock_guard(m_pImpl->SocketsMtx);
								activeSockets.reserve(m_pImpl->Sockets.size());
								for (const auto& [sock, conn] : m_pImpl->Sockets)
									activeSockets.emplace_back(sock, conn.get());
							}
							for (const auto& [sock, conn] : activeSockets) {
								conn->m_pImpl->AttemptSend();

								if (conn->m_pImpl->CanCompleteDetach())
									m_pImpl->CleanupSocket(sock);
							}

							return static_cast<int>((readfds ? readfds->fd_count : 0) +
								(writefds ? writefds->fd_count : 0) +
								(exceptfds ? exceptfds->fd_count : 0));
							}).wrap([&app](auto fn) { app.RunOnGameLoop(std::move(fn)); }));

						m_pImpl->Cleanup += std::move(connect.SetHook([&](SOCKET s, const sockaddr* name, int namelen) {
							if (GetCurrentThreadId() != m_pImpl->GameMainThreadId)
								return connect.bridge(s, name, namelen);

							const auto result = connect.bridge(s, name, namelen);
							m_logger->Format(LogCategory::SocketHook, "{:x}: API(connect): {}", s, Utils::ToString(*name));
							return result;
							}).wrap([&app](auto fn) { app.RunOnGameLoop(std::move(fn)); }));
						m_logger->Log(LogCategory::SocketHook, "Network operation has been redirected.");

					} catch (const std::exception& e) {
						m_logger->Format<LogLevel::Warning>(LogCategory::SocketHook, "Failed to redirect network operation: {}", e.what());
					}
					});
				}));
			});
		});
}

XivAlexander::Apps::MainApp::Features::SocketHook::~SocketHook() {
	m_unloading = true;
	m_hThreadSetupHook.Wait();

	if (!m_pImpl)
		return;

	while (true) {
		{
			const auto lock = std::lock_guard(m_pImpl->SocketsMtx);
			if (m_pImpl->Sockets.empty())
				break;
		}
		m_pImpl->App.RunOnGameLoop([this]() { ReleaseSockets(); });
		Sleep(1);
	}

	if (const auto hGameWnd = m_pImpl->App.GetGameWindowHandle(false)) {
		// Let it process main message loop first to ensure that no socket operation is in progress
		SendMessageW(hGameWnd, WM_NULL, 0, 0);
	}
	m_pImpl->Cleanup.clear();
}

bool XivAlexander::Apps::MainApp::Features::SocketHook::IsUnloadable() const {
	return socket.IsDisableable()
		&& connect.IsDisableable()
		&& select.IsDisableable()
		&& recv.IsDisableable()
		&& send.IsDisableable()
		&& closesocket.IsDisableable();
}

void XivAlexander::Apps::MainApp::Features::SocketHook::ReleaseSockets() const {
	if (!m_pImpl)
		return;

	const auto lock = std::lock_guard(m_pImpl->SocketsMtx);
	for (const auto& entry : m_pImpl->Sockets) {
		if (entry.second->m_pImpl->Detaching.exchange(true))
			continue;

		m_logger->Format(LogCategory::SocketHook, m_pImpl->Config->Runtime.GetLangId(), IDS_SOCKETHOOK_SOCKET_DETACH, entry.first);
	}
	m_pImpl->NonGameSockets.clear();
}

void XivAlexander::Apps::MainApp::Features::SocketHook::ResetAllConnections() const {
	if (!m_pImpl)
		return;

	std::vector<SOCKET> sockets;
	{
		const auto lock = std::lock_guard(m_pImpl->SocketsMtx);
		sockets.reserve(m_pImpl->Sockets.size() + m_pImpl->NonGameSockets.size());
		std::ranges::copy(m_pImpl->Sockets | std::views::keys, std::back_inserter(sockets));
		std::ranges::copy(m_pImpl->NonGameSockets, std::back_inserter(sockets));
	}

	for (const auto& entry : sockets) {
		m_logger->Format(
			LogCategory::SocketHook,
			m_pImpl->Config->Runtime.GetLangId(),
			IDS_SOCKETHOOK_SOCKET_RESET,
			entry,
			closesocket(entry) == SOCKET_ERROR ? WSAGetLastError() : 0);
	}
}

std::wstring XivAlexander::Apps::MainApp::Features::SocketHook::Describe() const {
	if (!m_pImpl)
		return {};

	const auto lock = std::lock_guard(m_pImpl->SocketsMtx);
	std::wstring result;
	for (const auto& [sock, conn] : m_pImpl->Sockets) {
		const auto [localAddr, remoteAddr] = conn->m_pImpl->GetAddresses();
		result += m_pImpl->Config->Runtime.FormatStringRes(IDS_SOCKETHOOK_SOCKET_DESCRIBE_TITLE,
			sock,
			xivres::util::unicode::convert<std::wstring>(Utils::ToString(localAddr)),
			xivres::util::unicode::convert<std::wstring>(Utils::ToString(remoteAddr)));

		if (const auto latency = conn->FetchSocketLatencyUs()) {
			const auto [mean, dev] = conn->SocketLatencyUs.MeanAndDeviation();
			result += m_pImpl->Config->Runtime.FormatStringRes(IDS_SOCKETHOOK_SOCKET_DESCRIBE_SOCKET_LATENCY,
				*latency, conn->SocketLatencyUs.Median(), mean, dev);
		} else {
			result += m_pImpl->Config->Runtime.GetStringRes(IDS_SOCKETHOOK_SOCKET_DESCRIBE_SOCKET_LATENCY_FAILURE);
		}

		if (const auto tracker = conn->GetPingLatencyTrackerUs(); tracker && tracker->Count()) {
			const auto [mean, dev] = tracker->MeanAndDeviation();
			result += m_pImpl->Config->Runtime.FormatStringRes(IDS_SOCKETHOOK_SOCKET_DESCRIBE_PING_LATENCY,
				tracker->Latest(), tracker->Median(), mean, dev);
		} else {
			result += m_pImpl->Config->Runtime.GetStringRes(IDS_SOCKETHOOK_SOCKET_DESCRIBE_PING_LATENCY_FAILURE);
		}

		{
			const auto [mean, dev] = conn->ApplicationLatencyUs.MeanAndDeviation();
			result += m_pImpl->Config->Runtime.FormatStringRes(IDS_SOCKETHOOK_SOCKET_DESCRIBE_RESPONSE_DELAY,
				conn->ApplicationLatencyUs.Median(), mean, dev);
		}
	}
	return result;
}
