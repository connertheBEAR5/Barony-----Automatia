#pragma once

#include "main.hpp"

#include <string>
#include <unordered_map>

class Entity;
struct MapInstance;

namespace AutomatiaWorldStateStorage
{
// Performs the allocation and consistency checks for an active/detached map
// registry exchange before WorldState::activate mutates the legacy map. The
// prepared receipt re-finds and validates both registry identities and the
// active identity at precommit. Commit then re-finds the entries and swaps
// existing strings without allocation.
class PreparedMapActivationPublication
{
public:
	using Registry = std::unordered_map<const map_t*, std::string>;

	bool prepare(
		Registry& loadedMaps,
		const map_t* activeMap,
		const map_t* detachedMap,
		const std::string& activeIdentity,
		const std::string& detachedIdentity,
		std::string& error);
	bool readyForCommit(const std::string& activeIdentity) const noexcept;
	void commit(std::string& activeIdentity) noexcept;
	bool ready() const noexcept { return readyToCommit; }

private:
	Registry* registry = nullptr;
	const map_t* activeMapKey = nullptr;
	const map_t* detachedMapKey = nullptr;
	std::string replacementActiveMapIdentity;
	std::string replacementDetachedMapIdentity;
	std::string replacementWorldActiveIdentity;
	bool readyToCommit = false;
};

// Preflights the loadedMaps node transfer used when entering or leaving a
// staged candidate. Preparation validates the source/target keys and reserves
// enough buckets for the same final registry size. Between prepare() and
// commit(), callers may update mapped identity strings but must not structurally
// mutate this registry. commit() then transfers the existing node without
// allocating or changing the number of registry entries.
class PreparedMapRegistryNodeTransfer
{
public:
	using Registry = std::unordered_map<const map_t*, std::string>;

	bool prepare(Registry& registry, const map_t* source, const map_t* target,
		const std::string& expectedSourceIdentity, std::string& error);
	bool ready() const noexcept { return readyToCommit; }
	// Revalidates the captured source identity and absent return key without
	// allocation. Call before the staged map payload begins changing.
	bool readyForCommit() const noexcept;
	void commit() noexcept;

private:
	Registry* registry = nullptr;
	const map_t* sourceKey = nullptr;
	const map_t* targetKey = nullptr;
	std::string expectedSourceIdentity;
	bool readyToCommit = false;
};

// Releases the malloc/calloc-owned map exclusion bitmaps and clears their
// fields so repeated teardown remains safe.
void freeMapExclusionStorage(map_t& storage) noexcept;
void destroyOwnedMapStorage(map_t* storage);
// Exchanges every map-owned payload, including the UID registry paired with
// the entity list. Caller must preserve the lifetime of all pointed-to lists.
void exchangeMapState(map_t& first, map_t& second) noexcept;
// Implemented only by the production-linked test engine compiled with its
// test seam. Never called or linked from normal game builds.
void swapLoadedMapStateForTesting(map_t& first, map_t& second);
Entity* playerEntityForActivation(const MapInstance& destination, int playerIndex);
void bindPlayerEntityForActivation(
    Entity*& activePlayerEntity,
    const MapInstance& destination,
    int playerIndex);
bool ownsEntityPointer(const MapInstance& instance, const Entity* entity);
}
