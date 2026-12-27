#include "main.hpp"
#include "entity.hpp"
#include "player.hpp"
#include "stat.hpp"
#include "prng.hpp"
#include "automatia_entity_deletion_diagnostics.hpp"
#include "automatia_runtime_graph.hpp"
#include "automatia_detached_world.hpp"
#include "automatia_world_activation.hpp"
#include "automatia_evidence.hpp"
#include "magic/magic.hpp"
#include "game.hpp"
#include "items.hpp"
#include "world_state_storage.hpp"
#include "world_state.hpp"

#include <cstdint>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iterator>
#include <limits>
#include <new>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#if !defined(AUTOMATIA_FULL_PRODUCTION_TEST_ENGINE)
list_t entitiesdeleted{};
map_t map{};
Player* players[MAXPLAYERS]{};
view_t cameras[MAXPLAYERS]{};
bool client_disconnected[MAXPLAYERS]{};
int multiplayer = SINGLE;
bool loading = true;
int clientnum = 0;
bool intro = true;
bool splitscreen = false;
Uint32 entity_uids = 1;
Uint32 itemuids = 1;
UDPpacket* net_packet = nullptr;
UDPsocket net_sock = nullptr;
IPaddress* net_clients = nullptr;
#endif

namespace
{
std::vector<std::string> capturedPrintlogRecords;
bool printlogRecordTruncated = false;
}

void captureTestLog(const char* format, ...)
{
    // Mirror src/main.cpp::printlog's fixed 1023-byte vsnprintf capacity at
    // the production report call boundary. The test observes each logger call.
    char newstr[1024]{};
    va_list args;
    va_start(args, format);
    const int result = std::vsnprintf(newstr, 1023, format, args);
    va_end(args);
    if (result < 0 || result >= 1023)
    {
        printlogRecordTruncated = true;
    }
    const std::size_t length = std::strlen(newstr);
    if (length + 1 < sizeof(newstr))
    {
        newstr[length] = '\n';
        newstr[length + 1] = '\0';
    }
    capturedPrintlogRecords.emplace_back(newstr);
}

static void emptyDeconstructor(void*) {}

static void entityDeconstructor(void* data)
{
    delete static_cast<Entity*>(data);
}

static void itemDeconstructor(void* data)
{
    if (data)
    {
        static_cast<Item*>(data)->~Item();
        std::free(data);
    }
}

#if !defined(AUTOMATIA_FULL_PRODUCTION_TEST_ENGINE)
int sendPacketSafe(UDPsocket, int, UDPpacket*, int)
{
    return 0;
}
#endif

#if !defined(AUTOMATIA_FULL_PRODUCTION_TEST_ENGINE)
void Entity::addToCreatureList(list_t*) {}
void Player::Ghost_t::reset() {}
Stat* Entity::getStats() const
{
	return hasDetachedCandidateStatsBinding()
		? getDetachedCandidateStats() : nullptr;
}
Entity* newEntity(int, Uint32, list_t*, list_t*) { return nullptr; }
void statDeconstructor(void*) {}
const char* Language::get(const int) { return ""; }
time_t getTime() { return 0; }

char* stringCopy(char* destination, const char* source,
    const std::size_t destinationSize, const std::size_t sourceSize)
{
    if (!destination || !source || destinationSize == 0)
    {
        return destination;
    }
    const std::size_t copied = std::min(sourceSize, destinationSize - 1);
    std::memcpy(destination, source, copied);
    destination[copied] = '\0';
    return destination;
}
#endif

namespace
{
int failures = 0;

void expect(const bool condition, const char* expression, const int line)
{
    if (!condition)
    {
        std::cerr << "FAILED at line " << line << ": " << expression << '\n';
        ++failures;
    }
}

#define EXPECT(expression) expect((expression), #expression, __LINE__)

void testPlayerStatResolutionContract()
{
	Stat activeStats(731, Stat::InitializationMode::DetachedCandidate);
	Stat candidateStats(731, Stat::InitializationMode::DetachedCandidate);
	Stat* activeSlots[MAXPLAYERS]{};
	activeSlots[0] = &activeStats;
	EXPECT(AutomatiaEntityStats::resolvePlayerStats(nullptr, false, 0,
		activeSlots, MAXPLAYERS) == &activeStats);
	EXPECT(AutomatiaEntityStats::resolvePlayerStats(&candidateStats, true, 0,
		activeSlots, MAXPLAYERS) == &candidateStats);
	EXPECT(AutomatiaEntityStats::resolvePlayerStats(nullptr, true, 0,
		activeSlots, MAXPLAYERS) == nullptr);
	EXPECT(AutomatiaEntityStats::resolvePlayerStats(nullptr, false, -1,
		activeSlots, MAXPLAYERS) == nullptr);
	EXPECT(AutomatiaEntityStats::resolvePlayerStats(nullptr, false, MAXPLAYERS,
		activeSlots, MAXPLAYERS) == nullptr);
}

void resetFixture();

void testSharedSentinelRegistryOwnership()
{
	resetFixture();
	list_t mapEntities{};
	map.entities = &mapEntities;
	entity_uids = 42;

	Entity* first = new Entity(731, 1, &mapEntities, nullptr);
	Entity* second = new Entity(732, 1, &mapEntities, nullptr);
	node_t* const firstNode = first->mynode;
	node_t* const secondNode = second->mynode;
	first->setUID(static_cast<Uint32>(-3));
	second->setUID(static_cast<Uint32>(-3));

	const auto shared = map.entities_map.find(-3);
	EXPECT(shared != map.entities_map.end());
	EXPECT(shared != map.entities_map.end() && shared->second == firstNode);
	EXPECT(mapEntities.size == 2);

	list_RemoveNode(secondNode);
	const auto afterDuplicateRemoval = map.entities_map.find(-3);
	EXPECT(afterDuplicateRemoval != map.entities_map.end());
	EXPECT(afterDuplicateRemoval != map.entities_map.end()
		&& afterDuplicateRemoval->second == firstNode);
	EXPECT(mapEntities.size == 1);

	list_RemoveNode(firstNode);
	EXPECT(map.entities_map.find(-3) == map.entities_map.end());
	EXPECT(mapEntities.size == 0);
	map.entities = nullptr;
	resetFixture();
}

void resetCapturedPrintlog()
{
    capturedPrintlogRecords.clear();
    printlogRecordTruncated = false;
}

AutomatiaEvidence::Snapshot makeRuntimeGraphEvidenceSnapshot(
    const list_t& entities, const list_t& inventory)
{
    AutomatiaEvidence::Snapshot snapshot;
    snapshot.map = "runtime-graph-map.lmp";
    snapshot.mapInstance = "runtime-graph-map.lmp#runtime-graph-fixture";
    snapshot.player.playableFloor = DEFAULT_PLAYABLE_FLOOR;
    snapshot.player.authoredMapLayer = 0;
    snapshot.mapFeatures.push_back("authored_stack=0");

    std::unordered_map<Uint32, Sint32> persistentIds;
    for (node_t* node = entities.first; node; node = node->next)
    {
        const Entity* entity = static_cast<const Entity*>(node->element);
        if (entity)
        {
            persistentIds[entity->getUID()] = entity->persistentID;
        }
    }
    for (node_t* node = entities.first; node; node = node->next)
    {
        const Entity* entity = static_cast<const Entity*>(node->element);
        if (!entity)
        {
            continue;
        }
        AutomatiaEvidence::EntityState state;
        state.uid = entity->getUID();
        state.persistentId = entity->persistentID;
        state.kind = "sprite:" + std::to_string(entity->sprite);
        state.sprite = entity->sprite;
        state.playableFloor = entity->playableFloor;
        state.authoredMapLayer = entity->structuralMapLayer();
        state.ticks = entity->ticks;
        state.x = entity->x;
        state.y = entity->y;
        state.z = entity->z;
        state.yaw = entity->yaw;
        state.pitch = entity->pitch;
        state.roll = entity->roll;
        state.velocityX = entity->vel_x;
        state.velocityY = entity->vel_y;
        state.velocityZ = entity->vel_z;
        state.parentUid = entity->parent;
        const auto parent = persistentIds.find(entity->parent);
        state.parentPersistentId = parent == persistentIds.end() ? 0 : parent->second;
        state.skills.assign(entity->skill, entity->skill + NUMENTITYSKILLS);
        state.floatingSkills.assign(entity->fskill,
            entity->fskill + NUMENTITYFSKILLS);
        for (const bool flag : entity->flags)
        {
            state.flags.push_back(flag ? 1 : 0);
        }
        if (entity->string)
        {
            state.text = std::string(entity->string).substr(0, 256);
            state.textOriginalSize = std::strlen(entity->string);
            state.textCaptureTruncated = state.textOriginalSize > 256;
        }
        snapshot.entities.push_back(std::move(state));
        const std::string identity = entity->persistentID != 0
            ? "persistent:" + std::to_string(entity->persistentID)
            : "runtime:" + std::to_string(entity->getUID());
        snapshot.playableZFeatures.push_back(identity + ":floor="
            + std::to_string(entity->playableFloor) + ":layer="
            + std::to_string(entity->structuralMapLayer()));
    }
    for (node_t* node = inventory.first; node; node = node->next)
    {
        const Item* item = static_cast<const Item*>(node->element);
        if (!item)
        {
            continue;
        }
        AutomatiaEvidence::InventoryState state;
        state.type = static_cast<std::int32_t>(item->type);
        state.status = static_cast<std::int32_t>(item->status);
        state.beatitude = item->beatitude;
        state.count = item->count;
        state.appearance = item->appearance;
        state.uid = item->uid;
        state.x = item->x;
        state.y = item->y;
        state.identified = item->identified;
        state.ownerUid = item->ownerUid;
        state.interactNpcUid = item->interactNPCUid;
        state.forcedPickup = item->forcedPickupByPlayer;
        state.droppable = item->isDroppable;
        state.soldToShop = item->playerSoldItemToShop;
        state.hiddenFromShop = item->itemHiddenFromShop;
        state.notifyIcon = item->notifyIcon;
        state.spellNotifyIcon = item->spellNotifyIcon;
        state.tradingSkillRequirement = item->itemRequireTradingSkillInShop;
        state.specialShopConsumable = item->itemSpecialShopConsumable;
        snapshot.player.inventory.push_back(std::move(state));
    }
    return snapshot;
}

AutomatiaEvidence::Snapshot makeRuntimeGraphPlayerSnapshot(
    const list_t& entities, const list_t& inventory, const Entity& playerEntity)
{
    AutomatiaEvidence::Snapshot snapshot =
        makeRuntimeGraphEvidenceSnapshot(entities, inventory);
    auto& player = snapshot.player;
    player.slot = 0;
    player.entityUid = playerEntity.getUID();
    player.x = playerEntity.x;
    player.y = playerEntity.y;
    player.z = playerEntity.z;
    player.yaw = playerEntity.yaw;
    player.pitch = playerEntity.pitch;
    player.roll = playerEntity.roll;
    player.velocityX = playerEntity.vel_x;
    player.velocityY = playerEntity.vel_y;
    player.velocityZ = playerEntity.vel_z;
    player.hp = 17;
    player.mp = 9;
    player.strength = 8;
    player.dexterity = 7;
    player.constitution = 6;
    player.intelligence = 5;
    player.perception = 4;
    player.charisma = 3;
    player.selectedHotbar = 0;
    player.normalHotbarSelectedSlot = 0;
    player.magicHotbarSelectedSlot = 0;
    player.compendiumProgress.complete = true;
    player.spellMechanics.complete = true;
    player.spellMechanics.sustainedSpellMpUsed = {4, 5, 6};
    player.spellMechanics.baseSpellMpUsed = {7, 8, 9};
    player.spellMechanics.sustainedSpellIdCounters = {{SPELL_LIGHT, 32.5}};
    player.spellMechanics.baseSpellLevelUpProcs = {{SPELL_LIGHT, 2}};
    player.spellMechanics.escalatingSpellRngRolls = {{SPELL_LIGHT, 3}};
    player.effects.assign(NUMEFFECTS, 0);
    player.effectTimers.assign(NUMEFFECTS, 0);
    auto& runtimeStat = player.runtimeStat;
    runtimeStat.complete = true;
    runtimeStat.name = "fixture-player";
    runtimeStat.maxHp = 17;
    runtimeStat.maxMp = 9;
    runtimeStat.level = 1;
    runtimeStat.miscFlags.assign(32, 0);
    runtimeStat.levelStatBonuses.assign(6, 0);
    runtimeStat.levelStatTimers.assign(12, 0);
    runtimeStat.proficiencies.assign(16, 0);
    runtimeStat.effectAccretionTimes.assign(160, 0);
    player.normalHotbarItemUids.assign(NUM_HOTBAR_SLOTS, 0);
    player.normalHotbarItemUids[0] = 205;
    player.normalHotbarItemUids[1] = 206;
    player.magicHotbarItemUids.assign(NUM_HOTBAR_SLOTS, 0);
    player.alternateHotbarItemUids.assign(
        NUM_HOTBAR_ALTERNATES,
        std::vector<std::uint32_t>(NUM_HOTBAR_SLOTS, 0));
    AutomatiaEvidence::InventoryState equipped;
    equipped.uid = 206;
    equipped.type = IRON_HELM;
    equipped.status = EXCELLENT;
    equipped.beatitude = -1;
    equipped.count = 1;
    equipped.appearance = 0x87654321;
    equipped.identified = true;
    player.equipment.push_back(equipped);
    player.equipmentSlots.push_back("helmet");
    for (const char* name : { "local", "net", "map", "map_server", "map_sequence" })
    {
        AutomatiaEvidence::RngState rng;
        rng.name = name;
        rng.seeded = true;
        rng.seedSize = 16;
        rng.bytesRead = 48;
        snapshot.rng.push_back(rng);
    }
    return snapshot;
}

void resetFixture()
{
    loading = true;
    multiplayer = SINGLE;
    for (int index = 0; index < MAXPLAYERS; ++index)
    {
        players[index] = nullptr;
        client_disconnected[index] = false;
    }
    map.entities = nullptr;
    map.creatures = nullptr;
    map.worldUI = nullptr;
    map.entities_map.clear();
    list_FreeAll(&entitiesdeleted);
}

bool testProductionEntityDestructorAndQueueDrain()
{
    resetFixture();
    list_t mapEntities{};
    map.entities = &mapEntities;
    AutomatiaDeletionDiagnostics::setPhase(
        AutomatiaDeletionDiagnostics::Phase::CapsuleBootstrap);
    AutomatiaDeletionDiagnostics::setOperation(
        AutomatiaDeletionDiagnostics::Operation::CapsuleBootstrap);
    AutomatiaDeletionDiagnostics::setMapIdentity("test-bootstrap-map");

    node_t* baseline = list_AddNodeLast(&entitiesdeleted);
    baseline->element = reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x1234));
    baseline->deconstructor = &emptyDeconstructor;

    entity_uids = 42;
    Entity* entity = new Entity(731, 1, &mapEntities, nullptr);
    entity->persistentID = 9001;
    entity->x = 12.5;
    entity->y = 23.5;
    entity->z = -1.0;
    node_t* entityNode = entity->mynode;
    entityNode->deconstructor = &entityDeconstructor;

    list_RemoveNode(entityNode);
    EXPECT(mapEntities.size == 0);
    EXPECT(entitiesdeleted.size == 2);
    EXPECT(entitiesdeleted.first == baseline);
    EXPECT(entitiesdeleted.last->element == entity); // pointer identity only; never dereference

    const auto diagnostic = AutomatiaDeletionDiagnostics::snapshot();
    EXPECT(diagnostic.totalQueued == 1);
    EXPECT(diagnostic.queuedByPhase[static_cast<std::size_t>(
        AutomatiaDeletionDiagnostics::Phase::CapsuleBootstrap)] == 1);
    EXPECT(diagnostic.queuedByPhaseAndOwner[
        static_cast<std::size_t>(AutomatiaDeletionDiagnostics::Phase::CapsuleBootstrap)]
        [static_cast<std::size_t>(AutomatiaDeletionDiagnostics::Owner::MapEntities)] == 1);
    EXPECT(diagnostic.sampleCount == 1);
    EXPECT(diagnostic.samples[0].uid == 42);
    EXPECT(diagnostic.samples[0].sprite == 731);
    EXPECT(diagnostic.samples[0].persistentId == 9001);
    EXPECT(diagnostic.samples[0].queuedBefore == 1);
    EXPECT(diagnostic.samples[0].queuedAfter == 2);
    EXPECT(!diagnostic.samples[0].becameNonempty);
    EXPECT(diagnostic.samples[0].operation
        == AutomatiaDeletionDiagnostics::Operation::CapsuleBootstrap);
    EXPECT(std::string(diagnostic.samples[0].mapIdentity.data())
        == "test-bootstrap-map");
    EXPECT(diagnostic.samples[0].loading);

    const std::size_t queueBeforeDrain = entitiesdeleted.size;
    list_FreeAll(&entitiesdeleted);
    AutomatiaDeletionDiagnostics::recordDrained(
        queueBeforeDrain,
        AutomatiaDeletionDiagnostics::Operation::CapsuleBootstrap,
        queueBeforeDrain,
        entitiesdeleted.size);
    EXPECT(entitiesdeleted.size == 0);
    EXPECT(entitiesdeleted.first == nullptr);
    EXPECT(entitiesdeleted.last == nullptr);
    EXPECT(AutomatiaDeletionDiagnostics::snapshot().totalDrained == 2);

    entity_uids = 43;
    Entity* firstQueuedEntity = new Entity(732, 1, &mapEntities, nullptr);
    firstQueuedEntity->persistentID = 9002;
    node_t* firstQueuedNode = firstQueuedEntity->mynode;
    firstQueuedNode->deconstructor = &entityDeconstructor;
    list_RemoveNode(firstQueuedNode);
    const auto transitionDiagnostic = AutomatiaDeletionDiagnostics::snapshot();
    EXPECT(entitiesdeleted.size == 1);
    EXPECT(transitionDiagnostic.emptyToNonemptyTransitions == 1);
    EXPECT(transitionDiagnostic.hasFirstTransition);
    EXPECT(transitionDiagnostic.firstTransition.uid == 43);
    EXPECT(transitionDiagnostic.firstTransition.queuedBefore == 0);
    EXPECT(transitionDiagnostic.firstTransition.queuedAfter == 1);
    EXPECT(transitionDiagnostic.firstTransition.becameNonempty);
    list_FreeAll(&entitiesdeleted);
    map.entities = nullptr;
    return true;
}

bool testProductionPlayerActivationBindingAndOwnership()
{
    resetFixture();
    list_t savedRoomEntities{};
    list_t foregroundEntities{};
    MapInstance savedRoom;
    savedRoom.entities = &savedRoomEntities;
    MapInstance foreground;
    foreground.entities = &foregroundEntities;

    Entity* savedPlayerEntity = new Entity(731, 1, &savedRoomEntities, nullptr);
    savedPlayerEntity->mynode->deconstructor = &entityDeconstructor;
    savedRoom.playerEntities.emplace(0, savedPlayerEntity);

    // WorldState::activate uses this production lookup when it swaps the
    // active map. A map with no player entry intentionally rebinds to null.
    Entity* activePlayerEntity = savedPlayerEntity;
    AutomatiaWorldStateStorage::bindPlayerEntityForActivation(
        activePlayerEntity, foreground, 0);
    EXPECT(activePlayerEntity == nullptr);
    EXPECT(AutomatiaWorldStateStorage::ownsEntityPointer(
        savedRoom, savedPlayerEntity));
    EXPECT(!AutomatiaWorldStateStorage::ownsEntityPointer(
        foreground, savedPlayerEntity));

    // Reactivating the saved instance resolves the exact entity registered
    // there, and the production ownership scan confirms a live list node by
    // pointer equality only, without dereferencing a possibly stale pointer.
    AutomatiaWorldStateStorage::bindPlayerEntityForActivation(
        activePlayerEntity, savedRoom, 0);
    EXPECT(activePlayerEntity == savedPlayerEntity);
    EXPECT(AutomatiaWorldStateStorage::ownsEntityPointer(
        savedRoom, activePlayerEntity));

    savedRoom.playerEntities.erase(0);
    AutomatiaWorldStateStorage::bindPlayerEntityForActivation(
        activePlayerEntity, savedRoom, 0);
    EXPECT(activePlayerEntity == nullptr);
    const Entity* unowned = reinterpret_cast<const Entity*>(
        static_cast<std::uintptr_t>(0x1234));
    savedRoom.playerEntities.emplace(0, const_cast<Entity*>(unowned));
    EXPECT(!AutomatiaWorldStateStorage::ownsEntityPointer(savedRoom, unowned));
    EXPECT(!AutomatiaWorldStateStorage::ownsEntityPointer(savedRoom, nullptr));

    list_RemoveNode(savedPlayerEntity->mynode);
    list_FreeAll(&entitiesdeleted);
    savedRoom.playerEntities.clear();
    return true;
}

bool testUnlinkedInitializationEntitiesDoNotCreateTombstones()
{
    resetFixture();
    const auto before = AutomatiaDeletionDiagnostics::snapshot();
    AutomatiaDeletionDiagnostics::setPhase(
        AutomatiaDeletionDiagnostics::Phase::Unclassified);
    AutomatiaDeletionDiagnostics::setOperation(
        AutomatiaDeletionDiagnostics::Operation::ProcessInitialization);

    {
        std::vector<Entity> initializationValues;
        for (std::size_t index = 0; index < 3554; ++index)
        {
            // Match Compendium_t::readModelLimbsFromFile's value construction.
            initializationValues.push_back(Entity(-1, 0, nullptr, nullptr));
        }
    }

    const auto after = AutomatiaDeletionDiagnostics::snapshot();
    EXPECT(entitiesdeleted.size == 0);
    EXPECT(entitiesdeleted.first == nullptr);
    EXPECT(after.totalQueued == before.totalQueued);
    EXPECT(after.startupCallsiteCaptures == before.startupCallsiteCaptures);
    return true;
}

bool testBoundedPointerFreeSamplesAndPhaseCounts()
{
    resetFixture();
    const auto before = AutomatiaDeletionDiagnostics::snapshot();
    for (std::size_t index = 0; index < AutomatiaDeletionDiagnostics::MAX_SAMPLES + 5; ++index)
    {
        AutomatiaDeletionDiagnostics::EntitySnapshot sample;
        sample.uid = static_cast<std::uint32_t>(index + 1);
        sample.phase = AutomatiaDeletionDiagnostics::Phase::WorldStateClear;
        sample.owner = AutomatiaDeletionDiagnostics::Owner::MapEntities;
        AutomatiaDeletionDiagnostics::recordQueued(sample);
    }
    const auto diagnostic = AutomatiaDeletionDiagnostics::snapshot();
    EXPECT(diagnostic.totalQueued == before.totalQueued
        + AutomatiaDeletionDiagnostics::MAX_SAMPLES + 5);
    EXPECT(diagnostic.sampleCount == AutomatiaDeletionDiagnostics::MAX_SAMPLES);
    EXPECT(diagnostic.sampleOverflow == before.sampleOverflow
        + (AutomatiaDeletionDiagnostics::MAX_SAMPLES + 5
            - (AutomatiaDeletionDiagnostics::MAX_SAMPLES - before.sampleCount)));
    EXPECT(diagnostic.queuedByPhase[static_cast<std::size_t>(
        AutomatiaDeletionDiagnostics::Phase::WorldStateClear)]
        == AutomatiaDeletionDiagnostics::MAX_SAMPLES + 5);
    for (std::size_t index = 0;
        index < AutomatiaDeletionDiagnostics::MAX_BOUNDARIES + 5; ++index)
    {
        AutomatiaDeletionDiagnostics::recordBoundary(
            AutomatiaDeletionDiagnostics::Operation::WorldStateClear,
            index,
            index + 1);
    }
    const std::size_t reportsBefore = AutomatiaDeletionDiagnostics::snapshot().reports;
    std::size_t emittedReports = 0;
    for (std::size_t index = 0;
        index < AutomatiaDeletionDiagnostics::MAX_REPORTS + 5; ++index)
    {
        resetCapturedPrintlog();
        if (AutomatiaDeletionDiagnostics::emitReport("bounded-test", index, captureTestLog))
        {
            ++emittedReports;
        }
        EXPECT(!printlogRecordTruncated);
        for (const auto& record : capturedPrintlogRecords)
        {
            EXPECT(record.size() <= AutomatiaDeletionDiagnostics::MAX_LOG_RECORD_BYTES);
            EXPECT(record.find("records_complete=1") != std::string::npos);
        }
    }
    const auto boundedOutput = AutomatiaDeletionDiagnostics::snapshot();
    EXPECT(boundedOutput.boundaryCount == AutomatiaDeletionDiagnostics::MAX_BOUNDARIES);
    EXPECT(boundedOutput.boundaryOverflow >= 5);
    EXPECT(emittedReports == AutomatiaDeletionDiagnostics::MAX_REPORTS - reportsBefore);
    EXPECT(boundedOutput.reports == AutomatiaDeletionDiagnostics::MAX_REPORTS);
    if (before.sampleCount < diagnostic.sampleCount)
    {
        EXPECT(diagnostic.samples[before.sampleCount].uid == 1);
    }
    return true;
}

bool testDetachedStorageTeardownWithPreexistingMarker()
{
    resetFixture();
    const auto before = AutomatiaDeletionDiagnostics::snapshot();
    loading = false;
    const bool previousLoading = loading;

    node_t* baseline = list_AddNodeLast(&entitiesdeleted);
    baseline->element = reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x5678));
    baseline->deconstructor = &emptyDeconstructor;

    map_t* detachedStorage = new map_t{};
    detachedStorage->entities = static_cast<list_t*>(std::malloc(sizeof(list_t)));
    EXPECT(detachedStorage->entities != nullptr);
    new (detachedStorage->entities) list_t{};

    Entity* entity = new Entity(842, 1, detachedStorage->entities, nullptr);
    entity->persistentID = 17001;
    node_t* entityNode = entity->mynode;
    entityNode->deconstructor = &entityDeconstructor;

    AutomatiaWorldStateStorage::destroyOwnedMapStorage(detachedStorage);

    EXPECT(loading == previousLoading);
    EXPECT(entitiesdeleted.first == nullptr);
    EXPECT(entitiesdeleted.last == nullptr);
    EXPECT(entitiesdeleted.size == 0);
    const auto after = AutomatiaDeletionDiagnostics::snapshot();
    EXPECT(after.totalQueued == before.totalQueued + 1);
    EXPECT(after.totalDrained == before.totalDrained + 2);
    EXPECT(after.queuedByPhase[static_cast<std::size_t>(
        AutomatiaDeletionDiagnostics::Phase::WorldStateClear)]
        == before.queuedByPhase[static_cast<std::size_t>(
            AutomatiaDeletionDiagnostics::Phase::WorldStateClear)] + 1);
    return true;
}

bool testProductionInitializationDestructionCallsiteFingerprints()
{
    resetFixture();
    const auto before = AutomatiaDeletionDiagnostics::snapshot();
    list_t mapEntities{};
    map.entities = &mapEntities;
    AutomatiaDeletionDiagnostics::setPhase(
        AutomatiaDeletionDiagnostics::Phase::Unclassified);
    AutomatiaDeletionDiagnostics::setOperation(
        AutomatiaDeletionDiagnostics::Operation::ProcessInitialization);
    AutomatiaDeletionDiagnostics::setMapIdentity(nullptr);

    for (std::size_t index = 0;
        index < AutomatiaDeletionDiagnostics::MAX_STARTUP_CALLSITE_CAPTURES + 5;
        ++index)
    {
        Entity* entity = new Entity(0, 1, &mapEntities, nullptr);
        node_t* node = entity->mynode;
        node->deconstructor = &entityDeconstructor;
        list_RemoveNode(node);
    }

    const auto diagnostic = AutomatiaDeletionDiagnostics::snapshot();
    EXPECT(entitiesdeleted.size
        == AutomatiaDeletionDiagnostics::MAX_STARTUP_CALLSITE_CAPTURES + 5);
    EXPECT(diagnostic.totalQueued == before.totalQueued
        + AutomatiaDeletionDiagnostics::MAX_STARTUP_CALLSITE_CAPTURES + 5);
    EXPECT(diagnostic.queuedByOperation[static_cast<std::size_t>(
        AutomatiaDeletionDiagnostics::Operation::ProcessInitialization)]
        == before.queuedByOperation[static_cast<std::size_t>(
            AutomatiaDeletionDiagnostics::Operation::ProcessInitialization)]
            + AutomatiaDeletionDiagnostics::MAX_STARTUP_CALLSITE_CAPTURES + 5);
    EXPECT(diagnostic.startupCallsiteCaptures
        == AutomatiaDeletionDiagnostics::MAX_STARTUP_CALLSITE_CAPTURES);
    EXPECT(diagnostic.startupCallsiteCaptureOverflow == 5);
    EXPECT(diagnostic.startupCallsiteCount > 0);
    EXPECT(diagnostic.startupCallsiteCount <= AutomatiaDeletionDiagnostics::MAX_CALLSITE_GROUPS);
    if (diagnostic.startupCallsiteCount)
    {
        std::uint64_t groupedOccurrences = 0;
        for (std::size_t index = 0; index < diagnostic.startupCallsiteCount; ++index)
        {
            const auto& fingerprint = diagnostic.startupCallsites[index];
            EXPECT(fingerprint.frameCount > 0);
            EXPECT(fingerprint.frameCount <= AutomatiaDeletionDiagnostics::MAX_CALLSITE_FRAMES);
            EXPECT(fingerprint.phase
                == AutomatiaDeletionDiagnostics::Phase::Unclassified);
            EXPECT(fingerprint.operation
                == AutomatiaDeletionDiagnostics::Operation::ProcessInitialization);
            groupedOccurrences += fingerprint.occurrences;
        }
        EXPECT(groupedOccurrences
            == AutomatiaDeletionDiagnostics::MAX_STARTUP_CALLSITE_CAPTURES);
    }
    resetCapturedPrintlog();
    EXPECT(AutomatiaDeletionDiagnostics::emitReport(
        "callsite-cap-test", entitiesdeleted.size, captureTestLog));
    EXPECT(!printlogRecordTruncated);
    bool sawHeader = false;
    bool sawSummary = false;
    bool sawCallsite = false;
    bool sawOverflow = false;
    std::size_t declaredRecordCount = 0;
    std::size_t reportRecordCount = 0;
    for (const auto& record : capturedPrintlogRecords)
    {
        EXPECT(!record.empty());
        EXPECT(record.size() <= AutomatiaDeletionDiagnostics::MAX_LOG_RECORD_BYTES);
        EXPECT(record.find("records_complete=1") != std::string::npos);
        EXPECT(record.find("report=") != std::string::npos);
        EXPECT(record.find("record=") != std::string::npos);
        ++reportRecordCount;
        if (record.find("[Entity Deletion Report]") == 0)
        {
            sawHeader = true;
            EXPECT(record.find("boundary=callsite-cap-test") != std::string::npos);
            EXPECT(record.find("pending=4101") != std::string::npos);
            EXPECT(record.find("fingerprint_capture_complete=0") != std::string::npos);
            EXPECT(record.find("total_queued=" + std::to_string(diagnostic.totalQueued))
                != std::string::npos);
            EXPECT(record.find("sample_overflow="
                    + std::to_string(diagnostic.sampleOverflow)) != std::string::npos);
            EXPECT(record.find("callsite_capture_overflow=5") != std::string::npos);
        }
        if (record.find("[Entity Deletion Callsite Summary]") == 0)
        {
            sawSummary = true;
            EXPECT(record.find("captures=4096") != std::string::npos);
            EXPECT(record.find("skipped_after_capture_cap=5") != std::string::npos);
            EXPECT(record.find("sample_incomplete=1") != std::string::npos);
            EXPECT(record.find("distinct="
                    + std::to_string(diagnostic.startupCallsiteCount)) != std::string::npos);
        }
        if (record.find("[Entity Deletion Callsite]") == 0)
        {
            sawCallsite = true;
            EXPECT(record.find("phase=unclassified") != std::string::npos);
            EXPECT(record.find("operation=process-initialization") != std::string::npos);
            EXPECT(record.find("offsets=0x") != std::string::npos);
        }
        if (record.find("sample_overflow=") != std::string::npos)
        {
            sawOverflow = true;
        }
        const std::size_t countPos = record.find("record=");
        if (countPos != std::string::npos)
        {
            const std::size_t numberStart = countPos + std::strlen("record=");
            const std::size_t slash = record.find('/', countPos);
            const std::size_t end = record.find(' ', slash);
            if (slash != std::string::npos)
            {
                const std::size_t ordinal = static_cast<std::size_t>(
                    std::stoul(record.substr(numberStart, slash - numberStart)));
                declaredRecordCount = static_cast<std::size_t>(
                    std::stoul(record.substr(slash + 1, end - slash - 1)));
                EXPECT(ordinal == reportRecordCount);
            }
        }
    }
    EXPECT(sawHeader);
    EXPECT(sawSummary);
    EXPECT(sawCallsite);
    EXPECT(sawOverflow);
    EXPECT(declaredRecordCount == reportRecordCount);
    EXPECT(!capturedPrintlogRecords.empty());
    for (std::size_t index = 0; index < diagnostic.startupCallsiteCount; ++index)
    {
        const auto& fingerprint = diagnostic.startupCallsites[index];
        std::ostringstream expectedOffsets;
        for (std::size_t frame = 0; frame < fingerprint.frameCount; ++frame)
        {
            if (frame)
            {
                expectedOffsets << ',';
            }
            expectedOffsets << "0x" << std::hex << fingerprint.frames[frame] << std::dec;
        }
        bool exactFingerprintEmitted = false;
        for (const auto& record : capturedPrintlogRecords)
        {
            if (record.find("[Entity Deletion Callsite]") == 0
                && record.find(expectedOffsets.str()) != std::string::npos
                && record.find("occurrences=" + std::to_string(fingerprint.occurrences))
                    != std::string::npos)
            {
                exactFingerprintEmitted = true;
#if defined(_WIN32)
                EXPECT(record.find("module=main-executable address_kind=rva")
                    != std::string::npos);
#elif defined(__linux__)
                EXPECT(record.find("module=unresolved address_kind=absolute")
                    != std::string::npos);
#endif
            }
        }
        EXPECT(exactFingerprintEmitted);
    }
    list_FreeAll(&entitiesdeleted);
    map.entities = nullptr;
    return true;
}

bool testProductionRuntimeGraphCaptureAndReconstruction()
{
    resetFixture();
    struct TileIndexCleanup
    {
        ~TileIndexCleanup() { TileEntityList.emptyGridEntities(); }
    } tileIndexCleanup;
    EXPECT(TileEntityList.isEmpty());
    struct CameraVarsRestore
    {
        cameravars_t saved;
        ~CameraVarsRestore() { cameravars[0] = saved; }
    } cameraVarsRestore{cameravars[0]};
	// Install a bounded, real map_t geometry fixture. Preserve every global
	// geometry owner touched here so this test cannot leak fixture state into
	// later tests.
	const unsigned int previousWidth = map.width;
	const unsigned int previousHeight = map.height;
	const unsigned int previousSkybox = map.skybox;
	const Uint32 previousNumLayers = map.numLayers;
	Sint32 previousFlags[16]{};
	std::copy(std::begin(map.flags), std::end(map.flags), std::begin(previousFlags));
	Sint32* const previousTiles = map.tiles;
	const auto previousTileAttributes = map.tileAttributes;
	const auto previousPlayableFloors = map.playableFloors;
	char previousName[sizeof(map.name)]{};
	char previousAuthor[sizeof(map.author)]{};
	char previousFilename[sizeof(map.filename)]{};
	std::memcpy(previousName, map.name, sizeof(map.name));
	std::memcpy(previousAuthor, map.author, sizeof(map.author));
	std::memcpy(previousFilename, map.filename, sizeof(map.filename));
	auto restoreMapGeometry = [&]() {
		map.width = previousWidth;
		map.height = previousHeight;
		map.skybox = previousSkybox;
		map.numLayers = previousNumLayers;
		std::copy(std::begin(previousFlags), std::end(previousFlags), std::begin(map.flags));
		map.tiles = previousTiles;
		map.tileAttributes = previousTileAttributes;
		map.playableFloors = previousPlayableFloors;
		std::memcpy(map.name, previousName, sizeof(map.name));
		std::memcpy(map.author, previousAuthor, sizeof(map.author));
		std::memcpy(map.filename, previousFilename, sizeof(map.filename));
	};
	static Sint32 fixtureTiles[4 * 4 * MAPLAYERS]{};
	for (std::size_t index = 0; index < std::size(fixtureTiles); ++index)
	{
		fixtureTiles[index] = static_cast<Sint32>((index * 17) % 101);
	}
	map.width = 4;
	map.height = 4;
	map.skybox = 7;
	map.numLayers = 3;
	map.tiles = fixtureTiles;
	std::snprintf(map.name, sizeof(map.name), "%s", "runtime-graph-map");
	std::snprintf(map.author, sizeof(map.author), "%s", "Automatia fixture");
	std::snprintf(map.filename, sizeof(map.filename), "%s", "runtime-graph-map.lmp");
	for (std::size_t index = 0; index < std::size(map.flags); ++index)
	{
		map.flags[index] = static_cast<Sint32>(index % 2);
	}
	map.tileAttributes.clear();
	map.tileAttributes.emplace(3, map_t::TILE_ATTRIBUTE_NODIG);
	map.playableFloors.resetToDefault();
	PlayableFloorData explicitFloor;
	explicitFloor.id = 1;
	explicitFloor.tiles.resize(std::size(fixtureTiles));
	for (std::size_t index = 0; index < explicitFloor.tiles.size(); ++index)
	{
		explicitFloor.tiles[index] = fixtureTiles[index] + 1000;
	}
	explicitFloor.tileAttributes.emplace(5, map_t::TILE_ATTRIBUTE_SLIPPERY);
	EXPECT(map.playableFloors.addFloor(std::move(explicitFloor)));

    list_t sourceEntities{};
    list_t sourceInventory{};
    map.entities = &sourceEntities;
    entity_uids = 70;
    itemuids = 200;

    Entity* root = new Entity(731, 1, &sourceEntities, nullptr);
    Entity* child = new Entity(732, 1, &sourceEntities, nullptr);
    Entity* sibling = new Entity(733, 1, &sourceEntities, nullptr);
    for (Entity* entity : {root, child, sibling})
    {
        entity->mynode->deconstructor = &entityDeconstructor;
        entity->playableFloor = DEFAULT_PLAYABLE_FLOOR;
        entity->x = static_cast<real_t>(entity->getUID()) / 2;
        entity->y = static_cast<real_t>(entity->getUID()) / 3;
        entity->z = static_cast<real_t>(entity->getUID()) / 4;
        entity->yaw = static_cast<real_t>(entity->getUID()) / 5;
        entity->vel_z = static_cast<real_t>(entity->getUID()) / 6;
        entity->skill[0] = static_cast<Sint32>(entity->getUID() + 100);
        entity->fskill[0] = static_cast<real_t>(entity->getUID()) / 7;
        entity->flags[0] = true;
        entity->persistentID = static_cast<Sint32>(entity->getUID() + 500);
        entity->ticks = 579 + entity->getUID() - 70;
        entity->authoredMapLayer = 0;
    }
    root->parent = 0;
    root->behavior = &actPlayer;
    // The canonical Player Entity carries its Player slot in skill[2].
    root->skill[2] = 0;
    child->parent = root->getUID();
    sibling->parent = root->getUID();
    for (Entity* related : {child, sibling})
    {
        node_t* relationship = list_AddNodeLast(&root->children);
        relationship->element = related;
        relationship->deconstructor = &emptyDeconstructor;
        relationship->size = sizeof(Entity*);
    }

    auto createHudEntity = [&](const auto behavior, const int slotSkill,
        const Uint32 parentUid, const bool overdraw) -> Entity* {
        Entity* entity = new Entity(-1, 1, &sourceEntities, nullptr);
        if (!entity || !entity->mynode) return nullptr;
        entity->mynode->deconstructor = &entityDeconstructor;
        entity->playableFloor = DEFAULT_PLAYABLE_FLOOR;
        entity->authoredMapLayer = 0;
        entity->behavior = behavior;
        entity->parent = parentUid;
        entity->skill[slotSkill] = 0;
        entity->flags[PASSABLE] = true;
        entity->flags[OVERDRAW] = overdraw;
        entity->flags[NOUPDATE] = true;
        entity->flags[INVISIBLE] = true;
        entity->focalz = -4;
        return entity;
    };
    Entity* hudWeapon = createHudEntity(&actHudWeapon, 11, 0, true);
    Entity* hudLeftHand = createHudEntity(&actLeftHandMagic, 2, 0, true);
    Entity* hudRightHand = createHudEntity(&actRightHandMagic, 2, 0, true);
    Entity* hudShield = createHudEntity(&actHudShield, 2, 0, true);
    Entity* hudAdditional = createHudEntity(&actHudAdditional, 2, 0, true);
    Entity* hudArrowModel = createHudEntity(&actHudArrowModel, 2, 0, true);
    Entity* hudRangefinder = createHudEntity(&actMagicRangefinder, 2, 0, false);
    Entity* hudAdditional2 = createHudEntity(&actHudAdditional2, 2, 0, true);
    Entity* hudArm = createHudEntity(&actHudArm, 11, 0, true);
    EXPECT(hudWeapon && hudLeftHand && hudRightHand && hudShield
        && hudAdditional && hudArrowModel && hudRangefinder
        && hudAdditional2 && hudArm);
    if (!hudWeapon || !hudLeftHand || !hudRightHand || !hudShield
        || !hudAdditional || !hudArrowModel || !hudRangefinder
        || !hudAdditional2 || !hudArm)
    {
        list_FreeAll(&sourceEntities);
        map.entities = nullptr;
        restoreMapGeometry();
        return false;
    }
    hudWeapon->parent = hudArm->getUID();
    hudArm->parent = hudWeapon->getUID();
    hudArm->focalz = -1.5;
    auto addEntityChildReference = [](Entity* parent, Entity* child) {
        node_t* const link = list_AddNodeLast(&parent->children);
        if (!link) return false;
        link->element = child;
        link->deconstructor = &emptyDeconstructor;
        link->size = sizeof(Entity*);
        return true;
    };
    // Production creates the arm as a separate map Entity and links this pair
    // through reciprocal parent UIDs. That relationship is not represented by
    // Entity::children ownership in either direction.
    const std::array<Entity*, 9> hudSpatialEntities{{
        hudWeapon, hudArm, hudLeftHand, hudRightHand, hudShield,
        hudAdditional, hudArrowModel, hudRangefinder, hudAdditional2
    }};
    bool hudSpatialIndexReady = true;
    for (Entity* const hudEntity : hudSpatialEntities)
    {
        hudSpatialIndexReady = TileEntityList.addEntity(*hudEntity) != nullptr
            && hudSpatialIndexReady;
    }
    EXPECT(hudSpatialIndexReady);
    if (!hudSpatialIndexReady)
    {
        list_FreeAll(&sourceEntities);
        map.entities = nullptr;
        restoreMapGeometry();
        return false;
    }
    // Production links only the HUD weapon into Player::children. The arm is
    // a separate map Entity linked by reciprocal parent UIDs, while the other
    // callback companions are slot-bound and have no Entity parent/child edge.
    const bool rootReferencesHudWeapon = addEntityChildReference(root, hudWeapon);
    EXPECT(rootReferencesHudWeapon);
    if (!rootReferencesHudWeapon)
    {
        list_FreeAll(&sourceEntities);
        map.entities = nullptr;
        restoreMapGeometry();
        return false;
    }
    // Match actPlayer's initialized local-HUD bodypart entries and order.
    // The left-hand callback has a Player::HUD alias but is intentionally not
    // in bodyparts; the arm is also not a Player bodypart.
    for (Entity* bodypart : {hudWeapon, hudRightHand, hudShield,
        hudAdditional, hudArrowModel, hudRangefinder, hudAdditional2})
    {
        root->bodyparts.push_back(bodypart);
    }

    void* itemStorage = std::malloc(sizeof(Item));
    EXPECT(itemStorage != nullptr);
    if (!itemStorage)
    {
        list_FreeAll(&sourceEntities);
        map.entities = nullptr;
		restoreMapGeometry();
        return false;
    }
    Item* sourceItem = new (itemStorage) Item{};
    sourceItem->uid = 205;
    sourceItem->type = BRONZE_SWORD;
    sourceItem->status = EXCELLENT;
    sourceItem->beatitude = 1;
    sourceItem->count = 2;
    sourceItem->appearance = 0x12345678;
    sourceItem->identified = true;
    sourceItem->x = 3;
    sourceItem->y = 4;
    sourceItem->ownerUid = root->getUID();
    sourceItem->interactNPCUid = sibling->getUID();
    sourceItem->forcedPickupByPlayer = true;
    sourceItem->isDroppable = false;
    sourceItem->playerSoldItemToShop = true;
    sourceItem->itemHiddenFromShop = true;
    sourceItem->notifyIcon = true;
    sourceItem->spellNotifyIcon = true;
    sourceItem->itemRequireTradingSkillInShop = 7;
    sourceItem->itemSpecialShopConsumable = true;
    node_t* itemNode = list_AddNodeLast(&sourceInventory);
    itemNode->element = sourceItem;
    itemNode->deconstructor = &itemDeconstructor;
    itemNode->size = sizeof(Item);
    sourceItem->node = itemNode;
    itemuids = 207;

    cameravars[0].shakex = 1.5;
    cameravars[0].shakex2 = -2.5;
    cameravars[0].shakey = 3;
    cameravars[0].shakey2 = -4;
    const AutomatiaEvidence::Hashes sourceHashes =
        AutomatiaEvidence::hashSnapshot(
            makeRuntimeGraphEvidenceSnapshot(sourceEntities, sourceInventory));
    std::string error;
    const AutomatiaEvidence::Snapshot sourcePlayerSnapshot =
        makeRuntimeGraphPlayerSnapshot(sourceEntities, sourceInventory, *root);
    AutomatiaBugCapsule::Json fullRuntimeState;
    EXPECT(AutomatiaBugCapsule::makeFullRuntimeState(sourcePlayerSnapshot,
        entity_uids, itemuids, fullRuntimeState, error));
    EXPECT(error.empty());
    const AutomatiaEvidence::Hashes sourcePlayerHashes =
        AutomatiaEvidence::hashSnapshot(sourcePlayerSnapshot);

    AutomatiaRuntimeGraph::Json captured;
    {
        Player sourceBoundPlayer(0, false, Player::DetachedCandidateTag{});
        EXPECT(sourceBoundPlayer.attachDetachedCandidateEntity(root));
        EXPECT(sourceBoundPlayer.setWorldInstance("runtime-graph-map.lmp",
            "runtime-graph-fixture"));
        sourceBoundPlayer.worldInstance.revision = 17;
        sourceBoundPlayer.bControlEnabled = fullRuntimeState.at("player")
            .at("control_enabled").get<bool>();
        sourceBoundPlayer.was_connected_to_game = true;
        sourceBoundPlayer.bSplitscreen = true;
        sourceBoundPlayer.player_last_x = fullRuntimeState.at("player")
            .at("player_last_position")[0].get<real_t>();
        sourceBoundPlayer.player_last_y = fullRuntimeState.at("player")
            .at("player_last_position")[1].get<real_t>();
        sourceBoundPlayer.hud.weapon = hudWeapon;
        sourceBoundPlayer.hud.arm = hudArm;
        sourceBoundPlayer.hud.magicLeftHand = hudLeftHand;
        sourceBoundPlayer.hud.magicRightHand = hudRightHand;
        sourceBoundPlayer.hud.magicRangefinder = hudRangefinder;
        AutomatiaRuntimeGraph::Json sourceHudCallbackState;
        std::string hudCaptureError;
        const bool sourceHudCaptured =
            AutomatiaRuntimeGraph::capturePlayerHudCallbackState(
                sourceBoundPlayer, map, sourceHudCallbackState, hudCaptureError);
        EXPECT(sourceHudCaptured);
        if (!sourceHudCaptured)
        {
            std::cerr << "production HUD DTO capture failed: "
                << hudCaptureError << '\n';
        }
        else
        {
            EXPECT(sourceHudCallbackState["entity_uids"]["weapon"]
                == hudWeapon->getUID());
            EXPECT(sourceHudCallbackState["entity_uids"]["arm"]
                == hudArm->getUID());
        }
        const bool capturedSourceGraph = AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
            map, "runtime-graph-map.lmp#runtime-graph-fixture", sourceInventory,
            root->getUID(), entity_uids, itemuids, captured, error,
            &sourceBoundPlayer);
        EXPECT(capturedSourceGraph);
        if (!capturedSourceGraph)
        {
            std::cerr << "production HUD graph capture failed: " << error << '\n';
        }
        if (capturedSourceGraph)
        {
            node_t* const registeredWeaponTileNode = hudWeapon->myTileListNode;
            hudWeapon->myTileListNode = hudArm->myTileListNode;
            AutomatiaRuntimeGraph::Json rejectedTileIndexGraph;
            std::string tileIndexError;
            const bool acceptedForeignTileNode =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, "runtime-graph-map.lmp#runtime-graph-fixture",
                    sourceInventory, root->getUID(), entity_uids, itemuids,
                    rejectedTileIndexGraph, tileIndexError, &sourceBoundPlayer);
            hudWeapon->myTileListNode = registeredWeaponTileNode;
            EXPECT(!acceptedForeignTileNode);
            EXPECT(tileIndexError.find("derived tile-index node")
                != std::string::npos);
        }

        // Owned Stat wire capture requires the exact pointer-sized child node
        // shape and valid sentinel topology; this malformed native node remains
        // rejected before it can enter a graph payload.
        Stat* const unsupportedChildStat = new Stat(0,
            Stat::InitializationMode::DetachedCandidate);
        node_t* const unsupportedStatNode = list_AddNodeLast(&root->children);
        EXPECT(unsupportedStatNode != nullptr);
        if (unsupportedStatNode)
        {
            unsupportedStatNode->element = unsupportedChildStat;
            unsupportedStatNode->deconstructor = &statDeconstructor;
            unsupportedStatNode->size = sizeof(Stat);
            AutomatiaRuntimeGraph::Json rejectedOwnedStatGraph;
            std::string ownedStatError;
            const bool acceptedOwnedStat =
                AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
                    map, "runtime-graph-map.lmp#runtime-graph-fixture",
                    sourceInventory, root->getUID(), entity_uids, itemuids,
                    rejectedOwnedStatGraph, ownedStatError, &sourceBoundPlayer);
            EXPECT(!acceptedOwnedStat);
            EXPECT(ownedStatError.find("invalid pointer-node size")
                != std::string::npos);
            list_RemoveNode(unsupportedStatNode);
        }
        else
        {
            delete unsupportedChildStat;
        }
        error.clear();
    }
    EXPECT(error.empty());
    if (!captured.contains("complete") || !captured.value("complete", false))
    {
        list_FreeAll(&sourceEntities);
        list_FreeAll(&sourceInventory);
        map.entities = nullptr;
        restoreMapGeometry();
        return false;
    }
    EXPECT(captured.value("complete", false));
    EXPECT(captured.value("scope", std::string{})
        == "registered_entities_one_inventory_map_geometry_world_ui_environment_room_metadata_lightmap_accumulators_typed_child_layout_owned_stat_wire_v44");
    EXPECT(captured.value("schema_version", 0U) == 44U);
    EXPECT(captured.contains("map_geometry"));
    EXPECT(captured["map_geometry"].value("complete_for_scope", false));
    EXPECT(captured["map_geometry"].value("width", 0U) == 4U);
    EXPECT(captured["map_geometry"].value("height", 0U) == 4U);
    EXPECT(captured["map_geometry"].value("num_layers", 0U) == 3U);
    EXPECT(captured["map_geometry"]["tiles"].size() == std::size(fixtureTiles));
    EXPECT(captured["map_geometry"]["tiles"][13].get<Sint32>() == fixtureTiles[13]);
    EXPECT(captured["map_geometry"]["playable_floors"].size() == 2);
    EXPECT(captured["map_geometry"]["playable_floors"][1].value("id", -1) == 1);
    EXPECT(captured["map_geometry"]["playable_floors"][1]["tiles"].size()
        == std::size(fixtureTiles));
    EXPECT(captured["map_geometry"]["map_tile_attributes"].size() == 1);
    EXPECT(captured["map_geometry"]["map_tile_attributes"][0][0].get<Sint32>() == 3);
    EXPECT(captured["map_geometry"]["playable_floors"][1]["tile_attributes"][0][0]
        .get<Sint32>() == 5);
    EXPECT(captured["entities"].size() == 12);
    EXPECT(captured["inventory"]["items"].size() == 1);
    EXPECT(captured.contains("player_bindings"));
    EXPECT(captured["player_bindings"].size() == 1);
    EXPECT(captured["player_bindings"][0]["entity_uid"] == root->getUID());
    EXPECT(captured["player_bindings"][0]["hud_callback_state"]
        ["entity_uids"].size() == 9);
    EXPECT(captured["player_bindings"][0]["hud_callback_state"]
        ["entity_uids"]["weapon"] == hudWeapon->getUID());
    EXPECT(captured["player_bindings"][0]["hud_callback_state"]
        ["entity_uids"]["arm"] == hudArm->getUID());
    EXPECT(captured["player_bindings"][0]["hud_callback_state"]
        ["camera_shakex"] == 1.5);
    EXPECT(captured["player_bindings"][0]["hud_callback_state"]
        ["camera_shakex2"] == -2.5);
    EXPECT(captured["player_bindings"][0]["hud_callback_state"]
        ["camera_shakey"] == 3);
    EXPECT(captured["player_bindings"][0]["hud_callback_state"]
        ["camera_shakey2"] == -4);
    const std::uint32_t validationEntityAllocator = entity_uids;
    const std::uint32_t validationItemAllocator = itemuids;
    EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        captured, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(error.empty());
    bool checkedTypedEntityChild = false;
    for (const auto& entityRecord : captured["entities"])
    {
        EXPECT(entityRecord.contains("child_layout"));
        EXPECT(entityRecord["child_layout"].is_array());
        const auto& childLayout = entityRecord["child_layout"];
        EXPECT(childLayout.size() == entityRecord["children"].size()
            + entityRecord["owned_spell_children"].size());
        for (const auto& typedChild : childLayout)
        {
            EXPECT(typedChild.is_object());
            EXPECT(typedChild.value("order", std::numeric_limits<std::size_t>::max())
                < childLayout.size());
            if (typedChild.value("kind", std::string{}) == "entity_uid")
            {
                checkedTypedEntityChild = true;
                EXPECT(typedChild.contains("uid"));
            }
            else
            {
                EXPECT(typedChild.value("kind", std::string{}) == "channel_spell");
                EXPECT(typedChild.contains("slot"));
                EXPECT(typedChild.contains("spell_index"));
            }
        }
    }
    EXPECT(checkedTypedEntityChild);
    auto mismatchedTypedChildLayout = captured;
    bool changedTypedChildLayout = false;
    for (auto& entityRecord : mismatchedTypedChildLayout["entities"])
    {
        if (!entityRecord["child_layout"].empty())
        {
            entityRecord["child_layout"][0]["kind"] = "unsupported_stat";
            changedTypedChildLayout = true;
            break;
        }
    }
    EXPECT(changedTypedChildLayout);
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        mismatchedTypedChildLayout,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(error.find("typed Entity child layout disagrees with legacy child projections")
        != std::string::npos);
    auto missingTypedChildLayout = captured;
    for (auto& entityRecord : missingTypedChildLayout["entities"])
    {
        if (!entityRecord["child_layout"].empty())
        {
            entityRecord.erase("child_layout");
            break;
        }
    }
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        missingTypedChildLayout,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(error.find("engine entity record is incomplete or malformed")
        != std::string::npos);
    auto lastAvailableItemCursor = captured;
    lastAvailableItemCursor["allocators"]["item_uids_next"] = UINT32_MAX - 1U;
    EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        lastAvailableItemCursor,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    auto highestEntityCursor = captured;
    highestEntityCursor["allocators"]["entity_uids_next"] =
        static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max());
    EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        highestEntityCursor,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    auto outOfRangeEntityCursor = captured;
    outOfRangeEntityCursor["allocators"]["entity_uids_next"] =
        static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max()) + 1U;
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        outOfRangeEntityCursor,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(error.find("allocator bounds are invalid") != std::string::npos);
    auto exhaustedItemCursor = captured;
    exhaustedItemCursor["allocators"]["item_uids_next"] = UINT32_MAX;
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        exhaustedItemCursor,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(error.find("allocator bounds are invalid") != std::string::npos);
    auto brokenHudWeaponArmPair = captured;
    bool malformedWeaponArmPair = false;
    AutomatiaRuntimeGraph::Json* playerRecord = nullptr;
    for (auto& entityRecord : brokenHudWeaponArmPair["entities"])
    {
        const std::string behavior = entityRecord.value("behavior", std::string{});
        if (entityRecord.value("runtime_uid", 0U) == root->getUID())
        {
            playerRecord = &entityRecord;
        }
        if (behavior == "hud_weapon" || behavior == "hud_arm")
        {
            entityRecord["parent_uid"] = root->getUID();
            entityRecord["children"] = AutomatiaRuntimeGraph::Json::array();
            entityRecord["child_orders"] = AutomatiaRuntimeGraph::Json::array();
            entityRecord["child_layout"] = AutomatiaRuntimeGraph::Json::array();
            malformedWeaponArmPair = true;
        }
    }
    EXPECT(malformedWeaponArmPair && playerRecord != nullptr);
    if (playerRecord)
    {
        auto& playerChildren = (*playerRecord)["children"];
        auto& playerChildOrders = (*playerRecord)["child_orders"];
        const std::size_t nextChildOrder = playerChildOrders.size()
            + (*playerRecord)["owned_spell_children"].size();
        playerChildren.push_back(hudArm->getUID());
        playerChildOrders.push_back(nextChildOrder);
        (*playerRecord)["child_layout"].push_back({
            {"kind", "entity_uid"},
            {"order", nextChildOrder},
            {"uid", hudArm->getUID()}});
    }
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        brokenHudWeaponArmPair,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(error.find("HUD callback role has a broken owner or reciprocal reference")
        != std::string::npos);
    auto orphanedHudRole = captured;
    orphanedHudRole["player_bindings"][0]["hud_callback_state"]
        ["entity_uids"]["shield"] = 0;
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        orphanedHudRole, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto misparentedHudCompanion = captured;
    bool changedHudParent = false;
    for (auto& entityRecord : misparentedHudCompanion["entities"])
    {
        if (entityRecord.value("behavior", std::string{}) == "hud_shield")
        {
            entityRecord["parent_uid"] = root->getUID() + 1000;
            changedHudParent = true;
            break;
        }
    }
    EXPECT(changedHudParent);
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        misparentedHudCompanion,
        "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(entity_uids == validationEntityAllocator);
    EXPECT(itemuids == validationItemAllocator);

    // Exercise geometry and the registered Entity/Item graph together through
    // one production CandidateMap restore entry point. The live source map and
    // global allocators must remain unchanged throughout staging and teardown.
    const map_t* activeMapBeforeIntegratedRestore = &map;
    list_t* activeEntityListBeforeIntegratedRestore = map.entities;
    const Sint32* activeTilesBeforeIntegratedRestore = map.tiles;
    const std::size_t activeRegistrySizeBeforeIntegratedRestore =
        map.entities_map.size();
    const std::uint32_t activeEntityAllocatorBeforeIntegratedRestore = entity_uids;
    const std::uint32_t activeItemAllocatorBeforeIntegratedRestore = itemuids;
    Player* activePlayerPointersBeforeRestore[MAXPLAYERS]{};
    Entity* activePlayerEntitiesBeforeRestore[MAXPLAYERS]{};
    Stat* activeStatPointersBeforeRestore[MAXPLAYERS]{};
    for (std::size_t playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
    {
        activePlayerPointersBeforeRestore[playerIndex] = players[playerIndex];
        activePlayerEntitiesBeforeRestore[playerIndex] = players[playerIndex]
            ? players[playerIndex]->entity : nullptr;
        activeStatPointersBeforeRestore[playerIndex] = stats[playerIndex];
    }
    const Uint32 integratedRootUid = root->getUID();
    const Uint32 integratedChildUid = child->getUID();
    const Uint32 integratedSiblingUid = sibling->getUID();
    const Uint32 integratedWeaponUid = hudWeapon->getUID();
    const Uint32 integratedArmUid = hudArm->getUID();
    const Uint32 integratedLeftHandUid = hudLeftHand->getUID();
    const Uint32 integratedRightHandUid = hudRightHand->getUID();
    const Uint32 integratedShieldUid = hudShield->getUID();
    const Uint32 integratedAdditionalUid = hudAdditional->getUID();
    const Uint32 integratedArrowModelUid = hudArrowModel->getUID();
    const Uint32 integratedRangefinderUid = hudRangefinder->getUID();
    const Uint32 integratedAdditional2Uid = hudAdditional2->getUID();
    auto playerBoundPayload = captured;
    {
        AutomatiaDetachedWorld::CandidateMap unsupportedPlayerRestore(
            "runtime-graph-map.lmp#runtime-graph-fixture", 1, 1);
        EXPECT(!unsupportedPlayerRestore.restoreRuntimeGraph(
            playerBoundPayload, "runtime-graph-map.lmp#runtime-graph-fixture", error));
        EXPECT(!error.empty());
        EXPECT(unsupportedPlayerRestore.map().width == 0);
        EXPECT(unsupportedPlayerRestore.map().tiles == nullptr);
        EXPECT(entity_uids == activeEntityAllocatorBeforeIntegratedRestore);
        EXPECT(itemuids == activeItemAllocatorBeforeIntegratedRestore);
        for (std::size_t playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
        {
            EXPECT(players[playerIndex] == activePlayerPointersBeforeRestore[playerIndex]);
            EXPECT((players[playerIndex] ? players[playerIndex]->entity : nullptr)
                == activePlayerEntitiesBeforeRestore[playerIndex]);
            EXPECT(stats[playerIndex] == activeStatPointersBeforeRestore[playerIndex]);
        }
    }
    auto integratedPayload = playerBoundPayload;
    {
        AutomatiaDetachedWorld::CandidateMap integrated(
            "runtime-graph-map.lmp#runtime-graph-fixture", 1, 1);
        const bool integratedRestoreSucceeded = integrated.restoreRuntimeGraph(
            integratedPayload, fullRuntimeState,
            "runtime-graph-map.lmp#runtime-graph-fixture", error);
        EXPECT(integratedRestoreSucceeded);
        if (!integratedRestoreSucceeded)
        {
            std::cerr << "CandidateMap full runtime restore failed: " << error << '\n';
            list_FreeAll(&sourceEntities);
            list_FreeAll(&sourceInventory);
            map.entities = nullptr;
            restoreMapGeometry();
            return false;
        }
        EXPECT(error.empty());
        EXPECT(integrated.validate(error));
        EXPECT(integrated.map().width == 4);
        EXPECT(integrated.map().height == 4);
        EXPECT(integrated.map().tiles != nullptr);
        EXPECT(integrated.map().tiles[13] == fixtureTiles[13]);
        EXPECT(integrated.entities().size == 12);
        EXPECT(integrated.map().entities == &integrated.entities());
        EXPECT(integrated.map().entities_map.size() == 12);
        EXPECT(integrated.inventory().size == 1);
        EXPECT(integrated.equipment().size == 1);
        EXPECT(integrated.nextEntityUid() == validationEntityAllocator);
        EXPECT(integrated.nextItemUid() == validationItemAllocator);
        EXPECT(integrated.playerState() != nullptr);
        const auto restoredPlayerEntry = integrated.map().entities_map.find(
            static_cast<Sint32>(integratedRootUid));
        EXPECT(restoredPlayerEntry != integrated.map().entities_map.end());
        if (restoredPlayerEntry != integrated.map().entities_map.end()
            && restoredPlayerEntry->second)
        {
            auto* restoredPlayerEntity = static_cast<Entity*>(
                restoredPlayerEntry->second->element);
            EXPECT(restoredPlayerEntity != nullptr);
            if (restoredPlayerEntity)
            {
                EXPECT(restoredPlayerEntity->hasDetachedCandidateStatsBinding());
                EXPECT(restoredPlayerEntity->getDetachedCandidateStats()
                    == integrated.productionStat());
                EXPECT(restoredPlayerEntity->getStats()
                    == integrated.productionStat());
                EXPECT(&integrated.productionPlayer()->camera() != &cameras[0]);
                EXPECT(!restoredPlayerEntity->bindDetachedCandidateStats(
                    const_cast<Stat*>(integrated.productionStat()), 1,
                    &integrated.map()));
                EXPECT(!restoredPlayerEntity->bindDetachedCandidateStats(
                    const_cast<Stat*>(integrated.productionStat()), 0, &map));
            }
        }
        if (integrated.playerState())
        {
            EXPECT(integrated.playerState()->slot == sourcePlayerSnapshot.player.slot);
            EXPECT(integrated.playerState()->entityUid == integratedRootUid);
            EXPECT(integrated.playerState()->hp == sourcePlayerSnapshot.player.hp);
            EXPECT(integrated.playerState()->effects == sourcePlayerSnapshot.player.effects);
            EXPECT(integrated.playerState()->effectTimers
                == sourcePlayerSnapshot.player.effectTimers);
            EXPECT(integrated.playerState()->normalHotbarItemUids
                == sourcePlayerSnapshot.player.normalHotbarItemUids);
            EXPECT(integrated.productionPlayer()->mechanics.sustainedSpellMPUsedSorcery == 4);
            EXPECT(integrated.productionPlayer()->mechanics.sustainedSpellMPUsedMysticism == 5);
            EXPECT(integrated.productionPlayer()->mechanics.sustainedSpellMPUsedThaumaturgy == 6);
            EXPECT(integrated.productionPlayer()->mechanics.baseSpellMPUsedSorcery == 7);
            EXPECT(integrated.productionPlayer()->mechanics.baseSpellMPUsedMysticism == 8);
            EXPECT(integrated.productionPlayer()->mechanics.baseSpellMPUsedThaumaturgy == 9);
            EXPECT(integrated.productionPlayer()->mechanics.sustainedSpellIDCounter.at(SPELL_LIGHT)
                == 32.5);
            EXPECT(integrated.productionPlayer()->mechanics.baseSpellLevelUpProcs.at(SPELL_LIGHT)
                == 2);
            EXPECT(integrated.productionPlayer()->mechanics.escalatingSpellRngRolls.at(SPELL_LIGHT)
                == 3);
            EXPECT(integrated.playerState()->equipment.size() == 1);
            EXPECT(integrated.playerState()->equipmentSlots.size() == 1);
            EXPECT(integrated.playerState()->equipmentSlots[0] == "helmet");
            const auto candidatePlayerHashes = [&integrated]() {
                AutomatiaEvidence::Snapshot snapshot;
                snapshot.player = *integrated.playerState();
                return AutomatiaEvidence::hashSnapshot(snapshot);
            }();
            EXPECT(candidatePlayerHashes.categories.at("PLAYER")
                == sourcePlayerHashes.categories.at("PLAYER"));
            EXPECT(candidatePlayerHashes.categories.at("INVENTORY")
                == sourcePlayerHashes.categories.at("INVENTORY"));
        }
        std::unordered_map<Uint32, Entity*> integratedByUid;
        for (node_t* node = integrated.entities().first; node; node = node->next)
        {
            auto* entity = static_cast<Entity*>(node->element);
            EXPECT(node->list == &integrated.entities());
            EXPECT(entity != nullptr && entity->mynode == node);
            if (entity)
            {
                EXPECT(integrated.map().entities_map.at(
                    static_cast<Sint32>(entity->getUID())) == node);
                integratedByUid.emplace(entity->getUID(), entity);
            }
        }
        EXPECT(integratedByUid.size() == 12);
        if (integratedByUid.count(integratedRootUid)
            && integratedByUid.count(integratedChildUid)
            && integratedByUid.count(integratedSiblingUid)
            && integratedByUid.count(integratedWeaponUid)
            && integratedByUid.count(integratedArmUid)
            && integratedByUid.count(integratedLeftHandUid)
            && integratedByUid.count(integratedRightHandUid)
            && integratedByUid.count(integratedShieldUid)
            && integratedByUid.count(integratedAdditionalUid)
            && integratedByUid.count(integratedArrowModelUid)
            && integratedByUid.count(integratedRangefinderUid)
            && integratedByUid.count(integratedAdditional2Uid))
        {
            Entity* restoredRoot = integratedByUid.at(integratedRootUid);
            Entity* restoredChild = integratedByUid.at(integratedChildUid);
            Entity* restoredSibling = integratedByUid.at(integratedSiblingUid);
            Entity* restoredWeapon = integratedByUid.at(integratedWeaponUid);
            Entity* restoredArm = integratedByUid.at(integratedArmUid);
            EXPECT(restoredRoot->ticks == 579);
            EXPECT(restoredRoot->children.size == 3);
            EXPECT(restoredRoot->bodyparts.size() == 7);
            EXPECT(restoredWeapon->children.size == 0);
            EXPECT(restoredArm->children.size == 0);
            EXPECT(restoredChild->parent == integratedRootUid);
            EXPECT(restoredSibling->parent == integratedRootUid);
            EXPECT(integrated.productionPlayer()->hud.weapon
                == integratedByUid.at(integratedWeaponUid));
            EXPECT(integrated.productionPlayer()->hud.arm
                == integratedByUid.at(integratedArmUid));
            EXPECT(integrated.productionPlayer()->hud.magicLeftHand
                == integratedByUid.at(integratedLeftHandUid));
            EXPECT(integrated.productionPlayer()->hud.magicRightHand
                == integratedByUid.at(integratedRightHandUid));
            EXPECT(integrated.productionPlayer()->hud.magicRangefinder
                == integratedByUid.at(integratedRangefinderUid));
            EXPECT(integratedByUid.at(integratedWeaponUid)->behavior == &actHudWeapon);
            EXPECT(integratedByUid.at(integratedArmUid)->behavior == &actHudArm);
            EXPECT(integratedByUid.at(integratedShieldUid)->behavior == &actHudShield);
            EXPECT(integratedByUid.at(integratedAdditionalUid)->behavior
                == &actHudAdditional);
            EXPECT(integratedByUid.at(integratedArrowModelUid)->behavior
                == &actHudArrowModel);
            EXPECT(integratedByUid.at(integratedRangefinderUid)->behavior
                == &actMagicRangefinder);
            EXPECT(integratedByUid.at(integratedAdditional2Uid)->behavior
                == &actHudAdditional2);
            EXPECT(integratedByUid.at(integratedLeftHandUid)->behavior
                == &actLeftHandMagic);
            EXPECT(integratedByUid.at(integratedRightHandUid)->behavior
                == &actRightHandMagic);
            EXPECT(integratedByUid.at(integratedWeaponUid)->parent == integratedArmUid);
            EXPECT(integratedByUid.at(integratedArmUid)->parent == integratedWeaponUid);
            for (const Uint32 companionUid : {integratedLeftHandUid,
                integratedRightHandUid, integratedShieldUid, integratedAdditionalUid,
                integratedArrowModelUid, integratedRangefinderUid,
                integratedAdditional2Uid})
            {
                EXPECT(integratedByUid.at(companionUid)->parent == 0);
            }
            const std::array<Uint32, 7> expectedBodypartUids{{
                integratedWeaponUid, integratedRightHandUid, integratedShieldUid,
                integratedAdditionalUid, integratedArrowModelUid,
                integratedRangefinderUid, integratedAdditional2Uid
            }};
            EXPECT(restoredRoot->bodyparts.size() == expectedBodypartUids.size());
            for (std::size_t bodypartIndex = 0;
                bodypartIndex < expectedBodypartUids.size()
                    && bodypartIndex < restoredRoot->bodyparts.size();
                ++bodypartIndex)
            {
                EXPECT(restoredRoot->bodyparts[bodypartIndex]->getUID()
                    == expectedBodypartUids[bodypartIndex]);
            }
            EXPECT(cameravars[0].shakex == 1.5);
            EXPECT(cameravars[0].shakex2 == -2.5);
            EXPECT(cameravars[0].shakey == 3);
            EXPECT(cameravars[0].shakey2 == -4);
            restoredRoot->advanceSimulationAge();
            EXPECT(restoredRoot->ticks == 580);
            restoredRoot->ticks = 579;
        }
        Item* restoredIntegratedItem = static_cast<Item*>(
            integrated.inventory().first->element);
        EXPECT(restoredIntegratedItem != nullptr);
        if (restoredIntegratedItem)
        {
            EXPECT(integrated.inventory().first->list == &integrated.inventory());
            EXPECT(restoredIntegratedItem->node == integrated.inventory().first);
            EXPECT(restoredIntegratedItem->uid == 205);
            EXPECT(restoredIntegratedItem->ownerUid == integratedRootUid);
            EXPECT(restoredIntegratedItem->interactNPCUid == integratedSiblingUid);
        }
        Item* restoredEquipmentItem = static_cast<Item*>(
            integrated.equipment().first->element);
        EXPECT(restoredEquipmentItem != nullptr);
        if (restoredEquipmentItem)
        {
            EXPECT(integrated.equipment().first->list == &integrated.equipment());
            EXPECT(restoredEquipmentItem->node == integrated.equipment().first);
            EXPECT(restoredEquipmentItem->uid == 206);
            EXPECT(restoredEquipmentItem->type == IRON_HELM);
        }

        const AutomatiaEvidence::Hashes integratedHashes =
            AutomatiaEvidence::hashSnapshot(makeRuntimeGraphEvidenceSnapshot(
                integrated.entities(), integrated.inventory()));
        AutomatiaEvidence::Snapshot integratedPlayerSnapshot =
            makeRuntimeGraphEvidenceSnapshot(integrated.entities(), integrated.inventory());
        if (integrated.playerState())
        {
            integratedPlayerSnapshot.player = *integrated.playerState();
        }
        const AutomatiaEvidence::Hashes integratedPlayerWorldHashes =
            AutomatiaEvidence::hashSnapshot(integratedPlayerSnapshot);
        EXPECT(integratedHashes.categories.at("ENTITIES")
            == sourceHashes.categories.at("ENTITIES"));
        EXPECT(integratedHashes.categories.at("INVENTORY")
            == sourceHashes.categories.at("INVENTORY"));
        EXPECT(integratedHashes.categories.at("PLAYABLE_Z")
            == sourceHashes.categories.at("PLAYABLE_Z"));
        for (const char* category : { "PLAYER", "INVENTORY", "ENTITIES", "PLAYABLE_Z" })
        {
            EXPECT(integratedPlayerWorldHashes.categories.at(category)
                == sourcePlayerHashes.categories.at(category));
        }

        AutomatiaRuntimeGraph::Json integratedCapture;
        const bool integratedCaptureSucceeded =
            AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
            integrated.map(), "runtime-graph-map.lmp#runtime-graph-fixture", integrated.inventory(),
            integratedRootUid, integrated.nextEntityUid(), integrated.nextItemUid(),
            integratedCapture, error);
        // A detached CandidateMap's reconstructed Player is intentionally not
        // published through players[]. The registered-world capture API must
        // therefore reject it as an authoritative Player binding rather than
        // silently emitting a graph that omits the candidate-owned Player.
        EXPECT(!integratedCaptureSucceeded);
        EXPECT(error.find("no Player binding role owner") != std::string::npos);
        EXPECT(&map == activeMapBeforeIntegratedRestore);
        EXPECT(map.entities == activeEntityListBeforeIntegratedRestore);
        EXPECT(map.tiles == activeTilesBeforeIntegratedRestore);
        EXPECT(map.entities_map.size() == activeRegistrySizeBeforeIntegratedRestore);
        EXPECT(entity_uids == activeEntityAllocatorBeforeIntegratedRestore);
        EXPECT(itemuids == activeItemAllocatorBeforeIntegratedRestore);
        for (std::size_t playerIndex = 0; playerIndex < MAXPLAYERS; ++playerIndex)
        {
            EXPECT(players[playerIndex] == activePlayerPointersBeforeRestore[playerIndex]);
            EXPECT((players[playerIndex] ? players[playerIndex]->entity : nullptr)
                == activePlayerEntitiesBeforeRestore[playerIndex]);
        }
    }

    // A cursor at INT32_MAX is valid when every preserved UID is below it.
    // Reconstruction must find temporary identities in a free gap instead of
    // requiring an impossible temporary range above the saved high UID.
    const std::uint32_t ceilingRemappedUid =
        static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max()) - 1U;
    auto ceilingPayload = integratedPayload;
    bool remappedCeilingEntity = false;
    for (auto& entityRecord : ceilingPayload["entities"])
    {
        if (entityRecord.value("runtime_uid", 0U) == integratedAdditional2Uid)
        {
            entityRecord["runtime_uid"] = ceilingRemappedUid;
            remappedCeilingEntity = true;
            break;
        }
    }
    EXPECT(remappedCeilingEntity);
    auto remapUidReferences = [&](auto&& self,
        AutomatiaRuntimeGraph::Json& value, const std::uint32_t from,
        const std::uint32_t to, const bool uidList = false) -> void {
        if (value.is_object())
        {
            for (auto it = value.begin(); it != value.end(); ++it)
            {
                const bool referencesUids = uidList
                    || it.key().find("uid") != std::string::npos
                    || it.key() == "children" || it.key() == "bodypart_uids";
                self(self, it.value(), from, to, referencesUids);
            }
        }
        else if (value.is_array())
        {
            for (auto& element : value)
            {
                self(self, element, from, to, uidList);
            }
        }
        else if (uidList && value.is_number_unsigned()
            && value.get<std::uint64_t>() == from)
        {
            value = to;
        }
    };
    remapUidReferences(remapUidReferences, ceilingPayload,
        integratedAdditional2Uid, ceilingRemappedUid);
    ceilingPayload["allocators"]["entity_uids_next"] =
        static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max());
    auto ceilingRuntimeState = fullRuntimeState;
    ceilingRuntimeState["allocators"]["entity_uids_next"] =
        static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max());
    EXPECT(AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        ceilingPayload, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(error.empty());
    {
        AutomatiaDetachedWorld::CandidateMap ceilingCandidate(
            "runtime-graph-map.lmp#runtime-graph-fixture", 1, 1);
        const bool ceilingRestoreSucceeded = ceilingCandidate.restoreRuntimeGraph(
            ceilingPayload, ceilingRuntimeState,
            "runtime-graph-map.lmp#runtime-graph-fixture", error);
        EXPECT(ceilingRestoreSucceeded);
        if (!ceilingRestoreSucceeded)
        {
            std::cerr << "CandidateMap near-ceiling UID restore failed: "
                << error << '\n';
        }
        EXPECT(ceilingCandidate.nextEntityUid()
            == static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max()));
        const auto ceilingEntity = ceilingCandidate.map().entities_map.find(
            std::numeric_limits<Sint32>::max() - 1);
        EXPECT(ceilingEntity != ceilingCandidate.map().entities_map.end());
        if (ceilingEntity != ceilingCandidate.map().entities_map.end())
        {
            EXPECT(ceilingEntity->second != nullptr);
            EXPECT(ceilingEntity->second->element != nullptr);
            if (ceilingEntity->second && ceilingEntity->second->element)
            {
                EXPECT(static_cast<Entity*>(ceilingEntity->second->element)
                    ->getUID() == ceilingRemappedUid);
            }
        }
    }

    AutomatiaDetachedWorld::CandidateMap failedIntegrated(
        "runtime-graph-map.lmp#runtime-graph-fixture", 1, 1);
    failedIntegrated.setFailurePoint(
        AutomatiaDetachedConstructionFailurePoint::ItemListInsertion);
    EXPECT(!failedIntegrated.restoreRuntimeGraph(
        captured, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.map().tiles == nullptr);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(failedIntegrated.inventory().size == 0);
    EXPECT(failedIntegrated.map().entities_map.empty());
    EXPECT(failedIntegrated.nextEntityUid() == 1);
    EXPECT(failedIntegrated.nextItemUid() == 1);
    auto conflictingIntegratedPayload = captured;
    conflictingIntegratedPayload["inventory"]["owner_entity_uid"] = 999999;
    EXPECT(!failedIntegrated.restoreRuntimeGraph(
        conflictingIntegratedPayload, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.map().tiles == nullptr);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(failedIntegrated.inventory().size == 0);
    auto invalidIntegratedPlayer = integratedPayload;
    invalidIntegratedPlayer["player_bindings"][0]["entity_uid"] = 999999;
    EXPECT(!failedIntegrated.restoreRuntimeGraph(
        invalidIntegratedPlayer, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(players[0] == nullptr);
    EXPECT(failedIntegrated.playerState() == nullptr);
    auto mismatchedCanonicalPlayer = fullRuntimeState;
    mismatchedCanonicalPlayer["player"]["entity_uid"] = 999999;
    EXPECT(!failedIntegrated.restoreRuntimeGraph(integratedPayload,
        mismatchedCanonicalPlayer, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(failedIntegrated.playerState() == nullptr);
    auto invalidPlayerFloor = fullRuntimeState;
    invalidPlayerFloor["player"]["playable_floor"] = 123;
    EXPECT(!failedIntegrated.restoreRuntimeGraph(integratedPayload,
        invalidPlayerFloor, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(failedIntegrated.playerState() == nullptr);
    auto invalidPlayerHotbar = fullRuntimeState;
    invalidPlayerHotbar["player"]["normal_hotbar_item_uids"][0] = 999999;
    EXPECT(!failedIntegrated.restoreRuntimeGraph(integratedPayload,
        invalidPlayerHotbar, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(failedIntegrated.playerState() == nullptr);
    auto inconsistentPlayerHash = fullRuntimeState;
    inconsistentPlayerHash["canonical_hashes"]["PLAYER"] = "0x0000000000000000";
    EXPECT(!failedIntegrated.restoreRuntimeGraph(integratedPayload,
        inconsistentPlayerHash, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(failedIntegrated.playerState() == nullptr);
    auto mismatchedPlayerPosition = fullRuntimeState;
    mismatchedPlayerPosition["player"]["position"][0] = 999.0;
    EXPECT(!failedIntegrated.restoreRuntimeGraph(integratedPayload,
        mismatchedPlayerPosition, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    EXPECT(failedIntegrated.map().width == 0);
    EXPECT(failedIntegrated.entities().size == 0);
    EXPECT(failedIntegrated.playerState() == nullptr);
    EXPECT(&map == activeMapBeforeIntegratedRestore);
    EXPECT(map.entities == activeEntityListBeforeIntegratedRestore);
    EXPECT(map.tiles == activeTilesBeforeIntegratedRestore);
    EXPECT(map.entities_map.size() == activeRegistrySizeBeforeIntegratedRestore);
    EXPECT(entity_uids == activeEntityAllocatorBeforeIntegratedRestore);
    EXPECT(itemuids == activeItemAllocatorBeforeIntegratedRestore);

	AutomatiaDetachedWorld::CandidateMap restoredGeometry(
		"runtime-graph-map.lmp#runtime-graph-fixture", 1200, 2200);
	EXPECT(AutomatiaRuntimeGraph::reconstructCoreMapGeometry(
		captured["map_geometry"], restoredGeometry, error));
	EXPECT(error.empty());
	EXPECT(restoredGeometry.map().width == 4);
	EXPECT(restoredGeometry.map().height == 4);
	EXPECT(restoredGeometry.map().skybox == 7);
	EXPECT(std::string(restoredGeometry.map().name) == "runtime-graph-map");
	EXPECT(std::string(restoredGeometry.map().filename) == "runtime-graph-map.lmp");
	EXPECT(restoredGeometry.map().tiles[13] == fixtureTiles[13]);
	EXPECT(restoredGeometry.map().tileAttributes.at(3)
		== map_t::TILE_ATTRIBUTE_NODIG);
	const PlayableFloorData* restoredFloor =
		restoredGeometry.map().playableFloors.find(1);
	EXPECT(restoredFloor != nullptr);
	if (restoredFloor)
	{
		EXPECT(restoredFloor->tiles.size() == std::size(fixtureTiles));
		EXPECT(restoredFloor->tiles[5] == fixtureTiles[5] + 1000);
		EXPECT(restoredFloor->tileAttributes.at(5)
			== map_t::TILE_ATTRIBUTE_SLIPPERY);
	}
	Entity* candidateEntity = restoredGeometry.createEntity(731, false, error);
	EXPECT(candidateEntity != nullptr);
	Item* candidateItem = restoredGeometry.createItem(error);
	EXPECT(candidateItem != nullptr);
	EXPECT(restoredGeometry.validate(error));

	AutomatiaDetachedWorld::CandidateMap failedGeometry(
		"runtime-graph-map.lmp#runtime-graph-fixture", 1300, 2300);
	failedGeometry.setFailurePoint(
		AutomatiaDetachedConstructionFailurePoint::GeometryAllocation);
	EXPECT(!AutomatiaRuntimeGraph::reconstructCoreMapGeometry(
		captured["map_geometry"], failedGeometry, error));
	EXPECT(failedGeometry.map().width == 0);
	EXPECT(failedGeometry.map().height == 0);
	EXPECT(failedGeometry.map().tiles == nullptr);
	EXPECT(failedGeometry.entities().size == 0);
	AutomatiaDetachedWorld::CandidateMap corruptGeometry(
		"runtime-graph-corrupt-geometry", 1400, 2400);
	auto incompleteMapGeometry = captured["map_geometry"];
	incompleteMapGeometry["tiles"].erase(incompleteMapGeometry["tiles"].end() - 1);
	EXPECT(!AutomatiaRuntimeGraph::reconstructCoreMapGeometry(
		incompleteMapGeometry, corruptGeometry, error));
	EXPECT(corruptGeometry.map().width == 0);
	EXPECT(corruptGeometry.map().tiles == nullptr);

    auto missingGeometry = captured;
    missingGeometry.erase("map_geometry");
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        missingGeometry, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto truncatedGeometry = captured;
    truncatedGeometry["map_geometry"]["tiles"].erase(
        truncatedGeometry["map_geometry"]["tiles"].end() - 1);
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        truncatedGeometry, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto duplicateFloor = captured;
    duplicateFloor["map_geometry"]["playable_floors"].push_back(
        duplicateFloor["map_geometry"]["playable_floors"][0]);
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        duplicateFloor, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto truncatedExclusions = captured;
    truncatedExclusions["map_geometry"]["trap_exclusions"]["present"] = true;
    truncatedExclusions["map_geometry"]["trap_exclusions"]["values"] =
        AutomatiaRuntimeGraph::Json::array({true});
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        truncatedExclusions, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto noncanonicalAttributes = captured;
    noncanonicalAttributes["map_geometry"]["map_tile_attributes"] =
        AutomatiaRuntimeGraph::Json::array({{4, map_t::TILE_ATTRIBUTE_NODIG},
            {3, map_t::TILE_ATTRIBUTE_SLIPPERY}});
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        noncanonicalAttributes, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto unsupportedGeometryVersion = captured;
    unsupportedGeometryVersion["map_geometry"]["schema_version"] = 2;
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        unsupportedGeometryVersion, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto incompletePayload = captured;
    incompletePayload["complete"] = false;
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        incompletePayload, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto wrongInventoryOwner = captured;
    wrongInventoryOwner["inventory"]["owner_entity_uid"] = 9999;
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        wrongInventoryOwner, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(!error.empty());
    auto unsupportedVersion = captured;
    unsupportedVersion["schema_version"] = 8;
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        unsupportedVersion, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    auto duplicateUid = captured;
    duplicateUid["entities"][1]["runtime_uid"] =
        duplicateUid["entities"][0]["runtime_uid"];
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        duplicateUid, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    auto allocatorCollision = captured;
    allocatorCollision["allocators"]["entity_uids_next"] =
        captured["entities"][2]["runtime_uid"];
    EXPECT(!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        allocatorCollision, "runtime-graph-map.lmp#runtime-graph-fixture", error));
    EXPECT(entity_uids == validationEntityAllocator);
    EXPECT(itemuids == validationItemAllocator);

    // Retire the source objects after capture, then bind an empty target list
    // as the real engine map. Entity construction registers through the
    // engine's global map/WorldState ownership lookup, not an arbitrary map_t.
    const std::uint32_t sourceEntityAllocator = entity_uids;
    const std::uint32_t sourceItemAllocator = itemuids;
    const Uint32 rootUid = root->getUID();
    const Uint32 childUid = child->getUID();
    const Uint32 siblingUid = sibling->getUID();
    list_FreeAll(&sourceInventory);
    list_FreeAll(&sourceEntities);
    list_FreeAll(&entitiesdeleted);

    list_t restoredEntities{};
    list_t restoredInventory{};
    map.entities = &restoredEntities;
    entity_uids = 500;
    itemuids = 900;

    // Invalid identity must be rejected before mutation.
    auto duplicateIdentity = captured;
    duplicateIdentity["entities"][1]["runtime_uid"] =
        duplicateIdentity["entities"][0]["runtime_uid"];
    EXPECT(!AutomatiaRuntimeGraph::reconstructRegisteredObjectGraph(
        duplicateIdentity, "runtime-graph-map.lmp#runtime-graph-fixture", map,
        restoredEntities, restoredInventory, error));
    EXPECT(restoredEntities.size == 0);
    EXPECT(map.entities_map.empty());

    auto missingRelationship = captured;
    auto& missingRelationshipRecord = missingRelationship["entities"][0];
    const std::size_t missingRelationshipOrder =
        missingRelationshipRecord["children"].size()
        + missingRelationshipRecord["owned_spell_children"].size();
    missingRelationshipRecord["children"].push_back(9999);
    missingRelationshipRecord["child_orders"].push_back(missingRelationshipOrder);
    missingRelationshipRecord["child_layout"].push_back({
        {"kind", "entity_uid"}, {"order", missingRelationshipOrder}, {"uid", 9999}});
    EXPECT(!AutomatiaRuntimeGraph::reconstructRegisteredObjectGraph(
        missingRelationship, "runtime-graph-map.lmp#runtime-graph-fixture", map,
        restoredEntities, restoredInventory, error));
    EXPECT(restoredEntities.size == 0);
    EXPECT(map.entities_map.empty());
    auto inconsistentRelationship = captured;
    inconsistentRelationship["entities"][1]["parent_uid"] = 0;
    EXPECT(!AutomatiaRuntimeGraph::reconstructRegisteredObjectGraph(
        inconsistentRelationship, "runtime-graph-map.lmp#runtime-graph-fixture", map,
        restoredEntities, restoredInventory, error));
    EXPECT(restoredEntities.size == 0);
    EXPECT(map.entities_map.empty());
    EXPECT(!AutomatiaRuntimeGraph::reconstructRegisteredObjectGraph(
        captured, "different-map-instance", map,
        restoredEntities, restoredInventory, error));
    EXPECT(restoredEntities.size == 0);
    EXPECT(map.entities_map.empty());

    std::vector<Entity*> restored;
    EXPECT(AutomatiaRuntimeGraph::reconstructRegisteredObjectGraph(
        captured, "runtime-graph-map.lmp#runtime-graph-fixture", map,
        restoredEntities, restoredInventory, error, &restored));
    EXPECT(error.empty());
    EXPECT(restored.size() == 12);
    EXPECT(restoredEntities.size == 12);
    EXPECT(map.entities_map.size() == 12);
    EXPECT(restoredInventory.size == 1);
    EXPECT(entity_uids == sourceEntityAllocator);
    EXPECT(itemuids == sourceItemAllocator);

    std::unordered_map<Uint32, Entity*> byUid;
    for (Entity* entity : restored)
    {
        EXPECT(entity != nullptr);
        if (entity)
        {
            EXPECT(entity->mynode != nullptr);
            EXPECT(entity->mynode->list == &restoredEntities);
            EXPECT(map.entities_map.at(static_cast<Sint32>(entity->getUID()))
                == entity->mynode);
            byUid.emplace(entity->getUID(), entity);
        }
    }
    EXPECT(byUid.size() == 12);
    EXPECT(byUid.count(rootUid) == 1);
    EXPECT(byUid.count(childUid) == 1);
    EXPECT(byUid.count(siblingUid) == 1);
    if (byUid.count(rootUid) && byUid.count(childUid)
        && byUid.count(siblingUid) && byUid.count(integratedWeaponUid)
        && byUid.count(integratedArmUid) && byUid.count(integratedLeftHandUid)
        && byUid.count(integratedRightHandUid) && byUid.count(integratedShieldUid)
        && byUid.count(integratedAdditionalUid)
        && byUid.count(integratedArrowModelUid)
        && byUid.count(integratedRangefinderUid)
        && byUid.count(integratedAdditional2Uid))
    {
        Entity* restoredRoot = byUid.at(rootUid);
        Entity* restoredChild = byUid.at(childUid);
        Entity* restoredSibling = byUid.at(siblingUid);
        Entity* restoredWeapon = byUid.at(integratedWeaponUid);
        Entity* restoredArm = byUid.at(integratedArmUid);
        const node_t* preservedRootNode = restoredRoot->mynode;
        EXPECT(!restoredRoot->restoreRuntimeUID(restoredChild->getUID()));
        EXPECT(restoredRoot->getUID() == rootUid);
        EXPECT(restoredRoot->mynode == preservedRootNode);
        EXPECT(map.entities_map.at(static_cast<Sint32>(rootUid)) == preservedRootNode);
        EXPECT(restoredRoot->ticks == 579);
        EXPECT(restoredRoot->parent == 0);
        EXPECT(restoredChild->parent == restoredRoot->getUID());
        EXPECT(restoredSibling->parent == restoredRoot->getUID());
        EXPECT(restoredRoot->children.size == 3);
        const node_t* restoredRootChild = restoredRoot->children.first;
        EXPECT(restoredRootChild && restoredRootChild->element == restoredChild);
        restoredRootChild = restoredRootChild ? restoredRootChild->next : nullptr;
        EXPECT(restoredRootChild && restoredRootChild->element == restoredSibling);
        restoredRootChild = restoredRootChild ? restoredRootChild->next : nullptr;
        EXPECT(restoredRootChild && restoredRootChild->element == restoredWeapon);
        EXPECT(!restoredRootChild || restoredRootChild->next == nullptr);
        EXPECT(restoredWeapon->children.size == 0);
        EXPECT(restoredArm->children.size == 0);
        EXPECT(restoredRoot->x == static_cast<real_t>(rootUid) / 2);
        EXPECT(restoredRoot->y == static_cast<real_t>(rootUid) / 3);
        EXPECT(restoredRoot->z == static_cast<real_t>(rootUid) / 4);
        EXPECT(restoredRoot->skill[0] == static_cast<Sint32>(rootUid + 100));
        EXPECT(restoredRoot->fskill[0] == static_cast<real_t>(rootUid) / 7);
        EXPECT(restoredRoot->flags[0]);

        // The restored age is the pre-update value. Simulating one engine age
        // increment produces the same value as one source simulation update.
        restoredRoot->advanceSimulationAge();
        EXPECT(restoredRoot->ticks == 580);
        restoredRoot->ticks = 579;
    }

    Item* restoredItem = static_cast<Item*>(restoredInventory.first->element);
    EXPECT(restoredItem != nullptr);
    if (restoredItem)
    {
        EXPECT(restoredItem->node == restoredInventory.first);
        EXPECT(restoredItem->uid == 205);
        EXPECT(restoredItem->type == BRONZE_SWORD);
        EXPECT(restoredItem->status == EXCELLENT);
        EXPECT(restoredItem->beatitude == 1);
        EXPECT(restoredItem->count == 2);
        EXPECT(restoredItem->appearance == 0x12345678);
        EXPECT(restoredItem->identified);
        EXPECT(restoredItem->ownerUid == rootUid);
        EXPECT(restoredItem->interactNPCUid == siblingUid);
        EXPECT(restoredItem->itemSpecialShopConsumable);
    }

    AutomatiaRuntimeGraph::Json roundTripped;
    {
        Player reconstructedPlayer(0, false, Player::DetachedCandidateTag{});
        Entity* const reconstructedPlayerEntity = byUid.at(rootUid);
        EXPECT(reconstructedPlayer.attachDetachedCandidateEntity(
            reconstructedPlayerEntity));
        EXPECT(reconstructedPlayer.setWorldInstance("runtime-graph-map.lmp",
            "runtime-graph-fixture"));
        const auto& playerBinding = captured["player_bindings"][0];
        reconstructedPlayer.worldInstance.revision =
            playerBinding.at("world_revision").get<std::uint64_t>();
        reconstructedPlayer.bControlEnabled =
            playerBinding.at("control_enabled").get<bool>();
        reconstructedPlayer.was_connected_to_game =
            playerBinding.at("connected").get<bool>();
        reconstructedPlayer.bSplitscreen =
            playerBinding.at("splitscreen").get<bool>();
        reconstructedPlayer.player_last_x =
            playerBinding.at("last_x").get<real_t>();
        reconstructedPlayer.player_last_y =
            playerBinding.at("last_y").get<real_t>();
        cameravars_t reconstructedHudCamera{};
        EXPECT(AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
            reconstructedPlayer, playerBinding.at("hud_callback_state"), map,
            reconstructedHudCamera, error));
        EXPECT(error.empty());
        std::vector<const cameravars_t*> isolatedCameras(MAXPLAYERS, nullptr);
        isolatedCameras[0] = &reconstructedHudCamera;
        EXPECT(AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
            map, "runtime-graph-map.lmp#runtime-graph-fixture", restoredInventory,
            rootUid, entity_uids, itemuids, roundTripped, error,
            &reconstructedPlayer, nullptr, nullptr, nullptr, &isolatedCameras));
        EXPECT(error.empty());
        EXPECT(reconstructedPlayer.hud.weapon == byUid.at(integratedWeaponUid));
        EXPECT(reconstructedPlayer.hud.arm == byUid.at(integratedArmUid));
        EXPECT(reconstructedPlayer.hud.magicLeftHand
            == byUid.at(integratedLeftHandUid));
        EXPECT(reconstructedPlayer.hud.magicRightHand
            == byUid.at(integratedRightHandUid));
        EXPECT(reconstructedPlayer.hud.magicRangefinder
            == byUid.at(integratedRangefinderUid));
    }
    EXPECT(roundTripped == captured);
    const AutomatiaEvidence::Hashes restoredHashes =
        AutomatiaEvidence::hashSnapshot(
            makeRuntimeGraphEvidenceSnapshot(restoredEntities, restoredInventory));
    EXPECT(restoredHashes.categories.at("ENTITIES")
        == sourceHashes.categories.at("ENTITIES"));
    EXPECT(restoredHashes.categories.at("INVENTORY")
        == sourceHashes.categories.at("INVENTORY"));
    EXPECT(restoredHashes.categories.at("PLAYABLE_Z")
        == sourceHashes.categories.at("PLAYABLE_Z"));

    // Tear down the two independent graphs and drain production deferred
    // deletion markers, leaving the test fixture isolated.
    list_FreeAll(&restoredInventory);
    list_FreeAll(&restoredEntities);
    list_FreeAll(&entitiesdeleted);
    map.entities = nullptr;
    entity_uids = sourceEntityAllocator;
    itemuids = sourceItemAllocator;
	restoreMapGeometry();
    return true;
}

bool testDetachedCandidateConstructionIsolation()
{
    resetFixture();
    list_t activeEntities{};
    Sint32 activeTileValues[4 * 4 * MAPLAYERS]{};
    Sint32* const originalTiles = map.tiles;
    const Uint32 originalWidth = map.width;
    const Uint32 originalHeight = map.height;
    const Uint32 originalLayers = map.numLayers;
    map.tiles = activeTileValues;
    map.width = 4;
    map.height = 4;
    map.numLayers = MAPLAYERS;
    map_t* activeMap = &map;
    map.entities = &activeEntities;
    map.creatures = nullptr;
    map.worldUI = nullptr;
    entity_uids = 310;
    itemuids = 710;
    Entity* activeEntity = new Entity(740, 1, &activeEntities, nullptr);
    EXPECT(activeEntity != nullptr);
    if (!activeEntity)
    {
        map.entities = nullptr;
        return false;
    }
    activeEntity->mynode->deconstructor = &entityDeconstructor;
    const Uint32 activeUid = activeEntity->getUID();
    const Uint32 entityAllocatorBefore = entity_uids;
    const Uint32 itemAllocatorBefore = itemuids;
    const auto activeRegistryBefore = map.entities_map;
    const auto* activeTilesBefore = map.tiles;
    const Uint32 activeWidthBefore = map.width;
    const Uint32 activeHeightBefore = map.height;
    list_t* const activeCreaturesBefore = map.creatures;
    list_t* const activeWorldUIBefore = map.worldUI;
    const std::size_t deletionQueueBefore = entitiesdeleted.size;
    node_t* const deletionQueueFirstBefore = entitiesdeleted.first;
    node_t* const deletionQueueLastBefore = entitiesdeleted.last;
    const BaronyRNG::State rngBefore = local_rng.snapshot();
    Player* playerBindingsBefore[MAXPLAYERS]{};
    for (int i = 0; i < MAXPLAYERS; ++i)
    {
        playerBindingsBefore[i] = players[i];
    }

    auto activeWorldUnchanged = [&]()
    {
        EXPECT(&map == activeMap);
        EXPECT(map.entities == &activeEntities);
        EXPECT(map.tiles == activeTilesBefore);
        EXPECT(map.width == activeWidthBefore);
        EXPECT(map.height == activeHeightBefore);
        EXPECT(map.creatures == activeCreaturesBefore);
        EXPECT(map.worldUI == activeWorldUIBefore);
        EXPECT(activeEntities.size == 1);
        EXPECT(activeEntities.first != nullptr);
        EXPECT(activeEntities.first
            && activeEntities.first->element == activeEntity);
        EXPECT(activeEntity->getUID() == activeUid);
        EXPECT(map.entities_map == activeRegistryBefore);
        EXPECT(entity_uids == entityAllocatorBefore);
        EXPECT(itemuids == itemAllocatorBefore);
        EXPECT(entitiesdeleted.size == deletionQueueBefore);
        EXPECT(entitiesdeleted.first == deletionQueueFirstBefore);
        EXPECT(entitiesdeleted.last == deletionQueueLastBefore);
        const BaronyRNG::State rngAfter = local_rng.snapshot();
        EXPECT(rngAfter.seeded == rngBefore.seeded);
        EXPECT(rngAfter.seed_size == rngBefore.seed_size);
        EXPECT(rngAfter.i1 == rngBefore.i1);
        EXPECT(rngAfter.i2 == rngBefore.i2);
        EXPECT(rngAfter.seed == rngBefore.seed);
        EXPECT(rngAfter.buffer == rngBefore.buffer);
        EXPECT(rngAfter.bytes_read == rngBefore.bytes_read);
        for (int i = 0; i < MAXPLAYERS; ++i)
        {
            EXPECT(players[i] == playerBindingsBefore[i]);
        }
    };

    std::string error;
    {
        AutomatiaDetachedWorld::CandidateMap candidate(
            "isolated-candidate", 4000, 8000);
        EXPECT(candidate.initializeGeometry(8, 8, error));
        EXPECT(&candidate.map() != &map);
        EXPECT(candidate.map().entities != map.entities);
        EXPECT(candidate.map().tiles != map.tiles);
        EXPECT(candidate.map().playableFloors.hasFloor(DEFAULT_PLAYABLE_FLOOR));
        Entity* root = candidate.createEntity(741, false, error);
        Entity* child = candidate.createEntity(742, false, error);
        EXPECT(root != nullptr);
        EXPECT(child != nullptr);
        if (root && child)
        {
            root->ticks = 123;
            child->ticks = 456;
            child->parent = root->getUID();
            node_t* relation = list_AddNodeLast(&root->children);
            EXPECT(relation != nullptr);
            if (relation)
            {
                relation->element = child;
                relation->deconstructor = &emptyDeconstructor;
                relation->size = sizeof(Entity*);
            }
        }
        Item* item = candidate.createItem(error);
        EXPECT(item != nullptr);
        if (item)
        {
            item->uid = 8000;
            item->ownerUid = root ? root->getUID() : 0;
            item->type = BRONZE_SWORD;
        }
        EXPECT(candidate.validate(error));
        EXPECT(error.empty());
        EXPECT(candidate.entities().size == 2);
        EXPECT(candidate.inventory().size == 1);
        EXPECT(candidate.nextEntityUid() == 4002);
        EXPECT(candidate.nextItemUid() == 8001);
        activeWorldUnchanged();
    }
    activeWorldUnchanged();

    const AutomatiaDetachedConstructionFailurePoint failuresToExercise[] = {
        AutomatiaDetachedConstructionFailurePoint::GeometryAllocation,
        AutomatiaDetachedConstructionFailurePoint::EntityListInsertion,
        AutomatiaDetachedConstructionFailurePoint::EntityUidAllocation,
        AutomatiaDetachedConstructionFailurePoint::EntityRegistryInsertion,
        AutomatiaDetachedConstructionFailurePoint::ItemAllocation,
        AutomatiaDetachedConstructionFailurePoint::ItemListInsertion
    };
    for (const auto failurePoint : failuresToExercise)
    {
        {
            AutomatiaDetachedWorld::CandidateMap candidate(
                "failure-candidate", 9000, 10000);
            candidate.setFailurePoint(failurePoint);
            const bool geometryReady = candidate.initializeGeometry(4, 4, error);
            if (failurePoint == AutomatiaDetachedConstructionFailurePoint::GeometryAllocation)
            {
                EXPECT(!geometryReady);
                EXPECT(!error.empty());
            }
            else
            {
                EXPECT(geometryReady);
                if (failurePoint == AutomatiaDetachedConstructionFailurePoint::ItemAllocation
                    || failurePoint == AutomatiaDetachedConstructionFailurePoint::ItemListInsertion)
                {
                    Entity* entity = candidate.createEntity(743, false, error);
                    EXPECT(entity != nullptr);
                    Item* failedItem = candidate.createItem(error);
                    EXPECT(failedItem == nullptr);
                    EXPECT(!error.empty());
                    EXPECT(candidate.inventory().size == 0);
                }
                else
                {
                    Entity* failedEntity = candidate.createEntity(744, false, error);
                    EXPECT(failedEntity == nullptr);
                    EXPECT(!error.empty());
                    EXPECT(candidate.entities().size == 0);
                    EXPECT(candidate.map().entities_map.empty());
                }
                // Failed staging leaves a valid disposable candidate.
                EXPECT(candidate.validate(error));
                EXPECT(error.empty());
            }
            activeWorldUnchanged();
        }
        // Confirm cleanup itself did not touch the live map, allocators, RNG,
        // player bindings, or deferred-deletion queue.
        activeWorldUnchanged();
    }

    list_FreeAll(&activeEntities);
    list_FreeAll(&entitiesdeleted);
    map.entities = nullptr;
    map.entities_map.clear();
    map.tiles = originalTiles;
    map.width = originalWidth;
    map.height = originalHeight;
    map.numLayers = originalLayers;
    entity_uids = 310;
    itemuids = 710;
    return true;
}

bool testPreparedMapActivationPublication()
{
	map_t activeMap{};
	map_t detachedMap{};
	std::unordered_map<const map_t*, std::string> registry;
	registry.emplace(&activeMap, "active#world");
	registry.emplace(&detachedMap, "room#candidate");
	std::string activeIdentity = "active#world";
	AutomatiaWorldStateStorage::PreparedMapActivationPublication publication;
	std::string error;
	EXPECT(publication.prepare(
		registry, &activeMap, &detachedMap,
		"active#world", "room#candidate", error));
	EXPECT(publication.ready());
	EXPECT(publication.readyForCommit(activeIdentity));
	EXPECT(registry.at(&activeMap) == "active#world");
	EXPECT(registry.at(&detachedMap) == "room#candidate");
	EXPECT(activeIdentity == "active#world");

	registry.at(&activeMap) = "changed#active";
	EXPECT(!publication.readyForCommit(activeIdentity));
	registry.at(&activeMap) = "active#world";
	registry.at(&detachedMap) = "changed#candidate";
	EXPECT(!publication.readyForCommit(activeIdentity));
	registry.at(&detachedMap) = "room#candidate";
	registry.erase(&detachedMap);
	EXPECT(!publication.readyForCommit(activeIdentity));
	registry.emplace(&detachedMap, "room#candidate");
	activeIdentity = "changed#world";
	EXPECT(!publication.readyForCommit(activeIdentity));
	activeIdentity = "active#world";
	registry.reserve(128);
	EXPECT(publication.readyForCommit(activeIdentity));

	publication.commit(activeIdentity);
	EXPECT(!publication.ready());
	EXPECT(!publication.readyForCommit(activeIdentity));
	EXPECT(registry.at(&activeMap) == "room#candidate");
	EXPECT(registry.at(&detachedMap) == "active#world");
	EXPECT(activeIdentity == "room#candidate");

	// A stale/mismatched identity fails during preparation and cannot alter
	// either registry entry or the active identity.
	AutomatiaWorldStateStorage::PreparedMapActivationPublication rejected;
	EXPECT(!rejected.prepare(
		registry, &activeMap, &detachedMap,
		"wrong#identity", "active#world", error));
	EXPECT(!rejected.ready());
	EXPECT(registry.at(&activeMap) == "room#candidate");
	EXPECT(registry.at(&detachedMap) == "active#world");
	EXPECT(activeIdentity == "room#candidate");
	return true;
}

bool testPreparedWorldActivationTileIndex()
{
    resetFixture();
    std::string error;
    AutomatiaDetachedWorld::CandidateMap active("active-fixture", 2000, 3000);
    AutomatiaDetachedWorld::CandidateMap candidate("candidate-fixture", 4000, 5000);
    EXPECT(active.initializeGeometry(8, 8, error));
    EXPECT(candidate.initializeGeometry(8, 8, error));
    Entity* activeEntity = active.createEntity(751, false, error);
    Entity* candidateFirst = candidate.createEntity(752, false, error);
    Entity* candidateSecond = candidate.createEntity(753, false, error);
    EXPECT(activeEntity != nullptr);
    EXPECT(candidateFirst != nullptr);
    EXPECT(candidateSecond != nullptr);
    if (!activeEntity || !candidateFirst || !candidateSecond)
    {
        return false;
    }
    activeEntity->x = 16;
    activeEntity->y = 32;
    candidateFirst->x = 48;
    candidateFirst->y = 64;
    candidateSecond->x = 80;
    candidateSecond->y = 96;

    auto activeIndex = std::make_unique<TileEntityListHandler>();
    node_t* const originalActiveTileNode = activeIndex->addEntity(*activeEntity);
    EXPECT(originalActiveTileNode != nullptr);
    EXPECT(activeEntity->myTileListNode == originalActiveTileNode);
    EXPECT(candidateFirst->myTileListNode == nullptr);
    EXPECT(candidateSecond->myTileListNode == nullptr);

    {
        PreparedWorldActivationPlan plan;
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(error.empty());
        EXPECT(plan.tileIndexReady());
        EXPECT(!plan.completeForWorldPublication());
        EXPECT(activeEntity->myTileListNode == originalActiveTileNode);
        EXPECT(originalActiveTileNode->list == activeIndex->getTileList(1, 2));
        EXPECT(candidateFirst->myTileListNode != nullptr);
        EXPECT(candidateSecond->myTileListNode != nullptr);
        // Discarding the plan unlinks only its candidate nodes.
    }
    EXPECT(candidateFirst->myTileListNode == nullptr);
    EXPECT(candidateSecond->myTileListNode == nullptr);
    EXPECT(activeEntity->myTileListNode == originalActiveTileNode);
    EXPECT(originalActiveTileNode->list == activeIndex->getTileList(1, 2));

    const PreparedWorldActivationPlan::FailurePoint failuresToExercise[] = {
        PreparedWorldActivationPlan::FailurePoint::HandlerAllocation,
        PreparedWorldActivationPlan::FailurePoint::EntityInsertion
    };
    for (const auto failure : failuresToExercise)
    {
        PreparedWorldActivationPlan plan;
        plan.setFailurePoint(failure);
        EXPECT(!plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(!error.empty());
        EXPECT(!plan.tileIndexReady());
        EXPECT(candidateFirst->myTileListNode == nullptr);
        EXPECT(candidateSecond->myTileListNode == nullptr);
        EXPECT(activeEntity->myTileListNode == originalActiveTileNode);
        EXPECT(originalActiveTileNode->list == activeIndex->getTileList(1, 2));
    }

    // An invalid placement fails during detached preparation, after the first
    // candidate entity was indexed; the plan must unlink that partial index.
    candidateSecond->x = 5000;
    {
        PreparedWorldActivationPlan plan;
        EXPECT(!plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(!error.empty());
        EXPECT(candidateFirst->myTileListNode == nullptr);
        EXPECT(candidateSecond->myTileListNode == nullptr);
        EXPECT(activeEntity->myTileListNode == originalActiveTileNode);
    }
    candidateSecond->x = 80;

    {
        PreparedWorldActivationPlan plan;
        EXPECT(plan.prepareDetachedCandidate(candidate, active.map(), error));
        EXPECT(plan.tileIndexReady());
        // A nonempty destination is never overwritten by the plan.
        plan.publishTileIndex(*activeIndex, candidate.map());
        EXPECT(plan.tileIndexReady());
        EXPECT(activeEntity->myTileListNode == originalActiveTileNode);
        EXPECT(candidateFirst->myTileListNode != nullptr);
        EXPECT(candidateSecond->myTileListNode != nullptr);

        // Mirror the production transition: clear old back-pointers/index,
        // then swap the already-built buckets into the empty engine handler.
        activeEntity->myTileListNode = nullptr;
        activeIndex->emptyGridEntities();
        EXPECT(activeIndex->isEmpty());
        plan.publishTileIndex(*activeIndex, candidate.map());
        EXPECT(!plan.tileIndexReady());
        EXPECT(activeIndex->getTileList(3, 4) != nullptr);
        EXPECT(activeIndex->getTileList(5, 6) != nullptr);
        EXPECT(candidateFirst->myTileListNode != nullptr);
        EXPECT(candidateSecond->myTileListNode != nullptr);
        EXPECT(candidateFirst->myTileListNode->list == activeIndex->getTileList(3, 4));
        EXPECT(candidateSecond->myTileListNode->list == activeIndex->getTileList(5, 6));
    }

    candidateFirst->myTileListNode = nullptr;
    candidateSecond->myTileListNode = nullptr;
    activeIndex->emptyGridEntities();
    EXPECT(activeIndex->isEmpty());
    list_FreeAll(&entitiesdeleted);
    return true;
}

void testProductionMapActivationMetadataSwap()
{
    map_t active{};
    map_t destination{};
    active.roomGroups.count = 1;
    active.roomGroups.entries[0].id = 11;
    active.proceduralRoom.enabled = 1;
    active.proceduralRoom.weight = 17;
    destination.roomGroups.count = 1;
    destination.roomGroups.entries[0].id = 23;
    destination.proceduralRoom.enabled = 1;
    destination.proceduralRoom.weight = 79;

    AutomatiaWorldStateStorage::swapLoadedMapStateForTesting(active, destination);
    EXPECT(active.roomGroups.count == 1);
    EXPECT(active.roomGroups.entries[0].id == 23);
    EXPECT(active.proceduralRoom.weight == 79);
    EXPECT(destination.roomGroups.entries[0].id == 11);
    EXPECT(destination.proceduralRoom.weight == 17);
    AutomatiaWorldStateStorage::swapLoadedMapStateForTesting(active, destination);
    EXPECT(active.roomGroups.entries[0].id == 11);
    EXPECT(active.proceduralRoom.weight == 17);
}

void testPreparedMapRegistryNodeTransfer()
{
	map_t activeMap{};
	map_t detachedMap{};
	map_t returnMap{};
	map_t collisionMap{};
	using Registry = AutomatiaWorldStateStorage::PreparedMapRegistryNodeTransfer::Registry;
	Registry loadedMaps;
	loadedMaps.emplace(&activeMap, "instance.source");
	loadedMaps.emplace(&detachedMap, "instance.candidate");
	loadedMaps.emplace(&collisionMap, "instance.collision");
	std::string activeIdentity = "instance.source";
	std::string error;

	AutomatiaWorldStateStorage::PreparedMapActivationPublication publication;
	EXPECT(publication.prepare(loadedMaps, &activeMap, &detachedMap,
		"instance.source", "instance.candidate", error));
	EXPECT(publication.ready());
	const std::size_t originalBucketCount = loadedMaps.bucket_count();
	// Force the node-transfer preparation to rehash after the publication token
	// has retained pointers to its mapped strings. The standard preserves those
	// references across rehash, and the real commit must still swap them safely.
	loadedMaps.max_load_factor(0.01f);
	AutomatiaWorldStateStorage::PreparedMapRegistryNodeTransfer transfer;
	EXPECT(transfer.prepare(loadedMaps, &detachedMap, &returnMap,
		"instance.candidate", error));
	EXPECT(transfer.ready());
	EXPECT(loadedMaps.bucket_count() > originalBucketCount);

	publication.commit(activeIdentity);
	EXPECT(activeIdentity == "instance.candidate");
	EXPECT(loadedMaps.at(&activeMap) == "instance.candidate");
	EXPECT(loadedMaps.at(&detachedMap) == "instance.source");
	transfer.commit();
	EXPECT(!transfer.ready());
	EXPECT(loadedMaps.find(&detachedMap) == loadedMaps.end());
	EXPECT(loadedMaps.at(&returnMap) == "instance.source");
	EXPECT(loadedMaps.at(&activeMap) == "instance.candidate");
	EXPECT(loadedMaps.at(&collisionMap) == "instance.collision");

	const std::size_t sizeBeforeRejectedPrepare = loadedMaps.size();
	EXPECT(!transfer.prepare(loadedMaps, &activeMap, &collisionMap,
		"instance.wrong", error));
	EXPECT(!transfer.ready());
	EXPECT(!error.empty());
	EXPECT(!transfer.prepare(loadedMaps, &activeMap, &collisionMap,
		"instance.candidate", error));
	EXPECT(!transfer.ready());
	EXPECT(!error.empty());
	EXPECT(!transfer.prepare(loadedMaps, &detachedMap, &returnMap,
		"instance.source", error));
	EXPECT(!transfer.ready());
	EXPECT(!error.empty());
	EXPECT(loadedMaps.size() == sizeBeforeRejectedPrepare);
	EXPECT(loadedMaps.at(&activeMap) == "instance.candidate");
	EXPECT(loadedMaps.at(&returnMap) == "instance.source");
	EXPECT(loadedMaps.at(&collisionMap) == "instance.collision");
}

void testMapExclusionStorageCleanupIsIdempotent()
{
	map_t fixture{};
	fixture.trapexcludelocations = static_cast<bool*>(std::malloc(sizeof(bool)));
	fixture.monsterexcludelocations = static_cast<bool*>(std::malloc(sizeof(bool)));
	fixture.lootexcludelocations = static_cast<bool*>(std::malloc(sizeof(bool)));
	EXPECT(fixture.trapexcludelocations != nullptr);
	EXPECT(fixture.monsterexcludelocations != nullptr);
	EXPECT(fixture.lootexcludelocations != nullptr);

	AutomatiaWorldStateStorage::freeMapExclusionStorage(fixture);
	EXPECT(fixture.trapexcludelocations == nullptr);
	EXPECT(fixture.monsterexcludelocations == nullptr);
	EXPECT(fixture.lootexcludelocations == nullptr);

	AutomatiaWorldStateStorage::freeMapExclusionStorage(fixture);
	EXPECT(fixture.trapexcludelocations == nullptr);
	EXPECT(fixture.monsterexcludelocations == nullptr);
	EXPECT(fixture.lootexcludelocations == nullptr);
}
}

int main()
{
    testPlayerStatResolutionContract();
    testProductionEntityDestructorAndQueueDrain();
    testProductionPlayerActivationBindingAndOwnership();
    testUnlinkedInitializationEntitiesDoNotCreateTombstones();
    testProductionInitializationDestructionCallsiteFingerprints();
    testBoundedPointerFreeSamplesAndPhaseCounts();
    testDetachedStorageTeardownWithPreexistingMarker();
    testProductionRuntimeGraphCaptureAndReconstruction();
    testDetachedCandidateConstructionIsolation();
    testPreparedMapActivationPublication();
    testPreparedWorldActivationTileIndex();
    testProductionMapActivationMetadataSwap();
    testPreparedMapRegistryNodeTransfer();
    testMapExclusionStorageCleanupIsIdempotent();
    testSharedSentinelRegistryOwnership();
    if (failures)
    {
        return 1;
    }
    std::cout << "Production entity deletion and bounded diagnostics tests passed.\n";
    return 0;
}
