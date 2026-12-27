/*-------------------------------------------------------------------------------

    BARONY AUTOMATIA
    File: world_state.hpp
    Desc: Runtime registry and migration boundary for divergent map instances.

-------------------------------------------------------------------------------*/

#pragma once

#include "party_manager.hpp"
#include "world_instance.hpp"
#include "playable_z.hpp"
#include "vertical_navigation.hpp"
#include "prng.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct map_t;
struct list_t;
class Entity;
class Player;
class Stat;
class PreparedWorldActivationPlan;
class CandidatePathRuntimeBinding;
class PreparedMapVisibilityState;
struct MapInstanceVisualState;
namespace AutomatiaDetachedWorld
{
class CandidateMap;
class CandidateRuntimeOwner;
class StagedCandidateMapOwner;
}

struct MapInstance
{
    WorldInstanceIdentity identity;
    map_t* loadedMap = nullptr;
    std::int32_t* tiles = nullptr;
    list_t* entities = nullptr;
    list_t* creatures = nullptr;
    list_t* worldUI = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<PlayableFloorId> playableFloors{DEFAULT_PLAYABLE_FLOOR};
    VerticalNavigationGraph verticalNavigation;
    std::int32_t dungeonLevel = 0;
    std::uint32_t mapSeed = 0;
    std::uint32_t nextEntityUid = 1;
    std::uint32_t mapLoadEntityUidStart = 1;
    std::uint32_t runtimeEntityUidStart = 1;
    int* groundedPathMap = nullptr;
    int* flyingPathMap = nullptr;
    int pathMapZone = 1;
    bool* shopArea = nullptr;
    int monsterCount = 0;
    int minotaurLevel = 0;
    MapInstanceVisualState* visualState = nullptr;
    std::unordered_set<int> playersPresent;
    std::unordered_map<int, Entity*> playerEntities;
    std::uint64_t nextPersistentId = 1;
    std::uint64_t simulationTick = 0;
    bool dirty = false;
    bool simulationActive = false;
    bool runtimeInitialized = false;
    bool secretLevel = false;
    bool darkMap = false;
    std::array<BaronyRNG::State, 5> runtimeRngStreams{};
    bool runtimeRngStreamsReady = false;

    std::string key() const
    {
        return identity.key();
    }
};

struct MapInstanceSummary
{
    WorldInstanceIdentity identity;
    std::vector<int> playersPresent;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<PlayableFloorId> playableFloors{DEFAULT_PLAYABLE_FLOOR};
    std::int32_t dungeonLevel = 0;
    std::uint32_t mapSeed = 0;
    std::uint32_t nextEntityUid = 1;
    bool hasGroundedPathMap = false;
    bool hasFlyingPathMap = false;
    bool hasShopArea = false;
    std::uint64_t nextPersistentId = 1;
    std::uint64_t simulationTick = 0;
    bool loaded = false;
    bool dirty = false;
    bool simulationActive = false;
    bool runtimeInitialized = false;
    bool secretLevel = false;
    bool darkMap = false;
    bool ownedStorage = false;
};

class WorldState
{
public:
    WorldState();
    ~WorldState();
    // Pins a retained candidate while isolated startup code borrows its
    // production graph. Releasing/removing the owner is refused until this
    // scope ends, so teardown cannot invalidate borrowed Player/Stat/map refs.
    class CandidateStartupBinding
    {
    public:
        CandidateStartupBinding() = default;
        ~CandidateStartupBinding();
        CandidateStartupBinding(CandidateStartupBinding&& other) noexcept;
        CandidateStartupBinding& operator=(CandidateStartupBinding&& other) noexcept;
        CandidateStartupBinding(const CandidateStartupBinding&) = delete;
        CandidateStartupBinding& operator=(const CandidateStartupBinding&) = delete;
        explicit operator bool() const noexcept { return owner != nullptr; }
        const map_t* map() const noexcept;
        const list_t* entities() const noexcept;
        const list_t* creatures() const noexcept;
        const list_t* worldUI() const noexcept;
        const Entity* entity(std::uint32_t uid) const noexcept;
        const AutomatiaDetachedWorld::CandidateMap* candidate() const noexcept;
        const class Player* player() const noexcept;
        const class Stat* stats() const noexcept;
        bool prepareIsolatedTileIndex(PreparedWorldActivationPlan& plan,
            const map_t& activeMap, std::string& error) const;
        // Exchanges only the recorded global Player/Stat slot after verifying
        // it has not changed since candidate preflight. reset() restores the
        // displaced pointers before releasing the candidate lifetime lease.
        bool publishPlayerStatBinding(std::string& error);
        void reset() noexcept;
    private:
        friend class WorldState;
        struct PlayerStatSlotBinding
        {
            int slot = -1;
            class Player* previousPlayer = nullptr;
            class Stat* previousStats = nullptr;
            class Player* candidatePlayer = nullptr;
            class Stat* candidateStats = nullptr;
        };
        explicit CandidateStartupBinding(
            std::shared_ptr<AutomatiaDetachedWorld::CandidateRuntimeOwner> owner,
            std::vector<PlayerStatSlotBinding> playerStatSlots) noexcept;
        void detachPlayerStatBinding() noexcept;
        std::shared_ptr<AutomatiaDetachedWorld::CandidateRuntimeOwner> owner;
        std::vector<PlayerStatSlotBinding> playerStatSlots;
        bool playerStatPublished = false;
    };

    // Pins a candidate after its graph has moved into stable map storage.
    // WorldState::clear() refuses while this lease is alive.
    class CandidateStorageBinding
    {
    public:
        CandidateStorageBinding() = default;
        ~CandidateStorageBinding() = default;
        CandidateStorageBinding(CandidateStorageBinding&&) noexcept = default;
        CandidateStorageBinding& operator=(CandidateStorageBinding&&) noexcept = default;
        CandidateStorageBinding(const CandidateStorageBinding&) = delete;
        CandidateStorageBinding& operator=(const CandidateStorageBinding&) = delete;
        explicit operator bool() const noexcept { return static_cast<bool>(owner); }
        const map_t* map() const noexcept;
        const AutomatiaDetachedWorld::CandidateMap* candidate() const noexcept;
        bool validate(std::string& error) const;
        void reset() noexcept { owner.reset(); }
    private:
        friend class WorldState;
        explicit CandidateStorageBinding(
            std::shared_ptr<AutomatiaDetachedWorld::StagedCandidateMapOwner> owner)
            : owner(std::move(owner)) {}
        std::shared_ptr<AutomatiaDetachedWorld::StagedCandidateMapOwner> owner;
    };

    // Retains a validated detached runtime graph in WorldState without making
    // it an active or discoverable map instance. This is a lifetime registry,
    // not world publication or simulation permission.
    bool retainCandidate(AutomatiaDetachedWorld::CandidateRuntimeOwner& owner);
    bool bindCandidateForIsolatedStartup(const map_t& candidateMap,
        CandidateStartupBinding& binding, std::string& error);
    // Moves a detached candidate out of the WorldState lifetime registry once
    // all startup borrows have ended. This supports staged handoff across world
    // reset without publishing the candidate into instances or engine globals.
    bool takeCandidate(const map_t& candidateMap,
        AutomatiaDetachedWorld::CandidateRuntimeOwner& owner, std::string& error);
    // Moves a retained detached graph into stable map storage owned by this
    // WorldState. This is pre-activation staging only and does not publish or
    // register the map as an instance.
    bool stageCandidateStorageForActivation(const map_t& candidateMap,
        CandidateStorageBinding& binding, std::string& error);
    bool stageCandidatePathRuntime(const map_t& stagedMap,
        std::unique_ptr<CandidatePathRuntimeBinding>& binding,
        std::string& error);
    bool releaseStagedCandidate(const map_t& stagedMap) noexcept;
    bool ownsStagedCandidate(const map_t& stagedMap) const noexcept;
    const AutomatiaDetachedWorld::CandidateMap* stagedCandidate(
        const map_t& stagedMap) const noexcept;
    bool releaseCandidate(const map_t& candidateMap) noexcept;
    bool ownsCandidate(const map_t& candidateMap) const noexcept;
    const AutomatiaDetachedWorld::CandidateMap* retainedCandidate(
        const map_t& candidateMap) const noexcept;
    bool bindMap(
        map_t& loadedMap,
        const std::string& mapFile,
        const std::string& instanceId
    );
    // Registers stable candidate storage as a retained inactive instance.
    // activate() may publish it only after a matching candidate path-runtime
    // binding has been staged and all publication services have passed preflight.
    bool registerStagedCandidateInstance(map_t& stagedMap,
        WorldInstanceIdentity identity, std::string& error,
        std::uint64_t simulationTick = 0);
    bool unregisterStagedCandidateInstance(const map_t& stagedMap) noexcept;
    // Reassigns one existing instance to a distinct temporary identity while
    // preserving its map storage, runtime references, occupants, and metadata.
    // Used to make room for an authoritative staged candidate with the same
    // canonical identity. Calling it with the original identity restores the
    // instance key after a rejected candidate handoff.
    bool rekeyInstanceForCandidateActivation(
        const std::string& currentKey,
        WorldInstanceIdentity replacementIdentity,
        std::string& error);
    bool bindLegacyMap(map_t& loadedMap, const std::string& mapFile);
    bool registerUnloadedInstance(const MapInstanceSummary& summary);
    bool releaseMap(map_t& loadedMap);
    bool unloadEmptyInstance(const std::string& canonicalKey);
    bool loadDetachedMap(
        const std::string& filePath,
        const std::string& mapFile,
        const std::string& instanceId,
        std::string& error
    );
    bool loadDetachedGeneratedLevel(
        const WorldInstanceIdentity& identity,
        std::int32_t dungeonLevel,
        std::uint32_t seed,
        bool secretTrack,
        std::string& error
    );
    bool activate(const std::string& canonicalKey);
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    enum class ActivationFailurePoint
    {
        None,
        AfterCandidateServicesPublished,
        AfterRuntimeLightsRestored,
        AfterRetainedVisibilityTransferred,
        StaleCandidatePlayerBindingBeforeCommit
    };
    void setActivationFailurePointForTesting(
        ActivationFailurePoint point) noexcept;
#endif
    const MapInstance* activeInstance() const;
    MapInstance* activeInstance();
    const WorldInstanceIdentity* activeIdentity() const;
    const MapInstance* find(const std::string& canonicalKey) const;
    MapInstance* find(const std::string& canonicalKey);
    const MapInstance* instanceFor(const map_t& loadedMap) const;
    MapInstance* instanceFor(map_t& loadedMap);
    map_t* mapForEntities(const list_t* entities) const;
    Entity* playerEntityFor(const std::string& canonicalKey, int playerIndex) const;
    const WorldInstanceIdentity* identityFor(const map_t& loadedMap) const;
    bool placePlayer(int playerIndex, const map_t& loadedMap);
    void removePlayer(int playerIndex);
    bool playerSharesInstance(int playerIndex, const map_t& loadedMap) const;
    bool playerSharesActiveInstance(int playerIndex) const;
    bool markRuntimeInitialized(map_t& loadedMap);
    bool rebuildVerticalNavigation(map_t& loadedMap);
    void refreshActiveContext();
    std::size_t instanceCount() const;
    std::vector<std::string> occupiedLoadedInstanceKeys() const;
    void occupiedLoadedInstanceKeys(std::vector<std::string>& keys) const;
    std::vector<MapInstanceSummary> instanceSummaries() const;
    AutomatiaParty::PartyManager& partyManager();
    const AutomatiaParty::PartyManager& partyManager() const;
    // Clear ordinary world registrations and unbound candidates. A candidate
    // held by an isolated startup lease remains retained until that lease ends.
    bool clear();

private:
    std::unordered_map<std::string, MapInstance> instances;
    std::unordered_map<const map_t*, std::string> loadedMaps;
    std::unordered_map<std::string, std::uint64_t> revisionCounters;
    std::unordered_set<map_t*> ownedMapStorage;
    std::unordered_map<const map_t*,
        std::shared_ptr<AutomatiaDetachedWorld::CandidateRuntimeOwner>> candidateOwners;
    std::unordered_map<const map_t*,
        std::shared_ptr<AutomatiaDetachedWorld::StagedCandidateMapOwner>>
        stagedCandidateOwners;
    std::unordered_map<const map_t*,
        std::unique_ptr<CandidatePathRuntimeBinding>> stagedCandidatePathRuntime;
    std::unordered_map<const map_t*,
        std::unique_ptr<PreparedMapVisibilityState>> stagedCandidateVisibility;
    struct ActiveStagedCandidatePublication
    {
        struct PlayerStatSlotBinding
        {
            int slot = -1;
            Player* previousPlayer = nullptr;
            Stat* previousStats = nullptr;
            Player* candidatePlayer = nullptr;
            Stat* candidateStats = nullptr;
            Entity* candidateEntity = nullptr;
            std::uint32_t candidateEntityUid = 0;
        };
        const map_t* stagedStorage = nullptr;
        map_t* displacedStorage = nullptr;
        std::string displacedIdentity;
        std::vector<PlayerStatSlotBinding> playerStatBindings;
        std::array<BaronyRNG::State, 5> displacedRngStreams{};
        std::vector<Player*> displacedPlayers;
        std::vector<Entity*> displacedPlayerEntities;
        std::unique_ptr<CandidatePathRuntimeBinding> pathRuntime;
        std::unique_ptr<PreparedMapVisibilityState> visibilityState;
    };
    std::unique_ptr<ActiveStagedCandidatePublication>
        activeStagedCandidatePublication;
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    ActivationFailurePoint activationFailurePoint = ActivationFailurePoint::None;
#endif
    AutomatiaParty::PartyManager persistentPartyManager;
    std::string activeKey;
    bool detachedGeneratedLoadInProgress = false;
};

extern WorldState worldState;
