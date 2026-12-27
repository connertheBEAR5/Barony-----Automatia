#include "automatia_bug_capsule.hpp"
#include "magic/magic.hpp"
#ifdef main
#undef main
#endif

#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>

using AutomatiaBugCapsule::Json;

static std::filesystem::path createUniqueTemporaryDirectory(const char* prefix)
{
	static std::uint64_t sequence = 0;
	for (int attempt = 0; attempt < 32; ++attempt)
	{
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		const auto candidate = std::filesystem::temp_directory_path()
			/ (std::string(prefix) + "_" + std::to_string(stamp) + "_"
				+ std::to_string(sequence++));
		std::error_code error;
		if (std::filesystem::create_directory(candidate, error)) return candidate;
		if (error && error != std::errc::file_exists)
		{
			throw std::runtime_error("unable to create isolated capsule test directory: "
				+ error.message());
		}
	}
	throw std::runtime_error("unable to allocate a unique capsule test directory");
}

static AutomatiaBugCapsule::Manifest manifest()
{
	AutomatiaBugCapsule::Manifest value;
	value.createdByBuild = "test-build";
	value.createdAt = "2026-10-09T00:00:00Z";
	value.map = "Start Map";
	value.mapInstance = "Start Map#world";
	value.level = 0;
	value.checkpointTick = 100;
	value.failureTick = 103;
	value.platform = "test";
	return value;
}

int main(int argc, char** argv)
{
	std::string error;
	const auto fail = [](const int line)
	{
		std::fprintf(stderr, "Automatia bug capsule test failed at line %d\n", line);
		return 1;
	};
	if (argc == 2)
	{
		AutomatiaBugCapsule::LoadedCapsule preserved;
		if (!AutomatiaBugCapsule::load(argv[1], preserved, error)) return 2;
		assert(preserved.checkpoint["timing"]["ticks"] == 1211);
		assert(preserved.checkpoint["timing"]["secret_level"] == false);
		assert(preserved.hasMcpActionStream);
		assert(preserved.mcpActionStream.events.size() == 2);
		assert(preserved.mcpActionStream.checkpointTick == 1211);
		assert(preserved.mcpActionStream.events[0].tick == 2778);
		assert(preserved.mcpActionStream.events[1].tick == 2788);
		AutomatiaReplay::ActionStreamPlayback playback;
		if (!playback.start(preserved.mcpActionStream,
			preserved.manifest.createdByBuild, 1280, 720, error)) return 3;
		AutomatiaReplay::ActionEvent event;
		bool available = false;
		if (!playback.next(1221, true, event, available, error) || available) return 4;
		if (!playback.next(1231, true, event, available, error) || available) return 5;
		if (!playback.next(2778, true, event, available, error)
			|| !available || event.type != "key_down" || event.key != "W") return 6;
		if (!playback.next(2787, true, event, available, error) || available) return 7;
		if (!playback.next(2788, true, event, available, error)
			|| !available || event.type != "key_up" || event.key != "W") return 8;
		return 0;
	}
	Json manifestDocument;
	if (!AutomatiaBugCapsule::manifestToJson(manifest(), manifestDocument, error)) return fail(__LINE__);
	AutomatiaBugCapsule::Manifest parsedManifest;
	if (!AutomatiaBugCapsule::manifestFromJson(manifestDocument, parsedManifest, error)) return fail(__LINE__);
	assert(parsedManifest.mapInstance == "Start Map#world");
	auto legacyManifest = manifest();
	legacyManifest.replayVersion = 1;
	if (!AutomatiaBugCapsule::manifestToJson(legacyManifest, manifestDocument, error)
		|| !AutomatiaBugCapsule::manifestFromJson(
			manifestDocument, parsedManifest, error)) return fail(__LINE__);
	assert(parsedManifest.replayVersion == 1);
	manifestDocument["future_optional_field"] = "ignored-by-version-1";
	if (!AutomatiaBugCapsule::manifestFromJson(manifestDocument, parsedManifest, error)) return fail(__LINE__);

	AutomatiaEvidence::Snapshot fullSnapshot;
	fullSnapshot.tick = 100;
	fullSnapshot.map = "Start Map";
	fullSnapshot.mapInstance = "Start Map#world";
	fullSnapshot.mapSeed = 7;
	fullSnapshot.player.entityUid = 10;
	fullSnapshot.player.x = 1.0;
	fullSnapshot.player.y = 2.0;
	fullSnapshot.player.z = 3.0;
	fullSnapshot.player.selectedHotbar = 0;
	fullSnapshot.player.runtimeStat.complete = true;
	fullSnapshot.player.spellMechanics.complete = true;
	fullSnapshot.player.spellMechanics.sustainedSpellMpUsed = {7, 8, 9};
	fullSnapshot.player.spellMechanics.baseSpellMpUsed = {10, 11, 12};
	fullSnapshot.player.spellMechanics.sustainedSpellIdCounters = {
		{SPELL_LIGHT, 33.5}, {SPELL_DEEP_SHADE, 64.25}};
	fullSnapshot.player.spellMechanics.baseSpellLevelUpProcs = {{SPELL_LIGHT, 2}};
	fullSnapshot.player.spellMechanics.escalatingSpellRngRolls = {{SPELL_LIGHT, 3}};
	auto& compendiumProgress = fullSnapshot.player.compendiumProgress;
	compendiumProgress.complete = true;
	compendiumProgress.itemEvents["item_events"][7] = 3;
	compendiumProgress.itemEvents["item_events"][11] = -2;
	compendiumProgress.floorEvents[-3]["floor_events"][13] = 5;
	compendiumProgress.playerDistAccum = 12.5;
	compendiumProgress.playerSneakTime = 17;
	compendiumProgress.playerAliveTimeMoving = 19;
	compendiumProgress.playerAliveTimeStopped = 23;
	compendiumProgress.playerAliveTimeTotal = 29;
	compendiumProgress.playerGameTimeTotal = 31;
	compendiumProgress.playerEquipSlotTime[TOOL_DUCK] = 37;
	compendiumProgress.allyTimeSpent[GYROBOT] = 41;
	fullSnapshot.player.runtimeStat.miscFlags.resize(32);
	fullSnapshot.player.runtimeStat.levelStatBonuses.resize(6);
	fullSnapshot.player.runtimeStat.levelStatTimers.resize(12);
	fullSnapshot.player.runtimeStat.proficiencies.resize(16);
	fullSnapshot.player.runtimeStat.effectAccretionTimes.resize(160);
	fullSnapshot.player.inventory.push_back({"", 4, 1, -1, 2, 7, 20, 0, 1, true});
	fullSnapshot.player.equipment.push_back({"", 5, 1, 0, 1, 9, 21, 0, 0, true});
	fullSnapshot.player.equipmentSlots = {"helmet"};
	const auto originalHashes = AutomatiaEvidence::hashSnapshot(fullSnapshot);
	fullSnapshot.player.equipment[0].ownerUid = 10;
	fullSnapshot.player.equipment[0].interactNpcUid = 10;
	fullSnapshot.player.equipment[0].forcedPickup = true;
	fullSnapshot.player.equipment[0].droppable = false;
	fullSnapshot.player.equipment[0].soldToShop = true;
	fullSnapshot.player.equipment[0].hiddenFromShop = true;
	fullSnapshot.player.equipment[0].notifyIcon = true;
	fullSnapshot.player.equipment[0].spellNotifyIcon = true;
	fullSnapshot.player.equipment[0].tradingSkillRequirement = 42;
	fullSnapshot.player.equipment[0].specialShopConsumable = true;
	const auto ownedHashes = AutomatiaEvidence::hashSnapshot(fullSnapshot);
	assert(originalHashes.categories.at("INVENTORY")
		== ownedHashes.categories.at("INVENTORY"));
	fullSnapshot.player.normalHotbarItemUids = {20, 0};
	fullSnapshot.player.magicHotbarItemUids = {0, 0};
	fullSnapshot.player.alternateHotbarItemUids = {{0, 0}};
	AutomatiaEvidence::EntityState parent;
	parent.uid = 10;
	parent.persistentId = 7;
	parent.kind = "sprite:1";
	parent.sprite = 1;
	parent.skills = {0, 2};
	parent.floatingSkills = {0.0, 1.5};
	parent.flags.assign(24, 0);
	parent.ticks = 580;
	AutomatiaEvidence::EntityState child = parent;
	child.uid = 11;
	child.persistentId = 7;
	child.sprite = 2;
	child.kind = "sprite:2";
	child.parentUid = 10;
	child.ticks = 14;
	fullSnapshot.entities = {parent, child};
	for (const char* streamName : {"local", "net", "map", "map_server", "map_sequence"})
	{
		AutomatiaEvidence::RngState rng;
		rng.name = streamName;
		rng.seeded = true;
		rng.seedSize = 16;
		rng.bytesRead = 48;
		fullSnapshot.rng.push_back(rng);
	}
	Json fullRuntimeState;
	if (!AutomatiaBugCapsule::makeFullRuntimeState(
		fullSnapshot, 12, 22, fullRuntimeState, error))
	{
		std::fprintf(stderr, "full runtime state fixture failed: %s\n", error.c_str());
		return fail(__LINE__);
	}
	assert(fullRuntimeState["schema_version"]
		== AutomatiaBugCapsule::FULL_STATE_SCHEMA_VERSION);
	assert(fullRuntimeState["identity_strategy"] == "exact_runtime_uid_preservation");
	assert(fullRuntimeState["player"]["spell_mechanics"]["sustained_spell_mp_used"]
		== Json::array({7, 8, 9}));
	assert(fullRuntimeState["player"]["spell_mechanics"]["base_spell_mp_used"]
		== Json::array({10, 11, 12}));
	assert(fullRuntimeState["player"]["spell_mechanics"]["sustained_spell_id_counters"][0]
		== Json::array({SPELL_LIGHT, 33.5}));
	assert(fullRuntimeState["hash_version"] == AutomatiaEvidence::HASH_VERSION);
	assert(fullRuntimeState["capture_scope"] == "canonical_hash_contract_v14");
	Json legacyV6State = fullRuntimeState;
	legacyV6State["hash_version"] = 6U;
	legacyV6State["capture_scope"] = "canonical_hash_contract_v6";
	Json legacyV6Categories = Json::object();
	const auto legacyV6Hashes = AutomatiaEvidence::hashSnapshot(fullSnapshot, 6);
	for (const auto& category : legacyV6Hashes.categories)
	{
		legacyV6Categories[category.first] = AutomatiaEvidence::hashToHex(category.second);
	}
	legacyV6State["canonical_hashes"] = std::move(legacyV6Categories);
	if (!AutomatiaBugCapsule::validateFullRuntimeState(
		legacyV6State, fullSnapshot.mapInstance, fullSnapshot.tick, error))
	{
		std::fprintf(stderr, "legacy hash-v6 state was rejected: %s\n", error.c_str());
		return fail(__LINE__);
	}
	Json legacyV7State = fullRuntimeState;
	legacyV7State["hash_version"] = 7U;
	legacyV7State["capture_scope"] = "canonical_hash_contract_v7";
	Json legacyV7Categories = Json::object();
	const auto legacyV7Hashes = AutomatiaEvidence::hashSnapshot(fullSnapshot, 7);
	for (const auto& category : legacyV7Hashes.categories)
	{
		legacyV7Categories[category.first] = AutomatiaEvidence::hashToHex(category.second);
	}
	legacyV7State["canonical_hashes"] = std::move(legacyV7Categories);
	if (!AutomatiaBugCapsule::validateFullRuntimeState(
		legacyV7State, fullSnapshot.mapInstance, fullSnapshot.tick, error))
	{
		std::fprintf(stderr, "legacy hash-v7 state was rejected: %s\n", error.c_str());
		return fail(__LINE__);
	}
	Json legacyV8State = fullRuntimeState;
	legacyV8State["hash_version"] = 8U;
	legacyV8State["capture_scope"] = "canonical_hash_contract_v8";
	Json legacyV8Categories = Json::object();
	const auto legacyV8Hashes = AutomatiaEvidence::hashSnapshot(fullSnapshot, 8);
	for (const auto& category : legacyV8Hashes.categories)
	{
		legacyV8Categories[category.first] = AutomatiaEvidence::hashToHex(category.second);
	}
	legacyV8State["canonical_hashes"] = std::move(legacyV8Categories);
	if (!AutomatiaBugCapsule::validateFullRuntimeState(
		legacyV8State, fullSnapshot.mapInstance, fullSnapshot.tick, error))
	{
		std::fprintf(stderr, "legacy hash-v8 state was rejected: %s\n", error.c_str());
		return fail(__LINE__);
	}
	Json legacyV9State = fullRuntimeState;
	legacyV9State["hash_version"] = 9U;
	legacyV9State["capture_scope"] = "canonical_hash_contract_v9";
	Json legacyV9Categories = Json::object();
	const auto legacyV9Hashes = AutomatiaEvidence::hashSnapshot(fullSnapshot, 9);
	for (const auto& category : legacyV9Hashes.categories)
	{
		legacyV9Categories[category.first] = AutomatiaEvidence::hashToHex(category.second);
	}
	legacyV9State["canonical_hashes"] = std::move(legacyV9Categories);
	if (!AutomatiaBugCapsule::validateFullRuntimeState(
		legacyV9State, fullSnapshot.mapInstance, fullSnapshot.tick, error))
	{
		std::fprintf(stderr, "legacy hash-v9 state was rejected: %s\n", error.c_str());
		return fail(__LINE__);
	}
	Json legacyV10State = fullRuntimeState;
	legacyV10State["hash_version"] = 10U;
	legacyV10State["capture_scope"] = "canonical_hash_contract_v10";
	Json legacyV10Categories = Json::object();
	const auto legacyV10Hashes = AutomatiaEvidence::hashSnapshot(fullSnapshot, 10);
	for (const auto& category : legacyV10Hashes.categories)
	{
		legacyV10Categories[category.first] = AutomatiaEvidence::hashToHex(category.second);
	}
	legacyV10State["canonical_hashes"] = std::move(legacyV10Categories);
	if (!AutomatiaBugCapsule::validateFullRuntimeState(
		legacyV10State, fullSnapshot.mapInstance, fullSnapshot.tick, error))
	{
		std::fprintf(stderr, "legacy hash-v10 state was rejected: %s\n", error.c_str());
		return fail(__LINE__);
	}
	Json legacyV11State = fullRuntimeState;
	legacyV11State["hash_version"] = 11U;
	legacyV11State["capture_scope"] = "canonical_hash_contract_v11";
	Json legacyV11Categories = Json::object();
	const auto legacyV11Hashes = AutomatiaEvidence::hashSnapshot(fullSnapshot, 11);
	for (const auto& category : legacyV11Hashes.categories)
	{
		legacyV11Categories[category.first] = AutomatiaEvidence::hashToHex(category.second);
	}
	legacyV11State["canonical_hashes"] = std::move(legacyV11Categories);
	if (!AutomatiaBugCapsule::validateFullRuntimeState(
		legacyV11State, fullSnapshot.mapInstance, fullSnapshot.tick, error))
	{
		std::fprintf(stderr, "legacy hash-v11 state was rejected: %s\n", error.c_str());
		return fail(__LINE__);
	}
	Json legacyV13State = fullRuntimeState;
	legacyV13State["hash_version"] = 13U;
	legacyV13State["capture_scope"] = "canonical_hash_contract_v13";
	Json legacyV13Categories = Json::object();
	const auto legacyV13Hashes = AutomatiaEvidence::hashSnapshot(fullSnapshot, 13);
	for (const auto& category : legacyV13Hashes.categories)
	{
		legacyV13Categories[category.first] = AutomatiaEvidence::hashToHex(category.second);
	}
	legacyV13State["canonical_hashes"] = std::move(legacyV13Categories);
	if (!AutomatiaBugCapsule::validateFullRuntimeState(
		legacyV13State, fullSnapshot.mapInstance, fullSnapshot.tick, error))
	{
		std::fprintf(stderr, "legacy hash-v13 state was rejected: %s\n", error.c_str());
		return fail(__LINE__);
	}
	assert(fullRuntimeState.contains("runtime_restore_supported")
		&& fullRuntimeState["runtime_restore_supported"] == false);
	auto partialMonsterSnapshot = fullSnapshot;
	partialMonsterSnapshot.entities[0].nonPlayerStat.source = "entity_child";
	partialMonsterSnapshot.entities[0].nonPlayerStat.present = true;
	partialMonsterSnapshot.entities[0].nonPlayerStat.hp = 34;
	Json partialMonsterCapsule;
	if (AutomatiaBugCapsule::makeFullRuntimeState(
		partialMonsterSnapshot, 12, 22, partialMonsterCapsule, error))
		return fail(__LINE__);
	assert(error.find("partial non-player Stat") != std::string::npos);
	auto falselyCompleteMonsterSnapshot = partialMonsterSnapshot;
	falselyCompleteMonsterSnapshot.entities[0].nonPlayerStat.complete = true;
	Json falselyCompleteMonsterCapsule;
	if (AutomatiaBugCapsule::makeFullRuntimeState(
		falselyCompleteMonsterSnapshot, 12, 22,
		falselyCompleteMonsterCapsule, error))
		return fail(__LINE__);
	assert(error.find("partial non-player Stat") != std::string::npos);
	Json falselyAdvertisedRestoreSupport = fullRuntimeState;
	falselyAdvertisedRestoreSupport["runtime_restore_supported"] = true;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		falselyAdvertisedRestoreSupport,
		fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	Json missingRestoreSupportMarker = fullRuntimeState;
	missingRestoreSupportMarker.erase("runtime_restore_supported");
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingRestoreSupportMarker,
		fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	assert(fullRuntimeState["player"]["compendium_progress"]["item_events"][0][0]
		== "item_events");
	assert(fullRuntimeState["player"]["compendium_progress"]["item_events"][0][1][1]
		== Json::array({11, -2}));
	assert(fullRuntimeState["player"]["compendium_progress"]["floor_events"][0][0]
		== -3);
	assert(fullRuntimeState["player"]["compendium_progress"]["player_dist_accum"]
		== 12.5);
	Json missingCompendiumProgress = fullRuntimeState;
	missingCompendiumProgress["player"].erase("compendium_progress");
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingCompendiumProgress, fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	Json malformedCompendiumProgress = fullRuntimeState;
	malformedCompendiumProgress["player"]["compendium_progress"]
		["player_alive_time_stopped"] = -1;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		malformedCompendiumProgress, fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	Json duplicateCompendiumCategory = fullRuntimeState;
	duplicateCompendiumCategory["player"]["compendium_progress"]["item_events"]
		.push_back(duplicateCompendiumCategory["player"]["compendium_progress"]
			["item_events"][0]);
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		duplicateCompendiumCategory, fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	Json embeddedNulCompendiumCategory = fullRuntimeState;
	embeddedNulCompendiumCategory["player"]["compendium_progress"]["item_events"][0][0]
		= std::string("bad\0name", 8);
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		embeddedNulCompendiumCategory, fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	auto changedProgressSnapshot = fullSnapshot;
	changedProgressSnapshot.player.compendiumProgress.playerAliveTimeStopped++;
	const auto changedProgressHashes = AutomatiaEvidence::hashSnapshot(changedProgressSnapshot);
	assert(changedProgressHashes.categories.at("PLAYER_RUNTIME")
		!= ownedHashes.categories.at("PLAYER_RUNTIME"));
	assert(fullRuntimeState["entities"][0]["runtime_uid"] == 10);
	assert(fullRuntimeState["entities"][0]["identity"] == "runtime:10");
	assert(fullRuntimeState["entities"][0]["canonical_hash_identity"] == "persistent:7");
	assert(fullRuntimeState["entities"][1]["identity"] == "runtime:11");
	assert(fullRuntimeState["entities"][1]["canonical_hash_identity"] == "persistent:7");
	assert(fullRuntimeState["entities"][0]["child_uids"][0] == 11);
	assert(fullRuntimeState["entities"][1]["age_ticks"] == 14);
	assert(fullRuntimeState["inventories"][1]["equipment_slot"] == "helmet");
	assert(fullRuntimeState["inventories"][1]["owner_uid"] == 10);
	assert(fullRuntimeState["inventories"][1]["interact_npc_uid"] == 10);
	assert(fullRuntimeState["inventories"][1]["trading_skill_requirement"] == 42);
	Json missingItemMetadata = fullRuntimeState;
	missingItemMetadata["inventories"][1].erase("droppable");
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingItemMetadata, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json invalidItemMetadata = fullRuntimeState;
	invalidItemMetadata["inventories"][1]["trading_skill_requirement"] = 256;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		invalidItemMetadata, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json oldItemSchema = fullRuntimeState;
	oldItemSchema["schema_version"] = 9U;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		oldItemSchema, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json missingOwner = fullRuntimeState;
	missingOwner["inventories"][1].erase("owner_uid");
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingOwner, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json invalidOwner = fullRuntimeState;
	invalidOwner["inventories"][1]["owner_uid"] = 4294967296ULL;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		invalidOwner, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json staleOwnerSchema = fullRuntimeState;
	staleOwnerSchema["schema_version"] = 8U;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		staleOwnerSchema, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	assert(AutomatiaBugCapsule::validateFullRuntimeState(
		fullRuntimeState, fullSnapshot.mapInstance, fullSnapshot.tick, error));
	AutomatiaEvidence::PlayerState parsedPrimaryPlayer;
	if (!AutomatiaBugCapsule::parseFullRuntimePlayerState(fullRuntimeState,
		fullSnapshot.mapInstance, fullSnapshot.tick, parsedPrimaryPlayer, error))
	{
		std::fprintf(stderr, "primary runtime Player parse failed: %s\n", error.c_str());
		return fail(__LINE__);
	}
	assert(parsedPrimaryPlayer.compendiumProgress.complete);
	assert(parsedPrimaryPlayer.compendiumProgress.itemEvents
		== fullSnapshot.player.compendiumProgress.itemEvents);
	assert(parsedPrimaryPlayer.compendiumProgress.floorEvents
		== fullSnapshot.player.compendiumProgress.floorEvents);
	assert(parsedPrimaryPlayer.compendiumProgress.playerGameTimeTotal
		== fullSnapshot.player.compendiumProgress.playerGameTimeTotal);
	Json malformedSpellMechanics = fullRuntimeState;
	malformedSpellMechanics["player"]["spell_mechanics"]
		["sustained_spell_id_counters"][1][0] = SPELL_LIGHT;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		malformedSpellMechanics, fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	Json missingSpellMechanics = fullRuntimeState;
	missingSpellMechanics["player"].erase("spell_mechanics");
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingSpellMechanics, fullSnapshot.mapInstance, fullSnapshot.tick, error))
		return fail(__LINE__);
	AutomatiaEvidence::Snapshot multiSlotSnapshot = fullSnapshot;
	multiSlotSnapshot.playerSlots.push_back(multiSlotSnapshot.player);
	AutomatiaEvidence::PlayerState secondPlayer = multiSlotSnapshot.player;
	secondPlayer.slot = 1;
	secondPlayer.entityUid = 11;
	secondPlayer.inventory[0].uid = 30;
	secondPlayer.equipment[0].uid = 31;
	secondPlayer.normalHotbarItemUids[0] = 30;
	secondPlayer.runtimeStat.gold++;
	multiSlotSnapshot.playerSlots.push_back(secondPlayer);
	Json multiSlotRuntimeState;
	if (!AutomatiaBugCapsule::makeFullRuntimeState(
		multiSlotSnapshot, 12, 32, multiSlotRuntimeState, error)) return fail(__LINE__);
	std::vector<AutomatiaEvidence::PlayerState> parsedSlots;
	if (!AutomatiaBugCapsule::parseFullRuntimePlayerSlotStates(
		multiSlotRuntimeState, multiSlotSnapshot.mapInstance,
		multiSlotSnapshot.tick, parsedSlots, error))
	{
		std::fprintf(stderr, "multi-slot runtime hash parse failed: %s\n", error.c_str());
		return fail(__LINE__);
	}
	assert(parsedSlots.size() == 2);
	assert(parsedSlots[0].compendiumProgress.complete);
	assert(parsedSlots[0].compendiumProgress.itemEvents
		== fullSnapshot.player.compendiumProgress.itemEvents);
	assert(parsedSlots[0].compendiumProgress.floorEvents
		== fullSnapshot.player.compendiumProgress.floorEvents);
	assert(parsedSlots[0].compendiumProgress.playerDistAccum
		== fullSnapshot.player.compendiumProgress.playerDistAccum);
	assert(parsedSlots[0].compendiumProgress.playerSneakTime
		== fullSnapshot.player.compendiumProgress.playerSneakTime);
	assert(parsedSlots[0].compendiumProgress.playerAliveTimeMoving
		== fullSnapshot.player.compendiumProgress.playerAliveTimeMoving);
	assert(parsedSlots[0].compendiumProgress.playerAliveTimeStopped
		== fullSnapshot.player.compendiumProgress.playerAliveTimeStopped);
	assert(parsedSlots[0].compendiumProgress.playerAliveTimeTotal
		== fullSnapshot.player.compendiumProgress.playerAliveTimeTotal);
	assert(parsedSlots[0].compendiumProgress.playerGameTimeTotal
		== fullSnapshot.player.compendiumProgress.playerGameTimeTotal);
	assert(parsedSlots[0].compendiumProgress.playerEquipSlotTime
		== fullSnapshot.player.compendiumProgress.playerEquipSlotTime);
	assert(parsedSlots[0].compendiumProgress.allyTimeSpent
		== fullSnapshot.player.compendiumProgress.allyTimeSpent);
	assert(parsedSlots[0].spellMechanics.complete);
	assert(parsedSlots[0].spellMechanics.sustainedSpellMpUsed
		== fullSnapshot.player.spellMechanics.sustainedSpellMpUsed);
	assert(parsedSlots[0].spellMechanics.sustainedSpellIdCounters
		== fullSnapshot.player.spellMechanics.sustainedSpellIdCounters);
	assert(parsedSlots[0].spellMechanics.baseSpellLevelUpProcs
		== fullSnapshot.player.spellMechanics.baseSpellLevelUpProcs);
	assert(parsedSlots[0].spellMechanics.escalatingSpellRngRolls
		== fullSnapshot.player.spellMechanics.escalatingSpellRngRolls);
	assert(multiSlotRuntimeState["canonical_hashes"]["PLAYER_RUNTIME"]
		!= multiSlotRuntimeState["player_slots"][0]["canonical_hashes"]["PLAYER_RUNTIME"]);
	Json inconsistentRosterHash = multiSlotRuntimeState;
	std::string& rosterHash = inconsistentRosterHash["canonical_hashes"]
		["PLAYER_RUNTIME"].get_ref<std::string&>();
	rosterHash.back() = rosterHash.back() == '0' ? '1' : '0';
	if (AutomatiaBugCapsule::parseFullRuntimePlayerSlotStates(
		inconsistentRosterHash, multiSlotSnapshot.mapInstance,
		multiSlotSnapshot.tick, parsedSlots, error)) return fail(__LINE__);
	AutomatiaEvidence::Snapshot equipmentAliasSnapshot = fullSnapshot;
	equipmentAliasSnapshot.player.equipment = {
		equipmentAliasSnapshot.player.inventory.front()};
	equipmentAliasSnapshot.player.equipmentSlots = {"helmet"};
	Json equipmentAliasRuntimeState;
	if (!AutomatiaBugCapsule::makeFullRuntimeState(
		equipmentAliasSnapshot, 12, 22, equipmentAliasRuntimeState, error))
	{
		std::fprintf(stderr, "equipment alias fixture failed: %s\n", error.c_str());
		return fail(__LINE__);
	}
	assert(equipmentAliasRuntimeState["schema_version"]
		== AutomatiaBugCapsule::FULL_STATE_SCHEMA_VERSION);
	assert(equipmentAliasRuntimeState["inventories"].size()
		== fullRuntimeState["inventories"].size() - 1);
	assert(equipmentAliasRuntimeState["player"]["equipment_bindings"].size() == 1);
	assert(equipmentAliasRuntimeState["player"]["equipment_bindings"][0]["item_uid"] == 20);
	AutomatiaEvidence::PlayerState parsedEquipmentAlias;
	if (!AutomatiaBugCapsule::parseFullRuntimePlayerState(
		equipmentAliasRuntimeState, equipmentAliasSnapshot.mapInstance,
		equipmentAliasSnapshot.tick, parsedEquipmentAlias, error))
	{
		std::fprintf(stderr, "equipment alias parse failed: %s\n", error.c_str());
		return fail(__LINE__);
	}
	assert(parsedEquipmentAlias.inventory.size() == 1);
	assert(parsedEquipmentAlias.equipment.size() == 1);
	assert(parsedEquipmentAlias.equipmentSlots[0] == "helmet");
	assert(parsedEquipmentAlias.inventory[0].uid == parsedEquipmentAlias.equipment[0].uid);
	AutomatiaEvidence::Snapshot mismatchedEquipmentAlias = equipmentAliasSnapshot;
	++mismatchedEquipmentAlias.player.equipment[0].count;
	if (AutomatiaBugCapsule::makeFullRuntimeState(
		mismatchedEquipmentAlias, 12, 22, equipmentAliasRuntimeState, error)) return fail(__LINE__);
	Json duplicateEntityUid = fullRuntimeState;
	duplicateEntityUid["entities"][1]["runtime_uid"] = 10;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		duplicateEntityUid, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json wrongIdentityLabel = fullRuntimeState;
	wrongIdentityLabel["entities"][0]["identity"] = "persistent:7";
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		wrongIdentityLabel, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json nonFiniteEntity = fullRuntimeState;
	nonFiniteEntity["entities"][0]["position"][2] = std::numeric_limits<double>::infinity();
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		nonFiniteEntity, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json missingCanonicalHash = fullRuntimeState;
	missingCanonicalHash["canonical_hashes"].erase("RNG");
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingCanonicalHash, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json missingAggregatePlayerHash = fullRuntimeState;
	missingAggregatePlayerHash["canonical_hashes"].erase("PLAYER_RUNTIME");
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingAggregatePlayerHash, fullSnapshot.mapInstance,
		fullSnapshot.tick, error)) return fail(__LINE__);
	Json unexpectedAggregatePlayerHash = fullRuntimeState;
	unexpectedAggregatePlayerHash["canonical_hashes"]["UNEXPECTED"] = "0x0000000000000000";
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		unexpectedAggregatePlayerHash, fullSnapshot.mapInstance,
		fullSnapshot.tick, error)) return fail(__LINE__);
	Json missingHotbarItem = fullRuntimeState;
	missingHotbarItem["player"]["normal_hotbar_item_uids"][0] = 999;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingHotbarItem, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json invalidRngByte = fullRuntimeState;
	invalidRngByte["rng_streams"][0]["seed"][0] = 256;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		invalidRngByte, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json missingParent = fullRuntimeState;
	missingParent["entities"][1]["parent_uid"] = 99;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingParent, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json duplicateItemUid = fullRuntimeState;
	duplicateItemUid["inventories"][1]["uid"] = 20;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		duplicateItemUid, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json allocatorCollision = fullRuntimeState;
	allocatorCollision["allocators"]["entity_uids_next"] = 11;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		allocatorCollision, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json missingRng = fullRuntimeState;
	missingRng["rng_streams"].erase(missingRng["rng_streams"].begin());
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		missingRng, fullSnapshot.mapInstance, fullSnapshot.tick, error)) return fail(__LINE__);
	Json wrongTick = fullRuntimeState;
	if (AutomatiaBugCapsule::validateFullRuntimeState(
		wrongTick, fullSnapshot.mapInstance, fullSnapshot.tick + 1, error)) return fail(__LINE__);
	AutomatiaEvidence::Snapshot incompleteState = fullSnapshot;
	incompleteState.entities[0].textCaptureTruncated = true;
	if (AutomatiaBugCapsule::makeFullRuntimeState(
		incompleteState, 12, 22, fullRuntimeState, error)) return fail(__LINE__);

	Json worldSnapshot = {{"format", "barony-automatia-world"}};
	const std::string validSamFingerprint = "addon@1.2.3+0123456789abcdef";
	AutomatiaBugCapsule::stampSamFingerprint(worldSnapshot, validSamFingerprint);
	if (!AutomatiaBugCapsule::validateSamFingerprintFormat(validSamFingerprint, error)
		|| !AutomatiaBugCapsule::validateSamFingerprint(worldSnapshot, validSamFingerprint, error)) return fail(__LINE__);
	if (AutomatiaBugCapsule::validateSamFingerprintFormat("addon@1.2.3+xyz", error)
		|| AutomatiaBugCapsule::validateSamFingerprintFormat("z@1;a@1", error)
		|| !AutomatiaBugCapsule::validateSamFingerprintFormat("", error)) return fail(__LINE__);
	if (AutomatiaBugCapsule::validateSamFingerprint(
		worldSnapshot, "other@1.0.0", error)) return fail(__LINE__);
	assert(error.find("fingerprint") != std::string::npos);
	Json missingFingerprint = {{"format", "barony-automatia-world"}};
	if (AutomatiaBugCapsule::validateSamFingerprint(
		missingFingerprint, validSamFingerprint, error)) return fail(__LINE__);
	AutomatiaBugCapsule::stampSamFingerprint(worldSnapshot, "");
	if (!AutomatiaBugCapsule::validateSamFingerprint(worldSnapshot, "", error)) return fail(__LINE__);
	AutomatiaBugCapsule::stampSamFingerprint(worldSnapshot, validSamFingerprint);

	AutomatiaReplay::Log replay;
	replay.checkpointTick = 100;
	replay.failureTick = 103;
	replay.frames = {
		{100, {{"MoveForward", 1.0f, true}}},
		{101, {{"MoveForward", 0.0f, false}}},
		{103, {{"Use", 0.0f, true}}}
	};
	Json checkpoint = {
		{"format", "barony-automatia-checkpoint"},
		{"checkpoint_version", 1},
		{"session_id", "123"},
		{"map", "Start Map"},
		{"map_instance", "Start Map#world"},
		{"character_file", "character.json"},
		{"player", {{"position", {1.0, 2.0, 3.0}}, {"rotation", {0.0, 0.0, 0.0}},
			{"velocity", {0.0, 0.0, 0.0}}, {"playable_floor", 0},
			{"authored_map_layer", 0}, {"entity_uid", 1u}}},
		{"world", worldSnapshot},
		{"rng", {{"local", Json::object()}, {"net", Json::object()},
			{"map", Json::object()}, {"map_server", Json::object()},
			{"map_sequence", Json::object()}}},
		{"timing", {{"ticks", 100u}, {"completion_time", 100u},
			{"current_level", 0}, {"secret_level", false}, {"map_seed", 7u}}}
	};
	checkpoint["world"]["session_id"] = "123";
	Json diagnostics = {{"test", true}};
	Json character = {{"magic_cookie", "BARONYJSONSAVE"}, {"gamekey", 123u},
		{"players", Json::array({Json::object()})}, {"players_connected", {1}}};
	AutomatiaBugCapsule::TimingState timingState;
	if (!AutomatiaBugCapsule::parseTimingState(checkpoint["timing"], timingState, error)
		|| timingState.ticks != 100 || timingState.completionTime != 100
		|| timingState.currentLevel != 0 || timingState.secretLevel
		|| timingState.mapSeed != 7) return fail(__LINE__);
	if (!AutomatiaBugCapsule::validateRestorePreflight(
		checkpoint, character, manifest(), error)) return fail(__LINE__);
	Json checkpointV2 = checkpoint;
	checkpointV2["checkpoint_version"] = AutomatiaBugCapsule::FULL_STATE_CHECKPOINT_VERSION;
	checkpointV2["player"]["slot"] = fullSnapshot.player.slot;
	checkpointV2["player"]["entity_uid"] = fullSnapshot.player.entityUid;
	checkpointV2["runtime_state"] = fullRuntimeState;
	if (!AutomatiaBugCapsule::validateRestorePreflight(
		checkpointV2, character, manifest(), error)) return fail(__LINE__);
	for (const char* field : {"slot", "position", "rotation", "velocity",
		"playable_floor", "authored_map_layer"})
	{
		Json inconsistent = checkpointV2;
		inconsistent["player"][field] = nullptr;
		if (AutomatiaBugCapsule::validateRestorePreflight(
			inconsistent, character, manifest(), error)) return fail(__LINE__);
		assert(error.find(field) != std::string::npos);
	}
	Json inconsistentSeed = checkpointV2;
	inconsistentSeed["timing"]["map_seed"] = 8u;
	if (AutomatiaBugCapsule::validateRestorePreflight(
		inconsistentSeed, character, manifest(), error)) return fail(__LINE__);
	Json unsupportedRuntimeSchema = checkpointV2;
	unsupportedRuntimeSchema["runtime_state"]["schema_version"] =
		AutomatiaBugCapsule::FULL_STATE_SCHEMA_VERSION + 1;
	if (AutomatiaBugCapsule::validateRestorePreflight(
		unsupportedRuntimeSchema, character, manifest(), error)) return fail(__LINE__);
	for (const char* field : {"ticks", "completion_time", "current_level",
		"secret_level", "map_seed"})
	{
		Json invalidTiming = checkpoint["timing"];
		invalidTiming.erase(field);
		if (AutomatiaBugCapsule::parseTimingState(invalidTiming, timingState, error)) return fail(__LINE__);
	}
	for (const Json invalid : {
		Json{{"ticks", 100u}, {"completion_time", 100u}, {"current_level", 0},
			{"secret_level", 0}, {"map_seed", 7u}},
		Json{{"ticks", -1}, {"completion_time", 100u}, {"current_level", 0},
			{"secret_level", false}, {"map_seed", 7u}},
		Json{{"ticks", 100u}, {"completion_time", 100u}, {"current_level", 0},
			{"secret_level", false}, {"map_seed", 4294967296ULL}},
		Json{{"ticks", 100u}, {"completion_time", 100u}, {"current_level", 2147483648LL},
			{"secret_level", false}, {"map_seed", 7u}}
	})
	{
		if (AutomatiaBugCapsule::parseTimingState(invalid, timingState, error)) return fail(__LINE__);
	}
	Json boundaryTiming = {{"ticks", 4294967295ULL},
		{"completion_time", 4294967295ULL}, {"current_level", -2147483648LL},
		{"secret_level", true}, {"map_seed", 4294967295ULL}};
	if (!AutomatiaBugCapsule::parseTimingState(boundaryTiming, timingState, error)
		|| timingState.ticks != 4294967295U
		|| timingState.currentLevel != std::numeric_limits<std::int32_t>::min()
		|| !timingState.secretLevel) return fail(__LINE__);
	Json mismatchedTick = checkpoint;
	mismatchedTick["timing"]["ticks"] = 99;
	if (AutomatiaBugCapsule::validateRestorePreflight(
		mismatchedTick, character, manifest(), error)) return fail(__LINE__);
	assert(error.find("timing") != std::string::npos);
	Json mismatchedLevel = checkpoint;
	mismatchedLevel["timing"]["current_level"] = 1;
	if (AutomatiaBugCapsule::validateRestorePreflight(
		mismatchedLevel, character, manifest(), error)) return fail(__LINE__);
	assert(error.find("timing") != std::string::npos);
	const std::filesystem::path fullStateDirectory =
		createUniqueTemporaryDirectory("barony_automatia_full_state_capsule_test");
	if (!AutomatiaBugCapsule::save(fullStateDirectory.string(), manifest(),
		checkpointV2, replay, diagnostics, error)) return fail(__LINE__);
	{
		std::ofstream output(fullStateDirectory / "character.json", std::ios::binary | std::ios::trunc);
		output << character.dump();
	}
	AutomatiaBugCapsule::LoadedCapsule loadedV2;
	if (!AutomatiaBugCapsule::load(fullStateDirectory.string(), loadedV2, error)
		|| loadedV2.checkpoint["checkpoint_version"]
			!= AutomatiaBugCapsule::FULL_STATE_CHECKPOINT_VERSION) return fail(__LINE__);
	{
		std::ifstream input(fullStateDirectory / "manifest.json", std::ios::binary);
		Json corruptManifest = Json::parse(input);
		corruptManifest["replay_version"] = 1;
		std::ofstream output(fullStateDirectory / "manifest.json",
			std::ios::binary | std::ios::trunc);
		output << corruptManifest.dump();
	}
	if (AutomatiaBugCapsule::load(fullStateDirectory.string(), loadedV2, error))
		return fail(__LINE__);
	assert(error.find("version") != std::string::npos);
	std::filesystem::remove_all(fullStateDirectory);

	AutomatiaReplay::Log replayV1 = replay;
	replayV1.version = 1;
	auto manifestV1 = manifest();
	manifestV1.replayVersion = 1;
	const std::filesystem::path legacyDirectory =
		createUniqueTemporaryDirectory("barony_automatia_capsule_v1_test");
	const auto mismatchedDirectory = std::filesystem::temp_directory_path()
		/ ("barony_automatia_capsule_replay_version_mismatch_"
			+ std::to_string(std::chrono::steady_clock::now()
				.time_since_epoch().count()));
	if (AutomatiaBugCapsule::save(mismatchedDirectory.string(), manifestV1,
		checkpoint, replay, diagnostics, error)) return fail(__LINE__);
	assert(error.find("version") != std::string::npos);
	if (std::filesystem::exists(mismatchedDirectory)) return fail(__LINE__);
	if (!AutomatiaBugCapsule::save(legacyDirectory.string(), manifestV1,
		checkpoint, replayV1, diagnostics, error)) return fail(__LINE__);
	{
		std::ofstream output(legacyDirectory / "character.json",
			std::ios::binary | std::ios::trunc);
		output << character.dump();
	}
	AutomatiaBugCapsule::LoadedCapsule loadedV1;
	if (!AutomatiaBugCapsule::load(legacyDirectory.string(), loadedV1, error)
		|| loadedV1.manifest.replayVersion != 1
		|| loadedV1.replay.version != 1) return fail(__LINE__);
	std::filesystem::remove_all(legacyDirectory);

	const std::filesystem::path directory =
		createUniqueTemporaryDirectory("barony_automatia_capsule_test");
	if (!AutomatiaBugCapsule::save(
		directory.string(), manifest(), checkpoint, replay, diagnostics, error)) return fail(__LINE__);
	{
		std::ofstream output(directory / "character.json", std::ios::binary | std::ios::trunc);
		output << character.dump();
	}

	AutomatiaBugCapsule::LoadedCapsule loaded;
	if (!AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(loaded.replay.frames.size() == 3);
	assert(loaded.replay.frames[2].actions[0].action == "Use");
	assert(loaded.checkpoint["world"]["sam_fingerprint"] == validSamFingerprint);
	assert(!loaded.hasVrReplay); // adjacent old capsules omit the optional file
	assert(loaded.checkpoint["timing"]["secret_level"] == false);
	{
		std::ifstream input(directory / "checkpoint.json", std::ios::binary);
		Json corrupt = Json::parse(input);
		corrupt["timing"]["secret_level"] = 0;
		std::ofstream output(directory / "checkpoint.json", std::ios::binary | std::ios::trunc);
		output << corrupt.dump();
	}
	loaded.hasVrReplay = loaded.hasNetworkReplay = loaded.hasMcpActionStream = true;
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(error.find("timing") != std::string::npos);
	assert(!loaded.hasVrReplay && !loaded.hasNetworkReplay && !loaded.hasMcpActionStream);
	if (!AutomatiaBugCapsule::save(
		directory.string(), manifest(), checkpoint, replay, diagnostics, error)) return fail(__LINE__);
	assert(!AutomatiaBugCapsule::validateSamFingerprint(
		loaded.checkpoint["world"], "different@1.0.0", error));
	{
		std::ifstream input(directory / "checkpoint.json", std::ios::binary);
		Json corrupt = Json::parse(input);
		corrupt["world"].erase("sam_fingerprint");
		std::ofstream output(directory / "checkpoint.json", std::ios::binary | std::ios::trunc);
		output << corrupt.dump();
	}
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(error.find("S.A.M.") != std::string::npos);
	if (!AutomatiaBugCapsule::save(directory.string(), manifest(), checkpoint, replay, diagnostics, error)) return fail(__LINE__);
	{
		std::ifstream input(directory / "checkpoint.json", std::ios::binary);
		Json corrupt = Json::parse(input);
		corrupt["map_instance"] = "different-world";
		std::ofstream output(directory / "checkpoint.json", std::ios::binary | std::ios::trunc);
		output << corrupt.dump();
	}
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(error.find("inconsistent") != std::string::npos);
	if (!AutomatiaBugCapsule::save(directory.string(), manifest(), checkpoint, replay, diagnostics, error)) return fail(__LINE__);

	AutomatiaReplay::ActionStream mcpActions;
	mcpActions.checkpointTick = 100;
	mcpActions.failureTick = 103;
	mcpActions.sessionId = "capsule-test-session";
	mcpActions.buildIdentity = "test-build";
	mcpActions.events = {{1, 101, 2, "key_down", "W"}};
	if (!AutomatiaBugCapsule::save(directory.string(), manifest(), checkpoint, replay,
		diagnostics, error, nullptr, nullptr, &mcpActions)) return fail(__LINE__);
	if (!AutomatiaBugCapsule::load(directory.string(), loaded, error)
		|| !loaded.hasMcpActionStream || loaded.mcpActionStream.events.size() != 1
		|| loaded.mcpActionStream.events[0].key != "W") return fail(__LINE__);

	Json vrReplay = {
		{"automatia_vr_replay_version", 1},
		{"tracking_space", "recentered_local"},
		{"units", "meters"},
		{"orientation_order", "xyzw"},
		{"sample_timing", "render_frame"},
		{"origin_mode", "yaw_recentered"},
		{"world_scale", 1.0},
		{"samples", Json::array()}
	};
	if (!AutomatiaBugCapsule::save(
		directory.string(), manifest(), checkpoint, replay, diagnostics, error,
		&vrReplay)) return fail(__LINE__);
	if (!AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(loaded.hasVrReplay);
	assert(loaded.vrReplay["automatia_vr_replay_version"] == 1);
	std::filesystem::remove(directory / "vr_replay.json");
	{
		std::ofstream corruptedVr(directory / "vr_replay.json", std::ios::trunc);
		corruptedVr << "{ malformed VR replay";
	}
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(error.find("malformed") != std::string::npos);
	std::filesystem::remove(directory / "vr_replay.json");

	AutomatiaNetworkReplay::Log network;
	network.checkpointTick = 100; network.failureTick = 103;
	network.participants = {{"SERVER", AutomatiaNetworkReplay::Role::SERVER_ROLE, 0},
		{"CLIENT_1", AutomatiaNetworkReplay::Role::CLIENT_ROLE, 1}};
	for (const auto& frame : replay.frames) network.clientInputs.push_back({"CLIENT_1", frame.tick, frame});
	auto multiplayerManifest = manifest();
	multiplayerManifest.featureFlags["multiplayer"] = true;
	if (!AutomatiaBugCapsule::save(directory.string(), multiplayerManifest, checkpoint, replay,
		diagnostics, error, nullptr, &network)) return fail(__LINE__);
	if (!AutomatiaBugCapsule::load(directory.string(), loaded, error)
		|| !loaded.hasNetworkReplay || loaded.hasVrReplay
		|| loaded.networkReplay.clientInputs.size() != 3) return fail(__LINE__);
	{
		std::ofstream corruptedNetwork(directory / "network_replay.json", std::ios::trunc);
		corruptedNetwork << "{ malformed network replay";
	}
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	std::filesystem::remove(directory / "network_replay.json");
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	// Optional network presence cannot silently leak across a reused loader object.
	if (!AutomatiaBugCapsule::save(directory.string(), manifest(), checkpoint, replay, diagnostics, error)
		|| !AutomatiaBugCapsule::load(directory.string(), loaded, error)
		|| loaded.hasNetworkReplay || loaded.hasVrReplay) return fail(__LINE__);
	network.failureTick = 104;
	if (AutomatiaBugCapsule::save(directory.string(), multiplayerManifest, checkpoint, replay,
		diagnostics, error, nullptr, &network)) return fail(__LINE__);

	{
		std::ofstream corrupted(directory / "manifest.json", std::ios::trunc);
		corrupted << "{ this is not capsule JSON";
	}
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(error.find("malformed") != std::string::npos);

	if (!AutomatiaBugCapsule::save(
		directory.string(), manifest(), checkpoint, replay, diagnostics, error)) return fail(__LINE__);
	std::filesystem::remove(directory / "replay.json");
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(error.find("missing") != std::string::npos);

	if (!AutomatiaBugCapsule::save(
		directory.string(), manifest(), checkpoint, replay, diagnostics, error)) return fail(__LINE__);
	std::filesystem::remove(directory / "checkpoint.json");
	if (AutomatiaBugCapsule::load(directory.string(), loaded, error)) return fail(__LINE__);
	assert(error.find("missing") != std::string::npos);

	Json future = manifestDocument;
	future["automatia_bug_capsule_version"] = 99;
	if (AutomatiaBugCapsule::manifestFromJson(future, parsedManifest, error)) return fail(__LINE__);
	assert(error.find("newer") != std::string::npos);

	std::filesystem::remove_all(directory);
	return 0;
}
