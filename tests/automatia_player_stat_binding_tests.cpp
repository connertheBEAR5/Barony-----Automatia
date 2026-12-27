#include "main.hpp"
#include "files.hpp"
#include "draw.hpp"
#include "ui/Frame.hpp"
#include "engine/audio/sound.hpp"
#include "net.hpp"
#include "entity.hpp"
#include "light.hpp"
#include "player.hpp"
#include "stat.hpp"
#include "mod_tools.hpp"
#include "automatia_bug_capsule.hpp"
#include "automatia_save.hpp"
#include "automatia_detached_world.hpp"
#include "automatia_ui.hpp"
#include "automatia_evidence.hpp"
#include "automatia_runtime_graph.hpp"
#include "automatia_world_activation.hpp"
#include "automatia_entity_deletion_diagnostics.hpp"
#include "world_state.hpp"
#include "world_state_storage.hpp"
#include "vertical_navigation.hpp"
#include "playable_z.hpp"
#include "input.hpp"
#include "prng.hpp"
#include "paths.hpp"
#include "scores.hpp"
#include "magic/magic.hpp"
#include "monster.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <numeric>
#include <string>
#include <sstream>
#include <iomanip>
#include <type_traits>
#include <utility>
#include <vector>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#endif

int automatia_unused_game_main(int argc, char** argv);
#ifdef _WIN32
void automatiaSetMapSeedForTesting(Uint32 seed);
void automatiaSetStartingMapForTesting(const std::string& mapName);
#endif

bool automatiaRunCandidateEntitySimulationPassForTesting(
    list_t* candidateWorldUI, list_t* candidateEntities,
    TileEntityListHandler* candidateTileIndex, map_t* candidateOwnerMap);
bool automatiaRestoreRngStreamsAtomicallyForTesting(
    const AutomatiaBugCapsule::Json& document, std::string& error);
bool automatiaPlayerMovementWouldEnterMissingFloorForTesting(
    const map_t& worldMap, Entity* player, real_t moveX, real_t moveY);
bool automatiaRequireFreshWorldForCapsuleRestoreForTesting(
    const WorldState& state, std::string& error);
void automatiaEvidenceCaptureNonPlayerStatForTesting(
	const Entity& entity, AutomatiaEvidence::EntityState& entityState);
bool automatiaPrepareBugCapsuleRestore(
    const std::string& path, std::string& error);
int automatiaBaronyClearWithMapForTesting(
    const map_t& collisionMap, TileEntityListHandler& entityTileIndex,
    bool clientMode, bool playerCanEnterMissingFloor,
    bool friendlyFireEnabled, real_t smallCollisionScale,
    std::unordered_map<Uint32, std::map<Uint32, ParticleEmitterHit_t>>& emitterHitEntities,
    Uint32 simulationTick, hit_t& collisionHit,
    real_t tx, real_t ty, Entity* entity);

// The 256x256 compatibility grid is heap-backed so ordinary stack-local
// handlers remain small and cannot reproduce the prior stack exhaustion.
static_assert(sizeof(TileEntityListHandler) < 64 * 1024,
	"TileEntityListHandler must not embed its full tile grid on the stack");

namespace
{
int failures = 0;
int statFollowerDeconstructorCalls = 0;
std::filesystem::path minimalCapsuleFixtureOutput;
LightDef minimalCapsulePlayerTorchDefinition{};
bool hasMinimalCapsulePlayerTorchDefinition = false;

void countStatFollowerDeconstructor(void* data)
{
    ++statFollowerDeconstructorCalls;
    std::free(data);
}

struct PairedLightmapDiagnostic
{
	std::uint32_t width = 0;
	std::uint32_t height = 0;
	std::uint32_t layers = 0;
	std::uint32_t views = 0;
	std::uint32_t phaseCount = 0;
	std::uint64_t vec4ValuesPerView = 0;
	std::vector<std::vector<std::uint64_t>> componentBitsByPhase;
};

bool readPairedLightmapDiagnostic(
	const std::filesystem::path& path,
	PairedLightmapDiagnostic& diagnostic,
	std::string& error)
{
	std::ifstream input(path, std::ios::binary);
	if (!input)
	{
		error = "could not open lightmap diagnostic sidecar";
		return false;
	}
	char magic[8]{};
	input.read(magic, sizeof(magic));
	if (!input || std::memcmp(magic, "BARLMD02", sizeof(magic)) != 0)
	{
		error = "lightmap diagnostic sidecar magic is invalid";
		return false;
	}
	auto readU32LittleEndian = [&input](std::uint32_t& value) {
		value = 0;
		for (unsigned int shift = 0; shift < 32; shift += 8)
		{
			const int byte = input.get();
			if (byte < 0) return false;
			value |= static_cast<std::uint32_t>(byte) << shift;
		}
		return true;
	};
	auto readU64LittleEndian = [&input](std::uint64_t& value) {
		value = 0;
		for (unsigned int shift = 0; shift < 64; shift += 8)
		{
			const int byte = input.get();
			if (byte < 0) return false;
			value |= static_cast<std::uint64_t>(byte) << shift;
		}
		return true;
	};
	std::uint32_t version = 0;
	std::uint32_t componentsPerVec4 = 0;
	if (!readU32LittleEndian(version) || !readU32LittleEndian(diagnostic.phaseCount)
		|| !readU32LittleEndian(diagnostic.views)
		|| !readU32LittleEndian(diagnostic.width)
		|| !readU32LittleEndian(diagnostic.height)
		|| !readU32LittleEndian(diagnostic.layers)
		|| !readU32LittleEndian(componentsPerVec4)
		|| !readU64LittleEndian(diagnostic.vec4ValuesPerView))
	{
		error = "lightmap diagnostic sidecar header is truncated";
		return false;
	}
	if (version != 2 || diagnostic.phaseCount < 2 || diagnostic.phaseCount > 7
		|| diagnostic.views != MAXPLAYERS + 1
		|| diagnostic.width == 0 || diagnostic.width > 512
		|| diagnostic.height == 0 || diagnostic.height > 512
		|| diagnostic.layers != MAPLAYERS || componentsPerVec4 != 4
		|| diagnostic.vec4ValuesPerView == 0
		|| diagnostic.vec4ValuesPerView > 32768
		|| diagnostic.vec4ValuesPerView
			!= static_cast<std::uint64_t>(diagnostic.width)
				* diagnostic.height * diagnostic.layers)
	{
		error = "lightmap diagnostic sidecar header exceeds supported dimensions";
		return false;
	}
	const std::uint64_t componentCount = diagnostic.views
		* diagnostic.vec4ValuesPerView * componentsPerVec4;
	const std::uint64_t expectedSize = 44ULL + componentCount
		* diagnostic.phaseCount * sizeof(std::uint64_t);
	std::error_code filesystemError;
	if (std::filesystem::file_size(path, filesystemError) != expectedSize
		|| filesystemError || expectedSize > 128ULL * 1024ULL * 1024ULL)
	{
		error = "lightmap diagnostic sidecar size does not match its bounded header";
		return false;
	}
	auto readPhase = [&](std::vector<std::uint64_t>& values) {
		values.resize(static_cast<std::size_t>(componentCount));
		for (std::uint64_t& bits : values)
		{
			if (!readU64LittleEndian(bits)) return false;
		}
		return true;
	};
	diagnostic.componentBitsByPhase.resize(diagnostic.phaseCount);
	for (auto& phase : diagnostic.componentBitsByPhase)
	{
		if (!readPhase(phase))
		{
			error = "lightmap diagnostic component payload is truncated";
			return false;
		}
	}
	error.clear();
	return true;
}

std::string firstPairedLightmapDifference(
	const PairedLightmapDiagnostic& source,
	const PairedLightmapDiagnostic& restored,
	const std::size_t phaseIndex,
	const std::string& phase)
{
	if (source.width != restored.width || source.height != restored.height
		|| source.layers != restored.layers || source.views != restored.views
		|| source.vec4ValuesPerView != restored.vec4ValuesPerView
		|| source.phaseCount != restored.phaseCount
		|| phaseIndex >= source.componentBitsByPhase.size()
		|| phaseIndex >= restored.componentBitsByPhase.size())
	{
		return phase + " lightmap diagnostic layouts differ";
	}
	const auto& sourceBits = source.componentBitsByPhase[phaseIndex];
	const auto& restoredBits = restored.componentBitsByPhase[phaseIndex];
	if (sourceBits.size() != restoredBits.size())
	{
		return phase + " lightmap diagnostic component counts differ";
	}
	static constexpr const char* channels[] = {"R", "G", "B", "A"};
	const std::uint64_t componentsPerView = source.vec4ValuesPerView * 4;
	const std::uint64_t layerArea = static_cast<std::uint64_t>(source.width)
		* source.height;
	for (std::size_t componentIndex = 0;
		componentIndex < sourceBits.size(); ++componentIndex)
	{
		if (sourceBits[componentIndex] == restoredBits[componentIndex]) continue;
		const std::uint64_t view = componentIndex / componentsPerView;
		const std::uint64_t cell = (componentIndex / 4) % source.vec4ValuesPerView;
		const std::uint64_t layer = cell / layerArea;
		const std::uint64_t tile = cell % layerArea;
		const std::uint64_t x = tile / source.height;
		const std::uint64_t y = tile % source.height;
		const std::size_t channel = componentIndex % 4;
		double sourceValue = 0.0;
		double restoredValue = 0.0;
		std::memcpy(&sourceValue, &sourceBits[componentIndex], sizeof(sourceValue));
		std::memcpy(&restoredValue, &restoredBits[componentIndex], sizeof(restoredValue));
		std::ostringstream message;
		message << phase << " first differing lightmap component: view=" << view
			<< " tile=(x=" << x << ",y=" << y << ",layer=" << layer
			<< ") channel=" << channels[channel]
			<< " source=" << std::setprecision(17) << sourceValue
			<< " restore=" << restoredValue
			<< " source_bits=0x" << std::hex << sourceBits[componentIndex]
			<< " restore_bits=0x" << restoredBits[componentIndex];
		return message.str();
	}
	return {};
}

bool pairedLightmapDiagnosticMatchesHashes(
	const PairedLightmapDiagnostic& diagnostic,
	const std::size_t phaseIndex,
	const AutomatiaBugCapsule::Json& reportedHashes)
{
	if (!reportedHashes.is_array() || reportedHashes.size() != diagnostic.views)
	{
		return false;
	}
	if (phaseIndex >= diagnostic.componentBitsByPhase.size()) return false;
	const auto& componentBits = diagnostic.componentBitsByPhase[phaseIndex];
	const std::size_t componentsPerView = static_cast<std::size_t>(
		diagnostic.vec4ValuesPerView * 4);
	for (std::size_t view = 0; view < diagnostic.views; ++view)
	{
		std::uint64_t hash = 14695981039346656037ull;
		const std::size_t begin = view * componentsPerView;
		const std::size_t end = begin + componentsPerView;
		for (std::size_t index = begin; index < end; ++index)
		{
			const std::uint64_t bits = componentBits[index];
			for (unsigned int shift = 0; shift < 64; shift += 8)
			{
				hash ^= static_cast<std::uint8_t>(bits >> shift);
				hash *= 1099511628211ull;
			}
		}
		if (!reportedHashes[view].is_object()
			|| reportedHashes[view].value("view", -1) != static_cast<int>(view)
			|| reportedHashes[view].value("value_count", std::size_t{0})
				!= diagnostic.vec4ValuesPerView
			|| reportedHashes[view].value("fnv1a64_double_values", std::string{})
				!= AutomatiaEvidence::hashToHex(hash))
		{
			return false;
		}
	}
	return true;
}

bool loadMinimalCapsulePlayerTorchDefinition(
	const std::filesystem::path& assets, std::string& error)
{
	std::ifstream input(assets / "data" / "lights.json", std::ios::binary);
	if (!input)
	{
		error = "could not open packaged data/lights.json for minimal capsule fixture";
		return false;
	}
	AutomatiaBugCapsule::Json document;
	try
	{
		input >> document;
	}
	catch (const std::exception& exception)
	{
		error = std::string("could not parse packaged data/lights.json: ")
			+ exception.what();
		return false;
	}
	if (!document.is_object() || !document.contains("lights")
		|| !document["lights"].is_object()
		|| !document["lights"].contains("player_torch"))
	{
		error = "packaged Light registry has no player_torch definition";
		return false;
	}
	const auto& definition = document["lights"]["player_torch"];
	if (!definition.is_object() || !definition.contains("radius")
		|| !definition["radius"].is_number_integer()
		|| !definition.contains("r") || !definition["r"].is_number()
		|| !definition.contains("g") || !definition["g"].is_number()
		|| !definition.contains("b") || !definition["b"].is_number()
		|| !definition.contains("falloff_exp")
		|| !definition["falloff_exp"].is_number()
		|| !definition.contains("shadows")
		|| !definition["shadows"].is_boolean()
		|| (definition.contains("a") && !definition["a"].is_number()))
	{
		error = "packaged player_torch LightDef is incomplete or malformed";
		return false;
	}
	LightDef parsed;
	parsed.radius = definition["radius"].get<Sint32>();
	parsed.r = definition["r"].get<float>();
	parsed.g = definition["g"].get<float>();
	parsed.b = definition["b"].get<float>();
	parsed.a = definition.value("a", 0.f);
	parsed.falloff_exp = definition["falloff_exp"].get<float>();
	parsed.shadows = definition["shadows"].get<bool>();
	if (parsed.radius <= 0 || !std::isfinite(parsed.r)
		|| !std::isfinite(parsed.g) || !std::isfinite(parsed.b)
		|| !std::isfinite(parsed.a) || !std::isfinite(parsed.falloff_exp)
		|| parsed.falloff_exp <= 0.f)
	{
		error = "packaged player_torch LightDef exceeds supported runtime bounds";
		return false;
	}
	minimalCapsulePlayerTorchDefinition = parsed;
	hasMinimalCapsulePlayerTorchDefinition = true;
	error.clear();
	return true;
}

bool writeMinimalCapsuleFixture(
	const std::filesystem::path& directory,
	const AutomatiaEvidence::Snapshot& snapshot,
	const AutomatiaBugCapsule::Json& runtimeState,
	const AutomatiaRuntimeGraph::Json& graph,
	std::string& error)
{
	using Json = AutomatiaBugCapsule::Json;
	std::error_code filesystemError;
	if (!std::filesystem::create_directories(directory, filesystemError)
		&& filesystemError)
	{
		error = "could not create minimal capsule fixture directory: "
			+ filesystemError.message();
		return false;
	}
	const std::string sessionId = "334455";
	const std::string mapInstance = snapshot.mapInstance;
	Json world = AutomatiaSave::makeEmptyWorldSave(sessionId);
	AutomatiaBugCapsule::stampSamFingerprint(world, "");
	Json checkpoint = Json::object();
	checkpoint["format"] = "barony-automatia-checkpoint";
	checkpoint["checkpoint_version"] = AutomatiaBugCapsule::FULL_STATE_CHECKPOINT_VERSION;
	checkpoint["session_id"] = sessionId;
	checkpoint["world"] = std::move(world);
	checkpoint["character_file"] = "character.json";
	checkpoint["map"] = snapshot.map;
	checkpoint["map_instance"] = mapInstance;
	checkpoint["player"] = runtimeState.at("player");
	checkpoint["player"]["slot"] = 0;
	checkpoint["timing"] = {
		{"ticks", snapshot.tick}, {"completion_time", 0},
		{"current_level", runtimeState.at("level")},
		{"secret_level", false}, {"map_seed", runtimeState.at("map_seed")}};
	auto serializeRng = [](const BaronyRNG& rng) {
		const BaronyRNG::State state = rng.snapshot();
		Json document = {
			{"state_version", 1}, {"seeded", state.seeded},
			{"seed_size", state.seed_size}, {"index_1", state.i1},
			{"index_2", state.i2}, {"bytes_read", state.bytes_read},
			{"seed", Json::array()}, {"buffer", Json::array()}};
		for (const std::uint8_t byte : state.seed) document["seed"].push_back(byte);
		for (const std::uint8_t byte : state.buffer) document["buffer"].push_back(byte);
		return document;
	};
	BaronyRNG fixtureRng{};
	const std::array<std::uint8_t, 8> seed{{1, 3, 5, 7, 9, 11, 13, 15}};
	fixtureRng.seedBytes(seed.data(), seed.size());
	checkpoint["rng"] = {
		{"local", serializeRng(fixtureRng)}, {"net", serializeRng(fixtureRng)},
		{"map", serializeRng(fixtureRng)}, {"map_server", serializeRng(fixtureRng)},
		{"map_sequence", serializeRng(fixtureRng)}};
	checkpoint["runtime_state"] = runtimeState;
	checkpoint["runtime_state"]["engine_object_graph"] = graph;

	AutomatiaBugCapsule::Manifest manifest;
	manifest.createdByBuild = "Barony Automatia bounded test fixture";
	manifest.createdAt = "2026-11-21T00:00:00Z";
	manifest.map = snapshot.map;
	manifest.mapInstance = mapInstance;
	manifest.level = runtimeState.at("level").get<std::int32_t>();
	manifest.checkpointTick = snapshot.tick;
	manifest.failureTick = snapshot.tick;
	manifest.platform = "windows-test";
	AutomatiaReplay::Log replay;
	replay.version = AutomatiaReplay::CURRENT_VERSION;
	replay.checkpointTick = snapshot.tick;
	replay.failureTick = snapshot.tick;
	if (!AutomatiaBugCapsule::save(directory.string(), manifest, checkpoint,
		replay, Json::object(), error))
	{
		return false;
	}
	SaveGameInfo character;
	character.gamekey = static_cast<Uint32>(std::stoul(sessionId));
	character.player_num = 0;
	character.multiplayer_type = SINGLE;
	character.dungeon_lvl = manifest.level;
	character.players_connected.assign(MAXPLAYERS, 0);
	character.players_connected[0] = 1;
	character.players.resize(MAXPLAYERS);
	for (auto& savedPlayer : character.players)
	{
		std::fill(std::begin(savedPlayer.hotbar), std::end(savedPlayer.hotbar), UINT32_MAX);
		for (auto& alternate : savedPlayer.hotbar_alternate)
		{
			std::fill(std::begin(alternate), std::end(alternate), UINT32_MAX);
		}
		std::fill(std::begin(savedPlayer.selected_spell_alternate),
			std::end(savedPlayer.selected_spell_alternate), UINT32_MAX);
		savedPlayer.selected_spell = UINT32_MAX;
	}
	if (!FileHelper::writeObject((directory / "character.json").string().c_str(),
		EFileFormat::Json, character))
	{
		error = "could not serialize minimal capsule character through FileHelper";
		return false;
	}
	error.clear();
	return true;
}

template <typename T>
bool writePhase3EFixtureValue(std::ofstream& output, const T& value)
{
	output.write(reinterpret_cast<const char*>(&value),
		static_cast<std::streamsize>(sizeof(value)));
	return output.good();
}

bool writePhase3EProductionMap(const std::filesystem::path& outputRoot,
	std::string& error)
{
	const std::filesystem::path mapDirectory = outputRoot / "maps";
	std::error_code filesystemError;
	if (!std::filesystem::create_directories(mapDirectory, filesystemError)
		&& filesystemError)
	{
		error = "could not create disposable authored-map overlay: "
			+ filesystemError.message();
		return false;
	}
	const std::filesystem::path path = mapDirectory
		/ "automatia_phase3e_equivalence.lmp";
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if (!output)
	{
		error = "could not create disposable production map fixture";
		return false;
	}
	// The loader probes the 15-byte V4.10 prefix, then seeks legacy formats
	// back to the 14-byte V4.9 header length before reading the payload.
	const std::string header = "BARONY LMPV4.8";
	if (header.size() != 14)
	{
		error = "unexpected legacy map header length";
		return false;
	}
	output.write(header.data(), static_cast<std::streamsize>(header.size()));
	std::array<char, 32> mapName{};
	std::array<char, 32> author{};
	std::memcpy(mapName.data(), "Automatia P3E source/restore", 28);
	std::memcpy(author.data(), "Automatia test", 14);
	output.write(mapName.data(), static_cast<std::streamsize>(mapName.size()));
	output.write(author.data(), static_cast<std::streamsize>(author.size()));
	constexpr Uint32 width = 12;
	constexpr Uint32 height = 12;
	constexpr Uint32 skybox = 0;
	if (!writePhase3EFixtureValue(output, width)
		|| !writePhase3EFixtureValue(output, height)
		|| !writePhase3EFixtureValue(output, skybox))
	{
		error = "could not write production map dimensions";
		return false;
	}
	std::array<Sint32, MAPFLAGS> mapFlags{};
	output.write(reinterpret_cast<const char*>(mapFlags.data()),
		static_cast<std::streamsize>(sizeof(mapFlags)));
	constexpr Uint32 fileLayers = MAPLAYERS;
	if (!writePhase3EFixtureValue(output, fileLayers))
	{
		error = "could not write production map layer count";
		return false;
	}
	for (Uint32 x = 0; x < width; ++x)
	{
		for (Uint32 y = 0; y < height; ++y)
		{
			for (Uint32 layer = 0; layer < fileLayers; ++layer)
			{
				const Sint32 tile = layer == 0 ? 1
					: (layer == OBSTACLELAYER && x == 5 && y == 6 ? 1 : 0);
				if (!writePhase3EFixtureValue(output, tile))
				{
					error = "could not write production map tile geometry";
					return false;
				}
			}
		}
	}
	constexpr Uint32 entityCount = 7;
	constexpr Sint32 playerStartSprite = 1;
	constexpr Sint32 playerStartPersistentId = 1;
	if (!writePhase3EFixtureValue(output, entityCount)
		|| !writePhase3EFixtureValue(output, playerStartSprite)
		|| !writePhase3EFixtureValue(output, playerStartPersistentId))
	{
		error = "could not write production Player Start header";
		return false;
	}
	constexpr Sint32 playerStartDirection = 0;
	constexpr Sint32 playerStartX = 8 * 16;
	constexpr Sint32 playerStartY = 6 * 16;
	constexpr real_t playerStartZ = 0.0;
	if (!writePhase3EFixtureValue(output, playerStartDirection)
		|| !writePhase3EFixtureValue(output, playerStartX)
		|| !writePhase3EFixtureValue(output, playerStartY)
		|| !writePhase3EFixtureValue(output, playerStartZ))
	{
		error = "could not write production Player Start direction and position";
		return false;
	}
	// Sprite 4 is the production east-Torch marker. assignActions() converts
	// it to sprite 3 / actTorch at (markerX + 1, markerY + 8, markerZ - 1).
	// Its backing obstacle is layer 1 immediately west of the resulting (6,6).
	constexpr Sint32 torchMarkerSprite = 4;
	constexpr Sint32 torchPersistentId = 2;
	constexpr Sint32 torchMarkerX = 6 * 16 - 1;
	constexpr Sint32 torchMarkerY = 6 * 16 - 8;
	constexpr real_t torchMarkerZ = 1.0;
	if (!writePhase3EFixtureValue(output, torchMarkerSprite)
		|| !writePhase3EFixtureValue(output, torchPersistentId)
		|| !writePhase3EFixtureValue(output, torchMarkerX)
		|| !writePhase3EFixtureValue(output, torchMarkerY)
		|| !writePhase3EFixtureValue(output, torchMarkerZ))
	{
		error = "could not write wall-backed production Torch record";
		return false;
	}
	// The map's persistent-world bootstrap may assign a stable ID to this
	// generated runtime Entity before the capture boundary; the exact value is
	// preserved in both source and restored reports.
	constexpr Sint32 ladderMarkerSprite = 11;
	constexpr Sint32 ladderMarkerPersistentId = 0;
	constexpr Sint32 ladderMarkerX = 2 * 16;
	constexpr Sint32 ladderMarkerY = 2 * 16;
	constexpr real_t ladderMarkerZ = 0.0;
	if (!writePhase3EFixtureValue(output, ladderMarkerSprite)
		|| !writePhase3EFixtureValue(output, ladderMarkerPersistentId)
		|| !writePhase3EFixtureValue(output, ladderMarkerX)
		|| !writePhase3EFixtureValue(output, ladderMarkerY)
		|| !writePhase3EFixtureValue(output, ladderMarkerZ))
	{
		error = "could not write untouched production Ladder record";
		return false;
	}
	// This production wire is adjacent to the first SoundSource. The supported
	// callback contract is intentionally exercised through a real all-OFF
	// actCircuit component, not only an isolated mechanism.
	constexpr Sint32 circuitSprite = 18;
	constexpr Sint32 circuitPersistentId = 6;
	constexpr Sint32 circuitX = 5 * 16;
	constexpr Sint32 circuitY = 4 * 16;
	constexpr real_t circuitZ = 0.0;
	if (!writePhase3EFixtureValue(output, circuitSprite)
		|| !writePhase3EFixtureValue(output, circuitPersistentId)
		|| !writePhase3EFixtureValue(output, circuitX)
		|| !writePhase3EFixtureValue(output, circuitY)
		|| !writePhase3EFixtureValue(output, circuitZ))
	{
		error = "could not write production OFF circuit-wire record";
		return false;
	}
	// Sprite 130 map initialization shifts each serialized tile origin by +8
	// on both axes to place the mechanism at the tile center. The source is
	// connected only to the OFF circuit wire above. Its first callback runs the
	// real OFF branch, sets the delay counter from 0 to 5, and creates no audio
	// or lighting resource.
	constexpr Sint32 soundSourceSprite = 130;
	constexpr Sint32 soundSourcePersistentId = 4;
	constexpr Sint32 soundSourceId = 513;
	constexpr Sint32 soundSourceVolume = 178;
	constexpr Sint32 soundSourceLatch = 0;
	constexpr Sint32 soundSourceDelay = 5;
	constexpr Sint32 soundSourceOrigin = 0;
	constexpr Sint32 soundSourceX = 4 * 16;
	constexpr Sint32 soundSourceY = 4 * 16;
	constexpr real_t soundSourceZ = 0.0;
	if (!writePhase3EFixtureValue(output, soundSourceSprite)
		|| !writePhase3EFixtureValue(output, soundSourcePersistentId)
		|| !writePhase3EFixtureValue(output, soundSourceId)
		|| !writePhase3EFixtureValue(output, soundSourceVolume)
		|| !writePhase3EFixtureValue(output, soundSourceLatch)
		|| !writePhase3EFixtureValue(output, soundSourceDelay)
		|| !writePhase3EFixtureValue(output, soundSourceOrigin)
		|| !writePhase3EFixtureValue(output, soundSourceX)
		|| !writePhase3EFixtureValue(output, soundSourceY)
		|| !writePhase3EFixtureValue(output, soundSourceZ))
	{
		error = "could not write isolated production SoundSource record";
		return false;
	}
	// A second, disconnected powerable proves the restore contract is scoped to
	// the SoundSource's conservative production circuit component, not every
	// mechanism anywhere in the map.
	constexpr Sint32 distantSoundSourceSprite = 130;
	constexpr Sint32 distantSoundSourcePersistentId = 5;
	constexpr Sint32 distantSoundSourceId = 513;
	constexpr Sint32 distantSoundSourceVolume = 178;
	constexpr Sint32 distantSoundSourceLatch = 0;
	constexpr Sint32 distantSoundSourceDelay = 5;
	constexpr Sint32 distantSoundSourceOrigin = 0;
	constexpr Sint32 distantSoundSourceX = 10 * 16;
	constexpr Sint32 distantSoundSourceY = 10 * 16;
	constexpr real_t distantSoundSourceZ = 0.0;
	if (!writePhase3EFixtureValue(output, distantSoundSourceSprite)
		|| !writePhase3EFixtureValue(output, distantSoundSourcePersistentId)
		|| !writePhase3EFixtureValue(output, distantSoundSourceId)
		|| !writePhase3EFixtureValue(output, distantSoundSourceVolume)
		|| !writePhase3EFixtureValue(output, distantSoundSourceLatch)
		|| !writePhase3EFixtureValue(output, distantSoundSourceDelay)
		|| !writePhase3EFixtureValue(output, distantSoundSourceOrigin)
		|| !writePhase3EFixtureValue(output, distantSoundSourceX)
		|| !writePhase3EFixtureValue(output, distantSoundSourceY)
		|| !writePhase3EFixtureValue(output, distantSoundSourceZ))
	{
		error = "could not write disconnected production SoundSource record";
		return false;
	}
	// Production map loading converts marker 60 into a sprite-272 chair, offsets
	// its center by eight pixels, sets z=8 and seeds its owned Entity RNG. Its
	// binary record stores furniture direction before X/Y and has no serialized Z.
	// Keep it away from the Player, Torch, Ladder and SoundSource test actors.
	constexpr Sint32 chairMarkerSprite = 60;
	constexpr Sint32 chairPersistentId = 7;
	constexpr Sint32 chairDirection = 0;
	constexpr Sint32 chairX = 3 * 16;
	constexpr Sint32 chairY = 8 * 16;
	if (!writePhase3EFixtureValue(output, chairMarkerSprite)
		|| !writePhase3EFixtureValue(output, chairPersistentId)
		|| !writePhase3EFixtureValue(output, chairDirection)
		|| !writePhase3EFixtureValue(output, chairX)
		|| !writePhase3EFixtureValue(output, chairY))
	{
		error = "could not write production chair marker record";
		return false;
	}
	output.close();
	if (!output.good())
	{
		error = "production map fixture write was incomplete";
		return false;
	}
	error.clear();
	return true;
}

#if defined(_WIN32)
bool runStartupDriverChild(const std::string& commandLine,
	const std::filesystem::path& workingDirectory, const DWORD timeoutMs,
	DWORD& exitCode)
{
	STARTUPINFOA startupInfo{};
	startupInfo.cb = sizeof(startupInfo);
	PROCESS_INFORMATION processInfo{};
	std::vector<char> mutableCommand(commandLine.begin(), commandLine.end());
	mutableCommand.push_back('\0');
	HANDLE job = CreateJobObjectA(nullptr, nullptr);
	if (!job)
	{
		std::cerr << "CreateJobObject failed for production startup child: "
			<< GetLastError() << '\n';
		return false;
	}
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
		&limits, sizeof(limits)))
	{
		CloseHandle(job);
		return false;
	}
	const BOOL created = CreateProcessA(nullptr, mutableCommand.data(), nullptr,
		nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr,
		workingDirectory.string().c_str(), &startupInfo, &processInfo);
	if (!created)
	{
		std::cerr << "CreateProcess failed for production startup child: "
			<< GetLastError() << '\n';
		CloseHandle(job);
		return false;
	}
	bool assigned = AssignProcessToJobObject(job, processInfo.hProcess) != FALSE;
	if (!assigned)
	{
		TerminateProcess(processInfo.hProcess, 125);
	}
	else
	{
		ResumeThread(processInfo.hThread);
	}
	const DWORD waitResult = assigned
		? WaitForSingleObject(processInfo.hProcess, timeoutMs) : WAIT_FAILED;
	if (waitResult == WAIT_TIMEOUT)
	{
		TerminateJobObject(job, 124);
		WaitForSingleObject(processInfo.hProcess, 5000);
	}
	const bool exited = waitResult == WAIT_OBJECT_0
		&& GetExitCodeProcess(processInfo.hProcess, &exitCode) != FALSE;
	if (!exited && waitResult != WAIT_TIMEOUT)
	{
		std::cerr << "Production startup child did not exit cleanly; wait="
			<< waitResult << " error=" << GetLastError() << '\n';
	}
	CloseHandle(processInfo.hThread);
	CloseHandle(processInfo.hProcess);
	CloseHandle(job);
	if (waitResult == WAIT_TIMEOUT)
	{
		std::cerr << "Production startup child exceeded " << timeoutMs
			<< " ms and was terminated\n";
		return false;
	}
	return exited && exitCode == 0;
}

bool parseDriverReport(const std::filesystem::path& path,
	AutomatiaBugCapsule::Json& report)
{
	std::ifstream input(path, std::ios::binary);
	if (!input) return false;
	try
	{
		input >> report;
		return report.is_object();
	}
	catch (...)
	{
		return false;
	}
}

int runProductionRestoreStartupDriver(const std::string& assetRoot,
	const std::string& executablePath, const bool minimalFixture = false,
	const bool firstTick = false, const std::string& authoredStartMap = {})
{
	std::error_code filesystemError;
	const std::filesystem::path assets = std::filesystem::absolute(assetRoot, filesystemError);
	if (filesystemError || !std::filesystem::exists(assets / "maps"))
	{
		std::cerr << "Production startup driver requires the packaged game data root "
			"containing maps/, images/, and data/\n";
		return 2;
	}
	const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
	const std::filesystem::path work = std::filesystem::temp_directory_path()
		/ ("barony_automatia_restore_driver_" + std::to_string(GetCurrentProcessId())
			+ "_" + std::to_string(nonce));
	if (!std::filesystem::create_directory(work, filesystemError) || filesystemError)
	{
		std::cerr << "Could not create disposable startup test directory: "
			<< filesystemError.message() << '\n';
		return 2;
	}
	const std::filesystem::path executable = std::filesystem::absolute(
		std::filesystem::path(executablePath), filesystemError);
	if (filesystemError)
	{
		std::filesystem::remove_all(work, filesystemError);
		return 2;
	}
	const std::filesystem::path capsule = work / "capsule";
	const std::filesystem::path captureReport = work / "capture.json";
	const std::filesystem::path restoreReport = work / "restore.json";
	auto quote = [](const std::string& value) { return "\"" + value + "\""; };
	const std::string prefix = quote(executable.string());
	DWORD exitCode = 0;
	const bool captureRan = minimalFixture
		? runStartupDriverChild(prefix + " --emit-minimal-capsule-child "
			+ quote(capsule.string()) + " " + quote(captureReport.string())
			+ " " + quote(assets.string()),
			assets, 90000, exitCode)
		: runStartupDriverChild(prefix
			+ " --production-capture-child " + quote(assets.string()) + " "
			+ quote(work.string())
			+ (authoredStartMap.empty() ? std::string{} : " " + quote(authoredStartMap)),
			assets, 180000, exitCode);
	AutomatiaBugCapsule::Json captureEvidence;
	const bool captured = captureRan && parseDriverReport(captureReport, captureEvidence)
		&& captureEvidence.value("success", false)
		&& (minimalFixture
			? (captureEvidence.value("fixture", std::string{})
				== "production_player_stat_graph")
			: (captureEvidence.value("player_bound", false)
				&& captureEvidence.value("stat_bound", false)))
		&& std::filesystem::exists(capsule / "manifest.json")
		&& std::filesystem::exists(capsule / "checkpoint.json")
		&& std::filesystem::exists(capsule / "character.json");
	if (!captured)
	{
		std::cerr << (minimalFixture
			? "Minimal native capsule fixture production did not complete; child exit="
			: "Production fixture capture did not complete; child exit=")
			<< exitCode << ", report="
			<< (captureEvidence.is_object() ? captureEvidence.dump() : "missing") << '\n';
		std::filesystem::remove_all(work, filesystemError);
		return 1;
	}
	const bool restoreRan = runStartupDriverChild(prefix
		+ " --production-restore-child " + quote(assets.string()) + " "
		+ quote(work.string()) + " " + quote(capsule.string())
		+ (firstTick ? " --automatia-test-first-tick" : ""), assets, 180000, exitCode);
	AutomatiaBugCapsule::Json restoreEvidence;
	const bool reportParsed = parseDriverReport(restoreReport, restoreEvidence);
	bool postTickStateCaptured = !firstTick;
	if (firstTick && reportParsed
		&& restoreEvidence.contains("post_tick_entity_state")
		&& restoreEvidence["post_tick_entity_state"].is_array()
		&& restoreEvidence.contains("entity_count")
		&& restoreEvidence["post_tick_entity_state"].size()
			== restoreEvidence.value("entity_count", std::size_t{0})
		&& restoreEvidence.contains("post_tick_rng")
		&& restoreEvidence["post_tick_rng"].is_object()
		&& restoreEvidence.contains("post_tick_canonical_hashes")
		&& restoreEvidence["post_tick_canonical_hashes"].is_object()
		&& restoreEvidence["post_tick_canonical_hashes"].contains("tick")
		&& restoreEvidence["post_tick_canonical_hashes"].value("tick", 0U)
			== restoreEvidence.value("tick_after", 0U)
		&& restoreEvidence["post_tick_canonical_hashes"].contains("root")
		&& restoreEvidence["post_tick_canonical_hashes"]["root"].is_string()
		&& restoreEvidence["post_tick_canonical_hashes"]["root"].get<std::string>().size() == 18
		&& restoreEvidence["post_tick_canonical_hashes"].contains("categories")
		&& restoreEvidence["post_tick_canonical_hashes"]["categories"].is_object())
	{
		postTickStateCaptured = true;
		for (const auto& entityState : restoreEvidence["post_tick_entity_state"])
		{
			if (!entityState.is_object()
				|| !entityState.value("map_list_node_matches", false)
				|| !entityState.contains("uid")
				|| !entityState.contains("skills"))
			{
				postTickStateCaptured = false;
				break;
			}
		}
		for (const char* const category : {"PLAYER", "ENTITIES", "INVENTORY", "PLAYABLE_Z"})
		{
			const auto& categories = restoreEvidence["post_tick_canonical_hashes"]["categories"];
			if (!categories.contains(category) || !categories[category].is_string()
				|| categories[category].get<std::string>().size() != 18)
			{
				postTickStateCaptured = false;
				break;
			}
		}
		for (const char* const stream : {"local", "net", "map", "map_server", "map_sequence"})
		{
			if (!restoreEvidence["post_tick_rng"].contains(stream))
			{
				postTickStateCaptured = false;
				break;
			}
		}
		const auto& readiness = restoreEvidence.value(
			"first_tick_readiness", AutomatiaBugCapsule::Json::object());
		if (!readiness.is_object()
			|| !readiness.contains("pre_tick_restored_player_slots")
			|| !readiness["pre_tick_restored_player_slots"].is_array()
			|| !readiness.contains("pre_tick_restored_player_slot_count")
			|| !readiness["pre_tick_restored_player_slot_count"].is_number_unsigned())
		{
			postTickStateCaptured = false;
		}
		else
		{
			const auto& slots = readiness["pre_tick_restored_player_slots"];
			if (slots.size() < 2
				|| readiness["pre_tick_restored_player_slot_count"].get<std::size_t>()
					!= slots.size())
			{
				postTickStateCaptured = false;
			}
			int previousSlot = -1;
			bool localSlotPresent = false;
			for (const auto& slotValue : slots)
			{
				if (!slotValue.is_number_integer())
				{
					postTickStateCaptured = false;
					break;
				}
				const int slot = slotValue.get<int>();
				if (slot < 0 || slot >= MAXPLAYERS || slot <= previousSlot)
				{
					postTickStateCaptured = false;
					break;
				}
				previousSlot = slot;
				localSlotPresent = localSlotPresent
					|| slot == restoreEvidence.value("player_slot", -1);
			}
			if (!localSlotPresent)
			{
				postTickStateCaptured = false;
			}
		}
	}
	const bool restored = restoreRan && reportParsed && postTickStateCaptured
		&& restoreEvidence.value("success", false)
		&& restoreEvidence.value("active_world", false)
		&& restoreEvidence.value("map_initialized", false)
		&& restoreEvidence.value("player_bound", false)
		&& restoreEvidence.value("stat_bound", false)
		&& (firstTick ? !restoreEvidence.value("replay_active_before", true)
			: !restoreEvidence.value("replay_active", true))
		&& !restoreEvidence.value("restore_active", true)
		&& restoreEvidence.value("world_state_clear_succeeded", false)
		&& restoreEvidence.value("deinit_game_completed", false)
		&& restoreEvidence.value("deinit_app_completed", false)
		&& restoreEvidence.value("engine_exit_code", -1) == 0
		&& restoreEvidence.value("normal_shutdown", false)
		&& (!firstTick || (restoreEvidence.value("first_tick_requested", false)
			&& restoreEvidence.value("first_tick_executed", false)
			&& restoreEvidence.value("tick_after", 0U)
				== restoreEvidence.value("tick_before", 0U) + 1));
	if (!restored)
	{
		std::cerr << "Production restore startup failed; child exit=" << exitCode
			<< ", report="
			<< (restoreEvidence.is_object() ? restoreEvidence.dump() : "missing") << '\n';
		const std::filesystem::path childLog = work / "output" / "log.txt";
		std::ifstream logInput(childLog, std::ios::binary);
		if (logInput)
		{
			std::vector<std::string> lines;
			std::string line;
			while (std::getline(logInput, line)) lines.push_back(std::move(line));
			const std::size_t first = lines.size() > 120 ? lines.size() - 120 : 0;
			std::cerr << "Isolated restore child log tail (" << childLog.string() << "):\n";
			for (std::size_t index = first; index < lines.size(); ++index)
			{
				std::cerr << lines[index] << '\n';
			}
		}
	}
	else
	{
		std::cout << (minimalFixture
			? "Minimal-fixture production restore startup PASS: "
			: "Production restore startup PASS: ")
			<< restoreEvidence.dump() << '\n';
	}
	if (restored)
	{
		std::filesystem::remove_all(work, filesystemError);
	}
	else
	{
		std::cout << "Preserved failed production restore evidence at "
			<< work.string() << '\n';
	}
	return restored ? 0 : 1;
}

int runProductionStartupChild(int argc, char** argv)
{
	if (argc < 4) return 2;
	const std::string mode = argv[1];
	const std::filesystem::path assets = std::filesystem::absolute(argv[2]);
	const std::filesystem::path work = std::filesystem::absolute(argv[3]);
	const std::filesystem::path output = work / "output";
	std::vector<std::string> args{
		argv[0], "--headless", "--nosteam",
		"--automatia-test-datadir=" + assets.string(),
		"--automatia-test-outputdir=" + output.string()};
	bool pairedFixture = false;
	bool lightballFixture = false;
	bool multiSlotPlayerFixture = false;
	bool logicalInputFixture = false;
	for (int index = 4; index < argc; ++index)
	{
		if (std::strcmp(argv[index], "--paired") == 0)
		{
			pairedFixture = true;
		}
		else if (std::strcmp(argv[index], "--lightball") == 0)
		{
			lightballFixture = true;
		}
		else if (std::strcmp(argv[index], "--automatia-test-multislot-player-fixture") == 0)
		{
			multiSlotPlayerFixture = true;
		}
		else if (std::strcmp(argv[index], "--automatia-test-logical-input-fixture") == 0)
		{
			logicalInputFixture = true;
		}
		else if (std::strncmp(argv[index], "--automatia-test-progress-before-capture=",
				std::strlen("--automatia-test-progress-before-capture=")) == 0
			|| std::strncmp(argv[index], "--automatia-test-simulation-updates=",
				std::strlen("--automatia-test-simulation-updates=")) == 0)
		{
			// Accepted here and forwarded by the mode-specific child branch below.
		}
		else if (std::strncmp(argv[index], "--automatia-test-restore-failure=",
					std::strlen("--automatia-test-restore-failure=")) == 0)
			{
				// Accepted here and forwarded by the mode-specific child branch below.
			}
			else if (std::strcmp(argv[index], "--automatia-test-first-tick") != 0
			&& index != 4)
		{
			return 2;
		}
	}
	if (mode == "--production-capture-child")
	{
		automatiaSetMapSeedForTesting(0x3E202611u);
		constexpr Uint32 pairedSequenceSeed = 0x3E202611u;
		map_sequence_rng.seedBytes(&pairedSequenceSeed, sizeof(pairedSequenceSeed));
		args.push_back("--automatia-test-capture=" + (work / "capsule").string());
		args.push_back("--automatia-test-restore-report=" + (work / "capture.json").string());
			if (argc == 5 || pairedFixture)
			{
				automatiaSetStartingMapForTesting(argv[4]);
			}
			else if (argc != 4) return 2;
			if (pairedFixture)
			{
				args.push_back("--automatia-test-paired-first-tick");
				args.push_back("--automatia-test-source-first-tick");
				args.push_back("--automatia-test-source-report=" + (work / "source.json").string());
			}
		if (lightballFixture) args.push_back("--automatia-test-lightball");
		if (multiSlotPlayerFixture)
		{
			args.push_back("--automatia-test-multislot-player-fixture");
		}
		if (logicalInputFixture)
		{
			args.push_back("--automatia-test-logical-input-fixture");
		}
		for (int index = 4; index < argc; ++index)
		{
			if (std::strncmp(argv[index], "--automatia-test-progress-before-capture=",
					std::strlen("--automatia-test-progress-before-capture=")) == 0
				|| std::strncmp(argv[index], "--automatia-test-simulation-updates=",
					std::strlen("--automatia-test-simulation-updates=")) == 0)
			{
				args.push_back(argv[index]);
			}
		}
	}
	else if (mode == "--production-restore-child" && argc >= 5)
	{
		args.push_back("--automatia-capsule=" + std::filesystem::absolute(argv[4]).string());
		args.push_back("--automatia-test-restore-report=" + (work / "restore.json").string());
		bool firstTickRequested = false;
		for (int index = 5; index < argc; ++index)
		{
			if (std::strcmp(argv[index], "--automatia-test-first-tick") == 0)
			{
				firstTickRequested = true;
			}
				else if (std::strcmp(argv[index], "--lightball") == 0)
				{
					lightballFixture = true;
				}
			else if (std::strcmp(argv[index], "--automatia-test-multislot-player-fixture") == 0)
			{
				multiSlotPlayerFixture = true;
			}
			else if (std::strcmp(argv[index], "--automatia-test-logical-input-fixture") == 0)
			{
				logicalInputFixture = true;
			}
				else if (std::strncmp(argv[index], "--automatia-test-restore-failure=",
						std::strlen("--automatia-test-restore-failure=")) == 0)
				{
					args.push_back(argv[index]);
				}
				else if (std::strncmp(argv[index], "--automatia-test-simulation-updates=",
						std::strlen("--automatia-test-simulation-updates=")) == 0)
				{
					args.push_back(argv[index]);
				}
				else return 2;
		}
			if (firstTickRequested) args.push_back("--automatia-test-first-tick");
			if (lightballFixture) args.push_back("--automatia-test-lightball");
			if (multiSlotPlayerFixture)
			{
				args.push_back("--automatia-test-multislot-player-fixture");
			}
			if (logicalInputFixture)
			{
				args.push_back("--automatia-test-logical-input-fixture");
			}
	}
	else if (mode == "--production-source-first-tick-child" && (argc == 4 || argc == 5 || pairedFixture))
	{
		automatiaSetMapSeedForTesting(0x3E202611u);
		constexpr Uint32 pairedSequenceSeed = 0x3E202611u;
		map_sequence_rng.seedBytes(&pairedSequenceSeed, sizeof(pairedSequenceSeed));
		args.push_back("--automatia-test-source-first-tick");
		args.push_back("--automatia-test-restore-report=" + (work / "source.json").string());
		if (pairedFixture) args.push_back("--automatia-test-paired-first-tick");
		if (argc == 5 || pairedFixture)
		{
			args.push_back(std::string("--automatia-test-start-map=") + argv[4]);
		}
		if (lightballFixture) args.push_back("--automatia-test-lightball");
	}
	else return 2;
	std::vector<char*> pointers;
	for (std::string& arg : args) pointers.push_back(arg.data());
	return automatia_unused_game_main(static_cast<int>(pointers.size()), pointers.data());
}

int runProductionSourceFirstTickDriver(const std::string& assetRoot,
	const std::string& executablePath)
{
	std::error_code filesystemError;
	const std::filesystem::path assets = std::filesystem::absolute(assetRoot, filesystemError);
	if (filesystemError || !std::filesystem::exists(assets / "maps"))
	{
		std::cerr << "Production source-tick driver requires packaged game data containing maps/\n";
		return 2;
	}
	const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
	const std::filesystem::path work = std::filesystem::temp_directory_path()
		/ ("barony_automatia_source_tick_" + std::to_string(GetCurrentProcessId())
			+ "_" + std::to_string(nonce));
	if (!std::filesystem::create_directory(work, filesystemError) || filesystemError)
	{
		std::cerr << "Could not create disposable source-tick directory: "
			<< filesystemError.message() << '\n';
		return 2;
	}
	const std::filesystem::path executable = std::filesystem::absolute(
		std::filesystem::path(executablePath), filesystemError);
	if (filesystemError)
	{
		std::filesystem::remove_all(work, filesystemError);
		return 2;
	}
	auto quote = [](const std::string& value) { return "\"" + value + "\""; };
	DWORD exitCode = 0;
	const bool childRan = runStartupDriverChild(
		quote(executable.string()) + " --production-source-first-tick-child "
			+ quote(assets.string()) + " " + quote(work.string()),
		assets, 180000, exitCode);
	AutomatiaBugCapsule::Json evidence;
	const bool reportParsed = parseDriverReport(work / "source.json", evidence);
	bool projectionValid = false;
	if (reportParsed
		&& evidence.value("phase", std::string{}) == "production_source_tick"
		&& evidence.contains("post_tick_canonical_hashes")
		&& evidence["post_tick_canonical_hashes"].is_object()
		&& evidence["post_tick_canonical_hashes"].contains("root")
		&& evidence["post_tick_canonical_hashes"]["root"].is_string()
		&& evidence["post_tick_canonical_hashes"]["root"].get<std::string>().size() == 18
		&& evidence.contains("post_tick_entity_state")
		&& evidence["post_tick_entity_state"].is_array()
		&& evidence.contains("post_tick_entity_count")
		&& evidence["post_tick_entity_count"].is_number_unsigned()
		&& evidence["post_tick_entity_state"].size()
			== evidence.value("post_tick_entity_count", std::size_t{0})
		&& evidence.contains("first_tick_readiness")
		&& evidence["first_tick_readiness"].is_object()
		&& evidence["first_tick_readiness"].value(
			"pre_tick_source_geometry_observed", false)
		&& evidence.contains("post_tick_rng")
		&& evidence["post_tick_rng"].is_object())
	{
		projectionValid = true;
		std::array<bool, 5> pathPreviewIndices{};
		std::size_t sentinelEntityCount = 0;
		std::size_t sentinelRegistryMatches = 0;
		for (const auto& entity : evidence["post_tick_entity_state"])
		{
			if (!entity.is_object()
				|| !entity.value("map_list_node_matches", false)
				|| !entity.contains("uid") || !entity.contains("skills"))
			{
				projectionValid = false;
				break;
			}
			const Sint32 uid = entity["uid"].get<Sint32>();
			const std::string behavior = entity.value("behavior", std::string{});
			if (uid > 0)
			{
				if (!entity.value("uid_registry_entry_exists", false)
					|| !entity.value("uid_registry_node_matches", false))
				{
					projectionValid = false;
					break;
				}
				continue;
			}
			if (uid != -3
				|| !entity.value("uid_registry_entry_exists", false)
				|| entity.value("persistent_id", 0) != 0
				|| !entity["skills"].is_array())
			{
				projectionValid = false;
				break;
			}
			++sentinelEntityCount;
			if (entity.value("uid_registry_node_matches", false))
			{
				++sentinelRegistryMatches;
			}
			const auto& flags = entity.value("flags", AutomatiaBugCapsule::Json::object());
			if (!flags.is_object())
			{
				projectionValid = false;
				break;
			}
			if (behavior == "actFlame")
			{
				const Sint32 sprite = entity.value("sprite", -1);
				const Sint32 parentUid = entity.value("parent_uid", 0);
				const std::uint32_t allocator = evidence.value(
					"entity_uid_allocator_after_tick", 0U);
				const Sint32 lifetime = entity["skills"].size() > 0
					? entity["skills"][0].get<Sint32>() : 0;
				if ((sprite != SPRITE_FLAME && sprite != 202 && sprite != 203)
					|| parentUid <= 0 || static_cast<std::uint32_t>(parentUid) >= allocator
					|| lifetime <= 0 || lifetime > TICKS_PER_SECOND + 1
					|| entity.value("tile_index_node_present", false)
					|| entity.value("creature_node_present", false)
					|| entity.value("world_ui_node_present", false)
					|| flags.value("no_update", false) != true
					|| flags.value("passable", false) != true
					|| flags.value("sprite", false) != true
					|| flags.value("unclickable", false) != true
					|| flags.value("overdraw", false) != false
					|| flags.value("genius", false) != false)
				{
					projectionValid = false;
					break;
				}
			}
			else if (behavior == "actMagicRangefinder")
			{
				const Sint32 previewIndex = entity["skills"].size() > 12
					? entity["skills"][12].get<Sint32>() : 0;
				if (entity.value("sprite", 0) != -1
					|| entity.value("parent_uid", 0) != evidence.value("player_entity_uid", 0U)
					|| previewIndex < 1 || previewIndex > 4
					|| pathPreviewIndices[static_cast<std::size_t>(previewIndex)]
					|| entity["skills"].size() <= 2
					|| entity["skills"][2].get<Sint32>()
						!= evidence.value("player_slot", -1)
					|| entity.value("custom_surface_indicator", 0) != 0
					|| entity.value("referenced_by_player_children", false)
					|| entity.value("referenced_by_player_bodyparts", false)
					|| entity.value("tile_index_node_present", false)
					|| entity.value("creature_node_present", false)
					|| entity.value("world_ui_node_present", false)
					|| flags.value("passable", false) != true
					|| flags.value("no_update", false) != true
					|| flags.value("invisible", false) != true
					|| flags.value("overdraw", false) != false)
				{
					projectionValid = false;
					break;
				}
				pathPreviewIndices[static_cast<std::size_t>(previewIndex)] = true;
			}
			else
			{
				projectionValid = false;
				break;
			}
		}
		if (sentinelRegistryMatches > 1
			|| (sentinelEntityCount != 0 && sentinelRegistryMatches != 1))
		{
			projectionValid = false;
		}
		for (const char* const stream : {"local", "net", "map", "map_server", "map_sequence"})
		{
			if (!evidence["post_tick_rng"].contains(stream))
			{
				projectionValid = false;
				break;
			}
		}
		bool torchResourceValid = evidence.contains("post_tick_torch_resources")
			&& evidence["post_tick_torch_resources"].is_array();
		bool capturedGeneratedTorch = false;
		if (torchResourceValid)
		{
			for (const auto& torch : evidence["post_tick_torch_resources"])
			{
				if (!torch.is_object() || !torch.value("map_list_node_matches", false)
					|| !torch.contains("light") || !torch["light"].is_object())
				{
					torchResourceValid = false;
					break;
				}
				const auto& light = torch["light"];
				if (torch.value("uid", 0) == 47 && torch.value("sprite", -1) == 3)
				{
						capturedGeneratedTorch = true;
						torchResourceValid = torchResourceValid
							&& torch.value("ticks", 0) > 0
							&& torch.value("world_ui_tooltip_count", std::size_t{0}) > 0
							&& torch.value("world_ui_tooltip_nodes_match", false)
						&& light.value("pointer_present", false)
						&& light.value("registered_in_light_list", false)
						&& light.value("node_matches_light", false)
						&& light.value("node_list_matches", false)
						&& light.value("local_tiles_bounded", false)
						&& light.contains("local_tiles")
						&& light["local_tiles"].is_array()
						&& !light["local_tiles"].empty();
				}
				if (light.value("pointer_present", false)
					&& (!light.value("registered_in_light_list", false)
						|| !light.value("node_matches_light", false)
						|| !light.value("node_list_matches", false)))
				{
					torchResourceValid = false;
				}
			}
		}
		bool soundSourceStateValid = evidence.contains("pre_tick_sound_source_state")
			&& evidence["pre_tick_sound_source_state"].is_array()
			&& evidence["pre_tick_sound_source_state"].size() == 1
			&& evidence.contains("post_tick_sound_source_state")
			&& evidence["post_tick_sound_source_state"].is_array()
			&& evidence["post_tick_sound_source_state"].size() == 1;
		if (soundSourceStateValid)
		{
			const auto& before = evidence["pre_tick_sound_source_state"][0];
			const auto& after = evidence["post_tick_sound_source_state"][0];
			const Sint32 expectedCircuitOff = 1; // Entity::CIRCUIT_OFF is private and equals 1.
			soundSourceStateValid = before.is_object() && after.is_object()
				&& before.value("uid", 0) == 17 && after.value("uid", 0) == 17
				&& before.value("sprite", -1) == 130 && after.value("sprite", -1) == 130
				&& before.value("ticks", 0U) == 0U && after.value("ticks", 0U) == 1U
				&& before.value("circuit_status", 0) == expectedCircuitOff
				&& after.value("circuit_status", 0) == expectedCircuitOff
				&& before.value("fired", -1) == 0 && after.value("fired", -1) == 0
				&& before.value("sound_id", -1) == 513
				&& after.value("sound_id", -1) == 513
				&& before.value("volume", -1) == 178 && after.value("volume", -1) == 178
				&& before.value("latch", -1) == 0 && after.value("latch", -1) == 0
				&& before.value("delay", -1) == 5 && after.value("delay", -1) == 5
				&& before.value("delay_counter", -1) == 0
				&& after.value("delay_counter", -1) == 5
				&& before.value("origin", -1) == 0 && after.value("origin", -1) == 0
				&& before.value("no_update", false) && after.value("no_update", false)
				&& !before.value("entity_sound_present", true)
				&& !after.value("entity_sound_present", true)
				&& before.value("map_list_node_matches", false)
				&& after.value("map_list_node_matches", false)
				&& before.value("uid_registry_node_matches", false)
				&& after.value("uid_registry_node_matches", false)
				&& before.value("persistent_id", -1) == 1073741911
				&& after.value("persistent_id", -1) == 1073741911
				&& before.value("x", -1.0) == after.value("x", -2.0)
				&& before.value("y", -1.0) == after.value("y", -2.0);
		}
		const bool sourceFlameObserved = evidence.contains("first_tick_sentinel_uid_events")
			&& evidence["first_tick_sentinel_uid_events"].is_array()
			&& std::any_of(evidence["first_tick_sentinel_uid_events"].begin(),
				evidence["first_tick_sentinel_uid_events"].end(), [](const auto& event) {
					return event.is_object()
						&& event.value("uid", 0) == -3
						&& event.value("spawn_behavior_tag", std::string{}) == "actFlame"
						&& event.value("creator_uid", 0) == 47
						&& event.value("creator_sprite", -1) == 3
						&& event.value("creator_behavior_tag", std::string{}) == "actTorch"
						&& event.value("owner_map_list_node_matches", false);
				});
		const bool lightmapEvidenceValid = evidence.contains("post_tick_lightmap_hashes")
			&& evidence["post_tick_lightmap_hashes"].is_array()
			&& evidence["post_tick_lightmap_hashes"].size() == MAXPLAYERS + 1
			&& std::all_of(evidence["post_tick_lightmap_hashes"].begin(),
				evidence["post_tick_lightmap_hashes"].end(), [](const auto& lightmap) {
					return lightmap.is_object()
						&& lightmap.contains("value_count")
						&& lightmap.contains("fnv1a64_double_values")
						&& lightmap["fnv1a64_double_values"].is_string()
						&& lightmap["fnv1a64_double_values"].get<std::string>().size() == 18;
				});
		projectionValid = projectionValid && torchResourceValid && capturedGeneratedTorch
			&& soundSourceStateValid && sourceFlameObserved && lightmapEvidenceValid;
		const auto& hashes = evidence["post_tick_canonical_hashes"];
		if (!hashes.contains("categories") || !hashes["categories"].is_object())
		{
			projectionValid = false;
		}
		else
		{
			for (const char* const category : {"PLAYER", "ENTITIES", "INVENTORY", "PLAYABLE_Z"})
			{
				if (!hashes["categories"].contains(category)
					|| !hashes["categories"][category].is_string()
					|| hashes["categories"][category].get<std::string>().size() != 18)
				{
					projectionValid = false;
					break;
				}
			}
		}
	}
	const bool completed = childRan && reportParsed && projectionValid
		&& evidence.value("success", false)
		&& evidence.value("source_tick_requested", false)
		&& evidence.value("first_tick_requested", false)
		&& evidence.value("first_tick_executed", false)
		&& evidence.value("active_world", false)
		&& evidence.value("map_initialized", false)
		&& evidence.value("player_bound", false)
		&& evidence.value("stat_bound", false)
		&& !evidence.value("restore_active", true)
		&& evidence.value("tick_after", 0U) == evidence.value("tick_before", 0U) + 1
		&& evidence.value("world_state_clear_succeeded", false)
		&& evidence.value("deinit_game_completed", false)
		&& evidence.value("deinit_app_completed", false)
		&& evidence.value("engine_exit_code", -1) == 0
		&& evidence.value("normal_shutdown", false)
		&& evidence["post_tick_canonical_hashes"].value("tick", 0U)
			== evidence.value("tick_after", 0U);
	if (!completed)
	{
		std::cerr << "Production source first-tick driver failed; child exit=" << exitCode
			<< ", report=";
		if (evidence.is_object())
		{
			std::string canonicalRoot = "missing";
			if (evidence.contains("post_tick_canonical_hashes")
				&& evidence["post_tick_canonical_hashes"].is_object())
			{
				canonicalRoot = evidence["post_tick_canonical_hashes"].value(
					"root", std::string{"missing"});
			}
			std::cerr << "phase=" << evidence.value("phase", std::string{"missing"})
				<< ", success=" << evidence.value("success", false)
				<< ", tick=" << evidence.value("tick_before", 0U)
				<< "->" << evidence.value("tick_after", 0U)
				<< ", entities=" << evidence.value("entity_count", std::size_t{0})
				<< ", canonical_root=" << canonicalRoot
				<< ", torch_resources="
				<< (evidence.contains("post_tick_torch_resources")
					&& evidence["post_tick_torch_resources"].is_array()
					? evidence["post_tick_torch_resources"].size() : 0U)
				<< ", normal_shutdown=" << evidence.value("normal_shutdown", false);
			if (evidence.contains("pre_tick_validation_error")
				&& evidence["pre_tick_validation_error"].is_string())
			{
				std::cerr << ", pre_tick_validation_error="
					<< evidence["pre_tick_validation_error"].get<std::string>();
			}
		}
		else
		{
			std::cerr << "missing or invalid";
		}
		std::cerr << '\n';
		const std::filesystem::path childLog = work / "output" / "log.txt";
		std::ifstream logInput(childLog, std::ios::binary);
		if (logInput)
		{
			std::vector<std::string> lines;
			std::string line;
			while (std::getline(logInput, line)) lines.push_back(std::move(line));
			const std::size_t first = lines.size() > 120 ? lines.size() - 120 : 0;
			std::cerr << "Source-tick child log tail (" << childLog.string() << "):\n";
			for (std::size_t index = first; index < lines.size(); ++index)
			{
				std::cerr << lines[index] << '\n';
			}
		}
	}
	else
	{
		std::cout << "Production source-world tick PASS (source half only, not equivalence): tick "
			<< evidence.value("tick_before", 0U) << " -> "
			<< evidence.value("tick_after", 0U) << ", entities="
			<< evidence.value("entity_count", std::size_t{0}) << ", root="
			<< evidence["post_tick_canonical_hashes"].value("root", std::string{})
			<< ", generated Torch UID47/light/tooltip/flame verified, lightmap views="
			<< evidence["post_tick_lightmap_hashes"].size() << '\n';
	}
	if (completed) std::filesystem::remove_all(work, filesystemError);
	else std::cerr << "Preserved source-tick failure evidence at " << work.string() << '\n';
	return completed ? 0 : 1;
}

std::string firstJsonDifference(const AutomatiaBugCapsule::Json& source,
	const AutomatiaBugCapsule::Json& restored, const std::string& path)
{
	if (source.type() != restored.type()) return path + " (JSON type differs)";
	if (source.is_object())
	{
		for (auto it = source.begin(); it != source.end(); ++it)
		{
			const std::string childPath = path.empty() ? it.key() : path + "." + it.key();
			if (!restored.contains(it.key())) return childPath + " (missing in restored state)";
			const std::string childDifference = firstJsonDifference(
				it.value(), restored[it.key()], childPath);
			if (!childDifference.empty()) return childDifference;
		}
		for (auto it = restored.begin(); it != restored.end(); ++it)
		{
			if (!source.contains(it.key()))
			{
				return (path.empty() ? it.key() : path + "." + it.key())
					+ " (unexpected in restored state)";
			}
		}
		return {};
	}
	if (source.is_array())
	{
		if (source.size() != restored.size()) return path + " (array length differs)";
		for (std::size_t index = 0; index < source.size(); ++index)
		{
			const std::string childDifference = firstJsonDifference(source[index],
				restored[index], path + "[" + std::to_string(index) + "]");
			if (!childDifference.empty()) return childDifference;
		}
		return {};
	}
	return source == restored ? std::string{} : path + " (value differs)";
}

bool hasValidTickEvidence(const AutomatiaBugCapsule::Json& report,
	const char* expectedPhase, const unsigned int expectedUpdates = 1U,
	const char* expectedInputPolicy = "default_headless_input_no_injected_events")
{
	if (!report.is_object()
		|| report.value("phase", std::string{}) != expectedPhase
		|| !report.value("success", false)
		|| !report.value("first_tick_requested", false)
		|| !report.value("first_tick_executed", false)
		|| !report.value("active_world", false)
		|| !report.value("map_initialized", false)
		|| !report.value("player_bound", false)
		|| !report.value("stat_bound", false)
		|| report.value("restore_active", true)
		|| report.value("tick_after", 0U) != report.value("tick_before", 0U) + expectedUpdates
		|| report.value("world_state_clear_succeeded", false) != true
		|| report.value("deinit_game_completed", false) != true
		|| report.value("deinit_app_completed", false) != true
		|| report.value("engine_exit_code", -1) != 0
		|| report.value("normal_shutdown", false) != true
		|| report.value("post_shutdown_active_world", true)
		|| report.value("post_shutdown_world_instance_count", std::size_t{SIZE_MAX}) != 0
		|| report.value("post_shutdown_player_slots_null", false) != true
		|| report.value("input_policy", std::string{}) != expectedInputPolicy)
	{
		return false;
	}
	for (const char* field : {
		"pre_tick_canonical_hashes", "pre_tick_canonical_snapshot", "pre_tick_rng",
		"pre_tick_map_geometry", "post_tick_canonical_hashes",
		"post_tick_canonical_snapshot", "post_tick_rng", "post_tick_entity_state"})
		{
			if (!report.contains(field) || report[field].is_null()) return false;
		}
		if (report.value("simulation_updates_requested", 0U) != expectedUpdates
			|| !report.contains("simulation_progression_trace")
			|| !report["simulation_progression_trace"].is_array()
			|| report["simulation_progression_trace"].size() != expectedUpdates)
		{
			return false;
		}
		for (std::size_t index = 0; index < expectedUpdates; ++index)
		{
			const auto& sample = report["simulation_progression_trace"][index];
			if (!sample.is_object()
				|| sample.value("update_index", 0U) != index + 1U
				|| sample.value("tick", 0U)
					!= report.value("tick_before", 0U) + index + 1U
				|| !sample.contains("canonical_hashes")
				|| !sample["canonical_hashes"].is_object()
				|| sample["canonical_hashes"].value("root", std::string{}).size() != 18
				|| !sample.contains("canonical_snapshot")
				|| !sample["canonical_snapshot"].is_object()
				|| !sample.contains("rng") || !sample["rng"].is_object()
				|| !sample.contains("entity_uid_allocator")
				|| !sample.contains("item_uid_allocator")
				|| !sample.contains("entity_count"))
			{
				return false;
			}
			for (const char* stream : {"local", "net", "map", "map_server", "map_sequence"})
			{
				if (!sample["rng"].contains(stream)) return false;
			}
		}
		const auto& preHashes = report["pre_tick_canonical_hashes"];
	const auto& postHashes = report["post_tick_canonical_hashes"];
	if (!preHashes.is_object() || !preHashes.contains("root")
		|| !preHashes["root"].is_string()
		|| !postHashes.is_object() || !postHashes.contains("root")
		|| !postHashes["root"].is_string()
		|| report["pre_tick_map_geometry"].empty()
		|| !report["post_tick_entity_state"].is_array()
		|| !report.contains("post_tick_entity_count")
		|| !report["post_tick_entity_count"].is_number_unsigned()
		|| report["post_tick_entity_state"].size()
			!= report.value("post_tick_entity_count", std::size_t{0}))
	{
		return false;
	}
	for (const char* stream : {"local", "net", "map", "map_server", "map_sequence"})
	{
		if (!report["pre_tick_rng"].contains(stream)
			|| !report["post_tick_rng"].contains(stream)) return false;
	}
	for (const auto& entity : report["post_tick_entity_state"])
	{
		if (!entity.is_object()
			|| !entity.value("map_list_node_matches", false)
			|| !entity.contains("uid") || !entity.contains("skills")) return false;
	}
	return true;
}

bool hasValidTorchCallbackEvidence(const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("post_tick_torch_resources")
		|| !report["post_tick_torch_resources"].is_array()
		|| report["post_tick_torch_resources"].size() != 1
		|| !report.contains("post_tick_entity_state")
		|| !report["post_tick_entity_state"].is_array())
	{
		return false;
	}
	const auto& torch = report["post_tick_torch_resources"][0];
	if (!torch.is_object() || torch.value("sprite", 0) != 3
		|| torch.value("ticks", 0U) == 0
		|| !torch.value("map_list_node_matches", false)
		|| !torch.value("world_ui_tooltip_nodes_match", false)
		|| torch.value("world_ui_tooltip_count", std::size_t{0}) == 0
		|| !torch.contains("entity_world_ui_auxiliary_node_present")
		|| !torch["entity_world_ui_auxiliary_node_present"].is_boolean()
		|| torch.value("entity_world_ui_auxiliary_node_present", true)
		|| !torch.contains("sound_handle_present")
		|| !torch["sound_handle_present"].is_boolean()
		|| !torch.contains("light") || !torch["light"].is_object())
	{
		return false;
	}
	const auto& light = torch["light"];
	if (!light.value("pointer_present", false)
		|| !light.value("registered_in_light_list", false)
		|| !light.value("node_matches_light", false)
		|| !light.value("node_list_matches", false)
		|| !light.value("local_tiles_bounded", false)
		|| !light.contains("local_tiles") || !light["local_tiles"].is_array()
		|| light["local_tiles"].empty()
		|| !light.contains("contribution_layers")
		|| !light["contribution_layers"].is_array()
		|| light["contribution_layers"].empty())
	{
		return false;
	}
	const auto torchUid = torch.value("uid", 0);
	return std::any_of(report["post_tick_entity_state"].begin(),
		report["post_tick_entity_state"].end(),
		[torchUid](const AutomatiaBugCapsule::Json& entity) {
			return entity.is_object() && entity.value("behavior", std::string{}) == "actFlame"
				&& entity.value("uid", 0) == -3
				&& entity.value("parent_uid", 0U) == static_cast<std::uint32_t>(torchUid)
				&& entity.value("map_list_node_matches", false);
		});
}

bool hasValidGeneratedTorchCallbackEvidence(const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("post_tick_torch_resources")
		|| !report["post_tick_torch_resources"].is_array()
		|| !report.contains("post_tick_entity_state")
		|| !report["post_tick_entity_state"].is_array())
	{
		return false;
	}
	bool generatedTorchSeen = false;
	for (const auto& torch : report["post_tick_torch_resources"])
	{
		if (!torch.is_object() || !torch.value("map_list_node_matches", false)
			|| !torch.contains("light") || !torch["light"].is_object())
		{
			return false;
		}
		const auto& light = torch["light"];
		if (light.value("pointer_present", false)
			&& (!light.value("registered_in_light_list", false)
				|| !light.value("node_matches_light", false)
				|| !light.value("node_list_matches", false)
				|| !light.value("local_tiles_bounded", false)
				|| !light.contains("local_tiles") || !light["local_tiles"].is_array()
				|| light["local_tiles"].empty()
				|| !light.contains("contribution_layers")
				|| !light["contribution_layers"].is_array()
				|| light["contribution_layers"].empty()))
		{
			return false;
		}
		if (torch.value("uid", 0) == 47 && torch.value("sprite", -1) == 3)
		{
			generatedTorchSeen = torch.value("ticks", 0U) > 0
				&& torch.value("world_ui_tooltip_count", std::size_t{0}) > 0
				&& torch.value("world_ui_tooltip_nodes_match", false)
				&& !torch.value("entity_world_ui_auxiliary_node_present", true)
				&& light.value("pointer_present", false)
				&& light.value("registered_in_light_list", false)
				&& light.value("node_matches_light", false)
				&& light.value("node_list_matches", false)
				&& light.value("local_tiles_bounded", false)
				&& light.contains("local_tiles") && light["local_tiles"].is_array()
				&& !light["local_tiles"].empty()
				&& light.contains("contribution_layers")
				&& light["contribution_layers"].is_array()
				&& !light["contribution_layers"].empty();
			if (!generatedTorchSeen) return false;
		}
	}
	const bool generatedFlameSeen = std::any_of(
		report["post_tick_entity_state"].begin(),
		report["post_tick_entity_state"].end(), [](const auto& entity) {
			return entity.is_object()
				&& entity.value("behavior", std::string{}) == "actFlame"
				&& entity.value("uid", 0) == -3
				&& entity.value("parent_uid", 0U) == 47U
				&& entity.value("map_list_node_matches", false);
		});
	return generatedTorchSeen && generatedFlameSeen;
}

bool hasValidGeneratedSoundSourceCallbackEvidence(
	const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("pre_tick_sound_source_state")
		|| !report["pre_tick_sound_source_state"].is_array()
		|| report["pre_tick_sound_source_state"].size() != 1
		|| !report.contains("post_tick_sound_source_state")
		|| !report["post_tick_sound_source_state"].is_array()
		|| report["post_tick_sound_source_state"].size() != 1)
	{
		return false;
	}
	const auto& before = report["pre_tick_sound_source_state"][0];
	const auto& after = report["post_tick_sound_source_state"][0];
	if (!before.is_object() || !after.is_object()
		|| !report.contains("tick_before") || !report["tick_before"].is_number_unsigned()
		|| !report.contains("tick_after") || !report["tick_after"].is_number_unsigned()
		|| !report.contains("simulation_updates_requested")
		|| !report["simulation_updates_requested"].is_number_unsigned())
	{
		return false;
	}
	const auto tickBefore = report["tick_before"].get<std::uint64_t>();
	const auto tickAfter = report["tick_after"].get<std::uint64_t>();
	const auto updates = report["simulation_updates_requested"].get<std::uint64_t>();
	if (updates == 0
		|| tickBefore > std::numeric_limits<std::uint64_t>::max() - updates
		|| tickAfter != tickBefore + updates
		|| !before.contains("ticks") || !before["ticks"].is_number_unsigned()
		|| !after.contains("ticks") || !after["ticks"].is_number_unsigned()
		|| before["ticks"].get<std::uint64_t>() != tickBefore
		|| after["ticks"].get<std::uint64_t>() != tickAfter)
	{
		return false;
	}
	// The generated source is powered off. Its production callback reloads
	// the configured delay on every update. A fresh tick-zero source begins
	// at zero; a progressed source has already reached its stable delay.
	const Sint32 expectedDelayBefore = tickBefore == 0 ? 0 : 5;
	return before.value("uid", 0) == 17 && after.value("uid", 0) == 17
		&& before.value("persistent_id", -1) == 1073741911
		&& after.value("persistent_id", -1) == 1073741911
		&& before.value("sprite", -1) == 130 && after.value("sprite", -1) == 130
		&& before.value("ticks", 1U) == tickBefore
		&& after.value("ticks", 0U) == tickAfter
		&& before.value("circuit_status", 0) == 1
		&& after.value("circuit_status", 0) == 1
		&& before.value("fired", -1) == 0 && after.value("fired", -1) == 0
		&& before.value("sound_id", -1) == 513 && after.value("sound_id", -1) == 513
		&& before.value("volume", -1) == 178 && after.value("volume", -1) == 178
		&& before.value("latch", -1) == 0 && after.value("latch", -1) == 0
		&& before.value("delay", -1) == 5 && after.value("delay", -1) == 5
		&& before.value("delay_counter", -1) == expectedDelayBefore
		&& after.value("delay_counter", -1) == 5
		&& before.value("origin", -1) == 0 && after.value("origin", -1) == 0
		&& before.value("no_update", false) && after.value("no_update", false)
		&& !before.value("entity_sound_present", true)
		&& !after.value("entity_sound_present", true)
		&& before.value("map_list_node_matches", false)
		&& after.value("map_list_node_matches", false)
		&& before.value("uid_registry_node_matches", false)
		&& after.value("uid_registry_node_matches", false);
}

bool hasValidPostTickRuntimeLightFieldEvidence(
	const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("post_tick_runtime_light_fields")
		|| !report["post_tick_runtime_light_fields"].is_array()
		|| report["post_tick_runtime_light_fields"].empty())
	{
		return false;
	}
	const auto& lights = report["post_tick_runtime_light_fields"];
	for (std::size_t index = 0; index < lights.size(); ++index)
	{
		const auto& light = lights[index];
		if (!light.is_object()
			|| !light.contains("light_list_order")
			|| !light["light_list_order"].is_number_unsigned()
			|| light["light_list_order"].get<std::size_t>() != index
			|| !light.value("light_present", false)
			|| !light.value("light_node_matches", false)
			|| !light.value("field_fingerprint_valid", false)
			|| !light.contains("field_fingerprint")
			|| !light["field_fingerprint"].is_string()
			|| light["field_fingerprint"].get<std::string>().size() != 18
			|| !light.contains("contribution_layers")
			|| !light["contribution_layers"].is_array()
			|| light["contribution_layers"].empty()
			|| !light.contains("owners") || !light["owners"].is_array())
		{
			return false;
		}
		for (const auto& owner : light["owners"])
		{
			if (!owner.is_object()
				|| !owner.value("map_list_node_matches", false)
				|| !owner.value("uid_registry_node_matches", false))
			{
				return false;
			}
		}
	}
	return true;
}

bool hasValidLightballCallbackEvidence(const AutomatiaBugCapsule::Json& report)
{
	using Json = AutomatiaBugCapsule::Json;
	if (!report.value("lightball_fixture_requested", false)
		|| !report.contains("entity_count")
		|| !report["entity_count"].is_number_unsigned()
		|| !report.contains("post_tick_entity_count")
		|| !report["post_tick_entity_count"].is_number_unsigned()
		|| report.value("post_tick_entity_count", std::size_t{0})
			!= report.value("entity_count", std::size_t{0}) + 1
		|| !report.contains("lightball_callback_state_before")
		|| !report["lightball_callback_state_before"].is_object()
		|| !report.contains("lightball_callback_trace")
		|| !report["lightball_callback_trace"].is_array()
		|| report["lightball_callback_trace"].size() != 80
		|| !report.contains("lightball_client_presentation_trace")
		|| !report["lightball_client_presentation_trace"].is_array()
		|| report["lightball_client_presentation_trace"].size() != 12
		|| !report.contains("lightball_callback_state_after_direct_updates")
		|| !report["lightball_callback_state_after_direct_updates"].is_object()
		|| !report.contains("lightball_callback_state_after_game_tick")
		|| !report["lightball_callback_state_after_game_tick"].is_object()
		|| !report.contains("lightball_teardown")
		|| !report["lightball_teardown"].is_object())
	{
		return false;
	}
	const auto validLiveState = [](const Json& state) {
		if (!state.is_object() || state.value("sprite", -1) != 174
			|| state.value("map_node_matches", false) != true
			|| state.value("uid_registry_matches", false) != true
			|| state.value("tile_index_node_present", false) != true
			|| state.value("tile_index_node_linked", false) != true
			|| state.value("caster_slot", -1) != 0
			|| state.value("caster_entity_registered", false) != true
			|| state.value("caster_hp", 0) <= 0
			|| !state.contains("spell") || !state["spell"].is_object()
			|| !state.contains("light") || !state["light"].is_object()
			|| !state.contains("skills") || !state["skills"].is_array()
			|| state["skills"].size() != 13
			|| !state.contains("floating_skills")
			|| !state["floating_skills"].is_array()
			|| state["floating_skills"].size() != 4)
		{
			return false;
		}
		const auto& spell = state["spell"];
		const auto& light = state["light"];
		return spell.value("id", -1) == SPELL_LIGHT
			&& spell.value("sustain", false)
			&& !spell.value("magicstaff", true)
			&& spell.value("child_node_matches", false)
			&& spell.value("sustain_alias_linked", false)
			&& spell.value("magic_effects_node_absent", false)
			&& light.value("node_linked_to_light_list", false)
			&& light.value("matches_entity_map_tile", false)
			&& light.value("matches_entity_floor", false)
			&& light.contains("field_fingerprint")
			&& light["field_fingerprint"].is_string()
			&& light["field_fingerprint"].get<std::string>().size() == 18
			&& light.contains("contribution_layers")
			&& light["contribution_layers"].is_array()
			&& !light["contribution_layers"].empty()
			&& light.value("registered_light_count", 0U) > 0;
	};
	if (!validLiveState(report["lightball_callback_state_before"])
		|| !validLiveState(report["lightball_callback_state_after_direct_updates"])
		|| !validLiveState(report["lightball_callback_state_after_game_tick"]))
	{
		return false;
	}
	// actMagiclightBall's sustained single-player follow/light branch contains no
	// local_rng draw. Require exact stream preservation for every real callback
	// update; RNG-consuming spell-cast/event behavior is covered separately.
	bool callbackRngStable = true;
	for (std::size_t index = 0; index < report["lightball_callback_trace"].size(); ++index)
	{
		const auto& update = report["lightball_callback_trace"][index];
		if (!update.is_object() || update.value("update", std::size_t{SIZE_MAX}) != index
			|| !update.contains("state") || !validLiveState(update["state"])
			|| !update.contains("caster_position_before")
			|| !update["caster_position_before"].is_array()
			|| update["caster_position_before"].size() != 2
			|| !update.contains("caster_position_after")
			|| !update["caster_position_after"].is_array()
			|| update["caster_position_after"].size() != 2
			|| !update.contains("probe") || !update["probe"].is_object()
			|| !update.contains("map_lightmap_hashes")
			|| !update["map_lightmap_hashes"].is_array()
			|| update["map_lightmap_hashes"].empty()
			|| !update.contains("rng_before") || !update["rng_before"].is_object()
			|| !update.contains("rng_after") || !update["rng_after"].is_object())
		{
			return false;
		}
		if (update["caster_position_before"] == update["caster_position_after"])
		{
			return false;
		}
		const auto& probe = update["probe"];
		if (!probe.contains("tile_queries")
			|| !probe["tile_queries"].is_number_unsigned()
			|| !probe.contains("tile_samples") || !probe["tile_samples"].is_array()
			|| !probe.contains("check_obstacle_queries")
			|| !probe["check_obstacle_queries"].is_number_unsigned()
			|| !probe.contains("collision_samples")
			|| !probe["collision_samples"].is_array()
			|| probe["tile_queries"].get<std::size_t>() != probe["tile_samples"].size()
			|| probe["check_obstacle_queries"].get<std::size_t>()
				!= probe["collision_samples"].size())
		{
			return false;
		}
		callbackRngStable = callbackRngStable
			&& update["rng_before"] == update["rng_after"];
	}
	bool remoteClientRngStable = true;
	std::array<bool, 3> observedLightingStates{};
	double previousFade = -1.0;
	double previousYaw = -1.0;
	std::size_t registeredLightCount = 0;
	for (std::size_t index = 0;
		index < report["lightball_client_presentation_trace"].size(); ++index)
	{
		const auto& update = report["lightball_client_presentation_trace"][index];
		if (!update.is_object()
			|| update.value("update", std::size_t{SIZE_MAX}) != index
			|| update.value("role", std::string{}) != "remote_client"
			|| update.value("client_slot", -1) != MAXPLAYERS - 1
			|| !update.value("production_callback_invoked", false)
			|| !update.contains("state") || !validLiveState(update["state"])
			|| !update.contains("map_lightmap_hashes")
			|| !update["map_lightmap_hashes"].is_array()
			|| update["map_lightmap_hashes"].empty()
			|| !update.contains("rng_before") || !update["rng_before"].is_object()
			|| !update.contains("rng_after") || !update["rng_after"].is_object())
		{
			return false;
		}
		const auto& state = update["state"];
		const auto& skills = state["skills"];
		if (skills.size() <= 11 || !skills[10].is_number_integer()
			|| !skills[11].is_number_integer() || !state.contains("floating_skills")
			|| state["floating_skills"].empty()
			|| !state["floating_skills"][0].is_number()
			|| !state.contains("position") || !state["position"].is_array()
			|| state["position"].size() != 4 || !state["position"][3].is_number())
		{
			return false;
		}
		const int flickerCounter = skills[10].get<int>();
		const int lightingState = skills[11].get<int>();
		if (flickerCounter < 0 || flickerCounter > 5
			|| (lightingState != 1 && lightingState != 2))
		{
			return false;
		}
		observedLightingStates[lightingState] = true;
		const auto count = state["light"].value("registered_light_count", 0U);
		if (count == 0 || (registeredLightCount != 0 && count != registeredLightCount))
		{
			return false;
		}
		registeredLightCount = count;
		const double fade = state["floating_skills"][0].get<double>();
		const double yaw = state["position"][3].get<double>();
		// actMagiclightBall caps fskill[0] at 1.0. Once the source trace has
		// already reached that cap, equal fade values across client updates are
		// correct. Reject regressions and out-of-range values, not saturation.
		if (!std::isfinite(fade) || fade < 0.0 || fade > 1.0
			|| !std::isfinite(yaw)
			|| (previousFade >= 0.0 && fade < previousFade)
			|| (previousYaw >= 0.0 && std::abs(yaw - previousYaw) < 0.009))
		{
			return false;
		}
		previousFade = fade;
		previousYaw = yaw;
		remoteClientRngStable = remoteClientRngStable
			&& update["rng_before"] == update["rng_after"];
	}
	if (!observedLightingStates[1] || !observedLightingStates[2])
	{
		return false;
	}
	const auto& teardown = report["lightball_teardown"];
	if (!teardown.value("requested", false)
		|| !teardown.value("valid_before", false)
		|| !teardown.value("callback_invoked", false)
		|| !teardown.value("entity_removed", false)
		|| !teardown.value("uid_registration_removed", false)
		|| !teardown.value("light_removed", false)
		|| !teardown.value("sustain_alias_removed", false)
		|| !teardown.value("server_unch_verified", false)
		|| teardown.value("remaining_lightball_count", std::size_t{1}) != 0
		|| !teardown.contains("lightmap_hashes_after")
		|| !teardown["lightmap_hashes_after"].is_array()
		|| !teardown.contains("mana_expiration")
		|| !teardown["mana_expiration"].is_object()
		|| !teardown.contains("connected_mana_expiration")
		|| !teardown["connected_mana_expiration"].is_object()
		|| !teardown.contains("client_light_teardown")
		|| !teardown["client_light_teardown"].is_object())
	{
		return false;
	}
	if (!teardown.contains("server_unch") || !teardown["server_unch"].is_object())
	{
		return false;
	}
	const auto& serverUnch = teardown["server_unch"];
	if (!serverUnch.value("production_callback_invoked", false)
		|| !serverUnch.value("captured_before_transport", false)
		|| serverUnch.value("network_delivery_claimed", true)
		|| !serverUnch.value("safe_frame_valid", false)
		|| !serverUnch.value("application_payload_valid", false)
		|| serverUnch.value("application_type", std::string{}) != "UNCH"
		|| serverUnch.value("safe_sender_slot", -1) != 0
		|| serverUnch.value("recipient_slot", -1) != MAXPLAYERS - 1
		|| serverUnch.value("application_slot", -1) != MAXPLAYERS - 1
		|| !serverUnch.value("spell_id_matches", false)
		|| serverUnch.value("spell_id", 0U) == 0
		|| !serverUnch.value("target_address_matches_configured_remote_slot", false)
		|| !serverUnch.value("queue_entry_added", false))
	{
		return false;
	}
	if (!serverUnch.contains("outgoing_packet_trace")
		|| !serverUnch["outgoing_packet_trace"].is_array()
		|| serverUnch["outgoing_packet_trace"].size() != 2
		|| serverUnch["outgoing_packet_trace"][0].value("application_type", std::string{}) != "UNCH"
		|| !serverUnch["outgoing_packet_trace"][0].value("safe_frame_valid", false)
		|| !serverUnch["outgoing_packet_trace"][0].value("queue_entry_added", false)
		|| serverUnch["outgoing_packet_trace"][1].value("application_type", std::string{}) != "ENTD"
		|| !serverUnch["outgoing_packet_trace"][1].value("safe_frame_valid", false)
		|| !serverUnch["outgoing_packet_trace"][1].value("target_address_valid", false))
	{
		return false;
	}
	const auto& expiration = teardown["mana_expiration"];
	if (!expiration.value("cast_via_production_castSpell", false)
		|| !expiration.value("initial_callbacks_created_owned_light", false)
		|| expiration.value("channel_duration", std::size_t{0}) == 0
		|| expiration.value("channel_duration", std::size_t{10001}) > 10000
		|| expiration.value("player_mana_before_depletion", 0) <= 0
		|| !expiration.value("player_mana_depleted_via_safeConsumeMP", false)
		|| !expiration.value("removed_after_channel_expired_without_mana", false)
		|| !expiration.value("server_role_disconnected_slot_checked", false)
		|| expiration.value("disconnected_remote_slot", -1) != MAXPLAYERS - 1
		|| expiration.value("disconnected_remote_slot_packet_attempts", 1U) != 0
		|| !expiration.value("uid_registration_removed", false)
		|| !expiration.value("entity_removed", false)
		|| !expiration.value("light_removed", false)
		|| !expiration.value("sustain_alias_removed", false)
		|| expiration.value("spellcasting_ability_for_expiration_cast", 0)
			< SPELLCASTING_BEGINNER
		|| !expiration.value("skilled_caster_test_setup_applied", false)
		|| !expiration.contains("local_rng_before_cast")
		|| !expiration["local_rng_before_cast"].is_object()
		|| !expiration.contains("local_rng_after_cast")
		|| !expiration["local_rng_after_cast"].is_object())
	{
		return false;
	}
	const auto& connectedExpiration = teardown["connected_mana_expiration"];
	if (!connectedExpiration.value("cast_via_production_castSpell", false)
		|| connectedExpiration.value("spellcasting_ability", 0) < SPELLCASTING_BEGINNER
		|| !connectedExpiration.value("skilled_caster_setup", false)
		|| !connectedExpiration.value("valid_player_and_sustained_spell", false)
		|| connectedExpiration.value("mana_before_depletion", 0) <= 0
		|| !connectedExpiration.value("mana_depleted_via_safeConsumeMP", false)
		|| connectedExpiration.value("channel_duration", std::size_t{0}) == 0
		|| connectedExpiration.value("channel_duration", std::size_t{10001}) > 10000
		|| !connectedExpiration.value("channel_expired_without_mana", false)
		|| !connectedExpiration.value("connected_slot_with_roster_gap", false)
		|| !connectedExpiration.value("slot_13_is_null", false)
		|| !connectedExpiration.value("unch_packet_valid", false)
		|| !connectedExpiration.value("entd_packet_valid", false)
		|| connectedExpiration.value("queue_entries_added", 0U) != 2
		|| !connectedExpiration.value("callback_rng_unchanged", false)
		|| !connectedExpiration.value("callback_uid_allocator_unchanged", false)
		|| !connectedExpiration.value("uid_registration_removed", false)
		|| !connectedExpiration.value("entity_removed", false)
		|| !connectedExpiration.value("owned_light_removed", false)
		|| !connectedExpiration.value("sustain_alias_removed", false)
		|| !connectedExpiration.contains("local_rng_before_cast")
		|| !connectedExpiration["local_rng_before_cast"].is_object()
		|| !connectedExpiration.contains("local_rng_after_cast")
		|| !connectedExpiration["local_rng_after_cast"].is_object()
		|| connectedExpiration["local_rng_before_cast"]
			!= connectedExpiration["local_rng_after_cast"]
		|| !connectedExpiration.contains("unch_packet")
		|| !connectedExpiration["unch_packet"].is_object()
		|| connectedExpiration["unch_packet"].value("type", std::string{}) != "UNCH"
		|| connectedExpiration["unch_packet"].value("safe_sender_slot", -1) != 0
		|| connectedExpiration["unch_packet"].value("application_slot", -1) != MAXPLAYERS - 1
		|| !connectedExpiration["unch_packet"].value("spell_id_matches", false)
		|| connectedExpiration["unch_packet"].value("packet_length", 0) != 18
		|| !connectedExpiration["unch_packet"].value("safe_frame_valid", false)
		|| !connectedExpiration["unch_packet"].value("target_address_valid", false)
		|| connectedExpiration["unch_packet"].value("recipient_slot", -1) != MAXPLAYERS - 1
		|| !connectedExpiration["unch_packet"].value("queue_entry_added", false)
		|| !connectedExpiration.contains("outgoing_packet_trace")
		|| !connectedExpiration["outgoing_packet_trace"].is_array()
		|| connectedExpiration["outgoing_packet_trace"].size() != 2
		|| connectedExpiration["outgoing_packet_trace"][0].value("type", std::string{}) != "UNCH"
		|| !connectedExpiration["outgoing_packet_trace"][0].value("safe_frame_valid", false)
		|| !connectedExpiration["outgoing_packet_trace"][0].value("target_valid", false)
		|| !connectedExpiration["outgoing_packet_trace"][0].value("queue_entry_added", false)
		|| connectedExpiration["outgoing_packet_trace"][1].value("type", std::string{}) != "ENTD"
		|| !connectedExpiration["outgoing_packet_trace"][1].value("safe_frame_valid", false)
		|| !connectedExpiration["outgoing_packet_trace"][1].value("target_valid", false)
		|| !connectedExpiration["outgoing_packet_trace"][1].value("queue_entry_added", false))
	{
		return false;
	}
	const auto& clientTeardown = teardown["client_light_teardown"];
	if (!clientTeardown.value("server_safe_entd_payload_reused", false)
		|| !clientTeardown.value("server_entd_uid_matches_client_replica", false)
		|| !clientTeardown.value("production_client_callback_invoked", false)
		|| !clientTeardown.value("client_local_light_created", false)
		|| !clientTeardown.value("malformed_delete_rejected_without_mutation", false)
		|| !clientTeardown.value("production_entd_handler_invoked", false)
		|| !clientTeardown.value("entity_registration_removed", false)
		|| !clientTeardown.value("entity_list_node_removed", false)
		|| !clientTeardown.value("client_light_unlinked", false)
		|| !clientTeardown.value("sustain_alias_removed", false)
		|| !clientTeardown.value("single_removed_entity_tombstone_created_and_cleaned", false)
		|| clientTeardown.value("client_local_light_handle_serialized", true))
	{
		return false;
	}
	if (report.value("phase", std::string{}) == "production_source_tick")
	{
		if (!report.contains("lightball_setup") || !report["lightball_setup"].is_object())
		{
			return false;
		}
		const auto& setup = report["lightball_setup"];
		if (setup.value("collision_api", std::string{})
				!= "production_clipMove_and_TileEntityList_updateEntity"
			|| setup.value("callback_updates", 0) != 51
			|| !setup.contains("collision_steps") || !setup["collision_steps"].is_array()
			|| setup["collision_steps"].size() != 49
			|| !setup.contains("callback_probe_totals")
			|| !setup["callback_probe_totals"].is_object()
			|| setup["callback_probe_totals"].value("tile_queries", 0U) == 0
			|| setup["callback_probe_totals"].value("check_obstacle_queries", 0U) == 0
			|| !setup.contains("callback_rng_after_initialization")
			|| !setup["callback_rng_after_initialization"].is_object()
			|| !setup.contains("local_rng_after_setup")
			|| !setup["local_rng_after_setup"].is_object())
		{
			return false;
		}
		const auto& collisionSteps = setup["collision_steps"];
		const auto validPair = [](const Json& value) {
			return value.is_array() && value.size() == 2
				&& value[0].is_number() && value[1].is_number()
				&& std::isfinite(value[0].get<double>())
				&& std::isfinite(value[1].get<double>());
		};
		if (!setup.contains("initial_player_position")
			|| !validPair(setup["initial_player_position"])
			|| !setup.contains("bounded_collision_walk_endpoint")
			|| !validPair(setup["bounded_collision_walk_endpoint"])
			|| !setup.contains("bounded_collision_walk_actual_distance")
			|| !setup["bounded_collision_walk_actual_distance"].is_number()
			|| !setup.contains("sum_of_clipMove_returns")
			|| !setup["sum_of_clipMove_returns"].is_number()
			|| !collisionSteps[0].is_object()
			|| !collisionSteps[0].contains("x")
			|| !collisionSteps[0]["x"].is_number()
			|| !collisionSteps[0].contains("y")
			|| !collisionSteps[0]["y"].is_number()
			|| std::abs(collisionSteps[0]["x"].get<double>()
				- setup["bounded_collision_walk_endpoint"][0].get<double>()) > 1e-6
			|| std::abs(collisionSteps[0]["y"].get<double>()
				- setup["bounded_collision_walk_endpoint"][1].get<double>()) > 1e-6)
		{
			return false;
		}
		const double initialDx = setup["bounded_collision_walk_endpoint"][0].get<double>()
			- setup["initial_player_position"][0].get<double>();
		const double initialDy = setup["bounded_collision_walk_endpoint"][1].get<double>()
			- setup["initial_player_position"][1].get<double>();
		const double actualWalkDistance = std::hypot(initialDx, initialDy);
		if (!std::isfinite(actualWalkDistance)
			|| std::abs(actualWalkDistance
				- setup["bounded_collision_walk_actual_distance"].get<double>()) > 1e-6
			|| std::abs(actualWalkDistance
				- setup["sum_of_clipMove_returns"].get<double>()) > 1e-6)
		{
			return false;
		}
		for (std::size_t stepIndex = 0; stepIndex < 48; ++stepIndex)
		{
			const auto& step = collisionSteps[stepIndex + 1];
			const auto& previous = collisionSteps[stepIndex];
			if (!step.is_object() || step.value("step", std::size_t{SIZE_MAX}) != stepIndex
				|| !step.contains("x") || !step["x"].is_number()
				|| !step.contains("y") || !step["y"].is_number()
				|| !step.contains("distance") || !step["distance"].is_number()
				|| !previous.contains("x") || !previous["x"].is_number()
				|| !previous.contains("y") || !previous["y"].is_number())
			{
				return false;
			}
			const double dx = step["x"].get<double>() - previous["x"].get<double>();
			const double dy = step["y"].get<double>() - previous["y"].get<double>();
			const double actualDistance = std::hypot(dx, dy);
			const double recordedDistance = step["distance"].get<double>();
			if (!std::isfinite(actualDistance) || !std::isfinite(recordedDistance)
				|| actualDistance <= 0.0 || std::abs(actualDistance - recordedDistance) > 1e-6)
			{
				return false;
			}
		}
	}
	return callbackRngStable && remoteClientRngStable;
}

bool hasValidRestoredPlayerSlotRoster(const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("first_tick_readiness")
		|| !report["first_tick_readiness"].is_object())
	{
		return false;
	}
	const auto& readiness = report["first_tick_readiness"];
	if (!readiness.contains("pre_tick_restored_player_slots")
		|| !readiness["pre_tick_restored_player_slots"].is_array()
		|| !readiness.contains("pre_tick_restored_player_slot_count")
		|| !readiness["pre_tick_restored_player_slot_count"].is_number_unsigned())
	{
		return false;
	}
	const auto& slots = readiness["pre_tick_restored_player_slots"];
	if (slots.size() < 2
		|| readiness["pre_tick_restored_player_slot_count"].get<std::size_t>() != slots.size())
	{
		return false;
	}
	int previousSlot = -1;
	bool localSlotPresent = false;
	for (const auto& value : slots)
	{
		if (!value.is_number_integer()) return false;
		const int slot = value.get<int>();
		if (slot < 0 || slot >= MAXPLAYERS || slot <= previousSlot) return false;
		previousSlot = slot;
		localSlotPresent = localSlotPresent || slot == report.value("player_slot", -1);
	}
	return localSlotPresent;
}

bool hasRequiredRestoredPlayerSlotRoster(
	const AutomatiaBugCapsule::Json& report, const bool multiSlotPlayerFixture,
	const AutomatiaBugCapsule::Json& expectedPlayerBindings = AutomatiaBugCapsule::Json{})
{
	if (multiSlotPlayerFixture)
	{
		return hasValidRestoredPlayerSlotRoster(report);
	}
	if (!report.contains("first_tick_readiness")
		|| !report["first_tick_readiness"].is_object())
	{
		return false;
	}
	const auto& readiness = report["first_tick_readiness"];
	if (!readiness.contains("pre_tick_restored_player_slots")
		|| !readiness["pre_tick_restored_player_slots"].is_array()
		|| report.value("player_slot", -1) != 0)
	{
		return false;
	}
	const auto& slots = readiness["pre_tick_restored_player_slots"];
	if (expectedPlayerBindings.is_array() && !expectedPlayerBindings.empty())
	{
		if (!readiness.contains("pre_tick_restored_player_slot_count")
			|| !readiness["pre_tick_restored_player_slot_count"].is_number_unsigned()
			|| readiness["pre_tick_restored_player_slot_count"].get<std::size_t>()
				!= slots.size()
			|| !readiness.contains("pre_tick_restored_player_bindings")
			|| readiness["pre_tick_restored_player_bindings"] != expectedPlayerBindings
			|| !readiness.contains("pre_tick_connected_player_slots")
			|| !readiness["pre_tick_connected_player_slots"].is_array())
		{
			return false;
		}
		AutomatiaBugCapsule::Json expectedSlots = AutomatiaBugCapsule::Json::array();
		AutomatiaBugCapsule::Json expectedConnectedSlots =
			AutomatiaBugCapsule::Json::array();
		int previousSlot = -1;
		for (const auto& binding : expectedPlayerBindings)
		{
			if (!binding.is_object()
				|| !binding.contains("player_index")
				|| !binding["player_index"].is_number_integer()
				|| !binding.contains("connected")
				|| !binding["connected"].is_boolean())
			{
				return false;
			}
			const int slot = binding["player_index"].get<int>();
			if (slot < 0 || slot >= MAXPLAYERS || slot <= previousSlot)
			{
				return false;
			}
			previousSlot = slot;
			expectedSlots.push_back(slot);
			if (binding["connected"].get<bool>())
			{
				expectedConnectedSlots.push_back(slot);
			}
		}
		return expectedSlots == slots
			&& expectedConnectedSlots == readiness["pre_tick_connected_player_slots"]
			&& expectedConnectedSlots == AutomatiaBugCapsule::Json::array({0})
			&& report.value("player_slot", -1) == 0;
	}
	return slots.size() == 1
		&& readiness.value("pre_tick_restored_player_slot_count", std::size_t{0}) == 1
		&& slots[0].is_number_integer()
		&& slots[0].get<int>() == 0;
}

bool hasValidProductionMultiSlotCapture(const AutomatiaBugCapsule::Json& checkpoint)
{
	using Json = AutomatiaBugCapsule::Json;
	if (!checkpoint.is_object() || !checkpoint.contains("runtime_state")
		|| !checkpoint["runtime_state"].is_object())
	{
		return false;
	}
	const Json& runtime = checkpoint["runtime_state"];
	if (!runtime.contains("player_slots") || !runtime["player_slots"].is_array()
		|| runtime["player_slots"].size() != MAXPLAYERS
		|| !runtime.contains("engine_object_graph")
		|| !runtime["engine_object_graph"].is_object())
	{
		return false;
	}
	const Json& graph = runtime["engine_object_graph"];
	if (!graph.contains("player_bindings") || !graph["player_bindings"].is_array()
		|| graph["player_bindings"].size() != MAXPLAYERS)
	{
		return false;
	}
	std::unordered_set<std::uint32_t> ownedItemUids;
	std::unordered_set<std::uint32_t> playerEntityUids;
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		const Json& slotState = runtime["player_slots"][slot];
		const Json& binding = graph["player_bindings"][slot];
		if (!slotState.is_object() || slotState.value("slot", -1) != slot
			|| !slotState.contains("player") || !slotState["player"].is_object()
			|| !binding.is_object()
			|| binding.value("player_index", -1) != slot
			|| binding.value("entity_uid", 0U)
				!= slotState["player"].value("entity_uid", 0U)
			|| !binding.contains("connected") || !binding["connected"].is_boolean()
			|| binding["connected"].get<bool>() != (slot == 0)
			|| !playerEntityUids.insert(binding.value("entity_uid", 0U)).second)
		{
			return false;
		}
		const Json& player = slotState["player"];
		if (!slotState.contains("inventories")
			|| !slotState["inventories"].is_array()
			|| !player.contains("equipment_bindings")
			|| !player["equipment_bindings"].is_array()
			|| !player.contains("normal_hotbar_item_uids")
			|| !player["normal_hotbar_item_uids"].is_array()
			|| !player.contains("magic_hotbar_item_uids")
			|| !player["magic_hotbar_item_uids"].is_array()
			|| !player.contains("alternate_hotbar_item_uids")
			|| !player["alternate_hotbar_item_uids"].is_array()
			|| player["normal_hotbar_item_uids"].size() != NUM_HOTBAR_SLOTS
			|| player["magic_hotbar_item_uids"].size() != NUM_HOTBAR_SLOTS
			|| player["alternate_hotbar_item_uids"].size() != NUM_HOTBAR_ALTERNATES
			|| player.value("entity_uid", 0U) == 0
			|| player.value("slot", -1) != slot)
		{
			return false;
		}
		std::unordered_set<std::uint32_t> slotItemUids;
		for (const Json& item : slotState["inventories"])
		{
			if (!item.is_object() || !item.contains("uid")
				|| !item["uid"].is_number_unsigned()
				|| !item.contains("container") || !item["container"].is_string()
				|| !item.contains("owner_uid") || !item["owner_uid"].is_number_unsigned())
			{
				return false;
			}
			const std::uint32_t uid = item["uid"].get<std::uint32_t>();
			if (uid == 0 || !slotItemUids.insert(uid).second
				|| !ownedItemUids.insert(uid).second)
			{
				return false;
			}
		}
		std::uint32_t weaponUid = 0;
		std::uint32_t shieldUid = 0;
		std::unordered_set<std::string> equipmentSlots;
		for (const Json& equipment : player["equipment_bindings"])
		{
			if (!equipment.is_object()
				|| !equipment.contains("slot") || !equipment["slot"].is_string()
				|| !equipment.contains("item_uid")
				|| !equipment["item_uid"].is_number_unsigned()
				|| !equipmentSlots.insert(equipment["slot"].get<std::string>()).second)
			{
				return false;
			}
			const std::string equipmentSlot = equipment["slot"].get<std::string>();
			const std::uint32_t itemUid = equipment["item_uid"].get<std::uint32_t>();
			if (equipmentSlot == "weapon") weaponUid = itemUid;
			if (equipmentSlot == "shield") shieldUid = itemUid;
		}
		if (weaponUid == 0 || shieldUid == 0 || weaponUid == shieldUid
			|| slotItemUids.count(weaponUid) == 0 || slotItemUids.count(shieldUid) == 0)
		{
			return false;
		}
		for (const Json& item : slotState["inventories"])
		{
			const std::uint32_t uid = item["uid"].get<std::uint32_t>();
			if ((uid == weaponUid || uid == shieldUid)
				&& (item.value("container", std::string{}) != "inventory"
					|| item.value("owner_uid", 0U)
						!= player.value("entity_uid", 0U)))
			{
				return false;
			}
		}
		const std::size_t normalIndex = static_cast<std::size_t>(slot)
			% NUM_HOTBAR_SLOTS;
		const std::size_t magicIndex = (static_cast<std::size_t>(slot) + 1)
			% NUM_HOTBAR_SLOTS;
		const std::size_t alternateWeaponIndex = (static_cast<std::size_t>(slot) + 2)
			% NUM_HOTBAR_SLOTS;
		const std::size_t alternateShieldIndex = (alternateWeaponIndex + 1)
			% NUM_HOTBAR_SLOTS;
		const std::size_t alternate = static_cast<std::size_t>(slot)
			% NUM_HOTBAR_ALTERNATES;
		if (!player["alternate_hotbar_item_uids"][alternate].is_array()
			|| player["alternate_hotbar_item_uids"][alternate].size()
				!= NUM_HOTBAR_SLOTS
			|| player["normal_hotbar_item_uids"][normalIndex] != weaponUid
			|| player["magic_hotbar_item_uids"][magicIndex] != shieldUid
			|| player["alternate_hotbar_item_uids"][alternate][alternateWeaponIndex]
				!= weaponUid
			|| player["alternate_hotbar_item_uids"][alternate][alternateShieldIndex]
				!= shieldUid)
		{
			return false;
		}
		auto hotbarReferencesOwnedItems = [&slotItemUids](const Json& slots) {
			return std::all_of(slots.begin(), slots.end(), [&slotItemUids](const Json& value) {
				if (!value.is_number_unsigned()) return false;
				const std::uint32_t uid = value.get<std::uint32_t>();
				return uid == 0 || slotItemUids.count(uid) != 0;
			});
		};
		if (!hotbarReferencesOwnedItems(player["normal_hotbar_item_uids"])
			|| !hotbarReferencesOwnedItems(player["magic_hotbar_item_uids"]))
		{
			return false;
		}
		for (const Json& alternateSlots : player["alternate_hotbar_item_uids"])
		{
			if (!alternateSlots.is_array() || alternateSlots.size() != NUM_HOTBAR_SLOTS
				|| !hotbarReferencesOwnedItems(alternateSlots)) return false;
		}
	}
	return true;
}

bool hasValidFifteenSlotOwnershipEvidence(
	const AutomatiaBugCapsule::Json& report, const bool restored)
{
	using Json = AutomatiaBugCapsule::Json;
	if (!report.is_object()
		|| report.value("multi_slot_player_fixture_requested", false) != true
		|| !report.contains("pre_tick_player_ownership")
		|| !report["pre_tick_player_ownership"].is_array()
		|| report["pre_tick_player_ownership"].size() != MAXPLAYERS
		|| !report.contains("pre_tick_candidate_binding_slots")
		|| !report["pre_tick_candidate_binding_slots"].is_array()
		|| report["pre_tick_candidate_binding_slots"].size() != MAXPLAYERS)
	{
		return false;
	}
	std::unordered_set<std::uint32_t> entityUids;
	std::unordered_set<std::uint32_t> itemUids;
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		const Json& ownership = report["pre_tick_player_ownership"][slot];
		const Json& candidate = report["pre_tick_candidate_binding_slots"][slot];
		if (!ownership.is_object() || ownership.value("slot", -1) != slot
			|| ownership.value("player_num", -1) != slot
			|| ownership.value("entity_slot", -1) != slot
			|| ownership.value("entity_uid", 0U) == 0
			|| !entityUids.insert(ownership.value("entity_uid", 0U)).second
			|| ownership.value("entity_stats_match_global_stat", false) != true
				|| ownership.value("map_entity_node_matches", false) != true
				|| ownership.value("map_uid_registry_matches", false) != true
				|| ownership.value("world_state_entity_matches", false) != true
				|| ownership.value("world_state_occupant_present", false) != true
				|| ownership.value("single_player_primary", false) != (slot == 0)
			|| ownership.value("network_client", true) != false
			|| ownership.value("map_owned_disconnected_player", slot == 0) != (slot != 0)
			|| !ownership.contains("inventory_items")
			|| !ownership["inventory_items"].is_array()
			|| !ownership.contains("equipment") || !ownership["equipment"].is_object()
			|| !ownership.contains("normal_hotbar_item_uids")
			|| !ownership["normal_hotbar_item_uids"].is_array()
			|| ownership["normal_hotbar_item_uids"].size() != NUM_HOTBAR_SLOTS
			|| !ownership.contains("magic_hotbar_item_uids")
			|| !ownership["magic_hotbar_item_uids"].is_array()
			|| ownership["magic_hotbar_item_uids"].size() != NUM_HOTBAR_SLOTS
			|| !ownership.contains("alternate_hotbar_item_uids")
			|| !ownership["alternate_hotbar_item_uids"].is_array()
			|| ownership["alternate_hotbar_item_uids"].size() != NUM_HOTBAR_ALTERNATES
			|| !candidate.is_object() || candidate.value("slot", -1) != slot
			|| !candidate.contains("candidate_binding_matches_global_stat")
			|| !candidate["candidate_binding_matches_global_stat"].is_boolean()
			|| candidate["candidate_binding_matches_global_stat"].get<bool>() != restored)
		{
			return false;
		}
		std::unordered_set<std::uint32_t> slotItemUids;
		for (const Json& item : ownership["inventory_items"])
		{
			if (!item.is_object() || !item.contains("uid")
				|| !item["uid"].is_number_unsigned()
				|| !item.contains("owner_uid") || !item["owner_uid"].is_number_unsigned()
				|| item.value("list_node_matches", false) != true)
			{
				return false;
			}
			const std::uint32_t uid = item["uid"].get<std::uint32_t>();
			if (uid == 0 || !slotItemUids.insert(uid).second || !itemUids.insert(uid).second)
			{
				return false;
			}
		}
		const Json& equipment = ownership["equipment"];
		for (const char* name : {"helmet", "breastplate", "gloves", "shoes", "shield",
			"weapon", "cloak", "amulet", "ring", "mask"})
		{
			const std::string uidKey = std::string(name) + "_uid";
			const std::string ownedKey = std::string(name) + "_owned";
			if (!equipment.contains(uidKey) || !equipment[uidKey].is_number_unsigned()
				|| !equipment.contains(ownedKey) || !equipment[ownedKey].is_boolean())
			{
				return false;
			}
			const std::uint32_t uid = equipment[uidKey].get<std::uint32_t>();
			if (equipment[ownedKey].get<bool>() != (uid == 0 || slotItemUids.count(uid) != 0))
			{
				return false;
			}
		}
		const std::uint32_t entityUid = ownership["entity_uid"].get<std::uint32_t>();
		const std::uint32_t weaponUid = equipment["weapon_uid"].get<std::uint32_t>();
		const std::uint32_t shieldUid = equipment["shield_uid"].get<std::uint32_t>();
		if (weaponUid == 0 || shieldUid == 0 || weaponUid == shieldUid
			|| slotItemUids.count(weaponUid) == 0 || slotItemUids.count(shieldUid) == 0)
		{
			return false;
		}
		for (const Json& item : ownership["inventory_items"])
		{
			const std::uint32_t uid = item["uid"].get<std::uint32_t>();
			if ((uid == weaponUid || uid == shieldUid)
				&& item["owner_uid"].get<std::uint32_t>() != entityUid)
			{
				return false;
			}
		}
		const std::size_t normalIndex = static_cast<std::size_t>(slot) % NUM_HOTBAR_SLOTS;
		const std::size_t magicIndex = (static_cast<std::size_t>(slot) + 1) % NUM_HOTBAR_SLOTS;
		const std::size_t alternateIndex = (static_cast<std::size_t>(slot) + 2) % NUM_HOTBAR_SLOTS;
		const std::size_t alternateShieldIndex = (alternateIndex + 1) % NUM_HOTBAR_SLOTS;
		const std::size_t alternate = static_cast<std::size_t>(slot) % NUM_HOTBAR_ALTERNATES;
		if (ownership.value("fixture_normal_index", NUM_HOTBAR_SLOTS) != normalIndex
			|| ownership.value("fixture_magic_index", NUM_HOTBAR_SLOTS) != magicIndex
			|| ownership.value("fixture_alternate_index", NUM_HOTBAR_ALTERNATES) != alternate
			|| ownership.value("fixture_alternate_weapon_index", NUM_HOTBAR_SLOTS)
				!= alternateIndex
			|| ownership.value("fixture_alternate_shield_index", NUM_HOTBAR_SLOTS)
				!= alternateShieldIndex
			|| ownership["normal_hotbar_item_uids"][normalIndex] != weaponUid
			|| ownership["magic_hotbar_item_uids"][magicIndex] != shieldUid)
		{
			return false;
		}
		for (const Json& hotbarUid : ownership["normal_hotbar_item_uids"])
		{
			if (!hotbarUid.is_number_unsigned()
				|| (hotbarUid.get<std::uint32_t>() != 0
					&& slotItemUids.count(hotbarUid.get<std::uint32_t>()) == 0)) return false;
		}
		for (const Json& hotbarUid : ownership["magic_hotbar_item_uids"])
		{
			if (!hotbarUid.is_number_unsigned()
				|| (hotbarUid.get<std::uint32_t>() != 0
					&& slotItemUids.count(hotbarUid.get<std::uint32_t>()) == 0)) return false;
		}
		for (const Json& alternateSlots : ownership["alternate_hotbar_item_uids"])
		{
			if (!alternateSlots.is_array() || alternateSlots.size() != NUM_HOTBAR_SLOTS)
			{
				return false;
			}
			for (const Json& hotbarUid : alternateSlots)
			{
				if (!hotbarUid.is_number_unsigned()
					|| (hotbarUid.get<std::uint32_t>() != 0
						&& slotItemUids.count(hotbarUid.get<std::uint32_t>()) == 0)) return false;
			}
		}
		if (!ownership["alternate_hotbar_item_uids"][alternate].is_array()
			|| ownership["alternate_hotbar_item_uids"][alternate][alternateIndex] != weaponUid
			|| ownership["alternate_hotbar_item_uids"][alternate][alternateShieldIndex]
				!= shieldUid)
		{
			return false;
		}
	}
	return true;
}

bool hasValidFifteenSlotTickEvidence(
	const AutomatiaBugCapsule::Json& report, const bool restored)
{
	using Json = AutomatiaBugCapsule::Json;
	auto hasAllSlotHashes = [](const Json& snapshot) {
		if (!snapshot.is_object() || !snapshot.contains("player_runtime_hashes")
			|| !snapshot["player_runtime_hashes"].is_object()
			|| !snapshot["player_runtime_hashes"].contains("active_slots")
			|| !snapshot["player_runtime_hashes"]["active_slots"].is_array()
			|| snapshot["player_runtime_hashes"]["active_slots"].size() != MAXPLAYERS)
		{
			return false;
		}
		for (int slot = 0; slot < MAXPLAYERS; ++slot)
		{
			const Json& entry = snapshot["player_runtime_hashes"]["active_slots"][slot];
			if (!entry.is_object() || entry.value("slot", -1) != slot
				|| entry.value("hash", std::string{}).empty())
			{
				return false;
			}
		}
		return true;
	};
	if (!report.is_object() || !report.contains("pre_tick_canonical_snapshot")
		|| !report.contains("post_tick_canonical_snapshot")
		|| !hasAllSlotHashes(report["pre_tick_canonical_snapshot"]))
	{
		return false;
	}
	// The bounded source fixture carries 15 map-owned slot projections into the
	// first-tick checkpoint. The real single-player map bootstrap then leaves the
	// primary slot as the active Player projection; the paired driver still compares
	// the complete production post-tick snapshots between source and restored runs.
	const Json& postTickHashes = report["post_tick_canonical_snapshot"];
	if (!postTickHashes.is_object()
		|| !postTickHashes.contains("player_runtime_hashes")
		|| !postTickHashes["player_runtime_hashes"].is_object()
		|| !postTickHashes["player_runtime_hashes"].contains("active_slots")
		|| !postTickHashes["player_runtime_hashes"]["active_slots"].is_array()
		|| postTickHashes["player_runtime_hashes"]["active_slots"].empty())
	{
		return false;
	}
	bool primarySlotObserved = false;
	std::set<int> postTickSlots;
	for (const Json& entry : postTickHashes["player_runtime_hashes"]["active_slots"])
	{
		if (!entry.is_object() || !entry.contains("slot") || !entry["slot"].is_number_integer()
			|| !entry.contains("hash") || !entry["hash"].is_string()
			|| entry["hash"].get<std::string>().empty())
		{
			return false;
		}
		const int slot = entry["slot"].get<int>();
		if (slot < 0 || slot >= MAXPLAYERS || !postTickSlots.insert(slot).second)
		{
			return false;
		}
		primarySlotObserved = primarySlotObserved || slot == 0;
	}
	if (!primarySlotObserved)
	{
		return false;
	}
	if (!hasValidFifteenSlotOwnershipEvidence(report, restored))
	{
		return false;
	}
	if (!restored)
	{
		return true;
	}
	if (!report.contains("first_tick_readiness")
		|| !report["first_tick_readiness"].is_object())
	{
		return false;
	}
	const Json& readiness = report["first_tick_readiness"];
	if (!readiness.contains("pre_tick_restored_player_slots")
		|| !readiness["pre_tick_restored_player_slots"].is_array()
		|| readiness["pre_tick_restored_player_slots"].size() != MAXPLAYERS
		|| readiness.value("pre_tick_restored_player_slot_count", 0U) != MAXPLAYERS)
	{
		return false;
	}
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		if (readiness["pre_tick_restored_player_slots"][slot] != slot)
		{
			return false;
		}
	}
	return true;
}

bool hasValidLadderCallbackEvidence(const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("post_tick_entity_state")
		|| !report["post_tick_entity_state"].is_array())
	{
		return false;
	}
	std::size_t ladderCount = 0;
	for (const auto& entity : report["post_tick_entity_state"])
	{
		if (!entity.is_object()
			|| entity.value("behavior", std::string{}) != "actLadder")
		{
			continue;
		}
		++ladderCount;
		if (entity.value("sprite", 0) != 161
			|| entity.value("ticks", 0U) != 1
			|| entity.value("persistent_id", -1) < 0
			|| !entity.value("map_list_node_matches", false)
			|| !entity.value("uid_registry_node_matches", false)
			|| entity.value("world_ui_node_present", true)
			|| !entity.contains("skills") || !entity["skills"].is_array()
			|| entity["skills"].size() <= 3
			|| entity["skills"][1].get<Sint32>() != TICKS_PER_SECOND * 30
			|| entity["skills"][3].get<Sint32>() != 0)
		{
			return false;
		}
	}
	return ladderCount == 1;
}

bool hasValidSoundSourceCallbackEvidence(const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("pre_tick_sound_source_state")
		|| !report["pre_tick_sound_source_state"].is_array()
		|| report["pre_tick_sound_source_state"].size() != 2
		|| !report.contains("post_tick_sound_source_state")
		|| !report["post_tick_sound_source_state"].is_array()
		|| report["post_tick_sound_source_state"].size() != 2)
	{
		return false;
	}
	std::array<std::uint32_t, 2> seenUids{};
	std::array<std::int32_t, 2> seenPersistentIds{};
	bool primarySourceSeen = false;
	bool distantSourceSeen = false;
	for (std::size_t index = 0;
		index < report["pre_tick_sound_source_state"].size(); ++index)
	{
		const auto& before = report["pre_tick_sound_source_state"][index];
		if (!before.is_object() || before.value("uid", 0) <= 0)
		{
			return false;
		}
		const auto afterIt = std::find_if(
			report["post_tick_sound_source_state"].begin(),
			report["post_tick_sound_source_state"].end(),
			[&before](const auto& candidate) {
				return candidate.is_object()
					&& candidate.value("uid", -1) == before.value("uid", 0);
			});
		if (afterIt == report["post_tick_sound_source_state"].end())
		{
			return false;
		}
		const auto& after = *afterIt;
		const std::size_t uidIndex = index;
		seenUids[uidIndex] = static_cast<std::uint32_t>(before.value("uid", 0));
		seenPersistentIds[uidIndex] = before.value("persistent_id", -1);
		const double x = before.value("x", -1.0);
		const double y = before.value("y", -1.0);
		if (x == 4.0 * 16.0 + 8.0 && y == 4.0 * 16.0 + 8.0)
		{
			primarySourceSeen = true;
			if (before.value("persistent_id", -1) != 4)
			{
				return false;
			}
		}
		else if (x == 10.0 * 16.0 + 8.0 && y == 10.0 * 16.0 + 8.0)
		{
			distantSourceSeen = true;
		}
		else
		{
			return false;
		}
		if (before.value("persistent_id", -1) < 0
			|| before.value("persistent_id", -1) != after.value("persistent_id", -2)
			|| before.value("sprite", 0) != 130
			|| after.value("sprite", 0) != 130
			|| before.value("ticks", 1U) != 0U
			|| after.value("ticks", 0U) != 1U
			|| before.value("circuit_status", 0) != 1
			|| after.value("circuit_status", 0) != 1
			|| before.value("fired", 1) != 0
			|| after.value("fired", 1) != 0
			|| before.value("sound_id", 0) != 513
			|| after.value("sound_id", 0) != 513
			|| before.value("volume", 0) != 178
			|| after.value("volume", 0) != 178
			|| before.value("latch", 1) != 0
			|| after.value("latch", 1) != 0
			|| before.value("delay", 0) != 5
			|| after.value("delay", 0) != 5
			|| before.value("delay_counter", -1) != 0
			|| after.value("delay_counter", -1) != 5
			|| before.value("origin", -1) != 0
			|| after.value("origin", -1) != 0
			|| before.value("x", -1.0) != after.value("x", -2.0)
			|| before.value("y", -1.0) != after.value("y", -2.0)
			|| !before.value("no_update", false)
			|| !after.value("no_update", false)
			|| before.value("light_present", true)
			|| after.value("light_present", true)
			|| before.value("entity_sound_present", true)
			|| after.value("entity_sound_present", true)
			|| !before.value("map_list_node_matches", false)
			|| !after.value("map_list_node_matches", false)
			|| !before.value("uid_registry_node_matches", false)
			|| !after.value("uid_registry_node_matches", false))
		{
			return false;
		}
	}
	return primarySourceSeen && distantSourceSeen
		&& seenUids[0] != seenUids[1]
		&& seenPersistentIds[0] != seenPersistentIds[1];
}

bool hasValidFurnitureCallbackEvidence(const AutomatiaBugCapsule::Json& report)
{
	if (!report.contains("pre_tick_chair_furniture_state")
		|| !report["pre_tick_chair_furniture_state"].is_array()
		|| report["pre_tick_chair_furniture_state"].size() != 1
		|| !report.contains("post_tick_chair_furniture_state")
		|| !report["post_tick_chair_furniture_state"].is_array()
		|| report["post_tick_chair_furniture_state"].size() != 1)
	{
		return false;
	}
	const auto& before = report["pre_tick_chair_furniture_state"][0];
	const auto& after = report["post_tick_chair_furniture_state"][0];
	if (!before.is_object() || !after.is_object()
		|| before.value("uid", 0) <= 0
		|| before.value("uid", 0) != after.value("uid", -1)
		|| before.value("persistent_id", -1) != 7
		|| before.value("persistent_id", -1) != after.value("persistent_id", -2)
		|| before.value("sprite", 0) != 272 || after.value("sprite", 0) != 272
		|| before.value("behavior", std::string{}) != "actFurniture"
		|| after.value("behavior", std::string{}) != "actFurniture"
		|| before.value("furniture_type", -1) != FURNITURE_CHAIR
		|| after.value("furniture_type", -1) != FURNITURE_CHAIR
		|| before.value("ticks", UINT32_MAX) != 0
		|| after.value("ticks", 0U) != 1
		|| !before.contains("position") || !before["position"].is_array()
		|| before["position"].size() != 4
		|| !after.contains("position") || !after["position"].is_array()
		|| after["position"].size() != 4
		|| before["position"][0].get<double>() != 3.0 * 16.0 + 8.0
		|| before["position"][1].get<double>() != 8.0 * 16.0 + 8.0
		|| before["position"][2].get<double>() != 8.0
		|| before["position"] != after["position"]
		|| before.value("initialized", -1) != 0
		|| after.value("initialized", 0) != 1
		|| before.value("health", -1) != 0
		|| after.value("health", 0) < 4 || after.value("health", 0) > 7
		|| after.value("max_health", 0) != after.value("health", -1)
		|| after.value("old_health", 0) != after.value("health", -1)
		|| before.value("max_health", -1) != 0
		|| before.value("old_health", -1) != 0
		|| !before.value("burnable", false) || !after.value("burnable", false)
		|| before.value("burning", true) || after.value("burning", true)
		|| before.value("parent_uid", UINT32_MAX) != 0
		|| after.value("parent_uid", UINT32_MAX) != 0
		|| !before.contains("children") || !before["children"].is_array()
		|| !after.contains("children") || !after["children"].is_array()
		|| !before["children"].empty() || !after["children"].empty()
		|| !before.value("map_list_node_matches", false)
		|| !after.value("map_list_node_matches", false)
		|| !before.value("uid_registry_node_matches", false)
		|| !after.value("uid_registry_node_matches", false)
		|| before.value("world_ui_node_present", true)
		|| after.value("world_ui_node_present", true)
		|| before.value("creature_node_present", true)
		|| after.value("creature_node_present", true)
		|| before.value("light_present", true) || after.value("light_present", true)
		|| before.value("entity_sound_present", true)
		|| after.value("entity_sound_present", true)
		|| !before.value("entity_rng_present", false)
		|| !after.value("entity_rng_present", false)
		|| !before.contains("entity_rng_state")
		|| !before["entity_rng_state"].is_object()
		|| !after.contains("entity_rng_state")
		|| !after["entity_rng_state"].is_object())
	{
		return false;
	}
	const auto& beforeRng = before["entity_rng_state"];
	const auto& afterRng = after["entity_rng_state"];
	return beforeRng.value("seeded", false)
		&& afterRng.value("seeded", false)
		&& beforeRng.value("bytes_read", UINT64_MAX) == 0
		&& afterRng.value("bytes_read", 0ULL) == 4
		&& beforeRng.value("seed_size", 0) == 4
		&& afterRng.value("seed_size", 0) == 4;
}

int runProductionSourceRestoreFirstTickEquivalenceDriver(
	const std::string& assetRoot, const std::string& executablePath,
	const bool generatedWorld = false, const bool lightballFixture = false,
	const bool multiSlotPlayerFixture = false,
		const unsigned int progressUpdates = 0U,
		const unsigned int simulationUpdates = 1U,
		const bool logicalInputFixture = false)
{
	using Json = AutomatiaBugCapsule::Json;
	if (multiSlotPlayerFixture && (!generatedWorld || lightballFixture))
	{
		std::cerr << "The multi-slot child-process fixture requires generated Start Map without the Lightball fixture\n";
		return 2;
	}
	if (progressUpdates > 10U || simulationUpdates == 0U || simulationUpdates > 5U
		|| (logicalInputFixture && progressUpdates == 0U))
	{
		std::cerr << "Production progression fixture requires at most ten pre-capture and five comparison updates, and logical Input requires a progressed checkpoint\n";
		return 2;
	}
	std::error_code filesystemError;
	const std::filesystem::path assets = std::filesystem::absolute(assetRoot, filesystemError);
	if (filesystemError || !std::filesystem::exists(assets / "maps"))
	{
		std::cerr << "Paired production tick driver requires packaged data containing maps/\n";
		return 2;
	}
	const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
	const std::filesystem::path work = std::filesystem::temp_directory_path()
		/ ("barony_automatia_paired_tick_" + std::to_string(GetCurrentProcessId())
			+ "_" + std::to_string(nonce));
	if (!std::filesystem::create_directory(work, filesystemError) || filesystemError)
	{
		std::cerr << "Could not create disposable paired-tick work directory: "
			<< filesystemError.message() << '\n';
		return 2;
	}
	const std::filesystem::path executable = std::filesystem::absolute(
		std::filesystem::path(executablePath), filesystemError);
	// Generated mode must use doNewGame()'s ordinary generated Start Map path.
	// Passing "Start Map" through the custom challenge-map seam calls loadMap()
	// on that literal filename and leaves the active map without a WorldState
	// identity, so use an empty override for the production-generated case.
	const std::string mapName = generatedWorld
		? std::string{} : "automatia_phase3e_equivalence";
	const std::filesystem::path output = work / "output";
	std::string fixtureError;
	bool mapPrepared = false;
	if (generatedWorld)
	{
		std::filesystem::create_directories(output, filesystemError);
		mapPrepared = !filesystemError;
	}
	else
	{
		mapPrepared = writePhase3EProductionMap(output, fixtureError);
	}
	if (filesystemError || !mapPrepared)
	{
		std::cerr << "Could not prepare paired production map: "
			<< (filesystemError ? filesystemError.message() : fixtureError) << '\n';
		std::filesystem::remove_all(work, filesystemError);
		return 2;
	}
	auto quote = [](const std::string& value) { return "\"" + value + "\""; };
	const std::string prefix = quote(executable.string());
	const std::string lightballArgument = lightballFixture ? " --lightball" : "";
	const std::string multiSlotArgument = multiSlotPlayerFixture
		? " --automatia-test-multislot-player-fixture" : "";
	const std::string logicalInputArgument = logicalInputFixture
		? " --automatia-test-logical-input-fixture" : "";
	const std::string progressArgument = progressUpdates == 0U ? std::string{}
		: " --automatia-test-progress-before-capture=" + std::to_string(progressUpdates);
	const std::string simulationArgument = simulationUpdates == 1U ? std::string{}
		: " --automatia-test-simulation-updates=" + std::to_string(simulationUpdates);
	DWORD exitCode = 0;
	const bool captureRan = runStartupDriverChild(prefix
		+ " --production-capture-child " + quote(assets.string()) + " "
		+ quote(work.string()) + " " + quote(mapName) + " --paired"
		+ lightballArgument + multiSlotArgument + logicalInputArgument
		+ progressArgument + simulationArgument,
		assets, 180000, exitCode);
	Json captureEvidence;
	Json expectedPlayerBindings = Json::array();
	const bool captured = captureRan
		&& parseDriverReport(work / "capture.json", captureEvidence)
		&& captureEvidence.value("phase", std::string{}) == "production_capture"
		&& captureEvidence.value("success", false)
		&& captureEvidence.value("player_bound", false)
		&& captureEvidence.value("stat_bound", false)
		&& captureEvidence.value("progress_updates_before_capture", UINT32_MAX)
			== progressUpdates
		&& captureEvidence.value("tick", UINT32_MAX) == progressUpdates
			&& (progressUpdates == 0U
				|| (captureEvidence.value("act_hud_weapon_callbacks_before_capture", 0ULL) > 0
					&& captureEvidence.value("act_hud_arm_callbacks_before_capture", 0ULL) > 0))
		&& std::filesystem::exists(work / "capsule" / "manifest.json")
		&& std::filesystem::exists(work / "capsule" / "checkpoint.json")
		&& std::filesystem::exists(work / "capsule" / "character.json");
	if (!captured)
	{
		std::cerr << "Production source capsule capture for paired tick failed, child exit="
			<< exitCode << ", report="
			<< (captureEvidence.is_object() ? captureEvidence.dump() : "missing") << '\n';
		const std::filesystem::path captureLog = output / "log.txt";
		std::ifstream logInput(captureLog, std::ios::binary);
		if (logInput)
		{
			std::vector<std::string> lines;
			std::string line;
			while (std::getline(logInput, line)) lines.push_back(std::move(line));
			const std::size_t first = lines.size() > 100 ? lines.size() - 100 : 0;
			std::cerr << "Capture child log tail (" << captureLog.string() << "):\n";
			for (std::size_t index = first; index < lines.size(); ++index)
			{
				std::cerr << lines[index] << '\n';
			}
		}
		std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
		return 1;
	}
	{
		Json checkpoint;
		std::ifstream checkpointInput(work / "capsule" / "checkpoint.json",
			std::ios::binary);
		if (!checkpointInput)
		{
			std::cerr << "Captured Player checkpoint could not be reopened for exact roster validation\n";
			std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
			return 1;
		}
		try
		{
			checkpointInput >> checkpoint;
		}
		catch (const std::exception& exception)
		{
			std::cerr << "Captured Player checkpoint is invalid JSON: "
				<< exception.what() << '\n';
			std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
			return 1;
		}
		if (!checkpoint.is_object()
			|| !checkpoint.contains("runtime_state")
			|| !checkpoint["runtime_state"].is_object()
			|| !checkpoint["runtime_state"].contains("engine_object_graph")
			|| !checkpoint["runtime_state"]["engine_object_graph"].is_object()
			|| !checkpoint["runtime_state"]["engine_object_graph"].contains("player_bindings")
			|| !checkpoint["runtime_state"]["engine_object_graph"]["player_bindings"].is_array()
			|| checkpoint["runtime_state"]["engine_object_graph"]["player_bindings"].empty())
		{
			std::cerr << "Captured runtime graph omitted its nonempty Player binding roster\n";
			std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
			return 1;
		}
		expectedPlayerBindings
			= checkpoint["runtime_state"]["engine_object_graph"]["player_bindings"];
	}
	if (logicalInputFixture)
	{
		Json checkpoint;
		std::ifstream checkpointInput(work / "capsule" / "checkpoint.json",
			std::ios::binary);
		if (!checkpointInput)
		{
			std::cerr << "Logical Input source checkpoint could not be reopened\n";
			std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
			return 1;
		}
		try
		{
			checkpointInput >> checkpoint;
		}
		catch (const std::exception& exception)
		{
			std::cerr << "Logical Input source checkpoint JSON is invalid: "
				<< exception.what() << '\n';
			return 1;
		}
		bool attackHeldAtCapture = false;
		if (checkpoint.is_object()
			&& checkpoint.contains("logical_input_snapshot")
			&& checkpoint["logical_input_snapshot"].is_object())
		{
			const Json& snapshot = checkpoint["logical_input_snapshot"];
			if (snapshot.value("version", 0) == 1
				&& snapshot.value("slot", -1) == 0
				&& snapshot.value("disabled", true) == false
				&& snapshot.contains("actions") && snapshot["actions"].is_array())
			{
				for (const Json& action : snapshot["actions"])
				{
					if (action.is_object()
						&& action.value("action", std::string{}) == "Attack"
						&& action.value("binary", false)
						&& action.value("analog", 0.0) == 1.0
						&& !action.value("consumed", true)
						&& action.value("held_ticks", UINT64_MAX)
							== progressUpdates)
					{
						attackHeldAtCapture = true;
						break;
					}
				}
			}
		}
		if (!attackHeldAtCapture)
		{
			std::cerr << "Captured checkpoint did not contain the expected bounded synthetic Attack action state\n";
			std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
			return 1;
		}
	}
	if (multiSlotPlayerFixture)
	{
		const Json& fixture = captureEvidence.value("multi_slot_player_setup", Json::object());
		if (!fixture.is_object()
			|| fixture.value("role", std::string{})
				!= "single_player_primary_with_disconnected_map_owned_slots"
			|| fixture.value("primary_slot", -1) != 0
			|| fixture.value("player_slot_count", 0U) != MAXPLAYERS
			|| fixture.value("network_client_count", 1U) != 0
			|| !fixture.contains("slots") || !fixture["slots"].is_array()
			|| fixture["slots"].size() != MAXPLAYERS)
		{
			std::cerr << "Production source fixture evidence omitted the 15-slot single-player/map-owned topology\n";
			std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
			return 1;
		}
		for (int slot = 0; slot < MAXPLAYERS; ++slot)
		{
			const Json& entry = fixture["slots"][slot];
			if (!entry.is_object() || entry.value("slot", -1) != slot
				|| entry.value("single_player_primary", false) != (slot == 0)
				|| entry.value("network_client", true) != false
				|| entry.value("map_owned_disconnected_player", slot == 0) != (slot != 0)
				|| !entry.value("inventory_owns_weapon_and_shield", false))
			{
				std::cerr << "Production source fixture metadata is invalid for slot " << slot << '\n';
				std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
				return 1;
			}
		}
		Json checkpoint;
		std::ifstream checkpointInput(work / "capsule" / "checkpoint.json",
			std::ios::binary);
		if (!checkpointInput)
		{
			std::cerr << "Multi-slot source checkpoint could not be reopened\n";
			return 1;
		}
		try
		{
			checkpointInput >> checkpoint;
		}
		catch (const std::exception& exception)
		{
			std::cerr << "Multi-slot source checkpoint JSON is invalid: "
				<< exception.what() << '\n';
			return 1;
		}
		if (!hasValidProductionMultiSlotCapture(checkpoint))
		{
			std::cerr << "Production source capsule did not preserve all 15 disconnected/primary Player slots and per-slot inventory/equipment/hotbar ownership\n";
			std::cerr << "Preserved disposable failure evidence at " << work.string() << '\n';
			return 1;
		}
	}
	if (lightballFixture)
	{
		struct ScopedLightballValidationPlayerRoster
		{
			decltype(multiplayer) previousMode = multiplayer;
			std::array<Player*, MAXPLAYERS> previousPlayers{};
			std::array<std::unique_ptr<Player>, MAXPLAYERS> validationPlayers{};
			bool ready = false;

			ScopedLightballValidationPlayerRoster()
			{
				for (int slot = 0; slot < MAXPLAYERS; ++slot)
				{
					previousPlayers[slot] = players[slot];
				}
				multiplayer = SINGLE;
				for (int slot = 0; slot < MAXPLAYERS; ++slot)
				{
					validationPlayers[slot].reset(new (std::nothrow) Player(
						slot, false, Player::DetachedCandidateTag{}));
					if (!validationPlayers[slot])
					{
						return;
					}
					players[slot] = validationPlayers[slot].get();
				}
				ready = true;
			}

			~ScopedLightballValidationPlayerRoster()
			{
				for (int slot = 0; slot < MAXPLAYERS; ++slot)
				{
					players[slot] = previousPlayers[slot];
				}
				multiplayer = previousMode;
			}
		};
		ScopedLightballValidationPlayerRoster validationRoster;
		if (!validationRoster.ready)
		{
			std::cerr << "Could not construct the bounded single-player Player roster for Lightball graph validation\n";
			return 1;
		}
		Json checkpoint;
		std::ifstream checkpointInput(work / "capsule" / "checkpoint.json",
			std::ios::binary);
		if (!checkpointInput)
		{
			std::cerr << "Lightball negative graph regressions could not reopen the captured checkpoint\n";
			return 1;
		}
		try
		{
			checkpointInput >> checkpoint;
		}
		catch (const std::exception& exception)
		{
			std::cerr << "Lightball checkpoint JSON is invalid: " << exception.what() << '\n';
			return 1;
		}
		if (!checkpoint.contains("runtime_state")
			|| !checkpoint["runtime_state"].contains("engine_object_graph"))
		{
			std::cerr << "Lightball source checkpoint omitted its native runtime graph\n";
			return 1;
		}
		const Json graph = checkpoint["runtime_state"]["engine_object_graph"];
		if (!graph.contains("entities") || !graph["entities"].is_array()
			|| !graph.contains("map_instance") || !graph["map_instance"].is_string()
			|| !graph.contains("player_bindings")
			|| !graph["player_bindings"].is_array())
		{
			std::cerr << "Lightball source graph omitted entity, map, or Player binding records\n";
			return 1;
		}
		expectedPlayerBindings = graph["player_bindings"];
		std::size_t lightballIndex = graph["entities"].size();
		std::size_t lightballCount = 0;
		for (std::size_t index = 0; index < graph["entities"].size(); ++index)
		{
			const auto& entity = graph["entities"][index];
			const std::string behavior = entity.value("behavior", std::string{});
			if (behavior == "magic_light_ball_flicker_on"
				|| behavior == "magic_light_ball_flicker_off")
			{
				lightballIndex = index;
				++lightballCount;
			}
		}
		if (lightballCount != 1)
		{
			std::cerr << "Production source graph did not contain exactly one supported Lightball callback owner\n";
			return 1;
		}
		std::string rejection;
		const std::string mapIdentity = graph["map_instance"].get<std::string>();
		if (!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
				graph, mapIdentity, rejection))
		{
			std::cerr << "Captured Lightball control graph failed validation in its required single-player Player-roster context: "
				<< rejection << '\n';
			return 1;
		}
		auto requireRejected = [&](const char* label, const Json& candidate,
			const char* diagnostic) {
			rejection.clear();
			if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
				candidate, mapIdentity, rejection)
				|| rejection.find(diagnostic) == std::string::npos)
			{
				std::cerr << "Malformed Lightball graph was not rejected with expected diagnostic: "
					<< label << ": " << rejection << '\n';
				return false;
			}
			return true;
		};
		Json missingLight = graph;
		missingLight["entities"][lightballIndex]["runtime_light"] = nullptr;
		if (!requireRejected("missing owned Light", missingLight,
			"missing its owned production Light")) return 1;
		Json misownedLight = graph;
		misownedLight["entities"][lightballIndex]["runtime_light"]["owner_uid"] =
			graph["entities"][lightballIndex]["runtime_light"]["owner_uid"]
				.get<std::uint32_t>() + 1U;
		if (!requireRejected("wrong Light owner", misownedLight,
			"Entity runtime Light")) return 1;
		Json danglingCaster = graph;
		danglingCaster["entities"][lightballIndex]["parent_uid"] = UINT32_MAX;
		if (!requireRejected("unresolved caster UID", danglingCaster,
			"engine entity parent identity is unresolved")) return 1;
		Json invalidGeometry = graph;
		invalidGeometry["entities"][lightballIndex]["position"][0] = -1.0;
		if (!requireRejected("out-of-map callback position", invalidGeometry,
			"actMagiclightBall")) return 1;
		Json invalidCallbackPhase = graph;
		invalidCallbackPhase["entities"][lightballIndex]["skills"][8] = 362;
		if (!requireRejected("unsupported hover phase", invalidCallbackPhase,
			"actMagiclightBall identity")) return 1;
		Json validBetweenFlickerTransitions = graph;
		validBetweenFlickerTransitions["entities"][lightballIndex]["skills"][10] = 4;
		validBetweenFlickerTransitions["entities"][lightballIndex]["skills"][11] = 2;
		rejection.clear();
		if (!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			validBetweenFlickerTransitions, mapIdentity, rejection))
		{
			std::cerr << "Production Lightball base Light during the flicker counter interval was rejected: "
				<< rejection << '\n';
			return 1;
		}
		Json impossibleFlickerTransitionLight = graph;
		impossibleFlickerTransitionLight["entities"][lightballIndex]["skills"][10] = 0;
		impossibleFlickerTransitionLight["entities"][lightballIndex]["skills"][11] = 2;
		if (!requireRejected("phase-transition flicker Light mismatch",
			impossibleFlickerTransitionLight,
			"actMagiclightBall authored Light")) return 1;
		Json missingSpellOwnership = graph;
		missingSpellOwnership["entities"][lightballIndex]["owned_spell_children"] = Json::array();
		missingSpellOwnership["entities"][lightballIndex]["child_layout"] = Json::array();
		if (!requireRejected("missing channel Spell alias ownership",
			missingSpellOwnership, "actMagiclightBall identity")) return 1;
	}
	if (generatedWorld && !lightballFixture && !multiSlotPlayerFixture
		&& progressUpdates == 3U)
	{
		Json checkpoint;
		std::ifstream checkpointInput(work / "capsule" / "checkpoint.json",
			std::ios::binary);
		if (!checkpointInput)
		{
			std::cerr << "Generated nametag graph checkpoint could not be reopened\n";
			return 1;
		}
		try
		{
			checkpointInput >> checkpoint;
		}
		catch (const std::exception& exception)
		{
			std::cerr << "Generated nametag checkpoint JSON is invalid: "
				<< exception.what() << '\n';
			return 1;
		}
		if (!checkpoint.contains("runtime_state")
			|| !checkpoint["runtime_state"].contains("engine_object_graph"))
		{
			std::cerr << "Generated nametag checkpoint omitted its engine graph\n";
			return 1;
		}
		const Json graph = checkpoint["runtime_state"]["engine_object_graph"];
		if (!graph.contains("entities") || !graph["entities"].is_array()
			|| !graph.contains("map_instance")
			|| !graph["map_instance"].is_string())
		{
			std::cerr << "Generated nametag graph omitted entity or map identity records\n";
			return 1;
		}
		std::size_t nametagIndex = graph["entities"].size();
		std::size_t nametagCount = 0;
		for (std::size_t index = 0; index < graph["entities"].size(); ++index)
		{
			if (graph["entities"][index].value("behavior", std::string{})
				== "player_nametag_slot0")
			{
				nametagIndex = index;
				++nametagCount;
			}
		}
		if (nametagCount != 1)
		{
			std::cerr << "Generated single-player graph did not contain exactly one supported slot-0 nametag\n";
			return 1;
		}
		std::string rejection;
		const std::string mapIdentity = graph["map_instance"].get<std::string>();
		if (!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			graph, mapIdentity, rejection))
		{
			std::cerr << "Captured generated slot-0 nametag graph failed positive validation: "
				<< rejection << '\n';
			return 1;
		}
		auto requireNametagRejected = [&](const char* label, const Json& candidate) {
			rejection.clear();
			if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
				candidate, mapIdentity, rejection)
				|| rejection.find("primary Player nametag identity")
					== std::string::npos)
			{
				std::cerr << "Malformed generated nametag graph was not rejected with its identity diagnostic: "
					<< label << ": " << rejection << '\n';
				return false;
			}
			return true;
		};
		Json voiceIconState = graph;
		voiceIconState["entities"][nametagIndex]["skills"][3] = 1;
		if (!requireNametagRejected("hidden voice-icon skill state", voiceIconState))
		{
			return 1;
		}
		Json invalidAllyIndex = graph;
		invalidAllyIndex["entities"][nametagIndex]["skills"][42] = 0;
		if (!requireNametagRejected("non-default monster ally index", invalidAllyIndex))
		{
			return 1;
		}
		Json nonPlayerColor = graph;
		nonPlayerColor["entities"][nametagIndex]["skills"][1] = 0;
		if (!requireNametagRejected("uninitialized player color", nonPlayerColor))
		{
			return 1;
		}
	}
	if (!generatedWorld)
	{
		std::ifstream checkpointInput(work / "capsule" / "checkpoint.json",
			std::ios::binary);
		Json checkpoint;
		if (!checkpointInput)
		{
			std::cerr << "Source-captured capsule checkpoint could not be reopened for graph rejection tests\n";
			return 1;
		}
		try
		{
			checkpointInput >> checkpoint;
		}
		catch (const std::exception& exception)
		{
			std::cerr << "Source-captured capsule checkpoint is invalid JSON: "
				<< exception.what() << '\n';
			return 1;
		}
		if (!checkpoint.contains("runtime_state")
			|| !checkpoint["runtime_state"].contains("engine_object_graph"))
		{
			std::cerr << "Source-captured checkpoint omitted its runtime object graph\n";
			return 1;
		}
		const Json graph = checkpoint["runtime_state"]["engine_object_graph"];
		std::size_t soundSourceIndex = graph["entities"].size();
		std::size_t distantSoundSourceIndex = graph["entities"].size();
		std::size_t circuitIndex = graph["entities"].size();
		std::size_t chairIndex = graph["entities"].size();
		std::size_t soundSourceCount = 0;
		std::size_t circuitCount = 0;
		std::size_t chairCount = 0;
		for (std::size_t index = 0; index < graph["entities"].size(); ++index)
		{
			if (graph["entities"][index].value("behavior", std::string{})
				== "furniture_chair_init")
			{
				++chairCount;
				const auto& position = graph["entities"][index]["position"];
				if (graph["entities"][index].value("persistent_id", -1) == 7
					&& position[0].get<double>() == 3.0 * 16.0 + 8.0
					&& position[1].get<double>() == 8.0 * 16.0 + 8.0
					&& position[2].get<double>() == 8.0)
				{
					chairIndex = index;
				}
			}
			if (graph["entities"][index].value("behavior", std::string{})
				== "circuit")
			{
				++circuitCount;
				const auto& position = graph["entities"][index]["position"];
				if (position[0].get<double>() == 5.0 * 16.0 + 8.0
					&& position[1].get<double>() == 4.0 * 16.0 + 8.0)
				{
					circuitIndex = index;
				}
			}
			if (graph["entities"][index].value("behavior", std::string{})
				== "sound_source_off_first_tick")
			{
				++soundSourceCount;
				const auto& position = graph["entities"][index]["position"];
				if (position[0].get<double>() == 4.0 * 16.0 + 8.0
					&& position[1].get<double>() == 4.0 * 16.0 + 8.0)
				{
					soundSourceIndex = index;
				}
				else if (position[0].get<double>() == 10.0 * 16.0 + 8.0
					&& position[1].get<double>() == 10.0 * 16.0 + 8.0)
				{
					distantSoundSourceIndex = index;
				}
			}
		}
		if (soundSourceCount != 2 || circuitCount != 1 || chairCount != 1
			|| circuitIndex == graph["entities"].size()
			|| chairIndex == graph["entities"].size()
			|| soundSourceIndex == graph["entities"].size()
			|| distantSoundSourceIndex == graph["entities"].size())
		{
			std::cerr << "Source graph did not preserve both SoundSources, their OFF wire, and the chair identity\n";
			return 1;
		}
		std::string rejection;
		Json initializedChair = graph;
		initializedChair["entities"][chairIndex]["skills"][1] = 1;
		rejection.clear();
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			initializedChair, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("chair initializer identity") == std::string::npos)
		{
			std::cerr << "Already-initialized chair was not rejected before activation: "
				<< rejection << '\n';
			return 1;
		}
		Json chairIdleWithoutRngDraw = graph;
		auto& chairIdleRecord = chairIdleWithoutRngDraw["entities"][chairIndex];
		chairIdleRecord["behavior"] = "furniture_chair_active";
		chairIdleRecord["age_ticks"] = static_cast<std::uint64_t>(1);
		chairIdleRecord["skills"][1] = 1;
		chairIdleRecord["skills"][4] = 7;
		chairIdleRecord["skills"][9] = 7;
		chairIdleRecord["skills"][15] = 7;
		rejection.clear();
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			chairIdleWithoutRngDraw, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("active furniture chair identity") == std::string::npos)
		{
			std::cerr << "Chair idle identity without its one initialization RNG draw was not rejected: "
				<< rejection << '\n';
			return 1;
		}
		Json parentedChair = graph;
		parentedChair["entities"][chairIndex]["parent_uid"] = UINT32_MAX;
		rejection.clear();
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			parentedChair, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("chair initializer identity") == std::string::npos)
		{
			std::cerr << "Unexpected chair parent ownership was not rejected before activation: "
				<< rejection << '\n';
			return 1;
		}
		Json advancedChairRng = graph;
		advancedChairRng["entities"][chairIndex]["entity_rng"]["bytes_read"]
			= static_cast<std::uint64_t>(4);
		rejection.clear();
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			advancedChairRng, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("chair initializer identity") == std::string::npos)
		{
			std::cerr << "Chair with pre-consumed initializer RNG was not rejected: "
				<< rejection << '\n';
			return 1;
		}
		Json connectedSoundSources = graph;
		connectedSoundSources["entities"][distantSoundSourceIndex]["position"][0]
			= 5.0 * 16.0 + 8.0;
		connectedSoundSources["entities"][distantSoundSourceIndex]["position"][1]
			= 4.0 * 16.0 + 8.0;
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			connectedSoundSources, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("connected to another powerable Entity") == std::string::npos
			|| rejection.find("shortest conservative topology path: UID ") == std::string::npos
			|| rejection.find(" -> UID ") == std::string::npos
			|| rejection.find("[other powerable]") == std::string::npos)
		{
			std::cerr << "Connected SoundSource circuit topology was not rejected before activation: "
				<< rejection << '\n';
			return 1;
		}
		rejection.clear();
		Json poweredCircuit = graph;
		poweredCircuit["entities"][circuitIndex]["skills"][28] = 2;
		rejection.clear();
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			poweredCircuit, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("connected to another powerable Entity") == std::string::npos
			|| rejection.find("[actCircuit]") == std::string::npos
			|| rejection.find("circuit_status 2") == std::string::npos)
		{
			std::cerr << "Powered circuit wire connected to SoundSource was not rejected with topology evidence: "
				<< rejection << '\\n';
			return 1;
		}
		Json poweredSoundSource = graph;
		poweredSoundSource["entities"][soundSourceIndex]["skills"][28] = 2;
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			poweredSoundSource, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("SoundSource first-tick identity") == std::string::npos)
		{
			std::cerr << "Powered SoundSource graph state was not rejected fail-closed: "
				<< rejection << '\n';
			return 1;
		}
		Json danglingSoundSourceParent = graph;
		danglingSoundSourceParent["entities"][soundSourceIndex]["parent_uid"] = UINT32_MAX;
		rejection.clear();
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			danglingSoundSourceParent, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("SoundSource first-tick identity") == std::string::npos)
		{
			std::cerr << "Non-root SoundSource parent ownership was not rejected: "
				<< rejection << '\n';
			return 1;
		}
		Json unresolvedParent = graph;
		unresolvedParent["entities"][soundSourceIndex]["behavior"] = "none";
		unresolvedParent["entities"][soundSourceIndex]["parent_uid"] = UINT32_MAX;
		rejection.clear();
		if (AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			unresolvedParent, "automatia_phase3e_equivalence.lmp#world", rejection)
			|| rejection.find("parent identity is unresolved") == std::string::npos)
		{
			std::cerr << "Dangling Entity parent reference was not rejected: "
				<< rejection << '\n';
			return 1;
		}
	}
	// The paired source observation must come from the exact initialized world
	// whose checkpoint was captured above. A separately initialized process can
	// diverge in runtime-generated secondary-slot inventories before its tick.
	const bool sourceRan = captureRan;
	Json sourceEvidence;
	const bool sourceParsed = parseDriverReport(work / "source.json", sourceEvidence);
	const bool restoreRan = runStartupDriverChild(prefix
		+ " --production-restore-child " + quote(assets.string()) + " "
		+ quote(work.string()) + " " + quote((work / "capsule").string())
		+ " --automatia-test-first-tick" + lightballArgument + multiSlotArgument
		+ logicalInputArgument + simulationArgument,
		assets, 180000, exitCode);
		Json restoreEvidence;
		const bool restoreParsed = parseDriverReport(work / "restore.json", restoreEvidence);
		PairedLightmapDiagnostic sourceLightmapDiagnostic;
		PairedLightmapDiagnostic restoreLightmapDiagnostic;
		std::string lightmapDiagnosticError;
		auto loadChildLightmapDiagnostic = [&](const Json& evidence,
			const std::filesystem::path& reportPath,
			PairedLightmapDiagnostic& diagnostic,
			const char* label) {
			const std::string sidecarName = reportPath.filename().string()
				+ ".lightmap.bin";
			if (!evidence.is_object() || !evidence.contains("lightmap_diagnostic")
				|| !evidence["lightmap_diagnostic"].is_object())
			{
				lightmapDiagnosticError = std::string(label)
					+ " report has no lightmap diagnostic metadata";
				return false;
				}
				const Json& metadata = evidence["lightmap_diagnostic"];
				Json expectedPhaseOrder = Json::array({"pre-update"});
				for (unsigned int update = 0; update < simulationUpdates; ++update)
				{
					expectedPhaseOrder.push_back(
						"after-update-" + std::to_string(update + 1U));
				}
				expectedPhaseOrder.push_back("post-update");
				const std::size_t expectedPhaseCount = simulationUpdates + 2U;
				if (metadata.value("format", std::string{}) != "barony-lightmap-diagnostic"
					|| metadata.value("version", 0) != 2
					|| !metadata.value("written", false)
					|| metadata.value("file", std::string{}) != sidecarName
					|| metadata.value("phase_count", std::size_t{0})
						!= expectedPhaseCount
					|| !metadata.contains("phase_order")
					|| metadata["phase_order"] != expectedPhaseOrder
					|| !metadata.contains("pre_update_hashes")
					|| !metadata.contains("post_update_hashes")
					|| !metadata.contains("update_hashes")
					|| !evidence.contains("pre_tick_lightmap_hashes")
					|| !evidence.contains("simulation_update_lightmap_hashes")
					|| metadata["pre_update_hashes"] != evidence["pre_tick_lightmap_hashes"]
					|| metadata["post_update_hashes"] != evidence.value(
						"post_tick_lightmap_hashes", Json::array())
					|| metadata["update_hashes"]
						!= evidence["simulation_update_lightmap_hashes"]
					|| !metadata["update_hashes"].is_array()
					|| metadata["update_hashes"].size() != simulationUpdates)
				{
				lightmapDiagnosticError = std::string(label)
					+ " report lightmap diagnostic metadata is invalid or incomplete";
				return false;
			}
			const std::filesystem::path sidecarPath = work / sidecarName;
			if (!readPairedLightmapDiagnostic(sidecarPath, diagnostic,
				lightmapDiagnosticError))
			{
				lightmapDiagnosticError = std::string(label) + " "
					+ lightmapDiagnosticError;
				return false;
			}
			if (diagnostic.phaseCount != expectedPhaseCount
				|| !pairedLightmapDiagnosticMatchesHashes(diagnostic, 0,
				metadata["pre_update_hashes"])
				|| !pairedLightmapDiagnosticMatchesHashes(diagnostic,
					expectedPhaseCount - 1U, metadata["post_update_hashes"]))
			{
				lightmapDiagnosticError = std::string(label)
					+ " sidecar component values do not reproduce its reported view hashes";
				return false;
			}
			for (unsigned int update = 0; update < simulationUpdates; ++update)
			{
				const Json& updateMetadata = metadata["update_hashes"][update];
				if (!updateMetadata.is_object()
					|| updateMetadata.value("update_index", 0U) != update + 1U
					|| !updateMetadata.contains("hashes")
					|| !pairedLightmapDiagnosticMatchesHashes(
						diagnostic, update + 1U, updateMetadata["hashes"]))
				{
					lightmapDiagnosticError = std::string(label)
						+ " per-update sidecar components do not reproduce their view hashes";
					return false;
				}
			}
			return true;
		};
		const bool lightmapDiagnosticsReady = sourceParsed && restoreParsed
			&& loadChildLightmapDiagnostic(sourceEvidence, work / "source.json",
				sourceLightmapDiagnostic, "source")
			&& loadChildLightmapDiagnostic(restoreEvidence, work / "restore.json",
				restoreLightmapDiagnostic, "restore");
		std::string mismatch;
	const bool sourceValid = sourceRan && sourceParsed
		&& hasValidTickEvidence(sourceEvidence, "production_source_tick", simulationUpdates,
			logicalInputFixture ? "synthetic_keyboard_checkpoint_input_fixture"
				: "default_headless_input_no_injected_events");
	const bool restoreTickValid = restoreRan && restoreParsed
		&& hasValidTickEvidence(restoreEvidence, "production_restore", simulationUpdates,
			logicalInputFixture ? "synthetic_keyboard_checkpoint_input_fixture"
				: "default_headless_input_no_injected_events");
	const bool restoreRosterValid = restoreParsed
		&& hasRequiredRestoredPlayerSlotRoster(
			restoreEvidence, multiSlotPlayerFixture, expectedPlayerBindings);
	const bool restoreCapturedGraphValid = !logicalInputFixture
		|| (restoreEvidence.contains("first_tick_readiness")
			&& restoreEvidence["first_tick_readiness"].is_object()
			&& restoreEvidence["first_tick_readiness"].contains(
				"pre_tick_registered_graph_comparison")
			&& restoreEvidence["first_tick_readiness"][
				"pre_tick_registered_graph_comparison"].is_object()
			&& restoreEvidence["first_tick_readiness"][
				"pre_tick_registered_graph_comparison"].value(
					"matches_checkpoint", false));
	const bool restoreValid = restoreTickValid && restoreRosterValid
		&& restoreCapturedGraphValid;
	const bool sourceHudCallbacksProgressed = sourceEvidence.is_object()
		&& sourceEvidence.value("first_tick_act_hud_weapon_callbacks", 0ULL) > 0
		&& sourceEvidence.value("first_tick_act_hud_arm_callbacks", 0ULL) > 0;
	const bool restoredHudCallbacksProgressed = restoreEvidence.is_object()
		&& restoreEvidence.value("first_tick_act_hud_weapon_callbacks", 0ULL) > 0
		&& restoreEvidence.value("first_tick_act_hud_arm_callbacks", 0ULL) > 0;
	if (!restoreCapturedGraphValid)
	{
		const Json graphComparison = restoreEvidence
			.value("first_tick_readiness", Json::object())
			.value("pre_tick_registered_graph_comparison", Json::object());
		mismatch = "restored registered runtime graph comparison failed or was missing; sections="
			+ graphComparison.value("mismatched_sections", Json::array()).dump();
	}
	else if (progressUpdates > 0U
		&& (!sourceHudCallbacksProgressed || !restoredHudCallbacksProgressed))
	{
		mismatch = "progressed source or restored process did not execute both actHudWeapon and actHudArm callbacks";
	}
	else if (!sourceValid) mismatch = "source report is missing required production tick or clean-shutdown evidence";
	else if (!restoreTickValid) mismatch = generatedWorld
		? "generated restored report is missing required production tick or clean-shutdown evidence"
		: "restored report is missing required production tick or clean-shutdown evidence";
	else if (!restoreRosterValid) mismatch = multiSlotPlayerFixture
		? "restored Player roster does not match the requested fifteen-slot disconnected/map-owned fixture"
		: "restored Player roster does not match the requested single-player slot-0 fixture";
	if (mismatch.empty() && logicalInputFixture)
	{
		auto validLogicalInputTrace = [&](const Json& evidence, const char* label) {
			if (!evidence.is_object()
				|| evidence.value("input_policy", std::string{})
					!= "synthetic_keyboard_checkpoint_input_fixture"
				|| !evidence.contains("simulation_update_logical_input_snapshots")
				|| !evidence["simulation_update_logical_input_snapshots"].is_array()
				|| evidence["simulation_update_logical_input_snapshots"].size()
					!= simulationUpdates)
			{
				mismatch = std::string(label)
					+ " logical Input trace is missing or has the wrong length";
				return false;
			}
			for (unsigned int update = 0; update < simulationUpdates; ++update)
			{
				const Json& sample = evidence["simulation_update_logical_input_snapshots"][update];
				if (!sample.is_object()
					|| sample.value("update_index", 0U) != update + 1U
					|| !sample.value("valid", false)
					|| !sample.contains("snapshot") || !sample["snapshot"].is_object())
				{
					mismatch = std::string(label)
						+ " logical Input trace contains an invalid update sample";
					return false;
				}
			}
			return true;
		};
		validLogicalInputTrace(sourceEvidence, "source");
		if (mismatch.empty()) validLogicalInputTrace(restoreEvidence, "restore");
	}
	if (mismatch.empty() && multiSlotPlayerFixture
		&& (!hasValidFifteenSlotTickEvidence(sourceEvidence, false)
			|| !hasValidFifteenSlotTickEvidence(restoreEvidence, true)))
	{
		mismatch = "separate-process source or restored report is missing the 15-slot Player/Stat and inventory/equipment/hotbar ownership projection, valid post-tick state, or restored candidate bindings";
	}
	if (mismatch.empty() && generatedWorld
		&& (!hasValidGeneratedTorchCallbackEvidence(sourceEvidence)
			|| !hasValidGeneratedTorchCallbackEvidence(restoreEvidence)))
	{
		mismatch = "generated source or restored report is missing Torch Light/tooltip/flame ownership evidence";
	}
	if (mismatch.empty() && generatedWorld
		&& (!hasValidGeneratedSoundSourceCallbackEvidence(sourceEvidence)
			|| !hasValidGeneratedSoundSourceCallbackEvidence(restoreEvidence)))
	{
		mismatch = "generated source or restored report is missing SoundSource tick, delay, or map ownership evidence";
	}
	if (mismatch.empty() && generatedWorld
		&& (!hasValidPostTickRuntimeLightFieldEvidence(sourceEvidence)
			|| !hasValidPostTickRuntimeLightFieldEvidence(restoreEvidence)))
	{
		mismatch = "generated source or restored report is missing ordered post-tick runtime Light owner/fingerprint evidence";
	}
	if (mismatch.empty() && lightballFixture
		&& (!hasValidLightballCallbackEvidence(sourceEvidence)
			|| !hasValidLightballCallbackEvidence(restoreEvidence)))
	{
		mismatch = "generated source or restored report is missing production Lightball callback, geometry, RNG, Light ownership, caster, or teardown evidence";
	}
	if (mismatch.empty() && !generatedWorld
		&& (!hasValidTorchCallbackEvidence(sourceEvidence)
			|| !hasValidTorchCallbackEvidence(restoreEvidence)
			|| !hasValidLadderCallbackEvidence(sourceEvidence)
			|| !hasValidLadderCallbackEvidence(restoreEvidence)
			|| !hasValidSoundSourceCallbackEvidence(sourceEvidence)
			|| !hasValidSoundSourceCallbackEvidence(restoreEvidence)
			|| !hasValidFurnitureCallbackEvidence(sourceEvidence)
			|| !hasValidFurnitureCallbackEvidence(restoreEvidence)))
	{
		mismatch = "authored source or restored report is missing Torch, Ladder, isolated SoundSource, or seeded chair callback evidence";
	}
	if (mismatch.empty() && !lightmapDiagnosticsReady)
	{
		mismatch = lightmapDiagnosticError.empty()
			? "paired per-boundary lightmap diagnostics are unavailable"
			: "paired per-boundary lightmap diagnostics are invalid: "
				+ lightmapDiagnosticError;
	}
	if (mismatch.empty())
	{
		for (const char* field : {
			"active_identity", "tick_before", "tick_after", "input_policy",
				"pre_tick_canonical_hashes", "pre_tick_canonical_snapshot", "pre_tick_rng",
				"multi_slot_player_fixture_requested", "pre_tick_player_ownership",
				"pre_tick_map_geometry", "post_tick_canonical_hashes",
				"post_tick_canonical_snapshot", "post_tick_rng", "post_tick_entity_state",
				"simulation_progression_trace", "post_tick_runtime_light_fields",
				"simulation_update_lightmap_hashes",
				"post_tick_lightmap_hashes", "post_tick_torch_resources",
				"pre_tick_sound_source_state", "post_tick_sound_source_state",
				"pre_tick_chair_furniture_state", "post_tick_chair_furniture_state"})
		{
			const std::string difference = firstJsonDifference(sourceEvidence.at(field),
				restoreEvidence.at(field), field);
			if (!difference.empty())
			{
				mismatch = difference;
				break;
			}
		}
		if (mismatch.empty() && logicalInputFixture)
		{
			mismatch = firstJsonDifference(
				sourceEvidence.at("simulation_update_logical_input_snapshots"),
				restoreEvidence.at("simulation_update_logical_input_snapshots"),
				"simulation_update_logical_input_snapshots");
		}
		if (mismatch.empty() && lightballFixture)
		{
			for (const char* field : {
				"lightball_callback_state_before", "lightball_callback_trace",
				"lightball_client_presentation_trace",
				"lightball_callback_state_after_direct_updates",
				"lightball_callback_state_after_game_tick", "lightball_teardown"})
			{
				const std::string difference = firstJsonDifference(sourceEvidence.at(field),
					restoreEvidence.at(field), field);
				if (!difference.empty())
				{
					mismatch = difference;
					break;
				}
			}
		}
		if (mismatch.empty())
		{
			const Json& phaseOrder =
				sourceEvidence["lightmap_diagnostic"]["phase_order"];
			for (std::size_t phaseIndex = 0;
				phaseIndex < sourceLightmapDiagnostic.phaseCount; ++phaseIndex)
			{
				const std::string phase = phaseOrder[phaseIndex].get<std::string>();
				mismatch = firstPairedLightmapDifference(
					sourceLightmapDiagnostic, restoreLightmapDiagnostic,
					phaseIndex, phase);
				if (!mismatch.empty()) break;
			}
		}
	}
	bool equivalent = sourceValid && restoreValid && mismatch.empty();
	if (equivalent && multiSlotPlayerFixture)
	{
		// Each mutation starts from a fresh copy of the production-captured
		// capsule and is rejected through the independent production startup
		// process, before candidate bindings, replay input, or simulation.
		auto runRejectedRestoreCase = [&](const std::string& caseName,
			const std::string& expectedDiagnostic, auto mutateCheckpoint) {
			const std::filesystem::path negativeWork = work / ("negative_" + caseName);
			const std::filesystem::path negativeCapsule = negativeWork / "capsule";
			std::error_code negativeError;
			std::filesystem::create_directories(negativeWork / "output", negativeError);
			if (!negativeError)
			{
				std::filesystem::copy(work / "capsule", negativeCapsule,
					std::filesystem::copy_options::recursive, negativeError);
			}
			Json malformedCheckpoint;
			if (!negativeError)
			{
				std::ifstream input(negativeCapsule / "checkpoint.json", std::ios::binary);
				if (!input)
				{
					negativeError = std::make_error_code(std::errc::no_such_file_or_directory);
				}
				else
				{
					try { input >> malformedCheckpoint; }
					catch (const std::exception& exception)
					{
						std::cerr << "Could not parse independent negative capsule "
							<< caseName << ": " << exception.what() << '\n';
						return false;
					}
				}
			}
			const bool mutationApplied = !negativeError
				&& mutateCheckpoint(malformedCheckpoint);
			if (!negativeError && mutationApplied)
			{
				std::ofstream outputFile(negativeCapsule / "checkpoint.json",
					std::ios::binary | std::ios::trunc);
				if (!outputFile || !(outputFile << malformedCheckpoint.dump(2) << '\n'))
				{
					negativeError = std::make_error_code(std::errc::io_error);
				}
			}
			DWORD negativeExitCode = 0;
			const bool childRan = !negativeError && mutationApplied
				&& runStartupDriverChild(prefix
					+ " --production-restore-child " + quote(assets.string()) + " "
					+ quote(negativeWork.string()) + " " + quote(negativeCapsule.string())
					+ " --automatia-test-first-tick --automatia-test-multislot-player-fixture",
					assets, 180000, negativeExitCode);
			Json evidence;
			const bool reportParsed = childRan
				&& parseDriverReport(negativeWork / "restore.json", evidence);
			const auto isEmptyArray = [&evidence](const char* field) {
				return evidence.contains(field) && evidence[field].is_array()
					&& evidence[field].empty();
			};
			const bool rejectedBeforePublication = reportParsed
				&& !evidence.value("success", true)
				&& evidence.value("restore_error", std::string{}).find(
					expectedDiagnostic) != std::string::npos
				&& !evidence.value("active_world", true)
				&& !evidence.value("player_bound", true)
				// Character loading may allocate the root Stat before capsule
				// preparation. Require no active-map Player/candidate publication.
				&& !evidence.value("restore_active", true)
				&& !evidence.value("replay_active_before", true)
				&& !evidence.value("replay_active", true)
				&& evidence.value("first_tick_requested", false)
				&& !evidence.value("first_tick_executed", true)
				&& isEmptyArray("pre_tick_candidate_binding_slots")
				&& isEmptyArray("pre_tick_player_ownership")
				&& evidence.value("world_state_clear_succeeded", false)
				&& evidence.value("deinit_game_completed", false)
				&& evidence.value("deinit_app_completed", false)
				&& evidence.value("normal_shutdown", false)
				&& evidence.value("engine_exit_code", -1) == 0
				&& negativeExitCode == 0;
			if (!rejectedBeforePublication)
			{
				std::cerr << "Independent negative restore " << caseName
					<< " failed closed: copy_error=" << negativeError.message()
					<< ", mutation_applied=" << mutationApplied
					<< ", child_ran=" << childRan
					<< ", child_exit=" << negativeExitCode
					<< ", report=" << (evidence.is_object()
						? evidence.dump() : "missing") << '\n'
					<< "Preserved malformed-capsule evidence at "
					<< negativeWork.string() << '\n';
				return false;
			}
			std::cout << "Independent malformed-capsule " << caseName
				<< " rejection/input gating/clean shutdown PASS\n";
			return true;
		};
		const bool malformedCasesPassed =
			runRejectedRestoreCase("missing_primary_slot",
				"full runtime Player roster omits the primary Player slot",
				[](Json& checkpoint) {
					if (!checkpoint.contains("runtime_state")
						|| !checkpoint["runtime_state"].contains("player_slots")
						|| !checkpoint["runtime_state"]["player_slots"].is_array()) return false;
					auto& slots = checkpoint["runtime_state"]["player_slots"];
					const auto primary = std::find_if(slots.begin(), slots.end(),
						[](const Json& slot) {
							return slot.is_object() && slot.value("slot", -1) == 0;
						});
					if (slots.size() != MAXPLAYERS || primary == slots.end()) return false;
					slots.erase(primary);
					return true;
				})
			&& runRejectedRestoreCase("duplicate_player_slot",
				"full runtime Player slot identity is invalid, duplicated, or noncanonical",
				[](Json& checkpoint) {
					if (!checkpoint.contains("runtime_state")
						|| !checkpoint["runtime_state"].contains("player_slots")
						|| !checkpoint["runtime_state"]["player_slots"].is_array()) return false;
					auto& slots = checkpoint["runtime_state"]["player_slots"];
					if (slots.size() != MAXPLAYERS) return false;
					slots[MAXPLAYERS - 1]["slot"] = MAXPLAYERS - 2;
					return true;
				})
			&& runRejectedRestoreCase("duplicate_item_identity",
				"full runtime inventory contains duplicate or invalid identity/ownership",
				[](Json& checkpoint) {
					if (!checkpoint.contains("runtime_state")
						|| !checkpoint["runtime_state"].contains("player_slots")
						|| !checkpoint["runtime_state"]["player_slots"].is_array()) return false;
					auto& slots = checkpoint["runtime_state"]["player_slots"];
					if (slots.size() != MAXPLAYERS
						|| !slots[MAXPLAYERS - 1].contains("inventories")
						|| slots[MAXPLAYERS - 1]["inventories"].size() < 2) return false;
					auto& inventory = slots[MAXPLAYERS - 1]["inventories"];
					inventory[1]["uid"] = inventory[0]["uid"];
					return true;
				})
			&& runRejectedRestoreCase("broken_equipment_reference",
				"full runtime equipment binding does not resolve to its owned Item",
				[](Json& checkpoint) {
					if (!checkpoint.contains("runtime_state")
						|| !checkpoint["runtime_state"].contains("player_slots")
						|| !checkpoint["runtime_state"]["player_slots"].is_array()) return false;
					auto& slots = checkpoint["runtime_state"]["player_slots"];
					if (slots.size() != MAXPLAYERS
						|| !slots[MAXPLAYERS - 1].contains("player")
						|| !slots[MAXPLAYERS - 1]["player"].contains("equipment_bindings")
						|| slots[MAXPLAYERS - 1]["player"]["equipment_bindings"].empty()) return false;
					slots[MAXPLAYERS - 1]["player"]["equipment_bindings"][0]["item_uid"]
						= UINT32_MAX;
					return true;
				})
			&& runRejectedRestoreCase("dangling_hotbar_reference",
				"full runtime hotbar points to an unavailable item identity",
				[](Json& checkpoint) {
					if (!checkpoint.contains("runtime_state")
						|| !checkpoint["runtime_state"].contains("player_slots")
						|| !checkpoint["runtime_state"]["player_slots"].is_array()) return false;
					auto& slots = checkpoint["runtime_state"]["player_slots"];
					if (slots.size() != MAXPLAYERS
						|| !slots[MAXPLAYERS - 1].contains("player")
						|| !slots[MAXPLAYERS - 1]["player"].contains("normal_hotbar_item_uids")
						|| !slots[MAXPLAYERS - 1]["player"]["normal_hotbar_item_uids"].is_array()) return false;
					auto& hotbar = slots[MAXPLAYERS - 1]["player"]["normal_hotbar_item_uids"];
					const auto reference = std::find_if(hotbar.begin(), hotbar.end(),
						[](const Json& uid) { return uid.is_number_unsigned() && uid != 0; });
					if (reference == hotbar.end()) return false;
					*reference = UINT32_MAX;
					return true;
				})
			&& runRejectedRestoreCase("malformed_graph_behavior_identity",
				"engine entity record is incomplete or malformed",
				[](Json& checkpoint) {
					if (!checkpoint.contains("runtime_state")
						|| !checkpoint["runtime_state"].contains("engine_object_graph")
						|| !checkpoint["runtime_state"]["engine_object_graph"].contains("entities")
						|| !checkpoint["runtime_state"]["engine_object_graph"]["entities"].is_array()) return false;
					auto& entities = checkpoint["runtime_state"]["engine_object_graph"]["entities"];
					const auto target = std::find_if(entities.begin(), entities.end(),
						[](const Json& entity) {
							return entity.is_object()
								&& entity.value("behavior", std::string{}) != "actPlayer";
						});
					if (target == entities.end()) return false;
					(*target)["behavior"] = "unsupported_test_topology";
					return true;
				});
		if (!malformedCasesPassed)
		{
			mismatch = "one or more independent malformed-capsule children failed the restore/input-gating/clean-shutdown matrix";
			equivalent = false;
		}
		else
		{
			struct RestoreFailureCase
			{
			const char* point;
			const char* diagnostic;
			bool candidatePublished;
			bool playerBindingPublished;
			bool candidateOwned;
			bool candidateRegistered;
			bool candidatePathRuntimeAvailable;
		};
		const std::array<RestoreFailureCase, 5> failureCases{{
			{"after_candidate_reconstruction",
				"injected test failure after candidate reconstruction",
				false, false, true, false, false},
			{"runtime_service_initialization",
				"version-2 isolated startup service initialization failed: injected prepared tile-index allocation failure",
				false, false, true, false, false},
			{"candidate_activation_after_registration",
				"injected test failure after candidate registration",
				false, false, true, true, false},
			{"candidate_activation_after_path_runtime_staging",
				"injected test failure after candidate path runtime staging",
				false, false, true, true, true},
			{"after_candidate_activation",
				"injected test failure after candidate activation before replay gate",
				true, true, true, true, true}}};
			auto runLateStageFailureCase = [&](const RestoreFailureCase& testCase) {
				const std::filesystem::path failureWork = work
					/ (std::string("late_failure_") + testCase.point);
				std::error_code failureFsError;
				std::filesystem::create_directories(failureWork / "output",
					failureFsError);
				DWORD childExitCode = 0;
				const bool childRan = !failureFsError
					&& runStartupDriverChild(prefix
						+ " --production-restore-child " + quote(assets.string()) + " "
						+ quote(failureWork.string()) + " "
						+ quote((work / "capsule").string())
						+ " --automatia-test-first-tick"
						+ " --automatia-test-multislot-player-fixture"
						+ " --automatia-test-restore-failure=" + testCase.point,
						assets, 180000, childExitCode);
				Json evidence;
				const bool parsed = childRan
					&& parseDriverReport(failureWork / "restore.json", evidence);
				const bool tickDidNotRun = parsed
					&& evidence.value("first_tick_requested", false)
					&& !evidence.value("first_tick_executed", true)
					&& evidence.value("tick_before", UINT32_MAX)
						== evidence.value("tick_after", 0U);
				const bool injectionEvidence = parsed
					&& !evidence.value("success", true)
					&& evidence.value("restore_error", std::string{}).find(
						testCase.diagnostic) != std::string::npos
					&& evidence.value("restore_failure_requested_point", std::string{})
						== testCase.point
					&& evidence.value("restore_failure_injected", false)
					&& evidence.value("restore_failure_observed_point", std::string{})
						== testCase.point
					&& evidence.value(
						"restore_failure_candidate_valid_at_injection", false)
					&& evidence.value(
						"restore_failure_candidate_published_at_injection", false)
						== testCase.candidatePublished
					&& evidence.value(
						"restore_failure_player_binding_at_injection", false)
						== testCase.playerBindingPublished
					&& evidence.value(
						"restore_failure_candidate_owned_at_injection", false)
						== testCase.candidateOwned
					&& evidence.value(
						"restore_failure_candidate_registered_at_injection", false)
						== testCase.candidateRegistered
					&& evidence.value(
						"restore_failure_candidate_path_runtime_available_at_injection", false)
						== testCase.candidatePathRuntimeAvailable
					&& !evidence.value(
						"restore_failure_replay_enabled_at_injection", true)
					&& !evidence.value("replay_active", true)
					&& !evidence.value("replay_active_before", true)
					&& !evidence.value("restore_active", true);
				const bool cleanShutdown = parsed
					&& evidence.value("world_state_clear_succeeded", false)
					&& evidence.value("deinit_game_completed", false)
					&& evidence.value("deinit_app_completed", false)
					&& evidence.value("normal_shutdown", false)
					&& evidence.value("engine_exit_code", -1) == 0
					&& !evidence.value("post_shutdown_active_world", true)
					&& evidence.value("post_shutdown_world_instance_count", SIZE_MAX) == 0
					&& evidence.value("post_shutdown_player_slots_null", false)
					&& evidence.value("post_clear_player_slots_restored_to_baseline", false)
					&& evidence.value("post_clear_stat_slots_restored_to_baseline", false)
					&& childExitCode == 0;
				if (!injectionEvidence || !tickDidNotRun || !cleanShutdown)
				{
					std::cerr << "Independent late-stage restore failure "
						<< testCase.point << " failed: copy_error="
						<< failureFsError.message() << ", child_ran=" << childRan
						<< ", child_exit=" << childExitCode << ", report="
						<< (evidence.is_object() ? evidence.dump() : "missing")
						<< "\nPreserved late-stage failure evidence at "
						<< failureWork.string() << '\n';
					return false;
				}
				std::cout << "Independent late-stage restore failure "
					<< testCase.point
					<< " rollback/input gating/no-tick/clean shutdown PASS\n";
				return true;
			};
			for (const RestoreFailureCase& testCase : failureCases)
			{
				if (!runLateStageFailureCase(testCase))
				{
					mismatch = std::string("independent late-stage restore failure containment failed at ")
						+ testCase.point;
					equivalent = false;
					break;
				}
			}
		}
	}
	if (equivalent)
	{
		std::cout << (multiSlotPlayerFixture
			? "Production generated Start Map 15-slot Player/Item source/restored first-tick equivalence PASS: tick "
			: generatedWorld
			? "Production generated Start Map source/restored first-tick equivalence PASS: tick "
			: "Production authored source/restored first-tick equivalence PASS: tick ")
			<< sourceEvidence.value("tick_before", 0U) << " -> "
			<< sourceEvidence.value("tick_after", 0U)
			<< ", initial map geometry, canonical state, RNG, post-tick canonical state, "
			"entity projection, lightmap hashes, and clean shutdown match\n"
			<< "POST_TICK_ROOT="
			<< sourceEvidence["post_tick_canonical_hashes"].value("root", std::string{})
			<< '\n';
	}
	else
	{
		std::cerr << "Production source/restored first-tick equivalence FAILED: "
			<< mismatch << " (phase=post-update, source tick "
			<< (sourceEvidence.is_object() ? sourceEvidence.value("tick_before", 0U) : 0U)
			<< "->" << (sourceEvidence.is_object()
				? sourceEvidence.value("tick_after", 0U) : 0U) << ")\n";
		auto printSummary = [](const char* label, const Json& evidence) {
			std::cerr << label << "{phase="
				<< evidence.value("phase", std::string{"missing"})
				<< ", success=" << evidence.value("success", false)
				<< ", restore_error="
				<< evidence.value("restore_error", std::string{})
				<< ", active_world=" << evidence.value("active_world", false)
				<< ", tick=" << evidence.value("tick_before", 0U)
				<< "->" << evidence.value("tick_after", 0U)
				<< ", entities=" << evidence.value("entity_count", std::size_t{0})
				<< ", clean_shutdown=" << evidence.value("normal_shutdown", false)
				<< ", tick_requested=" << evidence.value("first_tick_requested", false)
				<< ", tick_executed=" << evidence.value("first_tick_executed", false)
				<< ", replay_before=" << evidence.value("replay_active_before", false)
				<< '}';
			if (evidence.contains("first_tick_readiness"))
			{
				std::cerr << " readiness=" << evidence["first_tick_readiness"].dump();
			}
			if (evidence.contains("pre_tick_validation_error")
				&& evidence["pre_tick_validation_error"].is_string()
				&& !evidence["pre_tick_validation_error"].get<std::string>().empty())
			{
				std::cerr << " pre_tick_validation_error="
					<< evidence["pre_tick_validation_error"].get<std::string>();
			}
			for (const char* field : {"pre_tick_canonical_hashes", "post_tick_canonical_hashes"})
			{
				if (evidence.contains(field) && evidence[field].is_object())
				{
					std::cerr << ' ' << field << '='
						<< evidence[field].value("root", std::string{"missing"});
				}
			}
			std::cerr << '\n';
		};
			printSummary("capture=", captureEvidence);
			printSummary("source=", sourceEvidence);
			printSummary("restored=", restoreEvidence);
			if (lightmapDiagnosticsReady)
			{
				const Json& phaseOrder =
					sourceEvidence["lightmap_diagnostic"]["phase_order"];
				for (std::size_t phaseIndex = 0;
					phaseIndex < sourceLightmapDiagnostic.phaseCount; ++phaseIndex)
				{
					const std::string phase = phaseOrder[phaseIndex].get<std::string>();
					const std::string difference = firstPairedLightmapDifference(
						sourceLightmapDiagnostic, restoreLightmapDiagnostic,
						phaseIndex, phase);
					std::cerr << "LIGHTMAP_DIAGNOSTIC: " << phase << ' '
						<< (difference.empty()
							? "component arrays are bit-identical" : difference) << '\n';
				}
			}
			else
			{
				std::cerr << "LIGHTMAP_DIAGNOSTIC_UNAVAILABLE: "
					<< (lightmapDiagnosticError.empty()
						? "child reports did not contain usable component snapshots"
						: lightmapDiagnosticError) << '\n';
			}
		}
	if (equivalent)
	{
		std::cout << "Preserved paired production success evidence at "
			<< work.string() << '\n';
	}
	else
	{
		std::cerr << "Preserved paired production failure evidence at "
			<< work.string() << '\n';
	}
	return equivalent ? 0 : 1;
}
#endif

void testFreshMapLightmapBaseClearsStaleBuffers()
{
	struct SavedLightmapState
	{
		std::array<std::vector<vec4_t>, MAXPLAYERS + 1> raw;
		std::array<std::vector<vec4_t>, MAXPLAYERS + 1> smoothed;
		AdditionalPlayableFloorLightmaps additional;
		const Uint32 serverFlags = svFlags;

		SavedLightmapState()
		{
			for (int player = 0; player < MAXPLAYERS + 1; ++player)
			{
				raw[player].swap(lightmaps[player]);
				smoothed[player].swap(lightmapsSmoothed[player]);
			}
			swapAdditionalPlayableFloorLightmaps(additional);
			svFlags = 0;
		}

		~SavedLightmapState()
		{
			for (int player = 0; player < MAXPLAYERS + 1; ++player)
			{
				raw[player].swap(lightmaps[player]);
				smoothed[player].swap(lightmapsSmoothed[player]);
			}
			swapAdditionalPlayableFloorLightmaps(additional);
			svFlags = serverFlags;
		}
	} savedState;

	auto expect = [](const bool condition, const char* const message)
	{
		if (!condition)
		{
			++failures;
			std::cerr << "FAIL: " << message << '\n';
		}
	};
	map_t fixture{};
	fixture.width = 3;
	fixture.height = 2;
	std::strncpy(fixture.name, "Start Map", sizeof(fixture.name) - 1);
	std::strncpy(fixture.filename, "start.lmp", sizeof(fixture.filename) - 1);
	const std::size_t rawSize = lightmapSize3D(fixture.width, fixture.height);
	const std::size_t smoothedSize =
		lightmapSmoothedSize3D(fixture.width, fixture.height);
	const vec4_t stale{9.f, 7.f, 5.f, 3.f};
	for (int player = 0; player < MAXPLAYERS + 1; ++player)
	{
		lightmaps[player].assign(rawSize, stale);
		lightmapsSmoothed[player].assign(smoothedSize, stale);
	}
	PlayableFloorLightmapBuffers& additional =
		additionalPlayableFloorLightmaps[PlayableFloorId{7}];
	additional.lightmap[0].assign(1, stale);
	additional.lightmapSmoothed[0].assign(1, stale);
	initializeMapLightmapBase(fixture);

	const auto allZero = [](const std::vector<vec4_t>& values)
	{
		return std::all_of(values.begin(), values.end(), [](const vec4_t& value) {
			return value.x == 0.f && value.y == 0.f
				&& value.z == 0.f && value.w == 0.f;
		});
	};
	bool cleanNonAmbientBase = additionalPlayableFloorLightmaps.empty();
	for (int player = 0; player < MAXPLAYERS + 1; ++player)
	{
		cleanNonAmbientBase = cleanNonAmbientBase
			&& lightmaps[player].size() == rawSize
			&& lightmapsSmoothed[player].size() == smoothedSize
			&& allZero(lightmaps[player])
			&& allZero(lightmapsSmoothed[player]);
	}
	expect(cleanNonAmbientBase,
		"fresh non-ambient map baseline clears same-sized raw, smoothed, and additional-floor lightmaps");

	fixture.ambientLight.enabled = true;
	fixture.ambientLight.red = 17;
	fixture.ambientLight.green = 23;
	fixture.ambientLight.blue = 41;
	initializeMapLightmapBase(fixture);
	bool ambientBaseMatches = true;
	for (int player = 0; player < MAXPLAYERS + 1; ++player)
	{
		const auto matchesAmbient = [](const std::vector<vec4_t>& values)
		{
			return std::all_of(values.begin(), values.end(), [](const vec4_t& value) {
				return value.x == 17.f && value.y == 23.f
					&& value.z == 41.f && value.w == 0.f;
			});
		};
		ambientBaseMatches = ambientBaseMatches
			&& lightmaps[player].size() == rawSize
			&& lightmapsSmoothed[player].size() == smoothedSize
			&& matchesAmbient(lightmaps[player])
			&& matchesAmbient(lightmapsSmoothed[player]);
	}
	expect(ambientBaseMatches,
		"fresh ambient map baseline preserves authored RGB and zero alpha across every player view");
}

void testPairedLightmapDiagnosticReportsFirstExactDifference()
{
	auto expect = [](const bool condition, const char* const message)
	{
		if (!condition)
		{
			++failures;
			std::cerr << "FAIL: " << message << '\n';
		}
	};
	std::error_code filesystemError;
	std::filesystem::path work;
	for (int attempt = 0; attempt < 8 && work.empty(); ++attempt)
	{
		const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count()
			+ attempt;
		const auto candidate = std::filesystem::temp_directory_path()
			/ ("barony_automatia_lightmap_diag_" + std::to_string(nonce));
		if (std::filesystem::create_directory(candidate, filesystemError)
			&& !filesystemError)
		{
			work = candidate;
		}
		filesystemError.clear();
	}
	expect(!work.empty(), "diagnostic regression obtains a unique disposable temporary directory");
	if (work.empty()) return;
	constexpr std::uint32_t width = 2;
	constexpr std::uint32_t height = 2;
	constexpr std::uint32_t layers = MAPLAYERS;
	const std::uint64_t valuesPerView =
		static_cast<std::uint64_t>(width) * height * layers;
	const std::size_t componentCount = static_cast<std::size_t>(
		(MAXPLAYERS + 1) * valuesPerView * 4);
	constexpr std::size_t phaseCount = 4;
	std::vector<std::vector<std::uint64_t>> sourcePhases(
		phaseCount, std::vector<std::uint64_t>(componentCount, 0));
	std::vector<std::vector<std::uint64_t>> restorePhases = sourcePhases;
	double changedValue = 1.5;
	std::uint64_t changedBits = 0;
	std::memcpy(&changedBits, &changedValue, sizeof(changedBits));
	const std::size_t changedComponent = static_cast<std::size_t>(
		valuesPerView * 4 + (2 * width * height + 1 * height + 1) * 4 + 1);
	restorePhases[2][changedComponent] = changedBits;
	auto writeU32LittleEndian = [](std::ofstream& output, std::uint32_t value) {
		for (unsigned int shift = 0; shift < 32; shift += 8)
		{
			output.put(static_cast<char>(value >> shift));
		}
	};
	auto writeU64LittleEndian = [](std::ofstream& output, std::uint64_t value) {
		for (unsigned int shift = 0; shift < 64; shift += 8)
		{
			output.put(static_cast<char>(value >> shift));
		}
	};
	auto writeDiagnostic = [&](const std::filesystem::path& path,
		const std::vector<std::vector<std::uint64_t>>& phases) {
		std::ofstream output(path, std::ios::binary | std::ios::trunc);
		if (!output) return false;
		output.write("BARLMD02", 8);
		writeU32LittleEndian(output, 2);
		writeU32LittleEndian(output, static_cast<std::uint32_t>(phases.size()));
		writeU32LittleEndian(output, MAXPLAYERS + 1);
		writeU32LittleEndian(output, width);
		writeU32LittleEndian(output, height);
		writeU32LittleEndian(output, layers);
		writeU32LittleEndian(output, 4);
		writeU64LittleEndian(output, valuesPerView);
		for (const auto& phase : phases)
		{
			for (const std::uint64_t bits : phase)
			{
				writeU64LittleEndian(output, bits);
			}
		}
		output.close();
		return output.good();
	};
	const auto productionSizedPath = work / "production-sized-header.lightmap.bin";
	bool productionSizedHeaderWritten = false;
	{
		std::ofstream output(productionSizedPath, std::ios::binary | std::ios::trunc);
		if (output)
		{
			output.write("BARLMD02", 8);
			writeU32LittleEndian(output, 2);
			writeU32LittleEndian(output, 5);
			writeU32LittleEndian(output, MAXPLAYERS + 1);
			writeU32LittleEndian(output, 24);
			writeU32LittleEndian(output, 30);
			writeU32LittleEndian(output, MAPLAYERS);
			writeU32LittleEndian(output, 4);
			writeU64LittleEndian(output, 24U * 30U * MAPLAYERS);
			output.close();
			productionSizedHeaderWritten = output.good();
		}
	}
	PairedLightmapDiagnostic productionSizedDiagnostic;
	std::string productionSizedError;
	const bool productionSizedPayloadRejectedAfterHeader =
		!readPairedLightmapDiagnostic(productionSizedPath,
			productionSizedDiagnostic, productionSizedError)
		&& productionSizedError.find(
			"sidecar size does not match its bounded header") != std::string::npos;
	expect(productionSizedHeaderWritten && productionSizedPayloadRejectedAfterHeader,
		"diagnostic parser accepts the production 24x30xMAPLAYERS dimensions within its bound and rejects the missing payload");
	const auto sourcePath = work / "source.json.lightmap.bin";
	const auto restorePath = work / "restore.json.lightmap.bin";
	expect(writeDiagnostic(sourcePath, sourcePhases),
		"source diagnostic fixture writes every versioned phase snapshot");
	expect(writeDiagnostic(restorePath, restorePhases),
		"restore diagnostic fixture writes every versioned phase snapshot");
	PairedLightmapDiagnostic source;
	PairedLightmapDiagnostic restored;
	std::string error;
	const bool parsed = readPairedLightmapDiagnostic(sourcePath, source, error)
		&& readPairedLightmapDiagnostic(restorePath, restored, error);
	expect(parsed, "sidecar parser accepts a bounded complete fixture");
	if (parsed)
	{
		auto hashesFor = [](const PairedLightmapDiagnostic& diagnostic,
			const std::size_t phaseIndex) {
			AutomatiaBugCapsule::Json hashes = AutomatiaBugCapsule::Json::array();
			const auto& componentBits = diagnostic.componentBitsByPhase[phaseIndex];
			const std::size_t componentsPerView = static_cast<std::size_t>(
				diagnostic.vec4ValuesPerView * 4);
			for (std::size_t view = 0; view < diagnostic.views; ++view)
			{
				std::uint64_t hash = 14695981039346656037ull;
				for (std::size_t index = view * componentsPerView;
					index < (view + 1) * componentsPerView; ++index)
				{
					for (unsigned int shift = 0; shift < 64; shift += 8)
					{
						hash ^= static_cast<std::uint8_t>(componentBits[index] >> shift);
						hash *= 1099511628211ull;
					}
				}
				hashes.push_back({{"view", view},
					{"value_count", diagnostic.vec4ValuesPerView},
					{"fnv1a64_double_values", AutomatiaEvidence::hashToHex(hash)}});
			}
			return hashes;
		};
		expect(source.phaseCount == phaseCount && restored.phaseCount == phaseCount,
			"diagnostic parser retains every intermediate production update boundary");
		expect(pairedLightmapDiagnosticMatchesHashes(source, 0,
			hashesFor(source, 0))
			&& pairedLightmapDiagnosticMatchesHashes(source, 2,
				hashesFor(source, 2))
			&& pairedLightmapDiagnosticMatchesHashes(restored, 0,
				hashesFor(restored, 0))
			&& pairedLightmapDiagnosticMatchesHashes(restored, 2,
				hashesFor(restored, 2)),
			"diagnostic component snapshots reproduce strict per-view FNV hashes");
		const std::string preDifference =
			firstPairedLightmapDifference(source, restored, 0, "pre-update");
		const std::string intermediateDifference =
			firstPairedLightmapDifference(source, restored, 2, "after-update-2");
		const std::string postDifference =
			firstPairedLightmapDifference(source, restored, 3, "post-update");
		expect(preDifference.empty(),
			"pre-update component comparison recognizes exact equality");
		expect(intermediateDifference.find(
			"after-update-2 first differing lightmap component: view=1 tile=(x=1,y=1,layer=2) channel=G source=0 restore=1.5")
			!= std::string::npos,
			"intermediate diagnostic reports the first differing view, tile, channel, and exact values");
		expect(postDifference.empty(),
			"post-update component comparison catches no difference when only an intermediate boundary diverged");
	}
	std::filesystem::remove_all(work, filesystemError);
	expect(!filesystemError, "diagnostic regression removes only its unique temporary fixture directory");
}

void testCapsuleRestoreRequiresFreshWorld()
{
    auto expect = [](const bool condition, const char* expression, const int line) {
        if (!condition)
        {
            std::cerr << "FAILED at line " << line << ": " << expression << '\n';
            ++failures;
        }
    };
#define EXPECT_FRESH_WORLD(value) expect((value), #value, __LINE__)
    std::string error = "stale error";
    WorldState freshState;
    EXPECT_FRESH_WORLD(
        automatiaRequireFreshWorldForCapsuleRestoreForTesting(freshState, error));
    EXPECT_FRESH_WORLD(error.empty());

    WorldState existingWorldState;
    map_t existingWorld{};
    EXPECT_FRESH_WORLD(existingWorldState.bindMap(
        existingWorld, "startup-atomicity.lmp", "existing-world"));
    const std::size_t instanceCount = existingWorldState.instanceCount();
    const MapInstance* const existingInstance = existingWorldState.find(
        "startup-atomicity.lmp#existing-world");
    EXPECT_FRESH_WORLD(existingInstance != nullptr);
    error.clear();
    EXPECT_FRESH_WORLD(!automatiaRequireFreshWorldForCapsuleRestoreForTesting(
        existingWorldState, error));
    EXPECT_FRESH_WORLD(error.find("only before a gameplay world") != std::string::npos);
    EXPECT_FRESH_WORLD(existingWorldState.instanceCount() == instanceCount);
    EXPECT_FRESH_WORLD(existingWorldState.find(
        "startup-atomicity.lmp#existing-world") == existingInstance);

    EXPECT_FRESH_WORLD(worldState.instanceCount() == 0);
    map_t& globalMap = map;
    EXPECT_FRESH_WORLD(worldState.bindMap(
        globalMap, "restore-entry-guard.lmp", "preexisting-world"));
    const WorldInstanceIdentity* const productionActiveBefore =
        worldState.activeIdentity();
    const std::string productionKeyBefore = productionActiveBefore
        ? productionActiveBefore->key() : std::string{};
    error.clear();
    EXPECT_FRESH_WORLD(!automatiaPrepareBugCapsuleRestore(
        "capsule-path-must-not-be-opened", error));
    EXPECT_FRESH_WORLD(error.find("only before a gameplay world") != std::string::npos);
    const WorldInstanceIdentity* const productionActiveAfter =
        worldState.activeIdentity();
    EXPECT_FRESH_WORLD(productionActiveAfter
        && productionActiveAfter->key() == productionKeyBefore);
    EXPECT_FRESH_WORLD(worldState.instanceCount() == 1);
    EXPECT_FRESH_WORLD(worldState.clear());
#undef EXPECT_FRESH_WORLD
}

void unsupportedFixtureBehavior(Entity*) {}
void noOpFixtureDeconstructor(void*) {}
void freeTestOwnedItem(void* raw)
{
    if (raw)
    {
        static_cast<Item*>(raw)->~Item();
        std::free(raw);
    }
}

bool runRealFirstTickEquivalence()
{
    // This is only the fail-closed fallback when CMake cannot find Python. The
    // registered protected CTest otherwise invokes the authoritative evaluator
    // with an explicitly selected canonical session manifest.
    std::cerr << "BLOCKED: Python evaluator or explicit canonical replay-session evidence is unavailable; native fixtures cannot substitute for authoritative source/replay acceptance. The protected Phase 3E gate remains fail-closed.\n";
    return false;
}

void testDetachedCandidateCannotEnterNonOwningWorldState()
{
    AutomatiaDetachedWorld::CandidateMap candidate("candidate-worldstate-ownership");
    std::string error;
    if (!candidate.initializeGeometry(4, 4, error))
    {
        std::cerr << "FAILED: " << error << '\n';
        ++failures;
        return;
    }
    const std::size_t before = worldState.instanceCount();
    const WorldInstanceIdentity* const activeIdentity = worldState.activeIdentity();
    const std::string activeKeyBefore = activeIdentity ? activeIdentity->key() : std::string{};
    const Sint32* const activeTilesBefore = map.tiles;
    list_t* const activeEntitiesBefore = map.entities;
    list_t* const activeCreaturesBefore = map.creatures;
    list_t* const activeWorldUiBefore = map.worldUI;
    const std::uint32_t activeWidthBefore = map.width;
    const std::uint32_t activeHeightBefore = map.height;
    const bool activeCandidateOwnershipFlagBefore = map.detachedCandidateOwned;
    const auto activeEntityRegistryBefore = map.entities_map;
    std::array<Player*, MAXPLAYERS> playersBefore{};
    std::array<Stat*, MAXPLAYERS> statsBefore{};
    std::copy(std::begin(players), std::end(players), playersBefore.begin());
    std::copy(std::begin(stats), std::end(stats), statsBefore.begin());
    auto& candidateMap = const_cast<map_t&>(candidate.map());
    const bool rejected = !worldState.bindMap(candidateMap, "candidate.lmp", "candidate");
    const WorldInstanceIdentity* const activeIdentityAfter = worldState.activeIdentity();
    const std::string activeKeyAfter = activeIdentityAfter
        ? activeIdentityAfter->key() : std::string{};
    if (!rejected || worldState.instanceCount() != before
        || worldState.instanceFor(candidate.map()) != nullptr
        || !candidate.validate(error)
        || activeKeyAfter != activeKeyBefore
        || map.tiles != activeTilesBefore
        || map.entities != activeEntitiesBefore
        || map.creatures != activeCreaturesBefore
        || map.worldUI != activeWorldUiBefore
        || map.entities_map != activeEntityRegistryBefore
        || map.width != activeWidthBefore
        || map.height != activeHeightBefore
        || map.detachedCandidateOwned != activeCandidateOwnershipFlagBefore
        || !std::equal(std::begin(players), std::end(players), playersBefore.begin())
        || !std::equal(std::begin(stats), std::end(stats), statsBefore.begin()))
    {
        std::cerr << "FAILED: detached candidate binding was not rejected while preserving the active world and Player/Stat bindings\n";
        ++failures;
    }
}

void testDetachedStatConstructionPreservesGlobalRng()
{
	const BaronyRNG::State before = local_rng.snapshot();
	{
		Stat candidateStat(1000 + GNOME,
			Stat::InitializationMode::DetachedCandidate);
		if (candidateStat.monster_sound != nullptr)
		{
			std::cerr << "FAILED: detached candidate Stat retained a runtime sound channel\n";
			++failures;
		}
		(void)candidateStat;
    }
	const BaronyRNG::State after = local_rng.snapshot();
	const bool unchanged = before.seeded == after.seeded
		&& before.seed_size == after.seed_size
		&& before.i1 == after.i1 && before.i2 == after.i2
		&& before.seed == after.seed && before.buffer == after.buffer
		&& before.bytes_read == after.bytes_read;
	if (!unchanged)
	{
		std::cerr << "FAILED: detached candidate Stat construction advanced or changed local_rng\n";
		++failures;
    }
	if (!local_rng.restore(before))
	{
		std::cerr << "FAILED: could not restore local_rng after detached Stat regression\n";
		++failures;
    }
}

void testCandidateRuntimeOwnerHandoff()
{
	using AutomatiaDetachedWorld::CandidateMap;
	using AutomatiaDetachedWorld::CandidateRuntimeOwner;
	std::string error;
	std::array<Player*, MAXPLAYERS> globalPlayersBefore{};
	std::array<Stat*, MAXPLAYERS> globalStatsBefore{};
	std::copy(std::begin(players), std::end(players), globalPlayersBefore.begin());
	std::copy(std::begin(stats), std::end(stats), globalStatsBefore.begin());
	auto expectOwner = [](bool value, const char* expression, int line) {
		if (!value)
		{
			std::cerr << "FAILED at line " << line << ": " << expression << '\n';
			++failures;
		}
	};
#define EXPECT_OWNER(value) expectOwner((value), #value, __LINE__)
	auto candidate = std::make_unique<CandidateMap>(
		"runtime-graph-map.lmp#runtime-graph-fixture", 1, 1);
	const AutomatiaBugCapsule::Json graphPayload = {
		{"version", 1}, {"map_instance", "runtime-graph-map.lmp#runtime-graph-fixture"},
		{"width", 1}, {"height", 1}, {"entities", AutomatiaBugCapsule::Json::array()},
		{"items", AutomatiaBugCapsule::Json::array()},
		{"creatures", AutomatiaBugCapsule::Json::array()},
		{"world_ui", AutomatiaBugCapsule::Json::array()}
	};
	AutomatiaBugCapsule::Json runtimeState;
	EXPECT_OWNER(!candidate->restoreRuntimeGraph(graphPayload, runtimeState,
		"runtime-graph-map.lmp#runtime-graph-fixture", error));
	// Exercise ownership independently with a valid geometry candidate. The
	// full production Player/Stat relationship is covered by the existing
	// runtime-graph restore regression and is not synthesized here.
	EXPECT_OWNER(candidate->initializeGeometry(8, 8, error));
	Entity* const entity = candidate->createEntity(754, false, error);
	Entity* const runtimeRngOwner = candidate->createEntity(2, false, error);
	Item* const item = candidate->createItem(error);
	EXPECT_OWNER(entity != nullptr);
	EXPECT_OWNER(runtimeRngOwner != nullptr);
	EXPECT_OWNER(item != nullptr);
	if (!entity || !runtimeRngOwner || !item) return;
	const Player* const productionPlayer = candidate->productionPlayer();
	const Stat* const productionStat = candidate->productionStat();
	const std::uint32_t entityUid = entity->getUID();
	const std::uint32_t itemUid = item->uid;
	CandidateRuntimeOwner owner;
	EXPECT_OWNER(CandidateRuntimeOwner::adopt(candidate, owner, error));
	EXPECT_OWNER(!candidate);
	EXPECT_OWNER(static_cast<bool>(owner));
	EXPECT_OWNER(owner.map() != nullptr);
	EXPECT_OWNER(owner.player() == productionPlayer);
	EXPECT_OWNER(owner.stats() == productionStat);
	EXPECT_OWNER(owner.validate(error));
	EXPECT_OWNER(owner.get() != nullptr);
	if (owner.get())
	{
		WorldState isolatedState;
		const map_t* const retainedMap = owner.map();
		const Player* const retainedPlayer = owner.player();
		const Stat* const retainedStats = owner.stats();
		EXPECT_OWNER(retainedMap != nullptr);
		EXPECT_OWNER(isolatedState.retainCandidate(owner));
		EXPECT_OWNER(!owner);
		map_t& mutableRetainedMap = const_cast<map_t&>(*retainedMap);
		list_t* const originalEntityList = mutableRetainedMap.entities;
		mutableRetainedMap.entities = mutableRetainedMap.creatures;
		CandidateRuntimeOwner rejectedInvalidGraph;
		EXPECT_OWNER(!isolatedState.takeCandidate(
			*retainedMap, rejectedInvalidGraph, error));
		EXPECT_OWNER(!rejectedInvalidGraph);
		EXPECT_OWNER(isolatedState.ownsCandidate(*retainedMap));
		mutableRetainedMap.entities = originalEntityList;
		const CandidateMap* const sourceAfterRejectedTake =
			isolatedState.retainedCandidate(*retainedMap);
		EXPECT_OWNER(sourceAfterRejectedTake
			&& sourceAfterRejectedTake->validate(error));
		auto occupiedCandidate = std::make_unique<CandidateMap>(
			"candidate-handoff-destination-occupied");
		EXPECT_OWNER(occupiedCandidate->initializeGeometry(2, 2, error));
		CandidateRuntimeOwner occupiedOwner;
		EXPECT_OWNER(CandidateRuntimeOwner::adopt(
			occupiedCandidate, occupiedOwner, error));
		const map_t* const occupiedMap = occupiedOwner.map();
		EXPECT_OWNER(!isolatedState.takeCandidate(
			*retainedMap, occupiedOwner, error));
		EXPECT_OWNER(occupiedOwner.map() == occupiedMap);
		EXPECT_OWNER(occupiedOwner.validate(error));
		EXPECT_OWNER(isolatedState.ownsCandidate(*retainedMap));
		const CandidateMap* const sourceCandidate =
			isolatedState.retainedCandidate(*retainedMap);
		EXPECT_OWNER(sourceCandidate && sourceCandidate->validate(error));
		occupiedOwner.reset();
		WorldState::CandidateStartupBinding binding;
		EXPECT_OWNER(!isolatedState.bindCandidateForIsolatedStartup(
			*retainedMap, binding, error));
		EXPECT_OWNER(!binding);
		EXPECT_OWNER(error.find("Player/Stat") != std::string::npos);
		EXPECT_OWNER(isolatedState.ownsCandidate(*retainedMap));
		CandidateRuntimeOwner stagedOwner;
		EXPECT_OWNER(isolatedState.takeCandidate(
			*retainedMap, stagedOwner, error));
		EXPECT_OWNER(stagedOwner.get() != nullptr);
		EXPECT_OWNER(stagedOwner.map() == retainedMap);
		EXPECT_OWNER(stagedOwner.player() == retainedPlayer);
		EXPECT_OWNER(stagedOwner.stats() == retainedStats);
		EXPECT_OWNER(stagedOwner.validate(error));
		EXPECT_OWNER(!isolatedState.ownsCandidate(*retainedMap));
		EXPECT_OWNER(isolatedState.clear());
		EXPECT_OWNER(stagedOwner.validate(error));
		map_t transactionTarget{};
		std::memcpy(transactionTarget.name, "preserved-active-payload",
			sizeof("preserved-active-payload"));
		transactionTarget.width = 17;
		transactionTarget.height = 19;
		transactionTarget.skybox = 23;
		map_t rejectedSecondTarget{};
		rejectedSecondTarget.width = 29;
		rejectedSecondTarget.height = 31;
		AutomatiaDetachedWorld::StagedCandidateMapOwner stagedMapOwner;
		const map_t* const originalCandidateMap = stagedOwner.map();
		const Player* const playerBeforeStageFailure = stagedOwner.player();
		const Stat* const statBeforeStageFailure = stagedOwner.stats();
		stagedMapOwner.setFailurePointForTesting(
			AutomatiaDetachedWorld::StagedCandidateMapOwner::FailurePoint::MapStorageAllocation);
		EXPECT_OWNER(!AutomatiaDetachedWorld::StagedCandidateMapOwner::stage(
			stagedOwner, stagedMapOwner, error));
		EXPECT_OWNER(error.find("injected") != std::string::npos);
		EXPECT_OWNER(stagedOwner.map() == originalCandidateMap);
		EXPECT_OWNER(stagedOwner.player() == playerBeforeStageFailure);
		EXPECT_OWNER(stagedOwner.stats() == statBeforeStageFailure);
		EXPECT_OWNER(stagedOwner.validate(error));
		EXPECT_OWNER(!stagedMapOwner);
		map_t& invalidStageSource =
			const_cast<map_t&>(*stagedOwner.map());
		list_t* const validStageEntityList = invalidStageSource.entities;
		invalidStageSource.entities = invalidStageSource.creatures;
		EXPECT_OWNER(!AutomatiaDetachedWorld::StagedCandidateMapOwner::stage(
			stagedOwner, stagedMapOwner, error));
		EXPECT_OWNER(stagedOwner.map() == originalCandidateMap);
		EXPECT_OWNER(!stagedMapOwner);
		invalidStageSource.entities = validStageEntityList;
		EXPECT_OWNER(stagedOwner.validate(error));
		const bool stageSucceeded = AutomatiaDetachedWorld::StagedCandidateMapOwner::stage(
			stagedOwner, stagedMapOwner, error);
		if (!stageSucceeded)
		{
			std::cerr << "candidate map stage rejection: " << error
				<< " roster=" << stagedOwner.get()->playerSlots().size()
				<< '\n';
		}
		EXPECT_OWNER(stageSucceeded);
		EXPECT_OWNER(!stagedOwner);
		EXPECT_OWNER(static_cast<bool>(stagedMapOwner));
		EXPECT_OWNER(stagedMapOwner.map() != nullptr);
		EXPECT_OWNER(stagedMapOwner.map() != originalCandidateMap);
		EXPECT_OWNER(stagedMapOwner.map()->entities
			== &stagedMapOwner.candidate()->entities());
		EXPECT_OWNER(stagedMapOwner.map()->creatures
			== &stagedMapOwner.candidate()->creatures());
		EXPECT_OWNER(stagedMapOwner.map()->worldUI != nullptr);
		EXPECT_OWNER(!stagedMapOwner.map()->detachedCandidateOwned);
		const auto stagedEntityEntry = stagedMapOwner.map()->entities_map.find(
			static_cast<Sint32>(entityUid));
		EXPECT_OWNER(stagedEntityEntry != stagedMapOwner.map()->entities_map.end());
		EXPECT_OWNER(stagedEntityEntry != stagedMapOwner.map()->entities_map.end()
			&& stagedEntityEntry->second->element
				== stagedMapOwner.map()->entities->first->element);
		EXPECT_OWNER(stagedMapOwner.validate(error));
		EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
		map_t& activeValidationMap =
			const_cast<map_t&>(*stagedMapOwner.map());
		node_t* const activeValidationNode = activeValidationMap.entities->first;
		Entity* const activeValidationEntity = activeValidationNode
			? static_cast<Entity*>(activeValidationNode->element) : nullptr;
		EXPECT_OWNER(activeValidationEntity != nullptr);
		if (activeValidationEntity)
		{
			node_t* const originalTileNode =
				activeValidationEntity->myTileListNode;
			activeValidationEntity->myTileListNode = activeValidationEntity->mynode;
			EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
			activeValidationEntity->myTileListNode = originalTileNode;
		}
		EXPECT_OWNER(runtimeRngOwner != nullptr);
		if (activeValidationEntity && runtimeRngOwner)
		{
			BaronyRNG sharedEntityRng{};
			BaronyRNG* const originalEntityRng = activeValidationEntity->entity_rng;
			BaronyRNG* const originalRuntimeRng = runtimeRngOwner->entity_rng;
			activeValidationEntity->entity_rng = &sharedEntityRng;
			runtimeRngOwner->entity_rng = &sharedEntityRng;
			EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
			EXPECT_OWNER(error.find("alias Entity-owned RNG") != std::string::npos);
			activeValidationEntity->entity_rng = originalEntityRng;
			runtimeRngOwner->entity_rng = originalRuntimeRng;
			EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
		}
		const auto activeValidationRegistration =
			activeValidationMap.entities_map.find(
				static_cast<Sint32>(activeValidationEntity
					? activeValidationEntity->getUID() : 0));
		EXPECT_OWNER(activeValidationRegistration
			!= activeValidationMap.entities_map.end());
		if (activeValidationRegistration
			!= activeValidationMap.entities_map.end())
		{
			node_t* const originalRegisteredNode =
				activeValidationRegistration->second;
			activeValidationRegistration->second = nullptr;
			EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
			activeValidationRegistration->second = originalRegisteredNode;
		}
		EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
		if (stagedMapOwner.map() && stagedMapOwner.map()->worldUI
			&& retainedPlayer && retainedPlayer->entity)
		{
			constexpr Sint32 disabledTooltipUid = -20;
			list_t* const worldUIList = stagedMapOwner.map()->worldUI;
			Entity* const tooltip = new Entity(-1, 1, worldUIList, nullptr);
			EXPECT_OWNER(tooltip != nullptr && tooltip->mynode != nullptr);
			if (tooltip && tooltip->mynode)
			{
				node_t* const tooltipNode = tooltip->mynode;
				tooltip->behavior = &actSpriteWorldTooltip;
				tooltip->parent = retainedPlayer->entity->getUID();
				tooltip->worldTooltipPlayer = retainedPlayer->getPlayerNum();
				tooltip->worldTooltipActive = 0;
				tooltip->flags[NOUPDATE] = true;
				tooltip->flags[PASSABLE] = true;
				tooltip->flags[SPRITE] = true;
				tooltip->flags[UNCLICKABLE] = true;
				tooltip->setUID(static_cast<Uint32>(disabledTooltipUid));
				auto tooltipRegistration = activeValidationMap.entities_map.find(
					disabledTooltipUid);
				if (tooltipRegistration == activeValidationMap.entities_map.end())
				{
					const auto insertion = activeValidationMap.entities_map.emplace(
						disabledTooltipUid, tooltipNode);
					tooltipRegistration = insertion.first;
				}
				EXPECT_OWNER(tooltipRegistration
					!= activeValidationMap.entities_map.end());
				EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
				const Sint32 parentUid = static_cast<Sint32>(tooltip->parent);
				tooltip->parent = 0;
				EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
				tooltip->parent = parentUid;
				tooltipRegistration = activeValidationMap.entities_map.find(
					disabledTooltipUid);
				if (tooltipRegistration != activeValidationMap.entities_map.end())
				{
					node_t* const originalTooltipRegistration =
						tooltipRegistration->second;
					tooltipRegistration->second = activeValidationNode;
					EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
					tooltipRegistration->second = originalTooltipRegistration;
				}
				EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
				tooltipRegistration = activeValidationMap.entities_map.find(
					disabledTooltipUid);
				if (tooltipRegistration != activeValidationMap.entities_map.end()
					&& tooltipRegistration->second == tooltipNode)
				{
					activeValidationMap.entities_map.erase(tooltipRegistration);
				}
				tooltip->mynode = nullptr;
				tooltipNode->element = nullptr;
				tooltipNode->deconstructor = &emptyDeconstructor;
				list_RemoveNode(tooltipNode);
				delete tooltip;
			}
		}
		if (stagedMapOwner.map() && stagedMapOwner.candidate())
		{
			// Mirror the production actTorch -> spawnFlame ownership shape
			// inside this staged map. The candidate is intentionally isolated
			// from WorldState, so construct through its registration context and
			// install the same shared UID sentinel mapping that setUID(-3)
			// creates for an active map.
			std::uint32_t runtimeEntityUid = std::max<std::uint32_t>(
				entity_uids, 3);
			std::uint32_t runtimeItemUid = itemuids;
			const Uint32 originalGlobalEntityUid = entity_uids;
			entity_uids = std::max<Uint32>(entity_uids,
				static_cast<Uint32>(runtimeEntityUid + 2));
			AutomatiaDetachedWorld::EntityRegistrationContext registration{
				&activeValidationMap,
				activeValidationMap.entities,
				activeValidationMap.creatures,
				&runtimeEntityUid,
				&runtimeItemUid,
				nullptr,
				nullptr
			};
			Entity* torch = nullptr;
			Entity* flame = nullptr;
			node_t* flameNode = nullptr;
			{
				AutomatiaDetachedWorld::ScopedEntityRegistrationContext scope(
					registration);
				try
				{
					torch = new Entity(3, 1,
						activeValidationMap.entities, nullptr);
					flame = new Entity(SPRITE_FLAME, 1,
						activeValidationMap.entities, nullptr);
				}
				catch (const std::exception& exception)
				{
					std::cerr << "FAILED constructing staged Torch/flame regression Entities: "
						<< exception.what() << '\n';
					++failures;
				}
			}
			if (torch && flame && torch->mynode && flame->mynode)
			{
				torch->behavior = &actTorch;
				flame->behavior = &actFlame;
				flame->parent = static_cast<Sint32>(torch->getUID());
				flame->skill[0] = 5;
				flame->flags[NOUPDATE] = true;
				flame->flags[PASSABLE] = true;
				flame->flags[SPRITE] = true;
				flame->flags[UNCLICKABLE] = true;
				const auto flameRegistration = activeValidationMap.entities_map.find(
					static_cast<Sint32>(flame->getUID()));
				EXPECT_OWNER(flameRegistration
					!= activeValidationMap.entities_map.end());
				if (flameRegistration
					!= activeValidationMap.entities_map.end())
				{
					activeValidationMap.entities_map.erase(flameRegistration);
				}
				flame->setUID(static_cast<Uint32>(-3));
				flameNode = flame->mynode;
				const auto sentinelInsertion =
					activeValidationMap.entities_map.emplace(-3, flameNode);
				EXPECT_OWNER(sentinelInsertion.second);
				const bool originalFlickerLights = flickerLights;
				flickerLights = true;
				actFlame(flame);
				flickerLights = originalFlickerLights;
				EXPECT_OWNER(flame->skill[0] == 4);
				EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
				const Sint32 validTorchUid = flame->parent;
				flame->parent = std::numeric_limits<Sint32>::max();
				EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
				flame->parent = validTorchUid;
				flame->sprite = -1;
				EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
				flame->sprite = SPRITE_FLAME;
				auto sentinelRegistration =
					activeValidationMap.entities_map.find(-3);
				if (sentinelRegistration
					!= activeValidationMap.entities_map.end())
				{
					const node_t* const validFlameNode =
						sentinelRegistration->second;
					sentinelRegistration->second = torch->mynode;
					EXPECT_OWNER(!stagedMapOwner.validateActiveWorld(error));
					sentinelRegistration->second =
						const_cast<node_t*>(validFlameNode);
				}
				EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
				// actTorch() can remove itself after spawning a flame when its
				// supporting wall geometry disappears. actFlame() tolerates that
				// missing parent UID while its bounded particle lifetime remains.
				const auto torchRegistration = activeValidationMap.entities_map.find(
					validTorchUid);
				if (torchRegistration != activeValidationMap.entities_map.end()
					&& torchRegistration->second == torch->mynode)
				{
					activeValidationMap.entities_map.erase(torchRegistration);
				}
				node_t* const expiredTorchNode = torch->mynode;
				torch->mynode = nullptr;
				expiredTorchNode->element = nullptr;
				expiredTorchNode->deconstructor = &emptyDeconstructor;
				list_RemoveNode(expiredTorchNode);
				delete torch;
				torch = nullptr;
				EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
			}
			else
			{
				EXPECT_OWNER(false);
			}
			if (flameNode)
			{
				const auto sentinelRegistration =
					activeValidationMap.entities_map.find(-3);
				if (sentinelRegistration
					!= activeValidationMap.entities_map.end()
					&& sentinelRegistration->second == flameNode)
				{
					activeValidationMap.entities_map.erase(sentinelRegistration);
				}
				flame->mynode = nullptr;
				flameNode->element = nullptr;
				flameNode->deconstructor = &emptyDeconstructor;
				list_RemoveNode(flameNode);
				delete flame;
			}
			if (torch && torch->mynode)
			{
				const auto torchRegistration = activeValidationMap.entities_map.find(
					static_cast<Sint32>(torch->getUID()));
				if (torchRegistration != activeValidationMap.entities_map.end()
					&& torchRegistration->second == torch->mynode)
				{
					activeValidationMap.entities_map.erase(torchRegistration);
				}
				node_t* const torchNode = torch->mynode;
				torch->mynode = nullptr;
				torchNode->element = nullptr;
				torchNode->deconstructor = &emptyDeconstructor;
				list_RemoveNode(torchNode);
				delete torch;
			}
			entity_uids = originalGlobalEntityUid;
			EXPECT_OWNER(stagedMapOwner.validateActiveWorld(error));
		}
		EXPECT_OWNER(stagedMapOwner.player() == retainedPlayer);
		EXPECT_OWNER(stagedMapOwner.stats() == retainedStats);
		map_t& mutableStagedMap =
			const_cast<map_t&>(*stagedMapOwner.map());
		list_t* const stagedEntityList = mutableStagedMap.entities;
		mutableStagedMap.entities = mutableStagedMap.creatures;
		EXPECT_OWNER(!stagedMapOwner.validate(error));
		CandidateRuntimeOwner rejectedStorageRestore;
		EXPECT_OWNER(!stagedMapOwner.restore(rejectedStorageRestore, error));
		EXPECT_OWNER(!rejectedStorageRestore);
		const map_t* const stableCandidateStorage = stagedMapOwner.map();
		EXPECT_OWNER(!stagedMapOwner.exchangePayloadForTransaction(
			transactionTarget, error));
		EXPECT_OWNER(stagedMapOwner.map() == stableCandidateStorage);
		EXPECT_OWNER(std::strcmp(transactionTarget.name,
			"preserved-active-payload") == 0);
		EXPECT_OWNER(transactionTarget.width == 17
			&& transactionTarget.height == 19
			&& transactionTarget.skybox == 23);
		mutableStagedMap.entities = stagedEntityList;
		EXPECT_OWNER(stagedMapOwner.validate(error));
		EXPECT_OWNER(stagedMapOwner.exchangePayloadForTransaction(
			transactionTarget, error));
		EXPECT_OWNER(stagedMapOwner.map() == &transactionTarget);
		EXPECT_OWNER(transactionTarget.width == 8
			&& transactionTarget.height == 8);
		EXPECT_OWNER(transactionTarget.detachedCandidateOwned);
		EXPECT_OWNER(transactionTarget.entities
			== &stagedMapOwner.candidate()->entities());
		EXPECT_OWNER(stagedMapOwner.validate(error));
		map_t occupiedDisplacedStorage{};
		occupiedDisplacedStorage.width = 43;
		EXPECT_OWNER(!stagedMapOwner.moveDisplacedPayloadForTransaction(
			occupiedDisplacedStorage, error));
		EXPECT_OWNER(occupiedDisplacedStorage.width == 43);
		map_t displacedActiveStorage{};
		EXPECT_OWNER(stagedMapOwner.moveDisplacedPayloadForTransaction(
			displacedActiveStorage, error));
		EXPECT_OWNER(displacedActiveStorage.width == 17
			&& displacedActiveStorage.height == 19
			&& displacedActiveStorage.skybox == 23);
		EXPECT_OWNER(std::strcmp(displacedActiveStorage.name,
			"preserved-active-payload") == 0);
		map_t duplicateDisplacedStorage{};
		EXPECT_OWNER(!stagedMapOwner.moveDisplacedPayloadForTransaction(
			duplicateDisplacedStorage, error));
		EXPECT_OWNER(duplicateDisplacedStorage.width == 0);
		EXPECT_OWNER(transactionTarget.detachedCandidateOwned
			&& transactionTarget.width == 8);
		EXPECT_OWNER(stagedMapOwner.validate(error));
		WorldState rejectedWorldPublication;
		EXPECT_OWNER(!rejectedWorldPublication.bindMap(transactionTarget,
			"candidate-transaction.lmp", "candidate-transaction"));
		EXPECT_OWNER(rejectedWorldPublication.instanceCount() == 0);
		AutomatiaDetachedWorld::StagedCandidateMapOwner movedTransactionOwner(
			std::move(stagedMapOwner));
		EXPECT_OWNER(!stagedMapOwner);
		EXPECT_OWNER(movedTransactionOwner.map() == &transactionTarget);
		EXPECT_OWNER(movedTransactionOwner.validate(error));
		EXPECT_OWNER(!movedTransactionOwner.exchangePayloadForTransaction(
			rejectedSecondTarget, error));
		EXPECT_OWNER(movedTransactionOwner.map() == &transactionTarget);
		EXPECT_OWNER(transactionTarget.width == 8
			&& rejectedSecondTarget.width == 29
			&& rejectedSecondTarget.height == 31);
		CandidateRuntimeOwner rejectedTransactionRestore;
		EXPECT_OWNER(!movedTransactionOwner.restore(
			rejectedTransactionRestore, error));
		EXPECT_OWNER(!rejectedTransactionRestore);
		EXPECT_OWNER(movedTransactionOwner.map() == &transactionTarget);
		EXPECT_OWNER(transactionTarget.width == 8);
		EXPECT_OWNER(movedTransactionOwner.rollbackPayloadForTransaction());
		AutomatiaWorldStateStorage::exchangeMapState(
			displacedActiveStorage, transactionTarget);
		stagedMapOwner = std::move(movedTransactionOwner);
		EXPECT_OWNER(!movedTransactionOwner);
		EXPECT_OWNER(stagedMapOwner.map() == stableCandidateStorage);
		EXPECT_OWNER(std::strcmp(transactionTarget.name,
			"preserved-active-payload") == 0);
		EXPECT_OWNER(transactionTarget.width == 17
			&& transactionTarget.height == 19
			&& transactionTarget.skybox == 23);
		EXPECT_OWNER(!transactionTarget.detachedCandidateOwned);
		EXPECT_OWNER(stagedMapOwner.validate(error));

		auto occupiedStorageCandidate = std::make_unique<CandidateMap>(
			"candidate-storage-occupied-destination");
		EXPECT_OWNER(occupiedStorageCandidate->initializeGeometry(2, 2, error));
		CandidateRuntimeOwner occupiedStorageOwner;
		EXPECT_OWNER(CandidateRuntimeOwner::adopt(
			occupiedStorageCandidate, occupiedStorageOwner, error));
		const map_t* const occupiedStorageMap = occupiedStorageOwner.map();
		EXPECT_OWNER(!stagedMapOwner.restore(occupiedStorageOwner, error));
		EXPECT_OWNER(stagedMapOwner.validate(error));
		EXPECT_OWNER(occupiedStorageOwner.map() == occupiedStorageMap);
		EXPECT_OWNER(occupiedStorageOwner.validate(error));
		occupiedStorageOwner.reset();

		CandidateRuntimeOwner restoredStorageOwner;
		EXPECT_OWNER(stagedMapOwner.restore(restoredStorageOwner, error));
		EXPECT_OWNER(!stagedMapOwner);
		EXPECT_OWNER(restoredStorageOwner.map() == originalCandidateMap);
		EXPECT_OWNER(restoredStorageOwner.validate(error));

		const auto* const activeMapEntities = map.entities;
		const auto* const activeMapCreatures = map.creatures;
		const auto activeRegistry = map.entities_map;
		map_t destructorRollbackTarget{};
		destructorRollbackTarget.width = 37;
		destructorRollbackTarget.height = 41;
		{
			AutomatiaDetachedWorld::StagedCandidateMapOwner cleanupStorageOwner;
			EXPECT_OWNER(AutomatiaDetachedWorld::StagedCandidateMapOwner::stage(
				restoredStorageOwner, cleanupStorageOwner, error));
			EXPECT_OWNER(cleanupStorageOwner.validate(error));
			EXPECT_OWNER(cleanupStorageOwner.exchangePayloadForTransaction(
				destructorRollbackTarget, error));
			EXPECT_OWNER(destructorRollbackTarget.width == 8
				&& destructorRollbackTarget.height == 8
				&& destructorRollbackTarget.detachedCandidateOwned);
		}
		EXPECT_OWNER(!restoredStorageOwner);
		EXPECT_OWNER(destructorRollbackTarget.width == 37
			&& destructorRollbackTarget.height == 41
			&& !destructorRollbackTarget.detachedCandidateOwned);
		EXPECT_OWNER(map.entities == activeMapEntities);
		EXPECT_OWNER(map.creatures == activeMapCreatures);
		EXPECT_OWNER(map.entities_map == activeRegistry);
		EXPECT_OWNER(std::equal(std::begin(players), std::end(players),
			globalPlayersBefore.begin()));
		EXPECT_OWNER(std::equal(std::begin(stats), std::end(stats),
			globalStatsBefore.begin()));

	}
	auto rejected = std::make_unique<CandidateMap>("candidate-owner-rejected");
	EXPECT_OWNER(rejected->initializeGeometry(2, 2, error));
	CandidateRuntimeOwner invalidOwner;
	EXPECT_OWNER(CandidateRuntimeOwner::adopt(rejected, invalidOwner, error));
	EXPECT_OWNER(rejected == nullptr);
	EXPECT_OWNER(static_cast<bool>(invalidOwner));
	invalidOwner.reset();
	EXPECT_OWNER(!invalidOwner);
	EXPECT_OWNER(invalidOwner.map() == nullptr);
	EXPECT_OWNER(invalidOwner.player() == nullptr);
	EXPECT_OWNER(invalidOwner.stats() == nullptr);
	EXPECT_OWNER(!invalidOwner.validate(error));
#undef EXPECT_OWNER
}

bool tileIndexContains(TileEntityListHandler& index, Entity& entity)
{
    const int x = static_cast<int>(entity.x) >> 4;
    const int y = static_cast<int>(entity.y) >> 4;
    list_t* const tile = index.getTileList(x, y, entity.playableFloor);
    if (!tile || !entity.myTileListNode || entity.myTileListNode->list != tile
        || entity.myTileListNode->element != &entity)
    {
        return false;
    }
    for (node_t* node = tile->first; node; node = node->next)
    {
        if (node == entity.myTileListNode)
        {
            return true;
        }
    }
    return false;
}

void expect(bool value, const char* expression, int line)
{
    if (!value)
    {
        std::cerr << "FAILED at line " << line << ": " << expression << '\n';
        ++failures;
    }
}
#define EXPECT(value) expect((value), #value, __LINE__)

void testTickEvidenceRequiresMatchedHorizonAndCompleteShutdown()
{
	using Json = AutomatiaBugCapsule::Json;
	const Json rng = {
		{"local", 0}, {"net", 0}, {"map", 0},
		{"map_server", 0}, {"map_sequence", 0}};
	const Json hashes = {{"root", "0x0000000000000000"}};
	const Json sample = {
		{"update_index", 1U},
		{"tick", 4U},
		{"canonical_hashes", hashes},
		{"canonical_snapshot", Json::object()},
		{"rng", rng},
		{"entity_uid_allocator", 1U},
		{"item_uid_allocator", 1U},
		{"entity_count", 1U}};
	Json report = {
		{"phase", "production_source_tick"},
		{"success", true},
		{"first_tick_requested", true},
		{"first_tick_executed", true},
		{"active_world", true},
		{"map_initialized", true},
		{"player_bound", true},
		{"stat_bound", true},
		{"restore_active", false},
		{"tick_before", 3U},
		{"tick_after", 4U},
		{"world_state_clear_succeeded", true},
		{"deinit_game_completed", true},
		{"deinit_app_completed", true},
		{"engine_exit_code", 0},
		{"normal_shutdown", true},
		{"post_shutdown_active_world", false},
		{"post_shutdown_world_instance_count", 0U},
		{"post_shutdown_player_slots_null", true},
		{"input_policy", "default_headless_input_no_injected_events"},
		{"pre_tick_canonical_hashes", hashes},
		{"pre_tick_canonical_snapshot", Json::object()},
		{"pre_tick_rng", rng},
		{"pre_tick_map_geometry", Json::array({0})},
		{"post_tick_canonical_hashes", {{"root", "0x0000000000000000"}, {"tick", 4U}}},
		{"post_tick_canonical_snapshot", Json::object()},
		{"post_tick_rng", rng},
		{"post_tick_entity_state", Json::array({{
			{"map_list_node_matches", true}, {"uid", 1U}, {"skills", Json::array()}}})},
		{"post_tick_entity_count", 1U},
		{"simulation_updates_requested", 1U},
		{"simulation_progression_trace", Json::array({sample})}};

	EXPECT(hasValidTickEvidence(report, "production_source_tick", 1U));
	EXPECT(!hasValidTickEvidence(report, "production_source_tick", 3U));

	// The generated progressed-restore CTest is a single-player fixture with
	// three real updates. Its restored-roster requirement is exactly slot 0,
	// not the fifteen-slot disconnected/map-owned fixture checked elsewhere.
	Json progressedRestore = report;
	progressedRestore["phase"] = "production_restore";
	progressedRestore["tick_after"] = 6U;
	progressedRestore["simulation_updates_requested"] = 3U;
	Json secondUpdate = sample;
	secondUpdate["update_index"] = 2U;
	secondUpdate["tick"] = 5U;
	Json thirdUpdate = sample;
	thirdUpdate["update_index"] = 3U;
	thirdUpdate["tick"] = 6U;
	progressedRestore["simulation_progression_trace"]
		= Json::array({sample, secondUpdate, thirdUpdate});
	progressedRestore["first_tick_readiness"] = {
		{"pre_tick_restored_player_slot_count", std::size_t{1}},
		{"pre_tick_restored_player_slots", Json::array({0})}};
	progressedRestore["player_slot"] = 0;
	EXPECT(hasValidTickEvidence(progressedRestore, "production_restore", 3U)
		&& hasRequiredRestoredPlayerSlotRoster(progressedRestore, false));
	Json progressedRestoreWithExtraSlot = progressedRestore;
	progressedRestoreWithExtraSlot["first_tick_readiness"]["pre_tick_restored_player_slot_count"] = 2U;
	progressedRestoreWithExtraSlot["first_tick_readiness"]["pre_tick_restored_player_slots"]
		= Json::array({0, 14});
	EXPECT(hasValidTickEvidence(progressedRestoreWithExtraSlot,
		"production_restore", 3U));
	EXPECT(!hasRequiredRestoredPlayerSlotRoster(progressedRestoreWithExtraSlot, false));
	Json progressedRestoreWithWrongHorizon = progressedRestore;
	progressedRestoreWithWrongHorizon["tick_after"] = 5U;
	EXPECT(!hasValidTickEvidence(progressedRestoreWithWrongHorizon,
		"production_restore", 3U));
	EXPECT(hasRequiredRestoredPlayerSlotRoster(progressedRestoreWithWrongHorizon, false));

	Json liveWorldAfterShutdown = report;
	liveWorldAfterShutdown["post_shutdown_active_world"] = true;
	EXPECT(!hasValidTickEvidence(liveWorldAfterShutdown,
		"production_source_tick", 1U));
	Json retainedWorldInstance = report;
	retainedWorldInstance["post_shutdown_world_instance_count"] = 1U;
	EXPECT(!hasValidTickEvidence(retainedWorldInstance,
		"production_source_tick", 1U));
	Json retainedPlayerBinding = report;
	retainedPlayerBinding["post_shutdown_player_slots_null"] = false;
	EXPECT(!hasValidTickEvidence(retainedPlayerBinding,
		"production_source_tick", 1U));
}

void testRestoredPlayerSlotRosterRequirement()
{
	using Json = AutomatiaBugCapsule::Json;
	const Json singleSlotReport = {
		{"player_slot", 0},
		{"first_tick_readiness", {
			{"pre_tick_restored_player_slot_count", std::size_t{1}},
			{"pre_tick_restored_player_slots", Json::array({0})}
		}}
	};
	const Json multiSlotReport = {
		{"player_slot", 0},
		{"first_tick_readiness", {
			{"pre_tick_restored_player_slot_count", std::size_t{2}},
			{"pre_tick_restored_player_slots", Json::array({0, 14})}
		}}
	};
	Json malformedMultiSlotReport = multiSlotReport;
	malformedMultiSlotReport["first_tick_readiness"]["pre_tick_restored_player_slots"]
		= Json::array({0, 0});
	Json extraSinglePlayerSlotReport = singleSlotReport;
	extraSinglePlayerSlotReport["first_tick_readiness"]["pre_tick_restored_player_slots"]
		= Json::array({0, 14});
	extraSinglePlayerSlotReport["first_tick_readiness"]["pre_tick_restored_player_slot_count"] = 2;
	Json wrongSinglePlayerSlotReport = singleSlotReport;
	wrongSinglePlayerSlotReport["first_tick_readiness"]["pre_tick_restored_player_slots"]
		= Json::array({14});

	EXPECT(hasRequiredRestoredPlayerSlotRoster(singleSlotReport, false));
	EXPECT(!hasRequiredRestoredPlayerSlotRoster(extraSinglePlayerSlotReport, false));
	EXPECT(!hasRequiredRestoredPlayerSlotRoster(wrongSinglePlayerSlotReport, false));
	EXPECT(!hasRequiredRestoredPlayerSlotRoster(singleSlotReport, true));
	EXPECT(hasRequiredRestoredPlayerSlotRoster(multiSlotReport, true));
	EXPECT(!hasRequiredRestoredPlayerSlotRoster(malformedMultiSlotReport, true));

	const Json capturedDisconnectedBindings = Json::array({
		Json{{"player_index", 0}, {"entity_uid", 42U}, {"connected", true}},
		Json{{"player_index", 1}, {"entity_uid", 41U}, {"connected", false}},
		Json{{"player_index", 2}, {"entity_uid", 40U}, {"connected", false}},
		Json{{"player_index", 3}, {"entity_uid", 33U}, {"connected", false}}
	});
	Json retainedDisconnectedRosterReport = {
		{"player_slot", 0},
		{"first_tick_readiness", {
			{"pre_tick_restored_player_slot_count", std::size_t{4}},
			{"pre_tick_restored_player_slots", Json::array({0, 1, 2, 3})},
			{"pre_tick_restored_player_bindings", capturedDisconnectedBindings},
			{"pre_tick_connected_player_slots", Json::array({0})}
		}}
	};
	EXPECT(hasRequiredRestoredPlayerSlotRoster(
		retainedDisconnectedRosterReport, false, capturedDisconnectedBindings));
	Json disconnectedSlotMarkedActive = retainedDisconnectedRosterReport;
	disconnectedSlotMarkedActive["first_tick_readiness"]
		["pre_tick_connected_player_slots"] = Json::array({0, 1});
	disconnectedSlotMarkedActive["first_tick_readiness"]
		["pre_tick_restored_player_bindings"][1]["connected"] = true;
	EXPECT(!hasRequiredRestoredPlayerSlotRoster(
		disconnectedSlotMarkedActive, false, capturedDisconnectedBindings));
	Json restoredPlayerBindingChanged = retainedDisconnectedRosterReport;
	restoredPlayerBindingChanged["first_tick_readiness"]
		["pre_tick_restored_player_bindings"][3]["entity_uid"] = 34U;
	EXPECT(!hasRequiredRestoredPlayerSlotRoster(
		restoredPlayerBindingChanged, false, capturedDisconnectedBindings));
}

void testGeneratedWorldCallbackEvidenceProjection()
{
	using Json = AutomatiaBugCapsule::Json;
	const auto soundSource = [](unsigned int ticks, Sint32 delayCounter) {
		return Json{
			{"uid", 17}, {"persistent_id", 1073741911}, {"sprite", 130},
			{"ticks", ticks}, {"circuit_status", 1}, {"fired", 0},
			{"sound_id", 513}, {"volume", 178}, {"latch", 0},
			{"delay", 5}, {"delay_counter", delayCounter}, {"origin", 0},
			{"no_update", true}, {"entity_sound_present", false},
			{"map_list_node_matches", true},
			{"uid_registry_node_matches", true}};
	};
	Json progressedSoundReport = {
		{"tick_before", 3U}, {"tick_after", 6U},
		{"simulation_updates_requested", 3U},
		{"pre_tick_sound_source_state", Json::array({soundSource(3U, 5)})},
		{"post_tick_sound_source_state", Json::array({soundSource(6U, 5)})}};
	EXPECT(hasValidGeneratedSoundSourceCallbackEvidence(progressedSoundReport));
	Json initialSoundReport = {
		{"tick_before", 0U}, {"tick_after", 1U},
		{"simulation_updates_requested", 1U},
		{"pre_tick_sound_source_state", Json::array({soundSource(0U, 0)})},
		{"post_tick_sound_source_state", Json::array({soundSource(1U, 5)})}};
	EXPECT(hasValidGeneratedSoundSourceCallbackEvidence(initialSoundReport));
	Json wrongSoundHorizon = progressedSoundReport;
	wrongSoundHorizon["tick_after"] = 5U;
	EXPECT(!hasValidGeneratedSoundSourceCallbackEvidence(wrongSoundHorizon));
	Json wrongSoundTickOwnership = progressedSoundReport;
	wrongSoundTickOwnership["post_tick_sound_source_state"][0]["ticks"] = 5U;
	EXPECT(!hasValidGeneratedSoundSourceCallbackEvidence(wrongSoundTickOwnership));
	Json wrongSoundPreTick = progressedSoundReport;
	wrongSoundPreTick["pre_tick_sound_source_state"][0]["ticks"] = 2U;
	EXPECT(!hasValidGeneratedSoundSourceCallbackEvidence(wrongSoundPreTick));
	Json missingSoundMapNode = progressedSoundReport;
	missingSoundMapNode["pre_tick_sound_source_state"][0]
		["map_list_node_matches"] = false;
	EXPECT(!hasValidGeneratedSoundSourceCallbackEvidence(missingSoundMapNode));
	Json missingSoundUidRegistryNode = progressedSoundReport;
	missingSoundUidRegistryNode["post_tick_sound_source_state"][0]
		["uid_registry_node_matches"] = false;
	EXPECT(!hasValidGeneratedSoundSourceCallbackEvidence(
		missingSoundUidRegistryNode));
	Json wrongSoundPreDelayCounter = progressedSoundReport;
	wrongSoundPreDelayCounter["pre_tick_sound_source_state"][0]
		["delay_counter"] = 0;
	EXPECT(!hasValidGeneratedSoundSourceCallbackEvidence(wrongSoundPreDelayCounter));
	Json wrongSoundDelayCounter = progressedSoundReport;
	wrongSoundDelayCounter["post_tick_sound_source_state"][0]["delay_counter"] = 4;
	EXPECT(!hasValidGeneratedSoundSourceCallbackEvidence(wrongSoundDelayCounter));

	const auto lightField = [](std::size_t order, const char* fingerprint,
		std::uint32_t ownerUid) {
		return Json{
			{"light_list_order", order}, {"light_present", true},
			{"light_node_matches", true}, {"field_fingerprint_valid", true},
			{"field_fingerprint", fingerprint}, {"x", 12}, {"y", 14},
			{"radius", 5}, {"layer", 0}, {"index", 0}, {"source_tag", 3},
			{"contribution_layers", Json::array({0})},
			{"owners", Json::array({Json{
				{"uid", ownerUid}, {"map_list_node_matches", true},
				{"uid_registry_node_matches", true}}})}};
	};
	Json validLightFieldReport = {
		{"post_tick_runtime_light_fields", Json::array({
			lightField(0, "0x0123456789abcdef", 86),
			lightField(1, "0xfedcba9876543210", 87)})}};
	EXPECT(hasValidPostTickRuntimeLightFieldEvidence(validLightFieldReport));
	Json invalidLightOrder = validLightFieldReport;
	invalidLightOrder["post_tick_runtime_light_fields"][1]["light_list_order"] = 0;
	EXPECT(!hasValidPostTickRuntimeLightFieldEvidence(invalidLightOrder));
	Json invalidLightNode = validLightFieldReport;
	invalidLightNode["post_tick_runtime_light_fields"][0]["light_node_matches"] = false;
	EXPECT(!hasValidPostTickRuntimeLightFieldEvidence(invalidLightNode));
	Json invalidLightFingerprint = validLightFieldReport;
	invalidLightFingerprint["post_tick_runtime_light_fields"][0]
		["field_fingerprint_valid"] = false;
	EXPECT(!hasValidPostTickRuntimeLightFieldEvidence(invalidLightFingerprint));
	Json invalidLightOwner = validLightFieldReport;
	invalidLightOwner["post_tick_runtime_light_fields"][1]["owners"][0]
		["uid_registry_node_matches"] = false;
	EXPECT(!hasValidPostTickRuntimeLightFieldEvidence(invalidLightOwner));
	Json restoredLightFields = validLightFieldReport["post_tick_runtime_light_fields"];
	EXPECT(firstJsonDifference(validLightFieldReport["post_tick_runtime_light_fields"],
		restoredLightFields, "post_tick_runtime_light_fields").empty());
	restoredLightFields[1]["field_fingerprint"] = "0x0000000000000001";
	EXPECT(firstJsonDifference(validLightFieldReport["post_tick_runtime_light_fields"],
		restoredLightFields, "post_tick_runtime_light_fields")
		== "post_tick_runtime_light_fields[1].field_fingerprint (value differs)");
}

void testPreparedMapRegistryNodeTransferReadiness()
{
	using AutomatiaWorldStateStorage::PreparedMapRegistryNodeTransfer;
	PreparedMapRegistryNodeTransfer::Registry registry;
	map_t source{};
	map_t target{};
	registry.emplace(&source, "source-instance");

	PreparedMapRegistryNodeTransfer transfer;
	std::string error;
	EXPECT(transfer.prepare(registry, &source, &target,
		"source-instance", error));
	EXPECT(error.empty());
	EXPECT(transfer.ready());
	EXPECT(transfer.readyForCommit());

	auto sourceEntry = registry.find(&source);
	EXPECT(sourceEntry != registry.end());
	if (sourceEntry == registry.end()) return;
	sourceEntry->second = "changed-instance";
	EXPECT(!transfer.readyForCommit());
	sourceEntry->second = "source-instance";
	EXPECT(transfer.readyForCommit());

	registry.emplace(&target, "occupied-target");
	EXPECT(!transfer.readyForCommit());
	registry.erase(&target);
	EXPECT(transfer.readyForCommit());

	registry.erase(&source);
	EXPECT(!transfer.readyForCommit());
	registry.emplace(&source, "source-instance");
	EXPECT(transfer.readyForCommit());

	// publication.commit() swaps the mapped identity before the prepared node
	// is rekeyed. Structural readiness was checked before that intended change.
	registry.find(&source)->second = "published-source-identity";
	transfer.commit();
	EXPECT(!transfer.ready());
	EXPECT(registry.find(&source) == registry.end());
	const auto movedEntry = registry.find(&target);
	EXPECT(movedEntry != registry.end());
	EXPECT(movedEntry != registry.end()
		&& movedEntry->second == "published-source-identity");
}

void testCandidateGateGraphTopology()
{
	AutomatiaDetachedWorld::CandidateMap candidate("candidate-gate-topology");
	std::string error;
	if (!candidate.initializeGeometry(5, 5, error))
	{
		EXPECT(false);
		return;
	}
	Entity* gate = candidate.createEntity(0, false, error);
	if (!gate)
	{
		EXPECT(false);
		return;
	}
	gate->behavior = &actGate;
	gate->x = 40;
	gate->y = 40;
	gate->yaw = 0;
	TileEntityListHandler candidateIndex;
	struct DetachCandidateTileNode
	{
		TileEntityListHandler& index;
		Entity& entity;
		~DetachCandidateTileNode()
		{
			entity.myTileListNode = nullptr;
			index.emptyGridEntities();
		}
	} detach{candidateIndex, *gate};
	EXPECT(candidateIndex.addEntity(*gate) != nullptr);

	CandidatePathMaps pathMaps;
	pathMaps.grounded.assign(25, 0);
	pathMaps.flying.assign(25, 0);
	for (int x = 0; x < 5; ++x)
	{
		const int zone = x <= 2 ? 1 : 2;
		pathMaps.grounded[static_cast<std::size_t>(2 + x * 5)] = zone;
		pathMaps.flying[static_cast<std::size_t>(2 + x * 5)] = zone;
	}
	CandidateGateGraphs graphs;
	int* const activeGrounded = pathMapGrounded;
	int* const activeFlying = pathMapFlying;
	const int activeZone = pathMapZone;
	EXPECT(prepareCandidateGateGraphs(candidate.map(), candidateIndex,
		pathMaps, graphs, error));
	EXPECT(graphs.grounded.subzones.size() == 25);
	EXPECT(graphs.flying.subzones.size() == 25);
	EXPECT(graphs.grounded.gates.size() == 1);
	EXPECT(graphs.flying.gates.size() == 1);
	if (graphs.grounded.gates.size() == 1)
	{
		EXPECT(graphs.grounded.gates[0].x == 2);
		EXPECT(graphs.grounded.gates[0].y == 2);
		EXPECT(graphs.grounded.gates[0].zone1 == 1);
		EXPECT(graphs.grounded.gates[0].zone2 == 2);
		EXPECT(graphs.grounded.gates[0].uid == gate->getUID());
		EXPECT(graphs.grounded.gates[0].direction == 0);
	}
	EXPECT(graphs.grounded.numSubzones == 3);
	EXPECT(graphs.grounded.edges.size() == 1);
	std::vector<pathnode_t> candidatePath{{ 99, 99, 0, 0, -1, -1 }};
	gate->flags[PASSABLE] = false;
	EXPECT(!candidateGateRouteExists(candidate.map(), candidateIndex,
		graphs.grounded, 1, 2));
	EXPECT(!generatePathOnCandidateMap(candidate.map(), candidateIndex,
		pathMaps.grounded, graphs.grounded, 0, 2, 4, 2,
		candidatePath, error, 100));
	EXPECT(candidatePath.size() == 1 && candidatePath[0].x == 99);
	gate->flags[PASSABLE] = true;
	EXPECT(candidateGateRouteExists(candidate.map(), candidateIndex,
		graphs.grounded, 1, 2));
	EXPECT(generatePathOnCandidateMap(candidate.map(), candidateIndex,
		pathMaps.grounded, graphs.grounded, 0, 2, 4, 2,
		candidatePath, error, 100));
	EXPECT(candidatePath.size() == 4);
	for (const pathnode_t& step : candidatePath)
	{
		EXPECT(step.y == 2);
	}
	CandidateGateGraph mismatchedTopology = graphs.grounded;
	mismatchedTopology.subzones[2] = 0;
	EXPECT(!generatePathOnCandidateMap(candidate.map(), candidateIndex,
		pathMaps.grounded, mismatchedTopology, 0, 2, 4, 2,
		candidatePath, error, 100));
	EXPECT(!error.empty());
	EXPECT(candidatePath.size() == 4 && candidatePath[0].x == 1);
	const int* originalGroundedPathMap = pathMapGrounded;
	const int* originalFlyingPathMap = pathMapFlying;
	const int originalPathMapZone = pathMapZone;
	CandidatePathRuntimeBinding pathRuntime;
	EXPECT(pathRuntime.prepare(candidate.map(), pathMaps, graphs, error));
	EXPECT(pathRuntime.ready() && !pathRuntime.published());
	EXPECT(!pathRuntime.publish(map, error));
	EXPECT(!error.empty());
	EXPECT(pathMapGrounded == originalGroundedPathMap);
	EXPECT(pathMapFlying == originalFlyingPathMap);
	EXPECT(pathMapZone == originalPathMapZone);
	EXPECT(pathRuntime.publish(candidate.map(), error));
	EXPECT(pathRuntime.published());
	EXPECT(pathMapGrounded != originalGroundedPathMap);
	EXPECT(pathMapFlying != originalFlyingPathMap);
	EXPECT(pathMapGrounded[2] == pathMaps.grounded[2]);
	EXPECT(pathMapFlying[2] == pathMaps.flying[2]);
	EXPECT(pathMapZone == 3);
	pathRuntime.detach();
	EXPECT(!pathRuntime.published());
	EXPECT(pathMapGrounded == originalGroundedPathMap);
	EXPECT(pathMapFlying == originalFlyingPathMap);
	EXPECT(pathMapZone == originalPathMapZone);
	{
		CandidatePathRuntimeBinding automaticDetach;
		EXPECT(automaticDetach.prepare(candidate.map(), pathMaps, graphs, error));
		EXPECT(automaticDetach.publish(candidate.map(), error));
		EXPECT(automaticDetach.published());
	}
	EXPECT(pathMapGrounded == originalGroundedPathMap);
	EXPECT(pathMapFlying == originalFlyingPathMap);
	EXPECT(pathMapZone == originalPathMapZone);
	int* transferredGroundedPathMap = nullptr;
	int* transferredFlyingPathMap = nullptr;
	int transferredPathMapZone = 1;
	{
		CandidatePathRuntimeBinding transferredRuntime;
		EXPECT(transferredRuntime.prepare(candidate.map(), pathMaps, graphs, error));
		EXPECT(!transferredRuntime.canCommitPublishedOwnership());
		EXPECT(transferredRuntime.publish(candidate.map(), error));
		EXPECT(transferredRuntime.canCommitPublishedOwnership());
		EXPECT(transferredRuntime.takePublishedPathMaps(
			transferredGroundedPathMap, transferredFlyingPathMap,
			transferredPathMapZone));
		EXPECT(!transferredRuntime.canCommitPublishedOwnership());
		EXPECT(transferredGroundedPathMap == pathMapGrounded);
		EXPECT(transferredFlyingPathMap == pathMapFlying);
		EXPECT(transferredPathMapZone == pathMapZone);
		// Before the enclosing world commit is finalized, detach remains available
		// and restores the old globals. The caller now owns the transferred arrays.
		transferredRuntime.detach();
	}
	EXPECT(pathMapGrounded == originalGroundedPathMap);
	EXPECT(pathMapFlying == originalFlyingPathMap);
	EXPECT(pathMapZone == originalPathMapZone);
	std::free(transferredGroundedPathMap);
	std::free(transferredFlyingPathMap);
	CandidateGateGraphs invalidRuntimeGraphs = graphs;
	invalidRuntimeGraphs.flying.subzones.pop_back();
	CandidatePathRuntimeBinding rejectedRuntime;
	EXPECT(!rejectedRuntime.prepare(candidate.map(), pathMaps,
		invalidRuntimeGraphs, error));
	EXPECT(!error.empty());
	EXPECT(!rejectedRuntime.ready());
	EXPECT(pathMapGrounded == originalGroundedPathMap);
	EXPECT(pathMapFlying == originalFlyingPathMap);
	EXPECT(pathMapZone == originalPathMapZone);
	TileEntityListHandler missingCandidateIndex;
	EXPECT(!candidateGateRouteExists(candidate.map(), missingCandidateIndex,
		graphs.grounded, 1, 2));
	EXPECT(!generatePathOnCandidateMap(candidate.map(), missingCandidateIndex,
		pathMaps.grounded, graphs.grounded, 0, 2, 4, 2,
		candidatePath, error, 100));
	EXPECT(candidatePath.size() == 4);
	gate->flags[PASSABLE] = false;
	pathMaps.grounded.assign(25, 0);
	pathMaps.flying.assign(25, 0);
	for (int y = 0; y < 5; ++y)
	{
		const int zone = y <= 2 ? 1 : 2;
		pathMaps.grounded[static_cast<std::size_t>(y + 2 * 5)] = zone;
		pathMaps.flying[static_cast<std::size_t>(y + 2 * 5)] = zone;
	}
	gate->yaw = static_cast<real_t>(PI / 2);
	EXPECT(prepareCandidateGateGraphs(candidate.map(), candidateIndex,
		pathMaps, graphs, error));
	EXPECT(graphs.grounded.gates.size() == 1);
	if (graphs.grounded.gates.size() == 1)
	{
		EXPECT(graphs.grounded.gates[0].direction == 1);
		EXPECT(graphs.grounded.gates[0].zone1 == 1);
		EXPECT(graphs.grounded.gates[0].zone2 == 2);
	}

	const CandidateGateGraphs preservedGraphs = graphs;
	gate->x = 0;
	gate->y = 0;
	EXPECT(!prepareCandidateGateGraphs(candidate.map(), candidateIndex,
		pathMaps, graphs, error));
	EXPECT(graphs.grounded.subzones == preservedGraphs.grounded.subzones);
	EXPECT(graphs.grounded.gates.size() == preservedGraphs.grounded.gates.size());
	EXPECT(graphs.grounded.edges == preservedGraphs.grounded.edges);
	EXPECT(pathMapGrounded == activeGrounded);
	EXPECT(pathMapFlying == activeFlying);
	EXPECT(pathMapZone == activeZone);
}

void testProductionRngRestoreIsAtomic()
{
    using Json = AutomatiaBugCapsule::Json;
    const std::array<BaronyRNG::State, 5> originalStates{{
        local_rng.snapshot(), net_rng.snapshot(), map_rng.snapshot(),
        map_server_rng.snapshot(), map_sequence_rng.snapshot()
    }};
    struct RestoreGlobalRngs
    {
        const std::array<BaronyRNG::State, 5>& states;
        ~RestoreGlobalRngs()
        {
            local_rng.restore(states[0]);
            net_rng.restore(states[1]);
            map_rng.restore(states[2]);
            map_server_rng.restore(states[3]);
            map_sequence_rng.restore(states[4]);
        }
    } restoreGlobalRngs{originalStates};

    auto stateDocument = [](const BaronyRNG::State& state) {
        Json document = {
            {"state_version", 1}, {"seeded", state.seeded},
            {"seed_size", state.seed_size}, {"index_1", state.i1},
            {"index_2", state.i2}, {"bytes_read", state.bytes_read},
            {"seed", Json::array()}, {"buffer", Json::array()}
        };
        for (const std::uint8_t byte : state.seed)
        {
            document["seed"].push_back(byte);
        }
        for (const std::uint8_t byte : state.buffer)
        {
            document["buffer"].push_back(byte);
        }
        return document;
    };
    const auto stateEqual = [](const BaronyRNG::State& left,
        const BaronyRNG::State& right) {
        return left.seeded == right.seeded
            && left.seed_size == right.seed_size
            && left.i1 == right.i1 && left.i2 == right.i2
            && left.bytes_read == right.bytes_read
            && left.seed == right.seed && left.buffer == right.buffer;
    };

    BaronyRNG replacement{};
    const std::array<std::uint8_t, 8> seed{{2, 4, 6, 8, 10, 12, 14, 16}};
    replacement.seedBytes(seed.data(), seed.size());
    std::array<std::uint8_t, 37> advance{};
    replacement.getBytes(advance.data(), advance.size());
    const BaronyRNG::State replacementState = replacement.snapshot();
    Json valid = Json::object();
    for (const char* name : {"local", "net", "map", "map_server", "map_sequence"})
    {
        valid[name] = stateDocument(replacementState);
    }

    Json malformedLastStream = valid;
    malformedLastStream["map_sequence"]["buffer"][0] = 256U;
    std::string error;
    EXPECT(!automatiaRestoreRngStreamsAtomicallyForTesting(
        malformedLastStream, error));
    EXPECT(!error.empty());
    const std::array<BaronyRNG::State, 5> afterRejectedRestore{{
        local_rng.snapshot(), net_rng.snapshot(), map_rng.snapshot(),
        map_server_rng.snapshot(), map_sequence_rng.snapshot()
    }};
    for (std::size_t index = 0; index < afterRejectedRestore.size(); ++index)
    {
        EXPECT(stateEqual(originalStates[index], afterRejectedRestore[index]));
    }

    error.clear();
    EXPECT(automatiaRestoreRngStreamsAtomicallyForTesting(valid, error));
    const std::array<BaronyRNG::State, 5> afterAcceptedRestore{{
        local_rng.snapshot(), net_rng.snapshot(), map_rng.snapshot(),
        map_server_rng.snapshot(), map_sequence_rng.snapshot()
    }};
    for (const BaronyRNG::State& state : afterAcceptedRestore)
    {
        EXPECT(stateEqual(replacementState, state));
    }
}

void testProductionMovementUsesExplicitCandidateMap()
{
	AutomatiaDetachedWorld::CandidateMap candidate(
		"candidate-movement-context", 100, 100);
	std::string error;
	EXPECT(candidate.initializeGeometry(8, 8, error));
	map_t& candidateMap = const_cast<map_t&>(candidate.map());
	Entity* const player = candidate.createEntity(0, false, error);
	EXPECT(player != nullptr);
	if (!player)
	{
		return;
	}
	player->x = 56;
	player->y = 56;
	player->sizex = 0;
	player->sizey = 0;
	player->playableFloor = DEFAULT_PLAYABLE_FLOOR;

	EXPECT(automatiaPlayerMovementWouldEnterMissingFloorForTesting(
		candidateMap, player, 0.0, 0.0));
	EXPECT(candidateMap.setTileAt(3, 3, FLOORLAYER, 1));
	EXPECT(!automatiaPlayerMovementWouldEnterMissingFloorForTesting(
		candidateMap, player, 0.0, 0.0));
	auto candidateIndex = std::make_unique<TileEntityListHandler>();
	std::unordered_map<Uint32, std::map<Uint32, ParticleEmitterHit_t>> candidateEmitterHits;
	hit_t candidateHit{};
	const hit_t activeHitBefore = hit;
	player->behavior = &actPlayer;
	EXPECT(candidateMap.setTileAt(3, 3, FLOORLAYER, 0));
	EXPECT(automatiaBaronyClearWithMapForTesting(
		candidateMap, *candidateIndex, false, false, false, 1.0,
		candidateEmitterHits, 0, candidateHit, 56, 56, player) == 0);
	EXPECT(candidateHit.mapx == 3 && candidateHit.mapy == 3
		&& candidateHit.entity == nullptr);
	EXPECT(automatiaBaronyClearWithMapForTesting(
		candidateMap, *candidateIndex, false, true, false, 1.0,
		candidateEmitterHits, 0, candidateHit, 56, 56, player) == 1);
	EXPECT(candidateMap.setTileAt(3, 3, FLOORLAYER, 1));
	player->behavior = nullptr;
	EXPECT(candidateMap.setTileAt(3, 3, OBSTACLELAYER, 1));
	EXPECT(automatiaBaronyClearWithMapForTesting(
		candidateMap, *candidateIndex, false, false, false, 1.0,
		candidateEmitterHits, 0, candidateHit, 56, 56, player) == 0);
	EXPECT(candidateHit.mapx == 3 && candidateHit.mapy == 3 && candidateHit.entity == nullptr);
	EXPECT(hit.x == activeHitBefore.x && hit.y == activeHitBefore.y
		&& hit.mapx == activeHitBefore.mapx && hit.mapy == activeHitBefore.mapy
		&& hit.entity == activeHitBefore.entity && hit.side == activeHitBefore.side);
	EXPECT(candidateMap.setTileAt(3, 3, OBSTACLELAYER, 0));
	Entity* const blocker = candidate.createEntity(1, false, error);
	EXPECT(blocker != nullptr);
	if (blocker)
	{
		blocker->x = 56;
		blocker->y = 56;
		blocker->sizex = 4;
		blocker->sizey = 4;
		EXPECT(candidateIndex->addEntity(*player) != nullptr);
		EXPECT(candidateIndex->addEntity(*blocker) != nullptr);
		EXPECT(automatiaBaronyClearWithMapForTesting(
			candidateMap, *candidateIndex, false, false, false, 1.0,
			candidateEmitterHits, 0, candidateHit, 56, 56, player) == 0);
		EXPECT(candidateHit.entity == blocker);
		EXPECT(hit.x == activeHitBefore.x && hit.y == activeHitBefore.y
			&& hit.mapx == activeHitBefore.mapx && hit.mapy == activeHitBefore.mapy
			&& hit.entity == activeHitBefore.entity && hit.side == activeHitBefore.side);
		player->myTileListNode = nullptr;
		blocker->myTileListNode = nullptr;
		candidateIndex->emptyGridEntities();
	}
	EXPECT(candidate.validate(error));
}

void testCandidateCollisionUsesCandidateUidRegistry()
{
	AutomatiaDetachedWorld::CandidateMap candidate(
		"candidate-collision-uid-context", 0x7f000000, 1);
	std::string error;
	EXPECT(candidate.initializeGeometry(8, 8, error));
	map_t& candidateMap = const_cast<map_t&>(candidate.map());
	EXPECT(candidateMap.setTileAt(3, 3, FLOORLAYER, 1));
	Entity* const shooter = candidate.createEntity(0, false, error);
	Entity* const ownedChild = candidate.createEntity(1, false, error);
	Entity* const projectile = candidate.createEntity(2, false, error);
	EXPECT(shooter != nullptr);
	EXPECT(ownedChild != nullptr);
	EXPECT(projectile != nullptr);
	if (!shooter || !ownedChild || !projectile) return;

	shooter->behavior = &actPlayer;
	shooter->playableFloor = DEFAULT_PLAYABLE_FLOOR;
	shooter->x = 56;
	shooter->y = 56;
	ownedChild->parent = shooter->getUID();
	ownedChild->playableFloor = DEFAULT_PLAYABLE_FLOOR;
	ownedChild->x = 56;
	ownedChild->y = 56;
	ownedChild->sizex = 4;
	ownedChild->sizey = 4;
	projectile->behavior = &actArrow;
	projectile->parent = shooter->getUID();
	projectile->playableFloor = DEFAULT_PLAYABLE_FLOOR;
	projectile->x = 56;
	projectile->y = 56;
	projectile->sizex = 1;
	projectile->sizey = 1;

	auto candidateIndex = std::make_unique<TileEntityListHandler>();
	EXPECT(candidateIndex->addEntity(*shooter) != nullptr);
	EXPECT(candidateIndex->addEntity(*ownedChild) != nullptr);
	EXPECT(candidateIndex->addEntity(*projectile) != nullptr);
	std::unordered_map<Uint32, std::map<Uint32, ParticleEmitterHit_t>> candidateEmitterHits;
	hit_t candidateHit{};
	const hit_t activeHitBefore = hit;
	EXPECT(automatiaBaronyClearWithMapForTesting(
		candidateMap, *candidateIndex, false, false, false, 1.0,
		candidateEmitterHits, 0, candidateHit,
		56, 56, projectile) == 1);
	EXPECT(hit.x == activeHitBefore.x && hit.y == activeHitBefore.y
		&& hit.mapx == activeHitBefore.mapx && hit.mapy == activeHitBefore.mapy
		&& hit.entity == activeHitBefore.entity && hit.side == activeHitBefore.side);
	shooter->myTileListNode = nullptr;
	ownedChild->myTileListNode = nullptr;
	projectile->myTileListNode = nullptr;
	candidateIndex->emptyGridEntities();
	EXPECT(candidate.validate(error));
}

void testNullListNodeDeconstructor()
{
    list_t list{};
    node_t* const node = list_AddNodeLast(&list);
    EXPECT(node != nullptr);
    if (!node)
    {
        return;
    }
    node->element = std::malloc(1);
    EXPECT(node->element != nullptr);
    node->size = 1;
    node->deconstructor = nullptr;
    list_RemoveNode(node);
    EXPECT(list.first == nullptr);
    EXPECT(list.last == nullptr);
    EXPECT(list.size == 0);
}

void testStatFollowerListCopyAndDestruction()
{
    statFollowerDeconstructorCalls = 0;
    {
        Stat source(0, Stat::InitializationMode::DetachedCandidate);
        node_t* const sourceNode = list_AddNodeLast(&source.FOLLOWERS);
        EXPECT(sourceNode != nullptr);
        if (!sourceNode)
        {
            return;
        }
        auto* const sourceUid = static_cast<Uint32*>(std::malloc(sizeof(Uint32)));
        EXPECT(sourceUid != nullptr);
        if (!sourceUid)
        {
            list_RemoveNode(sourceNode);
            return;
        }
        *sourceUid = 0x12345678;
        sourceNode->element = sourceUid;
        sourceNode->deconstructor = &countStatFollowerDeconstructor;
        sourceNode->size = sizeof(Uint32);

        list_t copiedFollowers{};
        list_Copy(&copiedFollowers, &source.FOLLOWERS);
        EXPECT(copiedFollowers.size == 1);
        EXPECT(copiedFollowers.first && copiedFollowers.first->size == sizeof(Uint32));
        EXPECT(copiedFollowers.first && copiedFollowers.first->element
            && *static_cast<Uint32*>(copiedFollowers.first->element) == 0x12345678);
        EXPECT(copiedFollowers.first && copiedFollowers.first->element != sourceUid);
        list_FreeAll(&copiedFollowers);
        EXPECT(statFollowerDeconstructorCalls == 1);
    }
    EXPECT(statFollowerDeconstructorCalls == 2);
}

void testPreparedWorldActivationTileIndex()
{
    std::string error;
    AutomatiaDetachedWorld::CandidateMap active("active-tile-index", 2000, 3000);
    AutomatiaDetachedWorld::CandidateMap candidate("candidate-tile-index", 4000, 5000);
    EXPECT(active.initializeGeometry(8, 8, error));
    EXPECT(candidate.initializeGeometry(8, 8, error));
    Entity* const activeEntity = active.createEntity(751, false, error);
    Entity* const candidateFirst = candidate.createEntity(752, false, error);
    Entity* const candidateSecond = candidate.createEntity(753, false, error);
    Entity* lateEntity = nullptr;
    EXPECT(activeEntity != nullptr);
    EXPECT(candidateFirst != nullptr);
    EXPECT(candidateSecond != nullptr);
    if (!activeEntity || !candidateFirst || !candidateSecond)
    {
        return;
    }
    activeEntity->x = 16;
    activeEntity->y = 32;
    candidateFirst->x = 48;
    candidateFirst->y = 64;
    candidateSecond->x = 80;
    candidateSecond->y = 96;

    // TileEntityListHandler contains a 256x256 compatibility grid. Heap-own it
    // and keep it alive until indexed Entities have been unlinked.
    auto activeIndex = std::make_unique<TileEntityListHandler>();

    // Exercise production coordinate validation directly with malformed and
    // out-of-range values. These cases must reject before creating a tile node
    // or mutating the index. They are safe boundary regressions, not a replay
    // of the preserved historical crash experiment.
    Entity* const invalidEntity = candidate.createEntity(754, false, error);
    EXPECT(invalidEntity != nullptr);
    if (invalidEntity)
    {
        invalidEntity->x = std::numeric_limits<real_t>::quiet_NaN();
        EXPECT(activeIndex->addEntity(*invalidEntity) == nullptr);
        EXPECT(invalidEntity->myTileListNode == nullptr);
        EXPECT(activeIndex->isEmpty());

        invalidEntity->x = 16;
        invalidEntity->y = std::numeric_limits<real_t>::infinity();
        EXPECT(activeIndex->addEntity(*invalidEntity) == nullptr);
        EXPECT(invalidEntity->myTileListNode == nullptr);
        EXPECT(activeIndex->isEmpty());

        invalidEntity->y = 32;
        invalidEntity->x = std::numeric_limits<real_t>::max();
        EXPECT(activeIndex->addEntity(*invalidEntity) == nullptr);
        EXPECT(invalidEntity->myTileListNode == nullptr);
        EXPECT(activeIndex->isEmpty());

        invalidEntity->x = -16;
        EXPECT(activeIndex->addEntity(*invalidEntity) == nullptr);
        EXPECT(invalidEntity->myTileListNode == nullptr);
        EXPECT(activeIndex->isEmpty());

        // Keep the CandidateMap valid for the existing activation-plan cases.
        invalidEntity->x = 16;
        invalidEntity->y = 32;
    }

	// Exercise a temporary handler on the test stack. Its compatibility grid
	// must be separately heap-backed, while list lookup and insertion retain
	// their normal production behavior.
	if (invalidEntity)
	{
		TileEntityListHandler stackIndex;
		node_t* const stackNode = stackIndex.addEntity(*invalidEntity);
		EXPECT(stackNode != nullptr);
		EXPECT(stackNode && stackNode->list == stackIndex.getTileList(1, 2));
		invalidEntity->myTileListNode = nullptr;
		stackIndex.emptyGridEntities();
		EXPECT(stackIndex.isEmpty());
	}

    node_t* const originalActiveNode = activeIndex->addEntity(*activeEntity);
    EXPECT(originalActiveNode != nullptr);
    EXPECT(activeEntity->myTileListNode == originalActiveNode);
    EXPECT(candidateFirst->myTileListNode == nullptr);
    EXPECT(candidateSecond->myTileListNode == nullptr);

    {
        PreparedWorldActivationPlan plan;
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(error.empty());
        EXPECT(plan.tileIndexReady());
        EXPECT(plan.tileIndexReadyFor(candidate.map()));
        EXPECT(!plan.tileIndexReadyFor(active.map()));
        EXPECT(!plan.completeForWorldPublication());
        EXPECT(activeEntity->myTileListNode == originalActiveNode);
        EXPECT(originalActiveNode->list == activeIndex->getTileList(1, 2));
        EXPECT(tileIndexContains(*activeIndex, *activeEntity));
        EXPECT(candidateFirst->myTileListNode != nullptr);
        EXPECT(candidateSecond->myTileListNode != nullptr);
    }
    EXPECT(candidateFirst->myTileListNode == nullptr);
    EXPECT(candidateSecond->myTileListNode == nullptr);
    EXPECT(activeEntity->myTileListNode == originalActiveNode);
    EXPECT(originalActiveNode->list == activeIndex->getTileList(1, 2));

    // A rejected replacement must revoke the previous prepared index. Otherwise
    // callers can publish stale ownership after prepare reports failure.
    {
        PreparedWorldActivationPlan plan;
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(plan.tileIndexReady());
        AutomatiaDetachedWorld::CandidateMap incomplete("incomplete-tile-index");
        EXPECT(!plan.prepareDetachedCandidate(incomplete, active.map(), error));
        EXPECT(!error.empty());
        EXPECT(!plan.tileIndexReady());
        EXPECT(candidateFirst->myTileListNode == nullptr);
        EXPECT(candidateSecond->myTileListNode == nullptr);
        EXPECT(activeEntity->myTileListNode == originalActiveNode);
        TileEntityListHandler emptyDestination;
        plan.publishTileIndex(emptyDestination, candidate.map());
        EXPECT(emptyDestination.isEmpty());
        // Safe cleanup even on the unfixed implementation which publishes stale nodes.
        candidateFirst->myTileListNode = nullptr;
        candidateSecond->myTileListNode = nullptr;
        if (invalidEntity)
        {
            invalidEntity->myTileListNode = nullptr;
        }
        emptyDestination.emptyGridEntities();
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(plan.tileIndexReady());
        const PlayableFloorId originalFloor = candidateSecond->playableFloor;
        candidateSecond->playableFloor = static_cast<PlayableFloorId>(
            MAX_PLAYABLE_FLOORS_PER_MAP);
        EXPECT(!plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(!error.empty());
        EXPECT(!plan.tileIndexReady());
        EXPECT(candidateFirst->myTileListNode == nullptr);
        EXPECT(candidateSecond->myTileListNode == nullptr);
        EXPECT(activeEntity->myTileListNode == originalActiveNode);
        candidateSecond->playableFloor = originalFloor;
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(error.empty());
        EXPECT(plan.tileIndexReady());
    }

    // The readiness receipt is tied to the exact candidate entity-list payload
    // and each entity's prepared floor/tile bucket, not just a still-live plan.
    {
        PreparedWorldActivationPlan plan;
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(plan.tileIndexReadyFor(candidate.map()));

        candidateSecond->x = 96;
        EXPECT(!plan.tileIndexReadyFor(candidate.map()));
        candidateSecond->x = 80;
        EXPECT(plan.tileIndexReadyFor(candidate.map()));

        lateEntity = candidate.createEntity(755, false, error);
        EXPECT(lateEntity != nullptr);
        if (lateEntity)
        {
            lateEntity->x = 112;
            lateEntity->y = 112;
            EXPECT(!plan.tileIndexReadyFor(candidate.map()));
            TileEntityListHandler emptyDestination;
            plan.publishTileIndex(emptyDestination, candidate.map());
            EXPECT(emptyDestination.isEmpty());
        }
    }
    EXPECT(candidateFirst->myTileListNode == nullptr);
    EXPECT(candidateSecond->myTileListNode == nullptr);
    EXPECT(!lateEntity || lateEntity->myTileListNode == nullptr);

    // Releasing a stale plan must not clear a newer tile-node owner on the
    // same Entity. The old prepared node remains isolated until plan teardown.
    {
        auto replacementIndex = std::make_unique<TileEntityListHandler>();
        node_t* replacementNode = nullptr;
        {
            PreparedWorldActivationPlan plan;
            EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
            node_t* const preparedNode = candidateFirst->myTileListNode;
            EXPECT(preparedNode != nullptr);
            candidateFirst->myTileListNode = nullptr;
            replacementNode = replacementIndex->addEntity(*candidateFirst);
            EXPECT(replacementNode != nullptr);
            EXPECT(replacementNode != preparedNode);
        }
        EXPECT(candidateFirst->myTileListNode == replacementNode);
        candidateFirst->myTileListNode = nullptr;
        replacementIndex->emptyGridEntities();
    }

    candidateSecond->x = 5000;
    {
        PreparedWorldActivationPlan plan;
        EXPECT(!plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(!error.empty());
        EXPECT(candidateFirst->myTileListNode == nullptr);
        EXPECT(candidateSecond->myTileListNode == nullptr);
        EXPECT(activeEntity->myTileListNode == originalActiveNode);
    }
    candidateSecond->x = 80;

    {
        PreparedWorldActivationPlan plan;
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(plan.tileIndexReady());
        plan.publishTileIndex(*activeIndex, candidate.map());
        EXPECT(plan.tileIndexReady());
        EXPECT(activeEntity->myTileListNode == originalActiveNode);
        EXPECT(candidateFirst->myTileListNode != nullptr);
        EXPECT(candidateSecond->myTileListNode != nullptr);

        activeEntity->myTileListNode = nullptr;
        activeIndex->emptyGridEntities();
        EXPECT(activeIndex->isEmpty());
        plan.publishTileIndex(*activeIndex, candidate.map());
        EXPECT(!plan.tileIndexReady());
        EXPECT(tileIndexContains(*activeIndex, *candidateFirst));
        EXPECT(tileIndexContains(*activeIndex, *candidateSecond));
        EXPECT(candidateFirst->myTileListNode->list == activeIndex->getTileList(3, 4));
        EXPECT(candidateSecond->myTileListNode->list == activeIndex->getTileList(5, 6));
    }

    candidateFirst->myTileListNode = nullptr;
    candidateSecond->myTileListNode = nullptr;
    if (lateEntity)
    {
        lateEntity->myTileListNode = nullptr;
    }
    activeIndex->emptyGridEntities();
    EXPECT(activeIndex->isEmpty());
}

AutomatiaEvidence::EntityState captureEntityState(const Entity& entity)
{
    AutomatiaEvidence::EntityState state;
    state.uid = entity.getUID();
    state.persistentId = entity.persistentID;
    state.kind = "sprite:" + std::to_string(entity.sprite);
    state.sprite = entity.sprite;
    state.playableFloor = entity.playableFloor;
    state.authoredMapLayer = entity.structuralMapLayer();
    state.ticks = entity.ticks;
    state.x = entity.x;
    state.y = entity.y;
    state.z = entity.z;
    state.yaw = entity.yaw;
    state.pitch = entity.pitch;
    state.roll = entity.roll;
    state.velocityX = entity.vel_x;
    state.velocityY = entity.vel_y;
    state.velocityZ = entity.vel_z;
    state.parentUid = entity.parent;
    state.skills.assign(entity.skill, entity.skill + NUMENTITYSKILLS);
    state.floatingSkills.assign(entity.fskill, entity.fskill + NUMENTITYFSKILLS);
    state.flags.reserve(std::size(entity.flags));
    for (const bool flag : entity.flags)
    {
        state.flags.push_back(flag ? 1 : 0);
    }
    if (entity.string)
    {
        state.text = std::string(entity.string).substr(0, 256);
        state.textOriginalSize = std::strlen(entity.string);
        state.textCaptureTruncated = state.textOriginalSize > 256;
    }
    return state;
}

struct EntityDelete
{
    static void destroy(void* value) { delete static_cast<Entity*>(value); }
};

bool testHudCallbacksRejectInvalidPlayerSlots()
{
	actHudWeapon(nullptr);
	actHudArm(nullptr);
	for (const Sint32 slot : {static_cast<Sint32>(-1),
		static_cast<Sint32>(MAXPLAYERS)})
	{
		Entity weapon(315, 1, nullptr, nullptr);
		weapon.skill[11] = slot;
		actHudWeapon(&weapon);
		EXPECT(weapon.mynode == nullptr);
		EXPECT(weapon.skill[11] == slot);

		Entity arm(634, 1, nullptr, nullptr);
		arm.skill[11] = slot;
		actHudArm(&arm);
		EXPECT(arm.mynode == nullptr);
		EXPECT(arm.skill[11] == slot);
	}
	Player* const previousPlayer = players[0];
	Stat* const previousStat = stats[0];
	Player detachedPlayer(0, false, Player::DetachedCandidateTag{});
	players[0] = nullptr;
	Entity unboundWeapon(315, 1, nullptr, nullptr);
	unboundWeapon.skill[11] = 0;
	actHudWeapon(&unboundWeapon);
	EXPECT(unboundWeapon.mynode == nullptr);
	EXPECT(detachedPlayer.hud.weapon == nullptr);
	Entity unboundArm(634, 1, nullptr, nullptr);
	unboundArm.skill[11] = 0;
	actHudArm(&unboundArm);
	EXPECT(unboundArm.mynode == nullptr);
	EXPECT(detachedPlayer.hud.arm == nullptr);

	players[0] = &detachedPlayer;
	stats[0] = nullptr;
	Entity missingStatWeapon(315, 1, nullptr, nullptr);
	missingStatWeapon.skill[11] = 0;
	detachedPlayer.hud.weapon = &missingStatWeapon;
	actHudWeapon(&missingStatWeapon);
	EXPECT(missingStatWeapon.mynode == nullptr);
	EXPECT(detachedPlayer.hud.weapon == nullptr);
	Entity missingStatArm(634, 1, nullptr, nullptr);
	missingStatArm.skill[11] = 0;
	detachedPlayer.hud.arm = &missingStatArm;
	actHudArm(&missingStatArm);
	EXPECT(missingStatArm.mynode == nullptr);
	EXPECT(detachedPlayer.hud.arm == nullptr);

	struct ScopedActiveMapEntityList
	{
		list_t entities{};
		list_t* savedEntityList = map.entities;
		decltype(map.entities_map) savedEntityRegistry = std::move(map.entities_map);
		Uint32 savedEntityUidAllocator = entity_uids;
		decltype(multiplayer) savedMultiplayer = multiplayer;
		bool savedLoading = loading;
		std::size_t deletionQueueBaseline = static_cast<std::size_t>(
			list_Size(&entitiesdeleted));

		ScopedActiveMapEntityList()
		{
			map.entities = &entities;
			multiplayer = SINGLE;
			loading = true;
		}

		~ScopedActiveMapEntityList()
		{
			while (entities.first)
			{
				list_RemoveNode(entities.first);
			}
			const std::size_t beforeDrain = static_cast<std::size_t>(
				list_Size(&entitiesdeleted));
			const std::size_t newMarkers = beforeDrain > deletionQueueBaseline
				? beforeDrain - deletionQueueBaseline : 0;
			for (std::size_t index = 0; index < newMarkers; ++index)
			{
				if (!entitiesdeleted.last)
				{
					break;
				}
				entitiesdeleted.last->element = nullptr;
				list_RemoveNode(entitiesdeleted.last);
			}
			AutomatiaDeletionDiagnostics::recordDrained(
				newMarkers, AutomatiaDeletionDiagnostics::Operation::ProcessInitialization,
				beforeDrain, static_cast<std::size_t>(list_Size(&entitiesdeleted)));
			map.entities = savedEntityList;
			map.entities_map = std::move(savedEntityRegistry);
			entity_uids = savedEntityUidAllocator;
			multiplayer = savedMultiplayer;
			loading = savedLoading;
		}
	};

	{
		ScopedActiveMapEntityList fixture;
		auto* const weapon = new Entity(315, 1, &fixture.entities, nullptr);
		auto* const arm = new Entity(109, 1, &fixture.entities, nullptr);
		weapon->behavior = &actHudWeapon;
		arm->behavior = &actHudArm;
		weapon->skill[11] = 0;
		arm->skill[11] = 0;
		weapon->parent = arm->getUID();
		arm->parent = weapon->getUID();
		detachedPlayer.hud.weapon = weapon;
		detachedPlayer.hud.arm = arm;

		actHudWeapon(weapon);
		EXPECT(fixture.entities.size == 0);
		EXPECT(map.entities_map.empty());
		EXPECT(detachedPlayer.hud.weapon == nullptr);
		EXPECT(detachedPlayer.hud.arm == nullptr);
	}

	{
		ScopedActiveMapEntityList fixture;
		auto* const weapon = new Entity(315, 1, &fixture.entities, nullptr);
		auto* const unrelatedArm = new Entity(109, 1, &fixture.entities, nullptr);
		weapon->behavior = &actHudWeapon;
		unrelatedArm->behavior = &actHudArm;
		weapon->skill[11] = 0;
		unrelatedArm->skill[11] = 0;
		weapon->parent = unrelatedArm->getUID();
		unrelatedArm->parent = 0;
		detachedPlayer.hud.weapon = weapon;
		detachedPlayer.hud.arm = unrelatedArm;

		actHudWeapon(weapon);
		EXPECT(fixture.entities.size == 1);
		EXPECT(map.entities_map.size() == 1);
		EXPECT(detachedPlayer.hud.weapon == nullptr);
		EXPECT(detachedPlayer.hud.arm == unrelatedArm);
		detachedPlayer.hud.arm = nullptr;
	}

	players[0] = previousPlayer;
	stats[0] = previousStat;
	return true;
}

bool testHudCallbackStateDtoAndCandidateRebind()
{
	struct ScopedHudDtoMap
	{
		list_t entities{};
		list_t* savedEntityList = map.entities;
		decltype(map.entities_map) savedEntityRegistry = std::move(map.entities_map);
		unsigned int savedMapWidth = map.width;
		unsigned int savedMapHeight = map.height;
		Uint32 savedEntityUidAllocator = entity_uids;
		decltype(multiplayer) savedMultiplayer = multiplayer;
		bool savedLoading = loading;
		std::size_t deletionQueueBaseline = static_cast<std::size_t>(
			list_Size(&entitiesdeleted));

		ScopedHudDtoMap()
		{
			map.entities = &entities;
			map.width = 16;
			map.height = 16;
			multiplayer = SINGLE;
			loading = true;
		}

		~ScopedHudDtoMap()
		{
			while (entities.first)
			{
				list_RemoveNode(entities.first);
			}
			const std::size_t beforeDrain = static_cast<std::size_t>(
				list_Size(&entitiesdeleted));
			const std::size_t newMarkers = beforeDrain > deletionQueueBaseline
				? beforeDrain - deletionQueueBaseline : 0;
			for (std::size_t index = 0; index < newMarkers; ++index)
			{
				if (!entitiesdeleted.last)
				{
					break;
				}
				entitiesdeleted.last->element = nullptr;
				list_RemoveNode(entitiesdeleted.last);
			}
			AutomatiaDeletionDiagnostics::recordDrained(newMarkers,
				AutomatiaDeletionDiagnostics::Operation::ProcessInitialization,
				beforeDrain, static_cast<std::size_t>(list_Size(&entitiesdeleted)));
			map.entities = savedEntityList;
			map.entities_map = std::move(savedEntityRegistry);
			map.width = savedMapWidth;
			map.height = savedMapHeight;
			entity_uids = savedEntityUidAllocator;
			multiplayer = savedMultiplayer;
			loading = savedLoading;
		}
	};

	ScopedHudDtoMap fixture;
	struct ScopedCameraState
	{
		cameravars_t saved = cameravars[0];
		~ScopedCameraState() { cameravars[0] = saved; }
	} cameraGuard;
	Player sourcePlayer(0, false, Player::DetachedCandidateTag{});
	std::string error;
	AutomatiaRuntimeGraph::Json state;
	Entity* sourceWeapon = nullptr;
	Entity* sourceArm = nullptr;
	Entity* candidateWeapon = nullptr;
	Entity* candidateArm = nullptr;
	std::uint32_t expectedWeaponUid = 0;
	std::uint32_t expectedArmUid = 0;

	const auto makePair = [&](Entity*& weapon, Entity*& arm) {
		weapon = new Entity(315, 1, &fixture.entities, nullptr);
		arm = new Entity(109, 1, &fixture.entities, nullptr);
		if (!weapon || !arm || !weapon->mynode || !arm->mynode)
		{
			return false;
		}
		weapon->mynode->deconstructor = &EntityDelete::destroy;
		arm->mynode->deconstructor = &EntityDelete::destroy;
		weapon->behavior = &actHudWeapon;
		arm->behavior = &actHudArm;
		weapon->skill[11] = 0;
		arm->skill[11] = 0;
		weapon->parent = arm->getUID();
		arm->parent = weapon->getUID();
		return map.entities_map.size() == 2
			&& map.entities_map.at(weapon->getUID()) == weapon->mynode
			&& map.entities_map.at(arm->getUID()) == arm->mynode;
	};

	if (!makePair(sourceWeapon, sourceArm))
	{
		std::cerr << "HUD DTO fixture could not register the production weapon/arm pair\n";
		return false;
	}
	expectedWeaponUid = sourceWeapon->getUID();
	expectedArmUid = sourceArm->getUID();
	sourcePlayer.hud.weapon = sourceWeapon;
	sourcePlayer.hud.arm = sourceArm;
	sourcePlayer.hud.weaponSwitch = true;
	sourcePlayer.hud.shieldSwitch = false;
	sourcePlayer.hud.throwGimpTimer = 4;
	sourcePlayer.hud.pickaxeGimpTimer = 5;
	sourcePlayer.hud.swapWeaponGimpTimer = 6;
	sourcePlayer.hud.bowGimpTimer = 7;
	sourcePlayer.hud.bowFire = false;
	sourcePlayer.hud.bowIsBeingDrawn = false;
	sourcePlayer.hud.bowStartDrawingTick = 123;
	sourcePlayer.hud.bowDrawBaseTicks = 44;
	sourcePlayer.ghost.startRoomX = 7;
	sourcePlayer.ghost.startRoomY = 8;
	auto& sourceFlailAnimation = sourcePlayer.hud.flailAnimation;
	sourceFlailAnimation.pitch = static_cast<real_t>(-0.5);
	sourceFlailAnimation.roll = static_cast<real_t>(0.75);
	sourceFlailAnimation.yaw = static_cast<real_t>(0.125);
	sourceFlailAnimation.spin = static_cast<real_t>(0.4);
	sourceFlailAnimation.spin2 = static_cast<real_t>(0.6);
	sourceFlailAnimation.bounce = static_cast<real_t>(-0.2);
	sourceFlailAnimation.rollSpin = static_cast<real_t>(4.5);
	sourceFlailAnimation.prevYaw = static_cast<real_t>(1.5);
	sourceFlailAnimation.spinState = 2;
	sourceFlailAnimation.needsInit = false;
	sourcePlayer.hud.bolasAnimation.spinScale = static_cast<real_t>(0.65);
	sourcePlayer.hud.bolasAnimation.spinYaw = static_cast<real_t>(-3.25);
	cameravars[0].shakex = static_cast<real_t>(1.25);
	cameravars[0].shakex2 = static_cast<real_t>(-2.5);
	cameravars[0].shakey = 3;
	cameravars[0].shakey2 = -4;
	if (!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, state, error))
	{
		std::cerr << "Production HUD DTO capture failed: " << error << '\n';
		return false;
	}
	EXPECT(state.value("format", std::string{})
		== "barony-automatia-player-hud-callback-state");
	EXPECT(state.value("schema_version", 0U) == 5U);
	EXPECT(state.size() == 27);
	EXPECT(state.value("ghost_start_room_x", -2) == 7);
	EXPECT(state.value("ghost_start_room_y", -2) == 8);
	EXPECT(state["flail_animation"].size() == 10);
	EXPECT(state["flail_animation"].value("pitch", 0.0)
		== static_cast<double>(sourceFlailAnimation.pitch));
	EXPECT(state["flail_animation"].value("roll", 0.0)
		== static_cast<double>(sourceFlailAnimation.roll));
	EXPECT(state["flail_animation"].value("yaw", 0.0)
		== static_cast<double>(sourceFlailAnimation.yaw));
	EXPECT(state["flail_animation"].value("spin", 0.0)
		== static_cast<double>(sourceFlailAnimation.spin));
	EXPECT(state["flail_animation"].value("spin2", 0.0)
		== static_cast<double>(sourceFlailAnimation.spin2));
	EXPECT(state["flail_animation"].value("bounce", 0.0)
		== static_cast<double>(sourceFlailAnimation.bounce));
	EXPECT(state["flail_animation"].value("roll_spin", 0.0)
		== static_cast<double>(sourceFlailAnimation.rollSpin));
	EXPECT(state["flail_animation"].value("prev_yaw", 0.0)
		== static_cast<double>(sourceFlailAnimation.prevYaw));
	EXPECT(state["flail_animation"].value("spin_state", -1) == 2);
	EXPECT(!state["flail_animation"].value("needs_init", true));
	EXPECT(state["bolas_animation"].size() == 2);
	EXPECT(state["bolas_animation"].value("spin_scale", -1.0) == 0.65);
	EXPECT(state["bolas_animation"].value("spin_yaw", 0.0) == -3.25);
	EXPECT(state["entity_uids"].is_object());
	EXPECT(state["entity_uids"].size() == 9);
	EXPECT(state["entity_uids"]["weapon"].get<std::uint32_t>() == expectedWeaponUid);
	EXPECT(state["entity_uids"]["arm"].get<std::uint32_t>() == expectedArmUid);
	EXPECT(state["entity_uids"]["magic_left_hand"].get<std::uint32_t>() == 0U);
	EXPECT(state["entity_uids"]["magic_right_hand"].get<std::uint32_t>() == 0U);
	EXPECT(state["entity_uids"]["magic_rangefinder"].get<std::uint32_t>() == 0U);
	EXPECT(state["entity_uids"]["shield"].get<std::uint32_t>() == 0U);
	EXPECT(state["entity_uids"]["additional"].get<std::uint32_t>() == 0U);
	EXPECT(state["entity_uids"]["arrow_model"].get<std::uint32_t>() == 0U);
	EXPECT(state["entity_uids"]["additional2"].get<std::uint32_t>() == 0U);
	EXPECT(state.value("player_slot", -1) == 0);
	EXPECT(state.value("weapon_uid", 0U) == expectedWeaponUid);
	EXPECT(state.value("arm_uid", 0U) == expectedArmUid);
	EXPECT(state.value("throw_gimp_timer", -1) == 4);
	EXPECT(state.value("pickaxe_gimp_timer", -1) == 5);
	EXPECT(state.value("swap_weapon_gimp_timer", -1) == 6);
	EXPECT(state.value("bow_gimp_timer", -1) == 7);
	EXPECT(state.value("camera_shakey", 0) == 3);
	EXPECT(state.value("camera_shakey2", 0) == -4);
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		state, sourcePlayer, map, error));
	sourcePlayer.gui_mode = GUI_MODE_INVENTORY;
	AutomatiaRuntimeGraph::Json openGuiState;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, openGuiState, error));
	EXPECT(error.find("Player GUI state that is not captured") != std::string::npos);
	EXPECT(!AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		state, sourcePlayer, map, error));
	sourcePlayer.gui_mode = GUI_MODE_NONE;
	sourcePlayer.GUI.activeModule = Player::GUI_t::MODULE_INVENTORY;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, openGuiState, error));
	EXPECT(error.find("Player GUI state that is not captured") != std::string::npos);
	sourcePlayer.GUI.activeModule = Player::GUI_t::MODULE_NONE;
	sourcePlayer.inventoryUI.spellPanel.bOpen = true;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, openGuiState, error));
	EXPECT(error.find("Player GUI state that is not captured") != std::string::npos);
	sourcePlayer.inventoryUI.spellPanel.bOpen = false;
	auto expectUncapturedGuiStateRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedGuiState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedGuiState, error)
			|| error.find("Player GUI state that is not captured") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player GUI state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("Player GUI state that is not captured") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player GUI state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	auto& cursorWarp = sourcePlayer.inventoryUI.cursor;
	const auto previousQueuedCursorModule = cursorWarp.queuedModule;
	Frame queuedCursorTarget("automatia cursor warp guard test");
	const auto previousQueuedCursorFrame = cursorWarp.queuedFrameToWarpTo;
	EXPECT(cursorWarp.queuedModule == Player::GUI_t::MODULE_NONE);
	EXPECT(cursorWarp.queuedFrameToWarpTo == nullptr);
	cursorWarp.queuedModule = Player::GUI_t::MODULE_INVENTORY;
	EXPECT(expectUncapturedGuiStateRejected("pending cursor warp module"));
	cursorWarp.queuedModule = Player::GUI_t::MODULE_NONE;
	cursorWarp.queuedFrameToWarpTo = &queuedCursorTarget;
	EXPECT(expectUncapturedGuiStateRejected("pending cursor warp Frame pointer"));
	cursorWarp.queuedFrameToWarpTo = previousQueuedCursorFrame;
	cursorWarp.queuedModule = previousQueuedCursorModule;
	sourcePlayer.hud.statusFxFocusedWindowActive = true;
	EXPECT(expectUncapturedGuiStateRejected("focused status effects window"));
	sourcePlayer.hud.statusFxFocusedWindowActive = false;
	sourcePlayer.GUI.dropdownMenu.bOpen = true;
	EXPECT(expectUncapturedGuiStateRejected("open dropdown"));
	sourcePlayer.GUI.dropdownMenu.bOpen = false;
	sourcePlayer.GUI.dropdownMenu.bClosedThisTick = true;
	EXPECT(expectUncapturedGuiStateRejected("dropdown closed-this-tick transition"));
	sourcePlayer.GUI.dropdownMenu.bClosedThisTick = false;
	auto* const sourceUIInteraction = inputs.getUIInteraction(sourcePlayer.getPlayerNum());
	sourceUIInteraction->itemMenuOpen = true;
	EXPECT(expectUncapturedGuiStateRejected("legacy item context menu"));
	sourceUIInteraction->itemMenuOpen = false;
	const Uint32 previousItemUidAllocator = itemuids;
	Item* const detachedHeldItem = newItem(
		IRON_SWORD, EXCELLENT, 0, 1, 0x2468, true, nullptr);
	if (!detachedHeldItem)
	{
		std::cerr << "Player GUI regression could not allocate detached held-item fixture\n";
		return false;
	}
	sourceUIInteraction->selectedItem = detachedHeldItem;
	EXPECT(expectUncapturedGuiStateRejected("held inventory item"));
	sourceUIInteraction->selectedItem = nullptr;
	free(detachedHeldItem);
	itemuids = previousItemUidAllocator;
	sourceUIInteraction->selectedItemFromHotbar = 3;
	EXPECT(expectUncapturedGuiStateRejected("hotbar selection origin"));
	sourceUIInteraction->selectedItemFromHotbar = -1;
	sourceUIInteraction->selectedItemFromChest = 77U;
	EXPECT(expectUncapturedGuiStateRejected("chest selection origin"));
	sourceUIInteraction->selectedItemFromChest = 0;
	sourceUIInteraction->toggleclick = true;
	EXPECT(expectUncapturedGuiStateRejected("inventory click latch"));
	sourceUIInteraction->toggleclick = false;
	sourcePlayer.GUI.previousModule = Player::GUI_t::MODULE_INVENTORY;
	EXPECT(expectUncapturedGuiStateRejected("previous GUI module"));
	sourcePlayer.GUI.previousModule = Player::GUI_t::MODULE_NONE;
	sourcePlayer.GUI.hoveringButtonModule = Player::GUI_t::MODULE_INVENTORY;
	EXPECT(expectUncapturedGuiStateRejected("hovered GUI module button"));
	sourcePlayer.GUI.hoveringButtonModule = Player::GUI_t::MODULE_NONE;
	sourcePlayer.inventoryUI.appraisal.timer = 3;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, openGuiState, error));
	EXPECT(error.find("appraisal or item-notification state") != std::string::npos);
	EXPECT(!AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		state, sourcePlayer, map, error));
	sourcePlayer.inventoryUI.appraisal.timer = 0;
	sourcePlayer.inventoryUI.appraisal.current_item = 77U;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, openGuiState, error));
	EXPECT(error.find("appraisal or item-notification state") != std::string::npos);
	sourcePlayer.inventoryUI.appraisal.current_item = 0;
	sourcePlayer.inventoryUI.appraisal.appraisalProgressionItems.emplace(77U, 5);
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, openGuiState, error));
	EXPECT(error.find("appraisal or item-notification state") != std::string::npos);
	sourcePlayer.inventoryUI.appraisal.appraisalProgressionItems.clear();
	auto& appraisalNotifications = sourcePlayer.inventoryUI.appraisal.itemsToNotify;
	appraisalNotifications.emplace(77U,
		Player::Inventory_t::Appraisal_t::NOTIFY_ITEM_WAITING_TO_HOVER);
	error.clear();
	AutomatiaRuntimeGraph::Json waitingNotificationState;
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, waitingNotificationState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		waitingNotificationState, sourcePlayer, map, error));
	appraisalNotifications.clear();
	auto expectUncapturedNotificationStateRejected = [&](const auto stateValue, const char* field) {
		appraisalNotifications.emplace(77U, stateValue);
		AutomatiaRuntimeGraph::Json uncapturedNotificationState;
		error.clear();
		const bool captureRejected = !AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedNotificationState, error)
			&& error.find("appraisal or item-notification state") != std::string::npos;
		error.clear();
		const bool validationRejected = !AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			&& error.find("appraisal or item-notification state") != std::string::npos;
		appraisalNotifications.clear();
		if (!captureRejected || !validationRejected)
		{
			std::cerr << "HUD callbacks did not reject uncaptured item notification state: "
				<< field << '\n';
			return false;
		}
		return true;
	};
	EXPECT(expectUncapturedNotificationStateRejected(
		Player::Inventory_t::Appraisal_t::NOTIFY_ITEM_HOVERED, "hovered notification"));
	EXPECT(expectUncapturedNotificationStateRejected(
		Player::Inventory_t::Appraisal_t::NOTIFY_ITEM_REMOVE, "pending removal notification"));
	auto expectUncapturedMagicRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedMagicState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedMagicState, error)
			|| error.find("uncaptured Player Magic state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player Magic state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player Magic state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player Magic state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	sourcePlayer.magic.equipSpell(&spell_forcebolt);
	EXPECT(expectUncapturedMagicRejected("selected spell"));
	sourcePlayer.magic.equipSpell(nullptr);
	sourcePlayer.magic.selected_spell_alternate[0] = &spell_forcebolt;
	EXPECT(expectUncapturedMagicRejected("alternate selected spell"));
	sourcePlayer.magic.selected_spell_alternate[0] = nullptr;
	sourcePlayer.magic.selected_spell_last_appearance = 17;
	EXPECT(expectUncapturedMagicRejected("selected spell appearance"));
	sourcePlayer.magic.selected_spell_last_appearance = -1;
	sourcePlayer.magic.bHasUnreadNewSpell = true;
	EXPECT(expectUncapturedMagicRejected("unread new-spell flag"));
	sourcePlayer.magic.bHasUnreadNewSpell = false;
	sourcePlayer.magic.noManaFeedbackTicks = 2;
	EXPECT(expectUncapturedMagicRejected("no-mana feedback timer"));
	sourcePlayer.magic.noManaFeedbackTicks = 0;
	sourcePlayer.magic.noManaProcessedOnTick = 3;
	EXPECT(expectUncapturedMagicRejected("no-mana processed tick"));
	sourcePlayer.magic.noManaProcessedOnTick = 0;
	sourcePlayer.magic.telekinesisTarget = 42;
	EXPECT(expectUncapturedMagicRejected("telekinesis target UID"));
	sourcePlayer.magic.telekinesisTarget = 0;
	sourcePlayer.magic.spellbookUidFromHotbarSlot = 43;
	EXPECT(expectUncapturedMagicRejected("pending spellbook UID"));
	sourcePlayer.magic.spellbookUidFromHotbarSlot = 0;
	sourcePlayer.mechanics.learnedSpells.insert(spell_forcebolt.ID);
	EXPECT(expectUncapturedMagicRejected("learned-spell history"));
	sourcePlayer.mechanics.learnedSpells.clear();
	node_t* const learnedSpellNode =
		list_AddNodeLast(&sourcePlayer.magic.spellList);
	if (!learnedSpellNode)
	{
		std::cerr << "HUD Magic regression could not allocate a spell-list node\n";
		return false;
	}
	learnedSpellNode->element = &spell_forcebolt;
	learnedSpellNode->size = sizeof(spell_t);
	learnedSpellNode->deconstructor = &emptyDeconstructor;
	EXPECT(expectUncapturedMagicRejected("learned spell list"));
	list_RemoveNode(learnedSpellNode);
	auto expectUncapturedMechanicsRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedMechanicsState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedMechanicsState, error)
			|| error.find("uncaptured Player Mechanics state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player Mechanics state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player Mechanics state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player Mechanics state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	auto expectUncapturedMovementRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedMovementState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedMovementState, error)
			|| error.find("uncaptured Player Movement state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player Movement state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player Movement state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player Movement state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	auto expectUncapturedChatRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedChatState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedChatState, error)
			|| error.find("uncaptured Player chat state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player chat state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player chat state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player chat state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	auto expectUncapturedDialogueRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedDialogueState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedDialogueState, error)
			|| error.find("uncaptured Player dialogue state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player dialogue state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player dialogue state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player dialogue state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	auto expectUncapturedWorldTooltipRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedWorldTooltipState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedWorldTooltipState, error)
			|| error.find("uncaptured Player world-tooltip state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player world-tooltip state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player world-tooltip state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player world-tooltip state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	auto& compendiumProgress = sourcePlayer.compendiumProgress;
	compendiumProgress.itemEvents["run"][7] = 3;
	compendiumProgress.floorEvents[-2]["floor"][11] = 4;
	compendiumProgress.playerEquipSlotTime[TOOL_DUCK] = 12;
	compendiumProgress.allyTimeSpent[GYROBOT] = 13;
	compendiumProgress.playerDistAccum = 0.25;
	compendiumProgress.playerSneakTime = 1;
	compendiumProgress.playerAliveTimeMoving = 2;
	compendiumProgress.playerAliveTimeStopped = 3;
	compendiumProgress.playerAliveTimeTotal = 4;
	compendiumProgress.playerGameTimeTotal = 5;
	AutomatiaRuntimeGraph::Json independentHudState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, independentHudState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		independentHudState, sourcePlayer, map, error));
	compendiumProgress.itemEvents.clear();
	compendiumProgress.floorEvents.clear();
	compendiumProgress.playerEquipSlotTime.clear();
	compendiumProgress.allyTimeSpent.clear();
	compendiumProgress.playerDistAccum = 0.0;
	compendiumProgress.playerSneakTime = 0;
	compendiumProgress.playerAliveTimeMoving = 0;
	compendiumProgress.playerAliveTimeStopped = 0;
	compendiumProgress.playerAliveTimeTotal = 0;
	compendiumProgress.playerGameTimeTotal = 0;
	sourcePlayer.mechanics.previouslyLevitating = true;
	EXPECT(expectUncapturedMechanicsRejected("previous levitation transition"));
	sourcePlayer.mechanics.previouslyLevitating = false;
	const int previousMonsterEmoteGimpTimer =
		sourcePlayer.movement.monsterEmoteGimpTimer;
	const int previousSelectedEntityGimpTimer =
		sourcePlayer.movement.selectedEntityGimpTimer;
	const bool previousInsectoidLevitating =
		sourcePlayer.movement.insectoidLevitating;
	sourcePlayer.movement.monsterEmoteGimpTimer = 0;
	sourcePlayer.movement.selectedEntityGimpTimer = 0;
	sourcePlayer.movement.insectoidLevitating = false;
	AutomatiaRuntimeGraph::Json neutralMovementState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralMovementState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralMovementState, sourcePlayer, map, error));
	sourcePlayer.movement.monsterEmoteGimpTimer = 1;
	EXPECT(expectUncapturedMovementRejected("monster-emote cooldown"));
	sourcePlayer.movement.monsterEmoteGimpTimer = 0;
	sourcePlayer.movement.selectedEntityGimpTimer = 1;
	EXPECT(expectUncapturedMovementRejected("held-use selected-entity throttle"));
	sourcePlayer.movement.selectedEntityGimpTimer = 0;
	sourcePlayer.movement.insectoidLevitating = true;
	EXPECT(expectUncapturedMovementRejected(
		"insectoid levitation animation transition"));
	sourcePlayer.movement.monsterEmoteGimpTimer = previousMonsterEmoteGimpTimer;
	sourcePlayer.movement.selectedEntityGimpTimer = previousSelectedEntityGimpTimer;
	sourcePlayer.movement.insectoidLevitating = previousInsectoidLevitating;
	const auto previousChatChannel = sourcePlayer.messageZone.chatChannel;
	const bool previousChatSelectorActive =
		sourcePlayer.messageZone.chatChannelSelectorActive;
	const bool previousChatSelectorManagedCursor =
		sourcePlayer.messageZone.chatChannelSelectorManagedCursor;
	const bool previousChatSelectorPriorCursor =
		sourcePlayer.messageZone.chatChannelSelectorPriorCursor;
	const bool previousCommand = command;
	command = false;
	sourcePlayer.messageZone.chatChannel = AutomatiaPartyChat::Channel::Global;
	sourcePlayer.messageZone.chatChannelSelectorActive = false;
	sourcePlayer.messageZone.chatChannelSelectorManagedCursor = false;
	sourcePlayer.messageZone.chatChannelSelectorPriorCursor = false;
	AutomatiaRuntimeGraph::Json neutralChatState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralChatState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralChatState, sourcePlayer, map, error));
	command = true;
	EXPECT(expectUncapturedChatRejected("active chat or command text entry"));
	command = false;
	sourcePlayer.messageZone.chatChannel = AutomatiaPartyChat::Channel::Party;
	EXPECT(expectUncapturedChatRejected("non-global chat routing channel"));
	sourcePlayer.messageZone.chatChannel = AutomatiaPartyChat::Channel::Global;
	sourcePlayer.messageZone.chatChannelSelectorActive = true;
	EXPECT(expectUncapturedChatRejected("chat channel selector cursor transition"));
	sourcePlayer.messageZone.chatChannel = previousChatChannel;
	sourcePlayer.messageZone.chatChannelSelectorActive = previousChatSelectorActive;
	sourcePlayer.messageZone.chatChannelSelectorManagedCursor =
		previousChatSelectorManagedCursor;
	sourcePlayer.messageZone.chatChannelSelectorPriorCursor =
		previousChatSelectorPriorCursor;
	command = previousCommand;
	auto& customDialogue = sourcePlayer.worldUI.worldTooltipDialogue.playerDialogue;
	const bool previousCustomChoiceActive = customDialogue.customChoiceActive;
	const bool previousDialogueInit = customDialogue.init;
	const bool previousDialogueActive = customDialogue.active;
	const bool previousDialogueDraw = customDialogue.draw;
	const real_t previousDialogueAlpha = customDialogue.alpha;
	const int sourcePlayerSlot = sourcePlayer.getPlayerNum();
	const bool previousPendingCustomChoice =
		customDialogueHasPendingChoiceForPlayer(sourcePlayerSlot);
	customDialogue.customChoiceActive = false;
	customDialogue.init = false;
	customDialogue.active = false;
	customDialogue.draw = false;
	customDialogue.alpha = 0.0;
	automatiaSetPendingCustomDialogueChoiceForTesting(sourcePlayerSlot, false);
	AutomatiaRuntimeGraph::Json neutralDialogueChoiceState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralDialogueChoiceState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralDialogueChoiceState, sourcePlayer, map, error));
	customDialogue.customChoiceActive = true;
	EXPECT(expectUncapturedDialogueRejected("active custom dialogue choice UI"));
	customDialogue.customChoiceActive = false;
	automatiaSetPendingCustomDialogueChoiceForTesting(sourcePlayerSlot, true);
	EXPECT(expectUncapturedDialogueRejected(
		"pending authoritative custom dialogue choice"));
	automatiaSetPendingCustomDialogueChoiceForTesting(sourcePlayerSlot, false);
	customDialogue.init = true;
	customDialogue.active = true;
	customDialogue.draw = true;
	customDialogue.alpha = 0.5;
	EXPECT(expectUncapturedDialogueRejected(
		"active single-display Player dialogue"));
	customDialogue.active = false;
	customDialogue.draw = true;
	customDialogue.alpha = 0.25;
	EXPECT(expectUncapturedDialogueRejected(
		"fading single-display Player dialogue"));
	customDialogue.init = false;
	customDialogue.draw = false;
	customDialogue.alpha = 0.0;
	auto& sharedDialogues =
		sourcePlayer.worldUI.worldTooltipDialogue.sharedDialogues;
	Uint32 sharedDialogueUid = std::numeric_limits<Uint32>::max();
	while (sharedDialogues.find(sharedDialogueUid) != sharedDialogues.end())
	{
		--sharedDialogueUid;
	}
	const bool insertedSharedDialogue =
		sharedDialogues.try_emplace(sharedDialogueUid, sourcePlayerSlot).second;
	EXPECT(insertedSharedDialogue);
	EXPECT(expectUncapturedDialogueRejected(
		"retained shared Player dialogue state"));
	if (insertedSharedDialogue)
	{
		sharedDialogues.erase(sharedDialogueUid);
	}
	automatiaSetPendingCustomDialogueChoiceForTesting(
		sourcePlayerSlot, previousPendingCustomChoice);
	customDialogue.customChoiceActive = previousCustomChoiceActive;
	customDialogue.init = previousDialogueInit;
	customDialogue.active = previousDialogueActive;
	customDialogue.draw = previousDialogueDraw;
	customDialogue.alpha = previousDialogueAlpha;
	auto& worldUI = sourcePlayer.worldUI;
	const auto previousTooltipView = worldUI.tooltipView;
	const auto previousTooltipsInRange = worldUI.tooltipsInRange;
	const int previousTooltipGimpDisplayTimer = worldUI.gimpDisplayTimer;
	const bool previousTooltipInView = worldUI.bTooltipInView;
	const Uint32 previousActiveTooltipUid = worldUI.uidForActiveTooltip;
	worldUI.tooltipView = Player::WorldUI_t::TOOLTIP_VIEW_FREE;
	worldUI.tooltipsInRange.clear();
	worldUI.gimpDisplayTimer = 0;
	worldUI.bTooltipInView = false;
	worldUI.uidForActiveTooltip = 0;
	AutomatiaRuntimeGraph::Json neutralWorldTooltipState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralWorldTooltipState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralWorldTooltipState, sourcePlayer, map, error));
	worldUI.tooltipView = Player::WorldUI_t::TOOLTIP_VIEW_LOCKED;
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralWorldTooltipState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralWorldTooltipState, sourcePlayer, map, error));
	worldUI.gimpDisplayTimer = 1;
	EXPECT(expectUncapturedWorldTooltipRejected("world-tooltip redisplay cooldown"));
	worldUI.gimpDisplayTimer = 0;
	worldUI.bTooltipInView = true;
	EXPECT(expectUncapturedWorldTooltipRejected(
		"active world-tooltip target and Use interaction mode"));
	worldUI.bTooltipInView = false;
	worldUI.uidForActiveTooltip = sourcePlayer.entity
		? sourcePlayer.entity->getUID() : 1;
	EXPECT(expectUncapturedWorldTooltipRejected(
		"active world-tooltip target and Use interaction mode"));
	worldUI.uidForActiveTooltip = 0;
	EXPECT(sourceWeapon != nullptr);
	if (sourceWeapon)
	{
		worldUI.tooltipsInRange.emplace_back(sourceWeapon, 1.0);
		EXPECT(expectUncapturedWorldTooltipRejected(
			"locked world-tooltip selection and cycle order"));
	}
	worldUI.tooltipView = previousTooltipView;
	worldUI.tooltipsInRange = previousTooltipsInRange;
	worldUI.gimpDisplayTimer = previousTooltipGimpDisplayTimer;
	worldUI.bTooltipInView = previousTooltipInView;
	worldUI.uidForActiveTooltip = previousActiveTooltipUid;
	const auto previousFaceMenuButtonHeld = sourcePlayer.hotbar.faceMenuButtonHeld;
	sourcePlayer.hotbar.faceMenuButtonHeld = Player::Hotbar_t::GROUP_NONE;
	AutomatiaRuntimeGraph::Json neutralHotbarState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralHotbarState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralHotbarState, sourcePlayer, map, error));
	auto expectUncapturedHotbarRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedHotbarState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedHotbarState, error)
			|| error.find("uncaptured Player hotbar state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player hotbar state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player hotbar state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player hotbar state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	sourcePlayer.hotbar.faceMenuButtonHeld = Player::Hotbar_t::GROUP_LEFT;
	EXPECT(expectUncapturedHotbarRejected("held left face-button group"));
	sourcePlayer.hotbar.faceMenuButtonHeld = Player::Hotbar_t::GROUP_MIDDLE;
	EXPECT(expectUncapturedHotbarRejected("held middle face-button group"));
	sourcePlayer.hotbar.faceMenuButtonHeld = Player::Hotbar_t::GROUP_RIGHT;
	EXPECT(expectUncapturedHotbarRejected("held right face-button group"));
	sourcePlayer.hotbar.faceMenuButtonHeld = previousFaceMenuButtonHeld;
	const bool previousPaperDollEnabled = sourcePlayer.paperDoll.enabled;
	sourcePlayer.paperDoll.enabled = true;
	AutomatiaRuntimeGraph::Json neutralPaperDollState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralPaperDollState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralPaperDollState, sourcePlayer, map, error));
	auto expectUncapturedPaperDollRejected = [&]() {
		AutomatiaRuntimeGraph::Json uncapturedPaperDollState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedPaperDollState, error)
			|| error.find("uncaptured Player PaperDoll state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject disabled uncaptured Player PaperDoll state: "
				<< error << "\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player PaperDoll state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject disabled uncaptured Player PaperDoll state: "
				<< error << "\n";
			return false;
		}
		return true;
	};
	sourcePlayer.paperDoll.enabled = false;
	EXPECT(expectUncapturedPaperDollRejected());
	sourcePlayer.paperDoll.enabled = previousPaperDollEnabled;
	const Uint32 previousDonationUid =
		sourcePlayer.mechanics.donationRevealedOnFloor;
	sourcePlayer.mechanics.donationRevealedOnFloor = 0;
	AutomatiaRuntimeGraph::Json neutralDonationUidState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralDonationUidState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralDonationUidState, sourcePlayer, map, error));
	sourcePlayer.mechanics.donationRevealedOnFloor = 1;
	EXPECT(expectUncapturedMechanicsRejected("donation reward UID reservation"));
	sourcePlayer.mechanics.donationRevealedOnFloor = previousDonationUid;
	const auto previousPendingDucks = sourcePlayer.mechanics.pendingDucks;
	sourcePlayer.mechanics.pendingDucks.clear();
	AutomatiaRuntimeGraph::Json neutralPendingDucksState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralPendingDucksState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralPendingDucksState, sourcePlayer, map, error));
	sourcePlayer.mechanics.pendingDucks.emplace_back(0, ticks + TICKS_PER_SECOND);
	EXPECT(expectUncapturedMechanicsRejected("pending hermit-duck world spawns"));
	sourcePlayer.mechanics.pendingDucks = previousPendingDucks;
	const auto previousDuckStreak = sourcePlayer.mechanics.ducksInARow;
	sourcePlayer.mechanics.ducksInARow.clear();
	AutomatiaRuntimeGraph::Json neutralDuckStreakState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralDuckStreakState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralDuckStreakState, sourcePlayer, map, error));
	sourcePlayer.mechanics.ducksInARow.emplace_back(0, 0);
	EXPECT(expectUncapturedMechanicsRejected("hermit-duck streak ownership"));
	sourcePlayer.mechanics.ducksInARow = previousDuckStreak;
	const int previousFishingCatchCount = sourcePlayer.mechanics.numFishingCaught;
	sourcePlayer.mechanics.numFishingCaught = 0;
	AutomatiaRuntimeGraph::Json neutralFishingCatchState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralFishingCatchState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralFishingCatchState, sourcePlayer, map, error));
	sourcePlayer.mechanics.numFishingCaught = 1;
	EXPECT(expectUncapturedMechanicsRejected("duck fishing catch count"));
	sourcePlayer.mechanics.numFishingCaught = previousFishingCatchCount;
	const auto previousFavoriteBooksProgress =
		sourcePlayer.mechanics.favoriteBooksAchievement;
	sourcePlayer.mechanics.favoriteBooksAchievement.clear();
	AutomatiaRuntimeGraph::Json neutralFavoriteBooksState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralFavoriteBooksState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralFavoriteBooksState, sourcePlayer, map, error));
	sourcePlayer.mechanics.favoriteBooksAchievement[spell_forcebolt.ID] = 0;
	AutomatiaRuntimeGraph::Json zeroFavoriteBooksProgress;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, zeroFavoriteBooksProgress, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		zeroFavoriteBooksProgress, sourcePlayer, map, error));
	sourcePlayer.mechanics.favoriteBooksAchievement[spell_forcebolt.ID] = 1;
	EXPECT(expectUncapturedMechanicsRejected(
		"favorite spellbook achievement progress"));
	sourcePlayer.mechanics.favoriteBooksAchievement = previousFavoriteBooksProgress;
	const auto previousRefusedTargets =
		sourcePlayer.mechanics.targetsRefuseCompel;
	sourcePlayer.mechanics.targetsRefuseCompel.clear();
	AutomatiaRuntimeGraph::Json neutralRefusedTargetsState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralRefusedTargetsState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralRefusedTargetsState, sourcePlayer, map, error));
	sourcePlayer.mechanics.targetsRefuseCompel.insert(1u);
	EXPECT(expectUncapturedMechanicsRejected("Command refusal target UID history"));
	sourcePlayer.mechanics.targetsRefuseCompel = previousRefusedTargets;
	const Uint32 previousCompelledTicks = ticks;
	const auto previousCompelledTargets =
		sourcePlayer.mechanics.targetsCompelled;
	ticks = 10000u;
	sourcePlayer.mechanics.targetsCompelled.clear();
	sourcePlayer.mechanics.targetsCompelled[42];
	AutomatiaRuntimeGraph::Json emptyCompelledTargetsState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, emptyCompelledTargetsState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		emptyCompelledTargetsState, sourcePlayer, map, error));
	sourcePlayer.mechanics.targetsCompelled[42][43] =
		ticks - static_cast<Uint32>(30 * TICKS_PER_SECOND);
	AutomatiaRuntimeGraph::Json expiredCompelledTargetsState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, expiredCompelledTargetsState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		expiredCompelledTargetsState, sourcePlayer, map, error));
	sourcePlayer.mechanics.targetsCompelled[42][43] = ticks - 1u;
	EXPECT(expectUncapturedMechanicsRejected(
		"active Command compelled target history"));
	ticks = 5u;
	sourcePlayer.mechanics.targetsCompelled[42][43] =
		std::numeric_limits<Uint32>::max() - 5u;
	EXPECT(expectUncapturedMechanicsRejected(
		"active Command compelled target history across tick wrap"));
	sourcePlayer.mechanics.targetsCompelled = previousCompelledTargets;
	ticks = previousCompelledTicks;
	sourcePlayer.mechanics.defendTicks = 1;
	EXPECT(expectUncapturedMechanicsRejected("shield perfect-block timing"));
	sourcePlayer.mechanics.defendTicks = 0;
	sourcePlayer.mechanics.fociHolyChargeTime = 1;
	EXPECT(expectUncapturedMechanicsRejected("holy foci pending charge"));
	sourcePlayer.mechanics.fociHolyChargeTime = 0;
	sourcePlayer.mechanics.fociDarkChargeTime = 1;
	EXPECT(expectUncapturedMechanicsRejected("dark foci pending charge"));
	sourcePlayer.mechanics.fociDarkChargeTime = 0;
	sourcePlayer.mechanics.lastFociHeldType = 1;
	EXPECT(expectUncapturedMechanicsRejected("last held foci type"));
	sourcePlayer.mechanics.lastFociHeldType = 0;
	// rollRngProc() leaves zero-valued map entries after successful rolls. They
	// behave like an absent counter, so only an active nonzero pity value rejects.
	sourcePlayer.mechanics.escalatingRngRolls[
		static_cast<int>(Player::PlayerMechanics_t::RngRollTypes::RNG_ROLL_GROWTH)] = 0;
	AutomatiaRuntimeGraph::Json zeroEscalatingCounterState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, zeroEscalatingCounterState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		zeroEscalatingCounterState, sourcePlayer, map, error));
	sourcePlayer.mechanics.escalatingRngRolls[
		static_cast<int>(Player::PlayerMechanics_t::RngRollTypes::RNG_ROLL_GROWTH)] = 1;
	EXPECT(expectUncapturedMechanicsRejected("general escalating RNG pity counter"));
	sourcePlayer.mechanics.escalatingRngRolls.clear();
	// itemDegradeRoll() also leaves zero-valued entries for untouched or reset
	// item types. Only a nonzero accumulated durability counter is unsupported.
	sourcePlayer.mechanics.itemDegradeRng[IRON_SWORD] = 0;
	AutomatiaRuntimeGraph::Json zeroItemDegradeCounterState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, zeroItemDegradeCounterState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		zeroItemDegradeCounterState, sourcePlayer, map, error));
	sourcePlayer.mechanics.itemDegradeRng[IRON_SWORD] = 1;
	EXPECT(expectUncapturedMechanicsRejected("item degradation counter"));
	sourcePlayer.mechanics.itemDegradeRng.clear();
	// Per-attacker training maps retain zero-valued entries from operator[] reads.
	// Nonzero entries suppress future blocking or stealth skill gains.
	sourcePlayer.mechanics.enemyRaisedBlockingAgainst[42] = 0;
	sourcePlayer.mechanics.enemyRaisedStealthAgainst[43] = 0;
	AutomatiaRuntimeGraph::Json zeroPerAttackerTrainingState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, zeroPerAttackerTrainingState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		zeroPerAttackerTrainingState, sourcePlayer, map, error));
	sourcePlayer.mechanics.enemyRaisedBlockingAgainst[42] = 1;
	EXPECT(expectUncapturedMechanicsRejected("per-attacker blocking training state"));
	sourcePlayer.mechanics.enemyRaisedBlockingAgainst[42] = 0;
	sourcePlayer.mechanics.enemyRaisedStealthAgainst[43] = 1;
	EXPECT(expectUncapturedMechanicsRejected("per-attacker stealth training state"));
	sourcePlayer.mechanics.enemyRaisedStealthAgainst[43] = 0;
	sourcePlayer.mechanics.enemyRaisedBlockingAgainst.clear();
	sourcePlayer.mechanics.enemyRaisedStealthAgainst.clear();
	const int previousEnsemblePlaying = sourcePlayer.mechanics.ensemblePlaying;
	sourcePlayer.mechanics.ensemblePlaying = EFF_ENSEMBLE_DRUM;
	EXPECT(expectUncapturedMechanicsRejected("active ensemble instrument"));
	sourcePlayer.mechanics.ensemblePlaying = previousEnsemblePlaying;
	const bool previousEnsembleRequireRecast =
		sourcePlayer.mechanics.ensembleRequireRecast;
	sourcePlayer.mechanics.ensembleRequireRecast = true;
	EXPECT(expectUncapturedMechanicsRejected("ensemble instrument recast state"));
	sourcePlayer.mechanics.ensembleRequireRecast = previousEnsembleRequireRecast;
	const bool previousEnsembleTakenInitialMP =
		sourcePlayer.mechanics.ensembleTakenInitialMP;
	sourcePlayer.mechanics.ensembleTakenInitialMP = true;
	EXPECT(expectUncapturedMechanicsRejected(
		"ensemble instrument initial mana payment"));
	sourcePlayer.mechanics.ensembleTakenInitialMP = previousEnsembleTakenInitialMP;
	const Uint32 previousEnsembleDataUpdate =
		sourcePlayer.mechanics.ensembleDataUpdate;
	const Uint32 neutralEnsembleSlot =
		(static_cast<Uint32>(sourcePlayer.getPlayerNum() + 1) & 0x7Fu);
	sourcePlayer.mechanics.ensembleDataUpdate = neutralEnsembleSlot;
	AutomatiaRuntimeGraph::Json neutralEnsembleUpdateState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralEnsembleUpdateState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralEnsembleUpdateState, sourcePlayer, map, error));
	sourcePlayer.mechanics.ensembleDataUpdate = neutralEnsembleSlot | (1u << 8);
	EXPECT(expectUncapturedMechanicsRejected(
		"active ensemble music update payload"));
	sourcePlayer.mechanics.ensembleDataUpdate = previousEnsembleDataUpdate;
	const int previousGremlinBreakableCounter =
		sourcePlayer.mechanics.gremlinBreakableCounter;
	sourcePlayer.mechanics.gremlinBreakableCounter = 0;
	AutomatiaRuntimeGraph::Json neutralGremlinBreakableState;
	error.clear();
	EXPECT(AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, neutralGremlinBreakableState, error));
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		neutralGremlinBreakableState, sourcePlayer, map, error));
	sourcePlayer.mechanics.gremlinBreakableCounter = 1;
	EXPECT(expectUncapturedMechanicsRejected(
		"Gremlin breakable progress counter"));
	sourcePlayer.mechanics.gremlinBreakableCounter =
		previousGremlinBreakableCounter;
	auto expectUncapturedGhostRejected = [&](const char* field) {
		AutomatiaRuntimeGraph::Json uncapturedGhostState;
		error.clear();
		if (AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, map, uncapturedGhostState, error)
			|| error.find("uncaptured Player ghost state") == std::string::npos)
		{
			std::cerr << "HUD capture did not reject uncaptured Player ghost state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			state, sourcePlayer, map, error)
			|| error.find("uncaptured Player ghost state") == std::string::npos)
		{
			std::cerr << "HUD validation did not reject uncaptured Player ghost state: "
				<< field << " (" << error << ")\n";
			return false;
		}
		return true;
	};
	sourcePlayer.ghost.cooldownPush = 1;
	EXPECT(expectUncapturedGhostRejected("ghost push cooldown"));
	sourcePlayer.ghost.cooldownPush = 0;
	sourcePlayer.ghost.spawnX = 12;
	EXPECT(expectUncapturedGhostRejected("ghost spawn X"));
	sourcePlayer.ghost.spawnX = -1;
	sourcePlayer.ghost.my = sourceWeapon;
	EXPECT(expectUncapturedGhostRejected("ghost Entity reference"));
	sourcePlayer.ghost.my = nullptr;
	sourcePlayer.hud.bowIsBeingDrawn = true;
	AutomatiaRuntimeGraph::Json transientBowState;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, transientBowState, error));
	EXPECT(error.find("transient bow draw/fire") != std::string::npos);
	sourcePlayer.hud.bowIsBeingDrawn = false;

	sourcePlayer.hud.magicLeftHand = sourceWeapon;
	AutomatiaRuntimeGraph::Json omittedMagicAlias;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, omittedMagicAlias, error));
	EXPECT(error.find("Player::HUD aliases disagree") != std::string::npos);
	sourcePlayer.hud.magicLeftHand = nullptr;

	const Uint32 allocatorBeforeCompanion = entity_uids;
	Entity* const shieldCallback = new Entity(-1, 1, &fixture.entities, nullptr);
	if (!shieldCallback || !shieldCallback->mynode)
	{
		std::cerr << "HUD DTO fixture could not register a companion callback\n";
		return false;
	}
	shieldCallback->mynode->deconstructor = &EntityDelete::destroy;
	shieldCallback->behavior = &actHudShield;
	shieldCallback->skill[2] = 0;
	AutomatiaRuntimeGraph::Json omittedCompanion;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, omittedCompanion, error));
	EXPECT(error.find("HUD callback companion shield has no registered Player slot owner")
		!= std::string::npos);
	list_RemoveNode(shieldCallback->mynode);
	entity_uids = allocatorBeforeCompanion;

	auto requireRejected = [&](const char* label,
		const AutomatiaRuntimeGraph::Json& malformed) {
		error.clear();
		if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
			malformed, sourcePlayer, map, error) || error.empty())
		{
			std::cerr << "Malformed HUD DTO was not rejected: " << label << '\n';
			return false;
		}
		return true;
	};
	auto wrongSlot = state;
	wrongSlot["player_slot"] = 1;
	if (!requireRejected("wrong Player slot", wrongSlot)) return false;
	auto missingArm = state;
	missingArm["arm_uid"] = 0U;
	if (!requireRejected("missing related arm", missingArm)) return false;
	auto missingWeapon = state;
	missingWeapon["weapon_uid"] = std::numeric_limits<std::uint32_t>::max();
	if (!requireRejected("missing related weapon", missingWeapon)) return false;
	auto legacyState = state;
	legacyState["schema_version"] = 2;
	legacyState.erase("flail_animation");
	legacyState.erase("bolas_animation");
	if (!requireRejected("legacy callback DTO without flail state", legacyState))
	{
		return false;
	}
	auto wrongVersion = state;
	wrongVersion["schema_version"] = 6;
	if (!requireRejected("unknown DTO version", wrongVersion)) return false;
	auto outOfBoundsGhostStartRoom = state;
	outOfBoundsGhostStartRoom["ghost_start_room_x"] = map.width;
	if (!requireRejected("out-of-bounds Ghost_t start-room X",
		outOfBoundsGhostStartRoom)) return false;
	auto partialGhostStartRoom = state;
	partialGhostStartRoom["ghost_start_room_x"] = -1;
	if (!requireRejected("partially initialized Ghost_t start-room coordinates",
		partialGhostStartRoom)) return false;
	auto missingGhostStartRoom = state;
	missingGhostStartRoom.erase("ghost_start_room_y");
	if (!requireRejected("missing Ghost_t start-room coordinate",
		missingGhostStartRoom)) return false;
	auto nonFiniteFlail = state;
	nonFiniteFlail["flail_animation"]["roll_spin"] = std::numeric_limits<double>::quiet_NaN();
	if (!requireRejected("non-finite flail animation", nonFiniteFlail))
	{
		return false;
	}
	auto invalidFlailSpinState = state;
	invalidFlailSpinState["flail_animation"]["spin_state"] = 3;
	if (!requireRejected("invalid flail spin transition", invalidFlailSpinState))
	{
		return false;
	}
	auto invalidBolasScale = state;
	invalidBolasScale["bolas_animation"]["spin_scale"] = 1.5;
	if (!requireRejected("out-of-range bolas spin scale", invalidBolasScale)) return false;
	auto nonFiniteBolasYaw = state;
	nonFiniteBolasYaw["bolas_animation"]["spin_yaw"] =
		std::numeric_limits<double>::quiet_NaN();
	if (!requireRejected("non-finite bolas spin yaw", nonFiniteBolasYaw)) return false;
	auto missingBolasField = state;
	missingBolasField["bolas_animation"].erase("spin_yaw");
	if (!requireRejected("incomplete bolas animation", missingBolasField)) return false;
	auto missingBolasObject = state;
	missingBolasObject.erase("bolas_animation");
	missingBolasObject["bolas_animation_unavailable"] = true;
	error = "stale callback validation message";
	if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		missingBolasObject, sourcePlayer, map, error)
		|| error != "HUD callback state is missing bolas animation state")
	{
		std::cerr << "Missing bolas state did not report its specific validation error\n";
		return false;
	}
	auto missingFlailField = state;
	missingFlailField["flail_animation"].erase("needs_init");
	if (!requireRejected("incomplete flail animation", missingFlailField))
	{
		return false;
	}
	auto missingFlailObject = state;
	missingFlailObject.erase("flail_animation");
	missingFlailObject["flail_animation_unavailable"] = true;
	error = "stale callback validation message";
	if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		missingFlailObject, sourcePlayer, map, error)
		|| error != "HUD callback state is missing flail animation state")
	{
		std::cerr << "Missing flail state did not report its specific validation error\n";
		return false;
	}
	auto unknownField = state;
	unknownField["raw_pointer"] = "not-serialized";
	if (!requireRejected("unknown or process-local field", unknownField)) return false;
	auto invalidTimer = state;
	invalidTimer["bow_gimp_timer"] = -1;
	if (!requireRejected("negative timer", invalidTimer)) return false;
	auto nonFiniteCamera = state;
	nonFiniteCamera["camera_shakex"] = std::numeric_limits<double>::quiet_NaN();
	if (!requireRejected("non-finite camera state", nonFiniteCamera)) return false;
	Player resetHudPlayer(1, false, Player::DetachedCandidateTag{});
	resetHudPlayer.hud.bolasAnimation.spinScale = static_cast<real_t>(0.9);
	resetHudPlayer.hud.bolasAnimation.spinYaw = static_cast<real_t>(-8.0);
	resetHudPlayer.hud.reset();
	EXPECT(resetHudPlayer.hud.bolasAnimation.spinScale == static_cast<real_t>(0.0));
	EXPECT(resetHudPlayer.hud.bolasAnimation.spinYaw == static_cast<real_t>(0.0));
	Player wrongPlayerSlot(1, false, Player::DetachedCandidateTag{});
	error.clear();
	if (AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		state, wrongPlayerSlot, map, error) || error.empty())
	{
		std::cerr << "HUD DTO accepted a mismatched Player slot identity\n";
		return false;
	}
	auto wrongCallback = state;
	sourceWeapon->behavior = &actHudArm;
	if (!requireRejected("incorrect callback identity", wrongCallback)) return false;
	sourceWeapon->behavior = &actHudWeapon;
	auto brokenPair = state;
	sourceArm->parent = 0;
	if (!requireRejected("broken reciprocal parent UID", brokenPair)) return false;
	sourceArm->parent = expectedWeaponUid;
	auto wrongOwnerSlot = state;
	sourceArm->skill[11] = 1;
	if (!requireRejected("conflicting Player-slot ownership", wrongOwnerSlot)) return false;
	sourceArm->skill[11] = 0;
	auto duplicateRegistryOwner = state;
	map.entities_map[expectedWeaponUid] = sourceArm->mynode;
	if (!requireRejected("duplicate or conflicting UID ownership",
		duplicateRegistryOwner)) return false;
	map.entities_map[expectedWeaponUid] = sourceWeapon->mynode;

	const Uint32 nextUidBeforeCandidate = entity_uids;
	sourcePlayer.hud.weapon = nullptr;
	sourcePlayer.hud.arm = nullptr;
	list_RemoveNode(sourceWeapon->mynode);
	list_RemoveNode(sourceArm->mynode);
	EXPECT(map.entities_map.empty());
	entity_uids = nextUidBeforeCandidate - 2;
	if (!makePair(candidateWeapon, candidateArm))
	{
		std::cerr << "HUD candidate fixture could not recreate the serialized UIDs\n";
		return false;
	}
	EXPECT(candidateWeapon->getUID() == expectedWeaponUid);
	EXPECT(candidateArm->getUID() == expectedArmUid);
	Player candidatePlayer(0, false, Player::DetachedCandidateTag{});
	cameravars_t stagedCamera{};
	stagedCamera.shakex = static_cast<real_t>(8.0);
	stagedCamera.shakex2 = static_cast<real_t>(9.0);
	stagedCamera.shakey = 10;
	stagedCamera.shakey2 = 11;
	const real_t activeCameraX = cameravars[0].shakex;
	if (!AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		candidatePlayer, state, map, stagedCamera, error))
	{
		std::cerr << "Candidate HUD DTO restore failed: " << error << '\n';
		return false;
	}
	EXPECT(candidatePlayer.hud.weapon == candidateWeapon);
	EXPECT(candidatePlayer.hud.arm == candidateArm);
	EXPECT(candidatePlayer.hud.weaponSwitch);
	EXPECT(!candidatePlayer.hud.shieldSwitch);
	EXPECT(candidatePlayer.hud.throwGimpTimer == 4);
	EXPECT(candidatePlayer.hud.pickaxeGimpTimer == 5);
	EXPECT(candidatePlayer.hud.swapWeaponGimpTimer == 6);
	EXPECT(candidatePlayer.hud.bowGimpTimer == 7);
	EXPECT(candidatePlayer.hud.bowStartDrawingTick == 123);
	EXPECT(candidatePlayer.hud.bowDrawBaseTicks == 44);
	EXPECT(candidatePlayer.hud.flailAnimation.pitch == sourceFlailAnimation.pitch);
	EXPECT(candidatePlayer.hud.flailAnimation.roll == sourceFlailAnimation.roll);
	EXPECT(candidatePlayer.hud.flailAnimation.yaw == sourceFlailAnimation.yaw);
	EXPECT(candidatePlayer.hud.flailAnimation.spin == sourceFlailAnimation.spin);
	EXPECT(candidatePlayer.hud.flailAnimation.spin2 == sourceFlailAnimation.spin2);
	EXPECT(candidatePlayer.hud.flailAnimation.bounce == sourceFlailAnimation.bounce);
	EXPECT(candidatePlayer.hud.flailAnimation.rollSpin == sourceFlailAnimation.rollSpin);
	EXPECT(candidatePlayer.hud.flailAnimation.prevYaw == sourceFlailAnimation.prevYaw);
	EXPECT(candidatePlayer.hud.flailAnimation.spinState == sourceFlailAnimation.spinState);
	EXPECT(candidatePlayer.hud.flailAnimation.needsInit == sourceFlailAnimation.needsInit);
	EXPECT(candidatePlayer.hud.bolasAnimation.spinScale == sourcePlayer.hud.bolasAnimation.spinScale);
	EXPECT(candidatePlayer.hud.bolasAnimation.spinYaw == sourcePlayer.hud.bolasAnimation.spinYaw);
	EXPECT(candidatePlayer.ghost.startRoomX == sourcePlayer.ghost.startRoomX);
	EXPECT(candidatePlayer.ghost.startRoomY == sourcePlayer.ghost.startRoomY);
	EXPECT(stagedCamera.shakex == static_cast<real_t>(1.25));
	EXPECT(stagedCamera.shakex2 == static_cast<real_t>(-2.5));
	EXPECT(stagedCamera.shakey == 3);
	EXPECT(stagedCamera.shakey2 == -4);
	EXPECT(cameravars[0].shakex == activeCameraX);

	Player uncapturedMagicCandidate(0, false, Player::DetachedCandidateTag{});
	uncapturedMagicCandidate.magic.equipSpell(&spell_forcebolt);
	cameravars_t uncapturedMagicCamera{};
	uncapturedMagicCamera.shakex = static_cast<real_t>(27.0);
	if (AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		uncapturedMagicCandidate, state, map, uncapturedMagicCamera, error))
	{
		std::cerr << "Candidate HUD restore accepted uncaptured Player Magic state\n";
		return false;
	}
	EXPECT(error.find("candidate HUD restore refuses uncaptured Player Magic state")
		!= std::string::npos);
	EXPECT(uncapturedMagicCandidate.hud.weapon == nullptr);
	EXPECT(uncapturedMagicCamera.shakex == static_cast<real_t>(27.0));

	Player uncapturedGhostCandidate(0, false, Player::DetachedCandidateTag{});
	uncapturedGhostCandidate.ghost.my = candidateWeapon;
	cameravars_t uncapturedGhostCamera{};
	uncapturedGhostCamera.shakex = static_cast<real_t>(28.0);
	if (AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		uncapturedGhostCandidate, state, map, uncapturedGhostCamera, error))
	{
		std::cerr << "Candidate HUD restore accepted uncaptured Player ghost state\n";
		return false;
	}
	EXPECT(error.find("candidate HUD restore refuses uncaptured Player ghost state")
		!= std::string::npos);
	EXPECT(uncapturedGhostCandidate.hud.weapon == nullptr);
	EXPECT(uncapturedGhostCamera.shakex == static_cast<real_t>(28.0));

	Player unsupportedCandidate(0, false, Player::DetachedCandidateTag{});
	unsupportedCandidate.hud.magicRangefinder = candidateWeapon;
	unsupportedCandidate.hud.throwGimpTimer = 93;
	cameravars_t unsupportedCamera{};
	unsupportedCamera.shakex = static_cast<real_t>(41.0);
	if (AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		unsupportedCandidate, state, map, unsupportedCamera, error))
	{
		std::cerr << "Candidate HUD restore accepted an unrepresented companion alias\n";
		return false;
	}
	EXPECT(unsupportedCandidate.hud.magicRangefinder == candidateWeapon);
	EXPECT(unsupportedCandidate.hud.throwGimpTimer == 93);
	EXPECT(unsupportedCamera.shakex == static_cast<real_t>(41.0));

	Player conflictingCandidate(0, false, Player::DetachedCandidateTag{});
	conflictingCandidate.hud.weapon = candidateArm;
	conflictingCandidate.hud.throwGimpTimer = 92;
	cameravars_t conflictingCamera{};
	conflictingCamera.shakex = static_cast<real_t>(31.0);
	if (AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		conflictingCandidate, state, map, conflictingCamera, error))
	{
		std::cerr << "Candidate restore accepted conflicting pre-bound HUD aliases\n";
		return false;
	}
	EXPECT(conflictingCandidate.hud.weapon == candidateArm);
	EXPECT(conflictingCandidate.hud.arm == nullptr);
	EXPECT(conflictingCandidate.hud.throwGimpTimer == 92);
	EXPECT(conflictingCamera.shakex == static_cast<real_t>(31.0));

	Player failedCandidate(0, false, Player::DetachedCandidateTag{});
	failedCandidate.hud.throwGimpTimer = 91;
	cameravars_t unchangedCamera{};
	unchangedCamera.shakex = static_cast<real_t>(23.0);
	unchangedCamera.shakex2 = static_cast<real_t>(24.0);
	unchangedCamera.shakey = 25;
	unchangedCamera.shakey2 = 26;
	auto danglingArm = state;
	danglingArm["arm_uid"] = std::numeric_limits<std::uint32_t>::max();
	if (AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		failedCandidate, danglingArm, map, unchangedCamera, error))
	{
		std::cerr << "Candidate restore accepted a dangling HUD arm UID\n";
		return false;
	}
	EXPECT(failedCandidate.hud.weapon == nullptr);
	EXPECT(failedCandidate.hud.arm == nullptr);
	EXPECT(failedCandidate.hud.throwGimpTimer == 91);
	EXPECT(unchangedCamera.shakex == static_cast<real_t>(23.0));
	EXPECT(unchangedCamera.shakex2 == static_cast<real_t>(24.0));
	EXPECT(unchangedCamera.shakey == 25);
	EXPECT(unchangedCamera.shakey2 == 26);

	// Exercise the initialized local-player roster, not only the weapon/arm pair.
	// These callback-owned objects are runtime Entities with parent-UID ownership,
	// while Player::HUD keeps non-owning aliases to three of the companions.
	candidatePlayer.hud.weapon = nullptr;
	candidatePlayer.hud.arm = nullptr;
	list_RemoveNode(candidateWeapon->mynode);
	list_RemoveNode(candidateArm->mynode);
	EXPECT(map.entities_map.empty());
	const Uint32 rosterUidStart = entity_uids;
	entity_uids = rosterUidStart - 2;

	struct HudRoster
	{
		Entity* player = nullptr;
		Entity* weapon = nullptr;
		Entity* arm = nullptr;
		Entity* leftHand = nullptr;
		Entity* rightHand = nullptr;
		Entity* rangefinder = nullptr;
		Entity* shield = nullptr;
		Entity* additional = nullptr;
		Entity* arrowModel = nullptr;
		Entity* additional2 = nullptr;
	};
	const auto makeRoster = [&](HudRoster& roster) {
		const auto makeEntity = [&](const int sprite, auto behavior,
			const bool playerSlotUsesSkill11) -> Entity* {
			auto* const entity = new (std::nothrow) Entity(
				sprite, 1, &fixture.entities, nullptr);
			if (!entity || !entity->mynode) return nullptr;
			entity->mynode->deconstructor = &EntityDelete::destroy;
			entity->behavior = behavior;
			if (playerSlotUsesSkill11) entity->skill[11] = 0;
			else entity->skill[2] = 0;
			return entity;
		};
		roster.player = makeEntity(0, &actPlayer, false);
		if (!roster.player) return false;
		roster.weapon = makeEntity(315, &actHudWeapon, true);
		roster.arm = makeEntity(109, &actHudArm, true);
		roster.leftHand = makeEntity(0, &actLeftHandMagic, false);
		roster.rightHand = makeEntity(0, &actRightHandMagic, false);
		roster.rangefinder = makeEntity(0, &actMagicRangefinder, false);
		roster.shield = makeEntity(0, &actHudShield, false);
		roster.additional = makeEntity(0, &actHudAdditional, false);
		roster.arrowModel = makeEntity(0, &actHudArrowModel, false);
		roster.additional2 = makeEntity(0, &actHudAdditional2, false);
		if (!roster.weapon || !roster.arm || !roster.leftHand
			|| !roster.rightHand || !roster.rangefinder || !roster.shield
			|| !roster.additional || !roster.arrowModel || !roster.additional2)
		{
			return false;
		}
		roster.weapon->parent = roster.arm->getUID();
		roster.arm->parent = roster.weapon->getUID();
		// Production binds these companions by callback behavior plus skill[2]
		// Player slot. They are not Entity-parented to the Player root.
		return true;
	};
	const auto destroyRoster = [](HudRoster& roster) {
		for (Entity** entity : {&roster.additional2, &roster.arrowModel,
			&roster.additional, &roster.shield, &roster.rangefinder,
			&roster.rightHand, &roster.leftHand, &roster.arm,
			&roster.weapon, &roster.player})
		{
			if (*entity && (*entity)->mynode)
			{
				list_RemoveNode((*entity)->mynode);
			}
			*entity = nullptr;
		}
	};
	HudRoster sourceRoster;
	if (!makeRoster(sourceRoster)
		|| !sourcePlayer.attachDetachedCandidateEntity(sourceRoster.player))
	{
		std::cerr << "Could not construct a registered full HUD callback roster\n";
		return false;
	}
	sourcePlayer.hud.weapon = sourceRoster.weapon;
	sourcePlayer.hud.arm = sourceRoster.arm;
	sourcePlayer.hud.magicLeftHand = sourceRoster.leftHand;
	sourcePlayer.hud.magicRightHand = sourceRoster.rightHand;
	sourcePlayer.hud.magicRangefinder = sourceRoster.rangefinder;
	AutomatiaRuntimeGraph::Json fullRosterState;
	if (!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, fullRosterState, error))
	{
		std::cerr << "Full HUD callback roster capture failed: " << error << '\n';
		return false;
	}
	for (const char* role : {"weapon", "arm", "magic_left_hand",
		"magic_right_hand", "magic_rangefinder", "shield", "additional",
		"arrow_model", "additional2"})
	{
		EXPECT(fullRosterState["entity_uids"][role].get<std::uint32_t>() != 0);
	}
	EXPECT(AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		fullRosterState, sourcePlayer, map, error));
	auto missingShieldRole = fullRosterState;
	missingShieldRole["entity_uids"]["shield"] = 0U;
	EXPECT(!AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		missingShieldRole, sourcePlayer, map, error));
	EXPECT(error.find("role UID conflicts") != std::string::npos);
	auto missingAdditionalRole = fullRosterState;
	missingAdditionalRole["entity_uids"].erase("additional2");
	EXPECT(!AutomatiaRuntimeGraph::validatePlayerHudCallbackState(
		missingAdditionalRole, sourcePlayer, map, error));
	sourceRoster.shield->parent = sourceRoster.player->getUID();
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, transientBowState, error));
	EXPECT(error.find("Player-slot binding without an Entity parent UID")
		!= std::string::npos);
	sourceRoster.shield->parent = 0;
	sourceRoster.arrowModel->behavior = &actHudAdditional;
	EXPECT(!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, map, transientBowState, error));
	EXPECT(error.find("duplicate or invalid ownership") != std::string::npos
		|| error.find("incomplete at role") != std::string::npos);
	sourceRoster.arrowModel->behavior = &actHudArrowModel;

	const Uint32 fullRosterAllocator = entity_uids;
	sourcePlayer.entity = nullptr;
	sourcePlayer.hud.weapon = nullptr;
	sourcePlayer.hud.arm = nullptr;
	sourcePlayer.hud.magicLeftHand = nullptr;
	sourcePlayer.hud.magicRightHand = nullptr;
	sourcePlayer.hud.magicRangefinder = nullptr;
	destroyRoster(sourceRoster);
	EXPECT(map.entities_map.empty());
	entity_uids = fullRosterAllocator - 10;
	HudRoster candidateRoster;
	if (!makeRoster(candidateRoster))
	{
		std::cerr << "Could not reconstruct the candidate HUD callback roster\n";
		return false;
	}
	Player fullRosterCandidate(0, false, Player::DetachedCandidateTag{});
	EXPECT(fullRosterCandidate.attachDetachedCandidateEntity(candidateRoster.player));
	EXPECT(fullRosterCandidate.hud.weapon == nullptr);
	EXPECT(fullRosterCandidate.hud.magicLeftHand == nullptr);
	cameravars_t fullRosterCamera{};
	if (!AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		fullRosterCandidate, fullRosterState, map, fullRosterCamera, error))
	{
		std::cerr << "Full HUD candidate roster rebind failed: " << error << '\n';
		return false;
	}
	EXPECT(fullRosterCandidate.hud.weapon == candidateRoster.weapon);
	EXPECT(fullRosterCandidate.hud.arm == candidateRoster.arm);
	EXPECT(fullRosterCandidate.hud.magicLeftHand == candidateRoster.leftHand);
	EXPECT(fullRosterCandidate.hud.magicRightHand == candidateRoster.rightHand);
	EXPECT(fullRosterCandidate.hud.magicRangefinder == candidateRoster.rangefinder);
	EXPECT(fullRosterCandidate.entity == candidateRoster.player);
	destroyRoster(candidateRoster);
	fullRosterCandidate.entity = nullptr;
	EXPECT(map.entities_map.empty());
	return true;
}

bool testPreparedLogicalReplaySnapshot()
{
	int localFailures = 0;
	auto expect = [&](const bool condition, const char* expression, const int line) {
		if (!condition)
		{
			std::cerr << "FAILED at line " << line << ": " << expression << '\n';
			++localFailures;
		}
	};
#define EXPECT_PREPARED_INPUT(value) expect((value), #value, __LINE__)
	Input input;
	input.player = 0;
	input.bind("Attack", "");
	input.bind("Defend", "");
	std::vector<Input::replay_action_state_t> baseline{
		{"Attack", 0.125f, false, false, 0},
		{"Defend", -0.25f, true, false, 17}
	};
	std::vector<Input::replay_action_state_t> restored{
		{"Attack", 0.75f, true, true, 23},
		{"Defend", -0.5f, false, true, 9}
	};
	std::string error;
	EXPECT_PREPARED_INPUT(input.applyReplaySnapshot(baseline, false, error));
	input.setSemanticInput("Attack", 0.33f, true);
	Input::PreparedReplaySnapshot prepared;
	EXPECT_PREPARED_INPUT(input.prepareReplaySnapshot(
		restored, true, prepared, error));
	EXPECT_PREPARED_INPUT(prepared.readyForPublication());
	const auto& stagedAttack = input.getBindings().at("Attack");
	const auto& stagedDefend = input.getBindings().at("Defend");
	EXPECT_PREPARED_INPUT(stagedAttack.analog == baseline[0].analog
		&& stagedAttack.binary == baseline[0].binary
		&& stagedAttack.consumed == baseline[0].consumed
		&& stagedAttack.heldTicks == baseline[0].heldTicks);
	EXPECT_PREPARED_INPUT(stagedDefend.analog == baseline[1].analog
		&& stagedDefend.binary == baseline[1].binary
		&& stagedDefend.consumed == baseline[1].consumed
		&& stagedDefend.heldTicks == baseline[1].heldTicks);
	EXPECT_PREPARED_INPUT(!input.isDisabled());

	Input::PreparedReplaySnapshot movedPrepared(std::move(prepared));
	EXPECT_PREPARED_INPUT(!prepared.readyForPublication());
	EXPECT_PREPARED_INPUT(movedPrepared.readyForPublication());
	EXPECT_PREPARED_INPUT(movedPrepared.publish());
	const auto& publishedAttack = input.getBindings().at("Attack");
	const auto& publishedDefend = input.getBindings().at("Defend");
	EXPECT_PREPARED_INPUT(publishedAttack.analog == restored[0].analog
		&& publishedAttack.binary == restored[0].binary
		&& publishedAttack.consumed == restored[0].consumed
		&& publishedAttack.heldTicks == restored[0].heldTicks);
	EXPECT_PREPARED_INPUT(publishedDefend.analog == restored[1].analog
		&& publishedDefend.binary == restored[1].binary
		&& publishedDefend.consumed == restored[1].consumed
		&& publishedDefend.heldTicks == restored[1].heldTicks);
	EXPECT_PREPARED_INPUT(input.isDisabled());
	EXPECT_PREPARED_INPUT(!movedPrepared.readyForPublication());
	input.update();
	EXPECT_PREPARED_INPUT(input.getBindings().at("Attack").analog == 0.f
		&& !input.getBindings().at("Attack").binary);

	EXPECT_PREPARED_INPUT(input.applyReplaySnapshot(baseline, false, error));
	input.setSemanticInput("Attack", 0.33f, true);
	Input::PreparedReplaySnapshot publishAfterInputUpdate;
	EXPECT_PREPARED_INPUT(input.prepareReplaySnapshot(
		restored, true, publishAfterInputUpdate, error));
	input.update();
	EXPECT_PREPARED_INPUT(input.getBindings().at("Attack").analog == 0.33f
		&& input.getBindings().at("Attack").binary);
	EXPECT_PREPARED_INPUT(publishAfterInputUpdate.publish());
	EXPECT_PREPARED_INPUT(input.getBindings().at("Attack").analog == restored[0].analog
		&& input.getBindings().at("Attack").binary == restored[0].binary
		&& input.getBindings().at("Attack").consumed == restored[0].consumed
		&& input.getBindings().at("Attack").heldTicks == restored[0].heldTicks);
	EXPECT_PREPARED_INPUT(input.isDisabled());

	EXPECT_PREPARED_INPUT(input.applyReplaySnapshot(baseline, false, error));
	input.setSemanticInput("Attack", 0.33f, true);
	Input::PreparedReplaySnapshot invalidated;
	EXPECT_PREPARED_INPUT(input.prepareReplaySnapshot(
		restored, true, invalidated, error));
	input.bind("New action after prepare", "");
	EXPECT_PREPARED_INPUT(!invalidated.readyForPublication());
	EXPECT_PREPARED_INPUT(!invalidated.publish());
	EXPECT_PREPARED_INPUT(!input.isDisabled()
		&& input.getBindings().at("Attack").analog == baseline[0].analog
		&& input.getBindings().at("Attack").binary == baseline[0].binary);
	input.update();
	EXPECT_PREPARED_INPUT(input.getBindings().at("Attack").analog == 0.33f
		&& input.getBindings().at("Attack").binary);
#undef EXPECT_PREPARED_INPUT
	return localFailures == 0;
}

bool testProductionSdlKeyboardDispatchBoundary()
{
	constexpr Uint32 requiredSubsystems = SDL_INIT_EVENTS | SDL_INIT_TIMER;
	const Uint32 missingSubsystems = requiredSubsystems & ~SDL_WasInit(requiredSubsystems);
	if (missingSubsystems != 0 && SDL_InitSubSystem(missingSubsystems) != 0)
	{
		std::cerr << "SDL keyboard event regression could not initialize event/timer services: "
			<< SDL_GetError() << '\n';
		return false;
	}
	struct SdlSubsystemRestore
	{
		Uint32 initializedHere = 0;
		~SdlSubsystemRestore() { if (initializedHere) SDL_QuitSubSystem(initializedHere); }
	} restore{missingSubsystems};

	constexpr SDL_Keycode key = SDLK_w;
	const bool hadInputKey = Input::keys.count(key) != 0;
	const bool oldInputKey = hadInputKey ? Input::keys.at(key) : false;
	const bool hadKeyStatus = keystatus.count(key) != 0;
	const bool oldKeyStatus = hadKeyStatus ? keystatus.at(key) : false;
	const std::string oldLastInput = Input::lastInputOfAnyKind;
	int localFailures = 0;
	auto expect = [&](const bool condition, const char* expression, const int line) {
		if (!condition)
		{
			std::cerr << "FAILED at line " << line << ": " << expression << '\n';
			++localFailures;
		}
	};
#define EXPECT_SDL_KEY(value) expect((value), #value, __LINE__)
	constexpr Uint32 testWindowId = 0xA0171000U;
	auto dispatchQueued = [&](const Uint32 type) {
		SDL_Event event{};
		event.type = type;
		event.key.type = type;
		event.key.windowID = testWindowId;
		event.key.state = type == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
		event.key.repeat = 0;
		event.key.keysym.sym = key;
		event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
		const int pushResult = SDL_PushEvent(&event);
		if (pushResult != 1)
		{
			std::cerr << "SDL keyboard test event push failed (result=" << pushResult
				<< ", error=" << SDL_GetError() << ")\n";
			return false;
		}
		SDL_Event polled{};
		const int retrieved = SDL_PeepEvents(&polled, 1, SDL_GETEVENT, type, type);
		if (retrieved != 1)
		{
			std::cerr << "SDL keyboard test event was not available through SDL_PeepEvents (result="
				<< retrieved << ", error=" << SDL_GetError() << ")\n";
			return false;
		}
		if (polled.type == type && polled.key.windowID == testWindowId
			&& polled.key.keysym.sym == key)
		{
			return AutomatiaUI::dispatchKeyboardInputEvent(
				polled.key.keysym.sym, type == SDL_KEYDOWN,
				polled.key.windowID, polled.key.padding2, polled.key.padding3);
		}
		std::cerr << "SDL keyboard queue returned a different event (type=" << polled.type
			<< ", window=" << polled.key.windowID << ", key="
			<< polled.key.keysym.sym << ")\n";
		return false;
	};
	EXPECT_SDL_KEY(dispatchQueued(SDL_KEYDOWN));
	EXPECT_SDL_KEY(Input::keys[key] && keystatus[key]);
	const char* const keyName = SDL_GetKeyName(key);
	EXPECT_SDL_KEY(Input::lastInputOfAnyKind == (keyName ? keyName : ""));
	EXPECT_SDL_KEY(dispatchQueued(SDL_KEYUP));
	EXPECT_SDL_KEY(!Input::keys[key] && !keystatus[key]);

	// Keep this test isolated from subsequent production-linked cases even if an
	// assertion above failed after processing only one side of the key pair.
	AutomatiaUI::dispatchKeyboardInputEvent(key, false, 0, 0, 0);
	if (hadInputKey) Input::keys[key] = oldInputKey;
	else Input::keys.erase(key);
	if (hadKeyStatus) keystatus[key] = oldKeyStatus;
	else keystatus.erase(key);
	Input::lastInputOfAnyKind = oldLastInput;
#undef EXPECT_SDL_KEY
	return localFailures == 0;
}

bool testProductionHudCallbacksReplayV2Equivalence()
{
	list_t sourceEntities{};
	list_t candidateEntities{};
	std::unique_ptr<map_t> sourceOwner(new (std::nothrow) map_t());
	std::unique_ptr<map_t> candidateOwner(new (std::nothrow) map_t());
	if (!sourceOwner || !candidateOwner)
	{
		return false;
	}
	sourceOwner->entities = &sourceEntities;
	candidateOwner->entities = &candidateEntities;
	auto& logicalInput = Input::inputs[0];
	struct ScopedHudReplayGlobals
	{
		list_t* entityList = map.entities;
		decltype(map.entities_map) entityRegistry;
		Uint32 entityAllocator = entity_uids;
		const decltype(multiplayer) multiplayerMode = multiplayer;
		const bool introMode = intro;
		const bool paused = gamePaused;
		const bool loadingMode = loading;
		Player* player = players[0];
		Stat* playerStats = stats[0];
		const cameravars_t camera = cameravars[0];
		const unsigned mapWidth = map.width;
		const unsigned mapHeight = map.height;
		const Uint32 mapNumLayers = map.numLayers;
		Sint32* const mapTiles = map.tiles;
		decltype(map.playableFloors) playableFloors = map.playableFloors;
		decltype(map.tileAttributes) tileAttributes = map.tileAttributes;
		bool* const swimmingTileFlags = swimmingtiles;
		bool* const lavaTileFlags = lavatiles;
		const BaronyRNG::State rng = local_rng.snapshot();
		const Uint32 simulationTicks = ticks;
		Input& input;
		std::vector<Input::replay_action_state_t> actionStates;
		const bool inputDisabled;
		const int inputPlayer;

		explicit ScopedHudReplayGlobals(Input& replayInput)
			: entityRegistry(map.entities_map), input(replayInput),
			  inputDisabled(replayInput.isDisabled()), inputPlayer(replayInput.player)
		{
			for (const auto& binding : replayInput.getBindings())
			{
				actionStates.push_back({binding.first, binding.second.analog,
					binding.second.binary, binding.second.consumed,
					binding.second.heldTicks});
			}
			// Replace the temporary copy with an allocation-free snapshot so unwind
			// restores the exact registry even if callback execution throws.
			entityRegistry = std::move(map.entities_map);
		}

		~ScopedHudReplayGlobals()
		{
			map.entities = entityList;
			map.entities_map = std::move(entityRegistry);
			entity_uids = entityAllocator;
			multiplayer = multiplayerMode;
			intro = introMode;
			gamePaused = paused;
			loading = loadingMode;
			players[0] = player;
			stats[0] = playerStats;
			cameravars[0] = camera;
			map.width = mapWidth;
			map.height = mapHeight;
			map.numLayers = mapNumLayers;
			map.tiles = mapTiles;
			map.playableFloors = playableFloors;
			map.tileAttributes = tileAttributes;
			swimmingtiles = swimmingTileFlags;
			lavatiles = lavaTileFlags;
			(void)local_rng.restore(rng);
			ticks = simulationTicks;
			std::string ignoredRestoreError;
			(void)input.applyReplaySnapshot(actionStates, inputDisabled,
				ignoredRestoreError);
			input.player = inputPlayer;
		}
	} globals(logicalInput);

	const Uint32 sharedUidBase = globals.entityAllocator + 700U;
	static std::array<Sint32, 16 * 16 * MAPLAYERS> fixtureMapTiles{};
	static std::array<bool, 1> fixtureSwimmingTiles{};
	static std::array<bool, 1> fixtureLavaTiles{};
	fixtureMapTiles.fill(0);
	fixtureSwimmingTiles.fill(false);
	fixtureLavaTiles.fill(false);
	map.width = 16;
	map.height = 16;
	map.numLayers = 3;
	map.tiles = fixtureMapTiles.data();
	map.tileAttributes.clear();
	swimmingtiles = fixtureSwimmingTiles.data();
	lavatiles = fixtureLavaTiles.data();
	map.entities = &sourceEntities;
	map.entities_map.clear();
	multiplayer = SINGLE;
	intro = false;
	gamePaused = false;
	loading = true;
	logicalInput.player = 0;
	logicalInput.setDisabled(false);
	entity_uids = sharedUidBase;
	if (logicalInput.getBindings().find("Attack") == logicalInput.getBindings().end())
	{
		logicalInput.bind("Attack", "");
		globals.actionStates.push_back({"Attack", 0.f, false, false, 0});
	}
	if (logicalInput.getBindings().find("Defend") == logicalInput.getBindings().end())
	{
		logicalInput.bind("Defend", "");
		globals.actionStates.push_back({"Defend", 0.f, false, false, 0});
	}

	Player sourcePlayer(0, false, Player::DetachedCandidateTag{});
	Player candidatePlayer(0, false, Player::DetachedCandidateTag{});
	Stat sourceStats(113, Stat::InitializationMode::DetachedCandidate);
	Stat candidateStats(113, Stat::InitializationMode::DetachedCandidate);
	Entity* sourceActor = nullptr;
	Entity* sourceWeapon = nullptr;
	Entity* sourceArm = nullptr;
	Entity* candidateActor = nullptr;
	Entity* candidateWeapon = nullptr;
	Entity* candidateArm = nullptr;
	std::array<Entity*, 7> sourceHudCompanions{};
	std::array<Entity*, 7> candidateHudCompanions{};
	Player* const priorPlayer = globals.player;
	Stat* const priorStats = globals.playerStats;
	const std::size_t deletionQueueBaseline = static_cast<std::size_t>(
		list_Size(&entitiesdeleted));
	struct ScopedHudReplayEntities
	{
		list_t& sourceEntities;
		list_t& candidateEntities;
		map_t& sourceOwner;
		map_t& candidateOwner;
		Player& sourcePlayer;
		Player& candidatePlayer;
		Player* priorPlayer;
		Stat* priorStats;
		std::size_t deletionQueueBaseline;

		~ScopedHudReplayEntities()
		{
			players[0] = priorPlayer;
			stats[0] = priorStats;
			sourcePlayer.entity = nullptr;
			sourcePlayer.hud.weapon = nullptr;
			sourcePlayer.hud.arm = nullptr;
			sourcePlayer.hud.magicLeftHand = nullptr;
			sourcePlayer.hud.magicRightHand = nullptr;
			sourcePlayer.hud.magicRangefinder = nullptr;
			candidatePlayer.entity = nullptr;
			candidatePlayer.hud.weapon = nullptr;
			candidatePlayer.hud.arm = nullptr;
			candidatePlayer.hud.magicLeftHand = nullptr;
			candidatePlayer.hud.magicRightHand = nullptr;
			candidatePlayer.hud.magicRangefinder = nullptr;
			multiplayer = SINGLE;
			loading = true;
			const auto retireList = [](list_t& entities, map_t& owner)
			{
				const bool isActiveList = map.entities == &entities;
				if (!isActiveList)
				{
					map.entities_map.swap(owner.entities_map);
				}
				map.entities = &entities;
				while (entities.first)
				{
					list_RemoveNode(entities.first);
				}
				if (!isActiveList)
				{
					map.entities_map.swap(owner.entities_map);
				}
			};
			retireList(sourceEntities, sourceOwner);
			retireList(candidateEntities, candidateOwner);
			const std::size_t queued = static_cast<std::size_t>(
				list_Size(&entitiesdeleted));
			const std::size_t newMarkers = queued > deletionQueueBaseline
				? queued - deletionQueueBaseline : 0;
			for (std::size_t index = 0; index < newMarkers; ++index)
			{
				if (!entitiesdeleted.last)
				{
					break;
				}
				entitiesdeleted.last->element = nullptr;
				list_RemoveNode(entitiesdeleted.last);
			}
			AutomatiaDeletionDiagnostics::recordDrained(newMarkers,
				AutomatiaDeletionDiagnostics::Operation::ProcessInitialization,
				queued, static_cast<std::size_t>(list_Size(&entitiesdeleted)));
		}
	} entityCleanup{sourceEntities, candidateEntities, *sourceOwner,
		*candidateOwner, sourcePlayer, candidatePlayer, priorPlayer, priorStats,
		deletionQueueBaseline};

	const auto registerEntity = [](Entity*& entity, const Sint32 sprite,
		list_t& ownerList) {
		entity = new (std::nothrow) Entity(sprite, 1, &ownerList, nullptr);
		if (!entity || !entity->mynode)
		{
			return false;
		}
		entity->mynode->deconstructor = &EntityDelete::destroy;
		return true;
	};
	const auto initializeWorld = [&](list_t& ownerList, map_t& ownerMap,
		Player& player, Stat& playerStats, Entity*& actor, Entity*& weapon,
		Entity*& arm, std::array<Entity*, 7>& companions) {
		map.entities = &ownerList;
		map.entities_map.clear();
		if (!registerEntity(actor, 113, ownerList)
			|| !registerEntity(weapon, 315, ownerList)
			|| !registerEntity(arm, 109, ownerList))
		{
			return false;
		}
		for (Entity*& companion : companions)
		{
			if (!registerEntity(companion, 0, ownerList)) return false;
		}
		actor->behavior = &actPlayer;
		actor->skill[2] = 0;
		actor->x = 96.0;
		actor->y = 112.0;
		actor->z = 0.0;
		actor->yaw = 0.25;
		weapon->behavior = &actHudWeapon;
		arm->behavior = &actHudArm;
		weapon->skill[1] = 1; // production init callback already made its arm pair.
		weapon->skill[11] = 0;
		arm->skill[11] = 0;
		weapon->parent = arm->getUID();
		arm->parent = weapon->getUID();
		const std::array<decltype(&actLeftHandMagic), 7> companionBehaviors{{
			&actLeftHandMagic, &actRightHandMagic, &actMagicRangefinder,
			&actHudShield, &actHudAdditional, &actHudArrowModel,
			&actHudAdditional2}};
		for (std::size_t index = 0; index < companions.size(); ++index)
		{
			companions[index]->behavior = companionBehaviors[index];
			companions[index]->skill[2] = 0;
			companions[index]->parent = 0;
		}
		weapon->x = actor->x;
		weapon->y = actor->y;
		weapon->z = actor->z;
		weapon->ticks = 20;
		arm->ticks = 20;
		if (!player.attachDetachedCandidateEntity(actor))
		{
			return false;
		}
		player.shootmode = false;
		player.hud.weapon = weapon;
		player.hud.arm = arm;
		player.hud.magicLeftHand = companions[0];
		player.hud.magicRightHand = companions[1];
		player.hud.magicRangefinder = companions[2];
		player.hud.weaponSwitch = false;
		player.hud.shieldSwitch = false;
		player.hud.throwGimpTimer = 2;
		player.hud.pickaxeGimpTimer = 3;
		player.hud.swapWeaponGimpTimer = 4;
		player.hud.bowGimpTimer = 5;
		player.hud.bowFire = false;
		player.hud.bowIsBeingDrawn = false;
		player.hud.bowStartDrawingTick = 0;
		player.hud.bowDrawBaseTicks = 50;
		playerStats.type = HUMAN;
		playerStats.playerRace = HUMAN;
		playerStats.HP = 20;
		playerStats.MAXHP = 20;
		playerStats.sex = FEMALE;
		playerStats.stat_appearance = 0;
		playerStats.defending = false;
		ownerMap.entities_map = map.entities_map;
		return true;
	};

	if (!initializeWorld(sourceEntities, *sourceOwner, sourcePlayer,
		sourceStats, sourceActor, sourceWeapon, sourceArm, sourceHudCompanions))
	{
		std::cerr << "Could not create source HUD callback world\n";
		return false;
	}
	const Uint32 sourceWeaponUid = sourceWeapon->getUID();
	const Uint32 sourceArmUid = sourceArm->getUID();
	const Uint32 candidateUidBase = sharedUidBase;
	AutomatiaRuntimeGraph::Json hudState;
	std::string error;
	cameravars[0].shakex = static_cast<real_t>(0.5);
	cameravars[0].shakex2 = static_cast<real_t>(-0.25);
	cameravars[0].shakey = 2;
	cameravars[0].shakey2 = -1;
	if (!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
		sourcePlayer, *sourceOwner, hudState, error))
	{
		std::cerr << "Production callback equivalence HUD capture failed: "
			<< error << '\n';
		return false;
	}

	entity_uids = candidateUidBase;
	if (!initializeWorld(candidateEntities, *candidateOwner, candidatePlayer,
		candidateStats, candidateActor, candidateWeapon, candidateArm,
		candidateHudCompanions)
		|| candidateWeapon->getUID() != sourceWeaponUid
		|| candidateArm->getUID() != sourceArmUid)
	{
		std::cerr << "Could not reconstruct matching candidate HUD identities\n";
		return false;
	}
	cameravars_t stagedCandidateCamera{};
	if (!AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
		candidatePlayer, hudState, *candidateOwner,
		stagedCandidateCamera, error))
	{
		std::cerr << "Production callback equivalence HUD rebind failed: "
			<< error << '\n';
		return false;
	}
	if (candidatePlayer.hud.weapon != candidateWeapon
		|| candidatePlayer.hud.arm != candidateArm
		|| candidatePlayer.hud.magicLeftHand != candidateHudCompanions[0]
		|| candidatePlayer.hud.magicRightHand != candidateHudCompanions[1]
		|| candidatePlayer.hud.magicRangefinder != candidateHudCompanions[2])
	{
		std::cerr << "Candidate Player::hud aliases did not bind to restored callback Entities\n";
		return false;
	}

	const auto makeReplaySnapshot = [&](const float attackAnalog,
		const bool attackBinary, const bool attackConsumed,
		const Uint32 attackHeldTicks) {
		std::vector<Input::replay_action_state_t> snapshot;
		const auto& bindings = logicalInput.getBindings();
		snapshot.reserve(bindings.size());
		for (const auto& binding : bindings)
		{
			if (binding.first == "Attack")
			{
				snapshot.push_back({binding.first, attackAnalog, attackBinary,
					attackConsumed, attackHeldTicks});
			}
			else
			{
				snapshot.push_back({binding.first, 0.f, false, false, 0});
			}
		}
		return snapshot;
	};
	const auto heldConsumedSnapshot = makeReplaySnapshot(0.25f, true, true, 17);
	const auto disabledSnapshot = makeReplaySnapshot(1.0f, true, false, 23);
	const auto activeAttackSnapshot = makeReplaySnapshot(0.75f, true, false, 24);
	const auto entityState = [](const list_t& list) {
		using Json = AutomatiaRuntimeGraph::Json;
		Json result = Json::array();
		for (node_t* node = list.first; node; node = node->next)
		{
			const auto* entity = static_cast<const Entity*>(node->element);
			Json skills = Json::array();
			Json floatingSkills = Json::array();
			Json flags = Json::array();
			for (const Sint32 value : entity->skill) skills.push_back(value);
			for (const real_t value : entity->fskill) floatingSkills.push_back(value);
			for (const bool value : entity->flags) flags.push_back(value);
			result.push_back({{"uid", entity->getUID()}, {"sprite", entity->sprite},
				{"ticks", entity->ticks}, {"parent", entity->parent},
				{"position", {entity->x, entity->y, entity->z}},
				{"rotation", {entity->yaw, entity->pitch, entity->roll}},
				{"velocity", {entity->vel_x, entity->vel_y, entity->vel_z}},
				{"focal", {entity->focalx, entity->focaly, entity->focalz}},
				{"scale", {entity->scalex, entity->scaley, entity->scalez}},
				{"skills", std::move(skills)},
				{"floating_skills", std::move(floatingSkills)},
				{"flags", std::move(flags)},
				{"mistform", entity->mistformGLRender}});
		}
		return result;
	};
	const auto inputState = [&logicalInput]() {
		using Json = AutomatiaRuntimeGraph::Json;
		Json result = Json::array();
		std::vector<std::string> names;
		for (const auto& binding : logicalInput.getBindings())
		{
			names.push_back(binding.first);
		}
		std::sort(names.begin(), names.end());
		for (const std::string& name : names)
		{
			const auto& binding = logicalInput.getBindings().at(name);
			result.push_back({{"action", name}, {"analog", binding.analog},
				{"binary", binding.binary}, {"consumed", binding.consumed},
				{"held_ticks", binding.heldTicks}});
		}
		return result;
	};
	const auto callbackBindingState = [&logicalInput](const char* action) {
		const auto binding = logicalInput.input(action);
		return AutomatiaRuntimeGraph::Json{{"analog", binding.analog},
			{"binary", binding.binary}, {"consumed", binding.consumed},
			{"held_ticks", binding.heldTicks}};
	};
	const auto playerState = [](const Player& player, const Stat& playerStats) {
		return AutomatiaRuntimeGraph::Json{
			{"entity_uid", player.entity ? player.entity->getUID() : 0U},
			{"shootmode", player.shootmode},
			{"weapon_equipped", playerStats.weapon != nullptr},
			{"stat_type", playerStats.type},
			{"race", playerStats.playerRace},
			{"hp", playerStats.HP}, {"max_hp", playerStats.MAXHP},
			{"defending", playerStats.defending},
			{"parrying", playerStats.parrying}};
	};

	const auto runSourceCallbacks = [&](const std::vector<Input::replay_action_state_t>& snapshot,
		const bool inputDisabled, const bool shootMode) -> AutomatiaRuntimeGraph::Json {
		map.entities = &sourceEntities;
		map.entities_map = sourceOwner->entities_map;
		players[0] = &sourcePlayer;
		stats[0] = &sourceStats;
		logicalInput.update();
		if (!logicalInput.applyReplaySnapshot(snapshot, inputDisabled, error))
		{
			throw std::runtime_error("source replay-v2 snapshot rejected: " + error);
		}
		sourcePlayer.shootmode = shootMode;
		actHudWeapon(sourceWeapon);
		actHudArm(sourceArm);
		sourceOwner->entities_map = map.entities_map;
		AutomatiaRuntimeGraph::Json state;
		if (!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			sourcePlayer, *sourceOwner, state, error))
		{
			throw std::runtime_error("source HUD callback state capture failed: " + error);
		}
		return {{"entities", entityState(sourceEntities)},
			{"hud", std::move(state)}, {"input", inputState()},
			{"attack", callbackBindingState("Attack")},
			{"player_stat", playerState(sourcePlayer, sourceStats)},
			{"input_disabled", logicalInput.isDisabled()},
			{"uid_allocator", entity_uids}};
	};
	const auto runCandidateCallbacks = [&](const std::vector<Input::replay_action_state_t>& snapshot,
		const bool inputDisabled, const bool shootMode) -> AutomatiaRuntimeGraph::Json {
		map.entities = &candidateEntities;
		map.entities_map = candidateOwner->entities_map;
		players[0] = &candidatePlayer;
		stats[0] = &candidateStats;
		cameravars[0] = stagedCandidateCamera;
		logicalInput.update();
		if (!logicalInput.applyReplaySnapshot(snapshot, inputDisabled, error))
		{
			throw std::runtime_error("candidate replay-v2 snapshot rejected: " + error);
		}
		candidatePlayer.shootmode = shootMode;
		actHudWeapon(candidateWeapon);
		actHudArm(candidateArm);
		candidateOwner->entities_map = map.entities_map;
		AutomatiaRuntimeGraph::Json state;
		if (!AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
			candidatePlayer, *candidateOwner, state, error))
		{
			throw std::runtime_error("candidate HUD callback state capture failed: " + error);
		}
		stagedCandidateCamera = cameravars[0];
		return {{"entities", entityState(candidateEntities)},
			{"hud", std::move(state)}, {"input", inputState()},
			{"attack", callbackBindingState("Attack")},
			{"player_stat", playerState(candidatePlayer, candidateStats)},
			{"input_disabled", logicalInput.isDisabled()},
			{"uid_allocator", entity_uids}};
	};

	bool equivalent = true;
	try
	{
		const Uint32 callbackUidAllocator = entity_uids;
		const BaronyRNG::State callbackRng = local_rng.snapshot();
		cameravars[0].shakex = static_cast<real_t>(0.5);
		cameravars[0].shakex2 = static_cast<real_t>(-0.25);
		cameravars[0].shakey = 2;
		cameravars[0].shakey2 = -1;
		stagedCandidateCamera = cameravars[0];
		const auto sourceFirstTick = runSourceCallbacks(heldConsumedSnapshot, false, false);
		const auto sourcePostFirstRng = local_rng.snapshot();
		const Uint32 sourcePostFirstAllocator = entity_uids;
		const cameravars_t sourcePostFirstCamera = cameravars[0];
		entity_uids = callbackUidAllocator;
		if (!local_rng.restore(callbackRng))
		{
			throw std::runtime_error("could not restore pre-callback RNG for candidate comparison");
		}
		const auto candidateFirstTick = runCandidateCallbacks(heldConsumedSnapshot, false, false);
		const auto candidatePostFirstRng = local_rng.snapshot();
		if (sourceFirstTick != candidateFirstTick)
		{
			std::cerr << "Restored production HUD callback diverged under consumed replay-v2 Attack state\n";
			equivalent = false;
		}
		if (sourcePostFirstRng.i1 != candidatePostFirstRng.i1
			|| sourcePostFirstRng.i2 != candidatePostFirstRng.i2
			|| sourcePostFirstRng.bytes_read != candidatePostFirstRng.bytes_read
			|| sourcePostFirstRng.seed != candidatePostFirstRng.seed
			|| sourcePostFirstRng.buffer != candidatePostFirstRng.buffer)
		{
			std::cerr << "Restored production HUD callback RNG diverged after replay-v2 first tick\n";
			equivalent = false;
		}
		entity_uids = sourcePostFirstAllocator;
		if (!local_rng.restore(sourcePostFirstRng))
		{
			throw std::runtime_error("could not restore source post-first-tick RNG for comparison");
		}
		cameravars[0] = sourcePostFirstCamera;
		const auto sourceDisabledTick = runSourceCallbacks(disabledSnapshot, true, false);
		const auto sourcePostDisabledRng = local_rng.snapshot();
		const Uint32 sourcePostDisabledAllocator = entity_uids;
		const cameravars_t sourcePostDisabledCamera = cameravars[0];
		if (!local_rng.restore(sourcePostFirstRng))
		{
			throw std::runtime_error("could not restore post-first-tick RNG for disabled-input comparison");
		}
		entity_uids = sourcePostFirstAllocator;
		const auto candidateDisabledTick = runCandidateCallbacks(disabledSnapshot, true, false);
		const Uint32 candidatePostDisabledAllocator = entity_uids;
		if (sourceDisabledTick != candidateDisabledTick
			|| sourceDisabledTick.at("input_disabled") != true
			|| candidateDisabledTick.at("attack").at("held_ticks") != 23U
			|| sourcePostDisabledAllocator != candidatePostDisabledAllocator)
		{
			std::cerr << "Restored production HUD callback diverged under disabled replay-v2 input\n";
			equivalent = false;
		}
		const auto candidatePostDisabledRng = local_rng.snapshot();
		if (sourcePostDisabledRng.i1 != candidatePostDisabledRng.i1
			|| sourcePostDisabledRng.i2 != candidatePostDisabledRng.i2
			|| sourcePostDisabledRng.bytes_read != candidatePostDisabledRng.bytes_read
			|| sourcePostDisabledRng.seed != candidatePostDisabledRng.seed
			|| sourcePostDisabledRng.buffer != candidatePostDisabledRng.buffer)
		{
			std::cerr << "Restored production HUD callback RNG state diverged\n";
			equivalent = false;
		}

		// Exercise a genuine, unconsumed Attack transition with the player in
		// shoot mode. With no equipped weapon, production starts the punch
		// animation (HUDWEAPON_CHOP == 7) in actHudWeapon.
		entity_uids = sourcePostDisabledAllocator;
		if (!local_rng.restore(sourcePostDisabledRng))
		{
			throw std::runtime_error("could not restore post-disabled RNG for active Attack comparison");
		}
		cameravars[0] = sourcePostDisabledCamera;
		const auto sourceActiveAttackTick = runSourceCallbacks(
			activeAttackSnapshot, false, true);
		const auto sourcePostActiveAttackRng = local_rng.snapshot();
		const Uint32 sourcePostActiveAttackAllocator = entity_uids;
		const cameravars_t sourcePostActiveAttackCamera = cameravars[0];
		entity_uids = sourcePostDisabledAllocator;
		if (!local_rng.restore(sourcePostDisabledRng))
		{
			throw std::runtime_error("could not restore post-disabled RNG for candidate active Attack comparison");
		}
		cameravars[0] = sourcePostDisabledCamera;
		const auto candidateActiveAttackTick = runCandidateCallbacks(
			activeAttackSnapshot, false, true);
		const auto candidatePostActiveAttackRng = local_rng.snapshot();
		if (sourceActiveAttackTick != candidateActiveAttackTick
			|| sourceActiveAttackTick.at("input_disabled") != false
			|| sourceActiveAttackTick.at("attack").at("binary") != true
			|| sourceActiveAttackTick.at("attack").at("consumed") != false
			|| sourceActiveAttackTick.at("attack").at("held_ticks") != 24U
			|| sourceActiveAttackTick.at("player_stat").at("shootmode") != true
			|| sourceActiveAttackTick.at("entities").at(1).at("skills").at(0) != 7
			|| sourcePostActiveAttackAllocator != entity_uids)
		{
			std::cerr << "Active replay-v2 Attack did not produce equivalent production punch state\n";
			equivalent = false;
		}
		if (sourcePostActiveAttackRng.i1 != candidatePostActiveAttackRng.i1
			|| sourcePostActiveAttackRng.i2 != candidatePostActiveAttackRng.i2
			|| sourcePostActiveAttackRng.bytes_read != candidatePostActiveAttackRng.bytes_read
			|| sourcePostActiveAttackRng.seed != candidatePostActiveAttackRng.seed
			|| sourcePostActiveAttackRng.buffer != candidatePostActiveAttackRng.buffer
			|| cameravars[0].shakex != sourcePostActiveAttackCamera.shakex
			|| cameravars[0].shakex2 != sourcePostActiveAttackCamera.shakex2
			|| cameravars[0].shakey != sourcePostActiveAttackCamera.shakey
			|| cameravars[0].shakey2 != sourcePostActiveAttackCamera.shakey2)
		{
			std::cerr << "Active replay-v2 Attack diverged in RNG or camera state\n";
			equivalent = false;
		}
	}
	catch (const std::exception& exception)
	{
		std::cerr << "Production HUD callback replay regression failed: "
			<< exception.what() << '\n';
		equivalent = false;
	}

	return equivalent;
}

bool runPlayerStatBindingRoundTrip(bool candidateNativeRestoreOnly = false)
{
	testRestoredPlayerSlotRosterRequirement();
	testTickEvidenceRequiresMatchedHorizonAndCompleteShutdown();
	testGeneratedWorldCallbackEvidenceProjection();
	if (allGameSpells.find(SPELL_SLOW) == allGameSpells.end())
	{
		setupSpells();
	}
	const auto slowSpellDefinition = allGameSpells.find(SPELL_SLOW);
	EXPECT(slowSpellDefinition != allGameSpells.end());
	if (slowSpellDefinition == allGameSpells.end())
	{
		std::cerr << "production Slow spell definition is unavailable\n";
		return false;
	}

    list_t sourceEntities{};
    list_t sourceCreatures{};
    list_t sourceWorldUI{};
    // TileEntityListHandler owns a 256x256 compatibility grid. Keep handlers
    // on the heap and alive until their Entities have been destroyed because
    // each indexed Entity holds a non-owning pointer to its tile-list node.
    auto sourceTileIndex = std::make_unique<TileEntityListHandler>();
    auto candidateTileIndex = std::make_unique<TileEntityListHandler>();
    list_t* const priorEntityList = map.entities;
    list_t* const priorCreatureList = map.creatures;
    list_t* const priorWorldUIList = map.worldUI;
    const auto priorRegistry = map.entities_map;
    const auto priorTileAttributes = map.tileAttributes;
    const Uint32 priorEntityAllocator = entity_uids;
    const Uint32 priorItemAllocator = itemuids;
    const unsigned priorWidth = map.width;
    const unsigned priorHeight = map.height;
    const unsigned priorSkybox = map.skybox;
    const Uint32 priorLayers = map.numLayers;
    Sint32* const priorTiles = map.tiles;
    const auto priorFloors = map.playableFloors;
    const auto priorAmbience = map.ambience;
    const auto priorAmbientLight = map.ambientLight;
    const auto priorLiquidSfxPlayedTiles = map.liquidSfxPlayedTiles;
    const auto priorRoomGroups = map.roomGroups;
    const auto priorProceduralRoom = map.proceduralRoom;
    std::array<Sint32, 16> priorFlags{};
    std::copy(std::begin(map.flags), std::end(map.flags), priorFlags.begin());
    char priorName[sizeof(map.name)]{};
    char priorAuthor[sizeof(map.author)]{};
    char priorFilename[sizeof(map.filename)]{};
    std::memcpy(priorName, map.name, sizeof(map.name));
    std::memcpy(priorAuthor, map.author, sizeof(map.author));
    std::memcpy(priorFilename, map.filename, sizeof(map.filename));

    Player* savedPlayers[MAXPLAYERS]{};
    Stat* savedStats[MAXPLAYERS]{};
    for (std::size_t i = 0; i < MAXPLAYERS; ++i)
    {
        savedPlayers[i] = players[i];
        savedStats[i] = stats[i];
    }

    std::array<std::vector<vec4_t>, MAXPLAYERS + 1> priorLightmaps;
    std::array<std::vector<vec4_t>, MAXPLAYERS + 1> priorSmoothedLightmaps;
    for (std::size_t i = 0; i < MAXPLAYERS + 1; ++i)
    {
        priorLightmaps[i] = lightmaps[i];
        priorSmoothedLightmaps[i] = lightmapsSmoothed[i];
    }
    auto priorAdditionalPlayableFloorLightmaps = additionalPlayableFloorLightmaps;
    const node_t* const priorLightListFirst = light_l.first;
    const node_t* const priorLightListLast = light_l.last;
    const Uint32 priorLightListSize = light_l.size;
    const std::string playerTorchDefinitionName = "player_torch";
    const auto priorPlayerTorchDefinition = lightDefs.find(playerTorchDefinitionName);
    const bool hadPriorPlayerTorchDefinition =
        priorPlayerTorchDefinition != lightDefs.end();
    LightDef savedPlayerTorchDefinition{};
    if (hadPriorPlayerTorchDefinition)
    {
        savedPlayerTorchDefinition = priorPlayerTorchDefinition->second;
    }
    LightDef fixturePlayerTorchDefinition{};
    if (!minimalCapsuleFixtureOutput.empty()
        && hasMinimalCapsulePlayerTorchDefinition)
    {
        fixturePlayerTorchDefinition = minimalCapsulePlayerTorchDefinition;
    }
    else
    {
        fixturePlayerTorchDefinition.radius = 2;
        fixturePlayerTorchDefinition.r = 0.25f;
        fixturePlayerTorchDefinition.g = 0.5f;
        fixturePlayerTorchDefinition.b = 0.75f;
        fixturePlayerTorchDefinition.a = 0.f;
        fixturePlayerTorchDefinition.falloff_exp = 0.5f;
        fixturePlayerTorchDefinition.shadows = true;
    }
    lightDefs[playerTorchDefinitionName] = fixturePlayerTorchDefinition;

    map.entities = &sourceEntities;
    map.creatures = &sourceCreatures;
    map.worldUI = &sourceWorldUI;
    map.entities_map.clear();
    map.width = 4;
    map.height = 4;
    map.skybox = 0;
    map.numLayers = 3;
    static std::array<Sint32, 4 * 4 * MAPLAYERS> fixtureTiles{};
    fixtureTiles.fill(0);
    map.tiles = fixtureTiles.data();
    std::snprintf(map.name, sizeof(map.name), "%s", "Player Stat boundary fixture");
    std::snprintf(map.author, sizeof(map.author), "%s", "Automatia offline test");
    std::snprintf(map.filename, sizeof(map.filename), "%s", "player-stat-fixture.lmp");
    std::fill(std::begin(map.flags), std::end(map.flags), 0);
    map.tileAttributes.clear();
    map.playableFloors.resetToDefault();
    map.ambience.enabled = true;
    map.ambience.loop = false;
    map.ambience.volume = 63;
    map.ambience.fadeInMilliseconds = 125;
    map.ambience.fadeOutMilliseconds = 275;
    std::snprintf(map.ambience.resource, sizeof(map.ambience.resource), "%s",
        "ambience/phase3e-fixture.ogg");
    map.ambientLight.enabled = true;
    map.ambientLight.red = 17;
    map.ambientLight.green = 29;
    map.ambientLight.blue = 41;
    map.liquidSfxPlayedTiles.clear();
    map.liquidSfxPlayedTiles.insert(1002);
    authoredRoomGroupsReset(map.roomGroups);
    EXPECT(authoredRoomGroupAdd(map.roomGroups, "Phase3E fixture", 0, 1, 2, 3,
        0, 1, AUTHORED_ROOM_GROUP_BOTH) == 0);
    map.proceduralRoom.enabled = 1;
    map.proceduralRoom.category = PROCEDURAL_ROOM_CATEGORY_CUSTOM;
    map.proceduralRoom.reserved = 0;
    map.proceduralRoom.weight = 77;
    std::snprintf(map.proceduralRoom.levelset,
        sizeof(map.proceduralRoom.levelset), "%s", "vanilla");
    std::snprintf(map.proceduralRoom.customCategory,
        sizeof(map.proceduralRoom.customCategory), "%s", "fixture");
    PlayableFloorData authoredFloor;
    authoredFloor.id = 1;
    authoredFloor.tiles.resize(4 * 4 * MAPLAYERS);
    for (std::size_t index = 0; index < authoredFloor.tiles.size(); ++index)
    {
        authoredFloor.tiles[index] = static_cast<Sint32>(index * 3 + 17);
    }
    const std::vector<Sint32> expectedFirstFloorTiles = authoredFloor.tiles;
    authoredFloor.tileAttributes.emplace(5, map_t::TILE_ATTRIBUTE_SLIPPERY);
    EXPECT(map.playableFloors.addFloor(std::move(authoredFloor)));
    PlayableFloorData secondAuthoredFloor;
    secondAuthoredFloor.id = 2;
    secondAuthoredFloor.tiles.resize(4 * 4 * MAPLAYERS);
    for (std::size_t index = 0; index < secondAuthoredFloor.tiles.size(); ++index)
    {
        secondAuthoredFloor.tiles[index] = static_cast<Sint32>(index * 5 + 31);
    }
    const std::vector<Sint32> expectedSecondFloorTiles = secondAuthoredFloor.tiles;
    secondAuthoredFloor.tileAttributes.emplace(9, map_t::TILE_ATTRIBUTE_SLOW);
    EXPECT(map.playableFloors.addFloor(std::move(secondAuthoredFloor)));
	entity_uids = 700;
	itemuids = 900;
	if (!testHudCallbacksRejectInvalidPlayerSlots())
	{
		return false;
	}
	entity_uids = 700;
	if (!testHudCallbackStateDtoAndCandidateRebind())
	{
		return false;
	}

    auto sourceStat = std::make_unique<Stat>(731,
        Stat::InitializationMode::DetachedCandidate);
    sourceStat->type = HUMAN;
    sourceStat->sex = FEMALE;
    sourceStat->stat_appearance = 0x13579bdf;
    std::snprintf(sourceStat->name, sizeof(sourceStat->name), "%s", "Phase 3E player");
    sourceStat->HP = 17;
    sourceStat->MAXHP = 23;
    sourceStat->MP = 9;
    sourceStat->MAXMP = 14;
    sourceStat->STR = 5;
    sourceStat->DEX = 6;
    sourceStat->CON = 7;
    sourceStat->INT = 8;
    sourceStat->PER = 9;
    sourceStat->CHR = 10;
    sourceStat->OLDHP = 16;
    sourceStat->EXP = 321;
    sourceStat->LVL = 4;
    sourceStat->GOLD = 87;
    sourceStat->HUNGER = 11;
    sourceStat->RANDOM_STR = 2;
    sourceStat->MISC_FLAGS[1] = 1;
    sourceStat->PLAYER_LVL_STAT_BONUS[2] = 3;
    sourceStat->PLAYER_LVL_STAT_TIMER[4] = 55;
    sourceStat->setProficiencyUnsafe(PRO_SWORD, 37);
    sourceStat->EFFECTS_ACCRETION_TIME[EFF_POISONED] = 19;
    sourceStat->defending = true;
    sourceStat->parrying = 23;
    sourceStat->monsterRangedAccuracy.lastTarget = 987;
    sourceStat->monsterRangedAccuracy.accuracy = 67.5;
    sourceStat->monsterRangedAccuracy.lastTick = 4321;
    sourceStat->itemLastDegradeTick.emplace(IRON_SWORD, 7654);
    sourceStat->attributes.emplace("phase3e.fixture", "preserved-value");
    std::snprintf(sourceStat->customDialogueID,
        sizeof(sourceStat->customDialogueID), "%s", "phase3e.custom_dialogue");

	Entity* sourceEntity = nullptr;
	Entity* runtimeIdentityEntity = nullptr;
	Entity* bodypartTargetEntity = nullptr;
	Entity* secondSlotEntity = nullptr;
	std::array<Entity*, MAXPLAYERS> additionalSlotEntities{};
	std::array<Item*, MAXPLAYERS> additionalSlotInventoryItems{};
	BaronyRNG runtimeIdentityRng{};
	auto sourcePlayer = std::unique_ptr<Player>{};
	auto secondSlotPlayer = std::unique_ptr<Player>{};
	auto secondSlotStat = std::unique_ptr<Stat>{};
	std::array<std::unique_ptr<Player>, MAXPLAYERS> additionalSlotPlayers{};
	std::array<std::unique_ptr<Stat>, MAXPLAYERS> additionalSlotStats{};
    light_t* sourceRuntimeLight = nullptr;
    light_t* sourceCallbackLight = nullptr;
    std::array<std::vector<vec4_t>, MAXPLAYERS + 1>
        sourceDefaultFloorLightmapBaseline;
    std::array<std::vector<vec4_t>, MAXPLAYERS + 1>
        sourceExplicitFloorLightmapBaseline;
    const auto exercise = [&]() -> bool {
        std::string error;
        sourceEntity = new Entity(731, 1, &sourceEntities, &sourceCreatures);
        if (!sourceEntity || !sourceEntity->mynode)
        {
            std::cerr << "production Entity allocation/registration failed\n";
            return false;
        }
        sourceEntity->mynode->deconstructor = &EntityDelete::destroy;
        sourceEntity->behavior = &actPlayer;
        sourceStat->weapon = newItem(IRON_SWORD, SERVICABLE, 0, 1, 0, true, nullptr);
        EXPECT(sourceStat->weapon != nullptr);
        if (sourceStat->weapon)
        {
            sourceStat->weapon->ownerUid = sourceEntity->getUID();
            sourceStat->weapon->interactNPCUid = sourceEntity->getUID();
            sourceStat->weapon->forcedPickupByPlayer = true;
            sourceStat->weapon->isDroppable = false;
            sourceStat->weapon->playerSoldItemToShop = true;
            sourceStat->weapon->itemHiddenFromShop = true;
            sourceStat->weapon->notifyIcon = true;
            sourceStat->weapon->spellNotifyIcon = true;
            sourceStat->weapon->itemRequireTradingSkillInShop = 42;
            sourceStat->weapon->itemSpecialShopConsumable = true;
        }
        Item* const voidChestItem = newItem(IRON_SWORD, EXCELLENT, -2, 3, 0x2468, true, nullptr);
        EXPECT(voidChestItem != nullptr);
		if (voidChestItem)
		{
            voidChestItem->ownerUid = sourceEntity->getUID();
            voidChestItem->itemHiddenFromShop = true;
            node_t* const node = list_AddNodeLast(&sourceStat->void_chest_inventory);
            EXPECT(node != nullptr);
            if (node)
            {
                node->element = voidChestItem;
                node->deconstructor = &freeTestOwnedItem;
                node->size = sizeof(Item);
                voidChestItem->node = node;
            }
            else
            {
                freeTestOwnedItem(voidChestItem);
			}
		}
		Item* const lootbagSourceItem = newItem(TOOL_BOMB, WORN, -1, 4,
			0x369, true, nullptr);
		EXPECT(lootbagSourceItem != nullptr);
		if (lootbagSourceItem)
		{
			Stat::Lootbag_t lootbag;
			lootbag.spawn_x = 17;
			lootbag.spawn_y = -23;
			lootbag.spawnedOnGround = true;
			lootbag.looted = false;
			Item bagItem{};
			copyItem(&bagItem, lootbagSourceItem);
			bagItem.ownerUid = sourceEntity->getUID();
			bagItem.interactNPCUid = sourceEntity->getUID();
			bagItem.forcedPickupByPlayer = true;
			bagItem.isDroppable = false;
			bagItem.itemHiddenFromShop = true;
			bagItem.notifyIcon = true;
			lootbag.items.push_back(bagItem);
			const Uint32 lootbagKey = 0x81234567;
			EXPECT(sourceStat->player_lootbags.emplace(lootbagKey,
				std::move(lootbag)).second);
			freeTestOwnedItem(lootbagSourceItem);
		}
		sourceEntity->skill[2] = 0;
        sourceEntity->persistentID = 1234;
        sourceEntity->ticks = 580;
        sourceEntity->x = 12.5;
        sourceEntity->y = 8.25;
        sourceEntity->z = 1.5;
        sourceEntity->vel_x = 2.0;
        sourceEntity->vel_y = -1.0;
        sourceEntity->playableFloor = 1;
        sourceEntity->authoredMapLayer = 0;
        sourceRuntimeLight = fixturePlayerTorchDefinition.shadows
            ? lightSphereShadowOnPlayableFloor(0,
                static_cast<Sint32>(sourceEntity->x / 16),
                static_cast<Sint32>(sourceEntity->y / 16),
                sourceEntity->playableFloor,
                sourceEntity->structuralLightmapLayer(),
                fixturePlayerTorchDefinition.radius,
                fixturePlayerTorchDefinition.r,
                fixturePlayerTorchDefinition.g,
                fixturePlayerTorchDefinition.b,
                fixturePlayerTorchDefinition.a,
                fixturePlayerTorchDefinition.falloff_exp)
            : lightSphereOnPlayableFloor(0,
                static_cast<Sint32>(sourceEntity->x / 16),
                static_cast<Sint32>(sourceEntity->y / 16),
                sourceEntity->playableFloor,
                sourceEntity->structuralLightmapLayer(),
                fixturePlayerTorchDefinition.radius,
                fixturePlayerTorchDefinition.r,
                fixturePlayerTorchDefinition.g,
                fixturePlayerTorchDefinition.b,
                fixturePlayerTorchDefinition.a,
                fixturePlayerTorchDefinition.falloff_exp);
        EXPECT(sourceRuntimeLight != nullptr);
        if (sourceRuntimeLight)
        {
            sourceRuntimeLight->sourceTag = LIGHT_SOURCE_PLAYER_TORCH;
            sourceEntity->light = sourceRuntimeLight;
        }
        BaronyRNG entityFixtureRng{};
        const std::array<std::uint8_t, 8> entityFixtureSeed{{2, 4, 6, 8, 10, 12, 14, 16}};
        entityFixtureRng.seedBytes(entityFixtureSeed.data(), entityFixtureSeed.size());
        std::uint8_t consumedEntityByte = 0;
        entityFixtureRng.getBytes(&consumedEntityByte, 1);
        sourceEntity->entity_rng = new BaronyRNG(entityFixtureRng);
		runtimeIdentityEntity = new Entity(732, 1, &sourceEntities, &sourceCreatures);
        if (!runtimeIdentityEntity || !runtimeIdentityEntity->mynode)
        {
            std::cerr << "second production Entity allocation/registration failed\n";
            return false;
        }
		runtimeIdentityEntity->mynode->deconstructor = &EntityDelete::destroy;
		bodypartTargetEntity = new Entity(734, 1, &sourceEntities, nullptr);
		if (!bodypartTargetEntity || !bodypartTargetEntity->mynode)
		{
			std::cerr << "bodypart target Entity allocation/registration failed\n";
			return false;
		}
		bodypartTargetEntity->mynode->deconstructor = &EntityDelete::destroy;
		bodypartTargetEntity->playableFloor = 1;
		bodypartTargetEntity->authoredMapLayer = 0;
		sourceEntity->bodyparts = {runtimeIdentityEntity, bodypartTargetEntity};
		sourceStat->leader_uid = runtimeIdentityEntity->getUID();
        sourceStat->poisonKiller = sourceEntity->getUID();
        sourceStat->killer_uid = UINT32_MAX; // preserve a stale native UID exactly
        sourceStat->killer = KilledBy::ITEM;
        sourceStat->killer_monster = MINOTAUR;
        sourceStat->killer_item = IRON_SWORD;
        sourceStat->killer_name = "killer:phase3e";
		sourceStat->monster_idlevar = 73;
		AutomatiaEvidence::OwnedStatWireV1 ownedStatWire;
		AutomatiaEvidence::OwnedStatWireV1 decodedOwnedStatWireForCandidate;
		bool decodedOwnedStatWireForCandidateReady = false;
		std::string ownedStatWireError;
		
		
		
		
		std::snprintf(sourceStat->obituary, sizeof(sourceStat->obituary),
			"%s", "Phase 3E deterministic obituary");
		const auto playerRangedAccuracyLastTarget =
			sourceStat->monsterRangedAccuracy.lastTarget;
		const auto playerRangedAccuracy =
			sourceStat->monsterRangedAccuracy.accuracy;
		const auto playerRangedAccuracyLastTick =
			sourceStat->monsterRangedAccuracy.lastTick;
		sourceStat->monsterRangedAccuracy.lastTarget = runtimeIdentityEntity->getUID();
		sourceStat->monsterRangedAccuracy.accuracy = 12.5;
		sourceStat->monsterRangedAccuracy.lastTick = 91;
		sourceStat->PLAYER_LVL_STAT_BONUS[0] = PRO_SWORD;
		sourceStat->PLAYER_LVL_STAT_BONUS[1] = PRO_MACE;
		sourceStat->PLAYER_LVL_STAT_TIMER[0] = 77;
		sourceStat->PLAYER_LVL_STAT_TIMER[1] = 23;
		for (const Uint32 followerUid : {runtimeIdentityEntity->getUID(), UINT32_MAX - 1})
		{
            node_t* const follower = list_AddNodeLast(&sourceStat->FOLLOWERS);
            EXPECT(follower != nullptr);
            if (follower)
            {
                follower->deconstructor = &defaultDeconstructor;
                follower->size = sizeof(Uint32);
                auto* const uid = static_cast<Uint32*>(std::malloc(sizeof(Uint32)));
                EXPECT(uid != nullptr);
                if (uid)
                {
                    *uid = followerUid;
                    follower->element = uid;
                }
                else
                {
                    list_RemoveNode(follower);
                }
			}
		}
		{
			EXPECT(sourceEntity->children.size == 0);
			if (sourceEntity->children.size == 0)
			{
				node_t* const sentinel = list_AddNodeFirst(&sourceEntity->children);
				EXPECT(sentinel != nullptr);
				if (sentinel)
				{
					sentinel->element = nullptr;
					sentinel->deconstructor = &emptyDeconstructor;
					node_t* const authoritativeStatNode =
						list_AddNodeLast(&sourceEntity->children);
					EXPECT(authoritativeStatNode != nullptr);
					if (authoritativeStatNode)
					{
						authoritativeStatNode->element = sourceStat.get();
						authoritativeStatNode->deconstructor = &statDeconstructor;
						authoritativeStatNode->size = sizeof(Stat*);
						const auto previousMultiplayerMode = multiplayer;
						Stat* const previousClientStats = sourceEntity->clientStats;
						multiplayer = SERVER;
						sourceEntity->clientStats = nullptr;
						AutomatiaEvidence::EntityState authoritativeFollowerState;
						automatiaEvidenceCaptureNonPlayerStatForTesting(
							*sourceEntity, authoritativeFollowerState);
						EXPECT(authoritativeFollowerState.nonPlayerStat.followerUidsCaptureValid);
						EXPECT((authoritativeFollowerState.nonPlayerStat.followerUids
							== std::vector<std::uint32_t>{
								runtimeIdentityEntity->getUID(), UINT32_MAX - 1}));
						EXPECT(authoritativeFollowerState.nonPlayerStat.rangedAccuracyLastTarget
							== runtimeIdentityEntity->getUID());
						EXPECT(authoritativeFollowerState.nonPlayerStat.rangedAccuracy == 12.5);
						EXPECT(authoritativeFollowerState.nonPlayerStat.rangedAccuracyLastTick
							== 91);
						EXPECT(authoritativeFollowerState.nonPlayerStat.itemLastDegradeTicksCaptureValid);
						EXPECT((authoritativeFollowerState.nonPlayerStat.itemLastDegradeTicks
								== std::vector<std::pair<std::int32_t, std::uint32_t>>{
									{static_cast<std::int32_t>(IRON_SWORD), 7654}}));
						EXPECT((authoritativeFollowerState.nonPlayerStat.levelStatBonuses
								== std::vector<std::int32_t>(
									std::begin(sourceStat->PLAYER_LVL_STAT_BONUS),
									std::end(sourceStat->PLAYER_LVL_STAT_BONUS))));
						EXPECT((authoritativeFollowerState.nonPlayerStat.levelStatTimers
								== std::vector<std::int32_t>(
									std::begin(sourceStat->PLAYER_LVL_STAT_TIMER),
									std::end(sourceStat->PLAYER_LVL_STAT_TIMER))));
						// Captured value coverage is not native ownership restoration.
						EXPECT(!authoritativeFollowerState.nonPlayerStat.complete);
							
							
							
						
						EXPECT(AutomatiaEvidence::makeOwnedStatWireV1(
							sourceEntity->getUID(),
							authoritativeFollowerState.nonPlayerStat,
							ownedStatWire, ownedStatWireError));
						if (ownedStatWire.ownerEntityUid != 0)
						{
							const AutomatiaEvidence::Json encodedOwnedStatWire =
								AutomatiaEvidence::ownedStatWireV1ToJson(ownedStatWire);
							EXPECT(encodedOwnedStatWire.is_object());
							EXPECT(encodedOwnedStatWire.value("format", std::string{})
								== "barony-owned-stat-wire");
							EXPECT(encodedOwnedStatWire.value("version", 0U)
								== AutomatiaEvidence::OwnedStatWireV1::VERSION);
							EXPECT(encodedOwnedStatWire.value("owner_entity_uid", 0U)
								== sourceEntity->getUID());
							if (encodedOwnedStatWire.contains("state")
								&& encodedOwnedStatWire["state"].is_object()
								) {
								EXPECT(!encodedOwnedStatWire["state"].value("complete", true));
								EXPECT(encodedOwnedStatWire["state"].value("ranged_accuracy", 0.0)
									== 12.5);
								EXPECT(encodedOwnedStatWire["state"].value(
									"ranged_accuracy_last_target", 0U)
									== runtimeIdentityEntity->getUID());
								EXPECT(encodedOwnedStatWire["state"].value(
									"ranged_accuracy_last_tick", 0U) == 91);
								const auto& wireDegradeTicks =
									encodedOwnedStatWire["state"]["item_last_degrade_ticks"];
								EXPECT(wireDegradeTicks.is_array()
									&& wireDegradeTicks.size() == 1
									&& wireDegradeTicks[0]
										== AutomatiaEvidence::Json::array({
										static_cast<std::int32_t>(IRON_SWORD), 7654}));
								const auto& wireLootbags =
									encodedOwnedStatWire["state"]["lootbags"];
									EXPECT(wireLootbags.is_array() && wireLootbags.size() == 1
										&& wireLootbags[0].value("key", 0U) == 0x81234567U
										&& wireLootbags[0].value("spawn_x", 0) == 17
										&& wireLootbags[0].value("spawn_y", 0) == -23);
										EXPECT(AutomatiaEvidence::ownedStatWireV1FromJson(
											encodedOwnedStatWire, decodedOwnedStatWireForCandidate,
											ownedStatWireError));
										decodedOwnedStatWireForCandidateReady =
											decodedOwnedStatWireForCandidate.ownerEntityUid != 0;
										EXPECT(decodedOwnedStatWireForCandidate.ownerEntityUid
											== sourceEntity->getUID());
										EXPECT(AutomatiaEvidence::ownedStatWireV1ToJson(
											decodedOwnedStatWireForCandidate) == encodedOwnedStatWire);
									auto unsupportedWireVersion = encodedOwnedStatWire;
									unsupportedWireVersion["version"] =
										AutomatiaEvidence::OwnedStatWireV1::VERSION + 1;
										decodedOwnedStatWireForCandidate.ownerEntityUid = 999;
										EXPECT(!AutomatiaEvidence::ownedStatWireV1FromJson(
											unsupportedWireVersion, decodedOwnedStatWireForCandidate,
											ownedStatWireError));
										EXPECT(decodedOwnedStatWireForCandidate.ownerEntityUid == 0
											&& !ownedStatWireError.empty());
									auto missingWireField = encodedOwnedStatWire;
									missingWireField["state"].erase("ranged_accuracy");
										decodedOwnedStatWireForCandidate.ownerEntityUid = 999;
										EXPECT(!AutomatiaEvidence::ownedStatWireV1FromJson(
											missingWireField, decodedOwnedStatWireForCandidate,
											ownedStatWireError));
										EXPECT(decodedOwnedStatWireForCandidate.ownerEntityUid == 0);
									auto extraWireField = encodedOwnedStatWire;
									extraWireField["state"]["unexpected"] = true;
										decodedOwnedStatWireForCandidate.ownerEntityUid = 999;
										EXPECT(!AutomatiaEvidence::ownedStatWireV1FromJson(
											extraWireField, decodedOwnedStatWireForCandidate,
											ownedStatWireError));
										EXPECT(decodedOwnedStatWireForCandidate.ownerEntityUid == 0);
									auto wrongWireType = encodedOwnedStatWire;
									wrongWireType["state"]["ranged_accuracy"] = "12.5";
										decodedOwnedStatWireForCandidate.ownerEntityUid = 999;
										EXPECT(!AutomatiaEvidence::ownedStatWireV1FromJson(
											wrongWireType, decodedOwnedStatWireForCandidate,
											ownedStatWireError));
										EXPECT(decodedOwnedStatWireForCandidate.ownerEntityUid == 0);
								}
							}
						AutomatiaEvidence::OwnedStatWireV1 audioObservationWire;
						auto audioObservationProjection =
							authoritativeFollowerState.nonPlayerStat;
						audioObservationProjection.monsterSoundObservationAvailable = true;
						audioObservationProjection.monsterSoundHandlePresent = true;
						audioObservationProjection.monsterSoundPlaying = true;
						EXPECT(AutomatiaEvidence::makeOwnedStatWireV1(
							sourceEntity->getUID(), audioObservationProjection,
							audioObservationWire, ownedStatWireError));
						EXPECT(!audioObservationWire.state.monsterSoundObservationAvailable
							&& !audioObservationWire.state.monsterSoundHandlePresent
							&& !audioObservationWire.state.monsterSoundPlaying);
						const auto audioObservationJson =
							AutomatiaEvidence::ownedStatWireV1ToJson(audioObservationWire);
						EXPECT(audioObservationJson.contains("state")
							&& !audioObservationJson["state"].contains(
								"monster_sound_handle_present"));
						auto nonFiniteWireProjection =
							authoritativeFollowerState.nonPlayerStat;
						nonFiniteWireProjection.rangedAccuracy =
							std::numeric_limits<double>::quiet_NaN();
						AutomatiaEvidence::OwnedStatWireV1 nonFiniteWire;
						EXPECT(!AutomatiaEvidence::makeOwnedStatWireV1(
							sourceEntity->getUID(), nonFiniteWireProjection,
							nonFiniteWire, ownedStatWireError));
						EXPECT(nonFiniteWire.ownerEntityUid == 0);
							AutomatiaEvidence::OwnedStatWireV1 invalidOwnerWire;
						EXPECT(!AutomatiaEvidence::makeOwnedStatWireV1(0,
							authoritativeFollowerState.nonPlayerStat,
							invalidOwnerWire, ownedStatWireError));
						EXPECT(invalidOwnerWire.ownerEntityUid == 0);
						auto truncatedWireProjection =
							authoritativeFollowerState.nonPlayerStat;
						truncatedWireProjection.activeSpellsCaptureTruncated = true;
						AutomatiaEvidence::OwnedStatWireV1 truncatedWire;
						EXPECT(!AutomatiaEvidence::makeOwnedStatWireV1(
							sourceEntity->getUID(), truncatedWireProjection,
							truncatedWire, ownedStatWireError));
						EXPECT(truncatedWire.ownerEntityUid == 0);
					const auto verifyUnterminatedFixedString =
							[&sourceEntity](auto& value)
						{
							const std::vector<char> original(std::begin(value),
								std::end(value));
							std::fill(std::begin(value), std::end(value), 'X');
							AutomatiaEvidence::EntityState malformedStringState;
							automatiaEvidenceCaptureNonPlayerStatForTesting(
								*sourceEntity, malformedStringState);
							EXPECT(malformedStringState.nonPlayerStat.present);
							EXPECT(malformedStringState.nonPlayerStat.captureTruncated);
							std::copy(original.begin(), original.end(),
								std::begin(value));
						};
						verifyUnterminatedFixedString(sourceStat->name);
						verifyUnterminatedFixedString(sourceStat->customDialogueID);
						verifyUnterminatedFixedString(sourceStat->obituary);
						node_t* const malformedTail =
							list_AddNodeLast(&sourceEntity->children);
						EXPECT(malformedTail != nullptr);
						if (malformedTail)
						{
							malformedTail->element = nullptr;
							malformedTail->deconstructor = &emptyDeconstructor;
							malformedTail->list = nullptr;
							AutomatiaEvidence::EntityState malformedChildState;
							automatiaEvidenceCaptureNonPlayerStatForTesting(
								*sourceEntity, malformedChildState);
							EXPECT(!malformedChildState.nonPlayerStat.present);
							EXPECT(malformedChildState.nonPlayerStat.source
								== "entity_child_invalid");
							malformedTail->list = &sourceEntity->children;
							list_RemoveNode(malformedTail);
								const Uint32 originalChildCount = sourceEntity->children.size;
								sourceEntity->children.size = std::numeric_limits<Uint32>::max();
								AutomatiaEvidence::EntityState oversizedChildState;
								automatiaEvidenceCaptureNonPlayerStatForTesting(
									*sourceEntity, oversizedChildState);
								EXPECT(!oversizedChildState.nonPlayerStat.present);
								sourceEntity->children.size = originalChildCount;
						}

						authoritativeStatNode->deconstructor = &emptyDeconstructor;
						list_RemoveNode(authoritativeStatNode);
						sourceEntity->clientStats = previousClientStats;
						multiplayer = previousMultiplayerMode;
					}
					list_RemoveNode(sentinel);
				}
			}
			Stat followerCaptureStat(731,
				Stat::InitializationMode::DetachedCandidate);
			Item* const inventoryHelmet = newItem(LEATHER_HELM, EXCELLENT,
				0, 1, 701, true, &followerCaptureStat.inventory);
			Item* const voidChestBoots = newItem(LEATHER_BOOTS, SERVICABLE,
				0, 1, 702, true, &followerCaptureStat.void_chest_inventory);
			Item* const detachedWeapon = newItem(IRON_SWORD, EXCELLENT,
				0, 1, 703, true, nullptr);
			followerCaptureStat.helmet = inventoryHelmet;
			followerCaptureStat.shoes = voidChestBoots;
			followerCaptureStat.weapon = detachedWeapon;
			followerCaptureStat.monsterRangedAccuracy.lastTarget = 73;
			followerCaptureStat.monsterRangedAccuracy.accuracy = 6.25;
			followerCaptureStat.monsterRangedAccuracy.lastTick = 93;
			// Use nonzero Entity UIDs to verify the detached value path preserves
			// distinct semantic UIDs without testing graph resolution.
			followerCaptureStat.leader_uid = sourceEntity->getUID();
			followerCaptureStat.poisonKiller = 0xF0000001U;
			followerCaptureStat.killer_uid = 0xF0000002U;
			followerCaptureStat.killer = KilledBy::MONSTER;
			followerCaptureStat.killer_monster = Monster::HUMAN;
			followerCaptureStat.itemLastDegradeTick.emplace(TOOL_BOMB, 106);
			Stat::Lootbag_t firstCapturedLootbag;
			firstCapturedLootbag.spawn_x = 41;
			firstCapturedLootbag.spawn_y = -17;
			firstCapturedLootbag.spawnedOnGround = true;
			Item copiedHelmetLootbagValue{};
			copyItem(&copiedHelmetLootbagValue, inventoryHelmet);
			copiedHelmetLootbagValue.ownerUid = 811;
			copiedHelmetLootbagValue.interactNPCUid = 812;
			firstCapturedLootbag.items.push_back(copiedHelmetLootbagValue);
			Stat::Lootbag_t secondCapturedLootbag;
			secondCapturedLootbag.spawn_x = -23;
			secondCapturedLootbag.spawn_y = 68;
			secondCapturedLootbag.looted = true;
			Item copiedBootsLootbagValue{};
			copyItem(&copiedBootsLootbagValue, voidChestBoots);
			Item copiedWeaponLootbagValue{};
			copyItem(&copiedWeaponLootbagValue, detachedWeapon);
			secondCapturedLootbag.items = {
				copiedBootsLootbagValue, copiedWeaponLootbagValue};
			followerCaptureStat.player_lootbags.emplace(500,
				std::move(firstCapturedLootbag));
			followerCaptureStat.player_lootbags.emplace(900,
				std::move(secondCapturedLootbag));
			for (const Uint32 uidValue : {71U, 72U})
			{
				node_t* const follower = list_AddNodeLast(
					&followerCaptureStat.FOLLOWERS);
				EXPECT(follower != nullptr);
				if (!follower)
				{
					continue;
				}
				auto* const uid = static_cast<Uint32*>(std::malloc(sizeof(Uint32)));
				EXPECT(uid != nullptr);
				if (!uid)
				{
					list_RemoveNode(follower);
					continue;
				}
				*uid = uidValue;
				follower->element = uid;
				follower->deconstructor = &defaultDeconstructor;
				follower->size = sizeof(Uint32);
			}
			const auto previousMultiplayerMode = multiplayer;
			Stat* const previousClientStats = sourceEntity->clientStats;
			multiplayer = CLIENT;
			sourceEntity->clientStats = &followerCaptureStat;
			spell_t* const nonPlayerFixtureEffect =
				copySpell(slowSpellDefinition->second);
			EXPECT(nonPlayerFixtureEffect != nullptr);
			if (!nonPlayerFixtureEffect)
			{
				std::cerr << "non-player production Spell clone allocation failed\n";
				sourceEntity->clientStats = previousClientStats;
				multiplayer = previousMultiplayerMode;
				return false;
			}
			nonPlayerFixtureEffect->caster = sourceEntity->getUID();
			nonPlayerFixtureEffect->life_time = 29;
			node_t* const nonPlayerFixtureNode =
				list_AddNodeLast(&followerCaptureStat.magic_effects);
			EXPECT(nonPlayerFixtureNode != nullptr);
			if (!nonPlayerFixtureNode)
			{
				spellDeconstructor(nonPlayerFixtureEffect);
				sourceEntity->clientStats = previousClientStats;
				multiplayer = previousMultiplayerMode;
				return false;
			}
			nonPlayerFixtureNode->element = nonPlayerFixtureEffect;
			nonPlayerFixtureNode->size = sizeof(spell_t);
			nonPlayerFixtureNode->deconstructor = &spellDeconstructor;
			nonPlayerFixtureEffect->magic_effects_node = nonPlayerFixtureNode;
			AutomatiaEvidence::EntityState capturedFollowerState;
			automatiaEvidenceCaptureNonPlayerStatForTesting(
				*sourceEntity, capturedFollowerState);
			EXPECT(capturedFollowerState.nonPlayerStat.followerUidsCaptureValid);
			EXPECT((capturedFollowerState.nonPlayerStat.followerUids
				== std::vector<std::uint32_t>{71U, 72U}));
			EXPECT(capturedFollowerState.nonPlayerStat.rangedAccuracyLastTarget == 73);
			EXPECT(capturedFollowerState.nonPlayerStat.rangedAccuracy == 6.25);
			EXPECT(capturedFollowerState.nonPlayerStat.rangedAccuracyLastTick == 93);
			EXPECT(capturedFollowerState.nonPlayerStat.itemLastDegradeTicksCaptureValid);
			EXPECT((capturedFollowerState.nonPlayerStat.itemLastDegradeTicks
				== std::vector<std::pair<std::int32_t, std::uint32_t>>{
					{static_cast<std::int32_t>(TOOL_BOMB), 106}}));
			EXPECT(capturedFollowerState.nonPlayerStat.activeSpellsCaptureValid);
			EXPECT(!capturedFollowerState.nonPlayerStat.activeSpellsCaptureTruncated);
			EXPECT(capturedFollowerState.nonPlayerStat.activeSpellCount == 1);
			EXPECT(capturedFollowerState.nonPlayerStat.activeSpells.size() == 1);
			EXPECT(capturedFollowerState.nonPlayerStat.lootbagsCaptureValid);
			EXPECT(!capturedFollowerState.nonPlayerStat.lootbagsCaptureTruncated);
			EXPECT(capturedFollowerState.nonPlayerStat.lootbagCount == 2);
			EXPECT(capturedFollowerState.nonPlayerStat.lootbagItemCount == 3);
			EXPECT(capturedFollowerState.nonPlayerStat.lootbags.size() == 2);
			if (capturedFollowerState.nonPlayerStat.lootbags.size() == 2)
			{
				const auto& capturedFirstLootbag =
					capturedFollowerState.nonPlayerStat.lootbags[0];
				const auto& capturedSecondLootbag =
					capturedFollowerState.nonPlayerStat.lootbags[1];
				EXPECT(capturedFirstLootbag.key == 500);
				EXPECT(capturedFirstLootbag.spawnX == 41);
				EXPECT(capturedFirstLootbag.spawnY == -17);
				EXPECT(capturedFirstLootbag.spawnedOnGround);
				EXPECT(capturedFirstLootbag.items.size() == 1);
				EXPECT(capturedFirstLootbag.items[0].uid == inventoryHelmet->uid);
				EXPECT(capturedFirstLootbag.items[0].ownerUid == 811);
				EXPECT(capturedFirstLootbag.items[0].interactNpcUid == 812);
				EXPECT(capturedSecondLootbag.key == 900);
				EXPECT(capturedSecondLootbag.spawnX == -23);
				EXPECT(capturedSecondLootbag.spawnY == 68);
				EXPECT(capturedSecondLootbag.looted);
				EXPECT(capturedSecondLootbag.items.size() == 2);
				EXPECT(capturedSecondLootbag.items[0].uid == voidChestBoots->uid);
				EXPECT(capturedSecondLootbag.items[1].uid == detachedWeapon->uid);
			}
			if (capturedFollowerState.nonPlayerStat.activeSpells.size() == 1)
			{
				const auto& capturedNonPlayerSpell =
					capturedFollowerState.nonPlayerStat.activeSpells.front();
				EXPECT(capturedNonPlayerSpell.id == nonPlayerFixtureEffect->ID);
				EXPECT(capturedNonPlayerSpell.casterUid == sourceEntity->getUID());
				EXPECT(capturedNonPlayerSpell.lifeTime == 29);
				EXPECT(!capturedNonPlayerSpell.elements.empty());
			}
			const Uint32 originalNonPlayerSpellNodeSize = nonPlayerFixtureNode->size;
			nonPlayerFixtureNode->size = 0;
			AutomatiaEvidence::EntityState invalidNonPlayerSpellNodeState;
			automatiaEvidenceCaptureNonPlayerStatForTesting(
				*sourceEntity, invalidNonPlayerSpellNodeState);
			EXPECT(!invalidNonPlayerSpellNodeState.nonPlayerStat.activeSpellsCaptureValid);
			EXPECT(!invalidNonPlayerSpellNodeState.nonPlayerStat.activeSpellsCaptureTruncated);
			nonPlayerFixtureNode->size = originalNonPlayerSpellNodeSize;
			const int originalNonPlayerNeedsDataFreed =
				nonPlayerFixtureEffect->needsDataFreed;
			nonPlayerFixtureEffect->needsDataFreed = 1;
			AutomatiaEvidence::EntityState unsupportedDynamicSpellDataState;
			automatiaEvidenceCaptureNonPlayerStatForTesting(
				*sourceEntity, unsupportedDynamicSpellDataState);
			EXPECT(!unsupportedDynamicSpellDataState.nonPlayerStat.activeSpellsCaptureValid);
			EXPECT(!unsupportedDynamicSpellDataState.nonPlayerStat.activeSpellsCaptureTruncated);
			nonPlayerFixtureEffect->needsDataFreed = originalNonPlayerNeedsDataFreed;
			if (nonPlayerFixtureEffect->elements.first
				&& nonPlayerFixtureEffect->elements.first->element)
			{
				auto* const channelElement = static_cast<spellElement_t*>(
					nonPlayerFixtureEffect->elements.first->element);
				const Sint32 originalChannelMana = channelElement->channeledMana;
				const bool originalFociSpell = channelElement->fociSpell;
				channelElement->channeledMana = 1;
				channelElement->fociSpell = false;
				AutomatiaEvidence::EntityState unsupportedNonPlayerChannelState;
				automatiaEvidenceCaptureNonPlayerStatForTesting(
					*sourceEntity, unsupportedNonPlayerChannelState);
				EXPECT(!unsupportedNonPlayerChannelState
					.nonPlayerStat.activeSpellsCaptureValid);
				channelElement->channeledMana = originalChannelMana;
				channelElement->fociSpell = originalFociSpell;
			}
			followerCaptureStat.player_lootbags.at(500).items[0].node =
				followerCaptureStat.inventory.first;
			AutomatiaEvidence::EntityState invalidLootbagNodeState;
			automatiaEvidenceCaptureNonPlayerStatForTesting(
				*sourceEntity, invalidLootbagNodeState);
			EXPECT(!invalidLootbagNodeState.nonPlayerStat.lootbagsCaptureValid);
			EXPECT(!invalidLootbagNodeState.nonPlayerStat.lootbagsCaptureTruncated);
			followerCaptureStat.player_lootbags.at(500).items[0].node = nullptr;
			EXPECT(capturedFollowerState.nonPlayerStat.ownedItemsCaptureValid);
			EXPECT(capturedFollowerState.nonPlayerStat.inventoryItemCount == 1);
			EXPECT(capturedFollowerState.nonPlayerStat.voidChestItemCount == 1);
			EXPECT(capturedFollowerState.nonPlayerStat.inventory.size() == 1);
			EXPECT(capturedFollowerState.nonPlayerStat.inventory[0].uid
				== inventoryHelmet->uid);
			EXPECT(capturedFollowerState.nonPlayerStat.voidChestInventory.size() == 1);
			EXPECT(capturedFollowerState.nonPlayerStat.voidChestInventory[0].uid
				== voidChestBoots->uid);
			EXPECT(capturedFollowerState.nonPlayerStat.detachedEquipment.size() == 1);
			EXPECT(capturedFollowerState.nonPlayerStat.detachedEquipment[0].uid
				== detachedWeapon->uid);
			EXPECT(capturedFollowerState.nonPlayerStat.equipmentBindings[0].container
				== AutomatiaEvidence::NonPlayerItemContainer::INVENTORY);
			EXPECT(capturedFollowerState.nonPlayerStat.equipmentBindings[0].ordinal == 0);
			EXPECT(capturedFollowerState.nonPlayerStat.equipmentBindings[3].container
				== AutomatiaEvidence::NonPlayerItemContainer::VOID_CHEST);
			EXPECT(capturedFollowerState.nonPlayerStat.equipmentBindings[5].container
				== AutomatiaEvidence::NonPlayerItemContainer::DETACHED_EQUIPMENT);
			EXPECT(capturedFollowerState.nonPlayerStat.equipmentBindings[5].ordinal == 0);
			// Equipment slots are independently destroyed by Stat. Reject aliases
			// rather than projecting one Item as multiply owned.
			followerCaptureStat.shield = detachedWeapon;
			AutomatiaEvidence::EntityState aliasedEquipmentState;
			automatiaEvidenceCaptureNonPlayerStatForTesting(
				*sourceEntity, aliasedEquipmentState);
			EXPECT(!aliasedEquipmentState.nonPlayerStat.ownedItemsCaptureValid);
			followerCaptureStat.shield = nullptr;

				std::unique_ptr<Stat> restoredNonPlayerStats;
				std::string nonPlayerStatRestoreError;
				auto candidateWireProjection = capturedFollowerState.nonPlayerStat;
				// The source fixture is a client replica, but this wire candidate models
				// the same bounded Stat value as an Entity-owned child.
				candidateWireProjection.source = "entity_child";
				AutomatiaEvidence::OwnedStatWireV1 candidateOwnedStatWire;
				decodedOwnedStatWireForCandidateReady =
					AutomatiaEvidence::makeOwnedStatWireV1(sourceEntity->getUID(),
						candidateWireProjection, candidateOwnedStatWire,
						nonPlayerStatRestoreError)
					&& AutomatiaEvidence::ownedStatWireV1FromJson(
						AutomatiaEvidence::ownedStatWireV1ToJson(candidateOwnedStatWire),
						decodedOwnedStatWireForCandidate, nonPlayerStatRestoreError)
					&& decodedOwnedStatWireForCandidate.ownerEntityUid
						== sourceEntity->getUID();
				EXPECT(decodedOwnedStatWireForCandidateReady);
				if (decodedOwnedStatWireForCandidateReady)
				{
					auto mismatchedOwnerWire = decodedOwnedStatWireForCandidate;
					++mismatchedOwnerWire.ownerEntityUid;
					std::unique_ptr<Stat> rejectedOwnerStats;
					EXPECT(!AutomatiaDetachedWorld::restoreOwnedStatWireV1ForTesting(
						mismatchedOwnerWire, *sourceEntity, rejectedOwnerStats,
						nonPlayerStatRestoreError));
					EXPECT(rejectedOwnerStats == nullptr);
					EXPECT(nonPlayerStatRestoreError.find("owner UID")
						!= std::string::npos);
				}
				EXPECT(AutomatiaDetachedWorld::restoreOwnedStatWireV1ForTesting(
					decodedOwnedStatWireForCandidate, *sourceEntity,
					restoredNonPlayerStats, nonPlayerStatRestoreError));
			EXPECT(restoredNonPlayerStats != nullptr);
			if (restoredNonPlayerStats)
			{
				const Stat& restoredStats = *restoredNonPlayerStats;
				std::unique_ptr<Stat> rolledBackNonPlayerStats;
				std::string rollbackError;
				EXPECT(!AutomatiaDetachedWorld::restoreNonPlayerStatProjectionForTesting(
					capturedFollowerState.nonPlayerStat, rolledBackNonPlayerStats,
					rollbackError, true));
				EXPECT(rolledBackNonPlayerStats == nullptr);
				EXPECT(rollbackError.find("injected failure before detached")
					!= std::string::npos);
				EXPECT(restoredStats.type == followerCaptureStat.type);
				EXPECT(restoredStats.sex == followerCaptureStat.sex);
				EXPECT(restoredStats.stat_appearance
					== followerCaptureStat.stat_appearance);
				EXPECT(restoredStats.HP == followerCaptureStat.HP);
				EXPECT(restoredStats.MAXHP == followerCaptureStat.MAXHP);
				EXPECT(restoredStats.OLDHP == followerCaptureStat.OLDHP);
				EXPECT(restoredStats.MP == followerCaptureStat.MP);
				EXPECT(restoredStats.MAXMP == followerCaptureStat.MAXMP);
				EXPECT(restoredStats.STR == followerCaptureStat.STR);
				EXPECT(restoredStats.DEX == followerCaptureStat.DEX);
				EXPECT(restoredStats.CON == followerCaptureStat.CON);
				EXPECT(restoredStats.INT == followerCaptureStat.INT);
				EXPECT(restoredStats.PER == followerCaptureStat.PER);
				EXPECT(restoredStats.CHR == followerCaptureStat.CHR);
				EXPECT(std::equal(std::begin(restoredStats.MISC_FLAGS),
					std::end(restoredStats.MISC_FLAGS),
					std::begin(followerCaptureStat.MISC_FLAGS)));
				EXPECT(std::equal(std::begin(restoredStats.PLAYER_LVL_STAT_BONUS),
					std::end(restoredStats.PLAYER_LVL_STAT_BONUS),
					std::begin(followerCaptureStat.PLAYER_LVL_STAT_BONUS)));
				EXPECT(std::equal(std::begin(restoredStats.PLAYER_LVL_STAT_TIMER),
					std::end(restoredStats.PLAYER_LVL_STAT_TIMER),
					std::begin(followerCaptureStat.PLAYER_LVL_STAT_TIMER)));
				EXPECT(restoredStats.monsterRangedAccuracy.lastTarget
					== followerCaptureStat.monsterRangedAccuracy.lastTarget);
				EXPECT(restoredStats.monsterRangedAccuracy.accuracy
					== followerCaptureStat.monsterRangedAccuracy.accuracy);
				EXPECT(restoredStats.monsterRangedAccuracy.lastTick
					== followerCaptureStat.monsterRangedAccuracy.lastTick);
				EXPECT(restoredStats.leader_uid == sourceEntity->getUID());
				EXPECT(restoredStats.poisonKiller == 0xF0000001U);
				EXPECT(restoredStats.killer_uid == 0xF0000002U);
				EXPECT(restoredStats.killer == KilledBy::MONSTER);
				EXPECT(restoredStats.killer_monster == Monster::HUMAN);
				EXPECT(restoredStats.itemLastDegradeTick
					== followerCaptureStat.itemLastDegradeTick);
				EXPECT(restoredStats.attributes == followerCaptureStat.attributes);
				EXPECT(restoredStats.killer_name == followerCaptureStat.killer_name);
				EXPECT(restoredStats.monster_sound == nullptr);

				EXPECT(restoredStats.inventory.size == 1);
				EXPECT(restoredStats.void_chest_inventory.size == 1);
				Item* const restoredHelmet = restoredStats.inventory.first
					? static_cast<Item*>(restoredStats.inventory.first->element) : nullptr;
				Item* const restoredBoots = restoredStats.void_chest_inventory.first
					? static_cast<Item*>(restoredStats.void_chest_inventory.first->element) : nullptr;
				EXPECT(restoredHelmet != nullptr);
				EXPECT(restoredBoots != nullptr);
				if (restoredHelmet && restoredBoots)
				{
					EXPECT(restoredHelmet->node == restoredStats.inventory.first);
					EXPECT(restoredHelmet->type == inventoryHelmet->type);
					EXPECT(restoredHelmet->uid == inventoryHelmet->uid);
					EXPECT(restoredBoots->node
						== restoredStats.void_chest_inventory.first);
					EXPECT(restoredBoots->type == voidChestBoots->type);
					EXPECT(restoredBoots->uid == voidChestBoots->uid);
					EXPECT(restoredStats.helmet == restoredHelmet);
					EXPECT(restoredStats.shoes == restoredBoots);
				}
				EXPECT(restoredStats.weapon != nullptr);
				if (restoredStats.weapon)
				{
					EXPECT(restoredStats.weapon->node == nullptr);
					EXPECT(restoredStats.weapon->type == detachedWeapon->type);
					EXPECT(restoredStats.weapon->uid == detachedWeapon->uid);
				}

				EXPECT(restoredStats.FOLLOWERS.size == 2);
				if (restoredStats.FOLLOWERS.first
					&& restoredStats.FOLLOWERS.first->next)
				{
					EXPECT(*static_cast<Uint32*>(
						restoredStats.FOLLOWERS.first->element) == 71);
					EXPECT(*static_cast<Uint32*>(
						restoredStats.FOLLOWERS.first->next->element) == 72);
				}
				EXPECT(restoredStats.player_lootbags.size() == 2);
				EXPECT(restoredStats.player_lootbags.at(500).items.size() == 1);
				EXPECT(restoredStats.player_lootbags.at(500).items[0].node == nullptr);
				EXPECT(restoredStats.player_lootbags.at(500).items[0].uid
					== inventoryHelmet->uid);
				EXPECT(restoredStats.player_lootbags.at(900).items.size() == 2);
				EXPECT(restoredStats.magic_effects.size == 1);
				if (restoredStats.magic_effects.first)
				{
					auto* const restoredSpell = static_cast<spell_t*>(
						restoredStats.magic_effects.first->element);
					EXPECT(restoredSpell != nullptr);
					if (restoredSpell)
					{
						EXPECT(restoredSpell->magic_effects_node
							== restoredStats.magic_effects.first);
					EXPECT(restoredSpell->ID == nonPlayerFixtureEffect->ID);
					EXPECT(restoredSpell->caster == sourceEntity->getUID());
					EXPECT(restoredSpell->life_time == 29);
					EXPECT(restoredSpell->elements.size
						== nonPlayerFixtureEffect->elements.size);
				}
				}

				// Production non-player capture requires defaultDeconstructor on
				// owned Item nodes. Re-capture the detached candidate through that
				// same path and compare all diagnostics, not only selected fields.
				const auto previousClientStats = sourceEntity->clientStats;
				sourceEntity->clientStats = restoredNonPlayerStats.get();
				AutomatiaEvidence::EntityState recapturedNonPlayerState;
				automatiaEvidenceCaptureNonPlayerStatForTesting(
					*sourceEntity, recapturedNonPlayerState);
				sourceEntity->clientStats = previousClientStats;
				EXPECT(recapturedNonPlayerState.nonPlayerStat.present);
				EXPECT(recapturedNonPlayerState.nonPlayerStat.ownedItemsCaptureValid);
				EXPECT(recapturedNonPlayerState.nonPlayerStat.activeSpellsCaptureValid);
				AutomatiaEvidence::Snapshot expectedRoundTrip;
				expectedRoundTrip.entities.push_back(capturedFollowerState);
				AutomatiaEvidence::Snapshot actualRoundTrip;
				actualRoundTrip.entities.push_back(recapturedNonPlayerState);
					EXPECT(AutomatiaEvidence::canonicalDiagnosticsToJson(
						expectedRoundTrip,
						AutomatiaEvidence::SnapshotPhase::CHECKPOINT_BOUNDARY)
						== AutomatiaEvidence::canonicalDiagnosticsToJson(
							actualRoundTrip,
							AutomatiaEvidence::SnapshotPhase::CHECKPOINT_BOUNDARY));

					// Exercise the production Entity-owned Stat child contract as a
					// detached fixture only. The node becomes the sole Stat owner and
					// is removed through the real statDeconstructor after capture.
					EXPECT(sourceEntity->children.size == 0);
					if (sourceEntity->children.size == 0)
					{
						const auto previousMultiplayerMode = multiplayer;
						Stat* const previousClientStats = sourceEntity->clientStats;
						multiplayer = SERVER;
						sourceEntity->clientStats = nullptr;
						node_t* const sentinel =
							list_AddNodeFirst(&sourceEntity->children);
						EXPECT(sentinel != nullptr);
						if (sentinel)
						{
							sentinel->element = nullptr;
							sentinel->deconstructor = &emptyDeconstructor;
							sentinel->size = 0;
							node_t* const statNode =
								list_AddNodeLast(&sourceEntity->children);
							EXPECT(statNode != nullptr);
							if (statNode)
							{
								statNode->element = restoredNonPlayerStats.release();
								statNode->deconstructor = &statDeconstructor;
								statNode->size = sizeof(Stat*);
								AutomatiaEvidence::EntityState entityOwnedState;
								automatiaEvidenceCaptureNonPlayerStatForTesting(
									*sourceEntity, entityOwnedState);
								EXPECT(entityOwnedState.nonPlayerStat.present);
								EXPECT(entityOwnedState.nonPlayerStat.source
									== "entity_child");
								EXPECT(entityOwnedState.nonPlayerStat.ownedItemsCaptureValid);
								AutomatiaEvidence::OwnedStatWireV1 recapturedOwnedStatWire;
								std::string recapturedOwnedStatWireError;
								EXPECT(AutomatiaEvidence::makeOwnedStatWireV1(
									sourceEntity->getUID(), entityOwnedState.nonPlayerStat,
									recapturedOwnedStatWire, recapturedOwnedStatWireError));
								EXPECT(AutomatiaEvidence::ownedStatWireV1ToJson(recapturedOwnedStatWire)
									== AutomatiaEvidence::ownedStatWireV1ToJson(
										candidateOwnedStatWire));
								AutomatiaEvidence::EntityState expectedEntityOwnedState =
									capturedFollowerState;
								expectedEntityOwnedState.nonPlayerStat.source = "entity_child";
								AutomatiaEvidence::Snapshot expectedEntityOwnedRoundTrip;
								expectedEntityOwnedRoundTrip.entities.push_back(
									expectedEntityOwnedState);
								AutomatiaEvidence::Snapshot actualEntityOwnedRoundTrip;
								actualEntityOwnedRoundTrip.entities.push_back(
									entityOwnedState);
								EXPECT(AutomatiaEvidence::canonicalDiagnosticsToJson(
									expectedEntityOwnedRoundTrip,
									AutomatiaEvidence::SnapshotPhase::CHECKPOINT_BOUNDARY)
								== AutomatiaEvidence::canonicalDiagnosticsToJson(
									actualEntityOwnedRoundTrip,
									AutomatiaEvidence::SnapshotPhase::CHECKPOINT_BOUNDARY));
								EXPECT(statNode->deconstructor == &statDeconstructor);
								list_RemoveNode(statNode);
							}
							list_RemoveNode(sentinel);
						}
						sourceEntity->clientStats = previousClientStats;
						multiplayer = previousMultiplayerMode;
					}
				}

			auto malformedNonPlayerProjection =
				capturedFollowerState.nonPlayerStat;
			malformedNonPlayerProjection.activeSpellsCaptureValid = false;
			std::unique_ptr<Stat> rejectedNonPlayerStats;
			EXPECT(!AutomatiaDetachedWorld::restoreNonPlayerStatProjectionForTesting(
				malformedNonPlayerProjection, rejectedNonPlayerStats,
				nonPlayerStatRestoreError));
			EXPECT(rejectedNonPlayerStats == nullptr);
			auto forgedCompleteNonPlayerProjection =
				capturedFollowerState.nonPlayerStat;
			forgedCompleteNonPlayerProjection.complete = true;
			EXPECT(!AutomatiaDetachedWorld::restoreNonPlayerStatProjectionForTesting(
				forgedCompleteNonPlayerProjection, rejectedNonPlayerStats,
				nonPlayerStatRestoreError));
			EXPECT(rejectedNonPlayerStats == nullptr);

			node_t* const inventoryItemNode = followerCaptureStat.inventory.first;
			if (inventoryItemNode)
			{
				const Uint32 originalNodeSize = inventoryItemNode->size;
				inventoryItemNode->size = 0;
				AutomatiaEvidence::EntityState invalidOwnedItemState;
				automatiaEvidenceCaptureNonPlayerStatForTesting(
					*sourceEntity, invalidOwnedItemState);
				EXPECT(!invalidOwnedItemState.nonPlayerStat.ownedItemsCaptureValid);
				inventoryItemNode->size = originalNodeSize;
			}
			followerCaptureStat.itemLastDegradeTick.emplace(
				static_cast<ItemType>(NUMITEMS), 107);
			AutomatiaEvidence::EntityState invalidItemTypeState;
			automatiaEvidenceCaptureNonPlayerStatForTesting(
				*sourceEntity, invalidItemTypeState);
			EXPECT(!invalidItemTypeState.nonPlayerStat.itemLastDegradeTicksCaptureValid);
			EXPECT(invalidItemTypeState.nonPlayerStat.itemLastDegradeTicksCaptureTruncated);
			EXPECT(invalidItemTypeState.nonPlayerStat.itemLastDegradeTicks.empty());
			followerCaptureStat.itemLastDegradeTick.erase(
				static_cast<ItemType>(NUMITEMS));
			followerCaptureStat.itemLastDegradeTick.clear();
			for (int itemType = 0; itemType <= NUMITEMS; ++itemType)
			{
				followerCaptureStat.itemLastDegradeTick.emplace(
					static_cast<ItemType>(itemType),
					static_cast<Uint32>(itemType));
			}
			AutomatiaEvidence::EntityState oversizedItemTypeState;
			automatiaEvidenceCaptureNonPlayerStatForTesting(
				*sourceEntity, oversizedItemTypeState);
			EXPECT(!oversizedItemTypeState.nonPlayerStat.itemLastDegradeTicksCaptureValid);
			EXPECT(oversizedItemTypeState.nonPlayerStat.itemLastDegradeTicksCaptureTruncated);
			EXPECT(oversizedItemTypeState.nonPlayerStat.itemLastDegradeTicks.empty());
			followerCaptureStat.itemLastDegradeTick.clear();
			node_t* const firstFollower = followerCaptureStat.FOLLOWERS.first;
			node_t* const secondFollower = firstFollower ? firstFollower->next : nullptr;
			if (secondFollower)
			{
				const Uint32 originalSize = secondFollower->size;
				secondFollower->size = 0;
				AutomatiaEvidence::EntityState invalidSizeState;
				automatiaEvidenceCaptureNonPlayerStatForTesting(
					*sourceEntity, invalidSizeState);
				EXPECT(!invalidSizeState.nonPlayerStat.followerUidsCaptureValid);
				EXPECT(invalidSizeState.nonPlayerStat.followerUids.empty());
				secondFollower->size = originalSize;
				secondFollower->prev = nullptr;
				AutomatiaEvidence::EntityState invalidLinksState;
				automatiaEvidenceCaptureNonPlayerStatForTesting(
					*sourceEntity, invalidLinksState);
				EXPECT(!invalidLinksState.nonPlayerStat.followerUidsCaptureValid);
				EXPECT(invalidLinksState.nonPlayerStat.followerUids.empty());
				secondFollower->prev = firstFollower;
				const Uint32 originalFollowerCount =
					followerCaptureStat.FOLLOWERS.size;
				followerCaptureStat.FOLLOWERS.size = 65537;
				AutomatiaEvidence::EntityState oversizedFollowerState;
				automatiaEvidenceCaptureNonPlayerStatForTesting(
					*sourceEntity, oversizedFollowerState);
				EXPECT(!oversizedFollowerState.nonPlayerStat.followerUidsCaptureValid);
				EXPECT(oversizedFollowerState.nonPlayerStat.followerUidsCaptureTruncated);
				EXPECT(oversizedFollowerState.nonPlayerStat.followerUids.empty());
				followerCaptureStat.FOLLOWERS.size = originalFollowerCount;
			}
			sourceEntity->clientStats = previousClientStats;
			multiplayer = previousMultiplayerMode;
		}
		sourceStat->monsterRangedAccuracy.lastTarget = playerRangedAccuracyLastTarget;
		sourceStat->monsterRangedAccuracy.accuracy = playerRangedAccuracy;
		sourceStat->monsterRangedAccuracy.lastTick = playerRangedAccuracyLastTick;
		runtimeIdentityEntity->addToWorldUIList(&sourceWorldUI);
        runtimeIdentityEntity->persistentID = 0;
        runtimeIdentityEntity->playableFloor = 2;
        runtimeIdentityEntity->authoredMapLayer = 0;
        runtimeIdentityEntity->spatialRevision = UINT64_C(0x123456789);
        runtimeIdentityEntity->followerVerticalNavigationActive = true;
        runtimeIdentityEntity->hostileVerticalNavigationActive = true;
        runtimeIdentityEntity->hostileVerticalNavigationTarget = sourceEntity->getUID();
        runtimeIdentityEntity->playableZStairTraversalActive = true;
        runtimeIdentityEntity->persistentDynamicMonster = true;
        runtimeIdentityEntity->ranbehavior = true;
        runtimeIdentityEntity->authoredItemStableID = "custom-item:fixture:blue-sword";
        runtimeIdentityEntity->playableFloorTransitionEnabled = true;
        runtimeIdentityEntity->playableFloorTransitionDestination = 2;
        runtimeIdentityEntity->playableFloorTransitionTargetPersistentID = 941;
        runtimeIdentityEntity->verticalLayerTransitionDelta = 1;
        runtimeIdentityEntity->verticalLayerTransitionModel = 702;
        runtimeIdentityEntity->verticalLayerTransitionRotation = 3;
        runtimeIdentityEntity->verticalLayerTransitionYawDegrees = 90;
        runtimeIdentityEntity->verticalLayerTransitionScalePercent = 125;
        runtimeIdentityEntity->verticalLayerTransitionPitch = 4;
        runtimeIdentityEntity->verticalLayerTransitionRoll = -5;
        runtimeIdentityEntity->lerpPreviousState.x.acceleration = 0.125;
        runtimeIdentityEntity->lerpPreviousState.x.velocity = -0.25;
        runtimeIdentityEntity->lerpPreviousState.x.position = 4.5;
        runtimeIdentityEntity->lerpCurrentState.yaw.velocity = 0.375;
        runtimeIdentityEntity->lerpRenderState.roll.position = -1.75;
        runtimeIdentityEntity->lerp_ox = 2.125;
        runtimeIdentityEntity->lerp_oy = -3.25;
        runtimeIdentityEntity->bNeedsRenderPositionInit = false;
        runtimeIdentityEntity->bUseRenderInterpolation = true;
        runtimeIdentityEntity->ticks = 37;
        runtimeIdentityEntity->x = 2.75;
        runtimeIdentityEntity->y = 6.5;
        runtimeIdentityEntity->z = 1.25;
        runtimeIdentityEntity->skill[0] = 30;
        runtimeIdentityEntity->vel_x = 8.0;
        runtimeIdentityEntity->vel_y = 0.5;
        runtimeIdentityEntity->vel_z = 0.25;
        const std::array<std::uint8_t, 8> runtimeIdentitySeed{{3, 6, 9, 12, 15, 18, 21, 24}};
        runtimeIdentityRng.seedBytes(runtimeIdentitySeed.data(), runtimeIdentitySeed.size());
        std::array<std::uint8_t, 3> consumedRuntimeBytes{};
		runtimeIdentityRng.getBytes(consumedRuntimeBytes.data(), consumedRuntimeBytes.size());
		runtimeIdentityEntity->entity_rng = new BaronyRNG(runtimeIdentityRng);
		EXPECT(sourceTileIndex->addEntity(*sourceEntity) != nullptr);
		EXPECT(sourceTileIndex->addEntity(*runtimeIdentityEntity) != nullptr);

        sourcePlayer = std::make_unique<Player>(0, false,
            Player::DetachedCandidateTag{});
        sourcePlayer->bControlEnabled = false;
        sourcePlayer->shootmode = true;
        sourcePlayer->movement.restoreRuntimeState({PI * 0.375, 563, true});
        sourcePlayer->settings.quickTurnDirection = -1;
        sourcePlayer->settings.quickTurnSpeed = static_cast<real_t>(PI / 12);
        sourcePlayer->hotbar.magicHotbarActive = true;
        sourcePlayer->hotbar.magicHotbarToggleLatched = true;
        sourcePlayer->hotbar.magicHotbarSelectedSlot = 6;
        sourcePlayer->hotbar.normalHotbarSelectedSlot = 2;
        if (!sourcePlayer->attachDetachedCandidateEntity(sourceEntity)
            || !sourcePlayer->setWorldInstance(map.filename,
                "phase3e_fixture"))
        {
            std::cerr << "real production Player could not bind fixture Entity/map\n";
            return false;
        }
        sourcePlayer->player_last_x = sourceEntity->x;
        sourcePlayer->player_last_y = sourceEntity->y;
        sourcePlayer->player_last_x -= 0.25;
        sourcePlayer->player_last_y += 0.5;
        sourcePlayer->was_connected_to_game = true;
        sourcePlayer->bSplitscreen = true;
        sourcePlayer->mechanics.sustainedSpellMPUsedSorcery = 13;
        sourcePlayer->mechanics.sustainedSpellMPUsedMysticism = 17;
        sourcePlayer->mechanics.sustainedSpellMPUsedThaumaturgy = 19;
        sourcePlayer->mechanics.baseSpellMPUsedSorcery = 23;
        sourcePlayer->mechanics.baseSpellMPUsedMysticism = 29;
        sourcePlayer->mechanics.baseSpellMPUsedThaumaturgy = 31;
        sourcePlayer->mechanics.sustainedSpellIDCounter[SPELL_LIGHT] = 47.5;
        sourcePlayer->mechanics.baseSpellLevelUpProcs[SPELL_LIGHT] = 3;
        sourcePlayer->mechanics.escalatingSpellRngRolls[SPELL_LIGHT] = 4;

        // Source capture uses actual production objects exposed through the
        // engine's ordinary lookup arrays. Candidate staging must not alter them.
        players[0] = sourcePlayer.get();
        stats[0] = sourceStat.get();
        EXPECT(sourceEntity->getStats() == sourceStat.get());

	    // Use a production spell definition and production deep-copy helper so
	    // the capture fixture exercises real nested ownership and list backlinks.
	    spell_t* const activeEffect = copySpell(slowSpellDefinition->second);
	    EXPECT(activeEffect != nullptr);
	    if (!activeEffect)
	    {
			std::cerr << "production Spell clone allocation failed\n";
			return false;
	    }
		activeEffect->caster = sourceEntity->getUID();
		activeEffect->life_time = 23;
		activeEffect->distance = 4.25;
		activeEffect->distance_mult = 1.5;
		activeEffect->cast_time = 2.75;
		node_t* const activeEffectNode = list_AddNodeLast(&sourceStat->magic_effects);
		EXPECT(activeEffectNode != nullptr);
		if (!activeEffectNode)
		{
			spellDeconstructor(activeEffect);
			return false;
		}
		activeEffectNode->element = activeEffect;
		activeEffectNode->size = sizeof(spell_t);
		activeEffectNode->deconstructor = &spellDeconstructor;
		activeEffect->magic_effects_node = activeEffectNode;
		auto& compendiumProgress = sourcePlayer->compendiumProgress;
		compendiumProgress.itemEvents["captured-item-events"][17] = 3;
		compendiumProgress.floorEvents[-2]["captured-floor-events"][23] = 5;
		compendiumProgress.playerDistAccum = 0.375;
		compendiumProgress.playerSneakTime = 29;
		compendiumProgress.playerAliveTimeMoving = 31;
		compendiumProgress.playerAliveTimeStopped = 37;
		compendiumProgress.playerAliveTimeTotal = 41;
		compendiumProgress.playerGameTimeTotal = 43;
		compendiumProgress.playerEquipSlotTime[TOOL_DUCK] = 47;
		compendiumProgress.allyTimeSpent[GYROBOT] = 53;
		AutomatiaEvidence::PlayerState activeEffectProjection;
		std::string activeEffectError;
		EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
			*sourcePlayer, *sourceStat, activeEffectProjection,
			activeEffectError));
		EXPECT(activeEffectProjection.runtimeStat.complete);
		EXPECT(activeEffectProjection.runtimeStat.activeSpells.size() == 1);
		EXPECT(activeEffectProjection.compendiumProgress.complete);
		EXPECT(activeEffectProjection.compendiumProgress.itemEvents
			== compendiumProgress.itemEvents);
		EXPECT(activeEffectProjection.compendiumProgress.floorEvents
			== compendiumProgress.floorEvents);
		EXPECT(activeEffectProjection.compendiumProgress.playerDistAccum
			== compendiumProgress.playerDistAccum);
		EXPECT(activeEffectProjection.compendiumProgress.playerSneakTime
			== compendiumProgress.playerSneakTime);
		EXPECT(activeEffectProjection.compendiumProgress.playerAliveTimeMoving
			== compendiumProgress.playerAliveTimeMoving);
		EXPECT(activeEffectProjection.compendiumProgress.playerAliveTimeStopped
			== compendiumProgress.playerAliveTimeStopped);
		EXPECT(activeEffectProjection.compendiumProgress.playerAliveTimeTotal
			== compendiumProgress.playerAliveTimeTotal);
		EXPECT(activeEffectProjection.compendiumProgress.playerGameTimeTotal
			== compendiumProgress.playerGameTimeTotal);
		EXPECT(activeEffectProjection.compendiumProgress.playerEquipSlotTime
			== compendiumProgress.playerEquipSlotTime);
		EXPECT(activeEffectProjection.compendiumProgress.allyTimeSpent
			== compendiumProgress.allyTimeSpent);
		if (activeEffectProjection.runtimeStat.activeSpells.size() == 1)
		{
			const auto& capturedSpell =
				activeEffectProjection.runtimeStat.activeSpells.front();
			EXPECT(capturedSpell.id == activeEffect->ID);
			EXPECT(capturedSpell.casterUid == sourceEntity->getUID());
			EXPECT(capturedSpell.lifeTime == 23);
			EXPECT(capturedSpell.distance == 4.25);
			EXPECT(!capturedSpell.elements.empty());
		}

		// Stat-owned inventory and void-chest Items must point back to their
		// containing list nodes before a pointer-free projection is captured.
		Item* const backlinkFixtureItem = newItem(
			TOOL_BOMB, WORN, 0, 1, 0, true, &sourceStat->inventory);
		EXPECT(backlinkFixtureItem != nullptr);
		if (backlinkFixtureItem)
		{
			node_t* const backlinkFixtureNode = backlinkFixtureItem->node;
			backlinkFixtureItem->node = nullptr;
			AutomatiaEvidence::PlayerState rejectedInventoryBacklink;
			std::string rejectedInventoryBacklinkError;
			EXPECT(!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
				*sourcePlayer, *sourceStat, rejectedInventoryBacklink,
				rejectedInventoryBacklinkError));
			EXPECT(rejectedInventoryBacklinkError.find("Item backlink")
				!= std::string::npos);
			backlinkFixtureItem->node = backlinkFixtureNode;
			list_RemoveNode(backlinkFixtureNode);
		}

		if (voidChestItem && voidChestItem->node)
		{
			node_t* const voidChestNode = voidChestItem->node;
			voidChestItem->node = nullptr;
			AutomatiaEvidence::PlayerState rejectedVoidChestBacklink;
			std::string rejectedVoidChestBacklinkError;
			EXPECT(!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
				*sourcePlayer, *sourceStat, rejectedVoidChestBacklink,
				rejectedVoidChestBacklinkError));
			EXPECT(rejectedVoidChestBacklinkError.find("Item backlink")
				!= std::string::npos);
			voidChestItem->node = voidChestNode;
		}

		// A channeled element additionally owns process-global sustain state.

		// That ownership is not serialized or synthesized by detached restore.
		spell_t* const unsupportedChannelledSpell =
			copySpell(slowSpellDefinition->second);
		EXPECT(unsupportedChannelledSpell != nullptr);
		if (unsupportedChannelledSpell)
		{
			EXPECT(unsupportedChannelledSpell->elements.first != nullptr);
			if (unsupportedChannelledSpell->elements.first)
			{
				auto* const root = static_cast<spellElement_t*>(
					unsupportedChannelledSpell->elements.first->element);
				root->channeledMana = 1;
				root->fociSpell = false;
			}
			node_t* const unsupportedNode =
				list_AddNodeLast(&sourceStat->magic_effects);
			EXPECT(unsupportedNode != nullptr);
			if (unsupportedNode)
			{
				unsupportedNode->element = unsupportedChannelledSpell;
				unsupportedNode->size = sizeof(spell_t);
				unsupportedNode->deconstructor = &spellDeconstructor;
				unsupportedChannelledSpell->magic_effects_node = unsupportedNode;
				AutomatiaEvidence::PlayerState rejectedChannelledProjection;
				std::string rejectedChannelledError;
				EXPECT(!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
					*sourcePlayer, *sourceStat, rejectedChannelledProjection,
					rejectedChannelledError));
				EXPECT(rejectedChannelledError.find("channelled Spell")
					!= std::string::npos);
				list_RemoveNode(unsupportedNode);
			}
			else
			{
				spellDeconstructor(unsupportedChannelledSpell);
			}
		}

		// A process-global channelled Spell can exist without being linked from
		// this Stat's magic_effects list. Full-state capture must still reject it,
		// rather than silently producing a partial schema-22 snapshot.
		list_t& globalChannelledList = channeledSpells[0];
		EXPECT(globalChannelledList.size == 0
			&& globalChannelledList.first == nullptr
			&& globalChannelledList.last == nullptr);
		if (globalChannelledList.size == 0 && !globalChannelledList.first
			&& !globalChannelledList.last)
		{
			spell_t* const globalOnlyChannelledSpell =
				copySpell(slowSpellDefinition->second);
			EXPECT(globalOnlyChannelledSpell != nullptr);
			if (globalOnlyChannelledSpell)
			{
				if (globalOnlyChannelledSpell->elements.first)
				{
					auto* const root = static_cast<spellElement_t*>(
						globalOnlyChannelledSpell->elements.first->element);
					root->channeledMana = 1;
					root->fociSpell = false;
				}
				node_t* const globalNode = list_AddNodeLast(&globalChannelledList);
				EXPECT(globalNode != nullptr);
				if (globalNode)
				{
					globalNode->element = globalOnlyChannelledSpell;
					globalNode->size = sizeof(spell_t);
					globalNode->deconstructor = &emptyDeconstructor;
					globalOnlyChannelledSpell->sustain_node = globalNode;
					AutomatiaEvidence::PlayerState rejectedGlobalChannelledProjection;
					std::string rejectedGlobalChannelledError;
					EXPECT(!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
						*sourcePlayer, *sourceStat, rejectedGlobalChannelledProjection,
						rejectedGlobalChannelledError));
					EXPECT(rejectedGlobalChannelledError.find(
						"Player channelled Spell")
						!= std::string::npos);
					globalOnlyChannelledSpell->sustain_node = nullptr;
					list_RemoveNode(globalNode);
					spellDeconstructor(globalOnlyChannelledSpell);
				}
				else
				{
					spellDeconstructor(globalOnlyChannelledSpell);
				}
			}
		}

		node_t orphanedMagicEffectTail{};
        node_t* const priorMagicEffectTail = sourceStat->magic_effects.last;
        sourceStat->magic_effects.last = &orphanedMagicEffectTail;
        AutomatiaEvidence::PlayerState malformedEffectProjection;
        std::string malformedEffectError;
        EXPECT(!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
            *sourcePlayer, *sourceStat, malformedEffectProjection,
            malformedEffectError));
        EXPECT(malformedEffectError.find("active Spell") != std::string::npos);
        sourceStat->magic_effects.last = priorMagicEffectTail;

		AutomatiaRuntimeGraph::Json graph;
		AutomatiaRuntimeGraph::Json callbackLightGraph;
        list_t foreignCreatureList{};
        runtimeIdentityEntity->addToCreatureList(&foreignCreatureList);
        AutomatiaRuntimeGraph::Json invalidCreatureOwnership;
        std::string invalidCreatureError;
        EXPECT(!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
            "player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
            sourceEntity->getUID(), entity_uids, itemuids,
            invalidCreatureOwnership, invalidCreatureError));
        EXPECT(invalidCreatureError.find("creature-list ownership")
            != std::string::npos);
        runtimeIdentityEntity->addToCreatureList(&sourceCreatures);
        EXPECT(foreignCreatureList.size == 0);
        EXPECT(sourcePlayer->setWorldInstance(map.filename, "different_fixture"));
        AutomatiaRuntimeGraph::Json wrongInstanceGraph;
        std::string wrongInstanceError;
        EXPECT(!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
            "player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
            sourceEntity->getUID(), entity_uids, itemuids,
            wrongInstanceGraph, wrongInstanceError));
        EXPECT(wrongInstanceError.find("captured map identity") != std::string::npos);
        EXPECT(sourcePlayer->setWorldInstance(map.filename, "phase3e_fixture"));
        sourcePlayer->worldInstance.revision = 7;
        runtimeIdentityEntity->behavior = &unsupportedFixtureBehavior;
        AutomatiaRuntimeGraph::Json unsupportedBehaviorGraph;
        std::string unsupportedBehaviorError;
        EXPECT(!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
            "player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
            sourceEntity->getUID(), entity_uids, itemuids,
            unsupportedBehaviorGraph, unsupportedBehaviorError));
        EXPECT(unsupportedBehaviorError.find("behavior is not supported")
            != std::string::npos);
        EXPECT(lightSourceTagForName("magic_light") == LIGHT_SOURCE_MAGIC_LIGHT);
        EXPECT(lightSourceTagForName("magic_light_flicker")
            == LIGHT_SOURCE_MAGIC_LIGHT_FLICKER);
        EXPECT(lightSourceTagForName("magic_shade") == LIGHT_SOURCE_MAGIC_SHADE);
        EXPECT(lightSourceTagForName("magic_shade_flicker")
            == LIGHT_SOURCE_MAGIC_SHADE_FLICKER);
        EXPECT(lightSourceNameForTag(LIGHT_SOURCE_MAGIC_LIGHT)
            && std::string(lightSourceNameForTag(LIGHT_SOURCE_MAGIC_LIGHT))
                == "magic_light");
        EXPECT(lightSourceNameForTag(LIGHT_SOURCE_MAGIC_LIGHT_FLICKER)
            && std::string(lightSourceNameForTag(
                LIGHT_SOURCE_MAGIC_LIGHT_FLICKER)) == "magic_light_flicker");
        EXPECT(lightSourceNameForTag(LIGHT_SOURCE_MAGIC_SHADE)
            && std::string(lightSourceNameForTag(LIGHT_SOURCE_MAGIC_SHADE))
                == "magic_shade");
        EXPECT(lightSourceNameForTag(LIGHT_SOURCE_MAGIC_SHADE_FLICKER)
            && std::string(lightSourceNameForTag(
                LIGHT_SOURCE_MAGIC_SHADE_FLICKER)) == "magic_shade_flicker");
		EXPECT(lightSourceTagForName("assist_shrine")
			== LIGHT_SOURCE_ASSIST_SHRINE);
		EXPECT(lightSourceNameForTag(LIGHT_SOURCE_ASSIST_SHRINE)
			&& std::string(lightSourceNameForTag(LIGHT_SOURCE_ASSIST_SHRINE))
				== "assist_shrine");
        EXPECT(lightSourceNameForTag(LIGHT_SOURCE_UNKNOWN) == nullptr);
        EXPECT(lightSourceTagForName("unsupported_magic_light")
            == LIGHT_SOURCE_UNKNOWN);
        runtimeIdentityEntity->behavior = &actMagiclightBall;
        AutomatiaRuntimeGraph::Json unsupportedMagicLightGraph;
        std::string unsupportedMagicLightError;
        EXPECT(!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
            "player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
            sourceEntity->getUID(), entity_uids, itemuids,
            unsupportedMagicLightGraph, unsupportedMagicLightError));
        EXPECT(unsupportedMagicLightError.find("live actMagiclightBall callback")
            != std::string::npos);
        EXPECT(unsupportedMagicLightError.find("slot-0 Player caster")
            != std::string::npos);
        EXPECT(unsupportedMagicLightError.find(
            "owned authored Light") != std::string::npos);
        EXPECT(unsupportedMagicLightError.find(
            "network roles remain unsupported")
            != std::string::npos);
        EXPECT(unsupportedMagicLightError.find("intro state") == std::string::npos);
        EXPECT(unsupportedMagicLightError.find(
            "map-affine geometry")
            != std::string::npos);
        EXPECT(unsupportedMagicLightError.find(
            "single-player SPELL_LIGHT state") != std::string::npos);
        EXPECT(unsupportedMagicLightError.find(
            "network roles remain unsupported") != std::string::npos);
        EXPECT(unsupportedMagicLightError.find(
            "allocations that become unowned") == std::string::npos);
        EXPECT(unsupportedMagicLightError.find("owned authored Light")
            != std::string::npos);
		runtimeIdentityEntity->behavior = &actFlame;

		// HUD callbacks now have graph identities, but still fail closed when a
		// cleanly registered callback violates its Player-owner or reciprocal
		// weapon/arm link. Reuse the fixture's unindexed, resource-free bodypart
		// so the test reaches the ownership validation rather than process-local
		// RNG, creature, UI, or deferred-deletion checks.
		Entity* malformedHudEntity = bodypartTargetEntity;
		EXPECT(malformedHudEntity != nullptr && malformedHudEntity->mynode != nullptr);
		if (malformedHudEntity && malformedHudEntity->mynode)
		{
			malformedHudEntity->skill[2] = 0;
			malformedHudEntity->skill[11] = 0;
		auto expectMalformedHudCallbackRejected = [&](auto callback,
			const char* expectedError)
		{
			malformedHudEntity->behavior = callback;
			const Uint32 savedParent = malformedHudEntity->parent;
			if (callback != &actHudWeapon && callback != &actHudArm)
			{
				malformedHudEntity->parent = sourceEntity->getUID();
			}
			AutomatiaRuntimeGraph::Json rejectedHudGraph;
			std::string rejectedHudError;
			const bool capturedHudGraph =
				AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
					"player-stat-fixture.lmp#phase3e_fixture",
					sourceStat->inventory, sourceEntity->getUID(), entity_uids,
					itemuids, rejectedHudGraph, rejectedHudError);
			malformedHudEntity->parent = savedParent;
			EXPECT(!capturedHudGraph);
			if (capturedHudGraph || rejectedHudError.find(expectedError) == std::string::npos)
			{
				std::cerr << "malformed HUD callback rejection mismatch: expected '"
					<< expectedError << "', got '" << rejectedHudError << "'\n";
			}
			EXPECT(rejectedHudError.find(expectedError) != std::string::npos);
		};
		expectMalformedHudCallbackRejected(&actHudWeapon,
			"HUD weapon/arm callback has an invalid reciprocal parent UID");
		expectMalformedHudCallbackRejected(&actHudArm,
			"HUD weapon/arm callback has an invalid reciprocal parent UID");
		expectMalformedHudCallbackRejected(&actHudShield,
			"HUD callback companion must use its Player-slot binding without an Entity parent UID");
		expectMalformedHudCallbackRejected(&actHudAdditional,
			"HUD callback companion must use its Player-slot binding without an Entity parent UID");
		expectMalformedHudCallbackRejected(&actHudArrowModel,
			"HUD callback companion must use its Player-slot binding without an Entity parent UID");
		expectMalformedHudCallbackRejected(&actHudAdditional2,
			"HUD callback companion must use its Player-slot binding without an Entity parent UID");
		expectMalformedHudCallbackRejected(&actLeftHandMagic,
			"HUD callback companion must use its Player-slot binding without an Entity parent UID");
		expectMalformedHudCallbackRejected(&actRightHandMagic,
			"HUD callback companion must use its Player-slot binding without an Entity parent UID");
		expectMalformedHudCallbackRejected(&actMagicRangefinder,
			"HUD callback companion must use its Player-slot binding without an Entity parent UID");
			malformedHudEntity->behavior = &actFlame;
		}
		runtimeIdentityEntity->behavior = &actPlayerLimb;
		AutomatiaRuntimeGraph::Json unsupportedHudLimbGraph;
		std::string unsupportedHudLimbError;
		EXPECT(!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
			"player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
			sourceEntity->getUID(), entity_uids, itemuids,
			unsupportedHudLimbGraph, unsupportedHudLimbError));
		EXPECT(unsupportedHudLimbError.find("actPlayerLimb") != std::string::npos);
		runtimeIdentityEntity->behavior = &actFlame;

		// The real callback deletes malformed Lightballs with no source Spell.
		// Verify that both the empty-child and null-child paths release the owned
		// production Light and reverse its actual map-lightmap contribution.
		if (lightDefs.find("magic_light") != lightDefs.end())
		{
			// The first production lightmap access lazily allocates the active-map
			// buffers. Establish that map-owned cache before measuring whether the
			// Light's contribution is removed, so allocation is not mistaken for a
			// leaked illumination contribution.
			for (int index = 0; index <= MAXPLAYERS; ++index)
			{
				(void)lightmapForPlayableFloor(index, DEFAULT_PLAYABLE_FLOOR,
					map.width, map.height);
				(void)lightmapSmoothedForPlayableFloor(index,
					DEFAULT_PLAYABLE_FLOOR, map.width, map.height);
			}
			auto captureLightmaps = []()
			{
				std::array<std::vector<vec4_t>, MAXPLAYERS + 1> captured;
				for (std::size_t index = 0; index < captured.size(); ++index)
				{
					captured[index] = lightmaps[index];
				}
				return captured;
			};
			auto compareLightmaps = [](const auto& expected)
			{
				bool equal = true;
				double maxDelta = 0.0;
				for (std::size_t index = 0; index < expected.size(); ++index)
				{
					if (lightmaps[index].size() != expected[index].size())
					{
						equal = false;
						continue;
					}
					for (std::size_t pixel = 0; pixel < expected[index].size(); ++pixel)
					{
						const vec4_t& actual = lightmaps[index][pixel];
						const vec4_t& prior = expected[index][pixel];
						for (const auto delta : {std::abs(actual.x - prior.x),
							std::abs(actual.y - prior.y), std::abs(actual.z - prior.z),
							std::abs(actual.w - prior.w)})
						{
							maxDelta = std::max(maxDelta, static_cast<double>(delta));
							if (!std::isfinite(delta) || delta > 1e-5f) equal = false;
						}
					}
				}
				if (!equal)
				{
					std::cerr << "Lightball cleanup changed production lightmaps; max channel delta="
						<< maxDelta << '\n';
				}
				return equal;
			};
			auto verifyMalformedLightballCleanup = [&](const bool nullSpellChild,
				const bool danglingCaster)
			{
				const Uint32 entityCountBefore = sourceEntities.size;
				const Uint32 lightCountBefore = light_l.size;
				const Uint32 deferredCountBefore = entitiesdeleted.size;
				const auto priorLighting = captureLightmaps();
				Entity* const malformed = new Entity(174, 1,
					&sourceEntities, nullptr);
				EXPECT(malformed != nullptr && malformed->mynode != nullptr);
				if (!malformed || !malformed->mynode)
				{
					delete malformed;
					return;
				}
				malformed->mynode->deconstructor = &EntityDelete::destroy;
				malformed->behavior = &actMagiclightBall;
				malformed->x = 24.0;
				malformed->y = 24.0;
				malformed->playableFloor = DEFAULT_PLAYABLE_FLOOR;
				const Uint32 malformedUid = malformed->getUID();
				malformed->light = addLight(1, 1, "magic_light");
				EXPECT(malformed->light != nullptr);
				if (!malformed->light)
				{
					list_RemoveNode(malformed->mynode);
					if (entitiesdeleted.size > deferredCountBefore
						&& entitiesdeleted.last)
					{
						list_RemoveNode(entitiesdeleted.last);
					}
					return;
				}
				if (nullSpellChild)
				{
					node_t* const child = list_AddNodeLast(&malformed->children);
					EXPECT(child != nullptr);
					if (!child)
					{
						malformed->removeLightField();
						list_RemoveNode(malformed->mynode);
						if (entitiesdeleted.size > deferredCountBefore
							&& entitiesdeleted.last)
						{
							list_RemoveNode(entitiesdeleted.last);
						}
						return;
					}
					child->element = nullptr;
					child->size = sizeof(spell_t);
					child->deconstructor = &emptyDeconstructor;
				}
				else if (danglingCaster)
				{
					spell_t* const orphanedCasterSpell = copySpell(
						slowSpellDefinition->second);
					EXPECT(orphanedCasterSpell != nullptr);
					if (orphanedCasterSpell)
					{
						orphanedCasterSpell->caster = UINT32_MAX;
						malformed->parent = UINT32_MAX;
						node_t* const child = list_AddNodeLast(&malformed->children);
						EXPECT(child != nullptr);
						if (child)
						{
							child->element = orphanedCasterSpell;
							child->size = sizeof(spell_t);
							child->deconstructor = &spellDeconstructor;
						}
						else
						{
							spellDeconstructor(orphanedCasterSpell);
						}
					}
				}
				const auto priorMultiplayer = multiplayer;
				const int priorClientNumber = clientnum;
				multiplayer = SINGLE;
				clientnum = 0;
				actMagiclightBall(malformed);
				multiplayer = priorMultiplayer;
				clientnum = priorClientNumber;
				EXPECT(sourceEntities.size == entityCountBefore);
				EXPECT(light_l.size == lightCountBefore);
				EXPECT(map.entities_map.find(static_cast<Sint32>(malformedUid))
					== map.entities_map.end());
				EXPECT(compareLightmaps(priorLighting));
				if (entitiesdeleted.size > deferredCountBefore
					&& entitiesdeleted.last
					&& entitiesdeleted.last->deconstructor == &emptyDeconstructor)
				{
					list_RemoveNode(entitiesdeleted.last);
				}
				EXPECT(entitiesdeleted.size == deferredCountBefore);
			};
			verifyMalformedLightballCleanup(false, false);
			verifyMalformedLightballCleanup(true, false);
			verifyMalformedLightballCleanup(false, true);
		}
        if (!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
            "player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
            sourceEntity->getUID(), entity_uids, itemuids, graph, error))
        {
            std::cerr << "production graph capture failed: " << error << '\n';
            return false;
        }
        node_t* const spellChildPayload =
            list_AddNodeLast(&runtimeIdentityEntity->children);
        EXPECT(spellChildPayload != nullptr);
        if (spellChildPayload)
        {
            spellChildPayload->element = activeEffect;
            spellChildPayload->size = sizeof(spell_t);
            spellChildPayload->deconstructor = &emptyDeconstructor;
            AutomatiaRuntimeGraph::Json unsupportedEntityChildGraph;
            std::string unsupportedEntityChildError;
            EXPECT(!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
                "player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
                sourceEntity->getUID(), entity_uids, itemuids,
                unsupportedEntityChildGraph, unsupportedEntityChildError));
            EXPECT(unsupportedEntityChildError.find(
                "unsupported callback-owned runtime state") != std::string::npos);
            list_RemoveNode(spellChildPayload);
        }
        node_t* const statChildPayload =
            list_AddNodeLast(&runtimeIdentityEntity->children);
        EXPECT(statChildPayload != nullptr);
        if (statChildPayload)
        {
            statChildPayload->element = sourceStat.get();
            statChildPayload->size = sizeof(Stat);
            statChildPayload->deconstructor = &statDeconstructor;
            AutomatiaRuntimeGraph::Json unsupportedStatChildGraph;
            std::string unsupportedStatChildError;
            EXPECT(!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
                "player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
                sourceEntity->getUID(), entity_uids, itemuids,
                unsupportedStatChildGraph, unsupportedStatChildError));
            EXPECT(unsupportedStatChildError.find(
                "invalid pointer-node size") != std::string::npos);
            statChildPayload->deconstructor = &emptyDeconstructor;
            list_RemoveNode(statChildPayload);
        }
		node_t* const statListSentinel =
			list_AddNodeFirst(&runtimeIdentityEntity->children);
		EXPECT(statListSentinel != nullptr);
		if (statListSentinel)
		{
			statListSentinel->element = nullptr;
			statListSentinel->deconstructor = &emptyDeconstructor;
			node_t* const validOwnedStatNode =
				list_AddNodeLast(&runtimeIdentityEntity->children);
			EXPECT(validOwnedStatNode != nullptr);
			if (validOwnedStatNode)
			{
				validOwnedStatNode->element = sourceStat.get();
				validOwnedStatNode->size = sizeof(Stat*);
				validOwnedStatNode->deconstructor = &statDeconstructor;
				AutomatiaRuntimeGraph::Json ownedStatGraph;
				std::string ownedStatGraphError;
				EXPECT(AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
					"player-stat-fixture.lmp#phase3e_fixture", sourceStat->inventory,
					sourceEntity->getUID(), entity_uids, itemuids,
					ownedStatGraph, ownedStatGraphError));
				EXPECT(ownedStatGraphError.empty());
				EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
					ownedStatGraph, "player-stat-fixture.lmp#phase3e_fixture",
					ownedStatGraphError));
				auto ownedStatOwner = std::find_if(ownedStatGraph["entities"].begin(),
					ownedStatGraph["entities"].end(), [runtimeIdentityEntity](
						const auto& record) {
						return record.value("runtime_uid", 0U)
							== runtimeIdentityEntity->getUID();
					});
				EXPECT(ownedStatOwner != ownedStatGraph["entities"].end());
				if (ownedStatOwner != ownedStatGraph["entities"].end())
				{
					const auto& statChildren =
						(*ownedStatOwner)["owned_stat_children"];
					EXPECT(statChildren.size() == 1);
					if (statChildren.size() == 1)
					{
						EXPECT(statChildren[0]["order"] == 0U);
						EXPECT(statChildren[0]["owner_entity_uid"]
							== runtimeIdentityEntity->getUID());
						EXPECT(statChildren[0]["wire"]["owner_entity_uid"]
							== runtimeIdentityEntity->getUID());
						EXPECT(!statChildren[0]["wire"]["state"]
							.value("complete", true));
						EXPECT((*ownedStatOwner)["child_layout"].size() == 1);
						if ((*ownedStatOwner)["child_layout"].size() == 1)
						{
							EXPECT((*ownedStatOwner)["child_layout"][0]["kind"]
								== "owned_stat");
							EXPECT((*ownedStatOwner)["child_layout"][0]["owner_entity_uid"]
								== runtimeIdentityEntity->getUID());
						}
					}

					auto wrongStatOwner = ownedStatGraph;
					wrongStatOwner["entities"][std::distance(
						ownedStatGraph["entities"].begin(), ownedStatOwner)]
						["owned_stat_children"][0]["owner_entity_uid"]
						= sourceEntity->getUID();
					ownedStatGraphError.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						wrongStatOwner, "player-stat-fixture.lmp#phase3e_fixture",
						ownedStatGraphError));
					EXPECT(ownedStatGraphError.find("owner identity")
						!= std::string::npos);

					auto wrongStatWireOwner = ownedStatGraph;
					wrongStatWireOwner["entities"][std::distance(
						ownedStatGraph["entities"].begin(), ownedStatOwner)]
						["owned_stat_children"][0]["wire"]["owner_entity_uid"]
						= sourceEntity->getUID();
					ownedStatGraphError.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						wrongStatWireOwner, "player-stat-fixture.lmp#phase3e_fixture",
						ownedStatGraphError));
					EXPECT(ownedStatGraphError.find("owner") != std::string::npos);

					auto missingStatWireState = ownedStatGraph;
					missingStatWireState["entities"][std::distance(
						ownedStatGraph["entities"].begin(), ownedStatOwner)]
						["owned_stat_children"][0]["wire"].erase("state");
					ownedStatGraphError.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						missingStatWireState,
						"player-stat-fixture.lmp#phase3e_fixture",
						ownedStatGraphError));
					EXPECT(ownedStatGraphError.find("wire DTO is invalid")
						!= std::string::npos);

					list_t restoreEntities{};
					list_t restoreInventory{};
					ownedStatGraphError.clear();
					EXPECT(!AutomatiaRuntimeGraph::reconstructRegisteredObjectGraph(
						ownedStatGraph, "player-stat-fixture.lmp#phase3e_fixture",
						map, restoreEntities, restoreInventory,
						ownedStatGraphError));
					EXPECT(ownedStatGraphError.find(
						"cannot reconstruct owner-bound non-player Stat DTOs")
						!= std::string::npos);
					EXPECT(restoreEntities.size == 0);
					EXPECT(restoreInventory.size == 0);
				}
				validOwnedStatNode->deconstructor = &emptyDeconstructor;
				list_RemoveNode(validOwnedStatNode);
			}
			list_RemoveNode(statListSentinel);
		}
        EXPECT(graph.value("complete", false));
        EXPECT(graph.value("schema_version", 0U) == 44U);
        EXPECT(graph.value("scope", std::string{})
            == "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_typed_child_layout_owned_stat_wire_v44");
        for (const auto& entityRecord : graph["entities"])
        {
            EXPECT(entityRecord.contains("owned_stat_children"));
            EXPECT(entityRecord["owned_stat_children"].empty());
        }
        {
            auto outOfBoundsGhostStartRoom = graph;
            outOfBoundsGhostStartRoom["player_bindings"][0]["hud_callback_state"]
                ["ghost_start_room_x"] = outOfBoundsGhostStartRoom["map_geometry"]
                ["width"].get<std::uint32_t>();
            std::string invalidGhostStartRoomError;
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                outOfBoundsGhostStartRoom,
                "player-stat-fixture.lmp#phase3e_fixture",
                invalidGhostStartRoomError));
            EXPECT(invalidGhostStartRoomError.find(
                "Ghost_t start-room coordinate is outside map bounds")
                != std::string::npos);

            auto partialGhostStartRoom = graph;
            partialGhostStartRoom["player_bindings"][0]["hud_callback_state"]
                ["ghost_start_room_x"] = 0;
            invalidGhostStartRoomError.clear();
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                partialGhostStartRoom,
                "player-stat-fixture.lmp#phase3e_fixture",
                invalidGhostStartRoomError));
            EXPECT(invalidGhostStartRoomError.find(
                "only partially initialized") != std::string::npos);
        }
        EXPECT(graph["entities"][0]["bodypart_uids"]
            == AutomatiaRuntimeGraph::Json::array({
                runtimeIdentityEntity->getUID(), bodypartTargetEntity->getUID()}));
        {
            auto missingBodypartReferences = graph;
            missingBodypartReferences["entities"][0].erase("bodypart_uids");
            std::string malformedBodypartError;
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                missingBodypartReferences,
                "player-stat-fixture.lmp#phase3e_fixture",
                malformedBodypartError));
            EXPECT(malformedBodypartError.find("incomplete or malformed")
                != std::string::npos);

            auto danglingBodypartReference = graph;
            danglingBodypartReference["entities"][0]["bodypart_uids"][0]
                = UINT32_MAX;
            malformedBodypartError.clear();
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                danglingBodypartReference,
                "player-stat-fixture.lmp#phase3e_fixture",
                malformedBodypartError));
            EXPECT(malformedBodypartError.find("bodypart identity")
                != std::string::npos);

            auto duplicateBodypartReference = graph;
            duplicateBodypartReference["entities"][0]["bodypart_uids"][1]
                = duplicateBodypartReference["entities"][0]["bodypart_uids"][0];
            malformedBodypartError.clear();
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                duplicateBodypartReference,
                "player-stat-fixture.lmp#phase3e_fixture",
                malformedBodypartError));
            EXPECT(malformedBodypartError.find("bodypart identity")
                != std::string::npos);

            auto selfBodypartReference = graph;
            selfBodypartReference["entities"][0]["bodypart_uids"][0]
                = sourceEntity->getUID();
            malformedBodypartError.clear();
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                selfBodypartReference,
                "player-stat-fixture.lmp#phase3e_fixture",
                malformedBodypartError));
            EXPECT(malformedBodypartError.find("bodypart identity")
                != std::string::npos);

			auto legacySchema42Graph = graph;
			legacySchema42Graph["schema_version"] = 42U;
			legacySchema42Graph["scope"] =
				"registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_v42";
			for (auto& entityRecord : legacySchema42Graph["entities"])
			{
				entityRecord.erase("child_layout");
				entityRecord.erase("owned_stat_children");
			}
			malformedBodypartError.clear();
			EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
				legacySchema42Graph,
				"player-stat-fixture.lmp#phase3e_fixture",
				malformedBodypartError));

			auto legacySchema43Graph = graph;
			legacySchema43Graph["schema_version"] = 43U;
			legacySchema43Graph["scope"] =
				"registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_typed_child_layout_v43";
			for (auto& entityRecord : legacySchema43Graph["entities"])
			{
				entityRecord.erase("owned_stat_children");
			}
			malformedBodypartError.clear();
			EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
				legacySchema43Graph,
				"player-stat-fixture.lmp#phase3e_fixture",
				malformedBodypartError));

			auto legacySchema31Graph = graph;
            legacySchema31Graph["schema_version"] = 31U;
            legacySchema31Graph["scope"] =
                "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v31";
            legacySchema31Graph["map_geometry"]["schema_version"] = 3U;
            legacySchema31Graph["map_geometry"]["scope"] =
                "map_tiles_flags_attributes_playable_floors_exclusions_environment_room_metadata";
            legacySchema31Graph["map_geometry"].erase("lightmap_accumulators");
            for (auto& entityRecord : legacySchema31Graph["entities"])
            {
                entityRecord.erase("bodypart_uids");
                entityRecord.erase("child_layout");
				entityRecord.erase("owned_stat_children");
            }
            malformedBodypartError.clear();
            EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                legacySchema31Graph,
                "player-stat-fixture.lmp#phase3e_fixture",
                malformedBodypartError));
        }
        EXPECT(graph["map_geometry"].value("schema_version", 0U) == 4U);
        EXPECT(graph["map_geometry"].contains("lightmap_accumulators"));
        {
            const std::string mapIdentity =
                "player-stat-fixture.lmp#phase3e_fixture";
            const auto validateTamperedGraph = [&](
                AutomatiaRuntimeGraph::Json tampered,
                const std::string& expectedError) {
                std::string validationError;
                const bool accepted =
                    AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                        tampered, mapIdentity, validationError);
                EXPECT(!accepted);
                if (validationError.find(expectedError) == std::string::npos)
                {
                    std::cerr << "Graph rejection diagnostic mismatch: expected '"
                        << expectedError << "', got '" << validationError
                        << "' (schema=" << tampered.value("schema_version", 0U)
                        << ", scope='" << tampered.value("scope", std::string{})
                        << "', geometry_schema="
                        << tampered["map_geometry"].value("schema_version", 0U)
                        << ", has_lightmap="
                        << tampered["map_geometry"].contains("lightmap_accumulators")
                        << ")\n";
                    EXPECT(false);
                }
            };
            auto missingAggregate = graph;
            missingAggregate["map_geometry"].erase("lightmap_accumulators");
            // Keep the outer schema-44 scope consistent so the inner geometry
            // validator reports the deliberately missing required field.
            missingAggregate["scope"] =
                "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_typed_child_layout_owned_stat_wire_v44";
            validateTamperedGraph(std::move(missingAggregate),
                "schema or required fields are invalid");

            auto wrongAggregateMap = graph;
            wrongAggregateMap["map_geometry"]["lightmap_accumulators"]
                ["map_instance"] = "player-stat-fixture.lmp#other";
            validateTamperedGraph(std::move(wrongAggregateMap),
                "schema, map identity, or dimensions are invalid");

            auto wrongViewIdentity = graph;
            wrongViewIdentity["map_geometry"]["lightmap_accumulators"]
                ["buffers"][0]["views"][0]["index"] = 1U;
            validateTamperedGraph(std::move(wrongViewIdentity),
                "player-view identity or component record is invalid");

            auto changedAggregateBits = graph;
            std::string& changedRaw = changedAggregateBits["map_geometry"]
                ["lightmap_accumulators"]["buffers"][0]["views"][0]
                ["raw_bits_hex"].get_ref<std::string&>();
            EXPECT(!changedRaw.empty());
            if (!changedRaw.empty())
            {
                changedRaw[0] = changedRaw[0] == '0' ? '1' : '0';
            }
            validateTamperedGraph(std::move(changedAggregateBits),
                "component length or checksum is invalid");

            auto nonFiniteAggregate = graph;
            std::string& nonFiniteRaw = nonFiniteAggregate["map_geometry"]
                ["lightmap_accumulators"]["buffers"][0]["views"][0]
                ["raw_bits_hex"].get_ref<std::string&>();
            EXPECT(nonFiniteRaw.size() >= 8U);
            if (nonFiniteRaw.size() >= 8U)
            {
                nonFiniteRaw.replace(0, 8, "7f800000");
                std::uint64_t checksum = UINT64_C(14695981039346656037);
                for (const unsigned char byte : nonFiniteRaw)
                {
                    checksum ^= byte;
                    checksum *= UINT64_C(1099511628211);
                }
                nonFiniteAggregate["map_geometry"]["lightmap_accumulators"]
                    ["buffers"][0]["views"][0]["raw_fnv1a64"] = checksum;
                validateTamperedGraph(std::move(nonFiniteAggregate),
                    "contains a non-finite component");
            }
        }
        EXPECT(graph["map_geometry"]["room_groups"].is_array());
        EXPECT(!graph["map_geometry"]["room_groups"].empty());
        EXPECT(graph["map_geometry"]["procedural_room"]["enabled"] == 1);
        EXPECT(graph["map_geometry"]["procedural_room"]["category"]
            == PROCEDURAL_ROOM_CATEGORY_CUSTOM);
        EXPECT(graph["map_geometry"]["procedural_room"]["weight"] == 77);
        EXPECT(graph["map_geometry"]["procedural_room"]["custom_category"]
            == "fixture");
        EXPECT(graph["map_geometry"]["ambience"]["enabled"].get<bool>());
        EXPECT(graph["map_geometry"]["ambience"]["loop"] == false);
        EXPECT(graph["map_geometry"]["ambience"]["resource"]
            == "ambience/phase3e-fixture.ogg");
        EXPECT(graph["map_geometry"]["ambient_light"]["red"] == 17);
        EXPECT(graph["map_geometry"]["liquid_sfx_played_tiles"]
            == AutomatiaRuntimeGraph::Json::array({1002}));
        EXPECT(graph["entities"][0].value("behavior", std::string{}) == "player");
        EXPECT(graph["entities"][1].value("behavior", std::string{}) == "flame");
        EXPECT(graph["entities"][0]["runtime_light"].is_object());
        EXPECT(graph["entities"][0]["runtime_light"].value("kind", std::string{})
            == "authored_definition");
        EXPECT(graph["entities"][0]["runtime_light"].value("owner_uid", 0U)
            == sourceEntity->getUID());
        EXPECT(graph["entities"][0]["runtime_light"].value("source_tag", 0U)
            == static_cast<Uint8>(LIGHT_SOURCE_PLAYER_TORCH));
        EXPECT(graph["entities"][0]["runtime_light"].value(
            "field_fingerprint", UINT64_C(0))
            == (sourceRuntimeLight
                ? runtimeLightFieldFingerprint(*sourceRuntimeLight)
                : UINT64_C(0)));
        EXPECT(graph["entities"][0]["runtime_light"]["definition"]["name"]
            == "player_torch");
        EXPECT(graph["entities"][0].value("creature_registered", false));
        EXPECT(graph["entities"][1].value("creature_registered", false));
        EXPECT(!graph["entities"][0].value("world_ui_registered", true));
        EXPECT(graph["entities"][1].value("world_ui_registered", false));
        EXPECT(graph["entities"][1].value("world_ui_order", 999U) == 0U);
        EXPECT(graph["entities"][0].value("registration_order", 999U) == 0U);
        EXPECT(graph["entities"][1].value("registration_order", 999U) == 1U);
        EXPECT(graph["entities"][1].at("spatial_revision").get<std::uint64_t>()
            == UINT64_C(0x123456789));
        EXPECT(graph["entities"][1].value("follower_vertical_navigation_active", false));
        EXPECT(graph["entities"][1].value("hostile_vertical_navigation_active", false));
        EXPECT(graph["entities"][1].value("hostile_vertical_navigation_target", 0U)
            == sourceEntity->getUID());
        EXPECT(graph["entities"][1].value("playable_z_stair_traversal_active", false));
        EXPECT(graph["entities"][1].value("persistent_dynamic_monster", false));
        EXPECT(graph["entities"][1].value("behavior_ran", false));
        EXPECT(graph["entities"][1].value("authored_item_stable_id", std::string{})
            == "custom-item:fixture:blue-sword");
        EXPECT(graph["entities"][1].value("playable_floor_transition_enabled", false));
        EXPECT(graph["entities"][1].value("playable_floor_transition_destination", -1)
            == 2);
        EXPECT(graph["entities"][1].value("playable_floor_transition_target_id", 0)
            == 941);
        EXPECT(graph["entities"][1]["vertical_layer_transition"]
            == AutomatiaRuntimeGraph::Json({1, 702, 3, 90, 125, 4, -5}));
        EXPECT(graph["entities"][1]["interpolation_previous"][0] == 0.125);
        EXPECT(graph["entities"][1]["interpolation_previous"][1] == -0.25);
        EXPECT(graph["entities"][1]["interpolation_current"][10] == 0.375);
        EXPECT(graph["entities"][1]["interpolation_render"][17] == -1.75);
        EXPECT(graph["entities"][1]["interpolation_offsets"][0] == 2.125);
        EXPECT(graph["entities"][1]["interpolation_offsets"][1] == -3.25);
        EXPECT(graph["entities"][1]["interpolation_flags"][0] == false);
        EXPECT(graph["entities"][1]["interpolation_flags"][1] == true);
        EXPECT(graph["entities"][1]["entity_rng"]["seeded"] == true);
        EXPECT(graph["entities"][1]["entity_rng"]["seed_size"] == 8);
        EXPECT(graph["entities"][1]["entity_rng"]["bytes_read"] == 3);
        EXPECT(graph["entities"][1]["entity_rng"]["seed"].size() == 256);
        EXPECT(graph["entities"][1]["entity_rng"]["buffer"].size() == 256);
        EXPECT(graph["entities"][0]["entity_rng"]["seeded"] == true);
        EXPECT(graph["entities"][0]["entity_rng"]["bytes_read"] == 1);
        EXPECT(graph["player_bindings"].size() == 1);
        {
            auto incompleteInterpolationGraph = graph;
            incompleteInterpolationGraph["entities"][1].erase(
                "interpolation_previous");
            std::string incompleteInterpolationError;
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                incompleteInterpolationGraph,
                "player-stat-fixture.lmp#phase3e_fixture",
                incompleteInterpolationError));
            EXPECT(incompleteInterpolationError.find("incomplete or malformed")
                != std::string::npos);
        }
        {
            auto invalidEntityRng = graph;
            invalidEntityRng["entities"][1]["entity_rng"]["buffer"].erase(0);
            std::string invalidEntityRngError;
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                invalidEntityRng, "player-stat-fixture.lmp#phase3e_fixture",
                invalidEntityRngError));
            EXPECT(invalidEntityRngError.find("Entity RNG state")
                != std::string::npos);
        }
        {
            auto wrongBindingGraph = graph;
            wrongBindingGraph["player_bindings"][0]["instance_id"] = "different_fixture";
            std::string wrongBindingError;
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                wrongBindingGraph, "player-stat-fixture.lmp#phase3e_fixture",
                wrongBindingError));
        }
        {
            auto unsupportedActMonsterGraph = graph;
            EXPECT(unsupportedActMonsterGraph["entities"].size() > 1);
            unsupportedActMonsterGraph["entities"][1]["behavior"] = "actMonster";
            std::string unsupportedActMonsterValidationError;
            EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                unsupportedActMonsterGraph,
                "player-stat-fixture.lmp#phase3e_fixture",
                unsupportedActMonsterValidationError));
            EXPECT(unsupportedActMonsterValidationError.find(
                "incomplete or malformed") != std::string::npos);

            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(unsupportedActMonsterGraph,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("incomplete or malformed")
                != std::string::npos);
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.map().height == 0);
            EXPECT(rejected.map().tiles == nullptr);
            EXPECT(rejected.entities().size == 0);
            EXPECT(rejected.inventory().size == 0);
        }
        EXPECT(graph["map_geometry"]["playable_floors"].size() == 3);
        EXPECT(graph["map_geometry"]["playable_floors"][1].value("id", -1) == 1);
        EXPECT(graph["map_geometry"]["playable_floors"][2].value("id", -1) == 2);
        {
            auto invalidLiquidCoordinate = graph;
            invalidLiquidCoordinate["map_geometry"]["liquid_sfx_played_tiles"][0] = 9000;
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(invalidLiquidCoordinate,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("liquid-sound tile coordinate") != std::string::npos);
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.map().tiles == nullptr);
        }
        {
            auto invalidRoomGroup = graph;
            invalidRoomGroup["map_geometry"]["room_groups"][0] =
                static_cast<std::uint8_t>(255);
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(invalidRoomGroup,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("room-group") != std::string::npos);
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.map().tiles == nullptr);
        }
        {
            auto outOfBoundsRoomGroup = graph;
            EXPECT(outOfBoundsRoomGroup["map_geometry"]["room_groups"].size() > 24);
            outOfBoundsRoomGroup["map_geometry"]["room_groups"][24] =
                static_cast<std::uint8_t>(255);
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(outOfBoundsRoomGroup,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("room-group") != std::string::npos);
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.map().tiles == nullptr);
        }
        {
            auto invalidProceduralRoom = graph;
            invalidProceduralRoom["map_geometry"]["procedural_room"]["category"] =
                static_cast<std::uint8_t>(PROCEDURAL_ROOM_CATEGORY_MAX);
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(invalidProceduralRoom,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("procedural-room") != std::string::npos);
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.map().tiles == nullptr);
        }

        AutomatiaEvidence::Snapshot sourceSnapshot;
        sourceSnapshot.map = map.filename;
        sourceSnapshot.mapInstance = "player-stat-fixture.lmp#phase3e_fixture";
        // Keep the source capsule's runtime identity/timers aligned with the
        // production snapshot builder instead of leaving canonical timer state
        // empty in this manually assembled fixture.
        sourceSnapshot.tick = ticks;
        sourceSnapshot.level = currentlevel;
        sourceSnapshot.mapSeed = mapseed;
        sourceSnapshot.gameplayTimers.emplace_back(
            "simulation_tick", static_cast<std::uint64_t>(ticks));
        sourceSnapshot.gameplayTimers.emplace_back(
            "completion_time", static_cast<std::uint64_t>(completionTime));
        sourceSnapshot.gameplayTimers.emplace_back(
            "current_level", static_cast<std::uint64_t>(
                currentlevel < 0 ? 0 : currentlevel));
        sourceSnapshot.gameplayTimers.emplace_back(
            "secret_level", static_cast<std::uint64_t>(secretlevel ? 1 : 0));
        EXPECT(sourceSnapshot.gameplayTimers.size() == 4);
        // Full-state capsule validation requires all engine-owned streams.
        // Populate them from the production RNG implementation, not fabricated
        // raw bytes or a replay-derived reference projection.
        BaronyRNG fixtureRng{};
        const std::array<std::uint8_t, 8> fixtureSeed{{1, 3, 5, 7, 9, 11, 13, 15}};
        fixtureRng.seedBytes(fixtureSeed.data(), fixtureSeed.size());
        const auto rngState = fixtureRng.snapshot();
        for (const char* name : {"local", "net", "map", "map_server", "map_sequence"})
        {
            AutomatiaEvidence::RngState stream;
            stream.name = name;
            stream.seeded = rngState.seeded;
            stream.seedSize = rngState.seed_size;
            stream.index1 = rngState.i1;
            stream.index2 = rngState.i2;
            stream.bytesRead = rngState.bytes_read;
            stream.seed = rngState.seed;
            stream.buffer = rngState.buffer;
            sourceSnapshot.rng.push_back(std::move(stream));
        }
        {
            const auto state = entityFixtureRng.snapshot();
            AutomatiaEvidence::RngState stream;
            stream.name = "entity:persistent:" + std::to_string(sourceEntity->persistentID);
            stream.seeded = state.seeded;
            stream.seedSize = state.seed_size;
            stream.index1 = state.i1;
            stream.index2 = state.i2;
            stream.bytesRead = state.bytes_read;
            stream.seed = state.seed;
            stream.buffer = state.buffer;
            sourceSnapshot.rng.push_back(std::move(stream));
        }
        {
            const auto state = runtimeIdentityRng.snapshot();
            AutomatiaEvidence::RngState stream;
            stream.name = "entity:runtime:" + std::to_string(runtimeIdentityEntity->getUID());
            stream.seeded = state.seeded;
            stream.seedSize = state.seed_size;
            stream.index1 = state.i1;
            stream.index2 = state.i2;
            stream.bytesRead = state.bytes_read;
            stream.seed = state.seed;
            stream.buffer = state.buffer;
            sourceSnapshot.rng.push_back(std::move(stream));
        }
        if (!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
            *sourcePlayer, *sourceStat, sourceSnapshot.player, error))
        {
            std::cerr << "production source Player projection failed: " << error << '\n';
            return false;
        }
        EXPECT(sourceSnapshot.player.runtimeStat.rangedAccuracyLastTarget == 987);
        EXPECT(sourceSnapshot.player.runtimeStat.rangedAccuracy == 67.5);
        EXPECT(sourceSnapshot.player.runtimeStat.rangedAccuracyLastTick == 4321);
        EXPECT(sourceSnapshot.player.spellMechanics.complete);
        EXPECT((sourceSnapshot.player.spellMechanics.sustainedSpellMpUsed
            == std::array<std::int32_t, 3>{{13, 17, 19}}));
        EXPECT((sourceSnapshot.player.spellMechanics.baseSpellMpUsed
            == std::array<std::int32_t, 3>{{23, 29, 31}}));
        EXPECT((sourceSnapshot.player.spellMechanics.sustainedSpellIdCounters
            == std::vector<std::pair<std::int32_t, double>>{{SPELL_LIGHT, 47.5}}));
        EXPECT((sourceSnapshot.player.spellMechanics.baseSpellLevelUpProcs
            == std::vector<std::pair<std::int32_t, std::int32_t>>{{SPELL_LIGHT, 3}}));
        EXPECT((sourceSnapshot.player.spellMechanics.escalatingSpellRngRolls
            == std::vector<std::pair<std::int32_t, std::int32_t>>{{SPELL_LIGHT, 4}}));
        sourceSnapshot.entities.push_back(captureEntityState(*sourceEntity));
        sourceSnapshot.entities.push_back(captureEntityState(*runtimeIdentityEntity));
        sourceSnapshot.entities.push_back(captureEntityState(*bodypartTargetEntity));
        sourceSnapshot.mapFeatures.push_back("authored_stack=0");
        sourceSnapshot.playableZFeatures.push_back("persistent:1234:floor=1:layer=0");
        sourceSnapshot.playableZFeatures.push_back("runtime:"
            + std::to_string(runtimeIdentityEntity->getUID()) + ":floor=2:layer=0");
        sourceSnapshot.playableZFeatures.push_back("runtime:"
            + std::to_string(bodypartTargetEntity->getUID()) + ":floor=1:layer=0");
        // Mirror automatiaBuildEvidenceSnapshot(): an active Player is a
        // separate canonical PLAYABLE_Z feature in addition to map Entities.
        if (players[0] && players[0]->entity)
        {
            const std::string playerFeature = "player:floor="
                + std::to_string(sourceSnapshot.player.playableFloor) + ":layer="
                + std::to_string(sourceSnapshot.player.authoredMapLayer);
            sourceSnapshot.playableZFeatures.push_back(playerFeature);
        }
        const std::string expectedPlayerFeature = "player:floor="
            + std::to_string(sourceSnapshot.player.playableFloor) + ":layer="
            + std::to_string(sourceSnapshot.player.authoredMapLayer);
        EXPECT(sourceSnapshot.playableZFeatures.size() == 4);
        EXPECT(!sourceSnapshot.playableZFeatures.empty()
            && sourceSnapshot.playableZFeatures.back() == expectedPlayerFeature);

        // A failed Spell graph capture marks the Player projection incomplete.
        // The full-state serializer must refuse to emit a partial capsule.
        AutomatiaEvidence::Snapshot incompleteEffectSnapshot = sourceSnapshot;
        incompleteEffectSnapshot.player.runtimeStat.complete = false;
        AutomatiaBugCapsule::Json rejectedEffectRuntimeState;
        std::string rejectedEffectRuntimeError;
        EXPECT(!AutomatiaBugCapsule::makeFullRuntimeState(
            incompleteEffectSnapshot, entity_uids, itemuids,
            rejectedEffectRuntimeState, rejectedEffectRuntimeError));
        EXPECT(rejectedEffectRuntimeError.find("incomplete")
            != std::string::npos);

        AutomatiaBugCapsule::Json fullState;
        if (!AutomatiaBugCapsule::makeFullRuntimeState(sourceSnapshot,
            entity_uids, itemuids, fullState, error))
        {
            std::cerr << "production full-state capture failed: " << error << '\n';
            return false;
        }
        EXPECT(fullState["player"]["mutable_stat"]["ranged_accuracy_last_target"] == 987);
        EXPECT(fullState["player"]["mutable_stat"]["ranged_accuracy"] == 67.5);
        EXPECT(fullState["player"]["mutable_stat"]["ranged_accuracy_last_tick"] == 4321);
        {
            std::vector<AutomatiaEvidence::PlayerState> parsedSlots;
            EXPECT(AutomatiaBugCapsule::parseFullRuntimePlayerSlotStates(
                fullState, sourceSnapshot.mapInstance, sourceSnapshot.tick,
                parsedSlots, error));
            const auto parsedPrimary = std::find_if(parsedSlots.begin(), parsedSlots.end(),
                [&sourceSnapshot](const auto& state) {
                    return state.entityUid == sourceSnapshot.player.entityUid;
                });
            EXPECT(parsedPrimary != parsedSlots.end());
            if (parsedPrimary != parsedSlots.end())
            {
                EXPECT(parsedPrimary->runtimeStat.rangedAccuracyLastTarget == 987);
                EXPECT(parsedPrimary->runtimeStat.rangedAccuracy == 67.5);
                EXPECT(parsedPrimary->runtimeStat.rangedAccuracyLastTick == 4321);
            }
        }
        {
            AutomatiaEvidence::Snapshot neutralProjectionSnapshot = sourceSnapshot;
            neutralProjectionSnapshot.player.spellMechanics =
                AutomatiaEvidence::PlayerSpellMechanicsState{};
            neutralProjectionSnapshot.player.spellMechanics.complete = true;
            neutralProjectionSnapshot.player.compendiumProgress =
                AutomatiaEvidence::PlayerCompendiumProgressState{};
            neutralProjectionSnapshot.player.compendiumProgress.complete = true;

            AutomatiaBugCapsule::Json neutralProjectionState;
            EXPECT(AutomatiaBugCapsule::makeFullRuntimeState(
                neutralProjectionSnapshot, entity_uids, itemuids,
                neutralProjectionState, error));
            const auto useLegacyHashVersion = [&neutralProjectionSnapshot](
                AutomatiaBugCapsule::Json& state, const std::uint32_t version)
            {
                state["hash_version"] = version;
                state["capture_scope"] = "canonical_hash_contract_v"
                    + std::to_string(version);
                state["canonical_hashes"] = AutomatiaBugCapsule::Json::object();
                const auto hashes = AutomatiaEvidence::hashSnapshot(
                    neutralProjectionSnapshot, version);
                for (const auto& category : hashes.categories)
                {
                    state["canonical_hashes"][category.first] =
                        AutomatiaEvidence::hashToHex(category.second);
                }
            };

            auto legacyV3 = neutralProjectionState;
            useLegacyHashVersion(legacyV3, 3);
            EXPECT(AutomatiaBugCapsule::validateFullRuntimeState(
                legacyV3, neutralProjectionSnapshot.mapInstance,
                neutralProjectionSnapshot.tick, error));
            legacyV3["player"]["spell_mechanics"]["base_spell_mp_used"][1] = 1;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
                legacyV3, neutralProjectionSnapshot.mapInstance,
                neutralProjectionSnapshot.tick, error));
            EXPECT(error.find("v4 spell mechanics") != std::string::npos);

            auto legacyV4 = neutralProjectionState;
            useLegacyHashVersion(legacyV4, 4);
            EXPECT(AutomatiaBugCapsule::validateFullRuntimeState(
                legacyV4, neutralProjectionSnapshot.mapInstance,
                neutralProjectionSnapshot.tick, error));
            legacyV4["player"]["compendium_progress"]
                ["player_alive_time_stopped"] = 1U;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
                legacyV4, neutralProjectionSnapshot.mapInstance,
                neutralProjectionSnapshot.tick, error));
            EXPECT(error.find("v5 CompendiumProgress") != std::string::npos);
        }
        {
            const std::uint32_t highestEntityCursor = static_cast<std::uint32_t>(
                std::numeric_limits<Sint32>::max());
            AutomatiaBugCapsule::Json highestEntityCursorState;
            EXPECT(AutomatiaBugCapsule::makeFullRuntimeState(sourceSnapshot,
                highestEntityCursor, itemuids, highestEntityCursorState, error));
            EXPECT(AutomatiaBugCapsule::validateFullRuntimeState(
                highestEntityCursorState, sourceSnapshot.mapInstance,
                sourceSnapshot.tick, error));
            AutomatiaBugCapsule::Json outOfRangeEntityCursorState;
            EXPECT(!AutomatiaBugCapsule::makeFullRuntimeState(sourceSnapshot,
                highestEntityCursor + 1U, itemuids,
                outOfRangeEntityCursorState, error));
            auto outOfRangeEntityCursor = fullState;
            outOfRangeEntityCursor["allocators"]["entity_uids_next"] =
                highestEntityCursor + 1U;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
                outOfRangeEntityCursor, sourceSnapshot.mapInstance,
                sourceSnapshot.tick, error));

            AutomatiaBugCapsule::Json lastAvailableItemState;
            EXPECT(AutomatiaBugCapsule::makeFullRuntimeState(sourceSnapshot,
                entity_uids, UINT32_MAX - 1U, lastAvailableItemState, error));
            EXPECT(AutomatiaBugCapsule::validateFullRuntimeState(
                lastAvailableItemState, sourceSnapshot.mapInstance,
                sourceSnapshot.tick, error));
            AutomatiaBugCapsule::Json exhaustedItemState;
            EXPECT(!AutomatiaBugCapsule::makeFullRuntimeState(sourceSnapshot,
                entity_uids, UINT32_MAX, exhaustedItemState, error));
            auto exhaustedItemCursor = fullState;
            exhaustedItemCursor["allocators"]["item_uids_next"] = UINT32_MAX;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
                exhaustedItemCursor, sourceSnapshot.mapInstance,
                sourceSnapshot.tick, error));
        }
        {
            const std::uint32_t highestEntityCursor = static_cast<std::uint32_t>(
                std::numeric_limits<Sint32>::max());
            auto save = AutomatiaSave::makeEmptyWorldSave("334455");
            save["map_instances"].push_back({
                {"map_file", "entity-cursor-boundary.lmp"},
                {"instance_id", "entity-cursor-boundary"},
                {"revision", 1},
                {"next_entity_uid", highestEntityCursor},
                {"playable_floors", AutomatiaSave::Json::array({0})}
            });
            EXPECT(AutomatiaSave::validate(save).ok);
            save["map_instances"][0]["next_entity_uid"] =
                highestEntityCursor + 1U;
            EXPECT(!AutomatiaSave::validate(save).ok);

            WorldState entityCursorWorld;
            MapInstanceSummary summary;
            EXPECT(summary.identity.set("entity-cursor-summary.lmp",
                "entity-cursor-summary"));
            summary.nextEntityUid = highestEntityCursor + 1U;
            EXPECT(!entityCursorWorld.registerUnloadedInstance(summary));
            summary.nextEntityUid = highestEntityCursor;
            EXPECT(entityCursorWorld.registerUnloadedInstance(summary));
        }
        EXPECT(fullState["schema_version"] == AutomatiaBugCapsule::FULL_STATE_SCHEMA_VERSION);
        EXPECT(fullState["player"]["mutable_stat"]["active_spells"].is_array());
        EXPECT(fullState["player"]["mutable_stat"]["active_spells"].size() == 1);
        if (fullState["player"]["mutable_stat"]["active_spells"].size() == 1)
        {
            EXPECT(fullState["player"]["mutable_stat"]["active_spells"][0]["id"]
                == activeEffect->ID);
            EXPECT(fullState["player"]["mutable_stat"]["active_spells"][0]["life_time"]
                == 23);
            auto channeledSpellState = fullState;
            channeledSpellState["player"]["mutable_stat"]["active_spells"][0]
                ["elements"][0]["channeled_mana"] = 1;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(channeledSpellState,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, error));
			EXPECT(error.find("channelled Spell") != std::string::npos);
		}
		{
			struct SourceChannelledSpellFixture
			{
				std::vector<node_t*> childNodes;

				bool add(Entity& owner, const std::int32_t casterUid,
					const std::int32_t slot, const std::int32_t lifeTime)
				{
					if (slot < 0 || slot >= MAXPLAYERS
						|| channeledSpells[slot].size != childNodes.size())
					{
						return false;
					}
					spell_t* const definition = getSpellFromID(SPELL_LIGHT);
					spell_t* const spell = definition ? copySpell(definition) : nullptr;
					if (!spell || !spell_isChanneled(spell))
					{
						if (spell)
						{
							spellDeconstructor(spell);
						}
						return false;
					}
					spell->caster = casterUid;
					spell->life_time = lifeTime;
					node_t* const child = list_AddNodeLast(&owner.children);
					if (!child)
					{
						spellDeconstructor(spell);
						return false;
					}
					child->element = spell;
					child->size = sizeof(spell_t);
					child->deconstructor = &spellDeconstructor;
					node_t* const alias = list_AddNodeLast(&channeledSpells[slot]);
					if (!alias)
					{
						list_RemoveNode(child);
						return false;
					}
					alias->element = spell;
					alias->size = sizeof(spell_t);
					alias->deconstructor = &emptyDeconstructor;
					spell->sustain_node = alias;
					childNodes.push_back(child);
					return true;
				}

				~SourceChannelledSpellFixture()
				{
					for (auto iterator = childNodes.rbegin();
						iterator != childNodes.rend(); ++iterator)
					{
						if (*iterator && (*iterator)->list)
						{
							list_RemoveNode(*iterator);
						}
					}
				}
			} sourceChannelledSpells;

			const std::int32_t slot = sourcePlayer->getPlayerNum();
			EXPECT(slot >= 0 && slot < MAXPLAYERS);
			if (slot >= 0 && slot < MAXPLAYERS
				&& channeledSpells[slot].size == 0
				&& sourceStat->magic_effects.size == 1
				&& sourceSnapshot.player.runtimeStat.channeledSpells.empty())
			{
				EXPECT(sourceChannelledSpells.add(*runtimeIdentityEntity,
					sourceEntity->getUID(), slot, 101));
				EXPECT(sourceChannelledSpells.add(*runtimeIdentityEntity,
					sourceEntity->getUID(), slot, 202));
				if (sourceChannelledSpells.childNodes.size() == 2)
				{
					AutomatiaEvidence::Snapshot channelSnapshot = sourceSnapshot;
					std::string channelError;
					EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
						*sourcePlayer, *sourceStat, channelSnapshot.player, channelError));
					EXPECT(channelSnapshot.player.runtimeStat.channeledSpells.size() == 2);
					if (channelSnapshot.player.runtimeStat.channeledSpells.size() == 2)
					{
						EXPECT(channelSnapshot.player.runtimeStat.channeledSpells[0].lifeTime == 101);
						EXPECT(channelSnapshot.player.runtimeStat.channeledSpells[1].lifeTime == 202);
					}
					AutomatiaBugCapsule::Json channelState;
					EXPECT(AutomatiaBugCapsule::makeFullRuntimeState(channelSnapshot,
						entity_uids, itemuids, channelState, channelError));
					AutomatiaRuntimeGraph::Json channelGraph;
					const bool capturedChannelGraph =
						AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
							channelSnapshot.mapInstance, sourceStat->inventory,
							sourceEntity->getUID(), entity_uids, itemuids,
							channelGraph, channelError);
					if (!capturedChannelGraph)
					{
						std::cerr << "channelled Spell graph capture failed: "
							<< channelError << '\n';
					}
					EXPECT(capturedChannelGraph);
					if (capturedChannelGraph)
					{
						// A Lightball callback is supported only for the bounded
						// initialized state validated by captureEntityRuntimeLight and
						// its Player/caster/Spell ownership checks. This channel-only
						// fixture deliberately lacks that production entity topology,
						// so it must continue to fail closed.
						const auto savedBehavior = runtimeIdentityEntity->behavior;
						runtimeIdentityEntity->behavior = &actMagiclightBall;
						AutomatiaRuntimeGraph::Json unsupportedCallbackGraph;
						std::string unsupportedCallbackError;
						const bool capturedUnsupportedCallback =
							AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
								channelSnapshot.mapInstance, sourceStat->inventory,
								sourceEntity->getUID(), entity_uids, itemuids,
								unsupportedCallbackGraph, unsupportedCallbackError);
						runtimeIdentityEntity->behavior = savedBehavior;
						EXPECT(!capturedUnsupportedCallback);
						EXPECT(unsupportedCallbackError.find(
							"live actMagiclightBall callback is outside the bounded single-player SPELL_LIGHT state")
							!= std::string::npos);
						EXPECT(unsupportedCallbackError.find(
							"network roles remain unsupported") != std::string::npos);

						const auto ownerRecord = std::find_if(
							channelGraph["entities"].begin(),
							channelGraph["entities"].end(), [&](const auto& record) {
								return record.value("runtime_uid", 0U)
									== runtimeIdentityEntity->getUID();
							});
						EXPECT(ownerRecord != channelGraph["entities"].end());
						if (ownerRecord != channelGraph["entities"].end())
						{
							EXPECT(ownerRecord->at("children").empty());
							EXPECT(ownerRecord->at("owned_spell_children").size() == 2);
							EXPECT(ownerRecord->at("owned_spell_children")[0]["order"] == 0);
							EXPECT(ownerRecord->at("owned_spell_children")[1]["order"] == 1);
							EXPECT(ownerRecord->at("owned_spell_children")[0]["spell_index"] == 0);
							EXPECT(ownerRecord->at("owned_spell_children")[1]["spell_index"] == 1);
						}
						channelState["engine_object_graph"] = channelGraph;
						auto missingChannelSpellReference = channelState;
						auto& ownedSpellChildren = missingChannelSpellReference[
							"engine_object_graph"]["entities"];
						for (auto& record : ownedSpellChildren)
						{
								if (record.value("runtime_uid", 0U)
									== runtimeIdentityEntity->getUID()
									&& !record["owned_spell_children"].empty())
								{
									record["owned_spell_children"][0]["spell_index"] = 127U;
									record["child_layout"][0]["spell_index"] = 127U;
									break;
								}
						}
						std::unique_ptr<AutomatiaDetachedWorld::CandidateMap>
							invalidChannelCandidate;
						std::string invalidChannelError;
						EXPECT(!AutomatiaDetachedWorld::prepareCheckpointCandidate(
							missingChannelSpellReference,
							channelSnapshot.mapInstance,
							invalidChannelCandidate, invalidChannelError));
						EXPECT(!invalidChannelCandidate);
						EXPECT(invalidChannelError.find(
							"no unique active Player DTO") != std::string::npos);

						std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restoredChannelCandidate;
						const bool restoredChannelGraph =
							AutomatiaDetachedWorld::prepareCheckpointCandidate(
								channelState, channelSnapshot.mapInstance,
								restoredChannelCandidate, channelError);
						if (!restoredChannelGraph)
						{
							std::cerr << "channelled Spell candidate restore failed: "
								<< channelError << '\n';
						}
						EXPECT(restoredChannelGraph);
						if (restoredChannelCandidate)
						{
							EXPECT(restoredChannelCandidate->validateRuntimeCallbackBindings(
								channelError));
							const auto restoredOwnerNode =
								restoredChannelCandidate->map().entities_map.find(
									static_cast<Sint32>(runtimeIdentityEntity->getUID()));
							EXPECT(restoredOwnerNode
								!= restoredChannelCandidate->map().entities_map.end());
							if (restoredOwnerNode
								!= restoredChannelCandidate->map().entities_map.end())
							{
								const auto* const restoredOwner =
									static_cast<const Entity*>(restoredOwnerNode->second->element);
								EXPECT(restoredOwner->children.size == 2);
								const spell_t* firstSpell = nullptr;
								const node_t* child = restoredOwner->children.first;
								EXPECT(child != nullptr);
								if (child)
								{
									firstSpell = static_cast<const spell_t*>(child->element);
									EXPECT(child->deconstructor == &spellDeconstructor);
									EXPECT(firstSpell != nullptr);
									EXPECT(firstSpell && firstSpell->life_time == 101);
									EXPECT(firstSpell && firstSpell->sustain_node != nullptr);
									EXPECT(firstSpell && firstSpell->sustain_node
										&& firstSpell->sustain_node->list
										!= &channeledSpells[slot]);
									EXPECT(firstSpell && firstSpell->magic_effects_node == nullptr);
									child = child->next;
								}
								EXPECT(child != nullptr);
								if (child)
								{
									const auto* const secondSpell =
										static_cast<const spell_t*>(child->element);
									EXPECT(child->deconstructor == &spellDeconstructor);
									EXPECT(secondSpell != nullptr);
									EXPECT(secondSpell && secondSpell->life_time == 202);
									EXPECT(firstSpell != secondSpell);
									EXPECT(firstSpell && secondSpell
										&& firstSpell->sustain_node && firstSpell->sustain_node->next
										== secondSpell->sustain_node);
									EXPECT(secondSpell && secondSpell->magic_effects_node == nullptr);
								}
							}
						}
					}
				}
			}
		}
		EXPECT(fullState["player"]["mutable_stat"]["custom_dialogue_id"]
			== "phase3e.custom_dialogue");
		EXPECT(sourceSnapshot.player.equipment.size() == 1);
		EXPECT(sourceSnapshot.player.runtimeStat.voidChestInventory.size() == 1);
		EXPECT(sourceSnapshot.player.runtimeStat.playerLootbags.size() == 1);
		EXPECT(sourceSnapshot.player.runtimeStat.playerLootbags[0].key == 0x81234567);
		EXPECT(sourceSnapshot.player.runtimeStat.playerLootbags[0].items.size() == 1);
		EXPECT(fullState["inventories"].size() == 3);
		EXPECT(fullState["inventories"][0]["owner_uid"] == sourceEntity->getUID());
		EXPECT(fullState["inventories"][1]["container"] == "void_chest");
		EXPECT(fullState["inventories"][2]["container"] == "lootbag");
		EXPECT(fullState["inventories"][2]["container_key"] == 0x81234567);
		{
			auto staleSchema = fullState;
			staleSchema["schema_version"] = 18;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(staleSchema,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, error));
            auto oversizedCustomDialogueId = fullState;
            oversizedCustomDialogueId["player"]["mutable_stat"]["custom_dialogue_id"]
                = std::string(64, 'x');
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
                oversizedCustomDialogueId, sourceSnapshot.mapInstance,
                sourceSnapshot.tick, error));
            auto invalidVoidChestCount = fullState;
            invalidVoidChestCount["inventories"][1]["count"] =
                static_cast<std::int64_t>(std::numeric_limits<Sint16>::max()) + 1;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidVoidChestCount,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, error));
            auto mismatchedVoidChestUid = fullState;
            mismatchedVoidChestUid["player"]["mutable_stat"]["void_chest_inventory"][0]
                = static_cast<std::uint32_t>(sourceEntity->getUID() + 1);
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(mismatchedVoidChestUid,
				sourceSnapshot.mapInstance, sourceSnapshot.tick, error));
			auto mismatchedLootbagUid = fullState;
			mismatchedLootbagUid["player"]["mutable_stat"]["player_lootbags"][0]
				["item_uids"][0] = sourceSnapshot.player.runtimeStat.voidChestInventory[0].uid;
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(mismatchedLootbagUid,
				sourceSnapshot.mapInstance, sourceSnapshot.tick, error));
			auto orphanedLootbagItem = fullState;
			orphanedLootbagItem["inventories"][2]["container_key"] = 123U;
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(orphanedLootbagItem,
				sourceSnapshot.mapInstance, sourceSnapshot.tick, error));
			auto invalidLootbagCoordinate = fullState;
			invalidLootbagCoordinate["player"]["mutable_stat"]["player_lootbags"][0]
				["spawn_x"] = static_cast<std::int64_t>(INT32_MAX) + 1;
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidLootbagCoordinate,
				sourceSnapshot.mapInstance, sourceSnapshot.tick, error));
		}
        {
            runtimeIdentityEntity->behavior = &actGate;
            AutomatiaRuntimeGraph::Json gateGraph;
            const bool capturedGate =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, sourceSnapshot.mapInstance, sourceStat->inventory,
                    sourceEntity->getUID(), entity_uids, itemuids,
                    gateGraph, error);
            runtimeIdentityEntity->behavior = &actFlame;
            EXPECT(capturedGate);
            if (capturedGate)
            {
                EXPECT(gateGraph["entities"][1]["behavior"] == "gate");
                auto gateState = fullState;
                gateState["engine_object_graph"] = gateGraph;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
                EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    gateState, sourceSnapshot.mapInstance, restored, error));
                if (restored)
                {
                    const auto restoredPlayerNode = restored->map().entities_map.find(
                        static_cast<Sint32>(sourceEntity->getUID()));
                    EXPECT(restoredPlayerNode != restored->map().entities_map.end());
                    if (restoredPlayerNode != restored->map().entities_map.end())
                    {
                        const auto* const restoredPlayerEntity =
                            static_cast<const Entity*>(restoredPlayerNode->second->element);
                        EXPECT(restoredPlayerEntity->bodyparts.size() == 2);
                        if (restoredPlayerEntity->bodyparts.size() == 2)
                        {
                            const auto firstBodypart = restored->map().entities_map.find(
                                static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                            const auto secondBodypart = restored->map().entities_map.find(
                                static_cast<Sint32>(bodypartTargetEntity->getUID()));
                            EXPECT(firstBodypart != restored->map().entities_map.end());
                            EXPECT(secondBodypart != restored->map().entities_map.end());
                            if (firstBodypart != restored->map().entities_map.end()
                                && secondBodypart != restored->map().entities_map.end())
                            {
                                EXPECT(restoredPlayerEntity->bodyparts[0]
                                    == firstBodypart->second->element);
                                EXPECT(restoredPlayerEntity->bodyparts[1]
                                    == secondBodypart->second->element);
                            }
                        }
                    }
                    const auto found = restored->map().entities_map.find(
                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                    EXPECT(found != restored->map().entities_map.end());
                    EXPECT(found != restored->map().entities_map.end()
                        && static_cast<Entity*>(found->second->element)->behavior
                            == &actGate);
                }
            }
        }
        {
			// Production map loader case 17 keeps the base as a non-creature map
			// Entity, creates the interactive handle without creature registration,
			// and stores only a forward base.parent -> handle UID reference.
			const Uint32 switchEntityAllocatorBefore = entity_uids;
			const std::size_t deletionQueueBaseline = entitiesdeleted.size;
			Entity* const switchBase = new Entity(184, 1,
				&sourceEntities, nullptr);
			Entity* const switchHandle = new Entity(185, 1,
				&sourceEntities, nullptr);
			EXPECT(switchBase != nullptr && switchBase->mynode != nullptr);
			EXPECT(switchHandle != nullptr && switchHandle->mynode != nullptr);
			if (!switchBase || !switchBase->mynode
				|| !switchHandle || !switchHandle->mynode)
			{
				if (switchHandle && switchHandle->mynode)
					list_RemoveNode(switchHandle->mynode);
				if (switchBase && switchBase->mynode)
					list_RemoveNode(switchBase->mynode);
				std::cerr << "production map switch base/handle allocation failed\n";
				return false;
			}
			switchBase->mynode->deconstructor = &EntityDelete::destroy;
			switchHandle->mynode->deconstructor = &EntityDelete::destroy;
			switchBase->sprite = 184;
			switchBase->persistentID = 0;
			// Production capture after three map updates observes the inert base
			// aged to 10 and the initialized, neutral handle aged to 4.
			switchBase->ticks = 10;
			switchBase->x = 40.0;
			switchBase->y = 40.0;
			switchBase->z = 7.5;
			switchBase->sizex = 1;
			switchBase->sizey = 1;
			switchBase->playableFloor = DEFAULT_PLAYABLE_FLOOR;
			switchBase->authoredMapLayer = 0;
			switchBase->flags[PASSABLE] = true;
			switchHandle->sprite = 185;
			switchHandle->behavior = &actSwitch;
			switchHandle->persistentID = 2345;
			switchHandle->ticks = 4;
			switchHandle->x = switchBase->x;
			switchHandle->y = switchBase->y;
			switchHandle->z = 8.5;
			switchHandle->focalz = -4.5;
			switchHandle->sizex = 1;
			switchHandle->sizey = 1;
			switchHandle->roll = PI / 4;
			switchHandle->playableFloor = DEFAULT_PLAYABLE_FLOOR;
			switchHandle->authoredMapLayer = 0;
			switchHandle->flags[PASSABLE] = true;
			switchBase->parent = switchHandle->getUID();
			EXPECT(sourceTileIndex->addEntity(*switchHandle) != nullptr);

            runtimeIdentityEntity->behavior = &actSwitch;
            AutomatiaRuntimeGraph::Json switchGraph;
            const bool capturedSwitch =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, sourceSnapshot.mapInstance, sourceStat->inventory,
                    sourceEntity->getUID(), entity_uids, itemuids,
                    switchGraph, error);
            runtimeIdentityEntity->behavior = &actFlame;
            EXPECT(capturedSwitch);
            if (capturedSwitch)
            {
                EXPECT(switchGraph["entities"][1]["behavior"] == "switch");
				auto findEntityProjection = [&switchGraph](const Uint32 uid) {
					for (std::size_t index = 0;
						index < switchGraph["entities"].size(); ++index)
					{
						if (switchGraph["entities"][index].value(
							"runtime_uid", 0U) == uid)
						{
							return index;
						}
					}
					return switchGraph["entities"].size();
				};
				const std::size_t baseIndex = findEntityProjection(
					switchBase->getUID());
				const std::size_t handleIndex = findEntityProjection(
					switchHandle->getUID());
				EXPECT(baseIndex < switchGraph["entities"].size());
				EXPECT(handleIndex < switchGraph["entities"].size());
				if (baseIndex < switchGraph["entities"].size()
					&& handleIndex < switchGraph["entities"].size())
				{
					EXPECT(switchGraph["entities"][baseIndex]["behavior"]
						== "switch_base");
					EXPECT(switchGraph["entities"][handleIndex]["behavior"]
						== "switch");
					EXPECT(switchGraph["entities"][baseIndex]["parent_uid"]
						== switchHandle->getUID());
					EXPECT(switchGraph["entities"][baseIndex]["age_ticks"] == 10U);
					EXPECT(switchGraph["entities"][handleIndex]["parent_uid"] == 0U);
					EXPECT(switchGraph["entities"][handleIndex]["age_ticks"] == 4U);
					EXPECT(switchGraph["entities"][handleIndex]["children"].empty());
					std::string rejection;
					EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						switchGraph, sourceSnapshot.mapInstance, rejection));

					auto outOfRangeEntityAge = switchGraph;
						outOfRangeEntityAge["entities"][baseIndex]["age_ticks"] =
							static_cast<std::uint64_t>(UINT32_MAX) + 1U;
					rejection.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						outOfRangeEntityAge, sourceSnapshot.mapInstance, rejection));
					EXPECT(rejection.find(
						"engine entity identity is duplicate or out of range")
						!= std::string::npos);

					auto unresolvedSwitchBase = switchGraph;
					unresolvedSwitchBase["entities"][baseIndex]["parent_uid"] = UINT32_MAX;
					rejection.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						unresolvedSwitchBase, sourceSnapshot.mapInstance, rejection));
					EXPECT(rejection.find("parent identity is unresolved")
						!= std::string::npos);

					auto uninitializedSwitchHandle = switchGraph;
					uninitializedSwitchHandle["entities"][handleIndex]["age_ticks"]
						= std::uint64_t{0};
					rejection.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						uninitializedSwitchHandle, sourceSnapshot.mapInstance, rejection));
					EXPECT(rejection.find(
						"does not reference its supported map-created off-state handle")
						!= std::string::npos);

					auto wrongSwitchHandle = switchGraph;
					wrongSwitchHandle["entities"][baseIndex]["parent_uid"]
						= sourceEntity->getUID();
					rejection.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						wrongSwitchHandle, sourceSnapshot.mapInstance, rejection));
					EXPECT(rejection.find(
						"does not reference its supported map-created off-state handle")
						!= std::string::npos);

					auto alteredSwitchHandle = switchGraph;
					alteredSwitchHandle["entities"][handleIndex]["rotation"][2] = 0.0;
					rejection.clear();
					EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
						alteredSwitchHandle, sourceSnapshot.mapInstance, rejection));
					EXPECT(rejection.find(
						"does not reference its supported map-created off-state handle")
						!= std::string::npos);
				}
                auto switchState = fullState;
                switchState["engine_object_graph"] = switchGraph;
                switchState["allocators"]["entity_uids_next"] = entity_uids;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
                const bool preparedSwitch =
                    AutomatiaDetachedWorld::prepareCheckpointCandidate(
                        switchState, sourceSnapshot.mapInstance, restored, error);
                if (!preparedSwitch)
                {
                    std::cerr << "switch pair candidate restore failed: "
                        << error << '\n';
                }
                EXPECT(preparedSwitch);
                if (restored)
                {
                    const bool spellCallbacksValid =
                        restored->validateRuntimeCallbackBindings(error);
                    if (!spellCallbacksValid)
                    {
                        std::cerr << "active Spell callback validation failed: "
                            << error << std::endl;
                    }
                    EXPECT(spellCallbacksValid);
                    const auto found = restored->map().entities_map.find(
                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                    EXPECT(found != restored->map().entities_map.end());
                    EXPECT(found != restored->map().entities_map.end()
                        && static_cast<Entity*>(found->second->element)->behavior
                            == &actSwitch);
                    const Stat* const restoredSpellStat = restored->productionStat(0);
                    const Player* const restoredSpellPlayer = restored->productionPlayer(0);
                    EXPECT(restoredSpellStat != nullptr);
                    EXPECT(restoredSpellPlayer != nullptr);
                    if (restoredSpellStat && restoredSpellPlayer)
                    {
                        EXPECT(restoredSpellStat->magic_effects.size == 1);
                        const node_t* const restoredSpellNode =
                            restoredSpellStat->magic_effects.first;
                        EXPECT(restoredSpellNode != nullptr);
                        if (restoredSpellNode)
                        {
                            EXPECT(restoredSpellNode->list
                                == &restoredSpellStat->magic_effects);
                            EXPECT(restoredSpellNode->size == sizeof(spell_t));
                            EXPECT(restoredSpellNode->deconstructor == &spellDeconstructor);
                            const auto* const restoredSpell =
                                static_cast<const spell_t*>(restoredSpellNode->element);
                            EXPECT(restoredSpell != nullptr);
                            if (restoredSpell)
                            {
                                EXPECT(restoredSpell->magic_effects_node
                                    == restoredSpellNode);
                                EXPECT(restoredSpell->life_time == 23);
                                EXPECT(restoredSpell->caster == sourceEntity->getUID());
                                EXPECT(restoredSpell->elements.size
                                    == activeEffect->elements.size);
                                if (restoredSpell->elements.first)
                                {
                                    const auto* const restoredRoot =
                                        static_cast<const spellElement_t*>(
                                            restoredSpell->elements.first->element);
                                    EXPECT(restoredRoot != nullptr);
                                    EXPECT(restoredRoot && restoredRoot->node
                                        == restoredSpell->elements.first);
                                }
                            }
                        }
                        AutomatiaEvidence::PlayerState restoredSpellProjection;
                        std::string restoredSpellProjectionError;
                        EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                            *restoredSpellPlayer, *restoredSpellStat,
                            restoredSpellProjection, restoredSpellProjectionError));
                        EXPECT(restoredSpellProjection.runtimeStat.activeSpells.size()
                            == sourceSnapshot.player.runtimeStat.activeSpells.size());
                        if (restoredSpellProjection.runtimeStat.activeSpells.size() == 1)
                        {
                            const auto& actual =
                                restoredSpellProjection.runtimeStat.activeSpells.front();
                            const auto& expected =
                                sourceSnapshot.player.runtimeStat.activeSpells.front();
                            EXPECT(actual.id == expected.id);
                            EXPECT(actual.internalName == expected.internalName);
                            EXPECT(actual.lifeTime == expected.lifeTime);
                            EXPECT(actual.distance == expected.distance);
                            EXPECT(actual.elements.size() == expected.elements.size());
                            AutomatiaEvidence::Snapshot roundTripSnapshot = sourceSnapshot;
                            roundTripSnapshot.player = restoredSpellProjection;
                            AutomatiaBugCapsule::Json roundTripRuntimeState;
                            std::string roundTripError;
                            const bool roundTripSerialized =
                                AutomatiaBugCapsule::makeFullRuntimeState(
                                    roundTripSnapshot, entity_uids, itemuids,
                                    roundTripRuntimeState, roundTripError);
                            EXPECT(roundTripSerialized);
                            if (roundTripSerialized)
                            {
                                EXPECT(roundTripRuntimeState["player"]["mutable_stat"]
                                    ["active_spells"]
                                    == fullState["player"]["mutable_stat"]["active_spells"]);
                            }
                        }
                    }
					const auto restoredBaseNode =
						restored->map().entities_map.find(
							static_cast<Sint32>(switchBase->getUID()));
					const auto restoredHandleNode =
						restored->map().entities_map.find(
							static_cast<Sint32>(switchHandle->getUID()));
					EXPECT(restoredBaseNode != restored->map().entities_map.end());
					EXPECT(restoredHandleNode != restored->map().entities_map.end());
					if (restoredBaseNode != restored->map().entities_map.end()
						&& restoredHandleNode != restored->map().entities_map.end())
					{
						const auto* const restoredBase = static_cast<const Entity*>(
							restoredBaseNode->second->element);
						const auto* const restoredHandle = static_cast<const Entity*>(
							restoredHandleNode->second->element);
						EXPECT(restoredBase->behavior == nullptr);
						EXPECT(restoredBase->parent == restoredHandle->getUID());
						EXPECT(restoredBase->ticks == switchBase->ticks);
						EXPECT(restoredHandle->behavior == &actSwitch);
						EXPECT(restoredHandle->ticks == switchHandle->ticks);
						EXPECT(restoredBase->myCreatureListNode == nullptr);
						EXPECT(restoredHandle->myCreatureListNode == nullptr);
					}
					{
						auto missingSpellCallbackState = switchState;
						missingSpellCallbackState["player"]["mutable_stat"]
							["active_spells"][0]["elements"][0]["element_id"] = INT32_MAX;
						missingSpellCallbackState["player"]["mutable_stat"]
							["active_spells"][0]["elements"][0]["internal_name"]
							= "automatia_missing_spell_element_callback";
						// Keep the canonical hash internally consistent so this negative case
						// reaches the intended production-definition/callback validator rather
						// than being rejected earlier as altered capsule data.
						auto missingSpellProjection = sourceSnapshot;
						missingSpellProjection.player.runtimeStat.activeSpells[0]
							.elements[0].elementId = INT32_MAX;
						missingSpellProjection.player.runtimeStat.activeSpells[0]
							.elements[0].internalName =
								"automatia_missing_spell_element_callback";
						const auto missingSpellHashes =
							AutomatiaEvidence::hashSnapshot(missingSpellProjection);
						missingSpellCallbackState["canonical_hashes"]["PLAYER_RUNTIME"] =
							AutomatiaEvidence::hashToHex(
								missingSpellHashes.categories.at("PLAYER_RUNTIME"));
						std::unique_ptr<AutomatiaDetachedWorld::CandidateMap>
							missingSpellCallbackCandidate;
						EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
							missingSpellCallbackState, sourceSnapshot.mapInstance,
							missingSpellCallbackCandidate, error));
						if (missingSpellCallbackCandidate)
						{
							const Stat* const malformedSpellStat =
								missingSpellCallbackCandidate->productionStat(0);
							const node_t* const malformedSpellNode = malformedSpellStat
								? malformedSpellStat->magic_effects.first : nullptr;
							const spell_t* const malformedSpell = malformedSpellNode
								? static_cast<const spell_t*>(malformedSpellNode->element) : nullptr;
							const node_t* const malformedElementNode = malformedSpell
								? malformedSpell->elements.first : nullptr;
							const spellElement_t* const malformedElement = malformedElementNode
								? static_cast<const spellElement_t*>(malformedElementNode->element)
								: nullptr;
							EXPECT(malformedElement != nullptr);
							EXPECT(malformedElement
								&& malformedElement->elementID == INT32_MAX);
							EXPECT(malformedElement
								&& std::strcmp(malformedElement->element_internal_name,
									"automatia_missing_spell_element_callback") == 0);
							EXPECT(!missingSpellCallbackCandidate
								->validateRuntimeCallbackBindings(error));
							EXPECT(error.find("element definition")
								!= std::string::npos);
						}
					}
					{
						auto mismatchedSpellDefinitionState = switchState;
						mismatchedSpellDefinitionState["player"]["mutable_stat"]
							["active_spells"][0]["internal_name"]
							= "automatia_mismatched_spell_definition";
						auto mismatchedSpellProjection = sourceSnapshot;
						mismatchedSpellProjection.player.runtimeStat.activeSpells[0]
							.internalName = "automatia_mismatched_spell_definition";
						const auto mismatchedSpellHashes =
							AutomatiaEvidence::hashSnapshot(mismatchedSpellProjection);
						mismatchedSpellDefinitionState["canonical_hashes"]["PLAYER_RUNTIME"] =
							AutomatiaEvidence::hashToHex(
								mismatchedSpellHashes.categories.at("PLAYER_RUNTIME"));
						std::unique_ptr<AutomatiaDetachedWorld::CandidateMap>
							mismatchedSpellDefinitionCandidate;
						EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
							mismatchedSpellDefinitionState, sourceSnapshot.mapInstance,
							mismatchedSpellDefinitionCandidate, error));
						if (mismatchedSpellDefinitionCandidate)
						{
							EXPECT(!mismatchedSpellDefinitionCandidate
								->validateRuntimeCallbackBindings(error));
							EXPECT(error.find("production definition")
								!= std::string::npos);
						}
					}
					}
				}
			list_RemoveNode(switchHandle->mynode);
			list_RemoveNode(switchBase->mynode);
			EXPECT(sourceEntities.size == 3);
			EXPECT(sourceCreatures.size == 2);
			EXPECT(map.entities_map.size() == 3);
			EXPECT(entitiesdeleted.size == deletionQueueBaseline + 2);
			// The production destructor has completed; it leaves deferred marker
			// nodes for the next quiescent boundary. Retire only this fixture's
			// markers, preserving any queue entries that predated the fixture.
			while (entitiesdeleted.size > deletionQueueBaseline)
			{
				list_RemoveNode(entitiesdeleted.last);
			}
			EXPECT(entitiesdeleted.size == deletionQueueBaseline);
			// These scoped regression objects are now fully unregistered, so keep
			// subsequent baseline fixture capsules paired with their original cursor.
			entity_uids = switchEntityAllocatorBefore;
        }
        {
			const Sint32 oldModel = runtimeIdentityEntity->ceilingTileModel;
			const Sint32 oldDirection = runtimeIdentityEntity->ceilingTileDir;
			const Sint32 oldAllowTrap = runtimeIdentityEntity->ceilingTileAllowTrap;
			const Sint32 oldBreakable = runtimeIdentityEntity->ceilingTileBreakable;
			runtimeIdentityEntity->behavior = &actCeilingTile;
			runtimeIdentityEntity->ceilingTileModel = 676;
			runtimeIdentityEntity->ceilingTileDir = 3;
			runtimeIdentityEntity->ceilingTileAllowTrap = 1;
			runtimeIdentityEntity->ceilingTileBreakable = 1;
			AutomatiaRuntimeGraph::Json ceilingTileGraph;
			const bool capturedCeilingTile =
				AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
					map, sourceSnapshot.mapInstance, sourceStat->inventory,
					 sourceEntity->getUID(), entity_uids, itemuids,
					 ceilingTileGraph, error);
			runtimeIdentityEntity->behavior = &actFlame;
			runtimeIdentityEntity->ceilingTileModel = oldModel;
			runtimeIdentityEntity->ceilingTileDir = oldDirection;
			runtimeIdentityEntity->ceilingTileAllowTrap = oldAllowTrap;
			runtimeIdentityEntity->ceilingTileBreakable = oldBreakable;
			EXPECT(capturedCeilingTile);
			if (capturedCeilingTile)
			{
				EXPECT(ceilingTileGraph["entities"][1]["behavior"] == "ceiling_tile");
				auto ceilingTileState = fullState;
				ceilingTileState["engine_object_graph"] = ceilingTileGraph;
				std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
				EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
					ceilingTileState, sourceSnapshot.mapInstance, restored, error));
				if (restored)
				{
					const auto found = restored->map().entities_map.find(
						static_cast<Sint32>(runtimeIdentityEntity->getUID()));
					EXPECT(found != restored->map().entities_map.end());
					if (found != restored->map().entities_map.end())
					{
						const Entity* const restoredEntity =
							static_cast<Entity*>(found->second->element);
						EXPECT(restoredEntity->behavior == &actCeilingTile);
						EXPECT(restoredEntity->ceilingTileModel == 676);
						EXPECT(restoredEntity->ceilingTileDir == 3);
						EXPECT(restoredEntity->ceilingTileAllowTrap == 1);
						EXPECT(restoredEntity->ceilingTileBreakable == 1);
                        }
                    }
                }
			}
        {
			const Sint32 oldInteractingUid = runtimeIdentityEntity->skill[0];
			const Sint32 oldAmbience = runtimeIdentityEntity->shrineAmbience;
			const Sint32 oldInitialized = runtimeIdentityEntity->shrineInit;
			runtimeIdentityEntity->behavior = &actAssistShrine;
			runtimeIdentityEntity->skill[0] = static_cast<Sint32>(sourceEntity->getUID());
			runtimeIdentityEntity->shrineAmbience = 117;
			runtimeIdentityEntity->shrineInit = 1;
			AutomatiaRuntimeGraph::Json assistShrineGraph;
			const bool capturedInteractingAssistShrine =
				AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
					map, sourceSnapshot.mapInstance, sourceStat->inventory,
					sourceEntity->getUID(), entity_uids, itemuids,
					assistShrineGraph, error);
			runtimeIdentityEntity->behavior = &actFlame;
			runtimeIdentityEntity->skill[0] = oldInteractingUid;
			runtimeIdentityEntity->shrineAmbience = oldAmbience;
			runtimeIdentityEntity->shrineInit = oldInitialized;
			EXPECT(!capturedInteractingAssistShrine);
			EXPECT(error.find("live Assist Shrine is outside the verified unassisted single-player callback state")
				!= std::string::npos);
        }
        {
			std::array<Sint32, 12> oldLightSkills{};
			for (std::size_t index = 0; index < oldLightSkills.size(); ++index)
			{
				oldLightSkills[index] = runtimeIdentityEntity->skill[index];
				runtimeIdentityEntity->skill[index] = static_cast<Sint32>(index + 20);
			}
			runtimeIdentityEntity->behavior = &actLightSource;
			AutomatiaRuntimeGraph::Json lightSourceGraph;
			const bool capturedLightSource =
				AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
					map, sourceSnapshot.mapInstance, sourceStat->inventory,
					sourceEntity->getUID(), entity_uids, itemuids,
					lightSourceGraph, error);
			runtimeIdentityEntity->behavior = &actFlame;
			for (std::size_t index = 0; index < oldLightSkills.size(); ++index)
			{
				runtimeIdentityEntity->skill[index] = oldLightSkills[index];
			}
			EXPECT(capturedLightSource);
			if (capturedLightSource)
			{
				EXPECT(lightSourceGraph["entities"][1]["behavior"] == "light_source");
				auto lightSourceState = fullState;
				lightSourceState["engine_object_graph"] = lightSourceGraph;
				std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
				EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
					lightSourceState, sourceSnapshot.mapInstance, restored, error));
				if (restored)
				{
					const auto found = restored->map().entities_map.find(
						static_cast<Sint32>(runtimeIdentityEntity->getUID()));
					EXPECT(found != restored->map().entities_map.end());
					if (found != restored->map().entities_map.end())
					{
						const Entity* const restoredEntity =
							static_cast<Entity*>(found->second->element);
						EXPECT(restoredEntity->behavior == &actLightSource);
						for (std::size_t index = 0; index < oldLightSkills.size(); ++index)
						{
							EXPECT(restoredEntity->skill[index]
								== static_cast<Sint32>(index + 20));
						}
					}
				}
			}
        }
        {
			std::array<Sint32, 16> oldDecorationSkills{};
			for (std::size_t index = 0; index < oldDecorationSkills.size(); ++index)
			{
				oldDecorationSkills[index] = runtimeIdentityEntity->skill[index];
				runtimeIdentityEntity->skill[index] = static_cast<Sint32>(index + 40);
			}
			runtimeIdentityEntity->behavior = &actFloorDecoration;
			AutomatiaRuntimeGraph::Json floorDecorationGraph;
			const bool capturedFloorDecoration =
				AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
					map, sourceSnapshot.mapInstance, sourceStat->inventory,
					sourceEntity->getUID(), entity_uids, itemuids,
					floorDecorationGraph, error);
			runtimeIdentityEntity->behavior = &actFlame;
			for (std::size_t index = 0; index < oldDecorationSkills.size(); ++index)
			{
				runtimeIdentityEntity->skill[index] = oldDecorationSkills[index];
			}
			EXPECT(capturedFloorDecoration);
			if (capturedFloorDecoration)
			{
				EXPECT(floorDecorationGraph["entities"][1]["behavior"]
					== "floor_decoration");
				auto floorDecorationState = fullState;
				floorDecorationState["engine_object_graph"] = floorDecorationGraph;
				std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
				EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
					floorDecorationState, sourceSnapshot.mapInstance, restored, error));
				if (restored)
				{
					const auto found = restored->map().entities_map.find(
						static_cast<Sint32>(runtimeIdentityEntity->getUID()));
					EXPECT(found != restored->map().entities_map.end());
					if (found != restored->map().entities_map.end())
					{
						const Entity* const restoredEntity =
							static_cast<Entity*>(found->second->element);
						EXPECT(restoredEntity->behavior == &actFloorDecoration);
						for (std::size_t index = 0; index < oldDecorationSkills.size(); ++index)
						{
							EXPECT(restoredEntity->skill[index]
								== static_cast<Sint32>(index + 40));
						}
					}
				}
			}
        }
		{
			const Sint32 oldColliderMaxHP = runtimeIdentityEntity->colliderMaxHP;
			const Sint32 oldColliderDiggable = runtimeIdentityEntity->colliderDiggable;
			const Sint32 oldColliderHasCollision = runtimeIdentityEntity->colliderHasCollision;
			const Sint32 oldColliderInit = runtimeIdentityEntity->colliderInit;
			const Sint32 oldColliderSprite = runtimeIdentityEntity->sprite;
			const bool oldColliderPassable = runtimeIdentityEntity->flags[PASSABLE];
			const bool oldColliderBurnable = runtimeIdentityEntity->flags[BURNABLE];
			const bool oldColliderBurning = runtimeIdentityEntity->flags[BURNING];
			const auto oldColliderBehavior = runtimeIdentityEntity->behavior;
			EXPECT(runtimeIdentityEntity->light == nullptr);
			if (runtimeIdentityEntity->light == nullptr)
			{
				runtimeIdentityEntity->colliderMaxHP = 0;
				runtimeIdentityEntity->colliderDiggable = 0;
				runtimeIdentityEntity->colliderHasCollision = 0;
				runtimeIdentityEntity->colliderInit = 0;
				runtimeIdentityEntity->flags[PASSABLE] = false;
				runtimeIdentityEntity->flags[BURNABLE] = false;
				runtimeIdentityEntity->flags[BURNING] = false;
				runtimeIdentityEntity->behavior = &actColliderDecoration;
				AutomatiaRuntimeGraph::Json passiveColliderGraph;
				const bool capturedPassiveCollider =
					AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
						map, sourceSnapshot.mapInstance, sourceStat->inventory,
						sourceEntity->getUID(), entity_uids, itemuids,
						passiveColliderGraph, error);
				EXPECT(capturedPassiveCollider);
				if (capturedPassiveCollider)
				{
					EXPECT(passiveColliderGraph["entities"][1]["behavior"]
						== "passive_collider_decoration");
					auto passiveColliderState = fullState;
					passiveColliderState["engine_object_graph"] = passiveColliderGraph;
					std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
					EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
						passiveColliderState, sourceSnapshot.mapInstance, restored, error));
					if (restored)
					{
						auto found = restored->map().entities_map.find(
							static_cast<Sint32>(runtimeIdentityEntity->getUID()));
						EXPECT(found != restored->map().entities_map.end());
						if (found != restored->map().entities_map.end())
						{
							auto* restoredCollider =
								static_cast<Entity*>(found->second->element);
							EXPECT(restoredCollider->behavior == &actColliderDecoration);
						EXPECT(restoredCollider->colliderMaxHP == 0);
						EXPECT(restoredCollider->colliderDiggable == 0);
						EXPECT(restoredCollider->colliderHasCollision == 0);
						EXPECT(restoredCollider->light == nullptr);

						auto malformedColliderState = passiveColliderState;
						malformedColliderState["engine_object_graph"]["entities"][1]
							["skills"][9] = 1;
						std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> rejected;
						EXPECT(!AutomatiaDetachedWorld::prepareCheckpointCandidate(
							malformedColliderState, sourceSnapshot.mapInstance,
							rejected, error));
						EXPECT(error.find("passive collider identity")
							!= std::string::npos);

						actColliderDecoration(runtimeIdentityEntity);
						actColliderDecoration(restoredCollider);
						EXPECT(runtimeIdentityEntity->colliderInit == 1);
						EXPECT(restoredCollider->colliderInit
							== runtimeIdentityEntity->colliderInit);
						EXPECT(runtimeIdentityEntity->flags[PASSABLE]);
						EXPECT(restoredCollider->flags[PASSABLE]
							== runtimeIdentityEntity->flags[PASSABLE]);
					}
				}
				if (capturedPassiveCollider)
				{
					runtimeIdentityEntity->colliderHasCollision = 1;
					runtimeIdentityEntity->flags[PASSABLE] = false;
					runtimeIdentityEntity->sprite = 0;
					runtimeIdentityEntity->colliderInit = 0;
					AutomatiaRuntimeGraph::Json solidColliderGraph;
					const bool capturedSolidCollider =
						AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
							map, sourceSnapshot.mapInstance, sourceStat->inventory,
							sourceEntity->getUID(), entity_uids, itemuids,
							solidColliderGraph, error);
					EXPECT(capturedSolidCollider);
					if (capturedSolidCollider)
					{
						EXPECT(solidColliderGraph["entities"][1]["behavior"]
							== "solid_passive_collider_decoration");
						auto solidColliderState = fullState;
						solidColliderState["engine_object_graph"] = solidColliderGraph;
						std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
						EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
							solidColliderState, sourceSnapshot.mapInstance, restored, error));
						if (restored)
						{
							auto found = restored->map().entities_map.find(
								static_cast<Sint32>(runtimeIdentityEntity->getUID()));
						EXPECT(found != restored->map().entities_map.end());
						if (found != restored->map().entities_map.end())
						{
							auto* restoredCollider =
								static_cast<Entity*>(found->second->element);
							EXPECT(restoredCollider->colliderHasCollision == 1);
							EXPECT(!restoredCollider->flags[PASSABLE]);
							actColliderDecoration(runtimeIdentityEntity);
							actColliderDecoration(restoredCollider);
							EXPECT(runtimeIdentityEntity->colliderInit == 1);
							EXPECT(restoredCollider->colliderInit == 1);
							EXPECT(!runtimeIdentityEntity->flags[PASSABLE]);
							EXPECT(!restoredCollider->flags[PASSABLE]);
						}
						auto malformedSolid = solidColliderState;
						malformedSolid["engine_object_graph"]["entities"][1]
							["flags"][PASSABLE] = true;
						std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> rejected;
						EXPECT(!AutomatiaDetachedWorld::prepareCheckpointCandidate(
							malformedSolid, sourceSnapshot.mapInstance, rejected, error));
						EXPECT(error.find("solid passive collider") != std::string::npos);
					}
				}
			}
			runtimeIdentityEntity->sprite = oldColliderSprite;
			runtimeIdentityEntity->colliderHasCollision = oldColliderHasCollision;
			runtimeIdentityEntity->flags[PASSABLE] = oldColliderPassable;
			}
			runtimeIdentityEntity->colliderMaxHP = oldColliderMaxHP;
		runtimeIdentityEntity->colliderDiggable = oldColliderDiggable;
		runtimeIdentityEntity->colliderHasCollision = oldColliderHasCollision;
		runtimeIdentityEntity->colliderInit = oldColliderInit;
		runtimeIdentityEntity->flags[PASSABLE] = oldColliderPassable;
		runtimeIdentityEntity->flags[BURNABLE] = oldColliderBurnable;
			runtimeIdentityEntity->flags[BURNING] = oldColliderBurning;
			runtimeIdentityEntity->behavior = oldColliderBehavior;
        }
        }
        {
            const auto oldCircuitBehavior = runtimeIdentityEntity->behavior;
            const Sint32 oldCircuitSprite = runtimeIdentityEntity->sprite;
            const bool oldCircuitPassable = runtimeIdentityEntity->flags[PASSABLE];
            const bool oldCircuitInvisible = runtimeIdentityEntity->flags[INVISIBLE];
            runtimeIdentityEntity->behavior = &actCircuit;
            AutomatiaRuntimeGraph::Json circuitGraph;
            const bool capturedCircuit =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, sourceSnapshot.mapInstance, sourceStat->inventory,
                    sourceEntity->getUID(), entity_uids, itemuids,
                    circuitGraph, error);
            EXPECT(capturedCircuit);
            if (capturedCircuit)
            {
                EXPECT(circuitGraph["entities"][1]["behavior"] == "circuit");
                auto circuitState = fullState;
                circuitState["engine_object_graph"] = circuitGraph;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
                EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    circuitState, sourceSnapshot.mapInstance, restored, error));
                if (restored)
                {
                    const auto found = restored->map().entities_map.find(
                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                    EXPECT(found != restored->map().entities_map.end());
                    if (found != restored->map().entities_map.end())
                    {
                        auto* restoredCircuit =
                            static_cast<Entity*>(found->second->element);
                        EXPECT(restoredCircuit->behavior == &actCircuit);
                        const Uint32 oldServerFlags = svFlags;
                        svFlags &= ~SV_FLAG_CHEATS;
                        actCircuit(runtimeIdentityEntity);
                        actCircuit(restoredCircuit);
                        svFlags = oldServerFlags;
                        EXPECT(runtimeIdentityEntity->sprite == 18);
                        EXPECT(restoredCircuit->sprite == runtimeIdentityEntity->sprite);
                        EXPECT(runtimeIdentityEntity->flags[INVISIBLE]);
                        EXPECT(restoredCircuit->flags[INVISIBLE]
                            == runtimeIdentityEntity->flags[INVISIBLE]);
                        EXPECT(runtimeIdentityEntity->flags[PASSABLE]);
                        EXPECT(restoredCircuit->flags[PASSABLE]
                            == runtimeIdentityEntity->flags[PASSABLE]);
                    }
                }
            }
            runtimeIdentityEntity->behavior = oldCircuitBehavior;
            runtimeIdentityEntity->sprite = oldCircuitSprite;
            runtimeIdentityEntity->flags[PASSABLE] = oldCircuitPassable;
            runtimeIdentityEntity->flags[INVISIBLE] = oldCircuitInvisible;
        }
        {
            const auto oldFurnitureBehavior = runtimeIdentityEntity->behavior;
            const auto oldFurnitureSkills = std::array<Sint32, 5>{
                runtimeIdentityEntity->furnitureType,
                runtimeIdentityEntity->furnitureInit,
                runtimeIdentityEntity->furnitureHealth,
                runtimeIdentityEntity->furnitureMaxHealth,
                runtimeIdentityEntity->furnitureOldHealth};
            const bool oldFurnitureBurnable = runtimeIdentityEntity->flags[BURNABLE];
            const bool oldFurnitureBurning = runtimeIdentityEntity->flags[BURNING];
            BaronyRNG::State oldFurnitureEntityRng;
            const bool hadFurnitureEntityRng = runtimeIdentityEntity->entity_rng != nullptr;
            if (hadFurnitureEntityRng)
            {
                oldFurnitureEntityRng = runtimeIdentityEntity->entity_rng->snapshot();
            }
            runtimeIdentityEntity->behavior = &actFurniture;
            runtimeIdentityEntity->furnitureType = FURNITURE_TABLE;
            runtimeIdentityEntity->furnitureInit = 0;
            runtimeIdentityEntity->furnitureHealth = 0;
            runtimeIdentityEntity->furnitureMaxHealth = 0;
            runtimeIdentityEntity->furnitureOldHealth = 0;
            runtimeIdentityEntity->flags[BURNING] = false;
            AutomatiaRuntimeGraph::Json furnitureGraph;
            const bool capturedFurniture =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, sourceSnapshot.mapInstance, sourceStat->inventory,
                    sourceEntity->getUID(), entity_uids, itemuids,
                    furnitureGraph, error);
            EXPECT(capturedFurniture);
            if (capturedFurniture)
            {
				EXPECT(furnitureGraph["schema_version"] == 44);
                EXPECT(furnitureGraph["entities"][1]["behavior"]
                    == "furniture_table_init");
                auto tableItemLinkGraph = furnitureGraph;
                const auto tableItemUid = tableItemLinkGraph["allocators"]
                    ["entity_uids_next"].get<std::uint32_t>();
                auto tableItemRecord = tableItemLinkGraph["entities"][1];
                tableItemRecord["runtime_uid"] = tableItemUid;
                tableItemRecord["behavior"] = "item";
                tableItemRecord["registration_order"] =
                    tableItemLinkGraph["entities"].size();
                tableItemRecord["parent_uid"] = static_cast<std::uint32_t>(0);
				tableItemRecord["children"] = AutomatiaRuntimeGraph::Json::array();
				tableItemRecord["child_orders"] = AutomatiaRuntimeGraph::Json::array();
				tableItemRecord["owned_spell_children"] = AutomatiaRuntimeGraph::Json::array();
				tableItemRecord["child_layout"] = AutomatiaRuntimeGraph::Json::array();
                tableItemRecord["world_ui_registered"] = false;
                tableItemRecord["world_ui_order"] = static_cast<std::uint32_t>(0);
                tableItemLinkGraph["entities"][1]["parent_uid"] = tableItemUid;
                tableItemLinkGraph["entities"].push_back(tableItemRecord);
                tableItemLinkGraph["allocators"]["entity_uids_next"] = tableItemUid + 1;
                const bool linkedTableGraphValid =
                    AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                        tableItemLinkGraph, sourceSnapshot.mapInstance, error);
                if (!linkedTableGraphValid)
                {
                    std::cerr << "table item-link fixture rejected: " << error << '\n';
                }
                EXPECT(linkedTableGraphValid);
                auto invalidTableItemLink = tableItemLinkGraph;
				invalidTableItemLink["entities"][tableItemLinkGraph["entities"].size() - 1]
					["behavior"] = "none";
                const bool invalidTableItemLinkAccepted =
                    AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                        invalidTableItemLink, sourceSnapshot.mapInstance, error);
                EXPECT(!invalidTableItemLinkAccepted);
                EXPECT(error.find("does not resolve to an item") != std::string::npos);
                auto furnitureState = fullState;
                furnitureState["engine_object_graph"] = furnitureGraph;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
                EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    furnitureState, sourceSnapshot.mapInstance, restored, error));
                if (restored)
                {
                    const auto found = restored->map().entities_map.find(
                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                    EXPECT(found != restored->map().entities_map.end());
                    if (found != restored->map().entities_map.end())
                    {
                        auto* restoredFurniture =
                            static_cast<Entity*>(found->second->element);
                        EXPECT(restoredFurniture->behavior == &actFurniture);
                        EXPECT(restoredFurniture->entity_rng != nullptr);
                        if (runtimeIdentityEntity->entity_rng
                            && restoredFurniture->entity_rng)
                        {
                            const auto sourceRngBefore =
                                runtimeIdentityEntity->entity_rng->snapshot();
                            const auto candidateRngBefore =
                                restoredFurniture->entity_rng->snapshot();
                            EXPECT(sourceRngBefore.seeded == candidateRngBefore.seeded);
                            EXPECT(sourceRngBefore.seed_size == candidateRngBefore.seed_size);
                            EXPECT(sourceRngBefore.i1 == candidateRngBefore.i1);
                            EXPECT(sourceRngBefore.i2 == candidateRngBefore.i2);
                            EXPECT(sourceRngBefore.seed == candidateRngBefore.seed);
                            EXPECT(sourceRngBefore.buffer == candidateRngBefore.buffer);
                            EXPECT(sourceRngBefore.bytes_read == candidateRngBefore.bytes_read);

                            actFurniture(runtimeIdentityEntity);
                            actFurniture(restoredFurniture);
                            EXPECT(runtimeIdentityEntity->furnitureInit == 1);
                            EXPECT(restoredFurniture->furnitureInit == 1);
                            EXPECT(runtimeIdentityEntity->furnitureHealth >= 15);
                            EXPECT(runtimeIdentityEntity->furnitureHealth <= 19);
                            EXPECT(restoredFurniture->furnitureHealth
                                == runtimeIdentityEntity->furnitureHealth);
                            EXPECT(restoredFurniture->furnitureMaxHealth
                                == runtimeIdentityEntity->furnitureMaxHealth);
                            EXPECT(restoredFurniture->furnitureOldHealth
                                == runtimeIdentityEntity->furnitureOldHealth);
                            EXPECT(runtimeIdentityEntity->flags[BURNABLE]);
                            EXPECT(restoredFurniture->flags[BURNABLE]
                                == runtimeIdentityEntity->flags[BURNABLE]);

                            const auto sourceRngAfter =
                                runtimeIdentityEntity->entity_rng->snapshot();
                            const auto candidateRngAfter =
                                restoredFurniture->entity_rng->snapshot();
                            EXPECT(sourceRngAfter.seeded == candidateRngAfter.seeded);
                            EXPECT(sourceRngAfter.seed_size == candidateRngAfter.seed_size);
                            EXPECT(sourceRngAfter.i1 == candidateRngAfter.i1);
                            EXPECT(sourceRngAfter.i2 == candidateRngAfter.i2);
                            EXPECT(sourceRngAfter.seed == candidateRngAfter.seed);
                            EXPECT(sourceRngAfter.buffer == candidateRngAfter.buffer);
                            EXPECT(sourceRngAfter.bytes_read == candidateRngAfter.bytes_read);

                            AutomatiaRuntimeGraph::Json activeFurnitureGraph;
                            EXPECT(AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                                map, sourceSnapshot.mapInstance, sourceStat->inventory,
                                sourceEntity->getUID(), entity_uids, itemuids,
                                activeFurnitureGraph, error));
                            EXPECT(activeFurnitureGraph["entities"][1]["behavior"]
                                == "furniture_table_active");
                            auto activeFurnitureState = fullState;
                            activeFurnitureState["engine_object_graph"] =
                                activeFurnitureGraph;
                            for (auto& rngStream : activeFurnitureState["rng_streams"])
                            {
                                if (rngStream.value("name", std::string{})
                                    == "entity:runtime:"
                                        + std::to_string(runtimeIdentityEntity->getUID()))
                                {
                                    AutomatiaRuntimeGraph::Json seed =
                                        AutomatiaRuntimeGraph::Json::array();
                                    AutomatiaRuntimeGraph::Json buffer =
                                        AutomatiaRuntimeGraph::Json::array();
                                    for (const auto value : sourceRngAfter.seed)
                                        seed.push_back(value);
                                    for (const auto value : sourceRngAfter.buffer)
                                        buffer.push_back(value);
                                    rngStream["seeded"] = sourceRngAfter.seeded;
                                    rngStream["seed_size"] = sourceRngAfter.seed_size;
                                    rngStream["index1"] = sourceRngAfter.i1;
                                    rngStream["index2"] = sourceRngAfter.i2;
                                    rngStream["bytes_read"] = sourceRngAfter.bytes_read;
                                    rngStream["seed"] = std::move(seed);
                                    rngStream["buffer"] = std::move(buffer);
                                }
                            }
                            AutomatiaEvidence::Snapshot activeSourceSnapshot = sourceSnapshot;
                            for (auto& stream : activeSourceSnapshot.rng)
                            {
                                if (stream.name == "entity:runtime:"
                                    + std::to_string(runtimeIdentityEntity->getUID()))
                                {
                                    stream.seeded = sourceRngAfter.seeded;
                                    stream.seedSize = sourceRngAfter.seed_size;
                                    stream.index1 = sourceRngAfter.i1;
                                    stream.index2 = sourceRngAfter.i2;
                                    stream.bytesRead = sourceRngAfter.bytes_read;
                                    stream.seed = sourceRngAfter.seed;
                                    stream.buffer = sourceRngAfter.buffer;
                                }
                            }
                            const auto activeHashes =
                                AutomatiaEvidence::hashSnapshot(activeSourceSnapshot);
                            activeFurnitureState["canonical_hashes"]["RNG"] =
                                AutomatiaEvidence::hashToHex(
                                    activeHashes.categories.at("RNG"));
                            std::unique_ptr<AutomatiaDetachedWorld::CandidateMap>
                                activeFurnitureCandidate;
                            const bool activeFurniturePrepared =
                                AutomatiaDetachedWorld::prepareCheckpointCandidate(
                                    activeFurnitureState, sourceSnapshot.mapInstance,
                                    activeFurnitureCandidate, error);
                            if (!activeFurniturePrepared)
                            {
                                std::cerr << "active furniture candidate preparation failed: "
                                    << error << '\n';
                            }
                            EXPECT(activeFurniturePrepared);
                            if (activeFurnitureCandidate)
                            {
                                const auto activeFurnitureNode =
                                    activeFurnitureCandidate->map().entities_map.find(
                                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                                EXPECT(activeFurnitureNode
                                    != activeFurnitureCandidate->map().entities_map.end());
                                if (activeFurnitureNode
                                    != activeFurnitureCandidate->map().entities_map.end())
                                {
                                    auto* activeRestored = static_cast<Entity*>(
                                        activeFurnitureNode->second->element);
                                    EXPECT(activeRestored->behavior == &actFurniture);
                                    actFurniture(runtimeIdentityEntity);
                                    actFurniture(activeRestored);
                                    EXPECT(activeRestored->furnitureHealth
                                        == runtimeIdentityEntity->furnitureHealth);
                                    EXPECT(activeRestored->furnitureMaxHealth
                                        == runtimeIdentityEntity->furnitureMaxHealth);
                                    EXPECT(activeRestored->furnitureOldHealth
                                        == runtimeIdentityEntity->furnitureOldHealth);
                                    EXPECT(activeRestored->flags[BURNABLE]
                                        == runtimeIdentityEntity->flags[BURNABLE]);
                                }
                            }
                        }
                    }
                }
                auto invalidFurniture = furnitureState;
                invalidFurniture["engine_object_graph"]["entities"][1]
                    ["skills"][0] = FURNITURE_BUNKBED;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> rejected;
                EXPECT(!AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    invalidFurniture, sourceSnapshot.mapInstance, rejected, error));
                EXPECT(error.find("furniture table initializer identity")
                    != std::string::npos);
            }
            runtimeIdentityEntity->behavior = oldFurnitureBehavior;
            runtimeIdentityEntity->furnitureType = oldFurnitureSkills[0];
            runtimeIdentityEntity->furnitureInit = oldFurnitureSkills[1];
            runtimeIdentityEntity->furnitureHealth = oldFurnitureSkills[2];
            runtimeIdentityEntity->furnitureMaxHealth = oldFurnitureSkills[3];
            runtimeIdentityEntity->furnitureOldHealth = oldFurnitureSkills[4];
            runtimeIdentityEntity->flags[BURNABLE] = oldFurnitureBurnable;
            runtimeIdentityEntity->flags[BURNING] = oldFurnitureBurning;
            if (hadFurnitureEntityRng && runtimeIdentityEntity->entity_rng)
            {
                EXPECT(runtimeIdentityEntity->entity_rng->restore(oldFurnitureEntityRng));
            }
        }
        {
            runtimeIdentityEntity->behavior = &actDoor;
            AutomatiaRuntimeGraph::Json doorGraph;
            const bool capturedDoor =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, sourceSnapshot.mapInstance, sourceStat->inventory,
                    sourceEntity->getUID(), entity_uids, itemuids,
                    doorGraph, error);
            runtimeIdentityEntity->behavior = &actFlame;
            EXPECT(capturedDoor);
            if (capturedDoor)
            {
                EXPECT(doorGraph["entities"][1]["behavior"] == "door");
                auto doorState = fullState;
                doorState["engine_object_graph"] = doorGraph;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
                EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    doorState, sourceSnapshot.mapInstance, restored, error));
                if (restored)
                {
                    const auto found = restored->map().entities_map.find(
                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                    EXPECT(found != restored->map().entities_map.end());
                    EXPECT(found != restored->map().entities_map.end()
                        && static_cast<Entity*>(found->second->element)->behavior
                            == &actDoor);
                }
            }
        }
        {
            runtimeIdentityEntity->behavior = &actDoorFrame;
            AutomatiaRuntimeGraph::Json doorFrameGraph;
            const bool capturedDoorFrame =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, sourceSnapshot.mapInstance, sourceStat->inventory,
                    sourceEntity->getUID(), entity_uids, itemuids,
                    doorFrameGraph, error);
            runtimeIdentityEntity->behavior = &actFlame;
            EXPECT(capturedDoorFrame);
            if (capturedDoorFrame)
            {
                EXPECT(doorFrameGraph["entities"][1]["behavior"] == "door_frame");
                auto doorFrameState = fullState;
                doorFrameState["engine_object_graph"] = doorFrameGraph;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
                EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    doorFrameState, sourceSnapshot.mapInstance, restored, error));
                if (restored)
                {
                    const auto found = restored->map().entities_map.find(
                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                    EXPECT(found != restored->map().entities_map.end());
                    EXPECT(found != restored->map().entities_map.end()
                        && static_cast<Entity*>(found->second->element)->behavior
                            == &actDoorFrame);
                }
            }
        }
        {
            runtimeIdentityEntity->behavior = &actItem;
            AutomatiaRuntimeGraph::Json groundItemGraph;
            const bool capturedGroundItem = AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                map, sourceSnapshot.mapInstance, sourceStat->inventory,
                sourceEntity->getUID(), entity_uids, itemuids,
                groundItemGraph, error);
            runtimeIdentityEntity->behavior = &actFlame;
            EXPECT(capturedGroundItem);
            if (capturedGroundItem)
            {
                EXPECT(groundItemGraph["entities"][1]["behavior"] == "item");
                auto groundItemState = fullState;
                groundItemState["engine_object_graph"] = groundItemGraph;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> restored;
                EXPECT(AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    groundItemState, sourceSnapshot.mapInstance, restored, error));
                if (restored)
                {
                    const auto found = restored->map().entities_map.find(
                        static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                    EXPECT(found != restored->map().entities_map.end());
                    EXPECT(found != restored->map().entities_map.end()
                        && static_cast<Entity*>(found->second->element)->behavior == &actItem);
                }
            }
        }
        {
            auto checkpointState = fullState;
            checkpointState["engine_object_graph"] = graph;
            if (!minimalCapsuleFixtureOutput.empty())
            {
                // Production canonical snapshots include every active
                // map-owned Player in PLAYER_RUNTIME. Scope that roster to this
                // startup fixture so offline DTO mutation tests can alter the
                // primary Player projection independently.
                auto minimalSourceSnapshot = sourceSnapshot;
                if (players[0] && players[0]->entity)
                {
                    auto activeSlot = minimalSourceSnapshot.player;
                    activeSlot.slot = 0;
                    minimalSourceSnapshot.playerSlots.push_back(
                        std::move(activeSlot));
                }
                std::string capsuleError;
                AutomatiaBugCapsule::Json minimalRuntimeState;
                if (minimalSourceSnapshot.playerSlots.size() != 1
                    || !AutomatiaBugCapsule::makeFullRuntimeState(
                        minimalSourceSnapshot, entity_uids, itemuids,
                        minimalRuntimeState, capsuleError))
                {
                    std::cerr << "Minimal production Player roster fixture failed: "
                        << (capsuleError.empty()
                            ? "expected exactly active Player slot 0" : capsuleError)
                        << '\n';
                    ++failures;
                }
                else
                {
                    minimalRuntimeState["engine_object_graph"] = graph;
                    if (!writeMinimalCapsuleFixture(minimalCapsuleFixtureOutput,
                        minimalSourceSnapshot, minimalRuntimeState, graph,
                        capsuleError))
                    {
                        std::cerr << "Minimal production-linked capsule fixture failed: "
                            << capsuleError << '\n';
                        ++failures;
                    }
                }
            }
            std::array<Player*, MAXPLAYERS> playersBeforeRestore{};
            std::array<Stat*, MAXPLAYERS> statsBeforeRestore{};
            std::copy(std::begin(players), std::end(players),
                playersBeforeRestore.begin());
            std::copy(std::begin(stats), std::end(stats),
                statsBeforeRestore.begin());
            const auto entityRegistryBeforeRestore = map.entities_map;
            list_t* const entityListBeforeRestore = map.entities;
            list_t* const creatureListBeforeRestore = map.creatures;
            list_t* const worldUiListBeforeRestore = map.worldUI;
            Sint32* const mapTilesBeforeRestore = map.tiles;
            const unsigned mapWidthBeforeRestore = map.width;
            const unsigned mapHeightBeforeRestore = map.height;
            const Uint32 entityAllocatorBeforeRestore = entity_uids;
            const Uint32 itemAllocatorBeforeRestore = itemuids;
            const std::array<BaronyRNG::State, 5> globalRngBeforeRestore{{
                local_rng.snapshot(), net_rng.snapshot(), map_rng.snapshot(),
                map_server_rng.snapshot(), map_sequence_rng.snapshot()
            }};
            const auto rngStatesEqual = [](const BaronyRNG::State& left,
                const BaronyRNG::State& right) {
                return left.seeded == right.seeded
                    && left.seed_size == right.seed_size
                    && left.i1 == right.i1 && left.i2 == right.i2
                    && left.bytes_read == right.bytes_read
                    && left.seed == right.seed && left.buffer == right.buffer;
            };
            const auto expectActiveWorldUnchanged = [&]() {
                EXPECT(std::equal(std::begin(players), std::end(players),
                    playersBeforeRestore.begin()));
                EXPECT(std::equal(std::begin(stats), std::end(stats),
                    statsBeforeRestore.begin()));
                EXPECT(map.entities_map == entityRegistryBeforeRestore);
                EXPECT(map.entities == entityListBeforeRestore);
                EXPECT(map.creatures == creatureListBeforeRestore);
                EXPECT(map.worldUI == worldUiListBeforeRestore);
                EXPECT(map.tiles == mapTilesBeforeRestore);
                EXPECT(map.width == mapWidthBeforeRestore);
                EXPECT(map.height == mapHeightBeforeRestore);
                EXPECT(entity_uids == entityAllocatorBeforeRestore);
                EXPECT(itemuids == itemAllocatorBeforeRestore);
                const std::array<BaronyRNG::State, 5> globalRngAfterRestore{{
                    local_rng.snapshot(), net_rng.snapshot(), map_rng.snapshot(),
                    map_server_rng.snapshot(), map_sequence_rng.snapshot()
                }};
                for (std::size_t stream = 0; stream < globalRngBeforeRestore.size(); ++stream)
                {
                    EXPECT(rngStatesEqual(globalRngBeforeRestore[stream],
                        globalRngAfterRestore[stream]));
                }
            };
            {
                auto contradictoryRngState = checkpointState;
                const auto originalByte = contradictoryRngState["engine_object_graph"]
                    ["entities"][0]["entity_rng"]["buffer"][0].get<std::uint64_t>();
                contradictoryRngState["engine_object_graph"]["entities"][0]
                    ["entity_rng"]["buffer"][0] = (originalByte + 1) % 256;
                std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> rejected;
                std::string rejection;
                EXPECT(!AutomatiaDetachedWorld::prepareCheckpointCandidate(
                    contradictoryRngState, sourceSnapshot.mapInstance, rejected,
                    rejection));
                EXPECT(!rejected);
                EXPECT(rejection.find("graph and named stream disagree")
                    != std::string::npos);
                expectActiveWorldUnchanged();
            }
            std::unique_ptr<AutomatiaDetachedWorld::CandidateMap> prepared;
            std::string preflightError;
            const bool preflightReady = AutomatiaDetachedWorld::prepareCheckpointCandidate(
                checkpointState, sourceSnapshot.mapInstance, prepared,
                preflightError);
            if (!preflightReady) std::cerr << "native checkpoint preflight: " << preflightError << '\n';
            EXPECT(preflightReady);
            EXPECT(prepared != nullptr);
            EXPECT(prepared && prepared->productionPlayer());
            EXPECT(prepared && prepared->productionPlayer()
                && prepared->productionPlayer()->worldInstance.key()
                    == sourceSnapshot.mapInstance);
            EXPECT(prepared && prepared->productionPlayer()
                && prepared->productionPlayer()->worldInstance.revision == 7);
            EXPECT(prepared && prepared->productionPlayer()
                && prepared->productionPlayer()->was_connected_to_game);
            EXPECT(prepared && prepared->productionPlayer()
                && prepared->productionPlayer()->bSplitscreen);
            EXPECT(prepared && prepared->productionStat());
            EXPECT(prepared && prepared->productionStat()
                && prepared->productionStat()->monsterRangedAccuracy.lastTarget == 987);
            EXPECT(prepared && prepared->productionStat()
                && prepared->productionStat()->monsterRangedAccuracy.accuracy == 67.5);
            EXPECT(prepared && prepared->productionStat()
                && prepared->productionStat()->monsterRangedAccuracy.lastTick == 4321);
            EXPECT(prepared && prepared->productionStat()
                && prepared->productionStat()->weapon
                && prepared->productionStat()->weapon->ownerUid == sourceEntity->getUID());
            EXPECT(prepared && prepared->productionStat()
                && prepared->productionStat()->weapon
                && prepared->productionStat()->weapon->interactNPCUid == sourceEntity->getUID()
                && prepared->productionStat()->weapon->forcedPickupByPlayer
                && !prepared->productionStat()->weapon->isDroppable
                && prepared->productionStat()->weapon->playerSoldItemToShop
                && prepared->productionStat()->weapon->itemHiddenFromShop
                && prepared->productionStat()->weapon->notifyIcon
                && prepared->productionStat()->weapon->spellNotifyIcon
                && prepared->productionStat()->weapon->itemRequireTradingSkillInShop == 42
                && prepared->productionStat()->weapon->itemSpecialShopConsumable);
            EXPECT(prepared && prepared->rngStreamsReady());
            EXPECT(prepared && prepared->nextEntityUid() == entity_uids);
            EXPECT(prepared && prepared->nextItemUid() == itemuids);
            EXPECT(players[0] == sourcePlayer.get());
            EXPECT(stats[0] == sourceStat.get());
            expectActiveWorldUnchanged();

            if (prepared)
            {
                const Player* const reconstructedPlayer = prepared->productionPlayer();
                const Stat* const reconstructedStats = prepared->productionStat();
                AutomatiaDetachedWorld::CandidateRuntimeOwner reconstructedOwner;
                EXPECT(AutomatiaDetachedWorld::CandidateRuntimeOwner::adopt(
                    prepared, reconstructedOwner, preflightError));
                EXPECT(!prepared);
                EXPECT(reconstructedOwner.player() == reconstructedPlayer);
                EXPECT(reconstructedOwner.stats() == reconstructedStats);
                EXPECT(reconstructedOwner.stats()
                    && reconstructedOwner.stats()->monsterRangedAccuracy.lastTarget == 987);
                EXPECT(reconstructedOwner.stats()
                    && reconstructedOwner.stats()->monsterRangedAccuracy.accuracy == 67.5);
                EXPECT(reconstructedOwner.stats()
                    && reconstructedOwner.stats()->monsterRangedAccuracy.lastTick == 4321);
                AutomatiaDetachedWorld::StagedCandidateMapOwner stagedRuntime;
                EXPECT(AutomatiaDetachedWorld::StagedCandidateMapOwner::stage(
                    reconstructedOwner, stagedRuntime, preflightError));
                EXPECT(!reconstructedOwner);
                EXPECT(stagedRuntime.player() == reconstructedPlayer);
                EXPECT(stagedRuntime.stats() == reconstructedStats);
                EXPECT(stagedRuntime.stats()
                    && stagedRuntime.stats()->monsterRangedAccuracy.lastTarget == 987);
                EXPECT(stagedRuntime.stats()
                    && stagedRuntime.stats()->monsterRangedAccuracy.accuracy == 67.5);
                EXPECT(stagedRuntime.stats()
                    && stagedRuntime.stats()->monsterRangedAccuracy.lastTick == 4321);
                EXPECT(stagedRuntime.validate(preflightError));
                if (stagedRuntime.map())
                {
                    EXPECT(stagedRuntime.map()->entities_map.size()
                        == stagedRuntime.map()->entities->size);
                    EXPECT(stagedRuntime.map()->entities_map.find(
                        static_cast<Sint32>(sourceEntity->getUID()))
                        != stagedRuntime.map()->entities_map.end());
                }
                AutomatiaDetachedWorld::CandidateRuntimeOwner restoredOwner;
                EXPECT(stagedRuntime.restore(restoredOwner, preflightError));
                EXPECT(!stagedRuntime);
                EXPECT(restoredOwner.player() == reconstructedPlayer);
                EXPECT(restoredOwner.stats() == reconstructedStats);
                EXPECT(restoredOwner.stats() != nullptr);
                if (restoredOwner.stats())
                {
                    EXPECT(restoredOwner.stats()->monsterRangedAccuracy.lastTarget == 987);
                    EXPECT(restoredOwner.stats()->monsterRangedAccuracy.accuracy == 67.5);
                    EXPECT(restoredOwner.stats()->monsterRangedAccuracy.lastTick == 4321);
                    EXPECT(restoredOwner.stats()->leader_uid == runtimeIdentityEntity->getUID());
                    EXPECT(restoredOwner.stats()->poisonKiller == sourceEntity->getUID());
                    EXPECT(restoredOwner.stats()->killer_uid == UINT32_MAX);
                    EXPECT(restoredOwner.stats()->killer == KilledBy::ITEM);
                    EXPECT(restoredOwner.stats()->killer_monster == MINOTAUR);
                    EXPECT(restoredOwner.stats()->killer_item == IRON_SWORD);
                    EXPECT(restoredOwner.stats()->killer_name == "killer:phase3e");
                    EXPECT(restoredOwner.stats()->monster_idlevar == 73);
                    EXPECT(std::strcmp(restoredOwner.stats()->customDialogueID,
                        "phase3e.custom_dialogue") == 0);
                    EXPECT(std::strcmp(restoredOwner.stats()->obituary,
                        "Phase 3E deterministic obituary") == 0);
                    EXPECT(restoredOwner.stats()->FOLLOWERS.size == 2);
                    EXPECT(restoredOwner.stats()->FOLLOWERS.first
                        && restoredOwner.stats()->FOLLOWERS.first->element
                        && restoredOwner.stats()->FOLLOWERS.first->size == sizeof(Uint32)
                        && *static_cast<Uint32*>(restoredOwner.stats()->FOLLOWERS.first->element)
                            == runtimeIdentityEntity->getUID());
                    EXPECT(restoredOwner.stats()->FOLLOWERS.last
                        && restoredOwner.stats()->FOLLOWERS.last->element
                        && restoredOwner.stats()->FOLLOWERS.last->size == sizeof(Uint32)
                        && *static_cast<Uint32*>(restoredOwner.stats()->FOLLOWERS.last->element)
                            == UINT32_MAX - 1);
                    EXPECT(restoredOwner.stats()->itemLastDegradeTick.size() == 1);
                    EXPECT(restoredOwner.stats()->itemLastDegradeTick.at(IRON_SWORD) == 7654);
					EXPECT(restoredOwner.stats()->void_chest_inventory.size == 1);
                    if (restoredOwner.stats()->void_chest_inventory.first)
                    {
                        const auto* const item = static_cast<const Item*>(
                            restoredOwner.stats()->void_chest_inventory.first->element);
                        EXPECT(item && item->type == IRON_SWORD
                            && item->status == EXCELLENT && item->beatitude == -2
                            && item->count == 3 && item->appearance == 0x2468
                            && item->ownerUid == sourceEntity->getUID()
							&& item->itemHiddenFromShop);
					}
					EXPECT(restoredOwner.stats()->player_lootbags.size() == 1);
					const auto restoredLootbag = restoredOwner.stats()->player_lootbags.find(0x81234567);
					EXPECT(restoredLootbag != restoredOwner.stats()->player_lootbags.end());
					if (restoredLootbag != restoredOwner.stats()->player_lootbags.end())
					{
						EXPECT(restoredLootbag->second.spawn_x == 17);
						EXPECT(restoredLootbag->second.spawn_y == -23);
						EXPECT(restoredLootbag->second.spawnedOnGround);
						EXPECT(!restoredLootbag->second.looted);
						EXPECT(restoredLootbag->second.items.size() == 1);
						if (!restoredLootbag->second.items.empty())
						{
							const Item& item = restoredLootbag->second.items.front();
						EXPECT(item.node == nullptr);
						EXPECT(item.uid == sourceSnapshot.player.runtimeStat
							.playerLootbags[0].items[0].uid);
						EXPECT(item.type == TOOL_BOMB && item.status == WORN
							&& item.beatitude == -1 && item.count == 4
							&& item.appearance == 0x369 && item.identified);
						EXPECT(item.ownerUid == sourceEntity->getUID()
							&& item.interactNPCUid == sourceEntity->getUID()
							&& item.forcedPickupByPlayer && !item.isDroppable
							&& item.itemHiddenFromShop && item.notifyIcon);
						EXPECT(item.itemSpecialShopConsumable == false
							&& item.spellNotifyIcon == false
							&& item.itemRequireTradingSkillInShop == 0);
					}
					else
					{
						EXPECT(false);
					}
				}
				}
				EXPECT(restoredOwner.validate(preflightError));
                expectActiveWorldUnchanged();
                restoredOwner.reset();
            }

            auto unboundCheckpoint = checkpointState;
            unboundCheckpoint["engine_object_graph"]["player_bindings"] =
                AutomatiaBugCapsule::Json::array();
            EXPECT(!AutomatiaDetachedWorld::prepareCheckpointCandidate(
                unboundCheckpoint, sourceSnapshot.mapInstance, prepared,
                preflightError));
            EXPECT(!prepared);
            EXPECT(players[0] == sourcePlayer.get());
            expectActiveWorldUnchanged();
            checkpointState["allocators"]["entity_uids_next"] = 0;
            EXPECT(!AutomatiaDetachedWorld::prepareCheckpointCandidate(
                checkpointState, sourceSnapshot.mapInstance, prepared,
                preflightError));
            EXPECT(!prepared);
            EXPECT(players[0] == sourcePlayer.get());
            EXPECT(stats[0] == sourceStat.get());
            expectActiveWorldUnchanged();
        }
        if (candidateNativeRestoreOnly)
        {
            return failures == 0;
        }
        {
            auto invalidControlState = fullState;
            invalidControlState["player"]["control_enabled"] = 1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidControlState,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidShootMode = fullState;
            invalidShootMode["player"]["shoot_mode"] = 1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidShootMode,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidQuickTurnRotation = fullState;
            invalidQuickTurnRotation["player"]["movement_quick_turn_rotation"] = PI * 2;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidQuickTurnRotation,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidQuickTurnTicks = fullState;
            invalidQuickTurnTicks["player"]["movement_quick_turn_start_ticks"] = -1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidQuickTurnTicks,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidQuickTurnActive = fullState;
            invalidQuickTurnActive["player"]["movement_doing_quick_turn"] = 1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidQuickTurnActive,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidQuickTurnSettings = fullState;
            invalidQuickTurnSettings["player"]["quick_turn_direction"] = 0;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
                invalidQuickTurnSettings, sourceSnapshot.mapInstance,
                sourceSnapshot.tick, invalidError));
            invalidQuickTurnSettings = fullState;
            invalidQuickTurnSettings["player"]["quick_turn_speed"] = 0.0;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
                invalidQuickTurnSettings, sourceSnapshot.mapInstance,
                sourceSnapshot.tick, invalidError));
        }
        {
            auto invalidHotbarLatch = fullState;
            invalidHotbarLatch["player"]["magic_hotbar_toggle_latched"] = 1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidHotbarLatch,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidHotbarMode = fullState;
            invalidHotbarMode["player"]["magic_hotbar_active"] = 1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidHotbarMode,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidHotbarSlot = fullState;
            invalidHotbarSlot["player"]["normal_hotbar_selected_slot"] = NUM_HOTBAR_SLOTS;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidHotbarSlot,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("hotbar selection") != std::string::npos);
        }
        {
            auto inconsistentHotbar = fullState;
            inconsistentHotbar["player"]["selected_hotbar"] = 2;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(inconsistentHotbar,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("inconsistent") != std::string::npos);
        }
        {
            auto invalidIdentity = fullState;
            invalidIdentity["player"]["mutable_stat"]["type"] = MAX_MONSTER;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidIdentity,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("identity") != std::string::npos);
        }
        {
            auto invalidStatLeader = fullState;
            invalidStatLeader["player"]["mutable_stat"]["leader_uid"] = UINT32_MAX;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidStatLeader,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("leader reference") != std::string::npos);
        }
        {
            auto invalidIdentity = fullState;
            invalidIdentity["player"]["mutable_stat"]["sex"] = 2;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidIdentity,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("identity") != std::string::npos);
        }
        {
            auto invalidIdentity = fullState;
            invalidIdentity["player"]["mutable_stat"]["appearance"] = -1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidIdentity,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("identity") != std::string::npos);
        }
        {
            auto invalidIdentity = fullState;
            invalidIdentity["player"]["mutable_stat"]["name"] = std::string(128, 'x');
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidIdentity,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("identity") != std::string::npos);
        }
        for (const std::uint32_t staleVersion : {2U, 3U, 4U, 5U, 6U, 7U, 10U, 11U, 12U, 13U, 14U, 15U})
        {
            auto staleFullStateSchema = fullState;
            staleFullStateSchema["schema_version"] = staleVersion;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(staleFullStateSchema,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("schema") != std::string::npos);
        }
        {
            auto invalidAccuracy = fullState;
            invalidAccuracy["player"]["mutable_stat"]["ranged_accuracy"] = 100.5;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidAccuracy,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("ranged accuracy") != std::string::npos);
        }
        {
            auto invalidStatAttribution = fullState;
            invalidStatAttribution["player"]["mutable_stat"]["poison_killer_uid"] =
                static_cast<std::uint64_t>(UINT32_MAX) + 1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidStatAttribution,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
        }
        {
            auto invalidStatAttribution = fullState;
            invalidStatAttribution["player"]["mutable_stat"]["killer_uid"] = -1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidStatAttribution,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
        }
        {
            auto invalidDeathKind = fullState;
            invalidDeathKind["player"]["mutable_stat"]["killer_kind"] =
                static_cast<int>(KilledBy::DEATH_KNOCKBACK) + 1;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidDeathKind,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
        }
        {
            auto invalidDeathMonster = fullState;
            invalidDeathMonster["player"]["mutable_stat"]["killer_monster"] = MAX_MONSTER;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidDeathMonster,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
        }
        {
            auto invalidDeathItem = fullState;
            invalidDeathItem["player"]["mutable_stat"]["killer_item"] = NUMITEMS;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidDeathItem,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
        }
        {
            auto oversizedObituary = fullState;
            oversizedObituary["player"]["mutable_stat"]["obituary"] = std::string(128, 'x');
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(oversizedObituary,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
        }
        {
            auto missingFollower = fullState;
            missingFollower["player"]["mutable_stat"].erase("follower_uids");
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(missingFollower,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("attributes are missing") != std::string::npos);
        }
        {
            auto invalidFollower = fullState;
            invalidFollower["player"]["mutable_stat"]["follower_uids"] =
                AutomatiaBugCapsule::Json::array({-1});
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidFollower,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("follower UID") != std::string::npos);
        }
        {
            auto invalidDegradeTicks = fullState;
            invalidDegradeTicks["player"]["mutable_stat"]["item_last_degrade_ticks"] =
                AutomatiaBugCapsule::Json::array({{static_cast<int>(IRON_SWORD), 7654},
                    {static_cast<int>(IRON_SWORD), 9999}});
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidDegradeTicks,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("degradation timer") != std::string::npos);
        }
        {
            auto incomplete = fullState;
            incomplete["player"]["mutable_stat"].erase("proficiencies");
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(incomplete,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(!invalidError.empty());
        }
        {
            auto invalidAttribute = fullState;
            invalidAttribute["player"]["mutable_stat"]["attributes"]["bad"] = 17;
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(invalidAttribute,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("attribute") != std::string::npos);
        }
        {
            auto oversizedAttribute = fullState;
            oversizedAttribute["player"]["mutable_stat"]["attributes"]
                [std::string(129, 'k')] = "value";
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(oversizedAttribute,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("attribute") != std::string::npos);
        }
        {
            auto oversizedAttribute = fullState;
            oversizedAttribute["player"]["mutable_stat"]["attributes"]["large"] =
                std::string(1025, 'v');
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(oversizedAttribute,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("attribute") != std::string::npos);
        }
        {
            auto excessiveAttributes = fullState;
            for (std::size_t index = 0; index < 257; ++index)
            {
                excessiveAttributes["player"]["mutable_stat"]["attributes"]
                    ["key-" + std::to_string(index)] = "v";
            }
            std::string invalidError;
            EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(excessiveAttributes,
                sourceSnapshot.mapInstance, sourceSnapshot.tick, invalidError));
            EXPECT(invalidError.find("attribute") != std::string::npos);
        }

        const std::size_t sourceRegistrySize = map.entities_map.size();
        const Uint32 sourceEntityAllocator = entity_uids;
        const Uint32 sourceItemAllocator = itemuids;
        Player* const activePlayerZero = players[0];
        Stat* const activeStatZero = stats[0];
        Entity* const activeEntity = players[0]->entity;
        {
            auto missingBehavior = graph;
            missingBehavior["entities"][0].erase("behavior");
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(missingBehavior, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto staleGraphSchema = graph;
            staleGraphSchema["schema_version"] = 6;
            staleGraphSchema["scope"] =
                "registered_entities_one_inventory_map_geometry_world_ui_v6";
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(staleGraphSchema, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.entities().size == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto missingCreatureOwnership = graph;
            missingCreatureOwnership["entities"][0].erase("creature_registered");
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(missingCreatureOwnership,
                fullState, "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto duplicateRegistrationOrder = graph;
            duplicateRegistrationOrder["entities"][1]["registration_order"] = 0;
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(duplicateRegistrationOrder,
                fullState, "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto missingWorldUIOwnership = graph;
            missingWorldUIOwnership["entities"][0].erase("world_ui_registered");
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(missingWorldUIOwnership, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("entity record is incomplete") != std::string::npos);
            EXPECT(rejected.map().width == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto duplicateWorldUIOrder = graph;
            duplicateWorldUIOrder["entities"][1]["world_ui_registered"] = true;
            duplicateWorldUIOrder["entities"][1]["world_ui_order"] = 0;
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(duplicateWorldUIOrder, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto conflictingBehavior = graph;
            conflictingBehavior["entities"][0]["behavior"] = "none";
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(conflictingBehavior, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("Player binding") != std::string::npos);
            EXPECT(rejected.map().width == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto unrecognizedBehavior = graph;
            unrecognizedBehavior["entities"][1]["behavior"] = "unrecognized";
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(unrecognizedBehavior, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
        }
        {
            auto invalidState = fullState;
            invalidState["player"]["entity_uid"] = sourceEntity->getUID() + 1000;
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(graph, invalidState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(!rejected.productionPlayer());
            EXPECT(!rejected.productionStat());
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
            EXPECT(players[0]->entity == activeEntity);
            EXPECT(map.entities_map.size() == sourceRegistrySize);
            EXPECT(entity_uids == sourceEntityAllocator);
            EXPECT(itemuids == sourceItemAllocator);
        }
        {
            auto invalidFloorGraph = graph;
            invalidFloorGraph["entities"][0]["playable_floor"] = 7;
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(invalidFloorGraph, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.map().tiles == nullptr);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
            EXPECT(map.entities_map.size() == sourceRegistrySize);
            EXPECT(entity_uids == sourceEntityAllocator);
            EXPECT(itemuids == sourceItemAllocator);
        }
        {
            auto duplicateFloorGraph = graph;
            duplicateFloorGraph["map_geometry"]["playable_floors"][2]["id"] = 1;
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(duplicateFloorGraph, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(rejected.map().width == 0);
            EXPECT(rejected.map().tiles == nullptr);
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
            EXPECT(players[0]->entity == activeEntity);
            EXPECT(map.entities_map.size() == sourceRegistrySize);
            EXPECT(entity_uids == sourceEntityAllocator);
            EXPECT(itemuids == sourceItemAllocator);
        }
        {
            auto unsupportedRng = fullState;
            auto extra = unsupportedRng["rng_streams"][0];
            extra["name"] = "unexpected:fixture-stream";
            unsupportedRng["rng_streams"].push_back(std::move(extra));
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(graph, unsupportedRng,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("does not support RNG stream")
                != std::string::npos);
            EXPECT(!rejected.rngStreamsReady());
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
            EXPECT(map.entities_map.size() == sourceRegistrySize);
            EXPECT(entity_uids == sourceEntityAllocator);
            EXPECT(itemuids == sourceItemAllocator);
        }
        {
            auto malformedRng = fullState;
            malformedRng["rng_streams"][0]["seed_size"] = 0;
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(graph, malformedRng,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(!rejection.empty());
            EXPECT(!rejected.rngStreamsReady());
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
            EXPECT(map.entities_map.size() == sourceRegistrySize);
        }
        {
            auto missingEntityOwner = fullState;
            bool changedEntityStream = false;
            for (auto& stream : missingEntityOwner["rng_streams"])
            {
                if (stream.value("name", std::string{})
                    == "entity:persistent:" + std::to_string(sourceEntity->persistentID))
                {
                    stream["name"] = "entity:persistent:9999";
                    changedEntityStream = true;
                    break;
                }
            }
            EXPECT(changedEntityStream);
            AutomatiaDetachedWorld::CandidateMap rejected(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            std::string rejection;
            EXPECT(!rejected.restoreRuntimeGraph(graph, missingEntityOwner,
                "player-stat-fixture.lmp#phase3e_fixture", rejection));
            EXPECT(rejection.find("persistent identity is missing") != std::string::npos);
            EXPECT(!rejected.rngStreamsReady());
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
            EXPECT(map.entities_map.size() == sourceRegistrySize);
            EXPECT(entity_uids == sourceEntityAllocator);
            EXPECT(itemuids == sourceItemAllocator);
        }
        {
            AutomatiaDetachedWorld::CandidateMap candidate(
                "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
            auto reorderedPayload = graph;
            std::swap(reorderedPayload["entities"][0],
                reorderedPayload["entities"][1]);
            if (!candidate.restoreRuntimeGraph(reorderedPayload, fullState,
                "player-stat-fixture.lmp#phase3e_fixture", error))
            {
                std::cerr << "production candidate restoration failed: " << error << '\n';
                return false;
            }
            EXPECT(candidate.validate(error));
            {
                // Exercise the exact production Player mechanics event called
                // by actMagiclightBall after travelled distance crosses its
                // threshold. This is a component regression only: it does not
                // claim equivalence for Lightball movement, map queries, or
                // dynamic Light ownership.
                Player* const candidatePlayer = const_cast<Player*>(
                    candidate.productionPlayer());
                Stat* const candidateStat = const_cast<Stat*>(
                    candidate.productionStat());
                EXPECT(sourcePlayer != nullptr);
                EXPECT(sourceStat != nullptr);
                EXPECT(candidatePlayer != nullptr);
                EXPECT(candidateStat != nullptr);
                const auto lightSpell = getSpellFromID(SPELL_LIGHT);
                EXPECT(lightSpell != nullptr);
                const bool hasProductionLightTooltip =
                    ItemTooltips.spellItems.find(SPELL_LIGHT)
                        != ItemTooltips.spellItems.end();
                if (sourcePlayer && sourceStat && candidatePlayer
                    && candidateStat && lightSpell
                    && lightSpell->skillID > 0
                    && lightSpell->skillID < NUMPROFICIENCIES)
                {
                    constexpr int playerSlot = 0;
                    const int skillId = lightSpell->skillID;
                    const int highSkillThreshold = std::min(
                        SKILL_LEVEL_LEGENDARY, lightSpell->difficulty + 20);
                    const int highSkillProcThreshold = std::max(0,
                        highSkillThreshold - lightSpell->difficulty) / 5;
                    EXPECT(highSkillProcThreshold > 0);

                    AutomatiaEvidence::PlayerState sourceBeforeEvent;
                    AutomatiaEvidence::PlayerState candidateBeforeEvent;
                    std::string sourceProjectionError;
                    std::string candidateProjectionError;
                    EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                        *sourcePlayer, *sourceStat, sourceBeforeEvent,
                        sourceProjectionError));
                    EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                        *candidatePlayer, *candidateStat, candidateBeforeEvent,
                        candidateProjectionError));
                    EXPECT(sourceBeforeEvent.spellMechanics.complete);
                    EXPECT(candidateBeforeEvent.spellMechanics.complete);
                    EXPECT(sourceBeforeEvent.spellMechanics.sustainedSpellMpUsed
                        == candidateBeforeEvent.spellMechanics.sustainedSpellMpUsed);
                    EXPECT(sourceBeforeEvent.spellMechanics.baseSpellMpUsed
                        == candidateBeforeEvent.spellMechanics.baseSpellMpUsed);
                    EXPECT(sourceBeforeEvent.spellMechanics.sustainedSpellIdCounters
                        == candidateBeforeEvent.spellMechanics.sustainedSpellIdCounters);
                    EXPECT(sourceBeforeEvent.spellMechanics.baseSpellLevelUpProcs
                        == candidateBeforeEvent.spellMechanics.baseSpellLevelUpProcs);
                    EXPECT(sourceBeforeEvent.spellMechanics.escalatingSpellRngRolls
                        == candidateBeforeEvent.spellMechanics.escalatingSpellRngRolls);

                    const auto restoreMechanics = [](
                        Player& player,
                        const AutomatiaEvidence::PlayerSpellMechanicsState& saved)
                    {
                        player.mechanics.sustainedSpellMPUsedSorcery =
                            saved.sustainedSpellMpUsed[0];
                        player.mechanics.sustainedSpellMPUsedMysticism =
                            saved.sustainedSpellMpUsed[1];
                        player.mechanics.sustainedSpellMPUsedThaumaturgy =
                            saved.sustainedSpellMpUsed[2];
                        player.mechanics.baseSpellMPUsedSorcery =
                            saved.baseSpellMpUsed[0];
                        player.mechanics.baseSpellMPUsedMysticism =
                            saved.baseSpellMpUsed[1];
                        player.mechanics.baseSpellMPUsedThaumaturgy =
                            saved.baseSpellMpUsed[2];
                        player.mechanics.sustainedSpellIDCounter.clear();
                        for (const auto& entry : saved.sustainedSpellIdCounters)
                        {
                            player.mechanics.sustainedSpellIDCounter.emplace(
                                entry.first, static_cast<real_t>(entry.second));
                        }
                        player.mechanics.baseSpellLevelUpProcs.clear();
                        for (const auto& entry : saved.baseSpellLevelUpProcs)
                        {
                            player.mechanics.baseSpellLevelUpProcs.emplace(
                                entry.first, entry.second);
                        }
                        player.mechanics.escalatingSpellRngRolls.clear();
                        for (const auto& entry : saved.escalatingSpellRngRolls)
                        {
                            player.mechanics.escalatingSpellRngRolls.emplace(
                                entry.first, entry.second);
                        }
                    };

                    const auto previousPlayer = players[playerSlot];
                    const auto previousStat = stats[playerSlot];
                    const auto previousMultiplayer = multiplayer;
                    const bool previousIntro = intro;
                    const auto previousLocalRng = local_rng.snapshot();
                    const int sourceProficiency =
                        sourceStat->getProficiency(skillId);
                    const int candidateProficiency =
                        candidateStat->getProficiency(skillId);
                    const std::array<std::uint8_t, 8> eventSeed{{
                        2, 3, 5, 7, 11, 13, 17, 19}};

                    // Force both equivalent Players through the same
                    // single-player sustained-event path. The high-skill
                    // proc branch updates progression counters without
                    // changing proficiency, inventory, or gameplay resources.
                    multiplayer = SINGLE;
                    intro = false;
                    sourceStat->setProficiency(skillId, highSkillThreshold);
                    candidateStat->setProficiency(skillId, highSkillThreshold);
                    sourcePlayer->mechanics.sustainedSpellMPUsedSorcery = 100;
                    sourcePlayer->mechanics.sustainedSpellMPUsedMysticism = 100;
                    sourcePlayer->mechanics.sustainedSpellMPUsedThaumaturgy = 100;
                    candidatePlayer->mechanics.sustainedSpellMPUsedSorcery = 100;
                    candidatePlayer->mechanics.sustainedSpellMPUsedMysticism = 100;
                    candidatePlayer->mechanics.sustainedSpellMPUsedThaumaturgy = 100;
                    sourcePlayer->mechanics.sustainedSpellIDCounter[SPELL_LIGHT]
                        = 127.5;
                    candidatePlayer->mechanics.sustainedSpellIDCounter[SPELL_LIGHT]
                        = 127.5;
                    sourcePlayer->mechanics.baseSpellLevelUpProcs[SPELL_LIGHT] = 0;
                    candidatePlayer->mechanics.baseSpellLevelUpProcs[SPELL_LIGHT] = 0;
                    sourcePlayer->mechanics.escalatingSpellRngRolls[SPELL_LIGHT] = 0;
                    candidatePlayer->mechanics.escalatingSpellRngRolls[SPELL_LIGHT] = 0;

                    local_rng.seedBytes(eventSeed.data(), eventSeed.size());
                    const auto eventStartRng = local_rng.snapshot();
                    const auto sameRngState = [](
                        const BaronyRNG::State& lhs,
                        const BaronyRNG::State& rhs)
                    {
                        return lhs.seeded == rhs.seeded
                            && lhs.seed_size == rhs.seed_size
                            && lhs.i1 == rhs.i1 && lhs.i2 == rhs.i2
                            && lhs.seed == rhs.seed
                            && lhs.buffer == rhs.buffer
                            && lhs.bytes_read == rhs.bytes_read;
                    };
                    players[playerSlot] = sourcePlayer.get();
                    stats[playerSlot] = sourceStat.get();
                    const bool sourceEventResult =
                        sourcePlayer->mechanics.updateSustainedSpellEvent(
                            SPELL_LIGHT, 150.0, 1.0, nullptr);
                    const auto sourceEventRng = local_rng.snapshot();
                    AutomatiaEvidence::PlayerState sourceAfterEvent;

                    EXPECT(local_rng.restore(eventStartRng));
                    EXPECT(sameRngState(local_rng.snapshot(), eventStartRng));
                    players[playerSlot] = candidatePlayer;
                    stats[playerSlot] = candidateStat;
                    const bool candidateEventResult =
                        candidatePlayer->mechanics.updateSustainedSpellEvent(
                            SPELL_LIGHT, 150.0, 1.0, nullptr);
                    const auto candidateEventRng = local_rng.snapshot();
                    AutomatiaEvidence::PlayerState candidateAfterEvent;

                    auto sourceProgressionRng = sourceEventRng;
                    auto candidateProgressionRng = candidateEventRng;
                    if (hasProductionLightTooltip)
                    {
                        EXPECT(sourceEventRng.bytes_read
                            > eventStartRng.bytes_read);
                        EXPECT(sameRngState(sourceEventRng, candidateEventRng));
                    }
                    else
                    {
                        // Production rollRngProc calls local_rng.rand(), the
                        // same global stream captured above. This offline
                        // fixture does not load the game's ItemTooltips JSON,
                        // so magicOnSpellCastEvent returns before that call.
                        // The paired helper check below starts each mechanics
                        // object from the identical captured global RNG state.
                        EXPECT(sourceEventRng.bytes_read
                            == eventStartRng.bytes_read);
                        EXPECT(candidateEventRng.bytes_read
                            == eventStartRng.bytes_read);
                        const int baseChance = std::max(2,
                            4 + sourceStat->getProficiency(skillId) / 20
                                - sourcePlayer->mechanics.baseSpellLevelChance(skillId));
                        const int rollChance = std::max(1,
                            std::min(100, 100 / baseChance));
                        EXPECT(local_rng.restore(eventStartRng));
                        EXPECT(sameRngState(local_rng.snapshot(), eventStartRng));
                        players[playerSlot] = sourcePlayer.get();
                        stats[playerSlot] = sourceStat.get();
                        const bool sourceRoll = sourcePlayer->mechanics.rollRngProc(
                            Player::PlayerMechanics_t::RngRollTypes::RNG_ROLL_SPELL_LEVELS,
                            rollChance, SPELL_LIGHT);
                        sourceProgressionRng = local_rng.snapshot();
                        EXPECT(local_rng.restore(eventStartRng));
                        EXPECT(sameRngState(local_rng.snapshot(), eventStartRng));
                        players[playerSlot] = candidatePlayer;
                        stats[playerSlot] = candidateStat;
                        const bool candidateRoll = candidatePlayer->mechanics.rollRngProc(
                            Player::PlayerMechanics_t::RngRollTypes::RNG_ROLL_SPELL_LEVELS,
                            rollChance, SPELL_LIGHT);
                        candidateProgressionRng = local_rng.snapshot();
                        EXPECT(sourceRoll == candidateRoll);
                        EXPECT(sourceProgressionRng.bytes_read
                            > eventStartRng.bytes_read);
                        EXPECT(sameRngState(sourceProgressionRng,
                            candidateProgressionRng));
                    }
                    // Projection capture validates the active global player
                    // slot as well as the explicit Player/Stat arguments.
                    // The candidate roll above leaves that slot bound to the
                    // candidate, so restore each pair before its own capture.
                    players[playerSlot] = sourcePlayer.get();
                    stats[playerSlot] = sourceStat.get();
                    EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                        *sourcePlayer, *sourceStat, sourceAfterEvent,
                        sourceProjectionError));
                    players[playerSlot] = candidatePlayer;
                    stats[playerSlot] = candidateStat;
                    EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                        *candidatePlayer, *candidateStat, candidateAfterEvent,
                        candidateProjectionError));
                    EXPECT(sourceEventResult == candidateEventResult);
                    EXPECT(sourceAfterEvent.spellMechanics.complete);
                    EXPECT(candidateAfterEvent.spellMechanics.complete);
                    EXPECT(sourceAfterEvent.spellMechanics.sustainedSpellMpUsed
                        == candidateAfterEvent.spellMechanics.sustainedSpellMpUsed);
                    EXPECT(sourceAfterEvent.spellMechanics.baseSpellMpUsed
                        == candidateAfterEvent.spellMechanics.baseSpellMpUsed);
                    EXPECT(sourceAfterEvent.spellMechanics.sustainedSpellIdCounters
                        == candidateAfterEvent.spellMechanics.sustainedSpellIdCounters);
                    EXPECT(sourceAfterEvent.spellMechanics.baseSpellLevelUpProcs
                        == candidateAfterEvent.spellMechanics.baseSpellLevelUpProcs);
                    EXPECT(sourceAfterEvent.spellMechanics.escalatingSpellRngRolls
                        == candidateAfterEvent.spellMechanics.escalatingSpellRngRolls);
                    EXPECT(sourceAfterEvent.runtimeStat.proficiencies
                        == candidateAfterEvent.runtimeStat.proficiencies);
                    EXPECT(sourceAfterEvent.mp == candidateAfterEvent.mp);
                    EXPECT(sourceAfterEvent.hp == candidateAfterEvent.hp);
                    EXPECT(sourceAfterEvent.spellMechanics.sustainedSpellIdCounters
                        != sourceBeforeEvent.spellMechanics.sustainedSpellIdCounters);
                    EXPECT(sourcePlayer->mechanics.sustainedSpellIDCounter[SPELL_LIGHT]
                        == 0.0);
                    EXPECT(candidatePlayer->mechanics.sustainedSpellIDCounter[SPELL_LIGHT]
                        == 0.0);
                    EXPECT(sameRngState(sourceProgressionRng,
                        candidateProgressionRng));
                    EXPECT(sourceStat->getProficiency(skillId)
                        == highSkillThreshold);
                    EXPECT(candidateStat->getProficiency(skillId)
                        == highSkillThreshold);
                    EXPECT(sourcePlayer->mechanics.baseSpellLevelUpProcs[SPELL_LIGHT]
                        < highSkillProcThreshold);
                    EXPECT(candidatePlayer->mechanics.baseSpellLevelUpProcs[SPELL_LIGHT]
                        < highSkillProcThreshold);

                    restoreMechanics(*sourcePlayer,
                        sourceBeforeEvent.spellMechanics);
                    restoreMechanics(*candidatePlayer,
                        candidateBeforeEvent.spellMechanics);
                    sourceStat->setProficiency(skillId, sourceProficiency);
                    candidateStat->setProficiency(skillId, candidateProficiency);
                    players[playerSlot] = previousPlayer;
                    stats[playerSlot] = previousStat;
                    multiplayer = previousMultiplayer;
                    intro = previousIntro;
                    EXPECT(local_rng.restore(previousLocalRng));
                }
            }
            {
                // This is a deliberately narrow production-callback comparison,
                // not a substitute for paired gameLogic() execution. actFlame's
                // flickering-light branch is deterministic and does not resolve
                // parent UIDs, mutate map services, or consume RNG, so it gives
                // us a safe source/reconstructed boundary while full isolated
                // production startup remains unavailable.
                const auto restoredNode = candidate.map().entities_map.find(
                    static_cast<Sint32>(runtimeIdentityEntity->getUID()));
                EXPECT(restoredNode != candidate.map().entities_map.end());
                if (restoredNode != candidate.map().entities_map.end())
                {
                    auto* const restoredEntity = static_cast<Entity*>(
                        restoredNode->second->element);
                    const auto flameProjection = [](const Entity& entity) {
                        return AutomatiaBugCapsule::Json{
                            {"uid", entity.getUID()},
                            {"behavior_is_act_flame", entity.behavior == &actFlame},
                            {"sprite", entity.sprite},
                            {"parent", entity.parent},
                            {"life", entity.skill[0]},
                            {"position", {entity.x, entity.y, entity.z}},
                            {"velocity", {entity.vel_x, entity.vel_y, entity.vel_z}},
                            {"angle_and_parent_delta", {entity.fskill[0],
                                entity.fskill[1], entity.fskill[2], entity.fskill[3]}},
                            {"overdraw", entity.flags[OVERDRAW]}};
                    };
                    const auto sourceBefore = flameProjection(*runtimeIdentityEntity);
                    const auto restoredBefore = flameProjection(*restoredEntity);
                    EXPECT(runtimeIdentityEntity->behavior == &actFlame);
                    EXPECT(restoredEntity->behavior == &actFlame);
                    EXPECT(sourceBefore == restoredBefore);
                    EXPECT(runtimeIdentityEntity->mynode != nullptr);
                    EXPECT(restoredEntity->mynode == restoredNode->second);
                    EXPECT(restoredNode->second->element == restoredEntity);
                    EXPECT(!runtimeIdentityEntity->flags[OVERDRAW]);
                    EXPECT(!restoredEntity->flags[OVERDRAW]);

                    const real_t sourceX = runtimeIdentityEntity->x;
                    const real_t sourceY = runtimeIdentityEntity->y;
                    const real_t sourceZ = runtimeIdentityEntity->z;
                    const Sint32 sourceLife = runtimeIdentityEntity->skill[0];
                    const real_t restoredX = restoredEntity->x;
                    const real_t restoredY = restoredEntity->y;
                    const real_t restoredZ = restoredEntity->z;
                    const Sint32 restoredLife = restoredEntity->skill[0];
                    const bool previousFlickerLights = flickerLights;
                    flickerLights = true;
                    actFlame(runtimeIdentityEntity);
                    const auto sourceAfter = flameProjection(*runtimeIdentityEntity);
                    // Restore the authoritative fixture object before advancing
                    // its reconstructed counterpart.
                    runtimeIdentityEntity->x = sourceX;
                    runtimeIdentityEntity->y = sourceY;
                    runtimeIdentityEntity->z = sourceZ;
                    runtimeIdentityEntity->skill[0] = sourceLife;
                    actFlame(restoredEntity);
                    const auto restoredAfter = flameProjection(*restoredEntity);
                    restoredEntity->x = restoredX;
                    restoredEntity->y = restoredY;
                    restoredEntity->z = restoredZ;
                    restoredEntity->skill[0] = restoredLife;
                    flickerLights = previousFlickerLights;

                    EXPECT(sourceAfter == restoredAfter);
                    EXPECT(sourceAfter["life"].get<Sint32>() == sourceLife - 1);
                    EXPECT(sourceAfter["position"][0].get<real_t>()
                        == sourceX + runtimeIdentityEntity->vel_x);
                    EXPECT(sourceAfter["position"][1].get<real_t>()
                        == sourceY + runtimeIdentityEntity->vel_y);
                    EXPECT(sourceAfter["position"][2].get<real_t>()
                        == sourceZ + runtimeIdentityEntity->vel_z);
                    EXPECT(runtimeIdentityEntity->mynode->list == map.entities);
                    EXPECT(restoredEntity->mynode->list == candidate.map().entities);
                    EXPECT(candidate.map().entities_map.at(
                        static_cast<Sint32>(restoredEntity->getUID()))
                        == restoredNode->second);
                }
            }
            {
                using AutomatiaDetachedWorld::CandidateMap;
                using AutomatiaDetachedWorld::CandidateRuntimeOwner;
                auto retainedCandidate = std::make_unique<CandidateMap>(
                    "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
                if (!retainedCandidate->restoreRuntimeGraph(reorderedPayload, fullState,
                    "player-stat-fixture.lmp#phase3e_fixture", error))
                {
                    EXPECT(false);
                }
                else
                {
                    CandidateRuntimeOwner runtimeOwner;
                    EXPECT(CandidateRuntimeOwner::adopt(retainedCandidate,
                        runtimeOwner, error));
                    const map_t* retainedMap = &runtimeOwner.get()->map();
					const Player* retainedPlayer = runtimeOwner.get()->productionPlayer();
					const Stat* retainedStat = runtimeOwner.get()->productionStat();
					Entity* retainedEntity = runtimeOwner.get()->productionPlayer()->entity;
					WorldState retainedState;
					const std::size_t beforeInstances = retainedState.instanceCount();
					EXPECT(retainedState.retainCandidate(runtimeOwner));
					EXPECT(!runtimeOwner);
					const CandidateMap* registered = retainedState.retainedCandidate(*retainedMap);
                    EXPECT(registered != nullptr);
                    EXPECT(registered && &registered->map() == retainedMap);
                    EXPECT(registered && registered->productionPlayer() == retainedPlayer);
                    EXPECT(registered && registered->productionStat() == retainedStat);
                    EXPECT(registered && retainedEntity->getStats() == retainedStat);
                    EXPECT(registered && registered->validate(error));
					EXPECT(retainedState.instanceCount() == beforeInstances);
					// Candidate list edges are identity-bearing startup bindings. Corrupt
                    // each edge before leasing, prove startup refuses the graph without
                    // acquiring a lifetime lease, then restore it before owner teardown.
                    map_t& mutableRetainedMap = const_cast<map_t&>(*retainedMap);
                    list_t* const retainedEntities = mutableRetainedMap.entities;
                    list_t* const retainedCreatures = mutableRetainedMap.creatures;
                    WorldState::CandidateStartupBinding rejectedBinding;
                    const Player* const activePlayerZeroBeforeRejection = players[0];
                    const Stat* const activeStatZeroBeforeRejection = stats[0];
                    Player* const mutableCandidatePlayer =
                        const_cast<Player*>(retainedPlayer);
                    Entity* const candidatePlayerEntity = mutableCandidatePlayer->entity;
                    mutableCandidatePlayer->entity = nullptr;
                    EXPECT(!retainedState.bindCandidateForIsolatedStartup(
                        *retainedMap, rejectedBinding, error));
                    EXPECT(!rejectedBinding);
                    EXPECT(retainedState.instanceCount() == beforeInstances);
                    EXPECT(players[0] == activePlayerZeroBeforeRejection);
                    EXPECT(stats[0] == activeStatZeroBeforeRejection);
                    mutableCandidatePlayer->entity = candidatePlayerEntity;
                    EXPECT(registered && registered->validate(error));
                    mutableRetainedMap.entities = retainedCreatures;
                    EXPECT(!retainedState.bindCandidateForIsolatedStartup(
                        *retainedMap, rejectedBinding, error));
                    EXPECT(!rejectedBinding);
                    EXPECT(retainedState.instanceCount() == beforeInstances);
                    EXPECT(players[0] == activePlayerZeroBeforeRejection);
                    EXPECT(stats[0] == activeStatZeroBeforeRejection);
                    mutableRetainedMap.entities = retainedEntities;
                    mutableRetainedMap.creatures = retainedEntities;
                    EXPECT(!retainedState.bindCandidateForIsolatedStartup(
                        *retainedMap, rejectedBinding, error));
                    EXPECT(!rejectedBinding);
                    EXPECT(retainedState.instanceCount() == beforeInstances);
                    EXPECT(players[0] == activePlayerZeroBeforeRejection);
                    EXPECT(stats[0] == activeStatZeroBeforeRejection);
                    mutableRetainedMap.creatures = retainedCreatures;
                    EXPECT(registered && registered->validate(error));
                    WorldState::CandidateStartupBinding startupBinding;
					EXPECT(retainedState.bindCandidateForIsolatedStartup(
						*retainedMap, startupBinding, error));
					EXPECT(startupBinding.map() == retainedMap);
					EXPECT(startupBinding.entities() == &registered->entities());
					EXPECT(startupBinding.creatures() == &registered->creatures());
					EXPECT(startupBinding.worldUI() == retainedMap->worldUI);
					EXPECT(startupBinding.player() == retainedPlayer);
					EXPECT(startupBinding.stats() == retainedStat);
					EXPECT(startupBinding.candidate() == registered);
					EXPECT(startupBinding.entity(retainedEntity->getUID()) == retainedEntity);
					EXPECT(startupBinding.entity(0) == nullptr);
					EXPECT(startupBinding.entity(
						static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max()) + 1U)
						== nullptr);
					EXPECT(startupBinding.entity(std::numeric_limits<std::uint32_t>::max()) == nullptr);
					EXPECT(!retainedState.releaseCandidate(*retainedMap));
					EXPECT(!retainedState.clear());
					EXPECT(retainedState.ownsCandidate(*retainedMap));
						WorldState::CandidateStartupBinding movedBinding(
							std::move(startupBinding));
						EXPECT(!startupBinding);
						EXPECT(movedBinding.player() == retainedPlayer);
						movedBinding.reset();
						EXPECT(!movedBinding);
						const Player* const activePlayerBeforeStartup = players[0];
						const Stat* const activeStatBeforeStartup = stats[0];
						std::array<Player*, MAXPLAYERS> allPlayersBeforeStartup{};
						std::array<Stat*, MAXPLAYERS> allStatsBeforeStartup{};
						std::copy(std::begin(players), std::end(players),
							allPlayersBeforeStartup.begin());
						std::copy(std::begin(stats), std::end(stats),
							allStatsBeforeStartup.begin());
						int* const activeGroundedPathMapBeforeStartup = pathMapGrounded;
						int* const activeFlyingPathMapBeforeStartup = pathMapFlying;
						const int activePathMapZoneBeforeStartup = pathMapZone;
						{
							map_t invalidCandidateMap{};
							TileEntityListHandler emptyCandidateIndex;
							CandidatePathMaps preservedPathMaps;
							preservedPathMaps.grounded.push_back(37);
							preservedPathMaps.flying.push_back(41);
							EXPECT(!prepareCandidatePathMaps(invalidCandidateMap,
								emptyCandidateIndex, preservedPathMaps, error));
							EXPECT(preservedPathMaps.grounded.size() == 1
								&& preservedPathMaps.grounded[0] == 37);
							EXPECT(preservedPathMaps.flying.size() == 1
								&& preservedPathMaps.flying[0] == 41);
							EXPECT(pathMapGrounded == activeGroundedPathMapBeforeStartup);
							EXPECT(pathMapFlying == activeFlyingPathMapBeforeStartup);
							EXPECT(pathMapZone == activePathMapZoneBeforeStartup);
						}
						AutomatiaIsolatedStartupServices isolatedServices;
						isolatedServices.setFailurePointForTesting(
							PreparedWorldActivationPlan::FailurePoint::EntityInsertion);
						EXPECT(!isolatedServices.initialize(
							retainedState, *retainedMap, map, error));
						EXPECT(!isolatedServices.ready());
						EXPECT(isolatedServices.map() == nullptr);
						EXPECT(isolatedServices.navigationGraph() == nullptr);
						EXPECT(isolatedServices.pathMaps() == nullptr);
						EXPECT(retainedState.ownsCandidate(*retainedMap));
						EXPECT(retainedState.instanceCount() == beforeInstances);
						EXPECT(players[0] == activePlayerBeforeStartup);
						EXPECT(stats[0] == activeStatBeforeStartup);
						EXPECT(std::equal(std::begin(players), std::end(players),
							allPlayersBeforeStartup.begin()));
						EXPECT(std::equal(std::begin(stats), std::end(stats),
							allStatsBeforeStartup.begin()));
						for (node_t* node = registered ? const_cast<list_t&>(
							registered->entities()).first : nullptr;
							node; node = node->next)
						{
							const auto* entity = static_cast<const Entity*>(node->element);
							EXPECT(entity && entity->myTileListNode == nullptr);
						}
					if (!isolatedServices.initialize(
						retainedState, *retainedMap, map, error))
					{
						std::cerr << "isolated startup failure: " << error << '\n';
						EXPECT(false);
					}
					else
					{
						EXPECT(isolatedServices.ready());
					}
						EXPECT(isolatedServices.map() == retainedMap);
						const CandidatePathMaps* const candidatePathMaps =
							isolatedServices.pathMaps();
						EXPECT(candidatePathMaps != nullptr);
						EXPECT(candidatePathMaps
							&& candidatePathMaps->grounded.size()
								== static_cast<std::size_t>(retainedMap->width)
									* retainedMap->height);
						EXPECT(candidatePathMaps
							&& candidatePathMaps->flying.size()
								== static_cast<std::size_t>(retainedMap->width)
									* retainedMap->height);
						const CandidateGateGraphs* const candidateGateGraphs =
							isolatedServices.gateGraphs();
						EXPECT(candidateGateGraphs != nullptr);
						EXPECT(candidateGateGraphs
							&& candidateGateGraphs->grounded.subzones.size()
								== static_cast<std::size_t>(retainedMap->width)
									* retainedMap->height);
						EXPECT(candidateGateGraphs
							&& candidateGateGraphs->flying.subzones.size()
								== static_cast<std::size_t>(retainedMap->width)
									* retainedMap->height);
						EXPECT(pathMapGrounded == activeGroundedPathMapBeforeStartup);
						EXPECT(pathMapFlying == activeFlyingPathMapBeforeStartup);
						EXPECT(pathMapZone == activePathMapZoneBeforeStartup);
						EXPECT(!isolatedServices.publishPathRuntime(map, error));
						EXPECT(!error.empty());
						EXPECT(!isolatedServices.pathRuntimePublished());
						EXPECT(!isolatedServices.publishPathRuntime(*retainedMap, error));
						EXPECT(!error.empty());
						EXPECT(!isolatedServices.pathRuntimePublished());
						EXPECT(pathMapGrounded == activeGroundedPathMapBeforeStartup);
						EXPECT(pathMapFlying == activeFlyingPathMapBeforeStartup);
						EXPECT(pathMapZone == activePathMapZoneBeforeStartup);
					const VerticalNavigationGraph* const candidateNavigation =
						isolatedServices.navigationGraph();
					EXPECT(candidateNavigation != nullptr);
					EXPECT(candidateNavigation
						&& candidateNavigation->instanceKey() == registered->identity());
					EXPECT(candidateNavigation
						&& candidateNavigation->hasFloor(DEFAULT_PLAYABLE_FLOOR));
						EXPECT(isolatedServices.player() == retainedPlayer);
						EXPECT(isolatedServices.stats() == retainedStat);
						const int candidatePlayerSlot = retainedPlayer->getPlayerNum();
						EXPECT(candidatePlayerSlot >= 0
							&& candidatePlayerSlot < MAXPLAYERS);
						if (candidatePlayerSlot >= 0
							&& candidatePlayerSlot < MAXPLAYERS)
						{
							const std::size_t candidateSlot =
								static_cast<std::size_t>(candidatePlayerSlot);
							stats[candidateSlot] = const_cast<Stat*>(retainedStat);
							EXPECT(!isolatedServices.publishPlayerStatBinding(error));
							EXPECT(players[candidateSlot]
								== allPlayersBeforeStartup[candidateSlot]);
							stats[candidateSlot] = allStatsBeforeStartup[candidateSlot];
							EXPECT(isolatedServices.publishPlayerStatBinding(error));
							EXPECT(players[candidateSlot]
								== const_cast<Player*>(retainedPlayer));
							EXPECT(stats[candidateSlot]
								== const_cast<Stat*>(retainedStat));
							EXPECT(!retainedState.clear());
							EXPECT(retainedState.ownsCandidate(*retainedMap));
							EXPECT(!isolatedServices.publishPlayerStatBinding(error));
							AutomatiaIsolatedStartupServices movedServices(
								std::move(isolatedServices));
							EXPECT(!isolatedServices.ready());
							EXPECT(movedServices.ready());
							isolatedServices = std::move(movedServices);
							EXPECT(isolatedServices.ready());
							EXPECT(!movedServices.ready());
							for (int slot = 0; slot < MAXPLAYERS; ++slot)
							{
								if (slot != candidatePlayerSlot)
								{
									EXPECT(players[slot] == allPlayersBeforeStartup[
										static_cast<std::size_t>(slot)]);
									EXPECT(stats[slot] == allStatsBeforeStartup[
										static_cast<std::size_t>(slot)]);
								}
							}
						}
						for (node_t* node = registered ? const_cast<list_t&>(
							registered->entities()).first : nullptr;
							node; node = node->next)
						{
							const auto* entity = static_cast<const Entity*>(node->element);
							EXPECT(entity && entity->myTileListNode != nullptr);
							EXPECT(entity && entity->myTileListNode->element == entity);
							EXPECT(entity && entity->myTileListNode->list != nullptr);
						}
						EXPECT(retainedState.instanceCount() == beforeInstances);
						EXPECT(!retainedState.releaseCandidate(*retainedMap));
						WorldState::CandidateStorageBinding borrowedStorageBinding;
						std::string borrowedStorageError;
						EXPECT(!retainedState.stageCandidateStorageForActivation(
							*retainedMap, borrowedStorageBinding, borrowedStorageError));
						EXPECT(!static_cast<bool>(borrowedStorageBinding));
						EXPECT(retainedState.ownsCandidate(*retainedMap));
						AutomatiaDetachedWorld::CandidateRuntimeOwner rejectedHandoff;
					EXPECT(!retainedState.takeCandidate(
						*retainedMap, rejectedHandoff, error));
					EXPECT(!rejectedHandoff);
					EXPECT(retainedState.ownsCandidate(*retainedMap));
					isolatedServices.teardown();
						EXPECT(!isolatedServices.ready());
						EXPECT(isolatedServices.navigationGraph() == nullptr);
						EXPECT(isolatedServices.pathMaps() == nullptr);
						EXPECT(isolatedServices.gateGraphs() == nullptr);
						EXPECT(pathMapGrounded == activeGroundedPathMapBeforeStartup);
						EXPECT(pathMapFlying == activeFlyingPathMapBeforeStartup);
						EXPECT(pathMapZone == activePathMapZoneBeforeStartup);
					for (node_t* node = registered ? const_cast<list_t&>(
						registered->entities()).first : nullptr;
						node; node = node->next)
					{
						const auto* entity = static_cast<const Entity*>(node->element);
						EXPECT(entity && entity->myTileListNode == nullptr);
					}
						EXPECT(players[0] == activePlayerBeforeStartup);
						EXPECT(stats[0] == activeStatBeforeStartup);
						EXPECT(std::equal(std::begin(players), std::end(players),
							allPlayersBeforeStartup.begin()));
						EXPECT(std::equal(std::begin(stats), std::end(stats),
							allStatsBeforeStartup.begin()));
					AutomatiaDetachedWorld::CandidateRuntimeOwner stagedHandoff;
					EXPECT(retainedState.takeCandidate(
						*retainedMap, stagedHandoff, error));
					EXPECT(stagedHandoff.get() == registered);
					EXPECT(stagedHandoff.map() == retainedMap);
					EXPECT(stagedHandoff.player() == retainedPlayer);
					EXPECT(stagedHandoff.stats() == retainedStat);
						EXPECT(stagedHandoff.validate(error));
						EXPECT(!retainedState.ownsCandidate(*retainedMap));
						EXPECT(retainedState.clear());
						EXPECT(stagedHandoff.validate(error));
						EXPECT(stagedHandoff.map() == retainedMap);
						const map_t* const candidateMapBeforeStorageStage =
							stagedHandoff.map();
						WorldState stagedStorageState;
						EXPECT(stagedStorageState.retainCandidate(stagedHandoff));
						EXPECT(!stagedHandoff);
						WorldState::CandidateStorageBinding storageBinding;
						EXPECT(stagedStorageState.stageCandidateStorageForActivation(
							*candidateMapBeforeStorageStage, storageBinding, error));
						EXPECT(static_cast<bool>(storageBinding));
						const map_t* const stableCandidateMap = storageBinding.map();
						EXPECT(stableCandidateMap != nullptr);
						EXPECT(stableCandidateMap != candidateMapBeforeStorageStage);
						EXPECT(stableCandidateMap
							&& stableCandidateMap->entities == &registered->entities());
						EXPECT(stableCandidateMap
							&& stableCandidateMap->creatures == &registered->creatures());
						EXPECT(stagedStorageState.ownsStagedCandidate(*stableCandidateMap));
						EXPECT(!stagedStorageState.bindMap(
							const_cast<map_t&>(*stableCandidateMap),
							"candidate-staged-map.lmp", "candidate-staged"));
						EXPECT(stagedStorageState.instanceCount() == 0);
						WorldInstanceIdentity wrongCandidateIdentity;
						EXPECT(wrongCandidateIdentity.set(
							"wrong-candidate.lmp", "phase3e_fixture"));
						EXPECT(!stagedStorageState.registerStagedCandidateInstance(
							const_cast<map_t&>(*stableCandidateMap),
							wrongCandidateIdentity, error));
						EXPECT(stagedStorageState.instanceCount() == 0);
						WorldInstanceIdentity candidateIdentity;
						EXPECT(candidateIdentity.set(
							"player-stat-fixture.lmp", "phase3e_fixture"));
						constexpr std::uint64_t expectedCandidateSimulationTick = 731;
						EXPECT(stagedStorageState.registerStagedCandidateInstance(
							const_cast<map_t&>(*stableCandidateMap),
							candidateIdentity, error,
							expectedCandidateSimulationTick));
						if (!stagedStorageState.find(candidateIdentity.key()))
			{
				std::cerr << "staged candidate instance registration failed: "
					<< error << '\n';
			}
			const std::string candidateInstanceKey = candidateIdentity.key();
						const MapInstance* const stagedInstance =
							stagedStorageState.find(candidateInstanceKey);
						EXPECT(stagedInstance != nullptr);
						EXPECT(stagedInstance
							&& stagedInstance->loadedMap == stableCandidateMap);
						EXPECT(stagedInstance
							&& stagedInstance->simulationTick
								== expectedCandidateSimulationTick);
						EXPECT(stagedInstance
							&& stagedInstance->playerEntities.count(
								retainedPlayer->getPlayerNum()) == 1);
						EXPECT(!stagedStorageState.activate(candidateInstanceKey));
						EXPECT(stagedStorageState.instanceFor(*stableCandidateMap)
							== stagedInstance);
						const int stagedPlayerSlot = retainedPlayer->getPlayerNum();
						if (stagedPlayerSlot >= 0 && stagedPlayerSlot < MAXPLAYERS)
						{
							const std::size_t slot = static_cast<std::size_t>(stagedPlayerSlot);
							Player* const previousPlayer = players[slot];
							Stat* const previousStats = stats[slot];
							players[slot] = const_cast<Player*>(retainedPlayer);
							stats[slot] = const_cast<Stat*>(retainedStat);
							EXPECT(!stagedStorageState.unregisterStagedCandidateInstance(
								*stableCandidateMap));
							EXPECT(stagedStorageState.find(candidateInstanceKey)
								!= nullptr);
							players[slot] = previousPlayer;
							stats[slot] = previousStats;
						}
						EXPECT(stagedStorageState.unregisterStagedCandidateInstance(
							*stableCandidateMap));
						EXPECT(stagedStorageState.find(candidateInstanceKey) == nullptr);
						EXPECT(stagedStorageState.instanceCount() == 0);
						EXPECT(stagedStorageState.stagedCandidate(*stableCandidateMap)
							== registered);
						EXPECT(!stagedStorageState.ownsCandidate(
							*candidateMapBeforeStorageStage));
						EXPECT(!stagedStorageState.releaseStagedCandidate(
							*stableCandidateMap));
						EXPECT(!stagedStorageState.clear());
						EXPECT(stagedStorageState.ownsStagedCandidate(*stableCandidateMap));
						storageBinding.reset();
						EXPECT(stagedStorageState.releaseStagedCandidate(
							*stableCandidateMap));
						EXPECT(!stagedStorageState.ownsStagedCandidate(*stableCandidateMap));
						EXPECT(stagedStorageState.clear());
						EXPECT(!stagedHandoff);
					EXPECT(!retainedState.releaseCandidate(*retainedMap));
					EXPECT(!retainedState.ownsCandidate(*retainedMap));
                        EXPECT(retainedState.instanceCount() == beforeInstances);
                    }

                    // Exercise the actual WorldState publication transaction
                    // independently of the earlier retention/staging checks.
                    // The ambient-light initializer operates on the shared world
                    // lightmaps. Exercise a callback Light on the default floor so
                    // candidate activation initializes ambient first, then
                    // reapplies this captured contribution.
                    const PlayableFloorId callbackLightPreviousFloor =
                        runtimeIdentityEntity->playableFloor;
                    runtimeIdentityEntity->playableFloor = DEFAULT_PLAYABLE_FLOOR;
                    EXPECT(sourceTileIndex->updateEntity(*runtimeIdentityEntity) != nullptr);
                    const auto callbackLightPreviousBehavior =
                        runtimeIdentityEntity->behavior;
                    std::array<Sint32, NUMENTITYSKILLS> callbackLightPreviousSkills{};
                    std::copy(std::begin(runtimeIdentityEntity->skill),
                        std::end(runtimeIdentityEntity->skill),
                        callbackLightPreviousSkills.begin());
                    runtimeIdentityEntity->behavior = &actLightSource;
                    runtimeIdentityEntity->lightSourceBrightness = 30;
                    runtimeIdentityEntity->lightSourceAlwaysOn = 1;
                    runtimeIdentityEntity->lightSourceInvertPower = 0;
                    constexpr Sint32 callbackLightTestRadius = 3;
                    runtimeIdentityEntity->lightSourceRadius = callbackLightTestRadius;
                    runtimeIdentityEntity->lightSourceFlicker = 0;
                    runtimeIdentityEntity->lightSourceRGB = 0x00ffffff;
                    runtimeIdentityEntity->skill[8] = 1;
                    runtimeIdentityEntity->skill[9] = 6;
                    runtimeIdentityEntity->skill[10] = 1;
                    const Sint32 callbackLightTileX =
                        static_cast<Sint32>(runtimeIdentityEntity->x / 16);
                    const Sint32 callbackLightTileY =
                        static_cast<Sint32>(runtimeIdentityEntity->y / 16);
                    const Sint32 callbackLightDx =
                        callbackLightTileX + 2 < static_cast<Sint32>(map.width) ? 2 : 0;
                    const Sint32 callbackLightDy = callbackLightDx == 2 ? 0 : 2;
                    const bool callbackLightOcclusionInBounds =
                        callbackLightTileX >= 0 && callbackLightTileY >= 0
                        && callbackLightTileX + callbackLightDx < static_cast<Sint32>(map.width)
                        && callbackLightTileY + callbackLightDy < static_cast<Sint32>(map.height)
                        && (callbackLightDx == 2 || callbackLightDy == 2);
                    EXPECT(callbackLightOcclusionInBounds);
                    const std::size_t callbackLightTargetOffset =
                        static_cast<std::size_t>(callbackLightDy
                            + callbackLightTestRadius)
                        + static_cast<std::size_t>(callbackLightDx
                            + callbackLightTestRadius)
                            * static_cast<std::size_t>(callbackLightTestRadius * 2 + 1);
                    const Sint32 callbackLightBlockerX = callbackLightTileX
                        + callbackLightDx / 2;
                    const Sint32 callbackLightBlockerY = callbackLightTileY
                        + callbackLightDy / 2;
                    const std::size_t callbackLightBlockerIndex =
                        static_cast<std::size_t>(OBSTACLELAYER)
                        + static_cast<std::size_t>(callbackLightBlockerY) * MAPLAYERS
                        + static_cast<std::size_t>(callbackLightBlockerX)
                            * MAPLAYERS * map.height;
                    {
                        const SpatialSpawnContext lightSourceContext{
                            runtimeIdentityEntity->playableFloor,
                            runtimeIdentityEntity->spatialRevision,
                            runtimeIdentityEntity->authoredMapLayer};
                        ScopedPlayableFloorRuntimeContext scopedContext(
                            lightSourceContext);
                        struct ScopedLightOcclusionTileRestore
                        {
                            Sint32* tiles = nullptr;
                            std::size_t index = 0;
                            Sint32 previous = 0;
                            ~ScopedLightOcclusionTileRestore()
                            {
                                if (tiles) tiles[index] = previous;
                            }
                        } restoreLightOcclusionTile;
                        if (callbackLightOcclusionInBounds)
                        {
                            restoreLightOcclusionTile.tiles = map.tiles;
                            restoreLightOcclusionTile.index = callbackLightBlockerIndex;
                            restoreLightOcclusionTile.previous =
                                map.tiles[callbackLightBlockerIndex];
                            map.tiles[callbackLightBlockerIndex] = 1;
                        }
                        runtimeIdentityEntity->actLightSource();
                    }
                    sourceCallbackLight = runtimeIdentityEntity->light;
                    EXPECT(sourceCallbackLight != nullptr);
                    EXPECT(sourceCallbackLight
                        && sourceCallbackLight->playableFloor == DEFAULT_PLAYABLE_FLOOR);
                    EXPECT(sourceCallbackLight
                        && sourceCallbackLight->sourceTag == LIGHT_SOURCE_UNKNOWN);
                    if (callbackLightOcclusionInBounds && sourceCallbackLight)
                    {
                        const Sint32 lightState = runtimeIdentityEntity->skill[8];
                        const Sint32 brightness = lightState == 2
                            ? std::max(runtimeIdentityEntity->lightSourceBrightness - 16, 0)
                            : runtimeIdentityEntity->lightSourceBrightness;
                        const Uint32 rgb = static_cast<Uint32>(
                            runtimeIdentityEntity->lightSourceRGB);
                        const float intensity = static_cast<float>(brightness) / 255.f;
                        const float red = (intensity / 255.f)
                            * static_cast<float>(rgb & 0xffU);
                        const float green = (intensity / 255.f)
                            * static_cast<float>((rgb >> 8) & 0xffU);
                        const float blue = (intensity / 255.f)
                            * static_cast<float>((rgb >> 16) & 0xffU);
                        const std::size_t lightCountBeforeProbe = light_l.size;
                        light_t* const currentGeometryProbe =
                            lightSphereShadowOnPlayableFloor(0,
                                sourceCallbackLight->x, sourceCallbackLight->y,
                                sourceCallbackLight->playableFloor,
                                sourceCallbackLight->layer,
                                sourceCallbackLight->radius,
                                red, green, blue, 0.f, 0.5f);
                        EXPECT(currentGeometryProbe != nullptr);
                        EXPECT(currentGeometryProbe
                            && currentGeometryProbe->tiles[callbackLightTargetOffset].x > 0.f);
                        if (currentGeometryProbe && currentGeometryProbe->node)
                        {
                            list_RemoveNode(currentGeometryProbe->node);
                        }
                        EXPECT(light_l.size == lightCountBeforeProbe);
                    }
					// Make the two registered owners' Entity order differ from their
					// actual Light-list order, as can happen when callback Lights are
					// created on later simulation updates. Rebuild the fixture's raw
					// Lightmap from its ambient baseline and cached fields in list order.
					initializeMapAmbientLightmap(map);
					sourceEntity->removeLightField();
					for (int view = 0; view < MAXPLAYERS + 1; ++view)
					{
						auto& explicitFloorLightmap = lightmapForPlayableFloor(
							view, sourceEntity->playableFloor, map.width, map.height);
						std::fill(explicitFloorLightmap.begin(),
							explicitFloorLightmap.end(), vec4_t{});
						sourceDefaultFloorLightmapBaseline[
							static_cast<std::size_t>(view)] =
							lightmapForPlayableFloor(view, DEFAULT_PLAYABLE_FLOOR,
								map.width, map.height);
						sourceExplicitFloorLightmapBaseline[
							static_cast<std::size_t>(view)] = explicitFloorLightmap;
					}
					sourceRuntimeLight = buildRuntimeLightFieldOnPlayableFloor(0,
						static_cast<Sint32>(sourceEntity->x / 16),
						static_cast<Sint32>(sourceEntity->y / 16),
						sourceEntity->playableFloor,
						sourceEntity->structuralLightmapLayer(),
						fixturePlayerTorchDefinition.radius,
						fixturePlayerTorchDefinition.r,
						fixturePlayerTorchDefinition.g,
						fixturePlayerTorchDefinition.b,
						fixturePlayerTorchDefinition.a,
						fixturePlayerTorchDefinition.falloff_exp,
						fixturePlayerTorchDefinition.shadows);
					EXPECT(sourceRuntimeLight != nullptr);
					if (sourceRuntimeLight)
					{
						sourceRuntimeLight->sourceTag = LIGHT_SOURCE_PLAYER_TORCH;
						sourceEntity->light = sourceRuntimeLight;
						std::vector<const light_t*> sourceLightListOrder{
							sourceCallbackLight, sourceRuntimeLight};
						EXPECT(applyRuntimeLightContributionFieldsInOrder(
							sourceLightListOrder));
					}
                    EXPECT(AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                        map, "player-stat-fixture.lmp#phase3e_fixture",
                        sourceStat->inventory, sourceEntity->getUID(), entity_uids,
                        itemuids, callbackLightGraph, error));
                    EXPECT(callbackLightGraph["entities"][1].value(
                        "behavior", std::string{}) == "light_source");
					EXPECT(callbackLightGraph["schema_version"] == 44U);
                    EXPECT(callbackLightGraph["entities"][0]["runtime_light"]
                        .value("light_list_order", UINT64_MAX) == 1U);
                    EXPECT(callbackLightGraph["entities"][1]["runtime_light"]
                        .value("light_list_order", UINT64_MAX) == 0U);
                    EXPECT(callbackLightGraph["entities"][1]["runtime_light"]
                        .value("kind", std::string{}) == "entity_light_source");
                    EXPECT(callbackLightGraph["entities"][1]["runtime_light"]
                        .value("field_fingerprint", UINT64_C(0))
                        == (sourceCallbackLight
                            ? runtimeLightFieldFingerprint(*sourceCallbackLight)
                            : UINT64_C(0)));
                    EXPECT(callbackLightGraph["entities"][1]["runtime_light"]
                        .contains("field_tiles"));
                    EXPECT(sourceCallbackLight
                        && sourceCallbackLight->tiles[callbackLightTargetOffset].x == 0.f
                        && sourceCallbackLight->tiles[callbackLightTargetOffset].y == 0.f
                        && sourceCallbackLight->tiles[callbackLightTargetOffset].z == 0.f
                        && sourceCallbackLight->tiles[callbackLightTargetOffset].w == 0.f);
                    if (callbackLightOcclusionInBounds)
                    {
                        const std::size_t geometryBlockerOffset =
                            static_cast<std::size_t>(callbackLightBlockerY) * MAPLAYERS
                            + static_cast<std::size_t>(callbackLightBlockerX)
                                * MAPLAYERS * map.height
                            + static_cast<std::size_t>(OBSTACLELAYER);
                        EXPECT(callbackLightGraph["map_geometry"]["tiles"]
                            [geometryBlockerOffset] == 0);
                    }
                    EXPECT(callbackLightGraph["entities"][1]["runtime_light"]
                        ["field_tiles"][0][callbackLightTargetOffset]
                        == AutomatiaRuntimeGraph::Json::array({0U, 0U, 0U, 0U}));
                    {
                        auto missingLightOrderGraph = callbackLightGraph;
                        missingLightOrderGraph["entities"][1]["runtime_light"]
                            .erase("light_list_order");
                        std::string invalidLightOrderError;
                        EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                            missingLightOrderGraph,
                            "player-stat-fixture.lmp#phase3e_fixture",
                            invalidLightOrderError));
                        EXPECT(invalidLightOrderError.find("incomplete or malformed")
                            != std::string::npos);

                        auto duplicateLightOrderGraph = callbackLightGraph;
                        duplicateLightOrderGraph["entities"][0]["runtime_light"]
                            ["light_list_order"] = 0U;
                        invalidLightOrderError.clear();
                        EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                            duplicateLightOrderGraph,
                            "player-stat-fixture.lmp#phase3e_fixture",
                            invalidLightOrderError));
                        EXPECT(invalidLightOrderError.find("duplicated")
                            != std::string::npos);
                    }
                    {
                        auto corruptedLightGraph = callbackLightGraph;
                        corruptedLightGraph["entities"][1]["runtime_light"]
                            ["field_tiles"][0][callbackLightTargetOffset][0]
                            = UINT32_C(0x3f800000);
                        std::string corruptedFieldError;
                        EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                            corruptedLightGraph,
                            "player-stat-fixture.lmp#phase3e_fixture",
                            corruptedFieldError));
                        EXPECT(corruptedFieldError.find(
                            "does not match its captured fingerprint")
                            != std::string::npos);
                    }
                    auto activationCandidate = std::make_unique<CandidateMap>(
                        "player-stat-fixture.lmp#phase3e_fixture", 1, 1);
                    const bool activationRestored = activationCandidate->restoreRuntimeGraph(
                        callbackLightGraph, fullState,
                        "player-stat-fixture.lmp#phase3e_fixture", error);
                    if (!activationRestored)
                    {
                        std::cerr << "phase3e activation restore failed: " << error << '\n';
                    }
                    EXPECT(activationRestored);
                    CandidateRuntimeOwner activationOwner;
                    const bool activationAdopted = CandidateRuntimeOwner::adopt(
                        activationCandidate, activationOwner, error);
                    if (!activationAdopted)
                    {
                        std::cerr << "phase3e activation adopt failed: " << error << '\n';
                    }
                    EXPECT(activationAdopted);

                    const map_t* const activationOriginalMap =
                        &activationOwner.get()->map();
                    WorldState activationState;
                    EXPECT(activationState.retainCandidate(activationOwner));
                    AutomatiaIsolatedStartupServices activationStartup;
                    EXPECT(activationStartup.initialize(
                        activationState, *activationOriginalMap, map, error));
                    std::unique_ptr<CandidatePathRuntimeBinding> activationPathRuntime =
                        activationStartup.takePathRuntimeBinding();
                    EXPECT(activationPathRuntime != nullptr);
                    activationStartup.teardown();
                    WorldState::CandidateStorageBinding activationStorage;
                    const map_t* const originalGlobalMapAddress = &map;
                    Sint32* const originalGlobalTiles = map.tiles;
                    list_t* const originalGlobalEntities = map.entities;
                    const std::uint32_t originalGlobalWidth = map.width;
                    int* const originalGroundedPathMap = pathMapGrounded;
                    int* const originalFlyingPathMap = pathMapFlying;
                    const int originalPathMapZone = pathMapZone;
                    std::array<Player*, MAXPLAYERS> playersBeforeActivation{};
                    std::array<Stat*, MAXPLAYERS> statsBeforeActivation{};
                    std::copy(std::begin(players), std::end(players),
                        playersBeforeActivation.begin());
                    std::copy(std::begin(stats), std::end(stats),
                        statsBeforeActivation.begin());
                    std::array<bool*, MAXPLAYERS + 1> visibilityBeforeActivation{};
                    visibilityBeforeActivation[0] = menucam.vismap;
                    for (int slot = 0; slot < MAXPLAYERS; ++slot)
                    {
                        visibilityBeforeActivation[static_cast<std::size_t>(slot + 1)] =
                            cameras[slot].vismap;
                    }
                    const std::array<BaronyRNG::State, 5> rngBeforeActivation{{
                        local_rng.snapshot(), net_rng.snapshot(), map_rng.snapshot(),
                        map_server_rng.snapshot(), map_sequence_rng.snapshot()
                    }};
                    const auto rngStatesEqual = [](const auto& first,
                        const auto& second) {
                        for (std::size_t index = 0; index < first.size(); ++index)
                        {
                            const auto& left = first[index];
                            const auto& right = second[index];
                            if (left.seeded != right.seeded
                                || left.seed_size != right.seed_size
                                || left.i1 != right.i1 || left.i2 != right.i2
                                || left.bytes_read != right.bytes_read
                                || left.seed != right.seed
                                || left.buffer != right.buffer)
                            {
                                return false;
                            }
                        }
                        return true;
                    };
                    const auto productionRngSnapshot = [] {
                        return std::array<BaronyRNG::State, 5>{{
                            local_rng.snapshot(), net_rng.snapshot(), map_rng.snapshot(),
                            map_server_rng.snapshot(), map_sequence_rng.snapshot()
                        }};
                    };
                    struct DisplacedChanneledSpellFixture
                    {
                        spell_t* spell = nullptr;
                        node_t* childNode = nullptr;
                        node_t* channeledNode = nullptr;

                        bool install(Entity& sourceOwner)
                        {
                            if (channeledSpells[0].size != 0)
                            {
                                return false;
                            }
                            spell_t* const definition = getSpellFromID(SPELL_LIGHT);
                            spell = definition ? copySpell(definition) : nullptr;
                            if (!spell || !spell_isChanneled(spell))
                            {
                                if (spell) spellDeconstructor(spell);
                                spell = nullptr;
                                return false;
                            }
                            childNode = list_AddNodeLast(&sourceOwner.children);
                            if (!childNode)
                            {
                                spellDeconstructor(spell);
                                spell = nullptr;
                                return false;
                            }
                            childNode->element = spell;
                            childNode->size = sizeof(spell_t);
                            childNode->deconstructor = &spellDeconstructor;
                            channeledNode = list_AddNodeLast(&channeledSpells[0]);
                            if (!channeledNode)
                            {
                                list_RemoveNode(childNode);
                                childNode = nullptr;
                                spell = nullptr;
                                return false;
                            }
                            channeledNode->element = spell;
                            channeledNode->size = sizeof(spell_t);
                            channeledNode->deconstructor = &emptyDeconstructor;
                            spell->sustain_node = channeledNode;
                            return true;
                        }

                        void remove() noexcept
                        {
                            if (childNode && childNode->list)
                            {
                                list_RemoveNode(childNode);
                            }
                            else if (spell)
                            {
                                spellDeconstructor(spell);
                            }
                            spell = nullptr;
                            childNode = nullptr;
                            channeledNode = nullptr;
                        }

                        ~DisplacedChanneledSpellFixture()
                        {
                            remove();
                        }
                    } displacedChanneledSpell;
                    node_t* displacedChanneledSpellNode = nullptr;
                    const bool previousHeadless = headless;
                    headless = true;
                    EXPECT(activationState.bindMap(map,
                        "player-stat-fixture.lmp", "phase3e_source"));
                    const std::string activationSourceKey =
                        activationState.activeIdentity()
                            ? activationState.activeIdentity()->key() : std::string{};
                    EXPECT(activationState.stageCandidateStorageForActivation(
                        *activationOriginalMap, activationStorage, error));
                    const map_t* const activationStagedMap = activationStorage.map();
                    WorldInstanceIdentity activationIdentity;
                    EXPECT(activationIdentity.set("player-stat-fixture.lmp",
                        "phase3e_fixture"));
                    EXPECT(activationState.registerStagedCandidateInstance(
                        const_cast<map_t&>(*activationStagedMap),
                        activationIdentity, error));
                    const std::string activationKey = activationIdentity.key();
                    const Sint32* const sourceTilesBeforeMissingPathReject = map.tiles;
                    list_t* const sourceEntitiesBeforeMissingPathReject = map.entities;
                    int* const sourceGroundedBeforeMissingPathReject = pathMapGrounded;
                    int* const sourceFlyingBeforeMissingPathReject = pathMapFlying;
                    const int sourceZoneBeforeMissingPathReject = pathMapZone;
                    EXPECT(!activationState.activate(activationKey));
                    EXPECT(activationState.activeIdentity()
                        && activationState.activeIdentity()->key()
                            == activationSourceKey);
                    EXPECT(map.tiles == sourceTilesBeforeMissingPathReject);
                    EXPECT(map.entities == sourceEntitiesBeforeMissingPathReject);
                    EXPECT(pathMapGrounded == sourceGroundedBeforeMissingPathReject);
                    EXPECT(pathMapFlying == sourceFlyingBeforeMissingPathReject);
                    EXPECT(pathMapZone == sourceZoneBeforeMissingPathReject);
                    EXPECT(std::equal(std::begin(players), std::end(players),
                        playersBeforeActivation.begin()));
                    EXPECT(std::equal(std::begin(stats), std::end(stats),
                        statsBeforeActivation.begin()));
                    EXPECT(menucam.vismap == visibilityBeforeActivation[0]);
                    for (int slot = 0; slot < MAXPLAYERS; ++slot)
                    {
                        EXPECT(cameras[slot].vismap
                            == visibilityBeforeActivation[static_cast<std::size_t>(slot + 1)]);
                    }
                    EXPECT(activationState.stageCandidatePathRuntime(
                        *activationStagedMap, activationPathRuntime, error));
                    EXPECT(activationPathRuntime == nullptr);
                    const CandidateMap* const activationCandidateView =
                        activationState.stagedCandidate(*activationStagedMap);
                    EXPECT(activationState.find(activationKey) != nullptr);
                    EXPECT(!activationState.find(activationKey)
                        || !activationState.find(activationKey)->runtimeInitialized);
                    Player* const activationCandidatePlayer = activationCandidateView
                        ? const_cast<Player*>(activationCandidateView->productionPlayer())
                        : nullptr;
                    Entity* const activationPlayerEntity = activationCandidateView
                        ? const_cast<Entity*>(activationCandidateView->productionPlayer()->entity)
                        : nullptr;
                    Entity* activationCallbackEntity = nullptr;
                    if (activationCandidateView)
                    {
                        for (node_t* node = const_cast<list_t&>(
                                activationCandidateView->entities()).first;
                            node; node = node->next)
                        {
                            auto* const entity = static_cast<Entity*>(node->element);
                            if (entity && entity->getUID()
                                == runtimeIdentityEntity->getUID())
                            {
                                activationCallbackEntity = entity;
                                break;
                            }
                        }
                    }
                    EXPECT(activationCallbackEntity != nullptr);
                    EXPECT(activationCallbackEntity
                        && activationCallbackEntity->behavior == &actLightSource);
                    const auto candidateTileBindingsAreClear = [&]() {
                        for (node_t* node = activationStagedMap->entities->first;
                            node; node = node->next)
                        {
                            const auto* entity = static_cast<const Entity*>(node->element);
                            if (!entity || node->list != activationStagedMap->entities
                                || entity->mynode != node || entity->myTileListNode)
                            {
                                return false;
                            }
                        }
                        return true;
                    };
                    EXPECT(candidateTileBindingsAreClear());
                    EXPECT(activationPlayerEntity != nullptr);
                    if (activationPlayerEntity)
                    {
                        activationPlayerEntity->myTileListNode =
                            reinterpret_cast<node_t*>(static_cast<std::uintptr_t>(1));
                        EXPECT(!activationState.activate(activationKey));
                        EXPECT(map.tiles == originalGlobalTiles);
                        EXPECT(map.entities == originalGlobalEntities);
                        EXPECT(map.width == originalGlobalWidth);
                        EXPECT(pathMapGrounded == originalGroundedPathMap);
                        EXPECT(pathMapFlying == originalFlyingPathMap);
                        EXPECT(pathMapZone == originalPathMapZone);
                        EXPECT(std::equal(std::begin(players), std::end(players),
                            playersBeforeActivation.begin()));
                        EXPECT(std::equal(std::begin(stats), std::end(stats),
                            statsBeforeActivation.begin()));
                        activationPlayerEntity->myTileListNode = nullptr;
                    }
                    EXPECT(candidateTileBindingsAreClear());
                    EXPECT(displacedChanneledSpell.install(*sourceEntity));
                    displacedChanneledSpellNode = displacedChanneledSpell.channeledNode;
                    EXPECT(displacedChanneledSpellNode
                        && displacedChanneledSpellNode->list == &channeledSpells[0]
                        && channeledSpells[0].size == 1);
                    activationState.setActivationFailurePointForTesting(
                        WorldState::ActivationFailurePoint::AfterCandidateServicesPublished);
                    EXPECT(!activationState.activate(activationKey));
                    EXPECT(candidateTileBindingsAreClear());
                    EXPECT(channeledSpells[0].size == 1);
                    EXPECT(displacedChanneledSpellNode
                        && displacedChanneledSpellNode->list == &channeledSpells[0]
                        && channeledSpells[0].first == displacedChanneledSpellNode);
                    EXPECT(activationState.activeIdentity()
                        && activationState.activeIdentity()->key()
                            == activationSourceKey);
                    EXPECT(activationState.activeInstance()
                        && activationState.activeInstance()->loadedMap == &map);
                    EXPECT(map.tiles == originalGlobalTiles);
                    EXPECT(map.entities == originalGlobalEntities);
                    EXPECT(map.width == originalGlobalWidth);
                    EXPECT(pathMapGrounded == originalGroundedPathMap);
                    EXPECT(pathMapFlying == originalFlyingPathMap);
                    EXPECT(pathMapZone == originalPathMapZone);
                    EXPECT(std::equal(std::begin(players), std::end(players),
                        playersBeforeActivation.begin()));
                    EXPECT(std::equal(std::begin(stats), std::end(stats),
                        statsBeforeActivation.begin()));
                    EXPECT(menucam.vismap == visibilityBeforeActivation[0]);
                    for (int slot = 0; slot < MAXPLAYERS; ++slot)
                    {
                        EXPECT(cameras[slot].vismap
                            == visibilityBeforeActivation[static_cast<std::size_t>(slot + 1)]);
                    }
                    EXPECT(activationState.find(activationKey)
                        && activationState.find(activationKey)->loadedMap
                            == activationStagedMap);
                    EXPECT(activationState.stagedCandidate(*activationStagedMap)
                        == activationCandidateView);
                    EXPECT(activationState.ownsStagedCandidate(*activationStagedMap));
                    EXPECT(activationPlayerEntity && activationPlayerEntity->light == nullptr);
                    EXPECT(activationCallbackEntity
                        && activationCallbackEntity->light == nullptr);
                    const node_t* const sourceRuntimeLightNode = sourceRuntimeLight
                        ? sourceRuntimeLight->node : nullptr;
                    const node_t* const sourceCallbackLightNode = sourceCallbackLight
                        ? sourceCallbackLight->node : nullptr;
                    activationState.setActivationFailurePointForTesting(
                        WorldState::ActivationFailurePoint::AfterRuntimeLightsRestored);
                    EXPECT(!activationState.activate(activationKey));
                    EXPECT(activationState.activeIdentity()
                        && activationState.activeIdentity()->key()
                            == activationSourceKey);
                    EXPECT(map.entities == originalGlobalEntities);
                    EXPECT(sourceEntity->light == sourceRuntimeLight);
                    EXPECT(sourceRuntimeLight
                        && sourceRuntimeLight->node == sourceRuntimeLightNode
                        && sourceRuntimeLight->node->list == &light_l);
                    EXPECT(runtimeIdentityEntity->light == sourceCallbackLight);
                    EXPECT(sourceCallbackLight
                        && sourceCallbackLight->node == sourceCallbackLightNode
                        && sourceCallbackLight->node->list == &light_l);
                    EXPECT(activationPlayerEntity
                        && activationPlayerEntity->light == nullptr);
                    EXPECT(activationCallbackEntity
                        && activationCallbackEntity->light == nullptr);
                    EXPECT(light_l.size == priorLightListSize
                        + (sourceRuntimeLight ? 1U : 0U)
                        + (sourceCallbackLight ? 1U : 0U));
                    activationState.setActivationFailurePointForTesting(
                        WorldState::ActivationFailurePoint::StaleCandidatePlayerBindingBeforeCommit);
                    EXPECT(!activationState.activate(activationKey));
                    EXPECT(activationCandidatePlayer
                        && activationCandidatePlayer->entity == nullptr);
                    if (activationCandidatePlayer)
                    {
                        activationCandidatePlayer->entity = activationPlayerEntity;
                    }
                    EXPECT(activationCandidatePlayer
                        && activationCandidatePlayer->entity == activationPlayerEntity);
                    EXPECT(candidateTileBindingsAreClear());
                    EXPECT(activationState.activeIdentity()
                        && activationState.activeIdentity()->key() == activationSourceKey);
                    EXPECT(map.tiles == originalGlobalTiles);
                    EXPECT(map.entities == originalGlobalEntities);
                    EXPECT(pathMapGrounded == originalGroundedPathMap);
                    EXPECT(pathMapFlying == originalFlyingPathMap);
                    EXPECT(std::equal(std::begin(players), std::end(players),
                        playersBeforeActivation.begin()));
                    EXPECT(std::equal(std::begin(stats), std::end(stats),
                        statsBeforeActivation.begin()));
                    EXPECT(activationState.activate(activationKey));
                    light_t* const activatedPlayerLight = activationPlayerEntity
                        ? activationPlayerEntity->light : nullptr;
                    node_t* const activatedPlayerLightNode = activatedPlayerLight
                        ? activatedPlayerLight->node : nullptr;
                    light_t* const activatedCallbackLight = activationCallbackEntity
                        ? activationCallbackEntity->light : nullptr;
                    node_t* const activatedCallbackLightNode = activatedCallbackLight
                        ? activatedCallbackLight->node : nullptr;
                    const auto activeCandidateLightListIsExact = [&]() {
                        bool foundPlayerLight = false;
                        bool foundCallbackLight = false;
                        std::size_t count = 0;
                        for (node_t* node = light_l.first; node; node = node->next)
                        {
                            ++count;
                            foundPlayerLight = foundPlayerLight
                                || node == activatedPlayerLightNode;
                            foundCallbackLight = foundCallbackLight
                                || node == activatedCallbackLightNode;
                        }
                        return count == 2 && light_l.size == 2
                            && foundPlayerLight && foundCallbackLight
                            && activatedPlayerLightNode
                            && activatedCallbackLightNode
                            && activatedPlayerLightNode != activatedCallbackLightNode;
                    };
                    EXPECT(activatedPlayerLight != nullptr);
                    EXPECT(activatedPlayerLight != sourceRuntimeLight);
                    EXPECT(activatedPlayerLight
                        && activatedPlayerLight->sourceTag
                            == static_cast<Uint8>(LIGHT_SOURCE_PLAYER_TORCH));
                    EXPECT(activatedPlayerLight
                        && runtimeLightFieldFingerprint(*activatedPlayerLight)
                            == (sourceRuntimeLight
                                ? runtimeLightFieldFingerprint(*sourceRuntimeLight)
                                : UINT64_C(0)));
                    EXPECT(activatedPlayerLightNode
                        && activatedPlayerLightNode->list == &light_l
                        && activatedPlayerLightNode->element == activatedPlayerLight);
                    EXPECT(activatedCallbackLight != nullptr);
                    EXPECT(activatedCallbackLight != sourceCallbackLight);
                    EXPECT(activatedCallbackLight
                        && activatedCallbackLight->playableFloor == DEFAULT_PLAYABLE_FLOOR);
                    EXPECT(activatedCallbackLight
                        && activatedCallbackLight->sourceTag == LIGHT_SOURCE_UNKNOWN);
                    EXPECT(activatedCallbackLight
                        && runtimeLightFieldFingerprint(*activatedCallbackLight)
                            == (sourceCallbackLight
                                ? runtimeLightFieldFingerprint(*sourceCallbackLight)
                                : UINT64_C(0)));
                    const auto lightContributionFieldsEqual = [](
                        const light_t* first, const light_t* second)
                    {
                        if (!first || !second || !first->tiles || !second->tiles
                            || first->radius != second->radius
                            || first->contributionLayerCount
                                != second->contributionLayerCount)
                        {
                            return false;
                        }
                        for (int contribution = 0;
                            contribution < first->contributionLayerCount;
                            ++contribution)
                        {
                            if (first->contributionLayers[contribution]
                                != second->contributionLayers[contribution])
                            {
                                return false;
                            }
                        }
                        const std::size_t diameter =
                            static_cast<std::size_t>(first->radius) * 2U + 1U;
                        const std::size_t tileCount = diameter * diameter
                            * static_cast<std::size_t>(first->contributionLayerCount);
                        for (std::size_t tile = 0; tile < tileCount; ++tile)
                        {
                            const vec4_t& left = first->tiles[tile];
                            const vec4_t& right = second->tiles[tile];
                            if (std::memcmp(&left.x, &right.x, sizeof(float)) != 0
                                || std::memcmp(&left.y, &right.y, sizeof(float)) != 0
                                || std::memcmp(&left.z, &right.z, sizeof(float)) != 0
                                || std::memcmp(&left.w, &right.w, sizeof(float)) != 0)
                            {
                                return false;
                            }
                        }
                        return true;
                    };
                    EXPECT(lightContributionFieldsEqual(
                        sourceCallbackLight, activatedCallbackLight));
                    EXPECT(lightContributionFieldsEqual(
                        sourceRuntimeLight, activatedPlayerLight));
					EXPECT(map.playableFloors.hasFloor(1));
					EXPECT(!map.playableFloorUsesAuthoredLayerStack(1));
					EXPECT(sourceRuntimeLight
						&& sourceRuntimeLight->playableFloor == 1);
					EXPECT(sourceCallbackLight
						&& sourceCallbackLight->playableFloor == DEFAULT_PLAYABLE_FLOOR);
					auto expectedRuntimeLightmaps =
						sourceDefaultFloorLightmapBaseline;
					auto expectedExplicitFloorLightmaps =
						sourceExplicitFloorLightmapBaseline;
					const std::array<const light_t*, 2> capturedLightOrder{{
						sourceCallbackLight, sourceRuntimeLight}};
					for (const light_t* const capturedLight : capturedLightOrder)
					{
						if (!capturedLight || !capturedLight->tiles) continue;
						const std::size_t diameter =
							static_cast<std::size_t>(capturedLight->radius) * 2U + 1U;
						const std::size_t tilesPerLayer = diameter * diameter;
						for (std::size_t localX = 0; localX < diameter; ++localX)
						{
							const Sint32 mapX = capturedLight->x
								+ static_cast<Sint32>(localX) - capturedLight->radius;
							if (mapX < 0 || mapX >= static_cast<Sint32>(map.width)) continue;
							for (std::size_t localY = 0; localY < diameter; ++localY)
							{
								const Sint32 mapY = capturedLight->y
									+ static_cast<Sint32>(localY) - capturedLight->radius;
								if (mapY < 0 || mapY >= static_cast<Sint32>(map.height)) continue;
								const std::size_t localOffset = localY + localX * diameter;
								const std::size_t mapOffset = static_cast<std::size_t>(mapY)
									+ static_cast<std::size_t>(mapX) * map.height;
								for (int contribution = 0;
									contribution < capturedLight->contributionLayerCount;
									++contribution)
								{
									const std::size_t fieldOffset =
										static_cast<std::size_t>(contribution) * tilesPerLayer
										+ localOffset;
									const std::size_t destinationOffset =
										static_cast<std::size_t>(capturedLight
											->contributionLayers[contribution])
										* lightmapLayerArea(map.width, map.height) + mapOffset;
									const vec4_t& value = capturedLight->tiles[fieldOffset];
									const int firstView = capturedLight->index
										? capturedLight->index : 0;
									const int viewCount = capturedLight->index
										? capturedLight->index + 1 : MAXPLAYERS + 1;
									for (int view = firstView; view < viewCount; ++view)
									{
										auto& expected = (capturedLight->playableFloor == DEFAULT_PLAYABLE_FLOOR ? expectedRuntimeLightmaps : expectedExplicitFloorLightmaps)[
											static_cast<std::size_t>(view)][destinationOffset];
										expected.x += value.x;
										expected.y += value.y;
										expected.z += value.z;
										expected.w += value.w;
									}
								}
							}
						}
					}
					bool candidateLightmapsMatchCapturedFields = true;
					for (std::size_t view = 0;
						view < expectedRuntimeLightmaps.size()
						&& candidateLightmapsMatchCapturedFields; ++view)
					{
						if (lightmaps[view].size() != expectedRuntimeLightmaps[view].size())
						{
							candidateLightmapsMatchCapturedFields = false;
						break;
						}
						for (std::size_t tile = 0;
							tile < lightmaps[view].size(); ++tile)
						{
							const vec4_t& actual = lightmaps[view][tile];
							const vec4_t& expected = expectedRuntimeLightmaps[view][tile];
							if (std::memcmp(&actual.x, &expected.x, sizeof(float)) != 0
								|| std::memcmp(&actual.y, &expected.y, sizeof(float)) != 0
								|| std::memcmp(&actual.z, &expected.z, sizeof(float)) != 0
								|| std::memcmp(&actual.w, &expected.w, sizeof(float)) != 0)
							{
								std::cerr << "candidate raw Lightmap first mismatch at view "
									<< view << ", value " << tile << '\n';
								candidateLightmapsMatchCapturedFields = false;
								break;
							}
						}
					}
					for (std::size_t view = 0;
						view < expectedExplicitFloorLightmaps.size()
						&& candidateLightmapsMatchCapturedFields; ++view)
					{
						const auto& actualFloorLightmap = lightmapForPlayableFloor(
							static_cast<int>(view), 1, map.width, map.height);
						const auto& expectedFloorLightmap =
							expectedExplicitFloorLightmaps[view];
						if (actualFloorLightmap.size() != expectedFloorLightmap.size())
						{
							candidateLightmapsMatchCapturedFields = false;
							break;
						}
						for (std::size_t tile = 0;
							tile < actualFloorLightmap.size(); ++tile)
						{
							const vec4_t& actual = actualFloorLightmap[tile];
							const vec4_t& expected = expectedFloorLightmap[tile];
							if (std::memcmp(&actual.x, &expected.x, sizeof(float)) != 0
								|| std::memcmp(&actual.y, &expected.y, sizeof(float)) != 0
								|| std::memcmp(&actual.z, &expected.z, sizeof(float)) != 0
								|| std::memcmp(&actual.w, &expected.w, sizeof(float)) != 0)
							{
								std::cerr << "candidate raw Lightmap first mismatch at explicit floor 1, view "
									<< view << ", value " << tile << '\n';
								candidateLightmapsMatchCapturedFields = false;
								break;
							}
						}
					}
					EXPECT(candidateLightmapsMatchCapturedFields);
                    EXPECT(activatedCallbackLight
                        && activatedCallbackLight->tiles[callbackLightTargetOffset].x == 0.f
                        && activatedCallbackLight->tiles[callbackLightTargetOffset].y == 0.f
                        && activatedCallbackLight->tiles[callbackLightTargetOffset].z == 0.f
                        && activatedCallbackLight->tiles[callbackLightTargetOffset].w == 0.f);
                    EXPECT(activatedCallbackLightNode
                        && activatedCallbackLightNode->list == &light_l
                        && activatedCallbackLightNode->element == activatedCallbackLight);
                    // Ambient initialization must not overwrite the default-floor
                    // runtime Light just reconstructed for this candidate.
                    const auto& activatedDefaultFloorLightmap =
                        lightmapForPlayableFloor(0, DEFAULT_PLAYABLE_FLOOR,
                            map.width, map.height);
                    bool foundCandidateAmbientBaseline = false;
                    bool foundCandidateRuntimeLightContribution = false;
                    for (const vec4_t& sample : activatedDefaultFloorLightmap)
                    {
                        if (sample.x == 17.f && sample.y == 29.f
                            && sample.z == 41.f)
                        {
                            foundCandidateAmbientBaseline = true;
                        }
                        if (sample.x > 17.f || sample.y > 29.f
                            || sample.z > 41.f)
                        {
                            foundCandidateRuntimeLightContribution = true;
                        }
                    }
                    EXPECT(foundCandidateAmbientBaseline);
                    EXPECT(foundCandidateRuntimeLightContribution);
                    // Candidate visual state starts empty. Its active list must
                    // contain exactly the two reconstructed DTOs, not source-map
                    // lights or duplicates from an earlier activation.
                    EXPECT(activeCandidateLightListIsExact());
					EXPECT(light_l.first
						&& light_l.first->element == activatedCallbackLight);
					EXPECT(light_l.first && light_l.first->next
						&& light_l.first->next->element == activatedPlayerLight);
                    EXPECT(sourceRuntimeLight && sourceRuntimeLight->node
                        && sourceRuntimeLight->node->list != &light_l);
                    EXPECT(sourceCallbackLight && sourceCallbackLight->node
                        && sourceCallbackLight->node->list != &light_l);
                    EXPECT(activationState.activeIdentity()
                        && activationState.activeIdentity()->instanceId
                            == "phase3e_fixture");
                    EXPECT(channeledSpells[0].size == 0);
                    EXPECT(displacedChanneledSpellNode
                        && displacedChanneledSpellNode->list
                        && displacedChanneledSpellNode->list != &channeledSpells[0]
                        && displacedChanneledSpellNode->list->size == 1
                        && displacedChanneledSpellNode->list->first
                            == displacedChanneledSpellNode
                        && displacedChanneledSpell.spell
                        && displacedChanneledSpell.spell->sustain_node
                            == displacedChanneledSpellNode);
                    EXPECT(players[0] == activationState.stagedCandidate(
                        *activationStagedMap)->productionPlayer());
                    EXPECT(stats[0] == activationState.stagedCandidate(
                        *activationStagedMap)->productionStat());
                    EXPECT(activationState.find(activationKey)
                        && activationState.find(activationKey)->loadedMap == &map);
                    EXPECT(activationState.activeInstance()
                        && activationState.activeInstance()->loadedMap == &map);
                    EXPECT(pathMapGrounded != originalGroundedPathMap);
                    EXPECT(pathMapFlying != originalFlyingPathMap);
                    EXPECT(menucam.vismap != nullptr);
                    for (int slot = 0; slot < MAXPLAYERS; ++slot)
                    {
                        EXPECT(cameras[slot].vismap != nullptr);
                        EXPECT(cameras[slot].vismap
                            != visibilityBeforeActivation[static_cast<std::size_t>(slot + 1)]);
                    }
                    const auto candidateRngAtDeactivation = productionRngSnapshot();
                    Player* const activatedCandidatePlayer = players[0];
                    Stat* const activatedCandidateStats = stats[0];
                    EXPECT(activatedCandidatePlayer != nullptr);
                    EXPECT(activatedCandidateStats != nullptr);
                    if (activatedCandidatePlayer && activatedCandidateStats
                        && activeEntity && activationPlayerEntity)
                    {
                        Entity* const candidateEntityBeforeRejectedReturn =
                            activatedCandidatePlayer->entity;
                        const Sint32* const candidateTilesBeforeRejectedReturn =
                            map.tiles;
                        list_t* const candidateEntitiesBeforeRejectedReturn =
                            map.entities;
                        int* const candidateGroundedBeforeRejectedReturn =
                            pathMapGrounded;
                        int* const candidateFlyingBeforeRejectedReturn =
                            pathMapFlying;
                        // A Player object remains globally published while its
                        // candidate world is active. A stale pointer into the
                        // displaced source graph must not survive return of the
                        // candidate payload to detached storage.
                        activatedCandidatePlayer->entity = activeEntity;
                        EXPECT(!activationState.activate(activationSourceKey));
                        EXPECT(activationState.activeIdentity()
                            && activationState.activeIdentity()->key() == activationKey);
                        EXPECT(activationState.activeInstance()
                            && activationState.activeInstance()->loadedMap == &map);
                        EXPECT(map.tiles == candidateTilesBeforeRejectedReturn);
                        EXPECT(map.entities == candidateEntitiesBeforeRejectedReturn);
                        EXPECT(pathMapGrounded == candidateGroundedBeforeRejectedReturn);
                        EXPECT(pathMapFlying == candidateFlyingBeforeRejectedReturn);
                        EXPECT(players[0] == activatedCandidatePlayer);
                        EXPECT(stats[0] == activatedCandidateStats);
                        activatedCandidatePlayer->entity =
                            candidateEntityBeforeRejectedReturn;
                    }
                    EXPECT(activationState.activate(activationSourceKey));
                    EXPECT(activationPlayerEntity->light == activatedPlayerLight);
                    EXPECT(activatedPlayerLightNode
                        && activatedPlayerLightNode->list != &light_l);
                    EXPECT(activationCallbackEntity->light == activatedCallbackLight);
                    EXPECT(activatedCallbackLightNode
                        && activatedCallbackLightNode->list != &light_l);
                    EXPECT(sourceEntity->light == sourceRuntimeLight);
                    EXPECT(sourceRuntimeLight && sourceRuntimeLight->node
                        && sourceRuntimeLight->node->list == &light_l);
                    EXPECT(runtimeIdentityEntity->light == sourceCallbackLight);
                    EXPECT(sourceCallbackLight && sourceCallbackLight->node
                        && sourceCallbackLight->node->list == &light_l);
                    EXPECT(light_l.size == priorLightListSize
                        + (sourceRuntimeLight ? 1U : 0U)
                        + (sourceCallbackLight ? 1U : 0U));
                    activationState.setActivationFailurePointForTesting(
                        WorldState::ActivationFailurePoint::AfterRetainedVisibilityTransferred);
                    EXPECT(!activationState.activate(activationKey));
                    EXPECT(activationState.activeIdentity()
                        && activationState.activeIdentity()->key()
                            == activationSourceKey);
                    EXPECT(activationState.activeInstance()
                        && activationState.activeInstance()->loadedMap == &map);
                    EXPECT(map.tiles == originalGlobalTiles);
                    EXPECT(map.entities == originalGlobalEntities);
                    EXPECT(std::equal(std::begin(players), std::end(players),
                        playersBeforeActivation.begin()));
                    EXPECT(std::equal(std::begin(stats), std::end(stats),
                        statsBeforeActivation.begin()));
                    EXPECT(menucam.vismap == visibilityBeforeActivation[0]);
                    for (int slot = 0; slot < MAXPLAYERS; ++slot)
                    {
                        EXPECT(cameras[slot].vismap
                            == visibilityBeforeActivation[static_cast<std::size_t>(slot + 1)]);
                    }
                    EXPECT(activationPlayerEntity->light == activatedPlayerLight);
                    EXPECT(activatedPlayerLightNode
                        && activatedPlayerLightNode->list != &light_l);
                    EXPECT(activationCallbackEntity->light == activatedCallbackLight);
                    EXPECT(activatedCallbackLightNode
                        && activatedCallbackLightNode->list != &light_l);
                    EXPECT(activationState.activate(activationKey));
                    EXPECT(activationPlayerEntity->light == activatedPlayerLight);
                    EXPECT(activatedPlayerLightNode
                        && activatedPlayerLightNode->list == &light_l);
                    EXPECT(activationCallbackEntity->light == activatedCallbackLight);
                    EXPECT(activatedCallbackLightNode
                        && activatedCallbackLightNode->list == &light_l);
                    EXPECT(activeCandidateLightListIsExact());
                    EXPECT(activationState.activate(activationSourceKey));
                    EXPECT(activationPlayerEntity->light == activatedPlayerLight);
                    EXPECT(activatedPlayerLightNode
                        && activatedPlayerLightNode->list != &light_l);
                    EXPECT(sourceRuntimeLight && sourceRuntimeLight->node
                        && sourceRuntimeLight->node->list == &light_l);
                    EXPECT(runtimeIdentityEntity->light == sourceCallbackLight);
                    EXPECT(sourceCallbackLight && sourceCallbackLight->node
                        && sourceCallbackLight->node->list == &light_l);
                    EXPECT(light_l.size == priorLightListSize
                        + (sourceRuntimeLight ? 1U : 0U)
                        + (sourceCallbackLight ? 1U : 0U));
                    EXPECT(channeledSpells[0].size == 1);
                    EXPECT(displacedChanneledSpellNode
                        && displacedChanneledSpellNode->list == &channeledSpells[0]
                        && channeledSpells[0].first == displacedChanneledSpellNode);
                    EXPECT(activationState.activeIdentity()
                        && activationState.activeIdentity()->key()
                            == activationSourceKey);
                    EXPECT(activationState.find(activationKey)
                        && activationState.find(activationKey)->loadedMap
                            == activationStagedMap);
                    EXPECT(pathMapGrounded != nullptr);
                    EXPECT(pathMapFlying != nullptr);
                    if (originalGroundedPathMap && originalFlyingPathMap)
                    {
                        EXPECT(pathMapGrounded == originalGroundedPathMap);
                        EXPECT(pathMapFlying == originalFlyingPathMap);
                        EXPECT(pathMapZone == originalPathMapZone);
                    }
                    int* const sourceGroundedPathMapAfterDeactivation = pathMapGrounded;
                    int* const sourceFlyingPathMapAfterDeactivation = pathMapFlying;
                    const int sourcePathMapZoneAfterDeactivation = pathMapZone;
                    EXPECT(std::equal(std::begin(players), std::end(players),
                        playersBeforeActivation.begin()));
                    EXPECT(std::equal(std::begin(stats), std::end(stats),
                        statsBeforeActivation.begin()));
                    EXPECT(menucam.vismap == visibilityBeforeActivation[0]);
                    for (int slot = 0; slot < MAXPLAYERS; ++slot)
                    {
                        EXPECT(cameras[slot].vismap
                            == visibilityBeforeActivation[static_cast<std::size_t>(slot + 1)]);
                    }
                    EXPECT(rngStatesEqual(productionRngSnapshot(), rngBeforeActivation));
                    EXPECT(activationState.find(activationKey)
                        && activationState.find(activationKey)->runtimeRngStreamsReady
                        && rngStatesEqual(
                            activationState.find(activationKey)->runtimeRngStreams,
                            candidateRngAtDeactivation));
                    EXPECT(players[0] == activePlayerZero
                        && players[0]->entity == activeEntity);
                    activationStorage.reset();
                    EXPECT(activationState.clear());
                    EXPECT(light_l.size == priorLightListSize
                        + (sourceRuntimeLight ? 1U : 0U)
                        + (sourceCallbackLight ? 1U : 0U));
                    EXPECT(sourceEntity->light == sourceRuntimeLight);
                    EXPECT(sourceRuntimeLight && sourceRuntimeLight->node
                        && sourceRuntimeLight->node->list == &light_l);
                    EXPECT(runtimeIdentityEntity->light == sourceCallbackLight);
                    EXPECT(sourceCallbackLight && sourceCallbackLight->node
                        && sourceCallbackLight->node->list == &light_l);
                    runtimeIdentityEntity->removeLightField();
                    EXPECT(runtimeIdentityEntity->light == nullptr);
                    sourceCallbackLight = nullptr;
                    std::copy(callbackLightPreviousSkills.begin(),
                        callbackLightPreviousSkills.end(),
                        std::begin(runtimeIdentityEntity->skill));
                    runtimeIdentityEntity->behavior = callbackLightPreviousBehavior;
                    runtimeIdentityEntity->playableFloor = callbackLightPreviousFloor;
                    EXPECT(sourceTileIndex->updateEntity(*runtimeIdentityEntity) != nullptr);
                    EXPECT(light_l.size == priorLightListSize
                        + (sourceRuntimeLight ? 1U : 0U));
                    EXPECT(channeledSpells[0].size == 1);
                    EXPECT(displacedChanneledSpellNode
                        && displacedChanneledSpellNode->list
                            == &channeledSpells[0]);
                    displacedChanneledSpell.remove();
                    EXPECT(pathMapGrounded == sourceGroundedPathMapAfterDeactivation);
                    EXPECT(pathMapFlying == sourceFlyingPathMapAfterDeactivation);
                    EXPECT(pathMapZone == sourcePathMapZoneAfterDeactivation);
                    EXPECT(menucam.vismap == visibilityBeforeActivation[0]);
                    for (int slot = 0; slot < MAXPLAYERS; ++slot)
                    {
                        EXPECT(cameras[slot].vismap
                            == visibilityBeforeActivation[static_cast<std::size_t>(slot + 1)]);
                    }
                    EXPECT(rngStatesEqual(productionRngSnapshot(), rngBeforeActivation));
                    EXPECT(players[0] == activePlayerZero
                        && players[0]->entity == activeEntity);
                    TileEntityList.emptyGridEntities();
                    sourceTileIndex->emptyGridEntities();
                    for (node_t* node = map.entities->first; node; node = node->next)
                    {
                        Entity* entity = static_cast<Entity*>(node->element);
                        if (entity)
                        {
                            entity->myTileListNode = nullptr;
                            EXPECT(sourceTileIndex->addEntity(*entity));
                        }
                        else
                        {
                            EXPECT(false);
                        }
                    }
                    EXPECT(&map == originalGlobalMapAddress);
                    EXPECT(map.tiles == originalGlobalTiles);
                    EXPECT(map.entities == originalGlobalEntities);
                    EXPECT(map.width == originalGlobalWidth);
                    EXPECT(std::equal(std::begin(players), std::end(players),
                        playersBeforeActivation.begin()));
					EXPECT(std::equal(std::begin(stats), std::end(stats),
						statsBeforeActivation.begin()));

					// Capture an actual production trap callback and its native skills
					// into a second graph. Move it to an otherwise unoccupied tile so
					// its post-activation pressure scan has a deterministic no-trigger
					// result while still exercising the published TileEntityList.
					const auto oldTrapBehavior = runtimeIdentityEntity->behavior;
					const Sint32 oldTrapPower = runtimeIdentityEntity->skill[0];
					const Sint32 oldTrapSkipScan = runtimeIdentityEntity->skill[1];
					const real_t oldTrapX = runtimeIdentityEntity->x;
					const real_t oldTrapY = runtimeIdentityEntity->y;
					runtimeIdentityEntity->behavior = &actTrapPermanent;
					runtimeIdentityEntity->skill[0] = 0;
					runtimeIdentityEntity->skill[1] = 0;
					runtimeIdentityEntity->x = 0.5;
					runtimeIdentityEntity->y = 56.5;
					EXPECT(sourceTileIndex->updateEntity(*runtimeIdentityEntity) != nullptr);
					AutomatiaRuntimeGraph::Json trapGraph;
					EXPECT(AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
						map, "player-stat-fixture.lmp#phase3e_fixture",
						sourceStat->inventory, sourceEntity->getUID(), entity_uids,
						itemuids, trapGraph, error));
					EXPECT(trapGraph["entities"][1]["behavior"] == "permanent_trap");
					runtimeIdentityEntity->behavior = oldTrapBehavior;
					runtimeIdentityEntity->skill[0] = oldTrapPower;
					runtimeIdentityEntity->skill[1] = oldTrapSkipScan;
					runtimeIdentityEntity->x = oldTrapX;
					runtimeIdentityEntity->y = oldTrapY;
					EXPECT(sourceTileIndex->updateEntity(*runtimeIdentityEntity) != nullptr);

					// Exercise the same owner-to-WorldState handoff used by native
					// Bug Capsule finish, including the same-key bootstrap collision.
					using AutomatiaDetachedWorld::CandidateMap;
					using AutomatiaDetachedWorld::CandidateRuntimeOwner;
					const std::string handoffKey =
						"player-stat-fixture.lmp#phase3e_fixture";
					WorldState handoffState;
					EXPECT(handoffState.bindMap(
						map, "player-stat-fixture.lmp", "phase3e_fixture"));
					const std::string bootstrapKey = handoffState.activeIdentity()
						? handoffState.activeIdentity()->key() : std::string{};
					Player* const bootstrapPlayer = players[0];
					Stat* const bootstrapStats = stats[0];
					const Sint32* const bootstrapTiles = map.tiles;
					const auto makeHandoffOwner = [&](CandidateRuntimeOwner& owner) {
						auto restored = std::make_unique<CandidateMap>(
							handoffKey, 1, 1);
							if (!restored->restoreRuntimeGraph(
								trapGraph, fullState, handoffKey, error))
						{
							return false;
						}
						return CandidateRuntimeOwner::adopt(restored, owner, error);
					};

					CandidateRuntimeOwner startupFailureOwner;
					EXPECT(makeHandoffOwner(startupFailureOwner));
					if (startupFailureOwner)
					{
						map_t& startupFailureMap = const_cast<map_t&>(
							*startupFailureOwner.map());
						Entity* displacedEntity = nullptr;
						for (node_t* node = startupFailureMap.entities->first;
							node; node = node->next)
						{
							Entity* const entity = static_cast<Entity*>(node->element);
							if (entity && entity != startupFailureOwner.player()->entity)
							{
								displacedEntity = entity;
								break;
							}
						}
						if (displacedEntity)
						{
							displacedEntity->x = static_cast<real_t>(6000);
						}
						else
						{
							EXPECT(false);
						}
						const std::size_t beforeStartupFailure =
							handoffState.instanceCount();
						EXPECT(!activateCandidateRuntime(handoffState,
							startupFailureOwner, activationIdentity, map, error));
						EXPECT(!error.empty());
						EXPECT(handoffState.activeIdentity()
							&& handoffState.activeIdentity()->key() == bootstrapKey);
							EXPECT(handoffState.instanceCount() == beforeStartupFailure);
							EXPECT(static_cast<bool>(startupFailureOwner));
							EXPECT(startupFailureOwner.validate(error));
							EXPECT(startupFailureOwner.player()
								&& startupFailureOwner.player()->usesDetachedCandidateCamera());
							EXPECT(map.tiles == bootstrapTiles);
							EXPECT(players[0] == bootstrapPlayer && stats[0] == bootstrapStats);
					}

					CandidateRuntimeOwner publicationFailureOwner;
					EXPECT(makeHandoffOwner(publicationFailureOwner));
					handoffState.setActivationFailurePointForTesting(
						WorldState::ActivationFailurePoint::AfterCandidateServicesPublished);
					EXPECT(!activateCandidateRuntime(handoffState,
						publicationFailureOwner, activationIdentity, map, error));
					EXPECT(!error.empty());
					EXPECT(handoffState.activeIdentity()
						&& handoffState.activeIdentity()->key() == bootstrapKey);
					EXPECT(handoffState.activeInstance()
						&& handoffState.activeInstance()->loadedMap == &map);
						EXPECT(map.tiles == bootstrapTiles);
						EXPECT(players[0] == bootstrapPlayer && stats[0] == bootstrapStats);
						EXPECT(handoffState.find(handoffKey) != nullptr);
					EXPECT(!handoffState.ownsStagedCandidate(map));

					CandidateRuntimeOwner retryOwner;
					EXPECT(makeHandoffOwner(retryOwner));
					const Player* const expectedHandoffPlayer = retryOwner.player();
					const Stat* const expectedHandoffStats = retryOwner.stats();
					Entity* const expectedHandoffEntity = retryOwner.player()->entity;
					const std::uint32_t expectedHandoffNextEntityUid =
						retryOwner.get()->nextEntityUid();
						int* bootstrapGroundedPathMap = pathMapGrounded;
						int* bootstrapFlyingPathMap = pathMapFlying;
						const int bootstrapPathMapZone = pathMapZone;
						EXPECT(expectedHandoffNextEntityUid > 0);
						EXPECT(expectedHandoffPlayer->usesDetachedCandidateCamera());
						EXPECT(&expectedHandoffPlayer->camera() != &cameras[0]);
						EXPECT(activateCandidateRuntime(
							handoffState, retryOwner, activationIdentity, map, error));
						EXPECT(!retryOwner);
						EXPECT(pathMapGrounded != bootstrapGroundedPathMap);
						EXPECT(pathMapFlying != bootstrapFlyingPathMap);
						EXPECT(pathMapZone >= 1);
						const int activatedCandidatePathMapZone = pathMapZone;
						EXPECT(entity_uids == expectedHandoffNextEntityUid);
					EXPECT(handoffState.activeInstance()
						&& handoffState.activeInstance()->nextEntityUid
							== expectedHandoffNextEntityUid);
					EXPECT(handoffState.activeIdentity()
						&& handoffState.activeIdentity()->key() == handoffKey);
						EXPECT(handoffState.find(handoffKey)
							&& handoffState.find(handoffKey)->loadedMap == &map);
						EXPECT(handoffState.find(handoffKey)
							&& handoffState.find(handoffKey)->playersPresent.size() == 1
							&& handoffState.find(handoffKey)->playersPresent.count(0) == 1
							&& handoffState.find(handoffKey)->simulationActive);
							EXPECT(players[0] == expectedHandoffPlayer);
						EXPECT(stats[0] == expectedHandoffStats);
						EXPECT(expectedHandoffPlayer->usesActiveCandidateCamera());
						EXPECT(&expectedHandoffPlayer->camera() == &cameras[0]);
						EXPECT(expectedHandoffPlayer->camera().vismap == cameras[0].vismap);
						EXPECT(cameras[0].vismap != nullptr);
						EXPECT(players[0] && players[0]->entity
						&& players[0]->entity->myTileListNode
							&& players[0]->entity->myTileListNode->element == players[0]->entity);
						auto activeTrapNode = map.entities_map.find(
							static_cast<Sint32>(runtimeIdentityEntity->getUID()));
						EXPECT(activeTrapNode != map.entities_map.end());
						Entity* const activeTrap = activeTrapNode != map.entities_map.end()
							? static_cast<Entity*>(activeTrapNode->second->element) : nullptr;
						EXPECT(activeTrap != nullptr
							&& activeTrap->behavior == &actTrapPermanent);
						if (activeTrap && activeTrap->behavior == &actTrapPermanent)
						{
							const int trapTileX = static_cast<int>(std::floor(activeTrap->x / 16));
							const int trapTileY = static_cast<int>(std::floor(activeTrap->y / 16));
							list_t* const publishedTrapTile = TileEntityList.getTileList(
								trapTileX, trapTileY, activeTrap->playableFloor);
							EXPECT(publishedTrapTile != nullptr);
							EXPECT(activeTrap->myTileListNode != nullptr
								&& activeTrap->myTileListNode->list == publishedTrapTile);
							const Uint32 priorServerFlags = svFlags;
							svFlags &= ~SV_FLAG_CHEATS;
							actTrapPermanent(activeTrap);
							svFlags = priorServerFlags;
							EXPECT(activeTrap->flags[PASSABLE]);
							EXPECT(activeTrap->flags[INVISIBLE]);
							EXPECT(activeTrap->skill[0] == 0);
						}
		const std::string displacedBootstrapKey =
			"player-stat-fixture.lmp#automatia_restore_0";
		auto expectBootstrapPathOwnership = [&]()
		{
			const MapInstance* const returnedBootstrap =
				handoffState.find(displacedBootstrapKey);
			EXPECT(returnedBootstrap != nullptr);
			if (!returnedBootstrap)
			{
				return;
			}
			EXPECT(pathMapGrounded == returnedBootstrap->groundedPathMap);
			EXPECT(pathMapFlying == returnedBootstrap->flyingPathMap);
			bootstrapGroundedPathMap = returnedBootstrap->groundedPathMap;
			bootstrapFlyingPathMap = returnedBootstrap->flyingPathMap;
		};
			EXPECT(handoffState.activate(displacedBootstrapKey));
			expectBootstrapPathOwnership();
						EXPECT(pathMapZone == bootstrapPathMapZone);
						EXPECT(handoffState.find(handoffKey)
							&& handoffState.find(handoffKey)->playersPresent.empty()
							&& !handoffState.find(handoffKey)->simulationActive);
						EXPECT(players[0] == bootstrapPlayer && stats[0] == bootstrapStats);
						EXPECT(expectedHandoffPlayer->usesDetachedCandidateCamera());
						EXPECT(&expectedHandoffPlayer->camera() != &cameras[0]);
						EXPECT(expectedHandoffPlayer->entity == expectedHandoffEntity);
					EXPECT(expectedHandoffEntity->myTileListNode == nullptr);
						EXPECT(handoffState.activate(handoffKey));
						EXPECT(pathMapGrounded != bootstrapGroundedPathMap);
						EXPECT(pathMapFlying != bootstrapFlyingPathMap);
						EXPECT(pathMapZone == activatedCandidatePathMapZone);
						EXPECT(handoffState.find(handoffKey)
							&& handoffState.find(handoffKey)->playersPresent.size() == 1
							&& handoffState.find(handoffKey)->playersPresent.count(0) == 1
							&& handoffState.find(handoffKey)->simulationActive);
						EXPECT(players[0] == expectedHandoffPlayer);
						EXPECT(expectedHandoffPlayer->usesActiveCandidateCamera());
						EXPECT(&expectedHandoffPlayer->camera() == &cameras[0]);
						EXPECT(expectedHandoffEntity->myTileListNode != nullptr);
			EXPECT(handoffState.activate(displacedBootstrapKey));
			expectBootstrapPathOwnership();
						EXPECT(pathMapZone == bootstrapPathMapZone);
						EXPECT(handoffState.find(handoffKey)
							&& handoffState.find(handoffKey)->playersPresent.empty()
							&& !handoffState.find(handoffKey)->simulationActive);
						EXPECT(players[0] == bootstrapPlayer && stats[0] == bootstrapStats);
						EXPECT(expectedHandoffPlayer->usesDetachedCandidateCamera());
						EXPECT(expectedHandoffPlayer->entity == expectedHandoffEntity);
					EXPECT(expectedHandoffEntity->myTileListNode == nullptr);
					EXPECT(handoffState.clear());
					EXPECT(players[0] == bootstrapPlayer && stats[0] == bootstrapStats);
					EXPECT(map.tiles == bootstrapTiles);
					sourceTileIndex->emptyGridEntities();
					for (node_t* node = map.entities->first; node; node = node->next)
					{
						Entity* const entity = static_cast<Entity*>(node->element);
						if (entity)
						{
							entity->myTileListNode = nullptr;
							EXPECT(sourceTileIndex->addEntity(*entity) != nullptr);
						}
					}
					headless = previousHeadless;
                }
            EXPECT(candidate.map().ambience.enabled);
            EXPECT(!candidate.map().ambience.loop);
            EXPECT(candidate.map().ambience.volume == 63);
            EXPECT(candidate.map().ambience.fadeInMilliseconds == 125);
            EXPECT(candidate.map().ambience.fadeOutMilliseconds == 275);
            EXPECT(std::string(candidate.map().ambience.resource)
                == "ambience/phase3e-fixture.ogg");
            EXPECT(candidate.map().ambientLight.enabled);
            EXPECT(candidate.map().ambientLight.red == 17);
            EXPECT(candidate.map().ambientLight.green == 29);
            EXPECT(candidate.map().ambientLight.blue == 41);
            EXPECT(candidate.map().liquidSfxPlayedTiles.size() == 1);
            EXPECT(candidate.map().liquidSfxPlayedTiles.count(1002) == 1);
            for (node_t* node = candidate.entities().first; node; node = node->next)
            {
                auto* entity = static_cast<Entity*>(node->element);
                EXPECT(entity && candidateTileIndex->addEntity(*entity) != nullptr);
            }
            EXPECT(candidate.creatures().size == 2);
            EXPECT(candidate.map().worldUI && candidate.map().worldUI->size == 1);
            EXPECT(candidate.entities().first
                && static_cast<Entity*>(candidate.entities().first->element)->getUID()
                    == sourceEntity->getUID());
            std::unordered_set<Uint32> restoredCreatureUids;
            for (node_t* creatureNode = candidate.creatures().first;
                creatureNode; creatureNode = creatureNode->next)
            {
                auto* creature = static_cast<Entity*>(creatureNode->element);
                EXPECT(creatureNode->list == candidate.map().creatures);
                EXPECT(creature && creature->myCreatureListNode == creatureNode);
                if (creature)
                    restoredCreatureUids.insert(creature->getUID());
            }
            EXPECT(restoredCreatureUids.size() == 2);
            EXPECT(restoredCreatureUids.count(sourceEntity->getUID()) == 1);
            EXPECT(restoredCreatureUids.count(runtimeIdentityEntity->getUID()) == 1);
            EXPECT(candidate.productionPlayer() != nullptr);
            EXPECT(candidate.productionStat() != nullptr);
            EXPECT(candidate.productionPlayer()->entity != nullptr);
            EXPECT(candidate.productionPlayer()->entity->getUID()
                == sourceEntity->getUID());
            EXPECT(candidate.productionPlayer()->entity->behavior == &actPlayer);
            const auto restoredRuntimeNode = candidate.map().entities_map.find(
                static_cast<Sint32>(runtimeIdentityEntity->getUID()));
            EXPECT(restoredRuntimeNode != candidate.map().entities_map.end());
            Entity* restoredRuntimeEntity = restoredRuntimeNode == candidate.map().entities_map.end()
                ? nullptr : static_cast<Entity*>(restoredRuntimeNode->second->element);
            EXPECT(restoredRuntimeEntity != nullptr);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->myWorldUIListNode != nullptr);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->myWorldUIListNode->list
                == candidate.map().worldUI);
            EXPECT(candidate.map().worldUI->first
                && candidate.map().worldUI->first->element == restoredRuntimeEntity);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->persistentID == 0);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->behavior == &actFlame);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->entity_rng != nullptr);
            if (restoredRuntimeEntity && restoredRuntimeEntity->entity_rng)
            {
                const auto sourceState = runtimeIdentityRng.snapshot();
                const auto restoredState = restoredRuntimeEntity->entity_rng->snapshot();
                EXPECT(restoredState.seeded == sourceState.seeded);
                EXPECT(restoredState.seed_size == sourceState.seed_size);
                EXPECT(restoredState.i1 == sourceState.i1);
                EXPECT(restoredState.i2 == sourceState.i2);
                EXPECT(restoredState.seed == sourceState.seed);
                EXPECT(restoredState.buffer == sourceState.buffer);
                EXPECT(restoredState.bytes_read == sourceState.bytes_read);
                BaronyRNG sourceNext = runtimeIdentityRng;
                BaronyRNG restoredNext = *restoredRuntimeEntity->entity_rng;
                std::array<std::uint8_t, 64> sourceBytes{};
                std::array<std::uint8_t, 64> restoredBytes{};
                sourceNext.getBytes(sourceBytes.data(), sourceBytes.size());
                restoredNext.getBytes(restoredBytes.data(), restoredBytes.size());
                EXPECT(sourceBytes == restoredBytes);
            }
            EXPECT(candidate.productionPlayer()->entity->playableFloor == 1);
            EXPECT(candidate.map().playableFloors.hasFloor(1));
            EXPECT(candidate.map().roomGroups.count == 1);
            EXPECT(candidate.map().roomGroups.entries[0].id == 1);
            EXPECT(std::string(candidate.map().roomGroups.entries[0].name)
                == "Phase3E fixture");
            EXPECT(candidate.map().proceduralRoom.enabled == 1);
            EXPECT(candidate.map().proceduralRoom.category
                == PROCEDURAL_ROOM_CATEGORY_CUSTOM);
            EXPECT(candidate.map().proceduralRoom.weight == 77);
            EXPECT(std::string(candidate.map().proceduralRoom.levelset) == "vanilla");
            EXPECT(std::string(candidate.map().proceduralRoom.customCategory)
                == "fixture");
            const PlayableFloorData* restoredFloor =
                candidate.map().playableFloors.find(1);
            EXPECT(restoredFloor != nullptr);
            if (restoredFloor)
            {
                EXPECT(restoredFloor->tiles == expectedFirstFloorTiles);
                EXPECT(restoredFloor->tiles[5] == 32);
                EXPECT(restoredFloor->tileAttributes.at(5)
                    == map_t::TILE_ATTRIBUTE_SLIPPERY);
            }
            const PlayableFloorData* restoredSecondFloor =
                candidate.map().playableFloors.find(2);
            EXPECT(restoredSecondFloor != nullptr);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->playableFloor == 2);
            EXPECT(candidate.map().playableFloors.hasFloor(2));
            EXPECT(restoredSecondFloor
                && restoredSecondFloor->tiles == expectedSecondFloorTiles);
            EXPECT(restoredSecondFloor
                && restoredSecondFloor->tileAttributes.size() == 1
                && restoredSecondFloor->tileAttributes.at(9)
                    == map_t::TILE_ATTRIBUTE_SLOW);
            if (restoredRuntimeEntity)
            {
                restoredRuntimeEntity->playableFloor = 7;
                EXPECT(!candidate.validate(error));
                EXPECT(error.find("floor not owned by its map") != std::string::npos);
                restoredRuntimeEntity->playableFloor = 2;
                EXPECT(candidate.validate(error));
            }
            EXPECT(candidate.productionPlayer()->entity->getStats()
                == candidate.productionStat());
            EXPECT(candidate.productionPlayer()->entity->getStats()
                != activeStatZero);
            EXPECT(candidate.productionPlayer()->usesDetachedCandidateCamera());
            EXPECT(players[0] == activePlayerZero);
            EXPECT(stats[0] == activeStatZero);
            EXPECT(players[0]->entity == activeEntity);
            EXPECT(map.entities_map.size() == sourceRegistrySize);
            EXPECT(entity_uids == sourceEntityAllocator);
            EXPECT(itemuids == sourceItemAllocator);

            AutomatiaEvidence::PlayerState reconstructedPlayerState;
            if (!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                *candidate.productionPlayer(), *candidate.productionStat(),
                reconstructedPlayerState, error))
            {
                std::cerr << "reconstructed Player projection failed: " << error << '\n';
                return false;
            }
            EXPECT(reconstructedPlayerState.quickTurnDirection == -1);
            EXPECT(reconstructedPlayerState.quickTurnSpeed == static_cast<real_t>(PI / 12));
            AutomatiaEvidence::Snapshot reconstructedSnapshot;
            reconstructedSnapshot.map = sourceSnapshot.map;
            reconstructedSnapshot.mapInstance = sourceSnapshot.mapInstance;
            reconstructedSnapshot.player = std::move(reconstructedPlayerState);
            for (node_t* node = candidate.entities().first; node; node = node->next)
            {
                reconstructedSnapshot.entities.push_back(captureEntityState(
                    *static_cast<const Entity*>(node->element)));
            }
            reconstructedSnapshot.mapFeatures = sourceSnapshot.mapFeatures;
            reconstructedSnapshot.playableZFeatures = sourceSnapshot.playableZFeatures;
            const auto reconstructedHashes =
                AutomatiaEvidence::hashSnapshot(reconstructedSnapshot);
            const auto sourceHashes = AutomatiaEvidence::hashSnapshot(sourceSnapshot);
            for (const char* category : {"PLAYER", "ENTITIES", "INVENTORY", "PLAYABLE_Z"})
            {
                EXPECT(reconstructedHashes.categories.at(category)
                    == sourceHashes.categories.at(category));
            }

			// Invoke the production normal-player movement sub-update on both the
			// source and detached candidate with the same action-level input. This
			// remains action-level coverage rather than actPlayer()/gameLogic(). Each
			// movement invocation reads its own explicit map geometry, and engine
			// Player/Stat lookups are rebound only for this bounded method call.
            const bool movementPriorPaused = gamePaused;
            bool* const movementPriorSwimmingTiles = swimmingtiles;
            bool* const movementPriorLavaTiles = lavatiles;
            const bool sourcePriorControl = sourcePlayer->bControlEnabled;
            auto* const candidatePlayer = const_cast<Player*>(candidate.productionPlayer());
            const bool candidatePriorControl = candidatePlayer->bControlEnabled;
            Input& movementInput = Input::inputs[0];
            auto& mutableMovementBindings = const_cast<std::remove_const_t<
                std::remove_reference_t<decltype(movementInput.getBindings())>>&>(
                    movementInput.getBindings());
            const auto priorMovementBindings = mutableMovementBindings;
            movementInput.bind("Move Right", "D");
            movementInput.clearSemanticInputs();
            movementInput.setSemanticInput("Move Right", 1.0f, true);
            movementInput.update();
            std::array<bool, 1> fixtureSwimmingTiles{{false}};
            std::array<bool, 1> fixtureLavaTiles{{false}};
            swimmingtiles = fixtureSwimmingTiles.data();
            lavatiles = fixtureLavaTiles.data();
            gamePaused = false;
            sourcePlayer->bControlEnabled = true;
            players[0] = sourcePlayer.get();
            stats[0] = sourceStat.get();
            EXPECT(movementInput.analog("Move Right") == 1.0f);
            sourcePlayer->movement.handlePlayerMovement(false);
            const real_t sourceMovementVelocityX = sourceEntity->vel_x;
            const real_t sourceMovementVelocityY = sourceEntity->vel_y;
            auto* const candidateStat = const_cast<Stat*>(candidate.productionStat());
            candidatePlayer->bControlEnabled = true;
            players[0] = candidatePlayer;
            stats[0] = candidateStat;
			candidatePlayer->movement.handlePlayerMovement(false, candidate.map());
            movementInput.clearSemanticInputs();
            movementInput.update();
            mutableMovementBindings = priorMovementBindings;
            gamePaused = movementPriorPaused;
            swimmingtiles = movementPriorSwimmingTiles;
            lavatiles = movementPriorLavaTiles;
            sourcePlayer->bControlEnabled = sourcePriorControl;
            candidatePlayer->bControlEnabled = candidatePriorControl;
	            players[0] = activePlayerZero;
	            stats[0] = activeStatZero;
	            {
	                Input snapshotInput;
	                snapshotInput.bind("Replay Snapshot A", "D");
	                snapshotInput.bind("Replay Snapshot B", "F");
	                std::vector<Input::replay_action_state_t> originalSnapshot;
	                originalSnapshot.reserve(snapshotInput.getBindings().size());
	                for (const auto& binding : snapshotInput.getBindings())
	                {
	                    originalSnapshot.push_back({binding.first,
	                        binding.second.analog, binding.second.binary,
	                        binding.second.consumed, binding.second.heldTicks});
	                }
	                const bool originalDisabled = snapshotInput.isDisabled();
	                EXPECT(originalSnapshot.size() == 2);
	                if (originalSnapshot.size() == 2)
	                {
	                    auto expectedSnapshot = originalSnapshot;
	                    expectedSnapshot[0].analog = -0.375f;
	                    expectedSnapshot[0].binary = true;
	                    expectedSnapshot[0].consumed = true;
	                    expectedSnapshot[0].heldTicks = 17;
	                    const std::string actionName = expectedSnapshot[0].action;
	                    snapshotInput.setSemanticInput(actionName, 1.0f, true);
	                    std::string snapshotError;
	                    EXPECT(snapshotInput.applyReplaySnapshot(
	                        expectedSnapshot, true, snapshotError));
	                    const Input::binding_t appliedState =
	                        snapshotInput.input(actionName.c_str());
	                    EXPECT(appliedState.analog == -0.375f);
	                    EXPECT(appliedState.binary);
	                    EXPECT(appliedState.consumed);
	                    EXPECT(appliedState.heldTicks == 17);
	                    EXPECT(snapshotInput.isDisabled());

	                    auto incompleteSnapshot = expectedSnapshot;
	                    incompleteSnapshot.pop_back();
	                    EXPECT(!snapshotInput.applyReplaySnapshot(
	                        incompleteSnapshot, false, snapshotError));
	                    auto unknownActionSnapshot = expectedSnapshot;
	                    unknownActionSnapshot[0].action += "_unknown";
	                    EXPECT(!snapshotInput.applyReplaySnapshot(
	                        unknownActionSnapshot, false, snapshotError));
	                    auto duplicateActionSnapshot = expectedSnapshot;
	                    duplicateActionSnapshot[1].action =
	                        duplicateActionSnapshot[0].action;
	                    EXPECT(!snapshotInput.applyReplaySnapshot(
	                        duplicateActionSnapshot, false, snapshotError));
	                    auto invalidAnalogSnapshot = expectedSnapshot;
	                    invalidAnalogSnapshot[0].analog =
	                        std::numeric_limits<float>::quiet_NaN();
	                    EXPECT(!snapshotInput.applyReplaySnapshot(
	                        invalidAnalogSnapshot, false, snapshotError));

	                    const Input::binding_t unchangedState =
	                        snapshotInput.input(actionName.c_str());
	                    EXPECT(unchangedState.analog == -0.375f);
	                    EXPECT(unchangedState.binary);
	                    EXPECT(unchangedState.consumed);
	                    EXPECT(unchangedState.heldTicks == 17);
	                    EXPECT(snapshotInput.isDisabled());
	                    EXPECT(snapshotInput.applyReplaySnapshot(
	                        originalSnapshot, originalDisabled, snapshotError));
	                }
	            }
	            EXPECT(sourceMovementVelocityX != 2.0 || sourceMovementVelocityY != -1.0);
            EXPECT(sourceMovementVelocityY > -0.75);
            EXPECT(candidate.productionPlayer()->entity->vel_x == sourceMovementVelocityX);
            EXPECT(candidate.productionPlayer()->entity->vel_y == sourceMovementVelocityY);

            // Exercise the exact production per-list scheduler against real
            // Entity objects. The Player behavior stays suppressed because
            // actPlayer depends on process-global UI/input state. The second
            // Entity uses the real production actFlame behavior, whose bounded
            // lifetime and velocity updates are deterministic without other
            // world services. Its movement crosses a tile to exercise the
            // scheduler's production index update and node ownership.
            auto* restoredPlayerEntity = candidate.productionPlayer()->entity;
            const auto priorPlayerBehavior = restoredPlayerEntity->behavior;
            const auto priorSourcePlayerBehavior = sourceEntity->behavior;
            const Uint32 playerAgeBefore = restoredPlayerEntity->ticks;
            const Uint32 runtimeAgeBefore = restoredRuntimeEntity
                ? restoredRuntimeEntity->ticks : 0;
            const Uint32 sourcePlayerAgeBefore = sourceEntity->ticks;
            const Uint32 sourceRuntimeAgeBefore = runtimeIdentityEntity->ticks;
            restoredPlayerEntity->behavior = nullptr;
            sourceEntity->behavior = nullptr;
            if (restoredRuntimeEntity)
            {
                // Exercise the scheduler after normalizing this transient per-pass
                // suppression flag on both source and candidate. Its captured
                // non-default value was already checked before this test-only pass.
                restoredRuntimeEntity->ranbehavior = false;
            }
            runtimeIdentityEntity->ranbehavior = false;
            const bool priorPaused = gamePaused;
            gamePaused = false;
            EXPECT(automatiaRunCandidateEntitySimulationPassForTesting(
                &sourceWorldUI, &sourceEntities, sourceTileIndex.get(), &map));
            EXPECT(automatiaRunCandidateEntitySimulationPassForTesting(
                candidate.map().worldUI,
                const_cast<list_t*>(&candidate.entities()), candidateTileIndex.get(),
                const_cast<map_t*>(&candidate.map())));
            gamePaused = priorPaused;
            restoredPlayerEntity->behavior = priorPlayerBehavior;
            sourceEntity->behavior = priorSourcePlayerBehavior;
            EXPECT(restoredPlayerEntity->ticks == playerAgeBefore + 1);
            EXPECT(restoredRuntimeEntity
                && restoredRuntimeEntity->ticks == runtimeAgeBefore + 2);
            EXPECT(sourceEntity->ticks == sourcePlayerAgeBefore + 1);
            EXPECT(runtimeIdentityEntity->ticks == sourceRuntimeAgeBefore + 2);
            EXPECT(tileIndexContains(*sourceTileIndex, *runtimeIdentityEntity));
            EXPECT(restoredRuntimeEntity
                && tileIndexContains(*candidateTileIndex, *restoredRuntimeEntity));
            EXPECT(runtimeIdentityEntity->skill[0] == 28);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->skill[0] == 28);
            EXPECT(runtimeIdentityEntity->x == 18.75);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->x == 18.75);
            EXPECT(runtimeIdentityEntity->y == 7.5);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->y == 7.5);
            EXPECT(runtimeIdentityEntity->z == 1.75);
            EXPECT(restoredRuntimeEntity && restoredRuntimeEntity->z == 1.75);
            AutomatiaEvidence::Snapshot sourceAfterUpdate = sourceSnapshot;
            AutomatiaEvidence::Snapshot candidateAfterUpdate = reconstructedSnapshot;
            EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                *sourcePlayer, *sourceStat, sourceAfterUpdate.player, error));
            EXPECT(AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
                *candidate.productionPlayer(), *candidate.productionStat(),
                candidateAfterUpdate.player, error));
            sourceAfterUpdate.entities.clear();
            candidateAfterUpdate.entities.clear();
            for (node_t* node = sourceEntities.first; node; node = node->next)
            {
                sourceAfterUpdate.entities.push_back(captureEntityState(
                    *static_cast<const Entity*>(node->element)));
            }
            for (node_t* node = candidate.entities().first; node; node = node->next)
            {
                candidateAfterUpdate.entities.push_back(captureEntityState(
                    *static_cast<const Entity*>(node->element)));
            }
            const auto sourceAfterUpdateHashes =
                AutomatiaEvidence::hashSnapshot(sourceAfterUpdate);
            const auto candidateAfterUpdateHashes =
                AutomatiaEvidence::hashSnapshot(candidateAfterUpdate);
            for (const char* category : {"PLAYER", "ENTITIES", "INVENTORY", "PLAYABLE_Z"})
            {
                EXPECT(sourceAfterUpdateHashes.categories.at(category)
                    == candidateAfterUpdateHashes.categories.at(category));
            }
            EXPECT(candidate.productionStat()->HP == sourceStat->HP);
            EXPECT(candidate.productionStat()->MP == sourceStat->MP);
            EXPECT(candidate.productionStat()->MAXHP == sourceStat->MAXHP);
            EXPECT(candidate.productionStat()->OLDHP == sourceStat->OLDHP);
            EXPECT(candidate.productionStat()->MAXMP == sourceStat->MAXMP);
            EXPECT(candidate.productionStat()->EXP == sourceStat->EXP);
            EXPECT(candidate.productionStat()->LVL == sourceStat->LVL);
            EXPECT(candidate.productionStat()->GOLD == sourceStat->GOLD);
            EXPECT(candidate.productionStat()->HUNGER == sourceStat->HUNGER);
            EXPECT(candidate.productionStat()->RANDOM_STR == sourceStat->RANDOM_STR);
            EXPECT(candidate.productionStat()->MISC_FLAGS[1] == sourceStat->MISC_FLAGS[1]);
            EXPECT(candidate.productionStat()->PLAYER_LVL_STAT_BONUS[2]
                == sourceStat->PLAYER_LVL_STAT_BONUS[2]);
            EXPECT(candidate.productionStat()->PLAYER_LVL_STAT_TIMER[4]
                == sourceStat->PLAYER_LVL_STAT_TIMER[4]);
            EXPECT(candidate.productionStat()->getProficiency(PRO_SWORD)
                == sourceStat->getProficiency(PRO_SWORD));
            EXPECT(candidate.productionStat()->EFFECTS_ACCRETION_TIME[EFF_POISONED]
                == sourceStat->EFFECTS_ACCRETION_TIME[EFF_POISONED]);
            EXPECT(candidate.productionStat()->defending == sourceStat->defending);
            EXPECT(candidate.productionStat()->parrying == sourceStat->parrying);
            EXPECT(candidate.productionStat()->attributes == sourceStat->attributes);
            EXPECT(candidate.productionStat()->type == sourceStat->type);
            EXPECT(candidate.productionStat()->sex == sourceStat->sex);
            EXPECT(candidate.productionStat()->stat_appearance
                == sourceStat->stat_appearance);
            EXPECT(std::string(candidate.productionStat()->name)
                == std::string(sourceStat->name));
            EXPECT(candidate.productionPlayer()->player_last_x == sourcePlayer->player_last_x);
            EXPECT(candidate.productionPlayer()->player_last_y == sourcePlayer->player_last_y);
            EXPECT(candidate.productionPlayer()->bControlEnabled
                == sourcePlayer->bControlEnabled);
            EXPECT(candidate.productionPlayer()->shootmode);
            const auto sourceMovementState = sourcePlayer->movement.captureRuntimeState();
            const auto candidateMovementState =
                candidate.productionPlayer()->movement.captureRuntimeState();
            EXPECT(candidateMovementState.quickTurnRotation == sourceMovementState.quickTurnRotation);
            EXPECT(candidateMovementState.quickTurnStartTicks == sourceMovementState.quickTurnStartTicks);
            EXPECT(candidateMovementState.doingQuickTurn == sourceMovementState.doingQuickTurn);
            EXPECT(candidate.productionPlayer()->hotbar.magicHotbarActive);
            EXPECT(candidate.productionPlayer()->hotbar.magicHotbarToggleLatched);
            EXPECT(candidate.productionPlayer()->hotbar.magicHotbarSelectedSlot == 6);
            EXPECT(candidate.productionPlayer()->hotbar.normalHotbarSelectedSlot == 2);
            EXPECT(candidate.productionPlayer()->worldInstance.mapFile
                == sourcePlayer->worldInstance.mapFile);
            EXPECT(candidate.productionPlayer()->worldInstance.instanceId
                == sourcePlayer->worldInstance.instanceId);
            EXPECT(candidate.rngStreamsReady());
            EXPECT(candidate.productionPlayer()->entity->entity_rng != nullptr);
            if (candidate.productionPlayer()->entity->entity_rng)
            {
                const auto sourceEntityState = entityFixtureRng.snapshot();
                const auto candidateEntityState =
                    candidate.productionPlayer()->entity->entity_rng->snapshot();
                EXPECT(candidateEntityState.seeded == sourceEntityState.seeded);
                EXPECT(candidateEntityState.seed_size == sourceEntityState.seed_size);
                EXPECT(candidateEntityState.i1 == sourceEntityState.i1);
                EXPECT(candidateEntityState.i2 == sourceEntityState.i2);
                EXPECT(candidateEntityState.seed == sourceEntityState.seed);
                EXPECT(candidateEntityState.buffer == sourceEntityState.buffer);
                EXPECT(candidateEntityState.bytes_read == sourceEntityState.bytes_read);
                BaronyRNG sourceEntityNext = entityFixtureRng;
                BaronyRNG candidateEntityNext = *candidate.productionPlayer()->entity->entity_rng;
                std::array<std::uint8_t, 64> sourceEntityBytes{};
                std::array<std::uint8_t, 64> candidateEntityBytes{};
                sourceEntityNext.getBytes(sourceEntityBytes.data(), sourceEntityBytes.size());
                candidateEntityNext.getBytes(candidateEntityBytes.data(), candidateEntityBytes.size());
                EXPECT(sourceEntityBytes == candidateEntityBytes);
                EXPECT(sourceEntityNext.snapshot().bytes_read
                    == candidateEntityNext.snapshot().bytes_read);
            }
            for (const char* name : {"local", "net", "map", "map_server", "map_sequence"})
            {
                const BaronyRNG* restoredStream = candidate.rngStream(name);
                EXPECT(restoredStream != nullptr);
                if (!restoredStream) continue;
                const BaronyRNG::State sourceState = fixtureRng.snapshot();
                const BaronyRNG::State restoredState = restoredStream->snapshot();
                EXPECT(restoredState.seeded == sourceState.seeded);
                EXPECT(restoredState.seed_size == sourceState.seed_size);
                EXPECT(restoredState.i1 == sourceState.i1);
                EXPECT(restoredState.i2 == sourceState.i2);
                EXPECT(restoredState.seed == sourceState.seed);
                EXPECT(restoredState.buffer == sourceState.buffer);
                EXPECT(restoredState.bytes_read == sourceState.bytes_read);
                BaronyRNG sourceNext = fixtureRng;
                BaronyRNG restoredNext = *restoredStream;
                std::array<std::uint8_t, 64> sourceBytes{};
                std::array<std::uint8_t, 64> restoredBytes{};
                sourceNext.getBytes(sourceBytes.data(), sourceBytes.size());
                restoredNext.getBytes(restoredBytes.data(), restoredBytes.size());
                EXPECT(sourceBytes == restoredBytes);
                EXPECT(sourceNext.snapshot().bytes_read
                    == restoredNext.snapshot().bytes_read);
            }
            EXPECT(candidate.rngStream("entity:runtime:731") == nullptr);

            // Exercise the production self-removal path while both independent
            // tile indexes and their owner Entities are still alive. The test
            // executable is process-isolated, so a regression is contained to
            // this offline harness and cannot affect a running game or user map.
            const Uint32 expiredSourceUid = runtimeIdentityEntity->getUID();
            const Uint32 expiredCandidateUid = restoredRuntimeEntity->getUID();
            runtimeIdentityEntity->skill[0] = 1;
            restoredRuntimeEntity->skill[0] = 1;
            restoredPlayerEntity->behavior = nullptr;
            sourceEntity->behavior = nullptr;
            const bool pausedBeforeExpiry = gamePaused;
            gamePaused = false;
            EXPECT(automatiaRunCandidateEntitySimulationPassForTesting(
                &sourceWorldUI, &sourceEntities, sourceTileIndex.get(), &map));
            EXPECT(automatiaRunCandidateEntitySimulationPassForTesting(
                candidate.map().worldUI,
                const_cast<list_t*>(&candidate.entities()), candidateTileIndex.get(),
                const_cast<map_t*>(&candidate.map())));
            gamePaused = pausedBeforeExpiry;
			// The self-removal regression temporarily disables both Player
			// callbacks so the runtime Entity expires while the inert bodypart
			// target remains registered in both source and candidate.
			// Restore the surviving Player behavior before production capture.
			sourceEntity->behavior = &actPlayer;
			restoredPlayerEntity->behavior = &actPlayer;
            EXPECT(sourceEntities.size == 2);
            EXPECT(sourceWorldUI.size == 0);
            EXPECT(candidate.entities().size == 2);
            EXPECT(candidate.map().worldUI->size == 0);
            EXPECT(map.entities_map.count(static_cast<Sint32>(expiredSourceUid)) == 0);
            EXPECT(candidate.map().entities_map.count(
                static_cast<Sint32>(expiredCandidateUid)) == 0);
            EXPECT(candidate.validate(error));
            const list_t* sourceOldTile = sourceTileIndex->getTileList(0, 0, 2);
            const list_t* sourceNewTile = sourceTileIndex->getTileList(1, 0, 2);
            const list_t* candidateOldTile = candidateTileIndex->getTileList(0, 0, 2);
            const list_t* candidateNewTile = candidateTileIndex->getTileList(1, 0, 2);
            EXPECT(sourceOldTile && sourceOldTile->size == 0
                && sourceOldTile->first == nullptr && sourceOldTile->last == nullptr);
            EXPECT(sourceNewTile && sourceNewTile->size == 0
                && sourceNewTile->first == nullptr && sourceNewTile->last == nullptr);
            EXPECT(candidateOldTile && candidateOldTile->size == 0
                && candidateOldTile->first == nullptr && candidateOldTile->last == nullptr);
            EXPECT(candidateNewTile && candidateNewTile->size == 0
                && candidateNewTile->first == nullptr && candidateNewTile->last == nullptr);
        }
        EXPECT(players[0] == activePlayerZero);
        EXPECT(stats[0] == activeStatZero);
        EXPECT(players[0]->entity == activeEntity);
        EXPECT(map.entities_map.size() + 1 == sourceRegistrySize);
        EXPECT(entity_uids == sourceEntityAllocator);
        EXPECT(itemuids == sourceItemAllocator);

		// Reproduce a generated map with an additional active map-owned Player
		// whose network slot is disconnected. The fixture uses actual production
		// Player, Stat, Entity, Item, and runtime-graph capture code.
		secondSlotEntity = new Entity(733, 1, &sourceEntities, &sourceCreatures);
		if (!secondSlotEntity || !secondSlotEntity->mynode)
		{
			std::cerr << "production second-slot Entity allocation failed\n";
			return false;
		}
		secondSlotEntity->mynode->deconstructor = &EntityDelete::destroy;
		secondSlotEntity->behavior = &actPlayer;
		secondSlotEntity->skill[2] = 1;
		secondSlotEntity->persistentID = 1235;
		secondSlotEntity->x = 28.5;
		secondSlotEntity->y = 42.25;
		secondSlotEntity->z = -1.0;
		secondSlotStat = std::make_unique<Stat>(733,
			Stat::InitializationMode::DetachedCandidate);
		secondSlotStat->type = HUMAN;
		secondSlotStat->sex = MALE;
		secondSlotStat->HP = 19;
		secondSlotStat->MAXHP = 26;
		secondSlotStat->MP = 8;
		secondSlotStat->MAXMP = 13;
		std::snprintf(secondSlotStat->name, sizeof(secondSlotStat->name),
			"%s", "Disconnected map-owned slot");
		secondSlotPlayer = std::make_unique<Player>(1, false,
			Player::DetachedCandidateTag{});
		if (!secondSlotPlayer->attachDetachedCandidateEntity(secondSlotEntity)
			|| !secondSlotPlayer->setWorldInstance(map.filename,
				"phase3e_fixture"))
		{
			std::cerr << "production second-slot Player binding failed\n";
			return false;
		}
		secondSlotPlayer->was_connected_to_game = false;
		secondSlotPlayer->worldInstance.revision = 9;
		players[1] = secondSlotPlayer.get();
		stats[1] = secondSlotStat.get();
		EXPECT(secondSlotEntity->getStats() == secondSlotStat.get());
		Item* const secondSlotInventoryItem = newItem(
			TOOL_BOMB, EXCELLENT, 2, 1, 0x7531, true, nullptr);
		EXPECT(secondSlotInventoryItem != nullptr);
		if (!secondSlotInventoryItem)
		{
			return false;
		}
		secondSlotInventoryItem->ownerUid = secondSlotEntity->getUID();
		node_t* const secondSlotInventoryNode =
			list_AddNodeLast(&secondSlotStat->inventory);
		if (!secondSlotInventoryNode)
		{
			freeTestOwnedItem(secondSlotInventoryItem);
			std::cerr << "production second-slot inventory ownership allocation failed\n";
			return false;
		}
		secondSlotInventoryNode->element = secondSlotInventoryItem;
		secondSlotInventoryNode->deconstructor = &freeTestOwnedItem;
		secondSlotInventoryNode->size = sizeof(Item);
		secondSlotInventoryItem->node = secondSlotInventoryNode;
		// Equipped Items are owned by the Player inventory and referenced by
		// Stat equipment pointers in production. Exercise that alias per slot.
		secondSlotStat->weapon = secondSlotInventoryItem;
		AutomatiaEvidence::PlayerState secondSlotProjection;
		std::string secondSlotCaptureError;
		if (!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
			*secondSlotPlayer, *secondSlotStat, secondSlotProjection,
			secondSlotCaptureError))
		{
			std::cerr << "production second-slot Player projection failed: "
				<< secondSlotCaptureError << '\n';
			return false;
		}
		EXPECT(secondSlotProjection.slot == 1);
		EXPECT(secondSlotProjection.entityUid == secondSlotEntity->getUID());
		EXPECT(secondSlotProjection.runtimeStat.complete);
		EXPECT(secondSlotProjection.inventory.size() == 1);
		EXPECT(secondSlotProjection.equipment.size() == 1);
		EXPECT(secondSlotProjection.equipmentSlots.size() == 1
			&& secondSlotProjection.equipmentSlots[0] == "weapon");
		std::vector<AutomatiaEvidence::PlayerState> additionalSlotProjections;
		additionalSlotProjections.reserve(MAXPLAYERS - 2);
		for (int slot = 2; slot < MAXPLAYERS; ++slot)
		{
			Entity* const extraEntity = new Entity(733 + slot, 1,
				&sourceEntities, &sourceCreatures);
			if (!extraEntity || !extraEntity->mynode)
			{
				std::cerr << "production Player Entity allocation failed for slot "
					<< slot << '\n';
				return false;
			}
			additionalSlotEntities[slot] = extraEntity;
			extraEntity->mynode->deconstructor = &EntityDelete::destroy;
			extraEntity->behavior = &actPlayer;
			extraEntity->skill[2] = slot;
			extraEntity->persistentID = 1235 + slot;
			extraEntity->x = 10.0 + slot * 2.5;
			extraEntity->y = 20.0 + slot * 2.25;
			extraEntity->z = -1.0;
			extraEntity->yaw = static_cast<real_t>(slot) * 0.1;
			auto& extraStat = additionalSlotStats[slot];
			extraStat = std::make_unique<Stat>(733 + slot,
				Stat::InitializationMode::DetachedCandidate);
			extraStat->type = HUMAN;
			extraStat->sex = slot % 2 == 0 ? FEMALE : MALE;
			extraStat->HP = 18 + slot;
			extraStat->MAXHP = 25 + slot;
			extraStat->MP = 7 + slot;
			extraStat->MAXMP = 12 + slot;
			std::snprintf(extraStat->name, sizeof(extraStat->name),
				"Roster slot %d", slot);
			Item* const slotInventoryItem = newItem(IRON_SWORD, EXCELLENT,
				slot, 1, static_cast<Uint32>(0x9000 + slot), true, nullptr);
			EXPECT(slotInventoryItem != nullptr);
			if (!slotInventoryItem)
			{
				return false;
			}
			slotInventoryItem->ownerUid = extraEntity->getUID();
			node_t* const slotInventoryNode = list_AddNodeLast(&extraStat->inventory);
			if (!slotInventoryNode)
			{
				freeTestOwnedItem(slotInventoryItem);
				std::cerr << "production roster inventory ownership allocation failed for slot "
					<< slot << '\n';
				return false;
			}
			slotInventoryNode->element = slotInventoryItem;
			slotInventoryNode->deconstructor = &freeTestOwnedItem;
			slotInventoryNode->size = sizeof(Item);
			slotInventoryItem->node = slotInventoryNode;
			extraStat->weapon = slotInventoryItem;
			additionalSlotInventoryItems[slot] = slotInventoryItem;
			auto& extraPlayer = additionalSlotPlayers[slot];
			extraPlayer = std::make_unique<Player>(slot, false,
				Player::DetachedCandidateTag{});
			if (!extraPlayer->attachDetachedCandidateEntity(extraEntity)
				|| !extraPlayer->setWorldInstance(map.filename, "phase3e_fixture"))
			{
				std::cerr << "production Player binding failed for slot " << slot << '\n';
				return false;
			}
			extraPlayer->was_connected_to_game = false;
			extraPlayer->worldInstance.revision = 9;
			const std::size_t normalHotbarIndex =
				static_cast<std::size_t>(slot) % NUM_HOTBAR_SLOTS;
			const std::size_t magicHotbarIndex =
				(static_cast<std::size_t>(slot) + 1) % NUM_HOTBAR_SLOTS;
			const std::size_t alternateHotbarIndex =
				(static_cast<std::size_t>(slot) + 2) % NUM_HOTBAR_SLOTS;
			const int alternateHotbar = slot % NUM_HOTBAR_ALTERNATES;
			extraPlayer->hotbar.normalSlots()[normalHotbarIndex].item =
				slotInventoryItem->uid;
			extraPlayer->hotbar.magicSlots()[magicHotbarIndex].item =
				slotInventoryItem->uid;
			extraPlayer->hotbar.slotsAlternate(alternateHotbar)[
				alternateHotbarIndex].item = slotInventoryItem->uid;
			players[slot] = extraPlayer.get();
			stats[slot] = extraStat.get();
			EXPECT(extraEntity->getStats() == extraStat.get());
			AutomatiaEvidence::PlayerState projection;
			if (!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
				*extraPlayer, *extraStat, projection, error))
			{
				std::cerr << "production Player projection failed for slot " << slot
					<< ": " << error << '\n';
				return false;
			}
			EXPECT(projection.slot == slot);
			EXPECT(projection.entityUid == extraEntity->getUID());
			EXPECT(projection.runtimeStat.complete);
			EXPECT(projection.inventory.size() == 1
				&& projection.inventory[0].uid == slotInventoryItem->uid);
			EXPECT(projection.equipment.size() == 1
				&& projection.equipmentSlots.size() == 1
				&& projection.equipmentSlots[0] == "weapon"
				&& projection.equipment[0].uid == slotInventoryItem->uid);
			EXPECT(projection.normalHotbarItemUids.size() == NUM_HOTBAR_SLOTS
				&& projection.normalHotbarItemUids[normalHotbarIndex]
					== slotInventoryItem->uid);
			EXPECT(projection.magicHotbarItemUids.size() == NUM_HOTBAR_SLOTS
				&& projection.magicHotbarItemUids[magicHotbarIndex]
					== slotInventoryItem->uid);
			EXPECT(projection.alternateHotbarItemUids.size()
				== NUM_HOTBAR_ALTERNATES
				&& projection.alternateHotbarItemUids[alternateHotbar].size()
					== NUM_HOTBAR_SLOTS
				&& projection.alternateHotbarItemUids[alternateHotbar]
					[alternateHotbarIndex] == slotInventoryItem->uid);
			additionalSlotProjections.push_back(std::move(projection));
		}
		AutomatiaEvidence::Snapshot multiSlotSnapshot = sourceSnapshot;
		players[0] = sourcePlayer.get();
		stats[0] = sourceStat.get();
		// The earlier self-removal case deleted the temporary leader Entity.
		// Point the surviving production Stat at the newly created, map-owned
		// slot-1 Player so this captured roster has a valid cross-slot reference.
		sourceStat->leader_uid = secondSlotEntity->getUID();
		AutomatiaEvidence::PlayerState currentPrimaryProjection;
		if (!AutomatiaDetachedWorld::capturePlayerRuntimeProjection(
			*sourcePlayer, *sourceStat, currentPrimaryProjection, error))
		{
			std::cerr << "production primary Player recapture failed: " << error << '\n';
			return false;
		}
		multiSlotSnapshot.player = currentPrimaryProjection;
		multiSlotSnapshot.playerSlots = {currentPrimaryProjection, secondSlotProjection};
		multiSlotSnapshot.playerSlots.insert(multiSlotSnapshot.playerSlots.end(),
			additionalSlotProjections.begin(), additionalSlotProjections.end());
		multiSlotSnapshot.entities.clear();
		for (node_t* node = sourceEntities.first; node; node = node->next)
		{
			const auto* entity = static_cast<const Entity*>(node->element);
			if (entity && node->list == &sourceEntities)
			{
				multiSlotSnapshot.entities.push_back(captureEntityState(*entity));
			}
		}
		for (int slot = 1; slot < MAXPLAYERS; ++slot)
		{
			multiSlotSnapshot.playableZFeatures.push_back(
				"persistent:" + std::to_string(1234 + slot) + ":floor=0:layer=0");
		}
		multiSlotSnapshot.rng.erase(std::remove_if(multiSlotSnapshot.rng.begin(),
			multiSlotSnapshot.rng.end(), [](const auto& rng) {
				return rng.name.rfind("entity:runtime:", 0) == 0
					|| rng.name.rfind("entity:persistent:", 0) == 0;
			}), multiSlotSnapshot.rng.end());
		for (node_t* node = sourceEntities.first; node; node = node->next)
		{
			auto* entity = static_cast<Entity*>(node->element);
			if (!entity || node->list != &sourceEntities || !entity->entity_rng) continue;
			const BaronyRNG::State sourceRng = entity->entity_rng->snapshot();
			AutomatiaEvidence::RngState capturedRng;
			capturedRng.name = entity->persistentID != 0
				? "entity:persistent:" + std::to_string(entity->persistentID)
				: "entity:runtime:" + std::to_string(entity->getUID());
			capturedRng.seeded = sourceRng.seeded;
			capturedRng.seedSize = sourceRng.seed_size;
			capturedRng.index1 = sourceRng.i1;
			capturedRng.index2 = sourceRng.i2;
			capturedRng.bytesRead = sourceRng.bytes_read;
			capturedRng.seed = sourceRng.seed;
			capturedRng.buffer = sourceRng.buffer;
			const auto prior = std::find_if(multiSlotSnapshot.rng.begin(),
				multiSlotSnapshot.rng.end(), [&capturedRng](const auto& rng) {
					return rng.name == capturedRng.name;
				});
			if (prior == multiSlotSnapshot.rng.end())
			{
				multiSlotSnapshot.rng.push_back(std::move(capturedRng));
			}
			else
			{
				*prior = std::move(capturedRng);
			}
		}
		AutomatiaBugCapsule::Json multiSlotState;
		if (!AutomatiaBugCapsule::makeFullRuntimeState(multiSlotSnapshot,
			entity_uids, itemuids, multiSlotState, error))
		{
			std::cerr << "production multi-slot full-state capture failed: "
				<< error << '\n';
			return false;
		}
		EXPECT(multiSlotState["player_slots"].size() == MAXPLAYERS);
		EXPECT(multiSlotState["player_slots"][0]["slot"] == 0);
		EXPECT(multiSlotState["player_slots"][1]["slot"] == 1);
		for (int slot = 2; slot < MAXPLAYERS; ++slot)
		{
			EXPECT(multiSlotState["player_slots"][slot]["slot"] == slot);
			EXPECT(multiSlotState["player_slots"][slot]["player"]["entity_uid"]
				== additionalSlotEntities[slot]->getUID());
			EXPECT(multiSlotState["player_slots"][slot]["inventories"].size() == 1);
			EXPECT(multiSlotState["player_slots"][slot]["inventories"][0]["uid"]
				== additionalSlotInventoryItems[slot]->uid);
			EXPECT(multiSlotState["player_slots"][slot]["player"]["equipment_bindings"].size() == 1);
			EXPECT(multiSlotState["player_slots"][slot]["player"]["equipment_bindings"][0]["slot"]
				== "weapon");
			EXPECT(multiSlotState["player_slots"][slot]["player"]["equipment_bindings"][0]["item_uid"]
				== additionalSlotInventoryItems[slot]->uid);
			const std::size_t normalHotbarIndex =
				static_cast<std::size_t>(slot) % NUM_HOTBAR_SLOTS;
			const std::size_t magicHotbarIndex =
				(static_cast<std::size_t>(slot) + 1) % NUM_HOTBAR_SLOTS;
			const std::size_t alternateHotbarIndex =
				(static_cast<std::size_t>(slot) + 2) % NUM_HOTBAR_SLOTS;
			const std::size_t alternateHotbar =
				static_cast<std::size_t>(slot % NUM_HOTBAR_ALTERNATES);
			EXPECT(multiSlotState["player_slots"][slot]["player"]["normal_hotbar_item_uids"][normalHotbarIndex]
				== additionalSlotInventoryItems[slot]->uid);
			EXPECT(multiSlotState["player_slots"][slot]["player"]["magic_hotbar_item_uids"][magicHotbarIndex]
				== additionalSlotInventoryItems[slot]->uid);
			EXPECT(multiSlotState["player_slots"][slot]["player"]["alternate_hotbar_item_uids"][alternateHotbar][alternateHotbarIndex]
				== additionalSlotInventoryItems[slot]->uid);
		}
		EXPECT(multiSlotState["player_slots"][1]["inventories"].size() == 1);
		EXPECT(multiSlotState["player_slots"][1]["player"]["equipment_bindings"].size() == 1);
		EXPECT(multiSlotState["player_slots"][1]["player"]["equipment_bindings"][0]["slot"]
			== "weapon");
		EXPECT(multiSlotState["player_slots"][1]["player"]["equipment_bindings"][0]["item_uid"]
			== secondSlotInventoryItem->uid);
		EXPECT(multiSlotState["player_slots"][1]["inventories"][0]["uid"]
			== secondSlotInventoryItem->uid);
		std::vector<AutomatiaEvidence::PlayerState> parsedPlayerSlots;
		EXPECT(AutomatiaBugCapsule::parseFullRuntimePlayerSlotStates(
			multiSlotState, multiSlotSnapshot.mapInstance, multiSlotSnapshot.tick,
			parsedPlayerSlots, error));
		EXPECT(parsedPlayerSlots.size() == MAXPLAYERS);
		EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
			&& parsedPlayerSlots[0].entityUid == sourceEntity->getUID()
			&& parsedPlayerSlots[1].entityUid == secondSlotEntity->getUID());
		EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
			&& parsedPlayerSlots[1].inventory.size() == 1
			&& parsedPlayerSlots[1].inventory[0].uid == secondSlotInventoryItem->uid);
		for (int slot = 2; slot < MAXPLAYERS; ++slot)
		{
			EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
				&& parsedPlayerSlots[slot].slot == slot
				&& parsedPlayerSlots[slot].entityUid
					== additionalSlotEntities[slot]->getUID());
			EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
				&& parsedPlayerSlots[slot].inventory.size() == 1
				&& parsedPlayerSlots[slot].inventory[0].uid
					== additionalSlotInventoryItems[slot]->uid);
			EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
				&& parsedPlayerSlots[slot].equipment.size() == 1
				&& parsedPlayerSlots[slot].equipmentSlots.size() == 1
				&& parsedPlayerSlots[slot].equipmentSlots[0] == "weapon"
				&& parsedPlayerSlots[slot].equipment[0].uid
					== additionalSlotInventoryItems[slot]->uid);
			EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
				&& parsedPlayerSlots[slot].normalHotbarItemUids.size()
					== NUM_HOTBAR_SLOTS
				&& parsedPlayerSlots[slot].normalHotbarItemUids[
					static_cast<std::size_t>(slot) % NUM_HOTBAR_SLOTS]
					== additionalSlotInventoryItems[slot]->uid);
			EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
				&& parsedPlayerSlots[slot].magicHotbarItemUids.size()
					== NUM_HOTBAR_SLOTS
				&& parsedPlayerSlots[slot].magicHotbarItemUids[
					(static_cast<std::size_t>(slot) + 1) % NUM_HOTBAR_SLOTS]
					== additionalSlotInventoryItems[slot]->uid);
			EXPECT(parsedPlayerSlots.size() == MAXPLAYERS
				&& parsedPlayerSlots[slot].alternateHotbarItemUids.size()
					== NUM_HOTBAR_ALTERNATES
				&& parsedPlayerSlots[slot].alternateHotbarItemUids[
					static_cast<std::size_t>(slot % NUM_HOTBAR_ALTERNATES)][
					(static_cast<std::size_t>(slot) + 2) % NUM_HOTBAR_SLOTS]
					== additionalSlotInventoryItems[slot]->uid);
		}
		{
			auto crossSlotDuplicateItem = multiSlotState;
			crossSlotDuplicateItem["player_slots"][1]["inventories"][0]["uid"] =
				multiSlotState["player_slots"][0]["inventories"][0]["uid"];
			std::string rejection;
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
				crossSlotDuplicateItem, multiSlotSnapshot.mapInstance,
				multiSlotSnapshot.tick, rejection));
			auto wrongRosterSlot = multiSlotState;
			wrongRosterSlot["player_slots"][1]["slot"] = 0;
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
				wrongRosterSlot, multiSlotSnapshot.mapInstance,
				multiSlotSnapshot.tick, rejection));
			auto outOfRangeRosterSlot = multiSlotState;
			outOfRangeRosterSlot["player_slots"][MAXPLAYERS - 1]["slot"] = MAXPLAYERS;
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
				outOfRangeRosterSlot, multiSlotSnapshot.mapInstance,
				multiSlotSnapshot.tick, rejection));
			auto mismatchedPrimary = multiSlotState;
			mismatchedPrimary["player_slots"][0]["player"]["hp"] = 1;
			EXPECT(!AutomatiaBugCapsule::validateFullRuntimeState(
				mismatchedPrimary, multiSlotSnapshot.mapInstance,
				multiSlotSnapshot.tick, rejection));
		}
		AutomatiaRuntimeGraph::Json multiSlotGraph;
		const decltype(sourceEntity->behavior) primaryBehaviorBeforeMultiSlotCapture =
			sourceEntity->behavior;
		sourceEntity->behavior = &actPlayer;
		const bool capturedMultiSlotGraph =
			AutomatiaRuntimeGraph::captureRegisteredObjectGraph(map,
			multiSlotSnapshot.mapInstance, sourceStat->inventory,
			sourceEntity->getUID(), entity_uids, itemuids,
			multiSlotGraph, error);
		sourceEntity->behavior = primaryBehaviorBeforeMultiSlotCapture;
		if (!capturedMultiSlotGraph)
		{
			std::cerr << "production multi-slot graph capture failed: "
				<< error << '\n';
			return false;
		}
		EXPECT(multiSlotGraph["player_bindings"].size() == MAXPLAYERS);
		EXPECT(multiSlotGraph["player_bindings"][0]["player_index"] == 0);
		EXPECT(multiSlotGraph["player_bindings"][0]["connected"] == true);
		EXPECT(multiSlotGraph["player_bindings"][1]["player_index"] == 1);
		EXPECT(multiSlotGraph["player_bindings"][1]["connected"] == false);
		for (int slot = 2; slot < MAXPLAYERS; ++slot)
		{
			EXPECT(multiSlotGraph["player_bindings"][slot]["player_index"] == slot);
			EXPECT(multiSlotGraph["player_bindings"][slot]["entity_uid"]
				== additionalSlotEntities[slot]->getUID());
			EXPECT(multiSlotGraph["player_bindings"][slot]["connected"] == false);
		}
		EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
			multiSlotGraph, multiSlotSnapshot.mapInstance, error));
		{
			auto restoredRoster = std::make_unique<AutomatiaDetachedWorld::CandidateMap>(
				multiSlotSnapshot.mapInstance, 1, 1);
			if (!restoredRoster->restoreRuntimeGraph(multiSlotGraph,
				multiSlotState, multiSlotSnapshot.mapInstance, error))
			{
				std::cerr << "production multi-slot candidate restore failed: "
					<< error << '\n';
				EXPECT(false);
			}
			else
			{
				std::array<const Player*, MAXPLAYERS> restoredPlayerBindings{};
				std::array<const Stat*, MAXPLAYERS> restoredStatBindings{};
				std::vector<std::int32_t> expectedRestoredSlots(MAXPLAYERS);
				std::iota(expectedRestoredSlots.begin(), expectedRestoredSlots.end(), 0);
				EXPECT(restoredRoster->playerSlots() == expectedRestoredSlots);
				const Player* const restoredPrimary =
					restoredRoster->productionPlayer(0);
				restoredPlayerBindings[0] = restoredPrimary;
				restoredStatBindings[0] = restoredRoster->productionStat(0);
				const Player* const restoredDisconnected =
					restoredRoster->productionPlayer(1);
				const Stat* const restoredDisconnectedStats =
					restoredRoster->productionStat(1);
				restoredPlayerBindings[1] = restoredDisconnected;
				restoredStatBindings[1] = restoredDisconnectedStats;
				EXPECT(restoredPrimary && restoredDisconnected
					&& restoredDisconnectedStats);
				EXPECT(restoredDisconnected
					&& !restoredDisconnected->was_connected_to_game);
				EXPECT(restoredDisconnected
					&& restoredDisconnected->entity
					&& restoredDisconnected->entity->getStats()
						== restoredDisconnectedStats);
				EXPECT(restoredDisconnectedStats
					&& restoredDisconnectedStats->HP == secondSlotProjection.hp
					&& restoredDisconnectedStats->inventory.size == 1
					&& restoredDisconnectedStats->inventory.first
					&& static_cast<const Item*>(restoredDisconnectedStats
						->inventory.first->element)->uid
						== secondSlotInventoryItem->uid);
				EXPECT(restoredDisconnectedStats
					&& restoredDisconnectedStats->weapon
					&& restoredDisconnectedStats->inventory.first
					&& restoredDisconnectedStats->weapon
						== restoredDisconnectedStats->inventory.first->element);
				for (int slot = 2; slot < MAXPLAYERS; ++slot)
				{
					const Player* const restoredSlotPlayer =
						restoredRoster->productionPlayer(slot);
					const Stat* const restoredSlotStats =
						restoredRoster->productionStat(slot);
					restoredPlayerBindings[slot] = restoredSlotPlayer;
					restoredStatBindings[slot] = restoredSlotStats;
					EXPECT(restoredSlotPlayer && restoredSlotStats);
					EXPECT(restoredSlotPlayer && !restoredSlotPlayer->was_connected_to_game);
					EXPECT(restoredSlotPlayer && restoredSlotPlayer->entity
						&& restoredSlotPlayer->entity->getUID()
							== additionalSlotEntities[slot]->getUID());
					EXPECT(restoredSlotPlayer && restoredSlotPlayer->entity
						&& restoredSlotPlayer->entity->getStats() == restoredSlotStats);
					EXPECT(restoredSlotStats
						&& restoredSlotStats->HP == additionalSlotStats[slot]->HP
						&& restoredSlotStats->MP == additionalSlotStats[slot]->MP);
					EXPECT(restoredSlotStats && restoredSlotStats->inventory.size == 1
						&& restoredSlotStats->inventory.first
						&& static_cast<const Item*>(restoredSlotStats
							->inventory.first->element)->uid
							== additionalSlotInventoryItems[slot]->uid);
					EXPECT(restoredSlotStats && restoredSlotStats->weapon
						&& restoredSlotStats->inventory.first
						&& restoredSlotStats->weapon
							== restoredSlotStats->inventory.first->element);
					const std::size_t normalHotbarIndex =
						static_cast<std::size_t>(slot) % NUM_HOTBAR_SLOTS;
					const std::size_t magicHotbarIndex =
						(static_cast<std::size_t>(slot) + 1) % NUM_HOTBAR_SLOTS;
					const std::size_t alternateHotbarIndex =
						(static_cast<std::size_t>(slot) + 2) % NUM_HOTBAR_SLOTS;
					const int alternateHotbar = slot % NUM_HOTBAR_ALTERNATES;
					EXPECT(restoredSlotPlayer
						&& restoredSlotPlayer->hotbar.normalSlots()[normalHotbarIndex].item
							== additionalSlotInventoryItems[slot]->uid);
					EXPECT(restoredSlotPlayer
						&& restoredSlotPlayer->hotbar.magicSlots()[magicHotbarIndex].item
							== additionalSlotInventoryItems[slot]->uid);
					EXPECT(restoredSlotPlayer
						&& restoredSlotPlayer->hotbar.slotsAlternate(alternateHotbar)[
							alternateHotbarIndex].item
							== additionalSlotInventoryItems[slot]->uid);
				}
				AutomatiaDetachedWorld::CandidateRuntimeOwner rosterOwner;
				EXPECT(AutomatiaDetachedWorld::CandidateRuntimeOwner::adopt(
					restoredRoster, rosterOwner, error));
				WorldState rosterWorld;
				const map_t* const rosterMap = rosterOwner.map();
				EXPECT(rosterWorld.retainCandidate(rosterOwner));
				WorldState::CandidateStartupBinding rosterBinding;
				EXPECT(rosterMap && rosterWorld.bindCandidateForIsolatedStartup(
					*rosterMap, rosterBinding, error));
				if (rosterBinding)
				{
					std::array<Player*, MAXPLAYERS> playersBeforePublish{};
					std::array<Stat*, MAXPLAYERS> statsBeforePublish{};
					std::copy(std::begin(players), std::end(players),
						playersBeforePublish.begin());
					std::copy(std::begin(stats), std::end(stats),
						statsBeforePublish.begin());
					stats[1] = nullptr;
					EXPECT(!rosterBinding.publishPlayerStatBinding(error));
					EXPECT(players[0] == playersBeforePublish[0]
						&& stats[0] == statsBeforePublish[0]);
					EXPECT(players[1] == playersBeforePublish[1]);
					stats[1] = statsBeforePublish[1];
					EXPECT(rosterBinding.publishPlayerStatBinding(error));
					for (int slot = 0; slot < MAXPLAYERS; ++slot)
					{
						EXPECT(players[slot] == restoredPlayerBindings[slot]);
						EXPECT(stats[slot] == restoredStatBindings[slot]);
					}
					rosterBinding.reset();
					EXPECT(std::equal(std::begin(players), std::end(players),
						playersBeforePublish.begin()));
					EXPECT(std::equal(std::begin(stats), std::end(stats),
						statsBeforePublish.begin()));
				}
				EXPECT(rosterWorld.clear());
			}
		}
		return true;
    };

    bool completed = false;
    try
    {
        completed = exercise();
    }
    catch (const std::exception& exception)
    {
        std::cerr << "production Player/Stat fixture threw: "
            << exception.what() << '\n';
        ++failures;
    }
    catch (...)
    {
        std::cerr << "production Player/Stat fixture threw an unknown exception\n";
        ++failures;
    }

    for (std::size_t i = 0; i < MAXPLAYERS; ++i)
    {
        players[i] = savedPlayers[i];
        stats[i] = savedStats[i];
    }
    if (sourceEntity && sourceEntity->light)
    {
        if (sourceEntity->light->node
            && sourceEntity->light->node->list == &light_l)
        {
            sourceEntity->removeLightField();
        }
        else
        {
            std::cerr << "source fixture Light did not return to the active source map before teardown\n";
            ++failures;
        }
    }
		secondSlotPlayer.reset();
		secondSlotStat.reset();
		for (int slot = 2; slot < MAXPLAYERS; ++slot)
		{
			additionalSlotPlayers[slot].reset();
			additionalSlotStats[slot].reset();
		}
		sourcePlayer.reset();
    sourceStat.reset();
    list_FreeAll(&sourceEntities);
    list_FreeAll(&sourceCreatures);
    list_FreeAll(&sourceWorldUI);
    map.entities_map.clear();
    map.entities_map = priorRegistry;
    map.entities = priorEntityList;
    map.creatures = priorCreatureList;
    map.worldUI = priorWorldUIList;
    map.width = priorWidth;
    map.height = priorHeight;
    map.skybox = priorSkybox;
    map.numLayers = priorLayers;
    map.tiles = priorTiles;
    map.tileAttributes = priorTileAttributes;
    map.playableFloors = priorFloors;
    map.ambience = priorAmbience;
    map.ambientLight = priorAmbientLight;
    map.liquidSfxPlayedTiles = priorLiquidSfxPlayedTiles;
    map.roomGroups = priorRoomGroups;
    map.proceduralRoom = priorProceduralRoom;
    for (std::size_t i = 0; i < MAXPLAYERS + 1; ++i)
    {
        lightmaps[i].swap(priorLightmaps[i]);
        lightmapsSmoothed[i].swap(priorSmoothedLightmaps[i]);
    }
    swapAdditionalPlayableFloorLightmaps(priorAdditionalPlayableFloorLightmaps);
    if (hadPriorPlayerTorchDefinition)
    {
        lightDefs[playerTorchDefinitionName] = savedPlayerTorchDefinition;
    }
    else
    {
        lightDefs.erase(playerTorchDefinitionName);
    }
    if (light_l.first != priorLightListFirst
        || light_l.last != priorLightListLast
        || light_l.size != priorLightListSize)
    {
        std::cerr << "runtime Light test fixture did not restore the original light_l list\n";
        ++failures;
    }
    std::copy(priorFlags.begin(), priorFlags.end(), std::begin(map.flags));
    std::memcpy(map.name, priorName, sizeof(map.name));
    std::memcpy(map.author, priorAuthor, sizeof(map.author));
    std::memcpy(map.filename, priorFilename, sizeof(map.filename));
    entity_uids = priorEntityAllocator;
    itemuids = priorItemAllocator;
    return completed && failures == 0;
}

#if defined(_WIN32)
int runProductionTooltipSpellEventDriver(
	const std::filesystem::path& assets, const char* executablePath)
{
	if (!std::filesystem::is_directory(assets / "items"))
	{
		std::cerr << "Packaged production items directory is unavailable: "
			<< (assets / "items").string() << '\n';
		return 2;
	}
	if (!PHYSFS_init(executablePath))
	{
		std::cerr << "Could not initialize PhysicsFS for isolated production-data test: "
			<< PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()) << '\n';
		return 2;
	}
	const std::string assetPath = assets.string();
	if (!PHYSFS_mount(assetPath.c_str(), nullptr, 1))
	{
		std::cerr << "Could not mount packaged production data for isolated test: "
			<< PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()) << '\n';
		PHYSFS_deinit();
		return 2;
	}

	// This is a standalone test process. The production parser reads the
	// packaged items.json and mutates only this process's in-memory item tables.
	// No game runtime is launched and no package/result files are written.
	ItemTooltips.readItemsFromFile();
	if (ItemTooltips.spellItems.find(SPELL_LIGHT)
		== ItemTooltips.spellItems.end())
	{
		std::cerr << "Production tooltip parser did not load SPELL_LIGHT metadata\n";
		PHYSFS_deinit();
		return 1;
	}
	if (!loadLights() || lightDefs.find("magic_light") == lightDefs.end()
		|| lightDefs.find("magic_light_flicker") == lightDefs.end())
	{
		std::cerr << "Production Light parser did not load both Lightball definitions\n";
		PHYSFS_deinit();
		return 1;
	}
	const bool completed = runPlayerStatBindingRoundTrip();
	const bool deinitialized = PHYSFS_deinit() != 0;
	if (!deinitialized)
	{
		std::cerr << "PhysicsFS did not deinitialize after production-data test: "
			<< PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()) << '\n';
	}
	if (!completed || failures != 0 || !deinitialized)
	{
		std::cerr << "Production-tooltip Player/Stat progression regression failed: "
			<< failures << " assertion(s)\n";
		return 1;
	}
	std::cout << "Production-tooltip Player/Stat progression, local RNG, and malformed Lightball Light cleanup regressions passed\n";
	return 0;
}
#endif
}

#if defined(USE_OPENAL)
bool automatiaExerciseVerifiedOpenAlGainForTesting(
    float* acceptedEffectiveGain, float* rejectedEffectiveGain,
    float* retainedLogicalGain) noexcept;

int runOpenAlDeviceBackendRegression(const char* executablePath)
{
	const auto findPackageRoot = [executablePath]() {
		std::vector<std::filesystem::path> searchRoots;
		try
		{
			searchRoots.push_back(std::filesystem::absolute(executablePath).parent_path());
			searchRoots.push_back(std::filesystem::current_path());
		}
		catch (...)
		{
			return std::filesystem::path{};
		}
		for (std::filesystem::path candidate : searchRoots)
		{
			for (int depth = 0; depth < 6 && !candidate.empty(); ++depth)
			{
				if (std::filesystem::is_regular_file(candidate
					/ "windows-package" / "Automatia" / "sound" / "Ambience-01.ogg"))
				{
					return candidate / "windows-package" / "Automatia";
				}
				candidate = candidate.parent_path();
			}
		}
		return std::filesystem::path{};
	};
	const std::filesystem::path assets = findPackageRoot();
	if (assets.empty() || !std::filesystem::is_regular_file(
			assets / "items" / "items.json"))
	{
		std::cerr << "SKIP: packaged ambience and decoder-failure fixtures are unavailable\n";
		return 77;
	}
	struct DatadirRestore
	{
		std::string original;
		~DatadirRestore() noexcept
		{
			std::snprintf(datadir, sizeof(datadir), "%s", original.c_str());
		}
	} restoreDatadir{datadir};
	const std::string dataRoot = assets.string();
	if (dataRoot.size() >= sizeof(datadir))
	{
		std::cerr << "SKIP: packaged ambience fixture path exceeds datadir capacity\n";
		return 77;
	}
	std::snprintf(datadir, sizeof(datadir), "%s", dataRoot.c_str());
	if (!PHYSFS_init(executablePath))
	{
		std::cerr << "SKIP: PhysicsFS initialization unavailable for packaged ambience fixture: "
			<< PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()) << '\n';
		return 77;
	}
	const std::string assetRoot = assets.string();
	if (!PHYSFS_mount(assetRoot.c_str(), nullptr, 1))
	{
		std::cerr << "SKIP: could not mount packaged ambience fixture: "
			<< PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()) << '\n';
		PHYSFS_deinit();
		return 77;
	}
	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_TIMER) != 0)
	{
		std::cerr << "SKIP: SDL timer/thread initialization unavailable: "
			<< SDL_GetError() << '\n';
		PHYSFS_deinit();
		SDL_Quit();
		return 77;
	}
	if (!initOPENAL())
	{
		std::cerr << "SKIP: default OpenAL playback device/context unavailable\n";
		SDL_Quit();
		PHYSFS_deinit();
		return 77;
	}
	float acceptedGain = 0.f;
	float rejectedGain = 0.f;
	float retainedLogicalGain = 0.f;
	const bool gainAndLoopVerified = automatiaExerciseVerifiedOpenAlGainForTesting(
		&acceptedGain, &rejectedGain, &retainedLogicalGain);
	const bool ambienceLifecycleVerified =
		automatiaExercisePreparedMapAmbienceForTesting();
	const int closed = closeOPENAL();
	const bool physfsDeinitialized = PHYSFS_deinit() != 0;
	SDL_Quit();
	if (!gainAndLoopVerified || !ambienceLifecycleVerified || closed != 1
		|| !physfsDeinitialized)
	{
		std::cerr << "FAILED: production OpenAL device gain/loop and streamed ambience lifecycle probe "
			<< "(gain_probe=" << gainAndLoopVerified
			<< ", ambience_probe=" << ambienceLifecycleVerified
			<< ", accepted=" << acceptedGain << ", rejected=" << rejectedGain
			<< ", logical_after_rejection=" << retainedLogicalGain << ")\n";
		return 1;
	}
	std::cout << "PASS: default OpenAL device verified source gain/loop plus real mounted ambience "
		<< "stream preparation, failure cleanup, move-only abandon, publication, old-channel "
		<< "retirement, and teardown; no audible playback requested\n";
	return 0;
}
#endif

void automatiaSetChunkCacheFailureAfterBuildsForTesting(int count) noexcept;
std::size_t automatiaGetChunkCacheSnapshotCountForTesting() noexcept;
bool automatiaCopyChunkCacheSnapshotForTesting(
    std::size_t index, GLuint* names, std::size_t nameCount,
    GLint* indexCount) noexcept;
FloorChunkCache* automatiaGetActiveChunkCacheForTesting(
    PlayableFloorId playableFloor) noexcept;

namespace
{
struct ChunkGlTestContext
{
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    GLuint sentinelVao = 0;
    GLuint sentinelBuffer = 0;

    ~ChunkGlTestContext()
    {
        if (context && window)
        {
            SDL_GL_MakeCurrent(window, context);
            clearChunks();
            if (sentinelBuffer)
            {
                glDeleteBuffers(1, &sentinelBuffer);
            }
            if (sentinelVao)
            {
                glDeleteVertexArrays(1, &sentinelVao);
            }
            SDL_GL_DeleteContext(context);
        }
        if (window)
        {
            SDL_DestroyWindow(window);
        }
        SDL_Quit();
    }
};

using ChunkGlResourceNames = std::array<GLuint, 5>;

bool copyChunkGlSnapshot(std::size_t index,
    ChunkGlResourceNames& names, GLint& indices)
{
    return automatiaCopyChunkCacheSnapshotForTesting(index,
        names.data(), names.size(), &indices);
}

bool chunkGlResourcesAreAlive(const ChunkGlResourceNames& names,
    const GLint indices, const char* description)
{
    bool success = true;
    if (indices <= 0)
    {
        std::cerr << description << ": chunk has no render vertices\\n";
        success = false;
    }
    if (names[0] == 0 || glIsVertexArray(names[0]) != GL_TRUE)
    {
        std::cerr << description << ": candidate VAO is not live\\n";
        success = false;
    }
    GLint previousArrayBuffer = 0;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousArrayBuffer);
    constexpr GLint components[] = {3, 2, 3, 1};
    for (std::size_t bufferIndex = 0; bufferIndex < 4; ++bufferIndex)
    {
        const GLuint buffer = names[bufferIndex + 1];
        if (buffer == 0 || glIsBuffer(buffer) != GL_TRUE)
        {
            std::cerr << description << ": candidate VBO is not live\\n";
            success = false;
            continue;
        }
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        GLint allocatedBytes = -1;
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE,
            &allocatedBytes);
        const GLint expectedBytes = indices * components[bufferIndex]
            * static_cast<GLint>(sizeof(float));
        if (allocatedBytes != expectedBytes)
        {
            std::cerr << description << ": candidate VBO size mismatch, expected "
                << expectedBytes << " got " << allocatedBytes << '\\n';
            success = false;
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousArrayBuffer));
    if (glGetError() != GL_NO_ERROR)
    {
        std::cerr << description << ": OpenGL error while checking resources\\n";
        success = false;
        while (glGetError() != GL_NO_ERROR) {}
    }
    return success;
}

bool chunkGlResourcesAreDeleted(const ChunkGlResourceNames& names,
    const char* description)
{
    bool success = true;
    if (names[0] != 0 && glIsVertexArray(names[0]) == GL_TRUE)
    {
        std::cerr << description << ": VAO was not retired\\n";
        success = false;
    }
    for (std::size_t index = 1; index < names.size(); ++index)
    {
        if (names[index] != 0 && glIsBuffer(names[index]) == GL_TRUE)
        {
            std::cerr << description << ": VBO was not retired\\n";
            success = false;
        }
    }
    return success;
}

int runProductionChunkCacheGlRegression()
{
#ifndef VERTEX_ARRAYS_ENABLED
    std::cerr << "SKIP: this build has no production VAO path\\n";
    return 77;
#else
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        std::cerr << "SKIP: SDL video initialization unavailable: "
            << SDL_GetError() << '\\n';
        SDL_Quit();
        return 77;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
        SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 0);
    ChunkGlTestContext context;
    context.window = SDL_CreateWindow("Automatia hidden chunk-cache test",
        SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 64, 64,
        SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!context.window)
    {
        std::cerr << "SKIP: hidden OpenGL window unavailable: "
            << SDL_GetError() << '\\n';
        return 77;
    }
    context.context = SDL_GL_CreateContext(context.window);
    if (!context.context)
    {
        std::cerr << "SKIP: OpenGL 3.2 core context unavailable: "
            << SDL_GetError() << '\\n';
        return 77;
    }
    if (SDL_GL_MakeCurrent(context.window, context.context) != 0)
    {
        std::cerr << "SKIP: could not make hidden OpenGL context current: "
            << SDL_GetError() << '\\n';
        return 77;
    }
    glewExperimental = GL_TRUE;
    const GLenum glewResult = glewInit();
    if (glewResult != GLEW_OK)
    {
        std::cerr << "SKIP: GLEW initialization unavailable: "
            << reinterpret_cast<const char*>(glewGetErrorString(glewResult))
            << '\\n';
        return 77;
    }
    while (glGetError() != GL_NO_ERROR) {}
    const GLubyte* renderer = glGetString(GL_RENDERER);
    const GLubyte* version = glGetString(GL_VERSION);
    std::cout << "Hidden production OpenGL context: renderer="
        << (renderer ? reinterpret_cast<const char*>(renderer) : "unknown")
        << ", version="
        << (version ? reinterpret_cast<const char*>(version) : "unknown")
        << '\\n';

    bool success = true;
    const auto check = [&success](bool condition, const char* message)
    {
        if (!condition)
        {
            std::cerr << "FAILED: " << message << '\\n';
            success = false;
        }
    };
    clearChunks();
    glGenVertexArrays(1, &context.sentinelVao);
    glGenBuffers(1, &context.sentinelBuffer);
    check(context.sentinelVao != 0 && context.sentinelBuffer != 0,
        "sentinel OpenGL bindings were created");
    glBindVertexArray(context.sentinelVao);
    glBindBuffer(GL_ARRAY_BUFFER, context.sentinelBuffer);

    constexpr int mapWidthA = 8;
    constexpr int mapWidthB = 4;
    constexpr int mapHeight = 4;
    std::vector<Sint32> tilesA(mapWidthA * mapHeight * MAPLAYERS, 0);
    std::vector<Sint32> tilesB(mapWidthB * mapHeight * MAPLAYERS, 0);
    for (int x = 0; x < mapWidthA; ++x)
    {
        for (int y = 0; y < mapHeight; ++y)
        {
            tilesA[(x * mapHeight + y) * MAPLAYERS + FLOORLAYER] = 1;
        }
    }
    for (int x = 0; x < mapWidthB; ++x)
    {
        for (int y = 0; y < mapHeight; ++y)
        {
            tilesB[(x * mapHeight + y) * MAPLAYERS + FLOORLAYER] = 1;
        }
    }
    map_t mapA{};
    mapA.width = mapWidthA;
    mapA.height = mapHeight;
    mapA.numLayers = 3;
    mapA.tiles = tilesA.data();
    mapA.skybox = 0;
    map_t mapB{};
    mapB.width = mapWidthB;
    mapB.height = mapHeight;
    mapB.numLayers = 3;
    mapB.tiles = tilesB.data();
    mapB.skybox = 0;

    ChunkGlResourceNames oldNames{};
    GLint oldIndices = 0;
    {
        PreparedChunkCache preparedA;
        std::string error;
        check(prepareChunkCache(mapA, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-map-A", preparedA, error),
            "production cache preparation succeeds for map A");
        check(error.empty(), "map A preparation has no error");
        check(preparedA.readyFor(mapA, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-map-A"),
            "map A receipt accepts its exact map, floor, and instance key");
        check(!preparedA.readyFor(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-map-A"),
            "map A receipt rejects a different source map");
        check(!preparedA.readyFor(mapA, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-wrong-map-A"),
            "map A receipt rejects a different instance key");
        check(automatiaGetChunkCacheSnapshotCountForTesting() == 2,
            "map A dimensions produce two production chunks");
        check(copyChunkGlSnapshot(0, oldNames, oldIndices),
            "map A candidate resource snapshot is available");
        check(chunkGlResourcesAreAlive(oldNames, oldIndices,
            "map A candidate"), "map A candidate VAO/VBOs and sizes are valid");
        check(copyChunkGlSnapshot(1, oldNames, oldIndices),
            "map A second chunk snapshot is available");
        check(chunkGlResourcesAreAlive(oldNames, oldIndices,
            "map A second candidate"), "map A second candidate resources are valid");
        check(copyChunkGlSnapshot(0, oldNames, oldIndices),
            "map A first chunk snapshot can be saved for ownership checks");
        commitPreparedChunkCache(preparedA);
    }
    FloorChunkCache* active = automatiaGetActiveChunkCacheForTesting(
        DEFAULT_PLAYABLE_FLOOR);
    check(active != nullptr && active->chunks.size() == 2,
        "map A cache was published as the active production cache");
    if (active && active->chunks.size() == 2)
    {
        check(active->chunks[0].vao == oldNames[0]
                && active->chunks[0].vbo_positions == oldNames[1]
                && active->chunks[0].vbo_texcoords == oldNames[2]
                && active->chunks[0].vbo_colors == oldNames[3]
                && active->chunks[0].vbo_lightlayers == oldNames[4],
            "published map A retains the prepared resource ownership");
    }

    glBindVertexArray(context.sentinelVao);
    glBindBuffer(GL_ARRAY_BUFFER, context.sentinelBuffer);
    GLint beforeVao = 0;
    GLint beforeBuffer = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &beforeVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &beforeBuffer);
    ChunkGlResourceNames candidateNames{};
    GLint candidateIndices = 0;
    {
        PreparedChunkCache preparedB;
        std::string error;
        check(prepareChunkCache(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-map-B", preparedB, error),
            "production cache preparation succeeds for map B");
        check(error.empty(), "map B preparation has no error");
        check(preparedB.readyFor(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-map-B"),
            "map B receipt accepts its exact map and preparation key");
        check(!preparedB.readyFor(mapA, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-map-B"),
            "map B receipt rejects the active map A identity");
        check(!preparedB.readyFor(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-wrong-map-B"),
            "map B receipt rejects a wrong instance key");
        check(automatiaGetChunkCacheSnapshotCountForTesting() == 1,
            "map B dimensions produce exactly one production chunk");
        check(copyChunkGlSnapshot(0, candidateNames, candidateIndices),
            "map B candidate resource snapshot is available");
        check(chunkGlResourcesAreAlive(candidateNames, candidateIndices,
            "map B candidate"), "map B candidate VAO/VBOs and sizes are valid");
        GLint afterVao = 0;
        GLint afterBuffer = 0;
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &afterVao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &afterBuffer);
        check(afterVao == beforeVao && afterBuffer == beforeBuffer,
            "production preparation preserves prior VAO and array-buffer bindings");
        active = automatiaGetActiveChunkCacheForTesting(DEFAULT_PLAYABLE_FLOOR);
        check(active && active->chunks.size() == 2
                && active->chunks[0].vao == oldNames[0],
            "preparing map B does not partially publish over map A");
    }
    check(chunkGlResourcesAreDeleted(candidateNames,
        "discarded map B candidate"),
        "discarding a prepared candidate retires only candidate GL resources");
    active = automatiaGetActiveChunkCacheForTesting(DEFAULT_PLAYABLE_FLOOR);
    check(active && active->chunks.size() == 2
            && active->chunks[0].vao == oldNames[0],
        "discarding map B leaves active map A intact");

    automatiaSetChunkCacheFailureAfterBuildsForTesting(1);
    {
        PreparedChunkCache failedCandidate;
        std::string error;
        const bool prepared = prepareChunkCache(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-failed-map-B", failedCandidate, error);
        check(!prepared && error.find("injected candidate chunk-cache")
                != std::string::npos,
            "injected post-upload candidate preparation failure is reported");
        ChunkGlResourceNames partialNames{};
        GLint partialIndices = 0;
        check(automatiaGetChunkCacheSnapshotCountForTesting() == 1
                && copyChunkGlSnapshot(0, partialNames, partialIndices),
            "failed preparation captured the partially built candidate resources");
        check(chunkGlResourcesAreDeleted(partialNames,
            "failed partial map B candidate"),
            "failed preparation releases partial candidate-only GL resources");
        active = automatiaGetActiveChunkCacheForTesting(DEFAULT_PLAYABLE_FLOOR);
        check(active && active->chunks.size() == 2
                && active->chunks[0].vao == oldNames[0],
            "failed preparation keeps map A published and owned");
        check(chunkGlResourcesAreAlive(oldNames, oldIndices,
            "active map A after candidate failure"),
            "failed preparation does not invalidate active map A GL resources");
        check(glIsVertexArray(context.sentinelVao) == GL_TRUE
                && glIsBuffer(context.sentinelBuffer) == GL_TRUE,
            "failed candidate cleanup preserves unrelated sentinel GL objects");
    }

    {
        PreparedChunkCache preparedB;
        std::string error;
        check(prepareChunkCache(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-published-map-B", preparedB, error),
            "fresh map B candidate preparation succeeds");
        check(preparedB.readyFor(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-published-map-B"),
            "publishable map B receipt matches its exact destination identity");
        check(!preparedB.readyFor(mapB, DEFAULT_PLAYABLE_FLOOR,
            "automatia-gl-map-B"),
            "publishable map B receipt rejects the stale preparation key");
        check(copyChunkGlSnapshot(0, candidateNames, candidateIndices),
            "publishable map B resource snapshot is available");
        check(chunkGlResourcesAreAlive(candidateNames, candidateIndices,
            "publishable map B candidate"),
            "publishable map B resources are live before commit");
        commitPreparedChunkCache(preparedB);
        active = automatiaGetActiveChunkCacheForTesting(DEFAULT_PLAYABLE_FLOOR);
        check(active && active->chunks.size() == 1
                && active->chunks[0].vao == candidateNames[0],
            "cache publication transfers map B resource ownership");
        check(chunkGlResourcesAreAlive(oldNames, oldIndices,
            "retired map A held by token"),
            "old map A resources survive until token retirement");
    }
    check(chunkGlResourcesAreDeleted(oldNames,
        "retired map A cache"),
        "old map A resources retire after the publication token releases them");
    check(chunkGlResourcesAreAlive(candidateNames, candidateIndices,
        "active map B cache"), "published map B resources remain live");
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    clearChunks();
    check(chunkGlResourcesAreDeleted(candidateNames,
        "cleared map B cache"), "cache teardown releases published map B resources");
    return success ? 0 : 1;
#endif
}
}

int main(int argc, char** argv)
{
#if defined(_WIN32)
	if (argc == 3 && std::strcmp(argv[1], "--production-spell-event-data-driver") == 0)
	{
		return runProductionTooltipSpellEventDriver(argv[2], argv[0]);
	}
	if (argc == 4 && std::strcmp(argv[1], "--production-authored-map-restore-startup-driver") == 0)
	{
		return runProductionRestoreStartupDriver(argv[2], argv[0], false, false, argv[3]);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-restore-startup-driver") == 0)
	{
		return runProductionRestoreStartupDriver(argv[2], argv[0]);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-restore-first-tick-driver") == 0)
	{
		return runProductionRestoreStartupDriver(argv[2], argv[0], false, true);
	}
	if (argc == 3 && std::strcmp(argv[1], "--minimal-production-first-tick-driver") == 0)
	{
		return runProductionRestoreStartupDriver(argv[2], argv[0], true, true);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-source-first-tick-driver") == 0)
	{
		return runProductionSourceFirstTickDriver(argv[2], argv[0]);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-source-restore-first-tick-driver") == 0)
	{
		return runProductionSourceRestoreFirstTickEquivalenceDriver(argv[2], argv[0]);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-generated-source-restore-first-tick-driver") == 0)
	{
		return runProductionSourceRestoreFirstTickEquivalenceDriver(argv[2], argv[0], true);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-generated-lightball-restore-driver") == 0)
	{
		return runProductionSourceRestoreFirstTickEquivalenceDriver(
			argv[2], argv[0], true, true);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-generated-multislot-restore-driver") == 0)
	{
		return runProductionSourceRestoreFirstTickEquivalenceDriver(
			argv[2], argv[0], true, false, true);
	}
	if (argc == 3 && std::strcmp(argv[1], "--production-generated-progressed-restore-driver") == 0)
	{
		return runProductionSourceRestoreFirstTickEquivalenceDriver(
			argv[2], argv[0], true, false, false, 3U, 3U, true);
	}
	if (argc == 3 && std::strcmp(argv[1], "--minimal-production-restore-startup-driver") == 0)
	{
		return runProductionRestoreStartupDriver(argv[2], argv[0], true);
	}
    if (argc >= 4 && std::strncmp(argv[1], "--production-", 13) == 0
        && std::strstr(argv[1], "-child") != nullptr)
    {
        return runProductionStartupChild(argc, argv);
    }
#endif
	if (argc == 5 && std::strcmp(argv[1], "--emit-minimal-capsule-child") == 0)
	{
		std::string lightDefinitionError;
		if (!loadMinimalCapsulePlayerTorchDefinition(argv[4], lightDefinitionError))
		{
			std::cerr << "Could not load production LightDef for minimal capsule fixture: "
				<< lightDefinitionError << '\n';
			return 2;
		}
		minimalCapsuleFixtureOutput = std::filesystem::path(argv[2]);
		const bool success = runPlayerStatBindingRoundTrip(true) && failures == 0
			&& std::filesystem::exists(minimalCapsuleFixtureOutput / "manifest.json")
			&& std::filesystem::exists(minimalCapsuleFixtureOutput / "checkpoint.json")
			&& std::filesystem::exists(minimalCapsuleFixtureOutput / "character.json");
		AutomatiaBugCapsule::Json report = {
			{"phase", "minimal_capsule_fixture"}, {"success", success},
			{"fixture", "production_player_stat_graph"},
			{"error", success ? std::string{} : "production-linked graph fixture assertions or capsule serialization failed"}};
		std::ofstream reportFile(argv[3], std::ios::binary | std::ios::trunc);
		if (reportFile) reportFile << report.dump(2) << '\n';
		std::cout << report.dump() << '\n';
		return success ? 0 : 1;
	}
	if (argc > 1)
    {
        if (argc == 2 && std::strcmp(argv[1], "--openal-gain-device") == 0)
        {
#if defined(USE_OPENAL)
            return runOpenAlDeviceBackendRegression(argv[0]);
#else
            std::cerr << "SKIP: this build does not use OpenAL\n";
            return 77;
#endif
        }
        if (argc == 2 && std::strcmp(argv[1], "--render-cache-gl") == 0)
        {
            return runProductionChunkCacheGlRegression();
        }
        if (argc == 2 && std::strcmp(argv[1], "--restore-startup-contract") == 0)
        {
            testCapsuleRestoreRequiresFreshWorld();
            return failures == 0 ? 0 : 1;
        }
        if (argc == 2 && std::strcmp(argv[1], "--candidate-native-restore") == 0)
        {
            testProductionRngRestoreIsAtomic();
            if (failures != 0) return 1;
            const bool completed = runPlayerStatBindingRoundTrip(true);
            return completed && failures == 0 ? 0 : 1;
        }
		if (argc == 2 && std::strcmp(argv[1], "--isolated-startup-binding") == 0)
		{
			testCandidateRuntimeOwnerHandoff();
			testCandidateGateGraphTopology();
			if (!runPlayerStatBindingRoundTrip() || failures != 0) return 1;
			return 0;
		}
		if (argc == 2 && std::strcmp(argv[1], "--candidate-storage-owner") == 0)
		{
			testCandidateRuntimeOwnerHandoff();
			return failures == 0 ? 0 : 1;
		}
		if (argc == 2 && std::strcmp(argv[1], "--real-first-tick-equivalence") == 0)
            return runRealFirstTickEquivalence() ? 0 : 2;
		if (argc == 2 && std::strcmp(argv[1], "--candidate-movement-context") == 0)
        {
			testProductionMovementUsesExplicitCandidateMap();
			return failures == 0 ? 0 : 1;
		}
		if (argc == 2 && std::strcmp(argv[1], "--hud-replay-equivalence") == 0)
		{
			return testProductionHudCallbacksReplayV2Equivalence() ? 0 : 1;
		}
		if (argc == 2 && std::strcmp(argv[1], "--prepared-replay-input") == 0)
		{
			return testPreparedLogicalReplaySnapshot() ? 0 : 1;
		}
        std::cerr << "Unknown test mode\n";
        return 2;
    }
	testFreshMapLightmapBaseClearsStaleBuffers();
	testPairedLightmapDiagnosticReportsFirstExactDifference();
	testNullListNodeDeconstructor();
	testStatFollowerListCopyAndDestruction();
	testDetachedCandidateCannotEnterNonOwningWorldState();
	testDetachedStatConstructionPreservesGlobalRng();
	testCandidateRuntimeOwnerHandoff();
	testCandidateGateGraphTopology();
    testProductionMovementUsesExplicitCandidateMap();
    testCandidateCollisionUsesCandidateUidRegistry();
    testPreparedMapRegistryNodeTransferReadiness();
    testPreparedWorldActivationTileIndex();
	if (!testPreparedLogicalReplaySnapshot())
	{
		std::cerr << "Prepared logical Input replay snapshot regression failed\n";
		return 1;
	}
	if (!testProductionSdlKeyboardDispatchBoundary())
	{
		std::cerr << "Production SDL keyboard dispatch boundary regression failed\n";
		return 1;
	}
	if (!testProductionHudCallbacksReplayV2Equivalence())
	{
		std::cerr << "Production HUD callback replay-v2 equivalence regression failed\n";
		return 1;
	}
    if (!runPlayerStatBindingRoundTrip() || failures != 0)
    {
        std::cerr << "Production Player/Stat binding regression failed: "
            << failures << " assertion(s)\n";
        return 1;
    }
    std::cout << "Production Player/Stat candidate binding regression passed\n";
    return 0;
}
