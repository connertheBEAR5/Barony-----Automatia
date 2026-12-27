/*-------------------------------------------------------------------------------

	BARONY
	File: paths.hpp
	Desc: paths.cpp header file

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <cstdint>
#include <utility>
#include <vector>

struct map_t;
class TileEntityListHandler;

struct CandidatePathMaps
{
	std::vector<int> grounded;
	std::vector<int> flying;
};

struct CandidateGateNode
{
	int x = 0;
	int y = 0;
	int zone1 = 0;
	int zone2 = 0;
	int direction = 0;
	std::uint32_t uid = 0;
};

struct CandidateGateLink
{
	int destinationZone = 0;
	std::size_t gateIndex = 0;
};

struct CandidateGateGraph
{
	int numSubzones = 1;
	std::vector<int> subzones;
	std::vector<CandidateGateNode> gates;
	std::vector<std::pair<int, int>> edges;
	std::vector<std::vector<CandidateGateLink>> adjacency;
};

struct CandidateGateGraphs
{
	CandidateGateGraph grounded;
	CandidateGateGraph flying;
};

// Owns a reversible publication of candidate path zones and gate runtime
// topology. prepare is allocation-only. publish requires the candidate map
// payload to be active, and detach restores the displaced runtime state.
class CandidatePathRuntimeBinding
{
public:
	CandidatePathRuntimeBinding();
	~CandidatePathRuntimeBinding();
	CandidatePathRuntimeBinding(CandidatePathRuntimeBinding&&) noexcept;
	CandidatePathRuntimeBinding& operator=(CandidatePathRuntimeBinding&&) noexcept;
	CandidatePathRuntimeBinding(const CandidatePathRuntimeBinding&) = delete;
	CandidatePathRuntimeBinding& operator=(const CandidatePathRuntimeBinding&) = delete;

	bool prepare(const map_t& candidate, const CandidatePathMaps& pathMaps,
		const CandidateGateGraphs& gateGraphs, std::string& error);
	bool publish(const map_t& activeCandidate, std::string& error);
	bool matchesCandidatePayload(const map_t& candidate) const noexcept;
	// A published candidate binding can adopt an already-prepared return map
	// without allocating. The replacement's prepared path buffers and GateGraphs
	// become this binding's displaced runtime, ready for detach() at deactivation.
	bool canReplaceDisplacedRuntime(
		const CandidatePathRuntimeBinding& replacement,
		const map_t& displacedMap) const noexcept;
	bool replaceDisplacedRuntime(
		CandidatePathRuntimeBinding& replacement,
		const map_t& displacedMap) noexcept;
	// After publication, transfer the active path arrays to MapInstance while
	// retaining detach capability until the enclosing world commit is final.
	bool takePublishedPathMaps(
		int*& grounded, int*& flying, int& pathZone) noexcept;
	bool canCommitPublishedOwnership() const noexcept;
	// Finalizes publication after the enclosing world identity commits. This
	// transfers the active path buffers and retires displaced GateGraph state
	// without allocation or a recoverable failure path.
	void commitPublishedOwnership(
		int*& grounded, int*& flying, int& pathZone) noexcept;
	void detach() noexcept;
	bool ready() const noexcept;
	bool published() const noexcept;

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

extern int* pathMapFlying;
extern int* pathMapGrounded;
extern int pathMapZone;

// pathnode struct
typedef struct pathnode
{
	Sint32 x = 0, y = 0;     // location
	Uint32 g = 0, h = 0;     // heuristic info
	Sint32 px = -1, py = -1; // parent location
} pathnode_t;

// Candidate-only A* query over caller-prepared candidate path zones and gate
// topology. The returned nodes omit the start tile, matching generatePath's
// path-list convention. This is not a replacement for actor-specific
// generatePath behavior.
bool generatePathOnCandidateMap(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	const std::vector<int>& pathMap, const CandidateGateGraph& gateGraph,
	int x1, int y1, int x2, int y2,
	std::vector<pathnode_t>& result, std::string& error,
	int maxExpandedNodes = 10000,
	Entity* mover = nullptr, Entity* target = nullptr);

// function prototypes
Uint32 heuristic(int x1, int y1, int x2, int y2);
enum GeneratePathTypes : int
{
	GENERATE_PATH_DEFAULT,
	GENERATE_PATH_BOULDER_BREAK,
	GENERATE_PATH_BOSS_TRACKING_IDLE,
	GENERATE_PATH_BOSS_TRACKING_HUNT,
	GENERATE_PATH_IDLE_WALK,
	GENERATE_PATH_TO_HUNT_MONSTER_TARGET,
	GENERATE_PATH_ALLY_FOLLOW,
	GENERATE_PATH_ALLY_FOLLOW2,
	GENERATE_PATH_INTERACT_MOVE,
	GENERATE_PATH_MONSTER_MOVE_BACKWARDS,
	GENERATE_PATH_PLAYER_ALLY_MOVETO,
	GENERATE_PATH_PLAYER_GYRO_RETURN,
	GENERATE_PATH_CHECK_EXIT,
	GENERATE_PATH_MOVEASIDE,
	GENERATE_PATH_ACHIEVEMENT
};
extern int lastGeneratePathTries;
list_t* generatePath(int x1, int y1, int x2, int y2, Entity* my, Entity* target, GeneratePathTypes pathingType, bool lavaIsPassable = false);
bool generatePathExists(int x1, int y1, int x2, int y2, Entity* my, Entity* target, GeneratePathTypes pathingType, bool lavaIsPassable = false);
// Query the same existing A* on an explicit playable floor without assigning
// AI state or firing monster/follower path success/failure callbacks.
list_t* generatePathOnPlayableFloor(
	int x1, int y1, int x2, int y2,
	PlayableFloorId playableFloor,
	Entity* my, Entity* target,
	GeneratePathTypes pathingType,
	bool lavaIsPassable = false);
void generatePathMaps();
// Builds the grounded/flying connected-zone maps for a candidate without
// replacing process-global path maps, invalidating playable-floor caches, or
// rebuilding the active world's GateGraph.
bool prepareCandidatePathMaps(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	CandidatePathMaps& result, std::string& error);
// Prepares gate-separated subzones and edge topology for both candidate path
// maps without reading or mutating the active world's global GateGraph objects.
bool prepareCandidateGateGraphs(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	const CandidatePathMaps& pathMaps, CandidateGateGraphs& result,
	std::string& error);
// Queries gate-separated candidate subzone connectivity without consulting
// active-world GateGraph state, UID lookup, or the active tile index.
bool candidateGateRouteExists(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	const CandidateGateGraph& graph, int sourceZone, int destinationZone);
// Invalidates cached path maps for explicit playable-floor geometry after a
// floor tile or map geometry mutation.
#ifdef EDITOR
// The editor shares playable_z_map.cpp but does not link the runtime path-map
// implementation. It has no cached AI path maps to invalidate.
inline void invalidatePlayableFloorPathMaps() {}
#else
void invalidatePlayableFloorPathMaps();
#endif
// return true if an entity is blocks pathing
bool isPathObstacle(Entity* entity);
int pathCheckObstacle(int x, int y, Entity* my, Entity* target);
void updateGatePath(Entity& entity);
