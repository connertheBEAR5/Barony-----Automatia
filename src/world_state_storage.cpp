#include "world_state_storage.hpp"
#include "world_state.hpp"
#include "entity.hpp"
#include "automatia_entity_deletion_diagnostics.hpp"

#include <cassert>
#include <cstdlib>

namespace
{
bool listContainsEntityPointer(const list_t* entities, const Entity* entity)
{
    if (!entities || !entity)
    {
        return false;
    }
    for (const node_t* node = entities->first; node; node = node->next)
    {
        if (node->element == entity)
        {
            return true;
        }
    }
    return false;
}
}

namespace AutomatiaWorldStateStorage
{
bool PreparedMapActivationPublication::prepare(
	Registry& loadedMaps,
	const map_t* activeMap,
	const map_t* detachedMap,
	const std::string& activeIdentity,
	const std::string& detachedIdentity,
	std::string& error)
{
	error.clear();
	readyToCommit = false;
	registry = nullptr;
	activeMapKey = nullptr;
	detachedMapKey = nullptr;
	if (!activeMap || !detachedMap || activeMap == detachedMap
		|| activeIdentity.empty() || detachedIdentity.empty()
		|| activeIdentity == detachedIdentity)
	{
		error = "active/detached map publication identities are invalid";
		return false;
	}
	auto activeEntry = loadedMaps.find(activeMap);
	auto detachedEntry = loadedMaps.find(detachedMap);
	if (activeEntry == loadedMaps.end() || detachedEntry == loadedMaps.end()
		|| activeEntry == detachedEntry
		|| activeEntry->second != activeIdentity
		|| detachedEntry->second != detachedIdentity)
	{
		error = "loaded-map registry does not match the prepared identities";
		return false;
	}
	try
	{
		// Allocate all replacement strings before retaining pointers into the
		// registry. commit() only uses std::string::swap with the same allocator.
		std::string newActiveMapIdentity = detachedIdentity;
		std::string newDetachedMapIdentity = activeIdentity;
		std::string newWorldActiveIdentity = detachedIdentity;
		replacementActiveMapIdentity.swap(newActiveMapIdentity);
		replacementDetachedMapIdentity.swap(newDetachedMapIdentity);
		replacementWorldActiveIdentity.swap(newWorldActiveIdentity);
	}
	catch (...)
	{
		error = "unable to prepare map-registry publication strings";
		return false;
	}
	registry = &loadedMaps;
	activeMapKey = activeMap;
	detachedMapKey = detachedMap;
	readyToCommit = true;
	return true;
}

bool PreparedMapRegistryNodeTransfer::prepare(
	Registry& registry,
	const map_t* source,
	const map_t* target,
	const std::string& expectedSourceIdentity,
	std::string& error)
{
	error.clear();
	readyToCommit = false;
	this->registry = nullptr;
	sourceKey = nullptr;
	targetKey = nullptr;
	this->expectedSourceIdentity.clear();
	if (!source || !target || source == target
		|| expectedSourceIdentity.empty())
	{
		error = "loaded-map node transfer keys or source identity are invalid";
		return false;
	}
	auto sourceEntry = registry.find(source);
	if (sourceEntry == registry.end()
		|| sourceEntry->second != expectedSourceIdentity
		|| registry.find(target) != registry.end())
	{
		error = "loaded-map node transfer source or target does not match the prepared registry";
		return false;
	}
	try
	{
		std::string preparedSourceIdentity = expectedSourceIdentity;
		// The transfer removes and reinserts one existing node, so the final
		// registry size is unchanged. Reserve that capacity now, while failure is
		// still recoverable. Rehash preserves references and pointers to elements,
		// which PreparedMapActivationPublication uses for its mapped strings.
		registry.reserve(registry.size());
		// Re-find after reserve because it may have rehashed and invalidated iterators.
		sourceEntry = registry.find(source);
		if (sourceEntry == registry.end()
			|| sourceEntry->second != expectedSourceIdentity
			|| registry.find(target) != registry.end())
		{
			error = "loaded-map registry changed while preparing its node transfer";
			return false;
		}
		this->expectedSourceIdentity.swap(preparedSourceIdentity);
	}
	catch (...)
	{
		error = "unable to retain source identity or reserve loaded-map registry capacity";
		return false;
	}
	this->registry = &registry;
	sourceKey = source;
	targetKey = target;
	readyToCommit = true;
	return true;
}

bool PreparedMapRegistryNodeTransfer::readyForCommit() const noexcept
{
	if (!readyToCommit || !registry || !sourceKey || !targetKey
		|| expectedSourceIdentity.empty())
	{
		return false;
	}
	const auto sourceEntry = registry->find(sourceKey);
	return sourceEntry != registry->end()
		&& sourceEntry->second == expectedSourceIdentity
		&& registry->find(targetKey) == registry->end();
}

void PreparedMapRegistryNodeTransfer::commit() noexcept
{
	assert(readyToCommit && registry && sourceKey && targetKey);
	if (!readyToCommit || !registry || !sourceKey || !targetKey)
	{
		return;
	}
	auto sourceEntry = registry->find(sourceKey);
	auto targetEntry = registry->find(targetKey);
	assert(sourceEntry != registry->end());
	assert(targetEntry == registry->end());
	if (sourceEntry == registry->end() || targetEntry != registry->end())
	{
		return;
	}
	// The world-state transaction is single-threaded and performs no further
	// structural loadedMaps mutation between prepare() and this point. The
	// existing node uses the same allocator, final size is unchanged, reserve()
	// pre-established bucket capacity, and pointer hash/equality are non-throwing.
	auto node = registry->extract(sourceEntry);
	assert(!node.empty());
	if (node.empty())
	{
		return;
	}
	node.key() = targetKey;
	auto inserted = registry->insert(std::move(node));
	assert(inserted.inserted);
	if (!inserted.inserted)
	{
		// Preserve the original registry entry if an invariant is violated. This
		// recovery is not an activation rollback and must never be the normal path.
		auto rejectedNode = std::move(inserted.node);
		rejectedNode.key() = sourceKey;
		const auto restored = registry->insert(std::move(rejectedNode));
		assert(restored.inserted);
	}
	readyToCommit = false;
	registry = nullptr;
	sourceKey = nullptr;
	targetKey = nullptr;
	expectedSourceIdentity.clear();
}

bool PreparedMapActivationPublication::readyForCommit(
	const std::string& activeIdentity) const noexcept
{
	if (!readyToCommit || !registry || !activeMapKey || !detachedMapKey
		|| activeMapKey == detachedMapKey
		|| replacementActiveMapIdentity.empty()
		|| replacementDetachedMapIdentity.empty()
		|| replacementWorldActiveIdentity != replacementActiveMapIdentity
		|| activeIdentity != replacementDetachedMapIdentity)
	{
		return false;
	}
	const auto activeEntry = registry->find(activeMapKey);
	const auto detachedEntry = registry->find(detachedMapKey);
	return activeEntry != registry->end()
		&& detachedEntry != registry->end()
		&& activeEntry != detachedEntry
		&& activeEntry->second == replacementDetachedMapIdentity
		&& detachedEntry->second == replacementActiveMapIdentity;
}

void PreparedMapActivationPublication::commit(
	std::string& activeIdentity) noexcept
{
	if (!readyForCommit(activeIdentity))
	{
		assert(false && "map publication token became stale before commit");
		return;
	}
	// Re-find by map key so the token never dereferences a registry value whose
	// entry may have been erased or rehashed since preparation.
	auto activeEntry = registry->find(activeMapKey);
	auto detachedEntry = registry->find(detachedMapKey);
	if (activeEntry == registry->end() || detachedEntry == registry->end()
		|| activeEntry == detachedEntry)
	{
		assert(false && "prepared map publication entries disappeared at commit");
		return;
	}
	activeEntry->second.swap(replacementActiveMapIdentity);
	detachedEntry->second.swap(replacementDetachedMapIdentity);
	activeIdentity.swap(replacementWorldActiveIdentity);
	registry = nullptr;
	activeMapKey = nullptr;
	detachedMapKey = nullptr;
	readyToCommit = false;
}

Entity* playerEntityForActivation(const MapInstance& destination, int playerIndex)
{
    const auto entry = destination.playerEntities.find(playerIndex);
    return entry == destination.playerEntities.end() ? nullptr : entry->second;
}

void bindPlayerEntityForActivation(
    Entity*& activePlayerEntity,
    const MapInstance& destination,
    int playerIndex)
{
    activePlayerEntity = playerEntityForActivation(destination, playerIndex);
}

bool ownsEntityPointer(const MapInstance& instance, const Entity* entity)
{
    // Compare pointer values only. A registry entry may be stale, so never
    // dereference it while proving that an owning list still contains it.
    return listContainsEntityPointer(instance.entities, entity)
        || listContainsEntityPointer(instance.creatures, entity);
}

void freeMapExclusionStorage(map_t& storage) noexcept
{
    std::free(storage.trapexcludelocations);
    storage.trapexcludelocations = nullptr;
    std::free(storage.monsterexcludelocations);
    storage.monsterexcludelocations = nullptr;
    std::free(storage.lootexcludelocations);
    storage.lootexcludelocations = nullptr;
}

void destroyOwnedMapStorage(map_t* storage)
{
    if (!storage)
    {
        return;
    }

    const bool previousLoading = loading;
    AutomatiaDeletionDiagnostics::PhaseGuard deletionPhase(
        AutomatiaDeletionDiagnostics::Phase::WorldStateClear);
    AutomatiaDeletionDiagnostics::setOperation(
        AutomatiaDeletionDiagnostics::Operation::DetachedStorageTeardown);
    loading = true;
    if (storage->entities)
    {
        AutomatiaDeletionDiagnostics::OwnerGuard ownerGuard(
            AutomatiaDeletionDiagnostics::Owner::MapEntities);
        list_FreeAll(storage->entities);
        std::free(storage->entities);
        storage->entities = nullptr;
    }
    if (storage->creatures)
    {
        AutomatiaDeletionDiagnostics::OwnerGuard ownerGuard(
            AutomatiaDeletionDiagnostics::Owner::MapCreatures);
        list_FreeAll(storage->creatures);
        delete storage->creatures;
        storage->creatures = nullptr;
    }
    if (storage->worldUI)
    {
        AutomatiaDeletionDiagnostics::OwnerGuard ownerGuard(
            AutomatiaDeletionDiagnostics::Owner::MapWorldUI);
        list_FreeAll(storage->worldUI);
        delete storage->worldUI;
        storage->worldUI = nullptr;
    }
    const std::size_t pendingDeletionCount =
        static_cast<std::size_t>(list_Size(&entitiesdeleted));
    list_FreeAll(&entitiesdeleted);
    AutomatiaDeletionDiagnostics::recordDrained(
        pendingDeletionCount,
        AutomatiaDeletionDiagnostics::Operation::DetachedStorageTeardown,
        pendingDeletionCount,
        static_cast<std::size_t>(list_Size(&entitiesdeleted)));
    loading = previousLoading;

    freeMapExclusionStorage(*storage);
    std::free(storage->tiles);
    storage->tiles = nullptr;
    delete storage;
}
}
