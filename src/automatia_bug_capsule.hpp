#pragma once

#include <cstdint>
#include <string>

#include "automatia_replay.hpp"
#include "automatia_network_replay.hpp"
#include "automatia_evidence.hpp"

namespace AutomatiaBugCapsule
{

using Json = nlohmann::json;

constexpr std::uint32_t CURRENT_VERSION = 1;
constexpr std::uint32_t FULL_STATE_CHECKPOINT_VERSION = 2;
constexpr std::uint32_t FULL_STATE_SCHEMA_VERSION = 22;

struct Manifest
{
	std::uint32_t version = CURRENT_VERSION;
	std::uint32_t replayVersion = AutomatiaReplay::CURRENT_VERSION;
	std::string createdByBuild;
	std::string createdAt;
	std::string map;
	std::string mapInstance;
	std::int32_t level = 0;
	std::uint64_t checkpointTick = 0;
	std::uint64_t failureTick = 0;
	Json featureFlags = Json::object();
	Json automationConfig = Json::object();
	std::string platform;
};

// Version-1 checkpoint timing is the runtime's native state, not an evidence
// summary: secret_level is a JSON boolean because Barony stores it as bool.
struct TimingState
{
	std::uint32_t ticks = 0;
	std::uint32_t completionTime = 0;
	std::int32_t currentLevel = 0;
	bool secretLevel = false;
	std::uint32_t mapSeed = 0;
};

struct LoadedCapsule
{
	Manifest manifest;
	Json checkpoint;
	AutomatiaReplay::Log replay;
	Json diagnostics;
	// Optional device-independent VR pose replay. Capsules created before
	// Milestone 6 omit this file and remain valid logical-input capsules.
	Json vrReplay;
	bool hasVrReplay = false;
	AutomatiaNetworkReplay::Log networkReplay;
	bool hasNetworkReplay = false;
	AutomatiaReplay::ActionStream mcpActionStream;
	bool hasMcpActionStream = false;
};

bool manifestToJson(const Manifest& manifest, Json& document, std::string& error);
bool manifestFromJson(const Json& document, Manifest& manifest, std::string& error);

void stampSamFingerprint(Json& snapshot, const std::string& fingerprint);
bool validateSamFingerprint(
	const Json& snapshot,
	const std::string& fingerprint,
	std::string& error
);
bool validateSamFingerprintFormat(const std::string& fingerprint, std::string& error);
bool parseTimingState(const Json& timing, TimingState& state, std::string& error);
bool validateRestorePreflight(
	const Json& checkpoint,
	const Json& character,
	const Manifest& manifest,
	std::string& error
);

// Serialize the canonical runtime state used by deterministic hashing into a
// versioned capsule record. Runtime UIDs are retained exactly, never remapped.
// This serializer is intentionally separate from legacy persistent-world save
// data, which remains suitable for diagnostic restore only.
bool makeFullRuntimeState(
	const AutomatiaEvidence::Snapshot& snapshot,
	std::uint32_t nextEntityUid,
	std::uint32_t nextItemUid,
	Json& state,
	std::string& error
);

bool validateFullRuntimeState(
	const Json& state,
	const std::string& expectedMapInstance,
	std::uint64_t expectedTick,
	std::string& error
);

// Parses the already validated canonical Player projection from a full
// runtime-state record. This reuses the capsule schema rather than introducing
// a second Player serialization format.
bool parseFullRuntimePlayerState(
	const Json& state,
	const std::string& expectedMapInstance,
	std::uint64_t expectedTick,
	AutomatiaEvidence::PlayerState& player,
	std::string& error
);

// Parses the complete active Player roster in ascending slot order. Every entry
// is independently validated using the same full-state Player/item schema.
bool parseFullRuntimePlayerSlotStates(
	const Json& state,
	const std::string& expectedMapInstance,
	std::uint64_t expectedTick,
	std::vector<AutomatiaEvidence::PlayerState>& players,
	std::string& error
);

bool save(
	const std::string& directory,
	const Manifest& manifest,
	const Json& checkpoint,
	const AutomatiaReplay::Log& replay,
	const Json& diagnostics,
	std::string& error,
	const Json* vrReplay = nullptr,
	const AutomatiaNetworkReplay::Log* networkReplay = nullptr,
	const AutomatiaReplay::ActionStream* mcpActionStream = nullptr
);

bool load(
	const std::string& directory,
	LoadedCapsule& capsule,
	std::string& error
);

} // namespace AutomatiaBugCapsule
