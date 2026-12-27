#include "sam/sam_item_limits.hpp"
#include "sam/sam_runtime_id_allocator.hpp"
#include "playable_z.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>

namespace
{
bool expect(bool condition, const char* expression)
{
    if ( !condition ) { std::cerr << "FAILED: " << expression << '\n'; }
    return condition;
}

#define EXPECT(expression) do { if (!expect((expression), #expression)) return false; } while (false)

std::string readSource(const char* relative)
{
    std::ifstream input(std::filesystem::path(BARONY_SOURCE_DIR) / relative,
        std::ios::binary);
    std::ostringstream text;
    text << input.rdbuf();
    return input ? text.str() : std::string{};
}

bool contains(const std::string& source, const std::string& token)
{
    return source.find(token) != std::string::npos;
}

bool testRuntimeIdLayout()
{
    EXPECT(SAM_ITEM_ID_BASE == 5000);
    EXPECT(SAM_ITEM_ID_LIMIT == 25000);
    EXPECT(SAM_ITEM_CAPACITY == 20000);
    EXPECT(SAM_ITEM_HUNTERS_WORKBENCH == 6000);
    EXPECT(!samItemIsUnbreakable(0));
    EXPECT(samItemIsUnbreakable(SAMItemTrait::UNBREAKABLE));
    EXPECT(samItemIsUnbreakable(SAMItemTrait::UNBREAKABLE | SAMItemTrait::RANGED));
    EXPECT(!samItemIsUnbreakable(SAMItemTrait::BEATITUDE_AC));

    std::set<int> used{5000, 5001, SAM_ITEM_HUNTERS_WORKBENCH};
    EXPECT(firstAvailableSAMRuntimeItemId(
        [&](int id) { return used.count(id) != 0; }) == 5002);

    used.clear();
    for ( int id = SAM_ITEM_ID_BASE; id < SAM_ITEM_ID_LIMIT; ++id )
    {
        used.insert(id);
    }
    EXPECT(firstAvailableSAMRuntimeItemId(
        [&](int id) { return used.count(id) != 0; }) == -1);
    return true;
}

bool testSpatialContextInheritanceContract()
{
    activeRuntimeSpatialContextStorage() = {};
    {
        const ScopedPlayableFloorRuntimeContext scoped(
            SpatialSpawnContext{5, 77, 19});
        EXPECT(activeRuntimePlayableFloor() == 5);
        EXPECT(activeRuntimeStructuralMapLayer() == 19);
        EXPECT(activeRuntimeSpatialContext().spatialRevision == 77);
    }
    EXPECT(activeRuntimePlayableFloor() == DEFAULT_PLAYABLE_FLOOR);
    EXPECT(activeRuntimeStructuralMapLayer() == 0);
    return true;
}

bool testIntegratedSourceSeams()
{
    const std::string logger = readSource("src/sam/framework/sam_logger.hpp");
    const std::string foundation = readSource("src/sam/sam_foundation.cpp");
    const std::string loader = readSource("src/sam/framework/sam_loader.cpp");
    const std::string lua = readSource("src/sam/framework/sam_lua_runtime.cpp");
    const std::string maps = readSource("src/maps.cpp");
	const std::string rooms = readSource("src/sam/framework/sam_rooms.cpp");
	const std::string catalog = readSource("src/sam/sam_content_catalog.cpp");
	const std::string sounds = readSource("src/sam/framework/sam_sounds.cpp");
	const std::string entity = readSource("src/entity.cpp");
	const std::string net = readSource("src/net.cpp");
	const std::string mainMenu = readSource("src/ui/MainMenu.cpp");
    const std::string game = readSource("src/game.cpp");
    const std::string charclass = readSource("src/charclass.cpp");
    const std::string samTest = readSource("src/sam/framework/sam_test.cpp");
    const std::string modTools = readSource("src/mod_tools.cpp");
    const std::string files = readSource("src/files.cpp");
    const std::string spellSetup = readSource("src/magic/setupSpells.cpp");
    const std::string spellLookup = readSource("src/magic/spell.cpp");
    const std::string spellRuntime = readSource("src/sam/framework/sam_spells.cpp");
    const std::string world = readSource("src/sam/framework/sam_world.cpp");
    const std::string itemsHeader = readSource("src/items.hpp");
    EXPECT(!logger.empty() && !foundation.empty() && !loader.empty());

	EXPECT(contains(logger, "SAM_FRAMEWORK_VERSION \"3.15.0\""));
	EXPECT(contains(spellRuntime, "learn_requirements"));
	EXPECT(contains(spellSetup, "SAMSpells::buildAllEngineSpells();"));
	EXPECT(contains(spellLookup, "SAMSpells::getSpell(spellID)"));
	EXPECT(contains(spellLookup, "spellbookType < NUM_ITEM_SLOTS"));
	EXPECT(contains(readSource("src/charclass.cpp"), "SAMRaces::applySpells(player)"));
	EXPECT(contains(readSource("src/charclass.cpp"), "SAMRaces::applyStats(stat->playerRace, stat)"));
	EXPECT(contains(readSource("src/sam/framework/sam_races.cpp"), "readMonsterList(\"recruits\""));
	EXPECT(contains(readSource("src/item_usage_funcs.cpp"), "checkLearnRequirements"));
	EXPECT(contains(spellRuntime, "resolveSpellIconPath"));
	EXPECT(contains(spellRuntime, "getSkillNameFromID(req.first)"));
	EXPECT(contains(entity, "SAMRaces::declaredAllegiance"));
	EXPECT(contains(files, "completePath(cache_path, \"models.cache\", outputdir)"));
	EXPECT(contains(files, "completePath(resolved_cache_path, cache_path.c_str(), cache_base)"));
	EXPECT(contains(files, "isDefaultModelSourceDirectory(modelRealDir)"));
	EXPECT(contains(files, "isDefaultModelSourceDirectory(modelPath)"));
	EXPECT(contains(files, "normaliseModelSourceDirectory(datadir)"));
    EXPECT(contains(foundation, "SAMItems::setRuntimeIdResolver"));
    EXPECT(contains(foundation, "SAMLoader::load"));
	EXPECT(contains(loader, "SAMLoader::loadResolvedManifests"));
    const auto itemRegistration = loader.find("SAMItems::loadFromManifest(m);");
    const auto classRegistration = loader.find("SAMClasses::loadFromManifest(m);");
    EXPECT(itemRegistration != std::string::npos);
    EXPECT(classRegistration != std::string::npos);
    EXPECT(itemRegistration < classRegistration);
    EXPECT(contains(foundation, "sam:hunters_workbench"));
    EXPECT(!contains(lua, "MAXPLAYERS == 4"));
    EXPECT(contains(lua, "std::array<double, MAXPLAYERS> g_samMoveSpeed"));
    EXPECT(contains(maps, "SAMRooms::roomsFor(levelset)"));
	EXPECT(contains(rooms, "room.sortKey"));
	EXPECT(contains(rooms, "contentFingerprintEntries"));
	EXPECT(contains(catalog, "roomEntries"));
	EXPECT(contains(sounds, "defined(USE_OPENAL)"));
	EXPECT(contains(entity, "SAMCombat::speciesResist"));
	EXPECT(contains(entity, "SAMCombat::fireDamageMultiplierHook"));
	EXPECT(contains(net, "{'SAMF'"));
	EXPECT(contains(net, "SAMSync::receiveFingerprint"));
	EXPECT(contains(net, "SAMSync::sendFingerprint"));
	EXPECT(contains(mainMenu, "SAMSync::requestFingerprint"));
	EXPECT(contains(mainMenu, "lobbyPacketSenderIsServer"));
    EXPECT(contains(game, "SAMLua::dispatchTick"));
    EXPECT(contains(charclass, "SAMClasses::applyStats(classnum, stat)"));
    EXPECT(contains(charclass, "SAMClasses::applyLoadout(player)"));
    EXPECT(contains(charclass, "SAMClasses::applySpells(player)"));
    EXPECT(contains(charclass, "SAMClasses::applyPassives(classnum, stat)"));
    EXPECT(contains(game, "SAMClasses::classIdForIdString(SAMTest::className())"));
    EXPECT(contains(game, "SAMTest::hasCustomRace()"));
    EXPECT(contains(samTest, "s_class.find(':') != std::string::npos"));
    EXPECT(contains(modTools, "if ( classnum < 0 || classnum >= NUMCLASSES )"));
    EXPECT(contains(modTools, "SAMClasses::reapplyHotbarPins(player)"));
    EXPECT(contains(modTools, "Custom hotbar layouts are only available for built-in classes."));
    EXPECT(contains(game, "isRegisteredRuntimeItemId(entity->skill[10])"));
    EXPECT(contains(world, "activeRuntimePlayableFloor()"));
    EXPECT(contains(world, "map.setTileAt"));
    EXPECT(!contains(itemsHeader, "nlohmann/json.hpp"));
    EXPECT(!contains(itemsHeader, "sam/framework/"));
    return true;
}
}

int main()
{
    return testRuntimeIdLayout()
        && testSpatialContextInheritanceContract()
        && testIntegratedSourceSeams()
        ? 0 : 1;
}
