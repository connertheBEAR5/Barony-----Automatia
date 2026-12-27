/*-------------------------------------------------------------------------------

	BARONY
	File: buttons.cpp
	Desc: contains code for all buttons in the editor

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "editor.hpp"
#include "editor_stair_properties.hpp"
#include "entity.hpp"
#include "files.hpp"
#include "player.hpp"
#include "light.hpp"
#include <sys/stat.h>
#include <cerrno>
#include <fstream>
#include <dirent.h>
#include <algorithm>
#include <vector>
#include <string>
#include <cctype>
#include <array>
#include <unordered_map>
#include <sstream>
#include <limits>
#include <cstdlib>
#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>
button_t* butX;
button_t* but_;
button_t* butTilePalette;
button_t* butSprite;
button_t* butPencil;
button_t* butPoint;
button_t* butBrush;
button_t* butSelect;
button_t* butFill;
button_t* butFile;
button_t* butNew;
button_t* butOpen;
button_t* butDir;
button_t* butSave;
button_t* butSaveAs;
button_t* butExit;
button_t* butEdit;
button_t* butCut;
button_t* butCopy;
button_t* butPaste;
button_t* butDelete;
button_t* butSelectAll;
button_t* butUndo;
button_t* butRedo;
button_t* butView;
button_t* butToolbox;
button_t* butStatusBar;
button_t* butAllLayers;
button_t* butHoverText;
button_t* butViewSprites;
button_t* butGrid;
button_t* but3DMode;
button_t* but3DModels;
button_t* butMap;
button_t* butAttributes;
button_t* butClearMap;
button_t* butDialogue;
button_t* butDialogueEditor;
button_t* butScripts;
button_t* butTextSourceScriptTester;
button_t* butHelp;
button_t* butAbout;
button_t* butEditorControls;
button_t* butMonsterHelm;
button_t* butMonsterWeapon;
button_t* butMonsterShield;
button_t* butMonsterArmor;
button_t* butMonsterRing;
button_t* butMonsterAmulet;
button_t* butMonsterBoots;
button_t* butMonsterGloves;
button_t* butMonsterItem1;
button_t* butMonsterItem2;
button_t* butMonsterItem3;
button_t* butMonsterItem4;
button_t* butMonsterItem5;
button_t* butMonsterItem6;
/*
 * Authored squad fields use serialized Stat::MISC_FLAGS slots.
 * Keep these indexes aligned with actmonster.cpp.
 */
static constexpr int STAT_FLAG_AUTHORED_SQUAD_ID = 12;
static constexpr int STAT_FLAG_AUTHORED_SQUAD_OPTIONS = 13;
static constexpr int STAT_FLAG_AUTHORED_ELITE_PRESET = 14;
static constexpr int STAT_FLAG_AUTHORED_SQUAD_DEFEAT_ID = 15;

button_t* butMonsterInventoryPrev;
button_t* butMonsterInventoryNext;
button_t* butMonsterInventoryAddSlot;
button_t* butMonsterInventoryRemoveSlot;
button_t* butMonsterInventorySaveTemplate;
button_t* butMonsterInventoryLoadTemplate;
button_t* butMonsterEquipmentSaveTemplate;
button_t* butMonsterEquipmentLoadTemplate;
button_t* butMonsterEffectsOpenButton;
button_t* monsterEffectButtons[8][7] = {};
button_t* monsterEffectsAddButton;
button_t* monsterEffectsToggleButton;
button_t* monsterEffectsDoneButton;
int monsterInventoryPage = 0;
static bool monsterInventoryRemoveConfirm = false;
static constexpr int MONSTER_INVENTORY_ACTIVE_COUNT_MISC_INDEX = 31;

static int getMonsterInventoryActiveCount(Stat* stats)
{
    if ( stats == nullptr )
    {
        return 6;
    }

    int& storedCount = stats->MISC_FLAGS[MONSTER_INVENTORY_ACTIVE_COUNT_MISC_INDEX];
    if ( storedCount < 1 || storedCount > ITEM_SLOT_INVENTORY_COUNT )
    {
        int highestUsedSlot = 6;
        for ( int slot = 0; slot < ITEM_SLOT_INVENTORY_COUNT; ++slot )
        {
            const int itemIndex = 10 + slot;
            if ( stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] != 0 )
            {
                highestUsedSlot = slot + 1;
            }
        }
        storedCount = std::max(6, highestUsedSlot);
    }
    return storedCount;
}

static const char* MONSTER_INVENTORY_TEMPLATE_DIRECTORY = "inventory_templates";
static const char* MONSTER_INVENTORY_TEMPLATE_SUBDIRECTORY = "inventory_templates/inventory";
static const char* MONSTER_EQUIPMENT_TEMPLATE_SUBDIRECTORY = "inventory_templates/equipment";

enum class MonsterTemplateType
{
    Inventory,
    Equipment
};

static MonsterTemplateType monsterTemplateType = MonsterTemplateType::Inventory;
static std::vector<std::string> monsterTemplateFiles;
static int monsterTemplateSelected = -1;
static int monsterTemplateScroll = 0;
static char monsterTemplateName[64] = "";
static char monsterTemplateStatus[128] = "";
static std::string monsterTemplateOverwriteConfirmFile;
static std::string monsterTemplateDeleteConfirmFile;
static button_t* monsterTemplateRows[8] = {};
static button_t* monsterTemplateSaveNewButton = nullptr;
static button_t* monsterTemplateOverwriteButton = nullptr;
static button_t* monsterTemplateLoadButton = nullptr;
static button_t* monsterTemplateDeleteButton = nullptr;
static button_t* monsterTemplateCloseButton = nullptr;
static button_t* monsterTemplatePrevButton = nullptr;
static button_t* monsterTemplateNextButton = nullptr;

struct SAMCatalogItem
{
    Sint32 runtimeID = -1;
    std::string stableID;
    std::string modNamespace;
    std::string name;
    std::string nameUnidentified;
    std::string description;
    std::string category;
    std::string slot;
};

struct SAMItemCatalog
{
    bool loaded = false;
    int schemaVersion = 0;
    std::string fingerprint;
    Sint32 vanillaItemCount = 0;
    Sint32 totalItemSlots = 0;
    Sint32 runtimeBase = 0;
    Sint32 runtimeLimit = 0;
    std::unordered_map<std::string, SAMCatalogItem> byStableID;
    std::unordered_map<Sint32, std::string> stableIDByRuntimeID;
    std::vector<std::string> orderedStableIDs;
};

static SAMItemCatalog samItemCatalog;
static std::string samItemCatalogPath;

static std::string getSAMItemCatalogPath()
{
    const char* home = std::getenv("HOME");
    std::string homePath;
    if ( home == nullptr || home[0] == '\0' )
    {
        homePath = ".barony/sam_item_catalog.json";
    }
    else
    {
        homePath = std::string(home) + "/.barony/sam_item_catalog.json";
    }

    // The game exports the catalog to outputdir. On Windows this is the
    // process working directory, which is also where the Steam-launched
    // editor looks for its dialogue files. Preserve the per-user location
    // when present, but fall back to the runtime export location.
    std::ifstream homeCatalog(homePath);
    if ( homeCatalog.is_open() )
    {
        return homePath;
    }

    std::string outputPath = outputdir[0] ? outputdir : ".";
    if ( outputPath.back() != '/' && outputPath.back() != '\\' )
    {
        outputPath += "/";
    }
    outputPath += "sam_item_catalog.json";
    std::ifstream outputCatalog(outputPath);
    if ( outputCatalog.is_open() )
    {
        return outputPath;
    }
    return homePath;
}

static bool readCatalogInt(const rapidjson::Value& object, const char* name, Sint32& value)
{
    if ( !object.HasMember(name) || !object[name].IsInt64() )
    {
        return false;
    }
    const int64_t parsed = object[name].GetInt64();
    if ( parsed < std::numeric_limits<Sint32>::min()
        || parsed > std::numeric_limits<Sint32>::max() )
    {
        return false;
    }
    value = static_cast<Sint32>(parsed);
    return true;
}

static bool loadSAMItemCatalog()
{
    SAMItemCatalog loadedCatalog;
    samItemCatalogPath = getSAMItemCatalogPath();

    std::ifstream input(samItemCatalogPath);
    if ( !input.is_open() )
    {
        samItemCatalog = loadedCatalog;
        return false;
    }

    const std::string jsonText((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    rapidjson::Document document;
    document.Parse(jsonText.c_str());
    if ( document.HasParseError() || !document.IsObject()
        || !document.HasMember("schema_version") || !document["schema_version"].IsInt()
        || document["schema_version"].GetInt() != 1
        || !document.HasMember("items") || !document["items"].IsArray() )
    {
        samItemCatalog = loadedCatalog;
        return false;
    }

    loadedCatalog.schemaVersion = 1;
    if ( document.HasMember("fingerprint") && document["fingerprint"].IsString() )
    {
        loadedCatalog.fingerprint = document["fingerprint"].GetString();
    }
    readCatalogInt(document, "vanilla_item_count", loadedCatalog.vanillaItemCount);
    readCatalogInt(document, "total_item_slots", loadedCatalog.totalItemSlots);
    readCatalogInt(document, "runtime_base", loadedCatalog.runtimeBase);
    readCatalogInt(document, "runtime_limit", loadedCatalog.runtimeLimit);

    for ( const auto& value : document["items"].GetArray() )
    {
        if ( !value.IsObject()
            || !value.HasMember("runtime_id") || !value["runtime_id"].IsInt64()
            || !value.HasMember("stable_id") || !value["stable_id"].IsString() )
        {
            continue;
        }
        const int64_t runtimeID64 = value["runtime_id"].GetInt64();
        if ( runtimeID64 < 0 || runtimeID64 > std::numeric_limits<Sint32>::max() )
        {
            continue;
        }

        SAMCatalogItem item;
        item.runtimeID = static_cast<Sint32>(runtimeID64);
        item.stableID = value["stable_id"].GetString();
        if ( item.stableID.empty() )
        {
            continue;
        }
        if ( value.HasMember("mod_namespace") && value["mod_namespace"].IsString() ) item.modNamespace = value["mod_namespace"].GetString();
        if ( value.HasMember("name") && value["name"].IsString() ) item.name = value["name"].GetString();
        if ( value.HasMember("name_unidentified") && value["name_unidentified"].IsString() ) item.nameUnidentified = value["name_unidentified"].GetString();
        if ( value.HasMember("description") && value["description"].IsString() ) item.description = value["description"].GetString();
        if ( value.HasMember("category") && value["category"].IsString() ) item.category = value["category"].GetString();
        if ( value.HasMember("slot") && value["slot"].IsString() ) item.slot = value["slot"].GetString();

        if ( loadedCatalog.byStableID.find(item.stableID)
            == loadedCatalog.byStableID.end() )
        {
            loadedCatalog.orderedStableIDs.push_back(item.stableID);
        }
        loadedCatalog.stableIDByRuntimeID[item.runtimeID] = item.stableID;
        loadedCatalog.byStableID[item.stableID] = item;
    }

    std::sort(loadedCatalog.orderedStableIDs.begin(),
        loadedCatalog.orderedStableIDs.end());

    loadedCatalog.loaded = true;
    samItemCatalog = std::move(loadedCatalog);
    return true;
}

static void ensureSAMItemCatalogLoaded()
{
    if ( !samItemCatalog.loaded )
    {
        loadSAMItemCatalog();
    }
}

static const SAMCatalogItem* findSAMCatalogItemByStableID(const std::string& stableID)
{
    if ( stableID.empty() ) return nullptr;
    ensureSAMItemCatalogLoaded();
    const auto found = samItemCatalog.byStableID.find(stableID);
    return found == samItemCatalog.byStableID.end() ? nullptr : &found->second;
}

static const SAMCatalogItem* findSAMCatalogItemByRuntimeID(const Sint32 runtimeID)
{
    ensureSAMItemCatalogLoaded();
    const auto stableFound = samItemCatalog.stableIDByRuntimeID.find(runtimeID);
    if ( stableFound == samItemCatalog.stableIDByRuntimeID.end() ) return nullptr;
    const auto itemFound = samItemCatalog.byStableID.find(stableFound->second);
    return itemFound == samItemCatalog.byStableID.end() ? nullptr : &itemFound->second;
}

static void resolveTemplateCustomItem(Sint32& runtimeID, std::string& stableID)
{
    if ( !stableID.empty() )
    {
        if ( const SAMCatalogItem* item = findSAMCatalogItemByStableID(stableID) )
        {
            runtimeID = item->runtimeID + EDITOR_ITEM_ID_OFFSET;
        }
        return;
    }

    const Sint32 decodedRuntimeID = runtimeID >= EDITOR_ITEM_ID_OFFSET
        ? runtimeID - EDITOR_ITEM_ID_OFFSET : -1;
    if ( const SAMCatalogItem* item =
        findSAMCatalogItemByRuntimeID(decodedRuntimeID) )
    {
        stableID = item->stableID;
    }
}

bool editorDescribeSAMItem(Sint32 runtimeID, const char* stableIDText,
    char* nameOut, size_t nameOutSize, char* detailOut, size_t detailOutSize)
{
    if ( nameOut != nullptr && nameOutSize > 0 ) nameOut[0] = '\0';
    if ( detailOut != nullptr && detailOutSize > 0 ) detailOut[0] = '\0';

    const std::string stableID = stableIDText == nullptr ? "" : stableIDText;
    const SAMCatalogItem* item = nullptr;
    if ( !stableID.empty() )
    {
        item = findSAMCatalogItemByStableID(stableID);
    }
    else
    {
        item = findSAMCatalogItemByRuntimeID(runtimeID);
        if ( item == nullptr && runtimeID >= EDITOR_ITEM_ID_OFFSET )
        {
            item = findSAMCatalogItemByRuntimeID(
                runtimeID - EDITOR_ITEM_ID_OFFSET);
        }
    }

    if ( item != nullptr )
    {
        if ( nameOut != nullptr && nameOutSize > 0 )
        {
            snprintf(nameOut, nameOutSize, "%s", item->name.empty() ? "S.A.M custom item" : item->name.c_str());
        }
        if ( detailOut != nullptr && detailOutSize > 0 )
        {
            snprintf(detailOut, detailOutSize, "%s  Runtime ID: %d", item->stableID.c_str(), item->runtimeID);
        }
        return true;
    }

    if ( !stableID.empty() )
    {
        if ( nameOut != nullptr && nameOutSize > 0 ) snprintf(nameOut, nameOutSize, "Missing custom item");
        if ( detailOut != nullptr && detailOutSize > 0 ) snprintf(detailOut, detailOutSize, "%s  Last runtime ID: %d", stableID.c_str(), runtimeID);
        return true;
    }

    ensureSAMItemCatalogLoaded();
    if ( runtimeID >= 0 && ((samItemCatalog.runtimeLimit > samItemCatalog.runtimeBase
            && runtimeID >= samItemCatalog.runtimeBase && runtimeID < samItemCatalog.runtimeLimit)
        || runtimeID >= NUMITEMS) )
    {
        if ( nameOut != nullptr && nameOutSize > 0 ) snprintf(nameOut, nameOutSize, "Unknown custom item ID %d", runtimeID);
        return true;
    }
    return false;
}

const char* editorGetMonsterSlotStableID(Stat* stats, int itemSlot)
{
    static const char* empty = "";
    if ( stats == nullptr ) return empty;
	if ( itemSlot >= 0
		&& itemSlot < static_cast<int>(stats->EDITOR_ITEM_STABLE_IDS.size()) )
	{
		return stats->EDITOR_ITEM_STABLE_IDS[itemSlot].c_str();
	}
    return empty;
}

static const char* editorGetSAMItemStableIDForRuntimeID(
	const Sint32 runtimeID)
{
	static const char* empty = "";
	const SAMCatalogItem* item = findSAMCatalogItemByRuntimeID(runtimeID);
	return item ? item->stableID.c_str() : empty;
}

const char* editorGetSAMItemStableIDForEditorValue(
	const Sint32 editorItemValue)
{
	return editorItemValue >= EDITOR_ITEM_ID_OFFSET
		? editorGetSAMItemStableIDForRuntimeID(
			editorItemValue - EDITOR_ITEM_ID_OFFSET)
		: "";
}

Sint32 editorResolveSAMItemStableIDToEditorValue(const char* stableID,
	const Sint32 fallbackEditorValue)
{
	const SAMCatalogItem* item = findSAMCatalogItemByStableID(
		stableID ? stableID : "");
	return item ? item->runtimeID + EDITOR_ITEM_ID_OFFSET
		: fallbackEditorValue;
}

static Sint32 editorItemPropertyValueForStoredValue(
	const Sint32 editorItemValue, const std::string& stableID)
{
	if ( !stableID.empty() )
	{
		if ( const SAMCatalogItem* item = findSAMCatalogItemByStableID(stableID) )
		{
			return item->runtimeID;
		}
		return editorItemValue >= EDITOR_ITEM_ID_OFFSET
			? editorItemValue - EDITOR_ITEM_ID_OFFSET : editorItemValue;
	}
	if ( editorItemValue >= EDITOR_ITEM_ID_OFFSET )
	{
		if ( const SAMCatalogItem* item = findSAMCatalogItemByRuntimeID(
			editorItemValue - EDITOR_ITEM_ID_OFFSET) )
		{
			return item->runtimeID;
		}
	}
	return editorItemValue;
}

bool editorSAMItemPropertyValueIsValid(const Sint32 propertyValue,
	const Sint32 previousEditorValue, const char* stableIDText)
{
	const std::string stableID = stableIDText ? stableIDText : "";
	if ( !stableID.empty()
		&& !findSAMCatalogItemByStableID(stableID)
		&& propertyValue == editorItemPropertyValueForStoredValue(
			previousEditorValue, stableID) )
	{
		return true;
	}
	return findSAMCatalogItemByRuntimeID(propertyValue) != nullptr;
}

bool editorSAMItemStableIDIsAvailable(const char* stableID)
{
	return findSAMCatalogItemByStableID(stableID ? stableID : "") != nullptr;
}

int editorSAMItemCatalogCount()
{
	ensureSAMItemCatalogLoaded();
	return static_cast<int>(samItemCatalog.orderedStableIDs.size());
}

const char* editorSAMItemCatalogStableIDAt(const int index)
{
	static const char* empty = "";
	ensureSAMItemCatalogLoaded();
	if ( index < 0
		|| index >= static_cast<int>(samItemCatalog.orderedStableIDs.size()) )
	{
		return empty;
	}
	return samItemCatalog.orderedStableIDs[index].c_str();
}

const char* editorSAMItemCatalogNameAt(const int index)
{
	static const char* empty = "";
	const char* stableID = editorSAMItemCatalogStableIDAt(index);
	const SAMCatalogItem* item = findSAMCatalogItemByStableID(stableID);
	return item ? item->name.c_str() : empty;
}

static Sint32 commitEditorItemPropertyValue(const Sint32 propertyValue,
	const Sint32 previousEditorValue, std::string& stableID)
{
	if ( !stableID.empty() && !findSAMCatalogItemByStableID(stableID)
		&& propertyValue == editorItemPropertyValueForStoredValue(
			previousEditorValue, stableID) )
	{
		return previousEditorValue;
	}
	if ( const SAMCatalogItem* item = findSAMCatalogItemByRuntimeID(propertyValue) )
	{
		stableID = item->stableID;
		return item->runtimeID + EDITOR_ITEM_ID_OFFSET;
	}
	stableID.clear();
	return propertyValue;
}

static Sint32 parseNonnegativeRuntimeItemID(const char* text)
{
    if ( text == nullptr || text[0] == '\0' )
    {
        return 0;
    }

    char* end = nullptr;
    errno = 0;
    const long long parsed = std::strtoll(text, &end, 10);
    if ( end == text || errno == ERANGE || parsed < 0 )
    {
        return 0;
    }
    if ( parsed > std::numeric_limits<Sint32>::max() )
    {
        return std::numeric_limits<Sint32>::max();
    }
    return static_cast<Sint32>(parsed);
}

static bool ensureDirectory(const char* path)
{
    if ( mkdir(path, 0755) == 0 )
    {
        return true;
    }
    return errno == EEXIST;
}

static bool ensureMonsterInventoryTemplateDirectory()
{
    return ensureDirectory(MONSTER_INVENTORY_TEMPLATE_DIRECTORY)
        && ensureDirectory(MONSTER_INVENTORY_TEMPLATE_SUBDIRECTORY)
        && ensureDirectory(MONSTER_EQUIPMENT_TEMPLATE_SUBDIRECTORY);
}

static std::string sanitizeMonsterTemplateName(const char* text)
{
    std::string result;
    if ( text != nullptr )
    {
        for ( const unsigned char ch : std::string(text) )
        {
            if ( std::isalnum(ch) || ch == '-' || ch == '_' || ch == ' ' )
            {
                result.push_back(ch == ' ' ? '_' : static_cast<char>(ch));
            }
        }
    }
    while ( !result.empty() && result.front() == '_' )
    {
        result.erase(result.begin());
    }
    while ( !result.empty() && result.back() == '_' )
    {
        result.pop_back();
    }
    if ( result.size() > 48 )
    {
        result.resize(48);
    }
    return result;
}

static const char* getMonsterTemplateDirectory()
{
    return monsterTemplateType == MonsterTemplateType::Inventory
        ? MONSTER_INVENTORY_TEMPLATE_SUBDIRECTORY
        : MONSTER_EQUIPMENT_TEMPLATE_SUBDIRECTORY;
}

static std::string getMonsterTemplatePath(const std::string& filename)
{
    return std::string(getMonsterTemplateDirectory()) + "/" + filename;
}


static int clampMonsterTemplateProperty(const int property, const int value)
{
    switch ( property )
    {
        case 0: // item_id
            return std::max(0, value);
        case 1: // status
            return std::max(0, std::min(5, value));
        case 2: // beatitude
            return std::max(-9, std::min(9, value));
        case 3: // quantity
            return std::max(0, std::min(99, value));
        case 4: // identified
            return std::max(0, std::min(2, value));
        case 5: // chance
            return std::max(0, std::min(100, value));
        case 6: // category
            return std::max(0, std::min(16, value));
        default:
            return 0;
    }
}

static bool monsterTemplateVersionSupported(const rapidjson::Document& document)
{
    if ( !document.HasMember("version") )
    {
        return true;
    }
    return document["version"].IsInt()
        && document["version"].GetInt() >= 1
        && document["version"].GetInt() <= 1;
}

static bool saveMonsterInventoryTemplate(Stat* stats, const std::string& path)
{
    if ( stats == nullptr || !ensureMonsterInventoryTemplateDirectory() )
    {
        return false;
    }

    rapidjson::Document document;
    document.SetObject();
    auto& allocator = document.GetAllocator();
    document.AddMember("format", "barony_monster_inventory_template", allocator);
    document.AddMember("version", 1, allocator);
    ensureSAMItemCatalogLoaded();
    if ( !samItemCatalog.fingerprint.empty() )
    {
        rapidjson::Value fingerprint;
        fingerprint.SetString(samItemCatalog.fingerprint.c_str(), static_cast<rapidjson::SizeType>(samItemCatalog.fingerprint.size()), allocator);
        document.AddMember("sam_catalog_fingerprint", fingerprint, allocator);
    }
    document.AddMember("include_equipment", false, allocator);

    const int activeCount = getMonsterInventoryActiveCount(stats);
    document.AddMember("active_slots", activeCount, allocator);

    rapidjson::Value slots(rapidjson::kArrayType);
    for ( int slot = 0; slot < activeCount; ++slot )
    {
        const int itemIndex = 10 + slot;
        rapidjson::Value slotObject(rapidjson::kObjectType);
        slotObject.AddMember("slot", slot + 1, allocator);
        Sint32 savedRuntimeID = stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + 0];
		std::string& stableIDText = stats->EDITOR_ITEM_STABLE_IDS[itemIndex];
		resolveTemplateCustomItem(savedRuntimeID, stableIDText);
        slotObject.AddMember("item_id", savedRuntimeID, allocator);
		if ( !stableIDText.empty() )
        {
            rapidjson::Value stableID;
            stableID.SetString(
				stableIDText.c_str(),
				static_cast<rapidjson::SizeType>(stableIDText.size()),
                allocator
            );
            slotObject.AddMember("stable_id", stableID, allocator);
        }
        slotObject.AddMember("status", stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + 1], allocator);
        slotObject.AddMember("beatitude", stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + 2], allocator);
        slotObject.AddMember("quantity", stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + 3], allocator);
        slotObject.AddMember("identified", stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + 4], allocator);
        slotObject.AddMember("chance", stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + 5], allocator);
        slotObject.AddMember("category", stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + 6], allocator);
        slots.PushBack(slotObject, allocator);
    }
    document.AddMember("inventory", slots, allocator);

    rapidjson::StringBuffer buffer;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
    document.Accept(writer);

    std::ofstream output(path, std::ios::out | std::ios::trunc);
    if ( !output.is_open() )
    {
        return false;
    }
    output << buffer.GetString() << '\n';
    return output.good();
}

static bool loadMonsterInventoryTemplate(Stat* stats, const std::string& path)
{
    if ( stats == nullptr )
    {
        return false;
    }

    std::ifstream input(path);
    if ( !input.is_open() )
    {
        return false;
    }
    const std::string jsonText((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());

    rapidjson::Document document;
    document.Parse(jsonText.c_str());
    if ( document.HasParseError() || !document.IsObject() )
    {
        return false;
    }
    if ( !monsterTemplateVersionSupported(document) )
    {
        return false;
    }
    if ( !document.HasMember("format") || !document["format"].IsString()
        || strcmp(document["format"].GetString(), "barony_monster_inventory_template") != 0 )
    {
        return false;
    }
    if ( !document.HasMember("inventory") || !document["inventory"].IsArray() )
    {
        return false;
    }

    int activeCount = 6;
    if ( document.HasMember("active_slots") && document["active_slots"].IsInt() )
    {
        activeCount = std::max(1, std::min(ITEM_SLOT_INVENTORY_COUNT, document["active_slots"].GetInt()));
    }

	for ( int slot = 0; slot < ITEM_SLOT_INVENTORY_COUNT; ++slot )
    {
		stats->EDITOR_ITEM_STABLE_IDS[10 + slot].clear();
    }

    for ( int slot = 0; slot < ITEM_SLOT_INVENTORY_COUNT; ++slot )
    {
        const int itemIndex = 10 + slot;
        for ( int property = 0; property < ITEM_SLOT_NUMPROPERTIES; ++property )
        {
            stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + property] = 0;
        }
    }

    const char* propertyNames[ITEM_SLOT_NUMPROPERTIES] =
    {
        "item_id", "status", "beatitude", "quantity", "identified", "chance", "category"
    };
    for ( const auto& slotObject : document["inventory"].GetArray() )
    {
        if ( !slotObject.IsObject() || !slotObject.HasMember("slot") || !slotObject["slot"].IsInt() )
        {
            continue;
        }
        const int slot = slotObject["slot"].GetInt() - 1;
        if ( slot < 0 || slot >= ITEM_SLOT_INVENTORY_COUNT )
        {
            continue;
        }
        const int itemIndex = 10 + slot;
        if ( slotObject.HasMember("stable_id") && slotObject["stable_id"].IsString() )
        {
			stats->EDITOR_ITEM_STABLE_IDS[itemIndex] = slotObject["stable_id"].GetString();
        }
        for ( int property = 0; property < ITEM_SLOT_NUMPROPERTIES; ++property )
        {
            if ( slotObject.HasMember(propertyNames[property]) && slotObject[propertyNames[property]].IsInt() )
            {
                stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + property] =
                    clampMonsterTemplateProperty(property, slotObject[propertyNames[property]].GetInt());
            }
        }
		resolveTemplateCustomItem(
            stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES],
			stats->EDITOR_ITEM_STABLE_IDS[itemIndex]
        );
    }

    stats->MISC_FLAGS[MONSTER_INVENTORY_ACTIVE_COUNT_MISC_INDEX] = activeCount;
    monsterInventoryPage = 0;
    monsterInventoryRemoveConfirm = false;
    return true;
}


static bool saveMonsterEquipmentTemplate(Stat* stats, const std::string& path)
{
    if ( stats == nullptr || !ensureMonsterInventoryTemplateDirectory() )
    {
        return false;
    }

    rapidjson::Document document;
    document.SetObject();
    auto& allocator = document.GetAllocator();
    document.AddMember("format", "barony_monster_equipment_template", allocator);
    document.AddMember("version", 1, allocator);
    ensureSAMItemCatalogLoaded();
    if ( !samItemCatalog.fingerprint.empty() )
    {
        rapidjson::Value fingerprint;
        fingerprint.SetString(samItemCatalog.fingerprint.c_str(), static_cast<rapidjson::SizeType>(samItemCatalog.fingerprint.size()), allocator);
        document.AddMember("sam_catalog_fingerprint", fingerprint, allocator);
    }

    rapidjson::Value slots(rapidjson::kArrayType);
    for ( int slot = 0; slot < 10; ++slot )
    {
        rapidjson::Value slotObject(rapidjson::kObjectType);
        slotObject.AddMember("slot", slot, allocator);
        Sint32 savedRuntimeID = stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + 0];
		std::string& stableIDText = stats->EDITOR_ITEM_STABLE_IDS[slot];
		resolveTemplateCustomItem(savedRuntimeID, stableIDText);
        slotObject.AddMember("item_id", savedRuntimeID, allocator);
		if ( !stableIDText.empty() )
        {
            rapidjson::Value stableID;
            stableID.SetString(
				stableIDText.c_str(),
				static_cast<rapidjson::SizeType>(stableIDText.size()),
                allocator
            );
            slotObject.AddMember("stable_id", stableID, allocator);
        }
        slotObject.AddMember("status", stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + 1], allocator);
        slotObject.AddMember("beatitude", stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + 2], allocator);
        slotObject.AddMember("quantity", stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + 3], allocator);
        slotObject.AddMember("identified", stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + 4], allocator);
        slotObject.AddMember("chance", stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + 5], allocator);
        slotObject.AddMember("category", stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + 6], allocator);
        slots.PushBack(slotObject, allocator);
    }
    document.AddMember("equipment", slots, allocator);

    rapidjson::StringBuffer buffer;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
    document.Accept(writer);

    std::ofstream output(path, std::ios::out | std::ios::trunc);
    if ( !output.is_open() )
    {
        return false;
    }
    output << buffer.GetString() << '\n';
    return output.good();
}

static bool loadMonsterEquipmentTemplate(Stat* stats, const std::string& path)
{
    if ( stats == nullptr )
    {
        return false;
    }

    std::ifstream input(path);
    if ( !input.is_open() )
    {
        return false;
    }
    const std::string jsonText((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());

    rapidjson::Document document;
    document.Parse(jsonText.c_str());
    if ( document.HasParseError() || !document.IsObject() )
    {
        return false;
    }
    if ( !monsterTemplateVersionSupported(document) )
    {
        return false;
    }
    if ( !document.HasMember("format") || !document["format"].IsString()
        || strcmp(document["format"].GetString(), "barony_monster_equipment_template") != 0 )
    {
        return false;
    }
    if ( !document.HasMember("equipment") || !document["equipment"].IsArray() )
    {
        return false;
    }

    int loadedItems[10][ITEM_SLOT_NUMPROPERTIES] = {};
	for ( int slot = 0; slot < 10; ++slot )
    {
		stats->EDITOR_ITEM_STABLE_IDS[slot].clear();
    }
    const char* propertyNames[ITEM_SLOT_NUMPROPERTIES] =
    {
        "item_id", "status", "beatitude", "quantity", "identified", "chance", "category"
    };

    for ( const auto& slotObject : document["equipment"].GetArray() )
    {
        if ( !slotObject.IsObject() || !slotObject.HasMember("slot") || !slotObject["slot"].IsInt() )
        {
            continue;
        }
        const int slot = slotObject["slot"].GetInt();
        if ( slot < 0 || slot >= 10 )
        {
            continue;
        }
        if ( slotObject.HasMember("stable_id") && slotObject["stable_id"].IsString() )
        {
			stats->EDITOR_ITEM_STABLE_IDS[slot] = slotObject["stable_id"].GetString();
        }
        for ( int property = 0; property < ITEM_SLOT_NUMPROPERTIES; ++property )
        {
            if ( slotObject.HasMember(propertyNames[property]) && slotObject[propertyNames[property]].IsInt() )
            {
                loadedItems[slot][property] =
                    clampMonsterTemplateProperty(property, slotObject[propertyNames[property]].GetInt());
            }
        }
		resolveTemplateCustomItem(loadedItems[slot][0],
			stats->EDITOR_ITEM_STABLE_IDS[slot]);
    }

    for ( int slot = 0; slot < 10; ++slot )
    {
        for ( int property = 0; property < ITEM_SLOT_NUMPROPERTIES; ++property )
        {
            stats->EDITOR_ITEMS[slot * ITEM_SLOT_NUMPROPERTIES + property] = loadedItems[slot][property];
        }
    }
    return true;
}

bool monsterEffectsShowAll = false;
char monsterEffectSearchText[64] = "";
char monsterEffectIdText[8] = "6";
int monsterEffectSelectedId = EFF_BLIND;
button_t* monsterEffectsPrevSelectButton = nullptr;
button_t* monsterEffectsNextSelectButton = nullptr;
button_t* butMonsterCloak;
button_t* butMonsterMask;
button_t* butMonsterOK;
button_t* butMonsterX;
button_t* butMonsterCancel;
button_t* butMonsterItemOK;
button_t* butMonsterItemX;
button_t* butMonsterItemCancel;
button_t* butItemOK;
button_t* butItemCancel;
button_t* butItemX;

bool exitFromItemWindow = false;

extern char mapFogEnabledText[4];
extern char mapFogDistanceText[8];
extern char mapFogDensityText[4];
extern char mapFogRedText[4];
extern char mapFogGreenText[4];
extern char mapFogBlueText[4];
extern char mapAmbientLightEnabledText[4];
extern char mapAmbientLightRedText[4];
extern char mapAmbientLightGreenText[4];
extern char mapAmbientLightBlueText[4];
extern char mapAmbienceEnabledText[4];
extern char mapAmbienceResourceText[256];
extern char mapAmbienceVolumeText[4];
extern char mapAmbienceLoopText[4];
extern char mapAmbienceFadeInText[6];
extern char mapAmbienceFadeOutText[6];

static constexpr Uint8 MAP_FOG_STORAGE_MARKER = 0xA5;

static void loadMapAmbienceEditorFields()
{
	strcpy(mapAmbienceEnabledText, map.ambience.enabled ? "[x]" : "[ ]");
	strcpy(mapAmbienceLoopText, map.ambience.loop ? "[x]" : "[ ]");
	snprintf(mapAmbienceResourceText, sizeof(mapAmbienceResourceText), "%s",
		map.ambience.resource);
	snprintf(mapAmbienceVolumeText, sizeof(mapAmbienceVolumeText), "%u",
		static_cast<unsigned>(map.ambience.volume));
	snprintf(mapAmbienceFadeInText, sizeof(mapAmbienceFadeInText), "%u",
		static_cast<unsigned>(map.ambience.fadeInMilliseconds));
	snprintf(mapAmbienceFadeOutText, sizeof(mapAmbienceFadeOutText), "%u",
		static_cast<unsigned>(map.ambience.fadeOutMilliseconds));
}

static void loadMapAmbientLightEditorFields()
{
	strcpy(mapAmbientLightEnabledText, map.ambientLight.enabled ? "[x]" : "[ ]");
	snprintf(mapAmbientLightRedText, sizeof(mapAmbientLightRedText), "%u",
		static_cast<unsigned>(map.ambientLight.red));
	snprintf(mapAmbientLightGreenText, sizeof(mapAmbientLightGreenText), "%u",
		static_cast<unsigned>(map.ambientLight.green));
	snprintf(mapAmbientLightBlueText, sizeof(mapAmbientLightBlueText), "%u",
		static_cast<unsigned>(map.ambientLight.blue));
}

static void saveMapAmbientLightEditorFields()
{
	map.ambientLight.enabled = !strncmp(mapAmbientLightEnabledText, "[x]", 3);
	map.ambientLight.red = static_cast<Uint8>(std::clamp(atoi(mapAmbientLightRedText), 0, 255));
	map.ambientLight.green = static_cast<Uint8>(std::clamp(atoi(mapAmbientLightGreenText), 0, 255));
	map.ambientLight.blue = static_cast<Uint8>(std::clamp(atoi(mapAmbientLightBlueText), 0, 255));
}

static void saveMapAmbienceEditorFields()
{
	map.ambience.enabled = !strncmp(mapAmbienceEnabledText, "[x]", 3);
	map.ambience.loop = !strncmp(mapAmbienceLoopText, "[x]", 3);
	map.ambience.volume = static_cast<Uint8>(std::clamp(atoi(mapAmbienceVolumeText), 0, 100));
	map.ambience.fadeInMilliseconds = static_cast<Uint16>(
		std::clamp(atoi(mapAmbienceFadeInText), 0, 60000));
	map.ambience.fadeOutMilliseconds = static_cast<Uint16>(
		std::clamp(atoi(mapAmbienceFadeOutText), 0, 60000));
	std::snprintf(map.ambience.resource, sizeof(map.ambience.resource), "%s",
		mapAmbienceResourceText);
}

static void updateMapNames()
{
	DIR* dir;
	struct dirent* ent;
	mapNames.clear();
	// file list
	std::string path;
	if ( savewindow > 0 )
	{
		path = physfs_saveDirectory + "/maps/";
	}
	else
	{
		path = physfs_openDirectory + "/maps/";
	}
	if ( (dir = openDataDir(path.c_str())) != NULL )
	{
		while ( (ent = readdir(dir)) != NULL )
		{
			if ( strstr(ent->d_name, ".lmp") != NULL || (!strcmp(ent->d_name, "..") || !strcmp(ent->d_name, ".")) )
			{
				mapNames.push_back(ent->d_name);
			}
		}
		closedir(dir);
	}
	else
	{
		// could not open directory
		printlog("failed to open map directory for viewing!\n");
		return;
	}
	std::sort(mapNames.begin(), mapNames.end());
}

static void updateModFolderNames()
{
	modFolderNames.clear();
	std::string path = outputdir;
	path.append(PHYSFS_getDirSeparator()).append("mods/");
	modFolderNames = directoryContents(path.c_str(), true, false);
	if ( !modFolderNames.empty() )
	{
		std::list<std::string>::iterator it = std::find(modFolderNames.begin(), modFolderNames.end(), "..");
		if ( it != modFolderNames.end() )
		{
			modFolderNames.erase(it);
		}
		std::sort(mapNames.begin(), mapNames.end());
	}
}

void writeLevelsTxt(std::string modFolder)
{
	std::string path = outputdir;
	path.append(PHYSFS_getDirSeparator()).append("mods/").append(modFolder);
	if ( access(path.c_str(), F_OK) == 0 )
	{
		std::string writeFile = modFolder + "/maps/levels.txt";
		PHYSFS_File *physfp = PHYSFS_openWrite(writeFile.c_str());
		if ( physfp != NULL )
		{
			PHYSFS_writeBytes(physfp, "map: start\n", 11);
			PHYSFS_writeBytes(physfp, "gen: mine\n", 10);
			PHYSFS_writeBytes(physfp, "gen: mine\n", 10);
			PHYSFS_writeBytes(physfp, "gen: mine\n", 10);
			PHYSFS_writeBytes(physfp, "gen: mine\n", 10);
			PHYSFS_writeBytes(physfp, "map: minetoswamp\n", 17);
			PHYSFS_writeBytes(physfp, "gen: swamp\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: swamp\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: swamp\n", 11);
			PHYSFS_writeBytes(physfp, "gen: swamp\n", 11);
			PHYSFS_writeBytes(physfp, "map: swamptolabyrinth\n", 22);			
			PHYSFS_writeBytes(physfp, "gen: labyrinth\n", 15);
			PHYSFS_writeBytes(physfp, "gen: labyrinth\n", 15);			
			PHYSFS_writeBytes(physfp, "gen: labyrinth\n", 15);			
			PHYSFS_writeBytes(physfp, "gen: labyrinth\n", 15);			
			PHYSFS_writeBytes(physfp, "map: labyrinthtoruins\n", 22);			
			PHYSFS_writeBytes(physfp, "gen: ruins\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: ruins\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: ruins\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: ruins\n", 11);			
			PHYSFS_writeBytes(physfp, "map: boss\n", 10);			
			PHYSFS_writeBytes(physfp, "gen: hell\n", 10);			
			PHYSFS_writeBytes(physfp, "gen: hell\n", 10);			
			PHYSFS_writeBytes(physfp, "gen: hell\n", 10);			
			PHYSFS_writeBytes(physfp, "map: hellboss\n", 14);			
			PHYSFS_writeBytes(physfp, "map: hamlet\n", 12);			
			PHYSFS_writeBytes(physfp, "gen: caves\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: caves\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: caves\n", 11);			
			PHYSFS_writeBytes(physfp, "gen: caves\n", 11);			
			PHYSFS_writeBytes(physfp, "map: cavestocitadel\n", 20);			
			PHYSFS_writeBytes(physfp, "gen: citadel\n", 13);			
			PHYSFS_writeBytes(physfp, "gen: citadel\n", 13);			
			PHYSFS_writeBytes(physfp, "gen: citadel\n", 13);			
			PHYSFS_writeBytes(physfp, "gen: citadel\n", 13);			
			PHYSFS_writeBytes(physfp, "map: sanctum", 12);
			PHYSFS_close(physfp);
		}
		else
		{
			printlog("[PhysFS]: Failed to open %s/maps/levels.txt for writing.", path.c_str());
		}
	}
	else
	{
		printlog("[PhysFS]: Failed to write levels.txt in %s", path.c_str());
	}
}

// Corner buttons

void buttonExit(button_t* my)
{
	button_t* button;

	// this shouldn't work if a window is already open
	if ( subwindow )
	{
		return;
	}

	menuVisible = 0;
	subwindow = 1;
	subx1 = xres / 2 - 128;
	subx2 = xres / 2 + 128;
	suby1 = yres / 2 - 32;
	suby2 = yres / 2 + 32;
	strcpy(subtext, "Are you sure you want to quit?\nAny unsaved work will be lost.");

	button = newButton();
	strcpy(button->label, "Yes");
	button->x = subx1 + 32;
	button->y = suby2 - 24;
	button->sizex = 32;
	button->sizey = 16;
	button->action = &buttonExitConfirm;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "No");
	button->x = subx2 - 56;
	button->y = suby2 - 24;
	button->sizex = 24;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;
}

void buttonExitConfirm(button_t* my)
{
	mainloop = 0; // gracefully stops the game/editor
}

void buttonIconify(button_t* my)
{
	// aka minimize
	SDL_MinimizeWindow(screen);
}

// Toolbox buttons

void buttonTilePalette(button_t* my)
{
	tilepalette = 1;
}

void buttonSprite(button_t* my)
{
	makeUndo();
	spritepalette = 1;
}

void buttonPencil(button_t* my)
{
	selectedTool = 0;
	selectedarea = false;
}

void buttonPoint(button_t* my)
{
	selectedTool = 1;
	selectedarea = false;
}

void buttonBrush(button_t* my)
{
	selectedTool = 2;
	selectedarea = false;
}

void buttonSelect(button_t* my)
{
	if ( selectedTool == 3 )
	{
		roomSelectResetSelection();
		return;
	}

	selectedTool = 3;
	roomSelectResetSelection();
}

void buttonFill(button_t* my)
{
	selectedTool = 4;
	selectedarea = false;
}

// File menu

void buttonFile(button_t* my)
{
	if ( menuVisible != 1 )
	{
		menuVisible = 1;
	}
	else
	{
		menuVisible = 0;
	}
}

void buttonNew(button_t* my)
{
	button_t* button;

	editproperty = 0;
	inputstr = map.name;
	snprintf(widthtext, 4, "%d", map.width);
	snprintf(heighttext, 4, "%d", map.height);
	strcpy(nametext, map.name);
	strcpy(authortext, map.author);
	snprintf(skyboxtext, 4, "%d", map.skybox);
	for ( int z = 0; z < MAPFLAGS; ++z )
	{
		if ( z < MAP_FLAG_GENBYTES1 || z > MAP_FLAG_GENBYTES6 )
		{
			snprintf(mapflagtext[z], 4, "%d", map.flags[z]);
		}
	}
	snprintf(mapflagtext[MAP_FLAG_GENTOTALMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 24) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENTOTALMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 16) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENMONSTERMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 8) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENMONSTERMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 0) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENLOOTMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 24) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENLOOTMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 16) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENDECORATIONMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 8) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENDECORATIONMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 0) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_PERIMETER_GAP], 4, "%d", (map.flags[MAP_FLAG_GENBYTES4] >> 0) & static_cast<int>(0xFF));

	const Uint32 packedFogSettings =
		static_cast<Uint32>(map.flags[MAP_FLAG_GENBYTES5]);
	const Uint32 packedFogColor =
		static_cast<Uint32>(map.flags[MAP_FLAG_GENBYTES6]);
	const Uint8 fogMarker =
		static_cast<Uint8>((packedFogSettings >> 24) & 0xFF);

	if ( fogMarker == MAP_FOG_STORAGE_MARKER )
	{
		strcpy(mapFogEnabledText, "[x]");
		const int fogDistance =
			std::max(1, static_cast<int>((packedFogSettings >> 16) & 0xFF)) * 16;
		snprintf(mapFogDistanceText, sizeof(mapFogDistanceText), "%d", fogDistance);
		snprintf(mapFogDensityText, sizeof(mapFogDensityText), "%u", (packedFogSettings >> 8) & 0xFF);
		snprintf(mapFogRedText, sizeof(mapFogRedText), "%u", (packedFogColor >> 24) & 0xFF);
		snprintf(mapFogGreenText, sizeof(mapFogGreenText), "%u", (packedFogColor >> 16) & 0xFF);
		snprintf(mapFogBlueText, sizeof(mapFogBlueText), "%u", (packedFogColor >> 8) & 0xFF);
	}
	else
	{
		strcpy(mapFogEnabledText, "[ ]");
		strcpy(mapFogDistanceText, "384");
		strcpy(mapFogDensityText, "255");
		strcpy(mapFogRedText, "180");
		strcpy(mapFogGreenText, "180");
		strcpy(mapFogBlueText, "180");
	}
	loadMapAmbientLightEditorFields();
	loadMapAmbienceEditorFields();
	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 24) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEDIGGING], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEDIGGING], "[ ]");
	}

	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 16) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETELEPORT], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETELEPORT], "[ ]");
	}

	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 8) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELEVITATION], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELEVITATION], "[ ]");
	}

	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 0) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_GENADJACENTROOMS], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_GENADJACENTROOMS], "[ ]");
	}
	if ( (map.flags[MAP_FLAG_GENBYTES4] >> 24) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEOPENING], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEOPENING], "[ ]");
	}
	if ( (map.flags[MAP_FLAG_GENBYTES4] >> 16) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMESSAGES], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMESSAGES], "[ ]");
	}
	if ( (map.flags[MAP_FLAG_GENBYTES4] >> 8) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEHUNGER], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEHUNGER], "[ ]");
	}

	if ( map.flags[MAP_FLAG_DISABLETRAPS] > 0 )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETRAPS], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETRAPS], "[ ]");
	}
	if ( map.flags[MAP_FLAG_DISABLEMONSTERS] > 0 )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMONSTERS], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMONSTERS], "[ ]");
	}
	if ( map.flags[MAP_FLAG_DISABLELOOT] > 0 )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELOOT], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELOOT], "[ ]");
	}
	cursorflash = ticks;
	menuVisible = 0;
	subwindow = 1;
	newwindow = 1;
	// The New Map dialog now contains the custom fog panel in addition to the
	// original map settings. Give it enough room so the fog controls, map size
	// fields, and Create/Cancel buttons do not overlap.
	const int newMapHalfWidth = 440;
	const int newMapHalfHeight = 280;
	subx1 = xres / 2 - newMapHalfWidth;
	subx2 = xres / 2 + newMapHalfWidth;
	suby1 = yres / 2 - newMapHalfHeight;
	suby2 = yres / 2 + newMapHalfHeight;
	strcpy(subtext, "New map:");

	button = newButton();
	strcpy(button->label, "Create");
	button->x = subx2 - 64;
	button->y = suby2 - 48;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonNewConfirm;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Cancel");
	button->x = subx2 - 64;
	button->y = suby2 - 24;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

}

void buttonNewConfirm(button_t* my)
{
	int x, y, z, c;
	clearUndos();
	free(map.tiles);
	free(camera.vismap);
	list_FreeAll(map.entities);
	map.numLayers = MAPLAYERS;
	map.playableFloors.resetToDefault();
	authoredRoomGroupsReset(map.roomGroups);
	proceduralRoomDefinitionReset(map.proceduralRoom);
	roomSelectResetSelection();
	strcpy(map.name, nametext);
	strcpy(map.author, authortext);
	map.skybox = atoi(skyboxtext);
	for ( z = 0; z < MAPFLAGS; ++z )
	{
		if ( z == MAP_FLAG_DISABLETRAPS )
		{
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLETRAPS], "[x]", 3) )
			{
				map.flags[MAP_FLAG_DISABLETRAPS] = 1;
			}
			else
			{
				map.flags[MAP_FLAG_DISABLETRAPS] = 0;
			}
		}
		else if ( z == MAP_FLAG_DISABLEMONSTERS )
		{
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEMONSTERS], "[x]", 3) )
			{
				map.flags[MAP_FLAG_DISABLEMONSTERS] = 1;
			}
			else
			{
				map.flags[MAP_FLAG_DISABLEMONSTERS] = 0;
			}
		}
		else if ( z == MAP_FLAG_DISABLELOOT )
		{
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLELOOT], "[x]", 3) )
			{
				map.flags[MAP_FLAG_DISABLELOOT] = 1;
			}
			else
			{
				map.flags[MAP_FLAG_DISABLELOOT] = 0;
			}
		}
		else if ( z == MAP_FLAG_GENBYTES1 )
		{
			map.flags[z] = 0;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENTOTALMIN]) & 0xFF) << 24;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENTOTALMAX]) & 0xFF) << 16;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENMONSTERMIN]) & 0xFF) << 8;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENMONSTERMAX]) & 0xFF) << 0;
		}
		else if ( z == MAP_FLAG_GENBYTES2 )
		{
			map.flags[z] = 0;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENLOOTMIN]) & 0xFF) << 24;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENLOOTMAX]) & 0xFF) << 16;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENDECORATIONMIN]) & 0xFF) << 8;
			map.flags[z] |= (atoi(mapflagtext[MAP_FLAG_GENDECORATIONMAX]) & 0xFF) << 0;
		}
		else if ( z == MAP_FLAG_GENBYTES3 )
		{
			map.flags[z] = 0;
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEDIGGING], "[x]", 3) )
			{
				map.flags[z] |= (1 << 24);
			}
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLETELEPORT], "[x]", 3) )
			{
				map.flags[z] |= (1 << 16);
			}
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLELEVITATION], "[x]", 3) )
			{
				map.flags[z] |= (1 << 8);
			}
			if ( !strncmp(mapflagtext[MAP_FLAG_GENADJACENTROOMS], "[x]", 3) )
			{
				map.flags[z] |= (1 << 0);
			}
		}
		else if ( z == MAP_FLAG_GENBYTES4 )
		{
			map.flags[z] = 0;
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEOPENING], "[x]", 3) )
			{
				map.flags[z] |= (1 << 24);
			}
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEMESSAGES], "[x]", 3) )
			{
				map.flags[z] |= (1 << 16);
			}
			if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEHUNGER], "[x]", 3) )
			{
				map.flags[z] |= (1 << 8);
			}
			map.flags[z] |= atoi(mapflagtext[MAP_FLAG_PERIMETER_GAP]) & 0xFF;
		}
		else
		{
			map.flags[z] = atoi(mapflagtext[z]);
		}
	}
	saveMapAmbientLightEditorFields();
	saveMapAmbienceEditorFields();
	map.width = atoi(widthtext);
	map.height = atoi(heighttext);
	map.width = std::min(std::max(MINWIDTH, map.width), MAXWIDTH);
	map.height = std::min(std::max(MINHEIGHT, map.height), MAXHEIGHT);
	map.tiles = (int*) malloc(sizeof(int) * MAPLAYERS * map.height * map.width);
	camera.vismap = (bool*) malloc(sizeof(bool) * map.height * map.width);
    memset(camera.vismap, 0, sizeof(bool) * map.height * map.width);
	for (z = 0; z < MAPLAYERS; ++z)
{
    for (y = 0; y < map.height; ++y)
    {
        for (x = 0; x < map.width; ++x)
        {
            const int index =
                z
                + y * MAPLAYERS
                + x * MAPLAYERS * map.height;

            if (z == OBSTACLELAYER)
            {
                if (x == 0
                    || y == 0
                    || x == map.width - 1
                    || y == map.height - 1)
                {
                    map.tiles[index] = 2;
                }
                else
                {
                    map.tiles[index] = 0;
                }
            }
            else if (z >= FIRST_EXTRA_LAYER)
            {
                // New upper layers start as air.
                map.tiles[index] = 0;
            }
            else
            {
                // Preserve the original floor and ceiling defaults.
                map.tiles[index] = 1;
            }
        }
    }
}
    clearAdditionalPlayableFloorLightmaps();
    for (int c = 0; c < MAXPLAYERS + 1; ++c) {
        lightmaps[c].clear();
        lightmaps[c].resize(
	lightmapSize3D(
		map.width,
		map.height
	)
);
        lightmapsSmoothed[c].clear();
lightmapsSmoothed[c].resize(
	lightmapSmoothedSize3D(
		map.width,
		map.height
	)
);
    }
	strcpy(message, "                             Created a new map.");
	filename[0] = 0;
	oldfilename[0] = 0;
	messagetime = 60;
	buttonCloseSubwindow(my);
}

void buttonOpen(button_t* my)
{
	button_t* button;
	DIR* dir = NULL;
	struct dirent* ent = NULL;
	unsigned long c = 0;

	inputstr = filename;
	cursorflash = ticks;
	menuVisible = 0;
	subwindow = 1;
	openwindow = 1;
	slidery = 0;
	selectedFile = 0;
	subx1 = xres / 2 - 160;
	subx2 = xres / 2 + 160;
	suby1 = yres / 2 - 120;
	suby2 = yres / 2 + 120;
	strcpy(subtext, "Open file:");

	button = newButton();
	strcpy(button->label, " Open ");
	button->x = subx2 - 64;
	button->y = suby2 - 48;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonOpenConfirm;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Cancel");
	button->x = subx2 - 64;
	button->y = suby2 - 24;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	updateMapNames();
}

void buttonSetSaveDirectoryFolder(button_t* my)
{
	std::string filepath = outputdir;
	bool inModFolder = false;
	if ( strcmp(foldername, ".") == 0 || strcmp(foldername, "") == 0 )
	{
		physfs_saveDirectory = BASE_DATA_DIR;
	}
	else if ( strcmp(foldername, BASE_DATA_DIR) )
	{
		filepath.append(PHYSFS_getDirSeparator()).append("mods/").append(foldername);
		physfs_saveDirectory = filepath + PHYSFS_getDirSeparator();
		inModFolder = true;
	}
	else
	{
		physfs_saveDirectory = BASE_DATA_DIR;
	}
	if ( access(physfs_saveDirectory.c_str(), F_OK) == 0 )
	{
		printlog("[PhysFS]: Changed save directory folder to %s", physfs_saveDirectory.c_str());
	}
	else if ( inModFolder )
	{
		printlog("[PhysFS]: Directory %s does not exist. Creating new mod folder...", physfs_saveDirectory.c_str());
		
		if ( PHYSFS_mkdir(foldername) )
		{
			std::string dir = foldername;
			std::string folder = "/books";
			PHYSFS_mkdir((dir + folder).c_str());
			folder = "/editor";
			PHYSFS_mkdir((dir + folder).c_str());

			folder = "/images";
			PHYSFS_mkdir((dir + folder).c_str());
			std::string subfolder = "/sprites";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());
			subfolder = "/system";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());
			subfolder = "/tiles";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());

			folder = "/items";
			PHYSFS_mkdir((dir + folder).c_str());
			subfolder = "/images";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());

			folder = "/lang";
			PHYSFS_mkdir((dir + folder).c_str());
			folder = "/maps";
			PHYSFS_mkdir((dir + folder).c_str());
			writeLevelsTxt(foldername);

			folder = "/models";
			PHYSFS_mkdir((dir + folder).c_str());
			subfolder = "/creatures";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());
			subfolder = "/decorations";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());
			subfolder = "/doors";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());
			subfolder = "/items";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());
			subfolder = "/particles";
			PHYSFS_mkdir((dir + folder + subfolder).c_str());

			folder = "/music";
			PHYSFS_mkdir((dir + folder).c_str());
			folder = "/sound";
			PHYSFS_mkdir((dir + folder).c_str());
			printlog("[PhysFS]: New folder %s created.", physfs_saveDirectory.c_str());
			strcpy(message, "                      Created a new mod folder.");
			messagetime = 60;
		}
		else
		{
			physfs_saveDirectory = BASE_DATA_DIR;
			printlog("[PhysFS]: Unable to create mods/ folder %s.", physfs_saveDirectory.c_str());
		}
	}
	updateModFolderNames();
}

void buttonSetOpenDirectoryFolder(button_t* my)
{
	if ( PHYSFS_unmount(physfs_openDirectory.c_str()) )
	{
		std::string filepath = outputdir;
		if ( strcmp(foldername, ".") == 0 || strcmp(foldername, "") == 0 )
		{
			physfs_openDirectory = BASE_DATA_DIR;
		}
		else if ( strcmp(foldername, BASE_DATA_DIR) )
		{
			filepath.append(PHYSFS_getDirSeparator()).append("mods/").append(foldername);
			physfs_openDirectory = filepath + PHYSFS_getDirSeparator();
		}
		else
		{
			physfs_openDirectory = BASE_DATA_DIR;
		}
		if ( PHYSFS_mount(physfs_openDirectory.c_str(), NULL, 1) )
		{
			printlog("[PhysFS]: Changed open directory folder to %s", physfs_openDirectory.c_str());
		}
		else
		{
			printlog("[PhysFS]: Failed to change open directory folder to %s", physfs_openDirectory.c_str());
			physfs_openDirectory = BASE_DATA_DIR;
			PHYSFS_mount(BASE_DATA_DIR, NULL, 1);
		}
	}
	else
	{
		printlog("[PhysFS]: Failed to change open directory folder.");
	}
	updateModFolderNames();
}

void buttonPHYSFSDirDefault(button_t* my)
{
	strcpy(foldername, BASE_DATA_DIR);
	buttonSetSaveDirectoryFolder(nullptr);
	buttonSetOpenDirectoryFolder(nullptr);
}

void buttonOpenDirectory(button_t* my)
{
	button_t* button;

	inputstr = foldername;
	cursorflash = ticks;
	menuVisible = 0;
	subwindow = 1;
	openwindow = 2;
	slidery = 0;
	selectedFile = 0;
	subx1 = xres / 2 - 160;
	subx2 = xres / 2 + 160;
	suby1 = yres / 2 - 150;
	suby2 = yres / 2 + 150;
	strcpy(subtext, "Choose mod folders to read/write maps:");

	button = newButton();
	strcpy(button->label, "Set as save directory");
	button->x = subx2 - 16 - strlen(button->label) * TTF12_WIDTH;
	button->y = suby2 - 90;
	button->sizex = strlen(button->label) * TTF12_WIDTH + 8;
	button->sizey = 16;
	button->action = &buttonSetSaveDirectoryFolder;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Reset to default");
	button->x = subx2 - 16 - strlen(button->label) * TTF12_WIDTH;
	button->y = suby2 - 54;
	button->sizex = strlen(button->label) * TTF12_WIDTH + 8;
	button->sizey = 16;
	button->action = &buttonPHYSFSDirDefault;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Set as load directory");
	button->x = subx2 - 16 - strlen(button->label) * TTF12_WIDTH;
	button->y = suby2 - 72;
	button->sizex = strlen(button->label) * TTF12_WIDTH + 8;
	button->sizey = 16;
	button->action = &buttonSetOpenDirectoryFolder;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	updateModFolderNames();
}

void buttonOpenConfirm(button_t* my)
{
	int c, c2;
	clearUndos();
	strcpy(oldfilename, filename);
	strcpy(message, "");
	for ( c = 0; c < 32; c++ )
	{
		if (filename[c] == 0)
		{
			break;
		}
	}
	/*for ( c2 = 0; c2 < 32 - c; c2++ )
	{
		strcat(message, " ");
	}*/
	std::string fullMapName = physfsFormatMapName(filename);
	printlog("opening map file '%s'...\n", fullMapName.c_str());
	if (loadMap(fullMapName.c_str(), &map, map.entities, map.creatures) == -1)
	{
		strcat(message, "Failed to open ");
		strcat(message, filename);
	}
	else
	{
		strcat(message, "Opened '");
		strcat(message, filename);
		strcat(message, "'");
		roomSelectResetSelection();
	}
	messagetime = 60; // 60*50 ms = 3000 ms (3 seconds)
	buttonCloseSubwindow(my);
}

void buttonSave(button_t* my)
{
	int c, c2;
	menuVisible = 0;
	strcpy(oldfilename, filename);
	inputstr = filename;
	if (filename[0] == 0)
	{
		buttonSaveAs(my);
	}
	else
	{
		strcpy(message, "");
		for ( c = 0; c < 32; c++ )
		{
			if (filename[c] == 0)
			{
				break;
			}
		}
		/*for ( c2 = 0; c2 < 32 - c; c2++ )
		{
			strcat(message, " ");
		}*/
		printlog("saving map file '%s'...\n", filename);

		std::string path = physfs_saveDirectory;
		path.append("/maps/").append(filename);
		if (saveMap(path.c_str()))
		{
			strcat(message, "Failed to save ");
			strcat(message, path.c_str());
		}
		else
		{
			strcat(message, "Saved '");
			strcat(message, path.c_str());
			strcat(message, "'");
		}
		messagetime = 60; // 60*50 ms = 3000 ms (3 seconds)
		buttonCloseSubwindow(my);
	}
}

void buttonSaveAs(button_t* my)
{
	button_t* button;

	cursorflash = ticks;
	menuVisible = 0;
	subwindow = 1;
	savewindow = 1;
	slidery = 0;
	selectedFile = 0;
	subx1 = xres / 2 - 160;
	subx2 = xres / 2 + 160;
	suby1 = yres / 2 - 120;
	suby2 = yres / 2 + 120;
	strcpy(subtext, "Save file:");

	button = newButton();
	strcpy(button->label, " Save ");
	button->x = subx2 - 64;
	button->y = suby2 - 48;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonSave;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Cancel");
	button->x = subx2 - 64;
	button->y = suby2 - 24;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	updateMapNames();
}

// Edit menu

void buttonEdit(button_t* my)
{
	if ( menuVisible != 2 )
	{
		menuVisible = 2;
	}
	else
	{
		menuVisible = 0;
	}
}

void buttonCut(button_t* my)
{
	menuVisible = 0;
	if ( !selectedarea )
	{
		return;
	}
	buttonCopy(my);
	selectedarea = true;
	buttonDelete(my);
}

void buttonCopy(button_t* my)
{
	menuVisible = 0;
	editorRoomCopySelection();
}

void buttonPaste(button_t* my)
{
	menuVisible = 0;
	editorRoomBeginPaste();
}

void buttonDelete(button_t* my)
{
	menuVisible = 0;
	if ( selectedarea )
	{
		editorRoomDeleteSelection();
		return;
	}

	// delete the selected entity, if there is one
	if ( selectedEntity[0] != NULL)
	{
		makeUndo();
		list_RemoveNode(selectedEntity[0]->mynode);
		selectedEntity[0] = NULL;
		lastSelectedEntity[0] = NULL;
	}
}

void buttonCycleSprites(button_t* my)
{
	SDL_Rect pos;
	char tmp[4];
	Entity* entity = nullptr;
	Entity* lastEntity = nullptr;
	bool entityWasSelected = false;
	for ( node_t* node = map.entities->first; node != nullptr; node = node->next )
	{
		entity = (Entity*)node->element;
		pos.x = entity->x * (TEXTURESIZE / 16) - camx;
		pos.y = entity->y * (TEXTURESIZE / 16) - camy;
		if ( (omousex / TEXTURESIZE) * 32 == pos.x && (omousey / TEXTURESIZE) * 32 == pos.y )
		{
			// set lastEntity to each entity on the tile.
			lastEntity = entity;
		}
	}

	if ( lastEntity != nullptr )
	{
		if ( selectedEntity[0] )
		{
			entityWasSelected = true;
		}

		selectedEntity[0] = nullptr;
		lastSelectedEntity[0] = nullptr;

		// create new entity on the list, copying and removing the previous last one.
		entity = newEntity(lastEntity->sprite, 0, map.entities, nullptr);
		setSpriteAttributes(entity, lastEntity, lastEntity);
		list_RemoveNode(lastEntity->mynode);

		if ( entityWasSelected )
		{
			selectedEntity[0] = entity;
			lastSelectedEntity[0] = selectedEntity[0];
		}
	}
}

void buttonSelectAll(button_t* my)
{
	menuVisible = 0;
	selectedTool = 3;
	selectedarea = true;
	selectingspace = false;
	selectedarea_x1 = 0;
	selectedarea_x2 = map.width - 1;
	selectedarea_y1 = 0;
	selectedarea_y2 = map.height - 1;
}

void buttonUndo(button_t* my)
{
	menuVisible = 0;
	undo();
}

void buttonRedo(button_t* my)
{
	menuVisible = 0;
	redo();
}

// View menu

void buttonView(button_t* my)
{
	if ( menuVisible != 3 )
	{
		menuVisible = 3;
	}
	else
	{
		menuVisible = 0;
	}
}

void buttonToolbox(button_t* my)
{
	toolbox = (toolbox == 0);
	butTilePalette->visible = (butTilePalette->visible == 0);
	butPencil->visible = (butPencil->visible == 0);
	butSprite->visible = (butSprite->visible == 0);
	butPoint->visible = (butPoint->visible == 0);
	butBrush->visible = (butBrush->visible == 0);
	butSelect->visible = (butSelect->visible == 0);
	butFill->visible = (butFill->visible == 0);
}

void buttonStatusBar(button_t* my)
{
	statusbar = (statusbar == 0);
}

void buttonAllLayers(button_t* my)
{
	alllayers = (alllayers == 0);
}

void buttonViewSprites(button_t* my)
{
	viewsprites = (viewsprites == 0);
}

void buttonGrid(button_t* my)
{
	showgrid = (showgrid == 0);
}

void button3DMode(button_t* my)
{
	mode3d = (mode3d == false);
}

void button3DModels(button_t* my)
{
	editor3DModelsEnabled = !editor3DModelsEnabled;
}

void buttonHoverText(button_t* my)
{
	hovertext = (hovertext == false);
}

// Map menu

void buttonMap(button_t* my)
{
	if ( menuVisible != 4 )
	{
		menuVisible = 4;
	}
	else
	{
		menuVisible = 0;
	}
}

void buttonAttributes(button_t* my)
{
	button_t* button;

	editproperty = 0;
	inputstr = map.name;
	snprintf(widthtext, 4, "%d", map.width);
	snprintf(heighttext, 4, "%d", map.height);
	strcpy(nametext, map.name);
	strcpy(authortext, map.author);
	snprintf(skyboxtext, 4, "%d", map.skybox);
	for ( int z = 0; z < MAPFLAGS; ++z )
	{
		if ( z < MAP_FLAG_GENBYTES1 || z > MAP_FLAG_GENBYTES6 )
		{
			snprintf(mapflagtext[z], 4, "%d", map.flags[z]);
		}
	}

	snprintf(mapflagtext[MAP_FLAG_GENTOTALMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 24) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENTOTALMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 16) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENMONSTERMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 8) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENMONSTERMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES1] >> 0) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENLOOTMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 24) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENLOOTMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 16) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENDECORATIONMIN], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 8) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_GENDECORATIONMAX], 4, "%d", (map.flags[MAP_FLAG_GENBYTES2] >> 0) & static_cast<int>(0xFF));
	snprintf(mapflagtext[MAP_FLAG_PERIMETER_GAP], 4, "%d", (map.flags[MAP_FLAG_GENBYTES4] >> 0) & static_cast<int>(0xFF));

	const Uint32 packedFogSettings =
		static_cast<Uint32>(map.flags[MAP_FLAG_GENBYTES5]);
	const Uint32 packedFogColor =
		static_cast<Uint32>(map.flags[MAP_FLAG_GENBYTES6]);
	const Uint8 fogMarker =
		static_cast<Uint8>((packedFogSettings >> 24) & 0xFF);

	if ( fogMarker == MAP_FOG_STORAGE_MARKER )
	{
		strcpy(mapFogEnabledText, "[x]");
		const int fogDistance =
			std::max(1, static_cast<int>((packedFogSettings >> 16) & 0xFF)) * 16;
		snprintf(mapFogDistanceText, sizeof(mapFogDistanceText), "%d", fogDistance);
		snprintf(mapFogDensityText, sizeof(mapFogDensityText), "%u", (packedFogSettings >> 8) & 0xFF);
		snprintf(mapFogRedText, sizeof(mapFogRedText), "%u", (packedFogColor >> 24) & 0xFF);
		snprintf(mapFogGreenText, sizeof(mapFogGreenText), "%u", (packedFogColor >> 16) & 0xFF);
		snprintf(mapFogBlueText, sizeof(mapFogBlueText), "%u", (packedFogColor >> 8) & 0xFF);
	}
	else
	{
		strcpy(mapFogEnabledText, "[ ]");
		strcpy(mapFogDistanceText, "384");
		strcpy(mapFogDensityText, "255");
		strcpy(mapFogRedText, "180");
		strcpy(mapFogGreenText, "180");
		strcpy(mapFogBlueText, "180");
	}
	loadMapAmbientLightEditorFields();
	loadMapAmbienceEditorFields();
	if ( proceduralRoomHasPendingDefinition )
	{
		/* The procedural subdialog stages its edit until Map Properties is
		 * confirmed, so a return from that dialog must not discard the fields. */
		strcpy(proceduralRoomEnabledText,
			proceduralRoomPendingDefinition.enabled ? "[x]" : "[ ]");
		std::snprintf(proceduralRoomLevelsetText,
			PROCEDURAL_ROOM_LEVELSET_BYTES, "%s",
			proceduralRoomPendingDefinition.levelset);
		std::snprintf(proceduralRoomCustomCategoryText,
			PROCEDURAL_ROOM_CUSTOM_CATEGORY_BYTES, "%s",
			proceduralRoomPendingDefinition.customCategory);
		std::snprintf(proceduralRoomWeightText,
			8, "%u", proceduralRoomPendingDefinition.weight);
		proceduralRoomCategorySelection = proceduralRoomPendingDefinition.category;
		proceduralRoomHasPendingDefinition = false;
	}
	else
	{
		strcpy(proceduralRoomEnabledText, map.proceduralRoom.enabled ? "[x]" : "[ ]");
		std::snprintf(proceduralRoomLevelsetText,
			PROCEDURAL_ROOM_LEVELSET_BYTES, "%s", map.proceduralRoom.levelset);
		std::snprintf(proceduralRoomCustomCategoryText,
			PROCEDURAL_ROOM_CUSTOM_CATEGORY_BYTES, "%s",
			map.proceduralRoom.customCategory);
		const std::uint32_t displayWeight =
			map.proceduralRoom.weight >= 1
			&& map.proceduralRoom.weight <= PROCEDURAL_ROOM_MAX_WEIGHT
			? map.proceduralRoom.weight : PROCEDURAL_ROOM_DEFAULT_WEIGHT;
		std::snprintf(proceduralRoomWeightText,
			8, "%u", displayWeight);
		proceduralRoomCategorySelection = map.proceduralRoom.category;
	}
	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 24) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEDIGGING], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEDIGGING], "[ ]");
	}

	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 16) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETELEPORT], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETELEPORT], "[ ]");
	}

	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 8) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELEVITATION], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELEVITATION], "[ ]");
	}

	if ( (map.flags[MAP_FLAG_GENBYTES3] >> 0) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_GENADJACENTROOMS], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_GENADJACENTROOMS], "[ ]");
	}
	if ( (map.flags[MAP_FLAG_GENBYTES4] >> 24) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEOPENING], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEOPENING], "[ ]");
	}
	if ( (map.flags[MAP_FLAG_GENBYTES4] >> 16) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMESSAGES], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMESSAGES], "[ ]");
	}
	if ( (map.flags[MAP_FLAG_GENBYTES4] >> 8) & static_cast<int>(0xFF) )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEHUNGER], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEHUNGER], "[ ]");
	}

	if ( map.flags[MAP_FLAG_DISABLETRAPS] > 0 )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETRAPS], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLETRAPS], "[ ]");
	}
	if ( map.flags[MAP_FLAG_DISABLEMONSTERS] > 0 )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMONSTERS], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLEMONSTERS], "[ ]");
	}
	if ( map.flags[MAP_FLAG_DISABLELOOT] > 0 )
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELOOT], "[x]");
	}
	else
	{
		strcpy(mapflagtext[MAP_FLAG_DISABLELOOT], "[ ]");
	}
	
	cursorflash = ticks;
	menuVisible = 0;
	subwindow = 1;
	newwindow = 1;
	subx1 = std::max(16, xres / 2 - 440);
	subx2 = std::min(xres - 16, xres / 2 + 440);
	suby1 = std::max(16, yres / 2 - 280);
	suby2 = std::min(yres - 16, yres / 2 + 280);
	strcpy(subtext, "Map properties:");

	button = newButton();
	strcpy(button->label, "  OK  ");
	button->x = subx2 - 64;
	button->y = suby2 - 72;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonAttributesConfirm;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Cancel");
	button->x = subx2 - 64;
	button->y = suby2 - 48;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Procedural Room Setup");
	button->x = subx1 + 220;
	button->y = suby2 - 72;
	button->sizex = 184;
	button->sizey = 16;
	button->action = &buttonProceduralRoomProperties;
	button->visible = 1;
	button->focused = 1;
}

void buttonProceduralRoomProperties(button_t* my)
{
	(void)my;
	editorOpenProceduralRoomProperties();
}

void buttonAttributesConfirm(button_t* my)
{
	int x, y, z, c;
	ProceduralRoomDefinition proceduralDefinition;
	char proceduralError[160] = "";
	if ( !editorReadProceduralRoomDefinition(proceduralDefinition,
		proceduralError, sizeof(proceduralError)) )
	{
		std::snprintf(message, sizeof(message), "Procedural room: %s",
			proceduralError);
		messagetime = 120;
		return;
	}
	map_t mapcopy;
	makeUndo();

	// make a copy of the current map
	mapcopy.width = map.width;
	mapcopy.height = map.height;
	mapcopy.tiles = (int*) malloc(sizeof(int) * MAPLAYERS * mapcopy.width * mapcopy.height);
	for ( z = 0; z < MAPLAYERS; z++ )
	{
		for ( y = 0; y < map.height; y++ )
		{
			for ( x = 0; x < map.width; x++ )
			{
				mapcopy.tiles[z + y * MAPLAYERS + x * MAPLAYERS * map.height] = map.tiles[z + y * MAPLAYERS + x * MAPLAYERS * mapcopy.height];
			}
		}
	}

	// allocate memory for a new map
	free(map.tiles);
	free(camera.vismap);
	map.width = atoi(widthtext);
	map.height = atoi(heighttext);
	map.numLayers = MAPLAYERS;
	map.width = std::min(std::max(MINWIDTH, map.width), MAXWIDTH);
	map.height = std::min(std::max(MINHEIGHT, map.height), MAXHEIGHT);
	map.skybox = atoi(skyboxtext);
	if ( map.skybox > numtiles )
	{
		map.skybox = 0;
	}
	map.flags[MAP_FLAG_CEILINGTILE] = atoi(mapflagtext[MAP_FLAG_CEILINGTILE]);
	if ( map.flags[MAP_FLAG_CEILINGTILE] >= numtiles )
	{
		map.flags[MAP_FLAG_CEILINGTILE] = 0;
	}

	// start storing some misc bytes within the Sint32 flags to save space:
	map.flags[MAP_FLAG_GENBYTES1] = 0; // clear the flag 1 slot.
	if ( atoi(mapflagtext[MAP_FLAG_GENTOTALMIN]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES1] |= atoi(mapflagtext[MAP_FLAG_GENTOTALMIN]) << 24; // store in first leftmost byte.
	}
	if ( atoi(mapflagtext[MAP_FLAG_GENTOTALMAX]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES1] |= atoi(mapflagtext[MAP_FLAG_GENTOTALMAX]) << 16; // store in second leftmost byte.
	}
	if ( atoi(mapflagtext[MAP_FLAG_GENMONSTERMIN]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES1] |= atoi(mapflagtext[MAP_FLAG_GENMONSTERMIN]) << 8; // store in third leftmost byte.
	}
	if ( atoi(mapflagtext[MAP_FLAG_GENMONSTERMAX]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES1] |= atoi(mapflagtext[MAP_FLAG_GENMONSTERMAX]) << 0; // store in fourth leftmost byte.
	}

	map.flags[MAP_FLAG_GENBYTES2] = 0; // clear the flag 2 slot.
	if ( atoi(mapflagtext[MAP_FLAG_GENMONSTERMIN]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES2] |= atoi(mapflagtext[MAP_FLAG_GENLOOTMIN]) << 24; // store in first leftmost byte.
	}
	if ( atoi(mapflagtext[MAP_FLAG_GENMONSTERMAX]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES2] |= atoi(mapflagtext[MAP_FLAG_GENLOOTMAX]) << 16; // store in second leftmost byte.
	}
	if ( atoi(mapflagtext[MAP_FLAG_GENDECORATIONMIN]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES2] |= atoi(mapflagtext[MAP_FLAG_GENDECORATIONMIN]) << 8; // store in third leftmost byte.
	}
	if ( atoi(mapflagtext[MAP_FLAG_GENDECORATIONMAX]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES2] |= atoi(mapflagtext[MAP_FLAG_GENDECORATIONMAX]) << 0; // store in fourth leftmost byte.
	}

	map.flags[MAP_FLAG_GENBYTES3] = 0; // clear the flag 3 slot.
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEDIGGING], "[x]", 3) )
	{
		map.flags[MAP_FLAG_GENBYTES3] |= (1 << 24); // store in first leftmost byte.
	}
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLETELEPORT], "[x]", 3) )
	{
		map.flags[MAP_FLAG_GENBYTES3] |= (1 << 16); // store in second leftmost byte.
	}
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLELEVITATION], "[x]", 3) )
	{
		map.flags[MAP_FLAG_GENBYTES3] |= (1 << 8); // store in third leftmost byte.
	}
	if ( !strncmp(mapflagtext[MAP_FLAG_GENADJACENTROOMS], "[x]", 3) )
	{
		map.flags[MAP_FLAG_GENBYTES3] |= (1 << 0); // store in fourth leftmost byte.
	}
	map.flags[MAP_FLAG_GENBYTES4] = 0; // clear the flag 4 slot.
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEOPENING], "[x]", 3) )
	{
		map.flags[MAP_FLAG_GENBYTES4] |= (1 << 24); // store in first leftmost byte.
	}
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEMESSAGES], "[x]", 3) )
	{
		map.flags[MAP_FLAG_GENBYTES4] |= (1 << 16); // store in second leftmost byte.
	}
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEHUNGER], "[x]", 3) )
	{
		map.flags[MAP_FLAG_GENBYTES4] |= (1 << 8); // store in third leftmost byte.
	}
	if ( atoi(mapflagtext[MAP_FLAG_PERIMETER_GAP]) >= 0 )
	{
		map.flags[MAP_FLAG_GENBYTES4] |= 0xFF & (atoi(mapflagtext[MAP_FLAG_PERIMETER_GAP]) << 0); // store in fourth leftmost byte.
	}

	map.flags[MAP_FLAG_GENBYTES5] = 0;
	map.flags[MAP_FLAG_GENBYTES6] = 0;
	if ( !strncmp(mapFogEnabledText, "[x]", 3) )
	{
		const int fogDistanceUnits =
			std::clamp(atoi(mapFogDistanceText) / 16, 1, 255);
		const int fogDensity =
			std::clamp(atoi(mapFogDensityText), 0, 255);
		const int fogRed =
			std::clamp(atoi(mapFogRedText), 0, 255);
		const int fogGreen =
			std::clamp(atoi(mapFogGreenText), 0, 255);
		const int fogBlue =
			std::clamp(atoi(mapFogBlueText), 0, 255);

		map.flags[MAP_FLAG_GENBYTES5] =
			(static_cast<Uint32>(MAP_FOG_STORAGE_MARKER) << 24)
			| (static_cast<Uint32>(fogDistanceUnits) << 16)
			| (static_cast<Uint32>(fogDensity) << 8);
		map.flags[MAP_FLAG_GENBYTES6] =
			(static_cast<Uint32>(fogRed) << 24)
			| (static_cast<Uint32>(fogGreen) << 16)
			| (static_cast<Uint32>(fogBlue) << 8);
	}
	saveMapAmbientLightEditorFields();
	saveMapAmbienceEditorFields();
	map.proceduralRoom = proceduralDefinition;

	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLETRAPS], "[x]", 3) )
	{
		map.flags[MAP_FLAG_DISABLETRAPS] = 1;
	}
	else
	{
		map.flags[MAP_FLAG_DISABLETRAPS] = 0;
	}
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLEMONSTERS], "[x]", 3) )
	{
		map.flags[MAP_FLAG_DISABLEMONSTERS] = 1;
	}
	else
	{
		map.flags[MAP_FLAG_DISABLEMONSTERS] = 0;
	}
	if ( !strncmp(mapflagtext[MAP_FLAG_DISABLELOOT], "[x]", 3) )
	{
		map.flags[MAP_FLAG_DISABLELOOT] = 1;
	}
	else
	{
		map.flags[MAP_FLAG_DISABLELOOT] = 0;
	}

	map.tiles = (int*) malloc(sizeof(int) * MAPLAYERS * map.height * map.width);
	camera.vismap = (bool*) malloc(sizeof(bool) * map.height * map.width);
    memset(camera.vismap, 0, sizeof(bool) * map.height * map.width);
	strcpy(map.name, nametext);
	strcpy(map.author, authortext);
    clearAdditionalPlayableFloorLightmaps();
    for (int c = 0; c < MAXPLAYERS + 1; ++c) {
        lightmaps[c].clear();
        lightmaps[c].resize(
	lightmapSize3D(
		map.width,
		map.height
	)
);
        lightmapsSmoothed[c].clear();
        lightmapsSmoothed[c].resize(
	lightmapSmoothedSize3D(
		map.width,
		map.height
	)
);
    }
	// Apply the map-wide RGB base immediately so the editor 3D preview reflects
	// the confirmed Map Ambient Light settings without requiring a map reload.
	initializeMapAmbientLightmap(map);

	// transfer data from the new map to the old map and fill extra space with empty data
	for ( z = 0; z < MAPLAYERS; z++ )
	{
		for ( y = 0; y < map.height; y++ )
		{
			for ( x = 0; x < map.width; x++ )
			{
				if ( x >= mapcopy.width || y >= mapcopy.height )
				{
					map.tiles[z + y * MAPLAYERS + x * MAPLAYERS * map.height] = 0;
				}
				else
				{
					map.tiles[z + y * MAPLAYERS + x * MAPLAYERS * map.height] = mapcopy.tiles[z + y * MAPLAYERS + x * MAPLAYERS * mapcopy.height];
				}
			}
		}
	}
	free(mapcopy.tiles);
	authoredRoomGroupsClampToMap(map.roomGroups,
		map.width, map.height, map.numLayers);
	strcpy(message, "                       Modified map attributes.");
	messagetime = 60;
	buttonCloseSubwindow(my);
}

void buttonClearMap(button_t* my)
{
	button_t* button;

	menuVisible = 0;
	subwindow = 1;
	subx1 = xres / 2 - 160;
	subx2 = xres / 2 + 160;
	suby1 = yres / 2 - 56;
	suby2 = yres / 2 + 56;
	strcpy(subtext, "Warning:\n\nThis option will completely erase your\nentire map.\n\nAre you sure you want to continue?\n");

	button = newButton();
	strcpy(button->label, "OK");
	button->x = subx1 + 64;
	button->y = suby2 - 24;
	button->sizex = 24;
	button->sizey = 16;
	button->action = &buttonClearMapConfirm;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Cancel");
	button->x = subx2 - 112;
	button->y = suby2 - 24;
	button->sizex = 56;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;
}

void buttonClearMapConfirm(button_t* my)
{
	long x, y, z;
	makeUndo();
	for ( z = 0; z < MAPLAYERS; z++ )
	{
		for ( y = 0; y < map.height; y++ )
		{
			for ( x = 0; x < map.width; x++ )
			{
				map.tiles[z + y * MAPLAYERS + x * MAPLAYERS * map.height] = 0;
			}
		}
	}
	list_FreeAll(map.entities);
	authoredRoomGroupsReset(map.roomGroups);
	roomSelectResetSelection();
	buttonCloseSubwindow(my);
}


// Dialogue menu

void buttonDialogue(button_t* my)
{
	if ( menuVisible != 5 )
	{
		menuVisible = 5;
	}
	else
	{
		menuVisible = 0;
	}
}

// Scripts menu

void buttonScripts(button_t* my)
{
	if ( menuVisible != 7 )
	{
		menuVisible = 7;
	}
	else
	{
		menuVisible = 0;
	}
}

void buttonDialogueEditor(button_t* my)
{
	menuVisible = 0;
	openQuestDialogueEditor();
}

// Help menu

void buttonHelp(button_t* my)
{
	if ( menuVisible != 6 )
	{
		menuVisible = 6;
	}
	else
	{
		menuVisible = 0;
	}
	strcpy(subtext, "");
}

void buttonAbout(button_t* my)
{
	button_t* button;

	menuVisible = 0;
	subwindow = 1;
	subx1 = xres / 2 - 160;
	subx2 = xres / 2 + 160;
	suby1 = yres / 2 - 56;
	suby2 = yres / 2 + 56;
	strcpy(subtext, "Barony: Map Editor v2.4"
		"\n\nSee EDITING for full documentation."
		"\n\nThis software is copyright 2018 (c)"
		"\nSheridan Rathbun, all rights reserved."
		"\n\nSee LICENSE for details.\n");

	button = newButton();
	strcpy(button->label, "OK");
	button->x = xres / 2 - 12;
	button->y = suby2 - 24;
	button->sizex = 24;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;
}

void buttonEditorToolsHelp(button_t* my)
{
	node_t* node;
	node_t* nextnode;
	button_t* button;
	for ( node = button_l.first; node != NULL; node = nextnode )
	{
		nextnode = node->next;
		button = (button_t*)node->element;
		if ( button->focused )
		{
			list_RemoveNode(button->node);
			continue;
		}
	}
	subwindow = 1;
	if ( newwindow == 16 )
	{
		newwindow = 17;
		subx1 = xres / 2 - 280;
		subx2 = xres / 2 + 280;
		suby1 = yres / 2 - 190;
		suby2 = yres / 2 + 190;

		button = newButton();
		strcpy(button->label, "OK");
		button->sizex = 9 * 12 + 8;
		button->x = xres / 2 - button->sizex - 4;
		button->y = suby2 - 24;
		button->sizey = 16;
		button->action = &buttonCloseSubwindow;
		button->visible = 1;
		button->focused = 1;

		button = newButton();
		strcpy(button->label, "Next Page");
		button->x = xres / 2 + 4;
		button->y = suby2 - 24;
		button->sizex = strlen(button->label) * 12 + 8;
		button->sizey = 16;
		button->action = &buttonEditorToolsHelp;
		button->visible = 1;
		button->focused = 1;

		button = newButton();
		strcpy(button->label, "X");
		button->x = subx2 - 16;
		button->y = suby1;
		button->sizex = 16;
		button->sizey = 16;
		button->action = &buttonCloseSubwindow;
		button->visible = 1;
		button->focused = 1;
	}
	else
	{
		buttonEditorControls(nullptr);
	}
}

void buttonEditorControls(button_t* my)
{
	button_t* button;

	menuVisible = 0;
	subwindow = 1;
	newwindow = 16;
	subx1 = xres / 2 - 250;
	subx2 = xres / 2 + 250;
	suby1 = yres / 2 - 230;
	suby2 = yres / 2 + 230;

	button = newButton();
	strcpy(button->label, "OK");
	button->sizex = 9 * 12 + 8;
	button->x = xres / 2 - button->sizex - 4;
	button->y = suby2 - 24;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "Next Page");
	button->x = xres / 2 + 4;
	button->y = suby2 - 24;
	button->sizex = strlen(button->label) * 12 + 8;
	button->sizey = 16;
	button->action = &buttonEditorToolsHelp;
	button->visible = 1;
	button->focused = 1;

	button = newButton();
	strcpy(button->label, "X");
	button->x = subx2 - 16;
	button->y = suby1;
	button->sizex = 16;
	button->sizey = 16;
	button->action = &buttonCloseSubwindow;
	button->visible = 1;
	button->focused = 1;
}

// Subwindows
void buttonCloseSubwindow(button_t* my)
{
	int c;

	// close window
	selectedEntity[0] = NULL;
	subwindow = 0;
	newwindow = 0;
	openwindow = 0;
	savewindow = 0;
	editproperty = 0;
	strcpy(filename, oldfilename);
}

void buttonOpenNextMap(button_t* my)
{
	buttonCloseSubwindow(my);
	
	updateMapNames();

	std::string searchStr = filename;
	auto find = searchStr.find(".lmp");
	if ( find == std::string::npos )
	{
		searchStr += ".lmp";
	}

	for ( auto it = mapNames.begin(); it != mapNames.end(); )
	{
		if ( (*it) == searchStr )
		{
			++it;
			if ( it != mapNames.end() )
			{
				if ( it->size() > 0 && it->front() != '.' )
				{
					std::string f = *it;
					auto find = f.find(".lmp");
					if ( find != std::string::npos )
					{
						f.erase(find, strlen(".lmp"));
					}
					strcpy(filename, f.c_str());
					buttonOpenConfirm(my);
					return;
				}
			}
		}
		else
		{
			++it;
		}
	}

	strcpy(message, "Unable to open next map, end of list");
	messagetime = 60; // 60*50 ms = 3000 ms (3 seconds)
}

void buttonOpenPrevMap(button_t* my)
{
	buttonCloseSubwindow(my);

	updateMapNames();

	std::string searchStr = filename;
	auto find = searchStr.find(".lmp");
	if ( find == std::string::npos )
	{
		searchStr += ".lmp";
	}

	for ( auto it = mapNames.rbegin(); it != mapNames.rend(); )
	{
		if ( (*it) == searchStr )
		{
			++it;
			if ( it != mapNames.rend() )
			{
				if ( it->size() > 0 && it->front() != '.' )
				{
					std::string f = *it;
					auto find = f.find(".lmp");
					if ( find != std::string::npos )
					{
						f.erase(find, strlen(".lmp"));
					}
					strcpy(filename, f.c_str());
					buttonOpenConfirm(my);
					return;
				}
			}
			break;
		}
		else
		{
			++it;
		}
	}

	strcpy(message, "Unable to open prev map, first of list");
	messagetime = 60; // 60*50 ms = 3000 ms (3 seconds)
}

static bool isCircuitWireForSpriteProperties(const Entity* entity)
{
	return entity
		&& entity->flags[PASSABLE]
		&& entity->flags[INVISIBLE]
		&& entity->flags[NOUPDATE]
		&& (entity->skill[28] == 1 || entity->skill[28] == 2);
}

void buttonSpriteProperties(button_t* my)
{
	button_t* button;
	int c = 0;
	Stat* tmpSpriteStats = NULL;
	int spriteType = 0;
	int spacing = 20;
	int pad_y2;
	int pad_x3;
	int pad_x4;
	char tmpStr[32] = "";
	int itemIndex = 0;

	if ( selectedEntity[0] == NULL && lastSelectedEntity[0] != NULL )
	{
		if ( checkSpriteType(lastSelectedEntity[0]->sprite) != 0
			|| isCircuitWireForSpriteProperties(lastSelectedEntity[0])
			|| lastSelectedEntity[0]->verticalLayerTransitionDelta != 0 )
		{
			selectedEntity[0] = lastSelectedEntity[0];
		}
		else
		{
			strcpy(message, "No properties available for previous sprite.");
			messagetime = 60;
		}
	}

	if ( selectedEntity[0] != NULL )
	{
		editproperty = 0;
		for ( int i = 0; i < (sizeof(spriteProperties) / sizeof(spriteProperties[0])); i++ )
		{
			strcpy(spriteProperties[i], "");
		}

			spriteType = selectedEntity[0]->verticalLayerTransitionDelta != 0
			? 41
			: (isCircuitWireForSpriteProperties(selectedEntity[0])
				? 42 : checkSpriteType(selectedEntity[0]->sprite));
		switch ( spriteType )
		{
			case 1: //monsters
				tmpSpriteStats = selectedEntity[0]->getStats();
				if ( tmpSpriteStats != nullptr )
				{
					if ( exitFromItemWindow == true )
					{
						exitFromItemWindow = false;
						// retreives any modified monster stats, to be restored when window is closed.

						for ( int i = 0; i < sizeof(spriteProperties) / sizeof(spriteProperties[0]); i++ )
						{
							strcpy(spriteProperties[i], tmpSpriteProperties[i]);
						}
					}
					else
					{
						copyMonsterStatToPropertyStrings(tmpSpriteStats);
					}
					inputstr = spriteProperties[0];
					initMonsterPropertiesWindow();
				}
				tmpSpriteStats = NULL;
				break;
			case 2: //chests
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->yaw));
				snprintf(spriteProperties[1], 4, "%d", selectedEntity[0]->skill[9]);
				snprintf(spriteProperties[2], 4, "%d", selectedEntity[0]->chestLocked);
				snprintf(spriteProperties[3], 4, "%d", selectedEntity[0]->chestMimicChance);
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 3;
				subx1 = xres / 2 - 160;
				subx2 = xres / 2 + 160;
				suby1 = yres / 2 - 125;
				suby2 = yres / 2 + 125;
				strcpy(subtext, "Chest Properties:");
				break;
			case 3: //items
				itemSelect = 1;
				snprintf(spriteProperties[0], sizeof(spriteProperties[0]), "%d",
					static_cast<int>(editorItemPropertyValueForStoredValue(
						selectedEntity[0]->skill[10],
						selectedEntity[0]->authoredItemStableID))); // ID
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->skill[11])); //status
				if ( (int)selectedEntity[0]->skill[12] == 10 )
				{
					strcpy(spriteProperties[2], "00"); //bless random
				}
				else
				{
					snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->skill[12])); //bless
				}
				snprintf(spriteProperties[3], 4, "%d", static_cast<int>(selectedEntity[0]->skill[13])); //count
				snprintf(spriteProperties[4], 4, "%d", static_cast<int>(selectedEntity[0]->skill[15])); //identified
				snprintf(spriteProperties[5], 4, "%d", static_cast<int>(selectedEntity[0]->skill[16])); //category if random
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 4;
				slidery = 0;
				subx1 = xres / 2 - 200;
				subx2 = xres / 2 + 200;
				suby1 = yres / 2 - 140;
				suby2 = yres / 2 + 140;
				strcpy(subtext, "Item Properties:");
				break;
			case 4:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->skill[0])); //Monster to Spawn
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->skill[1])); //Qty
				snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->skill[2])); //Time Between Spawns
				snprintf(spriteProperties[3], 4, "%d", static_cast<int>(selectedEntity[0]->skill[3])); //Amount of Spawns 
				snprintf(spriteProperties[4], 4, "%d", static_cast<int>(selectedEntity[0]->skill[4])); //Requires Power
				snprintf(spriteProperties[5], 4, "%d", static_cast<int>(selectedEntity[0]->skill[5])); //Chance to Stop Working
				snprintf(spriteProperties[6], 4, "%d", static_cast<int>(selectedEntity[0]->skill[9])); //Autospawn
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 6;
				subx1 = xres / 2 - 220;
				subx2 = xres / 2 + 220;
				suby1 = yres / 2 - 140;
				suby2 = yres / 2 + 140;
				strcpy(subtext, "Summoning Trap Properties:");
				break;
			case 5:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->yaw)); //Orientation
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->crystalNumElectricityNodes)); //Powered Distance
				snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->crystalTurnReverse)); //Rotation direction
				snprintf(spriteProperties[3], 4, "%d", static_cast<int>(selectedEntity[0]->crystalSpellToActivate)); //Spell to activate
				snprintf(spriteProperties[4], 4, "%d", static_cast<int>(selectedEntity[0]->crystalPowerToActivate)); // power to power
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 7;
				subx1 = xres / 2 - 210;
				subx2 = xres / 2 + 210;
				suby1 = yres / 2 - 145;
				suby2 = yres / 2 + 145;
				strcpy(subtext, "Power Crystal Properties:");
				break;
			case 6:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->leverTimerTicks));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 8;
				subx1 = xres / 2 - 120;
				subx2 = xres / 2 + 120;
				suby1 = yres / 2 - 60;
				suby2 = yres / 2 + 60;
				strcpy(subtext, "Lever Timer Properties:");
				break;
			case 7:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->boulderTrapRefireAmount));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->boulderTrapRefireDelay));
				snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->boulderTrapPreDelay));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 9;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 100;
				suby2 = yres / 2 + 100;
				strcpy(subtext, "Boulder Trap Properties:");
				break;
			case 8:
				snprintf(spriteProperties[0], 2, "%d", static_cast<int>(selectedEntity[0]->pedestalOrbType));
				snprintf(spriteProperties[1], 2, "%d", static_cast<int>(selectedEntity[0]->pedestalHasOrb));
				snprintf(spriteProperties[2], 2, "%d", static_cast<int>(selectedEntity[0]->pedestalInvertedPower));
				snprintf(spriteProperties[3], 2, "%d", static_cast<int>(selectedEntity[0]->pedestalInGround));
				snprintf(spriteProperties[4], 2, "%d", static_cast<int>(selectedEntity[0]->pedestalLockOrb));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 10;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 110;
				suby2 = yres / 2 + 110;
				strcpy(subtext, "Pedestal Properties:");
				break;
			case 9:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->teleporterX));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->teleporterY));
				snprintf(spriteProperties[2], 2, "%d", static_cast<int>(selectedEntity[0]->teleporterType));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 11;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 100;
				suby2 = yres / 2 + 100;
				strcpy(subtext, "Teleporter Properties:");
				break;
			case 10:
				snprintf(spriteProperties[0], 5, "%d", static_cast<int>(selectedEntity[0]->ceilingTileModel));
				snprintf(spriteProperties[1], 5, "%d", static_cast<int>(selectedEntity[0]->ceilingTileDir));
				snprintf(spriteProperties[2], 5, "%d", static_cast<int>(selectedEntity[0]->ceilingTileAllowTrap));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->ceilingTileBreakable));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 12;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 100;
				suby2 = yres / 2 + 100;
				strcpy(subtext, "Ceiling Tile Properties:");
				break;
			case 11:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->spellTrapType));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->spellTrapRefire));
				snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->spellTrapLatchPower));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->spellTrapFloorTile));
				snprintf(spriteProperties[4], 4, "%d", static_cast<int>(selectedEntity[0]->spellTrapRefireRate));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 13;
				subx1 = xres / 2 - 200;
				subx2 = xres / 2 + 200;
				suby1 = yres / 2 - 110;
				suby2 = yres / 2 + 110;
				strcpy(subtext, "Spell Trap Properties:");
				break;
			case 12:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->furnitureDir));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 14;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 60;
				suby2 = yres / 2 + 60;
				strcpy(subtext, "Furniture Properties:");
				break;
			case 13:
			{
				snprintf(spriteProperties[0], 5, "%d", static_cast<int>(selectedEntity[0]->floorDecorationModel));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->floorDecorationRotation));
				snprintf(spriteProperties[2], 5, "%d", static_cast<int>(selectedEntity[0]->floorDecorationHeightOffset));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->floorDecorationXOffset));
				snprintf(spriteProperties[4], 5, "%d", static_cast<int>(selectedEntity[0]->floorDecorationYOffset));
				snprintf(spriteProperties[5], 5, "%d", static_cast<int>(selectedEntity[0]->floorDecorationDestroyIfNoWall));
				char buf[256] = "";
				int totalChars = 0;
				for ( int i = 8; i < 60; ++i )
				{
					if ( selectedEntity[0]->skill[i] != 0 && i != 28 ) // skill[28] is circuit status.
					{
						for ( int c = 0; c < 4; ++c )
						{
							if ( static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF) == '\0'
								&& i != 59 && selectedEntity[0]->skill[i + 1] != 0 )
							{
								// don't add '\0' termination unless the next skill slot is empty as we have more data to read.
							}
							else
							{
								buf[totalChars] = static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF);
								++totalChars;
							}
						}
					}
				}
				if ( buf[totalChars] != '\0' )
				{
					buf[totalChars] = '\0';
				}
				strncpy(spriteProperties[6], buf, 48);
				strncpy(spriteProperties[7], buf + 48, 48);
				strncpy(spriteProperties[8], buf + 96, 48);
				strncpy(spriteProperties[9], buf + 144, 48);
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 15;
				subx1 = xres / 2 - 200;
				subx2 = xres / 2 + 200;
				suby1 = yres / 2 - 190;
				suby2 = yres / 2 + 190;
				strcpy(subtext, "Decoration Model Properties:");
				break;
			}
			case 14:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->soundSourceToPlay));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->soundSourceVolume));
				snprintf(spriteProperties[2], 2, "%d", static_cast<int>(selectedEntity[0]->soundSourceLatchOn));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->soundSourceDelay));
				snprintf(spriteProperties[4], 2, "%d", static_cast<int>(selectedEntity[0]->soundSourceOrigin));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 18;
				subx1 = xres / 2 - 230;
				subx2 = xres / 2 + 230;
				suby1 = yres / 2 - 112;
				suby2 = yres / 2 + 112;
				strcpy(subtext, "Sound Source Properties:");
				break;
			case 15:
				snprintf(spriteProperties[0], 2, "%d", static_cast<int>(selectedEntity[0]->lightSourceAlwaysOn));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->lightSourceBrightness));
				snprintf(spriteProperties[2], 2, "%d", static_cast<int>(selectedEntity[0]->lightSourceInvertPower));
				snprintf(spriteProperties[3], 2, "%d", static_cast<int>(selectedEntity[0]->lightSourceLatchOn));
				snprintf(spriteProperties[4], 3, "%d", static_cast<int>(selectedEntity[0]->lightSourceRadius));
				snprintf(spriteProperties[5], 2, "%d", static_cast<int>(selectedEntity[0]->lightSourceFlicker));
				snprintf(spriteProperties[6], 5, "%d", static_cast<int>(selectedEntity[0]->lightSourceDelay));
				snprintf(spriteProperties[7], 4, "%d", static_cast<int>((selectedEntity[0]->lightSourceRGB & 0xFF)));
				snprintf(spriteProperties[8], 4, "%d", static_cast<int>((selectedEntity[0]->lightSourceRGB >> 8) & 0xFF));
				snprintf(spriteProperties[9], 4, "%d", static_cast<int>((selectedEntity[0]->lightSourceRGB >> 16) & 0xFF));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 19;
				subx1 = xres / 2 - 200;
				subx2 = xres / 2 + 200;
				suby1 = yres / 2 - 160;
				suby2 = yres / 2 + 160;
				strcpy(subtext, "Light Source Properties:");
				break;
			case 16:
			{
				Uint32 r = (Uint32)(selectedEntity[0]->textSourceColorRGB >> 16) & 0xFF;
				Uint32 g = (Uint32)(selectedEntity[0]->textSourceColorRGB >> 8) & 0xFF;
				Uint32 b = (Uint32)(selectedEntity[0]->textSourceColorRGB >> 0) & 0xFF;
				snprintf(spriteProperties[0], 4, "%d", r);
				snprintf(spriteProperties[1], 4, "%d", g);
				snprintf(spriteProperties[2], 4, "%d", b);
				char buf[256] = "";
				int totalChars = 0;
				for ( int i = 4; i < 60; ++i )
				{
					if ( selectedEntity[0]->skill[i] != 0 && i != 28 ) // skill[28] is circuit status.
					{
						for ( int c = 0; c < 4; ++c )
						{
							if ( static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF) == '\0'
								&& i != 59 && selectedEntity[0]->skill[i + 1] != 0 )
							{
								// don't add '\0' termination unless the next skill slot is empty as we have more data to read.
							}
							else
							{
								buf[totalChars] = static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF);
								++totalChars;
							}
						}
					}
				}
				if ( buf[totalChars] != '\0' )
				{
					buf[totalChars] = '\0';
				}
				strncpy(spriteProperties[3], buf, 48);
				strncpy(spriteProperties[4], buf + 48, 48);
				strncpy(spriteProperties[5], buf + 96, 48);
				strncpy(spriteProperties[6], buf + 144, 48);
				strncpy(spriteProperties[7], buf + 192, 48);
				snprintf(spriteProperties[8], 5, "%d", static_cast<int>(selectedEntity[0]->textSourceDelay));
				snprintf(spriteProperties[9], 2, "%d", static_cast<int>((selectedEntity[0]->textSourceVariables4W >> 8) & 0xFF));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 20;
				subx1 = xres / 2 - 200;
				subx2 = xres / 2 + 200;
				suby1 = yres / 2 - 140;
				suby2 = yres / 2 + 140;
				strcpy(subtext, "Text Source Properties:");
				break;
			}
			case 17:
				snprintf(spriteProperties[0], 2, "%d", static_cast<int>(selectedEntity[0]->signalInputDirection));
				snprintf(spriteProperties[1], 5, "%d", static_cast<int>(selectedEntity[0]->signalActivateDelay));
				snprintf(spriteProperties[2], 5, "%d", static_cast<int>(selectedEntity[0]->signalTimerInterval));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->signalTimerRepeatCount));
				snprintf(spriteProperties[4], 2, "%d", static_cast<int>(selectedEntity[0]->signalTimerLatchInput));
				snprintf(spriteProperties[5], 2, "%d", static_cast<int>(selectedEntity[0]->signalInvertOutput));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 21;
				subx1 = xres / 2 - 220;
				subx2 = xres / 2 + 220;
				suby1 = yres / 2 - 120;
				suby2 = yres / 2 + 120;
				strcpy(subtext, "Signal Timer Properties:");
				break;
			case 18: // custom portal
			{
				snprintf(spriteProperties[0], 5, "%d", static_cast<int>(selectedEntity[0]->portalCustomSprite));
				snprintf(spriteProperties[1], 2, "%d", static_cast<int>(selectedEntity[0]->portalCustomSpriteAnimationFrames));
				snprintf(spriteProperties[2], 5, "%d", static_cast<int>(selectedEntity[0]->portalCustomZOffset));
				snprintf(spriteProperties[3], 3, "%d", static_cast<int>(selectedEntity[0]->portalCustomLevelsToJump));
				snprintf(spriteProperties[5], 2, "%d", static_cast<int>(selectedEntity[0]->portalCustomRequiresPower));
				snprintf(spriteProperties[6], 2, "%d", static_cast<int>((selectedEntity[0]->portalNotSecret ? 0 : 1)));
				snprintf(
					spriteProperties[7],
					4,
					"%d",
					static_cast<int>(
						selectedEntity[0]->portalCustomRequirementMode
					)
				);

				snprintf(
					spriteProperties[8],
					8,
					"%d",
					static_cast<int>(
						selectedEntity[0]->portalCustomRequiredRace
					)
				);

				snprintf(
					spriteProperties[9],
					8,
					"%d",
					static_cast<int>(
						selectedEntity[0]->portalCustomRequiredClass
					)
				);
				snprintf(
					spriteProperties[10],
					2,
					"%d",
					static_cast<int>(
						selectedEntity[0]->portalCustomActivateOnPower
					)
				);
				snprintf(
					spriteProperties[11],
					8,
					"%d",
					static_cast<int>(
						selectedEntity[0]->portalCustomTunnelID
					)
				);

				snprintf(
					spriteProperties[12],
					8,
					"%d",
					static_cast<int>(
						selectedEntity[0]->portalCustomDestinationTunnelID
					)
				);

				char buf[64] = "";
				int totalChars = 0;
				for ( int i = 11; i <= 18 && totalChars < static_cast<int>(sizeof(buf)) - 1; ++i )
				{
					if ( selectedEntity[0]->skill[i] != 0 && i != 28 ) // skill[28] is circuit status.
					{
						for ( int c = 0; c < 4 && totalChars < static_cast<int>(sizeof(buf)) - 1; ++c )
						{
							const char value = static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF);
							if ( value == '\0' && i != 18 && selectedEntity[0]->skill[i + 1] != 0 )
							{
								// Keep reading packed map-name bytes from the next skill slot.
								continue;
							}
							buf[totalChars++] = value;
						}
					}
				}
				buf[std::min(totalChars, static_cast<int>(sizeof(buf)) - 1)] = '\0';
				snprintf(spriteProperties[4], sizeof(spriteProperties[4]), "%s", buf);

				editproperty = 0;
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 22;
				subx1 = xres / 2 - 220;
				subx2 = xres / 2 + 220;
				suby1 = yres / 2 - 250;
				suby2 = yres / 2 + 250;
				strcpy(subtext, "Custom Exit Properties:");
				break;
			}
			case 19: // tables
				snprintf(spriteProperties[0], 3, "%d", static_cast<int>(selectedEntity[0]->furnitureDir));
				snprintf(spriteProperties[1], 3, "%d", static_cast<int>(selectedEntity[0]->furnitureTableSpawnChairs));
				snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->furnitureTableRandomItemChance));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 23;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 100;
				suby2 = yres / 2 + 100;
				strcpy(subtext, "Table Properties:");
				break;
			case 20: // readablebook
			{
				snprintf(spriteProperties[0], 3, "%d", static_cast<int>(selectedEntity[0]->skill[11])); // status
				if ( (int)selectedEntity[0]->skill[12] == 10 )
				{
					strcpy(spriteProperties[1], "00"); //bless random
				}
				else
				{
					snprintf(spriteProperties[1], 3, "%d", static_cast<int>(selectedEntity[0]->skill[12])); //bless
				}
				snprintf(spriteProperties[2], 3, "%d", static_cast<int>(selectedEntity[0]->skill[15])); // identified
				char buf[64] = "";
				int totalChars = 0;
				for ( int i = 40; i <= 52; ++i )
				{
					if ( selectedEntity[0]->skill[i] != 0 && i != 28 ) // skill[28] is circuit status.
					{
						for ( int c = 0; c < 4; ++c )
						{
							if ( static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF) == '\0'
								&& i != 52 && selectedEntity[0]->skill[i + 1] != 0 )
							{
								// don't add '\0' termination unless the next skill slot is empty as we have more data to read.
							}
							else
							{
								buf[totalChars] = static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF);
								++totalChars;
							}
						}
					}
				}
				if ( buf[totalChars] != '\0' )
				{
					buf[totalChars] = '\0';
				}
				strncpy(spriteProperties[3], buf, 32);

				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 24;
				subx1 = xres / 2 - 220;
				subx2 = xres / 2 + 220;
				suby1 = yres / 2 - 110;
				suby2 = yres / 2 + 110;
				strcpy(subtext, "Readable Book Properties:");
			}
				break;
			case 21:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->doorForceLockedUnlocked));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->doorDisableLockpicks));
				snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->doorDisableOpening));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 26;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 100;
				suby2 = yres / 2 + 100;
				strcpy(subtext, "Door Properties:");
				break;
			case 32:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->doorUnlockWhenPowered));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->doorDisableLockpicks));
				snprintf(spriteProperties[2], 4, "%d", static_cast<int>(selectedEntity[0]->doorDisableOpening));
				snprintf(spriteProperties[3], 4, "%d", static_cast<int>(selectedEntity[0]->doorForceLockedUnlocked));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 36;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 100;
				suby2 = yres / 2 + 100;
				strcpy(subtext, "Iron Door Properties:");
				break;
			case 22:
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->gateDisableOpening));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 27;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 60;
				suby2 = yres / 2 + 60;
				strcpy(subtext, "Gate Properties:");
				break;
			case 23: // player spawn
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->playerStartDir));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 28;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 60;
				suby2 = yres / 2 + 60;
				strcpy(subtext, "Player Spawn Properties:");
				break;
			case 24: // statue
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->statueDir));
				snprintf(spriteProperties[1], 32, "%d", static_cast<int>(selectedEntity[0]->statueId));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 29;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 60;
				suby2 = yres / 2 + 60;
				strcpy(subtext, "Statue Properties:");
				break;
			case 25: // teleport shrine
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->shrineDir));
				snprintf(spriteProperties[1], 5, "%d", static_cast<int>(selectedEntity[0]->shrineZ));
				snprintf(spriteProperties[2], 5, "%d", static_cast<int>(selectedEntity[0]->shrineDestXOffset));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->shrineDestYOffset));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 30;
				subx1 = xres / 2 - 220;
				subx2 = xres / 2 + 220;
				suby1 = yres / 2 - 90;
				suby2 = yres / 2 + 90;
				strcpy(subtext, "Teleport Shrine Properties:");
				break;
			case 26: // spell shrine
				snprintf(spriteProperties[0], 4, "%d", static_cast<int>(selectedEntity[0]->shrineDir));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->shrineZ));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 30;
				subx1 = xres / 2 - 220;
				subx2 = xres / 2 + 220;
				suby1 = yres / 2 - 60;
				suby2 = yres / 2 + 60;
				strcpy(subtext, "Spell Shrine Properties:");
				break;
			case 27:
			{
				snprintf(spriteProperties[0], 5, "%d", static_cast<int>(selectedEntity[0]->colliderDecorationModel));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->colliderDecorationRotation));
				snprintf(spriteProperties[2], 5, "%d", static_cast<int>(selectedEntity[0]->colliderDecorationHeightOffset));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->colliderDecorationXOffset));
				snprintf(spriteProperties[4], 5, "%d", static_cast<int>(selectedEntity[0]->colliderDecorationYOffset));
				snprintf(spriteProperties[5], 5, "%d", static_cast<int>(selectedEntity[0]->colliderHasCollision));
				snprintf(spriteProperties[6], 4, "%d", static_cast<int>(selectedEntity[0]->colliderSizeX));
				snprintf(spriteProperties[7], 4, "%d", static_cast<int>(selectedEntity[0]->colliderSizeY));
				snprintf(spriteProperties[8], 5, "%d", static_cast<int>(selectedEntity[0]->colliderMaxHP));
				snprintf(spriteProperties[9], 4, "%d", static_cast<int>(selectedEntity[0]->colliderDiggable));
				snprintf(spriteProperties[10], 4, "%d", static_cast<int>(selectedEntity[0]->colliderDamageTypes));

				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 31;
				subx1 = xres / 2 - 200;
				subx2 = xres / 2 + 200;
				suby1 = yres / 2 - 220;
				suby2 = yres / 2 + 220;
				strcpy(subtext, "Collider Model Properties:");
				break;
			}
			case 28:
				snprintf(spriteProperties[0], 2, "%d", static_cast<int>(selectedEntity[0]->signalInputDirection));
				snprintf(spriteProperties[1], 5, "%d", static_cast<int>(selectedEntity[0]->signalActivateDelay));
				snprintf(spriteProperties[2], 5, "%d", static_cast<int>(selectedEntity[0]->signalTimerInterval));
				snprintf(spriteProperties[3], 5, "%d", static_cast<int>(selectedEntity[0]->signalTimerRepeatCount));
				snprintf(spriteProperties[4], 2, "%d", static_cast<int>(selectedEntity[0]->signalTimerLatchInput));
				snprintf(spriteProperties[5], 2, "%d", static_cast<int>(selectedEntity[0]->signalInvertOutput));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 32;
				subx1 = xres / 2 - 220;
				subx2 = xres / 2 + 220;
				suby1 = yres / 2 - 120;
				suby2 = yres / 2 + 120;
				strcpy(subtext, "AND Gate Properties:");
				break;
		
			case 29: // pressure plate
				snprintf(
					spriteProperties[0],
					4,
					"%d",
					static_cast<int>(
						selectedEntity[0]->pressurePlateTriggerType
					)
				);

				snprintf(
					spriteProperties[1],
					4,
					"%d",
					static_cast<int>(
						selectedEntity[0]->pressurePlateRequirementMode
					)
				);

				snprintf(
					spriteProperties[2],
					8,
					"%d",
					static_cast<int>(
						selectedEntity[0]->pressurePlateRequiredRace
					)
				);

				snprintf(
					spriteProperties[3],
					8,
					"%d",
					static_cast<int>(
						selectedEntity[0]->pressurePlateRequiredClass
					)
				);

				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 33;

				subx1 = xres / 2 - 190;
				subx2 = xres / 2 + 190;
				suby1 = yres / 2 - 100;
				suby2 = yres / 2 + 100;

				strcpy(subtext, "Pressure Plate Properties:");
				break;
			case 30:
				snprintf(spriteProperties[0], 2, "%d", static_cast<int>(selectedEntity[0]->wallLockMaterial));
				snprintf(spriteProperties[1], 2, "%d", static_cast<int>(selectedEntity[0]->wallLockInvertPower));
				snprintf(spriteProperties[2], 2, "%d", static_cast<int>(selectedEntity[0]->wallLockTurnable));
				snprintf(spriteProperties[3], 4, "%d", static_cast<int>(selectedEntity[0]->wallLockPickable));
				snprintf(spriteProperties[4], 2, "%d", static_cast<int>(selectedEntity[0]->wallLockPickableSkeletonKey));
				snprintf(spriteProperties[5], 2, "%d", static_cast<int>(selectedEntity[0]->wallLockAutoGenKey));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 34;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 120;
				suby2 = yres / 2 + 120;
				strcpy(subtext, "Wall Lock Properties:");
				break;
			case 31:
				snprintf(spriteProperties[0], 2, "%d", static_cast<int>(selectedEntity[0]->wallLockInvertPower));
				snprintf(spriteProperties[1], 4, "%d", static_cast<int>(selectedEntity[0]->wallLockTimer));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 35;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 90;
				suby2 = yres / 2 + 90;
				strcpy(subtext, "Wall Button Properties:");
				break;
			case 33:
				snprintf(spriteProperties[0], 2, "%d", static_cast<int>(selectedEntity[0]->skill[0]));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 37;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 90;
				suby2 = yres / 2 + 90;
				strcpy(subtext, "Wind Properties:");
				break;
			case 41: // authored vertical-layer stair, decoration-compatible properties
				snprintf(spriteProperties[0], 8, "%d",
					static_cast<int>(selectedEntity[0]->verticalLayerTransitionModel));
				snprintf(spriteProperties[1], 4, "%d",
					static_cast<int>(selectedEntity[0]->verticalLayerTransitionRotation));
				snprintf(spriteProperties[2], 5, "%d",
					static_cast<int>(selectedEntity[0]->floorDecorationHeightOffset));
				snprintf(spriteProperties[3], 5, "%d",
					static_cast<int>(selectedEntity[0]->floorDecorationXOffset));
				snprintf(spriteProperties[4], 5, "%d",
					static_cast<int>(selectedEntity[0]->floorDecorationYOffset));
				snprintf(spriteProperties[5], 5, "%d",
					static_cast<int>(selectedEntity[0]->floorDecorationDestroyIfNoWall));
				// Stair fields 6..10 are numeric. Leave packed interaction text untouched.
				snprintf(spriteProperties[6], sizeof(spriteProperties[6]), "%d",
					static_cast<int>(selectedEntity[0]->verticalLayerTransitionDelta));
				snprintf(spriteProperties[7], sizeof(spriteProperties[7]), "%d",
					static_cast<int>(selectedEntity[0]->verticalLayerTransitionScalePercent));
				snprintf(spriteProperties[8], sizeof(spriteProperties[8]), "%d",
					static_cast<int>(selectedEntity[0]->verticalLayerTransitionPitch));
				snprintf(spriteProperties[9], sizeof(spriteProperties[9]), "%d",
					static_cast<int>(selectedEntity[0]->verticalLayerTransitionRoll));
				snprintf(spriteProperties[10], sizeof(spriteProperties[10]), "%d",
					static_cast<int>(selectedEntity[0]->verticalLayerTransitionYawDegrees));
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				// Reuse the exact floor-decoration property page so stairs expose
				// model, direction, height/X/Y offsets and wall attachment.
				newwindow = 15;
				subx1 = xres / 2 - 200;
				subx2 = xres / 2 + 200;
				suby1 = yres / 2 - 220;
				suby2 = yres / 2 + 220;
				strcpy(subtext, "Z Stair Properties:");
				break;
			case 42: // insulated wire
				snprintf(spriteProperties[0], sizeof(spriteProperties[0]), "%d",
					selectedEntity[0]->skill[29] != 0 ? 1 : 0);
				inputstr = spriteProperties[0];
				cursorflash = ticks;
				menuVisible = 0;
				subwindow = 1;
				newwindow = 37;
				subx1 = xres / 2 - 170;
				subx2 = xres / 2 + 170;
				suby1 = yres / 2 - 90;
				suby2 = yres / 2 + 90;
				strcpy(subtext, "Wire Properties:");
				break;
			default:
				strcpy(message, "No properties available for current sprite.");
				messagetime = 60;
			break;
		}
		//remaining buttons
		switch ( spriteType )
		{
			case 1: //monsters
				tmpSpriteStats = selectedEntity[0]->getStats();
				if ( tmpSpriteStats != nullptr )
				{

					butMonsterOK = newButton();
					strcpy(butMonsterOK->label, "  OK  ");
					butMonsterOK->x = subx2 - 64;
					butMonsterOK->y = suby2 - 48;
					butMonsterOK->sizex = 56;
					butMonsterOK->sizey = 16;
					butMonsterOK->action = &buttonSpritePropertiesConfirm;
					butMonsterOK->visible = 1;
					butMonsterOK->focused = 1;

					butMonsterCancel = newButton();
					strcpy(butMonsterCancel->label, "Cancel");
					butMonsterCancel->x = subx2 - 64;
					butMonsterCancel->y = suby2 - 24;
					butMonsterCancel->sizex = 56;
					butMonsterCancel->sizey = 16;
					butMonsterCancel->action = &buttonCloseSpriteSubwindow;
					butMonsterCancel->visible = 1;
					butMonsterCancel->focused = 1;

					butMonsterX = newButton();
					strcpy(butMonsterX->label, "X");
					butMonsterX->x = subx2 - 16;
					butMonsterX->y = suby1;
					butMonsterX->sizex = 16;
					butMonsterX->sizey = 16;
					butMonsterX->action = &buttonCloseSpriteSubwindow;
					butMonsterX->visible = 1;
					butMonsterX->focused = 1;

					pad_y2 = suby1 + 28 + 2 * spacing;
					pad_x3 = 40;
					pad_x4 = subx2 - 112;
					itemIndex = 0;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}

					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterHelm = newButton();
						strcpy(butMonsterHelm->label, tmpStr);
						butMonsterHelm->x = pad_x4 - 10;
						butMonsterHelm->y = pad_y2 + spacing - 4;
						butMonsterHelm->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterHelm->sizey = 16;
						butMonsterHelm->action = &buttonMonsterItems;
						butMonsterHelm->visible = 1;
						butMonsterHelm->focused = 1;
					}

					pad_y2 += spacing * 2;
					itemIndex = 6;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterAmulet = newButton();
						strcpy(butMonsterAmulet->label, tmpStr);
						butMonsterAmulet->x = pad_x4 - 10;
						butMonsterAmulet->y = pad_y2 + spacing - 4;
						butMonsterAmulet->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterAmulet->sizey = 16;
						butMonsterAmulet->action = &buttonMonsterItems;
						butMonsterAmulet->visible = 1;
						butMonsterAmulet->focused = 1;
					}

					pad_y2 += spacing * 2;
					itemIndex = 3;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterArmor = newButton();
						strcpy(butMonsterArmor->label, tmpStr);
						butMonsterArmor->x = pad_x4 - 10;
						butMonsterArmor->y = pad_y2 + spacing - 4;
						butMonsterArmor->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterArmor->sizey = 16;
						butMonsterArmor->action = &buttonMonsterItems;
						butMonsterArmor->visible = 1;
						butMonsterArmor->focused = 1;
					}

					pad_y2 += spacing * 2;
					itemIndex = 4;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterBoots = newButton();
						strcpy(butMonsterBoots->label, tmpStr);
						butMonsterBoots->x = pad_x4 - 10;
						butMonsterBoots->y = pad_y2 + spacing - 4;
						butMonsterBoots->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterBoots->sizey = 16;
						butMonsterBoots->action = &buttonMonsterItems;
						butMonsterBoots->visible = 1;
						butMonsterBoots->focused = 1;
					}

					pad_y2 = suby1 + 28 + 2 * spacing; //reset y coord
					pad_y2 += 16;
					pad_x4 -= 64;
					itemIndex = 7;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}

					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterCloak = newButton();
						strcpy(butMonsterCloak->label, tmpStr);
						butMonsterCloak->x = pad_x4 - 10;
						butMonsterCloak->y = pad_y2 + spacing - 4;
						butMonsterCloak->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterCloak->sizey = 16;
						butMonsterCloak->action = &buttonMonsterItems;
						butMonsterCloak->visible = 1;
						butMonsterCloak->focused = 1;
					}
					
					pad_x4 += 64 * 2;
					itemIndex = 8;

					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}

					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterMask = newButton();
						strcpy(butMonsterMask->label, tmpStr);
						butMonsterMask->x = pad_x4 - 10;
						butMonsterMask->y = pad_y2 + spacing - 4;
						butMonsterMask->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterMask->sizey = 16;
						butMonsterMask->action = &buttonMonsterItems;
						butMonsterMask->visible = 1;
						butMonsterMask->focused = 1;
					}

					pad_y2 += spacing * 2;
					itemIndex = 2;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterShield = newButton();
						strcpy(butMonsterShield->label, tmpStr);
						butMonsterShield->x = pad_x4 - 10;
						butMonsterShield->y = pad_y2 + spacing - 4;
						butMonsterShield->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterShield->sizey = 16;
						butMonsterShield->action = &buttonMonsterItems;
						butMonsterShield->visible = 1;
						butMonsterShield->focused = 1;
					}

					pad_x4 -= 64 * 2;
					itemIndex = 1;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterWeapon = newButton();
						strcpy(butMonsterWeapon->label, tmpStr);
						butMonsterWeapon->x = pad_x4 - 10;
						butMonsterWeapon->y = pad_y2 + spacing - 4;
						butMonsterWeapon->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterWeapon->sizey = 16;
						butMonsterWeapon->action = &buttonMonsterItems;
						butMonsterWeapon->visible = 1;
						butMonsterWeapon->focused = 1;
					}

					pad_y2 += spacing * 2;
					itemIndex = 5;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}

					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterRing = newButton();
						strcpy(butMonsterRing->label, tmpStr);
						butMonsterRing->x = pad_x4 - 10;
						butMonsterRing->y = pad_y2 + spacing - 4;
						butMonsterRing->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterRing->sizey = 16;
						butMonsterRing->action = &buttonMonsterItems;
						butMonsterRing->visible = 1;
						butMonsterRing->focused = 1;
					}
					pad_x4 += 64 * 2;
					itemIndex = 9;
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					if ( canWearEquip(selectedEntity[0], itemIndex) )
					{
						butMonsterGloves = newButton();
						strcpy(butMonsterGloves->label, tmpStr);
						butMonsterGloves->x = pad_x4 - 10;
						butMonsterGloves->y = pad_y2 + spacing - 4;
						butMonsterGloves->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
						butMonsterGloves->sizey = 16;
						butMonsterGloves->action = &buttonMonsterItems;
						butMonsterGloves->visible = 1;
						butMonsterGloves->focused = 1;
					}
					
					pad_y2 += 32 + spacing * 2;
					const int activeInventorySlots = getMonsterInventoryActiveCount(tmpSpriteStats);
					monsterInventoryPage = std::min(monsterInventoryPage, (activeInventorySlots - 1) / 6);
					itemIndex = 10 + std::min(ITEM_SLOT_INVENTORY_COUNT - 1, monsterInventoryPage * 6 + 2);
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					butMonsterItem3 = newButton();
					strcpy(butMonsterItem3->label, tmpStr);
					butMonsterItem3->x = pad_x4 - 10;
					butMonsterItem3->y = pad_y2 + spacing + 4;
					butMonsterItem3->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
					butMonsterItem3->sizey = 16;
					butMonsterItem3->action = &buttonMonsterItems;
					butMonsterItem3->visible = monsterInventoryPage * 6 + 2 < activeInventorySlots;
					butMonsterItem3->focused = 1;

					itemIndex = 10 + std::min(ITEM_SLOT_INVENTORY_COUNT - 1, monsterInventoryPage * 6 + 5);
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					butMonsterItem6 = newButton();
					strcpy(butMonsterItem6->label, tmpStr);
					butMonsterItem6->x = pad_x4 - 10;
					butMonsterItem6->y = pad_y2 + 2 * spacing + 4;
					butMonsterItem6->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
					butMonsterItem6->sizey = 16;
					butMonsterItem6->action = &buttonMonsterItems;
					butMonsterItem6->visible = monsterInventoryPage * 6 + 5 < activeInventorySlots;
					butMonsterItem6->focused = 1;

					pad_x4 -= 64;
					itemIndex = 10 + std::min(ITEM_SLOT_INVENTORY_COUNT - 1, monsterInventoryPage * 6 + 1);
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					butMonsterItem2 = newButton();
					strcpy(butMonsterItem2->label, tmpStr);
					butMonsterItem2->x = pad_x4 - 10;
					butMonsterItem2->y = pad_y2 + spacing + 4;
					butMonsterItem2->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
					butMonsterItem2->sizey = 16;
					butMonsterItem2->action = &buttonMonsterItems;
					butMonsterItem2->visible = monsterInventoryPage * 6 + 1 < activeInventorySlots;
					butMonsterItem2->focused = 1;

					itemIndex = 10 + std::min(ITEM_SLOT_INVENTORY_COUNT - 1, monsterInventoryPage * 6 + 4);
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					butMonsterItem5 = newButton();
					strcpy(butMonsterItem5->label, tmpStr);
					butMonsterItem5->x = pad_x4 - 10;
					butMonsterItem5->y = pad_y2 + 2 * spacing + 4;
					butMonsterItem5->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
					butMonsterItem5->sizey = 16;
					butMonsterItem5->action = &buttonMonsterItems;
					butMonsterItem5->visible = monsterInventoryPage * 6 + 4 < activeInventorySlots;
					butMonsterItem5->focused = 1;

					pad_x4 -= 64;
					itemIndex = 10 + std::min(ITEM_SLOT_INVENTORY_COUNT - 1, monsterInventoryPage * 6 + 0);
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					}
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					butMonsterItem1 = newButton();
					strcpy(butMonsterItem1->label, tmpStr);
					butMonsterItem1->x = pad_x4 - 10;
					butMonsterItem1->y = pad_y2 + spacing + 4;
					butMonsterItem1->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
					butMonsterItem1->sizey = 16;
					butMonsterItem1->action = &buttonMonsterItems;
					butMonsterItem1->visible = monsterInventoryPage * 6 + 0 < activeInventorySlots;
					butMonsterItem1->focused = 1;

					itemIndex = 10 + std::min(ITEM_SLOT_INVENTORY_COUNT - 1, monsterInventoryPage * 6 + 3);
					if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 0 )
					{
						strcpy(tmpStr, "NULL");
					} 
					else if ( tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES] == 1 )
					{
						strcpy(tmpStr, "RAND");
					}
					else
					{
						snprintf(tmpStr, 4, "%d", tmpSpriteStats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES]);
					}
					butMonsterItem4 = newButton();
					strcpy(butMonsterItem4->label, tmpStr);
					butMonsterItem4->x = pad_x4 - 10;
					butMonsterItem4->y = pad_y2 + 2 * spacing + 4;
					butMonsterItem4->sizex = pad_x4 + pad_x3 - (pad_x4 - 10);
					butMonsterItem4->sizey = 16;
					butMonsterItem4->action = &buttonMonsterItems;
					butMonsterItem4->visible = monsterInventoryPage * 6 + 3 < activeInventorySlots;
					butMonsterItem4->focused = 1;

					butMonsterInventoryPrev = newButton();
					strcpy(butMonsterInventoryPrev->label, "< Previous");
					butMonsterInventoryPrev->x = pad_x4 - 10;
					butMonsterInventoryPrev->y = pad_y2 + 2 * spacing + 24;
					butMonsterInventoryPrev->sizex = 80;
					butMonsterInventoryPrev->sizey = 16;
					butMonsterInventoryPrev->action = &buttonMonsterInventoryPrevPage;
					butMonsterInventoryPrev->visible = monsterInventoryPage > 0;
					butMonsterInventoryPrev->focused = 1;

					butMonsterInventoryNext = newButton();
					strcpy(butMonsterInventoryNext->label, "Next >");
					butMonsterInventoryNext->x = pad_x4 + 78;
					butMonsterInventoryNext->y = pad_y2 + 2 * spacing + 24;
					butMonsterInventoryNext->sizex = 64;
					butMonsterInventoryNext->sizey = 16;
					butMonsterInventoryNext->action = &buttonMonsterInventoryNextPage;
					butMonsterInventoryNext->visible = monsterInventoryPage < (activeInventorySlots - 1) / 6;
					butMonsterInventoryNext->focused = 1;

					butMonsterInventoryAddSlot = newButton();
					strcpy(butMonsterInventoryAddSlot->label, "Add Slot");
					butMonsterInventoryAddSlot->x = pad_x4 - 10;
					butMonsterInventoryAddSlot->y = pad_y2 + 2 * spacing + 42;
					butMonsterInventoryAddSlot->sizex = 64;
					butMonsterInventoryAddSlot->sizey = 16;
					butMonsterInventoryAddSlot->action = &buttonMonsterInventoryAddSlot;
					butMonsterInventoryAddSlot->visible = activeInventorySlots < ITEM_SLOT_INVENTORY_COUNT;
					butMonsterInventoryAddSlot->focused = 1;

					butMonsterInventoryRemoveSlot = newButton();
					strcpy(butMonsterInventoryRemoveSlot->label,
						monsterInventoryRemoveConfirm ? "Confirm Remove" : "Remove Slot");
					butMonsterInventoryRemoveSlot->x = pad_x4 + 62;
					butMonsterInventoryRemoveSlot->y = pad_y2 + 2 * spacing + 42;
					butMonsterInventoryRemoveSlot->sizex = monsterInventoryRemoveConfirm ? 112 : 96;
					butMonsterInventoryRemoveSlot->sizey = 16;
					butMonsterInventoryRemoveSlot->action = &buttonMonsterInventoryRemoveSlot;
					butMonsterInventoryRemoveSlot->visible = activeInventorySlots > 1;
					butMonsterInventoryRemoveSlot->focused = 1;

					butMonsterInventorySaveTemplate = newButton();
					strcpy(butMonsterInventorySaveTemplate->label, "Inv Files");
					butMonsterInventorySaveTemplate->x = pad_x4 - 18;
					butMonsterInventorySaveTemplate->y =
						suby1 + MONSTER_INVENTORY_FILE_BUTTON_Y_OFFSET;
					butMonsterInventorySaveTemplate->sizex = 88;
					butMonsterInventorySaveTemplate->sizey =
						MONSTER_INVENTORY_FILE_BUTTON_HEIGHT;
					butMonsterInventorySaveTemplate->action = &buttonMonsterInventorySaveTemplateFile;
					butMonsterInventorySaveTemplate->visible = 1;
					butMonsterInventorySaveTemplate->focused = 1;

					butMonsterEquipmentSaveTemplate = newButton();
					strcpy(butMonsterEquipmentSaveTemplate->label, "Equip Files");
					butMonsterEquipmentSaveTemplate->x = pad_x4 + 76;
					butMonsterEquipmentSaveTemplate->y =
						suby1 + MONSTER_INVENTORY_FILE_BUTTON_Y_OFFSET;
					butMonsterEquipmentSaveTemplate->sizex = 96;
					butMonsterEquipmentSaveTemplate->sizey =
						MONSTER_INVENTORY_FILE_BUTTON_HEIGHT;
					butMonsterEquipmentSaveTemplate->action = &buttonMonsterEquipmentSaveTemplateFile;
					butMonsterEquipmentSaveTemplate->visible = 1;
					butMonsterEquipmentSaveTemplate->focused = 1;

					butMonsterEffectsOpenButton = newButton();
					strcpy(butMonsterEffectsOpenButton->label, "Effects...");
					butMonsterEffectsOpenButton->x = subx2 - 160;
					butMonsterEffectsOpenButton->y = suby2 - 24;
					butMonsterEffectsOpenButton->sizex = 80;
					butMonsterEffectsOpenButton->sizey = 16;
					butMonsterEffectsOpenButton->action = &buttonMonsterEffectsOpen;
					butMonsterEffectsOpenButton->visible = 1;
					butMonsterEffectsOpenButton->focused = 1;

				}
				break;
			case 3: //items
				butItemOK = newButton();
				strcpy(butItemOK->label, "  OK  ");
				butItemOK->x = subx2 - 128;
				butItemOK->y = suby2 - 24;
				butItemOK->sizex = 56;
				butItemOK->sizey = 16;
				butItemOK->action = &buttonSpritePropertiesConfirm;
				butItemOK->visible = 1;
				butItemOK->focused = 1;

				butItemCancel = newButton();
				strcpy(butItemCancel->label, "Cancel");
				butItemCancel->x = subx2 - 64;
				butItemCancel->y = suby2 - 24;
				butItemCancel->sizex = 56;
				butItemCancel->sizey = 16;
				butItemCancel->action = &buttonCloseSpriteSubwindow;
				butItemCancel->visible = 1;
				butItemCancel->focused = 1;

				butItemX = newButton();
				strcpy(butItemX->label, "X");
				butItemX->x = subx2 - 16;
				butItemX->y = suby1;
				butItemX->sizex = 16;
				butItemX->sizey = 16;
				butItemX->action = &buttonCloseSpriteSubwindow;
				butItemX->visible = 1;
				butItemX->focused = 1;
				break;
			default:
				button = newButton();
				strcpy(button->label, "  OK  ");
				button->x = subx2 - 64;
				button->y = suby2 - 48;
				button->sizex = 56;
				button->sizey = 16;
				button->action = &buttonSpritePropertiesConfirm;
				button->visible = 1;
				button->focused = 1;
				break;
		}

		if ( spriteType != 1 && spriteType != 3 )
		{
			button = newButton();
			strcpy(button->label, "Cancel");
			button->x = subx2 - 64;
			button->y = suby2 - 24;
			button->sizex = 56;
			button->sizey = 16;
			button->action = &buttonCloseSpriteSubwindow;
			button->visible = 1;
			button->focused = 1;

			button = newButton();
			strcpy(button->label, "X");
			button->x = subx2 - 16;
			button->y = suby1;
			button->sizex = 16;
			button->sizey = 16;
			button->action = &buttonCloseSpriteSubwindow;
			button->visible = 1;
			button->focused = 1;
		}
	}
}

void buttonSpritePropertiesConfirm(button_t* my)
{
	Stat* tmpSpriteStats = NULL;
	button_t* button = NULL;
	if ( selectedEntity[0] != NULL )
	{
		int spriteType = selectedEntity[0]->verticalLayerTransitionDelta != 0
			? 41
			: (isCircuitWireForSpriteProperties(selectedEntity[0])
				? 42 : checkSpriteType(selectedEntity[0]->sprite));
		switch ( spriteType )
		{
			case 1: //monsters
				tmpSpriteStats = selectedEntity[0]->getStats();
				if ( tmpSpriteStats != nullptr )
				{
					if ( my == butMonsterItemOK )
					{
						if ( strcmp(spriteProperties[0], "0") < 0 )
						{
							strcpy(spriteProperties[0], "1");
						}
						const Sint32 previousItemID =
							tmpSpriteStats->EDITOR_ITEMS[
								itemSlotSelected * ITEM_SLOT_NUMPROPERTIES];
						const Sint32 propertyItemID =
							parseNonnegativeRuntimeItemID(spriteProperties[0]);
						std::string& stableID =
							tmpSpriteStats->EDITOR_ITEM_STABLE_IDS[itemSlotSelected];
						tmpSpriteStats->EDITOR_ITEMS[
								itemSlotSelected * ITEM_SLOT_NUMPROPERTIES] =
							commitEditorItemPropertyValue(propertyItemID,
								previousItemID, stableID);
						tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 1] = (Sint32)atoi(spriteProperties[1]);
						if ( strcmp(spriteProperties[2], "00") == 0 )
						{
							selectedEntity[0]->skill[12] = 10; //bless random
						}
						else
						{
							tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 2] = (Sint32)atoi(spriteProperties[2]); //bless
						}
						if ( strcmp(spriteProperties[3], "0") == 0 )
						{
							tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 2] = 1; //reset quantity to 1
						}
						if ( strcmp(spriteProperties[3], "0") == 0 )
						{
							tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 3] = 1; //reset quantity to 1
						}
						else
						{
							tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 3] = (Sint32)atoi(spriteProperties[3]); //quantity
						}
						tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 4] = (Sint32)atoi(spriteProperties[4]);
						tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 5] = (Sint32)atoi(spriteProperties[5]);
						tmpSpriteStats->EDITOR_ITEMS[(itemSlotSelected)* ITEM_SLOT_NUMPROPERTIES + 6] = (Sint32)atoi(spriteProperties[6]);
						newwindow = 2;

						/*button = newButton();
						strcpy(button->label, "Cancel");
						button->x = subx2 - 64;
						button->y = suby2 - 24;
						button->sizex = 56;
						button->sizey = 16;
						button->action = &buttonCloseSpriteSubwindow;
						button->visible = 1;
						button->focused = 1;

						button = newButton();
						strcpy(button->label, "X");
						button->x = subx2 - 16;
						button->y = suby1;
						button->sizex = 16;
						button->sizey = 16;
						button->action = &buttonCloseSpriteSubwindow;
						button->visible = 1;
						button->focused = 1;

						button = newButton();
						strcpy(button->label, "  OK  ");
						button->x = subx2 - 64;
						button->y = suby2 - 48;
						button->sizex = 56;
						button->sizey = 16;
						button->action = &buttonSpritePropertiesConfirm;
						button->visible = 1;
						button->focused = 1;*/

						//butItemOK->visible = 0;
						//butItemCancel->visible = 0;
						//butItemX->visible = 0;
						if ( butMonsterItemOK != NULL )
						{
							butMonsterItemOK->visible = 0;
						}
						if ( butMonsterItemX != NULL )
						{
							butMonsterItemX->visible = 0;
						}
						if ( butMonsterItemCancel != NULL )
						{
							butMonsterItemCancel->visible = 0;
						}

						// retrieves any modified monster stats, restored when window is closed.

						for ( int i = 0; i < sizeof(spriteProperties) / sizeof(spriteProperties[0]); i++ )
						{
							strcpy(spriteProperties[i], tmpSpriteProperties[i]);
						}
					}
					else
					{
						strcpy(tmpSpriteStats->name, spriteProperties[0]);
						tmpSpriteStats->MAXHP = (Sint32)atoi(spriteProperties[1]);
						tmpSpriteStats->HP = (Sint32)atoi(spriteProperties[2]);
						tmpSpriteStats->MAXMP = (Sint32)atoi(spriteProperties[3]);
						tmpSpriteStats->MP = (Sint32)atoi(spriteProperties[4]);
						tmpSpriteStats->LVL = (Sint32)atoi(spriteProperties[5]);
						tmpSpriteStats->GOLD = (Sint32)atoi(spriteProperties[6]);
						tmpSpriteStats->STR = (Sint32)atoi(spriteProperties[7]);
						tmpSpriteStats->DEX = (Sint32)atoi(spriteProperties[8]);
						tmpSpriteStats->CON = (Sint32)atoi(spriteProperties[9]);
						tmpSpriteStats->INT = (Sint32)atoi(spriteProperties[10]);
						tmpSpriteStats->PER = (Sint32)atoi(spriteProperties[11]);
						tmpSpriteStats->CHR = (Sint32)atoi(spriteProperties[12]);

						tmpSpriteStats->RANDOM_MAXHP = (Sint32)atoi(spriteProperties[13]) - tmpSpriteStats->MAXHP;
						if ( tmpSpriteStats->RANDOM_MAXHP < 0 )
						{
							tmpSpriteStats->RANDOM_MAXHP = 0;
						}
						tmpSpriteStats->RANDOM_HP = (Sint32)atoi(spriteProperties[14]) - tmpSpriteStats->HP;
						if ( tmpSpriteStats->RANDOM_HP < 0 )
						{
							tmpSpriteStats->RANDOM_HP = 0;
						}
						tmpSpriteStats->RANDOM_MAXMP = (Sint32)atoi(spriteProperties[15]) - tmpSpriteStats->MAXMP;
						if ( tmpSpriteStats->RANDOM_MAXMP < 0 )
						{
							tmpSpriteStats->RANDOM_MAXMP = 0;
						}
						tmpSpriteStats->RANDOM_MP = (Sint32)atoi(spriteProperties[16]) - tmpSpriteStats->MP;
						if ( tmpSpriteStats->RANDOM_MP < 0 )
						{
							tmpSpriteStats->RANDOM_MP = 0;
						}
						tmpSpriteStats->RANDOM_LVL = (Sint32)atoi(spriteProperties[17]) - tmpSpriteStats->LVL;
						if ( tmpSpriteStats->RANDOM_LVL < 0 )
						{
							tmpSpriteStats->RANDOM_LVL = 0;
						}
						tmpSpriteStats->RANDOM_GOLD = (Sint32)atoi(spriteProperties[18]) - tmpSpriteStats->GOLD;
						if ( tmpSpriteStats->RANDOM_GOLD < 0 )
						{
							tmpSpriteStats->RANDOM_GOLD = 0;
						}
						tmpSpriteStats->RANDOM_STR = (Sint32)atoi(spriteProperties[19]) - tmpSpriteStats->STR;
						if ( tmpSpriteStats->RANDOM_STR < 0 )
						{
							tmpSpriteStats->RANDOM_STR = 0;
						}
						tmpSpriteStats->RANDOM_DEX = (Sint32)atoi(spriteProperties[20]) - tmpSpriteStats->DEX;
						if ( tmpSpriteStats->RANDOM_DEX < 0 )
						{
							tmpSpriteStats->RANDOM_DEX = 0;
						}
						tmpSpriteStats->RANDOM_CON = (Sint32)atoi(spriteProperties[21]) - tmpSpriteStats->CON;
						if ( tmpSpriteStats->RANDOM_CON < 0 )
						{
							tmpSpriteStats->RANDOM_CON = 0;
						}
						tmpSpriteStats->RANDOM_INT = (Sint32)atoi(spriteProperties[22]) - tmpSpriteStats->INT;
						if ( tmpSpriteStats->RANDOM_INT < 0 )
						{
							tmpSpriteStats->RANDOM_INT = 0;
						}
						tmpSpriteStats->RANDOM_PER = (Sint32)atoi(spriteProperties[23]) - tmpSpriteStats->PER;
						if ( tmpSpriteStats->RANDOM_PER < 0 )
						{
							tmpSpriteStats->RANDOM_PER = 0;
						}
						tmpSpriteStats->RANDOM_CHR = (Sint32)atoi(spriteProperties[24]) - tmpSpriteStats->CHR;
						if ( tmpSpriteStats->RANDOM_CHR < 0 )
						{
							tmpSpriteStats->RANDOM_CHR = 0;
						}
						tmpSpriteStats->MISC_FLAGS[STAT_FLAG_NPC] = (Sint32)atoi(spriteProperties[25]);
						/*
						* Save the editor-authored custom dialogue graph ID.
						*/
						strncpy(
							tmpSpriteStats->customDialogueID,
							spriteProperties[26],
							sizeof(tmpSpriteStats->customDialogueID) - 1
						);

						tmpSpriteStats->customDialogueID[
							sizeof(tmpSpriteStats->customDialogueID) - 1
						] = '\0';

						if ( tmpSpriteStats->type == MINIMIMIC )
						{
							const int disposition = std::max(0, std::min(2,
								atoi(spriteProperties[MONSTER_PROPERTY_DISPOSITION])));
							switch ( disposition )
							{
								case 1:
									tmpSpriteStats->monsterForceAllegiance =
										Stat::MONSTER_FORCE_PLAYER_NEUTRAL;
									break;
								case 2:
									tmpSpriteStats->monsterForceAllegiance =
										Stat::MONSTER_FORCE_PLAYER_ALLY;
									break;
								case 0:
								default:
									tmpSpriteStats->monsterForceAllegiance =
										Stat::MONSTER_FORCE_PLAYER_ENEMY;
									break;
							}
							tmpSpriteStats->MISC_FLAGS[STAT_FLAG_MONSTER_RECRUITABLE] =
								atoi(spriteProperties[MONSTER_PROPERTY_RECRUITABLE]) != 0;
							tmpSpriteStats->MISC_FLAGS[STAT_FLAG_MINIMIMIC_APPEARANCE] =
								atoi(spriteProperties[MONSTER_PROPERTY_MINIMIMIC_APPEARANCE]) != 0
									? MINIMIMIC_APPEARANCE_SCALED_MIMIC
									: MINIMIMIC_APPEARANCE_BABY;
							if ( atoi(spriteProperties[MONSTER_PROPERTY_DIALOGUE_ENABLED]) == 0 )
							{
								tmpSpriteStats->customDialogueID[0] = '\0';
							}
						}

						/*
						 * Persist the authored squad, elite, and defeat-tag fields.
						 * These MISC_FLAGS entries are serialized with the monster Stat.
						 */
						tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_SQUAD_ID] =
							std::max(0, atoi(spriteProperties[27]));
						tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_SQUAD_OPTIONS] =
							std::max(0, atoi(spriteProperties[28]));
						tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_ELITE_PRESET] =
							std::max(0, atoi(spriteProperties[29]));
						tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_SQUAD_DEFEAT_ID] =
							std::max(0, atoi(spriteProperties[30]));

						if ( !strcmp(spriteProperties[31], "disable") )
						{
							tmpSpriteStats->MISC_FLAGS[STAT_FLAG_DISABLE_MINIBOSS] = 1;
						}
						else
						{
							tmpSpriteStats->MISC_FLAGS[STAT_FLAG_DISABLE_MINIBOSS] = 0;
						}
					}
				}
				break;
			case 2: //chest
				selectedEntity[0]->yaw = (real_t)atoi(spriteProperties[0]);
				selectedEntity[0]->skill[9] = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->chestLocked = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->chestMimicChance = (Sint32)atoi(spriteProperties[3]);
				break;
			case 3: //items
				if ( strcmp(spriteProperties[0], "0") == 0 )
				{
					strcpy(spriteProperties[0], "1");
				}
				{
					const Sint32 previousItemID = selectedEntity[0]->skill[10];
					const Sint32 propertyItemID =
						parseNonnegativeRuntimeItemID(spriteProperties[0]);
					selectedEntity[0]->skill[10] =
						commitEditorItemPropertyValue(propertyItemID,
							previousItemID,
							selectedEntity[0]->authoredItemStableID);
				}
				selectedEntity[0]->skill[11] = (Sint32)atoi(spriteProperties[1]); //status
				if ( strcmp(spriteProperties[2], "00") == 0 )
				{
					selectedEntity[0]->skill[12] = 10; //bless random
				}
				else
				{
					selectedEntity[0]->skill[12] = (Sint32)atoi(spriteProperties[2]); //bless
				}
				if ( strcmp(spriteProperties[3], "0") == 0 )
				{
					selectedEntity[0]->skill[13] = 1; //reset quantity to 1
				}
				else
				{
					selectedEntity[0]->skill[13] = (Sint32)atoi(spriteProperties[3]); //quantity
				}
				selectedEntity[0]->skill[15] = (Sint32)atoi(spriteProperties[4]); //identified
				selectedEntity[0]->skill[16] = (Sint32)atoi(spriteProperties[5]); //cateogry if random
				break;
			case 4: //summoning traps
				if ( (Sint32)atoi(spriteProperties[0]) < -1 || (Sint32)atoi(spriteProperties[0]) == 6
					|| (Sint32)atoi(spriteProperties[0]) == 12 )
				{
					selectedEntity[0]->skill[0] = 0;
				}
				else
				{
					selectedEntity[0]->skill[0] = (Sint32)atoi(spriteProperties[0]); //Monster to Spawn
				}

				if ( (Sint32)atoi(spriteProperties[1]) == 0 )
				{
					selectedEntity[0]->skill[1] = 1;
				}
				else
				{
					selectedEntity[0]->skill[1] = (Sint32)atoi(spriteProperties[1]); //Qty
				}

				if ( (Sint32)atoi(spriteProperties[2]) == 0 )
				{
					selectedEntity[0]->skill[2] = 1;
				}
				else
				{
					selectedEntity[0]->skill[2] = (Sint32)atoi(spriteProperties[2]); //Time Between Spawns
				}

				if ( (Sint32)atoi(spriteProperties[3]) == 0 )
				{
					selectedEntity[0]->skill[3] = 1;
				}
				else
				{
					selectedEntity[0]->skill[3] = (Sint32)atoi(spriteProperties[3]); //Amount of Spawns 
				}
				selectedEntity[0]->skill[4] = (Sint32)atoi(spriteProperties[4]); //Requires Power
				selectedEntity[0]->skill[5] = (Sint32)atoi(spriteProperties[5]); //Chance to Stop Working
				selectedEntity[0]->skill[9] = (Sint32)atoi(spriteProperties[6]); //Autospawn
				break;
			case 5: // power crystal
				selectedEntity[0]->yaw =
					static_cast<real_t>(
						atoi(spriteProperties[0])
					);

				selectedEntity[0]->crystalNumElectricityNodes =
					static_cast<Sint32>(
						atoi(spriteProperties[1])
					);

				selectedEntity[0]->crystalTurnReverse =
					static_cast<Sint32>(
						atoi(spriteProperties[2])
					);

				selectedEntity[0]->crystalSpellToActivate =
					static_cast<Sint32>(
						atoi(spriteProperties[3])
					);

				selectedEntity[0]->crystalPowerToActivate =
					static_cast<Sint32>(
						atoi(spriteProperties[4])
					);

				break;
			case 6: //lever timer
				if ( (Sint32)atoi(spriteProperties[0]) == 0 )
				{
					selectedEntity[0]->leverTimerTicks = 1;
				}
				else
				{
					selectedEntity[0]->leverTimerTicks = (Sint32)atoi(spriteProperties[0]);
				}
				break;
			case 7: //boulder trap
				selectedEntity[0]->boulderTrapRefireAmount = (Sint32)atoi(spriteProperties[0]);
				if ( (Sint32)atoi(spriteProperties[1]) < 2 )
				{
					selectedEntity[0]->boulderTrapRefireDelay = 2;
				}
				else
				{
					selectedEntity[0]->boulderTrapRefireDelay = (Sint32)atoi(spriteProperties[1]);
				}
				if ( (Sint32)atoi(spriteProperties[2]) < 0 )
				{
					selectedEntity[0]->boulderTrapPreDelay = 0;
				}
				else
				{
					selectedEntity[0]->boulderTrapPreDelay = (Sint32)atoi(spriteProperties[2]);
				}
				break;
			case 8: //pedestal
				selectedEntity[0]->pedestalOrbType = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->pedestalHasOrb = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->pedestalInvertedPower = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->pedestalInGround = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->pedestalLockOrb = (Sint32)atoi(spriteProperties[4]);
				break;
			case 9: //teleporter
				selectedEntity[0]->teleporterX = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->teleporterY = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->teleporterType = (Sint32)atoi(spriteProperties[2]);
				break;
			case 10: //ceiling tile model
				selectedEntity[0]->ceilingTileModel = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->ceilingTileDir = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->ceilingTileAllowTrap = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->ceilingTileBreakable = (Sint32)atoi(spriteProperties[3]);
				break;
			case 11: //spell trap ceiling
				selectedEntity[0]->spellTrapType = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->spellTrapRefire = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->spellTrapLatchPower = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->spellTrapFloorTile = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->spellTrapRefireRate = (Sint32)atoi(spriteProperties[4]);
				break;
			case 12: //furniture
				selectedEntity[0]->furnitureDir = (Sint32)atoi(spriteProperties[0]);
				break;
			case 13: //floor decoration
			{
				selectedEntity[0]->floorDecorationModel = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->floorDecorationRotation = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->floorDecorationHeightOffset = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->floorDecorationXOffset = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->floorDecorationYOffset = (Sint32)atoi(spriteProperties[4]);
				selectedEntity[0]->floorDecorationDestroyIfNoWall = (Sint32)atoi(spriteProperties[5]);

				int totalChars = 0;
				char checkChr = 'a';
				const int kMaxCharacters = 192; // 4x48 char fields.
				for ( int i = 8; i < 60 && totalChars < kMaxCharacters; ++i )
				{
					selectedEntity[0]->skill[i] = 0;
				}
				for ( int i = 8; i < 60 && totalChars < kMaxCharacters; ++i )
				{
					if ( i == 28 ) // circuit_status
					{
						continue;
					}
					for ( int c = 0; c < 4; ++c )
					{
						if ( totalChars >= 144 )
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[9][totalChars - 144]) << (c * 8);
							checkChr = spriteProperties[9][totalChars - 144];
						}
						else if ( totalChars >= 96 )
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[8][totalChars - 96]) << (c * 8);
							checkChr = spriteProperties[8][totalChars - 96];
						}
						else if ( totalChars >= 48 )
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[7][totalChars - 48]) << (c * 8);
							checkChr = spriteProperties[7][totalChars - 48];
						}
						else
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[6][totalChars]) << (c * 8);
							checkChr = spriteProperties[6][totalChars];
						}
						if ( checkChr == '\0' )
						{
							totalChars += (48 - (totalChars % 48));
						}
						else
						{
							++totalChars;
						}
					}
				}
			}
				break;
			case 14: //sound source
				selectedEntity[0]->soundSourceToPlay = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->soundSourceVolume = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->soundSourceLatchOn = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->soundSourceDelay = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->soundSourceOrigin = (Sint32)atoi(spriteProperties[4]);
				break;
			case 15: //light source
				selectedEntity[0]->lightSourceAlwaysOn = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->lightSourceBrightness = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->lightSourceInvertPower = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->lightSourceLatchOn = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->lightSourceRadius = (Sint32)atoi(spriteProperties[4]);
				selectedEntity[0]->lightSourceFlicker = (Sint32)atoi(spriteProperties[5]);
				selectedEntity[0]->lightSourceDelay = (Sint32)atoi(spriteProperties[6]);
				selectedEntity[0]->lightSourceRGB = 0;
				selectedEntity[0]->lightSourceRGB |= std::max(0, std::min(255, (Sint32)atoi(spriteProperties[7])));
				selectedEntity[0]->lightSourceRGB |= std::max(0, std::min(255, (Sint32)atoi(spriteProperties[8]))) << 8;
				selectedEntity[0]->lightSourceRGB |= std::max(0, std::min(255, (Sint32)atoi(spriteProperties[9]))) << 16;
				break;
			case 16: // text source
			{
				Uint32 r = (Uint32)atoi(spriteProperties[0]);
				Uint32 g = (Uint32)atoi(spriteProperties[1]);
				Uint32 b = (Uint32)atoi(spriteProperties[2]);
				selectedEntity[0]->textSourceColorRGB = 0;
				selectedEntity[0]->textSourceColorRGB |= (r << 16);
				selectedEntity[0]->textSourceColorRGB |= (g << 8);
				selectedEntity[0]->textSourceColorRGB |= (b << 0);
				selectedEntity[0]->textSourceDelay = (Sint32)atoi(spriteProperties[8]);
				selectedEntity[0]->textSourceVariables4W = 0;
				selectedEntity[0]->textSourceVariables4W |= ((Sint32)atoi(spriteProperties[9]) & 0xFF) << 8;
				int totalChars = 0;
				char checkChr = 'a';
				const int kMaxCharacters = 220; //55 skills, starting at 4 ending at 59, skipping 28. storing 4 chars each.
				for ( int i = 4; i < 60 && totalChars < kMaxCharacters; ++i )
				{
					selectedEntity[0]->skill[i] = 0;
				}
				for ( int i = 4; i < 60 && totalChars < kMaxCharacters; ++i )
				{
					if ( i == 28 ) // circuit_status
					{
						continue;
					}
					for ( int c = 0; c < 4; ++c )
					{
						if ( totalChars >= 192 )
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[7][totalChars - 192]) << (c * 8);
							checkChr = spriteProperties[7][totalChars - 192];
						}
						else if ( totalChars >= 144 )
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[6][totalChars - 144]) << (c * 8);
							checkChr = spriteProperties[6][totalChars - 144];
						}
						else if ( totalChars >= 96 )
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[5][totalChars - 96]) << (c * 8);
							checkChr = spriteProperties[5][totalChars - 96];
						}
						else if ( totalChars >= 48 )
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[4][totalChars - 48]) << (c * 8);
							checkChr = spriteProperties[4][totalChars - 48];
						}
						else
						{
							selectedEntity[0]->skill[i] |= (spriteProperties[3][totalChars]) << (c * 8);
							checkChr = spriteProperties[3][totalChars];
						}
						if ( checkChr == '\0' )
						{
							totalChars += (48 - (totalChars % 48));
						}
						else
						{
							++totalChars;
						}
					}
				}
				break;
			}
			case 17:
				selectedEntity[0]->signalInputDirection = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->signalActivateDelay = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->signalTimerInterval = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->signalTimerRepeatCount = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->signalTimerLatchInput = (Sint32)atoi(spriteProperties[4]);
				selectedEntity[0]->signalInvertOutput = (Sint32)atoi(spriteProperties[5]);
				break;
			case 18: // custom portal
			{
				selectedEntity[0]->portalCustomSprite = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->portalCustomSpriteAnimationFrames = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->portalCustomZOffset = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->portalCustomLevelsToJump = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->portalCustomRequiresPower = (Sint32)atoi(spriteProperties[5]);
				int isSecret = (Sint32)atoi(spriteProperties[6]);
				selectedEntity[0]->portalNotSecret = isSecret ? 0 : 1;

				int totalChars = 0;
				char checkChr = 'a';
				const int kMaxCharacters = 32;
				for ( int i = 11; i <= 18 && totalChars < kMaxCharacters; ++i )
				{
					selectedEntity[0]->skill[i] = 0;
				}
				for ( int i = 11; i <= 18 && totalChars < kMaxCharacters; ++i )
				{
					if ( i == 28 ) // circuit_status
					{
						continue;
					}
					for ( int c = 0; c < 4; ++c )
					{
						selectedEntity[0]->skill[i] |= (spriteProperties[4][totalChars]) << (c * 8);
						checkChr = spriteProperties[4][totalChars];
						++totalChars;
					}
				}
				selectedEntity[0]->portalCustomRequirementMode =
					std::max(
						0,
						std::min(
							4,
							atoi(spriteProperties[7])
						)
					);

				selectedEntity[0]->portalCustomRequiredRace =
					atoi(spriteProperties[8]);

				selectedEntity[0]->portalCustomRequiredClass =
					atoi(spriteProperties[9]);
					
				selectedEntity[0]->portalCustomActivateOnPower =
					std::max(
						0,
						std::min(
							1,
							atoi(spriteProperties[10])
						)
					);

				selectedEntity[0]->portalCustomTunnelID =
					std::max(
						0,
						atoi(spriteProperties[11])
					);

				selectedEntity[0]->portalCustomDestinationTunnelID =
					std::max(
						0,
						atoi(spriteProperties[12])
					);

				break;
			}
				
			case 19: // tables
				selectedEntity[0]->furnitureDir = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->furnitureTableSpawnChairs = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->furnitureTableRandomItemChance = (Sint32)atoi(spriteProperties[2]);
				break;
			case 20: // readablebook
			{
				selectedEntity[0]->skill[11] = (Sint32)atoi(spriteProperties[0]); // status
				if ( strcmp(spriteProperties[1], "00") == 0 )
				{
					selectedEntity[0]->skill[12] = 10; //bless random
				}
				else
				{
					selectedEntity[0]->skill[12] = (Sint32)atoi(spriteProperties[1]); //bless
				}
				selectedEntity[0]->skill[15] = (Sint32)atoi(spriteProperties[2]); // identified
				int totalChars = 0;
				char checkChr = 'a';
				const int kMaxCharacters = 48;
				for ( int i = 40; i <= 52 && totalChars < kMaxCharacters; ++i )
				{
					selectedEntity[0]->skill[i] = 0;
				}
				for ( int i = 40; i <= 52 && totalChars < kMaxCharacters; ++i )
				{
					if ( i == 28 ) // circuit_status
					{
						continue;
					}
					for ( int c = 0; c < 4; ++c )
					{
						selectedEntity[0]->skill[i] |= (spriteProperties[3][totalChars]) << (c * 8);
						checkChr = spriteProperties[3][totalChars];
						++totalChars;
					}
				}
			}
				break;
			case 21: // doors
				selectedEntity[0]->doorForceLockedUnlocked = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->doorDisableLockpicks = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->doorDisableOpening = (Sint32)atoi(spriteProperties[2]);
				break;
			case 32:
				selectedEntity[0]->doorUnlockWhenPowered = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->doorDisableLockpicks = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->doorDisableOpening = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->doorForceLockedUnlocked = (Sint32)atoi(spriteProperties[3]);
				break;
			case 22: // gates
				selectedEntity[0]->gateDisableOpening = (Sint32)atoi(spriteProperties[0]);
				break;
			case 23: // player spawn
				selectedEntity[0]->playerStartDir = (Sint32)atoi(spriteProperties[0]);
				break;
			case 24: // statue
				selectedEntity[0]->statueDir = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->statueId = (Sint32)atoi(spriteProperties[1]);
				break;
			case 25: // teleport shrine
				selectedEntity[0]->shrineDir = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->shrineZ = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->shrineDestXOffset = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->shrineDestYOffset = (Sint32)atoi(spriteProperties[3]);
				break;
			case 26: // spell shrine
				selectedEntity[0]->shrineDir = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->shrineZ = (Sint32)atoi(spriteProperties[1]);
				break;
			case 27:
				selectedEntity[0]->colliderDecorationModel = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->colliderDecorationRotation = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->colliderDecorationHeightOffset = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->colliderDecorationXOffset = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->colliderDecorationYOffset = (Sint32)atoi(spriteProperties[4]);
				selectedEntity[0]->colliderHasCollision = (Sint32)atoi(spriteProperties[5]);
				selectedEntity[0]->colliderSizeX = (Sint32)atoi(spriteProperties[6]);
				selectedEntity[0]->colliderSizeY = (Sint32)atoi(spriteProperties[7]);
				selectedEntity[0]->colliderMaxHP = (Sint32)atoi(spriteProperties[8]);
				selectedEntity[0]->colliderDiggable = (Sint32)atoi(spriteProperties[9]);
				selectedEntity[0]->colliderDamageTypes = (Sint32)atoi(spriteProperties[10]);
				break;
			case 28:
				selectedEntity[0]->signalInputDirection = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->signalActivateDelay = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->signalTimerInterval = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->signalTimerRepeatCount = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->signalTimerLatchInput = (Sint32)atoi(spriteProperties[4]);
				selectedEntity[0]->signalInvertOutput = (Sint32)atoi(spriteProperties[5]);
				break;
			case 29: // pressure plate
				selectedEntity[0]->pressurePlateTriggerType =
					std::max(
						0,
						std::min(
							static_cast<int>(
								Entity::PRESSURE_PLATE_MONSTERS_NON_ALLY
							),
							atoi(spriteProperties[0])
						)
					);

				selectedEntity[0]->pressurePlateRequirementMode =
					std::max(
						0,
						std::min(
							4,
							atoi(spriteProperties[1])
						)
					);

				selectedEntity[0]->pressurePlateRequiredRace =
					atoi(spriteProperties[2]);

				selectedEntity[0]->pressurePlateRequiredClass =
					atoi(spriteProperties[3]);

				break;
			case 30:
				selectedEntity[0]->wallLockMaterial = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->wallLockInvertPower = (Sint32)atoi(spriteProperties[1]);
				selectedEntity[0]->wallLockTurnable = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->wallLockPickable = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->wallLockPickableSkeletonKey = (Sint32)atoi(spriteProperties[4]);
				selectedEntity[0]->wallLockAutoGenKey = (Sint32)atoi(spriteProperties[5]);
				break;
			case 31:
				selectedEntity[0]->wallLockInvertPower = (Sint32)atoi(spriteProperties[0]);
				selectedEntity[0]->wallLockTimer = (Sint32)atoi(spriteProperties[1]);
				break;
			case 33:
				selectedEntity[0]->skill[0] = (Sint32)atoi(spriteProperties[0]);
				break;
			case 41:
			{
				// Reject before modifying any property or closing the dialog.
				const int delta = editorStairDelta(spriteProperties[6],
					selectedEntity[0]->authoredMapLayer, EDITOR_STAIR_HIGHEST_FLOOR);
				if ( !delta )
				{
					strcpy(message, "Invalid stair destination. Check Floors.");
					messagetime = 60;
					return;
				}
				selectedEntity[0]->verticalLayerTransitionModel =
					std::max(0, atoi(spriteProperties[0]));
				selectedEntity[0]->verticalLayerTransitionRotation = static_cast<Sint16>(
					std::max(0, std::min(7, atoi(spriteProperties[1]))));
				selectedEntity[0]->floorDecorationHeightOffset = (Sint32)atoi(spriteProperties[2]);
				selectedEntity[0]->floorDecorationXOffset = (Sint32)atoi(spriteProperties[3]);
				selectedEntity[0]->floorDecorationYOffset = (Sint32)atoi(spriteProperties[4]);
				selectedEntity[0]->floorDecorationDestroyIfNoWall = (Sint32)atoi(spriteProperties[5]);
				selectedEntity[0]->verticalLayerTransitionDelta = static_cast<Sint16>(delta);
				selectedEntity[0]->verticalLayerTransitionScalePercent = std::max(25,
					std::min(300, atoi(spriteProperties[7])));
				selectedEntity[0]->verticalLayerTransitionPitch = static_cast<Sint16>(
					std::max(-180, std::min(180, atoi(spriteProperties[8]))));
				selectedEntity[0]->verticalLayerTransitionRoll = static_cast<Sint16>(
					std::max(-180, std::min(180, atoi(spriteProperties[9]))));
				selectedEntity[0]->verticalLayerTransitionYawDegrees = static_cast<Sint16>(
					std::max(-180, std::min(180, atoi(spriteProperties[10]))));
				selectedEntity[0]->yaw =
					selectedEntity[0]->verticalLayerTransitionYawDegrees * (PI / 180.0);
				selectedEntity[0]->pitch =
					selectedEntity[0]->verticalLayerTransitionPitch * (PI / 180.0);
				selectedEntity[0]->roll =
					selectedEntity[0]->verticalLayerTransitionRoll * (PI / 180.0);
				const real_t stairScale =
					selectedEntity[0]->verticalLayerTransitionScalePercent / 100.0;
				selectedEntity[0]->scalex = stairScale;
				selectedEntity[0]->scaley = stairScale;
				selectedEntity[0]->scalez = stairScale;
				break;
			}
			case 42:
				selectedEntity[0]->skill[29] = atoi(spriteProperties[0]) != 0 ? 1 : 0;
				break;
			default:
				break;
		}

		strcpy(message, "                 Modified sprite properties.");
		messagetime = 60;
	}

	if ( my == butMonsterItemOK && tmpSpriteStats != NULL )
	{
		//copyMonsterStatToPropertyStrings(tmpSpriteStats);
		exitFromItemWindow = true;
		inputstr = spriteProperties[0];
		initMonsterPropertiesWindow();

		buttonSpriteProperties(my);
		itemSlotSelected = -1;
	}
	else
	{
		if ( my == butMonsterOK )
		{
			makeUndo();
		}
		buttonCloseSpriteSubwindow(my);
	}
}

static void hideFocusedEditorButtons();

void buttonCloseSpriteSubwindow(button_t* my)
{
	if ( newwindow == 39 )
	{
		hideFocusedEditorButtons();
		newwindow = 2;
		buttonSpriteProperties(nullptr);
		return;
	}

	Stat* tmpSpriteStats = NULL;
	// close window
	if ( my == butMonsterItemCancel || my == butMonsterItemX )
	{
		if ( selectedEntity[0] != NULL )
		{
			tmpSpriteStats = selectedEntity[0]->getStats();
		}
		if ( tmpSpriteStats != NULL )
		{
			//copyMonsterStatToPropertyStrings(tmpSpriteStats);
			exitFromItemWindow = true;
			inputstr = spriteProperties[0];
			initMonsterPropertiesWindow();

			buttonSpriteProperties(my);
			itemSlotSelected = -1;
			if ( butMonsterItemOK != NULL )
			{
				butMonsterItemOK->visible = 0;
			}
			if ( butMonsterItemX != NULL )
			{
				butMonsterItemX->visible = 0;
			}
			if ( butMonsterItemCancel != NULL )
			{
				butMonsterItemCancel->visible = 0;
			}
		}
	}
	else {
		selectedEntity[0] = NULL;
		newwindow = 0;
		subwindow = 0;
		editproperty = 0;
		spritepalette = 0;
	}
}

void buttonMonsterInventoryPrevPage(button_t* my)
{
	monsterInventoryRemoveConfirm = false;
	monsterInventoryPage = std::max(0, monsterInventoryPage - 1);
	hideFocusedEditorButtons();
	buttonSpriteProperties(nullptr);
}

void buttonMonsterInventoryNextPage(button_t* my)
{
	monsterInventoryRemoveConfirm = false;
	Stat* stats = selectedEntity[0] != nullptr ? selectedEntity[0]->getStats() : nullptr;
	const int maxPage = (getMonsterInventoryActiveCount(stats) - 1) / 6;
	monsterInventoryPage = std::min(maxPage, monsterInventoryPage + 1);
	hideFocusedEditorButtons();
	buttonSpriteProperties(nullptr);
}

void buttonMonsterInventoryAddSlot(button_t* my)
{
    monsterInventoryRemoveConfirm = false;
    Stat* stats = selectedEntity[0] != nullptr ? selectedEntity[0]->getStats() : nullptr;
    if ( stats == nullptr )
    {
        return;
    }

    int& activeCount = stats->MISC_FLAGS[MONSTER_INVENTORY_ACTIVE_COUNT_MISC_INDEX];
    activeCount = getMonsterInventoryActiveCount(stats);
    if ( activeCount < ITEM_SLOT_INVENTORY_COUNT )
    {
        ++activeCount;
        monsterInventoryPage = (activeCount - 1) / 6;
    }
    hideFocusedEditorButtons();
    buttonSpriteProperties(nullptr);
}

void buttonMonsterInventoryRemoveSlot(button_t* my)
{
    Stat* stats = selectedEntity[0] != nullptr ? selectedEntity[0]->getStats() : nullptr;
    if ( stats == nullptr )
    {
        monsterInventoryRemoveConfirm = false;
        return;
    }

    int& activeCount = stats->MISC_FLAGS[MONSTER_INVENTORY_ACTIVE_COUNT_MISC_INDEX];
    activeCount = getMonsterInventoryActiveCount(stats);
    if ( activeCount <= 1 )
    {
        monsterInventoryRemoveConfirm = false;
        return;
    }

    const int removedSlot = activeCount - 1;
    const int itemIndex = 10 + removedSlot;
    bool slotHasData = false;
    for ( int property = 0; property < ITEM_SLOT_NUMPROPERTIES; ++property )
    {
        if ( stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + property] != 0 )
        {
            slotHasData = true;
            break;
        }
    }

    if ( slotHasData && !monsterInventoryRemoveConfirm )
    {
        monsterInventoryRemoveConfirm = true;
        hideFocusedEditorButtons();
        buttonSpriteProperties(nullptr);
        return;
    }

    for ( int property = 0; property < ITEM_SLOT_NUMPROPERTIES; ++property )
    {
        stats->EDITOR_ITEMS[itemIndex * ITEM_SLOT_NUMPROPERTIES + property] = 0;
    }
    --activeCount;
    monsterInventoryPage = std::min(monsterInventoryPage, (activeCount - 1) / 6);
    monsterInventoryRemoveConfirm = false;
    hideFocusedEditorButtons();
    buttonSpriteProperties(nullptr);
}


static void refreshMonsterTemplateFiles()
{
    monsterTemplateFiles.clear();
    ensureMonsterInventoryTemplateDirectory();
    DIR* directory = opendir(getMonsterTemplateDirectory());
    if ( directory != nullptr )
    {
        while ( dirent* entry = readdir(directory) )
        {
            const std::string filename = entry->d_name;
            if ( filename.size() > 5 && filename.substr(filename.size() - 5) == ".json" )
            {
                monsterTemplateFiles.push_back(filename);
            }
        }
        closedir(directory);
    }
    std::sort(monsterTemplateFiles.begin(), monsterTemplateFiles.end());
    if ( monsterTemplateSelected >= static_cast<int>(monsterTemplateFiles.size()) )
    {
        monsterTemplateSelected = -1;
    }
    const int maxScroll = std::max(0, static_cast<int>(monsterTemplateFiles.size()) - 8);
    monsterTemplateScroll = std::max(0, std::min(monsterTemplateScroll, maxScroll));
}

static void buildMonsterTemplateBrowserButtons();

static void clearMonsterTemplateConfirmations()
{
    monsterTemplateOverwriteConfirmFile.clear();
    monsterTemplateDeleteConfirmFile.clear();
    if ( monsterTemplateOverwriteButton != nullptr )
    {
        snprintf(monsterTemplateOverwriteButton->label, sizeof(monsterTemplateOverwriteButton->label), "Overwrite");
    }
    if ( monsterTemplateDeleteButton != nullptr )
    {
        snprintf(monsterTemplateDeleteButton->label, sizeof(monsterTemplateDeleteButton->label), "Delete");
    }
}

static void openMonsterTemplateBrowser(MonsterTemplateType type)
{
    monsterTemplateType = type;
    monsterTemplateSelected = -1;
    monsterTemplateScroll = 0;
    monsterTemplateName[0] = '\0';
    monsterTemplateStatus[0] = '\0';
    monsterTemplateOverwriteConfirmFile.clear();
    monsterTemplateDeleteConfirmFile.clear();
    refreshMonsterTemplateFiles();
    hideFocusedEditorButtons();
    menuVisible = 0;
    subwindow = 1;
    newwindow = 40;
    subx1 = xres / 2 - 230;
    subx2 = xres / 2 + 230;
    suby1 = yres / 2 - 190;
    suby2 = yres / 2 + 190;
    strcpy(subtext, type == MonsterTemplateType::Inventory
        ? "Monster Inventory Templates:"
        : "Monster Equipment Templates:");
    inputstr = monsterTemplateName;
    inputlen = 48;
    SDL_StartTextInput();
    buildMonsterTemplateBrowserButtons();
}

static void buttonMonsterTemplateRow(button_t* my)
{
    if ( my == nullptr )
    {
        return;
    }
    int row = -1;
    for ( int i = 0; i < 8; ++i )
    {
        if ( monsterTemplateRows[i] == my )
        {
            row = i;
            break;
        }
    }
    if ( row < 0 )
    {
        return;
    }
    const int index = monsterTemplateScroll + row;
    if ( index < 0 || index >= static_cast<int>(monsterTemplateFiles.size()) )
    {
        return;
    }
    monsterTemplateSelected = index;
    clearMonsterTemplateConfirmations();
    std::string name = monsterTemplateFiles[index];
    if ( name.size() > 5 )
    {
        name.resize(name.size() - 5);
    }
    snprintf(monsterTemplateName, sizeof(monsterTemplateName), "%s", name.c_str());
    inputstr = monsterTemplateName;
    snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Selected: %s", monsterTemplateFiles[index].c_str());
}

static void buttonMonsterTemplateSaveNew(button_t* my)
{
    clearMonsterTemplateConfirmations();
    Stat* stats = selectedEntity[0] != nullptr ? selectedEntity[0]->getStats() : nullptr;
    const std::string cleanName = sanitizeMonsterTemplateName(monsterTemplateName);
    if ( cleanName.empty() )
    {
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Enter a template name first.");
        return;
    }
    const std::string filename = cleanName + ".json";
    const std::string path = getMonsterTemplatePath(filename);
    std::ifstream existing(path);
    if ( existing.good() )
    {
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Already exists. Select it and use Overwrite.");
        return;
    }
    const bool saved = monsterTemplateType == MonsterTemplateType::Inventory
        ? saveMonsterInventoryTemplate(stats, path)
        : saveMonsterEquipmentTemplate(stats, path);
    snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), saved ? "Saved %s" : "Could not save %s", filename.c_str());
    refreshMonsterTemplateFiles();
    buildMonsterTemplateBrowserButtons();
}

static void buttonMonsterTemplateOverwrite(button_t* my)
{
    if ( monsterTemplateSelected < 0 || monsterTemplateSelected >= static_cast<int>(monsterTemplateFiles.size()) )
    {
        clearMonsterTemplateConfirmations();
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Select an existing template first.");
        return;
    }
    const std::string filename = monsterTemplateFiles[monsterTemplateSelected];
    if ( monsterTemplateOverwriteConfirmFile != filename )
    {
        monsterTemplateOverwriteConfirmFile = filename;
        monsterTemplateDeleteConfirmFile.clear();
        snprintf(my->label, sizeof(my->label), "Confirm");
        if ( monsterTemplateDeleteButton != nullptr )
        {
            snprintf(monsterTemplateDeleteButton->label, sizeof(monsterTemplateDeleteButton->label), "Delete");
        }
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Click Confirm to overwrite %s", filename.c_str());
        return;
    }
    Stat* stats = selectedEntity[0] != nullptr ? selectedEntity[0]->getStats() : nullptr;
    const std::string path = getMonsterTemplatePath(filename);
    const bool saved = monsterTemplateType == MonsterTemplateType::Inventory
        ? saveMonsterInventoryTemplate(stats, path)
        : saveMonsterEquipmentTemplate(stats, path);
    clearMonsterTemplateConfirmations();
    snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), saved ? "Updated %s" : "Could not update %s", filename.c_str());
}

static void buttonMonsterTemplateLoad(button_t* my)
{
    clearMonsterTemplateConfirmations();
    if ( monsterTemplateSelected < 0 || monsterTemplateSelected >= static_cast<int>(monsterTemplateFiles.size()) )
    {
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Select a template first.");
        return;
    }
    Stat* stats = selectedEntity[0] != nullptr ? selectedEntity[0]->getStats() : nullptr;
    const std::string filename = monsterTemplateFiles[monsterTemplateSelected];
    const std::string path = getMonsterTemplatePath(filename);
    const bool loaded = monsterTemplateType == MonsterTemplateType::Inventory
        ? loadMonsterInventoryTemplate(stats, path)
        : loadMonsterEquipmentTemplate(stats, path);
    if ( loaded )
    {
        SDL_StopTextInput();
        hideFocusedEditorButtons();
        buttonSpriteProperties(nullptr);
    }
    else
    {
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Could not load %s", filename.c_str());
    }
}

static void buttonMonsterTemplateDelete(button_t* my)
{
    if ( monsterTemplateSelected < 0 || monsterTemplateSelected >= static_cast<int>(monsterTemplateFiles.size()) )
    {
        clearMonsterTemplateConfirmations();
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Select a template first.");
        return;
    }
    const std::string filename = monsterTemplateFiles[monsterTemplateSelected];
    if ( monsterTemplateDeleteConfirmFile != filename )
    {
        monsterTemplateDeleteConfirmFile = filename;
        monsterTemplateOverwriteConfirmFile.clear();
        snprintf(my->label, sizeof(my->label), "Confirm");
        if ( monsterTemplateOverwriteButton != nullptr )
        {
            snprintf(monsterTemplateOverwriteButton->label, sizeof(monsterTemplateOverwriteButton->label), "Overwrite");
        }
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Click Confirm to delete %s", filename.c_str());
        return;
    }
    const std::string path = getMonsterTemplatePath(filename);
    if ( std::remove(path.c_str()) == 0 )
    {
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Deleted %s", filename.c_str());
        monsterTemplateSelected = -1;
        monsterTemplateName[0] = '\0';
        clearMonsterTemplateConfirmations();
        refreshMonsterTemplateFiles();
        buildMonsterTemplateBrowserButtons();
    }
    else
    {
        clearMonsterTemplateConfirmations();
        snprintf(monsterTemplateStatus, sizeof(monsterTemplateStatus), "Could not delete %s", filename.c_str());
    }
}

static void buttonMonsterTemplatePrev(button_t* my)
{
    clearMonsterTemplateConfirmations();
    monsterTemplateScroll = std::max(0, monsterTemplateScroll - 8);
    buildMonsterTemplateBrowserButtons();
}

static void buttonMonsterTemplateNext(button_t* my)
{
    clearMonsterTemplateConfirmations();
    monsterTemplateScroll = std::min(std::max(0, static_cast<int>(monsterTemplateFiles.size()) - 8), monsterTemplateScroll + 8);
    buildMonsterTemplateBrowserButtons();
}

static void buttonMonsterTemplateClose(button_t* my)
{
    clearMonsterTemplateConfirmations();
    SDL_StopTextInput();
    hideFocusedEditorButtons();
    buttonSpriteProperties(nullptr);
}

static void buildMonsterTemplateBrowserButtons()
{
    hideFocusedEditorButtons();
    for ( int row = 0; row < 8; ++row )
    {
        const int index = monsterTemplateScroll + row;
        monsterTemplateRows[row] = newButton();
        monsterTemplateRows[row]->x = subx1 + 20;
        monsterTemplateRows[row]->y = suby1 + 76 + row * 22;
        monsterTemplateRows[row]->sizex = 280;
        monsterTemplateRows[row]->sizey = 18;
        monsterTemplateRows[row]->action = &buttonMonsterTemplateRow;
        monsterTemplateRows[row]->visible = index < static_cast<int>(monsterTemplateFiles.size());
        monsterTemplateRows[row]->focused = 1;
        if ( index < static_cast<int>(monsterTemplateFiles.size()) )
        {
            snprintf(monsterTemplateRows[row]->label, sizeof(monsterTemplateRows[row]->label), "%s%s",
                index == monsterTemplateSelected ? "> " : "", monsterTemplateFiles[index].c_str());
        }
    }

    monsterTemplatePrevButton = newButton();
    strcpy(monsterTemplatePrevButton->label, "< Prev");
    monsterTemplatePrevButton->x = subx1 + 310;
    monsterTemplatePrevButton->y = suby1 + 76;
    monsterTemplatePrevButton->sizex = 64;
    monsterTemplatePrevButton->sizey = 18;
    monsterTemplatePrevButton->action = &buttonMonsterTemplatePrev;
    monsterTemplatePrevButton->visible = monsterTemplateScroll > 0;
    monsterTemplatePrevButton->focused = 1;

    monsterTemplateNextButton = newButton();
    strcpy(monsterTemplateNextButton->label, "Next >");
    monsterTemplateNextButton->x = subx1 + 380;
    monsterTemplateNextButton->y = suby1 + 76;
    monsterTemplateNextButton->sizex = 64;
    monsterTemplateNextButton->sizey = 18;
    monsterTemplateNextButton->action = &buttonMonsterTemplateNext;
    monsterTemplateNextButton->visible = monsterTemplateScroll + 8 < static_cast<int>(monsterTemplateFiles.size());
    monsterTemplateNextButton->focused = 1;

    monsterTemplateSaveNewButton = newButton();
    strcpy(monsterTemplateSaveNewButton->label, "Save New");
    monsterTemplateSaveNewButton->x = subx1 + 20;
    monsterTemplateSaveNewButton->y = suby2 - 66;
    monsterTemplateSaveNewButton->sizex = 80;
    monsterTemplateSaveNewButton->sizey = 18;
    monsterTemplateSaveNewButton->action = &buttonMonsterTemplateSaveNew;
    monsterTemplateSaveNewButton->visible = 1;
    monsterTemplateSaveNewButton->focused = 1;

    monsterTemplateOverwriteButton = newButton();
    snprintf(monsterTemplateOverwriteButton->label, sizeof(monsterTemplateOverwriteButton->label), "%s",
        monsterTemplateOverwriteConfirmFile.empty() ? "Overwrite" : "Confirm");
    monsterTemplateOverwriteButton->x = subx1 + 106;
    monsterTemplateOverwriteButton->y = suby2 - 66;
    monsterTemplateOverwriteButton->sizex = 88;
    monsterTemplateOverwriteButton->sizey = 18;
    monsterTemplateOverwriteButton->action = &buttonMonsterTemplateOverwrite;
    monsterTemplateOverwriteButton->visible = 1;
    monsterTemplateOverwriteButton->focused = 1;

    monsterTemplateLoadButton = newButton();
    strcpy(monsterTemplateLoadButton->label, "Load");
    monsterTemplateLoadButton->x = subx1 + 200;
    monsterTemplateLoadButton->y = suby2 - 66;
    monsterTemplateLoadButton->sizex = 64;
    monsterTemplateLoadButton->sizey = 18;
    monsterTemplateLoadButton->action = &buttonMonsterTemplateLoad;
    monsterTemplateLoadButton->visible = 1;
    monsterTemplateLoadButton->focused = 1;

    monsterTemplateDeleteButton = newButton();
    snprintf(monsterTemplateDeleteButton->label, sizeof(monsterTemplateDeleteButton->label), "%s",
        monsterTemplateDeleteConfirmFile.empty() ? "Delete" : "Confirm");
    monsterTemplateDeleteButton->x = subx1 + 270;
    monsterTemplateDeleteButton->y = suby2 - 66;
    monsterTemplateDeleteButton->sizex = 64;
    monsterTemplateDeleteButton->sizey = 18;
    monsterTemplateDeleteButton->action = &buttonMonsterTemplateDelete;
    monsterTemplateDeleteButton->visible = 1;
    monsterTemplateDeleteButton->focused = 1;

    monsterTemplateCloseButton = newButton();
    strcpy(monsterTemplateCloseButton->label, "Close");
    monsterTemplateCloseButton->x = subx2 - 86;
    monsterTemplateCloseButton->y = suby2 - 66;
    monsterTemplateCloseButton->sizex = 64;
    monsterTemplateCloseButton->sizey = 18;
    monsterTemplateCloseButton->action = &buttonMonsterTemplateClose;
    monsterTemplateCloseButton->visible = 1;
    monsterTemplateCloseButton->focused = 1;
}

void drawMonsterTemplateBrowser()
{
    drawDepressed(subx1 + 16, suby1 + 42, subx2 - 16, suby1 + 66);
    printText(font8x8_bmp, subx1 + 22, suby1 + 50, monsterTemplateName);
    printText(font8x8_bmp, subx1 + 16, suby1 + 28, "Template name / selected file:");
    printText(font8x8_bmp, subx1 + 310, suby1 + 102, monsterTemplateType == MonsterTemplateType::Inventory
        ? "Inventory JSON files" : "Equipment JSON files");
    printText(font8x8_bmp, subx1 + 20, suby2 - 92, monsterTemplateStatus);
    if ( SDL_IsTextInputActive() && ticks % TICKS_PER_SECOND < TICKS_PER_SECOND / 2 )
    {
        printText(font8x8_bmp, subx1 + 22 + static_cast<int>(strlen(monsterTemplateName)) * 8, suby1 + 50, "_");
    }
}

void buttonMonsterInventorySaveTemplateFile(button_t* my)
{
    openMonsterTemplateBrowser(MonsterTemplateType::Inventory);
}

void buttonMonsterInventoryLoadTemplateFile(button_t* my)
{
    openMonsterTemplateBrowser(MonsterTemplateType::Inventory);
}

void buttonMonsterEquipmentSaveTemplateFile(button_t* my)
{
    openMonsterTemplateBrowser(MonsterTemplateType::Equipment);
}

void buttonMonsterEquipmentLoadTemplateFile(button_t* my)
{
    openMonsterTemplateBrowser(MonsterTemplateType::Equipment);
}


static const char* monsterEffectDisplayNames[135] =
{
    "Asleep", // 0
    "Poisoned", // 1
    "Stunned", // 2
    "Confused", // 3
    "Drunk", // 4
    "Invisible", // 5
    "Blind", // 6
    "Greasy", // 7
    "Messy", // 8
    "Fast", // 9
    "Paralyzed", // 10
    "Levitating", // 11
    "Telepathy", // 12
    "Vomiting", // 13
    "Bleeding", // 14
    "Slow", // 15
    "Magic Resistance", // 16
    "Magic Reflection", // 17
    "Vampiric Aura", // 18
    "Shrine Red Buff", // 19
    "Shrine Green Buff", // 20
    "Shrine Blue Buff", // 21
    "HP Regeneration", // 22
    "MP Regeneration", // 23
    "Pacify", // 24
    "Polymorph", // 25
    "Knockback", // 26
    "Withdrawal", // 27
    "Potion Strength", // 28
    "Shapeshift", // 29
    "Webbed", // 30
    "Fear", // 31
    "Magic Amplification", // 32
    "Disoriented", // 33
    "Shadow Tagged", // 34
    "Troll's Blood", // 35
    "Flutter", // 36
    "Dash", // 37
    "Distracted Cooldown", // 38
    "Mimic Locked", // 39
    "Rooted", // 40
    "Nausea Protection", // 41
    "Constitution Bonus", // 42
    "Power", // 43
    "Agility", // 44
    "Rally", // 45
    "Marigold", // 46
    "Ensemble Flute", // 47
    "Ensemble Lyre", // 48
    "Ensemble Drum", // 49
    "Ensemble Lute", // 50
    "Ensemble Horn", // 51
    "Lift", // 52
    "Guard Spirit", // 53
    "Guard Body", // 54
    "Divine Guard", // 55
    "Nimbleness", // 56
    "Greater Might", // 57
    "Counsel", // 58
    "Sturdiness", // 59
    "Bless Food", // 60
    "Pinpoint", // 61
    "Penance", // 62
    "Sacred Path", // 63
    "Detect Enemies", // 64
    "Blood Ward", // 65
    "True Blood", // 66
    "Divine Zeal", // 67
    "Maximise", // 68
    "Minimise", // 69
    "Weakness", // 70
    "Incoherence", // 71
    "Overcharge", // 72
    "Envenom Weapon", // 73
    "Magic Grease", // 74
    "Command", // 75
    "Mimic Void", // 76
    "Curse Flesh", // 77
    "Numbing Bolt", // 78
    "Delay Pain", // 79
    "Seek Creature", // 80
    "Taboo", // 81
    "Courage", // 82
    "Cowardice", // 83
    "Spores", // 84
    "Abundance", // 85
    "Greater Abundance", // 86
    "Preserve", // 87
    "Mist Form", // 88
    "Force Shield", // 89
    "Lighten Load", // 90
    "Attract Items", // 91
    "Return Item", // 92
    "Demesne Door", // 93
    "Reflector Shield", // 94
    "Dizzy", // 95
    "Spin", // 96
    "Critical Spell", // 97
    "Magic Well", // 98
    "Static", // 99
    "Absorb Magic", // 100
    "Flame Cloak", // 101
    "Dusted", // 102
    "Noise Visibility", // 103
    "Ration Spicy", // 104
    "Ration Sour", // 105
    "Ration Bitter", // 106
    "Ration Hearty", // 107
    "Ration Herbal", // 108
    "Ration Sweet", // 109
    "Growth", // 110
    "Thorns", // 111
    "Bladevines", // 112
    "Bastion Mushroom", // 113
    "Bastion Roots", // 114
    "Foci Light Peace", // 115
    "Foci Light Justice", // 116
    "Foci Light Providence", // 117
    "Foci Light Purity", // 118
    "Foci Light Sanctuary", // 119
    "Stasis", // 120
    "Hp Mp Regen", // 121
    "Disrupted", // 122
    "Frost", // 123
    "Magicians Armor", // 124
    "Project Spirit", // 125
    "Defy Flesh", // 126
    "Pinpoint Damage", // 127
    "Salamander Heart", // 128
    "Divine Fire", // 129
    "Healing Word", // 130
    "Holy Fire", // 131
    "Sigil", // 132
    "Sanctuary", // 133
    "Ducked", // 134
};
const char* monsterEffectDisplayName(int effect)
{
    if ( effect >= 0 && effect < 135 && monsterEffectDisplayNames[effect] != nullptr )
    {
        return monsterEffectDisplayNames[effect];
    }
    return "Unknown Effect";
}

static const int monsterSafeEffects[] = { EFF_ASLEEP, EFF_POISONED, EFF_STUNNED, EFF_CONFUSED, EFF_DRUNK, EFF_INVISIBLE, EFF_BLIND, EFF_FAST, EFF_PARALYZED, EFF_LEVITATING, EFF_TELEPATH, EFF_BLEEDING, EFF_SLOW, EFF_MAGICRESIST, EFF_MAGICREFLECT, EFF_HP_REGEN, EFF_MP_REGEN, EFF_PACIFY, EFF_WEBBED, EFF_FEAR, EFF_MAGICAMPLIFY, EFF_DISORIENTED, EFF_TROLLS_BLOOD, EFF_ROOTED, EFF_PWR, EFF_AGILITY, EFF_WEAKNESS, EFF_COURAGE, EFF_COWARDICE, EFF_FROST };
static bool monsterEffectAllowed(int effect)
{
    if ( effect < 0 || effect >= 135 ) return false;
    if ( monsterEffectsShowAll ) return true;
    for ( int safeEffect : monsterSafeEffects ) if ( safeEffect == effect ) return true;
    return false;
}

bool monsterEffectCanSelect(int effect)
{
    return monsterEffectAllowed(effect);
}

static std::string monsterEffectLower(const char* text)
{
    std::string result = text ? text : "";
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

void monsterEffectsUpdateSelectionFromFields()
{
    if ( inputstr == monsterEffectIdText )
    {
        const int requested = atoi(monsterEffectIdText);
        if ( monsterEffectAllowed(requested) ) monsterEffectSelectedId = requested;
    }
    else if ( inputstr == monsterEffectSearchText && monsterEffectSearchText[0] != '\0' )
    {
        const std::string query = monsterEffectLower(monsterEffectSearchText);
        for ( int effect = 0; effect < 135; ++effect )
        {
            if ( !monsterEffectAllowed(effect) ) continue;
            if ( monsterEffectLower(monsterEffectDisplayName(effect)).find(query) != std::string::npos )
            {
                monsterEffectSelectedId = effect;
                snprintf(monsterEffectIdText, sizeof(monsterEffectIdText), "%d", effect);
                break;
            }
        }
    }
}

static void monsterEffectsSelectDirection(int direction)
{
    std::vector<int> allowedEffects;
    allowedEffects.reserve(135);
    for ( int effect = 0; effect < 135; ++effect )
    {
        if ( monsterEffectAllowed(effect) )
        {
            allowedEffects.push_back(effect);
        }
    }

    if ( allowedEffects.empty() )
    {
        return;
    }

    auto current = std::find(allowedEffects.begin(), allowedEffects.end(), monsterEffectSelectedId);
    int selectedIndex = 0;
    if ( current != allowedEffects.end() )
    {
        selectedIndex = static_cast<int>(std::distance(allowedEffects.begin(), current));
    }

    const int count = static_cast<int>(allowedEffects.size());
    selectedIndex = (selectedIndex + direction + count) % count;
    monsterEffectSelectedId = allowedEffects[selectedIndex];
    snprintf(monsterEffectIdText, sizeof(monsterEffectIdText), "%d", monsterEffectSelectedId);
    snprintf(monsterEffectSearchText, sizeof(monsterEffectSearchText), "%s",
        monsterEffectDisplayName(monsterEffectSelectedId));

    // Leave the search field after using the arrow buttons. Otherwise the
    // next editor frame can reinterpret the selected effect name as a partial
    // search and jump to a different earlier matching effect.
    inputstr = monsterEffectIdText;
    inputlen = 3;
    editproperty = 1001;
    cursorflash = ticks;
}
void buttonMonsterEffectsSelectPrev(button_t*) { monsterEffectsSelectDirection(-1); }
void buttonMonsterEffectsSelectNext(button_t*) { monsterEffectsSelectDirection(1); }

static Stat* monsterEffectsStats() { return selectedEntity[0] ? selectedEntity[0]->getStats() : nullptr; }
static int monsterEffectAtRow(int target) { Stat* s=monsterEffectsStats(); if(!s) return -1; int row=0; for(int e=0;e<135;++e){ if(s->getEffectActive(e)){ if(row==target) return e; ++row; }} return -1; }
static int monsterEffectRow(button_t* my,int col){ for(int r=0;r<8;++r) if(monsterEffectButtons[r][col]==my) return r; return -1; }
static void rebuildMonsterEffectsButtons();
static void hideFocusedEditorButtons()
{
    for ( node_t* node = button_l.first; node != nullptr; node = node->next )
    {
        button_t* button = static_cast<button_t*>(node->element);
        if ( button != nullptr && button->focused )
        {
            button->visible = 0;
            button->focused = 0;
        }
    }
}
void buttonMonsterEffectsOpen(button_t*)
{
    hideFocusedEditorButtons();
    newwindow = 39;
    subwindow = 1;
    menuVisible = 0;
    subx1 = xres / 2 - 330;
    subx2 = xres / 2 + 330;
    suby1 = yres / 2 - 220;
    suby2 = yres / 2 + 220;
    strcpy(subtext, "Monster Starting Effects:");
    rebuildMonsterEffectsButtons();
}
void buttonMonsterEffectsDone(button_t*)
{
    hideFocusedEditorButtons();
    newwindow = 2;
    buttonSpriteProperties(nullptr);
}
void buttonMonsterEffectsAdd(button_t*)
{
    Stat* stats = monsterEffectsStats();
    monsterEffectsUpdateSelectionFromFields();
    if ( !stats || !monsterEffectAllowed(monsterEffectSelectedId) ) return;
    int count = 0;
    for ( int effect = 0; effect < 135; ++effect ) count += stats->getEffectActive(effect) ? 1 : 0;
    if ( count >= 8 || stats->getEffectActive(monsterEffectSelectedId) ) return;
    stats->setEffectActive(monsterEffectSelectedId, 1);
    stats->EFFECTS_TIMERS[monsterEffectSelectedId] = 30 * TICKS_PER_SECOND;
    rebuildMonsterEffectsButtons();
}

void buttonMonsterEffectsRemove(button_t* my)
{
    Stat* stats = monsterEffectsStats();
    const int row = monsterEffectRow(my, 6);
    const int effect = monsterEffectAtRow(row);
    if ( !stats || effect < 0 )
    {
        return;
    }

    // setEffectActive() preserves an existing nonzero strength, so it cannot
    // reliably remove an editor-configured effect. Clear the effect value and
    // timer directly, then rebuild the rows so the removed row disappears and
    // all later effects shift upward immediately.
    stats->setEffectValueUnsafe(effect, 0);
    stats->EFFECTS_TIMERS[effect] = 0;
    rebuildMonsterEffectsButtons();
}

void buttonMonsterEffectsCycle(button_t* my)
{
    const int effect = monsterEffectAtRow(monsterEffectRow(my, 0));
    if ( effect >= 0 )
    {
        monsterEffectSelectedId = effect;
        snprintf(monsterEffectIdText, sizeof(monsterEffectIdText), "%d", effect);
        snprintf(monsterEffectSearchText, sizeof(monsterEffectSearchText), "%s", monsterEffectDisplayName(effect));
    }
}

void buttonMonsterEffectsStrengthDown(button_t* my)
{
    Stat* stats = monsterEffectsStats();
    const int effect = monsterEffectAtRow(monsterEffectRow(my, 1));
    if ( stats && effect >= 0 )
    {
        const Uint8 currentStrength = stats->getEffectActive(effect);
        const Uint8 newStrength = static_cast<Uint8>(std::max<int>(1, currentStrength - 1));
        stats->setEffectValueUnsafe(effect, newStrength);
    }
    rebuildMonsterEffectsButtons();
}

void buttonMonsterEffectsStrengthUp(button_t* my)
{
    Stat* stats = monsterEffectsStats();
    const int effect = monsterEffectAtRow(monsterEffectRow(my, 2));
    if ( stats && effect >= 0 )
    {
        stats->setEffectActive(effect, std::min<int>(20, stats->getEffectActive(effect) + 1));
    }
    rebuildMonsterEffectsButtons();
}

void buttonMonsterEffectsDurationDown(button_t* my)
{
    Stat* stats = monsterEffectsStats();
    const int effect = monsterEffectAtRow(monsterEffectRow(my, 3));
    if ( stats && effect >= 0 && stats->EFFECTS_TIMERS[effect] >= 0 )
    {
        stats->EFFECTS_TIMERS[effect] = std::max(5 * TICKS_PER_SECOND,
            stats->EFFECTS_TIMERS[effect] - 5 * TICKS_PER_SECOND);
    }
    rebuildMonsterEffectsButtons();
}

void buttonMonsterEffectsDurationUp(button_t* my)
{
    Stat* stats = monsterEffectsStats();
    const int effect = monsterEffectAtRow(monsterEffectRow(my, 4));
    if ( stats && effect >= 0 && stats->EFFECTS_TIMERS[effect] >= 0 )
    {
        stats->EFFECTS_TIMERS[effect] = std::min(3600 * TICKS_PER_SECOND,
            stats->EFFECTS_TIMERS[effect] + 5 * TICKS_PER_SECOND);
    }
    rebuildMonsterEffectsButtons();
}

void buttonMonsterEffectsPermanent(button_t* my)
{
    Stat* stats = monsterEffectsStats();
    const int effect = monsterEffectAtRow(monsterEffectRow(my, 5));
    if ( stats && effect >= 0 )
    {
        stats->EFFECTS_TIMERS[effect] = stats->EFFECTS_TIMERS[effect] < 0
            ? 30 * TICKS_PER_SECOND : -1;
    }
    rebuildMonsterEffectsButtons();
}

void buttonMonsterEffectsToggleAll(button_t* my)
{
    monsterEffectsShowAll = !monsterEffectsShowAll;

    if ( !monsterEffectsShowAll && !monsterEffectAllowed(monsterEffectSelectedId) )
    {
        monsterEffectSelectedId = EFF_BLIND;
        snprintf(monsterEffectIdText, sizeof(monsterEffectIdText), "%d", monsterEffectSelectedId);
        snprintf(monsterEffectSearchText, sizeof(monsterEffectSearchText), "%s",
            monsterEffectDisplayName(monsterEffectSelectedId));
    }

    if ( my )
    {
        strcpy(my->label, monsterEffectsShowAll ? "All Effects: ON" : "All Effects: OFF");
    }
}

void monsterEffectsSetRowsVisible(bool visible)
{
    for ( int row = 0; row < 8; ++row )
    {
        for ( int column = 0; column < 7; ++column )
        {
            if ( monsterEffectButtons[row][column] )
            {
                monsterEffectButtons[row][column]->visible = visible ? 1 : 0;
            }
        }
    }
}

static void rebuildMonsterEffectsButtons()
{
    for ( int row = 0; row < 8; ++row )
    {
        for ( int column = 0; column < 7; ++column )
        {
            if ( monsterEffectButtons[row][column] )
            {
                monsterEffectButtons[row][column]->visible = 0;
            }
            monsterEffectButtons[row][column] = nullptr;
        }
    }

    Stat* stats = monsterEffectsStats();
    for ( int row = 0; row < 8; ++row )
    {
        const int effect = monsterEffectAtRow(row);
        if ( effect < 0 )
        {
            break;
        }

        const int y = suby1 + 100 + row * 38;
        char effectLabel[128];
        snprintf(effectLabel, sizeof(effectLabel), "%s  (ID %d)", monsterEffectDisplayName(effect), effect);

        const char* labels[7] =
        {
            effectLabel,
            "-",
            "+",
            "-",
            "+",
            stats && stats->EFFECTS_TIMERS[effect] < 0 ? "[X] Perm" : "[ ] Perm",
            "Remove"
        };
        const int xPositions[7] =
        {
            subx1 + 16,
            subx1 + 288,
            subx1 + 318,
            subx1 + 390,
            subx1 + 420,
            subx1 + 458,
            subx1 + 558
        };
        const int widths[7] = { 262, 24, 24, 24, 24, 92, 58 };
        void (*actions[7])(button_t*) =
        {
            buttonMonsterEffectsCycle,
            buttonMonsterEffectsStrengthDown,
            buttonMonsterEffectsStrengthUp,
            buttonMonsterEffectsDurationDown,
            buttonMonsterEffectsDurationUp,
            buttonMonsterEffectsPermanent,
            buttonMonsterEffectsRemove
        };

        for ( int column = 0; column < 7; ++column )
        {
            button_t* button = newButton();
            snprintf(button->label, sizeof(button->label), "%s", labels[column]);
            button->x = xPositions[column];
            button->y = y;
            button->sizex = widths[column];
            button->sizey = 16;
            button->action = actions[column];
            button->visible = 1;
            button->focused = 1;
            monsterEffectButtons[row][column] = button;
        }
    }


    monsterEffectsAddButton = newButton();
    strcpy(monsterEffectsAddButton->label, "Add Effect");
    monsterEffectsAddButton->x = subx1 + 16;
    monsterEffectsAddButton->y = suby2 - 30;
    monsterEffectsAddButton->sizex = 144;
    monsterEffectsAddButton->sizey = 16;
    monsterEffectsAddButton->action = buttonMonsterEffectsAdd;
    monsterEffectsAddButton->visible = 1;
    monsterEffectsAddButton->focused = 1;

    monsterEffectsToggleButton = newButton();
    strcpy(monsterEffectsToggleButton->label,
        monsterEffectsShowAll ? "All Effects: ON" : "All Effects: OFF");
    monsterEffectsToggleButton->x = subx1 + 172;
    monsterEffectsToggleButton->y = suby2 - 30;
    monsterEffectsToggleButton->sizex = 176;
    monsterEffectsToggleButton->sizey = 16;
    monsterEffectsToggleButton->action = buttonMonsterEffectsToggleAll;
    monsterEffectsToggleButton->visible = 1;
    monsterEffectsToggleButton->focused = 1;

    monsterEffectsDoneButton = newButton();
    strcpy(monsterEffectsDoneButton->label, "Done");
    monsterEffectsDoneButton->x = subx2 - 72;
    monsterEffectsDoneButton->y = suby2 - 30;
    monsterEffectsDoneButton->sizex = 56;
    monsterEffectsDoneButton->sizey = 16;
    monsterEffectsDoneButton->action = buttonMonsterEffectsDone;
    monsterEffectsDoneButton->visible = 1;
    monsterEffectsDoneButton->focused = 1;
}

void buttonMonsterItems(button_t* my)
{
    loadSAMItemCatalog();
	int spacing = 20;
	int pad_y2 = suby1 + 28 + 2 * spacing;
	int pad_x3 = 40;
	int pad_x4 = subx2 - 112;
	char tmpStr[32] = "";
	button_t* button = NULL;

	itemSelect = 0;

	inputstr = spriteProperties[0];
	cursorflash = ticks;
	menuVisible = 0;
	subwindow = 1;
	slidery = 0;
	subx1 = xres / 2 - 200;
	subx2 = xres / 2 + 200;
	suby1 = yres / 2 - 158;
	suby2 = yres / 2 + 158;
	strcpy(subtext, "Monster Item Properties:");

	Stat* tmpSpriteStats = selectedEntity[0]->getStats();

	// stores any modified monster stats, to be restored when window is closed.

	for ( int i = 0; i < sizeof(spriteProperties) / sizeof(spriteProperties[0]); i++ )
	{
		strcpy(tmpSpriteProperties[i], spriteProperties[i]);
	}

	if ( my == butMonsterHelm )
	{
		itemSlotSelected = 0;
	}
	else if ( my == butMonsterWeapon )
	{
		itemSlotSelected = 1;
	}
	else if ( my == butMonsterShield )
	{
		itemSlotSelected = 2;
	}
	else if ( my == butMonsterArmor )
	{
		itemSlotSelected = 3;
	}
	else if ( my == butMonsterBoots )
	{
		itemSlotSelected = 4;
	}
	else if ( my == butMonsterRing )
	{
		itemSlotSelected = 5;
	}
	else if ( my == butMonsterAmulet )
	{
		itemSlotSelected = 6;
	}
	else if ( my == butMonsterCloak )
	{
		itemSlotSelected = 7;
	}
	else if ( my == butMonsterMask )
	{
		itemSlotSelected = 8;
	}
	else if ( my == butMonsterGloves )
	{
		itemSlotSelected = 9;
	}
	else if ( my == butMonsterItem1 )
	{
		itemSlotSelected = 10 + monsterInventoryPage * 6 + 0;
	}
	else if ( my == butMonsterItem2 )
	{
		itemSlotSelected = 10 + monsterInventoryPage * 6 + 1;
	}
	else if ( my == butMonsterItem3 )
	{
		itemSlotSelected = 10 + monsterInventoryPage * 6 + 2;
	}
	else if ( my == butMonsterItem4 )
	{
		itemSlotSelected = 10 + monsterInventoryPage * 6 + 3;
	}
	else if ( my == butMonsterItem5 )
	{
		itemSlotSelected = 10 + monsterInventoryPage * 6 + 4;
	}
	else if ( my == butMonsterItem6 )
	{
		itemSlotSelected = 10 + monsterInventoryPage * 6 + 5;
	}
	else
	{
		itemSlotSelected = -1;
	}

	newwindow = 5;


	if ( butMonsterHelm != NULL )
	{
		butMonsterHelm->visible = 0;
	}
	if ( butMonsterWeapon != NULL )
	{
		butMonsterWeapon->visible = 0;
	}
	if ( butMonsterShield != NULL )
	{
		butMonsterShield->visible = 0;
	}
	if ( butMonsterArmor != NULL )
	{
		butMonsterArmor->visible = 0;
	}
	if ( butMonsterRing != NULL )
	{
		butMonsterRing->visible = 0;
	}
	if ( butMonsterAmulet != NULL )
	{
		butMonsterAmulet->visible = 0;
	}
	if ( butMonsterBoots != NULL )
	{
		butMonsterBoots->visible = 0;
	}
	if ( butMonsterCloak != NULL )
	{
		butMonsterCloak->visible = 0;
	}
	if ( butMonsterMask != NULL )
	{
		butMonsterMask->visible = 0;
	}
	if ( butMonsterGloves != NULL )
	{
		butMonsterGloves->visible = 0;
	}
	if ( butMonsterItem1 != NULL )
	{
		butMonsterItem1->visible = 0;
	}
	if ( butMonsterItem2 != NULL )
	{
		butMonsterItem2->visible = 0;
	}
	if ( butMonsterItem3 != NULL )
	{
		butMonsterItem3->visible = 0;
	}
	if ( butMonsterItem4 != NULL )
	{
		butMonsterItem4->visible = 0;
	}
	if ( butMonsterItem5 != NULL )
	{
		butMonsterItem5->visible = 0;
	}
	if ( butMonsterItem6 != NULL )
	{
		butMonsterItem6->visible = 0;
	}
	if ( butMonsterInventoryPrev != NULL )
	{
		butMonsterInventoryPrev->visible = 0;
		butMonsterInventoryPrev->focused = 0;
	}
	if ( butMonsterInventoryNext != NULL )
	{
		butMonsterInventoryNext->visible = 0;
		butMonsterInventoryNext->focused = 0;
	}
	if ( butMonsterInventoryAddSlot != NULL )
	{
		butMonsterInventoryAddSlot->visible = 0;
		butMonsterInventoryAddSlot->focused = 0;
	}
	if ( butMonsterInventoryRemoveSlot != NULL )
	{
		butMonsterInventoryRemoveSlot->visible = 0;
		butMonsterInventoryRemoveSlot->focused = 0;
	}
	if ( butMonsterInventorySaveTemplate != NULL )
	{
		butMonsterInventorySaveTemplate->visible = 0;
		butMonsterInventorySaveTemplate->focused = 0;
	}
	if ( butMonsterEquipmentSaveTemplate != NULL )
	{
		butMonsterEquipmentSaveTemplate->visible = 0;
		butMonsterEquipmentSaveTemplate->focused = 0;
	}
	if ( butMonsterEffectsOpenButton != NULL )
	{
		butMonsterEffectsOpenButton->visible = 0;
		butMonsterEffectsOpenButton->focused = 0;
	}
	if ( butMonsterOK != NULL )
	{
		butMonsterOK->visible = 0;
	}
	if ( butMonsterCancel != NULL )
	{
		butMonsterCancel->visible = 0;
	}
	if ( butMonsterX != NULL )
	{
		butMonsterX->visible = 0;
	}
	snprintf(spriteProperties[0], sizeof(spriteProperties[0]), "%d",
		static_cast<int>(editorItemPropertyValueForStoredValue(
			tmpSpriteStats->EDITOR_ITEMS[
				itemSlotSelected * ITEM_SLOT_NUMPROPERTIES],
			tmpSpriteStats->EDITOR_ITEM_STABLE_IDS[itemSlotSelected])));
	snprintf(spriteProperties[1], 5, "%d", tmpSpriteStats->EDITOR_ITEMS[itemSlotSelected * ITEM_SLOT_NUMPROPERTIES + 1]);
	if ( (int)tmpSpriteStats->EDITOR_ITEMS[itemSlotSelected * ITEM_SLOT_NUMPROPERTIES + 2] == 10 )
	{
		strcpy(spriteProperties[2], "00"); //bless random
	}
	else
	{
		snprintf(spriteProperties[2], 4, "%d", (int)tmpSpriteStats->EDITOR_ITEMS[itemSlotSelected * ITEM_SLOT_NUMPROPERTIES + 2]); //bless
	}
	snprintf(spriteProperties[3], 5, "%d", tmpSpriteStats->EDITOR_ITEMS[itemSlotSelected * ITEM_SLOT_NUMPROPERTIES + 3]);
	snprintf(spriteProperties[4], 5, "%d", tmpSpriteStats->EDITOR_ITEMS[itemSlotSelected * ITEM_SLOT_NUMPROPERTIES + 4]);
	snprintf(spriteProperties[5], 5, "%d", tmpSpriteStats->EDITOR_ITEMS[itemSlotSelected * ITEM_SLOT_NUMPROPERTIES + 5]);
	snprintf(spriteProperties[6], 5, "%d", tmpSpriteStats->EDITOR_ITEMS[itemSlotSelected * ITEM_SLOT_NUMPROPERTIES + 6]);

	butMonsterItemOK = newButton();
	strcpy(butMonsterItemOK->label, "  OK  ");
	butMonsterItemOK->x = subx2 - 128;
	butMonsterItemOK->y = suby2 - 24;
	butMonsterItemOK->sizex = 56;
	butMonsterItemOK->sizey = 16;
	butMonsterItemOK->action = &buttonSpritePropertiesConfirm;
	butMonsterItemOK->visible = 1;
	butMonsterItemOK->focused = 1;

	butMonsterItemCancel = newButton();
	strcpy(butMonsterItemCancel->label, "Cancel");
	butMonsterItemCancel->x = subx2 - 64;
	butMonsterItemCancel->y = suby2 - 24;
	butMonsterItemCancel->sizex = 56;
	butMonsterItemCancel->sizey = 16;
	butMonsterItemCancel->action = &buttonCloseSpriteSubwindow;
	butMonsterItemCancel->visible = 1;
	butMonsterItemCancel->focused = 1;

	butMonsterItemX = newButton();
	strcpy(butMonsterItemX->label, "X");
	butMonsterItemX->x = subx2 - 16;
	butMonsterItemX->y = suby1;
	butMonsterItemX->sizex = 16;
	butMonsterItemX->sizey = 16;
	butMonsterItemX->action = &buttonCloseSpriteSubwindow;
	butMonsterItemX->visible = 1;
	butMonsterItemX->focused = 1;
}

void initMonsterPropertiesWindow()
{
    cursorflash = ticks;
    menuVisible = 0;
    subwindow = 1;
    newwindow = 2;

    subx1 = xres / 2 - 260;
    subx2 = xres / 2 + 260;

    /*
     * The authored squad, elite, and field-guide section extends below
     * the original monster property controls. Use nearly the entire
     * available screen height so all controls and descriptions remain
     * inside the window.
     */
    suby1 = 16;
    suby2 = yres - 16;

    if ( subx1 < 16 )
    {
        subx1 = 16;
    }
    if ( subx2 > xres - 16 )
    {
        subx2 = xres - 16;
    }

    /*
     * Keep a usable minimum height on unusually small editor windows.
     */
    if ( suby2 - suby1 < 620 )
    {
        suby1 = 4;
        suby2 = yres - 4;
    }

	strcpy(subtext, "Sprite properties: ");
	strcat(subtext, spriteEditorNameStrings[selectedEntity[0]->sprite]);
}

void copyMonsterStatToPropertyStrings(Stat* tmpSpriteStats)
{
	if ( tmpSpriteStats != NULL )
	{
		strcpy(spriteProperties[0], tmpSpriteStats->name);
		snprintf(spriteProperties[1], 5, "%d", tmpSpriteStats->MAXHP);
		snprintf(spriteProperties[2], 5, "%d", tmpSpriteStats->HP);
		snprintf(spriteProperties[3], 5, "%d", tmpSpriteStats->MAXMP);
		snprintf(spriteProperties[4], 5, "%d", tmpSpriteStats->MP);
		snprintf(spriteProperties[5], 4, "%d", tmpSpriteStats->LVL);
		snprintf(spriteProperties[6], 4, "%d", tmpSpriteStats->GOLD);
		snprintf(spriteProperties[7], 4, "%d", tmpSpriteStats->STR);
		snprintf(spriteProperties[8], 4, "%d", tmpSpriteStats->DEX);
		snprintf(spriteProperties[9], 4, "%d", tmpSpriteStats->CON);
		snprintf(spriteProperties[10], 4, "%d", tmpSpriteStats->INT);
		snprintf(spriteProperties[11], 4, "%d", tmpSpriteStats->PER);
		snprintf(spriteProperties[12], 4, "%d", tmpSpriteStats->CHR);
		snprintf(spriteProperties[13], 5, "%d", tmpSpriteStats->RANDOM_MAXHP + tmpSpriteStats->MAXHP);
		snprintf(spriteProperties[14], 5, "%d", tmpSpriteStats->RANDOM_HP + tmpSpriteStats->HP);
		snprintf(spriteProperties[15], 5, "%d", tmpSpriteStats->RANDOM_MAXMP + tmpSpriteStats->MAXMP);
		snprintf(spriteProperties[16], 5, "%d", tmpSpriteStats->RANDOM_MP + tmpSpriteStats->MP);
		snprintf(spriteProperties[17], 4, "%d", tmpSpriteStats->RANDOM_LVL + tmpSpriteStats->LVL);
		snprintf(spriteProperties[18], 4, "%d", tmpSpriteStats->RANDOM_GOLD + tmpSpriteStats->GOLD);
		snprintf(spriteProperties[19], 4, "%d", tmpSpriteStats->RANDOM_STR + tmpSpriteStats->STR);
		snprintf(spriteProperties[20], 4, "%d", tmpSpriteStats->RANDOM_DEX + tmpSpriteStats->DEX);
		snprintf(spriteProperties[21], 4, "%d", tmpSpriteStats->RANDOM_CON + tmpSpriteStats->CON);
		snprintf(spriteProperties[22], 4, "%d", tmpSpriteStats->RANDOM_INT + tmpSpriteStats->INT);
		snprintf(spriteProperties[23], 4, "%d", tmpSpriteStats->RANDOM_PER + tmpSpriteStats->PER);
		snprintf(spriteProperties[24], 4, "%d", tmpSpriteStats->RANDOM_CHR + tmpSpriteStats->CHR);
		snprintf(spriteProperties[25], 4, "%d", tmpSpriteStats->MISC_FLAGS[STAT_FLAG_NPC]);
		/*
		* The editor's dedicated custom dialogue assignment field.
		*/
		strncpy(
			spriteProperties[26],
			tmpSpriteStats->customDialogueID,
			sizeof(spriteProperties[26]) - 1
		);

		spriteProperties[26][
			sizeof(spriteProperties[26]) - 1
		] = '\0';

		int disposition = 0;
		switch ( tmpSpriteStats->monsterForceAllegiance )
		{
			case Stat::MONSTER_FORCE_PLAYER_NEUTRAL:
				disposition = 1;
				break;
			case Stat::MONSTER_FORCE_PLAYER_ALLY:
			case Stat::MONSTER_FORCE_PLAYER_RECRUITABLE:
				disposition = 2;
				break;
			case Stat::MONSTER_FORCE_PLAYER_ENEMY:
			case Stat::MONSTER_FORCE_ALLEGIANCE_NONE:
			default:
				disposition = 0;
				break;
		}
		snprintf(
			spriteProperties[MONSTER_PROPERTY_DISPOSITION],
			sizeof(spriteProperties[MONSTER_PROPERTY_DISPOSITION]),
			"%d",
			disposition
		);
		snprintf(
			spriteProperties[MONSTER_PROPERTY_RECRUITABLE],
			sizeof(spriteProperties[MONSTER_PROPERTY_RECRUITABLE]),
			"%d",
			tmpSpriteStats->monsterIsRecruitable() ? 1 : 0
		);
		snprintf(
			spriteProperties[MONSTER_PROPERTY_DIALOGUE_ENABLED],
			sizeof(spriteProperties[MONSTER_PROPERTY_DIALOGUE_ENABLED]),
			"%d",
			tmpSpriteStats->customDialogueID[0] != '\0' ? 1 : 0
		);
		snprintf(
			spriteProperties[MONSTER_PROPERTY_MINIMIMIC_APPEARANCE],
			sizeof(spriteProperties[MONSTER_PROPERTY_MINIMIMIC_APPEARANCE]),
			"%d",
			tmpSpriteStats->type == MINIMIMIC
				&& tmpSpriteStats->MISC_FLAGS[STAT_FLAG_MINIMIMIC_APPEARANCE]
					== MINIMIMIC_APPEARANCE_SCALED_MIMIC
				? MINIMIMIC_APPEARANCE_SCALED_MIMIC
				: MINIMIMIC_APPEARANCE_BABY
		);

		/* Restore authored squad fields when reopening monster properties. */
		snprintf(
			spriteProperties[27],
			sizeof(spriteProperties[27]),
			"%d",
			tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_SQUAD_ID]
		);
		snprintf(
			spriteProperties[28],
			sizeof(spriteProperties[28]),
			"%d",
			tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_SQUAD_OPTIONS]
		);
		snprintf(
			spriteProperties[29],
			sizeof(spriteProperties[29]),
			"%d",
			tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_ELITE_PRESET]
		);
		snprintf(
			spriteProperties[30],
			sizeof(spriteProperties[30]),
			"%d",
			tmpSpriteStats->MISC_FLAGS[STAT_FLAG_AUTHORED_SQUAD_DEFEAT_ID]
		);

		if ( tmpSpriteStats->MISC_FLAGS[STAT_FLAG_DISABLE_MINIBOSS] == 0 )
		{
			strcpy(spriteProperties[31], "");
		}
		else
		{
			strcpy(spriteProperties[31], "disable");
		}
	}
	return;
}
