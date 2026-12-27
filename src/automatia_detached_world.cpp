#include "automatia_detached_world.hpp"

#include "automatia_runtime_graph.hpp"
#include "entity.hpp"
#include "game.hpp"
#include "items.hpp"
#include "light.hpp"
#include "player.hpp"
#include "stat.hpp"
#include "main.hpp"
#include "magic/magic.hpp"
#include "prng.hpp"
#include "world_state_storage.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace AutomatiaDetachedWorld
{
namespace
{
constexpr std::uint32_t MAX_CANDIDATE_DIMENSION = 128;
constexpr std::size_t MAX_CANDIDATE_TILE_VALUES =
    static_cast<std::size_t>(MAX_CANDIDATE_DIMENSION)
    * MAX_CANDIDATE_DIMENSION * MAPLAYERS;
constexpr std::size_t MAX_CANDIDATE_ACTIVE_SPELLS = 128;
constexpr std::size_t MAX_CANDIDATE_SPELL_ELEMENTS = 4096;
constexpr std::size_t MAX_CANDIDATE_SPELL_DEPTH = 32;

void freeCandidateItem(void* raw)
{
    if (raw)
    {
        static_cast<Item*>(raw)->~Item();
        std::free(raw);
    }
}

void noOpCandidateEntityCleanup(void*) {}

AutomatiaEvidence::InventoryState candidateItemState(const Item& item)
{
    AutomatiaEvidence::InventoryState result;
    result.uid = item.uid;
    result.type = static_cast<std::int32_t>(item.type);
    result.status = static_cast<std::int32_t>(item.status);
    result.beatitude = item.beatitude;
    result.count = item.count;
    result.appearance = item.appearance;
    result.x = item.x;
    result.y = item.y;
    result.identified = item.identified;
    result.ownerUid = item.ownerUid;
    result.interactNpcUid = item.interactNPCUid;
    result.forcedPickup = item.forcedPickupByPlayer;
    result.droppable = item.isDroppable;
    result.soldToShop = item.playerSoldItemToShop;
    result.hiddenFromShop = item.itemHiddenFromShop;
    result.notifyIcon = item.notifyIcon;
    result.spellNotifyIcon = item.spellNotifyIcon;
    result.tradingSkillRequirement = item.itemRequireTradingSkillInShop;
    result.specialShopConsumable = item.itemSpecialShopConsumable;
    return result;
}

bool candidateItemMetadataMatches(const Item& actual,
    const AutomatiaEvidence::InventoryState& projected)
{
    return actual.ownerUid == projected.ownerUid
        && actual.interactNPCUid == projected.interactNpcUid
        && actual.forcedPickupByPlayer == projected.forcedPickup
        && actual.isDroppable == projected.droppable
        && actual.playerSoldItemToShop == projected.soldToShop
        && actual.itemHiddenFromShop == projected.hiddenFromShop
        && actual.notifyIcon == projected.notifyIcon
        && actual.spellNotifyIcon == projected.spellNotifyIcon
        && actual.itemRequireTradingSkillInShop == projected.tradingSkillRequirement
        && actual.itemSpecialShopConsumable == projected.specialShopConsumable;
}

bool candidateItemProjectionsMatch(
    const AutomatiaEvidence::InventoryState& lhs,
    const AutomatiaEvidence::InventoryState& rhs)
{
    return lhs.stableId == rhs.stableId && lhs.uid == rhs.uid
        && lhs.type == rhs.type && lhs.status == rhs.status
        && lhs.beatitude == rhs.beatitude && lhs.count == rhs.count
        && lhs.appearance == rhs.appearance && lhs.x == rhs.x && lhs.y == rhs.y
        && lhs.identified == rhs.identified && lhs.ownerUid == rhs.ownerUid
        && lhs.interactNpcUid == rhs.interactNpcUid
        && lhs.forcedPickup == rhs.forcedPickup && lhs.droppable == rhs.droppable
        && lhs.soldToShop == rhs.soldToShop
        && lhs.hiddenFromShop == rhs.hiddenFromShop
        && lhs.notifyIcon == rhs.notifyIcon
        && lhs.spellNotifyIcon == rhs.spellNotifyIcon
        && lhs.tradingSkillRequirement == rhs.tradingSkillRequirement
        && lhs.specialShopConsumable == rhs.specialShopConsumable;
}

Item candidateItemValue(const AutomatiaEvidence::InventoryState& projected)
{
	Item item{};
	item.uid = projected.uid;
	item.type = static_cast<ItemType>(projected.type);
	item.status = static_cast<Status>(projected.status);
	item.beatitude = static_cast<Sint16>(projected.beatitude);
	item.count = static_cast<Sint16>(projected.count);
	item.appearance = projected.appearance;
	item.identified = projected.identified;
	item.x = projected.x;
	item.y = projected.y;
	item.ownerUid = projected.ownerUid;
	item.interactNPCUid = projected.interactNpcUid;
	item.forcedPickupByPlayer = projected.forcedPickup;
	item.isDroppable = projected.droppable;
	item.playerSoldItemToShop = projected.soldToShop;
	item.itemHiddenFromShop = projected.hiddenFromShop;
	item.notifyIcon = projected.notifyIcon;
	item.spellNotifyIcon = projected.spellNotifyIcon;
	item.itemRequireTradingSkillInShop = projected.tradingSkillRequirement;
	item.itemSpecialShopConsumable = projected.specialShopConsumable;
	return item;
}

bool captureSpellElement(const spellElement_t& source, const node_t& ownerNode,
	AutomatiaEvidence::SpellElementState& result, const std::size_t depth,
	std::size_t& totalElements, std::unordered_set<const node_t*>& seenNodes,
	std::unordered_set<const spellElement_t*>& seenElements, std::string& error)
{
	if (depth >= MAX_CANDIDATE_SPELL_DEPTH
		|| ++totalElements > MAX_CANDIDATE_SPELL_ELEMENTS
		|| source.node != &ownerNode || ownerNode.element != &source
		|| ownerNode.deconstructor != &spellElementDeconstructor
		|| ownerNode.size != sizeof(spellElement_t)
		|| !seenNodes.insert(&ownerNode).second
		|| !seenElements.insert(&source).second)
	{
		error = "active Spell Element ownership is cyclic, aliased, or exceeds native bounds";
		return false;
	}
	const void* const nameEnd = std::memchr(source.element_internal_name, '\0',
		sizeof(source.element_internal_name));
	if (!nameEnd)
	{
		error = "active Spell Element internal name is not terminated";
		return false;
	}
	auto& resultRef = result;
	spellElement_t& readable = const_cast<spellElement_t&>(source);
	resultRef.damage = readable.getDamage();
	resultRef.damageSecondary = readable.getDamageSecondary();
	resultRef.durationSecondary = readable.getDurationSecondary();
	resultRef.damageMultiplier = readable.getDamageMult();
	resultRef.damageSecondaryMultiplier = readable.getDamageSecondaryMult();
	resultRef.channeledManaMultiplier = readable.getChanneledManaMult();
	resultRef.durationMultiplier = readable.getDurationMult();
	resultRef.durationSecondaryMultiplier = readable.getDurationSecondaryMult();
	resultRef.channeledManaDuration = readable.getChanneledManaDuration();
	resultRef.duration = source.duration;
	resultRef.internalName.assign(source.element_internal_name,
		static_cast<const char*>(nameEnd) - source.element_internal_name);
	resultRef.elementId = source.elementID;
	resultRef.canBeLearned = source.can_be_learned;
	resultRef.channeledMana = source.channeledMana;
	resultRef.fociSpell = source.fociSpell;
	if (source.elements.size > MAX_CANDIDATE_SPELL_ELEMENTS)
	{
		error = "active Spell Element child list exceeds native bounds";
		return false;
	}
	resultRef.elements.clear();
	resultRef.elements.reserve(source.elements.size);
	const node_t* previous = nullptr;
	std::size_t listCount = 0;
	for (const node_t* node = source.elements.first; node; node = node->next)
	{
		if (node->prev != previous || node->list != &source.elements || !node->element)
		{
			error = "active Spell Element child list has inconsistent links or ownership";
			return false;
		}
		auto& child = *static_cast<const spellElement_t*>(node->element);
		AutomatiaEvidence::SpellElementState captured;
		if (!captureSpellElement(child, *node, captured, depth + 1,
			totalElements, seenNodes, seenElements, error))
		{
			return false;
		}
		resultRef.elements.push_back(std::move(captured));
		previous = node;
		++listCount;
	}
	if (listCount != source.elements.size || previous != source.elements.last
		|| ((listCount == 0) != (source.elements.first == nullptr))
		|| ((listCount == 0) != (source.elements.last == nullptr)))
	{
		error = "active Spell Element child list endpoints or size are inconsistent";
		return false;
	}
	return true;
}

bool containsUnsupportedChannel(const AutomatiaEvidence::SpellElementState& element)
{
	if (element.channeledMana > 0 && !element.fociSpell)
	{
		return true;
	}
	return std::any_of(element.elements.begin(), element.elements.end(),
		[](const auto& child) { return containsUnsupportedChannel(child); });
}

bool productionSpellElementDefinitionExists(const std::int32_t elementId,
	const char* expectedName)
{
	if (!expectedName)
	{
		return false;
	}
	const auto mapEntry = spellElementMap.find(elementId);
	if (mapEntry != spellElementMap.end()
		&& mapEntry->second.elementID == elementId
		&& std::strncmp(mapEntry->second.element_internal_name,
			expectedName, sizeof(mapEntry->second.element_internal_name)) == 0)
	{
		return true;
	}
	for (const auto& registeredSpell : allGameSpells)
	{
		const spell_t* const spell = registeredSpell.second;
		if (!spell || spell->ID != registeredSpell.first
			|| spell->elements.size > MAX_CANDIDATE_SPELL_ELEMENTS)
		{
			continue;
		}
		bool foundDefinition = false;
		const auto searchElements = [&](auto&& self, const list_t& elements,
			const std::size_t depth, bool& found) -> bool {
			if ((depth >= MAX_CANDIDATE_SPELL_DEPTH && elements.size != 0)
				|| elements.size > MAX_CANDIDATE_SPELL_ELEMENTS
				|| ((elements.size == 0) != (elements.first == nullptr))
				|| ((elements.size == 0) != (elements.last == nullptr)))
			{
				return false;
			}
			const node_t* previous = nullptr;
			const node_t* node = elements.first;
			std::size_t count = 0;
			while (node && count < elements.size)
			{
				if (node->prev != previous || node->list != &elements
					|| node->deconstructor != &spellElementDeconstructor
					|| node->size != sizeof(spellElement_t) || !node->element)
				{
					return false;
				}
				const auto* const element =
					static_cast<const spellElement_t*>(node->element);
				const void* const nameEnd = std::memchr(element->element_internal_name,
					'\0', sizeof(element->element_internal_name));
				if (element->node != node || !nameEnd)
				{
					return false;
				}
				const std::size_t nameLength = static_cast<std::size_t>(
					static_cast<const char*>(nameEnd) - element->element_internal_name);
				if (element->elementID == elementId
					&& std::strlen(expectedName) == nameLength
					&& std::memcmp(element->element_internal_name,
						expectedName, nameLength) == 0)
				{
					found = true;
				}
				if (!self(self, element->elements, depth + 1, found))
				{
					return false;
				}
				previous = node;
				node = node->next;
				++count;
			}
			return !node && count == elements.size && previous == elements.last;
		};
		const bool validDefinitionGraph = searchElements(searchElements,
			spell->elements, 0, foundDefinition);
		if (validDefinitionGraph && foundDefinition)
		{
			return true;
		}
	}
	return false;
}

bool productionSpellDefinitionMatches(const spell_t& candidate,
	const spell_t& registered)
{
	const void* const candidateNameEnd = std::memchr(candidate.spell_internal_name,
		'\0', sizeof(candidate.spell_internal_name));
	const void* const registeredNameEnd = std::memchr(registered.spell_internal_name,
		'\0', sizeof(registered.spell_internal_name));
	if (!candidateNameEnd || !registeredNameEnd)
	{
		return false;
	}
	const std::size_t candidateLength = static_cast<std::size_t>(
		static_cast<const char*>(candidateNameEnd) - candidate.spell_internal_name);
	const std::size_t registeredLength = static_cast<std::size_t>(
		static_cast<const char*>(registeredNameEnd) - registered.spell_internal_name);
	return candidateLength != 0 && candidateLength == registeredLength
		&& std::memcmp(candidate.spell_internal_name, registered.spell_internal_name,
			candidateLength) == 0;
}

bool validateChanneledSpellList(const list_t& list, std::string& error)
{
	if (list.size > MAX_CANDIDATE_ACTIVE_SPELLS
		|| ((list.size == 0) != (list.first == nullptr))
		|| ((list.size == 0) != (list.last == nullptr)))
	{
		error = "process-global channeledSpells list has invalid bounds or endpoints";
		return false;
	}
	const node_t* previous = nullptr;
	const node_t* node = list.first;
	std::size_t count = 0;
	while (node && count < list.size)
	{
		if (node->prev != previous || node->list != &list || !node->element)
		{
			error = "process-global channeledSpells list has inconsistent ownership links";
			return false;
		}
		previous = node;
		node = node->next;
		++count;
	}
	if (node || count != list.size || previous != list.last)
	{
		error = "process-global channeledSpells list size or tail is inconsistent";
		return false;
	}
	return true;
}

void rebindChanneledSpellListNodes(list_t& list) noexcept
{
	for (node_t* node = list.first; node; node = node->next)
	{
		node->list = &list;
	}
}

void exchangeChanneledSpellListContents(list_t& first, list_t& second) noexcept
{
	using std::swap;
	swap(first.first, second.first);
	swap(first.last, second.last);
	swap(first.size, second.size);
	rebindChanneledSpellListNodes(first);
	rebindChanneledSpellListNodes(second);
}

bool validateChanneledSpellLists(std::string& error)
{
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		const list_t& list = channeledSpells[slot];
		if (!validateChanneledSpellList(list, error))
		{
			return false;
		}
	}
	return true;
}

bool captureActiveSpellState(const spell_t& source, const node_t* ownerNode,
	AutomatiaEvidence::ActiveSpellState& result, std::size_t& totalElements,
	std::unordered_set<const node_t*>& seenNodes,
	std::unordered_set<const spell_t*>& seenSpells,
	std::unordered_set<const spellElement_t*>& seenElements, std::string& error,
	const node_t* sustainNode = nullptr)
{
	const bool channeledOwnership = sustainNode != nullptr;
	const bool validOwner = channeledOwnership
		? (source.magic_effects_node == nullptr && source.sustain_node == sustainNode
			&& sustainNode->element == &source
			&& sustainNode->size == sizeof(spell_t)
			&& sustainNode->deconstructor == &emptyDeconstructor)
		: (ownerNode && ownerNode->element == &source
			&& ownerNode->size == sizeof(spell_t)
			&& ownerNode->deconstructor == &spellDeconstructor
			&& source.magic_effects_node == ownerNode
			&& source.sustain_node == nullptr);
	const node_t* const ownershipNode = channeledOwnership ? sustainNode : ownerNode;
	if (!validOwner || source.needsDataFreed != 0
		|| !ownershipNode || !seenNodes.insert(ownershipNode).second
		|| !seenSpells.insert(&source).second)
	{
		error = channeledOwnership
			? "active channelled Spell has inconsistent Entity-child or sustain-list ownership"
			: "active Spell has unsupported sustain/global ownership or inconsistent Stat list binding";
		return false;
	}
	const void* const nameEnd = std::memchr(source.spell_internal_name, '\0',
		sizeof(source.spell_internal_name));
	if (!nameEnd)
	{
		error = "active Spell internal name is not terminated";
		return false;
	}
	result.id = source.ID;
	result.internalName.assign(source.spell_internal_name,
		static_cast<const char*>(nameEnd) - source.spell_internal_name);
	result.difficulty = source.difficulty;
	result.sustain = source.sustain;
	result.magicstaff = source.magicstaff;
	result.spellbook = source.spellbook;
	result.magicGrimoire = source.magic_grimoire;
	result.magicGrimoirePotency = source.magic_grimoire_potency;
	result.magicGrimoireManaReduction = source.magic_grimoire_mana_reduction;
	result.hideFromUi = source.hide_from_ui;
	result.rangefinder = static_cast<std::int32_t>(source.rangefinder);
	result.casterUid = source.caster;
	result.distance = source.distance;
	result.distanceMultiplier = source.distance_mult;
	result.skillId = source.skillID;
	result.castTime = source.cast_time;
	result.castTimeMultiplier = source.cast_time_mult;
	result.mana = source.mana;
	result.radius = source.radius;
	result.radiusMultiplier = source.radius_mult;
	result.dropTable = source.drop_table;
	result.lifeTime = source.life_time;
	result.lifeTimeMultiplier = source.life_time_mult;
	result.sustainEffectDissipate = source.sustainEffectDissipate;
	result.channelDuration = source.channel_duration;
	result.channelEffectStrength = source.channel_effectStrength;
	if (source.elements.size == 0 || source.elements.size > MAX_CANDIDATE_SPELL_ELEMENTS)
	{
		error = "active Spell has no element roots or exceeds native bounds";
		return false;
	}
	result.elements.clear();
	result.elements.reserve(source.elements.size);
	const node_t* previous = nullptr;
	std::size_t listCount = 0;
	for (const node_t* node = source.elements.first; node; node = node->next)
	{
		if (node->prev != previous || node->list != &source.elements || !node->element)
		{
			error = "active Spell root list has inconsistent links or ownership";
			return false;
		}
		auto& element = *static_cast<const spellElement_t*>(node->element);
		AutomatiaEvidence::SpellElementState captured;
		if (!captureSpellElement(element, *node, captured, 0, totalElements,
			seenNodes, seenElements, error))
		{
			return false;
		}
		result.elements.push_back(std::move(captured));
		previous = node;
		++listCount;
	}
	if (listCount != source.elements.size || previous != source.elements.last
		|| ((listCount == 0) != (source.elements.first == nullptr))
		|| ((listCount == 0) != (source.elements.last == nullptr)))
	{
		error = "active Spell root list endpoints or size are inconsistent";
		return false;
	}
	const bool hasChannelledElement = std::any_of(result.elements.begin(), result.elements.end(),
		containsUnsupportedChannel);
	if (hasChannelledElement != channeledOwnership)
	{
		error = channeledOwnership
			? "active channeled Spell has no supported channelled element"
			: "active channelled Spell requires process-global channeledSpells ownership";
		return false;
	}
	return true;
}

bool captureStatActiveSpells(const Stat& stats,
	AutomatiaEvidence::PlayerState::RuntimeStatState& runtimeStat,
	std::string& error, const bool requireEmptyProcessGlobalList)
{
	// The per-slot projection captures channelled Spell state separately below.
	// Validate process-global source list topology here, but do not confuse it with
	// Stat::magic_effects ownership. Detached-candidate validation ignores the
	// currently active world's list and uses the candidate's private lists.
	if (requireEmptyProcessGlobalList && !validateChanneledSpellLists(error))
	{
		return false;
	}
	const list_t& effects = stats.magic_effects;
	if (effects.size > MAX_CANDIDATE_ACTIVE_SPELLS
		|| ((effects.size == 0) != (effects.first == nullptr))
		|| ((effects.size == 0) != (effects.last == nullptr)))
	{
		error = "production Player Stat active Spell list has invalid bounds or endpoints";
		return false;
	}
	runtimeStat.activeSpells.clear();
	runtimeStat.activeSpells.reserve(effects.size);
	std::unordered_set<const node_t*> seenNodes;
	std::unordered_set<const spell_t*> seenSpells;
	std::unordered_set<const spellElement_t*> seenElements;
	std::size_t totalElements = 0;
	const node_t* previous = nullptr;
	std::size_t listCount = 0;
	for (const node_t* node = effects.first; node; node = node->next)
	{
		if (node->prev != previous || node->list != &effects || !node->element)
		{
			error = "production Player Stat active Spell list has inconsistent links or ownership";
			return false;
		}
		const auto& spell = *static_cast<const spell_t*>(node->element);
		AutomatiaEvidence::ActiveSpellState captured;
		if (!captureActiveSpellState(spell, node, captured, totalElements,
			seenNodes, seenSpells, seenElements, error))
		{
			return false;
		}
		const std::array<double, 8> realValues{{captured.magicGrimoirePotency,
			captured.magicGrimoireManaReduction, captured.distance,
			captured.distanceMultiplier, captured.castTime,
			captured.castTimeMultiplier, captured.radiusMultiplier,
			captured.lifeTimeMultiplier}};
		if (captured.internalName.empty() || captured.internalName.size() >= 64
			|| captured.rangefinder < RANGEFINDER_NONE
			|| captured.rangefinder > RANGEFINDER_TOUCH_INTERACT_TEST
			|| std::any_of(realValues.begin(), realValues.end(),
				[](const double value) { return !std::isfinite(value); }))
		{
			error = "active Spell contains an invalid name, enum, or non-finite scalar";
			return false;
		}
		runtimeStat.activeSpells.push_back(std::move(captured));
		previous = node;
		++listCount;
	}
	if (listCount != effects.size || previous != effects.last)
	{
		error = "production Player Stat active Spell list endpoints or size are inconsistent";
		return false;
	}
	return true;
}

bool capturePlayerChanneledSpells(const Entity& caster,
	const list_t& channelList,
	AutomatiaEvidence::PlayerState::RuntimeStatState& runtimeStat,
	std::string& error)
{
	if (!validateChanneledSpellList(channelList, error)
		|| channelList.size > MAX_CANDIDATE_ACTIVE_SPELLS)
	{
		if (error.empty())
		{
			error = "Player channelled Spell list exceeds native bounds";
		}
		return false;
	}
	runtimeStat.channeledSpells.clear();
	runtimeStat.channeledSpells.reserve(channelList.size);
	std::unordered_set<const node_t*> seenNodes;
	std::unordered_set<const spell_t*> seenSpells;
	std::unordered_set<const spellElement_t*> seenElements;
	std::size_t totalElements = 0;
	const node_t* previous = nullptr;
	const node_t* node = channelList.first;
	std::size_t count = 0;
	while (node && count < channelList.size)
	{
		if (node->prev != previous || node->list != &channelList
			|| node->deconstructor != &emptyDeconstructor
			|| node->size != sizeof(spell_t) || !node->element)
		{
			error = "Player channelled Spell alias has invalid list callback ownership";
			return false;
		}
		const auto& spell = *static_cast<const spell_t*>(node->element);
		if (spell.caster != caster.getUID()
			|| !spell_isChanneled(const_cast<spell_t*>(&spell)))
		{
			error = "Player channelled Spell does not resolve to its bound caster or channel semantics";
			return false;
		}
		if (spell.magic_effects_node != nullptr || spell.sustain_node != node)
		{
			error = "Player channelled Spell does not have the required Entity-child/global-alias dual ownership";
			return false;
		}
		AutomatiaEvidence::ActiveSpellState captured;
		// The owning Entity child is not necessarily the Player Entity. The graph
		// capture validates that callback owner and records its UID/order.
		// Spell scalar/element state is captured from the alias only after the
		// alias and caster links above have been established.
		if (!captureActiveSpellState(spell, nullptr, captured,
			totalElements, seenNodes, seenSpells, seenElements, error, node))
		{
			return false;
		}
		const std::array<double, 8> realValues{{captured.magicGrimoirePotency,
			captured.magicGrimoireManaReduction, captured.distance,
			captured.distanceMultiplier, captured.castTime,
			captured.castTimeMultiplier, captured.radiusMultiplier,
			captured.lifeTimeMultiplier}};
		if (captured.internalName.empty() || captured.internalName.size() >= 64
			|| captured.rangefinder < RANGEFINDER_NONE
			|| captured.rangefinder > RANGEFINDER_TOUCH_INTERACT_TEST
			|| std::any_of(realValues.begin(), realValues.end(),
				[](const double value) { return !std::isfinite(value); }))
		{
			error = "Player channelled Spell contains an invalid name, enum, or non-finite scalar";
			return false;
		}
		runtimeStat.channeledSpells.push_back(std::move(captured));
		previous = node;
		node = node->next;
		++count;
	}
	if (node || count != channelList.size || previous != channelList.last)
	{
		error = "Player channelled Spell list endpoints or size are inconsistent";
		return false;
	}
	return true;
}

spellElement_t* restoreCandidateSpellElement(
	const AutomatiaEvidence::SpellElementState& state, std::string& error,
	const bool allowChannelled = false)
{
	if (state.internalName.empty() || state.internalName.size() >= 64
		|| (!allowChannelled
			&& std::any_of(state.elements.begin(), state.elements.end(),
				[](const auto& child) { return containsUnsupportedChannel(child); })))
	{
		error = "candidate Spell Element is malformed or requires unsupported channel ownership";
		return nullptr;
	}
	void* storage = std::malloc(sizeof(spellElement_t));
	if (!storage)
	{
		error = "unable to allocate candidate Spell Element";
		return nullptr;
	}
	auto* element = new (storage) spellElement_t{};
	element->setDamage(state.damage);
	element->setDamageSecondary(state.damageSecondary);
	element->setDurationSecondary(state.durationSecondary);
	element->setDamageMult(static_cast<real_t>(state.damageMultiplier));
	element->setDamageSecondaryMult(static_cast<real_t>(state.damageSecondaryMultiplier));
	element->setChanneledManaMult(static_cast<real_t>(state.channeledManaMultiplier));
	element->setDurationMult(static_cast<real_t>(state.durationMultiplier));
	element->setDurationSecondaryMult(static_cast<real_t>(state.durationSecondaryMultiplier));
	element->setChanneledManaDuration(state.channeledManaDuration);
	element->duration = state.duration;
	std::memset(element->element_internal_name, 0, sizeof(element->element_internal_name));
	std::memcpy(element->element_internal_name, state.internalName.data(),
		state.internalName.size());
	element->elementID = state.elementId;
	element->can_be_learned = state.canBeLearned;
	element->channeledMana = state.channeledMana;
	element->fociSpell = state.fociSpell;
	for (const auto& childState : state.elements)
	{
		spellElement_t* child = restoreCandidateSpellElement(
			childState, error, allowChannelled);
		if (!child)
		{
			spellElementDeconstructor(element);
			return nullptr;
		}
		node_t* const node = list_AddNodeLast(&element->elements);
		if (!node)
		{
			spellElementDeconstructor(child);
			spellElementDeconstructor(element);
			error = "unable to allocate candidate Spell Element child-list node";
			return nullptr;
		}
		node->element = child;
		node->size = sizeof(spellElement_t);
		node->deconstructor = &spellElementDeconstructor;
		child->node = node;
	}
	return element;
}

spell_t* restoreCandidateActiveSpell(
	const AutomatiaEvidence::ActiveSpellState& state, std::string& error,
	const bool allowChannelled = false)
{
	const bool containsChannelled = std::any_of(state.elements.begin(),
		state.elements.end(), [](const auto& element) {
			return containsUnsupportedChannel(element);
		});
	if (state.internalName.empty() || state.internalName.size() >= 64
		|| state.elements.empty()
		|| state.rangefinder < RANGEFINDER_NONE
		|| state.rangefinder > RANGEFINDER_TOUCH_INTERACT_TEST
		|| containsChannelled != allowChannelled)
	{
		error = allowChannelled
			? "candidate channelled Spell lacks valid channelled Elements"
			: "candidate active Spell is malformed or requires unsupported global sustain ownership";
		return nullptr;
	}
	void* storage = std::malloc(sizeof(spell_t));
	if (!storage)
	{
		error = "unable to allocate candidate active Spell";
		return nullptr;
	}
	auto* spell = new (storage) spell_t{};
	spell->ID = state.id;
	std::memset(spell->spell_internal_name, 0, sizeof(spell->spell_internal_name));
	std::memcpy(spell->spell_internal_name, state.internalName.data(),
		state.internalName.size());
	spell->difficulty = state.difficulty;
	spell->sustain = state.sustain;
	spell->magicstaff = state.magicstaff;
	spell->spellbook = state.spellbook;
	spell->magic_grimoire = state.magicGrimoire;
	spell->magic_grimoire_potency = static_cast<real_t>(state.magicGrimoirePotency);
	spell->magic_grimoire_mana_reduction =
		static_cast<real_t>(state.magicGrimoireManaReduction);
	spell->hide_from_ui = state.hideFromUi;
	spell->rangefinder = static_cast<SpellRangefinderType>(state.rangefinder);
	spell->caster = state.casterUid;
	spell->distance = static_cast<real_t>(state.distance);
	spell->distance_mult = static_cast<real_t>(state.distanceMultiplier);
	spell->skillID = state.skillId;
	spell->cast_time = static_cast<real_t>(state.castTime);
	spell->cast_time_mult = static_cast<real_t>(state.castTimeMultiplier);
	spell->mana = state.mana;
	spell->needsDataFreed = 0;
	spell->radius = state.radius;
	spell->radius_mult = static_cast<real_t>(state.radiusMultiplier);
	spell->drop_table = state.dropTable;
	spell->life_time = state.lifeTime;
	spell->life_time_mult = static_cast<real_t>(state.lifeTimeMultiplier);
	spell->sustainEffectDissipate = state.sustainEffectDissipate;
	spell->channel_duration = state.channelDuration;
	spell->channel_effectStrength = state.channelEffectStrength;
	spell->sustain_node = nullptr;
	spell->magic_effects_node = nullptr;
	for (const auto& elementState : state.elements)
	{
		spellElement_t* element = restoreCandidateSpellElement(
			elementState, error, allowChannelled);
		if (!element)
		{
			spellDeconstructor(spell);
			return nullptr;
		}
		node_t* const node = list_AddNodeLast(&spell->elements);
		if (!node)
		{
			spellElementDeconstructor(element);
			spellDeconstructor(spell);
			error = "unable to allocate candidate Spell root-list node";
			return nullptr;
		}
		node->element = element;
		node->size = sizeof(spellElement_t);
		node->deconstructor = &spellElementDeconstructor;
		element->node = node;
	}
	return spell;
}

bool restoreStatActiveSpells(Stat& stats,
    const std::vector<AutomatiaEvidence::ActiveSpellState>& activeSpells,
    std::string& error)
{
	if (activeSpells.size() > MAX_CANDIDATE_ACTIVE_SPELLS
		|| stats.magic_effects.first || stats.magic_effects.last
		|| stats.magic_effects.size != 0)
	{
		error = "candidate Stat active Spell target is pre-populated or exceeds bounds";
		return false;
	}
	for (const auto& spellState : activeSpells)
	{
		spell_t* const spell = restoreCandidateActiveSpell(spellState, error);
		if (!spell)
		{
			return false;
		}
		node_t* const node = list_AddNodeLast(&stats.magic_effects);
		if (!node)
		{
			spellDeconstructor(spell);
			error = "unable to allocate candidate Stat active Spell list node";
			return false;
		}
		node->element = spell;
		node->size = sizeof(spell_t);
		node->deconstructor = &spellDeconstructor;
		spell->magic_effects_node = node;
	}
	return true;
}

bool restoreStatActiveSpells(Stat& stats,
    const AutomatiaEvidence::PlayerState::RuntimeStatState& state,
    std::string& error)
{
    return restoreStatActiveSpells(stats, state.activeSpells, error);
}

bool spellElementStatesMatch(const AutomatiaEvidence::SpellElementState& lhs,
	const AutomatiaEvidence::SpellElementState& rhs)
{
	return lhs.damage == rhs.damage
		&& lhs.damageSecondary == rhs.damageSecondary
		&& lhs.durationSecondary == rhs.durationSecondary
		&& lhs.damageMultiplier == rhs.damageMultiplier
		&& lhs.damageSecondaryMultiplier == rhs.damageSecondaryMultiplier
		&& lhs.channeledManaMultiplier == rhs.channeledManaMultiplier
		&& lhs.durationMultiplier == rhs.durationMultiplier
		&& lhs.durationSecondaryMultiplier == rhs.durationSecondaryMultiplier
		&& lhs.channeledManaDuration == rhs.channeledManaDuration
		&& lhs.duration == rhs.duration && lhs.internalName == rhs.internalName
		&& lhs.elementId == rhs.elementId && lhs.canBeLearned == rhs.canBeLearned
		&& lhs.channeledMana == rhs.channeledMana && lhs.fociSpell == rhs.fociSpell
		&& lhs.elements.size() == rhs.elements.size()
		&& std::equal(lhs.elements.begin(), lhs.elements.end(), rhs.elements.begin(),
			spellElementStatesMatch);
}

bool activeSpellStatesMatch(const AutomatiaEvidence::ActiveSpellState& lhs,
	const AutomatiaEvidence::ActiveSpellState& rhs)
{
	return lhs.id == rhs.id && lhs.internalName == rhs.internalName
		&& lhs.difficulty == rhs.difficulty && lhs.sustain == rhs.sustain
		&& lhs.magicstaff == rhs.magicstaff && lhs.spellbook == rhs.spellbook
		&& lhs.magicGrimoire == rhs.magicGrimoire
		&& lhs.magicGrimoirePotency == rhs.magicGrimoirePotency
		&& lhs.magicGrimoireManaReduction == rhs.magicGrimoireManaReduction
		&& lhs.hideFromUi == rhs.hideFromUi && lhs.rangefinder == rhs.rangefinder
		&& lhs.casterUid == rhs.casterUid && lhs.distance == rhs.distance
		&& lhs.distanceMultiplier == rhs.distanceMultiplier && lhs.skillId == rhs.skillId
		&& lhs.castTime == rhs.castTime
		&& lhs.castTimeMultiplier == rhs.castTimeMultiplier && lhs.mana == rhs.mana
		&& lhs.radius == rhs.radius && lhs.radiusMultiplier == rhs.radiusMultiplier
		&& lhs.dropTable == rhs.dropTable && lhs.lifeTime == rhs.lifeTime
		&& lhs.lifeTimeMultiplier == rhs.lifeTimeMultiplier
		&& lhs.sustainEffectDissipate == rhs.sustainEffectDissipate
		&& lhs.channelDuration == rhs.channelDuration
		&& lhs.channelEffectStrength == rhs.channelEffectStrength
		&& lhs.elements.size() == rhs.elements.size()
		&& std::equal(lhs.elements.begin(), lhs.elements.end(), rhs.elements.begin(),
			spellElementStatesMatch);
}

bool activeSpellListsMatch(const std::vector<AutomatiaEvidence::ActiveSpellState>& lhs,
	const std::vector<AutomatiaEvidence::ActiveSpellState>& rhs)
{
	return lhs.size() == rhs.size()
		&& std::equal(lhs.begin(), lhs.end(), rhs.begin(), activeSpellStatesMatch);
}

bool validatePlayerSpellMechanicsState(
	const AutomatiaEvidence::PlayerSpellMechanicsState& state, std::string& error)
{
	const auto validSpellPairs = [](const auto& pairs, const bool floatingValues)
	{
		if (pairs.size() > static_cast<std::size_t>(NUM_SPELLS)) return false;
		std::int32_t previousSpellId = -1;
		for (const auto& pair : pairs)
		{
			if (pair.first <= previousSpellId || pair.first < 0
				|| pair.first >= NUM_SPELLS)
			{
				return false;
			}
			previousSpellId = pair.first;
			if (floatingValues)
			{
				if (!std::isfinite(pair.second) || pair.second < 0.0
					|| pair.second > static_cast<double>(
						std::numeric_limits<real_t>::max()))
				{
					return false;
				}
			}
			else if (pair.second < 0)
			{
				return false;
			}
		}
		return true;
	};
	if (!state.complete
		|| std::any_of(state.sustainedSpellMpUsed.begin(),
			state.sustainedSpellMpUsed.end(), [](const std::int32_t value) { return value < 0; })
		|| std::any_of(state.baseSpellMpUsed.begin(), state.baseSpellMpUsed.end(),
			[](const std::int32_t value) { return value < 0; })
		|| !validSpellPairs(state.sustainedSpellIdCounters, true)
		|| !validSpellPairs(state.baseSpellLevelUpProcs, false)
		|| !validSpellPairs(state.escalatingSpellRngRolls, false))
	{
		error = "Player sustained-spell mechanics are incomplete, noncanonical, or outside bounds";
		return false;
	}
	error.clear();
	return true;
}

void capturePlayerSpellMechanics(const Player& player,
	AutomatiaEvidence::PlayerSpellMechanicsState& state)
{
	const auto& mechanics = player.mechanics;
	state = AutomatiaEvidence::PlayerSpellMechanicsState{};
	state.complete = true;
	state.sustainedSpellMpUsed = {mechanics.sustainedSpellMPUsedSorcery,
		mechanics.sustainedSpellMPUsedMysticism,
		mechanics.sustainedSpellMPUsedThaumaturgy};
	state.baseSpellMpUsed = {mechanics.baseSpellMPUsedSorcery,
		mechanics.baseSpellMPUsedMysticism,
		mechanics.baseSpellMPUsedThaumaturgy};
	state.sustainedSpellIdCounters.reserve(mechanics.sustainedSpellIDCounter.size());
	for (const auto& entry : mechanics.sustainedSpellIDCounter)
	{
		state.sustainedSpellIdCounters.emplace_back(entry.first,
			static_cast<double>(entry.second));
	}
	state.baseSpellLevelUpProcs.reserve(mechanics.baseSpellLevelUpProcs.size());
	for (const auto& entry : mechanics.baseSpellLevelUpProcs)
	{
		state.baseSpellLevelUpProcs.emplace_back(entry.first, entry.second);
	}
	state.escalatingSpellRngRolls.reserve(mechanics.escalatingSpellRngRolls.size());
	for (const auto& entry : mechanics.escalatingSpellRngRolls)
	{
		state.escalatingSpellRngRolls.emplace_back(entry.first, entry.second);
	}
}

void restorePlayerSpellMechanics(const AutomatiaEvidence::PlayerSpellMechanicsState& state,
	Player& player)
{
	auto& mechanics = player.mechanics;
	mechanics.sustainedSpellMPUsedSorcery = state.sustainedSpellMpUsed[0];
	mechanics.sustainedSpellMPUsedMysticism = state.sustainedSpellMpUsed[1];
	mechanics.sustainedSpellMPUsedThaumaturgy = state.sustainedSpellMpUsed[2];
	mechanics.baseSpellMPUsedSorcery = state.baseSpellMpUsed[0];
	mechanics.baseSpellMPUsedMysticism = state.baseSpellMpUsed[1];
	mechanics.baseSpellMPUsedThaumaturgy = state.baseSpellMpUsed[2];
	mechanics.sustainedSpellIDCounter.clear();
	for (const auto& entry : state.sustainedSpellIdCounters)
	{
		mechanics.sustainedSpellIDCounter.emplace(entry.first,
			static_cast<real_t>(entry.second));
	}
	mechanics.baseSpellLevelUpProcs.clear();
	for (const auto& entry : state.baseSpellLevelUpProcs)
	{
		mechanics.baseSpellLevelUpProcs.emplace(entry.first, entry.second);
	}
	mechanics.escalatingSpellRngRolls.clear();
	for (const auto& entry : state.escalatingSpellRngRolls)
	{
		mechanics.escalatingSpellRngRolls.emplace(entry.first, entry.second);
	}
}

void capturePlayerCompendiumProgress(const Player& player,
	AutomatiaEvidence::PlayerCompendiumProgressState& state)
{
	const auto& source = player.compendiumProgress;
	state = AutomatiaEvidence::PlayerCompendiumProgressState{};
	state.complete = true;
	state.itemEvents = source.itemEvents;
	state.floorEvents = source.floorEvents;
	state.playerDistAccum = static_cast<double>(source.playerDistAccum);
	state.playerSneakTime = source.playerSneakTime;
	state.playerAliveTimeMoving = source.playerAliveTimeMoving;
	state.playerAliveTimeStopped = source.playerAliveTimeStopped;
	state.playerAliveTimeTotal = source.playerAliveTimeTotal;
	state.playerGameTimeTotal = source.playerGameTimeTotal;
	state.playerEquipSlotTime = source.playerEquipSlotTime;
	state.allyTimeSpent = source.allyTimeSpent;
}

bool validatePlayerCompendiumProgressState(
	const AutomatiaEvidence::PlayerCompendiumProgressState& state,
	std::string& error)
{
	constexpr std::size_t maxEntries = 65536;
	constexpr std::size_t maxKeyBytes = 4096;
	std::size_t entries = 0;
	const auto addEntries = [&entries, maxEntries](const std::size_t count) {
		if (count > maxEntries - entries) return false;
		entries += count;
		return true;
	};
	const auto validName = [maxKeyBytes](const std::string& name) {
		return name.size() <= maxKeyBytes
			&& name.find('\0') == std::string::npos;
	};
	if (!state.complete || !std::isfinite(state.playerDistAccum)
		|| std::abs(state.playerDistAccum) > static_cast<double>(
			std::numeric_limits<real_t>::max())
		|| !addEntries(state.itemEvents.size())
		|| !addEntries(state.floorEvents.size())
		|| !addEntries(state.playerEquipSlotTime.size())
		|| !addEntries(state.allyTimeSpent.size()))
	{
		error = "Player CompendiumProgress projection is incomplete or exceeds bounds";
		return false;
	}
	for (const auto& category : state.itemEvents)
	{
		if (!validName(category.first) || !addEntries(category.second.size()))
		{
			error = "Player CompendiumProgress item-event state exceeds bounds";
			return false;
		}
	}
	for (const auto& floor : state.floorEvents)
	{
		if (!addEntries(floor.second.size()))
		{
			error = "Player CompendiumProgress floor-event state exceeds bounds";
			return false;
		}
		for (const auto& category : floor.second)
		{
			if (!validName(category.first) || !addEntries(category.second.size()))
			{
				error = "Player CompendiumProgress floor-event state exceeds bounds";
				return false;
			}
		}
	}
	error.clear();
	return true;
}

void restorePlayerCompendiumProgress(
	const AutomatiaEvidence::PlayerCompendiumProgressState& state, Player& player)
{
	auto& destination = player.compendiumProgress;
	destination.itemEvents = state.itemEvents;
	destination.floorEvents = state.floorEvents;
	destination.playerDistAccum = static_cast<real_t>(state.playerDistAccum);
	destination.playerSneakTime = state.playerSneakTime;
	destination.playerAliveTimeMoving = state.playerAliveTimeMoving;
	destination.playerAliveTimeStopped = state.playerAliveTimeStopped;
	destination.playerAliveTimeTotal = state.playerAliveTimeTotal;
	destination.playerGameTimeTotal = state.playerGameTimeTotal;
	destination.playerEquipSlotTime = state.playerEquipSlotTime;
	destination.allyTimeSpent = state.allyTimeSpent;
}

bool captureCandidatePlayerProjection(const Player& player, const Stat& stats,
	    AutomatiaEvidence::PlayerState& result, std::string& error,
	    const bool requireEmptyProcessGlobalSpellList = true,
	    const list_t* candidateChannelList = nullptr)
{
    const Entity* entity = player.entity;
    const int playerSlot = player.getPlayerNum();
    const bool validSlot = playerSlot >= 0 && playerSlot < MAXPLAYERS;
    const bool validStatBinding = entity && entity->getStats() == &stats;
    if (!entity || !validSlot || !validStatBinding)
    {
        error = "production Player has invalid identity or Entity-to-Stat ownership binding";
        return false;
    }
    result = AutomatiaEvidence::PlayerState{};
    result.slot = player.getPlayerNum();
    result.x = entity->x;
    result.y = entity->y;
    result.z = entity->z;
    result.yaw = entity->yaw;
    result.pitch = entity->pitch;
    result.roll = entity->roll;
    result.velocityX = entity->vel_x;
    result.velocityY = entity->vel_y;
    result.velocityZ = entity->vel_z;
    result.hp = stats.HP;
    result.mp = stats.MP;
    result.strength = stats.STR;
    result.dexterity = stats.DEX;
    result.constitution = stats.CON;
    result.intelligence = stats.INT;
    result.perception = stats.PER;
    result.charisma = stats.CHR;
    result.selectedHotbar = player.hotbar.magicHotbarActive
        ? player.hotbar.magicHotbarSelectedSlot
        : player.hotbar.normalHotbarSelectedSlot;
    result.normalHotbarSelectedSlot = player.hotbar.normalHotbarSelectedSlot;
    result.magicHotbarSelectedSlot = player.hotbar.magicHotbarSelectedSlot;
    result.magicHotbarActive = player.hotbar.magicHotbarActive;
    result.magicHotbarToggleLatched = player.hotbar.magicHotbarToggleLatched;
    result.shootMode = player.shootmode;
    const Player::PlayerMovement_t::RuntimeState movementState =
        player.movement.captureRuntimeState();
    result.movementQuickTurnRotation = movementState.quickTurnRotation;
    result.movementQuickTurnStartTicks = movementState.quickTurnStartTicks;
    result.movementDoingQuickTurn = movementState.doingQuickTurn;
    result.quickTurnDirection = player.settings.quickTurnDirection;
    result.quickTurnSpeed = player.settings.quickTurnSpeed;
    result.controlEnabled = player.bControlEnabled;
    result.playableFloor = entity->playableFloor;
    result.authoredMapLayer = entity->structuralMapLayer();
	result.entityUid = entity->getUID();
	result.playerLastX = player.player_last_x;
	result.playerLastY = player.player_last_y;
	capturePlayerSpellMechanics(player, result.spellMechanics);
	if (!validatePlayerSpellMechanicsState(result.spellMechanics, error))
	{
		return false;
	}
	capturePlayerCompendiumProgress(player, result.compendiumProgress);
	if (!validatePlayerCompendiumProgressState(result.compendiumProgress, error))
	{
		return false;
	}
	auto& runtimeStat = result.runtimeStat;
    runtimeStat.complete = false;
    runtimeStat.type = static_cast<std::int32_t>(stats.type);
    runtimeStat.sex = static_cast<std::int32_t>(stats.sex);
    runtimeStat.appearance = stats.stat_appearance;
    const void* const statNameEnd = std::memchr(stats.name, '\0', sizeof(stats.name));
    if (!statNameEnd)
    {
        error = "production Player Stat name is not terminated within its fixed buffer";
        return false;
    }
    runtimeStat.name.assign(stats.name,
        static_cast<const char*>(statNameEnd) - stats.name);
    const void* const customDialogueIdEnd = std::memchr(
        stats.customDialogueID, '\0', sizeof(stats.customDialogueID));
    if (!customDialogueIdEnd)
    {
        error = "production Player Stat custom dialogue ID is not terminated within its fixed buffer";
        return false;
    }
    runtimeStat.customDialogueId.assign(stats.customDialogueID,
        static_cast<const char*>(customDialogueIdEnd) - stats.customDialogueID);
    runtimeStat.maxHp = stats.MAXHP;
    runtimeStat.oldHp = stats.OLDHP;
    runtimeStat.maxMp = stats.MAXMP;
    runtimeStat.experience = stats.EXP;
    runtimeStat.level = stats.LVL;
    runtimeStat.gold = stats.GOLD;
    runtimeStat.hunger = stats.HUNGER;
    runtimeStat.randomAttributes = {stats.RANDOM_STR, stats.RANDOM_DEX,
        stats.RANDOM_CON, stats.RANDOM_INT, stats.RANDOM_PER, stats.RANDOM_CHR};
    runtimeStat.randomVitals = {stats.RANDOM_MAXHP, stats.RANDOM_HP,
        stats.RANDOM_MAXMP, stats.RANDOM_MP};
    runtimeStat.randomLevel = stats.RANDOM_LVL;
    runtimeStat.randomGold = stats.RANDOM_GOLD;
    runtimeStat.miscFlags.assign(std::begin(stats.MISC_FLAGS), std::end(stats.MISC_FLAGS));
    runtimeStat.levelStatBonuses.assign(std::begin(stats.PLAYER_LVL_STAT_BONUS),
        std::end(stats.PLAYER_LVL_STAT_BONUS));
    runtimeStat.levelStatTimers.assign(std::begin(stats.PLAYER_LVL_STAT_TIMER),
        std::end(stats.PLAYER_LVL_STAT_TIMER));
    runtimeStat.proficiencies.reserve(NUMPROFICIENCIES);
    for (int skill = 0; skill < NUMPROFICIENCIES; ++skill)
    {
        runtimeStat.proficiencies.push_back(stats.getProficiency(skill));
    }
    runtimeStat.effectAccretionTimes.assign(std::begin(stats.EFFECTS_ACCRETION_TIME),
        std::end(stats.EFFECTS_ACCRETION_TIME));
    runtimeStat.defending = stats.defending;
    runtimeStat.parrying = stats.parrying;
    runtimeStat.rangedAccuracyLastTarget = stats.monsterRangedAccuracy.lastTarget;
    runtimeStat.rangedAccuracy = stats.monsterRangedAccuracy.accuracy;
    runtimeStat.rangedAccuracyLastTick = stats.monsterRangedAccuracy.lastTick;
    runtimeStat.leaderUid = stats.leader_uid;
    runtimeStat.poisonKillerUid = stats.poisonKiller;
    runtimeStat.killerUid = stats.killer_uid;
    runtimeStat.killerKind = static_cast<std::int32_t>(stats.killer);
    runtimeStat.killerMonster = static_cast<std::int32_t>(stats.killer_monster);
    runtimeStat.killerItem = static_cast<std::int32_t>(stats.killer_item);
    runtimeStat.killerName = stats.killer_name;
    const void* const obituaryEnd = std::memchr(stats.obituary, '\0', sizeof(stats.obituary));
    if (!obituaryEnd)
    {
        error = "production Player Stat obituary is not terminated within its fixed buffer";
        return false;
    }
    runtimeStat.obituary.assign(stats.obituary,
        static_cast<const char*>(obituaryEnd) - stats.obituary);
    for (const node_t* node = stats.FOLLOWERS.first; node; node = node->next)
    {
        if (node->list != &stats.FOLLOWERS || !node->element)
        {
            error = "production Player Stat follower list contains an invalid UID node";
            return false;
        }
        const auto* const followerUid = static_cast<const Uint32*>(node->element);
        if (*followerUid == 0)
        {
            error = "production Player Stat follower list contains a zero UID";
            return false;
        }
        runtimeStat.followerUids.push_back(*followerUid);
    }
    runtimeStat.monsterIdleVar = stats.monster_idlevar;
    runtimeStat.itemLastDegradeTicks.reserve(stats.itemLastDegradeTick.size());
    for (const auto& entry : stats.itemLastDegradeTick)
    {
        runtimeStat.itemLastDegradeTicks.emplace_back(
            static_cast<std::int32_t>(entry.first), entry.second);
    }
    std::unordered_set<const Item*> statOwnedItems;
    const auto captureOwnedItemList = [&](const list_t& list,
        std::vector<AutomatiaEvidence::InventoryState>* destination,
        const char* label) {
        if (list.size > 65536
            || ((list.size == 0) != (list.first == nullptr))
            || ((list.size == 0) != (list.last == nullptr)))
        {
            error = std::string("candidate production Stat ") + label
                + " has invalid bounds or endpoints";
            return false;
        }
        const node_t* previous = nullptr;
        const node_t* node = list.first;
        std::size_t count = 0;
        while (node && count < list.size)
        {
            if (node->prev != previous || node->list != &list
                || !node->element)
            {
                error = std::string("candidate production Stat ") + label
                    + " has inconsistent ownership links";
                return false;
            }
            const auto* const item = static_cast<const Item*>(node->element);
            if (item->node != node || !statOwnedItems.insert(item).second)
            {
                error = std::string("candidate production Stat ") + label
                    + " has an invalid Item backlink or aliased owner";
                return false;
            }
            if (destination)
            {
                destination->push_back(candidateItemState(*item));
            }
            previous = node;
            node = node->next;
            ++count;
        }
        if (node || count != list.size || previous != list.last)
        {
            error = std::string("candidate production Stat ") + label
                + " has inconsistent size or tail";
            return false;
        }
        return true;
    };
    if (!captureOwnedItemList(stats.void_chest_inventory,
        &runtimeStat.voidChestInventory, "void-chest inventory"))
    {
        return false;
    }
    if (stats.player_lootbags.size() > 65536)
    {
        error = "production Player Stat lootbag map exceeds the bounded entry count";
        return false;
    }
    std::size_t lootbagItemCount = 0;
    runtimeStat.playerLootbags.reserve(stats.player_lootbags.size());
    for (const auto& entry : stats.player_lootbags)
    {
        if (entry.second.items.size() > 65536 - lootbagItemCount
            || entry.second.spawn_x < std::numeric_limits<std::int32_t>::min()
            || entry.second.spawn_x > std::numeric_limits<std::int32_t>::max()
            || entry.second.spawn_y < std::numeric_limits<std::int32_t>::min()
            || entry.second.spawn_y > std::numeric_limits<std::int32_t>::max())
        {
            error = "production Player Stat lootbag contents or coordinates exceed native bounds";
            return false;
        }
        lootbagItemCount += entry.second.items.size();
        AutomatiaEvidence::LootbagState lootbag;
        lootbag.key = entry.first;
        lootbag.spawnX = static_cast<std::int32_t>(entry.second.spawn_x);
        lootbag.spawnY = static_cast<std::int32_t>(entry.second.spawn_y);
        lootbag.spawnedOnGround = entry.second.spawnedOnGround;
        lootbag.looted = entry.second.looted;
        lootbag.items.reserve(entry.second.items.size());
        for (const Item& item : entry.second.items)
        {
            if (item.node != nullptr)
            {
                error = "production Player Stat lootbag Item unexpectedly owns a list node";
                return false;
            }
            lootbag.items.push_back(candidateItemState(item));
        }
        runtimeStat.playerLootbags.push_back(std::move(lootbag));
    }
    runtimeStat.attributes = stats.attributes;
    for (int effect = 0; effect < NUMEFFECTS; ++effect)
    {
        result.effects.push_back(stats.getEffectActiveUnchecked(effect));
        result.effectTimers.push_back(stats.EFFECTS_TIMERS[effect]);
    }
    for (const hotbar_slot_t& slot : player.hotbar.normalSlots())
    {
        result.normalHotbarItemUids.push_back(slot.item);
    }
    for (const hotbar_slot_t& slot : player.hotbar.magicSlots())
    {
        result.magicHotbarItemUids.push_back(slot.item);
    }
    for (int alternate = 0; alternate < NUM_HOTBAR_ALTERNATES; ++alternate)
    {
        std::vector<std::uint32_t> slots;
        for (const hotbar_slot_t& slot : player.hotbar.slotsAlternate(alternate))
        {
            slots.push_back(slot.item);
        }
        result.alternateHotbarItemUids.push_back(std::move(slots));
    }
    if (!captureOwnedItemList(stats.inventory, &result.inventory,
        "inventory"))
    {
        return false;
    }
    const auto appendEquipment = [&result](
        const Item* item, const char* slot) {
        if (item)
        {
            result.equipment.push_back(candidateItemState(*item));
            result.equipmentSlots.emplace_back(slot);
        }
    };
    appendEquipment(stats.helmet, "helmet");
    appendEquipment(stats.breastplate, "breastplate");
    appendEquipment(stats.gloves, "gloves");
    appendEquipment(stats.shoes, "shoes");
    appendEquipment(stats.shield, "shield");
    appendEquipment(stats.weapon, "weapon");
    appendEquipment(stats.cloak, "cloak");
    appendEquipment(stats.amulet, "amulet");
    appendEquipment(stats.ring, "ring");
    appendEquipment(stats.mask, "mask");
	if (!captureStatActiveSpells(stats, runtimeStat, error,
		requireEmptyProcessGlobalSpellList))
	{
		return false;
	}
	const list_t& channelList = candidateChannelList
		? *candidateChannelList
		: channeledSpells[static_cast<std::size_t>(playerSlot)];
	if (!capturePlayerChanneledSpells(*entity, channelList,
		runtimeStat, error))
	{
		return false;
	}
	runtimeStat.complete = true;
    return true;
}

bool appendRestoredCandidateItem(list_t& list,
    const AutomatiaEvidence::InventoryState& projected, std::string& error,
    void (*deconstructor)(void*) = &freeCandidateItem)
{
    void* storage = std::malloc(sizeof(Item));
    if (!storage)
    {
        error = "unable to allocate detached candidate Item";
        return false;
    }
    auto* item = new (storage) Item{};
    item->uid = projected.uid;
    item->type = static_cast<ItemType>(projected.type);
    item->status = static_cast<Status>(projected.status);
    item->beatitude = static_cast<Sint16>(projected.beatitude);
    item->count = static_cast<Sint16>(projected.count);
    item->appearance = projected.appearance;
    item->identified = projected.identified;
    item->x = projected.x;
    item->y = projected.y;
    item->ownerUid = projected.ownerUid;
    item->interactNPCUid = projected.interactNpcUid;
    item->forcedPickupByPlayer = projected.forcedPickup;
    item->isDroppable = projected.droppable;
    item->playerSoldItemToShop = projected.soldToShop;
    item->itemHiddenFromShop = projected.hiddenFromShop;
    item->notifyIcon = projected.notifyIcon;
    item->spellNotifyIcon = projected.spellNotifyIcon;
    item->itemRequireTradingSkillInShop = projected.tradingSkillRequirement;
    item->itemSpecialShopConsumable = projected.specialShopConsumable;
    node_t* node = list_AddNodeLast(&list);
    if (!node)
    {
        item->~Item();
        std::free(storage);
        error = "unable to allocate detached candidate Item list node";
        return false;
    }
    node->element = item;
    node->deconstructor = deconstructor;
    node->size = sizeof(Item);
    item->node = node;
    return true;
}

struct CandidateDetachedItemDeleter
{
    void operator()(Item* item) const noexcept
    {
        freeCandidateItem(item);
    }
};

bool restoreDetachedNonPlayerStatProjection(
    const AutomatiaEvidence::NonPlayerStatProjection& projection,
    std::unique_ptr<Stat>& restored, std::string& error,
    const bool failBeforePublication)
{
    using AutomatiaEvidence::NonPlayerEquipmentBindingState;
    using AutomatiaEvidence::NonPlayerItemContainer;

    if (restored)
    {
        error = "detached non-player Stat output must be empty";
        return false;
    }

    try
    {
    constexpr std::size_t maxProjectionItems = 65536;
    constexpr std::size_t maxProjectionFollowers = 65536;
    constexpr std::size_t maxProjectionLootbags = 65536;
    constexpr std::size_t maxProjectionLootbagItems = 65536;
    constexpr std::size_t maxProjectionStringBytes = 256;
    const auto boundedString = [](const std::string& value,
        const std::size_t maximum)
    {
        return value.size() <= maximum
            && value.find('\0') == std::string::npos;
    };
    const auto validItemValue = [](const AutomatiaEvidence::InventoryState& item)
    {
        return item.uid != 0 && item.stableId.empty()
            && item.type >= 0 && item.type < NUMITEMS
            && item.status >= BROKEN && item.status <= EXCELLENT
            && item.beatitude >= std::numeric_limits<Sint16>::min()
            && item.beatitude <= std::numeric_limits<Sint16>::max()
            && item.count >= std::numeric_limits<Sint16>::min()
            && item.count <= std::numeric_limits<Sint16>::max();
    };

    constexpr std::size_t expectedStableIdCount =
        ITEM_SLOT_NUM / ITEM_SLOT_NUMPROPERTIES;
    if (!projection.present || projection.complete || projection.captureTruncated
        || projection.editorTemplatesTruncated
        || (projection.source != "entity_child"
            && projection.source != "client_replica")
        || projection.type < 0 || projection.type >= MAX_MONSTER
        || projection.sex < MALE || projection.sex > FEMALE
        || !boundedString(projection.name, 127)
        || !boundedString(projection.customDialogueId, 63)
        || !boundedString(projection.killerName, maxProjectionStringBytes)
        || !boundedString(projection.obituary, 127)
        || projection.editorItems.size() != ITEM_SLOT_NUM
        || projection.editorItemStableIds.size() != expectedStableIdCount
        || projection.miscFlags.size() != 32
        || projection.levelStatBonuses.size() != NUMSTATS
        || projection.levelStatTimers.size() != NUMSTATS * 2
        || projection.proficiencies.size() != NUMPROFICIENCIES
        || projection.effects.size() != NUMEFFECTS
        || projection.effectTimers.size() != NUMEFFECTS
        || projection.effectAccretionTimes.size() != NUMEFFECTS
        || !std::all_of(projection.editorItemStableIds.begin(),
            projection.editorItemStableIds.end(),
            [&boundedString, maxProjectionStringBytes](const auto& value) {
                return boundedString(value, maxProjectionStringBytes);
            })
        || !projection.followerUidsCaptureValid
        || projection.followerUidsCaptureTruncated
        || projection.followerUids.size() > maxProjectionFollowers
        || !projection.itemLastDegradeTicksCaptureValid
        || projection.itemLastDegradeTicksCaptureTruncated
        || projection.itemLastDegradeTicks.size() > NUMITEMS
        || !projection.ownedItemsCaptureValid
        || projection.ownedItemsCaptureTruncated
        || projection.inventoryItemCount != projection.inventory.size()
        || projection.voidChestItemCount != projection.voidChestInventory.size()
        || projection.inventory.size() > maxProjectionItems
        || projection.voidChestInventory.size() > maxProjectionItems
        || projection.detachedEquipment.size() > maxProjectionItems
        || projection.inventory.size() + projection.voidChestInventory.size()
            + projection.detachedEquipment.size() > maxProjectionItems
        || !projection.lootbagsCaptureValid
        || projection.lootbagsCaptureTruncated
        || projection.lootbagCount != projection.lootbags.size()
        || projection.lootbags.size() > maxProjectionLootbags
        || projection.lootbagItemCount > maxProjectionLootbagItems
        || !projection.activeSpellsCaptureValid
        || projection.activeSpellsCaptureTruncated
        || projection.activeSpellCount != projection.activeSpells.size()
        || projection.activeSpells.size() > MAX_CANDIDATE_ACTIVE_SPELLS
        || projection.monsterSoundHandlePresent
        || projection.monsterSoundPlaying
        || !std::isfinite(projection.rangedAccuracy)
        || projection.rangedAccuracy < 0.0 || projection.rangedAccuracy > 100.0
        || projection.killerKind < static_cast<std::int32_t>(KilledBy::UNKNOWN)
        || projection.killerKind > static_cast<std::int32_t>(KilledBy::DEATH_KNOCKBACK)
        || projection.killerMonster < 0 || projection.killerMonster >= MAX_MONSTER
        || projection.killerItem < 0 || projection.killerItem >= NUMITEMS
        || projection.attributes.size() > 256)
    {
        error = "non-player Stat projection is incomplete, truncated, or outside reconstruction bounds";
        return false;
    }

    for (const auto& attribute : projection.attributes)
    {
        if (!boundedString(attribute.first, maxProjectionStringBytes)
            || !boundedString(attribute.second, maxProjectionStringBytes))
        {
            error = "non-player Stat attributes exceed reconstruction bounds";
            return false;
        }
    }
    for (const std::uint32_t followerUid : projection.followerUids)
    {
        if (followerUid == 0)
        {
            error = "non-player Stat follower list contains an invalid UID";
            return false;
        }
    }

    std::unordered_set<std::uint32_t> ownedItemUids;
    ownedItemUids.reserve(projection.inventory.size()
        + projection.voidChestInventory.size()
        + projection.detachedEquipment.size());
    const auto validateOwnedItems = [&validItemValue, &ownedItemUids](
        const std::vector<AutomatiaEvidence::InventoryState>& items)
    {
        for (const auto& item : items)
        {
            if (!validItemValue(item) || !ownedItemUids.insert(item.uid).second)
            {
                return false;
            }
        }
        return true;
    };
    if (!validateOwnedItems(projection.inventory)
        || !validateOwnedItems(projection.voidChestInventory)
        || !validateOwnedItems(projection.detachedEquipment))
    {
        error = "non-player Stat owned Item values are malformed or reuse a UID";
        return false;
    }

    std::size_t lootbagItems = 0;
    std::unordered_set<std::uint32_t> lootbagKeys;
    lootbagKeys.reserve(projection.lootbags.size());
    for (const auto& lootbag : projection.lootbags)
    {
        if (!lootbagKeys.insert(lootbag.key).second)
        {
            error = "non-player Stat lootbag keys are duplicated";
            return false;
        }
        if (lootbag.items.size() > maxProjectionLootbagItems - lootbagItems)
        {
            error = "non-player Stat lootbag Items exceed reconstruction bounds";
            return false;
        }
        lootbagItems += lootbag.items.size();
        if (!std::all_of(lootbag.items.begin(), lootbag.items.end(), validItemValue))
        {
            error = "non-player Stat lootbag contains a malformed Item value";
            return false;
        }
    }
    if (lootbagItems != projection.lootbagItemCount)
    {
        error = "non-player Stat lootbag Item count does not match captured values";
        return false;
    }

    std::array<std::vector<bool>, 3> boundOrdinals{
        std::vector<bool>(projection.inventory.size(), false),
        std::vector<bool>(projection.voidChestInventory.size(), false),
        std::vector<bool>(projection.detachedEquipment.size(), false)
    };
    for (const NonPlayerEquipmentBindingState& binding : projection.equipmentBindings)
    {
        if (binding.container == NonPlayerItemContainer::NONE)
        {
            if (binding.ordinal != 0)
            {
                error = "empty non-player Stat equipment slot has a nonzero ordinal";
                return false;
            }
            continue;
        }
        const std::size_t containerIndex =
            binding.container == NonPlayerItemContainer::INVENTORY ? 0
            : binding.container == NonPlayerItemContainer::VOID_CHEST ? 1
            : binding.container == NonPlayerItemContainer::DETACHED_EQUIPMENT ? 2
            : boundOrdinals.size();
        if (containerIndex >= boundOrdinals.size()
            || binding.ordinal >= boundOrdinals[containerIndex].size()
            || boundOrdinals[containerIndex][static_cast<std::size_t>(binding.ordinal)])
        {
            error = "non-player Stat equipment binding is invalid or aliases another slot";
            return false;
        }
        boundOrdinals[containerIndex][static_cast<std::size_t>(binding.ordinal)] = true;
    }
    if (std::any_of(boundOrdinals[2].begin(), boundOrdinals[2].end(),
        [](const bool bound) { return !bound; }))
    {
        error = "non-player Stat detached equipment contains an unbound Item";
        return false;
    }

    std::unordered_set<std::int32_t> degradationTypes;
    degradationTypes.reserve(projection.itemLastDegradeTicks.size());
    for (const auto& entry : projection.itemLastDegradeTicks)
    {
        if (entry.first < 0 || entry.first >= NUMITEMS
            || !degradationTypes.insert(entry.first).second)
        {
            error = "non-player Stat degradation map contains an invalid or duplicate Item type";
            return false;
        }
    }

        auto candidate = std::make_unique<Stat>(0,
            Stat::InitializationMode::DetachedCandidate);
        candidate->type = static_cast<Monster>(projection.type);
        candidate->sex = static_cast<sex_t>(projection.sex);
        candidate->stat_appearance = projection.appearance;
        std::memset(candidate->name, 0, sizeof(candidate->name));
        std::memcpy(candidate->name, projection.name.data(), projection.name.size());
        std::memset(candidate->customDialogueID, 0,
            sizeof(candidate->customDialogueID));
        std::memcpy(candidate->customDialogueID,
            projection.customDialogueId.data(), projection.customDialogueId.size());
        candidate->HP = projection.hp;
        candidate->MAXHP = projection.maxHp;
        candidate->OLDHP = projection.oldHp;
        candidate->MP = projection.mp;
        candidate->MAXMP = projection.maxMp;
        candidate->STR = projection.primaryAttributes[0];
        candidate->DEX = projection.primaryAttributes[1];
        candidate->CON = projection.primaryAttributes[2];
        candidate->INT = projection.primaryAttributes[3];
        candidate->PER = projection.primaryAttributes[4];
        candidate->CHR = projection.primaryAttributes[5];
        candidate->EXP = projection.experience;
        candidate->LVL = projection.level;
        candidate->GOLD = projection.gold;
        candidate->HUNGER = projection.hunger;
        candidate->RANDOM_STR = projection.randomAttributes[0];
        candidate->RANDOM_DEX = projection.randomAttributes[1];
        candidate->RANDOM_CON = projection.randomAttributes[2];
        candidate->RANDOM_INT = projection.randomAttributes[3];
        candidate->RANDOM_PER = projection.randomAttributes[4];
        candidate->RANDOM_CHR = projection.randomAttributes[5];
        candidate->RANDOM_MAXHP = projection.randomVitals[0];
        candidate->RANDOM_HP = projection.randomVitals[1];
        candidate->RANDOM_MAXMP = projection.randomVitals[2];
        candidate->RANDOM_MP = projection.randomVitals[3];
        candidate->RANDOM_LVL = projection.randomLevel;
        candidate->RANDOM_GOLD = projection.randomGold;
        std::copy(projection.editorItems.begin(), projection.editorItems.end(),
            std::begin(candidate->EDITOR_ITEMS));
        std::copy(projection.editorItemStableIds.begin(),
            projection.editorItemStableIds.end(),
            candidate->EDITOR_ITEM_STABLE_IDS.begin());
        std::copy(projection.miscFlags.begin(), projection.miscFlags.end(),
            std::begin(candidate->MISC_FLAGS));
        std::copy(projection.levelStatBonuses.begin(),
            projection.levelStatBonuses.end(),
            std::begin(candidate->PLAYER_LVL_STAT_BONUS));
        std::copy(projection.levelStatTimers.begin(),
            projection.levelStatTimers.end(),
            std::begin(candidate->PLAYER_LVL_STAT_TIMER));
        for (int proficiency = 0; proficiency < NUMPROFICIENCIES; ++proficiency)
        {
            candidate->setProficiencyUnsafe(proficiency,
                projection.proficiencies[static_cast<std::size_t>(proficiency)]);
        }
        for (int effect = 0; effect < NUMEFFECTS; ++effect)
        {
            const std::size_t index = static_cast<std::size_t>(effect);
            candidate->setEffectValueUnsafe(effect, projection.effects[index]);
            candidate->EFFECTS_TIMERS[effect] = projection.effectTimers[index];
            candidate->EFFECTS_ACCRETION_TIME[effect] =
                projection.effectAccretionTimes[index];
        }
        candidate->monsterRangedAccuracy.lastTarget =
            projection.rangedAccuracyLastTarget;
        candidate->monsterRangedAccuracy.accuracy =
            static_cast<real_t>(projection.rangedAccuracy);
        candidate->monsterRangedAccuracy.lastTick =
            projection.rangedAccuracyLastTick;
        candidate->defending = projection.defending;
        candidate->parrying = projection.parrying;
        candidate->leader_uid = projection.leaderUid;
        candidate->poisonKiller = projection.poisonKillerUid;
        candidate->killer_uid = projection.killerUid;
        candidate->killer = static_cast<KilledBy>(projection.killerKind);
        candidate->killer_monster = static_cast<Monster>(projection.killerMonster);
        candidate->killer_item = static_cast<ItemType>(projection.killerItem);
        candidate->killer_name = projection.killerName;
        std::memset(candidate->obituary, 0, sizeof(candidate->obituary));
        std::memcpy(candidate->obituary, projection.obituary.data(),
            projection.obituary.size());
        candidate->monster_idlevar = projection.monsterIdleVar;
        candidate->attributes = projection.attributes;
        for (const auto& entry : projection.itemLastDegradeTicks)
        {
            candidate->itemLastDegradeTick.emplace(
                static_cast<ItemType>(entry.first), entry.second);
        }

        for (const std::uint32_t followerUid : projection.followerUids)
        {
            node_t* const node = list_AddNodeLast(&candidate->FOLLOWERS);
            if (!node)
            {
                error = "unable to allocate detached non-player Stat follower node";
                return false;
            }
            auto* const ownedUid = static_cast<Uint32*>(std::malloc(sizeof(Uint32)));
            if (!ownedUid)
            {
                list_RemoveNode(node);
                error = "unable to allocate detached non-player Stat follower UID";
                return false;
            }
            *ownedUid = followerUid;
            node->element = ownedUid;
            node->deconstructor = &defaultDeconstructor;
            node->size = sizeof(Uint32);
        }

        for (const auto& item : projection.inventory)
        {
            if (!appendRestoredCandidateItem(candidate->inventory, item, error,
                &defaultDeconstructor))
            {
                return false;
            }
        }
        for (const auto& item : projection.voidChestInventory)
        {
            if (!appendRestoredCandidateItem(candidate->void_chest_inventory,
                item, error, &defaultDeconstructor))
            {
                return false;
            }
        }
        for (const auto& lootbag : projection.lootbags)
        {
            Stat::Lootbag_t restoredLootbag;
            restoredLootbag.spawn_x = lootbag.spawnX;
            restoredLootbag.spawn_y = lootbag.spawnY;
            restoredLootbag.spawnedOnGround = lootbag.spawnedOnGround;
            restoredLootbag.looted = lootbag.looted;
            restoredLootbag.items.reserve(lootbag.items.size());
            for (const auto& item : lootbag.items)
            {
                restoredLootbag.items.push_back(candidateItemValue(item));
            }
            if (!candidate->player_lootbags.emplace(lootbag.key,
                std::move(restoredLootbag)).second)
            {
                error = "unable to insert detached non-player Stat lootbag";
                return false;
            }
        }
        if (!restoreStatActiveSpells(*candidate, projection.activeSpells, error))
        {
            return false;
        }

        std::vector<std::unique_ptr<Item, CandidateDetachedItemDeleter>> detachedItems;
        detachedItems.reserve(projection.detachedEquipment.size());
        for (const auto& projectedItem : projection.detachedEquipment)
        {
            void* const storage = std::malloc(sizeof(Item));
            if (!storage)
            {
                error = "unable to allocate detached non-player Stat equipment Item";
                return false;
            }
            Item* const item = new (storage) Item(candidateItemValue(projectedItem));
            if (item->node != nullptr)
            {
                freeCandidateItem(item);
                error = "detached non-player Stat equipment Item has a list backlink";
                return false;
            }
            std::unique_ptr<Item, CandidateDetachedItemDeleter> itemOwner(item);
            detachedItems.push_back(std::move(itemOwner));
        }

        std::vector<Item*> inventoryItems;
        inventoryItems.reserve(projection.inventory.size());
        for (node_t* node = candidate->inventory.first; node; node = node->next)
        {
            inventoryItems.push_back(static_cast<Item*>(node->element));
        }
        std::vector<Item*> voidChestItems;
        voidChestItems.reserve(projection.voidChestInventory.size());
        for (node_t* node = candidate->void_chest_inventory.first;
            node; node = node->next)
        {
            voidChestItems.push_back(static_cast<Item*>(node->element));
        }
        std::array<Item**, 10> equipmentSlots{{
            &candidate->helmet, &candidate->breastplate, &candidate->gloves,
            &candidate->shoes, &candidate->shield, &candidate->weapon,
            &candidate->cloak, &candidate->amulet, &candidate->ring,
            &candidate->mask
        }};
        for (std::size_t slot = 0; slot < projection.equipmentBindings.size(); ++slot)
        {
            const auto& binding = projection.equipmentBindings[slot];
            Item* item = nullptr;
            switch (binding.container)
            {
            case NonPlayerItemContainer::NONE:
                break;
            case NonPlayerItemContainer::INVENTORY:
                item = inventoryItems[static_cast<std::size_t>(binding.ordinal)];
                break;
            case NonPlayerItemContainer::VOID_CHEST:
                item = voidChestItems[static_cast<std::size_t>(binding.ordinal)];
                break;
            case NonPlayerItemContainer::DETACHED_EQUIPMENT:
                item = detachedItems[static_cast<std::size_t>(binding.ordinal)].get();
                detachedItems[static_cast<std::size_t>(binding.ordinal)].release();
                break;
            default:
                error = "non-player Stat equipment binding changed after validation";
                return false;
            }
            *equipmentSlots[slot] = item;
        }

        if (failBeforePublication)
        {
            error = "injected failure before detached non-player Stat publication";
            return false;
        }
        restored = std::move(candidate);
        error.clear();
        return true;
    }
    catch (const std::bad_alloc&)
    {
        error = "memory allocation failed while reconstructing detached non-player Stat";
        return false;
    }
}

bool restoreAdditionalPlayerProjection(Player& player, Stat& stats,
    Entity& entity, const AutomatiaEvidence::PlayerState& state,
    const AutomatiaBugCapsule::Json& encodedSlot,
    const AutomatiaBugCapsule::Json& encodedBinding,
    const WorldInstanceIdentity& identity, map_t& candidateMap,
    list_t& equipmentItems, list_t& channelSpellList,
    const std::uint32_t hashVersion, std::string& error)
{
	if (state.slot < 0 || state.slot >= MAXPLAYERS
	    || entity.getUID() != state.entityUid
	    || entity.skill[2] != state.slot)
    {
        error = "per-slot Player projection does not match its candidate Entity/Stat identity";
	    return false;
	}
	if (hashVersion >= 4
		&& !validatePlayerSpellMechanicsState(state.spellMechanics, error))
	{
		return false;
	}
	if (hashVersion >= 5
		&& !validatePlayerCompendiumProgressState(state.compendiumProgress, error))
	{
		return false;
	}
	stats.HP = state.hp;
    stats.MP = state.mp;
    stats.STR = state.strength;
    stats.DEX = state.dexterity;
    stats.CON = state.constitution;
    stats.INT = state.intelligence;
    stats.PER = state.perception;
    stats.CHR = state.charisma;
    const auto& runtime = state.runtimeStat;
    if (!runtime.complete
        || runtime.miscFlags.size() != std::size(stats.MISC_FLAGS)
        || runtime.levelStatBonuses.size() != std::size(stats.PLAYER_LVL_STAT_BONUS)
        || runtime.levelStatTimers.size() != std::size(stats.PLAYER_LVL_STAT_TIMER)
        || runtime.proficiencies.size() != NUMPROFICIENCIES
        || runtime.effectAccretionTimes.size() != NUMEFFECTS
        || runtime.itemLastDegradeTicks.size() > NUMITEMS
        || !std::isfinite(runtime.rangedAccuracy)
        || runtime.rangedAccuracy < 0.0 || runtime.rangedAccuracy > 100.0
        || runtime.name.size() >= sizeof(stats.name)
        || runtime.name.find('\0') != std::string::npos
        || runtime.customDialogueId.size() >= sizeof(stats.customDialogueID)
        || runtime.customDialogueId.find('\0') != std::string::npos
        || runtime.type < 0 || runtime.type >= MAX_MONSTER
        || runtime.sex < MALE || runtime.sex > FEMALE)
    {
        error = "per-slot full runtime Stat projection is incomplete or outside engine bounds";
        return false;
    }
    stats.type = static_cast<Monster>(runtime.type);
    stats.sex = static_cast<sex_t>(runtime.sex);
    stats.stat_appearance = runtime.appearance;
    std::memset(stats.name, 0, sizeof(stats.name));
    std::memcpy(stats.name, runtime.name.data(), runtime.name.size());
    std::memset(stats.customDialogueID, 0, sizeof(stats.customDialogueID));
    std::memcpy(stats.customDialogueID, runtime.customDialogueId.data(),
        runtime.customDialogueId.size());
    stats.MAXHP = runtime.maxHp;
    stats.OLDHP = runtime.oldHp;
    stats.MAXMP = runtime.maxMp;
    stats.EXP = runtime.experience;
    stats.LVL = runtime.level;
    stats.GOLD = runtime.gold;
    stats.HUNGER = runtime.hunger;
    stats.RANDOM_STR = runtime.randomAttributes[0];
    stats.RANDOM_DEX = runtime.randomAttributes[1];
    stats.RANDOM_CON = runtime.randomAttributes[2];
    stats.RANDOM_INT = runtime.randomAttributes[3];
    stats.RANDOM_PER = runtime.randomAttributes[4];
    stats.RANDOM_CHR = runtime.randomAttributes[5];
    stats.RANDOM_MAXHP = runtime.randomVitals[0];
    stats.RANDOM_HP = runtime.randomVitals[1];
    stats.RANDOM_MAXMP = runtime.randomVitals[2];
    stats.RANDOM_MP = runtime.randomVitals[3];
    stats.RANDOM_LVL = runtime.randomLevel;
    stats.RANDOM_GOLD = runtime.randomGold;
    std::copy(runtime.miscFlags.begin(), runtime.miscFlags.end(),
        std::begin(stats.MISC_FLAGS));
    std::copy(runtime.levelStatBonuses.begin(), runtime.levelStatBonuses.end(),
        std::begin(stats.PLAYER_LVL_STAT_BONUS));
    std::copy(runtime.levelStatTimers.begin(), runtime.levelStatTimers.end(),
        std::begin(stats.PLAYER_LVL_STAT_TIMER));
    for (int skill = 0; skill < NUMPROFICIENCIES; ++skill)
    {
        stats.setProficiencyUnsafe(skill, runtime.proficiencies[skill]);
    }
    std::copy(runtime.effectAccretionTimes.begin(),
        runtime.effectAccretionTimes.end(), std::begin(stats.EFFECTS_ACCRETION_TIME));
    stats.defending = runtime.defending;
    stats.parrying = runtime.parrying;
    stats.monsterRangedAccuracy.lastTarget = runtime.rangedAccuracyLastTarget;
    stats.monsterRangedAccuracy.accuracy = static_cast<real_t>(runtime.rangedAccuracy);
    stats.monsterRangedAccuracy.lastTick = runtime.rangedAccuracyLastTick;
    stats.leader_uid = runtime.leaderUid;
    stats.poisonKiller = runtime.poisonKillerUid;
    stats.killer_uid = runtime.killerUid;
    stats.killer = static_cast<KilledBy>(runtime.killerKind);
    stats.killer_monster = static_cast<Monster>(runtime.killerMonster);
    stats.killer_item = static_cast<ItemType>(runtime.killerItem);
    stats.killer_name = runtime.killerName;
    std::memset(stats.obituary, 0, sizeof(stats.obituary));
    std::memcpy(stats.obituary, runtime.obituary.data(), runtime.obituary.size());
    stats.monster_idlevar = runtime.monsterIdleVar;
    for (const std::uint32_t followerUid : runtime.followerUids)
    {
        node_t* follower = list_AddNodeLast(&stats.FOLLOWERS);
        auto* ownedUid = static_cast<Uint32*>(std::malloc(sizeof(Uint32)));
        if (!follower || !ownedUid)
        {
            if (follower) list_RemoveNode(follower);
            std::free(ownedUid);
            error = "unable to allocate per-slot Player follower state";
            return false;
        }
        *ownedUid = followerUid;
        follower->element = ownedUid;
        follower->deconstructor = &defaultDeconstructor;
        follower->size = sizeof(Uint32);
    }
    stats.itemLastDegradeTick.clear();
    for (const auto& entry : runtime.itemLastDegradeTicks)
    {
        stats.itemLastDegradeTick.emplace(static_cast<ItemType>(entry.first), entry.second);
    }
    for (const auto& item : state.inventory)
    {
        if (!appendRestoredCandidateItem(stats.inventory, item, error)) return false;
    }
    for (const auto& item : runtime.voidChestInventory)
    {
        if (!appendRestoredCandidateItem(stats.void_chest_inventory, item, error)) return false;
    }
    for (const auto& bag : runtime.playerLootbags)
    {
        Stat::Lootbag_t restored;
        restored.spawn_x = bag.spawnX;
        restored.spawn_y = bag.spawnY;
        restored.spawnedOnGround = bag.spawnedOnGround;
        restored.looted = bag.looted;
        restored.items.reserve(bag.items.size());
        for (const auto& item : bag.items)
        {
            restored.items.push_back(candidateItemValue(item));
        }
        if (!stats.player_lootbags.emplace(bag.key, std::move(restored)).second)
        {
            error = "per-slot Player Stat lootbag map contains a duplicate key";
            return false;
        }
    }
    stats.attributes = runtime.attributes;
    if (state.effects.size() != NUMEFFECTS || state.effectTimers.size() != NUMEFFECTS)
    {
        error = "per-slot Player Stat requires complete effect and timer arrays";
        return false;
    }
    for (int effect = 0; effect < NUMEFFECTS; ++effect)
    {
        if (state.effects[effect] < 0 || state.effects[effect] > UINT8_MAX)
        {
            error = "per-slot Player effect value is outside engine bounds";
            return false;
        }
        stats.setEffectValueUnsafe(effect, static_cast<Uint8>(state.effects[effect]));
        stats.EFFECTS_TIMERS[effect] = state.effectTimers[effect];
    }
    if (!restoreStatActiveSpells(stats, runtime, error))
    {
        return false;
    }

    std::unordered_map<std::uint32_t, Item*> ownedItems;
    for (node_t* node = stats.inventory.first; node; node = node->next)
    {
        auto* item = static_cast<Item*>(node->element);
        if (!item || node->list != &stats.inventory
            || !ownedItems.emplace(item->uid, item).second)
        {
            error = "per-slot Player inventory has invalid or duplicate Item identity";
            return false;
        }
    }
    std::unordered_set<std::uint32_t> hotbarItemUids;
    for (const auto& item : state.inventory) hotbarItemUids.insert(item.uid);
    for (std::size_t index = 0; index < state.equipment.size(); ++index)
    {
        const auto& projected = state.equipment[index];
        Item* item = nullptr;
        const auto inInventory = ownedItems.find(projected.uid);
        if (inInventory != ownedItems.end())
        {
            if (!candidateItemProjectionsMatch(
                candidateItemState(*inInventory->second), projected))
            {
                error = "per-slot equipment alias differs from its inventory Item";
                return false;
            }
            item = inInventory->second;
        }
        else
        {
            for (node_t* node = equipmentItems.first; node; node = node->next)
            {
                auto* existing = static_cast<Item*>(node->element);
                if (existing && existing->uid == projected.uid)
                {
                    error = "per-slot equipment Item UID collides with another candidate owner";
                    return false;
                }
            }
            if (!appendRestoredCandidateItem(equipmentItems, projected, error)) return false;
            item = static_cast<Item*>(equipmentItems.last->element);
        }
        if (!item || index >= state.equipmentSlots.size())
        {
            error = "per-slot equipment Item has no corresponding engine slot";
            return false;
        }
        hotbarItemUids.insert(projected.uid);
        const std::string& slot = state.equipmentSlots[index];
        Item** target = nullptr;
        if (slot == "helmet") target = &stats.helmet;
        else if (slot == "breastplate") target = &stats.breastplate;
        else if (slot == "gloves") target = &stats.gloves;
        else if (slot == "shoes") target = &stats.shoes;
        else if (slot == "shield") target = &stats.shield;
        else if (slot == "weapon") target = &stats.weapon;
        else if (slot == "cloak") target = &stats.cloak;
        else if (slot == "amulet") target = &stats.amulet;
        else if (slot == "ring") target = &stats.ring;
        else if (slot == "mask") target = &stats.mask;
        if (!target || *target)
        {
            error = "per-slot equipment slot is unsupported or duplicated";
            return false;
        }
        *target = item;
    }
    for (const auto& item : runtime.voidChestInventory) hotbarItemUids.insert(item.uid);

    if (!player.attachDetachedCandidateEntity(&entity)
        || !player.setWorldInstance(identity.mapFile, identity.instanceId))
    {
        error = "per-slot Player rejected its candidate Entity or world identity";
        return false;
    }
    player.worldInstance.revision = encodedBinding.at("world_revision").get<std::uint64_t>();
    player.was_connected_to_game = encodedBinding.at("connected").get<bool>();
    player.bSplitscreen = encodedBinding.at("splitscreen").get<bool>();
    if (!entity.bindDetachedCandidateStats(&stats, state.slot, &candidateMap))
    {
        error = "per-slot candidate Entity rejected its Player Stat binding";
        return false;
    }
	player.player_last_x = state.playerLastX;
	player.player_last_y = state.playerLastY;
	if (hashVersion >= 4)
	{
		restorePlayerSpellMechanics(state.spellMechanics, player);
	}
	if (hashVersion >= 5)
	{
		if (!validatePlayerCompendiumProgressState(state.compendiumProgress, error))
		{
			return false;
		}
		restorePlayerCompendiumProgress(state.compendiumProgress, player);
	}
	player.shootmode = state.shootMode;
    player.bControlEnabled = state.controlEnabled;
    player.movement.restoreRuntimeState({
        static_cast<real_t>(state.movementQuickTurnRotation),
        state.movementQuickTurnStartTicks, state.movementDoingQuickTurn});
    player.settings.quickTurnDirection = state.quickTurnDirection;
    player.settings.quickTurnSpeed = static_cast<real_t>(state.quickTurnSpeed);
    if (state.normalHotbarItemUids.size() != NUM_HOTBAR_SLOTS
        || state.magicHotbarItemUids.size() != NUM_HOTBAR_SLOTS
        || state.alternateHotbarItemUids.size() != NUM_HOTBAR_ALTERNATES
        || state.selectedHotbar < 0 || state.selectedHotbar >= NUM_HOTBAR_SLOTS)
    {
        error = "per-slot Player reconstruction requires complete hotbar arrays";
        return false;
    }
    const auto hotbarReferenceValid = [&hotbarItemUids](std::uint32_t uid) {
        return uid == 0 || hotbarItemUids.count(uid) != 0;
    };
    for (const auto uid : state.normalHotbarItemUids)
        if (!hotbarReferenceValid(uid))
        {
            error = "per-slot normal hotbar references an unowned Item UID";
            return false;
        }
    for (const auto uid : state.magicHotbarItemUids)
        if (!hotbarReferenceValid(uid))
        {
            error = "per-slot magic hotbar references an unowned Item UID";
            return false;
        }
    for (std::size_t slot = 0; slot < NUM_HOTBAR_SLOTS; ++slot)
    {
        player.hotbar.normalSlots()[slot].item = state.normalHotbarItemUids[slot];
        player.hotbar.magicSlots()[slot].item = state.magicHotbarItemUids[slot];
        for (std::size_t alternate = 0; alternate < NUM_HOTBAR_ALTERNATES; ++alternate)
        {
            if (state.alternateHotbarItemUids[alternate].size() != NUM_HOTBAR_SLOTS
                || !hotbarReferenceValid(state.alternateHotbarItemUids[alternate][slot]))
            {
                error = "per-slot alternate hotbar is incomplete or references an unowned Item UID";
                return false;
            }
            player.hotbar.slotsAlternate(static_cast<int>(alternate))[slot].item =
                state.alternateHotbarItemUids[alternate][slot];
        }
    }
    player.hotbar.normalHotbarSelectedSlot = state.normalHotbarSelectedSlot;
    player.hotbar.magicHotbarSelectedSlot = state.magicHotbarSelectedSlot;
    player.hotbar.magicHotbarActive = state.magicHotbarActive;
    player.hotbar.magicHotbarToggleLatched = state.magicHotbarToggleLatched;

    AutomatiaEvidence::PlayerState actual;
    if (!captureCandidatePlayerProjection(player, stats, actual, error, false,
        &channelSpellList)) return false;
    if (!activeSpellListsMatch(actual.runtimeStat.activeSpells,
        state.runtimeStat.activeSpells)
        || !activeSpellListsMatch(actual.runtimeStat.channeledSpells,
            state.runtimeStat.channeledSpells))
    {
        error = "per-slot candidate active or channelled Spell graph differs from captured full runtime state";
        return false;
    }
    AutomatiaEvidence::Snapshot snapshot;
    snapshot.player = actual;
    const auto hashes = AutomatiaEvidence::hashSnapshot(snapshot, hashVersion);
    const AutomatiaBugCapsule::Json& slotCanonicalHashes =
        encodedSlot.at("canonical_hashes");
    for (const char* category : {"PLAYER", "INVENTORY", "PLAYER_RUNTIME"})
    {
        // Schema/hash v2 adds the complete mutable RuntimeStat and active
        // Spell projection. Legacy v1 state remains diagnostically readable,
        // but current v2 restore must validate this category before activation.
        if (std::string(category) == "PLAYER_RUNTIME"
            && hashVersion < 2
            && !slotCanonicalHashes.contains(category))
        {
            continue;
        }
        const std::string encoded = slotCanonicalHashes.at(category)
            .get<std::string>();
        const std::uint64_t expected = std::stoull(encoded.substr(2), nullptr, 16);
        const auto actualHash = hashes.categories.find(category);
        if (actualHash == hashes.categories.end() || actualHash->second != expected)
        {
            error = std::string("per-slot candidate canonical ") + category
                + " hash differs from captured full runtime state";
            return false;
        }
    }
    error.clear();
    return true;
}
}

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
bool restoreNonPlayerStatProjectionForTesting(
    const AutomatiaEvidence::NonPlayerStatProjection& projection,
    std::unique_ptr<Stat>& restored, std::string& error,
    const bool failBeforePublication)
{
    return restoreDetachedNonPlayerStatProjection(projection, restored, error,
        failBeforePublication);
}

bool restoreOwnedStatWireV1ForTesting(
    const AutomatiaEvidence::OwnedStatWireV1& wire, const Entity& owner,
    std::unique_ptr<Stat>& restored, std::string& error,
    const bool failBeforePublication)
{
    if (restored)
    {
        error = "owned Stat wire test output must be empty";
        return false;
    }
    if (wire.ownerEntityUid == 0 || owner.getUID() != wire.ownerEntityUid)
    {
        error = "owned Stat wire owner UID does not match its Entity";
        return false;
    }

    try
    {
        const AutomatiaEvidence::Json encoded =
            AutomatiaEvidence::ownedStatWireV1ToJson(wire);
        AutomatiaEvidence::OwnedStatWireV1 decoded;
        if (!AutomatiaEvidence::ownedStatWireV1FromJson(
                encoded, decoded, error))
        {
            return false;
        }
        if (decoded.ownerEntityUid != owner.getUID())
        {
            error = "decoded owned Stat wire owner UID changed during validation";
            return false;
        }
        return restoreDetachedNonPlayerStatProjection(decoded.state, restored,
            error, failBeforePublication);
    }
    catch (const std::bad_alloc&)
    {
        error = "memory allocation failed while validating owned Stat wire test input";
        return false;
    }
    catch (const std::exception& exception)
    {
        error = "owned Stat wire test input could not be serialized: "
            + std::string(exception.what());
        return false;
    }
}
#endif

bool capturePlayerRuntimeProjection(const Player& player, const Stat& stats,
	AutomatiaEvidence::PlayerState& result, std::string& error)
{
	return captureCandidatePlayerProjection(player, stats, result, error);
}

bool captureNonPlayerStatActiveSpellProjection(const Stat& stats,
	std::vector<AutomatiaEvidence::ActiveSpellState>& spells,
	std::uint64_t& sourceCount, bool& truncated, std::string& error)
{
	sourceCount = static_cast<std::uint64_t>(stats.magic_effects.size);
	truncated = sourceCount > MAX_CANDIDATE_ACTIVE_SPELLS;
	AutomatiaEvidence::PlayerState::RuntimeStatState captured;
	const bool valid = captureStatActiveSpells(stats, captured, error, false);
	spells = std::move(captured.activeSpells);
	if (valid)
	{
		error.clear();
	}
	return valid;
}

struct CandidateMap::Impl
{
    using Json = AutomatiaBugCapsule::Json;
	struct RuntimeLightDescriptor
	{
		std::uint32_t ownerUid = 0;
		std::uint64_t lightListOrder = 0;
		Json value;
	};

    static constexpr std::array<const char*, 5> supportedRngNames{{
        "local", "net", "map", "map_server", "map_sequence"
    }};

    std::string identity;
    map_t map{};
    list_t entities{};
    list_t creatures{};
	list_t worldUI{};
	list_t inventory{};
	list_t equipment{};
	std::array<list_t, MAXPLAYERS> channeledSpellLists{};
	std::array<list_t, MAXPLAYERS> displacedChanneledSpellLists{};
	bool channeledSpellListsPublished = false;
    std::unique_ptr<Player> player;
    std::unique_ptr<Stat> stat;
    AutomatiaEvidence::PlayerState playerState{};
    bool playerStateReady = false;
    std::array<std::unique_ptr<Player>, MAXPLAYERS> additionalPlayers{};
    std::array<std::unique_ptr<Stat>, MAXPLAYERS> additionalStats{};
    std::array<AutomatiaEvidence::PlayerState, MAXPLAYERS> additionalPlayerStates{};
    std::array<bool, MAXPLAYERS> additionalPlayerStateReady{};
    std::array<cameravars_t, MAXPLAYERS> stagedHudCameras{};
    std::array<BaronyRNG, supportedRngNames.size()> rngStreams{};
    bool rngStreamsReady = false;
    std::uint32_t nextEntityUid = 1;
    std::uint32_t nextItemUid = 1;
    std::uint32_t firstItemUid = 1;
	std::vector<RuntimeLightDescriptor> runtimeLightDescriptors;
	LightmapAccumulatorState lightmapAccumulators;
	std::vector<std::pair<Entity*, light_t*>> activationCreatedRuntimeLights;
	bool runtimeLightsCommitted = false;
	std::unordered_map<const Entity*, std::pair<Uint32, Sint32>>
        activationEntityIdentities;
    bool activationEntityIdentitiesReady = false;
    bool geometryReady = false;

    list_t& inventoryItems()
    {
        return stat ? stat->inventory : inventory;
    }

    bool restoreRngStreams(const AutomatiaBugCapsule::Json& encoded,
        std::string& error)
    {
        using Json = AutomatiaBugCapsule::Json;
        if (!encoded.is_array() || encoded.size() < supportedRngNames.size())
        {
            error = "candidate full-state restore is missing one or more core global RNG streams";
            return false;
        }
        std::array<bool, supportedRngNames.size()> seen{};
        std::unordered_set<const Entity*> entityOwners;
        for (const Json& entry : encoded)
        {
            if (!entry.is_object() || !entry.contains("name")
                || !entry["name"].is_string())
            {
                error = "candidate RNG stream has no valid name";
                return false;
            }
            const std::string name = entry["name"].get<std::string>();
            const auto found = std::find_if(supportedRngNames.begin(),
                supportedRngNames.end(), [&name](const char* supported) {
                    return name == supported;
                });
            const bool coreStream = found != supportedRngNames.end();
            const std::size_t index = coreStream
                ? static_cast<std::size_t>(
                    std::distance(supportedRngNames.begin(), found))
                : 0;
            if (coreStream && seen[index])
            {
                error = "candidate full-state restore contains a duplicate RNG stream: " + name;
                return false;
            }
            if (coreStream)
            {
                seen[index] = true;
            }

            Entity* entityOwner = nullptr;
            if (!coreStream)
            {
                constexpr const char* runtimePrefix = "entity:runtime:";
                constexpr const char* persistentPrefix = "entity:persistent:";
                if (name.compare(0, std::strlen(runtimePrefix), runtimePrefix) == 0)
                {
                    const std::string_view suffix(name.data() + std::strlen(runtimePrefix),
                        name.size() - std::strlen(runtimePrefix));
                    std::uint32_t uid = 0;
                    const auto parsed = std::from_chars(suffix.data(),
                        suffix.data() + suffix.size(), uid);
                    if (suffix.empty() || parsed.ec != std::errc{}
                        || parsed.ptr != suffix.data() + suffix.size() || uid == 0
                        || uid > static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max()))
                    {
                        error = "candidate Entity RNG runtime identity is malformed: " + name;
                        return false;
                    }
                    const auto registered = map.entities_map.find(static_cast<Sint32>(uid));
                    if (registered == map.entities_map.end() || !registered->second
                        || registered->second->list != &entities
                        || !registered->second->element)
                    {
                        error = "candidate Entity RNG runtime identity does not resolve to its owned Entity: " + name;
                        return false;
                    }
                    entityOwner = static_cast<Entity*>(registered->second->element);
                    if (entityOwner->getUID() != uid || entityOwner->persistentID != 0)
                    {
                        error = "candidate Entity RNG runtime identity conflicts with the reconstructed Entity: " + name;
                        return false;
                    }
                }
                else if (name.compare(0, std::strlen(persistentPrefix), persistentPrefix) == 0)
                {
                    const std::string_view suffix(name.data() + std::strlen(persistentPrefix),
                        name.size() - std::strlen(persistentPrefix));
                    std::int32_t persistentId = 0;
                    const auto parsed = std::from_chars(suffix.data(),
                        suffix.data() + suffix.size(), persistentId);
                    if (suffix.empty() || parsed.ec != std::errc{}
                        || parsed.ptr != suffix.data() + suffix.size() || persistentId == 0)
                    {
                        error = "candidate Entity RNG persistent identity is malformed: " + name;
                        return false;
                    }
                    for (node_t* node = entities.first; node; node = node->next)
                    {
                        auto* entity = static_cast<Entity*>(node->element);
                        if (node->list == &entities && entity
                            && entity->persistentID == persistentId)
                        {
                            if (entityOwner)
                            {
                                error = "candidate Entity RNG persistent identity is ambiguous: " + name;
                                return false;
                            }
                            entityOwner = entity;
                        }
                    }
                    if (!entityOwner)
                    {
                        error = "candidate Entity RNG persistent identity is missing: " + name;
                        return false;
                    }
                }
                else
                {
                    error = "candidate full-state restore does not support RNG stream: " + name;
                    return false;
                }
                if (!entityOwners.insert(entityOwner).second)
                {
                    error = "candidate Entity RNG state has duplicate or conflicting Entity ownership: " + name;
                    return false;
                }
            }

            if (!entry.contains("seeded") || !entry["seeded"].is_boolean()
                || !entry["seeded"].get<bool>()
                || !entry.contains("seed_size") || !entry["seed_size"].is_number_unsigned()
                || !entry.contains("index1") || !entry["index1"].is_number_unsigned()
                || !entry.contains("index2") || !entry["index2"].is_number_unsigned()
                || !entry.contains("bytes_read") || !entry["bytes_read"].is_number_unsigned()
                || !entry.contains("seed") || !entry["seed"].is_array()
                || entry["seed"].size() != 256
                || !entry.contains("buffer") || !entry["buffer"].is_array()
                || entry["buffer"].size() != 256)
            {
                error = "candidate RNG stream is unseeded or has incomplete state: " + name;
                return false;
            }

            const auto seedSize = entry["seed_size"].get<std::uint64_t>();
            const auto index1 = entry["index1"].get<std::uint64_t>();
            const auto index2 = entry["index2"].get<std::uint64_t>();
            const auto bytesRead = entry["bytes_read"].get<std::uint64_t>();
            if (seedSize == 0 || seedSize > std::numeric_limits<std::uint8_t>::max()
                || index1 > std::numeric_limits<std::uint8_t>::max()
                || index2 > std::numeric_limits<std::uint8_t>::max()
                || bytesRead > std::numeric_limits<std::size_t>::max())
            {
                error = "candidate RNG cursor or seed length is outside the production RNG representation: " + name;
                return false;
            }

            BaronyRNG::State state{};
            state.seeded = true;
            state.seed_size = static_cast<std::uint8_t>(seedSize);
            state.i1 = static_cast<std::uint8_t>(index1);
            state.i2 = static_cast<std::uint8_t>(index2);
            state.bytes_read = bytesRead;
            const auto decodeBytes = [&error, &name](const Json& values,
                std::array<std::uint8_t, 256>& destination, const char* field) {
                for (std::size_t byte = 0; byte < destination.size(); ++byte)
                {
                    if (!values[byte].is_number_unsigned()
                        || values[byte].get<std::uint64_t>() > 255)
                    {
                        error = std::string("candidate RNG ") + field
                            + " contains a non-byte value: " + name;
                        return false;
                    }
                    destination[byte] = static_cast<std::uint8_t>(
                        values[byte].get<std::uint64_t>());
                }
                return true;
            };
            if (!decodeBytes(entry["seed"], state.seed, "seed")
                || !decodeBytes(entry["buffer"], state.buffer, "buffer"))
            {
                return false;
            }
            if (!coreStream && entityOwner->entity_rng)
            {
                const BaronyRNG::State graphState = entityOwner->entity_rng->snapshot();
                if (graphState.seeded != state.seeded
                    || graphState.seed_size != state.seed_size
                    || graphState.i1 != state.i1 || graphState.i2 != state.i2
                    || graphState.seed != state.seed
                    || graphState.buffer != state.buffer
                    || graphState.bytes_read != state.bytes_read)
                {
                    error = "candidate Entity RNG graph and named stream disagree: " + name;
                    return false;
                }
                continue;
            }
            if (coreStream && !rngStreams[index].restore(state))
            {
                error = "production RNG rejected candidate state: " + name;
                return false;
            }
            if (!coreStream)
            {
                auto restored = std::make_unique<BaronyRNG>();
                if (!restored->restore(state))
                {
                    error = "production RNG rejected candidate Entity stream: " + name;
                    return false;
                }
                const BaronyRNG::State roundTrip = restored->snapshot();
                if (roundTrip.seeded != state.seeded
                    || roundTrip.seed_size != state.seed_size
                    || roundTrip.i1 != state.i1 || roundTrip.i2 != state.i2
                    || roundTrip.seed != state.seed || roundTrip.buffer != state.buffer
                    || roundTrip.bytes_read != state.bytes_read)
                {
                    error = "production Entity RNG state did not round-trip exactly: " + name;
                    return false;
                }
                entityOwner->entity_rng = restored.release();
                continue;
            }
            const BaronyRNG::State roundTrip = rngStreams[index].snapshot();
            if (roundTrip.seeded != state.seeded
                || roundTrip.seed_size != state.seed_size
                || roundTrip.i1 != state.i1 || roundTrip.i2 != state.i2
                || roundTrip.seed != state.seed || roundTrip.buffer != state.buffer
                || roundTrip.bytes_read != state.bytes_read)
            {
                error = "production RNG state did not round-trip exactly: " + name;
                return false;
            }
        }
        if (std::find(seen.begin(), seen.end(), false) != seen.end())
        {
            error = "candidate full-state restore is missing a supported global RNG stream";
            return false;
        }
        rngStreamsReady = true;
        return true;
    }

    const list_t& inventoryItems() const
    {
        return stat ? stat->inventory : inventory;
    }
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    AutomatiaDetachedConstructionFailurePoint failurePoint =
        AutomatiaDetachedConstructionFailurePoint::None;
#endif

    ~Impl()
    {
        destroy();
    }

    Impl(std::string mapIdentity, std::uint32_t firstEntityUid,
        std::uint32_t firstItemUid)
        : identity(std::move(mapIdentity)), nextEntityUid(firstEntityUid),
          nextItemUid(firstItemUid), firstItemUid(firstItemUid)
    {
        if (identity.empty() || nextEntityUid == 0
            || nextEntityUid > static_cast<std::uint32_t>(std::numeric_limits<Sint32>::max())
            || nextItemUid == 0)
        {
            throw std::invalid_argument("detached candidate identity/allocator is invalid");
        }
        map.entities = &entities;
        map.creatures = &creatures;
		map.worldUI = &worldUI;
		map.numLayers = MAPLAYERS;
		map.detachedCandidateOwned = true;
    }

    bool fail(AutomatiaDetachedConstructionFailurePoint point)
    {
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
        if (failurePoint == point)
        {
            failurePoint = AutomatiaDetachedConstructionFailurePoint::None;
            return true;
        }
#else
        (void)point;
#endif
        return false;
    }

    static bool failureThunk(void* context,
        AutomatiaDetachedConstructionFailurePoint point)
    {
        return context && static_cast<Impl*>(context)->fail(point);
    }

    EntityRegistrationContext registrationContext()
    {
        EntityRegistrationContext context;
        context.ownerMap = &map;
        context.entityList = &entities;
        context.creatureList = &creatures;
        context.nextEntityUid = &nextEntityUid;
        context.nextItemUid = &nextItemUid;
        context.failAt = &Impl::failureThunk;
        context.failureContext = this;
        return context;
    }

	void destroy() noexcept
	{
		// Keep the process-global legacy view bound to the displaced runtime
		// before candidate Entity child deconstructors release candidate Spells.
		// WorldState normally performs this as part of clear()/deactivation; this
		// final guard protects owner teardown from leaving global nodes pointing
		// into a dying candidate.
		if (channeledSpellListsPublished)
		{
			for (int slot = 0; slot < MAXPLAYERS; ++slot)
			{
				exchangeChanneledSpellListContents(
					channeledSpells[slot], channeledSpellLists[slot]);
				exchangeChanneledSpellListContents(
					channeledSpells[slot], displacedChanneledSpellLists[slot]);
			}
			channeledSpellListsPublished = false;
		}
		// Entity lookup is non-owning. Clear every candidate association before
		// destroying the Stat, including partially reconstructed candidates.
		for (node_t* node = entities.first; node; node = node->next)
		{
			auto* entity = static_cast<Entity*>(node->element);
			if (entity)
			{
				entity->clearDetachedCandidateStats();
				// Candidate visual-state ownership releases Light allocations. Entity
				// teardown must not try to subtract them from whichever map is active.
				entity->light = nullptr;
			}
		}
		player.reset();
		stat.reset();
        for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
        {
            additionalPlayers[slot].reset();
            additionalStats[slot].reset();
            additionalPlayerStates[slot] = AutomatiaEvidence::PlayerState{};
            additionalPlayerStateReady[slot] = false;
        }
        // Parent/child relationship nodes are non-owning and must be removed
        // before the Entity destructor sees any candidate object.
        for (node_t* node = entities.first; node; node = node->next)
        {
            auto* entity = static_cast<Entity*>(node->element);
            if (entity)
            {
                list_FreeAll(&entity->children);
                entity->mynode = nullptr;
                entity->myTileListNode = nullptr;
            }
        }
        map.entities_map.clear();
        list_FreeAll(&entities);
        list_FreeAll(&creatures);
		// Direct tooltip Entities use their primary node in this separate list,
		// unlike map Entities whose worldUI nodes are non-owning aliases removed
		// by Entity teardown above. Candidate destruction owns these proxies, so
		// detach their primary node before entityDeconstructor calls delete.
		for (node_t* node = worldUI.first; node; node = node->next)
		{
			auto* entity = static_cast<Entity*>(node->element);
			if (entity && entity->mynode == node)
			{
				entity->mynode = nullptr;
			}
		}
        list_FreeAll(&worldUI);
        list_FreeAll(&inventory);
        list_FreeAll(&equipment);
        for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
        {
            // Entity-owned Spell nodes are destroyed before these non-owning
            // per-slot aliases, so spellDeconstructor can safely unlink the
            // candidate sustain_node backlink during owner teardown.
            list_FreeAll(&channeledSpellLists[slot]);
            list_FreeAll(&displacedChanneledSpellLists[slot]);
        }
		playerState = AutomatiaEvidence::PlayerState{};
		playerStateReady = false;
		rngStreamsReady = false;
        AutomatiaWorldStateStorage::freeMapExclusionStorage(map);
        std::free(map.tiles);
        map.tiles = nullptr;
        geometryReady = false;
    }
};

CandidateMap::CandidateMap(const std::string& identity,
    const std::uint32_t firstEntityUid, const std::uint32_t firstItemUid)
	: impl(std::make_unique<Impl>(identity, firstEntityUid, firstItemUid))
{
}

CandidateMap::~CandidateMap() = default;

CandidateMap::CandidateMap(CandidateMap&&) noexcept = default;
CandidateMap& CandidateMap::operator=(CandidateMap&&) noexcept = default;

bool CandidateMap::initializeGeometry(const std::uint32_t width,
    const std::uint32_t height, std::string& error)
{
    error.clear();
    if (!impl || impl->geometryReady || width == 0 || height == 0
        || width > MAX_CANDIDATE_DIMENSION
        || height > MAX_CANDIDATE_DIMENSION)
    {
        error = "detached candidate geometry dimensions or lifecycle are invalid";
        return false;
    }
    const std::size_t values = static_cast<std::size_t>(width) * height * MAPLAYERS;
    if (values > MAX_CANDIDATE_TILE_VALUES
        || values > std::numeric_limits<std::size_t>::max() / sizeof(Sint32))
    {
        error = "detached candidate geometry exceeds its bounded allocation";
        return false;
    }
    if (impl->fail(AutomatiaDetachedConstructionFailurePoint::GeometryAllocation))
    {
        error = "injected detached geometry allocation failure";
        return false;
    }
    auto* tiles = static_cast<Sint32*>(std::calloc(values, sizeof(Sint32)));
    if (!tiles)
    {
        error = "unable to allocate detached candidate geometry";
        return false;
    }
    impl->map.tiles = tiles;
    impl->map.width = width;
    impl->map.height = height;
    impl->geometryReady = true;
    return true;
}

bool CandidateMap::restoreCoreGeometry(CoreMapGeometry geometry,
    std::string& error)
{
    error.clear();
    if (!impl || impl->geometryReady || impl->map.tiles
        || impl->map.width != 0 || impl->map.height != 0)
    {
        error = "core map geometry restore requires an empty detached candidate";
        return false;
    }
    if (geometry.width == 0 || geometry.height == 0
        || geometry.width > MAX_CANDIDATE_DIMENSION
        || geometry.height > MAX_CANDIDATE_DIMENSION
        || geometry.numLayers == 0 || geometry.numLayers > MAPLAYERS
        || geometry.name.size() >= sizeof(impl->map.name)
        || geometry.author.size() >= sizeof(impl->map.author)
        || geometry.filename.size() >= sizeof(impl->map.filename))
    {
        error = "core map geometry dimensions or identity exceed candidate bounds";
        return false;
    }
    const std::size_t tileCount = static_cast<std::size_t>(geometry.width)
        * geometry.height * MAPLAYERS;
    const std::size_t exclusionCount = static_cast<std::size_t>(geometry.width)
        * geometry.height;
    if (tileCount > MAX_CANDIDATE_TILE_VALUES
        || geometry.tiles.size() != tileCount
        || geometry.floors.empty()
        || geometry.floors.size() > MAX_PLAYABLE_FLOORS_PER_MAP
        || (geometry.hasTrapExclusions
            ? geometry.trapExclusions.size() != exclusionCount
            : !geometry.trapExclusions.empty())
        || (geometry.hasMonsterExclusions
            ? geometry.monsterExclusions.size() != exclusionCount
            : !geometry.monsterExclusions.empty())
        || (geometry.hasLootExclusions
            ? geometry.lootExclusions.size() != exclusionCount
            : !geometry.lootExclusions.empty()))
    {
        error = "core map geometry payload is incomplete or exceeds candidate bounds";
        return false;
    }
    auto validateAttributes = [tileCount](
        const std::unordered_map<std::int32_t, std::uint32_t>& attributes) {
        return std::all_of(attributes.begin(), attributes.end(),
            [tileCount](const auto& entry) {
                return entry.first >= 0
                    && static_cast<std::size_t>(entry.first) < tileCount;
            });
    };
    if (!validateAttributes(geometry.tileAttributes))
    {
        error = "core map tile attribute references geometry outside its bounds";
        return false;
    }

    PlayableFloorTable stagedFloors;
    stagedFloors.resetToDefault();
    bool defaultFloorCaptured = false;
    try
    {
        for (PlayableFloorData& floor : geometry.floors)
        {
            const bool hasExpectedTiles = floor.id == DEFAULT_PLAYABLE_FLOOR
                || floor.derivedFromMapLayers
                ? floor.tiles.empty() : floor.tiles.size() == tileCount;
            if (floor.id < 0
                || floor.id >= static_cast<PlayableFloorId>(MAX_PLAYABLE_FLOORS_PER_MAP)
                || !hasExpectedTiles || !validateAttributes(floor.tileAttributes))
            {
                error = "core map playable floor identity or tile ownership is invalid";
                return false;
            }
            if (floor.id == DEFAULT_PLAYABLE_FLOOR)
            {
                if (defaultFloorCaptured)
                {
                    error = "core map payload contains duplicate default floor identity";
                    return false;
                }
                stagedFloors.floors[0] = std::move(floor);
                defaultFloorCaptured = true;
            }
            else if (!stagedFloors.addFloor(std::move(floor)))
            {
                error = "core map payload contains a duplicate or unsupported floor";
                return false;
            }
        }
    }
    catch (const std::exception& exception)
    {
        error = std::string("could not prepare detached playable floors: ")
            + exception.what();
        return false;
    }
    if (!defaultFloorCaptured)
    {
        error = "core map payload omits the default playable floor";
        return false;
    }

    std::unordered_set<int> stagedLiquidSfxTiles;
    try
    {
        stagedLiquidSfxTiles.reserve(geometry.liquidSfxPlayedTiles.size());
        stagedLiquidSfxTiles.insert(geometry.liquidSfxPlayedTiles.begin(),
            geometry.liquidSfxPlayedTiles.end());
    }
    catch (const std::exception& exception)
    {
        error = std::string("could not prepare detached liquid-sound tile state: ")
            + exception.what();
        return false;
    }

    if (impl->fail(AutomatiaDetachedConstructionFailurePoint::GeometryAllocation))
    {
        error = "injected detached geometry allocation failure";
        return false;
    }
    using FreePtr = std::unique_ptr<void, decltype(&std::free)>;
    FreePtr tiles(std::calloc(tileCount, sizeof(Sint32)), &std::free);
    if (!tiles)
    {
        error = "unable to allocate restored detached map tiles";
        return false;
    }
    std::memcpy(tiles.get(), geometry.tiles.data(), tileCount * sizeof(Sint32));
    auto makeExclusions = [exclusionCount](const bool present,
        const std::vector<std::uint8_t>& values, std::string& error) -> FreePtr {
        if (!present) return FreePtr(nullptr, &std::free);
        auto* result = static_cast<bool*>(std::calloc(exclusionCount, sizeof(bool)));
        if (!result)
        {
            error = "unable to allocate restored detached exclusion bitmap";
            return FreePtr(nullptr, &std::free);
        }
        for (std::size_t index = 0; index < exclusionCount; ++index)
        {
            result[index] = values[index] != 0;
        }
        return FreePtr(result, &std::free);
    };
    FreePtr trap = makeExclusions(geometry.hasTrapExclusions,
        geometry.trapExclusions, error);
    if (geometry.hasTrapExclusions && !trap) return false;
    FreePtr monster = makeExclusions(geometry.hasMonsterExclusions,
        geometry.monsterExclusions, error);
    if (geometry.hasMonsterExclusions && !monster) return false;
    FreePtr loot = makeExclusions(geometry.hasLootExclusions,
        geometry.lootExclusions, error);
    if (geometry.hasLootExclusions && !loot) return false;

    // All allocations, container growth, and validation are complete. The
    // following publication is confined to this independently owned candidate.
    impl->map.width = geometry.width;
    impl->map.height = geometry.height;
    impl->map.skybox = geometry.skybox;
    impl->map.numLayers = geometry.numLayers;
    std::copy(geometry.flags.begin(), geometry.flags.end(),
        std::begin(impl->map.flags));
    std::memset(impl->map.name, 0, sizeof(impl->map.name));
    std::memset(impl->map.author, 0, sizeof(impl->map.author));
    std::memset(impl->map.filename, 0, sizeof(impl->map.filename));
    std::memcpy(impl->map.name, geometry.name.data(), geometry.name.size());
    std::memcpy(impl->map.author, geometry.author.data(), geometry.author.size());
    std::memcpy(impl->map.filename, geometry.filename.data(), geometry.filename.size());
    impl->map.tiles = static_cast<Sint32*>(tiles.release());
    impl->map.tileAttributes.swap(geometry.tileAttributes);
    impl->map.playableFloors.floors.swap(stagedFloors.floors);
    impl->map.playableFloors.floorIndices.swap(stagedFloors.floorIndices);
    impl->map.playableFloors.authoredLayerStackState = -1;
    impl->map.trapexcludelocations = static_cast<bool*>(trap.release());
    impl->map.monsterexcludelocations = static_cast<bool*>(monster.release());
    impl->map.lootexcludelocations = static_cast<bool*>(loot.release());
    impl->map.ambience.enabled = geometry.ambienceEnabled;
    impl->map.ambience.loop = geometry.ambienceLoop;
    impl->map.ambience.volume = geometry.ambienceVolume;
    impl->map.ambience.fadeInMilliseconds = geometry.ambienceFadeInMilliseconds;
    impl->map.ambience.fadeOutMilliseconds = geometry.ambienceFadeOutMilliseconds;
    std::memset(impl->map.ambience.resource, 0, sizeof(impl->map.ambience.resource));
    std::memcpy(impl->map.ambience.resource, geometry.ambienceResource.data(),
        geometry.ambienceResource.size());
    impl->map.ambientLight.enabled = geometry.ambientLightEnabled;
    impl->map.ambientLight.red = geometry.ambientLightRed;
    impl->map.ambientLight.green = geometry.ambientLightGreen;
    impl->map.ambientLight.blue = geometry.ambientLightBlue;
    impl->map.liquidSfxPlayedTiles.swap(stagedLiquidSfxTiles);
    impl->map.roomGroups = geometry.roomGroups;
    impl->map.proceduralRoom = geometry.proceduralRoom;
	impl->lightmapAccumulators = std::move(geometry.lightmapAccumulators);
    impl->geometryReady = true;
    return true;
}

bool CandidateMap::restoreRuntimeGraph(
    const AutomatiaBugCapsule::Json& payload,
    const std::string& expectedMapInstance,
    std::string& error)
{
    return restoreRuntimeGraph(payload, AutomatiaBugCapsule::Json{},
        expectedMapInstance, error);
}

bool CandidateMap::restoreRuntimeGraph(
    const AutomatiaBugCapsule::Json& payload,
    const AutomatiaBugCapsule::Json& fullRuntimeState,
    const std::string& expectedMapInstance,
    std::string& error)
{
    error.clear();
    if (!impl || expectedMapInstance.empty()
        || expectedMapInstance != impl->identity
        || impl->geometryReady || impl->map.tiles || impl->map.width != 0
        || impl->map.height != 0 || impl->entities.size != 0
        || impl->inventoryItems().size != 0 || impl->equipment.size != 0
        || !impl->map.entities_map.empty())
    {
        error = "integrated runtime graph restore requires an empty candidate with matching identity";
        return false;
    }
    if (!AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
        payload, expectedMapInstance, error))
    {
        return false;
    }
	AutomatiaEvidence::PlayerState stagedPlayerState;
	std::vector<AutomatiaEvidence::PlayerState> stagedPlayerStates;
	WorldInstanceIdentity playerIdentity;
	const bool hasPlayerState = fullRuntimeState.is_object();
	const std::uint32_t runtimeHashVersion = hasPlayerState
		? fullRuntimeState.value("hash_version", 0U) : 0U;
    if (payload.contains("player_bindings")
        && !payload["player_bindings"].empty() && !hasPlayerState)
    {
        error = "Player binding graph requires its versioned full runtime state";
        return false;
    }
    if (hasPlayerState)
    {
        const std::string mapFile = fullRuntimeState.value("map", std::string{});
        const std::size_t separator = expectedMapInstance.rfind('#');
        if (separator == std::string::npos
            || expectedMapInstance.find('#') != separator
            || !playerIdentity.set(mapFile, expectedMapInstance.substr(separator + 1))
            || playerIdentity.key() != expectedMapInstance)
        {
            error = "candidate Player checkpoint map instance is not a canonical file#instance key";
            return false;
        }
        const std::uint64_t tick = fullRuntimeState.value("tick", std::uint64_t{});
        if (!AutomatiaBugCapsule::parseFullRuntimePlayerSlotStates(
            fullRuntimeState, expectedMapInstance, tick, stagedPlayerStates, error))
        {
            return false;
        }
        const auto primaryPlayerState = std::find_if(stagedPlayerStates.begin(),
            stagedPlayerStates.end(), [&fullRuntimeState](const auto& playerState) {
                return playerState.slot == fullRuntimeState.at("player")
                    .at("slot").get<std::int32_t>();
            });
        if (primaryPlayerState == stagedPlayerStates.end())
        {
            error = "candidate Player roster omits its primary state projection";
            return false;
        }
        stagedPlayerState = *primaryPlayerState;
        if (fullRuntimeState.value("map", std::string{})
                != payload["map_geometry"].value("filename", std::string{})
            || stagedPlayerState.slot < 0
            || stagedPlayerState.slot >= MAXPLAYERS
            || payload["inventory"].value("owner_entity_uid", 0U)
                != stagedPlayerState.entityUid
            || !payload.contains("player_bindings")
            || !payload["player_bindings"].is_array())
        {
            error = "candidate Player state has an invalid slot, map, or binding manifest";
            return false;
        }
        if (!payload["player_bindings"].empty())
        {
            if (payload["player_bindings"].size() != stagedPlayerStates.size())
            {
                error = "candidate Player binding count disagrees with the captured slot roster";
                return false;
            }
            for (std::size_t index = 0; index < stagedPlayerStates.size(); ++index)
            {
                const auto& playerState = stagedPlayerStates[index];
                const auto& binding = payload["player_bindings"][index];
                if (binding.value("player_index", MAXPLAYERS)
                        != static_cast<std::uint32_t>(playerState.slot)
                    || binding.value("entity_uid", 0U) != playerState.entityUid
                    || binding.value("instance_id", std::string{})
                        != playerIdentity.instanceId
                    || binding.value("map_file", std::string{})
                        != playerIdentity.mapFile)
                {
                    error = "candidate Player binding does not match its canonical slot, Entity, or map identity";
                    return false;
                }
            }
        }
        std::unordered_set<std::uint32_t> rosterItemUids;
        for (const auto& playerState : stagedPlayerStates)
        {
            std::unordered_set<std::uint32_t> slotItemUids;
            std::unordered_map<std::uint32_t,
                const AutomatiaEvidence::InventoryState*> slotInventory;
            for (const auto& item : playerState.inventory)
            {
                if (item.uid == 0 || !slotItemUids.insert(item.uid).second)
                {
                    error = "candidate Player roster contains a duplicate inventory Item identity";
                    return false;
                }
                slotInventory.emplace(item.uid, &item);
            }
            for (const auto& item : playerState.equipment)
            {
                const auto inventoryItem = slotInventory.find(item.uid);
                if (inventoryItem != slotInventory.end())
                {
                    if (!candidateItemProjectionsMatch(*inventoryItem->second, item))
                    {
                        error = "candidate Player roster equipment alias disagrees with inventory state";
                        return false;
                    }
                }
                else if (item.uid == 0 || !slotItemUids.insert(item.uid).second)
                {
                    error = "candidate Player roster contains a duplicate equipment Item identity";
                    return false;
                }
            }
            for (const auto& item : playerState.runtimeStat.voidChestInventory)
            {
                if (item.uid == 0 || !slotItemUids.insert(item.uid).second)
                {
                    error = "candidate Player roster contains a duplicate void-chest Item identity";
                    return false;
                }
            }
            for (const auto& bag : playerState.runtimeStat.playerLootbags)
            {
                for (const auto& item : bag.items)
                {
                    if (item.uid == 0 || !slotItemUids.insert(item.uid).second)
                    {
                        error = "candidate Player roster contains a duplicate lootbag Item identity";
                        return false;
                    }
                }
            }
            for (const auto uid : slotItemUids)
            {
                if (!rosterItemUids.insert(uid).second)
                {
                    error = "candidate Player slots share an owned Item UID";
                    return false;
                }
            }
        }
    }

    try
    {
        CandidateMap staged(impl->identity, impl->nextEntityUid,
            impl->nextItemUid);
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
        staged.impl->failurePoint = impl->failurePoint;
        impl->failurePoint = AutomatiaDetachedConstructionFailurePoint::None;
#endif
        if (!AutomatiaRuntimeGraph::reconstructCoreMapGeometry(
            payload.at("map_geometry"), staged, error, expectedMapInstance))
        {
            return false;
        }
        auto registration = staged.impl->registrationContext();
        AutomatiaDetachedWorld::ScopedEntityRegistrationContext scope(registration);
        if (!AutomatiaRuntimeGraph::reconstructRegisteredObjectGraph(
            payload, expectedMapInstance, staged.impl->map,
            staged.impl->entities, staged.impl->inventory, error, nullptr, true))
        {
            return false;
        }

        // Schema 28 records pointer-free references from the heterogeneous
        // Entity::children list to per-slot Spell DTOs. Rebuild both the
        // spellDeconstructor owner node and the non-owning sustain alias in the
        // candidate's private channel list. Schema 27 remains readable only
        // when it contains no channelled Spell state.
        const std::uint32_t graphSchema = payload.value("schema_version", 0U);
        std::array<const AutomatiaEvidence::PlayerState*, MAXPLAYERS> stateBySlot{};
        std::array<std::vector<bool>, MAXPLAYERS> referencedSpellBySlot{};
        for (const auto& playerState : stagedPlayerStates)
        {
            if (playerState.slot < 0 || playerState.slot >= MAXPLAYERS)
            {
                error = "candidate channelled Spell DTO has an invalid Player slot";
                return false;
            }
            const std::size_t slot = static_cast<std::size_t>(playerState.slot);
            if (stateBySlot[slot])
            {
                error = "candidate channelled Spell DTO contains a duplicate Player slot";
                return false;
            }
            stateBySlot[slot] = &playerState;
            referencedSpellBySlot[slot].assign(
                playerState.runtimeStat.channeledSpells.size(), false);
        }
		struct ChannelSpellReference
		{
			std::size_t slot = 0;
			std::size_t spellIndex = 0;
			std::size_t childOrder = 0;
			std::uint32_t ownerUid = 0;
		};
		const auto spellReferenceKey = [](const std::size_t slot,
			const std::size_t spellIndex) {
			return (static_cast<std::uint64_t>(slot) << 32)
				| static_cast<std::uint64_t>(spellIndex);
		};
		std::vector<ChannelSpellReference> channelSpellReferences;
		std::unordered_map<std::uint64_t, ChannelSpellReference>
			channelSpellReferenceByKey;
        for (const auto& entityRecord : payload.at("entities"))
        {
            const std::uint32_t ownerUid = entityRecord.at("runtime_uid")
                .get<std::uint32_t>();
            if (graphSchema < 28U)
            {
                if (hasPlayerState)
                {
                    for (const auto& playerState : stagedPlayerStates)
                    {
                        if (!playerState.runtimeStat.channeledSpells.empty())
                        {
                            error = "legacy engine graph cannot restore channelled Spell DTOs without ordered owner references";
                            return false;
                        }
                    }
                }
                continue;
			}
			const auto& ownedSpellChildren = entityRecord.at("owned_spell_children");
			for (const auto& child : ownedSpellChildren)
            {
                if (!hasPlayerState)
                {
                    error = "Entity-owned channelled Spell references require full-state Player DTOs";
                    return false;
                }
                const std::size_t slot = child.at("slot").get<std::size_t>();
                const std::size_t spellIndex = child.at("spell_index").get<std::size_t>();
                const std::size_t childOrder = child.at("order").get<std::size_t>();
                if (slot >= MAXPLAYERS || !stateBySlot[slot]
                    || spellIndex >= referencedSpellBySlot[slot].size()
                    || referencedSpellBySlot[slot][spellIndex])
                {
                    error = "Entity-owned channelled Spell reference has no unique active Player DTO";
                    return false;
                }
				const auto& spellState = stateBySlot[slot]->runtimeStat
					.channeledSpells[spellIndex];
				if (spellState.casterUid != stateBySlot[slot]->entityUid)
				{
					error = "channelled Spell caster UID differs from its captured Player slot Entity";
					return false;
				}
				const std::string behavior = entityRecord.value(
					"behavior", std::string{});
				if (behavior == "magic_light_ball_flicker_on"
					|| behavior == "magic_light_ball_flicker_off")
				{
					const auto parentUid = entityRecord.at("parent_uid")
						.get<std::uint32_t>();
					const auto timer = entityRecord.at("skills")[12]
						.get<std::int32_t>();
					if (slot != 0 || stateBySlot[slot]->entityUid != parentUid
						|| stateBySlot[slot]->hp <= 0
						|| spellState.id != SPELL_LIGHT || !spellState.sustain
						|| spellState.magicstaff || spellState.channelDuration <= 0
						|| timer < 0 || timer > spellState.channelDuration)
					{
						error = "candidate actMagiclightBall channel Spell lacks its live slot-0 caster or sustained non-staff LIGHT state";
						return false;
					}
				}
				const auto ownerNode = staged.impl->map.entities_map.find(
                    static_cast<Sint32>(ownerUid));
                if (ownerNode == staged.impl->map.entities_map.end()
                    || !ownerNode->second || ownerNode->second->list != &staged.impl->entities
                    || !ownerNode->second->element)
                {
                    error = "channelled Spell owner UID does not resolve to a candidate Entity";
                    return false;
                }
				referencedSpellBySlot[slot][spellIndex] = true;
				const ChannelSpellReference reference{slot, spellIndex,
					childOrder, ownerUid};
				channelSpellReferences.push_back(reference);
				channelSpellReferenceByKey.emplace(
					spellReferenceKey(slot, spellIndex), reference);
            }
        }
        if (hasPlayerState)
        {
            for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
            {
                if (std::any_of(referencedSpellBySlot[slot].begin(),
                    referencedSpellBySlot[slot].end(),
                    [](const bool referenced) { return !referenced; }))
                {
                    error = "captured channelled Spell DTO lacks exactly one Entity child owner";
                    return false;
                }
				const list_t& aliases = staged.impl->channeledSpellLists[slot];
				if (aliases.first || aliases.last || aliases.size != 0)
				{
					error = "candidate channelled Spell alias list was not empty before reconstruction";
					return false;
				}
			}
        }
        std::sort(channelSpellReferences.begin(), channelSpellReferences.end(),
            [](const ChannelSpellReference& lhs, const ChannelSpellReference& rhs) {
                return lhs.slot != rhs.slot ? lhs.slot < rhs.slot
                    : lhs.spellIndex < rhs.spellIndex;
            });
        using CandidateSpellGuard = std::unique_ptr<spell_t,
            decltype(&spellDeconstructor)>;
        std::vector<CandidateSpellGuard> channelSpellOwners;
        channelSpellOwners.reserve(channelSpellReferences.size());
        std::unordered_map<std::uint64_t, spell_t*> channelSpellByReference;
        std::unordered_map<std::uint64_t, std::size_t> channelSpellOwnerIndex;
		for (const ChannelSpellReference& reference : channelSpellReferences)
        {
            const auto& spellState = stateBySlot[reference.slot]->runtimeStat
                .channeledSpells[reference.spellIndex];
            CandidateSpellGuard spell(restoreCandidateActiveSpell(
                spellState, error, true), &spellDeconstructor);
            if (!spell)
            {
                return false;
            }
            if (spell->caster != stateBySlot[reference.slot]->entityUid
                || !spell_isChanneled(spell.get()))
            {
                error = "reconstructed channelled Spell does not match its caster or production channel semantics";
                return false;
            }
            list_t& aliases = staged.impl->channeledSpellLists[reference.slot];
            node_t* const aliasNode = list_AddNodeLast(&aliases);
            if (!aliasNode)
            {
                error = "unable to allocate candidate private channelled Spell alias node";
                return false;
            }
            aliasNode->element = spell.get();
            aliasNode->size = sizeof(spell_t);
            aliasNode->deconstructor = &emptyDeconstructor;
            spell->sustain_node = aliasNode;
            const std::uint64_t key = spellReferenceKey(
                reference.slot, reference.spellIndex);
            channelSpellByReference.emplace(key, spell.get());
            channelSpellOwnerIndex.emplace(key, channelSpellOwners.size());
            channelSpellOwners.push_back(std::move(spell));
        }

        struct OrderedCandidateChild
        {
            std::size_t order = 0;
            Entity* entity = nullptr;
            std::uint64_t spellReference = 0;
        };
        for (const auto& entityRecord : payload.at("entities"))
        {
            const std::uint32_t ownerUid = entityRecord.at("runtime_uid")
                .get<std::uint32_t>();
            const auto ownerNode = staged.impl->map.entities_map.find(
                static_cast<Sint32>(ownerUid));
            if (ownerNode == staged.impl->map.entities_map.end()
                || !ownerNode->second || !ownerNode->second->element)
            {
                error = "candidate Entity child owner disappeared during Spell reconstruction";
                return false;
            }
            auto* const owner = static_cast<Entity*>(ownerNode->second->element);
            std::vector<OrderedCandidateChild> children;
			const auto& childUids = entityRecord.at("children");
			const auto& childOrders = entityRecord.contains("child_orders")
				? entityRecord.at("child_orders") : AutomatiaBugCapsule::Json{};
			const auto& ownedSpellChildren = entityRecord.contains("owned_spell_children")
				? entityRecord.at("owned_spell_children")
				: AutomatiaBugCapsule::Json::array();
			children.reserve(childUids.size()
				+ ownedSpellChildren.size());
            for (std::size_t index = 0; index < childUids.size(); ++index)
            {
                const std::size_t order = childOrders.is_array()
                    ? childOrders.at(index).get<std::size_t>() : index;
                const std::uint32_t childUid = childUids.at(index).get<std::uint32_t>();
                const auto childNode = staged.impl->map.entities_map.find(
                    static_cast<Sint32>(childUid));
                if (childNode == staged.impl->map.entities_map.end()
                    || !childNode->second || !childNode->second->element)
                {
                    error = "candidate Entity child UID does not resolve during ordered restoration";
                    return false;
                }
                children.push_back({order,
                    static_cast<Entity*>(childNode->second->element), 0});
            }
			if (graphSchema >= 28U)
			{
				for (const auto& child : ownedSpellChildren)
				{
					const std::size_t slot = child.at("slot").get<std::size_t>();
					const std::size_t spellIndex = child.at("spell_index").get<std::size_t>();
					const std::size_t order = child.at("order").get<std::size_t>();
					const std::uint64_t referenceKey = spellReferenceKey(slot, spellIndex);
					const auto reference = channelSpellReferenceByKey.find(referenceKey);
					if (reference == channelSpellReferenceByKey.end()
						|| reference->second.ownerUid != ownerUid
						|| reference->second.childOrder != order)
					{
						error = "ordered channelled Spell reference changed owner or child position during reconstruction";
						return false;
					}
					children.push_back({order, nullptr, referenceKey});
				}
			}
            std::sort(children.begin(), children.end(),
                [](const OrderedCandidateChild& lhs, const OrderedCandidateChild& rhs) {
                    return lhs.order < rhs.order;
                });
            list_FreeAll(&owner->children);
            for (const OrderedCandidateChild& child : children)
            {
                node_t* const node = list_AddNodeLast(&owner->children);
                if (!node)
                {
                    error = "unable to allocate ordered candidate Entity child node";
                    return false;
                }
                if (child.entity)
                {
                    node->element = child.entity;
                    node->size = sizeof(Entity*);
                    node->deconstructor = &emptyDeconstructor;
                    continue;
                }
                const auto spell = channelSpellByReference.find(child.spellReference);
                const auto spellOwner = channelSpellOwnerIndex.find(child.spellReference);
                if (spell == channelSpellByReference.end()
                    || spellOwner == channelSpellOwnerIndex.end()
                    || spellOwner->second >= channelSpellOwners.size()
                    || !channelSpellOwners[spellOwner->second])
                {
                    list_RemoveNode(node);
                    error = "ordered candidate Entity child has no uniquely owned channelled Spell";
                    return false;
                }
                node->element = spell->second;
                node->size = sizeof(spell_t);
                node->deconstructor = &spellDeconstructor;
                channelSpellOwners[spellOwner->second].release();
            }
        }
        if (std::any_of(channelSpellOwners.begin(), channelSpellOwners.end(),
            [](const CandidateSpellGuard& spell) { return static_cast<bool>(spell); }))
        {
            error = "candidate channelled Spell was not transferred to exactly one Entity child owner";
            return false;
        }

        if (hasPlayerState
            && !staged.impl->restoreRngStreams(
                fullRuntimeState.value("rng_streams",
                    AutomatiaBugCapsule::Json{}), error))
        {
            return false;
        }
        if (hasPlayerState)
        {
            AutomatiaEvidence::Snapshot rngSnapshot;
            for (std::size_t index = 0;
                index < Impl::supportedRngNames.size(); ++index)
            {
                const BaronyRNG::State state =
                    staged.impl->rngStreams[index].snapshot();
                AutomatiaEvidence::RngState stream;
                stream.name = Impl::supportedRngNames[index];
                stream.seeded = state.seeded;
                stream.seedSize = state.seed_size;
                stream.index1 = state.i1;
                stream.index2 = state.i2;
                stream.bytesRead = state.bytes_read;
                stream.seed = state.seed;
                stream.buffer = state.buffer;
                rngSnapshot.rng.push_back(std::move(stream));
            }
            for (node_t* node = staged.impl->entities.first; node; node = node->next)
            {
                auto* entity = static_cast<Entity*>(node->element);
                if (node->list != &staged.impl->entities || !entity || !entity->entity_rng)
                {
                    continue;
                }
                const BaronyRNG::State state = entity->entity_rng->snapshot();
                AutomatiaEvidence::RngState stream;
                stream.name = entity->persistentID != 0
                    ? "entity:persistent:" + std::to_string(entity->persistentID)
                    : "entity:runtime:" + std::to_string(entity->getUID());
                stream.seeded = state.seeded;
                stream.seedSize = state.seed_size;
                stream.index1 = state.i1;
                stream.index2 = state.i2;
                stream.bytesRead = state.bytes_read;
                stream.seed = state.seed;
                stream.buffer = state.buffer;
                rngSnapshot.rng.push_back(std::move(stream));
            }
            const auto hashes = AutomatiaEvidence::hashSnapshot(rngSnapshot);
            const auto expected = fullRuntimeState.at("canonical_hashes")
                .at("RNG").get<std::string>();
            const std::uint64_t expectedHash = std::stoull(expected.substr(2),
                nullptr, 16);
            const auto actual = hashes.categories.find("RNG");
            if (actual == hashes.categories.end()
                || actual->second != expectedHash)
            {
                error = "candidate-owned RNG streams do not match the captured canonical RNG hash";
                return false;
            }
        }
        if (hasPlayerState)
        {
            const auto playerEntityNode = staged.impl->map.entities_map.find(
                static_cast<Sint32>(stagedPlayerState.entityUid));
            if (playerEntityNode == staged.impl->map.entities_map.end()
                || !playerEntityNode->second
                || playerEntityNode->second->list != &staged.impl->entities)
            {
                error = "candidate Player runtime UID does not resolve to its owned Entity";
                return false;
            }
            auto* playerEntity = static_cast<Entity*>(
                playerEntityNode->second->element);
            if (!playerEntity
                || !staged.impl->map.playableFloors.hasFloor(
                    stagedPlayerState.playableFloor)
                || playerEntity->playableFloor != stagedPlayerState.playableFloor
                || playerEntity->structuralMapLayer()
                    != stagedPlayerState.authoredMapLayer
                || playerEntity->x != stagedPlayerState.x
                || playerEntity->y != stagedPlayerState.y
                || playerEntity->z != stagedPlayerState.z
                || playerEntity->yaw != stagedPlayerState.yaw
                || playerEntity->pitch != stagedPlayerState.pitch
                || playerEntity->roll != stagedPlayerState.roll
                || playerEntity->vel_x != stagedPlayerState.velocityX
                || playerEntity->vel_y != stagedPlayerState.velocityY
                || playerEntity->vel_z != stagedPlayerState.velocityZ)
            {
                error = "candidate Player state disagrees with its reconstructed Entity or floor ownership";
                return false;
            }

            std::unordered_map<std::uint32_t, const Item*> inventoryByUid;
            for (node_t* node = staged.impl->inventory.first; node; node = node->next)
            {
                const auto* item = static_cast<const Item*>(node->element);
                if (!item || !inventoryByUid.emplace(item->uid, item).second)
                {
                    error = "candidate Player inventory has missing or duplicate Item identity";
                    return false;
                }
            }
            if (inventoryByUid.size() != stagedPlayerState.inventory.size())
            {
                error = "candidate Player inventory does not match the reconstructed Item graph";
                return false;
            }
            for (const auto& projected : stagedPlayerState.inventory)
            {
                const auto found = inventoryByUid.find(projected.uid);
                if (found == inventoryByUid.end()
                    || static_cast<std::int32_t>(found->second->type) != projected.type
                    || static_cast<std::int32_t>(found->second->status) != projected.status
                    || found->second->beatitude != projected.beatitude
                    || found->second->count != projected.count
                    || !candidateItemMetadataMatches(*found->second, projected)
                    || found->second->appearance != projected.appearance
                    || found->second->x != projected.x || found->second->y != projected.y
                    || found->second->identified != projected.identified)
                {
                    error = "candidate Player inventory identity or canonical item state conflicts with the graph";
                    return false;
                }
            }
            std::unordered_set<std::uint32_t> allItemUids;
            std::unordered_set<std::uint32_t> hotbarItemUids;
            for (node_t* node = staged.impl->inventory.first; node; node = node->next)
            {
                const auto* item = static_cast<const Item*>(node->element);
                if (!item || !allItemUids.insert(item->uid).second)
                {
                    error = "candidate Player item graph has duplicate inventory identity";
                    return false;
                }
                hotbarItemUids.insert(item->uid);
            }
            for (const auto& projected : stagedPlayerState.equipment)
            {
                if (projected.uid == 0 || projected.count < 0)
                {
                    error = "candidate Player equipment has a duplicate or invalid Item identity";
                    return false;
                }
                hotbarItemUids.insert(projected.uid);
                const auto inventoryItem = std::find_if(
                    stagedPlayerState.inventory.begin(), stagedPlayerState.inventory.end(),
                    [&projected](const AutomatiaEvidence::InventoryState& item) {
                        return item.uid == projected.uid;
                    });
                if (inventoryItem != stagedPlayerState.inventory.end())
                {
                    if (!candidateItemProjectionsMatch(*inventoryItem, projected))
                    {
                        error = "candidate equipment alias disagrees with its inventory Item state";
                        return false;
                    }
                    continue;
                }
                if (!allItemUids.insert(projected.uid).second)
                {
                    error = "candidate Player equipment collides with another owned Item identity";
                    return false;
                }
                if (staged.impl->fail(
                    AutomatiaDetachedConstructionFailurePoint::ItemAllocation))
                {
                    error = "injected candidate equipment Item allocation failure";
                    return false;
                }
                void* storage = std::malloc(sizeof(Item));
                if (!storage)
                {
                    error = "unable to allocate candidate equipment Item";
                    return false;
                }
                auto* item = new (storage) Item{};
                item->uid = projected.uid;
                item->type = static_cast<ItemType>(projected.type);
                item->status = static_cast<Status>(projected.status);
                item->beatitude = static_cast<Sint16>(projected.beatitude);
                item->count = static_cast<Sint16>(projected.count);
                item->appearance = projected.appearance;
                item->identified = projected.identified;
                item->x = projected.x;
                item->y = projected.y;
                item->ownerUid = projected.ownerUid;
                item->interactNPCUid = projected.interactNpcUid;
                item->forcedPickupByPlayer = projected.forcedPickup;
                item->isDroppable = projected.droppable;
                item->playerSoldItemToShop = projected.soldToShop;
                item->itemHiddenFromShop = projected.hiddenFromShop;
                item->notifyIcon = projected.notifyIcon;
                item->spellNotifyIcon = projected.spellNotifyIcon;
                item->itemRequireTradingSkillInShop = projected.tradingSkillRequirement;
                item->itemSpecialShopConsumable = projected.specialShopConsumable;
                if (staged.impl->fail(
                    AutomatiaDetachedConstructionFailurePoint::ItemListInsertion))
                {
                    item->~Item();
                    std::free(storage);
                    error = "injected candidate equipment list insertion failure";
                    return false;
                }
                node_t* node = list_AddNodeLast(&staged.impl->equipment);
                if (!node)
                {
                    item->~Item();
                    std::free(storage);
                    error = "unable to allocate candidate equipment list node";
                    return false;
                }
                node->element = item;
                node->deconstructor = &freeCandidateItem;
                node->size = sizeof(Item);
                item->node = node;
            }
            for (const auto& projected : stagedPlayerState.runtimeStat.voidChestInventory)
            {
                if (projected.uid == 0 || !allItemUids.insert(projected.uid).second
                    || projected.count < 0)
                {
                    error = "candidate Player void-chest has a duplicate or invalid Item identity";
                    return false;
                }
                hotbarItemUids.insert(projected.uid);
            }
            for (const auto& lootbag : stagedPlayerState.runtimeStat.playerLootbags)
            {
                for (const auto& projected : lootbag.items)
                {
                    if (projected.uid == 0 || projected.count < 0
                        || !allItemUids.insert(projected.uid).second)
                    {
                        error = "candidate Player lootbag has a duplicate or invalid Item identity";
                        return false;
                    }
                }
            }
            if (!allItemUids.empty() && staged.impl->nextItemUid <= *std::max_element(
                allItemUids.begin(), allItemUids.end()))
            {
                error = "candidate Player item allocator collides with inventory or equipment identity";
                return false;
            }
            staged.impl->playerState = stagedPlayerState;
            staged.impl->playerStateReady = true;

            if (!playerEntity || playerEntityNode->second->list != &staged.impl->entities)
            {
                error = "production Player reconstruction cannot resolve its registered candidate Entity";
                return false;
            }

            staged.impl->stat = std::make_unique<Stat>(playerEntity->sprite,
                Stat::InitializationMode::DetachedCandidate);
            Stat& restoredStat = *staged.impl->stat;
            restoredStat.HP = stagedPlayerState.hp;
            restoredStat.MP = stagedPlayerState.mp;
            restoredStat.STR = stagedPlayerState.strength;
            restoredStat.DEX = stagedPlayerState.dexterity;
            restoredStat.CON = stagedPlayerState.constitution;
            restoredStat.INT = stagedPlayerState.intelligence;
            restoredStat.PER = stagedPlayerState.perception;
            restoredStat.CHR = stagedPlayerState.charisma;
            const auto& runtimeStat = stagedPlayerState.runtimeStat;
            if (!runtimeStat.complete
                || runtimeStat.miscFlags.size() != std::size(restoredStat.MISC_FLAGS)
                || runtimeStat.levelStatBonuses.size() != std::size(restoredStat.PLAYER_LVL_STAT_BONUS)
                || runtimeStat.levelStatTimers.size() != std::size(restoredStat.PLAYER_LVL_STAT_TIMER)
                || runtimeStat.proficiencies.size() != NUMPROFICIENCIES
                || runtimeStat.effectAccretionTimes.size() != NUMEFFECTS
                || runtimeStat.itemLastDegradeTicks.size() > NUMITEMS
                || !std::isfinite(runtimeStat.rangedAccuracy)
                || runtimeStat.rangedAccuracy < 0.0
                || runtimeStat.rangedAccuracy > 100.0
                || runtimeStat.name.size() >= sizeof(restoredStat.name)
                || runtimeStat.name.find('\0') != std::string::npos
                || runtimeStat.customDialogueId.size()
                    >= sizeof(restoredStat.customDialogueID)
                || runtimeStat.customDialogueId.find('\0') != std::string::npos)
            {
                error = "full runtime Player Stat state is incomplete or has incompatible array widths";
                return false;
            }
            if (runtimeStat.type < 0 || runtimeStat.type >= MAX_MONSTER
                || runtimeStat.sex < MALE || runtimeStat.sex > FEMALE)
            {
                error = "full runtime Player Stat identity is outside engine bounds";
                return false;
            }
            restoredStat.type = static_cast<Monster>(runtimeStat.type);
            restoredStat.sex = static_cast<sex_t>(runtimeStat.sex);
            restoredStat.stat_appearance = runtimeStat.appearance;
            std::memset(restoredStat.name, 0, sizeof(restoredStat.name));
            std::memcpy(restoredStat.name, runtimeStat.name.data(),
                runtimeStat.name.size());
            std::memset(restoredStat.customDialogueID, 0,
                sizeof(restoredStat.customDialogueID));
            std::memcpy(restoredStat.customDialogueID,
                runtimeStat.customDialogueId.data(),
                runtimeStat.customDialogueId.size());
            restoredStat.MAXHP = runtimeStat.maxHp;
            restoredStat.OLDHP = runtimeStat.oldHp;
            restoredStat.MAXMP = runtimeStat.maxMp;
            restoredStat.EXP = runtimeStat.experience;
            restoredStat.LVL = runtimeStat.level;
            restoredStat.GOLD = runtimeStat.gold;
            restoredStat.HUNGER = runtimeStat.hunger;
            restoredStat.RANDOM_STR = runtimeStat.randomAttributes[0];
            restoredStat.RANDOM_DEX = runtimeStat.randomAttributes[1];
            restoredStat.RANDOM_CON = runtimeStat.randomAttributes[2];
            restoredStat.RANDOM_INT = runtimeStat.randomAttributes[3];
            restoredStat.RANDOM_PER = runtimeStat.randomAttributes[4];
            restoredStat.RANDOM_CHR = runtimeStat.randomAttributes[5];
            restoredStat.RANDOM_MAXHP = runtimeStat.randomVitals[0];
            restoredStat.RANDOM_HP = runtimeStat.randomVitals[1];
            restoredStat.RANDOM_MAXMP = runtimeStat.randomVitals[2];
            restoredStat.RANDOM_MP = runtimeStat.randomVitals[3];
            restoredStat.RANDOM_LVL = runtimeStat.randomLevel;
            restoredStat.RANDOM_GOLD = runtimeStat.randomGold;
            std::copy(runtimeStat.miscFlags.begin(), runtimeStat.miscFlags.end(),
                std::begin(restoredStat.MISC_FLAGS));
            std::copy(runtimeStat.levelStatBonuses.begin(), runtimeStat.levelStatBonuses.end(),
                std::begin(restoredStat.PLAYER_LVL_STAT_BONUS));
            std::copy(runtimeStat.levelStatTimers.begin(), runtimeStat.levelStatTimers.end(),
                std::begin(restoredStat.PLAYER_LVL_STAT_TIMER));
            for (int skill = 0; skill < NUMPROFICIENCIES; ++skill)
            {
                restoredStat.setProficiencyUnsafe(skill, runtimeStat.proficiencies[skill]);
            }
            std::copy(runtimeStat.effectAccretionTimes.begin(), runtimeStat.effectAccretionTimes.end(),
                std::begin(restoredStat.EFFECTS_ACCRETION_TIME));
            restoredStat.defending = runtimeStat.defending;
            restoredStat.parrying = runtimeStat.parrying;
            restoredStat.monsterRangedAccuracy.lastTarget =
                runtimeStat.rangedAccuracyLastTarget;
            restoredStat.monsterRangedAccuracy.accuracy =
                static_cast<real_t>(runtimeStat.rangedAccuracy);
            restoredStat.monsterRangedAccuracy.lastTick =
                runtimeStat.rangedAccuracyLastTick;
            restoredStat.leader_uid = runtimeStat.leaderUid;
            restoredStat.poisonKiller = runtimeStat.poisonKillerUid;
            restoredStat.killer_uid = runtimeStat.killerUid;
            restoredStat.killer = static_cast<KilledBy>(runtimeStat.killerKind);
            restoredStat.killer_monster = static_cast<Monster>(runtimeStat.killerMonster);
            restoredStat.killer_item = static_cast<ItemType>(runtimeStat.killerItem);
            restoredStat.killer_name = runtimeStat.killerName;
            std::memset(restoredStat.obituary, 0, sizeof(restoredStat.obituary));
            std::memcpy(restoredStat.obituary, runtimeStat.obituary.data(),
                runtimeStat.obituary.size());
            restoredStat.monster_idlevar = runtimeStat.monsterIdleVar;
            for (const std::uint32_t followerUid : runtimeStat.followerUids)
            {
                node_t* const followerNode = list_AddNodeLast(&restoredStat.FOLLOWERS);
                if (!followerNode)
                {
                    error = "unable to allocate detached Player Stat follower list node";
                    return false;
                }
                followerNode->deconstructor = &defaultDeconstructor;
                auto* const ownedUid = static_cast<Uint32*>(std::malloc(sizeof(Uint32)));
                if (!ownedUid)
                {
                    list_RemoveNode(followerNode);
                    error = "unable to allocate detached Player Stat follower UID";
                    return false;
                }
                *ownedUid = followerUid;
                followerNode->element = ownedUid;
                followerNode->size = sizeof(Uint32);
            }
            restoredStat.itemLastDegradeTick.clear();
            for (const auto& entry : runtimeStat.itemLastDegradeTicks)
            {
                restoredStat.itemLastDegradeTick.emplace(
                    static_cast<ItemType>(entry.first), entry.second);
            }
            for (const auto& projected : runtimeStat.voidChestInventory)
            {
                if (staged.impl->fail(
                    AutomatiaDetachedConstructionFailurePoint::ItemAllocation))
                {
                    error = "injected candidate void-chest Item allocation failure";
                    return false;
                }
                void* storage = std::malloc(sizeof(Item));
                if (!storage)
                {
                    error = "unable to allocate candidate void-chest Item";
                    return false;
                }
                auto* item = new (storage) Item{};
                item->uid = projected.uid;
                item->type = static_cast<ItemType>(projected.type);
                item->status = static_cast<Status>(projected.status);
                item->beatitude = static_cast<Sint16>(projected.beatitude);
                item->count = static_cast<Sint16>(projected.count);
                item->appearance = projected.appearance;
                item->identified = projected.identified;
                item->x = projected.x;
                item->y = projected.y;
                item->ownerUid = projected.ownerUid;
                item->interactNPCUid = projected.interactNpcUid;
                item->forcedPickupByPlayer = projected.forcedPickup;
                item->isDroppable = projected.droppable;
                item->playerSoldItemToShop = projected.soldToShop;
                item->itemHiddenFromShop = projected.hiddenFromShop;
                item->notifyIcon = projected.notifyIcon;
                item->spellNotifyIcon = projected.spellNotifyIcon;
                item->itemRequireTradingSkillInShop = projected.tradingSkillRequirement;
                item->itemSpecialShopConsumable = projected.specialShopConsumable;
                if (staged.impl->fail(
                    AutomatiaDetachedConstructionFailurePoint::ItemListInsertion))
                {
                    item->~Item();
                    std::free(storage);
                    error = "injected candidate void-chest list insertion failure";
                    return false;
                }
                node_t* node = list_AddNodeLast(&restoredStat.void_chest_inventory);
                if (!node)
                {
                    item->~Item();
                    std::free(storage);
                    error = "unable to allocate candidate void-chest list node";
                    return false;
                }
                node->element = item;
                node->deconstructor = &freeCandidateItem;
                node->size = sizeof(Item);
                item->node = node;
            }
            for (const auto& projectedLootbag : runtimeStat.playerLootbags)
            {
                Stat::Lootbag_t restoredLootbag;
                restoredLootbag.spawn_x = projectedLootbag.spawnX;
                restoredLootbag.spawn_y = projectedLootbag.spawnY;
                restoredLootbag.spawnedOnGround = projectedLootbag.spawnedOnGround;
                restoredLootbag.looted = projectedLootbag.looted;
                restoredLootbag.items.reserve(projectedLootbag.items.size());
                for (const auto& projectedItem : projectedLootbag.items)
                {
                    restoredLootbag.items.push_back(candidateItemValue(projectedItem));
                }
                const auto inserted = restoredStat.player_lootbags.emplace(
                    projectedLootbag.key, std::move(restoredLootbag));
                if (!inserted.second)
                {
                    error = "candidate Player Stat lootbag map contains a duplicate key";
                    return false;
                }
            }
            restoredStat.attributes = runtimeStat.attributes;
            if (stagedPlayerState.effects.size() != NUMEFFECTS
                || stagedPlayerState.effectTimers.size() != NUMEFFECTS)
            {
                error = "production Stat reconstruction requires complete effect and timer arrays";
                return false;
            }
            for (int effect = 0; effect < NUMEFFECTS; ++effect)
            {
                if (stagedPlayerState.effects[effect] < 0
                    || stagedPlayerState.effects[effect] > UINT8_MAX)
                {
                    error = "production Stat effect value is outside engine bounds";
                    return false;
                }
                restoredStat.setEffectValueUnsafe(effect,
                    static_cast<Uint8>(stagedPlayerState.effects[effect]));
                restoredStat.EFFECTS_TIMERS[effect] = stagedPlayerState.effectTimers[effect];
            }
            if (!restoreStatActiveSpells(restoredStat, runtimeStat, error))
            {
                return false;
            }

            // Transfer the already-built production Item nodes without creating
            // new identities or allocating. The Stat becomes the actual owner
            // of the player's inventory list.
            list_t& sourceInventory = staged.impl->inventory;
            if (restoredStat.inventory.first || restoredStat.inventory.last
                || restoredStat.inventory.size)
            {
                error = "detached production Stat unexpectedly has pre-existing inventory";
                return false;
            }
            restoredStat.inventory = sourceInventory;
            for (node_t* node = restoredStat.inventory.first; node; node = node->next)
            {
                node->list = &restoredStat.inventory;
            }
            sourceInventory = {};

            const auto equipmentItem = [&staged, &restoredStat](const std::string& slotName) -> Item* {
                const auto found = std::find(staged.impl->playerState.equipmentSlots.begin(),
                    staged.impl->playerState.equipmentSlots.end(), slotName);
                if (found == staged.impl->playerState.equipmentSlots.end()) return nullptr;
                const std::size_t index = static_cast<std::size_t>(
                    std::distance(staged.impl->playerState.equipmentSlots.begin(), found));
                const std::uint32_t uid = staged.impl->playerState.equipment[index].uid;
                for (node_t* node = staged.impl->equipment.first; node; node = node->next)
                {
                    auto* item = static_cast<Item*>(node->element);
                    if (item && item->uid == uid) return item;
                }
                for (node_t* node = restoredStat.inventory.first; node; node = node->next)
                {
                    auto* item = static_cast<Item*>(node->element);
                    if (item && item->uid == uid) return item;
                }
                return nullptr;
            };
            for (const std::string& slotName : stagedPlayerState.equipmentSlots)
            {
                Item* item = equipmentItem(slotName);
                if (!item)
                {
                    error = "production Stat equipment slot has no matching candidate Item";
                    return false;
                }
                if (slotName == "helmet") restoredStat.helmet = item;
                else if (slotName == "breastplate") restoredStat.breastplate = item;
                else if (slotName == "gloves") restoredStat.gloves = item;
                else if (slotName == "shoes") restoredStat.shoes = item;
                else if (slotName == "shield") restoredStat.shield = item;
                else if (slotName == "weapon") restoredStat.weapon = item;
                else if (slotName == "cloak") restoredStat.cloak = item;
                else if (slotName == "amulet") restoredStat.amulet = item;
                else if (slotName == "ring") restoredStat.ring = item;
                else if (slotName == "mask") restoredStat.mask = item;
                else
                {
                    error = "production Stat equipment slot is unsupported";
                    return false;
                }
            }

            staged.impl->player = std::make_unique<Player>(
                stagedPlayerState.slot, false, Player::DetachedCandidateTag{});
			if (!staged.impl->player->attachDetachedCandidateEntity(playerEntity)
				|| !staged.impl->player->setWorldInstance(
					playerIdentity.mapFile, playerIdentity.instanceId))
			{
				error = "production Player rejected its validated candidate Entity or map binding";
				return false;
			}
		const auto& playerBindings = payload.at("player_bindings");
		const auto primaryBinding = std::find_if(playerBindings.begin(),
			playerBindings.end(), [&stagedPlayerState](const auto& binding) {
				return binding.value("player_index", MAXPLAYERS)
					== static_cast<std::uint32_t>(stagedPlayerState.slot);
			});
		if (primaryBinding == playerBindings.end())
		{
			error = "candidate primary Player has no matching engine binding record";
			return false;
		}
		staged.impl->player->worldInstance.revision =
			primaryBinding->at("world_revision").get<std::uint64_t>();
		staged.impl->player->was_connected_to_game =
			primaryBinding->at("connected").get<bool>();
		staged.impl->player->bSplitscreen =
			primaryBinding->at("splitscreen").get<bool>();
			if (!playerEntity->bindDetachedCandidateStats(&restoredStat,
				stagedPlayerState.slot, &staged.impl->map))
			{
				error = "candidate Entity rejected its validated candidate-owned Stat binding";
				return false;
			}
		if (graphSchema >= 33U
			&& !AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
				*staged.impl->player,
				primaryBinding->at("hud_callback_state"),
				staged.impl->map,
				staged.impl->stagedHudCameras[static_cast<std::size_t>(
					stagedPlayerState.slot)], error))
		{
			error = "candidate primary Player HUD callback restore failed: " + error;
			return false;
		}
            staged.impl->player->player_last_x = stagedPlayerState.playerLastX;
            staged.impl->player->player_last_y = stagedPlayerState.playerLastY;
            if (runtimeHashVersion >= 4)
            {
                if (!validatePlayerSpellMechanicsState(
                    stagedPlayerState.spellMechanics, error))
                {
                    return false;
                }
                restorePlayerSpellMechanics(stagedPlayerState.spellMechanics,
                    *staged.impl->player);
            }
            if (runtimeHashVersion >= 5)
            {
                if (!validatePlayerCompendiumProgressState(
                    stagedPlayerState.compendiumProgress, error))
                {
                    return false;
                }
                restorePlayerCompendiumProgress(stagedPlayerState.compendiumProgress,
                    *staged.impl->player);
            }
            staged.impl->player->shootmode = stagedPlayerState.shootMode;
            staged.impl->player->bControlEnabled = stagedPlayerState.controlEnabled;
            staged.impl->player->movement.restoreRuntimeState({
                static_cast<real_t>(stagedPlayerState.movementQuickTurnRotation),
                stagedPlayerState.movementQuickTurnStartTicks,
                stagedPlayerState.movementDoingQuickTurn});
            staged.impl->player->settings.quickTurnDirection =
                stagedPlayerState.quickTurnDirection;
            staged.impl->player->settings.quickTurnSpeed =
                static_cast<real_t>(stagedPlayerState.quickTurnSpeed);
            auto& hotbar = staged.impl->player->hotbar;
            if (stagedPlayerState.normalHotbarItemUids.size() != NUM_HOTBAR_SLOTS
                || stagedPlayerState.magicHotbarItemUids.size() != NUM_HOTBAR_SLOTS
                || stagedPlayerState.alternateHotbarItemUids.size()
                    != NUM_HOTBAR_ALTERNATES
                || stagedPlayerState.selectedHotbar < 0
                || stagedPlayerState.selectedHotbar >= NUM_HOTBAR_SLOTS)
            {
                error = "production Player reconstruction requires complete hotbar arrays";
                return false;
            }
            const auto hotbarReferenceValid = [&hotbarItemUids](std::uint32_t uid) {
                return uid == 0 || hotbarItemUids.find(uid) != hotbarItemUids.end();
            };
            for (const std::uint32_t uid : stagedPlayerState.normalHotbarItemUids)
            {
                if (!hotbarReferenceValid(uid))
                {
                    error = "production Player normal hotbar references an unowned Item UID";
                    return false;
                }
            }
            for (const std::uint32_t uid : stagedPlayerState.magicHotbarItemUids)
            {
                if (!hotbarReferenceValid(uid))
                {
                    error = "production Player magic hotbar references an unowned Item UID";
                    return false;
                }
            }
            for (std::size_t slot = 0; slot < NUM_HOTBAR_SLOTS; ++slot)
            {
                hotbar.normalSlots()[slot].item = stagedPlayerState.normalHotbarItemUids[slot];
                hotbar.magicSlots()[slot].item = stagedPlayerState.magicHotbarItemUids[slot];
                for (std::size_t alternate = 0; alternate < NUM_HOTBAR_ALTERNATES; ++alternate)
                {
                    if (stagedPlayerState.alternateHotbarItemUids[alternate].size()
                        != NUM_HOTBAR_SLOTS)
                    {
                        error = "production Player alternate hotbar is incomplete";
                        return false;
                    }
                    if (!hotbarReferenceValid(
                        stagedPlayerState.alternateHotbarItemUids[alternate][slot]))
                    {
                        error = "production Player alternate hotbar references an unowned Item UID";
                        return false;
                    }
                    hotbar.slotsAlternate(static_cast<int>(alternate))[slot].item =
                        stagedPlayerState.alternateHotbarItemUids[alternate][slot];
                }
            }
            hotbar.normalHotbarSelectedSlot = stagedPlayerState.normalHotbarSelectedSlot;
            hotbar.magicHotbarSelectedSlot = stagedPlayerState.magicHotbarSelectedSlot;
            hotbar.magicHotbarActive = stagedPlayerState.magicHotbarActive;
            hotbar.magicHotbarToggleLatched = stagedPlayerState.magicHotbarToggleLatched;

            AutomatiaEvidence::PlayerState actualPlayerState;
            const std::size_t primarySlot = static_cast<std::size_t>(
                stagedPlayerState.slot);
            if (!captureCandidatePlayerProjection(*staged.impl->player,
                *staged.impl->stat, actualPlayerState, error, false,
                &staged.impl->channeledSpellLists[primarySlot]))
            {
                return false;
            }
            const auto lootbagProjectionMatches = [&]() {
                const auto& expectedLootbags = stagedPlayerState.runtimeStat.playerLootbags;
                const auto& actualLootbags = actualPlayerState.runtimeStat.playerLootbags;
                if (actualLootbags.size() != expectedLootbags.size()) return false;
                for (std::size_t bagIndex = 0; bagIndex < expectedLootbags.size(); ++bagIndex)
                {
                    const auto& expectedBag = expectedLootbags[bagIndex];
                    const auto& actualBag = actualLootbags[bagIndex];
                    if (actualBag.key != expectedBag.key
                        || actualBag.spawnX != expectedBag.spawnX
                        || actualBag.spawnY != expectedBag.spawnY
                        || actualBag.spawnedOnGround != expectedBag.spawnedOnGround
                        || actualBag.looted != expectedBag.looted
                        || actualBag.items.size() != expectedBag.items.size())
                    {
                        return false;
                    }
                    for (std::size_t itemIndex = 0;
                        itemIndex < expectedBag.items.size(); ++itemIndex)
                    {
                        const auto& expectedItem = expectedBag.items[itemIndex];
                        const auto& actualItem = actualBag.items[itemIndex];
                        if (actualItem.uid != expectedItem.uid
                            || actualItem.type != expectedItem.type
                            || actualItem.status != expectedItem.status
                            || actualItem.beatitude != expectedItem.beatitude
                            || actualItem.count != expectedItem.count
                            || actualItem.appearance != expectedItem.appearance
                            || actualItem.x != expectedItem.x || actualItem.y != expectedItem.y
                            || actualItem.identified != expectedItem.identified
                            || actualItem.ownerUid != expectedItem.ownerUid
                            || actualItem.interactNpcUid != expectedItem.interactNpcUid
                            || actualItem.forcedPickup != expectedItem.forcedPickup
                            || actualItem.droppable != expectedItem.droppable
                            || actualItem.soldToShop != expectedItem.soldToShop
                            || actualItem.hiddenFromShop != expectedItem.hiddenFromShop
                            || actualItem.notifyIcon != expectedItem.notifyIcon
                            || actualItem.spellNotifyIcon != expectedItem.spellNotifyIcon
                            || actualItem.tradingSkillRequirement
                                != expectedItem.tradingSkillRequirement
                            || actualItem.specialShopConsumable
                                != expectedItem.specialShopConsumable)
                        {
                            return false;
                        }
                    }
                }
                return true;
            };
            if (actualPlayerState.slot != stagedPlayerState.slot
                || actualPlayerState.entityUid != stagedPlayerState.entityUid
                || actualPlayerState.playableFloor != stagedPlayerState.playableFloor
                || actualPlayerState.authoredMapLayer != stagedPlayerState.authoredMapLayer
                || actualPlayerState.selectedHotbar != stagedPlayerState.selectedHotbar
                || actualPlayerState.normalHotbarSelectedSlot
                    != stagedPlayerState.normalHotbarSelectedSlot
                || actualPlayerState.magicHotbarSelectedSlot
                    != stagedPlayerState.magicHotbarSelectedSlot
                || actualPlayerState.magicHotbarActive
                    != stagedPlayerState.magicHotbarActive
                || actualPlayerState.magicHotbarToggleLatched
                    != stagedPlayerState.magicHotbarToggleLatched
                || actualPlayerState.shootMode != stagedPlayerState.shootMode
                || actualPlayerState.movementQuickTurnRotation
                    != stagedPlayerState.movementQuickTurnRotation
                || actualPlayerState.movementQuickTurnStartTicks
                    != stagedPlayerState.movementQuickTurnStartTicks
                || actualPlayerState.movementDoingQuickTurn
                    != stagedPlayerState.movementDoingQuickTurn
                || actualPlayerState.quickTurnDirection
                    != stagedPlayerState.quickTurnDirection
                || actualPlayerState.quickTurnSpeed != stagedPlayerState.quickTurnSpeed
                || actualPlayerState.normalHotbarItemUids
                    != stagedPlayerState.normalHotbarItemUids
                || actualPlayerState.magicHotbarItemUids
                    != stagedPlayerState.magicHotbarItemUids
				|| actualPlayerState.alternateHotbarItemUids
					!= stagedPlayerState.alternateHotbarItemUids
				|| actualPlayerState.runtimeStat.rangedAccuracyLastTarget
					!= stagedPlayerState.runtimeStat.rangedAccuracyLastTarget
				|| actualPlayerState.runtimeStat.rangedAccuracy
					!= stagedPlayerState.runtimeStat.rangedAccuracy
				|| actualPlayerState.runtimeStat.rangedAccuracyLastTick
					!= stagedPlayerState.runtimeStat.rangedAccuracyLastTick
				|| !activeSpellListsMatch(actualPlayerState.runtimeStat.channeledSpells,
					stagedPlayerState.runtimeStat.channeledSpells)
				|| !lootbagProjectionMatches())
            {
                error = "actual production Player/Stat projection differs from validated checkpoint references";
                return false;
            }
            AutomatiaEvidence::Snapshot playerSnapshot;
            playerSnapshot.player = actualPlayerState;
            const auto candidateHashes = AutomatiaEvidence::hashSnapshot(
                playerSnapshot, runtimeHashVersion);
            const AutomatiaBugCapsule::Json* playerCanonicalHashes =
                &fullRuntimeState.at("canonical_hashes");
            if (!fullRuntimeState.at("player_slots").empty())
            {
                const auto primarySlotRecord = std::find_if(
                    fullRuntimeState.at("player_slots").begin(),
                    fullRuntimeState.at("player_slots").end(),
                    [&stagedPlayerState](const auto& slotRecord) {
                        return slotRecord.at("slot").get<std::int32_t>()
                            == stagedPlayerState.slot;
                    });
                if (primarySlotRecord == fullRuntimeState.at("player_slots").end())
                {
                    error = "candidate Player lacks its serialized per-slot canonical hashes";
                    return false;
                }
                playerCanonicalHashes = &primarySlotRecord->at("canonical_hashes");
            }
            for (const char* category : {"PLAYER", "INVENTORY", "PLAYER_RUNTIME"})
            {
                if (!playerCanonicalHashes->contains(category)) continue;
                const std::string encoded = playerCanonicalHashes->at(category)
                    .get<std::string>();
                const std::uint64_t expectedHash = std::stoull(encoded.substr(2),
                    nullptr, 16);
                const auto candidateHash = candidateHashes.categories.find(category);
                if (candidateHash == candidateHashes.categories.end()
                    || candidateHash->second != expectedHash)
                {
                    error = std::string("candidate Player canonical ") + category
                        + " hash does not match the captured full runtime state";
                    return false;
                }
            }
        }
        if (hasPlayerState)
        {
            for (std::size_t index = 0; index < stagedPlayerStates.size(); ++index)
            {
                const auto& playerState = stagedPlayerStates[index];
                if (playerState.slot == stagedPlayerState.slot) continue;
                const auto entityNode = staged.impl->map.entities_map.find(
                    static_cast<Sint32>(playerState.entityUid));
                if (entityNode == staged.impl->map.entities_map.end()
                    || !entityNode->second
                    || entityNode->second->list != &staged.impl->entities
                    || !entityNode->second->element)
                {
                    error = "additional Player runtime UID does not resolve to its owned candidate Entity";
                    return false;
                }
                auto* playerEntity = static_cast<Entity*>(entityNode->second->element);
                if (!playerEntity || playerEntity->behavior != &actPlayer
                    || playerEntity->skill[2] != playerState.slot
                    || !staged.impl->map.playableFloors.hasFloor(
                        playerState.playableFloor)
                    || playerEntity->playableFloor != playerState.playableFloor
                    || playerEntity->structuralMapLayer()
                        != playerState.authoredMapLayer
                    || playerEntity->x != playerState.x
                    || playerEntity->y != playerState.y
                    || playerEntity->z != playerState.z
                    || playerEntity->yaw != playerState.yaw
                    || playerEntity->pitch != playerState.pitch
                    || playerEntity->roll != playerState.roll
                    || playerEntity->vel_x != playerState.velocityX
                    || playerEntity->vel_y != playerState.velocityY
                    || playerEntity->vel_z != playerState.velocityZ)
                {
                    error = "additional Player state disagrees with its reconstructed Entity or floor ownership";
                    return false;
                }
                const auto encodedBinding = std::find_if(
                    payload.at("player_bindings").begin(),
                    payload.at("player_bindings").end(),
                    [&playerState](const auto& binding) {
                        return binding.value("player_index", MAXPLAYERS)
                            == static_cast<std::uint32_t>(playerState.slot);
                    });
                if (encodedBinding == payload.at("player_bindings").end())
                {
                    error = "additional Player slot has no captured engine binding record";
                    return false;
                }
                const std::size_t slot = static_cast<std::size_t>(playerState.slot);
                staged.impl->additionalStats[slot] = std::make_unique<Stat>(
                    playerEntity->sprite, Stat::InitializationMode::DetachedCandidate);
                staged.impl->additionalPlayers[slot] = std::make_unique<Player>(
                    playerState.slot, false, Player::DetachedCandidateTag{});
				if (!restoreAdditionalPlayerProjection(
					*staged.impl->additionalPlayers[slot],
                    *staged.impl->additionalStats[slot], *playerEntity,
                    playerState, fullRuntimeState.at("player_slots").at(index),
                    *encodedBinding, playerIdentity, staged.impl->map,
                    staged.impl->equipment, staged.impl->channeledSpellLists[slot],
                    runtimeHashVersion, error))
				{
					return false;
				}
				if (graphSchema >= 33U
					&& !AutomatiaRuntimeGraph::restorePlayerHudCallbackState(
						*staged.impl->additionalPlayers[slot],
						encodedBinding->at("hud_callback_state"),
						staged.impl->map,
						staged.impl->stagedHudCameras[slot], error))
				{
					error = "candidate additional Player HUD callback restore failed: "
						+ error;
					return false;
				}
				staged.impl->additionalPlayerStates[slot] = playerState;
                staged.impl->additionalPlayerStateReady[slot] = true;
            }
        }
        // Runtime Light fields are reconstructed only after the candidate map
        // and its own lightmaps/list have been installed as the active production
        // context. Keep the validated pointer-free DTOs now, while confirming
        // each owner resolves to exactly one candidate Entity.
		staged.impl->runtimeLightDescriptors.clear();
		std::unordered_set<std::uint32_t> runtimeLightOwnerUids;
		if (graphSchema >= 29U)
		{
			staged.impl->runtimeLightDescriptors.reserve(payload.at("entities").size());
			std::uint64_t fallbackLightListOrder = 0;
			for (const auto& entityRecord : payload.at("entities"))
			{
				const auto& lightRecord = entityRecord.at("runtime_light");
				if (lightRecord.is_null()) continue;
				const std::uint32_t ownerUid = lightRecord.at("owner_uid")
					.get<std::uint32_t>();
				const auto ownerNode = staged.impl->map.entities_map.find(
					static_cast<Sint32>(ownerUid));
				if (!runtimeLightOwnerUids.insert(ownerUid).second
					|| ownerNode == staged.impl->map.entities_map.end()
					|| !ownerNode->second
					|| ownerNode->second->list != &staged.impl->entities
					|| !ownerNode->second->element)
				{
					error = "runtime Light DTO has no unique reconstructed candidate Entity owner";
					return false;
				}
				auto* const owner = static_cast<Entity*>(ownerNode->second->element);
				if (!owner || owner->getUID() != ownerUid || owner->light)
				{
					error = "runtime Light DTO owner identity is invalid or already has a native Light pointer";
					return false;
				}
				const auto x = lightRecord.at("x").get<std::int64_t>();
				const auto y = lightRecord.at("y").get<std::int64_t>();
				const auto floor = lightRecord.at("playable_floor").get<std::int64_t>();
				if (x < 0 || y < 0 || x >= staged.impl->map.width
					|| y >= staged.impl->map.height
					|| !staged.impl->map.playableFloors.hasFloor(
						static_cast<PlayableFloorId>(floor)))
				{
					error = "runtime Light DTO is outside candidate map geometry or floor ownership";
					return false;
				}
				const std::uint64_t lightListOrder = graphSchema >= 40U
					? lightRecord.at("light_list_order").get<std::uint64_t>()
					: fallbackLightListOrder;
				AutomatiaBugCapsule::Json descriptorValue = lightRecord;
				if (graphSchema < 40U)
				{
					descriptorValue["light_list_order"] = lightListOrder;
				}
				staged.impl->runtimeLightDescriptors.push_back(
					{ownerUid, lightListOrder, std::move(descriptorValue)});
				++fallbackLightListOrder;
			}
			std::stable_sort(staged.impl->runtimeLightDescriptors.begin(),
				staged.impl->runtimeLightDescriptors.end(),
				[](const auto& first, const auto& second) {
					return first.lightListOrder < second.lightListOrder;
				});
		}

        if (!staged.validate(error))
        {
            return false;
        }

        // Re-capture the reconstructed native graph while it is still isolated.
        // This checks the full serialized Entity fields (including age, skills,
        // flags, parent/child links and registration order), map geometry, item
        // identity, and allocator cursors rather than relying only on a few
        // Player/Stat category hashes. Player slot publication is intentionally
        // excluded because the restored Player is not yet installed in globals.
        AutomatiaRuntimeGraph::Json reconstructedGraph;
        const std::uint32_t inventoryOwnerUid = payload.at("inventory")
            .at("owner_entity_uid").get<std::uint32_t>();
        std::vector<const Player*> isolatedPlayerBindings;
        for (const std::int32_t slot : staged.playerSlots())
        {
            const Player* const player = staged.productionPlayer(slot);
            if (!player)
            {
                error = "reconstructed candidate roster has a missing production Player";
                return false;
            }
            isolatedPlayerBindings.push_back(player);
        }
		std::vector<const list_t*> isolatedChannelSpellLists;
		isolatedChannelSpellLists.reserve(MAXPLAYERS);
		for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
		{
			isolatedChannelSpellLists.push_back(
				&staged.impl->channeledSpellLists[slot]);
		}
		std::vector<AutomatiaRuntimeGraph::DeferredRuntimeLightDescriptor>
			deferredRuntimeLights;
		deferredRuntimeLights.reserve(
			staged.impl->runtimeLightDescriptors.size());
		for (const auto& descriptor : staged.impl->runtimeLightDescriptors)
		{
			deferredRuntimeLights.push_back(
				{descriptor.ownerUid, descriptor.value});
		}
		std::vector<const cameravars_t*> isolatedPlayerCameras(MAXPLAYERS);
		for (const std::int32_t slot : staged.playerSlots())
		{
			isolatedPlayerCameras[static_cast<std::size_t>(slot)] =
				&staged.impl->stagedHudCameras[static_cast<std::size_t>(slot)];
		}
		if (!AutomatiaRuntimeGraph::captureRegisteredObjectGraph(
				staged.impl->map, expectedMapInstance,
				staged.impl->inventoryItems(), inventoryOwnerUid,
				staged.impl->nextEntityUid, staged.impl->nextItemUid,
				 reconstructedGraph, error, nullptr, &isolatedPlayerBindings,
				&isolatedChannelSpellLists,
					&deferredRuntimeLights, &isolatedPlayerCameras,
					&staged.impl->lightmapAccumulators))
        {
            error = "reconstructed candidate graph cannot be captured: " + error;
            return false;
        }
        for (const char* field : {"map_geometry", "allocators", "entities",
            "player_bindings", "inventory"})
        {
            if (std::strcmp(field, "entities") == 0)
            {
                const auto& restoredEntities = reconstructedGraph.at(field);
                const auto& sourceEntities = payload.at(field);
                if (!restoredEntities.is_array() || !sourceEntities.is_array()
                    || restoredEntities.size() != sourceEntities.size())
                {
                    error = "reconstructed candidate Entity count differs from captured graph";
                    return false;
                }
                // UID -3 intentionally aliases multiple Flame/Path-preview Entities, so
                // candidate round-trip records must be matched by unique list order.
                std::unordered_map<std::uint64_t,
                    const AutomatiaRuntimeGraph::Json*> restoredByRegistrationOrder;
                for (const auto& entity : restoredEntities)
                {
                    const std::uint64_t registrationOrder = entity.value(
                        "registration_order", std::uint64_t{0});
                    if (!restoredByRegistrationOrder.emplace(
                        registrationOrder, &entity).second)
                    {
                        error = "reconstructed candidate graph has duplicate Entity registration order";
                        return false;
                    }
                }
                for (const auto& sourceEntity : sourceEntities)
                {
                    const std::uint32_t uid = sourceEntity.value("runtime_uid", 0U);
                    const auto restored = restoredByRegistrationOrder.find(
                        sourceEntity.value("registration_order", std::uint64_t{0}));
                    if (restored == restoredByRegistrationOrder.end()
                        || restored->second->value("runtime_uid", 0U) != uid)
                    {
                        error = "reconstructed candidate graph is missing or misidentified Entity UID "
                            + std::to_string(uid);
                        return false;
                    }
					AutomatiaRuntimeGraph::Json restoredComparable = *restored->second;
					AutomatiaRuntimeGraph::Json sourceComparable = sourceEntity;
					if (restoredComparable != sourceComparable)
					{
						for (auto property = sourceEntity.begin();
							property != sourceEntity.end(); ++property)
						{
							if (!restored->second->contains(property.key())
                                || restored->second->at(property.key()) != property.value())
                            {
                                error = "reconstructed candidate Entity "
                                    + std::to_string(uid) + " differs in field '"
                                    + property.key() + "' (captured="
                                    + property.value().dump() + ", restored="
                                    + (restored->second->contains(property.key())
                                        ? restored->second->at(property.key()).dump()
                                        : std::string("<missing>")) + ")";
                                return false;
                            }
                        }
                        error = "reconstructed candidate Entity record differs from captured graph";
                        return false;
                    }
                }
                continue;
            }
            if (reconstructedGraph.at(field) != payload.at(field))
            {
                error = std::string("reconstructed candidate native state differs from its captured ")
                    + field + " graph";
                return false;
            }
        }

        // The staged candidate now owns the complete supported projection.
        // Move publication is confined to this detached owner; active globals
        // and engine allocators have not been touched.
        *this = std::move(staged);
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        error = "integrated runtime graph reconstruction failed: "
            + std::string(exception.what());
        return false;
    }
}

const LightmapAccumulatorState* CandidateMap::lightmapAccumulatorState() const noexcept
{
	return impl && impl->lightmapAccumulators.present
		? &impl->lightmapAccumulators : nullptr;
}

bool CandidateMap::restoreLightmapAccumulatorsForActivation(std::string& error)
{
	error.clear();
	if (!impl || !impl->lightmapAccumulators.present
		|| !::map.detachedCandidateOwned
		|| ::map.entities != &impl->entities
		|| ::map.width != impl->lightmapAccumulators.width
		|| ::map.height != impl->lightmapAccumulators.height
		|| impl->identity != impl->lightmapAccumulators.mapInstance)
	{
		error = "exact lightmap accumulator restoration requires its matching active candidate map";
		return false;
	}
	try
	{
		const std::size_t rawVectorCount = lightmapSize3D(
			static_cast<int>(::map.width), static_cast<int>(::map.height));
		const std::size_t smoothedVectorCount = lightmapSmoothedSize3D(
			static_cast<int>(::map.width), static_cast<int>(::map.height));
		std::vector<LightmapFloorBinding> expectedBindings;
		expectedBindings.reserve(::map.playableFloors.floors.size());
		for (const PlayableFloorData& floor : ::map.playableFloors.floors)
		{
			const PlayableFloorId accumulatorFloor =
				floor.id == DEFAULT_PLAYABLE_FLOOR
					|| ::map.playableFloorUsesAuthoredLayerStack(floor.id)
				? DEFAULT_PLAYABLE_FLOOR : floor.id;
			expectedBindings.push_back({floor.id, accumulatorFloor});
		}
		std::sort(expectedBindings.begin(), expectedBindings.end(),
			[](const auto& first, const auto& second) {
				return first.floorId < second.floorId;
			});
		const auto& state = impl->lightmapAccumulators;
		if (state.floorBindings.size() != expectedBindings.size())
		{
			error = "candidate lightmap accumulator floor associations changed before activation";
			return false;
		}
		for (std::size_t index = 0; index < expectedBindings.size(); ++index)
		{
			if (state.floorBindings[index].floorId != expectedBindings[index].floorId
				|| state.floorBindings[index].accumulatorFloorId
					!= expectedBindings[index].accumulatorFloorId)
			{
				error = "candidate lightmap accumulator floor identity differs from map ownership";
				return false;
			}
		}
		std::vector<PlayableFloorId> expectedBuffers;
		for (const auto& binding : expectedBindings)
		{
			expectedBuffers.push_back(binding.accumulatorFloorId);
		}
		std::sort(expectedBuffers.begin(), expectedBuffers.end());
		expectedBuffers.erase(std::unique(expectedBuffers.begin(), expectedBuffers.end()),
			expectedBuffers.end());
		if (state.buffers.size() != expectedBuffers.size())
		{
			error = "candidate lightmap accumulator buffer ownership changed before activation";
			return false;
		}
		for (std::size_t bufferIndex = 0;
			bufferIndex < state.buffers.size(); ++bufferIndex)
		{
			const LightmapAccumulatorBuffer& buffer = state.buffers[bufferIndex];
			if (buffer.floorId != expectedBuffers[bufferIndex]
				|| buffer.views.size() != MAXPLAYERS + 1U)
			{
				error = "candidate lightmap accumulator buffer has invalid floor or view ownership";
				return false;
			}
			for (std::size_t viewIndex = 0; viewIndex < buffer.views.size(); ++viewIndex)
			{
				const LightmapAccumulatorView& view = buffer.views[viewIndex];
				if (view.playerViewIndex != viewIndex
					|| view.rawComponents.size() != rawVectorCount * 4U
					|| view.smoothedComponents.size() != smoothedVectorCount * 4U)
				{
					error = "candidate lightmap accumulator view dimensions changed before activation";
					return false;
				}
				auto& raw = lightmapForPlayableFloor(
					static_cast<int>(viewIndex), buffer.floorId,
					static_cast<int>(::map.width), static_cast<int>(::map.height));
				auto& smoothed = lightmapSmoothedForPlayableFloor(
					static_cast<int>(viewIndex), buffer.floorId,
					static_cast<int>(::map.width), static_cast<int>(::map.height));
				if (raw.size() != rawVectorCount
					|| smoothed.size() != smoothedVectorCount)
				{
					error = "active candidate lightmap storage has invalid dimensions";
					return false;
				}
				const auto installComponents = [](const std::vector<std::uint32_t>& source,
					std::vector<vec4_t>& destination) {
					for (std::size_t index = 0; index < destination.size(); ++index)
					{
						const std::size_t offset = index * 4U;
						std::memcpy(&destination[index].x, &source[offset], sizeof(float));
						std::memcpy(&destination[index].y, &source[offset + 1U], sizeof(float));
						std::memcpy(&destination[index].z, &source[offset + 2U], sizeof(float));
						std::memcpy(&destination[index].w, &source[offset + 3U], sizeof(float));
					}
				};
				installComponents(view.rawComponents, raw);
				installComponents(view.smoothedComponents, smoothed);
			}
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "candidate lightmap accumulator installation failed: "
			+ std::string(exception.what());
		return false;
	}
	catch (...)
	{
		error = "candidate lightmap accumulator installation failed";
		return false;
	}
}

bool CandidateMap::restoreRuntimeLightsForActivation(std::string& error)
{
	error.clear();
	if (!impl || !::map.detachedCandidateOwned
		|| ::map.entities != &impl->entities
		|| ::map.creatures != &impl->creatures
		|| !impl->activationCreatedRuntimeLights.empty())
	{
		error = "runtime Light reconstruction requires the candidate's active production map and clean activation journal";
		return false;
	}
	try
	{
		if (impl->runtimeLightsCommitted)
		{
			if (!impl->runtimeLightDescriptors.empty())
			{
				error = "committed candidate retained stale runtime Light reconstruction descriptors";
				return false;
			}
			std::vector<std::pair<Entity*, light_t*>> ownedLights;
			ownedLights.reserve(light_l.size);
			std::size_t entityCount = 0;
			node_t* previousEntityNode = nullptr;
			for (node_t* node = impl->entities.first; node; node = node->next)
			{
				if (++entityCount > impl->entities.size
					|| node->prev != previousEntityNode
					|| node->list != &impl->entities || !node->element)
				{
					error = "committed candidate Entity list is malformed during retained Light validation";
					return false;
				}
				auto* const owner = static_cast<Entity*>(node->element);
				// Once committed, the candidate map payload is exchanged into the
				// process-wide active map. impl->map is then only the empty stable
				// shell, so retained-Light reactivation must validate against ::map.
				const auto registered = ::map.entities_map.find(
					static_cast<Sint32>(owner->getUID()));
				if (owner->mynode != node || registered == ::map.entities_map.end()
					|| registered->second != node)
				{
					error = "committed candidate Entity ownership changed before retained Light activation (uid="
							+ std::to_string(owner->getUID())
							+ ", entity-node=" + (owner->mynode == node ? "match" : "mismatch")
							+ ", registry-entry="
								+ (registered == ::map.entities_map.end() ? "missing" : "present")
							+ ", registry-node="
								+ (registered != ::map.entities_map.end()
									&& registered->second == node ? "match" : "mismatch") + ")";
					return false;
				}
				if (owner->light)
				{
					ownedLights.emplace_back(owner, owner->light);
				}
				previousEntityNode = node;
			}
			if (entityCount != impl->entities.size
				|| previousEntityNode != impl->entities.last
				|| ownedLights.size() != light_l.size)
			{
				error = "committed candidate Entity-owned Light count differs from its retained Light list";
				return false;
			}

			std::size_t lightCount = 0;
			node_t* previousLightNode = nullptr;
			for (node_t* node = light_l.first; node; node = node->next)
			{
				if (++lightCount > light_l.size
					|| node->prev != previousLightNode || node->list != &light_l
					|| !node->element)
				{
					error = "committed candidate runtime Light list is malformed";
					return false;
				}
				auto* const light = static_cast<light_t*>(node->element);
				const auto owner = std::find_if(ownedLights.begin(), ownedLights.end(),
					[light](const auto& entry) { return entry.second == light; });
				if (owner == ownedLights.end() || owner->first->light != light
					|| light->node != node || node->deconstructor != &lightDeconstructor
					|| node->size != sizeof(light_t) || !light->tiles
					|| light->x < 0 || light->y < 0
					|| light->x >= ::map.width || light->y >= ::map.height
					|| light->radius <= 0 || light->radius > 128
					|| light->layer < 0 || light->layer >= MAPLAYERS
					|| !::map.playableFloors.hasFloor(light->playableFloor)
					|| light->index < 0 || light->index > MAXPLAYERS
					|| light->contributionLayerCount <= 0
					|| light->contributionLayerCount > MAPLAYERS)
				{
					error = "committed candidate runtime Light no longer has valid Entity/map ownership";
					return false;
				}
				for (Sint32 slice = 0; slice < light->contributionLayerCount; ++slice)
				{
					if (light->contributionLayers[slice] < 0
						|| light->contributionLayers[slice] >= MAPLAYERS)
					{
						error = "committed candidate runtime Light has an invalid contribution layer";
						return false;
					}
				}
				owner->second = nullptr;
				previousLightNode = node;
			}
			if (lightCount != light_l.size || previousLightNode != light_l.last
				|| std::any_of(ownedLights.begin(), ownedLights.end(),
					[](const auto& entry) { return entry.second != nullptr; }))
			{
				error = "committed candidate runtime Light list omits or duplicates an Entity-owned Light";
				return false;
			}
			error.clear();
			return true;
		}

		impl->activationCreatedRuntimeLights.reserve(
			impl->runtimeLightDescriptors.size());
		std::vector<const light_t*> orderedRuntimeLights;
		orderedRuntimeLights.reserve(impl->runtimeLightDescriptors.size());
		std::size_t newlyCreatedCount = 0;
		for (std::size_t descriptorIndex = 0;
			descriptorIndex < impl->runtimeLightDescriptors.size();
			++descriptorIndex)
		{
			const Impl::RuntimeLightDescriptor& saved =
				impl->runtimeLightDescriptors[descriptorIndex];
			if (saved.lightListOrder != descriptorIndex)
			{
				error = "runtime Light descriptors are not in their validated source contribution order";
				return false;
			}
			const auto ownerNode = ::map.entities_map.find(
				static_cast<Sint32>(saved.ownerUid));
			if (ownerNode == ::map.entities_map.end() || !ownerNode->second
				|| ownerNode->second->list != &impl->entities
				|| !ownerNode->second->element)
			{
				error = "runtime Light owner UID no longer resolves in the active candidate map";
				return false;
			}
			auto* const owner = static_cast<Entity*>(ownerNode->second->element);
			const AutomatiaBugCapsule::Json& state = saved.value;
			const Sint32 x = state.at("x").get<Sint32>();
			const Sint32 y = state.at("y").get<Sint32>();
			const Sint32 radius = state.at("radius").get<Sint32>();
			const Sint32 layer = state.at("layer").get<Sint32>();
			const PlayableFloorId floor = state.at("playable_floor")
				.get<PlayableFloorId>();
			const Sint32 index = state.at("index").get<Sint32>();
			const Uint8 sourceTag = state.at("source_tag").get<Uint8>();
			const auto& color = state.at("color");
			const float red = color.at(0).get<float>();
			const float green = color.at(1).get<float>();
			const float blue = color.at(2).get<float>();
			const float alpha = color.at(3).get<float>();
			const float falloff = state.at("falloff_exp").get<float>();
			const bool shadows = state.at("shadows").get<bool>();
			if (owner->getUID() != saved.ownerUid || x < 0 || y < 0
				|| x >= ::map.width || y >= ::map.height || radius <= 0
				|| radius > 128 || layer < 0 || layer >= MAPLAYERS
				|| !::map.playableFloors.hasFloor(floor)
				|| index < 0 || index > MAXPLAYERS
				|| !std::isfinite(red) || !std::isfinite(green)
				|| !std::isfinite(blue) || !std::isfinite(alpha)
				|| !std::isfinite(falloff) || falloff <= 0.f)
			{
				error = "runtime Light DTO exceeds active candidate geometry or native allocation bounds";
				return false;
			}

			const std::string kind = state.at("kind").get<std::string>();
			if (kind == "entity_light_source")
			{
				if (owner->behavior != &actLightSource
					|| owner->lightSourceAlwaysOn != 1
					|| owner->lightSourceInvertPower != 0
					|| owner->skill[10] != 1
					|| (owner->skill[8] != 1 && owner->skill[8] != 2)
					|| sourceTag != LIGHT_SOURCE_UNKNOWN
					|| state.at("callback_flicker_lights").get<bool>()
						!= flickerLights
					|| x != static_cast<Sint32>(owner->x / 16)
					|| y != static_cast<Sint32>(owner->y / 16)
					|| layer != owner->structuralLightmapLayer()
					|| floor != owner->playableFloor
					|| radius != owner->lightSourceRadius)
				{
					error = "actLightSource callback state is not the stable captured always-on configuration";
					return false;
				}
			}
			else if (kind == "authored_definition")
			{
				const char* const sourceName = lightSourceNameForTag(
					static_cast<LightSourceTag>(sourceTag));
				const auto definition = sourceName
					? lightDefs.find(sourceName) : lightDefs.end();
				const auto& encodedDefinition = state.at("definition");
				if (!sourceName || definition == lightDefs.end())
				{
					error = "runtime Light source tag has no production LightDef registry entry";
					return false;
				}
				if (encodedDefinition.at("name").get<std::string>() != sourceName)
				{
					error = "runtime Light authored definition name disagrees with its source tag";
					return false;
				}
				const LightDef& registered = definition->second;
				const auto differs = [&](const char* const field,
					const auto& captured, const auto& expected) {
					if (captured == expected) return false;
					error = "runtime Light authored definition field '" + std::string(field)
						+ "' differs from production LightDef registry for '" + sourceName
						+ "' (captured=" + std::to_string(captured)
						+ ", registered=" + std::to_string(expected) + ")";
					return true;
				};
				if (differs("radius", encodedDefinition.at("radius").get<Sint32>(), registered.radius)
					|| differs("r", encodedDefinition.at("r").get<float>(), registered.r)
					|| differs("g", encodedDefinition.at("g").get<float>(), registered.g)
					|| differs("b", encodedDefinition.at("b").get<float>(), registered.b)
					|| differs("a", encodedDefinition.at("a").get<float>(), registered.a)
					|| differs("falloff_exp", encodedDefinition.at("falloff_exp").get<float>(), registered.falloff_exp)
					|| differs("shadows", encodedDefinition.at("shadows").get<bool>(), registered.shadows)
					|| differs("runtime_r", red, registered.r)
					|| differs("runtime_g", green, registered.g)
					|| differs("runtime_b", blue, registered.b)
					|| differs("runtime_a", alpha, registered.a)
					|| differs("runtime_falloff_exp", falloff, registered.falloff_exp)
					|| differs("runtime_shadows", shadows, registered.shadows))
				{
					return false;
				}
			}
			else
			{
				error = "runtime Light DTO kind is unsupported during candidate activation";
				return false;
			}
			if (!state.contains("field_tiles") || !state["field_tiles"].is_array()
				|| !state.contains("contribution_layers")
				|| !state["contribution_layers"].is_array())
			{
				error = "runtime Light DTO is missing its exact bounded contribution field";
				return false;
			}
			std::vector<Sint32> savedLayers;
			savedLayers.reserve(state["contribution_layers"].size());
			for (const auto& encodedLayer : state["contribution_layers"])
			{
				savedLayers.push_back(encodedLayer.get<Sint32>());
			}
			const std::size_t diameter = static_cast<std::size_t>(radius) * 2U + 1U;
			const std::size_t tilesPerLayer = diameter * diameter;
			if (savedLayers.empty() || savedLayers.size() > MAPLAYERS
				|| state["field_tiles"].size() != savedLayers.size()
				|| tilesPerLayer > (16U * 1024U) / savedLayers.size())
			{
				error = "runtime Light DTO contribution field exceeds its bounded layout";
				return false;
			}
			std::vector<vec4_t> savedContributions;
			savedContributions.reserve(tilesPerLayer * savedLayers.size());
			for (const auto& encodedLayerTiles : state["field_tiles"])
			{
				if (!encodedLayerTiles.is_array()
					|| encodedLayerTiles.size() != tilesPerLayer)
				{
					error = "runtime Light DTO contribution slice has an invalid tile count";
					return false;
				}
				for (const auto& encodedComponents : encodedLayerTiles)
				{
					if (!encodedComponents.is_array() || encodedComponents.size() != 4)
					{
						error = "runtime Light DTO contribution tile has an invalid component count";
						return false;
					}
					vec4_t value{};
					float* const components[4] = {
						&value.x, &value.y, &value.z, &value.w};
					for (std::size_t component = 0; component < 4; ++component)
					{
						const auto bits = encodedComponents[component]
							.get<std::uint32_t>();
						std::memcpy(components[component], &bits, sizeof(bits));
					}
					savedContributions.push_back(value);
				}
			}

			const auto matchesSavedField = [&](const light_t* const light) {
				if (!light || !light->node || light->node->list != &light_l
					|| light->node->element != light
					|| light->node->deconstructor != &lightDeconstructor
					|| light->node->size != sizeof(light_t)
					|| light->x != x || light->y != y || light->radius != radius
					|| light->layer != layer || light->playableFloor != floor
					|| light->index != index || light->sourceTag != sourceTag
					|| light->contributionLayerCount
						!= static_cast<Sint32>(savedLayers.size())
					|| runtimeLightFieldFingerprint(*light)
						!= state.at("field_fingerprint").get<std::uint64_t>())
				{
					return false;
				}
				const std::size_t contributionCount =
					tilesPerLayer * savedLayers.size();
				for (std::size_t contribution = 0;
					contribution < savedLayers.size(); ++contribution)
				{
					if (light->contributionLayers[contribution]
						!= savedLayers[contribution])
					{
						return false;
					}
				}
				for (std::size_t tileIndex = 0;
					tileIndex < contributionCount; ++tileIndex)
				{
					const vec4_t& actual = light->tiles[tileIndex];
					const vec4_t& expected = savedContributions[tileIndex];
					if (std::memcmp(&actual.x, &expected.x, sizeof(float)) != 0
						|| std::memcmp(&actual.y, &expected.y, sizeof(float)) != 0
						|| std::memcmp(&actual.z, &expected.z, sizeof(float)) != 0
						|| std::memcmp(&actual.w, &expected.w, sizeof(float)) != 0)
					{
						return false;
					}
				}
				for (node_t* node = light_l.first; node; node = node->next)
				{
					if (node == light->node) return true;
				}
				return false;
			};
			if (owner->light)
			{
				if (!matchesSavedField(owner->light))
				{
					error = "retained candidate runtime Light differs from its captured map-affine field";
					return false;
				}
				orderedRuntimeLights.push_back(owner->light);
				continue;
			}

			light_t* light = nullptr;
			node_t* const previousTail = light_l.last;
			const auto removeConstructorAppends = [&]() noexcept {
				node_t* node = previousTail ? previousTail->next : light_l.first;
				while (node)
				{
					node_t* const next = node->next;
					list_RemoveNode(node);
					node = next;
				}
			};
			try
			{
				light = buildRuntimeLightFieldOnPlayableFloor(index, x, y, floor,
					layer, radius, red, green, blue, alpha, falloff, shadows);
			}
			catch (...)
			{
				// The production constructor may allocate map-affine buffers after
				// appending its Light node. Remove every node appended by that one
				// synchronous call while this candidate map/lightmap set is active.
				removeConstructorAppends();
				error = "production runtime Light allocation failed during candidate activation";
				return false;
			}
			if (!light)
			{
				removeConstructorAppends();
				error = "production runtime Light constructor returned no resource";
				return false;
			}
			light->sourceTag = sourceTag;
			owner->light = light;
			impl->activationCreatedRuntimeLights.emplace_back(owner, light);
			orderedRuntimeLights.push_back(light);
			++newlyCreatedCount;
			const std::uint64_t capturedFingerprint = state.at("field_fingerprint")
				.get<std::uint64_t>();
			const std::uint64_t generatedFingerprint =
				runtimeLightFieldFingerprint(*light);
			std::string generatedFieldDiagnostic =
				"all generated contributions match the captured field";
			if (light->contributionLayerCount
				!= static_cast<Sint32>(savedLayers.size()))
			{
				generatedFieldDiagnostic = "generated/captured contribution layer counts differ ("
					+ std::to_string(light->contributionLayerCount) + "/"
					+ std::to_string(savedLayers.size()) + ")";
			}
		else
		{
			bool differenceFound = false;
			for (std::size_t contribution = 0;
				contribution < savedLayers.size() && !differenceFound;
				++contribution)
			{
				if (light->contributionLayers[contribution] != savedLayers[contribution])
				{
					generatedFieldDiagnostic = "first contribution layer difference at slice "
						+ std::to_string(contribution) + " (captured/generated "
						+ std::to_string(savedLayers[contribution]) + "/"
						+ std::to_string(light->contributionLayers[contribution]) + ")";
					differenceFound = true;
					break;
				}
				for (std::size_t tileIndex = 0;
					tileIndex < tilesPerLayer; ++tileIndex)
				{
					const std::size_t fieldIndex = contribution * tilesPerLayer + tileIndex;
					const vec4_t& generated = light->tiles[fieldIndex];
					const vec4_t& captured = savedContributions[fieldIndex];
					if (std::memcmp(&generated.x, &captured.x, sizeof(float)) == 0
						&& std::memcmp(&generated.y, &captured.y, sizeof(float)) == 0
						&& std::memcmp(&generated.z, &captured.z, sizeof(float)) == 0
						&& std::memcmp(&generated.w, &captured.w, sizeof(float)) == 0)
					{
						continue;
					}
					const int localX = static_cast<int>(tileIndex / diameter) - radius;
					const int localY = static_cast<int>(tileIndex % diameter) - radius;
					generatedFieldDiagnostic = "first differing contribution slice "
						+ std::to_string(contribution) + " local ("
						+ std::to_string(localX) + "," + std::to_string(localY)
						+ ") world (" + std::to_string(x + localX) + ","
						+ std::to_string(y + localY) + "), target layer captured/generated "
						+ std::to_string(savedLayers[contribution]) + "/"
						+ std::to_string(light->contributionLayers[contribution])
						+ ", captured RGBA [" + std::to_string(captured.x) + ","
						+ std::to_string(captured.y) + "," + std::to_string(captured.z)
						+ "," + std::to_string(captured.w) + "], generated RGBA ["
						+ std::to_string(generated.x) + "," + std::to_string(generated.y)
						+ "," + std::to_string(generated.z) + ","
						+ std::to_string(generated.w) + "]";
					differenceFound = true;
					break;
				}
				if (differenceFound) break;
			}
		}
		if (!restoreRuntimeLightContributionField(*light, savedLayers.data(),
			static_cast<Sint32>(savedLayers.size()), savedContributions.data(),
			savedContributions.size()))
		{
			error = "candidate runtime Light rejected its captured contribution field before publication";
			return false;
		}
		const std::uint64_t restoredFingerprint =
			runtimeLightFieldFingerprint(*light);
		if (!matchesSavedField(light))
		{
				error = "production-regenerated runtime Light field differs from the captured map-affine contribution fingerprint (owner UID "
					+ std::to_string(saved.ownerUid) + ", sprite "
					+ std::to_string(owner->sprite) + ", captured fingerprint "
					+ std::to_string(capturedFingerprint) + ", generated fingerprint "
					+ std::to_string(generatedFingerprint) + ", restored fingerprint "
					+ std::to_string(restoredFingerprint) + ", position "
					+ std::to_string(light->x) + "," + std::to_string(light->y)
					+ ", radius " + std::to_string(light->radius)
					+ ", layer " + std::to_string(light->layer)
					+ ", floor " + std::to_string(light->playableFloor)
					+ ", index " + std::to_string(light->index)
					+ ", source " + std::to_string(light->sourceTag)
					+ ", contribution layers "
					+ std::to_string(light->contributionLayerCount) + ", color "
					+ std::to_string(red) + "," + std::to_string(green) + ","
					+ std::to_string(blue) + "," + std::to_string(alpha)
					+ ", falloff " + std::to_string(falloff)
					+ ", shadows " + std::to_string(shadows)
					+ ", candidate map " + impl->identity + " geometry "
					+ std::to_string(::map.width) + "x"
					+ std::to_string(::map.height) + "): "
					+ generatedFieldDiagnostic;
				return false;
			}
		}
		if (orderedRuntimeLights.size() != impl->runtimeLightDescriptors.size()
			|| light_l.size != impl->runtimeLightDescriptors.size())
		{
			error = "candidate runtime Light list does not exactly match its captured owner count";
			return false;
		}
		node_t* candidateLightNode = light_l.first;
		node_t* previousCandidateLightNode = nullptr;
		for (const light_t* const expectedLight : orderedRuntimeLights)
		{
			if (!candidateLightNode
				|| candidateLightNode->prev != previousCandidateLightNode
				|| candidateLightNode->list != &light_l
				|| candidateLightNode->element != expectedLight
				|| expectedLight->node != candidateLightNode)
			{
				error = "candidate runtime Light list does not preserve the captured accumulation order";
				return false;
			}
			previousCandidateLightNode = candidateLightNode;
			candidateLightNode = candidateLightNode->next;
		}
		if (candidateLightNode || previousCandidateLightNode != light_l.last)
		{
			error = "candidate runtime Light list has an unexpected tail or ordering entry";
			return false;
		}
		if (newlyCreatedCount != 0)
		{
			if (newlyCreatedCount != impl->runtimeLightDescriptors.size()
				|| !applyRuntimeLightContributionFieldsInOrder(orderedRuntimeLights))
			{
				error = "candidate runtime Light fields could not be applied atomically in captured contribution order";
				return false;
			}
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "candidate runtime Light reconstruction failed: "
			+ std::string(exception.what());
		return false;
	}
	catch (...)
	{
		error = "candidate runtime Light reconstruction failed with an unknown exception";
		return false;
	}
}

bool CandidateMap::rollbackRuntimeLightsForActivation() noexcept
{
	if (!impl) return false;
	for (const auto& created : impl->activationCreatedRuntimeLights)
	{
		Entity* const owner = created.first;
		light_t* const light = created.second;
		if (!owner || owner->light != light || !light || !light->node
			|| light->node->list != &light_l
			|| light->node->element != light
			|| light->node->deconstructor != &lightDeconstructor)
		{
			return false;
		}
		bool nodeFound = false;
		for (node_t* node = light_l.first; node; node = node->next)
		{
			if (node == light->node)
			{
				nodeFound = true;
				break;
			}
		}
		if (!nodeFound) return false;
	}
	for (auto it = impl->activationCreatedRuntimeLights.rbegin();
		it != impl->activationCreatedRuntimeLights.rend(); ++it)
	{
		it->first->removeLightField();
	}
	impl->activationCreatedRuntimeLights.clear();
	return true;
}

void CandidateMap::commitRuntimeLightsForActivation() noexcept
{
	if (!impl) return;
	impl->activationCreatedRuntimeLights.clear();
	impl->runtimeLightsCommitted = true;
	// The descriptors are needed only until the first successful active-world
	// publication. Thereafter the Entity and map-owned Light list retain live
	// production resources, while subsequent captures serialize their current
	// state afresh instead of comparing against a stale checkpoint.
	impl->runtimeLightDescriptors.clear();
}

bool CandidateMap::runtimeLightsCommitted() const noexcept
{
	return impl && impl->runtimeLightsCommitted;
}

Entity* CandidateMap::createEntity(const std::int32_t sprite,
    const bool creature, std::string& error)
{
    error.clear();
    if (!impl || !impl->geometryReady)
    {
        error = "detached candidate geometry must be initialized before entities";
        return nullptr;
    }
    if (impl->stat)
    {
        error = "candidate Entity graph is sealed after production Player ownership is installed";
        return nullptr;
    }
    auto context = impl->registrationContext();
    ScopedEntityRegistrationContext registration(context);
    try
    {
        auto* entity = new Entity(sprite, 1, &impl->entities,
            creature ? &impl->creatures : nullptr);
        if (!entity->mynode
            || entity->mynode->list != &impl->entities
            || entity->mynode->element != entity
            || impl->map.entities_map.find(entity->getUID())
                == impl->map.entities_map.end())
        {
            error = "detached Entity construction did not register complete ownership";
            const Uint32 failedUid = entity->getUID();
            impl->map.entities_map.erase(static_cast<Sint32>(failedUid));
            if (entity->myCreatureListNode)
            {
                entity->myCreatureListNode->element = nullptr;
                entity->myCreatureListNode->deconstructor = &noOpCandidateEntityCleanup;
                list_RemoveNode(entity->myCreatureListNode);
                entity->myCreatureListNode = nullptr;
            }
            if (entity->mynode)
            {
                node_t* failedNode = entity->mynode;
                entity->mynode = nullptr;
                failedNode->element = nullptr;
                failedNode->deconstructor = &noOpCandidateEntityCleanup;
                list_RemoveNode(failedNode);
            }
            delete entity;
            return nullptr;
        }
        return entity;
    }
    catch (const std::exception& exception)
    {
        error = std::string("detached Entity construction failed: ") + exception.what();
        return nullptr;
    }
    catch (...)
    {
        error = "detached Entity construction failed with an unknown error";
        return nullptr;
    }
}

Item* CandidateMap::createItem(std::string& error)
{
    error.clear();
    if (!impl || !impl->geometryReady)
    {
        error = "detached candidate geometry must be initialized before items";
        return nullptr;
    }
    if (impl->stat)
    {
        error = "candidate Item graph is sealed after production Player ownership is installed";
        return nullptr;
    }
    if (impl->nextItemUid == UINT32_MAX
        || impl->fail(AutomatiaDetachedConstructionFailurePoint::ItemAllocation))
    {
        error = "detached candidate Item identity/allocation is unavailable";
        return nullptr;
    }
    void* storage = std::malloc(sizeof(Item));
    if (!storage)
    {
        error = "unable to allocate detached candidate Item";
        return nullptr;
    }
    auto* item = new (storage) Item{};
    item->uid = impl->nextItemUid;
    item->count = 1;
    if (impl->fail(AutomatiaDetachedConstructionFailurePoint::ItemListInsertion))
    {
        item->~Item();
        std::free(storage);
        error = "injected detached Item list insertion failure";
        return nullptr;
    }
    node_t* node = list_AddNodeLast(&impl->inventory);
    if (!node)
    {
        item->~Item();
        std::free(storage);
        error = "unable to allocate detached candidate Item list node";
        return nullptr;
    }
    node->element = item;
    node->deconstructor = &freeCandidateItem;
    node->size = sizeof(Item);
    item->node = node;
    ++impl->nextItemUid;
    return item;
}

bool CandidateMap::validate(std::string& error) const
{
    return validateImpl(error, false);
}

bool CandidateMap::validateRuntimeCallbackBindings(std::string& error) const
{
	error.clear();
	if (!impl)
	{
		error = "candidate Spell callback validation has no owned runtime graph";
		return false;
	}
	const auto validateElement = [&error](auto&& self,
		const spellElement_t& element, const std::size_t depth,
		std::size_t& totalElements) -> bool {
		if (depth >= MAX_CANDIDATE_SPELL_DEPTH
			|| ++totalElements > MAX_CANDIDATE_SPELL_ELEMENTS)
		{
			error = "candidate Spell callback graph exceeds native bounds";
			return false;
		}
		if (!productionSpellElementDefinitionExists(
			element.elementID, element.element_internal_name))
		{
			error = "candidate Spell Element has no initialized production element definition for ID "
				+ std::to_string(element.elementID);
			return false;
		}
		if (element.elements.size > MAX_CANDIDATE_SPELL_ELEMENTS
			|| ((element.elements.size == 0) != (element.elements.first == nullptr))
			|| ((element.elements.size == 0) != (element.elements.last == nullptr)))
		{
			error = "candidate Spell Element callback child list is malformed";
			return false;
		}
		const node_t* previous = nullptr;
		const node_t* node = element.elements.first;
		std::size_t count = 0;
		while (node && count < element.elements.size)
		{
			if (node->prev != previous || node->list != &element.elements
				|| node->deconstructor != &spellElementDeconstructor
				|| node->size != sizeof(spellElement_t) || !node->element)
			{
				error = "candidate Spell Element callback child has invalid ownership";
				return false;
			}
			const auto* const child = static_cast<const spellElement_t*>(node->element);
			if (child->node != node || !self(self, *child, depth + 1, totalElements))
			{
				if (error.empty())
				{
					error = "candidate Spell Element callback child backlink is invalid";
				}
				return false;
			}
			previous = node;
			node = node->next;
			++count;
		}
		if (node || count != element.elements.size || previous != element.elements.last)
		{
			error = "candidate Spell Element callback child-list size or tail is inconsistent";
			return false;
		}
		return true;
	};

	for (const std::int32_t slot : playerSlots())
	{
		const Stat* const statsForSlot = productionStat(slot);
		if (!statsForSlot)
		{
			error = "candidate Spell callback validation is missing a Player Stat slot";
			return false;
		}
		const list_t& effects = statsForSlot->magic_effects;
		if (effects.size > MAX_CANDIDATE_ACTIVE_SPELLS
			|| ((effects.size == 0) != (effects.first == nullptr))
			|| ((effects.size == 0) != (effects.last == nullptr)))
		{
			error = "candidate Stat Spell callback list has invalid bounds or endpoints";
			return false;
		}
		const node_t* previous = nullptr;
		const node_t* node = effects.first;
		std::size_t spellCount = 0;
		std::size_t totalElements = 0;
		while (node && spellCount < effects.size)
		{
			if (node->prev != previous || node->list != &effects
				|| node->deconstructor != &spellDeconstructor
				|| node->size != sizeof(spell_t) || !node->element)
			{
				error = "candidate Stat Spell callback node has invalid ownership";
				return false;
			}
			const auto* const spell = static_cast<const spell_t*>(node->element);
			const auto registeredSpell = allGameSpells.find(spell->ID);
			if (spell->magic_effects_node != node
				|| registeredSpell == allGameSpells.end()
				|| !registeredSpell->second
				|| registeredSpell->second->ID != spell->ID
				|| !productionSpellDefinitionMatches(*spell, *registeredSpell->second))
			{
				error = "candidate active Spell does not match an initialized production definition for ID "
					+ std::to_string(spell->ID);
				return false;
			}
			if (spell->elements.size == 0
				|| spell->elements.size > MAX_CANDIDATE_SPELL_ELEMENTS
				|| ((spell->elements.size == 0) != (spell->elements.first == nullptr))
				|| ((spell->elements.size == 0) != (spell->elements.last == nullptr)))
			{
				error = "candidate active Spell callback root list is malformed";
				return false;
			}
			const node_t* previousRoot = nullptr;
			const node_t* rootNode = spell->elements.first;
			std::size_t rootCount = 0;
			while (rootNode && rootCount < spell->elements.size)
			{
				if (rootNode->prev != previousRoot
					|| rootNode->list != &spell->elements
					|| rootNode->deconstructor != &spellElementDeconstructor
					|| rootNode->size != sizeof(spellElement_t)
					|| !rootNode->element)
				{
					error = "candidate active Spell callback root has invalid ownership";
					return false;
				}
				const auto* const root =
					static_cast<const spellElement_t*>(rootNode->element);
				if (root->node != rootNode
					|| !validateElement(validateElement, *root, 0, totalElements))
				{
					if (error.empty())
					{
						error = "candidate active Spell callback root backlink is invalid";
					}
					return false;
				}
				previousRoot = rootNode;
				rootNode = rootNode->next;
				++rootCount;
			}
			if (rootNode || rootCount != spell->elements.size
				|| previousRoot != spell->elements.last)
			{
				error = "candidate active Spell callback root-list size or tail is inconsistent";
				return false;
			}
			previous = node;
			node = node->next;
			++spellCount;
		}
		if (node || spellCount != effects.size || previous != effects.last)
		{
			error = "candidate Stat Spell callback list size or tail is inconsistent";
			return false;
		}
	}
	std::unordered_set<const spell_t*> candidateChannelledSpells;
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		const list_t& aliases = impl->channeledSpellLists[
			static_cast<std::size_t>(slot)];
		if (!validateChanneledSpellList(aliases, error))
		{
			return false;
		}
		const Player* const player = productionPlayer(slot);
		const Entity* const caster = player ? player->entity : nullptr;
		const node_t* previousAlias = nullptr;
		const node_t* alias = aliases.first;
		std::size_t aliasCount = 0;
		while (alias && aliasCount < aliases.size)
		{
			if (alias->prev != previousAlias || alias->list != &aliases
				|| alias->deconstructor != &emptyDeconstructor
				|| alias->size != sizeof(spell_t) || !alias->element)
			{
				error = "candidate channelled Spell alias node has invalid ownership";
				return false;
			}
			auto* const spell = static_cast<spell_t*>(alias->element);
			const auto registeredSpell = allGameSpells.find(spell->ID);
			if (!caster || !caster->mynode || caster->mynode->list != &impl->entities
				|| spell->caster != caster->getUID()
				|| spell->sustain_node != alias || spell->magic_effects_node != nullptr
				|| spell->needsDataFreed != 0 || !spell_isChanneled(spell)
				|| registeredSpell == allGameSpells.end() || !registeredSpell->second
				|| registeredSpell->second->ID != spell->ID
				|| !productionSpellDefinitionMatches(*spell, *registeredSpell->second)
				|| !candidateChannelledSpells.insert(spell).second)
			{
				error = "candidate channelled Spell does not match a unique caster alias and initialized production definition";
				return false;
			}
			if (spell->elements.size == 0
				|| spell->elements.size > MAX_CANDIDATE_SPELL_ELEMENTS
				|| ((spell->elements.size == 0) != (spell->elements.first == nullptr))
				|| ((spell->elements.size == 0) != (spell->elements.last == nullptr)))
			{
				error = "candidate channelled Spell callback root list is malformed";
				return false;
			}
			std::size_t totalElements = 0;
			const node_t* previousRoot = nullptr;
			const node_t* rootNode = spell->elements.first;
			std::size_t rootCount = 0;
			while (rootNode && rootCount < spell->elements.size)
			{
				if (rootNode->prev != previousRoot
					|| rootNode->list != &spell->elements
					|| rootNode->deconstructor != &spellElementDeconstructor
					|| rootNode->size != sizeof(spellElement_t)
					|| !rootNode->element)
				{
					error = "candidate channelled Spell callback root has invalid ownership";
					return false;
				}
				const auto* const root =
					static_cast<const spellElement_t*>(rootNode->element);
				if (root->node != rootNode
					|| !validateElement(validateElement, *root, 0, totalElements))
				{
					if (error.empty())
					{
						error = "candidate channelled Spell callback root backlink is invalid";
					}
					return false;
				}
				previousRoot = rootNode;
				rootNode = rootNode->next;
				++rootCount;
			}
			if (rootNode || rootCount != spell->elements.size
				|| previousRoot != spell->elements.last)
			{
				error = "candidate channelled Spell callback root-list size or tail is inconsistent";
				return false;
			}
			std::size_t ownerCount = 0;
			for (const node_t* entityNode = impl->entities.first;
				entityNode; entityNode = entityNode->next)
			{
				const auto* const entity =
					static_cast<const Entity*>(entityNode->element);
				if (!entity || entityNode->list != &impl->entities
					|| entity->mynode != entityNode)
				{
					error = "candidate channelled Spell owner Entity list is malformed";
					return false;
				}
				const list_t& children = entity->children;
				const node_t* previousChild = nullptr;
				const node_t* child = children.first;
				std::size_t childCount = 0;
				while (child && childCount < children.size)
				{
					if (child->prev != previousChild || child->list != &children
						|| !child->element)
					{
						error = "candidate channelled Spell owner child list is malformed";
						return false;
					}
					if (child->deconstructor == &spellDeconstructor)
					{
						if (child->size != sizeof(spell_t))
						{
							error = "candidate Entity child contains an unbound or malformed callback-owned Spell";
							return false;
						}
						if (child->element == spell)
						{
							++ownerCount;
						}
					}
					previousChild = child;
					child = child->next;
					++childCount;
				}
				if (child || childCount != children.size
					|| previousChild != children.last)
				{
					error = "candidate channelled Spell owner child-list size or tail is inconsistent";
					return false;
				}
			}
			if (ownerCount != 1)
			{
				error = "candidate channelled Spell does not have exactly one Entity child owner";
				return false;
			}
			previousAlias = alias;
			alias = alias->next;
			++aliasCount;
		}
		if (alias || aliasCount != aliases.size || previousAlias != aliases.last)
		{
			error = "candidate channelled Spell alias-list size or tail is inconsistent";
			return false;
		}
	}
	for (const node_t* entityNode = impl->entities.first;
		entityNode; entityNode = entityNode->next)
	{
		const auto* const entity = static_cast<const Entity*>(entityNode->element);
		if (!entity || entityNode->list != &impl->entities
			|| entity->mynode != entityNode)
		{
			error = "candidate channelled Spell owner Entity list is malformed";
			return false;
		}
		for (const node_t* child = entity->children.first; child; child = child->next)
		{
			if (child->deconstructor == &spellDeconstructor
				&& (child->size != sizeof(spell_t)
					|| candidateChannelledSpells.count(
						static_cast<const spell_t*>(child->element)) == 0))
			{
				error = "candidate Entity child contains an unbound callback-owned Spell";
				return false;
			}
		}
	}
	error.clear();
	return true;
}

bool CandidateMap::validateActiveWorld(std::string& error) const
{
    return validateImpl(error, true);
}

bool CandidateMap::validateChanneledSpellPublication(
	const bool activeWorld, std::string& error) const
{
	error.clear();
	if (!impl)
	{
		error = "candidate channelled Spell owner is unavailable";
		return false;
	}
	if (impl->channeledSpellListsPublished && !activeWorld)
	{
		error = "candidate channelled Spell lists are globally published outside an active-world validation";
		return false;
	}
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		if (!validateChanneledSpellList(channeledSpells[slot], error)
			|| !validateChanneledSpellList(
				impl->channeledSpellLists[static_cast<std::size_t>(slot)], error)
			|| !validateChanneledSpellList(
				impl->displacedChanneledSpellLists[
					static_cast<std::size_t>(slot)], error))
		{
			return false;
		}
		if (impl->channeledSpellListsPublished)
		{
			if (impl->channeledSpellLists[static_cast<std::size_t>(slot)].size != 0)
			{
				error = "active candidate retains channelled Spell nodes outside the published global list";
				return false;
			}
		}
		else if (impl->displacedChanneledSpellLists[
				static_cast<std::size_t>(slot)].size != 0)
		{
			error = "inactive candidate retains displaced process-global channelled Spell nodes";
			return false;
		}
	}
	return true;
}

bool CandidateMap::publishChanneledSpellLists(std::string& error)
{
	if (!validateChanneledSpellPublication(false, error))
	{
		return false;
	}
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		const std::size_t index = static_cast<std::size_t>(slot);
		// Retain the previous foreground world's nodes with this candidate owner,
		// then publish the candidate's private list payload through the legacy
		// process-global address expected by production Spell code.
		exchangeChanneledSpellListContents(
			channeledSpells[slot], impl->displacedChanneledSpellLists[index]);
		exchangeChanneledSpellListContents(
			channeledSpells[slot], impl->channeledSpellLists[index]);
	}
	impl->channeledSpellListsPublished = true;
	error.clear();
	return true;
}

bool CandidateMap::channeledSpellListsArePublished() const noexcept
{
	return impl && impl->channeledSpellListsPublished;
}

void CandidateMap::restoreChanneledSpellLists() noexcept
{
	if (!impl || !impl->channeledSpellListsPublished)
	{
		return;
	}
	for (int slot = 0; slot < MAXPLAYERS; ++slot)
	{
		const std::size_t index = static_cast<std::size_t>(slot);
		exchangeChanneledSpellListContents(
			channeledSpells[slot], impl->channeledSpellLists[index]);
		exchangeChanneledSpellListContents(
			channeledSpells[slot], impl->displacedChanneledSpellLists[index]);
	}
	impl->channeledSpellListsPublished = false;
}

bool CandidateMap::validateImpl(std::string& error, const bool activeWorld) const
{
    constexpr Sint32 kDisabledWorldTooltipUid = -20;
    constexpr Sint32 kActiveWorldTooltipUid = -21;
    error.clear();
    if (!impl || !impl->geometryReady || !impl->map.tiles
        || !impl->map.entities || impl->map.entities != &impl->entities
        || !impl->map.creatures || impl->map.creatures != &impl->creatures
        || !impl->map.worldUI || impl->map.worldUI != &impl->worldUI
        || impl->map.width == 0 || impl->map.height == 0
        || !impl->map.playableFloors.hasFloor(DEFAULT_PLAYABLE_FLOOR)
        || impl->nextEntityUid == 0 || impl->nextItemUid == 0)
    {
        error = "detached candidate geometry, lists, floor, or allocator is incomplete";
        return false;
    }
    if (!validateChanneledSpellPublication(activeWorld, error))
    {
        return false;
    }
    if (activeWorld && !impl->activationEntityIdentitiesReady)
    {
        error = "active candidate has no pre-activation Entity identity baseline";
        return false;
    }
    std::unordered_set<std::uint32_t> uids;
    std::unordered_set<Sint32> persistentIds;
    std::unordered_set<const node_t*> mapEntityNodes;
    std::unordered_set<const node_t*> mapWorldUINodes;
    std::unordered_set<const BaronyRNG*> ownedEntityRngs;
    std::unordered_set<const node_t*> pathPreviewNodes;
    std::unordered_set<const node_t*> spawnedFlameNodes;
    std::unordered_set<const node_t*> worldUITooltipNodes;
    std::unordered_set<std::int32_t> pathPreviewIndices;
    const std::uint32_t activeUidLimit = std::max<std::uint32_t>(
        impl->nextEntityUid, entity_uids);
    const std::uint32_t candidateUidLimit = activeWorld
        ? activeUidLimit : impl->nextEntityUid;
    for (const node_t* node = impl->entities.first; node; node = node->next)
    {
        mapEntityNodes.insert(node);
        const auto* entity = static_cast<const Entity*>(node->element);
        if (!entity || node->list != &impl->entities
            || node->deconstructor != &entityDeconstructor
            || entity->mynode != node)
        {
            error = "detached candidate Entity has an invalid owner/node at UID "
                + std::to_string(entity ? entity->getUID() : 0);
            return false;
        }
        if (entity->entity_rng
            && !ownedEntityRngs.insert(entity->entity_rng).second)
        {
            error = "detached candidate Entities alias Entity-owned RNG storage";
            return false;
        }
        const Uint32 uid = entity->getUID();
        const Sint32 signedUid = static_cast<Sint32>(uid);
        if (activeWorld)
        {
            const auto baseline = impl->activationEntityIdentities.find(entity);
            if (baseline != impl->activationEntityIdentities.end())
            {
                if (baseline->second.first != uid
                    || baseline->second.second != entity->persistentID)
                {
                    error = "active candidate changed a reconstructed Entity UID or persistent identity";
                    return false;
                }
            }
            else if (entity->persistentID != 0)
            {
                error = "active candidate contains an unverified runtime Entity with a persistent identity";
                return false;
            }
            if (entity->persistentID != 0
                && !persistentIds.insert(entity->persistentID).second)
            {
                error = "active candidate contains duplicate persistent Entity identities";
                return false;
            }
        }
        bool supportedTransient = false;
        if (signedUid == -3)
        {
            if (entity->behavior == &actMagicRangefinder)
            {
                constexpr std::int32_t kMinimumPreviewIndex = 1;
                constexpr std::int32_t kMaximumPreviewIndex = 4;
                const Player* const ownerPlayer = impl->player.get();
                const Entity* const ownerEntity = ownerPlayer
                    ? ownerPlayer->entity : nullptr;
                const std::int32_t previewIndex = entity->skill[12];
                bool referencedByOwnerChildren = false;
                if (ownerEntity)
                {
                    for (const node_t* child = ownerEntity->children.first;
                        child; child = child->next)
                    {
                        if (child->element == entity)
                        {
                            referencedByOwnerChildren = true;
                            break;
                        }
                    }
                }
                const bool referencedByBodyparts = ownerEntity
                    && std::find(ownerEntity->bodyparts.begin(),
                        ownerEntity->bodyparts.end(), entity)
                        != ownerEntity->bodyparts.end();
                if (!impl->playerStateReady || !ownerPlayer || !ownerEntity
                    || ownerPlayer->getPlayerNum() != impl->playerState.slot
                    || ownerEntity->getUID() != impl->playerState.entityUid
                    || entity->sprite != -1
                    || entity->parent != ownerEntity->getUID()
                    || entity->skill[2] != impl->playerState.slot
                    || previewIndex < kMinimumPreviewIndex
                    || previewIndex > kMaximumPreviewIndex
                    || !pathPreviewIndices.insert(previewIndex).second
                    || !entity->flags[PASSABLE]
                    || !entity->flags[NOUPDATE]
                    || !entity->flags[INVISIBLE]
                    || entity->flags[OVERDRAW]
                    || entity->actSpriteUseCustomSurface != 0
                    || entity->myTileListNode || entity->myCreatureListNode
                    || entity->myWorldUIListNode || referencedByOwnerChildren
                    || referencedByBodyparts)
                {
                    error = "active candidate contains an unsupported or incorrectly owned UID -3 Path Preview Entity";
                    return false;
                }
                pathPreviewNodes.insert(node);
                supportedTransient = true;
            }
            else if (entity->behavior == &actFlame)
            {
                // Production spawnFlame() creates map-list-owned particles
                // with these flags, a short life, and the shared UID -3
                // sentinel. Current callers use the fire and two candle
                // sprites. actFlame explicitly tolerates an already-removed
                // parent, so validate its UID range and any surviving
                // registration below instead of demanding parent lifetime.
                constexpr Sint32 kRedCandleFlameSprite = 202;
                constexpr Sint32 kBlueCandleFlameSprite = 203;
                if (entity->persistentID != 0
                    || (entity->sprite != SPRITE_FLAME
                        && entity->sprite != kRedCandleFlameSprite
                        && entity->sprite != kBlueCandleFlameSprite)
                    || entity->parent <= 0
                    || static_cast<std::uint32_t>(entity->parent)
                        >= candidateUidLimit
                    || entity->skill[0] <= 0
                    || entity->skill[0] > TICKS_PER_SECOND + 1
                    || !entity->flags[NOUPDATE]
                    || !entity->flags[PASSABLE]
                    || !entity->flags[SPRITE]
                    || !entity->flags[UNCLICKABLE]
                    || entity->flags[OVERDRAW]
                    || entity->flags[GENIUS]
                    || entity->myCreatureListNode
                    || entity->myWorldUIListNode)
                {
                    error = "active candidate contains an unsupported or incorrectly owned UID -3 production flame";
                    return false;
                }
                spawnedFlameNodes.insert(node);
                supportedTransient = true;
            }
            else
            {
                error = "active candidate contains an unsupported or incorrectly owned UID -3 Entity";
                return false;
            }
        }
        if ((!supportedTransient && (uid == 0 || signedUid < 0
                || uid >= (activeWorld ? activeUidLimit : impl->nextEntityUid)))
            || (!supportedTransient && !uids.insert(uid).second))
        {
            error = "detached candidate Entity UID is zero, duplicated, or beyond its allocator (UID "
                + std::to_string(uid) + ", allocator "
                + std::to_string(impl->nextEntityUid) + ", sprite "
                + std::to_string(entity->sprite) + ", flame "
                + std::to_string(entity->behavior == &actFlame) + ")";
            return false;
        }
        if (!impl->map.playableFloors.hasFloor(entity->playableFloor))
        {
            error = "detached candidate Entity references a floor not owned by its map";
            return false;
        }
        const auto registered = impl->map.entities_map.find(signedUid);
        if (!supportedTransient
            && (registered == impl->map.entities_map.end()
                || registered->second != node))
        {
            error = "detached candidate Entity UID registry disagrees with list ownership";
            return false;
        }
    }
    if (pathPreviewIndices.size() > 4)
    {
        error = "candidate contains more Path Preview helpers than production creates";
        return false;
    }
    for (const node_t* flameNode : spawnedFlameNodes)
    {
        const auto* const flame = flameNode && flameNode->element
            ? static_cast<const Entity*>(flameNode->element) : nullptr;
        if (!flame)
        {
            error = "active candidate UID -3 production flame has no owned Entity node";
            return false;
        }
        const auto parentRegistration =
            impl->map.entities_map.find(flame->parent);
        if (parentRegistration == impl->map.entities_map.end())
        {
            // actFlame() calls uidToEntity() and safely skips parent-following
            // when the source Entity has already been removed. The positive,
            // previously allocated UID remains part of the particle state.
            continue;
        }
        const node_t* const parentNode =
            parentRegistration != impl->map.entities_map.end()
                ? parentRegistration->second : nullptr;
        const auto* const parent = parentNode
            && mapEntityNodes.count(parentNode) != 0
            && parentNode->list == &impl->entities
            && parentNode->element
            ? static_cast<const Entity*>(parentNode->element) : nullptr;
        if (!flame || !parent
            || static_cast<Sint32>(parent->getUID()) != flame->parent
            || uids.count(parent->getUID()) == 0)
        {
            error = "active candidate UID -3 production flame has a corrupt parent UID relationship";
            return false;
        }
    }
    if (activeWorld && !TileEntityList.validateEntityIndex(impl->entities))
    {
        error = "active candidate tile index contains a dangling, stale, or mis-owned Entity node";
        return false;
    }
    std::unordered_set<const Entity*> worldUIOwners;
    for (const node_t* node = impl->worldUI.first; node; node = node->next)
    {
        const auto* entity = static_cast<const Entity*>(node->element);
        if (!entity || node->list != &impl->worldUI
            || !worldUIOwners.insert(entity).second)
        {
            error = "detached candidate world-UI list contains an unowned or duplicate Entity";
            return false;
        }
        mapWorldUINodes.insert(node);
        {
            const Sint32 signedUid = static_cast<Sint32>(entity->getUID());
            const bool linkedMapEntity = entity->myWorldUIListNode == node
                && entity->mynode && entity->mynode != node
                && mapEntityNodes.count(entity->mynode) != 0
                && entity->mynode->list == &impl->entities
                && entity->mynode->element == entity
                && node->deconstructor == &emptyDeconstructor
                && impl->map.entities_map.find(signedUid)
                    != impl->map.entities_map.end()
                && impl->map.entities_map.at(signedUid) == entity->mynode
                && uids.count(entity->getUID()) != 0;

            // Production creates tooltip Entities directly in map.worldUI,
            // then assigns one of two shared sentinel UIDs. They own their
            // map-list node in worldUI, are not tile/creature Entities, and
            // retain a parent UID for the real interactable map Entity.
            const auto parentRegistration = impl->map.entities_map.find(
                entity->parent);
            const node_t* const parentNode =
                parentRegistration != impl->map.entities_map.end()
                    ? parentRegistration->second : nullptr;
            const Entity* const parentEntity =
                parentNode && mapEntityNodes.count(parentNode) != 0
                    && parentNode->list == &impl->entities
                    && parentNode->element
                    ? static_cast<const Entity*>(parentNode->element) : nullptr;
            const std::int32_t tooltipPlayerSlot = entity->worldTooltipPlayer;
            const bool tooltipPlayerBound = tooltipPlayerSlot >= 0
                && tooltipPlayerSlot < MAXPLAYERS
                && ((impl->playerStateReady
                        && impl->playerState.slot == tooltipPlayerSlot)
                    || impl->additionalPlayerStateReady[
                        static_cast<std::size_t>(tooltipPlayerSlot)]);
            std::int32_t retiredPlayerParentSlot = -1;
            if (entity->parent > 0 && parentRegistration == impl->map.entities_map.end())
            {
                for (std::int32_t slot = 0; slot < MAXPLAYERS; ++slot)
                {
                    const bool primaryParent = impl->playerStateReady
                        && impl->playerState.slot == slot;
                    const AutomatiaEvidence::PlayerState* const parentState =
                        primaryParent
                            ? &impl->playerState
                            : impl->additionalPlayerStateReady[
                                static_cast<std::size_t>(slot)]
                                ? &impl->additionalPlayerStates[
                                    static_cast<std::size_t>(slot)]
                                : nullptr;
                    const Player* const parentPlayer = primaryParent
                        ? impl->player.get()
                        : impl->additionalPlayers[static_cast<std::size_t>(slot)].get();
                    if (parentState && parentState->entityUid
                            == static_cast<std::uint32_t>(entity->parent)
                        && parentPlayer && !parentPlayer->entity
                        && parentPlayer->worldInstance.isValid()
                        && parentPlayer->worldInstance.key() == impl->identity)
                    {
                        retiredPlayerParentSlot = slot;
                        break;
                    }
                }
            }
            const bool parentWasCaptured = entity->parent > 0
                && std::any_of(impl->activationEntityIdentities.begin(),
                    impl->activationEntityIdentities.end(),
                    [entity](const auto& identity) {
                        return identity.second.first
                            == static_cast<std::uint32_t>(entity->parent);
                    });
            const bool tooltipMetadataOwned = impl->playerStateReady
                && entity->mynode == node
                && !entity->myWorldUIListNode
                && !entity->myTileListNode
                && !entity->myCreatureListNode
                && entity->persistentID == 0
                && entity->behavior == &actSpriteWorldTooltip
                && entity->sprite == -1
                && node->deconstructor == &entityDeconstructor
                && (signedUid == kDisabledWorldTooltipUid
                    || signedUid == kActiveWorldTooltipUid)
                && entity->worldTooltipActive
                    == (signedUid == kActiveWorldTooltipUid ? 1 : 0)
                && tooltipPlayerBound
                && entity->flags[NOUPDATE] && entity->flags[PASSABLE]
                && entity->flags[SPRITE] && entity->flags[UNCLICKABLE]
                && entity->parent > 0
                && worldUITooltipNodes.count(node) == 0;
            const bool ownedRuntimeTooltip = tooltipMetadataOwned && parentEntity
                && parentEntity->getUID()
                    == static_cast<Uint32>(entity->parent)
                && parentEntity->mynode
                && parentEntity->mynode->list == &impl->entities
                && parentEntity->mynode->element == parentEntity
                && uids.count(parentEntity->getUID()) != 0;
            // A real tick may remove a captured nonlocal Player-start Entity
            // before the NOUPDATE tooltip callback gets another opportunity to
            // remove its stale tooltip node. Retain that one narrow transient
            // relation only when deletion also detached the matching candidate
            // Player, the captured UID is absent from the map registry, and the
            // tooltip still has exact native sentinel/list ownership.
            const bool retiredPlayerTooltip = activeWorld && tooltipMetadataOwned
                && !parentEntity
                && parentRegistration == impl->map.entities_map.end()
                && retiredPlayerParentSlot >= 0 && parentWasCaptured;
            if (ownedRuntimeTooltip || retiredPlayerTooltip)
            {
                worldUITooltipNodes.insert(node);
            }

            if (!linkedMapEntity && !ownedRuntimeTooltip && !retiredPlayerTooltip)
			{
				error = "candidate world-UI node is neither a correctly linked map Entity nor a production-owned tooltip"
					+ std::string(" (uid=") + std::to_string(signedUid)
					+ ", player_slot=" + std::to_string(tooltipPlayerSlot)
					+ ", player_bound=" + (tooltipPlayerBound ? "true" : "false")
					+ ", entity_node_matches="
						+ (entity->mynode == node ? "true" : "false")
					+ ", world_ui_backlink_null="
						+ (!entity->myWorldUIListNode ? "true" : "false")
					+ ", tile_node_null="
						+ (!entity->myTileListNode ? "true" : "false")
					+ ", creature_node_null="
						+ (!entity->myCreatureListNode ? "true" : "false")
					+ ", persistent_id=" + std::to_string(entity->persistentID)
					+ ", behavior_matches="
						+ (entity->behavior == &actSpriteWorldTooltip ? "true" : "false")
					+ ", sprite=" + std::to_string(entity->sprite)
					+ ", entity_deconstructor="
						+ (node->deconstructor == &entityDeconstructor ? "true" : "false")
					+ ", sentinel_uid="
						+ ((signedUid == kDisabledWorldTooltipUid
							|| signedUid == kActiveWorldTooltipUid) ? "true" : "false")
					+ ", active_state_matches="
						+ (entity->worldTooltipActive
							== (signedUid == kActiveWorldTooltipUid ? 1 : 0)
							? "true" : "false")
					+ ", flags=" + std::to_string(entity->flags[NOUPDATE])
						+ "/" + std::to_string(entity->flags[PASSABLE])
						+ "/" + std::to_string(entity->flags[SPRITE])
						+ "/" + std::to_string(entity->flags[UNCLICKABLE])
					+ ", parent_uid=" + std::to_string(entity->parent)
					+ ", parent_owned=" + (parentEntity ? "true" : "false")
					+ ", parent_uid_matches="
						+ (parentEntity && parentEntity->getUID()
							== static_cast<Uint32>(entity->parent) ? "true" : "false")
					+ ", tooltip_node_unique="
						+ (worldUITooltipNodes.count(node) == 0 ? "true" : "false")
					+ ")";
				return false;
			}
        }
    }
    for (const node_t* node = impl->entities.first; node; node = node->next)
    {
        const auto* entity = static_cast<const Entity*>(node->element);
        if (entity && ((entity->myWorldUIListNode != nullptr)
            != (worldUIOwners.count(entity) != 0)))
        {
            error = "detached candidate Entity and world-UI ownership disagree";
            return false;
        }
    }
    std::unordered_set<const Entity*> creatureOwners;
    for (const node_t* node = impl->creatures.first; node; node = node->next)
    {
        const auto* entity = static_cast<const Entity*>(node->element);
        if (!entity || node->list != &impl->creatures
            || entity->myCreatureListNode != node
            || impl->map.entities_map.find(entity->getUID())
                == impl->map.entities_map.end()
            || impl->map.entities_map.at(entity->getUID())->element != entity
            || !creatureOwners.insert(entity).second)
        {
            error = "detached candidate creature list contains an unowned or duplicate Entity";
            return false;
        }
    }
    for (const node_t* node = impl->entities.first; node; node = node->next)
    {
        const auto* entity = static_cast<const Entity*>(node->element);
        if (entity && ((entity->myCreatureListNode != nullptr)
            != (creatureOwners.count(entity) != 0)))
        {
            error = "detached candidate Entity and creature-list ownership disagree";
            return false;
        }
    }
    if (!activeWorld)
    {
        const bool hasSharedSentinel = !pathPreviewNodes.empty()
            || !spawnedFlameNodes.empty();
        const auto sentinelRegistration = impl->map.entities_map.find(-3);
        const std::size_t expectedRegistryCount = uids.size()
            + (hasSharedSentinel ? 1u : 0u);
        if (impl->map.entities_map.size() != expectedRegistryCount
            || hasSharedSentinel
                != (sentinelRegistration != impl->map.entities_map.end()))
        {
            error = "detached candidate Entity registry count disagrees with its unique UIDs and shared sentinel";
            return false;
        }
        if (hasSharedSentinel)
        {
            const node_t* const sentinelNode = sentinelRegistration->second;
            const auto* const sentinelEntity = sentinelNode && sentinelNode->element
                ? static_cast<const Entity*>(sentinelNode->element) : nullptr;
            if (!sentinelEntity || sentinelNode->list != &impl->entities
                || (pathPreviewNodes.count(sentinelNode) == 0
                    && spawnedFlameNodes.count(sentinelNode) == 0)
                || sentinelEntity->mynode != sentinelNode
                || static_cast<Sint32>(sentinelEntity->getUID()) != -3)
            {
                error = "detached candidate shared UID -3 registry entry is not owned by a validated Path Preview or flame";
                return false;
            }
        }
    }
    if (activeWorld)
    {
        bool sentinelRegistryEntry = false;
        for (const auto& registration : impl->map.entities_map)
        {
            const Sint32 registeredUid = static_cast<Sint32>(registration.first);
            const node_t* const node = registration.second;
            if (!node || (mapEntityNodes.count(node) == 0
                && mapWorldUINodes.count(node) == 0))
            {
                error = "active candidate Entity registry points to a node outside owned map lists";
                return false;
            }
            const auto* entity = node && node->element
                ? static_cast<const Entity*>(node->element) : nullptr;
            if (registeredUid == -3)
            {
                if (sentinelRegistryEntry || !entity
                    || (pathPreviewNodes.count(node) == 0
                        && spawnedFlameNodes.count(node) == 0)
                    || node->list != &impl->entities
                    || entity->mynode != node
                    || static_cast<Sint32>(entity->getUID()) != -3)
                {
                    error = "active candidate UID -3 registry entry does not resolve to one owned production Path Preview helper or flame";
                    return false;
                }
                sentinelRegistryEntry = true;
            }
            else if (registeredUid == kDisabledWorldTooltipUid
                || registeredUid == kActiveWorldTooltipUid)
            {
                if (!entity || worldUITooltipNodes.count(node) == 0
                    || node->list != &impl->worldUI
                    || entity->mynode != node
                    || static_cast<Sint32>(entity->getUID()) != registeredUid
                    || entity->behavior != &actSpriteWorldTooltip)
                {
                    error = "active candidate tooltip sentinel registry entry does not resolve to an owned production tooltip";
                    return false;
                }
            }
            else if (registeredUid <= 0 || !entity
                || entity->getUID() != static_cast<Uint32>(registeredUid)
                || uids.count(entity->getUID()) == 0)
            {
                error = "active candidate Entity registry contains a dangling or corrupt UID relationship";
                return false;
            }
            else if (node->list == &impl->entities)
            {
                if (entity->mynode != node)
                {
                    error = "active candidate map Entity registry points to a mismatched list node";
                    return false;
                }
            }
            else if (node->list != &impl->worldUI
                || worldUITooltipNodes.count(node) == 0
                || entity->mynode != node)
            {
                error = "active candidate Entity registry points outside its map or production tooltip owner list";
                return false;
            }
        }
        std::size_t registeredTooltipSentinels = 0;
        for (const Sint32 tooltipUid : {
                kDisabledWorldTooltipUid, kActiveWorldTooltipUid})
        {
            if (impl->map.entities_map.count(tooltipUid) != 0)
            {
                ++registeredTooltipSentinels;
            }
        }
        if (impl->map.entities_map.size() != uids.size()
            + (sentinelRegistryEntry ? 1u : 0u)
            + registeredTooltipSentinels)
        {
            error = "active candidate Entity registry cardinality disagrees with owned persistent/runtime Entities";
            return false;
        }
    }
    std::unordered_set<std::uint32_t> itemUids;
    const auto validateItemList = [&itemUids, this, activeWorld](const list_t& list) {
        for (const node_t* node = list.first; node; node = node->next)
        {
            const auto* item = static_cast<const Item*>(node->element);
            if (!item || node->list != &list || item->node != node
                || item->uid == 0
                || (!activeWorld && (item->uid < impl->firstItemUid
                    || item->uid >= impl->nextItemUid))
                || !itemUids.insert(item->uid).second)
            {
                return false;
            }
        }
        return true;
    };
    if (!validateItemList(impl->inventoryItems()) || !validateItemList(impl->equipment))
    {
        error = "detached candidate Player item lists have invalid or duplicate Item ownership";
        return false;
    }
    if (impl->playerStateReady
        && !validateItemList(impl->stat->void_chest_inventory))
    {
        error = "detached primary Player void-chest list has invalid or duplicate Item ownership";
        return false;
    }
    for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
    {
        if (!impl->additionalPlayerStateReady[slot]) continue;
        const Stat* const additionalStat = impl->additionalStats[slot].get();
        if (!additionalStat
            || !validateItemList(additionalStat->inventory)
            || !validateItemList(additionalStat->void_chest_inventory))
        {
            error = "detached additional Player inventory or void-chest list has invalid Item ownership";
            return false;
        }
    }
    std::uint32_t maximumItemUid = 0;
    for (const std::uint32_t uid : itemUids)
    {
        maximumItemUid = std::max(maximumItemUid, uid);
    }
    if (!activeWorld && impl->nextItemUid <= maximumItemUid)
    {
        error = "detached candidate Item allocator collides with its owned inventory";
        return false;
    }
    if (impl->playerStateReady && !impl->rngStreamsReady)
    {
        error = "detached full-state candidate has no validated candidate-owned RNG streams";
        return false;
    }
    if (impl->playerStateReady)
    {
        const auto playerEntity = impl->map.entities_map.find(
            static_cast<Sint32>(impl->playerState.entityUid));
        // Check owned-object presence before following any Player or Stat
        // references. Candidate validation is also used on failure paths, so
        // malformed or partially constructed state must fail closed rather
        // than dereference a missing production object.
		if (!impl->player || !impl->stat)
		{
			error = "detached candidate Player or Stat ownership is missing";
			return false;
		}
		if (impl->playerState.slot < 0 || impl->playerState.slot >= MAXPLAYERS)
		{
			error = "detached candidate Player slot is invalid";
			return false;
		}
		if (playerEntity == impl->map.entities_map.end() || !playerEntity->second
			|| playerEntity->second->element != impl->player->entity
			|| playerEntity->second->list != &impl->entities)
		{
			error = "detached candidate Player Entity is not owned by its candidate map list";
			return false;
		}
		if (!impl->map.playableFloors.hasFloor(impl->playerState.playableFloor))
		{
			error = "detached candidate Player floor is absent from its candidate map";
			return false;
		}
		if (!impl->player->isDetachedCandidate()
			|| impl->player->getPlayerNum() != impl->playerState.slot
			|| !impl->player->entity
			|| impl->player->entity->getUID() != impl->playerState.entityUid)
		{
			error = "detached candidate Player identity does not match its bound Entity";
			return false;
		}
		if (!impl->player->entity->hasDetachedCandidateStatsBinding()
			|| impl->player->entity->getDetachedCandidateStats() != impl->stat.get())
		{
			error = "detached candidate Player Entity does not resolve its owned Stat";
			return false;
		}
		if (impl->player->worldInstance.key() != impl->identity
			|| impl->player->worldInstance.mapFile
				!= WorldInstanceIdentity::canonicalMapFile(impl->map.filename))
		{
			error = "detached candidate Player world-instance identity is inconsistent";
			return false;
		}
		if (!activeWorld && (impl->stat->HP != impl->playerState.hp
			|| impl->stat->MP != impl->playerState.mp
			|| impl->stat->STR != impl->playerState.strength
			|| impl->stat->DEX != impl->playerState.dexterity
			|| impl->stat->CON != impl->playerState.constitution
			|| impl->stat->INT != impl->playerState.intelligence
			|| impl->stat->PER != impl->playerState.perception
			|| impl->stat->CHR != impl->playerState.charisma))
		{
			error = "detached candidate Stat fields differ from the captured Player projection";
			return false;
		}
		AutomatiaEvidence::PlayerState::RuntimeStatState actualSpellState;
		if (!captureStatActiveSpells(*impl->stat, actualSpellState, error, false))
		{
			return false;
		}
		if (!activeWorld && !activeSpellListsMatch(
			actualSpellState.activeSpells, impl->playerState.runtimeStat.activeSpells))
		{
			error = "detached candidate active Spell graph differs from captured full runtime state";
			return false;
		}
		if (!activeWorld && (impl->playerState.inventory.size() != impl->inventoryItems().size
			|| impl->playerState.equipmentSlots.size()
				!= impl->playerState.equipment.size()))
		{
			error = "detached candidate Player inventory or equipment-slot counts are inconsistent (inventory projected="
				+ std::to_string(impl->playerState.inventory.size())
				+ ", owned=" + std::to_string(impl->inventoryItems().size)
				+ "; equipment projected=" + std::to_string(impl->playerState.equipment.size())
				+ ", slots=" + std::to_string(impl->playerState.equipmentSlots.size()) + ")";
			return false;
		}
        const auto itemListsMatch = [](const std::vector<AutomatiaEvidence::InventoryState>&
            projectedItems, const list_t& actualItems) {
            for (const auto& projected : projectedItems)
            {
                bool found = false;
                for (const node_t* node = actualItems.first; node; node = node->next)
                {
                    const auto* actual = static_cast<const Item*>(node->element);
                    if (actual && actual->uid == projected.uid
                        && static_cast<std::int32_t>(actual->type) == projected.type
                        && static_cast<std::int32_t>(actual->status) == projected.status
                        && actual->beatitude == projected.beatitude
                        && actual->count == projected.count
                        && actual->appearance == projected.appearance
                        && actual->x == projected.x && actual->y == projected.y
                        && actual->identified == projected.identified
                        && candidateItemMetadataMatches(*actual, projected))
                    {
                        found = true;
                        break;
                    }
                }
                if (!found) return false;
            }
            return true;
        };
		if (!activeWorld && !itemListsMatch(
			impl->playerState.inventory, impl->inventoryItems()))
		{
			error = "detached candidate Player inventory projection disagrees with its owned Item objects";
			return false;
		}
		if (!activeWorld)
		{
			std::vector<AutomatiaEvidence::InventoryState> separatelyOwnedEquipment;
			std::vector<const AutomatiaEvidence::PlayerState*> playerStates{
				&impl->playerState};
			for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
			{
				if (impl->additionalPlayerStateReady[slot])
				{
					playerStates.push_back(&impl->additionalPlayerStates[slot]);
				}
			}
			std::unordered_set<std::uint32_t> rosterItemUids;
			for (const auto* playerState : playerStates)
			{
				std::unordered_map<std::uint32_t,
					const AutomatiaEvidence::InventoryState*> inventoryByUid;
				for (const auto& projected : playerState->inventory)
				{
					if (projected.uid == 0
						|| !rosterItemUids.insert(projected.uid).second)
					{
						error = "detached candidate roster repeats an inventory Item UID";
						return false;
					}
					inventoryByUid.emplace(projected.uid, &projected);
				}
				for (const auto& projected : playerState->equipment)
				{
					const auto inventoryProjection = inventoryByUid.find(projected.uid);
					if (inventoryProjection != inventoryByUid.end())
					{
						if (!candidateItemProjectionsMatch(
							*inventoryProjection->second, projected))
						{
							error = "detached candidate equipped Item alias disagrees with its inventory owner";
							return false;
						}
					}
					else
					{
						if (projected.uid == 0
							|| !rosterItemUids.insert(projected.uid).second)
						{
							error = "detached candidate roster repeats an equipment Item UID";
							return false;
						}
						separatelyOwnedEquipment.push_back(projected);
					}
				}
				for (const auto& projected : playerState->runtimeStat.voidChestInventory)
				{
					if (projected.uid == 0
						|| !rosterItemUids.insert(projected.uid).second)
					{
						error = "detached candidate roster repeats a void-chest Item UID";
						return false;
					}
				}
				for (const auto& bag : playerState->runtimeStat.playerLootbags)
				{
					for (const auto& projected : bag.items)
					{
						if (projected.uid == 0
							|| !rosterItemUids.insert(projected.uid).second)
						{
							error = "detached candidate roster repeats a lootbag Item UID";
							return false;
						}
						if (!itemUids.insert(projected.uid).second)
						{
							error = "detached candidate lootbag Item UID collides with an owned Item list";
							return false;
						}
					}
				}
			}
			if (!rosterItemUids.empty()
				&& impl->nextItemUid <= *std::max_element(
					rosterItemUids.begin(), rosterItemUids.end()))
			{
				error = "detached candidate Item allocator collides with a Player roster Item UID";
				return false;
			}
			if (itemUids.size() != rosterItemUids.size())
			{
				error = "detached candidate owned Item objects do not cover the complete Player roster";
				return false;
			}
			if (separatelyOwnedEquipment.size() != impl->equipment.size
				|| !itemListsMatch(separatelyOwnedEquipment, impl->equipment))
			{
				error = "detached candidate Player roster equipment disagrees with separately owned Item objects";
				return false;
			}
			for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
			{
				if (!impl->additionalPlayerStateReady[slot]) continue;
				const auto& state = impl->additionalPlayerStates[slot];
				const Player* const player = impl->additionalPlayers[slot].get();
				const Stat* const stat = impl->additionalStats[slot].get();
				const auto registered = impl->map.entities_map.find(
					static_cast<Sint32>(state.entityUid));
				if (!player || !stat || state.slot != static_cast<std::int32_t>(slot)
					|| !player->isDetachedCandidate()
					|| player->getPlayerNum() != state.slot || !player->entity
					|| player->entity->getUID() != state.entityUid
					|| player->entity->getStats() != stat
					|| !player->entity->hasDetachedCandidateStatsBinding()
					|| player->entity->getDetachedCandidateStats() != stat
					|| registered == impl->map.entities_map.end()
					|| !registered->second || registered->second->list != &impl->entities
					|| registered->second->element != player->entity
					|| !impl->map.playableFloors.hasFloor(state.playableFloor)
					|| player->worldInstance.key() != impl->identity
					|| player->worldInstance.mapFile
						!= WorldInstanceIdentity::canonicalMapFile(impl->map.filename)
					|| (!activeWorld && (stat->HP != state.hp || stat->MP != state.mp
						|| stat->STR != state.strength || stat->DEX != state.dexterity
						|| stat->CON != state.constitution || stat->INT != state.intelligence
						|| stat->PER != state.perception || stat->CHR != state.charisma))
					|| (!activeWorld && (state.inventory.size() != stat->inventory.size
						|| !itemListsMatch(state.inventory, stat->inventory))))
				{
					error = "detached additional Player/Stat slot ownership or projection is inconsistent";
					return false;
			}
		}
		if (activeWorld)
		{
			for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
			{
				if (!impl->additionalPlayerStateReady[slot]) continue;
				const auto& state = impl->additionalPlayerStates[slot];
				const Player* const player = impl->additionalPlayers[slot].get();
				const Stat* const stat = impl->additionalStats[slot].get();
				const auto registered = impl->map.entities_map.find(
					static_cast<Sint32>(state.entityUid));
				const bool entityWasCaptured = activeWorld
					&& std::any_of(impl->activationEntityIdentities.begin(),
						impl->activationEntityIdentities.end(),
						[&state](const auto& identity) {
							return identity.second.first == state.entityUid;
						});
				const bool playerEntityRemovedAfterActivation = activeWorld
					&& player && !player->entity
					&& registered == impl->map.entities_map.end()
					&& entityWasCaptured;
				if (!player || !stat || state.slot != static_cast<std::int32_t>(slot)
					|| !player->isDetachedCandidate()
					|| player->getPlayerNum() != state.slot)
				{
					error = "active additional Player/Stat slot identity or ownership is inconsistent";
					return false;
				}
				if (playerEntityRemovedAfterActivation)
				{
					if (!player->worldInstance.isValid())
					{
						error = "active additional Player detached after its captured Entity was removed without a valid world identity";
						return false;
					}
					continue;
				}
				const Entity* const ownedPlayerEntity =
					registered != impl->map.entities_map.end() && registered->second
						? static_cast<const Entity*>(registered->second->element)
						: nullptr;
				const bool playerEntityDetached = !player->entity;
				if ((!playerEntityDetached
						&& player->entity != ownedPlayerEntity)
					|| !ownedPlayerEntity
					|| ownedPlayerEntity->getUID() != state.entityUid
					|| ownedPlayerEntity->skill[2] != state.slot
					|| ownedPlayerEntity->getStats() != stat
					|| !ownedPlayerEntity->hasDetachedCandidateStatsBinding()
					|| ownedPlayerEntity->getDetachedCandidateStats() != stat
					|| registered == impl->map.entities_map.end()
					|| !registered->second || registered->second->list != &impl->entities
					|| registered->second->element != ownedPlayerEntity
					|| !impl->map.playableFloors.hasFloor(state.playableFloor)
					|| (playerEntityDetached
						? !player->worldInstance.isValid()
						: player->worldInstance.key() != impl->identity
							|| player->worldInstance.mapFile
								!= WorldInstanceIdentity::canonicalMapFile(impl->map.filename)))
				{
					error = "active additional Player/Stat slot identity or ownership is inconsistent";
					return false;
				}
			}
		}
	    }
    }
    error.clear();
    return true;
}

bool CandidateRuntimeOwner::adopt(std::unique_ptr<CandidateMap>& candidate,
	CandidateRuntimeOwner& owner, std::string& error)
{
	error.clear();
	if (!candidate || owner.candidate)
	{
		error = !candidate
			? "cannot adopt an empty detached candidate"
			: "runtime owner already retains a candidate";
		return false;
	}
	if (!candidate->validate(error))
	{
		if (error.empty()) error = "detached candidate validation failed";
		return false;
	}
	owner.candidate = std::move(candidate);
	return true;
}

const map_t* CandidateRuntimeOwner::map() const noexcept
{
	return candidate ? &candidate->map() : nullptr;
}

const Player* CandidateRuntimeOwner::player() const noexcept
{
    return candidate ? candidate->productionPlayer() : nullptr;
}
const Player* CandidateRuntimeOwner::player(const std::int32_t slot) const noexcept
{
    return candidate ? candidate->productionPlayer(slot) : nullptr;
}

const Stat* CandidateRuntimeOwner::stats() const noexcept
{
    return candidate ? candidate->productionStat() : nullptr;
}
const Stat* CandidateRuntimeOwner::stats(const std::int32_t slot) const noexcept
{
    return candidate ? candidate->productionStat(slot) : nullptr;
}

bool CandidateRuntimeOwner::validate(std::string& error) const
{
	if (!candidate)
	{
		error = "runtime owner has no candidate";
		return false;
	}
	return candidate->validate(error);
}

namespace
{
bool rebindCandidatePlayerStatOwners(
	const CandidateMap& candidate, const map_t& ownerMap) noexcept
{
	for (std::int32_t slot = 0; slot < MAXPLAYERS; ++slot)
	{
		if (!candidate.playerState(slot))
		{
			continue;
		}
		const AutomatiaEvidence::PlayerState* const playerState =
			candidate.playerState(slot);
		const Player* const player = candidate.productionPlayer(slot);
		const Stat* const stats = candidate.productionStat(slot);
		if (!player || player->getPlayerNum() != slot || !playerState
			|| playerState->slot != slot || playerState->entityUid == 0 || !stats)
		{
			printlog(
				"[Automatia Restore] Candidate Player/Stat rebinding failed identity preflight for slot %d: player=%d player_num=%d player_state=%d stats=%d.",
				slot, player != nullptr,
				player ? player->getPlayerNum() : -1,
				playerState != nullptr, stats != nullptr);
			return false;
		}
		const auto registered = ownerMap.entities_map.find(
			static_cast<Sint32>(playerState->entityUid));
		if (registered == ownerMap.entities_map.end())
		{
			// Production may retire a nonlocal Player Entity while retaining its
			// Player/Stat object for another world. There is no live Entity owner
			// map pointer to rebind in that state.
			if (!player->entity)
			{
				continue;
			}
			printlog(
				"[Automatia Restore] Candidate Player Entity UID %u is absent from its current owner map while the Player still references an Entity (slot %d).",
				playerState->entityUid, slot);
			return false;
		}
		if (!registered->second
			|| registered->second->list != ownerMap.entities
			|| !registered->second->element)
		{
			printlog(
				"[Automatia Restore] Candidate Player Entity UID %u is not registered by its current owner map for slot %d.",
				playerState->entityUid, slot);
			return false;
		}
		Entity* const entity = static_cast<Entity*>(registered->second->element);
		if (entity->getUID() != playerState->entityUid
			|| entity->skill[2] != slot
			|| (player->entity && player->entity != entity))
		{
			printlog(
				"[Automatia Restore] Candidate Player Entity identity disagrees with its owned map registry for slot %d.",
				slot);
			return false;
		}
		if (!entity->rebindDetachedCandidateStatsOwnerMap(&ownerMap))
		{
			printlog(
				"[Automatia Restore] Candidate Entity owner-map rebind failed for slot %d: uid=%u node=%p node_list=%p map_entities=%p registered=%d.",
				slot, entity->getUID(), static_cast<void*>(registered->second),
				static_cast<void*>(registered->second->list),
				static_cast<void*>(ownerMap.entities),
				ownerMap.entities_map.count(
					static_cast<Sint32>(entity->getUID())) != 0);
			return false;
		}
		if (entity->getDetachedCandidateStats() != stats
			|| entity->getStats() != stats)
		{
			printlog(
				"[Automatia Restore] Candidate Entity owner-map rebind did not restore its Player Stat lookup for slot %d.",
				slot);
			return false;
		}
	}
	// Some validated staged graphs intentionally carry no capturable Player
	// runtime slot. In that case there is no Entity-to-Stat owner binding to
	// rebind, and generic map staging must preserve its prior behavior.
	return true;
}
}

StagedCandidateMapOwner::~StagedCandidateMapOwner()
{
    reset();
}

StagedCandidateMapOwner::StagedCandidateMapOwner(
    StagedCandidateMapOwner&& other) noexcept
    : runtimeOwner(std::move(other.runtimeOwner)),
      mapStorage(std::move(other.mapStorage)),
      candidatePayloadLocation(other.candidatePayloadLocation),
      originalTargetDetachedCandidateOwned(
          other.originalTargetDetachedCandidateOwned),
      displacedPayloadAvailable(other.displacedPayloadAvailable)
{
    other.candidatePayloadLocation = nullptr;
    other.originalTargetDetachedCandidateOwned = false;
    other.displacedPayloadAvailable = false;
}

StagedCandidateMapOwner& StagedCandidateMapOwner::operator=(
    StagedCandidateMapOwner&& other) noexcept
{
    if (this != &other)
    {
        reset();
        runtimeOwner = std::move(other.runtimeOwner);
        mapStorage = std::move(other.mapStorage);
        candidatePayloadLocation = other.candidatePayloadLocation;
        originalTargetDetachedCandidateOwned =
            other.originalTargetDetachedCandidateOwned;
        displacedPayloadAvailable = other.displacedPayloadAvailable;
        other.candidatePayloadLocation = nullptr;
        other.originalTargetDetachedCandidateOwned = false;
        other.displacedPayloadAvailable = false;
    }
    return *this;
}

bool StagedCandidateMapOwner::stage(CandidateRuntimeOwner& source,
    StagedCandidateMapOwner& destination, std::string& error)
{
    error.clear();
    if (destination)
    {
        error = "candidate map storage destination already owns a staged graph";
        return false;
    }
    bool sourceValid = false;
    try
    {
        sourceValid = source && source.get() && source.validate(error);
    }
    catch (...)
    {
        error = "candidate graph validation failed during storage preflight";
        return false;
    }
    if (!sourceValid)
    {
        if (error.empty()) error = "candidate map storage source is invalid";
        return false;
    }

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    if (destination.failurePoint == FailurePoint::MapStorageAllocation)
    {
        destination.failurePoint = FailurePoint::None;
        error = "injected stable candidate map storage allocation failure";
        return false;
    }
#endif

    std::unique_ptr<map_t> preparedStorage;
    try
    {
        preparedStorage = std::make_unique<map_t>();
    }
    catch (...)
    {
        error = "unable to allocate stable candidate map storage";
        return false;
    }

    // Allocation and full graph validation precede the non-allocating field
    // exchange. Keep the graph owner with the stable map payload as one unit.
    CandidateMap* const candidate =
        const_cast<CandidateMap*>(source.get());
    try
    {
        candidate->impl->activationEntityIdentities.clear();
        candidate->impl->activationEntityIdentities.reserve(
            candidate->impl->entities.size);
        for (node_t* node = candidate->impl->entities.first;
            node; node = node->next)
        {
            const auto* entity = static_cast<const Entity*>(node->element);
            if (!entity || node->list != &candidate->impl->entities
                || entity->mynode != node
                || !candidate->impl->activationEntityIdentities.emplace(
                    entity, std::make_pair(entity->getUID(),
                        entity->persistentID)).second)
            {
                candidate->impl->activationEntityIdentities.clear();
                error = "could not capture a unique pre-activation Entity identity baseline";
                return false;
            }
        }
        candidate->impl->activationEntityIdentitiesReady = true;
    }
    catch (...)
    {
        candidate->impl->activationEntityIdentities.clear();
        candidate->impl->activationEntityIdentitiesReady = false;
        error = "unable to allocate the pre-activation Entity identity baseline";
        return false;
    }
    AutomatiaWorldStateStorage::exchangeMapState(
        candidate->mapForActivation(), *preparedStorage);
    if (!rebindCandidatePlayerStatOwners(*candidate, *preparedStorage))
    {
        AutomatiaWorldStateStorage::exchangeMapState(
            candidate->mapForActivation(), *preparedStorage);
        (void)rebindCandidatePlayerStatOwners(*candidate,
            candidate->mapForActivation());
        error = "candidate Player Stat bindings could not follow stable map ownership";
        return false;
    }
    destination.runtimeOwner = std::move(source);
    destination.mapStorage = std::move(preparedStorage);
    destination.candidatePayloadLocation = destination.mapStorage.get();
    error.clear();
    return true;
}

bool StagedCandidateMapOwner::restore(
    CandidateRuntimeOwner& destination, std::string& error)
{
    error.clear();
    if (destination)
    {
        error = "candidate map storage rollback destination already owns a graph";
        return false;
    }
    if (!mapStorage || candidatePayloadLocation != mapStorage.get())
    {
        error = "candidate payload must be rolled back to owned storage before restoring its runtime graph";
        return false;
    }
    if (!*this || !validate(error))
    {
        if (error.empty()) error = "staged candidate map storage is invalid";
        return false;
    }

    CandidateMap* const candidate =
        const_cast<CandidateMap*>(runtimeOwner.get());
    AutomatiaWorldStateStorage::exchangeMapState(
        candidate->mapForActivation(), *mapStorage);
    if (!rebindCandidatePlayerStatOwners(
            *candidate, candidate->mapForActivation()))
    {
        AutomatiaWorldStateStorage::exchangeMapState(
            candidate->mapForActivation(), *mapStorage);
        (void)rebindCandidatePlayerStatOwners(*candidate, *mapStorage);
        error = "candidate Player Stat bindings could not return to their runtime graph";
        return false;
    }
    mapStorage.reset(); // now contains the candidate's empty pre-stage map_t
    destination = std::move(runtimeOwner);
    candidatePayloadLocation = nullptr;
    error.clear();
    return true;
}

bool StagedCandidateMapOwner::exchangePayloadForTransaction(
    map_t& other, std::string& error)
{
    error.clear();
    if (!*this || &other == candidatePayloadLocation
        || other.detachedCandidateOwned
        || candidatePayloadLocation != mapStorage.get())
    {
        error = "candidate payload exchange requires owned staging storage and a distinct live map object";
        return false;
    }
    if (!validate(error))
    {
        if (error.empty()) error = "candidate payload failed transaction validation";
        return false;
    }

    // Every potentially failing validation happens before the ownership swap.
    // The field exchange itself is non-allocating and keeps both map payloads
    // owned by this transaction until explicit rollback or owner teardown.
    AutomatiaWorldStateStorage::exchangeMapState(*candidatePayloadLocation, other);
    const CandidateMap* const candidate = runtimeOwner.get();
    if (!candidate || !rebindCandidatePlayerStatOwners(*candidate, other))
    {
        AutomatiaWorldStateStorage::exchangeMapState(
            *candidatePayloadLocation, other);
        if (candidate)
        {
            (void)rebindCandidatePlayerStatOwners(*candidate,
                *candidatePayloadLocation);
        }
        error = "candidate Player Stat bindings could not follow active map publication";
        return false;
    }
    originalTargetDetachedCandidateOwned = other.detachedCandidateOwned;
    other.detachedCandidateOwned = true;
    candidatePayloadLocation = &other;
    displacedPayloadAvailable = true;
    return true;
}

bool StagedCandidateMapOwner::moveDisplacedPayloadForTransaction(
    map_t& destination, std::string& error)
{
    error.clear();
    if (!*this || !mapStorage || candidatePayloadLocation == mapStorage.get()
        || !displacedPayloadAvailable
        || &destination == mapStorage.get() || &destination == candidatePayloadLocation
        || destination.detachedCandidateOwned || destination.name[0] != '\0'
        || destination.author[0] != '\0' || destination.filename[0] != '\0'
        || destination.width != 0 || destination.height != 0
        || destination.skybox != 0 || destination.numLayers != 3
        || !std::all_of(std::begin(destination.flags), std::end(destination.flags),
            [](const Sint32 flag) { return flag == 0; })
        || destination.tiles != nullptr || !destination.entities_map.empty()
        || destination.entities != nullptr || destination.creatures != nullptr
        || destination.worldUI != nullptr || destination.trapexcludelocations != nullptr
        || destination.monsterexcludelocations != nullptr
        || destination.lootexcludelocations != nullptr
        || !destination.liquidSfxPlayedTiles.empty()
        || !destination.tileAttributes.empty()
        || destination.playableFloors.floors.size() != 1
        || !destination.playableFloors.floors.front().tiles.empty()
        || !destination.playableFloors.floors.front().tileAttributes.empty()
        || destination.playableFloors.floors.front().derivedFromMapLayers
        || destination.roomGroups.count != 0
        || destination.proceduralRoom.enabled != 0
        || destination.proceduralRoom.levelset[0] != '\0'
        || destination.proceduralRoom.customCategory[0] != '\0'
        || destination.ambience.enabled || destination.ambience.resource[0] != '\0'
        || destination.ambientLight.enabled)
    {
        error = "displaced map transfer requires an outstanding candidate exchange and empty destination storage";
        return false;
    }
    if (!validate(error))
    {
        if (error.empty()) error = "candidate payload failed displaced-map transfer validation";
        return false;
    }

    // The candidate stays at candidatePayloadLocation. Only the previously
    // displaced target payload moves to caller-owned storage, leaving this
    // owner's stable map_t empty so candidate rollback remains available.
    AutomatiaWorldStateStorage::exchangeMapState(*mapStorage, destination);
    displacedPayloadAvailable = false;
    error.clear();
    return true;
}

bool StagedCandidateMapOwner::returnPayloadToStagingForTransaction(
    map_t& activeMap, std::string& error)
{
    error.clear();
    if (!*this || !mapStorage || candidatePayloadLocation != &activeMap
        || &activeMap == mapStorage.get() || !activeMap.detachedCandidateOwned
        || displacedPayloadAvailable)
    {
        error = "active candidate return requires its published map and empty stable staging storage";
        return false;
    }
    if (!validateActiveWorld(error))
    {
        if (error.empty()) error = "candidate payload failed return-to-staging validation";
        return false;
    }

    // The active target currently contains only the candidate payload and the
    // stable storage contains its empty pre-stage map. Exchange them back so
    // the candidate's embedded lists return to their lifetime root before the
    // caller publishes the displaced ordinary map into the active map object.
    AutomatiaWorldStateStorage::exchangeMapState(activeMap, *mapStorage);
    const CandidateMap* const candidate = runtimeOwner.get();
    if (!candidate || !rebindCandidatePlayerStatOwners(*candidate, *mapStorage))
    {
        AutomatiaWorldStateStorage::exchangeMapState(activeMap, *mapStorage);
        if (candidate)
        {
            (void)rebindCandidatePlayerStatOwners(*candidate, activeMap);
        }
        error = "candidate Player Stat bindings could not return to stable staging storage";
        return false;
    }
    activeMap.detachedCandidateOwned = false;
    candidatePayloadLocation = mapStorage.get();
    originalTargetDetachedCandidateOwned = false;
    error.clear();
    return true;
}

bool StagedCandidateMapOwner::rollbackPayloadForTransaction() noexcept
{
    if (!*this || !mapStorage)
    {
        return false;
    }
    if (candidatePayloadLocation != mapStorage.get())
    {
        // mapStorage currently owns the displaced map payload. Exchange it
        // back to the same long-lived map object and return the candidate to
        // its stable owner storage. No allocation or validation is needed to
        // undo a previously completed field exchange.
        map_t* const target = candidatePayloadLocation;
        AutomatiaWorldStateStorage::exchangeMapState(*target, *mapStorage);
        const CandidateMap* const candidate = runtimeOwner.get();
        if (!candidate || !rebindCandidatePlayerStatOwners(*candidate, *mapStorage))
        {
            AutomatiaWorldStateStorage::exchangeMapState(*target, *mapStorage);
            if (candidate)
            {
                (void)rebindCandidatePlayerStatOwners(*candidate, *target);
            }
            return false;
        }
        target->detachedCandidateOwned = originalTargetDetachedCandidateOwned;
        candidatePayloadLocation = mapStorage.get();
        originalTargetDetachedCandidateOwned = false;
        displacedPayloadAvailable = false;
    }
    return true;
}

bool StagedCandidateMapOwner::validate(std::string& error) const
{
    error.clear();
    if (!*this || !runtimeOwner.get() || !candidatePayloadLocation)
    {
        error = "staged candidate map storage has no retained runtime graph";
        return false;
    }
    CandidateMap* const candidate =
        const_cast<CandidateMap*>(runtimeOwner.get());
    map_t& candidateMap = candidate->mapForActivation();
    AutomatiaWorldStateStorage::exchangeMapState(
        candidateMap, *candidatePayloadLocation);
    if (!rebindCandidatePlayerStatOwners(*candidate, candidateMap))
    {
        AutomatiaWorldStateStorage::exchangeMapState(
            candidateMap, *candidatePayloadLocation);
        (void)rebindCandidatePlayerStatOwners(*candidate,
            *candidatePayloadLocation);
        error = "candidate Player Stat bindings could not follow validation ownership";
        return false;
    }
    struct RestoreMapPayload
    {
		const CandidateMap& candidate;
        map_t& candidateMap;
        map_t& payloadLocation;
        ~RestoreMapPayload()
        {
            AutomatiaWorldStateStorage::exchangeMapState(
                candidateMap, payloadLocation);
			(void)rebindCandidatePlayerStatOwners(candidate, payloadLocation);
        }
    } restore{*candidate, candidateMap, *candidatePayloadLocation};
    try
    {
        std::vector<std::pair<Entity*, node_t*>> tileBindings;
        for (node_t* node = candidateMap.entities
            ? candidateMap.entities->first : nullptr; node; node = node->next)
        {
            Entity* entity = static_cast<Entity*>(node->element);
            if (!entity || !entity->myTileListNode)
            {
                continue;
            }
            tileBindings.emplace_back(entity, entity->myTileListNode);
        }
        for (const auto& binding : tileBindings)
        {
            binding.first->myTileListNode = nullptr;
        }
        struct RestoreTileBindings
        {
            std::vector<std::pair<Entity*, node_t*>>& bindings;
            ~RestoreTileBindings()
            {
                for (const auto& binding : bindings)
                {
                    binding.first->myTileListNode = binding.second;
                }
            }
        } restoreTileBindings{tileBindings};
        return candidate->validate(error);
    }
    catch (...)
    {
        error = "candidate validation failed while checking staged map storage";
        return false;
    }
}

bool StagedCandidateMapOwner::validateActiveWorld(std::string& error) const
{
    error.clear();
    if (!*this || !runtimeOwner.get() || !candidatePayloadLocation)
    {
        error = "active staged candidate map has no retained runtime graph";
        return false;
    }
    CandidateMap* const candidate =
        const_cast<CandidateMap*>(runtimeOwner.get());
    map_t& candidateMap = candidate->mapForActivation();
    AutomatiaWorldStateStorage::exchangeMapState(
        candidateMap, *candidatePayloadLocation);
    if (!rebindCandidatePlayerStatOwners(*candidate, candidateMap))
    {
        AutomatiaWorldStateStorage::exchangeMapState(
            candidateMap, *candidatePayloadLocation);
        (void)rebindCandidatePlayerStatOwners(*candidate,
            *candidatePayloadLocation);
        error = "candidate Player Stat bindings could not follow active validation ownership";
        return false;
    }
    struct RestoreMapPayload
    {
		const CandidateMap& candidate;
        map_t& candidateMap;
        map_t& payloadLocation;
        ~RestoreMapPayload()
        {
            AutomatiaWorldStateStorage::exchangeMapState(
                candidateMap, payloadLocation);
			(void)rebindCandidatePlayerStatOwners(candidate, payloadLocation);
        }
    } restore{*candidate, candidateMap, *candidatePayloadLocation};
    try
    {
        return candidate->validateActiveWorld(error);
    }
    catch (...)
    {
        error = "active candidate validation failed while checking staged map storage";
        return false;
    }
}

void StagedCandidateMapOwner::reset() noexcept
{
    if (mapStorage)
    {
        // A transaction that leaves scope without an explicit rollback must
        // restore the displaced map payload before releasing candidate-owned
        // entities and their embedded lists.
        (void)rollbackPayloadForTransaction();
        // The map payload's list pointers borrow the CandidateMap's embedded
        // list objects. Null them before destroying map_t, then release only
        // candidate-owned geometry here. CandidateRuntimeOwner drains its
        // embedded lists, Player/Stat, and Entity/Item graph afterward.
        mapStorage->entities = nullptr;
        mapStorage->creatures = nullptr;
        mapStorage->worldUI = nullptr;
        mapStorage->entities_map.clear();
        AutomatiaWorldStateStorage::freeMapExclusionStorage(*mapStorage);
        std::free(mapStorage->tiles);
        mapStorage->tiles = nullptr;
        mapStorage.reset();
    }
    candidatePayloadLocation = nullptr;
    originalTargetDetachedCandidateOwned = false;
    displacedPayloadAvailable = false;
    runtimeOwner.reset();
}

CandidateMap* StagedCandidateMapOwner::candidateForWorldState() noexcept
{
	return const_cast<CandidateMap*>(runtimeOwner.get());
}

const std::string& CandidateMap::identity() const { return impl->identity; }
const map_t& CandidateMap::map() const { return impl->map; }
const list_t& CandidateMap::entities() const { return impl->entities; }
const list_t& CandidateMap::creatures() const { return impl->creatures; }
const list_t& CandidateMap::inventory() const { return impl->inventoryItems(); }
const list_t& CandidateMap::equipment() const { return impl->equipment; }
const AutomatiaEvidence::PlayerState* CandidateMap::playerState() const
{
    return impl && impl->playerStateReady ? &impl->playerState : nullptr;
}
const AutomatiaEvidence::PlayerState* CandidateMap::playerState(
    const std::int32_t slot) const
{
    if (!impl || slot < 0 || slot >= MAXPLAYERS) return nullptr;
    if (impl->playerStateReady && impl->playerState.slot == slot)
    {
        return &impl->playerState;
    }
    const std::size_t index = static_cast<std::size_t>(slot);
    return impl->additionalPlayerStateReady[index]
        ? &impl->additionalPlayerStates[index] : nullptr;
}
const Player* CandidateMap::productionPlayer() const
{
    return impl ? impl->player.get() : nullptr;
}
const Player* CandidateMap::productionPlayer(const std::int32_t slot) const
{
    if (!impl || slot < 0 || slot >= MAXPLAYERS) return nullptr;
    if (impl->player && impl->player->getPlayerNum() == slot)
    {
        return impl->player.get();
    }
    return impl->additionalPlayers[static_cast<std::size_t>(slot)].get();
}
const Stat* CandidateMap::productionStat() const
{
    return impl ? impl->stat.get() : nullptr;
}
const Stat* CandidateMap::productionStat(const std::int32_t slot) const
{
    if (!impl || slot < 0 || slot >= MAXPLAYERS) return nullptr;
    if (impl->player && impl->player->getPlayerNum() == slot)
    {
        return impl->stat.get();
    }
    return impl->additionalStats[static_cast<std::size_t>(slot)].get();
}
std::vector<std::int32_t> CandidateMap::playerSlots() const
{
    std::vector<std::int32_t> slots;
    if (!impl) return slots;
    if (impl->playerStateReady) slots.push_back(impl->playerState.slot);
    for (std::size_t slot = 0; slot < MAXPLAYERS; ++slot)
    {
        if (impl->additionalPlayerStateReady[slot])
        {
            slots.push_back(static_cast<std::int32_t>(slot));
        }
    }
    std::sort(slots.begin(), slots.end());
    return slots;
}
bool CandidateMap::rngStreamsReady() const
{
    return impl && impl->rngStreamsReady;
}
const BaronyRNG* CandidateMap::rngStream(const std::string& name) const
{
    if (!impl || !impl->rngStreamsReady) return nullptr;
    const auto found = std::find_if(Impl::supportedRngNames.begin(),
        Impl::supportedRngNames.end(), [&name](const char* supported) {
            return name == supported;
        });
    if (found == Impl::supportedRngNames.end()) return nullptr;
    const std::size_t index = static_cast<std::size_t>(
        std::distance(Impl::supportedRngNames.begin(), found));
    return &impl->rngStreams[index];
}
std::uint32_t CandidateMap::nextEntityUid() const { return impl->nextEntityUid; }
std::uint32_t CandidateMap::nextItemUid() const { return impl->nextItemUid; }
map_t& CandidateMap::mapForActivation() { return impl->map; }

bool prepareCheckpointCandidate(const AutomatiaBugCapsule::Json& runtimeState,
    const std::string& expectedMapInstance,
    std::unique_ptr<CandidateMap>& candidate, std::string& error)
{
    candidate.reset();
    try
    {
        if (!runtimeState.is_object() || !runtimeState.contains("tick")
            || !runtimeState["tick"].is_number_unsigned()
            || !AutomatiaBugCapsule::validateFullRuntimeState(runtimeState,
                expectedMapInstance, runtimeState["tick"].get<std::uint64_t>(), error))
        {
            if (error.empty()) error = "checkpoint runtime state is missing a valid tick";
            return false;
        }
        if (!runtimeState.contains("engine_object_graph")
            || !AutomatiaRuntimeGraph::validateRegisteredObjectGraphPayload(
                runtimeState["engine_object_graph"], expectedMapInstance, error))
        {
            if (error.empty()) error = "checkpoint engine object graph is missing";
            return false;
        }
        const auto& bindings = runtimeState.at("engine_object_graph").at("player_bindings");
        if (bindings.empty() || bindings.size() > MAXPLAYERS)
        {
            error = "native startup requires a bounded nonempty Player binding roster";
            return false;
        }
        const auto& allocators = runtimeState.at("allocators");
        // Constructor cursors seed temporary allocations. The graph restores
        // exact captured cursors after constructing existing UID identities.
        // Starting at the saved *next* Item UID incorrectly excludes every
        // previously allocated inventory/equipment Item from candidate ownership.
        auto staged = std::make_unique<CandidateMap>(expectedMapInstance, 1, 1);
        if (!staged->restoreRuntimeGraph(runtimeState.at("engine_object_graph"),
            runtimeState, expectedMapInstance, error)
            || !staged->validate(error) || !staged->rngStreamsReady()
            || staged->nextEntityUid()
                != allocators.at("entity_uids_next").get<std::uint32_t>()
            || staged->nextItemUid()
                != allocators.at("item_uids_next").get<std::uint32_t>())
        {
            if (error.empty()) error = "checkpoint candidate has incomplete Player, RNG, or allocator state";
            return false;
        }
        const std::vector<std::int32_t> restoredSlots = staged->playerSlots();
        if (restoredSlots.size() != bindings.size())
        {
            error = "checkpoint candidate did not reconstruct every recorded Player slot";
            return false;
        }
        for (std::size_t index = 0; index < restoredSlots.size(); ++index)
        {
            const std::int32_t slot = restoredSlots[index];
            const Player* const player = staged->productionPlayer(slot);
            const Stat* const stats = staged->productionStat(slot);
            const auto* state = staged->playerState(slot);
            if (!player || !stats || !state || state->slot != slot
                || bindings[index].value("player_index", MAXPLAYERS)
                    != static_cast<std::uint32_t>(slot)
                || bindings[index].value("entity_uid", 0U) != state->entityUid
                || player->getPlayerNum() != slot || !player->entity
                || player->entity->getUID() != state->entityUid
                || player->entity->getStats() != stats)
            {
                error = "checkpoint candidate Player/Stat slot roster is incomplete or inconsistent";
                return false;
            }
        }
        candidate = std::move(staged);
        error.clear();
        return true;
    }
    catch (const std::exception& exception)
    {
        error = std::string("checkpoint candidate reconstruction failed: ") + exception.what();
        return false;
    }
}

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
void CandidateMap::setFailurePoint(
    const AutomatiaDetachedConstructionFailurePoint point)
{
    impl->failurePoint = point;
}
#endif
}
