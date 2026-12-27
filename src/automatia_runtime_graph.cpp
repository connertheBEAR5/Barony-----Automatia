#include "automatia_runtime_graph.hpp"

#include "automatia_evidence.hpp"
#include "automatia_detached_world.hpp"
#include "entity.hpp"
#include "items.hpp"
#include "light.hpp"
#include "main.hpp"
#include "game.hpp"
#include "colors.hpp"
#include "magic/magic.hpp"
#include "player.hpp"
#include "interface/interface.hpp"
#include "procedural_room.hpp"
#include "room_group.hpp"
#include "stat.hpp"
#include "monster.hpp"
#ifndef EDITOR
#include "world_state.hpp"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

void actPlayer(Entity* entity);
void actFlame(Entity* entity);
void actItem(Entity* entity);
void actSoundSource(Entity* entity);
void actSpriteWorldTooltip(Entity* entity);

namespace AutomatiaRuntimeGraph
{
namespace
{
constexpr std::size_t MAX_GRAPH_ENTITIES = 4096;
constexpr std::size_t MAX_GRAPH_BODY_PART_REFERENCES = MAX_GRAPH_ENTITIES * 64;
constexpr std::size_t MAX_GRAPH_ITEMS = 16384;
constexpr std::size_t MAX_ENTITY_TEXT = 4096;
constexpr std::size_t MAX_MAP_TILE_VALUES = 2U * 1024U * 1024U;
constexpr std::size_t MAX_MAP_TILE_ATTRIBUTES = 2U * 1024U * 1024U;
constexpr std::size_t MAX_ROOM_GROUP_BYTES = 16U * 1024U;
constexpr std::size_t MAX_RUNTIME_LIGHT_FIELD_TILES = 16U * 1024U;
constexpr std::size_t MAX_RUNTIME_LIGHT_FIELD_TILES_TOTAL = 128U * 1024U;
constexpr std::size_t MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES = 64U * 1024U * 1024U;
constexpr char LIGHTMAP_ACCUMULATOR_FORMAT[] =
	"barony-automatia-lightmap-accumulators";
constexpr char LIGHTMAP_ACCUMULATOR_MAP_GEOMETRY_SCOPE[] =
	"map_tiles_flags_attributes_playable_floors_exclusions_environment_room_metadata_lightmap_accumulators";

bool validateHudFlailAnimationState(const Json& state, std::string& error)
{
	if (!state.is_object() || state.size() != 10)
	{
		error = "HUD flail animation state is incomplete or contains unknown fields";
		return false;
	}
	for (const char* field : {"pitch", "roll", "yaw", "spin", "spin2",
		"bounce", "roll_spin", "prev_yaw"})
	{
		if (!state.contains(field) || !state[field].is_number()
			|| !std::isfinite(state[field].get<double>())
			|| std::abs(state[field].get<double>())
				> std::numeric_limits<real_t>::max())
		{
			error = std::string("HUD flail animation value is malformed: ") + field;
			return false;
		}
	}
	if (!state.contains("spin_state") || !state["spin_state"].is_number_integer()
		|| state["spin_state"].get<std::int64_t>() < 0
		|| state["spin_state"].get<std::int64_t>() > 2
		|| !state.contains("needs_init") || !state["needs_init"].is_boolean())
	{
		error = "HUD flail animation transition state is malformed";
		return false;
	}
	error.clear();
	return true;
}

bool validateHudBolasAnimationState(const Json& state, std::string& error)
{
	if (!state.is_object() || state.size() != 2)
	{
		error = "HUD bolas animation state is incomplete or contains unknown fields";
		return false;
	}
	for (const char* field : {"spin_scale", "spin_yaw"})
	{
		if (!state.contains(field) || !state[field].is_number()
			|| !std::isfinite(state[field].get<double>())
			|| std::abs(state[field].get<double>())
				> std::numeric_limits<real_t>::max())
		{
			error = std::string("HUD bolas animation value is malformed: ") + field;
			return false;
		}
	}
	const double spinScale = state["spin_scale"].get<double>();
	if (spinScale < 0.0 || spinScale > 1.0)
	{
		error = "HUD bolas spin scale is outside its animation bounds";
		return false;
	}
	error.clear();
	return true;
}

bool boundedMapString(const char* value, const std::size_t capacity,
    std::string& output)
{
    if (!value) return false;
    const void* terminator = std::memchr(value, '\0', capacity);
    if (!terminator) return false;
    output.assign(value, static_cast<const char*>(terminator) - value);
    return true;
}

Json interpolationStateJson(const TimerExperiments::EntityStates& state)
{
    const std::array<const TimerExperiments::State*, 6> axes{{
        &state.x, &state.y, &state.z, &state.yaw, &state.pitch, &state.roll
    }};
    Json result = Json::array();
    for (const TimerExperiments::State* axis : axes)
    {
        result.push_back(axis->acceleration);
        result.push_back(axis->velocity);
        result.push_back(axis->position);
    }
    return result;
}

bool restoreInterpolationState(const Json& payload,
    TimerExperiments::EntityStates& state)
{
    if (!payload.is_array() || payload.size() != 18)
    {
        return false;
    }
    std::array<TimerExperiments::State*, 6> axes{{
        &state.x, &state.y, &state.z, &state.yaw, &state.pitch, &state.roll
    }};
    for (std::size_t axisIndex = 0; axisIndex < axes.size(); ++axisIndex)
    {
        TimerExperiments::State* const axis = axes[axisIndex];
        const std::size_t valueIndex = axisIndex * 3;
        axis->acceleration = payload[valueIndex].get<double>();
        axis->velocity = payload[valueIndex + 1].get<double>();
        axis->position = payload[valueIndex + 2].get<double>();
    }
    return true;
}

bool captureEntityRngState(const BaronyRNG* rng, Json& payload,
    std::string& error)
{
    if (!rng)
    {
        payload = nullptr;
        error.clear();
        return true;
    }
    if (!rng->isSeeded())
    {
        error = "live Entity RNG pointer is present but unseeded";
        return false;
    }
    const BaronyRNG::State state = rng->snapshot();
    Json seed = Json::array();
    Json buffer = Json::array();
    seed.get_ref<Json::array_t&>().reserve(state.seed.size());
    buffer.get_ref<Json::array_t&>().reserve(state.buffer.size());
    for (const std::uint8_t value : state.seed) seed.push_back(value);
    for (const std::uint8_t value : state.buffer) buffer.push_back(value);
    payload = Json{{"seeded", state.seeded}, {"seed_size", state.seed_size},
        {"i1", state.i1}, {"i2", state.i2}, {"bytes_read", state.bytes_read},
        {"seed", std::move(seed)}, {"buffer", std::move(buffer)}};
    error.clear();
    return true;
}

bool validateEntityRngState(const Json& payload, std::string& error)
{
    if (payload.is_null())
    {
        return true;
    }
    if (!payload.is_object() || !payload.contains("seeded")
        || !payload["seeded"].is_boolean() || !payload.contains("seed_size")
        || !payload["seed_size"].is_number_unsigned()
        || !payload.contains("i1") || !payload["i1"].is_number_unsigned()
        || !payload.contains("i2") || !payload["i2"].is_number_unsigned()
        || !payload.contains("bytes_read")
        || !payload["bytes_read"].is_number_unsigned()
        || !payload.contains("seed") || !payload["seed"].is_array()
        || payload["seed"].size() != 256
        || !payload.contains("buffer") || !payload["buffer"].is_array()
        || payload["buffer"].size() != 256)
    {
        error = "engine Entity RNG state is incomplete or malformed";
        return false;
    }
    if (!payload["seeded"].get<bool>()
        || payload["seed_size"].get<std::uint64_t>() == 0
        || payload["seed_size"].get<std::uint64_t>() > 256
        || payload["i1"].get<std::uint64_t>() > UINT8_MAX
        || payload["i2"].get<std::uint64_t>() > UINT8_MAX
        || payload["bytes_read"].get<std::uint64_t>()
            > std::numeric_limits<std::size_t>::max())
    {
        error = "engine Entity RNG state exceeds native bounds";
        return false;
    }
    for (const char* field : {"seed", "buffer"})
    {
        for (const Json& value : payload[field])
        {
            if (!value.is_number_unsigned()
                || value.get<std::uint64_t>() > UINT8_MAX)
            {
                error = "engine Entity RNG byte state is malformed";
                return false;
            }
        }
    }
    error.clear();
    return true;
}

bool restoreEntityRngState(const Json& payload, Entity& entity,
    std::string& error)
{
    if (payload.is_null())
    {
        return true;
    }
    if (!validateEntityRngState(payload, error))
    {
        return false;
    }
    std::unique_ptr<BaronyRNG> rng(new (std::nothrow) BaronyRNG());
    if (!rng)
    {
        error = "could not allocate an Entity-local RNG";
        return false;
    }
    BaronyRNG::State state;
    state.seeded = payload["seeded"].get<bool>();
    state.seed_size = payload["seed_size"].get<std::uint8_t>();
    state.i1 = payload["i1"].get<std::uint8_t>();
    state.i2 = payload["i2"].get<std::uint8_t>();
    state.bytes_read = payload["bytes_read"].get<std::uint64_t>();
    for (std::size_t index = 0; index < state.seed.size(); ++index)
    {
        state.seed[index] = payload["seed"][index].get<std::uint8_t>();
        state.buffer[index] = payload["buffer"][index].get<std::uint8_t>();
    }
    if (!rng->restore(state))
    {
        error = "Entity-local RNG rejected its validated state";
        return false;
    }
    entity.entity_rng = rng.release();
    error.clear();
    return true;
}

bool hasSupportedTorchBackingWall(const Entity& entity, const map_t& ownerMap)
{
    if (!ownerMap.tiles || ownerMap.width == 0 || ownerMap.height == 0
        || entity.playableFloor != DEFAULT_PLAYABLE_FLOOR
        || entity.structuralMapLayer() != 0
        || !std::isfinite(entity.x) || !std::isfinite(entity.y)
        || !std::isfinite(entity.yaw))
    {
        return false;
    }
    const double wallX = entity.x - std::cos(entity.yaw) * 8.0;
    const double wallY = entity.y - std::sin(entity.yaw) * 8.0;
    if (!std::isfinite(wallX) || !std::isfinite(wallY)
        || wallX < std::numeric_limits<int>::min()
        || wallX > std::numeric_limits<int>::max()
        || wallY < std::numeric_limits<int>::min()
        || wallY > std::numeric_limits<int>::max())
    {
        return false;
    }
    // Match actTorch's truncation and tile shift exactly, while rejecting
    // negative coordinates before relying on signed right-shift behavior.
    const int checkX = static_cast<int>(wallX) >> 4;
    const int checkY = static_cast<int>(wallY) >> 4;
    if (checkX < 0 || checkY < 0
        || checkX >= static_cast<int>(ownerMap.width)
        || checkY >= static_cast<int>(ownerMap.height))
    {
        return false;
    }
    return ownerMap.tileAt(checkX, checkY, OBSTACLELAYER,
        entity.playableFloor) != 0;
}

struct PowerableLocation
{
    std::uint32_t uid = 0;
    PlayableFloorId floor = DEFAULT_PLAYABLE_FLOOR;
    int tileX = 0;
    int tileY = 0;
    Sint32 sprite = 0;
    Sint32 circuitStatus = 0;
    bool circuitNode = false;
};

bool powerablesShareProductionNeighborQuery(const PowerableLocation& left,
    const PowerableLocation& right)
{
    const std::int64_t floorDelta = static_cast<std::int64_t>(left.floor)
        - static_cast<std::int64_t>(right.floor);
    if (floorDelta == 0)
    {
        const int dx = std::abs(left.tileX - right.tileX);
        const int dy = std::abs(left.tileY - right.tileY);
        // getPowerableNeighbors() queries the current tile and four cardinal
        // neighbors, not diagonals.
        return dx + dy <= 1;
    }
    // The production query also checks the immediately adjacent playable
    // floors at the same map tile. Treat them as connected even if a particular
    // map has no such floor or an insulated wire would filter the relation.
    // Both choices conservatively reject unsupported state.
    return std::abs(floorDelta) == 1
        && left.tileX == right.tileX && left.tileY == right.tileY;
}

bool hasSafeSoundSourceOffCircuitComponent(
    const std::vector<PowerableLocation>& powerables,
    const std::size_t sourceIndex, std::vector<std::size_t>& connectedPath)
{
    connectedPath.clear();
    if (sourceIndex >= powerables.size())
    {
        return false;
    }
    std::vector<bool> visited(powerables.size(), false);
    std::vector<std::size_t> predecessor(powerables.size(), powerables.size());
    std::vector<std::size_t> pending{sourceIndex};
    visited[sourceIndex] = true;
    predecessor[sourceIndex] = sourceIndex;
    for (std::size_t cursor = 0; cursor < pending.size(); ++cursor)
    {
        const std::size_t current = pending[cursor];
        for (std::size_t candidate = 0; candidate < powerables.size(); ++candidate)
        {
            if (visited[candidate]
                || !powerablesShareProductionNeighborQuery(
                    powerables[current], powerables[candidate]))
            {
                continue;
            }
            visited[candidate] = true;
            predecessor[candidate] = current;
            pending.push_back(candidate);
        }
    }
    std::size_t target = powerables.size();
    for (std::size_t index = 0; index < visited.size(); ++index)
    {
        if (visited[index] && index != sourceIndex
            && (!powerables[index].circuitNode
                || powerables[index].circuitStatus != 1))
        {
            // A connected first-tick state is supported only when every other
            // powerable in the component is a production circuit wire in its
            // OFF state. Any mechanism, second SoundSource, or powered wire is
            // still rejected, with a shortest path to the first unsafe node.
            target = index;
            break;
        }
    }
    if (target == powerables.size())
    {
        return true;
    }
    std::size_t cursor = target;
    while (cursor != sourceIndex)
    {
        if (cursor >= predecessor.size()
            || predecessor[cursor] >= predecessor.size())
        {
            connectedPath.clear();
            return false;
        }
        connectedPath.push_back(cursor);
        cursor = predecessor[cursor];
    }
    connectedPath.push_back(sourceIndex);
    std::reverse(connectedPath.begin(), connectedPath.end());
    return false;
}

std::string describePowerablePath(
    const std::vector<PowerableLocation>& powerables,
    const std::vector<std::size_t>& path)
{
    std::string description;
    for (const std::size_t index : path)
    {
        if (index >= powerables.size())
        {
            return "<invalid path index>";
        }
        const PowerableLocation& node = powerables[index];
        if (!description.empty())
        {
            description += " -> ";
        }
        description += "UID " + std::to_string(node.uid)
            + (node.circuitNode ? " [actCircuit]" : " [other powerable]")
            + " tile (" + std::to_string(node.tileX) + ","
            + std::to_string(node.tileY) + ",floor "
            + std::to_string(node.floor) + "), sprite "
            + std::to_string(node.sprite) + ", circuit_status "
            + std::to_string(node.circuitStatus);
    }
    return description;
}

bool hasSupportedSoundSourceCircuitComponent(const Entity& entity,
    const map_t& ownerMap, std::string& detail)
{
    // Entity::getPowerableNeighbors() consults the active global tile index,
    // which is not the detached candidate during reconstruction. Project the
    // exact production tile buckets from the complete, validated map Entity
    // list instead. Permit only a component containing the SoundSource and
    // production actCircuit wires that are all OFF. Their actual first callback
    // only restores sprite/visibility/passability, and an OFF SoundSource does
    // not propagate circuit state. Other mechanisms, another SoundSource, or a
    // powered wire remain unsupported because they can change callback state.
    if (!ownerMap.entities)
    {
        detail = "candidate map Entity list is missing";
        return false;
    }
    if (ownerMap.width == 0 || ownerMap.height == 0)
    {
        detail = "candidate map geometry is unavailable";
        return false;
    }
    bool foundSelf = false;
    std::size_t sourceIndex = 0;
    std::vector<PowerableLocation> powerables;
    std::unordered_set<const Entity*> seenEntities;
    for (node_t* node = ownerMap.entities->first;
        node; node = node->next)
    {
        const Entity* const other = static_cast<const Entity*>(node->element);
        if (!other)
        {
            detail = "candidate map Entity list contains a null node";
            return false;
        }
        if (node->list != ownerMap.entities || other->mynode != node
            || !seenEntities.insert(other).second)
        {
            detail = "candidate map Entity list ownership is inconsistent";
            return false;
        }
        if (other == &entity)
        {
            if (foundSelf)
            {
                detail = "SoundSource has duplicate candidate map-list ownership";
                return false;
            }
            foundSelf = true;
        }
        if (other->skill[28] == 0)
        {
            continue;
        }
        const double entityX = static_cast<double>(other->x);
        const double entityY = static_cast<double>(other->y);
        if (other->getUID() == 0 || other->persistentID < 0
            || !std::isfinite(entityX) || !std::isfinite(entityY)
            || entityX < 0.0 || entityY < 0.0
            || entityX > static_cast<double>(std::numeric_limits<int>::max())
            || entityY > static_cast<double>(std::numeric_limits<int>::max()))
        {
            detail = "powerable Entity has invalid persistent identity or position";
            return false;
        }
        const int tileX = static_cast<int>(entityX / 16.0);
        const int tileY = static_cast<int>(entityY / 16.0);
        const int indexedX = static_cast<int>(entityX) >> 4;
        const int indexedY = static_cast<int>(entityY) >> 4;
        if (tileX != indexedX || tileY != indexedY
            || tileX < 0 || tileY < 0 || tileX > 255 || tileY > 255
            || static_cast<std::uint32_t>(tileX) >= ownerMap.width
            || static_cast<std::uint32_t>(tileY) >= ownerMap.height)
        {
            detail = "powerable Entity has invalid production tile-index membership";
            return false;
        }
        if (other == &entity)
        {
            sourceIndex = powerables.size();
        }
        powerables.push_back({other->getUID(), other->playableFloor, tileX, tileY,
            other->sprite, other->skill[28], other->behavior == actCircuit});
    }
    if (!foundSelf || sourceIndex >= powerables.size())
    {
        detail = "SoundSource is not registered in the candidate map Entity list";
        return false;
    }
    std::vector<std::size_t> connectedPath;
    if (!hasSafeSoundSourceOffCircuitComponent(
        powerables, sourceIndex, connectedPath))
    {
        detail = "SoundSource component contains a non-OFF-circuit powerable under the conservative production-neighbor model; shortest topology path: "
            + describePowerablePath(powerables, connectedPath);
        return false;
    }
    detail.clear();
    return true;
}

bool hasWorldUITooltipPlayerRoster()
{
    for (int player = 0; player < MAXPLAYERS; ++player)
    {
        if (!players[player] || players[player]->getPlayerNum() != player)
        {
            return false;
        }
    }
    return true;
}

bool isSupportedMapSwitchBaseState(const Entity& base, const Entity& handle)
{
	const bool firstCallbackPlayerRoster = handle.ticks == 0
		&& multiplayer == SINGLE && hasWorldUITooltipPlayerRoster();
	if (multiplayer != SINGLE || base.sprite != 184 || base.behavior != nullptr
		|| base.persistentID != 0 || base.parent != handle.getUID()
		|| base.playableFloor != DEFAULT_PLAYABLE_FLOOR
		|| base.structuralMapLayer() != 0 || base.z != 7.5
		|| base.sizex != 1 || base.sizey != 1 || !base.flags[PASSABLE]
		|| base.ranbehavior || base.children.first != nullptr
		|| base.myWorldUIListNode != nullptr || base.myCreatureListNode != nullptr
		|| base.light != nullptr || base.entity_sound != nullptr
		|| base.entity_rng != nullptr
		|| handle.sprite != 185 || handle.behavior != &actSwitch
		// The base has no callback, but the simulation loop still advances its
		// age. The handle is supported immediately before its first SINGLE-mode
		// callback when the complete Player roster exists, or in its already-run
		// unselected off-state. Its first callback preserves the map-authored off
		// position and creates the production tooltip; presentation-state parity is
		// still checked by the production source/restored first-tick regression.
		// Selected, network, or otherwise initialized switch states remain unsupported.
		|| handle.persistentID < 0
		|| (handle.ticks < 1 && !firstCallbackPlayerRoster)
		|| handle.parent != 0
		|| handle.playableFloor != DEFAULT_PLAYABLE_FLOOR
		|| handle.structuralMapLayer() != 0 || handle.z != 8.5
		|| handle.focalz != -4.5 || handle.sizex != 1 || handle.sizey != 1
		|| handle.roll != PI / 4 || !handle.flags[PASSABLE]
		|| handle.ranbehavior || handle.skill[0] != 0
		|| handle.children.first != nullptr
		|| handle.myWorldUIListNode != nullptr || handle.myCreatureListNode != nullptr
		|| handle.light != nullptr || handle.entity_sound != nullptr
		|| handle.entity_rng != nullptr
		|| base.x != handle.x || base.y != handle.y)
	{
		return false;
	}
	for (int player = 0; player < MAXPLAYERS; ++player)
	{
		if (selectedEntity[player] == &handle || client_selected[player] == &handle)
		{
			return false;
		}
	}
	return handle.interactedByMonster == 0;
}

bool validatePlayerHudDerivedTileIndex(
	const Entity& entity,
	const map_t& ownerMap)
{
	// A detached candidate has its own prepared index, and an Entity may be
	// captured before its first gameLogic() registration. In those cases there
	// is no active handler membership to inspect and the pointer is deliberately
	// not serialized. When the active map does carry a node, validate its exact
	// map owner and coordinate/floor bucket before treating it as derived state.
	if (!entity.myTileListNode || &ownerMap != &map || !ownerMap.entities
		|| ownerMap.entities != map.entities)
	{
		return true;
	}
	if (!entity.mynode)
	{
		return false;
	}
	bool registeredMapNode = false;
	for (const node_t* node = ownerMap.entities->first; node; node = node->next)
	{
		if (node == entity.mynode)
		{
			registeredMapNode = node->list == ownerMap.entities
				&& node->element == &entity;
			break;
		}
	}
	if (!registeredMapNode)
	{
		return false;
	}
	const double entityX = static_cast<double>(entity.x);
	const double entityY = static_cast<double>(entity.y);
	if (!std::isfinite(entityX) || !std::isfinite(entityY)
		|| entityX < static_cast<double>(std::numeric_limits<int>::min())
		|| entityX > static_cast<double>(std::numeric_limits<int>::max())
		|| entityY < static_cast<double>(std::numeric_limits<int>::min())
		|| entityY > static_cast<double>(std::numeric_limits<int>::max()))
	{
		return false;
	}
	const int tileX = static_cast<int>(entityX) >> 4;
	const int tileY = static_cast<int>(entityY) >> 4;
	if (tileX < 0 || tileY < 0
		|| static_cast<std::uint32_t>(tileX) >= ownerMap.width
		|| static_cast<std::uint32_t>(tileY) >= ownerMap.height)
	{
		return false;
	}
	const list_t* const tileBucket = TileEntityList.getTileList(
		tileX, tileY, entity.playableFloor);
	if (!tileBucket)
	{
		return false;
	}
	for (const node_t* node = tileBucket->first; node; node = node->next)
	{
		if (node == entity.myTileListNode)
		{
			return node->list == tileBucket && node->element == &entity;
		}
	}
	return false;
}

bool validatePlayerHudEntityOwner(
	const Entity& entity,
	const map_t& ownerMap,
	const std::array<std::uint32_t, MAXPLAYERS>& playerEntityUidBySlot,
	const std::string& identity,
	const bool weaponArmRole,
	std::string& error)
{
	const Sint32 slot = weaponArmRole ? entity.skill[11] : entity.skill[2];
	if (slot < 0 || slot >= MAXPLAYERS)
	{
		error = "HUD callback Entity has an invalid Player slot (" + identity
			+ ", runtime UID " + std::to_string(entity.getUID()) + ")";
		return false;
	}
	const std::uint32_t playerUid = playerEntityUidBySlot[
		static_cast<std::size_t>(slot)];
	const auto playerNode = ownerMap.entities_map.find(
		static_cast<Sint32>(playerUid));
	if (playerUid == 0 || playerNode == ownerMap.entities_map.end()
		|| !playerNode->second || playerNode->second->list != ownerMap.entities
		|| !playerNode->second->element)
	{
		error = "HUD callback Entity has no bound Player Entity owner (" + identity
			+ ", slot " + std::to_string(slot) + ")";
		return false;
	}
	const auto* const playerEntity = static_cast<const Entity*>(
		playerNode->second->element);
	if (playerEntity->mynode != playerNode->second
		|| playerEntity->getUID() != playerUid
		|| playerEntity->behavior != &actPlayer || playerEntity->skill[2] != slot)
	{
		error = "HUD callback Player slot does not resolve to one registered actPlayer Entity";
		return false;
	}
	std::string unsupportedResources;
	const auto noteUnsupportedResource = [&unsupportedResources](const char* name) {
		if (!unsupportedResources.empty()) unsupportedResources += ", ";
		unsupportedResources += name;
	};
	if (entity.path) noteUnsupportedResource("path");
	if (entity.light) noteUnsupportedResource("runtime Light");
	if (entity.entity_sound) noteUnsupportedResource("entity sound");
	if (entity.myWorldUIListNode) noteUnsupportedResource("world UI list node");
	if (entity.myCreatureListNode) noteUnsupportedResource("creature list node");
	if (!unsupportedResources.empty())
	{
		error = "HUD callback Entity has process-local or separately owned resource(s) not represented in the HUD DTO: "
			+ unsupportedResources + " (" + identity + ", runtime UID "
			+ std::to_string(entity.getUID()) + ")";
		return false;
	}
	if (!validatePlayerHudDerivedTileIndex(entity, ownerMap))
	{
		error = "HUD callback Entity does not own its derived tile-index node in the active coordinate/floor bucket ("
			+ identity + ", runtime UID " + std::to_string(entity.getUID()) + ")";
		return false;
	}
	if (weaponArmRole)
	{
		if (entity.parent == 0 || entity.parent > INT32_MAX)
		{
			error = "HUD weapon/arm callback has an invalid reciprocal parent UID";
			return false;
		}
		const auto partnerNode = ownerMap.entities_map.find(
			static_cast<Sint32>(entity.parent));
		if (partnerNode == ownerMap.entities_map.end() || !partnerNode->second
			|| partnerNode->second->list != ownerMap.entities
			|| !partnerNode->second->element)
		{
			error = "HUD weapon/arm reciprocal partner is missing from the owning Entity registry";
			return false;
		}
		const auto* const partner = static_cast<const Entity*>(
			partnerNode->second->element);
		const bool thisIsWeapon = entity.behavior == &actHudWeapon;
		if (partner == &entity || partner->mynode != partnerNode->second
			|| partner->skill[11] != slot
			|| partner->parent != entity.getUID()
			|| partner->behavior != (thisIsWeapon ? &actHudArm : &actHudWeapon))
		{
			error = "HUD weapon/arm callback UIDs do not form one reciprocal slot-owned pair";
			return false;
		}
	}
	else if (entity.parent != 0)
	{
		error = "HUD callback companion must use its Player-slot binding without an Entity parent UID ("
			+ identity + ", runtime UID " + std::to_string(entity.getUID()) + ")";
		return false;
	}
	error.clear();
	return true;
}

bool validatePrimarySinglePlayerLimbCallbackState(const Entity& entity,
	const map_t& ownerMap,
	const std::array<std::uint32_t, MAXPLAYERS>& playerEntityUidBySlot,
	std::string& error)
{
	const auto reject = [&entity, &error](const std::string& reason) {
		error = "live actPlayerLimb is outside the verified primary single-player Player bodypart state ("
			+ reason + ", runtime UID " + std::to_string(entity.getUID()) + ")";
		return false;
	};
	if (multiplayer != SINGLE || clientnum != 0
		|| entity.skill[2] != 0
		|| entity.parent == 0
		|| entity.parent > static_cast<Uint32>(std::numeric_limits<Sint32>::max())
		|| playerEntityUidBySlot[0] == 0
		|| entity.parent != playerEntityUidBySlot[0]
		|| !ownerMap.entities)
	{
		return reject("mode, Player slot, parent UID, or owning Entity list is not primary slot-0 single-player");
	}
	const auto parentEntry = ownerMap.entities_map.find(
		static_cast<Sint32>(entity.parent));
	if (parentEntry == ownerMap.entities_map.end() || !parentEntry->second
		|| parentEntry->second->list != ownerMap.entities
		|| !parentEntry->second->element)
	{
		return reject("parent Player is absent from the owning Entity registry");
	}
	bool parentNodeRegistered = false;
	for (const node_t* node = ownerMap.entities->first; node; node = node->next)
	{
		if (node == parentEntry->second)
		{
			parentNodeRegistered = true;
			break;
		}
	}
	const auto* const parent = parentNodeRegistered
		? static_cast<const Entity*>(parentEntry->second->element) : nullptr;
	if (!parent || parent->mynode != parentEntry->second
		|| parent->getUID() != entity.parent
		|| parent->behavior != &actPlayer || parent->skill[2] != 0)
	{
		return reject("parent does not resolve to the registered primary actPlayer Entity");
	}
	if (std::count(parent->bodyparts.begin(), parent->bodyparts.end(), &entity) != 1)
	{
		return reject("limb is not owned exactly once by Player::bodyparts");
	}
	std::size_t childReferences = 0;
	std::size_t visitedChildren = 0;
	const node_t* previousChild = nullptr;
	for (const node_t* node = parent->children.first; node; node = node->next)
	{
		if (++visitedChildren > parent->children.size
			|| node->prev != previousChild || node->list != &parent->children)
		{
			return reject("parent Player child-list ownership is malformed");
		}
		if (node->element == &entity)
		{
			++childReferences;
			if (node->deconstructor != &emptyDeconstructor
				|| node->size != sizeof(Entity*))
			{
				return reject("Player limb child node has unsupported ownership semantics");
			}
		}
		previousChild = node;
	}
	if (visitedChildren != parent->children.size
		|| previousChild != parent->children.last || childReferences != 1)
	{
		return reject("limb is not owned exactly once by the Player Entity child list");
	}
	if (!entity.bodyparts.empty() || entity.children.first != nullptr
		|| entity.children.last != nullptr || entity.children.size != 0
		|| entity.path || entity.light || entity.entity_sound || entity.entity_rng
		|| entity.myWorldUIListNode || entity.myCreatureListNode)
	{
		return reject("limb owns child, path, audio, RNG, Light, or UI resources outside its callback DTO");
	}
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		const bool callbackWouldChangeParentSelection = inrange[slot]
			&& ((slot == 0 && selectedEntity[0] == &entity)
				|| client_selected[slot] == &entity
				|| (slot > 0 && splitscreen && selectedEntity[slot] == &entity));
		if (callbackWouldChangeParentSelection)
		{
			return reject("live interaction selection would make actPlayerLimb mutate uncaptured callback input state");
		}
	}
	error.clear();
	return true;
}

bool captureBehaviorIdentity(const Entity& entity, const map_t& ownerMap,
	const std::array<std::uint32_t, MAXPLAYERS>& playerEntityUidBySlot,
	std::string& identity, std::string& error,
	const bool hasValidatedDeferredRuntimeLight = false,
	const bool candidateGraphRecapture = false)
{
	if (!entity.behavior)
	{
		if (entity.sprite == 184)
		{
			const auto registered = ownerMap.entities_map.find(
				static_cast<Sint32>(entity.parent));
			const node_t* const candidateNode = registered == ownerMap.entities_map.end()
				? nullptr : registered->second;
			bool nodeBelongsToOwner = false;
			if (candidateNode && ownerMap.entities)
			{
				for (const node_t* node = ownerMap.entities->first; node; node = node->next)
				{
					if (node == candidateNode)
					{
						nodeBelongsToOwner = true;
						break;
					}
				}
			}
			const Entity* const handle = nodeBelongsToOwner
				&& candidateNode->list == ownerMap.entities
				? static_cast<const Entity*>(candidateNode->element) : nullptr;
			if (handle && handle->mynode == candidateNode
				&& handle->getUID() == entity.parent
				&& isSupportedMapSwitchBaseState(entity, *handle))
			{
				identity = "switch_base";
				return true;
			}
			error = "live map switch base is outside the verified map-created off-state (runtime UID "
				+ std::to_string(entity.getUID()) + ", parent UID "
				+ std::to_string(entity.parent) + ", base sprite "
				+ std::to_string(entity.sprite) + ", base PID "
				+ std::to_string(entity.persistentID) + ", base z "
				+ std::to_string(entity.z) + ", base size "
				+ std::to_string(entity.sizex) + "x"
				+ std::to_string(entity.sizey) + ", base passable "
				+ std::to_string(entity.flags[PASSABLE]) + ", base floor/layer "
				+ std::to_string(entity.playableFloor) + "/"
				+ std::to_string(entity.structuralMapLayer()) + ", base child/UI/creature "
				+ std::to_string(entity.children.first != nullptr) + "/"
				+ std::to_string(entity.myWorldUIListNode != nullptr) + "/"
				+ std::to_string(entity.myCreatureListNode != nullptr)
				+ ", base xy " + std::to_string(entity.x) + "/"
				+ std::to_string(entity.y) + ", base behavior-ran "
				+ std::to_string(entity.ranbehavior)
				+ (handle ? ", handle UID/sprite/PID "
					+ std::to_string(handle->getUID()) + "/"
					+ std::to_string(handle->sprite) + "/"
					+ std::to_string(handle->persistentID)
					+ ", handle behavior switch "
					+ std::to_string(handle->behavior == &actSwitch)
					+ ", handle xyz " + std::to_string(handle->x) + "/"
					+ std::to_string(handle->y) + "/" + std::to_string(handle->z)
					+ ", handle focalz/roll " + std::to_string(handle->focalz)
					+ "/" + std::to_string(handle->roll)
					+ ", handle size/passable " + std::to_string(handle->sizex)
					+ "x" + std::to_string(handle->sizey) + "/"
					+ std::to_string(handle->flags[PASSABLE])
					+ ", handle ticks/parent/ran/skill0 "
					+ std::to_string(handle->ticks) + "/"
					+ std::to_string(handle->parent) + "/"
					+ std::to_string(handle->ranbehavior) + "/"
					+ std::to_string(handle->skill[0])
					+ ", handle child/UI/creature "
					+ std::to_string(handle->children.first != nullptr) + "/"
					+ std::to_string(handle->myWorldUIListNode != nullptr) + "/"
					+ std::to_string(handle->myCreatureListNode != nullptr)
					+ ", handle resources light/sound/rng "
					+ std::to_string(handle->light != nullptr) + "/"
					+ std::to_string(handle->entity_sound != nullptr) + "/"
					+ std::to_string(handle->entity_rng != nullptr)
					+ ", handle player0 selected/interacted "
					+ std::to_string(selectedEntity[0] == handle
						|| client_selected[0] == handle) + "/"
					+ std::to_string(handle->interactedByMonster)
					: ", registered handle absent") + ")";
			return false;
		}
		identity = "none";
		return true;
	}
	if (entity.behavior == &actPlayerLimb)
	{
		if (!validatePrimarySinglePlayerLimbCallbackState(entity, ownerMap,
			playerEntityUidBySlot, error))
		{
			return false;
		}
		// In the verified single-player profile, this callback derives the
		// telepath/mistform render fields from its registered Player parent. Those
		// inputs and outputs live in the generic Entity skill/floating-skill arrays
		// and parent UID. Its only selection-driven parent mutation is excluded by
		// the validator above.
		identity = "player_limb_slot0";
		return true;
	}
	if (entity.behavior == &actSpriteNametag)
	{
		const node_t* parentNode = nullptr;
		bool parentNodeBelongsToOwner = false;
		if (entity.parent != 0
			&& entity.parent <= static_cast<Uint32>(
				std::numeric_limits<Sint32>::max()))
		{
			const auto registered = ownerMap.entities_map.find(
				static_cast<Sint32>(entity.parent));
			parentNode = registered == ownerMap.entities_map.end()
				? nullptr : registered->second;
			if (parentNode && ownerMap.entities)
			{
				for (const node_t* node = ownerMap.entities->first; node;
					node = node->next)
				{
					if (node == parentNode)
					{
						parentNodeBelongsToOwner = true;
						break;
					}
				}
			}
		}
		const Entity* const parent = parentNodeBelongsToOwner
			&& parentNode->list == ownerMap.entities && parentNode->element
			? static_cast<const Entity*>(parentNode->element) : nullptr;
		const bool registeredPrimaryPlayer = parent
			&& parent->mynode == parentNode
			&& parent->getUID() == entity.parent
			&& parent->behavior == &actPlayer
			&& parent->sprite == 113
			&& parent->skill[2] == 0
			&& entity.parent == playerEntityUidBySlot[0]
			&& parent->getMonsterTypeFromSprite() != SLIME;
		bool canonicalSkills = true;
		for (std::size_t index = 0; index < NUMENTITYSKILLS; ++index)
		{
			if (index != 1
				&& entity.skill[index] != ((index == 2 || index == 42) ? -1 : 0))
			{
				canonicalSkills = false;
				break;
			}
		}
		std::string skillState;
		for (std::size_t index = 0; index < NUMENTITYSKILLS; ++index)
		{
			if (!skillState.empty())
			{
				skillState += ",";
			}
			skillState += std::to_string(index) + ":"
				+ std::to_string(entity.skill[index]);
		}
		const bool canonicalFloatingSkills = std::all_of(
			std::begin(entity.fskill), std::end(entity.fskill),
			[](const real_t value) { return value == 0.0; });
		const Sint32 normalPlayerZeroColor = static_cast<Sint32>(
			playerColor(0, false, false));
		const Sint32 colorblindPlayerZeroColor = static_cast<Sint32>(
			playerColor(0, true, false));
		bool registeredPrimaryTagTileIndex = false;
		const double tagX = static_cast<double>(entity.x);
		const double tagY = static_cast<double>(entity.y);
		if (ownerMap.entities && ownerMap.entities == map.entities
			&& entity.myTileListNode
			&& std::isfinite(tagX) && std::isfinite(tagY)
			&& tagX >= static_cast<double>(std::numeric_limits<int>::min())
			&& tagX <= static_cast<double>(std::numeric_limits<int>::max())
			&& tagY >= static_cast<double>(std::numeric_limits<int>::min())
			&& tagY <= static_cast<double>(std::numeric_limits<int>::max()))
		{
			const int tileX = static_cast<int>(entity.x) >> 4;
			const int tileY = static_cast<int>(entity.y) >> 4;
			const list_t* const tileBucket = TileEntityList.getTileList(
				tileX, tileY, entity.playableFloor);
			for (const node_t* node = tileBucket ? tileBucket->first : nullptr;
				node; node = node->next)
			{
				if (node == entity.myTileListNode)
				{
					registeredPrimaryTagTileIndex = node->list == tileBucket
						&& node->element == &entity;
					break;
				}
			}
		}
		bool selectedForInteraction = false;
		for (int playerSlot = 0; playerSlot < MAXPLAYERS; ++playerSlot)
		{
			selectedForInteraction = selectedForInteraction
				|| selectedEntity[playerSlot] == &entity
				|| client_selected[playerSlot] == &entity;
		}
		// Full candidate graph recapture precedes PreparedWorldActivationPlan's
		// tile-index build. The detached candidate has no tile-node backlinks yet;
		// activation later validates every Entity against the prepared index.
		const bool candidateTagTileIndexPending = candidateGraphRecapture
			&& ownerMap.entities && ownerMap.entities != map.entities
			&& !entity.myTileListNode;
		const bool sameParentSpatialIdentity = parent
			&& entity.playableFloor == parent->playableFloor
			&& entity.structuralMapLayer() == parent->structuralMapLayer()
			&& entity.spatialRevision == parent->spatialRevision;
		const bool supportedPrimaryTag = multiplayer == SINGLE
			&& clientnum == 0 && !hide_playertags
			&& registeredPrimaryPlayer && sameParentSpatialIdentity
			&& entity.sprite == -1 && entity.persistentID == 0
			&& entity.ticks >= 1 && !entity.ranbehavior
			&& entity.x == parent->x && entity.y == parent->y
			&& entity.z == parent->z - 6.0
			&& entity.sizex == 1 && entity.sizey == 1
			&& entity.scalex == static_cast<real_t>(0.2)
			&& entity.scaley == static_cast<real_t>(0.2)
			&& entity.scalez == static_cast<real_t>(0.2)
			&& entity.flags[NOUPDATE] && entity.flags[PASSABLE]
			&& entity.flags[SPRITE] && entity.flags[UNCLICKABLE]
			&& entity.flags[BRIGHT] && !entity.flags[INVISIBLE]
			&& !entity.flags[UPDATENEEDED] && !entity.flags[BURNABLE]
			&& !entity.flags[BURNING]
			&& canonicalSkills
			&& (entity.skill[1] == normalPlayerZeroColor
				|| entity.skill[1] == colorblindPlayerZeroColor)
			&& canonicalFloatingSkills
			&& (entity.string == nullptr || entity.string[0] == '\0')
			&& entity.children.first == nullptr
			&& entity.children.last == nullptr && entity.children.size == 0
			&& (registeredPrimaryTagTileIndex || candidateTagTileIndexPending)
			&& entity.myWorldUIListNode == nullptr
			&& entity.myCreatureListNode == nullptr
			&& entity.path == nullptr && entity.light == nullptr
			&& entity.entity_sound == nullptr && entity.entity_rng == nullptr
			&& entity.interactedByMonster == 0
			&& entity.itemAutoSalvageByPlayer == 0
			&& entity.ditheringDisabled && !selectedForInteraction;
		if (supportedPrimaryTag)
		{
			// actSpriteNametag has many unrelated owners (monsters, NPCs, ghost
			// cameras, menus, and network clients). Only the ordinary generated
			// slot-0 Player tag is supported, with its callback inputs and visual
			// state explicitly bounded. Its tile-index registration is validated
			// against the active map index and rebuilt by candidate activation. Its
			// parent UID is a non-owning link, not a reciprocal Entity::children edge.
			identity = "player_nametag_slot0";
			return true;
		}
		error = "live actSpriteNametag is outside the verified primary single-player Player tag state "
			"(runtime UID " + std::to_string(entity.getUID())
			+ ", parent UID " + std::to_string(entity.parent)
			+ ", parent resolved " + std::to_string(parent != nullptr)
			+ ", primary Player "
			+ std::to_string(registeredPrimaryPlayer)
			+ ", multiplayer/client " + std::to_string(multiplayer)
			+ "/" + std::to_string(clientnum)
			+ ", hide_playertags " + std::to_string(hide_playertags)
			+ ", ticks/ranbehavior " + std::to_string(entity.ticks)
			+ "/" + std::to_string(entity.ranbehavior)
			+ ", position " + std::to_string(entity.x) + "/"
			+ std::to_string(entity.y) + "/" + std::to_string(entity.z)
			+ ", parent position "
			+ std::to_string(parent ? parent->x : 0.0) + "/"
			+ std::to_string(parent ? parent->y : 0.0) + "/"
			+ std::to_string(parent ? parent->z : 0.0)
			+ ", skills canonical/color " + std::to_string(canonicalSkills)
			+ "/" + std::to_string(entity.skill[1])
			+ ", skill_values=[" + skillState + "]"
			+ ", flags/resources/selected "
			+ std::to_string(entity.flags[NOUPDATE]) + "/"
			+ std::to_string(entity.flags[PASSABLE]) + "/"
			+ std::to_string(entity.flags[SPRITE]) + "/"
			+ std::to_string(entity.flags[UNCLICKABLE]) + "/"
			+ std::to_string(entity.flags[BRIGHT]) + "/"
			+ std::to_string(entity.flags[INVISIBLE]) + "/"
			+ std::to_string(entity.myTileListNode != nullptr) + "/"
			+ std::to_string(registeredPrimaryTagTileIndex) + "/"
			+ std::to_string(entity.light != nullptr) + "/"
			+ std::to_string(entity.entity_sound != nullptr) + "/"
			+ std::to_string(entity.entity_rng != nullptr) + "/"
			+ std::to_string(selectedForInteraction)
			+ ", spatial=" + std::to_string(sameParentSpatialIdentity)
			+ ", other_flags=" + std::to_string(entity.flags[UPDATENEEDED])
			+ "/" + std::to_string(entity.flags[BURNABLE])
			+ "/" + std::to_string(entity.flags[BURNING])
			+ ", floating_skills_zero=" + std::to_string(canonicalFloatingSkills)
			+ ", string_empty=" + std::to_string(
				entity.string == nullptr || entity.string[0] == '\0')
			+ ", children_empty=" + std::to_string(
				entity.children.first == nullptr && entity.children.last == nullptr
				&& entity.children.size == 0)
			+ ", ui_creature_nodes="
			+ std::to_string(entity.myWorldUIListNode != nullptr) + "/"
			+ std::to_string(entity.myCreatureListNode != nullptr)
			+ ", path_light=" + std::to_string(entity.path != nullptr)
			+ "/" + std::to_string(entity.light != nullptr)
			+ ", interacted/autosalvage="
			+ std::to_string(entity.interactedByMonster) + "/"
			+ std::to_string(entity.itemAutoSalvageByPlayer)
			+ ", ditheringDisabled="
			+ std::to_string(entity.ditheringDisabled) + ")";
		return false;
	}
	if (entity.behavior == &actPlayer)
    {
        identity = "player";
        return true;
    }
    if (entity.behavior == &actFlame)
    {
        identity = "flame";
        return true;
    }
    if (entity.behavior == &actMagicRangefinder)
    {
        if (entity.getUID() != static_cast<Uint32>(-3))
        {
            if (!validatePlayerHudEntityOwner(entity, ownerMap,
                playerEntityUidBySlot, "hud_magic_rangefinder", false, error))
            {
                return false;
            }
            identity = "hud_magic_rangefinder";
            return true;
        }
        if (entity.sprite != -1 || entity.persistentID != 0
            || entity.parent == 0 || entity.skill[2] < 0
            || entity.skill[2] >= MAXPLAYERS || entity.skill[12] < 1
            || entity.skill[12] > 4 || !entity.flags[NOUPDATE]
			|| entity.ranbehavior || entity.actSpriteUseCustomSurface != 0
            || !entity.flags[INVISIBLE] || !entity.flags[PASSABLE]
            || entity.myTileListNode != nullptr
            || entity.myCreatureListNode != nullptr
            || entity.myWorldUIListNode != nullptr || entity.light != nullptr
            || entity.entity_sound != nullptr || entity.entity_rng != nullptr
            || entity.children.first != nullptr || entity.children.last != nullptr
            || entity.children.size != 0)
        {
            error = "actMagicRangefinder is outside the exact inert UID -3 Path preview state";
            return false;
        }
        identity = "path_preview";
        return true;
    }
    if (entity.behavior == &actItem)
    {
        identity = "item";
        return true;
    }
    if (entity.behavior == &actGate)
    {
        identity = "gate";
        return true;
    }
    if (entity.behavior == &actCeilingTile)
    {
        identity = "ceiling_tile";
        return true;
    }
    if (entity.behavior == &actAssistShrine)
    {
		bool selectedForInteraction = false;
		for (int player = 0; player < MAXPLAYERS; ++player)
		{
			selectedForInteraction = selectedForInteraction
				|| selectedEntity[player] == &entity
				|| client_selected[player] == &entity;
		}
		bool singlePlayerBinding = multiplayer == SINGLE
			&& playerEntityUidBySlot[0] != 0;
		bool noPlayerBindings = multiplayer == SINGLE;
		for (std::size_t slot = 0; slot < playerEntityUidBySlot.size(); ++slot)
		{
			singlePlayerBinding = singlePlayerBinding
				&& (slot == 0 || playerEntityUidBySlot[slot] == 0);
			noPlayerBindings = noPlayerBindings
				&& playerEntityUidBySlot[slot] == 0;
		}
		bool noAssistanceFlames = true;
		for (int player = 0; player < MAXPLAYERS; ++player)
		{
			if (!client_disconnected[player]
				&& (!stats[player]
					|| stats[player]->MISC_FLAGS[STAT_FLAG_ASSISTANCE_PLAYER_PTS] != 0))
			{
				noAssistanceFlames = false;
				break;
			}
		}
#if defined(USE_FMOD)
		constexpr bool supportedAudioLifetime = false;
#else
		constexpr bool supportedAudioLifetime = true;
#endif
		const bool initializedUnassistedProfile = singlePlayerBinding
			&& entity.ticks >= 1 && !entity.ranbehavior
			&& entity.shrineInit == 1 && entity.shrineAmbience > 0
			&& entity.shrineAmbience <= TICKS_PER_SECOND * 30
			&& (entity.light != nullptr || hasValidatedDeferredRuntimeLight);
		// doNewGame() can produce a source checkpoint before the first Entity
		// update while the map-authored shrine still has constructor callback state.
		// A local split-screen roster may already be registered in SINGLE mode.
		// The next real callback creates the tooltip and authored Light, advances
		// ambience, and remains covered by the production source/restored tick test.
		std::string boundPlayerSlots;
		for (std::size_t slot = 0; slot < playerEntityUidBySlot.size(); ++slot)
		{
			if (playerEntityUidBySlot[slot] != 0)
			{
				if (!boundPlayerSlots.empty()) boundPlayerSlots += ",";
				boundPlayerSlots += std::to_string(slot) + ":"
					+ std::to_string(playerEntityUidBySlot[slot]);
			}
		}
		const bool authoredPreFirstCallbackProfile = multiplayer == SINGLE
			&& hasWorldUITooltipPlayerRoster()
			&& entity.ticks == 0 && !entity.ranbehavior
			&& entity.shrineInit == 0 && entity.shrineAmbience == 0
			&& entity.myWorldUIListNode == nullptr && entity.light == nullptr
			&& !hasValidatedDeferredRuntimeLight;
		if (supportedAudioLifetime && noAssistanceFlames
			&& entity.sprite == 1484
			&& entity.skill[0] == 0 && entity.persistentID >= 0
			&& entity.parent == 0
			&& (initializedUnassistedProfile || authoredPreFirstCallbackProfile)
			&& entity.flags[PASSABLE] == false
			&& entity.sizex == 4 && entity.sizey == 4 && entity.z == 8.0
			&& entity.yaw == 0.0
			&& entity.children.first == nullptr
			&& entity.children.last == nullptr && entity.children.size == 0
			&& entity.myCreatureListNode == nullptr
			&& entity.myWorldUIListNode == nullptr
			&& entity.entity_sound == nullptr && entity.entity_rng != nullptr
			&& entity.interactedByMonster == 0 && !selectedForInteraction)
		{
			// Only the exact map-authored pre-first-callback state in SINGLE mode or the
			// initialized, unassisted slot-0 single-player profile is supported. The
			// pre-first-callback case may include a local split-screen roster, but both
			// profiles exclude interactions, assistance flames, and owned sound handles.
			// Network modes and FMOD lifetimes remain unsupported.
			identity = "assist_shrine";
			return true;
		}
		error = "live Assist Shrine is outside the verified unassisted single-player callback state (runtime UID "
			+ std::to_string(entity.getUID()) + ", sprite "
			+ std::to_string(entity.sprite) + ", interacting UID "
			+ std::to_string(entity.skill[0]) + ", assistance-flame state "
			+ (noAssistanceFlames ? "clear" : "present")
			+ ", single_player_binding="
			+ std::to_string(singlePlayerBinding)
			+ ", multiplayer_single=" + std::to_string(multiplayer == SINGLE)
			+ ", no_player_bindings=" + std::to_string(noPlayerBindings)
			+ ", bound_player_slots=" + boundPlayerSlots
			+ ", pre_first_callback_profile="
			+ std::to_string(authoredPreFirstCallbackProfile)
			+ ", shrine_world_ui="
			+ std::to_string(entity.myWorldUIListNode != nullptr)
			+ ", deferred_light="
			+ std::to_string(hasValidatedDeferredRuntimeLight)
			+ ", supported_audio="
			+ std::to_string(supportedAudioLifetime)
			+ ", ticks=" + std::to_string(entity.ticks)
			+ ", ranbehavior=" + std::to_string(entity.ranbehavior)
			+ ", persistent_id=" + std::to_string(entity.persistentID)
			+ ", parent=" + std::to_string(entity.parent)
			+ ", shrine_init=" + std::to_string(entity.shrineInit)
			+ ", ambience=" + std::to_string(entity.shrineAmbience)
			+ ", passable=" + std::to_string(entity.flags[PASSABLE])
			+ ", geometry=" + std::to_string(entity.sizex) + "x"
			+ std::to_string(entity.sizey) + "@z=" + std::to_string(entity.z)
			+ ",yaw=" + std::to_string(entity.yaw)
			+ ", empty_children=" + std::to_string(
				entity.children.first == nullptr && entity.children.last == nullptr
					&& entity.children.size == 0)
			+ ", creature_node="
			+ std::to_string(entity.myCreatureListNode != nullptr)
			+ ", runtime_light=" + std::to_string(entity.light != nullptr)
			+ ", entity_sound="
			+ std::to_string(entity.entity_sound != nullptr)
			+ ", entity_rng=" + std::to_string(entity.entity_rng != nullptr)
			+ ", monster_interaction="
			+ std::to_string(entity.interactedByMonster)
			+ ", selected=" + std::to_string(selectedForInteraction) + ")";
		return false;
    }
    if (entity.behavior == &actLightSource)
    {
        identity = "light_source";
        return true;
    }
    if (entity.behavior == &actFloorDecoration)
    {
        identity = "floor_decoration";
        return true;
    }
    if (entity.behavior == &actColliderDecoration
        && entity.colliderMaxHP == 0
        && entity.colliderDiggable == 0
        && entity.colliderHasCollision == 0
        && !entity.flags[BURNABLE]
        && !entity.flags[BURNING]
        && entity.light == nullptr
        && !automatiaColliderTransitionPending(entity.getUID()))
    {
        // This passive subtype does not enter the damageable path, consult
        // TileEntityList/map geometry, create lights, or use the spell-rise UID
        // registry. Its remaining callback mutation is fully represented by the
        // captured skills and flags.
        identity = "passive_collider_decoration";
        return true;
    }
    if (entity.behavior == &actColliderDecoration
        && entity.colliderMaxHP == 0
        && entity.colliderDiggable == 0
        && entity.colliderHasCollision == 1
        && !entity.flags[PASSABLE]
        && entity.sprite != 1197 && entity.sprite != 1198
        && entity.sprite != 1203 && entity.sprite != 1204
        && !entity.flags[BURNABLE]
        && !entity.flags[BURNING]
        && entity.light == nullptr
        && !automatiaColliderTransitionPending(entity.getUID()))
    {
        // A solid, non-damageable collider with PASSABLE already false skips
        // the TileEntityList/map entity query. Excluding the four wall-removal
        // sprites makes the remaining callback world-independent. Keep collision
        // exactly 1 so NPC/minotaur collision policy bits cannot be lost.
        identity = "solid_passive_collider_decoration";
        return true;
    }
    if (entity.behavior == &actCircuit)
    {
        // actCircuit derives only sprite, visibility and passability from the
        // runtime debug policy. Circuit status is in the captured skills array.
        identity = "circuit";
        return true;
    }
    if (entity.behavior == &actTrapPermanent)
    {
        // Trap pressure-plate scans use active tile and creature indexes, which
        // are rebuilt for the candidate before its first update. Trap state,
        // including pressurePlateTriggerType, is part of the Entity skill array.
        identity = "permanent_trap";
        return true;
    }
    if (entity.behavior == &actLadder)
    {
        bool selectedForInteraction = false;
        for (int player = 0; player < MAXPLAYERS; ++player)
        {
            selectedForInteraction = selectedForInteraction
                || selectedEntity[player] == &entity
                || client_selected[player] == &entity;
        }
#if defined(USE_FMOD)
        constexpr bool supportedAudioLifetime = false;
#else
        constexpr bool supportedAudioLifetime = true;
#endif
        if (supportedAudioLifetime && multiplayer == SINGLE
            && entity.sprite == 161 && entity.ticks == 0
            && entity.persistentID >= 0 && entity.parent == 0
            && !entity.ranbehavior
            && entity.skill[1] == 0 && entity.skill[3] == 0
            && entity.flags[PASSABLE] && entity.sizex == 4 && entity.sizey == 4
            && entity.z == 5.5 && entity.children.first == nullptr
            && entity.myWorldUIListNode == nullptr && entity.light == nullptr
            && entity.myCreatureListNode == nullptr
            && entity.entity_sound == nullptr && entity.entity_rng == nullptr
            && entity.interactedByMonster == 0
            && entity.itemAutoSalvageByPlayer == 0
            && !selectedForInteraction)
        {
            // This is only the untouched, ordinary map-generated exit ladder
            // immediately before its first callback. Its first update creates
            // production-owned tooltip nodes, resets the global poke cooldown
            // array without reading it, advances the captured ambience timer,
            // and calls the same initialized OpenAL output service on both
            // source and restored worlds. Secret, selected, aged, FMOD-owned,
            // or otherwise initialized ladder states remain unsupported.
            identity = "ladder_first_tick";
            return true;
        }
        if (supportedAudioLifetime && multiplayer == SINGLE
            && entity.sprite == 161 && entity.ticks >= 2
            && entity.persistentID >= 0 && entity.parent == 0
            && !entity.ranbehavior
            && entity.skill[1] >= 1
            && entity.skill[1] <= TICKS_PER_SECOND * 30
            && entity.skill[3] == 0
            && entity.playableFloor == DEFAULT_PLAYABLE_FLOOR
            && entity.structuralMapLayer() == 0
            && entity.flags[PASSABLE] && entity.sizex == 4 && entity.sizey == 4
            && entity.z == 5.5 && entity.children.first == nullptr
            && entity.myWorldUIListNode == nullptr
            && entity.myCreatureListNode == nullptr && entity.light == nullptr
            && entity.entity_sound == nullptr && entity.entity_rng == nullptr
            && entity.interactedByMonster == 0
            && entity.itemAutoSalvageByPlayer == 0
            && !selectedForInteraction)
        {
            // The generated ordinary exit Ladder has no persistent callback
            // effects after initialization while it is unselected. In the
            // OpenAL build its only changing state is the bounded ambience
            // countdown; the expiry callback is retained in the captured
            // skill state. Secret, selected, FMOD-owned, or resource-owning
            // ladders remain unsupported.
            identity = "ladder_idle";
            return true;
        }
    }
    if (entity.behavior == &actSoundSource)
    {
        bool selectedForInteraction = false;
        for (int player = 0; player < MAXPLAYERS; ++player)
        {
            selectedForInteraction = selectedForInteraction
                || selectedEntity[player] == &entity
                || client_selected[player] == &entity;
        }
#if defined(SOUND)
        constexpr bool soundSourceCallbackEnabled = true;
#else
        constexpr bool soundSourceCallbackEnabled = false;
#endif
        std::string topologyDetail;
        const bool supportedPowerableComponent =
            hasSupportedSoundSourceCircuitComponent(entity, ownerMap,
                topologyDetail);
        if (soundSourceCallbackEnabled && multiplayer == SINGLE
            && entity.sprite == 130 && entity.ticks == 0
            && entity.persistentID >= 0 && entity.parent == 0
            && !entity.ranbehavior
            && entity.playableFloor == DEFAULT_PLAYABLE_FLOOR
            && entity.authoredMapLayer == 0
            && entity.sizex == 2 && entity.sizey == 2
            && entity.children.first == nullptr
            && entity.myWorldUIListNode == nullptr
            && entity.myCreatureListNode == nullptr
            && entity.light == nullptr && entity.entity_sound == nullptr
            && entity.entity_rng == nullptr
            && entity.soundSourceFired == 0
            && entity.soundSourceToPlay == 513
            && entity.soundSourceVolume == 178
            && entity.soundSourceLatchOn == 0
            && entity.soundSourceDelay == 5
            && entity.soundSourceDelayCounter == 0
            && entity.soundSourceOrigin == 0
            // CIRCUIT_OFF is the production value 1. Keep the literal here
            // because the enum is private to Entity's mechanism implementation.
            && entity.skill[28] == 1
            && entity.flags[SPRITE] && entity.flags[INVISIBLE]
            && entity.flags[PASSABLE] && entity.flags[NOUPDATE]
            && !selectedForInteraction
            && supportedPowerableComponent)
        {
            // This is the verified sprite-130 map marker immediately before
            // its first production callback, connected only to OFF circuit
            // wires. Its OFF branch resets the captured delay counter without
            // audio or lighting side effects. Powered or fired sources, selected
            // or resource-owning sources, and dynamic connected mechanisms fail
            // closed.
            identity = "sound_source_off_first_tick";
            return true;
        }
        if (soundSourceCallbackEnabled && multiplayer == SINGLE
            && entity.sprite == 130 && entity.ticks >= 1
            && entity.persistentID >= 0 && entity.parent == 0
            && !entity.ranbehavior
            && entity.playableFloor == DEFAULT_PLAYABLE_FLOOR
            && entity.authoredMapLayer == 0
            && entity.sizex == 2 && entity.sizey == 2
            && entity.children.first == nullptr
            && entity.myWorldUIListNode == nullptr
            && entity.myCreatureListNode == nullptr
            && entity.light == nullptr && entity.entity_sound == nullptr
            && entity.entity_rng == nullptr
            && entity.soundSourceFired == 0
            && entity.soundSourceToPlay == 513
            && entity.soundSourceVolume == 178
            && entity.soundSourceLatchOn == 0
            && entity.soundSourceDelay == 5
            && entity.soundSourceDelayCounter == entity.soundSourceDelay
            && entity.soundSourceOrigin == 0
            && entity.skill[28] == 1
            && entity.flags[SPRITE] && entity.flags[INVISIBLE]
            && entity.flags[PASSABLE] && entity.flags[NOUPDATE]
            && !selectedForInteraction
            && supportedPowerableComponent)
        {
            // In the generated OFF state, actSoundSource only restores its
            // captured delay counter and leaves its circuit component untouched.
            // Keep this identity single-player, OFF, unselected, resource-free,
            // and isolated to OFF wires, just like the pristine first-tick case.
            identity = "sound_source_off_idle";
            return true;
        }
        error = "live actSoundSource is outside the verified OFF first-tick state "
            "(runtime UID " + std::to_string(entity.getUID())
            + ", sprite " + std::to_string(entity.sprite)
            + ", circuit_status " + std::to_string(entity.skill[28])
            + ", fired " + std::to_string(entity.soundSourceFired)
            + ", delay_counter " + std::to_string(entity.soundSourceDelayCounter)
            + ", light_present " + std::to_string(entity.light != nullptr)
            + ", sound_handle_present " + std::to_string(entity.entity_sound != nullptr)
            + ", topology " + topologyDetail
            + ")";
        return false;
    }
    if (entity.behavior == &actSwitch)
    {
        identity = "switch";
        return true;
    }
    if (entity.behavior == &actDoor)
    {
        identity = "door";
        return true;
    }
    if (entity.behavior == &actDoorFrame)
    {
        identity = "door_frame";
        return true;
    }
    if (entity.behavior == &actTorch)
    {
        bool selectedForInteraction = false;
        for (int player = 0; player < MAXPLAYERS; ++player)
        {
            selectedForInteraction = selectedForInteraction
                || selectedEntity[player] == &entity
                || client_selected[player] == &entity;
        }
#if defined(USE_FMOD)
        constexpr bool supportedAudioLifetime = false;
#else
        constexpr bool supportedAudioLifetime = true;
#endif
        if (supportedAudioLifetime && multiplayer == SINGLE && flickerLights
            && entity.sprite == 3 && entity.ticks == 0
            && entity.skill[0] == 0 && entity.skill[1] == 0
            && entity.skill[3] == 0 && entity.flags[PASSABLE]
            && entity.persistentID >= 0 && entity.parent == 0
            && entity.children.first == nullptr
            && entity.myWorldUIListNode == nullptr
            && entity.light == nullptr && entity.entity_sound == nullptr
            && entity.entity_rng == nullptr && !selectedForInteraction
            && entity.interactedByMonster == 0
            && entity.itemAutoSalvageByPlayer == 0
            && hasSupportedTorchBackingWall(entity, ownerMap))
        {
            // This identity represents only the untouched map-authored Torch
            // immediately before its first callback. actTorch then derives its
            // Light, flame, tooltip, sound trigger, and RNG changes from the
            // captured wall geometry and the matched production runtime.
            // Initialized Torches and any Torch with owned runtime resources
            // remain unsupported restoration payloads.
            identity = "torch_first_tick";
            return true;
        }
		const LightSourceTag expectedTorchLight = entity.skill[0] == 2
			? LIGHT_SOURCE_WALL_TORCH_FLICKER : LIGHT_SOURCE_WALL_TORCH;
		const bool torchLightMatches = entity.light
			? entity.light->sourceTag == static_cast<Uint8>(expectedTorchLight)
			: hasValidatedDeferredRuntimeLight;
		if (supportedAudioLifetime && multiplayer == SINGLE && flickerLights
			&& entity.sprite == 3 && entity.ticks >= 1
			&& (entity.skill[0] == 1 || entity.skill[0] == 2)
			&& entity.skill[1] >= 1 && entity.skill[1] <= 8
			&& entity.skill[3] >= 1 && entity.skill[3] <= 480
			&& entity.flags[PASSABLE] && entity.persistentID >= 0
			&& entity.parent == 0 && !entity.ranbehavior
			&& entity.children.first == nullptr
			&& entity.myWorldUIListNode == nullptr
			&& entity.myCreatureListNode == nullptr
			&& entity.playableFloor == DEFAULT_PLAYABLE_FLOOR
			&& entity.structuralMapLayer() == 0
			&& entity.structuralLightmapLayer() == 0
			&& torchLightMatches
			&& entity.entity_sound == nullptr && entity.entity_rng == nullptr
			&& !selectedForInteraction && entity.interactedByMonster == 0
			&& entity.itemAutoSalvageByPlayer == 0
			&& hasSupportedTorchBackingWall(entity, ownerMap))
		{
			// This is only the stable, post-callback wall Torch profile. The
			// callback-owned Light identity is derived from skill[0], its age and
			// all changing timers are serialized, and flame particles remain
			// separate shared-sentinel Entities in the graph. Resource-owning,
			// selected, non-single-player, or configuration-mismatched Torches
			// remain unsupported.
			identity = "torch_active";
			return true;
		}
		const bool supportedBackingWall =
			hasSupportedTorchBackingWall(entity, ownerMap);
		const auto actualLightSourceTag = entity.light
			? entity.light->sourceTag : static_cast<Uint8>(LIGHT_SOURCE_UNKNOWN);
		error = "live actTorch is outside the verified inactive/active callback profiles "
			"(runtime UID " + std::to_string(entity.getUID())
			+ ", multiplayer " + std::to_string(multiplayer)
			+ ", SINGLE " + std::to_string(SINGLE)
			+ ", flicker_lights " + std::to_string(flickerLights)
			+ ", audio_lifetime_supported "
			+ std::to_string(supportedAudioLifetime)
			+ ", sprite/ticks " + std::to_string(entity.sprite) + "/"
			+ std::to_string(entity.ticks)
			+ ", skills0/1/3 " + std::to_string(entity.skill[0]) + "/"
			+ std::to_string(entity.skill[1]) + "/"
			+ std::to_string(entity.skill[3])
			+ ", passable/PID/parent/ranbehavior "
			+ std::to_string(entity.flags[PASSABLE]) + "/"
			+ std::to_string(entity.persistentID) + "/"
			+ std::to_string(entity.parent) + "/"
			+ std::to_string(entity.ranbehavior)
			+ ", selected/monster_interaction/auto_salvage "
			+ std::to_string(selectedForInteraction) + "/"
			+ std::to_string(entity.interactedByMonster) + "/"
			+ std::to_string(entity.itemAutoSalvageByPlayer)
			+ ", child/tile/creature/world_ui "
			+ std::to_string(entity.children.first != nullptr) + "/"
			+ std::to_string(entity.myTileListNode != nullptr) + "/"
			+ std::to_string(entity.myCreatureListNode != nullptr) + "/"
			+ std::to_string(entity.myWorldUIListNode != nullptr)
			+ ", light/source_tag/expected_tag "
			+ std::to_string(entity.light != nullptr) + "/"
			+ std::to_string(actualLightSourceTag) + "/"
			+ std::to_string(static_cast<Uint8>(expectedTorchLight))
			+ ", sound/RNG "
			+ std::to_string(entity.entity_sound != nullptr) + "/"
			+ std::to_string(entity.entity_rng != nullptr)
			+ ", supported_backing_wall "
			+ std::to_string(supportedBackingWall)
			+ ", map " + map.name + ")";
		return false;
    }
    if (entity.behavior == &actColliderDecoration)
    {
        error = "live collider decoration is outside passive deterministic scope (runtime UID "
            + std::to_string(entity.getUID()) + ", sprite "
            + std::to_string(entity.sprite) + ", max_hp "
            + std::to_string(entity.colliderMaxHP) + ", diggable "
            + std::to_string(entity.colliderDiggable) + ", collision "
            + std::to_string(entity.colliderHasCollision) + ", burnable "
            + std::to_string(entity.flags[BURNABLE]) + ", burning "
            + std::to_string(entity.flags[BURNING]) + ", light_present "
            + std::to_string(entity.light != nullptr) + ", passable "
            + std::to_string(entity.flags[PASSABLE]) + ", collider_init "
            + std::to_string(entity.colliderInit) + ", z "
            + std::to_string(entity.z) + ", transition_pending "
            + std::to_string(automatiaColliderTransitionPending(entity.getUID())) + ")";
        return false;
    }
    if (entity.behavior == &actFurniture)
    {
        if (entity.furnitureType == FURNITURE_CHAIR
            && entity.sprite == 272
            && entity.furnitureInit == 0
            && entity.furnitureHealth == 0
            && entity.furnitureMaxHealth == 0
            && entity.furnitureOldHealth == 0
            && entity.ticks == 0
            && entity.persistentID >= 0
            && entity.parent == 0
            && !entity.ranbehavior
            && entity.children.first == nullptr
            && entity.myWorldUIListNode == nullptr
            && entity.myCreatureListNode == nullptr
            && entity.light == nullptr
            && entity.entity_sound == nullptr
            && !entity.flags[BURNING]
            && entity.flags[BURNABLE]
            && entity.entity_rng != nullptr
            && entity.entity_rng->isSeeded())
        {
            // The untouched map-generated chair has a verified first callback:
            // it consumes one draw from its own captured, seeded Entity RNG and
            // initializes health/old-health/max-health to the same 4..7 value.
            // It creates no child, tooltip, sound, light, or map ownership.
            identity = "furniture_chair_init";
            return true;
        }
        bool chairSelectedForInteraction = false;
        for (int player = 0; player < MAXPLAYERS; ++player)
        {
            chairSelectedForInteraction = chairSelectedForInteraction
                || selectedEntity[player] == &entity
                || client_selected[player] == &entity;
        }
        if (multiplayer == SINGLE && clientnum == 0
            && entity.furnitureType == FURNITURE_CHAIR
            && entity.sprite == 272
            && entity.furnitureInit == 1
            && entity.furnitureHealth >= 4
            && entity.furnitureHealth <= 7
            && entity.furnitureMaxHealth == entity.furnitureHealth
            && entity.furnitureOldHealth == entity.furnitureHealth
            && entity.ticks >= 1
            && entity.persistentID >= 0
            && entity.parent == 0 && !entity.ranbehavior
            && entity.children.first == nullptr
            && entity.myWorldUIListNode == nullptr
            && entity.myCreatureListNode == nullptr
            && entity.playableFloor == DEFAULT_PLAYABLE_FLOOR
            && entity.structuralMapLayer() == 0
            && entity.structuralLightmapLayer() == 0
            && entity.light == nullptr && entity.entity_sound == nullptr
            && entity.flags[BURNABLE] && !entity.flags[BURNING]
            && entity.entity_rng != nullptr
            && entity.entity_rng->isSeeded()
            && entity.entity_rng->bytesRead() == sizeof(int)
            && !chairSelectedForInteraction
            && entity.interactedByMonster == 0
            && entity.itemAutoSalvageByPlayer == 0)
        {
            // After the generated chair's first callback, its only owned RNG
            // draw initializes health to 4..7. In the unselected, non-burning
            // single-player state, later callbacks only copy health to old
            // health. Keep the exact one-draw state and exclude interaction,
            // damage, burning, and resource/ownership side effects.
            identity = "furniture_chair_active";
            return true;
        }
        if (entity.furnitureType == FURNITURE_TABLE
            && entity.furnitureInit == 0
            && entity.furnitureHealth == 0
            && entity.furnitureMaxHealth == 0
            && entity.furnitureOldHealth == 0
            && !entity.flags[BURNING]
            && entity.entity_rng != nullptr
            && entity.entity_rng->isSeeded())
        {
            // The table's initialization branch only consumes its owned seeded
            // Entity RNG, initializes the four captured skill aliases above, and
            // sets BURNABLE. It does not query globals, map indexes, Player UI,
            // drops, or neighbors. Exclude other furniture types because beds,
            // especially bunkbeds, can allocate WorldUI during initialization.
            identity = "furniture_table_init";
            return true;
        }
        bool selectedForInteraction = false;
        for (int player = 0; player < MAXPLAYERS; ++player)
        {
            selectedForInteraction = selectedForInteraction
                || selectedEntity[player] == &entity
                || client_selected[player] == &entity;
        }
        if (entity.furnitureType == FURNITURE_TABLE
            && entity.furnitureInit == 1
            && entity.furnitureHealth > 0
            && entity.furnitureMaxHealth >= 15
            && entity.furnitureMaxHealth <= 19
            && entity.furnitureHealth <= entity.furnitureMaxHealth
            && entity.furnitureOldHealth == entity.furnitureHealth
            && entity.flags[BURNABLE]
            && !entity.flags[BURNING]
            && !selectedForInteraction
            && entity.entity_rng != nullptr
            && entity.entity_rng->isSeeded())
        {
            // An initialized, non-burning table has a passive callback only
            // when it is not the process-global selected entity. In this
            // bounded state actFurniture synchronizes old health and does not
            // use RNG, map, UI, or item services. Selection interaction stays
            // excluded and is derived again by ordinary gameplay.
            identity = "furniture_table_active";
            return true;
        }
        error = "live furniture behavior is outside deterministic reconstruction scope (runtime UID "
            + std::to_string(entity.getUID()) + ", sprite "
            + std::to_string(entity.sprite) + ", type "
            + std::to_string(entity.furnitureType) + ", initialized "
            + std::to_string(entity.furnitureInit) + ", health "
            + std::to_string(entity.furnitureHealth) + ", max_health "
            + std::to_string(entity.furnitureMaxHealth) + ", old_health "
            + std::to_string(entity.furnitureOldHealth) + ", burnable "
            + std::to_string(entity.flags[BURNABLE]) + ", burning "
            + std::to_string(entity.flags[BURNING]) + ", entity_rng_seeded "
            + std::to_string(entity.entity_rng && entity.entity_rng->isSeeded())
            + ", parent_uid " + std::to_string(entity.parent) + ")";
        return false;
    }
    if (entity.behavior == &actMagiclightBall)
    {
        const auto casterNode = ownerMap.entities_map.find(
            static_cast<Sint32>(entity.parent));
        Entity* caster = nullptr;
        if (entity.parent != 0 && casterNode != ownerMap.entities_map.end()
            && casterNode->second && ownerMap.entities
            && casterNode->second->list == ownerMap.entities
            && casterNode->second->element)
        {
            bool registeredNode = false;
            for (const node_t* candidate = ownerMap.entities->first;
                candidate; candidate = candidate->next)
            {
                if (candidate == casterNode->second)
                {
                    registeredNode = true;
                    break;
                }
            }
            if (registeredNode)
            {
                caster = static_cast<Entity*>(casterNode->second->element);
            }
        }

        const node_t* const childNode = entity.children.first;
        const spell_t* const spell = childNode
            ? static_cast<const spell_t*>(childNode->element) : nullptr;
        const bool spellChildOwned = childNode && spell
            && childNode == entity.children.last
            && entity.children.size == 1
            && childNode->prev == nullptr && childNode->next == nullptr
            && childNode->list == &entity.children
            && childNode->deconstructor == &spellDeconstructor
            && childNode->size == sizeof(spell_t)
            && spell->ID == SPELL_LIGHT
            && spell->caster == entity.parent
            && spell->sustain && !spell->magicstaff
            && spell->channel_duration > 0
            && spell->sustain_node != nullptr
            && spell->magic_effects_node == nullptr
            && spell_isChanneled(const_cast<spell_t*>(spell));

        const bool validCaster = caster && caster != &entity
            && caster->behavior == &actPlayer && caster->skill[2] == 0
            && playerEntityUidBySlot[0] == caster->getUID()
            && caster->playableFloor == entity.playableFloor
            && caster->structuralMapLayer() == entity.structuralMapLayer()
            && caster->getStats() && caster->getStats()->HP > 0;
        const bool supportedCallbackState = multiplayer == SINGLE
            && clientnum == 0 && entity.sprite == 174
            && entity.parent != 0 && validCaster && spellChildOwned
            && entity.skill[0] == 1 && entity.skill[2] == -10
            && entity.skill[1] == 0 && entity.skill[3] == 0
            && entity.skill[4] >= 0
            && entity.skill[4] < static_cast<Sint32>(ownerMap.width * 16)
            && entity.skill[5] >= 0
            && entity.skill[5] < static_cast<Sint32>(ownerMap.height * 16)
            && entity.skill[6] == 0 && entity.skill[7] == -5
            && entity.skill[8] >= 0 && entity.skill[8] <= 361
            && entity.skill[9] == 0
            && entity.skill[10] >= 0 && entity.skill[10] <= 5
            && (entity.skill[11] == 1 || entity.skill[11] == 2)
            && (flickerLights || entity.skill[11] == 1)
            && entity.skill[12] >= 0
            && entity.skill[12] <= spell->channel_duration
            && std::isfinite(entity.fskill[0])
            && entity.fskill[0] >= 0.0 && entity.fskill[0] <= 1.0
            && entity.fskill[1] == 0.0
            && std::isfinite(entity.fskill[2])
            && entity.fskill[2] >= 0.0 && entity.fskill[2] <= 1.0
            && std::isfinite(entity.fskill[3])
            && entity.fskill[3] >= 0.0 && entity.fskill[3] < 16.0 * 16.0
            && entity.flags[PASSABLE] && entity.flags[UPDATENEEDED]
            && entity.sizex == 1 && entity.sizey == 1
			&& (entity.light != nullptr || hasValidatedDeferredRuntimeLight)
			&& !entity.path
            && !entity.entity_sound && !entity.entity_rng
            && !entity.myWorldUIListNode && !entity.myCreatureListNode
            && entity.x >= 0.0 && entity.y >= 0.0
            && entity.x < static_cast<double>(ownerMap.width) * 16.0
            && entity.y < static_cast<double>(ownerMap.height) * 16.0;

        if (supportedCallbackState)
        {
            // The two identities bind the only process setting read by the
            // supported single-player callback. All remaining Lightball phase
            // state is in Entity skills/fskills; the Spell child and Player
            // channel alias are captured through the existing ordered DTO.
            identity = flickerLights
                ? "magic_light_ball_flicker_on"
                : "magic_light_ball_flicker_off";
            return true;
        }
        error = "live actMagiclightBall callback is outside the bounded single-player SPELL_LIGHT state "
            "(requires slot-0 Player caster, one sustained non-staff channel Spell, initialized "
            "Entity phase, an owned authored Light, map-affine geometry, and no uncaptured "
            "path/audio/RNG/UI ownership; network roles remain unsupported) (runtime UID "
            + std::to_string(entity.getUID()) + ", sprite "
            + std::to_string(entity.sprite) + ", parent UID "
            + std::to_string(entity.parent) + ", parent resolved "
            + std::to_string(caster != nullptr) + ", Spell child valid "
            + std::to_string(spellChildOwned) + ", light present "
            + std::to_string(entity.light != nullptr) + ", path present "
            + std::to_string(entity.path != nullptr) + ", multiplayer "
            + std::to_string(multiplayer) + ", client number "
            + std::to_string(clientnum) + ", flicker lights "
            + std::to_string(flickerLights)
            + ", valid caster " + std::to_string(validCaster)
            + ", caster slot " + std::to_string(caster ? caster->skill[2] : -1)
            + ", slot-0 UID " + std::to_string(playerEntityUidBySlot[0])
            + ", caster UID " + std::to_string(caster ? caster->getUID() : 0)
            + ", caster floor/layer "
            + std::to_string(caster ? caster->playableFloor : -999)
            + "/" + std::to_string(caster ? caster->structuralMapLayer() : -999)
            + ", Lightball floor/layer " + std::to_string(entity.playableFloor)
            + "/" + std::to_string(entity.structuralMapLayer())
            + ", caster HP " + std::to_string(caster && caster->getStats()
                ? caster->getStats()->HP : -1)
            + ", skills [" + std::to_string(entity.skill[0]) + ","
            + std::to_string(entity.skill[1]) + "," + std::to_string(entity.skill[2])
            + "," + std::to_string(entity.skill[3]) + ","
            + std::to_string(entity.skill[4]) + "," + std::to_string(entity.skill[5])
            + "," + std::to_string(entity.skill[6]) + ","
            + std::to_string(entity.skill[7]) + "," + std::to_string(entity.skill[8])
            + "," + std::to_string(entity.skill[9]) + ","
            + std::to_string(entity.skill[10]) + "," + std::to_string(entity.skill[11])
            + "," + std::to_string(entity.skill[12]) + "] fskills ["
            + std::to_string(entity.fskill[0]) + "," + std::to_string(entity.fskill[1])
            + "," + std::to_string(entity.fskill[2]) + ","
            + std::to_string(entity.fskill[3]) + "] flags/size "
            + std::to_string(entity.flags[PASSABLE]) + "/"
            + std::to_string(entity.flags[UPDATENEEDED]) + "/"
            + std::to_string(entity.sizex) + "/" + std::to_string(entity.sizey)
            + ", spell id/sustain/staff/duration/skill "
            + std::to_string(spell ? spell->ID : -1) + "/"
            + std::to_string(spell && spell->sustain) + "/"
            + std::to_string(spell && spell->magicstaff) + "/"
            + std::to_string(spell ? spell->channel_duration : -1) + "/"
            + std::to_string(spell ? spell->skillID : -1)
            + ", forbidden audio/RNG/UI/creature "
            + std::to_string(entity.entity_sound != nullptr) + "/"
            + std::to_string(entity.entity_rng != nullptr) + "/"
            + std::to_string(entity.myWorldUIListNode != nullptr) + "/"
            + std::to_string(entity.myCreatureListNode != nullptr)
            + ", position " + std::to_string(entity.x) + "/"
            + std::to_string(entity.y) + ", map size "
            + std::to_string(ownerMap.width) + "/" + std::to_string(ownerMap.height)
            + ")";
        return false;
    }
    std::string hudBehaviorIdentity;
    bool weaponArmRole = false;
    if (entity.behavior == &actHudWeapon)
    {
        hudBehaviorIdentity = "hud_weapon";
        weaponArmRole = true;
    }
    else if (entity.behavior == &actHudArm)
    {
        hudBehaviorIdentity = "hud_arm";
        weaponArmRole = true;
    }
    else if (entity.behavior == &actLeftHandMagic)
    {
        hudBehaviorIdentity = "hud_left_hand_magic";
    }
    else if (entity.behavior == &actRightHandMagic)
    {
        hudBehaviorIdentity = "hud_right_hand_magic";
    }
    else if (entity.behavior == &actHudShield)
    {
        hudBehaviorIdentity = "hud_shield";
    }
    else if (entity.behavior == &actHudAdditional)
    {
        hudBehaviorIdentity = "hud_additional";
    }
    else if (entity.behavior == &actHudArrowModel)
    {
        hudBehaviorIdentity = "hud_arrow_model";
    }
    else if (entity.behavior == &actHudAdditional2)
    {
        hudBehaviorIdentity = "hud_additional2";
    }
    if (!hudBehaviorIdentity.empty())
    {
        if (!validatePlayerHudEntityOwner(entity, ownerMap,
            playerEntityUidBySlot, hudBehaviorIdentity, weaponArmRole, error))
        {
            return false;
        }
        identity = hudBehaviorIdentity;
        return true;
    }
    std::string behaviorName = "unidentified";
    if (entity.behavior == &actEmpty) behaviorName = "actEmpty";
    else if (entity.behavior == &actPlayerLimb) behaviorName = "actPlayerLimb";
    else if (entity.behavior == &actMonster) behaviorName = "actMonster";
    else if (entity.behavior == &actDoor) behaviorName = "actDoor";
    else if (entity.behavior == &actDoorFrame) behaviorName = "actDoorFrame";
    else if (entity.behavior == &actSprite) behaviorName = "actSprite";
    else if (entity.behavior == &actSpriteNametag) behaviorName = "actSpriteNametag";
    else if (entity.behavior == &actFurniture) behaviorName = "actFurniture";
    else if (entity.behavior == &actAnimator) behaviorName = "actAnimator";
    else if (entity.behavior == &actTorch) behaviorName = "actTorch";
    else if (entity.behavior == &actSignalGateAND)
        behaviorName = "actSignalGateAND";
    else if (entity.behavior == &actSwitch) behaviorName = "actSwitch";
    else if (entity.behavior == &actSwitchWithTimer)
        behaviorName = "actSwitchWithTimer";
    else if (entity.behavior == &actCircuit) behaviorName = "actCircuit";
    else if (entity.behavior == &actWallButton) behaviorName = "actWallButton";
    else if (entity.behavior == &actWallLock) behaviorName = "actWallLock";
    else if (entity.behavior == &actSignalTimer)
        behaviorName = "actSignalTimer";
	// Keep unsupported map-installed callbacks fail-closed, but name them in the
	// capture diagnostic so production startup exposes the exact next missing
	// behavior instead of only a runtime UID and sprite number.
	else if (entity.behavior == &actArrowTrap) behaviorName = "actArrowTrap";
	else if (entity.behavior == &actBoulderTrap) behaviorName = "actBoulderTrap";
	else if (entity.behavior == &actLadder) behaviorName = "actLadder";
	else if (entity.behavior == &actDaedalusShrine) behaviorName = "actDaedalusShrine";
	else if (entity.behavior == &actPortal) behaviorName = "actPortal";
	else if (entity.behavior == &actGoldBag) behaviorName = "actGoldBag";
	else if (entity.behavior == &actCampfire) behaviorName = "actCampfire";
	else if (entity.behavior == &actFountain) behaviorName = "actFountain";
	else if (entity.behavior == &actSink) behaviorName = "actSink";
	else if (entity.behavior == &actChest) behaviorName = "actChest";
	else if (entity.behavior == &actChestLid) behaviorName = "actChestLid";
	else if (entity.behavior == &actLiquid) behaviorName = "actLiquid";
	else if (entity.behavior == &actTrap) behaviorName = "actTrap";
	else if (entity.behavior == &actTrapPermanent) behaviorName = "actTrapPermanent";
	else if (entity.behavior == &actMinotaurTrap) behaviorName = "actMinotaurTrap";
	else if (entity.behavior == &actSummonTrap) behaviorName = "actSummonTrap";
	else if (entity.behavior == &actHeadstone) behaviorName = "actHeadstone";
	else if (entity.behavior == &actRotate) behaviorName = "actRotate";
	else if (entity.behavior == &actLadderReverse) behaviorName = "actLadderReverse";
	else if (entity.behavior == &actLadderUp) behaviorName = "actLadderUp";
	else if (entity.behavior == &actBoulder) behaviorName = "actBoulder";
	else if (entity.behavior == &actMCaxe) behaviorName = "actMCaxe";
	else if (entity.behavior == &actWinningPortal) behaviorName = "actWinningPortal";
	else if (entity.behavior == &actSpearTrap) behaviorName = "actSpearTrap";
	else if (entity.behavior == &actMagicTrap) behaviorName = "actMagicTrap";
	else if (entity.behavior == &actWallBuster) behaviorName = "actWallBuster";
	else if (entity.behavior == &actWallBuilder) behaviorName = "actWallBuilder";
	else if (entity.behavior == &actDevilTeleport) behaviorName = "actDevilTeleport";
	else if (entity.behavior == &actCrystalShard) behaviorName = "actCrystalShard";
	else if (entity.behavior == &actPowerCrystalBase) behaviorName = "actPowerCrystalBase";
	else if (entity.behavior == &actPowerCrystal) behaviorName = "actPowerCrystal";
	else if (entity.behavior == &actBeartrap) behaviorName = "actBeartrap";
	else if (entity.behavior == &actStalagColumn) behaviorName = "actStalagColumn";
	else if (entity.behavior == &actStalagFloor) behaviorName = "actStalagFloor";
	else if (entity.behavior == &actStalagCeiling) behaviorName = "actStalagCeiling";
	else if (entity.behavior == &actPedestalBase) behaviorName = "actPedestalBase";
	else if (entity.behavior == &actPedestalOrb) behaviorName = "actPedestalOrb";
	else if (entity.behavior == &actMidGamePortal) behaviorName = "actMidGamePortal";
	else if (entity.behavior == &actTeleporter) behaviorName = "actTeleporter";
	else if (entity.behavior == &actCeilingTile) behaviorName = "actCeilingTile";
	else if (entity.behavior == &actMagicTrapCeiling) behaviorName = "actMagicTrapCeiling";
	else if (entity.behavior == &actColumn) behaviorName = "actColumn";
	else if (entity.behavior == &actPistonBase) behaviorName = "actPistonBase";
	else if (entity.behavior == &actPistonCam) behaviorName = "actPistonCam";
	else if (entity.behavior == &actFloorDecoration) behaviorName = "actFloorDecoration";
	else if (entity.behavior == &actExpansionEndGamePortal) behaviorName = "actExpansionEndGamePortal";
	else if (entity.behavior == &actSoundSource) behaviorName = "actSoundSource";
	else if (entity.behavior == &actLightSource) behaviorName = "actLightSource";
	else if (entity.behavior == &actTextSource) behaviorName = "actTextSource";
	else if (entity.behavior == &actCustomPortal) behaviorName = "actCustomPortal";
	else if (entity.behavior == &actStatueAnimator) behaviorName = "actStatueAnimator";
	else if (entity.behavior == &actStatue) behaviorName = "actStatue";
	else if (entity.behavior == &actTeleportShrine) behaviorName = "actTeleportShrine";
	else if (entity.behavior == &actBell) behaviorName = "actBell";
	else if (entity.behavior == &actAssistShrine) behaviorName = "actAssistShrine";
	else if (entity.behavior == &actIronDoor) behaviorName = "actIronDoor";
	else if (entity.behavior == &actWind) behaviorName = "actWind";
	else if (entity.behavior == &actCauldron) behaviorName = "actCauldron";
	else if (entity.behavior == &actWorkbench) behaviorName = "actWorkbench";
	else if (entity.behavior == &actMailbox) behaviorName = "actMailbox";
	else if (entity.behavior == &actPlayableFloorTransition)
		behaviorName = "actPlayableFloorTransition";
	else if (entity.behavior == &actBoulderTrapHole)
		behaviorName = "actBoulderTrapHole";
	else if (entity.behavior == &actTrapPermanent)
		behaviorName = "actTrapPermanent";
	else if (entity.behavior == &actColliderDecoration)
		behaviorName = "actColliderDecoration";
	else if (entity.behavior == &actHudWeapon)
		behaviorName = "actHudWeapon";
	else if (entity.behavior == &actHudArm)
		behaviorName = "actHudArm";
	else if (entity.behavior == &actHudShield)
		behaviorName = "actHudShield";
	else if (entity.behavior == &actHudAdditional)
		behaviorName = "actHudAdditional";
	else if (entity.behavior == &actHudArrowModel)
		behaviorName = "actHudArrowModel";
	else if (entity.behavior == &actHudAdditional2)
		behaviorName = "actHudAdditional2";
	else if (entity.behavior == &actLeftHandMagic)
		behaviorName = "actLeftHandMagic";
	else if (entity.behavior == &actRightHandMagic)
		behaviorName = "actRightHandMagic";
    error = "live Entity behavior is not supported by deterministic graph reconstruction ("
        + behaviorName + ", runtime UID "
        + std::to_string(entity.getUID()) + ", sprite "
        + std::to_string(entity.sprite);
    if (behaviorName == "unidentified" || behaviorName == "actHudWeapon"
        || behaviorName == "actHudArm" || behaviorName == "actHudShield"
        || behaviorName == "actHudAdditional" || behaviorName == "actHudArrowModel"
        || behaviorName == "actHudAdditional2" || behaviorName == "actLeftHandMagic"
        || behaviorName == "actRightHandMagic" || behaviorName == "actPlayerLimb")
    {
        std::string skillState;
        for (std::size_t index = 0; index < NUMENTITYSKILLS; ++index)
        {
            if (!skillState.empty())
            {
                skillState += ",";
            }
            skillState += std::to_string(index) + ":"
                + std::to_string(entity.skill[index]);
        }
        std::string parentState = ", parent_resolved 0";
        const auto parentEntry = ownerMap.entities_map.find(
            static_cast<Sint32>(entity.parent));
        if (entity.parent != 0 && ownerMap.entities
            && parentEntry != ownerMap.entities_map.end() && parentEntry->second)
        {
            for (node_t* parentNode = ownerMap.entities->first;
                parentNode; parentNode = parentNode->next)
            {
                if (parentNode == parentEntry->second
                    && parentNode->list == ownerMap.entities
                    && parentNode->element)
                {
                    const auto* parent = static_cast<const Entity*>(parentNode->element);
                    parentState = ", parent_resolved 1, parent_sprite "
                        + std::to_string(parent->sprite)
                        + ", parent_persistent_id "
                        + std::to_string(parent->persistentID)
                        + ", parent_is_hud_arm "
                        + std::to_string(parent->behavior == &actHudArm)
                        + ", parent_is_collider_decoration "
                        + std::to_string(parent->behavior == &actColliderDecoration)
                        + ", parent_collider_damage_types "
                        + std::to_string(parent->colliderDamageTypes)
                        + ", parent_collider_init "
                        + std::to_string(parent->colliderInit);
                    break;
                }
            }
        }
        error += ", parent_uid " + std::to_string(entity.parent)
            + parentState
            + ", persistent_id " + std::to_string(entity.persistentID)
            + ", ticks/ranbehavior " + std::to_string(entity.ticks)
            + "/" + std::to_string(entity.ranbehavior)
            + ", position " + std::to_string(entity.x) + "/"
            + std::to_string(entity.y) + "/" + std::to_string(entity.z)
            + ", yaw " + std::to_string(entity.yaw)
            + ", floor/layer " + std::to_string(entity.playableFloor)
            + "/" + std::to_string(entity.structuralMapLayer())
            + ", size " + std::to_string(entity.sizex) + "x"
            + std::to_string(entity.sizey)
            + ", flags passable/noupdate/sprite/invisible/update/burnable/burning "
            + std::to_string(entity.flags[PASSABLE]) + "/"
            + std::to_string(entity.flags[NOUPDATE]) + "/"
            + std::to_string(entity.flags[SPRITE]) + "/"
            + std::to_string(entity.flags[INVISIBLE]) + "/"
            + std::to_string(entity.flags[UPDATENEEDED]) + "/"
            + std::to_string(entity.flags[BURNABLE]) + "/"
            + std::to_string(entity.flags[BURNING])
            + ", nodes map/world_ui/creature/tile "
            + std::to_string(entity.mynode != nullptr) + "/"
            + std::to_string(entity.myWorldUIListNode != nullptr) + "/"
            + std::to_string(entity.myCreatureListNode != nullptr) + "/"
            + std::to_string(entity.myTileListNode != nullptr)
            + ", resources path/light/sound/rng "
            + std::to_string(entity.path != nullptr) + "/"
            + std::to_string(entity.light != nullptr) + "/"
            + std::to_string(entity.entity_sound != nullptr) + "/"
            + std::to_string(entity.entity_rng != nullptr)
            + ", skills [" + skillState + "]"
            + ", fskills [" + std::to_string(entity.fskill[0]) + "/"
            + std::to_string(entity.fskill[1]) + "/"
            + std::to_string(entity.fskill[2]) + "/"
            + std::to_string(entity.fskill[3]) + "]";
    }
    if (entity.behavior == &actTrapPermanent)
    {
        error += ", powered " + std::to_string(entity.skill[0])
            + ", skip_entity_scan " + std::to_string(entity.skill[1])
            + ", trigger_type " + std::to_string(entity.pressurePlateTriggerType)
            + ", map_name " + map.name
            + ", invisible " + std::to_string(entity.flags[INVISIBLE]);
    }
    else if (entity.behavior == &actTorch)
    {
        error += ", x " + std::to_string(entity.x)
            + ", y " + std::to_string(entity.y)
            + ", z " + std::to_string(entity.z)
            + ", yaw " + std::to_string(entity.yaw)
            + ", ticks " + std::to_string(entity.ticks)
            + ", lighting_skill " + std::to_string(entity.skill[0])
            + ", flicker_skill " + std::to_string(entity.skill[1])
            + ", fire_skill " + std::to_string(entity.skill[3])
            + ", passable " + std::to_string(entity.flags[PASSABLE])
            + ", light_present " + std::to_string(entity.light != nullptr)
            + ", entity_sound_present " + std::to_string(entity.entity_sound != nullptr)
            + ", entity_rng_seeded "
            + std::to_string(entity.entity_rng && entity.entity_rng->isSeeded())
            + ", playable_floor " + std::to_string(entity.playableFloor)
            + ", map_name " + map.name;
    }
    else if (entity.behavior == &actSoundSource)
    {
        error += ", ticks " + std::to_string(entity.ticks)
            + ", persistent_id " + std::to_string(entity.persistentID)
            + ", parent_uid " + std::to_string(entity.parent)
            + ", circuit_status " + std::to_string(entity.skill[28])
            + ", fired " + std::to_string(entity.skill[0])
            + ", sound_id " + std::to_string(entity.skill[1])
            + ", volume " + std::to_string(entity.skill[2])
            + ", latch " + std::to_string(entity.skill[3])
            + ", delay " + std::to_string(entity.skill[4])
            + ", delay_counter " + std::to_string(entity.skill[5])
            + ", origin " + std::to_string(entity.skill[6])
            + ", passable " + std::to_string(entity.flags[PASSABLE])
            + ", invisible " + std::to_string(entity.flags[INVISIBLE])
            + ", no_update " + std::to_string(entity.flags[NOUPDATE])
            + ", light_present " + std::to_string(entity.light != nullptr)
            + ", entity_sound_present " + std::to_string(entity.entity_sound != nullptr)
            + ", entity_rng_present " + std::to_string(entity.entity_rng != nullptr)
            + ", multiplayer " + std::to_string(multiplayer)
            + ", map_name " + map.name;
    }
    else if (entity.behavior == &actLadder)
    {
        bool selectedForInteraction = false;
        for (int player = 0; player < MAXPLAYERS; ++player)
        {
            selectedForInteraction = selectedForInteraction
                || selectedEntity[player] == &entity
                || client_selected[player] == &entity;
        }
        error += ", ticks " + std::to_string(entity.ticks)
            + ", persistent_id " + std::to_string(entity.persistentID)
            + ", parent_uid " + std::to_string(entity.parent)
            + ", ambience_timer " + std::to_string(entity.skill[1])
            + ", secret_entrance " + std::to_string(entity.skill[3])
            + ", passable " + std::to_string(entity.flags[PASSABLE])
            + ", size " + std::to_string(entity.sizex) + "x"
            + std::to_string(entity.sizey)
            + ", z " + std::to_string(entity.z)
            + ", selected " + std::to_string(selectedForInteraction)
            + ", world_ui_present " + std::to_string(entity.myWorldUIListNode != nullptr)
            + ", light_present " + std::to_string(entity.light != nullptr)
            + ", entity_sound_present " + std::to_string(entity.entity_sound != nullptr)
            + ", entity_rng_present " + std::to_string(entity.entity_rng != nullptr)
            + ", multiplayer " + std::to_string(multiplayer)
            + ", map_name " + map.name;
    }
    error += ")";
    return false;
}

Json indexedAttributesJson(
    const std::unordered_map<Sint32, Uint32>& attributes)
{
    std::vector<std::pair<Sint32, Uint32>> ordered(
        attributes.begin(), attributes.end());
    std::sort(ordered.begin(), ordered.end());
    Json result = Json::array();
    for (const auto& attribute : ordered)
    {
        result.push_back({attribute.first, attribute.second});
    }
    return result;
}

Json exclusionBitmapJson(const bool* bitmap, const std::size_t count)
{
    Json values = Json::array();
    if (bitmap)
    {
        values.get_ref<Json::array_t&>().reserve(count);
        for (std::size_t index = 0; index < count; ++index)
        {
            values.push_back(bitmap[index]);
        }
    }
    return Json{{"present", bitmap != nullptr}, {"values", std::move(values)}};
}

bool appendFiniteVectorComponents(const std::vector<vec4_t>& source,
	const std::size_t expectedVectors, std::vector<std::uint32_t>& components,
	std::string& error)
{
	if (source.size() != expectedVectors
		|| expectedVectors > std::numeric_limits<std::size_t>::max() / 4U)
	{
		error = "map lightmap accumulator has invalid vector dimensions";
		return false;
	}
	components.clear();
	components.reserve(expectedVectors * 4U);
	for (const vec4_t& value : source)
	{
		const float values[4] = {value.x, value.y, value.z, value.w};
		for (const float component : values)
		{
			if (!std::isfinite(component))
			{
				error = "map lightmap accumulator contains a non-finite component";
				return false;
			}
			std::uint32_t bits = 0;
			static_assert(sizeof(bits) == sizeof(component),
				"lightmap accumulator requires 32-bit float components");
			std::memcpy(&bits, &component, sizeof(bits));
			components.push_back(bits);
		}
	}
	return true;
}

std::uint64_t lightmapComponentsFnv1a64(const std::string& encoded) noexcept
{
	std::uint64_t hash = UINT64_C(14695981039346656037);
	for (const unsigned char value : encoded)
	{
		hash ^= value;
		hash *= UINT64_C(1099511628211);
	}
	return hash;
}

std::string encodeLightmapComponents(
	const std::vector<std::uint32_t>& components)
{
	static constexpr char digits[] = "0123456789abcdef";
	if (components.size() > std::numeric_limits<std::size_t>::max() / 8U)
	{
		throw std::length_error("lightmap accumulator component encoding overflows");
	}
	std::string encoded;
	encoded.reserve(components.size() * 8U);
	for (const std::uint32_t bits : components)
	{
		for (int shift = 28; shift >= 0; shift -= 4)
		{
			encoded.push_back(digits[(bits >> shift) & 0x0fU]);
		}
	}
	return encoded;
}

Json lightmapAccumulatorStateJson(
	const AutomatiaDetachedWorld::LightmapAccumulatorState& state,
	const std::size_t rawVectorCount,
	const std::size_t smoothedVectorCount,
	std::string& error)
{
	if (!state.present || state.mapInstance.empty() || state.width == 0
		|| state.height == 0 || state.floorBindings.empty() || state.buffers.empty()
		|| rawVectorCount > std::numeric_limits<std::size_t>::max() / 32U
		|| smoothedVectorCount > std::numeric_limits<std::size_t>::max() / 32U
		|| rawVectorCount > std::numeric_limits<std::size_t>::max()
			- smoothedVectorCount)
	{
		error = "map lightmap accumulator state is incomplete or has invalid dimensions";
		return Json::object();
	}
	const std::size_t rawHexLength = rawVectorCount * 32U;
	const std::size_t smoothedHexLength = smoothedVectorCount * 32U;
	const std::size_t perViewHexLength = rawHexLength + smoothedHexLength;
	if (perViewHexLength < rawHexLength
		|| perViewHexLength > MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES
		/ (MAXPLAYERS + 1U)
		/ state.buffers.size())
	{
		error = "map lightmap accumulator payload exceeds its bounded checkpoint size";
		return Json::object();
	}
	std::size_t totalHexBytes = 0;
	Json floorBindings = Json::array();
	for (const auto& binding : state.floorBindings)
	{
		floorBindings.push_back({{"floor_id", binding.floorId},
			{"accumulator_floor_id", binding.accumulatorFloorId}});
	}
	Json buffers = Json::array();
	for (const auto& buffer : state.buffers)
	{
		if (buffer.views.size() != MAXPLAYERS + 1U)
		{
			error = "map lightmap accumulator buffer omits one or more player views";
			return Json::object();
		}
		Json views = Json::array();
		for (std::size_t index = 0; index < buffer.views.size(); ++index)
		{
			const auto& view = buffer.views[index];
			if (view.playerViewIndex != index
				|| view.rawComponents.size() != rawVectorCount * 4U
				|| view.smoothedComponents.size() != smoothedVectorCount * 4U
				|| totalHexBytes > MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES
					- perViewHexLength)
			{
				error = "map lightmap accumulator view identity, dimensions, or total size is invalid";
				return Json::object();
			}
			std::string raw = encodeLightmapComponents(view.rawComponents);
			std::string smoothed = encodeLightmapComponents(view.smoothedComponents);
			const std::uint64_t rawHash = lightmapComponentsFnv1a64(raw);
			const std::uint64_t smoothedHash = lightmapComponentsFnv1a64(smoothed);
			totalHexBytes += raw.size() + smoothed.size();
			views.push_back({{"index", index},
				{"raw_bits_hex", std::move(raw)},
				{"raw_fnv1a64", rawHash},
				{"smoothed_bits_hex", std::move(smoothed)},
				{"smoothed_fnv1a64", smoothedHash}});
		}
		buffers.push_back({{"floor_id", buffer.floorId},
			{"views", std::move(views)}});
	}
	if (totalHexBytes > MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES)
	{
		error = "map lightmap accumulator payload exceeds its bounded checkpoint size";
		return Json::object();
	}
	error.clear();
	return Json{{"format", LIGHTMAP_ACCUMULATOR_FORMAT},
		{"schema_version", 1}, {"map_instance", state.mapInstance},
		{"width", state.width}, {"height", state.height},
		{"raw_components_per_view", rawVectorCount * 4U},
		{"smoothed_components_per_view", smoothedVectorCount * 4U},
		{"floor_bindings", std::move(floorBindings)},
		{"buffers", std::move(buffers)}, {"total_hex_bytes", totalHexBytes}};
}

bool captureLightmapAccumulatorState(const map_t& ownerMap,
	const std::string& mapInstance,
	AutomatiaDetachedWorld::LightmapAccumulatorState& state,
	std::string& error)
{
	if (&ownerMap != &map || mapInstance.empty() || ownerMap.width == 0
		|| ownerMap.height == 0 || !ownerMap.playableFloors.floors.size())
	{
		error = "live map lightmap accumulators are not owned by the active map instance";
		return false;
	}
	const std::size_t rawVectorCount = lightmapSize3D(
		static_cast<int>(ownerMap.width), static_cast<int>(ownerMap.height));
	const std::size_t smoothedVectorCount = lightmapSmoothedSize3D(
		static_cast<int>(ownerMap.width), static_cast<int>(ownerMap.height));
	if (rawVectorCount > std::numeric_limits<std::size_t>::max() / 32U
		|| smoothedVectorCount > std::numeric_limits<std::size_t>::max() / 32U
		|| rawVectorCount > std::numeric_limits<std::size_t>::max()
			- smoothedVectorCount)
	{
		error = "live map lightmap accumulator dimensions overflow";
		return false;
	}
	state = {};
	state.present = true;
	state.mapInstance = mapInstance;
	state.width = ownerMap.width;
	state.height = ownerMap.height;
	std::vector<PlayableFloorId> storageFloors;
	for (const PlayableFloorData& floor : ownerMap.playableFloors.floors)
	{
		const PlayableFloorId accumulatorFloor =
			floor.id == DEFAULT_PLAYABLE_FLOOR
				|| ownerMap.playableFloorUsesAuthoredLayerStack(floor.id)
			? DEFAULT_PLAYABLE_FLOOR : floor.id;
		state.floorBindings.push_back({floor.id, accumulatorFloor});
		storageFloors.push_back(accumulatorFloor);
	}
	std::sort(state.floorBindings.begin(), state.floorBindings.end(),
		[](const auto& first, const auto& second) {
			return first.floorId < second.floorId;
		});
	std::sort(storageFloors.begin(), storageFloors.end());
	storageFloors.erase(std::unique(storageFloors.begin(), storageFloors.end()),
		storageFloors.end());
	if (storageFloors.empty()
		|| rawVectorCount + smoothedVectorCount
			> std::numeric_limits<std::size_t>::max() / 32U)
	{
		error = "live map lightmap accumulator dimensions overflow";
		return false;
	}
	const std::size_t perViewHexLength =
		(rawVectorCount + smoothedVectorCount) * 32U;
	if (perViewHexLength > MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES
		/ (MAXPLAYERS + 1U) / storageFloors.size())
	{
		error = "live map lightmap accumulator payload exceeds its bounded checkpoint size";
		return false;
	}
	state.buffers.reserve(storageFloors.size());
	for (const PlayableFloorId floorId : storageFloors)
	{
		AutomatiaDetachedWorld::LightmapAccumulatorBuffer buffer;
		buffer.floorId = floorId;
		buffer.views.reserve(MAXPLAYERS + 1U);
		for (int viewIndex = 0; viewIndex <= MAXPLAYERS; ++viewIndex)
		{
			// Use the production accessors so lazy explicit-floor buffers are
			// materialized and stale-size buffers are resized exactly as they are
			// when production Light fields are applied. A missing explicit-floor
			// allocation represents a fresh zero baseline, not absent state.
			const std::vector<vec4_t>& raw = lightmapForPlayableFloor(
				viewIndex, floorId, static_cast<int>(ownerMap.width),
				static_cast<int>(ownerMap.height));
			const std::vector<vec4_t>& smoothed = lightmapSmoothedForPlayableFloor(
				viewIndex, floorId, static_cast<int>(ownerMap.width),
				static_cast<int>(ownerMap.height));
			AutomatiaDetachedWorld::LightmapAccumulatorView view;
			view.playerViewIndex = static_cast<std::uint32_t>(viewIndex);
			if (!appendFiniteVectorComponents(raw, rawVectorCount,
				view.rawComponents, error)
				|| !appendFiniteVectorComponents(smoothed, smoothedVectorCount,
					view.smoothedComponents, error))
			{
				return false;
			}
			buffer.views.push_back(std::move(view));
		}
		state.buffers.push_back(std::move(buffer));
	}
	error.clear();
	return true;
}

bool captureMapGeometry(const map_t& source, Json& geometry,
    std::string& error)
{
    if (source.width == 0 || source.height == 0 || !source.tiles
        || source.width > MAX_MAP_TILE_VALUES
        || source.height > MAX_MAP_TILE_VALUES)
    {
        error = "live map geometry is absent or has invalid dimensions";
        return false;
    }
    const std::uint64_t tileCount64 = static_cast<std::uint64_t>(source.width)
        * source.height * MAPLAYERS;
    const std::uint64_t exclusionCount64 =
        static_cast<std::uint64_t>(source.width) * source.height;
    if (tileCount64 == 0 || tileCount64 > MAX_MAP_TILE_VALUES
        || exclusionCount64 > MAX_MAP_TILE_VALUES)
    {
        error = "live map geometry exceeds the bounded checkpoint limit";
        return false;
    }
    std::string name, author, filename;
    if (!boundedMapString(source.name, sizeof(source.name), name)
        || !boundedMapString(source.author, sizeof(source.author), author)
        || !boundedMapString(source.filename, sizeof(source.filename), filename))
    {
        error = "live map identity contains an unterminated fixed-size string";
        return false;
    }

    const std::size_t tileCount = static_cast<std::size_t>(tileCount64);
    Json tiles = Json::array();
    tiles.get_ref<Json::array_t&>().reserve(tileCount);
    for (std::size_t index = 0; index < tileCount; ++index)
    {
        tiles.push_back(source.tiles[index]);
    }
    Json flags = Json::array();
    for (const Sint32 flag : source.flags) flags.push_back(flag);

    std::vector<const PlayableFloorData*> orderedFloors;
    if (source.playableFloors.floors.empty()
        || source.playableFloors.floors.size() > MAX_PLAYABLE_FLOORS_PER_MAP)
    {
        error = "live map floor table is empty or exceeds its supported bound";
        return false;
    }
    orderedFloors.reserve(source.playableFloors.floors.size());
    for (const PlayableFloorData& floor : source.playableFloors.floors)
    {
        if (source.playableFloors.find(floor.id) != &floor)
        {
            error = "live map floor lookup table disagrees with owned floor records";
            return false;
        }
        orderedFloors.push_back(&floor);
    }
    std::sort(orderedFloors.begin(), orderedFloors.end(),
        [](const PlayableFloorData* lhs, const PlayableFloorData* rhs) {
            return lhs->id < rhs->id;
        });
    Json floors = Json::array();
    std::set<PlayableFloorId> floorIds;
    for (const PlayableFloorData* floor : orderedFloors)
    {
        if (!floor || floor->id < 0
            || floor->id >= static_cast<PlayableFloorId>(MAX_PLAYABLE_FLOORS_PER_MAP)
            || !floorIds.insert(floor->id).second)
        {
            error = "live map floor identity is invalid or duplicated";
            return false;
        }
        if ((floor->id == DEFAULT_PLAYABLE_FLOOR || floor->derivedFromMapLayers)
            && !floor->tiles.empty())
        {
            error = "default or layer-derived floor unexpectedly owns tile storage";
            return false;
        }
        if (floor->id != DEFAULT_PLAYABLE_FLOOR && !floor->derivedFromMapLayers
            && floor->tiles.size() != tileCount)
        {
            error = "explicit playable floor geometry is incomplete";
            return false;
        }
        Json floorTiles = Json::array();
        floorTiles.get_ref<Json::array_t&>().reserve(floor->tiles.size());
        for (const Sint32 tile : floor->tiles) floorTiles.push_back(tile);
        floors.push_back({{"id", floor->id},
            {"derived_from_map_layers", floor->derivedFromMapLayers},
            {"tiles", std::move(floorTiles)},
            {"tile_attributes", indexedAttributesJson(floor->tileAttributes)}});
    }
    if (floorIds.count(DEFAULT_PLAYABLE_FLOOR) == 0)
    {
        error = "live map floor table does not contain the default floor";
        return false;
    }
    if (source.tileAttributes.size() > MAX_MAP_TILE_ATTRIBUTES)
    {
        error = "live map tile-attribute table exceeds the bounded checkpoint limit";
        return false;
    }

    if (source.ambience.resource[sizeof(source.ambience.resource) - 1] != '\0'
        && !std::memchr(source.ambience.resource, '\0', sizeof(source.ambience.resource)))
    {
        error = "live map ambience resource is unterminated";
        return false;
    }
    if (source.liquidSfxPlayedTiles.size() > exclusionCount64)
    {
        error = "live map liquid-sound tile set exceeds the map bounds";
        return false;
    }
    std::vector<int> orderedLiquidSfxTiles(source.liquidSfxPlayedTiles.begin(),
        source.liquidSfxPlayedTiles.end());
    std::sort(orderedLiquidSfxTiles.begin(), orderedLiquidSfxTiles.end());
    for (const int coordinate : orderedLiquidSfxTiles)
    {
        if (coordinate < 0 || coordinate / 1000 >= static_cast<int>(source.height)
            || coordinate % 1000 >= static_cast<int>(source.width)
            || source.width > 1000)
        {
            error = "live map liquid-sound coordinate is outside supported map bounds";
            return false;
        }
    }
    Json liquidSfxTiles = Json::array();
    for (const int coordinate : orderedLiquidSfxTiles)
    {
        liquidSfxTiles.push_back(coordinate);
    }

    std::vector<std::uint8_t> roomGroupBytes;
    if (!serializeAuthoredRoomGroups(source.roomGroups, roomGroupBytes)
        || roomGroupBytes.size() > MAX_ROOM_GROUP_BYTES)
    {
        error = "live map authored room groups are invalid or exceed the bounded checkpoint limit";
        return false;
    }
    Json roomGroups = Json::array();
    roomGroups.get_ref<Json::array_t&>().reserve(roomGroupBytes.size());
    for (const std::uint8_t value : roomGroupBytes) roomGroups.push_back(value);
    std::string proceduralLevelset, proceduralCustomCategory;
    if (!boundedMapString(source.proceduralRoom.levelset,
            sizeof(source.proceduralRoom.levelset), proceduralLevelset)
        || !boundedMapString(source.proceduralRoom.customCategory,
            sizeof(source.proceduralRoom.customCategory), proceduralCustomCategory))
    {
        error = "live map procedural-room metadata contains an unterminated fixed-size string";
        return false;
    }

    geometry = {
        {"format", "barony-automatia-live-map-geometry"},
        {"schema_version", 3},
        {"scope", "map_tiles_flags_attributes_playable_floors_exclusions_environment_room_metadata"},
        {"complete_for_scope", true},
        {"omitted_map_state", {"map_runtime_context"}},
        {"width", source.width}, {"height", source.height},
        {"num_layers", source.numLayers}, {"skybox", source.skybox},
        {"name", name}, {"author", author}, {"filename", filename},
        {"flags", std::move(flags)}, {"tiles", std::move(tiles)},
        {"map_tile_attributes", indexedAttributesJson(source.tileAttributes)},
        {"playable_floors", std::move(floors)},
        {"ambience", {{"enabled", source.ambience.enabled},
            {"loop", source.ambience.loop}, {"volume", source.ambience.volume},
            {"fade_in_ms", source.ambience.fadeInMilliseconds},
            {"fade_out_ms", source.ambience.fadeOutMilliseconds},
            {"resource", source.ambience.resource}}},
        {"ambient_light", {{"enabled", source.ambientLight.enabled},
            {"red", source.ambientLight.red}, {"green", source.ambientLight.green},
            {"blue", source.ambientLight.blue}}},
        {"liquid_sfx_played_tiles", std::move(liquidSfxTiles)},
        {"room_groups", std::move(roomGroups)},
        {"procedural_room", {{"enabled", source.proceduralRoom.enabled},
            {"category", source.proceduralRoom.category},
            {"reserved", source.proceduralRoom.reserved},
            {"weight", source.proceduralRoom.weight},
            {"levelset", proceduralLevelset},
            {"custom_category", proceduralCustomCategory}}},
        {"trap_exclusions", exclusionBitmapJson(source.trapexcludelocations,
            static_cast<std::size_t>(exclusionCount64))},
        {"monster_exclusions", exclusionBitmapJson(source.monsterexcludelocations,
            static_cast<std::size_t>(exclusionCount64))},
        {"loot_exclusions", exclusionBitmapJson(source.lootexcludelocations,
            static_cast<std::size_t>(exclusionCount64))}
    };
    error.clear();
    return true;
}

bool validateIndexedAttributes(const Json& document, const std::size_t tileCount,
    std::string& error)
{
    if (!document.is_array() || document.size() > MAX_MAP_TILE_ATTRIBUTES)
    {
        error = "map tile-attribute projection is missing or unbounded";
        return false;
    }
    std::set<Sint32> indices;
    Sint32 previousIndex = -1;
    for (const Json& entry : document)
    {
        if (!entry.is_array() || entry.size() != 2
            || !entry[0].is_number_integer() || !entry[1].is_number_unsigned())
        {
            error = "map tile-attribute entry is malformed";
            return false;
        }
        const std::int64_t index = entry[0].get<std::int64_t>();
        const std::uint64_t mask = entry[1].get<std::uint64_t>();
        if (index < 0 || static_cast<std::uint64_t>(index) >= tileCount
            || mask > UINT32_MAX || index <= previousIndex
            || !indices.insert(static_cast<Sint32>(index)).second)
        {
            error = "map tile-attribute index or mask is invalid, duplicated, or noncanonical";
            return false;
        }
        previousIndex = static_cast<Sint32>(index);
    }
    return true;
}

bool validateExclusionBitmap(const Json& document, const std::size_t count,
    std::string& error)
{
    if (!document.is_object() || !document.contains("present")
        || !document["present"].is_boolean() || !document.contains("values")
        || !document["values"].is_array())
    {
        error = "map exclusion bitmap record is incomplete";
        return false;
    }
    const bool present = document["present"].get<bool>();
    if ((present && document["values"].size() != count)
        || (!present && !document["values"].empty()))
    {
        error = "map exclusion bitmap has inconsistent presence or length";
        return false;
    }
    for (const Json& value : document["values"])
    {
        if (!value.is_boolean())
        {
            error = "map exclusion bitmap contains a non-boolean value";
            return false;
        }
    }
    return true;
}

bool validateMapGeometry(const Json& geometry, std::string& error)
{
	const std::uint32_t geometrySchema = geometry.is_object()
		? geometry.value("schema_version", 0U) : 0U;
	const std::string expectedScope = geometrySchema == 4U
		? LIGHTMAP_ACCUMULATOR_MAP_GEOMETRY_SCOPE
		: "map_tiles_flags_attributes_playable_floors_exclusions_environment_room_metadata";
    if (!geometry.is_object()
        || geometry.value("format", std::string{}) != "barony-automatia-live-map-geometry"
        || (geometrySchema != 3U && geometrySchema != 4U)
        || geometry.value("scope", std::string{}) != expectedScope
        || geometry.value("complete_for_scope", false) != true
        || !geometry.contains("omitted_map_state")
        || !geometry["omitted_map_state"].is_array()
        || geometry["omitted_map_state"] != Json::array({"map_runtime_context"})
        || (geometrySchema == 4U
			&& !geometry.contains("lightmap_accumulators"))
		|| (geometrySchema == 3U
			&& geometry.contains("lightmap_accumulators"))
        || !geometry.contains("width") || !geometry["width"].is_number_unsigned()
        || !geometry.contains("height") || !geometry["height"].is_number_unsigned()
        || !geometry.contains("num_layers") || !geometry["num_layers"].is_number_unsigned()
        || !geometry.contains("skybox") || !geometry["skybox"].is_number_unsigned()
        || !geometry.contains("name") || !geometry["name"].is_string()
        || !geometry.contains("author") || !geometry["author"].is_string()
        || !geometry.contains("filename") || !geometry["filename"].is_string()
        || !geometry.contains("flags") || !geometry["flags"].is_array()
        || geometry["flags"].size() != 16
        || !geometry.contains("tiles") || !geometry["tiles"].is_array()
        || !geometry.contains("playable_floors")
        || !geometry["playable_floors"].is_array()
        || !geometry.contains("ambience") || !geometry["ambience"].is_object()
        || !geometry.contains("ambient_light") || !geometry["ambient_light"].is_object()
        || !geometry.contains("liquid_sfx_played_tiles")
        || !geometry["liquid_sfx_played_tiles"].is_array()
        || !geometry.contains("room_groups") || !geometry["room_groups"].is_array()
        || geometry["room_groups"].size() > MAX_ROOM_GROUP_BYTES
        || !geometry.contains("procedural_room")
        || !geometry["procedural_room"].is_object())
    {
        error = "live map geometry schema or required fields are invalid";
        return false;
    }
    const std::uint64_t width = geometry["width"].get<std::uint64_t>();
    const std::uint64_t height = geometry["height"].get<std::uint64_t>();
    const std::uint64_t layers = geometry["num_layers"].get<std::uint64_t>();
    const std::uint64_t skybox = geometry["skybox"].get<std::uint64_t>();
    const Json& ambience = geometry["ambience"];
    const Json& ambientLight = geometry["ambient_light"];
    const Json& liquidSfxTiles = geometry["liquid_sfx_played_tiles"];
    const Json& roomGroups = geometry["room_groups"];
    const Json& proceduralRoom = geometry["procedural_room"];
    if (!ambience.contains("enabled") || !ambience["enabled"].is_boolean()
        || !ambience.contains("loop") || !ambience["loop"].is_boolean()
        || !ambience.contains("volume") || !ambience["volume"].is_number_unsigned()
        || !ambience.contains("fade_in_ms") || !ambience["fade_in_ms"].is_number_unsigned()
        || !ambience.contains("fade_out_ms") || !ambience["fade_out_ms"].is_number_unsigned()
        || !ambience.contains("resource") || !ambience["resource"].is_string()
        || ambience["resource"].get_ref<const std::string&>().size() >= 256
        || !ambientLight.contains("enabled") || !ambientLight["enabled"].is_boolean()
        || !ambientLight.contains("red") || !ambientLight["red"].is_number_unsigned()
        || !ambientLight.contains("green") || !ambientLight["green"].is_number_unsigned()
        || !ambientLight.contains("blue") || !ambientLight["blue"].is_number_unsigned())
    {
        error = "live map environment metadata is incomplete or malformed";
        return false;
    }
    if (ambience["volume"].get<std::uint64_t>() > UINT8_MAX
        || ambience["fade_in_ms"].get<std::uint64_t>() > UINT16_MAX
        || ambience["fade_out_ms"].get<std::uint64_t>() > UINT16_MAX
        || ambientLight["red"].get<std::uint64_t>() > UINT8_MAX
        || ambientLight["green"].get<std::uint64_t>() > UINT8_MAX
        || ambientLight["blue"].get<std::uint64_t>() > UINT8_MAX)
    {
        error = "live map environment metadata value exceeds its engine field range";
        return false;
    }
    if (geometry["name"].get_ref<const std::string&>().size() >= 32
        || geometry["author"].get_ref<const std::string&>().size() >= 32
        || geometry["filename"].get_ref<const std::string&>().size() >= 256
        || width == 0 || height == 0 || layers == 0 || layers > MAPLAYERS
        || skybox > UINT32_MAX || width > MAX_MAP_TILE_VALUES
        || height > MAX_MAP_TILE_VALUES
        || width * height > MAX_MAP_TILE_VALUES
        || width * height * MAPLAYERS > MAX_MAP_TILE_VALUES
        || geometry["tiles"].size() != width * height * MAPLAYERS
        || geometry["playable_floors"].empty()
        || geometry["playable_floors"].size() > MAX_PLAYABLE_FLOORS_PER_MAP)
    {
        error = "live map geometry dimensions, layer count, or bounded tile count is invalid";
        return false;
    }
    if (!proceduralRoom.contains("enabled")
        || !proceduralRoom["enabled"].is_number_unsigned()
        || !proceduralRoom.contains("category")
        || !proceduralRoom["category"].is_number_unsigned()
        || !proceduralRoom.contains("reserved")
        || !proceduralRoom["reserved"].is_number_unsigned()
        || !proceduralRoom.contains("weight")
        || !proceduralRoom["weight"].is_number_unsigned()
        || !proceduralRoom.contains("levelset")
        || !proceduralRoom["levelset"].is_string()
        || !proceduralRoom.contains("custom_category")
        || !proceduralRoom["custom_category"].is_string()
        || proceduralRoom["levelset"].get_ref<const std::string&>().size()
            >= PROCEDURAL_ROOM_LEVELSET_BYTES
        || proceduralRoom["custom_category"].get_ref<const std::string&>().size()
            >= PROCEDURAL_ROOM_CUSTOM_CATEGORY_BYTES
        || proceduralRoom["enabled"].get<std::uint64_t>() > UINT8_MAX
        || proceduralRoom["category"].get<std::uint64_t>() > UINT8_MAX
        || proceduralRoom["reserved"].get<std::uint64_t>() > UINT16_MAX
        || proceduralRoom["weight"].get<std::uint64_t>() > UINT32_MAX)
    {
        error = "live map procedural-room metadata is incomplete or out of range";
        return false;
    }
    if (liquidSfxTiles.size() > width * height)
    {
        error = "live map liquid-sound tile set exceeds the bounded map dimensions";
        return false;
    }
    std::int64_t previousLiquidCoordinate = -1;
    for (const Json& value : liquidSfxTiles)
    {
        if (!value.is_number_integer())
        {
            error = "live map liquid-sound tile coordinate is malformed";
            return false;
        }
        const std::int64_t coordinate = value.get<std::int64_t>();
        if (coordinate < 0 || coordinate <= previousLiquidCoordinate
            || coordinate / 1000 >= static_cast<std::int64_t>(height)
            || coordinate % 1000 >= static_cast<std::int64_t>(width)
            || width > 1000)
        {
            error = "live map liquid-sound tile coordinate is duplicate or outside map bounds";
            return false;
        }
        previousLiquidCoordinate = coordinate;
    }
    for (const Json& flag : geometry["flags"])
    {
        if (!flag.is_number_integer())
        {
            error = "live map flag record is malformed";
            return false;
        }
        const auto value = flag.get<std::int64_t>();
        if (value < std::numeric_limits<Sint32>::min()
            || value > std::numeric_limits<Sint32>::max())
        {
            error = "live map flag is outside its runtime range";
            return false;
        }
    }
    std::vector<std::uint8_t> roomGroupBytes;
    roomGroupBytes.reserve(roomGroups.size());
    for (const Json& value : roomGroups)
    {
        if (!value.is_number_unsigned() || value.get<std::uint64_t>() > UINT8_MAX)
        {
            error = "authored room-group serialization contains an invalid byte";
            return false;
        }
        roomGroupBytes.push_back(value.get<std::uint8_t>());
    }
    AuthoredRoomGroupCollection decodedRoomGroups{};
    if (!deserializeAuthoredRoomGroups(roomGroupBytes.data(), roomGroupBytes.size(),
            static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
            static_cast<std::uint32_t>(layers), decodedRoomGroups))
    {
        error = "authored room-group serialization is malformed or outside map bounds";
        return false;
    }
    if (proceduralRoom["enabled"].get<std::uint64_t>() > 1
        || proceduralRoom["category"].get<std::uint64_t>()
            >= PROCEDURAL_ROOM_CATEGORY_MAX
        || proceduralRoom["reserved"].get<std::uint64_t>() != 0
        || proceduralRoom["weight"].get<std::uint64_t>()
            > PROCEDURAL_ROOM_MAX_WEIGHT)
    {
        error = "procedural-room metadata contains an unsupported runtime value";
        return false;
    }
    for (const Json& tile : geometry["tiles"])
    {
        if (!tile.is_number_integer())
        {
            error = "live map tile geometry contains a non-integer";
            return false;
        }
        const auto value = tile.get<std::int64_t>();
        if (value < std::numeric_limits<Sint32>::min()
            || value > std::numeric_limits<Sint32>::max())
        {
            error = "live map tile is outside its runtime range";
            return false;
        }
    }
    if (!geometry.contains("map_tile_attributes")
        || !validateIndexedAttributes(geometry["map_tile_attributes"],
            static_cast<std::size_t>(width * height * MAPLAYERS), error))
    {
        if (error.empty()) error = "live map tile attributes are missing";
        return false;
    }
    std::set<PlayableFloorId> floors;
    bool hasDefaultFloor = false;
    PlayableFloorId previousFloorId = -1;
    for (const Json& floor : geometry["playable_floors"])
    {
        if (!floor.is_object() || !floor.contains("id")
            || !floor["id"].is_number_integer()
            || !floor.contains("derived_from_map_layers")
            || !floor["derived_from_map_layers"].is_boolean()
            || !floor.contains("tiles") || !floor["tiles"].is_array()
            || !floor.contains("tile_attributes"))
        {
            error = "playable floor geometry record is incomplete";
            return false;
        }
        const auto rawId = floor["id"].get<std::int64_t>();
        if (rawId < 0 || rawId >= static_cast<std::int64_t>(MAX_PLAYABLE_FLOORS_PER_MAP)
            || rawId <= previousFloorId
            || !floors.insert(static_cast<PlayableFloorId>(rawId)).second)
        {
            error = "playable floor identity is invalid, duplicated, or noncanonical";
            return false;
        }
        previousFloorId = static_cast<PlayableFloorId>(rawId);
        const bool derived = floor["derived_from_map_layers"].get<bool>();
        const std::size_t expectedFloorTiles = rawId == DEFAULT_PLAYABLE_FLOOR || derived
            ? 0 : static_cast<std::size_t>(width * height * MAPLAYERS);
        if (floor["tiles"].size() != expectedFloorTiles)
        {
            error = "playable floor geometry is incomplete or unexpectedly populated";
            return false;
        }
        for (const Json& tile : floor["tiles"])
        {
            if (!tile.is_number_integer())
            {
                error = "playable floor tile is not an integer";
                return false;
            }
            const auto value = tile.get<std::int64_t>();
            if (value < std::numeric_limits<Sint32>::min()
                || value > std::numeric_limits<Sint32>::max())
            {
                error = "playable floor tile is outside its runtime range";
                return false;
            }
        }
        if (!validateIndexedAttributes(floor["tile_attributes"],
            static_cast<std::size_t>(width * height * MAPLAYERS), error))
        {
            return false;
        }
        if (rawId == DEFAULT_PLAYABLE_FLOOR) hasDefaultFloor = true;
    }
    if (!hasDefaultFloor)
    {
        error = "playable floor table omits the default floor";
        return false;
    }
    const std::size_t exclusionCount = static_cast<std::size_t>(width * height);
    for (const char* field : {"trap_exclusions", "monster_exclusions", "loot_exclusions"})
    {
        if (!geometry.contains(field)
            || !validateExclusionBitmap(geometry[field], exclusionCount, error))
        {
            if (error.empty()) error = std::string("map geometry omits ") + field;
            return false;
        }
    }
    error.clear();
    return true;
}

bool decodeLightmapComponents(const Json& encodedField,
	const Json& checksumField, const std::size_t expectedComponentCount,
	std::vector<std::uint32_t>* decoded, std::size_t& totalHexBytes,
	std::string& error)
{
	if (!encodedField.is_string() || !checksumField.is_number_unsigned()
		|| expectedComponentCount > std::numeric_limits<std::size_t>::max() / 8U)
	{
		error = "map lightmap accumulator component payload has an invalid type or size";
		return false;
	}
	const std::string& encoded = encodedField.get_ref<const std::string&>();
	const std::size_t expectedHexLength = expectedComponentCount * 8U;
	if (encoded.size() != expectedHexLength
		|| encoded.size() > MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES
			- totalHexBytes
		|| lightmapComponentsFnv1a64(encoded)
			!= checksumField.get<std::uint64_t>())
	{
		error = "map lightmap accumulator component length or checksum is invalid";
		return false;
	}
	if (decoded)
	{
		decoded->clear();
		decoded->reserve(expectedComponentCount);
	}
	const auto hexValue = [](const char value, std::uint32_t& nibble) {
		if (value >= '0' && value <= '9')
		{
			nibble = static_cast<std::uint32_t>(value - '0');
			return true;
		}
		if (value >= 'a' && value <= 'f')
		{
			nibble = static_cast<std::uint32_t>(value - 'a' + 10);
			return true;
		}
		return false;
	};
	for (std::size_t index = 0; index < encoded.size(); index += 8U)
	{
		std::uint32_t bits = 0;
		for (std::size_t nibbleIndex = 0; nibbleIndex < 8U; ++nibbleIndex)
		{
			std::uint32_t nibble = 0;
			if (!hexValue(encoded[index + nibbleIndex], nibble))
			{
				error = "map lightmap accumulator component payload is not canonical lowercase hexadecimal";
				return false;
			}
			bits = (bits << 4U) | nibble;
		}
		float component = 0.f;
		std::memcpy(&component, &bits, sizeof(component));
		if (!std::isfinite(component))
		{
			error = "map lightmap accumulator contains a non-finite component";
			return false;
		}
		if (decoded)
		{
			decoded->push_back(bits);
		}
	}
	totalHexBytes += encoded.size();
	return true;
}

bool parseLightmapAccumulatorState(const Json& geometry,
	const std::string& expectedMapInstance,
	AutomatiaDetachedWorld::LightmapAccumulatorState* decodedState,
	std::string& error)
{
	try
	{
		const Json& encoded = geometry.at("lightmap_accumulators");
		const std::uint32_t width = geometry.at("width").get<std::uint32_t>();
		const std::uint32_t height = geometry.at("height").get<std::uint32_t>();
		if (!encoded.is_object() || encoded.size() != 10U
			|| encoded.value("format", std::string{}) != LIGHTMAP_ACCUMULATOR_FORMAT
			|| encoded.value("schema_version", 0U) != 1U
			|| encoded.value("map_instance", std::string{}) != expectedMapInstance
			|| expectedMapInstance.empty()
			|| !encoded.contains("width") || !encoded["width"].is_number_unsigned()
			|| encoded["width"].get<std::uint64_t>() != width
			|| !encoded.contains("height") || !encoded["height"].is_number_unsigned()
			|| encoded["height"].get<std::uint64_t>() != height
			|| !encoded.contains("raw_components_per_view")
			|| !encoded["raw_components_per_view"].is_number_unsigned()
			|| !encoded.contains("smoothed_components_per_view")
			|| !encoded["smoothed_components_per_view"].is_number_unsigned()
			|| !encoded.contains("floor_bindings")
			|| !encoded["floor_bindings"].is_array()
			|| !encoded.contains("buffers") || !encoded["buffers"].is_array()
			|| !encoded.contains("total_hex_bytes")
			|| !encoded["total_hex_bytes"].is_number_unsigned()
			|| encoded["total_hex_bytes"].get<std::uint64_t>()
				> MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES)
		{
			error = "map lightmap accumulator schema, map identity, or dimensions are invalid";
			return false;
		}
		const std::size_t rawVectorCount = lightmapSize3D(
			static_cast<int>(width), static_cast<int>(height));
		const std::size_t smoothedVectorCount = lightmapSmoothedSize3D(
			static_cast<int>(width), static_cast<int>(height));
		if (rawVectorCount > std::numeric_limits<std::size_t>::max() / 4U
			|| smoothedVectorCount > std::numeric_limits<std::size_t>::max() / 4U
			|| encoded["raw_components_per_view"].get<std::uint64_t>()
				!= rawVectorCount * 4U
			|| encoded["smoothed_components_per_view"].get<std::uint64_t>()
				!= smoothedVectorCount * 4U)
		{
			error = "map lightmap accumulator component dimensions disagree with map geometry";
			return false;
		}

		std::map<PlayableFloorId, PlayableFloorId> expectedBindings;
		std::set<PlayableFloorId> expectedBuffers;
		for (const Json& floor : geometry.at("playable_floors"))
		{
			const PlayableFloorId floorId = floor.at("id").get<PlayableFloorId>();
			const PlayableFloorId accumulatorFloor =
				floorId == DEFAULT_PLAYABLE_FLOOR
					|| floor.at("derived_from_map_layers").get<bool>()
				? DEFAULT_PLAYABLE_FLOOR : floorId;
			if (!expectedBindings.emplace(floorId, accumulatorFloor).second)
			{
				error = "map lightmap accumulator floor association is duplicated";
				return false;
			}
			expectedBuffers.insert(accumulatorFloor);
		}
		const Json& bindings = encoded["floor_bindings"];
		if (bindings.size() != expectedBindings.size())
		{
			error = "map lightmap accumulator omits or adds a playable-floor association";
			return false;
		}
		auto expectedBinding = expectedBindings.begin();
		for (const Json& binding : bindings)
		{
			if (!binding.is_object() || binding.size() != 2U
				|| !binding.contains("floor_id")
				|| !binding["floor_id"].is_number_integer()
				|| !binding.contains("accumulator_floor_id")
				|| !binding["accumulator_floor_id"].is_number_integer()
				|| expectedBinding == expectedBindings.end()
				|| binding["floor_id"].get<PlayableFloorId>()
					!= expectedBinding->first
				|| binding["accumulator_floor_id"].get<PlayableFloorId>()
					!= expectedBinding->second)
			{
				error = "map lightmap accumulator playable-floor association is invalid";
				return false;
			}
			++expectedBinding;
		}

		const Json& buffers = encoded["buffers"];
		if (buffers.size() != expectedBuffers.size())
		{
			error = "map lightmap accumulator buffer set is incomplete or contains an unowned floor";
			return false;
		}
		AutomatiaDetachedWorld::LightmapAccumulatorState staged;
		staged.present = true;
		staged.mapInstance = expectedMapInstance;
		staged.width = width;
		staged.height = height;
		staged.floorBindings.reserve(expectedBindings.size());
		for (const auto& binding : expectedBindings)
		{
			staged.floorBindings.push_back({binding.first, binding.second});
		}
		staged.buffers.reserve(expectedBuffers.size());
		auto expectedBuffer = expectedBuffers.begin();
		std::size_t totalHexBytes = 0;
		for (const Json& buffer : buffers)
		{
			if (!buffer.is_object() || buffer.size() != 2U
				|| !buffer.contains("floor_id")
				|| !buffer["floor_id"].is_number_integer()
				|| !buffer.contains("views") || !buffer["views"].is_array()
				|| buffer["views"].size() != MAXPLAYERS + 1U
				|| expectedBuffer == expectedBuffers.end()
				|| buffer["floor_id"].get<PlayableFloorId>() != *expectedBuffer)
			{
				error = "map lightmap accumulator buffer ownership or view count is invalid";
				return false;
			}
			AutomatiaDetachedWorld::LightmapAccumulatorBuffer stagedBuffer;
			stagedBuffer.floorId = *expectedBuffer;
			stagedBuffer.views.reserve(MAXPLAYERS + 1U);
			for (std::size_t viewIndex = 0; viewIndex <= MAXPLAYERS; ++viewIndex)
			{
				const Json& view = buffer["views"][viewIndex];
				if (!view.is_object() || view.size() != 5U
					|| !view.contains("index") || !view["index"].is_number_unsigned()
					|| view["index"].get<std::uint64_t>() != viewIndex
					|| !view.contains("raw_bits_hex")
					|| !view.contains("raw_fnv1a64")
					|| !view.contains("smoothed_bits_hex")
					|| !view.contains("smoothed_fnv1a64"))
				{
					error = "map lightmap accumulator player-view identity or component record is invalid";
					return false;
				}
				AutomatiaDetachedWorld::LightmapAccumulatorView stagedView;
				stagedView.playerViewIndex = static_cast<std::uint32_t>(viewIndex);
				if (!decodeLightmapComponents(view["raw_bits_hex"],
					view["raw_fnv1a64"], rawVectorCount * 4U,
					decodedState ? &stagedView.rawComponents : nullptr,
					totalHexBytes, error)
					|| !decodeLightmapComponents(view["smoothed_bits_hex"],
						view["smoothed_fnv1a64"], smoothedVectorCount * 4U,
						decodedState ? &stagedView.smoothedComponents : nullptr,
						totalHexBytes, error))
				{
					return false;
				}
				if (decodedState)
				{
					stagedBuffer.views.push_back(std::move(stagedView));
				}
			}
			if (decodedState)
			{
				staged.buffers.push_back(std::move(stagedBuffer));
			}
			++expectedBuffer;
		}
		if (totalHexBytes != encoded["total_hex_bytes"].get<std::uint64_t>()
			|| totalHexBytes > MAX_LIGHTMAP_ACCUMULATOR_HEX_BYTES)
		{
			error = "map lightmap accumulator total encoded size is inconsistent";
			return false;
		}
		if (decodedState)
		{
			*decodedState = std::move(staged);
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "map lightmap accumulator validation failed: "
			+ std::string(exception.what());
		return false;
	}
}

bool validFloor(const map_t& ownerMap, const PlayableFloorId floor)
{
    return floor == DEFAULT_PLAYABLE_FLOOR
        || ownerMap.playableFloors.find(floor) != nullptr;
}

std::uint32_t* entityAllocator(map_t& ownerMap)
{
    if (ownerMap.entities)
    {
        if (auto* context = AutomatiaDetachedWorld::registrationContextFor(
            ownerMap.entities))
        {
            return context->nextEntityUid;
        }
    }
    if (&ownerMap == &map)
    {
        return &entity_uids;
    }
#ifndef EDITOR
    if (MapInstance* instance = worldState.instanceFor(ownerMap))
    {
        return &instance->nextEntityUid;
    }
#endif
    return nullptr;
}

std::uint32_t* itemAllocator(map_t& ownerMap, list_t& inventory)
{
    if (ownerMap.entities)
    {
        if (auto* context = AutomatiaDetachedWorld::registrationContextFor(
            ownerMap.entities))
        {
            return context->nextItemUid;
        }
    }
    (void)inventory;
    return &itemuids;
}

bool isSupportedSharedSentinelEntity(const Entity& entity)
{
    constexpr Uint32 sharedSentinelUid = static_cast<Uint32>(-3);
    if (entity.getUID() != sharedSentinelUid || entity.persistentID != 0
        || entity.parent == 0 || entity.myTileListNode != nullptr
        || entity.myCreatureListNode != nullptr
        || entity.myWorldUIListNode != nullptr || entity.light != nullptr
        || entity.entity_sound != nullptr || entity.entity_rng != nullptr
        || entity.children.first != nullptr || entity.children.last != nullptr
        || entity.children.size != 0)
    {
        return false;
    }
    if (entity.behavior == &actFlame)
    {
        return entity.sprite == SPRITE_FLAME;
    }
    if (entity.behavior == &actMagicRangefinder)
    {
        return entity.sprite == -1 && entity.skill[2] >= 0
            && entity.skill[2] < MAXPLAYERS && entity.skill[12] >= 1
            && entity.skill[12] <= 4 && entity.flags[NOUPDATE]
            && entity.flags[INVISIBLE] && entity.flags[PASSABLE];
    }
    return false;
}

bool nodeIsRegisteredEntity(
    const map_t& ownerMap,
    const node_t* node,
    const Entity* entity)
{
    if (!node || !entity || node->list != ownerMap.entities
        || node->element != entity || entity->mynode != node)
    {
        return false;
    }
    const auto found = ownerMap.entities_map.find(
        static_cast<Sint32>(entity->getUID()));
    if (entity->getUID() != static_cast<Uint32>(-3))
    {
        return found != ownerMap.entities_map.end() && found->second == node;
    }
    if (!isSupportedSharedSentinelEntity(*entity)
        || found == ownerMap.entities_map.end() || !found->second
        || found->second->list != ownerMap.entities
        || !found->second->element)
    {
        return false;
    }
    const Entity* const representative =
        static_cast<const Entity*>(found->second->element);
    if (representative->mynode != found->second
        || !isSupportedSharedSentinelEntity(*representative))
    {
        return false;
    }
    for (const node_t* candidate = ownerMap.entities->first; candidate;
        candidate = candidate->next)
    {
        if (candidate == node) return true;
    }
    return false;
}

bool nodeBelongsToList(const list_t* list, const node_t* sought)
{
    if (!list || !sought)
    {
        return false;
    }
    for (const node_t* node = list->first; node; node = node->next)
    {
        if (node == sought)
        {
            return true;
        }
    }
    return false;
}

void emptyRelationshipDeconstructor(void*) {}

void destroyRestoredItem(void* raw)
{
    if (!raw)
    {
        return;
    }
    static_cast<Item*>(raw)->~Item();
    std::free(raw);
}

Item* allocateRuntimeItem(
    list_t& inventory,
    const Json& record,
    AutomatiaDetachedWorld::EntityRegistrationContext* context)
{
    if (context && context->failAt && context->failAt(context->failureContext,
        AutomatiaDetachedConstructionFailurePoint::ItemAllocation))
    {
        return nullptr;
    }
    void* storage = std::malloc(sizeof(Item));
    if (!storage)
    {
        return nullptr;
    }
    Item* item = new (storage) Item{};
    if (context && context->failAt && context->failAt(context->failureContext,
        AutomatiaDetachedConstructionFailurePoint::ItemListInsertion))
    {
        item->~Item();
        std::free(storage);
        return nullptr;
    }
    node_t* node = list_AddNodeLast(&inventory);
    if (!node)
    {
        item->~Item();
        std::free(storage);
        return nullptr;
    }
    node->element = item;
    node->deconstructor = &destroyRestoredItem;
    node->size = sizeof(Item);
    item->node = node;
    item->uid = record.at("uid").get<Uint32>();
    item->type = static_cast<ItemType>(record.at("type").get<int>());
    item->status = static_cast<Status>(record.at("status").get<int>());
    item->beatitude = record.at("beatitude").get<Sint16>();
    item->count = record.at("count").get<Sint16>();
    item->appearance = record.at("appearance").get<Uint32>();
    item->identified = record.at("identified").get<bool>();
    item->x = record.at("x").get<Sint32>();
    item->y = record.at("y").get<Sint32>();
    item->ownerUid = record.at("owner_uid").get<Uint32>();
    item->interactNPCUid = record.at("interact_npc_uid").get<Uint32>();
    item->forcedPickupByPlayer = record.at("forced_pickup").get<bool>();
    item->isDroppable = record.at("droppable").get<bool>();
    item->playerSoldItemToShop = record.at("sold_to_shop").get<bool>();
    item->itemHiddenFromShop = record.at("hidden_from_shop").get<bool>();
    item->notifyIcon = record.at("notify_icon").get<bool>();
    item->spellNotifyIcon = record.at("spell_notify_icon").get<bool>();
    item->itemRequireTradingSkillInShop =
        record.at("trading_skill_requirement").get<Uint8>();
    item->itemSpecialShopConsumable =
        record.at("special_shop_consumable").get<bool>();
    return item;
}

void rollbackGraph(
    map_t& ownerMap,
    list_t& entities,
    list_t& inventory,
    const std::uint32_t oldEntityAllocator,
    const std::uint32_t oldItemAllocator)
{
    // Relationship nodes are non-owning. Remove them before retiring entities.
    if (ownerMap.worldUI)
    {
        while (ownerMap.worldUI->first)
        {
            node_t* const node = ownerMap.worldUI->first;
            Entity* const entity = static_cast<Entity*>(node->element);
            if (entity && entity->mynode == node)
            {
                // A primary world-UI Entity node owns the Entity, but this
                // isolated rollback owns its whole graph. Detaching first keeps
                // Entity::~Entity from adding a tombstone to the live global
                // deferred-delete queue.
                entity->mynode = nullptr;
            }
            if (entity && entity->myWorldUIListNode == node)
            {
                entity->myWorldUIListNode = nullptr;
            }
            list_RemoveNode(node);
        }
    }
    for (node_t* node = entities.first; node; node = node->next)
    {
        Entity* entity = static_cast<Entity*>(node->element);
        if (entity)
        {
            list_FreeAll(&entity->children);
        }
    }
    while (entities.first)
    {
        node_t* node = entities.first;
        Entity* entity = static_cast<Entity*>(node->element);
        if (entity)
        {
            // This rollback context owns the whole isolated graph. Detach the
            // entity's primary node before destruction so failed construction
            // cannot leave a tombstone in the global deferred-delete queue.
            entity->mynode = nullptr;
        }
        list_RemoveNode(node);
    }
    list_FreeAll(&inventory);
    ownerMap.entities_map.clear();
    if (std::uint32_t* allocator = entityAllocator(ownerMap))
    {
        *allocator = oldEntityAllocator;
    }
    if (std::uint32_t* allocator = itemAllocator(ownerMap, inventory))
    {
        *allocator = oldItemAllocator;
    }
}

bool torchWallMatchesPayload(const Json& record, const Json& geometry)
{
    if (record.at("playable_floor").get<std::int64_t>()
            != DEFAULT_PLAYABLE_FLOOR
        || record.at("authored_map_layer").get<std::int64_t>() != 0)
    {
        return false;
    }
    const std::uint64_t width = geometry.at("width").get<std::uint64_t>();
    const std::uint64_t height = geometry.at("height").get<std::uint64_t>();
    const Json& position = record.at("position");
    const Json& rotation = record.at("rotation");
    const double wallX = position[0].get<double>()
        - std::cos(rotation[0].get<double>()) * 8.0;
    const double wallY = position[1].get<double>()
        - std::sin(rotation[0].get<double>()) * 8.0;
    if (!std::isfinite(wallX) || !std::isfinite(wallY)
        || wallX < std::numeric_limits<int>::min()
        || wallX > std::numeric_limits<int>::max()
        || wallY < std::numeric_limits<int>::min()
        || wallY > std::numeric_limits<int>::max())
    {
        return false;
    }
    const int checkX = static_cast<int>(wallX) >> 4;
    const int checkY = static_cast<int>(wallY) >> 4;
    if (checkX < 0 || checkY < 0
        || static_cast<std::uint64_t>(checkX) >= width
        || static_cast<std::uint64_t>(checkY) >= height)
    {
        return false;
    }
    const std::uint64_t tileIndex = static_cast<std::uint64_t>(OBSTACLELAYER)
        + static_cast<std::uint64_t>(checkY) * MAPLAYERS
        + static_cast<std::uint64_t>(checkX) * MAPLAYERS * height;
    const Json& tiles = geometry.at("tiles");
    return tileIndex < tiles.size() && tiles[tileIndex].is_number_integer()
        && tiles[tileIndex].get<std::int64_t>() != 0;
}

bool validateSoundSourcePowerableTopology(const Json& entityRecords,
    const std::uint32_t mapWidth, const std::uint32_t mapHeight,
    std::string& error)
{
    const bool hasSoundSourceIdentity = std::any_of(entityRecords.begin(),
        entityRecords.end(), [](const Json& record) {
            const std::string behavior = record.is_object()
                ? record.value("behavior", std::string{}) : std::string{};
            return behavior == "sound_source_off_first_tick"
                || behavior == "sound_source_off_idle";
        });
    if (!hasSoundSourceIdentity)
    {
        return true;
    }

    std::vector<PowerableLocation> powerables;
    std::unordered_map<std::uint32_t, std::size_t> powerableIndexByUid;
    for (const Json& record : entityRecords)
    {
        if (record["skills"][28].get<std::int64_t>() == 0)
        {
            continue;
        }
        const std::uint64_t rawUid = record["runtime_uid"].get<std::uint64_t>();
        const std::int64_t persistentId = record["persistent_id"].get<std::int64_t>();
        const std::int64_t rawFloor = record["playable_floor"].get<std::int64_t>();
        const Json& position = record["position"];
        const double x = position[0].get<double>();
        const double y = position[1].get<double>();
        if (rawUid == 0 || rawUid > UINT32_MAX || persistentId < 0
            || rawFloor < std::numeric_limits<PlayableFloorId>::min()
            || rawFloor > std::numeric_limits<PlayableFloorId>::max()
            || !std::isfinite(x) || !std::isfinite(y)
            || x < 0.0 || y < 0.0
            || x > static_cast<double>(std::numeric_limits<int>::max())
            || y > static_cast<double>(std::numeric_limits<int>::max()))
        {
            error = "SoundSource first-tick topology contains an invalid powerable Entity";
            return false;
        }
        const int tileX = static_cast<int>(x / 16.0);
        const int tileY = static_cast<int>(y / 16.0);
        if (tileX != (static_cast<int>(x) >> 4)
            || tileY != (static_cast<int>(y) >> 4)
            || tileX < 0 || tileY < 0 || tileX > 255 || tileY > 255
            || static_cast<std::uint32_t>(tileX) >= mapWidth
            || static_cast<std::uint32_t>(tileY) >= mapHeight)
        {
            error = "SoundSource first-tick topology has invalid production tile-index membership";
            return false;
        }
        const auto uid = static_cast<std::uint32_t>(rawUid);
        const std::size_t index = powerables.size();
        if (!powerableIndexByUid.emplace(uid, index).second)
        {
            error = "SoundSource first-tick topology contains duplicate powerable UIDs";
            return false;
        }
        powerables.push_back({uid, static_cast<PlayableFloorId>(rawFloor), tileX,
            tileY, static_cast<Sint32>(record["sprite"].get<std::int64_t>()),
            static_cast<Sint32>(record["skills"][28].get<std::int64_t>()),
            record.value("behavior", std::string{}) == "circuit"});
    }

    for (const Json& record : entityRecords)
    {
        const std::string behavior = record.value("behavior", std::string{});
        if (behavior != "sound_source_off_first_tick"
            && behavior != "sound_source_off_idle")
        {
            continue;
        }
        const auto uid = static_cast<std::uint32_t>(
            record["runtime_uid"].get<std::uint64_t>());
        const auto source = powerableIndexByUid.find(uid);
        if (source == powerableIndexByUid.end())
        {
            error = "SoundSource first-tick identity is missing its powerable topology node";
            return false;
        }
        std::vector<std::size_t> connectedPath;
        if (!hasSafeSoundSourceOffCircuitComponent(
            powerables, source->second, connectedPath))
        {
            const PowerableLocation& sourcePowerable = powerables[source->second];
            error = "SoundSource first-tick identity is connected to another powerable Entity (source runtime UID "
                + std::to_string(sourcePowerable.uid) + "); shortest conservative topology path: "
                + describePowerablePath(powerables, connectedPath);
            return false;
        }
    }
    return true;
}

bool captureEntityRuntimeLight(const Entity& entity, const map_t& ownerMap,
	const std::string& behaviorIdentity, Json& encoded, std::string& error)
{
	encoded = nullptr;
	if (!entity.light)
	{
		return true;
	}
	const light_t* const light = entity.light;
	if (&ownerMap != &map || !light->node
		|| light->node->list != &light_l
		|| light->node->element != light
		|| light->node->deconstructor != &lightDeconstructor
		|| light->node->size != sizeof(light_t)
		|| !nodeBelongsToList(&light_l, light->node)
		|| light->radius <= 0 || light->radius > 128
		|| light->x < 0 || light->y < 0
		|| light->x >= static_cast<Sint32>(ownerMap.width)
		|| light->y >= static_cast<Sint32>(ownerMap.height)
		|| light->layer < 0 || light->layer >= MAPLAYERS
		|| !ownerMap.playableFloors.hasFloor(light->playableFloor)
		|| light->index < 0 || light->index > MAXPLAYERS
		|| light->contributionLayerCount <= 0
		|| light->contributionLayerCount > MAPLAYERS
		|| light->contributionLayers[0] != light->layer
		|| runtimeLightFieldFingerprint(*light) == 0)
	{
		error = "Entity runtime Light field is not uniquely owned by the active map or exceeds its supported bounds (runtime UID "
			+ std::to_string(entity.getUID()) + ")";
		return false;
	}
	const std::size_t diameter = static_cast<std::size_t>(light->radius) * 2U + 1U;
	const std::size_t tilesPerLayer = diameter * diameter;
	const std::size_t fieldTileCount = tilesPerLayer
		* static_cast<std::size_t>(light->contributionLayerCount);
	if (fieldTileCount > MAX_RUNTIME_LIGHT_FIELD_TILES)
	{
		error = "Entity runtime Light contribution field exceeds its bounded snapshot payload limit (runtime UID "
			+ std::to_string(entity.getUID()) + ")";
		return false;
	}
	Json contributionLayers = Json::array();
	Json fieldTiles = Json::array();
	std::unordered_set<Sint32> uniqueLayers;
	for (int index = 0; index < light->contributionLayerCount; ++index)
	{
		const Sint32 layer = light->contributionLayers[index];
		if (layer < 0 || layer >= MAPLAYERS || !uniqueLayers.insert(layer).second)
		{
			error = "Entity runtime Light field has invalid contribution-layer ownership";
			return false;
		}
		contributionLayers.push_back(layer);
		Json layerTiles = Json::array();
		for (std::size_t tileIndex = 0; tileIndex < tilesPerLayer; ++tileIndex)
		{
			const vec4_t& tile = light->tiles[
				static_cast<std::size_t>(index) * tilesPerLayer + tileIndex];
			const float components[4] = {tile.x, tile.y, tile.z, tile.w};
			Json encodedComponents = Json::array();
			for (const float component : components)
			{
				if (!std::isfinite(component))
				{
					error = "Entity runtime Light contribution field contains a non-finite value";
					return false;
				}
				std::uint32_t bits = 0;
				static_assert(sizeof(bits) == sizeof(component),
					"Light contribution snapshots require 32-bit float values");
				std::memcpy(&bits, &component, sizeof(bits));
				encodedComponents.push_back(bits);
			}
			layerTiles.push_back(std::move(encodedComponents));
		}
		fieldTiles.push_back(std::move(layerTiles));
	}
	Json definition = nullptr;
	Json color = Json::array();
	float falloff = 0.f;
	bool shadows = false;
	std::string kind;
	const auto sourceTag = static_cast<LightSourceTag>(light->sourceTag);
	if (entity.behavior == &actLightSource
		&& sourceTag == LIGHT_SOURCE_UNKNOWN)
	{
		const Sint32 lightState = entity.skill[8];
		if ((lightState != 1 && lightState != 2)
			|| entity.lightSourceBrightness < 0
			|| entity.lightSourceBrightness > 255
			// A powered or network-toggled light can emit skill updates and depends
			// on circuit state that is not part of this capsule contract. Restore only
			// the stable always-on callback mode, while retaining its captured flicker
			// phase and RNG state.
			|| entity.lightSourceAlwaysOn != 1
			|| entity.lightSourceInvertPower != 0
			|| entity.skill[10] != 1
			|| light->index != 0
			|| light->x != static_cast<Sint32>(entity.x / 16)
			|| light->y != static_cast<Sint32>(entity.y / 16)
			|| light->radius != entity.lightSourceRadius
			|| light->layer != entity.structuralLightmapLayer()
			|| light->playableFloor != entity.playableFloor)
		{
			error = "actLightSource runtime Light field disagrees with its captured owner skills or map binding";
			return false;
		}
		const Sint32 brightness = lightState == 2
			? std::max(entity.lightSourceBrightness - 16, 0)
			: entity.lightSourceBrightness;
		const Uint32 rgb = static_cast<Uint32>(entity.lightSourceRGB);
		const float intensity = static_cast<float>(brightness) / 255.f;
		const float red = (intensity / 255.f)
			* static_cast<float>(rgb & 0xffU);
		const float green = (intensity / 255.f)
			* static_cast<float>((rgb >> 8) & 0xffU);
		const float blue = (intensity / 255.f)
			* static_cast<float>((rgb >> 16) & 0xffU);
		color = Json{red, green, blue, 0.f};
		falloff = 0.5f;
		shadows = true;
		kind = "entity_light_source";
	}
	else
	{
		const char* const sourceName = lightSourceNameForTag(sourceTag);
		const auto found = sourceName ? lightDefs.find(sourceName) : lightDefs.end();
		if (!sourceName || found == lightDefs.end()
			|| lightSourceTagForName(sourceName) != sourceTag
			|| entity.behavior == &actLightSource)
		{
			error = "Entity runtime Light field has no supported authored source identity (runtime UID "
				+ std::to_string(entity.getUID()) + ", behavior " + behaviorIdentity
				+ ", sprite " + std::to_string(entity.sprite)
				+ ", source tag " + std::to_string(light->sourceTag)
				+ ", age " + std::to_string(entity.ticks)
				+ ", position " + std::to_string(entity.x) + "/"
				+ std::to_string(entity.y) + ", skill0 "
				+ std::to_string(entity.skill[0]) + ")";
			return false;
		}
		const LightDef& def = found->second;
		if (!std::isfinite(def.r) || !std::isfinite(def.g)
			|| !std::isfinite(def.b) || !std::isfinite(def.a)
			|| !std::isfinite(def.falloff_exp) || def.falloff_exp <= 0.f)
		{
			error = "Entity runtime Light source definition is non-finite or invalid";
			return false;
		}
		if (entity.behavior == &actAssistShrine
			&& (sourceTag != LIGHT_SOURCE_ASSIST_SHRINE
				|| light->index != 0
				|| light->x != static_cast<Sint32>(entity.x / 16)
				|| light->y != static_cast<Sint32>(entity.y / 16)
				|| light->radius != std::max<Sint32>(def.radius, 1)
				|| light->layer != entity.structuralLightmapLayer()
				|| light->playableFloor != entity.playableFloor))
		{
			error = "Assist Shrine runtime Light disagrees with its exact unassisted callback source or map binding";
			return false;
		}
		if (behaviorIdentity == "torch_active")
		{
			const LightSourceTag expectedTorchTag = entity.skill[0] == 2
				? LIGHT_SOURCE_WALL_TORCH_FLICKER : LIGHT_SOURCE_WALL_TORCH;
			if (entity.behavior != &actTorch || !flickerLights
				|| (entity.skill[0] != 1 && entity.skill[0] != 2)
				|| sourceTag != expectedTorchTag || light->index != 0
				|| light->x != static_cast<Sint32>(entity.x / 16)
				|| light->y != static_cast<Sint32>(entity.y / 16)
				|| light->radius != std::max<Sint32>(def.radius, 1)
				|| light->layer != entity.structuralLightmapLayer()
				|| light->playableFloor != entity.playableFloor)
			{
				error = "active Torch runtime Light disagrees with its exact callback phase or map binding";
				return false;
			}
		}
		color = Json{def.r, def.g, def.b, def.a};
		falloff = def.falloff_exp;
		shadows = def.shadows;
		definition = Json{{"name", sourceName}, {"radius", def.radius},
			{"r", def.r}, {"g", def.g}, {"b", def.b}, {"a", def.a},
			{"falloff_exp", def.falloff_exp}, {"shadows", def.shadows}};
		kind = "authored_definition";
	}
	const bool callbackUsesFlickerLights = kind == "entity_light_source"
		|| behaviorIdentity == "torch_active";
	encoded = Json{{"owner_uid", entity.getUID()}, {"kind", kind},
		{"source_tag", static_cast<Uint8>(sourceTag)},
		{"x", light->x}, {"y", light->y}, {"radius", light->radius},
		{"layer", light->layer}, {"playable_floor", light->playableFloor},
		{"index", light->index}, {"contribution_layers", contributionLayers},
		{"color", color}, {"falloff_exp", falloff}, {"shadows", shadows},
		{"callback_flicker_lights", callbackUsesFlickerLights
			? Json(flickerLights) : Json(nullptr)},
		{"definition", definition},
		{"field_fingerprint", runtimeLightFieldFingerprint(*light)},
		{"field_tiles", std::move(fieldTiles)},
		{"field_layout", "layer-major; local x-major then y; RGBA IEEE-754 float bits"}};
	error.clear();
	return true;
}

bool validateEntityRuntimeLight(const Json& record, const Json& light,
	const bool requireFieldPayload, const bool requireLightListOrder,
	std::string& error)
{
	if (light.is_null())
	{
		const std::string behavior = record.value("behavior", std::string{});
		if (behavior == "magic_light_ball_flicker_on"
			|| behavior == "magic_light_ball_flicker_off")
		{
			error = "actMagiclightBall callback state is missing its owned production Light";
			return false;
		}
		return true;
	}
	if (!light.is_object() || !light.contains("owner_uid")
		|| !light["owner_uid"].is_number_unsigned()
		|| light["owner_uid"] != record["runtime_uid"]
		|| !light.contains("kind") || !light["kind"].is_string()
		|| !light.contains("source_tag") || !light["source_tag"].is_number_unsigned()
		|| !light.contains("x") || !light["x"].is_number_integer()
		|| !light.contains("y") || !light["y"].is_number_integer()
		|| !light.contains("radius") || !light["radius"].is_number_integer()
		|| !light.contains("layer") || !light["layer"].is_number_integer()
		|| !light.contains("playable_floor")
		|| !light["playable_floor"].is_number_integer()
		|| !light.contains("index") || !light["index"].is_number_integer()
		|| !light.contains("contribution_layers")
		|| !light["contribution_layers"].is_array()
		|| light["contribution_layers"].empty()
		|| light["contribution_layers"].size() > MAPLAYERS
		|| !light.contains("color") || !light["color"].is_array()
		|| light["color"].size() != 4
		|| !light.contains("falloff_exp") || !light["falloff_exp"].is_number()
		|| !light.contains("shadows") || !light["shadows"].is_boolean()
		|| !light.contains("callback_flicker_lights")
		|| !light.contains("definition")
		|| !light.contains("field_fingerprint")
		|| !light["field_fingerprint"].is_number_unsigned()
		|| light["field_fingerprint"].get<std::uint64_t>() == 0
		|| (requireLightListOrder
			&& (!light.contains("light_list_order")
				|| !light["light_list_order"].is_number_unsigned()
				|| light["light_list_order"].get<std::uint64_t>()
					>= MAX_GRAPH_ENTITIES)))
	{
		error = "engine Entity runtime Light descriptor is incomplete or malformed";
		return false;
	}
	const std::int64_t x = light["x"].get<std::int64_t>();
	const std::int64_t y = light["y"].get<std::int64_t>();
	const std::int64_t radius = light["radius"].get<std::int64_t>();
	const std::int64_t layer = light["layer"].get<std::int64_t>();
	const std::int64_t floor = light["playable_floor"].get<std::int64_t>();
	const std::int64_t index = light["index"].get<std::int64_t>();
	const std::uint64_t rawTag = light["source_tag"].get<std::uint64_t>();
	if (radius <= 0 || radius > 128)
	{
		error = "engine Entity runtime Light radius exceeds the supported field bound";
		return false;
	}
	const std::size_t diameter = static_cast<std::size_t>(radius) * 2U + 1U;
	const std::size_t tilesPerLayer = diameter * diameter;
	const std::size_t fieldTileCount = tilesPerLayer
		* light["contribution_layers"].size();
	std::vector<vec4_t> validatedFieldTiles;
	if (requireFieldPayload)
	{
		if (!light.contains("field_tiles") || !light["field_tiles"].is_array()
			|| light["field_tiles"].size() != light["contribution_layers"].size()
			|| light.value("field_layout", std::string{})
				!= "layer-major; local x-major then y; RGBA IEEE-754 float bits"
			|| fieldTileCount > MAX_RUNTIME_LIGHT_FIELD_TILES)
		{
			error = "engine Entity runtime Light exact contribution payload is missing or exceeds its bound";
			return false;
		}
		for (const Json& layerTiles : light["field_tiles"])
		{
			if (!layerTiles.is_array() || layerTiles.size() != tilesPerLayer)
			{
				error = "engine Entity runtime Light contribution slice has an invalid shape";
				return false;
			}
			for (const Json& encodedComponents : layerTiles)
			{
				if (!encodedComponents.is_array() || encodedComponents.size() != 4)
				{
					error = "engine Entity runtime Light contribution tile has an invalid component count";
					return false;
				}
				float components[4] = {};
				for (std::size_t component = 0; component < 4; ++component)
				{
					const Json& encodedComponent = encodedComponents[component];
					if (!encodedComponent.is_number_unsigned()
						|| encodedComponent.get<std::uint64_t>() > UINT32_MAX)
					{
						error = "engine Entity runtime Light contribution component is not a 32-bit float representation";
						return false;
					}
					const std::uint32_t bits = encodedComponent.get<std::uint32_t>();
					std::memcpy(&components[component], &bits, sizeof(float));
					if (!std::isfinite(components[component]))
					{
						error = "engine Entity runtime Light contribution component is non-finite";
						return false;
					}
				}
				validatedFieldTiles.push_back({components[0], components[1],
					components[2], components[3]});
			}
		}
	}
	std::unordered_set<std::int64_t> contributionLayers;
	for (const Json& contribution : light["contribution_layers"])
	{
		if (!contribution.is_number_integer())
		{
			error = "engine Entity runtime Light contribution layer is malformed";
			return false;
		}
		const auto value = contribution.get<std::int64_t>();
		if (value < 0 || value >= MAPLAYERS
			|| !contributionLayers.insert(value).second)
		{
			error = "engine Entity runtime Light contribution layer is invalid or duplicated";
			return false;
		}
	}
	if (x < 0 || y < 0 || x >= 128 || y >= 128
		|| radius <= 0 || radius > 128 || layer < 0 || layer >= MAPLAYERS
		|| floor < 0 || floor > std::numeric_limits<Sint32>::max()
		|| index < 0 || index > MAXPLAYERS || rawTag > UINT8_MAX
		|| light["contribution_layers"][0].get<std::int64_t>() != layer)
	{
		error = "engine Entity runtime Light descriptor exceeds supported bounds";
		return false;
	}
	for (const Json& component : light["color"])
	{
		if (!component.is_number() || !std::isfinite(component.get<double>()))
		{
			error = "engine Entity runtime Light color is non-finite or malformed";
			return false;
		}
	}
	const double falloff = light["falloff_exp"].get<double>();
	if (!std::isfinite(falloff) || falloff <= 0.0)
	{
		error = "engine Entity runtime Light falloff is non-finite or invalid";
		return false;
	}
	const std::string kind = light["kind"].get<std::string>();
	if (kind == "entity_light_source")
	{
		if (record.value("behavior", std::string{}) != "light_source"
			|| rawTag != LIGHT_SOURCE_UNKNOWN || !light["definition"].is_null()
			|| !light["callback_flicker_lights"].is_boolean()
			|| light["callback_flicker_lights"].get<bool>() != flickerLights
			|| light["shadows"] != true || falloff != 0.5
			|| index != 0
			|| floor != record["playable_floor"].get<std::int64_t>()
			|| x != static_cast<std::int64_t>(
				std::trunc(record["position"][0].get<double>() / 16.0))
			|| y != static_cast<std::int64_t>(
				std::trunc(record["position"][1].get<double>() / 16.0))
			|| radius != record["skills"][4].get<std::int64_t>())
		{
			error = "engine actLightSource descriptor disagrees with its captured callback fields";
			return false;
		}
		const auto lightState = record["skills"][8].get<std::int64_t>();
		const auto brightness = record["skills"][0].get<std::int64_t>();
		if ((lightState != 1 && lightState != 2)
			|| record["skills"][1].get<std::int64_t>() != 1
			|| record["skills"][2].get<std::int64_t>() != 0
			|| record["skills"][10].get<std::int64_t>() != 1
			|| brightness < 0 || brightness > 255)
		{
			error = "engine actLightSource descriptor has unsupported callback phase";
			return false;
		}
		const auto effectiveBrightness = lightState == 2
			? std::max<std::int64_t>(brightness - 16, 0) : brightness;
		const auto rgb = static_cast<std::uint32_t>(
			record["skills"][11].get<std::int32_t>());
		const float intensity = static_cast<float>(effectiveBrightness) / 255.f;
		const std::array<float, 4> expectedColor{{
			(intensity / 255.f) * static_cast<float>(rgb & 0xffU),
			(intensity / 255.f) * static_cast<float>((rgb >> 8) & 0xffU),
			(intensity / 255.f) * static_cast<float>((rgb >> 16) & 0xffU),
			0.f}};
		for (std::size_t component = 0; component < expectedColor.size(); ++component)
		{
			if (light["color"][component].get<float>() != expectedColor[component])
			{
				error = "engine actLightSource color disagrees with its captured callback phase";
				return false;
			}
		}
	}
	else if (kind == "authored_definition")
	{
		const LightSourceTag tag = static_cast<LightSourceTag>(rawTag);
		const char* const expectedName = lightSourceNameForTag(tag);
		const Json& definition = light["definition"];
		const std::string behavior = record.value("behavior", std::string{});
		const bool torchCallbackLight = behavior == "torch_active";
		if ((torchCallbackLight
				&& (!light["callback_flicker_lights"].is_boolean()
					|| light["callback_flicker_lights"].get<bool>() != flickerLights))
			|| (!torchCallbackLight
				&& !light["callback_flicker_lights"].is_null())
			|| tag == LIGHT_SOURCE_UNKNOWN || !expectedName
			|| !definition.is_object() || !definition.contains("name")
			|| !definition["name"].is_string()
			|| definition["name"].get<std::string>() != expectedName
			|| !definition.contains("radius")
			|| !definition["radius"].is_number_integer()
			|| !definition.contains("r") || !definition["r"].is_number()
			|| !definition.contains("g") || !definition["g"].is_number()
			|| !definition.contains("b") || !definition["b"].is_number()
			|| !definition.contains("a") || !definition["a"].is_number()
			|| !definition.contains("falloff_exp")
			|| !definition["falloff_exp"].is_number()
			|| !definition.contains("shadows")
			|| !definition["shadows"].is_boolean()
			|| definition["radius"].get<std::int64_t>() < 0
			|| !std::isfinite(definition["r"].get<double>())
			|| !std::isfinite(definition["g"].get<double>())
			|| !std::isfinite(definition["b"].get<double>())
			|| !std::isfinite(definition["a"].get<double>())
			|| !std::isfinite(definition["falloff_exp"].get<double>())
			|| definition["falloff_exp"].get<double>() <= 0.0
			|| definition["r"].get<float>() != light["color"][0].get<float>()
			|| definition["g"].get<float>() != light["color"][1].get<float>()
			|| definition["b"].get<float>() != light["color"][2].get<float>()
			|| definition["a"].get<float>() != light["color"][3].get<float>()
			|| definition["falloff_exp"].get<float>()
				!= light["falloff_exp"].get<float>()
			|| definition["shadows"] != light["shadows"])
		{
			error = "engine authored Light descriptor has no exact supported LightDef identity";
			return false;
		}
		if (behavior == "assist_shrine")
		{
			const Json& position = record.at("position");
			if (rawTag != LIGHT_SOURCE_ASSIST_SHRINE
				|| record["skills"][0].get<std::int64_t>() != 0
				|| record["skills"][5].get<std::int64_t>() < 1
				|| record["skills"][5].get<std::int64_t>()
					> TICKS_PER_SECOND * 30
				|| record["skills"][6].get<std::int64_t>() != 1
				|| x != static_cast<std::int64_t>(std::trunc(
					position[0].get<double>() / 16.0))
				|| y != static_cast<std::int64_t>(std::trunc(
					position[1].get<double>() / 16.0))
				|| radius != std::max<std::int64_t>(
					definition.at("radius").get<std::int64_t>(), 1)
				|| light["kind"] != "authored_definition"
				|| layer != record.at("authored_map_layer").get<std::int64_t>()
				|| floor != record.at("playable_floor").get<std::int64_t>()
				|| index != 0)
			{
				error = "Assist Shrine Light descriptor disagrees with its unassisted callback source or map binding";
				return false;
			}
		}
		else if (behavior == "magic_light_ball_flicker_on"
			|| behavior == "magic_light_ball_flicker_off")
		{
			const auto flickerCounter = record["skills"][10].get<std::int64_t>();
			const auto lighting = record["skills"][11].get<std::int64_t>();
			// actMagiclightBall recreates the ordinary Light on every update. Only
			// the update that resets skill[10] to zero after a phase transition
			// leaves the flicker Light installed. Between transitions, skill[11]
			// retains the phase while the live Light is the ordinary definition.
			const bool flickerLightInstalled = flickerLights
				&& lighting == 2 && flickerCounter == 0;
			const LightSourceTag expectedTag = flickerLightInstalled
				? LIGHT_SOURCE_MAGIC_LIGHT_FLICKER : LIGHT_SOURCE_MAGIC_LIGHT;
			const std::string expectedBehavior = flickerLights
				? "magic_light_ball_flicker_on" : "magic_light_ball_flicker_off";
			const auto& position = record.at("position");
			if (behavior != expectedBehavior || rawTag != expectedTag
				|| (lighting != 1 && lighting != 2)
				|| (behavior == "magic_light_ball_flicker_off" && lighting != 1)
				|| x != static_cast<std::int64_t>(
					std::trunc(position[0].get<double>() / 16.0))
				|| y != static_cast<std::int64_t>(
					std::trunc(position[1].get<double>() / 16.0))
				|| layer != record.at("authored_map_layer").get<std::int64_t>()
				|| floor != record.at("playable_floor").get<std::int64_t>()
				|| index != 0)
			{
				error = "actMagiclightBall authored Light does not match its current flicker phase or candidate map context";
				return false;
			}
		}
		else if (behavior == "torch_active")
		{
			const auto lighting = record["skills"][0].get<std::int64_t>();
			const LightSourceTag expectedTag = lighting == 2
				? LIGHT_SOURCE_WALL_TORCH_FLICKER
				: LIGHT_SOURCE_WALL_TORCH;
			const auto& position = record.at("position");
			if (!flickerLights || (lighting != 1 && lighting != 2)
				|| rawTag != expectedTag
				|| !light["callback_flicker_lights"].is_boolean()
				|| !light["callback_flicker_lights"].get<bool>()
				|| x != static_cast<std::int64_t>(std::trunc(
					position[0].get<double>() / 16.0))
				|| y != static_cast<std::int64_t>(std::trunc(
					position[1].get<double>() / 16.0))
				|| radius != std::max<std::int64_t>(
					definition.at("radius").get<std::int64_t>(), 1)
				|| layer != 0 || floor != DEFAULT_PLAYABLE_FLOOR
				|| index != 0)
			{
				error = "active Torch authored Light does not match its captured callback phase or map binding";
				return false;
			}
		}
	}
	else
	{
		error = "engine Entity runtime Light descriptor kind is unsupported";
		return false;
	}
	if (requireFieldPayload)
	{
		light_t fingerprintLight{};
		fingerprintLight.x = static_cast<Sint32>(x);
		fingerprintLight.y = static_cast<Sint32>(y);
		fingerprintLight.radius = static_cast<Sint32>(radius);
		fingerprintLight.layer = static_cast<Sint32>(layer);
		fingerprintLight.contributionLayerCount = static_cast<Sint32>(
			light["contribution_layers"].size());
		for (Sint32 contribution = 0;
			contribution < fingerprintLight.contributionLayerCount;
			++contribution)
		{
			fingerprintLight.contributionLayers[contribution] =
				light["contribution_layers"][contribution].get<Sint32>();
		}
		fingerprintLight.playableFloor = static_cast<PlayableFloorId>(floor);
		fingerprintLight.index = static_cast<int>(index);
		fingerprintLight.sourceTag = static_cast<Uint8>(rawTag);
		fingerprintLight.tiles = validatedFieldTiles.data();
		if (runtimeLightFieldFingerprint(fingerprintLight)
			!= light["field_fingerprint"].get<std::uint64_t>())
		{
			error = "engine Entity runtime Light contribution payload does not match its captured fingerprint";
			return false;
		}
	}
	error.clear();
	return true;
}

bool parseAndValidatePayload(
    const Json& payload,
    const std::string& expectedMapInstance,
    std::uint32_t& nextEntityUid,
    std::uint32_t& nextItemUid,
    std::vector<Json>& entityRecords,
    std::vector<Json>& itemRecords,
    std::string& error)
{
    try
    {
        error.clear();
        const std::uint32_t schemaVersion = payload.is_object()
            ? payload.value("schema_version", 0U) : 0U;
        const std::string expectedScope = schemaVersion == 27U
            ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v27"
            : schemaVersion == 28U
                ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v28"
                : schemaVersion == 29U
                    ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v29"
                    : schemaVersion == 30U
                        ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v30"
                        : schemaVersion == 31U
                            ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v31"
                            : schemaVersion == 32U
                                ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v32"
							: schemaVersion == 33U
								? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v33"
								: schemaVersion == 34U
									? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v34"
										: schemaVersion == 35U
											? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v35"
											: schemaVersion == 36U
								? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v36"
								: schemaVersion == 37U
                                    ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v37"
                                    : schemaVersion == 38U
                                        ? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v38"
										: schemaVersion == 39U
											? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v39"
										: schemaVersion == 40U
											? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v40"
							: schemaVersion == 41U
								? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_v41"
								: schemaVersion == 42U
									? (payload.contains("map_geometry")
										&& payload["map_geometry"].is_object()
										&& payload["map_geometry"].contains("lightmap_accumulators")
										? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_v42"
										: "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_v42")
										: schemaVersion == 43U
											? (payload.contains("map_geometry")
												&& payload["map_geometry"].is_object()
												&& payload["map_geometry"].contains("lightmap_accumulators")
												? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_typed_child_layout_v43"
												: "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_typed_child_layout_v43")
											: schemaVersion == 44U
												? (payload.contains("map_geometry")
													&& payload["map_geometry"].is_object()
													&& payload["map_geometry"].contains("lightmap_accumulators")
													? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_typed_child_layout_owned_stat_wire_v44"
													: "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_typed_child_layout_owned_stat_wire_v44")
								: "";
        static const Json emptyWorldUITooltips = Json::array();
        const Json& worldUITooltipRecords = payload.is_object()
            && payload.contains("world_ui_tooltips")
            ? payload["world_ui_tooltips"] : emptyWorldUITooltips;
        if (!payload.is_object()
            || payload.value("format", std::string{})
                != "barony-automatia-engine-object-graph"
            || (schemaVersion != 27U && schemaVersion != 28U
                && schemaVersion != 29U && schemaVersion != 30U
				&& schemaVersion != 31U && schemaVersion != 32U
				&& schemaVersion != 33U && schemaVersion != 34U
				&& schemaVersion != 35U && schemaVersion != 36U
				&& schemaVersion != 37U && schemaVersion != 38U
				&& schemaVersion != 39U && schemaVersion != 40U
				&& schemaVersion != 41U && schemaVersion != 42U
				&& schemaVersion != 43U && schemaVersion != 44U)
            || payload.value("complete", false) != true
            || payload.value("map_instance", std::string{}) != expectedMapInstance
            || payload.value("scope", std::string{}) != expectedScope
            || (schemaVersion >= 31U
                && (!payload.contains("world_ui_tooltips")
                    || !payload["world_ui_tooltips"].is_array()))
            || (schemaVersion < 31U && payload.contains("world_ui_tooltips")
                && (!payload["world_ui_tooltips"].is_array()
                    || !payload["world_ui_tooltips"].empty()))
            || !payload.contains("map_geometry")
            || !payload.contains("allocators")
            || !payload["allocators"].is_object()
            || !payload.contains("entities") || !payload["entities"].is_array()
            || !payload.contains("inventory") || !payload["inventory"].is_object()
            || !payload["inventory"].contains("owner_entity_uid")
            || !payload["inventory"].contains("items")
            || !payload["inventory"]["items"].is_array()
            || (payload.contains("player_bindings")
                && !payload["player_bindings"].is_array()))
        {
            error = "engine object graph schema, scope, or map binding is invalid";
            return false;
        }
		if (!validateMapGeometry(payload["map_geometry"], error))
		{
			return false;
		}
		const std::uint32_t mapGeometrySchema = payload["map_geometry"]
			.value("schema_version", 0U);
		const bool graphContainsLightmapAccumulators =
			payload["map_geometry"].contains("lightmap_accumulators");
		if ((schemaVersion == 41U && mapGeometrySchema != 4U)
			|| ((schemaVersion == 42U || schemaVersion == 43U
					|| schemaVersion == 44U)
				&& mapGeometrySchema != (graphContainsLightmapAccumulators ? 4U : 3U))
			|| (schemaVersion < 41U && mapGeometrySchema != 3U)
			|| (mapGeometrySchema == 4U
				&& !parseLightmapAccumulatorState(payload["map_geometry"],
					expectedMapInstance, nullptr, error)))
		{
			if (error.empty())
			{
				error = "engine object graph and map lightmap accumulator schemas disagree";
			}
			return false;
		}
        const Json& allocators = payload["allocators"];
        if (!allocators.contains("entity_uids_next")
            || !allocators["entity_uids_next"].is_number_unsigned()
            || !allocators.contains("item_uids_next")
            || !allocators["item_uids_next"].is_number_unsigned())
        {
            error = "engine object graph allocator state is missing";
            return false;
        }
        const auto rawNextEntity = allocators["entity_uids_next"].get<std::uint64_t>();
        const auto rawNextItem = allocators["item_uids_next"].get<std::uint64_t>();
        if (rawNextEntity == 0
            || rawNextEntity > static_cast<std::uint64_t>(
                std::numeric_limits<Sint32>::max())
            || rawNextItem == 0 || rawNextItem >= UINT32_MAX
            || payload["entities"].empty()
            || payload["entities"].size() > MAX_GRAPH_ENTITIES
            || worldUITooltipRecords.size() > MAX_GRAPH_ENTITIES
            || payload["entities"].size() + worldUITooltipRecords.size()
                > MAX_GRAPH_ENTITIES
            || payload["inventory"]["items"].size() > MAX_GRAPH_ITEMS)
        {
            error = "engine object graph size or allocator bounds are invalid";
            return false;
        }
        nextEntityUid = static_cast<std::uint32_t>(rawNextEntity);
        nextItemUid = static_cast<std::uint32_t>(rawNextItem);
        std::unordered_set<std::uint32_t> entityIds;
        std::unordered_map<std::uint32_t, const Json*> entityRecordsByUid;
        std::unordered_set<std::uint32_t> primaryNametagParentUids;
        std::vector<bool> registrationOrders(payload["entities"].size(), false);
        std::vector<bool> worldUIOrders(payload["entities"].size()
            + worldUITooltipRecords.size(), false);
		std::size_t worldUIRegisteredCount = 0;
		std::size_t validatedRuntimeLightTileCount = 0;
		std::unordered_set<std::uint64_t> runtimeLightListOrders;
		std::size_t validatedRuntimeLightCount = 0;
        std::uint32_t maximumEntityUid = 0;
        constexpr std::uint32_t sharedSentinelUid = static_cast<std::uint32_t>(-3);
        for (const Json& record : payload["entities"])
        {
            if (!record.is_object()
                || !record.contains("runtime_uid")
                || !record["runtime_uid"].is_number_unsigned()
                || !record.contains("persistent_id")
                || !record["persistent_id"].is_number_integer()
                || !record.contains("sprite") || !record["sprite"].is_number_integer()
                || !record.contains("behavior") || !record["behavior"].is_string()
				|| (record["behavior"] != "none"
					&& record["behavior"] != "player"
					&& record["behavior"] != "flame"
					&& record["behavior"] != "item"
						&& record["behavior"] != "door_frame"
						&& record["behavior"] != "door"
						&& record["behavior"] != "switch"
						&& record["behavior"] != "gate"
						&& record["behavior"] != "ceiling_tile"
						&& record["behavior"] != "assist_shrine"
						&& record["behavior"] != "light_source"
						&& record["behavior"] != "floor_decoration"
						&& record["behavior"] != "passive_collider_decoration"
						&& record["behavior"] != "solid_passive_collider_decoration"
						&& record["behavior"] != "permanent_trap"
						&& record["behavior"] != "circuit"
						&& record["behavior"] != "furniture_chair_init"
						&& record["behavior"] != "furniture_chair_active"
						&& record["behavior"] != "furniture_table_init"
						&& record["behavior"] != "furniture_table_active"
						&& record["behavior"] != "torch_first_tick"
						&& record["behavior"] != "torch_active"
	                        && record["behavior"] != "ladder_first_tick"
						&& record["behavior"] != "ladder_idle"
						&& record["behavior"] != "sound_source_off_first_tick"
						&& record["behavior"] != "sound_source_off_idle"
							&& record["behavior"] != "switch_base"
							&& record["behavior"] != "magic_light_ball_flicker_on"
								&& record["behavior"] != "magic_light_ball_flicker_off"
								&& record["behavior"] != "path_preview"
								&& record["behavior"] != "player_nametag_slot0"
								&& record["behavior"] != "hud_weapon"
								&& record["behavior"] != "hud_arm"
								&& record["behavior"] != "hud_left_hand_magic"
								&& record["behavior"] != "hud_right_hand_magic"
								&& record["behavior"] != "hud_magic_rangefinder"
								&& record["behavior"] != "hud_shield"
								&& record["behavior"] != "hud_additional"
								&& record["behavior"] != "hud_arrow_model"
								&& record["behavior"] != "hud_additional2"
								&& record["behavior"] != "player_limb_slot0")
                || !record.contains("creature_registered")
                || !record["creature_registered"].is_boolean()
                || !record.contains("registration_order")
                || !record["registration_order"].is_number_unsigned()
                || !record.contains("world_ui_registered")
                || !record["world_ui_registered"].is_boolean()
                || !record.contains("world_ui_order")
                || !record["world_ui_order"].is_number_unsigned()
                || !record.contains("map_instance")
                || !record["map_instance"].is_string()
                || record["map_instance"].get<std::string>() != expectedMapInstance
                || !record.contains("age_ticks") || !record["age_ticks"].is_number_unsigned()
                || !record.contains("focal") || !record["focal"].is_array()
                || record["focal"].size() != 3
                || !record.contains("scale") || !record["scale"].is_array()
                || record["scale"].size() != 3
                || !record.contains("size") || !record["size"].is_array()
                || record["size"].size() != 2
                || !record.contains("network_position")
                || !record["network_position"].is_array()
                || record["network_position"].size() != 3
                || !record.contains("network_rotation")
                || !record["network_rotation"].is_array()
                || record["network_rotation"].size() != 3
                || !record.contains("network_update_ticks")
                || !record["network_update_ticks"].is_array()
                || record["network_update_ticks"].size() != 2
                || !record["network_update_ticks"][0].is_number_unsigned()
                || !record["network_update_ticks"][1].is_number_unsigned()
                || !record.contains("generation_room")
                || !record["generation_room"].is_array()
                || record["generation_room"].size() != 2
                || !record["generation_room"][0].is_number_integer()
                || !record["generation_room"][1].is_number_integer()
                || !record.contains("interpolation_previous")
                || !record["interpolation_previous"].is_array()
                || record["interpolation_previous"].size() != 18
                || !record.contains("interpolation_current")
                || !record["interpolation_current"].is_array()
                || record["interpolation_current"].size() != 18
                || !record.contains("interpolation_render")
                || !record["interpolation_render"].is_array()
                || record["interpolation_render"].size() != 18
                || !record.contains("interpolation_offsets")
                || !record["interpolation_offsets"].is_array()
                || record["interpolation_offsets"].size() != 2
                || !record.contains("interpolation_flags")
                || !record["interpolation_flags"].is_array()
                || record["interpolation_flags"].size() != 2
                || !record["interpolation_flags"][0].is_boolean()
                || !record["interpolation_flags"][1].is_boolean()
                || !record.contains("playable_floor")
                || !record["playable_floor"].is_number_integer()
                || !record.contains("authored_map_layer")
                || !record["authored_map_layer"].is_number_integer()
                || !record.contains("spatial_revision")
                || !record["spatial_revision"].is_number_unsigned()
                || !record.contains("follower_vertical_navigation_active")
                || !record["follower_vertical_navigation_active"].is_boolean()
                || !record.contains("hostile_vertical_navigation_active")
                || !record["hostile_vertical_navigation_active"].is_boolean()
                || !record.contains("hostile_vertical_navigation_target")
                || !record["hostile_vertical_navigation_target"].is_number_unsigned()
                || !record.contains("playable_z_stair_traversal_active")
                || !record["playable_z_stair_traversal_active"].is_boolean()
                || !record.contains("persistent_dynamic_monster")
                || !record["persistent_dynamic_monster"].is_boolean()
                || !record.contains("behavior_ran")
                || !record["behavior_ran"].is_boolean()
                || !record.contains("authored_item_stable_id")
                || !record["authored_item_stable_id"].is_string()
                || record["authored_item_stable_id"].get<std::string>().size() > 1024
                || record["authored_item_stable_id"].get<std::string>().find('\0')
                    != std::string::npos
                || !record.contains("playable_floor_transition_enabled")
                || !record["playable_floor_transition_enabled"].is_boolean()
                || !record.contains("playable_floor_transition_destination")
                || !record["playable_floor_transition_destination"].is_number_integer()
                || !record.contains("playable_floor_transition_target_id")
                || !record["playable_floor_transition_target_id"].is_number_integer()
                || !record.contains("vertical_layer_transition")
                || !record["vertical_layer_transition"].is_array()
                || record["vertical_layer_transition"].size() != 7
                || !std::all_of(record["vertical_layer_transition"].begin(),
                    record["vertical_layer_transition"].end(),
                    [](const Json& value) { return value.is_number_integer(); })
                || !record.contains("parent_uid") || !record["parent_uid"].is_number_unsigned()
                || !record.contains("children") || !record["children"].is_array()
                || (schemaVersion >= 29U && !record.contains("runtime_light"))
                || (schemaVersion >= 32U
                    && (!record.contains("bodypart_uids")
                        || !record["bodypart_uids"].is_array()
                        || record["bodypart_uids"].size() > MAX_GRAPH_ENTITIES))
                || (schemaVersion < 32U && record.contains("bodypart_uids"))
				|| (schemaVersion >= 28U
					&& (!record.contains("child_orders")
						|| !record["child_orders"].is_array()
						|| record["child_orders"].size() != record["children"].size()
						|| !record.contains("owned_spell_children")
						|| !record["owned_spell_children"].is_array()))
				|| (schemaVersion >= 43U
					&& (!record.contains("child_layout")
						|| !record["child_layout"].is_array()
						|| record["child_layout"].size() > MAX_GRAPH_ENTITIES))
				|| (schemaVersion < 43U && record.contains("child_layout"))
				|| (schemaVersion >= 44U
					&& (!record.contains("owned_stat_children")
						|| !record["owned_stat_children"].is_array()
						|| record["owned_stat_children"].size() > 1U))
				|| (schemaVersion < 44U && record.contains("owned_stat_children"))
                || !record.contains("skills") || !record["skills"].is_array()
                || record["skills"].size() != NUMENTITYSKILLS
                || !record.contains("floating_skills")
                || !record["floating_skills"].is_array()
                || record["floating_skills"].size() != NUMENTITYFSKILLS
                || !record.contains("flags") || !record["flags"].is_array()
                || record["flags"].size() != 24
                || !record.contains("entity_rng")
                || !record.contains("text") || !record["text"].is_string()
                || record["text"].get<std::string>().size() > MAX_ENTITY_TEXT)
            {
                error = "engine entity record is incomplete or malformed";
                return false;
            }
			if (schemaVersion >= 29U
				&& !validateEntityRuntimeLight(record, record["runtime_light"],
					schemaVersion >= 39U, schemaVersion >= 40U, error))
			{
				return false;
			}
			if (schemaVersion >= 40U && !record["runtime_light"].is_null())
			{
				const std::uint64_t order = record["runtime_light"]
					.at("light_list_order").get<std::uint64_t>();
				if (!runtimeLightListOrders.insert(order).second)
				{
					error = "engine runtime Light list order is duplicated";
					return false;
				}
				++validatedRuntimeLightCount;
			}
			if (schemaVersion >= 39U && !record["runtime_light"].is_null())
			{
				const Json& runtimeLight = record["runtime_light"];
				const std::size_t radius = static_cast<std::size_t>(
					runtimeLight["radius"].get<std::uint64_t>());
				const std::size_t diameter = radius * 2U + 1U;
				const std::size_t tiles = diameter * diameter
					* runtimeLight["contribution_layers"].size();
				if (tiles > MAX_RUNTIME_LIGHT_FIELD_TILES_TOTAL
					- validatedRuntimeLightTileCount)
				{
					error = "engine object graph aggregate Light contribution payload exceeds its bound";
					return false;
				}
				validatedRuntimeLightTileCount += tiles;
			}
            if (!validateEntityRngState(record["entity_rng"], error))
            {
                return false;
            }
            if (record["text"].get<std::string>().find('\0') != std::string::npos)
            {
                error = "engine entity text contains an embedded terminator";
                return false;
            }
            const auto uid = record["runtime_uid"].get<std::uint64_t>();
            const auto age = record["age_ticks"].get<std::uint64_t>();
            const auto floor = record["playable_floor"].get<std::int64_t>();
            const auto layer = record["authored_map_layer"].get<std::int64_t>();
            const auto persistentId = record["persistent_id"].get<std::int64_t>();
            const auto sprite = record["sprite"].get<std::int64_t>();
            const auto registrationOrder =
                record["registration_order"].get<std::uint64_t>();
            const auto worldUIOrder = record["world_ui_order"].get<std::uint64_t>();
            const auto hostileVerticalTarget =
                record["hostile_vertical_navigation_target"].get<std::uint64_t>();
            const auto transitionFloor = record[
                "playable_floor_transition_destination"].get<std::int64_t>();
            const auto transitionPersistentId = record[
                "playable_floor_transition_target_id"].get<std::int64_t>();
            const bool worldUIRegistered = record["world_ui_registered"].get<bool>();
            if (uid == 0
                || (uid != sharedSentinelUid
                    && uid > static_cast<std::uint64_t>(std::numeric_limits<Sint32>::max()))
                || age > UINT32_MAX
                || floor < std::numeric_limits<Sint32>::min()
                || floor > std::numeric_limits<Sint32>::max()
                || layer < 0 || layer >= MAPLAYERS
                || persistentId < std::numeric_limits<Sint32>::min()
                || persistentId > std::numeric_limits<Sint32>::max()
                || sprite < std::numeric_limits<Sint32>::min()
                || sprite > std::numeric_limits<Sint32>::max()
                || registrationOrder >= registrationOrders.size()
                || registrationOrders[static_cast<std::size_t>(registrationOrder)]
                || (worldUIRegistered && worldUIOrder >= worldUIOrders.size())
                || (!worldUIRegistered && worldUIOrder != 0)
                || (worldUIRegistered
                    && worldUIOrders[static_cast<std::size_t>(worldUIOrder)])
                || hostileVerticalTarget > static_cast<std::uint64_t>(
                    std::numeric_limits<Sint32>::max())
                || transitionFloor < std::numeric_limits<Sint32>::min()
                || transitionFloor > std::numeric_limits<Sint32>::max()
                || transitionPersistentId < std::numeric_limits<Sint32>::min()
                || transitionPersistentId > std::numeric_limits<Sint32>::max()
                || (uid != sharedSentinelUid
                    && !entityIds.insert(static_cast<std::uint32_t>(uid)).second)
                || (uid == sharedSentinelUid && schemaVersion < 30U)
                || (uid == sharedSentinelUid
                    && record["behavior"] != "flame"
                    && record["behavior"] != "path_preview"))
            {
                error = "engine entity identity is duplicate or out of range";
                return false;
            }
            if (uid == sharedSentinelUid)
            {
                entityIds.insert(sharedSentinelUid);
            }
            registrationOrders[static_cast<std::size_t>(registrationOrder)] = true;
            if (worldUIRegistered)
            {
                worldUIOrders[static_cast<std::size_t>(worldUIOrder)] = true;
                ++worldUIRegisteredCount;
            }
            if (uid != sharedSentinelUid)
            {
                entityRecordsByUid.emplace(static_cast<std::uint32_t>(uid), &record);
                maximumEntityUid = std::max(maximumEntityUid,
                    static_cast<std::uint32_t>(uid));
            }
            for (const char* vectorField : {"position", "rotation", "velocity",
                "focal", "scale", "network_position", "network_rotation",
                "interpolation_offsets"})
            {
                const std::size_t expectedSize =
                    std::strcmp(vectorField, "interpolation_offsets") == 0 ? 2 : 3;
                if (!record.contains(vectorField) || !record[vectorField].is_array()
                    || record[vectorField].size() != expectedSize)
                {
                    error = "engine entity vector is incomplete";
                    return false;
                }
                for (const Json& component : record[vectorField])
                {
                    if (!component.is_number()
                        || !std::isfinite(component.get<double>()))
                    {
                        error = "engine entity vector contains an invalid value";
                        return false;
                    }
                }
            }
            for (const char* stateField : {"interpolation_previous",
                "interpolation_current", "interpolation_render"})
            {
                for (const Json& component : record[stateField])
                {
                    if (!component.is_number()
                        || !std::isfinite(component.get<double>()))
                    {
                        error = "engine Entity interpolation state is invalid";
                        return false;
                    }
                }
            }
            for (const Json& skill : record["skills"])
            {
                if (!skill.is_number_integer())
                {
                    error = "engine entity skill payload is malformed";
                    return false;
                }
            }
            for (const Json& skill : record["floating_skills"])
            {
                if (!skill.is_number())
                {
                    error = "engine entity floating skill payload is malformed";
                    return false;
                }
                if (!std::isfinite(skill.get<double>()))
                {
                    error = "engine entity floating skill is non-finite";
                    return false;
                }
            }
            for (const Json& component : record["network_update_ticks"])
            {
                if (component.get<std::uint64_t>() > UINT32_MAX)
                {
                    error = "engine Entity network update timer exceeds its native range";
                    return false;
                }
            }
            for (const Json& component : record["size"])
            {
                if (!component.is_number_integer()
                    || component.get<std::int64_t>() < std::numeric_limits<Sint32>::min()
                    || component.get<std::int64_t>() > std::numeric_limits<Sint32>::max())
                {
                    error = "engine Entity bounding-box size is outside its native range";
                    return false;
                }
            }
            for (const Json& component : record["generation_room"])
            {
                if (component.get<std::int64_t>() < std::numeric_limits<int>::min()
                    || component.get<std::int64_t>() > std::numeric_limits<int>::max())
                {
                    error = "engine Entity procedural-room coordinate exceeds its native range";
                    return false;
                }
            }
            const Json& layerTransition = record["vertical_layer_transition"];
            if (layerTransition[0].get<std::int64_t>()
                    < std::numeric_limits<Sint16>::min()
                || layerTransition[0].get<std::int64_t>()
                    > std::numeric_limits<Sint16>::max()
                || layerTransition[1].get<std::int64_t>()
                    < std::numeric_limits<Sint32>::min()
                || layerTransition[1].get<std::int64_t>()
                    > std::numeric_limits<Sint32>::max()
                || layerTransition[2].get<std::int64_t>()
                    < std::numeric_limits<Sint16>::min()
                || layerTransition[2].get<std::int64_t>()
                    > std::numeric_limits<Sint16>::max()
                || layerTransition[3].get<std::int64_t>()
                    < std::numeric_limits<Sint16>::min()
                || layerTransition[3].get<std::int64_t>()
                    > std::numeric_limits<Sint16>::max()
                || layerTransition[4].get<std::int64_t>()
                    < std::numeric_limits<Sint32>::min()
                || layerTransition[4].get<std::int64_t>()
                    > std::numeric_limits<Sint32>::max()
                || layerTransition[5].get<std::int64_t>()
                    < std::numeric_limits<Sint16>::min()
                || layerTransition[5].get<std::int64_t>()
                    > std::numeric_limits<Sint16>::max()
                || layerTransition[6].get<std::int64_t>()
                    < std::numeric_limits<Sint16>::min()
                || layerTransition[6].get<std::int64_t>()
                    > std::numeric_limits<Sint16>::max())
            {
                error = "engine Entity vertical transition state exceeds native bounds";
                return false;
            }
            for (const Json& flag : record["flags"])
            {
                if (!flag.is_boolean())
                {
                    error = "engine entity flag payload is malformed";
                    return false;
                }
            }
            if (record["behavior"] == "player_nametag_slot0")
            {
                const auto& skills = record["skills"];
                bool canonicalSkills = true;
                for (std::size_t index = 0; index < skills.size(); ++index)
                {
                    if (index != 1
                        && skills[index].get<std::int64_t>()
                            != ((index == 2 || index == 42) ? -1 : 0))
                    {
                        canonicalSkills = false;
                        break;
                    }
                }
                const bool canonicalFloatingSkills = std::all_of(
                    record["floating_skills"].begin(),
                    record["floating_skills"].end(), [](const Json& value) {
                        return value.get<double>() == 0.0;
                    });
                const Sint32 normalPlayerZeroColor = static_cast<Sint32>(
                    playerColor(0, false, false));
                const Sint32 colorblindPlayerZeroColor = static_cast<Sint32>(
                    playerColor(0, true, false));
                if (sprite != -1 || persistentId != 0 || age < 1
                    || record["behavior_ran"].get<bool>()
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() == 0
                    || !record["children"].empty()
                    || !record["child_orders"].empty()
                    || !record["owned_spell_children"].empty()
                    || !record["entity_rng"].is_null()
                    || !record["runtime_light"].is_null()
                    || !canonicalSkills
                    || (skills[1].get<std::int64_t>() != normalPlayerZeroColor
                        && skills[1].get<std::int64_t>() != colorblindPlayerZeroColor)
                    || !canonicalFloatingSkills
                    || !record["text"].get<std::string>().empty()
                    || !record["flags"][NOUPDATE].get<bool>()
                    || !record["flags"][PASSABLE].get<bool>()
                    || !record["flags"][SPRITE].get<bool>()
                    || !record["flags"][UNCLICKABLE].get<bool>()
                    || !record["flags"][BRIGHT].get<bool>()
                    || record["flags"][INVISIBLE].get<bool>()
                    || record["flags"][UPDATENEEDED].get<bool>()
                    || record["flags"][BURNABLE].get<bool>()
                    || record["flags"][BURNING].get<bool>()
                    || record["size"][0].get<std::int64_t>() != 1
                    || record["size"][1].get<std::int64_t>() != 1
                    || record["scale"][0].get<double>() != static_cast<double>(
                        static_cast<real_t>(0.2))
                    || record["scale"][1].get<double>() != static_cast<double>(
                        static_cast<real_t>(0.2))
                    || record["scale"][2].get<double>() != static_cast<double>(
                        static_cast<real_t>(0.2)))
                {
                    error = "primary Player nametag identity is outside the initialized slot-0 callback state";
                    return false;
                }
            }
            if ((record["behavior"] == "passive_collider_decoration"
                    || record["behavior"] == "solid_passive_collider_decoration")
                && (record["flags"][BURNABLE].get<bool>()
                    || record["flags"][BURNING].get<bool>()))
            {
                error = "passive collider identity contains burning state";
                return false;
            }
            if (record["behavior"] == "passive_collider_decoration"
                && (record["skills"][6].get<std::int64_t>() != 0
                    || record["skills"][9].get<std::int64_t>() != 0
                    || record["skills"][10].get<std::int64_t>() != 0))
            {
                error = "passive collider identity contains damage or collision state";
                return false;
            }
            if (record["behavior"] == "solid_passive_collider_decoration"
                && (record["skills"][6].get<std::int64_t>() != 1
                    || record["skills"][9].get<std::int64_t>() != 0
                    || record["skills"][10].get<std::int64_t>() != 0
                    || record["flags"][PASSABLE].get<bool>()
                    || record["sprite"].get<std::int64_t>() == 1197
                    || record["sprite"].get<std::int64_t>() == 1198
                    || record["sprite"].get<std::int64_t>() == 1203
                    || record["sprite"].get<std::int64_t>() == 1204))
            {
                error = "solid passive collider identity has world-dependent state";
                return false;
            }
            if (record["behavior"] == "furniture_table_init"
                && (record["skills"][0].get<std::int64_t>() != FURNITURE_TABLE
                    || record["skills"][1].get<std::int64_t>() != 0
                    || record["skills"][4].get<std::int64_t>() != 0
                    || record["skills"][9].get<std::int64_t>() != 0
                    || record["skills"][15].get<std::int64_t>() != 0
                    || record["flags"][BURNING].get<bool>()
                    || !record["entity_rng"].value("seeded", false)))
            {
                error = "furniture table initializer identity has invalid captured state";
                return false;
            }
            if (record["behavior"] == "furniture_chair_init"
                && (sprite != 272 || age != 0 || persistentId < 0
                    || floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
                    || record["behavior_ran"].get<bool>()
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() != 0
                    || !record["children"].empty()
                    || !record["entity_rng"].value("seeded", false)
                    || record["entity_rng"].value("bytes_read", UINT64_MAX) != 0
                    || record["skills"][0].get<std::int64_t>() != FURNITURE_CHAIR
                    || record["skills"][1].get<std::int64_t>() != 0
                    || record["skills"][4].get<std::int64_t>() != 0
                    || record["skills"][9].get<std::int64_t>() != 0
                    || record["skills"][15].get<std::int64_t>() != 0
                    || record["flags"][BURNABLE].get<bool>() != true
                    || record["flags"][BURNING].get<bool>()
                    || record["size"][0].get<std::int64_t>() != 2
                    || record["size"][1].get<std::int64_t>() != 2
                    || record["position"][2].get<double>() != 8.0))
            {
                error = "chair initializer identity has invalid captured state or ownership";
                return false;
            }
            if (record["behavior"] == "furniture_chair_active"
                && (sprite != 272 || age < 1 || persistentId < 0
                    || floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
                    || record["behavior_ran"].get<bool>()
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() != 0
                    || !record["children"].empty()
                    || !record["entity_rng"].value("seeded", false)
                    || record["entity_rng"].value("bytes_read", UINT64_MAX)
                        != sizeof(int)
                    || record["skills"][0].get<std::int64_t>() != FURNITURE_CHAIR
                    || record["skills"][1].get<std::int64_t>() != 1
                    || record["skills"][4].get<std::int64_t>() < 4
                    || record["skills"][4].get<std::int64_t>() > 7
                    || record["skills"][9] != record["skills"][4]
                    || record["skills"][15] != record["skills"][4]
                    || !record["flags"][BURNABLE].get<bool>()
                    || record["flags"][BURNING].get<bool>()
                    || record["size"][0].get<std::int64_t>() != 2
                    || record["size"][1].get<std::int64_t>() != 2
                    || record["position"][2].get<double>() != 8.0))
            {
                error = "active furniture chair identity has invalid captured state or ownership";
                return false;
            }
            if (record["behavior"] == "furniture_table_active"
                && (record["skills"][0].get<std::int64_t>() != FURNITURE_TABLE
                    || record["skills"][1].get<std::int64_t>() != 1
                    || record["skills"][4].get<std::int64_t>() <= 0
                    || record["skills"][9].get<std::int64_t>() < 15
                    || record["skills"][9].get<std::int64_t>() > 19
                    || record["skills"][4].get<std::int64_t>()
                        > record["skills"][9].get<std::int64_t>()
                    || record["skills"][15] != record["skills"][4]
                    || !record["flags"][BURNABLE].get<bool>()
                    || record["flags"][BURNING].get<bool>()
                    || !record["entity_rng"].value("seeded", false)))
            {
                error = "active furniture table identity has invalid captured state";
                return false;
            }
            const bool magicLightBall = record["behavior"]
                    == "magic_light_ball_flicker_on"
                || record["behavior"] == "magic_light_ball_flicker_off";
			if (magicLightBall
				&& (schemaVersion < 29U || sprite != 174
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() == 0
                    || !record["children"].empty()
                    || record["owned_spell_children"].size() != 1
                    || !record["child_orders"].empty()
                    || !record["entity_rng"].is_null()
                    || record["skills"][0].get<std::int64_t>() != 1
                    || record["skills"][1].get<std::int64_t>() != 0
                    || record["skills"][2].get<std::int64_t>() != -10
                    || record["skills"][3].get<std::int64_t>() != 0
                    || record["skills"][6].get<std::int64_t>() != 0
                    || record["skills"][7].get<std::int64_t>() != -5
                    || record["skills"][8].get<std::int64_t>() < 0
                    || record["skills"][8].get<std::int64_t>() > 361
                    || record["skills"][9].get<std::int64_t>() != 0
                    || record["skills"][10].get<std::int64_t>() < 0
                    || record["skills"][10].get<std::int64_t>() > 5
                    || record["skills"][11].get<std::int64_t>() < 1
                    || record["skills"][11].get<std::int64_t>() > 2
                    || (record["behavior"] == "magic_light_ball_flicker_off"
                        && record["skills"][11].get<std::int64_t>() != 1)
                    || record["skills"][12].get<std::int64_t>() < 0
                    || !record["flags"][PASSABLE].get<bool>()
                    || !record["flags"][UPDATENEEDED].get<bool>()
                    || record["size"][0].get<std::int64_t>() != 1
                    || record["size"][1].get<std::int64_t>() != 1
                    || record["runtime_light"].is_null()
                    || record["runtime_light"].value("kind", std::string{})
                        != "authored_definition"
                    || record["floating_skills"][3].get<double>() < 0.0))
            {
				error = "actMagiclightBall identity is outside its initialized single-player, owned-Light and sustained SPELL_LIGHT contract";
				return false;
			}
			const bool authoredPreFirstCallbackShrine = multiplayer == SINGLE
				&& hasWorldUITooltipPlayerRoster() && age == 0
				&& record["skills"][5].get<std::int64_t>() == 0
				&& record["skills"][6].get<std::int64_t>() == 0
				&& record["runtime_light"].is_null();
			const bool initializedShrine = age >= 1
				&& record["skills"][5].get<std::int64_t>() >= 1
				&& record["skills"][5].get<std::int64_t>() <= TICKS_PER_SECOND * 30
				&& record["skills"][6].get<std::int64_t>() == 1
				&& record["runtime_light"].is_object()
				&& record["runtime_light"].value("kind", std::string{})
					== "authored_definition"
				&& record["runtime_light"].value("source_tag", UINT64_MAX)
					== LIGHT_SOURCE_ASSIST_SHRINE;
			if (record["behavior"] == "assist_shrine"
				&& (multiplayer != SINGLE || sprite != 1484
					|| (!authoredPreFirstCallbackShrine && !initializedShrine)
					|| record["behavior_ran"].get<bool>()
					|| persistentId < 0 || worldUIRegistered
					|| record["parent_uid"].get<std::uint64_t>() != 0
					|| !record["children"].empty()
					|| !record["child_orders"].empty()
					|| record["skills"][0].get<std::int64_t>() != 0
					|| record["flags"][PASSABLE].get<bool>()
					|| record["size"][0].get<std::int64_t>() != 4
					|| record["size"][1].get<std::int64_t>() != 4
					|| record["position"][2].get<double>() != 8.0
					|| record["rotation"][0].get<double>() != 0.0
					|| !record["entity_rng"].is_object()
					|| !record["entity_rng"].value("seeded", false)))
			{
				error = "Assist Shrine identity is outside its exact pre-first-callback or initialized unassisted SINGLE-mode contract";
				return false;
			}
            if (record["behavior"] == "torch_first_tick"
                && (sprite != 3 || age != 0 || persistentId < 0
                    || floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() != 0
                    || !record["children"].empty()
                    || !record["entity_rng"].is_null()
                    || record["skills"][0].get<std::int64_t>() != 0
                    || record["skills"][1].get<std::int64_t>() != 0
                    || record["skills"][3].get<std::int64_t>() != 0
                    || !record["flags"][PASSABLE].get<bool>()
                    || !torchWallMatchesPayload(record,
                        payload["map_geometry"])))
            {
                error = "Torch first-tick identity is not pristine or lacks its captured backing wall";
                return false;
            }
            if (record["behavior"] == "torch_active"
                && (sprite != 3 || age < 1 || persistentId < 0
                    || floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
                    || record["behavior_ran"].get<bool>()
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() != 0
                    || !record["children"].empty()
                    || !record["child_orders"].empty()
                    || !record["entity_rng"].is_null()
                    || (record["skills"][0].get<std::int64_t>() != 1
                        && record["skills"][0].get<std::int64_t>() != 2)
                    || record["skills"][1].get<std::int64_t>() < 1
                    || record["skills"][1].get<std::int64_t>() > 8
                    || record["skills"][3].get<std::int64_t>() < 1
                    || record["skills"][3].get<std::int64_t>() > 480
                    || !record["flags"][PASSABLE].get<bool>()
                    || record["runtime_light"].is_null()
                    || record["runtime_light"].value("kind", std::string{})
                        != "authored_definition"
                    || !record["runtime_light"]["callback_flicker_lights"].is_boolean()
                    || !record["runtime_light"]["callback_flicker_lights"].get<bool>()
                    || !torchWallMatchesPayload(record,
                        payload["map_geometry"])))
            {
                error = "active Torch identity is outside its single-player callback, backing-wall, and owned-Light contract";
                return false;
            }
            if (record["behavior"] == "ladder_first_tick"
                && (sprite != 161 || age != 0 || persistentId < 0
                    || floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
                    || record["behavior_ran"].get<bool>()
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() != 0
                    || !record["children"].empty()
                    || !record["entity_rng"].is_null()
                    || record["skills"][1].get<std::int64_t>() != 0
                    || record["skills"][3].get<std::int64_t>() != 0
                    || record["flags"][PASSABLE].get<bool>() != true
                    || record["size"][0].get<std::int64_t>() != 4
                    || record["size"][1].get<std::int64_t>() != 4
                    || record["position"][2].get<double>() != 5.5))
            {
                error = "ordinary Ladder first-tick identity is not an untouched generated exit";
                return false;
            }
            if (record["behavior"] == "ladder_idle"
                && (sprite != 161 || age < 2 || persistentId < 0
                    || floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
                    || record["behavior_ran"].get<bool>()
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() != 0
                    || !record["children"].empty()
                    || !record["child_orders"].empty()
                    || !record["entity_rng"].is_null()
                    || !record["runtime_light"].is_null()
                    || record["skills"][1].get<std::int64_t>() < 1
                    || record["skills"][1].get<std::int64_t>()
                        > TICKS_PER_SECOND * 30
                    || record["skills"][3].get<std::int64_t>() != 0
                    || !record["flags"][PASSABLE].get<bool>()
                    || record["size"][0].get<std::int64_t>() != 4
                    || record["size"][1].get<std::int64_t>() != 4
                    || record["position"][2].get<double>() != 5.5))
            {
                error = "ordinary Ladder idle identity is outside its unselected generated-exit callback contract";
                return false;
            }
            if (record["behavior"] == "sound_source_off_first_tick"
                && (sprite != 130 || age != 0 || persistentId < 0
                    || floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
                    || record["behavior_ran"].get<bool>()
                    || record["creature_registered"].get<bool>()
                    || worldUIRegistered
                    || record["parent_uid"].get<std::uint64_t>() != 0
                    || !record["children"].empty()
                    || !record["entity_rng"].is_null()
                    || record["size"][0].get<std::int64_t>() != 2
                    || record["size"][1].get<std::int64_t>() != 2
                    || record["skills"][0].get<std::int64_t>() != 0
                    || record["skills"][1].get<std::int64_t>() != 513
                    || record["skills"][2].get<std::int64_t>() != 178
                    || record["skills"][3].get<std::int64_t>() != 0
                    || record["skills"][4].get<std::int64_t>() != 5
                    || record["skills"][5].get<std::int64_t>() != 0
                    || record["skills"][6].get<std::int64_t>() != 0
                    || record["skills"][28].get<std::int64_t>() != 1
                    || !record["flags"][SPRITE].get<bool>()
                    || !record["flags"][INVISIBLE].get<bool>()
                    || !record["flags"][PASSABLE].get<bool>()
                    || !record["flags"][NOUPDATE].get<bool>()))
            {
                error = "SoundSource first-tick identity is not pristine, isolated, and OFF";
                return false;
            }
			if (record["behavior"] == "sound_source_off_idle"
				&& (sprite != 130 || age < 1 || persistentId < 0
					|| floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
					|| record["behavior_ran"].get<bool>()
					|| record["creature_registered"].get<bool>()
					|| worldUIRegistered
					|| record["parent_uid"].get<std::uint64_t>() != 0
					|| !record["children"].empty()
					|| !record["child_orders"].empty()
					|| !record["entity_rng"].is_null()
					|| !record["runtime_light"].is_null()
					|| record["size"][0].get<std::int64_t>() != 2
					|| record["size"][1].get<std::int64_t>() != 2
					|| record["skills"][0].get<std::int64_t>() != 0
					|| record["skills"][1].get<std::int64_t>() != 513
					|| record["skills"][2].get<std::int64_t>() != 178
					|| record["skills"][3].get<std::int64_t>() != 0
					|| record["skills"][4].get<std::int64_t>() != 5
					|| record["skills"][5].get<std::int64_t>() != 5
					|| record["skills"][6].get<std::int64_t>() != 0
					|| record["skills"][28].get<std::int64_t>() != 1
					|| !record["flags"][SPRITE].get<bool>()
					|| !record["flags"][INVISIBLE].get<bool>()
					|| !record["flags"][PASSABLE].get<bool>()
					|| !record["flags"][NOUPDATE].get<bool>()))
			{
				error = "SoundSource idle identity is not the isolated generated OFF callback state";
				return false;
			}
			if (record["behavior"] == "switch_base"
				&& (sprite != 184 || persistentId != 0
					|| floor != DEFAULT_PLAYABLE_FLOOR || layer != 0
					|| record["behavior_ran"].get<bool>()
					|| record["creature_registered"].get<bool>()
					|| worldUIRegistered
					|| record["parent_uid"].get<std::uint64_t>() == 0
					|| !record["children"].empty()
					|| !record["entity_rng"].is_null()
					|| record["position"][2].get<double>() != 7.5
					|| record["size"][0].get<std::int64_t>() != 1
					|| record["size"][1].get<std::int64_t>() != 1
					|| !record["flags"][PASSABLE].get<bool>()))
			{
				error = "map switch-base identity is outside its supported off-state or lacks its parent handle";
				return false;
			}
				if (uid == sharedSentinelUid)
				{
					const bool commonSupportedState = persistentId == 0
						&& record["parent_uid"].get<std::uint64_t>() != 0
						&& !record["creature_registered"].get<bool>()
						&& !worldUIRegistered && record["children"].empty()
						&& record["entity_rng"].is_null()
						&& record["runtime_light"].is_null();
					const bool flame = record["behavior"] == "flame"
						&& sprite == SPRITE_FLAME && commonSupportedState
						&& record["flags"][NOUPDATE].get<bool>()
						&& record["flags"][PASSABLE].get<bool>()
						&& record["flags"][SPRITE].get<bool>()
						&& record["flags"][UNCLICKABLE].get<bool>();
					// The production-created Path-preview siblings can accumulate ordinary Entity
					// age while NOUPDATE keeps actMagicRangefinder unrun. The age is captured;
					// schema 37 admits it only with behavior_ran=false and a zero AOE handle.
					const bool pathPreview = record["behavior"] == "path_preview"
						&& sprite == -1 && (schemaVersion >= 37U || age == 0)
						&& floor == DEFAULT_PLAYABLE_FLOOR && layer == 0
						&& !record["behavior_ran"].get<bool>()
						&& commonSupportedState
						&& record["skills"][2].get<std::int64_t>() >= 0
						&& record["skills"][2].get<std::int64_t>() < MAXPLAYERS
						&& record["skills"][12].get<std::int64_t>() >= 1
						&& record["skills"][12].get<std::int64_t>() <= 4
						&& (schemaVersion < 37U
							|| record["skills"][10].get<std::int64_t>() == 0)
						&& record["flags"][NOUPDATE].get<bool>()
						&& record["flags"][INVISIBLE].get<bool>()
						&& record["flags"][PASSABLE].get<bool>();
					if (!flame && !pathPreview)
					{
						error = "shared UID -3 Entity is outside the verified Flame or inert Path preview state (behavior="
				+ record["behavior"].get<std::string>()
				+ ", sprite=" + std::to_string(sprite)
				+ ", parent=" + std::to_string(record["parent_uid"].get<std::uint64_t>())
				+ ", age=" + std::to_string(age)
				+ ", floor/layer=" + std::to_string(floor) + "/"
				+ std::to_string(layer)
				+ ", ran=" + std::to_string(record["behavior_ran"].get<bool>())
				+ ", pid=" + std::to_string(persistentId)
				+ ", common[parent/creature/ui/children/rng/light]="
				+ std::to_string(record["parent_uid"].get<std::uint64_t>() != 0) + "/"
				+ std::to_string(record["creature_registered"].get<bool>()) + "/"
				+ std::to_string(worldUIRegistered) + "/"
				+ std::to_string(record["children"].size()) + "/"
				+ std::to_string(record["entity_rng"].is_null()) + "/"
				+ std::to_string(record["runtime_light"].is_null())
				+ ", flags[NOUPDATE/INVISIBLE/PASSABLE/SPRITE/UNCLICKABLE]="
				+ std::to_string(record["flags"][NOUPDATE].get<bool>()) + "/"
				+ std::to_string(record["flags"][INVISIBLE].get<bool>()) + "/"
				+ std::to_string(record["flags"][PASSABLE].get<bool>()) + "/"
				+ std::to_string(record["flags"][SPRITE].get<bool>()) + "/"
				+ std::to_string(record["flags"][UNCLICKABLE].get<bool>())
				+ ", skill2/12="
				+ std::to_string(record["skills"][2].get<std::int64_t>()) + "/"
				+ std::to_string(record["skills"][12].get<std::int64_t>()) + ")";
						return false;
					}
				}
        }
	        std::unordered_set<std::uint64_t> tooltipOwnerSlots;
	        for (const Json& tooltip : worldUITooltipRecords)
	        {
	            if (!tooltip.is_object()
	                || !tooltip.contains("registration_order")
	                || !tooltip["registration_order"].is_number_unsigned()
	                || !tooltip.contains("uid") || !tooltip["uid"].is_number_integer()
	                || !tooltip.contains("persistent_id")
	                || !tooltip["persistent_id"].is_number_integer()
	                || !tooltip.contains("sprite") || !tooltip["sprite"].is_number_integer()
	                || !tooltip.contains("behavior") || !tooltip["behavior"].is_string()
	                || !tooltip.contains("parent_uid")
	                || !tooltip["parent_uid"].is_number_unsigned()
	                || !tooltip.contains("age_ticks")
	                || !tooltip["age_ticks"].is_number_unsigned()
	                || !tooltip.contains("behavior_ran")
	                || !tooltip["behavior_ran"].is_boolean()
	                || !tooltip.contains("playable_floor")
	                || !tooltip["playable_floor"].is_number_integer()
	                || !tooltip.contains("authored_map_layer")
	                || !tooltip["authored_map_layer"].is_number_integer()
	                || !tooltip.contains("spatial_revision")
	                || !tooltip["spatial_revision"].is_number_unsigned()
	                || !tooltip.contains("skills") || !tooltip["skills"].is_array()
	                || tooltip["skills"].size() != NUMENTITYSKILLS
	                || !tooltip.contains("floating_skills")
	                || !tooltip["floating_skills"].is_array()
	                || tooltip["floating_skills"].size() != NUMENTITYFSKILLS
	                || !tooltip.contains("flags") || !tooltip["flags"].is_array()
	                || tooltip["flags"].size() != 24
	                || !tooltip.contains("dithering_disabled")
	                || !tooltip["dithering_disabled"].is_boolean()
	                || !tooltip.contains("interpolation_flags")
	                || !tooltip["interpolation_flags"].is_array()
	                || tooltip["interpolation_flags"].size() != 2
	                || !tooltip["interpolation_flags"][0].is_boolean()
	                || !tooltip["interpolation_flags"][1].is_boolean()
	                || !tooltip.contains("network_update_ticks")
	                || !tooltip["network_update_ticks"].is_array()
	                || tooltip["network_update_ticks"].size() != 2
	                || !tooltip.contains("generation_room")
	                || !tooltip["generation_room"].is_array()
	                || tooltip["generation_room"].size() != 2
	                || !tooltip.contains("size") || !tooltip["size"].is_array()
	                || tooltip["size"].size() != 2)
	            {
	                error = "engine world-UI tooltip record is incomplete or malformed";
	                return false;
	            }
	            for (const char* vectorField : {"position", "rotation", "velocity",
	                "focal", "scale", "network_position", "network_rotation",
	                "interpolation_offsets"})
	            {
	                const std::size_t expectedSize =
	                    std::strcmp(vectorField, "interpolation_offsets") == 0 ? 2 : 3;
	                if (!tooltip.contains(vectorField) || !tooltip[vectorField].is_array()
	                    || tooltip[vectorField].size() != expectedSize
	                    || !std::all_of(tooltip[vectorField].begin(),
	                        tooltip[vectorField].end(), [](const Json& value) {
	                            return value.is_number()
	                                && std::isfinite(value.get<double>())
	                                && std::abs(value.get<double>())
	                                    <= std::numeric_limits<real_t>::max();
	                        }))
	                {
	                    error = "engine world-UI tooltip vector is malformed or non-finite";
	                    return false;
	                }
	            }
	            for (const char* stateField : {"interpolation_previous",
	                "interpolation_current", "interpolation_render"})
	            {
	                if (!tooltip.contains(stateField) || !tooltip[stateField].is_array()
	                    || tooltip[stateField].size() != 18
	                    || !std::all_of(tooltip[stateField].begin(),
	                        tooltip[stateField].end(), [](const Json& value) {
	                            return value.is_number()
	                                && std::isfinite(value.get<double>())
	                                && std::abs(value.get<double>())
	                                    <= std::numeric_limits<real_t>::max();
	                        }))
	                {
	                    error = "engine world-UI tooltip interpolation state is malformed";
	                    return false;
	                }
	            }
	            for (const char* integerVector : {"size", "generation_room"})
	            {
	                if (!std::all_of(tooltip[integerVector].begin(),
	                    tooltip[integerVector].end(), [](const Json& value) {
	                        return value.is_number_integer()
	                            && value.get<std::int64_t>() >= INT32_MIN
	                            && value.get<std::int64_t>() <= INT32_MAX;
	                    }))
	                {
	                    error = "engine world-UI tooltip integer vector is outside native bounds";
	                    return false;
	                }
	            }
	            for (const Json& value : tooltip["network_update_ticks"])
	            {
	                if (!value.is_number_unsigned()
	                    || value.get<std::uint64_t>() > UINT32_MAX)
	                {
	                    error = "engine world-UI tooltip network timer exceeds native bounds";
	                    return false;
	                }
	            }
	            if (!std::all_of(tooltip["skills"].begin(), tooltip["skills"].end(),
	                    [](const Json& value) {
	                        return value.is_number_integer()
	                            && value.get<std::int64_t>() >= INT32_MIN
	                            && value.get<std::int64_t>() <= INT32_MAX;
	                    })
	                || !std::all_of(tooltip["floating_skills"].begin(),
	                    tooltip["floating_skills"].end(), [](const Json& value) {
	                        return value.is_number()
	                            && std::isfinite(value.get<double>());
	                    })
	                || !std::all_of(tooltip["flags"].begin(), tooltip["flags"].end(),
	                    [](const Json& value) { return value.is_boolean(); }))
	            {
	                error = "engine world-UI tooltip callback state is malformed";
	                return false;
	            }
	            const std::uint64_t order = tooltip["registration_order"].get<std::uint64_t>();
	            const std::int64_t uid = tooltip["uid"].get<std::int64_t>();
	            const std::int64_t persistentId = tooltip["persistent_id"].get<std::int64_t>();
	            const std::int64_t sprite = tooltip["sprite"].get<std::int64_t>();
	            const std::uint64_t parentUid = tooltip["parent_uid"].get<std::uint64_t>();
	            const std::uint64_t age = tooltip["age_ticks"].get<std::uint64_t>();
	            const std::int64_t playerSlot = tooltip["skills"][1].get<std::int64_t>();
	            const std::int64_t layer = tooltip["authored_map_layer"].get<std::int64_t>();
	            const std::uint64_t spatialRevision =
	                tooltip["spatial_revision"].get<std::uint64_t>();
	            const auto parentRecord = parentUid <= UINT32_MAX
	                ? entityRecordsByUid.find(static_cast<std::uint32_t>(parentUid))
	                : entityRecordsByUid.end();
	            const bool hasBoundTooltipPlayer = payload.contains("player_bindings")
	                && std::any_of(payload["player_bindings"].begin(),
	                    payload["player_bindings"].end(), [playerSlot](
	                        const Json& binding) {
	                        return binding.is_object()
	                            && binding.value("player_index", MAXPLAYERS)
	                                == static_cast<std::size_t>(playerSlot);
	                    });
	            if (order >= worldUIOrders.size()
	                || worldUIOrders[static_cast<std::size_t>(order)]
	                || uid != -20 || persistentId != 0 || sprite != -1
	                || tooltip["behavior"] != "sprite_world_tooltip"
	                || parentUid == 0 || parentUid > UINT32_MAX
	                || parentRecord == entityRecordsByUid.end()
	                || parentRecord->second->at("runtime_uid").get<std::uint32_t>()
	                    != static_cast<std::uint32_t>(parentUid)
	                || parentUid == sharedSentinelUid
	                || !hasBoundTooltipPlayer
	                || age > UINT32_MAX || tooltip["behavior_ran"].get<bool>()
	                || layer < 0 || layer >= MAPLAYERS
	                || layer != parentRecord->second->at("authored_map_layer").get<std::int64_t>()
	                || tooltip["playable_floor"].get<std::int64_t>()
	                    != parentRecord->second->at("playable_floor").get<std::int64_t>()
	                || spatialRevision != parentRecord->second->at("spatial_revision").get<std::uint64_t>()
	                || playerSlot < 0 || playerSlot >= MAXPLAYERS
	                || !tooltip["dithering_disabled"].get<bool>()
	                || tooltip["skills"][0].get<std::int64_t>() != 0
	                || tooltip["skills"][3].get<std::int64_t>() != 0
	                || tooltip["skills"][4].get<std::int64_t>() != 0
	                || tooltip["skills"][5].get<std::int64_t>() < 0
	                || tooltip["skills"][5].get<std::int64_t>() > 1
	                || tooltip["skills"][6].get<std::int64_t>() < 0
	                || tooltip["skills"][6].get<std::int64_t>() > 1
	                || tooltip["floating_skills"][0].get<double>() != 0.0
	                || tooltip["floating_skills"][1].get<double>() < -1.0
	                || tooltip["floating_skills"][1].get<double>() > 1.5
	                || tooltip["size"][0].get<std::int64_t>() != 1
	                || tooltip["size"][1].get<std::int64_t>() != 1
	                || tooltip["scale"][0].get<double>() != 0.05
	                || tooltip["scale"][1].get<double>() != 0.05
	                || tooltip["scale"][2].get<double>() != 0.05
	                || tooltip["flags"][NOUPDATE] != true
	                || tooltip["flags"][PASSABLE] != true
	                || tooltip["flags"][SPRITE] != true
	                || tooltip["flags"][UNCLICKABLE] != true
	                || tooltip["flags"][INVISIBLE].get<bool>() != (age != 0)
	                || !std::all_of(tooltip["flags"].begin(), tooltip["flags"].end(),
	                    [](const Json& value) { return value.is_boolean(); })
	                || !tooltipOwnerSlots.insert((parentUid << 8)
	                    | static_cast<std::uint64_t>(playerSlot)).second)
	            {
	                error = "engine world-UI tooltip is ambiguous or outside the verified disabled single-player profile";
	                return false;
	            }
		            // Entity construction sets skill[2] to -1. The separately
		            // verified primary nametag profile also preserves skill[42] == -1.
		            // The tooltip callback and renderer read neither slot. Retain
		            // both exact values in the full copied array, not as tooltip inputs.
		            for (std::size_t index = 0; index < tooltip["skills"].size(); ++index)
		            {
		                if (index != 1 && index != 5 && index != 6
		                    && tooltip["skills"][index].get<std::int64_t>() != 0
		                    && !(schemaVersion >= 38U
		                        && (index == 2 || index == 42)
		                        && tooltip["skills"][index].get<std::int64_t>() == -1))
	                {
	                    error = "engine world-UI tooltip has unsupported skill state (uid="
                        + std::to_string(uid) + ", parent=" + std::to_string(parentUid)
                        + ", player=" + std::to_string(playerSlot) + ", age="
                        + std::to_string(age) + ", skill[" + std::to_string(index)
                        + "]=" + std::to_string(
                            tooltip["skills"][index].get<std::int64_t>()) + ")";
	                    return false;
	                }
	            }
	            for (std::size_t index = 2; index < tooltip["floating_skills"].size(); ++index)
	            {
	                if (tooltip["floating_skills"][index].get<double>() != 0.0)
	                {
	                    error = "engine world-UI tooltip has unsupported floating-skill state";
	                    return false;
	                }
	            }
	            const double expectedTooltipZ = std::max(-1.0,
	                1.5 - 0.05 * static_cast<double>(age));
	            if (std::abs(tooltip["floating_skills"][1].get<double>()
	                    - expectedTooltipZ) > 0.0001)
	            {
	                error = "engine world-UI tooltip Z animation is outside its captured disabled state";
	                return false;
	            }
	            for (std::size_t index = 0; index < tooltip["flags"].size(); ++index)
	            {
	                if (index != NOUPDATE && index != PASSABLE && index != SPRITE
	                    && index != UNCLICKABLE && index != INVISIBLE
	                    && tooltip["flags"][index].get<bool>())
	                {
	                    error = "engine world-UI tooltip has unsupported Entity flag state";
	                    return false;
	                }
	            }
	            worldUIOrders[static_cast<std::size_t>(order)] = true;
	            ++worldUIRegisteredCount;
	        }
	        if (schemaVersion >= 40U)
	        {
	            for (std::size_t order = 0; order < validatedRuntimeLightCount; ++order)
	            {
	                if (runtimeLightListOrders.count(order) == 0)
	                {
	                    error = "engine runtime Light list order is incomplete or noncontiguous";
	                    return false;
	                }
	            }
	        }
	        if (!validateSoundSourcePowerableTopology(payload["entities"],
            payload["map_geometry"]["width"].get<std::uint32_t>(),
            payload["map_geometry"]["height"].get<std::uint32_t>(), error))
        {
            return false;
        }
        for (std::size_t order = 0; order < worldUIOrders.size(); ++order)
        {
            if (worldUIOrders[order] != (order < worldUIRegisteredCount))
            {
                error = "engine world-UI registration order is incomplete or noncontiguous";
                return false;
            }
        }
        if (nextEntityUid <= maximumEntityUid)
        {
            error = "engine entity UID allocator collides with a preserved identity";
            return false;
        }
        const auto ownerUid = payload["inventory"]["owner_entity_uid"].get<std::uint64_t>();
        if (ownerUid == 0 || ownerUid > UINT32_MAX
            || entityIds.count(static_cast<std::uint32_t>(ownerUid)) == 0)
        {
            error = "engine inventory owner is not a captured entity";
            return false;
        }
        std::unordered_set<std::uint64_t> channelSpellReferences;
        std::size_t bodypartReferenceCount = 0;
        for (const Json& record : payload["entities"])
        {
            const auto parent = record["parent_uid"].get<std::uint64_t>();
            if (parent == sharedSentinelUid
                || (parent != 0 && (parent > UINT32_MAX
                || entityIds.count(static_cast<std::uint32_t>(parent)) == 0))
                )
            {
                error = "engine entity parent identity is unresolved";
                return false;
            }
            if (schemaVersion >= 32U)
            {
                const Json& bodypartValues = record["bodypart_uids"];
                if (bodypartValues.size() > MAX_GRAPH_BODY_PART_REFERENCES
                    || bodypartReferenceCount
                        > MAX_GRAPH_BODY_PART_REFERENCES - bodypartValues.size())
                {
                    error = "engine Entity bodypart reference count exceeds graph bounds";
                    return false;
                }
                bodypartReferenceCount += bodypartValues.size();
                std::unordered_set<std::uint32_t> bodypartIds;
                const std::uint32_t ownerEntityUid =
                    record.at("runtime_uid").get<std::uint32_t>();
                for (const Json& bodypart : bodypartValues)
                {
                    if (!bodypart.is_number_unsigned())
                    {
                        error = "engine Entity bodypart identity is malformed";
                        return false;
                    }
                    const std::uint64_t bodypartUid = bodypart.get<std::uint64_t>();
                    if (bodypartUid == 0
                        || bodypartUid > static_cast<std::uint64_t>(
                            std::numeric_limits<Sint32>::max())
                        || bodypartUid == sharedSentinelUid
                        || bodypartUid == ownerEntityUid
                        || entityIds.count(static_cast<std::uint32_t>(bodypartUid)) == 0
                        || !bodypartIds.insert(
                            static_cast<std::uint32_t>(bodypartUid)).second)
                    {
                        error = "engine Entity bodypart identity is missing, ambiguous, self-referential, or duplicated";
                        return false;
                    }
                }
            }
            std::unordered_set<std::uint32_t> children;
            for (const Json& child : record["children"])
            {
                if (!child.is_number_unsigned())
                {
                    error = "engine child identity is malformed";
                    return false;
                }
                const auto childUid = child.get<std::uint64_t>();
                if (childUid == sharedSentinelUid || childUid > UINT32_MAX
                    || entityIds.count(static_cast<std::uint32_t>(childUid)) == 0
                    || !children.insert(static_cast<std::uint32_t>(childUid)).second)
                {
                    error = "engine child identity is missing or duplicated";
                    return false;
                }
                const Json* childRecord = entityRecordsByUid.at(
                    static_cast<std::uint32_t>(childUid));
				// actPlayer owns the HUD weapon through children, while the weapon's
				// parent UID points to its reciprocal HUD arm. Permit only that exact
				// slot-matched ownership edge; the HUD role validator below verifies
				// the Player binding and the arm/weapon pair independently.
				bool playerOwnedHudWeaponReference = false;
				if (record.at("behavior") == "player"
					&& childRecord->at("behavior") == "hud_weapon")
				{
					const Json& playerSkills = record.at("skills");
					const Json& weaponSkills = childRecord->at("skills");
					const std::uint64_t playerUid =
						record.at("runtime_uid").get<std::uint64_t>();
					const std::uint64_t weaponUid =
						childRecord->at("runtime_uid").get<std::uint64_t>();
					const std::uint64_t armUid =
						childRecord->at("parent_uid").get<std::uint64_t>();
					if (armUid > 0 && armUid <= UINT32_MAX
						&& playerSkills.is_array()
						&& playerSkills.size() == NUMENTITYSKILLS
						&& playerSkills[2].is_number_integer()
						&& weaponSkills.is_array()
						&& weaponSkills.size() == NUMENTITYSKILLS
						&& weaponSkills[11].is_number_integer())
					{
						const std::int64_t playerSlot =
							playerSkills[2].get<std::int64_t>();
						const auto armRecordIt = entityRecordsByUid.find(
							static_cast<std::uint32_t>(armUid));
						if (armRecordIt != entityRecordsByUid.end())
						{
							const Json* const armRecord = armRecordIt->second;
							const Json& armSkills = armRecord->at("skills");
							playerOwnedHudWeaponReference =
								playerUid != 0 && weaponUid != 0
								&& playerSlot >= 0 && playerSlot < MAXPLAYERS
								&& weaponSkills[11].get<std::int64_t>() == playerSlot
								&& armRecord->at("behavior") == "hud_arm"
								&& armRecord->at("parent_uid").get<std::uint64_t>()
									== weaponUid
								&& armSkills.is_array()
								&& armSkills.size() == NUMENTITYSKILLS
								&& armSkills[11].is_number_integer()
								&& armSkills[11].get<std::int64_t>() == playerSlot;
						}
					}
				}
				if (childRecord->at("parent_uid").get<std::uint32_t>()
					!= record.at("runtime_uid").get<std::uint32_t>()
					&& !playerOwnedHudWeaponReference)
				{
					error = "engine parent and child references are inconsistent";
                    return false;
                }
            }
			if (schemaVersion >= 28U)
			{
				const Json& childOrders = record["child_orders"];
				const Json& spellChildren = record["owned_spell_children"];
				static const Json emptyOwnedStatChildren = Json::array();
				const Json& ownedStatChildren = schemaVersion >= 44U
					? record["owned_stat_children"] : emptyOwnedStatChildren;
				if (spellChildren.size() > MAX_GRAPH_ENTITIES
					|| ownedStatChildren.size()
						> MAX_GRAPH_ENTITIES - spellChildren.size()
					|| childOrders.size() > MAX_GRAPH_ENTITIES
						- spellChildren.size() - ownedStatChildren.size())
				{
					error = "engine Entity child ordering exceeds graph bounds";
					return false;
				}
				std::vector<bool> childOrderSeen(
					childOrders.size() + spellChildren.size()
						+ ownedStatChildren.size(), false);
                for (const Json& orderValue : childOrders)
                {
                    if (!orderValue.is_number_unsigned())
                    {
                        error = "engine Entity child order is malformed";
                        return false;
                    }
                    const std::uint64_t order = orderValue.get<std::uint64_t>();
                    if (order >= childOrderSeen.size()
                        || childOrderSeen[static_cast<std::size_t>(order)])
                    {
                        error = "engine Entity child order is duplicate or out of range";
                        return false;
                    }
                    childOrderSeen[static_cast<std::size_t>(order)] = true;
                }
                for (const Json& spellChild : spellChildren)
                {
                    if (!spellChild.is_object()
                        || !spellChild.contains("order")
                        || !spellChild["order"].is_number_unsigned()
                        || !spellChild.contains("slot")
                        || !spellChild["slot"].is_number_unsigned()
                        || !spellChild.contains("spell_index")
                        || !spellChild["spell_index"].is_number_unsigned())
                    {
                        error = "engine Entity-owned Spell reference is malformed";
                        return false;
                    }
                    const std::uint64_t order = spellChild["order"].get<std::uint64_t>();
                    const std::uint64_t slot = spellChild["slot"].get<std::uint64_t>();
                    const std::uint64_t spellIndex =
                        spellChild["spell_index"].get<std::uint64_t>();
                    if (order >= childOrderSeen.size()
                        || childOrderSeen[static_cast<std::size_t>(order)]
                        || slot >= MAXPLAYERS || spellIndex >= 128)
                    {
                        error = "engine Entity-owned Spell reference is out of bounds or duplicates child order";
                        return false;
                    }
                    childOrderSeen[static_cast<std::size_t>(order)] = true;
                    const std::uint64_t reference = (slot << 32) | spellIndex;
					if (!channelSpellReferences.insert(reference).second)
					{
						error = "engine graph references a per-slot channel Spell more than once";
						return false;
					}
				}
				for (const Json& statChild : ownedStatChildren)
				{
					if (!statChild.is_object() || statChild.size() != 3
						|| !statChild.contains("order")
						|| !statChild["order"].is_number_unsigned()
						|| !statChild.contains("owner_entity_uid")
						|| !statChild["owner_entity_uid"].is_number_unsigned()
						|| !statChild.contains("wire"))
					{
						error = "engine Entity-owned Stat reference is malformed";
						return false;
					}
					const std::uint64_t order =
						statChild["order"].get<std::uint64_t>();
					const std::uint64_t ownerUid =
						statChild["owner_entity_uid"].get<std::uint64_t>();
					const std::uint64_t recordUid =
						record.at("runtime_uid").get<std::uint64_t>();
					if (order >= childOrderSeen.size()
						|| childOrderSeen[static_cast<std::size_t>(order)]
						|| ownerUid != recordUid)
					{
						error = "engine Entity-owned Stat order or owner identity is inconsistent";
						return false;
					}
					AutomatiaEvidence::OwnedStatWireV1 decodedStat;
					std::string statWireError;
					if (!AutomatiaEvidence::ownedStatWireV1FromJson(
						statChild["wire"], decodedStat, statWireError)
						|| decodedStat.ownerEntityUid != recordUid)
					{
						error = "engine Entity-owned Stat wire DTO is invalid: "
							+ (statWireError.empty()
								? std::string("wire owner does not match containing Entity")
								: statWireError);
						return false;
					}
					childOrderSeen[static_cast<std::size_t>(order)] = true;
				}
				if (std::any_of(childOrderSeen.begin(), childOrderSeen.end(),
					[](const bool seen) { return !seen; }))
				{
					error = "engine Entity child order has a gap";
					return false;
				}
				if (schemaVersion >= 43U)
				{
					if (record["child_layout"].size() != childOrderSeen.size())
					{
						error = "engine typed Entity child layout disagrees with legacy child projections";
						return false;
					}
					std::vector<Json> expectedChildLayout(childOrderSeen.size());
					for (std::size_t index = 0; index < record["children"].size(); ++index)
					{
						const std::size_t order = static_cast<std::size_t>(
							childOrders[index].get<std::uint64_t>());
						expectedChildLayout[order] = {
							{"kind", "entity_uid"}, {"order", order},
							{"uid", record["children"][index]}};
					}
					for (const Json& spellChild : spellChildren)
					{
						const std::size_t order = static_cast<std::size_t>(
							spellChild["order"].get<std::uint64_t>());
						expectedChildLayout[order] = {
							{"kind", "channel_spell"},
							{"order", order},
							{"slot", spellChild["slot"]},
								{"spell_index", spellChild["spell_index"]}};
					}
					for (const Json& statChild : ownedStatChildren)
					{
						const std::size_t order = static_cast<std::size_t>(
							statChild["order"].get<std::uint64_t>());
						expectedChildLayout[order] = {
							{"kind", "owned_stat"},
							{"order", order},
							{"owner_entity_uid", statChild["owner_entity_uid"]}};
					}
					for (std::size_t order = 0; order < expectedChildLayout.size(); ++order)
					{
						const Json& typedChild = record["child_layout"][order];
						if (!typedChild.is_object()
							|| !typedChild.contains("kind")
							|| !typedChild["kind"].is_string()
							|| !typedChild.contains("order")
							|| !typedChild["order"].is_number_unsigned()
							|| typedChild["order"].get<std::uint64_t>() != order
							|| typedChild != expectedChildLayout[order])
						{
							error = "engine typed Entity child layout disagrees with legacy child projections";
							return false;
						}
					}
				}
			}
			if (parent != 0)
			{
				const Json* parentRecord = entityRecordsByUid.at(
					static_cast<std::uint32_t>(parent));
				if (record["behavior"] == "player_limb_slot0")
				{
					const std::uint64_t limbUid =
						record.at("runtime_uid").get<std::uint64_t>();
					const Json& playerSkills = parentRecord->at("skills");
					const Json& limbSkills = record.at("skills");
					const Json* const parentBodyparts =
						parentRecord->contains("bodypart_uids")
							? &parentRecord->at("bodypart_uids") : nullptr;
					const std::size_t bodypartReferences = parentBodyparts
						&& parentBodyparts->is_array()
						? static_cast<std::size_t>(std::count_if(
							parentBodyparts->begin(), parentBodyparts->end(),
							[limbUid](const Json& value) {
								return value.is_number_unsigned()
									&& value.get<std::uint64_t>() == limbUid;
							})) : 0U;
					const bool isPrimarySinglePlayerPlayerLimb =
						schemaVersion >= 36U
						&& multiplayer == SINGLE && clientnum == 0
						&& parentRecord->at("behavior") == "player"
						&& playerSkills[2].get<std::int64_t>() == 0
						&& limbSkills[2].get<std::int64_t>() == 0
						&& record.at("parent_uid").get<std::uint64_t>() == parent
						&& bodypartReferences == 1
						&& record.at("children").empty()
						&& record.at("bodypart_uids").empty()
						&& record.at("owned_spell_children").empty()
						&& record.at("entity_rng").is_null()
						&& record.at("runtime_light").is_null()
						&& !record.at("world_ui_registered").get<bool>()
						&& !record.at("creature_registered").get<bool>();
					if (!isPrimarySinglePlayerPlayerLimb)
					{
						error = "Player limb callback identity is outside the validated primary single-player bodypart graph";
						return false;
					}
					continue;
				}
				if (record["behavior"] == "player_nametag_slot0")
				{
					const auto& tagPosition = record.at("position");
					const auto& playerPosition = parentRecord->at("position");
					const std::uint32_t parentUid =
						static_cast<std::uint32_t>(parent);
					const bool primaryPlayerParent =
						parentRecord->at("behavior") == "player"
						&& parentRecord->at("sprite").get<std::int64_t>() == 113
						&& parentRecord->at("skills")[2].get<std::int64_t>() == 0
						&& parentRecord->at("playable_floor").get<std::int64_t>()
							== record.at("playable_floor").get<std::int64_t>()
						&& parentRecord->at("authored_map_layer").get<std::int64_t>()
							== record.at("authored_map_layer").get<std::int64_t>()
						&& parentRecord->at("spatial_revision").get<std::uint64_t>()
							== record.at("spatial_revision").get<std::uint64_t>()
						&& tagPosition[0].get<double>()
							== playerPosition[0].get<double>()
						&& tagPosition[1].get<double>()
							== playerPosition[1].get<double>()
						&& tagPosition[2].get<double>()
							== playerPosition[2].get<double>() - 6.0;
					if (!primaryPlayerParent
						|| !primaryNametagParentUids.insert(parentUid).second)
					{
						error = "primary Player nametag parent is not the unique same-context slot-0 Player";
						return false;
					}
					continue;
				}
				if (record["behavior"] == "path_preview")
				{
					const bool matchingPlayer = parentRecord->at("behavior") == "player"
						&& parentRecord->at("skills")[2].get<std::int64_t>()
							== record.at("skills")[2].get<std::int64_t>()
						&& parentRecord->at("playable_floor").get<std::int64_t>()
							== record.at("playable_floor").get<std::int64_t>()
						&& parentRecord->at("authored_map_layer").get<std::int64_t>()
							== record.at("authored_map_layer").get<std::int64_t>();
					if (!matchingPlayer)
					{
						error = "Path preview parent is not its same-slot Player on the same floor and layer";
						return false;
					}
					continue;
				}
				if (record["behavior"] == "flame")
				{
					if (parentRecord->at("behavior") != "torch_first_tick"
						&& parentRecord->at("behavior") != "torch_active")
					{
						error = "Flame sentinel parent is outside the supported deterministic Torch callback state";
						return false;
					}
					continue;
				}
				if (record["behavior"] == "magic_light_ball_flicker_on"
					|| record["behavior"] == "magic_light_ball_flicker_off")
				{
					const bool playerCaster = parentRecord->at("behavior") == "player"
						&& parentRecord->at("skills")[2].get<std::int64_t>() == 0
						&& parentRecord->at("playable_floor").get<std::int64_t>()
							== record.at("playable_floor").get<std::int64_t>()
						&& parentRecord->at("authored_map_layer").get<std::int64_t>()
							== record.at("authored_map_layer").get<std::int64_t>();
					if (!playerCaster)
					{
						error = "actMagiclightBall caster parent is not a same-floor slot-0 Player";
						return false;
					}
					const Json& ownedSpell = record.at("owned_spell_children")[0];
					if (ownedSpell.at("order").get<std::uint64_t>() != 0
						|| ownedSpell.at("slot").get<std::uint64_t>() != 0)
					{
						error = "actMagiclightBall must own its single channel Spell through slot-0 child order 0";
						return false;
					}
					continue;
				}
				if (record["behavior"] == "furniture_table_init"
                    || record["behavior"] == "furniture_table_active")
                {
                    // Map-generated tables use Entity::parent as a non-owning
                    // link to the item placed on the table. This reference is
                    // consumed by the table destruction/drop path and is not
                    // the reciprocal Entity::children relationship.
                    if (parentRecord->at("behavior") != "item")
                    {
                        error = "furniture table item reference does not resolve to an item";
                        return false;
                    }
					continue;
				}
				if (record["behavior"] == "switch_base")
				{
					const auto& basePosition = record.at("position");
					const auto& handlePosition = parentRecord->at("position");
					const auto& handleRotation = parentRecord->at("rotation");
					const auto& handleFocal = parentRecord->at("focal");
					const auto& handleSize = parentRecord->at("size");
					const bool matchingMapHandle = parentRecord->at("behavior") == "switch"
						&& parentRecord->at("sprite").get<std::int64_t>() == 185
						&& parentRecord->at("persistent_id").get<std::int64_t>() >= 0
						&& (parentRecord->at("age_ticks").get<std::uint64_t>() >= 1
							|| (multiplayer == SINGLE
								&& hasWorldUITooltipPlayerRoster()))
						&& parentRecord->at("parent_uid").get<std::uint64_t>() == 0
						&& parentRecord->at("playable_floor").get<std::int64_t>()
							== DEFAULT_PLAYABLE_FLOOR
						&& parentRecord->at("authored_map_layer").get<std::int64_t>() == 0
						&& !parentRecord->at("behavior_ran").get<bool>()
						&& !parentRecord->at("creature_registered").get<bool>()
						&& !parentRecord->at("world_ui_registered").get<bool>()
						&& parentRecord->at("children").empty()
						&& parentRecord->at("entity_rng").is_null()
						&& parentRecord->at("skills")[0].get<std::int64_t>() == 0
						&& handlePosition[0].get<double>() == basePosition[0].get<double>()
						&& handlePosition[1].get<double>() == basePosition[1].get<double>()
						&& handlePosition[2].get<double>() == 8.5
						&& handleRotation[2].get<double>() == PI / 4
						&& handleFocal[2].get<double>() == -4.5
						&& handleSize[0].get<std::int64_t>() == 1
						&& handleSize[1].get<std::int64_t>() == 1
						&& parentRecord->at("flags")[PASSABLE].get<bool>();
					if (!matchingMapHandle)
					{
						error = "map switch base does not reference its supported map-created off-state handle";
						return false;
					}
					// Production maps store this as a forward, non-owning UID link
					// from the base to the separately map-owned interactive handle.
					// Entity::children is intentionally not reciprocal for this pair.
					continue;
				}
				if (record["behavior"] == "hud_weapon"
					|| record["behavior"] == "hud_arm")
				{
					const bool weapon = record["behavior"] == "hud_weapon";
					const char* const expectedPartnerBehavior = weapon
						? "hud_arm" : "hud_weapon";
					const auto hudEntityUid = record.at("runtime_uid").get<std::uint32_t>();
					const Json& entitySkills = record.at("skills");
					const Json& parentSkills = parentRecord->at("skills");
					const bool reciprocalHudPair =
						parentRecord->at("behavior") == expectedPartnerBehavior
						&& parentRecord->at("parent_uid").get<std::uint64_t>() == hudEntityUid
						&& entitySkills.is_array()
						&& entitySkills.size() == NUMENTITYSKILLS
						&& parentSkills.is_array()
						&& parentSkills.size() == NUMENTITYSKILLS
						&& entitySkills[11].get<std::int64_t>() >= 0
						&& entitySkills[11].get<std::int64_t>() < MAXPLAYERS
						&& parentSkills[11] == entitySkills[11]
						&& record.at("children").empty()
						&& parentRecord->at("children").empty();
					if (reciprocalHudPair)
					{
						// Production actHudWeapon creates actHudArm as a separate map
						// Entity. Their parent UIDs are reciprocal lookup links, not
						// Entity::children ownership. The HUD DTO validation below also
						// binds this exact pair to one Player role and slot.
						continue;
					}
				}
				const auto& parentChildren = parentRecord->at("children");
                const auto uid = record.at("runtime_uid").get<std::uint32_t>();
                const auto matches = std::count_if(parentChildren.begin(), parentChildren.end(),
                    [uid](const Json& child) {
                        return child.is_number_unsigned()
                            && child.get<std::uint32_t>() == uid;
                    });
                if (matches != 1)
                {
                    error = "engine child parent reference is absent or duplicated (entity UID "
                        + std::to_string(uid) + ", behavior "
                        + record.at("behavior").get<std::string>()
                        + ", parent UID " + std::to_string(parent)
                        + ", parent behavior "
                        + parentRecord->at("behavior").get<std::string>()
                        + ", reciprocal child count " + std::to_string(matches) + ")";
                    return false;
                }
            }
        }
        std::unordered_set<std::uint32_t> itemIds;
        std::uint32_t maximumItemUid = 0;
        for (const Json& record : payload["inventory"]["items"])
        {
            if (!record.is_object()
                || !record.contains("uid") || !record["uid"].is_number_unsigned()
                || !record.contains("type") || !record["type"].is_number_integer()
                || !record.contains("status") || !record["status"].is_number_integer()
                || !record.contains("beatitude") || !record["beatitude"].is_number_integer()
                || !record.contains("count") || !record["count"].is_number_integer()
                || !record.contains("appearance") || !record["appearance"].is_number_unsigned()
                || !record.contains("identified") || !record["identified"].is_boolean()
                || !record.contains("x") || !record["x"].is_number_integer()
                || !record.contains("y") || !record["y"].is_number_integer())
            {
                error = "engine inventory item record is incomplete or malformed";
                return false;
            }
            const auto uid = record["uid"].get<std::uint64_t>();
            const auto type = record["type"].get<std::int64_t>();
            const auto status = record["status"].get<std::int64_t>();
            const auto beatitude = record["beatitude"].get<std::int64_t>();
            const auto count = record["count"].get<std::int64_t>();
            const auto appearance = record["appearance"].get<std::uint64_t>();
            const auto x = record["x"].get<std::int64_t>();
            const auto y = record["y"].get<std::int64_t>();
            if (uid == 0 || uid > UINT32_MAX
                || type < 0 || type >= NUMITEMS
                || status < BROKEN || status > EXCELLENT
                || beatitude < std::numeric_limits<Sint16>::min()
                || beatitude > std::numeric_limits<Sint16>::max()
                || count < std::numeric_limits<Sint16>::min()
                || count > std::numeric_limits<Sint16>::max()
                || appearance > UINT32_MAX
                || x < std::numeric_limits<Sint32>::min()
                || x > std::numeric_limits<Sint32>::max()
                || y < std::numeric_limits<Sint32>::min()
                || y > std::numeric_limits<Sint32>::max()
                || !itemIds.insert(static_cast<std::uint32_t>(uid)).second)
            {
                error = "engine inventory item UID is duplicate or out of range";
                return false;
            }
            maximumItemUid = std::max(maximumItemUid,
                static_cast<std::uint32_t>(uid));
            for (const char* field : {"owner_uid", "interact_npc_uid"})
            {
                if (!record.contains(field) || !record[field].is_number_unsigned())
                {
                    error = "engine inventory owner/reference identity is incomplete";
                    return false;
                }
                const auto reference = record[field].get<std::uint64_t>();
                if (reference > UINT32_MAX)
                {
                    error = "engine inventory owner/reference identity is out of range";
                    return false;
                }
            }
            const auto interactNpc = record["interact_npc_uid"].get<std::uint32_t>();
            if (interactNpc != 0 && entityIds.count(interactNpc) == 0)
            {
                error = "engine inventory NPC reference is not in the captured graph";
                return false;
            }
            for (const char* field : {"forced_pickup", "droppable", "sold_to_shop",
                "hidden_from_shop", "notify_icon", "spell_notify_icon",
                "special_shop_consumable"})
            {
                if (!record.contains(field) || !record[field].is_boolean())
                {
                    error = "engine inventory boolean state is incomplete";
                    return false;
                }
            }
            if (!record.contains("trading_skill_requirement")
                || !record["trading_skill_requirement"].is_number_unsigned()
                || record["trading_skill_requirement"].get<std::uint64_t>() > UINT8_MAX)
            {
                error = "engine inventory trading requirement is incomplete";
                return false;
            }
        }
        if (nextItemUid <= maximumItemUid)
        {
            error = "engine item UID allocator collides with a preserved identity";
            return false;
        }
        if (payload.contains("player_bindings"))
        {
            if (payload["player_bindings"].size() > MAXPLAYERS)
            {
                error = "engine graph contains too many Player bindings";
                return false;
            }
            std::unordered_set<std::uint32_t> playerIndices;
            std::unordered_set<std::uint32_t> hudEntityOwners;
            std::uint32_t previousPlayerIndex = 0;
            bool firstPlayerBinding = true;
            for (const Json& binding : payload["player_bindings"])
            {
                if (!binding.is_object()
                    || !binding.contains("player_index")
                    || !binding["player_index"].is_number_unsigned()
                    || !binding.contains("entity_uid")
                    || !binding["entity_uid"].is_number_unsigned()
                    || !binding.contains("map_file")
                    || !binding["map_file"].is_string()
                    || !binding.contains("instance_id")
                    || !binding["instance_id"].is_string()
                    || !binding.contains("world_revision")
                    || !binding["world_revision"].is_number_unsigned()
                    || !binding.contains("control_enabled")
                    || !binding["control_enabled"].is_boolean()
                    || !binding.contains("connected")
                    || !binding["connected"].is_boolean()
                    || !binding.contains("splitscreen")
                    || !binding["splitscreen"].is_boolean()
                    || !binding.contains("last_x")
                    || !binding["last_x"].is_number()
                    || !binding.contains("last_y")
                    || !binding["last_y"].is_number()
                    || (schemaVersion >= 33U
                        && (!binding.contains("hud_callback_state")
                            || !binding["hud_callback_state"].is_object())))
                {
                    error = "engine Player binding record is incomplete or malformed";
                    return false;
                }
                if (schemaVersion >= 33U && binding.size() != 11)
                {
                    error = "engine Player binding contains unknown or missing fields";
                    return false;
                }
                const std::uint64_t index = binding["player_index"].get<std::uint64_t>();
                const std::uint64_t uid = binding["entity_uid"].get<std::uint64_t>();
                const std::string mapFile = binding["map_file"].get<std::string>();
                const std::string instanceId = binding["instance_id"].get<std::string>();
                if (index >= MAXPLAYERS || uid == 0 || uid > UINT32_MAX
                    || entityIds.count(static_cast<std::uint32_t>(uid)) == 0
                    || !playerIndices.insert(static_cast<std::uint32_t>(index)).second
                    || (!firstPlayerBinding && index <= previousPlayerIndex)
                    || mapFile + "#" + instanceId != expectedMapInstance
                    || !WorldInstanceIdentity::isSafeMapFile(mapFile)
                    || WorldInstanceIdentity::canonicalMapFile(mapFile)
                        != WorldInstanceIdentity::canonicalMapFile(
                            payload["map_geometry"]["filename"].get<std::string>())
                    || !std::isfinite(binding["last_x"].get<double>())
                    || !std::isfinite(binding["last_y"].get<double>()))
                {
                    error = "engine Player binding identity or Entity reference is invalid";
                    return false;
                }
                previousPlayerIndex = static_cast<std::uint32_t>(index);
                firstPlayerBinding = false;
                if (entityRecordsByUid.at(static_cast<std::uint32_t>(uid))
                    ->at("behavior") != "player")
                {
                    error = "engine Player binding does not reference a Player behavior Entity";
                    return false;
                }
                if (schemaVersion >= 33U)
                {
                    static constexpr std::array<const char*, 9> hudRoleNames{{
                        "weapon", "arm", "magic_left_hand", "magic_right_hand",
                        "magic_rangefinder", "shield", "additional", "arrow_model",
                        "additional2"
                    }};
                    static constexpr std::array<const char*, 9> hudBehaviors{{
                        "hud_weapon", "hud_arm", "hud_left_hand_magic",
                        "hud_right_hand_magic", "hud_magic_rangefinder", "hud_shield",
                        "hud_additional", "hud_arrow_model", "hud_additional2"
                    }};
                    const Json& hud = binding.at("hud_callback_state");
					const std::uint32_t expectedHudSchema = schemaVersion >= 42U ? 5U
						: schemaVersion >= 35U ? 4U
						: schemaVersion >= 34U ? 3U : 2U;
					const std::size_t expectedHudFieldCount = schemaVersion >= 42U ? 27U
						: schemaVersion >= 35U ? 25U
						: schemaVersion >= 34U ? 24U : 23U;
                    const bool hudIdentityValid = hud.is_object()
                        && hud.size() == expectedHudFieldCount
                        && hud.value("format", std::string{})
                            == "barony-automatia-player-hud-callback-state"
                        && hud.value("schema_version", 0U) == expectedHudSchema
                        && hud.contains("player_slot")
                        && hud["player_slot"].is_number_integer()
                        && hud["player_slot"].get<std::int64_t>()
                            == static_cast<std::int64_t>(index)
                        && hud.contains("entity_uids")
                        && hud["entity_uids"].is_object()
                        && hud["entity_uids"].size() == hudRoleNames.size()
                        && hud.contains("weapon_uid")
                        && hud["weapon_uid"].is_number_unsigned()
                        && hud.contains("arm_uid")
                        && hud["arm_uid"].is_number_unsigned();
                    if (!hudIdentityValid)
                    {
                        error = "engine Player binding has an invalid HUD callback DTO identity or role map";
                        return false;
                    }
                    if (schemaVersion >= 34U)
                    {
                        std::string flailStateError;
                        if (!hud.contains("flail_animation"))
                        {
                            error = "engine Player binding has no flail callback state";
                            return false;
                        }
                        if (!validateHudFlailAnimationState(
                            hud["flail_animation"], flailStateError))
                        {
                            error = "engine Player binding has invalid flail callback state: "
                                + flailStateError;
                            return false;
                        }
                    }
                    if (schemaVersion >= 35U)
                    {
                        std::string bolasStateError;
                        if (!hud.contains("bolas_animation"))
                        {
                            error = "engine Player binding has no bolas callback state";
                            return false;
                        }
                        if (!validateHudBolasAnimationState(
                            hud["bolas_animation"], bolasStateError))
                        {
                            error = "engine Player binding has invalid bolas callback state: "
                                + bolasStateError;
                            return false;
                        }
                    }
                    for (const char* field : {"weapon_switch", "shield_switch",
                        "bow_fire", "bow_is_being_drawn", "audio_channel_neutral",
                        "cast_manager_inactive", "gui_closed"})
                    {
                        if (!hud.contains(field) || !hud[field].is_boolean())
                        {
                            error = std::string("HUD callback boolean field is malformed: ")
                                + field;
                            return false;
                        }
                    }
                    if (!hud["audio_channel_neutral"].get<bool>()
                        || !hud["cast_manager_inactive"].get<bool>()
                        || !hud["gui_closed"].get<bool>()
                        || hud["bow_fire"].get<bool>()
                        || hud["bow_is_being_drawn"].get<bool>())
                    {
                        error = "engine HUD callback DTO requires unsupported process-local audio, cast, GUI, or bow-transition state";
                        return false;
                    }
                    for (const char* field : {"throw_gimp_timer", "pickaxe_gimp_timer",
                        "swap_weapon_gimp_timer", "bow_gimp_timer"})
                    {
                        if (!hud.contains(field) || !hud[field].is_number_integer())
                        {
                            error = std::string("HUD callback timer is malformed: ") + field;
                            return false;
                        }
                        const auto value = hud[field].get<std::int64_t>();
                        if (value < 0 || value > INT32_MAX)
                        {
                            error = std::string("HUD callback timer is out of range: ") + field;
                            return false;
                        }
                    }
                    for (const char* field : {"bow_start_drawing_tick", "bow_draw_base_ticks"})
                    {
                        if (!hud.contains(field) || !hud[field].is_number_unsigned()
                            || hud[field].get<std::uint64_t>() > UINT32_MAX)
                        {
                            error = std::string("HUD callback tick field is malformed: ") + field;
                            return false;
                        }
                    }
					if (hud["bow_draw_base_ticks"].get<std::uint64_t>() == 0)
					{
						error = "HUD callback bow draw duration is zero";
						return false;
					}
					if (schemaVersion >= 42U)
					{
						const std::uint64_t mapWidth = payload["map_geometry"]["width"]
							.get<std::uint64_t>();
						const std::uint64_t mapHeight = payload["map_geometry"]["height"]
							.get<std::uint64_t>();
						for (const auto& coordinate : {
							std::pair<const char*, std::uint64_t>{"ghost_start_room_x", mapWidth},
							std::pair<const char*, std::uint64_t>{"ghost_start_room_y", mapHeight}})
						{
							const char* const field = coordinate.first;
							if (!hud.contains(field) || !hud[field].is_number_integer())
							{
								error = std::string("engine HUD Ghost_t start-room coordinate is malformed: ")
									+ field;
								return false;
							}
							const std::int64_t value = hud[field].get<std::int64_t>();
							if (value < -1 || (value >= 0
								&& static_cast<std::uint64_t>(value) >= coordinate.second))
							{
								error = std::string("engine HUD Ghost_t start-room coordinate is outside map bounds: ")
									+ field;
								return false;
							}
						}
						const bool startRoomXUnset =
							hud["ghost_start_room_x"].get<std::int64_t>() == -1;
						const bool startRoomYUnset =
							hud["ghost_start_room_y"].get<std::int64_t>() == -1;
						if (startRoomXUnset != startRoomYUnset)
						{
							error = "engine HUD Ghost_t start-room coordinates are only partially initialized";
							return false;
						}
					}
					for (const char* field : {"camera_shakex", "camera_shakex2"})
                    {
                        if (!hud.contains(field) || !hud[field].is_number()
                            || !std::isfinite(hud[field].get<double>())
                            || std::abs(hud[field].get<double>())
                                > std::numeric_limits<real_t>::max())
                        {
                            error = std::string("HUD camera shake is malformed: ") + field;
                            return false;
                        }
                    }
                    for (const char* field : {"camera_shakey", "camera_shakey2"})
                    {
                        if (!hud.contains(field) || !hud[field].is_number_integer()
                            || hud[field].get<std::int64_t>() < INT32_MIN
                            || hud[field].get<std::int64_t>() > INT32_MAX)
                        {
                            error = std::string("HUD camera shake is malformed: ") + field;
                            return false;
                        }
                    }
                    std::array<std::uint32_t, hudRoleNames.size()> roleUids{};
                    bool anyHudEntity = false;
                    for (std::size_t role = 0; role < hudRoleNames.size(); ++role)
                    {
                        const char* const roleName = hudRoleNames[role];
                        if (!hud["entity_uids"].contains(roleName)
                            || !hud["entity_uids"][roleName].is_number_unsigned()
                            || hud["entity_uids"][roleName].get<std::uint64_t>() > INT32_MAX)
                        {
                            error = std::string("HUD callback role UID is malformed: ")
                                + roleName;
                            return false;
                        }
                        roleUids[role] = hud["entity_uids"][roleName]
                            .get<std::uint32_t>();
                        anyHudEntity = anyHudEntity || roleUids[role] != 0;
                        if (roleUids[role] == 0) continue;
                        if (!hudEntityOwners.insert(roleUids[role]).second)
                        {
                            error = "HUD callback Entity UID is shared by conflicting Player role ownership";
                            return false;
                        }
                        const auto roleRecordIt = entityRecordsByUid.find(roleUids[role]);
                        if (roleRecordIt == entityRecordsByUid.end())
                        {
                            error = std::string("HUD callback role references a missing Entity: ")
                                + roleName;
                            return false;
                        }
                        const Json& roleRecord = *roleRecordIt->second;
                        const std::size_t slotSkill = role < 2 ? 11 : 2;
                        const Json& roleSkills = roleRecord.at("skills");
                        if (roleRecord.at("behavior") != hudBehaviors[role]
                            || !roleSkills.is_array()
                            || roleSkills.size() != NUMENTITYSKILLS
                            || roleSkills[slotSkill].get<std::int64_t>()
                                != static_cast<std::int64_t>(index))
                        {
                            error = std::string("HUD callback role has an incorrect callback identity or Player slot: ")
                                + roleName;
                            return false;
                        }
                    }
                    // Resolve the complete role map before validating reciprocal
                    // weapon/arm ownership. HUD weapon/arm use reciprocal parent
                    // UIDs. Other HUD callbacks are directly bound by Player slot
                    // and intentionally have no Entity parent UID.
                    for (std::size_t role = 0; role < hudRoleNames.size(); ++role)
                    {
                        if (roleUids[role] == 0) continue;
                        const std::uint64_t expectedParent = role < 2
                            ? roleUids[1 - role] : 0;
                        const Json& roleRecord = *entityRecordsByUid.at(roleUids[role]);
                        if (roleRecord.at("parent_uid").get<std::uint64_t>()
                            != expectedParent)
                        {
                            error = std::string("HUD callback role has a broken owner or reciprocal reference: ")
                                + hudRoleNames[role] + " (entity UID "
                                + std::to_string(roleUids[role]) + ", parent UID "
                                + std::to_string(roleRecord.at("parent_uid")
                                    .get<std::uint64_t>()) + ", expected parent UID "
                                + std::to_string(expectedParent) + ")";
                            return false;
                        }
                    }
                    if ((roleUids[0] == 0) != (roleUids[1] == 0)
                        || (hud["weapon_uid"].get<std::uint64_t>() != roleUids[0])
                        || (hud["arm_uid"].get<std::uint64_t>() != roleUids[1])
                        || (anyHudEntity && std::any_of(roleUids.begin(),
                            roleUids.end(), [](std::uint32_t value) { return value == 0; })))
                    {
                        error = "HUD callback DTO has incomplete, missing, or conflicting role references";
                        return false;
                    }
                }
            }
            static constexpr std::array<const char*, 9> serializedHudBehaviors{{
                "hud_weapon", "hud_arm", "hud_left_hand_magic",
                "hud_right_hand_magic", "hud_magic_rangefinder", "hud_shield",
                "hud_additional", "hud_arrow_model", "hud_additional2"
            }};
            for (const Json& entityRecord : payload["entities"])
            {
                const std::string behavior = entityRecord.at("behavior")
                    .get<std::string>();
                if (std::find(serializedHudBehaviors.begin(),
                    serializedHudBehaviors.end(), behavior)
                    == serializedHudBehaviors.end())
                {
                    continue;
                }
                const std::uint32_t uid = entityRecord.at("runtime_uid")
                    .get<std::uint32_t>();
                if (hudEntityOwners.count(uid) == 0)
                {
                    error = "HUD callback Entity has no Player binding role owner (runtime UID "
                        + std::to_string(uid) + ")";
                    return false;
                }
            }
        }
        for (const Json& record : payload["entities"])
        {
			if (record.at("behavior") != "player_nametag_slot0")
			{
				continue;
			}
			const std::uint64_t parentUid =
				record.at("parent_uid").get<std::uint64_t>();
			const bool slotZeroBound = payload.contains("player_bindings")
				&& std::any_of(payload["player_bindings"].begin(),
					payload["player_bindings"].end(),
					[parentUid](const Json& binding) {
						return binding.value("player_index", MAXPLAYERS) == 0
							&& binding.value("entity_uid", 0ULL) == parentUid;
					});
			if (!slotZeroBound)
			{
				error = "primary Player nametag parent is not the captured slot-0 Player binding";
				return false;
			}
        }
        for (const Json& record : payload["entities"])
        {
			if (record.at("behavior") != "magic_light_ball_flicker_on"
				&& record.at("behavior") != "magic_light_ball_flicker_off")
			{
				continue;
			}
			const std::uint64_t casterUid =
				record.at("parent_uid").get<std::uint64_t>();
			const bool slotZeroBound = payload.contains("player_bindings")
				&& std::any_of(payload["player_bindings"].begin(),
					payload["player_bindings"].end(),
					[casterUid](const Json& binding) {
						return binding.value("player_index", MAXPLAYERS) == 0
							&& binding.value("entity_uid", 0ULL) == casterUid;
					});
			if (!slotZeroBound)
			{
				error = "actMagiclightBall caster UID is not the captured slot-0 Player binding";
				return false;
			}
        }
        for (const Json& record : payload["entities"])
        {
            if (record.at("behavior") == "player")
            {
                const auto uid = record.at("runtime_uid").get<std::uint32_t>();
                const bool hasPlayerBinding = payload.contains("player_bindings")
                    && std::any_of(payload["player_bindings"].begin(),
                        payload["player_bindings"].end(), [uid](const Json& binding) {
                            return binding.value("entity_uid", 0U) == uid;
                        });
                if (!hasPlayerBinding)
                {
                    error = "engine Player behavior Entity has no validated Player binding";
                    return false;
                }
            }
        }
        entityRecords.assign(payload["entities"].begin(), payload["entities"].end());
        std::sort(entityRecords.begin(), entityRecords.end(),
            [](const Json& left, const Json& right) {
                return left.at("registration_order").get<std::uint64_t>()
                    < right.at("registration_order").get<std::uint64_t>();
            });
        itemRecords.assign(payload["inventory"]["items"].begin(),
            payload["inventory"]["items"].end());
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        error = "engine object graph validation failed: "
            + std::string(exception.what());
        return false;
    }
}
}

namespace
{
enum PlayerHudEntityRole : std::size_t
{
	HUD_WEAPON_ROLE = 0,
	HUD_ARM_ROLE,
	HUD_MAGIC_LEFT_HAND_ROLE,
	HUD_MAGIC_RIGHT_HAND_ROLE,
	HUD_MAGIC_RANGEFINDER_ROLE,
	HUD_SHIELD_ROLE,
	HUD_ADDITIONAL_ROLE,
	HUD_ARROW_MODEL_ROLE,
	HUD_ADDITIONAL2_ROLE,
	HUD_ENTITY_ROLE_COUNT
};

constexpr std::array<const char*, HUD_ENTITY_ROLE_COUNT> kPlayerHudRoleNames{{
	"weapon", "arm", "magic_left_hand", "magic_right_hand",
	"magic_rangefinder", "shield", "additional", "arrow_model",
	"additional2"
}};

struct PlayerHudEntityUids
{
	std::array<std::uint32_t, HUD_ENTITY_ROLE_COUNT> values{};
	bool hasAnyCallback = false;
};

bool playerHasUncapturedGuiState(const Player& player, const int slot)
{
	const auto* const uiInteraction = inputs.getUIInteraction(slot);
	return player.gui_mode != GUI_MODE_NONE
		|| player.GUI.activeModule != Player::GUI_t::MODULE_NONE
		|| player.GUI.previousModule != Player::GUI_t::MODULE_NONE
		|| player.GUI.hoveringButtonModule != Player::GUI_t::MODULE_NONE
		|| player.inventoryUI.cursor.queuedModule != Player::GUI_t::MODULE_NONE
		|| player.inventoryUI.cursor.queuedFrameToWarpTo != nullptr
		|| player.GUI.dropdownMenu.bOpen
		|| player.GUI.dropdownMenu.bClosedThisTick
		|| player.hud.statusFxFocusedWindowActive
		|| !uiInteraction
		|| uiInteraction->itemMenuOpen
		|| uiInteraction->selectedItem
		|| uiInteraction->selectedItemFromHotbar != -1
		|| uiInteraction->selectedItemFromChest != 0
		|| uiInteraction->toggleclick
		|| player.inventoryUI.spellPanel.bOpen
		|| player.inventoryUI.chestGUI.bOpen
		|| player.shopGUI.bOpen
		|| player.bookGUI.bBookOpen
		|| player.signGUI.bSignOpen
		|| player.skillSheet.bSkillSheetOpen
		|| GenericGUI[slot].isGUIOpen();
}

bool playerHasUncapturedAppraisalProgress(const Player& player)
{
	const auto& appraisal = player.inventoryUI.appraisal;
	if (appraisal.timer > 0 || appraisal.current_item != 0
		|| !appraisal.appraisalProgressionItems.empty())
	{
		return true;
	}
	for (const auto& notification : appraisal.itemsToNotify)
	{
		// WAITING_TO_HOVER is reconstructible from the captured Item::notifyIcon
		// flag. Hovered/removal states carry interaction history that the item
		// snapshot alone cannot reproduce.
		if (notification.second != Player::Inventory_t::Appraisal_t::NOTIFY_ITEM_WAITING_TO_HOVER)
		{
			return true;
		}
	}
	return false;
}

const char* uncapturedPlayerMagicStateField(const Player& player)
{
	const auto& magic = player.magic;
	if (magic.selectedSpell()) return "selected spell";
	if (magic.quickCastSpell()) return "quick-cast spell";
	if (magic.quickCastTome() != 0) return "quick-cast tome UID";
	for (const spell_t* alternate : magic.selected_spell_alternate)
	{
		if (alternate) return "alternate selected spell";
	}
	if (magic.selected_spell_last_appearance != -1)
	{
		return "selected spell appearance";
	}
	if (magic.spellList.first || magic.spellList.last || magic.spellList.size != 0)
	{
		return "learned spell list";
	}
	if (magic.bHasUnreadNewSpell) return "unread new-spell flag";
	if (magic.noManaFeedbackTicks != 0) return "no-mana feedback timer";
	if (magic.noManaProcessedOnTick != 0) return "no-mana processed tick";
	if (magic.spellbookUidFromHotbarSlot != 0) return "pending spellbook UID";
	if (magic.telekinesisTarget != 0) return "telekinesis target UID";
	if (!player.mechanics.learnedSpells.empty()) return "learned-spell history";
	return nullptr;
}

const char* uncapturedPlayerMechanicsStateField(const Player& player)
{
	if (player.mechanics.previouslyLevitating)
	{
		return "previous levitation transition";
	}
	if (player.mechanics.donationRevealedOnFloor != 0)
	{
		return "donation reward UID reservation";
	}
	if (!player.mechanics.pendingDucks.empty())
	{
		return "pending hermit-duck world spawns";
	}
	if (!player.mechanics.ducksInARow.empty())
	{
		return "hermit-duck streak ownership";
	}
	if (player.mechanics.numFishingCaught != 0)
	{
		return "duck fishing catch count";
	}
	for (const auto& spellbookProgress : player.mechanics.favoriteBooksAchievement)
	{
		if (spellbookProgress.second != 0)
		{
			return "favorite spellbook achievement progress";
		}
	}
	if (player.mechanics.defendTicks != 0)
	{
		return "shield-defense perfect-block timestamp";
	}
	if (player.mechanics.fociHolyChargeTime != 0)
	{
		return "holy foci pending charge";
	}
	if (player.mechanics.fociDarkChargeTime != 0)
	{
		return "dark foci pending charge";
	}
	if (player.mechanics.lastFociHeldType != 0)
	{
		return "last held foci type";
	}
	for (const auto& rngCounter : player.mechanics.escalatingRngRolls)
	{
		if (rngCounter.second != 0)
		{
			return "general escalating RNG pity counter";
		}
	}
	for (const auto& degradeCounter : player.mechanics.itemDegradeRng)
	{
		if (degradeCounter.second != 0)
		{
			return "item degradation counter";
		}
	}
	for (const auto& enemyCounter : player.mechanics.enemyRaisedBlockingAgainst)
	{
		if (enemyCounter.second != 0)
		{
			return "per-attacker blocking training state";
		}
	}
	for (const auto& enemyCounter : player.mechanics.enemyRaisedStealthAgainst)
	{
		if (enemyCounter.second != 0)
		{
			return "per-attacker stealth training state";
		}
	}
	if (player.mechanics.ensemblePlaying != -1)
	{
		return "active ensemble instrument";
	}
	if (player.mechanics.ensembleRequireRecast)
	{
		return "ensemble instrument recast state";
	}
	if (player.mechanics.ensembleTakenInitialMP)
	{
		return "ensemble instrument initial mana payment";
	}
	// The low seven bits encode the Player slot; the remaining bits carry
	// instrument/effect state consumed by ensemble music synchronization.
	if ((player.mechanics.ensembleDataUpdate & ~static_cast<Uint32>(0x7F)) != 0)
	{
		return "active ensemble music update payload";
	}
	if (player.mechanics.gremlinBreakableCounter != 0)
	{
		return "Gremlin breakable progress counter";
	}
	if (!player.mechanics.targetsRefuseCompel.empty())
	{
		return "Command refusal target UID history";
	}
	for (const auto& compelledSource : player.mechanics.targetsCompelled)
	{
		for (const auto& compelledTarget : compelledSource.second)
		{
			if ((::ticks - compelledTarget.second) < 30 * TICKS_PER_SECOND)
			{
				return "active Command compelled target history";
			}
		}
	}
	return nullptr;
}

const char* uncapturedPlayerMovementStateField(const Player& player)
{
	const auto& movement = player.movement;
	if (movement.monsterEmoteGimpTimer != 0)
	{
		return "monster-emote cooldown";
	}
	if (movement.selectedEntityGimpTimer != 0)
	{
		return "held-use selected-entity throttle";
	}
	if (movement.insectoidLevitating)
	{
		return "insectoid levitation animation transition";
	}
	return nullptr;
}

const char* uncapturedPlayerChatStateField(const Player& player)
{
	if (command)
	{
		return "active chat or command text entry";
	}
	if (player.messageZone.chatChannel != AutomatiaPartyChat::Channel::Global)
	{
		return "non-global chat routing channel";
	}
	if (player.messageZone.chatChannelSelectorActive)
	{
		return "chat channel selector cursor transition";
	}
	return nullptr;
}

const char* uncapturedPlayerDialogueStateField(const Player& player)
{
	const auto& worldDialogue = player.worldUI.worldTooltipDialogue;
	const auto& dialogue = worldDialogue.playerDialogue;
	if (dialogue.customChoiceActive)
	{
		return "active custom dialogue choice UI";
	}
	if (customDialogueHasPendingChoiceForPlayer(player.getPlayerNum()))
	{
		return "pending authoritative custom dialogue choice";
	}
	if (dialogue.init || dialogue.active || dialogue.draw || dialogue.alpha > 0.0)
	{
		return "active or transitioning Player dialogue presentation";
	}
	if (!worldDialogue.sharedDialogues.empty())
	{
		return "retained shared Player dialogue state";
	}
	return nullptr;
}

const char* uncapturedPlayerWorldTooltipStateField(const Player& player)
{
	const auto& worldUI = player.worldUI;
	if (worldUI.gimpDisplayTimer != 0)
	{
		return "world-tooltip redisplay cooldown";
	}
	if (worldUI.bTooltipInView || worldUI.uidForActiveTooltip != 0)
	{
		return "active world-tooltip target and Use interaction mode";
	}
	if (worldUI.tooltipView == Player::WorldUI_t::TOOLTIP_VIEW_LOCKED
		&& !worldUI.tooltipsInRange.empty())
	{
		return "locked world-tooltip selection and cycle order";
	}
	return nullptr;
}

const char* uncapturedPlayerHotbarStateField(const Player& player)
{
	if (player.hotbar.faceMenuButtonHeld != Player::Hotbar_t::GROUP_NONE)
	{
		return "held face-button hotbar group";
	}
	return nullptr;
}

const char* uncapturedPlayerPaperDollStateField(const Player& player)
{
	if (!player.paperDoll.enabled)
	{
		return "disabled PaperDoll inventory mode";
	}
	return nullptr;
}

const char* uncapturedPlayerGhostStateField(const Player& player)
{
	return player.ghost.firstUncapturedRuntimeStateField();
}

bool collectPlayerHudCallbackUids(
	const Player& player,
	const map_t& ownerMap,
	PlayerHudEntityUids& result,
	std::string& error,
	const bool requireBoundAliases = true)
{
	result = {};
	const int slot = player.getPlayerNum();
	if (slot < 0 || slot >= MAXPLAYERS)
	{
		error = "HUD callback DTO has an invalid Player slot";
		return false;
	}
	if (!ownerMap.entities || ownerMap.entities->size > MAX_GRAPH_ENTITIES
		|| ((ownerMap.entities->size == 0)
			!= (ownerMap.entities->first == nullptr))
		|| ((ownerMap.entities->size == 0)
			!= (ownerMap.entities->last == nullptr)))
	{
		error = "HUD callback DTO has no bounded owning Entity list";
		return false;
	}
	std::uint32_t playerEntityUid = 0;
	if (player.entity)
	{
		for (const node_t* node = ownerMap.entities->first; node; node = node->next)
		{
			if (node->element != player.entity) continue;
			const auto* const entity = static_cast<const Entity*>(node->element);
			if (node->list != ownerMap.entities || entity->mynode != node
				|| entity->behavior != &actPlayer || entity->skill[2] != slot
				|| entity->getUID() == 0
				|| entity->getUID() > static_cast<Uint32>(INT32_MAX))
			{
				error = "HUD callback DTO Player Entity ownership or slot is invalid";
				return false;
			}
			playerEntityUid = entity->getUID();
			break;
		}
		if (playerEntityUid == 0)
		{
			error = "HUD callback DTO Player Entity is not registered to its owning map";
			return false;
		}
	}
	std::size_t visited = 0;
	const node_t* previous = nullptr;
	for (const node_t* node = ownerMap.entities->first; node; node = node->next)
	{
		if (++visited > ownerMap.entities->size || node->prev != previous
			|| node->list != ownerMap.entities || !node->element)
		{
			error = "HUD callback DTO cannot validate a malformed owning Entity list";
			return false;
		}
		const auto* const entity = static_cast<const Entity*>(node->element);
		previous = node;
		std::size_t role = HUD_ENTITY_ROLE_COUNT;
		int callbackSlot = -1;
		if (entity->behavior == &actHudWeapon)
		{
			role = HUD_WEAPON_ROLE;
			callbackSlot = entity->skill[11];
		}
		else if (entity->behavior == &actHudArm)
		{
			role = HUD_ARM_ROLE;
			callbackSlot = entity->skill[11];
		}
		else if (entity->behavior == &actLeftHandMagic)
		{
			role = HUD_MAGIC_LEFT_HAND_ROLE;
			callbackSlot = entity->skill[2];
		}
		else if (entity->behavior == &actRightHandMagic)
		{
			role = HUD_MAGIC_RIGHT_HAND_ROLE;
			callbackSlot = entity->skill[2];
		}
		else if (entity->behavior == &actMagicRangefinder)
		{
			// UID -3 rangefinder siblings with skill[12] 1..4 are the separately
			// modeled Path preview objects, not Player::HUD.magicRangefinder.
			if (entity->getUID() == static_cast<Uint32>(-3)
				&& entity->skill[12] >= 1 && entity->skill[12] <= 4)
			{
				continue;
			}
			role = HUD_MAGIC_RANGEFINDER_ROLE;
			callbackSlot = entity->skill[2];
		}
		else if (entity->behavior == &actHudShield)
		{
			role = HUD_SHIELD_ROLE;
			callbackSlot = entity->skill[2];
		}
		else if (entity->behavior == &actHudAdditional)
		{
			role = HUD_ADDITIONAL_ROLE;
			callbackSlot = entity->skill[2];
		}
		else if (entity->behavior == &actHudArrowModel)
		{
			role = HUD_ARROW_MODEL_ROLE;
			callbackSlot = entity->skill[2];
		}
		else if (entity->behavior == &actHudAdditional2)
		{
			role = HUD_ADDITIONAL2_ROLE;
			callbackSlot = entity->skill[2];
		}
		if (role == HUD_ENTITY_ROLE_COUNT)
		{
			continue;
		}
		const bool directPlayerSlotRole = role != HUD_WEAPON_ROLE
			&& role != HUD_ARM_ROLE;
		if (directPlayerSlotRole && entity->parent != 0)
		{
			error = "HUD callback companion must use its Player-slot binding without an Entity parent UID ("
				+ std::string(kPlayerHudRoleNames[role]) + ", runtime UID "
				+ std::to_string(entity->getUID()) + ")";
			return false;
		}
		if (callbackSlot < 0 || callbackSlot >= MAXPLAYERS)
		{
			error = "HUD callback entity has an invalid Player slot (runtime UID "
				+ std::to_string(entity->getUID()) + ")";
			return false;
		}
		if (callbackSlot != slot)
		{
			continue;
		}
		result.hasAnyCallback = true;
		if (entity->getUID() == 0
			|| entity->getUID() > static_cast<Uint32>(INT32_MAX)
			|| (result.values[role] != 0
				&& result.values[role] != entity->getUID()))
		{
			error = "HUD callback DTO has duplicate or invalid ownership for role "
				+ std::string(kPlayerHudRoleNames[role]);
			return false;
		}
		result.values[role] = entity->getUID();
		if (role == HUD_WEAPON_ROLE || role == HUD_ARM_ROLE)
		{
			if (entity->parent == 0 || entity->parent > INT32_MAX)
			{
				error = "HUD weapon/arm callback has an invalid reciprocal parent UID";
				return false;
			}
		}
		else if (playerEntityUid == 0)
		{
			error = "HUD callback companion "
				+ std::string(kPlayerHudRoleNames[role])
				+ " has no registered Player slot owner";
			return false;
		}
	}
	if (visited != ownerMap.entities->size || previous != ownerMap.entities->last)
	{
		error = "HUD callback DTO Entity list size or tail is inconsistent";
		return false;
	}
	const std::uint32_t weaponUid = result.values[HUD_WEAPON_ROLE];
	const std::uint32_t armUid = result.values[HUD_ARM_ROLE];
	if ((weaponUid == 0) != (armUid == 0))
	{
		error = "HUD callback DTO has an incomplete weapon/arm pair";
		return false;
	}
	if (weaponUid != 0)
	{
		const auto weaponNode = ownerMap.entities_map.find(
			static_cast<Sint32>(weaponUid));
		const auto armNode = ownerMap.entities_map.find(static_cast<Sint32>(armUid));
		if (weaponNode == ownerMap.entities_map.end() || !weaponNode->second
			|| armNode == ownerMap.entities_map.end() || !armNode->second
			|| weaponNode->second->list != ownerMap.entities
			|| armNode->second->list != ownerMap.entities
			|| !weaponNode->second->element || !armNode->second->element)
		{
			error = "HUD callback weapon/arm pair is absent from the map registry";
			return false;
		}
		const auto* const weapon = static_cast<const Entity*>(weaponNode->second->element);
		const auto* const arm = static_cast<const Entity*>(armNode->second->element);
		if (weapon == arm || weapon->behavior != &actHudWeapon
			|| arm->behavior != &actHudArm || weapon->skill[11] != slot
			|| arm->skill[11] != slot || weapon->parent != armUid
			|| arm->parent != weaponUid || weapon->mynode != weaponNode->second
			|| arm->mynode != armNode->second)
		{
			error = "HUD callback weapon/arm UIDs do not form one reciprocal slot-owned pair";
			return false;
		}
	}
	const auto aliasMatches = [&ownerMap, requireBoundAliases](
		const Entity* alias, const std::uint32_t uid) {
		if (uid == 0) return alias == nullptr;
		if (!alias && !requireBoundAliases) return true;
		const auto found = ownerMap.entities_map.find(static_cast<Sint32>(uid));
		return alias && found != ownerMap.entities_map.end() && found->second
			&& found->second->list == ownerMap.entities
			&& found->second->element == alias;
	};
	if (!aliasMatches(player.hud.weapon, weaponUid)
		|| !aliasMatches(player.hud.arm, armUid)
		|| !aliasMatches(player.hud.magicLeftHand,
			result.values[HUD_MAGIC_LEFT_HAND_ROLE])
		|| !aliasMatches(player.hud.magicRightHand,
			result.values[HUD_MAGIC_RIGHT_HAND_ROLE])
		|| !aliasMatches(player.hud.magicRangefinder,
			result.values[HUD_MAGIC_RANGEFINDER_ROLE]))
	{
		error = "Player::HUD aliases disagree with the registered callback-role UID set";
		return false;
	}
	if (playerEntityUid == 0)
	{
		for (std::size_t role = HUD_MAGIC_LEFT_HAND_ROLE;
			role < HUD_ENTITY_ROLE_COUNT; ++role)
		{
			if (result.values[role] != 0)
			{
				error = "HUD callback companion requires a registered Player Entity owner";
				return false;
			}
		}
	}
	else if (result.hasAnyCallback)
	{
		for (std::size_t role = 0; role < HUD_ENTITY_ROLE_COUNT; ++role)
		{
			if (result.values[role] == 0)
			{
				error = "initialized local HUD callback roster is incomplete at role "
					+ std::string(kPlayerHudRoleNames[role]);
				return false;
			}
		}
	}
	return true;
}
}

bool capturePlayerHudCallbackState(
    const Player& player,
    const map_t& ownerMap,
    Json& state,
    std::string& error,
    const cameravars_t* stagedCamera)
{
    state = Json::object();
    const int slot = player.getPlayerNum();
	if (slot < 0 || slot >= MAXPLAYERS || !ownerMap.entities)
	{
		error = "HUD callback state has an invalid Player slot or no owning Entity list";
		return false;
	}
	PlayerHudEntityUids entityUids;
	if (!collectPlayerHudCallbackUids(player, ownerMap, entityUids, error))
	{
		return false;
	}
    const auto& cast = cast_animation[slot];
    if (cast.active || cast.active_spellbook || cast.active_magic_grimoire
        || cast.spell)
    {
        error = "HUD callback state has an active or pointer-owned spell-cast manager";
        return false;
    }
	if (playerHasUncapturedGuiState(player, slot))
	{
		error = "HUD callback state depends on Player GUI state that is not captured (open or transient)";
		return false;
	}
	if (playerHasUncapturedAppraisalProgress(player))
	{
		error = "HUD callback state depends on appraisal or item-notification state that is not captured";
		return false;
	}
	if (const char* const missingMagicField = uncapturedPlayerMagicStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player Magic state: ";
		error += missingMagicField;
		return false;
	}
	if (const char* const missingMechanicsField = uncapturedPlayerMechanicsStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player Mechanics state: ";
		error += missingMechanicsField;
		return false;
	}
	if (const char* const missingMovementField = uncapturedPlayerMovementStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player Movement state: ";
		error += missingMovementField;
		return false;
	}
	if (const char* const missingChatField = uncapturedPlayerChatStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player chat state: ";
		error += missingChatField;
		return false;
	}
	if (const char* const missingDialogueField =
		uncapturedPlayerDialogueStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player dialogue state: ";
		error += missingDialogueField;
		return false;
	}
	if (const char* const missingWorldTooltipField =
		uncapturedPlayerWorldTooltipStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player world-tooltip state: ";
		error += missingWorldTooltipField;
		return false;
	}
	if (const char* const missingHotbarField =
		uncapturedPlayerHotbarStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player hotbar state: ";
		error += missingHotbarField;
		return false;
	}
	if (const char* const missingPaperDollField =
		uncapturedPlayerPaperDollStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player PaperDoll state: ";
		error += missingPaperDollField;
		return false;
	}
	if (const char* const missingGhostField = uncapturedPlayerGhostStateField(player))
	{
		error = "HUD callback state depends on uncaptured Player ghost state: ";
		error += missingGhostField;
		return false;
	}
    bool audioChannelNeutral = true;
#ifdef USE_FMOD
    audioChannelNeutral = !player.hud.bowDrawingSoundPlaying
        && player.hud.bowDrawingSoundChannel == nullptr;
#elif defined USE_OPENAL
    audioChannelNeutral = !player.hud.bowDrawingSoundPlaying
        && player.hud.bowDrawingSoundChannel == nullptr;
#endif
    if (!audioChannelNeutral)
    {
        error = "HUD callback state has a process-local bow-draw audio channel";
        return false;
    }
    if (player.hud.bowIsBeingDrawn || player.hud.bowFire)
    {
        error = "HUD callback state is inside a transient bow draw/fire transition";
        return false;
    }

	const auto& camera = stagedCamera ? *stagedCamera : cameravars[slot];
	const auto& flailAnimation = player.hud.flailAnimation;
	const auto& bolasAnimation = player.hud.bolasAnimation;
    state = {
        {"format", "barony-automatia-player-hud-callback-state"},
		{"schema_version", 5},
        {"player_slot", slot},
        {"weapon_uid", entityUids.values[HUD_WEAPON_ROLE]},
        {"arm_uid", entityUids.values[HUD_ARM_ROLE]},
		{"entity_uids", {
			{"weapon", entityUids.values[HUD_WEAPON_ROLE]},
			{"arm", entityUids.values[HUD_ARM_ROLE]},
			{"magic_left_hand", entityUids.values[HUD_MAGIC_LEFT_HAND_ROLE]},
			{"magic_right_hand", entityUids.values[HUD_MAGIC_RIGHT_HAND_ROLE]},
			{"magic_rangefinder", entityUids.values[HUD_MAGIC_RANGEFINDER_ROLE]},
			{"shield", entityUids.values[HUD_SHIELD_ROLE]},
			{"additional", entityUids.values[HUD_ADDITIONAL_ROLE]},
			{"arrow_model", entityUids.values[HUD_ARROW_MODEL_ROLE]},
			{"additional2", entityUids.values[HUD_ADDITIONAL2_ROLE]}
		}},
        {"weapon_switch", player.hud.weaponSwitch},
        {"shield_switch", player.hud.shieldSwitch},
        {"throw_gimp_timer", player.hud.throwGimpTimer},
        {"pickaxe_gimp_timer", player.hud.pickaxeGimpTimer},
        {"swap_weapon_gimp_timer", player.hud.swapWeaponGimpTimer},
        {"bow_gimp_timer", player.hud.bowGimpTimer},
        {"bow_fire", player.hud.bowFire},
        {"bow_is_being_drawn", player.hud.bowIsBeingDrawn},
		{"bow_start_drawing_tick", player.hud.bowStartDrawingTick},
		{"bow_draw_base_ticks", player.hud.bowDrawBaseTicks},
		{"ghost_start_room_x", player.ghost.startRoomX},
		{"ghost_start_room_y", player.ghost.startRoomY},
        {"flail_animation", {
            {"pitch", flailAnimation.pitch},
            {"roll", flailAnimation.roll},
            {"yaw", flailAnimation.yaw},
            {"spin", flailAnimation.spin},
            {"spin2", flailAnimation.spin2},
            {"bounce", flailAnimation.bounce},
            {"roll_spin", flailAnimation.rollSpin},
            {"prev_yaw", flailAnimation.prevYaw},
            {"spin_state", flailAnimation.spinState},
            {"needs_init", flailAnimation.needsInit}
        }},
        {"bolas_animation", {
            {"spin_scale", bolasAnimation.spinScale},
            {"spin_yaw", bolasAnimation.spinYaw}
        }},
        {"audio_channel_neutral", audioChannelNeutral},
        {"cast_manager_inactive", true},
        {"gui_closed", true},
        {"camera_shakex", camera.shakex},
        {"camera_shakex2", camera.shakex2},
        {"camera_shakey", camera.shakey},
        {"camera_shakey2", camera.shakey2}
    };
    if (!validatePlayerHudCallbackState(state, player, ownerMap, error))
    {
        state = Json::object();
        return false;
    }
    error.clear();
    return true;
}

bool validatePlayerHudCallbackState(
    const Json& state,
    const Player& player,
    const map_t& ownerMap,
    std::string& error)
{
	try
	{
		const int expectedSlot = player.getPlayerNum();
		if (expectedSlot < 0 || expectedSlot >= MAXPLAYERS || !ownerMap.entities
			|| !state.is_object()
			|| !state.contains("player_slot") || !state["player_slot"].is_number_integer()
			|| !state.contains("weapon_uid") || !state["weapon_uid"].is_number_unsigned()
			|| !state.contains("arm_uid") || !state["arm_uid"].is_number_unsigned()
			|| !state.contains("entity_uids") || !state["entity_uids"].is_object())
		{
			error = "HUD callback state identity is missing or malformed";
			return false;
		}
		PlayerHudEntityUids liveEntityUids;
		if (!collectPlayerHudCallbackUids(
			player, ownerMap, liveEntityUids, error, false))
		{
			return false;
		}
		const std::int64_t encodedSlot = state["player_slot"].get<std::int64_t>();
		const std::uint64_t weaponUid = state["weapon_uid"].get<std::uint64_t>();
		const std::uint64_t armUid = state["arm_uid"].get<std::uint64_t>();
		if (state.size() != 27 || state["entity_uids"].size() != HUD_ENTITY_ROLE_COUNT
			|| state.value("format", std::string{})
				!= "barony-automatia-player-hud-callback-state"
			|| state.value("schema_version", 0U) != 5U
			|| encodedSlot != expectedSlot || weaponUid > INT32_MAX || armUid > INT32_MAX
			|| ((weaponUid == 0) != (armUid == 0)))
		{
			error = "HUD callback state has an invalid slot, role map, or incomplete weapon/arm pair";
			return false;
		}
		if (!state.contains("flail_animation"))
		{
			error = "HUD callback state is missing flail animation state";
			return false;
		}
		if (!validateHudFlailAnimationState(state["flail_animation"], error))
		{
			return false;
		}
		if (!state.contains("bolas_animation"))
		{
			error = "HUD callback state is missing bolas animation state";
			return false;
		}
		if (!validateHudBolasAnimationState(state["bolas_animation"], error))
		{
			return false;
		}
		for (std::size_t role = 0; role < HUD_ENTITY_ROLE_COUNT; ++role)
		{
			const char* const roleName = kPlayerHudRoleNames[role];
			if (!state["entity_uids"].contains(roleName)
				|| !state["entity_uids"][roleName].is_number_unsigned())
			{
				error = std::string("HUD callback role UID is missing or malformed: ")
					+ roleName;
				return false;
			}
			const std::uint64_t uid =
				state["entity_uids"][roleName].get<std::uint64_t>();
			if (uid > INT32_MAX || uid != liveEntityUids.values[role])
			{
				error = std::string("HUD callback role UID conflicts with its live Entity: ")
					+ roleName;
				return false;
			}
		}
		if (weaponUid != liveEntityUids.values[HUD_WEAPON_ROLE]
			|| armUid != liveEntityUids.values[HUD_ARM_ROLE])
		{
			error = "HUD callback legacy pair fields disagree with the complete role map";
			return false;
		}
        for (const char* field : {"weapon_switch", "shield_switch", "bow_fire",
            "bow_is_being_drawn", "audio_channel_neutral", "cast_manager_inactive",
            "gui_closed"})
        {
            if (!state.contains(field) || !state[field].is_boolean())
            {
                error = std::string("HUD callback boolean state is incomplete: ") + field;
                return false;
            }
        }
        if (!state["audio_channel_neutral"].get<bool>()
            || !state["cast_manager_inactive"].get<bool>()
            || !state["gui_closed"].get<bool>()
            || state["bow_fire"].get<bool>()
            || state["bow_is_being_drawn"].get<bool>())
        {
            error = "HUD callback state requires unreconstructed audio, cast, or GUI resources";
            return false;
        }
		if (playerHasUncapturedGuiState(player, expectedSlot))
		{
			error = "HUD callback validation refuses Player GUI state that is not captured (open or transient)";
			return false;
		}
		if (playerHasUncapturedAppraisalProgress(player))
		{
			error = "HUD callback validation refuses uncaptured appraisal or item-notification state";
			return false;
		}
		for (const auto& coordinate : {
			std::pair<const char*, unsigned int>{"ghost_start_room_x", ownerMap.width},
			std::pair<const char*, unsigned int>{"ghost_start_room_y", ownerMap.height}})
		{
			const char* const field = coordinate.first;
			if (!state.contains(field) || !state[field].is_number_integer())
			{
				error = std::string("HUD callback Ghost_t start-room coordinate is missing or malformed: ")
					+ field;
				return false;
			}
			const std::int64_t value = state[field].get<std::int64_t>();
			if (value < -1 || (value >= 0
				&& static_cast<std::uint64_t>(value) >= coordinate.second))
			{
				error = std::string("HUD callback Ghost_t start-room coordinate is outside map bounds: ")
					+ field;
				return false;
			}
		}
		const bool startRoomXUnset = state["ghost_start_room_x"].get<std::int64_t>() == -1;
		const bool startRoomYUnset = state["ghost_start_room_y"].get<std::int64_t>() == -1;
		if (startRoomXUnset != startRoomYUnset)
		{
			error = "HUD callback Ghost_t start-room coordinates are only partially initialized";
			return false;
		}
		if (const char* const missingMagicField = uncapturedPlayerMagicStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player Magic state: ";
			error += missingMagicField;
			return false;
		}
		if (const char* const missingMechanicsField = uncapturedPlayerMechanicsStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player Mechanics state: ";
			error += missingMechanicsField;
			return false;
		}
		if (const char* const missingMovementField = uncapturedPlayerMovementStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player Movement state: ";
			error += missingMovementField;
			return false;
		}
		if (const char* const missingChatField = uncapturedPlayerChatStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player chat state: ";
			error += missingChatField;
			return false;
		}
		if (const char* const missingDialogueField =
			uncapturedPlayerDialogueStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player dialogue state: ";
			error += missingDialogueField;
			return false;
		}
		if (const char* const missingWorldTooltipField =
			uncapturedPlayerWorldTooltipStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player world-tooltip state: ";
			error += missingWorldTooltipField;
			return false;
		}
		if (const char* const missingHotbarField =
			uncapturedPlayerHotbarStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player hotbar state: ";
			error += missingHotbarField;
			return false;
		}
		if (const char* const missingPaperDollField =
			uncapturedPlayerPaperDollStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player PaperDoll state: ";
			error += missingPaperDollField;
			return false;
		}
		if (const char* const missingGhostField = uncapturedPlayerGhostStateField(player))
		{
			error = "HUD callback validation refuses uncaptured Player ghost state: ";
			error += missingGhostField;
			return false;
		}
        for (const char* field : {"throw_gimp_timer", "pickaxe_gimp_timer",
            "swap_weapon_gimp_timer", "bow_gimp_timer"})
        {
            if (!state.contains(field) || !state[field].is_number_integer())
            {
                error = std::string("HUD callback timer is incomplete: ") + field;
                return false;
            }
            const auto value = state[field].get<std::int64_t>();
            if (value < 0 || value > INT32_MAX)
            {
                error = std::string("HUD callback timer is outside native bounds: ") + field;
                return false;
            }
        }
        for (const char* field : {"bow_start_drawing_tick", "bow_draw_base_ticks"})
        {
            if (!state.contains(field) || !state[field].is_number_unsigned()
                || state[field].get<std::uint64_t>() > UINT32_MAX)
            {
                error = std::string("HUD callback tick state is incomplete or out of bounds: ") + field;
                return false;
            }
        }
        if (state["bow_draw_base_ticks"].get<std::uint64_t>() == 0)
        {
            error = "HUD callback bow draw duration must be nonzero";
            return false;
        }
        for (const char* field : {"camera_shakex", "camera_shakex2"})
        {
            if (!state.contains(field) || !state[field].is_number()
                || !std::isfinite(state[field].get<double>())
                || std::abs(state[field].get<double>())
                    > std::numeric_limits<real_t>::max())
            {
                error = std::string("HUD callback camera shake is malformed: ") + field;
                return false;
            }
        }
        for (const char* field : {"camera_shakey", "camera_shakey2"})
        {
            if (!state.contains(field) || !state[field].is_number_integer()
                || state[field].get<std::int64_t>() < INT32_MIN
                || state[field].get<std::int64_t>() > INT32_MAX)
            {
                error = std::string("HUD callback camera shake is malformed: ") + field;
                return false;
            }
        }

        const auto resolve = [&ownerMap](const std::uint64_t uid,
            const int slot, Entity*& output)
        {
            output = nullptr;
            if (uid == 0)
            {
                return true;
            }
            const auto found = ownerMap.entities_map.find(static_cast<Sint32>(uid));
            if (found == ownerMap.entities_map.end() || !found->second
                || found->second->list != ownerMap.entities
                || !found->second->element
                || !nodeBelongsToList(ownerMap.entities, found->second))
            {
                return false;
            }
            auto* const candidate = static_cast<Entity*>(found->second->element);
            if (candidate->mynode != found->second || candidate->getUID() != uid
                || candidate->skill[11] != slot)
            {
                return false;
            }
            output = candidate;
            return true;
        };
        Entity* weapon = nullptr;
        Entity* arm = nullptr;
        if (!resolve(weaponUid, expectedSlot, weapon)
            || !resolve(armUid, expectedSlot, arm)
            || ((player.hud.weapon == nullptr) != (player.hud.arm == nullptr))
            || (player.hud.weapon && player.hud.weapon != weapon)
            || (player.hud.arm && player.hud.arm != arm)
            || (weaponUid != 0 && (!weapon || !arm || weapon == arm
                || weapon->behavior != &actHudWeapon || arm->behavior != &actHudArm
                || weapon->parent != armUid || arm->parent != weaponUid)))
        {
            error = "HUD callback weapon/arm UIDs do not resolve to one registered reciprocal pair";
            return false;
        }
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        error = "HUD callback state validation failed: " + std::string(exception.what());
        return false;
    }
}

bool restorePlayerHudCallbackState(
    Player& player,
    const Json& state,
    map_t& ownerMap,
    cameravars_t& stagedCamera,
    std::string& error)
{
	if (const char* const missingMagicField = uncapturedPlayerMagicStateField(player))
	{
		error = "candidate HUD restore refuses uncaptured Player Magic state: ";
		error += missingMagicField;
		return false;
	}
	if (const char* const missingGhostField = uncapturedPlayerGhostStateField(player))
	{
		error = "candidate HUD restore refuses uncaptured Player ghost state: ";
		error += missingGhostField;
		return false;
	}
    if (!validatePlayerHudCallbackState(state, player, ownerMap, error))
    {
        return false;
    }
    const int slot = player.getPlayerNum();
    const auto& cast = cast_animation[slot];
    if (cast.active || cast.active_spellbook || cast.active_magic_grimoire
        || cast.spell || playerHasUncapturedGuiState(player, slot)
		|| playerHasUncapturedAppraisalProgress(player))
    {
        error = "candidate HUD restore conflicts with active cast, uncaptured Player GUI, or appraisal state";
        return false;
    }
    bool candidateAudioNeutral = true;
#ifdef USE_FMOD
    candidateAudioNeutral = !player.hud.bowDrawingSoundPlaying
        && player.hud.bowDrawingSoundChannel == nullptr;
#elif defined USE_OPENAL
    candidateAudioNeutral = !player.hud.bowDrawingSoundPlaying
        && player.hud.bowDrawingSoundChannel == nullptr;
#endif
    if (!candidateAudioNeutral)
    {
        error = "candidate HUD restore refuses to overwrite a process-local audio channel";
        return false;
    }
	Entity* weapon = nullptr;
	Entity* arm = nullptr;
	Entity* magicLeftHand = nullptr;
	Entity* magicRightHand = nullptr;
	Entity* magicRangefinder = nullptr;
	const auto resolve = [&ownerMap](const std::uint32_t uid) -> Entity* {
        if (uid == 0) return nullptr;
        const auto found = ownerMap.entities_map.find(static_cast<Sint32>(uid));
        if (found == ownerMap.entities_map.end() || !found->second
            || found->second->list != ownerMap.entities || !found->second->element
            || !nodeBelongsToList(ownerMap.entities, found->second)) return nullptr;
        auto* const entity = static_cast<Entity*>(found->second->element);
        return entity->mynode == found->second && entity->getUID() == uid
            ? entity : nullptr;
	};
	weapon = resolve(state["weapon_uid"].get<std::uint32_t>());
	arm = resolve(state["arm_uid"].get<std::uint32_t>());
	const Json& entityUids = state["entity_uids"];
	magicLeftHand = resolve(entityUids["magic_left_hand"].get<std::uint32_t>());
	magicRightHand = resolve(entityUids["magic_right_hand"].get<std::uint32_t>());
	magicRangefinder = resolve(entityUids["magic_rangefinder"].get<std::uint32_t>());
	if ((state["weapon_uid"].get<std::uint32_t>() != 0 && (!weapon || !arm))
		|| (player.hud.weapon && player.hud.weapon != weapon)
		|| (player.hud.arm && player.hud.arm != arm)
		|| (entityUids["magic_left_hand"].get<std::uint32_t>() != 0
			&& !magicLeftHand)
		|| (entityUids["magic_right_hand"].get<std::uint32_t>() != 0
			&& !magicRightHand)
		|| (entityUids["magic_rangefinder"].get<std::uint32_t>() != 0
			&& !magicRangefinder)
		|| (player.hud.magicLeftHand && player.hud.magicLeftHand != magicLeftHand)
		|| (player.hud.magicRightHand && player.hud.magicRightHand != magicRightHand)
		|| (player.hud.magicRangefinder
			&& player.hud.magicRangefinder != magicRangefinder))
	{
		error = "candidate HUD aliases conflict with validated candidate-owned callback Entities";
		return false;
	}

	player.hud.weapon = weapon;
	player.hud.arm = arm;
	player.hud.magicLeftHand = magicLeftHand;
	player.hud.magicRightHand = magicRightHand;
	player.hud.magicRangefinder = magicRangefinder;
    player.hud.weaponSwitch = state["weapon_switch"].get<bool>();
    player.hud.shieldSwitch = state["shield_switch"].get<bool>();
    player.hud.throwGimpTimer = state["throw_gimp_timer"].get<Sint32>();
    player.hud.pickaxeGimpTimer = state["pickaxe_gimp_timer"].get<Sint32>();
    player.hud.swapWeaponGimpTimer = state["swap_weapon_gimp_timer"].get<Sint32>();
    player.hud.bowGimpTimer = state["bow_gimp_timer"].get<Sint32>();
    player.hud.bowFire = state["bow_fire"].get<bool>();
    player.hud.bowIsBeingDrawn = state["bow_is_being_drawn"].get<bool>();
	player.hud.bowStartDrawingTick = state["bow_start_drawing_tick"].get<Uint32>();
	player.hud.bowDrawBaseTicks = state["bow_draw_base_ticks"].get<Uint32>();
	player.ghost.startRoomX = state["ghost_start_room_x"].get<int>();
	player.ghost.startRoomY = state["ghost_start_room_y"].get<int>();
	const Json& flailAnimation = state["flail_animation"];
	player.hud.flailAnimation.pitch = flailAnimation["pitch"].get<real_t>();
	player.hud.flailAnimation.roll = flailAnimation["roll"].get<real_t>();
	player.hud.flailAnimation.yaw = flailAnimation["yaw"].get<real_t>();
	player.hud.flailAnimation.spin = flailAnimation["spin"].get<real_t>();
	player.hud.flailAnimation.spin2 = flailAnimation["spin2"].get<real_t>();
	player.hud.flailAnimation.bounce = flailAnimation["bounce"].get<real_t>();
	player.hud.flailAnimation.rollSpin = flailAnimation["roll_spin"].get<real_t>();
	player.hud.flailAnimation.prevYaw = flailAnimation["prev_yaw"].get<real_t>();
	player.hud.flailAnimation.spinState = flailAnimation["spin_state"].get<int>();
	player.hud.flailAnimation.needsInit = flailAnimation["needs_init"].get<bool>();
	const Json& bolasAnimation = state["bolas_animation"];
	player.hud.bolasAnimation.spinScale = bolasAnimation["spin_scale"].get<real_t>();
	player.hud.bolasAnimation.spinYaw = bolasAnimation["spin_yaw"].get<real_t>();
#ifdef USE_FMOD
    player.hud.bowDrawingSoundChannel = nullptr;
    player.hud.bowDrawingSoundPlaying = false;
#elif defined USE_OPENAL
    player.hud.bowDrawingSoundChannel = nullptr;
    player.hud.bowDrawingSoundPlaying = 0;
#endif
    stagedCamera.shakex = state["camera_shakex"].get<real_t>();
    stagedCamera.shakex2 = state["camera_shakex2"].get<real_t>();
    stagedCamera.shakey = state["camera_shakey"].get<Sint32>();
    stagedCamera.shakey2 = state["camera_shakey2"].get<Sint32>();
    error.clear();
    return true;
}

bool captureLiveMapGeometryObservation(
    const map_t& source,
    const std::string& mapInstance,
    Json& geometry,
    std::string& error)
{
    try
    {
        if (!captureMapGeometry(source, geometry, error))
        {
            return false;
        }
        AutomatiaDetachedWorld::LightmapAccumulatorState accumulators;
        if (!captureLightmapAccumulatorState(source, mapInstance, accumulators, error))
        {
            geometry = Json::object();
            return false;
        }
        const std::size_t rawVectorCount = lightmapSize3D(
            static_cast<int>(source.width), static_cast<int>(source.height));
        const std::size_t smoothedVectorCount = lightmapSmoothedSize3D(
            static_cast<int>(source.width), static_cast<int>(source.height));
        Json encodedAccumulators = lightmapAccumulatorStateJson(
            accumulators, rawVectorCount, smoothedVectorCount, error);
        if (!error.empty())
        {
            geometry = Json::object();
            return false;
        }
        geometry["schema_version"] = 4;
        geometry["scope"] = LIGHTMAP_ACCUMULATOR_MAP_GEOMETRY_SCOPE;
        geometry["lightmap_accumulators"] = std::move(encodedAccumulators);
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        error = "live map geometry observation failed: "
            + std::string(exception.what());
        return false;
    }
}

bool captureRegisteredObjectGraph(
    const map_t& ownerMap,
    const std::string& mapInstance,
    const list_t& inventory,
    const std::uint32_t inventoryOwnerEntityUid,
    const std::uint32_t nextEntityUid,
    const std::uint32_t nextItemUid,
	    Json& payload,
		    std::string& error,
		    const Player* isolatedPlayerBinding,
		    const std::vector<const Player*>* isolatedPlayerBindings,
		    const std::vector<const list_t*>* isolatedChannelSpellLists,
		    const std::vector<DeferredRuntimeLightDescriptor>* deferredRuntimeLights,
		const std::vector<const cameravars_t*>* isolatedPlayerCameras,
		const AutomatiaDetachedWorld::LightmapAccumulatorState*
			isolatedLightmapAccumulators)
{
    try
    {
        if (isolatedPlayerBinding && isolatedPlayerBindings)
        {
            error = "live runtime graph received conflicting isolated Player binding modes";
            return false;
        }
        if (isolatedChannelSpellLists
            && isolatedChannelSpellLists->size() != MAXPLAYERS)
        {
            error = "live runtime graph received an incomplete candidate channel-Spell slot vector";
            return false;
        }
        if (isolatedPlayerCameras
            && isolatedPlayerCameras->size() != MAXPLAYERS)
        {
            error = "live runtime graph received an incomplete isolated Player camera vector";
            return false;
        }
		std::unordered_map<std::uint32_t, const Json*> deferredRuntimeLightByOwner;
		if (deferredRuntimeLights)
		{
			deferredRuntimeLightByOwner.reserve(deferredRuntimeLights->size());
			for (const auto& descriptor : *deferredRuntimeLights)
			{
				if (descriptor.ownerEntityUid == 0 || !descriptor.value.is_object()
					|| !descriptor.value.contains("owner_uid")
					|| descriptor.value["owner_uid"] != descriptor.ownerEntityUid
					|| !deferredRuntimeLightByOwner.emplace(
						descriptor.ownerEntityUid, &descriptor.value).second)
				{
					error = "candidate deferred runtime Light descriptors have invalid or duplicate ownership";
					return false;
				}
			}
		}
		std::unordered_set<std::uint32_t> usedDeferredRuntimeLightOwners;
        if (mapInstance.empty() || !ownerMap.entities
            || nextEntityUid == 0 || nextItemUid == 0
            || ownerMap.entities->size == 0
            || ownerMap.entities->size > MAX_GRAPH_ENTITIES
            || inventory.size > MAX_GRAPH_ITEMS)
        {
            error = "live runtime graph has invalid ownership, bounds, or allocator state";
            return false;
        }
        std::unordered_map<std::uint32_t, const Entity*> entityByUid;
        std::unordered_set<const Entity*> registeredEntityPointers;
        std::unordered_set<std::uint32_t> uniqueRuntimeUids;
        std::vector<const Entity*> ordered;
        ordered.reserve(ownerMap.entities->size);
        Json entities = Json::array();
        for (node_t* node = ownerMap.entities->first; node; node = node->next)
        {
            const Entity* entity = static_cast<const Entity*>(node->element);
            if (!nodeIsRegisteredEntity(ownerMap, node, entity)
                || entity->getUID() == 0
                || (entity->getUID() != static_cast<Uint32>(-3)
                    && entity->getUID() > static_cast<Uint32>(
                        std::numeric_limits<Sint32>::max()))
                || !validFloor(ownerMap, entity->playableFloor))
            {
                error = "live entity is not uniquely registered to its map/floor";
                return false;
            }
            const bool sharedSentinel =
                entity->getUID() == static_cast<Uint32>(-3);
            const bool firstUidInstance = uniqueRuntimeUids.insert(
                entity->getUID()).second;
            if (!firstUidInstance && !sharedSentinel)
            {
                error = "live entity runtime UID is duplicated";
                return false;
            }
            if (firstUidInstance)
            {
                entityByUid.emplace(entity->getUID(), entity);
            }
            registeredEntityPointers.insert(entity);
            ordered.push_back(entity);
        }
        if (ownerMap.entities_map.size() != uniqueRuntimeUids.size())
        {
            error = "live runtime map registry does not match its unique UID set";
            return false;
        }
        if (entityByUid.count(inventoryOwnerEntityUid) == 0)
        {
            error = "live inventory owner is not in the registered entity graph";
            return false;
        }
        std::array<std::uint32_t, MAXPLAYERS> playerEntityUidBySlot{};
        if (isolatedPlayerBinding || isolatedPlayerBindings)
        {
            const auto bindPlayer = [&registeredEntityPointers,
                &playerEntityUidBySlot, &error](const Player* player) {
                if (!player || !player->entity
                    || player->getPlayerNum() < 0
                    || player->getPlayerNum() >= MAXPLAYERS
                    || registeredEntityPointers.count(player->entity) == 0)
                {
                    error = "isolated Player binding cannot own a channel-Spell slot";
                    return false;
                }
                std::uint32_t& entityUid = playerEntityUidBySlot[
                    static_cast<std::size_t>(player->getPlayerNum())];
                if (entityUid != 0 && entityUid != player->entity->getUID())
                {
                    error = "runtime graph contains duplicate isolated Player slots";
                    return false;
                }
                entityUid = player->entity->getUID();
                return true;
            };
            if (isolatedPlayerBinding && !bindPlayer(isolatedPlayerBinding))
            {
                return false;
            }
            if (isolatedPlayerBindings)
            {
                for (const Player* player : *isolatedPlayerBindings)
                {
                    if (!bindPlayer(player)) return false;
                }
            }
        }
        else
        {
            for (const Entity* entity : ordered)
            {
                if (entity->behavior != &actPlayer
                    || entity->skill[2] < 0 || entity->skill[2] >= MAXPLAYERS)
                {
                    continue;
                }
                const std::size_t slot = static_cast<std::size_t>(entity->skill[2]);
                if (playerEntityUidBySlot[slot] != 0
                    && playerEntityUidBySlot[slot] != entity->getUID())
                {
                    error = "live runtime graph contains multiple Player Entities for one slot";
                    return false;
                }
                playerEntityUidBySlot[slot] = entity->getUID();
            }
        }
        std::array<const list_t*, MAXPLAYERS> channelLists{};
        std::unordered_map<const spell_t*, std::pair<std::uint32_t, std::uint32_t>>
            channelSpellIndex;
        std::unordered_set<const spell_t*> usedChannelSpellChildren;
        for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
        {
            const list_t* const list = isolatedChannelSpellLists
                ? (*isolatedChannelSpellLists)[slot] : &channeledSpells[slot];
            channelLists[slot] = list;
            if (!list)
            {
                error = "runtime graph channel-Spell slot has no list owner";
                return false;
            }
            if (list->size > 128
                || ((list->size == 0) != (list->first == nullptr))
                || ((list->size == 0) != (list->last == nullptr)))
            {
                error = "runtime graph channel-Spell list has invalid bounds or endpoints";
                return false;
            }
            const node_t* previous = nullptr;
            const node_t* node = list->first;
            std::size_t index = 0;
            while (node && index < list->size)
            {
                if (node->prev != previous || node->list != list
                    || node->deconstructor != &emptyDeconstructor
                    || node->size != sizeof(spell_t) || !node->element)
                {
                    error = "runtime graph channel-Spell alias has invalid callback or list ownership";
                    return false;
                }
                const auto* const spell = static_cast<const spell_t*>(node->element);
                if (playerEntityUidBySlot[slot] == 0
                    || spell->caster != playerEntityUidBySlot[slot]
                    || spell->sustain_node != node
                    || spell->magic_effects_node != nullptr
                    || !spell_isChanneled(const_cast<spell_t*>(spell))
                    || !channelSpellIndex.emplace(spell, std::make_pair(
                        static_cast<std::uint32_t>(slot),
                        static_cast<std::uint32_t>(index))).second)
                {
                    error = "runtime graph channel-Spell alias lacks its active caster or exact Entity-child ownership";
                    return false;
                }
                previous = node;
                node = node->next;
                ++index;
            }
            if (node || index != list->size || previous != list->last)
            {
                error = "runtime graph channel-Spell list has inconsistent size or tail";
                return false;
            }
        }
        std::unordered_map<const Entity*, std::size_t> worldUIOrderByEntity;
        Json worldUITooltips = Json::array();
        if (ownerMap.worldUI)
        {
            std::size_t worldUIOrder = 0;
            const node_t* previousWorldUINode = nullptr;
            for (node_t* node = ownerMap.worldUI->first; node;
                node = node->next, ++worldUIOrder)
            {
                const Entity* entity = static_cast<const Entity*>(node->element);
                if (node->prev != previousWorldUINode
                    || node->list != ownerMap.worldUI || !entity)
                {
                    error = "live Entity world-UI list has invalid links or a null owner";
                    return false;
                }
                if (registeredEntityPointers.count(entity) != 0)
                {
                    if (entity->mynode == node || entity->myWorldUIListNode != node
                        || node->deconstructor != &emptyDeconstructor
                        || node->size != sizeof(Entity)
                        || !nodeBelongsToList(ownerMap.entities, entity->mynode)
                        || entity->mynode->element != entity
                        || !worldUIOrderByEntity.emplace(entity, worldUIOrder).second)
                    {
                        error = "live map Entity world-UI alias has invalid ownership or duplicate registration";
                        return false;
                    }
                }
                else
                {
                    const auto parent = entityByUid.find(entity->parent);
                    const bool supportedDisabledTooltip = entity->mynode == node
                        && entity->myWorldUIListNode == nullptr
                        && node->deconstructor == &entityDeconstructor
                        && node->size == sizeof(Entity)
                        && entity->getUID() == static_cast<Uint32>(-20)
                        && entity->persistentID == 0
                        && entity->sprite == -1
                        && entity->behavior == &actSpriteWorldTooltip
                        && entity->parent != 0 && parent != entityByUid.end()
                        && entity->worldTooltipActive == 0
                        && entity->worldTooltipPlayer >= 0
                        && entity->worldTooltipPlayer < MAXPLAYERS
                        && playerEntityUidBySlot[entity->worldTooltipPlayer] != 0
                        && entity->worldTooltipAlpha == 0.0
                        && entity->worldTooltipInit == 0
                        && entity->worldTooltipFadeDelay == 0
                        && entity->worldTooltipZ >= -1.0
                        && entity->worldTooltipZ <= 1.5
                        && entity->worldTooltipIgnoreDrawing >= 0
                        && entity->worldTooltipIgnoreDrawing <= 1
                        && entity->worldTooltipRequiresButtonHeld >= 0
                        && entity->worldTooltipRequiresButtonHeld <= 1
                        && entity->ticks <= UINT32_MAX
                        && !entity->ranbehavior
                        && entity->ditheringDisabled
                        && entity->flags[NOUPDATE] && entity->flags[PASSABLE]
                        && entity->flags[SPRITE] && entity->flags[UNCLICKABLE]
                        && entity->flags[INVISIBLE] == (entity->ticks != 0)
                        && entity->sizex == 1 && entity->sizey == 1
                        && entity->scalex == 0.05 && entity->scaley == 0.05
                        && entity->scalez == 0.05 && entity->light == nullptr
                        && entity->entity_rng == nullptr && entity->string == nullptr
                        && entity->path == nullptr && entity->children.size == 0
                        && entity->children.first == nullptr
                        && entity->children.last == nullptr
                        && entity->worldTooltipZ
                            <= std::max(-1.0, 1.5 - 0.05 * entity->ticks) + 0.0001
                        && entity->worldTooltipZ
                            >= std::max(-1.0, 1.5 - 0.05 * entity->ticks) - 0.0001;
                    if (!supportedDisabledTooltip)
                    {
                        error = "live world-UI primary Entity is outside the verified disabled actSpriteWorldTooltip ownership/state profile (uid="
                            + std::to_string(entity->getUID()) + ", sprite="
                            + std::to_string(entity->sprite) + ", ticks="
                            + std::to_string(entity->ticks) + ", behavior="
                            + (entity->behavior == &actSpriteWorldTooltip
                                ? std::string("sprite_world_tooltip")
                                : std::string("other")) + ")";
                        return false;
                    }
                    if (parent->second->getUID() != entity->parent
                        || parent->second->getUID() == static_cast<Uint32>(-3)
                        || entity->playableFloor != parent->second->playableFloor
                        || entity->structuralMapLayer()
                            != parent->second->structuralMapLayer()
                        || entity->spatialRevision != parent->second->spatialRevision)
                    {
                        error = "live world-UI tooltip parent or playable-floor context is unresolved";
                        return false;
                    }
                    Json skills = Json::array();
                    Json floatingSkills = Json::array();
                    Json flags = Json::array();
                    for (const Sint32 value : entity->skill) skills.push_back(value);
                    for (const real_t value : entity->fskill) floatingSkills.push_back(value);
                    for (const bool value : entity->flags) flags.push_back(value);
                    worldUITooltips.push_back({
                        {"registration_order", worldUIOrder},
                        {"uid", static_cast<Sint32>(entity->getUID())},
                        {"persistent_id", entity->persistentID},
                        {"sprite", entity->sprite},
                        {"behavior", "sprite_world_tooltip"},
                        {"parent_uid", entity->parent},
                        {"age_ticks", entity->ticks},
                        {"behavior_ran", entity->ranbehavior},
                        {"playable_floor", entity->playableFloor},
                        {"authored_map_layer", entity->structuralMapLayer()},
                        {"spatial_revision", entity->spatialRevision},
                        {"position", {entity->x, entity->y, entity->z}},
                        {"rotation", {entity->yaw, entity->pitch, entity->roll}},
                        {"velocity", {entity->vel_x, entity->vel_y, entity->vel_z}},
                        {"focal", {entity->focalx, entity->focaly, entity->focalz}},
                        {"scale", {entity->scalex, entity->scaley, entity->scalez}},
                        {"size", {entity->sizex, entity->sizey}},
                        {"network_position", {entity->new_x, entity->new_y, entity->new_z}},
                        {"network_rotation", {entity->new_yaw, entity->new_pitch, entity->new_roll}},
                        {"network_update_ticks", {entity->lastupdate, entity->lastupdateserver}},
                        {"generation_room", {entity->mapGenerationRoomX, entity->mapGenerationRoomY}},
                        {"interpolation_previous", interpolationStateJson(entity->lerpPreviousState)},
                        {"interpolation_current", interpolationStateJson(entity->lerpCurrentState)},
                        {"interpolation_render", interpolationStateJson(entity->lerpRenderState)},
                        {"interpolation_offsets", {entity->lerp_ox, entity->lerp_oy}},
                        {"interpolation_flags", {entity->bNeedsRenderPositionInit,
                            entity->bUseRenderInterpolation}},
                        {"skills", std::move(skills)},
                        {"floating_skills", std::move(floatingSkills)},
                        {"flags", std::move(flags)},
                        {"dithering_disabled", entity->ditheringDisabled}
                    });
                }
                previousWorldUINode = node;
            }
            if (previousWorldUINode != ownerMap.worldUI->last
                || worldUIOrder != ownerMap.worldUI->size)
            {
                error = "live Entity world-UI list has invalid tail or size";
                return false;
            }
        }
        for (const Entity* entity : ordered)
        {
            if ((entity->myWorldUIListNode != nullptr)
                != (worldUIOrderByEntity.count(entity) != 0))
            {
                error = "live Entity world-UI list ownership disagrees with its map";
                return false;
            }
        }
        std::uint32_t maximumEntityUid = 0;
        std::unordered_set<const light_t*> ownedRuntimeLights;
		std::unordered_map<const light_t*, std::uint64_t>
			runtimeLightListOrderByPointer;
		if (&ownerMap == &map)
		{
			if (light_l.size > MAX_GRAPH_ENTITIES)
			{
				error = "active map runtime Light list exceeds the graph bound";
				return false;
			}
			runtimeLightListOrderByPointer.reserve(light_l.size);
			const node_t* previousLightNode = nullptr;
			std::uint64_t lightListOrder = 0;
			for (const node_t* node = light_l.first; node;
				node = node->next, ++lightListOrder)
			{
				const auto* const light = static_cast<const light_t*>(node->element);
				if (node->prev != previousLightNode || node->list != &light_l
					|| node->deconstructor != &lightDeconstructor
					|| node->size != sizeof(light_t) || !light || light->node != node
					|| !runtimeLightListOrderByPointer.emplace(
						light, lightListOrder).second)
				{
					error = "active map runtime Light list cannot provide a unique ordered contribution owner";
					return false;
				}
				previousLightNode = node;
			}
			if (previousLightNode != light_l.last
				|| lightListOrder != light_l.size)
			{
				error = "active map runtime Light list has inconsistent order, tail, or size";
				return false;
			}
		}
        std::size_t bodypartReferenceCount = 0;
        std::size_t capturedRuntimeLightTileCount = 0;
        for (std::size_t registrationOrder = 0;
            registrationOrder < ordered.size(); ++registrationOrder)
        {
            const Entity* entity = ordered[registrationOrder];
            if (entity->getUID() != static_cast<Uint32>(-3))
            {
                maximumEntityUid = std::max(maximumEntityUid, entity->getUID());
            }
            if (entity->parent == static_cast<Uint32>(-3)
                || (entity->parent != 0 && entityByUid.count(entity->parent) == 0))
            {
                error = "live entity parent reference escapes the captured map graph";
                return false;
            }
            if (entity->bodyparts.size() > MAX_GRAPH_ENTITIES
                || bodypartReferenceCount > MAX_GRAPH_BODY_PART_REFERENCES
                    - entity->bodyparts.size())
            {
                error = "live Entity bodypart reference count exceeds graph bounds";
                return false;
            }
            bodypartReferenceCount += entity->bodyparts.size();
            Json bodypartUids = Json::array();
            std::unordered_set<std::uint32_t> bodypartIds;
            for (const Entity* bodypart : entity->bodyparts)
            {
                if (!bodypart || registeredEntityPointers.count(bodypart) == 0)
                {
                    error = "live Entity bodypart pointer is not registered to the captured map graph";
                    return false;
                }
                const std::uint32_t bodypartUid = bodypart->getUID();
                const auto registeredBodypart = entityByUid.find(bodypartUid);
                if (bodypartUid == 0
                    || bodypartUid == static_cast<Uint32>(-3)
                    || bodypartUid > static_cast<Uint32>(
                        std::numeric_limits<Sint32>::max())
                    || registeredBodypart == entityByUid.end()
                    || registeredBodypart->second != bodypart
                    || bodypart == entity
                    || !bodypartIds.insert(bodypartUid).second)
                {
                    error = "live Entity bodypart identity is ambiguous, self-referential, or duplicated";
                    return false;
                }
                bodypartUids.push_back(bodypartUid);
            }
			Json children = Json::array();
			Json childOrders = Json::array();
			Json ownedSpellChildren = Json::array();
			Json ownedStatChildren = Json::array();
			Json childLayout = Json::array();
		    std::unordered_set<std::uint32_t> childIds;
		    const node_t* previousChildNode = nullptr;
		    std::size_t childOrder = 0;
		    std::size_t childNodeCount = 0;
		    for (node_t* childNode = entity->children.first; childNode;
		        childNode = childNode->next)
		    {
		        if (childNode->prev != previousChildNode
		            || childNode->list != &entity->children
		            || !childNode->element)
		        {
		            const bool ownedStatListSentinel = childNodeCount == 0
		                && childNode->element == nullptr
		                && childNode->deconstructor == &emptyDeconstructor
		                && childNode->next
		                && childNode->next->deconstructor == &statDeconstructor
		                && childNode->next->size == sizeof(Stat*)
		                && childNode->next->element != nullptr;
		            if (ownedStatListSentinel
		                && childNode->prev == previousChildNode
		                && childNode->list == &entity->children)
		            {
		                previousChildNode = childNode;
		                ++childNodeCount;
		                continue;
		            }
		            error = "live entity child list has inconsistent native node ownership";
		            return false;
		        }
                const void* const childPayload = childNode->element;
                if (registeredEntityPointers.count(
                        static_cast<const Entity*>(childPayload)) != 0)
                {
                    const auto* const child =
                        static_cast<const Entity*>(childPayload);
                    // Entity::children is a heterogeneous legacy list. Entity
                    // relationship nodes remain represented by UID and order.
                    if (child->getUID() == static_cast<Uint32>(-3)
                        || entityByUid.count(child->getUID()) == 0
                        || entityByUid.at(child->getUID()) != child
                        || !childIds.insert(child->getUID()).second)
                    {
                        error = "live entity child relationship is unregistered or ambiguous";
                        return false;
                    }
					children.push_back(child->getUID());
					childOrders.push_back(childOrder);
					childLayout.push_back({
						{"kind", "entity_uid"}, {"order", childOrder},
						{"uid", child->getUID()}});
                }
		        else if (childNode->deconstructor == &statDeconstructor)
		        {
		            if (childNode->size != sizeof(Stat*))
		            {
		                error = "live Entity-owned Stat child has an invalid pointer-node size";
		                return false;
		            }
		            AutomatiaEvidence::OwnedStatWireV1 ownedStatWire;
		            std::string ownedStatError;
		            if (!AutomatiaEvidence::captureOwnedStatWireV1FromEntity(
		                *entity, entity->getUID(), ownedStatWire, ownedStatError))
		            {
		                error = "live Entity-owned Stat wire capture failed: "
		                    + ownedStatError;
		                return false;
		            }
					const Json encodedOwnedStatWire =
						AutomatiaEvidence::ownedStatWireV1ToJson(ownedStatWire);
		            ownedStatChildren.push_back({
		                {"order", childOrder},
		                {"owner_entity_uid", entity->getUID()},
		                {"wire", encodedOwnedStatWire}});
				childLayout.push_back({
					{"kind", "owned_stat"},
					{"order", childOrder},
					{"owner_entity_uid", entity->getUID()}});
			}
	        else
		        {
		            if (childNode->deconstructor != &spellDeconstructor
                        || childNode->size != sizeof(spell_t))
                    {
                        error = "live Entity child has unsupported callback-owned runtime state";
                        return false;
                    }
                    const auto* const spell =
                        static_cast<const spell_t*>(childPayload);
                    const auto alias = channelSpellIndex.find(spell);
                    if (alias == channelSpellIndex.end()
                        || spell->sustain_node == nullptr
                        || spell->magic_effects_node != nullptr
                        || spell->sustain_node->list != channelLists[alias->second.first]
                        || !usedChannelSpellChildren.insert(spell).second)
                    {
                        error = "live Entity-owned Spell child lacks one unique per-slot sustain alias";
                        return false;
                    }
					ownedSpellChildren.push_back({
						{"order", childOrder},
						{"slot", alias->second.first},
						{"spell_index", alias->second.second}
					});
					childLayout.push_back({
						{"kind", "channel_spell"},
						{"order", childOrder},
						{"slot", alias->second.first},
						{"spell_index", alias->second.second}
					});
		        }
		        previousChildNode = childNode;
		        ++childNodeCount;
		        ++childOrder;
		    }
		    if (previousChildNode != entity->children.last
		        || childNodeCount != entity->children.size)
            {
                error = "live Entity child list endpoints or size are inconsistent";
                return false;
            }
            if (entity->string && std::strlen(entity->string) > MAX_ENTITY_TEXT)
            {
                error = "live entity text exceeds the bounded restoration payload";
                return false;
            }
            Json skills = Json::array();
            Json floatingSkills = Json::array();
            Json flags = Json::array();
            std::string behaviorIdentity;
			const auto deferredRuntimeLight = deferredRuntimeLightByOwner.find(
				entity->getUID());
			const bool hasValidatedDeferredRuntimeLight = deferredRuntimeLight
				!= deferredRuntimeLightByOwner.end();
			if (!captureBehaviorIdentity(*entity, ownerMap,
				playerEntityUidBySlot, behaviorIdentity, error,
				hasValidatedDeferredRuntimeLight,
				deferredRuntimeLights && isolatedPlayerBindings
					&& isolatedChannelSpellLists && isolatedPlayerCameras))
            {
                return false;
            }
            bool creatureRegistered = false;
            if (entity->myCreatureListNode)
            {
                const node_t* creatureNode = entity->myCreatureListNode;
                if (!ownerMap.creatures || creatureNode->list != ownerMap.creatures
                    || creatureNode->element != entity
                    || !nodeBelongsToList(ownerMap.creatures, creatureNode))
                {
                    error = "live Entity creature-list ownership is inconsistent";
                    return false;
                }
                creatureRegistered = true;
            }
            for (const Sint32 value : entity->skill) skills.push_back(value);
            for (const real_t value : entity->fskill) floatingSkills.push_back(value);
            for (const bool value : entity->flags) flags.push_back(value);
            Json entityRng;
            if (!captureEntityRngState(entity->entity_rng, entityRng, error))
            {
                return false;
            }
            Json runtimeLight;
            if (!captureEntityRuntimeLight(*entity, ownerMap, behaviorIdentity,
                runtimeLight, error))
            {
                return false;
            }
			if (!runtimeLight.is_null() && &ownerMap == &map)
			{
				const auto order = runtimeLightListOrderByPointer.find(entity->light);
				if (order == runtimeLightListOrderByPointer.end())
				{
					error = "captured Entity runtime Light is absent from its active map contribution order";
					return false;
				}
				runtimeLight["light_list_order"] = order->second;
			}
			if (hasValidatedDeferredRuntimeLight)
			{
				if (entity->light || &ownerMap == &map)
				{
					error = "deferred runtime Light DTO was supplied for a live or active-map Entity";
					return false;
				}
				Json lightValidationRecord = {
					{"runtime_uid", entity->getUID()},
					{"behavior", behaviorIdentity},
					{"playable_floor", entity->playableFloor},
					{"authored_map_layer", entity->structuralMapLayer()},
					{"skills", skills},
					{"position", {entity->x, entity->y, entity->z}}};
				if (!validateEntityRuntimeLight(lightValidationRecord,
						*deferredRuntimeLight->second, true, true, error))
				{
					return false;
				}
				runtimeLight = *deferredRuntimeLight->second;
				usedDeferredRuntimeLightOwners.insert(entity->getUID());
			}
			if (!runtimeLight.is_null())
			{
				const std::size_t radius = static_cast<std::size_t>(
					runtimeLight.at("radius").get<std::uint64_t>());
				const std::size_t diameter = radius * 2U + 1U;
				const std::size_t tiles = diameter * diameter
					* runtimeLight.at("contribution_layers").size();
				if (tiles > MAX_RUNTIME_LIGHT_FIELD_TILES_TOTAL
					- capturedRuntimeLightTileCount)
				{
					error = "live runtime graph aggregate Light contribution payload exceeds its bound";
					return false;
				}
				capturedRuntimeLightTileCount += tiles;
			}
            if (entity->light && !ownedRuntimeLights.insert(entity->light).second)
            {
                error = "one live runtime Light field is aliased by multiple Entity owners";
                return false;
            }
            entities.push_back({
                {"runtime_uid", entity->getUID()},
                {"persistent_id", entity->persistentID},
                {"sprite", entity->sprite}, {"behavior", behaviorIdentity},
                {"creature_registered", creatureRegistered},
                {"registration_order", registrationOrder},
                {"world_ui_registered", worldUIOrderByEntity.count(entity) != 0},
                {"world_ui_order", worldUIOrderByEntity.count(entity)
                    ? worldUIOrderByEntity.at(entity) : 0},
                {"map_instance", mapInstance},
                {"playable_floor", entity->playableFloor},
                {"authored_map_layer", entity->structuralMapLayer()},
                {"spatial_revision", entity->spatialRevision},
                {"follower_vertical_navigation_active", entity->followerVerticalNavigationActive},
                {"hostile_vertical_navigation_active", entity->hostileVerticalNavigationActive},
                {"hostile_vertical_navigation_target", entity->hostileVerticalNavigationTarget},
                {"playable_z_stair_traversal_active", entity->playableZStairTraversalActive},
                {"persistent_dynamic_monster", entity->persistentDynamicMonster},
                {"behavior_ran", entity->ranbehavior},
                {"authored_item_stable_id", entity->authoredItemStableID},
                {"playable_floor_transition_enabled", entity->playableFloorTransitionEnabled},
                {"playable_floor_transition_destination",
                    entity->playableFloorTransitionDestination},
                {"playable_floor_transition_target_id",
                    entity->playableFloorTransitionTargetPersistentID},
                {"vertical_layer_transition", {entity->verticalLayerTransitionDelta,
                    entity->verticalLayerTransitionModel,
                    entity->verticalLayerTransitionRotation,
                    entity->verticalLayerTransitionYawDegrees,
                    entity->verticalLayerTransitionScalePercent,
                    entity->verticalLayerTransitionPitch,
                    entity->verticalLayerTransitionRoll}},
                {"age_ticks", entity->ticks},
                {"position", {entity->x, entity->y, entity->z}},
                {"rotation", {entity->yaw, entity->pitch, entity->roll}},
                {"velocity", {entity->vel_x, entity->vel_y, entity->vel_z}},
                {"focal", {entity->focalx, entity->focaly, entity->focalz}},
                {"scale", {entity->scalex, entity->scaley, entity->scalez}},
                {"size", {entity->sizex, entity->sizey}},
                {"network_position", {entity->new_x, entity->new_y, entity->new_z}},
                {"network_rotation", {entity->new_yaw, entity->new_pitch, entity->new_roll}},
                {"network_update_ticks", {entity->lastupdate, entity->lastupdateserver}},
                {"generation_room", {entity->mapGenerationRoomX, entity->mapGenerationRoomY}},
                {"interpolation_previous", interpolationStateJson(entity->lerpPreviousState)},
                {"interpolation_current", interpolationStateJson(entity->lerpCurrentState)},
                {"interpolation_render", interpolationStateJson(entity->lerpRenderState)},
                {"interpolation_offsets", {entity->lerp_ox, entity->lerp_oy}},
                {"interpolation_flags", {entity->bNeedsRenderPositionInit,
                    entity->bUseRenderInterpolation}},
                {"parent_uid", entity->parent}, {"children", std::move(children)},
				{"bodypart_uids", std::move(bodypartUids)},
				{"child_orders", std::move(childOrders)},
				{"owned_spell_children", std::move(ownedSpellChildren)},
				{"owned_stat_children", std::move(ownedStatChildren)},
				{"child_layout", std::move(childLayout)},
                {"skills", std::move(skills)},
                {"floating_skills", std::move(floatingSkills)},
                {"flags", std::move(flags)},
                {"entity_rng", std::move(entityRng)},
                {"runtime_light", std::move(runtimeLight)},
                {"text", entity->string ? entity->string : ""}
            });
        }
		if (usedDeferredRuntimeLightOwners.size() != deferredRuntimeLightByOwner.size())
		{
			error = "candidate deferred runtime Light descriptor owner is not a registered Entity";
			return false;
		}
        if (usedChannelSpellChildren.size() != channelSpellIndex.size())
        {
            error = "runtime graph contains a channel Spell alias without exactly one Entity child owner";
            return false;
        }
        if (&ownerMap == &map)
        {
            const node_t* previousLightNode = nullptr;
            std::size_t listedLightCount = 0;
            for (const node_t* node = light_l.first; node; node = node->next)
            {
                const auto* const light = static_cast<const light_t*>(node->element);
                if (node->prev != previousLightNode || node->list != &light_l
                    || node->deconstructor != &lightDeconstructor
                    || node->size != sizeof(light_t) || !light
                    || light->node != node
                    || ownedRuntimeLights.count(light) != 1)
                {
                    error = "active map Light list contains an unowned or malformed runtime resource";
                    return false;
                }
                previousLightNode = node;
                ++listedLightCount;
            }
            if (previousLightNode != light_l.last
                || listedLightCount != ownedRuntimeLights.size())
            {
                error = "active map Light list and Entity owner graph have different runtime resource counts";
                return false;
            }
        }
        if (nextEntityUid <= maximumEntityUid)
        {
            error = "live entity allocator does not follow the captured runtime UIDs";
            return false;
        }

        Json items = Json::array();
        std::unordered_set<std::uint32_t> itemIds;
        std::uint32_t maximumItemUid = 0;
        for (node_t* node = inventory.first; node; node = node->next)
        {
            const Item* item = static_cast<const Item*>(node->element);
            if (!item || item->node != node || node->list != &inventory
                || item->uid == 0 || !itemIds.insert(item->uid).second)
            {
                error = "live inventory item is unowned, malformed, or duplicated";
                return false;
            }
            maximumItemUid = std::max(maximumItemUid, item->uid);
            items.push_back({
                {"uid", item->uid}, {"type", static_cast<int>(item->type)},
                {"status", static_cast<int>(item->status)},
                {"beatitude", item->beatitude}, {"count", item->count},
                {"appearance", item->appearance}, {"identified", item->identified},
                {"x", item->x}, {"y", item->y}, {"owner_uid", item->ownerUid},
                {"interact_npc_uid", item->interactNPCUid},
                {"forced_pickup", item->forcedPickupByPlayer},
                {"droppable", item->isDroppable},
                {"sold_to_shop", item->playerSoldItemToShop},
                {"hidden_from_shop", item->itemHiddenFromShop},
                {"notify_icon", item->notifyIcon},
                {"spell_notify_icon", item->spellNotifyIcon},
                {"trading_skill_requirement", item->itemRequireTradingSkillInShop},
                {"special_shop_consumable", item->itemSpecialShopConsumable}
            });
        }
        if (nextItemUid <= maximumItemUid)
        {
            error = "live item allocator does not follow the captured item UIDs";
            return false;
        }
        Json mapGeometry;
        if (!captureMapGeometry(ownerMap, mapGeometry, error))
        {
            return false;
        }
	AutomatiaDetachedWorld::LightmapAccumulatorState liveLightmapAccumulators;
	const AutomatiaDetachedWorld::LightmapAccumulatorState*
		lightmapAccumulators = isolatedLightmapAccumulators;
	bool hasLightmapAccumulators = false;
        Json playerBindings = Json::array();
        const std::string canonicalMapFile =
            WorldInstanceIdentity::canonicalMapFile(ownerMap.filename);
#ifndef EDITOR
        const MapInstance* const ownerWorldInstance = worldState.instanceFor(ownerMap);
#endif
        const auto appendPlayerHudState = [&](const Player* player) {
            if (!player || player->getPlayerNum() < 0
                || player->getPlayerNum() >= MAXPLAYERS)
            {
                error = "runtime graph cannot capture HUD state for an invalid Player slot";
                return false;
            }
            const cameravars_t* stagedCamera = nullptr;
            if (isolatedPlayerCameras)
            {
                stagedCamera = (*isolatedPlayerCameras)[
                    static_cast<std::size_t>(player->getPlayerNum())];
                if (!stagedCamera)
                {
                    error = "candidate Player binding has no staged camera state";
                    return false;
                }
            }
            Json hudState;
            if (!capturePlayerHudCallbackState(*player, ownerMap, hudState,
                error, stagedCamera))
            {
                return false;
            }
            playerBindings.back()["hud_callback_state"] = std::move(hudState);
            return true;
        };
        if (isolatedPlayerBinding)
        {
            const Player* player = isolatedPlayerBinding;
            const bool entityBelongsToCapturedMap = player->entity
                && registeredEntityPointers.count(player->entity) != 0;
            if (!entityBelongsToCapturedMap || !player->worldInstance.isValid()
                || player->worldInstance.key() != mapInstance
                || player->worldInstance.mapFile != canonicalMapFile
                || player->getPlayerNum() < 0
                || player->getPlayerNum() >= MAXPLAYERS)
            {
                error = "isolated Player binding is incomplete or conflicts with the captured map identity";
                return false;
            }
            playerBindings.push_back({
                {"player_index", static_cast<std::size_t>(player->getPlayerNum())},
                {"entity_uid", player->entity->getUID()},
                {"map_file", player->worldInstance.mapFile},
                {"instance_id", player->worldInstance.instanceId},
                {"world_revision", player->worldInstance.revision},
                {"control_enabled", player->bControlEnabled},
                {"connected", player->was_connected_to_game},
                {"splitscreen", player->bSplitscreen},
                {"last_x", player->player_last_x},
                {"last_y", player->player_last_y}
            });
            if (!appendPlayerHudState(player)) return false;
        }
        else if (isolatedPlayerBindings)
        {
            if (isolatedPlayerBindings->size() > MAXPLAYERS)
            {
                error = "isolated Player roster exceeds engine slot capacity";
                return false;
            }
            std::unordered_set<std::int32_t> isolatedSlots;
            std::int32_t previousSlot = -1;
            for (const Player* player : *isolatedPlayerBindings)
            {
                const int slot = player ? player->getPlayerNum() : -1;
                const bool entityBelongsToCapturedMap = player && player->entity
                    && registeredEntityPointers.count(player->entity) != 0;
                if (!player || !entityBelongsToCapturedMap
                    || !player->worldInstance.isValid()
                    || player->worldInstance.key() != mapInstance
                    || player->worldInstance.mapFile != canonicalMapFile
                    || slot < 0 || slot >= MAXPLAYERS
                    || slot <= previousSlot
                    || !isolatedSlots.insert(slot).second
                    || player->entity->skill[2] != slot)
                {
                    error = "isolated Player roster has an invalid, duplicate, or noncanonical slot binding";
                    return false;
                }
                previousSlot = slot;
                playerBindings.push_back({
                    {"player_index", static_cast<std::size_t>(slot)},
                    {"entity_uid", player->entity->getUID()},
                    {"map_file", player->worldInstance.mapFile},
                    {"instance_id", player->worldInstance.instanceId},
                    {"world_revision", player->worldInstance.revision},
                    {"control_enabled", player->bControlEnabled},
                    {"connected", player->was_connected_to_game},
                    {"splitscreen", player->bSplitscreen},
                    {"last_x", player->player_last_x},
                    {"last_y", player->player_last_y}
                });
                if (!appendPlayerHudState(player)) return false;
            }
        }
        else
        {
            for (std::size_t playerIndex = 0;
                playerIndex < std::size(players); ++playerIndex)
            {
                const Player* player = players[playerIndex];
                if (!player)
                {
                    continue;
                }
                const bool entityBelongsToCapturedMap = player->entity
                    && registeredEntityPointers.count(player->entity) != 0;
                const bool namesCapturedInstance =
                    player->worldInstance.key() == mapInstance;
                bool ownerInstanceFound = false;
                bool ownerInstancePresent = false;
                bool ownerPlayerEntityMapped = false;
                bool ownerPlayerEntityMatches = false;
#ifndef EDITOR
                ownerInstanceFound = ownerWorldInstance != nullptr;
                if (ownerWorldInstance)
                {
                    ownerInstancePresent = ownerWorldInstance->playersPresent.count(
                        static_cast<int>(playerIndex)) != 0;
                    const auto ownerPlayerEntity =
                        ownerWorldInstance->playerEntities.find(
                            static_cast<int>(playerIndex));
                    ownerPlayerEntityMapped = ownerPlayerEntity
                        != ownerWorldInstance->playerEntities.end();
                    ownerPlayerEntityMatches = ownerPlayerEntityMapped
                        && player->entity == ownerPlayerEntity->second;
                }
                // Player constructors initialize every slot with the default
                // start.lmp#world identity, including inactive slots. When a
                // WorldState owner exists, its occupant/entity maps decide
                // whether a slot is bound to this map.
                if (ownerInstanceFound && !entityBelongsToCapturedMap
                    && !ownerInstancePresent && !ownerPlayerEntityMapped)
                {
                    continue;
                }
#endif
                if (!entityBelongsToCapturedMap && !namesCapturedInstance)
                {
                    continue;
                }
                if (!entityBelongsToCapturedMap || !player->worldInstance.isValid()
                    || !namesCapturedInstance
                    || player->worldInstance.mapFile != canonicalMapFile
                    || (ownerPlayerEntityMapped && !ownerPlayerEntityMatches)
                    )
                {
                    error = "live Player binding is incomplete or conflicts with the captured map identity"
                        " (slot=" + std::to_string(playerIndex)
                        + ", entity_registered="
                        + (entityBelongsToCapturedMap ? "true" : "false")
                        + ", player_identity_valid="
                        + (player->worldInstance.isValid() ? "true" : "false")
                        + ", player_map_file='" + player->worldInstance.mapFile
                        + "', captured_map_file='" + canonicalMapFile
                        + "', player_instance='" + player->worldInstance.instanceId
                        + "', captured_instance='" + mapInstance
                        + "', player_revision="
                        + std::to_string(player->worldInstance.revision)
                        + ", owner_instance_found="
                        + (ownerInstanceFound ? "true" : "false")
                        + ", owner_instance_has_player="
                        + (ownerInstancePresent ? "true" : "false")
                        + ", owner_player_entity_mapped="
                        + (ownerPlayerEntityMapped ? "true" : "false")
                        + ", owner_player_entity_matches="
                        + (ownerPlayerEntityMatches ? "true" : "false")
                        + ", player_entity_uid="
                        + (entityBelongsToCapturedMap
                            ? std::to_string(player->entity->getUID())
                            : std::string("unregistered"))
                        + ")";
                    return false;
                }
                playerBindings.push_back({
                    {"player_index", playerIndex},
                    {"entity_uid", player->entity->getUID()},
                    {"map_file", player->worldInstance.mapFile},
                    {"instance_id", player->worldInstance.instanceId},
                    {"world_revision", player->worldInstance.revision},
                    {"control_enabled", player->bControlEnabled},
                    {"connected", player->was_connected_to_game},
                    {"splitscreen", player->bSplitscreen},
                    {"last_x", player->player_last_x},
                    {"last_y", player->player_last_y}
                });
                if (!appendPlayerHudState(player)) return false;
            }
        }
		// Capture the history-dependent accumulator only after all Player/map
		// identity checks have succeeded. Rejected captures must not materialize
		// or resize map-affine lighting buffers as a side effect.
		if (!lightmapAccumulators)
		{
			if (&ownerMap == &map
				&& !captureLightmapAccumulatorState(ownerMap, mapInstance,
					liveLightmapAccumulators, error))
			{
				return false;
			}
			lightmapAccumulators = &liveLightmapAccumulators;
		}
		hasLightmapAccumulators = lightmapAccumulators->present;
		if (hasLightmapAccumulators)
		{
			if (lightmapAccumulators->mapInstance != mapInstance
				|| lightmapAccumulators->width != ownerMap.width
				|| lightmapAccumulators->height != ownerMap.height)
			{
				error = "isolated map lightmap accumulator identity or dimensions disagree with its graph";
				return false;
			}
			const std::size_t rawVectorCount = lightmapSize3D(
				static_cast<int>(ownerMap.width), static_cast<int>(ownerMap.height));
			const std::size_t smoothedVectorCount = lightmapSmoothedSize3D(
				static_cast<int>(ownerMap.width), static_cast<int>(ownerMap.height));
			Json encodedAccumulators = lightmapAccumulatorStateJson(
				*lightmapAccumulators, rawVectorCount, smoothedVectorCount, error);
			if (!error.empty())
			{
				return false;
			}
			mapGeometry["schema_version"] = 4;
			mapGeometry["scope"] = LIGHTMAP_ACCUMULATOR_MAP_GEOMETRY_SCOPE;
			mapGeometry["lightmap_accumulators"] = std::move(encodedAccumulators);
		}
		payload = {
            {"format", "barony-automatia-engine-object-graph"},
			{"schema_version", 44},
			{"complete", true},
			{"scope", hasLightmapAccumulators
				? "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_typed_child_layout_owned_stat_wire_v44"
				: "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_typed_child_layout_owned_stat_wire_v44"},
            {"map_instance", mapInstance},
            {"map_geometry", std::move(mapGeometry)},
            {"allocators", {{"entity_uids_next", nextEntityUid},
                {"item_uids_next", nextItemUid}}},
            {"entities", std::move(entities)},
            {"world_ui_tooltips", std::move(worldUITooltips)},
            {"player_bindings", std::move(playerBindings)},
            {"inventory", {{"owner_entity_uid", inventoryOwnerEntityUid},
                {"items", std::move(items)}}}
        };
        std::vector<Json> validatedEntities;
        std::vector<Json> validatedItems;
        std::uint32_t checkedNextEntity = 0;
        std::uint32_t checkedNextItem = 0;
        if (!parseAndValidatePayload(payload, mapInstance, checkedNextEntity,
            checkedNextItem, validatedEntities, validatedItems, error))
        {
            payload = Json::object();
            return false;
        }
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        payload = Json::object();
        error = "live runtime graph capture failed: "
            + std::string(exception.what());
        return false;
    }
}

bool validateRegisteredObjectGraphPayload(
    const Json& payload,
    const std::string& expectedMapInstance,
    std::string& error)
{
    std::uint32_t nextEntityUid = 0;
    std::uint32_t nextItemUid = 0;
    std::vector<Json> entityRecords;
    std::vector<Json> itemRecords;
    if (!parseAndValidatePayload(payload, expectedMapInstance, nextEntityUid,
        nextItemUid, entityRecords, itemRecords, error))
    {
        return false;
    }
    error.clear();
    return true;
}

bool reconstructCoreMapGeometry(const Json& geometry,
	AutomatiaDetachedWorld::CandidateMap& candidate, std::string& error,
	const std::string& expectedMapInstance)
{
    if (!validateMapGeometry(geometry, error))
    {
        return false;
    }
    try
    {
        AutomatiaDetachedWorld::CoreMapGeometry staged;
		staged.width = geometry.at("width").get<std::uint32_t>();
		staged.height = geometry.at("height").get<std::uint32_t>();
		if (geometry.at("schema_version").get<std::uint32_t>() == 4U
			&& !parseLightmapAccumulatorState(geometry,
				expectedMapInstance.empty() ? candidate.identity() : expectedMapInstance,
				&staged.lightmapAccumulators, error))
		{
			return false;
		}
        staged.skybox = geometry.at("skybox").get<std::uint32_t>();
        staged.numLayers = geometry.at("num_layers").get<std::uint32_t>();
        staged.name = geometry.at("name").get<std::string>();
        staged.author = geometry.at("author").get<std::string>();
        staged.filename = geometry.at("filename").get<std::string>();
        for (std::size_t index = 0; index < staged.flags.size(); ++index)
        {
            staged.flags[index] = geometry.at("flags")[index].get<Sint32>();
        }
        staged.tiles = geometry.at("tiles").get<std::vector<Sint32>>();
        const Json& ambience = geometry.at("ambience");
        staged.ambienceEnabled = ambience.at("enabled").get<bool>();
        staged.ambienceLoop = ambience.at("loop").get<bool>();
        staged.ambienceVolume = ambience.at("volume").get<std::uint8_t>();
        staged.ambienceFadeInMilliseconds = ambience.at("fade_in_ms").get<std::uint16_t>();
        staged.ambienceFadeOutMilliseconds = ambience.at("fade_out_ms").get<std::uint16_t>();
        staged.ambienceResource = ambience.at("resource").get<std::string>();
        const Json& ambientLight = geometry.at("ambient_light");
        staged.ambientLightEnabled = ambientLight.at("enabled").get<bool>();
        staged.ambientLightRed = ambientLight.at("red").get<std::uint8_t>();
        staged.ambientLightGreen = ambientLight.at("green").get<std::uint8_t>();
        staged.ambientLightBlue = ambientLight.at("blue").get<std::uint8_t>();
        staged.liquidSfxPlayedTiles = geometry.at("liquid_sfx_played_tiles")
            .get<std::vector<std::int32_t>>();
        std::vector<std::uint8_t> roomGroupBytes;
        roomGroupBytes.reserve(geometry.at("room_groups").size());
        for (const Json& value : geometry.at("room_groups"))
        {
            roomGroupBytes.push_back(value.get<std::uint8_t>());
        }
        if (!deserializeAuthoredRoomGroups(roomGroupBytes.data(),
                roomGroupBytes.size(), staged.width, staged.height,
                staged.numLayers, staged.roomGroups))
        {
            error = "authored room groups could not be reconstructed for candidate map";
            return false;
        }
        const Json& proceduralRoom = geometry.at("procedural_room");
        staged.proceduralRoom.enabled = proceduralRoom.at("enabled").get<std::uint8_t>();
        staged.proceduralRoom.category = proceduralRoom.at("category").get<std::uint8_t>();
        staged.proceduralRoom.reserved = proceduralRoom.at("reserved").get<std::uint16_t>();
        staged.proceduralRoom.weight = proceduralRoom.at("weight").get<std::uint32_t>();
        const std::string levelset = proceduralRoom.at("levelset").get<std::string>();
        const std::string customCategory = proceduralRoom.at("custom_category").get<std::string>();
        std::memcpy(staged.proceduralRoom.levelset, levelset.data(), levelset.size());
        std::memcpy(staged.proceduralRoom.customCategory, customCategory.data(), customCategory.size());
        auto readAttributes = [](const Json& source,
            std::unordered_map<Sint32, Uint32>& destination) {
            destination.reserve(source.size());
            for (const Json& entry : source)
            {
                destination.emplace(entry[0].get<Sint32>(), entry[1].get<Uint32>());
            }
        };
        readAttributes(geometry.at("map_tile_attributes"), staged.tileAttributes);
        const Json& floors = geometry.at("playable_floors");
        staged.floors.reserve(floors.size());
        for (const Json& floorRecord : floors)
        {
            PlayableFloorData floor;
            floor.id = floorRecord.at("id").get<PlayableFloorId>();
            floor.derivedFromMapLayers =
                floorRecord.at("derived_from_map_layers").get<bool>();
            floor.tiles = floorRecord.at("tiles").get<std::vector<std::int32_t>>();
            readAttributes(floorRecord.at("tile_attributes"), floor.tileAttributes);
            staged.floors.push_back(std::move(floor));
        }
        auto readExclusions = [](const Json& source, bool& present,
            std::vector<std::uint8_t>& destination) {
            present = source.at("present").get<bool>();
            if (present)
            {
                destination.reserve(source.at("values").size());
                for (const Json& value : source.at("values"))
                {
                    destination.push_back(value.get<bool>() ? 1 : 0);
                }
            }
        };
        readExclusions(geometry.at("trap_exclusions"),
            staged.hasTrapExclusions, staged.trapExclusions);
        readExclusions(geometry.at("monster_exclusions"),
            staged.hasMonsterExclusions, staged.monsterExclusions);
        readExclusions(geometry.at("loot_exclusions"),
            staged.hasLootExclusions, staged.lootExclusions);
        if (!candidate.restoreCoreGeometry(std::move(staged), error))
        {
            return false;
        }
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        error = "core map geometry reconstruction failed: "
            + std::string(exception.what());
        return false;
    }
}

bool reconstructRegisteredObjectGraph(
    const Json& payload,
    const std::string& expectedMapInstance,
    map_t& ownerMap,
    list_t& entities,
    list_t& inventory,
    std::string& error,
    std::vector<Entity*>* restoredEntities,
    const bool deferOwnedSpellChildren)
{
    std::uint32_t savedNextEntityUid = 0;
    std::uint32_t savedNextItemUid = 0;
    std::vector<Json> entityRecords;
    std::vector<Json> itemRecords;
	if (!parseAndValidatePayload(payload, expectedMapInstance, savedNextEntityUid,
		savedNextItemUid, entityRecords, itemRecords, error))
	{
		return false;
	}
	if (std::any_of(entityRecords.begin(), entityRecords.end(),
		[](const Json& record) {
			return record.contains("owned_stat_children")
				&& !record["owned_stat_children"].empty();
		}))
	{
		error = "graph-only restore cannot reconstruct owner-bound non-player Stat DTOs";
		return false;
	}
	if (std::any_of(entityRecords.begin(), entityRecords.end(),
		[](const Json& record) {
			return record.value("behavior", std::string{}) == "assist_shrine";
		}))
	{
		if (multiplayer != SINGLE)
		{
			error = "Assist Shrine graph restore requires a single-player runtime";
			return false;
		}
		for (int player = 1; player < MAXPLAYERS; ++player)
		{
			if (!client_disconnected[player]
				&& (!stats[player]
					|| stats[player]->MISC_FLAGS[STAT_FLAG_ASSISTANCE_PLAYER_PTS] != 0))
			{
				error = "Assist Shrine graph restore target has uncheckpointed non-primary assistance-point state";
				return false;
			}
		}
	}
	if (std::any_of(entityRecords.begin(), entityRecords.end(),
		[](const Json& record) {
			return record.value("behavior", std::string{})
				== "player_nametag_slot0";
		}))
	{
		if (multiplayer != SINGLE || clientnum != 0 || hide_playertags)
		{
			error = "primary Player nametag graph restore requires the matching visible single-player slot-0 configuration";
			return false;
		}
	}
    if (!deferOwnedSpellChildren
        && std::any_of(entityRecords.begin(), entityRecords.end(),
            [](const Json& record) {
                return record.contains("owned_spell_children")
                    && !record["owned_spell_children"].empty();
            }))
    {
        error = "graph-only restore cannot resolve Entity-owned Spell DTO references";
        return false;
    }
    std::uint32_t* allocator = entityAllocator(ownerMap);
    std::uint32_t* itemUidAllocator = itemAllocator(ownerMap, inventory);
    static const Json emptyWorldUITooltips = Json::array();
    const Json& worldUITooltipRecords = payload.contains("world_ui_tooltips")
        ? payload["world_ui_tooltips"] : emptyWorldUITooltips;
    const bool hasWorldUIRegistrations = !worldUITooltipRecords.empty()
        || std::any_of(entityRecords.begin(), entityRecords.end(),
            [](const Json& record) {
                return record.at("world_ui_registered").get<bool>();
            });
    if (!allocator || !itemUidAllocator
        || ownerMap.entities != &entities || entities.first
        || entities.last || entities.size != 0 || !ownerMap.entities_map.empty()
        || inventory.first || inventory.last || inventory.size != 0
        || (ownerMap.worldUI && (ownerMap.worldUI->first
            || ownerMap.worldUI->last || ownerMap.worldUI->size != 0))
        || (hasWorldUIRegistrations && !ownerMap.worldUI))
    {
        error = "engine graph restore requires an empty, isolated map and inventory context";
        return false;
    }
    for (const Json& record : entityRecords)
    {
        const int floor = record.at("playable_floor").get<int>();
        const int layer = record.at("authored_map_layer").get<int>();
        if (!validFloor(ownerMap, static_cast<PlayableFloorId>(floor))
            || layer < 0 || layer >= MAPLAYERS)
        {
            error = "engine graph restore references an unavailable map floor or layer";
            return false;
        }
    }
    if (!AutomatiaDetachedWorld::registrationContextFor(&entities)
        && std::any_of(std::begin(players), std::end(players),
        [](const Player* player) { return player != nullptr; }))
    {
        error = "direct graph restore refuses a live Player context; use isolated CandidateMap restoration";
        return false;
    }

    const std::uint32_t oldEntityAllocator = *allocator;
    const std::uint32_t oldItemAllocator = *itemUidAllocator;
    std::uint32_t maximumEntityUid = 0;
    std::vector<std::uint32_t> occupiedEntityUids;
    try
    {
        occupiedEntityUids.reserve(entityRecords.size());
        for (const Json& record : entityRecords)
        {
            const std::uint32_t runtimeUid =
                record.at("runtime_uid").get<std::uint32_t>();
            if (runtimeUid != static_cast<std::uint32_t>(-3))
            {
                maximumEntityUid = std::max(maximumEntityUid, runtimeUid);
                occupiedEntityUids.push_back(runtimeUid);
            }
        }
    }
    catch (const std::exception& exception)
    {
        error = "unable to prepare the temporary Entity UID range: "
            + std::string(exception.what());
        return false;
    }
    std::uint64_t temporaryBase = std::max<std::uint64_t>(
        oldEntityAllocator, static_cast<std::uint64_t>(maximumEntityUid) + 1);
    const std::uint64_t maximumEntityCursor = static_cast<std::uint64_t>(
        std::numeric_limits<Sint32>::max());
    const std::uint64_t temporaryCount = entityRecords.size();
    if (temporaryBase == 0
        || temporaryBase + temporaryCount > maximumEntityCursor)
    {
        // A valid saved cursor can be INT32_MAX with a highest preserved UID
        // of INT32_MAX-1. In that case there is no temporary range above the
        // saved identities, even though the graph contains far fewer entities
        // than the signed UID domain. Find a contiguous gap that avoids every
        // preserved positive UID so arbitrary restore order remains collision
        // free while each constructor registers its temporary identity.
        std::sort(occupiedEntityUids.begin(), occupiedEntityUids.end());
        std::uint64_t candidate = 1;
        bool foundRange = false;
        for (const std::uint32_t occupiedUid : occupiedEntityUids)
        {
            if (occupiedUid < candidate)
            {
                continue;
            }
            if (static_cast<std::uint64_t>(occupiedUid) - candidate
                >= temporaryCount)
            {
                foundRange = true;
                break;
            }
            candidate = static_cast<std::uint64_t>(occupiedUid) + 1;
        }
        if (!foundRange && candidate + temporaryCount <= maximumEntityCursor)
        {
            foundRange = true;
        }
        if (!foundRange)
        {
            error = "no collision-free temporary UID range is available for isolated reconstruction";
            return false;
        }
        temporaryBase = candidate;
    }

    std::vector<Entity*> created;
    created.reserve(entityRecords.size());
    try
    {
        *allocator = static_cast<std::uint32_t>(temporaryBase);
        for (const Json& record : entityRecords)
        {
            const int sprite = record.at("sprite").get<int>();
            const bool creatureRegistered =
                record.at("creature_registered").get<bool>();
            Entity* entity = new Entity(sprite, 1, &entities,
                creatureRegistered ? ownerMap.creatures : nullptr);
            created.push_back(entity);
            if (!entity->mynode || entity->mynode->list != &entities
                || entity->mynode->element != entity)
            {
                error = "engine constructor failed to register a reconstructed entity";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            const std::uint32_t runtimeUid =
                record.at("runtime_uid").get<std::uint32_t>();
            if (runtimeUid == static_cast<Uint32>(-3))
            {
                if (record.at("behavior") != "flame"
                    && record.at("behavior") != "path_preview")
                {
                    error = "engine graph restore rejected an unsupported shared UID -3 behavior";
                    rollbackGraph(ownerMap, entities, inventory,
                        oldEntityAllocator, oldItemAllocator);
                    return false;
                }
                if (!entity->restoreRuntimeUID(runtimeUid))
                {
                    error = "engine graph restore failed to register shared UID -3 sentinel ownership";
                    rollbackGraph(ownerMap, entities, inventory,
                        oldEntityAllocator, oldItemAllocator);
                    return false;
                }
                const auto registeredSentinel = ownerMap.entities_map.find(-3);
                if (entity->getUID() != runtimeUid
                    || registeredSentinel == ownerMap.entities_map.end()
                    || !registeredSentinel->second
                    || registeredSentinel->second->list != &entities
                    || !registeredSentinel->second->element
                    || static_cast<Entity*>(registeredSentinel->second->element)->getUID()
                        != runtimeUid)
                {
                    error = "engine graph restore failed to preserve shared sentinel registry ownership";
                    rollbackGraph(ownerMap, entities, inventory,
                        oldEntityAllocator, oldItemAllocator);
                    return false;
                }
            }
            else if (!entity->restoreRuntimeUID(runtimeUid))
            {
                error = "engine rejected exact runtime UID restoration";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            entity->persistentID = record.at("persistent_id").get<Sint32>();
            if (record.at("behavior") == "player")
            {
                entity->behavior = &actPlayer;
            }
            else if (record.at("behavior") == "player_limb_slot0")
            {
                entity->behavior = &actPlayerLimb;
            }
            else if (record.at("behavior") == "flame")
            {
                entity->behavior = &actFlame;
            }
			else if (record.at("behavior") == "path_preview")
			{
				entity->behavior = &actMagicRangefinder;
			}
			else if (record.at("behavior") == "hud_weapon")
			{
				entity->behavior = &actHudWeapon;
			}
			else if (record.at("behavior") == "hud_arm")
			{
				entity->behavior = &actHudArm;
			}
			else if (record.at("behavior") == "hud_left_hand_magic")
			{
				entity->behavior = &actLeftHandMagic;
			}
			else if (record.at("behavior") == "hud_right_hand_magic")
			{
				entity->behavior = &actRightHandMagic;
			}
			else if (record.at("behavior") == "hud_magic_rangefinder")
			{
				entity->behavior = &actMagicRangefinder;
			}
			else if (record.at("behavior") == "hud_shield")
			{
				entity->behavior = &actHudShield;
			}
			else if (record.at("behavior") == "hud_additional")
			{
				entity->behavior = &actHudAdditional;
			}
			else if (record.at("behavior") == "hud_arrow_model")
			{
				entity->behavior = &actHudArrowModel;
			}
			else if (record.at("behavior") == "hud_additional2")
			{
				entity->behavior = &actHudAdditional2;
			}
			else if (record.at("behavior") == "player_nametag_slot0")
			{
				entity->behavior = &actSpriteNametag;
			}
            else if (record.at("behavior") == "item")
            {
                entity->behavior = &actItem;
            }
            else if (record.at("behavior") == "gate")
            {
                entity->behavior = &actGate;
            }
            else if (record.at("behavior") == "ceiling_tile")
            {
                entity->behavior = &actCeilingTile;
            }
            else if (record.at("behavior") == "assist_shrine")
            {
                entity->behavior = &actAssistShrine;
            }
            else if (record.at("behavior") == "light_source")
            {
                entity->behavior = &actLightSource;
            }
            else if (record.at("behavior") == "floor_decoration")
            {
                entity->behavior = &actFloorDecoration;
            }
            else if (record.at("behavior") == "circuit")
            {
                entity->behavior = &actCircuit;
            }
            else if (record.at("behavior") == "permanent_trap")
            {
                entity->behavior = &actTrapPermanent;
            }
            else if (record.at("behavior") == "furniture_table_init")
            {
                entity->behavior = &actFurniture;
            }
            else if (record.at("behavior") == "furniture_chair_init")
            {
                entity->behavior = &actFurniture;
            }
            else if (record.at("behavior") == "furniture_table_active"
                || record.at("behavior") == "furniture_chair_active")
            {
                entity->behavior = &actFurniture;
            }
            else if (record.at("behavior") == "passive_collider_decoration"
                || record.at("behavior") == "solid_passive_collider_decoration")
            {
                entity->behavior = &actColliderDecoration;
            }
            else if (record.at("behavior") == "switch")
            {
                entity->behavior = &actSwitch;
            }
            else if (record.at("behavior") == "door")
            {
                entity->behavior = &actDoor;
            }
            else if (record.at("behavior") == "door_frame")
            {
                entity->behavior = &actDoorFrame;
            }
            else if (record.at("behavior") == "torch_first_tick"
                || record.at("behavior") == "torch_active")
            {
                entity->behavior = &actTorch;
            }
            else if (record.at("behavior") == "ladder_first_tick"
                || record.at("behavior") == "ladder_idle")
            {
                entity->behavior = &actLadder;
            }
            else if (record.at("behavior") == "sound_source_off_first_tick"
                || record.at("behavior") == "sound_source_off_idle")
            {
                entity->behavior = &actSoundSource;
            }
            else if (record.at("behavior") == "magic_light_ball_flicker_on"
                || record.at("behavior") == "magic_light_ball_flicker_off")
            {
                entity->behavior = &actMagiclightBall;
            }
            else if (record.at("behavior") != "none"
                && record.at("behavior") != "switch_base")
            {
                error = "engine graph restore encountered unsupported Entity behavior identity '"
                    + record.at("behavior").get<std::string>() + "' (runtime UID "
                    + std::to_string(runtimeUid) + ")";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            entity->ticks = record.at("age_ticks").get<Uint32>();
            entity->playableFloor = static_cast<PlayableFloorId>(
                record.at("playable_floor").get<int>());
            entity->authoredMapLayer = static_cast<Sint16>(
                record.at("authored_map_layer").get<int>());
            entity->spatialRevision = record.at("spatial_revision").get<std::uint64_t>();
            entity->followerVerticalNavigationActive =
                record.at("follower_vertical_navigation_active").get<bool>();
            entity->hostileVerticalNavigationActive =
                record.at("hostile_vertical_navigation_active").get<bool>();
            entity->hostileVerticalNavigationTarget =
                record.at("hostile_vertical_navigation_target").get<Uint32>();
            entity->playableZStairTraversalActive =
                record.at("playable_z_stair_traversal_active").get<bool>();
            entity->persistentDynamicMonster =
                record.at("persistent_dynamic_monster").get<bool>();
            entity->ranbehavior = record.at("behavior_ran").get<bool>();
            entity->authoredItemStableID =
                record.at("authored_item_stable_id").get<std::string>();
            entity->playableFloorTransitionEnabled =
                record.at("playable_floor_transition_enabled").get<bool>();
            entity->playableFloorTransitionDestination = static_cast<PlayableFloorId>(
                record.at("playable_floor_transition_destination").get<Sint32>());
            entity->playableFloorTransitionTargetPersistentID =
                record.at("playable_floor_transition_target_id").get<Sint32>();
            const Json& layerTransition = record.at("vertical_layer_transition");
            entity->verticalLayerTransitionDelta =
                layerTransition[0].get<Sint16>();
            entity->verticalLayerTransitionModel =
                layerTransition[1].get<Sint32>();
            entity->verticalLayerTransitionRotation =
                layerTransition[2].get<Sint16>();
            entity->verticalLayerTransitionYawDegrees =
                layerTransition[3].get<Sint16>();
            entity->verticalLayerTransitionScalePercent =
                layerTransition[4].get<Sint32>();
            entity->verticalLayerTransitionPitch =
                layerTransition[5].get<Sint16>();
            entity->verticalLayerTransitionRoll =
                layerTransition[6].get<Sint16>();
            const Json& position = record.at("position");
            const Json& rotation = record.at("rotation");
            const Json& velocity = record.at("velocity");
            entity->x = position[0].get<real_t>();
            entity->y = position[1].get<real_t>();
            entity->z = position[2].get<real_t>();
            entity->yaw = rotation[0].get<real_t>();
            entity->pitch = rotation[1].get<real_t>();
            entity->roll = rotation[2].get<real_t>();
            entity->vel_x = velocity[0].get<real_t>();
            entity->vel_y = velocity[1].get<real_t>();
            entity->vel_z = velocity[2].get<real_t>();
            const Json& focal = record.at("focal");
            const Json& scale = record.at("scale");
            const Json& size = record.at("size");
            const Json& networkPosition = record.at("network_position");
            const Json& networkRotation = record.at("network_rotation");
            const Json& networkUpdateTicks = record.at("network_update_ticks");
            const Json& generationRoom = record.at("generation_room");
            entity->focalx = focal[0].get<real_t>();
            entity->focaly = focal[1].get<real_t>();
            entity->focalz = focal[2].get<real_t>();
            entity->scalex = scale[0].get<real_t>();
            entity->scaley = scale[1].get<real_t>();
            entity->scalez = scale[2].get<real_t>();
            entity->sizex = size[0].get<Sint32>();
            entity->sizey = size[1].get<Sint32>();
            entity->new_x = networkPosition[0].get<real_t>();
            entity->new_y = networkPosition[1].get<real_t>();
            entity->new_z = networkPosition[2].get<real_t>();
            entity->new_yaw = networkRotation[0].get<real_t>();
            entity->new_pitch = networkRotation[1].get<real_t>();
            entity->new_roll = networkRotation[2].get<real_t>();
            entity->lastupdate = networkUpdateTicks[0].get<Uint32>();
            entity->lastupdateserver = networkUpdateTicks[1].get<Uint32>();
            entity->mapGenerationRoomX = generationRoom[0].get<int>();
            entity->mapGenerationRoomY = generationRoom[1].get<int>();
            if (!restoreInterpolationState(record.at("interpolation_previous"),
                    entity->lerpPreviousState)
                || !restoreInterpolationState(record.at("interpolation_current"),
                    entity->lerpCurrentState)
                || !restoreInterpolationState(record.at("interpolation_render"),
                    entity->lerpRenderState))
            {
                error = "engine Entity interpolation state could not be restored";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            entity->lerp_ox = record.at("interpolation_offsets")[0].get<real_t>();
            entity->lerp_oy = record.at("interpolation_offsets")[1].get<real_t>();
            entity->bNeedsRenderPositionInit =
                record.at("interpolation_flags")[0].get<bool>();
            entity->bUseRenderInterpolation =
                record.at("interpolation_flags")[1].get<bool>();
            entity->parent = record.at("parent_uid").get<Uint32>();
            for (std::size_t index = 0; index < NUMENTITYSKILLS; ++index)
                entity->skill[index] = record["skills"][index].get<Sint32>();
            for (std::size_t index = 0; index < NUMENTITYFSKILLS; ++index)
                entity->fskill[index] = record["floating_skills"][index].get<real_t>();
            for (std::size_t index = 0; index < 24; ++index)
                entity->flags[index] = record["flags"][index].get<bool>();
			if (record.at("behavior") == "player_nametag_slot0")
			{
				// The source initializer marks the visual Player tag non-dithered.
				// This presentation field is not part of Entity graph records, so
				// derive it from this exact behavior identity during reconstruction.
				entity->ditheringDisabled = true;
			}
            if (!restoreEntityRngState(record.at("entity_rng"), *entity, error))
            {
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            const std::string text = record.at("text").get<std::string>();
            if (!text.empty())
            {
                entity->setEntityString(text.c_str());
            }
        }

        // Constructors register nodes as they create objects, but isolated
        // restoration must preserve the serialized list order exactly. Re-link
        // the existing nodes in the already validated registration_order
        // sequence without allocating or changing any Entity identity.
        if (!created.empty())
        {
            entities.first = created.front()->mynode;
            entities.last = created.back()->mynode;
            for (std::size_t index = 0; index < created.size(); ++index)
            {
                node_t* const node = created[index]->mynode;
                node->list = &entities;
                node->prev = index == 0 ? nullptr : created[index - 1]->mynode;
                node->next = index + 1 == created.size()
                    ? nullptr : created[index + 1]->mynode;
            }
        }

        std::unordered_map<std::uint32_t, Entity*> byUid;
        constexpr std::uint32_t sharedSentinelUid =
            static_cast<std::uint32_t>(-3);
        for (Entity* entity : created)
        {
            // Shared sentinel records intentionally repeat UID -3. Payload
            // validation forbids sentinels from participating in parent,
            // child, and bodypart references, so only unique identities belong
            // in this relationship-resolution table.
            if (entity->getUID() == sharedSentinelUid)
            {
                continue;
            }
            if (!byUid.emplace(entity->getUID(), entity).second)
            {
                error = "reconstructed non-sentinel runtime UID is not unique: "
                    + std::to_string(entity->getUID());
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
        }
        for (std::size_t index = 0; index < entityRecords.size(); ++index)
        {
            Entity* parent = created[index];
            if (entityRecords[index].contains("bodypart_uids"))
            {
                const Json& bodypartValues = entityRecords[index]["bodypart_uids"];
                parent->bodyparts.reserve(bodypartValues.size());
                for (const Json& bodypartUid : bodypartValues)
                {
                    parent->bodyparts.push_back(
                        byUid.at(bodypartUid.get<std::uint32_t>()));
                }
            }
            std::vector<std::pair<std::size_t, Entity*>> orderedChildren;
            const Json& childValues = entityRecords[index]["children"];
            orderedChildren.reserve(childValues.size());
            for (std::size_t childIndex = 0;
                childIndex < childValues.size(); ++childIndex)
            {
                const std::size_t order = entityRecords[index].contains("child_orders")
                    ? entityRecords[index]["child_orders"][childIndex].get<std::size_t>()
                    : childIndex;
                orderedChildren.emplace_back(order,
                    byUid.at(childValues[childIndex].get<std::uint32_t>()));
            }
            std::sort(orderedChildren.begin(), orderedChildren.end(),
                [](const auto& lhs, const auto& rhs) {
                    return lhs.first < rhs.first;
                });
            for (const auto& child : orderedChildren)
            {
                node_t* node = list_AddNodeLast(&parent->children);
                if (!node)
                {
                    error = "could not allocate a reconstructed Entity child relationship node";
                    rollbackGraph(ownerMap, entities, inventory,
                        oldEntityAllocator, oldItemAllocator);
                    return false;
                }
                node->element = child.second;
                node->deconstructor = &emptyRelationshipDeconstructor;
                node->size = sizeof(Entity*);
            }
        }
        std::vector<std::pair<std::size_t, node_t*>> worldUINodes;
        for (std::size_t index = 0; index < entityRecords.size(); ++index)
        {
            if (entityRecords[index].at("world_ui_registered").get<bool>())
            {
                node_t* const node = list_AddNodeLast(ownerMap.worldUI);
                if (!node)
                {
                    error = "could not allocate a reconstructed world-UI alias node";
                    rollbackGraph(ownerMap, entities, inventory,
                        oldEntityAllocator, oldItemAllocator);
                    return false;
                }
                node->element = created[index];
                node->deconstructor = &emptyRelationshipDeconstructor;
                node->size = sizeof(Entity);
                created[index]->myWorldUIListNode = node;
                worldUINodes.emplace_back(
                    entityRecords[index].at("world_ui_order").get<std::size_t>(),
                    node);
            }
        }
        for (const Json& record : worldUITooltipRecords)
        {
            Entity* tooltip = new Entity(-1, 1, ownerMap.worldUI, nullptr);
            if (!tooltip->mynode || tooltip->mynode->list != ownerMap.worldUI
                || tooltip->mynode->element != tooltip
                || tooltip->mynode->deconstructor != &entityDeconstructor
                || tooltip->mynode->size != sizeof(Entity))
            {
                if (!tooltip->mynode)
                {
                    delete tooltip;
                }
                error = "world-UI tooltip constructor failed to register its primary owner node";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }

            tooltip->setUID(static_cast<Uint32>(-20));
            tooltip->persistentID = record.at("persistent_id").get<Sint32>();
            tooltip->sprite = record.at("sprite").get<Sint32>();
            tooltip->behavior = &actSpriteWorldTooltip;
            tooltip->parent = record.at("parent_uid").get<Uint32>();
            tooltip->ticks = record.at("age_ticks").get<Uint32>();
            tooltip->playableFloor = static_cast<PlayableFloorId>(
                record.at("playable_floor").get<Sint32>());
            tooltip->authoredMapLayer = static_cast<Sint16>(
                record.at("authored_map_layer").get<Sint32>());
            tooltip->spatialRevision = record.at("spatial_revision").get<std::uint64_t>();
            tooltip->ranbehavior = record.at("behavior_ran").get<bool>();
            const Json& position = record.at("position");
            const Json& rotation = record.at("rotation");
            const Json& velocity = record.at("velocity");
            const Json& focal = record.at("focal");
            const Json& scale = record.at("scale");
            const Json& size = record.at("size");
            const Json& networkPosition = record.at("network_position");
            const Json& networkRotation = record.at("network_rotation");
            const Json& networkTicks = record.at("network_update_ticks");
            const Json& generationRoom = record.at("generation_room");
            tooltip->x = position[0].get<real_t>();
            tooltip->y = position[1].get<real_t>();
            tooltip->z = position[2].get<real_t>();
            tooltip->yaw = rotation[0].get<real_t>();
            tooltip->pitch = rotation[1].get<real_t>();
            tooltip->roll = rotation[2].get<real_t>();
            tooltip->vel_x = velocity[0].get<real_t>();
            tooltip->vel_y = velocity[1].get<real_t>();
            tooltip->vel_z = velocity[2].get<real_t>();
            tooltip->focalx = focal[0].get<real_t>();
            tooltip->focaly = focal[1].get<real_t>();
            tooltip->focalz = focal[2].get<real_t>();
            tooltip->scalex = scale[0].get<real_t>();
            tooltip->scaley = scale[1].get<real_t>();
            tooltip->scalez = scale[2].get<real_t>();
            tooltip->sizex = size[0].get<Sint32>();
            tooltip->sizey = size[1].get<Sint32>();
            tooltip->new_x = networkPosition[0].get<real_t>();
            tooltip->new_y = networkPosition[1].get<real_t>();
            tooltip->new_z = networkPosition[2].get<real_t>();
            tooltip->new_yaw = networkRotation[0].get<real_t>();
            tooltip->new_pitch = networkRotation[1].get<real_t>();
            tooltip->new_roll = networkRotation[2].get<real_t>();
            tooltip->lastupdate = networkTicks[0].get<Uint32>();
            tooltip->lastupdateserver = networkTicks[1].get<Uint32>();
            tooltip->mapGenerationRoomX = generationRoom[0].get<int>();
            tooltip->mapGenerationRoomY = generationRoom[1].get<int>();
            if (!restoreInterpolationState(record.at("interpolation_previous"),
                    tooltip->lerpPreviousState)
                || !restoreInterpolationState(record.at("interpolation_current"),
                    tooltip->lerpCurrentState)
                || !restoreInterpolationState(record.at("interpolation_render"),
                    tooltip->lerpRenderState))
            {
                error = "world-UI tooltip interpolation state could not be restored";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            const Json& offsets = record.at("interpolation_offsets");
            const Json& interpolationFlags = record.at("interpolation_flags");
            tooltip->lerp_ox = offsets[0].get<real_t>();
            tooltip->lerp_oy = offsets[1].get<real_t>();
            tooltip->bNeedsRenderPositionInit = interpolationFlags[0].get<bool>();
            tooltip->bUseRenderInterpolation = interpolationFlags[1].get<bool>();
            const Json& skills = record.at("skills");
            const Json& floatingSkills = record.at("floating_skills");
            const Json& flags = record.at("flags");
            for (std::size_t index = 0; index < skills.size(); ++index)
            {
                tooltip->skill[index] = skills[index].get<Sint32>();
            }
            for (std::size_t index = 0; index < floatingSkills.size(); ++index)
            {
                tooltip->fskill[index] = floatingSkills[index].get<real_t>();
            }
            for (std::size_t index = 0; index < flags.size(); ++index)
            {
                tooltip->flags[index] = flags[index].get<bool>();
            }
            tooltip->ditheringDisabled = record.at("dithering_disabled").get<bool>();
            worldUINodes.emplace_back(
                record.at("registration_order").get<std::size_t>(),
                tooltip->mynode);
        }
        std::sort(worldUINodes.begin(), worldUINodes.end(),
            [](const auto& left, const auto& right) {
                return left.first < right.first;
            });
        if (!worldUINodes.empty())
        {
            if (!ownerMap.worldUI
                || ownerMap.worldUI->size != worldUINodes.size())
            {
                error = "reconstructed world-UI list owner or registration count is invalid";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            ownerMap.worldUI->first = worldUINodes.front().second;
            ownerMap.worldUI->last = worldUINodes.back().second;
            for (std::size_t index = 0; index < worldUINodes.size(); ++index)
            {
                node_t* const node = worldUINodes[index].second;
                if (!node || worldUINodes[index].first != index)
                {
                    error = "reconstructed world-UI registration order is incomplete";
                    rollbackGraph(ownerMap, entities, inventory,
                        oldEntityAllocator, oldItemAllocator);
                    return false;
                }
                node->list = ownerMap.worldUI;
                node->prev = index == 0 ? nullptr : worldUINodes[index - 1].second;
                node->next = index + 1 == worldUINodes.size()
                    ? nullptr : worldUINodes[index + 1].second;
            }
            ownerMap.worldUI->size = worldUINodes.size();
        }
        AutomatiaDetachedWorld::EntityRegistrationContext* detachedContext =
            AutomatiaDetachedWorld::registrationContextFor(&entities);
        for (const Json& itemRecord : itemRecords)
        {
            if (!allocateRuntimeItem(inventory, itemRecord, detachedContext))
            {
                error = "could not allocate an isolated runtime inventory item";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
        }
        const std::size_t sharedSentinelCount = static_cast<std::size_t>(
            std::count_if(entityRecords.begin(), entityRecords.end(),
                [](const Json& record) {
                    return record.at("runtime_uid").get<std::uint32_t>()
                        == static_cast<std::uint32_t>(-3);
                }));
        const std::size_t expectedEntityRegistryCount = entityRecords.size()
            - sharedSentinelCount + (sharedSentinelCount != 0 ? 1 : 0);
        if (entities.size != entityRecords.size()
            || ownerMap.entities_map.size() != expectedEntityRegistryCount
            || inventory.size != itemRecords.size())
        {
            error = "reconstructed graph failed list ownership/count validation";
            rollbackGraph(ownerMap, entities, inventory,
                oldEntityAllocator, oldItemAllocator);
            return false;
        }
        for (std::size_t index = 0; index < created.size(); ++index)
        {
            Entity* entity = created[index];
            const Json& record = entityRecords[index];
            if (!nodeIsRegisteredEntity(ownerMap, entity->mynode, entity)
                || !validFloor(ownerMap, entity->playableFloor))
            {
                error = "reconstructed entity registry or floor ownership validation failed";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
            if (record.at("creature_registered").get<bool>()
                && (!ownerMap.creatures || !entity->myCreatureListNode
                    || entity->myCreatureListNode->list != ownerMap.creatures
                    || entity->myCreatureListNode->element != entity))
            {
                error = "reconstructed creature-list ownership validation failed";
                rollbackGraph(ownerMap, entities, inventory,
                    oldEntityAllocator, oldItemAllocator);
                return false;
            }
        }
        *allocator = savedNextEntityUid;
        *itemUidAllocator = savedNextItemUid;
        if (restoredEntities)
        {
            *restoredEntities = created;
        }
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        error = "engine graph reconstruction failed: "
            + std::string(exception.what());
        rollbackGraph(ownerMap, entities, inventory,
            oldEntityAllocator, oldItemAllocator);
        return false;
    }
}
}
