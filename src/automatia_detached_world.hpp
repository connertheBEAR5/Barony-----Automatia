#pragma once

#include <cstdint>
#include <memory>
#include <string>

class BaronyRNG;
#include <array>
#include <unordered_map>
#include <vector>

#include "automatia_bug_capsule.hpp"
#include "playable_z.hpp"
#include "procedural_room.hpp"
#include "room_group.hpp"
#include "world_instance.hpp"

struct map_t;
struct list_t;
class Entity;
class Item;
class Player;
class Stat;
class PreparedWorldActivationPlan;
class WorldState;

enum class AutomatiaDetachedConstructionFailurePoint
{
    None,
    GeometryAllocation,
    EntityListInsertion,
    EntityUidAllocation,
    EntityRegistryInsertion,
    ItemAllocation,
    ItemListInsertion
};

namespace AutomatiaDetachedWorld
{
struct LightmapAccumulatorView
{
	std::uint32_t playerViewIndex = 0;
	std::vector<std::uint32_t> rawComponents;
	std::vector<std::uint32_t> smoothedComponents;
};

struct LightmapAccumulatorBuffer
{
	PlayableFloorId floorId = DEFAULT_PLAYABLE_FLOOR;
	std::vector<LightmapAccumulatorView> views;
};

struct LightmapFloorBinding
{
	PlayableFloorId floorId = DEFAULT_PLAYABLE_FLOOR;
	PlayableFloorId accumulatorFloorId = DEFAULT_PLAYABLE_FLOOR;
};

struct LightmapAccumulatorState
{
	bool present = false;
	std::string mapInstance;
	std::uint32_t width = 0;
	std::uint32_t height = 0;
	std::vector<LightmapFloorBinding> floorBindings;
	std::vector<LightmapAccumulatorBuffer> buffers;
};

struct CoreMapGeometry
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t skybox = 0;
    std::uint32_t numLayers = 0;
    std::array<std::int32_t, 16> flags{};
    std::string name;
    std::string author;
    std::string filename;
    std::vector<std::int32_t> tiles;
    std::unordered_map<std::int32_t, std::uint32_t> tileAttributes;
    std::vector<PlayableFloorData> floors;
    bool hasTrapExclusions = false;
    bool hasMonsterExclusions = false;
    bool hasLootExclusions = false;
    std::vector<std::uint8_t> trapExclusions;
    std::vector<std::uint8_t> monsterExclusions;
    std::vector<std::uint8_t> lootExclusions;
    bool ambienceEnabled = false;
    bool ambienceLoop = true;
    std::uint8_t ambienceVolume = 100;
    std::uint16_t ambienceFadeInMilliseconds = 0;
    std::uint16_t ambienceFadeOutMilliseconds = 0;
    std::string ambienceResource;
    bool ambientLightEnabled = false;
    std::uint8_t ambientLightRed = 0;
    std::uint8_t ambientLightGreen = 0;
    std::uint8_t ambientLightBlue = 0;
    std::vector<std::int32_t> liquidSfxPlayedTiles;
    AuthoredRoomGroupCollection roomGroups{};
    ProceduralRoomDefinition proceduralRoom{};
	LightmapAccumulatorState lightmapAccumulators;
};

struct EntityRegistrationContext
{
    map_t* ownerMap = nullptr;
    list_t* entityList = nullptr;
    list_t* creatureList = nullptr;
    std::uint32_t* nextEntityUid = nullptr;
    std::uint32_t* nextItemUid = nullptr;
    bool (*failAt)(void*, AutomatiaDetachedConstructionFailurePoint) = nullptr;
    void* failureContext = nullptr;
};

// Captures the supported canonical Player projection from actual production
// Player/Stat/Entity objects. This is a bounded projection, not full Player
// gameplay-state serialization.
bool capturePlayerRuntimeProjection(const Player& player, const Stat& stats,
	AutomatiaEvidence::PlayerState& result, std::string& error);
// Captures the bounded pointer-free active magic-effect Spell graph owned by a
// non-player Stat. Unsupported sustain/global-list aliases fail closed.
bool captureNonPlayerStatActiveSpellProjection(const Stat& stats,
	std::vector<AutomatiaEvidence::ActiveSpellState>& spells,
	std::uint64_t& sourceCount, bool& truncated, std::string& error);
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
// Test seam for the isolated Stat-value constructor. It does not attach a Stat
// to an Entity, add an owner child node, or authorize runtime restoration. The
// optional flag injects a failure after ownership assembly to verify rollback.
bool restoreNonPlayerStatProjectionForTesting(
	const AutomatiaEvidence::NonPlayerStatProjection& projection,
	std::unique_ptr<Stat>& restored, std::string& error,
	bool failBeforePublication = false);
// Test seam for validating an owner-bound wire DTO through the existing
// detached Stat builder. It verifies the live Entity UID and strict wire
// decoding but does not attach the Stat or authorize native graph restoration.
bool restoreOwnedStatWireV1ForTesting(
	const AutomatiaEvidence::OwnedStatWireV1& wire, const Entity& owner,
	std::unique_ptr<Stat>& restored, std::string& error,
	bool failBeforePublication = false);
#endif

class ScopedEntityRegistrationContext
{
public:
    explicit ScopedEntityRegistrationContext(EntityRegistrationContext& context);
    ~ScopedEntityRegistrationContext();
    ScopedEntityRegistrationContext(const ScopedEntityRegistrationContext&) = delete;
    ScopedEntityRegistrationContext& operator=(const ScopedEntityRegistrationContext&) = delete;

private:
    EntityRegistrationContext* previous = nullptr;
};

EntityRegistrationContext* registrationContextFor(list_t* entityList);

// Independently owns bounded map geometry and the lists/registries used by a
// detached candidate. It deliberately does not register in WorldState, swap
// global map pointers, or alter global entity/item allocators.
class CandidateMap
{
public:
    CandidateMap(const std::string& identity, std::uint32_t firstEntityUid = 1,
        std::uint32_t firstItemUid = 1);
    ~CandidateMap();
    CandidateMap(const CandidateMap&) = delete;
    CandidateMap& operator=(const CandidateMap&) = delete;
    CandidateMap(CandidateMap&&) noexcept;
    CandidateMap& operator=(CandidateMap&&) noexcept;

    bool initializeGeometry(std::uint32_t width, std::uint32_t height,
        std::string& error);
    // Reconstructs the explicitly bounded core geometry projection into an
    // empty candidate. This does not activate the map or restore unrelated
    // runtime context.
    bool restoreCoreGeometry(CoreMapGeometry geometry, std::string& error);
    // Reconstructs a complete bounded runtime-graph payload, including its
    // geometry, explicit Entity/creature-list ownership and registration order,
    // and registered Entity/Item graph into a staged candidate.
    // The current candidate is replaced only after the staged candidate validates.
    bool restoreRuntimeGraph(const AutomatiaBugCapsule::Json& payload,
        const std::string& expectedMapInstance, std::string& error);
    // Restores the same registered graph together with the canonical Player
    // runtime state already captured in checkpoint v2. Player state remains
    // candidate-owned and does not mutate global players[] bindings.
    bool restoreRuntimeGraph(const AutomatiaBugCapsule::Json& payload,
        const AutomatiaBugCapsule::Json& fullRuntimeState,
        const std::string& expectedMapInstance, std::string& error);
    Entity* createEntity(std::int32_t sprite, bool creature,
        std::string& error);
    Item* createItem(std::string& error);
    bool validate(std::string& error) const;
    // Call only after initGame() has rebuilt production Spell registries.
    // Candidate reconstruction itself is pointer-free and may occur earlier.
    bool validateRuntimeCallbackBindings(std::string& error) const;

    const std::string& identity() const;
    const map_t& map() const;
    const list_t& entities() const;
    const list_t& creatures() const;
    const list_t& inventory() const;
    const list_t& equipment() const;
    const AutomatiaEvidence::PlayerState* playerState() const;
    const AutomatiaEvidence::PlayerState* playerState(std::int32_t slot) const;
    const Player* productionPlayer() const;
    const Player* productionPlayer(std::int32_t slot) const;
    const Stat* productionStat() const;
    const Stat* productionStat(std::int32_t slot) const;
    std::vector<std::int32_t> playerSlots() const;
    bool rngStreamsReady() const;
    const BaronyRNG* rngStream(const std::string& name) const;
    std::uint32_t nextEntityUid() const;
    std::uint32_t nextItemUid() const;

    // Test-only deterministic failures at ownership boundaries. Production
    // builds do not expose this setter.
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
	void setFailurePoint(AutomatiaDetachedConstructionFailurePoint point);
#endif

private:
    friend class ::PreparedWorldActivationPlan;
    friend class ::WorldState;
    friend class StagedCandidateMapOwner;
    bool validateActiveWorld(std::string& error) const;
    bool validateImpl(std::string& error, bool activeWorld) const;
    bool validateChanneledSpellPublication(bool activeWorld,
        std::string& error) const;
    bool channeledSpellListsArePublished() const noexcept;
	bool publishChanneledSpellLists(std::string& error);
	void restoreChanneledSpellLists() noexcept;
    bool restoreRuntimeLightsForActivation(std::string& error);
	// Installs the exact captured raw and smoothed map lightmap accumulators after
	// production Light fields have been reconstructed on the candidate map.
	bool restoreLightmapAccumulatorsForActivation(std::string& error);
	const LightmapAccumulatorState* lightmapAccumulatorState() const noexcept;
	bool rollbackRuntimeLightsForActivation() noexcept;
	void commitRuntimeLightsForActivation() noexcept;
	bool runtimeLightsCommitted() const noexcept;
	map_t& mapForActivation();
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// A validated candidate whose complete map/entity/Item/Player/Stat graph is
// retained as one move-only lifetime unit. This is an ownership primitive,
// not permission to bind the candidate into WorldState or engine globals.
class CandidateRuntimeOwner
{
public:
	CandidateRuntimeOwner() = default;
	CandidateRuntimeOwner(const CandidateRuntimeOwner&) = delete;
	CandidateRuntimeOwner& operator=(const CandidateRuntimeOwner&) = delete;
	CandidateRuntimeOwner(CandidateRuntimeOwner&&) noexcept = default;
	CandidateRuntimeOwner& operator=(CandidateRuntimeOwner&&) noexcept = default;

	static bool adopt(std::unique_ptr<CandidateMap>& candidate,
		CandidateRuntimeOwner& owner, std::string& error);
	const CandidateMap* get() const noexcept { return candidate.get(); }
	// Borrow candidate production objects only while this owner remains alive.
	// These accessors intentionally do not publish pointers to engine globals.
    const map_t* map() const noexcept;
    const Player* player() const noexcept;
    const Player* player(std::int32_t slot) const noexcept;
    const Stat* stats() const noexcept;
    const Stat* stats(std::int32_t slot) const noexcept;
	bool validate(std::string& error) const;
	explicit operator bool() const noexcept { return static_cast<bool>(candidate); }
	void reset() noexcept { candidate.reset(); }

private:
	std::unique_ptr<CandidateMap> candidate;
};

// Holds a candidate graph after moving its map_t payload into a distinct,
// stable storage object. The candidate's embedded lists, Player, Stat, and
// Entity/Item ownership remain retained by the same lifetime root. This is a
// staging/rollback primitive only: it does not register or activate a map.
class StagedCandidateMapOwner
{
public:
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    enum class FailurePoint
    {
        None,
        MapStorageAllocation
    };
#endif

    StagedCandidateMapOwner() = default;
    ~StagedCandidateMapOwner();
    StagedCandidateMapOwner(StagedCandidateMapOwner&& other) noexcept;
    StagedCandidateMapOwner& operator=(StagedCandidateMapOwner&& other) noexcept;
    StagedCandidateMapOwner(const StagedCandidateMapOwner&) = delete;
    StagedCandidateMapOwner& operator=(const StagedCandidateMapOwner&) = delete;

    static bool stage(CandidateRuntimeOwner& source,
        StagedCandidateMapOwner& destination, std::string& error);
    bool restore(CandidateRuntimeOwner& destination, std::string& error);
    // Reversibly exchanges the candidate's map payload with another map_t.
    // The other map object must outlive this owner, and this operation alone
    // does not register the map, stage startup services, or authorize updates.
    // Call rollbackPayloadForTransaction() before teardown or restoring the
    // original CandidateRuntimeOwner.
    bool exchangePayloadForTransaction(map_t& other, std::string& error);
    // Moves the displaced pre-transaction map payload out of this owner's
    // stable storage into a caller-owned, preallocated empty map_t. The
    // candidate remains at its transaction target and can still be rolled back.
    bool moveDisplacedPayloadForTransaction(map_t& destination,
        std::string& error);
    // Returns an active candidate payload to this owner's stable staging map.
    // The caller must publish the displaced ordinary map only after this succeeds.
    bool returnPayloadToStagingForTransaction(map_t& activeMap,
        std::string& error);
    bool rollbackPayloadForTransaction() noexcept;
    void reset() noexcept;
    const map_t* map() const noexcept { return candidatePayloadLocation; }
	const CandidateMap* candidate() const noexcept { return runtimeOwner.get(); }
	const Player* player() const noexcept { return runtimeOwner.player(); }
	const Player* player(std::int32_t slot) const noexcept
	{
		return runtimeOwner.player(slot);
	}
	const Stat* stats() const noexcept { return runtimeOwner.stats(); }
	const Stat* stats(std::int32_t slot) const noexcept
	{
		return runtimeOwner.stats(slot);
	}
    bool validate(std::string& error) const;
    // Post-update audit for a graph already activated in production. This
    // accepts only explicitly supported runtime-owned additions and mutable
    // simulation state; reconstruction preflight remains strict.
    bool validateActiveWorld(std::string& error) const;
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    void setFailurePointForTesting(FailurePoint point) noexcept
    {
        failurePoint = point;
    }
#endif
    explicit operator bool() const noexcept
    {
        return mapStorage != nullptr && candidatePayloadLocation != nullptr
            && static_cast<bool>(runtimeOwner);
    }

private:
    friend class ::WorldState;
    CandidateMap* candidateForWorldState() noexcept;
    CandidateRuntimeOwner runtimeOwner;
    std::unique_ptr<map_t> mapStorage;
    map_t* candidatePayloadLocation = nullptr;
    bool originalTargetDetachedCandidateOwned = false;
    bool displacedPayloadAvailable = false;
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    FailurePoint failurePoint = FailurePoint::None;
#endif
};

// Production startup preflight for a version-2 checkpoint. Reconstructs the
// captured graph, Player/Stat/Items, floors, and RNG in isolated ownership
// before any bootstrap world mutation. It does not publish a playable world.
bool prepareCheckpointCandidate(const AutomatiaBugCapsule::Json& runtimeState,
    const std::string& expectedMapInstance,
    std::unique_ptr<CandidateMap>& candidate, std::string& error);
}
