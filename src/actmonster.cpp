/*-------------------------------------------------------------------------------

	BARONY
	File: actmonster.cpp
	Desc: behavior function for monsters

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "game.hpp"
#include "stat.hpp"
#include "messages.hpp"
#include "entity.hpp"
#include "items.hpp"
#include "monster.hpp"
#include "engine/audio/sound.hpp"
#include "shops.hpp"
#include "interface/interface.hpp"
#include "magic/magic.hpp"
#include "net.hpp"
#include "paths.hpp"
#include "follower_vertical_navigation.hpp"
#include "hostile_vertical_navigation.hpp"
#include "world_state.hpp"
#include "collision.hpp"
#include "player.hpp"
#include "colors.hpp"
#include "scores.hpp"
#include "mod_tools.hpp"
#include "ui/MainMenu.hpp"
#include "menu.hpp"
#include "custom_dialogue_document.hpp"
#ifdef SAM_FRAMEWORK_ENABLED
#include "sam/framework/sam_loot.hpp"
#include "sam/framework/sam_races.hpp"
#endif
#include "quest_ownership.hpp"
#ifdef SAM_FRAMEWORK_ENABLED
#include "sam/sam_item_registry_foundation.hpp"
#endif
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <algorithm>
#include <cctype>
#include <utility>
#include "json.hpp"
float limbs[NUMMONSTERS][30][3];

/*
 * Authored squad fields stored in existing serialized MISC_FLAGS.
 */
static constexpr int STAT_FLAG_AUTHORED_SQUAD_ID = 12;
static constexpr int STAT_FLAG_AUTHORED_SQUAD_OPTIONS = 13;
static constexpr int STAT_FLAG_AUTHORED_ELITE_PRESET = 14;
static constexpr int STAT_FLAG_AUTHORED_SQUAD_DEFEAT_ID = 15;

enum AuthoredSquadOptions : int
{
	AUTHORED_SQUAD_ROLE_MASK = 0x3,
	AUTHORED_SQUAD_ROLE_NONE = 0,
	AUTHORED_SQUAD_ROLE_LEADER = 1,
	AUTHORED_SQUAD_ROLE_MEMBER = 2,
	AUTHORED_SQUAD_FOLLOW_LEADER = 1 << 2,
	AUTHORED_SQUAD_ASSIST = 1 << 3,
	AUTHORED_SQUAD_SHARED_ALERT = 1 << 4,
	AUTHORED_SQUAD_WAKE_TOGETHER = 1 << 5
};
/*
 * One node in an authored custom-dialogue graph.
 *
 * Stage 4 supports automatic node-to-node progression. Choices,
 * conditions, and actions will be added in later stages.
 */
struct CustomDialogueChoice
{
	std::string id;
	std::string text;
	Sint32 nextNode = 0;
	bool once = false;

	bool questStart = false;
	bool questAccept = false;
	bool questComplete = false;
	bool questFail = false;
	Sint32 questStage = -1;

	Sint32 rewardGold = 0;
	Sint32 removeGold = 0;

	std::string removeItem;
	std::string removeItemStableID;
	Sint32 removeItemCount = 0;
	std::string rewardItem;
	std::string rewardItemStableID;
	Sint32 rewardItemCount = 0;

	Sint32 statusEffectID = -1;
	Sint32 statusEffectDurationSeconds = 30;
	Sint32 statusEffectStrength = 1;
	bool statusEffectEnabled = true;

	std::string setWorldFlagID;
	bool setWorldFlagValue = false;

	std::string setNPCFlagID;
	bool setNPCFlagValue = false;

	std::string setWorldVariableID;
	Sint32 setWorldVariableValue = 0;

	std::string addWorldVariableID;
	Sint32 addWorldVariableAmount = 0;

	std::string setNPCVariableID;
	Sint32 setNPCVariableValue = 0;

	std::string addNPCVariableID;
	Sint32 addNPCVariableAmount = 0;

	std::string setQuestVariableID;
	Sint32 setQuestVariableValue = 0;
	std::string addQuestVariableID;
	Sint32 addQuestVariableAmount = 0;

	std::string completeObjectiveID;
	std::string clearObjectiveID;
	bool resetQuest = false;
	bool recruitNPC = false;

	bool hasPowerTileAction = false;
	Sint32 powerTileX = 0;
	Sint32 powerTileY = 0;
	bool powerTileEnabled = true;

	/*
	 * Optional condition controlling whether this choice is visible.
	 * Choice conditions never consume items or gold; they only filter
	 * the options sent to the local or remote player's UI.
	 */
	std::string conditionType;

	std::string conditionItem;
	std::string conditionItemStableID;
	Sint32 conditionItemCount = 1;

	std::string conditionQuestID;
	Sint32 conditionQuestStage = 0;

	std::string conditionStoryID;
	Sint32 conditionStoryValue = 0;
	bool conditionFlagValue = true;

	Sint32 conditionGoldAmount = 0;
	std::string conditionComparison = "equals";

	std::string conditionObjectiveID;

    // Additional authored requirements. Every entry must pass (logical AND).
    std::vector<CustomDialogueChoice> additionalConditions;
};

struct CustomDialogueNode
{
    Sint32 id = 0;
    Sint32 nextNode = 0;
    std::string text;

    /*
     * Optional Stage 5 inventory condition.
     *
     * When conditionItem is non-empty, the condition is evaluated before
     * displaying this node:
     *
     * - hasItemNode is selected when the player owns enough items.
     * - missingItemNode is selected otherwise.
     * - consumeConditionItem removes the requested quantity on success.
     */
    /*
     * Optional condition evaluated before displaying this node.
     *
     * Supported in Stage 9:
     * - has_item
     * - quest_completed
     * - quest_stage
     * - world_flag
     * - world_variable
     * - npc_flag
     * - npc_variable
     * - quest_started
     * - quest_accepted
     * - quest_failed
     * - has_gold
     * - node_seen
     */
    std::string conditionType;

    std::string conditionItem;
    std::string conditionItemStableID;
    Sint32 conditionItemCount = 1;
    bool consumeConditionItem = false;

    std::string conditionQuestID;
    Sint32 conditionQuestStage = 0;

    std::string conditionStoryID;
    Sint32 conditionStoryValue = 0;
    bool conditionFlagValue = true;

    Sint32 conditionGoldAmount = 0;
    bool consumeConditionGold = false;

    std::string conditionSeenNodeID;

    std::string conditionComparison = "equals";

    Sint32 conditionTrueNode = 0;
    Sint32 conditionFalseNode = 0;

    /*
     * Optional one-time Stage 6 quest actions.
     */
    std::string actionID;
    bool questAccept = false;
    bool questComplete = false;
    Sint32 questStage = -1;

    /*
     * Stage 7/8 one-time player rewards.
     */
    Sint32 rewardGold = 0;

    std::string rewardItem;
    std::string rewardItemStableID;
    Sint32 rewardItemCount = 0;

    /*
     * Stage 10 generalized persistent story actions.
     *
     * Empty IDs mean that action is not present.
     */
    std::string setWorldFlagID;
    bool setWorldFlagValue = false;

    std::string setWorldVariableID;
    Sint32 setWorldVariableValue = 0;

    std::string addWorldVariableID;
    Sint32 addWorldVariableAmount = 0;

    std::string setNPCFlagID;
    bool setNPCFlagValue = false;

    std::string setNPCVariableID;
    Sint32 setNPCVariableValue = 0;

	std::vector<CustomDialogueChoice> choices;
};

/*
 * One authored custom-dialogue graph loaded from JSON.
 */

struct CustomDialogueQuestObjective
{
    std::string id;
    std::string text;
    std::string completedText;
    std::string progressVariable;
    Sint32 defeatID = 0;

    Sint32 stage = 0;
    Sint32 target = 1;
    bool optional = false;

    std::string markerMap;
    Sint32 markerX = -1;
    Sint32 markerY = -1;
    Sint32 markerPlayableFloor = 0;
    bool markerWholeColumn = true;
};

struct CustomDialogueDefinition
{
    bool loaded = false;
    bool valid = false;

    std::string dialogueID;
    std::string questID;

    std::string questTitle;
    std::string questSummary;
    std::string questObjective;
    std::string questCompletedText;
    std::string questFailedText;

    std::string questOriginLabel;
    std::string questOriginMap;
    Sint32 questOriginX = -1;
    Sint32 questOriginY = -1;
    Sint32 questOriginPlayableFloor = 0;
    bool questOriginWholeColumn = true;
    bool questOriginTrackNPC = false;
    Sint32 questOriginPersistentID = 0;

    int dialogueSchemaVersion =
        AutomatiaQuest::LEGACY_DIALOGUE_SCHEMA_VERSION;
    std::string questAuthoredScope = "player";
    std::string questScope = "player";
    bool questRepeatable = false;

    std::vector<CustomDialogueQuestObjective>
        questObjectives;

    Sint32 startNode = 0;

    std::unordered_map<
        Sint32,
        CustomDialogueNode
    > nodes;
};

static AutomatiaQuest::Definition customDialogueQuestRegistryDefinition(
    const CustomDialogueDefinition& source
)
{
    AutomatiaQuest::Definition result;
    result.questId = source.questID;
    result.dialogueId = source.dialogueID;
    result.title = source.questTitle;
    result.summary = source.questSummary;
    result.objective = source.questObjective;
    result.completedText = source.questCompletedText;
    result.failedText = source.questFailedText;
    result.originLabel = source.questOriginLabel;
    result.originMap = source.questOriginMap;
    result.originX = source.questOriginX;
    result.originY = source.questOriginY;
    result.originPlayableFloor = source.questOriginPlayableFloor;
    result.originWholeColumn = source.questOriginWholeColumn;
    result.originTrackNpc = source.questOriginTrackNPC;
    result.originPersistentId = source.questOriginPersistentID;
    result.dialogueSchemaVersion = source.dialogueSchemaVersion;
    (void)AutomatiaQuest::scopeFromName(
        source.questAuthoredScope, result.authoredScope);
    result.repeatable = source.questRepeatable;
    result.objectives.reserve(source.questObjectives.size());
    for (const CustomDialogueQuestObjective& sourceObjective :
        source.questObjectives)
    {
        AutomatiaQuest::ObjectiveDefinition objective;
        objective.id = sourceObjective.id;
        objective.text = sourceObjective.text;
        objective.completedText = sourceObjective.completedText;
        objective.progressVariable = sourceObjective.progressVariable;
        objective.stage = sourceObjective.stage;
        objective.target = sourceObjective.target;
        objective.defeatId = sourceObjective.defeatID;
        objective.optional = sourceObjective.optional;
        objective.markerMap = sourceObjective.markerMap;
        objective.markerX = sourceObjective.markerX;
        objective.markerY = sourceObjective.markerY;
        objective.markerPlayableFloor = sourceObjective.markerPlayableFloor;
        objective.markerWholeColumn = sourceObjective.markerWholeColumn;
        result.objectives.push_back(std::move(objective));
    }
    return result;
}

/*
 * Dialogue definitions are immutable authored data, so they can be
 * cached for the active process.
 *
 * Mutable quest/NPC progress remains in the persistent story registry
 * implemented in game.cpp.
 */
static std::unordered_map<
    std::string,
    CustomDialogueDefinition
> customDialogueDefinitionCache;

/*
 * Quest-manifest loading is attempted once per active process.
 * The manifest preloads authored dialogue definitions so the journal
 * does not depend on which NPC happened to be opened first.
 */
static bool customDialogueQuestManifestLoadAttempted = false;
static bool customDialogueQuestManifestLoaded = false;

struct PendingCustomDialogueChoiceState
{
	bool active = false;
	Uint32 npcUID = 0;
	Sint32 npcPersistentID = 0;
	std::string sourceMap;
	std::string dialogueID;
	Sint32 nodeID = 0;
	std::vector<CustomDialogueChoice> choices;
};

static PendingCustomDialogueChoiceState
	pendingCustomDialogueChoices[MAXPLAYERS];

bool customDialogueHasPendingChoiceForPlayer(const int player) noexcept
{
	return player >= 0 && player < MAXPLAYERS
		&& pendingCustomDialogueChoices[player].active;
}

#if defined(AUTOMATIA_GAME_TEST_SEAMS)
void automatiaSetPendingCustomDialogueChoiceForTesting(
	const int player,
	const bool active
) noexcept
{
	if (player >= 0 && player < MAXPLAYERS)
	{
		pendingCustomDialogueChoices[player].active = active;
	}
}
#endif

/*
 * Normalize an editor-authored dialogue ID before using it as a file
 * name or cache key.
 *
 * This intentionally matches the general rules used by the persistent
 * story registry:
 *
 * - lowercase
 * - letters and numbers allowed
 * - underscore, hyphen, and period allowed
 * - spaces and unsupported punctuation become underscores
 */
static std::string normalizeCustomDialogueID(
    const std::string& id
)
{
    std::string result;
    result.reserve(id.length());

    bool previousWasSeparator = false;

    for ( const unsigned char character : id )
    {
        if ( std::isalnum(character)
            || character == '_'
            || character == '-'
            || character == '.' )
        {
            result.push_back(
                static_cast<char>(
                    std::tolower(character)
                )
            );

            previousWasSeparator = false;
        }
        else if ( !result.empty()
            && !previousWasSeparator )
        {
            result.push_back('_');
            previousWasSeparator = true;
        }
    }

    while ( !result.empty()
        && result.back() == '_' )
    {
        result.pop_back();
    }

    return result;
}

/* Resolve legacy aliases, vanilla ItemType strings, or persistent S.A.M IDs. */
static bool resolveCustomDialogueItemType(
    const std::string& rawItemName,
    const std::string& stableItemID,
    ItemType& itemType
)
{
    /*
     * S.A.M runtime numbers are assigned per session. Dialogue files retain
     * the stable namespaced ID and resolve it only against the live catalog.
     * An unresolved stable ID never falls back to an unrelated vanilla item.
     */
    if ( !stableItemID.empty() )
    {
        if ( !automatia::dialogue::isSafeStableItemID(stableItemID) )
        {
            return false;
        }
#ifdef SAM_FRAMEWORK_ENABLED
        const int runtimeID =
            SAMItemRegistryFoundation::runtimeIdForStableId(stableItemID);
        if ( SAMItemRegistryFoundation::isRegisteredRuntimeItemId(runtimeID) )
        {
            itemType = static_cast<ItemType>(runtimeID);
            return true;
        }
#endif
        return false;
    }

    const std::string itemName =
        normalizeCustomDialogueID(rawItemName);

    if ( !itemName.empty()
        && std::all_of(
            itemName.begin(),
            itemName.end(),
            [](const unsigned char character)
            {
                return std::isdigit(character);
            }
        ) )
    {
        const long numericID =
            std::strtol(
                itemName.c_str(),
                nullptr,
                10
            );

        if ( numericID >= 0
            && numericID < NUMITEMS )
        {
            itemType =
                static_cast<ItemType>(
                    numericID
                );
            return true;
        }

        return false;
    }

    if ( itemName == "torch"
        || itemName == "tool_torch" )
    {
        itemType = TOOL_TORCH;
        return true;
    }

    if ( itemName == "healing_potion"
        || itemName == "potion_healing" )
    {
        itemType = POTION_HEALING;
        return true;
    }

    return false;
}

static bool resolveCustomDialogueItemType(
    const std::string& rawItemName,
    ItemType& itemType
)
{
    return resolveCustomDialogueItemType(
        rawItemName,
        std::string{},
        itemType
    );
}

static bool parseCustomDialogueItemReference(
    const rapidjson::Value& reference,
    std::string& rawItemName,
    std::string& stableItemID,
    Sint32& count
)
{
    if ( !reference.IsObject() )
    {
        return false;
    }

    rawItemName.clear();
    stableItemID.clear();
    if ( reference.HasMember("item") )
    {
        if ( !reference["item"].IsString() )
        {
            return false;
        }
        rawItemName = reference["item"].GetString();
    }
    if ( reference.HasMember("stable_id") )
    {
        if ( !reference["stable_id"].IsString()
            || !automatia::dialogue::isSafeStableItemID(
                reference["stable_id"].GetString()) )
        {
            return false;
        }
        stableItemID = reference["stable_id"].GetString();
    }
    if ( rawItemName.empty() && stableItemID.empty() )
    {
        return false;
    }

    count = 1;
    if ( reference.HasMember("count") )
    {
        if ( !reference["count"].IsInt()
            || reference["count"].GetInt() <= 0 )
        {
            return false;
        }
        count = reference["count"].GetInt();
    }

    /* A stable reference may become available after the mod catalog is loaded.
     * Validate legacy vanilla/alias references immediately. */
    if ( stableItemID.empty() )
    {
        ItemType ignored = TOOL_TORCH;
        if ( !resolveCustomDialogueItemType(rawItemName, ignored) )
        {
            return false;
        }
    }
    return true;
}

static const std::string& customDialogueItemReferenceLabel(
    const std::string& rawItemName,
    const std::string& stableItemID
)
{
    return stableItemID.empty() ? rawItemName : stableItemID;
}


/* Rewards use the same identity resolver as conditions and costs. */
static bool resolveCustomDialogueRewardItemType(
    const std::string& rawItemName,
    const std::string& stableItemID,
    ItemType& itemType
)
{
    return resolveCustomDialogueItemType(
        rawItemName,
        stableItemID,
        itemType
    );
}

static Item* findCustomDialoguePlayerItem(
    const int player,
    const ItemType itemType,
    const Sint32 requiredCount
)
{
    if ( player < 0
        || player >= MAXPLAYERS
        || !stats[player]
        || requiredCount <= 0 )
    {
        return nullptr;
    }

    for ( node_t* node =
            stats[player]->inventory.first;
        node;
        node = node->next )
    {
        Item* item =
            static_cast<Item*>(node->element);

        if ( item
            && item->type == itemType
            && item->count >= requiredCount )
        {
            return item;
        }
    }

    return nullptr;
}

static bool consumeCustomDialoguePlayerItem(
    const int player,
    Item*& item,
    const Sint32 amount
)
{
    if ( amount <= 0 )
    {
        return true;
    }

    for ( Sint32 count = 0;
        count < amount;
        ++count )
    {
        if ( !item )
        {
            return false;
        }

        const Sint32 previousCount =
            item->count;

        consumeItem(item, player);

        if ( item
            && item->count == previousCount )
        {
            return false;
        }
    }

    return true;
}


static int applyCustomDialoguePowerTileAction(
	const Sint32 tileX,
	const Sint32 tileY,
	const bool powered
)
{
	int affected = 0;

	if ( multiplayer == CLIENT || !map.entities )
	{
		return affected;
	}

	for ( node_t* node = map.entities->first;
		node != nullptr;
		node = node->next )
	{
		Entity* entity = static_cast<Entity*>(node->element);

		if ( !entity )
		{
			continue;
		}

		const Sint32 entityTileX =
			static_cast<Sint32>(entity->x / 16.0);
		const Sint32 entityTileY =
			static_cast<Sint32>(entity->y / 16.0);

		if ( entityTileX != tileX || entityTileY != tileY )
		{
			continue;
		}

		if ( powered )
		{
			entity->circuitPowerOn();
			entity->mechanismPowerOn();
		}
		else
		{
			entity->circuitPowerOff();
			entity->mechanismPowerOff();
		}

		entity->updateCircuitNeighbors();
		++affected;
	}

	return affected;
}

static bool evaluateCustomDialogueChoiceCondition(
	const CustomDialogueChoice& choice,
	const int player,
	const std::string& sourceMap,
	const Sint32 npcPersistentID
)
{
    for ( const CustomDialogueChoice& additional : choice.additionalConditions )
    {
        if ( !evaluateCustomDialogueChoiceCondition(
                additional, player, sourceMap, npcPersistentID) )
        {
            return false;
        }
    }

	if ( choice.conditionType.empty() )
	{
		return true;
	}

	if ( choice.conditionType == "has_item" )
	{
		ItemType itemType =
			TOOL_TORCH;

		if ( !resolveCustomDialogueItemType(
				choice.conditionItem,
				choice.conditionItemStableID,
				itemType
			) )
		{
			return false;
		}

		return findCustomDialoguePlayerItem(
			player,
			itemType,
			choice.conditionItemCount
		) != nullptr;
	}

	if ( choice.conditionType == "has_gold" )
	{
		return stats[player]
			&& stats[player]->GOLD
				>= choice.conditionGoldAmount;
	}

	if ( choice.conditionType == "quest_started" )
	{
		return persistentStoryQuestIsStarted(
			player,
			choice.conditionQuestID
		);
	}

	if ( choice.conditionType == "quest_accepted" )
	{
		return persistentStoryQuestIsAccepted(
			player,
			choice.conditionQuestID
		);
	}

	if ( choice.conditionType == "quest_completed" )
	{
		return persistentStoryQuestIsCompleted(
			player,
			choice.conditionQuestID
		);
	}

	if ( choice.conditionType == "quest_failed" )
	{
		return persistentStoryQuestIsFailed(
			player,
			choice.conditionQuestID
		);
	}

	if ( choice.conditionType == "quest_stage" )
	{
		const Sint32 value =
			persistentStoryGetQuestStage(
				player,
				choice.conditionQuestID,
				0
			);

		if ( choice.conditionComparison
			== "not_equals" )
		{
			return value
				!= choice.conditionQuestStage;
		}

		if ( choice.conditionComparison
			== "at_least" )
		{
			return value
				>= choice.conditionQuestStage;
		}

		if ( choice.conditionComparison
			== "at_most" )
		{
			return value
				<= choice.conditionQuestStage;
		}

		return value
			== choice.conditionQuestStage;
	}

	if ( choice.conditionType == "objective_completed" )
	{
		return persistentStoryQuestObjectiveIsCompleted(
			player,
			choice.conditionQuestID,
			choice.conditionObjectiveID
		);
	}

	if ( choice.conditionType == "objective_incomplete" )
	{
		return !persistentStoryQuestObjectiveIsCompleted(
			player,
			choice.conditionQuestID,
			choice.conditionObjectiveID
		);
	}

	if ( choice.conditionType == "world_flag" )
	{
		return persistentStoryGetWorldFlag(
			choice.conditionStoryID
		) == choice.conditionFlagValue;
	}

	if ( choice.conditionType == "npc_flag" )
	{
		return persistentStoryGetNPCFlag(
			player,
			sourceMap,
			npcPersistentID,
			choice.conditionStoryID
		) == choice.conditionFlagValue;
	}

	if ( choice.conditionType == "world_variable"
		|| choice.conditionType == "npc_variable" )
	{
		const Sint32 value =
			choice.conditionType == "world_variable"
			? persistentStoryGetWorldVariable(
				choice.conditionStoryID,
				0
			)
			: persistentStoryGetNPCVariable(
				player,
				sourceMap,
				npcPersistentID,
				choice.conditionStoryID,
				0
			);

		if ( choice.conditionComparison
			== "not_equals" )
		{
			return value
				!= choice.conditionStoryValue;
		}

		if ( choice.conditionComparison
			== "at_least" )
		{
			return value
				>= choice.conditionStoryValue;
		}

		if ( choice.conditionComparison
			== "at_most" )
		{
			return value
				<= choice.conditionStoryValue;
		}

		return value
			== choice.conditionStoryValue;
	}

	return false;
}

static bool parseCustomDialogueChoiceConditionValue(
    const rapidjson::Value& condition,
    CustomDialogueChoice& choice
)
{
    if ( !condition.IsObject()
        || !condition.HasMember("type")
        || !condition["type"].IsString() )
    {
        return false;
    }

    choice.conditionType = normalizeCustomDialogueID(condition["type"].GetString());
    if ( choice.conditionType == "has_item" )
    {
        if ( !parseCustomDialogueItemReference(
                condition,
                choice.conditionItem,
                choice.conditionItemStableID,
                choice.conditionItemCount) ) return false;
    }
    else if ( choice.conditionType == "has_gold" )
    {
        if ( !condition.HasMember("amount") || !condition["amount"].IsInt()
            || condition["amount"].GetInt() < 0 ) return false;
        choice.conditionGoldAmount = condition["amount"].GetInt();
    }
    else if ( choice.conditionType == "quest_started"
        || choice.conditionType == "quest_accepted"
        || choice.conditionType == "quest_completed"
        || choice.conditionType == "quest_failed" )
    {
        if ( !condition.HasMember("quest") || !condition["quest"].IsString() ) return false;
        choice.conditionQuestID = normalizeCustomDialogueID(condition["quest"].GetString());
    }
    else if ( choice.conditionType == "quest_stage" )
    {
        if ( !condition.HasMember("quest") || !condition["quest"].IsString()
            || !condition.HasMember("stage") || !condition["stage"].IsInt() ) return false;
        choice.conditionQuestID = normalizeCustomDialogueID(condition["quest"].GetString());
        choice.conditionQuestStage = condition["stage"].GetInt();
    }
    else if ( choice.conditionType == "objective_completed"
        || choice.conditionType == "objective_incomplete" )
    {
        if ( !condition.HasMember("quest") || !condition["quest"].IsString()
            || !condition.HasMember("objective") || !condition["objective"].IsString() ) return false;
        choice.conditionQuestID = normalizeCustomDialogueID(condition["quest"].GetString());
        choice.conditionObjectiveID = normalizeCustomDialogueID(condition["objective"].GetString());
        if ( choice.conditionQuestID.empty() || choice.conditionObjectiveID.empty() ) return false;
    }
    else if ( choice.conditionType == "world_flag" || choice.conditionType == "npc_flag" )
    {
        if ( !condition.HasMember("id") || !condition["id"].IsString() ) return false;
        choice.conditionStoryID = normalizeCustomDialogueID(condition["id"].GetString());
        choice.conditionFlagValue = true;
        if ( condition.HasMember("value") )
        {
            if ( !condition["value"].IsBool() ) return false;
            choice.conditionFlagValue = condition["value"].GetBool();
        }
    }
    else if ( choice.conditionType == "world_variable" || choice.conditionType == "npc_variable" )
    {
        if ( !condition.HasMember("id") || !condition["id"].IsString()
            || !condition.HasMember("value") || !condition["value"].IsInt() ) return false;
        choice.conditionStoryID = normalizeCustomDialogueID(condition["id"].GetString());
        choice.conditionStoryValue = condition["value"].GetInt();
    }
    else
    {
        return false;
    }

    if ( condition.HasMember("comparison") )
    {
        if ( !condition["comparison"].IsString() ) return false;
        choice.conditionComparison = normalizeCustomDialogueID(condition["comparison"].GetString());
    }
    return choice.conditionComparison == "equals"
        || choice.conditionComparison == "not_equals"
        || choice.conditionComparison == "at_least"
        || choice.conditionComparison == "at_most";
}

static CustomDialogueDefinition loadCustomDialogueDefinition(
    const std::string& rawDialogueID
)
{
    CustomDialogueDefinition definition;
    definition.loaded = true;

    definition.dialogueID =
        normalizeCustomDialogueID(rawDialogueID);

    if ( definition.dialogueID.empty() )
    {
        printlog(
            "[Custom Dialogue] Refused to load an empty dialogue ID."
        );

        return definition;
    }

    const std::string relativeDialoguePath =
        "dialogue/"
        + definition.dialogueID
        + ".json";

    const std::string dataDialoguePath =
        "data/dialogue/"
        + definition.dialogueID
        + ".json";

    std::string realPath;

    if ( const char* realDirectory =
            PHYSFS_getRealDir(relativeDialoguePath.c_str()) )
    {
        realPath = realDirectory;

        if ( !realPath.empty()
            && realPath.back() != '/'
            && realPath.back() != '\\' )
        {
            realPath += PHYSFS_getDirSeparator();
        }

        realPath += relativeDialoguePath;
    }
    else if ( const char* realDirectory =
            PHYSFS_getRealDir(dataDialoguePath.c_str()) )
    {
        realPath = realDirectory;

        if ( !realPath.empty()
            && realPath.back() != '/'
            && realPath.back() != '\\' )
        {
            realPath += PHYSFS_getDirSeparator();
        }

        realPath += dataDialoguePath;
    }
    else
    {
        const std::string datadirRoot =
            datadir && datadir[0]
                ? datadir
                : "./";

        const std::string directRelativePath =
            datadirRoot
            + "/dialogue/"
            + definition.dialogueID
            + ".json";

        const std::string directDataPath =
            datadirRoot
            + "/data/dialogue/"
            + definition.dialogueID
            + ".json";

        File* testFile =
            FileIO::open(
                directRelativePath.c_str(),
                "rb"
            );

        if ( testFile )
        {
            FileIO::close(testFile);
            realPath = directRelativePath;
        }
        else
        {
            testFile =
                FileIO::open(
                    directDataPath.c_str(),
                    "rb"
                );

            if ( testFile )
            {
                FileIO::close(testFile);
                realPath = directDataPath;
            }
        }
    }

    if ( realPath.empty() )
    {
        printlog(
            "[Custom Dialogue] Could not locate '%s' or '%s'. datadir='%s'.",
            relativeDialoguePath.c_str(),
            dataDialoguePath.c_str(),
            datadir ? datadir : "(null)"
        );

        return definition;
    }

    printlog(
        "[Custom Dialogue] Opening real file path '%s'.",
        realPath.c_str()
    );

    File* file =
        FileIO::open(
            realPath.c_str(),
            "rb"
        );

    if ( !file )
    {
        printlog(
            "[Custom Dialogue] File was located but could not be opened: '%s'.",
            realPath.c_str()
        );

        return definition;
    }

    constexpr size_t maximumFileLength =
        64 * 1024;

    char buffer[maximumFileLength + 1];

    const size_t bytesRead =
        file->read(
            buffer,
            sizeof(char),
            maximumFileLength
        );

    FileIO::close(file);

    if ( bytesRead == 0 )
    {
        printlog(
            "[Custom Dialogue] JSON file '%s' is empty.",
            realPath.c_str()
        );

        return definition;
    }

    buffer[bytesRead] = '\0';

    rapidjson::Document document;
    document.Parse(buffer);

    if ( document.HasParseError() )
    {
        printlog(
            "[Custom Dialogue] JSON syntax error in '%s' at byte %zu.",
            realPath.c_str(),
            static_cast<size_t>(
                document.GetErrorOffset()
            )
        );

        return definition;
    }

    if ( !document.IsObject() )
    {
        printlog(
            "[Custom Dialogue] Root value in '%s' must be a JSON object.",
            realPath.c_str()
        );

        return definition;
    }

    if ( !document.HasMember("version")
        || !document["version"].IsInt() )
    {
        printlog(
            "[Custom Dialogue] '%s' has no integer 'version' field.",
            realPath.c_str()
        );

        return definition;
    }

    definition.dialogueSchemaVersion =
        document["version"].GetInt();

    if ( definition.dialogueSchemaVersion
            < AutomatiaQuest::LEGACY_DIALOGUE_SCHEMA_VERSION
        || definition.dialogueSchemaVersion
            > AutomatiaQuest::CURRENT_DIALOGUE_SCHEMA_VERSION )
    {
        printlog(
            "[Custom Dialogue] '%s' uses unsupported dialogue version %d.",
            realPath.c_str(),
            definition.dialogueSchemaVersion
        );

        return definition;
    }

    if ( document.HasMember("quest_id") )
    {
        if ( !document["quest_id"].IsString() )
        {
            printlog(
                "[Custom Dialogue] '%s' field 'quest_id' must be a string.",
                realPath.c_str()
            );

            return definition;
        }

        definition.questID =
            normalizeCustomDialogueID(
                document["quest_id"].GetString()
            );

        if ( definition.questID.empty() )
        {
            printlog(
                "[Custom Dialogue] '%s' contains an empty quest ID.",
                realPath.c_str()
            );

            return definition;
        }
    }

    if ( document.HasMember("quest") )
    {
        const rapidjson::Value& quest = document["quest"];

        if ( !quest.IsObject() )
        {
            printlog(
                "[Custom Dialogue] '%s' field 'quest' must be an object.",
                realPath.c_str()
            );
            return definition;
        }

        auto readQuestText =
            [&realPath, &quest](
                const char* field,
                std::string& destination
            ) -> bool
            {
                if ( !quest.HasMember(field) )
                {
                    return true;
                }
                if ( !quest[field].IsString() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' quest field '%s' must be a string.",
                        realPath.c_str(),
                        field
                    );
                    return false;
                }
                destination = quest[field].GetString();
                return true;
            };

        if ( !readQuestText("title", definition.questTitle)
            || !readQuestText("summary", definition.questSummary)
            || !readQuestText("objective", definition.questObjective)
            || !readQuestText("completed_text", definition.questCompletedText)
            || !readQuestText("failed_text", definition.questFailedText) )
        {
            return definition;
        }


        if ( quest.HasMember("origin") )
        {
            const rapidjson::Value& origin = quest["origin"];
            if ( !origin.IsObject() )
            {
                printlog("[Custom Dialogue] '%s' quest origin must be an object.", realPath.c_str());
                return definition;
            }
            if ( origin.HasMember("label") )
            {
                if ( !origin["label"].IsString() ) { return definition; }
                definition.questOriginLabel = origin["label"].GetString();
            }
            if ( origin.HasMember("map") )
            {
                if ( !origin["map"].IsString() ) { return definition; }
                definition.questOriginMap =
                    normalizeCustomDialogueID(origin["map"].GetString());
            }
            if ( origin.HasMember("x") || origin.HasMember("y") )
            {
                if ( !origin.HasMember("x") || !origin["x"].IsInt()
                    || !origin.HasMember("y") || !origin["y"].IsInt() )
                {
                    return definition;
                }
                definition.questOriginX = origin["x"].GetInt();
                definition.questOriginY = origin["y"].GetInt();
            }
            if ( origin.HasMember("floor_visibility") )
            {
                if ( !origin["floor_visibility"].IsString() )
                {
                    return definition;
                }
                const std::string visibility = normalizeCustomDialogueID(
                    origin["floor_visibility"].GetString());
                if ( visibility == "same_floor" )
                {
                    definition.questOriginWholeColumn = false;
                }
                else if ( visibility == "column" )
                {
                    definition.questOriginWholeColumn = true;
                }
                else
                {
                    return definition;
                }
            }
            if ( origin.HasMember("playable_floor") )
            {
                if ( !origin["playable_floor"].IsInt()
                    || origin["playable_floor"].GetInt() < 0 )
                {
                    return definition;
                }
                definition.questOriginPlayableFloor =
                    origin["playable_floor"].GetInt();
            }
            if ( !definition.questOriginWholeColumn
                && !origin.HasMember("playable_floor") )
            {
                return definition;
            }
            if ( origin.HasMember("track_npc") )
            {
                if ( !origin["track_npc"].IsBool() )
                {
                    return definition;
                }
                definition.questOriginTrackNPC =
                    origin["track_npc"].GetBool();
            }
            if ( origin.HasMember("npc_persistent_id") )
            {
                if ( !origin["npc_persistent_id"].IsInt()
                    || origin["npc_persistent_id"].GetInt() <= 0 )
                {
                    return definition;
                }
                definition.questOriginPersistentID =
                    origin["npc_persistent_id"].GetInt();
            }
            if ( definition.questOriginTrackNPC
                && definition.questOriginPersistentID <= 0 )
            {
                printlog(
                    "[Custom Dialogue] '%s' dynamic quest origin requires positive npc_persistent_id.",
                    realPath.c_str()
                );
                return definition;
            }
        }

        if ( quest.HasMember("objectives") )
        {
            const rapidjson::Value& objectives =
                quest["objectives"];

            if ( !objectives.IsArray() )
            {
                printlog(
                    "[Custom Dialogue] '%s' quest objectives must be an array.",
                    realPath.c_str()
                );

                return definition;
            }

            std::unordered_set<std::string>
                objectiveIDs;

            for ( rapidjson::SizeType index = 0;
                index < objectives.Size();
                ++index )
            {
                const rapidjson::Value& objectiveValue =
                    objectives[index];

                if ( !objectiveValue.IsObject()
                    || !objectiveValue.HasMember("id")
                    || !objectiveValue["id"].IsString()
                    || !objectiveValue.HasMember("text")
                    || !objectiveValue["text"].IsString() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' quest objective %u requires string id and text.",
                        realPath.c_str(),
                        static_cast<unsigned int>(index)
                    );

                    return definition;
                }

                CustomDialogueQuestObjective objective;

                objective.id =
                    normalizeCustomDialogueID(
                        objectiveValue["id"].GetString()
                    );

                objective.text =
                    objectiveValue["text"].GetString();

                if ( objective.id.empty()
                    || objective.text.empty()
                    || objectiveIDs.find(objective.id)
                        != objectiveIDs.end() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' has an empty or duplicate objective ID at index %u.",
                        realPath.c_str(),
                        static_cast<unsigned int>(index)
                    );

                    return definition;
                }

                objectiveIDs.insert(objective.id);

                if ( objectiveValue.HasMember("completed_text") )
                {
                    if ( !objectiveValue["completed_text"].IsString() )
                    {
                        return definition;
                    }

                    objective.completedText =
                        objectiveValue["completed_text"].GetString();
                }

                if ( objectiveValue.HasMember("stage") )
                {
                    if ( !objectiveValue["stage"].IsInt() )
                    {
                        return definition;
                    }

                    objective.stage =
                        objectiveValue["stage"].GetInt();
                }

                if ( objectiveValue.HasMember("optional") )
                {
                    if ( !objectiveValue["optional"].IsBool() )
                    {
                        return definition;
                    }

                    objective.optional =
                        objectiveValue["optional"].GetBool();
                }

                if ( objectiveValue.HasMember("progress_variable") )
                {
                    if ( !objectiveValue["progress_variable"].IsString() )
                    {
                        return definition;
                    }
                    objective.progressVariable =
                        normalizeCustomDialogueID(
                            objectiveValue["progress_variable"].GetString()
                        );
                }

                if ( objectiveValue.HasMember("target") )
                {
                    if ( !objectiveValue["target"].IsInt()
                        || objectiveValue["target"].GetInt() <= 0 )
                    {
                        return definition;
                    }
                    objective.target = objectiveValue["target"].GetInt();
                }

                if ( objectiveValue.HasMember("defeat_id") )
                {
                    if ( !objectiveValue["defeat_id"].IsInt()
                        || objectiveValue["defeat_id"].GetInt() <= 0 )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' quest objective '%s' has an invalid defeat_id.",
                            realPath.c_str(),
                            objective.id.c_str()
                        );
                        return definition;
                    }

                    objective.defeatID =
                        objectiveValue["defeat_id"].GetInt();

                    if ( objective.progressVariable.empty() )
                    {
                        objective.progressVariable =
                            "defeat_" + objective.id;
                    }
                }

                if ( objectiveValue.HasMember("map_marker") )
                {
                    const rapidjson::Value& marker = objectiveValue["map_marker"];
                    if ( !marker.IsObject()
                        || !marker.HasMember("map") || !marker["map"].IsString()
                        || !marker.HasMember("x") || !marker["x"].IsInt()
                        || !marker.HasMember("y") || !marker["y"].IsInt() )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' quest objective '%s' has an invalid map_marker.",
                            realPath.c_str(), objective.id.c_str()
                        );
                        return definition;
                    }
                    objective.markerMap =
                        normalizeCustomDialogueID(marker["map"].GetString());
                    objective.markerX = marker["x"].GetInt();
                    objective.markerY = marker["y"].GetInt();
                    if ( objective.markerMap.empty()
                        || objective.markerX < 0 || objective.markerY < 0 )
                    {
                        return definition;
                    }
                    if ( marker.HasMember("floor_visibility") )
                    {
                        if ( !marker["floor_visibility"].IsString() )
                        {
                            return definition;
                        }
                        const std::string visibility = normalizeCustomDialogueID(
                            marker["floor_visibility"].GetString());
                        if ( visibility == "same_floor" )
                        {
                            objective.markerWholeColumn = false;
                        }
                        else if ( visibility == "column" )
                        {
                            objective.markerWholeColumn = true;
                        }
                        else
                        {
                            return definition;
                        }
                    }
                    if ( marker.HasMember("playable_floor") )
                    {
                        if ( !marker["playable_floor"].IsInt()
                            || marker["playable_floor"].GetInt() < 0 )
                        {
                            return definition;
                        }
                        objective.markerPlayableFloor =
                            marker["playable_floor"].GetInt();
                    }
                    if ( !objective.markerWholeColumn
                        && !marker.HasMember("playable_floor") )
                    {
                        return definition;
                    }
                }

                definition.questObjectives.push_back(
                    objective
                );
            }
        }


        if ( quest.HasMember("scope") )
        {
            if ( !quest["scope"].IsString() )
            {
                printlog(
                    "[Custom Dialogue] '%s' quest scope must be a string.",
                    realPath.c_str()
                );

                return definition;
            }

            definition.questAuthoredScope =
                normalizeCustomDialogueID(
                    quest["scope"].GetString()
                );

            if ( definition.questAuthoredScope != "player"
                && definition.questAuthoredScope != "party"
                && definition.questAuthoredScope != "world" )
            {
                printlog(
                    "[Custom Dialogue] '%s' uses unsupported quest scope '%s'.",
                    realPath.c_str(),
                    definition.questAuthoredScope.c_str()
                );

                return definition;
            }
        }

        if ( quest.HasMember("repeatable") )
        {
            if ( !quest["repeatable"].IsBool() )
            {
                printlog(
                    "[Custom Dialogue] '%s' quest repeatable must be Boolean.",
                    realPath.c_str()
                );

                return definition;
            }

            definition.questRepeatable =
                quest["repeatable"].GetBool();
        }

        definition.questScope = definition.questAuthoredScope;
        if ( definition.dialogueSchemaVersion
                < AutomatiaQuest::SHARED_OWNERSHIP_DIALOGUE_SCHEMA_VERSION
            && definition.questAuthoredScope != "player" )
        {
            printlog(
                "[Custom Dialogue] '%s' uses legacy schema %d; authored quest scope '%s' retains personal ownership until explicitly upgraded.",
                realPath.c_str(),
                definition.dialogueSchemaVersion,
                definition.questAuthoredScope.c_str()
            );
            definition.questScope = "player";
        }

        if ( definition.questID.empty() || definition.questTitle.empty() )
        {
            printlog(
                "[Custom Dialogue] '%s' quest metadata requires quest_id and a title.",
                realPath.c_str()
            );
            return definition;
        }
    }

    /*
     * Preserve compatibility with the Stage 3 one-line JSON format:
     *
     * {
     *     "version": 1,
     *     "text": "Hello."
     * }
     */
    if ( document.HasMember("text")
        && document["text"].IsString()
        && !document.HasMember("nodes") )
    {
        CustomDialogueNode node;
        node.id = 0;
        node.nextNode = 0;
        node.text = document["text"].GetString();

        if ( node.text.empty() )
        {
            printlog(
                "[Custom Dialogue] '%s' contains an empty dialogue text.",
                realPath.c_str()
            );

            return definition;
        }

        definition.startNode = 0;
        definition.nodes[node.id] = node;
        definition.valid = true;

        printlog(
            "[Custom Dialogue] Loaded Stage 3-compatible dialogue '%s' from '%s'.",
            definition.dialogueID.c_str(),
            realPath.c_str()
        );

        return definition;
    }

    if ( !document.HasMember("start_node")
        || !document["start_node"].IsInt() )
    {
        printlog(
            "[Custom Dialogue] '%s' has no integer 'start_node' field.",
            realPath.c_str()
        );

        return definition;
    }

    if ( !document.HasMember("nodes")
        || !document["nodes"].IsArray() )
    {
        printlog(
            "[Custom Dialogue] '%s' has no array 'nodes' field.",
            realPath.c_str()
        );

        return definition;
    }

    definition.startNode =
        document["start_node"].GetInt();

    const rapidjson::Value& nodes =
        document["nodes"];

    for ( rapidjson::SizeType index = 0;
        index < nodes.Size();
        ++index )
    {
        const rapidjson::Value& nodeValue =
            nodes[index];

        if ( !nodeValue.IsObject()
            || !nodeValue.HasMember("id")
            || !nodeValue["id"].IsInt()
            || !nodeValue.HasMember("text")
            || !nodeValue["text"].IsString() )
        {
            printlog(
                "[Custom Dialogue] '%s' node index %u must contain integer 'id' and string 'text'.",
                realPath.c_str(),
                static_cast<unsigned int>(index)
            );

            return definition;
        }

        CustomDialogueNode node;
        node.id = nodeValue["id"].GetInt();
        node.text = nodeValue["text"].GetString();

        if ( node.text.empty() )
        {
            printlog(
                "[Custom Dialogue] '%s' node %d contains empty text.",
                realPath.c_str(),
                node.id
            );

            return definition;
        }

        /*
         * A node without "next" repeats itself on later interactions.
         */
        node.nextNode = node.id;

        if ( nodeValue.HasMember("next") )
        {
            if ( !nodeValue["next"].IsInt() )
            {
                printlog(
                    "[Custom Dialogue] '%s' node %d has a non-integer 'next' field.",
                    realPath.c_str(),
                    node.id
                );

                return definition;
            }

            node.nextNode =
                nodeValue["next"].GetInt();
        }

        node.conditionTrueNode = node.id;
        node.conditionFalseNode = node.id;

        if ( nodeValue.HasMember("condition") )
        {
            const rapidjson::Value& condition =
                nodeValue["condition"];

            if ( !condition.IsObject()
                || !condition.HasMember("type")
                || !condition["type"].IsString() )
            {
                printlog(
                    "[Custom Dialogue] '%s' node %d has an invalid condition object.",
                    realPath.c_str(),
                    node.id
                );

                return definition;
            }

            node.conditionType =
                normalizeCustomDialogueID(
                    condition["type"].GetString()
                );

            if ( node.conditionType == "has_item" )
            {
                if ( !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d has_item condition requires an item/stable_id reference and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                if ( !parseCustomDialogueItemReference(
                        condition,
                        node.conditionItem,
                        node.conditionItemStableID,
                        node.conditionItemCount
                    ) )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d has an invalid item/stable_id condition reference.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                if ( condition.HasMember("consume") )
                {
                    if ( !condition["consume"].IsBool() )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' node %d condition 'consume' must be Boolean.",
                            realPath.c_str(),
                            node.id
                        );

                        return definition;
                    }

                    node.consumeConditionItem =
                        condition["consume"].GetBool();
                }
            }
            else if ( node.conditionType == "quest_completed" )
            {
                if ( !condition.HasMember("quest")
                    || !condition["quest"].IsString()
                    || !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d quest_completed condition requires string 'quest' and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionQuestID =
                    normalizeCustomDialogueID(
                        condition["quest"].GetString()
                    );

                if ( node.conditionQuestID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty condition quest ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }
            else if ( node.conditionType == "quest_stage" )
            {
                if ( !condition.HasMember("quest")
                    || !condition["quest"].IsString()
                    || !condition.HasMember("stage")
                    || !condition["stage"].IsInt()
                    || !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d quest_stage condition requires quest, stage, and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionQuestID =
                    normalizeCustomDialogueID(
                        condition["quest"].GetString()
                    );

                node.conditionQuestStage =
                    condition["stage"].GetInt();

                if ( node.conditionQuestID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty condition quest ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                if ( condition.HasMember("comparison") )
                {
                    if ( !condition["comparison"].IsString() )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' node %d condition comparison must be a string.",
                            realPath.c_str(),
                            node.id
                        );

                        return definition;
                    }

                    node.conditionComparison =
                        normalizeCustomDialogueID(
                            condition["comparison"].GetString()
                        );
                }

                if ( node.conditionComparison != "equals"
                    && node.conditionComparison != "at_least"
                    && node.conditionComparison != "at_most" )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d uses unsupported quest-stage comparison '%s'.",
                        realPath.c_str(),
                        node.id,
                        node.conditionComparison.c_str()
                    );

                    return definition;
                }
            }
            else if ( node.conditionType == "quest_started"
                || node.conditionType == "quest_accepted"
                || node.conditionType == "quest_failed" )
            {
                if ( !condition.HasMember("quest")
                    || !condition["quest"].IsString()
                    || !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d quest-state condition requires string 'quest' and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionQuestID =
                    normalizeCustomDialogueID(
                        condition["quest"].GetString()
                    );

                if ( node.conditionQuestID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty quest-state condition ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }
            else if ( node.conditionType == "has_gold" )
            {
                if ( !condition.HasMember("amount")
                    || !condition["amount"].IsInt()
                    || condition["amount"].GetInt() < 0
                    || !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d has_gold condition requires non-negative integer 'amount' and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionGoldAmount =
                    condition["amount"].GetInt();

                if ( condition.HasMember("consume") )
                {
                    if ( !condition["consume"].IsBool() )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' node %d has_gold 'consume' must be Boolean.",
                            realPath.c_str(),
                            node.id
                        );

                        return definition;
                    }

                    node.consumeConditionGold =
                        condition["consume"].GetBool();
                }
            }
            else if ( node.conditionType == "node_seen" )
            {
                if ( !condition.HasMember("node")
                    || !condition["node"].IsString()
                    || !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d node_seen condition requires string 'node' and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionSeenNodeID =
                    normalizeCustomDialogueID(
                        condition["node"].GetString()
                    );

                if ( node.conditionSeenNodeID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty node_seen ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }
            else if ( node.conditionType == "world_flag"
                || node.conditionType == "npc_flag" )
            {
                if ( !condition.HasMember("id")
                    || !condition["id"].IsString()
                    || !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d flag condition requires string 'id' and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionStoryID =
                    normalizeCustomDialogueID(
                        condition["id"].GetString()
                    );

                if ( node.conditionStoryID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty flag condition ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionFlagValue = true;

                if ( condition.HasMember("value") )
                {
                    if ( !condition["value"].IsBool() )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' node %d flag condition 'value' must be Boolean.",
                            realPath.c_str(),
                            node.id
                        );

                        return definition;
                    }

                    node.conditionFlagValue =
                        condition["value"].GetBool();
                }
            }
            else if ( node.conditionType == "world_variable"
                || node.conditionType == "npc_variable" )
            {
                if ( !condition.HasMember("id")
                    || !condition["id"].IsString()
                    || !condition.HasMember("value")
                    || !condition["value"].IsInt()
                    || !condition.HasMember("true_node")
                    || !condition["true_node"].IsInt()
                    || !condition.HasMember("false_node")
                    || !condition["false_node"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d variable condition requires string 'id', integer 'value', and integer true/false nodes.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.conditionStoryID =
                    normalizeCustomDialogueID(
                        condition["id"].GetString()
                    );

                node.conditionStoryValue =
                    condition["value"].GetInt();

                if ( node.conditionStoryID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty variable condition ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                if ( condition.HasMember("comparison") )
                {
                    if ( !condition["comparison"].IsString() )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' node %d variable comparison must be a string.",
                            realPath.c_str(),
                            node.id
                        );

                        return definition;
                    }

                    node.conditionComparison =
                        normalizeCustomDialogueID(
                            condition["comparison"].GetString()
                        );
                }

                if ( node.conditionComparison != "equals"
                    && node.conditionComparison != "not_equals"
                    && node.conditionComparison != "at_least"
                    && node.conditionComparison != "at_most" )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d uses unsupported variable comparison '%s'.",
                        realPath.c_str(),
                        node.id,
                        node.conditionComparison.c_str()
                    );

                    return definition;
                }
            }
            else
            {
                printlog(
                    "[Custom Dialogue] '%s' node %d uses unsupported condition type '%s'.",
                    realPath.c_str(),
                    node.id,
                    condition["type"].GetString()
                );

                return definition;
            }

            node.conditionTrueNode =
                condition["true_node"].GetInt();

            node.conditionFalseNode =
                condition["false_node"].GetInt();
        }

        if ( nodeValue.HasMember("choices") )
        {
			const rapidjson::Value& choices =
				nodeValue["choices"];

			if ( !choices.IsArray() )
			{
				printlog(
					"[Custom Dialogue] '%s' node %d field 'choices' must be an array.",
					realPath.c_str(),
					node.id
				);

				return definition;
			}

			for ( rapidjson::SizeType choiceIndex = 0;
				choiceIndex < choices.Size();
				++choiceIndex )
			{
				const rapidjson::Value& choiceValue =
					choices[choiceIndex];

				if ( !choiceValue.IsObject()
					|| !choiceValue.HasMember("id")
					|| !choiceValue["id"].IsString()
					|| !choiceValue.HasMember("text")
					|| !choiceValue["text"].IsString()
					|| !choiceValue.HasMember("next")
					|| !choiceValue["next"].IsInt() )
				{
					printlog(
						"[Custom Dialogue] '%s' node %d choice index %u requires string id/text and integer next.",
						realPath.c_str(),
						node.id,
						static_cast<unsigned int>(
							choiceIndex
						)
					);

					return definition;
				}

				CustomDialogueChoice choice;

				choice.id =
					normalizeCustomDialogueID(
						choiceValue["id"].GetString()
					);

				choice.text =
					choiceValue["text"].GetString();

				choice.nextNode =
					choiceValue["next"].GetInt();

				if ( choice.id.empty()
					|| choice.text.empty() )
				{
					printlog(
						"[Custom Dialogue] '%s' node %d contains an empty choice ID or text.",
						realPath.c_str(),
						node.id
					);

					return definition;
				}

				if ( choiceValue.HasMember("once") )
				{
					if ( !choiceValue["once"].IsBool() )
					{
						printlog(
							"[Custom Dialogue] '%s' node %d choice '%s' field 'once' must be Boolean.",
							realPath.c_str(),
							node.id,
							choice.id.c_str()
						);

						return definition;
					}

					choice.once =
						choiceValue["once"].GetBool();
				}

				if ( choiceValue.HasMember("condition") )
                {
                    if ( !parseCustomDialogueChoiceConditionValue(
                            choiceValue["condition"], choice) )
                    {
                        printlog(
                            "[Custom Dialogue] '%s' node %d choice '%s' has an invalid condition.",
                            realPath.c_str(), node.id, choice.id.c_str()
                        );
                        return definition;
                    }
                }

                if ( choiceValue.HasMember("conditions") )
                {
                    const rapidjson::Value& conditions = choiceValue["conditions"];
                    if ( !conditions.IsArray() )
                    {
                        return definition;
                    }
                    for ( rapidjson::SizeType conditionIndex = 0;
                        conditionIndex < conditions.Size(); ++conditionIndex )
                    {
                        CustomDialogueChoice parsedCondition;
                        if ( !parseCustomDialogueChoiceConditionValue(
                                conditions[conditionIndex], parsedCondition) )
                        {
                            printlog(
                                "[Custom Dialogue] '%s' node %d choice '%s' condition %u is invalid.",
                                realPath.c_str(), node.id, choice.id.c_str(),
                                static_cast<unsigned int>(conditionIndex)
                            );
                            return definition;
                        }

                        if ( choice.conditionType.empty() )
                        {
                            choice.conditionType = parsedCondition.conditionType;
                            choice.conditionItem = parsedCondition.conditionItem;
                            choice.conditionItemStableID = parsedCondition.conditionItemStableID;
                            choice.conditionItemCount = parsedCondition.conditionItemCount;
                            choice.conditionQuestID = parsedCondition.conditionQuestID;
                            choice.conditionQuestStage = parsedCondition.conditionQuestStage;
                            choice.conditionStoryID = parsedCondition.conditionStoryID;
                            choice.conditionStoryValue = parsedCondition.conditionStoryValue;
                            choice.conditionFlagValue = parsedCondition.conditionFlagValue;
                            choice.conditionGoldAmount = parsedCondition.conditionGoldAmount;
                            choice.conditionComparison = parsedCondition.conditionComparison;
                            choice.conditionObjectiveID = parsedCondition.conditionObjectiveID;
                        }
                        else
                        {
                            choice.additionalConditions.push_back(parsedCondition);
                        }
                    }
                }

				if ( choiceValue.HasMember("action") )
				{
					const rapidjson::Value& choiceAction =
						choiceValue["action"];

					if ( !choiceAction.IsObject() )
					{
						printlog(
							"[Custom Dialogue] '%s' node %d choice '%s' action must be an object.",
							realPath.c_str(),
							node.id,
							choice.id.c_str()
						);

						return definition;
					}

					if ( choiceAction.HasMember("quest_start") )
					{
						if ( !choiceAction["quest_start"].IsBool() )
						{
							return definition;
						}

						choice.questStart =
							choiceAction["quest_start"].GetBool();
					}

					if ( choiceAction.HasMember("quest_accept") )
					{
						if ( !choiceAction["quest_accept"].IsBool() )
						{
							return definition;
						}

						choice.questAccept =
							choiceAction["quest_accept"].GetBool();
					}

					if ( choiceAction.HasMember("quest_complete") )
					{
						if ( !choiceAction["quest_complete"].IsBool() )
						{
							return definition;
						}

						choice.questComplete =
							choiceAction["quest_complete"].GetBool();
					}

					if ( choiceAction.HasMember("quest_fail") )
					{
						if ( !choiceAction["quest_fail"].IsBool() )
						{
							return definition;
						}

						choice.questFail =
							choiceAction["quest_fail"].GetBool();
					}

					if ( choiceAction.HasMember("quest_stage") )
					{
						if ( !choiceAction["quest_stage"].IsInt() )
						{
							return definition;
						}

						choice.questStage =
							choiceAction["quest_stage"].GetInt();
					}

					if ( choiceAction.HasMember("reward_gold") )
					{
						if ( !choiceAction["reward_gold"].IsInt()
							|| choiceAction["reward_gold"].GetInt() < 0 )
						{
							printlog(
								"[Custom Dialogue] '%s' node %d choice '%s' reward_gold must be a non-negative integer.",
								realPath.c_str(),
								node.id,
								choice.id.c_str()
							);

							return definition;
						}

						choice.rewardGold =
							choiceAction["reward_gold"].GetInt();
					}

					if ( choiceAction.HasMember("reward_item") )
					{
						const rapidjson::Value& rewardItem =
							choiceAction["reward_item"];

						if ( !parseCustomDialogueItemReference(
								rewardItem,
								choice.rewardItem,
								choice.rewardItemStableID,
								choice.rewardItemCount) )
						{
							printlog(
								"[Custom Dialogue] '%s' node %d choice '%s' reward_item requires a valid item or stable_id reference.",
								realPath.c_str(),
								node.id,
								choice.id.c_str()
							);

							return definition;
						}
					}

					if ( choiceAction.HasMember("status_effect") )
					{
						const rapidjson::Value& statusEffect =
							choiceAction["status_effect"];

						if ( !statusEffect.IsObject()
							|| !statusEffect.HasMember("effect")
							|| !statusEffect["effect"].IsInt() )
						{
							return definition;
						}

						choice.statusEffectID =
							statusEffect["effect"].GetInt();

						if ( choice.statusEffectID < 0
							|| choice.statusEffectID >= NUMEFFECTS )
						{
							return definition;
						}

						if ( statusEffect.HasMember("duration_seconds") )
						{
							if ( !statusEffect["duration_seconds"].IsInt()
								|| statusEffect["duration_seconds"].GetInt() < 0 )
							{
								return definition;
							}

							choice.statusEffectDurationSeconds =
								statusEffect["duration_seconds"].GetInt();
						}

						if ( statusEffect.HasMember("strength") )
						{
							if ( !statusEffect["strength"].IsInt()
								|| statusEffect["strength"].GetInt() < 1
								|| statusEffect["strength"].GetInt() > 255 )
							{
								return definition;
							}

							choice.statusEffectStrength =
								statusEffect["strength"].GetInt();
						}

						if ( statusEffect.HasMember("enabled") )
						{
							if ( !statusEffect["enabled"].IsBool() )
							{
								return definition;
							}

							choice.statusEffectEnabled =
								statusEffect["enabled"].GetBool();
						}
					}

					if ( choiceAction.HasMember("remove_gold") )
					{
						if ( !choiceAction["remove_gold"].IsInt()
							|| choiceAction["remove_gold"].GetInt() < 0 )
						{
							return definition;
						}

						choice.removeGold =
							choiceAction["remove_gold"].GetInt();
					}

					if ( choiceAction.HasMember("remove_item") )
					{
						const rapidjson::Value& removeItem =
							choiceAction["remove_item"];

						if ( !parseCustomDialogueItemReference(
								removeItem,
								choice.removeItem,
								choice.removeItemStableID,
								choice.removeItemCount) )
						{
							return definition;
						}
					}

					if ( choiceAction.HasMember("objective_complete") )
					{
						if ( !choiceAction["objective_complete"].IsString() )
						{
							return definition;
						}
						choice.completeObjectiveID =
							normalizeCustomDialogueID(
								choiceAction["objective_complete"].GetString()
							);
						if ( choice.completeObjectiveID.empty() )
						{
							return definition;
						}
					}

					if ( choiceAction.HasMember("objective_clear") )
					{
						if ( !choiceAction["objective_clear"].IsString() )
						{
							return definition;
						}
						choice.clearObjectiveID =
							normalizeCustomDialogueID(
								choiceAction["objective_clear"].GetString()
							);
						if ( choice.clearObjectiveID.empty() )
						{
							return definition;
						}
					}

					if ( choiceAction.HasMember("quest_reset") )
					{
						if ( !choiceAction["quest_reset"].IsBool() )
						{
							return definition;
						}
						choice.resetQuest =
							choiceAction["quest_reset"].GetBool();
					}

					if ( choiceAction.HasMember("set_power") )
					{
						const rapidjson::Value& powerAction =
							choiceAction["set_power"];

						if ( !powerAction.IsObject()
							|| !powerAction.HasMember("x")
							|| !powerAction["x"].IsInt()
							|| !powerAction.HasMember("y")
							|| !powerAction["y"].IsInt()
							|| !powerAction.HasMember("powered")
							|| !powerAction["powered"].IsBool() )
						{
							return definition;
						}

						choice.hasPowerTileAction = true;
						choice.powerTileX = powerAction["x"].GetInt();
						choice.powerTileY = powerAction["y"].GetInt();
						choice.powerTileEnabled =
							powerAction["powered"].GetBool();
					}

					if ( choiceAction.HasMember("recruit_npc") )
					{
						if ( !choiceAction["recruit_npc"].IsBool() )
						{
							return definition;
						}
						choice.recruitNPC =
							choiceAction["recruit_npc"].GetBool();
					}

					if ( choiceAction.HasMember("set_world_flag") )
					{
						const rapidjson::Value& flag =
							choiceAction["set_world_flag"];

						if ( !flag.IsObject()
							|| !flag.HasMember("id")
							|| !flag["id"].IsString()
							|| !flag.HasMember("value")
							|| !flag["value"].IsBool() )
						{
							return definition;
						}

						choice.setWorldFlagID =
							normalizeCustomDialogueID(
								flag["id"].GetString()
							);

						choice.setWorldFlagValue =
							flag["value"].GetBool();
					}

					if ( choiceAction.HasMember("set_npc_flag") )
					{
						const rapidjson::Value& flag =
							choiceAction["set_npc_flag"];

						if ( !flag.IsObject()
							|| !flag.HasMember("id")
							|| !flag["id"].IsString()
							|| !flag.HasMember("value")
							|| !flag["value"].IsBool() )
						{
							return definition;
						}

						choice.setNPCFlagID =
							normalizeCustomDialogueID(
								flag["id"].GetString()
							);

						choice.setNPCFlagValue =
							flag["value"].GetBool();
					}

					if ( choiceAction.HasMember("set_quest_variable") )
					{
						const rapidjson::Value& variable =
							choiceAction["set_quest_variable"];
						if ( !variable.IsObject()
							|| !variable.HasMember("id")
							|| !variable["id"].IsString()
							|| !variable.HasMember("value")
							|| !variable["value"].IsInt() )
						{
							return definition;
						}
						choice.setQuestVariableID =
							normalizeCustomDialogueID(variable["id"].GetString());
						choice.setQuestVariableValue = variable["value"].GetInt();
					}

					if ( choiceAction.HasMember("add_quest_variable") )
					{
						const rapidjson::Value& variable =
							choiceAction["add_quest_variable"];
						if ( !variable.IsObject()
							|| !variable.HasMember("id")
							|| !variable["id"].IsString()
							|| !variable.HasMember("amount")
							|| !variable["amount"].IsInt() )
						{
							return definition;
						}
						choice.addQuestVariableID =
							normalizeCustomDialogueID(variable["id"].GetString());
						choice.addQuestVariableAmount = variable["amount"].GetInt();
					}

					if ( choiceAction.HasMember("set_world_variable") )
					{
						const rapidjson::Value& variable =
							choiceAction["set_world_variable"];

						if ( !variable.IsObject()
							|| !variable.HasMember("id")
							|| !variable["id"].IsString()
							|| !variable.HasMember("value")
							|| !variable["value"].IsInt() )
						{
							return definition;
						}

						choice.setWorldVariableID =
							normalizeCustomDialogueID(
								variable["id"].GetString()
							);

						choice.setWorldVariableValue =
							variable["value"].GetInt();
					}

					if ( choiceAction.HasMember("add_world_variable") )
					{
						const rapidjson::Value& variable =
							choiceAction["add_world_variable"];

						if ( !variable.IsObject()
							|| !variable.HasMember("id")
							|| !variable["id"].IsString()
							|| !variable.HasMember("amount")
							|| !variable["amount"].IsInt() )
						{
							return definition;
						}

						choice.addWorldVariableID =
							normalizeCustomDialogueID(
								variable["id"].GetString()
							);

						choice.addWorldVariableAmount =
							variable["amount"].GetInt();
					}

					if ( choiceAction.HasMember("set_npc_variable") )
					{
						const rapidjson::Value& variable =
							choiceAction["set_npc_variable"];

						if ( !variable.IsObject()
							|| !variable.HasMember("id")
							|| !variable["id"].IsString()
							|| !variable.HasMember("value")
							|| !variable["value"].IsInt() )
						{
							return definition;
						}

						choice.setNPCVariableID =
							normalizeCustomDialogueID(
								variable["id"].GetString()
							);

						choice.setNPCVariableValue =
							variable["value"].GetInt();
					}

					if ( choiceAction.HasMember("add_npc_variable") )
					{
						const rapidjson::Value& variable =
							choiceAction["add_npc_variable"];

						if ( !variable.IsObject()
							|| !variable.HasMember("id")
							|| !variable["id"].IsString()
							|| !variable.HasMember("amount")
							|| !variable["amount"].IsInt() )
						{
							return definition;
						}

						choice.addNPCVariableID =
							normalizeCustomDialogueID(
								variable["id"].GetString()
							);

						choice.addNPCVariableAmount =
							variable["amount"].GetInt();
					}
				}

				node.choices.push_back(
					std::move(choice)
				);
			}
        }

        if ( nodeValue.HasMember("action") )
        {
            const rapidjson::Value& action =
                nodeValue["action"];

            if ( !action.IsObject()
                || !action.HasMember("id")
                || !action["id"].IsString() )
            {
                printlog(
                    "[Custom Dialogue] '%s' node %d action requires a string 'id'.",
                    realPath.c_str(),
                    node.id
                );

                return definition;
            }

            node.actionID =
                normalizeCustomDialogueID(
                    action["id"].GetString()
                );

            if ( node.actionID.empty() )
            {
                printlog(
                    "[Custom Dialogue] '%s' node %d contains an empty action ID.",
                    realPath.c_str(),
                    node.id
                );

                return definition;
            }

            if ( action.HasMember("quest_accept") )
            {
                if ( !action["quest_accept"].IsBool() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d action 'quest_accept' must be Boolean.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.questAccept =
                    action["quest_accept"].GetBool();
            }

            if ( action.HasMember("quest_complete") )
            {
                if ( !action["quest_complete"].IsBool() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d action 'quest_complete' must be Boolean.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.questComplete =
                    action["quest_complete"].GetBool();
            }

            if ( action.HasMember("quest_stage") )
            {
                if ( !action["quest_stage"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d action 'quest_stage' must be an integer.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.questStage =
                    action["quest_stage"].GetInt();
            }

            if ( action.HasMember("reward_gold") )
            {
                if ( !action["reward_gold"].IsInt()
                    || action["reward_gold"].GetInt() < 0 )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d action 'reward_gold' must be a non-negative integer.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.rewardGold =
                    action["reward_gold"].GetInt();
            }

            if ( action.HasMember("reward_item") )
            {
                const rapidjson::Value& rewardItem =
                    action["reward_item"];

                if ( !parseCustomDialogueItemReference(
                        rewardItem,
                        node.rewardItem,
                        node.rewardItemStableID,
                        node.rewardItemCount) )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d action 'reward_item' requires a valid item or stable_id reference.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

            }

            if ( action.HasMember("set_world_flag") )
            {
                const rapidjson::Value& worldFlag =
                    action["set_world_flag"];

                if ( !worldFlag.IsObject()
                    || !worldFlag.HasMember("id")
                    || !worldFlag["id"].IsString()
                    || !worldFlag.HasMember("value")
                    || !worldFlag["value"].IsBool() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d set_world_flag requires string 'id' and Boolean 'value'.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.setWorldFlagID =
                    normalizeCustomDialogueID(
                        worldFlag["id"].GetString()
                    );

                node.setWorldFlagValue =
                    worldFlag["value"].GetBool();

                if ( node.setWorldFlagID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty world flag ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }

            if ( action.HasMember("set_world_variable") )
            {
                const rapidjson::Value& worldVariable =
                    action["set_world_variable"];

                if ( !worldVariable.IsObject()
                    || !worldVariable.HasMember("id")
                    || !worldVariable["id"].IsString()
                    || !worldVariable.HasMember("value")
                    || !worldVariable["value"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d set_world_variable requires string 'id' and integer 'value'.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.setWorldVariableID =
                    normalizeCustomDialogueID(
                        worldVariable["id"].GetString()
                    );

                node.setWorldVariableValue =
                    worldVariable["value"].GetInt();

                if ( node.setWorldVariableID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty world variable ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }

            if ( action.HasMember("add_world_variable") )
            {
                const rapidjson::Value& worldVariable =
                    action["add_world_variable"];

                if ( !worldVariable.IsObject()
                    || !worldVariable.HasMember("id")
                    || !worldVariable["id"].IsString()
                    || !worldVariable.HasMember("amount")
                    || !worldVariable["amount"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d add_world_variable requires string 'id' and integer 'amount'.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.addWorldVariableID =
                    normalizeCustomDialogueID(
                        worldVariable["id"].GetString()
                    );

                node.addWorldVariableAmount =
                    worldVariable["amount"].GetInt();

                if ( node.addWorldVariableID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty world variable ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }

            if ( action.HasMember("set_npc_flag") )
            {
                const rapidjson::Value& npcFlag =
                    action["set_npc_flag"];

                if ( !npcFlag.IsObject()
                    || !npcFlag.HasMember("id")
                    || !npcFlag["id"].IsString()
                    || !npcFlag.HasMember("value")
                    || !npcFlag["value"].IsBool() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d set_npc_flag requires string 'id' and Boolean 'value'.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.setNPCFlagID =
                    normalizeCustomDialogueID(
                        npcFlag["id"].GetString()
                    );

                node.setNPCFlagValue =
                    npcFlag["value"].GetBool();

                if ( node.setNPCFlagID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty NPC flag ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }

            if ( action.HasMember("set_npc_variable") )
            {
                const rapidjson::Value& npcVariable =
                    action["set_npc_variable"];

                if ( !npcVariable.IsObject()
                    || !npcVariable.HasMember("id")
                    || !npcVariable["id"].IsString()
                    || !npcVariable.HasMember("value")
                    || !npcVariable["value"].IsInt() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d set_npc_variable requires string 'id' and integer 'value'.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }

                node.setNPCVariableID =
                    normalizeCustomDialogueID(
                        npcVariable["id"].GetString()
                    );

                node.setNPCVariableValue =
                    npcVariable["value"].GetInt();

                if ( node.setNPCVariableID.empty() )
                {
                    printlog(
                        "[Custom Dialogue] '%s' node %d contains an empty NPC variable ID.",
                        realPath.c_str(),
                        node.id
                    );

                    return definition;
                }
            }

            if ( (
                    node.questAccept
                    || node.questComplete
                    || node.questStage >= 0
                )
                && definition.questID.empty() )
            {
                printlog(
                    "[Custom Dialogue] '%s' node %d has quest actions but the root has no 'quest_id'.",
                    realPath.c_str(),
                    node.id
                );

                return definition;
            }
        }

        if ( definition.nodes.find(node.id)
            != definition.nodes.end() )
        {
            printlog(
                "[Custom Dialogue] '%s' contains duplicate node ID %d.",
                realPath.c_str(),
                node.id
            );

            return definition;
        }

        definition.nodes[node.id] =
            std::move(node);
    }

    if ( definition.nodes.empty() )
    {
        printlog(
            "[Custom Dialogue] '%s' contains no dialogue nodes.",
            realPath.c_str()
        );

        return definition;
    }

    if ( definition.nodes.find(definition.startNode)
        == definition.nodes.end() )
    {
        printlog(
            "[Custom Dialogue] '%s' start node %d does not exist.",
            realPath.c_str(),
            definition.startNode
        );

        return definition;
    }

    for ( const auto& pair : definition.nodes )
    {
        const CustomDialogueNode& node =
            pair.second;

        if ( definition.nodes.find(node.nextNode)
            == definition.nodes.end() )
        {
            printlog(
                "[Custom Dialogue] '%s' node %d points to missing next node %d.",
                realPath.c_str(),
                node.id,
                node.nextNode
            );

            return definition;
        }

        if ( !node.conditionType.empty()
            && (
                definition.nodes.find(node.conditionTrueNode)
                    == definition.nodes.end()
                || definition.nodes.find(node.conditionFalseNode)
                    == definition.nodes.end()
            ) )
        {
            printlog(
                "[Custom Dialogue] '%s' node %d has a condition branch pointing to a missing node.",
                realPath.c_str(),
                node.id
            );

            return definition;
        }

		for ( const CustomDialogueChoice& choice :
			node.choices )
		{
			if ( definition.nodes.find(choice.nextNode)
				== definition.nodes.end() )
			{
				printlog(
					"[Custom Dialogue] '%s' node %d choice '%s' points to missing node %d.",
					realPath.c_str(),
					node.id,
					choice.id.c_str(),
					choice.nextNode
				);

				return definition;
			}
		}
    }

    definition.valid = true;

    printlog(
        "[Custom Dialogue] Loaded dialogue '%s' with %zu node(s) from '%s'.",
        definition.dialogueID.c_str(),
        definition.nodes.size(),
        realPath.c_str()
    );

    return definition;
}
static const CustomDialogueDefinition*
getCustomDialogueDefinition(
    const std::string& rawDialogueID
)
{
    const std::string dialogueID =
        normalizeCustomDialogueID(
            rawDialogueID
        );

    if ( dialogueID.empty() )
    {
        return nullptr;
    }

    auto iterator =
        customDialogueDefinitionCache.find(
            dialogueID
        );

    if ( iterator
        == customDialogueDefinitionCache.end() )
    {
        CustomDialogueDefinition definition =
            loadCustomDialogueDefinition(
                dialogueID
            );

        iterator =
            customDialogueDefinitionCache.insert(
                std::make_pair(
                    dialogueID,
                    std::move(definition)
                )
            ).first;

        if ( iterator->second.valid
            && !iterator->second.questID.empty() )
        {
            std::string registryError;
            if ( !AutomatiaQuest::definitionRegistry().registerDefinition(
                    customDialogueQuestRegistryDefinition(iterator->second),
                    registryError) )
            {
                printlog(
                    "[Custom Dialogue] Rejected quest definition '%s' from dialogue '%s': %s.",
                    iterator->second.questID.c_str(),
                    iterator->second.dialogueID.c_str(),
                    registryError.c_str());
                iterator->second.valid = false;
            }
        }
    }

    if ( !iterator->second.valid )
    {
        return nullptr;
    }

    return &iterator->second;
}




static size_t preloadCustomDialogueQuestDirectories()
{
    constexpr size_t maximumDefinitions = 4096;
    std::unordered_set<std::string> dialogueIDs;
    for ( const char* directory : { "dialogue", "data/dialogue" } )
    {
        char** entries = PHYSFS_enumerateFiles(directory);
        if ( !entries )
        {
            continue;
        }
        for ( char** entry = entries;
            *entry && dialogueIDs.size() < maximumDefinitions;
            ++entry )
        {
            std::string filename = *entry;
            if ( filename.size() <= 5
                || filename.compare(filename.size() - 5, 5, ".json") != 0 )
            {
                continue;
            }
            filename.resize(filename.size() - 5);
            const std::string dialogueID =
                normalizeCustomDialogueID(filename);
            if ( !dialogueID.empty() && dialogueID != "quests" )
            {
                dialogueIDs.insert(dialogueID);
            }
        }
        PHYSFS_freeList(entries);
    }

    size_t validDefinitions = 0;
    for ( const std::string& dialogueID : dialogueIDs )
    {
        if ( getCustomDialogueDefinition(dialogueID) )
        {
            ++validDefinitions;
        }
    }
    if ( validDefinitions > 0 )
    {
        printlog(
            "[Custom Dialogue] Central quest registry discovered %zu definition(s) from mounted dialogue directories.",
            validDefinitions);
    }
    return validDefinitions;
}

static bool preloadCustomDialogueQuestManifest()
{
    if ( customDialogueQuestManifestLoadAttempted )
    {
        return customDialogueQuestManifestLoaded;
    }

    customDialogueQuestManifestLoadAttempted = true;
    const size_t discoveredDefinitions =
        preloadCustomDialogueQuestDirectories();
    customDialogueQuestManifestLoaded = discoveredDefinitions > 0;

    const std::string relativeManifestPath =
        "dialogue/quests.json";

    const std::string dataManifestPath =
        "data/dialogue/quests.json";

    std::string realPath;

    if ( const char* realDirectory =
            PHYSFS_getRealDir(
                relativeManifestPath.c_str()
            ) )
    {
        realPath = realDirectory;

        if ( !realPath.empty()
            && realPath.back() != '/'
            && realPath.back() != '\\' )
        {
            realPath += PHYSFS_getDirSeparator();
        }

        realPath += relativeManifestPath;
    }
    else if ( const char* realDirectory =
            PHYSFS_getRealDir(
                dataManifestPath.c_str()
            ) )
    {
        realPath = realDirectory;

        if ( !realPath.empty()
            && realPath.back() != '/'
            && realPath.back() != '\\' )
        {
            realPath += PHYSFS_getDirSeparator();
        }

        realPath += dataManifestPath;
    }
    else
    {
        const std::string datadirRoot =
            datadir && datadir[0]
                ? datadir
                : "./";

        const std::string directRelativePath =
            datadirRoot
            + "/dialogue/quests.json";

        const std::string directDataPath =
            datadirRoot
            + "/data/dialogue/quests.json";

        File* testFile =
            FileIO::open(
                directRelativePath.c_str(),
                "rb"
            );

        if ( testFile )
        {
            FileIO::close(testFile);
            realPath = directRelativePath;
        }
        else
        {
            testFile =
                FileIO::open(
                    directDataPath.c_str(),
                    "rb"
                );

            if ( testFile )
            {
                FileIO::close(testFile);
                realPath = directDataPath;
            }
        }
    }

    if ( realPath.empty() )
    {
        printlog(
            "[Custom Dialogue] Quest manifest not found; journal will use already-loaded definitions."
        );

        return customDialogueQuestManifestLoaded;
    }

    File* file =
        FileIO::open(
            realPath.c_str(),
            "rb"
        );

    if ( !file )
    {
        printlog(
            "[Custom Dialogue] Quest manifest could not be opened: '%s'.",
            realPath.c_str()
        );

        return customDialogueQuestManifestLoaded;
    }

    constexpr size_t maximumFileLength =
        64 * 1024;

    char buffer[maximumFileLength + 1];

    const size_t bytesRead =
        file->read(
            buffer,
            sizeof(char),
            maximumFileLength
        );

    FileIO::close(file);

    if ( bytesRead == 0 )
    {
        printlog(
            "[Custom Dialogue] Quest manifest '%s' is empty.",
            realPath.c_str()
        );

        return customDialogueQuestManifestLoaded;
    }

    buffer[bytesRead] = '\0';

    rapidjson::Document document;
    document.Parse(buffer);

    if ( document.HasParseError()
        || !document.IsObject()
        || !document.HasMember("version")
        || !document["version"].IsInt()
        || document["version"].GetInt() != 1
        || !document.HasMember("dialogues")
        || !document["dialogues"].IsArray() )
    {
        printlog(
            "[Custom Dialogue] Quest manifest '%s' is invalid.",
            realPath.c_str()
        );

        return customDialogueQuestManifestLoaded;
    }

    const rapidjson::Value& dialogues =
        document["dialogues"];

    size_t validDefinitions = 0;

    for ( rapidjson::SizeType index = 0;
        index < dialogues.Size();
        ++index )
    {
        if ( !dialogues[index].IsString() )
        {
            printlog(
                "[Custom Dialogue] Quest manifest entry %u is not a string.",
                static_cast<unsigned int>(index)
            );

            continue;
        }

        const std::string dialogueID =
            normalizeCustomDialogueID(
                dialogues[index].GetString()
            );

        if ( dialogueID.empty() )
        {
            continue;
        }

        if ( getCustomDialogueDefinition(dialogueID) )
        {
            ++validDefinitions;
        }
    }

    customDialogueQuestManifestLoaded = true;

    printlog(
        "[Custom Dialogue] Quest manifest loaded %zu valid dialogue definition(s) from '%s'.",
        validDefinitions,
        realPath.c_str()
    );

    return true;
}

bool preloadCustomDialogueQuestDefinition(
    const std::string& dialogueID
)
{
    return getCustomDialogueDefinition(dialogueID) != nullptr;
}

void collectCustomDialogueQuestDefinitionIDsForPlayer(
    const int player,
    std::vector<std::string>& dialogueIDs
)
{
    dialogueIDs.clear();
    if ( player < 0 || player >= MAXPLAYERS )
    {
        return;
    }

    /*
     * The optional quest manifest remains the fastest way to warm the cache,
     * but custom maps are not required to maintain one. Also inspect the live
     * NPCs in the active map so a quest giver's authored dialogue is known as
     * soon as that map is loaded on a headless server.
     */
    preloadCustomDialogueQuestManifest();
    if ( map.creatures )
    {
        for ( node_t* node = map.creatures->first; node; node = node->next )
        {
            Entity* entity = static_cast<Entity*>(node->element);
            Stat* entityStats = entity ? entity->getStats() : nullptr;
            if ( !entity || entity->behavior != &actMonster || !entityStats
                || entityStats->customDialogueID[0] == '\0' )
            {
                continue;
            }
            const CustomDialogueDefinition* liveDefinition =
                getCustomDialogueDefinition(entityStats->customDialogueID);
            if ( liveDefinition && !liveDefinition->questID.empty() )
            {
                dialogueIDs.push_back(liveDefinition->dialogueID);
            }
        }
    }

    for ( const auto& cachedDefinition : customDialogueDefinitionCache )
    {
        const CustomDialogueDefinition& definition =
            cachedDefinition.second;
        if ( !definition.valid || definition.questID.empty() )
        {
            continue;
        }
        if ( !persistentStoryQuestIsStarted(player, definition.questID)
            && !persistentStoryQuestIsAccepted(player, definition.questID)
            && !persistentStoryQuestIsCompleted(player, definition.questID)
            && !persistentStoryQuestIsFailed(player, definition.questID) )
        {
            continue;
        }
        dialogueIDs.push_back(definition.dialogueID);
    }

    std::sort(dialogueIDs.begin(), dialogueIDs.end());
    dialogueIDs.erase(
        std::unique(dialogueIDs.begin(), dialogueIDs.end()),
        dialogueIDs.end()
    );
}

static std::unordered_map<int, std::unordered_set<Uint32>>
    customDialogueCreditedDefeatUIDs;

/*
 * Defeat credit must exist independently of whether a quest definition has
 * already been loaded. A player can kill an authored target before speaking
 * to the quest NPC, so retain the session count by Defeat ID and apply it as
 * soon as the matching dialogue/quest definition becomes available.
 */
static std::unordered_map<int, Sint32>
    customDialoguePendingDefeatCounts[MAXPLAYERS];

void customDialogueResetPlayerRuntimeState(const int player)
{
    if ( player < 0 || player >= MAXPLAYERS )
    {
        return;
    }
    customDialoguePendingDefeatCounts[player].clear();
    pendingCustomDialogueChoices[player] =
        PendingCustomDialogueChoiceState{};
}

void customDialogueResetRuntimeState()
{
    customDialogueCreditedDefeatUIDs.clear();

    for ( int player = 0; player < MAXPLAYERS; ++player )
    {
        customDialogueResetPlayerRuntimeState(player);
    }
}

static Sint32 customDialogueCountAuthoredDefeatTargets(
    const int defeatID
)
{
    if ( defeatID <= 0 )
    {
        return 0;
    }

    std::unordered_set<Uint32> authoredUIDs;

    const auto credited =
        customDialogueCreditedDefeatUIDs.find(defeatID);

    if ( credited != customDialogueCreditedDefeatUIDs.end() )
    {
        authoredUIDs.insert(
            credited->second.begin(),
            credited->second.end()
        );
    }

    if ( map.creatures )
    {
        for ( node_t* node = map.creatures->first;
            node != nullptr;
            node = node->next )
        {
            Entity* entity = static_cast<Entity*>(node->element);
            if ( !entity || entity->behavior != &actMonster )
            {
                continue;
            }

            Stat* stats = entity->getStats();
            if ( stats
                && stats->MISC_FLAGS[STAT_FLAG_AUTHORED_SQUAD_DEFEAT_ID]
                    == defeatID )
            {
                authoredUIDs.insert(entity->getUID());
            }
        }
    }

    return static_cast<Sint32>(authoredUIDs.size());
}

void customDialogueCreditAuthoredDefeat(
    const int defeatID,
    const Uint32 defeatedUID
)
{
    if ( multiplayer == CLIENT
        || defeatID <= 0
        || defeatedUID == 0 )
    {
        return;
    }

    std::unordered_set<Uint32>& creditedDefeatedUIDs =
        customDialogueCreditedDefeatUIDs[defeatID];

    if ( creditedDefeatedUIDs.find(defeatedUID)
        != creditedDefeatedUIDs.end() )
    {
        return;
    }

    creditedDefeatedUIDs.insert(defeatedUID);

    /*
     * Record the kill first, before attempting to find a loaded quest. This
     * is what allows a later conversation/quest acceptance to inherit kills
     * that happened beforehand.
     */
    for ( int player = 0; player < MAXPLAYERS; ++player )
    {
        if ( client_disconnected[player] )
        {
            continue;
        }

        ++customDialoguePendingDefeatCounts[player][defeatID];
    }

    preloadCustomDialogueQuestManifest();

    for ( const auto& definitionPair :
        customDialogueDefinitionCache )
    {
        const CustomDialogueDefinition& definition =
            definitionPair.second;

        if ( !definition.loaded
            || !definition.valid
            || definition.questID.empty() )
        {
            continue;
        }

        for ( int player = 0;
            player < MAXPLAYERS;
            ++player )
        {
            if ( client_disconnected[player] )
            {
                continue;
            }

            for ( const CustomDialogueQuestObjective& objective :
                definition.questObjectives )
            {
                if ( objective.defeatID != defeatID
                    || persistentStoryQuestObjectiveIsCompleted(
                        player,
                        definition.questID,
                        objective.id
                    ) )
                {
                    continue;
                }

                const std::string progressVariable =
                    objective.progressVariable.empty()
                        ? "defeat_" + objective.id
                        : objective.progressVariable;

                const Sint32 authoredCount =
                    customDialogueCountAuthoredDefeatTargets(defeatID);

                const Sint32 target =
                    std::max<Sint32>(
                        std::max<Sint32>(1, objective.target),
                        authoredCount
                    );

                persistentStorySetQuestVariable(
                    player,
                    definition.questID,
                    progressVariable + "_target",
                    target
                );

                const Sint32 previous =
                    persistentStoryGetQuestVariable(
                        player,
                        definition.questID,
                        progressVariable,
                        0
                    );

                const auto pendingDefeat =
                    customDialoguePendingDefeatCounts[player].find(
                        defeatID
                    );

                const Sint32 pendingCount =
                    pendingDefeat
                        == customDialoguePendingDefeatCounts[player].end()
                        ? 0
                        : pendingDefeat->second;

                const Sint32 current =
                    std::min<Sint32>(
                        target,
                        std::max<Sint32>(previous, pendingCount)
                    );

                persistentStorySetQuestVariable(
                    player,
                    definition.questID,
                    progressVariable,
                    current
                );

                if ( current >= target )
                {
                    persistentStorySetQuestObjectiveCompleted(
                        player,
                        definition.questID,
                        objective.id,
                        true
                    );
                }

                printlog(
                    "[Custom Dialogue] Defeat ID %d advanced quest '%s' objective '%s' for player %d (%d/%d).",
                    defeatID,
                    definition.questID.c_str(),
                    objective.id.c_str(),
                    player,
                    current,
                    target
                );
                if ( multiplayer == SERVER )
                {
                    (void)serverSyncAutomatiaQuestStateForActor(
                        player,
                        definition.questID,
                        "quest objective update"
                    );
                }
            }
        }
    }
}

bool getCustomDialogueQuestJournalEntries(
    const int player,
    std::vector<CustomDialogueQuestJournalEntry>& entries
)
{
    entries.clear();

    preloadCustomDialogueQuestManifest();

    if ( player < 0
        || player >= MAXPLAYERS )
    {
        return false;
    }

    static thread_local std::unordered_set<std::string>
        addedQuestIDs;
    addedQuestIDs.clear();
    if ( addedQuestIDs.bucket_count() == 0 )
    {
        addedQuestIDs.reserve(32);
    }

    for ( const auto& cachedDefinition :
        customDialogueDefinitionCache )
    {
        const CustomDialogueDefinition& definition =
            cachedDefinition.second;

        if ( !definition.valid
            || definition.questID.empty()
            || addedQuestIDs.find(definition.questID)
                != addedQuestIDs.end() )
        {
            continue;
        }

        const bool started =
            persistentStoryQuestIsStarted(
                player,
                definition.questID
            );

        const bool accepted =
            persistentStoryQuestIsAccepted(
                player,
                definition.questID
            );

        const bool completed =
            persistentStoryQuestIsCompleted(
                player,
                definition.questID
            );

        const bool failed =
            persistentStoryQuestIsFailed(
                player,
                definition.questID
            );

        /*
         * A journal contains discovered quest progress rather than
         * every authored quest definition in the cache.
         */
        if ( !started
            && !accepted
            && !completed
            && !failed )
        {
            continue;
        }

        CustomDialogueQuestJournalEntry entry;

        entry.dialogueID =
            definition.dialogueID;

        entry.questID =
            definition.questID;

        entry.title =
            definition.questTitle.empty()
                ? definition.questID
                : definition.questTitle;

        entry.summary =
            definition.questSummary;

        entry.objective =
            definition.questObjective;

        entry.completedText =
            definition.questCompletedText;

        entry.failedText =
            definition.questFailedText;

        entry.scope =
            definition.questScope;

        entry.originLabel = definition.questOriginLabel;
        entry.originMap = definition.questOriginMap;
        entry.originX = definition.questOriginX;
        entry.originY = definition.questOriginY;
        entry.originPlayableFloor = definition.questOriginPlayableFloor;
        entry.originWholeColumn = definition.questOriginWholeColumn;
        entry.originTracksNPC =
            definition.questOriginTrackNPC;
        entry.originNPCPersistentID =
            definition.questOriginPersistentID;

        if ( entry.originTracksNPC
            && entry.originNPCPersistentID > 0 )
        {
            entry.originX = -1;
            entry.originY = -1;

            const std::string currentMap =
                normalizeCustomDialogueID(
                    map.filename[0]
                        ? map.filename
                        : map.name
                );

            if ( currentMap == entry.originMap )
            {
                for ( node_t* entityNode = map.entities->first;
                    entityNode;
                    entityNode = entityNode->next )
                {
                    Entity* originNPC =
                        static_cast<Entity*>(entityNode->element);

                    if ( !originNPC
                        || originNPC->behavior != &actMonster
                        || originNPC->persistentID
                            != entry.originNPCPersistentID )
                    {
                        continue;
                    }

                    /*
                     * Once recruited, this NPC is no longer a stationary
                     * quest giver and should not keep a giver marker.
                     */
                    if ( originNPC->monsterAllyIndex >= 0 )
                    {
                        break;
                    }

                    entry.originX =
                        static_cast<Sint32>(
                            floor(originNPC->x / 16.0)
                        );

                    entry.originY =
                        static_cast<Sint32>(
                            floor(originNPC->y / 16.0)
                        );
                    entry.originPlayableFloor = originNPC->playableFloor;
                    break;
                }
            }
        }

        entry.hasOriginMarker =
            !entry.originMap.empty()
            && entry.originX >= 0
            && entry.originY >= 0;

        entry.repeatable =
            definition.questRepeatable;

        entry.stage =
            persistentStoryGetQuestStage(
                player,
                definition.questID,
                0
            );

        entry.accepted =
            accepted;

        entry.completed =
            completed;

        entry.failed =
            failed;

        if ( completed )
        {
            entry.status =
                CustomDialogueQuestJournalStatus::Completed;
        }
        else if ( failed )
        {
            entry.status =
                CustomDialogueQuestJournalStatus::Failed;
        }
        else
        {
            entry.status =
                CustomDialogueQuestJournalStatus::Active;
        }

        for ( const CustomDialogueQuestObjective& objective :
            definition.questObjectives )
        {
            CustomDialogueQuestJournalObjective journalObjective;

            journalObjective.id =
                objective.id;

            journalObjective.text =
                objective.text;

            journalObjective.completedText =
                objective.completedText;

            journalObjective.stage =
                objective.stage;

            journalObjective.optional =
                objective.optional;

            const std::string progressVariable =
                objective.progressVariable.empty()
                    ? "defeat_" + objective.id
                    : objective.progressVariable;

            const Sint32 liveAuthoredCount =
                objective.defeatID > 0
                    ? customDialogueCountAuthoredDefeatTargets(
                        objective.defeatID
                    )
                    : 0;

            const Sint32 savedTarget =
                objective.defeatID > 0
                    ? persistentStoryGetQuestVariable(
                        player,
                        definition.questID,
                        progressVariable + "_target",
                        0
                    )
                    : 0;

            journalObjective.target =
                std::max<Sint32>(
                    std::max<Sint32>(1, objective.target),
                    std::max<Sint32>(liveAuthoredCount, savedTarget)
                );

            const bool explicitlyCompleted =
                persistentStoryQuestObjectiveIsCompleted(
                    player,
                    definition.questID,
                    objective.id
                );

            journalObjective.current =
                objective.defeatID > 0
                    ? persistentStoryGetQuestVariable(
                        player,
                        definition.questID,
                        progressVariable,
                        0
                    )
                    : (objective.progressVariable.empty()
                        ? (explicitlyCompleted ? 1 : 0)
                        : persistentStoryGetQuestVariable(
                            player,
                            definition.questID,
                            objective.progressVariable,
                            0
                        ));

            journalObjective.current =
                std::max<Sint32>(
                    0,
                    std::min(
                        journalObjective.current,
                        journalObjective.target
                    )
                );

            journalObjective.hasCounter =
                objective.defeatID > 0
                || !objective.progressVariable.empty()
                || journalObjective.target > 1;

            journalObjective.markerMap = objective.markerMap;
            journalObjective.markerX = objective.markerX;
            journalObjective.markerY = objective.markerY;
            journalObjective.markerPlayableFloor =
                objective.markerPlayableFloor;
            journalObjective.markerWholeColumn =
                objective.markerWholeColumn;
            journalObjective.hasMapMarker =
                !objective.markerMap.empty()
                && objective.markerX >= 0 && objective.markerY >= 0;

            journalObjective.completed =
                explicitlyCompleted
                || journalObjective.current >= journalObjective.target;

            /*
             * Completed objectives remain visible even after the quest
             * advances beyond their authored stage.
             */
            journalObjective.visible =
                journalObjective.completed
                || objective.stage <= entry.stage;

            entry.objectives.push_back(
                journalObjective
            );
        }

        std::stable_sort(
            entry.objectives.begin(),
            entry.objectives.end(),
            [](
                const CustomDialogueQuestJournalObjective& first,
                const CustomDialogueQuestJournalObjective& second
            )
            {
                if ( first.stage != second.stage )
                {
                    return first.stage < second.stage;
                }

                if ( first.optional != second.optional )
                {
                    return !first.optional;
                }

                return first.text < second.text;
            }
        );

        entries.push_back(
            std::move(entry)
        );

        addedQuestIDs.insert(
            definition.questID
        );
    }

    std::stable_sort(
        entries.begin(),
        entries.end(),
        [](
            const CustomDialogueQuestJournalEntry& first,
            const CustomDialogueQuestJournalEntry& second
        )
        {
            if ( first.status != second.status )
            {
                return static_cast<Sint32>(first.status)
                    < static_cast<Sint32>(second.status);
            }

            return first.title < second.title;
        }
    );

    return true;
}


bool getCustomDialogueQuestJournalEntriesByStatus(
    const int player,
    const CustomDialogueQuestJournalStatus status,
    std::vector<CustomDialogueQuestJournalEntry>& entries
)
{
    std::vector<CustomDialogueQuestJournalEntry>
        allEntries;

    entries.clear();

    if ( !getCustomDialogueQuestJournalEntries(
            player,
            allEntries
        ) )
    {
        return false;
    }

    for ( CustomDialogueQuestJournalEntry& entry :
        allEntries )
    {
        if ( entry.status == status )
        {
            entries.push_back(
                std::move(entry)
            );
        }
    }

    return true;
}

bool getCustomDialogueQuestJournalCounts(
    const int player,
    Sint32& activeCount,
    Sint32& completedCount,
    Sint32& failedCount
)
{
    activeCount = 0;
    completedCount = 0;
    failedCount = 0;

    std::vector<CustomDialogueQuestJournalEntry>
        entries;

    if ( !getCustomDialogueQuestJournalEntries(
            player,
            entries
        ) )
    {
        return false;
    }

    for ( const CustomDialogueQuestJournalEntry& entry :
        entries )
    {
        switch ( entry.status )
        {
            case CustomDialogueQuestJournalStatus::Active:
                ++activeCount;
                break;

            case CustomDialogueQuestJournalStatus::Completed:
                ++completedCount;
                break;

            case CustomDialogueQuestJournalStatus::Failed:
                ++failedCount;
                break;
        }
    }

    return true;
}

bool getCustomDialogueQuestJournalEntry(
    const int player,
    const std::string& rawQuestID,
    CustomDialogueQuestJournalEntry& result
)
{
    const std::string questID =
        normalizeCustomDialogueID(
            rawQuestID
        );

    if ( questID.empty() )
    {
        return false;
    }

    std::vector<CustomDialogueQuestJournalEntry>
        entries;

    if ( !getCustomDialogueQuestJournalEntries(
            player,
            entries
        ) )
    {
        return false;
    }

    for ( CustomDialogueQuestJournalEntry& entry :
        entries )
    {
        if ( entry.questID == questID )
        {
            result =
                std::move(entry);

            return true;
        }
    }

    return false;
}

bool getCustomDialogueQuestObjectives(
    const std::string& dialogueID,
    std::vector<std::string>& objectiveIDs,
    std::vector<std::string>& objectiveTexts,
    std::vector<std::string>& completedTexts,
    std::vector<Sint32>& stages,
    std::vector<bool>& optionalFlags
)
{
    objectiveIDs.clear();
    objectiveTexts.clear();
    completedTexts.clear();
    stages.clear();
    optionalFlags.clear();

    const CustomDialogueDefinition* definition =
        getCustomDialogueDefinition(dialogueID);

    if ( !definition
        || definition->questID.empty() )
    {
        return false;
    }

    for ( const CustomDialogueQuestObjective& objective :
        definition->questObjectives )
    {
        objectiveIDs.push_back(objective.id);
        objectiveTexts.push_back(objective.text);
        completedTexts.push_back(objective.completedText);
        stages.push_back(objective.stage);
        optionalFlags.push_back(objective.optional);
    }

    return true;
}


bool getCustomDialogueQuestOwnership(
    const std::string& dialogueID,
    std::string& scope,
    bool& repeatable
)
{
    scope.clear();
    repeatable = false;

    const CustomDialogueDefinition* definition =
        getCustomDialogueDefinition(dialogueID);

    if ( !definition
        || definition->questID.empty() )
    {
        return false;
    }

    scope =
        definition->questScope;

    repeatable =
        definition->questRepeatable;

    return true;
}

bool getCustomDialogueQuestOwnershipByQuestID(
    const std::string& rawQuestID,
    std::string& effectiveScope,
    std::string& authoredScope,
    bool& repeatable,
    int& dialogueSchemaVersion
)
{
    effectiveScope.clear();
    authoredScope.clear();
    repeatable = false;
    dialogueSchemaVersion = 0;

    preloadCustomDialogueQuestManifest();
    const std::string questID = normalizeCustomDialogueID(rawQuestID);
    const AutomatiaQuest::Definition* definition =
        AutomatiaQuest::definitionRegistry().findByQuestId(questID);
    if ( !definition )
    {
        return false;
    }

    effectiveScope = AutomatiaQuest::scopeName(
        definition->effectiveScope());
    authoredScope = AutomatiaQuest::scopeName(
        definition->authoredScope);
    repeatable = definition->repeatable;
    dialogueSchemaVersion = definition->dialogueSchemaVersion;
    return true;
}

void collectCustomDialogueDefinitionIDsForQuest(
    const std::string& rawQuestID,
    std::vector<std::string>& dialogueIDs
)
{
    preloadCustomDialogueQuestManifest();
    dialogueIDs = AutomatiaQuest::definitionRegistry().dialogueIdsForQuest(
        normalizeCustomDialogueID(rawQuestID));
}

bool getCustomDialogueQuestMetadata(
    const std::string& dialogueID,
    std::string& questID,
    std::string& title,
    std::string& summary,
    std::string& objective,
    std::string& completedText,
    std::string& failedText
)
{
    questID.clear();
    title.clear();
    summary.clear();
    objective.clear();
    completedText.clear();
    failedText.clear();

    const CustomDialogueDefinition* definition =
        getCustomDialogueDefinition(dialogueID);

    if ( !definition || definition->questID.empty() )
    {
        return false;
    }

    questID = definition->questID;
    title = definition->questTitle;
    summary = definition->questSummary;
    objective = definition->questObjective;
    completedText = definition->questCompletedText;
    failedText = definition->questFailedText;
    return true;
}

// determines which monsters fight which
bool swornenemies[NUMMONSTERS][NUMMONSTERS] =
{
//    N  H  R  G  S  T  B  S  G  S  S  I  C  G  D  S  M  L  M  D  S  K  S  G  I  V  S  C  I  G  A  L  L  S  S  G  D  B  D  M  S  G 	R  M  A  U  U  U  U  U  U  U  U
//    O  U  A  O  L  R  A  P  H  K  C  M  R  N  E  U  I  I  I  E  H  O  C  O  N  A  H  O  N  O  U  I  I  N  P  Y  U  U  D  M  S  G 	E  I  D  N  N  N  N  N  N  N  N
//    T  M  T  B  I  O  T  I  O  E  O  P  A  O  M  C  M  C  N  V  P  B  A  L  C  M  A  C  S  A  T  F  I  T  L  R  M  G  D  M  S  G  V  N  O  1  2  3  4  5  6  7  8
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // NOTHING
	{ 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // HUMAN
	{ 0, 1, 0, 1, 1, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // RAT
	{ 0, 1, 1, 0, 1, 0, 1, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GOBLIN
	{ 0, 1, 1, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SLIME
	{ 0, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // TROLL
	{ 0, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // BAT_SMALL
	{ 0, 1, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SPIDER
	{ 0, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GHOUL
	{ 0, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SKELETON
	{ 0, 1, 1, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SCORPION
	{ 0, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // IMP
	{ 0, 1, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // CRAB
	{ 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GNOME
	{ 0, 1, 1, 1, 0, 1, 1, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DEMON
	{ 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SUCCUBUS
	{ 0, 1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MIMIC
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // LICH
	{ 0, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MINOTAUR
	{ 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DEVIL
	{ 0, 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SHOPKEEPER
	{ 0, 1, 0, 0, 1, 0, 0, 1, 1, 1, 1, 1, 0, 1, 1, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // KOBOLD
	{ 0, 1, 0, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SCARAB
	{ 0, 1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // CRYSTALGOLEM
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // INCUBUS
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // VAMPIRE
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SHADOW
	{ 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // COCKATRICE
	{ 0, 1, 0, 1, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 1, 1, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // INSECTOID
	{ 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GOATMAN
	{ 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // AUTOMATON
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // LICH_ICE
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // LICH_FIRE
	{ 0, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SENTRYBOT
	{ 0, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SPELLBOT
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GYROBOT
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DUMMYBOT
	{ 0, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // BUGBEAR
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DRYAD
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MYCONID
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SALAMANDER
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GREMLIN
	{ 0, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // REVENANT_SKULL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MINIMIMIC
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MONSTER_ADORCISED_WEAPON
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // FLAME_ELEMENTAL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // HOLOGRAM
	{ 0, 1, 0, 1, 1, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MOTH_SMALL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // EARTH_ELEMENTAL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DUCK_SMALL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MONSTER_UNUSED_6
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MONSTER_UNUSED_7
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }  // MONSTER_UNUSED_8
//    N  H  R  G  S  T  B  S  G  S  S  I  C  G  D  S  M  L  M  D  S  K  S  G  I  V  S  C  I  G  A  L  L  S  S  G  D  B  D  M  S  G  R  M  A  F  H  M  E  D  U  U  U
//    O  U  A  O  L  R  A  P  H  K  C  M  R  N  E  U  I  I  I  E  H  O  C  O  N  A  H  O  N  O  U  I  I  N  P  Y  U  U  D  M  S  G  E  I  D  L  O  T  R  U  N  N  N
//    T  M  T  B  I  O  T  I  O  E  O  P  A  O  M  C  M  C  N  V  P  B  A  L  C  M  A  C  S  A  T  F  I  T  L  R  M  G 	D  M  S  G  V  N  O  M  L  H  F  C  6  7  8
};

// determines which monsters come to the aid of other monsters
bool monsterally[NUMMONSTERS][NUMMONSTERS] =
{
//    N  H  R  G  S  T  B  S  G  S  S  I  C  G  D  S  M  L  M  D  S  K  S  G  I  V  S  C  I  G  A  L  L  S  S  G  D  B  D  M  S  G  R  M  A  U  U  U  U  U  U  U  U
//    O  U  A  O  L  R  A  P  H  K  C  M  R  N  E  U  I  I  I  E  H  O  C  O  N  A  H  O  N  O  U  I  I  N  P  Y  U  U  D  M  S  G  E  I  D  N  N  N  N  N  N  N  N 
//    T  M  T  B  I  O  T  I  O  E  O  P  A  O  M  C  M  C  N  V  P  B  A  L  C  M  A  C  S  A  T  F  I  T  L  R  M  G  D  M  S  G  V  N  O  1  2  3  4  5  6  7  8  
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // NOTHING
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // HUMAN
	{ 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // RAT
	{ 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GOBLIN
	{ 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SLIME
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // TROLL
	{ 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // BAT_SMALL
	{ 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SPIDER
	{ 0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GHOUL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SKELETON
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SCORPION
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // IMP
	{ 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // CRAB
	{ 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GNOME
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DEMON
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SUCCUBUS
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MIMIC
	{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // LICH
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MINOTAUR
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DEVIL
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SHOPKEEPER
	{ 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // KOBOLD
	{ 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SCARAB
	{ 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // CRYSTALGOLEM
	{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // INCUBUS
	{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // VAMPIRE
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SHADOW
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // COCKATRICE
	{ 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // INSECTOID
	{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GOATMAN
	{ 0, 1, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // AUTOMATON
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // LICH_ICE
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // LICH_FIRE
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SENTRYBOT
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SPELLBOT
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GYROBOT
	{ 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DUMMYBOT
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // BUGBEAR
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DRYAD
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MYCONID
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // SALAMANDER
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // GREMLIN
	{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // REVENANT_SKULL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MINIMIMIC
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MONSTER_ADORCISED_WEAPON
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0 }, // FLAME_ELEMENTAL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // HOLOGRAM
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0 }, // MOTH_SMALL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0 }, // EARTH_ELEMENTAL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // DUCK_SMALL
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MONSTER_UNUSED_6
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // MONSTER_UNUSED_7
	{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }  // MONSTER_UNUSED_8
//    N  H  R  G  S  T  B  S  G  S  S  I  C  G  D  S  M  L  M  D  S  K  S  G  I  V  S  C  I  G  A  L  L  S  S  G  D  B  D  M  S  G  R  M  A  F  H  M  E  D  U  U  U
//    O  U  A  O  L  R  A  P  H  K  C  M  R  N  E  U  I  I  I  E  H  O  C  O  N  A  H  O  N  O  U  I  I  N  P  Y  U  U  D  M  S  G  E  I  D  L  O  T  R  U  N  N  N
//    T  M  T  B  I  O  T  I  O  E  O  P  A  O  M  C  M  C  N  V  P  B  A  L  C  M  A  C  S  A  T  F  I  T  L  R  M  G 	D  M  S  G  V  N  O  M  L  H  F  C  6  7  8
};

// monster sight ranges
double sightranges[NUMMONSTERS] =
{
	256,  // NOTHING
	256,  // HUMAN
	128,  // RAT
	256,  // GOBLIN
	80,   // SLIME
	32,   // TROLL
	128,    // BAT_SMALL
	96,   // SPIDER
	128,  // GHOUL
	192,  // SKELETON
	96,   // SCORPION
	256,  // IMP
	96,   // CRAB
	128,  // GNOME
	256,  // DEMON
	256,  // SUCCUBUS
	256,  // MIMIC
	512,  // LICH
	512,  // MINOTAUR
	1024, // DEVIL
	256,  // SHOPKEEPER
	192,  // KOBOLD
	512,  // SCARAB
	192,  // CRYSTALGOLEM
	256,  // INCUBUS
	192,  // VAMPIRE
	768,  // SHADOW
	256,  // COCKATRICE
	256,  // INSECTOID
	256,  // GOATMAN
	192,  // AUTOMATON
	512,  // LICH_ICE
	512,  // LICH_FIRE
	256,  // SENTRYBOT
	192,  // SPELLBOT
	256,  // GYROBOT
	32,   // DUMMYBOT
	128,  // BUGBEAR
	256,  // DRYAD
	256,  // MYCONID
	256,  // SALAMANDER
	256,  // GREMLIN
	192,  // REVENANT_SKULL
	256,  // MINIMIMIC
	64,  // ADORCISED_WEAPON
	128, // FLAME_ELEMENTAL
	256, // HOLOGRAM
	128, // MOTH_SMALL
	128, // EARTH_ELEMENTAL
	256, // DUCK_SMALL
	256, // MONSTER_UNUSED_6
	256, // MONSTER_UNUSED_7
	256  // MONSTER_UNUSED_8
};

int monsterGlobalAnimationMultiplier = 10;
int monsterGlobalAttackTimeMultiplier = 1;

std::string getMonsterLocalizedName(Monster creature, Stat* optionalStats)
{
	if ( creature == BUGBEAR )
	{
		return Language::get(6256);
	}
	else if ( creature == MOTH_SMALL && optionalStats && MonsterData_t::nameMatchesSpecialNPCName(*optionalStats, "fire sprite") )
	{
		return optionalStats->name;
	}
	else if ( creature >= DRYAD && creature <= GREMLIN )
	{
		return Language::get(6358 + (creature - DRYAD));
	}
	else if ( creature >= REVENANT_SKULL && creature <= MINIMIMIC )
	{
		return Language::get(6568 + (creature - REVENANT_SKULL));
	}
	else if ( creature >= MONSTER_ADORCISED_WEAPON && creature <= MONSTER_UNUSED_8 )
	{
		return Language::get(6580 + (creature - MONSTER_ADORCISED_WEAPON));
	}
	else if ( creature < KOBOLD )
	{
	    if (creature == SPIDER && ((!intro && arachnophobia_filter) || (intro && MainMenu::arachnophobia_filter)) ) {
		    return Language::get(102);
	    } else {
		    return Language::get(90 + creature);
	    }
	}
	else
	{
		return Language::get(2000 + creature - KOBOLD);
	}
	return "nothing";
}

std::string getMonsterLocalizedPlural(Monster creature)
{
	if ( creature == BUGBEAR )
	{
		return Language::get(6257);
	}
	else if ( creature >= DRYAD && creature <= GREMLIN )
	{
		return Language::get(6362 + (creature - DRYAD));
	}
	else if ( creature >= REVENANT_SKULL && creature <= MINIMIMIC )
	{
		return Language::get(6570 + (creature - REVENANT_SKULL));
	}
	else if ( creature >= MONSTER_ADORCISED_WEAPON && creature <= MONSTER_UNUSED_8 )
	{
		return Language::get(6589 + (creature - MONSTER_ADORCISED_WEAPON));
	}
	if ( creature < KOBOLD )
	{
	    if (creature == SPIDER && ((!intro && arachnophobia_filter) || (intro && MainMenu::arachnophobia_filter))) {
		    return Language::get(123);
	    } else {
		    return Language::get(111 + creature);
	    }
	}
	else
	{
		return Language::get(2050 + creature - KOBOLD);
	}
	return "nothings";
}
std::string getMonsterLocalizedInjury(Monster creature)
{
	if ( creature == BUGBEAR )
	{
		return Language::get(6258);
	}
	else if ( creature >= DRYAD && creature <= GREMLIN )
	{
		return Language::get(6366 + (creature - DRYAD));
	}
	else if ( creature >= REVENANT_SKULL && creature <= MINIMIMIC )
	{
		return Language::get(6572 + (creature - REVENANT_SKULL));
	}
	else if ( creature >= MONSTER_ADORCISED_WEAPON && creature <= MONSTER_UNUSED_8 )
	{
		return Language::get(6598 + (creature - MONSTER_ADORCISED_WEAPON));
	}
	if ( creature < KOBOLD )
	{
	    if (creature == SPIDER && ((!intro && arachnophobia_filter) || (intro && MainMenu::arachnophobia_filter)) ) {
		    return Language::get(144);
	    } else {
		    return Language::get(132 + creature);
	    }
	}
	else
	{
		return Language::get(2100 + creature - KOBOLD);
	}
	return "hit type";
}

void ShopkeeperPlayerHostility_t::reset()
{
	for ( int i = 0; i < MAXPLAYERS; ++i )
	{
		playerHostility[i].clear();
	}
}
ShopkeeperPlayerHostility_t::ShopkeeperPlayerHostility_t()
{
	reset();
};

void ShopkeeperPlayerHostility_t::resetPlayerHostility(const int player, bool clearAll)
{
	if ( player < 0 || player >= MAXPLAYERS ) { return; }

	if ( auto h = getPlayerHostility(player) )
	{
		if ( h->wantedLevel != NO_WANTED_LEVEL && h->wantedLevel != FAILURE_TO_IDENTIFY )
		{
			if ( h->equipment == 0 ) // if we had a facemask, the wanted would still be in effect
			{
				messagePlayerColor(player, MESSAGE_STATUS, makeColorRGB(0, 255, 0), Language::get(4304));
			}
		}
		if ( h->wantedLevel != FAILURE_TO_IDENTIFY )
		{
			h->wantedLevel = NO_WANTED_LEVEL;
			h->bRequiresNetUpdate = true;
		}
	}
	if ( clearAll )
	{
		Uint32 type = stats[player]->type;
		Uint8 equipment = 0;
		if ( type == SUCCUBUS || type == INCUBUS
			|| type == TROLL || type == RAT || type == SPIDER || type == CREATURE_IMP )
		{
			// no sex modifier
		}
		else
		{
			type |= (stats[player]->sex == sex_t::MALE ? 0 : 1) << 8;
		}

		if ( (type & 0xFF) == TROLL || (type & 0xFF) == RAT || (type & 0xFF) == SPIDER || (type & 0xFF) == CREATURE_IMP )
		{
			// no equipment modifier
		}
		else
		{
			if ( stats[player]->mask && stats[player]->mask->type == MASK_BANDIT && !(players[player]->entity && players[player]->entity->isInvisible(stats[player])) )
			{
				equipment = 1 + (stats[player]->mask->appearance % items[MASK_BANDIT].variations);
			}
			type |= (0x7F & (equipment)) << 9;
		}

		for ( auto h2 = playerHostility[player].begin(); h2 != playerHostility[player].end(); ++h2 )
		{
			if ( h2->first == type )
			{
				continue;
			}
			if ( h2->second.wantedLevel != NO_WANTED_LEVEL && h2->second.wantedLevel != FAILURE_TO_IDENTIFY )
			{
				h2->second.wantedLevel = NO_WANTED_LEVEL;
				h2->second.bRequiresNetUpdate = true;
			}
		}
	}
}

bool ShopkeeperPlayerHostility_t::isPlayerEnemy(const int player)
{
	if ( player < 0 || player >= MAXPLAYERS ) { return false; }

	Monster type = stats[player]->type;
	if ( !playerRaceCheckHostility(player, type) )
	{ 
		return true;
	}
	if ( auto h = getPlayerHostility(player) )
	{
		return h->wantedLevel != NO_WANTED_LEVEL;
	}
	return false;
}

bool ShopkeeperPlayerHostility_t::playerRaceCheckHostility(const int player, const Monster type) const
{
	if ( player < 0 || player >= MAXPLAYERS ) { return false; }
	if ( type != HUMAN && type != AUTOMATON && type != DRYAD && type != MYCONID && type != SALAMANDER && type != GNOME ) 
	{
		if ( stats[player] && stats[player]->mask && stats[player]->mask->type == MONOCLE )
		{
			if ( !stats[player]->getEffectActiveUnchecked(EFF_SHAPESHIFT) && !(players[player]->entity && players[player]->entity->isInvisible(stats[player])) )
			{
				return true;
			}
		}
		return false;
	}
	return true;
}
ShopkeeperPlayerHostility_t::PlayerRaceHostility_t* ShopkeeperPlayerHostility_t::getPlayerHostility(const int player, Uint32 overrideType)
{
	if ( player < 0 || player >= MAXPLAYERS ) { return nullptr; }

	Uint32 type = stats[player]->type;
	Uint8 equipment = 0;
	if ( type == SUCCUBUS || type == INCUBUS
		|| type == TROLL || type == RAT || type == SPIDER || type == CREATURE_IMP )
	{
		// no sex modifier
	}
	else
	{
		type |= (stats[player]->sex == sex_t::MALE ? 0 : 1) << 8;
	}

	if ( (type & 0xFF) == TROLL || (type & 0xFF) == RAT || (type & 0xFF) == SPIDER || (type & 0xFF) == CREATURE_IMP )
	{
		// no equipment modifier
	}
	else
	{
		if ( stats[player]->mask && stats[player]->mask->type == MASK_BANDIT && !(players[player]->entity && players[player]->entity->isInvisible(stats[player])) )
		{
			equipment = 1 + (stats[player]->mask->appearance % items[MASK_BANDIT].variations);
		}
		type |= (0x7F & (equipment)) << 9;
	}

	if ( overrideType != NOTHING )
	{
		type = overrideType;
	}

	auto hostility = playerHostility[player].find(type);
	if ( hostility == playerHostility[player].end() )
	{
		auto wantedLevel = NO_WANTED_LEVEL;
		if ( equipment >= 1 && equipment <= 3 )
		{
			wantedLevel = FAILURE_TO_IDENTIFY;
		}
		hostility = playerHostility[player].emplace(
			type, PlayerRaceHostility_t(type, wantedLevel, player)).first;
	}
	else
	{
		if ( hostility->second.wantedLevel == NO_WANTED_LEVEL )
		{
			if ( equipment >= 1 && equipment <= 3 )
			{
				hostility->second.wantedLevel = FAILURE_TO_IDENTIFY;
			}
		}
	}
	return &hostility->second;
}

ShopkeeperPlayerHostility_t::WantedLevel ShopkeeperPlayerHostility_t::getWantedLevel(const int player)
{
	if ( player < 0 || player >= MAXPLAYERS ) { return NO_WANTED_LEVEL; }

	//if ( !playerRaceCheckHostility(player, type) ) { return NO_WANTED_LEVEL; }
	if ( auto h = getPlayerHostility(player) )
	{
		return h->wantedLevel;
	}
	return NO_WANTED_LEVEL;
}

void ShopkeeperPlayerHostility_t::setWantedLevel(ShopkeeperPlayerHostility_t::PlayerRaceHostility_t& h, 
	ShopkeeperPlayerHostility_t::WantedLevel wantedLevel, Entity* shopkeeper, bool primaryPlayerCheck)
{
	assert(h.player >= 0 && h.player < MAXPLAYERS);
	assert(multiplayer != CLIENT);
	if ( h.player < 0 || h.player >= MAXPLAYERS ) { return; }

	bool checkNearbyPlayersForAccessory = false;
	if ( wantedLevel > NO_WANTED_LEVEL && wantedLevel != WANTED_FOR_AGGRESSION_SHOPKEEP_INITIATED )
	{
		checkNearbyPlayersForAccessory = primaryPlayerCheck;
	}

	if ( h.wantedLevel == NO_WANTED_LEVEL && wantedLevel > NO_WANTED_LEVEL )
	{
		if ( wantedLevel == WANTED_FOR_ACCESSORY )
		{
			messagePlayerColor(h.player, MESSAGE_STATUS, makeColorRGB(255, 0, 0), Language::get(4306));
		}
		else
		{
			messagePlayerColor(h.player, MESSAGE_STATUS, makeColorRGB(255, 0, 0), Language::get(4305));
		}

		Compendium_t::Events_t::eventUpdateCodex(h.player, Compendium_t::CPDM_WANTED_RUNS, "wanted", 1);
		Compendium_t::Events_t::eventUpdateCodex(h.player, Compendium_t::CPDM_WANTED_TIMES_RUN, "wanted", 1);
	}
	if ( h.wantedLevel != wantedLevel )
	{
		h.bRequiresNetUpdate = true;
	}
	if ( h.wantedLevel < wantedLevel )
	{
		h.wantedLevel = wantedLevel;
	}
	//messagePlayer(0, MESSAGE_DEBUG, "Player %d wanted level: %d", h.player, wantedLevel);
	
	if ( !checkNearbyPlayersForAccessory ) { return; }

	if ( shopkeeper )
	{
		bool inshop = false;
		//if ( shopx >= 0 && shopx < map.width && shopy >= 0 && shopy < map.height )
		//{
		//	// if the crime was inside a shop
		//	if ( shoparea[shopy + shopx * map.height] )
		//	{
		//		inshop = true;
		//	}
		//}
		//if ( base_playerx >= 0 && base_playerx < map.width && base_playery >= 0 && base_playery < map.height )
		//{
		//	// if the crime was inside a shop
		//	if ( shoparea[base_playery + base_playerx * map.height] )
		//	{
		//		inshop = true;
		//	}
		//}
		for ( int i = 0; i < MAXPLAYERS; ++i )
		{
			if ( h.player == i ) { continue; }
			if ( !players[i]->entity ) { continue; }

			if ( inshop )
			{
				int secondary_playerx = static_cast<int>(players[i]->entity->x) >> 4;
				int secondary_playery = static_cast<int>(players[i]->entity->y) >> 4;
				if ( secondary_playerx >= 0 && secondary_playerx < map.width && secondary_playery >= 0 && secondary_playery < map.height )
				{
					// if the accessory was inside a shop, no need for LOS checks.
					if ( shoparea[secondary_playery + secondary_playerx * map.height] )
					{
						if ( auto h2 = getPlayerHostility(i) )
						{
							setWantedLevel(*h2, WantedLevel::WANTED_FOR_ACCESSORY, shopkeeper, false);
							++h2->numAccessories;
							Compendium_t::Events_t::eventUpdateCodex(h.player, Compendium_t::CPDM_WANTED_INFLUENCE, "wanted", 1);
							Compendium_t::Events_t::eventUpdateCodex(h2->player, Compendium_t::CPDM_WANTED_CRIMES_RUN, "wanted", 1);
							continue;
						}
					}
				}
			}

			real_t monsterVisionRange = sightranges[SHOPKEEPER];
			if ( players[i]->mechanics.ensemblePlaying >= 0 )
			{
				monsterVisionRange = std::max(monsterVisionRange, 5 * 16.0);
			}
			double targetDistanceSquared = (shopkeeper->x - players[i]->entity->x) * (shopkeeper->x - players[i]->entity->x)
				+ (shopkeeper->y - players[i]->entity->y) * (shopkeeper->y - players[i]->entity->y);

			if ( targetDistanceSquared > monsterVisionRange * monsterVisionRange )
			{
				continue;
			}
			const int light = players[i]->entity->entityLightAfterReductions(*stats[i], shopkeeper);
			if ( light > 0 && targetDistanceSquared < static_cast<double>(light) * light )
			{
				Entity* ohitentity = hit.entity;
				real_t tangent = atan2(players[i]->entity->y - shopkeeper->y, players[i]->entity->x - shopkeeper->x);
				lineTrace(shopkeeper, shopkeeper->x, shopkeeper->y, tangent, monsterVisionRange, 0, true);

				bool found = hit.entity == players[i]->entity;
				hit.entity = ohitentity;

				if ( found )
				{
					if ( auto h2 = getPlayerHostility(i) )
					{
						setWantedLevel(*h2, WantedLevel::WANTED_FOR_ACCESSORY, shopkeeper, false);
						++h2->numAccessories;
						Compendium_t::Events_t::eventUpdateCodex(h.player, Compendium_t::CPDM_WANTED_INFLUENCE, "wanted", 1);
						Compendium_t::Events_t::eventUpdateCodex(h2->player, Compendium_t::CPDM_WANTED_CRIMES_RUN, "wanted", 1);
					}
				}
			}
		}
	}
}

void ShopkeeperPlayerHostility_t::onShopkeeperDeath(Entity* my, Stat* myStats, Entity* attacker)
{
	if ( shopIsMysteriousShopkeeper(my) ) { return; }
	if ( my && myStats && attacker && myStats->type == SHOPKEEPER )
	{
		if ( attacker->behavior == &actPlayer )
		{
			if ( auto h = getPlayerHostility(attacker->skill[2]) )
			{
				setWantedLevel(*h, WantedLevel::WANTED_FOR_KILL, my, true);
				++h->numKills;
				Compendium_t::Events_t::eventUpdateCodex(h->player, Compendium_t::CPDM_WANTED_CRIMES_RUN, "wanted", 1);
			}
		}
		else if ( attacker->behavior == &actMonster )
		{
			if ( Entity* leader = attacker->monsterAllyGetPlayerLeader() )
			{
				ShopkeeperPlayerHostility.onShopkeeperHit(my, myStats, leader);
			}
		}
	}
}
void ShopkeeperPlayerHostility_t::onShopkeeperHit(Entity* my, Stat* myStats, Entity* attacker)
{
	if ( shopIsMysteriousShopkeeper(my) ) { return; }
	if ( my && myStats && attacker && myStats->type == SHOPKEEPER )
	{
		if ( attacker->behavior == &actPlayer )
		{
			if ( auto h = getPlayerHostility(attacker->skill[2]) )
			{
				setWantedLevel(*h, WantedLevel::WANTED_FOR_AGGRESSION, my, true);
				++h->numAggressions;
				Compendium_t::Events_t::eventUpdateCodex(h->player, Compendium_t::CPDM_WANTED_CRIMES_RUN, "wanted", 1);
			}
		}
	}
}

void ShopkeeperPlayerHostility_t::updateShopkeeperActMonster(Entity& my, Stat& myStats, bool ringconflict)
{
	// unused? if attacking after a ring of conflict then it could set enemy
	return;
	if ( ringconflict ) { return; }
	if ( shopIsMysteriousShopkeeper(&my) ) { return; }
	if ( Entity* entity = uidToEntity(my.monsterTarget) )
	{
		if ( entity->behavior == &actPlayer )
		{
			const int player = entity->skill[2];
			if ( auto h = getPlayerHostility(player) )
			{
				auto oldWantedLevel = h->wantedLevel;
				setWantedLevel(*h, WantedLevel::WANTED_FOR_AGGRESSION_SHOPKEEP_INITIATED, &my, false);
				if ( h->numAggressions == 0 && oldWantedLevel == WantedLevel::NO_WANTED_LEVEL )
				{
					++h->numAggressions;
				}
			}
		}
	}
}

void ShopkeeperPlayerHostility_t::serverSendClientUpdate(const bool force)
{
	if ( multiplayer != SERVER ) { return; }

	for ( int c = 1; c < MAXPLAYERS; ++c )
	{
		if ( client_disconnected[c] == true || players[c]->isLocalPlayer() )
		{
			continue;
		}
		
		for ( auto& entry : playerHostility[c] )
		{
			auto& hostility = entry.second;
			if ( !force && !hostility.bRequiresNetUpdate )
			{
				continue;
			}
			hostility.bRequiresNetUpdate = false;

			strcpy((char*)net_packet->data, "SHPH");
			net_packet->data[4] = (int)hostility.wantedLevel;
			const Uint16 max = 0xFFFF;
			SDLNet_Write16(std::min(max, (Uint16)hostility.numKills), &net_packet->data[5]);
			SDLNet_Write16(std::min(max, (Uint16)hostility.numAggressions), &net_packet->data[7]);
			SDLNet_Write16(std::min(max, (Uint16)hostility.numAccessories), &net_packet->data[9]);
			SDLNet_Write32(hostility.type, &net_packet->data[11]);
			net_packet->address.host = net_clients[c - 1].host;
			net_packet->address.port = net_clients[c - 1].port;
			net_packet->len = 15;
			sendPacketSafe(net_sock, -1, net_packet, c - 1);
		}
	}
}

ShopkeeperPlayerHostility_t ShopkeeperPlayerHostility;

bool Entity::monsterAlertBeforeHit(Entity* attacker)
{
	if ( !attacker )
	{
		return false;
	}

	bool alertTarget = true;
	if ( attacker->behavior == &actMonster && attacker->monsterAllyIndex != -1 )
	{
		if ( behavior == &actMonster && monsterAllyIndex != -1 )
		{
			// if a player ally + hit another ally, don't aggro back
			alertTarget = false;
		}
	}

	if ( Stat* myStats = getStats() )
	{
		if ( myStats->getEffectActiveUnchecked(EFF_NUMBING_BOLT) )
		{
			alertTarget = false;
			const real_t yawCos = cos(yaw);
			const real_t yawSin = sin(yaw);
			spawnFloatingSpriteMisc(134, x + (-4 + local_rng.rand() % 9) + yawCos * 2,
				y + (-4 + local_rng.rand() % 9) + yawSin * 2, z + local_rng.rand() % 4);
			setEffect(EFF_NUMBING_BOLT, false, 0, false);
		}
	}

	return alertTarget;
}

void Entity::updateEntityOnHit(Entity* attacker, bool alertTarget)
{
	if ( !attacker ) return;
	if ( attacker == this ) { return; }
	const auto attackerBehavior = attacker->behavior;

	if ( Stat* myStats = getStats() )
	{
		const Uint8 penanceEffect = myStats->getEffectActiveUnchecked(EFF_PENANCE);
		const Uint8 commandEffect = myStats->getEffectActiveUnchecked(EFF_COMMAND);
		const bool attackerHasPlayerLeader = attackerBehavior == &actMonster
			&& (penanceEffect || commandEffect)
			&& attacker->monsterAllyGetPlayerLeader();
		if ( penanceEffect )
		{
			if ( attacker )
			{
				if ( attackerBehavior == &actPlayer || attackerHasPlayerLeader )
				{
					if ( penanceEffect >= 1 && penanceEffect < 1 + MAXPLAYERS )
					{
						setEffect(EFF_PENANCE, false, 0, true);
					}
				}
			}
		}
		if ( myStats->getEffectActiveUnchecked(EFF_SEEK_CREATURE) )
		{
			setEffect(EFF_SEEK_CREATURE, false, 0, true);
		}
		if ( commandEffect )
		{
			if ( attacker && (attackerBehavior == &actPlayer || attackerHasPlayerLeader) )
			{
				if ( commandEffect >= 1 && commandEffect < 1 + MAXPLAYERS )
				{
					players[commandEffect - 1]->mechanics.targetsRefuseCompel.insert(this->getUID());
				}
				setEffect(EFF_COMMAND, false, 0, true);
			}
		}
		/*if ( myStats->getEffectActive(EFF_HEALING_WORD) )
		{
			setEffect(EFF_HEALING_WORD, false, 0, false);
		}*/
		if ( myStats->type == SHOPKEEPER )
		{
			if ( alertTarget )
			{
				if ( attackerBehavior == &actPlayer )
				{
					ShopkeeperPlayerHostility.onShopkeeperHit(this, myStats, attacker);
				}
				/*else if ( attacker->behavior == &actMonster )
				{
					if ( Entity* leader = attacker->monsterAllyGetPlayerLeader() )
					{
						ShopkeeperPlayerHostility.onShopkeeperHit(this, myStats, leader);
					}
				}*/
			}
		}
		else if ( myStats->type == MIMIC )
		{
			disturbMimic(attacker, true, true);
		}
		else if ( myStats->type == BAT_SMALL )
		{
			disturbBat(attacker, true, true);
		}
	}
}

MonsterAllyFormation_t monsterAllyFormations;
bool MonsterAllyFormation_t::getFollowLocation(Uint32 uid, Uint32 leaderUid, std::pair<int, int>& outPos)
{
	outPos.first = -1;
	outPos.second = -1;
	Entity* leader = uidToEntity(leaderUid);
	if ( !leader ) { return false; }
	if ( leader->behavior != &actPlayer && leader->behavior != &actMonster ) { return false; }

	const auto leaderUnitsIt = units.find(leaderUid);
	if ( leaderUnitsIt == units.end() )
	{
		return false;
	}
	const auto& leaderUnits = leaderUnitsIt->second;
	auto findMelee = leaderUnits.meleeUnits.find(uid);
	auto findRanged = leaderUnits.rangedUnits.find(uid);

	bool found = false;
	if ( findMelee != leaderUnits.meleeUnits.end() )
	{
		if ( findMelee->second.init )
		{
			outPos.first = findMelee->second.x;
			outPos.second = findMelee->second.y;
			found = true;
		}
	}
	if ( findRanged != leaderUnits.rangedUnits.end() )
	{
		if ( findRanged->second.init )
		{
			outPos.first = findRanged->second.x;
			outPos.second = findRanged->second.y;
			found = true;
		}
	}

	return found;
}

void MonsterAllyFormation_t::updateOnPathFail(Uint32 uid, Entity* entity)
{
	if ( !entity )
	{
		entity = uidToEntity(uid);
	}

	if ( !entity )
	{
		return;
	}

	if ( Stat* myStats = entity->getStats() )
	{
		if ( myStats->leader_uid != 0 )
		{
			auto find = units.find(myStats->leader_uid);
			if ( find != units.end() )
			{
				auto find2 = find->second.meleeUnits.find(uid);
				if ( find2 != find->second.meleeUnits.end() )
				{
					find2->second.pathingDelay = std::min(10, find2->second.pathingDelay + 1);
					find2->second.tryExtendPath = std::max(0, find2->second.tryExtendPath - 2);
					if ( find2->second.pathingDelay == 5 )
					{
						// see if we can't do an extended search to succeed
						find2->second.tryExtendPath = 10;
					}
					return;
				}
				auto find3 = find->second.rangedUnits.find(uid);
				if ( find3 != find->second.rangedUnits.end() )
				{
					find3->second.pathingDelay = std::min(10, find3->second.pathingDelay + 1);
					find3->second.tryExtendPath = std::max(0, find3->second.tryExtendPath - 2);
					if ( find3->second.pathingDelay == 5 )
					{
						// see if we can't do an extended search to succeed
						find3->second.tryExtendPath = 10; 
					}
					return;
				}
			}
		}
	}
}

void MonsterAllyFormation_t::updateOnPathSucceed(Uint32 uid, Entity* entity)
{
	if ( !entity )
	{
		entity = uidToEntity(uid);
	}

	if ( !entity )
	{
		return;
	}

	if ( Stat* myStats = entity->getStats() )
	{
		if ( myStats->leader_uid != 0 )
		{
			auto find = units.find(myStats->leader_uid);
			if ( find != units.end() )
			{
				auto find2 = find->second.meleeUnits.find(uid);
				if ( find2 != find->second.meleeUnits.end() )
				{
					find2->second.pathingDelay = std::max(0, find2->second.pathingDelay - 2);
					find2->second.tryExtendPath = std::max(0, find2->second.tryExtendPath - 1);
					return;
				}
				auto find3 = find->second.rangedUnits.find(uid);
				if ( find3 != find->second.rangedUnits.end() )
				{
					find3->second.pathingDelay = std::max(0, find3->second.pathingDelay - 2);
					find3->second.tryExtendPath = std::max(0, find3->second.tryExtendPath - 1);
					return;
				}
			}
		}
	}
}

void MonsterAllyFormation_t::updateOnFollowCommand(Uint32 uid, Entity* entity)
{
	if ( !entity )
	{
		entity = uidToEntity(uid);
	}

	if ( !entity )
	{
		return;
	}

	if ( Stat* myStats = entity->getStats() )
	{
		if ( myStats->leader_uid != 0 )
		{
			auto find = units.find(myStats->leader_uid);
			if ( find != units.end() )
			{
				auto find2 = find->second.meleeUnits.find(uid);
				if ( find2 != find->second.meleeUnits.end() )
				{
					find2->second.pathingDelay = 0;
					find2->second.tryExtendPath = 10;
					return;
				}
				auto find3 = find->second.rangedUnits.find(uid);
				if ( find3 != find->second.rangedUnits.end() )
				{
					find3->second.pathingDelay = 0;
					find3->second.tryExtendPath = 10;
					return;
				}
			}
		}
	}
}

int MonsterAllyFormation_t::getFollowerChaseLeaderInterval(Entity& my, Stat& myStats)
{
	const Uint32 myUid = my.getUID();
	if ( myStats.leader_uid != 0 )
	{
		auto find = units.find(myStats.leader_uid);
		if ( find != units.end() )
		{
			auto find2 = find->second.meleeUnits.find(myUid);
			if ( find2 != find->second.meleeUnits.end() )
			{
				return find2->second.pathingDelay * TICKS_PER_SECOND + TICKS_PER_SECOND;
			}
			auto find3 = find->second.rangedUnits.find(myUid);
			if ( find3 != find->second.rangedUnits.end() )
			{
				return find3->second.pathingDelay * TICKS_PER_SECOND + TICKS_PER_SECOND;
			}
		}
	}
	return TICKS_PER_SECOND;
}

int MonsterAllyFormation_t::getFollowerPathingDelay(Entity& my, Stat& myStats)
{
	const Uint32 myUid = my.getUID();
	if ( myStats.leader_uid != 0 )
	{
		auto find = units.find(myStats.leader_uid);
		if ( find != units.end() )
		{
			auto find2 = find->second.meleeUnits.find(myUid);
			if ( find2 != find->second.meleeUnits.end() )
			{
				return find2->second.pathingDelay;
			}
			auto find3 = find->second.rangedUnits.find(myUid);
			if ( find3 != find->second.rangedUnits.end() )
			{
				return find3->second.pathingDelay;
			}
		}
	}
	return 0;
}

int MonsterAllyFormation_t::getFollowerTryExtendedPathSearch(Entity& my, Stat& myStats)
{
	const Uint32 myUid = my.getUID();
	if ( myStats.leader_uid != 0 )
	{
		auto find = units.find(myStats.leader_uid);
		if ( find != units.end() )
		{
			auto find2 = find->second.meleeUnits.find(myUid);
			if ( find2 != find->second.meleeUnits.end() )
			{
				return find2->second.tryExtendPath;
			}
			auto find3 = find->second.rangedUnits.find(myUid);
			if ( find3 != find->second.rangedUnits.end() )
			{
				return find3->second.tryExtendPath;
			}
		}
	}
	return 0;
}

void MonsterAllyFormation_t::updateFormation(Uint32 leaderUid, Uint32 monsterUpdateUid)
{
	Entity* leader = uidToEntity(leaderUid);
	if ( !leader ) { return; }
	if ( !(leader->behavior == &actPlayer || leader->behavior == &actMonster) ) { return; }
	auto& leaderUnits = units[leaderUid];

	if ( monsterUpdateUid == 0 )
	{
		if ( (ticks - leaderUnits.updatedOnTick) < TICKS_PER_SECOND )
		{
			return;
		}
		leaderUnits.updatedOnTick = ticks;
	}
	else if ( monsterUpdateUid != 0 ) // monster updated on behalf of leader
	{
		leaderUnits.meleeUnits.try_emplace(monsterUpdateUid); // insert myself if needed
		return;
	}

	if ( leader->behavior == &actPlayer )
	{
		if ( Stat* leaderStats = leader->getStats() )
		{
			for ( node_t* allyNode = leaderStats->FOLLOWERS.first; allyNode != nullptr; allyNode = allyNode->next )
			{
				Uint32* c = (Uint32*)allyNode->element;
				if ( !c ) {	continue; }
				Uint32 allyUid = *c;
				Entity* ally = uidToEntity(allyUid);
				if ( !ally ) { continue; }
				Stat* stat = ally->getStats();
				if ( !stat ) { continue; }
				if ( stat->type == GYROBOT || monsterIsImmobileTurret(ally, stat) )
				{
					continue;
				}

				bool isRanged = ally->hasRangedWeapon(false, stat);
				if ( isRanged )
				{
					leaderUnits.rangedUnits.try_emplace(allyUid);
					leaderUnits.meleeUnits.erase(allyUid);
				}
				else
				{
					leaderUnits.meleeUnits.try_emplace(allyUid);
					leaderUnits.rangedUnits.erase(allyUid);
				}
			}
		}
	}

	if ( leader->behavior == &actPlayer && players[leader->skill[2]]->ghost.isActive() && players[leader->skill[2]]->ghost.isSpiritGhost() )
	{
		leader = players[leader->skill[2]]->ghost.my;
	}
	const real_t leaderYawCos = cos(leader->yaw);
	const real_t leaderYawSin = sin(leader->yaw);
	const real_t leaderYawQuarterCos = -leaderYawSin;
	const real_t leaderYawQuarterSin = leaderYawCos;
	const real_t leaderYawPiCos = -leaderYawCos;
	const real_t leaderYawPiSin = -leaderYawSin;
	const real_t leaderX = leader->x;
	const real_t leaderY = leader->y;

	size_t formationIndex = 0;
	for ( auto& unit : leaderUnits.meleeUnits )
	{
		if ( unit.second.expired ) { continue; }
		Entity* ally = uidToEntity(unit.first);
		if ( !ally )
		{
			unit.second.expired = true;
			continue;
		}
		bool found = false;
		while ( !found )
		{
			if ( formationIndex >= formationShape.size() )
			{
				break;
			}

			real_t offsetx = formationShape[formationIndex].second;
			real_t offsety = formationShape[formationIndex].first;

			real_t x = leaderX;
			real_t y = leaderY;
			x += (offsety * leaderYawQuarterCos * 16.0);
			y += (offsety * leaderYawQuarterSin * 16.0);

			x += (-offsetx * leaderYawPiCos * 16.0);
			y += (-offsetx * leaderYawPiSin * 16.0);
			/*messagePlayer(0, MESSAGE_DEBUG, "%.2f %.2f", x / 16, y / 16);

			Entity* particle = spawnMagicParticle(leader);
			particle->sprite = 576;
			particle->x = x;
			particle->y = y;
			particle->z = 0;
			particle->scalex = 2.0;
			particle->scaley = 2.0;
			particle->scalez = 2.0;*/

			Entity* ohitentity = hit.entity;
			real_t oldx = ally->x;
			real_t oldy = ally->y;
			ally->x = x;
			ally->y = y;
			double tangent = atan2(leaderY - ally->y, leaderX - ally->x);
			bool oldPassable = leader->flags[PASSABLE]; // hack to linetrace ghosts
			leader->flags[PASSABLE] = false;
			lineTraceTarget(ally, ally->x, ally->y, tangent, 128, 0, false, leader);
			leader->flags[PASSABLE] = oldPassable;
			if ( hit.entity == leader )
			{
				found = true;
				unit.second.x = (static_cast<int>(x) >> 4);
				unit.second.y = (static_cast<int>(y) >> 4);
				unit.second.init = true;
			}
			ally->x = oldx;
			ally->y = oldy;
			hit.entity = ohitentity;
			++formationIndex;
		}
	}
	for ( auto& unit : leaderUnits.rangedUnits )
	{
		if ( unit.second.expired ) { continue; }
		Entity* ally = uidToEntity(unit.first);
		if ( !ally )
		{
			unit.second.expired = true;
			continue;
		}
		bool found = false;
		while ( !found )
		{
			if ( formationIndex >= formationShape.size() )
			{
				break;
			}

			real_t offsetx = formationShape[formationIndex].second;
			real_t offsety = formationShape[formationIndex].first;

			real_t x = leaderX;
			real_t y = leaderY;
			x += (offsety * leaderYawQuarterCos * 16.0);
			y += (offsety * leaderYawQuarterSin * 16.0);

			x += (-offsetx * leaderYawPiCos * 16.0);
			y += (-offsetx * leaderYawPiSin * 16.0);
			/*messagePlayer(0, MESSAGE_DEBUG, "%.2f %.2f", x / 16, y / 16);

			Entity* particle = spawnMagicParticle(leader);
			particle->sprite = 576;
			particle->x = x;
			particle->y = y;
			particle->z = 0;
			particle->scalex = 2.0;
			particle->scaley = 2.0;
			particle->scalez = 2.0;*/

			Entity* ohitentity = hit.entity;
			real_t oldx = ally->x;
			real_t oldy = ally->y;
			ally->x = x;
			ally->y = y;
			double tangent = atan2(leaderY - ally->y, leaderX - ally->x);
			bool oldPassable = leader->flags[PASSABLE]; // hack to linetrace ghosts
			leader->flags[PASSABLE] = false;
			lineTraceTarget(ally, ally->x, ally->y, tangent, 128, 0, false, leader);
			leader->flags[PASSABLE] = oldPassable;
			if ( hit.entity == leader )
			{
				found = true;
				unit.second.x = (static_cast<int>(x) >> 4);
				unit.second.y = (static_cast<int>(y) >> 4);
				unit.second.init = true;
			}
			ally->x = oldx;
			ally->y = oldy;
			hit.entity = ohitentity;
			++formationIndex;
		}
	}
}

/*-------------------------------------------------------------------------------

	summonMonster

	summons a monster near (but not at) the given location

-------------------------------------------------------------------------------*/

void summonMonsterClient(Monster creature, long x, long y, Uint32 uid)
{
	if ( Entity* entity = summonMonster(creature, x, y) )
	{
		entity->flags[INVISIBLE] = false;
		entity->setUID(uid);
	}
}

Entity* summonMonster(Monster creature, long x, long y, bool forceLocation)
{
    auto entity = summonMonsterNoSmoke(creature, x, y, forceLocation);

    // make a puff
    if (entity) {
        if (creature == MINOTAUR) {
            // extra big poof
            auto poof = spawnPoof(entity->x, entity->y, -8, 2.0);
        }
        else if (creature == GYROBOT) {
            // small poof
            auto poof = spawnPoof(entity->x, entity->y, 4, 0.5);
        }
		else if ( creature == MOTH_SMALL || creature == FLAME_ELEMENTAL || creature == DUCK_SMALL )
		{
			// small poof
			auto poof = spawnPoof(entity->x, entity->y, -6, 0.5);
		}
		else if ( creature == EARTH_ELEMENTAL )
		{
			// no poof
		}
        else {
            (void)spawnPoof(entity->x, entity->y, 0, 1.0);
        }
    }

    return entity;
}

Entity* summonMonsterNoSmoke(Monster creature, long x, long y, bool forceLocation)
{
	Entity* entity = newEntity(-1, 1, map.entities, map.creatures); //Monster entity.
	//Set the monster's variables.
	entity->sizex = 4;
	entity->sizey = 4;
	entity->x = x;
	entity->y = y;
	entity->z = 6;
	if ( creature == MIMIC )
	{
		entity->yaw = 90 * (local_rng.rand() % 4) * PI / 180.0;
		entity->monsterLookDir = entity->yaw;
	}
	else
	{
		entity->yaw = (local_rng.rand() % 360) * PI / 180.0;
	}
	entity->behavior = &actMonster;
	entity->flags[UPDATENEEDED] = true;
	entity->flags[INVISIBLE] = true;
	entity->ranbehavior = true;
	entity->skill[5] = nummonsters;

	Stat* myStats = nullptr;
	if ( multiplayer != CLIENT )
	{
		// Need to give the entity its list stuff.
		// create an empty first node for traversal purposes
		node_t* node = nullptr;
		node = list_AddNodeFirst(&entity->children);
		node->element = nullptr;
		node->deconstructor = &emptyDeconstructor;

		myStats = new Stat(creature + 1000);
		node = list_AddNodeLast(&entity->children); //ASSUMING THIS ALREADY EXISTS WHEN THIS FUNCTION IS CALLED.
		node->element = myStats;
		node->size = sizeof(myStats);
		node->deconstructor = &statDeconstructor;
		if ( entity->parent )
		{
			myStats->leader_uid = entity->parent;
			entity->parent = 0;
		}
		myStats->type = creature;
	}
	else
	{
		//Give dummy stats.
		entity->clientStats = new Stat(creature + 1000);
	}

	if ( multiplayer != CLIENT )
	{
		if ( myStats->type == SLIME )
		{
			myStats->setAttribute("slime_type", "terrain_spawn_override");
		}
		if ( myStats->type == EARTH_ELEMENTAL )
		{
			myStats->setAttribute("earth_elemental_spawn", "terrain_spawn_override");
		}
	}

	// Find a free tile next to the source and then spawn it there.
	if ( multiplayer != CLIENT && !forceLocation )
	{
		if ( entityInsideSomething(entity) )
		{
			entity->x = x;
			entity->y = y - 16;
			if (!entityInsideSomething(entity))
			{
				goto end;    // north
			}
			entity->x = x;
			entity->y = y + 16;
			if (!entityInsideSomething(entity))
			{
				goto end;    // south
			}
			entity->x = x - 16;
			entity->y = y;
			if (!entityInsideSomething(entity))
			{
				goto end;    // west
			}
			entity->x = x + 16;
			entity->y = y;
			if (!entityInsideSomething(entity))
			{
				goto end;    // east
			}
			entity->x = x + 16;
			entity->y = y - 16;
			if (!entityInsideSomething(entity))
			{
				goto end;    // northeast
			}
			entity->x = x + 16;
			entity->y = y + 16;
			if (!entityInsideSomething(entity))
			{
				goto end;    // southeast
			}
			entity->x = x - 16;
			entity->y = y - 16;
			if (!entityInsideSomething(entity))
			{
				goto end;    // northwest
			}
			entity->x = x - 16;
			entity->y = y + 16;
			if (!entityInsideSomething(entity))
			{
				goto end;    // southwest
			}

			// we can't have monsters in walls...
			list_RemoveNode(entity->mynode);
			return nullptr;
		}
	}

end:

	if ( multiplayer != CLIENT )
	{
		if ( myStats->type == SLIME )
		{
			myStats->attributes.erase("slime_type");
		}
		if ( myStats->type == EARTH_ELEMENTAL )
		{
			myStats->attributes.erase("earth_elemental_spawn");
		}
	}

	nummonsters++;

	if ( multiplayer == SERVER )
	{
		const PlayableFloorId playableFloor = entity->playableFloor;
		strcpy((char*)net_packet->data,
			playableFloor == DEFAULT_PLAYABLE_FLOOR ? "SUMM" : "SUMZ");
		SDLNet_Write32((Uint32)creature, &net_packet->data[4]);
		SDLNet_Write32((Uint32)entity->x, &net_packet->data[8]);
		SDLNet_Write32((Uint32)entity->y, &net_packet->data[12]);
		SDLNet_Write32(entity->getUID(), &net_packet->data[16]);
		if ( playableFloor == DEFAULT_PLAYABLE_FLOOR )
		{
			net_packet->len = 20;
		}
		else
		{
			SDLNet_Write16(static_cast<Uint16>(playableFloor), &net_packet->data[20]);
			net_packet->len = 22;
		}

		for ( int c = 1; c < MAXPLAYERS; c++ )
		{
			if ( client_disconnected[c] || players[c]->isLocalPlayer() )
			{
				continue;
			}
			net_packet->address.host = net_clients[c - 1].host;
			net_packet->address.port = net_clients[c - 1].port;
			sendPacketSafe(net_sock, -1, net_packet, c - 1);
		}
	}

	return entity;
}

void summonManyMonster(Monster creature)
{
	for ( long x = 1; x < map.width - 1; ++x )
	{
		for ( long y = 1; y < map.height - 1; ++y )
		{
			summonMonster(creature, (x * 16) + 8, (y * 16) + 8);
		}
	}
}

/*-------------------------------------------------------------------------------

	monsterMoveAside

	Causes the monster given in *entity to move aside from the entity given
	in *my

-------------------------------------------------------------------------------*/

bool monsterMoveAside(Entity* my, Entity* entity, bool ignoreMonsterState)
{
	if ( !my || !entity )
	{
		return false;
	}

	if ( !ignoreMonsterState && my->monsterState != MONSTER_STATE_WAIT )
	{
		return false;
	}

	int x = 0, y = 0;
	const real_t entityYawCos = cos(entity->yaw);
	const real_t entityYawSin = sin(entity->yaw);
	if ( entityYawCos > .4 )
	{
		y += 16;
		if ( checkObstacle(my->x, my->y + y, my, NULL) )
		{
			y -= 32;
			if ( checkObstacle(my->x, my->y + y, my, NULL) )
			{
				y = 0;
				x += 16;
			}
		}
	}
	else if ( entityYawCos < -.4 )
	{
		y -= 16;
		if ( checkObstacle(my->x, my->y + y, my, NULL) )
		{
			y += 32;
			if ( checkObstacle(my->x, my->y + y, my, NULL) )
			{
				y = 0;
				x -= 16;
			}
		}
	}
	if ( entityYawSin > .4 )
	{
		x -= 16;
		if ( checkObstacle(my->x + x, my->y, my, NULL) )
		{
			x += 32;
			if ( checkObstacle(my->x + x, my->y, my, NULL) )
			{
				x = 0;
				y += 16;
			}
		}
	}
	else if ( entityYawSin < -.4 )
	{
		x += 16;
		if ( checkObstacle(my->x + x, my->y, my, NULL) )
		{
			x -= 32;
			if ( checkObstacle(my->x + x, my->y, my, NULL) )
			{
				x = 0;
				y -= 16;
			}
		}
	}

	// move away
	if ( x != 0 || y != 0 )
	{
		my->monsterState = MONSTER_STATE_PATH;
		my->monsterReleaseAttackTarget();
		my->monsterTargetX = my->x + x;
		my->monsterTargetY = my->y + y;
		serverUpdateEntitySkill(my, 0);
		return true;
	}
	return false;
}

int getMonsterInteractGreeting(Stat& myStats)
{
	if ( myStats.type == BUGBEAR )
	{
		return 6259;
	}
	else if ( myStats.type >= REVENANT_SKULL && myStats.type <= MINIMIMIC )
	{
		return 6574 + (myStats.type - REVENANT_SKULL);
	}
	else if ( myStats.type >= MONSTER_ADORCISED_WEAPON && myStats.type <= MONSTER_UNUSED_8 )
	{
		return (6607 + (myStats.type - MONSTER_ADORCISED_WEAPON));
	}
	else if ( myStats.type >= DRYAD && myStats.type <= GREMLIN )
	{
		return 6370 + (myStats.type - DRYAD);
	}
	else if ( myStats.type < BUGBEAR )
	{
		return 4262 + myStats.type;
	}
	else
	{
		return 4288; // ...
	}
}

/*-------------------------------------------------------------------------------

	act*

	The following function describes an entity behavior. The function
	takes a pointer to the entity that uses it as an argument.

-------------------------------------------------------------------------------*/

int devilstate = 0;
int devilacted = 0;
int devilroar = 0;
int devilsummonedtimes = 0;

bool makeFollower(int monsterclicked, bool ringconflict, char namesays[64], 
	Entity* my, Stat* myStats, bool checkReturnValueOnly)
{
	if ( !myStats || monsterclicked < 0 || monsterclicked >= MAXPLAYERS )
	{
		return false;
	}
	if ( ringconflict )
	{
		//Instant fail if ring of conflict is in effect. You have no allies!
		return false;
	}

	if ( !players[monsterclicked] || !players[monsterclicked]->entity || !stats[monsterclicked] )
	{
		return false;
	}

	const Monster race = myStats->type;

	if ( myStats->leader_uid != 0 && uidToEntity(myStats->leader_uid) )
	{
		//Handle the "I have a leader!" situation.
		if ( myStats->leader_uid == players[monsterclicked]->entity->getUID() )
		{
			//Follows this player already!
			if ( statGetINT(myStats, my) > -2 && race == HUMAN )
			{
				//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(535), namesays, stats[monsterclicked]->name);
				players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
					Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(535), stats[monsterclicked]->name);
			}
			else
			{
				//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(534), namesays);
				players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
					Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(getMonsterInteractGreeting(*myStats)), stats[monsterclicked]->name);
			}
		}
		else
		{
			//Follows somebody else.
			if ( statGetINT(myStats, my) > -2 && race == HUMAN )
			{
				//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(536), namesays, stats[monsterclicked]->name);
				players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
					Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(536), stats[monsterclicked]->name);
			}
			else
			{
				//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(534), namesays);
				players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
					Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(getMonsterInteractGreeting(*myStats)), stats[monsterclicked]->name);
			}

			if ( my->checkFriend(players[monsterclicked]->entity) )
			{
				//If friendly, move aside.
				monsterMoveAside(my, players[monsterclicked]->entity);
			}
		}

		return false;
	}

	if ( race == INCUBUS && myStats->getAttribute("special_npc") == "johann" )
	{
		return false;
	}

	bool canAlly = false;
	bool roseEvent = false;
	if ( skillCapstoneUnlocked(monsterclicked, PRO_LEADERSHIP) )
	{
		int allowedFollowers = 8;
		int numFollowers = 0;
		for ( node_t* node = stats[monsterclicked]->FOLLOWERS.first; node; node = node->next )
		{
			Entity* follower = nullptr;
			if ( (Uint32*)node->element )
			{
				follower = uidToEntity(*((Uint32*)node->element));
			}
			if ( follower )
			{
				Stat* followerStats = follower->getStats();
				if ( followerStats )
				{
					if ( !(followerStats->type == SENTRYBOT || followerStats->type == GYROBOT
						|| followerStats->type == SPELLBOT || followerStats->type == DUMMYBOT) )
					{
						++numFollowers;
					}
				}
			}
		}
		if ( allowedFollowers > numFollowers )
		{
			//Can control humans & goblins & goatmen & insectoids.
			//TODO: Control humanoids in general? Or otherwise something from each tileset.
			if ( (stats[monsterclicked]->type == HUMAN && race == HUMAN)
				|| race == GOBLIN
				|| (race == AUTOMATON && !(stats[monsterclicked]->type == DRYAD 
											|| stats[monsterclicked]->type == MYCONID
											|| stats[monsterclicked]->type == GREMLIN))
				|| race == GOATMAN
				|| race == INSECTOID
				|| race == GYROBOT )
			{
				canAlly = true;
			}

			//TODO: If enemies (e.g. goblin or an angry human), require the player to be unseen by this creature to gain control of it.

			if ( stats[monsterclicked]->type == SKELETON )
			{
				if ( race == GHOUL )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == VAMPIRE )
			{
				if ( race == VAMPIRE && !(myStats->getAttribute("special_npc") == "bram kindly") )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == INCUBUS || stats[monsterclicked]->type == SUCCUBUS )
			{
				if ( race == INCUBUS || race == SUCCUBUS )
				{
					canAlly = true;
				}
				else if ( race == HUMAN && (myStats->getEffectActiveUnchecked(EFF_DRUNK) || myStats->getEffectActiveUnchecked(EFF_CONFUSED))
					&& stats[monsterclicked]->type != INCUBUS )
				{
					canAlly = true;
					if ( stats[monsterclicked]->type == SUCCUBUS )
					{
						steamAchievementClient(monsterclicked, "BARONY_ACH_TEMPTRESS");
					}
					if ( myStats->getEffectActiveUnchecked(EFF_CONFUSED) )
					{
						my->setEffect(EFF_CONFUSED, false, 0, true);
					}
				}
			}
			else if ( stats[monsterclicked]->type == GOATMAN )
			{
				if ( race == GOATMAN )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == GOBLIN )
			{
				if ( race == GOBLIN )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == AUTOMATON )
			{
				if ( race == AUTOMATON || race == HUMAN )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == RAT )
			{
				if ( race == RAT )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == SPIDER )
			{
				if ( race == SPIDER	|| race == SCARAB || race == SCORPION )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == INSECTOID )
			{
				if ( race == INSECTOID || race == SCARAB || race == SCORPION )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == TROLL )
			{
				if ( race == TROLL )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == DRYAD )
			{
				if ( race == DRYAD )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == MYCONID )
			{
				if ( race == MYCONID )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == SALAMANDER )
			{
				if ( race == SALAMANDER )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == GREMLIN )
			{
				if ( race == GREMLIN )
				{
					canAlly = true;
				}
			}
			else if ( stats[monsterclicked]->type == CREATURE_IMP )
			{
				if ( race == CREATURE_IMP && !(!strncmp(map.name, "Boss", 4) || !strncmp(map.name, "Hell Boss", 9)) )
				{
					canAlly = true; // non-boss imps
				}
			}
			if ( myStats->monsterIsRecruitable()
				|| (myStats->getEffectActiveUnchecked(EFF_PENANCE) >= 1
					&& myStats->getEffectActiveUnchecked(EFF_PENANCE) < 1 + MAXPLAYERS) )
			{
				canAlly = true;
			}
#ifdef SAM_FRAMEWORK_ENABLED
			if ( !my->isBossMonster() && my->monsterAllySummonRank == 0
				&& !my->monsterIsTinkeringCreation() && !my->isInertMimic()
				&& SAMRaces::canRecruit(stats[monsterclicked]->playerRace, race, stats[monsterclicked]->stat_appearance) )
			{
				canAlly = true;
			}
#endif
			if ( stats[monsterclicked]->mask && stats[monsterclicked]->mask->type == MASK_MOUTH_ROSE
				&& players[monsterclicked]->entity->effectShapeshift == NOTHING )
			{
				if ( race == INCUBUS || race == SUCCUBUS )
				{
					canAlly = true;
					roseEvent = true;
				}
			}
		}
		else
		{
			messagePlayer(monsterclicked, MESSAGE_INTERACTION, Language::get(3482));
		}
	}
	else
	{
		bool tryAlly = my->checkFriend(players[monsterclicked]->entity);
		if ( stats[monsterclicked]->type == SUCCUBUS )
		{
			if ( race == HUMAN && (myStats->getEffectActiveUnchecked(EFF_DRUNK) || myStats->getEffectActiveUnchecked(EFF_CONFUSED)) )
			{
				tryAlly = true;
			}
		}
		if ( stats[monsterclicked]->mask && stats[monsterclicked]->mask->type == MASK_MOUTH_ROSE
			&& players[monsterclicked]->entity->effectShapeshift == NOTHING )
		{
			if ( race == INCUBUS || race == SUCCUBUS )
			{
				tryAlly = true;
			}
		}
		else if ( strcmp(myStats->name, "") && !monsterNameIsGeneric(*myStats)
			&& ((stats[monsterclicked]->getModifiedProficiency(PRO_LEADERSHIP) + stats[monsterclicked]->CHR) < 60) )
		{
			if ( race != HUMAN )
			{
				tryAlly = false;
				messagePlayer(monsterclicked, MESSAGE_INTERACTION, Language::get(3481), myStats->name);
			}
		}
#ifdef SAM_FRAMEWORK_ENABLED
		if ( !my->isBossMonster() && my->monsterAllySummonRank == 0
			&& !my->monsterIsTinkeringCreation() && !my->isInertMimic()
			&& SAMRaces::canRecruit(stats[monsterclicked]->playerRace, race, stats[monsterclicked]->stat_appearance) )
		{
			tryAlly = true;
		}
#endif
		if ( tryAlly )
		{
			if ( myStats->leader_uid == 0 )
			{
				int allowedFollowers = std::min(8, std::max(4, 2 * (stats[monsterclicked]->getModifiedProficiency(PRO_LEADERSHIP) / 20)));
				int numFollowers = 0;
				for ( node_t* node = stats[monsterclicked]->FOLLOWERS.first; node; node = node->next )
				{
					Entity* follower = nullptr;
					if ( (Uint32*)node->element )
					{
						follower = uidToEntity(*((Uint32*)node->element));
					}
					if ( follower )
					{
						Stat* followerStats = follower->getStats();
						if ( followerStats )
						{
							if ( !(followerStats->type == SENTRYBOT || followerStats->type == GYROBOT
								|| followerStats->type == SPELLBOT || followerStats->type == DUMMYBOT) )
							{
								++numFollowers;
							}
						}
					}
				}
				if ( allowedFollowers > numFollowers )
				{
					if ( race == AUTOMATON && !(stats[monsterclicked]->type == DRYAD
						|| stats[monsterclicked]->type == MYCONID
						|| stats[monsterclicked]->type == GREMLIN) )
					{
						canAlly = true;
					}
					if ( race == GYROBOT )
					{
						canAlly = true;
					}
					if ( stats[monsterclicked]->type == HUMAN )
					{
						canAlly = true;
					}
					else if ( stats[monsterclicked]->type == SKELETON )
					{
						if ( race == GHOUL )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == VAMPIRE )
					{
						if ( race == VAMPIRE && !(myStats->getAttribute("special_npc") == "bram kindly") )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == SUCCUBUS || stats[monsterclicked]->type == INCUBUS )
					{
						if ( race == INCUBUS || race == SUCCUBUS )
						{
							canAlly = true;
						}
						else if ( race == HUMAN && (myStats->getEffectActiveUnchecked(EFF_DRUNK) || myStats->getEffectActiveUnchecked(EFF_CONFUSED))
							&& stats[monsterclicked]->type != INCUBUS )
						{
							canAlly = true;
							if ( stats[monsterclicked]->type == SUCCUBUS )
							{
								steamAchievementClient(monsterclicked, "BARONY_ACH_TEMPTRESS");
							}
							if ( myStats->getEffectActiveUnchecked(EFF_CONFUSED) )
							{
								my->setEffect(EFF_CONFUSED, false, 0, true);
							}
						}
					}
					else if ( stats[monsterclicked]->type == GOATMAN )
					{
						if ( race == GOATMAN )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == GOBLIN )
					{
						if ( race == GOBLIN )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == RAT )
					{
						if ( race == RAT )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == AUTOMATON )
					{
						if ( race == AUTOMATON || race == HUMAN )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == SPIDER )
					{
						if ( race == SPIDER	|| race == SCARAB || race == SCORPION )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == INSECTOID )
					{
						if ( race == INSECTOID || race == SCARAB || race == SCORPION )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == TROLL )
					{
						if ( race == TROLL )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == DRYAD )
					{
						if ( race == DRYAD )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == MYCONID )
					{
						if ( race == MYCONID )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == SALAMANDER )
					{
						if ( race == SALAMANDER )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == GREMLIN )
					{
						if ( race == GREMLIN )
						{
							canAlly = true;
						}
					}
					else if ( stats[monsterclicked]->type == CREATURE_IMP )
					{
						if ( race == CREATURE_IMP && !(!strncmp(map.name, "Boss", 4) || !strncmp(map.name, "Hell Boss", 9)) )
						{
							canAlly = true; // non-boss imps
						}
					}
					if ( myStats->monsterIsRecruitable() )
					{
						canAlly = true;
					}
					if ( myStats->monsterIsRecruitable()
						|| (myStats->getEffectActiveUnchecked(EFF_PENANCE) >= 1
							&& myStats->getEffectActiveUnchecked(EFF_PENANCE) < 1 + MAXPLAYERS) )
					{
						canAlly = true;
					}
					if ( stats[monsterclicked]->mask && stats[monsterclicked]->mask->type == MASK_MOUTH_ROSE
						&& players[monsterclicked]->entity->effectShapeshift == NOTHING )
					{
						if ( race == INCUBUS || race == SUCCUBUS )
						{
							canAlly = true;
							roseEvent = true;
						}
					}
				}
				else
				{
					if ( numFollowers >= 8 )
					{
						//messagePlayer(monsterclicked, MESSAGE_INTERACTION, Language::get(3482));
						players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
							Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(3482));
					}
					else
					{
						//messagePlayer(monsterclicked, MESSAGE_INTERACTION, Language::get(3480));
						players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
							Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(3480));
					}
				}
			}
		}
	}

	if ( !canAlly )
	{
		//This one does not want to join your ever-enlarging cult.
		if ( statGetINT(myStats, my) > -2 && race == HUMAN )
		{
			//Human tells off the player.
			//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(530 + local_rng.rand() % 4), namesays);
			players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
				Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(530 + local_rng.rand() % 4));

			// move aside
			monsterMoveAside(my, players[monsterclicked]->entity);
		}
		else
		{
			//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(534), namesays);
			players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
				Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(getMonsterInteractGreeting(*myStats)), stats[monsterclicked]->name);
		}

		return false;
	}

	if ( checkReturnValueOnly )
	{
		return true;
	}

	node_t* newNode = list_AddNodeLast(&stats[monsterclicked]->FOLLOWERS);
	newNode->deconstructor = &defaultDeconstructor;
	newNode->size = sizeof(Uint32);
	Uint32* myuid = (Uint32*) (malloc(sizeof(Uint32)));
	newNode->element = myuid;
	*myuid = my->getUID();
    
    if (monsterclicked >= 0 && monsterclicked < MAXPLAYERS && ((myStats->type == HUMAN || myStats->type == SLIME) || myStats->name[0]))
    {
        // give us a random name (if necessary)
		if ( myStats->type == HUMAN 
			&& !myStats->name[0] 
			&& !monsterNameIsGeneric(*myStats)) {
			auto& names = myStats->sex == FEMALE ?
				randomNPCNamesFemale : randomNPCNamesMale;
			const int choice = local_rng.uniform(0, (int)names.size() - 1);
			auto name = names[choice].c_str();
			size_t len = names[choice].size();
			stringCopy(myStats->name, name, sizeof(Stat::name), len);
		}
		else if ( myStats->type == SLIME
			&& !myStats->name[0] )
		{
			std::string name = getMonsterLocalizedName(SLIME);
			stringCopy(myStats->name, name.c_str(), sizeof(Stat::name), name.size());
		}
        
        // ... and a nametag
		if (!monsterNameIsGeneric(*myStats) || myStats->type == SLIME) {
			if (monsterclicked == clientnum || splitscreen) {
				Entity* nametag = newEntityWithSpatialContext(-1, 1, map.entities, nullptr, my);
				nametag->x = my->x;
				nametag->y = my->y;
				nametag->z = my->z - 6;
				nametag->sizex = 1;
				nametag->sizey = 1;
				nametag->flags[NOUPDATE] = true;
				nametag->flags[PASSABLE] = true;
				nametag->flags[SPRITE] = true;
				nametag->flags[UNCLICKABLE] = true;
				nametag->flags[BRIGHT] = true;
				nametag->behavior = &actSpriteNametag;
				nametag->parent = my->getUID();
				nametag->scalex = 0.2;
				nametag->scaley = 0.2;
				nametag->scalez = 0.2;
				nametag->skill[0] = monsterclicked;
				nametag->skill[1] = playerColor(monsterclicked, colorblind_lobby, true);
			}
		}
    }
    
	if ( statGetINT(myStats, my) > -2 && race == HUMAN )
	{
		//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(525 + local_rng.rand() % 4), namesays, stats[monsterclicked]->name);
		players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
			Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(525 + local_rng.rand() % 4), stats[monsterclicked]->name);
	}
	else
	{
		//This one can't speak, so generic "The %s decides to follow you!" message.
		messagePlayerMonsterEvent(monsterclicked, 0xFFFFFFFF, *myStats, Language::get(529), Language::get(3128), MSG_COMBAT);
	}
	spawnMagicEffectParticles(my->x, my->y, my->z, 685);
	monsterMoveAside(my, players[monsterclicked]->entity);
	players[monsterclicked]->entity->increaseSkill(PRO_LEADERSHIP);
	my->monsterState = MONSTER_STATE_WAIT; // be ready to follow
	myStats->leader_uid = players[monsterclicked]->entity->getUID();
	my->monsterAllyIndex = monsterclicked;
	if ( myStats->monsterForceAllegiance == Stat::MONSTER_FORCE_PLAYER_ENEMY )
	{
		myStats->monsterForceAllegiance = Stat::MONSTER_FORCE_ALLEGIANCE_NONE;
	}
	if ( multiplayer == SERVER )
	{
		serverUpdateEntitySkill(my, 42); // update monsterAllyIndex for clients.
	}
	if ( monsterclicked > 0 && multiplayer == SERVER )
	{
		//Tell the client he suckered somebody into his cult.
		strcpy((char*) (net_packet->data), "LEAD");
		SDLNet_Write32((Uint32 )my->getUID(), &net_packet->data[4]);
		std::string name = myStats->name;
		if ( name != "" && name == MonsterData_t::getSpecialNPCName(*myStats) )
		{
			name = myStats->getAttribute("special_npc");
			name.insert(0, "$");
		}
        SDLNet_Write32(myStats->type, &net_packet->data[8]);
		strcpy((char*)(&net_packet->data[12]), name.c_str());
		net_packet->data[12 + strlen(name.c_str())] = 0;
		net_packet->address.host = net_clients[monsterclicked - 1].host;
		net_packet->address.port = net_clients[monsterclicked - 1].port;
		net_packet->len = 12 + (int)strlen(name.c_str()) + 1;
		sendPacketSafe(net_sock, -1, net_packet, monsterclicked - 1);

		serverUpdateAllyStat(monsterclicked, my->getUID(), myStats->LVL, myStats->HP, myStats->MAXHP, myStats->type);
	}

	// update flags for colors.
	my->flags[USERFLAG2] = true;
	serverUpdateEntityFlag(my, USERFLAG2);
	if ( monsterChangesColorWhenAlly(myStats) )
	{
		int bodypart = 0;
		for ( node_t* node = my->children.first; node != nullptr; node = node->next )
		{
			if ( bodypart >= LIMB_HUMANOID_TORSO )
			{
				Entity* tmp = (Entity*)node->element;
				if ( tmp )
				{
					tmp->flags[USERFLAG2] = true;
					//serverUpdateEntityFlag(tmp, USERFLAG2);
				}
			}
			++bodypart;
		}
	}

	for ( node_t* node = stats[monsterclicked]->FOLLOWERS.first; node != nullptr; node = node->next )
	{
		Uint32* c = (Uint32*)node->element;
		Entity* entity = nullptr;
		if ( c )
		{
			entity = uidToEntity(*c);
		}
		if ( entity && entity->monsterTarget == *myuid )
		{
			entity->monsterReleaseAttackTarget(); // followers stop punching the new target.
		}
	}

	if ( !FollowerMenu[monsterclicked].recentEntity && players[monsterclicked]->isLocalPlayer() )
	{
		FollowerMenu[monsterclicked].recentEntity = my;
	}

	Compendium_t::Events_t::eventUpdateMonster(monsterclicked, Compendium_t::CPDM_RECRUITED, my, 1);
	if ( myStats->type == HUMAN && myStats->getAttribute("special_npc") == "merlin" )
	{
		Compendium_t::Events_t::eventUpdateWorld(monsterclicked, Compendium_t::CPDM_MERLINS, "magicians guild", 1);
	}
	Compendium_t::Events_t::eventUpdateCodex(monsterclicked, Compendium_t::CPDM_RACE_RECRUITS, "races", 1);
	if ( (stats[monsterclicked]->type != HUMAN && stats[monsterclicked]->type != AUTOMATON) && myStats->type == HUMAN )
	{
		steamAchievementClient(monsterclicked, "BARONY_ACH_PITY_FRIEND");
	}
	if ( stats[monsterclicked]->type == VAMPIRE && myStats->type == VAMPIRE )
	{
		if ( !strncmp(myStats->name, "young vampire", strlen("young vampire")) )
		{
			steamAchievementClient(monsterclicked, "BARONY_ACH_YOUNG_BLOOD");
		}
	}
	if ( stats[monsterclicked]->sex != myStats->sex )
	{
		if ( stats[monsterclicked]->mask
			&& (stats[monsterclicked]->mask->type == MASK_SPOOKY
				|| stats[monsterclicked]->mask->type == MASK_GOLDEN
				|| stats[monsterclicked]->mask->type == MASK_ARTIFACT_VISOR
				|| stats[monsterclicked]->mask->type == MASK_STEEL_VISOR
				|| stats[monsterclicked]->mask->type == MASK_CRYSTAL_VISOR
				|| stats[monsterclicked]->mask->type == MASK_PLAGUE
				))
		{
			steamAchievementClient(monsterclicked, "BARONY_ACH_SSSMOKIN");
		}
	}
	if ( myStats->type == HUMAN && stats[monsterclicked]->type == HUMAN && stats[monsterclicked]->stat_appearance == 0
		&& stats[monsterclicked]->playerRace == RACE_AUTOMATON )
	{
		achievementObserver.updatePlayerAchievement(monsterclicked, AchievementObserver::Achievement::BARONY_ACH_REAL_BOY,
			AchievementObserver::AchievementEvent::REAL_BOY_HUMAN_RECRUIT);
	}
	if ( stats[monsterclicked]->type == TROLL && myStats->type == TROLL )
	{
		serverUpdatePlayerGameplayStats(monsterclicked, STATISTICS_FORUM_TROLL, AchievementObserver::FORUM_TROLL_RECRUIT_TROLL);
	}
	if ( stats[monsterclicked]->stat_appearance == 0
		&& (stats[monsterclicked]->playerRace == RACE_INCUBUS || stats[monsterclicked]->playerRace == RACE_SUCCUBUS) )
	{
		if ( myStats->type == HUMAN )
		{
			if ( stats[monsterclicked]->type == INCUBUS || stats[monsterclicked]->type == SUCCUBUS )
			{
				serverUpdatePlayerGameplayStats(monsterclicked, STATISTICS_PIMPING_AINT_EASY, 1);
			}
		}
		else if ( myStats->type == INCUBUS || myStats->type == SUCCUBUS )
		{
			serverUpdatePlayerGameplayStats(monsterclicked, STATISTICS_PIMPING_AINT_EASY, 1);
		}
	}
	if ( stats[monsterclicked]->stat_appearance == 0
		&& (stats[monsterclicked]->playerRace == RACE_GOBLIN) )
	{
		if ( myStats->type == GOBLIN )
		{
			serverUpdatePlayerGameplayStats(monsterclicked, STATISTICS_TRIBE_SUBSCRIBE, 1);
		}
	}
	if ( client_classes[monsterclicked] == CLASS_SHAMAN )
	{
		if ( players[monsterclicked]->entity->effectPolymorph != 0 || players[monsterclicked]->entity->effectShapeshift != 0 )
		{
			achievementObserver.playerAchievements[monsterclicked].socialButterfly++;
		}
	}

	if ( roseEvent && stats[monsterclicked]->mask )
	{
		Item* armor = stats[monsterclicked]->mask;
		if ( !myStats->mask )
		{
			if ( myStats->mask = newItem(armor->type, armor->status,
				armor->beatitude, armor->count, armor->appearance,
				armor->identified, nullptr) )
			{
				myStats->mask->ownerUid = players[monsterclicked]->entity->getUID();
			}
		}
		else
		{
			if ( Item* stolenArmor = newItem(armor->type, armor->status,
				armor->beatitude, armor->count, armor->appearance,
				armor->identified, &myStats->inventory) )
			{
				stolenArmor->ownerUid = players[monsterclicked]->entity->getUID();
			}
		}

		if ( monsterclicked > 0 && multiplayer == SERVER && !players[monsterclicked]->isLocalPlayer() )
		{
			strcpy((char*)net_packet->data, "STLA");
			net_packet->data[4] = 9;
			SDLNet_Write32(static_cast<Uint32>(armor->type), &net_packet->data[5]);
			SDLNet_Write32(static_cast<Uint32>(armor->status), &net_packet->data[9]);
			SDLNet_Write32(static_cast<Uint32>(armor->beatitude), &net_packet->data[13]);
			SDLNet_Write32(static_cast<Uint32>(armor->count), &net_packet->data[17]);
			SDLNet_Write32(static_cast<Uint32>(armor->appearance), &net_packet->data[21]);
			net_packet->data[25] = armor->identified;
			net_packet->address.host = net_clients[monsterclicked - 1].host;
			net_packet->address.port = net_clients[monsterclicked - 1].port;
			net_packet->len = 26;
			sendPacketSafe(net_sock, -1, net_packet, monsterclicked - 1);
		}

		messagePlayer(monsterclicked, MESSAGE_COMBAT, Language::get(6087), 
			getMonsterLocalizedName(myStats->type).c_str(), armor->getName());

		stats[monsterclicked]->mask = nullptr;
		if ( armor->node )
		{
			list_RemoveNode(armor->node);
		}
		else
		{
			free(armor);
		}

		if ( players[monsterclicked] )
		{
			steamAchievementEntity(players[monsterclicked]->entity, "BARONY_ACH_MON_PETIT");
		}
	}

	return true;
}

void printFollowerTableForSkillsheet(int monsterclicked, Entity* my, Stat* myStats)
{
	if ( !players[monsterclicked]->entity ) { return; }
	if ( !my || !myStats ) { return; }

	std::string outputList = "{";
	int originalLeadershipSkill = stats[monsterclicked]->getModifiedProficiency(PRO_LEADERSHIP);
	Sint32 originalCHR = stats[monsterclicked]->CHR;
	stats[monsterclicked]->CHR = 10;

	outputList += "\"version\": 1";

	std::unordered_map<Monster, std::vector<int>> allyListBase;
	for ( int iterations = 0; iterations < 2; ++iterations )
	{
		outputList += ",";
		if ( iterations == 0 )
		{
			stats[monsterclicked]->setProficiency(PRO_LEADERSHIP, 50);
			outputList += "\"leadership_allies_base\":";
		}
		else if ( iterations == 1 )
		{
			stats[monsterclicked]->setProficiency(PRO_LEADERSHIP, 100);
			outputList += "\"leadership_allies_legendary\":";
		}

		outputList += "{";

		Monster originalPlayerType = stats[monsterclicked]->type;
		std::unordered_map<Monster, std::vector<int>> allyList;
		std::unordered_set<Monster> skipMonsterTypes = {
			SENTRYBOT,
			GYROBOT,
			SPELLBOT,
			DUMMYBOT,
			SHOPKEEPER,
			DEVIL,
			LICH,
			LICH_FIRE,
			LICH_ICE
		};
		std::unordered_set<Monster> playerRaces;
		for ( int i = 0; i < NUMRACES; ++i )
		{
			playerRaces.insert(players[monsterclicked]->entity->getMonsterFromPlayerRace(i));
		}
		for ( auto& playerRace : playerRaces )
		{
			stats[monsterclicked]->type = playerRace;
			const Monster originalRace = myStats->type;
			for ( int j = 0; j < NUMMONSTERS; ++j )
			{
				myStats->type = (Monster)j;
				if ( skipMonsterTypes.find(myStats->type) != skipMonsterTypes.end() ) { continue; }

				char namesays[64] = "";
				if ( makeFollower(monsterclicked, false, namesays, my, myStats, true) )
				{
					if ( iterations == 1 )
					{
						if ( allyListBase.find(stats[monsterclicked]->type) != allyListBase.end() )
						{
							auto& vec = allyListBase[stats[monsterclicked]->type];
							if ( std::find(vec.begin(), vec.end(), myStats->type) != vec.end() )
							{
								// exists in base list, skip adding this entry
								continue;
							}
						}
					}
					allyList[stats[monsterclicked]->type].push_back(myStats->type);
				}
			}
			myStats->type = originalRace;
		}
		stats[monsterclicked]->type = originalPlayerType;

		bool firstRace = true;
		for ( auto& playerRace : playerRaces )
		{
			if ( !firstRace ) { outputList += ",\n"; }
			firstRace = false;

			outputList += "\"";
			outputList += monstertypename[(int)playerRace];
			outputList += "\": [";
			std::string arrayList = "";
			if ( allyList.find(playerRace) != allyList.end() )
			{
				bool firstAlly = true;
				for ( auto& ally : allyList[playerRace] )
				{
					if ( !firstAlly ) { arrayList += ",\n"; }
					firstAlly = false;
					arrayList += "\"";
					arrayList += monstertypename[(int)ally];
					arrayList += "\"";
				}
			}
			outputList += arrayList;
			outputList += "]";
		}
		outputList += "}";

		if ( iterations == 0 )
		{
			allyListBase = allyList; // store this to compare with legendary leadership values.
		}
	}

	stats[monsterclicked]->setProficiency(PRO_LEADERSHIP, originalLeadershipSkill);
	stats[monsterclicked]->CHR = originalCHR;

	// special exeptions here.
	outputList += ",\"leadership_allies_unique_recruits\":{";
	{
		outputList += "\"";
		outputList += monstertypename[SUCCUBUS];
		outputList += "\":";
		outputList += "[{";
			outputList += "\"";
			outputList += monstertypename[HUMAN];
			outputList += "\":\"";
			outputList += "   (Drunk)";
			outputList += "\"";
			outputList += "}";

			outputList += ",{";
			outputList += "\"";
			outputList += monstertypename[HUMAN];
			outputList += "\":\"";
			outputList += "   (Confused)";
			outputList += "\"";
			outputList += "}";
		outputList += "]";

		outputList += ",";
		outputList += "\"";
		outputList += monstertypename[GOATMAN];
		outputList += "\":";
		outputList += "[{";
			outputList += "\"";
			outputList += monstertypename[HUMAN];
			outputList += "\":\"";
			outputList += "   (Throw Booze\\n   while drunk)";
			outputList += "\"";
			outputList += "}";
		outputList += "]";
	}
	outputList += "}";

	outputList += "}";

	rapidjson::Document d;
	d.Parse(outputList.c_str());

	std::string outputPath = outputdir;
	outputPath.append(PHYSFS_getDirSeparator());
	std::string fileName = "data/skillsheet_leadership_entries.json";
	outputPath.append(fileName.c_str());

	File* fp = FileIO::open(outputPath.c_str(), "wb");
	if ( !fp )
	{
		return;
	}
	rapidjson::StringBuffer os;
	rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(os);
	d.Accept(writer);
	fp->write(os.GetString(), sizeof(char), os.GetSize());

	FileIO::close(fp);
	messagePlayer(0, MESSAGE_MISC, "Exported file: %s", outputPath.c_str());
}

void sentrybotPickSpotNoise(Entity* my, Stat* myStats)
{
	if ( !my || !myStats )
	{
		return;
	}
	bool doSpecialNoise = false;
	switch ( my->getUID() % 3 )
	{
		case 0:
			if ( my->ticks % 60 < 20 )
			{
				doSpecialNoise = true;
			}
			break;
		case 1:
			if ( my->ticks % 60 >= 20 && my->ticks % 60 < 40 )
			{
				doSpecialNoise = true;
			}
			break;
		case 2:
			if ( my->ticks % 60 >= 40 )
			{
				doSpecialNoise = true;
			}
			break;
		default:
			break;
	}
	if ( doSpecialNoise && local_rng.rand() % 3 == 0 )
	{
		MONSTER_SOUND = playSoundEntity(my, 466 + local_rng.rand() % 3, 64);
	}
	else
	{
		MONSTER_SOUND = playSoundEntity(my, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128);
	}
}

void mimicResetIdle(Entity* my);
void batResetIdle(Entity* my);

void monsterAnimate(Entity* my, Stat* myStats, double dist)
{
	switch ( my->getMonsterTypeFromSprite() ) {
	case HUMAN: humanMoveBodyparts(my, myStats, dist); break;
	case RAT: ratAnimate(my, dist); break;
	case GOBLIN: goblinMoveBodyparts(my, myStats, dist); break;
	case SLIME: slimeAnimate(my, myStats, dist); break;
	case TROLL: trollMoveBodyparts(my, myStats, dist); break;
	case SPIDER: spiderMoveBodyparts(my, myStats, dist); break;
	case GHOUL: ghoulMoveBodyparts(my, myStats, dist); break;
	case SKELETON: skeletonMoveBodyparts(my, myStats, dist); break;
	case SCORPION: scorpionAnimate(my, dist); break;
	case CREATURE_IMP: impMoveBodyparts(my, myStats, dist); break;
	case GNOME: gnomeMoveBodyparts(my, myStats, dist); break;
	case DEMON: demonMoveBodyparts(my, myStats, dist); actDemonCeilingBuster(my); break;
	case SUCCUBUS: succubusMoveBodyparts(my, myStats, dist); break;
	case LICH: lichAnimate(my, dist); break;
	case MINOTAUR: minotaurMoveBodyparts(my, myStats, dist); actMinotaurCeilingBuster(my); break;
	case DEVIL: devilMoveBodyparts(my, myStats, dist); break;
	case SHOPKEEPER: shopkeeperMoveBodyparts(my, myStats, dist); break;
	case KOBOLD: koboldMoveBodyparts(my, myStats, dist); break;
	case SCARAB: scarabAnimate(my, myStats, dist); break;
	case CRYSTALGOLEM: crystalgolemMoveBodyparts(my, myStats, dist); break;
	case INCUBUS: incubusMoveBodyparts(my, myStats, dist); break;
	case VAMPIRE: vampireMoveBodyparts(my, myStats, dist); break;
	case SHADOW: shadowMoveBodyparts(my, myStats, dist); break;
	case COCKATRICE: cockatriceMoveBodyparts(my, myStats, dist); break;
	case INSECTOID: insectoidMoveBodyparts(my, myStats, dist); break;
	case GOATMAN: goatmanMoveBodyparts(my, myStats, dist); break;
	case AUTOMATON: automatonMoveBodyparts(my, myStats, dist); break;
	case LICH_ICE: lichIceAnimate(my, myStats, dist); break;
	case LICH_FIRE: lichFireAnimate(my, myStats, dist); break;
	case SENTRYBOT: sentryBotAnimate(my, myStats, dist); break;
	case SPELLBOT: sentryBotAnimate(my, myStats, dist); break;
	case GYROBOT: gyroBotAnimate(my, myStats, dist); break;
	case DUMMYBOT: dummyBotAnimate(my, myStats, dist); break;
	case MIMIC: mimicAnimate(my, myStats, dist); break;
	case BAT_SMALL: batAnimate(my, myStats, dist); break;
	case BUGBEAR: bugbearMoveBodyparts(my, myStats, dist); break;
	case DRYAD: monsterDMoveBodyparts(my, myStats, dist); break;
	case MYCONID: monsterMMoveBodyparts(my, myStats, dist); break;
	case SALAMANDER: monsterSMoveBodyparts(my, myStats, dist); break;
	case GREMLIN: monsterGMoveBodyparts(my, myStats, dist); break;
	case REVENANT_SKULL: revenantSkullAnimate(my, myStats, dist); break;
	case MINIMIMIC: mimicAnimate(my, myStats, dist); break;
	case MONSTER_ADORCISED_WEAPON: revenantSkullAnimate(my, myStats, dist); break;
	case FLAME_ELEMENTAL: revenantSkullAnimate(my, myStats, dist); break;
	case HOLOGRAM: hologramAnimate(my, myStats, dist); break;
	case MOTH_SMALL: mothAnimate(my, myStats, dist); break;
	case EARTH_ELEMENTAL: earthElementalAnimate(my, myStats, dist); break;
	case DUCK_SMALL: duckAnimate(my, myStats, dist); break;
	case MONSTER_UNUSED_6: break;
	case MONSTER_UNUSED_7: break;
	case MONSTER_UNUSED_8: break;
	default:
		break;
	}
}

static Entity* authoredSquadFindLeader(
	Entity* member,
	Stat* memberStats
)
{
	if ( !member
		|| !memberStats
		|| !map.creatures )
	{
		return nullptr;
	}

	const int squadID =
		memberStats->MISC_FLAGS[
			STAT_FLAG_AUTHORED_SQUAD_ID
		];

	if ( squadID <= 0 )
	{
		return nullptr;
	}

	for ( node_t* node = map.creatures->first;
		node;
		node = node->next )
	{
		Entity* candidate =
			static_cast<Entity*>(node->element);

		if ( !candidate
			|| candidate == member
			|| candidate->behavior != &actMonster )
		{
			continue;
		}

		Stat* candidateStats =
			candidate->getStats();

		if ( !candidateStats
			|| candidateStats->HP <= 0
			|| candidateStats->MISC_FLAGS[
				STAT_FLAG_AUTHORED_SQUAD_ID
			] != squadID )
		{
			continue;
		}

		const int candidateRole =
			candidateStats->MISC_FLAGS[
				STAT_FLAG_AUTHORED_SQUAD_OPTIONS
			] & AUTHORED_SQUAD_ROLE_MASK;

		if ( candidateRole
			== AUTHORED_SQUAD_ROLE_LEADER )
		{
			return candidate;
		}
	}

	return nullptr;
}

static void authoredSquadUpdate(
	Entity* member,
	Stat* memberStats
)
{
	if ( multiplayer == CLIENT
		|| !member
		|| !memberStats
		|| memberStats->HP <= 0
		|| !map.creatures )
	{
		return;
	}

	const int squadID =
		memberStats->MISC_FLAGS[
			STAT_FLAG_AUTHORED_SQUAD_ID
		];
	const int options =
		memberStats->MISC_FLAGS[
			STAT_FLAG_AUTHORED_SQUAD_OPTIONS
		];

	if ( squadID <= 0
		|| options <= 0 )
	{
		return;
	}

	Entity* sharedTarget =
		uidToEntity(member->monsterTarget);

	if ( !sharedTarget
		&& (
			options & AUTHORED_SQUAD_ASSIST
			|| options
				& AUTHORED_SQUAD_SHARED_ALERT
		) )
	{
		for ( node_t* node = map.creatures->first;
			node;
			node = node->next )
		{
			Entity* squadmate =
				static_cast<Entity*>(node->element);

			if ( !squadmate
				|| squadmate == member
				|| squadmate->behavior != &actMonster )
			{
				continue;
			}

			Stat* squadmateStats =
				squadmate->getStats();

			if ( !squadmateStats
				|| squadmateStats->HP <= 0
				|| squadmateStats->MISC_FLAGS[
					STAT_FLAG_AUTHORED_SQUAD_ID
				] != squadID )
			{
				continue;
			}

			Entity* squadmateTarget =
				uidToEntity(
					squadmate->monsterTarget
				);

			if ( squadmateTarget && member->checkEnemy(squadmateTarget, memberStats) )
			{
				sharedTarget =
					squadmateTarget;
				break;
			}
		}
	}

	if ( sharedTarget
		&& (
			options
				& AUTHORED_SQUAD_SHARED_ALERT
			|| options
				& AUTHORED_SQUAD_WAKE_TOGETHER
			|| options
				& AUTHORED_SQUAD_ASSIST
		) )
	{
		const Uint32 sharedTargetUid =
			sharedTarget->getUID();

		for ( node_t* node = map.creatures->first;
			node;
			node = node->next )
		{
			Entity* squadmate =
				static_cast<Entity*>(node->element);

			if ( !squadmate
				|| squadmate == member
				|| squadmate->behavior != &actMonster )
			{
				continue;
			}

			Stat* squadmateStats =
				squadmate->getStats();

			if ( !squadmateStats
				|| squadmateStats->HP <= 0
				|| squadmateStats->MISC_FLAGS[
					STAT_FLAG_AUTHORED_SQUAD_ID
				] != squadID )
			{
				continue;
			}

			const int squadmateOptions =
				squadmateStats->MISC_FLAGS[
					STAT_FLAG_AUTHORED_SQUAD_OPTIONS
				];

			if ( !(squadmateOptions
					& AUTHORED_SQUAD_ASSIST)
				&& !(squadmateOptions
					& AUTHORED_SQUAD_SHARED_ALERT)
				&& !(squadmateOptions
					& AUTHORED_SQUAD_WAKE_TOGETHER) )
			{
				continue;
			}

			if ( squadmate->monsterTarget
				!= sharedTargetUid )
			{
				squadmate->monsterAcquireAttackTarget(
					*sharedTarget,
					MONSTER_STATE_PATH
				);
			}
		}
	}

	const int role =
		options & AUTHORED_SQUAD_ROLE_MASK;

	if ( role == AUTHORED_SQUAD_ROLE_MEMBER
		&& options
			& AUTHORED_SQUAD_FOLLOW_LEADER
		&& member->monsterTarget == 0
		&& member->monsterState
			!= MONSTER_STATE_ATTACK )
	{
		Entity* leader =
			authoredSquadFindLeader(
				member,
				memberStats
			);

		if ( leader )
		{
			const real_t distanceSquared =
				entityDistSquared(member, leader);

			if ( distanceSquared > 48.0 * 48.0 )
			{
				member->monsterTargetX =
					leader->x;
				member->monsterTargetY =
					leader->y;
				member->monsterState =
					MONSTER_STATE_PATH;
			}
			else if ( distanceSquared < 28.0 * 28.0
				&& member->monsterState
					== MONSTER_STATE_PATH )
			{
				member->monsterState =
					MONSTER_STATE_WAIT;
			}
		}
	}
}

void actMonster(Entity* my)
{
	if (!my)
	{
		return;
	}
	if (my->playableZStairTraversalActive)
	{
		my->vel_x = 0.0;
		my->vel_y = 0.0;
		my->vel_z = 0.0;
		return;
	}

	if (movie || MainMenu::isCutsceneActive())
	{
	    return;
	}

	int x, y;
	double dist, dist2;
	list_t* path;
	node_t* node, *node2;
	double dir;
	double tangent;
	Stat* myStats;
	Entity* entity;
	Stat* hitstats = NULL;
	bool hasrangedweapon = false;
	bool myReflex;
	Sint32 previousMonsterState = my->monsterState;
	static thread_local std::vector<list_t*> nearbyTileLists;
	static thread_local std::vector<std::pair<int, int>> possibleCoordinates;
	static thread_local std::vector<int> alivePlayers;
	const Uint32 myUid = my->getUID();

	const bool isBurning = my->flags[BURNING];
	const int lightX = my->x / 16;
	const int lightY = my->y / 16;
	const PlayableFloorId playableFloor = activeRuntimePlayableFloor();
	const Sint32 lightLayer = activeRuntimeStructuralMapLayer();
	if ( my->light != nullptr
		&& ( !isBurning
			|| my->light->sourceTag != LIGHT_SOURCE_NPC_BURNING
			|| my->light->x != lightX
			|| my->light->y != lightY
			|| my->light->playableFloor != playableFloor
			|| my->light->layer != lightLayer ) )
	{
		my->removeLightField();
	}
	if ( isBurning && my->light == nullptr )
	{
		my->light = addLight(lightX, lightY, "npc_burning");
	}

	// this is mostly a SERVER function.
	// however, there is a small part for clients:
	if ( multiplayer == CLIENT )
	{
		if ( !MONSTER_INIT && my->getMonsterTypeFromSprite() != NOTHING 
			&& (checkSpriteType(my->sprite) != 1 || my->skill[2] == -4) ) 
			// if checkSpriteType == 1, skill[2] -4 means server has sent model details so no longer editor sprite (blue slime 189 conflicts editor bugbear 189 fix)
		{
			MONSTER_INIT = 1;

			my->createWorldUITooltip();

			// make two empty nodes
			node = list_AddNodeLast(&my->children);
			node->element = nullptr;
			node->deconstructor = &emptyDeconstructor;
			node->size = 0;
			node = list_AddNodeLast(&my->children);
			node->element = nullptr;
			node->deconstructor = &emptyDeconstructor;
			node->size = 0;

			switch (my->getMonsterTypeFromSprite()) {
			case HUMAN: initHuman(my, nullptr); break;
			case RAT: initRat(my, nullptr); break;
			case GOBLIN: initGoblin(my, nullptr); break;
			case SLIME: initSlime(my, nullptr); break;
			case SCORPION: initScorpion(my, nullptr); break;
			case SUCCUBUS: initSuccubus(my, nullptr); break;
			case TROLL: initTroll(my, nullptr); break;
			case SHOPKEEPER: initShopkeeper(my, nullptr); break;
			case SKELETON: initSkeleton(my, nullptr); break;
			case MINOTAUR: initMinotaur(my, nullptr); break;
			case GHOUL: initGhoul(my, nullptr); break;
			case DEMON: initDemon(my, nullptr); break;
			case SPIDER: initSpider(my, nullptr); break;
			case LICH: initLich(my, nullptr); break;
			case CREATURE_IMP: initImp(my, nullptr); break;
			case GNOME: initGnome(my, nullptr); break;
			case DEVIL: initDevil(my, nullptr); break;
			case CRYSTALGOLEM: initCrystalgolem(my, nullptr); break;
			case COCKATRICE: initCockatrice(my, nullptr); break;
			case AUTOMATON: initAutomaton(my, NULL); break;
			case SCARAB: initScarab(my, nullptr); break;
			case KOBOLD: initKobold(my, nullptr); break;
			case SHADOW: initShadow(my, nullptr); break;
			case VAMPIRE: initVampire(my, nullptr); break;
			case INCUBUS: initIncubus(my, nullptr); break;
			case INSECTOID: initInsectoid(my, nullptr); break;
			case GOATMAN: initGoatman(my, nullptr); break;
			case LICH_FIRE: initLichFire(my, nullptr); break;
			case LICH_ICE: initLichIce(my, nullptr); break;
			case SENTRYBOT: initSentryBot(my, nullptr); break;
			case SPELLBOT: initSentryBot(my, nullptr); break;
			case GYROBOT: initGyroBot(my, nullptr); break;
			case DUMMYBOT: initDummyBot(my, nullptr); break;
			case MIMIC: initMimic(my, nullptr); break;
			case BAT_SMALL: initBat(my, nullptr); break;
			case BUGBEAR: initBugbear(my, nullptr); break;
			case DRYAD: initMonsterD(my, nullptr); break;
			case MYCONID: initMonsterM(my, nullptr); break;
			case SALAMANDER: initMonsterS(my, nullptr); break;
			case GREMLIN: initMonsterG(my, nullptr); break;
			case REVENANT_SKULL: initRevenantSkull(my, nullptr); break;
			case MINIMIMIC: initMiniMimic(my, nullptr); break;
			case MONSTER_ADORCISED_WEAPON: initAdorcisedWeapon(my, nullptr); break;
			case FLAME_ELEMENTAL: initFlameElemental(my, nullptr); break;
			case HOLOGRAM: initHologram(my, nullptr); break;
			case MOTH_SMALL: initMoth(my, nullptr); break;
			case EARTH_ELEMENTAL: initEarthElemental(my, nullptr); break;
			case DUCK_SMALL: initDuck(my, nullptr); break;
			case MONSTER_UNUSED_6: break;
			case MONSTER_UNUSED_7: break;
			case MONSTER_UNUSED_8: break;
			default: printlog("Unknown monster, can't init!"); break;
			}
			for ( Entity* bodypart : my->bodyparts )
			{
				if ( bodypart )
				{
					bodypart->inheritSpatialContextFrom(my);
				}
			}
		}
		else if (MONSTER_INIT)
		{
		    const auto dist = sqrt(MONSTER_VELX * MONSTER_VELX + MONSTER_VELY * MONSTER_VELY);
			monsterAnimate(my, nullptr, dist);

			if ( !intro )
			{
				my->handleEffectsClient();
			}
		}

		// request entity update (check if I've been deleted)
		if ( my->ticks % TICKS_PER_SECOND == myUid % TICKS_PER_SECOND )
		{
			strcpy((char*)net_packet->data, "ENTE");
			net_packet->data[4] = clientnum;
			SDLNet_Write32(myUid, &net_packet->data[5]);
			net_packet->address.host = net_server.host;
			net_packet->address.port = net_server.port;
			net_packet->len = 9;
			sendPacketSafe(net_sock, -1, net_packet, 0);
		}
		return;
	}

	if ( (my->monsterExtraReflexTick > 0 && ticks % (TICKS_PER_SECOND) == (Uint32)my->monsterExtraReflexTick) )
	{
		my->monsterExtraReflexTick = 0;
		myReflex = true;
	}
	else if ( ticks % (TICKS_PER_SECOND) == myUid % (TICKS_PER_SECOND / 2) )
	{
		my->monsterExtraReflexTick = 0;
		myReflex = true;
	}
	else
	{
		myReflex = false;
	}

	// init
	if ( MONSTER_INIT < 2 )   // 0 means no initialization, 1 means stats are initialized
	{
		my->skill[2] = -4; // tells clients to set this entity behavior to actMonster
		myStats = my->getStats();
		if (myStats)
		{

#ifdef SAM_FRAMEWORK_ENABLED
			SAMLoot::ContextScope lootContext(SAMLoot::Monster, my->getUID(), -1, -1, myStats->type);
#endif
			myStats->monster_sound = NULL;
			switch ( myStats->type )
			{
				case HUMAN: initHuman(my, myStats); break;
				case RAT: initRat(my, myStats); break;
				case GOBLIN: initGoblin(my, myStats); break;
				case SLIME: initSlime(my, myStats); break;
				case SCORPION: initScorpion(my, myStats); break;
				case SUCCUBUS: initSuccubus(my, myStats); break;
				case TROLL: initTroll(my, myStats); break;
				case SHOPKEEPER: initShopkeeper(my, myStats); break;
				case SKELETON: initSkeleton(my, myStats); break;
				case MINOTAUR: initMinotaur(my, myStats); break;
				case GHOUL: initGhoul(my, myStats); break;
				case DEMON: initDemon(my, myStats); break;
				case SPIDER: initSpider(my, myStats); break;
				case LICH: initLich(my, myStats); break;
				case CREATURE_IMP: initImp(my, myStats); break;
				case GNOME: initGnome(my, myStats); break;
				case DEVIL:
					devilstate = 0;
					devilacted = 0;
					devilroar = 0;
					devilsummonedtimes = 0;
					initDevil(my, myStats);
					break;
				case KOBOLD: initKobold (my, myStats); break;
				case SCARAB: initScarab (my, myStats); break;
				case CRYSTALGOLEM: initCrystalgolem (my, myStats); break;
				case INCUBUS: initIncubus (my, myStats); break;
				case VAMPIRE: initVampire (my, myStats); break;
				case SHADOW: initShadow (my, myStats); break;
				case COCKATRICE: initCockatrice (my, myStats); break;
				case INSECTOID: initInsectoid (my, myStats); break;
				case GOATMAN: initGoatman (my, myStats); break;
				case AUTOMATON: initAutomaton (my, myStats); break;
				case LICH_ICE: initLichIce (my, myStats); break;
				case LICH_FIRE: initLichFire (my, myStats); break;
				case SENTRYBOT: my->sprite = 872; initSentryBot(my, myStats); break;
				case SPELLBOT: my->sprite = 885; initSentryBot(my, myStats); break;
				case GYROBOT: initGyroBot(my, myStats); break;
				case DUMMYBOT: initDummyBot(my, myStats); break;
				case MIMIC: initMimic(my, myStats); break;
				case BAT_SMALL: initBat(my, myStats); break;
				case BUGBEAR: initBugbear(my, myStats); break;
				case DRYAD: initMonsterD(my, myStats); break;
				case MYCONID: initMonsterM(my, myStats); break;
				case SALAMANDER: initMonsterS(my, myStats); break;
				case GREMLIN: initMonsterG(my, myStats); break;
				case REVENANT_SKULL: initRevenantSkull(my, myStats); break;
				case MONSTER_ADORCISED_WEAPON: initAdorcisedWeapon(my, myStats); break;
				case FLAME_ELEMENTAL: initFlameElemental(my, myStats); break;
				case HOLOGRAM: initHologram(my, myStats); break;
				case MOTH_SMALL: initMoth(my, myStats); break;
				case EARTH_ELEMENTAL: initEarthElemental(my, myStats); break;
				case DUCK_SMALL: initDuck(my, myStats); break;
				case MONSTER_UNUSED_6: break;
				case MONSTER_UNUSED_7: break;
				case MONSTER_UNUSED_8: break;
				case MINIMIMIC: initMiniMimic(my, myStats); break;
				default: break; //This should never be reached.
			}
			        /*
					* Shop stock is generated inside initShopkeeper(), so persistent
					* inventory must replace it only after that initialization has
					* completed.
					* Species initialization has now completed.
					*
					* Shop inventory must be restored after initShopkeeper() generated
					* its ordinary stock. Living HP/MP/position must also be restored here
					* so species initialization cannot overwrite it.
					*/
					if ( myStats->type == SHOPKEEPER )
					{
						applyPersistentShopkeeperInventory(
							my
						);
					}

					const bool restoredPersistentMonster =
						applyPersistentMonsterLivingState(
							my
						);
					if ( !restoredPersistentMonster )
					{
						automatiaApplyInfiniteDungeonMonsterScaling(my);
					}
#ifdef SAM_FRAMEWORK_ENABLED
			SAMLoot::afterMonsterInit(my, myStats);
#endif
		}

		for ( Entity* bodypart : my->bodyparts )
		{
			if ( bodypart )
			{
				bodypart->inheritSpatialContextFrom(my);
			}
		}

		MONSTER_INIT = 2;
		if ( myStats->type == MIMIC )
		{
			// no turn, handled earlier
		}
		else if ( myStats->type != LICH && myStats->type != DEVIL )
		{
			my->monsterLookDir = (local_rng.rand() % 360) * PI / 180;
		}
		else
		{
			my->monsterLookDir = PI;
		}
		my->monsterLookTime = local_rng.rand() % 120;
		my->monsterMoveTime = local_rng.rand() % 10;
		if ( my->monsterCanTradeWith(-1) )
		{
			my->createPathBoundariesNPC();
		}
		MONSTER_SOUND = NULL;
		if ( MONSTER_NUMBER == -1 )
		{
			MONSTER_NUMBER = nummonsters;
			nummonsters++;
		}
		/*if( local_rng.rand()%20==0 ) { // 20% chance
			MONSTER_STATE = 2; // start hunting the player immediately
			MONSTER_TARGET = local_rng.rand()%numplayers;
			MONSTER_TARGETX = players[MONSTER_TARGET]->x;
			MONSTER_TARGETY = players[MONSTER_TARGET]->y;
		} else {
			MONSTER_TARGET = -1;
		}*/

		if ( uidToEntity(my->monsterTarget) == nullptr )
		{
			my->monsterTarget = 0;
		}

		my->createWorldUITooltip();

		/*// create an empty first node for traversal purposes //GOING TO ASSUME THIS ALREADY EXISTS WHEN THIS FUNCTION IS CALLED.
		node = list_AddNodeFirst(my->children);
		node->element = NULL;
		node->deconstructor = &emptyDeconstructor;*/

		// assign stats to the monster
		//myStats = (Stat *) malloc(sizeof(Stat)); //GOING TO ASSUME THIS ALREADY EXISTS WHEN THIS FUNCTION IS CALLED.
		//myStats->type = RAT; //GOING TO ASSUME THIS IS ALREADY PROPERLY SET WHEN THE FUNCTION IS CALLED.
		//TODO: Move the rest of this into the monster specific init functions.
		/*node = list_AddNodeLast(my->children); //ASSUMING THIS ALREADY EXISTS WHEN THIS FUNCTION IS CALLED.
		node->element = myStats;
		node->deconstructor = &defaultDeconstructor;*/

		return;
	}

	myStats = my->getStats();
	if ( myStats == NULL )
	{
		printlog("ERROR: monster entity at %p has no stats struct!", my);
		return;
	}
	myStats->defending = false;
	myStats->sneaking = 0;
	const bool isSpiritWeapon = myStats->type == MONSTER_ADORCISED_WEAPON
		&& myStats->hasAttribute("spirit_weapon");
	const bool isImmobileTurret = myStats->type == SENTRYBOT
		|| myStats->type == SPELLBOT || myStats->type == DUMMYBOT;

	if ( ticks % 10
		== myUid % 10 )
	{
		authoredSquadUpdate(
			my,
			myStats
		);
	}

	// levitation
	bool levitating = isLevitating(myStats, my);

	if ( myStats->type == MINOTAUR )
	{
		int c;
		for ( c = 0; c < MAXPLAYERS; c++ )
		{
			assailant[c] = true; // as long as this is active, combat music doesn't turn off
			assailantTimer[c] = COMBAT_MUSIC_COOLDOWN;
		}
	}

	if ( myStats->type == SHADOW && my->monsterTarget != 0 )
	{
		Entity* shadowTarget = uidToEntity(my->monsterTarget);
		for ( int c = 0; c < MAXPLAYERS; ++c )
		{
			if ( players[c] && players[c]->entity && players[c]->entity == shadowTarget )
			{
				assailant[c] = true; //Keeps combat music on as long as a shadow is hunting you down down down!
				assailantTimer[c] = COMBAT_MUSIC_COOLDOWN;
				break;
			}
		}
	}

	if ( my->ticks == 120 + MONSTER_NUMBER )
	{
		serverUpdateBodypartIDs(my);
	}

	// some special herx behavior
	if ( myStats->type == LICH )
	{
		// destroying room lights
		if ( myStats->HP <= myStats->MAXHP / 2 )
		{
			node_t* node, *nextnode;
			bool foundlights = false;
			for ( node = map.entities->first; node != nullptr; node = nextnode )
			{
				nextnode = node->next;
				Entity* tempEntity = (Entity*)node->element;

				if ( tempEntity->behavior == &actTorch || tempEntity->behavior == &actCampfire )
				{
					foundlights = true;
					if ( tempEntity->light )
					{
						list_RemoveNode(tempEntity->light->node);
						tempEntity->light = nullptr;
					}
					list_RemoveNode(tempEntity->mynode);
				}
			}
			if ( foundlights )
			{
#ifdef USE_FMOD
				if ( MONSTER_SOUND )
				{
					MONSTER_SOUND->stop();
				}
#elif defined USE_OPENAL
				if ( MONSTER_SOUND )
				{
					OPENAL_Channel_Stop(MONSTER_SOUND);
				}
#endif
				int c;
				for ( c = 0; c < MAXPLAYERS; c++ )
				{
					MONSTER_SOUND = playSoundPlayer(c, 179, 128);
					playSoundPlayer(c, 166, 128);
					Uint32 color = makeColorRGB(255, 0, 255);
					messagePlayerColor(c, MESSAGE_WORLD, color, Language::get(512));
				}
			}
		}
		// dodging away
		if ( ( ( local_rng.rand() % 4 == 0 && my->monsterState != 6 ) || ( local_rng.rand() % 10 == 0 && my->monsterState == MONSTER_STATE_LICH_SUMMON) ) && myStats->OLDHP != myStats->HP )
		{
			playSoundEntity(my, 180, 128);
			my->monsterState = MONSTER_STATE_LICH_DODGE; // dodge state
			double dir = my->yaw - (PI / 2) + PI * (local_rng.rand() % 2);
			MONSTER_VELX = cos(dir) * 5;
			MONSTER_VELY = sin(dir) * 5;
			my->monsterSpecialTimer = 0;
		}

		// check walls
		if ( my->monsterLichAllyStatus == 0 )
		{
			if ( !strcmp(map.name, "Boss") )
			{
				int x1 = 34;
				int y1 = 14;
				int x2 = 38;
				int y2 = 18;

				for ( int x = x1; x <= x2 && my->monsterLichAllyStatus == 0; ++x )
				{
					for ( int y = y1; y <= y2 && my->monsterLichAllyStatus == 0; ++y )
					{
						if ( x > x1 && x < x2 && y > y1 && y < y2 )
						{
							// inner empty section
							continue;
						}

						if ( !map.tileAt(x, y, OBSTACLELAYER, my->playableFloor) )
						{
							// wall has been broken, fights on
							my->monsterLichAllyStatus = 1;

							//int arena_x1 = 25;
							//int arena_y1 = 5;
							//int arena_x2 = 47;
							//int arena_y2 = 27;
							//for ( node_t* node = map.creatures->first; node != nullptr; node = node->next )
							//{
							//	if ( Entity* entity = (Entity*)node->element )
							//	{
							//		int x = entity->x / 16;
							//		int y = entity->y / 16;
							//		if ( !(x >= arena_x1 && x <= arena_x2 && y >= arena_y1 && y <= arena_y2) )
							//		{
							//			// outside arena, teleport in
							//			if ( !entity->monsterIsTinkeringCreation() )
							//			{
							//				if ( Entity* leader = entity->monsterAllyGetPlayerLeader() )
							//				{
							//					int tele_x = 26 + local_rng.rand() % 3;
							//					int tele_y = 15 + local_rng.rand() % 3;
							//					entity->x = tele_x * 16.0 + 8.0;
							//					entity->y = tele_y * 16.0 + 8.0;
							//				}
							//			}
							//		}
							//	}
							//}
							break;
						}
					}
				}
			}
		}
	}

	if ( ((myStats->type == LICH_FIRE && my->monsterState != MONSTER_STATE_LICHFIRE_DIE)
		|| (myStats->type == LICH_ICE && my->monsterState != MONSTER_STATE_LICHICE_DIE))
		&& myStats->HP > 0 )
	{
		//messagePlayer(0, "state: %d", my->monsterState);
		if ( my->monsterLichBattleState >= LICH_BATTLE_READY )
		{
			for ( int c = 0; c < MAXPLAYERS; c++ )
			{
				assailant[c] = true; // as long as this is active, combat music doesn't turn off
				assailantTimer[c] = COMBAT_MUSIC_COOLDOWN;
			}
		}
		if ( my->monsterSpecialTimer > 0 )
		{
			--my->monsterSpecialTimer;
		}
		else
		{
			my->monsterSpecialTimer = 0;
			if ( my->monsterState == MONSTER_STATE_LICH_CASTSPELLS )
			{
				my->monsterState = MONSTER_STATE_LICH_TELEPORT_ROAMING;
				my->monsterSpecialTimer = 60;
				if ( myStats->type == LICH_FIRE )
				{
					my->lichFireTeleport();
				}
				else
				{
					my->lichIceTeleport();
				}
			}
		}

		if ( my->monsterState != MONSTER_STATE_ATTACK && my->monsterState <= MONSTER_STATE_HUNT )
		{
			my->monsterHitTime = HITRATE * 2;
		}
		//messagePlayer(0, "Ally state: %d", my->monsterLichAllyStatus);
		Entity* lichAlly = nullptr;
		if ( my->ticks > (TICKS_PER_SECOND) 
			&& my->monsterLichAllyStatus == LICH_ALLY_ALIVE 
			&& ticks % (TICKS_PER_SECOND * 2) == 0 )
		{
			if ( myStats->type == LICH_ICE )
			{
				numMonsterTypeAliveOnMap(LICH_FIRE, lichAlly, 1);
				if ( lichAlly == nullptr )
				{
					//messagePlayer(0, "DEAD");
					my->monsterLichAllyStatus = LICH_ALLY_DEAD;
					my->monsterLichAllyUID = 0;
					for ( int c = 0; c < MAXPLAYERS; c++ )
					{
						if ( multiplayer == SINGLE )
						{
							if ( c == clientnum )
							{
								playSoundPlayer(c, 392, 128);
							}
						}
						else
						{
							playSoundPlayer(c, 392, 128);
						}
						messagePlayerColor(c, MESSAGE_WORLD, uint32ColorBaronyBlue, Language::get(2647));
					}
				}
				else if ( lichAlly && my->monsterLichAllyUID == 0 )
				{
					my->monsterLichAllyUID = lichAlly->getUID();
				}
			}
			else
			{
				numMonsterTypeAliveOnMap(LICH_ICE, lichAlly, 1);
				if ( lichAlly == nullptr )
				{
					//messagePlayer(0, "DEAD");
					my->monsterLichAllyStatus = LICH_ALLY_DEAD;
					my->monsterLichAllyUID = 0;
					for ( int c = 0; c < MAXPLAYERS; c++ )
					{
						if ( multiplayer == SINGLE )
						{
							if ( c == clientnum )
							{
								playSoundPlayer(c, 391, 128);
							}
						}
						else
						{
							playSoundPlayer(c, 391, 128);
						}
						messagePlayerColor(c, MESSAGE_WORLD, uint32ColorOrange, Language::get(2649));
					}
				}
				else if ( lichAlly && my->monsterLichAllyUID == 0 )
				{
					my->monsterLichAllyUID = lichAlly->getUID();
				}
			}
		}
		real_t lichDistSquared = 0.f;
		Entity* target = my->monsterTarget != 0
			? uidToEntity(my->monsterTarget)
			: nullptr;

		if ( myStats->OLDHP != myStats->HP && myStats->HP > 0 )
		{
			if ( my->monsterState == MONSTER_STATE_LICH_CASTSPELLS
				&& my->monsterSpecialTimer < 250 )
			{
				if ( local_rng.rand() % 8 == 0 )
				{
					my->monsterState = MONSTER_STATE_LICH_TELEPORT_ROAMING;
					my->lichFireTeleport();
					my->monsterSpecialTimer = 60;
				}
			}
			if ( my->monsterState <= MONSTER_STATE_HUNT )
			{
				switch ( my->monsterLichBattleState )
				{
					// track when a teleport can happen, battleState needs to be odd numbered to allow stationary teleport
					case 0:
						if ( myStats->HP <= myStats->MAXHP * 0.9 )
						{
							my->monsterLichBattleState = 1;
						}
						break;
					case 2:
						if ( myStats->HP <= myStats->MAXHP * 0.7 )
						{
							my->monsterLichBattleState = 3;
						}
						break;
					case 4:
						if ( myStats->HP <= myStats->MAXHP * 0.5 )
						{
							my->monsterLichBattleState = 5;
						}
						break;
					case 6:
						if ( myStats->HP <= myStats->MAXHP * 0.3 )
						{
							my->monsterLichBattleState = 7;
						}
						break;
					case 8:
						if ( myStats->HP <= myStats->MAXHP * 0.1 )
						{
							my->monsterLichBattleState = 9;
						}
						break;
					default:
						break;
				}
				if ( my->monsterLichBattleState % 2 == 1
					&& (local_rng.rand() % 5 == 0
						|| (local_rng.rand() % 4 == 0 && my->monsterLichTeleportTimer > 0)
						|| (local_rng.rand() % 2 == 0 && my->monsterLichAllyStatus == LICH_ALLY_DEAD))
					)
				{
					// chance to change state to teleport after being hit.
					if ( my->monsterLichAllyUID != 0 )
					{
						lichAlly = uidToEntity(my->monsterLichAllyUID);
					}
					if ( myStats->type == LICH_FIRE )
					{
		if ( !myStats->getEffectActiveUnchecked(EFF_VAMPIRICAURA) )
						{
							if ( (lichAlly && lichAlly->monsterState != MONSTER_STATE_LICH_CASTSPELLS)
								|| my->monsterLichAllyStatus == LICH_ALLY_DEAD
								|| multiplayer != SINGLE )
							{
								// don't teleport if ally is casting spells. unless multiplayer, then go nuts!
								my->monsterState = MONSTER_STATE_LICHFIRE_TELEPORT_STATIONARY;
								my->lichFireTeleport();
								my->monsterSpecialTimer = 80;
								++my->monsterLichBattleState;
							}
						}
					}
					else if ( myStats->type == LICH_ICE )
					{
						if ( (lichAlly && lichAlly->monsterState != MONSTER_STATE_LICH_CASTSPELLS)
							|| my->monsterLichAllyStatus == LICH_ALLY_DEAD
							|| multiplayer != SINGLE )
						{
							// don't teleport if ally is casting spells. unless multiplayer, then go nuts!
							my->monsterState = MONSTER_STATE_LICHICE_TELEPORT_STATIONARY;
							my->lichIceTeleport();
							my->monsterSpecialTimer = 80;
							++my->monsterLichBattleState;
						}
					}
				}
			}
		}
		if ( my->monsterSpecialTimer == 0 && my->monsterAttack == 0 )
		{
			if ( my->monsterState <= MONSTER_STATE_HUNT && my->monsterTarget )
			{
				if ( target )
				{
					const real_t dx = my->x - target->x;
					const real_t dy = my->y - target->y;
					lichDistSquared = dx * dx + dy * dy;
				}
				if ( ticks % 30 == 0 )
				{
					// check tiles around the monster.
					int sides = 0;
					int my_x = static_cast<int>(my->x) >> 4;
					int my_y = static_cast<int>(my->y) >> 4;
					const bool useAuthoredLayerStack =
						map.playableFloorUsesAuthoredLayerStack(my->playableFloor);
					const Sint32* lichFloorTiles = useAuthoredLayerStack
						? map.tiles
						: map.tilesForPlayableFloor(my->playableFloor);
					const int lichObstacleLayer = OBSTACLELAYER
						+ (useAuthoredLayerStack ? my->playableFloor : 0);
					const bool lichObstacleLayerValid = lichObstacleLayer >= 0
						&& lichObstacleLayer < MAPLAYERS;
					const int lichColumnStride = static_cast<int>(map.height) * MAPLAYERS;
					const auto lichObstacleAt = [&](const int x, const int y) -> bool
					{
						if ( x < 0 || x >= static_cast<int>(map.width)
							|| y < 0 || y >= static_cast<int>(map.height)
							|| !lichObstacleLayerValid || !lichFloorTiles )
						{
							return false;
						}
						const std::size_t tileIndex = static_cast<std::size_t>(y) * MAPLAYERS
							+ static_cast<std::size_t>(x) * lichColumnStride
							+ static_cast<std::size_t>(lichObstacleLayer);
						return lichFloorTiles[tileIndex] != 0;
					};
					if ( lichObstacleAt(my_x + 1, my_y) )   // wall
					{
						++sides;
					}
					if ( lichObstacleAt(my_x - 1, my_y) )   // wall
					{
						++sides;
					}
					if ( lichObstacleAt(my_x, my_y + 1) )   // wall
					{
						++sides;
					}
					if ( lichObstacleAt(my_x, my_y - 1) )   // wall
					{
						++sides;
					}
					//messagePlayer(0, "sides: %d, timer %d", sides, my->monsterLichTeleportTimer);
					if ( sides == 0 )
					{
						my->monsterLichTeleportTimer = 0;
					}
					else
					{
						if ( sides >= 2 )
						{
							my->monsterLichTeleportTimer++;
						}
						else
						{
							if ( local_rng.rand() % 3 == 0 )
							{
								my->monsterLichTeleportTimer++;
							}
						}
						if ( my->monsterLichTeleportTimer >= 3 )
						{
							// let's teleport, reset the counter inside the teleport functions.
							if ( myStats->type == LICH_FIRE )
							{
								my->lichFireTeleport();
							}
							else
							{
								my->lichIceTeleport();
							}
							my->monsterSpecialTimer = 40;
						}
					}
				}
				if ( myStats->type == LICH_FIRE )
				{
					if ( (	my->monsterLichFireMeleePrev == LICH_ATK_RISING_SINGLE
							|| my->monsterLichFireMeleePrev == LICH_ATK_HORIZONTAL_RETURN)
							&& local_rng.rand() % 4 == 0
							&& ticks % 10 == 0
						)
					{
						// chance to dodge immediately after the above 2 attacks
						playSoundEntity(my, 180, 128);
						dir = my->yaw - (PI / 2) + PI * (local_rng.rand() % 2);
						MONSTER_VELX = cos(dir) * 3;
						MONSTER_VELY = sin(dir) * 3;
						my->monsterState = MONSTER_STATE_LICHFIRE_DODGE;
						my->monsterSpecialTimer = 20;
						my->monsterLichFireMeleePrev = 0;
						my->monsterLichFireMeleeSeq = LICH_ATK_BASICSPELL_SINGLE;
					}
					else if ( myStats->OLDHP != myStats->HP )
					{
						if ( local_rng.rand() % 4 == 0 )
						{
							// chance to dodge on hp loss
							playSoundEntity(my, 180, 128);
							dir = my->yaw - (PI / 2) + PI * (local_rng.rand() % 2);
							MONSTER_VELX = cos(dir) * 3;
							MONSTER_VELY = sin(dir) * 3;
							my->monsterState = MONSTER_STATE_LICHFIRE_DODGE;
							my->monsterSpecialTimer = 20;
						}
					}
					else if ( lichDistSquared > 64 * 64 )
					{
						if ( target && local_rng.rand() % 100 == 0 )
						{
							// chance to dodge towards the target if distance is great enough.
							playSoundEntity(my, 180, 128);
							tangent = atan2(target->y - my->y, target->x - my->x);
							dir = tangent;
							while ( dir < 0 )
							{
								dir += 2 * PI;
							}
							while ( dir > 2 * PI )
							{
								dir -= 2 * PI;
							}
							MONSTER_VELX = cos(dir) * 3;
							MONSTER_VELY = sin(dir) * 3;
							my->monsterState = MONSTER_STATE_LICHFIRE_DODGE;
							my->monsterSpecialTimer = 50;
						}
					}
				}
				else if ( myStats->type == LICH_ICE )
				{
					int enemiesInMelee = 0;
					if ( ticks % 50 == 0 )
					{
						// grab enemies around the lich once per second to determine threat level.
						enemiesInMelee = numTargetsAroundEntity(my, 32.0, PI, MONSTER_TARGET_ENEMY);
					}
					if ( myStats->OLDHP != myStats->HP )
					{
						if ( local_rng.rand() % 3 == 0 )
						{
							// chance to dodge on hp loss
							playSoundEntity(my, 180, 128);
							dir = my->yaw - (PI / 2) + PI * (local_rng.rand() % 2);
							MONSTER_VELX = cos(dir) * 3;
							MONSTER_VELY = sin(dir) * 3;
							my->monsterState = MONSTER_STATE_LICHICE_DODGE;
							my->monsterSpecialTimer = 30;
							if ( local_rng.rand() % 2 == 0 )
							{
								// prepare off-hand spell after dodging
								my->monsterLichIceCastPrev = 0;
								my->monsterLichIceCastSeq = LICH_ATK_BASICSPELL_SINGLE;
							}
						}
					}
					else if ( (lichDistSquared < 32 * 32) || (enemiesInMelee > 1) )
					{
						if ( (target && ticks % 10 == 0 && local_rng.rand() % 100 == 0) || (enemiesInMelee > 1 && local_rng.rand() % 8 == 0) )
						{
							// chance to dodge away from target if distance is low enough.
							playSoundEntity(my, 180, 128);
							if ( target )
							{
								tangent = atan2(target->y - my->y, target->x - my->x);
								dir = tangent + PI;
							}
							else
							{
								dir = my->yaw - (PI / 2) + PI * (local_rng.rand() % 2);
							}
							while ( dir < 0 )
							{
								dir += 2 * PI;
							}
							while ( dir > 2 * PI )
							{
								dir -= 2 * PI;
							}
							MONSTER_VELX = cos(dir) * 3;
							MONSTER_VELY = sin(dir) * 3;
							my->monsterState = MONSTER_STATE_LICHICE_DODGE;
							my->monsterSpecialTimer = 20;
							if ( local_rng.rand() % 2 == 0 )
							{
								// prepare off-hand spell after dodging
								my->monsterLichIceCastPrev = 0;
								my->monsterLichIceCastSeq = LICH_ATK_BASICSPELL_SINGLE;
							}
						}
						else if ( (ticks % 50 == 0 && local_rng.rand() % 10 == 0) || (enemiesInMelee > 1 && local_rng.rand() % 4 == 0) )
						{
							my->monsterSpecialTimer = 100;
							my->monsterLichIceCastPrev = 0;
							my->monsterLichIceCastSeq = LICH_ATK_CHARGE_AOE;
						}
					}
					else if ( lichDistSquared > 64 * 64 )
					{
						// chance to dodge towards the target if distance is great enough.
						if ( local_rng.rand() % 100 == 0 )
						{
							if ( my->monsterLichAllyUID != 0 )
							{
								lichAlly = uidToEntity(my->monsterLichAllyUID);
							}
							if ( lichAlly && target )
							{
								// if ally is close to your target, then don't dodge towards.
								if ( entityDistSquared(lichAlly, target) > 48.0 * 48.0 )
								{
									playSoundEntity(my, 180, 128);
									tangent = atan2(target->y - my->y, target->x - my->x);
									dir = tangent;
									while ( dir < 0 )
									{
										dir += 2 * PI;
									}
									while ( dir > 2 * PI )
									{
										dir -= 2 * PI;
									}
									MONSTER_VELX = cos(dir) * 3;
									MONSTER_VELY = sin(dir) * 3;
									my->monsterState = MONSTER_STATE_LICHICE_DODGE;
									my->monsterSpecialTimer = 50;
								}
							}
							if ( my->monsterState != MONSTER_STATE_LICHICE_DODGE )
							{
								// chance to dodge sideways if not set above
								playSoundEntity(my, 180, 128);
								dir = my->yaw - (PI / 2) + PI * (local_rng.rand() % 2);
								MONSTER_VELX = cos(dir) * 3;
								MONSTER_VELY = sin(dir) * 3;
								my->monsterState = MONSTER_STATE_LICHICE_DODGE;
								my->monsterSpecialTimer = 30;
								if ( local_rng.rand() % 10 == 0 )
								{
									// prepare off-hand spell after dodging
									my->monsterLichIceCastPrev = 0;
									my->monsterLichIceCastSeq = LICH_ATK_BASICSPELL_SINGLE;
								}
							}
						}
					}
					else if ( my->monsterLichMeleeSwingCount > 3 )
					{
						// reached x successive normal attacks, either move/teleport/dodge around the map
						my->monsterLichMeleeSwingCount = 0;
						if ( local_rng.rand() % 10 > 0 )
						{
							if ( local_rng.rand() % 2 == 0 )
							{
								my->monsterTarget = 0;
								my->monsterTargetX = my->x - 50 + local_rng.rand() % 100;
								my->monsterTargetY = my->y - 50 + local_rng.rand() % 100;
								my->monsterState = MONSTER_STATE_PATH; // path state
							}
							else
							{
								// chance to dodge
								playSoundEntity(my, 180, 128);
								dir = my->yaw - (PI / 2) + PI * (local_rng.rand() % 2);
								MONSTER_VELX = cos(dir) * 3;
								MONSTER_VELY = sin(dir) * 3;
								my->monsterState = MONSTER_STATE_LICHICE_DODGE;
								my->monsterSpecialTimer = 30;
								if ( local_rng.rand() % 2 == 0 )
								{
									// prepare off-hand spell after dodging
									my->monsterLichIceCastPrev = 0;
									my->monsterLichIceCastSeq = LICH_ATK_BASICSPELL_SINGLE;
								}
								else
								{
									my->monsterLichIceCastPrev = 0;
									my->monsterLichIceCastSeq = LICH_ATK_FALLING_DIAGONAL;
								}
							}
						}
					}
				}
			}
			else if ( my->monsterState == MONSTER_STATE_LICHFIRE_TELEPORT_STATIONARY
				|| my->monsterState == MONSTER_STATE_LICHICE_TELEPORT_STATIONARY )
			{
				my->monsterState = MONSTER_STATE_LICH_CASTSPELLS;
				my->monsterSpecialTimer = 500; // cast spells for 10 seconds.
				my->monsterHitTime = 0;
				my->monsterLichMagicCastCount = 0;
				my->monsterLichFireMeleeSeq = 0;
				// acquire a new target.
				double closestDistanceSquared = 1024.0 * 1024.0;
				for ( node = map.creatures->first; node != nullptr; node = node->next ) //Only creatures need to be targeted.
				{
					Entity* tempEntity = (Entity*)node->element;
					if ( !tempEntity || tempEntity->behavior != &actPlayer )
					{
						continue;
					}
					const real_t dx = my->x - tempEntity->x;
					const real_t dy = my->y - tempEntity->y;
					const real_t candidateDistanceSquared = dx * dx + dy * dy;
					if ( candidateDistanceSquared < closestDistanceSquared
						)
					{
						closestDistanceSquared = candidateDistanceSquared;
						target = tempEntity;
					}
				}
				if ( target )
				{
					my->monsterAcquireAttackTarget(*target, MONSTER_STATE_LICH_CASTSPELLS);
				}
				my->castOrbitingMagicMissile(SPELL_BLEED, 16.0, 0.0, 500);
				my->castOrbitingMagicMissile(SPELL_BLEED, 16.0, 2 * PI / 5, 500);
				my->castOrbitingMagicMissile(SPELL_BLEED, 16.0, 4 * PI / 5, 500);
				my->castOrbitingMagicMissile(SPELL_BLEED, 16.0, 6 * PI / 5, 500);
				my->castOrbitingMagicMissile(SPELL_BLEED, 16.0, 8 * PI / 5, 500);
			}
			else if ( my->monsterState == MONSTER_STATE_LICH_TELEPORT_ROAMING )
			{
				my->monsterHitTime = 0;
				my->monsterLichMagicCastCount = 0;
				my->monsterLichFireMeleeSeq = 0;
				// acquire a new target.
				double closestDistanceSquared = 1024.0 * 1024.0;
				for ( node = map.creatures->first; node != nullptr; node = node->next ) //Only creatures need to be targeted.
				{
					Entity* tempEntity = (Entity*)node->element;
					if ( !tempEntity )
					{
						continue;
					}
					if ( tempEntity->behavior != &actPlayer )
					{
						continue;
					}
					const real_t dx = my->x - tempEntity->x;
					const real_t dy = my->y - tempEntity->y;
					const real_t candidateDistanceSquared = dx * dx + dy * dy;
					if ( candidateDistanceSquared < closestDistanceSquared
						)
					{
						closestDistanceSquared = candidateDistanceSquared;
						target = tempEntity;
					}
				}
				if ( target )
				{
					my->monsterAcquireAttackTarget(*target, MONSTER_STATE_PATH);
					my->monsterState = MONSTER_STATE_PATH;
				}
				else
				{
					my->monsterState = MONSTER_STATE_WAIT;
				}
			}
		}
	}

	// hunger, regaining hp/mp, poison, etc.
	if ( !intro )
	{
		my->handleEffects(myStats);
	}
	if ( myStats->HP <= 0
		&& my->monsterState != MONSTER_STATE_LICH_DEATH
		&& my->monsterState != MONSTER_STATE_DEVIL_DEATH
		&& my->monsterState != MONSTER_STATE_LICHFIRE_DIE 
		&& my->monsterState != MONSTER_STATE_LICHICE_DIE )
	{
		Uint8 cursedFlesh = myStats->getEffectActiveUnchecked(EFF_CURSE_FLESH);
		if ( cursedFlesh & (1 << 7) )
		{
			int player = -1;
			if ( (cursedFlesh & 0x7F) > 0 && (cursedFlesh & 0x7F) < MAXPLAYERS + 1 )
			{
				player = (cursedFlesh & 0x7F) - 1;
			}
			if ( Entity* monster = spellEffectPolymorph(my, player >= 0 ? players[player]->entity : nullptr, true, 0, SKELETON) )
			{
				// old entity was removed
				if ( Stat* monsterStats = monster->getStats() )
				{
					monster->setEffect(EFF_STUNNED, true, 20, false);

					Entity* commanderEntity = player >= 0 ? players[player]->entity : nullptr;

					int duration = getSpellEffectDurationSecondaryFromID(SPELL_REVENANT_CURSE, commanderEntity, nullptr, commanderEntity);
					monsterStats->setAttribute("revenant_skeleton", std::to_string(duration));
					monsterStats->MISC_FLAGS[STAT_FLAG_MONSTER_DISABLE_HC_SCALING] = 1;
					strcpy(monsterStats->name, Language::get(6807));
					real_t ratio = getSpellDamageFromID(SPELL_REVENANT_CURSE, commanderEntity, nullptr, commanderEntity) / 100.0;
					real_t maxratio = getSpellDamageSecondaryFromID(SPELL_REVENANT_CURSE, commanderEntity, nullptr, commanderEntity) / 100.0;
					ratio = std::min(ratio, maxratio);

					monsterStats->MP *= ratio;
					monsterStats->MAXHP *= ratio;
					monsterStats->MAXMP *= ratio;
					monsterStats->STR *= ratio;
					monsterStats->DEX *= ratio;
					monsterStats->CON *= ratio;
					monsterStats->INT *= ratio;
					monsterStats->PER *= ratio;
					monsterStats->LVL *= ratio;
					monsterStats->LVL = std::max(1, monsterStats->LVL);
					monsterStats->GOLD *= ratio;

					monsterStats->HP = monsterStats->MAXHP * ratio;
					monsterStats->OLDHP = monsterStats->HP;

					if ( player >= 0 )
					{
						messagePlayer(player, MESSAGE_STATUS, Language::get(6808), Language::get(6807));
					}

					playSoundEntity(monster, 167, 128);
					createParticleDropRising(monster, 2354, 1.f);
					serverSpawnMiscParticles(monster, PARTICLE_EFFECT_RISING_DROP, 2354);
				}
				return;
			}
			else
			{
				cursedFlesh &= ~(1 << 7); // revert to revenant skull
			}
		}

		//TODO: Refactor die function.
		// drop all equipment
		entity = dropItemMonster(myStats->helmet, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->helmet = NULL;
		entity = dropItemMonster(myStats->breastplate, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->breastplate = NULL;
		entity = dropItemMonster(myStats->gloves, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->gloves = NULL;
		entity = dropItemMonster(myStats->shoes, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->shoes = NULL;
		entity = dropItemMonster(myStats->shield, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->shield = NULL;
		if ( myStats->weapon )
		{
			if ( itemCategory(myStats->weapon) != SPELLBOOK )
			{
				entity = dropItemMonster(myStats->weapon, my, myStats);
				if ( entity )
				{
					entity->inheritSpatialContextFrom(my);
					entity->flags[USERFLAG1] = true;
				}
			}
			else
			{
				// spellbooks are not dropped
				if ( myStats->weapon->node )
				{
					list_RemoveNode(myStats->weapon->node);
				}
				else
				{
					free(myStats->weapon);
				}
			}
			myStats->weapon = NULL;
		}
		entity = dropItemMonster(myStats->cloak, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->cloak = NULL;
		entity = dropItemMonster(myStats->amulet, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->amulet = NULL;
		entity = dropItemMonster(myStats->ring, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->ring = NULL;
		entity = dropItemMonster(myStats->mask, my, myStats);
		if ( entity )
		{
			entity->inheritSpatialContextFrom(my);
			entity->flags[USERFLAG1] = true;
		}
		myStats->mask = NULL;
		node_t* nextnode = NULL;

		for ( node = myStats->inventory.first; node != NULL; node = nextnode )
		{
			nextnode = node->next;
			Item* item = (Item*)node->element;
			for ( int c = item->count; c > 0; c-- )
			{
				bool wasDroppable = item->isDroppable;
				if ( myStats->type == SHOPKEEPER )
				{
					auto& rng = my->entity_rng ? *my->entity_rng : local_rng;
					if ( rng.rand() % 2 && !items[item->type].hasAttribute("UNVOIDABLE") )
					{
						item->isDroppable = false; // sometimes don't drop inventory
					}
				}
				if ( myStats->type == GNOME )
				{
					if ( item->type == TOOL_BEARTRAP || (item->type >= TOOL_BOMB && item->type <= TOOL_TELEPORT_BOMB) )
					{
						if ( myStats->getAttribute("gnome_type").find("gnome2") != std::string::npos )
						{
							const Sint32 floorTile = map.tileAt(
								static_cast<int>(my->x / 16),
								static_cast<int>(my->y / 16),
								FLOORLAYER,
								my->playableFloor);
							if ( !(swimmingtiles[floorTile] || lavatiles[floorTile]) )
							{
								item->isDroppable = false;
								if ( item->type >= TOOL_BOMB && item->type <= TOOL_TELEPORT_BOMB )
								{
									item->applyBomb(my, item->type, Item::ItemBombPlacement::BOMB_FLOOR, Item::ItemBombFacingDirection::BOMB_UP, my, nullptr);
								}
								else if ( item->type == TOOL_BEARTRAP )
								{
									Entity* trap = item_ToolBeartrap(item, my);
									if ( trap )
									{
										trap->inheritSpatialContextFrom(my);
										trap->x = my->x;
										trap->y = my->y;
									}
									if ( !item )
									{
										// consumed
										continue;
									}
								}
							}
						}
					}
				}
				
				bool wasQuiver = itemTypeIsQuiver(item->type);
				entity = dropItemMonster(item, my, myStats); // returns nullptr on "undroppables"
				if ( entity )
				{
					entity->inheritSpatialContextFrom(my);
					entity->flags[USERFLAG1] = true;    // makes items passable, improves performance
				}
				if ( wasQuiver )
				{
					break; // always drop the whole stack.
				}
				if ( c > 1 )
				{
					item->isDroppable = wasDroppable;
				}
			}
		}

		// broadcast my player allies about my death
		int playerFollower = MAXPLAYERS;
		for ( int c = 0; c < MAXPLAYERS; c++)
		{
			if (players[c] && players[c]->entity)
			{
				if (myStats->leader_uid == players[c]->entity->getUID())
				{
					playerFollower = c;
					if ( stats[c] )
					{
						for ( node_t* allyNode = stats[c]->FOLLOWERS.first; allyNode != nullptr; allyNode = allyNode->next )
						{
							if ( *((Uint32*)allyNode->element) == myUid )
							{
								list_RemoveNode(allyNode);
								if ( myStats->monsterIsCharmed == 1 && client_classes[c] == CLASS_MESMER )
								{
									steamStatisticUpdateClient(c, STEAM_STAT_SURROGATES, STEAM_STAT_INT, 1);
								}
								if ( !players[c]->isLocalPlayer() )
								{
									serverRemoveClientFollower(c, myUid);
								}
								else
								{
									if ( FollowerMenu[c].recentEntity && (FollowerMenu[c].recentEntity->getUID() == 0
										|| FollowerMenu[c].recentEntity->getUID() == myUid) )
									{
										FollowerMenu[c].recentEntity = nullptr;
									}
									if ( FollowerMenu[c].followerToCommand == my )
									{
										FollowerMenu[c].closeFollowerMenuGUI();
									}
								}
								break;
							}
						}
					}
					break;
				}
			}
		}

		bool skipObituary = false;
		if ( myStats->hasAttribute("skip_obituary") )
		{
			skipObituary = true;
		}
		else if ( my->monsterAllySummonRank != 0 && myStats->MP > 0 )
		{
			skipObituary = true;
		}
		else if ( isSpiritWeapon )
		{
			skipObituary = true;
		}
		else if ( myStats->type == HOLOGRAM )
		{
			skipObituary = true;
		}

		if ( playerFollower < MAXPLAYERS && !skipObituary )
		{
			messagePlayerMonsterEvent(playerFollower, 0xFFFFFFFF, *myStats, Language::get(1499), Language::get(2589), MSG_OBITUARY);
		}

		// drop gold
		if ( gameplayCustomManager.inUse() )
		{
			int numGold = myStats->GOLD * (gameplayCustomManager.globalGoldPercent / 100.f);
			myStats->GOLD = numGold;
		}
		if ( myStats->GOLD > 0 && myStats->monsterNoDropItems == 0 )
		{
			entity = newEntityWithSpatialContext(myStats->GOLD < 5 ? 1379 : 130, 0, map.entities, nullptr, my); // 130 = goldbag model
			entity->sizex = 4;
			entity->sizey = 4;
			entity->x = my->x;
			entity->y = my->y;
			entity->goldAmount = myStats->GOLD; // amount
			entity->z = 0;
			entity->vel_z = (-40 - local_rng.rand() % 5) * .01;
			entity->yaw = (local_rng.rand() % 360) * PI / 180.0;
			entity->goldBouncing = 0;
			entity->flags[PASSABLE] = true;
			entity->flags[UPDATENEEDED] = true;
			entity->behavior = &actGoldBag;
		}

		// die
#ifdef USE_FMOD
		if ( MONSTER_SOUND )
		{
			MONSTER_SOUND->stop();
		}
#elif defined USE_OPENAL
		if ( MONSTER_SOUND )
		{
			OPENAL_Channel_Stop(MONSTER_SOUND);
		}
#endif
		myStats = my->getStats();

		real_t deathLocationX = my->x;
		real_t deathLocationY = my->y;
		if ( cursedFlesh > 0 )
		{
			my->flags[PASSABLE] = true;
		}

		switch ( myStats->type )
		{
			case HUMAN:
				humanDie(my);
				break;
			case RAT:
				ratDie(my);
				break;
			case GOBLIN:
				goblinDie(my);
				break;
			case SLIME:
				slimeDie(my);
				break;
			case SCORPION:
				scorpionDie(my);
				break;
			case SUCCUBUS:
				succubusDie(my);
				break;
			case TROLL:
				trollDie(my);
				break;
			case SHOPKEEPER:
				shopkeeperDie(my);
				break;
			case SKELETON:
				skeletonDie(my);
				break;
			case MINOTAUR:
				minotaurDie(my);
				break;
			case GHOUL:
				ghoulDie(my);
				break;
			case DEMON:
				demonDie(my);
				break;
			case SPIDER:
				spiderDie(my);
				break;
			case LICH:
				my->flags[PASSABLE] = true; // so I can't take any more hits
				my->monsterState = MONSTER_STATE_LICH_DEATH; // lich death state
				my->monsterSpecialTimer = 0;
				MONSTER_ATTACK = 0;
				MONSTER_ATTACKTIME = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				for ( int c = 0; c < NUMEFFECTS; ++c )
				{
					myStats->clearEffect(c);
					myStats->EFFECTS_TIMERS[c] = 0;
				}
				break;
			case CREATURE_IMP:
				impDie(my);
				break;
			case GNOME:
				gnomeDie(my);
				break;
			case DEVIL:
				my->flags[PASSABLE] = true; // so I can't take any more hits
				my->monsterState = MONSTER_STATE_DEVIL_DEATH; // devil death state
				my->monsterSpecialTimer = 0;
				MONSTER_ATTACK = 0;
				MONSTER_ATTACKTIME = 0;
				MONSTER_ARMBENDED = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				serverUpdateEntitySkill(my, 10);
				for ( int c = 0; c < NUMEFFECTS; ++c )
				{
					myStats->clearEffect(c);
					myStats->EFFECTS_TIMERS[c] = 0;
				}
				break;
			case AUTOMATON:
				automatonDie(my);
				break;
			case COCKATRICE:
				cockatriceDie(my);
				break;
			case CRYSTALGOLEM:
				crystalgolemDie(my);
				break;
			case SCARAB:
				scarabDie(my);
				break;
			case KOBOLD:
				koboldDie(my);
				break;
			case SHADOW:
				shadowDie(my);
				break;
			case VAMPIRE:
				vampireDie(my);
				break;
			case INCUBUS:
				incubusDie(my);
				break;
			case INSECTOID:
				insectoidDie(my);
				break;
			case GOATMAN:
				goatmanDie(my);
				break;
			case LICH_FIRE:
				my->flags[PASSABLE] = true; // so I can't take any more hits
				my->monsterState = MONSTER_STATE_LICHFIRE_DIE; // lich death state
				my->monsterSpecialTimer = 180;
				my->monsterAttack = 0;
				my->monsterAttackTime = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				serverUpdateEntitySkill(my, 0);
				for ( int c = 0; c < NUMEFFECTS; ++c )
				{
					myStats->clearEffect(c);
					myStats->EFFECTS_TIMERS[c] = 0;
				}
				break;
			case LICH_ICE:
				my->flags[PASSABLE] = true; // so I can't take any more hits
				my->monsterState = MONSTER_STATE_LICHICE_DIE; // lich death state
				my->monsterSpecialTimer = 180;
				my->monsterAttack = 0;
				my->monsterAttackTime = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				serverUpdateEntitySkill(my, 0);
				for ( int c = 0; c < NUMEFFECTS; ++c )
				{
					myStats->clearEffect(c);
					myStats->EFFECTS_TIMERS[c] = 0;
				}
				break;
			case SENTRYBOT:
			case SPELLBOT:
				sentryBotDie(my);
				break;
			case GYROBOT:
				gyroBotDie(my);
				break;
			case DUMMYBOT:
				dummyBotDie(my);
				break;
			case MIMIC:
				mimicDie(my);
				break;
			case BAT_SMALL:
				batDie(my);
				break;
			case BUGBEAR:
				bugbearDie(my);
				break;
			case DRYAD:
				monsterDDie(my);
				break;
			case MYCONID:
				monsterMDie(my);
				break;
			case SALAMANDER:
				monsterSDie(my);
				break;
			case GREMLIN:
				monsterGDie(my);
				break;
			case REVENANT_SKULL:
				revenantSkullDie(my);
				break;
			case MINIMIMIC:
				miniMimicDie(my);
				break;
			case MONSTER_ADORCISED_WEAPON:
				adorcisedWeaponDie(my);
				break;
			case FLAME_ELEMENTAL:
				flameElementalDie(my);
				break;
			case HOLOGRAM:
				hologramDie(my);
				break;
			case MOTH_SMALL:
				mothDie(my);
				break;
			case EARTH_ELEMENTAL:
				earthElementalDie(my);
				break;
			case DUCK_SMALL:
				duckDie(my);
				break;
			case MONSTER_UNUSED_6:
				break;
			case MONSTER_UNUSED_7:
				break;
			case MONSTER_UNUSED_8:
				break;
			default:
				break; //This should never be reached.
		}

		if ( cursedFlesh > 0 )
		{
			real_t x = floor(deathLocationX / 16) * 16 + 8.0;
			real_t y = floor(deathLocationY / 16) * 16 + 8.0;


			Entity* monster = summonMonster(REVENANT_SKULL, x, y, false);
			if ( monster )
			{
				monster->inheritSpatialContextFrom(my);
				if ( Stat* monsterStats = monster->getStats() )
				{
					monster->setEffect(EFF_STUNNED, true, 20, false);
					int player = -1;
					if ( cursedFlesh > 0 && cursedFlesh < MAXPLAYERS + 1 )
					{
						player = cursedFlesh - 1;
					}

					Entity* commanderEntity = player >= 0 ? players[player]->entity : nullptr;

					int duration = getSpellEffectDurationSecondaryFromID(SPELL_CURSE_FLESH, commanderEntity, nullptr, commanderEntity);
					monsterStats->setAttribute("revenant_skull", std::to_string(duration));
					monsterStats->MISC_FLAGS[STAT_FLAG_MONSTER_DISABLE_HC_SCALING] = 1;
					int lvl = getSpellDamageFromID(SPELL_CURSE_FLESH, commanderEntity, nullptr, commanderEntity);
					int maxlvl = getSpellDamageSecondaryFromID(SPELL_CURSE_FLESH, commanderEntity, nullptr, commanderEntity);
					lvl = std::min(lvl, maxlvl);
					monsterStats->LVL = lvl;
					if ( player >= 0 && players[player]->entity && forceFollower(*players[player]->entity, *monster) )
					{
						messagePlayer(player, MESSAGE_STATUS, Language::get(6808), getMonsterLocalizedName(monsterStats->type).c_str());
						monster->monsterAllyIndex = player;
						if ( multiplayer == SERVER )
						{
							serverUpdateEntitySkill(monster, 42); // update monsterAllyIndex for clients.
						}

						// change the color of the hit entity.
						Compendium_t::Events_t::eventUpdateMonster(player, Compendium_t::CPDM_RECRUITED, monster, 1);
						monster->flags[USERFLAG2] = true;
						serverUpdateEntityFlag(monster, USERFLAG2);
						if ( monsterChangesColorWhenAlly(monsterStats) )
						{
							int bodypart = 0;
							for ( node_t* node = monster->children.first; node != nullptr; node = node->next )
							{
								if ( bodypart >= LIMB_HUMANOID_TORSO )
								{
									Entity* tmp = (Entity*)node->element;
									if ( tmp )
									{
										tmp->flags[USERFLAG2] = true;
										//serverUpdateEntityFlag(tmp, USERFLAG2);
									}
								}
								++bodypart;
							}
						}
					}

					playSoundEntity(monster, 167, 128);
					createParticleDropRising(monster, 2354, 1.f);
					serverSpawnMiscParticles(monster, PARTICLE_EFFECT_RISING_DROP, 2354);
				}
			}
		}
		return;
	}

	if ( multiplayer != CLIENT )
	{
		my->effectTimes();
	}

	if ( ticks % TICKS_PER_SECOND == 0 )
	{
		my->checkGroundForItems();
	}

	// check to see if monster can scream again
	if ( MONSTER_SOUND != NULL )
	{
#ifdef DEBUG_EVENT_TIMERS
		auto time1 = std::chrono::high_resolution_clock::now();
		auto time2 = std::chrono::high_resolution_clock::now();
		auto accum = 1000 * std::chrono::duration_cast<std::chrono::duration<double>>(time2 - time1).count();
#endif
#ifdef USE_FMOD
		bool playing;
		MONSTER_SOUND->isPlaying(&playing);
		if (!playing)
		{
			MONSTER_SOUND = nullptr;
		}
#elif defined USE_OPENAL
		ALboolean playing;
		OPENAL_Channel_IsPlaying(MONSTER_SOUND, &playing);
		if (!playing)
		{
			MONSTER_SOUND = NULL;
		}
#endif

#ifdef DEBUG_EVENT_TIMERS
		time2 = std::chrono::high_resolution_clock::now();
		accum = 1000 * std::chrono::duration_cast<std::chrono::duration<double>>(time2 - time1).count();
		if ( accum > 2 )
		{
			printlog("Large tick time: [actMonster 1] %f", accum);
		}
#endif
	}

	// remove broken equipment
	if ( myStats->helmet != NULL )
	{
		if ( myStats->helmet->status == BROKEN )
		{
			free(myStats->helmet);
			myStats->helmet = NULL;
		}
	}
	if ( myStats->breastplate != NULL )
	{
		if ( myStats->breastplate->status == BROKEN )
		{
			free(myStats->breastplate);
			myStats->breastplate = NULL;
		}
	}
	if ( myStats->gloves != NULL )
	{
		if ( myStats->gloves->status == BROKEN )
		{
			free(myStats->gloves);
			myStats->gloves = NULL;
		}
	}
	if ( myStats->shoes != NULL )
	{
		if ( myStats->shoes->status == BROKEN )
		{
			free(myStats->shoes);
			myStats->shoes = NULL;
		}
	}
	if ( myStats->shield != NULL )
	{
		if ( myStats->shield->status == BROKEN )
		{
			free(myStats->shield);
			myStats->shield = NULL;
		}
	}
	if ( myStats->weapon != NULL )
	{
		if ( myStats->weapon->status == BROKEN )
		{
			free(myStats->weapon);
			myStats->weapon = NULL;
		}
	}
	if ( myStats->cloak != NULL )
	{
		if ( myStats->cloak->status == BROKEN )
		{
			free(myStats->cloak);
			myStats->cloak = NULL;
		}
	}
	if ( myStats->amulet != NULL )
	{
		if ( myStats->amulet->status == BROKEN )
		{
			free(myStats->amulet);
			myStats->amulet = NULL;
		}
	}
	if ( myStats->ring != NULL )
	{
		if ( myStats->ring->status == BROKEN )
		{
			free(myStats->ring);
			myStats->ring = NULL;
		}
	}
	if ( myStats->mask != NULL )
	{
		if ( myStats->mask->status == BROKEN )
		{
			free(myStats->mask);
			myStats->mask = NULL;
		}
	}

	// calculate weight
	real_t weightratio = my->monsterGetWeightRatio(myStats);
	// determine if I have a ranged weapon or not
	hasrangedweapon = my->hasRangedWeapon(false, myStats);

	// effect of a ring of conflict
	bool ringconflict = false;
	Entity* ringConflictHolder = nullptr;
	if ( myStats->type != LICH_ICE && myStats->type != LICH_FIRE )
	{
		const real_t conflictRange = 5 * TOUCHRANGE;
		const real_t conflictRangeSquared = conflictRange * conflictRange;
		for ( node = map.creatures->first; node != nullptr; node = node->next ) //Only creatures can wear rings, so don't search map.entities.
		{
			Entity* tempentity = (Entity*)node->element;
			if ( tempentity != nullptr && tempentity != my )
			{
				const real_t dx = my->x - tempentity->x;
				const real_t dy = my->y - tempentity->y;
				if ( dx * dx + dy * dy >= conflictRangeSquared )
				{
					continue;
				}
				Stat* tempstats = tempentity->getStats();
				if ( tempstats && tempstats->ring && tempstats->ring->type == RING_CONFLICT )
				{
					tangent = atan2(tempentity->y - my->y, tempentity->x - my->x);
					lineTrace(my, my->x, my->y, tangent, conflictRange, 0, false);
					ringconflict = true;
					if ( hit.entity == tempentity )
					{
						ringConflictHolder = tempentity;
					}
					break;
				}
			}
		}
	}

	// invisibility
	bool handleinvisible = true;
	switch ( myStats->type )
	{
		case HUMAN:
		case GOBLIN:
		case SKELETON:
		case GNOME:
		case KOBOLD:
		case AUTOMATON:
		case INSECTOID:
		case GOATMAN:
		case INCUBUS:
		case SHADOW:
		case VAMPIRE:
		case SUCCUBUS:
		case SHOPKEEPER:
		case LICH_FIRE:
		case LICH_ICE:
		case SENTRYBOT:
		case SPELLBOT:
		case GYROBOT:
		case DUMMYBOT:
		case MIMIC:
		case BUGBEAR:
		case DRYAD:
		case MYCONID:
		case SALAMANDER:
		case GREMLIN:
		case REVENANT_SKULL:
		case MONSTER_ADORCISED_WEAPON:
		case MINIMIMIC:
		case COCKATRICE:
		case HOLOGRAM:
		case MOTH_SMALL:
		case EARTH_ELEMENTAL:
		case DUCK_SMALL:
		case MONSTER_UNUSED_6:
		case MONSTER_UNUSED_7:
		case MONSTER_UNUSED_8:
			handleinvisible = false;
			break;
		default:
			break;
	}
	if ( handleinvisible )
	{
		//TODO: Should this use isInvisible()?
		const bool invisible = myStats->getEffectActiveUnchecked(EFF_INVISIBLE) != 0;
		my->flags[INVISIBLE] = invisible;
		for ( node = list_Node(&my->children, 2); node != NULL; node = node->next )
		{
			Entity* entity = (Entity*)node->element;
			entity->flags[INVISIBLE] = invisible;
		}
	}

	// chatting
	char namesays[64];
	if ( !strcmp(myStats->name, "") || monsterNameIsGeneric(*myStats) )
	{
		if ( monsterNameIsGeneric(*myStats) )
		{
			snprintf(namesays, 63, Language::get(1302), myStats->name);
		}
		else
		{
			snprintf(namesays, 63, Language::get(513), getMonsterLocalizedName(myStats->type).c_str());
		}
	}
	else
	{
		snprintf(namesays, 63, Language::get(1302), myStats->name);
	}
	int monsterclicked = -1;
	for ( int i = 0; i < MAXPLAYERS; i++)
	{
		if ( selectedEntity[i] == my || client_selected[i] == my )
		{
			if (inrange[i])
			{
				monsterclicked = i;
			}
		}
	}
	if ( MONSTER_CLICKED )
	{
		monsterclicked = MONSTER_CLICKED - 1;
		MONSTER_CLICKED = 0;
	}
	if ( monsterclicked >= 0 && monsterclicked < MAXPLAYERS
		&& players[monsterclicked] && players[monsterclicked]->entity )
	{
		if ( !my->isMobile(myStats) )
		{
			// message the player, "the %s doesn't respond"
			if ( my->isInertMimic() )
			{
				// wake up
				if ( myStats->getEffectActiveUnchecked(EFF_MIMIC_LOCKED) )
				{
					messagePlayer(monsterclicked, MESSAGE_INTERACTION, Language::get(462));
					playSoundEntity(my, 152, 64);
				}
				else if ( my->disturbMimic(players[monsterclicked]->entity, false, true) )
				{
					messagePlayer(monsterclicked, MESSAGE_INTERACTION, Language::get(6081));
				}
			}
			else if ( myStats->type == BAT_SMALL && my->monsterSpecialState == BAT_REST )
			{
				my->disturbBat(players[monsterclicked]->entity, false, false);
			}
			else
			{
				messagePlayerMonsterEvent(monsterclicked, 0xFFFFFFFF, *myStats, Language::get(514), Language::get(515), MSG_COMBAT);
			}
		}
		else
		{
			if (my->monsterTarget == players[monsterclicked]->entity->getUID() && my->monsterState != MONSTER_STATE_TALK)
			{
				// angry at the player, "En Guarde!"
				for ( int c = 0; c < MAXPLAYERS; ++c )
				{
					switch (myStats->type)
					{
						case HUMAN:
							if (local_rng.getU8() % 2) {
								players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
									Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, Language::get(516 + local_rng.uniform(0, 1)),
									Language::get(4234 + local_rng.uniform(0, 16)), getMonsterLocalizedName(stats[monsterclicked]->type).c_str());
							} else {
								players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
									Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, Language::get(518 + local_rng.uniform(0, 1)),
									Language::get(4217 + local_rng.uniform(0, 16)), getMonsterLocalizedName(stats[monsterclicked]->type).c_str());
							}
							break;
						case SHOPKEEPER:
							if ( stats[monsterclicked] )
							{
								if ( stats[monsterclicked]->type != HUMAN )
								{
									players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
										Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, Language::get(3243),
										Language::get(4217 + local_rng.uniform(0, 16)), getMonsterLocalizedName(stats[monsterclicked]->type).c_str());
								}
								else
								{
									if (local_rng.getU8() % 2) {
										players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
											Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, Language::get(516 + local_rng.uniform(0, 1)),
											Language::get(4234 + local_rng.uniform(0, 16)), getMonsterLocalizedName(stats[monsterclicked]->type).c_str());
									} else {
										players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
											Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, Language::get(518 + local_rng.uniform(0, 1)),
											Language::get(4217 + local_rng.uniform(0, 16)), getMonsterLocalizedName(stats[monsterclicked]->type).c_str());
									}
								}
							}
							else
							{
								if (local_rng.getU8() % 2) {
									players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
										Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, Language::get(516 + local_rng.uniform(0, 1)),
										Language::get(4234 + local_rng.uniform(0, 16)), getMonsterLocalizedName(stats[monsterclicked]->type).c_str());
								} else {
									players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
										Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, Language::get(518 + local_rng.uniform(0, 1)),
										Language::get(4217 + local_rng.uniform(0, 16)), getMonsterLocalizedName(stats[monsterclicked]->type).c_str());
								}
							}
							break;
						default:
							break;
					}
				}
			}
			else if (my->monsterState == MONSTER_STATE_TALK)
			{
				// for shopkeepers trading with a player, "I am somewhat busy now."
				if (my->monsterTarget != players[monsterclicked]->entity->getUID())
				{
					switch (myStats->type)
					{
						case SHOPKEEPER:
						case HUMAN:
							//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(520 + local_rng.rand() % 4), namesays);
							players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
								Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(520 + local_rng.rand() % 4));
							break;
						default:
							//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(524), namesays);
							players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
								Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(524));
							break;
					}
				}
			}
			else
			{
				// handle followers/trading
					if ( myStats->type != SHOPKEEPER
						&& !my->monsterCanTradeWith(-1) )
					{
						/*
						* Custom authored dialogue takes priority over recruitment and
						* Barony's original numbered NPC chatter.
						*/
						if ( handleCustomMonsterDialogue(
								monsterclicked,
								my,
								myStats
							) )
						{
							/*
							* Interaction was fully consumed by custom dialogue.
							*/
						}
						else if ( myStats->MISC_FLAGS[
								STAT_FLAG_NPC
							] == 0 )
						{
							if ( Player::SkillSheet_t
									::generateFollowerTableForSkillsheet )
							{
								Player::SkillSheet_t
									::generateFollowerTableForSkillsheet =
										false;

								printFollowerTableForSkillsheet(
									monsterclicked,
									my,
									myStats
								);
							}
							else
							{
								makeFollower(
									monsterclicked,
									ringconflict,
									namesays,
									my,
									myStats,
									false
								);
							}
						}
						else
						{
						char dialogueName[64];
						if ( !strcmp(myStats->name, "") || monsterNameIsGeneric(*myStats) )
						{
							if ( monsterNameIsGeneric(*myStats) )
							{
								snprintf(dialogueName, sizeof(dialogueName), Language::get(4216), myStats->name);
							}
							else
							{
								snprintf(dialogueName, sizeof(dialogueName), Language::get(4216), getMonsterLocalizedName(myStats->type).c_str());
							}
						}
						else
						{
							snprintf(dialogueName, sizeof(dialogueName), Language::get(4216), myStats->name);
						}
						if ( dialogueName[0] >= 'a' && dialogueName[0] <= 'z' )
						{
							dialogueName[0] = toupper(dialogueName[0]);
						}
						handleMonsterChatter(monsterclicked, ringconflict, dialogueName, my, myStats);
					}
					my->lookAtEntity(*players[monsterclicked]->entity);
				}
				else
				{
					bool canTrade = true;
					Entity* currentTarget = uidToEntity(my->monsterTarget);

					for ( int i = 0; i < MAXPLAYERS; ++i )
					{
						if ( players[i] && players[i]->entity ) // check hostiles
						{
							if ( currentTarget == players[i]->entity )
							{
								canTrade = false;
								break;
							}
						}
					}
					if ( my->monsterState != MONSTER_STATE_WAIT )
					{
						canTrade = false;
					}


					if ( !canTrade )
					{
						if ( !my->checkEnemy(players[monsterclicked]->entity) )
						{
							switch ( myStats->type )
							{
								case SHOPKEEPER:
								case HUMAN:
									//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(520 + local_rng.rand() % 3), namesays);
									players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
										Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(520 + local_rng.rand() % 3));
									break;
								default:
									//messagePlayer(monsterclicked, MESSAGE_INTERACTION | MESSAGE_WORLD, Language::get(524), namesays);
									players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
										Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC, Language::get(524));
									break;
							}
						}
					}
					else if ( myStats->MISC_FLAGS[STAT_FLAG_MYSTERIOUS_SHOPKEEP] > 0 ) // mysterious merchant
					{
						// interacting triggers compendium reveal
						auto find = Compendium_t::Events_t::monsterUniqueIDLookup.find("mysterious shop");
						if ( find != Compendium_t::Events_t::monsterUniqueIDLookup.end() )
						{
							auto find2 = Compendium_t::Events_t::monsterIDToString.find(Compendium_t::Events_t::kEventMonsterOffset + find->second);
							if ( find2 != Compendium_t::Events_t::monsterIDToString.end() )
							{
								if ( players[monsterclicked]->isLocalPlayer() )
								{
									auto& unlockStatus = Compendium_t::CompendiumMonsters_t::unlocks[find2->second];
									if ( unlockStatus == Compendium_t::CompendiumUnlockStatus::LOCKED_UNKNOWN )
									{
										unlockStatus = Compendium_t::CompendiumUnlockStatus::LOCKED_REVEALED_UNVISITED;
									}
								}
								else if ( monsterclicked > 0 && multiplayer == SERVER )
								{
									strcpy((char*)net_packet->data, "CMPU");
									SDLNet_Write32(Compendium_t::Events_t::kEventMonsterOffset + find->second, &net_packet->data[4]);
									net_packet->address.host = net_clients[monsterclicked - 1].host;
									net_packet->address.port = net_clients[monsterclicked - 1].port;
									net_packet->len = 8;
									sendPacketSafe(net_sock, -1, net_packet, monsterclicked - 1);
								}
							}
						}

						bool hasOrb = automatianModeEnabled()
							&& automatiaMagicGrimoireMerchantIsUnlocked()
							&& !automatiaMagicGrimoireMerchantWasPurchased();
						for ( node_t* node = myStats->inventory.first; node; node = node->next )
						{
							Item* item = (Item*)node->element;
							if ( item && (item->type == ARTIFACT_ORB_BLUE
									|| item->type == ARTIFACT_ORB_GREEN
									|| item->type == ARTIFACT_ORB_RED)
								)
							{
								hasOrb = true;
								break;
							}
						}
						if ( !hasOrb )
						{
							char dialogueName[64];
							if ( !strcmp(myStats->name, "") || monsterNameIsGeneric(*myStats) )
							{
								if ( monsterNameIsGeneric(*myStats) )
								{
									snprintf(dialogueName, sizeof(dialogueName), Language::get(4216), myStats->name);
								}
								else
								{
									snprintf(dialogueName, sizeof(dialogueName), Language::get(4216), getMonsterLocalizedName(myStats->type).c_str());
								}
							}
							else
							{
								snprintf(dialogueName, sizeof(dialogueName), Language::get(4216), myStats->name);
							}
							if ( dialogueName[0] >= 'a' && dialogueName[0] <= 'z' )
							{
								dialogueName[0] = toupper(dialogueName[0]);
							}
							handleMonsterChatter(monsterclicked, ringconflict, dialogueName, my, myStats);
							my->lookAtEntity(*players[monsterclicked]->entity);
						}
						else
						{
							automatiaEnsureMagicGrimoireMerchantStock(my);
							// shopkeepers start trading
							startTradingServer(my, monsterclicked);
						}
					}
					else if ( players[monsterclicked] && players[monsterclicked]->entity )
					{
						if ( !my->checkEnemy(players[monsterclicked]->entity) )
						{
							// shopkeepers start trading
							startTradingServer(my, monsterclicked);
							if ( stats[monsterclicked] && stats[monsterclicked]->type == HUMAN && stats[monsterclicked]->stat_appearance == 0
								&& stats[monsterclicked]->playerRace == RACE_AUTOMATON && myStats->type == SHOPKEEPER )
							{
								achievementObserver.updatePlayerAchievement(monsterclicked, AchievementObserver::Achievement::BARONY_ACH_REAL_BOY,
									AchievementObserver::AchievementEvent::REAL_BOY_SHOP);
							}
						}
					}
				}
			}
		}
	}

	bool isIllusionTaunt = false;
	if ( myStats->type == INCUBUS && !strncmp(myStats->name, "inner demon", strlen("inner demon")) )
	{
		isIllusionTaunt = true;
		hasrangedweapon = false;
		Entity* myTarget = uidToEntity(static_cast<Uint32>(my->monsterIllusionTauntingThisUid));
		if ( myTarget )
		{
			if ( my->ticks % 50 == 0 )
			{
				if ( myTarget->monsterTarget != myUid )
				{
					switch ( myTarget->getRace() )
					{
						case LICH:
						case DEVIL:
						case LICH_FIRE:
						case LICH_ICE:
						case MINOTAUR:
							break;
						default:
							myTarget->monsterAcquireAttackTarget(*my, MONSTER_STATE_PATH);
							break;
					}
				}
			}
			if ( my->isMobile(myStats) && my->ticks > 10 )
			{
				if ( (my->monsterState != MONSTER_STATE_WAIT && my->monsterHitTime >= 30 && my->monsterHitTime <= 40)
					|| (my->ticks >= 100 && my->monsterAttack == 0) )
				{
					my->monsterReleaseAttackTarget();
					my->attack(MONSTER_POSE_INCUBUS_TAUNT, 0, nullptr);
				}
		else if ( my->monsterState == MONSTER_STATE_WAIT )
		{
			my->monsterHitTime = HITRATE - 3;
			const real_t targetDeltaX = my->x - myTarget->x;
			const real_t targetDeltaY = my->y - myTarget->y;
			if ( my->playableFloor != myTarget->playableFloor
				|| targetDeltaX * targetDeltaX + targetDeltaY * targetDeltaY > (STRIKERANGE * 1.5) * (STRIKERANGE * 1.5) )
					{
						my->monsterState = MONSTER_STATE_PATH;
						my->monsterTarget = myTarget->getUID();
						my->monsterTargetX = myTarget->x;
						my->monsterTargetY = myTarget->y;
					}
					else
					{
						my->monsterState = MONSTER_STATE_ATTACK;
						my->monsterTarget = myTarget->getUID();
						my->monsterTargetX = myTarget->x;
						my->monsterTargetY = myTarget->y;
					}
				}
			}
		}
		else
		{
			my->setHP(0);
		}
	}

		if ( myStats->getEffectActiveUnchecked(EFF_SEEK_CREATURE) )
	{
		if ( !(my->monsterState == MONSTER_STATE_HUNT || my->monsterState == MONSTER_STATE_PATH) )
		{
			my->setEffect(EFF_SEEK_CREATURE, false, 0, false);
		}
	}

	if ( myUid % TICKS_PER_SECOND == ticks % TICKS_PER_SECOND )
	{
		if ( myStats && myStats->leader_uid != 0 )
		{
			Entity* leader = uidToEntity(myStats->leader_uid);
			if ( !leader && my->flags[USERFLAG2] )
			{
				my->flags[USERFLAG2] = false;
				serverUpdateEntityFlag(my, USERFLAG2);
				if ( monsterChangesColorWhenAlly(myStats) )
				{
					int bodypart = 0;
					for ( node_t* node = my->children.first; node != nullptr; node = node->next )
					{
						if ( bodypart >= LIMB_HUMANOID_TORSO )
						{
							Entity* tmp = (Entity*)node->element;
							if ( tmp )
							{
								tmp->flags[USERFLAG2] = false;
								serverUpdateEntityFlag(tmp, USERFLAG2);
							}
						}
						++bodypart;
					}
				}
			}
			else if ( leader && leader->behavior == &actMonster )
			{
				monsterAllyFormations.updateFormation(myStats->leader_uid, myUid);
				monsterAllyFormations.updateFormation(myStats->leader_uid);
			}
		}
	}

	bool wasInsideEntity = false;
	if ( my->isMobile(myStats) )
	{
		// ghouls rise out of the dirt :O
		if ( myStats->type == GHOUL )
		{
			if ( my->z > -.25 )
			{
				my->z -= .25;
				if ( my->z < -.25 )
				{
					my->z = -.25;
				}
				if (my->ticks % 2 == 0) {
				    const int x = my->x + local_rng.uniform(-3, 3);
				    const int y = my->y + local_rng.uniform(-3, 3);
				    auto poof = spawnPoof(x, y, 6, 0.33, true);
				}
				ghoulMoveBodyparts(my, myStats, 0);
				return;
			}
		}

		// being bumped by someone friendly
		const auto setPushAwayVelocity = [my](const Entity* other)
		{
			const real_t deltaX = my->x - other->x;
			const real_t deltaY = my->y - other->y;
			const real_t distanceSquared = deltaX * deltaX + deltaY * deltaY;
			if ( distanceSquared > 0.0 )
			{
				const real_t scale = 0.1 / sqrt(distanceSquared);
				MONSTER_VELX = deltaX * scale;
				MONSTER_VELY = deltaY * scale;
			}
			else
			{
				// atan2(0, 0) produces zero in the original implementation.
				MONSTER_VELX = 0.1;
			MONSTER_VELY = 0.0;
			}
		};
		const bool myKnockbackEffect = (myStats->type == MONSTER_ADORCISED_WEAPON || myStats->type == EARTH_ELEMENTAL)
			&& myStats->getEffectActiveUnchecked(EFF_KNOCKBACK);
		TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 1, nearbyTileLists);
		for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end(); ++it )
		{
			list_t* currentList = *it;
			for ( node2 = currentList->first; node2 != nullptr; node2 = node2->next ) //Can't convert to map.creatures because of doorframes.
			{
				entity = (Entity*)node2->element;
				if ( entity == my )
				{
					continue;
				}
				const auto entityBehavior = entity->behavior;

				if ( entityBehavior == &actChest && myStats->type == EARTH_ELEMENTAL )
				{
					// check for spawning on chest
				}
				else if ( entityBehavior != &actMonster && entityBehavior != &actPlayer && entityBehavior != &actDoorFrame
					&& !(entityBehavior == &actColliderDecoration
						&& ((entity->flags[PASSABLE] && entity->colliderHasCollision != 0)
							|| (entity->isColliderPathableMonster(myStats->type))) ))
				{
					continue;
				}
			if ( entity->sprite == 1822 ) /* fire sprite */
			{
				continue;
			}

			Stat* entityStats = (entityBehavior == &actMonster || entityBehavior == &actPlayer)
				? entity->getStats() : nullptr;
			const Monster entityRace = entityStats ? entityStats->type : NOTHING;
			int sizex = my->sizex;
			int sizey = my->sizey;
			if ( entityRace == BUGBEAR && myStats->type == BUGBEAR )
			{
				my->sizex = 8;
				my->sizey = 8;
			}
			bool entityInside = entityInsideEntity(my, entity);
			my->sizex = sizex;
			my->sizey = sizey;
		if ( entityInside && entityRace != GYROBOT )
			{
				if ( entityBehavior == &actColliderDecoration )
				{
					setPushAwayVelocity(entity);
				}
					else if ( entityBehavior != &actDoorFrame )
					{
						bool skip = false;
						if ( myStats->type == MONSTER_ADORCISED_WEAPON || entityRace == MONSTER_ADORCISED_WEAPON )
						{
							if ( myKnockbackEffect )
							{
								skip = true;
							}
							else if ( entityStats && entityStats->getEffectActiveUnchecked(EFF_KNOCKBACK) )
							{
								skip = true;
							}
						}
						if ( (myStats->type == EARTH_ELEMENTAL && (my->flags[PASSABLE] || myKnockbackEffect) )
							|| (entity->flags[PASSABLE] && entityRace == EARTH_ELEMENTAL) )
						{
							skip = true;
						}
						if ( !skip )
						{
							setPushAwayVelocity(entity);
						}
					}
					else if ( entityBehavior == &actDoorFrame &&
						entity->flags[INVISIBLE] )
					{
						int mapx = (int)floor(entity->x / 16);
						int mapy = (int)floor(entity->y / 16);
						if ( entity->yaw >= -0.1 && entity->yaw <= 0.1 )
						{
							// east/west doorway
							if ( my->y < mapy * 16 + 8 )
							{
								bool slide = true;
								if ( mapy - 1 > 0 )
								{
									if ( !map.tileAt(mapx, mapy - 1, OBSTACLELAYER, my->playableFloor) )
									{
										// no effect, wall is missing
										slide = false;
									}
								}

								if ( slide )
								{
									// slide south
									MONSTER_VELX = 0;
									MONSTER_VELY = .25;
								}
							}
							else
							{
								bool slide = true;
								if ( mapy + 1 < map.height )
								{
									if ( !map.tileAt(mapx, mapy + 1, OBSTACLELAYER, my->playableFloor) )
									{
										// no effect, wall is missing
										slide = false;
									}
								}

								if ( slide )
								{
									// slide north
									MONSTER_VELX = 0;
									MONSTER_VELY = -.25;
								}
							}
						}
						else
						{
							// north/south doorway
							if ( my->x < mapx * 16 + 8 )
							{
								bool slide = true;
								if ( mapx - 1 > 0 )
								{
									if ( !map.tileAt(mapx - 1, mapy, OBSTACLELAYER, my->playableFloor) )
									{
										// no effect, wall is missing
										slide = false;
									}
								}

								if ( slide )
								{
									// slide east
									MONSTER_VELX = .25;
									MONSTER_VELY = 0;
								}
							}
							else
							{
								bool slide = true;
								if ( mapx + 1 < map.width )
								{
									if ( !map.tileAt(mapx + 1, mapy, OBSTACLELAYER, my->playableFloor) )
									{
										// no effect, wall is missing
										slide = false;
									}
								}

								if ( slide )
								{
									// slide west
									MONSTER_VELX = -.25;
									MONSTER_VELY = 0;
								}
							}
						}
						wasInsideEntity = true;
						//messagePlayer(0, MESSAGE_DEBUG, "path: %d", my->monsterPathCount);
						++my->monsterPathCount;
						if ( my->monsterPathCount > 50 )
						{
							my->monsterPathCount = 0;
							monsterMoveAside(my, my);
						}
						if ( my->monsterState == MONSTER_STATE_ATTACK )
						{
							MONSTER_VELX = 0.f;
							MONSTER_VELY = 0.f;
							continue;
						}
					}
					else
					{
						continue;
					}


					if ( (entity->sprite == 274 || entity->sprite == 646 
						|| entity->sprite == 650 || entity->sprite == 304) 
						&& entity->flags[PASSABLE] == true )
					{
						// LICH/LICH_FIRE/LICH_ICE/DEVIL
						// If these guys are PASSABLE then they're either dying or some other animation
						// Move the monster inside the boss, but don't set PASSABLE to false again.
						clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
					}
					else
					{
						bool oldFlag = entity->flags[PASSABLE];
						entity->flags[PASSABLE] = true;
						clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
						entity->flags[PASSABLE] = oldFlag;
					}
				}
			}
		}

		if ( myStats->type != LICH 
			&& myStats->type != DEVIL 
			&& myStats->type != LICH_ICE
			&& myStats->type != LICH_FIRE )
		{
			if ( my->monsterSpecialTimer > 0 )
			{
				--my->monsterSpecialTimer;
			}
			if ( (int)my->monsterSpecialAttackUnequipSafeguard > 0 )
			{
				my->monsterSpecialAttackUnequipSafeguard -= 1.0;
				if ( (int)my->monsterSpecialAttackUnequipSafeguard <= 0 )
				{
					//messagePlayer(0, MESSAGE_DEBUG, "Cleared monster special");
					my->handleMonsterSpecialAttack(myStats, nullptr, 0.0, true);
				}
			}
		}

		if ( my->monsterAllySpecialCooldown > 0 )
		{
			--my->monsterAllySpecialCooldown;
		}

		if ( myStats->type == AUTOMATON && !my->monsterCanTradeWith(-1) )
		{
			my->automatonRecycleItem();
		}
		else if ( myStats->type == MIMIC )
		{
			if ( my->monsterSpecialState != MIMIC_ACTIVE )
			{
				my->monsterSpecialState = MIMIC_ACTIVE;
				serverUpdateEntitySkill(my, 33);
			}
		}

		const Uint8 pacifyEffect = myStats->getEffectActiveUnchecked(EFF_PACIFY);
		const Uint8 fearEffect = myStats->getEffectActiveUnchecked(EFF_FEAR);
		const Uint8 disorientedEffect = myStats->getEffectActiveUnchecked(EFF_DISORIENTED);
		const Uint8 rootedEffect = myStats->getEffectActiveUnchecked(EFF_ROOTED);
		if ( pacifyEffect || fearEffect )
		{
			my->monsterHitTime = HITRATE / 2; // stop this incrementing to HITRATE but leave monster ready to strike shortly after.
		}

		if ( my->monsterDefend != MONSTER_DEFEND_NONE )
		{
			if ( myStats->type == EARTH_ELEMENTAL )
			{
				if ( my->monsterAttack == 0 )
				{
					myStats->defending = true;
				}
			}
			else
			{
				if ( my->monsterState != MONSTER_STATE_ATTACK
					|| myStats->shield == nullptr )
				{
					myStats->defending = false;
					my->monsterDefend = 0;
					serverUpdateEntitySkill(my, 47);
				}
				else if ( my->monsterAttack == 0 )
				{
					myStats->defending = true;
				}
			}
		}
		else
		{
			myStats->defending = false;
		}

		if ( myStats->getEffectActiveUnchecked(EFF_SPIN) )
		{
			my->monsterLookTime = 1;
			my->monsterLookDir += PI / 16;
		}
		if ( disorientedEffect == 2 )
		{
			if ( myStats->EFFECTS_TIMERS[EFF_DISORIENTED] == 1 )
			{
				my->monsterLookTime = 1;
				my->monsterLookDir += PI;
			}
		}

		if ( my->monsterState == MONSTER_STATE_WAIT )
		{
			myStats->monsterRangedAccuracy.accuracy = 0.0;
		}

		/*if ( myStats->defending )
		{
			messagePlayer(0, "defending!");
		}*/

		//if ( myStats->type == GNOME )
		//{
		//	std::string state_string;
		//	
		//	switch(my->monsterState)
		//	{
		//	case MONSTER_STATE_WAIT:
		//		state_string = "WAIT";
		//		break;
		//	case MONSTER_STATE_ATTACK:
		//		state_string = "CHARGE";
		//		break;
		//	case MONSTER_STATE_PATH:
		//		state_string = "PATH";
		//		break;
		//	case MONSTER_STATE_HUNT:
		//		state_string = "HUNT";
		//		break;
		//	case MONSTER_STATE_TALK:
		//		state_string = "TALK";
		//		break;
		//	default:
		//		state_string = std::to_string(my->monsterState);
		//		//state_string = "Unknown state";
		//		break;
		//	}
		//	
		//	messagePlayer(0, MESSAGE_DEBUG, "uid: %d | ticks: %d | %s, ATK: %d hittime:%d, atktime:%d, (%d|%d), timer:%d", 
		//		my->getUID(), ticks, state_string.c_str(), my->monsterAttack, my->monsterHitTime, MONSTER_ATTACKTIME, devilstate, devilacted, my->monsterSpecialTimer); //Debug message.
		//}

		int linetraceTargetEnemyFlags = LINETRACE_ATK_CHECK_FRIENDLYFIRE;

		/*
		 * Z4C is a coordinator around the existing follower HUNT path. While the
		 * durable owner is on another playable floor, periodically assign the
		 * first Z4B stair segment; intervening ticks continue through the normal
		 * HUNT movement below. Same-floor AI is left completely unchanged.
		 */
		if (my->monsterAllyIndex >= 0
			&& my->monsterAllyIndex < MAXPLAYERS
			&& my->monsterAllyState == ALLY_STATE_DEFAULT
			&& !fearEffect
			&& !disorientedEffect
			&& !rootedEffect
			&& !isIllusionTaunt
			&& !isImmobileTurret)
		{
			const int refreshInterval = std::max(
				1,
				monsterAllyFormations.getFollowerChaseLeaderInterval(
					*my, *myStats));
			const bool refreshRoute =
				myUid % TICKS_PER_SECOND
					== ticks % refreshInterval;
			const AutomatiaFollowerVerticalNavigationStatus verticalStatus =
				updateAutomatiaFollowerVerticalNavigation(
					*my, refreshRoute);
			switch (verticalStatus)
			{
				case AutomatiaFollowerVerticalNavigationStatus::NotPlayerFollower:
				case AutomatiaFollowerVerticalNavigationStatus::SameFloor:
				case AutomatiaFollowerVerticalNavigationStatus::PathInProgress:
					break;
				default:
					return;
			}
		}
		else
		{
			my->followerVerticalNavigationActive = false;
		}

		/*
		 * Z4D continues an already legitimate hostile player target after that
		 * player changes floors. The coordinator parks monsterTarget while floors
		 * differ, assigns only the next ordinary HUNT segment, and consumes the
		 * same authoritative non-player transition used by Z4C.
		 */
		const AutomatiaHostileVerticalNavigationStatus hostileVerticalStatus =
			updateAutomatiaHostileVerticalNavigation(*my, myReflex);
		switch (hostileVerticalStatus)
		{
			case AutomatiaHostileVerticalNavigationStatus::NotHostile:
			case AutomatiaHostileVerticalNavigationStatus::NoTarget:
			case AutomatiaHostileVerticalNavigationStatus::SameFloor:
			case AutomatiaHostileVerticalNavigationStatus::ResumedSameFloor:
			case AutomatiaHostileVerticalNavigationStatus::PathInProgress:
				break;
			default:
				return;
		}

		//Begin state machine
		if ( my->monsterState == MONSTER_STATE_WAIT ) //Begin wait state
		{
			//my->monsterTarget = -1; //TODO: Setting it to -1 = Bug? -1 may not work properly for cases such as: if ( !my->monsterTarget )
			if ( myStats->type == DUCK_SMALL )
			{
				Entity* target = my->monsterTarget != 0
					? uidToEntity(my->monsterTarget)
					: nullptr;
				const real_t targetDX = target ? target->x - my->x : 0.0;
				const real_t targetDY = target ? target->y - my->y : 0.0;
				const bool targetInRange = target
					&& target->playableFloor == my->playableFloor
					&& targetDX * targetDX + targetDY * targetDY < 64.0 * 64.0;
				if ( targetInRange )
				{
					// don't release, try path again
					if ( myReflex )
					{
						my->monsterAcquireAttackTarget(*target, MONSTER_STATE_PATH);
						my->lookAtEntity(*target);
						if ( previousMonsterState != my->monsterState )
						{
							serverUpdateEntitySkill(my, 0);
						}
						return;
					}
				}
				else
				{
					my->monsterReleaseAttackTarget();
				}
			}
			else
			{
				my->monsterReleaseAttackTarget();
			}
			if ( !myStats->getEffectActiveUnchecked(EFF_KNOCKBACK) )
			{
				MONSTER_VELX = 0;
				MONSTER_VELY = 0;
			}
			else
			{
				// do knockback movement
				my->monsterHandleKnockbackVelocity(my->monsterKnockbackTangentDir + PI, weightratio);
				if ( abs(MONSTER_VELX) > 0.01 || abs(MONSTER_VELY) > 0.01 )
				{
					dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
					my->handleKnockbackDamage(*myStats, hit.entity);
				}
			}

			const bool fearActive = myStats->getEffectActiveUnchecked(EFF_FEAR);
			const bool disoriented = myStats->getEffectActiveUnchecked(EFF_DISORIENTED);
			const bool knockbackActive = myStats->getEffectActiveUnchecked(EFF_KNOCKBACK);
			Entity* scaryEntity = nullptr;
			if ( fearActive && my->monsterFearfulOfUid != 0
				&& !disoriented && !knockbackActive && !isIllusionTaunt )
			{
				scaryEntity = uidToEntity(my->monsterFearfulOfUid);
				if ( scaryEntity && scaryEntity->behavior == &actRadiusMagic )
				{
					const real_t fearDeltaX = scaryEntity->x - my->x;
					const real_t fearDeltaY = scaryEntity->y - my->y;
					const real_t fearDistanceSquared = fearDeltaX * fearDeltaX + fearDeltaY * fearDeltaY;
					if ( fearDistanceSquared > 0.0 )
					{
						const real_t fearScale = -0.25 / sqrt(fearDistanceSquared);
						MONSTER_VELX = fearDeltaX * fearScale;
						MONSTER_VELY = fearDeltaY * fearScale;
					}
					else
					{
						MONSTER_VELX = -0.25;
						MONSTER_VELY = 0.0;
					}
					my->lookAtEntity(*scaryEntity);
					clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
				}
			}

			if ( myReflex && !disoriented && !isIllusionTaunt )
			{
				if ( fearActive && my->monsterFearfulOfUid != 0 )
				{
					if ( scaryEntity && scaryEntity->behavior != &actRadiusMagic )
					{
						my->monsterAcquireAttackTarget(*scaryEntity, MONSTER_STATE_PATH);
						my->lookAtEntity(*scaryEntity);
						if ( previousMonsterState != my->monsterState )
						{
							serverUpdateEntitySkill(my, 0);
						}
						return;
					}
			}

			const auto myPlayableFloor = my->playableFloor;
			const auto myMonsterType = myStats->type;
			const bool activeWorldInstance = worldState.activeInstance();
			const bool myHasPlayerLeader = my->monsterAllyGetPlayerLeader() != nullptr;
			const Entity* resolvedNoisemaker = my->monsterLastDistractedByNoisemaker > 0
				? uidToEntity(my->monsterLastDistractedByNoisemaker)
				: nullptr;
			const bool myHasPlayerOwner = myHasPlayerLeader
				|| achievementObserver.checkUidIsFromPlayer(myStats->leader_uid) >= 0;
			const bool ignoresLightForInvisible = (myMonsterType >= LICH && myMonsterType < KOBOLD)
				|| myMonsterType == LICH_FIRE || myMonsterType == LICH_ICE
				|| myMonsterType == SHADOW || myMonsterType == MONSTER_ADORCISED_WEAPON;
			const bool hasEnhancedLight = myMonsterType == SENTRYBOT || myMonsterType == SPELLBOT;
			const bool seesInvisibleInLineTrace = (myMonsterType >= LICH && myMonsterType < KOBOLD)
				|| myMonsterType == LICH_FIRE || myMonsterType == LICH_ICE || myMonsterType == SHADOW;
			const bool isSpiritWeapon = myMonsterType == MONSTER_ADORCISED_WEAPON
				&& myStats->hasAttribute("spirit_weapon");
			const real_t baseVisionRange = sightranges[myMonsterType];
			const real_t baseVisionRangeSquared = baseVisionRange * baseVisionRange;
			const bool hasExpandedTargetVision = baseVisionRange < 96.0;
			const real_t maximumTargetVisionRangeSquared = hasExpandedTargetVision
				? 96.0 * 96.0
				: baseVisionRangeSquared;
			const real_t touchRangeSquared = TOUCHRANGE * TOUCHRANGE;
			const real_t monsterX = my->x;
			const real_t monsterY = my->y;

			for ( node2 = map.creatures->first; node2 != nullptr; node2 = node2->next ) //So my concern is that this never explicitly checks for actMonster or actPlayer, instead it relies on there being stats. Now, only monsters and players have stats, so that's not a problem, except...actPlayerLimb can still return a stat from getStat()! D: Meh, if you can find the player's hand, you can find the actual player too, so it shouldn't be an issue.
			{
				entity = (Entity*)node2->element;
				const bool entityIsPlayer = entity->behavior == &actPlayer;
				const int entityPlayerIndex = entityIsPlayer ? entity->skill[2] : -1;
				Player* entityPlayer = entityIsPlayer ? players[entityPlayerIndex] : nullptr;
				if ( entity == my
					|| entity->playableFloor != myPlayableFloor
					|| (entityIsPlayer
						&& activeWorldInstance
						&& !worldState.playerSharesActiveInstance(entityPlayerIndex))
					|| entity->flags[PASSABLE] )
				{
					continue;
				}
				const double deltaX = monsterX - entity->x;
				const double deltaY = monsterY - entity->y;
				const double targetDistanceSquared = deltaX * deltaX + deltaY * deltaY;
				if ( (hasExpandedTargetVision
						&& targetDistanceSquared > maximumTargetVisionRangeSquared)
					|| entity->isInertMimic() )
				{
					continue;
				}
				hitstats = entity->getStats();
				if ( hitstats != nullptr )
				{
					const Uint32 entityUid = entity->getUID();
					if ( (ringconflict || my->monsterTarget == entityUid || my->checkEnemy(entity, myStats, hitstats)) )
					{
							real_t monsterVisionRange = baseVisionRange;
							if ( hitstats->type == DUMMYBOT || hitstats->type == HOLOGRAM )
							{
								monsterVisionRange = std::max(monsterVisionRange, 96.0);
							}
							if ( entityIsPlayer && entityPlayer->mechanics.ensemblePlaying >= 0 )
							{
								monsterVisionRange = std::max(monsterVisionRange, 5 * 16.0);
							}

							const real_t monsterVisionRangeSquared = monsterVisionRange == baseVisionRange
								? baseVisionRangeSquared : monsterVisionRange * monsterVisionRange;
							if ( targetDistanceSquared > monsterVisionRangeSquared )
							{
								continue;
							}
							// Touch-range targets bypass lighting rejection, so avoid the
							// expensive query when it cannot affect acceptance.
							const bool targetOutsideTouchRange = targetDistanceSquared > touchRangeSquared;
							int light = targetOutsideTouchRange
								? entity->entityLightAfterReductions(*hitstats, my, myStats, resolvedNoisemaker)
								: 1;
							if ( ignoresLightForInvisible )
							{
								//See invisible.
								light = 1000;
							}
							else if ( hasEnhancedLight )
							{
								light += 150;
							}
							if ( targetOutsideTouchRange
								&& (light <= 0 || targetDistanceSquared > static_cast<double>(light) * light) )
							{
								if ( !(myStats->leader_uid == entityUid)
									&& !(hitstats->leader_uid == myUid)
									&& !(myHasPlayerOwner && entityIsPlayer) )
								{
									tangent = atan2( entity->y - monsterY, entity->x - monsterX );
									if ( !levitating )
									{
										lineTrace(my, monsterX, monsterY, tangent, monsterVisionRange, 0, true);
									}
									else
									{
										lineTrace(my, monsterX, monsterY, tangent, monsterVisionRange, 0, false);
									}
									if ( hit.entity == entity )
									{
										if ( entityIsPlayer && entity->isInvisible(hitstats) )
										{
										const real_t velocitySquared = entity->vel_x * entity->vel_x + entity->vel_y * entity->vel_y;
										if ( velocitySquared > 0.05 * 0.05 )
											{
												entityPlayer->mechanics.updateSustainedSpellEvent(SPELL_INVISIBILITY, 1.0, 1.0, my);
											}
										}
										if ( local_rng.rand() % 100 == 0 )
										{
							if ( entityIsPlayer && entityPlayer->mechanics.allowedRaiseStealthAgainstEntity(*my) )
											{
												entity->increaseSkill(PRO_STEALTH);
																																												entityPlayer->mechanics.enemyRaisedStealthAgainst[myUid]++;
											}
										}
									}
								}
								continue;
							}
							tangent = atan2( entity->y - monsterY, entity->x - monsterX );
							dir = my->yaw - tangent;
							while ( dir >= PI )
							{
								dir -= PI * 2;
							}
							while ( dir < -PI )
							{
								dir += PI * 2;
							}
							bool visiontest = false;
							if ( isSpiritWeapon )
							{
								visiontest = true;
							}
							else if ( hitstats->type == DUMMYBOT || hitstats->type == HOLOGRAM || hasEnhancedLight
								|| (ringConflictHolder && ringConflictHolder == entity) )
							{
								if ( dir >= -13 * PI / 16 && dir <= 13 * PI / 16 )
								{
									visiontest = true;
								}
							}
							else if ( myStats->type != SPIDER )
							{
								if ( dir >= -7 * PI / 16 && dir <= 7 * PI / 16 )
								{
									visiontest = true;
								}
							}
							else
							{
								if ( dir >= -13 * PI / 16 && dir <= 13 * PI / 16 )
								{
									visiontest = true;
								}
							}

							if ( visiontest )   // vision cone
							{
								if ( seesInvisibleInLineTrace )
								{
									//See invisible
									lineTrace(my, monsterX, monsterY, tangent, monsterVisionRange, 0, false);
								}
								else
								{
									lineTrace(my, monsterX, monsterY, tangent, monsterVisionRange, LINETRACE_IGNORE_ENTITIES | linetraceTargetEnemyFlags, false);
								}
								if ( !hit.entity )
								{
									lineTrace(my, monsterX, monsterY, tangent, TOUCHRANGE, linetraceTargetEnemyFlags, false);
								}
								if ( hit.entity == entity )
								{
									// charge state
									Entity* attackTarget = hit.entity;
									my->monsterAcquireAttackTarget(*attackTarget, MONSTER_STATE_ATTACK);

									if ( MONSTER_SOUND == nullptr )
									{
										if ( myStats->type != MINOTAUR )
										{
											if ( myStats->type == SENTRYBOT || myStats->type == SPELLBOT )
											{
												sentrybotPickSpotNoise(my, myStats);
											}
											else
											{
												MONSTER_SOUND = playSoundEntity(my, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128);
											}
										}
										else
										{
											int c;
											for ( c = 0; c < MAXPLAYERS; ++c )
											{
												if ( c == 0 )
												{
													MONSTER_SOUND = playSoundPlayer( c, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128 );
												}
												else
												{
													playSoundPlayer( c, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128 );
												}
											}
										}
									}

									if ( entity != nullptr )
									{
									if ( entityIsPlayer && myStats->type != DUMMYBOT )
									{
										assailant[entityPlayerIndex] = true;  // as long as this is active, combat music doesn't turn off
										assailantTimer[entityPlayerIndex] = COMBAT_MUSIC_COOLDOWN;
										}
									}

									// alert other monsters of this enemy's presence //TODO: Refactor into its own function.
					for ( node = map.creatures->first; node != nullptr; node = node->next )
					{
						entity = (Entity*)node->element;
						const auto entityBehavior = entity->behavior;
						if ( entityBehavior == &actMonster && entity != my )
										{
											Stat* buddystats = entity->getStats();
											if ( buddystats != nullptr )
											{
								if ( entity->checkFriend(my, buddystats, myStats) )
								{
									if ( entity->monsterState == MONSTER_STATE_WAIT )   // monster is waiting
									{
										if ( !entity->checkFriend(attackTarget, buddystats, hitstats) )
														{
																tangent = atan2( entity->y - monsterY, entity->x - monsterX );
																lineTrace(my, monsterX, monsterY, tangent, monsterVisionRange, linetraceTargetEnemyFlags, false);
															if ( hit.entity == entity )
															{
																entity->monsterAcquireAttackTarget(*attackTarget, MONSTER_STATE_PATH);
															}
														}
													}
												}
											}
										}
									}
									break;
								}
							}
						}
					}
				}
			}

			// minotaurs and liches chase players relentlessly.
			if (myReflex)
			{
				bool chasesPlayersRelentlessly = myStats->type == MINOTAUR
					|| myStats->type == LICH 
					|| myStats->type == LICH_FIRE 
					|| myStats->type == LICH_ICE 
					|| (myStats->type == CREATURE_IMP && strstr(map.name, "Boss") && !my->monsterAllyGetPlayerLeader())
					|| (myStats->type == AUTOMATON && strstr(myStats->name, "corrupted automaton"));
				if ( !chasesPlayersRelentlessly
					&& myStats->type == SHADOW
					&& !strncmp(map.name, "Hell Boss", 9) )
				{
					if ( Entity* parent = uidToEntity(my->parent) )
					{
						chasesPlayersRelentlessly = parent->getRace() == DEVIL;
					}
				}
				if ( chasesPlayersRelentlessly )
				{
					double distToPlayerSquared = 0;
					int c, playerToChase = -1;
					const MapInstance* activeInstance = worldState.activeInstance();
					const int myTileX = static_cast<int>(floor(my->x / 16));
					const int myTileY = static_cast<int>(floor(my->y / 16));
					for (c = 0; c < MAXPLAYERS; c++)
					{
						Entity* playerEntity = players[c] ? players[c]->entity : nullptr;
						if ( playerEntity
							&& (!activeInstance
								|| worldState.playerSharesActiveInstance(c))
							&& playerEntity->playableFloor == my->playableFloor
							&& my->checkEnemy(playerEntity, myStats, stats[c]))
						{
							const double dx = my->x - playerEntity->x;
							const double dy = my->y - playerEntity->y;
							const double candidateDistanceSquared = dx * dx + dy * dy;
							if ( distToPlayerSquared > 0
								&& candidateDistanceSquared >= distToPlayerSquared )
							{
								continue;
							}
							if ( !generatePathExists(myTileX, myTileY,
								(int)floor(playerEntity->x / 16), (int)floor(playerEntity->y / 16), my, playerEntity,
								GeneratePathTypes::GENERATE_PATH_BOSS_TRACKING_IDLE) )
							{
								continue;
							}
							if (!distToPlayerSquared)
							{
								distToPlayerSquared = candidateDistanceSquared;
								playerToChase = c;
							}
							else
							{
								if (candidateDistanceSquared < distToPlayerSquared)
								{
									distToPlayerSquared = candidateDistanceSquared;
									playerToChase = c;
								}
							}
						}
					}
					if ( playerToChase >= 0 && players[playerToChase] && players[playerToChase]->entity )
					{
						if ( myStats->type == SHADOW )
						{
							my->monsterAcquireAttackTarget(*players[playerToChase]->entity, MONSTER_STATE_ATTACK);
						}
						else
						{
							my->monsterAcquireAttackTarget(*players[playerToChase]->entity, MONSTER_STATE_PATH);
						}
						if ( previousMonsterState != my->monsterState )
						{
							serverUpdateEntitySkill(my, 0);
						}
						return;
					}
				}
				else if ( myStats->type == SHADOW && my->monsterTarget && my->monsterState != MONSTER_STATE_ATTACK )
				{
					//Fix shadow state.
					my->monsterState = MONSTER_STATE_PATH;
					//my->monsterTargetX = my->monsterTarget.x;
					//my->monsterTargetY = my->monsterTarget.y;
					serverUpdateEntitySkill(my, 0); //Update monster state because it changed.
					return;
				}
			}

			const bool monsterFearActive = myStats->getEffectActiveUnchecked(EFF_FEAR);
			const bool monsterDisoriented = myStats->getEffectActiveUnchecked(EFF_DISORIENTED);
			const bool monsterRooted = myStats->getEffectActiveUnchecked(EFF_ROOTED);

			// follow the leader :)
			if ( myStats->leader_uid != 0
				&& my->monsterAllyState == ALLY_STATE_DEFAULT 
				&& !monsterFearActive
				&& !monsterDisoriented
				&& !monsterRooted
				&& !isIllusionTaunt
				&& !isImmobileTurret
				&& myUid % TICKS_PER_SECOND == ticks % monsterAllyFormations.getFollowerChaseLeaderInterval(*my, *myStats)
				 )
			{
				Entity* leader = uidToEntity(myStats->leader_uid);
				if ( leader )
				{
					Uint32 leaderUid = leader->getUID();

					if ( leader && leader->behavior == &actPlayer && players[leader->skill[2]]->ghost.isActive() && players[leader->skill[2]]->ghost.isSpiritGhost() )
					{
						leader = players[leader->skill[2]]->ghost.my;
					}
					const real_t leaderX = leader->x;
					const real_t leaderY = leader->y;

					real_t followx = leaderX;
					real_t followy = leaderY;

					int followDist = WAIT_FOLLOWDIST;
					const bool isSpecialAllyFollower = myStats->type == GYROBOT || myStats->type == DUCK_SMALL
						|| (myStats->type == MOTH_SMALL && myStats->hasAttribute("fire_sprite"));
					if ( isSpecialAllyFollower )
					{
						if ( myStats->type == MOTH_SMALL || myStats->type == DUCK_SMALL )
						{
							followDist /= 2;
						}

						// follow ahead of the leader.
						real_t startx = leaderX;
						real_t starty = leaderY;
						// draw line from the leaders direction until we hit a wall or 48 dist
						real_t previousx = startx;
						real_t previousy = starty;
						int lastCheckedTile = 0;
						bool haveCheckedTile = false;
						const real_t leaderYawCos = cos(leader->yaw);
						const real_t leaderYawSin = sin(leader->yaw);
						const bool useAuthoredLayerStack =
							map.playableFloorUsesAuthoredLayerStack(my->playableFloor);
						const Sint32* followerFloorTiles = useAuthoredLayerStack
							? map.tiles
							: map.tilesForPlayableFloor(my->playableFloor);
						const int followerObstacleLayer = OBSTACLELAYER
							+ (useAuthoredLayerStack ? my->playableFloor : 0);
						const bool followerObstacleLayerValid =
							followerObstacleLayer >= 0
							&& followerObstacleLayer < MAPLAYERS;
						const int followerColumnStride =
							static_cast<int>(map.height) * MAPLAYERS;
						for ( int iterations = 0; iterations < 20; ++iterations)
						{
							startx += 4 * leaderYawCos;
							starty += 4 * leaderYawSin;

							int mapx = (static_cast<int>(startx) >> 4);
							int mapy = (static_cast<int>(starty) >> 4);
							const Sint32 obstacleTile =
								mapx < 0 || mapy < 0
								|| mapx >= static_cast<int>(map.width)
								|| mapy >= static_cast<int>(map.height)
								|| !followerFloorTiles
								|| !followerObstacleLayerValid
								? 0
								: followerFloorTiles[
									followerObstacleLayer
									+ mapy * MAPLAYERS
									+ mapx * followerColumnStride];
							if ( !obstacleTile )
							{
								bool foundObstacle = false;
								const int checkedTile = mapx + mapy * 10000;
								// The sample advances along a straight line, so tile
								// coordinates are monotonic and only the immediately
								// preceding sample can be the same tile.
								if ( !haveCheckedTile || checkedTile != lastCheckedTile )
								{
									haveCheckedTile = true;
									lastCheckedTile = checkedTile;
									if ( checkObstacle((mapx << 4) + 8, (mapy << 4) + 8, my, leader) )
									{
										foundObstacle = true;
									}
								}
								if ( foundObstacle )
								{
									break;
								}

								// store the last known good coordinate
								previousx = startx;
								previousy = starty;
							}
							else
							{
								// hit a wall.
								break;
							}
							const real_t leaderDx = leaderX - previousx;
							const real_t leaderDy = leaderY - previousy;
							if ( leaderDx * leaderDx + leaderDy * leaderDy > static_cast<real_t>(followDist) * followDist )
							{
								break;
							}
						}
						followx = previousx;
						followy = previousy;
						// createParticleFollowerCommand(previousx, previousy, 0, 174); debug particle
					}
						const real_t followDistSquared = static_cast<real_t>(followDist) * followDist;
						const real_t followDx = my->x - followx;
						const real_t followDy = my->y - followy;
						const real_t followDistanceSquared = followDx * followDx + followDy * followDy;

					if ( followDistanceSquared > followDistSquared )
					{
						bool doFollow = true;
						if ( my->monsterTarget != 0 )
						{
							doFollow = my->isFollowerFreeToPathToPlayer(myStats);
						}

						if ( doFollow )
						{
							my->monsterReleaseAttackTarget();
							std::pair<int, int> followPos;
							if ( isSpecialAllyFollower )
							{
								if ( my->monsterSetPathToLocation(static_cast<int>(followx) / 16, static_cast<int>(followy) / 16, 0,
									GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW) )
								{
									// try closest first
									my->monsterState = MONSTER_STATE_HUNT; // hunt state
								}
							}
							else if ( monsterAllyFormations.getFollowLocation(myUid, leaderUid, followPos) )
							{
								if ( my->monsterSetPathToLocation(followPos.first, followPos.second, 1,
									GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW) )
								{
									my->monsterState = MONSTER_STATE_HUNT; // hunt state
								}
							}
							if ( previousMonsterState != my->monsterState )
							{
								serverUpdateEntitySkill(my, 0);
								if ( my->monsterAllyIndex > 0 && my->monsterAllyIndex < MAXPLAYERS )
								{
									serverUpdateEntitySkill(my, 1); // update monsterTarget for player leaders.
								}
							}
							return;
						}
					}
					else if ( !isSpecialAllyFollower )
					{
						tangent = atan2( leaderY - my->y, leaderX - my->x );
						bool oldPassable = leader->flags[PASSABLE]; // hack for ghosts
						leader->flags[PASSABLE] = false;
						lineTrace(my, my->x, my->y, tangent, sightranges[myStats->type], 0, true);
						leader->flags[PASSABLE] = oldPassable;
						if ( hit.entity != leader )
						{
							bool doFollow = true;
							if ( my->monsterTarget != 0 )
							{
								doFollow = my->isFollowerFreeToPathToPlayer(myStats);
							}
							if ( doFollow )
							{
								my->monsterReleaseAttackTarget();
								std::pair<int, int> followPos;
								if ( monsterAllyFormations.getFollowLocation(myUid, leaderUid, followPos) )
								{
									if ( my->monsterSetPathToLocation(followPos.first, followPos.second, 1,
										GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW) )
									{
										my->monsterState = MONSTER_STATE_HUNT; // hunt state
									}
									if ( previousMonsterState != my->monsterState )
									{
										serverUpdateEntitySkill(my, 0);
										if ( my->monsterAllyIndex > 0 && my->monsterAllyIndex < MAXPLAYERS )
										{
											serverUpdateEntitySkill(my, 1); // update monsterTarget for player leaders.
										}
									}
								}
								return;
							}
						}
					}
				}
			}

			// look
			my->monsterLookTime++;
			if ( my->monsterLookTime >= 120 
				&& myStats->type != LICH 
				&& myStats->type != DEVIL
				&& myStats->type != LICH_FIRE
				&& myStats->type != LICH_ICE )
			{
				my->monsterLookTime = 0;
				my->monsterMoveTime--;
				const bool monsterLookFeared = myStats->getEffectActiveUnchecked(EFF_FEAR);
				const bool hasPlayerLeader = my->monsterAllyGetPlayerLeader() != nullptr;
				if ( myStats->type != GHOUL && (myStats->type != SPIDER || hasPlayerLeader)
					&& !monsterLookFeared && !isIllusionTaunt )
				{
					if ( isImmobileTurret )
					{
						if ( abs(my->monsterSentrybotLookDir) > 0.001 )
						{
							my->monsterLookDir = my->monsterSentrybotLookDir + (-30 + local_rng.rand() % 61) * PI / 180;
						}
						else
						{
							my->monsterLookDir = (local_rng.rand() % 360) * PI / 180;
						}
					}
					else if ( myStats->type == MIMIC )
					{
						my->monsterLookDir = 90 * (local_rng.rand() % 4) * PI / 180;
					}
					else
					{
						my->monsterLookDir = (local_rng.rand() % 360) * PI / 180;
					}
				}
				if ( !monsterLookFeared
					&& my->monsterTarget == 0 
					&& my->monsterState == MONSTER_STATE_WAIT 
					&& (hasPlayerLeader
						|| achievementObserver.checkUidIsFromPlayer(myStats->leader_uid) >= 0
						|| isSpiritWeapon) )
				{
					// allies should try intelligently scan for enemies in radius.
					if ( isImmobileTurret && myStats->LVL < 5 )
					{
						// don't scan cause dumb robot.
					}
					else
					{
						real_t dist = sightranges[myStats->type];
						if ( isSpiritWeapon )
						{
							dist = 40;
						}
						const real_t sightRangeSquared = sightranges[myStats->type] * sightranges[myStats->type];
						real_t distanceSquared = dist * dist;
						for ( node = map.creatures->first; node != nullptr; node = node->next )
						{
							Entity* target = (Entity*)node->element;
							if ( target->behavior == &actMonster )
							{
								Stat* targetStats = target->getStats();
								if ( targetStats && my->checkEnemy(target, myStats, targetStats) )
								{
									const real_t oldDistanceSquared = distanceSquared;
									const real_t dx = my->x - target->x;
									const real_t dy = my->y - target->y;
									distanceSquared = dx * dx + dy * dy;
									if ( distanceSquared < sightRangeSquared && distanceSquared <= oldDistanceSquared )
									{
										double tangent = atan2(target->y - my->y, target->x - my->x);
										lineTrace(my, my->x, my->y, tangent, sightranges[myStats->type], linetraceTargetEnemyFlags, false);
										if ( hit.entity == target )
										{
											//my->monsterLookTime = 1;
											//my->monsterMoveTime = local_rng.rand() % 10 + 1;
											my->monsterLookDir = tangent;
										if ( isImmobileTurret )
											{
												if ( myStats->LVL >= 10 )
												{
													my->monsterHitTime = HITRATE * 2 - 20;
												}
											}
											break;
									}
								}
								}
							}
						}
					}
				}
				if ( local_rng.rand() % 3 == 0 && !isIllusionTaunt )
				{
					if ( !MONSTER_SOUND )
					{
						if ( myStats->type != MINOTAUR )
						{
							if ( (local_rng.rand() % 3 == 0 && !hasPlayerLeader) || (hasPlayerLeader && local_rng.rand() % 8 == 0) || myStats->type == DUMMYBOT )
							{
								// idle sounds. if player follower, reduce noise frequency by 66%.
								bool doIdleSound = true;
#ifdef USE_FMOD
								if ( myStats->type == KOBOLD )
								{
									doIdleSound = local_rng.rand() % 2 == 0;
									for ( node_t* node = map.creatures->first; node && doIdleSound; node = node->next )
									{
										Entity* entity = (Entity*)node->element;
										if ( entity->behavior == &actMonster && entity->skill[19] == MONSTER_IDLESND ) // skill 19 is monster idle snd
										{
											if ( Stat* stats = entity->getStats() )
											{
												if ( stats->monster_sound )
												{
													bool playing;
													stats->monster_sound->isPlaying(&playing);
													if ( playing )
													{
														doIdleSound = false;
														break;
													}
												}
											}
										}
									}
								}
#endif
								if ( doIdleSound )
								{
									MONSTER_SOUND = playSoundEntity(my, MONSTER_IDLESND + (local_rng.rand() % MONSTER_IDLEVAR), 128);
								}
							}
						}
						else
						{
							int c;
							for ( c = 0; c < MAXPLAYERS; c++ )
							{
								if ( c == 0 )
								{
									MONSTER_SOUND = playSoundPlayer( c, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128 );
								}
								else
								{
									playSoundPlayer( c, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128 );
								}
							}
						}
					}
				}
			}
			if ( my->monsterMoveTime == 0 
				&& (myStats->leader_uid == 0 || uidToEntity(myStats->leader_uid) == NULL || my->monsterAllyState == ALLY_STATE_DEFEND)
				&& !monsterFearActive
				&& !monsterDisoriented
				&& !monsterRooted
				&& !isIllusionTaunt
				&& !isImmobileTurret
				&& myStats->type != DEVIL )
			{
				possibleCoordinates.clear();
				my->monsterMoveTime = local_rng.rand() % 30;
				if ( myStats->type == MIMIC || myStats->type == BAT_SMALL )
				{
					my->monsterMoveTime = 2 + local_rng.rand() % 4;
				}
				int goodspots = 0;
					const int centerX = static_cast<int>(floor(my->x / 16)); // grab the coordinates in small form.
					const int centerY = static_cast<int>(floor(my->y / 16)); // grab the coordinates in small form.

				int searchLimitX = (map.width / 2);
				int searchLimitY = (map.height / 2);
				if ( myStats->type == MIMIC )
				{
					searchLimitX = 5;
					searchLimitY = 5;
				}
				else if ( myStats->type == BAT_SMALL )
				{
					searchLimitX = 7;
					searchLimitY = 7;
				}
				else if ( !strcmp(map.name, "Citadel") )
				{
					searchLimitX = 7;
					searchLimitY = 7;
				}
				int lowerX = std::max<int>(0, centerX - searchLimitX); // assigned upper/lower x coords from entity start position.
				int upperX = std::min<int>(centerX + searchLimitX, map.width);

				int lowerY = std::max<int>(0, centerY - searchLimitY); // assigned upper/lower y coords from entity start position.
				int upperY = std::min<int>(centerY + searchLimitY, map.height);
				//messagePlayer(0, "my x: %d, my y: %d, rangex: (%d-%d), rangey: (%d-%d)", centerX, centerY, lowerX, upperX, lowerY, upperY);
				const bool searchWithinLocalBounds = myStats->type != SHOPKEEPER
					&& !my->monsterCanTradeWith(-1)
					&& (myStats->MISC_FLAGS[STAT_FLAG_NPC] == 0
						&& my->monsterAllyState == ALLY_STATE_DEFAULT);
				const std::size_t maxCandidateCount = searchWithinLocalBounds
					? static_cast<std::size_t>(upperX - lowerX)
						* static_cast<std::size_t>(upperY - lowerY)
					: static_cast<std::size_t>(map.width)
						* static_cast<std::size_t>(map.height);
				if ( possibleCoordinates.capacity() < maxCandidateCount )
				{
					possibleCoordinates.reserve(maxCandidateCount);
				}
				if ( searchWithinLocalBounds )
				{
					for ( x = lowerX; x < upperX; x++ )
					{
						const long worldX = x << 4;
						for ( y = lowerY; y < upperY; y++ )
						{
							if ( !checkObstacle(worldX, y << 4, my, NULL) )
							{
								goodspots++;
								possibleCoordinates.emplace_back(x, y);
							}
						}
					}
				}
				else
				{
					for ( x = 0; x < map.width; x++ )
					{
						const long worldX = x << 4;
						for ( y = 0; y < map.height; y++ )
						{
							const long worldY = y << 4;
							if ( worldX >= my->monsterPathBoundaryXStart && worldX <= my->monsterPathBoundaryXEnd
								&& worldY >= my->monsterPathBoundaryYStart && worldY <= my->monsterPathBoundaryYEnd )
								if ( !checkObstacle(worldX, worldY, my, NULL) )
								{
									goodspots++;
									possibleCoordinates.emplace_back(x, y);
								}
						}
					}
				}
				if ( goodspots )
				{
					int chosenspot = local_rng.rand() % goodspots;
					x = possibleCoordinates[chosenspot].first;
					y = possibleCoordinates[chosenspot].second;
					//messagePlayer(0, "Chose distance: %.1fpercent", 100 * (sqrt(pow(my->x / 16 - (x), 2) + pow(my->y / 16 - (y), 2))) / sqrt(pow(map.height, 2) + pow(map.width, 2)));
					/*for ( x = 0; x < map.width; x++ )
					{
						for ( y = 0; y < map.height; y++ )
						{
							if ( !checkObstacle(x << 4, y << 4, my, NULL) )
							{
								if ( currentspot == chosenspot )
								{
									foundit = true;
									break;
								}
								else
								{
									currentspot++;
								}
							}
						}
						if ( foundit )
						{
							break;
						}
					}*/
					path = generatePath( centerX, centerY, x, y, my, NULL,
						GeneratePathTypes::GENERATE_PATH_IDLE_WALK);
					if ( my->children.first != NULL )
					{
						list_RemoveNode(my->children.first);
					}
					node = list_AddNodeFirst(&my->children);
					node->element = path;
					node->deconstructor = &listDeconstructor;
					my->monsterState = MONSTER_STATE_HUNT; // hunt state
				}
			}

			// rotate monster
			dir = my->monsterRotate();

			if ( myStats->type == SHADOW && (my->monsterTarget == 0 || !uidToEntity(my->monsterTarget)) && my->monsterSpecialTimer == 0 && my->monsterSpecialState == 0 && ticks%500 == 0 && local_rng.rand()%5 == 0 )
			{
				//Random chance for a shadow to teleport around the map if it has nothing better to do.
				//messagePlayer(0, "Shadow idle telepotty.");
				my->monsterSpecialState = SHADOW_TELEPORT_ONLY;
				my->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SHADOW_PASIVE_TELEPORT;
				my->shadowTeleportToTarget(nullptr, 3); // teleport in closer range
				my->monsterState = MONSTER_STATE_WAIT;
			}
		} //End wait state
		else if ( my->monsterState == MONSTER_STATE_ATTACK ) //Begin charge state
		{
			entity = uidToEntity(my->monsterTarget);
			if ( entity && entity->isInertMimic() )
			{
				entity = nullptr;
				my->monsterReleaseAttackTarget();
			}
			if ( entity == nullptr )
			{
				my->monsterState = MONSTER_STATE_WAIT;
				if ( previousMonsterState != my->monsterState )
				{
					serverUpdateEntitySkill(my, 0);
					if ( my->monsterAllyIndex > 0 && my->monsterAllyIndex < MAXPLAYERS )
					{
						serverUpdateEntitySkill(my, 1); // update monsterTarget for player leaders.
					}
				}
				if ( myStats->type == SHADOW )
				{
					//messagePlayer(0, "DEBUG: Shadow lost entity.");
					my->monsterReleaseAttackTarget(true);
					my->monsterState = MONSTER_STATE_WAIT;
					serverUpdateEntitySkill(my, 0); //Update state.
				}
				return;
			}
			const auto attackTargetBehavior = entity->behavior;
			const int attackTargetPlayerIndex = entity->skill[2];
			Player* attackTargetPlayer = attackTargetBehavior == &actPlayer
				? players[attackTargetPlayerIndex] : nullptr;
			const Uint32 attackTargetUid = entity->getUID();
			const Uint32 attackMonsterUid = myUid;
			if ( attackTargetBehavior == &actPlayer && myStats->type != DUMMYBOT )
			{
				assailant[attackTargetPlayerIndex] = true;  // as long as this is active, combat music doesn't turn off
				assailantTimer[attackTargetPlayerIndex] = COMBAT_MUSIC_COOLDOWN;
			}
			my->monsterTargetX = entity->x;
			my->monsterTargetY = entity->y;
			hitstats = entity->getStats();

			if ( myStats->type == SHOPKEEPER && strncmp(map.name, "Mages Guild", 11) )
			{
				// shopkeepers hold a grudge against players
				for ( int c = 0; c < MAXPLAYERS; ++c )
				{
					if ( players[c] && players[c]->entity )
					{
						if ( my->monsterTarget == attackTargetUid )
						{
							ShopkeeperPlayerHostility.updateShopkeeperActMonster(*my, *myStats, ringconflict);
							break;
						}
					}
				}
			}

			if ( myStats->type != DEVIL )
			{
			const bool monsterFeared = myStats->getEffectActiveUnchecked(EFF_FEAR);
				const real_t targetDeltaX = my->x - entity->x;
				const real_t targetDeltaY = my->y - entity->y;
				double targetDistanceSquared = targetDeltaX * targetDeltaX
					+ targetDeltaY * targetDeltaY;

				real_t monsterVisionRange = sightranges[myStats->type];
				if ( hitstats && (hitstats->type == DUMMYBOT || hitstats->type == HOLOGRAM) )
				{
					monsterVisionRange = std::max(monsterVisionRange, 96.0);
				}
				if ( attackTargetBehavior == &actPlayer && attackTargetPlayer->mechanics.ensemblePlaying >= 0 )
				{
					monsterVisionRange = std::max(monsterVisionRange, 5 * 16.0);
				}
				if ( monsterFeared )
				{
					targetDistanceSquared = 0.0; // so we can always see our scary target.
				}

				if ( targetDistanceSquared > monsterVisionRange * monsterVisionRange )
				{
					// if target has left my sight, decide whether or not to path or retreat (stay put).
					if ( my->shouldRetreat(*myStats) && !monsterFeared )
					{
						my->monsterMoveTime = 0;
						my->monsterState = MONSTER_STATE_WAIT; // wait state
					}
					else
					{
						my->monsterState = MONSTER_STATE_PATH; // path state
					}
				}
				else
				{
					// Touch-range targets bypass lighting rejection, so avoid the
					// expensive query when it cannot affect acceptance.
					const bool targetOutsideTouchRange = targetDistanceSquared > TOUCHRANGE * TOUCHRANGE;
					int light = targetOutsideTouchRange
						? entity->entityLightAfterReductions(*hitstats, my, myStats)
						: 1;
					if ( (myStats->type >= LICH && myStats->type < KOBOLD) || myStats->type == LICH_FIRE || myStats->type == LICH_ICE
						|| myStats->type == SHADOW || myStats->type == MONSTER_ADORCISED_WEAPON )
					{
						//See invisible.
						light = 1000;
					}
					else if ( myStats->type == SENTRYBOT || myStats->type == SPELLBOT )
					{
						light += 150;
					}
					if ( targetOutsideTouchRange
						&& (light <= 0 || targetDistanceSquared > static_cast<double>(light) * light) && myReflex )
					{
						if ( !(myStats->leader_uid == attackTargetUid)
							&& !(hitstats->leader_uid == attackMonsterUid)
						&& !((my->monsterAllyGetPlayerLeader() || achievementObserver.checkUidIsFromPlayer(myStats->leader_uid) >= 0) && attackTargetBehavior == &actPlayer) )
						{
							tangent = atan2( my->monsterTargetY - my->y, my->monsterTargetX - my->x );
							if ( !levitating )
							{
								lineTrace(my, my->x, my->y, tangent, monsterVisionRange, 0, true);
							}
							else
							{
								lineTrace(my, my->x, my->y, tangent, monsterVisionRange, 0, false);
							}
							if ( hit.entity == entity )
							{	
								if ( attackTargetBehavior == &actPlayer && entity->isInvisible(hitstats) )
								{
										const real_t velocitySquared = entity->vel_x * entity->vel_x + entity->vel_y * entity->vel_y;
										if ( velocitySquared > 0.05 * 0.05 )
									{
										attackTargetPlayer->mechanics.updateSustainedSpellEvent(SPELL_INVISIBILITY, 1.0, 1.0, my);
									}
								}
								if ( local_rng.rand() % 100 == 0 )
								{
									if ( attackTargetBehavior == &actPlayer && attackTargetPlayer->mechanics.allowedRaiseStealthAgainstEntity(*my) )
									{
										entity->increaseSkill(PRO_STEALTH);
										attackTargetPlayer->mechanics.enemyRaisedStealthAgainst[attackMonsterUid]++;
									}
								}
							}
						}
						// if target is within sight range but light level is too low and out of melee range.
						// decide whether or not to path or retreat (stay put).
						if ( my->shouldRetreat(*myStats) && !monsterFeared )
						{
							my->monsterMoveTime = 0;
							my->monsterState = MONSTER_STATE_WAIT; // wait state
						}
						else
						{
							my->monsterState = MONSTER_STATE_PATH; // path state
						}
					}
					else
					{
						if ( monsterFeared )
						{
							myReflex = false; // don't determine if you lost sight of the scary monster.
						}

						if ( myReflex )
						{
							tangent = atan2( my->monsterTargetY - my->y, my->monsterTargetX - my->x );

							if ( myStats->MISC_FLAGS[STAT_FLAG_MONSTER_CAST_INVENTORY_SPELLBOOKS] > 0 && !hasrangedweapon )
							{
								if ( local_rng.rand() % 10 == 0 )
								{
									node_t* node = itemNodeInInventory(myStats, -1, SPELLBOOK);
									if ( node != nullptr )
									{
										bool swapped = swapMonsterWeaponWithInventoryItem(my, myStats, node, true, true);
										if ( swapped )
										{
											my->monsterSpecialState = MONSTER_SPELLCAST_GENERIC;
											int timer = (myStats->MISC_FLAGS[STAT_FLAG_MONSTER_CAST_INVENTORY_SPELLBOOKS] >> 4) & 0xFFFF;
											my->monsterSpecialTimer = timer > 0 ? timer : 250;
											hasrangedweapon = true;
										}
									}
								}
							}

							if ( !levitating )
							{
								if ( hasrangedweapon )
								{
									dist = lineTrace(my, my->x, my->y, tangent, monsterVisionRange, linetraceTargetEnemyFlags, false);
									if ( hit.entity == entity )
									{
										Entity* ohitentity = hit.entity;
										real_t odist = dist;
										const real_t tangentQuarterCos = cos(tangent + PI / 2);
										const real_t tangentQuarterSin = sin(tangent + PI / 2);

										Entity* hitentity1 = nullptr;
										{
											real_t my1 = my->y + 2.5 * tangentQuarterSin;
											real_t mx1 = my->x + 2.5 * tangentQuarterCos;
											real_t tangent1 = atan2(my->monsterTargetY - my1, my->monsterTargetX - mx1);
											dist = lineTraceTarget(my, mx1, my1, tangent1, monsterVisionRange, linetraceTargetEnemyFlags, false, entity);
											hitentity1 = hit.entity;
										}
										Entity* hitentity2 = nullptr;
										{
											real_t my2 = my->y - 2.5 * tangentQuarterSin;
											real_t mx2 = my->x - 2.5 * tangentQuarterCos;
											real_t tangent2 = atan2(my->monsterTargetY - my2, my->monsterTargetX - mx2);
											dist = lineTraceTarget(my, mx2, my2, tangent2, monsterVisionRange, linetraceTargetEnemyFlags, false, entity);
											hitentity2 = hit.entity;
										}
										if ( hitentity1 && hitentity2 )
										{
											hit.entity = ohitentity;
											dist = odist;
										}
										else
										{
											hit.entity = nullptr;
										}
									}
								}
								else
								{
									dist = lineTrace(my, my->x, my->y, tangent, monsterVisionRange, linetraceTargetEnemyFlags, true);
								}
							}
							else
							{
								dist = lineTrace(my, my->x, my->y, tangent, monsterVisionRange, linetraceTargetEnemyFlags, false);
							}
						}
						else
						{
						dist = sqrt(targetDistanceSquared);
						}

						if ( hit.entity != entity && myReflex )
						{
							// if I currently lost sight of my target in a straight line in front of me
							// decide whether or not to path or retreat (stay put).
							if ( my->shouldRetreat(*myStats) && !monsterFeared )
							{
								my->monsterMoveTime = 0;
								my->monsterState = MONSTER_STATE_WAIT; // wait state
							}
							else
							{
								my->monsterState = MONSTER_STATE_PATH; // path state
								my->monsterExtraReflexTick = myUid % (TICKS_PER_SECOND / 2) + 10;
							}
						}
						else
						{
							// chaaaarge
							tangent = atan2( entity->y - my->y, entity->x - my->x );
							double tangent2 = tangent;

							// get movement dir
							int goAgain = 0;
							const bool shouldRetreatForCharge =
								targetDistanceSquared > (TOUCHRANGE * 1.5) * (TOUCHRANGE * 1.5)
								&& !hasrangedweapon
								? my->shouldRetreat(*myStats)
								: false;
timeToGoAgain:
							if ( targetDistanceSquared > (TOUCHRANGE * 1.5) * (TOUCHRANGE * 1.5)
								&& !hasrangedweapon && !shouldRetreatForCharge && statGetINT(myStats, my) > -2 )
							{
								if ( (my->ticks + myUid) % (TICKS_PER_SECOND * 4) > TICKS_PER_SECOND * 2 )
								{
									tangent2 += PI / 6;
								}
								else
								{
									tangent2 -= PI / 6;
								}

								Entity* tempHitEntity = hit.entity;
								if ( lineTrace(my, my->x, my->y, tangent2, TOUCHRANGE, LINETRACE_IGNORE_ENTITIES | linetraceTargetEnemyFlags, false) < TOUCHRANGE )
								{
									MONSTER_FLIPPEDANGLE = (MONSTER_FLIPPEDANGLE < 5) * 10;
									goAgain++;
									if ( goAgain < 2 )
									{
										hit.entity = tempHitEntity;
										goto timeToGoAgain;
									}
									else
									{
										tangent2 = tangent;
									}
								}
								hit.entity = tempHitEntity;
							}
							else
							{
								tangent2 = tangent;
							}

					const int myDex = my->monsterGetDexterityForMovement(myStats);
					const real_t tangentCos = cos(tangent);
					const real_t tangentSin = sin(tangent);
					const bool tangent2MatchesTangent = tangent2 == tangent;
					const real_t tangent2Cos = tangent2MatchesTangent
						? tangentCos
						: cos(tangent2);
					const real_t tangent2Sin = tangent2MatchesTangent
						? tangentSin
						: sin(tangent2);
					real_t maxVelX = tangent2Cos * .045 * (myDex + 10) * weightratio;
					real_t maxVelY = tangent2Sin * .045 * (myDex + 10) * weightratio;
			const bool knockbackActive = myStats->getEffectActiveUnchecked(EFF_KNOCKBACK);
							if ( !knockbackActive )
							{
								MONSTER_VELX = maxVelX;
								MONSTER_VELY = maxVelY;
							}

							int rangedWeaponDistance = 160;
							if ( hasrangedweapon )
							{
				int effectiveDistance = my->getMonsterEffectiveDistanceOfRangedWeapon(
					myStats->weapon, myStats);
								if ( effectiveDistance < rangedWeaponDistance )
								{
									// shorter range xbows etc should advance at a little less than the extremity.
									rangedWeaponDistance = std::max(STRIKERANGE, effectiveDistance - 10); 
								}
								if ( myStats->weapon && myStats->weapon->type == SPELLBOOK_DASH )
								{
									rangedWeaponDistance = TOUCHRANGE;
								}
							}

							int chaseRange = 16;
							if ( myStats->type == BUGBEAR )
							{
								chaseRange = 20;
							}
							if ( myStats->type == DUCK_SMALL )
							{
								chaseRange = 32;
							}
							if ( myStats->weapon && (myStats->weapon->type == TOOL_WHIP || myStats->weapon->type == STEEL_FLAIL) )
							{
								chaseRange = TOUCHRANGE;
							}

			if ( isImmobileTurret || myStats->getEffectActiveUnchecked(EFF_ROOTED) )
							{
								// this is just so that the monster rotates. it doesn't actually move
								if ( !knockbackActive )
								{
									MONSTER_VELX = maxVelX * 0.01;
									MONSTER_VELY = maxVelY * 0.01;
								}
								else
								{
									my->monsterHandleKnockbackVelocity(my->monsterKnockbackTangentDir + PI, weightratio);
									bool flag = my->flags[PASSABLE];
								if ( isSpiritWeapon )
									{
										my->flags[PASSABLE] = true; // hack to zoom through stuff
									}
									dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
									my->handleKnockbackDamage(*myStats, hit.entity);
									my->flags[PASSABLE] = flag;
								}
							}
							else if ( !knockbackActive &&
								((dist > chaseRange && !hasrangedweapon && !my->shouldRetreat(*myStats))
									|| (hasrangedweapon && dist > rangedWeaponDistance)) )
							{
								if ( hasrangedweapon && my->shouldRetreat(*myStats) )
								{
									MONSTER_VELX *= -.5;
									MONSTER_VELY *= -.5;
									dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
								}
								else
								{
									if ( myStats->type == BUGBEAR && my->monsterStrafeDirection != 0 )
									{
										double strafeTangent = tangent2;
										if ( dist < 24 )
										{
											// move diagonally
											strafeTangent -= ((PI / 4) * my->monsterStrafeDirection);
										}
										else
										{
											// move sideways (dist between 64 and 100 from backupWithRangedWeapon)
											strafeTangent -= ((PI / 2) * my->monsterStrafeDirection);
										}
										if ( ticks % TICKS_PER_SECOND == 0 && my->monsterStrafeDirection != 0 && local_rng.rand() % 10 == 0 )
										{
											my->setBugbearStrafeDir(true);
											//my->monsterStrafeDirection *= -1;
										}
										const real_t strafeTangentCos = cos(strafeTangent);
										const real_t strafeTangentSin = sin(strafeTangent);
										real_t maxVelX = strafeTangentCos * .045 * (myDex + 10) * weightratio * -.5;
										real_t maxVelY = strafeTangentSin * .045 * (myDex + 10) * weightratio * -.5;
										MONSTER_VELX = maxVelX;
										MONSTER_VELY = maxVelY;
									}

									dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
								}
								if ( hit.entity != NULL )
								{
									const auto collisionHitEntityBehavior = hit.entity->behavior;
									if ( collisionHitEntityBehavior == &actDoor || collisionHitEntityBehavior == &actIronDoor )
									{
										// opens the door if unlocked and monster can do it
						if ( !hit.entity->doorLocked && statGetINT(myStats, my) > -2 )
										{
											if ( !hit.entity->doorDir && !hit.entity->doorStatus )
											{
												hit.entity->doorStatus = 1 + (my->x > hit.entity->x);
												playSoundEntity(hit.entity, 21, 96);
											}
											else if ( hit.entity->doorDir && !hit.entity->doorStatus )
											{
												hit.entity->doorStatus = 1 + (my->y < hit.entity->y);
												playSoundEntity(hit.entity, 21, 96);
											}
										}
										else if ( collisionHitEntityBehavior == &actIronDoor )
										{
											if ( myStats->type == MINOTAUR )
											{
												hit.entity->doorHealth = 0;    // minotaurs smash doors instantly
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
												my->monsterAttackTime = 0;
												my->monsterHitTime = 0;

												playSoundEntity(hit.entity, 28, 64);
												if ( hit.entity->doorHealth <= 0 )
												{
													// set direction of splinters
													if ( !hit.entity->doorDir )
													{
														hit.entity->doorSmacked = (my->x > hit.entity->x);
													}
													else
													{
														hit.entity->doorSmacked = (my->y < hit.entity->y);
													}
												}
											}
											else
											{
												if ( my->shouldRetreat(*myStats) && !monsterFeared )
												{
													my->monsterMoveTime = 0;
													my->monsterState = MONSTER_STATE_WAIT; // wait state
												}
												else
												{
													my->monsterState = MONSTER_STATE_PATH; // path state
												}
											}
										}
										else
										{
											// can't open door, so break it down
											my->monsterHitTime++;
											if ( my->monsterHitTime >= HITRATE )
											{
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
												my->monsterHitTime = 0;
												my->monsterAttackTime = 0;
												hit.entity->doorHealth--; // decrease door health
												if ( myStats->STR > 20 )
												{
													hit.entity->doorHealth -= static_cast<int>(std::max((myStats->STR - 20), 0) / 3); // decrease door health
													hit.entity->doorHealth = std::max(hit.entity->doorHealth, 0);
												}
												if ( myStats->type == MINOTAUR )
												{
													hit.entity->doorHealth = 0;    // minotaurs smash doors instantly
												}
														updateEnemyBar(my, hit.entity, collisionHitEntityBehavior == &actIronDoor ? Language::get(6414) : Language::get(674),
													hit.entity->doorHealth, hit.entity->doorMaxHealth, false, DamageGib::DMG_DEFAULT);
												playSoundEntity(hit.entity, 28, 64);
												if ( hit.entity->doorHealth <= 0 )
												{
													// set direction of splinters
													if ( !hit.entity->doorDir )
													{
														hit.entity->doorSmacked = (my->x > hit.entity->x);
													}
													else
													{
														hit.entity->doorSmacked = (my->y < hit.entity->y);
													}
												}
											}
										}
									}
									else if ( collisionHitEntityBehavior == &actFurniture && myStats->type == MINOTAUR )
									{
										hit.entity->furnitureHealth = 0;
										playSoundEntity(hit.entity, 28, 64);
									}
									else if ( collisionHitEntityBehavior == &actChest && myStats->type == MINOTAUR )
									{
										hit.entity->skill[3] = 0; // chestHealth
										playSoundEntity(hit.entity, 28, 64);
									}
									else if ( hit.entity->isDamageableCollider() && myStats->type == MINOTAUR )
									{
										hit.entity->colliderCurrentHP = 0;
										hit.entity->colliderKillerUid = 0;
										playSoundEntity(hit.entity, 28, 64);
									}
									else if ( collisionHitEntityBehavior == &actFurniture )
									{
										// break it down!
										my->monsterHitTime++;
										if ( my->monsterHitTime >= HITRATE )
										{
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
											my->monsterHitTime = HITRATE / 4;
											my->monsterAttackTime = 0;
											hit.entity->furnitureHealth--; // decrease door health
											if ( myStats->STR > 20 )
											{
												hit.entity->furnitureHealth -= static_cast<int>(std::max((myStats->STR - 20), 0) / 3); // decrease door health
												hit.entity->furnitureHealth = std::max(hit.entity->furnitureHealth, 0);
											}
											playSoundEntity(hit.entity, 28, 64);
										}
									}
									else if ( hit.entity->isDamageableCollider() && myStats->type != GYROBOT && myStats->type != BAT_SMALL )
									{
										// break it down!
										my->monsterHitTime++;
										if ( my->monsterHitTime >= HITRATE )
										{
											if ( !hasrangedweapon )
											{
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
											}
											my->monsterHitTime = HITRATE / 4;
											my->monsterAttackTime = 0;
											int damage = 2 + local_rng.rand() % 3;
											damage += std::max(0, myStats->STR / 8);

											hit.entity->colliderCurrentHP -= damage;
											hit.entity->colliderKillerUid = 0;

											int sound = 28;
											if ( hit.entity->getColliderSfxOnHit() > 0 )
											{
												sound = hit.entity->getColliderSfxOnHit();
											}
											playSoundEntity(hit.entity, sound, 64);
										}
									}
									else if ( (collisionHitEntityBehavior == &actBoulder || collisionHitEntityBehavior == &::actDaedalusShrine) && !hit.entity->flags[PASSABLE] && myStats->type == MINOTAUR )
									{
										// asplode the rock
										magicDig(nullptr, nullptr, 0, 1);
										hit.entity = nullptr;
									}
									else
									{
										if ( my->shouldRetreat(*myStats) && !monsterFeared )
										{
											my->monsterMoveTime = 0;
											my->monsterState = MONSTER_STATE_WAIT; // wait state
										}
										else
										{
											my->monsterState = MONSTER_STATE_PATH; // path state
										}
									}
								}
								else
								{
										if ( my->shouldRetreat(*myStats) && !monsterFeared )
									{
										my->monsterMoveTime = 0;
										my->monsterState = MONSTER_STATE_WAIT; // wait state
									}
									else if ( dist2 <= 0.1 && myStats->HP > myStats->MAXHP / 3 )
									{
										my->monsterState = MONSTER_STATE_PATH; // path state
									}
								}
							}
							else
							{
								if ( my->backupWithRangedWeapon(*myStats, dist, hasrangedweapon) || my->shouldRetreat(*myStats) )
								{
									// injured monsters or monsters with ranged weapons back up
									if ( myStats->type == LICH_ICE )
									{
										double strafeTangent = tangent2;
										//messagePlayer(0, "strafe: %d", my->monsterStrafeDirection);
										if ( ticks % 10 == 0 && my->monsterStrafeDirection != 0 && local_rng.rand() % 10 == 0 )
										{
											Entity* lichAlly = nullptr;
											if ( my->monsterLichAllyUID != 0 )
											{
												lichAlly = uidToEntity(my->monsterLichAllyUID);
											}
											Entity* tmpEntity = hit.entity;
											lineTrace(my, my->x, my->y, tangent, monsterVisionRange, 0, false);
											if ( hit.entity != tmpEntity )
											{
												// sight is blocked, keep strafing.
											}
											else
											{
												my->monsterStrafeDirection = 0;
											}
											hit.entity = tmpEntity;
										}
										if ( dist < 64 )
										{
											// move diagonally
											strafeTangent -= ((PI / 4) * my->monsterStrafeDirection);
										}
										else
										{
											// move sideways (dist between 64 and 100 from backupWithRangedWeapon)
											strafeTangent -= ((PI / 2) * my->monsterStrafeDirection);
										}
										const real_t strafeTangentCos = cos(strafeTangent);
										const real_t strafeTangentSin = sin(strafeTangent);
										MONSTER_VELX = strafeTangentCos * .045 * (myDex + 10) * weightratio * -.5;
										MONSTER_VELY = strafeTangentSin * .045 * (myDex + 10) * weightratio * -.5;
									}
									else
									{
										real_t maxVelX = tangent2Cos * .045 * (myDex + 10) * weightratio * -.5;
										real_t maxVelY = tangent2Sin * .045 * (myDex + 10) * weightratio * -.5;
										if ( knockbackActive )
										{
											my->monsterHandleKnockbackVelocity(tangent2, weightratio);
										}
										else
										{
											MONSTER_VELX = maxVelX;
											MONSTER_VELY = maxVelY;

											if ( myStats->type == BUGBEAR && my->monsterStrafeDirection != 0 )
											{
												double strafeTangent = tangent2;
												if ( dist < 24 )
												{
													// move diagonally
													strafeTangent -= ((PI / 4) * my->monsterStrafeDirection);
												}
												else
												{
													// move sideways (dist between 64 and 100 from backupWithRangedWeapon)
													strafeTangent -= ((PI / 2) * my->monsterStrafeDirection);
												}
												if ( ticks % TICKS_PER_SECOND == 0 && my->monsterStrafeDirection != 0 && local_rng.rand() % 10 == 0 )
												{
													my->setBugbearStrafeDir(true);
													//my->monsterStrafeDirection *= -1;
												}
												const real_t strafeTangentCos = cos(strafeTangent);
												const real_t strafeTangentSin = sin(strafeTangent);
												real_t maxVelX = strafeTangentCos * .045 * (myDex + 10) * weightratio * -.5;
												real_t maxVelY = strafeTangentSin * .045 * (myDex + 10) * weightratio * -.5;
												MONSTER_VELX = maxVelX;
												MONSTER_VELY = maxVelY;
											}

											if ( my->backupWithRangedWeapon(*myStats, dist, hasrangedweapon)
												&& wasInsideEntity )
											{
												MONSTER_VELX *= .01;
												MONSTER_VELY *= .01;
											}
										}
									}
									dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
									my->handleKnockbackDamage(*myStats, hit.entity);
								}
								else
								{
									if ( myStats->type == BUGBEAR && my->monsterStrafeDirection != 0 )
									{
										double strafeTangent = tangent2;
										if ( dist < 24 )
										{
											// move diagonally
											strafeTangent -= ((PI / 4) * my->monsterStrafeDirection);
										}
										else
										{
											// move sideways (dist between 64 and 100 from backupWithRangedWeapon)
											strafeTangent -= ((PI / 2) * my->monsterStrafeDirection);
										}
										if ( ticks % TICKS_PER_SECOND == 0 && my->monsterStrafeDirection != 0 && local_rng.rand() % 10 == 0 )
										{
											my->setBugbearStrafeDir(true);
											//my->monsterStrafeDirection *= -1;
										}
										const real_t strafeTangentCos = cos(strafeTangent);
										const real_t strafeTangentSin = sin(strafeTangent);
										real_t maxVelX = strafeTangentCos * .045 * (myDex + 10) * weightratio * -.5;
										real_t maxVelY = strafeTangentSin * .045 * (myDex + 10) * weightratio * -.5;
										MONSTER_VELX = maxVelX;
										MONSTER_VELY = maxVelY;

										dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
									}
									else
									{
										// this is just so that the monster rotates. it doesn't actually move
										MONSTER_VELX = tangentCos * .02 * .045 * (myDex + 10) * weightratio;
										MONSTER_VELY = tangentSin * .02 * .045 * (myDex + 10) * weightratio;
									}
								}
							}

							int previousStrafeDirection = my->monsterStrafeDirection;
							bool previousBackupWithRangedWeapon = my->backupWithRangedWeapon(*myStats, dist, hasrangedweapon);
							bool previousShouldRetreat = my->shouldRetreat(*myStats);

							my->handleMonsterAttack(myStats, entity, dist);

							// bust ceilings
							/*if( myStats->type == MINOTAUR ) {
								if( my->x>=0 && my->y>=0 && my->x<map.width<<4 && my->y<map.height<<4 ) {
									if( map.tiles[MAPLAYERS+(int)(my->y/16)*MAPLAYERS+(int)(my->x/16)*MAPLAYERS*map.height] )
										map.tiles[MAPLAYERS+(int)(my->y/16)*MAPLAYERS+(int)(my->x/16)*MAPLAYERS*map.height] = 0;
								}
							}*/

							hasrangedweapon = my->hasRangedWeapon(false, myStats); // re-update this status check if weapon was consumed/stowed away

							// rotate monster
							if ( myStats->type == BUGBEAR && previousStrafeDirection != 0 )
							{
								real_t tempVelX = tangent2Cos * .045 * (myDex + 10) * weightratio;
								real_t tempVelY = tangent2Sin * .045 * (myDex + 10) * weightratio;
								// override if we're strafing, keep facing the target
								dir = my->yaw - atan2(tempVelY, tempVelX);
							}
							else if ( previousBackupWithRangedWeapon || previousShouldRetreat )
							{
								int myDex = statGetDEX(myStats, my);
								if ( my->monsterAllyGetPlayerLeader() )
								{
									myDex = std::min(myDex, MONSTER_ALLY_DEXTERITY_SPEED_CAP);
								}
								real_t tempVelX = tangent2Cos * .045 * (myDex + 10) * weightratio * -.5;
								real_t tempVelY = tangent2Sin * .045 * (myDex + 10) * weightratio * -.5;
								if ( myStats->type == LICH_ICE )
								{
									// override if we're strafing, keep facing the target
									dir = my->yaw - atan2(-tempVelY, -tempVelX);
								}
				else if ( myStats->getEffectActiveUnchecked(EFF_KNOCKBACK) )
								{
									// in knockback, the velocitys change sign from negative/positive or positive/negative.
									// this makes monsters moonwalk if the direction to rotate is assumed the same.
									// so we compare goal velocity direction (sin or cos(tangent)) and see if we've reached that sign.

									int multX = 1;
									int multY = 1;
									if ( tangent2Cos >= 0 == MONSTER_VELX > 0 )
									{
										// same sign.
										multX = 1;
									}
									else
									{
										// opposite signed.
										multX = -1;
									}
									if ( tangent2Sin >= 0 == MONSTER_VELY > 0 )
									{
										// same sign.
										multY = 1;
									}
									else
									{
										// opposite signed.
										multY = -1;
									}
									dir = my->yaw - atan2(multY * MONSTER_VELY, multX * MONSTER_VELX);
								}
								else
								{
									dir = my->yaw - atan2( -MONSTER_VELY, -MONSTER_VELX );
								}
							}
							else
							{
								dir = my->yaw - atan2( MONSTER_VELY, MONSTER_VELX );
							}

							if ( myStats->getEffectActiveUnchecked(EFF_SPIN) )
							{
								dir += my->monsterLookDir;
							}

							while ( dir >= PI )
							{
								dir -= PI * 2;
							}
							while ( dir < -PI )
							{
								dir += PI * 2;
							}
							if ( myStats->type == SLIME )
							{
								if ( my->monsterAttack == MONSTER_POSE_MAGIC_WINDUP2 )
								{
									my->yaw -= dir / 8;
								}
								else
								{
									my->yaw -= dir / 2;
								}
							}
							else
							{
								my->yaw -= dir / 2;
								//messagePlayer(0, MESSAGE_DEBUG, "yaw: %.2f dir: %.2f, velx: %.2f vely: %.2f", my->yaw, dir / 2, my->vel_x, my->vel_y);
							}
							while ( my->yaw < 0 )
							{
								my->yaw += 2 * PI;
							}
							while ( my->yaw >= 2 * PI )
							{
								my->yaw -= 2 * PI;
							}
						}
					}
				}
			}
			else
			{
				// devil specific code
				if ( !MONSTER_ATTACK || MONSTER_ATTACK == 4 )
				{
					my->monsterSpecialTimer++;
					int difficulty = 40;
					int numPlayers = 0;

					for ( int c = 0; c < MAXPLAYERS; ++c )
					{
						if ( players[c] && players[c]->entity )
						{
							++numPlayers;
						}
					}
					if ( numPlayers > 0 )
					{
						difficulty /= numPlayers; // 40/20/13/10 - basically how long you get to wail on Baphy. Shorter is harder.
						difficulty = std::max(10, difficulty);
					}

					if ( my->monsterSpecialTimer > 60 || (devilstate == 72 && my->monsterSpecialTimer > difficulty))
					{
						if ( !devilstate ) // devilstate is 0 at the start of the fight and doesn't return to 0.
						{
							if ( !MONSTER_ATTACK )
							{
								for ( int c = 0; c < MAXPLAYERS; c++ )
								{
									playSoundPlayer(c, 204, 64);
								}
								playSoundEntity(my, 204, 128);
								MONSTER_ATTACK = 4;
								MONSTER_ATTACKTIME = 0;
								MONSTER_ARMBENDED = 1;
								serverUpdateEntitySkill(my, 8);
								serverUpdateEntitySkill(my, 9);
								serverUpdateEntitySkill(my, 10);
								for ( int c = 0; c < MAXPLAYERS; ++c )
								{
									if ( players[c] && players[c]->entity )
									{
										my->devilSummonMonster(nullptr, SHADOW, 5, c);
									}
								}
								my->devilSummonMonster(nullptr, DEMON, 5);
							}
							else if ( MONSTER_ATTACKTIME > 90 )
							{
								my->monsterState = MONSTER_STATE_DEVIL_TELEPORT; // devil teleport state
							}
						}
						else
						{
							if ( !devilacted )
							{
								switch ( devilstate )
								{
									case 72:
										my->monsterState = MONSTER_STATE_DEVIL_SUMMON; // devil summoning state
										break;
									case 73:
										MONSTER_ATTACK = 5 + local_rng.rand() % 2; // fireballs
										break;
									case 74:
										my->monsterState = MONSTER_STATE_DEVIL_BOULDER; // devil boulder drop
										break;
								}
								devilacted = 1;
							}
							else
							{
								if ( local_rng.rand() % 2 && devilstate == 73 )
								{
									MONSTER_ATTACK = 5 + local_rng.rand() % 2; // more fireballs
								}
								else
								{
									my->monsterState = MONSTER_STATE_DEVIL_TELEPORT; // devil teleport state
								}
							}
						}
						my->monsterSpecialTimer = 0;
					}
				}
				else if ( MONSTER_ATTACK == 5 || MONSTER_ATTACK == 6 )
				{
					// throw fireballs
					my->yaw = my->yaw + MONSTER_WEAPONYAW;
					castSpell(myUid, &spell_fireball, true, false);
					my->yaw = my->yaw - MONSTER_WEAPONYAW;

					// let's throw one specifically aimed at our players to be mean.
					if ( MONSTER_ATTACKTIME == 10 )
					{
						real_t oldYaw = my->yaw;
						const real_t targetTangent = atan2(entity->y - my->y, entity->x - my->x);
						tangent = targetTangent;
						my->yaw = tangent;
						(void)castSpell(myUid, &spell_fireball, true, false);
						for ( int c = 0; c < MAXPLAYERS; ++c )
						{
							if ( players[c] && players[c]->entity && entity != players[c]->entity )
							{
								real_t dir = oldYaw - targetTangent;
								while ( dir >= PI )
								{
									dir -= PI * 2;
								}
								while ( dir < -PI )
								{
									dir += PI * 2;
								}
								if ( dir >= -7 * PI / 16 && dir <= 7 * PI / 16 )
								{
									my->yaw = targetTangent;
                                    (void)castSpell(myUid, &spell_fireball, true, false);
								}
							}
						}
						my->yaw = oldYaw;
					}
				}

				// rotate monster
				tangent = atan2( entity->y - my->y, entity->x - my->x );
				const real_t tangentCos = cos(tangent);
				const real_t tangentSin = sin(tangent);
				MONSTER_VELX = tangentCos;
				MONSTER_VELY = tangentSin;
				dir = my->yaw - tangent;
				while ( dir >= PI )
				{
					dir -= PI * 2;
				}
				while ( dir < -PI )
				{
					dir += PI * 2;
				}
				my->yaw -= dir / 2;
				while ( my->yaw < 0 )
				{
					my->yaw += 2 * PI;
				}
				while ( my->yaw >= 2 * PI )
				{
					my->yaw -= 2 * PI;
				}
			}
		} //End charge state
		else if ( my->monsterState == MONSTER_STATE_PATH )     //Begin path state
		{
			if ( myStats->type == DEVIL )
			{
				my->monsterState = MONSTER_STATE_ATTACK;
				if ( previousMonsterState != my->monsterState )
				{
					serverUpdateEntitySkill(my, 0);
				}
				return;
			}
			else if ( myStats->type == DUMMYBOT )
			{
				my->monsterState = MONSTER_STATE_WAIT;
				my->monsterMoveTime = 0;
				return;
			}
			else if ( myStats->type == HOLOGRAM )
			{
				my->monsterState = MONSTER_STATE_WAIT;
				my->monsterMoveTime = 0;
				return;
			}
			else if ( isImmobileTurret )
			{
				my->monsterState = MONSTER_STATE_WAIT;
				if ( previousMonsterState != my->monsterState )
				{
					serverUpdateEntitySkill(my, 0);
				}
				return;
			}

			entity = uidToEntity(my->monsterTarget);

			//Don't path if your target dieded!
			if ( entity == nullptr && my->monsterTarget != 0 )
			{
				my->monsterReleaseAttackTarget(true);
				my->monsterState = MONSTER_STATE_WAIT; // wait state
				if ( previousMonsterState != my->monsterState )
				{
					serverUpdateEntitySkill(my, 0);
				}
				return;
			}

			if ( entity != nullptr )
			{
				if ( entity->behavior == &actPlayer )
				{
					assailant[entity->skill[2]] = true;  // as long as this is active, combat music doesn't turn off
					assailantTimer[entity->skill[2]] = COMBAT_MUSIC_COOLDOWN;
				}
				my->monsterTargetX = entity->x;
				my->monsterTargetY = entity->y;
			}
			x = ((int)floor(my->monsterTargetX)) >> 4;
			y = ((int)floor(my->monsterTargetY)) >> 4;
			path = generatePath( (int)floor(my->x / 16), (int)floor(my->y / 16), x, y, my, entity,
				GeneratePathTypes::GENERATE_PATH_TO_HUNT_MONSTER_TARGET);
			if ( my->children.first != nullptr )
			{
				list_RemoveNode(my->children.first);
			}
			node = list_AddNodeFirst(&my->children);
			node->element = path;
			node->deconstructor = &listDeconstructor;
			my->monsterState = MONSTER_STATE_HUNT; // hunt state
			/*if ( myStats->type == SHADOW && entity )
			{
				if ( path == nullptr )
				{
					messagePlayer(0, "Warning: Shadow failed to generate a path to its target.");
				}
			}*/
		} //End path state.
		else if ( my->monsterState == MONSTER_STATE_HUNT ) //Begin hunt state
		{
			Entity* myPlayerLeader = my->monsterAllyGetPlayerLeader();
			Entity* currentTarget = nullptr;
			const bool myHasPlayerOwner = myPlayerLeader != nullptr
				|| achievementObserver.checkUidIsFromPlayer(myStats->leader_uid) >= 0;
			if ( myStats->type == SHADOW && my->monsterSpecialState == SHADOW_TELEPORT_ONLY )
			{
				//messagePlayer(0, "Shadow in special state teleport only! Aborting hunt state.");
				my->monsterState = MONSTER_STATE_WAIT;
				return; //Don't do anything, yer casting a spell!
			}
			//Do the shadow's passive teleport to catch up to their target..
			if ( myStats->type == SHADOW && my->monsterSpecialTimer == 0 && my->monsterTarget )
			{
				Entity* target = uidToEntity(my->monsterTarget);
				if ( !target )
				{
					my->monsterReleaseAttackTarget(true);
					my->monsterState = MONSTER_STATE_WAIT;
					serverUpdateEntitySkill(my, 0); //Update state.
					return;
				}

				//If shadow has no path to target, then should do the passive teleport.
				bool passiveTeleport = false;
				if ( my->children.first ) //First child is the path.
				{
					if ( !my->children.first->element )
					{
						//messagePlayer(0, "No path for shadow!");
						passiveTeleport = true;
					}
				}
				else
				{
					//messagePlayer(0, "No path for shadow!");
					passiveTeleport = true; //Path is saved as first child. If no first child, no path!
				}

				//Shadow has path to target, but still passive teleport if far enough away.
				if ( !passiveTeleport )
				{
					int specialRoll = local_rng.rand() % 50;
					//messagePlayer(0, "roll %d", specialRoll);
					const real_t targetDX = my->x - target->x;
					const real_t targetDY = my->y - target->y;
					const real_t targetDistanceSquared = targetDX * targetDX + targetDY * targetDY;
					if ( specialRoll <= (2 + (targetDistanceSquared > 80 * 80 ? 4 : 0)) )
					{
						passiveTeleport = true;
					}
				}

				if ( passiveTeleport )
				{
					//messagePlayer(0, "Shadow is doing a passive tele.");
					my->monsterSpecialState = SHADOW_TELEPORT_ONLY;
					my->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SHADOW_PASIVE_TELEPORT;
					my->shadowTeleportToTarget(target, 3); // teleport in closer range
					my->monsterState = MONSTER_STATE_WAIT;
					if ( target && target->behavior == actPlayer )
					{
						messagePlayer(target->skill[2], MESSAGE_HINT, Language::get(2518));
					}
					return;
				}
			}

			if ( myReflex
				&& !my->followerVerticalNavigationActive
				&& !my->hostileVerticalNavigationActive
				&& (myStats->type != LICH || my->monsterSpecialTimer <= 0) )
			{
				const bool activeWorldInstance = worldState.activeInstance();
				const Entity* resolvedNoisemaker = my->monsterLastDistractedByNoisemaker > 0
					? uidToEntity(my->monsterLastDistractedByNoisemaker)
					: nullptr;
				const bool ignoresLightForInvisible = (myStats->type >= LICH && myStats->type < KOBOLD)
					|| myStats->type == LICH_FIRE || myStats->type == LICH_ICE
					|| myStats->type == SHADOW || myStats->type == MONSTER_ADORCISED_WEAPON;
				const bool isSpiritWeapon = myStats->type == MONSTER_ADORCISED_WEAPON
					&& myStats->hasAttribute("spirit_weapon");
				const bool hasEnhancedLight = myStats->type == SENTRYBOT || myStats->type == SPELLBOT;
				const bool isSpider = myStats->type == SPIDER;
				const real_t baseVisionRange = sightranges[myStats->type];
				const real_t baseVisionRangeSquared = baseVisionRange * baseVisionRange;
				const bool hasExpandedTargetVision = baseVisionRange < 96.0;
				const real_t maximumTargetVisionRangeSquared = hasExpandedTargetVision
					? 96.0 * 96.0
					: baseVisionRangeSquared;
				const real_t touchRangeSquared = TOUCHRANGE * TOUCHRANGE;
				const real_t monsterX = my->x;
				const real_t monsterY = my->y;
				const PlayableFloorId monsterPlayableFloor = my->playableFloor;
				for ( node2 = map.creatures->first; node2 != nullptr; node2 = node2->next ) //Stats only exist on a creature, so don't iterate all map.entities.
				{
					entity = (Entity*)node2->element;
					const bool entityIsPlayer = entity->behavior == &actPlayer;
					const int entityPlayerIndex = entityIsPlayer ? entity->skill[2] : -1;
					Player* entityPlayer = entityIsPlayer ? players[entityPlayerIndex] : nullptr;
					if ( entity == my
						|| entity->playableFloor != monsterPlayableFloor
						|| (entityIsPlayer
							&& activeWorldInstance
							&& !worldState.playerSharesActiveInstance(entityPlayerIndex))
						|| entity->flags[PASSABLE] )
					{
						continue;
					}
					const double deltaX = monsterX - entity->x;
					const double deltaY = monsterY - entity->y;
					const double targetDistanceSquared = deltaX * deltaX + deltaY * deltaY;
					if ( (hasExpandedTargetVision
							&& targetDistanceSquared > maximumTargetVisionRangeSquared)
						|| entity->isInertMimic() )
					{
						continue;
					}
					hitstats = entity->getStats();
					if ( hitstats != nullptr )
					{
						const Uint32 entityUid = entity->getUID();
						if ( (ringconflict || my->monsterTarget == entityUid || my->checkEnemy(entity, myStats, hitstats)) )
						{
							real_t monsterVisionRange = baseVisionRange;
							if ( hitstats->type == DUMMYBOT || hitstats->type == HOLOGRAM )
							{
								monsterVisionRange = std::max(monsterVisionRange, 96.0);
							}
							if ( entityIsPlayer && entityPlayer->mechanics.ensemblePlaying >= 0 )
							{
								monsterVisionRange = std::max(monsterVisionRange, 5 * 16.0);
							}

							const real_t monsterVisionRangeSquared = monsterVisionRange == baseVisionRange
								? baseVisionRangeSquared : monsterVisionRange * monsterVisionRange;
							if ( targetDistanceSquared > monsterVisionRangeSquared )
							{
								continue;
							}
							// Targets in touch range bypass lighting rejection, so defer this
							// expensive query until it can actually affect acceptance.
							if ( targetDistanceSquared > touchRangeSquared )
							{
								int light = entity->entityLightAfterReductions(
									*hitstats, my, myStats, resolvedNoisemaker);
								if ( ignoresLightForInvisible )
								{
									//See invisible.
									light = 1000;
								}
								if ( light <= 0 || targetDistanceSquared > static_cast<double>(light) * light )
								{
									if ( !(myStats->leader_uid == entityUid)
										&& !(hitstats->leader_uid == myUid)
											&& !(myHasPlayerOwner && entityIsPlayer) )
									{
																						tangent = atan2( entity->y - monsterY, entity->x - monsterX );
										if ( !levitating )
										{
																		lineTrace(my, monsterX, monsterY, tangent, monsterVisionRange, 0, true);
										}
										else
										{
																		lineTrace(my, monsterX, monsterY, tangent, monsterVisionRange, 0, false);
										}
										if ( hit.entity == entity )
										{
											if ( entityIsPlayer && entity->isInvisible(hitstats) )
											{
																						const real_t velocitySquared = entity->vel_x * entity->vel_x + entity->vel_y * entity->vel_y;
												if ( velocitySquared > 0.05 * 0.05 )
												{
																						entityPlayer->mechanics.updateSustainedSpellEvent(SPELL_INVISIBILITY, 1.0, 1.0, my);
												}
											}
											if ( local_rng.rand() % 100 == 0 )
											{
												if ( entityIsPlayer && entityPlayer->mechanics.allowedRaiseStealthAgainstEntity(*my) )
												{
																										entity->increaseSkill(PRO_STEALTH);
																										entityPlayer->mechanics.enemyRaisedStealthAgainst[myUid]++;
													}
											}
										}
									}
									continue;
								}
							}
								tangent = atan2( entity->y - monsterY, entity->x - monsterX );
							dir = my->yaw - tangent;
							while ( dir >= PI )
							{
								dir -= PI * 2;
							}
							while ( dir < -PI )
							{
								dir += PI * 2;
							}
							bool visiontest = false;
							if ( isSpiritWeapon )
							{
								visiontest = true;
							}
							else if ( hitstats->type == DUMMYBOT || hitstats->type == HOLOGRAM || hasEnhancedLight )
							{
								if ( dir >= -13 * PI / 16 && dir <= 13 * PI / 16 )
								{
									visiontest = true;
								}
							}
							else if ( !isSpider )
							{
								if ( myHasPlayerOwner )
								{
									if ( dir >= -13 * PI / 16 && dir <= 13 * PI / 16 )
									{
										visiontest = true; // increase ally vision when hunting.
									}
								}
								else
								{
									if ( dir >= -7 * PI / 16 && dir <= 7 * PI / 16 )
									{
										visiontest = true;
									}
								}
							}
							else
							{
								if ( dir >= -13 * PI / 16 && dir <= 13 * PI / 16 )
								{
									visiontest = true;
								}
							}
							if ( visiontest )   // vision cone
							{
								lineTrace(my, monsterX + 1, monsterY, tangent, monsterVisionRange, linetraceTargetEnemyFlags, (levitating == false));
								if ( hit.entity == entity )
								{
									lineTrace(my, monsterX - 1, monsterY, tangent, monsterVisionRange, linetraceTargetEnemyFlags, (levitating == false));
									if ( hit.entity == entity )
									{
										lineTrace(my, monsterX, monsterY + 1, tangent, monsterVisionRange, linetraceTargetEnemyFlags, (levitating == false));
										if ( hit.entity == entity )
										{
											lineTrace(my, monsterX, monsterY - 1, tangent, monsterVisionRange, linetraceTargetEnemyFlags, (levitating == false));
											if ( hit.entity == entity )
											{
												Entity& attackTarget = *hit.entity;
												// charge state
														if ( my->monsterTarget == entityUid )
												{
													// this is when a monster is chasing it's known target.
													// let's to be ready to strike.
													// otherwise, we bumped into a new unexpected target, don't modify hitTime
													if ( hasrangedweapon )
													{
														// 120 ms reaction time
														if ( my->monsterHitTime < HITRATE )
														{
															if ( myStats->weapon && itemCategory(myStats->weapon) == SPELLBOOK )
															{
																my->monsterHitTime = std::max(HITRATE, my->monsterHitTime);
															}
															else
															{
																my->monsterHitTime = std::max(HITRATE - 6, my->monsterHitTime);
															}
														}
														else
														{
															// bows have 2x hitrate time compared to standard weapons.
															my->monsterHitTime = std::max(2 * HITRATE - 6, my->monsterHitTime);
														}
													}
													else
													{
														// melee 240ms
														my->monsterHitTime = std::max(HITRATE - 12, my->monsterHitTime);
													}
												}
												//messagePlayer(0, "hunt -> attack, %d", my->monsterHitTime);
												my->monsterAcquireAttackTarget(attackTarget, MONSTER_STATE_ATTACK);

												if ( myStats->type == DUCK_SMALL )
												{
													my->monsterHitTime = 0;
												}

												if ( MONSTER_SOUND == NULL )
												{
													if ( myStats->type != MINOTAUR )
													{
														if ( myStats->type != LICH || local_rng.rand() % 3 == 0 )
														{
															if ( myStats->type == SENTRYBOT || myStats->type == SPELLBOT )
															{
																sentrybotPickSpotNoise(my, myStats);
															}
															else
															{
																MONSTER_SOUND = playSoundEntity(my, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128);
															}
														}
													}
													else
													{
														for ( int c = 0; c < MAXPLAYERS; c++ )
														{
															if ( c == 0 )
															{
																MONSTER_SOUND = playSoundPlayer( c, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128 );
															}
															else
															{
																playSoundPlayer( c, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128 );
															}
														}
													}
												}

												if ( entity != nullptr )
												{
													if ( entityIsPlayer && myStats->type != DUMMYBOT && myStats->type != DUCK_SMALL )
													{
														assailant[entity->skill[2]] = true;  // as long as this is active, combat music doesn't turn off
														assailantTimer[entity->skill[2]] = COMBAT_MUSIC_COOLDOWN;
													}
												}
												break;
											}
										}
									}
								}
							}
						}
					}
				}
			}

			// minotaurs and liches chase players relentlessly.
			if ( !my->followerVerticalNavigationActive
				&& !my->hostileVerticalNavigationActive
				&& (myStats->type == MINOTAUR
				|| (myStats->type == LICH && my->monsterSpecialTimer <= 0)
				|| ((myStats->type == LICH_FIRE || myStats->type == LICH_ICE) && my->monsterSpecialTimer <= 0 )
				|| (myStats->type == CREATURE_IMP && strstr(map.name, "Boss") && !myPlayerLeader)
				|| (myStats->type == AUTOMATON && strstr(myStats->name, "corrupted automaton")) )
				&& ticks % 180 == 0)
			{
				Entity* playerOrNot = uidToEntity(my->monsterTarget);
				if (!playerOrNot || playerOrNot->behavior == &actPlayer)
				{
					double distToPlayerSquared = 0;
					int playerToChase = -1;
					const bool activeWorldInstance = worldState.activeInstance();
					const int myTileX = static_cast<int>(floor(my->x / 16));
					const int myTileY = static_cast<int>(floor(my->y / 16));
					for ( int c = 0; c < MAXPLAYERS; c++)
					{
						Entity* playerEntity = players[c] ? players[c]->entity : nullptr;
						if ( playerEntity
							&& (!activeWorldInstance
								|| worldState.playerSharesActiveInstance(c))
							&& playerEntity->playableFloor == my->playableFloor)
						{
							const double dx = my->x - playerEntity->x;
							const double dy = my->y - playerEntity->y;
							const double candidateDistanceSquared = dx * dx + dy * dy;
							if ( distToPlayerSquared > 0
								&& candidateDistanceSquared >= distToPlayerSquared )
							{
								continue;
							}
							if ( !generatePathExists(myTileX, myTileY,
								(int)floor(playerEntity->x / 16), (int)floor(playerEntity->y / 16), my, playerEntity,
								GeneratePathTypes::GENERATE_PATH_BOSS_TRACKING_HUNT) )
							{
								continue;
							}
							if (!distToPlayerSquared)
							{
								distToPlayerSquared = candidateDistanceSquared;
								playerToChase = c;
							}
							else
							{
								if (candidateDistanceSquared < distToPlayerSquared)
								{
									distToPlayerSquared = candidateDistanceSquared;
									playerToChase = c;
								}
							}
						}
					}
					if (playerToChase >= 0)
					{
						// path state
						if ( players[playerToChase] && players[playerToChase]->entity )
						{
							my->monsterAcquireAttackTarget(*players[playerToChase]->entity, MONSTER_STATE_PATH);
						}
						if ( previousMonsterState != my->monsterState )
						{
							serverUpdateEntitySkill(my, 0);
						}
						return;
					}
				}
			}
			else if ( myStats->type == SHADOW && my->monsterTarget && (ticks % 180 == 0) )
			{
				if ( !uidToEntity(my->monsterTarget) )
				{
					my->monsterReleaseAttackTarget(true);
					my->monsterState = MONSTER_STATE_WAIT;
					serverUpdateEntitySkill(my, 0); //Update state.
					if ( my->monsterAllyIndex > 0 && my->monsterAllyIndex < MAXPLAYERS )
					{
						serverUpdateEntitySkill(my, 1); // update monsterTarget for player leaders.
					}
					return;
				}
				my->monsterState = MONSTER_STATE_PATH;
				serverUpdateEntitySkill(my, 0); //Update state.
				if ( my->monsterAllyIndex > 0 && my->monsterAllyIndex < MAXPLAYERS )
				{
					serverUpdateEntitySkill(my, 1); // update monsterTarget for player leaders.
				}
				return;
			}

			// lich cooldown
			if ( myStats->type == LICH )
			{
				if ( my->monsterSpecialTimer > 0 )
				{
					my->monsterSpecialTimer--;
				}
			}

			// follow the leader :)
			currentTarget = my->monsterTarget != 0
				? uidToEntity(my->monsterTarget)
				: nullptr;
			if ( currentTarget == nullptr
				&& !my->followerVerticalNavigationActive
				&& !my->hostileVerticalNavigationActive
				&& myStats->leader_uid != 0 
				&& my->monsterAllyState == ALLY_STATE_DEFAULT 
				&& !isImmobileTurret
				&& !myStats->getEffectActiveUnchecked(EFF_ROOTED)
				&& myUid % TICKS_PER_SECOND == ticks % monsterAllyFormations.getFollowerChaseLeaderInterval(*my, *myStats)
				 )
			{
				Entity* leader = uidToEntity(myStats->leader_uid);
				if ( leader )
				{
					Uint32 leaderUid = leader->getUID();
					if ( leader && leader->behavior == &actPlayer && players[leader->skill[2]]->ghost.isActive() && players[leader->skill[2]]->ghost.isSpiritGhost() )
					{
						leader = players[leader->skill[2]]->ghost.my;
					}
					const real_t leaderX = leader->x;
					const real_t leaderY = leader->y;
					int followDist = HUNT_FOLLOWDIST;
					const bool isSpecialAllyFollower = myStats->type == GYROBOT || myStats->type == DUCK_SMALL
						|| (myStats->type == MOTH_SMALL && myStats->hasAttribute("fire_sprite"));
					real_t followx = leaderX;
					real_t followy = leaderY;
					if ( isSpecialAllyFollower )
					{
						if ( myStats->type == MOTH_SMALL || myStats->type == DUCK_SMALL )
						{
							followDist /= 2;
						}

						// follow ahead of the leader.
						real_t startx = leaderX;
						real_t starty = leaderY;
						// draw line from the leaders direction until we hit a wall or 48 dist
						real_t previousx = startx;
						real_t previousy = starty;
						int lastCheckedTile = 0;
						bool haveCheckedTile = false;
						const real_t leaderYawCos = cos(leader->yaw);
						const real_t leaderYawSin = sin(leader->yaw);
						const bool useAuthoredLayerStack =
							map.playableFloorUsesAuthoredLayerStack(my->playableFloor);
						const Sint32* followerFloorTiles = useAuthoredLayerStack
							? map.tiles
							: map.tilesForPlayableFloor(my->playableFloor);
						const int followerObstacleLayer = OBSTACLELAYER
							+ (useAuthoredLayerStack ? my->playableFloor : 0);
						const bool followerObstacleLayerValid =
							followerObstacleLayer >= 0
							&& followerObstacleLayer < MAPLAYERS;
						const int followerColumnStride =
							static_cast<int>(map.height) * MAPLAYERS;
						for ( int iterations = 0; iterations < 20; ++iterations )
						{
							startx += 4 * leaderYawCos;
							starty += 4 * leaderYawSin;

							int mapx = (static_cast<int>(startx) >> 4);
							int mapy = (static_cast<int>(starty) >> 4);
							const Sint32 obstacleTile =
								mapx < 0 || mapy < 0
								|| mapx >= static_cast<int>(map.width)
								|| mapy >= static_cast<int>(map.height)
								|| !followerFloorTiles
								|| !followerObstacleLayerValid
								? 0
								: followerFloorTiles[
									followerObstacleLayer
									+ mapy * MAPLAYERS
									+ mapx * followerColumnStride];
							if ( !obstacleTile )
							{
								bool foundObstacle = false;
								const int checkedTile = mapx + mapy * 10000;
								// The sample advances along a straight line, so tile
								// coordinates are monotonic and only the immediately
								// preceding sample can be the same tile.
								if ( !haveCheckedTile || checkedTile != lastCheckedTile )
								{
									haveCheckedTile = true;
									lastCheckedTile = checkedTile;
									if ( checkObstacle((mapx << 4) + 8, (mapy << 4) + 8, my, leader) )
									{
										foundObstacle = true;
									}
								}
								if ( foundObstacle )
								{
									break;
								}

								// store the last known good coordinate
								previousx = startx;
								previousy = starty;
							}
							else
							{
								break;
							}
							const real_t leaderDx = leaderX - previousx;
							const real_t leaderDy = leaderY - previousy;
							if ( leaderDx * leaderDx + leaderDy * leaderDy > static_cast<real_t>(followDist) * followDist )
							{
								break;
							}
						}
						followx = previousx;
						followy = previousy;
						//createParticleFollowerCommand(previousx, previousy, 0, 175); debug particle
					}
					const real_t followDistSquared = static_cast<real_t>(followDist) * followDist;
					const real_t followDx = my->x - followx;
					const real_t followDy = my->y - followy;
					const real_t followDistanceSquared = followDx * followDx + followDy * followDy;
					if ( followDistanceSquared > followDistSquared )
					{
						bool doFollow = true;
						if ( my->monsterTarget != 0 )
						{
							doFollow = my->isFollowerFreeToPathToPlayer(myStats, currentTarget);
						}

						if ( doFollow )
						{
							if ( isSpecialAllyFollower )
							{
								my->monsterSetPathToLocation(static_cast<int>(followx) / 16, static_cast<int>(followy) / 16, 0,
									GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW2);
							}
							else
							{
								std::pair<int, int> followPos;
								if ( monsterAllyFormations.getFollowLocation(myUid, leaderUid, followPos) )
								{
									my->monsterSetPathToLocation(followPos.first, followPos.second, 2,
										GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW2);
								}
							}
							my->monsterState = MONSTER_STATE_HUNT; // hunt state
							if ( previousMonsterState != my->monsterState )
							{
								serverUpdateEntitySkill(my, 0);
							}
							return;
						}
					}
					else if ( !isSpecialAllyFollower )
					{
						bool doFollow = true;
						if ( my->monsterTarget != 0 )
						{
							doFollow = my->isFollowerFreeToPathToPlayer(myStats, currentTarget);
						}

						if ( doFollow )
						{
							double tangent = atan2( leaderY - my->y, leaderX - my->x );
							Entity* ohitentity = hit.entity;
							bool oldPassable = leader->flags[PASSABLE]; // hack for ghosts
							leader->flags[PASSABLE] = false;
							lineTrace(my, my->x, my->y, tangent, sightranges[myStats->type], 0, true);
							leader->flags[PASSABLE] = oldPassable;
							if ( hit.entity != leader )
							{
								my->monsterReleaseAttackTarget();
								std::pair<int, int> followPos;
								if ( monsterAllyFormations.getFollowLocation(myUid, leaderUid, followPos) )
								{
									if ( my->monsterSetPathToLocation(followPos.first, followPos.second, 1,
										GeneratePathTypes::GENERATE_PATH_ALLY_FOLLOW) )
									{
										my->monsterState = MONSTER_STATE_HUNT; // hunt state
									}
									if ( previousMonsterState != my->monsterState )
									{
										serverUpdateEntitySkill(my, 0);
										if ( my->monsterAllyIndex > 0 && my->monsterAllyIndex < MAXPLAYERS )
										{
											serverUpdateEntitySkill(my, 1); // update monsterTarget for player leaders.
										}
									}
								}
								return;
							}
							hit.entity = ohitentity;
						}
					}
				}
			}

			entity = currentTarget;
			if ( entity != NULL )
			{
				if ( entity->behavior == &actPlayer && myStats->type != DUMMYBOT )
				{
					assailant[entity->skill[2]] = true; // as long as this is active, combat music doesn't turn off
					assailantTimer[entity->skill[2]] = COMBAT_MUSIC_COOLDOWN;
				}
			}
			if ( my->children.first != NULL )
			{
				if ( my->children.first->element != NULL )
				{
					path = (list_t*)my->children.first->element;
					if ( path->first != NULL && !myStats->getEffectActiveUnchecked(EFF_ROOTED) )
					{
						auto pathnode = (pathnode_t*)path->first->element;
					const real_t pathDx = pathnode->y * 16 + 8 - my->y;
					const real_t pathDy = pathnode->x * 16 + 8 - my->x;
					if ( pathDx * pathDx + pathDy * pathDy <= 2 * 2 )
						{
							list_RemoveNode(path->first);
							if ( local_rng.rand() % 8 == 0 )
							{
								if ( !MONSTER_SOUND )
								{
									if ( myStats->type != MINOTAUR )
									{
							if ( !myPlayerLeader || (myPlayerLeader && local_rng.rand() % 3 == 0) )
										{
											MONSTER_SOUND = playSoundEntity(my, MONSTER_IDLESND + (local_rng.rand() % MONSTER_IDLEVAR), 128);
										}
									}
									else
									{
										for ( int c = 0; c < MAXPLAYERS; c++ )
										{
											if ( c == 0 )
											{
												MONSTER_SOUND = playSoundPlayer( c, MONSTER_IDLESND + (local_rng.rand() % MONSTER_IDLEVAR), 128 );
											}
											else
											{
												playSoundPlayer( c, MONSTER_IDLESND + (local_rng.rand() % MONSTER_IDLEVAR), 128 );
											}
										}
									}
								}
							}
						}
						else
						{
							// move monster
							tangent = atan2( pathnode->y * 16 + 8 - my->y, pathnode->x * 16 + 8 - my->x );
							const real_t pathTangentCos = cos(tangent);
							const real_t pathTangentSin = sin(tangent);
							int myDex = statGetDEX(myStats, my);
							if ( myHasPlayerOwner )
							{
								if ( myStats->type == DUCK_SMALL )
								{
									if ( entity )
									{
										const real_t entityDX = my->x - entity->x;
										const real_t entityDY = my->y - entity->y;
										if ( entity->playableFloor != my->playableFloor
											|| entityDX * entityDX + entityDY * entityDY > TOUCHRANGE * TOUCHRANGE )
										{
											myDex += 2;
										}
									}
								}
								myDex = std::min(myDex, MONSTER_ALLY_DEXTERITY_SPEED_CAP);
							}
							real_t maxVelX = pathTangentCos * .045 * (myDex + 10) * weightratio;
							real_t maxVelY = pathTangentSin * .045 * (myDex + 10) * weightratio;
							if ( myStats->getEffectActiveUnchecked(EFF_KNOCKBACK) )
							{
								my->monsterHandleKnockbackVelocity(tangent, weightratio);
							}
							else
							{
								MONSTER_VELX = maxVelX;
								MONSTER_VELY = maxVelY;
							}
							dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
							my->handleKnockbackDamage(*myStats, hit.entity);
			if ( hit.entity != NULL )
			{
				const auto pathCollisionHitEntityBehavior = hit.entity->behavior;
				const Uint32 pathCollisionHitEntityUid = hit.entity->getUID();
								if ( pathCollisionHitEntityBehavior == &actDoor || pathCollisionHitEntityBehavior == &actIronDoor )
								{
									// opens the door if unlocked and monster can do it
					if ( !hit.entity->doorLocked && statGetINT(myStats, my) > -2 )
									{
										if ( !hit.entity->doorDir && !hit.entity->doorStatus )
										{
											hit.entity->doorStatus = 1 + (my->x > hit.entity->x);
											playSoundEntity(hit.entity, 21, 96);
										}
										else if ( hit.entity->doorDir && !hit.entity->doorStatus )
										{
											hit.entity->doorStatus = 1 + (my->y < hit.entity->y);
											playSoundEntity(hit.entity, 21, 96);
										}
									}
									else if ( pathCollisionHitEntityBehavior == &actIronDoor )
									{
										if ( myStats->type == MINOTAUR )
										{
											hit.entity->doorHealth = 0;    // minotaurs smash doors instantly
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
											my->monsterAttackTime = 0;
											my->monsterHitTime = 0;

											playSoundEntity(hit.entity, 28, 64);
											if ( hit.entity->doorHealth <= 0 )
											{
												// set direction of splinters
												if ( !hit.entity->doorDir )
												{
													hit.entity->doorSmacked = (my->x > hit.entity->x);
												}
												else
												{
													hit.entity->doorSmacked = (my->y < hit.entity->y);
												}
											}
										}
										else
										{
											++my->monsterPathCount;
											if ( my->monsterPathCount > 50 )
											{
												my->monsterPathCount = 0;
												//messagePlayer(0, MESSAGE_DEBUG, "remaking path!");
												my->monsterMoveBackwardsAndPath(true);
											}
										}
									}
									else
									{
										// can't open door, so break it down
										my->monsterHitTime++;
										if ( my->monsterHitTime >= HITRATE )
										{
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
											my->monsterAttackTime = 0;
											my->monsterHitTime = 0;
											hit.entity->doorHealth--; // decrease door health
											if ( myStats->STR > 20 )
											{
												hit.entity->doorHealth -= static_cast<int>(std::max((myStats->STR - 20), 0) / 3); // decrease door health
												hit.entity->doorHealth = std::max(hit.entity->doorHealth, 0);
											}
											if ( myStats->type == MINOTAUR )
											{
												hit.entity->doorHealth = 0;    // minotaurs smash doors instantly
											}
												updateEnemyBar(my, hit.entity, pathCollisionHitEntityBehavior == &actIronDoor ? Language::get(6414) : Language::get(674),
												hit.entity->doorHealth, hit.entity->doorMaxHealth,
												false, DamageGib::DMG_DEFAULT);
											playSoundEntity(hit.entity, 28, 64);
											if ( hit.entity->doorHealth <= 0 )
											{
												// set direction of splinters
												if ( !hit.entity->doorDir )
												{
													hit.entity->doorSmacked = (my->x > hit.entity->x);
												}
												else
												{
													hit.entity->doorSmacked = (my->y < hit.entity->y);
												}
											}
										}
									}
								}
								else if ( pathCollisionHitEntityBehavior == &actFurniture )
								{
									// break it down!
									my->monsterHitTime++;
									if ( my->monsterHitTime >= HITRATE )
									{
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
										my->monsterAttackTime = 0;
										my->monsterHitTime = HITRATE / 4;
										hit.entity->furnitureHealth--; // decrease door health
										if ( myStats->STR > 20 )
										{
											hit.entity->furnitureHealth -= static_cast<int>(std::max((myStats->STR - 20), 0) / 3); // decrease door health
											hit.entity->furnitureHealth = std::max(hit.entity->furnitureHealth, 0);
										}
										if ( myStats->type == MINOTAUR )
										{
											hit.entity->furnitureHealth = 0;    // minotaurs smash furniture instantly
										}
										playSoundEntity(hit.entity, 28, 64);
									}
								}
								else if ( hit.entity->isDamageableCollider() && myStats->type != GYROBOT && myStats->type != BAT_SMALL )
								{
									// break it down!
									my->monsterHitTime++;
									if ( my->monsterHitTime >= HITRATE )
									{
										if ( !hasrangedweapon )
										{
								my->monsterAttack = my->getAttackPose(myStats); // random attack motion
										}
										my->monsterHitTime = HITRATE / 4;
										my->monsterAttackTime = 0;
										int damage = 2 + local_rng.rand() % 3;
										damage += std::max(0, myStats->STR / 8);

										hit.entity->colliderCurrentHP -= damage;
										hit.entity->colliderKillerUid = 0;

										int sound = 28;
										if ( hit.entity->getColliderSfxOnHit() > 0 )
										{
											sound = hit.entity->getColliderSfxOnHit();
										}
										playSoundEntity(hit.entity, sound, 64);
									}
								}
								else if ( pathCollisionHitEntityBehavior == &actChest && myStats->type == MINOTAUR )
								{
									hit.entity->skill[3] = 0; // chestHealth
								}
								else if ( pathCollisionHitEntityBehavior == &actChest )
								{
									Entity* ohitentity = hit.entity;
										real_t slipFactor = sqrt(my->vel_x * my->vel_x + my->vel_y * my->vel_y);
									if ( hit.side == VERTICAL )
									{
										if ( my->vel_x > 0.0 )
										{
											clipMove(&my->x, &my->y, slipFactor, 0.0, my);
										}
										else
										{
											clipMove(&my->x, &my->y, -slipFactor, 0.0, my);
										}
									}
									else if ( hit.side == HORIZONTAL )
									{
										if ( my->vel_y > 0.0 )
										{
											clipMove(&my->x, &my->y, 0.0, slipFactor, my);
										}
										else
										{
											clipMove(&my->x, &my->y, 0.0, -slipFactor, my);
										}
									}

									++my->monsterPathCount;
									if ( my->monsterPathCount > 50 )
									{
										my->monsterPathCount = 0;
										//messagePlayer(0, MESSAGE_DEBUG, "remaking path!");
										my->monsterMoveBackwardsAndPath(true);
									}
								}
								else if ( hit.entity->isDamageableCollider() && myStats->type == MINOTAUR )
								{
									hit.entity->colliderCurrentHP = 0;
									hit.entity->colliderKillerUid = 0;
								}
								else if ( (pathCollisionHitEntityBehavior == &actBoulder || pathCollisionHitEntityBehavior == &::actDaedalusShrine) && !hit.entity->flags[PASSABLE] && myStats->type == MINOTAUR )
								{
									// asplode the rock
									magicDig(nullptr, nullptr, 0, 1);
									hit.entity = nullptr;
								}
								else if ( pathCollisionHitEntityBehavior == &actMonster )
								{
									Stat* yourStats = hit.entity->getStats();
					if ( pathCollisionHitEntityUid == my->monsterTarget )
									{
										//TODO: Refactor with setMonsterStateAttack().
										my->monsterState = MONSTER_STATE_ATTACK; // charge state

										// this is when a monster is bumps into it's known target.
										// let's to be ready to strike.
										// otherwise, we bumped into a new unexpected target, don't modify hitTime
										if ( hasrangedweapon )
										{
											// 120 ms reaction time
											if ( my->monsterHitTime < HITRATE )
											{
												if ( myStats->weapon && itemCategory(myStats->weapon) == SPELLBOOK )
												{
													my->monsterHitTime = std::max(HITRATE, my->monsterHitTime);
												}
												else
												{
													my->monsterHitTime = std::max(HITRATE - 6, my->monsterHitTime);
												}
											}
											else
											{
												// bows have 2x hitrate time compared to standard weapons.
												my->monsterHitTime = std::max(2 * HITRATE - 6, my->monsterHitTime);
											}
										}
										else
										{
											// melee 240ms
											my->monsterHitTime = std::max(HITRATE - 12, my->monsterHitTime);
										}
										/*if ( myStats->type == DUCK_SMALL )
										{
											my->monsterHitTime = 0;
										}*/
										//messagePlayer(0, "bump1 -> attack, %d", my->monsterHitTime);
									}
									else if ( yourStats )
									{
									if ( !my->checkEnemy(hit.entity, myStats, yourStats) )
										{
											// would you kindly move out of the way, sir?
											if ( !monsterMoveAside(hit.entity, my) )
											{
												my->monsterState = MONSTER_STATE_PATH;    // try something else and remake path
											}
											++my->monsterPathCount;
											if ( my->monsterPathCount > 100 )
											{
												my->monsterPathCount = 0;
												//messagePlayer(0, "running into monster like a fool!");
												my->monsterMoveBackwardsAndPath();
											}
										}
									else
										{
											// charge state
											Entity& attackTarget = *hit.entity;
											my->monsterAcquireAttackTarget(attackTarget, MONSTER_STATE_ATTACK);
										}
									}
								}
				else if ( pathCollisionHitEntityBehavior == &actPlayer )
								{
								if ( my->checkEnemy(hit.entity) )
									{
										// charge state
										Entity& attackTarget = *hit.entity;
						if ( my->monsterTarget == pathCollisionHitEntityUid )
										{
											// this is when a monster is bumps into it's known target.
											// let's to be ready to strike.
											// otherwise, we bumped into a new unexpected target, don't modify hitTime
											if ( hasrangedweapon )
											{
												// 120 ms reaction time
												if ( my->monsterHitTime < HITRATE )
												{
													if ( myStats->weapon && itemCategory(myStats->weapon) == SPELLBOOK )
													{
														my->monsterHitTime = std::max(HITRATE, my->monsterHitTime);
													}
													else
													{
														my->monsterHitTime = std::max(HITRATE - 6, my->monsterHitTime);
													}
												}
												else
												{
													// bows have 2x hitrate time compared to standard weapons.
													my->monsterHitTime = std::max(2 * HITRATE - 6, my->monsterHitTime);
												}
											}
											else
											{
												// melee 240ms
												my->monsterHitTime = std::max(HITRATE - 12, my->monsterHitTime);
											}
										}
										//messagePlayer(0, "bump2 -> attack, %d", my->monsterHitTime);
										my->monsterAcquireAttackTarget(attackTarget, MONSTER_STATE_ATTACK);
										/*if ( myStats->type == DUCK_SMALL )
										{
											my->monsterHitTime = 0;
										}*/
									}
									else
									{
										my->monsterState = MONSTER_STATE_PATH; // try something else and remake path
									}
								}
								else
								{
									my->monsterState = MONSTER_STATE_PATH; // remake path
									if ( myStats->type != LICH_FIRE && myStats->type != LICH_ICE )
									{
						if ( pathCollisionHitEntityBehavior == &actGate || pathCollisionHitEntityBehavior == &actBoulder
							 )
						{
							++my->monsterPathCount;
							if ( pathCollisionHitEntityBehavior == &actBoulder )
											{
												my->monsterPathCount += 5;
											}
											if ( my->monsterPathCount > 100 )
											{
												my->monsterPathCount = 0;
												//messagePlayer(0, MESSAGE_DEBUG, "remaking path!");
												my->monsterMoveBackwardsAndPath();
											}
										}
										else
										{
											my->monsterPathCount = 0;
											//messagePlayer(0, MESSAGE_DEBUG, "remaking path 2!");
										}
									}
								}
							}
							else
							{
								if ( dist2 <= 0.1 )
								{
									my->monsterState = MONSTER_STATE_PATH;    // remake path
								}
							}

							// rotate monster
							if ( myStats->getEffectActiveUnchecked(EFF_KNOCKBACK) )
							{
								// in knockback, the velocitys change sign from negative/positive or positive/negative.
								// this makes monsters moonwalk if the direction to rotate is assumed the same.
								// so we compare goal velocity direction (sin or cos(tangent)) and see if we've reached that sign.

								int multX = 1;
								int multY = 1;
								if ( pathTangentCos >= 0 == MONSTER_VELX > 0 )
								{
									// same sign.
									multX = 1;
								}
								else
								{
									// opposite signed.
									multX = -1;
								}
								if ( pathTangentSin >= 0 == MONSTER_VELY > 0 )
								{
									// same sign.
									multY = 1;
								}
								else
								{
									// opposite signed.
									multY = -1;
								}
								dir = my->yaw - atan2(multY * MONSTER_VELY, multX * MONSTER_VELX);
							}
							else
							{
								dir = my->yaw - atan2(MONSTER_VELY, MONSTER_VELX);
							}

							if ( myStats->getEffectActiveUnchecked(EFF_SPIN) )
							{
								dir += my->monsterLookDir;
							}
							while ( dir >= PI )
							{
								dir -= PI * 2;
							}
							while ( dir < -PI )
							{
								dir += PI * 2;
							}
							my->yaw -= dir / 2;
							while ( my->yaw < 0 )
							{
								my->yaw += 2 * PI;
							}
							while ( my->yaw >= 2 * PI )
							{
								my->yaw -= 2 * PI;
							}
						}
					}
					else
					{
						Entity* target = uidToEntity(my->monsterTarget);
						if ( target )
						{
							my->lookAtEntity(*target);
							/*if ( myStats->type == SHADOW )
							{
								messagePlayer(0, "[SHADOW] No path #1: Resetting to wait state.");
							}*/
						}

						if ( path->first != NULL && myStats->getEffectActiveUnchecked(EFF_ROOTED) )
						{
							// keep path while rooted
						}
						else
						{
							my->monsterState = MONSTER_STATE_WAIT; // no path, return to wait state

							Stat* targetStats = (target && target->behavior != &actDeathGhost) ? target->getStats() : nullptr;
			if ( target && ((targetStats && targetStats->type == DUCK_SMALL) || target->behavior == &actDeathGhost)
				&& myStats->getEffectActiveUnchecked(EFF_DISORIENTED) )
			{
				const real_t targetDeltaX = my->x - target->x;
				const real_t targetDeltaY = my->y - target->y;
				if ( my->playableFloor == target->playableFloor
					&& targetDeltaX * targetDeltaX + targetDeltaY * targetDeltaY < STRIKERANGE * STRIKERANGE )
								{
									if ( targetStats && targetStats->type == DUCK_SMALL )
									{
										if ( target->monsterAttack == 0 )
										{
											if ( local_rng.rand() % 4 == 0 )
											{
												// dodge anim
												target->attack(local_rng.rand() % 2 ? MONSTER_POSE_MELEE_WINDUP2 : MONSTER_POSE_MELEE_WINDUP3, 0, nullptr);
											}
										}
									}

									my->monsterAttack = my->getAttackPose(myStats); // random attack motion
									my->monsterAttackTime = 0;
									my->monsterHitTime = std::max(my->monsterHitTime, HITRATE / 4);
									serverUpdateEntitySkill(my, 9);
									serverUpdateEntitySkill(my, 8);
								}
							}
						}
						if ( !target && myStats->type == MIMIC )
						{
							mimicResetIdle(my);
						}
						else if ( !target && myStats->type == BAT_SMALL )
						{
							batResetIdle(my);
						}
						else if ( my->monsterAllyState == ALLY_STATE_MOVETO )
						{
							if ( my->monsterAllyInteractTarget != 0 )
							{
								//messagePlayer(0, "Interacting with a target!");
								if ( my->monsterAllySetInteract() )
								{
									if ( myStats->type == GYROBOT )
									{
										my->monsterSpecialState = GYRO_INTERACT_LANDING;
										my->monsterState = MONSTER_STATE_WAIT;
										serverUpdateEntitySkill(my, 33); // for clients to keep track of animation
									}
									else
									{

										if ( my->monsterAllyIndex >= 0 && FollowerMenu[my->monsterAllyIndex].entityToInteractWith
											&& FollowerMenu[my->monsterAllyIndex].entityToInteractWith->behavior == &actItem )
										{
											//my->handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM);
										}
										else
										{
											my->handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_OTHER);
										}
										my->monsterAllyInteractTarget = 0;
										my->monsterAllyState = ALLY_STATE_DEFAULT;
										if ( target )
										{
											if ( target->behavior == &actTeleporter || target->behavior == &actTeleportShrine )
											{
												my->monsterAllyState = ALLY_STATE_DEFEND;
												my->createPathBoundariesNPC(5);
											}
										}
									}
								}
							}
							else
							{
				//messagePlayer(0, "Sent a move to command, defending here!");
				// scan for enemies after reaching move point.
				const real_t sightRange = sightranges[myStats->type];
				const real_t sightRangeSquared = sightRange * sightRange;
				real_t distanceSquared = sightRangeSquared;
				for ( node = map.creatures->first; node != nullptr; node = node->next )
				{
					Entity* target = (Entity*)node->element;
					if ( target && target->behavior == &actMonster && !target->isInertMimic() )
					{
						const real_t oldDistanceSquared = distanceSquared;
						const real_t dx = my->x - target->x;
						const real_t dy = my->y - target->y;
						const real_t candidateDistanceSquared = dx * dx + dy * dy;
						if ( candidateDistanceSquared < sightRangeSquared
							&& candidateDistanceSquared <= oldDistanceSquared
							&& my->checkEnemy(target, myStats) )
						{
							distanceSquared = candidateDistanceSquared;
							double tangent = atan2(target->y - my->y, target->x - my->x);
											lineTrace(my, my->x, my->y, tangent, sightRange, linetraceTargetEnemyFlags, false);
											if ( hit.entity == target )
											{
												my->monsterLookTime = 1;
												my->monsterMoveTime = local_rng.rand() % 10 + 1;
												my->monsterLookDir = tangent;
												break;
											}
										}
									}
								}
								my->monsterAllyState = ALLY_STATE_DEFEND;
								my->createPathBoundariesNPC(5);
								if ( myStats->type == GYROBOT && my->monsterSpecialState == GYRO_RETURN_PATHING )
								{
									my->monsterSpecialState = GYRO_RETURN_LANDING;
									my->monsterState = MONSTER_STATE_WAIT;
									serverUpdateEntitySkill(my, 33); // for clients to keep track of animation
									playSoundEntity(my, 449, 128);
								}
							}

							if ( my->monsterAllyState != ALLY_STATE_MOVETO )
							{
								serverUpdateEntitySkill(my, 43); // update monsterAllyState
							}
						}
						else if ( !target && myHasPlayerOwner )
						{
							// scan for enemies after reaching move point.
							const real_t sightRange = sightranges[myStats->type];
							const real_t sightRangeSquared = sightRange * sightRange;
							real_t distanceSquared = sightRangeSquared;
						for ( node = map.creatures->first; node != nullptr; node = node->next )
						{
							Entity* target = (Entity*)node->element;
							if ( target && target->behavior == &actMonster && !target->isInertMimic() )
							{
								const real_t oldDistanceSquared = distanceSquared;
								const real_t dx = my->x - target->x;
								const real_t dy = my->y - target->y;
								const real_t candidateDistanceSquared = dx * dx + dy * dy;
								if ( candidateDistanceSquared < sightRangeSquared
									&& candidateDistanceSquared <= oldDistanceSquared
									&& my->checkEnemy(target, myStats) )
								{
									distanceSquared = candidateDistanceSquared;
									double tangent = atan2(target->y - my->y, target->x - my->x);
										lineTrace(my, my->x, my->y, tangent, sightRange, linetraceTargetEnemyFlags, false);
										if ( hit.entity == target )
										{
											my->monsterLookTime = 1;
											my->monsterMoveTime = local_rng.rand() % 10 + 1;
											my->monsterLookDir = tangent;
											break;
										}
									}
								}
							}
						}
					}
				}
				else
				{
					Entity* target = uidToEntity(my->monsterTarget);
					if ( target )
					{
						double tangent = atan2( target->y - my->y, target->x - my->x );
						my->monsterLookTime = 1;
						my->monsterMoveTime = local_rng.rand() % 10 + 1;
						my->monsterLookDir = tangent;
						/*if ( myStats->type == SHADOW )
						{
							messagePlayer(0, "[SHADOW] No path #2: Resetting to wait state.");
						}*/
					}
					my->monsterState = MONSTER_STATE_WAIT; // no path, return to wait state
					if ( !target && myStats->type == MIMIC )
					{
						mimicResetIdle(my);
					}
					else if ( my->monsterAllyState == ALLY_STATE_MOVETO )
					{
						//messagePlayer(0, "Couldn't reach, retrying.");
						if ( target )
						{
							if ( my->monsterAllySetInteract() )
							{
								if ( myStats->type == GYROBOT )
								{
									my->monsterSpecialState = GYRO_INTERACT_LANDING;
									my->monsterState = MONSTER_STATE_WAIT;
									serverUpdateEntitySkill(my, 33); // for clients to keep track of animation
								}
								else
								{
									// we found our interactable within distance.
									//messagePlayer(0, "Found my interactable.");
									if ( my->monsterAllyIndex >= 0 && FollowerMenu[my->monsterAllyIndex].entityToInteractWith
										&& FollowerMenu[my->monsterAllyIndex].entityToInteractWith->behavior == &actItem )
									{
										//my->handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM);
									}
									else
									{
										my->handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_OTHER);
									}
									my->monsterAllyInteractTarget = 0;

									if ( target && (target->behavior == &actTeleporter || target->behavior == &actTeleportShrine) )
									{
										my->monsterAllyState = ALLY_STATE_DEFEND;
										my->createPathBoundariesNPC(5);
									}
									else
									{
										my->monsterAllyState = ALLY_STATE_DEFAULT;
									}
								}
							}
							else if ( my->monsterSetPathToLocation(static_cast<int>(target->x / 16), static_cast<int>(target->y / 16), 1,
								GeneratePathTypes::GENERATE_PATH_INTERACT_MOVE) ) // try closest tiles
							{
								my->monsterState = MONSTER_STATE_HUNT;
								my->monsterAllyState = ALLY_STATE_MOVETO;
								//messagePlayer(0, "Moving to my interactable!.");
								my->handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVETO_REPATH);
							}
							else if ( my->monsterSetPathToLocation(static_cast<int>(target->x / 16), static_cast<int>(target->y / 16), 2,
								GeneratePathTypes::GENERATE_PATH_INTERACT_MOVE) ) // expand search
							{
								my->monsterState = MONSTER_STATE_HUNT;
								my->monsterAllyState = ALLY_STATE_MOVETO;
								//messagePlayer(0, "Moving to my interactable!.");
								my->handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVETO_REPATH);
							}
							else
							{
								// no path possible, give up.
								//messagePlayer(0, "I can't get to my target.");
								my->handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVETO_FAIL);
								my->monsterAllyInteractTarget = 0;
								my->monsterAllyState = ALLY_STATE_DEFAULT;
							}
						}
						else
						{
							//messagePlayer(0, "Issued move command, defending here.");
							// scan for enemies after reaching move point.
							const real_t sightRange = sightranges[myStats->type];
							const real_t sightRangeSquared = sightRange * sightRange;
							real_t distanceSquared = sightRangeSquared;
							for ( node = map.creatures->first; node != nullptr; node = node->next )
							{
								Entity* target = (Entity*)node->element;
								if ( target && target->behavior == &actMonster && !target->isInertMimic() && my->checkEnemy(target, myStats) )
								{
								const real_t oldDistanceSquared = distanceSquared;
								const real_t dx = my->x - target->x;
								const real_t dy = my->y - target->y;
								distanceSquared = dx * dx + dy * dy;
								if ( distanceSquared < sightRangeSquared && distanceSquared <= oldDistanceSquared )
									{
										double tangent = atan2(target->y - my->y, target->x - my->x);
										lineTrace(my, my->x, my->y, tangent, sightRange, linetraceTargetEnemyFlags, false);
										if ( hit.entity == target )
										{
											my->monsterLookTime = 1;
											my->monsterMoveTime = local_rng.rand() % 10 + 1;
											my->monsterLookDir = tangent;
											break;
										}
									}
								}
							}
							my->monsterAllyState = ALLY_STATE_DEFEND;
							my->createPathBoundariesNPC(5);
						}

						if ( my->monsterAllyState != ALLY_STATE_MOVETO )
						{
							serverUpdateEntitySkill(my, 43); // update monsterAllyState
						}
					}
				}
			}
			else
			{
				Entity* target = uidToEntity(my->monsterTarget);
				if ( target )
				{
					double tangent = atan2( target->y - my->y, target->x - my->x );
					my->monsterLookTime = 1;
					my->monsterMoveTime = local_rng.rand() % 10 + 1;
					my->monsterLookDir = tangent;
					/*if ( myStats->type == SHADOW )
					{
						messagePlayer(0, "[SHADOW] No path #3: Resetting to wait state.");
					}*/
				}
				my->monsterState = MONSTER_STATE_WAIT; // no path, return to wait state
				//TODO: Replace with lookAtEntity();
			}
		}
		else if ( my->monsterState == MONSTER_STATE_TALK )     //Begin talk state
		{
			MONSTER_VELX = 0;
			MONSTER_VELY = 0;

			// turn towards target
			Entity* target = uidToEntity(my->monsterTarget);
			if ( target != NULL )
			{
				dir = my->yaw - atan2( target->y - my->y, target->x - my->x );
				while ( dir >= PI )
				{
					dir -= PI * 2;
				}
				while ( dir < -PI )
				{
					dir += PI * 2;
				}

				if ( myStats->getEffectActiveUnchecked(EFF_SPIN) )
				{
					dir += my->monsterLookDir;
				}
				my->yaw -= dir / 2;
				while ( my->yaw < 0 )
				{
					my->yaw += 2 * PI;
				}
				while ( my->yaw >= 2 * PI )
				{
					my->yaw -= 2 * PI;
				}

				// Custom/NPC conversations end once the player moves more than one map tile away.
				const double talkDistanceX = my->x - target->x;
				const double talkDistanceY = my->y - target->y;
				constexpr double maximumTalkDistance = 32.0;
				if ( talkDistanceX * talkDistanceX + talkDistanceY * talkDistanceY
					> maximumTalkDistance * maximumTalkDistance )
				{
					my->monsterState = MONSTER_STATE_WAIT;
					my->monsterTarget = 0;
					int player = -1;
					if ( target && target->behavior == &actPlayer )
					{
						player = target->skill[2];
					}
					if ( player >= 0 && players[player]->isLocalPlayer() )
					{
						players[player]->closeAllGUIs(CLOSEGUI_ENABLE_SHOOTMODE, CLOSEGUI_CLOSE_ALL);
					}
					else if ( player > 0 && !players[player]->isLocalPlayer() )
					{
						// inform client of abandonment
						strcpy((char*)net_packet->data, "SHPC");
						SDLNet_Write32(myUid, &net_packet->data[4]);
						net_packet->address.host = net_clients[player - 1].host;
						net_packet->address.port = net_clients[player - 1].port;
						net_packet->len = 8;
						sendPacketSafe(net_sock, -1, net_packet, player - 1);
					}
				}
			}
			else
			{
				// abandon conversation
				my->monsterState = MONSTER_STATE_WAIT;
				my->monsterTarget = 0;
			}
		} //End talk state
		else if ( my->monsterState == MONSTER_STATE_LICH_DODGE )     // dodge state (herx)
		{
			double dist = 0;
			dist = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
			if ( dist * dist != MONSTER_VELX * MONSTER_VELX + MONSTER_VELY * MONSTER_VELY )   // hit obstacle
			{
				my->monsterSpecialTimer = 60;
				if ( local_rng.rand() % 2 )
				{
					my->monsterState = MONSTER_STATE_WAIT; // wait state
				}
				else
				{
					my->monsterState = MONSTER_STATE_LICH_SUMMON; // summoning state
				}
			}
			else
			{
				my->monsterSpecialTimer++;
				if ( my->monsterSpecialTimer > 20 )
				{
					my->monsterSpecialTimer = 60;
					if ( local_rng.rand() % 2 )
					{
						my->monsterState = MONSTER_STATE_WAIT; // wait state
					}
					else
					{
						my->monsterState = MONSTER_STATE_LICH_SUMMON; // summoning state
					}
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_LICH_SUMMON )     // summoning state (herx)
		{
			MONSTER_ATTACK = 1;
			MONSTER_ATTACKTIME = 0;
			if ( my->monsterSpecialTimer )
			{
				my->monsterSpecialTimer--;
			}
			else
			{
				my->monsterSpecialTimer = 60;
				my->monsterState = MONSTER_STATE_WAIT; // wait state
				playSoundEntity(my, 166, 128);

				Monster creature = NOTHING;
				switch ( local_rng.rand() % 5 )
				{
					case 0:
					case 1:
						creature = CREATURE_IMP;
						break;
					case 2:
					case 3:
					case 4:
						creature = DEMON;
						break;
				}
				if ( creature != DEMON )
				{
					if ( Entity* summon = summonMonster(creature, ((int)(my->x / 16)) * 16 + 8, ((int)(my->y / 16)) * 16 + 8) )
					{
						summon->inheritSpatialContextFrom(my);
						if ( Stat* summonStats = summon->getStats() )
						{
							summonStats->monsterNoDropItems = 1;
							summonStats->MISC_FLAGS[STAT_FLAG_DISABLE_MINIBOSS] = 1;
							summonStats->LVL = 5;
							std::string lich_num_summons = myStats->getAttribute("lich_num_summons");
							if ( lich_num_summons == "" )
							{
								myStats->setAttribute("lich_num_summons", "1");
							}
							else
							{
								int numSummons = std::stoi(lich_num_summons);
								if ( numSummons >= 25 )
								{
									summonStats->MISC_FLAGS[STAT_FLAG_XP_PERCENT_AWARD] = 1;
								}
								++numSummons;
								myStats->setAttribute("lich_num_summons", std::to_string(numSummons));
							}
						}
					}
				}
				if ( Entity* summon = summonMonster(creature, ((int)(my->x / 16)) * 16 + 8, ((int)(my->y / 16)) * 16 + 8) )
				{
					summon->inheritSpatialContextFrom(my);
					if ( Stat* summonStats = summon->getStats() )
					{
						summonStats->monsterNoDropItems = 1;
						summonStats->MISC_FLAGS[STAT_FLAG_DISABLE_MINIBOSS] = 1;
						summonStats->LVL = 5;
						std::string lich_num_summons = myStats->getAttribute("lich_num_summons");
						if ( lich_num_summons == "" )
						{
							myStats->setAttribute("lich_num_summons", "1");
						}
						else
						{
							int numSummons = std::stoi(lich_num_summons);
							if ( numSummons >= 25 )
							{
								summonStats->MISC_FLAGS[STAT_FLAG_XP_PERCENT_AWARD] = 1;
							}
							++numSummons;
							myStats->setAttribute("lich_num_summons", std::to_string(numSummons));
						}
					}
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_LICH_DEATH )     // lich death state
		{
			my->yaw += .5; // rotate
			if ( my->yaw >= PI * 2 )
			{
				my->yaw -= PI * 2;
			}
			MONSTER_ATTACK = 1;
			MONSTER_ATTACKTIME = 0;
			if ( my->monsterSpecialTimer == 0 )
			{
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				for ( int c = 0; c < MAXPLAYERS; c++ )
				{
					playSoundPlayer(c, 186, 128);
				}
			}
			if ( my->monsterSpecialTimer % 10 == 0 )
			{
				spawnExplosion(my->x - 8 + local_rng.rand() % 16, my->y - 8 + local_rng.rand() % 16, -4 + local_rng.rand() % 8);
			}
			my->monsterSpecialTimer++;
			if ( my->monsterSpecialTimer > 180 )
			{
				lichDie(my);
				return;
			}
		}
		else if ( my->monsterState == MONSTER_STATE_LICHFIRE_DIE 
			|| my->monsterState == MONSTER_STATE_LICHICE_DIE )     // lich death state
		{
			if ( my->monsterSpecialTimer < 100 )
			{
				my->yaw += .5; // rotate
				if ( my->yaw >= PI * 2 )
				{
					my->yaw -= PI * 2;
				}
			}
			//messagePlayer(0, "timer: %d", my->monsterSpecialTimer);
			if ( my->monsterSpecialTimer == 180 )
			{
				if ( myStats->type == LICH_FIRE )
				{
					my->monsterAttack = MONSTER_POSE_SPECIAL_WINDUP1;
				}
				else if ( myStats->type == LICH_ICE )
				{
					my->monsterAttack = MONSTER_POSE_SPECIAL_WINDUP2;
				}
				my->monsterAttackTime = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				for ( int c = 0; c < MAXPLAYERS; c++ )
				{
					if ( myStats->type == LICH_FIRE )
					{
						if ( multiplayer == SINGLE )
						{
							if ( c == clientnum )
							{
								playSoundPlayer(c, 376, 128); // only play sfx once in splitscreen
							}
						}
						else
						{
							playSoundPlayer(c, 376, 128);
						}
						messagePlayerColor(c, MESSAGE_WORLD, uint32ColorOrange, Language::get(2646));
					}
					else if ( myStats->type == LICH_ICE )
					{
						if ( multiplayer == SINGLE )
						{
							if ( c == clientnum )
							{
								playSoundPlayer(c, 381, 128); // only play sfx once in splitscreen
							}
						}
						else
						{
							playSoundPlayer(c, 381, 128);
						}
						messagePlayerColor(c, MESSAGE_WORLD, uint32ColorBaronyBlue, Language::get(2648));
					}
				}
			}
			if ( my->monsterSpecialTimer % 15 == 0 )
			{
				spawnExplosion(my->x - 8 + local_rng.rand() % 16, my->y - 8 + local_rng.rand() % 16, my->z -4 + local_rng.rand() % 8);
			}
			--my->monsterSpecialTimer;
			if ( my->monsterSpecialTimer <= 0 )
			{
				if ( myStats->type == LICH_FIRE )
				{
					lichFireDie(my);
					return;
				}
				else if ( myStats->type == LICH_ICE )
				{
					lichIceDie(my);
					return;
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_DEVIL_DEATH )     // devil death state
		{
			my->z += .5; // descend slowly
			MONSTER_ATTACK = 4;
			MONSTER_ATTACKTIME = 0;
			/*if( MONSTER_SPECIAL==0 ) {
				int c;
				for( c=0; c<MAXPLAYERS; c++ )
					playSoundPlayer(c,186,128);
			}*/
			const real_t devilDeathYawCos = cos(my->yaw);
			const real_t devilDeathYawSin = sin(my->yaw);
			const real_t devilDeathYawQuarterCos = -devilDeathYawSin;
			const real_t devilDeathYawQuarterSin = devilDeathYawCos;
			if ( my->monsterSpecialTimer == 0 )
			{
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				my->x += devilDeathYawQuarterCos * 2;
				my->y += devilDeathYawQuarterSin * 2;
			}
			else if ( my->monsterSpecialTimer % 2 == 0 )
			{
				my->x += devilDeathYawQuarterCos * 4;
				my->y += devilDeathYawQuarterSin * 4;
			}
			else
			{
				my->x -= devilDeathYawQuarterCos * 4;
				my->y -= devilDeathYawQuarterSin * 4;
			}
			if ( my->monsterSpecialTimer % 10 == 0 )
			{
				spawnExplosion(my->x - 24 + local_rng.rand() % 48, my->y - 24 + local_rng.rand() % 48, -16 + local_rng.rand() % 32);
			}
			my->monsterSpecialTimer++;
			if ( my->z > 96 )
			{
				devilDie(my);
				return;
			}
		}
		else if ( my->monsterState == MONSTER_STATE_DEVIL_TELEPORT )     // devil teleport state
		{
			my->flags[PASSABLE] = true;
			my->yaw += .1; // rotate
			if ( my->yaw >= PI * 2 )
			{
				my->yaw -= PI * 2;
			}
			my->z = std::min<int>(my->z + 1, 64); // descend
			MONSTER_ATTACK = 4;
			MONSTER_ATTACKTIME = 0;
			MONSTER_ARMBENDED = 1;
			if ( my->monsterSpecialTimer == 0 )
			{
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				serverUpdateEntitySkill(my, 10);
			}
			++my->monsterSpecialTimer;
			if ( my->z >= 64 )
			{
				node_t* node;
				std::vector<Entity*> eligibleTeleportTargets;
				for ( node = map.entities->first; node != nullptr; node = node->next )
				{
					Entity* entity = (Entity*)node->element;
					if ( entity->behavior == &actDevilTeleport )
					{
						if ( entity->x == my->x && entity->y == my->y )
						{
							continue;
						}
						switch ( entity->sprite )
						{
							case 72:
								if ( devilstate == 74 )
								{
									eligibleTeleportTargets.push_back(entity);
								}
								continue;
							case 73:
								if ( devilstate == 0 || devilstate == 72 )
								{
									eligibleTeleportTargets.push_back(entity);
								}
								continue;
							case 74:
								if ( devilstate == 73 )
								{
									eligibleTeleportTargets.push_back(entity);
								}
								continue;
							default:
								continue;
						}
					}
				}
				if ( !eligibleTeleportTargets.empty() )
				{
					const int targetIndex = local_rng.rand()
						% static_cast<int>(eligibleTeleportTargets.size());
					Entity* target = eligibleTeleportTargets[targetIndex];
					my->x = target->x;
					my->y = target->y;
					devilstate = target->sprite;
					devilacted = 0;
				}
				my->monsterSpecialTimer = 30;
				my->monsterState = MONSTER_STATE_DEVIL_RISING;
			}
		}
		else if ( my->monsterState == MONSTER_STATE_DEVIL_RISING )     // devil rising state (post-teleport)
		{
			if ( my->monsterSpecialTimer <= 0 )
			{
				my->z = std::max<int>(my->z - 1, -4); // ascend
			}
			else
			{
				--my->monsterSpecialTimer;
				if ( my->monsterSpecialTimer <= 0 )
				{
					if ( myStats->HP > 0 )
					{
						my->flags[PASSABLE] = false;
					}
					node_t* node;
					for ( node = map.creatures->first; node != nullptr; node = node->next ) //Since it only looks at entities that have stats, only creatures can have stats; don't iterate map.entities.
					{
						Entity* entity = (Entity*)node->element;
						if ( entity == my )
						{
							continue;
						}
						if ( entityInsideEntity(my, entity) )
						{
							Stat* stats = entity->getStats();
							if ( stats )
							{
								if ( stats->HP > 0 )
								{
									stats->HP = 0;
								}
							}
						}
					}
				}
			}
			if ( !devilroar )
			{
				if ( my->z <= -4 )
				{
					int j = local_rng.rand() % 5;
					int c;
					for ( c = 0; c < MAXPLAYERS; c++ )
					{
						playSoundPlayer(c, 204 + j, 64);
					}
					playSoundEntity(my, 204 + j, 128);
					devilroar = 1;
					MONSTER_ATTACK = 4;
					MONSTER_ATTACKTIME = 0;
					MONSTER_ARMBENDED = 1;
					serverUpdateEntitySkill(my, 8);
					serverUpdateEntitySkill(my, 9);
					serverUpdateEntitySkill(my, 10);
				}
				else
				{
					my->yaw += .1; // rotate
					if ( my->yaw >= PI * 2 )
					{
						my->yaw -= PI * 2;
					}
				}
			}
			else
			{
				node_t* tempNode;
				Entity* playertotrack = nullptr;
				constexpr real_t lowestDistSquared = 5000.0 * 5000.0;
				for ( tempNode = map.creatures->first; tempNode != nullptr; tempNode = tempNode->next ) //Only inspects players, so don't iterate map.entities.
				{
					Entity* tempEntity = (Entity*)tempNode->element;
					if ( tempEntity->behavior == &actPlayer )
					{
						const real_t deltaX = my->x - tempEntity->x;
						const real_t deltaY = my->y - tempEntity->y;
						if ( tempEntity->playableFloor == my->playableFloor
							&& deltaX * deltaX + deltaY * deltaY < lowestDistSquared )
						{
							playertotrack = tempEntity;
						}
					}
				}
				if ( playertotrack )
				{
					my->monsterTarget = playertotrack->getUID();
					my->monsterTargetX = playertotrack->x;
					my->monsterTargetY = playertotrack->y;
					MONSTER_VELX = my->monsterTargetX - my->x;
					MONSTER_VELY = my->monsterTargetY - my->y;
				}
				else
				{
					MONSTER_VELX = 0;
					MONSTER_VELY = 0;
				}

				// rotate monster
				dir = my->yaw - atan2( MONSTER_VELY, MONSTER_VELX );

				// To prevent the Entity's position from being updated by dead reckoning on the CLient, set the velocity to 0 after usage
				MONSTER_VELX = 0.0;
				MONSTER_VELY = 0.0;

				while ( dir >= PI )
				{
					dir -= PI * 2;
				}
				while ( dir < -PI )
				{
					dir += PI * 2;
				}
				my->yaw -= dir / 2;
				while ( my->yaw < 0 )
				{
					my->yaw += 2 * PI;
				}
				while ( my->yaw >= 2 * PI )
				{
					my->yaw -= 2 * PI;
				}

				if ( MONSTER_ATTACKTIME > 60 )
				{
					my->monsterState = MONSTER_STATE_ATTACK;
					MONSTER_ATTACK = 0;
					MONSTER_ATTACKTIME = 0;
					MONSTER_ARMBENDED = 0;
					serverUpdateEntitySkill(my, 8);
					serverUpdateEntitySkill(my, 9);
					serverUpdateEntitySkill(my, 10);
					devilroar = 0;
					MONSTER_VELX = 0;
					MONSTER_VELY = 0;
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_DEVIL_SUMMON )     // devil summoning state
		{
			MONSTER_ATTACK = 4;
			MONSTER_ATTACKTIME = 0;
			if ( my->monsterSpecialTimer == 0 )
			{
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
			}
			++my->monsterSpecialTimer;
			if ( my->monsterSpecialTimer == 20 ) // start the spawn animations
			{
				int numToSpawn = 2;
				int numPlayers = 0;
				alivePlayers.clear();
				for ( int c = 0; c < MAXPLAYERS; ++c )
				{
					if ( !client_disconnected[c] )
					{
						++numToSpawn;
						++numPlayers;
						if ( players[c] && players[c]->entity )
						{
							alivePlayers.push_back(c);
						}
					}
				}

				int spawnedShadows = 0;
				while ( numToSpawn > 0 )
				{
					if ( devilsummonedtimes % 2 == 1 && my->devilGetNumMonstersInArena(SHADOW) + spawnedShadows < numPlayers ) 
					{
						// odd numbered spawns.
						// let's make some shadows.
						if ( !alivePlayers.empty() )
						{
							int vectorEntry = local_rng.rand() % alivePlayers.size();
							my->devilSummonMonster(nullptr, SHADOW, 5, alivePlayers[vectorEntry]);
							alivePlayers.erase(alivePlayers.begin() + vectorEntry);
						}
						else
						{
							my->devilSummonMonster(nullptr, SHADOW, 9);
						}
						++spawnedShadows;
					}
					else
					{
						switch ( local_rng.rand() % 5 )
						{
							case 0:
							case 1:
								my->devilSummonMonster(nullptr, CREATURE_IMP, 9);
								break;
							case 2:
							case 3:
							case 4:
								my->devilSummonMonster(nullptr, DEMON, 7);
								break;
						}
					}
					--numToSpawn;
				}
				++devilsummonedtimes;
			}
			else if ( my->monsterSpecialTimer > 100 ) // end this state.
			{
				MONSTER_ATTACK = 0;
				MONSTER_ATTACKTIME = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				my->monsterSpecialTimer = 0;
				my->monsterState = MONSTER_STATE_ATTACK;
				node_t* tempNode;
				Entity* playertotrack = nullptr;
				constexpr real_t lowestDistSquared = 5000.0 * 5000.0;
				for ( tempNode = map.creatures->first; tempNode != nullptr; tempNode = tempNode->next ) //Only inspects players, so don't iterate map.entities. Technically, only needs to iterate through the players[] array, eh?
				{
					Entity* tempEntity = (Entity*)tempNode->element;
					if ( tempEntity->behavior == &actPlayer )
					{
						const real_t deltaX = my->x - tempEntity->x;
						const real_t deltaY = my->y - tempEntity->y;
						if ( tempEntity->playableFloor == my->playableFloor
							&& deltaX * deltaX + deltaY * deltaY < lowestDistSquared )
						{
							playertotrack = tempEntity;
						}
					}
				}
				if ( playertotrack )
				{
					my->monsterTarget = playertotrack->getUID();
					my->monsterTargetX = playertotrack->x;
					my->monsterTargetY = playertotrack->y;
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_DEVIL_BOULDER )     // devil boulder spawn state
		{
			int angle = -1;
			if ( (int)(my->x / 16) == 14 && (int)(my->y / 16) == 32 )
			{
				angle = 0;
			}
			else if ( (int)(my->x / 16) == 32 && (int)(my->y / 16) == 14 )
			{
				angle = 1;
			}
			else if ( (int)(my->x / 16) == 50 && (int)(my->y / 16) == 32 )
			{
				angle = 2;
			}
			else if ( (int)(my->x / 16) == 32 && (int)(my->y / 16) == 50 )
			{
				angle = 3;
			}
			int numLavaBoulders = 0;
			const auto isLavaLane = [](const int tile)
			{
				return (tile >= 22 && tile <= 24)
					|| (tile >= 31 && tile <= 33)
					|| (tile >= 40 && tile <= 42);
			};

			my->yaw = angle * PI / 2;
			my->monsterSpecialTimer++;
			if ( my->monsterSpecialTimer == 10 )
			{
				MONSTER_ATTACK = 1;
				MONSTER_ATTACKTIME = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);

				my->castOrbitingMagicMissile(SPELL_BLEED, 32.0, 0.0, 300);
				my->castOrbitingMagicMissile(SPELL_BLEED, 32.0, 2 * PI / 5, 300);
				my->castOrbitingMagicMissile(SPELL_BLEED, 32.0, 4 * PI / 5, 300);
				my->castOrbitingMagicMissile(SPELL_BLEED, 32.0, 6 * PI / 5, 300);
				my->castOrbitingMagicMissile(SPELL_BLEED, 32.0, 8 * PI / 5, 300);
			}
			if ( my->monsterSpecialTimer == 40 )
			{
				int c;
				double oyaw = my->yaw;
				for ( c = 0; c < 12; c++ )
				{
					my->yaw = ((double)c + ((local_rng.rand() % 100) / 100.f)) * (PI * 2) / 12.f;
					castSpell(myUid, &spell_fireball, true, false);
				}
				my->yaw = oyaw;
				for ( c = 0; c < 7; ++c )
				{
					if ( c == 6 && (angle == 1 || angle == 2) )
					{
						continue;
					}
					Entity* entity = newEntityWithSpatialContext(245, 1, map.entities, nullptr, my); // boulder
					entity->parent = myUid;
					if ( angle == 0 )
					{
						entity->x = (20 << 4) + 8;
						entity->y = (32 << 4) + 8 + 32 * c;
					}
					else if ( angle == 1 )
					{
						entity->x = (20 << 4) + 8 + 32 * c;
						entity->y = (20 << 4) + 8;
					}
					else if ( angle == 2 )
					{
						entity->x = (44 << 4) + 8;
						entity->y = (20 << 4) + 8 + 32 * c;
					}
					else if ( angle == 3 )
					{
						entity->x = (32 << 4) + 8 + 32 * c;
						entity->y = (44 << 4) + 8;
					}

					const int entityTileX = static_cast<int>(entity->x / 16);
					const int entityTileY = static_cast<int>(entity->y / 16);
					const bool entityOnLavaLane =
						(entityTileX >= 22 && entityTileX <= 24)
						|| (entityTileX >= 31 && entityTileX <= 33)
						|| (entityTileX >= 40 && entityTileX <= 42)
						|| (entityTileY >= 22 && entityTileY <= 24)
						|| (entityTileY >= 31 && entityTileY <= 33)
						|| (entityTileY >= 40 && entityTileY <= 42);
					if ( entityOnLavaLane
						|| myStats->HP < myStats->MAXHP * 0.5 )
					{
						// will roll over lava or Baphy < 50% HP
						int chance = 4;
						if ( myStats->HP < myStats->MAXHP * 0.25 )
						{
							chance = 1;
						}
						else if ( myStats->HP < myStats->MAXHP * 0.5 )
						{
							chance = 2;
						}
						else if ( myStats->HP < myStats->MAXHP * 0.75 )
						{
							chance = 3;
						}

						if ( local_rng.rand() % chance == 0 || (numLavaBoulders < 2 && local_rng.rand() % 2) )
						{
							entity->sprite = 989; // lava boulder.
							++numLavaBoulders;
						}
					}

					entity->z = -64;
					entity->yaw = angle * (PI / 2.f);
					entity->sizex = 7;
					entity->sizey = 7;
					entity->behavior = &actBoulder;
					entity->flags[UPDATENEEDED] = true;
					entity->flags[PASSABLE] = true;
				}
			}
			if ( my->monsterSpecialTimer == 60 )
			{
				MONSTER_ATTACK = 2;
				MONSTER_ATTACKTIME = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
			}
			if ( my->monsterSpecialTimer == 90 )
			{
				int c;
				double oyaw = my->yaw;
				for ( c = 0; c < 12; ++c )
				{
					my->yaw = ((double)c + ((local_rng.rand() % 100) / 100.f)) * (PI * 2) / 12.f;
					castSpell(myUid, &spell_fireball, true, false);
				}
				for ( c = 0; c < MAXPLAYERS; ++c )
				{
					my->devilBoulderSummonIfPlayerIsHiding(c);
				}
				my->yaw = oyaw;

				for ( c = 0; c < 7; ++c )
				{
					if ( c == 6 && (angle == 0 || angle == 3) )
					{
						continue;
					}
					Entity* entity = newEntityWithSpatialContext(245, 1, map.entities, nullptr, my); // boulder
					entity->parent = myUid;
					if ( angle == 0 )
					{
						entity->x = (20 << 4) + 8;
						entity->y = (20 << 4) + 8 + 32 * c;
					}
					else if ( angle == 1 )
					{
						entity->x = (32 << 4) + 8 + 32 * c;
						entity->y = (20 << 4) + 8;
					}
					else if ( angle == 2 )
					{
						entity->x = (44 << 4) + 8;
						entity->y = (32 << 4) + 8 + 32 * c;
					}
					else if ( angle == 3 )
					{
						entity->x = (20 << 4) + 8 + 32 * c;
						entity->y = (44 << 4) + 8;
					}

					if ( isLavaLane(static_cast<int>(entity->x / 16))
						|| isLavaLane(static_cast<int>(entity->y / 16))
						|| myStats->HP < myStats->MAXHP * 0.5 )
					{
						// will roll over lava or Baphy < 50% HP
						int chance = 4;
						if ( myStats->HP < myStats->MAXHP * 0.25 )
						{
							chance = 1;
						}
						else if ( myStats->HP < myStats->MAXHP * 0.5 )
						{
							chance = 2;
						}
						else if ( myStats->HP < myStats->MAXHP * 0.75 )
						{
							chance = 3;
						}

						if ( local_rng.rand() % chance == 0 || (numLavaBoulders < 2 && local_rng.rand() % 2) )
						{
							entity->sprite = 989; // lava boulder.
							++numLavaBoulders;
						}
					}

					entity->z = -64;
					entity->yaw = angle * (PI / 2.f);
					entity->sizex = 7;
					entity->sizey = 7;
					entity->behavior = &actBoulder;
					entity->flags[UPDATENEEDED] = true;
					entity->flags[PASSABLE] = true;
				}
			}
			if ( my->monsterSpecialTimer == 180 )
			{
				MONSTER_ATTACK = 3;
				MONSTER_ATTACKTIME = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
			}
			if ( my->monsterSpecialTimer == 210 )
			{
				int c;
				double oyaw = my->yaw;
				for ( c = 0; c < 12; ++c )
				{
					my->yaw = ((double)c + ((local_rng.rand() % 100) / 100.f)) * (PI * 2) / 12.f;
					castSpell(myUid, &spell_fireball, true, false);
				}
				for ( c = 0; c < MAXPLAYERS; ++c )
				{
					my->devilBoulderSummonIfPlayerIsHiding(c);
				}
				my->yaw = oyaw;
				for ( c = 0; c < 12; ++c )
				{
					Entity* entity = newEntityWithSpatialContext(245, 1, map.entities, nullptr, my); // boulder
					entity->parent = myUid;
					if ( angle == 0 )
					{
						entity->x = (20 << 4) + 8;
						entity->y = (21 << 4) + 8 + 32 * c;
					}
					else if ( angle == 1 )
					{
						entity->x = (21 << 4) + 8 + 32 * c;
						entity->y = (20 << 4) + 8;
					}
					else if ( angle == 2 )
					{
						entity->x = (44 << 4) + 8;
						entity->y = (21 << 4) + 8 + 32 * c;
					}
					else if ( angle == 3 )
					{
						entity->x = (21 << 4) + 8 + 32 * c;
						entity->y = (44 << 4) + 8;
					}

					if ( isLavaLane(static_cast<int>(entity->x / 16))
						|| isLavaLane(static_cast<int>(entity->y / 16))
						|| myStats->HP < myStats->MAXHP * 0.5 )
					{
						// will roll over lava or Baphy < 50% HP
						int chance = 4;
						if ( myStats->HP < myStats->MAXHP * 0.25 )
						{
							chance = 1;
						}
						else if ( myStats->HP < myStats->MAXHP * 0.5 )
						{
							chance = 2;
						}
						else if ( myStats->HP < myStats->MAXHP * 0.75 )
						{
							chance = 3;
						}

						if ( local_rng.rand() % chance == 0 || (numLavaBoulders < 3 && local_rng.rand() % 2) )
						{
							entity->sprite = 989; // lava boulder.
							++numLavaBoulders;
						}
					}

					entity->z = -64;
					entity->yaw = angle * (PI / 2.f);
					entity->sizex = 7;
					entity->sizey = 7;
					entity->behavior = &actBoulder;
					entity->flags[UPDATENEEDED] = true;
					entity->flags[PASSABLE] = true;
				}
			}
			if ( my->monsterSpecialTimer == 300 )   // 300 blaze it I guess
			{
				MONSTER_ATTACK = 0;
				MONSTER_ATTACKTIME = 0;
				serverUpdateEntitySkill(my, 8);
				serverUpdateEntitySkill(my, 9);
				my->monsterSpecialTimer = 0;
				my->monsterState = MONSTER_STATE_ATTACK;
				node_t* tempNode;
				Entity* playertotrack = nullptr;
				constexpr real_t lowestDistSquared = 5000.0 * 5000.0;
				for ( tempNode = map.creatures->first; tempNode != nullptr; tempNode = tempNode->next ) //Iterate map.creatures, since only inspecting players, not all entities. Technically should just iterate over players[]?
				{
					Entity* tempEntity = (Entity*)tempNode->element;
					if ( tempEntity->behavior == &actPlayer )
					{
						const real_t deltaX = my->x - tempEntity->x;
						const real_t deltaY = my->y - tempEntity->y;
						if ( tempEntity->playableFloor == my->playableFloor
							&& deltaX * deltaX + deltaY * deltaY < lowestDistSquared )
						{
							playertotrack = tempEntity;
						}
					}
				}
				if ( playertotrack )
				{
					my->monsterTarget = playertotrack->getUID();
					my->monsterTargetX = playertotrack->x;
					my->monsterTargetY = playertotrack->y;
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_GENERIC_DODGE )
		{
			dist = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);

			Entity* target = uidToEntity(my->monsterTarget);
			if ( dist * dist != MONSTER_VELX * MONSTER_VELX + MONSTER_VELY * MONSTER_VELY )
			{
				my->monsterSpecialTimer = 0; // hit obstacle
			}

			MONSTER_VELX *= 0.95;
			MONSTER_VELY *= 0.95;

			if ( my->monsterSpecialTimer == 0 )
			{
				my->monsterState = MONSTER_STATE_WAIT;
				MONSTER_VELX = 0;
				MONSTER_VELY = 0;
				if ( target )
				{
					my->monsterAcquireAttackTarget(*target, MONSTER_STATE_PATH);
					my->monsterHitTime = HITRATE * 2;
					const real_t targetDX = my->x - target->x;
					const real_t targetDY = my->y - target->y;
					if ( targetDX * targetDX + targetDY * targetDY
						< STRIKERANGE * STRIKERANGE )
					{
						if ( local_rng.rand() % 2 == 0 )
						{
							my->handleMonsterAttack(myStats, target, 0.f);
						}
						else
						{
							my->monsterHitTime = 25;
						}
					}
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_GENERIC_CHARGE )
		{
			Entity* target = uidToEntity(my->monsterTarget);

			real_t tangent = my->yaw;
			if ( target )
			{
				real_t tangent2 = atan2(target->y - my->y, target->x - my->x);
				real_t dist = lineTraceTarget(my, my->x, my->y, tangent2, sightranges[myStats->type], 0, false, target);
				if ( hit.entity == target )
				{
					tangent = tangent2;
				}
			}

			while ( tangent > PI )
			{
				tangent -= PI * 2;
			}
			while ( tangent < -PI )
			{
				tangent += PI * 2;
			}
			dir = my->yaw - tangent;
			while ( dir >= PI )
			{
				dir -= PI * 2;
			}
			while ( dir < -PI )
			{
				dir += PI * 2;
			}

			if ( myStats->getEffectActiveUnchecked(EFF_SPIN) )
			{
				dir += my->monsterLookDir;
			}
			my->yaw -= dir / 64;
			while ( my->yaw < 0 )
			{
				my->yaw += 2 * PI;
			}
			while ( my->yaw >= 2 * PI )
			{
				my->yaw -= 2 * PI;
			}

			int myDex = my->monsterGetDexterityForMovement(myStats) + 30;
			const real_t chargeYawCos = cos(my->yaw);
			const real_t chargeYawSin = sin(my->yaw);
			real_t maxVelX = chargeYawCos * .045 * (myDex + 10) * weightratio;
			real_t maxVelY = chargeYawSin * .045 * (myDex + 10) * weightratio;
			MONSTER_VELX = maxVelX;
			MONSTER_VELY = maxVelY;

			dist = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);

			bool stopPath = false;
			if ( dist * dist != MONSTER_VELX * MONSTER_VELX + MONSTER_VELY * MONSTER_VELY )
			{
				my->monsterSpecialTimer = 0; // hit obstacle
			}

			if ( my->monsterSpecialTimer == 0 )
			{
				my->monsterState = MONSTER_STATE_WAIT;
				MONSTER_VELX = 0;
				MONSTER_VELY = 0;
				if ( target )
				{
					my->monsterHitTime = HITRATE * 2;
					const real_t targetDX = my->x - target->x;
					const real_t targetDY = my->y - target->y;
					if ( targetDX * targetDX + targetDY * targetDY
						< TOUCHRANGE * TOUCHRANGE )
					{
						my->monsterAcquireAttackTarget(*target, MONSTER_STATE_ATTACK);
					}
					else
					{
						my->monsterAcquireAttackTarget(*target, MONSTER_STATE_PATH);
					}
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_LICHFIRE_DODGE
			|| my->monsterState == MONSTER_STATE_LICHICE_DODGE )
		{
			dist = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
			Entity* target = uidToEntity(my->monsterTarget);
			if ( dist * dist != MONSTER_VELX * MONSTER_VELX + MONSTER_VELY * MONSTER_VELY )
			{
				my->monsterSpecialTimer = 0; // hit obstacle
			}
			if ( target && my->monsterSpecialTimer != 0 && myStats->type == LICH_FIRE )
			{
				const real_t targetDX = my->x - target->x;
				const real_t targetDY = my->y - target->y;
				if ( targetDX * targetDX + targetDY * targetDY
					< STRIKERANGE * STRIKERANGE && local_rng.rand() % 20 == 0 )
				{
					my->monsterSpecialTimer = 0; // close enough to target, chance to stop early
				}
			}
			if ( my->monsterSpecialTimer == 0 )
			{
				my->monsterState = MONSTER_STATE_WAIT;
				MONSTER_VELX = 0;
				MONSTER_VELY = 0;
				if ( target )
				{
					my->monsterAcquireAttackTarget(*target, MONSTER_STATE_PATH);
					if ( myStats->type == LICH_FIRE )
					{
						my->monsterHitTime = HITRATE * 2;
						const real_t targetDX = my->x - target->x;
						const real_t targetDY = my->y - target->y;
						if ( targetDX * targetDX + targetDY * targetDY
							< STRIKERANGE * STRIKERANGE )
						{
							if ( local_rng.rand() % 2 == 0 )
							{
								my->monsterLichFireMeleeSeq = LICH_ATK_RISING_RAIN;
								my->handleMonsterAttack(myStats, target, 0.f);
							}
							else
							{
								my->monsterHitTime = 25;
							}
						}
					}
					else if ( myStats->type == LICH_ICE )
					{
						my->monsterHitTime = HITRATE * 2;
						const real_t targetDX = my->x - target->x;
						const real_t targetDY = my->y - target->y;
						if ( targetDX * targetDX + targetDY * targetDY
							< (STRIKERANGE * 2) * (STRIKERANGE * 2) )
						{
							my->monsterLichIceCastSeq = LICH_ATK_CHARGE_AOE;
							my->handleMonsterAttack(myStats, target, 0.f);
						}
					}
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_LICH_CASTSPELLS )
		{
			++my->monsterHitTime;
			if ( myStats->type == LICH_FIRE )
			{
				if ( my->monsterLichFireMeleeSeq == 0 )
				{
					if ( my->monsterHitTime >= 60 || (my->monsterLichAllyStatus == LICH_ALLY_DEAD && my->monsterHitTime >= 45) )
					{
						Entity* target = uidToEntity(my->monsterTarget);
						if ( target )
						{
							tangent = atan2(target->y - my->y, target->x - my->x);
							lineTrace(my, my->x, my->y, tangent, sightranges[myStats->type], 0, false);
							/*if ( hit.entity )
							{
								messagePlayer(0, "sprite: %d", hit.entity->sprite);
							}*/
							if ( hit.entity == target && local_rng.rand() % 5 > 0 )
							{
								switch ( local_rng.rand() % 3 )
								{
									case 0:
										my->monsterLichFireMeleeSeq = LICH_ATK_BASICSPELL_SINGLE;
										my->handleMonsterAttack(myStats, target, entityDist(my, target));
										my->monsterLichFireMeleeSeq = 0;
										break;
									case 1:
										my->monsterLichFireMeleeSeq = LICH_ATK_RISING_SINGLE;
										break;
									case 2:
										my->monsterLichFireMeleeSeq = LICH_ATK_HORIZONTAL_SINGLE;
										break;
									default:
										break;
								}
								my->monsterLichMagicCastCount = 0;
								//my->handleMonsterAttack(myStats, target, entityDist(my, target));
							}
							else
							{
								my->monsterLichFireMeleeSeq = LICH_ATK_RISING_RAIN;
								my->handleMonsterAttack(myStats, target, entityDist(my, target));
								my->monsterLichFireMeleeSeq = 0;
							}
							my->monsterHitTime = 0;
						}
						else
						{
							real_t distToPlayerSquared = 0.f;
							int playerToChase = -1;
							for ( int c = 0; c < MAXPLAYERS; c++ )
							{
								if ( players[c] && players[c]->entity )
								{
									if ( !distToPlayerSquared )
									{
										const real_t dx = my->x - players[c]->entity->x;
										const real_t dy = my->y - players[c]->entity->y;
										distToPlayerSquared = dx * dx + dy * dy;
										playerToChase = c;
									}
									else
									{
										const real_t dx = my->x - players[c]->entity->x;
										const real_t dy = my->y - players[c]->entity->y;
										const real_t newDistToPlayerSquared = dx * dx + dy * dy;
										if ( newDistToPlayerSquared < distToPlayerSquared )
										{
											distToPlayerSquared = newDistToPlayerSquared;
											playerToChase = c;
										}
									}
								}
							}
							if ( playerToChase >= 0 && players[playerToChase] && players[playerToChase]->entity )
							{
								my->monsterAcquireAttackTarget(*players[playerToChase]->entity, MONSTER_STATE_PATH);
							}
						}
					}
				}
			
				if ( my->monsterLichFireMeleeSeq != 0
					&& my->monsterHitTime >= 0
					&& my->monsterHitTime % 10 == 0 )
				{
					if ( my->monsterLichFireMeleeSeq == LICH_ATK_RISING_SINGLE )
					{
						if ( my->monsterLichMagicCastCount < 3 + local_rng.rand() % 2 )
						{
							if ( my->monsterLichMagicCastCount == 0 )
							{
								my->attack(MONSTER_POSE_MELEE_WINDUP3, 0, nullptr);
							}
							else
							{
								Entity* spell = castSpell(myUid, getSpellFromID(SPELL_FIREBALL), true, false);
								spell->yaw += (PI / 64) * (-1 + local_rng.rand() % 3);
								const real_t yawCos = cos(spell->yaw);
								const real_t yawSin = sin(spell->yaw);
								spell->vel_x = yawCos * 4;
								spell->vel_y = yawSin * 4;
							}
							++my->monsterLichMagicCastCount;
						}
						else
						{
							my->monsterLichFireMeleeSeq = 0;
							my->monsterHitTime = 0;
						}
					}
					else if ( my->monsterLichFireMeleeSeq == LICH_ATK_HORIZONTAL_SINGLE )
					{
						if ( my->monsterLichMagicCastCount < 2 )
						{
							if ( my->monsterLichMagicCastCount == 0 )
							{
								my->attack(MONSTER_POSE_MELEE_WINDUP2, 0, nullptr);
							}
							else
							{
								Entity* spell = castSpell(myUid, getSpellFromID(SPELL_FIREBALL), true, false);
								spell->yaw += PI / 16;
								const real_t firstYawCos = cos(spell->yaw);
								const real_t firstYawSin = sin(spell->yaw);
								spell->vel_x = firstYawCos * 4;
								spell->vel_y = firstYawSin * 4;
								spell = castSpell(myUid, getSpellFromID(SPELL_FIREBALL), true, false);
								spell->yaw -= PI / 16;
								const real_t secondYawCos = cos(spell->yaw);
								const real_t secondYawSin = sin(spell->yaw);
								spell->vel_x = secondYawCos * 4;
								spell->vel_y = secondYawSin * 4;
								spell = castSpell(myUid, getSpellFromID(SPELL_FIREBALL), true, false);
							}
							++my->monsterLichMagicCastCount;
						}
						else
						{
							my->monsterLichFireMeleeSeq = 0;
							my->monsterHitTime = 0;
						}
					}
				}
			}
			else if ( myStats->type == LICH_ICE )
			{
				if ( my->monsterLichIceCastSeq == 0 )
				{
					if ( my->monsterHitTime >= 60 || (my->monsterLichAllyStatus == LICH_ALLY_DEAD && my->monsterHitTime >= 45) )
					{
						Entity* target = uidToEntity(my->monsterTarget);
						if ( target )
						{
							tangent = atan2(target->y - my->y, target->x - my->x);
							lineTrace(my, my->x, my->y, tangent, sightranges[myStats->type], 0, false);
							switch ( local_rng.rand() % 4 )
							{
								case 0:
								case 1:
									my->monsterLichIceCastSeq = LICH_ATK_HORIZONTAL_SINGLE;
									break;
								case 2:
								case 3:
									if ( my->monsterLichAllyStatus == LICH_ALLY_DEAD )
									{
										Entity* dummyEntity = nullptr;
										if ( numMonsterTypeAliveOnMap(AUTOMATON, dummyEntity, 2) <= 1 )
										{
											my->monsterLichIceCastSeq = LICH_ATK_SUMMON;
										}
										else
										{
											my->monsterLichIceCastSeq = LICH_ATK_RISING_SINGLE;
										}
									}
									else
									{
										my->monsterLichIceCastSeq = LICH_ATK_RISING_SINGLE;
									}
									break;
								default:
									break;
							}
							my->monsterHitTime = 0;
							my->monsterLichMagicCastCount = 0;
						}
						else
						{
							real_t distToPlayerSquared = 0.f;
							int playerToChase = -1;
							for ( int c = 0; c < MAXPLAYERS; c++ )
							{
								if ( players[c] && players[c]->entity )
								{
									if ( !distToPlayerSquared )
									{
										const real_t dx = my->x - players[c]->entity->x;
										const real_t dy = my->y - players[c]->entity->y;
										distToPlayerSquared = dx * dx + dy * dy;
										playerToChase = c;
									}
									else
									{
										const real_t dx = my->x - players[c]->entity->x;
										const real_t dy = my->y - players[c]->entity->y;
										const real_t newDistToPlayerSquared = dx * dx + dy * dy;
										if ( newDistToPlayerSquared < distToPlayerSquared )
										{
											distToPlayerSquared = newDistToPlayerSquared;
											playerToChase = c;
										}
									}
								}
							}
							if ( playerToChase >= 0 && players[playerToChase] && players[playerToChase]->entity )
							{
								my->monsterAcquireAttackTarget(*players[playerToChase]->entity, MONSTER_STATE_PATH);
							}
						}
					}
				}

				if ( my->monsterLichIceCastSeq != 0
					&& my->monsterHitTime >= 0
					&& my->monsterHitTime % 10 == 0 )
				{
					if ( my->monsterLichIceCastSeq == LICH_ATK_RISING_SINGLE
						|| my->monsterLichIceCastSeq == LICH_ATK_HORIZONTAL_SINGLE
						|| my->monsterLichIceCastSeq == LICH_ATK_SUMMON )
					{
						int castLimit = 6;
						if ( my->monsterLichIceCastSeq == LICH_ATK_SUMMON )
						{
							castLimit = 2 + local_rng.rand() % 2;
						}
						if ( my->monsterLichMagicCastCount < castLimit )
						{
							if ( my->monsterLichMagicCastCount == 0 )
							{
								my->attack(my->getAttackPose(myStats), 0, nullptr);
							}
							else
							{
								if ( my->monsterLichIceCastSeq == LICH_ATK_SUMMON )
								{
									my->lichIceSummonMonster(AUTOMATON);
								}
								else
								{
									Entity* spell = castSpell(myUid, getSpellFromID(SPELL_MAGICMISSILE), true, false);
									real_t horizontalSpeed = 4.0;
									Entity* target = uidToEntity(my->monsterTarget);
									if ( target )
									{
										real_t spellDistance = sqrt((spell->x - target->x) * (spell->x - target->x)
										+ (spell->y - target->y) * (spell->y - target->y));
									const real_t ticksToHit = spellDistance / horizontalSpeed;
									spell->vel_z = 22.0 / ticksToHit;
									if ( local_rng.rand() % 3 >= 1 )
									{
										// spells will track the velocity of the target.
										real_t predictx = target->x + (target->vel_x * ticksToHit);
											real_t predicty = target->y + (target->vel_y * ticksToHit);
											tangent = atan2(predicty - spell->y, predictx - spell->x); // assume target will be here when spell lands.
											//messagePlayer(0, "x: %f->%f, y: %f->%f, angle offset: %f", target->x, predictx, target->y, predicty, spell->yaw - tangent);
											spell->yaw = tangent;
										}
										else
										{
											// do some minor variations in spell angle
											spell->yaw += ((PI * (-4 + local_rng.rand() % 9)) / 100);
										}
									}
									else
									{
										spell->vel_z = 1.6;
										// do some minor variations in spell angle
										spell->yaw += ((PI * (-4 + local_rng.rand() % 9)) / 100);
									}
								const real_t yawCos = cos(spell->yaw);
								const real_t yawSin = sin(spell->yaw);
								spell->vel_x = horizontalSpeed * yawCos;
								spell->vel_y = horizontalSpeed * yawSin;
									spell->actmagicIsVertical = MAGIC_ISVERTICAL_XYZ;
									spell->z = -22.0;
									spell->pitch = atan2(spell->vel_z, horizontalSpeed);
								}
							}
							++my->monsterLichMagicCastCount;
						}
						else
						{
							if ( my->monsterLichIceCastSeq == LICH_ATK_SUMMON )
							{
								my->monsterHitTime = 45;
							}
							else
							{
								my->monsterHitTime = 0;
							}
							my->monsterLichIceCastSeq = 0;
						}
					}
				}
			}
		}
		else if ( my->monsterState == MONSTER_STATE_LICHFIRE_TELEPORT_STATIONARY
			|| my->monsterState == MONSTER_STATE_LICHICE_TELEPORT_STATIONARY )
		{
			MONSTER_VELX = 0;
			MONSTER_VELY = 0;
		}
		//End state machine.

	}
	else
	{
		if ( myStats && myStats->type == BAT_SMALL && my->monsterSpecialState == BAT_REST )
		{
			my->monsterReleaseAttackTarget();

			if ( myReflex ) // randomly dont check
			{
				for ( node_t* node2 = map.creatures->first; node2 != nullptr; node2 = node2->next )
				{
					Entity* entity = (Entity*)node2->element;
					if ( entity == my || entity->flags[PASSABLE] )
					{
						continue;
					}
					Stat* hitstats = entity->getStats();
					if ( hitstats != nullptr )
					{
						const Uint32 entityUid = entity->getUID();
						if ( (ringconflict || my->monsterTarget == entityUid || my->checkEnemy(entity, myStats, hitstats)) )
						{
							tangent = atan2(entity->y - my->y, entity->x - my->x);
							dir = my->yaw - tangent;
							while ( dir >= PI )
							{
								dir -= PI * 2;
							}
							while ( dir < -PI )
							{
								dir += PI * 2;
							}

							bool visiontest = false;
							real_t monsterVisionRange = 40.0; //sightranges[myStats->type];
							if ( entity->behavior == &actPlayer && players[entity->skill[2]]->mechanics.ensemblePlaying >= 0 )
							{
								monsterVisionRange = std::max(monsterVisionRange, 5 * 16.0);
							}
							int sizex = my->sizex;
							int sizey = my->sizey;
							my->sizex = std::max(my->sizex, 4); // override size temporarily
							my->sizey = std::max(my->sizey, 4);
							if ( entityInsideEntity(my, entity) && !hitstats->sneaking )
							{
								visiontest = true;
							}
							my->sizex = sizex;
							my->sizey = sizey;
							if ( !visiontest )
							{
								if ( local_rng.rand() % 4 != 0 )
								{
									continue; // random chance to ignore
								}

								double targetDistanceSquared = (my->x - entity->x) * (my->x - entity->x)
									+ (my->y - entity->y) * (my->y - entity->y);

								if ( targetDistanceSquared > monsterVisionRange * monsterVisionRange )
								{
									continue;
								}
								// Touch-range targets bypass lighting rejection, so avoid the
								// expensive query when it cannot affect acceptance.
								const bool targetOutsideTouchRange = targetDistanceSquared > TOUCHRANGE * TOUCHRANGE;
								const int light = targetOutsideTouchRange
									? entity->entityLightAfterReductions(*hitstats, my, myStats)
									: 1;
								if ( targetOutsideTouchRange
									&& (light <= 0 || targetDistanceSquared > static_cast<double>(light) * light) )
								{
									continue;
								}
								if ( dir >= -13 * PI / 16 && dir <= 13 * PI / 16 )
								{
									visiontest = true;
								}
							}

							if ( visiontest )   // vision cone
							{
								lineTrace(my, my->x, my->y, tangent, monsterVisionRange, LINETRACE_IGNORE_ENTITIES, false);
								if ( !hit.entity )
								{
									lineTrace(my, my->x, my->y, tangent, TOUCHRANGE, 0, false);
								}
								if ( hit.entity == entity )
								{
									// charge state
									Entity* attackTarget = hit.entity;
									if ( my->disturbBat(attackTarget, false, true) )
									{
										my->monsterAcquireAttackTarget(*attackTarget, MONSTER_STATE_ATTACK);

										if ( MONSTER_SOUND == nullptr )
										{
											MONSTER_SOUND = playSoundEntity(my, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128);
										}

										my->alertAlliesOnBeingHit(attackTarget);

										if ( entity != nullptr )
										{
											if ( entity->behavior == &actPlayer )
											{
												assailant[entity->skill[2]] = true;  // as long as this is active, combat music doesn't turn off
												assailantTimer[entity->skill[2]] = COMBAT_MUSIC_COOLDOWN;
											}
										}
									}
									break;
								}
							}
						}
					}
				}
			}
		}
		else if ( myStats && myStats->type == MIMIC && myStats->getEffectActiveUnchecked(EFF_MIMIC_LOCKED) && !my->isInertMimic() )
		{
			my->monsterHitTime++;
			if ( my->monsterHitTime >= HITRATE )
			{
				my->attack(MONSTER_POSE_MIMIC_LOCKED, 0, nullptr);
				my->monsterHitTime = 0;
				
				if ( (my->monsterTarget == 0 || !uidToEntity(my->monsterTarget)) && myStats->monsterMimicLockedBy != 0 )
				{
					if ( Entity* lockedMe = uidToEntity(myStats->monsterMimicLockedBy) )
					{
						my->monsterAcquireAttackTarget(*lockedMe, MONSTER_STATE_ATTACK);
					}
				}
			}
		}
		else if ( myStats && myStats->type == MIMIC && !my->isInertMimic() )
		{
			if ( myStats->getEffectActiveUnchecked(EFF_ASLEEP) || myStats->getEffectActiveUnchecked(EFF_PARALYZED) )
			{
				if ( my->monsterSpecialState != MIMIC_STATUS_IMMOBILE )
				{
					my->monsterSpecialState = MIMIC_STATUS_IMMOBILE;
					serverUpdateEntitySkill(my, 33);
				}
			}
		}
		else if ( my->isInertMimic() )
		{
			my->monsterReleaseAttackTarget();

			if ( myReflex && my->monsterSpecialState == MIMIC_INERT_SECOND )
			{
				for ( node_t* node2 = map.creatures->first; node2 != nullptr; node2 = node2->next )
				{
					Entity* entity = (Entity*)node2->element;
					if ( entity == my || entity->flags[PASSABLE] )
					{
						continue;
					}
					const auto entityBehavior = entity->behavior;
					if ( entityBehavior != &actPlayer )
					{
						continue;
					}
					Stat* hitstats = entity->getStats();
					if ( hitstats != nullptr )
					{
						const Uint32 entityUid = entity->getUID();
						if ( (ringconflict || my->monsterTarget == entityUid || my->checkEnemy(entity, myStats, hitstats)) )
						{
							tangent = atan2(entity->y - my->y, entity->x - my->x);
							dir = my->yaw - tangent;
							while ( dir >= PI )
							{
								dir -= PI * 2;
							}
							while ( dir < -PI )
							{
								dir += PI * 2;
							}

								double targetDistanceSquared = (my->x - entity->x) * (my->x - entity->x)
									+ (my->y - entity->y) * (my->y - entity->y);

							real_t monsterVisionRange = 24.0; //sightranges[myStats->type];
							if ( entityBehavior == &actPlayer && players[entity->skill[2]]->mechanics.ensemblePlaying >= 0 )
							{
								monsterVisionRange = std::max(monsterVisionRange, 3 * 16.0);
							}

							if ( targetDistanceSquared > monsterVisionRange * monsterVisionRange )
							{
								continue;
							}
							// Touch-range targets bypass lighting rejection, so avoid the
							// expensive query when it cannot affect acceptance.
							const bool targetOutsideTouchRange = targetDistanceSquared > TOUCHRANGE * TOUCHRANGE;
							const int light = targetOutsideTouchRange
								? entity->entityLightAfterReductions(*hitstats, my, myStats)
								: 1;
							if ( targetOutsideTouchRange
								&& (light <= 0 || targetDistanceSquared > static_cast<double>(light) * light) )
							{
								continue;
							}
							bool visiontest = false;
							if ( dir >= -9 * PI / 16 && dir <= 9 * PI / 16 )
							{
								visiontest = true;
							}

							if ( visiontest )   // vision cone
							{
								lineTrace(my, my->x, my->y, tangent, monsterVisionRange, LINETRACE_IGNORE_ENTITIES, false);
								if ( !hit.entity )
								{
									lineTrace(my, my->x, my->y, tangent, TOUCHRANGE, 0, false);
								}
								if ( hit.entity == entity )
								{
									// charge state
									Entity* attackTarget = hit.entity;
									if ( my->disturbMimic(attackTarget, false, monsterVisionRange <= 25.0 ) )
									{
										my->monsterAcquireAttackTarget(*attackTarget, MONSTER_STATE_ATTACK);

										if ( MONSTER_SOUND == nullptr )
										{
											MONSTER_SOUND = playSoundEntity(my, MONSTER_SPOTSND + local_rng.rand() % MONSTER_SPOTVAR, 128);
										}

										if ( entity != nullptr )
										{
											if ( entity->behavior == &actPlayer )
											{
												assailant[entity->skill[2]] = true;  // as long as this is active, combat music doesn't turn off
												assailantTimer[entity->skill[2]] = COMBAT_MUSIC_COOLDOWN;
											}
										}
									}
									break;
								}
							}
						}
					}
				}
			}
		}

		if ( myStats && myStats->type == DUCK_SMALL )
		{
			if ( my->monsterSpecialState == DUCK_DIVE )
			{
				my->monsterReleaseAttackTarget();
				real_t centerx = (int)floor(my->x / 16) * 16.0 + 8.0;
				real_t centery = (int)floor(my->y / 16) * 16.0 + 8.0;

				// center on tile
				real_t tangent = atan2(centery - my->y, centerx - my->x);
				const real_t tangentCos = cos(tangent);
				const real_t tangentSin = sin(tangent);
				MONSTER_VELX = 0.1 * tangentCos;
				MONSTER_VELY = 0.1 * tangentSin;
				clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
				MONSTER_VELX = 0.0;
				MONSTER_VELY = 0.0;
			}
			else if ( my->monsterSpecialState == DUCK_RETURN )
			{
				my->monsterReleaseAttackTarget();
				int durableOwnerPlayer = -1;
				Entity* leader = resolveHermitDuckOwner(
					my, myStats, &durableOwnerPlayer);
				const bool brokenDuckRunsAway =
					myStats->getAttribute("duck_run") == "1";
				if ( brokenDuckRunsAway || (!leader && durableOwnerPlayer < 0) )
				{
					int dir = myUid % 4;
					int mapx = 1;
					int mapy = 1;
					switch ( dir )
					{
					case 0:
						mapx = 1;
						mapy = 1;
						break;
					case 1:
						mapx = 1;
						mapy = map.height - 2;
						break;
					case 2:
						mapx = map.width - 2;
						mapy = 1;
						break;
					case 3:
						mapx = map.width - 2;
						mapy = map.height - 2;
						break;
					default:
						break;
					}

					real_t tangent = atan2((mapy * 16.0 + 8.0) - my->y, (mapx * 16.0 + 8.0) - my->x);
					my->monsterLookDir = tangent;
					const real_t tangentCos = cos(tangent);
					const real_t tangentSin = sin(tangent);
					MONSTER_VELX = tangentCos;
					MONSTER_VELY = tangentSin;
					clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
					if ( static_cast<int>(my->x / 16) == mapx && static_cast<int>(my->y / 16) == mapy )
					{
						playSoundEntity(my, 794 + local_rng.rand() % 2, 128);
						playSoundEntity(my, 789 + local_rng.rand() % 5, 128);
						my->setHP(0);
						return;
					}
				}
				else if ( !leader && durableOwnerPlayer >= 0 )
				{
					/*
					 * The Hermit player slot survived persistence but its current actor
					 * has not been rebound yet. Wait instead of treating the duck as
					 * abandoned and running it off-map.
					 */
					MONSTER_VELX = 0.0;
					MONSTER_VELY = 0.0;
				}
				else if ( leader && leader->playableFloor != my->playableFloor )
				{
					/*
					 * Same-map playable floors are spatially isolated. A duck
					 * returning to its Hermit must not chase or complete its
					 * pickup against an owner on another floor.
					 */
					MONSTER_VELX = 0.0;
					MONSTER_VELY = 0.0;
				}
				else if ( leader )
				{
					real_t tangent = atan2(leader->y - my->y, leader->x - my->x);
					my->monsterLookDir = tangent;
					const real_t tangentCos = cos(tangent);
					const real_t tangentSin = sin(tangent);
					MONSTER_VELX = tangentCos;
					MONSTER_VELY = tangentSin;
					clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
					if ( entityInsideEntity(my, leader) )
					{
						if ( Stat* leaderStats = leader->getStats() )
						{
							if ( leader->behavior == &actPlayer )
							{
								int player = leader->skill[2];
								int appearance = 0;
								if ( myStats->hasAttribute("duck_type") )
								{
									appearance = std::stoi(myStats->getAttribute("duck_type"));
								}
								int bless = 0;
								if ( myStats->hasAttribute("duck_bless") )
								{
									bless = std::stoi(myStats->getAttribute("duck_bless"));
								}
								Item* item2 = newItem(TOOL_DUCK, EXCELLENT, bless, 1, appearance, true, nullptr);
								Item* item = itemPickup(player, item2);
								if ( item )
								{
									if ( players[player]->isLocalPlayer() )
									{
										// item is the new inventory stack for server, free the picked up items
										free(item2);
										int oldcount = item->count;
										item->count = 1;
										messagePlayer(player, MESSAGE_INTERACTION | MESSAGE_INVENTORY, Language::get(504), item->description());
										item->count = oldcount;
									}
									else
									{
										messagePlayer(player, MESSAGE_INTERACTION | MESSAGE_INVENTORY, Language::get(504), item->description());
										free(item); // item is the picked up items (item == item2)
									}
								}
							}
						}
						playSoundEntity(my, 794 + local_rng.rand() % 2, 128);
						playSoundEntity(my, 789 + local_rng.rand() % 5, 128);
						my->setHP(0);
						return;
					}
				}
			}
			my->monsterRotate();
		}
		else if ( myStats->getEffectActiveUnchecked(EFF_KNOCKBACK) )
		{
			my->monsterHandleKnockbackVelocity(my->monsterKnockbackTangentDir + PI, weightratio);
			if ( abs(MONSTER_VELX) > 0.01 || abs(MONSTER_VELY) > 0.01 )
			{
				dist2 = clipMove(&my->x, &my->y, MONSTER_VELX, MONSTER_VELY, my);
				my->handleKnockbackDamage(*myStats, hit.entity);
			}
		}
		else
		{
			MONSTER_VELX = 0;
			MONSTER_VELY = 0;
		}
	}

	my->processEntityWind();

	if ( previousMonsterState != my->monsterState )
	{
		serverUpdateEntitySkill(my, 0);
		if ( my->monsterAllyIndex > 0 && my->monsterAllyIndex < MAXPLAYERS )
		{
			serverUpdateEntitySkill(my, 1); // update monsterTarget for player leaders.
		}

		if ( previousMonsterState == MONSTER_STATE_TALK
			&& my->monsterAllyIndex < 0
			&& (myStats->type == SHOPKEEPER || my->monsterCanTradeWith(-1)) )
		{
			for ( int i = 0; i < MAXPLAYERS; ++i )
			{
				if ( players[i]->isLocalPlayer() && shopkeeper[i] == myUid )
				{
					players[i]->closeAllGUIs(CLOSEGUI_ENABLE_SHOOTMODE, CLOSEGUI_CLOSE_ALL);
				}
				else if ( i > 0 && !client_disconnected[i] && multiplayer == SERVER && !players[i]->isLocalPlayer() )
				{
					// inform client of abandonment
					strcpy((char*)net_packet->data, "SHPC");
					SDLNet_Write32(myUid, &net_packet->data[4]);
					net_packet->address.host = net_clients[i - 1].host;
					net_packet->address.port = net_clients[i - 1].port;
					net_packet->len = 8;
					sendPacketSafe(net_sock, -1, net_packet, i - 1);
				}
			}
		}
	}

	// move body parts
	if ( myStats != NULL )
	{
		const real_t velocitySquared = MONSTER_VELX * MONSTER_VELX + MONSTER_VELY * MONSTER_VELY;
		const real_t dist = velocitySquared == 0.0 ? 0.0 : sqrt(velocitySquared);
		if ( myStats->hasAttribute("monster_portrait") )
		{
			my->yaw = 0.0;
		}
		else
		{
			monsterAnimate(my, myStats, dist);
		}
	}
}

void Entity::handleMonsterAttack(Stat* myStats, Entity* target, double dist)
{
	Stat* hitstats = nullptr;
	int charge = 1;
	if (!target || target->playableFloor != playableFloor)
	{
		// Z4D never permits melee, ranged windups, or spell selection to consume
		// a target on another gameplay floor. The route coordinator must first
		// bring the actor through a real transition.
		return;
	}

	if (myStats->type == MINOTAUR) {
	    if (checkFriend(target)) {
	        // I don't know why this happens,
	        // I shouldn't have to know why this happens,
	        // but it does, so this fixes it.
	        return;
	    }
	}

	if ( myStats->type == DUCK_SMALL )
	{
		if ( dist < 48 )
		{
			++monsterHitTime;
			if ( monsterHitTime >= HITRATE )
			{
				bool anyTarget = duckAreaQuck(this);
				if ( anyTarget )
				{
					monsterHitTime = 0;

					if ( Entity* target = uidToEntity(monsterTarget) )
					{
						if ( monsterSetPathToLocation(target->x / 16, target->y / 16, 1,
							GeneratePathTypes::GENERATE_PATH_TO_HUNT_MONSTER_TARGET, true, false) )
						{
							monsterState = MONSTER_STATE_HUNT; // hunt state
							this->setEffect(EFF_DISORIENTED, true, TICKS_PER_SECOND / 2, false);
						}
					}
					else
					{
						if ( monsterSetPathToLocation(this->x / 16, this->y / 16, 1,
							GeneratePathTypes::GENERATE_PATH_TO_HUNT_MONSTER_TARGET, true, false) )
						{
							monsterState = MONSTER_STATE_HUNT; // hunt state
							this->setEffect(EFF_DISORIENTED, true, TICKS_PER_SECOND / 2, false);
						}
					}
				}
			}
		}
		return;
	}

	//TODO: I don't like this function getting called every frame. Find a better place to put it.
	chooseWeapon(target, dist);
	bool hasrangedweapon = this->hasRangedWeapon(true, myStats);

	bool lichRangeCheckOverride = false;
	if ( myStats->type == SLIME )
	{
		if ( monsterSpecialState == SLIME_CAST )
		{
			lichRangeCheckOverride = true;
		}
	}
	if ( myStats->type == REVENANT_SKULL 
		|| myStats->type == MONSTER_ADORCISED_WEAPON 
		|| myStats->type == FLAME_ELEMENTAL
		|| myStats->type == EARTH_ELEMENTAL )
	{
		if ( monsterSpecialState == SKULL_CAST )
		{
			lichRangeCheckOverride = true;
		}

		if ( myStats->type == MONSTER_ADORCISED_WEAPON && myStats->hasAttribute("spirit_weapon") )
		{
			lichRangeCheckOverride = true;
		}
	}
	else if ( myStats->type == MOTH_SMALL )
	{
		if ( monsterSpecialState == MOTH_CAST )
		{
			lichRangeCheckOverride = true;
		}
	}
	else if ( myStats->type == DRYAD )
	{
		if ( (monsterSpecialState >= MONSTER_D_SPECIAL_CAST1
			&& monsterSpecialState <= MONSTER_D_SPECIAL_CAST3) )
		{
			lichRangeCheckOverride = true;
		}
	}
	else if ( myStats->type == MYCONID )
	{
		if ( (monsterSpecialState >= MONSTER_M_SPECIAL_CAST1
			&& monsterSpecialState <= MONSTER_M_SPECIAL_CAST3) )
		{
			lichRangeCheckOverride = true;
		}
	}
	else if ( myStats->type == GREMLIN )
	{
		if ( monsterSpecialState == MONSTER_G_SPECIAL_CAST1 )
		{
			lichRangeCheckOverride = true;
		}
	}
	else if ( myStats->type == LICH_FIRE)
	{
		if ( monsterLichFireMeleeSeq == LICH_ATK_BASICSPELL_SINGLE )
		{
			hasrangedweapon = true;
		}
		if ( monsterState == MONSTER_STATE_LICH_CASTSPELLS )
		{
			lichRangeCheckOverride = true;
		}
	}
	else if ( myStats->type == LICH_ICE )
	{
		// lichice todo
		if ( monsterLichIceCastSeq == LICH_ATK_BASICSPELL_SINGLE )
		{
			hasrangedweapon = true;
		}
		if ( monsterStrafeDirection == 0 && local_rng.rand() % 10 == 0 && ticks % 10 == 0 )
		{
			monsterStrafeDirection = -1 + ((local_rng.rand() % 2 == 0) ? 2 : 0);
		}
	}
	else if ( myStats->type == DUMMYBOT || myStats->type == HOLOGRAM )
	{
		return;
	}
	else
	{
		if ( myStats->MISC_FLAGS[STAT_FLAG_MONSTER_CAST_INVENTORY_SPELLBOOKS] > 0 )
		{
			if ( monsterSpecialTimer == 0 && monsterSpecialState == 0 && (this->monsterHitTime >= HITRATE / 2) )
			{
				if ( local_rng.rand() % 50 == 0 )
				{
					node_t* node = itemNodeInInventory(myStats, -1, SPELLBOOK);
					if ( node != nullptr )
					{
						bool swapped = swapMonsterWeaponWithInventoryItem(this, myStats, node, true, true);
						if ( swapped )
						{
							monsterSpecialState = MONSTER_SPELLCAST_GENERIC;
							int timer = (myStats->MISC_FLAGS[STAT_FLAG_MONSTER_CAST_INVENTORY_SPELLBOOKS] >> 4) & 0xFFFF;
							monsterSpecialTimer = timer > 0 ? timer : 250;
							hasrangedweapon = true;
						}
					}
				}
			}
		}
	}

	int meleeDist = STRIKERANGE;
	int strikeRange = STRIKERANGE;
	if ( myStats->getEffectActiveUnchecked(EFF_ROOTED) || (shouldRetreat(*myStats) && myStats->getEffectActiveUnchecked(EFF_COWARDICE)) )
	{
		meleeDist = TOUCHRANGE - 1; // so you can't melee range-cheese
	}
	if ( myStats->type == BUGBEAR && monsterSpecialState == BUGBEAR_DEFENSE )
	{
		meleeDist = TOUCHRANGE - 1;
	}
	if ( myStats->weapon && myStats->weapon->type == TOOL_WHIP )
	{
		meleeDist = std::max(meleeDist, (int)(STRIKERANGE * 1.5));
		strikeRange = (int)(STRIKERANGE * 1.5);
	}
	else if ( myStats->weapon && myStats->weapon->type == STEEL_FLAIL )
	{
		meleeDist = std::max(meleeDist, (int)(STRIKERANGE * 1.5));
		strikeRange = (int)(STRIKERANGE * 1.5);
	}

	// check the range to the target, depending on ranged weapon or melee.
	if ( (dist < meleeDist && !hasrangedweapon) || (hasrangedweapon && dist < getMonsterEffectiveDistanceOfRangedWeapon(myStats->weapon, myStats)) || lichRangeCheckOverride )
	{
		// increment the hit time, don't attack until this reaches the hitrate of the weapon
		this->monsterHitTime++;
		real_t bow = 1;
		if ( hasrangedweapon && myStats->weapon )
		{
			if ( (myStats->weapon->type == SLING 
					|| myStats->weapon->type == SHORTBOW 
					|| myStats->weapon->type == BONE_SHORTBOW
					|| myStats->weapon->type == ARTIFACT_BOW
					|| myStats->weapon->type == LONGBOW
					|| myStats->weapon->type == BRANCH_BOW
					|| myStats->weapon->type == BRANCH_BOW_INFECTED
					|| myStats->weapon->type == COMPOUND_BOW) )
			{
				bow = 2;
				if ( myStats->weapon->type == COMPOUND_BOW )
				{
					bow = 1.5;
				}
				if ( myStats->shield && itemTypeIsQuiver(myStats->shield->type) )
				{
					if ( myStats->shield->type == QUIVER_LIGHTWEIGHT )
					{
						bow -= 0.5;
					}
				}
			}
			else if ( myStats->weapon->type == CROSSBOW || myStats->weapon->type == BLACKIRON_CROSSBOW )
			{
				if ( myStats->shield && itemTypeIsQuiver(myStats->shield->type) )
				{
					if ( myStats->shield->type == QUIVER_LIGHTWEIGHT )
					{
						bow = 0.8;
					}
				}
			}
			else if ( myStats->weapon->type == HEAVY_CROSSBOW )
			{
				bow = 1.5;
			}
		}
		if ( myStats->type == BAT_SMALL )
		{
			bow = 1.5;
		}
		else if ( myStats->type == REVENANT_SKULL || myStats->type == MONSTER_ADORCISED_WEAPON 
			|| myStats->type == FLAME_ELEMENTAL || myStats->type == EARTH_ELEMENTAL )
		{
			bow = 1.5;
		}
		else if ( myStats->type == MOTH_SMALL )
		{
			if ( myStats->hasAttribute("fire_sprite") )
			{
				bow = 2.0;
			}
			else
			{
				bow = 0.5;
			}
		}
		else if ( monsterIsImmobileTurret(this, myStats) )
		{
			bow = 2;
			if ( myStats->type == SPELLBOT )
			{
				if ( myStats->LVL >= 15 )
				{
					bow = 1.2;
				}
				else if ( myStats->LVL >= 10 )
				{
					bow = 1.5;
				}
				else if ( myStats->LVL >= 5 )
				{
					bow = 1.8;
				}
				else
				{
					bow = 2;
				}
			}
		}
		else if ( myStats->weapon && myStats->weapon->type == STEEL_FLAIL )
		{
			if ( this->monsterAttack == MONSTER_POSE_FLAIL_SWING )
			{
				bow = 6;
			}
			else if ( this->monsterAttack == MONSTER_POSE_FLAIL_SWING_WINDUP )
			{
				bow = 1.5;
			}
		}

		// check if ready to attack
		if ( (this->monsterHitTime >= static_cast<int>(HITRATE * monsterGlobalAttackTimeMultiplier * bow) 
				&& (myStats->type != LICH && myStats->type != LICH_ICE))
			|| (this->monsterHitTime >= 5 && myStats->type == LICH)
			|| (this->monsterHitTime >= HITRATE * 2 && myStats->type == LICH_ICE)
			)
		{
			bool shouldAttack = this->handleMonsterSpecialAttack(myStats, nullptr, dist, false);
			if ( !shouldAttack )
			{
				// handleMonsterSpecialAttack processed an action where the monster should not try to attack this frame.
				// e.g unequipping/swapping from special weapon, stops punching the air after casting a spell.
				return;
			}

			if ( myStats->type == LICH )
			{
				this->monsterSpecialTimer++;
				if ( this->monsterSpecialTimer >= 5 )
				{
					this->monsterSpecialTimer = 90;
					this->monsterTarget = 0;
					this->monsterTargetX = this->x - 50 + local_rng.rand() % 100;
					this->monsterTargetY = this->y - 50 + local_rng.rand() % 100;
					this->monsterState = MONSTER_STATE_PATH; // path state
				}
			}

			// reset the hit timer
			this->monsterHitTime = 0;
			int tracedist = 0;
			if ( lichRangeCheckOverride )
			{
				tracedist = 1024;
			}
			else if ( hasrangedweapon )
			{
				tracedist = 160;
				if ( myStats->weapon )
				{
					tracedist = getMonsterEffectiveDistanceOfRangedWeapon(myStats->weapon, myStats);
				}
			}
			else
			{
				tracedist = strikeRange;
			}

			// check again for the target in attack range. return the result into hit.entity.
			double newTangent = atan2(target->y - this->y, target->x - this->x);
			if ( lichRangeCheckOverride )
			{
				hit.entity = uidToEntity(monsterTarget);
			}
			else
			{
				lineTrace(this, this->x, this->y, newTangent, tracedist, LINETRACE_ATK_CHECK_FRIENDLYFIRE, false);
			}
			if ( hit.entity != nullptr && hit.entity == target )
			{
				// found the target in range
				hitstats = hit.entity->getStats();
				if ( hit.entity->behavior == &actMonster && !hasrangedweapon )
				{
					// alert the monster!
					if ( hit.entity->monsterState != MONSTER_STATE_ATTACK )
					{
						hit.entity->monsterAcquireAttackTarget(*this, MONSTER_STATE_PATH);
					}
				}
				if ( hitstats != nullptr )
				{
					// prepare attack, set the animation of the attack based on the current weapon.
					int pose = this->getAttackPose(myStats);

					int oldDefend = monsterDefend;
					monsterDefend = shouldMonsterDefend(*myStats, *hit.entity, *hitstats, dist, hasrangedweapon);
					if ( oldDefend != monsterDefend )
					{
						serverUpdateEntitySkill(this, 47);
					}

					// turn to the target, then reset my yaw.
					double oYaw = this->yaw;
					this->yaw = newTangent;
					if ( myStats->type == LICH_FIRE )
					{
						if ( monsterState != MONSTER_STATE_LICH_CASTSPELLS )
						{
							lichFireSetNextAttack(*myStats);
							//messagePlayer(0, "previous %d, next is %d", monsterLichFireMeleePrev, monsterLichFireMeleeSeq);
						}
					}
					else if ( myStats->type == LICH_ICE )
					{
						lichIceSetNextAttack(*myStats);
						//messagePlayer(0, "previous %d, next is %d", monsterLichIceCastPrev, monsterLichIceCastSeq);
						if ( monsterLichIceCastPrev == LICH_ATK_BASICSPELL_SINGLE )
						{
							monsterHitTime = HITRATE;
						}
						if ( monsterSpecialState == LICH_ICE_ATTACK_COMBO )
						{
							monsterHitTime = HITRATE * 2 - 25;
							if ( monsterLichMeleeSwingCount > 1 )
							{
								monsterSpecialState = 0;
								monsterSpecialTimer = 100;
							}
						}
					}
					
					if ( myStats->type == MOTH_SMALL && pose == 0 )
					{
						// couldn't find a body to execute attack
					}
					else if ( myStats->type == BUGBEAR && monsterSpecialState == BUGBEAR_DEFENSE )
					{
						if ( myStats->shield && myStats->shield->type == STEEL_SHIELD && local_rng.rand() % 3 == 0 && dist <= meleeDist )
						{
							// shield bash
							this->attack(MONSTER_POSE_SPECIAL_WINDUP1, charge, nullptr); // attacku! D:<
						}
						else if ( monsterDefend == MONSTER_DEFEND_HOLD )
						{
							monsterHitTime = HITRATE / 2;
						}
						else
						{
							this->attack(pose, charge, nullptr); // attacku! D:<
						}
					}
					else if ( monsterDefend == MONSTER_DEFEND_HOLD )
					{
						// skip attack, continue defending. offset the hit time to allow for timing variation.
						if ( myStats->type == EARTH_ELEMENTAL )
						{
							monsterHitTime = HITRATE / 2;
						}
						else
						{
							monsterHitTime = HITRATE / 4;
						}
					}
					else
					{
						this->attack(pose, charge, nullptr); // attacku! D:<
					}
					this->yaw = oYaw;
				}
			}
		}
	}
	else
	{
		if ( myStats->type == BUGBEAR && monsterSpecialState == BUGBEAR_DEFENSE )
		{
			if ( monsterHitTime < HITRATE - 5 )
			{
				++monsterHitTime;
			}
		}
		if ( ticks % (90 + getUID() % 10) == 0 ) 
		{
			if ( myStats->type == BUGBEAR )
			{
				int oldDefend = monsterDefend;
				Stat* targetStats = target ? target->getStats() : nullptr;
				if ( monsterSpecialState == BUGBEAR_DEFENSE )
				{
					if ( targetStats )
					{
						monsterDefend = shouldMonsterDefend(*myStats, *target, *targetStats, dist, hasrangedweapon);
					}
				}
				else if ( !hasrangedweapon && dist > TOUCHRANGE && target && targetStats )
				{
					monsterDefend = shouldMonsterDefend(*myStats, *target, *targetStats, dist, hasrangedweapon);
				}
				if ( oldDefend != monsterDefend )
				{
					serverUpdateEntitySkill(this, 47);
				}
			}
			else if ( !hasrangedweapon && dist > TOUCHRANGE && target )
			{
				int oldDefend = monsterDefend;
				Stat* targetStats = target->getStats();
				if ( targetStats && target->hasRangedWeapon(false, targetStats) )
				{
					monsterDefend = shouldMonsterDefend(*myStats, *target, *targetStats, dist, hasrangedweapon);
				}
				if ( oldDefend != monsterDefend )
				{
					serverUpdateEntitySkill(this, 47);
				}
			}
		}
	}

	return;
}

int limbAnimateWithOvershoot(Entity* limb, int axis, double setpointRate, double setpoint, double endpointRate, double endpoint, int dir)
{
	double speedMultiplier = 1.0;

	if ( monsterGlobalAnimationMultiplier != 10 )
	{
		speedMultiplier = monsterGlobalAnimationMultiplier / 10.0;
		setpointRate = setpointRate * speedMultiplier;
		endpointRate = endpointRate * speedMultiplier;
	}

	if ( axis == 0 || limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_NONE || dir == ANIMATE_DIR_NONE )
	{
		if ( axis == ANIMATE_PITCH )
		{
			limb->pitch = endpoint;
		}
		else if ( axis == ANIMATE_ROLL )
		{
			limb->roll = endpoint;
		}
		else if ( axis == ANIMATE_YAW )
		{
			limb->yaw = endpoint;
		}
		// no animation required.
		return -1;
	}

	if ( axis == ANIMATE_PITCH )
	{
		if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_SETPOINT )
		{
			limb->pitch += setpointRate * dir;
			while ( limb->pitch < 0 )
			{
				limb->pitch += 2 * PI;
			}
			while ( limb->pitch >= 2 * PI )
			{
				limb->pitch -= 2 * PI;
			}

			if ( limbAngleWithinRange(limb->pitch, setpointRate, setpoint) )
			{
				limb->pitch = setpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_TO_ENDPOINT;
				return ANIMATE_OVERSHOOT_TO_SETPOINT; //reached setpoint
			}
		}
		else if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_ENDPOINT )
		{
			limb->pitch -= endpointRate * dir;
			while ( limb->pitch < 0 )
			{
				limb->pitch += 2 * PI;
			}
			while ( limb->pitch >= 2 * PI )
			{
				limb->pitch -= 2 * PI;
			}

			if ( limbAngleWithinRange(limb->pitch, endpointRate, endpoint) )
			{
				limb->pitch = endpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_NONE;
				return ANIMATE_OVERSHOOT_TO_ENDPOINT; //reached endpoint.
			}
		}
	}
	else if ( axis == ANIMATE_ROLL )
	{
		if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_SETPOINT )
		{
			limb->roll += setpointRate * dir;
			while ( limb->roll < 0 )
			{
				limb->roll += 2 * PI;
			}
			while ( limb->roll >= 2 * PI )
			{
				limb->roll -= 2 * PI;
			}

			if ( limbAngleWithinRange(limb->roll, setpointRate, setpoint) )
			{
				limb->roll = setpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_TO_ENDPOINT;
				return ANIMATE_OVERSHOOT_TO_SETPOINT; //reached setpoint
			}
		}
		else if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_ENDPOINT )
		{
			limb->roll -= endpointRate * dir;
			while ( limb->roll < 0 )
			{
				limb->roll += 2 * PI;
			}
			while ( limb->roll >= 2 * PI )
			{
				limb->roll -= 2 * PI;
			}

			if ( limbAngleWithinRange(limb->roll, endpointRate, endpoint) )
			{
				limb->roll = endpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_NONE;
				return ANIMATE_OVERSHOOT_TO_ENDPOINT; //reached endpoint.
			}
		}
	}
	else if ( axis == ANIMATE_YAW )
	{
		if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_SETPOINT )
		{
			limb->yaw += setpointRate * dir;
			while ( limb->yaw < 0 )
			{
				limb->yaw += 2 * PI;
			}
			while ( limb->yaw >= 2 * PI )
			{
				limb->yaw -= 2 * PI;
			}

			if ( limbAngleWithinRange(limb->yaw, setpointRate, setpoint) )
			{
				limb->yaw = setpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_TO_ENDPOINT;
				return ANIMATE_OVERSHOOT_TO_SETPOINT; //reached setpoint
			}
		}
		else if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_ENDPOINT )
		{
			limb->yaw -= endpointRate * dir;
			while ( limb->yaw < 0 )
			{
				limb->yaw += 2 * PI;
			}
			while ( limb->yaw >= 2 * PI )
			{
				limb->yaw -= 2 * PI;
			}

			if ( limbAngleWithinRange(limb->yaw, endpointRate, endpoint) )
			{
				limb->yaw = endpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_NONE;
				return ANIMATE_OVERSHOOT_TO_ENDPOINT; //reached endpoint.
			}
		}
	}
	else if ( axis == ANIMATE_Z )
	{
		if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_SETPOINT )
		{
			limb->z += setpointRate * dir;

			if ( limbAngleWithinRange(limb->z, setpointRate, setpoint) )
			{
				limb->z = setpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_TO_ENDPOINT;
				return ANIMATE_OVERSHOOT_TO_SETPOINT; //reached setpoint
			}
		}
		else if ( limb->monsterAnimationLimbOvershoot == ANIMATE_OVERSHOOT_TO_ENDPOINT )
		{
			limb->z -= endpointRate * dir;

			if ( limbAngleWithinRange(limb->z, endpointRate, endpoint) )
			{
				limb->z = endpoint;
				limb->monsterAnimationLimbOvershoot = ANIMATE_OVERSHOOT_NONE;
				return ANIMATE_OVERSHOOT_TO_ENDPOINT; //reached endpoint.
			}
		}
	}

	return -1;
}

int limbAnimateToLimit(Entity* limb, int axis, double rate, double setpoint, bool shake, double shakerate)
{
	if ( axis == 0 )
	{
		return 0;
	}

	double speedMultiplier = 1.0;

	if ( monsterGlobalAnimationMultiplier != 10 )
	{
		speedMultiplier = monsterGlobalAnimationMultiplier / 10.0;
		rate = rate * speedMultiplier;
		shakerate = shakerate * speedMultiplier;
	}

	if ( axis == ANIMATE_YAW )
	{
		while ( limb->yaw < 0 )
		{
			limb->yaw += 2 * PI;
		}
		while ( limb->yaw >= 2 * PI )
		{
			limb->yaw -= 2 * PI;
		}

		if ( limbAngleWithinRange(limb->yaw, rate, setpoint) )
		{
			limb->yaw = setpoint;
			if ( shake )
			{
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NONE )
				{
					// no direction for shake is set.
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_POSITIVE )
				{
					limb->yaw += shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_NEGATIVE;
				}
				else if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NEGATIVE )
				{
					limb->yaw -= shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
			}
			return 1; //reached setpoint
		}
		limb->yaw += rate;
	} 
	else if ( axis == ANIMATE_PITCH )
	{
		while ( limb->pitch < 0 )
		{
			limb->pitch += 2 * PI;
		}
		while ( limb->pitch >= 2 * PI )
		{
			limb->pitch -= 2 * PI;
		}

		if ( limbAngleWithinRange(limb->pitch, rate, setpoint) )
		{
			limb->pitch = setpoint;
			if ( shake )
			{
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NONE )
				{
					// no direction for shake is set.
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_POSITIVE )
				{
					limb->pitch += shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_NEGATIVE;
				}
				else if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NEGATIVE )
				{
					limb->pitch -= shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
			}
			return 1; //reached setpoint
		}
		limb->pitch += rate;
	} 
	else if ( axis == ANIMATE_ROLL )
	{
		while ( limb->roll < 0 )
		{
			limb->roll += 2 * PI;
		}
		while ( limb->roll >= 2 * PI )
		{
			limb->roll -= 2 * PI;
		}

		if ( limbAngleWithinRange(limb->roll, rate, setpoint) )
		{
			limb->roll = setpoint;
			if ( shake )
			{
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NONE )
				{
					// no direction for shake is set.
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_POSITIVE )
				{
					limb->roll += shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_NEGATIVE;
				}
				else if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NEGATIVE )
				{
					limb->roll -= shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
			}
			return 1; //reached setpoint
		}
		limb->roll += rate;
	}
	else if ( axis == ANIMATE_Z )
	{
		if ( limbAngleWithinRange(limb->z, rate, setpoint) )
		{
			limb->z = setpoint;
			if ( shake )
			{
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NONE )
				{
					// no direction for shake is set.
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
				if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_POSITIVE )
				{
					limb->z += shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_NEGATIVE;
				}
				else if ( limb->monsterAnimationLimbDirection == ANIMATE_DIR_NEGATIVE )
				{
					limb->z -= shakerate;
					limb->monsterAnimationLimbDirection = ANIMATE_DIR_POSITIVE;
				}
			}
			return 1; //reached setpoint
		}
		limb->z += rate;
	}
	else if ( axis == ANIMATE_WEAPON_YAW )
	{
		real_t& limbSkill = limb->behavior == &actPlayer ? limb->fskill[2] : limb->monsterWeaponYaw;
		while ( limbSkill < 0 )
		{
			limbSkill += 2 * PI;
		}
		while ( limbSkill >= 2 * PI )
		{
			limbSkill -= 2 * PI;
		}

		if ( limbAngleWithinRange(limbSkill, rate, setpoint) )
		{
			limbSkill = setpoint;
			return 1; //reached setpoint
		}
		limbSkill += rate;
	}

	return 0;
}

int limbAngleWithinRange(real_t angle, double rate, double setpoint)
{
	if ( rate > 0 )
	{
		if ( (angle <= (setpoint + rate)) && (angle >= (setpoint - rate)) )
		{
			return 1;
		}
	}
	else if ( rate < 0 )
	{
		if ( (angle >= (setpoint + rate)) && (angle <= (setpoint - rate)) )
		{
			return 1;
		}
	}

	return 0;
}

real_t normaliseAngle2PI(real_t angle)
{
	while ( angle >= 2 * PI )
	{
		angle -= 2 * PI;
	}
	while ( angle < 0 )
	{
		angle += 2 * PI;
	}

	return angle;
}

bool forceFollower(Entity& leader, Entity& follower)
{
	Stat* leaderStats = leader.getStats();
	Stat* followerStats = follower.getStats();
	if ( !leaderStats || !followerStats )
	{
		printlog("[forceFollower] Error: Either leader or follower did not have stats.");
		return false;
	}

	Uint32* myuid = (Uint32*) (malloc(sizeof(Uint32)));
	*myuid = follower.getUID();

	//Deal with the old leader.
	if ( followerStats->leader_uid != 0 )
	{
		Entity* oldLeader = uidToEntity(followerStats->leader_uid);
		if ( oldLeader )
		{
			Stat* oldLeaderStats = oldLeader->getStats();
			if ( oldLeaderStats )
			{
				if ( leader.behavior == &actPlayer 
					&& oldLeader == &leader )
				{
					//steamAchievementClient(leader.skill[2], "BARONY_ACH_CONFESSOR");
				}
				list_RemoveNodeWithElement<Uint32>(oldLeaderStats->FOLLOWERS, *myuid);
				if ( oldLeader->behavior == &actPlayer && !players[oldLeader->skill[2]]->isLocalPlayer() )
				{
					serverRemoveClientFollower(oldLeader->skill[2], *myuid);
				}
			}
		}
	}

	node_t* newNode = list_AddNodeLast(&leaderStats->FOLLOWERS);
	newNode->deconstructor = &defaultDeconstructor;
	newNode->size = sizeof(Uint32);
	newNode->element = myuid;

	follower.monsterState = 0;
	follower.monsterTarget = 0;
	follower.monsterAllyIndex = -1;
	followerStats->leader_uid = leader.getUID();

	for ( node_t* node = leaderStats->FOLLOWERS.first; node != nullptr; node = node->next )
	{
		Uint32* c = (Uint32*)node->element;
		Entity* entity = nullptr;
		if ( c )
		{
			entity = uidToEntity(*c);
		}
		if ( entity && entity->monsterTarget == *myuid )
		{
			entity->monsterReleaseAttackTarget(); // followers stop punching the new target.
		}
	}

	int player = leader.isEntityPlayer();
    
    if (player >= 0 && player < MAXPLAYERS && ((followerStats->type == HUMAN || followerStats->type == SLIME) || followerStats->name[0]))
    {
		// give us a random name (if necessary)
		if ( followerStats->type == HUMAN && 
			!followerStats->name[0] 
			&& !monsterNameIsGeneric(*followerStats)) {
			auto& names = followerStats->sex == FEMALE ?
				randomNPCNamesFemale : randomNPCNamesMale;
			const int choice = local_rng.uniform(0, (int)names.size() - 1);
			auto name = names[choice].c_str();
			size_t len = names[choice].size();
			stringCopy(followerStats->name, name, sizeof(Stat::name), len);
		}
		else if ( followerStats->type == SLIME
			&& !followerStats->name[0] )
		{
			std::string name = getMonsterLocalizedName(SLIME);
			stringCopy(followerStats->name, name.c_str(), sizeof(Stat::name), name.size());
		}
        
        // ... and a nametag
		if (!monsterNameIsGeneric(*followerStats) || followerStats->type == SLIME) {
			if (player == clientnum || splitscreen) {
				Entity* nametag = newEntityWithSpatialContext(-1, 1, map.entities, nullptr, &follower);
				nametag->x = follower.x;
				nametag->y = follower.y;
				nametag->z = follower.z - 6;
				nametag->sizex = 1;
				nametag->sizey = 1;
				nametag->flags[NOUPDATE] = true;
				nametag->flags[PASSABLE] = true;
				nametag->flags[SPRITE] = true;
				nametag->flags[UNCLICKABLE] = true;
				nametag->flags[BRIGHT] = true;
				nametag->behavior = &actSpriteNametag;
				nametag->parent = follower.getUID();
				nametag->scalex = 0.2;
				nametag->scaley = 0.2;
				nametag->scalez = 0.2;
				nametag->skill[0] = player;
				nametag->skill[1] = playerColor(player, colorblind_lobby, true);
			}
		}
    }
    
	if ( player > 0 && multiplayer == SERVER && !players[player]->isLocalPlayer() )
	{
		//Tell the client he suckered somebody into his cult.
		strcpy((char*) (net_packet->data), "LEAD");
		SDLNet_Write32((Uint32 )follower.getUID(), &net_packet->data[4]);
		std::string name = followerStats->name;
		if ( name != "" && name == MonsterData_t::getSpecialNPCName(*followerStats) )
		{
			name = followerStats->getAttribute("special_npc");
			name.insert(0, "$");
		}
        SDLNet_Write32(followerStats->type, &net_packet->data[8]);
		strcpy((char*)(&net_packet->data[12]), name.c_str());
		net_packet->data[12 + strlen(name.c_str())] = 0;
		net_packet->address.host = net_clients[player - 1].host;
		net_packet->address.port = net_clients[player - 1].port;
		net_packet->len = 12 + (int)strlen(name.c_str()) + 1;
		sendPacketSafe(net_sock, -1, net_packet, player - 1);

		serverUpdateAllyStat(player, follower.getUID(), followerStats->LVL, followerStats->HP, followerStats->MAXHP, followerStats->type);
	}

	if ( player >= 0 )
	{
		if ( !FollowerMenu[player].recentEntity && players[player]->isLocalPlayer() )
		{
			FollowerMenu[player].recentEntity = &follower;
		}
		if ( followerStats->monsterForceAllegiance == Stat::MONSTER_FORCE_PLAYER_ENEMY )
		{
			followerStats->monsterForceAllegiance = Stat::MONSTER_FORCE_ALLEGIANCE_NONE;
		}
	}

	if ( player >= 0 )
	{
		if ( leaderStats->type != HUMAN && followerStats->type == HUMAN )
		{
			steamAchievementClient(player, "BARONY_ACH_PITY_FRIEND");
		}
		else if ( leaderStats->type == VAMPIRE && followerStats->type == VAMPIRE )
		{
			if ( !strncmp(followerStats->name, "young vampire", strlen("young vampire")) )
			{
				steamAchievementClient(player, "BARONY_ACH_YOUNG_BLOOD");
			}
		}
	}

	return true;
}

bool Entity::handleMonsterSpecialAttack(Stat* myStats, Entity* target, double dist, bool forceDeinit)
{
	int specialRoll = 0;
	node_t* node = nullptr;
	int enemiesNearby = 0;
	int bonusFromHP = 0;
	bool hasrangedweapon = this->hasRangedWeapon(false, myStats);

	if ( myStats != nullptr )
	{
		if ( myStats->type == LICH 
			|| myStats->type == DEVIL 
			|| myStats->type == SHOPKEEPER
			|| myStats->type == LICH_FIRE
			|| myStats->type == LICH_ICE )
		{
			// monster should attack after this function is called.
			return true;
		}

		const bool weaponIsSpellbook = myStats->weapon
			&& itemCategory(myStats->weapon) == SPELLBOOK;

		if ( this->monsterSpecialTimer == 0 && !forceDeinit )
		{
			if ( myStats->MISC_FLAGS[STAT_FLAG_MONSTER_CAST_INVENTORY_SPELLBOOKS] > 0 
				&& (monsterSpecialState == MONSTER_SPELLCAST_GENERIC || monsterSpecialState == MONSTER_SPELLCAST_GENERIC2) )
			{
				monsterSpecialState = 0;
				if ( weaponIsSpellbook )
				{
					node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
					if ( node != nullptr )
					{
						swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						return true;
					}
					node = itemNodeInInventory(myStats, -1, MAGICSTAFF); // find weapon to re-equip
					if ( node != nullptr )
					{
						swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						return true;
					}
					else
					{
						monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
					}
				}
				return true;
			}

			switch ( myStats->type )
			{
				case BUGBEAR:
					break;
				case KOBOLD:
					if ( (hasrangedweapon && !weaponIsSpellbook) || myStats->weapon == nullptr )
					{
						specialRoll = local_rng.rand() % 20;
						//messagePlayer(0, "Rolled: %d", specialRoll);
						if ( myStats->HP < myStats->MAXHP / 2 )
						{
							if ( (dist < 40 && specialRoll < 10) || (dist < 100 && specialRoll < 5) ) // 50%/25% chance
							{
								node = itemNodeInInventory(myStats, -1, SPELLBOOK);
								if ( node != nullptr )
								{
									swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
									this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_KOBOLD;
								}
							}
						}
						else if ( myStats->HP < (0.8 * myStats->MAXHP) )
						{
							if ( (dist < 40 && specialRoll < 5) || (dist < 100 && specialRoll < 2) ) // 25%/10% chance
							{
								node = itemNodeInInventory(myStats, -1, SPELLBOOK);
								if ( node != nullptr )
								{
									swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
									this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_KOBOLD;
								}
							}
						}
					}
					break;
				case SUCCUBUS:
					if ( monsterSpecialState == SUCCUBUS_CHARM )
					{
						// special handled in succubusChooseWeapon()
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SUCCUBUS_CHARM;
						break;
					}
					break;
				case CRYSTALGOLEM:
					specialRoll = local_rng.rand() % 20;
					enemiesNearby = numTargetsAroundEntity(this, TOUCHRANGE, PI, MONSTER_TARGET_ENEMY);
					if ( enemiesNearby > 1 )
					{
						enemiesNearby = std::min(enemiesNearby, 4);
						if ( specialRoll < enemiesNearby * 2 ) // 10% for each enemy > 1, capped at 40%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOLEM;
							break;
						}
					}		
					
					specialRoll = local_rng.rand() % 20;
					if ( myStats->HP > myStats->MAXHP * 0.8 )
					{
						if ( specialRoll < 2 ) // 10%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOLEM;
						}
					}
					else if ( myStats->HP > myStats->MAXHP * 0.6 )
					{
						if ( specialRoll < 3 ) // 15%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOLEM;
						}
					}
					else if ( myStats->HP > myStats->MAXHP * 0.4 )
					{
						if ( specialRoll < 4 ) // 20%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOLEM;
						}
					}
					else if ( myStats->HP > myStats->MAXHP * 0.2 )
					{
						if ( specialRoll < 5 ) // 25%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOLEM;
						}
					}
					else if ( myStats->HP > myStats->MAXHP * 0.2 )
					{
						if ( specialRoll < 5 ) // 25%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOLEM;
						}
					}
					break;
				case COCKATRICE:
					specialRoll = local_rng.rand() % 20;
					//specialRoll = 0;
					// check for paralyze first
					enemiesNearby = std::min(numTargetsAroundEntity(this, STRIKERANGE * 2, PI, MONSTER_TARGET_ENEMY), 4);
					
					if ( myStats->HP <= myStats->MAXHP * 0.5 )
					{
						bonusFromHP = 4; // +20% chance if on low health
					}
					if ( specialRoll < (enemiesNearby * 2 + bonusFromHP) ) // +10% for each enemy, capped at 40%
					{
						node = itemNodeInInventory(myStats, -1, SPELLBOOK);
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_COCKATRICE_STONE;
						}
						break;
					}

					// nothing selected, look for double attack.
					specialRoll = local_rng.rand() % 20;
					if ( myStats->HP > myStats->MAXHP * 0.8 )
					{
						if ( specialRoll < 2 ) // 10%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_COCKATRICE_ATK;
						}
					}
					else if ( myStats->HP > myStats->MAXHP * 0.6 )
					{
						if ( specialRoll < 2 ) // 10%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_COCKATRICE_ATK;
						}
					}
					else if ( myStats->HP > myStats->MAXHP * 0.4 )
					{
						if ( specialRoll < 3 ) // 15%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_COCKATRICE_ATK;
						}
					}
					else if ( myStats->HP > myStats->MAXHP * 0.2 )
					{
						if ( specialRoll < 4 ) // 20%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_COCKATRICE_ATK;
						}
					}
					else if ( myStats->HP <= myStats->MAXHP * 0.2 )
					{
						if ( specialRoll < 5 ) // 25%
						{
							this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_COCKATRICE_ATK;
						}
					}
					break;
				case SLIME:
					// spray magic
					if ( monsterSpecialState == SLIME_CAST )
					{
						// special handled in slimeChooseWeapon()
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SLIME_SPRAY;
					}
					break;
				case REVENANT_SKULL:
					// magic
					specialRoll = local_rng.rand() % 10;
					if ( specialRoll == 0 )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SKULL_CAST;
					}
					break;
				case FLAME_ELEMENTAL:
					// magic
					specialRoll = local_rng.rand() % 10;
					if ( specialRoll == 0 )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SKULL_CAST;
					}
					break;
				case MOTH_SMALL:
					// magic
					if ( monsterSpecialState == MOTH_CAST )
					{
						// special handled in mothChooseWeapon()
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MOTH_CAST;
					}
					break;
				case DRYAD:
					// magic
					if ( (monsterSpecialState >= MONSTER_D_SPECIAL_CAST1
						&& monsterSpecialState <= MONSTER_D_SPECIAL_CAST3) )
					{
						// special handled in monsterDChooseWeapon()
						if ( monsterSpecialState == MONSTER_D_SPECIAL_CAST2 )
						{
							monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MONSTER_D_PUSH;
						}
						else
						{
							monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MONSTER_D;
						}
					}
					break;
				case MYCONID:
					// special handled in monsterMChooseWeapon()
					if ( monsterSpecialState == MONSTER_M_SPECIAL_THROW )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MONSTER_M_THROW;
					}
					else if ( (monsterSpecialState >= MONSTER_M_SPECIAL_CAST1
						&& monsterSpecialState <= MONSTER_M_SPECIAL_CAST3) )
					{
						if ( monsterSpecialState == MONSTER_M_SPECIAL_CAST1 )
						{
							monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MONSTER_M_CAST_SHORT;
						}
						else
						{
							monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MONSTER_M_CAST_LONG;
						}
					}
					break;
				case GREMLIN:
					// special handled in monsterGChooseWeapon()
					if ( monsterSpecialState == MONSTER_G_SPECIAL_THROW )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MONSTER_G_THROW;
					}
					else if ( monsterSpecialState == MONSTER_G_SPECIAL_CAST1 )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_MONSTER_G_CAST;
					}
					break;
				case SPIDER:
					// spray web
					if ( dist < STRIKERANGE * 2 )
					{
						specialRoll = local_rng.rand() % 20;
						enemiesNearby = std::min(numTargetsAroundEntity(this, STRIKERANGE * 2, PI, MONSTER_TARGET_ENEMY), 4);
						//messagePlayer(0, "spider roll %d", specialRoll);
						if ( myStats->hasAttribute("special_npc") )
						{
							if ( myStats->HP <= myStats->MAXHP * 0.4 )
							{
								bonusFromHP = 20; // +100% chance
							}
							else if ( myStats->HP <= myStats->MAXHP * 1.0 )
							{
								bonusFromHP = 10; // +50% chance
							}
						}
						else 
						{
							if ( myStats->HP <= myStats->MAXHP * 0.4 )
							{
								bonusFromHP = 8; // +40% chance
							}
							else if ( myStats->HP <= myStats->MAXHP * 0.8 )
							{
								bonusFromHP = 4; // +20% chance
							}
						}
						if ( specialRoll < (enemiesNearby * 2 + bonusFromHP) ) // +10% for each enemy, capped at 40%
						{
							node = itemNodeInInventory(myStats, -1, SPELLBOOK);
							if ( node != nullptr )
							{
								monsterSpecialState = SPIDER_CAST;
								swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
								this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SPIDER_CAST;
								serverUpdateEntitySkill(this, 33); // for clients to handle animation
							}
							else
							{
								if ( weaponIsSpellbook )
								{
									monsterSpecialState = SPIDER_CAST;
									this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SPIDER_CAST;
									serverUpdateEntitySkill(this, 33); // for clients to handle animation
								}
							}
							break;
						}
					}
					break;
				case INSECTOID:
					if ( monsterSpecialState == INSECTOID_DOUBLETHROW_FIRST || monsterSpecialState == INSECTOID_DOUBLETHROW_SECOND )
					{
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_INSECTOID_THROW;
						break;
					}

					// spray acid
					if ( dist < STRIKERANGE * 2 )
					{
						specialRoll = local_rng.rand() % 20;
						enemiesNearby = std::min(numTargetsAroundEntity(this, STRIKERANGE * 2, PI, MONSTER_TARGET_ENEMY), 4);
						//messagePlayer(0, "insectoid roll %d", specialRoll);
						if ( myStats->HP <= myStats->MAXHP * 0.8 )
						{
							bonusFromHP = 4; // +20% chance if on low health
						}
						if ( specialRoll < (enemiesNearby * 2 + bonusFromHP) ) // +10% for each enemy, capped at 40%
						{
							node = itemNodeInInventory(myStats, -1, SPELLBOOK);
							if ( node != nullptr )
							{
								monsterSpecialState = INSECTOID_ACID;
								swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
								this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_INSECTOID_ACID;
								serverUpdateEntitySkill(this, 33); // for clients to handle animation
							}
							else
							{
								if ( weaponIsSpellbook )
								{
									monsterSpecialState = INSECTOID_ACID;
									this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_INSECTOID_ACID;
									serverUpdateEntitySkill(this, 33); // for clients to handle animation
								}
							}
							break;
						}
					}
					// throwing weapon special handled in insectoidChooseWeapon()
					break;
				case INCUBUS:
					if ( monsterSpecialState == INCUBUS_CONFUSION )
					{
						// throwing weapon special handled in incubusChooseWeapon()
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_INCUBUS_CONFUSION;
						break;
					}
					else if ( monsterSpecialState == INCUBUS_STEAL )
					{
						// special handled in incubusChooseWeapon()
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_INCUBUS_STEAL;
						break;
					}
					else if ( monsterSpecialState == INCUBUS_TELEPORT )
					{
						// special handled in incubusChooseWeapon()
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_INCUBUS_TELEPORT_TARGET;
						break;
					}
					else if ( monsterSpecialState == INCUBUS_CHARM )
					{
						// special handled in incubusChooseWeapon()
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_INCUBUS_CHARM;
						break;
					}
					break;
				case VAMPIRE:
					if ( monsterSpecialState == VAMPIRE_CAST_AURA )
					{
						// special handled in vampireChooseWeapon()
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_VAMPIRE_AURA;
					}
					else if ( monsterSpecialState == VAMPIRE_CAST_DRAIN )
					{
						// special handled in vampireChooseWeapon()
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_VAMPIRE_DRAIN;
					}
					break;
				case SHADOW:
					if ( monsterSpecialState == SHADOW_SPELLCAST )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SHADOW_SPELLCAST;
					}
					else if ( monsterSpecialState == SHADOW_TELEPORT_ONLY )
					{
						// special handled in shadowChooseWeapon(), teleport code in path state.
						this->monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SHADOW_TELEPORT;
						break;
					}
					break;
				case GOATMAN:
					if ( monsterSpecialState == GOATMAN_POTION )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOATMAN_DRINK;
					}
					else if ( monsterSpecialState == GOATMAN_THROW )
					{
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_GOATMAN_THROW;
					}
					break;
				default:
					break;
			}

			if ( monsterSpecialTimer > 0 )
			{
				monsterSpecialAttackUnequipSafeguard = (real_t)TICKS_PER_SECOND * 2;
			}
		}
		else if ( this->monsterSpecialTimer > 0 || forceDeinit )
		{
			bool shouldAttack = true;
			bool deinitSuccess = false;

			if ( myStats->MISC_FLAGS[STAT_FLAG_MONSTER_CAST_INVENTORY_SPELLBOOKS] > 0 )
			{
				if ( monsterSpecialState == MONSTER_SPELLCAST_GENERIC )
				{
					monsterSpecialState = MONSTER_SPELLCAST_GENERIC2;
					return true;
				}
				else if ( monsterSpecialState == MONSTER_SPELLCAST_GENERIC2 || forceDeinit )
				{
					monsterSpecialState = 0;
					node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
					if ( node != nullptr )
					{
						swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						monsterSpecialAttackUnequipSafeguard = (real_t)MONSTER_SPECIAL_SAFEGUARD_TIMER_BASE;
						return true;
					}
					node = itemNodeInInventory(myStats, -1, MAGICSTAFF); // find weapon to re-equip
					if ( node != nullptr )
					{
						swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						monsterSpecialAttackUnequipSafeguard = (real_t)MONSTER_SPECIAL_SAFEGUARD_TIMER_BASE;
						return true;
					}
					else
					{
						monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
					}
					monsterSpecialAttackUnequipSafeguard = (real_t)MONSTER_SPECIAL_SAFEGUARD_TIMER_BASE;
					return true;
				}
			}

			switch ( myStats->type )
			{
				case KOBOLD:
					node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
					if ( node != nullptr )
					{
						swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
					}
					else
					{
						monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);	
					}
					deinitSuccess = true;
					break;
				case GNOME:
					break;
				case SUCCUBUS:
					if ( monsterSpecialState == SUCCUBUS_CHARM || forceDeinit )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to handle animation
						deinitSuccess = true;
					}
					break;
				case SLIME:
					if ( monsterSpecialState == SLIME_CAST || forceDeinit )
					{
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to handle animation
						shouldAttack = false;
						deinitSuccess = true;
					}
					break;
				case REVENANT_SKULL:
				case FLAME_ELEMENTAL:
					if ( monsterSpecialState == SKULL_CAST || forceDeinit )
					{
						monsterSpecialState = 0;
						shouldAttack = false;
						deinitSuccess = true;
					}
					break;
				case MOTH_SMALL:
					if ( monsterSpecialState == MOTH_CAST || forceDeinit )
					{
						monsterSpecialState = 0;
						shouldAttack = false;
						deinitSuccess = true;
					}
					break;
				case DRYAD:
					if ( (monsterSpecialState >= MONSTER_D_SPECIAL_CAST1 
						&& monsterSpecialState <= MONSTER_D_SPECIAL_CAST3)
						|| forceDeinit )
					{
						monsterSpecialState = 0;
						shouldAttack = false;
						deinitSuccess = true;
					}
					break;
				case SPIDER:
					if ( monsterSpecialState == SPIDER_CAST || forceDeinit )
					{
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to handle animation
						monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						shouldAttack = false;
						deinitSuccess = true;
					}
					break;
				case INSECTOID:
					if ( monsterSpecialState == INSECTOID_ACID || forceDeinit )
					{
						monsterSpecialState = 0;
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						}
						shouldAttack = false;
						serverUpdateEntitySkill(this, 33); // for clients to handle animation
						deinitSuccess = true;
					}
					else if ( monsterSpecialState == INSECTOID_DOUBLETHROW_SECOND )
					{
						monsterSpecialState = 0;
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, THROWN);
						}
						shouldAttack = false;
						serverUpdateEntitySkill(this, 33); // for clients to handle animation
						deinitSuccess = true;
					}
					break;
				case COCKATRICE:
					monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
					deinitSuccess = true;
					break;
				case INCUBUS:
					if ( monsterSpecialState == INCUBUS_CONFUSION )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, POTION);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					else if ( monsterSpecialState == INCUBUS_STEAL )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					else if ( monsterSpecialState == INCUBUS_TELEPORT_STEAL )
					{
						// this flag will be cleared in incubusChooseWeapon
					}
					else if ( monsterSpecialState == INCUBUS_TELEPORT )
					{
						// this flag will be cleared in incubusChooseWeapon
					}
					else if ( monsterSpecialState == INCUBUS_CHARM || forceDeinit )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					break;
				case VAMPIRE:
					if ( monsterSpecialState == VAMPIRE_CAST_AURA || forceDeinit )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					else if ( monsterSpecialState == VAMPIRE_CAST_DRAIN )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					break;
				case SHADOW:
					if ( monsterSpecialState == SHADOW_SPELLCAST || forceDeinit ) //TODO: This code is destroying spells?
					{
						//TODO: Nope, this code isn't destroying spells. Something *before* this code is.
						//messagePlayer(clientnum, "[DEBUG: handleMonsterSpecialAttack()] Resolving shadow's spellcast.");
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, SPELLBOOK);
						}
						/*Item *spellbook = newItem(static_cast<ItemType>(0), static_cast<Status>(0), 0, 1, local_rng.rand(), 0, &myStats->inventory);
						copyItem(spellbook, myStats->weapon);
						dropItemMonster(myStats->weapon, this, myStats, 1);*/
						shouldAttack = false;
						monsterSpecialState = 0;
						monsterSpecialTimer = MONSTER_SPECIAL_COOLDOWN_SHADOW_SPELLCAST;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					break;
				case GOATMAN:
					if ( monsterSpecialState == GOATMAN_POTION || forceDeinit )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, POTION);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					else if ( monsterSpecialState == GOATMAN_THROW )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, THROWN);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					break;
				case MYCONID:
					if ( (monsterSpecialState >= MONSTER_M_SPECIAL_CAST1
						&& monsterSpecialState <= MONSTER_M_SPECIAL_CAST3) )
					{
						monsterSpecialState = 0;
						shouldAttack = false;
						deinitSuccess = true;
					}
					else if ( monsterSpecialState == MONSTER_M_SPECIAL_THROW || forceDeinit )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, THROWN);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					break;
				case GREMLIN:
					if ( monsterSpecialState == MONSTER_G_SPECIAL_CAST1 )
					{
						monsterSpecialState = 0;
						shouldAttack = false;
						deinitSuccess = true;
					}
					else if ( monsterSpecialState == MONSTER_G_SPECIAL_THROW || forceDeinit )
					{
						node = itemNodeInInventory(myStats, -1, WEAPON); // find weapon to re-equip
						if ( node != nullptr )
						{
							swapMonsterWeaponWithInventoryItem(this, myStats, node, false, true);
						}
						else
						{
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, THROWN);
							monsterUnequipSlotFromCategory(myStats, &myStats->weapon, POTION);
						}
						shouldAttack = false;
						monsterSpecialState = 0;
						serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
						deinitSuccess = true;
					}
					break;
				default:
					break;
			}

			if ( deinitSuccess )
			{
				monsterSpecialAttackUnequipSafeguard = (real_t)MONSTER_SPECIAL_SAFEGUARD_TIMER_BASE;
			}

			// Whether monster should attack following the unequip action.
			return shouldAttack;
		}
	}
	// monster should attack after this function is called.
	return true;
}

void getTargetsAroundEntity(Entity* my, Entity* originalTarget, double distToFind, real_t angleToSearch, int searchType, list_t** list, int* count)
{
	Entity* entity = nullptr;
	node_t* node = nullptr;
	node_t* node2 = nullptr;
	const double distanceSquaredLimit = distToFind * distToFind;
	const bool unrestrictedAngle = angleToSearch >= PI;
	const bool useDotAngleCheck = !unrestrictedAngle
		&& angleToSearch >= 0.0
		&& angleToSearch <= PI / 2;
	const real_t angleCos = useDotAngleCheck ? cos(angleToSearch) : 0.0;
	const real_t originX = my->x;
	const real_t originY = my->y;
	const real_t myYaw = my->yaw;
	const real_t yawCos = useDotAngleCheck ? cos(myYaw) : 0.0;
	const real_t yawSin = useDotAngleCheck ? sin(myYaw) : 0.0;
	const bool searchEnemies = searchType == MONSTER_TARGET_ENEMY;
	const bool searchFriends = searchType == MONSTER_TARGET_FRIEND;
	const bool searchPlayers = searchType == MONSTER_TARGET_PLAYER;
	Stat* myStats = (searchEnemies || searchFriends)
		? my->getStats() : nullptr;

	// aoe
	for ( node = map.creatures->first; node != nullptr; node = node->next ) //Only looks at monsters and players, don't iterate all entities (map.entities).
	{
		entity = (Entity*)node->element;
		const auto entityBehavior = entity->behavior;
		if ( (entityBehavior == &actMonster || entityBehavior == &actPlayer) && entity != originalTarget && entity != my )
		{
			const real_t entityX = entity->x;
			const real_t entityY = entity->y;
			const real_t dx = originX - entityX;
			const real_t dy = originY - entityY;
			const real_t distanceSquared = dx * dx + dy * dy;
			if ( distanceSquared >= distanceSquaredLimit )
			{
				continue;
			}

			if ( searchEnemies )
			{
				Stat* entityStats = entity->getStats();
				if ( !my->checkEnemy(entity, myStats, entityStats) )
				{
					continue;
				}
			}
			else if ( searchFriends )
			{
				Stat* entityStats = entity->getStats();
				if ( !my->checkFriend(entity, myStats, entityStats) )
				{
					continue;
				}
			}
			else if ( searchPlayers )
			{
				if ( entityBehavior != &actPlayer )
				{
					continue;
				}
			}
				bool withinAngle = unrestrictedAngle;
				if ( useDotAngleCheck )
				{
					const real_t forwardDot = (entityX - originX) * yawCos
						+ (entityY - originY) * yawSin;
					withinAngle = forwardDot >= 0.0
						&& forwardDot * forwardDot >= distanceSquared * angleCos * angleCos;
				}
				else if ( !unrestrictedAngle )
				{
					double aoeTangent = atan2(entityY - originY, entityX - originX);
					real_t angle = myYaw - aoeTangent;
					while ( angle >= PI )
					{
						angle -= PI * 2;
					}
					while ( angle < -PI )
					{
						angle += PI * 2;
					}
					withinAngle = abs(angle) <= angleToSearch;
				}
				if ( withinAngle ) // searches in 2x the given angle, +/- from yaw.
			{
				// Distance was checked before the angle calculation so distant
				// creatures do not pay for atan2().
				if ( count )
				{
					++(*count);
					continue;
				}
				//If this is the first entity found, the list needs to be created.
				if ( list && !(*list) )
				{
					*list = (list_t*)malloc(sizeof(list_t));
					(*list)->first = nullptr;
					(*list)->last = nullptr;
				}
				if ( list )
				{
					node2 = list_AddNodeLast(*list);
					node2->element = entity;
					node2->deconstructor = &emptyDeconstructor;
					node2->size = sizeof(Entity*);
				}
			}
		}
	}
	return;
}

int numTargetsAroundEntity(Entity* my, double distToFind, real_t angleToSearch, int searchType)
{
	int count = 0;
	getTargetsAroundEntity(my, nullptr, distToFind, angleToSearch, searchType, nullptr, &count);
	return count;
}
bool handleCustomMonsterDialogue(
    int monsterclicked,
    Entity* my,
    Stat* myStats
)
{
    if ( !my
        || !myStats )
    {
        return false;
    }

    if ( monsterclicked < 0
        || monsterclicked >= MAXPLAYERS )
    {
        return false;
    }

    if ( !players[monsterclicked]
        || !players[monsterclicked]->entity )
    {
        return false;
    }

    /*
     * Recruited followers must no longer enter the authored NPC dialogue
     * path. Keeping the dialogue active on an ally can repeatedly reclaim
     * GUI focus and immediately close menus such as the inventory.
     */
    if ( my->monsterAllyIndex >= 0
        || (my->persistentID > 0
            && persistentStoryGetNPCFlag(
                monsterclicked,
                map.filename[0] ? map.filename : map.name,
                my->persistentID,
                "recruited"
            )) )
    {
        return false;
    }

    if ( myStats->customDialogueID[0]
        == '\0' )
    {
        return false;
    }

    const CustomDialogueDefinition* definition =
        getCustomDialogueDefinition(
            myStats->customDialogueID
        );

    if ( !definition )
    {
        players[monsterclicked]
            ->worldUI
            .worldTooltipDialogue
            .createDialogueTooltip(
                my->getUID(),
                Player::WorldUI_t
                    ::WorldTooltipDialogue_t
                    ::DIALOGUE_NPC,
                "This character's dialogue could not be loaded."
            );

        return true;
    }

    const std::string sourceMap =
        map.filename[0]
            ? map.filename
            : map.name;

    Sint32 currentNodeID =
        definition->startNode;

    if ( multiplayer != CLIENT
        && my->persistentID > 0 )
    {
        const std::string assignedDialogue =
            persistentStoryGetNPCDialogue(
                sourceMap,
                my->persistentID
            );

        /*
         * A newly assigned or changed dialogue graph begins at its
         * authored start node.
         */
        if ( assignedDialogue
            != definition->dialogueID )
        {
            persistentStoryAssignNPCDialogue(
                sourceMap,
                my->persistentID,
                definition->dialogueID
            );

            persistentStorySetNPCNode(
                monsterclicked,
                sourceMap,
                my->persistentID,
                definition->startNode
            );
        }

        currentNodeID =
            persistentStoryGetNPCNode(
                monsterclicked,
                sourceMap,
                my->persistentID,
                definition->startNode
            );
    }

    auto nodeIterator =
        definition->nodes.find(
            currentNodeID
        );

    if ( nodeIterator
        == definition->nodes.end() )
    {
        printlog(
            "[Custom Dialogue] NPC persistent ID %d referenced missing node %d in dialogue '%s'; resetting to start node %d.",
            my->persistentID,
            currentNodeID,
            definition->dialogueID.c_str(),
            definition->startNode
        );

        currentNodeID =
            definition->startNode;

        nodeIterator =
            definition->nodes.find(
                currentNodeID
            );
    }

    if ( nodeIterator
        == definition->nodes.end() )
    {
        players[monsterclicked]
            ->worldUI
            .worldTooltipDialogue
            .createDialogueTooltip(
                my->getUID(),
                Player::WorldUI_t
                    ::WorldTooltipDialogue_t
                    ::DIALOGUE_NPC,
                "This character's dialogue contains an invalid node."
            );

        return true;
    }

    /*
     * Conditions redirect before the selected dialogue is displayed.
     */
    if ( !nodeIterator->second.conditionType.empty() )
    {
        const CustomDialogueNode& conditionNode =
            nodeIterator->second;

        bool conditionResult = false;

        if ( conditionNode.conditionType == "has_item" )
        {
            ItemType conditionItemType =
                TOOL_TORCH;

            if ( !resolveCustomDialogueItemType(
                    conditionNode.conditionItem,
                    conditionNode.conditionItemStableID,
                    conditionItemType
                ) )
            {
                printlog(
                    "[Custom Dialogue] Dialogue '%s' node %d could not resolve item '%s' at runtime.",
                    definition->dialogueID.c_str(),
                    conditionNode.id,
                    customDialogueItemReferenceLabel(
                        conditionNode.conditionItem,
                        conditionNode.conditionItemStableID).c_str()
                );
            }
            else
            {
                Item* matchingItem =
                    findCustomDialoguePlayerItem(
                        monsterclicked,
                        conditionItemType,
                        conditionNode.conditionItemCount
                    );

                conditionResult = matchingItem != nullptr;

                if ( conditionResult
                    && conditionNode.consumeConditionItem
                    && !consumeCustomDialoguePlayerItem(
                        monsterclicked, matchingItem,
                        conditionNode.conditionItemCount) )
                {
                    printlog(
                        "[Custom Dialogue] Failed to consume %d '%s' item(s) from player %d.",
                        conditionNode.conditionItemCount,
                        customDialogueItemReferenceLabel(
                            conditionNode.conditionItem,
                            conditionNode.conditionItemStableID).c_str(),
                        monsterclicked
                    );
                    conditionResult = false;
                }
            }
        }
        else if ( conditionNode.conditionType
            == "quest_completed" )
        {
            conditionResult =
                persistentStoryQuestIsCompleted(
                    monsterclicked,
                    conditionNode.conditionQuestID
                );
        }
        else if ( conditionNode.conditionType
            == "quest_stage" )
        {
            const Sint32 questStage =
                persistentStoryGetQuestStage(
                    monsterclicked,
                    conditionNode.conditionQuestID,
                    0
                );

            if ( conditionNode.conditionComparison
                == "at_least" )
            {
                conditionResult =
                    questStage
                    >= conditionNode.conditionQuestStage;
            }
            else if ( conditionNode.conditionComparison
                == "at_most" )
            {
                conditionResult =
                    questStage
                    <= conditionNode.conditionQuestStage;
            }
            else
            {
                conditionResult =
                    questStage
                    == conditionNode.conditionQuestStage;
            }
        }

        else if ( conditionNode.conditionType
            == "quest_started" )
        {
            conditionResult =
                persistentStoryQuestIsStarted(
                    monsterclicked,
                    conditionNode.conditionQuestID
                );
        }
        else if ( conditionNode.conditionType
            == "quest_accepted" )
        {
            conditionResult =
                persistentStoryQuestIsAccepted(
                    monsterclicked,
                    conditionNode.conditionQuestID
                );
        }
        else if ( conditionNode.conditionType
            == "quest_failed" )
        {
            conditionResult =
                persistentStoryQuestIsFailed(
                    monsterclicked,
                    conditionNode.conditionQuestID
                );
        }
        else if ( conditionNode.conditionType
            == "has_gold" )
        {
            conditionResult =
                stats[monsterclicked]
                && stats[monsterclicked]->GOLD
                    >= conditionNode.conditionGoldAmount;

            if ( conditionResult
                && conditionNode.consumeConditionGold )
            {
                stats[monsterclicked]->GOLD -=
                    conditionNode.conditionGoldAmount;

                if ( multiplayer == SERVER
                    && monsterclicked > 0
                    && !client_disconnected[monsterclicked]
                    && !players[monsterclicked]->isLocalPlayer() )
                {
                    strcpy(
                        reinterpret_cast<char*>(
                            net_packet->data
                        ),
                        "GOLD"
                    );

                    SDLNet_Write32(
                        stats[monsterclicked]->GOLD,
                        &net_packet->data[4]
                    );

                    net_packet->address.host =
                        net_clients[monsterclicked - 1].host;

                    net_packet->address.port =
                        net_clients[monsterclicked - 1].port;

                    net_packet->len = 8;

                    sendPacketSafe(
                        net_sock,
                        -1,
                        net_packet,
                        monsterclicked - 1
                    );
                }
            }
        }
        else if ( conditionNode.conditionType
            == "node_seen" )
        {
            conditionResult =
                persistentStoryNPCNodeWasSeen(
                    monsterclicked,
                    sourceMap,
                    my->persistentID,
                    conditionNode.conditionSeenNodeID
                );
        }
        else if ( conditionNode.conditionType
            == "world_flag" )
        {
            conditionResult =
                persistentStoryGetWorldFlag(
                    conditionNode.conditionStoryID
                )
                == conditionNode.conditionFlagValue;
        }
        else if ( conditionNode.conditionType
            == "npc_flag" )
        {
            conditionResult =
                persistentStoryGetNPCFlag(
                    monsterclicked,
                    sourceMap,
                    my->persistentID,
                    conditionNode.conditionStoryID
                )
                == conditionNode.conditionFlagValue;
        }
        else if ( conditionNode.conditionType
            == "world_variable"
            || conditionNode.conditionType
                == "npc_variable" )
        {
            const Sint32 storyValue =
                conditionNode.conditionType
                    == "world_variable"
                ? persistentStoryGetWorldVariable(
                    conditionNode.conditionStoryID,
                    0
                )
                : persistentStoryGetNPCVariable(
                    monsterclicked,
                    sourceMap,
                    my->persistentID,
                    conditionNode.conditionStoryID,
                    0
                );

            if ( conditionNode.conditionComparison
                == "not_equals" )
            {
                conditionResult =
                    storyValue
                    != conditionNode.conditionStoryValue;
            }
            else if ( conditionNode.conditionComparison
                == "at_least" )
            {
                conditionResult =
                    storyValue
                    >= conditionNode.conditionStoryValue;
            }
            else if ( conditionNode.conditionComparison
                == "at_most" )
            {
                conditionResult =
                    storyValue
                    <= conditionNode.conditionStoryValue;
            }
            else
            {
                conditionResult =
                    storyValue
                    == conditionNode.conditionStoryValue;
            }
        }

        currentNodeID =
            conditionResult
                ? conditionNode.conditionTrueNode
                : conditionNode.conditionFalseNode;

        nodeIterator =
            definition->nodes.find(
                currentNodeID
            );

        if ( nodeIterator
            == definition->nodes.end() )
        {
            players[monsterclicked]
                ->worldUI
                .worldTooltipDialogue
                .createDialogueTooltip(
                    my->getUID(),
                    Player::WorldUI_t
                        ::WorldTooltipDialogue_t
                        ::DIALOGUE_NPC,
                    "This character's dialogue contains an invalid condition branch."
                );

            return true;
        }
    }

    const CustomDialogueNode& node =
        nodeIterator->second;

	if ( !node.choices.empty() )
	{
		/*
		 * Freeze only the NPC while the player is choosing a response. The player
		 * keeps normal movement control. MONSTER_STATE_TALK already keeps the NPC
		 * stationary and turns it toward the current player.
		 */
		if ( multiplayer != CLIENT )
		{
			my->monsterState = MONSTER_STATE_TALK;
			my->monsterTarget = players[monsterclicked]->entity->getUID();
			my->monsterTargetX = players[monsterclicked]->entity->x;
			my->monsterTargetY = players[monsterclicked]->entity->y;
			MONSTER_VELX = 0;
			MONSTER_VELY = 0;
			if ( multiplayer == SERVER )
			{
				serverUpdateEntitySkill(my, 0);
				serverUpdateEntitySkill(my, 1);
			}
		}

		std::vector<CustomDialogueChoice> availableChoices;
		std::vector<std::string> choiceTexts;

		for ( const CustomDialogueChoice& choice :
			node.choices )
		{
			if ( choice.once
				&& persistentStoryNPCChoiceWasUsed(
					monsterclicked,
					sourceMap,
					my->persistentID,
					choice.id
				) )
			{
				continue;
			}

			if ( !evaluateCustomDialogueChoiceCondition(
					choice,
					monsterclicked,
					sourceMap,
					my->persistentID
				) )
			{
				continue;
			}

			if ( choice.questAccept
				&& !definition->questID.empty()
				&& !definition->questRepeatable
				&& persistentStoryQuestIsCompleted(
					monsterclicked,
					definition->questID
				) )
			{
				continue;
			}

			availableChoices.push_back(choice);
			choiceTexts.push_back(choice.text);
		}

		if ( !availableChoices.empty() )
		{
			PendingCustomDialogueChoiceState& pending =
				pendingCustomDialogueChoices[
					monsterclicked
				];

			pending.active = true;
			pending.npcUID = my->getUID();
			pending.npcPersistentID =
				my->persistentID;
			pending.sourceMap = sourceMap;
			pending.dialogueID =
				definition->dialogueID;
			pending.nodeID = node.id;
			pending.choices =
				availableChoices;

			players[monsterclicked]
				->worldUI
				.worldTooltipDialogue
				.createDialogueChoiceTooltip(
					my->getUID(),
					Player::WorldUI_t
						::WorldTooltipDialogue_t
						::DIALOGUE_NPC,
					node.text,
					choiceTexts
				);

			if ( multiplayer != CLIENT
				&& my->persistentID > 0 )
			{
				persistentStorySetNPCNodeSeen(
					monsterclicked,
					sourceMap,
					my->persistentID,
					"node_"
						+ std::to_string(node.id),
					true
				);
			}

			return true;
		}
	}

	/*
	 * A node without an available choice is not an active held conversation.
	 * Release the NPC from TALK so its normal AI can move again.
	 */
	if ( multiplayer != CLIENT
		&& my->monsterState == MONSTER_STATE_TALK )
	{
		my->monsterState = MONSTER_STATE_WAIT;
		my->monsterTarget = 0;
		my->monsterTargetX = my->x;
		my->monsterTargetY = my->y;
		if ( multiplayer == SERVER )
		{
			serverUpdateEntitySkill(my, 0);
			serverUpdateEntitySkill(my, 1);
		}
	}

    players[monsterclicked]
        ->worldUI
        .worldTooltipDialogue
        .createDialogueTooltip(
            my->getUID(),
            Player::WorldUI_t
                ::WorldTooltipDialogue_t
                ::DIALOGUE_NPC,
            node.text.c_str()
        );

    if ( multiplayer != CLIENT
        && my->persistentID > 0
        && !node.actionID.empty() )
    {
        const std::string actionFlag =
            "dialogue_action_"
            + node.actionID;

        if ( !persistentStoryGetNPCFlag(
                monsterclicked,
                sourceMap,
                my->persistentID,
                actionFlag
            ) )
        {
            ItemType authoredRewardType = POTION_HEALING;
            const bool rewardAvailable =
                (node.rewardItem.empty() && node.rewardItemStableID.empty())
                || resolveCustomDialogueRewardItemType(
                    node.rewardItem,
                    node.rewardItemStableID,
                    authoredRewardType);
            if ( !rewardAvailable )
            {
                printlog(
                    "[Custom Dialogue] Deferred node action '%s': reward item '%s' is unavailable.",
                    node.actionID.c_str(),
                    customDialogueItemReferenceLabel(
                        node.rewardItem,
                        node.rewardItemStableID).c_str()
                );
            }
            else
            {
            if ( node.questAccept )
            {
                persistentStorySetQuestAccepted(
                    monsterclicked,
                    definition->questID,
                    true
                );
            }

            if ( node.questStage >= 0 )
            {
                persistentStorySetQuestStage(
                    monsterclicked,
                    definition->questID,
                    node.questStage
                );
            }

            if ( node.questComplete )
            {
                persistentStorySetQuestCompleted(
                    monsterclicked,
                    definition->questID,
                    true
                );
            }

            if ( !node.setWorldFlagID.empty() )
            {
                persistentStorySetWorldFlag(
                    node.setWorldFlagID,
                    node.setWorldFlagValue
                );
            }

            if ( !node.setWorldVariableID.empty() )
            {
                persistentStorySetWorldVariable(
                    node.setWorldVariableID,
                    node.setWorldVariableValue
                );
            }

            if ( !node.addWorldVariableID.empty() )
            {
                persistentStoryAddWorldVariable(
                    node.addWorldVariableID,
                    node.addWorldVariableAmount
                );
            }

            if ( !node.setNPCFlagID.empty() )
            {
                persistentStorySetNPCFlag(
                    monsterclicked,
                    sourceMap,
                    my->persistentID,
                    node.setNPCFlagID,
                    node.setNPCFlagValue
                );
            }

            if ( !node.setNPCVariableID.empty() )
            {
                persistentStorySetNPCVariable(
                    monsterclicked,
                    sourceMap,
                    my->persistentID,
                    node.setNPCVariableID,
                    node.setNPCVariableValue
                );
            }

            if ( node.rewardGold > 0
                && stats[monsterclicked] )
            {
                stats[monsterclicked]->GOLD +=
                    node.rewardGold;

                if ( players[monsterclicked]
                    && players[monsterclicked]->entity )
                {
                    playSoundEntity(
                        players[monsterclicked]->entity,
                        242 + local_rng.rand() % 4,
                        64
                    );
                }

                messagePlayer(
                    monsterclicked,
                    MESSAGE_INTERACTION
                        | MESSAGE_INVENTORY,
                    "You received %d gold.",
                    node.rewardGold
                );

                if ( multiplayer == SERVER
                    && monsterclicked > 0
                    && !client_disconnected[monsterclicked]
                    && !players[monsterclicked]->isLocalPlayer() )
                {
                    strcpy(
                        reinterpret_cast<char*>(
                            net_packet->data
                        ),
                        "GOLD"
                    );

                    SDLNet_Write32(
                        stats[monsterclicked]->GOLD,
                        &net_packet->data[4]
                    );

                    net_packet->address.host =
                        net_clients[monsterclicked - 1].host;

                    net_packet->address.port =
                        net_clients[monsterclicked - 1].port;

                    net_packet->len = 8;

                    sendPacketSafe(
                        net_sock,
                        -1,
                        net_packet,
                        monsterclicked - 1
                    );
                }
            }

            if ( (!node.rewardItem.empty() || !node.rewardItemStableID.empty())
                && node.rewardItemCount > 0 )
            {
                ItemType rewardItemType =
                    POTION_HEALING;

                if ( resolveCustomDialogueRewardItemType(
                        node.rewardItem,
                        node.rewardItemStableID,
                        rewardItemType
                    ) )
                {
                    Item* createdItem =
                        newItem(
                            rewardItemType,
                            EXCELLENT,
                            0,
                            node.rewardItemCount,
                            local_rng.rand(),
                            true,
                            nullptr
                        );

                    if ( createdItem )
                    {
                        Item* pickedUpItem =
                            itemPickup(
                                monsterclicked,
                                createdItem
                            );

                        if ( pickedUpItem )
                        {
                            messagePlayer(
                                monsterclicked,
                                MESSAGE_INTERACTION
                                    | MESSAGE_INVENTORY,
                                Language::get(504),
                                createdItem->description()
                            );

                            if ( players[monsterclicked]
                                && players[monsterclicked]->entity )
                            {
                                playSoundEntity(
                                    players[monsterclicked]->entity,
                                    35 + local_rng.rand() % 3,
                                    64
                                );
                            }

                            /*
                             * itemPickup() returns the destination stack
                             * for local players and the transmitted source
                             * item for remote players.
                             */
                            if ( players[monsterclicked]
                                && players[monsterclicked]->isLocalPlayer() )
                            {
                                free(createdItem);
                            }
                            else
                            {
                                free(pickedUpItem);
                            }
                        }
                        else
                        {
                            free(createdItem);

                            printlog(
                                "[Custom Dialogue] Failed to give reward item '%s' x%d to player %d.",
                                customDialogueItemReferenceLabel(
                                    node.rewardItem,
                                    node.rewardItemStableID).c_str(),
                                node.rewardItemCount,
                                monsterclicked
                            );
                        }
                    }
                }
            }

            persistentStorySetNPCFlag(
                monsterclicked,
                sourceMap,
                my->persistentID,
                actionFlag,
                true
            );

            printlog(
                "[Custom Dialogue] Applied action '%s' at node %d: quest='%s', gold=%d, item='%s' x%d, worldFlag='%s', setWorldVar='%s', addWorldVar='%s', npcFlag='%s', npcVar='%s'.",
                node.actionID.c_str(),
                node.id,
                definition->questID.c_str(),
                node.rewardGold,
                customDialogueItemReferenceLabel(
                    node.rewardItem,
                    node.rewardItemStableID).c_str(),
                node.rewardItemCount,
                node.setWorldFlagID.c_str(),
                node.setWorldVariableID.c_str(),
                node.addWorldVariableID.c_str(),
                node.setNPCFlagID.c_str(),
                node.setNPCVariableID.c_str()
            );
            }
        }
    }

    if ( multiplayer != CLIENT
        && my->persistentID > 0 )
    {
        persistentStoryAssignNPCDialogue(
            sourceMap,
            my->persistentID,
            definition->dialogueID
        );

        persistentStorySetNPCNodeSeen(
            monsterclicked,
            sourceMap,
            my->persistentID,
            "node_"
                + std::to_string(node.id),
            true
        );

        /*
         * Progress after displaying the selected node. A terminal node
         * points to itself and therefore repeats.
         */
        persistentStorySetNPCNode(
            monsterclicked,
            sourceMap,
            my->persistentID,
            node.nextNode
        );
    }

    if ( multiplayer == SERVER )
    {
        (void)serverSyncAutomatiaQuestStateForActor(
            monsterclicked,
            definition->questID,
            "custom dialogue node"
        );
    }

    return true;
}

bool handleCustomMonsterDialogueChoice(
	int player,
	Uint32 npcUID,
	int choiceIndex
)
{
	if ( player < 0
		|| player >= MAXPLAYERS )
	{
		return false;
	}

	/*
	 * Remote clients never apply dialogue consequences locally.
	 * They send only the selected index and NPC UID to the host.
	 * The host validates this against its pending choice state.
	 */
	if ( multiplayer == CLIENT )
	{
		if ( player != clientnum
			|| choiceIndex < 0
			|| choiceIndex > 255 )
		{
			return false;
		}

		strcpy(
			reinterpret_cast<char*>(
				net_packet->data
			),
			"CDSL"
		);

		net_packet->data[4] =
			static_cast<Uint8>(player);

		SDLNet_Write32(
			npcUID,
			&net_packet->data[5]
		);

		net_packet->data[9] =
			static_cast<Uint8>(choiceIndex);

		net_packet->address.host =
			net_server.host;

		net_packet->address.port =
			net_server.port;

		net_packet->len = 10;

		sendPacketSafe(
			net_sock,
			-1,
			net_packet,
			0
		);

		printlog(
			"[Custom Dialogue] Client sent choice index %d for NPC UID %u.",
			choiceIndex,
			npcUID
		);

		return true;
	}

	PendingCustomDialogueChoiceState& pending =
		pendingCustomDialogueChoices[player];

	if ( !pending.active
		|| pending.npcUID != npcUID
		|| choiceIndex < 0
		|| choiceIndex
			>= static_cast<int>(
				pending.choices.size()
			) )
	{
		return false;
	}

	Entity* npc =
		uidToEntity(npcUID);

	if ( !npc
		|| npc->persistentID
			!= pending.npcPersistentID )
	{
		pending =
			PendingCustomDialogueChoiceState{};

		return false;
	}

	const CustomDialogueDefinition* definition =
		getCustomDialogueDefinition(
			pending.dialogueID
		);

	if ( !definition )
	{
		pending =
			PendingCustomDialogueChoiceState{};

		return false;
	}

	const CustomDialogueChoice choice =
		pending.choices[choiceIndex];

	if ( choice.questAccept
		&& !definition->questID.empty()
		&& !definition->questRepeatable
		&& persistentStoryQuestIsCompleted(
			player,
			definition->questID
		) )
	{
		printlog(
			"[Custom Dialogue] Host rejected completed one-time quest '%s' for player %d.",
			definition->questID.c_str(),
			player
		);
		pending = PendingCustomDialogueChoiceState{};
		return false;
	}

	if ( !evaluateCustomDialogueChoiceCondition(
			choice,
			player,
			pending.sourceMap,
			pending.npcPersistentID
		) )
	{
		printlog(
			"[Custom Dialogue] Rejected choice '%s' because its condition is no longer satisfied.",
			choice.id.c_str()
		);

		pending =
			PendingCustomDialogueChoiceState{};

		return false;
	}

	if ( (!choice.rewardItem.empty() || !choice.rewardItemStableID.empty())
		&& choice.rewardItemCount > 0 )
	{
		ItemType rewardType = POTION_HEALING;
		if ( !resolveCustomDialogueRewardItemType(
				choice.rewardItem,
				choice.rewardItemStableID,
				rewardType) )
		{
			printlog(
				"[Custom Dialogue] Host rejected choice '%s' because reward item '%s' is unavailable.",
				choice.id.c_str(),
				customDialogueItemReferenceLabel(
					choice.rewardItem,
					choice.rewardItemStableID).c_str()
			);
			pending = PendingCustomDialogueChoiceState{};
			return false;
		}
	}

	if ( choice.removeGold > 0
		&& (
			!stats[player]
			|| stats[player]->GOLD
				< choice.removeGold
		) )
	{
		pending =
			PendingCustomDialogueChoiceState{};

		return false;
	}

	Item* removeItemPointer = nullptr;

	if ( (!choice.removeItem.empty() || !choice.removeItemStableID.empty())
		&& choice.removeItemCount > 0 )
	{
		ItemType itemType =
			TOOL_TORCH;

		if ( !resolveCustomDialogueItemType(
				choice.removeItem,
				choice.removeItemStableID,
				itemType
			) )
		{
			pending =
				PendingCustomDialogueChoiceState{};

			return false;
		}

		removeItemPointer =
			findCustomDialoguePlayerItem(
				player,
				itemType,
				choice.removeItemCount
			);

		if ( !removeItemPointer )
		{
			pending =
				PendingCustomDialogueChoiceState{};

			return false;
		}
	}

	pending =
		PendingCustomDialogueChoiceState{};

	if ( choice.once )
	{
		persistentStorySetNPCChoiceUsed(
			player,
			map.filename[0]
				? map.filename
				: map.name,
			npc->persistentID,
			choice.id,
			true
		);
	}

	if ( !definition->questID.empty() )
	{
		if ( choice.resetQuest )
		{
			if ( !definition->questRepeatable )
			{
				printlog(
					"[Custom Dialogue] Rejected quest_reset for quest '%s'.",
					definition->questID.c_str()
				);
				return false;
			}

			persistentStoryResetPlayerQuest(
				player,
				definition->questID
			);
		}

		if ( !choice.completeObjectiveID.empty() )
		{
			persistentStorySetQuestObjectiveCompleted(
				player,
				definition->questID,
				choice.completeObjectiveID,
				true
			);
		}

		if ( !choice.clearObjectiveID.empty() )
		{
			persistentStorySetQuestObjectiveCompleted(
				player,
				definition->questID,
				choice.clearObjectiveID,
				false
			);
		}

		if ( choice.questStart )
		{
			persistentStorySetQuestStarted(
				player,
				definition->questID,
				true
			);
		}

		if ( choice.questAccept )
		{
			persistentStorySetQuestAccepted(
				player,
				definition->questID,
				true
			);

			/*
			 * Reconcile stored Defeat ID credit after acceptance. A fully
			 * completed pre-quest objective can otherwise be left at zero when
			 * the quest state is first created by the acceptance action.
			 */
			for ( const CustomDialogueQuestObjective& objective :
				definition->questObjectives )
			{
				if ( objective.defeatID <= 0 )
				{
					continue;
				}

				const auto pendingDefeat =
					customDialoguePendingDefeatCounts[player].find(
						objective.defeatID
					);

				const Sint32 pendingCount =
					pendingDefeat
						== customDialoguePendingDefeatCounts[player].end()
						? 0
						: pendingDefeat->second;

				const std::string progressVariable =
					objective.progressVariable.empty()
						? "defeat_" + objective.id
						: objective.progressVariable;

				const Sint32 authoredCount =
					customDialogueCountAuthoredDefeatTargets(
						objective.defeatID
					);

				const Sint32 savedTarget =
					persistentStoryGetQuestVariable(
						player,
						definition->questID,
						progressVariable + "_target",
						0
					);

				const Sint32 target =
					std::max<Sint32>(
						std::max<Sint32>(1, objective.target),
						std::max<Sint32>(authoredCount, savedTarget)
					);

				persistentStorySetQuestVariable(
					player,
					definition->questID,
					progressVariable + "_target",
					target
				);

				const Sint32 previous =
					persistentStoryGetQuestVariable(
						player,
						definition->questID,
						progressVariable,
						0
					);

				const Sint32 current =
					std::min<Sint32>(
						target,
						std::max<Sint32>(previous, pendingCount)
					);

				persistentStorySetQuestVariable(
					player,
					definition->questID,
					progressVariable,
					current
				);

				persistentStorySetQuestObjectiveCompleted(
					player,
					definition->questID,
					objective.id,
					current >= target
				);
			}
		}

		if ( choice.questStage >= 0 )
		{
			persistentStorySetQuestStage(
				player,
				definition->questID,
				choice.questStage
			);
		}

		if ( choice.questComplete )
		{
			persistentStorySetQuestCompleted(
				player,
				definition->questID,
				true
			);
		}

		if ( choice.questFail )
		{
			persistentStorySetQuestFailed(
				player,
				definition->questID,
				true
			);
		}
	}

	if ( choice.hasPowerTileAction )
	{
		const int affected = applyCustomDialoguePowerTileAction(
			choice.powerTileX,
			choice.powerTileY,
			choice.powerTileEnabled
		);

		printlog(
			"[Custom Dialogue] %s tile %d,%d from choice '%s'; affected %d entity/entities.",
			choice.powerTileEnabled ? "Powered" : "Unpowered",
			choice.powerTileX,
			choice.powerTileY,
			choice.id.c_str(),
			affected
		);
	}

	const std::string sourceMap =
		map.filename[0]
			? map.filename
			: map.name;

	if ( choice.recruitNPC )
	{
		Stat* npcStats = npc ? npc->getStats() : nullptr;
		if ( !players[player]
			|| !players[player]->entity
			|| !npc
			|| npc->behavior != &actMonster
			|| !npcStats )
		{
			return false;
		}

		if ( npc->monsterAllyIndex < 0 )
		{
			if ( !forceFollower(
					*players[player]->entity,
					*npc
				) )
			{
				printlog(
					"[Custom Dialogue] Failed to recruit NPC persistent ID %d for player %d.",
					npc->persistentID,
					player
				);
				return false;
			}
		}

		persistentStorySetNPCFlag(
			player,
			sourceMap,
			npc->persistentID,
			"recruited",
			true
		);

		/*
		 * Keep the authored dialogue resource on the Stat. The generic follower
		 * guard in handleCustomMonsterDialogue() prevents it from reclaiming GUI
		 * focus while recruited, while retaining the authored configuration for
		 * copy/save/restore and dialogue-plus-recruitable NPCs.
		 */

		messagePlayer(
			player,
			MESSAGE_INTERACTION,
			"%s has joined you.",
			npcStats->name[0]
				? npcStats->name
				: "The NPC"
		);

		/*
		 * Recruitment ends the conversation completely. In particular, clear the
		 * TALK state and target that otherwise keep running the conversation's
		 * abandonment/GUI-close path after the NPC has become a follower. Do not
		 * call closeAllGUIs() here: the dialogue tooltip already deactivates when
		 * the choice is submitted, and forcing another global GUI close can fight
		 * with the next inventory-open input.
		 */
		/*
		 * forceFollower() has already established the follower's correct ally
		 * target and AI state. Do not overwrite those values with the old TALK
		 * cleanup, because doing so can trigger the generic shop/dialogue GUI
		 * shutdown path and immediately close a newly opened inventory.
		 */
		npc->vel_x = 0;
		npc->vel_y = 0;

		if ( multiplayer == SERVER )
		{
			serverUpdateEntitySkill(npc, 0);
			serverUpdateEntitySkill(npc, 1);
		}

		pendingCustomDialogueChoices[player] =
			PendingCustomDialogueChoiceState{};

		if ( players[player] )
		{
			players[player]->worldUI.worldTooltipDialogue
				.playerDialogue.deactivate();
		}

		/*
		 * Consume the interaction that performed the recruitment. Otherwise the
		 * same selected NPC can remain active for another tick and immediately
		 * run follower interaction/UI code, which closes a newly opened inventory.
		 */
		selectedEntity[player] = nullptr;
		client_selected[player] = nullptr;
		inrange[player] = false;
	}

	if ( choice.removeGold > 0
		&& stats[player] )
	{
		stats[player]->GOLD -=
			choice.removeGold;

		/*
		 * Dialogue payments are real transfers. Keep the paid gold on the
		 * receiving NPC instead of deleting it from the world economy.
		 */
		if ( npc )
		{
			if ( Stat* npcStats = npc->getStats() )
			{
				npcStats->GOLD += choice.removeGold;
			}
		}

		messagePlayer(
			player,
			MESSAGE_INTERACTION
				| MESSAGE_INVENTORY,
			"You paid %d gold.",
			choice.removeGold
		);

		if ( multiplayer == SERVER
			&& player > 0
			&& !client_disconnected[player]
			&& !players[player]->isLocalPlayer() )
		{
			strcpy(
				reinterpret_cast<char*>(
					net_packet->data
				),
				"GOLD"
			);

			SDLNet_Write32(
				stats[player]->GOLD,
				&net_packet->data[4]
			);

			net_packet->address.host =
				net_clients[player - 1].host;

			net_packet->address.port =
				net_clients[player - 1].port;

			net_packet->len = 8;

			sendPacketSafe(
				net_sock,
				-1,
				net_packet,
				player - 1
			);
		}
	}

	if ( removeItemPointer
		&& choice.removeItemCount > 0 )
	{
		/*
		 * Copy the exact paid item data into the NPC inventory before the
		 * player's stack is consumed. This preserves status, beatitude,
		 * appearance, identification state, and the authored quantity.
		 */
		if ( npc )
		{
			if ( Stat* npcStats = npc->getStats() )
			{
				newItem(
					removeItemPointer->type,
					removeItemPointer->status,
					removeItemPointer->beatitude,
					choice.removeItemCount,
					removeItemPointer->appearance,
					removeItemPointer->identified,
					&npcStats->inventory
				);
			}
		}

		consumeCustomDialoguePlayerItem(
			player,
			removeItemPointer,
			choice.removeItemCount
		);
	}

	if ( choice.statusEffectID >= 0
		&& choice.statusEffectID < NUMEFFECTS
		&& players[player]
		&& players[player]->entity )
	{
		const int duration =
			choice.statusEffectEnabled
				? choice.statusEffectDurationSeconds
					* TICKS_PER_SECOND
				: 0;

		players[player]->entity->setEffect(
			choice.statusEffectID,
			choice.statusEffectEnabled
				? static_cast<Uint8>(
					choice.statusEffectStrength
				)
				: static_cast<Uint8>(0),
			duration,
			true
		);

		messagePlayer(
			player,
			MESSAGE_STATUS,
			choice.statusEffectEnabled
				? "Status effect %d applied for %d seconds."
				: "Status effect %d cleared.",
			choice.statusEffectID,
			choice.statusEffectDurationSeconds
		);
	}

	if ( choice.rewardGold > 0
		&& stats[player] )
	{
		stats[player]->GOLD +=
			choice.rewardGold;

		messagePlayer(
			player,
			MESSAGE_INTERACTION
				| MESSAGE_INVENTORY,
			"You received %d gold.",
			choice.rewardGold
		);

		if ( multiplayer == SERVER
			&& player > 0
			&& !client_disconnected[player]
			&& !players[player]->isLocalPlayer() )
		{
			strcpy(
				reinterpret_cast<char*>(
					net_packet->data
				),
				"GOLD"
			);

			SDLNet_Write32(
				stats[player]->GOLD,
				&net_packet->data[4]
			);

			net_packet->address.host =
				net_clients[player - 1].host;

			net_packet->address.port =
				net_clients[player - 1].port;

			net_packet->len = 8;

			sendPacketSafe(
				net_sock,
				-1,
				net_packet,
				player - 1
			);
		}
	}

	if ( (!choice.rewardItem.empty() || !choice.rewardItemStableID.empty())
		&& choice.rewardItemCount > 0 )
	{
		ItemType rewardItemType =
			POTION_HEALING;

		if ( resolveCustomDialogueRewardItemType(
				choice.rewardItem,
				choice.rewardItemStableID,
				rewardItemType
			) )
		{
			Item* createdItem =
				newItem(
					rewardItemType,
					EXCELLENT,
					0,
					choice.rewardItemCount,
					local_rng.rand(),
					true,
					nullptr
				);

			if ( createdItem )
			{
				Item* pickedUpItem =
					itemPickup(
						player,
						createdItem
					);

				if ( pickedUpItem )
				{
					messagePlayer(
						player,
						MESSAGE_INTERACTION
							| MESSAGE_INVENTORY,
						Language::get(504),
						createdItem->description()
					);

					if ( players[player]
						&& players[player]
							->isLocalPlayer() )
					{
						free(createdItem);
					}
					else
					{
						free(pickedUpItem);
					}
				}
				else
				{
					free(createdItem);
				}
			}
		}
	}

	if ( !definition->questID.empty()
		&& !choice.setQuestVariableID.empty() )
	{
		persistentStorySetQuestVariable(
			player,
			definition->questID,
			choice.setQuestVariableID,
			choice.setQuestVariableValue
		);
	}

	if ( !definition->questID.empty()
		&& !choice.addQuestVariableID.empty() )
	{
		persistentStoryAddQuestVariable(
			player,
			definition->questID,
			choice.addQuestVariableID,
			choice.addQuestVariableAmount
		);
	}

	if ( !choice.setWorldVariableID.empty() )
	{
		persistentStorySetWorldVariable(
			choice.setWorldVariableID,
			choice.setWorldVariableValue
		);
	}

	if ( !choice.addWorldVariableID.empty() )
	{
		persistentStoryAddWorldVariable(
			choice.addWorldVariableID,
			choice.addWorldVariableAmount
		);
	}

	if ( !choice.setNPCVariableID.empty() )
	{
		persistentStorySetNPCVariable(
			player,
			sourceMap,
			npc->persistentID,
			choice.setNPCVariableID,
			choice.setNPCVariableValue
		);
	}

	if ( !choice.addNPCVariableID.empty() )
	{
		const Sint32 currentValue =
			persistentStoryGetNPCVariable(
				player,
				sourceMap,
				npc->persistentID,
				choice.addNPCVariableID,
				0
			);

		persistentStorySetNPCVariable(
			player,
			sourceMap,
			npc->persistentID,
			choice.addNPCVariableID,
			currentValue
				+ choice.addNPCVariableAmount
		);
	}

	if ( !choice.setWorldFlagID.empty() )
	{
		persistentStorySetWorldFlag(
			choice.setWorldFlagID,
			choice.setWorldFlagValue
		);
	}

	if ( !choice.setNPCFlagID.empty() )
	{
		persistentStorySetNPCFlag(
			player,
			sourceMap,
			npc->persistentID,
			choice.setNPCFlagID,
			choice.setNPCFlagValue
		);
	}

	persistentStorySetNPCChoiceUsed(
		player,
		sourceMap,
		npc->persistentID,
		choice.id,
		true
	);

	persistentStorySetNPCNode(
		player,
		sourceMap,
		npc->persistentID,
		choice.nextNode
	);

	// The host owns quest and per-NPC progress. Mirror the complete
	// player-scoped registry to a remote client after every accepted choice
	// so its quest journal and local dialogue state match the server.
	if ( multiplayer == SERVER )
	{
		(void)serverSyncAutomatiaQuestStateForActor(
			player,
			definition->questID,
			"custom dialogue choice"
		);
	}

	printlog(
		"[Custom Dialogue] Player %d selected choice '%s' on NPC persistent ID %d; next=%d, rewardGold=%d, removeGold=%d, rewardItem='%s' x%d, removeItem='%s' x%d.",
		player,
		choice.id.c_str(),
		npc->persistentID,
		choice.nextNode,
		choice.rewardGold,
		choice.removeGold,
		customDialogueItemReferenceLabel(
			choice.rewardItem,
			choice.rewardItemStableID).c_str(),
		choice.rewardItemCount,
		customDialogueItemReferenceLabel(
			choice.removeItem,
			choice.removeItemStableID).c_str(),
		choice.removeItemCount
	);

	Stat* npcStats =
		npc->getStats();

	if ( npcStats )
	{
		return handleCustomMonsterDialogue(
			player,
			npc,
			npcStats
		);
	}

	return true;
}

bool handleMonsterChatter(int monsterclicked, bool ringconflict, char namesays[64], Entity* my, Stat* myStats)
{
	if ( !my )
	{
		return false;
	}
	if ( ringconflict || myStats->MISC_FLAGS[STAT_FLAG_NPC] == 0 )
	{
		//Instant fail if ring of conflict is in effect/not NPC
		return false;
	}

	int NPCtype = myStats->MISC_FLAGS[STAT_FLAG_NPC] & 0xFF; // get NPC type, lowest 8 bits.
	int NPClastLines[MAXPLAYERS];
	for ( int i = 0; i < MAXPLAYERS; ++i )
	{
		NPClastLines[i] = 0xF & ((myStats->MISC_FLAGS[STAT_FLAG_NPC] & 0xFFFF00) >> (8 + i * 4)); // get last line said, next 16 bits.	
	}
	int& NPClastLine = NPClastLines[monsterclicked];

	int numLines = 0;
	int startLine = 2700 + (NPCtype - 1) * MONSTER_NPC_DIALOGUE_LINES; // lang line to start from.
	int currentLine = startLine + 1;

	bool isSequential = false;

	if ( !strcmp(Language::get(startLine), "type:seq") )
	{
		isSequential = true;
	}

	for ( int i = 1; i < MONSTER_NPC_DIALOGUE_LINES; ++i )
	{
		// find the next 9 lines if available.
		if ( !strcmp(Language::get(currentLine), "") )
		{
			break;
		}
		++currentLine;
		++numLines;
	}

	// choose a dialogue line.
	if ( numLines > 0 )
	{
		if ( isSequential )
		{
			// say the next line in series.
			if ( NPClastLine != 0 )
			{
				++NPClastLine;
				if ( (NPClastLine) > numLines )
				{
					// reset to beginning
					NPClastLine = 1;
				}
			}
			else
			{
				// first line being said, choose the first.
				NPClastLine = 1;
			}
		}
		else if ( !isSequential )
		{
			// choose randomly
			NPClastLine = 1 + local_rng.rand() % numLines;
		}
		//messagePlayer(monsterclicked, MESSAGE_WORLD | MESSAGE_INTERACTION, Language::get(startLine + NPClastLine), namesays, stats[monsterclicked]->name);
		players[monsterclicked]->worldUI.worldTooltipDialogue.createDialogueTooltip(my->getUID(),
			Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_NPC,
			Language::get(startLine + NPClastLine), namesays, stats[monsterclicked]->name);
		myStats->MISC_FLAGS[STAT_FLAG_NPC] = NPCtype;
		Uint32 data = 0;
		for ( int i = 0; i < MAXPLAYERS; ++i )
		{
			data |= ((0xF & NPClastLines[i]) << i * 4);
		}
		data = data << 8;
		myStats->MISC_FLAGS[STAT_FLAG_NPC] |= data;
	}
	return true;
}

int numMonsterTypeAliveOnMap(Monster creature, Entity*& lastMonster, int stopAfter)
{
	node_t* node = nullptr;
	Entity* entity = nullptr;
	int monsterCount = 0;
	for ( node = map.creatures->first; node != nullptr; node = node->next )
	{
		entity = (Entity*)node->element;
		if ( entity )
		{
			if ( entity->getRace() == creature )
			{
				lastMonster = entity;
				++monsterCount;
				if ( stopAfter > 0 && monsterCount >= stopAfter )
				{
					return monsterCount;
				}
			}
		}
	}
	return monsterCount;
}

void Entity::monsterMoveBackwardsAndPath(bool trySidesFirst)
{
	while ( yaw < 0 )
	{
		yaw += 2 * PI;
	}
	while ( yaw >= 2 * PI )
	{
		yaw -= 2 * PI;
	}
	int x1 = ((int)floor(x)) >> 4;
	int y1 = ((int)floor(y)) >> 4;
	int u, v;
	static thread_local std::vector<std::pair<int, int>> areaToTry;
	areaToTry.clear();
	if ( areaToTry.capacity() < 7 )
	{
		areaToTry.reserve(7);
	}
	if ( yaw <= PI / 4 || yaw > 7 * PI / 4 )
	{
		areaToTry.push_back(std::pair<int, int>(x1 - 1, y1));
		areaToTry.push_back(std::pair<int, int>(x1 - 1, y1 + 1));
		areaToTry.push_back(std::pair<int, int>(x1 - 1, y1 - 1));
		areaToTry.push_back(std::pair<int, int>(x1 - 2, y1));
		areaToTry.push_back(std::pair<int, int>(x1 - 2, y1 + 1));
		areaToTry.push_back(std::pair<int, int>(x1 - 2, y1 - 1));
		areaToTry.push_back(std::pair<int, int>(x1 - 3, y1));
	}
	else if ( yaw > PI / 4 && yaw <= 3 * PI / 4 )
	{
		areaToTry.push_back(std::pair<int, int>(x1, y1 - 1));
		areaToTry.push_back(std::pair<int, int>(x1 + 1, y1 - 1));
		areaToTry.push_back(std::pair<int, int>(x1 - 1, y1 - 1));
		areaToTry.push_back(std::pair<int, int>(x1, y1 - 2));
		areaToTry.push_back(std::pair<int, int>(x1 - 1, y1 - 2));
		areaToTry.push_back(std::pair<int, int>(x1 + 1, y1 - 2));
		areaToTry.push_back(std::pair<int, int>(x1, y1 - 3));
	}
	else if ( yaw > 3 * PI / 4 && yaw <= 5 * PI / 4 )
	{
		areaToTry.push_back(std::pair<int, int>(x1 + 1, y1));
		areaToTry.push_back(std::pair<int, int>(x1 + 1, y1 + 1));
		areaToTry.push_back(std::pair<int, int>(x1 + 2, y1 - 1));
		areaToTry.push_back(std::pair<int, int>(x1 + 2, y1 + 1));
		areaToTry.push_back(std::pair<int, int>(x1 + 2, y1 - 1));
		areaToTry.push_back(std::pair<int, int>(x1 + 3, y1));
	}
	else if ( yaw > 5 * PI / 4 && yaw <= 7 * PI / 4 )
	{
		areaToTry.push_back(std::pair<int, int>(x1, y1 + 1));
		areaToTry.push_back(std::pair<int, int>(x1 + 1, y1 + 1));
		areaToTry.push_back(std::pair<int, int>(x1 - 1, y1 + 1));
		areaToTry.push_back(std::pair<int, int>(x1, y1 + 2));
		areaToTry.push_back(std::pair<int, int>(x1 - 1, y1 + 2));
		areaToTry.push_back(std::pair<int, int>(x1 + 1, y1 + 2));
		areaToTry.push_back(std::pair<int, int>(x1, y1 + 3));
	}
	bool foundplace = false;

	if ( trySidesFirst )
	{
		static thread_local std::vector<std::pair<int, int>> sidesToTry;
		sidesToTry.clear();
		if ( sidesToTry.capacity() < 4 )
		{
			sidesToTry.reserve(4);
		}
		sidesToTry.push_back(areaToTry[1]);
		areaToTry.erase(areaToTry.begin() + 1);
		sidesToTry.push_back(areaToTry[1]);
		areaToTry.erase(areaToTry.begin() + 1);
		sidesToTry.push_back(areaToTry[2]);
		areaToTry.erase(areaToTry.begin() + 2);
		sidesToTry.push_back(areaToTry[2]);
		areaToTry.erase(areaToTry.begin() + 2);
		while ( sidesToTry.size() > 0 && !foundplace )
		{
			size_t index = 0;
			if ( sidesToTry.size() % 2 == 0 )
			{
				index = local_rng.rand() % 2;
			}
			else
			{
				index = 0;
			}

			std::pair<int, int> tmpPair = sidesToTry[index];
			u = tmpPair.first;
			v = tmpPair.second;
			if ( !checkObstacle((u << 4) + 8, (v << 4) + 8, this, nullptr) )
			{
				x1 = u;
				y1 = v;
				foundplace = true;
				break;
			}
			sidesToTry.erase(sidesToTry.begin() + index);
		}
	}
	while ( areaToTry.size() > 0 && !foundplace )
	{
		size_t index = local_rng.rand() % areaToTry.size();
		std::pair<int, int> tmpPair = areaToTry[index];
		u = tmpPair.first;
		v = tmpPair.second;
		if ( !checkObstacle((u << 4) + 8, (v << 4) + 8, this, nullptr) )
		{
			x1 = u;
			y1 = v;
			foundplace = true;
			break;
		}
		areaToTry.erase(areaToTry.begin() + index);
	}
	path = generatePath((int)floor(x / 16), (int)floor(y / 16), x1, y1, this, this,
		GeneratePathTypes::GENERATE_PATH_MONSTER_MOVE_BACKWARDS);
	if ( children.first != NULL )
	{
		list_RemoveNode(children.first);
	}
	node_t* node = list_AddNodeFirst(&this->children);
	node->element = path;
	node->deconstructor = &listDeconstructor;
	monsterState = MONSTER_STATE_HUNT; // hunt state
}

bool Entity::monsterHasLeader()
{
	Stat* myStats = this->getStats();
	if ( myStats )
	{
		if ( myStats->leader_uid != 0 )
		{
			return true;
		}
	}
	return false;
}

void Entity::monsterAllySendCommand(int command, int destX, int destY, Uint32 uid)
{
	if ( multiplayer == CLIENT )
	{
		return;
	}
	Stat* myStats = getStats();
	if ( !myStats )
	{
		return;
	}

	if ( command == -1 || command == ALLY_CMD_CANCEL )
	{
		return;
	}

	int playerLeader = monsterAllyIndex;
	bool compelSpell = false;
	const Uint8 commandEffect = myStats->getEffectActiveUnchecked(EFF_COMMAND);
	if ( commandEffect >= 1 && commandEffect < MAXPLAYERS + 1 )
	{
		playerLeader = commandEffect - 1;
		compelSpell = true;
	}

	if ( playerLeader <= -1 || monsterAllyIndex >= MAXPLAYERS )
	{
		return;
	}

	if ( !players[playerLeader] )
	{
		return;
	}
	if ( !players[playerLeader]->entity )
	{
		return;
	}
	if ( monsterTarget == players[playerLeader]->entity->getUID() )
	{
		// angry at owner.
		return;
	}

	if ( !isMobile(myStats) )
	{
		// doesn't respond.
		if ( monsterAllySpecial == ALLY_SPECIAL_CMD_REST && myStats->getEffectActiveUnchecked(EFF_ASLEEP)
			&& (command == ALLY_CMD_MOVETO_CONFIRM || command == ALLY_CMD_ATTACK_CONFIRM
				|| command == ALLY_CMD_MOVEASIDE) )
		{
			myStats->clearEffect(EFF_ASLEEP); // wake up
			myStats->EFFECTS_TIMERS[EFF_ASLEEP] = 0;
			myStats->clearEffect(EFF_HP_REGEN); // stop regen
			myStats->EFFECTS_TIMERS[EFF_HP_REGEN] = 0;
			monsterAllySpecial = ALLY_SPECIAL_CMD_NONE;
		}
		else
		{
			messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF, *myStats, Language::get(514), Language::get(515), MSG_COMBAT);
		}
		return;
	}

	bool isTinkeringFollower = FollowerMenu[playerLeader].isTinkeringFollower(myStats->type);
	int tinkeringLVL = 0;
	int skillLVL = 0;
	if ( stats[playerLeader] )
	{
		tinkeringLVL = stats[playerLeader]->getModifiedProficiency(PRO_LOCKPICKING) + statGetPER(stats[playerLeader], players[playerLeader]->entity);
		skillLVL = stats[playerLeader]->getModifiedProficiency(PRO_LEADERSHIP) + statGetCHR(stats[playerLeader], players[playerLeader]->entity);
		if ( isTinkeringFollower )
		{
			skillLVL = tinkeringLVL;
		}
		if ( compelSpell )
		{
			skillLVL = std::max(skillLVL, stats[playerLeader]->getModifiedProficiency(PRO_MYSTICISM) + statGetCHR(stats[playerLeader], players[playerLeader]->entity));
		}
	}

	if ( myStats->type != GYROBOT )
	{
		if ( FollowerMenu[playerLeader].monsterGyroBotOnlyCommand(command) )
		{
			return;
		}
	}
	else if ( myStats->type == GYROBOT )
	{
		if ( FollowerMenu[playerLeader].monsterGyroBotDisallowedCommands(command) )
		{
			return;
		}
	}

	// do a final check if player can use this command.
	/*if ( FollowerMenu.optionDisabledForCreature(skillLVL, myStats->type, command) != 0 )
	{
		messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
			*myStats, Language::get(3638), Language::get(3639), MSG_COMBAT);
		return;
	}*/

	switch ( command )
	{
		case ALLY_CMD_RETURN_SOUL:
			if ( monsterAllySummonRank != 0 && myStats->type == SKELETON )
			{
				float manaToRefund = myStats->MAXMP * (myStats->HP / static_cast<float>(myStats->MAXHP));
				setMP(static_cast<int>(manaToRefund));
				setHP(0);
				if ( stats[playerLeader] && stats[playerLeader]->MP == 0 )
				{
					steamAchievementClient(playerLeader, "BARONY_ACH_EXTERNAL_BATTERY");
				}
			}
			else if ( monsterAllySummonRank != 0 && myStats->type == EARTH_ELEMENTAL )
			{
				setHP(0);
				setObituary(Language::get(6803));
			}
			else if ( myStats->type == MONSTER_ADORCISED_WEAPON && myStats->hasAttribute("adorcised_weapon") )
			{
				setHP(0);
				setObituary(Language::get(6619));
			}
			else if ( myStats->type == FLAME_ELEMENTAL )
			{
				setHP(0);
				setObituary(Language::get(6673));
			}
			break;
		case ALLY_CMD_ATTACK_CONFIRM:
			if ( uid != 0 && uid != getUID() )
			{
				Entity* target = uidToEntity(uid);
				if ( target )
				{
					if ( target->behavior == &actMonster || target->behavior == &actPlayer )
					{
						Uint32 oldTarget = this->monsterTarget;
						if ( stats[playerLeader] ) // check owner's proficiency.
						{
							if ( skillLVL >= SKILL_LEVEL_MASTER || myStats->type != HUMAN )
							{
								// attack anything except if FF is off + friend.
								if ( !(svFlags & SV_FLAG_FRIENDLYFIRE) )
								{
									if ( !(checkFriend(target) && players[playerLeader]->entity->friendlyFireProtection(target)) )
									{
										monsterAcquireAttackTarget(*target, MONSTER_STATE_ATTACK);
										handleNPCInteractDialogue(*myStats, ALLY_EVENT_ATTACK);
									}
									else
									{
										// messagePlayer(0, "Friendly fire is on!");
										handleNPCInteractDialogue(*myStats, ALLY_EVENT_ATTACK_FRIENDLY_FIRE);
									}
								}
								else
								{
									monsterAcquireAttackTarget(*target, MONSTER_STATE_ATTACK);
									handleNPCInteractDialogue(*myStats, ALLY_EVENT_ATTACK);
								}
							}
							else if ( skillLVL >= AllyNPCSkillRequirements[ALLY_CMD_ATTACK_CONFIRM] )
							{
								if ( !checkFriend(target) )
								{
									monsterAcquireAttackTarget(*target, MONSTER_STATE_ATTACK);
									handleNPCInteractDialogue(*myStats, ALLY_EVENT_ATTACK);
								}
								else
								{
									handleNPCInteractDialogue(*myStats, ALLY_EVENT_ATTACK_FRIENDLY_FIRE);
								}
							}
						}
						monsterAllyInteractTarget = 0;
						//if ( oldTarget != this->monsterTarget )
						{
							players[playerLeader]->mechanics.targetsCompelled[getUID()][target->getUID()] = ::ticks;
						}
					}
					else
					{
						monsterAcquireAttackTarget(*target, MONSTER_STATE_PATH);
						monsterAllyState = ALLY_STATE_MOVETO;
					}
				}
			}
			break;
		case ALLY_CMD_MOVEASIDE:
			monsterMoveAside(this, players[playerLeader]->entity);
			handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVEASIDE);
			break;
		case ALLY_CMD_DEFEND:
			monsterAllyState = ALLY_STATE_DEFEND;
			if ( myStats->type == SENTRYBOT || myStats->type == SPELLBOT )
			{
				monsterSentrybotLookDir = monsterLookDir;
				handleNPCInteractDialogue(*myStats, ALLY_EVENT_WAIT);
			}
			else
			{
				createPathBoundariesNPC(5);
				// stop in your tracks!
				handleNPCInteractDialogue(*myStats, ALLY_EVENT_WAIT);
				monsterState = MONSTER_STATE_WAIT; // wait state
				serverUpdateEntitySkill(this, 0);
			}
			break;
		case ALLY_CMD_MOVETO_SELECT:
			break;
		case ALLY_CMD_FOLLOW:
			monsterAllyState = ALLY_STATE_DEFAULT;
			if ( myStats->type == SENTRYBOT || myStats->type == SPELLBOT )
			{
				monsterSentrybotLookDir = 0.0;
				handleNPCInteractDialogue(*myStats, ALLY_EVENT_FOLLOW);
			}
			else
			{
				monsterAllyFormations.updateOnFollowCommand(getUID(), this);
				handleNPCInteractDialogue(*myStats, ALLY_EVENT_FOLLOW);
			}
			break;
		case ALLY_CMD_CLASS_TOGGLE:
			++monsterAllyClass;
			if ( monsterAllyClass > ALLY_CLASS_RANGED )
			{
				monsterAllyClass = ALLY_CLASS_MIXED;
			}
			myStats->allyClass = monsterAllyClass;
			serverUpdateEntitySkill(this, 46);
			break;
		case ALLY_CMD_PICKUP_TOGGLE:
			++monsterAllyPickupItems;
			if ( monsterAllyPickupItems > ALLY_PICKUP_ALL )
			{
				monsterAllyPickupItems = ALLY_PICKUP_NONPLAYER;
			}
			myStats->allyItemPickup = monsterAllyPickupItems;
			serverUpdateEntitySkill(this, 44);
			break;
		case ALLY_CMD_GYRO_LIGHT_TOGGLE:
			++monsterAllyClass;
			if ( monsterAllyClass >= ALLY_GYRO_LIGHT_END )
			{
				monsterAllyClass = ALLY_GYRO_LIGHT_NONE;
			}
			myStats->allyClass = monsterAllyClass;
			serverUpdateEntitySkill(this, 46);
			break;
		case ALLY_CMD_GYRO_DETECT_TOGGLE:
		{
			++monsterAllyPickupItems;
			bool failQuality = false;
			bool failSkillRequirement = false;
			if ( monsterAllyPickupItems >= ALLY_GYRO_DETECT_END )
			{
				monsterAllyPickupItems = ALLY_GYRO_DETECT_NONE;
			}
			else if ( monsterAllyPickupItems == ALLY_GYRO_DETECT_ITEMS_VALUABLE )
			{
				if ( myStats->LVL < 15 )
				{
					failQuality = true;
				}
				if ( skillLVL < SKILL_LEVEL_MASTER )
				{
					failSkillRequirement = true;
				}
			}
			else if ( monsterAllyPickupItems == ALLY_GYRO_DETECT_MONSTERS )
			{
				if ( myStats->LVL < 10 )
				{
					failQuality = true;
				}
				if ( skillLVL < SKILL_LEVEL_EXPERT )
				{
					failSkillRequirement = true;
				}
			}
			else if ( monsterAllyPickupItems == ALLY_GYRO_DETECT_TRAPS
				|| monsterAllyPickupItems == ALLY_GYRO_DETECT_EXITS )
			{
				if ( myStats->LVL < 5 )
				{
					failQuality = true;
				}
				if ( skillLVL < SKILL_LEVEL_SKILLED )
				{
					failSkillRequirement = true;
				}
			}
			else if ( monsterAllyPickupItems == ALLY_GYRO_DETECT_ITEMS_METAL
				|| monsterAllyPickupItems == ALLY_GYRO_DETECT_ITEMS_MAGIC )
			{
				if ( skillLVL < SKILL_LEVEL_BASIC )
				{
					failSkillRequirement = true;
				}
			}

			if ( failSkillRequirement || failQuality )
			{
				if ( skillLVL < SKILL_LEVEL_BASIC )
				{
					messagePlayerColor(playerLeader, MESSAGE_STATUS, 0xFFFFFFFF, Language::get(3680));
				}
				else
				{
					messagePlayerColor(playerLeader, MESSAGE_STATUS, 0xFFFFFFFF, Language::get(3679));
				}
				monsterAllyPickupItems = ALLY_GYRO_DETECT_NONE;
			}
			myStats->allyItemPickup = monsterAllyPickupItems;
			serverUpdateEntitySkill(this, 44);
			break;
		}
		case ALLY_CMD_DROP_EQUIP:
			if ( strcmp(myStats->name, "") 
				&& myStats->hasAttribute("special_npc")
				&& myStats->type == HUMAN )
			{
				// named humans refuse to drop equipment.
				handleNPCInteractDialogue(*myStats, ALLY_EVENT_DROP_HUMAN_REFUSE);
			}
			else if ( myStats->type == GYROBOT )
			{
				bool droppedSomething = false;
				node_t* nextnode = nullptr;
				for ( node_t* node = myStats->inventory.first; node; node = nextnode )
				{
					nextnode = node->next;
					Item* item = (Item*)node->element;
					if ( item )
					{
						if ( itemIsThrowableTinkerTool(item) && item->status > BROKEN )
						{
							int count = item->count;
							this->monsterEquipItem(*item, &myStats->weapon);
							this->attack(0, 0, nullptr);
							if ( count > 1 )
							{
								myStats->weapon = nullptr;
							}
							droppedSomething = true;
							break;
						}
						else
						{
							for ( int c = item->count; c > 0; --c )
							{
								Entity* dropped = dropItemMonster(item, this, myStats, item->count);
								if ( dropped )
								{
									dropped->inheritSpatialContextFrom(this);
									c = 0;
									droppedSomething = true;
								}
							}
						}
					}
				}

				if ( !droppedSomething )
				{
					messagePlayer(playerLeader, MESSAGE_HINT, Language::get(3868));
				}
			}
			else if ( stats[playerLeader] )
			{
				Entity* dropped = nullptr;
				bool confirmDropped = false;
				bool dropWeaponOnly = false;
				bool unableToDrop = false;
				Uint32 owner = players[playerLeader]->entity->getUID();
				if ( skillLVL >= SKILL_LEVEL_MASTER )
				{
					if ( myStats->helmet )
					{
						if ( myStats->helmet->canUnequip(myStats) )
						{
							dropped = dropItemMonster(myStats->helmet, this, myStats);
						}
						else
						{
							unableToDrop = true;
						}
					}
					if ( dropped )
					{
						dropped->inheritSpatialContextFrom(this);
						confirmDropped = true;
						dropped->itemOriginalOwner = owner;
					}
					if ( myStats->breastplate )
					{
						if ( myStats->breastplate->canUnequip(myStats) )
						{
							dropped = dropItemMonster(myStats->breastplate, this, myStats);
						}
						else
						{
							unableToDrop = true;
						}
					}
					if ( dropped )
					{
						dropped->inheritSpatialContextFrom(this);
						confirmDropped = true;
						dropped->itemOriginalOwner = owner;
					}
					if ( myStats->shoes )
					{
						if ( myStats->shoes->canUnequip(myStats) )
						{
							dropped = dropItemMonster(myStats->shoes, this, myStats);
						}
						else
						{
							unableToDrop = true;
						}
					}
					if ( dropped )
					{
						dropped->inheritSpatialContextFrom(this);
						confirmDropped = true;
						dropped->itemOriginalOwner = owner;
					}
					if ( myStats->shield )
					{
						if ( myStats->shield->canUnequip(myStats) )
						{
							dropped = dropItemMonster(myStats->shield, this, myStats, myStats->shield->count);
						}
						else
						{
							unableToDrop = true;
						}
					}
					if ( dropped )
					{
						dropped->inheritSpatialContextFrom(this);
						confirmDropped = true;
						dropped->itemOriginalOwner = owner;
					}
					if ( myStats->cloak )
					{
						if ( myStats->cloak->canUnequip(myStats) )
						{
							dropped = dropItemMonster(myStats->cloak, this, myStats);
						}
						else
						{
							unableToDrop = true;
						}
					}
					if ( dropped )
					{
						dropped->inheritSpatialContextFrom(this);
						confirmDropped = true;
						dropped->itemOriginalOwner = owner;
					}

					if ( skillLVL >= SKILL_LEVEL_LEGENDARY )
					{
						if ( myStats->ring )
						{
							if ( myStats->ring->canUnequip(myStats) )
							{
								dropped = dropItemMonster(myStats->ring, this, myStats);
							}
							else
							{
								unableToDrop = true;
							}
						}
						if ( dropped )
						{
							dropped->inheritSpatialContextFrom(this);
							confirmDropped = true;
							dropped->itemOriginalOwner = owner;
						}
						if ( myStats->amulet )
						{
							if ( myStats->amulet->canUnequip(myStats) )
							{
								dropped = dropItemMonster(myStats->amulet, this, myStats);
							}
							else
							{
								unableToDrop = true;
							}
						}
						if ( dropped )
						{
							dropped->inheritSpatialContextFrom(this);
							confirmDropped = true;
							dropped->itemOriginalOwner = owner;
						}
						if ( confirmDropped )
						{
							handleNPCInteractDialogue(*myStats, ALLY_EVENT_DROP_ALL);
						}
					}
					else
					{
						if ( confirmDropped )
						{
							handleNPCInteractDialogue(*myStats, ALLY_EVENT_DROP_EQUIP);
						}
					}
				}
				else
				{
					if ( myStats->weapon )
					{
						dropWeaponOnly = true;
					}
				}
				if ( myStats->weapon )
				{
					if ( myStats->weapon->canUnequip(myStats) )
					{
						dropped = dropItemMonster(myStats->weapon, this, myStats, myStats->weapon->count);
					}
					else
					{
						unableToDrop = true;
					}
				}
				if ( dropped )
				{
					dropped->inheritSpatialContextFrom(this);
					dropped->itemOriginalOwner = owner;
					if ( dropWeaponOnly )
					{
						handleNPCInteractDialogue(*myStats, ALLY_EVENT_DROP_WEAPON);
					}
				}
				if ( unableToDrop )
				{
					handleNPCInteractDialogue(*myStats, ALLY_EVENT_DROP_FAILED);
				}
			}
			break;
		case ALLY_CMD_MOVETO_CONFIRM:
		{
			if ( myStats->type == SENTRYBOT || myStats->type == SPELLBOT )
			{
				real_t floatx = destX * 16 + 8;
				real_t floaty = destY * 16 + 8;
				double tangent = atan2(floaty - y, floatx - x);
				monsterLookTime = 1;
				monsterMoveTime = local_rng.rand() % 10 + 1;
				monsterLookDir = tangent;
				monsterSentrybotLookDir = monsterLookDir;
				if ( monsterAllyState != ALLY_STATE_DEFEND )
				{
					handleNPCInteractDialogue(*myStats, ALLY_EVENT_WAIT);
				}
				monsterAllyState = ALLY_STATE_DEFEND;
			}
			else if ( monsterSetPathToLocation(destX, destY, 1,
				GeneratePathTypes::GENERATE_PATH_PLAYER_ALLY_MOVETO) )
			{
				monsterState = MONSTER_STATE_HUNT; // hunt state
				monsterAllyState = ALLY_STATE_MOVETO;
				serverUpdateEntitySkill(this, 0);
				handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVETO_BEGIN);
			}
			else
			{
				//messagePlayer(0, "no path to destination");
				handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVETO_FAIL);
			}
			break;
		}
		case ALLY_CMD_GYRO_RETURN:
		{
			if ( players[playerLeader]->entity )
			{
				destX = static_cast<int>(players[playerLeader]->entity->x) >> 4;
				destY = static_cast<int>(players[playerLeader]->entity->y) >> 4;

				bool noground = false;
				const int monsterX = static_cast<int>(x) >> 4;
				const int monsterY = static_cast<int>(y) >> 4;
				if ( monsterX >= 0 && monsterX < map.width )
				{
					if ( monsterY >= 0 && monsterY < map.height )
					{
						noground = !map.tileAt(monsterX, monsterY, FLOORLAYER, playableFloor);
					}
				}

				const Entity* playerEntity = players[playerLeader]->entity;
				const real_t playerDeltaX = x - playerEntity->x;
				const real_t playerDeltaY = y - playerEntity->y;
				if ( playerEntity
					&& playableFloor == playerEntity->playableFloor
					&& playerDeltaX * playerDeltaX + playerDeltaY * playerDeltaY < STRIKERANGE * STRIKERANGE
					&& !noground )
				{
					monsterSpecialState = GYRO_RETURN_LANDING;
					serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
					playSoundEntity(this, 449, 128);
				}
				else if ( gyrobotSetPathToReturnLocation(destX, destY, 0) )
				{
					monsterState = MONSTER_STATE_HUNT; // hunt state
					monsterAllyState = ALLY_STATE_MOVETO;
					serverUpdateEntitySkill(this, 0);
					handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVETO_BEGIN);
					monsterSpecialState = GYRO_RETURN_PATHING;
					serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
				}
				else if ( gyrobotSetPathToReturnLocation(destX, destY, 2) ) // expand search
				{
					monsterState = MONSTER_STATE_HUNT; // hunt state
					monsterAllyState = ALLY_STATE_MOVETO;
					serverUpdateEntitySkill(this, 0);
					handleNPCInteractDialogue(*myStats, ALLY_EVENT_MOVETO_BEGIN);
					monsterSpecialState = GYRO_RETURN_PATHING;
					serverUpdateEntitySkill(this, 33); // for clients to keep track of animation
				}
				else
				{
					//messagePlayer(0, "no path to destination");
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFF, *myStats, Language::get(4317), Language::get(4317), MSG_GENERIC);
				}
			}
			break;
		}
		case ALLY_CMD_SPECIAL:
		{
			if ( monsterAllySpecialCooldown == 0 )
			{
				if ( commandEffect )
				{
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF, *myStats, Language::get(514), Language::get(515), MSG_COMBAT);
				}
				else
				{
					int duration = TICKS_PER_SECOND * (60);
					if ( myStats->HP < myStats->MAXHP && setEffect(EFF_ASLEEP, true, duration, false) ) // 60 seconds of sleep.
					{
						setEffect(EFF_HP_REGEN, true, duration, false);
						monsterAllySpecial = ALLY_SPECIAL_CMD_REST;
						monsterAllySpecialCooldown = -1; // locked out until next floor.
						serverUpdateEntitySkill(this, 49);
						messagePlayerMonsterEvent(playerLeader, 0xFFFFFF, *myStats, Language::get(398), Language::get(397), MSG_COMBAT);
						if ( players[playerLeader] && players[playerLeader]->entity 
							&& myStats->HP < myStats->MAXHP && local_rng.rand() % 3 == 0 )
						{
							players[playerLeader]->entity->increaseSkill(PRO_LEADERSHIP);
						}
					}
					else
					{
						messagePlayerMonsterEvent(playerLeader, 0xFFFFFF, *myStats, Language::get(3880), Language::get(3880), MSG_GENERIC);
					}
				}
			}
			break;
		}
		case ALLY_CMD_DUMMYBOT_RETURN:
			if ( myStats->type == DUMMYBOT )
			{
				monsterSpecialState = DUMMYBOT_RETURN_FORM;
				serverUpdateEntitySkill(this, 33);
			}
			else if ( myStats->type == SENTRYBOT || myStats->type == SPELLBOT )
			{
				monsterSpecialState = DUMMYBOT_RETURN_FORM;
				serverUpdateEntitySkill(this, 33);
				playSoundEntity(this, 469 + local_rng.rand() % 3, 92);
			}
			break;
		default:
			break;
	}
	serverUpdateEntitySkill(this, 43);
	//messagePlayer(0, "received: %d", command);
}

bool Entity::monsterAllySetInteract()
{
	if ( multiplayer == CLIENT )
	{
		return false;
	}
	if ( monsterAllyInteractTarget == 0 )
	{
		return false;
	}
	Entity* target = uidToEntity(monsterAllyInteractTarget);
	if ( !target )
	{
		monsterAllyState = ALLY_STATE_DEFAULT;
		monsterAllyInteractTarget = 0;
		return false;
	}
	// check distance to interactable.
	double range = (y - target->y) * (y - target->y)
		+ (x - target->x) * (x - target->x);
	if ( range < 576 ) // 24 squared
	{
		if ( getMonsterTypeFromSprite() == GYROBOT 
			&& monsterSpecialState != GYRO_INTERACT_LANDING
			&& z < -0.1 )
		{
			// don't set interact yet.
			return true;
		}
		else
		{
			if ( monsterAllyIndex >= 0 )
			{
				FollowerMenu[monsterAllyIndex].entityToInteractWith = target; // set followerInteractedEntity to the mechanism/item/gold etc.
				FollowerMenu[monsterAllyIndex].entityToInteractWith->interactedByMonster = getUID(); // set the remote entity to this monster's uid to lookup later.
			}
		}
	}
	else
	{
		return false;
	}

	return true;
}

bool Entity::isInteractWithMonster()
{
	for ( int i = 0; i < MAXPLAYERS; ++i )
	{
		if ( !players[i]->isLocalPlayer() && client_disconnected[i] )
		{
			continue;
		}
		if ( FollowerMenu[i].entityToInteractWith == nullptr )
		{
			// entity is not set to interact with any monster.
		}
		else
		{
			if ( FollowerMenu[i].entityToInteractWith->interactedByMonster == 0 )
			{
				// recent monster is not set to interact.
			}
			else if ( FollowerMenu[i].entityToInteractWith == this )
			{
				return true; // a monster is set to interact with myself.
			}
		}
	}
	return false;
}

void Entity::clearMonsterInteract()
{
	for ( int i = 0; i < MAXPLAYERS; ++i )
	{
		if ( FollowerMenu[i].entityToInteractWith == this )
		{
			FollowerMenu[i].entityToInteractWith = nullptr;
		}
	}
	interactedByMonster = 0;
}

bool Entity::monsterSetPathToLocation(int destX, int destY, int adjacentTilesToCheck, int pathingType, bool tryRandomSpot, bool shortByShortest)
{
	int u, v;
	bool foundplace = false;
	int pathToX = destX;
	int pathToY = destY;
	const int currentTileX = static_cast<int>(x / 16);
	const int currentTileY = static_cast<int>(y / 16);
	Stat* pathStats = nullptr;

	if ( currentTileX == destX && currentTileY == destY )
	{
		if ( tryRandomSpot && (pathStats = getStats()) && pathStats->type == DUCK_SMALL )
		{
			// allow small movements
		}
		else
		{
			monsterAllyFormations.updateOnPathSucceed(getUID(), this);
			return true; // we're trying to move to the spot we're already at!
		}
	}
	else if ( !checkObstacle((destX << 4) + 8, (destY << 4) + 8, this, nullptr) )
	{
		if ( !tryRandomSpot )
		{
			foundplace = true; // we can path directly to the destination specified.
		}
	}

	static thread_local std::vector<std::pair<int, std::pair<int, int>>> possibleDestinations; // store distance and the x, y coordinates in each element.
	possibleDestinations.clear();
	const std::size_t adjacentSearchSide = adjacentTilesToCheck >= 0
		? static_cast<std::size_t>(adjacentTilesToCheck) * 2 + 1
		: 0;
	const std::size_t mapTileCount = static_cast<std::size_t>(map.width)
		* static_cast<std::size_t>(map.height);
	const std::size_t destinationCapacity = std::max<std::size_t>(
		16,
		std::min(adjacentSearchSide * adjacentSearchSide, mapTileCount));
	if ( possibleDestinations.capacity() < destinationCapacity )
	{
		possibleDestinations.reserve(destinationCapacity);
	}

	if ( !foundplace )
	{
		for ( u = destX - adjacentTilesToCheck; u <= destX + adjacentTilesToCheck; u++ )
		{
			for ( v = destY - adjacentTilesToCheck; v <= destY + adjacentTilesToCheck; v++ )
			{
				if ( currentTileX == u && currentTileY == v )
				{
					// we're trying to move to the spot we're already at!
				}
				else if ( !checkObstacle((u << 4) + 8, (v << 4) + 8, this, nullptr) )
				{
					int distance = (currentTileX - u) * (currentTileX - u)
						+ (currentTileY - v) * (currentTileY - v);
					possibleDestinations.push_back(std::make_pair(distance, std::make_pair(u, v)));
				}
			}
		}
	}

	if ( !possibleDestinations.empty() )
	{
		// sort by distance from monster, first result is shortest path.
		if ( shortByShortest )
		{
			const auto shortest = std::min_element(possibleDestinations.begin(), possibleDestinations.end());
			pathToX = shortest->second.first;
			pathToY = shortest->second.second;
		}
		else
		{
			int pick = local_rng.rand() % possibleDestinations.size();
			pathToX = possibleDestinations[pick].second.first;
			pathToY = possibleDestinations[pick].second.second;
			if ( !pathStats )
			{
				pathStats = getStats();
			}
			if ( pathStats && pathStats->type == DUCK_SMALL )
			{
				if ( pathToX == destX && pathToY == destY )
				{
					// re-roll
					if ( local_rng.rand() % 4 > 0 )
					{
						pick = local_rng.rand() % possibleDestinations.size();
						pathToX = possibleDestinations[pick].second.first;
						pathToY = possibleDestinations[pick].second.second;
					}
				}
			}
		}
		foundplace = true;
	}

	path = generatePath(static_cast<int>(floor(x / 16)), static_cast<int>(floor(y / 16)), pathToX, pathToY, 
		this, nullptr, (GeneratePathTypes)pathingType);
	if ( children.first != NULL )
	{
		list_RemoveNode(children.first);
	}
	node_t* node = list_AddNodeFirst(&children);
	node->element = path;
	node->deconstructor = &listDeconstructor;

	if ( path == nullptr || !foundplace )
	{
		return false;
	}
	return true;
}

bool Entity::gyrobotSetPathToReturnLocation(int destX, int destY, int adjacentTilesToCheck, bool tryRandomSpot)
{
	int u, v;
	bool foundplace = false;
	int pathToX = destX;
	int pathToY = destY;
	const int currentTileX = static_cast<int>(x / 16);
	const int currentTileY = static_cast<int>(y / 16);

	if ( currentTileX == destX && currentTileY == destY )
	{
		return true; // we're trying to move to the spot we're already at!
	}
	else if ( !checkObstacle((destX << 4) + 8, (destY << 4) + 8, this, nullptr) )
	{
		if ( !tryRandomSpot && map.tileAt(destX, destY, FLOORLAYER, playableFloor) )
		{
			foundplace = true; // we can path directly to the destination specified.
		}
	}

	static thread_local std::vector<std::pair<int, std::pair<int, int>>> possibleDestinations; // store distance and the x, y coordinates in each element.
	possibleDestinations.clear();
	const std::size_t adjacentSearchSide = adjacentTilesToCheck >= 0
		? static_cast<std::size_t>(adjacentTilesToCheck) * 2 + 1
		: 0;
	const std::size_t mapTileCount = static_cast<std::size_t>(map.width)
		* static_cast<std::size_t>(map.height);
	const std::size_t destinationCapacity = std::max<std::size_t>(
		16,
		std::min(adjacentSearchSide * adjacentSearchSide, mapTileCount));
	if ( possibleDestinations.capacity() < destinationCapacity )
	{
		possibleDestinations.reserve(destinationCapacity);
	}

	if ( !foundplace )
	{
		for ( u = destX - adjacentTilesToCheck; u <= destX + adjacentTilesToCheck; u++ )
		{
			for ( v = destY - adjacentTilesToCheck; v <= destY + adjacentTilesToCheck; v++ )
			{
				if ( currentTileX == u && currentTileY == v )
				{
					// we're trying to move to the spot we're already at!
				}
				else if ( !checkObstacle((u << 4) + 8, (v << 4) + 8, this, nullptr) )
				{
					if ( !map.tileAt(u, v, FLOORLAYER, playableFloor) )
					{
						continue; // bad spot to land
					}
					int distance = (destX - u) * (destX - u)
						+ (destY - v) * (destY - v);
					possibleDestinations.push_back(std::make_pair(distance, std::make_pair(u, v)));
				}
			}
		}
	}

	if ( !possibleDestinations.empty() )
	{
		// sort by distance from monster, first result is shortest path.
		const auto shortest = std::min_element(possibleDestinations.begin(), possibleDestinations.end());
		pathToX = shortest->second.first;
		pathToY = shortest->second.second;
		foundplace = true;
	}

	path = generatePath(static_cast<int>(floor(x / 16)), static_cast<int>(floor(y / 16)), pathToX, pathToY, 
		this, nullptr, GeneratePathTypes::GENERATE_PATH_PLAYER_GYRO_RETURN);
	if ( children.first != NULL )
	{
		list_RemoveNode(children.first);
	}
	node_t* node = list_AddNodeFirst(&children);
	node->element = path;
	node->deconstructor = &listDeconstructor;

	if ( path == nullptr || !foundplace )
	{
		return false;
	}
	return true;
}

void Entity::handleNPCInteractDialogue(Stat& myStats, AllyNPCChatter event)
{
	if ( multiplayer == CLIENT )
	{
		return;
	}
	if ( !isMobile(&myStats) )
	{
		return;
	}

	int playerLeader = monsterAllyIndex;
	bool compelSpell = false;
	const Uint8 commandEffect = myStats.getEffectActiveUnchecked(EFF_COMMAND);
	if ( commandEffect >= 1 && commandEffect < MAXPLAYERS + 1 )
	{
		playerLeader = commandEffect - 1;
		compelSpell = true;
	}

	if ( playerLeader < 0 || playerLeader >= MAXPLAYERS )
	{
		return;
	}
	if ( !stats[playerLeader] )
	{
		return;
	}

	std::string message;

	if ( myStats.type == HUMAN )
	{
		switch ( event )
		{
			case ALLY_EVENT_MOVEASIDE:
				message = Language::get(535);
				break;
			case ALLY_EVENT_MOVETO_BEGIN:
				if ( local_rng.rand() % 10 == 0 )
				{
					message = Language::get(3079 + local_rng.rand() % 2);
				}
				break;
			case ALLY_EVENT_MOVETO_FAIL:
				message = Language::get(3077 + local_rng.rand() % 2);
				break;
			case ALLY_EVENT_INTERACT_ITEM_CURSED:
				if ( FollowerMenu[playerLeader].entityToInteractWith && FollowerMenu[playerLeader].entityToInteractWith->behavior == &actItem )
				{
					Item* item = newItemFromEntity(FollowerMenu[playerLeader].entityToInteractWith);
					if ( item )
					{
						char fullmsg[256];
						switch ( itemCategory(item) )
						{
							case WEAPON:
							case MAGICSTAFF:
								snprintf(fullmsg, sizeof(fullmsg), Language::get(3071), Language::get(3107));
								break;
							case ARMOR:
							case TOOL:
								switch ( checkEquipType(item) )
								{
									case TYPE_OFFHAND:
										snprintf(fullmsg, sizeof(fullmsg), Language::get(3071), Language::get(3112));
										break;
									case TYPE_HELM:
									case TYPE_HAT:
									case TYPE_BREASTPIECE:
									case TYPE_BOOTS:
									case TYPE_SHIELD:
									case TYPE_GLOVES:
									case TYPE_CLOAK:
										snprintf(fullmsg, sizeof(fullmsg), Language::get(3071), Language::get(3107 + checkEquipType(item)));
										break;
									default:
										snprintf(fullmsg, sizeof(fullmsg), Language::get(3071), Language::get(3117));
										break;
								}
								break;
							case RING:
								snprintf(fullmsg, sizeof(fullmsg), Language::get(3071), Language::get(3107 + TYPE_RING));
								break;
							case AMULET:
								snprintf(fullmsg, sizeof(fullmsg), Language::get(3071), Language::get(3107 + TYPE_AMULET));
								break;
							default:
								break;
						}
						message = fullmsg;
					}
					if ( item )
					{
						free(item);
					}
				}
				break;
			case ALLY_EVENT_INTERACT_ITEM_NOUSE:
				message = Language::get(3074);
				break;
			case ALLY_EVENT_INTERACT_ITEM_FOOD_BAD:
				message = Language::get(3088);
				break;
			case ALLY_EVENT_INTERACT_ITEM_FOOD_GOOD:
				if ( myStats.HUNGER > 800 )
				{
					message = Language::get(3076);
				}
				else
				{
					message = Language::get(3075);
				}
				break;
			case ALLY_EVENT_INTERACT_ITEM_FOOD_ROTTEN:
				message = Language::get(3091);
				break;
			case ALLY_EVENT_INTERACT_ITEM_FOOD_FULL:
				message = Language::get(3089 + local_rng.rand() % 2);
				break;
			case ALLY_EVENT_INTERACT_OTHER:
				break;
			case ALLY_EVENT_ATTACK:
			case ALLY_EVENT_SPOT_ENEMY: {
				auto target = uidToEntity(monsterTarget);
				if (!target) {
					break;
				}
				auto targetstats = target->getStats();
				if (!targetstats) {
					break;
				}
				if ( local_rng.getU8() % 2 == 0 )
				{
					return; // random to not chat
				}
				char fullmsg[256] = "";
				if (local_rng.getU8() % 2) {
					snprintf(fullmsg, sizeof(fullmsg), Language::get(516 + local_rng.uniform(0, 1)),
						Language::get(4234 + local_rng.uniform(0, 16)), getMonsterLocalizedName(targetstats->type).c_str());
				} else {
					snprintf(fullmsg, sizeof(fullmsg), Language::get(518 + local_rng.uniform(0, 1)),
						Language::get(4217 + local_rng.uniform(0, 16)), getMonsterLocalizedName(targetstats->type).c_str());
				}
				message = fullmsg;
				break;
			}
			case ALLY_EVENT_ATTACK_FRIENDLY_FIRE:
				message = Language::get(3084 + local_rng.rand() % 2);
				break;
			case ALLY_EVENT_DROP_HUMAN_REFUSE:
				message = Language::get(3135);
				break;
			case ALLY_EVENT_DROP_WEAPON:
			case ALLY_EVENT_DROP_EQUIP:
			case ALLY_EVENT_DROP_ALL:
				if ( local_rng.rand() % 2 )
				{
					if ( local_rng.rand() % 2 && event == ALLY_EVENT_DROP_ALL )
					{
						message = Language::get(3083);
					}
					else
					{
						message = Language::get(3072 + local_rng.rand() % 2);
					}
				}
				else
				{
					message = Language::get(3081 + local_rng.rand() % 2);
				}
				break;
			case ALLY_EVENT_WAIT:
				message = Language::get(3069 + local_rng.rand() % 2);
				break;
			case ALLY_EVENT_FOLLOW:
				message = Language::get(526 + local_rng.rand() % 3);
				break;
			case ALLY_EVENT_MOVETO_REPATH:
				if ( local_rng.rand() % 20 == 0 )
				{
					message = Language::get(3086 + local_rng.rand() % 2);
				}
				break;
			default:
				break;
		}
		if (!message.empty())
		{
			if ( event == ALLY_EVENT_ATTACK || event == ALLY_EVENT_SPOT_ENEMY )
			{
				for ( int c = 0; c < MAXPLAYERS; ++c )
				{
					players[c]->worldUI.worldTooltipDialogue.createDialogueTooltip(getUID(),
						Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_ATTACK, message.c_str(), stats[playerLeader]->name);
				}
			}
			else
			{
				players[playerLeader]->worldUI.worldTooltipDialogue.createDialogueTooltip(getUID(),
					Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_FOLLOWER_CMD, message.c_str(), stats[playerLeader]->name);
			}
		}
	}
	else
	{
		char genericStr[128] = "";
		char namedStr[128] = "";

		switch ( event )
		{
			case ALLY_EVENT_MOVEASIDE:
				if ( local_rng.getU8() % 8 == 0 ) 
				{
					players[playerLeader]->worldUI.worldTooltipDialogue.createDialogueTooltip(getUID(),
						Player::WorldUI_t::WorldTooltipDialogue_t::DIALOGUE_FOLLOWER_CMD, Language::get(getMonsterInteractGreeting(myStats)), stats[monsterAllyIndex]->name);
					//messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
					//	myStats, Language::get(3129), Language::get(3130), MSG_COMBAT);
				}
				break;
			case ALLY_EVENT_MOVETO_BEGIN:
				/*if ( local_rng.rand() % 10 == 0 )
				{
					message = Language::get(3079 + local_rng.rand() % 2);
				}*/
				break;
			case ALLY_EVENT_MOVETO_FAIL:
				if ( local_rng.rand() % 2 == 0 )
				{
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
						myStats, Language::get(3131), Language::get(3132), MSG_COMBAT);
				}
				else
				{
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
						myStats, Language::get(3133), Language::get(3134), MSG_COMBAT);
				}
				break;
			case ALLY_EVENT_INTERACT_ITEM_CURSED:
				if ( FollowerMenu[playerLeader].entityToInteractWith && FollowerMenu[playerLeader].entityToInteractWith->behavior == &actItem )
				{
					Item* item = newItemFromEntity(FollowerMenu[playerLeader].entityToInteractWith);
					if ( item )
					{
						char fullmsg[256] = "";
						switch ( itemCategory(item) )
						{
							case WEAPON:
							case MAGICSTAFF:
								snprintf(fullmsg, sizeof(fullmsg), Language::get(3118), Language::get(3107));
								break;
							case ARMOR:
							case TOOL:
								switch ( checkEquipType(item) )
								{
									case TYPE_OFFHAND:
										snprintf(fullmsg, sizeof(fullmsg), Language::get(3118), Language::get(3112));
										break;
									case TYPE_HELM:
									case TYPE_HAT:
									case TYPE_BREASTPIECE:
									case TYPE_BOOTS:
									case TYPE_SHIELD:
									case TYPE_GLOVES:
									case TYPE_CLOAK:
										snprintf(fullmsg, sizeof(fullmsg), Language::get(3118), Language::get(3107 + checkEquipType(item)));
										break;
									default:
										snprintf(fullmsg, sizeof(fullmsg), Language::get(3118), Language::get(3117));
										break;
								}
								break;
							case RING:
								snprintf(fullmsg, sizeof(fullmsg), Language::get(3118), Language::get(3107 + TYPE_RING));
								break;
							case AMULET:
								snprintf(fullmsg, sizeof(fullmsg), Language::get(3118), Language::get(3107 + TYPE_AMULET));
								break;
							default:
								break;
						}
						if ( strcmp(fullmsg, "") )
						{
							char genericStr[128];
							strcpy(genericStr, Language::get(3119));
							strcat(genericStr, fullmsg);
							char namedStr[128];
							strcpy(namedStr, Language::get(3120));
							strcat(namedStr, fullmsg);
							messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
								myStats, genericStr, namedStr, MSG_COMBAT);
						}
					}
					if ( item )
					{
						free(item);
					}
				}
				break;
			case ALLY_EVENT_INTERACT_ITEM_NOUSE:
			case ALLY_EVENT_INTERACT_ITEM_FOOD_FULL:
			{
				Item* item = newItemFromEntity(FollowerMenu[playerLeader].entityToInteractWith);
				if ( item )
				{
					char itemString[64] = "";
					snprintf(itemString, 63, Language::get(3123), items[item->type].getUnidentifiedName());
					strcpy(genericStr, Language::get(3121));
					strcat(genericStr, itemString);
					strcpy(namedStr, Language::get(3122));
					strcat(namedStr, itemString);
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
						myStats, genericStr, namedStr, MSG_COMBAT);
					free(item);
				}
				break;
			}
			case ALLY_EVENT_INTERACT_ITEM_FOOD_BAD:
			case ALLY_EVENT_INTERACT_ITEM_FOOD_GOOD:
			case ALLY_EVENT_INTERACT_ITEM_FOOD_ROTTEN:
			{
				Item* item = newItemFromEntity(FollowerMenu[playerLeader].entityToInteractWith);
				if ( item )
				{
					char itemString[64] = "";
					snprintf(itemString, 63, Language::get(3124), items[item->type].getUnidentifiedName());
					strcpy(genericStr, Language::get(3121));
					strcat(genericStr, itemString);
					strcpy(namedStr, Language::get(3122));
					strcat(namedStr, itemString);
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
						myStats, genericStr, namedStr, MSG_COMBAT);
					free(item);
				}
				break;
			}
			case ALLY_EVENT_INTERACT_OTHER:
				break;
			case ALLY_EVENT_ATTACK:
			case ALLY_EVENT_SPOT_ENEMY:
				break;
			case ALLY_EVENT_ATTACK_FRIENDLY_FIRE:
				break;
			case ALLY_EVENT_DROP_WEAPON:
				strcpy(genericStr, Language::get(3121));
				strcat(genericStr, Language::get(3125));
				strcpy(namedStr, Language::get(3122));
				strcat(namedStr, Language::get(3125));
				messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
					myStats, genericStr, namedStr, MSG_COMBAT);
				break;
			case ALLY_EVENT_DROP_EQUIP:
				strcpy(genericStr, Language::get(3121));
				strcat(genericStr, Language::get(3126));
				strcpy(namedStr, Language::get(3122));
				strcat(namedStr, Language::get(3126));
				messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
					myStats, genericStr, namedStr, MSG_COMBAT);
				break;
			case ALLY_EVENT_DROP_ALL:
				strcpy(genericStr, Language::get(3121));
				strcat(genericStr, Language::get(3127));
				strcpy(namedStr, Language::get(3122));
				strcat(namedStr, Language::get(3127));
				messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
					myStats, genericStr, namedStr, MSG_COMBAT);
				break;
			case ALLY_EVENT_DROP_FAILED:
				strcpy(genericStr, Language::get(3121));
				strcat(genericStr, Language::get(6970));
				strcpy(namedStr, Language::get(3122));
				strcat(namedStr, Language::get(6970));
				messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
					myStats, genericStr, namedStr, MSG_COMBAT);
				break;
			case ALLY_EVENT_WAIT:
				if ( myStats.type == SENTRYBOT || myStats.type == SPELLBOT )
				{
					messagePlayerColor(playerLeader, MESSAGE_STATUS, 0xFFFFFFFF,
					    Language::get(3676), monstertypename[myStats.type]);
				}
				else
				{
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
						myStats, Language::get(3105), Language::get(3106), MSG_COMBAT);
				}
				break;
			case ALLY_EVENT_FOLLOW:
				if ( myStats.type == SENTRYBOT || myStats.type == SPELLBOT )
				{
					messagePlayerColor(playerLeader, MESSAGE_STATUS, 0xFFFFFFFF,
					    Language::get(3677), monstertypename[myStats.type]);
				}
				else
				{
					messagePlayerMonsterEvent(playerLeader, 0xFFFFFFFF,
						myStats, Language::get(529), Language::get(3128), MSG_COMBAT);
				}
				break;
			case ALLY_EVENT_MOVETO_REPATH:
				/*if ( local_rng.rand() % 20 == 0 )
				{
					message = Language::get(3086 + local_rng.rand() % 2);
				}*/
				break;
			default:
				break;
		}
	}
}

int Entity::shouldMonsterDefend(Stat& myStats, const Entity& target, const Stat& targetStats, int targetDist, bool hasrangedweapon)
{
	if ( behavior != &actMonster )
	{
		return MONSTER_DEFEND_NONE;
	}

	if ( myStats.type == EARTH_ELEMENTAL )
	{
		if ( local_rng.rand() % 20 < 8 )
		{
			return MONSTER_DEFEND_HOLD;
		}
	}

	if ( !myStats.shield )
	{
		return MONSTER_DEFEND_NONE;
	}

	if ( itemTypeIsQuiver(myStats.shield->type) )
	{
		return MONSTER_DEFEND_NONE;
	}

	if ( monsterSpecialState > 0 && !(myStats.type == BUGBEAR && monsterSpecialState == BUGBEAR_DEFENSE) )
	{
		return MONSTER_DEFEND_NONE;
	}

	if ( myStats.type == LICH
		|| myStats.type == DEVIL
		|| myStats.type == LICH_ICE
		|| myStats.type == LICH_FIRE
		|| myStats.type == SHOPKEEPER
		)
	{
		return MONSTER_DEFEND_NONE;
	}

	bool isPlayerAlly = (monsterAllyIndex >= 0 && monsterAllyIndex < MAXPLAYERS);
	
	if ( !(isPlayerAlly || myStats.type == HUMAN || myStats.type == BUGBEAR || myStats.type == GREMLIN || myStats.type == GOATMAN) )
	{
		return MONSTER_DEFEND_NONE;
	}
	
	int blockChance = 2; // 10%
	const bool targetHasRangedWeapon = target.hasRangedWeapon(false, &targetStats);

	if ( isPlayerAlly )
	{
		if ( stats[monsterAllyIndex] && players[monsterAllyIndex] && players[monsterAllyIndex]->entity )
		{
			int leaderSkill = std::max(statGetCHR(stats[monsterAllyIndex], players[monsterAllyIndex]->entity), 0) + stats[monsterAllyIndex]->getModifiedProficiency(PRO_LEADERSHIP);
			blockChance += std::max(0, (leaderSkill / 20) * 2); // 0-25% bonus to blockchance.
		}
	}

	if ( myStats.getModifiedProficiency(PRO_SHIELD) > 0 )
	{
		blockChance += std::min(myStats.getModifiedProficiency(PRO_SHIELD) / 10, 5); // 0-25% bonus to blockchance.
	}

	bool retreatBonus = false;
	if ( backupWithRangedWeapon(myStats, targetDist, hasrangedweapon) )
	{
		if ( targetHasRangedWeapon )
		{
			retreatBonus = true;
		}
		else if ( !targetHasRangedWeapon && targetDist < TOUCHRANGE )
		{
			retreatBonus = true;
		}
	}
	if ( shouldRetreat(myStats) )
	{
		retreatBonus = true;
	}

	if ( retreatBonus )
	{
		blockChance += 2; // 10% bonus to blockchance.
	}

	blockChance = std::min(blockChance, 12); // 60% block hard cap.

	if ( targetHasRangedWeapon && targetStats.weapon )
	{
		if ( itemCategory(targetStats.weapon) == MAGICSTAFF )
		{
			if ( myStats.shield->type != MIRROR_SHIELD )
			{
				// no point defending!
				blockChance = 0;
			}
		}
	}

	if ( myStats.type == BUGBEAR )
	{
		if ( monsterSpecialState == BUGBEAR_DEFENSE )
		{
			if ( targetDist > TOUCHRANGE && !hasrangedweapon )
			{
				blockChance = 20;
			}
			else
			{
				blockChance = 12;
				if ( monsterDefend == MONSTER_DEFEND_NONE )
				{
					blockChance = 18;
				}
			}
		}
		else if ( targetDist > TOUCHRANGE && !hasrangedweapon )
		{
			blockChance = 16;
		}
	}

	if ( local_rng.rand() % 20 < blockChance )
	{
		if ( isPlayerAlly || myStats.type == HUMAN )
		{
			if ( local_rng.rand() % 4 == 0 )
			{
				return MONSTER_DEFEND_HOLD;
			}
			else
			{
				return MONSTER_DEFEND_ALLY;
			}
		}
		else
		{
			return MONSTER_DEFEND_HOLD;
		}
	}

	return false;
}

bool Entity::monsterConsumeFoodEntity(Entity* food, Stat* myStats)
{
	if ( !myStats )
	{
		return false;
	}
	
	if ( !food )
	{
		return false;
	}

	Item* item = newItemFromEntity(food);
	if ( !item || item->type == FOOD_TIN )
	{
		return false;
	}

	if ( !FollowerRadialMenu::allowedInteractFood(myStats->type) )
	{
		handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM_NOUSE);
		return false;
	}

	if ( myStats->HUNGER >= 800 )
	{
		handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM_FOOD_FULL);
		return false;
	}

	int buffDuration = item->status * TICKS_PER_SECOND * 2; // (2 - 8 seconds)
	bool puking = false;
	int pukeChance = 100;
	// chance of rottenness
	if ( myStats->type == HUMAN )
	{
		switch ( item->status )
		{
			case EXCELLENT:
				pukeChance = 100;
				break;
			case SERVICABLE:
				pukeChance = 25;
				break;
			case WORN:
				pukeChance = 10;
				break;
			case DECREPIT:
				pukeChance = 4;
				break;
			default:
				pukeChance = 100;
				break;
		}
	}

	if ( local_rng.rand() % pukeChance == 0 && pukeChance < 100 )
	{
		buffDuration = 0;
		if ( this->entityCanVomit() )
		{
			this->char_gonnavomit = 40 + local_rng.rand() % 10;
			puking = true;
		}
	}
	else
	{
		if ( item->beatitude >= 0 )
		{
			if ( item->status > WORN )
			{
				buffDuration -= local_rng.rand() % ((buffDuration / 2) + 1); // 50-100% duration
			}
			else
			{
				buffDuration -= local_rng.rand() % ((buffDuration / 4) + 1); // 75-100% duration
			}
		}
		else
		{
			buffDuration = 0;
		}
	}

	if ( puking )
	{
		handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM_FOOD_ROTTEN);
	}
	else if ( item->status <= WORN )
	{
		handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM_FOOD_BAD);
	}
	else
	{
		handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM_FOOD_GOOD);
	}

	int heal = 0;
	switch ( item->type )
	{
		case FOOD_APPLE:
		case FOOD_NUT:
		case FOOD_SHROOM:
		case FOOD_RATION:
		case FOOD_RATION_SPICY:
		case FOOD_RATION_SOUR:
		case FOOD_RATION_BITTER:
		case FOOD_RATION_HEARTY:
		case FOOD_RATION_HERBAL:
		case FOOD_RATION_SWEET:
			heal = 5 + item->beatitude;
			buffDuration = std::min(buffDuration, 2 * TICKS_PER_SECOND);
			myStats->HUNGER += 200;
			break;
		case FOOD_BREAD:
			heal = 7 + item->beatitude;
			buffDuration = std::min(buffDuration, 6 * TICKS_PER_SECOND);
			myStats->HUNGER += 400;
			break;
		case FOOD_CHEESE:
			heal = 3 + item->beatitude;
			buffDuration = std::min(buffDuration, 2 * TICKS_PER_SECOND);
			myStats->HUNGER += 100;
			break;
		case FOOD_CREAMPIE:
			heal = 7 + item->beatitude;
			buffDuration = std::min(buffDuration, 6 * TICKS_PER_SECOND);
			myStats->HUNGER += 200;
			break;
		case FOOD_FISH:
			heal = 7 + item->beatitude;
			myStats->HUNGER += 500;
			break;
		case FOOD_MEAT:
			heal = 9 + item->beatitude;
			myStats->HUNGER += 600;
			break;
		case FOOD_TOMALLEY:
			heal = 7 + item->beatitude;
			buffDuration = std::min(buffDuration, 4 * TICKS_PER_SECOND);
			myStats->HUNGER += 400;
			break;
		default:
			free(item);
			handleNPCInteractDialogue(*myStats, ALLY_EVENT_INTERACT_ITEM_NOUSE);
			return false;
			break;
	}

	myStats->HUNGER = std::min(myStats->HUNGER, 1500); // range checking max of 1500 hunger points.

	Entity* leader = monsterAllyGetPlayerLeader();
	if ( puking )
	{
		heal -= 5;
		if ( local_rng.rand() % 4 == 0 )
		{
			// angry at owner.
			if ( leader )
			{
				//monsterAcquireAttackTarget(*leader, MONSTER_STATE_ATTACK);
			}
		}
	}
	this->modHP(heal);

	if ( !puking && leader && local_rng.rand() % 2 == 0 )
	{
		leader->increaseSkill(PRO_LEADERSHIP);
	}

	if ( buffDuration > 0 )
	{
		myStats->setEffectActive(EFF_HP_REGEN, 1);
		myStats->EFFECTS_TIMERS[EFF_HP_REGEN] = buffDuration;
	}

	bool foodEntityConsumed = false;

	if ( item->count > 1 )
	{
		--food->skill[13]; // update the entity on ground item count.
	}
	else
	{
		food->removeLightField();
		list_RemoveNode(food->mynode);
		foodEntityConsumed = true;
	}
	free(item);

	// eating sound
	playSoundEntity(this, 50 + local_rng.rand() % 2, 64);

	if ( leader )
	{
		Compendium_t::Events_t::eventUpdateWorld(leader->skill[2], Compendium_t::CPDM_ALLIES_FED, "the church", 1);
	}

	return foodEntityConsumed;
}

Entity* Entity::monsterAllyGetPlayerLeader() const
{
	if ( behavior != &actMonster )
	{
		return nullptr;
	}
	if ( monsterAllyIndex >= 0 && monsterAllyIndex < MAXPLAYERS )
	{
		if ( players[monsterAllyIndex] )
		{
			return players[monsterAllyIndex]->entity;
		}
	}
	return nullptr;
}

bool Entity::monsterAllyEquipmentInClass(const Item& item) const
{
	Stat* myStats = getStats();
	if ( !myStats )
	{
		return false;
	}

	if ( monsterAllyIndex >= 0 && monsterAllyIndex < MAXPLAYERS )
	{
		// player ally.
		bool hats = true;
		bool helm = true;
		bool gloves = false;
		bool breastplate = true;
		if ( myStats->type == HUMAN || myStats->type == VAMPIRE )
		{
			gloves = true;
		}
		if ( myStats->type == GOATMAN || myStats->type == GNOME || myStats->type == INCUBUS 
			|| myStats->type == SUCCUBUS || myStats->type == INSECTOID || myStats->type == VAMPIRE
			|| myStats->type == KOBOLD )
		{
			hats = false;
			helm = false;
		}
		if ( myStats->type == VAMPIRE )
		{
			breastplate = false;
		}
		if ( myStats->type == AUTOMATON )
		{
			hats = false;
		}

		if ( item.interactNPCUid == getUID() )
		{
			// monster was set to interact with this item, force want it.
			switch ( itemCategory(&item) )
			{
				case ARMOR:
					if ( checkEquipType(&item) == TYPE_HAT )
					{
						if ( myStats->type == KOBOLD && 
							(item.type == HAT_HOOD
								|| item.type == HAT_HOOD_SILVER
								|| item.type == HAT_HOOD_RED
								|| item.type == HAT_HOOD_APPRENTICE
								|| item.type == HAT_HOOD_WHISPERS
								|| item.type == HAT_HOOD_ASSASSIN) )
						{
							return true;
						}
						return hats;
					}
					else if ( checkEquipType(&item) == TYPE_HELM )
					{
						return helm;
					}
					else if ( checkEquipType(&item) == TYPE_BREASTPIECE )
					{
						return breastplate;
					}
					else if ( checkEquipType(&item) == TYPE_GLOVES )
					{
						return gloves;
					}
					return true;
					break;
				case WEAPON:
				case RING:
				case AMULET:
				case MAGICSTAFF:
					return true;
					break;
				case TOOL:
					if ( item.type == TOOL_TORCH || item.type == TOOL_LANTERN || item.type == TOOL_CRYSTALSHARD )
					{
						return true;
					}
					else if ( itemTypeIsQuiver(item.type) )
					{
						return true;
					}
					else
					{
						return false;
					}
					break;
				default:
					return false;
					break;
			}
		}
		else if ( monsterAllyClass == ALLY_CLASS_MIXED )
		{
			// pick up all default items.
		}
		else if ( monsterAllyClass == ALLY_CLASS_RANGED )
		{
			if ( itemTypeIsQuiver(item.type) )
			{
				return true;
			}
			switch ( itemCategory(&item) )
			{
				case WEAPON:
					return isRangedWeapon(item);
				case ARMOR:
					switch ( item.type )
					{
						case CRYSTAL_BREASTPIECE:
						case CRYSTAL_HELM:
						case CRYSTAL_SHIELD:
						case STEEL_BREASTPIECE:
						case STEEL_HELM:
						case STEEL_SHIELD:
						case IRON_BREASTPIECE:
						case IRON_HELM:
						case IRON_SHIELD:
						case BONE_BREASTPIECE:
						case BLACKIRON_BREASTPIECE:
						case SILVER_BREASTPIECE:
						case SCUTUM:
						case BLACKIRON_SHIELD:
						case SILVER_SHIELD:
						case BONE_HELM:
						case BLACKIRON_HELM:
						case SILVER_HELM:
							return false;
							break;
						default:
							break;
					}
					if ( checkEquipType(&item) == TYPE_HAT )
					{
						return hats;
					}
					else if ( checkEquipType(&item) == TYPE_HELM )
					{
						return helm;
					}
					break;
				case MAGICSTAFF:
					return false;
					break;
				case THROWN:
					if ( myStats->type == GOATMAN )
					{
						return true;
					}
					return false;
					break;
				case POTION:
					if ( myStats->type == GOATMAN )
					{
						switch ( item.type )
						{
							case POTION_BOOZE:
								return true;
							case POTION_HEALING:
								return true;
							default:
								return false;
						}
					}
					return false;
					break;
				case TOOL:
					if ( itemTypeIsQuiver(item.type) )
					{
						return true;
					}
					break;
				default:
					return false;
					break;
			}
		}
		else if ( monsterAllyClass == ALLY_CLASS_MELEE )
		{
			switch ( itemCategory(&item) )
			{
				case WEAPON:
					return !isRangedWeapon(item);
				case ARMOR:
					if ( checkEquipType(&item) == TYPE_HAT )
					{
						return hats;
					}
					else if ( checkEquipType(&item) == TYPE_HELM )
					{
						return helm;
					}
					return true;
				case MAGICSTAFF:
					return false;
				case THROWN:
					return false;
				case TOOL:
					if ( itemTypeIsQuiver(item.type) )
					{
						return false;
					}
					break;
				default:
					return false;
			}
		}
	}
	return false;
}

bool Entity::monsterIsTinkeringCreation()
{
	if ( behavior != &actMonster )
	{
		return false;
	}
	int race = this->getMonsterTypeFromSprite();
	if ( race == GYROBOT || race == DUMMYBOT || race == SENTRYBOT || race == SPELLBOT )
	{
		return true;
	}
	return false;
}

void Entity::monsterHandleKnockbackVelocity(real_t monsterFacingTangent, real_t weightratio)
{
	// this function makes the monster accelerate to running forwards or 0 movement speed after being knocked back.
	// vel_x, vel_y are set on knockback impact and this slowly accumulates speed from the knocked back movement by a factor of monsterKnockbackVelocity.
	Stat* myStats = getStats();
	const real_t maxSpeed = .045 * (std::max(0, monsterGetDexterityForMovement(myStats)) + 10) * weightratio;
	real_t maxVelX = cos(monsterFacingTangent) * maxSpeed;
	real_t maxVelY = sin(monsterFacingTangent) * maxSpeed;
	bool mobile = ((monsterState == MONSTER_STATE_WAIT) || isMobile(myStats)); // if immobile, the intended max speed is 0 (stopped).
	
	if ( maxVelX > 0 )
	{
		this->vel_x = std::min(this->vel_x + (this->monsterKnockbackVelocity * maxVelX), mobile ? maxVelX : 0.0);
	}
	else
	{
		this->vel_x = std::max(this->vel_x + (this->monsterKnockbackVelocity * maxVelX), mobile ? maxVelX : 0.0);
	}
	if ( maxVelY > 0 )
	{
		this->vel_y = std::min(this->vel_y + (this->monsterKnockbackVelocity * maxVelY), mobile ? maxVelY : 0.0);
	}
	else
	{
		this->vel_y = std::max(this->vel_y + (this->monsterKnockbackVelocity * maxVelY), mobile ? maxVelY : 0.0);
	}
	if ( myStats && myStats->getEffectActiveUnchecked(EFF_MAGIC_GREASE) )
	{
		//this->monsterKnockbackVelocity *= 1.005;
	}
	else
	{
		this->monsterKnockbackVelocity *= 1.1;
	}
}

int Entity::monsterGetDexterityForMovement(Stat* suppliedStats)
{
	Stat* myStats = suppliedStats ? suppliedStats : getStats();
	int myDex = myStats ? statGetDEX(myStats, this) : 0;
	if ( this->monsterAllyGetPlayerLeader() )
	{
		myDex = std::min(myDex, MONSTER_ALLY_DEXTERITY_SPEED_CAP);
	}
	if ( myStats )
	{
		if ( myStats->getEffectActiveUnchecked(EFF_DASH) )
		{
			myDex += 30;
		}
		if ( myStats->type == MIMIC && monsterAttack == MONSTER_POSE_MELEE_WINDUP1 )
		{
			myDex += 3;
		}
	}
	return myDex;
}

void Entity::monsterGenerateQuiverItem(Stat* myStats, bool lesserMonster)
{
	if ( !myStats )
	{
		return;
	}

	auto& rng = entity_rng ? *entity_rng : local_rng;

	int ammo = 5;
	if ( currentlevel >= 15 )
	{
		ammo += 5 + rng.rand() % 16;
	}
	else
	{
		ammo += rng.rand() % 11;
	}
	switch ( myStats->type )
	{
		case GNOME:
			switch ( rng.rand() % 5 )
			{
			case 0:
			case 1:
			case 2:
				myStats->shield = newItem(QUIVER_LIGHTWEIGHT, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
				break;
			case 3:
			case 4:
				if ( myStats->weapon && myStats->weapon->type == SHORTBOW )
				{
					myStats->shield = newItem(QUIVER_KNOCKBACK, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
				}
				else
				{
					// nothing
				}
				break;
			default:
				break;
			}
			break;
		case HUMAN:
			switch ( rng.rand() % 5 )
			{
				case 0:
				case 1:
					myStats->shield = newItem(QUIVER_LIGHTWEIGHT, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 2:
				case 3:
					myStats->shield = newItem(QUIVER_SILVER, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 4:
					if ( currentlevel >= 18 )
					{
						if ( rng.rand() % 2 )
						{
							myStats->shield = newItem(QUIVER_CRYSTAL, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
						else
						{
							myStats->shield = newItem(QUIVER_LIGHTWEIGHT, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
					}
					else
					{
						myStats->shield = newItem(QUIVER_LIGHTWEIGHT, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					}
					break;
				default:
					break;
			}
			break;
		case GOBLIN:
			switch ( rng.rand() % 5 )
			{
				case 0:
				case 1:
					myStats->shield = newItem(QUIVER_FIRE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 2:
				case 3:
					myStats->shield = newItem(QUIVER_KNOCKBACK, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 4:
					if ( currentlevel >= 18 )
					{
						if ( rng.rand() % 2 )
						{
							myStats->shield = newItem(QUIVER_FIRE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
						else
						{
							myStats->shield = newItem(QUIVER_KNOCKBACK, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
					}
					else
					{
						myStats->shield = newItem(QUIVER_KNOCKBACK, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					}
					break;
				default:
					break;
			}
			break;
		case INSECTOID:
			switch ( rng.rand() % 5 )
			{
				case 0:
				case 1:
					myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 2:
				case 3:
					myStats->shield = newItem(QUIVER_HUNTING, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 4:
					if ( currentlevel >= 18 )
					{
						if ( rng.rand() % 2 )
						{
							myStats->shield = newItem(QUIVER_CRYSTAL, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
						else
						{
							myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
					}
					else
					{
						myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					}
					break;
				default:
					break;
			}
			break;
		case KOBOLD:
			switch ( rng.rand() % 5 )
			{
				case 0:
				case 1:
					myStats->shield = newItem(QUIVER_FIRE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 2:
				case 3:
					myStats->shield = newItem(QUIVER_KNOCKBACK, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 4:
					if ( currentlevel >= 28 )
					{
						if ( rng.rand() % 2 )
						{
							myStats->shield = newItem(QUIVER_CRYSTAL, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
						else
						{
							myStats->shield = newItem(QUIVER_FIRE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
					}
					else
					{
						myStats->shield = newItem(QUIVER_FIRE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					}
					break;
				default:
					break;
			}
			break;
		case INCUBUS:
			switch ( rng.rand() % 5 )
			{
				case 0:
				case 1:
					myStats->shield = newItem(QUIVER_LIGHTWEIGHT, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 2:
				case 3:
					myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 4:
					if ( currentlevel >= 18 )
					{
						if ( rng.rand() % 2 )
						{
							myStats->shield = newItem(QUIVER_CRYSTAL, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
						else
						{
							myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
					}
					else
					{
						myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					}
					break;
				default:
					break;
			}
			break;
		case SKELETON:
			switch ( rng.rand() % 5 )
			{
				case 0:
				case 1:
					myStats->shield = newItem(QUIVER_KNOCKBACK, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 2:
				case 3:
					myStats->shield = newItem(QUIVER_LIGHTWEIGHT, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					break;
				case 4:
					if ( currentlevel >= 18 )
					{
						if ( rng.rand() % 2 )
						{
							myStats->shield = newItem(QUIVER_FIRE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
						else
						{
							myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
						}
					}
					else
					{
						myStats->shield = newItem(QUIVER_KNOCKBACK, SERVICABLE, 0, ammo, ITEM_GENERATED_QUIVER_APPEARANCE, false, nullptr);
					}
					break;
				default:
					break;
			}
			break;
		case AUTOMATON:
			myStats->shield = newItem(QUIVER_PIERCE, SERVICABLE, 0, ammo, MONSTER_ITEM_UNDROPPABLE_APPEARANCE, false, nullptr);
			break;
		default:
			break;
	}
}

int Entity::getMonsterEffectiveDistanceOfRangedWeapon(Item* weapon, const Stat* suppliedStats)
{
	int distance = 160;
	if ( const Stat* myStats = suppliedStats ? suppliedStats : getStats() )
	{
		if ( myStats->type == DRYAD )
		{
			if ( myStats->getAttribute("monster_d_type") == "watcher" )
			{
				distance = 64;
				if ( monsterStrafeDirection > 0 && monsterSpecialState == 0 )
				{
					distance = STRIKERANGE;
				}
				return distance;
			}
		}
	}

	if ( !weapon )
	{
		return distance;
	}

	const Monster monsterType = getMonsterTypeFromSprite();
	if ( monsterType == SENTRYBOT || monsterType == SPELLBOT )
	{
		return sightranges[monsterType];
	}

	switch ( weapon->type )
	{
		case SLING:
		case CROSSBOW:
		case HEAVY_CROSSBOW:
		case BLACKIRON_CROSSBOW:
			distance = 100;
			break;
		case LONGBOW:
		case BRANCH_BOW:
		case BRANCH_BOW_INFECTED:
			distance = 200;
			break;
		default:
			break;
	}
	return distance;
}

bool Entity::isFollowerFreeToPathToPlayer(Stat* myStats, const Entity* suppliedTarget)
{
	const Entity* currentTarget = suppliedTarget
		? suppliedTarget
		: (monsterTarget != 0 ? uidToEntity(monsterTarget) : nullptr);
	if ( currentTarget )
	{
		if ( monsterState == MONSTER_STATE_ATTACK )
		{
			// fighting something.
			return false;
		}
		else
		{
			const real_t dx = this->x - currentTarget->x;
			const real_t dy = this->y - currentTarget->y;
			if ( currentTarget->playableFloor == this->playableFloor
				&& dx * dx + dy * dy < (TOUCHRANGE * 2) * (TOUCHRANGE * 2) )
			{
				// in the vicinity of our target
				return false;
			}
		}
	}
	return true;
}

bool Entity::isInertMimic() const
{
	if ( behavior != &actMonster
		|| (monsterSpecialState != MIMIC_INERT && monsterSpecialState != MIMIC_INERT_SECOND) )
	{
		return false;
	}
	return getMonsterTypeFromSprite() == MIMIC;
}

bool Entity::isUntargetableBat(real_t* outDist) const
{
	if ( behavior == &actMonster && getMonsterTypeFromSprite() == BAT_SMALL )
	{
		if ( bodyparts.size() >= 1 )
		{
			auto& body = bodyparts[0];
			if ( body->z < -7.5 )
			{
				if ( outDist )
				{
					*outDist = body->z;
				}
				return true;
			}
		}
	}
	return false;
}

bool Entity::monsterIsTargetable(bool targetInertMimics, Stat* suppliedStats,
	Monster suppliedMonsterType) const
{
	if ( flags[PASSABLE] )
	{
		return false;
	}
	const auto entityBehavior = behavior;
	if ( entityBehavior == &actPlayer )
	{
		return true;
	}
	else if ( entityBehavior == &actMonster )
	{ 
		const Monster type = suppliedMonsterType != NOTHING
			? suppliedMonsterType
			: getMonsterTypeFromSprite();
		if ( type == GYROBOT )
		{
			return false;
		}
		else if ( type == BAT_SMALL
			&& bodyparts.size() >= 1
			&& bodyparts[0]->z < -7.5 )
		{
			return false;
		}
		else if ( type == MOTH_SMALL )
		{
			if ( Stat* stats = suppliedStats ? suppliedStats : getStats(); stats && stats->hasAttribute("fire_sprite") )
			{
				return false;
			}
		}
		else if ( type == DUCK_SMALL )
		{
			return false;
		}
		else if ( type == MIMIC && !targetInertMimics
			&& (monsterSpecialState == MIMIC_INERT || monsterSpecialState == MIMIC_INERT_SECOND) )
		{
			return false;
		}
	}
	return true;
}

void batResetIdle(Entity* my)
{
	if ( !my ) { return; }
	// reset to inert after wandering with no target

	bool canRest = true;
	const int x = static_cast<int>(my->x) >> 4;
	const int y = static_cast<int>(my->y) >> 4;
	static thread_local std::vector<list_t*> entLists;
	TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 2, entLists);
	for ( std::vector<list_t*>::iterator it = entLists.begin(); it != entLists.end() && canRest; ++it )
	{
		list_t* currentList = *it;
		for ( node_t* node = currentList->first; node != nullptr; node = node->next )
		{
			Entity* entity = (Entity*)node->element;
			if ( entity == my )
			{
				continue;
			}
			const auto entityBehavior = entity->behavior;
			if ( entityBehavior == &actCeilingTile
				|| entityBehavior == &actColliderDecoration
				|| entityBehavior == &actFurniture
				|| entityBehavior == &actBell
				|| entityBehavior == &actStalagCeiling )
			{
				const int x2 = static_cast<int>(entity->x) >> 4;
				const int y2 = static_cast<int>(entity->y) >> 4;
				if ( x == x2 && y == y2 )
				{
					canRest = false;
					break;
				}
			}
		}
	}

	if ( canRest )
	{
		my->monsterSpecialState = BAT_REST;
		serverUpdateEntitySkill(my, 33);

		my->monsterLookDir = (PI / 2) * (local_rng.rand() % 4);
	}
}

void mimicResetIdle(Entity* my)
{
	if ( !my ) { return; }
	// reset to inert after wandering with no target
	my->monsterSpecialState = MIMIC_INERT_SECOND;
	serverUpdateEntitySkill(my, 33);

	playSoundEntity(my, 22, 64);

	int x = (static_cast<int>(my->x) >> 4);
	int y = (static_cast<int>(my->y) >> 4);
	// look for a wall to turn against

	const std::array<std::pair<int, int>, 4> tilesToCheck = {{
		{ x + 1, y }, { x - 1, y }, { x, y + 1 }, { x, y - 1 }
	}};

	bool foundWall = false;
	for ( auto& pair : tilesToCheck )
	{
		int tx = pair.first;
		int ty = pair.second;
		if ( map.tileAt(tx, ty, OBSTACLELAYER, my->playableFloor) )
		{
			if ( tx == x + 1 )
			{
				my->monsterLookDir = PI;
			}
			else if ( tx == x - 1 )
			{
				my->monsterLookDir = 0.0;
			}
			else if ( ty == y - 1 )
			{
				my->monsterLookDir = PI / 2;
			}
			else if ( ty == y + 1 )
			{
				my->monsterLookDir = 3 * PI / 2;
			}
			foundWall = true;
		}
	}

	if ( !foundWall )
	{
		for ( auto& pair : tilesToCheck )
		{
			int tx = pair.first;
			int ty = pair.second;

			if ( checkObstacle((tx << 4) + 8, (ty << 4) + 8, my, nullptr) )
			{
				if ( tx == x + 1 || tx == x - 1 )
				{
					my->monsterLookDir = PI / 2 + (local_rng.rand() % 2) * PI;
				}
				else if ( ty == y + 1 || ty == y - 1 )
				{
					my->monsterLookDir = 0.0 + (local_rng.rand() % 2) * PI;
				}
				foundWall = true;
				break;
			}
		}
	}
	if ( !foundWall )
	{
		my->monsterLookDir = (PI / 2) * (local_rng.rand() % 4);
	}
}

static ConsoleVariable<bool> cvar_monster_debug_models("/monster_debug_models", false);
bool monsterDebugModels(Entity* my, real_t* dist)
{
#ifdef NDEBUG
	return false;
#endif
	if ( !*cvar_monster_debug_models )
	{
		return false;
	}
	static Uint32 thisTick = 0;
	if ( thisTick == ticks )
	{
		return false;
	}
	thisTick = ticks;
	if ( !my )
	{
		return false;
	}
	Stat* myStats = my->getStats();
	if ( !myStats )
	{
		return false;
	}
#ifndef NDEBUG
	static bool forceWalk = false;
	if ( keystatus[SDLK_KP_5] )
	{
		keystatus[SDLK_KP_5] = 0;
		forceWalk = !forceWalk;
	}
	if ( keystatus[SDLK_KP_6] )
	{
		keystatus[SDLK_KP_6] = 0;
		myStats->setEffectValueUnsafe(EFF_STUNNED, myStats->getEffectActiveUnchecked(EFF_STUNNED) ? 0 : 1);
	}
	if ( keystatus[SDLK_KP_PLUS] )
	{
		my->fskill[0] += 0.05;
	}
	if ( keystatus[SDLK_KP_MINUS] )
	{
		my->fskill[0] -= 0.05;
	}
	if ( forceWalk )
	{
		if ( dist )
		{
			*dist = 0.15;
		}
	}

	if ( keystatus[SDLK_9] )
	{
		keystatus[SDLK_9] = 0;
		if ( myStats->helmet )
		{
			myStats->helmet->appearance++;
		}
	}
	if ( keystatus[SDLK_0] )
	{
		keystatus[SDLK_0] = 0;
		if ( myStats->mask )
		{
			myStats->mask->appearance++;
		}
	}

	if ( keystatus[SDLK_KP_7] )
	{
		keystatus[SDLK_KP_7] = 0;
		my->attack(my->getAttackPose(myStats), 0, nullptr);
	}

	if ( keystatus[SDLK_6] )
	{
		keystatus[SDLK_6] = 0;
		if ( myStats->weapon )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->weapon->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->weapon->type = (ItemType)type;
					if ( items[myStats->weapon->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_WEAPON )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->weapon->type;
					type++;
					if ( type >= NUMITEMS )
					{
						if ( myStats->weapon->node )
						{
							list_RemoveNode(myStats->weapon->node);
						}
						else
						{
							free(myStats->weapon);
						}
						myStats->weapon = nullptr;
						break;
					}
					myStats->weapon->type = (ItemType)type;
					if ( items[myStats->weapon->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_WEAPON )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->weapon = newItem(QUARTERSTAFF, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}
	if ( keystatus[SDLK_5] )
	{
		keystatus[SDLK_5] = 0;
		if ( myStats->shield )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->shield->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->shield->type = (ItemType)type;
					if ( items[myStats->shield->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_SHIELD )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->shield->type;
					type++;
					if ( type >= NUMITEMS )
					{
						if ( myStats->shield->node )
						{
							list_RemoveNode(myStats->shield->node);
						}
						else
						{
							free(myStats->shield);
						}
						myStats->shield = nullptr;
						break;
					}
					myStats->shield->type = (ItemType)type;
					if ( items[myStats->shield->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_SHIELD )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->shield = newItem(WOODEN_SHIELD, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}
	if ( keystatus[SDLK_7] )
	{
		keystatus[SDLK_7] = 0;
		if ( myStats->shoes )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->shoes->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->shoes->type = (ItemType)type;
					if ( items[myStats->shoes->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_BOOTS )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->shoes->type;
					type++;
					if ( type >= NUMITEMS )
					{
						if ( myStats->shoes->node )
						{
							list_RemoveNode(myStats->shoes->node);
						}
						else
						{
							free(myStats->shoes);
						}
						myStats->shoes = nullptr;
						break;
					}
					myStats->shoes->type = (ItemType)type;
					if ( items[myStats->shoes->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_BOOTS )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->shoes = newItem(LEATHER_BOOTS, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}
	if ( keystatus[SDLK_8] )
	{
		keystatus[SDLK_8] = 0;
		if ( myStats->gloves )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->gloves->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->gloves->type = (ItemType)type;
					if ( items[myStats->gloves->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_GLOVES )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->gloves->type;
					type++;
					if ( type >= NUMITEMS )
					{
						if ( myStats->gloves->node )
						{
							list_RemoveNode(myStats->gloves->node);
						}
						else
						{
							free(myStats->gloves);
						}
						myStats->gloves = nullptr;
						break;
					}
					myStats->gloves->type = (ItemType)type;
					if ( items[myStats->gloves->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_GLOVES )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->gloves = newItem(GLOVES, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}
	if ( keystatus[SDLK_2] )
	{
		keystatus[SDLK_2] = 0;
		if ( myStats->helmet )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->helmet->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->helmet->type = (ItemType)type;
					if ( items[myStats->helmet->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_HELM )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->helmet->type;
					type++;
					if ( type >= NUMITEMS )
					{
						type = 0;
					}
					myStats->helmet->type = (ItemType)type;
					if ( items[myStats->helmet->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_HELM )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->helmet = newItem(LEATHER_HELM, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}
	if ( keystatus[SDLK_4] )
	{
		keystatus[SDLK_4] = 0;
		if ( myStats->breastplate )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->breastplate->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->breastplate->type = (ItemType)type;
					if ( items[myStats->breastplate->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_BREASTPLATE )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->breastplate->type;
					type++;
					if ( type >= NUMITEMS )
					{
						if ( myStats->breastplate->node )
						{
							list_RemoveNode(myStats->breastplate->node);
						}
						else
						{
							free(myStats->breastplate);
						}
						myStats->breastplate = nullptr;
						break;
					}
					myStats->breastplate->type = (ItemType)type;
					if ( items[myStats->breastplate->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_BREASTPLATE )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->breastplate = newItem(LEATHER_BREASTPIECE, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}
	if ( keystatus[SDLK_1] )
	{
		keystatus[SDLK_1] = 0;
		if ( myStats->mask )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->mask->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->mask->type = (ItemType)type;
					if ( items[myStats->mask->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_MASK )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->mask->type;
					type++;
					if ( type >= NUMITEMS )
					{
						type = 0;
					}
					myStats->mask->type = (ItemType)type;
					if ( items[myStats->mask->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_MASK )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->mask = newItem(GEM_GLASS, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}

	if ( keystatus[SDLK_MINUS] )
	{
		keystatus[SDLK_MINUS] = 0;
		if ( myStats->cloak )
		{
			if ( keystatus[SDLK_LSHIFT] )
			{
				while ( true )
				{
					int type = myStats->cloak->type;
					type--;
					if ( type < 0 )
					{
						type = NUMITEMS - 1;
					}
					myStats->cloak->type = (ItemType)type;
					if ( items[myStats->cloak->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_CLOAK )
					{
						break;
					}
				}
			}
			else
			{
				while ( true )
				{
					int type = myStats->cloak->type;
					type++;
					if ( type >= NUMITEMS )
					{
						type = 0;
					}
					myStats->cloak->type = (ItemType)type;
					if ( items[myStats->cloak->type].item_slot == ItemEquippableSlot::EQUIPPABLE_IN_SLOT_CLOAK )
					{
						break;
					}
				}
			}
		}
		else
		{
			myStats->cloak = newItem(CLOAK, EXCELLENT, 0, 1, 0, true, nullptr);
		}
	}

#endif	
	return true;
}

