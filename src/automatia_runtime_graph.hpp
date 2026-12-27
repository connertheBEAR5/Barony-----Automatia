#pragma once

#include "automatia_bug_capsule.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct map_t;
struct list_t;
class Entity;
class Player;
struct cameravars_t;

namespace AutomatiaDetachedWorld
{
class CandidateMap;
struct LightmapAccumulatorState;
}

namespace AutomatiaRuntimeGraph
{
using Json = AutomatiaBugCapsule::Json;

struct DeferredRuntimeLightDescriptor
{
	std::uint32_t ownerEntityUid = 0;
	Json value;
};

// Pointer-free persistent state owned by the production Player HUD callback pair.
// This DTO deliberately excludes process-local audio handles. Capture is rejected
// while a bow-draw channel or spell-cast manager is active until those resources
// have a verified reconstruction contract.
bool capturePlayerHudCallbackState(
    const Player& player,
    const map_t& ownerMap,
    Json& state,
    std::string& error,
    const cameravars_t* stagedCamera = nullptr
);

// Validates the complete HUD callback DTO and its live Entity UID/role/slot
// relationships without changing the Player or map.
bool validatePlayerHudCallbackState(
    const Json& state,
    const Player& player,
    const map_t& ownerMap,
    std::string& error
);

// Rebinds validated pointer-free HUD callback UIDs to candidate-owned Entities and stages
// camera shake in caller-owned candidate storage. It does not mutate global
// camera state or publish the candidate.
bool restorePlayerHudCallbackState(
    Player& player,
    const Json& state,
    map_t& ownerMap,
    cameravars_t& stagedCamera,
    std::string& error
);

// Captures bounded source-world geometry and exact aggregate lightmap state.
// Missing explicit-floor buffers are materialized through production accessors
// as zero baselines. This projection does not validate or serialize Entity
// ownership, and must not be treated as proof that the map is reconstructible.
bool captureLiveMapGeometryObservation(
    const map_t& source,
    const std::string& mapInstance,
    Json& geometry,
    std::string& error
);

// Captures live, registered engine objects. The returned graph is a bounded
// restoration payload, not a diagnostic projection or a canonical hash. The
// current graph contract is version 44 and includes a tagged child-layout mirror
// for registered Entity UID, per-slot channel Spell, and owner-bound non-player
// Stat child references and a separately versioned Stat wire DTO, exact
// raw/smoothed aggregate lightmap state, Entity-child ordering,
// typed per-slot channelled Spell projections, bounded callback-owned runtime
// Light descriptors with exact bounded per-tile contribution fields, ordered
// Light-list accumulation order, Entity::bodyparts UID references, pointer-free
// per-Player HUD callback bindings, and the scoped primary single-player
// actPlayerLimb callback identity.
bool captureRegisteredObjectGraph(
    const map_t& ownerMap,
    const std::string& mapInstance,
    const list_t& inventory,
    std::uint32_t inventoryOwnerEntityUid,
    std::uint32_t nextEntityUid,
    std::uint32_t nextItemUid,
    Json& payload,
    std::string& error,
	const Player* isolatedPlayerBinding = nullptr,
	const std::vector<const Player*>* isolatedPlayerBindings = nullptr,
	const std::vector<const list_t*>* isolatedChannelSpellLists = nullptr,
	// Candidate-only round-trip validation may pass serialized map-affine Light
	// DTOs that have already been validated and are intentionally deferred until
	// transactional active-map publication. Live source capture must leave this
	// null and require actual owned Light resources.
		const std::vector<DeferredRuntimeLightDescriptor>* deferredRuntimeLights = nullptr,
		// Candidate round-trip validation supplies isolated camera state so HUD DTO
		// recapture does not read the process-global camera array.
		const std::vector<const cameravars_t*>* isolatedPlayerCameras = nullptr,
		// Candidate graph round-trip supplies decoded exact accumulator state
		// instead of reading process-global lightmaps owned by another active map.
		const AutomatiaDetachedWorld::LightmapAccumulatorState*
			isolatedLightmapAccumulators = nullptr
);

// Validates a serialized graph without touching global engine state. Production
// capsule preflight calls this before save/world initialization can mutate state.
bool validateRegisteredObjectGraphPayload(
    const Json& payload,
    const std::string& expectedMapInstance,
    std::string& error
);

// Rebuilds only the explicitly scoped core map geometry into an empty,
// independently owned candidate. It does not reconstruct full world state.
bool reconstructCoreMapGeometry(
    const Json& geometry,
    AutomatiaDetachedWorld::CandidateMap& candidate,
	std::string& error,
	const std::string& expectedMapInstance = {}
);

// Reconstructs the deliberately narrow supported graph into an empty isolated
// map context. Failure rolls back every list node and registry entry created by
// the operation. This is not yet a whole-capsule/native deterministic restore.
bool reconstructRegisteredObjectGraph(
    const Json& payload,
    const std::string& expectedMapInstance,
    map_t& ownerMap,
    list_t& entities,
    list_t& inventory,
    std::string& error,
    std::vector<Entity*>* restoredEntities = nullptr,
    bool deferOwnedSpellChildren = false
);
}
