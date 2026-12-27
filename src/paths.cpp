/*-------------------------------------------------------------------------------

	BARONY
	File: paths.cpp
	Desc: contains functions to generate paths through a level

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "game.hpp"
#include "stat.hpp"
#include "entity.hpp"
#include "monster.hpp"
#include "collision.hpp"
#include "paths.hpp"
#include "items.hpp"
#include "net.hpp"
#include "magic/magic.hpp"
#include "magic/illusion_magic.hpp"
#include "mod_tools.hpp"

#include <exception>
#include <limits>
#include <cassert>

int* pathMapFlying = NULL;
int* pathMapGrounded = NULL;
int pathMapZone = 1;

namespace
{
bool playableFloorPathTileOpen(
	const Sint32* floorTiles, const int tileColumnBase, const int layerOffset,
	const int y,
	const bool flying)
{
	const int index = y * MAPLAYERS + tileColumnBase;
	const int floorLayer = FLOORLAYER + layerOffset;
	const int obstacleLayer = OBSTACLELAYER + layerOffset;
	const Sint32 floorTile = floorTiles && floorLayer < MAPLAYERS
		? floorTiles[index + floorLayer]
		: 0;
	const Sint32 obstacleTile = floorTiles && obstacleLayer < MAPLAYERS
		? floorTiles[index + obstacleLayer]
		: 0;
	if ( obstacleTile != 0 )
	{
		return false;
	}
	if ( flying )
	{
		return true;
	}
	return floorTile != 0
		&& !swimmingtiles[floorTile]
		&& !lavatiles[floorTile];
}

void buildPlayableFloorPathMap(
	std::vector<int>& pathMap, const PlayableFloorId playableFloor,
	const bool flying)
{
	const std::size_t count = static_cast<std::size_t>(map.width) * map.height;
	const auto* floor = map.playableFloors.find(playableFloor);
	const bool derivedFromMapLayers = floor && floor->derivedFromMapLayers;
	const Sint32* floorTiles = derivedFromMapLayers
		? map.tiles
		: map.tilesForPlayableFloor(playableFloor);
	const int layerOffset = derivedFromMapLayers ? playableFloor : 0;
	const int tileColumnStride = MAPLAYERS * map.height;
	const int mapHeight = static_cast<int>(map.height);
	pathMap.resize(count);
	std::fill(pathMap.begin(), pathMap.end(), 0);
	int zone = 1;
	static constexpr int dx[4] = {1, -1, 0, 0};
	static constexpr int dy[4] = {0, 0, 1, -1};
	static thread_local std::vector<std::pair<int, int>> pending;
	static thread_local std::vector<Uint8> walkableTiles;
	if ( pending.capacity() < count )
	{
		pending.reserve(count);
	}
	walkableTiles.resize(count);
	for ( int x = 0; x < map.width; ++x )
	{
		const int tileColumnBase = x * tileColumnStride;
		const int mapColumnBase = x * mapHeight;
		for ( int y = 0; y < map.height; ++y )
		{
			walkableTiles[y + mapColumnBase] = playableFloorPathTileOpen(
				floorTiles, tileColumnBase, layerOffset, y, flying) ? 1 : 0;
		}
	}
	for ( int x = 0; x < map.width; ++x )
	{
		const int mapColumnBase = x * mapHeight;
		for ( int y = 0; y < map.height; ++y )
		{
			const int start = y + mapColumnBase;
			if ( pathMap[start] || !walkableTiles[start] )
			{
				continue;
			}
			pending.clear();
			pending.emplace_back(x, y);
			pathMap[start] = zone;
			for ( std::size_t index = 0; index < pending.size(); ++index )
			{
				const auto [cx, cy] = pending[index];
				for ( int direction = 0; direction < 4; ++direction )
				{
					const int nx = cx + dx[direction];
					const int ny = cy + dy[direction];
					if ( nx < 0 || ny < 0 || nx >= map.width || ny >= map.height )
					{
						continue;
					}
					const int next = ny + nx * mapHeight;
					if ( !pathMap[next] && walkableTiles[next] )
					{
						pathMap[next] = zone;
						pending.emplace_back(nx, ny);
					}
				}
			}
			++zone;
		}
	}
}

}

/*
 * Explicit playable-floor geometry is stable between tile edits. Keep one
 * revision for the process-wide map and let each thread retain its own path
 * map buffers. Derived floors intentionally do not use this cache: their
 * collision view can observe direct writes to the legacy authored layer
 * stack.
 */
static std::uint64_t playableFloorPathMapRevision = 0;

void invalidatePlayableFloorPathMaps()
{
	++playableFloorPathMapRevision;
}

#define STRAIGHTCOST 10
#define DIAGONALCOST 14

class GateGraph
{
	std::unordered_map<int, std::unordered_set<int>> edges;
	static std::uint64_t gateZonePairKey(const int zone1, const int zone2)
	{
		const std::uint32_t first = static_cast<std::uint32_t>(std::min(zone1, zone2));
		const std::uint32_t second = static_cast<std::uint32_t>(std::max(zone1, zone2));
		return static_cast<std::uint64_t>(first)
			| (static_cast<std::uint64_t>(second) << 32);
	}
public:
	GateGraph() : mapSubzones(nullptr) {}
	int* mapSubzones;
	int numSubzones = 1;
	static const int GATE_GRAPH_GROUNDED = 0;
	static const int GATE_GRAPH_FLYING = 1;
	static const int GATE_GRAPH_NUM_PATHMAPS = 2;
	static const int DIR_EASTWEST = 0;
	static const int DIR_NORTHSOUTH = 1;
	int parentMapType = 0;
	bool bIsInit = false;
	struct GateNode_t
	{
		int x, y, zone1, zone2;
		Uint32 uid = 0;
		int direction = 0;
		GateNode_t(int x, int y, int zone1, int zone2, Uint32 uid, int direction) :
			x(x),
			y(y),
			zone1(zone1),
			zone2(zone2),
			uid(uid),
			direction(direction)
		{};
		GateNode_t()
		{
			zone1 = -1;
			zone2 = -1;
			uid = 0;
		}
	};

	//class CachedPaths_t
	//{
	//	bool bDirty = false;
	//public:
	//	std::unordered_map<int, int> path;
	//	void setDirty(bool _bDirty) { bDirty = _bDirty; }
	//	void setPath(std::unordered_map<int, int>& newPath)
	//	{
	//		path = newPath;
	//		bDirty = false;
	//	}
	//	bool isDirty() { return bDirty; }
	//};
	//std::unordered_map<Uint32, CachedPaths_t> cachedPaths; // key: zone/zone*10000

	std::map<int, GateNode_t> gateNodes;
	std::unordered_map<std::uint64_t, std::vector<const GateNode_t*>> gatesByZonePair;
	std::unordered_map<int, std::unordered_set<int>> connectedZones;
	void buildGraph(const int parentMapType);
	void fillPathMap(int x, int y);
	bool generatePath(Entity* my, int x1, int y1, int x2, int y2);
	void reset() noexcept
	{
		if ( mapSubzones )
		{
			free(mapSubzones);
			mapSubzones = nullptr;
		}
		gateNodes.clear();
		gatesByZonePair.clear();
		connectedZones.clear();
		edges.clear();
		//cachedPaths.clear();
		numSubzones = 1;
		bIsInit = false;
	}
	~GateGraph()
	{
		reset();
	}
	void addEdge(int a, int b)
	{
		edges[a].insert(b); // doubly linked
		edges[b].insert(a);
	}
	void swapRuntimeState(GateGraph& other) noexcept
	{
		std::swap(mapSubzones, other.mapSubzones);
		std::swap(numSubzones, other.numSubzones);
		std::swap(parentMapType, other.parentMapType);
		std::swap(bIsInit, other.bIsInit);
		edges.swap(other.edges);
		gateNodes.swap(other.gateNodes);
		gatesByZonePair.swap(other.gatesByZonePair);
		connectedZones.swap(other.connectedZones);
	}
	bool importCandidateGraph(const CandidateGateGraph& candidate,
		const std::size_t cellCount, const int graphType)
	{
		if ( mapSubzones || candidate.subzones.size() != cellCount
			|| candidate.numSubzones < 1
			|| candidate.numSubzones > static_cast<int>(cellCount) + 1 )
		{
			return false;
		}
		mapSubzones = static_cast<int*>(calloc(cellCount, sizeof(int)));
		if ( !mapSubzones )
		{
			return false;
		}
		try
		{
			std::copy(candidate.subzones.begin(), candidate.subzones.end(), mapSubzones);
			numSubzones = candidate.numSubzones;
			parentMapType = graphType;
			for ( const CandidateGateNode& gate : candidate.gates )
			{
				addGate(gate.x, gate.y, gate.zone1, gate.zone2,
					gate.uid, gate.direction);
			}
			for ( const auto& edge : candidate.edges )
			{
				addEdge(edge.first, edge.second);
			}
			// Leave connectedZones empty. isConnected() falls back to BFS over
			// edges, avoiding the legacy all-pairs O(V^2) startup cache build.
			bIsInit = true;
		}
		catch ( ... )
		{
			reset();
			return false;
		}
		return true;
	}
	static GateNode_t defaultGate;
	GateNode_t& getGate(int x, int y)
	{
		Uint32 key = x + 10000 * y;
		auto find = gateNodes.find(key);
		if ( find == gateNodes.end() )
		{
			return defaultGate;
		}
		return (*find).second;
	}
	void addGate(int x, int y, int zone1, int zone2, Uint32 uid, int direction)
	{
		const int key = x + 10000 * y;
		auto existingGate = gateNodes.find(key);
		if ( existingGate != gateNodes.end() )
		{
			const std::uint64_t oldPairKey = gateZonePairKey(
				existingGate->second.zone1, existingGate->second.zone2);
			auto oldPair = gatesByZonePair.find(oldPairKey);
			if ( oldPair != gatesByZonePair.end() )
			{
				for ( auto it = oldPair->second.begin(); it != oldPair->second.end(); ++it )
				{
					if ( *it == &existingGate->second )
					{
						oldPair->second.erase(it);
						break;
					}
				}
				if ( oldPair->second.empty() )
				{
					gatesByZonePair.erase(oldPair);
				}
			}
			existingGate->second = GateNode_t(x, y, zone1, zone2, uid, direction);
		}
		else
		{
			existingGate = gateNodes.emplace(
				key, GateNode_t(x, y, zone1, zone2, uid, direction)).first;
		}
		gatesByZonePair[gateZonePairKey(zone1, zone2)].push_back(&existingGate->second);
	}
	bool isConnected(int start, int end)
	{
		if ( start == end ) { return true; }
		if ( start == 0 || end == 0 ) { return false; }

		const auto connectedFromStart = connectedZones.find(start);
		if ( connectedFromStart != connectedZones.end()
			&& connectedFromStart->second.find(end) != connectedFromStart->second.end() )
		{
			return true;
		}
		const auto connectedFromEnd = connectedZones.find(end);
		if ( connectedFromEnd != connectedZones.end()
			&& connectedFromEnd->second.find(start) != connectedFromEnd->second.end() )
		{
			return true;
		}

		static thread_local std::vector<int> frontier;
		frontier.clear();
		frontier.push_back(start);
		size_t frontierIndex = 0;

		static thread_local std::unordered_set<int> visited;
		visited.clear();
		visited.reserve(edges.size());
		visited.insert(start);
		while ( frontierIndex < frontier.size() )
		{
			int current = frontier[frontierIndex++];
			if ( current == end )
			{
				return true;
			}
			const auto edgeIt = edges.find(current);
			if ( edgeIt == edges.end() )
			{
				continue;
			}
			for ( auto neighbour : edgeIt->second )
			{
				if ( visited.find(neighbour) == visited.end() )
				{
					frontier.push_back(neighbour);
					visited.insert(neighbour);
				}
			}
		}
		return false;
	}

	void getAccessibleNeighbours(int index, bool ignorePassable, std::unordered_set<int>& neighbours)
	{
		neighbours.clear();
		const auto edgeIt = edges.find(index);
		if ( edgeIt == edges.end() )
		{
			return;
		}
		if ( neighbours.bucket_count() < edgeIt->second.size() )
		{
			neighbours.reserve(edgeIt->second.size());
		}
		for ( auto zone : edgeIt->second )
		{
			if ( ignorePassable )
			{
				neighbours.insert(zone);
				continue;
			}

			const auto gatePair = gatesByZonePair.find(gateZonePairKey(index, zone));
			if ( gatePair == gatesByZonePair.end() )
			{
				continue;
			}

			for ( const GateNode_t* gate : gatePair->second )
			{
				// check the physical gate status
				if ( gate )
				{
					list_t* list = checkTileForEntity(gate->x, gate->y);
					bool isImpassable = false;
					if ( list )
					{
						node_t* node;
						for ( node = list->first; node != NULL; node = node->next )
						{
							Entity* entity = (Entity*)node->element;
							if ( entity )
							{
								if ( entity->behavior == &actGate )
								{
									if ( !entity->flags[PASSABLE] )
									{
										isImpassable = true;
									}
									break;
								}
							}
						}
					}
					if ( !isImpassable )
					{
						neighbours.insert(zone);
						break;
					}
				}
			}
		}
	}

	std::unordered_map<int, int> getPath(int start, int end)
	{
		Uint32 key = start + end * 10000;
		if ( end < start )
		{
			key = end + start * 10000;
		}
		/*auto cacheFind = cachedPaths.find(key);
		if ( cacheFind != cachedPaths.end() )
		{
			if ( !cacheFind->second.isDirty() )
			{
				messagePlayer(0, MESSAGE_DEBUG, "Found cached path for key %d", key);
				return cacheFind->second.path;
			}
			else
			{
				messagePlayer(0, MESSAGE_DEBUG, "Found dirty path for key %d", key);
			}
		}*/
		//auto& cachedPath = cachedPaths[key];
		//cachedPath.setDirty(false);

		static thread_local std::vector<int> frontier;
		frontier.clear();
		frontier.push_back(start);
		size_t frontierIndex = 0;

		std::unordered_map<int, int> visited;
		visited.reserve(edges.size());
		visited[start] = start;
		std::unordered_set<int> neighbours;

		while ( frontierIndex < frontier.size() )
		{
			int current = frontier[frontierIndex++];
			if ( current == end )
			{
				return visited;
			}
			getAccessibleNeighbours(current, false, neighbours);
			for ( auto neighbour : neighbours )
			{
				if ( visited.emplace(neighbour, current).second )
				{
					frontier.push_back(neighbour);
				}
			}
		}

		return visited;
	}

	void debugPaths();
};
GateGraph gateGraph[GateGraph::GATE_GRAPH_NUM_PATHMAPS];
GateGraph::GateNode_t GateGraph::defaultGate(-1, -1, -1, -1, 0, GateGraph::DIR_EASTWEST);

struct CandidatePathRuntimeBinding::Impl
{
	GateGraph candidateGraphs[GateGraph::GATE_GRAPH_NUM_PATHMAPS];
	int* candidateGrounded = nullptr;
	int* candidateFlying = nullptr;
	int* displacedGrounded = nullptr;
	int* displacedFlying = nullptr;
	const Sint32* candidateTiles = nullptr;
	list_t* candidateEntities = nullptr;
	unsigned int candidateWidth = 0;
	unsigned int candidateHeight = 0;
	int candidatePathZone = 1;
	int displacedPathZone = 1;
	bool prepared = false;
	bool isPublished = false;

	~Impl()
	{
		detach();
		free(candidateGrounded);
		free(candidateFlying);
	}

	void clearPrepared() noexcept
	{
		for ( GateGraph& graph : candidateGraphs )
		{
			graph.reset();
		}
		free(candidateGrounded);
		free(candidateFlying);
		candidateGrounded = nullptr;
		candidateFlying = nullptr;
		candidateTiles = nullptr;
		candidateEntities = nullptr;
		candidateWidth = 0;
		candidateHeight = 0;
		candidatePathZone = 1;
		prepared = false;
	}

	void detach() noexcept
	{
		if ( !isPublished )
		{
			return;
		}
		pathMapGrounded = displacedGrounded;
		pathMapFlying = displacedFlying;
		pathMapZone = displacedPathZone;
		gateGraph[GateGraph::GATE_GRAPH_GROUNDED].swapRuntimeState(
			candidateGraphs[GateGraph::GATE_GRAPH_GROUNDED]);
		gateGraph[GateGraph::GATE_GRAPH_FLYING].swapRuntimeState(
			candidateGraphs[GateGraph::GATE_GRAPH_FLYING]);
		displacedGrounded = nullptr;
		displacedFlying = nullptr;
		isPublished = false;
	}
};

CandidatePathRuntimeBinding::CandidatePathRuntimeBinding()
	: impl(new (std::nothrow) Impl)
{}

CandidatePathRuntimeBinding::~CandidatePathRuntimeBinding() = default;
CandidatePathRuntimeBinding::CandidatePathRuntimeBinding(
	CandidatePathRuntimeBinding&&) noexcept = default;
CandidatePathRuntimeBinding& CandidatePathRuntimeBinding::operator=(
	CandidatePathRuntimeBinding&&) noexcept = default;

bool CandidatePathRuntimeBinding::prepare(
	const map_t& candidate, const CandidatePathMaps& pathMaps,
	const CandidateGateGraphs& gateGraphs, std::string& error)
{
	error.clear();
	if ( !impl )
	{
		error = "unable to allocate candidate path-runtime binding state";
		return false;
	}
	if ( impl->isPublished )
	{
		error = "cannot replace candidate path runtime while it is published";
		return false;
	}
	impl->clearPrepared();
	if ( !candidate.tiles || !candidate.entities || candidate.width == 0
		|| candidate.height == 0 || candidate.width > 256 || candidate.height > 256 )
	{
		error = "candidate path-runtime binding requires bounded map geometry";
		return false;
	}
	const std::size_t cellCount = static_cast<std::size_t>(candidate.width)
		* static_cast<std::size_t>(candidate.height);
	if ( pathMaps.grounded.size() != cellCount
		|| pathMaps.flying.size() != cellCount )
	{
		error = "candidate path-runtime binding requires complete grounded and flying maps";
		return false;
	}
	try
	{
		impl->candidateGrounded = static_cast<int*>(calloc(cellCount, sizeof(int)));
		impl->candidateFlying = static_cast<int*>(calloc(cellCount, sizeof(int)));
		if ( !impl->candidateGrounded || !impl->candidateFlying )
		{
			error = "unable to allocate candidate path-zone publication buffers";
			impl->clearPrepared();
			return false;
		}
		std::copy(pathMaps.grounded.begin(), pathMaps.grounded.end(), impl->candidateGrounded);
		std::copy(pathMaps.flying.begin(), pathMaps.flying.end(), impl->candidateFlying);
		int maximumZone = 0;
		for ( const int zone : pathMaps.grounded ) maximumZone = std::max(maximumZone, zone);
		for ( const int zone : pathMaps.flying ) maximumZone = std::max(maximumZone, zone);
		if ( maximumZone == std::numeric_limits<int>::max() )
		{
			error = "candidate path-zone counter overflows";
			impl->clearPrepared();
			return false;
		}
		impl->candidatePathZone = maximumZone + 1;
		if ( !impl->candidateGraphs[GateGraph::GATE_GRAPH_GROUNDED].importCandidateGraph(
			gateGraphs.grounded, cellCount, GateGraph::GATE_GRAPH_GROUNDED)
			|| !impl->candidateGraphs[GateGraph::GATE_GRAPH_FLYING].importCandidateGraph(
				gateGraphs.flying, cellCount, GateGraph::GATE_GRAPH_FLYING) )
		{
			error = "candidate GateGraph topology could not be staged";
			impl->clearPrepared();
			return false;
		}
	}
	catch ( ... )
	{
		impl->clearPrepared();
		error = "exception while staging candidate path runtime";
		return false;
	}
	impl->candidateTiles = candidate.tiles;
	impl->candidateEntities = candidate.entities;
	impl->candidateWidth = candidate.width;
	impl->candidateHeight = candidate.height;
	impl->prepared = true;
	return true;
}

bool CandidatePathRuntimeBinding::matchesCandidatePayload(
	const map_t& candidate) const noexcept
{
	return ready() && candidate.tiles == impl->candidateTiles
		&& candidate.entities == impl->candidateEntities
		&& candidate.width == impl->candidateWidth
		&& candidate.height == impl->candidateHeight;
}

bool CandidatePathRuntimeBinding::canReplaceDisplacedRuntime(
	const CandidatePathRuntimeBinding& replacement,
	const map_t& displacedMap) const noexcept
{
	return impl && impl->isPublished
		&& replacement.matchesCandidatePayload(displacedMap)
		&& replacement.impl && !replacement.impl->isPublished
		&& replacement.impl->displacedGrounded == nullptr
		&& replacement.impl->displacedFlying == nullptr;
}

bool CandidatePathRuntimeBinding::replaceDisplacedRuntime(
	CandidatePathRuntimeBinding& replacement,
	const map_t& displacedMap) noexcept
{
	if (!canReplaceDisplacedRuntime(replacement, displacedMap))
	{
		return false;
	}

	// The active candidate binding keeps its candidate path arrays and graph in
	// place. Replace only the saved source runtime with the separately prepared
	// destination resources, retiring the old saved graph after the swaps.
	impl->displacedGrounded = replacement.impl->candidateGrounded;
	impl->displacedFlying = replacement.impl->candidateFlying;
	impl->displacedPathZone = replacement.impl->candidatePathZone;
	replacement.impl->candidateGrounded = nullptr;
	replacement.impl->candidateFlying = nullptr;
	for (int graphIndex = 0;
		graphIndex < GateGraph::GATE_GRAPH_NUM_PATHMAPS; ++graphIndex)
	{
		impl->candidateGraphs[graphIndex].swapRuntimeState(
			replacement.impl->candidateGraphs[graphIndex]);
		replacement.impl->candidateGraphs[graphIndex].reset();
	}
	replacement.impl->candidateTiles = nullptr;
	replacement.impl->candidateEntities = nullptr;
	replacement.impl->candidateWidth = 0;
	replacement.impl->candidateHeight = 0;
	replacement.impl->candidatePathZone = 1;
	replacement.impl->prepared = false;
	return true;
}

bool CandidatePathRuntimeBinding::takePublishedPathMaps(
	int*& grounded, int*& flying, int& pathZone) noexcept
{
	grounded = nullptr;
	flying = nullptr;
	pathZone = 1;
	if (!impl || !impl->isPublished
		|| !impl->candidateGrounded || !impl->candidateFlying
		|| pathMapGrounded != impl->candidateGrounded
		|| pathMapFlying != impl->candidateFlying
		|| pathMapZone != impl->candidatePathZone)
	{
		return false;
	}
	grounded = impl->candidateGrounded;
	flying = impl->candidateFlying;
	pathZone = impl->candidatePathZone;
	impl->candidateGrounded = nullptr;
	impl->candidateFlying = nullptr;
	return true;
}

bool CandidatePathRuntimeBinding::canCommitPublishedOwnership() const noexcept
{
	return impl && impl->isPublished
		&& impl->candidateGrounded && impl->candidateFlying
		&& pathMapGrounded == impl->candidateGrounded
		&& pathMapFlying == impl->candidateFlying
		&& pathMapZone == impl->candidatePathZone;
}

void CandidatePathRuntimeBinding::commitPublishedOwnership(
	int*& grounded, int*& flying, int& pathZone) noexcept
{
	assert(canCommitPublishedOwnership());
	grounded = impl->candidateGrounded;
	flying = impl->candidateFlying;
	pathZone = impl->candidatePathZone;
	impl->candidateGrounded = nullptr;
	impl->candidateFlying = nullptr;
	// The active GateGraphs remain installed globally. The binding now owns no
	// path buffers, and the displaced buffers remain with their prior MapInstance.
	for (GateGraph& graph : impl->candidateGraphs)
	{
		graph.reset();
	}
	impl->displacedGrounded = nullptr;
	impl->displacedFlying = nullptr;
	impl->candidateTiles = nullptr;
	impl->candidateEntities = nullptr;
	impl->candidateWidth = 0;
	impl->candidateHeight = 0;
	impl->candidatePathZone = 1;
	impl->prepared = false;
	impl->isPublished = false;
}

bool CandidatePathRuntimeBinding::publish(
	const map_t& activeCandidate, std::string& error)
{
	error.clear();
	if ( !ready() || impl->isPublished )
	{
		error = "candidate path runtime is not ready for publication";
		return false;
	}
	if ( !matchesCandidatePayload(activeCandidate) )
	{
		error = "candidate path runtime does not match the active map payload";
		return false;
	}
	impl->displacedGrounded = pathMapGrounded;
	impl->displacedFlying = pathMapFlying;
	impl->displacedPathZone = pathMapZone;
	pathMapGrounded = impl->candidateGrounded;
	pathMapFlying = impl->candidateFlying;
	pathMapZone = impl->candidatePathZone;
	gateGraph[GateGraph::GATE_GRAPH_GROUNDED].swapRuntimeState(
		impl->candidateGraphs[GateGraph::GATE_GRAPH_GROUNDED]);
	gateGraph[GateGraph::GATE_GRAPH_FLYING].swapRuntimeState(
		impl->candidateGraphs[GateGraph::GATE_GRAPH_FLYING]);
	impl->isPublished = true;
	return true;
}

void CandidatePathRuntimeBinding::detach() noexcept
{
	if ( impl ) impl->detach();
}

bool CandidatePathRuntimeBinding::ready() const noexcept
{
	return impl && impl->prepared
		&& impl->candidateGrounded && impl->candidateFlying
		&& impl->candidateGraphs[GateGraph::GATE_GRAPH_GROUNDED].bIsInit
		&& impl->candidateGraphs[GateGraph::GATE_GRAPH_FLYING].bIsInit;
}

bool CandidatePathRuntimeBinding::published() const noexcept
{
	return impl && impl->isPublished;
}

void updateGatePath(Entity& entity)
{
	return;
	/*int ix = ((int)entity.x >> 4);
	int iy = ((int)entity.y >> 4);

	for ( int i = 0; i < GateGraph::GATE_GRAPH_NUM_PATHMAPS; ++i )
	{
		auto& gate = gateGraph[i].getGate(ix, iy);
		if ( gate.zone1 != -1 )
		{
			int zone1 = std::min(gate.zone1, gate.zone2);
			int zone2 = std::max(gate.zone1, gate.zone2);
			Uint32 key = zone1 + zone2 * 10000;
			for ( auto pair : gateGraph[i].cachedPaths )
			{
				for ( auto node : pair.second.path )
				{

				}
			}
			auto find = gateGraph[i].cachedPaths.find(key);
			if ( find != gateGraph[i].cachedPaths.end() )
			{
				find->second.setDirty(true);
			}
		}
	}*/
}

/*-------------------------------------------------------------------------------

	heuristic

	Uses the Manhattan Method to calculate the path heuristic from x1, y1
	to x2, y2

-------------------------------------------------------------------------------*/

Uint32 heuristic(int x1, int y1, int x2, int y2)
{
	Uint32 h;
	h = (abs(x2 - x1) + abs(y2 - y1)) * STRAIGHTCOST;
	return h;
}

/*-------------------------------------------------------------------------------

	pathCheckObstacle

	only used during the load process because it's a pretty slow way of
	looking for potential obstacles on a map, and also it checks against
	sprites which only correspond to entities before assignActions is called

-------------------------------------------------------------------------------*/

int pathCheckObstacle(int x, int y, Entity* my, Entity* target)
{
	const int u = std::min(std::max(0, x >> 4), (int)map.width - 1);
	const int v = std::min(std::max(0, y >> 4), (int)map.height - 1);
	const int index = v * MAPLAYERS + u * MAPLAYERS * map.height;

	if ( map.tiles[OBSTACLELAYER + index] || !map.tiles[index] || lavatiles[map.tiles[index]] )
	{
		return 1;
	}

	// entities not passable during this stage normally, hell generation makes entry gates passable
	for ( node_t* node = map.entities->first; node != nullptr; node = node->next )
	{
		Entity* entity = (Entity*)node->element;
		if (entity == my || entity == target)
		{
			continue;
		}
		if ( entity->sprite == 179 ) // collider
		{
			const int entityTileX = static_cast<int>(floor(entity->x / 16));
			const int entityTileY = static_cast<int>(floor(entity->y / 16));
			if ( entityTileX == u && entityTileY == v )
			{
				if ( entity->colliderHasCollision != 0 || entity->colliderDiggable != 0 )
				{
					return 1;
				}
				auto find = EditorEntityData_t::colliderData.find(entity->colliderDamageTypes);
				if ( find != EditorEntityData_t::colliderData.end() )
				{
					auto& colliderDmgType = EditorEntityData_t::colliderDmgTypes[find->second.damageCalculationType];
					if ( !colliderDmgType.allowNPCPathing )
					{
						return 1;
					}
				}
			}
		}
		else if ( entity->sprite == 14		// fountain
			|| entity->sprite == 15		// sink
			|| (entity->sprite == 19 && !entity->flags[PASSABLE]) // gate
			|| (entity->sprite == 20 && !entity->flags[PASSABLE]) // gate 2
			|| entity->sprite == 39		// head stone
			|| entity->sprite == 44		// boulder?
			|| entity->sprite == 106 	// power crystal
			|| entity->sprite == 108	// stalag column
			|| entity->sprite == 109	// stalagmite
			|| entity->sprite == 110	// stalagmite
			|| entity->sprite == 116	// pedestal
			|| entity->sprite == 124	// column
			|| entity->sprite == 126	// piston
			|| entity->sprite == 169	// statue
			|| entity->sprite == 177	// shrine
			|| entity->sprite == 178	// spell shrine
			|| entity->sprite == 1481	// daedalus shrine
			|| entity->sprite == 217	// iron door
			|| entity->sprite == 218	// iron door
			|| entity->sprite == 300	// cauldron
			|| entity->sprite == 301	// workbench
			|| entity->sprite == 302	// mailbox
			|| entity->sprite == 303	// mailbox
			)
		{
			const int entityTileX = static_cast<int>(floor(entity->x / 16));
			const int entityTileY = static_cast<int>(floor(entity->y / 16));
			if ( entityTileX == u && entityTileY == v )
			{
				return 1;
			}
		}
	}

	return 0;
}

/*-------------------------------------------------------------------------------

	generatePath

	generates a path through the level using the A* pathfinding algorithm.
	Takes a starting point and destination in map coordinates, and returns
	a list of pathnodes which lead from the starting point to the destination.
	If no path connecting the two positions is possible, generatePath returns
	NULL.

-------------------------------------------------------------------------------*/

using PathNodeKey = std::uint64_t;

// A* nodes are keyed by their two signed tile coordinates. Packing them keeps
// the existing out-of-bounds neighbor behavior while avoiding pair temporary
// construction and the combining hash used by the old unordered_map key.
PathNodeKey pathNodeKey(const int x, const int y)
{
	return static_cast<PathNodeKey>(static_cast<std::uint32_t>(x))
		| (static_cast<PathNodeKey>(static_cast<std::uint32_t>(y)) << 32);
}

struct AStarQueueEntry
{
	int x = 0;
	int y = 0;
	Uint32 priority = 0;
	bool operator>(const AStarQueueEntry& rhs) const
	{
		return priority > rhs.priority;
	}
};

struct AStarQueue : std::priority_queue<AStarQueueEntry,
	std::vector<AStarQueueEntry>, std::greater<AStarQueueEntry>>
{
	void clear()
	{
		this->c.clear();
	}
	void reserve(const std::size_t capacity)
	{
		if ( this->c.capacity() < capacity )
		{
			this->c.reserve(capacity);
		}
	}
};

struct AStarSearchResult
{
	bool found = false;
	int tries = 0;
	std::vector<pathnode_t> path;
};

template <typename CanEnter, typename ShouldStop, typename OnDiscover>
AStarSearchResult runAStarSearch(
	const int x1, const int y1, const int x2, const int y2,
	const int maxtries, CanEnter&& canEnter, ShouldStop&& shouldStop,
	OnDiscover&& onDiscover,
	std::unordered_map<PathNodeKey, pathnode_t>& openSet,
	std::unordered_map<PathNodeKey, pathnode_t>& closedSet,
	AStarQueue& queue)
{
	AStarSearchResult result;
	queue.clear();
	openSet.clear();
	closedSet.clear();
	const pathnode_t start{ x1, y1, 0, heuristic(x1, y1, x2, y2), -1, -1 };
	openSet.emplace(pathNodeKey(x1, y1), start);
	queue.push({ x1, y1, start.g + start.h });
	static constexpr int dx[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
	static constexpr int dy[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
	while ( !queue.empty() && !shouldStop(result.tries, maxtries) )
	{
		const AStarQueueEntry queued = queue.top();
		queue.pop();
		const PathNodeKey currentKey = pathNodeKey(queued.x, queued.y);
		auto openNode = openSet.find(currentKey);
		if ( openNode == openSet.end()
			|| openNode->second.g + openNode->second.h != queued.priority )
		{
			continue;
		}
		const pathnode_t current = openNode->second;
		openSet.erase(openNode);
		closedSet.insert({ currentKey, current });
		if ( current.x == x2 && current.y == y2 )
		{
			result.found = true;
			PathNodeKey traceKey = currentKey;
			auto traceNode = closedSet.find(traceKey);
			while ( traceNode != closedSet.end()
				&& traceNode->second.px >= 0 && traceNode->second.py >= 0 )
			{
				result.path.push_back(traceNode->second);
				traceKey = pathNodeKey(traceNode->second.px, traceNode->second.py);
				traceNode = closedSet.find(traceKey);
			}
			std::reverse(result.path.begin(), result.path.end());
			return result;
		}

		for ( int direction = 0; direction < 8; ++direction )
		{
			const int nextX = current.x + dx[direction];
			const int nextY = current.y + dy[direction];
			const bool diagonal = dx[direction] != 0 && dy[direction] != 0;
			if ( !canEnter(current.x, current.y, nextX, nextY, diagonal) )
			{
				continue;
			}
			const PathNodeKey nextKey = pathNodeKey(nextX, nextY);
			auto existing = openSet.find(nextKey);
			const Uint32 nextG = current.g + static_cast<Uint32>(
				diagonal ? DIAGONALCOST : STRAIGHTCOST);
			if ( existing != openSet.end() )
			{
				if ( existing->second.g > nextG )
				{
					existing->second.px = current.x;
					existing->second.py = current.y;
					existing->second.g = nextG;
					queue.push({ nextX, nextY,
						existing->second.g + existing->second.h });
				}
				continue;
			}
			if ( closedSet.find(nextKey) != closedSet.end() )
			{
				continue;
			}
			onDiscover(current.x, current.y, dx[direction], dy[direction]);
			const pathnode_t next{ nextX, nextY, nextG,
				heuristic(nextX, nextY, x2, y2), current.x, current.y };
			openSet.emplace(nextKey, next);
			queue.push({ nextX, nextY, next.g + next.h });
		}
		++result.tries;
	}
	return result;
}

static std::chrono::high_resolution_clock::time_point pathtime;
static std::chrono::high_resolution_clock::time_point starttime;
static std::chrono::microseconds ms(0);
static Uint32 updatedOnTick = 0;
static ConsoleVariable<int> cvar_pathlimit("/pathlimit", 200);
static ConsoleVariable<bool> cvar_pathing_debug("/pathing_debug", false);
static ConsoleVariable<bool> cvar_pathing_collider_npc("/pathing_collider_npc", true);
int lastGeneratePathTries = 0;
static list_t* generatePathOnPlayableFloorInternal(
	int x1, int y1, int x2, int y2,
	const PlayableFloorId playableFloor,
	Entity* my, Entity* target,
	GeneratePathTypes pathingType,
	bool lavaIsPassable,
	const bool notifyMonsterPathState,
	bool* pathFound);

list_t* generatePath(
	int x1, int y1, int x2, int y2,
	Entity* my, Entity* target,
	GeneratePathTypes pathingType,
	bool lavaIsPassable)
{
	return generatePathOnPlayableFloorInternal(
		x1, y1, x2, y2,
		my ? my->playableFloor : DEFAULT_PLAYABLE_FLOOR,
		my, target, pathingType, lavaIsPassable, true, nullptr);
}

bool generatePathExists(
	int x1, int y1, int x2, int y2,
	Entity* my, Entity* target,
	GeneratePathTypes pathingType,
	bool lavaIsPassable)
{
	bool pathFound = false;
	generatePathOnPlayableFloorInternal(
		x1, y1, x2, y2,
		my ? my->playableFloor : DEFAULT_PLAYABLE_FLOOR,
		my, target, pathingType, lavaIsPassable, true, &pathFound);
	return pathFound;
}

list_t* generatePathOnPlayableFloor(
	int x1, int y1, int x2, int y2,
	const PlayableFloorId playableFloor,
	Entity* my, Entity* target,
	GeneratePathTypes pathingType,
	bool lavaIsPassable)
{
	return generatePathOnPlayableFloorInternal(
		x1, y1, x2, y2, playableFloor,
		my, target, pathingType, lavaIsPassable, false, nullptr);
}

static list_t* generatePathOnPlayableFloorInternal(
	int x1, int y1, int x2, int y2,
	const PlayableFloorId playableFloor,
	Entity* my, Entity* target,
	GeneratePathTypes pathingType,
	bool lavaIsPassable,
	const bool notifyMonsterPathState,
	bool* pathFound)
{
	if ( pathFound )
	{
		*pathFound = false;
	}
	static thread_local std::vector<list_t*> nearbyTileLists;
	if ( *cvar_pathing_debug )
	{
		pathtime = std::chrono::high_resolution_clock::now();
		if ( updatedOnTick != ticks )
		{
			DebugStats.gui1 = starttime;
			DebugStats.gui2 = {};
			starttime = std::chrono::high_resolution_clock::now();
			updatedOnTick = ticks;
		}
	}
	if (!my)
	{
		if ( *cvar_pathing_debug )
		{
			auto now = std::chrono::high_resolution_clock::now();
			ms = std::chrono::duration_cast<std::chrono::microseconds>(now - pathtime);
			DebugStats.gui2 = DebugStats.gui2 + ms;
		}
		lastGeneratePathTries = 0;
		return NULL;
	}
	if ( !map.playableFloors.hasFloor(playableFloor) )
	{
		lastGeneratePathTries = 0;
		return NULL;
	}
	const auto myBehavior = my->behavior;
	const Uint32 myUid = my->getUID();

	x1 = std::min(std::max(0, x1), (int)map.width - 1);
	y1 = std::min(std::max(0, y1), (int)map.height - 1);
	x2 = std::min(std::max(0, x2), (int)map.width - 1);
	y2 = std::min(std::max(0, y2), (int)map.height - 1);

	// get levitation status
	bool levitating = false;
	Stat* stats = my->getStats();
	if ( stats )
	{
		levitating = isLevitating(
			stats,
			(myBehavior == &actPlayer || myBehavior == &actMonster) ? my : nullptr
		);
	}
	if ( myBehavior == &actItem || myBehavior == &actArrowTrap || myBehavior == &actBoulderTrap )
		{
			levitating = true;
		}

	// for boulders falling and checking if a player can reach the ladder.
	bool playerCheckPathToExit = (myBehavior == &actPlayer
		&& target && (target->behavior == &actLadder
			|| target->behavior == &actLadderReverse
			|| target->behavior == &actPortal));
	bool playerCheckAchievement = (myBehavior == &actPlayer
		&& target && (target->behavior == &actBomb || target->behavior == &actPlayerLimb || target->behavior == &actItem || target->behavior == &actSwitch));

	static thread_local std::vector<int> pathMapStorage;
	const std::size_t pathMapSize = static_cast<std::size_t>(map.width)
		* static_cast<std::size_t>(map.height);
	pathMapStorage.resize(pathMapSize);
	int* pathMap = pathMapStorage.data();
	int pathMapType = GateGraph::GATE_GRAPH_GROUNDED;
	const bool usePlayableFloorPathMap = playableFloor != DEFAULT_PLAYABLE_FLOOR;
	static thread_local std::vector<int> playableFloorGroundedPathMap;
	static thread_local std::vector<int> playableFloorFlyingPathMap;
	static thread_local PlayableFloorId cachedPlayableFloor = DEFAULT_PLAYABLE_FLOOR;
	static thread_local const Sint32* cachedPlayableFloorTiles = nullptr;
	static thread_local unsigned int cachedPlayableFloorWidth = 0;
	static thread_local unsigned int cachedPlayableFloorHeight = 0;
	static thread_local std::uint64_t cachedPlayableFloorRevision = 0;
	static thread_local bool cachedPlayableFloorGroundedValid = false;
	static thread_local bool cachedPlayableFloorFlyingValid = false;
	bool waterWalking = false;
	bool lavaWalking = false;
	if ( my )
	{
		my->getWaterAndLavaWalking(waterWalking, lavaWalking, stats);
	}
	const bool useFlyingPathMap = levitating || playerCheckPathToExit || waterWalking || lavaWalking;
	if ( !loading )
	{
		if ( usePlayableFloorPathMap )
		{
			const PlayableFloorData* playableFloorData = map.playableFloors.find(playableFloor);
			const bool cachePlayableFloorPathMap = playableFloorData
				&& !playableFloorData->derivedFromMapLayers;
			const Sint32* playableFloorTiles = cachePlayableFloorPathMap
				? map.tilesForPlayableFloor(playableFloor)
				: nullptr;
			if ( cachePlayableFloorPathMap && playableFloorTiles )
			{
				const bool cacheIdentityChanged = cachedPlayableFloor != playableFloor
					|| cachedPlayableFloorTiles != playableFloorTiles
					|| cachedPlayableFloorWidth != map.width
					|| cachedPlayableFloorHeight != map.height
					|| cachedPlayableFloorRevision != playableFloorPathMapRevision;
				if ( cacheIdentityChanged )
				{
					cachedPlayableFloor = playableFloor;
					cachedPlayableFloorTiles = playableFloorTiles;
					cachedPlayableFloorWidth = map.width;
					cachedPlayableFloorHeight = map.height;
					cachedPlayableFloorRevision = playableFloorPathMapRevision;
					cachedPlayableFloorGroundedValid = false;
					cachedPlayableFloorFlyingValid = false;
				}
				std::vector<int>& cachedPathMap = useFlyingPathMap
					? playableFloorFlyingPathMap
					: playableFloorGroundedPathMap;
				bool& cachedPathMapValid = useFlyingPathMap
					? cachedPlayableFloorFlyingValid
					: cachedPlayableFloorGroundedValid;
				if ( !cachedPathMapValid )
				{
					buildPlayableFloorPathMap(cachedPathMap, playableFloor, useFlyingPathMap);
					cachedPathMapValid = true;
				}
			}
			else
			{
				// Derived floors are rebuilt per request so direct legacy-layer
				// writes remain immediately visible to pathfinding.
				buildPlayableFloorPathMap(
					useFlyingPathMap ? playableFloorFlyingPathMap : playableFloorGroundedPathMap,
					playableFloor, useFlyingPathMap);
			}
		}
		if ( useFlyingPathMap )
		{
			memcpy(pathMap,
				usePlayableFloorPathMap ? playableFloorFlyingPathMap.data() : pathMapFlying,
				map.width * map.height * sizeof(int));
			pathMapType = GateGraph::GATE_GRAPH_FLYING;
		}
		else
		{
			memcpy(pathMap,
				usePlayableFloorPathMap ? playableFloorGroundedPathMap.data() : pathMapGrounded,
				map.width * map.height * sizeof(int));
		}
	}
	else
	{
		std::fill(pathMapStorage.begin(), pathMapStorage.end(), 0);
	}

	// Illusion navigation is an actor-specific view over the copied path map;
	// authoritative map tiles and shared Playable-Z path caches stay untouched.
	const bool illusionSupportChangedConnectivity =
		IllusionMagic::applyNavigationOverlays(pathMap, map.width, map.height,
			*my, playableFloor);
	int myPathMap = pathMap[y1 + x1 * map.height];
	const int targetPathMap = pathMap[y2 + x2 * map.height];
	if ( !loading )
	{
		if ( !myPathMap
			|| (!illusionSupportChangedConnectivity
				&& myPathMap != targetPathMap)
			|| !targetPathMap
			|| (x1 == x2 && y1 == y2) )
		{
			if ( *cvar_pathing_debug )
			{
				auto now = std::chrono::high_resolution_clock::now();
				ms = std::chrono::duration_cast<std::chrono::microseconds>(now - pathtime);
				DebugStats.gui2 = DebugStats.gui2 + ms;
			}
			lastGeneratePathTries = 0;
			if ( notifyMonsterPathState && myBehavior == &actMonster
				&& (pathingType == GENERATE_PATH_ALLY_FOLLOW
					|| pathingType == GENERATE_PATH_ALLY_FOLLOW2) )
			{
				monsterAllyFormations.updateOnPathFail(myUid, my);
			}
			return NULL;
		}
		if ( myBehavior == &actMonster && !usePlayableFloorPathMap )
		{
			if ( gateGraph[pathMapType].bIsInit )
			{
				bool bGatePath = gateGraph[pathMapType].generatePath(my, x1, y1, x2, y2);
				if ( !bGatePath )
				{
					//messagePlayer(0, MESSAGE_DEBUG, "GATE GRAPH: %.4f", out1);
					if ( *cvar_pathing_debug )
					{
						auto now = std::chrono::high_resolution_clock::now();
						ms = std::chrono::duration_cast<std::chrono::microseconds>(now - pathtime);
						DebugStats.gui2 = DebugStats.gui2 + ms;
					}
					lastGeneratePathTries = 0;
					if ( notifyMonsterPathState && myBehavior == &actMonster
						&& (pathingType == GENERATE_PATH_ALLY_FOLLOW
							|| pathingType == GENERATE_PATH_ALLY_FOLLOW2) )
					{
						monsterAllyFormations.updateOnPathFail(myUid, my);
					}
					return NULL;
				}
			}
		}
	}

	// for boulders falling and checking if a player can reach the ladder.
	// if we're not levitating, we use the flying path map (for water/lava) and here we remove the empty air tiles from the pathMap.
	if ( (playerCheckPathToExit && !levitating)
		|| (!levitating && (waterWalking || lavaWalking)) )
	{
		const PlayableFloorData* pathFloorData =
			map.playableFloors.find(playableFloor);
		const bool authoredLayerStack =
			playableFloor != DEFAULT_PLAYABLE_FLOOR
			&& pathFloorData
			&& pathFloorData->derivedFromMapLayers;
		const Sint32* pathFloorTiles = authoredLayerStack
			? map.tiles
			: map.tilesForPlayableFloor(playableFloor);
		const int pathFloorLayer = authoredLayerStack
			? static_cast<int>(playableFloor) + FLOORLAYER
			: FLOORLAYER;
		const auto floorTileAt = [&](const int x, const int y) -> Sint32
		{
			if ( !pathFloorTiles
				|| pathFloorLayer < 0
				|| pathFloorLayer >= MAPLAYERS )
			{
				return 0;
			}
			const std::size_t index = static_cast<std::size_t>(pathFloorLayer)
				+ static_cast<std::size_t>(y) * MAPLAYERS
				+ static_cast<std::size_t>(x) * MAPLAYERS * map.height;
			return pathFloorTiles[index];
		};

		for ( int y = 0; y < map.height; ++y )
		{
			for ( int x = 0; x < map.width; ++x )
			{
				const Sint32 floorTile = floorTileAt(x, y);
				const bool unusableLiquid = floorTile != 0
					&& !playerCheckPathToExit
					&& ( (lavatiles[floorTile] && !lavaWalking)
						|| (swimmingtiles[floorTile] && !waterWalking) );
				if ( !floorTile || unusableLiquid )
				{
					pathMap[y + x * map.height] = 0;
				}
			}
	}
	}

	const bool myIsDuck = my->getMonsterTypeFromSprite() == DUCK_SMALL;
	const bool myIsMonster = myBehavior == &actMonster;
	const bool myIsMinotaur = stats && stats->type == MINOTAUR;
	const bool myIsFollower = my->monsterAllyIndex >= 0;
	const bool myAvoidsSpearTraps = (stats && stats->type == HUMAN) || my->monsterAllyGetPlayerLeader();
	Uint32 standingOnTrap = 0; // 0 - not checked.
	for ( auto entityNode = map.entities->first; entityNode != nullptr; entityNode = entityNode->next )
	{
		Entity* entity = (Entity*)entityNode->element;
		const auto entityBehavior = entity->behavior;
		if ( entity->playableFloor != playableFloor )
		{
			continue;
		}
		if ( entity->flags[PASSABLE] )
		{
			if ( entityBehavior == &actSpearTrap && myAvoidsSpearTraps )
			{
				// humans/followers know better than that!

				// unless they're standing on a trap...
				if ( standingOnTrap == 0 )
				{
					if ( my->getEntityBonusTrapResist(stats) == 100 )
					{
						standingOnTrap = 1; // 1 - standing on the trap.
						continue;
					}

					TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 0, nearbyTileLists);
					for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end() && !standingOnTrap; ++it )
					{
						list_t* currentList = *it;
						node_t* node;
						if ( currentList )
						{
							for ( node = currentList->first; node != nullptr && !standingOnTrap; node = node->next )
							{
								Entity* entity = (Entity*)node->element;
								if ( entity && entity->behavior == &actSpearTrap )
								{
									standingOnTrap = 1; // 1 - standing on the trap.
								}
							}
						}
					}
					if ( standingOnTrap == 0 )
					{
						standingOnTrap = 2; // 2 - have run the check but failed.
					}
				}
				if ( standingOnTrap == 1 )
				{
					continue;
				}
			}
			else
			{
				continue;
			}
		}
		if ( entityBehavior == &actDoorFrame
			|| entityBehavior == &actDoor
			|| (entityBehavior == &actIronDoor && (entity->doorLocked == 0))
			|| entityBehavior == &actMagicMissile )
		{
			continue;
		}
		if ( playerCheckPathToExit && entityBehavior == &actGate )
		{
			continue;
		}
		if ( entity == target || entity == my )
		{
			continue;
		}
		if ( entityBehavior == &actMonster )
		{
			Stat* entityStats = entity->getStats();
			const bool isEnemy = my->checkEnemy(entity, stats, entityStats);
			if ( (!isEnemy && !entity->isInertMimic())
				|| myIsDuck
				|| entity->sprite == 1822 /* fire sprite*/ )
			{
				continue;
			}
		}
		if ( entityBehavior == &actPlayer && myIsFollower
			/*&& (my->monsterTarget == 0 || my->monsterAllyState == ALLY_STATE_MOVETO)*/ )
		{
			continue;
		}
		const int entityTileX = std::min<unsigned int>(std::max<int>(0, entity->x / 16), map.width - 1);
		const int entityTileY = std::min<unsigned int>(std::max<int>(0, entity->y / 16), map.height - 1);
		if ( lavaIsPassable )
		{
			const Sint32 floorTile = map.tileAt(entityTileX, entityTileY, FLOORLAYER, playableFloor);
			if ( entity->sprite == 41
			|| lavatiles[floorTile]
			|| swimmingtiles[floorTile] )
			{
				//Fix to make ladders generate in hell.
				continue;
			}
		}
		if (playerCheckAchievement && (entityBehavior == &actMonster || entityBehavior == &actPlayer))
		{
			continue;
		}
		if (myIsMinotaur
			&& (entityBehavior == &actBoulder
				|| entityBehavior == &::actDaedalusShrine
				|| entityBehavior == &actIronDoor
				|| (entity->isDamageableCollider()
				&& (entity->colliderHasCollision & EditorEntityData_t::COLLIDER_COLLISION_FLAG_MINO))))
		{
			// minotaurs bust through boulders, not an obstacle
			continue;
		}
		else if ( myIsMonster && entity->isDamageableCollider()
			&& (entity->colliderHasCollision & EditorEntityData_t::COLLIDER_COLLISION_FLAG_NPC))
		{
			if ( *cvar_pathing_collider_npc )
			{
				continue;
			}
		}
		pathMap[entityTileY + entityTileX * map.height] = 0;
	}

	// here begins actual A* code:
	static thread_local std::unordered_map<PathNodeKey, pathnode_t> openSet;
	static thread_local std::unordered_map<PathNodeKey, pathnode_t> closedSet;
	static thread_local AStarQueue queue;

	int maxtries = *cvar_pathlimit;
	const int pathMapMaxIndex = static_cast<int>(map.width) * static_cast<int>(map.height) - 1;
	static ConsoleVariable<int> cvar_pathlimit_idlewalk("/pathlimit_idlewalk", 40);
	static ConsoleVariable<int> cvar_pathlimit_allyfollow("/pathlimit_allyfollow", 200);
	static ConsoleVariable<int> cvar_pathlimit_bosses("/pathlimit_bosses", 2000);
	static ConsoleVariable<int> cvar_pathlimit_commandmove("/pathlimit_commandmove", 1000);
	static ConsoleVariable<int> cvar_pathlimit_achievement("/pathlimit_achievement", 1600);
	if (pathingType == GeneratePathTypes::GENERATE_PATH_IDLE_WALK ||
        pathingType == GeneratePathTypes::GENERATE_PATH_MOVEASIDE ||
		pathingType == GeneratePathTypes::GENERATE_PATH_MONSTER_MOVE_BACKWARDS)
	{
		maxtries = *cvar_pathlimit_idlewalk;
	}
	else if (
        pathingType == GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW ||
		pathingType == GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW2)
	{
		maxtries = *cvar_pathlimit_allyfollow;
		if ( myIsMonster && stats )
		{
			if ( monsterAllyFormations.getFollowerTryExtendedPathSearch(*my, *stats) > 0 )
			{
				if ( *cvar_pathing_debug )
				{
					messagePlayer(0, MESSAGE_DEBUG, "Trying extended path range");
					maxtries = *cvar_pathlimit_commandmove;
				}
			}
		}
	}
	else if (
        pathingType == GeneratePathTypes::GENERATE_PATH_PLAYER_ALLY_MOVETO ||
		pathingType == GeneratePathTypes::GENERATE_PATH_INTERACT_MOVE)
	{
		maxtries = *cvar_pathlimit_commandmove;
	}
	else if ( pathingType == GeneratePathTypes::GENERATE_PATH_ACHIEVEMENT )
	{
		maxtries = *cvar_pathlimit_achievement;
	}
	else if ( pathingType == GeneratePathTypes::GENERATE_PATH_BOSS_TRACKING_HUNT
		|| pathingType == GeneratePathTypes::GENERATE_PATH_BOSS_TRACKING_IDLE
		|| (pathingType == GeneratePathTypes::GENERATE_PATH_TO_HUNT_MONSTER_TARGET
			&& my && stats && my->isBossMonster()) )
	{
		maxtries = *cvar_pathlimit_bosses;
	}
	if ( maxtries > 0 )
	{
		const std::size_t pathNodeCapacity = static_cast<std::size_t>(maxtries);
		if ( openSet.bucket_count() < pathNodeCapacity )
		{
			openSet.reserve(pathNodeCapacity);
		}
		if ( closedSet.bucket_count() < pathNodeCapacity )
		{
			closedSet.reserve(pathNodeCapacity);
		}
		queue.reserve(pathNodeCapacity);
	}
	const int mapHeight = static_cast<int>(map.height);
	const int columnOffsets[3] = { -mapHeight, 0, mapHeight };
	auto canEnter = [&](const int fromX, const int fromY,
		const int toX, const int toY, const bool diagonal) {
		const int xOffset = toX - fromX;
		if ( !loading )
		{
			const int xColumnOffset = columnOffsets[xOffset + 1];
			const int newXColumn = fromX * mapHeight + xColumnOffset;
			int index = std::min(std::max(0, toY + newXColumn), pathMapMaxIndex);
			if ( !pathMap[index] ) return false;
			if ( diagonal )
			{
				index = std::min(std::max(0, fromY + newXColumn), pathMapMaxIndex);
				if ( !pathMap[index] ) return false;
				index = std::min(std::max(0, toY + xColumnOffset), pathMapMaxIndex);
				if ( !pathMap[index] ) return false;
			}
			return true;
		}
		if ( pathCheckObstacle((toX << 4) + 8, (toY << 4) + 8, my, target) ) return false;
		return !diagonal
			|| (!pathCheckObstacle((fromX << 4) + 8, (toY << 4) + 8, my, target)
				&& !pathCheckObstacle((toX << 4) + 8, (fromY << 4) + 8, my, target));
	};
	auto shouldStop = [&](const int tries, const int) {
		return (tries >= maxtries && !playerCheckPathToExit && !loading)
			|| (tries >= 10000 && (playerCheckPathToExit || loading));
	};
	auto onDiscover = [&](const int fromX, const int fromY, const int dx, const int dy) {
		if ( enableDebugKeys && *cvar_pathing_debug && keystatus[SDLK_g] )
		{
			Entity* particle = spawnMagicParticle(my);
			particle->sprite = 576;
			particle->x = (fromX + dx) * 16.0 + 8.0;
			particle->y = (fromY + dy) * 16.0 + 8.0;
			particle->z = 0;
			particle->scalex = 2.0;
			particle->scaley = 2.0;
			particle->scalez = 2.0;
		}
	};
	const AStarSearchResult search = runAStarSearch(
		x1, y1, x2, y2, maxtries, canEnter, shouldStop, onDiscover,
		openSet, closedSet, queue);
	if ( search.found )
	{
		list_t* path = nullptr;
		if ( pathFound )
		{
			*pathFound = true;
		}
		else
		{
			path = static_cast<list_t*>(malloc(sizeof(list_t)));
			path->first = nullptr;
			path->last = nullptr;
			path->size = 0;
			for ( const pathnode_t& pathnode : search.path )
			{
				pathnode_t* data = static_cast<pathnode_t*>(malloc(sizeof(pathnode_t)));
				*data = pathnode;
				node_t* node = list_AddNodeLast(path);
				node->size = sizeof(pathnode_t);
				node->deconstructor = defaultDeconstructor;
				node->element = data;
			}
		}
		if ( *cvar_pathing_debug )
		{
			auto now = std::chrono::high_resolution_clock::now();
			ms = std::chrono::duration_cast<std::chrono::microseconds>(now - pathtime);
			DebugStats.gui2 = DebugStats.gui2 + ms;
			messagePlayer(0, MESSAGE_DEBUG, "PASS (%d): path tries: %d",
				static_cast<int>(pathingType), search.tries);
		}
		lastGeneratePathTries = search.tries;
		if ( notifyMonsterPathState && myBehavior == &actMonster )
		{
			monsterAllyFormations.updateOnPathSucceed(myUid, my);
		}
		return path;
	}
#if 0 // Replaced by runAStarSearch above. Kept briefly to ease legacy comparison.
	while (!openSet.empty()) {
        if ((tries >= maxtries && !playerCheckPathToExit && !loading) ||
			(tries >= 10000 && (playerCheckPathToExit || loading))) {
            // early abort, this path is taking too long!
            break;
        }
        
		const auto key = queue.top(); queue.pop();
		const PathNodeKey currentPathNodeKey = pathNodeKey(key.x, key.y);
		const auto find = openSet.find(currentPathNodeKey);
		if ( find == openSet.end()
			|| find->second.g + find->second.h != key.priority )
		{
			// The node was already expanded or improved after this entry was
			// queued. Its newer entry carries the current priority.
			continue;
        }
        const auto pathnode = find->second;
		openSet.erase(find);
		closedSet.insert({currentPathNodeKey, pathnode});
        
		if (pathnode.x == x2 && pathnode.y == y2) {
			list_t* path = nullptr;
			if ( pathFound )
			{
				*pathFound = true;
			}
			else
			{
				// found target, retrace path
				path = (list_t*) malloc(sizeof(list_t));
				path->first = nullptr;
				path->last = nullptr;
				path->size = 0;
				auto find = closedSet.find(currentPathNodeKey);
				while (find != closedSet.end()) {
					if (find->second.px == -1 || find->second.py == -1) {
                    // don't bother including the very first node on the path.
                    // the reason is, the starting tile isn't necessary to
                    // begin the path; and if an entity happens to be on
                    // the edge of its starting tile, it will actually
                    // double-back before going to the next one!
						break;
					}
					auto pathnode = (pathnode_t*)malloc(sizeof(pathnode_t));
					*pathnode = find->second;
					auto node = list_AddNodeFirst(path);
					node->size = sizeof(pathnode_t);
					node->deconstructor = defaultDeconstructor;
					node->element = pathnode;
					find = closedSet.find(pathNodeKey(pathnode->px, pathnode->py));
				}
			}
			if ( *cvar_pathing_debug ) {
				auto now = std::chrono::high_resolution_clock::now();
				ms = std::chrono::duration_cast<std::chrono::microseconds>(now - pathtime);
				DebugStats.gui2 = DebugStats.gui2 + ms;
				messagePlayer(0, MESSAGE_DEBUG, "PASS (%d): path tries: %d", (int)pathingType, tries);
			}
			lastGeneratePathTries = tries;
			if ( notifyMonsterPathState && myBehavior == &actMonster ) {
				monsterAllyFormations.updateOnPathSucceed(myUid, my);
			}
			return path;
		}

		// expand search
		const int pathNodeColumn = pathnode.x * mapHeight;
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
                const int newx = pathnode.x + x;
                const int newy = pathnode.y + y;
				if (x == 0 && y == 0) {
					continue;
				}
				const bool diagonal = x != 0 && y != 0;
				const int moveCost = diagonal ? DIAGONALCOST : STRAIGHTCOST;
				int z = 0;
				if (!loading) {
					const int xColumnOffset = columnOffsets[x + 1];
					const int newXColumn = pathNodeColumn + xColumnOffset;
					int index = newy + newXColumn;
					index = std::min(std::max(0, index), pathMapMaxIndex);
					if (!pathMap[index]) {
						z++;
					}
					if (x && y) {
						index = pathnode.y + newXColumn;
						index = std::min(std::max(0, index), pathMapMaxIndex);
						if (!pathMap[index]) {
							z++;
						}
						index = newy + xColumnOffset;
						index = std::min(std::max(0, index), pathMapMaxIndex);
						if (!pathMap[index]) {
							z++;
						}
					}
				}
				else { // if (!loading)
					if (pathCheckObstacle((newx << 4) + 8, (newy << 4) + 8, my, target)) {
						z++;
					}
					if (x && y) {
						if (pathCheckObstacle((pathnode.x << 4) + 8, (newy << 4) + 8, my, target)) {
							z++;
						}
						if (pathCheckObstacle((newx << 4) + 8, (pathnode.y << 4) + 8, my, target)) {
							z++;
						}
					}
				}
				if (!z) {
					const auto key = pathNodeKey(newx, newy);
					auto find = openSet.find(key);
					if ( find != openSet.end() ) {
						const int newG = pathnode.g + moveCost;
						auto& childnode = find->second;
						if ( childnode.g > newG ) {
								childnode.px = pathnode.x;
								childnode.py = pathnode.y;
								childnode.g = newG;
								queue.push({newx, newy, childnode.g + childnode.h});
				}
					}
					else if ( closedSet.find(key) == closedSet.end() ) {
						if (enableDebugKeys && *cvar_pathing_debug && keystatus[SDLK_g]) {
							Entity* particle = spawnMagicParticle(my);
							particle->sprite = 576;
							particle->x = (pathnode.x + x) * 16.0 + 8.0;
							particle->y = (pathnode.y + y) * 16.0 + 8.0;
							particle->z = 0;
							particle->scalex = 2.0;
							particle->scaley = 2.0;
							particle->scalez = 2.0;
                        }
                        const auto newNode = pathnode_t{newx, newy,
                            pathnode.g + moveCost,
                            heuristic(newx, newy, x2, y2), pathnode.x, pathnode.y};
						openSet.insert({key, newNode});
						queue.push({newx, newy, newNode.g + newNode.h});
					}
				}
			}
		}
		++tries;
	}
#endif

    // path failed
	if ( *cvar_pathing_debug ) {
		auto now = std::chrono::high_resolution_clock::now();
		ms = std::chrono::duration_cast<std::chrono::microseconds>(now - pathtime);
		DebugStats.gui2 = DebugStats.gui2 + ms;
		messagePlayer(0, MESSAGE_DEBUG, "FAIL (%d) sprite: %d uid: %d : path tries: %d (%d, %d) to (%d, %d) ms: %.2f",
			(int)pathingType, my->sprite, myUid, search.tries, x1, y1, x2, y2, ms);
	}
	lastGeneratePathTries = search.tries;
	if (notifyMonsterPathState && myBehavior == &actMonster) {
		if (pathingType == GENERATE_PATH_ALLY_FOLLOW ||
            pathingType == GENERATE_PATH_ALLY_FOLLOW2) {
            monsterAllyFormations.updateOnPathFail(myUid, my);
        }
	}
	return NULL;
}

/*-------------------------------------------------------------------------------

	generatePathMaps

	Maps out islands in the game map for the path generator

-------------------------------------------------------------------------------*/

void fillPathMap(int* pathMap, int x, int y, int zone);

void generatePathMaps()
{
	int x, y;
	invalidatePlayableFloorPathMaps();

	if ( pathMapGrounded )
	{
		free(pathMapGrounded);
	}
	pathMapGrounded = (int*)calloc(map.width * map.height, sizeof(int));
	if ( pathMapFlying )
	{
		free(pathMapFlying);
	}
	pathMapFlying = (int*)calloc(map.width * map.height, sizeof(int));

	pathMapZone = 1;
	for ( y = 0; y < map.height; y++ )
	{
		for ( x = 0; x < map.width; x++ )
		{
			if ( !pathMapGrounded[y + x * map.height] )
			{
				fillPathMap(pathMapGrounded, x, y, pathMapZone);
			}
			if ( !pathMapFlying[y + x * map.height] )
			{
				fillPathMap(pathMapFlying, x, y, pathMapZone);
			}
		}
	}

	for ( int i = 0; i < GateGraph::GATE_GRAPH_NUM_PATHMAPS; ++i )
	{
		auto& graph = gateGraph[i];
		graph.reset();
		graph.buildGraph(i);
		graph.debugPaths();
	}
}

bool prepareCandidatePathMaps(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	CandidatePathMaps& result, std::string& error)
{
	error.clear();
	if ( !candidate.tiles || candidate.width <= 0 || candidate.height <= 0
		|| candidate.width > 256 || candidate.height > 256 )
	{
		error = "candidate path maps require valid bounded map geometry";
		return false;
	}

	const std::size_t width = static_cast<std::size_t>(candidate.width);
	const std::size_t height = static_cast<std::size_t>(candidate.height);
	if ( width > std::numeric_limits<std::size_t>::max() / height )
	{
		error = "candidate path-map dimensions overflow";
		return false;
	}
	const std::size_t count = width * height;
	const int mapHeight = candidate.height;
	const int tileColumnStride = MAPLAYERS * mapHeight;
	const auto build = [&](std::vector<int>& output, const bool flying,
		int& zone) {
		output.assign(count, 0);
		std::vector<Uint8> walkable(count, 0);
		for ( int y = 0; y < candidate.height; ++y )
		{
			for ( int x = 0; x < candidate.width; ++x )
			{
				const int tileIndex = y * MAPLAYERS + x * tileColumnStride;
				const Sint32 floorTile = candidate.tiles[tileIndex + FLOORLAYER];
				const bool noObstacleTile =
					candidate.tiles[tileIndex + OBSTACLELAYER] == 0;
				const bool validFloorTile = floorTile > 0
					&& static_cast<Uint32>(floorTile) < numtiles;
				bool walkableTile = noObstacleTile && validFloorTile
					&& !swimmingtiles[floorTile] && !lavatiles[floorTile];
				if ( flying && noObstacleTile )
				{
					walkableTile = true;
				}
				if ( walkableTile )
				{
					if ( list_t* entities = candidateTileIndex.getTileList(x, y) )
					{
						for ( node_t* node = entities->first; node; node = node->next )
						{
							const auto* entity = static_cast<const Entity*>(node->element);
							if ( entity && isPathObstacle(const_cast<Entity*>(entity)) )
							{
								walkableTile = false;
								break;
							}
						}
					}
				}
				walkable[static_cast<std::size_t>(y + x * mapHeight)] =
					walkableTile ? 1 : 0;
			}
		}

		static constexpr int dx[4] = { 1, -1, 0, 0 };
		static constexpr int dy[4] = { 0, 0, 1, -1 };
		std::vector<std::pair<int, int>> pending;
		pending.reserve(count);
		for ( int y = 0; y < candidate.height; ++y )
		{
			for ( int x = 0; x < candidate.width; ++x )
			{
				const std::size_t start = static_cast<std::size_t>(y + x * mapHeight);
				if ( output[start] || !walkable[start] )
				{
					continue;
				}
				pending.clear();
				pending.emplace_back(x, y);
				output[start] = zone;
				for ( std::size_t index = 0; index < pending.size(); ++index )
				{
					const auto [currentX, currentY] = pending[index];
					for ( int direction = 0; direction < 4; ++direction )
					{
						const int nextX = currentX + dx[direction];
						const int nextY = currentY + dy[direction];
						if ( nextX < 0 || nextY < 0
							|| nextX >= candidate.width
							|| nextY >= candidate.height )
						{
							continue;
						}
						const std::size_t next =
							static_cast<std::size_t>(nextY + nextX * mapHeight);
						if ( !output[next] && walkable[next] )
						{
							output[next] = zone;
							pending.emplace_back(nextX, nextY);
						}
					}
				}
				++zone;
			}
		}
	};

	try
	{
		CandidatePathMaps prepared;
		int zone = 1;
		build(prepared.grounded, false, zone);
		build(prepared.flying, true, zone);
		result.grounded.swap(prepared.grounded);
		result.flying.swap(prepared.flying);
	}
	catch ( const std::exception& exception )
	{
		error = "candidate path-map preparation failed: ";
		error += exception.what();
		return false;
	}
	catch ( ... )
	{
		error = "candidate path-map preparation failed";
		return false;
	}
	return true;
}

bool prepareCandidateGateGraphs(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	const CandidatePathMaps& pathMaps, CandidateGateGraphs& result,
	std::string& error)
{
	error.clear();
	if ( !candidate.tiles || !candidate.entities
		|| candidate.width <= 0 || candidate.height <= 0
		|| candidate.width > 256 || candidate.height > 256 )
	{
		error = "candidate gate graphs require valid bounded map geometry";
		return false;
	}
	const std::size_t width = static_cast<std::size_t>(candidate.width);
	const std::size_t height = static_cast<std::size_t>(candidate.height);
	if ( width > std::numeric_limits<std::size_t>::max() / height )
	{
		error = "candidate gate-graph dimensions overflow";
		return false;
	}
	const std::size_t count = width * height;
	if ( pathMaps.grounded.size() != count || pathMaps.flying.size() != count )
	{
		error = "candidate gate graphs require complete grounded and flying path maps";
		return false;
	}

	try
	{
		CandidateGateGraphs prepared;
		std::vector<Uint8> gateTiles(count, 0);
		for ( int x = 0; x < candidate.width; ++x )
		{
			for ( int y = 0; y < candidate.height; ++y )
			{
				if ( list_t* entities = candidateTileIndex.getTileList(x, y) )
				{
					for ( node_t* node = entities->first; node; node = node->next )
					{
						const auto* entity = static_cast<const Entity*>(node->element);
						if ( entity && entity->behavior == &actGate )
						{
							gateTiles[static_cast<std::size_t>(y + x * candidate.height)] = 1;
							break;
						}
					}
				}
			}
		}

		const auto build = [&](CandidateGateGraph& graph,
			const std::vector<int>& parentMap) -> bool {
			graph.subzones.assign(count, 0);
			int numSubzones = 1;
			static constexpr int dx[4] = { 1, -1, 0, 0 };
			static constexpr int dy[4] = { 0, 0, 1, -1 };
			std::vector<std::pair<int, int>> pending;
			pending.reserve(count);
			for ( int y = 0; y < candidate.height; ++y )
			{
				for ( int x = 0; x < candidate.width; ++x )
				{
					const std::size_t start =
						static_cast<std::size_t>(y + x * candidate.height);
					if ( parentMap[start] <= 0 || graph.subzones[start]
						|| gateTiles[start] )
					{
						continue;
					}
					pending.clear();
					pending.emplace_back(x, y);
					graph.subzones[start] = numSubzones;
					for ( std::size_t index = 0; index < pending.size(); ++index )
					{
						const auto [currentX, currentY] = pending[index];
						for ( int direction = 0; direction < 4; ++direction )
						{
							const int nextX = currentX + dx[direction];
							const int nextY = currentY + dy[direction];
							if ( nextX < 0 || nextY < 0
								|| nextX >= candidate.width
								|| nextY >= candidate.height )
							{
								continue;
							}
							const std::size_t next = static_cast<std::size_t>(
								nextY + nextX * candidate.height);
							if ( graph.subzones[next] || parentMap[next] <= 0
								|| gateTiles[next] )
							{
								continue;
							}
							graph.subzones[next] = numSubzones;
							pending.emplace_back(nextX, nextY);
						}
					}
					++numSubzones;
				}
			}
			graph.numSubzones = numSubzones;
			graph.adjacency.resize(static_cast<std::size_t>(numSubzones));

			for ( node_t* node = candidate.entities->first; node; node = node->next )
			{
				const auto* entity = static_cast<const Entity*>(node->element);
				if ( !entity || entity->behavior != &actGate )
				{
					continue;
				}
				const int gateX = static_cast<int>(entity->x) >> 4;
				const int gateY = static_cast<int>(entity->y) >> 4;
				const real_t angle = normaliseAngle2PI(entity->yaw);
				const bool northSouth = limbAngleWithinRange(angle, .05, PI / 2)
					|| limbAngleWithinRange(angle, .05, 3 * PI / 2);
				if ( gateX < 0 || gateY < 0
					|| gateX >= candidate.width || gateY >= candidate.height
					|| (northSouth && (gateY == 0 || gateY + 1 >= candidate.height))
					|| (!northSouth && (gateX == 0 || gateX + 1 >= candidate.width)) )
				{
					error = "candidate gate has no in-bounds adjacent path subzones";
					return false;
				}
				const std::size_t zone1Index = static_cast<std::size_t>(
					northSouth ? gateY - 1 + gateX * candidate.height
						: gateY + (gateX - 1) * candidate.height);
				const std::size_t zone2Index = static_cast<std::size_t>(
					northSouth ? gateY + 1 + gateX * candidate.height
						: gateY + (gateX + 1) * candidate.height);
				const int zone1 = graph.subzones[zone1Index];
				const int zone2 = graph.subzones[zone2Index];
				const std::size_t middleIndex = static_cast<std::size_t>(
					gateY + gateX * candidate.height);
				graph.subzones[middleIndex] = zone1 + zone2 * 10000;
				graph.gates.push_back({ gateX, gateY, zone1, zone2,
					northSouth ? GateGraph::DIR_NORTHSOUTH : GateGraph::DIR_EASTWEST,
					entity->getUID() });
				graph.edges.emplace_back(zone1, zone2);
				const std::size_t gateIndex = graph.gates.size() - 1;
				if ( zone1 > 0 && zone2 > 0
					&& zone1 < numSubzones && zone2 < numSubzones
					&& zone1 != zone2 )
				{
					graph.adjacency[static_cast<std::size_t>(zone1)].push_back(
						{ zone2, gateIndex });
					graph.adjacency[static_cast<std::size_t>(zone2)].push_back(
						{ zone1, gateIndex });
				}
			}
			return true;
		};

		if ( !build(prepared.grounded, pathMaps.grounded)
			|| !build(prepared.flying, pathMaps.flying) )
		{
			return false;
		}
		result = std::move(prepared);
	}
	catch ( const std::exception& exception )
	{
		error = "candidate gate-graph preparation failed: ";
		error += exception.what();
		return false;
	}
	catch ( ... )
	{
		error = "candidate gate-graph preparation failed";
		return false;
	}
	return true;
}

bool candidateGateRouteExists(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	const CandidateGateGraph& graph, const int sourceZone,
	const int destinationZone)
{
	if ( !candidate.tiles || candidate.width <= 0 || candidate.height <= 0
		|| candidate.width > 256 || candidate.height > 256
		|| graph.numSubzones <= 1
		|| graph.subzones.size() != static_cast<std::size_t>(candidate.width)
			* static_cast<std::size_t>(candidate.height)
		|| graph.numSubzones > static_cast<int>(graph.subzones.size()) + 1
		|| graph.adjacency.size() != static_cast<std::size_t>(graph.numSubzones)
		|| sourceZone <= 0 || destinationZone <= 0
		|| sourceZone >= graph.numSubzones
		|| destinationZone >= graph.numSubzones )
	{
		return false;
	}
	if ( sourceZone == destinationZone )
	{
		return true;
	}

	std::vector<int> pending;
	std::vector<Uint8> visited(static_cast<std::size_t>(graph.numSubzones), 0);
	pending.reserve(graph.numSubzones);
	pending.push_back(sourceZone);
	visited[static_cast<std::size_t>(sourceZone)] = 1;
	for ( std::size_t index = 0; index < pending.size(); ++index )
	{
		const int current = pending[index];
		for ( const CandidateGateLink& link :
			graph.adjacency[static_cast<std::size_t>(current)] )
		{
			const int neighbour = link.destinationZone;
			if ( neighbour <= 0 || neighbour >= graph.numSubzones
				|| visited[static_cast<std::size_t>(neighbour)]
				|| link.gateIndex >= graph.gates.size() )
			{
				continue;
			}
			const CandidateGateNode& gate = graph.gates[link.gateIndex];
			if ( gate.x < 0 || gate.y < 0
				|| gate.x >= candidate.width || gate.y >= candidate.height )
			{
				continue;
			}
			list_t* const tileEntities = candidateTileIndex.getTileList(gate.x, gate.y);
			bool candidateGateOpen = false;
			if ( tileEntities )
			{
				for ( node_t* node = tileEntities->first; node; node = node->next )
				{
					const auto* entity = static_cast<const Entity*>(node->element);
					if ( entity && entity->behavior == &actGate
						&& entity->getUID() == gate.uid )
					{
						candidateGateOpen = entity->flags[PASSABLE];
						break;
					}
				}
			}
			// Missing or stale candidate gate identity fails closed.
			if ( !candidateGateOpen )
			{
				continue;
			}
			if ( neighbour == destinationZone )
			{
				return true;
			}
			visited[static_cast<std::size_t>(neighbour)] = 1;
			pending.push_back(neighbour);
		}
	}
	return false;
}

bool generatePathOnCandidateMap(
	const map_t& candidate, TileEntityListHandler& candidateTileIndex,
	const std::vector<int>& pathMap, const CandidateGateGraph& candidateGateGraph,
	const int x1, const int y1, const int x2, const int y2,
	std::vector<pathnode_t>& result, std::string& error,
	const int maxExpandedNodes, Entity* mover, Entity* target)
{
	error.clear();
	if ( !candidate.tiles || !candidate.entities
		|| candidate.width <= 0 || candidate.height <= 0
		|| candidate.width > 256 || candidate.height > 256 )
	{
		error = "candidate path query requires valid bounded geometry";
		return false;
	}
	const std::size_t width = static_cast<std::size_t>(candidate.width);
	const std::size_t height = static_cast<std::size_t>(candidate.height);
	const std::size_t cellCount = width * height;
	if ( pathMap.size() != cellCount
		|| candidateGateGraph.subzones.size() != cellCount
		|| candidateGateGraph.numSubzones <= 1
		|| candidateGateGraph.numSubzones > static_cast<int>(cellCount) + 1
		|| candidateGateGraph.adjacency.size()
			!= static_cast<std::size_t>(candidateGateGraph.numSubzones) )
	{
		error = "candidate path query requires complete path and gate graph buffers";
		return false;
	}
	if ( x1 < 0 || y1 < 0 || x2 < 0 || y2 < 0
		|| x1 >= candidate.width || x2 >= candidate.width
		|| y1 >= candidate.height || y2 >= candidate.height )
	{
		error = "candidate path endpoints are outside candidate geometry";
		return false;
	}
	if ( maxExpandedNodes <= 0 )
	{
		error = "candidate path search requires a positive expansion limit";
		return false;
	}
	if ( x1 == x2 && y1 == y2 )
	{
		return false;
	}

	try
	{
		std::vector<int> gateAt(cellCount, -1);
		for ( std::size_t index = 0; index < candidateGateGraph.gates.size(); ++index )
		{
			const CandidateGateNode& gate = candidateGateGraph.gates[index];
			if ( gate.x < 0 || gate.y < 0
				|| gate.x >= candidate.width || gate.y >= candidate.height )
			{
				error = "candidate gate graph contains an out-of-bounds gate";
				return false;
			}
			const std::size_t gateCell = static_cast<std::size_t>(
				gate.y + gate.x * candidate.height);
			if ( gateAt[gateCell] != -1 )
			{
				error = "candidate gate graph contains duplicate gate tiles";
				return false;
			}
			gateAt[gateCell] = static_cast<int>(index);
		}
		for ( std::size_t cell = 0; cell < cellCount; ++cell )
		{
			const int subzone = candidateGateGraph.subzones[cell];
			if ( gateAt[cell] >= 0 )
			{
				const CandidateGateNode& gate = candidateGateGraph.gates[
					static_cast<std::size_t>(gateAt[cell])];
				const std::int64_t encodedGateZone = gate.zone1
					+ static_cast<std::int64_t>(gate.zone2) * 10000;
				if ( encodedGateZone < std::numeric_limits<int>::min()
					|| encodedGateZone > std::numeric_limits<int>::max()
					|| subzone != static_cast<int>(encodedGateZone) )
				{
					error = "candidate gate subzone identity does not match its gate record";
					return false;
				}
				continue;
			}
			if ( pathMap[cell] <= 0 )
			{
				if ( subzone != 0 )
				{
					error = "candidate gate topology marks a blocked path tile as walkable";
					return false;
				}
			}
			else if ( subzone <= 0
				|| subzone >= candidateGateGraph.numSubzones )
			{
				error = "candidate path and gate subzone maps disagree";
				return false;
			}
		}
		std::vector<Uint8> candidateGateOpen(candidateGateGraph.gates.size(), 0);
		for ( std::size_t gateIndex = 0;
			gateIndex < candidateGateGraph.gates.size(); ++gateIndex )
		{
			const CandidateGateNode& gate = candidateGateGraph.gates[gateIndex];
			list_t* const entities = candidateTileIndex.getTileList(gate.x, gate.y);
			if ( !entities )
			{
				continue;
			}
			for ( node_t* node = entities->first; node; node = node->next )
			{
				const auto* entity = static_cast<const Entity*>(node->element);
				if ( entity && entity->behavior == &actGate
					&& entity->getUID() == gate.uid )
				{
					candidateGateOpen[gateIndex] = entity->flags[PASSABLE] ? 1 : 0;
					break;
				}
			}
		}

		std::vector<Uint8> walkable(cellCount, 0);
		for ( int x = 0; x < candidate.width; ++x )
		{
			for ( int y = 0; y < candidate.height; ++y )
			{
				const std::size_t cell = static_cast<std::size_t>(y + x * candidate.height);
				if ( pathMap[cell] <= 0 )
				{
					continue;
				}
				const int indexedGate = gateAt[cell];
				bool canOccupy = indexedGate < 0
					|| candidateGateOpen[static_cast<std::size_t>(indexedGate)] != 0;
				if ( list_t* entities = candidateTileIndex.getTileList(x, y) )
				{
					for ( node_t* node = entities->first; node; node = node->next )
					{
						const auto* entity = static_cast<const Entity*>(node->element);
						if ( !entity || entity == mover || entity == target )
						{
							continue;
						}
						if ( entity->behavior == &actGate )
						{
							if ( indexedGate < 0
								|| candidateGateGraph.gates[
									static_cast<std::size_t>(indexedGate)].uid != entity->getUID()
								|| !candidateGateOpen[
									static_cast<std::size_t>(indexedGate)] )
							{
								canOccupy = false;
								break;
							}
						}
						else if ( isPathObstacle(const_cast<Entity*>(entity)) )
						{
							canOccupy = false;
							break;
						}
					}
				}
				walkable[cell] = canOccupy ? 1 : 0;
			}
		}

		const auto cellIndex = [&](const int x, const int y) {
			return static_cast<std::size_t>(y + x * candidate.height);
		};
		if ( !walkable[cellIndex(x1, y1)] || !walkable[cellIndex(x2, y2)] )
		{
			return false;
		}

		std::unordered_map<PathNodeKey, pathnode_t> openSet;
		std::unordered_map<PathNodeKey, pathnode_t> closedSet;
		AStarQueue queue;
		const std::size_t reserveCount = std::min<std::size_t>(
			cellCount, static_cast<std::size_t>(maxExpandedNodes));
		openSet.reserve(reserveCount);
		closedSet.reserve(reserveCount);
		queue.reserve(reserveCount);
		const auto canEnter = [&](const int fromX, const int fromY,
			const int toX, const int toY, const bool diagonal) {
			if ( toX < 0 || toY < 0 || toX >= candidate.width
				|| toY >= candidate.height || !walkable[cellIndex(toX, toY)] )
			{
				return false;
			}
			return !diagonal
				|| (walkable[cellIndex(toX, fromY)]
					&& walkable[cellIndex(fromX, toY)]);
		};
		const auto shouldStop = [](const int tries, const int limit) {
			return tries >= limit;
		};
		const auto onDiscover = [](int, int, int, int) {};
		AStarSearchResult search = runAStarSearch(
			x1, y1, x2, y2, maxExpandedNodes,
			canEnter, shouldStop, onDiscover, openSet, closedSet, queue);
		if ( search.found )
		{
			result.swap(search.path);
			return true;
		}
	}
	catch ( const std::exception& exception )
	{
		error = "candidate path search failed: ";
		error += exception.what();
		return false;
	}
	catch ( ... )
	{
		error = "candidate path search failed";
		return false;
	}
	return false;
}

void fillPathMap(int* pathMap, int x, int y, int zone)
{
	const int mapWidth = static_cast<int>(map.width);
	const int mapHeight = static_cast<int>(map.height);
	const int tileColumnStride = MAPLAYERS * mapHeight;
	const bool flyingPathMap = pathMap == pathMapFlying;
	const auto isWalkable = [&](const int tileX, const int tileY) {
		const int tileIndex =
			tileY * MAPLAYERS
			+ tileX * tileColumnStride;
		const Sint32 floorTile = map.tiles[tileIndex];
		const bool noObstacleTile =
			!map.tiles[OBSTACLELAYER + tileIndex];
		bool obstacle =
			!(noObstacleTile
				&& floorTile
				&& !(swimmingtiles[floorTile]
					|| lavatiles[floorTile]));
		if ( flyingPathMap && noObstacleTile )
		{
			obstacle = false;
		}
		if ( obstacle )
		{
			return false;
		}

		if ( list_t* list = checkTileForEntity(tileX, tileY) )
		{
			for ( node_t* node = list->first; node != nullptr; node = node->next )
			{
				Entity* entity = (Entity*)node->element;
				if ( entity && isPathObstacle(entity) )
				{
					return false;
				}
			}
		}
		return true;
	};

	if ( !isWalkable(x, y) )
	{
		return;
	}

	static constexpr int dx[4] = { 1, -1, 0, 0 };
	static constexpr int dy[4] = { 0, 0, 1, -1 };
	static thread_local std::vector<std::pair<int, int>> pending;
	const std::size_t mapSize =
		static_cast<std::size_t>(mapWidth)
		* static_cast<std::size_t>(map.height);
	if ( pending.capacity() < mapSize )
	{
		pending.reserve(mapSize);
	}
	pending.clear();
	pending.emplace_back(x, y);
	pathMap[y + x * mapHeight] = zone;

	for ( std::size_t index = 0; index < pending.size(); ++index )
	{
		const auto [currentX, currentY] = pending[index];
		for ( int direction = 0; direction < 4; ++direction )
		{
			const int nextX = currentX + dx[direction];
			const int nextY = currentY + dy[direction];
			if ( nextX < 0
				|| nextX >= mapWidth
				|| nextY < 0
				|| nextY >= map.height )
			{
				continue;
			}

			const int nextIndex = nextY + nextX * mapHeight;
			if ( pathMap[nextIndex] || !isWalkable(nextX, nextY) )
			{
				continue;
			}
			pathMap[nextIndex] = zone;
			pending.emplace_back(nextX, nextY);
		}
	}
	++pathMapZone;
}






bool isPathObstacle(Entity* entity)
{
	if ( entity->behavior == &actHeadstone )
	{
		return true;
	}
	else if(entity->behavior == &actSink )
	{
		return true;
	}
	else if ( entity->behavior == &actFountain )
	{
		return true;
	}
	else if ( entity->behavior == &actPowerCrystal || entity->behavior == &actPowerCrystalBase )
	{
		return true;
	}
	else if ( entity->behavior == &actPedestalBase || entity->behavior == &actPedestalOrb )
	{
		return true;
	}
	else if ( entity->behavior == &actStatue )
	{
		return true;
	}
	else if ( entity->behavior == &actTeleportShrine /*|| entity->behavior == &actSpellShrine*/ )
	{
		return true;
	}
	else if ( entity->behavior == &::actDaedalusShrine )
	{
		return true;
	}
	else if ( entity->behavior == &::actAssistShrine )
	{
		return true;
	}
	else if ( entity->behavior == &actStalagColumn
		|| entity->behavior == &actStalagFloor
		|| entity->behavior == &actColumn )
	{
		return true;
	}
	else if ( entity->behavior == &actPistonBase || entity->behavior == &actPistonCam )
	{
		return true;
	}
	else if ( entity->behavior == &actColliderDecoration && entity->colliderHasCollision != 0
		&& !entity->isDamageableCollider() )
	{
		return true;
	}
	else if ( entity->behavior == &actStalagCeiling )
	{
		if ( entity->z > -8 )
		{
			// not on ceiling layer
			return true;
		}
	}
	else if ( entity->behavior == &actCauldron )
	{
		return false;
	}
	else if ( entity->behavior == &actWorkbench )
	{
		return false;
	}
	else if ( entity->behavior == &actMailbox )
	{
		return false;
	}
	return false;
}


void GateGraph::buildGraph(const int parentMapType)
{
	mapSubzones = (int*)calloc(map.width * map.height, sizeof(int));

	int* parentMap = nullptr;
	this->parentMapType = parentMapType;
	if ( parentMapType == GateGraph::GATE_GRAPH_GROUNDED )
	{
		parentMap = pathMapGrounded;
	}
	else if ( parentMapType == GateGraph::GATE_GRAPH_FLYING )
	{
		parentMap = pathMapFlying;
	}
	else
	{
		printlog("[Gate Graph]: No matching type found: %d", parentMapType);
		return;
	}

	if ( !parentMap )
	{
		printlog("[Gate Graph]: Parent map was NULL: %d", parentMapType);
		return;
	}

	const int mapHeight = static_cast<int>(map.height);
	bIsInit = true;
	numSubzones = 1;
	for ( int y = 0; y < map.height; y++ )
	{
		for ( int x = 0; x < map.width; x++ )
		{
			const int index = y + x * mapHeight;
			int zone = parentMap[index];
			if ( zone > 0 && !mapSubzones[index] )
			{
				fillPathMap(x, y);
			}
		}
	}

	for ( node_t* entityNode = map.entities->first; entityNode != nullptr; entityNode = entityNode->next )
	{
		Entity* entity = (Entity*)entityNode->element;
		if ( entity->behavior == &actGate )
		{
			int ix = ((int)entity->x >> 4);
			int iy = ((int)entity->y >> 4);
			real_t angle = normaliseAngle2PI(entity->yaw);
			if ( limbAngleWithinRange(angle, .05, PI / 2) || limbAngleWithinRange(angle, .05, 3 * PI / 2) )
			{
				int zone1 = mapSubzones[(iy - 1) + ix * map.height];
				int zone2 = mapSubzones[(iy + 1) + ix * map.height];
				int& middleZone = mapSubzones[iy + ix * map.height];
				middleZone = zone1 + (zone2 * 10000);
				addGate(ix, iy, zone1, zone2, entity->getUID(), DIR_NORTHSOUTH);
				/*printlog("N/S Gate: %d, %d: subzones: %d | %d (i am %d)", 
					ix, iy, zone1, zone2, middleZone);*/
			}
			else
			{
				int zone1 = mapSubzones[iy + (ix - 1) * map.height];
				int zone2 = mapSubzones[iy + (ix + 1) * map.height];
				int& middleZone = mapSubzones[iy + ix * map.height];
				middleZone = zone1 + (zone2 * 10000);
				addGate(ix, iy,	zone1, zone2, entity->getUID(), DIR_EASTWEST);
				/*printlog("E/W Gate: %d, %d: subzones: %d | %d (i am %d)", 
					ix, iy, zone1, zone2, middleZone);*/
			}
		}
	}
	for ( auto& pair : gateNodes )
	{
		addEdge(pair.second.zone1, pair.second.zone2);
	}

	for ( int i = 0; i < numSubzones; ++i )
	{
		for ( int j = 0; j < numSubzones; ++j )
		{
			if ( i == j ) { continue; }
			if ( connectedZones[i].find(j) != connectedZones[i].end() )
			{
				continue;
			}
			if ( connectedZones[j].find(i) != connectedZones[j].end() )
			{
				continue;
			}
			if ( isConnected(i, j) )
			{
				connectedZones[i].insert(j);
				connectedZones[j].insert(i);
			}
		}
	}

	printlog("[Gate Graph]: Map %d Built successfully.", parentMapType);
}

void GateGraph::fillPathMap(int x, int y)
{
	const int mapHeight = static_cast<int>(map.height);
	int* parentMap = nullptr;
	if ( parentMapType == GateGraph::GATE_GRAPH_GROUNDED )
	{
		parentMap = pathMapGrounded;
	}
	else if ( parentMapType == GateGraph::GATE_GRAPH_FLYING )
	{
		parentMap = pathMapFlying;
	}

	const auto isGate = [](const int tileX, const int tileY) {
		if ( list_t* list = checkTileForEntity(tileX, tileY) )
		{
			for ( node_t* node = list->first; node != nullptr; node = node->next )
			{
				Entity* entity = static_cast<Entity*>(node->element);
				if ( entity && entity->behavior == &actGate )
				{
					return true;
				}
			}
		}
		return false;
	};

	if ( isGate(x, y) )
	{
		return;
	}

	static thread_local std::vector<std::pair<int, int>> pending;
	const std::size_t mapSize = static_cast<std::size_t>(map.width) * map.height;
	if ( pending.capacity() < mapSize )
	{
		pending.reserve(mapSize);
	}
	pending.clear();

	const int startIndex = y + x * mapHeight;
	mapSubzones[startIndex] = numSubzones;
	pending.emplace_back(x, y);
	for ( std::size_t index = 0; index < pending.size(); ++index )
	{
		const auto [currentX, currentY] = pending[index];
		static constexpr int dx[4] = { 1, -1, 0, 0 };
		static constexpr int dy[4] = { 0, 0, 1, -1 };
		for ( int direction = 0; direction < 4; ++direction )
		{
			const int nextX = currentX + dx[direction];
			const int nextY = currentY + dy[direction];
			if ( nextX < 0 || nextX >= map.width || nextY < 0 || nextY >= map.height )
			{
				continue;
			}

			const int nextIndex = nextY + nextX * mapHeight;
			if ( mapSubzones[nextIndex]
				|| !parentMap[nextIndex]
				|| isGate(nextX, nextY) )
			{
				continue;
			}
			mapSubzones[nextIndex] = numSubzones;
			pending.emplace_back(nextX, nextY);
		}
	}
	++numSubzones;
}

void GateGraph::debugPaths()
{
	return;
	for ( int i = 0; i < numSubzones; ++i )
	{
		if ( connectedZones.find(i) == connectedZones.end() )
		{
			printlog("[Gate Graph]: Zone %d is isolated.", i);
		}
		else
		{
			for ( int j = 0; j < numSubzones; ++j )
			{
				if ( i == j ) { continue; }
				auto pathMap = getPath(i, j);

				if ( pathMap.find(j) == pathMap.end() )
				{
					printlog("[Gate Graph]: No path from %d to %d", i, j);
				}
				else
				{
					std::vector<int> path;
					int current = j;
					std::string pathStr = "[Gate Graph]: Path from ";
					pathStr += std::to_string(i);
					pathStr += " to ";
					pathStr += std::to_string(j);
					pathStr += ":    ";

					while ( current != i )
					{
						path.push_back(current);
						current = pathMap[current];
					}
					path.push_back(i);
					for ( auto p : path )
					{
						pathStr += std::to_string(p);
						pathStr += ",";
					}
					printlog(pathStr.c_str());
				}
			}
		}
	}
}

bool GateGraph::generatePath(Entity* my, int x1, int y1, int x2, int y2)
{
	int srcZone = mapSubzones[y1 + x1 * map.height];
	int destZone = mapSubzones[y2 + x2 * map.height];
	if ( srcZone < numSubzones && destZone < numSubzones )
	{
		if ( srcZone == destZone ) { return true; }

		if ( !isConnected(srcZone, destZone) )
		{
			return false;
		}

		auto path = getPath(srcZone, destZone);
		if ( path.find(destZone) != path.end() )
		{
			if ( *cvar_pathing_debug )
			{
				messagePlayer(0, MESSAGE_DEBUG, "[Gate Graph]: Path exists from (%d, %d) to (%d, %d)", x1, y1, x2, y2);
			}
			return true;
		}
		if ( *cvar_pathing_debug )
		{
			messagePlayer(0, MESSAGE_DEBUG, "[Gate Graph]: No path from (%d, %d) to (%d, %d)", x1, y1, x2, y2);
		}
		return false;
	}
	else
	{
		// on a gate edge
		std::vector<int> srcZonesToTest;
		std::vector<int> destZonesToTest;
		if ( srcZone >= numSubzones )
		{
			GateNode_t& srcGate = getGate(x1, y1);
			if ( srcGate.zone1 != -1 )
			{
				srcZonesToTest.push_back(std::min(srcGate.zone1, srcGate.zone2));
				srcZonesToTest.push_back(std::max(srcGate.zone1, srcGate.zone2));
			}
		}
		else
		{
			srcZonesToTest.push_back(srcZone);
		}
		if ( destZone >= numSubzones )
		{
			GateNode_t& destGate = getGate(x2, y2);
			if ( destGate.zone1 != -1 )
			{
				destZonesToTest.push_back(std::min(destGate.zone1, destGate.zone2));
				destZonesToTest.push_back(std::max(destGate.zone1, destGate.zone2));
			}
		}
		else
		{
			destZonesToTest.push_back(destZone);
		}

		std::unordered_set<int> visited;
		std::unordered_set<int> uniqueZones;

		enum OnGateDir
		{
			NONE = -1,
			EAST,
			SOUTH,
			WEST,
			NORTH
		};
		OnGateDir standingOnGateDirection = NONE;
		Entity* standingOnGateEntity = nullptr;
		auto& gate = getGate(static_cast<int>(my->x / 16), static_cast<int>(my->y / 16));
		if ( gate.zone1 != -1 && gate.x == x1 && gate.y == y1 )
		{
			// we're standing on a gate, matching the start coordinates of path
			if ( standingOnGateEntity = uidToEntity(gate.uid) ) 
			{
				if ( !standingOnGateEntity->flags[PASSABLE] && !entityInsideEntity(my, standingOnGateEntity) )
				{
					if ( gate.direction == DIR_NORTHSOUTH )
					{
						if ( my->y > standingOnGateEntity->y )
						{
							standingOnGateDirection = SOUTH;
							//messagePlayer(0, MESSAGE_DEBUG, "SOUTH");
						}
						else if ( my->y < standingOnGateEntity->y )
						{
							standingOnGateDirection = NORTH;
							//messagePlayer(0, MESSAGE_DEBUG, "NORTH");
						}
					}
					else if ( gate.direction == DIR_EASTWEST )
					{
						if ( my->x > standingOnGateEntity->x )
						{
							standingOnGateDirection = EAST;
							//messagePlayer(0, MESSAGE_DEBUG, "EAST");
						}
						else if ( my->x < standingOnGateEntity->x )
						{
							standingOnGateDirection = WEST;
							//messagePlayer(0, MESSAGE_DEBUG, "WEST");
						}
					}
				}
				else
				{
					standingOnGateEntity = nullptr;
				}
			}
		}

		for ( auto x : srcZonesToTest )
		{
			for ( auto y : destZonesToTest )
			{
				// check the gate
				if ( x == y ) 
				{ 
					if ( standingOnGateEntity )
					{
						if ( standingOnGateDirection == SOUTH || standingOnGateDirection == EAST )
						{
							if ( x == gate.zone2 )
							{
								if ( *cvar_pathing_debug )
								{
									messagePlayer(0, MESSAGE_DEBUG, "[Gate Graph]: Path exists from (%d, %d) to (%d, %d) (standing on gate in direction: %d", x1, y1, x2, y2, standingOnGateDirection);
								}
								return true;
							}
						}
						else if ( standingOnGateDirection == NORTH || standingOnGateDirection == WEST )
						{
							if ( x == gate.zone1 )
							{
								if ( *cvar_pathing_debug )
								{
									messagePlayer(0, MESSAGE_DEBUG, "[Gate Graph]: Path exists from (%d, %d) to (%d, %d) (standing on gate in direction: %d", x1, y1, x2, y2, standingOnGateDirection);
								}
								return true;
							}
						}
					}
					uniqueZones.insert(x);
					continue; 
				} 
				int x3 = std::min(x, y);
				int y3 = std::max(x, y);
				if ( visited.find(x3 + y3 * 10000) == visited.end() )
				{
					if ( isConnected(x3, y3) )
					{
						auto path = getPath(x3, y3);
						if ( path.find(y3) != path.end() )
						{
							if ( *cvar_pathing_debug )
							{
								messagePlayer(0, MESSAGE_DEBUG, "[Gate Graph]: Path exists from (%d, %d) to (%d, %d)", x1, y1, x2, y2);
							}
							return true;
						}
					}
					visited.insert(x3 + y3 * 10000);
					uniqueZones.insert(x);
					uniqueZones.insert(y);
				}
			}
		}

		if ( uniqueZones.size() == 1 )
		{
			if ( *cvar_pathing_debug )
			{
				messagePlayer(0, MESSAGE_DEBUG, "[Gate Graph]: Path exists from (%d, %d) to (%d, %d), no unique zones", x1, y1, x2, y2);
			}
			return true;
		}
	}

	if ( *cvar_pathing_debug )
	{
		messagePlayer(0, MESSAGE_DEBUG, "[Gate Graph]: No path found (%d-%d) from (%d, %d) to (%d, %d)", srcZone, destZone, x1, y1, x2, y2);
	}
	return false;
}
