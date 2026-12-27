/*-------------------------------------------------------------------------------

    BARONY AUTOMATIA
    File: world_state.cpp
    Desc: Runtime registry and migration boundary for divergent map instances.

-------------------------------------------------------------------------------*/

#include "world_state.hpp"
#include "automatia_detached_world.hpp"
#include "automatia_entity_deletion_diagnostics.hpp"
#include "automatia_world_activation.hpp"
#include "world_state_storage.hpp"

#include "entity.hpp"
#include "draw.hpp"
#include "engine/audio/sound.hpp"
#include "files.hpp"
#include "game.hpp"
#include "light.hpp"
#include "main.hpp"
#include "paths.hpp"
#include "player.hpp"
#include "stat.hpp"

#include <algorithm>
#include <limits>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <utility>
#include <vector>

WorldState::WorldState() = default;
WorldState::~WorldState() = default;

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
void WorldState::setActivationFailurePointForTesting(
    const ActivationFailurePoint point) noexcept
{
    activationFailurePoint = point;
}
#endif

WorldState worldState;

struct MapInstanceVisualState
{
    list_t lights{};
    std::vector<vec4_t> lightmap[MAXPLAYERS + 1];
    std::vector<vec4_t> lightmapSmoothed[MAXPLAYERS + 1];
    AdditionalPlayableFloorLightmaps additionalPlayableFloorLightmaps;
};

namespace
{
constexpr std::array<const char*, 5> worldRngStreamNames{{
    "local", "net", "map", "map_server", "map_sequence"
}};

std::array<BaronyRNG*, worldRngStreamNames.size()> productionRngStreams()
{
    return {{&local_rng, &net_rng, &map_rng, &map_server_rng,
        &map_sequence_rng}};
}

void retireUnaliasedPathMaps(
    int* oldGrounded, int* oldFlying,
    const MapInstance& retainedInstance,
    int* replacementGrounded, int* replacementFlying,
    int* additionallyRetainedGrounded = nullptr,
    int* additionallyRetainedFlying = nullptr) noexcept
{
    const auto isRetained = [&](const int* pathMap) noexcept {
        return pathMap == retainedInstance.groundedPathMap
            || pathMap == retainedInstance.flyingPathMap
            || pathMap == replacementGrounded
            || pathMap == replacementFlying
            || pathMap == additionallyRetainedGrounded
            || pathMap == additionallyRetainedFlying;
    };
    if (oldGrounded && !isRetained(oldGrounded))
    {
        std::free(oldGrounded);
    }
    if (oldFlying && oldFlying != oldGrounded && !isRetained(oldFlying))
    {
        std::free(oldFlying);
    }
}

std::array<BaronyRNG::State, worldRngStreamNames.size()>
snapshotProductionRngStreams()
{
    std::array<BaronyRNG::State, worldRngStreamNames.size()> result{};
    const auto streams = productionRngStreams();
    for (std::size_t index = 0; index < streams.size(); ++index)
    {
        result[index] = streams[index]->snapshot();
    }
    return result;
}

bool candidateRngStreams(const AutomatiaDetachedWorld::CandidateMap& candidate,
    std::array<BaronyRNG::State, worldRngStreamNames.size()>& result)
{
    for (std::size_t index = 0; index < worldRngStreamNames.size(); ++index)
    {
        const BaronyRNG* const stream =
            candidate.rngStream(worldRngStreamNames[index]);
        if (!stream)
        {
            return false;
        }
        result[index] = stream->snapshot();
    }
    return true;
}

bool validateRngStreams(
    const std::array<BaronyRNG::State, worldRngStreamNames.size()>& states)
{
    for (const BaronyRNG::State& state : states)
    {
        BaronyRNG probe;
        if (!probe.restore(state))
        {
            return false;
        }
    }
    return true;
}

void publishRngStreams(
    const std::array<BaronyRNG::State, worldRngStreamNames.size()>& states) noexcept
{
    const auto streams = productionRngStreams();
    for (std::size_t index = 0; index < streams.size(); ++index)
    {
        (void)streams[index]->restore(states[index]);
    }
}

bool ensureVisualState(MapInstance& instance)
{
    if (!instance.visualState)
    {
        instance.visualState = new (std::nothrow) MapInstanceVisualState;
    }
    return instance.visualState != nullptr;
}

void rebindListNodes(list_t& list)
{
    for (node_t* node = list.first; node; node = node->next)
    {
        node->list = &list;
    }
}

void swapActiveVisualState(MapInstanceVisualState& state)
{
    using std::swap;
    swap(light_l, state.lights);
    rebindListNodes(light_l);
    rebindListNodes(state.lights);
    for (int index = 0; index < MAXPLAYERS + 1; ++index)
    {
        lightmaps[index].swap(state.lightmap[index]);
        lightmapsSmoothed[index].swap(state.lightmapSmoothed[index]);
    }
    swapAdditionalPlayableFloorLightmaps(
        state.additionalPlayableFloorLightmaps);
}

void ensureActiveLightmapDimensions(const map_t& loadedMap)
{
    const std::size_t lightmapSize =
        lightmapSize3D(loadedMap.width, loadedMap.height);
    const std::size_t smoothedSize =
        lightmapSmoothedSize3D(loadedMap.width, loadedMap.height);
    for (int index = 0; index < MAXPLAYERS + 1; ++index)
    {
        if (lightmaps[index].size() != lightmapSize)
        {
            lightmaps[index].assign(lightmapSize, vec4_t{});
        }
        if (lightmapsSmoothed[index].size() != smoothedSize)
        {
            lightmapsSmoothed[index].assign(smoothedSize, vec4_t{});
        }
    }
    for (const PlayableFloorData& floor : loadedMap.playableFloors.floors)
    {
        if (floor.id == DEFAULT_PLAYABLE_FLOOR)
        {
            continue;
        }
        for (int index = 0; index < MAXPLAYERS + 1; ++index)
        {
            (void)lightmapForPlayableFloor(
                index, floor.id, loadedMap.width, loadedMap.height);
            (void)lightmapSmoothedForPlayableFloor(
                index, floor.id, loadedMap.width, loadedMap.height);
        }
    }
}

void destroyVisualState(MapInstanceVisualState* state)
{
    if (!state)
    {
        return;
    }
    // Detached lights cannot run lightDeconstructor because it subtracts from
    // whichever legacy lightmap happens to be active. Release their private
    // allocations directly before freeing the list nodes.
    for (node_t* node = state->lights.first; node; node = node->next)
    {
        light_t* light = static_cast<light_t*>(node->element);
        if (light)
        {
            std::free(light->tiles);
            light->tiles = nullptr;
            std::free(light);
            node->element = nullptr;
        }
    }
    list_FreeAll(&state->lights);
    delete state;
}

void refreshRuntimeReferences(MapInstance& instance)
{
    if (!instance.loadedMap)
    {
        instance.tiles = nullptr;
        instance.entities = nullptr;
        instance.creatures = nullptr;
        instance.worldUI = nullptr;
        instance.width = 0;
        instance.height = 0;
        instance.playableFloors.assign(1, DEFAULT_PLAYABLE_FLOOR);
        instance.verticalNavigation.clear(instance.key());
        return;
    }

    instance.tiles = instance.loadedMap->tiles;
    instance.entities = instance.loadedMap->entities;
    instance.creatures = instance.loadedMap->creatures;
    instance.worldUI = instance.loadedMap->worldUI;
    instance.width = instance.loadedMap->width;
    instance.height = instance.loadedMap->height;
    (void)rebuildVerticalNavigationGraphFromMap(
        instance.verticalNavigation, instance.key(), *instance.loadedMap);
    instance.playableFloors.clear();
    instance.playableFloors.reserve(instance.loadedMap->playableFloors.floors.size());
    for (const PlayableFloorData& floor : instance.loadedMap->playableFloors.floors)
    {
        instance.playableFloors.push_back(floor.id);
    }
    if (instance.playableFloors.empty())
    {
        instance.playableFloors.push_back(DEFAULT_PLAYABLE_FLOOR);
    }
}

void captureLegacySimulationContext(MapInstance& instance)
{
    instance.dungeonLevel = currentlevel;
    instance.mapSeed = mapseed;
    instance.nextEntityUid = entity_uids;
    instance.groundedPathMap = pathMapGrounded;
    instance.flyingPathMap = pathMapFlying;
    instance.pathMapZone = ::pathMapZone;
    instance.shopArea = shoparea;
    instance.monsterCount = nummonsters;
    instance.minotaurLevel = minotaurlevel;
    instance.secretLevel = secretlevel;
    instance.darkMap = darkmap;
}

void applyLegacySimulationContext(
    const MapInstance& instance, const bool applyPathMaps = true) noexcept
{
    currentlevel = instance.dungeonLevel;
    mapseed = instance.mapSeed;
    entity_uids = instance.nextEntityUid;
    if (applyPathMaps)
    {
        pathMapGrounded = instance.groundedPathMap;
        pathMapFlying = instance.flyingPathMap;
        ::pathMapZone = instance.pathMapZone;
    }
    shoparea = instance.shopArea;
    nummonsters = instance.monsterCount;
    minotaurlevel = instance.minotaurLevel;
    secretlevel = instance.secretLevel;
    darkmap = instance.darkMap;
}

struct PreparedRuntimeReferences
{
    WorldInstanceIdentity identity;
    std::string instanceKey;
    Sint32* tiles = nullptr;
    list_t* entities = nullptr;
    list_t* creatures = nullptr;
    list_t* worldUI = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<PlayableFloorId> playableFloors;
    VerticalNavigationGraph verticalNavigation;

    bool readyFor(
        const MapInstance& instance, const map_t& loadedMap) const noexcept
    {
        if (instance.loadedMap != &loadedMap
            || instance.identity.mapFile != identity.mapFile
            || instance.identity.instanceId != identity.instanceId
            || instance.identity.revision != identity.revision
            || instanceKey.empty()
            || instanceKey != verticalNavigation.instanceKey()
            || verticalNavigation.revision() == 0
            || !loadedMap.tiles || tiles != loadedMap.tiles
            || !loadedMap.entities || entities != loadedMap.entities
            || !loadedMap.creatures || creatures != loadedMap.creatures
            || !loadedMap.worldUI || worldUI != loadedMap.worldUI
            || loadedMap.width == 0 || width != loadedMap.width
            || loadedMap.height == 0 || height != loadedMap.height)
        {
            return false;
        }

        const std::vector<PlayableFloorData>& authoredFloors =
            loadedMap.playableFloors.floors;
        const std::size_t expectedFloorCount =
            authoredFloors.empty() ? 1 : authoredFloors.size();
        if (playableFloors.size() != expectedFloorCount)
        {
            return false;
        }
        for (std::size_t index = 0; index < expectedFloorCount; ++index)
        {
            const PlayableFloorId expectedFloor = authoredFloors.empty()
                ? DEFAULT_PLAYABLE_FLOOR : authoredFloors[index].id;
            if (playableFloors[index] != expectedFloor
                || !verticalNavigation.hasFloor(expectedFloor))
            {
                return false;
            }
        }
        return true;
    }
};

bool mapListContainsEntityPointer(const list_t* entities, const Entity* target)
{
    if (!entities || !target)
    {
        return false;
    }
    for (const node_t* node = entities->first; node; node = node->next)
    {
        if (node->list == entities && node->element == target)
        {
            return true;
        }
    }
    return false;
}

bool prepareRuntimeReferences(
    PreparedRuntimeReferences& prepared,
    const MapInstance& instance,
    map_t& loadedMap)
{
    if (!loadedMap.tiles || !loadedMap.entities || !loadedMap.creatures
        || !loadedMap.worldUI || loadedMap.width == 0 || loadedMap.height == 0)
    {
        return false;
    }
    try
    {
        prepared.identity = instance.identity;
        prepared.instanceKey = instance.identity.key();
        prepared.tiles = loadedMap.tiles;
        prepared.entities = loadedMap.entities;
        prepared.creatures = loadedMap.creatures;
        prepared.worldUI = loadedMap.worldUI;
        prepared.width = loadedMap.width;
        prepared.height = loadedMap.height;
        prepared.playableFloors.reserve(loadedMap.playableFloors.floors.size());
        for (const PlayableFloorData& floor : loadedMap.playableFloors.floors)
        {
            prepared.playableFloors.push_back(floor.id);
        }
        if (prepared.playableFloors.empty())
        {
            prepared.playableFloors.push_back(DEFAULT_PLAYABLE_FLOOR);
        }
        return rebuildVerticalNavigationGraphFromMap(
            prepared.verticalNavigation, prepared.instanceKey, loadedMap);
    }
    catch (...)
    {
        return false;
    }
}

void publishRuntimeReferences(
    MapInstance& instance,
    PreparedRuntimeReferences& prepared) noexcept
{
    instance.tiles = prepared.tiles;
    instance.entities = prepared.entities;
    instance.creatures = prepared.creatures;
    instance.worldUI = prepared.worldUI;
    instance.width = prepared.width;
    instance.height = prepared.height;
    instance.playableFloors.swap(prepared.playableFloors);
    instance.verticalNavigation.swap(prepared.verticalNavigation);
}

void clearEntityTileIndex(const list_t* entities)
{
    if (entities)
    {
        for (node_t* node = entities->first; node; node = node->next)
        {
            Entity* entity = static_cast<Entity*>(node->element);
            if (entity)
            {
                entity->myTileListNode = nullptr;
            }
        }
    }
    TileEntityList.emptyGridEntities();
}

/*
 * map_t owns several raw allocations but has no safe copy/move operation.
 * Explicitly swapping every field transfers that ownership exactly once and
 * keeps the process-wide `map` object as the compatibility view used by
 * legacy simulation code.
 */
void swapLoadedMapState(map_t& first, map_t& second)
{
    using std::swap;

    swap(first.name, second.name);
    swap(first.author, second.author);
    swap(first.width, second.width);
    swap(first.height, second.height);
    swap(first.skybox, second.skybox);
    swap(first.numLayers, second.numLayers);
    swap(first.flags, second.flags);
    swap(first.tiles, second.tiles);
    swap(first.entities_map, second.entities_map);
    swap(first.entities, second.entities);
    swap(first.creatures, second.creatures);
    swap(first.worldUI, second.worldUI);
    swap(first.trapexcludelocations, second.trapexcludelocations);
    swap(first.monsterexcludelocations, second.monsterexcludelocations);
    swap(first.lootexcludelocations, second.lootexcludelocations);
    swap(first.liquidSfxPlayedTiles, second.liquidSfxPlayedTiles);
    swap(first.tileAttributes, second.tileAttributes);
	swap(first.playableFloors, second.playableFloors);
	swap(first.ambience, second.ambience);
	swap(first.ambientLight, second.ambientLight);
	swap(first.roomGroups, second.roomGroups);
	swap(first.proceduralRoom, second.proceduralRoom);
	swap(first.filename, second.filename);
}
}

namespace AutomatiaWorldStateStorage
{
void exchangeMapState(map_t& first, map_t& second) noexcept
{
    swapLoadedMapState(first, second);
}

#if defined(AUTOMATIA_GAME_TEST_SEAMS)
void swapLoadedMapStateForTesting(map_t& first, map_t& second)
{
    exchangeMapState(first, second);
}
#endif
}

bool WorldState::retainCandidate(
    AutomatiaDetachedWorld::CandidateRuntimeOwner& owner)
{
    const auto* candidate = owner.get();
    std::string error;
    if (!candidate || !candidate->validate(error)) return false;
    const map_t* candidateMap = &candidate->map();
    if (!candidateMap->detachedCandidateOwned
        || candidateOwners.find(candidateMap) != candidateOwners.end()
        || loadedMaps.find(const_cast<map_t*>(candidateMap)) != loadedMaps.end())
    {
        return false;
    }
    auto retained = std::make_shared<AutomatiaDetachedWorld::CandidateRuntimeOwner>();
    const auto [entry, inserted] = candidateOwners.emplace(candidateMap, nullptr);
    if (!inserted) return false;
    *retained = std::move(owner);
    if (!*retained || &retained->get()->map() != candidateMap)
    {
        owner = std::move(*retained);
        candidateOwners.erase(entry);
        return false;
    }
    entry->second = std::move(retained);
    return true;
}

WorldState::CandidateStartupBinding::CandidateStartupBinding(
    std::shared_ptr<AutomatiaDetachedWorld::CandidateRuntimeOwner> owner,
    std::vector<PlayerStatSlotBinding> playerStatSlots) noexcept
    : owner(std::move(owner)), playerStatSlots(std::move(playerStatSlots))
{}

WorldState::CandidateStartupBinding::~CandidateStartupBinding()
{
    reset();
}

WorldState::CandidateStartupBinding::CandidateStartupBinding(
    CandidateStartupBinding&& other) noexcept
    : owner(std::move(other.owner)),
      playerStatSlots(std::move(other.playerStatSlots)),
      playerStatPublished(other.playerStatPublished)
{
    other.playerStatPublished = false;
}

WorldState::CandidateStartupBinding&
WorldState::CandidateStartupBinding::operator=(CandidateStartupBinding&& other) noexcept
{
    if (this != &other)
    {
        reset();
        owner = std::move(other.owner);
        playerStatSlots = std::move(other.playerStatSlots);
        playerStatPublished = other.playerStatPublished;
        other.playerStatPublished = false;
    }
    return *this;
}

void WorldState::CandidateStartupBinding::detachPlayerStatBinding() noexcept
{
    if (playerStatPublished)
    {
        for (auto binding = playerStatSlots.rbegin();
            binding != playerStatSlots.rend(); ++binding)
        {
            if (binding->slot < 0 || binding->slot >= MAXPLAYERS) continue;
            const std::size_t slot = static_cast<std::size_t>(binding->slot);
            if (players[slot] == binding->candidatePlayer)
            {
                players[slot] = binding->previousPlayer;
            }
            if (::stats[slot] == binding->candidateStats)
            {
                ::stats[slot] = binding->previousStats;
            }
        }
    }
    playerStatPublished = false;
}

bool WorldState::CandidateStartupBinding::publishPlayerStatBinding(
    std::string& error)
{
    error.clear();
    if (!owner || playerStatPublished || playerStatSlots.empty())
    {
        error = "candidate Player/Stat roster binding is not prepared";
        return false;
    }
    int previousSlot = -1;
    for (const auto& binding : playerStatSlots)
    {
        if (binding.slot < 0 || binding.slot >= MAXPLAYERS
            || binding.slot <= previousSlot || !binding.candidatePlayer
            || !binding.candidateStats)
        {
            error = "candidate Player/Stat roster contains an invalid or unordered slot";
            return false;
        }
        previousSlot = binding.slot;
        const std::size_t slot = static_cast<std::size_t>(binding.slot);
        if (players[slot] != binding.previousPlayer
            || ::stats[slot] != binding.previousStats)
        {
            error = "active Player/Stat slot changed after candidate binding preflight";
            return false;
        }
        if (binding.candidatePlayer->getPlayerNum() != binding.slot
            || !binding.candidatePlayer->entity
            || binding.candidatePlayer->entity->getStats()
                != binding.candidateStats)
        {
            error = "candidate Player/Stat relationship changed after binding preflight";
            return false;
        }
    }
    for (const auto& binding : playerStatSlots)
    {
        const std::size_t slot = static_cast<std::size_t>(binding.slot);
        players[slot] = binding.candidatePlayer;
        ::stats[slot] = binding.candidateStats;
    }
    playerStatPublished = true;
    error.clear();
    return true;
}

void WorldState::CandidateStartupBinding::reset() noexcept
{
    detachPlayerStatBinding();
    owner.reset();
    playerStatSlots.clear();
}

const map_t* WorldState::CandidateStartupBinding::map() const noexcept
{
    return owner ? owner->map() : nullptr;
}

const list_t* WorldState::CandidateStartupBinding::entities() const noexcept
{
    const auto* retained = candidate();
    return retained ? &retained->entities() : nullptr;
}

const list_t* WorldState::CandidateStartupBinding::creatures() const noexcept
{
    const auto* retained = candidate();
    return retained ? &retained->creatures() : nullptr;
}

const list_t* WorldState::CandidateStartupBinding::worldUI() const noexcept
{
    const map_t* retainedMap = map();
    return retainedMap ? retainedMap->worldUI : nullptr;
}

const Entity* WorldState::CandidateStartupBinding::entity(
    const std::uint32_t uid) const noexcept
{
    const map_t* retainedMap = map();
    if (!retainedMap || uid == 0
        || uid > static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max()))
    {
        return nullptr;
    }
    const auto found = retainedMap->entities_map.find(static_cast<Sint32>(uid));
    if (found == retainedMap->entities_map.end() || !found->second) return nullptr;
    return static_cast<const Entity*>(found->second->element);
}

const AutomatiaDetachedWorld::CandidateMap*
WorldState::CandidateStartupBinding::candidate() const noexcept
{
    return owner ? owner->get() : nullptr;
}

const Player* WorldState::CandidateStartupBinding::player() const noexcept
{
    return owner ? owner->player() : nullptr;
}

const Stat* WorldState::CandidateStartupBinding::stats() const noexcept
{
    return owner ? owner->stats() : nullptr;
}

bool WorldState::CandidateStartupBinding::prepareIsolatedTileIndex(
    PreparedWorldActivationPlan& plan, const map_t& activeMap,
    std::string& error) const
{
    error.clear();
    const auto* retained = candidate();
    if (!retained || !owner || !owner->validate(error))
    {
        if (error.empty())
        {
            error = "isolated startup binding no longer owns a valid candidate";
        }
        return false;
    }
    // The plan mutates only candidate Entity tile-index back-pointers and owns
    // the staged bucket lists. The candidate is retained by this binding for
    // the complete preparation and teardown interval.
    return plan.prepareDetachedCandidate(
        *const_cast<AutomatiaDetachedWorld::CandidateMap*>(retained),
        activeMap, error);
}

bool WorldState::bindCandidateForIsolatedStartup(
    const map_t& candidateMap, CandidateStartupBinding& binding,
    std::string& error)
{
    error.clear();
    if (binding)
    {
        error = "startup binding already holds a candidate";
        return false;
    }
    const auto found = candidateOwners.find(&candidateMap);
    if (found == candidateOwners.end() || !found->second)
    {
        error = "candidate is not retained by this WorldState";
        return false;
    }
    if (!candidateMap.detachedCandidateOwned || loadedMaps.count(&candidateMap))
    {
        error = "candidate is not detached from published world state";
        return false;
    }
    if (!found->second->validate(error)) return false;
    // Do not let a caller rebind an address to a different retained owner, or
    // pin a graph whose identity-bearing map/list edges no longer match the
    // candidate object that owns it. These checks happen before acquiring the
    // shared lease so failed binding leaves ownership unchanged.
    const auto* const candidate = found->second->get();
    if (!candidate || &candidate->map() != &candidateMap
        || candidateMap.entities != &candidate->entities()
        || candidateMap.creatures != &candidate->creatures()
        || !candidateMap.worldUI)
    {
        error = "candidate map/list identity does not match its retained owner";
        return false;
    }
    try
    {
        std::vector<CandidateStartupBinding::PlayerStatSlotBinding> slotBindings;
        const std::vector<std::int32_t> slots = candidate->playerSlots();
        if (slots.empty() || slots.size() > MAXPLAYERS
            || !std::is_sorted(slots.begin(), slots.end())
            || std::adjacent_find(slots.begin(), slots.end()) != slots.end())
        {
            error = "candidate Player/Stat roster slots are empty, duplicated, or unordered";
            return false;
        }
        slotBindings.reserve(slots.size());
        for (const std::int32_t playerSlot : slots)
        {
            if (playerSlot < 0 || playerSlot >= MAXPLAYERS)
            {
                error = "candidate Player roster contains an out-of-range slot";
                return false;
            }
            const AutomatiaEvidence::PlayerState* const playerState =
                candidate->playerState(playerSlot);
            const Player* const candidatePlayer =
                found->second->player(playerSlot);
            const Stat* const candidateStats =
                found->second->stats(playerSlot);
            if (!playerState || playerState->slot != playerSlot
                || !candidatePlayer || !candidateStats
                || candidatePlayer->getPlayerNum() != playerSlot
                || !candidatePlayer->entity
                || candidatePlayer->entity->getUID() != playerState->entityUid
                || candidatePlayer->entity->getStats() != candidateStats)
            {
                error = "candidate Player/Stat roster slot or production Entity binding is inconsistent";
                return false;
            }
            const auto playerNode = candidateMap.entities_map.find(
                static_cast<Sint32>(playerState->entityUid));
            if (playerNode == candidateMap.entities_map.end() || !playerNode->second
                || playerNode->second->list != candidateMap.entities
                || playerNode->second->element != candidatePlayer->entity)
            {
                error = "candidate Player Entity is not owned by its retained map registry";
                return false;
            }
            slotBindings.push_back({playerSlot, players[playerSlot],
                ::stats[playerSlot], const_cast<Player*>(candidatePlayer),
                const_cast<Stat*>(candidateStats)});
        }
        binding = CandidateStartupBinding(found->second, std::move(slotBindings));
        return true;
    }
    catch (...)
    {
        error = "unable to retain isolated startup binding";
        return false;
    }
}

bool WorldState::takeCandidate(
    const map_t& candidateMap,
    AutomatiaDetachedWorld::CandidateRuntimeOwner& owner,
    std::string& error)
{
    error.clear();
    if (owner)
    {
        error = "candidate handoff destination already owns a runtime graph";
        return false;
    }
    const auto found = candidateOwners.find(&candidateMap);
    if (found == candidateOwners.end() || !found->second)
    {
        error = "candidate is not retained by this WorldState";
        return false;
    }
    if (found->second.use_count() != 1)
    {
        error = "candidate cannot leave WorldState while startup borrows are active";
        return false;
    }
    if (!candidateMap.detachedCandidateOwned
        || loadedMaps.find(&candidateMap) != loadedMaps.end())
    {
        error = "candidate handoff refused because the map is published or registered";
        return false;
    }
    const auto* candidate = found->second->get();
    if (!candidate || &candidate->map() != &candidateMap
        || !found->second->validate(error))
    {
        if (error.empty())
        {
            error = "retained candidate identity or ownership is invalid";
        }
        return false;
    }

    // All rejection points precede this noexcept ownership move and registry
    // erase. The caller now owns the same complete graph independently of this
    // WorldState, so clear()/doNewGame() cannot invalidate its borrowed objects.
    owner = std::move(*found->second);
    candidateOwners.erase(found);
    error.clear();
    return true;
}

bool WorldState::stageCandidateStorageForActivation(
    const map_t& candidateMap, CandidateStorageBinding& binding,
    std::string& error)
{
    error.clear();
    if (binding)
    {
        error = "candidate storage binding already holds a staged graph";
        return false;
    }
    const auto found = candidateOwners.find(&candidateMap);
    if (found == candidateOwners.end() || !found->second)
    {
        error = "candidate is not retained by this WorldState";
        return false;
    }
    if (found->second.use_count() != 1)
    {
        error = "candidate cannot be staged while startup borrows are active";
        return false;
    }
    if (!candidateMap.detachedCandidateOwned
        || loadedMaps.find(&candidateMap) != loadedMaps.end())
    {
        error = "candidate storage staging requires an unpublished detached map";
        return false;
    }
    const auto* candidate = found->second->get();
    if (!candidate || &candidate->map() != &candidateMap
        || !found->second->validate(error))
    {
        if (error.empty()) error = "retained candidate is invalid for storage staging";
        return false;
    }

    std::shared_ptr<AutomatiaDetachedWorld::StagedCandidateMapOwner> staged;
    try
    {
        staged = std::make_shared<AutomatiaDetachedWorld::StagedCandidateMapOwner>();
    }
    catch (...)
    {
        error = "unable to allocate staged candidate owner";
        return false;
    }
    if (!AutomatiaDetachedWorld::StagedCandidateMapOwner::stage(
        *found->second, *staged, error))
    {
        return false;
    }
    const map_t* const stableMap = staged->map();
    if (!stableMap || stableMap == &candidateMap)
    {
        (void)staged->restore(*found->second, error);
        error = "candidate stable map storage is invalid";
        return false;
    }
    try
    {
        const auto inserted = stagedCandidateOwners.emplace(stableMap, staged);
        if (!inserted.second)
        {
            (void)staged->restore(*found->second, error);
            error = "candidate stable map storage is already retained";
            return false;
        }
    }
    catch (...)
    {
        (void)staged->restore(*found->second, error);
        error = "unable to register staged candidate storage";
        return false;
    }

    candidateOwners.erase(found);
    binding = CandidateStorageBinding(std::move(staged));
    error.clear();
    return true;
}

bool WorldState::stageCandidatePathRuntime(
    const map_t& stagedMap,
    std::unique_ptr<CandidatePathRuntimeBinding>& binding,
    std::string& error)
{
    error.clear();
    if (!binding || !binding->ready() || binding->published())
    {
        error = "candidate path-runtime staging requires a prepared unpublished binding";
        return false;
    }
    if (!ownsStagedCandidate(stagedMap)
        || !binding->matchesCandidatePayload(stagedMap))
    {
        error = "candidate path runtime does not match retained staged storage";
        return false;
    }
    if (stagedCandidatePathRuntime.find(&stagedMap)
        != stagedCandidatePathRuntime.end())
    {
        error = "candidate path runtime is already staged for this map";
        return false;
    }
    try
    {
        const auto inserted = stagedCandidatePathRuntime.emplace(&stagedMap, nullptr);
        if (!inserted.second)
        {
            error = "candidate path runtime is already staged for this map";
            return false;
        }
        inserted.first->second = std::move(binding);
    }
    catch (...)
    {
        error = "unable to retain candidate path-runtime binding";
        return false;
    }
    return true;
}

const map_t* WorldState::CandidateStorageBinding::map() const noexcept
{
    return owner ? owner->map() : nullptr;
}

const AutomatiaDetachedWorld::CandidateMap*
WorldState::CandidateStorageBinding::candidate() const noexcept
{
    return owner ? owner->candidate() : nullptr;
}

bool WorldState::CandidateStorageBinding::validate(std::string& error) const
{
    error.clear();
    if (!owner)
    {
        error = "candidate storage binding has no staged owner";
        return false;
    }
    return owner->validate(error);
}

bool WorldState::ownsStagedCandidate(const map_t& stagedMap) const noexcept
{
    return stagedCandidateOwners.find(&stagedMap) != stagedCandidateOwners.end();
}

const AutomatiaDetachedWorld::CandidateMap* WorldState::stagedCandidate(
    const map_t& stagedMap) const noexcept
{
    const auto found = stagedCandidateOwners.find(&stagedMap);
    return found == stagedCandidateOwners.end() || !found->second
        ? nullptr : found->second->candidate();
}

bool WorldState::releaseStagedCandidate(const map_t& stagedMap) noexcept
{
    const auto found = stagedCandidateOwners.find(&stagedMap);
    if (found == stagedCandidateOwners.end() || !found->second
        || found->second.use_count() != 1
        || loadedMaps.find(&stagedMap) != loadedMaps.end())
    {
        return false;
    }
    stagedCandidatePathRuntime.erase(&stagedMap);
    stagedCandidateVisibility.erase(&stagedMap);
    stagedCandidateOwners.erase(found);
    return true;
}

bool WorldState::releaseCandidate(const map_t& candidateMap) noexcept
{
    const auto found = candidateOwners.find(&candidateMap);
    if (found == candidateOwners.end()) return false;
    if (found->second.use_count() != 1) return false;
    candidateOwners.erase(found);
    return true;
}

bool WorldState::ownsCandidate(const map_t& candidateMap) const noexcept
{
    return candidateOwners.find(&candidateMap) != candidateOwners.end();
}

const AutomatiaDetachedWorld::CandidateMap* WorldState::retainedCandidate(
    const map_t& candidateMap) const noexcept
{
    const auto found = candidateOwners.find(&candidateMap);
    return found == candidateOwners.end() ? nullptr : found->second->get();
}

bool WorldState::bindMap(
    map_t& loadedMap,
    const std::string& mapFile,
    const std::string& instanceId
)
{
	// CandidateMap owns its map, graph lists, Player and Stat. Neither a raw
	// detached map nor its stable staged storage may enter the ordinary map
	// registry: ordinary map teardown does not own the embedded candidate lists.
	if (loadedMap.detachedCandidateOwned
		|| stagedCandidateOwners.find(&loadedMap) != stagedCandidateOwners.end())
	{
		printlog("[World State] Refusing to bind a candidate map without candidate-aware ownership transfer.");
		return false;
	}

    WorldInstanceIdentity identity;
    if (!identity.set(mapFile, instanceId))
    {
        printlog(
            "[World State] Refusing invalid map identity '%s#%s'.",
            mapFile.c_str(),
            instanceId.c_str()
        );
        return false;
    }

    const std::string key = identity.key();
    const auto keyCollision = instances.find(key);
    if (keyCollision != instances.end()
        && keyCollision->second.loadedMap
        && keyCollision->second.loadedMap != &loadedMap)
    {
        printlog("[World State] Refusing duplicate loaded instance '%s'.", key.c_str());
        return false;
    }
    identity.revision = ++revisionCounters[key];

    std::unordered_set<int> occupants;
    const auto previous = loadedMaps.find(&loadedMap);
    if (previous != loadedMaps.end())
    {
        const auto oldInstance = instances.find(previous->second);
        if (oldInstance != instances.end())
        {
            /*
             * Rebinding the same map object to a more specific identity (for
             * example mine.lmp#world -> mine.lmp#level_1_regular) is an
             * identity refinement, not a player departure. Preserve all
             * occupants across that rebind.
             */
            occupants = oldInstance->second.playersPresent;
            oldInstance->second.loadedMap = nullptr;
            oldInstance->second.tiles = nullptr;
            oldInstance->second.entities = nullptr;
            oldInstance->second.creatures = nullptr;
            oldInstance->second.worldUI = nullptr;
            oldInstance->second.width = 0;
            oldInstance->second.height = 0;
			/*
			 * Rebinding the same legacy map object transfers these global
			 * allocations to the new identity. Normal level loading replaces
			 * or frees them after loadMap(), so the retired summary must not
			 * retain aliases that clear() could later free a second time.
			 */
			oldInstance->second.groundedPathMap = nullptr;
			oldInstance->second.flyingPathMap = nullptr;
			oldInstance->second.shopArea = nullptr;
            oldInstance->second.simulationActive = false;
            oldInstance->second.playersPresent.clear();
            oldInstance->second.playerEntities.clear();
        }
    }

    MapInstance& instance = instances[key];
    if (!ensureVisualState(instance))
    {
        printlog("[World State] Unable to allocate visual state for '%s'.", key.c_str());
        return false;
    }
    instance.identity = identity;
    instance.loadedMap = &loadedMap;
    refreshRuntimeReferences(instance);
    instance.runtimeInitialized = false;
    instance.playersPresent = std::move(occupants);
    instance.simulationActive = !instance.playersPresent.empty();
    loadedMaps[&loadedMap] = key;
    if (&loadedMap == &map)
    {
        captureLegacySimulationContext(instance);
        activeKey = key;
    }

    for (const int playerIndex : instance.playersPresent)
    {
        if (playerIndex >= 0 && playerIndex < MAXPLAYERS && players[playerIndex])
        {
            players[playerIndex]->worldInstance = identity;
            instance.playerEntities[playerIndex] =
                players[playerIndex]->entity;
        }
    }

    return true;
}

bool WorldState::registerStagedCandidateInstance(
    map_t& stagedMap, WorldInstanceIdentity identity, std::string& error,
    const std::uint64_t simulationTick)
{
    error.clear();
    const auto ownerEntry = stagedCandidateOwners.find(&stagedMap);
    if (ownerEntry == stagedCandidateOwners.end() || !ownerEntry->second)
    {
        error = "map storage is not retained as a staged candidate";
        return false;
    }
    std::string key;
    try
    {
        key = identity.key();
    }
    catch (...)
    {
        error = "unable to allocate staged candidate instance identity";
        return false;
    }
    std::string validationError;
    if (!ownerEntry->second->validate(validationError))
    {
        error = validationError.empty()
            ? "staged candidate is invalid for instance registration"
            : std::move(validationError);
        return false;
    }
    const AutomatiaDetachedWorld::CandidateMap* const candidate =
        ownerEntry->second->candidate();
    if (!candidate || !identity.isValid() || candidate->identity() != key
        || stagedMap.detachedCandidateOwned
        || loadedMaps.find(&stagedMap) != loadedMaps.end())
    {
        error = "staged candidate identity or publication state is invalid";
        return false;
    }
    const std::vector<std::int32_t> candidatePlayerSlots = candidate->playerSlots();
    if (candidatePlayerSlots.empty() || candidatePlayerSlots.size() > MAXPLAYERS)
    {
        error = "staged candidate Player/Stat roster is empty or exceeds engine slots";
        return false;
    }
    for (std::size_t index = 0; index < candidatePlayerSlots.size(); ++index)
    {
        const std::int32_t slot = candidatePlayerSlots[index];
        const AutomatiaEvidence::PlayerState* const playerState =
            candidate->playerState(slot);
        const Player* const candidatePlayer = ownerEntry->second->player(slot);
        const Stat* const candidateStats = ownerEntry->second->stats(slot);
        if (slot < 0 || slot >= MAXPLAYERS
            || (index > 0 && candidatePlayerSlots[index - 1] >= slot)
            || !playerState || playerState->slot != slot
            || !candidatePlayer || !candidateStats || !candidatePlayer->entity
            || candidatePlayer->getPlayerNum() != slot
            || !candidatePlayer->worldInstance.isValid()
            || candidatePlayer->worldInstance.key() != key
            || candidatePlayer->entity->getUID() != playerState->entityUid
            || candidatePlayer->entity->skill[2] != slot
            || candidatePlayer->entity->getStats() != candidateStats)
        {
            error = "staged candidate Player/Stat slot identity or binding is invalid";
            return false;
        }
        const auto playerNode = stagedMap.entities_map.find(
            static_cast<Sint32>(playerState->entityUid));
        if (playerNode == stagedMap.entities_map.end() || !playerNode->second
            || playerNode->second->list != stagedMap.entities
            || playerNode->second->element != candidatePlayer->entity)
        {
            error = "staged candidate Player Entity is not registered by its map";
            return false;
        }
    }

    MapInstance preparedInstance;
    std::uint64_t nextRevision = 1;
    bool revisionEntryCreated = false;
    bool instanceInserted = false;
    bool loadedMapInserted = false;
    try
    {
        const auto existingInstance = instances.find(key);
        if (existingInstance != instances.end())
        {
            error = "candidate map instance identity is already registered";
            return false;
        }
        const auto existingRevision = revisionCounters.find(key);
        if (existingRevision != revisionCounters.end())
        {
            if (existingRevision->second == std::numeric_limits<std::uint64_t>::max())
            {
                error = "candidate map instance revision is exhausted";
                return false;
            }
            nextRevision = existingRevision->second + 1;
        }
        identity.revision = nextRevision;
        preparedInstance.identity = identity;
        preparedInstance.loadedMap = &stagedMap;
        preparedInstance.runtimeInitialized = false;
        preparedInstance.simulationActive = false;
        preparedInstance.simulationTick = simulationTick;
        preparedInstance.nextEntityUid = candidate->nextEntityUid();
        if (preparedInstance.nextEntityUid == 0)
        {
            error = "staged candidate Entity UID allocator cursor is invalid";
            return false;
        }
        if (!candidateRngStreams(*candidate,
                preparedInstance.runtimeRngStreams)
            || !validateRngStreams(preparedInstance.runtimeRngStreams))
        {
            error = "staged candidate production RNG streams are incomplete or invalid";
            return false;
        }
        preparedInstance.runtimeRngStreamsReady = true;

        PreparedRuntimeReferences preparedReferences;
        if (!prepareRuntimeReferences(preparedReferences, preparedInstance, stagedMap)
            || !preparedReferences.readyFor(preparedInstance, stagedMap))
        {
            error = "unable to prepare staged candidate map references";
            return false;
        }
        publishRuntimeReferences(preparedInstance, preparedReferences);
        if (!ensureVisualState(preparedInstance))
        {
            error = "unable to allocate staged candidate visual state";
            return false;
        }
        for (const std::int32_t slot : candidatePlayerSlots)
        {
            const Player* const candidatePlayer = ownerEntry->second->player(slot);
            const auto playerBinding = preparedInstance.playerEntities.emplace(
                slot, const_cast<Entity*>(candidatePlayer->entity));
            if (!playerBinding.second)
            {
                destroyVisualState(preparedInstance.visualState);
                preparedInstance.visualState = nullptr;
                error = "unable to prepare staged candidate Player entity mapping";
                return false;
            }
        }

        instances.reserve(instances.size() + 1);
        loadedMaps.reserve(loadedMaps.size() + 1);
        revisionCounters.reserve(revisionCounters.size() + 1);
        const auto revisionEntry = revisionCounters.try_emplace(key, nextRevision);
        revisionEntryCreated = revisionEntry.second;
        const auto instanceEntry = instances.emplace(key, std::move(preparedInstance));
        if (!instanceEntry.second)
        {
            if (revisionEntryCreated) revisionCounters.erase(key);
            destroyVisualState(preparedInstance.visualState);
            preparedInstance.visualState = nullptr;
            error = "candidate map instance identity became occupied";
            return false;
        }
        instanceInserted = true;
        preparedInstance.visualState = nullptr;
        const auto mapEntry = loadedMaps.emplace(&stagedMap, key);
        if (!mapEntry.second)
        {
            destroyVisualState(instanceEntry.first->second.visualState);
            instanceEntry.first->second.visualState = nullptr;
            instances.erase(instanceEntry.first);
            instanceInserted = false;
            if (revisionEntryCreated) revisionCounters.erase(key);
            error = "staged candidate map storage is already registered";
            return false;
        }
        loadedMapInserted = true;
        if (!revisionEntryCreated)
        {
            revisionCounters.find(key)->second = nextRevision;
        }
        error.clear();
        return true;
    }
    catch (...)
    {
        if (loadedMapInserted) loadedMaps.erase(&stagedMap);
        if (instanceInserted)
        {
            const auto inserted = instances.find(key);
            if (inserted != instances.end())
            {
                destroyVisualState(inserted->second.visualState);
                inserted->second.visualState = nullptr;
                instances.erase(inserted);
            }
        }
        if (revisionEntryCreated) revisionCounters.erase(key);
        if (!instanceInserted)
        {
            destroyVisualState(preparedInstance.visualState);
            preparedInstance.visualState = nullptr;
        }
        error = "unable to register staged candidate map instance";
        return false;
    }
}

bool WorldState::unregisterStagedCandidateInstance(
    const map_t& stagedMap) noexcept
{
    const auto loadedEntry = loadedMaps.find(&stagedMap);
    const auto ownerEntry = stagedCandidateOwners.find(&stagedMap);
    if (loadedEntry == loadedMaps.end() || ownerEntry == stagedCandidateOwners.end()
        || !ownerEntry->second || &stagedMap == &map
        || activeKey == loadedEntry->second)
    {
        return false;
    }
    const auto instanceEntry = instances.find(loadedEntry->second);
    if (instanceEntry == instances.end()
        || instanceEntry->second.loadedMap != &stagedMap
        || instanceEntry->second.simulationActive
        || !instanceEntry->second.playersPresent.empty())
    {
        return false;
    }
    const Player* const candidatePlayer = ownerEntry->second->player();
    const Stat* const candidateStats = ownerEntry->second->stats();
    if (!candidatePlayer || !candidateStats) return false;
    for (int slot = 0; slot < MAXPLAYERS; ++slot)
    {
        if (players[slot] == candidatePlayer || ::stats[slot] == candidateStats)
        {
            return false;
        }
    }
    destroyVisualState(instanceEntry->second.visualState);
    instanceEntry->second.visualState = nullptr;
    instances.erase(instanceEntry);
    loadedMaps.erase(loadedEntry);
    return true;
}

bool WorldState::rekeyInstanceForCandidateActivation(
    const std::string& currentKey,
    WorldInstanceIdentity replacementIdentity,
    std::string& error)
{
    error.clear();
    std::string sourceKey;
    try
    {
        sourceKey = currentKey;
    }
    catch (...)
    {
        error = "unable to copy candidate identity handoff source key";
        return false;
    }
    auto current = instances.find(sourceKey);
    if (current == instances.end() || !replacementIdentity.isValid())
    {
        error = "candidate identity handoff source or replacement is invalid";
        return false;
    }
    std::string replacementKey;
    try
    {
        replacementKey = replacementIdentity.key();
    }
    catch (...)
    {
        error = "unable to allocate candidate identity handoff key";
        return false;
    }
    if (replacementKey == currentKey)
    {
        return true;
    }
    if (instances.find(replacementKey) != instances.end())
    {
        error = "candidate identity handoff destination is already registered";
        return false;
    }
    if (current->second.loadedMap)
    {
        const auto loaded = loadedMaps.find(current->second.loadedMap);
        if (loaded == loadedMaps.end() || loaded->second != currentKey)
        {
            error = "candidate identity handoff source has inconsistent map ownership";
            return false;
        }
    }

    std::string loadedReplacementKey;
    std::string activeReplacementKey;
    const bool updateLoadedMap = current->second.loadedMap != nullptr;
    const bool updateActiveKey = activeKey == currentKey;
    auto loadedEntry = updateLoadedMap
        ? loadedMaps.find(current->second.loadedMap)
        : loadedMaps.end();
    std::array<WorldInstanceIdentity, MAXPLAYERS> playerIdentities;
    try
    {
        if (updateLoadedMap)
        {
            if (loadedEntry == loadedMaps.end() || loadedEntry->second != currentKey)
            {
                error = "candidate identity handoff source has inconsistent map ownership";
                return false;
            }
            loadedReplacementKey = replacementKey;
        }
        if (updateActiveKey) activeReplacementKey = replacementKey;
        instances.reserve(instances.size() + 1);
        current = instances.find(sourceKey);
        if (current == instances.end())
        {
            error = "candidate identity handoff source disappeared during preparation";
            return false;
        }
        auto revision = revisionCounters.find(replacementKey);
        if (replacementIdentity.revision == 0)
        {
            if (revision != revisionCounters.end()
                && revision->second == std::numeric_limits<std::uint64_t>::max())
            {
                error = "candidate identity handoff revision is exhausted";
                return false;
            }
            replacementIdentity.revision = revision == revisionCounters.end()
                ? 1 : revision->second + 1;
        }
        if (revision == revisionCounters.end())
        {
            revisionCounters.emplace(replacementKey, replacementIdentity.revision);
        }
        else
        {
            revision->second = std::max(revision->second,
                replacementIdentity.revision);
        }
        for (const int slot : current->second.playersPresent)
        {
            if (slot >= 0 && slot < MAXPLAYERS && players[slot])
            {
                playerIdentities[static_cast<std::size_t>(slot)] = replacementIdentity;
            }
        }
        // The source node itself is reused, avoiding an allocation after the
        // registry starts changing. All potentially allocating keys and map
        // capacity were prepared above.
        auto node = instances.extract(current);
        node.key().swap(replacementKey);
        node.mapped().identity = std::move(replacementIdentity);
        const auto inserted = instances.insert(std::move(node));
        if (!inserted.inserted)
        {
            error = "candidate identity handoff destination became occupied";
            return false;
        }
        if (updateLoadedMap)
        {
            loadedEntry->second.swap(loadedReplacementKey);
        }
        if (updateActiveKey)
        {
            activeKey.swap(activeReplacementKey);
        }
        for (const int slot : inserted.position->second.playersPresent)
        {
            if (slot >= 0 && slot < MAXPLAYERS && players[slot])
            {
                players[slot]->worldInstance = std::move(
                    playerIdentities[static_cast<std::size_t>(slot)]);
            }
        }
    }
    catch (...)
    {
        error = "candidate identity handoff could not update the instance registry";
        return false;
    }
    error.clear();
    return true;
}

bool WorldState::bindLegacyMap(map_t& loadedMap, const std::string& mapFile)
{
    const std::string instanceId =
        automatiaInfiniteDungeonInstanceId("world");
    if (!bindMap(loadedMap, mapFile, instanceId))
    {
        return false;
    }

    MapInstance* instance = find(
        WorldInstanceIdentity::canonicalMapFile(mapFile)
            + "#"
            + instanceId
    );
    if (!instance)
    {
        return false;
    }
	/*
	 * loadMap() binds the legacy foreground map after all authored entities
	 * have consumed their UIDs but before assignActions() creates runtime
	 * entities. Preserve both phases so a later independent arrival can rebuild
	 * the same fixture identities as the original occupants.
	 */
	instance->mapLoadEntityUidStart = lastEntityUIDs;
	instance->runtimeEntityUidStart = entity_uids;

    // Compatibility stage: legacy transitions still move the connected party
    // together. A detached generated-floor reload is only reconstructing an
    // inactive destination for one divergent player, so it must not claim or
    // retag every connected player while the generator temporarily uses the
    // process-wide map object.
    if (!detachedGeneratedLoadInProgress)
    {
        for (int playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
        {
            if (!players[playerIndex] || client_disconnected[playerIndex]
				|| (headless && multiplayer == SERVER && playerIndex == 0)
				|| (multiplayer == CLIENT
					&& !players[playerIndex]->isLocalPlayer()))
            {
                continue;
            }
            players[playerIndex]->worldInstance = instance->identity;
            instance->playersPresent.insert(playerIndex);
            instance->playerEntities[playerIndex] =
                players[playerIndex]->entity;
        }
    }
    instance->simulationActive = !instance->playersPresent.empty();
    activeKey = instance->key();

    printlog(
        "[World State] Bound %s revision %llu with %zu player(s).",
        instance->key().c_str(),
        static_cast<unsigned long long>(instance->identity.revision),
        instance->playersPresent.size()
    );
    return true;
}

bool WorldState::registerUnloadedInstance(const MapInstanceSummary& summary)
{
    if (!summary.identity.isValid()
        || summary.nextEntityUid > static_cast<std::uint32_t>(
            std::numeric_limits<Sint32>::max())
        || instances.count(summary.identity.key()) != 0)
    {
        return false;
    }
    MapInstance instance;
    instance.identity = summary.identity;
    instance.dungeonLevel = summary.dungeonLevel;
    instance.mapSeed = summary.mapSeed;
    instance.playableFloors = summary.playableFloors.empty()
        ? std::vector<PlayableFloorId>{DEFAULT_PLAYABLE_FLOOR}
        : summary.playableFloors;
    instance.nextEntityUid = std::max<std::uint32_t>(1, summary.nextEntityUid);
    instance.nextPersistentId = std::max<std::uint64_t>(1, summary.nextPersistentId);
    instance.simulationTick = summary.simulationTick;
    instance.dirty = summary.dirty;
    instance.secretLevel = summary.secretLevel;
    instance.darkMap = summary.darkMap;
    instances.emplace(instance.key(), std::move(instance));
    revisionCounters[summary.identity.key()] = summary.identity.revision;
    return true;
}

bool WorldState::releaseMap(map_t& loadedMap)
{
    const auto loaded = loadedMaps.find(&loadedMap);
    if (loaded == loadedMaps.end())
    {
        return false;
    }
    MapInstance* instance = find(loaded->second);
    if (!instance
        || !instance->playersPresent.empty()
        || instance->key() == activeKey)
    {
        return false;
    }

    instance->loadedMap = nullptr;
    instance->tiles = nullptr;
    instance->entities = nullptr;
    instance->creatures = nullptr;
    instance->worldUI = nullptr;
    instance->width = 0;
    instance->height = 0;
    instance->simulationActive = false;
    loadedMaps.erase(loaded);
    return true;
}

bool WorldState::unloadEmptyInstance(const std::string& canonicalKey)
{
    MapInstance* instance = find(canonicalKey);
    if (!instance
        || !instance->loadedMap
        || !instance->playersPresent.empty()
        || canonicalKey == activeKey
        || instance->loadedMap == &map
        || ownedMapStorage.count(instance->loadedMap) == 0)
    {
        return false;
    }

    map_t* storage = instance->loadedMap;
    loadedMaps.erase(storage);
    ownedMapStorage.erase(storage);
    if (instance->groundedPathMap)
    {
        std::free(instance->groundedPathMap);
    }
    if (instance->flyingPathMap
        && instance->flyingPathMap != instance->groundedPathMap)
    {
        std::free(instance->flyingPathMap);
    }
    instance->groundedPathMap = nullptr;
    instance->flyingPathMap = nullptr;
    std::free(instance->shopArea);
    instance->shopArea = nullptr;
    destroyVisualState(instance->visualState);
    instance->visualState = nullptr;
    AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
    instance->loadedMap = nullptr;
    refreshRuntimeReferences(*instance);
    instance->playerEntities.clear();
    instance->runtimeInitialized = false;
    instance->simulationActive = false;
    return true;
}

bool WorldState::loadDetachedMap(
    const std::string& filePath,
    const std::string& mapFile,
    const std::string& instanceId,
    std::string& error
)
{
    error.clear();
    WorldInstanceIdentity identity;
    if (!identity.set(mapFile, instanceId))
    {
        error = "invalid map-instance identity";
        return false;
    }
    const std::string sourceName =
        std::filesystem::path(filePath).filename().string();
    if (WorldInstanceIdentity::canonicalMapFile(sourceName) != identity.mapFile)
    {
        error = "map path does not match the requested map identity";
        return false;
    }
    MapInstance* existingInstance = find(identity.key());
    const bool restoringUnloadedInstance =
        existingInstance && !existingInstance->loadedMap;
    if ((existingInstance && !restoringUnloadedInstance) || entitiesdeleted.first)
    {
        if (entitiesdeleted.first)
        {
            AutomatiaDeletionDiagnostics::emitReport(
                "detached-map-activation-refused",
                static_cast<std::size_t>(list_Size(&entitiesdeleted)), printlog);
        }
        error = entitiesdeleted.first
            ? "entity deletion is pending"
            : "map instance is already registered";
        return false;
    }

    map_t* storage = new (std::nothrow) map_t;
    if (!storage)
    {
        error = "unable to allocate map storage";
        return false;
    }
    storage->entities = static_cast<list_t*>(std::calloc(1, sizeof(list_t)));
    storage->creatures = new (std::nothrow) list_t{};
    storage->worldUI = new (std::nothrow) list_t{};
    if (!storage->entities || !storage->creatures || !storage->worldUI)
    {
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "unable to allocate map lists";
        return false;
    }
    if (restoringUnloadedInstance)
    {
        if (!ensureVisualState(*existingInstance))
        {
            AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
            error = "unable to allocate restored visual state";
            return false;
        }
        existingInstance->loadedMap = storage;
        existingInstance->runtimeInitialized = false;
        refreshRuntimeReferences(*existingInstance);
        loadedMaps[storage] = identity.key();
    }
    else if (!bindMap(*storage, identity.mapFile, identity.instanceId))
    {
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "unable to register map storage";
        return false;
    }

    MapInstance* loadingInstance = find(identity.key());
    if (!loadingInstance)
    {
        loadedMaps.erase(storage);
        if (!restoringUnloadedInstance)
        {
            instances.erase(identity.key());
        }
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "registered map instance disappeared before loading";
        return false;
    }
    loadingInstance->mapLoadEntityUidStart = loadingInstance->nextEntityUid;

    const bool previousLoading = loading;
    loading = true;
    const int result = loadMap(
        filePath.c_str(),
        storage,
        storage->entities,
        storage->creatures
    );
    loading = previousLoading;
    if (result == -1)
    {
        loadedMaps.erase(storage);
        MapInstance* failedInstance = find(identity.key());
        if (failedInstance)
        {
            destroyVisualState(failedInstance->visualState);
            failedInstance->visualState = nullptr;
        }
        if (restoringUnloadedInstance && failedInstance)
        {
            failedInstance->loadedMap = nullptr;
            refreshRuntimeReferences(*failedInstance);
        }
        else
        {
            instances.erase(identity.key());
        }
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "map file failed validation or loading";
        return false;
    }

    MapInstance* instance = find(identity.key());
    if (!instance)
    {
        loadedMaps.erase(storage);
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "registered map instance disappeared during loading";
        return false;
    }
    instance->runtimeEntityUidStart = instance->nextEntityUid;
    refreshRuntimeReferences(*instance);
    ownedMapStorage.insert(storage);
    return true;
}

bool WorldState::loadDetachedGeneratedLevel(
    const WorldInstanceIdentity& identity,
    const std::int32_t dungeonLevel,
    const std::uint32_t seed,
    const bool secretTrack,
    std::string& error
)
{
    error.clear();
    if (!identity.isValid())
    {
        error = "invalid generated map-instance identity";
        return false;
    }
    const std::string expectedInstanceId =
        "level_" + std::to_string(std::max<std::int32_t>(0, dungeonLevel))
        + (secretTrack ? "_secret" : "_regular");
    if (identity.instanceId != expectedInstanceId)
    {
        error = "generated instance ID does not match its level and track";
        return false;
    }

    MapInstance* existingDestination = find(identity.key());
    if (existingDestination && existingDestination->loadedMap)
    {
        if (existingDestination->dungeonLevel != dungeonLevel
            || existingDestination->secretLevel != secretTrack
            || existingDestination->mapSeed != seed)
        {
            error = "loaded generated instance metadata does not match the requested route history";
            return false;
        }
        return true;
    }
    if (entitiesdeleted.first)
    {
        error = "entity deletion is pending";
        return false;
    }

    MapInstance* source = activeInstance();
    if (!source || source->loadedMap != &map)
    {
        error = "no foreground map instance is available for detached generation";
        return false;
    }
    const std::string sourceKey = source->key();
    if (sourceKey == identity.key())
    {
        error = "generated destination is already the foreground instance";
        return false;
    }
    if (!ensureVisualState(*source))
    {
        error = "unable to preserve foreground visual state";
        return false;
    }

    /*
     * Register a blank detached map before touching the foreground source.
     * Once registered, the ownership swap below gives this allocation the
     * source map while the process-wide map becomes the generator workspace.
     * This is the activation core without path-map/chunk work on a 0x0 map.
     */
    map_t* storage = new (std::nothrow) map_t{};
    if (!storage)
    {
        error = "unable to allocate generated map storage";
        return false;
    }
    storage->entities = static_cast<list_t*>(std::calloc(1, sizeof(list_t)));
    storage->creatures = new (std::nothrow) list_t{};
    storage->worldUI = new (std::nothrow) list_t{};
    if (!storage->entities || !storage->creatures || !storage->worldUI)
    {
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "unable to allocate generated map lists";
        return false;
    }

    const bool restoringUnloadedDestination =
        existingDestination && !existingDestination->loadedMap;
    if (restoringUnloadedDestination)
    {
        if (!ensureVisualState(*existingDestination))
        {
            AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
            error = "unable to allocate restored generated visual state";
            return false;
        }
        existingDestination->loadedMap = storage;
        existingDestination->runtimeInitialized = false;
        refreshRuntimeReferences(*existingDestination);
        loadedMaps[storage] = identity.key();
    }
    else if (!bindMap(*storage, identity.mapFile, identity.instanceId))
    {
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "unable to register generated map storage";
        return false;
    }

    MapInstance* destination = find(identity.key());
    if (!destination || !destination->loadedMap
        || !ensureVisualState(*destination))
    {
        loadedMaps.erase(storage);
        if (restoringUnloadedDestination && existingDestination)
        {
            existingDestination->loadedMap = nullptr;
            refreshRuntimeReferences(*existingDestination);
        }
        else
        {
            instances.erase(identity.key());
        }
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
        error = "registered generated destination is unavailable";
        return false;
    }
    ownedMapStorage.insert(storage);

    captureLegacySimulationContext(*source);
    for (const int playerIndex : source->playersPresent)
    {
        if (playerIndex >= 0 && playerIndex < MAXPLAYERS && players[playerIndex])
        {
            source->playerEntities[playerIndex] = players[playerIndex]->entity;
        }
    }
    clearEntityTileIndex(map.entities);
    swapActiveVisualState(*source->visualState);
    swapLoadedMapState(map, *storage);
    swapActiveVisualState(*destination->visualState);

    loadedMaps.erase(&map);
    loadedMaps.erase(storage);
    source->loadedMap = storage;
    refreshRuntimeReferences(*source);
    loadedMaps[storage] = sourceKey;
    destination->loadedMap = &map;
    refreshRuntimeReferences(*destination);
    loadedMaps[&map] = identity.key();
    activeKey = identity.key();

    for (int playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
    {
        if (!players[playerIndex])
        {
            continue;
        }
        const auto destinationPlayer =
            destination->playerEntities.find(playerIndex);
        players[playerIndex]->entity =
            destinationPlayer == destination->playerEntities.end()
                ? nullptr
                : destinationPlayer->second;
    }

    currentlevel = dungeonLevel;
    secretlevel = secretTrack;
    mapseed = seed;
    darkmap = false;
    pathMapGrounded = nullptr;
    pathMapFlying = nullptr;
    ::pathMapZone = 1;
    shoparea = nullptr;
    nummonsters = 0;
    minotaurlevel = 0;
    entity_uids = std::max<std::uint32_t>(1, destination->nextEntityUid);
    lastEntityUIDs = entity_uids;
    const std::uint32_t mapLoadUidStart = entity_uids;
    destination->dungeonLevel = dungeonLevel;
    destination->mapSeed = seed;
    destination->secretLevel = secretTrack;
    destination->darkMap = false;
    destination->mapLoadEntityUidStart = mapLoadUidStart;

    const std::string previousCustomMap = loadCustomNextMap;
    const bool previousLoading = loading;
    const bool previousDetachedGeneratedLoad =
        detachedGeneratedLoadInProgress;
    loadCustomNextMap.clear();
    loading = true;
    detachedGeneratedLoadInProgress = true;
    int checkMapHash = -1;
    const int result = physfsLoadMapFile(
        dungeonLevel,
        seed,
        false,
        &checkMapHash
    );
    detachedGeneratedLoadInProgress = previousDetachedGeneratedLoad;
    loading = previousLoading;
    loadCustomNextMap = previousCustomMap;

    const std::string loadedKey =
        activeIdentity() ? activeIdentity()->key() : std::string{};
    const bool loadedExpectedDestination =
        result != -1 && loadedKey == identity.key();

    destination = find(identity.key());
    if (loadedExpectedDestination && destination)
    {
        destination->dungeonLevel = dungeonLevel;
        destination->mapSeed = seed;
        destination->secretLevel = secretTrack;
        destination->darkMap = darkmap;
        destination->mapLoadEntityUidStart = mapLoadUidStart;
        destination->runtimeEntityUidStart = entity_uids;
        destination->nextEntityUid = entity_uids;
        destination->runtimeInitialized = false;
    }

    /*
     * Always restore the source before reporting success or failure. The map
     * generated above then remains in the owned detached storage and can be
     * activated for only the player who requested the reverse transition.
     */
    const std::string generatedForegroundKey = loadedKey;
    if (!activate(sourceKey))
    {
        error = "foreground instance could not be restored after generation";
        return false;
    }

    if (!loadedExpectedDestination || !destination)
    {
        if (!generatedForegroundKey.empty()
            && generatedForegroundKey != sourceKey)
        {
            unloadEmptyInstance(generatedForegroundKey);
        }
        if (!restoringUnloadedDestination)
        {
            MapInstance* failedRequested = find(identity.key());
            if (failedRequested && !failedRequested->loadedMap
                && failedRequested->playersPresent.empty())
            {
                instances.erase(identity.key());
            }
        }
        error = result == -1
            ? "generated destination failed to load"
            : "generated destination resolved to an unexpected map instance";
        return false;
    }

    printlog(
        "[World State] Regenerated detached instance '%s' at level %d (%s track, seed %u).",
        identity.key().c_str(),
        dungeonLevel,
        secretTrack ? "secret" : "regular",
        seed
    );
    return true;
}

bool WorldState::activate(const std::string& canonicalKey)
{
    MapInstance* destination = find(canonicalKey);
    if (!destination || !destination->loadedMap)
    {
        return false;
    }
    auto stagedOwnerEntry = stagedCandidateOwners.find(destination->loadedMap);
    const bool activatingStagedCandidate =
        stagedOwnerEntry != stagedCandidateOwners.end();
    auto stagedPathRuntimeEntry = stagedCandidatePathRuntime.find(
        destination->loadedMap);
    auto stagedVisibilityEntry = stagedCandidateVisibility.find(
        destination->loadedMap);
    const bool retainedCandidateVisibility =
        stagedVisibilityEntry != stagedCandidateVisibility.end();
    if (activatingStagedCandidate
        && stagedPathRuntimeEntry == stagedCandidatePathRuntime.end())
    {
        printlog(
            "[World State] Refusing staged candidate activation without prepared path-runtime ownership.");
        return false;
    }
    if (activatingStagedCandidate
        && (!stagedPathRuntimeEntry->second
            || !stagedPathRuntimeEntry->second->matchesCandidatePayload(
                *destination->loadedMap)))
    {
        printlog(
            "[World State] Refusing staged candidate activation with mismatched path-runtime ownership.");
        return false;
    }
    const bool deactivatingStagedCandidate =
        activeStagedCandidatePublication
        && canonicalKey == activeStagedCandidatePublication->displacedIdentity;
    auto returnedPathRuntimeEntry = deactivatingStagedCandidate
        ? stagedCandidatePathRuntime.find(
            activeStagedCandidatePublication->stagedStorage)
        : stagedCandidatePathRuntime.end();
    auto returnedVisibilityEntry = deactivatingStagedCandidate
        ? stagedCandidateVisibility.find(
            activeStagedCandidatePublication->stagedStorage)
        : stagedCandidateVisibility.end();
    if (deactivatingStagedCandidate
        && activeStagedCandidatePublication->pathRuntime
        && (returnedPathRuntimeEntry == stagedCandidatePathRuntime.end()
            || returnedPathRuntimeEntry->second))
    {
        printlog(
            "[World State] Refusing candidate deactivation without its reserved path-runtime return slot.");
        return false;
    }
    if (activatingStagedCandidate
        && retainedCandidateVisibility
        && !stagedVisibilityEntry->second)
    {
        printlog(
            "[World State] Refusing staged candidate activation with an empty visibility binding slot.");
        return false;
    }
    if (deactivatingStagedCandidate
        && activeStagedCandidatePublication->visibilityState
        && (returnedVisibilityEntry == stagedCandidateVisibility.end()
            || returnedVisibilityEntry->second))
    {
        printlog(
            "[World State] Refusing candidate deactivation without its reserved visibility return slot.");
        return false;
    }
    if (activatingStagedCandidate
        && (!stagedOwnerEntry->second || activeStagedCandidatePublication))
    {
        printlog(
            "[World State] Refusing staged candidate activation while another candidate publication is active or its owner is invalid.");
        return false;
    }

    MapInstance* current = activeInstance();
    if (current == destination)
    {
        return destination->loadedMap == &map;
    }
    if (activeStagedCandidatePublication && !activatingStagedCandidate
        && !deactivatingStagedCandidate)
    {
        printlog(
            "[World State] Refusing to switch away from an active staged candidate outside its teardown transaction.");
        return false;
    }
    auto transactionOwnerEntry = activatingStagedCandidate
        ? stagedOwnerEntry
        : (deactivatingStagedCandidate
            ? stagedCandidateOwners.find(
                activeStagedCandidatePublication->stagedStorage)
            : stagedCandidateOwners.end());
    AutomatiaDetachedWorld::CandidateMap* stagedSpellCandidate = nullptr;
    if (activatingStagedCandidate || deactivatingStagedCandidate)
    {
        if (transactionOwnerEntry == stagedCandidateOwners.end()
            || !transactionOwnerEntry->second)
        {
            return false;
        }
        stagedSpellCandidate =
            transactionOwnerEntry->second->candidateForWorldState();
        std::string spellOwnershipError;
        if (!stagedSpellCandidate
            || !stagedSpellCandidate->validateChanneledSpellPublication(
                deactivatingStagedCandidate, spellOwnershipError)
            || (deactivatingStagedCandidate
                && !stagedSpellCandidate->channeledSpellListsArePublished()))
        {
            printlog(
                "[World State] Refusing candidate transition with inconsistent channelled Spell ownership: %s.",
                spellOwnershipError.empty()
                    ? "candidate global list publication is not active"
                    : spellOwnershipError.c_str());
            return false;
        }
    }
    bool candidateSpellListsPublishedForAttempt = false;
    bool candidatePlayerSlotsPublished = true;
    if (deactivatingStagedCandidate)
    {
        const auto& playerBindings =
            activeStagedCandidatePublication->playerStatBindings;
        candidatePlayerSlotsPublished = !playerBindings.empty();
        for (const auto& binding : playerBindings)
        {
            bool bindingReady = binding.slot >= 0
                && binding.slot < MAXPLAYERS
                && binding.candidatePlayer && binding.candidateStats
                && binding.candidateEntityUid != 0
                && players[binding.slot] == binding.candidatePlayer
                && ::stats[binding.slot] == binding.candidateStats
                && binding.candidatePlayer->usesActiveCandidateCamera();
            if (bindingReady)
            {
                Entity* const currentCandidateEntity =
                    binding.candidatePlayer->entity;
                if (currentCandidateEntity)
                {
                    node_t* ownedEntityNode = nullptr;
                    for (node_t* node = map.entities ? map.entities->first : nullptr;
                        node; node = node->next)
                    {
                        if (node->list == map.entities
                            && node->element == currentCandidateEntity)
                        {
                            ownedEntityNode = node;
                            break;
                        }
                    }
                    if (!ownedEntityNode)
                    {
                        bindingReady = false;
                    }
                    else
                    {
                        const Sint32 entityUid = static_cast<Sint32>(
                            currentCandidateEntity->getUID());
                        const auto entityIndex = map.entities_map.find(entityUid);
                        bindingReady = currentCandidateEntity->mynode
                                == ownedEntityNode
                            && currentCandidateEntity->skill[2] == binding.slot
                            && currentCandidateEntity->getStats()
                                == binding.candidateStats
                            && entityIndex != map.entities_map.end()
                            && entityIndex->second == ownedEntityNode
                            && (currentCandidateEntity != binding.candidateEntity
                                || currentCandidateEntity->getUID()
                                    == binding.candidateEntityUid);
                    }
                }
            }
            if (!bindingReady)
            {
                candidatePlayerSlotsPublished = false;
                break;
            }
        }
    }
    if (deactivatingStagedCandidate
        && (transactionOwnerEntry == stagedCandidateOwners.end()
            || !transactionOwnerEntry->second
            || !current
            || current->key() != activeKey
            || current->loadedMap != &map
            || !candidatePlayerSlotsPublished))
    {
        const std::size_t rosterSize =
            activeStagedCandidatePublication->playerStatBindings.size();
        printlog(
            "[World State] Candidate deactivation preflight rejected: owner=%d active=%d roster=%zu key=%d map=%d published=%d.",
            transactionOwnerEntry != stagedCandidateOwners.end()
                && static_cast<bool>(transactionOwnerEntry->second),
            current != nullptr,
            rosterSize,
            current && current->key() == activeKey,
            current && current->loadedMap == &map,
            candidatePlayerSlotsPublished);
        return false;
    }

    /*
     * Never change only the identity. Packet isolation treats activeKey as
     * authoritative, so it must always describe the data actually exposed
     * through the legacy global map object.
     */
    if (!current
        || current->loadedMap != &map
        || destination->loadedMap == &map)
    {
        return false;
    }
    if (entitiesdeleted.first)
    {
        printlog(
            "[World State] Refusing to activate '%s' while entity deletion is pending.",
            canonicalKey.c_str()
        );
        return false;
    }

    map_t* destinationStorage = destination->loadedMap;
    const std::string currentIdentity = current->key();
    const std::string destinationIdentity = destination->key();
    std::unique_ptr<map_t> displacedStorage;
    std::unique_ptr<ActiveStagedCandidatePublication> stagedPublication;
    std::vector<ActiveStagedCandidatePublication::PlayerStatSlotBinding>
        stagedPlayerStatBindings;
    std::unordered_set<int> stagedCandidatePlayerPresence;
    std::array<bool, MAXPLAYERS> stagedCandidatePlayerSlots{};
    std::array<BaronyRNG::State, worldRngStreamNames.size()>
        stagedCandidateRngStreams{};
    if (activatingStagedCandidate)
    {
        const auto* candidate = stagedOwnerEntry->second->candidate();
        if (!candidate || candidate->identity() != destinationIdentity)
        {
            return false;
        }
        if (!destination->playersPresent.empty())
        {
            printlog(
                "[World State] Refusing to activate '%s': staged candidate already has published Player occupancy.",
                canonicalKey.c_str());
            return false;
        }
        try
        {
            const std::vector<std::int32_t> candidatePlayerSlots =
                candidate->playerSlots();
            if (candidatePlayerSlots.empty()
                || candidatePlayerSlots.size() > MAXPLAYERS)
            {
                return false;
            }
            stagedPlayerStatBindings.reserve(candidatePlayerSlots.size());
            stagedCandidatePlayerPresence.reserve(candidatePlayerSlots.size());
            for (std::size_t index = 0;
                index < candidatePlayerSlots.size(); ++index)
            {
                const std::int32_t slot = candidatePlayerSlots[index];
                const AutomatiaEvidence::PlayerState* const playerState =
                    candidate->playerState(slot);
                Player* const candidatePlayer = const_cast<Player*>(
                    stagedOwnerEntry->second->player(slot));
                Stat* const candidateStats = const_cast<Stat*>(
                    stagedOwnerEntry->second->stats(slot));
                Entity* const candidateEntity =
                    candidatePlayer ? candidatePlayer->entity : nullptr;
                if (slot < 0 || slot >= MAXPLAYERS
                    || (index > 0 && candidatePlayerSlots[index - 1] >= slot)
                    || !playerState || playerState->slot != slot
                    || !candidatePlayer || !candidateStats || !candidateEntity
                    || candidatePlayer->getPlayerNum() != slot
                    || !candidatePlayer->worldInstance.isValid()
                    || candidatePlayer->worldInstance.key() != destinationIdentity
                    || !candidatePlayer->usesDetachedCandidateCamera()
                    || candidateEntity->getUID() != playerState->entityUid
                    || candidateEntity->skill[2] != slot
                    || candidateEntity->getStats() != candidateStats
                    || !mapListContainsEntityPointer(
                        destinationStorage->entities, candidateEntity))
                {
                    printlog(
                        "[World State] Refusing to activate '%s': candidate Player/Stat slot %d failed ownership or identity validation.",
                        canonicalKey.c_str(), slot);
                    return false;
                }
                stagedCandidatePlayerSlots[static_cast<std::size_t>(slot)] = true;
                if (!stagedCandidatePlayerPresence.insert(slot).second)
                {
                    printlog(
                        "[World State] Refusing to activate '%s': candidate Player slot %d is duplicated in its occupancy projection.",
                        canonicalKey.c_str(), slot);
                    return false;
                }
                stagedPlayerStatBindings.push_back({
                    slot,
                    players[slot],
                    ::stats[slot],
                    candidatePlayer,
                    candidateStats,
                    candidateEntity,
                    candidateEntity->getUID()});
            }
        }
        catch (...)
        {
            printlog(
                "[World State] Refusing to activate '%s': candidate Player/Stat roster could not be prepared.",
                canonicalKey.c_str());
            return false;
        }
        if (destination->runtimeRngStreamsReady)
        {
            stagedCandidateRngStreams = destination->runtimeRngStreams;
        }
        else if (!candidateRngStreams(*candidate, stagedCandidateRngStreams))
        {
            printlog(
                "[World State] Refusing to activate '%s': candidate RNG streams are incomplete.",
                canonicalKey.c_str());
            return false;
        }
        if (!validateRngStreams(stagedCandidateRngStreams))
        {
            printlog(
                "[World State] Refusing to activate '%s': candidate RNG streams are invalid.",
                canonicalKey.c_str());
            return false;
        }
        try
        {
            displacedStorage = std::make_unique<map_t>();
            stagedPublication =
                std::make_unique<ActiveStagedCandidatePublication>();
            stagedPublication->stagedStorage = destinationStorage;
            stagedPublication->displacedStorage = displacedStorage.get();
            stagedPublication->displacedIdentity = currentIdentity;
            stagedPublication->playerStatBindings =
                std::move(stagedPlayerStatBindings);
            stagedPublication->displacedRngStreams =
                snapshotProductionRngStreams();
            stagedPublication->displacedPlayers.resize(MAXPLAYERS);
            stagedPublication->displacedPlayerEntities.resize(MAXPLAYERS);
            for (int playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
            {
                stagedPublication->displacedPlayers[
                    static_cast<std::size_t>(playerIndex)] = players[playerIndex];
                stagedPublication->displacedPlayerEntities[
                    static_cast<std::size_t>(playerIndex)] =
                        players[playerIndex] ? players[playerIndex]->entity : nullptr;
            }
        }
        catch (...)
        {
            return false;
        }
    }
    if (!ensureVisualState(*current) || !ensureVisualState(*destination))
    {
        return false;
    }

	AutomatiaWorldStateStorage::PreparedMapActivationPublication publication;
	AutomatiaWorldStateStorage::PreparedMapRegistryNodeTransfer
		stagedRegistryNodeTransfer;
	std::string publicationError;
	const bool publicationPrepared = publication.prepare(
		loadedMaps,
		&map,
		destinationStorage,
		currentIdentity,
		destinationIdentity,
		publicationError);
	if (!publicationPrepared || !publication.ready())
	{
		const char* const reason = publicationError.empty()
			? "prepared map-registry publication did not retain readiness"
			: publicationError.c_str();
		printlog(
			"[World State] Refusing to activate '%s': %s.",
			canonicalKey.c_str(),
			reason);
		return false;
	}

	if (activatingStagedCandidate || deactivatingStagedCandidate)
	{
		const map_t* const returnRegistryKey = activatingStagedCandidate
			? displacedStorage.get()
			: activeStagedCandidatePublication->stagedStorage;
		if (!stagedRegistryNodeTransfer.prepare(
				loadedMaps, destinationStorage, returnRegistryKey,
				destinationIdentity, publicationError))
		{
			printlog(
				"[World State] Refusing staged transition before mutation: map-registry node return could not be prepared (%s).",
				publicationError.c_str());
			return false;
		}
	}

	// The destination shop mask is part of the simulation context. Do not publish
	// a map whose required mask could not be allocated and initialized.
	std::unique_ptr<bool, decltype(&std::free)> preparedShopArea(nullptr, &std::free);
	if (!destination->shopArea && destination->width > 0 && destination->height > 0)
	{
		const std::size_t width = destination->width;
		const std::size_t height = destination->height;
		if (height > std::numeric_limits<std::size_t>::max() / width)
		{
			return false;
		}
		preparedShopArea.reset(static_cast<bool*>(std::calloc(width * height, sizeof(bool))));
		if (!preparedShopArea)
		{
			printlog(
				"[World State] Refusing to activate '%s': destination shop-mask storage could not be prepared before publication.",
				canonicalKey.c_str());
			return false;
		}
	}

	PreparedWorldActivationPlan activationPlan;
	if (!activationPlan.prepareDetachedMap(
		*destinationStorage, map, publicationError))
	{
		printlog(
			"[World State] Refusing to activate '%s': %s.",
			canonicalKey.c_str(),
			publicationError.c_str());
		return false;
	}
	// Every route eventually transfers this prepared handler after the active
	// identity is committed. Validate the token on the common pre-mutation path,
	// not only in staged activation, so the post-commit no-op guard in
	// publishTileIndex() is unreachable for a valid transaction.
	if (!activationPlan.tileIndexReadyFor(*destinationStorage))
	{
		printlog(
			"[World State] Refusing to activate '%s': prepared destination tile-index ownership is stale or not ready.",
			canonicalKey.c_str());
		return false;
	}

	CandidatePathRuntimeBinding preparedDestinationPathRuntime;
	if (!activatingStagedCandidate)
	{
		CandidatePathMaps preparedDestinationPathMaps;
		CandidateGateGraphs preparedDestinationGateGraphs;
		if (!activationPlan.preparePathMaps(
				*destinationStorage, preparedDestinationPathMaps, publicationError)
			|| !activationPlan.prepareGateGraphs(*destinationStorage,
				preparedDestinationPathMaps, preparedDestinationGateGraphs,
				publicationError)
			|| !preparedDestinationPathRuntime.prepare(*destinationStorage,
				preparedDestinationPathMaps, preparedDestinationGateGraphs,
				publicationError))
		{
			printlog(
				"[World State] Refusing to activate '%s': destination path maps or GateGraphs could not be prepared (%s).",
				canonicalKey.c_str(), publicationError.c_str());
			return false;
		}
		if (!preparedDestinationPathRuntime.ready()
			|| !preparedDestinationPathRuntime.matchesCandidatePayload(
				*destinationStorage))
		{
			printlog(
				"[World State] Refusing to activate '%s': prepared destination path-runtime receipt is incomplete or bound to different map storage.",
				canonicalKey.c_str());
			return false;
		}
	}
	int* const replacedDestinationGroundedPathMap =
		destination->groundedPathMap;
	int* const replacedDestinationFlyingPathMap =
		destination->flyingPathMap;
	int* publishedDestinationGroundedPathMap = nullptr;
	int* publishedDestinationFlyingPathMap = nullptr;
	int publishedDestinationPathMapZone = 1;
	int* inactiveCandidateGroundedPathMap = nullptr;
	int* inactiveCandidateFlyingPathMap = nullptr;
	bool currentSimulationContextCaptured = false;
	if (deactivatingStagedCandidate
		&& (!activeStagedCandidatePublication->pathRuntime
			|| !activeStagedCandidatePublication->pathRuntime->published()
			|| !activeStagedCandidatePublication->pathRuntime->canReplaceDisplacedRuntime(
				preparedDestinationPathRuntime, *destinationStorage)))
	{
		printlog(
			"[World State] Refusing candidate deactivation without a prepared source path-runtime replacement.");
		return false;
	}
	if (activatingStagedCandidate
		&& !retainedCandidateVisibility)
	{
		stagedPublication->visibilityState.reset(
			new (std::nothrow) PreparedMapVisibilityState);
		if (!stagedPublication->visibilityState
			|| !stagedPublication->visibilityState->prepare(
				*destinationStorage, publicationError))
		{
			printlog(
				"[World State] Refusing to activate '%s': candidate visibility could not be staged (%s).",
				canonicalKey.c_str(), publicationError.c_str());
			return false;
		}
	}
	else if (activatingStagedCandidate
		&& retainedCandidateVisibility
		&& (!stagedVisibilityEntry->second
			|| !stagedVisibilityEntry->second->ready()))
	{
		printlog(
			"[World State] Refusing staged candidate activation with invalid retained visibility state.");
		return false;
	}

    // Map pointers, dimensions, floor lists, and derived vertical-navigation
    // graphs are all prepared against their future map storage before any
    // active-world pointer or ownership registry is changed.
    PreparedRuntimeReferences preparedCurrentReferences;
    PreparedRuntimeReferences preparedDestinationReferences;
    const bool preparedRuntimeReferencesReady =
        prepareRuntimeReferences(preparedCurrentReferences, *current, map)
        && prepareRuntimeReferences(
            preparedDestinationReferences, *destination, *destinationStorage)
        && preparedCurrentReferences.readyFor(*current, map)
        && preparedDestinationReferences.readyFor(
            *destination, *destinationStorage);
    if (!preparedRuntimeReferencesReady)
    {
        printlog(
            "[World State] Refusing to activate '%s': runtime references could not be prepared.",
            canonicalKey.c_str());
        return false;
    }

    std::unordered_map<int, Entity*> preparedCurrentPlayerEntities;
    std::array<Entity*, MAXPLAYERS> preparedPlayerBindings{};
    try
    {
        preparedCurrentPlayerEntities = current->playerEntities;
        for (const int playerIndex : current->playersPresent)
        {
            if (playerIndex >= 0 && playerIndex < MAXPLAYERS && players[playerIndex])
            {
                preparedCurrentPlayerEntities[playerIndex] = players[playerIndex]->entity;
            }
        }
        for (int playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
        {
            if (!players[playerIndex]
                && !(activatingStagedCandidate
                    && stagedCandidatePlayerSlots[
                        static_cast<std::size_t>(playerIndex)]))
            {
                continue;
            }
            Entity* const entity =
                AutomatiaWorldStateStorage::playerEntityForActivation(
                    *destination, playerIndex);
            if (entity
                && !mapListContainsEntityPointer(destinationStorage->entities, entity)
                && !mapListContainsEntityPointer(destinationStorage->creatures, entity))
            {
                printlog(
                    "[World State] Refusing to activate '%s': player %d entity is not owned by the destination map.",
                    canonicalKey.c_str(), playerIndex);
                return false;
            }
            preparedPlayerBindings[static_cast<std::size_t>(playerIndex)] = entity;
        }
    }
    catch (...)
    {
        printlog(
            "[World State] Refusing to activate '%s': player bindings could not be prepared.",
            canonicalKey.c_str());
        return false;
    }

    // Open and start any destination ambience silently while the current
    // channel is still owned by the active map. If decoding or channel setup
    // fails, the local token releases only its candidate resources and this
    // activation exits before mutating world ownership.
    PreparedMapAmbience preparedAmbience;
    std::string ambiencePreparationError;
    if (!prepareMapAmbience(
            *destinationStorage,
            canonicalKey,
            preparedAmbience,
            ambiencePreparationError))
    {
        printlog(
            "[World State] Refusing to activate '%s': destination ambience could not be prepared (%s).",
            canonicalKey.c_str(),
            ambiencePreparationError.c_str());
        return false;
    }
    if (!preparedAmbience.readyForCommit())
    {
        printlog(
            "[World State] Refusing to activate '%s': prepared ambience has no complete commit outcome.",
            canonicalKey.c_str());
        return false;
    }

	PreparedChunkCache preparedCandidateChunkCache;
	PreparedMapVisibilityState preparedOrdinaryVisibilityState;

    // Ordinary map switches can prepare their destination chunks directly from
    // the detached map and instance-keyed visual overlay. Build and validate
    // those GL resources before changing the active map so allocation or upload
    // failure leaves the current world and its cache untouched. Staged candidate
    // payloads are exchanged into the foreground later and retain their existing
    // rollback-scoped preparation path below.
	if (!headless && !activatingStagedCandidate)
	{
        std::string chunkPreparationError;
        if (!prepareChunkCache(*destinationStorage, DEFAULT_PLAYABLE_FLOOR,
                canonicalKey, preparedCandidateChunkCache,
                chunkPreparationError)
            || !preparedCandidateChunkCache.readyFor(*destinationStorage,
                DEFAULT_PLAYABLE_FLOOR, canonicalKey))
        {
            printlog(
                "[World State] Refusing to activate '%s': destination chunk cache could not be prepared (%s).",
                canonicalKey.c_str(),
                chunkPreparationError.empty()
                    ? "prepared cache is incomplete"
                    : chunkPreparationError.c_str());
            return false;
		}
	}
	if (!activatingStagedCandidate && !deactivatingStagedCandidate
		&& (!preparedOrdinaryVisibilityState.prepare(
			*destinationStorage, publicationError)
			|| !preparedOrdinaryVisibilityState.ready()))
	{
		printlog(
			"[World State] Refusing to activate '%s': destination visibility could not be prepared (%s).",
			canonicalKey.c_str(),
			publicationError.empty()
				? "prepared visibility state is incomplete"
				: publicationError.c_str());
		return false;
	}

    bool insertedVisibilityReturnSlot = false;
	if (activatingStagedCandidate
		&& !retainedCandidateVisibility)
    {
        try
        {
            stagedCandidateVisibility.reserve(stagedCandidateVisibility.size() + 1);
            const auto inserted = stagedCandidateVisibility.emplace(
                destinationStorage, nullptr);
            if (!inserted.second)
            {
                return false;
            }
			insertedVisibilityReturnSlot = true;
			stagedVisibilityEntry = inserted.first;
        }
        catch (...)
        {
            return false;
        }
    }

	if (activatingStagedCandidate)
	{
		if (!stagedRegistryNodeTransfer.readyForCommit())
		{
			if (insertedVisibilityReturnSlot)
			{
				stagedCandidateVisibility.erase(destinationStorage);
			}
			printlog(
				"[World State] Refusing candidate activation: map-registry return ownership became stale before payload mutation.");
			return false;
		}
        try
        {
            ownedMapStorage.reserve(ownedMapStorage.size() + 1);
            const auto insertedStorage = ownedMapStorage.insert(displacedStorage.get());
            if (!insertedStorage.second)
            {
                if (insertedVisibilityReturnSlot)
                {
                    stagedCandidateVisibility.erase(destinationStorage);
                }
                return false;
            }
        }
        catch (...)
        {
            if (insertedVisibilityReturnSlot)
            {
                stagedCandidateVisibility.erase(destinationStorage);
            }
            return false;
        }
        if (!stagedOwnerEntry->second->exchangePayloadForTransaction(
                map, publicationError))
        {
            printlog(
                "[World State] Refusing candidate activation: staged payload exchange failed (%s).",
                publicationError.c_str());
            ownedMapStorage.erase(displacedStorage.get());
            if (insertedVisibilityReturnSlot)
            {
                stagedCandidateVisibility.erase(destinationStorage);
            }
            return false;
        }
        if (!stagedOwnerEntry->second->moveDisplacedPayloadForTransaction(
                *displacedStorage, publicationError))
        {
            printlog(
                "[World State] Refusing candidate activation: displaced payload transfer failed (%s).",
                publicationError.c_str());
            (void)stagedOwnerEntry->second->rollbackPayloadForTransaction();
            ownedMapStorage.erase(displacedStorage.get());
            if (insertedVisibilityReturnSlot)
            {
                stagedCandidateVisibility.erase(destinationStorage);
            }
            return false;
        }
    }
	if (deactivatingStagedCandidate)
	{
		if (!publication.readyForCommit(activeKey))
		{
			printlog(
				"[World State] Refusing candidate deactivation: map-registry publication identities became stale before payload mutation.");
			return false;
		}
		if (!stagedRegistryNodeTransfer.readyForCommit())
		{
			printlog(
				"[World State] Refusing candidate deactivation: map-registry return ownership became stale before payload mutation.");
			return false;
		}
        std::string candidateValidationError;
        if (!transactionOwnerEntry->second->returnPayloadToStagingForTransaction(
                map, candidateValidationError))
        {
			printlog("[World State] Candidate deactivation payload return failed: %s.",
				candidateValidationError.c_str());
			return false;
		}
		invalidatePlayableFloorPathMaps();
		if (!activeStagedCandidatePublication->pathRuntime->replaceDisplacedRuntime(
				preparedDestinationPathRuntime, *destinationStorage))
		{
			std::string rollbackError;
			if (!transactionOwnerEntry->second->exchangePayloadForTransaction(
					map, rollbackError))
			{
				printlog(
					"[World State] Candidate path-runtime replacement failed and candidate payload rollback also failed (%s).",
					rollbackError.c_str());
			}
			else
			{
				printlog(
					"[World State] Candidate deactivation was refused because its prepared source path runtime could not be adopted.");
			}
			return false;
		}
		stagedSpellCandidate->restoreChanneledSpellLists();
	}

    // Candidate publication of GateGraph/path maps and visibility buffers can
    // still reject stale bindings. Perform both while the candidate payload is
    // reversible and before changing activeKey, loadedMaps, Player/Stat slots,
    // or per-instance runtime references. A failed service publication restores
    // the old foreground payload and leaves the staged candidate owned off-line.
    if (activatingStagedCandidate)
    {
        // Capture the displaced world's mutable simulation context before the
        // candidate path binding temporarily installs its own globals. Capturing
        // after that publication would associate candidate path pointers with the
        // displaced map and lose the source map's runtime path state.
        captureLegacySimulationContext(*current);

        bool candidateVisualStateSwitchedForAttempt = false;
        bool candidateRuntimeLightsRestoredForAttempt = false;
        bool candidateRuntimeLightsReadyForCommit = false;
        bool candidateVisibilityReadyForCommit = false;
        const auto rollbackPreparedCandidatePublication =
            [&](const char* reason) noexcept
        {
            if (candidateRuntimeLightsRestoredForAttempt)
            {
                if (!stagedSpellCandidate
                    || !stagedSpellCandidate->rollbackRuntimeLightsForActivation())
                {
                    printlog(
                        "[World State] Candidate activation rollback could not remove candidate Light fields after %s.",
                        reason);
                    return false;
                }
                candidateRuntimeLightsRestoredForAttempt = false;
				if (!stagedSpellCandidate->runtimeLightsCommitted()
					&& stagedSpellCandidate->lightmapAccumulatorState())
				{
					std::string accumulatorRollbackError;
					if (!stagedSpellCandidate->restoreLightmapAccumulatorsForActivation(
							accumulatorRollbackError))
					{
						printlog(
							"[World State] Candidate activation rollback could not restore exact lightmap accumulator state after %s: %s.",
							reason, accumulatorRollbackError.c_str());
						return false;
					}
				}
            }
            if (candidateVisualStateSwitchedForAttempt)
            {
                // Reverse candidate -> displaced visual publication while the
                // candidate map payload is still active. Light teardown above
                // therefore subtracts from its own map-affine lightmaps.
                swapActiveVisualState(*destination->visualState);
                swapActiveVisualState(*current->visualState);
                candidateVisualStateSwitchedForAttempt = false;
            }
            if (stagedPathRuntimeEntry != stagedCandidatePathRuntime.end()
                && stagedPathRuntimeEntry->second)
            {
                stagedPathRuntimeEntry->second->detach();
            }
            // reserve() may rehash stagedCandidateVisibility when this candidate
            // needs a new return slot. Only dereference the captured iterator when
            // its entry existed before that reserve and therefore stayed stable.
            if (retainedCandidateVisibility && stagedVisibilityEntry->second)
            {
                stagedVisibilityEntry->second->detach();
            }
            if (stagedPublication && stagedPublication->visibilityState)
            {
                stagedPublication->visibilityState->detach();
            }
            if (retainedCandidateVisibility && stagedPublication
                && stagedPublication->visibilityState)
            {
                // A retained candidate keeps its visibility token in the return
                // slot when activation rolls back. The slot was validated before
                // publication and this iterator remains stable on this path.
                assert(!stagedVisibilityEntry->second);
                stagedVisibilityEntry->second =
                    std::move(stagedPublication->visibilityState);
            }

            if (!stagedOwnerEntry->second->rollbackPayloadForTransaction())
            {
                printlog(
                    "[World State] Candidate activation rollback could not return its staged payload after %s.",
                    reason);
                return false;
            }
            if (candidateSpellListsPublishedForAttempt && stagedSpellCandidate)
            {
                stagedSpellCandidate->restoreChanneledSpellLists();
                candidateSpellListsPublishedForAttempt = false;
            }
            swapLoadedMapState(map, *displacedStorage);
            ownedMapStorage.erase(displacedStorage.get());
            if (insertedVisibilityReturnSlot)
            {
                stagedCandidateVisibility.erase(destinationStorage);
            }
            printlog(
                "[World State] Candidate activation rolled back before publication commit: %s.",
                reason);
            return false;
        };

        std::string servicePublicationError;
        invalidatePlayableFloorPathMaps();
        if (!stagedPathRuntimeEntry->second->publish(
                map, servicePublicationError))
        {
            return rollbackPreparedCandidatePublication(
                servicePublicationError.c_str());
        }

		PreparedMapVisibilityState* visibilityToPublish =
			retainedCandidateVisibility
				? stagedVisibilityEntry->second.get()
                : stagedPublication->visibilityState.get();
        if (!visibilityToPublish || !visibilityToPublish->publish(map))
        {
            return rollbackPreparedCandidatePublication(
                "candidate visibility publication rejected its prepared bindings");
        }

        if (!stagedSpellCandidate->publishChanneledSpellLists(
                servicePublicationError))
        {
            return rollbackPreparedCandidatePublication(
                servicePublicationError.c_str());
        }
        candidateSpellListsPublishedForAttempt = true;

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
        if (activationFailurePoint
            == ActivationFailurePoint::AfterCandidateServicesPublished)
        {
            activationFailurePoint = ActivationFailurePoint::None;
            return rollbackPreparedCandidatePublication(
                "injected post-service-publication failure");
        }
#endif

        // A runtime Light owns contribution tiles allocated against the active
        // map's lightmaps. Install the candidate visual state before invoking
        // production Light constructors, while the candidate payload remains
        // reversible and before publishing activeKey or Player/Stat bindings.
        swapActiveVisualState(*current->visualState);
        swapActiveVisualState(*destination->visualState);
        candidateVisualStateSwitchedForAttempt = true;
        candidateRuntimeLightsRestoredForAttempt = true;
        try
        {
            ensureActiveLightmapDimensions(map);
            // A same-sized detached lightmap may still contain an earlier visual
            // payload. Rebuild the normal map baseline before applying captured
            // Light fields, otherwise restore accumulates onto stale values.
            if (!destination->runtimeInitialized
                && !stagedSpellCandidate->runtimeLightsCommitted())
            {
                initializeMapLightmapBase(map);
            }
        }
        catch (const std::exception& exception)
        {
            return rollbackPreparedCandidatePublication(exception.what());
        }
        catch (...)
        {
            return rollbackPreparedCandidatePublication(
                "candidate Light-map storage allocation failed");
        }
        if (!stagedSpellCandidate->restoreRuntimeLightsForActivation(
                servicePublicationError))
        {
            return rollbackPreparedCandidatePublication(
                servicePublicationError.empty()
                    ? "candidate runtime Light reconstruction failed"
                    : servicePublicationError.c_str());
        }
		if (!stagedSpellCandidate->runtimeLightsCommitted()
			&& stagedSpellCandidate->lightmapAccumulatorState()
			&& !stagedSpellCandidate->restoreLightmapAccumulatorsForActivation(
				servicePublicationError))
		{
			return rollbackPreparedCandidatePublication(
				servicePublicationError.empty()
					? "candidate aggregate lightmap restoration failed"
					: servicePublicationError.c_str());
		}
        candidateRuntimeLightsReadyForCommit = true;
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
        if (activationFailurePoint
            == ActivationFailurePoint::AfterRuntimeLightsRestored)
        {
            activationFailurePoint = ActivationFailurePoint::None;
            return rollbackPreparedCandidatePublication(
                "injected post-runtime-Light reconstruction failure");
        }
#endif
        if (!headless)
        {
            std::string chunkPreparationError;
            if (!prepareChunkCache(map, DEFAULT_PLAYABLE_FLOOR,
                    canonicalKey, preparedCandidateChunkCache,
                    chunkPreparationError))
            {
                return rollbackPreparedCandidatePublication(
                    chunkPreparationError.empty()
                        ? "candidate chunk-cache construction failed"
                        : chunkPreparationError.c_str());
            }
        }

        // CandidatePathRuntimeBinding::ready() requires both prepared maps,
        // and publish() installs them before this transaction reaches the
        // irreversible active-key commit. Check the published globals while
        // rollback is still available so the post-commit legacy fallback never
        // has to allocate path maps for a staged candidate.
        if (!pathMapGrounded || !pathMapFlying)
        {
            return rollbackPreparedCandidatePublication(
                "candidate path-runtime publication did not install both path maps");
        }

        const auto visibilityReturnEntry =
            stagedCandidateVisibility.find(destinationStorage);
        if (visibilityReturnEntry == stagedCandidateVisibility.end())
        {
            return rollbackPreparedCandidatePublication(
                "candidate visibility return slot is missing before commit");
        }
        if (retainedCandidateVisibility)
        {
            if (!visibilityReturnEntry->second
                || !visibilityReturnEntry->second->ready()
                || !stagedPublication
                || stagedPublication->visibilityState)
            {
                return rollbackPreparedCandidatePublication(
                    "retained candidate visibility state is not ready for ownership transfer");
            }
            // Move the retained token into its publication owner before leaving
            // the rollback scope. If a later precommit check rejects activation,
            // rollbackPreparedCandidatePublication() returns it to this slot.
            stagedPublication->visibilityState =
                std::move(visibilityReturnEntry->second);
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
            if (activationFailurePoint
                == ActivationFailurePoint::AfterRetainedVisibilityTransferred)
            {
                activationFailurePoint = ActivationFailurePoint::None;
                return rollbackPreparedCandidatePublication(
                    "injected failure after retained visibility transfer");
            }
#endif
        }
        else if (visibilityReturnEntry->second
            || !stagedPublication->visibilityState
            || !stagedPublication->visibilityState->ready())
        {
            return rollbackPreparedCandidatePublication(
                "new candidate visibility state or its empty return slot is not ready");
        }
        candidateVisibilityReadyForCommit = visibilityToPublish
            && visibilityToPublish->ready();
        if (!candidateVisibilityReadyForCommit)
        {
            return rollbackPreparedCandidatePublication(
                "candidate visibility ownership token became stale before commit");
        }

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
		if (activationFailurePoint
			== ActivationFailurePoint::StaleCandidatePlayerBindingBeforeCommit)
		{
			activationFailurePoint = ActivationFailurePoint::None;
			if (stagedPublication
				&& !stagedPublication->playerStatBindings.empty()
				&& stagedPublication->playerStatBindings.front().candidatePlayer)
			{
				stagedPublication->playerStatBindings.front().candidatePlayer->entity = nullptr;
			}
		}
#endif

		bool candidatePlayerStatOwnershipReadyForCommit = false;
		bool candidatePlayerOccupancyReadyForCommit = false;
		const auto candidatePlayerBindingsReadyForCommit = [&]() noexcept
		{
			if (!stagedPublication
				|| stagedPublication->playerStatBindings.empty()
				|| stagedPublication->playerStatBindings.size()
					!= stagedCandidatePlayerPresence.size()
				|| !destination->playersPresent.empty()
				|| !stagedSpellCandidate)
			{
				return false;
			}
			std::array<bool, MAXPLAYERS> validatedSlots{};
			for (const auto& binding : stagedPublication->playerStatBindings)
			{
				if (binding.slot < 0 || binding.slot >= MAXPLAYERS
					|| validatedSlots[static_cast<std::size_t>(binding.slot)]
					|| !stagedCandidatePlayerSlots[
						static_cast<std::size_t>(binding.slot)]
					|| stagedCandidatePlayerPresence.count(binding.slot) != 1
					|| players[binding.slot] != binding.previousPlayer
					|| ::stats[binding.slot] != binding.previousStats
					|| !binding.candidatePlayer || !binding.candidateStats
					|| !binding.candidateEntity || binding.candidateEntityUid == 0
					|| binding.candidateEntityUid
						> static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max())
					|| binding.candidatePlayer->getPlayerNum() != binding.slot
					|| !binding.candidatePlayer->worldInstance.matches(destination->identity)
					|| !binding.candidatePlayer->usesDetachedCandidateCamera()
					|| binding.candidatePlayer->entity != binding.candidateEntity
					|| binding.candidateEntity->getUID() != binding.candidateEntityUid
					|| binding.candidateEntity->skill[2] != binding.slot
					|| binding.candidateEntity->getStats() != binding.candidateStats)
				{
					return false;
				}
				const AutomatiaEvidence::PlayerState* const playerState =
					stagedSpellCandidate->playerState(binding.slot);
				if (!playerState || playerState->slot != binding.slot
					|| playerState->entityUid != binding.candidateEntityUid
					|| !mapListContainsEntityPointer(map.entities,
						binding.candidateEntity))
				{
					return false;
				}
				const auto entityNode = map.entities_map.find(
					static_cast<Sint32>(binding.candidateEntityUid));
				if (entityNode == map.entities_map.end() || !entityNode->second
					|| entityNode->second->list != map.entities
					|| entityNode->second->element != binding.candidateEntity
					|| binding.candidateEntity->mynode != entityNode->second)
				{
					return false;
				}
				validatedSlots[static_cast<std::size_t>(binding.slot)] = true;
			}
			candidatePlayerStatOwnershipReadyForCommit = true;
			candidatePlayerOccupancyReadyForCommit =
				validatedSlots == stagedCandidatePlayerSlots
				&& stagedCandidatePlayerPresence.size()
					== stagedPublication->playerStatBindings.size()
				&& destination->playersPresent.empty();
			return candidatePlayerOccupancyReadyForCommit;
		};
		if (!candidatePlayerBindingsReadyForCommit())
		{
			return rollbackPreparedCandidatePublication(
				"candidate Player/Stat/occupancy bindings became stale before publication commit");
		}

		if (!activationPlan.tileIndexReadyFor(map))
		{
			return rollbackPreparedCandidatePublication(
				"candidate tile-index publication is stale or not ready");
        }
        if (!headless
            && !preparedCandidateChunkCache.readyFor(map,
                DEFAULT_PLAYABLE_FLOOR, canonicalKey))
        {
            return rollbackPreparedCandidatePublication(
                "candidate render chunk cache is not ready for the destination floor");
        }
		if (!publication.readyForCommit(activeKey))
		{
			return rollbackPreparedCandidatePublication(
				"map-registry publication identities became stale before publication commit");
		}
		if (!stagedRegistryNodeTransfer.readyForCommit())
		{
			return rollbackPreparedCandidatePublication(
				"candidate map-registry return ownership became stale before publication commit");
		}

		// This receipt is issued only after WorldState has checked the exact
		// candidate payload, runtime references, Player/Stat occupants, published
		// path and visibility services, reconstructed Lights, renderer preparation,
		// RNG snapshots, tile index, ambience token, and both registry transfers.
		// OpenAL's final channel recheck is intentionally not an authoritative
		// prerequisite: failure keeps the prior ambience as a presentation fallback.
		WorldPublicationReadinessReceipt readinessReceipt;
		const bool candidateShopAreaReadyForCommit = destination->shopArea
			|| (destination->width > 0 && destination->height > 0
				&& preparedShopArea != nullptr);
		const bool stagedStorageAndRegistryReady = stagedPublication
			&& stagedPublication->stagedStorage == destinationStorage
			&& stagedOwnerEntry != stagedCandidateOwners.end()
			&& stagedOwnerEntry->second
			&& destination->loadedMap == destinationStorage
			&& candidateShopAreaReadyForCommit
			&& stagedPublication->displacedStorage == displacedStorage.get()
			&& publication.readyForCommit(activeKey)
			&& stagedRegistryNodeTransfer.readyForCommit();
		readinessReceipt.mapStorageAndRegistry = stagedStorageAndRegistryReady;
		readinessReceipt.runtimeReferences = preparedRuntimeReferencesReady;
		readinessReceipt.playerStatOwnership =
			candidatePlayerStatOwnershipReadyForCommit;
		readinessReceipt.playerOccupancy =
			candidatePlayerOccupancyReadyForCommit;
		readinessReceipt.pathRuntime =
			stagedPathRuntimeEntry != stagedCandidatePathRuntime.end()
			&& stagedPathRuntimeEntry->second
			&& stagedPathRuntimeEntry->second->published()
			&& pathMapGrounded && pathMapFlying;
		readinessReceipt.visibility = candidateVisibilityReadyForCommit;
		readinessReceipt.runtimeLights = candidateRuntimeLightsReadyForCommit;
		readinessReceipt.rendererResources = headless
			|| preparedCandidateChunkCache.readyFor(
				map, DEFAULT_PLAYABLE_FLOOR, canonicalKey);
		readinessReceipt.rngStreams = validateRngStreams(stagedCandidateRngStreams);
		readinessReceipt.tileIndex = activationPlan.tileIndexReadyFor(map);
		readinessReceipt.ambienceToken = preparedAmbience.readyForCommit();
		readinessReceipt.noFailAuthoritativeCommitTail =
			noexcept(publication.commit(activeKey))
			&& noexcept(stagedRegistryNodeTransfer.commit())
			&& noexcept(stagedSpellCandidate->commitRuntimeLightsForActivation())
			&& noexcept(std::declval<Player&>().bindCandidateCameraToActiveSlot())
			&& noexcept(players[0] = nullptr)
			&& noexcept(::stats[0] = nullptr)
			&& noexcept(std::declval<Player&>().entity = nullptr)
			&& noexcept(current->playerEntities.swap(preparedCurrentPlayerEntities))
			&& noexcept(current->loadedMap = static_cast<map_t*>(nullptr))
			&& noexcept(destination->loadedMap = static_cast<map_t*>(nullptr))
			&& noexcept(destination->shopArea = static_cast<bool*>(nullptr))
			&& noexcept(activeStagedCandidatePublication =
				std::move(stagedPublication))
			&& noexcept(stagedPublication->pathRuntime =
				std::move(stagedPathRuntimeEntry->second))
			&& noexcept(destination->playersPresent.swap(
				stagedCandidatePlayerPresence))
			&& noexcept(destination->simulationActive = true)
			&& noexcept(destination->runtimeRngStreams = stagedCandidateRngStreams)
			&& noexcept(destination->runtimeRngStreamsReady = true)
			&& noexcept(publishRngStreams(stagedCandidateRngStreams))
			&& noexcept(publishRuntimeReferences(
				*current, preparedCurrentReferences))
			&& noexcept(publishRuntimeReferences(
				*destination, preparedDestinationReferences))
			&& noexcept(applyLegacySimulationContext(*destination, false))
			&& noexcept(activationPlan.publishTileIndex(TileEntityList, map))
			&& noexcept(commitPreparedChunkCache(preparedCandidateChunkCache));
		activationPlan.recordWorldPublicationReadiness(map, readinessReceipt);
		if (!activationPlan.completeForWorldPublication())
		{
			return rollbackPreparedCandidatePublication(
				"aggregate world-publication readiness receipt is incomplete");
		}
    }

    if (activatingStagedCandidate
        && stagedPathRuntimeEntry != stagedCandidatePathRuntime.end())
    {
        stagedPublication->pathRuntime = std::move(stagedPathRuntimeEntry->second);
    }
	// Ordinary activation uses the same reversible visibility preparation as a
	// staged candidate. Publish the already-allocated buffers as the final
	// fallible precommit step, then retire the displaced buffers only after the
	// active map identity has committed.
	if (!activatingStagedCandidate && !deactivatingStagedCandidate
		&& !publication.readyForCommit(activeKey))
	{
		printlog(
			"[World State] Refusing to activate '%s': map-registry publication identities became stale before map mutation.",
			canonicalKey.c_str());
		return false;
	}
	if (!activatingStagedCandidate && !deactivatingStagedCandidate
		&& !preparedOrdinaryVisibilityState.publish(*destinationStorage))
	{
		printlog(
			"[World State] Refusing to activate '%s': prepared destination visibility bindings became stale before publication.",
			canonicalKey.c_str());
		return false;
	}

	if (!activatingStagedCandidate && !deactivatingStagedCandidate)
	{
		swapActiveVisualState(*current->visualState);
		swapLoadedMapState(map, *destinationStorage);
		swapActiveVisualState(*destination->visualState);
		try
		{
			// These legacy helpers can allocate. Run them while map and visual
			// ownership is still reversible, so failure leaves the prior active
			// world and its lightmaps installed.
			ensureActiveLightmapDimensions(map);
			if (!destination->runtimeInitialized)
			{
				initializeMapAmbientLightmap(map);
			}
		}
		catch (const std::exception& exception)
		{
			preparedOrdinaryVisibilityState.detach();
			swapActiveVisualState(*destination->visualState);
			swapLoadedMapState(map, *destinationStorage);
			swapActiveVisualState(*current->visualState);
			printlog(
				"[World State] Refusing to activate '%s': destination lightmap preparation failed before publication (%s).",
				canonicalKey.c_str(), exception.what());
			return false;
		}
		catch (...)
		{
			preparedOrdinaryVisibilityState.detach();
			swapActiveVisualState(*destination->visualState);
			swapLoadedMapState(map, *destinationStorage);
			swapActiveVisualState(*current->visualState);
			printlog(
				"[World State] Refusing to activate '%s': destination lightmap preparation failed before publication.",
				canonicalKey.c_str());
			return false;
		}
		// Preserve the outgoing world's legacy state before the prepared path
		// runtime replaces the process-wide maps and GateGraphs.
		captureLegacySimulationContext(*current);
		currentSimulationContextCaptured = true;
		invalidatePlayableFloorPathMaps();
		std::string pathPublicationError;
		if (!preparedDestinationPathRuntime.publish(map, pathPublicationError))
		{
			preparedOrdinaryVisibilityState.detach();
			swapActiveVisualState(*destination->visualState);
			swapLoadedMapState(map, *destinationStorage);
			swapActiveVisualState(*current->visualState);
			printlog(
				"[World State] Refusing to activate '%s': prepared destination path runtime became stale before commit (%s).",
				canonicalKey.c_str(), pathPublicationError.c_str());
			return false;
		}
		if (!preparedDestinationPathRuntime.canCommitPublishedOwnership())
		{
			preparedDestinationPathRuntime.detach();
			preparedOrdinaryVisibilityState.detach();
			swapActiveVisualState(*destination->visualState);
			swapLoadedMapState(map, *destinationStorage);
			swapActiveVisualState(*current->visualState);
			printlog(
				"[World State] Refusing to activate '%s': published path maps are not ready for no-fail ownership transfer.",
				canonicalKey.c_str());
			return false;
		}
		if (!publication.readyForCommit(activeKey))
		{
			preparedDestinationPathRuntime.detach();
			preparedOrdinaryVisibilityState.detach();
			swapActiveVisualState(*destination->visualState);
			swapLoadedMapState(map, *destinationStorage);
			swapActiveVisualState(*current->visualState);
			printlog(
				"[World State] Refusing to activate '%s': map-registry publication identities became stale before commit.",
				canonicalKey.c_str());
			return false;
		}
		if (!headless
			&& !preparedCandidateChunkCache.readyFor(map,
				DEFAULT_PLAYABLE_FLOOR, canonicalKey))
		{
			preparedDestinationPathRuntime.detach();
			preparedOrdinaryVisibilityState.detach();
			swapActiveVisualState(*destination->visualState);
			swapLoadedMapState(map, *destinationStorage);
			swapActiveVisualState(*current->visualState);
			printlog(
				"[World State] Refusing to activate '%s': prepared destination chunk cache became stale before commit.",
				canonicalKey.c_str());
			return false;
		}
	}
	else if (deactivatingStagedCandidate)
	{
		// Returning from a staged candidate first moved its payload back to the
		// stable candidate owner. Restore the displaced map and both maps' visual
		// ownership before committing the source identity. These are prepared
		// ownership swaps only. The displaced source was previously active, so its
		// initialized lightmaps and runtime Lights are restored exactly as saved.
		swapActiveVisualState(*current->visualState);
		swapLoadedMapState(map, *destinationStorage);
		swapActiveVisualState(*destination->visualState);
	}

	current->playerEntities.swap(preparedCurrentPlayerEntities);
	if (!activatingStagedCandidate && !currentSimulationContextCaptured)
	{
		captureLegacySimulationContext(*current);
		currentSimulationContextCaptured = true;
	}
	if (deactivatingStagedCandidate)
	{
		// Candidate path arrays stay owned by the retained path-runtime binding,
		// not by both that binding and the inactive MapInstance.
		inactiveCandidateGroundedPathMap = current->groundedPathMap;
		inactiveCandidateFlyingPathMap = current->flyingPathMap;
		current->groundedPathMap = nullptr;
		current->flyingPathMap = nullptr;
		current->pathMapZone = 1;
	}
	clearEntityTileIndex(preparedCurrentReferences.entities);

	publication.commit(activeKey);
	if (!activatingStagedCandidate && !deactivatingStagedCandidate)
	{
		// Transfer destination path ownership and retire displaced GateGraph state
		// only after the active identity is irreversible. The precommit readiness
		// check proves this operation is an allocation-free ownership move.
		preparedDestinationPathRuntime.commitPublishedOwnership(
			publishedDestinationGroundedPathMap,
			publishedDestinationFlyingPathMap,
			publishedDestinationPathMapZone);
		preparedOrdinaryVisibilityState.retireDisplaced();
	}
	if (activatingStagedCandidate)
    {
        stagedSpellCandidate->commitRuntimeLightsForActivation();
        stagedRegistryNodeTransfer.commit();
        (void)displacedStorage.release();
        activeStagedCandidatePublication = std::move(stagedPublication);
    }
    if (deactivatingStagedCandidate)
    {
        stagedRegistryNodeTransfer.commit();
    }
	current->loadedMap = activatingStagedCandidate
		? activeStagedCandidatePublication->displacedStorage
		: deactivatingStagedCandidate
			? const_cast<map_t*>(activeStagedCandidatePublication->stagedStorage)
			: destinationStorage;
	destination->loadedMap = &map;
	if (!activatingStagedCandidate && !deactivatingStagedCandidate)
	{
		destination->groundedPathMap = publishedDestinationGroundedPathMap;
		destination->flyingPathMap = publishedDestinationFlyingPathMap;
		destination->pathMapZone = publishedDestinationPathMapZone;
		retireUnaliasedPathMaps(
			replacedDestinationGroundedPathMap,
			replacedDestinationFlyingPathMap,
			*current,
			publishedDestinationGroundedPathMap,
			publishedDestinationFlyingPathMap);
	}
	if (activatingStagedCandidate)
    {
        for (const auto& binding :
            activeStagedCandidatePublication->playerStatBindings)
        {
            binding.candidatePlayer->bindCandidateCameraToActiveSlot();
            players[binding.slot] = binding.candidatePlayer;
            ::stats[binding.slot] = binding.candidateStats;
        }
        // Candidate Player slots are map-owned occupants even when a slot is
        // intentionally disconnected. Keep this distinct from network-client
        // state, which remains governed by client_disconnected and role checks.
        destination->playersPresent.swap(stagedCandidatePlayerPresence);
        destination->simulationActive = !destination->playersPresent.empty();
        destination->runtimeRngStreams = stagedCandidateRngStreams;
        destination->runtimeRngStreamsReady = true;
        publishRngStreams(stagedCandidateRngStreams);
    }
    if (deactivatingStagedCandidate)
    {
        const auto& previous = *activeStagedCandidatePublication;
        for (const auto& binding : previous.playerStatBindings)
        {
            binding.candidatePlayer->restoreCandidateCameraForStaging();
            players[binding.slot] = binding.previousPlayer;
            ::stats[binding.slot] = binding.previousStats;
        }
        // The reconstructed Player objects remain owned by the inactive
        // staged map, but no longer occupy the active WorldState instance.
        current->playersPresent.clear();
        current->simulationActive = false;
    }

	if (!destination->shopArea && preparedShopArea)
	{
		destination->shopArea = preparedShopArea.release();
	}
    publishRuntimeReferences(*current, preparedCurrentReferences);
    publishRuntimeReferences(*destination, preparedDestinationReferences);
    // CandidatePathRuntimeBinding already installed the staged candidate's
    // prepared maps before commit. Do not overwrite those globals from the
    // candidate MapInstance's legacy snapshot, which predates the binding.
    applyLegacySimulationContext(*destination, !activatingStagedCandidate);
    for (int playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
    {
        if (!players[playerIndex])
        {
            continue;
        }
        players[playerIndex]->entity =
            preparedPlayerBindings[static_cast<std::size_t>(playerIndex)];
    }
    if (deactivatingStagedCandidate)
    {
        const auto& previous = *activeStagedCandidatePublication;
        for (std::size_t playerIndex = 0;
            playerIndex < previous.displacedPlayers.size(); ++playerIndex)
        {
            Player* const displacedPlayer = previous.displacedPlayers[playerIndex];
            if (displacedPlayer)
            {
                displacedPlayer->entity = previous.displacedPlayerEntities[playerIndex];
            }
        }
        for (const auto& binding : previous.playerStatBindings)
        {
            if (!binding.candidatePlayer)
            {
                continue;
            }
            const auto entity = previous.stagedStorage->entities_map.find(
                static_cast<Sint32>(binding.candidateEntityUid));
            if (entity != previous.stagedStorage->entities_map.end()
                && entity->second && entity->second->list == previous.stagedStorage->entities
                && entity->second->element == binding.candidateEntity)
            {
                binding.candidatePlayer->entity = binding.candidateEntity;
            }
            else if (binding.candidatePlayer->entity == binding.candidateEntity)
            {
                binding.candidatePlayer->entity = nullptr;
            }
        }
        current->runtimeRngStreams = snapshotProductionRngStreams();
        current->runtimeRngStreamsReady = true;
        publishRngStreams(previous.displacedRngStreams);
		if (previous.pathRuntime)
		{
			previous.pathRuntime->detach();
			destination->groundedPathMap = pathMapGrounded;
			destination->flyingPathMap = pathMapFlying;
			destination->pathMapZone = pathMapZone;
			retireUnaliasedPathMaps(
				replacedDestinationGroundedPathMap,
				replacedDestinationFlyingPathMap,
				*current,
				pathMapGrounded,
				pathMapFlying,
				inactiveCandidateGroundedPathMap,
				inactiveCandidateFlyingPathMap);
			returnedPathRuntimeEntry->second =
				std::move(activeStagedCandidatePublication->pathRuntime);
		}
		if (previous.visibilityState)
		{
			previous.visibilityState->detach();
			returnedVisibilityEntry->second =
				std::move(activeStagedCandidatePublication->visibilityState);
		}
		activeStagedCandidatePublication.reset();
	}
	// A MapInstance switch is the only runtime event that replaces map ambience.
	// Playable-Z floor changes keep this identity and therefore never restart it.
	const auto ambienceCommitResult = commitPreparedMapAmbience(preparedAmbience);
	if (ambienceCommitResult == MapAmbienceCommitResult::PreviousRetained)
	{
		printlog("[World State] Destination world is active; its ambience could not be verified, so the prior ambience was retained as a presentation fallback.");
	}

	/*
	 * activate() swaps map storage directly and therefore bypasses loadMap()'s
	 * camera-vismap allocation and the normal post-load chunk rebuild. Keeping
	 * buffers or chunks from the previous floor is unsafe even when two
	 * procedural maps have identical dimensions: occlusionCulling() writes
	 * width * height entries and the chunk meshes still contain the previous
	 * floor's geometry.
	 */
	if ( !headless )
	{
		if (activatingStagedCandidate)
		{
			commitPreparedChunkCache(preparedCandidateChunkCache);
		}
		else
		{
			commitPreparedChunkCache(preparedCandidateChunkCache);
		}
	}

	// Destination entity tile buckets and list nodes were prepared while the
	// map was detached. The old global index was emptied above, so this swap
	// publishes the prepared buckets without allocating.
	activationPlan.publishTileIndex(TileEntityList, map);
	// Ordinary transitions transfer a fully prepared path-map pair and GateGraphs
	// before commit; staged returns restore the replacement installed into the
	// published candidate binding. Never repair this authoritative service with an
	// allocating post-commit generatePathMaps() call.
	if (!pathMapGrounded || !pathMapFlying)
	{
		printlog(
			"[World State] Internal publication invariant violated: active path maps are absent after world commit.");
	}
    return true;
}

const MapInstance* WorldState::activeInstance() const
{
    return activeKey.empty() ? nullptr : find(activeKey);
}

MapInstance* WorldState::activeInstance()
{
    return activeKey.empty() ? nullptr : find(activeKey);
}

const WorldInstanceIdentity* WorldState::activeIdentity() const
{
    const MapInstance* instance = activeInstance();
    return instance ? &instance->identity : nullptr;
}

const MapInstance* WorldState::find(const std::string& canonicalKey) const
{
    const auto found = instances.find(canonicalKey);
    return found == instances.end() ? nullptr : &found->second;
}

MapInstance* WorldState::find(const std::string& canonicalKey)
{
    const auto found = instances.find(canonicalKey);
    return found == instances.end() ? nullptr : &found->second;
}

const MapInstance* WorldState::instanceFor(const map_t& loadedMap) const
{
    const auto key = loadedMaps.find(&loadedMap);
    return key == loadedMaps.end() ? nullptr : find(key->second);
}

MapInstance* WorldState::instanceFor(map_t& loadedMap)
{
    const auto key = loadedMaps.find(&loadedMap);
    return key == loadedMaps.end() ? nullptr : find(key->second);
}

map_t* WorldState::mapForEntities(const list_t* entities) const
{
    if (!entities)
    {
        return nullptr;
    }
    for (const auto& entry : instances)
    {
        const MapInstance& instance = entry.second;
        if (instance.loadedMap && instance.loadedMap->entities == entities)
        {
            return instance.loadedMap;
        }
    }
    return nullptr;
}

Entity* WorldState::playerEntityFor(
    const std::string& canonicalKey,
    int playerIndex
) const
{
    const MapInstance* instance = find(canonicalKey);
    if (!instance)
    {
        return nullptr;
    }
    const auto found = instance->playerEntities.find(playerIndex);
    return found == instance->playerEntities.end() ? nullptr : found->second;
}

const WorldInstanceIdentity* WorldState::identityFor(const map_t& loadedMap) const
{
    const MapInstance* instance = instanceFor(loadedMap);
    return instance ? &instance->identity : nullptr;
}

bool WorldState::placePlayer(int playerIndex, const map_t& loadedMap)
{
    if (playerIndex < 0 || playerIndex >= MAXPLAYERS || !players[playerIndex])
    {
        return false;
    }
    MapInstance* destination = nullptr;
    const auto loaded = loadedMaps.find(&loadedMap);
    if (loaded != loadedMaps.end())
    {
        destination = find(loaded->second);
    }
    if (!destination)
    {
        return false;
    }
    if (destination != activeInstance() || &loadedMap != &map)
    {
        return false;
    }

    Entity* playerEntity = players[playerIndex]->entity;
    removePlayer(playerIndex);
    players[playerIndex]->worldInstance = destination->identity;
    destination->playersPresent.insert(playerIndex);
    destination->playerEntities[playerIndex] = playerEntity;
    destination->simulationActive = true;
    return true;
}

void WorldState::removePlayer(int playerIndex)
{
    if (playerIndex < 0 || playerIndex >= MAXPLAYERS)
    {
        return;
    }
    for (auto& instance : instances)
    {
        instance.second.playersPresent.erase(playerIndex);
        instance.second.playerEntities.erase(playerIndex);
        if (instance.second.playersPresent.empty())
        {
            instance.second.simulationActive = false;
        }
    }
}

std::size_t WorldState::instanceCount() const
{
    return instances.size();
}

std::vector<std::string> WorldState::occupiedLoadedInstanceKeys() const
{
    std::vector<std::string> keys;
    occupiedLoadedInstanceKeys(keys);
    return keys;
}

void WorldState::occupiedLoadedInstanceKeys(std::vector<std::string>& keys) const
{
    keys.clear();
    keys.reserve(instances.size());
    for (const auto& entry : instances)
    {
        const MapInstance& instance = entry.second;
        if (instance.loadedMap && !instance.playersPresent.empty())
        {
            keys.push_back(entry.first);
        }
    }
    std::sort(keys.begin(), keys.end());
}

std::vector<MapInstanceSummary> WorldState::instanceSummaries() const
{
    std::vector<MapInstanceSummary> summaries;
    summaries.reserve(instances.size());
    for (const auto& entry : instances)
    {
        const MapInstance& instance = entry.second;
        MapInstanceSummary summary;
        summary.identity = instance.identity;
        summary.playersPresent.assign(
            instance.playersPresent.begin(),
            instance.playersPresent.end()
        );
        std::sort(summary.playersPresent.begin(), summary.playersPresent.end());
        summary.width = instance.width;
        summary.height = instance.height;
        summary.playableFloors = instance.playableFloors;
        summary.dungeonLevel = instance.dungeonLevel;
        summary.mapSeed = instance.mapSeed;
        summary.nextEntityUid = instance.nextEntityUid;
        summary.hasGroundedPathMap = instance.groundedPathMap != nullptr;
        summary.hasFlyingPathMap = instance.flyingPathMap != nullptr;
        summary.hasShopArea = instance.shopArea != nullptr;
        summary.nextPersistentId = instance.nextPersistentId;
        summary.simulationTick = instance.simulationTick;
        summary.loaded = instance.loadedMap != nullptr;
        summary.dirty = instance.dirty;
        summary.simulationActive = instance.simulationActive;
        summary.runtimeInitialized = instance.runtimeInitialized;
        summary.secretLevel = instance.secretLevel;
        summary.darkMap = instance.darkMap;
        summary.ownedStorage =
            instance.loadedMap
            && ownedMapStorage.count(instance.loadedMap) != 0;
        summaries.push_back(std::move(summary));
    }
    std::sort(
        summaries.begin(),
        summaries.end(),
        [](const MapInstanceSummary& first, const MapInstanceSummary& second)
        {
            return first.identity.key() < second.identity.key();
        }
    );
    return summaries;
}

bool WorldState::playerSharesInstance(int playerIndex, const map_t& loadedMap) const
{
    if (playerIndex < 0 || playerIndex >= MAXPLAYERS || !players[playerIndex])
    {
        return false;
    }
    const WorldInstanceIdentity* mapIdentity = identityFor(loadedMap);
    return mapIdentity && players[playerIndex]->worldInstance.matches(*mapIdentity);
}

bool WorldState::playerSharesActiveInstance(int playerIndex) const
{
    if (playerIndex < 0 || playerIndex >= MAXPLAYERS || !players[playerIndex])
    {
        return false;
    }
    const WorldInstanceIdentity* identity = activeIdentity();
    return identity && players[playerIndex]->worldInstance.matches(*identity);
}

bool WorldState::markRuntimeInitialized(map_t& loadedMap)
{
    MapInstance* instance = instanceFor(loadedMap);
    if (!instance)
    {
        return false;
    }
    instance->runtimeInitialized = true;
    if (instance == activeInstance() && &loadedMap == &map)
    {
        for (const int playerIndex : instance->playersPresent)
        {
            if (playerIndex >= 0
                && playerIndex < MAXPLAYERS
                && players[playerIndex])
            {
                instance->playerEntities[playerIndex] =
                    players[playerIndex]->entity;
            }
        }
    }
    return true;
}

bool WorldState::rebuildVerticalNavigation(map_t& loadedMap)
{
    MapInstance* instance = instanceFor(loadedMap);
    if (!instance || instance->loadedMap != &loadedMap)
    {
        return false;
    }
    const bool rebuilt = rebuildVerticalNavigationGraphFromMap(
        instance->verticalNavigation, instance->key(), loadedMap);
    instance->playableFloors.clear();
    instance->playableFloors.reserve(loadedMap.playableFloors.floors.size());
    for (const PlayableFloorData& floor : loadedMap.playableFloors.floors)
    {
        instance->playableFloors.push_back(floor.id);
    }
    if (instance->playableFloors.empty())
    {
        instance->playableFloors.push_back(DEFAULT_PLAYABLE_FLOOR);
    }
    return rebuilt;
}

void WorldState::refreshActiveContext()
{
    MapInstance* instance = activeInstance();
    if (!instance || instance->loadedMap != &map)
    {
        return;
    }
    refreshRuntimeReferences(*instance);
    captureLegacySimulationContext(*instance);
}

AutomatiaParty::PartyManager& WorldState::partyManager()
{
    return persistentPartyManager;
}

const AutomatiaParty::PartyManager& WorldState::partyManager() const
{
    return persistentPartyManager;
}

bool WorldState::clear()
{
    // A live startup binding shares ownership of the candidate. Preserve it
    // if WorldState is cleared while production code still borrows its graph.
    for (const auto& candidate : candidateOwners)
    {
        if (candidate.second && candidate.second.use_count() != 1)
        {
            printlog("[World State] Clear refused: candidate owner for %p has %ld outstanding lease(s).\n",
                static_cast<const void*>(candidate.first),
                static_cast<long>(candidate.second.use_count() - 1));
            return false;
        }
    }
    for (const auto& candidate : stagedCandidateOwners)
    {
        if (candidate.second && candidate.second.use_count() != 1)
        {
            printlog("[World State] Clear refused: staged candidate owner for %p has %ld outstanding lease(s).\n",
                static_cast<const void*>(candidate.first),
                static_cast<long>(candidate.second.use_count() - 1));
            return false;
        }
    }

    // Retiring detached simulation allocations happens after active candidate
    // rollback and context restoration. Prepare bounded pointer storage first,
    // so bookkeeping cannot allocate after those ownership changes and leave a
    // freed path map recorded in a still-live MapInstance if allocation fails.
    if (instances.size() > std::numeric_limits<std::size_t>::max() / 2)
    {
        printlog("[World State] Clear refused: simulation retirement bookkeeping size overflowed.\n");
        return false;
    }
    std::vector<int*> retiredPathMaps;
    std::vector<bool*> retiredShopAreas;
    std::string restoredActiveKey;
    try
    {
        retiredPathMaps.reserve(instances.size() * 2);
        retiredShopAreas.reserve(instances.size());
        if (activeStagedCandidatePublication)
        {
            restoredActiveKey =
                activeStagedCandidatePublication->displacedIdentity;
        }
    }
    catch (...)
    {
        printlog("[World State] Clear refused: simulation retirement bookkeeping could not be prepared.\n");
        return false;
    }

    if (activeStagedCandidatePublication)
    {
        ActiveStagedCandidatePublication& publication =
            *activeStagedCandidatePublication;
        const auto ownerEntry = stagedCandidateOwners.find(
            publication.stagedStorage);
        MapInstance* candidateInstance = activeInstance();
        MapInstance* displacedInstance = find(publication.displacedIdentity);
        bool playerSlotsConsistent = !publication.playerStatBindings.empty();
        for (const auto& binding : publication.playerStatBindings)
        {
            if (binding.slot < 0 || binding.slot >= MAXPLAYERS
                || !binding.candidatePlayer || !binding.candidateStats
                || binding.candidateEntityUid == 0
                || players[binding.slot] != binding.candidatePlayer
                || ::stats[binding.slot] != binding.candidateStats)
            {
                playerSlotsConsistent = false;
                break;
            }
        }
        if (ownerEntry == stagedCandidateOwners.end() || !ownerEntry->second
            || !candidateInstance || candidateInstance->loadedMap != &map
            || !displacedInstance
            || displacedInstance->loadedMap != publication.displacedStorage
            || !playerSlotsConsistent)
        {
            printlog("[World State] Clear refused: active candidate publication references are inconsistent.\n");
            return false;
        }
        AutomatiaDetachedWorld::CandidateMap* const candidateSpellOwner =
            ownerEntry->second->candidateForWorldState();
        std::string candidateValidationError;
        if (!candidateSpellOwner
            || !candidateSpellOwner->channeledSpellListsArePublished()
            || !candidateSpellOwner->validateChanneledSpellPublication(
                true, candidateValidationError))
        {
            printlog("[World State] Clear refused: active candidate channelled Spell ownership is inconsistent: %s\n",
                candidateValidationError.empty()
                    ? "global list publication is not active"
                    : candidateValidationError.c_str());
            return false;
        }
        if (!ownerEntry->second->validateActiveWorld(candidateValidationError))
        {
            printlog("[World State] Clear refused: active candidate validation failed: %s\n",
                candidateValidationError.c_str());
            return false;
        }
        PreparedWorldActivationPlan restoredSourceTileIndex;
        if (!restoredSourceTileIndex.prepareDetachedMap(
                *publication.displacedStorage, map, candidateValidationError))
        {
            printlog("[World State] Clear refused: displaced startup map validation failed: %s\n",
                candidateValidationError.c_str());
            return false;
        }

        // The candidate plan owns the active tile-index nodes. Detach those
        // first, then restore the previous slot pointers before releasing the
        // retained Player/Stat graph.
        clearEntityTileIndex(map.entities);
        for (const auto& binding : publication.playerStatBindings)
        {
            players[binding.slot] = binding.previousPlayer;
            ::stats[binding.slot] = binding.previousStats;
        }
        for (std::size_t playerIndex = 0;
            playerIndex < publication.displacedPlayers.size(); ++playerIndex)
        {
            Player* const displacedPlayer = publication.displacedPlayers[playerIndex];
            if (displacedPlayer)
            {
                displacedPlayer->entity = publication.displacedPlayerEntities[playerIndex];
            }
        }
		for (const auto& binding : publication.playerStatBindings)
		{
			if (!binding.candidatePlayer)
			{
				continue;
			}
			const auto registeredEntity = map.entities_map.find(
				static_cast<Sint32>(binding.candidateEntityUid));
			bool candidateEntityStillOwned = registeredEntity
				!= map.entities_map.end() && registeredEntity->second
				&& registeredEntity->second->list == map.entities
				&& registeredEntity->second->element == binding.candidateEntity;
			if (candidateEntityStillOwned)
			{
				bool nodeStillLinked = false;
				for (const node_t* node = map.entities ? map.entities->first : nullptr;
					node; node = node->next)
				{
					if (node == registeredEntity->second)
					{
						nodeStillLinked = true;
						break;
					}
				}
				candidateEntityStillOwned = nodeStillLinked;
			}
			if (candidateEntityStillOwned)
			{
				Entity* const liveEntity = static_cast<Entity*>(
					registeredEntity->second->element);
				candidateEntityStillOwned = liveEntity
					&& liveEntity->mynode == registeredEntity->second
					&& liveEntity->getUID() == binding.candidateEntityUid;
			}
			if (candidateEntityStillOwned)
			{
				binding.candidatePlayer->entity = static_cast<Entity*>(
					registeredEntity->second->element);
			}
			else if (binding.candidatePlayer->entity == binding.candidateEntity)
			{
				// Entity deletion already detached this Player during the production
				// tick. Do not resurrect a pointer into freed Entity storage.
				binding.candidatePlayer->entity = nullptr;
			}
		}

        swapActiveVisualState(*candidateInstance->visualState);
        swapActiveVisualState(*displacedInstance->visualState);
        if (!ownerEntry->second->rollbackPayloadForTransaction())
        {
            printlog("[World State] Clear refused: candidate payload rollback failed.\n");
            return false;
        }
        candidateSpellOwner->restoreChanneledSpellLists();
        swapLoadedMapState(map, *publication.displacedStorage);
		restoredSourceTileIndex.publishTileIndex(TileEntityList, map);

        candidateInstance->loadedMap = const_cast<map_t*>(publication.stagedStorage);
        displacedInstance->loadedMap = &map;
        activeKey.swap(restoredActiveKey);
        applyLegacySimulationContext(*displacedInstance);
        candidateInstance->runtimeRngStreams = snapshotProductionRngStreams();
        candidateInstance->runtimeRngStreamsReady = true;
        publishRngStreams(publication.displacedRngStreams);

        int* candidatePathMaps[2] = {
            candidateInstance->groundedPathMap,
            candidateInstance->flyingPathMap
        };
        for (int* candidatePathMap : candidatePathMaps)
        {
            if (candidatePathMap && candidatePathMap != pathMapGrounded
                && candidatePathMap != pathMapFlying)
            {
                std::free(candidatePathMap);
            }
        }
        if (candidateInstance->shopArea
            && candidateInstance->shopArea != shoparea)
        {
            std::free(candidateInstance->shopArea);
        }
        candidateInstance->groundedPathMap = nullptr;
        candidateInstance->flyingPathMap = nullptr;
        candidateInstance->shopArea = nullptr;
        if (publication.visibilityState)
        {
            publication.visibilityState->detach();
        }
        activeStagedCandidatePublication.reset();
    }
    AutomatiaDeletionDiagnostics::PhaseGuard deletionPhase(
        AutomatiaDeletionDiagnostics::Phase::WorldStateClear);
    const std::size_t queueAtClearEntry =
        static_cast<std::size_t>(list_Size(&entitiesdeleted));
    AutomatiaDeletionDiagnostics::emitReport(
        "world-state-clear-entry",
        static_cast<std::size_t>(list_Size(&entitiesdeleted)), printlog);
    /*
     * generatePathMaps() may replace and free the process-wide path maps after
     * a map has already been bound. Keep the foreground instance synchronized
     * before deciding which raw simulation allocations WorldState owns. Without
     * this refresh, the active instance can retain the address of an old path
     * map that generatePathMaps() has already freed, and clear() will free that
     * stale address a second time while returning to the main menu or loading a
     * save.
     */
    MapInstance* const active = activeInstance();
    if (active && active->loadedMap == &map)
    {
        // clear() discards every MapInstance immediately below, so rebuilding
        // navigation and playable-floor vectors is unnecessary here. Capture
        // only the legacy raw allocations that retirement must distinguish.
        captureLegacySimulationContext(*active);
    }

    for (auto& entry : instances)
    {
        MapInstance& instance = entry.second;

        /*
         * WorldState owns simulation-side raw allocations only while their map
         * is stored in one of our detached map_t objects. The foreground map's
         * allocations remain owned by the legacy engine globals, and retired or
         * unloaded summaries may contain non-owning historical aliases. Never
         * free those aliases here.
         */
        const bool ownsDetachedSimulationStorage =
            instance.loadedMap
            && instance.loadedMap != &map
            && ownedMapStorage.count(instance.loadedMap) != 0;

        if (ownsDetachedSimulationStorage)
        {
            int* pathMaps[2] = {
                instance.groundedPathMap,
                instance.flyingPathMap
            };
            for (int* pathMap : pathMaps)
            {
                if (pathMap
                    && pathMap != pathMapGrounded
                    && pathMap != pathMapFlying
                    && std::find(retiredPathMaps.begin(),
                        retiredPathMaps.end(), pathMap) == retiredPathMaps.end())
                {
                    retiredPathMaps.push_back(pathMap);
                }
            }

            if (instance.shopArea
                && instance.shopArea != shoparea
                && std::find(retiredShopAreas.begin(),
                    retiredShopAreas.end(), instance.shopArea) == retiredShopAreas.end())
            {
                retiredShopAreas.push_back(instance.shopArea);
            }
        }

    }

    // All unique ownership aliases have been collected into pre-reserved
    // storage. The following retirement and field clearing cannot allocate.
    for (int* pathMap : retiredPathMaps)
    {
        std::free(pathMap);
    }
    for (bool* shopArea : retiredShopAreas)
    {
        std::free(shopArea);
    }

    for (auto& entry : instances)
    {
        MapInstance& instance = entry.second;
        instance.groundedPathMap = nullptr;
        instance.flyingPathMap = nullptr;
        instance.shopArea = nullptr;
        destroyVisualState(instance.visualState);
        instance.visualState = nullptr;
    }
    for (map_t* storage : ownedMapStorage)
    {
        AutomatiaWorldStateStorage::destroyOwnedMapStorage(storage);
    }
    ownedMapStorage.clear();
    instances.clear();
    candidateOwners.clear();
    stagedCandidatePathRuntime.clear();
    stagedCandidateVisibility.clear();
    stagedCandidateOwners.clear();
    loadedMaps.clear();
    revisionCounters.clear();
    persistentPartyManager.clear();
    activeKey.clear();
    detachedGeneratedLoadInProgress = false;
    AutomatiaDeletionDiagnostics::recordBoundary(
        AutomatiaDeletionDiagnostics::Operation::WorldStateClear,
        queueAtClearEntry,
        static_cast<std::size_t>(list_Size(&entitiesdeleted)));
    AutomatiaDeletionDiagnostics::emitReport(
        "world-state-clear-exit",
        static_cast<std::size_t>(list_Size(&entitiesdeleted)), printlog);
    return true;
}
