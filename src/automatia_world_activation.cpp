#include "automatia_world_activation.hpp"
#include "main.hpp"
#include "paths.hpp"

#include "automatia_detached_world.hpp"
#include "entity.hpp"
#include "game.hpp"
#include "magic/magic.hpp"
#include "player.hpp"
#include "vertical_navigation.hpp"
#include "world_state.hpp"

#include <cmath>
#include <limits>
#include <new>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
void keepEntityAlive(void*) {}

bool isSupportedUnindexedSharedSentinel(const Entity& entity) noexcept
{
	return static_cast<Sint32>(entity.getUID()) == -3
		&& (entity.behavior == &actFlame
			|| entity.behavior == &actMagicRangefinder);
}

bool isSupportedPlayerHudBehavior(const Entity& entity) noexcept
{
	return entity.behavior == &actHudWeapon
		|| entity.behavior == &actHudArm
		|| entity.behavior == &actLeftHandMagic
		|| entity.behavior == &actRightHandMagic
		|| entity.behavior == &actHudShield
		|| entity.behavior == &actHudAdditional
		|| entity.behavior == &actHudArrowModel
		|| entity.behavior == &actHudAdditional2
		|| entity.behavior == &actMagicRangefinder;
}

bool hasFiniteCoordinatesOutsideTileIndex(const Entity& entity) noexcept
{
	return TileEntityListHandler::hasFiniteOutOfGridTileCoordinates(
		static_cast<double>(entity.x), static_cast<double>(entity.y));
}

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
CandidateRuntimeActivationFailurePointForTesting candidateActivationFailurePoint =
	CandidateRuntimeActivationFailurePointForTesting::None;
CandidateRuntimeActivationFailureEvidenceForTesting
	candidateActivationFailureEvidence{};

bool consumeCandidateActivationFailurePoint(
	const CandidateRuntimeActivationFailurePointForTesting point) noexcept
{
	if (candidateActivationFailurePoint != point)
	{
		return false;
	}
	candidateActivationFailurePoint =
		CandidateRuntimeActivationFailurePointForTesting::None;
	return true;
}
#endif

void rebindTileList(list_t& tile)
{
    for (node_t* node = tile.first; node; node = node->next)
    {
        node->list = &tile;
    }
}
}

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
void setCandidateRuntimeActivationFailurePointForTesting(
	const CandidateRuntimeActivationFailurePointForTesting point) noexcept
{
	candidateActivationFailurePoint = point;
	candidateActivationFailureEvidence = {};
}

CandidateRuntimeActivationFailureEvidenceForTesting
getCandidateRuntimeActivationFailureEvidenceForTesting() noexcept
{
	return candidateActivationFailureEvidence;
}
#endif

TileEntityListHandler::AdditionalFloorGrid::~AdditionalFloorGrid()
{
    for (auto& tile : tiles)
    {
        if (tile.second)
        {
            list_FreeAll(tile.second.get());
        }
    }
}

list_t* TileEntityListHandler::getTileListForFloor(
    const int x,
    const int y,
    const PlayableFloorId playableFloor,
    const bool createFloor)
{
    if (x < 0 || x >= kMaxMapDimension || y < 0 || y >= kMaxMapDimension)
    {
        return nullptr;
    }
    if (playableFloor == DEFAULT_PLAYABLE_FLOOR)
    {
        return &gridEntities[x][y];
    }

    AdditionalFloorGrid* floorGrid = nullptr;
    if (playableFloor >= 0
        && playableFloor < static_cast<PlayableFloorId>(MAX_PLAYABLE_FLOORS_PER_MAP))
    {
        floorGrid = additionalFloorGridCache[static_cast<std::size_t>(playableFloor)];
    }

    auto floorIt = additionalFloorGrids.end();
    if (!floorGrid)
    {
        floorIt = additionalFloorGrids.find(playableFloor);
        if (floorIt == additionalFloorGrids.end())
        {
            if (!createFloor)
            {
                return nullptr;
            }
            floorIt = additionalFloorGrids.emplace(
                playableFloor,
                std::unique_ptr<AdditionalFloorGrid>(new AdditionalFloorGrid())).first;
        }
        floorGrid = floorIt->second.get();
        if (playableFloor >= 0
            && playableFloor < static_cast<PlayableFloorId>(MAX_PLAYABLE_FLOORS_PER_MAP))
        {
            additionalFloorGridCache[static_cast<std::size_t>(playableFloor)] = floorGrid;
        }
    }

    const int index = y + x * kMaxMapDimension;
    auto tileIt = floorGrid->tiles.find(index);
    if (tileIt == floorGrid->tiles.end())
    {
        if (!createFloor)
        {
            return nullptr;
        }
        std::unique_ptr<list_t> tile(new list_t{});
        tileIt = floorGrid->tiles.emplace(index, std::move(tile)).first;
    }
    return tileIt->second.get();
}

node_t* TileEntityListHandler::addEntity(Entity& entity)
{
    if (entity.myTileListNode || static_cast<Sint32>(entity.getUID()) <= -3)
    {
        return nullptr;
    }

    const double entityX = static_cast<double>(entity.x);
    const double entityY = static_cast<double>(entity.y);
    if (!std::isfinite(entityX) || !std::isfinite(entityY)
        || entityX < static_cast<double>(std::numeric_limits<int>::min())
        || entityX > static_cast<double>(std::numeric_limits<int>::max())
        || entityY < static_cast<double>(std::numeric_limits<int>::min())
        || entityY > static_cast<double>(std::numeric_limits<int>::max()))
    {
        return nullptr;
    }

    const int x = (static_cast<int>(entity.x) >> 4);
    const int y = (static_cast<int>(entity.y) >> 4);
    list_t* tileList = getTileListForFloor(x, y, entity.playableFloor, true);
    if (!tileList)
    {
        return nullptr;
    }

    node_t* node = list_AddNodeLast(tileList);
    if (!node)
    {
        return nullptr;
    }
    node->element = &entity;
    node->deconstructor = &keepEntityAlive;
    node->size = sizeof(Entity);
    entity.myTileListNode = node;
    return node;
}

bool TileEntityListHandler::validateEntityIndex(const list_t& entities) const noexcept
{
    try
    {
        std::unordered_set<const Entity*> entityOwners;
        for (const node_t* node = entities.first; node; node = node->next)
        {
            const auto* entity = static_cast<const Entity*>(node->element);
            if (!entity || node->list != &entities || entity->mynode != node
                || !entityOwners.insert(entity).second)
            {
                return false;
            }
        }

        std::unordered_set<const node_t*> indexedNodes;
        const auto validateBucket = [&entityOwners, &indexedNodes](
            const list_t& bucket, const PlayableFloorId floor,
            const int expectedX, const int expectedY) {
            std::size_t count = 0;
            for (const node_t* node = bucket.first; node; node = node->next)
            {
                if (!indexedNodes.insert(node).second || ++count > bucket.size
                    || node->list != &bucket || !node->element)
                {
                    return false;
                }
                const auto* entity = static_cast<const Entity*>(node->element);
                const double entityX = static_cast<double>(entity->x);
                const double entityY = static_cast<double>(entity->y);
                if (entityOwners.count(entity) == 0
                    || entity->myTileListNode != node
                    || entity->playableFloor != floor
                    || !std::isfinite(entityX) || !std::isfinite(entityY)
                    || entityX < static_cast<double>(std::numeric_limits<int>::min())
                    || entityX > static_cast<double>(std::numeric_limits<int>::max())
                    || entityY < static_cast<double>(std::numeric_limits<int>::min())
                    || entityY > static_cast<double>(std::numeric_limits<int>::max()))
                {
                    return false;
                }
                if ((static_cast<int>(entityX) >> 4) != expectedX
                    || (static_cast<int>(entityY) >> 4) != expectedY)
                {
                    return false;
                }
            }
            return count == bucket.size;
        };

        if (!gridEntities)
        {
            return false;
        }
        for (int x = 0; x < kMaxMapDimension; ++x)
        {
            for (int y = 0; y < kMaxMapDimension; ++y)
            {
                if (!validateBucket(gridEntities[x][y], DEFAULT_PLAYABLE_FLOOR,
                    x, y))
                {
                    return false;
                }
            }
        }
        for (const auto& floor : additionalFloorGrids)
        {
            if (!floor.second)
            {
                return false;
            }
            for (const auto& tile : floor.second->tiles)
            {
                if (!tile.second || tile.first < 0
                    || tile.first >= kMaxMapDimension * kMaxMapDimension)
                {
                    return false;
                }
                const int x = tile.first / kMaxMapDimension;
                const int y = tile.first % kMaxMapDimension;
                if (!validateBucket(*tile.second, floor.first, x, y))
                {
                    return false;
                }
            }
        }
        for (const node_t* node = entities.first; node; node = node->next)
        {
            const auto* entity = static_cast<const Entity*>(node->element);
            if (entity->myTileListNode
                && indexedNodes.count(entity->myTileListNode) == 0)
            {
                return false;
            }
        }
        return true;
    }
    catch (...)
    {
        return false;
    }
}

void TileEntityListHandler::emptyGridEntities()
{
    for (int x = 0; x < kMaxMapDimension; ++x)
    {
        for (int y = 0; y < kMaxMapDimension; ++y)
        {
            list_FreeAll(&gridEntities[x][y]);
        }
    }
    additionalFloorGridCache.fill(nullptr);
    additionalFloorGrids.clear();
}

list_t* TileEntityListHandler::getTileList(const int x, const int y)
{
    return getTileListForFloor(x, y, DEFAULT_PLAYABLE_FLOOR, false);
}

list_t* TileEntityListHandler::getTileList(
    const int x,
    const int y,
    const PlayableFloorId playableFloor)
{
    return getTileListForFloor(x, y, playableFloor, false);
}

bool TileEntityListHandler::hasFiniteOutOfGridTileCoordinates(
    const double x, const double y) noexcept
{
    if (!std::isfinite(x) || !std::isfinite(y)
        || x < static_cast<double>(std::numeric_limits<int>::min())
        || x > static_cast<double>(std::numeric_limits<int>::max())
        || y < static_cast<double>(std::numeric_limits<int>::min())
        || y > static_cast<double>(std::numeric_limits<int>::max()))
    {
        return false;
    }
    const int tileX = static_cast<int>(x) >> 4;
    const int tileY = static_cast<int>(y) >> 4;
    return tileX < 0 || tileX >= kMaxMapDimension
        || tileY < 0 || tileY >= kMaxMapDimension;
}

bool TileEntityListHandler::isEmpty() const noexcept
{
    for (int x = 0; x < kMaxMapDimension; ++x)
    {
        for (int y = 0; y < kMaxMapDimension; ++y)
        {
            const list_t& tile = gridEntities[x][y];
            if (tile.first || tile.last || tile.size != 0)
            {
                return false;
            }
        }
    }
    for (const auto& floor : additionalFloorGrids)
    {
        if (!floor.second)
        {
            continue;
        }
        for (const auto& tile : floor.second->tiles)
        {
            if (tile.second && (tile.second->first || tile.second->last
                || tile.second->size != 0))
            {
                return false;
            }
        }
    }
    return true;
}

void TileEntityListHandler::swapContents(TileEntityListHandler& other) noexcept
{
    if (this == &other)
    {
        return;
    }
    for (int x = 0; x < kMaxMapDimension; ++x)
    {
        for (int y = 0; y < kMaxMapDimension; ++y)
        {
            list_t& first = gridEntities[x][y];
            list_t& second = other.gridEntities[x][y];
            std::swap(first.first, second.first);
            std::swap(first.last, second.last);
            std::swap(first.size, second.size);
        }
    }
    additionalFloorGrids.swap(other.additionalFloorGrids);
    additionalFloorGridCache.swap(other.additionalFloorGridCache);

    for (int x = 0; x < kMaxMapDimension; ++x)
    {
        for (int y = 0; y < kMaxMapDimension; ++y)
        {
            rebindTileList(gridEntities[x][y]);
            rebindTileList(other.gridEntities[x][y]);
        }
    }
    for (const auto& floor : additionalFloorGrids)
    {
        if (floor.second)
        {
            for (const auto& tile : floor.second->tiles)
            {
                if (tile.second)
                {
                    rebindTileList(*tile.second);
                }
            }
        }
    }
    for (const auto& floor : other.additionalFloorGrids)
    {
        if (floor.second)
        {
            for (const auto& tile : floor.second->tiles)
            {
                if (tile.second)
                {
                    rebindTileList(*tile.second);
                }
            }
        }
    }
}

struct PreparedWorldActivationPlan::Impl
{
    struct IndexedEntityReceipt
    {
        Entity* entity = nullptr;
        node_t* tileNode = nullptr;
        int tileX = 0;
        int tileY = 0;
        PlayableFloorId playableFloor = DEFAULT_PLAYABLE_FLOOR;
    };

    std::unique_ptr<TileEntityListHandler> tileIndex;
    list_t* preparedEntities = nullptr;
    std::vector<IndexedEntityReceipt> indexedEntities;
    bool ready = false;
    bool ownsPreparedIndex = true;
    bool worldPublicationReceiptComplete = false;
    const map_t* worldPublicationCandidate = nullptr;
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    FailurePoint failurePoint = FailurePoint::None;
#endif

    ~Impl()
    {
        releasePreparedEntities();
    }

    bool fail(FailurePoint point)
    {
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
        if (failurePoint == point)
        {
            failurePoint = FailurePoint::None;
            return true;
        }
#else
        (void)point;
#endif
        return false;
    }

    void releasePreparedEntities() noexcept
    {
        if (ownsPreparedIndex)
        {
            for (const IndexedEntityReceipt& receipt : indexedEntities)
            {
                Entity* const entity = receipt.entity;
                if (entity && receipt.tileNode
                    && entity->myTileListNode == receipt.tileNode
                    && receipt.tileNode->element == entity)
                {
                    entity->myTileListNode = nullptr;
                }
            }
        }
        indexedEntities.clear();
        preparedEntities = nullptr;
        tileIndex.reset();
        ready = false;
        ownsPreparedIndex = true;
        worldPublicationReceiptComplete = false;
        worldPublicationCandidate = nullptr;
    }
};

PreparedWorldActivationPlan::PreparedWorldActivationPlan()
    : impl(new (std::nothrow) Impl)
{
}

PreparedWorldActivationPlan::~PreparedWorldActivationPlan() = default;
PreparedWorldActivationPlan::PreparedWorldActivationPlan(
    PreparedWorldActivationPlan&&) noexcept = default;
PreparedWorldActivationPlan& PreparedWorldActivationPlan::operator=(
    PreparedWorldActivationPlan&&) noexcept = default;

bool PreparedWorldActivationPlan::prepareDetachedCandidate(
    AutomatiaDetachedWorld::CandidateMap& candidate,
    const map_t& active,
    std::string& error)
{
    error.clear();
    if (!impl)
    {
        error = "unable to allocate activation-plan state";
        return false;
    }
    // A failed replacement must never leave an earlier candidate publishable.
    // Revoke its staged tile ownership before any candidate validation exit.
    impl->releasePreparedEntities();
    if (!candidate.validate(error))
    {
        if (error.empty())
        {
            error = "detached candidate is unavailable";
        }
        return false;
    }
    return prepareDetachedMap(candidate.mapForActivation(), active, error);
}

bool PreparedWorldActivationPlan::prepareDetachedMap(
    map_t& candidate,
    const map_t& active,
    std::string& error)
{
    error.clear();
    if (!impl)
    {
        error = "unable to allocate activation-plan state";
        return false;
    }
    impl->releasePreparedEntities();
    if (&candidate == &active || !candidate.tiles || !candidate.entities
        || candidate.width == 0 || candidate.height == 0
        || candidate.width > 256 || candidate.height > 256)
    {
        error = "candidate map identity or geometry is invalid for isolated tile-index preparation";
        return false;
    }

    std::size_t entityCount = 0;
    for (node_t* node = candidate.entities->first; node; node = node->next)
    {
        if (entityCount == std::numeric_limits<std::size_t>::max())
        {
            error = "candidate entity count exceeds the activation-plan bound";
            return false;
        }
        ++entityCount;
    }

    try
    {
        impl->indexedEntities.reserve(entityCount);
        if (impl->fail(FailurePoint::HandlerAllocation))
        {
            error = "injected prepared tile-index allocation failure";
            return false;
        }
        impl->tileIndex.reset(new (std::nothrow) TileEntityListHandler);
        if (!impl->tileIndex)
        {
            error = "unable to allocate isolated prepared tile index";
            return false;
        }

        std::size_t insertionIndex = 0;
        for (node_t* node = candidate.entities->first; node; node = node->next)
        {
            Entity* entity = static_cast<Entity*>(node->element);
            if (!entity || node->list != candidate.entities
                || entity->mynode != node || entity->myTileListNode)
            {
                error = "candidate entity ownership is invalid or already indexed";
                impl->releasePreparedEntities();
                return false;
            }

            const Sint32 runtimeUid = static_cast<Sint32>(entity->getUID());
            if (runtimeUid <= -3)
            {
                // The active TileEntityListHandler deliberately does not index
                // shared UID -3 Flame and Path-preview sentinels. Keep that
                // map-list ownership model in the isolated candidate index too.
                // Their exact behavior state is validated by candidate graph
                // capture before activation; every other reserved UID fails.
                if (!isSupportedUnindexedSharedSentinel(*entity))
                {
                    error = "candidate entity uses an unsupported unindexed reserved UID"
                        " (uid=" + std::to_string(runtimeUid) + ")";
                    impl->releasePreparedEntities();
                    return false;
                }
                continue;
            }

            // The active simulation retries indexing an entity every tick, but
            // valid player HUD callbacks intentionally live in screen-space
            // coordinates. When those finite coordinates fall outside the tile
            // handler, the active handler leaves the map-list entity unindexed.
            // Candidate preparation mirrors that derived-state result without
            // relaxing index failures for ordinary map entities.
            if (isSupportedPlayerHudBehavior(*entity)
                && hasFiniteCoordinatesOutsideTileIndex(*entity))
            {
                continue;
            }

            if (insertionIndex == 1
                && impl->fail(FailurePoint::EntityInsertion))
            {
                error = "injected prepared tile-index entity insertion failure";
                impl->releasePreparedEntities();
                return false;
            }
            node_t* tileNode = impl->tileIndex->addEntity(*entity);
            if (!tileNode || tileNode->element != entity || !tileNode->list
                || entity->myTileListNode != tileNode)
            {
                error = "candidate entity could not be inserted into isolated tile index"
                    " (uid=" + std::to_string(static_cast<Sint32>(entity->getUID()))
                    + ", sprite=" + std::to_string(entity->sprite)
                    + ", x=" + std::to_string(static_cast<double>(entity->x))
                    + ", y=" + std::to_string(static_cast<double>(entity->y))
                    + ", floor=" + std::to_string(
                        static_cast<unsigned int>(entity->playableFloor)) + ")";
                impl->releasePreparedEntities();
                return false;
            }
            impl->indexedEntities.push_back({
                entity,
                tileNode,
                static_cast<int>(entity->x) >> 4,
                static_cast<int>(entity->y) >> 4,
                entity->playableFloor});
            ++insertionIndex;
        }
    }
    catch (...)
    {
        impl->releasePreparedEntities();
        error = "exception while preparing isolated entity tile index";
        return false;
    }

    impl->ready = true;
    impl->ownsPreparedIndex = true;
    impl->preparedEntities = candidate.entities;
    return true;
}

bool PreparedWorldActivationPlan::tileIndexReady() const noexcept
{
    return impl && impl->ready && impl->tileIndex;
}

bool PreparedWorldActivationPlan::tileIndexReadyFor(
    const map_t& candidate) const noexcept
{
    if (!tileIndexReady() || !candidate.entities
        || candidate.entities != impl->preparedEntities)
    {
        return false;
    }

    std::size_t receiptIndex = 0;
    std::size_t visitedEntityCount = 0;
    node_t* previousEntityNode = nullptr;
    for (node_t* node = candidate.entities->first; node; node = node->next)
    {
        Entity* const entity = static_cast<Entity*>(node->element);
        if (!entity || node->list != candidate.entities
            || node->prev != previousEntityNode
            || (previousEntityNode && previousEntityNode->next != node)
            || entity->mynode != node
            || visitedEntityCount == std::numeric_limits<std::size_t>::max())
        {
            return false;
        }
        previousEntityNode = node;
        ++visitedEntityCount;

        const Sint32 runtimeUid = static_cast<Sint32>(entity->getUID());
        if (runtimeUid <= -3)
        {
            if (!isSupportedUnindexedSharedSentinel(*entity)
                || entity->myTileListNode)
            {
                return false;
            }
            continue;
        }

        if (isSupportedPlayerHudBehavior(*entity)
            && hasFiniteCoordinatesOutsideTileIndex(*entity))
        {
            if (entity->myTileListNode)
            {
                return false;
            }
            continue;
        }

        if (receiptIndex >= impl->indexedEntities.size())
        {
            return false;
        }
        const Impl::IndexedEntityReceipt& receipt =
            impl->indexedEntities[receiptIndex++];
        if (entity != receipt.entity || entity->playableFloor != receipt.playableFloor
            || !receipt.tileNode || entity->myTileListNode != receipt.tileNode
            || receipt.tileNode->element != entity)
        {
            return false;
        }

        const double entityX = static_cast<double>(entity->x);
        const double entityY = static_cast<double>(entity->y);
        if (!std::isfinite(entityX) || !std::isfinite(entityY)
            || entityX < static_cast<double>(std::numeric_limits<int>::min())
            || entityX > static_cast<double>(std::numeric_limits<int>::max())
            || entityY < static_cast<double>(std::numeric_limits<int>::min())
            || entityY > static_cast<double>(std::numeric_limits<int>::max())
            || (static_cast<int>(entityX) >> 4) != receipt.tileX
            || (static_cast<int>(entityY) >> 4) != receipt.tileY)
        {
            return false;
        }

        list_t* const expectedBucket = impl->tileIndex->getTileList(
            receipt.tileX, receipt.tileY, receipt.playableFloor);
        if (!expectedBucket || receipt.tileNode->list != expectedBucket
            || (receipt.tileNode->prev
                ? receipt.tileNode->prev->next != receipt.tileNode
                : expectedBucket->first != receipt.tileNode)
            || (receipt.tileNode->next
                ? receipt.tileNode->next->prev != receipt.tileNode
                : expectedBucket->last != receipt.tileNode))
        {
            return false;
        }
    }
    return visitedEntityCount == candidate.entities->size
        && receiptIndex == impl->indexedEntities.size()
        && previousEntityNode == candidate.entities->last;
}

bool PreparedWorldActivationPlan::preparePathMaps(
    const map_t& candidate, CandidatePathMaps& result, std::string& error)
{
    error.clear();
    if (!tileIndexReady())
    {
        error = "candidate path maps require a prepared candidate tile index";
        return false;
    }
    return prepareCandidatePathMaps(candidate, *impl->tileIndex, result, error);
}

bool PreparedWorldActivationPlan::prepareGateGraphs(
    const map_t& candidate, const CandidatePathMaps& pathMaps,
    CandidateGateGraphs& result, std::string& error)
{
    error.clear();
    if (!tileIndexReady())
    {
        error = "candidate gate graphs require a prepared candidate tile index";
        return false;
    }
    return prepareCandidateGateGraphs(
        candidate, *impl->tileIndex, pathMaps, result, error);
}

bool WorldPublicationReadinessReceipt::complete() const noexcept
{
    return mapStorageAndRegistry && runtimeReferences && playerStatOwnership
        && playerOccupancy && pathRuntime && visibility && runtimeLights
        && rendererResources && rngStreams && tileIndex && ambienceToken
        && noFailAuthoritativeCommitTail;
}

void PreparedWorldActivationPlan::recordWorldPublicationReadiness(
    const map_t& candidate,
    const WorldPublicationReadinessReceipt& receipt) noexcept
{
    if (!impl)
    {
        return;
    }
    impl->worldPublicationCandidate = &candidate;
    impl->worldPublicationReceiptComplete = receipt.complete()
        && tileIndexReadyFor(candidate);
}

bool PreparedWorldActivationPlan::completeForWorldPublication() const noexcept
{
    return impl && impl->worldPublicationReceiptComplete
        && impl->worldPublicationCandidate
        && tileIndexReadyFor(*impl->worldPublicationCandidate);
}

void PreparedWorldActivationPlan::publishTileIndex(
    TileEntityListHandler& destination,
    const map_t& publishedMap) noexcept
{
    if (impl)
    {
        impl->worldPublicationReceiptComplete = false;
        impl->worldPublicationCandidate = nullptr;
    }
    if (!tileIndexReadyFor(publishedMap) || !destination.isEmpty())
    {
        return;
    }
    destination.swapContents(*impl->tileIndex);
    impl->indexedEntities.clear();
    impl->tileIndex.reset();
    impl->preparedEntities = nullptr;
    impl->ownsPreparedIndex = false;
    impl->ready = false;
}

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
void PreparedWorldActivationPlan::setFailurePoint(const FailurePoint point) noexcept
{
    if (impl)
    {
        impl->failurePoint = point;
    }
}
#endif

struct AutomatiaIsolatedStartupServices::Impl
{
    // Declaration order is intentional. Destruction is reverse-order, so the
    // activation plan detaches every Entity tile back-pointer before the
    // binding releases the candidate lifetime lease.
    WorldState::CandidateStartupBinding binding;
    PreparedWorldActivationPlan activationPlan;
    VerticalNavigationGraph navigationGraph;
    CandidatePathMaps pathMaps;
    CandidateGateGraphs gateGraphs;
    CandidatePathRuntimeBinding pathRuntime;
    bool navigationGraphReady = false;
    bool pathMapsReady = false;
    bool gateGraphsReady = false;
};

AutomatiaIsolatedStartupServices::AutomatiaIsolatedStartupServices()
    : impl(new (std::nothrow) Impl)
{}

AutomatiaIsolatedStartupServices::~AutomatiaIsolatedStartupServices() = default;

AutomatiaIsolatedStartupServices::AutomatiaIsolatedStartupServices(
    AutomatiaIsolatedStartupServices&&) noexcept = default;

AutomatiaIsolatedStartupServices& AutomatiaIsolatedStartupServices::operator=(
    AutomatiaIsolatedStartupServices&&) noexcept = default;

bool AutomatiaIsolatedStartupServices::initialize(
    WorldState& state, const map_t& candidateMap, const map_t& activeMap,
    std::string& error)
{
    error.clear();
    if (!impl)
    {
        error = "unable to allocate isolated startup service state";
        return false;
    }
    if (ready())
    {
        error = "isolated startup services are already initialized";
        return false;
    }

    try
    {
        if (!state.bindCandidateForIsolatedStartup(
            candidateMap, impl->binding, error))
        {
            teardown();
            return false;
        }
        if (!impl->binding.prepareIsolatedTileIndex(
            impl->activationPlan, activeMap, error))
        {
            teardown();
            return false;
        }
        const AutomatiaDetachedWorld::CandidateMap* const candidate =
            impl->binding.candidate();
        if (!candidate || !impl->binding.map()
            || !rebuildVerticalNavigationGraphFromMap(
                impl->navigationGraph, candidate->identity(),
                const_cast<map_t&>(*impl->binding.map())))
        {
            error = "unable to prepare candidate vertical-navigation graph";
            teardown();
            return false;
        }
        impl->navigationGraphReady = true;
        if (!impl->activationPlan.preparePathMaps(
            *impl->binding.map(), impl->pathMaps, error))
        {
            teardown();
            return false;
        }
        impl->pathMapsReady = true;
        if (!impl->activationPlan.prepareGateGraphs(
            *impl->binding.map(), impl->pathMaps, impl->gateGraphs, error))
        {
            teardown();
            return false;
        }
        impl->gateGraphsReady = true;
        if (!impl->pathRuntime.prepare(
            *impl->binding.map(), impl->pathMaps, impl->gateGraphs, error))
        {
            teardown();
            return false;
        }
    }
    catch (const std::exception& exception)
    {
        error = "isolated candidate startup failed: ";
        error += exception.what();
        teardown();
        return false;
    }
    catch (...)
    {
        error = "isolated candidate startup failed with an unknown exception";
        teardown();
        return false;
    }

    if (!ready())
    {
        error = "isolated startup did not retain a complete candidate tile index";
        teardown();
        return false;
    }
    return true;
}

void AutomatiaIsolatedStartupServices::teardown() noexcept
{
    if (!impl)
    {
        return;
    }
    impl->pathRuntime.detach();
    impl->activationPlan = PreparedWorldActivationPlan{};
    impl->navigationGraph.clear();
    impl->navigationGraphReady = false;
    impl->pathMaps.grounded.clear();
    impl->pathMaps.flying.clear();
    impl->pathMapsReady = false;
    impl->gateGraphs.grounded.subzones.clear();
    impl->gateGraphs.grounded.gates.clear();
    impl->gateGraphs.grounded.edges.clear();
    impl->gateGraphs.flying.subzones.clear();
    impl->gateGraphs.flying.gates.clear();
    impl->gateGraphs.flying.edges.clear();
    impl->gateGraphsReady = false;
    impl->binding.reset();
}

bool AutomatiaIsolatedStartupServices::publishPlayerStatBinding(
    std::string& error)
{
    error.clear();
    if (!ready())
    {
        error = "isolated startup services are not ready for Player/Stat publication";
        return false;
    }
    return impl->binding.publishPlayerStatBinding(error);
}

bool AutomatiaIsolatedStartupServices::publishPathRuntime(
    const map_t& activeCandidate, std::string& error)
{
    error.clear();
    if (!ready())
    {
        error = "isolated startup services are not ready for path-runtime publication";
        return false;
    }
    if (&activeCandidate != &::map)
    {
        error = "candidate path runtime can be published only through the active global map";
        return false;
    }
    return impl->pathRuntime.publish(activeCandidate, error);
}

std::unique_ptr<CandidatePathRuntimeBinding>
AutomatiaIsolatedStartupServices::takePathRuntimeBinding()
{
    if (!ready() || impl->pathRuntime.published())
    {
        return nullptr;
    }
    std::unique_ptr<CandidatePathRuntimeBinding> binding(
        new (std::nothrow) CandidatePathRuntimeBinding(std::move(impl->pathRuntime)));
    return binding;
}

bool AutomatiaIsolatedStartupServices::pathRuntimePublished() const noexcept
{
    return impl && impl->pathRuntime.published();
}

bool AutomatiaIsolatedStartupServices::ready() const noexcept
{
    return impl && impl->binding && impl->activationPlan.tileIndexReady()
        && impl->navigationGraphReady
        && impl->pathMapsReady
        && impl->gateGraphsReady
        && impl->pathRuntime.ready()
        && impl->binding.map() && impl->binding.player() && impl->binding.stats();
}

const map_t* AutomatiaIsolatedStartupServices::map() const noexcept
{
    return ready() ? impl->binding.map() : nullptr;
}

const VerticalNavigationGraph* AutomatiaIsolatedStartupServices::navigationGraph() const noexcept
{
    return ready() ? &impl->navigationGraph : nullptr;
}

const CandidatePathMaps* AutomatiaIsolatedStartupServices::pathMaps() const noexcept
{
    return ready() ? &impl->pathMaps : nullptr;
}

const CandidateGateGraphs* AutomatiaIsolatedStartupServices::gateGraphs() const noexcept
{
    return ready() ? &impl->gateGraphs : nullptr;
}

const Player* AutomatiaIsolatedStartupServices::player() const noexcept
{
    return ready() ? impl->binding.player() : nullptr;
}

const Stat* AutomatiaIsolatedStartupServices::stats() const noexcept
{
    return ready() ? impl->binding.stats() : nullptr;
}

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
void AutomatiaIsolatedStartupServices::setFailurePointForTesting(
    const PreparedWorldActivationPlan::FailurePoint point) noexcept
{
    if (impl)
    {
        impl->activationPlan.setFailurePoint(point);
    }
}
#endif

bool activateCandidateRuntime(
    WorldState& state,
    AutomatiaDetachedWorld::CandidateRuntimeOwner& candidateOwner,
    WorldInstanceIdentity identity,
    const map_t& activeMap,
    std::string& error)
{
    error.clear();
    if (!identity.isValid() || !candidateOwner)
    {
        error = "candidate activation handoff requires an owned candidate and valid identity";
        return false;
    }
    if (!candidateOwner.validate(error))
    {
        if (error.empty()) error = "candidate activation handoff owner is invalid";
        return false;
    }
    const AutomatiaDetachedWorld::CandidateMap* const candidate =
        candidateOwner.get();
    const map_t* const candidateMap = candidateOwner.map();
    if (!candidate || !candidateMap || candidate->identity() != identity.key())
    {
        error = "candidate activation identity does not match the reconstructed map";
        return false;
    }

    const std::string candidateKey = identity.key();
    WorldInstanceIdentity displacedIdentity;
    std::string displacedKey;
    std::uint64_t candidateSimulationTick = 0;
    bool displacedInstanceRekeyed = false;
    if (const MapInstance* const conflict = state.find(candidateKey))
    {
        displacedIdentity = conflict->identity;
        candidateSimulationTick = conflict->simulationTick;
        bool foundTemporaryIdentity = false;
        for (std::uint32_t suffix = 0; suffix < 100000; ++suffix)
        {
            WorldInstanceIdentity temporary;
            if (!temporary.set(displacedIdentity.mapFile,
                    "automatia_restore_" + std::to_string(suffix)))
            {
                error = "unable to construct a temporary rollback identity";
                return false;
            }
            displacedKey = temporary.key();
            if (!state.find(displacedKey))
            {
                if (!state.rekeyInstanceForCandidateActivation(
                        candidateKey, temporary, error))
                {
                    return false;
                }
                displacedInstanceRekeyed = true;
                foundTemporaryIdentity = true;
                break;
            }
        }
        if (!foundTemporaryIdentity)
        {
            error = "unable to reserve a temporary identity for the previous world";
            return false;
        }
    }

    auto restoreDisplacedIdentity = [&]()
    {
        if (!displacedInstanceRekeyed) return true;
        std::string rollbackError;
        if (!state.rekeyInstanceForCandidateActivation(
                displacedKey, displacedIdentity, rollbackError))
        {
            if (!error.empty()) error += " | ";
            error += "previous world identity rollback failed: ";
            error += rollbackError;
            return false;
        }
        displacedInstanceRekeyed = false;
        return true;
    };

    if (!state.retainCandidate(candidateOwner))
    {
        error = "WorldState refused ownership of the reconstructed candidate";
        (void)restoreDisplacedIdentity();
        return false;
    }

    auto returnCandidateOwner = [&]()
    {
        if (!state.ownsCandidate(*candidateMap)) return false;
        std::string transferError;
        return state.takeCandidate(*candidateMap, candidateOwner, transferError);
    };
    auto failBeforeStorage = [&](const std::string& failure)
    {
        error = failure;
        if (!returnCandidateOwner())
        {
            error += " | retained candidate could not be returned to its handoff owner";
        }
        (void)restoreDisplacedIdentity();
        return false;
    };

    AutomatiaIsolatedStartupServices startupServices;
    if (!startupServices.initialize(state, *candidateMap, activeMap, error))
    {
        const std::string failure = error.empty()
            ? "candidate startup service initialization failed" : error;
        startupServices.teardown();
        return failBeforeStorage(failure);
    }
    std::unique_ptr<CandidatePathRuntimeBinding> pathRuntime =
        startupServices.takePathRuntimeBinding();
    startupServices.teardown();
    if (!pathRuntime)
    {
        return failBeforeStorage(
            "candidate startup did not produce a transferable path runtime");
    }

    WorldState::CandidateStorageBinding storageBinding;
    if (!state.stageCandidateStorageForActivation(
            *candidateMap, storageBinding, error))
    {
        const std::string failure = error.empty()
            ? "candidate map storage staging failed" : error;
        pathRuntime->detach();
        return failBeforeStorage(failure);
    }
    const map_t* const stableMap = storageBinding.map();
    if (!stableMap)
    {
        error = "candidate map storage staging produced no stable map";
        pathRuntime->detach();
        storageBinding.reset();
        (void)restoreDisplacedIdentity();
        return false;
    }

    bool registered = false;
    auto discardStagedCandidate = [&]()
    {
        if (registered)
        {
            (void)state.unregisterStagedCandidateInstance(*stableMap);
            registered = false;
        }
        storageBinding.reset();
        (void)state.releaseStagedCandidate(*stableMap);
    };
    if (!state.registerStagedCandidateInstance(
            *const_cast<map_t*>(stableMap), identity, error,
            candidateSimulationTick))
    {
        const std::string failure = error.empty()
            ? "candidate instance registration failed" : error;
        pathRuntime->detach();
        discardStagedCandidate();
        error = failure;
        (void)restoreDisplacedIdentity();
        return false;
    }
    registered = true;
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    if (consumeCandidateActivationFailurePoint(
            CandidateRuntimeActivationFailurePointForTesting::AfterCandidateRegistration))
    {
        const std::string failure =
            "injected test failure after candidate registration";
        std::string candidateValidationError;
        const bool candidateValid =
            storageBinding.validate(candidateValidationError);
        candidateActivationFailureEvidence = {
            true,
            CandidateRuntimeActivationFailurePointForTesting::AfterCandidateRegistration,
            candidateValid,
            state.ownsStagedCandidate(*stableMap),
            state.find(candidateKey) != nullptr,
            false,
            candidateValidationError};
        if (pathRuntime) pathRuntime->detach();
        discardStagedCandidate();
        error = failure;
        (void)restoreDisplacedIdentity();
        return false;
    }
#endif
    if (!state.stageCandidatePathRuntime(
            *stableMap, pathRuntime, error))
    {
        const std::string failure = error.empty()
            ? "candidate path runtime staging failed" : error;
        if (pathRuntime) pathRuntime->detach();
        discardStagedCandidate();
        error = failure;
        (void)restoreDisplacedIdentity();
        return false;
    }
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    if (consumeCandidateActivationFailurePoint(
            CandidateRuntimeActivationFailurePointForTesting::AfterPathRuntimeStaging))
    {
        const std::string failure =
            "injected test failure after candidate path runtime staging";
        std::string candidateValidationError;
        const bool candidateValid =
            storageBinding.validate(candidateValidationError);
        candidateActivationFailureEvidence = {
            true,
            CandidateRuntimeActivationFailurePointForTesting::AfterPathRuntimeStaging,
            candidateValid,
            state.ownsStagedCandidate(*stableMap),
            state.find(candidateKey) != nullptr,
            true,
            candidateValidationError};
        if (pathRuntime) pathRuntime->detach();
        discardStagedCandidate();
        error = failure;
        (void)restoreDisplacedIdentity();
        return false;
    }
#endif
    if (!state.activate(candidateKey))
    {
        const std::string failure =
            "WorldState rejected the candidate activation transaction";
        discardStagedCandidate();
        error = failure;
        (void)restoreDisplacedIdentity();
        return false;
    }

    error.clear();
    return true;
}
