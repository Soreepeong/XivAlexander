#include "pch.h"
#include "Misc/OpcodeGuesser.h"

#include "Game/SignatureDefinitions.h"
#include "Config.h"
#include "Misc/Logger.h"

struct XivAlexander::Misc::OpcodeGuesser::Implementation {
	const std::shared_ptr<Config> m_config;
	const std::shared_ptr<Logger> m_log;

	void ApplyOne(const char* name, ConfigItem<uint16_t>& configValue, std::optional<uint16_t> guess) {
		const auto value = guess.value_or(GameConfigRepository::InvalidIpcType);
		if (value == GameConfigRepository::InvalidIpcType) {
			if (configValue == GameConfigRepository::InvalidIpcType)
				m_log->Format<LogLevel::Warning>(LogCategory::OpcodeGuesser, "{}: failed to guess, need manual resolution", name);
			else
				m_log->Format<LogLevel::Info>(LogCategory::OpcodeGuesser, "{}: failed to guess; config=0x{:X}", name, configValue.Value());
		} else if (value == configValue) {
			m_log->Format<LogLevel::Info>(LogCategory::OpcodeGuesser, "{}: guessing 0x{:X} == configured value", name, value);
		} else if (configValue == GameConfigRepository::InvalidIpcType) {
			m_log->Format<LogLevel::Info>(LogCategory::OpcodeGuesser, "{}: guessing and using 0x{:X}", name, value);
			configValue = value;
		} else {
			m_log->Format<LogLevel::Warning>(LogCategory::OpcodeGuesser, "{}: guessing 0x{:X} != configured value 0x{:X}", name, value, configValue.Value());
		}
	}

	void Apply(const Game::Resolved::OpcodeGuesserCandidates& detected) {
		auto& game = m_config->Game;
		ApplyOne("S2C_ActionEffect01", game.S2C_ActionEffects[0], detected.S2C_ActionEffects[0]);
		ApplyOne("S2C_ActionEffect08", game.S2C_ActionEffects[1], detected.S2C_ActionEffects[1]);
		ApplyOne("S2C_ActionEffect16", game.S2C_ActionEffects[2], detected.S2C_ActionEffects[2]);
		ApplyOne("S2C_ActionEffect24", game.S2C_ActionEffects[3], detected.S2C_ActionEffects[3]);
		ApplyOne("S2C_ActionEffect32", game.S2C_ActionEffects[4], detected.S2C_ActionEffects[4]);
		ApplyOne("S2C_ActorControl", game.S2C_ActorControl, detected.S2C_ActorControl);
		ApplyOne("S2C_ActorControlSelf", game.S2C_ActorControlSelf, detected.S2C_ActorControlSelf);
		ApplyOne("S2C_ActorCast", game.S2C_ActorCast, detected.S2C_ActorCast);
		ApplyOne("C2S_ActionRequest", game.C2S_ActionRequest[0], detected.C2S_ActionRequest);
		ApplyOne("C2S_ActionRequestGroundTargeted", game.C2S_ActionRequest[1], detected.C2S_ActionRequestGroundTargeted);
	}

	void Run() {
		Game::Resolved::OpcodeGuesserCandidates detected;
		if (const auto status = Game::Resolved::OpcodeGuesser.Resolve(detected); status != Game::Signatures::ResolveError::Ok)
			throw std::runtime_error(status.Detail);

		for (size_t i = 0; i < detected.PayloadWriters.size(); ++i) {
			m_log->Format<LogLevel::Debug>(
				LogCategory::OpcodeGuesser,
				"#{:04} opcode=0x{:04x} size=0x{:04x} offset=0x{:08x}",
				i,
				detected.PayloadWriters[i].Opcode,
				detected.PayloadWriters[i].PayloadSize,
				detected.PayloadWriters[i].Offset);
		}

		Apply(detected);
	}

	Implementation()
		: m_config(Config::Acquire())
		, m_log(Logger::Acquire()) {
		try {
			Run();
		} catch (const std::exception& e) {
			m_log->Format<LogLevel::Warning>(LogCategory::OpcodeGuesser, "Opcode autodetection failed: {}", e.what());
		}
	}
};

XivAlexander::Misc::OpcodeGuesser::OpcodeGuesser()
	: m_pImpl(std::make_unique<Implementation>()) {}

XivAlexander::Misc::OpcodeGuesser::~OpcodeGuesser() = default;
