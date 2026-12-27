#include "automatia_evidence.hpp"

#include <algorithm>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#undef assert
#define assert(expression) do { \
	if (!(expression)) { \
		std::fprintf(stderr, "assertion failed at %s:%d: %s\n", \
			__FILE__, __LINE__, #expression); \
		std::abort(); \
	} \
} while (false)

using namespace AutomatiaEvidence;

static Snapshot makeSnapshot()
{
	Snapshot snapshot;
	snapshot.tick = 100;
	snapshot.map = "start.lmp";
	snapshot.mapInstance = "start.lmp#world";
	snapshot.level = 0;
	snapshot.mapSeed = 77;
	snapshot.player.x = 10.0;
	snapshot.player.y = 20.0;
	snapshot.player.z = 1.0;
	snapshot.player.hp = 85;
	snapshot.player.mp = 12;
	snapshot.player.playableFloor = 1;
	snapshot.player.authoredMapLayer = 2;
	snapshot.player.effects = {1, 0, 3};
	snapshot.player.runtimeStat.complete = true;
	snapshot.player.runtimeStat.gold = 27;
	snapshot.player.runtimeStat.attributes["origin"] = "fixture";
	ActiveSpellState activeSpell;
	activeSpell.id = 4;
	activeSpell.internalName = "SPELL_SLOW";
	activeSpell.difficulty = 2;
	SpellElementState spellElement;
	spellElement.internalName = "SLOW";
	spellElement.elementId = 0;
	spellElement.duration = 37;
	spellElement.elements.push_back(SpellElementState{});
	spellElement.elements.back().internalName = "SLOW_CHILD";
	activeSpell.elements.push_back(std::move(spellElement));
	snapshot.player.runtimeStat.activeSpells.push_back(std::move(activeSpell));
	snapshot.player.inventory.push_back({"core:potion", 4, 1, 0, 2, 9, 3, 1, 0, true});
	snapshot.player.inventory.back().ownerUid = 17;
	snapshot.entities.push_back({42, 7, "monster", 111, 1, 2, 4, 3.0, 4.0, 1.0});
	snapshot.entities.push_back({43, 8, "chest", 74, 1, 2, 8, 5.0, 6.0, 1.0});
	snapshot.playableZFeatures = {"floor:1", "layer:2", "stairs:7->8"};
	snapshot.gameplayTimers = {{"completion", 33}, {"door:7", 4}};
	RngState rng;
	rng.name = "local";
	rng.seeded = true;
	rng.seedSize = 4;
	rng.index1 = 2;
	rng.index2 = 7;
	rng.bytesRead = 99;
	rng.seed[0] = 1;
	rng.buffer[0] = 2;
	snapshot.rng.push_back(rng);
	return snapshot;
}

int main()
{
	Snapshot first = makeSnapshot();
	Snapshot second = makeSnapshot();
	const Hashes firstHashes = hashSnapshot(first);
	const Hashes secondHashes = hashSnapshot(second);
	assert(firstHashes.root == secondHashes.root);
	assert(firstHashes.categories == secondHashes.categories);
	const Json canonicalProjection = canonicalDiagnosticsToJson(
		first, SnapshotPhase::POST_SIMULATION);
	assert(canonicalProjection.at("schema_version")
		== CANONICAL_DIAGNOSTICS_VERSION);
	assert(canonicalProjection.at("hash_version") == HASH_VERSION);
	assert(canonicalProjection.at("field_contract").contains("PLAYER_RUNTIME"));
	assert(canonicalProjection.at("tick") == first.tick);
	assert(canonicalProjection.at("phase") == "post_simulation");
	assert(canonicalProjection.at("complete") == true);
	assert(canonicalProjection.at("entities").size() == first.entities.size());
	assert(canonicalProjection.at("counts").at("inventory_entries").at("total") == 1);
	assert(canonicalProjection.at("inventory").size() == 1);
	assert(canonicalProjection.at("inventory")[0].at("uid")
		== first.player.inventory[0].uid);
	assert(canonicalProjection.at("rng").size() == 1);
	assert(canonicalProjection.at("rng")[0].at("index1")
		== first.rng[0].index1);
	assert(canonicalProjection.at("rng")[0].at("seed_bytes_hex").get<std::string>().size()
		== first.rng[0].seed.size() * 2);
	assert(canonicalProjection.at("rng")[0].at("buffer_bytes_hex").get<std::string>().size()
		== first.rng[0].buffer.size() * 2);
	assert(canonicalProjection.at("playable_z").at("entities").size()
		== first.entities.size());
	Snapshot privateText = first;
	privateText.entities[0].text = "diagnostic-secret-not-exported";
	privateText.entities[0].textOriginalSize = privateText.entities[0].text.size();
	const Json privateTextProjection = canonicalDiagnosticsToJson(
		privateText, SnapshotPhase::POST_SIMULATION);
	assert(privateTextProjection.dump().find("diagnostic-secret-not-exported")
		== std::string::npos);
	assert(privateTextProjection.at("entities")[0].contains("text_fnv1a64"));
	privateText.entities[0].textCaptureTruncated = true;
	privateText.entities[0].textOriginalSize = 300;
	const Json truncatedTextProjection = canonicalDiagnosticsToJson(
		privateText, SnapshotPhase::POST_SIMULATION);
	assert(truncatedTextProjection.at("complete") == false);
	assert(truncatedTextProjection.at("truncated").at("entity_field") == true);
	Snapshot reorderedProjectionInput = first;
	std::reverse(reorderedProjectionInput.entities.begin(),
		reorderedProjectionInput.entities.end());
	std::reverse(reorderedProjectionInput.player.inventory.begin(),
		reorderedProjectionInput.player.inventory.end());
	std::reverse(reorderedProjectionInput.rng.begin(), reorderedProjectionInput.rng.end());
	std::reverse(reorderedProjectionInput.playableZFeatures.begin(),
		reorderedProjectionInput.playableZFeatures.end());
	assert(canonicalDiagnosticsToJson(reorderedProjectionInput,
		SnapshotPhase::POST_SIMULATION) == canonicalProjection);

	Snapshot oversizedProjection = first;
	for (std::uint32_t index = 0; index < 130; ++index)
	{
		EntityState entity = first.entities.front();
		entity.uid += 1000 + index;
		entity.persistentId = 0;
		oversizedProjection.entities.push_back(entity);
		InventoryState item = first.player.inventory.front();
		item.uid += 1000 + index;
		oversizedProjection.player.inventory.push_back(item);
		RngState stream = first.rng.front();
		stream.name = "stream:" + std::to_string(index + 1);
		oversizedProjection.rng.push_back(stream);
	}
	for (std::size_t index = 0; index < 513; ++index)
	{
		oversizedProjection.playableZFeatures.push_back(
			"feature:" + std::to_string(index));
	}
	const Json boundedProjection = canonicalDiagnosticsToJson(
		oversizedProjection, SnapshotPhase::CHECKPOINT_RESTORE);
	assert(boundedProjection.at("complete") == false);
	assert(boundedProjection.at("phase") == "checkpoint_restore");
	assert(boundedProjection.at("truncated").at("entities") == true);
	assert(boundedProjection.at("truncated").at("inventory_entries") == true);
	assert(boundedProjection.at("truncated").at("rng_streams") == true);
	assert(boundedProjection.at("truncated").at("playable_z_features") == true);
	assert(boundedProjection.at("counts").at("entities").at("omitted") > 0);

	Snapshot changedEntity = first;
	changedEntity.entities[0].x += 1.0;
	const Hashes changedEntityHashes = hashSnapshot(changedEntity);
	assert(changedEntityHashes.categories.at("ENTITIES")
		!= firstHashes.categories.at("ENTITIES"));
	const Json changedEntityProjection = canonicalDiagnosticsToJson(
		changedEntity, SnapshotPhase::POST_SIMULATION);
	assert(changedEntityProjection.at("entities")[0].at("position")[0].at("value")
		== changedEntity.entities[0].x);

	Snapshot projectedMonster = first;
	auto& monsterStat = projectedMonster.entities[0].nonPlayerStat;
	monsterStat.present = true;
	monsterStat.source = "entity_child";
	monsterStat.type = 3;
	monsterStat.name = "private-monster-name";
	monsterStat.customDialogueId = "private-dialogue-id";
	monsterStat.hp = 34;
	monsterStat.maxHp = 55;
	monsterStat.effects = {0, 2, 1};
	monsterStat.effectTimers = {0, 9, 4};
	monsterStat.editorItems = {1, 0, 2, 7};
	monsterStat.editorItemStableIds = {
		"private-editor-template-id", ""
	};
	monsterStat.levelStatBonuses = {-1, 6, 2};
	monsterStat.levelStatTimers = {0, 17, 29, 43};
	monsterStat.followerUidsCaptureValid = true;
	monsterStat.followerUids = {71, 72};
	monsterStat.rangedAccuracyLastTarget = 71;
	monsterStat.rangedAccuracy = 45.5;
	monsterStat.rangedAccuracyLastTick = 128;
	monsterStat.itemLastDegradeTicks = {{8, 42}, {3, 17}};
	monsterStat.itemLastDegradeTicksCaptureValid = true;
	monsterStat.monsterSoundObservationAvailable = true;
	monsterStat.monsterSoundHandlePresent = true;
	monsterStat.monsterSoundPlaying = true;
	monsterStat.ownedItemsCaptureValid = true;
	monsterStat.inventoryItemCount = 2;
	monsterStat.voidChestItemCount = 1;
	InventoryState monsterInventoryItem;
	monsterInventoryItem.type = 41;
	monsterInventoryItem.status = 3;
	monsterInventoryItem.count = 2;
	monsterInventoryItem.uid = 101;
	monsterInventoryItem.ownerUid = 71;
	monsterInventoryItem.droppable = false;
	InventoryState secondMonsterInventoryItem = monsterInventoryItem;
	secondMonsterInventoryItem.uid = 102;
	secondMonsterInventoryItem.x = 4;
	InventoryState monsterChestItem = monsterInventoryItem;
	monsterChestItem.uid = 201;
	monsterChestItem.type = 52;
	InventoryState detachedMonsterEquipment = monsterInventoryItem;
	detachedMonsterEquipment.uid = 301;
	detachedMonsterEquipment.type = 63;
	monsterStat.inventory = {monsterInventoryItem, secondMonsterInventoryItem};
	monsterStat.voidChestInventory = {monsterChestItem};
	monsterStat.detachedEquipment = {detachedMonsterEquipment};
	monsterStat.equipmentBindings[0] = {
		NonPlayerItemContainer::INVENTORY, 1};
	monsterStat.equipmentBindings[4] = {
		NonPlayerItemContainer::DETACHED_EQUIPMENT, 0};
	monsterStat.equipmentBindings[5] = {
		NonPlayerItemContainer::DETACHED_EQUIPMENT, 0};
	monsterStat.equipmentBindings[9] = {
		NonPlayerItemContainer::VOID_CHEST, 0};
	monsterStat.attributes["private-key"] = "private-attribute-value";
	monsterStat.activeSpellCount = 1;
	monsterStat.activeSpellsCaptureValid = true;
	ActiveSpellState monsterActiveSpell;
	monsterActiveSpell.id = 4;
	monsterActiveSpell.internalName = "SPELL_SLOW";
	monsterActiveSpell.casterUid = 73;
	monsterActiveSpell.lifeTime = 23;
	SpellElementState monsterActiveSpellElement;
	monsterActiveSpellElement.internalName = "SLOW";
	monsterActiveSpellElement.elementId = 0;
	monsterActiveSpellElement.duration = 37;
	monsterActiveSpell.elements.push_back(monsterActiveSpellElement);
	monsterStat.activeSpells.push_back(monsterActiveSpell);
	monsterStat.lootbagsCaptureValid = true;
	monsterStat.lootbagCount = 2;
	monsterStat.lootbagItemCount = 3;
	LootbagState firstMonsterLootbag;
	firstMonsterLootbag.key = 19;
	firstMonsterLootbag.spawnX = 12;
	firstMonsterLootbag.spawnY = -4;
	firstMonsterLootbag.spawnedOnGround = true;
	firstMonsterLootbag.items = {monsterInventoryItem, secondMonsterInventoryItem};
	firstMonsterLootbag.items[0].stableId = "private-lootbag-template-id";
	firstMonsterLootbag.items[0].interactNpcUid = 733;
	LootbagState secondMonsterLootbag;
	secondMonsterLootbag.key = 27;
	secondMonsterLootbag.spawnX = -8;
	secondMonsterLootbag.spawnY = 23;
	secondMonsterLootbag.looted = true;
	secondMonsterLootbag.items = {monsterChestItem};
	monsterStat.lootbags = {firstMonsterLootbag, secondMonsterLootbag};
	assert(hashSnapshot(projectedMonster, 5).categories.at("ENTITIES")
		== hashSnapshot(first, 5).categories.at("ENTITIES"));
	Snapshot legacyV6Monster = projectedMonster;
	legacyV6Monster.entities[0].nonPlayerStat.editorItems.clear();
	legacyV6Monster.entities[0].nonPlayerStat.editorItemStableIds.clear();
	legacyV6Monster.entities[0].nonPlayerStat.editorTemplatesTruncated = false;
	assert(hashSnapshot(projectedMonster, 6).categories.at("ENTITIES")
		== hashSnapshot(legacyV6Monster, 6).categories.at("ENTITIES"));
	const Hashes projectedMonsterHashes = hashSnapshot(projectedMonster);
	assert(projectedMonsterHashes.categories.at("ENTITIES")
		!= firstHashes.categories.at("ENTITIES"));
	Snapshot changedMonsterStat = projectedMonster;
	const auto assertLootbagChangeIsV13Only = [&projectedMonster](const Snapshot& changed)
	{
		assert(hashSnapshot(changed, 13).categories.at("ENTITIES")
			!= hashSnapshot(projectedMonster, 13).categories.at("ENTITIES"));
		for (std::uint32_t version = 1; version <= 12; ++version)
		{
			assert(hashSnapshot(changed, version).categories.at("ENTITIES")
				== hashSnapshot(projectedMonster, version).categories.at("ENTITIES"));
		}
	};
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].key++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].spawnX++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].spawnY++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].spawnedOnGround = false;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].looted = true;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].items[0].uid++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].items[0].ownerUid++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].items[0].interactNpcUid++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbagsCaptureValid = false;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbagsCaptureTruncated = true;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbagCount++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.lootbagItemCount++;
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	std::reverse(changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].items.begin(),
		changedMonsterStat.entities[0].nonPlayerStat.lootbags[0].items.end());
	assertLootbagChangeIsV13Only(changedMonsterStat);
	changedMonsterStat = projectedMonster;
	std::reverse(changedMonsterStat.entities[0].nonPlayerStat.lootbags.begin(),
		changedMonsterStat.entities[0].nonPlayerStat.lootbags.end());
	assert(hashSnapshot(changedMonsterStat, 13).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 13).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.levelStatBonuses[1]++;
	assert(hashSnapshot(changedMonsterStat, 14).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 13).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 13).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.levelStatTimers[2]++;
	assert(hashSnapshot(changedMonsterStat, 14).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 13).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 13).categories.at("ENTITIES"));
	for (std::uint32_t version = 1; version <= 13; ++version)
	{
		assert(hashSnapshot(changedMonsterStat, version).categories.at("ENTITIES")
			== hashSnapshot(projectedMonster, version).categories.at("ENTITIES"));
	}
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.activeSpells[0].lifeTime++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 12).categories.at("ENTITIES")
		!= hashSnapshot(projectedMonster, 12).categories.at("ENTITIES"));
	for (std::uint32_t version = 1; version <= 11; ++version)
	{
		assert(hashSnapshot(changedMonsterStat, version).categories.at("ENTITIES")
			== hashSnapshot(projectedMonster, version).categories.at("ENTITIES"));
	}
	Snapshot duplicateSpellEntities = projectedMonster;
	EntityState duplicateSpellEntity = duplicateSpellEntities.entities.front();
	duplicateSpellEntity.nonPlayerStat.activeSpells[0].lifeTime++;
	duplicateSpellEntities.entities.push_back(duplicateSpellEntity);
	const Hashes duplicateSpellHashes = hashSnapshot(duplicateSpellEntities, 12);
	const Hashes duplicateSpellLegacyHashes = hashSnapshot(duplicateSpellEntities, 11);
	std::reverse(duplicateSpellEntities.entities.begin(),
		duplicateSpellEntities.entities.end());
	assert(hashSnapshot(duplicateSpellEntities, 12).categories.at("ENTITIES")
		== duplicateSpellHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(duplicateSpellEntities, 11).categories.at("ENTITIES")
		== duplicateSpellLegacyHashes.categories.at("ENTITIES"));
	Snapshot duplicateLootbagEntities = projectedMonster;
	EntityState duplicateLootbagEntity = duplicateLootbagEntities.entities.front();
	duplicateLootbagEntity.nonPlayerStat.lootbags[0].items[0].count++;
	duplicateLootbagEntities.entities.push_back(duplicateLootbagEntity);
	const Hashes duplicateLootbagHashes = hashSnapshot(duplicateLootbagEntities, 13);
	const Json duplicateLootbagDiagnostics = canonicalDiagnosticsToJson(
		duplicateLootbagEntities, SnapshotPhase::POST_SIMULATION);
	std::reverse(duplicateLootbagEntities.entities.begin(),
		duplicateLootbagEntities.entities.end());
	assert(hashSnapshot(duplicateLootbagEntities, 13).categories.at("ENTITIES")
		== duplicateLootbagHashes.categories.at("ENTITIES"));
	assert(canonicalDiagnosticsToJson(duplicateLootbagEntities,
		SnapshotPhase::POST_SIMULATION) == duplicateLootbagDiagnostics);
	Snapshot duplicateLevelArrayEntities = projectedMonster;
	EntityState duplicateLevelArrayEntity = duplicateLevelArrayEntities.entities.front();
	duplicateLevelArrayEntity.nonPlayerStat.levelStatBonuses[0]++;
	duplicateLevelArrayEntities.entities.push_back(duplicateLevelArrayEntity);
	const Hashes duplicateLevelArrayHashes = hashSnapshot(duplicateLevelArrayEntities, 14);
	const Json duplicateLevelArrayDiagnostics = canonicalDiagnosticsToJson(
		duplicateLevelArrayEntities, SnapshotPhase::POST_SIMULATION);
	std::reverse(duplicateLevelArrayEntities.entities.begin(),
		duplicateLevelArrayEntities.entities.end());
	assert(hashSnapshot(duplicateLevelArrayEntities, 14).categories.at("ENTITIES")
		== duplicateLevelArrayHashes.categories.at("ENTITIES"));
	assert(canonicalDiagnosticsToJson(duplicateLevelArrayEntities,
		SnapshotPhase::POST_SIMULATION) == duplicateLevelArrayDiagnostics);
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.activeSpells[0]
		.elements[0].duration++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.activeSpellsCaptureValid = false;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.hp++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.effects[1]++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.attributes["private-key"] = "changed";
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.editorTemplatesTruncated = true;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 7).categories.at("ENTITIES")
		!= hashSnapshot(projectedMonster, 7).categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 6).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 6).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.editorItems[0]++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.followerUids[0]++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 7).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 7).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.followerUidsCaptureValid = false;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.followerUidsCaptureTruncated = true;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	for (std::uint32_t version = 1; version < 8; ++version)
	{
		assert(hashSnapshot(changedMonsterStat, version).categories.at("ENTITIES")
			== hashSnapshot(projectedMonster, version).categories.at("ENTITIES"));
	}
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.rangedAccuracyLastTarget++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 8).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 8).categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 9).categories.at("ENTITIES")
		!= hashSnapshot(projectedMonster, 9).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.itemLastDegradeTicks[0].second++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 9).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 9).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.itemLastDegradeTicks[0].first++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 9).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 9).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.itemLastDegradeTicksCaptureValid = false;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 9).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 9).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.itemLastDegradeTicksCaptureTruncated = true;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 9).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 9).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	std::reverse(changedMonsterStat.entities[0].nonPlayerStat.itemLastDegradeTicks.begin(),
		changedMonsterStat.entities[0].nonPlayerStat.itemLastDegradeTicks.end());
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		== projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.rangedAccuracy += 1.0;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 8).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 8).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.rangedAccuracyLastTick++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 8).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 8).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.editorItemStableIds[0] = "changed-id";
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.inventory[0].ownerUid++;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	for (std::uint32_t version = 1; version <= 10; ++version)
	{
		assert(hashSnapshot(changedMonsterStat, version).categories.at("ENTITIES")
			== hashSnapshot(projectedMonster, version).categories.at("ENTITIES"));
	}
	changedMonsterStat = projectedMonster;
	std::reverse(changedMonsterStat.entities[0].nonPlayerStat.inventory.begin(),
		changedMonsterStat.entities[0].nonPlayerStat.inventory.end());
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 10).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 10).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.equipmentBindings[5].container =
		NonPlayerItemContainer::NONE;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	assert(hashSnapshot(changedMonsterStat, 10).categories.at("ENTITIES")
		== hashSnapshot(projectedMonster, 10).categories.at("ENTITIES"));
	changedMonsterStat = projectedMonster;
	changedMonsterStat.entities[0].nonPlayerStat.ownedItemsCaptureValid = false;
	assert(hashSnapshot(changedMonsterStat).categories.at("ENTITIES")
		!= projectedMonsterHashes.categories.at("ENTITIES"));
	const Json projectedMonsterDiagnostics = canonicalDiagnosticsToJson(
		projectedMonster, SnapshotPhase::POST_SIMULATION);
	const Json& monsterDiagnostic = projectedMonsterDiagnostics
		.at("entities")[0].at("non_player_stat_projection");
	assert(monsterDiagnostic.at("complete") == false);
	assert(projectedMonsterDiagnostics.at("complete") == true);
	assert(monsterDiagnostic.contains("name_fnv1a64"));
	assert(monsterDiagnostic.contains("custom_dialogue_id_fnv1a64"));
	assert(monsterDiagnostic.contains("attributes_fnv1a64"));
	assert(monsterDiagnostic.at("editor_items") == Json::array({1, 0, 2, 7}));
	assert(monsterDiagnostic.at("editor_item_stable_id_count") == 2);
	assert(monsterDiagnostic.at("editor_item_stable_id_digests").size() == 2);
	assert(monsterDiagnostic.at("editor_templates_capture_truncated") == false);
	assert(monsterDiagnostic.at("follower_uids_capture_valid") == true);
	assert(monsterDiagnostic.at("follower_uid_count") == 2);
	assert(monsterDiagnostic.at("follower_uids") == Json::array({71, 72}));
	assert(monsterDiagnostic.at("follower_uids_capture_truncated") == false);
	assert(monsterDiagnostic.at("ranged_accuracy_last_target") == 71);
	assert(monsterDiagnostic.at("ranged_accuracy").at("value") == 45.5);
	assert(monsterDiagnostic.at("ranged_accuracy_last_tick") == 128);
	assert(monsterDiagnostic.at("item_last_degrade_ticks_capture_valid") == true);
	assert(monsterDiagnostic.at("item_last_degrade_ticks_capture_truncated") == false);
	assert(monsterDiagnostic.at("item_last_degrade_tick_count") == 2);
	assert(monsterDiagnostic.at("item_last_degrade_ticks")
		== Json::array({Json::array({3, 17}), Json::array({8, 42})}));
	assert(monsterDiagnostic.at("monster_sound_channel_observation_available") == true);
	assert(monsterDiagnostic.at("monster_sound_handle_present") == true);
	assert(monsterDiagnostic.at("monster_sound_channel_playing_at_capture") == true);
	assert(monsterDiagnostic.at("owned_items_capture_valid") == true);
	assert(monsterDiagnostic.at("inventory_item_count") == 2);
	assert(monsterDiagnostic.at("inventory_items").size() == 2);
	assert(monsterDiagnostic.at("inventory_items")[0].at("uid") == 101);
	assert(monsterDiagnostic.at("void_chest_item_count") == 1);
	assert(monsterDiagnostic.at("void_chest_items")[0].at("uid") == 201);
	assert(monsterDiagnostic.at("detached_equipment_items")[0].at("uid") == 301);
	assert(monsterDiagnostic.at("equipment_bindings").size() == 10);
	assert(monsterDiagnostic.at("equipment_bindings")[4]
		== Json::array({static_cast<unsigned int>(NonPlayerItemContainer::DETACHED_EQUIPMENT), 0}));
	assert(monsterDiagnostic.at("equipment_bindings")[5]
		== monsterDiagnostic.at("equipment_bindings")[4]);
	assert(monsterDiagnostic.at("active_spells_capture_valid") == true);
	assert(monsterDiagnostic.at("active_spells_capture_truncated") == false);
	assert(monsterDiagnostic.at("active_spell_count") == 1);
	assert(monsterDiagnostic.at("active_spells").size() == 1);
	assert(monsterDiagnostic.at("active_spells")[0].at("spell_id") == 4);
	assert(monsterDiagnostic.at("active_spells")[0].contains("state_fnv1a64"));
	assert(monsterDiagnostic.at("lootbags_capture_valid") == true);
	assert(monsterDiagnostic.at("lootbags_capture_truncated") == false);
	assert(monsterDiagnostic.at("lootbag_count") == 2);
	assert(monsterDiagnostic.at("lootbag_items_captured") == 3);
	assert(monsterDiagnostic.at("lootbags").size() == 2);
	assert(monsterDiagnostic.at("lootbags")[0].at("key") == 19);
	assert(monsterDiagnostic.at("lootbags")[0].at("spawn_x") == 12);
	assert(monsterDiagnostic.at("lootbags")[0].at("spawn_y") == -4);
	assert(monsterDiagnostic.at("lootbags")[0].at("spawned_on_ground") == true);
	assert(monsterDiagnostic.at("lootbags")[0].at("item_count") == 2);
	assert(monsterDiagnostic.at("lootbags")[0].at("items_included") == 2);
	assert(monsterDiagnostic.at("lootbags")[0].at("items")[0].at("uid") == 101);
	assert(monsterDiagnostic.at("lootbags")[0].at("items")[0].at("owner_uid") == 71);
	assert(monsterDiagnostic.at("lootbags")[0].at("items")[0].at("interact_npc_uid") == 733);
	assert(monsterDiagnostic.at("lootbags")[0].at("items")[0]
		.contains("stable_id_fnv1a64"));
	assert(monsterDiagnostic.at("lootbags")[1].at("key") == 27);
	assert(monsterDiagnostic.at("lootbags")[1].at("looted") == true);
	assert(monsterDiagnostic.at("diagnostics_truncated") == false);
	assert(monsterDiagnostic.at("level_stat_bonus_count") == 3);
	assert(monsterDiagnostic.at("level_stat_bonuses") == Json::array({-1, 6, 2}));
	assert(monsterDiagnostic.at("level_stat_timer_count") == 4);
	assert(monsterDiagnostic.at("level_stat_timers")
		== Json::array({0, 17, 29, 43}));
	assert(projectedMonsterDiagnostics.at("diagnostics_only_fields")
		== Json::array({"ENTITIES.non_player_stat_projection.monster_sound_channel_observation"}));
	const auto assertSoundObservationDoesNotChangeHashes = [&projectedMonster](
		const Snapshot& changedSoundObservation)
	{
		for (std::uint32_t version = 1; version <= HASH_VERSION; ++version)
		{
			const Hashes baseline = hashSnapshot(projectedMonster, version);
			const Hashes changed = hashSnapshot(changedSoundObservation, version);
			assert(changed.root == baseline.root);
			assert(changed.diagnosticRoot == baseline.diagnosticRoot);
			assert(changed.categories == baseline.categories);
			assert(changed.diagnosticCategories == baseline.diagnosticCategories);
		}
	};
	Snapshot changedMonsterSoundObservation = projectedMonster;
	changedMonsterSoundObservation.entities[0].nonPlayerStat
		.monsterSoundObservationAvailable = false;
	changedMonsterSoundObservation.entities[0].nonPlayerStat.monsterSoundPlaying = false;
	assert(canonicalDiagnosticsToJson(changedMonsterSoundObservation,
		SnapshotPhase::POST_SIMULATION) != projectedMonsterDiagnostics);
	assertSoundObservationDoesNotChangeHashes(changedMonsterSoundObservation);
	changedMonsterSoundObservation = projectedMonster;
	changedMonsterSoundObservation.entities[0].nonPlayerStat
		.monsterSoundHandlePresent = false;
	changedMonsterSoundObservation.entities[0].nonPlayerStat.monsterSoundPlaying = false;
	assert(canonicalDiagnosticsToJson(changedMonsterSoundObservation,
		SnapshotPhase::POST_SIMULATION) != projectedMonsterDiagnostics);
	assertSoundObservationDoesNotChangeHashes(changedMonsterSoundObservation);
	changedMonsterSoundObservation = projectedMonster;
	changedMonsterSoundObservation.entities[0].nonPlayerStat.monsterSoundPlaying = false;
	assert(canonicalDiagnosticsToJson(changedMonsterSoundObservation,
		SnapshotPhase::POST_SIMULATION) != projectedMonsterDiagnostics);
	assertSoundObservationDoesNotChangeHashes(changedMonsterSoundObservation);
	Snapshot duplicateRangedProjection = projectedMonster;
	EntityState duplicateRangedEntity = duplicateRangedProjection.entities[0];
	duplicateRangedEntity.nonPlayerStat.rangedAccuracy = 46.5;
	duplicateRangedEntity.nonPlayerStat.itemLastDegradeTicks[0].second++;
	duplicateRangedProjection.entities.push_back(duplicateRangedEntity);
	Snapshot reorderedDuplicateRangedProjection = duplicateRangedProjection;
	std::reverse(reorderedDuplicateRangedProjection.entities.begin(),
		reorderedDuplicateRangedProjection.entities.end());
	assert(hashSnapshot(duplicateRangedProjection).categories.at("ENTITIES")
		== hashSnapshot(reorderedDuplicateRangedProjection).categories.at("ENTITIES"));
	assert(canonicalDiagnosticsToJson(duplicateRangedProjection,
		SnapshotPhase::POST_SIMULATION)
		== canonicalDiagnosticsToJson(reorderedDuplicateRangedProjection,
			SnapshotPhase::POST_SIMULATION));
	Snapshot duplicateSoundProjection = projectedMonster;
	EntityState duplicateSoundEntity = duplicateSoundProjection.entities[0];
	duplicateSoundEntity.nonPlayerStat.monsterSoundPlaying = false;
	duplicateSoundProjection.entities.push_back(duplicateSoundEntity);
	Snapshot reorderedDuplicateSoundProjection = duplicateSoundProjection;
	std::reverse(reorderedDuplicateSoundProjection.entities.begin(),
		reorderedDuplicateSoundProjection.entities.end());
	assert(canonicalDiagnosticsToJson(duplicateSoundProjection,
		SnapshotPhase::POST_SIMULATION)
		== canonicalDiagnosticsToJson(reorderedDuplicateSoundProjection,
			SnapshotPhase::POST_SIMULATION));
	assert(projectedMonsterDiagnostics.dump().find("private-editor-template-id")
		== std::string::npos);
	assert(projectedMonsterDiagnostics.at("runtime_state_coverage")
		.at("non_player_stats").get<std::string>().find("partial") != std::string::npos);
	assert(projectedMonsterDiagnostics.at("field_contract").at("ENTITIES").dump()
		.find("item_last_degrade_ticks") != std::string::npos);
	assert(projectedMonsterDiagnostics.at("field_contract").at("ENTITIES").dump()
		.find("active_magic_effect_spell_digests") != std::string::npos);
	assert(projectedMonsterDiagnostics.at("field_contract").at("ENTITIES").dump()
		.find("ordered_lootbag_item_values_and_level_stat_bonuses_and_timers")
		!= std::string::npos);
	assert(projectedMonsterDiagnostics.dump().find("private-monster-name")
		== std::string::npos);
	assert(projectedMonsterDiagnostics.dump().find("private-lootbag-template-id")
		== std::string::npos);
	assert(projectedMonsterDiagnostics.dump().find("SPELL_SLOW") == std::string::npos);
	assert(projectedMonsterDiagnostics.dump().find("private-dialogue-id")
		== std::string::npos);
	assert(projectedMonsterDiagnostics.dump().find("private-attribute-value")
		== std::string::npos);
	Snapshot oversizedFollowerDiagnostic = projectedMonster;
	for (std::uint32_t uid = 100; uid < 500; ++uid)
	{
		oversizedFollowerDiagnostic.entities[0].nonPlayerStat.followerUids.push_back(uid);
	}
	const Json clippedFollowerDiagnostics = canonicalDiagnosticsToJson(
		oversizedFollowerDiagnostic, SnapshotPhase::POST_SIMULATION);
	const Json& clippedFollowerStat = clippedFollowerDiagnostics.at("entities")[0]
		.at("non_player_stat_projection");
	assert(clippedFollowerStat.at("follower_uid_count") == 402);
	assert(clippedFollowerStat.at("follower_uids").size() == 256);
	assert(clippedFollowerStat.at("diagnostics_truncated") == true);
	assert(clippedFollowerDiagnostics.at("complete") == false);
	Snapshot oversizedDegradeTicksDiagnostic = projectedMonster;
	for (std::int32_t itemType = 0; itemType < 300; ++itemType)
	{
		oversizedDegradeTicksDiagnostic.entities[0].nonPlayerStat
			.itemLastDegradeTicks.emplace_back(itemType,
				static_cast<std::uint32_t>(itemType * 11));
	}
	const Json clippedDegradeTicksDiagnostics = canonicalDiagnosticsToJson(
		oversizedDegradeTicksDiagnostic, SnapshotPhase::POST_SIMULATION);
	const Json& clippedDegradeTicksStat = clippedDegradeTicksDiagnostics.at("entities")[0]
		.at("non_player_stat_projection");
	assert(clippedDegradeTicksStat.at("item_last_degrade_tick_count") == 302);
	assert(clippedDegradeTicksStat.at("item_last_degrade_ticks").size() == 256);
	assert(clippedDegradeTicksStat.at("diagnostics_truncated") == true);
	assert(clippedDegradeTicksDiagnostics.at("complete") == false);
	Snapshot oversizedActiveSpellDiagnostic = projectedMonster;
	auto& oversizedActiveStat =
		oversizedActiveSpellDiagnostic.entities[0].nonPlayerStat;
	oversizedActiveStat.activeSpellCount = 257;
	oversizedActiveStat.activeSpells.resize(257,
		oversizedActiveStat.activeSpells.front());
	const Json clippedActiveSpellDiagnostics = canonicalDiagnosticsToJson(
		oversizedActiveSpellDiagnostic, SnapshotPhase::POST_SIMULATION);
	const Json& clippedActiveStat = clippedActiveSpellDiagnostics.at("entities")[0]
		.at("non_player_stat_projection");
	assert(clippedActiveStat.at("active_spell_count") == 257);
	assert(clippedActiveStat.at("active_spells").size() == 256);
	assert(clippedActiveStat.at("diagnostics_truncated") == true);
	assert(clippedActiveSpellDiagnostics.at("complete") == false);
	Snapshot oversizedLootbagItemsDiagnostic = projectedMonster;
	auto& oversizedLootbagStat =
		oversizedLootbagItemsDiagnostic.entities[0].nonPlayerStat;
	oversizedLootbagStat.lootbags.resize(1);
	oversizedLootbagStat.lootbags[0].items.resize(257,
		oversizedLootbagStat.lootbags[0].items.front());
	oversizedLootbagStat.lootbagCount = 1;
	oversizedLootbagStat.lootbagItemCount = 257;
	const Json clippedLootbagItemDiagnostics = canonicalDiagnosticsToJson(
		oversizedLootbagItemsDiagnostic, SnapshotPhase::POST_SIMULATION);
	const Json& clippedLootbagStat = clippedLootbagItemDiagnostics.at("entities")[0]
		.at("non_player_stat_projection");
	assert(clippedLootbagStat.at("lootbag_items_captured") == 257);
	assert(clippedLootbagStat.at("lootbags").size() == 1);
	assert(clippedLootbagStat.at("lootbags")[0].at("item_count") == 257);
	assert(clippedLootbagStat.at("lootbags")[0].at("items_included") == 256);
	assert(clippedLootbagStat.at("lootbags")[0].at("items").size() == 256);
	assert(clippedLootbagStat.at("diagnostics_truncated") == true);
	assert(clippedLootbagItemDiagnostics.at("complete") == false);
	Snapshot oversizedLootbagCountDiagnostic = projectedMonster;
	auto& oversizedLootbagCountStat =
		oversizedLootbagCountDiagnostic.entities[0].nonPlayerStat;
	oversizedLootbagCountStat.lootbags.resize(257,
		oversizedLootbagCountStat.lootbags.front());
	oversizedLootbagCountStat.lootbagCount = 257;
	const Json clippedLootbagCountDiagnostics = canonicalDiagnosticsToJson(
		oversizedLootbagCountDiagnostic, SnapshotPhase::POST_SIMULATION);
	const Json& clippedLootbagCountStat = clippedLootbagCountDiagnostics.at("entities")[0]
		.at("non_player_stat_projection");
	assert(clippedLootbagCountStat.at("lootbag_count") == 257);
	assert(clippedLootbagCountStat.at("lootbags").size() == 256);
	assert(clippedLootbagCountStat.at("diagnostics_truncated") == true);
	assert(clippedLootbagCountDiagnostics.at("complete") == false);
	Snapshot oversizedLootbagStableIdDiagnostic = projectedMonster;
	oversizedLootbagStableIdDiagnostic.entities[0].nonPlayerStat
		.lootbags[0].items[0].stableId = std::string(300, 'q');
	const Json clippedLootbagStableIdDiagnostics = canonicalDiagnosticsToJson(
		oversizedLootbagStableIdDiagnostic, SnapshotPhase::POST_SIMULATION);
	assert(clippedLootbagStableIdDiagnostics.at("complete") == false);
	assert(clippedLootbagStableIdDiagnostics.at("truncated")
		.at("non_player_stat_fields") == true);
	Snapshot invalidActiveSpellDiagnostic = projectedMonster;
	invalidActiveSpellDiagnostic.entities[0].nonPlayerStat
		.activeSpellsCaptureValid = false;
	const Json invalidActiveSpellDiagnostics = canonicalDiagnosticsToJson(
		invalidActiveSpellDiagnostic, SnapshotPhase::POST_SIMULATION);
	assert(invalidActiveSpellDiagnostics.at("complete") == false);
	assert(invalidActiveSpellDiagnostics.at("entities")[0]
		.at("non_player_stat_projection").at("diagnostics_truncated") == true);
	Snapshot oversizedMonsterDiagnostic = projectedMonster;
	oversizedMonsterDiagnostic.entities[0].nonPlayerStat.attributes["large"]
		= std::string(300, 'x');
	const Json clippedMonsterDiagnostics = canonicalDiagnosticsToJson(
		oversizedMonsterDiagnostic, SnapshotPhase::POST_SIMULATION);
	assert(clippedMonsterDiagnostics.at("complete") == false);
	assert(clippedMonsterDiagnostics.at("truncated").at("non_player_stat_fields")
		== true);
	assert(clippedMonsterDiagnostics.at("entities")[0]
		.at("non_player_stat_projection").at("diagnostics_truncated") == true);
	Snapshot oversizedStableIdDiagnostic = projectedMonster;
	oversizedStableIdDiagnostic.entities[0].nonPlayerStat.editorItemStableIds[0]
		= std::string(300, 'z');
	const Json clippedStableIdDiagnostics = canonicalDiagnosticsToJson(
		oversizedStableIdDiagnostic, SnapshotPhase::POST_SIMULATION);
	assert(clippedStableIdDiagnostics.at("truncated").at("non_player_stat_fields")
		== true);
	assert(clippedStableIdDiagnostics.at("entities")[0]
		.at("non_player_stat_projection").at("diagnostics_truncated") == true);
	Snapshot unavailableMonsterStat = first;
	unavailableMonsterStat.entities[0].nonPlayerStat.source = "entity_child_missing";
	const Json unavailableMonsterDiagnostics = canonicalDiagnosticsToJson(
		unavailableMonsterStat, SnapshotPhase::POST_SIMULATION);
	assert(unavailableMonsterDiagnostics.at("complete") == false);
	assert(unavailableMonsterDiagnostics.at("incomplete")
		.at("non_player_stat_capture") == true);

	Snapshot changedInventory = first;
	changedInventory.player.inventory[0].status++;
	const Hashes changedInventoryHashes = hashSnapshot(changedInventory);
	assert(changedInventoryHashes.categories.at("INVENTORY")
		!= firstHashes.categories.at("INVENTORY"));
	const Json changedInventoryProjection = canonicalDiagnosticsToJson(
		changedInventory, SnapshotPhase::POST_SIMULATION);
	assert(changedInventoryProjection.at("inventory")[0].at("status")
		== changedInventory.player.inventory[0].status);

	Snapshot changedFeature = first;
	changedFeature.playableZFeatures[0] = "floor:changed";
	const Hashes changedFeatureHashes = hashSnapshot(changedFeature);
	assert(changedFeatureHashes.categories.at("PLAYABLE_Z")
		!= firstHashes.categories.at("PLAYABLE_Z"));
	const Json changedFeatureProjection = canonicalDiagnosticsToJson(
		changedFeature, SnapshotPhase::POST_SIMULATION);
	assert(changedFeatureProjection.at("playable_z").at("map_features")[0]
		== "floor:changed");

	Snapshot changedRngBuffer = first;
	changedRngBuffer.rng[0].buffer[0]++;
	const Hashes changedRngBufferHashes = hashSnapshot(changedRngBuffer);
	assert(changedRngBufferHashes.categories.at("RNG")
		!= firstHashes.categories.at("RNG"));
	const Json changedRngProjection = canonicalDiagnosticsToJson(
		changedRngBuffer, SnapshotPhase::POST_SIMULATION);
	assert(changedRngProjection.at("rng")[0].at("buffer_bytes_hex")
		!= canonicalProjection.at("rng")[0].at("buffer_bytes_hex"));

	Snapshot changedPlayer = first;
	changedPlayer.player.hp += 1;
	const Hashes changedPlayerHashes = hashSnapshot(changedPlayer);
	assert(changedPlayerHashes.root != firstHashes.root);
	assert(changedPlayerHashes.categories.at("PLAYER")
		!= firstHashes.categories.at("PLAYER"));

	Snapshot changedPlayerRuntimeStat = first;
	changedPlayerRuntimeStat.player.runtimeStat.gold++;
	const Hashes changedPlayerRuntimeStatHashes = hashSnapshot(changedPlayerRuntimeStat);
	assert(changedPlayerRuntimeStatHashes.categories.at("PLAYER_RUNTIME")
		!= firstHashes.categories.at("PLAYER_RUNTIME"));

	Snapshot spellMechanics = first;
	spellMechanics.player.spellMechanics.complete = true;
	spellMechanics.player.spellMechanics.sustainedSpellMpUsed = {2, 3, 5};
	spellMechanics.player.spellMechanics.baseSpellMpUsed = {7, 11, 13};
	spellMechanics.player.spellMechanics.sustainedSpellIdCounters = {{12, 23.5}};
	spellMechanics.player.spellMechanics.baseSpellLevelUpProcs = {{12, 2}};
	spellMechanics.player.spellMechanics.escalatingSpellRngRolls = {{12, 4}};
	const Hashes spellMechanicsHashes = hashSnapshot(spellMechanics);
	Snapshot changedSpellMechanics = spellMechanics;
	changedSpellMechanics.player.spellMechanics.sustainedSpellIdCounters[0].second++;
	assert(hashSnapshot(changedSpellMechanics, 3).categories.at("PLAYER_RUNTIME")
		== hashSnapshot(spellMechanics, 3).categories.at("PLAYER_RUNTIME"));
	assert(hashSnapshot(changedSpellMechanics).categories.at("PLAYER_RUNTIME")
		!= spellMechanicsHashes.categories.at("PLAYER_RUNTIME"));
	assert(hashSnapshot(first, 1).categories.count("PLAYER_RUNTIME") == 0);
	assert(hashSnapshot(first, 3).categories.count("PLAYER_RUNTIME") == 1);

	Snapshot changedActiveSpell = first;
	changedActiveSpell.player.runtimeStat.activeSpells[0].elements[0].duration++;
	const Hashes changedActiveSpellHashes = hashSnapshot(changedActiveSpell);
	assert(changedActiveSpellHashes.categories.at("PLAYER_RUNTIME")
		!= firstHashes.categories.at("PLAYER_RUNTIME"));

	Snapshot equipmentBindings = first;
	InventoryState helmet = equipmentBindings.player.inventory.front();
	helmet.stableId = "core:helmet";
	helmet.uid = 201;
	InventoryState weapon = equipmentBindings.player.inventory.front();
	weapon.stableId = "core:weapon";
	weapon.uid = 202;
	equipmentBindings.player.equipment = {helmet, weapon};
	equipmentBindings.player.equipmentSlots = {"helmet", "weapon"};
	const Hashes equipmentBindingHashes = hashSnapshot(equipmentBindings);
	std::swap(equipmentBindings.player.equipment[0],
		equipmentBindings.player.equipment[1]);
	assert(hashSnapshot(equipmentBindings).categories.at("PLAYER_RUNTIME")
		!= equipmentBindingHashes.categories.at("PLAYER_RUNTIME"));

	Snapshot lifetimeTicks = first;
	lifetimeTicks.player.runtimeStat.itemLastDegradeTicks = {{8, 42}, {3, 17}};
	const Hashes lifetimeTickHashes = hashSnapshot(lifetimeTicks);
	std::reverse(lifetimeTicks.player.runtimeStat.itemLastDegradeTicks.begin(),
		lifetimeTicks.player.runtimeStat.itemLastDegradeTicks.end());
	assert(hashSnapshot(lifetimeTicks).categories.at("PLAYER_RUNTIME")
		== lifetimeTickHashes.categories.at("PLAYER_RUNTIME"));

	Snapshot changedInventoryOwnership = first;
	changedInventoryOwnership.player.inventory[0].ownerUid++;
	const Hashes changedInventoryOwnershipHashes = hashSnapshot(changedInventoryOwnership);
	assert(changedInventoryOwnershipHashes.categories.at("PLAYER_RUNTIME")
		!= firstHashes.categories.at("PLAYER_RUNTIME"));

	Snapshot multiSlot = first;
	multiSlot.playerSlots.push_back(first.player);
	PlayerState secondSlot = first.player;
	secondSlot.slot = 2;
	secondSlot.runtimeStat.gold++;
	multiSlot.playerSlots.push_back(secondSlot);
	const Hashes multiSlotHashes = hashSnapshot(multiSlot);
	std::reverse(multiSlot.playerSlots.begin(), multiSlot.playerSlots.end());
	assert(hashSnapshot(multiSlot).categories.at("PLAYER_RUNTIME")
		== multiSlotHashes.categories.at("PLAYER_RUNTIME"));
	multiSlot.playerSlots[0].runtimeStat.gold++;
	assert(hashSnapshot(multiSlot).categories.at("PLAYER_RUNTIME")
		!= multiSlotHashes.categories.at("PLAYER_RUNTIME"));

	Snapshot changedFloor = first;
	changedFloor.player.playableFloor = 2;
	const Hashes changedFloorHashes = hashSnapshot(changedFloor);
	assert(changedFloorHashes.categories.at("PLAYABLE_Z")
		!= firstHashes.categories.at("PLAYABLE_Z"));

	Snapshot changedRng = first;
	changedRng.rng[0].bytesRead++;
	const Hashes changedRngHashes = hashSnapshot(changedRng);
	assert(changedRngHashes.categories.at("RNG")
		!= firstHashes.categories.at("RNG"));

	Snapshot reordered = first;
	std::reverse(reordered.entities.begin(), reordered.entities.end());
	std::reverse(reordered.playableZFeatures.begin(), reordered.playableZFeatures.end());
	const Hashes reorderedHashes = hashSnapshot(reordered);
	assert(reorderedHashes.root == firstHashes.root);

	// Duplicate identities can occur in malformed or partially restored state.
	// Their complete hashed state must still have a deterministic order.
	Snapshot duplicateState = first;
	EntityState duplicateA = duplicateState.entities.front();
	duplicateA.persistentId = 900;
	duplicateA.uid = 901;
	duplicateA.playableFloor = 1;
	duplicateA.nonPlayerStat.present = true;
	duplicateA.nonPlayerStat.source = "entity_child";
	duplicateA.nonPlayerStat.hp = 41;
	EntityState duplicateB = duplicateA;
	duplicateB.playableFloor = 2;
	duplicateB.nonPlayerStat.hp = 17;
	duplicateState.entities = {duplicateA, duplicateB};
	InventoryState duplicateItem = duplicateState.player.inventory.front();
	duplicateItem.stableId = "duplicate:item";
	duplicateItem.uid = 902;
	duplicateItem.status = 1;
	InventoryState duplicateItemOther = duplicateItem;
	duplicateItemOther.status = 2;
	duplicateState.player.inventory = {duplicateItem, duplicateItemOther};
	RngState duplicateRng = duplicateState.rng.front();
	duplicateRng.name = "duplicate";
	duplicateRng.bytesRead = 1;
	RngState duplicateRngOther = duplicateRng;
	duplicateRngOther.bytesRead = 2;
	duplicateState.rng = {duplicateRng, duplicateRngOther};
	Snapshot duplicateReordered = duplicateState;
	std::reverse(duplicateReordered.entities.begin(), duplicateReordered.entities.end());
	std::reverse(duplicateReordered.player.inventory.begin(), duplicateReordered.player.inventory.end());
	std::reverse(duplicateReordered.rng.begin(), duplicateReordered.rng.end());
	assert(hashSnapshot(duplicateReordered).root == hashSnapshot(duplicateState).root);
	assert(hashSnapshot(duplicateReordered, 5).root
		== hashSnapshot(duplicateState, 5).root);
	assert(canonicalDiagnosticsToJson(duplicateReordered,
		SnapshotPhase::POST_SIMULATION)
		== canonicalDiagnosticsToJson(duplicateState,
			SnapshotPhase::POST_SIMULATION));

	Snapshot closeFloat = first;
	closeFloat.player.x += 0.00001;
	const Hashes closeFloatHashes = hashSnapshot(closeFloat);
	assert(closeFloatHashes.root != firstHashes.root);
	assert(closeFloatHashes.diagnosticRoot == firstHashes.diagnosticRoot);

	Assertion assertion;
	std::string error;
	assert(parseAssertion("PLAYER_FLOOR=1", assertion, error));
	assert(assertion.kind == "PLAYER_FLOOR");
	assert(!parseAssertion("UNKNOWN=1", assertion, error));

	const std::filesystem::path root =
		std::filesystem::temp_directory_path() / "barony_automatia_evidence_test";
	std::filesystem::remove_all(root);
	RunConfig config;
	config.outputRoot = root.string();
	config.runId = "hash-test";
	config.testName = "evidence_characterization";
	config.build = "test-build";
	config.sampleInterval = 1;
	Controller evidence;
	assert(evidence.begin(config, error));
	evidence.addAssertion({"PLAYER_FLOOR", "1"});
	evidence.recordSnapshot(first, true);
	evidence.complete(ResultStatus::PASS);
	assert(evidence.completed());
	assert(std::filesystem::exists(root / "hash-test" / "result.json"));
	assert(std::filesystem::exists(root / "hash-test" / "timeline.jsonl"));
	assert(std::filesystem::exists(root / "hash-test" / "state"
		/ "tick_000000000100.json"));
	std::ifstream stateFile(root / "hash-test" / "state" / "tick_000000000100.json");
	const std::string stateText((std::istreambuf_iterator<char>(stateFile)), {});
	const Json stateJson = Json::parse(stateText);
	assert(stateJson.at("canonical_diagnostics").at("schema_version")
		== CANONICAL_DIAGNOSTICS_VERSION);
	assert(stateJson.at("canonical_diagnostics").at("complete") == true);
	std::ifstream eventTimeline(root / "hash-test" / "timeline.jsonl");
	std::ifstream eventLog(root / "hash-test" / "logs" / "automation.jsonl");
	std::string timelineEvent;
	std::string logEvent;
	assert(std::getline(eventTimeline, timelineEvent));
	assert(std::getline(eventLog, logEvent));
	assert(timelineEvent == logEvent);
	std::ifstream result(root / "hash-test" / "result.json");
	std::string resultText((std::istreambuf_iterator<char>(result)), {});
	assert(resultText.find("PASS") != std::string::npos);

	RunConfig divergenceConfig = config;
	divergenceConfig.runId = "divergence-test";
	divergenceConfig.testName = "evidence_divergence_characterization";
	Controller divergence;
	assert(divergence.begin(divergenceConfig, error));
	assert(divergence.loadReferenceTimeline(
		(root / "hash-test" / "timeline.jsonl").string(), error));
	Snapshot diverged = first;
	diverged.player.hp++;
	divergence.recordSnapshot(diverged, true);
	divergence.complete(ResultStatus::PASS);
	assert(divergence.status() == ResultStatus::FAIL);
	std::ifstream divergenceResult(
		root / "divergence-test" / "result.json");
	std::string divergenceText(
		(std::istreambuf_iterator<char>(divergenceResult)), {});
	assert(divergenceText.find("FAIL") != std::string::npos);
	assert(divergenceText.find("100") != std::string::npos);

	RunConfig phaseConfig = config;
	phaseConfig.runId = "phase-aware-test";
	phaseConfig.testName = "phase_aware_divergence_characterization";
	Controller phaseAware;
	assert(phaseAware.begin(phaseConfig, error));
	assert(phaseAware.loadReferenceTimeline(
		(root / "hash-test" / "timeline.jsonl").string(), error));
	Snapshot restorePhase = first;
	restorePhase.player.hp -= 5;
	phaseAware.recordSnapshot(restorePhase, true, SnapshotPhase::CHECKPOINT_RESTORE);
	assert(phaseAware.status() == ResultStatus::FAIL);
	Snapshot postSimulation = first;
	postSimulation.player.hp++;
	phaseAware.recordSnapshot(postSimulation, true, SnapshotPhase::POST_SIMULATION);
	assert(phaseAware.status() == ResultStatus::FAIL);
	assert(std::filesystem::exists(root / "phase-aware-test"
		/ "state" / "tick_000000000100_sample_02.json"));
	phaseAware.complete(ResultStatus::PASS);
	assert(phaseAware.status() == ResultStatus::FAIL);
	std::ifstream phaseTimeline(root / "phase-aware-test" / "timeline.jsonl");
	std::string phaseTimelineText((std::istreambuf_iterator<char>(phaseTimeline)), {});
	assert(phaseTimelineText.find("checkpoint_restore") != std::string::npos);
	assert(phaseTimelineText.find("post_simulation") != std::string::npos);
	assert(phaseTimelineText.find("divergence_before_replay_input\":true")
		!= std::string::npos);
	assert(phaseTimelineText.find("reference_sample_missing") != std::string::npos);
	assert(phaseTimelineText.find("mismatched_categories") != std::string::npos);
	std::ifstream phaseState(root / "phase-aware-test" / "state"
		/ "tick_000000000100_sample_02.json");
	std::string phaseStateText((std::istreambuf_iterator<char>(phaseState)), {});
	assert(phaseStateText.find("post_simulation") != std::string::npos);

	RunConfig boundaryConfig = config;
	boundaryConfig.runId = "checkpoint-boundary-test";
	boundaryConfig.testName = "checkpoint_capture_restore_phase_alignment";
	const Hashes boundaryHashes = hashSnapshot(first);
	const std::filesystem::path boundaryReferencePath = root / "checkpoint-boundary-reference.jsonl";
	Json boundaryReference = {
		{"record_type", "state"}, {"tick", first.tick},
		{"sample_phase", "checkpoint_boundary"},
		{"root_hash", boundaryHashes.root}, {"categories", Json::object()}
	};
	for (const auto& category : boundaryHashes.categories)
	{
		boundaryReference["categories"][category.first] = category.second;
	}
	const std::filesystem::path duplicateReferencePath = root / "duplicate-reference.jsonl";
	{
		std::ofstream duplicateReferenceFile(duplicateReferencePath);
		duplicateReferenceFile << boundaryReference.dump() << '\n';
		duplicateReferenceFile << boundaryReference.dump() << '\n';
	}
	RunConfig duplicateConfig = config;
	duplicateConfig.runId = "duplicate-reference-test";
	duplicateConfig.testName = "duplicate_reference_sample_rejected";
	Controller duplicateReference;
	assert(duplicateReference.begin(duplicateConfig, error));
	assert(!duplicateReference.loadReferenceTimeline(duplicateReferencePath.string(), error));
	assert(error.find("duplicate tick/phase") != std::string::npos);

	{
		std::ofstream reference(boundaryReferencePath);
		reference << boundaryReference.dump() << '\n';
	}
	Controller checkpointBoundary;
	assert(checkpointBoundary.begin(boundaryConfig, error));
	assert(checkpointBoundary.loadReferenceTimeline(boundaryReferencePath.string(), error));
	checkpointBoundary.recordSnapshot(first, true, SnapshotPhase::CHECKPOINT_BOUNDARY);
	assert(checkpointBoundary.status() == ResultStatus::PASS);
	checkpointBoundary.complete(ResultStatus::PASS);
	assert(snapshotPhaseName(SnapshotPhase::CHECKPOINT_BOUNDARY)
		== std::string("checkpoint_boundary"));
	assert(snapshotPhaseName(SnapshotPhase::CHECKPOINT_RESTORE)
		== std::string("checkpoint_restore"));
	assert(snapshotPhaseName(SnapshotPhase::CHECKPOINT_RESTORE)
		!= snapshotPhaseName(SnapshotPhase::CHECKPOINT_BOUNDARY));

	RunConfig mismatchedPhaseConfig = config;
	mismatchedPhaseConfig.runId = "restore-phase-does-not-match-source-boundary";
	mismatchedPhaseConfig.testName = "restore_phase_not_checkpoint_boundary";
	Controller mismatchedPhase;
	assert(mismatchedPhase.begin(mismatchedPhaseConfig, error));
	assert(mismatchedPhase.loadReferenceTimeline(boundaryReferencePath.string(), error));
	mismatchedPhase.recordSnapshot(first, true, SnapshotPhase::CHECKPOINT_RESTORE);
	assert(mismatchedPhase.status() == ResultStatus::FAIL);
	mismatchedPhase.complete(ResultStatus::PASS);
	std::ifstream mismatchedPhaseTimeline(root / mismatchedPhaseConfig.runId / "timeline.jsonl");
	std::string mismatchedPhaseText((std::istreambuf_iterator<char>(mismatchedPhaseTimeline)), {});
	assert(mismatchedPhaseText.find("checkpoint_restore") != std::string::npos);
	assert(mismatchedPhaseText.find("reference_sample_missing") != std::string::npos);

	Json postSimulationReference = boundaryReference;
	postSimulationReference["sample_phase"] = "post_simulation";
	const std::filesystem::path postSimulationReferencePath = root
		/ "post-simulation-reference.jsonl";
	{
		std::ofstream reference(postSimulationReferencePath);
		reference << postSimulationReference.dump() << '\n';
	}
	RunConfig comparableConfig = config;
	comparableConfig.runId = "first-comparable-post-simulation";
	comparableConfig.testName = "first_comparable_boundary_after_activation_step";
	Controller comparable;
	assert(comparable.begin(comparableConfig, error));
	assert(comparable.loadReferenceTimeline(postSimulationReferencePath.string(), error));
	Snapshot restoreBeforeFirstStep = first;
	restoreBeforeFirstStep.entities.resize(1);
	comparable.recordEvent("checkpoint_restore_diagnostic", Json{
		{"tick", restoreBeforeFirstStep.tick}, {"entity_count", restoreBeforeFirstStep.entities.size()},
		{"phase", "checkpoint_restore"}});
	Snapshot activeAfterFirstStep = first;
	comparable.recordSnapshot(activeAfterFirstStep, true, SnapshotPhase::POST_SIMULATION);
	assert(comparable.status() == ResultStatus::PASS);
	comparable.complete(ResultStatus::PASS);
	assert(comparable.status() == ResultStatus::PASS);

	Snapshot legacyReferenceSnapshot = first;
	legacyReferenceSnapshot.tick = 101;
	const Hashes legacyReferenceHashes = hashSnapshot(legacyReferenceSnapshot);
	Json legacyStateLine = {
		{"record_type", "state"}, {"tick", legacyReferenceSnapshot.tick},
		{"root_hash", legacyReferenceHashes.root}, {"categories", Json::object()}
	};
	for (const auto& category : legacyReferenceHashes.categories)
	{
		legacyStateLine["categories"][category.first] = category.second;
	}
	const std::filesystem::path legacyReferencePath = root / "legacy-reference.jsonl";
	{
		std::ofstream legacyReference(legacyReferencePath);
		legacyReference << legacyStateLine.dump() << '\n';
		legacyReference << Json{
			{"record_type", "event"}, {"event", "checkpoint_restored"},
			{"tick", legacyReferenceSnapshot.tick}
		}.dump() << '\n';
	}
	RunConfig legacyConfig = config;
	legacyConfig.runId = "legacy-phase-inference-test";
	legacyConfig.testName = "legacy_restore_phase_inference";
	Controller legacyPhase;
	assert(legacyPhase.begin(legacyConfig, error));
	assert(legacyPhase.loadReferenceTimeline(legacyReferencePath.string(), error));
	legacyReferenceSnapshot.player.hp++;
	legacyPhase.recordSnapshot(legacyReferenceSnapshot, true,
		SnapshotPhase::CHECKPOINT_RESTORE);
	assert(legacyPhase.status() == ResultStatus::FAIL);
	legacyPhase.complete(ResultStatus::PASS);
	std::ifstream legacyTimeline(root / "legacy-phase-inference-test" / "timeline.jsonl");
	std::string legacyTimelineText((std::istreambuf_iterator<char>(legacyTimeline)), {});
	assert(legacyTimelineText.find("checkpoint_restore") != std::string::npos);
	assert(legacyTimelineText.find("mismatched_categories") != std::string::npos);

	RunConfig screenshotConfig = config;
	screenshotConfig.runId = "screenshot-test";
	screenshotConfig.testName = "evidence_screenshot_characterization";
	screenshotConfig.screenshots = true;
	screenshotConfig.vrProvider = "RECORDED";
	screenshotConfig.vrReplayVersion = 1;
	screenshotConfig.vrTrackingSpace = "recentered_local";
	Controller screenshots;
	assert(screenshots.begin(screenshotConfig, error));
	assert(screenshots.screenshotsEnabled());
	screenshots.recordSnapshot(first, true);
	screenshots.recordUiState(Json{
		{"ui_state_version", 1},
		{"context", "MENU"},
		{"screen", "MAIN_MENU"},
		{"focused_widget", "MAIN_MENU.SETTINGS"},
		{"keyboard_navigation", true},
		{"mouse_required", false}
	}, first.tick);
	screenshots.recordVrState(Json{
		{"provider", "RECORDED"},
		{"tracking_space", "recentered_local"},
		{"hmd", Json{{"valid", true}}}
	}, first.tick);
	screenshots.requestScreenshot("start", first.tick);
	screenshots.requestScreenshot("final", first.tick + 1);
	std::string screenshotPath;
	std::string screenshotReason;
	assert(screenshots.consumeScreenshot(screenshotPath, screenshotReason));
	assert(screenshotReason == "start");
	screenshots.recordScreenshot(screenshotPath, screenshotReason, first.tick, false);
	assert(screenshots.consumeScreenshot(screenshotPath, screenshotReason));
	assert(screenshotReason == "final");
	screenshots.recordScreenshot(screenshotPath, screenshotReason, first.tick + 1, false);
	screenshots.complete(ResultStatus::PASS);
	std::ifstream screenshotTimeline(
		root / "screenshot-test" / "timeline.jsonl");
	std::string screenshotText(
		(std::istreambuf_iterator<char>(screenshotTimeline)), {});
	assert(screenshotText.find("screenshot") != std::string::npos);
	assert(screenshotText.find("ui_state") != std::string::npos);
	assert(screenshotText.find("MAIN_MENU.SETTINGS") != std::string::npos);
	assert(screenshotText.find("vr_state") != std::string::npos);
	assert(screenshotText.find("RECORDED") != std::string::npos);
	stateFile.close();
	eventTimeline.close();
	eventLog.close();
	result.close();
	divergenceResult.close();
	phaseTimeline.close();
	phaseState.close();
	mismatchedPhaseTimeline.close();
	legacyTimeline.close();
	screenshotTimeline.close();
	std::filesystem::remove_all(root);
	return 0;
}
