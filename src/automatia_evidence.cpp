#include "automatia_evidence.hpp"
#include "automatia_performance.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <type_traits>
#include <tuple>

namespace AutomatiaEvidence
{

namespace
{

constexpr std::uint64_t FNV_OFFSET = 14695981039346656037ULL;
constexpr std::uint64_t FNV_PRIME = 1099511628211ULL;
constexpr std::size_t MAX_DIAGNOSTIC_ENTITIES = 128;
constexpr std::size_t MAX_DIAGNOSTIC_INVENTORY = 128;
constexpr std::size_t MAX_DIAGNOSTIC_RNG_STREAMS = 32;
constexpr std::size_t MAX_DIAGNOSTIC_FEATURES = 512;
constexpr std::size_t MAX_DIAGNOSTIC_IDENTITY_BYTES = 128;
constexpr std::array<const char*, 9> CATEGORY_NAMES = {{
	"PLAYER", "WORLD", "ENTITIES", "INVENTORY",
	"PLAYABLE_Z", "RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
}};

enum class HashMode
{
	Exact,
	Diagnostic
};

class CanonicalHasher
{
public:
	void byte(const std::uint8_t value)
	{
		hash ^= value;
		hash *= FNV_PRIME;
	}

	void boolean(const bool value) { byte(value ? 1 : 0); }

	template <typename T>
	void unsignedInteger(T value)
	{
		static_assert(std::is_unsigned<T>::value, "unsigned integer required");
		for (std::size_t index = 0; index < sizeof(T); ++index)
		{
			byte(static_cast<std::uint8_t>(value & 0xff));
			value >>= 8;
		}
	}

	template <typename T>
	void signedInteger(T value)
	{
		using Unsigned = typename std::make_unsigned<T>::type;
		unsignedInteger(static_cast<Unsigned>(value));
	}

	void string(const std::string& value)
	{
		unsignedInteger(static_cast<std::uint64_t>(value.size()));
		for (const unsigned char character : value)
		{
			byte(character);
		}
	}

	void floating(const double value, const HashMode mode)
	{
		double canonical = value;
		if (mode == HashMode::Diagnostic && std::isfinite(canonical))
		{
			canonical = std::round(canonical * 10000.0) / 10000.0;
		}
		if (canonical == 0.0)
		{
			canonical = 0.0;
		}
		std::uint64_t bits = 0;
		if (std::isnan(canonical))
		{
			bits = 0x7ff8000000000000ULL;
		}
		else
		{
			std::memcpy(&bits, &canonical, sizeof(bits));
		}
		unsignedInteger(bits);
	}

	std::uint64_t value() const { return hash; }

private:
	std::uint64_t hash = FNV_OFFSET;
};

void appendActiveSpellRuntime(CanonicalHasher& hasher,
	const ActiveSpellState& spell, const HashMode mode);

std::string utcTimestamp()
{
	const std::time_t now = std::time(nullptr);
	std::tm utc{};
#if defined(WINDOWS) || defined(_WIN32)
	gmtime_s(&utc, &now);
#else
	gmtime_r(&now, &utc);
#endif
	char buffer[64] = {};
	std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
	return buffer;
}

std::string trim(std::string value)
{
	const auto first = value.find_first_not_of(" \t\r\n");
	if (first == std::string::npos)
	{
		return {};
	}
	const auto last = value.find_last_not_of(" \t\r\n");
	return value.substr(first, last - first + 1);
}

std::string safeComponent(std::string value)
{
	value = trim(value);
	std::string result;
	for (const unsigned char character : value)
	{
		if ((character >= 'a' && character <= 'z')
			|| (character >= 'A' && character <= 'Z')
			|| (character >= '0' && character <= '9')
			|| character == '-' || character == '_')
		{
			result.push_back(static_cast<char>(character));
		}
	}
	return result.empty() ? "event" : result.substr(0, 64);
}

std::string timestampRunId()
{
	static std::uint32_t counter = 0;
	const auto now = std::chrono::system_clock::now();
	const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
		now.time_since_epoch()).count();
	std::ostringstream output;
	output << "run-" << seconds << "-" << ++counter;
	return output.str();
}

std::string inventoryKey(const InventoryState& item)
{
	if (!item.stableId.empty())
	{
		return "stable:" + item.stableId;
	}
	std::ostringstream output;
	output << "item:" << item.type << ':' << item.appearance << ':' << item.uid
		<< ':' << item.x << ':' << item.y;
	return output.str();
}

std::string entityKey(const EntityState& entity)
{
	if (entity.persistentId != 0)
	{
		return "persistent:" + std::to_string(entity.persistentId);
	}
	return "runtime:" + std::to_string(entity.uid);
}

// Hash categories must remain independent of container insertion order even
// when malformed or partially restored state contains duplicate identities.
// The primary persistent/runtime key is normally unique, but it is not a
// sufficient strict ordering key for diagnostic input. Include every field
// that can affect the corresponding hash, plus the otherwise-unhashed parent
// identity fields, so std::sort never has to choose between equivalent keys.
std::uint64_t floatingOrderKey(const double value)
{
	double canonical = value;
	if (canonical == 0.0)
	{
		canonical = 0.0;
	}
	std::uint64_t bits = 0;
	if (std::isnan(canonical))
	{
		bits = 0x7ff8000000000000ULL;
	}
	else
	{
		std::memcpy(&bits, &canonical, sizeof(bits));
	}
	return (bits & 0x8000000000000000ULL) != 0
		? ~bits : bits ^ 0x8000000000000000ULL;
}

std::string nonPlayerLootbagOrderingKey(const LootbagState& lootbag)
{
	Json items = Json::array();
	for (const InventoryState& item : lootbag.items)
	{
		items.push_back(Json::array({item.stableId, item.type, item.status,
			item.beatitude, item.count, item.appearance, item.uid, item.x,
			item.y, item.identified, item.ownerUid, item.interactNpcUid,
			item.forcedPickup, item.droppable, item.soldToShop,
			item.hiddenFromShop, item.notifyIcon, item.spellNotifyIcon,
			item.tradingSkillRequirement, item.specialShopConsumable}));
	}
	return Json::array({lootbag.key, lootbag.spawnX, lootbag.spawnY,
		lootbag.spawnedOnGround, lootbag.looted, std::move(items)}).dump();
}

Json nonPlayerStatProjectionOrderingJson(const NonPlayerStatProjection& stat,
	const bool includeEditorTemplates = false,
	const bool includeFollowers = false,
	const bool includeRangedAccuracy = false,
	const bool includeItemLastDegradeTicks = false,
	const bool includeMonsterSoundObservation = false,
	const bool includeOwnedItems = false,
	const bool includeActiveSpells = false,
	const bool includeLootbags = false,
	const bool includeLevelStatArrays = false)
{
	Json attributes = Json::array();
	for (const auto& attribute : stat.attributes)
	{
		attributes.push_back({attribute.first, attribute.second});
	}
	Json result = Json::array({
		stat.present, stat.complete, stat.captureTruncated, stat.source,
		stat.type, stat.sex, stat.appearance, stat.name, stat.customDialogueId,
		stat.hp, stat.maxHp, stat.oldHp,
		stat.mp, stat.maxMp, stat.primaryAttributes, stat.experience, stat.level,
		stat.gold, stat.hunger, stat.randomAttributes, stat.randomVitals,
		stat.randomLevel, stat.randomGold, stat.miscFlags, stat.proficiencies,
		stat.effects, stat.effectTimers, stat.effectAccretionTimes, stat.defending,
		stat.parrying, stat.leaderUid, stat.poisonKillerUid, stat.killerUid,
		stat.killerKind, stat.killerMonster, stat.killerItem, stat.killerName,
		stat.obituary, stat.monsterIdleVar, std::move(attributes)
	});
	if (includeEditorTemplates)
	{
		result.push_back(stat.editorTemplatesTruncated);
		result.push_back(stat.editorItems);
		result.push_back(stat.editorItemStableIds);
	}
	if (includeFollowers)
	{
		result.push_back(stat.followerUidsCaptureValid);
		result.push_back(stat.followerUidsCaptureTruncated);
		result.push_back(stat.followerUids);
	}
	if (includeRangedAccuracy)
	{
		result.push_back(Json::array({stat.rangedAccuracyLastTarget,
			floatingOrderKey(stat.rangedAccuracy), stat.rangedAccuracyLastTick}));
	}
	if (includeItemLastDegradeTicks)
	{
		std::vector<std::pair<std::int32_t, std::uint32_t>> itemLastDegradeTicks =
			stat.itemLastDegradeTicks;
		std::sort(itemLastDegradeTicks.begin(), itemLastDegradeTicks.end());
		Json entries = Json::array();
		for (const auto& entry : itemLastDegradeTicks)
		{
			entries.push_back(Json::array({entry.first, entry.second}));
		}
		result.push_back(Json::array({stat.itemLastDegradeTicksCaptureValid,
			stat.itemLastDegradeTicksCaptureTruncated, std::move(entries)}));
	}
	if (includeMonsterSoundObservation)
	{
		result.push_back(Json::array({stat.monsterSoundObservationAvailable,
			stat.monsterSoundHandlePresent, stat.monsterSoundPlaying}));
	}
	if (includeOwnedItems)
	{
		const auto encodeItems = [](const std::vector<InventoryState>& items)
		{
			Json encoded = Json::array();
			for (const InventoryState& item : items)
			{
				encoded.push_back(Json::array({item.stableId, item.type, item.status,
					item.beatitude, item.count, item.appearance, item.uid, item.x,
					item.y, item.identified, item.ownerUid, item.interactNpcUid,
					item.forcedPickup, item.droppable, item.soldToShop,
					item.hiddenFromShop, item.notifyIcon, item.spellNotifyIcon,
					item.tradingSkillRequirement, item.specialShopConsumable}));
			}
			return encoded;
		};
		Json bindings = Json::array();
		for (const NonPlayerEquipmentBindingState& binding : stat.equipmentBindings)
		{
			bindings.push_back(Json::array({static_cast<std::uint8_t>(binding.container),
				binding.ordinal}));
		}
		result.push_back(Json::array({stat.ownedItemsCaptureValid,
			stat.ownedItemsCaptureTruncated, stat.inventoryItemCount,
			stat.voidChestItemCount, encodeItems(stat.inventory),
			encodeItems(stat.voidChestInventory), encodeItems(stat.detachedEquipment),
			std::move(bindings)}));
	}
	if (includeActiveSpells)
	{
		const auto encodeElement = [](const auto& self,
			const SpellElementState& element) -> Json
		{
			Json children = Json::array();
			for (const SpellElementState& child : element.elements)
			{
				children.push_back(self(self, child));
			}
			return Json::array({element.damage, element.damageSecondary,
				element.durationSecondary, element.damageMultiplier,
				element.damageSecondaryMultiplier, element.channeledManaMultiplier,
				element.durationMultiplier, element.durationSecondaryMultiplier,
				element.channeledManaDuration, element.duration, element.internalName,
				element.elementId, element.canBeLearned, element.channeledMana,
				element.fociSpell, std::move(children)});
		};
		Json spells = Json::array();
		for (const ActiveSpellState& spell : stat.activeSpells)
		{
			Json elements = Json::array();
			for (const SpellElementState& element : spell.elements)
			{
				elements.push_back(encodeElement(encodeElement, element));
			}
			spells.push_back(Json::array({spell.id, spell.internalName,
				spell.difficulty, spell.sustain, spell.magicstaff, spell.spellbook,
				spell.magicGrimoire, spell.magicGrimoirePotency,
				spell.magicGrimoireManaReduction, spell.hideFromUi, spell.rangefinder,
				spell.casterUid, spell.distance, spell.distanceMultiplier,
				spell.skillId, spell.castTime, spell.castTimeMultiplier, spell.mana,
				spell.radius, spell.radiusMultiplier, spell.dropTable, spell.lifeTime,
				spell.lifeTimeMultiplier, spell.sustainEffectDissipate,
				spell.channelDuration, spell.channelEffectStrength, std::move(elements)}));
		}
		result.push_back(Json::array({stat.activeSpellsCaptureValid,
			stat.activeSpellsCaptureTruncated, stat.activeSpellCount,
			std::move(spells)}));
	}
	if (includeLootbags)
	{
		std::vector<std::string> lootbags;
		lootbags.reserve(stat.lootbags.size());
		for (const LootbagState& lootbag : stat.lootbags)
		{
			lootbags.push_back(nonPlayerLootbagOrderingKey(lootbag));
		}
		std::sort(lootbags.begin(), lootbags.end());
		Json encodedLootbags = Json::array();
		for (const std::string& entry : lootbags)
		{
			encodedLootbags.push_back(Json::parse(entry));
		}
		result.push_back(Json::array({stat.lootbagsCaptureValid,
			stat.lootbagsCaptureTruncated, stat.lootbagCount,
			stat.lootbagItemCount, std::move(encodedLootbags)}));
	}
	if (includeLevelStatArrays)
	{
		result.push_back(stat.levelStatBonuses);
		result.push_back(stat.levelStatTimers);
	}
	return result;
}

Json ownedStatWireStateToJson(const NonPlayerStatProjection& stat)
{
	const auto encodeItem = [](const InventoryState& item)
	{
		return Json{
			{"stable_id", item.stableId}, {"type", item.type},
			{"status", item.status}, {"beatitude", item.beatitude},
			{"count", item.count}, {"appearance", item.appearance},
			{"uid", item.uid}, {"x", item.x}, {"y", item.y},
			{"identified", item.identified}, {"owner_uid", item.ownerUid},
			{"interact_npc_uid", item.interactNpcUid},
			{"forced_pickup", item.forcedPickup}, {"droppable", item.droppable},
			{"sold_to_shop", item.soldToShop},
			{"hidden_from_shop", item.hiddenFromShop},
			{"notify_icon", item.notifyIcon},
			{"spell_notify_icon", item.spellNotifyIcon},
			{"trading_skill_requirement", item.tradingSkillRequirement},
			{"special_shop_consumable", item.specialShopConsumable}
		};
	};
	const auto encodeItems = [&encodeItem](const std::vector<InventoryState>& items)
	{
		Json encoded = Json::array();
		for (const InventoryState& item : items)
		{
			encoded.push_back(encodeItem(item));
		}
		return encoded;
	};
	const auto encodeElement = [](const auto& self,
		const SpellElementState& element) -> Json
	{
		Json children = Json::array();
		for (const SpellElementState& child : element.elements)
		{
			children.push_back(self(self, child));
		}
		return Json{
			{"damage", element.damage},
			{"damage_secondary", element.damageSecondary},
			{"duration_secondary", element.durationSecondary},
			{"damage_multiplier", element.damageMultiplier},
			{"damage_secondary_multiplier", element.damageSecondaryMultiplier},
			{"channeled_mana_multiplier", element.channeledManaMultiplier},
			{"duration_multiplier", element.durationMultiplier},
			{"duration_secondary_multiplier", element.durationSecondaryMultiplier},
			{"channeled_mana_duration", element.channeledManaDuration},
			{"duration", element.duration},
			{"internal_name", element.internalName},
			{"element_id", element.elementId},
			{"can_be_learned", element.canBeLearned},
			{"channeled_mana", element.channeledMana},
			{"foci_spell", element.fociSpell},
			{"elements", std::move(children)}
		};
	};
	const auto encodeSpell = [&encodeElement](const ActiveSpellState& spell)
	{
		Json elements = Json::array();
		for (const SpellElementState& element : spell.elements)
		{
			elements.push_back(encodeElement(encodeElement, element));
		}
		return Json{
			{"id", spell.id}, {"internal_name", spell.internalName},
			{"difficulty", spell.difficulty}, {"sustain", spell.sustain},
			{"magicstaff", spell.magicstaff}, {"spellbook", spell.spellbook},
			{"magic_grimoire", spell.magicGrimoire},
			{"magic_grimoire_potency", spell.magicGrimoirePotency},
			{"magic_grimoire_mana_reduction", spell.magicGrimoireManaReduction},
			{"hide_from_ui", spell.hideFromUi},
			{"rangefinder", spell.rangefinder}, {"caster_uid", spell.casterUid},
			{"distance", spell.distance},
			{"distance_multiplier", spell.distanceMultiplier},
			{"skill_id", spell.skillId}, {"cast_time", spell.castTime},
			{"cast_time_multiplier", spell.castTimeMultiplier},
			{"mana", spell.mana}, {"radius", spell.radius},
			{"radius_multiplier", spell.radiusMultiplier},
			{"drop_table", spell.dropTable}, {"life_time", spell.lifeTime},
			{"life_time_multiplier", spell.lifeTimeMultiplier},
			{"sustain_effect_dissipate", spell.sustainEffectDissipate},
			{"channel_duration", spell.channelDuration},
			{"channel_effect_strength", spell.channelEffectStrength},
			{"elements", std::move(elements)}
		};
	};
	Json inventory = encodeItems(stat.inventory);
	Json voidChestInventory = encodeItems(stat.voidChestInventory);
	Json detachedEquipment = encodeItems(stat.detachedEquipment);
	Json equipmentBindings = Json::array();
	for (const NonPlayerEquipmentBindingState& binding : stat.equipmentBindings)
	{
		equipmentBindings.push_back({
			{"container", static_cast<std::uint8_t>(binding.container)},
			{"ordinal", binding.ordinal}
		});
	}
	Json itemLastDegradeTicks = Json::array();
	std::vector<std::pair<std::int32_t, std::uint32_t>> orderedDegradeTicks =
		stat.itemLastDegradeTicks;
	std::sort(orderedDegradeTicks.begin(), orderedDegradeTicks.end());
	for (const auto& entry : orderedDegradeTicks)
	{
		itemLastDegradeTicks.push_back(Json::array({entry.first, entry.second}));
	}
	Json lootbags = Json::array();
	std::vector<const LootbagState*> orderedLootbags;
	orderedLootbags.reserve(stat.lootbags.size());
	for (const LootbagState& lootbag : stat.lootbags)
	{
		orderedLootbags.push_back(&lootbag);
	}
	std::sort(orderedLootbags.begin(), orderedLootbags.end(),
		[](const LootbagState* lhs, const LootbagState* rhs)
		{
			return lhs->key < rhs->key;
		});
	for (const LootbagState* lootbag : orderedLootbags)
	{
		lootbags.push_back({
			{"key", lootbag->key}, {"spawn_x", lootbag->spawnX},
			{"spawn_y", lootbag->spawnY},
			{"spawned_on_ground", lootbag->spawnedOnGround},
			{"looted", lootbag->looted}, {"items", encodeItems(lootbag->items)}
		});
	}
	Json activeSpells = Json::array();
	for (const ActiveSpellState& spell : stat.activeSpells)
	{
		activeSpells.push_back(encodeSpell(spell));
	}
	Json attributes = Json::object();
	for (const auto& attribute : stat.attributes)
	{
		attributes[attribute.first] = attribute.second;
	}
	return Json{
		{"present", stat.present}, {"complete", stat.complete},
		{"capture_truncated", stat.captureTruncated},
		{"editor_templates_truncated", stat.editorTemplatesTruncated},
		{"source", stat.source}, {"type", stat.type}, {"sex", stat.sex},
		{"appearance", stat.appearance}, {"name", stat.name},
		{"custom_dialogue_id", stat.customDialogueId}, {"hp", stat.hp},
		{"max_hp", stat.maxHp}, {"old_hp", stat.oldHp}, {"mp", stat.mp},
		{"max_mp", stat.maxMp}, {"primary_attributes", stat.primaryAttributes},
		{"experience", stat.experience}, {"level", stat.level},
		{"gold", stat.gold}, {"hunger", stat.hunger},
		{"random_attributes", stat.randomAttributes},
		{"random_vitals", stat.randomVitals},
		{"random_level", stat.randomLevel}, {"random_gold", stat.randomGold},
		{"editor_items", stat.editorItems},
		{"editor_item_stable_ids", stat.editorItemStableIds},
		{"follower_uids", stat.followerUids},
		{"follower_uids_capture_valid", stat.followerUidsCaptureValid},
		{"follower_uids_capture_truncated", stat.followerUidsCaptureTruncated},
		{"ranged_accuracy_last_target", stat.rangedAccuracyLastTarget},
		{"ranged_accuracy", stat.rangedAccuracy},
		{"ranged_accuracy_last_tick", stat.rangedAccuracyLastTick},
		{"item_last_degrade_ticks", std::move(itemLastDegradeTicks)},
		{"item_last_degrade_ticks_capture_valid", stat.itemLastDegradeTicksCaptureValid},
		{"item_last_degrade_ticks_capture_truncated", stat.itemLastDegradeTicksCaptureTruncated},
		{"inventory", std::move(inventory)},
		{"void_chest_inventory", std::move(voidChestInventory)},
		{"detached_equipment", std::move(detachedEquipment)},
		{"equipment_bindings", std::move(equipmentBindings)},
		{"inventory_item_count", stat.inventoryItemCount},
		{"void_chest_item_count", stat.voidChestItemCount},
		{"owned_items_capture_valid", stat.ownedItemsCaptureValid},
		{"owned_items_capture_truncated", stat.ownedItemsCaptureTruncated},
		{"lootbag_count", stat.lootbagCount},
		{"lootbag_item_count", stat.lootbagItemCount},
		{"lootbags_capture_valid", stat.lootbagsCaptureValid},
		{"lootbags_capture_truncated", stat.lootbagsCaptureTruncated},
		{"lootbags", std::move(lootbags)},
		{"active_spell_count", stat.activeSpellCount},
		{"active_spells_capture_valid", stat.activeSpellsCaptureValid},
		{"active_spells_capture_truncated", stat.activeSpellsCaptureTruncated},
		{"active_spells", std::move(activeSpells)},
		{"misc_flags", stat.miscFlags},
		{"level_stat_bonuses", stat.levelStatBonuses},
		{"level_stat_timers", stat.levelStatTimers},
		{"proficiencies", stat.proficiencies}, {"effects", stat.effects},
		{"effect_timers", stat.effectTimers},
		{"effect_accretion_times", stat.effectAccretionTimes},
		{"defending", stat.defending}, {"parrying", stat.parrying},
		{"leader_uid", stat.leaderUid}, {"poison_killer_uid", stat.poisonKillerUid},
		{"killer_uid", stat.killerUid}, {"killer_kind", stat.killerKind},
		{"killer_monster", stat.killerMonster}, {"killer_item", stat.killerItem},
		{"killer_name", stat.killerName}, {"obituary", stat.obituary},
		{"monster_idle_var", stat.monsterIdleVar},
		{"attributes", std::move(attributes)}
	};
}

std::string canonicalFloatBits(double value)
{
	if (value == 0.0)
	{
		value = 0.0;
	}
	std::uint64_t bits = 0;
	if (std::isnan(value))
	{
		bits = 0x7ff8000000000000ULL;
	}
	else
	{
		std::memcpy(&bits, &value, sizeof(bits));
	}
	std::ostringstream output;
	output << "0x" << std::hex << std::setfill('0') << std::setw(16) << bits;
	return output.str();
}

Json diagnosticFloat(const double value)
{
	return Json{
		{"value", std::isfinite(value) ? Json(value) : Json(nullptr)},
		{"canonical_ieee754_bits", canonicalFloatBits(value)}
	};
}

std::string boundedDiagnosticString(const std::string& value,
	const std::size_t limit, bool& truncated)
{
	if (value.size() > limit)
	{
		truncated = true;
		return value.substr(0, limit);
	}
	return value;
}

std::string byteArrayDigest(const std::uint8_t* bytes, const std::size_t size)
{
	CanonicalHasher hasher;
	for (std::size_t index = 0; index < size; ++index)
	{
		hasher.byte(bytes[index]);
	}
	return hashToHex(hasher.value());
}

std::string canonicalStringDigest(const std::string& value)
{
	CanonicalHasher hasher;
	hasher.string(value);
	return hashToHex(hasher.value());
}

Json nonPlayerStatProjectionDiagnostics(const NonPlayerStatProjection& stat,
	bool& truncated)
{
	constexpr std::size_t maxValuesPerField = 256;
	constexpr std::size_t maxAttributeBytes = 256;
	const std::string source = boundedDiagnosticString(stat.source, 64, truncated);
	const std::string name = boundedDiagnosticString(
		stat.name, maxAttributeBytes, truncated);
	const std::string customDialogueId = boundedDiagnosticString(
		stat.customDialogueId, maxAttributeBytes, truncated);
	const std::string killerName = boundedDiagnosticString(
		stat.killerName, maxAttributeBytes, truncated);
	const std::string obituary = boundedDiagnosticString(
		stat.obituary, maxAttributeBytes, truncated);
	const auto boundedVector = [&truncated, maxValuesPerField](const auto& values)
	{
		Json output = Json::array();
		const std::size_t count = std::min(values.size(), maxValuesPerField);
		for (std::size_t index = 0; index < count; ++index)
		{
			output.push_back(values[index]);
		}
		truncated = truncated || count != values.size();
		return output;
	};
	Json editorItemStableIdDigests = Json::array();
	const std::size_t stableIdCount = std::min(
		stat.editorItemStableIds.size(), maxValuesPerField);
	for (std::size_t index = 0; index < stableIdCount; ++index)
	{
		const std::string stableId = boundedDiagnosticString(
			stat.editorItemStableIds[index], maxAttributeBytes, truncated);
		editorItemStableIdDigests.push_back(canonicalStringDigest(stableId));
	}
	truncated = truncated || stableIdCount != stat.editorItemStableIds.size();
	truncated = truncated || stat.editorTemplatesTruncated;
	CanonicalHasher attributeHasher;
	const std::size_t attributeCount = std::min(
		stat.attributes.size(), maxValuesPerField);
	attributeHasher.unsignedInteger(
		static_cast<std::uint64_t>(stat.attributes.size()));
	std::size_t attributesHashed = 0;
	for (const auto& attribute : stat.attributes)
	{
		if (attributesHashed++ >= attributeCount)
		{
			break;
		}
		const std::string key = boundedDiagnosticString(
			attribute.first, maxAttributeBytes, truncated);
		const std::string value = boundedDiagnosticString(
			attribute.second, maxAttributeBytes, truncated);
		attributeHasher.string(key);
		attributeHasher.string(value);
	}
	truncated = truncated || stat.attributes.size() > attributeCount
		|| stat.captureTruncated || stat.itemLastDegradeTicksCaptureTruncated;
	std::vector<std::pair<std::int32_t, std::uint32_t>> itemLastDegradeTicks =
		stat.itemLastDegradeTicks;
	std::sort(itemLastDegradeTicks.begin(), itemLastDegradeTicks.end());
	Json itemLastDegradeEntries = Json::array();
	const std::size_t itemLastDegradeCount = std::min(
		itemLastDegradeTicks.size(), maxValuesPerField);
	for (std::size_t index = 0; index < itemLastDegradeCount; ++index)
	{
		const auto& entry = itemLastDegradeTicks[index];
		itemLastDegradeEntries.push_back(Json::array({entry.first, entry.second}));
	}
	truncated = truncated || itemLastDegradeCount != itemLastDegradeTicks.size();
	const auto boundedOwnedItems = [&truncated, maxAttributeBytes](
		const std::vector<InventoryState>& items, const std::size_t maximum)
	{
		Json output = Json::array();
		const std::size_t count = std::min(items.size(), maximum);
		for (std::size_t index = 0; index < count; ++index)
		{
			const InventoryState& item = items[index];
			bool stableIdClipped = false;
			const std::string stableId = boundedDiagnosticString(
				item.stableId, maxAttributeBytes, stableIdClipped);
			truncated = truncated || stableIdClipped;
			output.push_back({
				{"stable_id_fnv1a64", canonicalStringDigest(stableId)},
				{"type", item.type}, {"status", item.status},
				{"beatitude", item.beatitude}, {"count", item.count},
				{"appearance", item.appearance}, {"uid", item.uid},
				{"x", item.x}, {"y", item.y},
				{"identified", item.identified}, {"owner_uid", item.ownerUid},
				{"interact_npc_uid", item.interactNpcUid},
				{"forced_pickup", item.forcedPickup},
				{"droppable", item.droppable}, {"sold_to_shop", item.soldToShop},
				{"hidden_from_shop", item.hiddenFromShop},
				{"notify_icon", item.notifyIcon},
				{"spell_notify_icon", item.spellNotifyIcon},
				{"trading_skill_requirement", item.tradingSkillRequirement},
				{"special_shop_consumable", item.specialShopConsumable}
			});
		}
		truncated = truncated || count != items.size();
		return output;
	};
	Json equipmentBindings = Json::array();
	for (const NonPlayerEquipmentBindingState& binding : stat.equipmentBindings)
	{
		equipmentBindings.push_back(Json::array({
			static_cast<unsigned int>(binding.container), binding.ordinal}));
	}
	Json activeSpellDigests = Json::array();
	const std::size_t activeSpellCount = std::min(
		stat.activeSpells.size(), maxValuesPerField);
	for (std::size_t index = 0; index < activeSpellCount; ++index)
	{
		const ActiveSpellState& spell = stat.activeSpells[index];
		CanonicalHasher spellHasher;
		appendActiveSpellRuntime(spellHasher, spell, HashMode::Exact);
		activeSpellDigests.push_back({
			{"spell_index", index},
			{"spell_id", spell.id},
			{"internal_name_fnv1a64", canonicalStringDigest(spell.internalName)},
			{"state_fnv1a64", hashToHex(spellHasher.value())}
		});
	}
	Json lootbagDiagnostics = Json::array();
	std::vector<std::pair<std::string, const LootbagState*>> orderedLootbags;
	orderedLootbags.reserve(stat.lootbags.size());
	for (const LootbagState& lootbag : stat.lootbags)
	{
		orderedLootbags.emplace_back(nonPlayerLootbagOrderingKey(lootbag), &lootbag);
	}
	std::sort(orderedLootbags.begin(), orderedLootbags.end(), [](const auto& lhs,
		const auto& rhs) { return lhs.first < rhs.first; });
	const std::size_t lootbagCount = std::min(
		orderedLootbags.size(), maxValuesPerField);
	std::size_t lootbagItemsRemaining = maxValuesPerField;
	bool lootbagItemCountConsistent = false;
	if (orderedLootbags.size() <= maxValuesPerField)
	{
		std::uint64_t totalItems = 0;
		lootbagItemCountConsistent = true;
		for (const LootbagState& lootbag : stat.lootbags)
		{
			const std::uint64_t itemCount =
				static_cast<std::uint64_t>(lootbag.items.size());
			if (totalItems > std::numeric_limits<std::uint64_t>::max() - itemCount)
			{
				lootbagItemCountConsistent = false;
				break;
			}
			totalItems += itemCount;
		}
		lootbagItemCountConsistent = lootbagItemCountConsistent
			&& totalItems == stat.lootbagItemCount;
	}
	for (std::size_t index = 0; index < lootbagCount; ++index)
	{
		const LootbagState& lootbag = *orderedLootbags[index].second;
		const std::size_t itemCount = std::min(
			lootbag.items.size(), lootbagItemsRemaining);
		lootbagDiagnostics.push_back({
			{"key", lootbag.key}, {"spawn_x", lootbag.spawnX},
			{"spawn_y", lootbag.spawnY},
			{"spawned_on_ground", lootbag.spawnedOnGround},
			{"looted", lootbag.looted},
			{"item_count", lootbag.items.size()},
			{"items_included", itemCount},
			{"items", boundedOwnedItems(lootbag.items, itemCount)}
		});
		lootbagItemsRemaining -= itemCount;
	}
	truncated = truncated || lootbagCount != stat.lootbags.size()
		|| (lootbagItemsRemaining != maxValuesPerField
			&& stat.lootbagItemCount > maxValuesPerField);
	truncated = truncated || !stat.lootbagsCaptureValid
		|| stat.lootbagsCaptureTruncated
		|| stat.lootbags.size() != stat.lootbagCount
		|| !lootbagItemCountConsistent;
	truncated = truncated || activeSpellCount != stat.activeSpells.size()
		|| !stat.activeSpellsCaptureValid || stat.activeSpellsCaptureTruncated
		|| stat.activeSpells.size() != stat.activeSpellCount;
	truncated = truncated || !stat.ownedItemsCaptureValid
		|| stat.ownedItemsCaptureTruncated
		|| stat.inventory.size() != stat.inventoryItemCount
		|| stat.voidChestInventory.size() != stat.voidChestItemCount;
	return Json{
		{"present", stat.present}, {"complete", stat.complete},
		{"capture_truncated", stat.captureTruncated}, {"source", source},
		{"type", stat.type}, {"sex", stat.sex}, {"appearance", stat.appearance},
		{"name_fnv1a64", canonicalStringDigest(name)},
		{"custom_dialogue_id_fnv1a64", canonicalStringDigest(customDialogueId)},
		{"hp", stat.hp}, {"max_hp", stat.maxHp}, {"old_hp", stat.oldHp},
		{"mp", stat.mp}, {"max_mp", stat.maxMp},
		{"primary_attributes", stat.primaryAttributes},
		{"experience", stat.experience}, {"level", stat.level},
		{"gold", stat.gold}, {"hunger", stat.hunger},
		{"random_attributes", stat.randomAttributes},
		{"random_vitals", stat.randomVitals},
		{"random_level", stat.randomLevel}, {"random_gold", stat.randomGold},
		{"editor_templates_capture_truncated", stat.editorTemplatesTruncated},
		{"editor_items", boundedVector(stat.editorItems)},
		{"editor_item_stable_id_count", stat.editorItemStableIds.size()},
		{"editor_item_stable_id_digests", editorItemStableIdDigests},
		{"follower_uids_capture_valid", stat.followerUidsCaptureValid},
		{"follower_uids_capture_truncated", stat.followerUidsCaptureTruncated},
		{"follower_uid_count", stat.followerUids.size()},
		{"follower_uids", boundedVector(stat.followerUids)},
		{"ranged_accuracy_last_target", stat.rangedAccuracyLastTarget},
		{"ranged_accuracy", diagnosticFloat(stat.rangedAccuracy)},
		{"ranged_accuracy_last_tick", stat.rangedAccuracyLastTick},
		{"item_last_degrade_ticks_capture_valid",
			stat.itemLastDegradeTicksCaptureValid},
		{"item_last_degrade_ticks_capture_truncated",
			stat.itemLastDegradeTicksCaptureTruncated},
		{"item_last_degrade_tick_count", itemLastDegradeTicks.size()},
		{"item_last_degrade_ticks", std::move(itemLastDegradeEntries)},
		{"monster_sound_channel_observation_available",
			stat.monsterSoundObservationAvailable},
		{"monster_sound_handle_present", stat.monsterSoundHandlePresent},
		{"monster_sound_channel_playing_at_capture", stat.monsterSoundPlaying},
		{"owned_items_capture_valid", stat.ownedItemsCaptureValid},
		{"owned_items_capture_truncated", stat.ownedItemsCaptureTruncated},
		{"inventory_item_count", stat.inventoryItemCount},
		{"inventory_items", boundedOwnedItems(stat.inventory, maxValuesPerField)},
		{"void_chest_item_count", stat.voidChestItemCount},
		{"void_chest_items", boundedOwnedItems(stat.voidChestInventory, maxValuesPerField)},
		{"detached_equipment_items", boundedOwnedItems(stat.detachedEquipment, maxValuesPerField)},
		{"equipment_bindings", std::move(equipmentBindings)},
		{"active_spells_capture_valid", stat.activeSpellsCaptureValid},
		{"active_spells_capture_truncated", stat.activeSpellsCaptureTruncated},
		{"active_spell_count", stat.activeSpellCount},
		{"active_spells", std::move(activeSpellDigests)},
		{"lootbags_capture_valid", stat.lootbagsCaptureValid},
		{"lootbags_capture_truncated", stat.lootbagsCaptureTruncated},
		{"lootbag_count", stat.lootbagCount},
		{"lootbag_items_captured", stat.lootbagItemCount},
		{"lootbags", std::move(lootbagDiagnostics)},
		{"misc_flags", boundedVector(stat.miscFlags)},
		{"level_stat_bonus_count", stat.levelStatBonuses.size()},
		{"level_stat_bonuses", boundedVector(stat.levelStatBonuses)},
		{"level_stat_timer_count", stat.levelStatTimers.size()},
		{"level_stat_timers", boundedVector(stat.levelStatTimers)},
		{"proficiencies", boundedVector(stat.proficiencies)},
		{"effects", boundedVector(stat.effects)},
		{"effect_timers", boundedVector(stat.effectTimers)},
		{"effect_accretion_times", boundedVector(stat.effectAccretionTimes)},
		{"defending", stat.defending}, {"parrying", stat.parrying},
		{"leader_uid", stat.leaderUid}, {"poison_killer_uid", stat.poisonKillerUid},
		{"killer_uid", stat.killerUid}, {"killer_kind", stat.killerKind},
		{"killer_monster", stat.killerMonster}, {"killer_item", stat.killerItem},
		{"killer_name_fnv1a64", canonicalStringDigest(killerName)},
		{"obituary_fnv1a64", canonicalStringDigest(obituary)},
		{"monster_idle_var", stat.monsterIdleVar},
		{"attributes_count", stat.attributes.size()},
		{"attributes_fnv1a64", hashToHex(attributeHasher.value())},
		{"diagnostics_truncated", truncated}
	};
}

std::string byteArrayHex(const std::uint8_t* bytes, const std::size_t size)
{
	static constexpr char digits[] = "0123456789abcdef";
	std::string output;
	output.reserve(size * 2);
	for (std::size_t index = 0; index < size; ++index)
	{
		output.push_back(digits[(bytes[index] >> 4) & 0x0f]);
		output.push_back(digits[bytes[index] & 0x0f]);
	}
	return output;
}

using InventoryOrderKey = std::tuple<
	std::string, std::int32_t, std::int32_t, std::int32_t, std::int32_t,
	std::uint32_t, std::uint32_t, std::int32_t, std::int32_t, bool>;

InventoryOrderKey inventoryOrderKey(const InventoryState& item)
{
	return std::make_tuple(
		inventoryKey(item), item.type, item.status, item.beatitude, item.count,
		item.appearance, item.uid, item.x, item.y, item.identified);
}

using EntityOrderKey = std::tuple<
	std::string, std::string, std::int32_t, std::int32_t, std::int32_t,
	std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
	std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
	std::uint64_t, std::uint32_t, std::int32_t, std::vector<std::int32_t>,
	std::vector<std::uint64_t>, std::vector<std::uint8_t>, std::string, std::string>;

EntityOrderKey entityOrderKey(const EntityState& entity,
	const bool includeNonPlayerStatProjection = true,
	const bool includeNonPlayerEditorTemplates = false,
	const bool includeNonPlayerFollowers = false,
	const bool includeNonPlayerRangedAccuracy = false,
	const bool includeNonPlayerItemLastDegradeTicks = false,
	const bool includeNonPlayerSoundObservation = false,
	const bool includeNonPlayerOwnedItems = false,
	const bool includeNonPlayerActiveSpells = false,
	const bool includeNonPlayerLootbags = false,
	const bool includeNonPlayerLevelStatArrays = false)
{
	std::vector<std::uint64_t> floatingSkills;
	floatingSkills.reserve(entity.floatingSkills.size());
	for (const double skill : entity.floatingSkills)
	{
		floatingSkills.push_back(floatingOrderKey(skill));
	}
	return std::make_tuple(
		entityKey(entity), entity.kind, entity.sprite, entity.playableFloor,
		entity.authoredMapLayer, entity.ticks, floatingOrderKey(entity.x),
		floatingOrderKey(entity.y), floatingOrderKey(entity.z),
		floatingOrderKey(entity.yaw), floatingOrderKey(entity.pitch),
		floatingOrderKey(entity.roll), floatingOrderKey(entity.velocityX),
		floatingOrderKey(entity.velocityY), floatingOrderKey(entity.velocityZ),
		entity.parentUid, entity.parentPersistentId, entity.skills,
		std::move(floatingSkills), entity.flags, entity.text,
		includeNonPlayerStatProjection
			? nonPlayerStatProjectionOrderingJson(entity.nonPlayerStat,
				includeNonPlayerEditorTemplates,
				includeNonPlayerFollowers,
				includeNonPlayerRangedAccuracy,
					includeNonPlayerItemLastDegradeTicks,
					includeNonPlayerSoundObservation,
					includeNonPlayerOwnedItems,
					includeNonPlayerActiveSpells,
					includeNonPlayerLootbags,
					includeNonPlayerLevelStatArrays).dump()
			: std::string{});
}

using RngOrderKey = std::tuple<
	std::string, bool, std::uint32_t, std::uint32_t, std::uint32_t,
	std::uint64_t, std::array<std::uint8_t, 256>, std::array<std::uint8_t, 256>>;

RngOrderKey rngOrderKey(const RngState& stream)
{
	return std::make_tuple(stream.name, stream.seeded, stream.seedSize,
		stream.index1, stream.index2, stream.bytesRead, stream.seed,
		stream.buffer);
}

void appendInventory(CanonicalHasher& hasher,
	std::vector<const InventoryState*> items, const HashMode mode)
{
	std::sort(items.begin(), items.end(), [](const InventoryState* lhs,
		const InventoryState* rhs) {
		return inventoryOrderKey(*lhs) < inventoryOrderKey(*rhs);
	});
	hasher.unsignedInteger(static_cast<std::uint64_t>(items.size()));
	for (const InventoryState* item : items)
	{
		hasher.string(inventoryKey(*item));
		hasher.signedInteger(item->type);
		hasher.signedInteger(item->status);
		hasher.signedInteger(item->beatitude);
		hasher.signedInteger(item->count);
		hasher.unsignedInteger(item->appearance);
		hasher.unsignedInteger(item->uid);
		hasher.signedInteger(item->x);
		hasher.signedInteger(item->y);
		hasher.boolean(item->identified);
		(void)mode;
	}
}

using RuntimeInventoryOrderKey = std::tuple<
	std::string, std::int32_t, std::int32_t, std::int32_t, std::int32_t,
	std::uint32_t, std::uint32_t, std::int32_t, std::int32_t, bool,
	std::uint32_t, std::uint32_t, bool, bool, bool, bool, bool, bool,
	std::uint8_t, bool>;

RuntimeInventoryOrderKey runtimeInventoryOrderKey(const InventoryState& item)
{
	return std::make_tuple(item.stableId, item.type, item.status, item.beatitude,
		item.count, item.appearance, item.uid, item.x, item.y, item.identified,
		item.ownerUid, item.interactNpcUid, item.forcedPickup, item.droppable,
		item.soldToShop, item.hiddenFromShop, item.notifyIcon,
		item.spellNotifyIcon, item.tradingSkillRequirement,
		item.specialShopConsumable);
}

void appendRuntimeInventory(CanonicalHasher& hasher,
	std::vector<const InventoryState*> items)
{
	std::sort(items.begin(), items.end(), [](const InventoryState* lhs,
		const InventoryState* rhs) {
		return runtimeInventoryOrderKey(*lhs) < runtimeInventoryOrderKey(*rhs);
	});
	hasher.unsignedInteger(static_cast<std::uint64_t>(items.size()));
	for (const InventoryState* item : items)
	{
		hasher.string(item->stableId);
		hasher.signedInteger(item->type);
		hasher.signedInteger(item->status);
		hasher.signedInteger(item->beatitude);
		hasher.signedInteger(item->count);
		hasher.unsignedInteger(item->appearance);
		hasher.unsignedInteger(item->uid);
		hasher.signedInteger(item->x);
		hasher.signedInteger(item->y);
		hasher.boolean(item->identified);
		hasher.unsignedInteger(item->ownerUid);
		hasher.unsignedInteger(item->interactNpcUid);
		hasher.boolean(item->forcedPickup);
		hasher.boolean(item->droppable);
		hasher.boolean(item->soldToShop);
		hasher.boolean(item->hiddenFromShop);
		hasher.boolean(item->notifyIcon);
		hasher.boolean(item->spellNotifyIcon);
		hasher.byte(item->tradingSkillRequirement);
		hasher.boolean(item->specialShopConsumable);
	}
}

void appendRuntimeInventoryState(CanonicalHasher& hasher,
	const InventoryState& item)
{
	hasher.string(item.stableId);
	hasher.signedInteger(item.type);
	hasher.signedInteger(item.status);
	hasher.signedInteger(item.beatitude);
	hasher.signedInteger(item.count);
	hasher.unsignedInteger(item.appearance);
	hasher.unsignedInteger(item.uid);
	hasher.signedInteger(item.x);
	hasher.signedInteger(item.y);
	hasher.boolean(item.identified);
	hasher.unsignedInteger(item.ownerUid);
	hasher.unsignedInteger(item.interactNpcUid);
	hasher.boolean(item.forcedPickup);
	hasher.boolean(item.droppable);
	hasher.boolean(item.soldToShop);
	hasher.boolean(item.hiddenFromShop);
	hasher.boolean(item.notifyIcon);
	hasher.boolean(item.spellNotifyIcon);
	hasher.byte(item.tradingSkillRequirement);
	hasher.boolean(item.specialShopConsumable);
}

using LootbagRuntimeOrderKey = std::tuple<
	std::uint32_t, std::int32_t, std::int32_t, bool, bool,
	std::vector<RuntimeInventoryOrderKey>>;

LootbagRuntimeOrderKey lootbagRuntimeOrderKey(const LootbagState& lootbag)
{
	std::vector<RuntimeInventoryOrderKey> itemKeys;
	itemKeys.reserve(lootbag.items.size());
	for (const InventoryState& item : lootbag.items)
	{
		itemKeys.push_back(runtimeInventoryOrderKey(item));
	}
	std::sort(itemKeys.begin(), itemKeys.end());
	return std::make_tuple(lootbag.key, lootbag.spawnX, lootbag.spawnY,
		lootbag.spawnedOnGround, lootbag.looted, std::move(itemKeys));
}

void appendSpellElementRuntime(CanonicalHasher& hasher,
	const SpellElementState& element, const HashMode mode)
{
	hasher.signedInteger(element.damage);
	hasher.signedInteger(element.damageSecondary);
	hasher.signedInteger(element.durationSecondary);
	hasher.floating(element.damageMultiplier, mode);
	hasher.floating(element.damageSecondaryMultiplier, mode);
	hasher.floating(element.channeledManaMultiplier, mode);
	hasher.floating(element.durationMultiplier, mode);
	hasher.floating(element.durationSecondaryMultiplier, mode);
	hasher.signedInteger(element.channeledManaDuration);
	hasher.signedInteger(element.duration);
	hasher.string(element.internalName);
	hasher.signedInteger(element.elementId);
	hasher.boolean(element.canBeLearned);
	hasher.signedInteger(element.channeledMana);
	hasher.boolean(element.fociSpell);
	hasher.unsignedInteger(static_cast<std::uint64_t>(element.elements.size()));
	for (const SpellElementState& child : element.elements)
	{
		appendSpellElementRuntime(hasher, child, mode);
	}
}

void appendActiveSpellRuntime(CanonicalHasher& hasher,
	const ActiveSpellState& spell, const HashMode mode)
{
	hasher.signedInteger(spell.id);
	hasher.string(spell.internalName);
	hasher.signedInteger(spell.difficulty);
	hasher.boolean(spell.sustain);
	hasher.boolean(spell.magicstaff);
	hasher.boolean(spell.spellbook);
	hasher.boolean(spell.magicGrimoire);
	hasher.floating(spell.magicGrimoirePotency, mode);
	hasher.floating(spell.magicGrimoireManaReduction, mode);
	hasher.boolean(spell.hideFromUi);
	hasher.signedInteger(spell.rangefinder);
	hasher.unsignedInteger(spell.casterUid);
	hasher.floating(spell.distance, mode);
	hasher.floating(spell.distanceMultiplier, mode);
	hasher.signedInteger(spell.skillId);
	hasher.floating(spell.castTime, mode);
	hasher.floating(spell.castTimeMultiplier, mode);
	hasher.signedInteger(spell.mana);
	hasher.signedInteger(spell.radius);
	hasher.floating(spell.radiusMultiplier, mode);
	hasher.signedInteger(spell.dropTable);
	hasher.signedInteger(spell.lifeTime);
	hasher.floating(spell.lifeTimeMultiplier, mode);
	hasher.signedInteger(spell.sustainEffectDissipate);
	hasher.signedInteger(spell.channelDuration);
	hasher.signedInteger(spell.channelEffectStrength);
	hasher.unsignedInteger(static_cast<std::uint64_t>(spell.elements.size()));
	for (const SpellElementState& element : spell.elements)
	{
		appendSpellElementRuntime(hasher, element, mode);
	}
}

template <typename T>
void appendIntegralRuntimeVector(CanonicalHasher& hasher,
	const std::vector<T>& values)
{
	hasher.unsignedInteger(static_cast<std::uint64_t>(values.size()));
	for (const T value : values)
	{
		if constexpr (std::is_signed<T>::value)
		{
			hasher.signedInteger(value);
		}
		else
		{
			hasher.unsignedInteger(value);
		}
	}
}

void appendNonPlayerStatProjection(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat)
{
	hasher.boolean(stat.present);
	hasher.boolean(stat.complete);
	hasher.boolean(stat.captureTruncated);
	hasher.string(stat.source);
	hasher.signedInteger(stat.type);
	hasher.signedInteger(stat.sex);
	hasher.unsignedInteger(stat.appearance);
	hasher.string(stat.name);
	hasher.string(stat.customDialogueId);
	hasher.signedInteger(stat.hp);
	hasher.signedInteger(stat.maxHp);
	hasher.signedInteger(stat.oldHp);
	hasher.signedInteger(stat.mp);
	hasher.signedInteger(stat.maxMp);
	for (const std::int32_t value : stat.primaryAttributes)
	{
		hasher.signedInteger(value);
	}
	hasher.signedInteger(stat.experience);
	hasher.signedInteger(stat.level);
	hasher.signedInteger(stat.gold);
	hasher.signedInteger(stat.hunger);
	for (const std::int32_t value : stat.randomAttributes)
	{
		hasher.signedInteger(value);
	}
	for (const std::int32_t value : stat.randomVitals)
	{
		hasher.signedInteger(value);
	}
	hasher.signedInteger(stat.randomLevel);
	hasher.signedInteger(stat.randomGold);
	appendIntegralRuntimeVector(hasher, stat.miscFlags);
	appendIntegralRuntimeVector(hasher, stat.proficiencies);
	hasher.unsignedInteger(static_cast<std::uint64_t>(stat.effects.size()));
	for (const std::uint8_t value : stat.effects)
	{
		hasher.byte(value);
	}
	appendIntegralRuntimeVector(hasher, stat.effectTimers);
	appendIntegralRuntimeVector(hasher, stat.effectAccretionTimes);
	hasher.boolean(stat.defending);
	hasher.unsignedInteger(stat.parrying);
	hasher.unsignedInteger(stat.leaderUid);
	hasher.unsignedInteger(stat.poisonKillerUid);
	hasher.unsignedInteger(stat.killerUid);
	hasher.signedInteger(stat.killerKind);
	hasher.signedInteger(stat.killerMonster);
	hasher.signedInteger(stat.killerItem);
	hasher.string(stat.killerName);
	hasher.string(stat.obituary);
	hasher.signedInteger(stat.monsterIdleVar);
	hasher.unsignedInteger(static_cast<std::uint64_t>(stat.attributes.size()));
	for (const auto& attribute : stat.attributes)
	{
		hasher.string(attribute.first);
		hasher.string(attribute.second);
	}
}

void appendNonPlayerStatEditorTemplates(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat)
{
	hasher.boolean(stat.editorTemplatesTruncated);
	appendIntegralRuntimeVector(hasher, stat.editorItems);
	hasher.unsignedInteger(
		static_cast<std::uint64_t>(stat.editorItemStableIds.size()));
	for (const std::string& stableId : stat.editorItemStableIds)
	{
		hasher.string(stableId);
	}
}

void appendNonPlayerStatFollowers(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat)
{
	hasher.boolean(stat.followerUidsCaptureValid);
	hasher.boolean(stat.followerUidsCaptureTruncated);
	appendIntegralRuntimeVector(hasher, stat.followerUids);
}

void appendNonPlayerStatRangedAccuracy(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat, const HashMode mode)
{
	hasher.unsignedInteger(stat.rangedAccuracyLastTarget);
	hasher.floating(stat.rangedAccuracy, mode);
	hasher.unsignedInteger(stat.rangedAccuracyLastTick);
}

void appendNonPlayerStatItemLastDegradeTicks(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat)
{
	hasher.boolean(stat.itemLastDegradeTicksCaptureValid);
	hasher.boolean(stat.itemLastDegradeTicksCaptureTruncated);
	std::vector<std::pair<std::int32_t, std::uint32_t>> itemLastDegradeTicks =
		stat.itemLastDegradeTicks;
	std::sort(itemLastDegradeTicks.begin(), itemLastDegradeTicks.end());
	hasher.unsignedInteger(
		static_cast<std::uint64_t>(itemLastDegradeTicks.size()));
	for (const auto& entry : itemLastDegradeTicks)
	{
		hasher.signedInteger(entry.first);
		hasher.unsignedInteger(entry.second);
	}
}

void appendNonPlayerStatOwnedItems(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat)
{
	const auto appendItems = [&hasher](const std::vector<InventoryState>& items)
	{
		hasher.unsignedInteger(static_cast<std::uint64_t>(items.size()));
		for (const InventoryState& item : items)
		{
			hasher.string(item.stableId);
			hasher.signedInteger(item.type);
			hasher.signedInteger(item.status);
			hasher.signedInteger(item.beatitude);
			hasher.signedInteger(item.count);
			hasher.unsignedInteger(item.appearance);
			hasher.unsignedInteger(item.uid);
			hasher.signedInteger(item.x);
			hasher.signedInteger(item.y);
			hasher.boolean(item.identified);
			hasher.unsignedInteger(item.ownerUid);
			hasher.unsignedInteger(item.interactNpcUid);
			hasher.boolean(item.forcedPickup);
			hasher.boolean(item.droppable);
			hasher.boolean(item.soldToShop);
			hasher.boolean(item.hiddenFromShop);
			hasher.boolean(item.notifyIcon);
			hasher.boolean(item.spellNotifyIcon);
			hasher.byte(item.tradingSkillRequirement);
			hasher.boolean(item.specialShopConsumable);
		}
	};
	hasher.boolean(stat.ownedItemsCaptureValid);
	hasher.boolean(stat.ownedItemsCaptureTruncated);
	hasher.unsignedInteger(stat.inventoryItemCount);
	hasher.unsignedInteger(stat.voidChestItemCount);
	appendItems(stat.inventory);
	appendItems(stat.voidChestInventory);
	appendItems(stat.detachedEquipment);
	for (const NonPlayerEquipmentBindingState& binding : stat.equipmentBindings)
	{
		hasher.byte(static_cast<std::uint8_t>(binding.container));
		hasher.unsignedInteger(binding.ordinal);
	}
}

void appendNonPlayerStatActiveSpells(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat, const HashMode mode)
{
	hasher.boolean(stat.activeSpellsCaptureValid);
	hasher.boolean(stat.activeSpellsCaptureTruncated);
	hasher.unsignedInteger(stat.activeSpellCount);
	hasher.unsignedInteger(static_cast<std::uint64_t>(stat.activeSpells.size()));
	for (const ActiveSpellState& spell : stat.activeSpells)
	{
		appendActiveSpellRuntime(hasher, spell, mode);
	}
}

void appendNonPlayerStatLootbags(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat)
{
	hasher.boolean(stat.lootbagsCaptureValid);
	hasher.boolean(stat.lootbagsCaptureTruncated);
	hasher.unsignedInteger(stat.lootbagCount);
	hasher.unsignedInteger(stat.lootbagItemCount);
	std::vector<std::pair<std::string, const LootbagState*>> lootbags;
	lootbags.reserve(stat.lootbags.size());
	for (const LootbagState& lootbag : stat.lootbags)
	{
		lootbags.emplace_back(nonPlayerLootbagOrderingKey(lootbag), &lootbag);
	}
	std::sort(lootbags.begin(), lootbags.end(), [](const auto& lhs,
		const auto& rhs) { return lhs.first < rhs.first; });
	hasher.unsignedInteger(static_cast<std::uint64_t>(lootbags.size()));
	for (const auto& entry : lootbags)
	{
		const LootbagState& lootbag = *entry.second;
		hasher.unsignedInteger(lootbag.key);
		hasher.signedInteger(lootbag.spawnX);
		hasher.signedInteger(lootbag.spawnY);
		hasher.boolean(lootbag.spawnedOnGround);
		hasher.boolean(lootbag.looted);
		hasher.unsignedInteger(
			static_cast<std::uint64_t>(lootbag.items.size()));
		// Lootbag contents are a vector and are consumed in stored order. Unlike
		// ordinary inventory lists, do not canonical-sort those Item values.
		for (const InventoryState& item : lootbag.items)
		{
			appendRuntimeInventoryState(hasher, item);
		}
	}
}

void appendNonPlayerStatLevelArrays(CanonicalHasher& hasher,
	const NonPlayerStatProjection& stat)
{
	appendIntegralRuntimeVector(hasher, stat.levelStatBonuses);
	appendIntegralRuntimeVector(hasher, stat.levelStatTimers);
}

void appendOneRuntimePlayerProjection(CanonicalHasher& hasher,
	const PlayerState& player, const HashMode mode,
	std::vector<std::pair<std::string, std::uint64_t>>* checkpoints = nullptr,
	const std::uint32_t hashVersion = HASH_VERSION)
{
	hasher.signedInteger(player.slot);
	hasher.signedInteger(player.normalHotbarSelectedSlot);
	hasher.signedInteger(player.magicHotbarSelectedSlot);
	hasher.boolean(player.magicHotbarActive);
	hasher.boolean(player.magicHotbarToggleLatched);
	hasher.boolean(player.shootMode);
	hasher.floating(player.movementQuickTurnRotation, mode);
	hasher.unsignedInteger(player.movementQuickTurnStartTicks);
	hasher.boolean(player.movementDoingQuickTurn);
	hasher.signedInteger(player.quickTurnDirection);
	hasher.floating(player.quickTurnSpeed, mode);
	hasher.boolean(player.controlEnabled);
	hasher.unsignedInteger(player.entityUid);
	hasher.floating(player.playerLastX, mode);
	hasher.floating(player.playerLastY, mode);
	if (checkpoints)
	{
		checkpoints->emplace_back("player_controls", hasher.value());
	}
	appendIntegralRuntimeVector(hasher, player.normalHotbarItemUids);
	appendIntegralRuntimeVector(hasher, player.magicHotbarItemUids);
	hasher.unsignedInteger(static_cast<std::uint64_t>(player.alternateHotbarItemUids.size()));
	for (const auto& hotbar : player.alternateHotbarItemUids)
	{
		appendIntegralRuntimeVector(hasher, hotbar);
	}
	if (checkpoints)
	{
		checkpoints->emplace_back("hotbar_item_references", hasher.value());
	}
	hasher.unsignedInteger(static_cast<std::uint64_t>(player.equipmentSlots.size()));
	for (const std::string& slot : player.equipmentSlots)
	{
		hasher.string(slot);
	}
	if (checkpoints)
	{
		checkpoints->emplace_back("equipment_slot_names", hasher.value());
	}

	appendRuntimeInventory(hasher, [&player] {
		std::vector<const InventoryState*> items;
		items.reserve(player.inventory.size());
		for (const InventoryState& item : player.inventory)
		{
			items.push_back(&item);
		}
		return items;
	}());
	if (checkpoints)
	{
		checkpoints->emplace_back("inventory_items", hasher.value());
	}
	// Equipment and slot names are parallel production arrays. Hash their
	// association explicitly as well as the independently canonicalized lists,
	// so moving an item between slots cannot disappear from the projection.
	const std::size_t equipmentBindingCount = std::min(
		player.equipment.size(), player.equipmentSlots.size());
	std::vector<std::size_t> equipmentBindings(equipmentBindingCount);
	for (std::size_t index = 0; index < equipmentBindingCount; ++index)
	{
		equipmentBindings[index] = index;
	}
	std::sort(equipmentBindings.begin(), equipmentBindings.end(), [&player](
		const std::size_t lhs, const std::size_t rhs) {
		return std::make_tuple(player.equipmentSlots[lhs],
			runtimeInventoryOrderKey(player.equipment[lhs]))
			< std::make_tuple(player.equipmentSlots[rhs],
				runtimeInventoryOrderKey(player.equipment[rhs]));
	});
	hasher.unsignedInteger(static_cast<std::uint64_t>(equipmentBindingCount));
	for (const std::size_t index : equipmentBindings)
	{
		hasher.string(player.equipmentSlots[index]);
		appendRuntimeInventoryState(hasher, player.equipment[index]);
	}
	// A length mismatch is rejected by restore validation. Preserve malformed
	// diagnostic states distinctly rather than silently dropping unmatched data.
	if (player.equipment.size() != player.equipmentSlots.size())
	{
		hasher.unsignedInteger(static_cast<std::uint64_t>(player.equipment.size()));
		hasher.unsignedInteger(static_cast<std::uint64_t>(player.equipmentSlots.size()));
		for (std::size_t index = equipmentBindingCount;
			index < player.equipment.size(); ++index)
		{
			appendRuntimeInventoryState(hasher, player.equipment[index]);
		}
		for (std::size_t index = equipmentBindingCount;
			index < player.equipmentSlots.size(); ++index)
		{
			hasher.string(player.equipmentSlots[index]);
		}
	}
	appendRuntimeInventory(hasher, [&player] {
		std::vector<const InventoryState*> items;
		items.reserve(player.equipment.size());
		for (const InventoryState& item : player.equipment)
		{
			items.push_back(&item);
		}
		return items;
	}());
	if (checkpoints)
	{
		checkpoints->emplace_back("equipment_items", hasher.value());
	}

	const PlayerState::RuntimeStatState& stats = player.runtimeStat;
	hasher.boolean(stats.complete);
	hasher.signedInteger(stats.type);
	hasher.signedInteger(stats.sex);
	hasher.unsignedInteger(stats.appearance);
	hasher.string(stats.name);
	hasher.string(stats.customDialogueId);
	hasher.signedInteger(stats.maxHp);
	hasher.signedInteger(stats.oldHp);
	hasher.signedInteger(stats.maxMp);
	hasher.signedInteger(stats.experience);
	hasher.signedInteger(stats.level);
	hasher.signedInteger(stats.gold);
	hasher.signedInteger(stats.hunger);
	for (const std::int32_t value : stats.randomAttributes)
	{
		hasher.signedInteger(value);
	}
	for (const std::int32_t value : stats.randomVitals)
	{
		hasher.signedInteger(value);
	}
	hasher.signedInteger(stats.randomLevel);
	hasher.signedInteger(stats.randomGold);
	appendIntegralRuntimeVector(hasher, stats.miscFlags);
	appendIntegralRuntimeVector(hasher, stats.levelStatBonuses);
	appendIntegralRuntimeVector(hasher, stats.levelStatTimers);
	appendIntegralRuntimeVector(hasher, stats.proficiencies);
	appendIntegralRuntimeVector(hasher, stats.effectAccretionTimes);
	hasher.unsignedInteger(static_cast<std::uint64_t>(stats.attributes.size()));
	for (const auto& attribute : stats.attributes)
	{
		hasher.string(attribute.first);
		hasher.string(attribute.second);
	}
	if (checkpoints)
	{
		checkpoints->emplace_back("runtime_stat_core", hasher.value());
	}
	hasher.boolean(stats.defending);
	hasher.unsignedInteger(stats.parrying);
	hasher.unsignedInteger(stats.rangedAccuracyLastTarget);
	hasher.floating(stats.rangedAccuracy, mode);
	hasher.unsignedInteger(stats.rangedAccuracyLastTick);
	hasher.unsignedInteger(stats.leaderUid);
	hasher.unsignedInteger(stats.poisonKillerUid);
	hasher.unsignedInteger(stats.killerUid);
	hasher.signedInteger(stats.killerKind);
	hasher.signedInteger(stats.killerMonster);
	hasher.signedInteger(stats.killerItem);
	hasher.string(stats.killerName);
	hasher.string(stats.obituary);
	appendIntegralRuntimeVector(hasher, stats.followerUids);
	hasher.unsignedInteger(static_cast<std::uint64_t>(stats.activeSpells.size()));
	for (const ActiveSpellState& spell : stats.activeSpells)
	{
		appendActiveSpellRuntime(hasher, spell, mode);
	}
	hasher.unsignedInteger(static_cast<std::uint64_t>(stats.channeledSpells.size()));
	for (const ActiveSpellState& spell : stats.channeledSpells)
	{
		appendActiveSpellRuntime(hasher, spell, mode);
	}
	if (checkpoints)
	{
		checkpoints->emplace_back("runtime_stat_combat_spells", hasher.value());
	}
	hasher.signedInteger(stats.monsterIdleVar);
	auto itemLastDegradeTicks = stats.itemLastDegradeTicks;
	std::sort(itemLastDegradeTicks.begin(), itemLastDegradeTicks.end());
	hasher.unsignedInteger(static_cast<std::uint64_t>(itemLastDegradeTicks.size()));
	for (const auto& itemTick : itemLastDegradeTicks)
	{
		hasher.signedInteger(itemTick.first);
		hasher.unsignedInteger(itemTick.second);
	}
	appendRuntimeInventory(hasher, [&stats] {
		std::vector<const InventoryState*> items;
		items.reserve(stats.voidChestInventory.size());
		for (const InventoryState& item : stats.voidChestInventory)
		{
			items.push_back(&item);
		}
		return items;
	}());

	std::vector<const LootbagState*> lootbags;
	lootbags.reserve(stats.playerLootbags.size());
	for (const LootbagState& lootbag : stats.playerLootbags)
	{
		lootbags.push_back(&lootbag);
	}
	std::sort(lootbags.begin(), lootbags.end(), [](const LootbagState* lhs,
		const LootbagState* rhs) {
		return lootbagRuntimeOrderKey(*lhs) < lootbagRuntimeOrderKey(*rhs);
	});
	hasher.unsignedInteger(static_cast<std::uint64_t>(lootbags.size()));
	for (const LootbagState* lootbag : lootbags)
	{
		hasher.unsignedInteger(lootbag->key);
		hasher.signedInteger(lootbag->spawnX);
		hasher.signedInteger(lootbag->spawnY);
		hasher.boolean(lootbag->spawnedOnGround);
		hasher.boolean(lootbag->looted);
		std::vector<const InventoryState*> items;
		items.reserve(lootbag->items.size());
		for (const InventoryState& item : lootbag->items)
		{
			items.push_back(&item);
		}
		appendRuntimeInventory(hasher, std::move(items));
	}
	if (checkpoints)
	{
		checkpoints->emplace_back("runtime_stat_lifetime_resources", hasher.value());
	}
	if (hashVersion >= 4)
	{
		const PlayerSpellMechanicsState& mechanics = player.spellMechanics;
		hasher.boolean(mechanics.complete);
		for (const std::int32_t value : mechanics.sustainedSpellMpUsed)
		{
			hasher.signedInteger(value);
		}
		for (const std::int32_t value : mechanics.baseSpellMpUsed)
		{
			hasher.signedInteger(value);
		}
		const auto appendPairs = [&hasher](const auto& pairs)
		{
			hasher.unsignedInteger(static_cast<std::uint64_t>(pairs.size()));
			for (const auto& pair : pairs)
			{
				hasher.signedInteger(pair.first);
				hasher.signedInteger(pair.second);
			}
		};
		hasher.unsignedInteger(static_cast<std::uint64_t>(
			mechanics.sustainedSpellIdCounters.size()));
		for (const auto& pair : mechanics.sustainedSpellIdCounters)
		{
			hasher.signedInteger(pair.first);
			hasher.floating(pair.second, mode);
		}
		appendPairs(mechanics.baseSpellLevelUpProcs);
		appendPairs(mechanics.escalatingSpellRngRolls);
		if (checkpoints)
		{
			checkpoints->emplace_back("player_spell_mechanics", hasher.value());
		}
	}
	if (hashVersion >= 5)
	{
		const PlayerCompendiumProgressState& progress = player.compendiumProgress;
		hasher.boolean(progress.complete);
		hasher.unsignedInteger(static_cast<std::uint64_t>(progress.itemEvents.size()));
		for (const auto& category : progress.itemEvents)
		{
			hasher.string(category.first);
			hasher.unsignedInteger(static_cast<std::uint64_t>(category.second.size()));
			for (const auto& event : category.second)
			{
				hasher.signedInteger(event.first);
				hasher.signedInteger(event.second);
			}
		}
		hasher.unsignedInteger(static_cast<std::uint64_t>(progress.floorEvents.size()));
		for (const auto& floor : progress.floorEvents)
		{
			hasher.signedInteger(floor.first);
			hasher.unsignedInteger(static_cast<std::uint64_t>(floor.second.size()));
			for (const auto& category : floor.second)
			{
				hasher.string(category.first);
				hasher.unsignedInteger(static_cast<std::uint64_t>(category.second.size()));
				for (const auto& event : category.second)
				{
					hasher.signedInteger(event.first);
					hasher.signedInteger(event.second);
				}
			}
		}
		hasher.floating(progress.playerDistAccum, mode);
		hasher.unsignedInteger(progress.playerSneakTime);
		hasher.unsignedInteger(progress.playerAliveTimeMoving);
		hasher.unsignedInteger(progress.playerAliveTimeStopped);
		hasher.unsignedInteger(progress.playerAliveTimeTotal);
		hasher.unsignedInteger(progress.playerGameTimeTotal);
		const auto appendTimes = [&hasher](const auto& times)
		{
			hasher.unsignedInteger(static_cast<std::uint64_t>(times.size()));
			for (const auto& entry : times)
			{
				hasher.signedInteger(entry.first);
				hasher.unsignedInteger(entry.second);
			}
		};
		appendTimes(progress.playerEquipSlotTime);
		appendTimes(progress.allyTimeSpent);
		if (checkpoints)
		{
			checkpoints->emplace_back("player_compendium_progress", hasher.value());
		}
	}
}

std::uint64_t hashOneRuntimePlayerProjection(const PlayerState& player,
	const HashMode mode,
	std::vector<std::pair<std::string, std::uint64_t>>* checkpoints = nullptr,
	const std::uint32_t hashVersion = HASH_VERSION)
{
	CanonicalHasher hasher;
	hasher.string("PLAYER_RUNTIME_PLAYER");
	appendOneRuntimePlayerProjection(hasher, player, mode, checkpoints, hashVersion);
	return hasher.value();
}

void appendRuntimePlayerProjection(CanonicalHasher& hasher,
	const Snapshot& snapshot, const HashMode mode,
	const std::uint32_t hashVersion)
{
	appendOneRuntimePlayerProjection(hasher, snapshot.player, mode, nullptr, hashVersion);
	std::vector<const PlayerState*> activePlayers;
	activePlayers.reserve(snapshot.playerSlots.size());
	for (const PlayerState& player : snapshot.playerSlots)
	{
		activePlayers.push_back(&player);
	}
	std::sort(activePlayers.begin(), activePlayers.end(),
		[](const PlayerState* lhs, const PlayerState* rhs) {
			return lhs->slot < rhs->slot;
		});
	hasher.unsignedInteger(static_cast<std::uint64_t>(activePlayers.size()));
	for (const PlayerState* player : activePlayers)
	{
		appendOneRuntimePlayerProjection(hasher, *player, mode, nullptr, hashVersion);
	}
}

std::uint64_t hashCategory(const Snapshot& snapshot, const std::string& category,
	const HashMode mode, const std::uint32_t hashVersion)
{
	CanonicalHasher hasher;
	hasher.string(category);
	if (category == "PLAYER")
	{
		const PlayerState& player = snapshot.player;
		hasher.signedInteger(player.slot);
		hasher.floating(player.x, mode);
		hasher.floating(player.y, mode);
		hasher.floating(player.z, mode);
		hasher.floating(player.yaw, mode);
		hasher.floating(player.pitch, mode);
		hasher.floating(player.roll, mode);
		hasher.floating(player.velocityX, mode);
		hasher.floating(player.velocityY, mode);
		hasher.floating(player.velocityZ, mode);
	hasher.signedInteger(player.hp);
		hasher.signedInteger(player.mp);
		hasher.signedInteger(player.strength);
		hasher.signedInteger(player.dexterity);
		hasher.signedInteger(player.constitution);
		hasher.signedInteger(player.intelligence);
		hasher.signedInteger(player.perception);
		hasher.signedInteger(player.charisma);
		hasher.signedInteger(player.selectedHotbar);
		hasher.unsignedInteger(static_cast<std::uint64_t>(player.effects.size()));
		for (const std::int32_t effect : player.effects)
		{
			hasher.signedInteger(effect);
		}
		hasher.unsignedInteger(static_cast<std::uint64_t>(player.effectTimers.size()));
		for (const std::int32_t timer : player.effectTimers)
		{
			hasher.signedInteger(timer);
		}
	}
	else if (category == "PLAYER_RUNTIME")
	{
		appendRuntimePlayerProjection(hasher, snapshot, mode, hashVersion);
	}
	else if (category == "WORLD")
	{
		hasher.string(snapshot.map);
		hasher.string(snapshot.mapInstance);
		hasher.signedInteger(snapshot.level);
	}
	else if (category == "MAP")
	{
		hasher.unsignedInteger(snapshot.mapSeed);
		std::vector<std::string> features = snapshot.mapFeatures;
		std::sort(features.begin(), features.end());
		hasher.unsignedInteger(static_cast<std::uint64_t>(features.size()));
		for (const std::string& feature : features)
		{
			hasher.string(feature);
		}
	}
	else if (category == "INVENTORY")
	{
		std::vector<const InventoryState*> items;
		items.reserve(snapshot.player.inventory.size()
			+ snapshot.player.equipment.size());
		for (const InventoryState& item : snapshot.player.inventory)
		{
			items.push_back(&item);
		}
		for (const InventoryState& item : snapshot.player.equipment)
		{
			items.push_back(&item);
		}
		appendInventory(hasher, std::move(items), mode);
	}
	else if (category == "PLAYABLE_Z")
	{
		hasher.signedInteger(snapshot.player.playableFloor);
		hasher.signedInteger(snapshot.player.authoredMapLayer);
		std::vector<std::string> features = snapshot.playableZFeatures;
		std::sort(features.begin(), features.end());
		hasher.unsignedInteger(static_cast<std::uint64_t>(features.size()));
		for (const std::string& feature : features)
		{
			hasher.string(feature);
		}
		std::vector<const EntityState*> entities;
		for (const EntityState& entity : snapshot.entities)
		{
			entities.push_back(&entity);
		}
		std::sort(entities.begin(), entities.end(), [](const EntityState* lhs,
			const EntityState* rhs) {
			return entityOrderKey(*lhs, false) < entityOrderKey(*rhs, false);
		});
		for (const EntityState* entity : entities)
		{
			hasher.string(entityKey(*entity));
			hasher.signedInteger(entity->playableFloor);
			hasher.signedInteger(entity->authoredMapLayer);
		}
	}
	else if (category == "ENTITIES")
	{
		std::vector<const EntityState*> entities;
		for (const EntityState& entity : snapshot.entities)
		{
			entities.push_back(&entity);
		}
		std::sort(entities.begin(), entities.end(), [hashVersion](
			const EntityState* lhs, const EntityState* rhs) {
			return entityOrderKey(*lhs, hashVersion >= 6, hashVersion >= 7,
				hashVersion >= 8, hashVersion >= 9, hashVersion >= 10,
				hashVersion == 11, hashVersion >= 12, hashVersion >= 12,
				hashVersion >= 13, hashVersion >= 14)
				< entityOrderKey(*rhs, hashVersion >= 6, hashVersion >= 7,
					hashVersion >= 8, hashVersion >= 9, hashVersion >= 10,
					hashVersion == 11, hashVersion >= 12, hashVersion >= 12,
					hashVersion >= 13, hashVersion >= 14);
		});
		hasher.unsignedInteger(static_cast<std::uint64_t>(entities.size()));
		for (const EntityState* entity : entities)
		{
			hasher.string(entityKey(*entity));
			hasher.string(entity->kind);
			hasher.signedInteger(entity->sprite);
			hasher.signedInteger(entity->playableFloor);
			hasher.signedInteger(entity->authoredMapLayer);
			hasher.unsignedInteger(entity->ticks);
			hasher.floating(entity->x, mode);
			hasher.floating(entity->y, mode);
			hasher.floating(entity->z, mode);
			hasher.floating(entity->yaw, mode);
			hasher.floating(entity->pitch, mode);
			hasher.floating(entity->roll, mode);
			hasher.floating(entity->velocityX, mode);
			hasher.floating(entity->velocityY, mode);
			hasher.floating(entity->velocityZ, mode);
			hasher.string(entity->parentPersistentId != 0
				? "persistent:" + std::to_string(entity->parentPersistentId)
				: "runtime:" + std::to_string(entity->parentUid));
			hasher.unsignedInteger(static_cast<std::uint64_t>(entity->skills.size()));
			for (const std::int32_t skill : entity->skills)
			{
				hasher.signedInteger(skill);
			}
			hasher.unsignedInteger(static_cast<std::uint64_t>(entity->floatingSkills.size()));
			for (const double skill : entity->floatingSkills)
			{
				hasher.floating(skill, mode);
			}
			hasher.unsignedInteger(static_cast<std::uint64_t>(entity->flags.size()));
			for (const std::uint8_t flag : entity->flags)
			{
				hasher.byte(flag);
			}
			hasher.string(entity->text);
			if (hashVersion >= 6)
			{
				appendNonPlayerStatProjection(hasher,
					entity->nonPlayerStat);
			}
			if (hashVersion >= 7)
			{
				appendNonPlayerStatEditorTemplates(hasher,
					entity->nonPlayerStat);
			}
			if (hashVersion >= 8)
			{
				appendNonPlayerStatFollowers(hasher,
					entity->nonPlayerStat);
			}
			if (hashVersion >= 9)
			{
				appendNonPlayerStatRangedAccuracy(hasher,
					entity->nonPlayerStat, mode);
			}
			if (hashVersion >= 10)
			{
				appendNonPlayerStatItemLastDegradeTicks(hasher,
					entity->nonPlayerStat);
			}
			if (hashVersion >= 11)
			{
				appendNonPlayerStatOwnedItems(hasher, entity->nonPlayerStat);
			}
			if (hashVersion >= 12)
			{
				appendNonPlayerStatActiveSpells(hasher,
					entity->nonPlayerStat, mode);
			}
			if (hashVersion >= 13)
			{
				appendNonPlayerStatLootbags(hasher,
					entity->nonPlayerStat);
			}
			if (hashVersion >= 14)
			{
				appendNonPlayerStatLevelArrays(hasher,
					entity->nonPlayerStat);
			}
		}
	}
	else if (category == "RNG")
	{
		std::vector<const RngState*> streams;
		for (const RngState& stream : snapshot.rng)
		{
			streams.push_back(&stream);
		}
		std::sort(streams.begin(), streams.end(), [](const RngState* lhs,
			const RngState* rhs) {
			return rngOrderKey(*lhs) < rngOrderKey(*rhs);
		});
		hasher.unsignedInteger(static_cast<std::uint64_t>(streams.size()));
		for (const RngState* stream : streams)
		{
			hasher.string(stream->name);
			hasher.boolean(stream->seeded);
			hasher.unsignedInteger(stream->seedSize);
			hasher.unsignedInteger(stream->index1);
			hasher.unsignedInteger(stream->index2);
			hasher.unsignedInteger(stream->bytesRead);
			for (const std::uint8_t byte : stream->seed)
			{
				hasher.byte(byte);
			}
			for (const std::uint8_t byte : stream->buffer)
			{
				hasher.byte(byte);
			}
		}
	}
	else if (category == "GAMEPLAY_TIMERS")
	{
		std::vector<std::pair<std::string, std::uint64_t>> timers =
			snapshot.gameplayTimers;
		std::sort(timers.begin(), timers.end());
		hasher.unsignedInteger(static_cast<std::uint64_t>(timers.size()));
		for (const auto& timer : timers)
		{
			hasher.string(timer.first);
			hasher.unsignedInteger(timer.second);
		}
	}
	return hasher.value();
}

Json inventoryToJson(const InventoryState& item)
{
	return Json{
		{"stable_id", item.stableId}, {"type", item.type},
		{"status", item.status}, {"beatitude", item.beatitude},
		{"count", item.count}, {"appearance", item.appearance},
		{"uid", item.uid}, {"x", item.x}, {"y", item.y},
		{"identified", item.identified}
	};
}

Json buildCanonicalDiagnostics(const Snapshot& snapshot, const SnapshotPhase phase)
{
	Json projection = {
			{"schema_version", CANONICAL_DIAGNOSTICS_VERSION},
		{"hash_version", HASH_VERSION},
		{"tick", snapshot.tick},
		{"phase", snapshotPhaseName(phase)},
		{"hashes_remain_authoritative", true},
		{"ordering", "canonical_hash_order_keys_v1_plus_diagnostic_ties"},
		{"field_contract", {
				{"ENTITIES", Json::array({"identity", "kind", "sprite", "playable_floor",
					"authored_map_layer", "ticks", "position", "rotation", "velocity",
					"parent_identity", "skills", "floating_skills", "flags", "text_fnv1a64",
					"non_player_stat_projection.partial_scalars_effects_identity_attribute_digest_bounded_follower_uids_ranged_accuracy_item_last_degrade_ticks_owned_items_equipment_bindings_stat_owned_active_magic_effect_spell_digests_ordered_lootbag_item_values_and_level_stat_bonuses_and_timers"})},
			{"INVENTORY", Json::array({"identity", "type", "status", "beatitude", "count",
				"appearance", "uid", "x", "y", "identified"})},
			{"PLAYABLE_Z", Json::array({"player_floor", "player_authored_map_layer",
				"map_features", "entities[].identity", "entities[].playable_floor",
				"entities[].authored_map_layer"})},
			{"RNG", Json::array({"name", "seeded", "seed_size", "index1", "index2",
				"bytes_read", "seed_bytes_hex", "buffer_bytes_hex"})},
			{"PLAYER_RUNTIME", Json::array({"player_runtime_controls", "hotbar_item_uids",
				"equipment_slot_bindings", "inventory_ownership_metadata", "runtime_stat",
				"runtime_stat.active_spells", "runtime_stat.active_spells[].elements"})}
		}},
		{"diagnostics_only_fields", Json::array({
			"ENTITIES.non_player_stat_projection.monster_sound_channel_observation"
		})},
			{"runtime_state_coverage", {
					{"non_player_stats", "partial scalar/effect projection plus bounded editor identity, follower UID, ranged accuracy, item degradation, inventory, void-chest, detached equipment, explicit equipment-slot aliases, Stat-owned active magic-effect spell graphs, bounded lootbag map keys, placement flags, and ordered copied Item values, plus level-up stat bonus and timer arrays; still excludes custom ownership links, audio channel reconstruction, and native linked-list reconstruction"}
		}},
		{"limits", {
			{"entities", MAX_DIAGNOSTIC_ENTITIES},
			{"inventory_entries", MAX_DIAGNOSTIC_INVENTORY},
			{"rng_streams", MAX_DIAGNOSTIC_RNG_STREAMS},
			{"playable_z_features", MAX_DIAGNOSTIC_FEATURES},
			{"non_player_lootbags", 256},
			{"non_player_lootbag_items_total", 256},
			{"identity_bytes", MAX_DIAGNOSTIC_IDENTITY_BYTES}
		}},
		{"truncated", Json::object()},
		{"complete", true}
	};

	const auto recordCollection = [&projection](const char* name,
		const std::size_t total, const std::size_t included)
	{
		projection["counts"][name] = {
			{"total", total}, {"included", included}, {"omitted", total - included}
		};
		if (included != total)
		{
			projection["truncated"][name] = true;
			projection["complete"] = false;
		}
	};

	projection["player"] = {
		{"slot", snapshot.player.slot},
		{"playable_floor", snapshot.player.playableFloor},
		{"authored_map_layer", snapshot.player.authoredMapLayer}
	};
	projection["playable_z"] = {
		{"player_floor", snapshot.player.playableFloor},
		{"player_authored_map_layer", snapshot.player.authoredMapLayer},
		{"map_features", Json::array()},
		{"entities", Json::array()}
	};

	std::vector<std::string> zFeatures = snapshot.playableZFeatures;
	std::sort(zFeatures.begin(), zFeatures.end());
	const std::size_t featureCount = std::min(zFeatures.size(), MAX_DIAGNOSTIC_FEATURES);
	for (std::size_t index = 0; index < featureCount; ++index)
	{
		bool clipped = false;
		const std::string feature = boundedDiagnosticString(
			zFeatures[index], MAX_DIAGNOSTIC_IDENTITY_BYTES, clipped);
		projection["playable_z"]["map_features"].push_back(feature);
		if (clipped)
		{
			projection["truncated"]["playable_z_feature_string"] = true;
			projection["complete"] = false;
		}
	}
	recordCollection("playable_z_features", zFeatures.size(), featureCount);

	std::vector<const EntityState*> entities;
	entities.reserve(snapshot.entities.size());
	for (const EntityState& entity : snapshot.entities)
	{
		entities.push_back(&entity);
	}
	std::sort(entities.begin(), entities.end(), [](const EntityState* lhs,
		const EntityState* rhs) {
		return entityOrderKey(*lhs, true, true, true, true, true, true, true, true, true, true)
			< entityOrderKey(*rhs, true, true, true, true, true, true, true, true, true, true);
	});
	const std::size_t entityCount = std::min(entities.size(), MAX_DIAGNOSTIC_ENTITIES);
	for (std::size_t index = 0; index < entityCount; ++index)
	{
		const EntityState& entity = *entities[index];
		bool identityClipped = false;
		const std::string identity = boundedDiagnosticString(
			entityKey(entity), MAX_DIAGNOSTIC_IDENTITY_BYTES, identityClipped);
		bool kindClipped = false;
		const std::string kind = boundedDiagnosticString(
			entity.kind, MAX_DIAGNOSTIC_IDENTITY_BYTES, kindClipped);
		bool parentClipped = false;
		const std::string parentIdentity = boundedDiagnosticString(
			entity.parentPersistentId != 0
				? "persistent:" + std::to_string(entity.parentPersistentId)
				: "runtime:" + std::to_string(entity.parentUid),
			MAX_DIAGNOSTIC_IDENTITY_BYTES, parentClipped);
		Json skills = entity.skills;
		Json floatingSkills = Json::array();
		for (const double skill : entity.floatingSkills)
		{
			floatingSkills.push_back(diagnosticFloat(skill));
		}
		Json entry = {
			{"identity", identity}, {"identity_truncated", identityClipped},
			{"persistent_id", entity.persistentId}, {"runtime_uid", entity.uid},
			{"kind", kind}, {"kind_truncated", kindClipped},
			{"sprite", entity.sprite}, {"playable_floor", entity.playableFloor},
			{"authored_map_layer", entity.authoredMapLayer}, {"ticks", entity.ticks},
			{"position", {diagnosticFloat(entity.x), diagnosticFloat(entity.y), diagnosticFloat(entity.z)}},
			{"rotation", {diagnosticFloat(entity.yaw), diagnosticFloat(entity.pitch), diagnosticFloat(entity.roll)}},
			{"velocity", {diagnosticFloat(entity.velocityX), diagnosticFloat(entity.velocityY), diagnosticFloat(entity.velocityZ)}},
			{"parent_identity", parentIdentity}, {"parent_identity_truncated", parentClipped},
			{"parent_uid_ordering_metadata", entity.parentUid},
			{"parent_persistent_id_ordering_metadata", entity.parentPersistentId},
			{"skills", std::move(skills)}, {"floating_skills", std::move(floatingSkills)},
			{"flags", entity.flags},
			{"text_size", entity.text.size()},
			{"text_capture_truncated", entity.textCaptureTruncated},
			{"text_original_size", entity.textOriginalSize},
			{"text_fnv1a64", canonicalStringDigest(entity.text)}
		};
		if (entity.nonPlayerStat.present || !entity.nonPlayerStat.source.empty())
		{
			bool statDiagnosticsTruncated = false;
			entry["non_player_stat_projection"] =
				nonPlayerStatProjectionDiagnostics(
					entity.nonPlayerStat, statDiagnosticsTruncated);
			if (statDiagnosticsTruncated)
			{
				projection["truncated"]["non_player_stat_fields"] = true;
				projection["complete"] = false;
			}
			if (!entity.nonPlayerStat.present)
			{
				projection["incomplete"]["non_player_stat_capture"] = true;
				projection["complete"] = false;
			}
		}
		projection["entities"].push_back(entry);
		projection["playable_z"]["entities"].push_back({
			{"identity", identity}, {"persistent_id", entity.persistentId},
			{"runtime_uid", entity.uid}, {"playable_floor", entity.playableFloor},
			{"authored_map_layer", entity.authoredMapLayer}
		});
		if (identityClipped || kindClipped || parentClipped || entity.textCaptureTruncated)
		{
			projection["truncated"]["entity_field"] = true;
			projection["complete"] = false;
		}
	}
	recordCollection("entities", entities.size(), entityCount);
	recordCollection("playable_z_entities", entities.size(), entityCount);

	struct InventoryEntry
	{
		const InventoryState* item;
		const char* container;
	};
	std::vector<InventoryEntry> inventory;
	inventory.reserve(snapshot.player.inventory.size() + snapshot.player.equipment.size());
	for (const InventoryState& item : snapshot.player.inventory)
	{
		inventory.push_back({&item, "inventory"});
	}
	for (const InventoryState& item : snapshot.player.equipment)
	{
		inventory.push_back({&item, "equipment"});
	}
	std::sort(inventory.begin(), inventory.end(), [](const InventoryEntry& lhs,
		const InventoryEntry& rhs) {
		const InventoryOrderKey left = inventoryOrderKey(*lhs.item);
		const InventoryOrderKey right = inventoryOrderKey(*rhs.item);
		return left != right ? left < right : std::string(lhs.container) < rhs.container;
	});
	const std::size_t inventoryCount = std::min(inventory.size(), MAX_DIAGNOSTIC_INVENTORY);
	projection["inventory"] = Json::array();
	for (std::size_t index = 0; index < inventoryCount; ++index)
	{
		const InventoryState& item = *inventory[index].item;
		bool identityClipped = false;
		const std::string identity = boundedDiagnosticString(
			inventoryKey(item), MAX_DIAGNOSTIC_IDENTITY_BYTES, identityClipped);
		projection["inventory"].push_back({
			{"container", inventory[index].container}, {"identity", identity},
			{"identity_truncated", identityClipped}, {"type", item.type},
			{"status", item.status}, {"beatitude", item.beatitude},
			{"count", item.count}, {"appearance", item.appearance},
			{"uid", item.uid}, {"x", item.x}, {"y", item.y},
			{"identified", item.identified}
		});
		if (identityClipped)
		{
			projection["truncated"]["inventory_identity"] = true;
			projection["complete"] = false;
		}
	}
	recordCollection("inventory_entries", inventory.size(), inventoryCount);

	std::vector<const RngState*> rngStreams;
	rngStreams.reserve(snapshot.rng.size());
	for (const RngState& stream : snapshot.rng)
	{
		rngStreams.push_back(&stream);
	}
	std::sort(rngStreams.begin(), rngStreams.end(), [](const RngState* lhs,
		const RngState* rhs) {
		return rngOrderKey(*lhs) < rngOrderKey(*rhs);
	});
	const std::size_t rngCount = std::min(rngStreams.size(), MAX_DIAGNOSTIC_RNG_STREAMS);
	projection["rng"] = Json::array();
	for (std::size_t index = 0; index < rngCount; ++index)
	{
		const RngState& stream = *rngStreams[index];
		bool nameClipped = false;
		const std::string name = boundedDiagnosticString(
			stream.name, MAX_DIAGNOSTIC_IDENTITY_BYTES, nameClipped);
		projection["rng"].push_back({
			{"name", name}, {"name_truncated", nameClipped},
			{"seeded", stream.seeded}, {"seed_size", stream.seedSize},
			{"index1", stream.index1}, {"index2", stream.index2},
			{"bytes_read", stream.bytesRead},
			{"seed_bytes_hex", byteArrayHex(stream.seed.data(), stream.seed.size())},
			{"buffer_bytes_hex", byteArrayHex(stream.buffer.data(), stream.buffer.size())},
			{"seed_bytes_fnv1a64", byteArrayDigest(stream.seed.data(), stream.seed.size())},
			{"buffer_bytes_fnv1a64", byteArrayDigest(stream.buffer.data(), stream.buffer.size())}
		});
		if (nameClipped)
		{
			projection["truncated"]["rng_name"] = true;
			projection["complete"] = false;
		}
	}
	recordCollection("rng_streams", rngStreams.size(), rngCount);
	return projection;
}

} // namespace

bool makeOwnedStatWireV1(const std::uint32_t ownerEntityUid,
	const NonPlayerStatProjection& projection, OwnedStatWireV1& output,
	std::string& error)
{
	output = {};
	constexpr std::uint32_t sharedSentinelUid =
		static_cast<std::uint32_t>(-3);
	constexpr std::size_t maxOwnedValues = 65536;
	const auto boundedString = [](const std::string& value,
		const std::size_t maximum)
	{
		return value.size() <= maximum
			&& value.find('\0') == std::string::npos;
	};
	const auto boundedItems = [&boundedString, maxOwnedValues](
		const std::vector<InventoryState>& items)
	{
		if (items.size() > maxOwnedValues)
		{
			return false;
		}
		return std::all_of(items.begin(), items.end(),
			[&boundedString](const InventoryState& item)
			{
				return boundedString(item.stableId, 256);
			});
	};
	std::size_t lootbagItemCount = 0;
	bool lootbagValuesBounded = projection.lootbags.size() <= maxOwnedValues;
	for (const LootbagState& lootbag : projection.lootbags)
	{
		if (!lootbagValuesBounded)
		{
			break;
		}
		if (lootbag.items.size() > maxOwnedValues - lootbagItemCount
			|| !boundedItems(lootbag.items))
		{
			lootbagValuesBounded = false;
			break;
		}
		lootbagItemCount += lootbag.items.size();
	}
	std::size_t spellElementCount = 0;
	const auto boundedSpellElement = [&boundedString, &spellElementCount,
		maxOwnedValues](const auto& self, const SpellElementState& element,
		const std::size_t depth) -> bool
	{
		if (depth > 64 || ++spellElementCount > maxOwnedValues
			|| !boundedString(element.internalName, 256)
			|| !std::isfinite(element.damageMultiplier)
			|| !std::isfinite(element.damageSecondaryMultiplier)
			|| !std::isfinite(element.channeledManaMultiplier)
			|| !std::isfinite(element.durationMultiplier)
			|| !std::isfinite(element.durationSecondaryMultiplier)
			|| element.elements.size() > maxOwnedValues)
		{
			return false;
		}
		for (const SpellElementState& child : element.elements)
		{
			if (!self(self, child, depth + 1))
			{
				return false;
			}
		}
		return true;
	};
	bool spellValuesBounded = projection.activeSpells.size() <= 128;
	for (const ActiveSpellState& spell : projection.activeSpells)
	{
		if (!spellValuesBounded)
		{
			break;
		}
		if (!boundedString(spell.internalName, 256)
			|| !std::isfinite(spell.magicGrimoirePotency)
			|| !std::isfinite(spell.magicGrimoireManaReduction)
			|| !std::isfinite(spell.distance)
			|| !std::isfinite(spell.distanceMultiplier)
			|| !std::isfinite(spell.castTime)
			|| !std::isfinite(spell.castTimeMultiplier)
			|| !std::isfinite(spell.radiusMultiplier)
			|| !std::isfinite(spell.lifeTimeMultiplier)
			|| spell.elements.size() > maxOwnedValues)
		{
			spellValuesBounded = false;
			break;
		}
		for (const SpellElementState& element : spell.elements)
		{
			if (!boundedSpellElement(boundedSpellElement, element, 0))
			{
				spellValuesBounded = false;
				break;
			}
		}
		if (!spellValuesBounded)
		{
			break;
		}
	}
	const bool ownedItemCountBounded = projection.inventory.size() <= maxOwnedValues
		&& projection.voidChestInventory.size()
			<= maxOwnedValues - projection.inventory.size()
		&& projection.detachedEquipment.size() <= maxOwnedValues
			- projection.inventory.size() - projection.voidChestInventory.size();
	if (ownerEntityUid == 0 || ownerEntityUid == sharedSentinelUid
		|| ownerEntityUid > static_cast<std::uint32_t>(
			std::numeric_limits<std::int32_t>::max())
		|| !projection.present || projection.complete
		|| projection.source != "entity_child"
		|| projection.captureTruncated || projection.editorTemplatesTruncated
		|| projection.editorItems.size() > maxOwnedValues
		|| projection.editorItemStableIds.size() > maxOwnedValues
		|| projection.miscFlags.size() > maxOwnedValues
		|| projection.levelStatBonuses.size() > maxOwnedValues
		|| projection.levelStatTimers.size() > maxOwnedValues
		|| projection.proficiencies.size() > maxOwnedValues
		|| projection.effects.size() > maxOwnedValues
		|| projection.effectTimers.size() > maxOwnedValues
		|| projection.effectAccretionTimes.size() > maxOwnedValues
		|| !boundedString(projection.name, 127)
		|| !boundedString(projection.customDialogueId, 63)
		|| !boundedString(projection.killerName, 256)
		|| !boundedString(projection.obituary, 127)
		|| !projection.followerUidsCaptureValid
		|| projection.followerUidsCaptureTruncated
		|| projection.followerUids.size() > maxOwnedValues
		|| !projection.itemLastDegradeTicksCaptureValid
		|| projection.itemLastDegradeTicksCaptureTruncated
		|| projection.itemLastDegradeTicks.size() > maxOwnedValues
		|| !projection.ownedItemsCaptureValid
		|| projection.ownedItemsCaptureTruncated
		|| projection.inventoryItemCount != projection.inventory.size()
		|| projection.voidChestItemCount != projection.voidChestInventory.size()
		|| !ownedItemCountBounded
		|| !projection.lootbagsCaptureValid
		|| projection.lootbagsCaptureTruncated
		|| projection.lootbagCount != projection.lootbags.size()
		|| projection.lootbagItemCount != lootbagItemCount
		|| projection.lootbags.size() > maxOwnedValues
		|| !lootbagValuesBounded
		|| !projection.activeSpellsCaptureValid
		|| projection.activeSpellsCaptureTruncated
		|| projection.activeSpellCount != projection.activeSpells.size()
		|| projection.activeSpells.size() > 128
		|| !spellValuesBounded
		|| !boundedItems(projection.inventory)
		|| !boundedItems(projection.voidChestInventory)
		|| !boundedItems(projection.detachedEquipment)
		|| !std::isfinite(projection.rangedAccuracy)
		|| projection.attributes.size() > 256)
	{
		error = "owned Stat wire DTO requires a present, bounded entity-child capture with complete value coverage";
		return false;
	}
	for (const std::uint32_t followerUid : projection.followerUids)
	{
		if (followerUid == 0)
		{
			error = "owned Stat wire DTO contains an invalid follower UID";
			return false;
		}
	}
	for (const auto& attribute : projection.attributes)
	{
		if (!boundedString(attribute.first, 256)
			|| !boundedString(attribute.second, 256))
		{
			error = "owned Stat wire DTO contains an invalid attribute string";
			return false;
		}
	}
	for (const std::string& stableId : projection.editorItemStableIds)
	{
		if (!boundedString(stableId, 256))
		{
			error = "owned Stat wire DTO contains an invalid editor stable ID";
			return false;
		}
	}
	output.ownerEntityUid = ownerEntityUid;
	output.state = projection;
	// Audio observations describe process-local backend state and are not part of
	// the transferable DTO, even when present in the source projection.
	output.state.monsterSoundObservationAvailable = false;
	output.state.monsterSoundHandlePresent = false;
	output.state.monsterSoundPlaying = false;
	error.clear();
	return true;
}

bool ownedStatWireV1FromJson(const Json& value, OwnedStatWireV1& output,
	std::string& error)
{
	output = {};
	error.clear();
	constexpr std::size_t maxOwnedValues = 65536;
	const auto fail = [&output, &error](const char* message)
	{
		output = {};
		error = message;
		return false;
	};
	const auto exactKeys = [](const Json& object,
		const std::initializer_list<const char*> keys)
	{
		if (!object.is_object() || object.size() != keys.size())
		{
			return false;
		}
		for (const char* const key : keys)
		{
			if (!object.contains(key))
			{
				return false;
			}
		}
		return true;
	};
	const auto readScalar = [](const Json& source, auto& destination,
		const std::size_t stringLimit = 0) -> bool
	{
		using Value = typename std::decay<decltype(destination)>::type;
		if constexpr (std::is_same<Value, bool>::value)
		{
			if (!source.is_boolean())
			{
				return false;
			}
			destination = source.get<bool>();
			return true;
		}
		else if constexpr (std::is_same<Value, std::string>::value)
		{
			if (!source.is_string())
			{
				return false;
			}
			const std::string decoded = source.get<std::string>();
			if (decoded.size() > stringLimit
				|| decoded.find('\0') != std::string::npos)
			{
				return false;
			}
			destination = decoded;
			return true;
		}
		else if constexpr (std::is_integral<Value>::value
			&& std::is_signed<Value>::value)
		{
			if (!source.is_number_integer())
			{
				return false;
			}
			std::int64_t decoded = 0;
			if (source.is_number_unsigned())
			{
				const std::uint64_t unsignedValue = source.get<std::uint64_t>();
				if (unsignedValue > static_cast<std::uint64_t>(
					std::numeric_limits<Value>::max()))
				{
					return false;
				}
				decoded = static_cast<std::int64_t>(unsignedValue);
			}
			else
			{
				decoded = source.get<std::int64_t>();
			}
			if (decoded < static_cast<std::int64_t>(
				std::numeric_limits<Value>::min())
				|| decoded > static_cast<std::int64_t>(
					std::numeric_limits<Value>::max()))
			{
				return false;
			}
			destination = static_cast<Value>(decoded);
			return true;
		}
		else if constexpr (std::is_integral<Value>::value
			&& std::is_unsigned<Value>::value)
		{
			if (!source.is_number_integer())
			{
				return false;
			}
			std::uint64_t decoded = 0;
			if (source.is_number_unsigned())
			{
				decoded = source.get<std::uint64_t>();
			}
			else
			{
				const std::int64_t signedValue = source.get<std::int64_t>();
				if (signedValue < 0)
				{
					return false;
				}
				decoded = static_cast<std::uint64_t>(signedValue);
			}
			if (decoded > static_cast<std::uint64_t>(
				std::numeric_limits<Value>::max()))
			{
				return false;
			}
			destination = static_cast<Value>(decoded);
			return true;
		}
		else if constexpr (std::is_floating_point<Value>::value)
		{
			if (!source.is_number())
			{
				return false;
			}
			const double decoded = source.get<double>();
			if (!std::isfinite(decoded)
				|| decoded < -static_cast<double>(std::numeric_limits<Value>::max())
				|| decoded > static_cast<double>(std::numeric_limits<Value>::max()))
			{
				return false;
			}
			destination = static_cast<Value>(decoded);
			return true;
		}
		else
		{
			return false;
		}
	};
	const auto parseFixedI32 = [&readScalar](const Json& source,
		auto& destination)
	{
		if (!source.is_array() || source.size() != destination.size())
		{
			return false;
		}
		for (std::size_t index = 0; index < destination.size(); ++index)
		{
			if (!readScalar(source[index], destination[index]))
			{
				return false;
			}
		}
		return true;
	};
	const auto parseI32Vector = [&readScalar, maxOwnedValues](const Json& source,
		std::vector<std::int32_t>& destination)
	{
		if (!source.is_array() || source.size() > maxOwnedValues)
		{
			return false;
		}
		destination.clear();
		destination.reserve(source.size());
		for (const Json& entry : source)
		{
			std::int32_t decoded = 0;
			if (!readScalar(entry, decoded))
			{
				return false;
			}
			destination.push_back(decoded);
		}
		return true;
	};
	const auto parseU32Vector = [&readScalar, maxOwnedValues](const Json& source,
		std::vector<std::uint32_t>& destination)
	{
		if (!source.is_array() || source.size() > maxOwnedValues)
		{
			return false;
		}
		destination.clear();
		destination.reserve(source.size());
		for (const Json& entry : source)
		{
			std::uint32_t decoded = 0;
			if (!readScalar(entry, decoded))
			{
				return false;
			}
			destination.push_back(decoded);
		}
		return true;
	};
	const auto parseStringVector = [&readScalar, maxOwnedValues](const Json& source,
		std::vector<std::string>& destination)
	{
		if (!source.is_array() || source.size() > maxOwnedValues)
		{
			return false;
		}
		destination.clear();
		destination.reserve(source.size());
		for (const Json& entry : source)
		{
			std::string decoded;
			if (!readScalar(entry, decoded, 256))
			{
				return false;
			}
			destination.push_back(std::move(decoded));
		}
		return true;
	};
	const auto parseItem = [&exactKeys, &readScalar](const Json& source,
		InventoryState& item)
	{
		if (!exactKeys(source, {"stable_id", "type", "status", "beatitude",
			"count", "appearance", "uid", "x", "y", "identified",
			"owner_uid", "interact_npc_uid", "forced_pickup", "droppable",
			"sold_to_shop", "hidden_from_shop", "notify_icon",
			"spell_notify_icon", "trading_skill_requirement",
			"special_shop_consumable"}))
		{
			return false;
		}
		return readScalar(source["stable_id"], item.stableId, 256)
			&& readScalar(source["type"], item.type)
			&& readScalar(source["status"], item.status)
			&& readScalar(source["beatitude"], item.beatitude)
			&& readScalar(source["count"], item.count)
			&& readScalar(source["appearance"], item.appearance)
			&& readScalar(source["uid"], item.uid)
			&& readScalar(source["x"], item.x)
			&& readScalar(source["y"], item.y)
			&& readScalar(source["identified"], item.identified)
			&& readScalar(source["owner_uid"], item.ownerUid)
			&& readScalar(source["interact_npc_uid"], item.interactNpcUid)
			&& readScalar(source["forced_pickup"], item.forcedPickup)
			&& readScalar(source["droppable"], item.droppable)
			&& readScalar(source["sold_to_shop"], item.soldToShop)
			&& readScalar(source["hidden_from_shop"], item.hiddenFromShop)
			&& readScalar(source["notify_icon"], item.notifyIcon)
			&& readScalar(source["spell_notify_icon"], item.spellNotifyIcon)
			&& readScalar(source["trading_skill_requirement"],
				item.tradingSkillRequirement)
			&& readScalar(source["special_shop_consumable"],
				item.specialShopConsumable);
	};
	const auto parseItems = [&parseItem, maxOwnedValues](const Json& source,
		std::vector<InventoryState>& destination)
	{
		if (!source.is_array() || source.size() > maxOwnedValues)
		{
			return false;
		}
		destination.clear();
		destination.reserve(source.size());
		for (const Json& entry : source)
		{
			InventoryState item;
			if (!parseItem(entry, item))
			{
				return false;
			}
			destination.push_back(std::move(item));
		}
		return true;
	};
	std::size_t spellElementCount = 0;
	const auto parseElement = [&exactKeys, &readScalar, &spellElementCount,
		maxOwnedValues](
		const auto& self, const Json& source, SpellElementState& element,
		const std::size_t depth) -> bool
	{
		if (depth > 64 || ++spellElementCount > maxOwnedValues
			|| !exactKeys(source, {"damage", "damage_secondary",
				"duration_secondary", "damage_multiplier",
				"damage_secondary_multiplier", "channeled_mana_multiplier",
				"duration_multiplier", "duration_secondary_multiplier",
				"channeled_mana_duration", "duration", "internal_name",
				"element_id", "can_be_learned", "channeled_mana",
				"foci_spell", "elements"}))
		{
			return false;
		}
		if (!readScalar(source["damage"], element.damage)
			|| !readScalar(source["damage_secondary"], element.damageSecondary)
			|| !readScalar(source["duration_secondary"], element.durationSecondary)
			|| !readScalar(source["damage_multiplier"], element.damageMultiplier)
			|| !readScalar(source["damage_secondary_multiplier"],
				element.damageSecondaryMultiplier)
			|| !readScalar(source["channeled_mana_multiplier"],
				element.channeledManaMultiplier)
			|| !readScalar(source["duration_multiplier"], element.durationMultiplier)
			|| !readScalar(source["duration_secondary_multiplier"],
				element.durationSecondaryMultiplier)
			|| !readScalar(source["channeled_mana_duration"],
				element.channeledManaDuration)
			|| !readScalar(source["duration"], element.duration)
			|| !readScalar(source["internal_name"], element.internalName, 256)
			|| !readScalar(source["element_id"], element.elementId)
			|| !readScalar(source["can_be_learned"], element.canBeLearned)
			|| !readScalar(source["channeled_mana"], element.channeledMana)
			|| !readScalar(source["foci_spell"], element.fociSpell))
		{
			return false;
		}
		const Json& children = source["elements"];
		if (!children.is_array() || children.size() > maxOwnedValues)
		{
			return false;
		}
		element.elements.clear();
		element.elements.reserve(children.size());
		for (const Json& child : children)
		{
			SpellElementState decoded;
			if (!self(self, child, decoded, depth + 1))
			{
				return false;
			}
			element.elements.push_back(std::move(decoded));
		}
		return true;
	};
	const auto parseSpell = [&exactKeys, &readScalar, &parseElement,
		maxOwnedValues](
		const Json& source, ActiveSpellState& spell)
	{
		if (!exactKeys(source, {"id", "internal_name", "difficulty", "sustain",
			"magicstaff", "spellbook", "magic_grimoire",
			"magic_grimoire_potency", "magic_grimoire_mana_reduction",
			"hide_from_ui", "rangefinder", "caster_uid", "distance",
			"distance_multiplier", "skill_id", "cast_time",
			"cast_time_multiplier", "mana", "radius", "radius_multiplier",
			"drop_table", "life_time", "life_time_multiplier",
			"sustain_effect_dissipate", "channel_duration",
			"channel_effect_strength", "elements"}))
		{
			return false;
		}
		if (!readScalar(source["id"], spell.id)
			|| !readScalar(source["internal_name"], spell.internalName, 256)
			|| !readScalar(source["difficulty"], spell.difficulty)
			|| !readScalar(source["sustain"], spell.sustain)
			|| !readScalar(source["magicstaff"], spell.magicstaff)
			|| !readScalar(source["spellbook"], spell.spellbook)
			|| !readScalar(source["magic_grimoire"], spell.magicGrimoire)
			|| !readScalar(source["magic_grimoire_potency"],
				spell.magicGrimoirePotency)
			|| !readScalar(source["magic_grimoire_mana_reduction"],
				spell.magicGrimoireManaReduction)
			|| !readScalar(source["hide_from_ui"], spell.hideFromUi)
			|| !readScalar(source["rangefinder"], spell.rangefinder)
			|| !readScalar(source["caster_uid"], spell.casterUid)
			|| !readScalar(source["distance"], spell.distance)
			|| !readScalar(source["distance_multiplier"], spell.distanceMultiplier)
			|| !readScalar(source["skill_id"], spell.skillId)
			|| !readScalar(source["cast_time"], spell.castTime)
			|| !readScalar(source["cast_time_multiplier"], spell.castTimeMultiplier)
			|| !readScalar(source["mana"], spell.mana)
			|| !readScalar(source["radius"], spell.radius)
			|| !readScalar(source["radius_multiplier"], spell.radiusMultiplier)
			|| !readScalar(source["drop_table"], spell.dropTable)
			|| !readScalar(source["life_time"], spell.lifeTime)
			|| !readScalar(source["life_time_multiplier"], spell.lifeTimeMultiplier)
			|| !readScalar(source["sustain_effect_dissipate"],
				spell.sustainEffectDissipate)
			|| !readScalar(source["channel_duration"], spell.channelDuration)
			|| !readScalar(source["channel_effect_strength"],
				spell.channelEffectStrength))
		{
			return false;
		}
		const Json& elements = source["elements"];
		if (!elements.is_array() || elements.size() > maxOwnedValues)
		{
			return false;
		}
		spell.elements.clear();
		spell.elements.reserve(elements.size());
		for (const Json& entry : elements)
		{
			SpellElementState decoded;
			if (!parseElement(parseElement, entry, decoded, 0))
			{
				return false;
			}
			spell.elements.push_back(std::move(decoded));
		}
		return true;
	};
	try
	{
		if (!exactKeys(value, {"format", "version", "owner_entity_uid", "state"})
			|| !value["format"].is_string()
			|| value["format"].get<std::string>() != "barony-owned-stat-wire")
		{
			return fail("owned Stat wire envelope has invalid fields or format");
		}
		std::uint32_t version = 0;
		std::uint32_t ownerUid = 0;
		if (!readScalar(value["version"], version)
			|| version != OwnedStatWireV1::VERSION
			|| !readScalar(value["owner_entity_uid"], ownerUid))
		{
			return fail("owned Stat wire version or owner UID is invalid");
		}
		const Json& state = value["state"];
		if (!exactKeys(state, {"present", "complete", "capture_truncated",
			"editor_templates_truncated", "source", "type", "sex",
			"appearance", "name", "custom_dialogue_id", "hp", "max_hp",
			"old_hp", "mp", "max_mp", "primary_attributes", "experience",
			"level", "gold", "hunger", "random_attributes", "random_vitals",
			"random_level", "random_gold", "editor_items",
			"editor_item_stable_ids", "follower_uids",
			"follower_uids_capture_valid", "follower_uids_capture_truncated",
			"ranged_accuracy_last_target", "ranged_accuracy",
			"ranged_accuracy_last_tick", "item_last_degrade_ticks",
			"item_last_degrade_ticks_capture_valid",
			"item_last_degrade_ticks_capture_truncated", "inventory",
			"void_chest_inventory", "detached_equipment", "equipment_bindings",
			"inventory_item_count", "void_chest_item_count",
			"owned_items_capture_valid", "owned_items_capture_truncated",
			"lootbag_count", "lootbag_item_count", "lootbags_capture_valid",
			"lootbags_capture_truncated", "lootbags", "active_spell_count",
			"active_spells_capture_valid", "active_spells_capture_truncated",
			"active_spells", "misc_flags", "level_stat_bonuses",
			"level_stat_timers", "proficiencies", "effects", "effect_timers",
			"effect_accretion_times", "defending", "parrying", "leader_uid",
			"poison_killer_uid", "killer_uid", "killer_kind", "killer_monster",
			"killer_item", "killer_name", "obituary", "monster_idle_var",
			"attributes"}))
		{
			return fail("owned Stat wire state has missing or unknown fields");
		}
		NonPlayerStatProjection decoded;
		if (!readScalar(state["present"], decoded.present)
			|| !readScalar(state["complete"], decoded.complete)
			|| !readScalar(state["capture_truncated"], decoded.captureTruncated)
			|| !readScalar(state["editor_templates_truncated"],
				decoded.editorTemplatesTruncated)
			|| !readScalar(state["source"], decoded.source, 64)
			|| !readScalar(state["type"], decoded.type)
			|| !readScalar(state["sex"], decoded.sex)
			|| !readScalar(state["appearance"], decoded.appearance)
			|| !readScalar(state["name"], decoded.name, 127)
			|| !readScalar(state["custom_dialogue_id"], decoded.customDialogueId, 63)
			|| !readScalar(state["hp"], decoded.hp)
			|| !readScalar(state["max_hp"], decoded.maxHp)
			|| !readScalar(state["old_hp"], decoded.oldHp)
			|| !readScalar(state["mp"], decoded.mp)
			|| !readScalar(state["max_mp"], decoded.maxMp)
			|| !parseFixedI32(state["primary_attributes"], decoded.primaryAttributes)
			|| !readScalar(state["experience"], decoded.experience)
			|| !readScalar(state["level"], decoded.level)
			|| !readScalar(state["gold"], decoded.gold)
			|| !readScalar(state["hunger"], decoded.hunger)
			|| !parseFixedI32(state["random_attributes"], decoded.randomAttributes)
			|| !parseFixedI32(state["random_vitals"], decoded.randomVitals)
			|| !readScalar(state["random_level"], decoded.randomLevel)
			|| !readScalar(state["random_gold"], decoded.randomGold)
			|| !parseI32Vector(state["editor_items"], decoded.editorItems)
			|| !parseStringVector(state["editor_item_stable_ids"],
				decoded.editorItemStableIds)
			|| !parseU32Vector(state["follower_uids"], decoded.followerUids)
			|| !readScalar(state["follower_uids_capture_valid"],
				decoded.followerUidsCaptureValid)
			|| !readScalar(state["follower_uids_capture_truncated"],
				decoded.followerUidsCaptureTruncated)
			|| !readScalar(state["ranged_accuracy_last_target"],
				decoded.rangedAccuracyLastTarget)
			|| !readScalar(state["ranged_accuracy"], decoded.rangedAccuracy)
			|| !readScalar(state["ranged_accuracy_last_tick"],
				decoded.rangedAccuracyLastTick))
		{
			return fail("owned Stat wire contains an invalid scalar or bounded array");
		}
		const Json& degradeTicks = state["item_last_degrade_ticks"];
		if (!degradeTicks.is_array() || degradeTicks.size() > maxOwnedValues)
		{
			return fail("owned Stat wire degradation ticks exceed bounds");
		}
		decoded.itemLastDegradeTicks.clear();
		decoded.itemLastDegradeTicks.reserve(degradeTicks.size());
		for (const Json& entry : degradeTicks)
		{
			if (!entry.is_array() || entry.size() != 2)
			{
				return fail("owned Stat wire degradation tick pair is malformed");
			}
			std::int32_t key = 0;
			std::uint32_t tick = 0;
			if (!readScalar(entry[0], key) || !readScalar(entry[1], tick))
			{
				return fail("owned Stat wire degradation tick has invalid values");
			}
			decoded.itemLastDegradeTicks.emplace_back(key, tick);
		}
		if (!std::is_sorted(decoded.itemLastDegradeTicks.begin(),
			decoded.itemLastDegradeTicks.end())
			|| std::adjacent_find(decoded.itemLastDegradeTicks.begin(),
				decoded.itemLastDegradeTicks.end(),
				[](const auto& lhs, const auto& rhs)
				{
					return lhs.first == rhs.first;
				}) != decoded.itemLastDegradeTicks.end())
		{
			return fail("owned Stat wire degradation ticks are not canonical");
		}
		if (!readScalar(state["item_last_degrade_ticks_capture_valid"],
			decoded.itemLastDegradeTicksCaptureValid)
			|| !readScalar(state["item_last_degrade_ticks_capture_truncated"],
				decoded.itemLastDegradeTicksCaptureTruncated)
			|| !parseItems(state["inventory"], decoded.inventory)
			|| !parseItems(state["void_chest_inventory"], decoded.voidChestInventory)
			|| !parseItems(state["detached_equipment"], decoded.detachedEquipment))
		{
			return fail("owned Stat wire Item capture is invalid or exceeds bounds");
		}
		const Json& bindings = state["equipment_bindings"];
		if (!bindings.is_array() || bindings.size() != decoded.equipmentBindings.size())
		{
			return fail("owned Stat wire equipment bindings have invalid length");
		}
		for (std::size_t index = 0; index < bindings.size(); ++index)
		{
			const Json& binding = bindings[index];
			std::uint8_t container = 0;
			if (!exactKeys(binding, {"container", "ordinal"})
				|| !readScalar(binding["container"], container)
				|| container > static_cast<std::uint8_t>(
					NonPlayerItemContainer::DETACHED_EQUIPMENT)
				|| !readScalar(binding["ordinal"],
					decoded.equipmentBindings[index].ordinal))
			{
				return fail("owned Stat wire equipment binding is invalid");
			}
			decoded.equipmentBindings[index].container =
				static_cast<NonPlayerItemContainer>(container);
		}
		if (!readScalar(state["inventory_item_count"], decoded.inventoryItemCount)
			|| !readScalar(state["void_chest_item_count"], decoded.voidChestItemCount)
			|| !readScalar(state["owned_items_capture_valid"],
				decoded.ownedItemsCaptureValid)
			|| !readScalar(state["owned_items_capture_truncated"],
				decoded.ownedItemsCaptureTruncated)
			|| !readScalar(state["lootbag_count"], decoded.lootbagCount)
			|| !readScalar(state["lootbag_item_count"], decoded.lootbagItemCount)
			|| !readScalar(state["lootbags_capture_valid"],
				decoded.lootbagsCaptureValid)
			|| !readScalar(state["lootbags_capture_truncated"],
				decoded.lootbagsCaptureTruncated))
		{
			return fail("owned Stat wire Item counts or flags are invalid");
		}
		const Json& lootbags = state["lootbags"];
		if (!lootbags.is_array() || lootbags.size() > maxOwnedValues)
		{
			return fail("owned Stat wire lootbag array exceeds bounds");
		}
		decoded.lootbags.clear();
		decoded.lootbags.reserve(lootbags.size());
		for (const Json& source : lootbags)
		{
			LootbagState lootbag;
			if (!exactKeys(source, {"key", "spawn_x", "spawn_y",
				"spawned_on_ground", "looted", "items"})
				|| !readScalar(source["key"], lootbag.key)
				|| !readScalar(source["spawn_x"], lootbag.spawnX)
				|| !readScalar(source["spawn_y"], lootbag.spawnY)
				|| !readScalar(source["spawned_on_ground"], lootbag.spawnedOnGround)
				|| !readScalar(source["looted"], lootbag.looted)
				|| !parseItems(source["items"], lootbag.items))
			{
				return fail("owned Stat wire lootbag record is malformed");
			}
			decoded.lootbags.push_back(std::move(lootbag));
		}
		if (!std::is_sorted(decoded.lootbags.begin(), decoded.lootbags.end(),
			[](const LootbagState& lhs, const LootbagState& rhs)
			{
				return lhs.key < rhs.key;
			})
			|| std::adjacent_find(decoded.lootbags.begin(), decoded.lootbags.end(),
				[](const LootbagState& lhs, const LootbagState& rhs)
				{
					return lhs.key == rhs.key;
				}) != decoded.lootbags.end())
		{
			return fail("owned Stat wire lootbags are not canonical");
		}
		if (!readScalar(state["active_spell_count"], decoded.activeSpellCount)
			|| !readScalar(state["active_spells_capture_valid"],
				decoded.activeSpellsCaptureValid)
			|| !readScalar(state["active_spells_capture_truncated"],
				decoded.activeSpellsCaptureTruncated))
		{
			return fail("owned Stat wire Spell counts or flags are invalid");
		}
		const Json& spells = state["active_spells"];
		if (!spells.is_array() || spells.size() > 128)
		{
			return fail("owned Stat wire active Spell array exceeds bounds");
		}
		decoded.activeSpells.clear();
		decoded.activeSpells.reserve(spells.size());
		for (const Json& source : spells)
		{
			ActiveSpellState spell;
			if (!parseSpell(source, spell))
			{
				return fail("owned Stat wire active Spell graph is malformed");
			}
			decoded.activeSpells.push_back(std::move(spell));
		}
		if (!parseI32Vector(state["misc_flags"], decoded.miscFlags)
			|| !parseI32Vector(state["level_stat_bonuses"], decoded.levelStatBonuses)
			|| !parseI32Vector(state["level_stat_timers"], decoded.levelStatTimers)
			|| !parseI32Vector(state["proficiencies"], decoded.proficiencies))
		{
			return fail("owned Stat wire Stat arrays are malformed");
		}
		const Json& effects = state["effects"];
		if (!effects.is_array() || effects.size() > maxOwnedValues)
		{
			return fail("owned Stat wire effects exceed bounds");
		}
		decoded.effects.clear();
		decoded.effects.reserve(effects.size());
		for (const Json& effect : effects)
		{
			std::uint8_t decodedEffect = 0;
			if (!readScalar(effect, decodedEffect))
			{
				return fail("owned Stat wire effect value is invalid");
			}
			decoded.effects.push_back(decodedEffect);
		}
		if (!parseI32Vector(state["effect_timers"], decoded.effectTimers)
			|| !parseU32Vector(state["effect_accretion_times"],
				decoded.effectAccretionTimes)
			|| !readScalar(state["defending"], decoded.defending)
			|| !readScalar(state["parrying"], decoded.parrying)
			|| !readScalar(state["leader_uid"], decoded.leaderUid)
			|| !readScalar(state["poison_killer_uid"], decoded.poisonKillerUid)
			|| !readScalar(state["killer_uid"], decoded.killerUid)
			|| !readScalar(state["killer_kind"], decoded.killerKind)
			|| !readScalar(state["killer_monster"], decoded.killerMonster)
			|| !readScalar(state["killer_item"], decoded.killerItem)
			|| !readScalar(state["killer_name"], decoded.killerName, 256)
			|| !readScalar(state["obituary"], decoded.obituary, 127)
			|| !readScalar(state["monster_idle_var"], decoded.monsterIdleVar))
		{
			return fail("owned Stat wire trailing Stat values are malformed");
		}
		const Json& attributes = state["attributes"];
		if (!attributes.is_object() || attributes.size() > 256)
		{
			return fail("owned Stat wire attributes exceed bounds");
		}
		for (auto it = attributes.begin(); it != attributes.end(); ++it)
		{
			std::string attributeValue;
			if (it.key().size() > 256 || it.key().find('\0') != std::string::npos
				|| !readScalar(it.value(), attributeValue, 256))
			{
				return fail("owned Stat wire attribute is invalid");
			}
			decoded.attributes.emplace(it.key(), std::move(attributeValue));
		}
		OwnedStatWireV1 checked;
		if (!makeOwnedStatWireV1(ownerUid, decoded, checked, error))
		{
			output = {};
			return false;
		}
		output = std::move(checked);
		error.clear();
		return true;
	}
	catch (const std::exception&)
	{
		return fail("owned Stat wire JSON contains an invalid value");
	}
}

Json ownedStatWireV1ToJson(const OwnedStatWireV1& wire)
{
	OwnedStatWireV1 checked;
	std::string error;
	if (!makeOwnedStatWireV1(wire.ownerEntityUid, wire.state, checked, error))
	{
		return Json::object();
	}
	return Json{
		{"format", "barony-owned-stat-wire"},
		{"version", OwnedStatWireV1::VERSION},
		{"owner_entity_uid", checked.ownerEntityUid},
		// Named fields and ordered owned-value arrays are frozen by VERSION. This
		// wire representation must preserve native values and list order, unlike
		// the sorted/canonical diagnostic projection used by hashing.
		{"state", ownedStatWireStateToJson(checked.state)}
	};
}

const char* resultStatusName(const ResultStatus status)
{
	switch (status)
	{
	case ResultStatus::PASS: return "PASS";
	case ResultStatus::FAIL: return "FAIL";
	case ResultStatus::ERROR: return "ERROR";
	case ResultStatus::INCOMPATIBLE: return "INCOMPATIBLE";
	case ResultStatus::TIMEOUT: return "TIMEOUT";
	case ResultStatus::ABORTED: return "ABORTED";
	}
	return "ERROR";
}

const char* snapshotPhaseName(const SnapshotPhase phase)
{
	switch (phase)
	{
	case SnapshotPhase::POST_SIMULATION: return "post_simulation";
	case SnapshotPhase::CHECKPOINT_RESTORE: return "checkpoint_restore";
	case SnapshotPhase::CHECKPOINT_BOUNDARY: return "checkpoint_boundary";
	}
	return "unknown";
}

std::string hashToHex(const std::uint64_t hash)
{
	std::ostringstream output;
	output << "0x" << std::hex << std::setfill('0') << std::setw(16) << hash;
	return output.str();
}

Hashes hashSnapshot(const Snapshot& snapshot, std::uint32_t hashVersion)
{
	if (hashVersion < 1 || hashVersion > HASH_VERSION)
	{
		hashVersion = HASH_VERSION;
	}
	Hashes result;
	const std::size_t categoryCount = hashVersion == 1
		? CATEGORY_NAMES.size() - 1 : CATEGORY_NAMES.size();
	for (std::size_t index = 0; index < categoryCount; ++index)
	{
		const char* const name = CATEGORY_NAMES[index];
		result.categories[name] = hashCategory(snapshot, name, HashMode::Exact,
			hashVersion);
		result.diagnosticCategories[name] =
			hashCategory(snapshot, name, HashMode::Diagnostic, hashVersion);
	}
	CanonicalHasher exactRoot;
	CanonicalHasher diagnosticRoot;
	for (std::size_t index = 0; index < categoryCount; ++index)
	{
		const char* const name = CATEGORY_NAMES[index];
		exactRoot.string(name);
		exactRoot.unsignedInteger(result.categories[name]);
		diagnosticRoot.string(name);
		diagnosticRoot.unsignedInteger(result.diagnosticCategories[name]);
	}
	result.root = exactRoot.value();
	result.diagnosticRoot = diagnosticRoot.value();
	return result;
}

Json snapshotToJson(const Snapshot& snapshot, const Hashes* hashes,
	const bool includeRuntimeDiagnostics)
{
	Json document = {
		{"format", "barony-automatia-state-snapshot"},
		{"hash_version", HASH_VERSION},
		{"tick", snapshot.tick},
		{"map", snapshot.map},
		{"map_instance", snapshot.mapInstance},
		{"level", snapshot.level},
		{"map_seed", snapshot.mapSeed},
		{"player", {
			{"slot", snapshot.player.slot},
			{"position", {snapshot.player.x, snapshot.player.y, snapshot.player.z}},
			{"rotation", {snapshot.player.yaw, snapshot.player.pitch, snapshot.player.roll}},
			{"velocity", {snapshot.player.velocityX, snapshot.player.velocityY, snapshot.player.velocityZ}},
			{"hp", snapshot.player.hp}, {"mp", snapshot.player.mp},
			{"playable_floor", snapshot.player.playableFloor},
			{"authored_map_layer", snapshot.player.authoredMapLayer},
			{"selected_hotbar", snapshot.player.selectedHotbar}
		}},
		{"entity_count", snapshot.entities.size()},
		{"rng_stream_count", snapshot.rng.size()},
		{"gameplay_timers", snapshot.gameplayTimers}
	};
	Json entityIds = Json::array();
	for (const EntityState& entity : snapshot.entities)
	{
		entityIds.push_back({
			{"identity", entityKey(entity)},
			{"kind", entity.kind},
			{"playable_floor", entity.playableFloor},
			{"authored_map_layer", entity.authoredMapLayer}
		});
	}
	document["entities"] = std::move(entityIds);
	if (includeRuntimeDiagnostics && !snapshot.playerSlots.empty())
	{
		Json runtimePlayerHashes = {
			{"primary", hashToHex(hashOneRuntimePlayerProjection(
				snapshot.player, HashMode::Exact))},
			{"active_slots", Json::array()}
		};
		for (const PlayerState& player : snapshot.playerSlots)
		{
			std::vector<std::pair<std::string, std::uint64_t>> checkpoints;
			const std::uint64_t slotHash = hashOneRuntimePlayerProjection(
				player, HashMode::Exact, &checkpoints);
			Json componentHashes = Json::object();
			for (const auto& checkpoint : checkpoints)
			{
				componentHashes[checkpoint.first] = hashToHex(checkpoint.second);
			}
			runtimePlayerHashes["active_slots"].push_back({
				{"slot", player.slot},
				{"hash", hashToHex(slotHash)},
				{"cumulative_component_hashes", std::move(componentHashes)}
			});
		}
		document["player_runtime_hashes"] = std::move(runtimePlayerHashes);
	}
	if (hashes)
	{
		document["hashes"] = {
			{"root", hashToHex(hashes->root)},
			{"diagnostic_root", hashToHex(hashes->diagnosticRoot)},
			{"categories", Json::object()},
			{"diagnostic_categories", Json::object()}
		};
		for (const auto& category : hashes->categories)
		{
			document["hashes"]["categories"][category.first] =
				hashToHex(category.second);
		}
		for (const auto& category : hashes->diagnosticCategories)
		{
			document["hashes"]["diagnostic_categories"][category.first] =
				hashToHex(category.second);
		}
	}
	return document;
}

Json canonicalDiagnosticsToJson(const Snapshot& snapshot, const SnapshotPhase phase)
{
	return buildCanonicalDiagnostics(snapshot, phase);
}

bool parseAssertion(const std::string& expression, Assertion& assertion,
	std::string& error)
{
	std::string value = trim(expression);
	const std::size_t separator = value.find_first_of("=:");
	if (separator == std::string::npos)
	{
		const std::size_t space = value.find_first_of(" \t");
		if (space == std::string::npos)
		{
			error = "assertion must use KIND=VALUE or KIND VALUE";
			return false;
		}
		assertion.kind = value.substr(0, space);
		assertion.value = trim(value.substr(space + 1));
	}
	else
	{
		assertion.kind = value.substr(0, separator);
		assertion.value = trim(value.substr(separator + 1));
	}
	std::transform(assertion.kind.begin(), assertion.kind.end(), assertion.kind.begin(),
		[](const unsigned char character) { return static_cast<char>(std::toupper(character)); });
	if (assertion.value.empty())
	{
		error = "assertion value is empty";
		return false;
	}
	if (assertion.kind != "MAP" && assertion.kind != "PLAYER_FLOOR"
		&& assertion.kind != "HP" && assertion.kind != "MP"
		&& assertion.kind != "ENTITY_EXISTS" && assertion.kind != "ROOT_HASH"
		&& assertion.kind != "POSITION")
	{
		error = "unsupported assertion kind: " + assertion.kind;
		return false;
	}
	error.clear();
	return true;
}

Controller& controller()
{
	static Controller instance;
	return instance;
}

bool Controller::begin(const RunConfig& requested, std::string& error)
{
	if (active)
	{
		error = "an Automatia evidence run is already active";
		return false;
	}
	config = requested;
	if (config.outputRoot.empty())
	{
		error = "evidence output root is empty";
		return false;
	}
	if (config.runId.empty())
	{
		config.runId = timestampRunId();
	}
	directory = (std::filesystem::path(config.outputRoot) / config.runId).string();
	std::error_code ec;
	std::filesystem::create_directories(
		std::filesystem::path(directory) / "state", ec);
	std::filesystem::create_directories(
		std::filesystem::path(directory) / "screenshots", ec);
	std::filesystem::create_directories(
		std::filesystem::path(directory) / "logs", ec);
	if (ec)
	{
		error = "could not create evidence directory: " + ec.message();
		return false;
	}
	timelinePath = (std::filesystem::path(directory) / "timeline.jsonl").string();
	logPath = (std::filesystem::path(directory) / "logs" / "automation.jsonl").string();
	active = true;
	resultWritten = false;
	currentStatus = ResultStatus::PASS;
	message.clear();
	startTick = 0;
	endTick = 0;
	hasStartTick = false;
	firstDivergenceTick = 0;
	firstDivergencePhase.clear();
	firstDivergenceSampleOrdinal = 0;
	hasDivergence = false;
	replayDispatchedEvents = 0;
	replayConsumedEvents = 0;
	lastReplayInputTick = 0;
	hasReplayInputTick = false;
	failureCategories.clear();
	assertionFailures.clear();
	reference.clear();
	tickSampleOrdinals.clear();
	assertions.clear();
	lastSnapshot = Snapshot{};
	lastHashes = Hashes{};
	hasLastSnapshot = false;
	lastUiState = Json::object();
	hasUiState = false;
	screenshotQueue.clear();
	writeMetadata(config);
	recordEvent("run_started", Json{{"created_at", utcTimestamp()}});
	error.clear();
	return true;
}

bool Controller::loadReferenceTimeline(const std::string& path, std::string& error)
{
	std::ifstream input(path, std::ios::binary);
	if (!input)
	{
		error = "reference timeline could not be opened: " + path;
		return false;
	}
	std::string line;
	std::size_t lineNumber = 0;
	std::vector<Json> documents;
	std::vector<std::size_t> documentLineNumbers;
	try
	{
		while (std::getline(input, line))
		{
			++lineNumber;
			if (line.empty())
			{
				continue;
			}
			documents.push_back(Json::parse(line));
			documentLineNumbers.push_back(lineNumber);
		}
		for (std::size_t index = 0; index < documents.size(); ++index)
		{
			lineNumber = documentLineNumbers[index];
			const Json& document = documents[index];
			if (document.value("record_type", std::string{}) != "state")
			{
				continue;
			}
			const std::uint64_t tick = document.at("tick").get<std::uint64_t>();
			std::string phase = document.value(
				"sample_phase", std::string("post_simulation"));
			// Older restore code wrote its forced state snapshot immediately
			// before the checkpoint_restored event. Recover that phase when the
			// marker is present, instead of treating every legacy sample as a
			// post-simulation state.
			if (!document.contains("sample_phase") && index + 1 < documents.size())
			{
				const Json& next = documents[index + 1];
				if (next.value("record_type", std::string{}) == "event"
					&& next.value("event", std::string{}) == "checkpoint_restored"
					&& next.contains("tick")
					&& next["tick"].get<std::uint64_t>() == tick)
				{
					phase = "checkpoint_restore";
				}
			}
			ReferenceState state;
			state.root = document.at("root_hash").get<std::uint64_t>();
			if (document.contains("categories") && document["categories"].is_object())
			{
				for (const auto& category : document["categories"].items())
				{
					state.categories[category.key()] = category.value().get<std::uint64_t>();
				}
			}
			if (document.contains("diagnostic_categories")
				&& document["diagnostic_categories"].is_object())
			{
				for (const auto& category : document["diagnostic_categories"].items())
				{
					state.diagnosticCategories[category.key()] =
						category.value().get<std::uint64_t>();
				}
			}
			const auto key = std::make_pair(tick, phase);
			const auto existing = reference.find(key);
			if (existing != reference.end())
			{
				error = "reference timeline has duplicate tick/phase samples";
				return false;
			}
			reference.emplace(key, std::move(state));
		}
	}
	catch (const std::exception& exception)
	{
		error = "malformed reference timeline line " + std::to_string(lineNumber)
			+ ": " + exception.what();
		return false;
	}
	error.clear();
	return true;
}

void Controller::addAssertion(const Assertion& assertion)
{
	if (active)
	{
		assertions.push_back(assertion);
	}
}

void Controller::writeJsonLine(const std::string& serializedDocument)
{
	AutomatiaPerformance::ScopedMeasurement measurement(
		AutomatiaPerformance::Metric::TIMELINE_WRITE);
	std::ofstream output(timelinePath, std::ios::app);
	if (output)
	{
		output << serializedDocument << '\n';
	}
}

void Controller::recordEvent(const std::string& event, const Json& fields)
{
	AutomatiaPerformance::ScopedMeasurement eventMeasurement(
		AutomatiaPerformance::Metric::EVENT_APPEND);
	if (!active && !resultWritten)
	{
		return;
	}
	Json document = fields;
	if (event == "mcp_action_stream_event_dispatched")
	{
		++replayDispatchedEvents;
		if (fields.contains("tick") && fields["tick"].is_number_unsigned())
		{
			lastReplayInputTick = fields["tick"].get<std::uint64_t>();
			hasReplayInputTick = true;
		}
	}
	else if (event == "mcp_action_stream_event_consumed")
	{
		++replayConsumedEvents;
		if (fields.contains("tick") && fields["tick"].is_number_unsigned())
		{
			lastReplayInputTick = fields["tick"].get<std::uint64_t>();
			hasReplayInputTick = true;
		}
	}
	document["record_type"] = "event";
	document["event"] = event;
	document["created_at"] = utcTimestamp();
	std::string serializedDocument;
	{
		AutomatiaPerformance::ScopedMeasurement serializationMeasurement(
			AutomatiaPerformance::Metric::JSON_SERIALIZE);
		serializedDocument = document.dump();
	}
	writeJsonLine(serializedDocument);
	AutomatiaPerformance::ScopedMeasurement logMeasurement(
		AutomatiaPerformance::Metric::LOG_WRITE);
	std::ofstream log(logPath, std::ios::app);
	if (log)
	{
		log << serializedDocument << '\n';
	}
}

void Controller::writeState(const Snapshot& snapshot, const Hashes& hashes,
	const SnapshotPhase phase, const std::uint32_t sampleOrdinal)
{
	std::ostringstream filename;
	filename << "tick_" << std::setw(12) << std::setfill('0') << snapshot.tick;
	if (sampleOrdinal > 1)
	{
		filename << "_sample_" << std::setw(2) << std::setfill('0') << sampleOrdinal;
	}
	filename << ".json";
	std::string serializedState;
	{
		AutomatiaPerformance::ScopedMeasurement serializationMeasurement(
			AutomatiaPerformance::Metric::JSON_SERIALIZE);
		Json state = snapshotToJson(snapshot, &hashes);
		state["sample_phase"] = snapshotPhaseName(phase);
		state["sample_ordinal"] = sampleOrdinal;
		state["canonical_diagnostics"] = canonicalDiagnosticsToJson(snapshot, phase);
		serializedState = state.dump(2);
	}
	{
		AutomatiaPerformance::ScopedMeasurement writeMeasurement(
			AutomatiaPerformance::Metric::STATE_WRITE);
		std::ofstream output(std::filesystem::path(directory) / "state" / filename.str(),
			std::ios::trunc);
		if (output)
		{
			output << serializedState << '\n';
		}
	}
}

void Controller::addFailureCategory(const std::string& category)
{
	if (std::find(failureCategories.begin(), failureCategories.end(), category)
		== failureCategories.end())
	{
		failureCategories.push_back(category);
		std::sort(failureCategories.begin(), failureCategories.end());
	}
}

void Controller::compareReference(const Snapshot& snapshot, const Hashes& hashes,
	const SnapshotPhase phase, const std::uint32_t sampleOrdinal)
{
	const std::string phaseName = snapshotPhaseName(phase);
	const auto referenceState = reference.find(std::make_pair(snapshot.tick, phaseName));
	if (referenceState == reference.end())
	{
		if (!reference.empty())
		{
			currentStatus = ResultStatus::FAIL;
			addFailureCategory("REFERENCE_COVERAGE");
			recordEvent("reference_sample_missing", Json{
				{"tick", snapshot.tick}, {"sample_phase", phaseName},
				{"sample_ordinal", sampleOrdinal},
				{"reason", "no exact reference tick/phase sample"}});
		}
		return;
	}
	if (referenceState->second.root == hashes.root)
	{
		return;
	}
	if (!hasDivergence)
	{
		hasDivergence = true;
		firstDivergenceTick = snapshot.tick;
		firstDivergencePhase = phaseName;
		firstDivergenceSampleOrdinal = sampleOrdinal;
		requestScreenshot("divergence", snapshot.tick);
		Json mismatches = Json::object();
		for (const auto& category : hashes.categories)
		{
			const auto expected = referenceState->second.categories.find(category.first);
			if (expected == referenceState->second.categories.end()
				|| expected->second != category.second)
			{
				mismatches[category.first] = {
					{"expected_hash", expected == referenceState->second.categories.end()
						? Json(nullptr) : Json(expected->second)},
					{"actual_hash", category.second}
				};
			}
		}
		recordEvent("first_divergence", Json{
			{"tick", snapshot.tick}, {"sample_phase", phaseName},
			{"sample_ordinal", sampleOrdinal},
			{"expected_root_hash", referenceState->second.root},
			{"actual_root_hash", hashes.root}, {"mismatched_categories", mismatches},
			{"replay_dispatched_events", replayDispatchedEvents},
			{"replay_consumed_events", replayConsumedEvents},
			{"last_replay_input_tick", hasReplayInputTick
				? Json(lastReplayInputTick) : Json(nullptr)},
			{"divergence_before_replay_input", replayDispatchedEvents == 0}
		});
	}
	for (const auto& category : hashes.categories)
	{
		const auto expected = referenceState->second.categories.find(category.first);
		if (expected == referenceState->second.categories.end()
			|| expected->second != category.second)
		{
			addFailureCategory(category.first);
		}
	}
	currentStatus = ResultStatus::FAIL;
}

void Controller::recordSnapshot(const Snapshot& snapshot, const bool force,
	const SnapshotPhase phase)
{
	if (!active || (!force && config.sampleInterval > 1
		&& snapshot.tick % config.sampleInterval != 0))
	{
		return;
	}
	if (!hasStartTick)
	{
		startTick = snapshot.tick;
		hasStartTick = true;
	}
	endTick = snapshot.tick;
	const std::uint32_t sampleOrdinal = ++tickSampleOrdinals[snapshot.tick];
	Hashes hashes;
	{
		AutomatiaPerformance::ScopedMeasurement hashMeasurement(
			AutomatiaPerformance::Metric::SNAPSHOT_HASH);
		hashes = hashSnapshot(snapshot);
	}
	Json line = {
		{"record_type", "state"},
		{"hash_version", HASH_VERSION},
		{"tick", snapshot.tick},
		{"sample_phase", snapshotPhaseName(phase)},
		{"sample_ordinal", sampleOrdinal},
		{"root_hash", hashes.root},
		{"diagnostic_root_hash", hashes.diagnosticRoot},
		{"categories", Json::object()},
		{"diagnostic_categories", Json::object()}
	};
	for (const auto& category : hashes.categories)
	{
		line["categories"][category.first] = category.second;
	}
	for (const auto& category : hashes.diagnosticCategories)
	{
		line["diagnostic_categories"][category.first] = category.second;
	}
	std::string serializedLine;
	{
		AutomatiaPerformance::ScopedMeasurement serializationMeasurement(
			AutomatiaPerformance::Metric::JSON_SERIALIZE);
		serializedLine = line.dump();
	}
	writeJsonLine(serializedLine);
	writeState(snapshot, hashes, phase, sampleOrdinal);
	compareReference(snapshot, hashes, phase, sampleOrdinal);
	lastSnapshot = snapshot;
	lastHashes = hashes;
	hasLastSnapshot = true;
}

void Controller::recordUiState(const Json& state, const std::uint64_t tick)
{
	if (!active)
	{
		return;
	}
	lastUiState = state;
	hasUiState = true;
	recordEvent("ui_state", Json{
		{"tick", tick},
		{"ui_state", state}
	});
}

void Controller::recordVrState(const Json& state, const std::uint64_t tick)
{
	if (!active)
	{
		return;
	}
	lastVrState = state;
	hasVrState = true;
	recordEvent("vr_tracking", Json{
		{"tick", tick},
		{"vr_state", state}
	});
}

void Controller::requestScreenshot(const std::string& reason, const std::uint64_t tick)
{
	if (active && config.screenshots)
	{
		screenshotQueue.emplace_back(safeComponent(reason), tick);
	}
}

bool Controller::consumeScreenshot(std::string& path, std::string& reason)
{
	if (screenshotQueue.empty())
	{
		return false;
	}
	const auto request = screenshotQueue.front();
	screenshotQueue.pop_front();
	std::ostringstream filename;
	filename << "tick_" << std::setw(12) << std::setfill('0') << request.second
		<< '_' << request.first << ".png";
	path = (std::filesystem::path(directory) / "screenshots" / filename.str()).string();
	reason = request.first;
	return true;
}

void Controller::recordScreenshot(const std::string& path, const std::string& reason,
	const std::uint64_t tick, const bool captured)
{
	Json event = {
		{"tick", tick}, {"reason", reason}, {"path", path},
		{"captured", captured},
		{"resolution", {config.resolutionWidth, config.resolutionHeight}},
		{"game_mode", config.gameMode},
		{"vr_provider", config.vrProvider},
		{"vr_replay_version", config.vrReplayVersion},
		{"vr_tracking_space", config.vrTrackingSpace}
	};
	if (hasLastSnapshot)
	{
		event["map"] = lastSnapshot.map;
		event["playable_floor"] = lastSnapshot.player.playableFloor;
		event["authored_map_layer"] = lastSnapshot.player.authoredMapLayer;
	}
	if (hasUiState)
	{
		event["ui_state"] = lastUiState;
	}
	if (hasVrState)
	{
		event["vr_state"] = lastVrState;
	}
	recordEvent("screenshot", event);
}

bool Controller::evaluateAssertions(const Snapshot& snapshot, const Hashes& hashes)
{
	bool allPassed = true;
	for (const Assertion& assertion : assertions)
	{
		bool passed = false;
		try
		{
			if (assertion.kind == "MAP")
			{
				passed = snapshot.map == assertion.value;
			}
			else if (assertion.kind == "PLAYER_FLOOR")
			{
				passed = snapshot.player.playableFloor == std::stoi(assertion.value);
			}
			else if (assertion.kind == "HP")
			{
				passed = snapshot.player.hp == std::stoi(assertion.value);
			}
			else if (assertion.kind == "MP")
			{
				passed = snapshot.player.mp == std::stoi(assertion.value);
			}
			else if (assertion.kind == "ROOT_HASH")
			{
				std::string expected = assertion.value;
				if (expected.rfind("0x", 0) == 0 || expected.rfind("0X", 0) == 0)
				{
					expected = expected.substr(2);
				}
				passed = hashToHex(hashes.root).substr(2) == expected;
			}
			else if (assertion.kind == "ENTITY_EXISTS")
			{
				passed = std::any_of(snapshot.entities.begin(), snapshot.entities.end(),
					[&](const EntityState& entity) {
						return entityKey(entity) == assertion.value
							|| std::to_string(entity.uid) == assertion.value;
					});
			}
			else if (assertion.kind == "POSITION")
			{
				std::string values = assertion.value;
				std::replace(values.begin(), values.end(), ',', ' ');
				std::istringstream input(values);
				double x = 0.0, y = 0.0, z = 0.0, tolerance = 0.0;
				input >> x >> y >> z >> tolerance;
				passed = input && std::abs(snapshot.player.x - x) <= tolerance
					&& std::abs(snapshot.player.y - y) <= tolerance
					&& std::abs(snapshot.player.z - z) <= tolerance;
			}
		}
		catch (const std::exception&)
		{
			passed = false;
		}
		if (!passed)
		{
			allPassed = false;
			const std::string failure = assertion.kind + "=" + assertion.value;
			assertionFailures.push_back(failure);
			addFailureCategory(assertion.kind == "PLAYER_FLOOR" ? "PLAYABLE_Z" : "ASSERTION");
		}
	}
	return allPassed;
}

void Controller::fail(const ResultStatus status, const std::string& category,
	const std::string& failureMessage)
{
	if (!active)
	{
		return;
	}
	currentStatus = status;
	addFailureCategory(category);
	message = failureMessage;
	recordEvent("failure", Json{{"category", category}, {"message", failureMessage}});
}

void Controller::writeMetadata(const RunConfig& value)
{
	const Json metadata = {
		{"metadata_version", RESULT_VERSION},
		{"run_id", value.runId},
		{"test", value.testName},
		{"build", value.build},
		{"platform", value.platform},
		{"automation_version", RESULT_VERSION},
		{"replay_version", value.replayVersion},
		{"capsule_version", value.capsuleVersion},
		{"vr_provider", value.vrProvider},
		{"vr_replay_version", value.vrReplayVersion},
		{"vr_tracking_space", value.vrTrackingSpace},
		{"map", value.map},
		{"resolution", {value.resolutionWidth, value.resolutionHeight}},
		{"game_mode", value.gameMode},
		{"sample_interval", value.sampleInterval},
		{"screenshots", value.screenshots},
		{"started_at", utcTimestamp()}
	};
	std::ofstream output(std::filesystem::path(directory) / "metadata.json",
		std::ios::trunc);
	if (output)
	{
		output << metadata.dump(2) << '\n';
	}
}

void Controller::writeResult()
{
	if (resultWritten)
	{
		return;
	}
	Json result = {
		{"result_version", RESULT_VERSION},
		{"run_id", config.runId},
		{"test", config.testName},
		{"status", resultStatusName(currentStatus)},
		{"start_tick", startTick},
		{"end_tick", endTick},
		{"failure_categories", failureCategories},
		{"first_known_divergence_tick", hasDivergence ? Json(firstDivergenceTick) : Json(nullptr)},
		{"first_known_divergence_phase", hasDivergence ? Json(firstDivergencePhase) : Json(nullptr)},
		{"first_known_divergence_sample_ordinal", hasDivergence
			? Json(firstDivergenceSampleOrdinal) : Json(nullptr)},
		{"message", message},
		{"assertion_failures", assertionFailures}
	};
	std::ofstream output(std::filesystem::path(directory) / "result.json",
		std::ios::trunc);
	if (output)
	{
		output << result.dump(2) << '\n';
		resultWritten = true;
	}
}

void Controller::complete(const ResultStatus requestedStatus, const std::string& completionMessage)
{
	if (!active || resultWritten)
	{
		return;
	}
	if (hasLastSnapshot && !evaluateAssertions(lastSnapshot, lastHashes))
	{
		currentStatus = ResultStatus::FAIL;
	}
	if (currentStatus == ResultStatus::PASS && requestedStatus != ResultStatus::PASS)
	{
		currentStatus = requestedStatus;
	}
	if (!completionMessage.empty())
	{
		message = completionMessage;
	}
	recordEvent("run_completed", Json{
		{"status", resultStatusName(currentStatus)}, {"end_tick", endTick}
	});
	writeResult();
	active = false;
}

bool Controller::enabled() const { return active || resultWritten; }
bool Controller::screenshotsEnabled() const { return active && config.screenshots; }
bool Controller::completed() const { return resultWritten; }
const std::string& Controller::runDirectory() const { return directory; }
ResultStatus Controller::status() const { return currentStatus; }

} // namespace AutomatiaEvidence
