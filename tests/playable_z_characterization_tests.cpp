#include "automatia_identity.hpp"
#include "automatia_save.hpp"
#include "late_join_protocol.hpp"
#include "late_join_state.hpp"
#include "world_packet_scope.hpp"
#include "playable_z.hpp"
#include "editor_stair_properties.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{
bool expect(const bool condition, const char* expression)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << expression << '\n';
    }
    return condition;
}

#define EXPECT(expression) \
    do \
    { \
        if (!expect((expression), #expression)) \
        { \
            return false; \
        } \
    } while (false)

std::filesystem::path sourcePath(const char* relative)
{
    return std::filesystem::path(BARONY_SOURCE_DIR) / relative;
}

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    std::ostringstream contents;
    contents << input.rdbuf();
    if ( !input )
    {
        return {};
    }
    std::string result = contents.str();
    for ( std::size_t offset = 0;
        (offset = result.find("\r\n", offset)) != std::string::npos; )
    {
        result.erase(offset, 1);
    }
    return result;
}

std::string section(
    const std::string& source,
    const std::string& begin,
    const std::string& end)
{
    const std::size_t first = source.find(begin);
    if (first == std::string::npos)
    {
        return {};
    }
    const std::size_t last = source.find(end, first + begin.size());
    if (last == std::string::npos)
    {
        return {};
    }
    return source.substr(first, last - first);
}

bool contains(const std::string& source, const std::string& value)
{
    return source.find(value) != std::string::npos;
}

bool testAuthoredLayerStairFloorBounds()
{
    // Editor destination cap: 32 authored layers, floors 0..31 (shown as 1..32).
    constexpr int highestPlayableFloor = 31;
    EXPECT(EDITOR_STAIR_HIGHEST_FLOOR == highestPlayableFloor);
    // The properties dialog also accepts multi-floor stairs, unlike the palette.
    for (int layer = 0; layer < 32; ++layer)
    {
        const int source = layer > 0 ? layer - 1 : 0;
        for (int delta = -34; delta <= 34; ++delta)
        {
            const bool valid = source <= highestPlayableFloor
                && source + delta >= 0 && source + delta <= highestPlayableFloor;
            EXPECT(editorStairDelta(std::to_string(delta), layer, highestPlayableFloor)
                == (valid ? delta : 0));
        }
    }
    EXPECT(editorStairDelta("+31", 1, highestPlayableFloor) == 31);
    EXPECT(editorStairDelta("-30", 31, highestPlayableFloor) == -30);
    EXPECT(editorStairDelta("-31", 31, highestPlayableFloor) == 0);
    EXPECT(editorStairDelta("32", 1, highestPlayableFloor) == 0);
    EXPECT(editorStairDelta("1", -1, highestPlayableFloor) == 0);
    EXPECT(editorStairDelta("-3", 32, highestPlayableFloor) == 0);
    for (const char* input : {"", "-", "+", "0", "-0", "+-1", "1x", " 1", "0001", "999"})
    {
        EXPECT(editorStairDelta(input, 3, highestPlayableFloor) == 0);
    }

    // Live hint: a partial value stays neutral; only a value that no further
    // digit can fix is an error. Typing "23" must never flash an error on "2".
    EXPECT(editorStairLiveState("", 3, highestPlayableFloor).hint == EditorStairHint::Neutral);
    EXPECT(editorStairLiveState("-", 3, highestPlayableFloor).hint == EditorStairHint::Neutral);
    EXPECT(editorStairLiveState("+", 3, highestPlayableFloor).hint == EditorStairHint::Neutral);
    EXPECT(editorStairLiveState("2", 3, highestPlayableFloor).hint != EditorStairHint::Invalid);
    EXPECT(editorStairLiveState("23", 3, highestPlayableFloor).hint == EditorStairHint::Valid);
    EXPECT(editorStairLiveState("23", 3, highestPlayableFloor).delta == 23);
    // Source floor for layer 3 is 2, so +29 reaches floor 31 and +30 does not.
    EXPECT(editorStairLiveState("29", 3, highestPlayableFloor).hint == EditorStairHint::Valid);
    EXPECT(editorStairLiveState("30", 3, highestPlayableFloor).hint == EditorStairHint::Invalid);
    // "9" is already a complete, in-range move from floor 2.
    EXPECT(editorStairLiveState("9", 3, highestPlayableFloor).hint == EditorStairHint::Valid);
    EXPECT(editorStairLiveState("9", 3, highestPlayableFloor).delta == 9);
    EXPECT(editorStairLiveState("99", 3, highestPlayableFloor).hint == EditorStairHint::Invalid);
    EXPECT(editorStairLiveState("99", 1, highestPlayableFloor).hint == EditorStairHint::Invalid);
    // Negative moves are bounded by the source floor, not the top floor.
    EXPECT(editorStairLiveState("-2", 3, highestPlayableFloor).hint == EditorStairHint::Valid);
    EXPECT(editorStairLiveState("-3", 3, highestPlayableFloor).hint == EditorStairHint::Invalid);
EXPECT(authoredMapLayerStairSourceFloor(0) == 0);
    EXPECT(authoredMapLayerStairSourceFloor(1) == 0);
    EXPECT(authoredMapLayerStairSourceFloor(2) == 1);
    // Palette transition rule. Layer L has source floor L-1, so +1 is valid
    // while the destination L <= highestPlayableFloor, and -1 is valid while
    // the source is at least one floor above zero (L >= 2).
    EXPECT(authoredMapLayerStairTransitionIsInRange(
        0, 1, highestPlayableFloor));
    EXPECT(authoredMapLayerStairTransitionIsInRange(
        31, 1, highestPlayableFloor) == (30 + 1 <= highestPlayableFloor));
    EXPECT(authoredMapLayerStairTransitionIsInRange(
        29, 1, highestPlayableFloor));
    EXPECT(authoredMapLayerStairTransitionIsInRange(
        30, 1, highestPlayableFloor));
    EXPECT(!authoredMapLayerStairTransitionIsInRange(
        1, -1, highestPlayableFloor));
    EXPECT(authoredMapLayerStairTransitionIsInRange(
        2, -1, highestPlayableFloor));
    EXPECT(authoredMapLayerStairTransitionIsInRange(
        30, -1, highestPlayableFloor));
    EXPECT(authoredMapLayerStairTransitionIsInRange(
        31, -1, highestPlayableFloor));
    EXPECT(!authoredMapLayerStairTransitionIsInRange(
        -1, 1, highestPlayableFloor));
    EXPECT(!authoredMapLayerStairTransitionIsInRange(
        2, 0, highestPlayableFloor));
    return true;
}

bool testEntityLocalZContracts()
{
    const std::string mainHeader = readFile(sourcePath("src/main.hpp"));
    const std::string entityHeader = readFile(sourcePath("src/entity.hpp"));
    const std::string entityShared =
        readFile(sourcePath("src/entity_shared.cpp"));
    const std::string player = readFile(sourcePath("src/actplayer.cpp"));
    const std::string monster = readFile(sourcePath("src/actmonster.cpp"));
    const std::string arrow = readFile(sourcePath("src/actarrow.cpp"));

    EXPECT(!mainHeader.empty());
    EXPECT(!entityHeader.empty());
    EXPECT(!entityShared.empty());
    EXPECT(!player.empty());
    EXPECT(!monster.empty());
    EXPECT(!arrow.empty());

    EXPECT(contains(entityHeader, "real_t x, y, z;"));
    EXPECT(contains(entityHeader, "real_t new_x, new_y, new_z;"));
    EXPECT(contains(entityHeader, "real_t vel_x, vel_y, vel_z;"));
    EXPECT(contains(entityShared, "z = 0;"));
    EXPECT(contains(entityShared, "new_z = 0;"));
    EXPECT(contains(entityShared, "vel_z = 0;"));

    // Existing player z is a continuously rewritten local model elevation.
    EXPECT(contains(player, "my->z = -1;"));
    EXPECT(contains(player, "my->z -= 1; // floating"));
    EXPECT(contains(player, "bodypart->z = my->z;"));
    EXPECT(contains(player, "cameraSetpointZ = (my->z * 2)"));

    // Monsters likewise animate or move vertically within the one floor.
    EXPECT(contains(monster, "my->z -= .25;"));
    EXPECT(contains(monster, "my->z += .5; // descend slowly"));

    // Projectile gravity operates directly on the same continuous local z.
    EXPECT(contains(arrow, "ARROW_VELZ += my->arrowFallSpeed;"));
    EXPECT(contains(arrow, "my->z += ARROW_VELZ;"));
    return true;
}

bool testOneFloorCollisionContracts()
{
    const std::string collision = readFile(sourcePath("src/collision.cpp"));
    const std::string net = readFile(sourcePath("src/net.cpp"));
    const std::string entity = readFile(sourcePath("src/entity.cpp"));
    EXPECT(!collision.empty());

    const std::string distance = section(
        collision, "real_t entityDist(Entity* my, Entity* your)",
        "Entity* entityClicked");
    EXPECT(!distance.empty());
    EXPECT(contains(distance, "my->playableFloor != your->playableFloor"));
    EXPECT(contains(distance, "std::numeric_limits<real_t>::infinity()"));
    EXPECT(contains(distance, "dx = my->x - your->x;"));
    EXPECT(contains(distance, "dy = my->y - your->y;"));
    EXPECT(!contains(distance, "->z"));

    const std::string overlap = section(
        collision, "bool entityInsideEntity(Entity* entity1, Entity* entity2)",
        "bool entityInsideSomething");
    EXPECT(!overlap.empty());
    EXPECT(contains(overlap, "entity1->playableFloor != entity2->playableFloor"));
    EXPECT(contains(overlap, "entity1->x"));
    EXPECT(contains(overlap, "entity1->y"));
    EXPECT(!contains(overlap, "->z"));

    const std::string tile = section(
        collision, "static bool entityInsideTileWithTiles(",
        "bool entityInsideTile(Entity* entity, int x, int y, int z");
    EXPECT(!tile.empty());
    EXPECT(contains(tile, "z == OBSTACLELAYER"));
    EXPECT(contains(tile, "z != OBSTACLELAYER && z != 0"));
    EXPECT(contains(tile, "resolvedLayer"));
    EXPECT(contains(tile, "floorTiles"));

    const std::string tileWrapper = section(
        collision, "bool entityInsideTile(Entity* entity, int x, int y, int z",
        "bool entityInsideEntity");
    EXPECT(!tileWrapper.empty());
    EXPECT(contains(tileWrapper, "map.playableFloorUsesAuthoredLayerStack(playableFloor)"));
    EXPECT(contains(tileWrapper, "floorLayerOffset = authoredStack ? playableFloor : 0"));
    return true;
}

bool testMapFormatContracts()
{
    const std::string mainHeader = readFile(sourcePath("src/main.hpp"));
    const std::string files = readFile(sourcePath("src/files.cpp"));
    EXPECT(!mainHeader.empty());
    EXPECT(!files.empty());

    EXPECT(contains(mainHeader, "#define MAPLAYERS 32"));
    EXPECT(contains(mainHeader, "#define LEGACY_MAPLAYERS 3"));
    EXPECT(contains(mainHeader, "#define FLOORLAYER 0"));
    EXPECT(contains(mainHeader, "#define OBSTACLELAYER 1"));
    EXPECT(contains(mainHeader, "#define CEILINGLAYER 2"));

    for (int minor = 0; minor <= 8; ++minor)
    {
        EXPECT(contains(
            files,
            "BARONY LMPV4." + std::to_string(minor)));
    }
    EXPECT(contains(files, "fileNumLayers == 0 || fileNumLayers > MAPLAYERS"));
    EXPECT(contains(files, "destmap->numLayers = MAPLAYERS;"));
    EXPECT(contains(files, "if (editorVersion >= 41)"));
    EXPECT(contains(files, "entity->z = 0.0;"));
    EXPECT(contains(files, "\"BARONY LMPV4.8\""));
    EXPECT(contains(files, "\"BARONY LMPV4.9\""));
    EXPECT(contains(files, "kPlayableZExtensionMagic"));
    EXPECT(contains(files, "appendPlayableZChunk(payload, \"FLOR\""));
    EXPECT(contains(files, "appendPlayableZChunk(payload, \"EFLR\""));
    EXPECT(contains(files, "fp->write(&entity->z, sizeof(real_t), 1);"));

    // Characterize the resource fixtures present in a full game build.
    const std::filesystem::path maps =
        std::filesystem::path(BARONY_BINARY_DIR) / "maps";
    if (std::filesystem::is_directory(maps))
    {
        std::size_t mapsSeen = 0;
        std::size_t v48 = 0;
        std::size_t legacy = 0;
        std::set<std::string> headers;
        for (const auto& entry : std::filesystem::directory_iterator(maps))
        {
            if (!entry.is_regular_file()
                || entry.path().extension() != ".lmp")
            {
                continue;
            }
            std::ifstream input(entry.path(), std::ios::binary);
            std::array<char, 14> raw{};
            input.read(raw.data(), static_cast<std::streamsize>(raw.size()));
            if (input.gcount() != static_cast<std::streamsize>(raw.size()))
            {
                continue;
            }
            ++mapsSeen;
            const std::string header(raw.data(), raw.size());
            headers.insert(header);
            v48 += header == "BARONY LMPV4.8" ? 1U : 0U;
            legacy += header != "BARONY LMPV4.8" ? 1U : 0U;
        }
        if (mapsSeen > 0)
        {
            EXPECT(v48 > 0);
            EXPECT(legacy > 0);
            std::cout << "Characterized " << mapsSeen
                << " installed LMP fixtures across " << headers.size()
                << " header variants.\n";
        }
    }
    return true;
}

AutomatiaSave::Json makeSpatialWorldDocument()
{
    using AutomatiaSave::Json;
    Json document = AutomatiaSave::makeEmptyWorldSave("stage4c-session");
    document["active_instance"] = "village.lmp#world";
    document["map_instances"].push_back(Json{
        {"map_file", "village.lmp"},
        {"instance_id", "world"},
        {"revision", 17},
        {"width", 64},
        {"height", 48},
        {"playable_floors", Json::array({0, 2})},
        {"persistent_state", Json{
            {"dynamic_world_items", Json::array({Json{
                {"stable_id", "core:rock"},
                {"playable_floor", 2},
				{"authored_map_layer", 2},
                {"position", Json::array({12.25, 15.5, -2.75})},
                {"rotation", Json::array({0.1, 0.2, 0.3})},
                {"velocity", Json::array({1.0, 2.0, -0.5})}
            }})},
            {"mechanisms", Json::array({Json{
                {"persistent_id", 91},
                {"playable_floor", 2},
				{"authored_map_layer", 2},
                {"monster_type", 1},
                {"monster_position", Json::array({40.0, 24.0, 6.0})},
                {"switch_power", 1},
                {"signal_timer_count", 14}
            }})},
            {"dynamic_boulders", Json::array({Json{
                {"source_trap_id", 22},
                {"playable_floor", 2},
				{"authored_map_layer", 2},
                {"position", Json::array({32.0, 48.0, -7.0})},
                {"rotation", Json::array({0.0, 1.5, 0.0})},
                {"velocity", Json::array({0.5, 0.0, 1.0})}
            }})},
			{"tile_states", Json::array({
				Json{
					{"playable_floor", 0},
					{"x", 7}, {"y", 9}, {"layer", 19}, {"tile", 42}
				},
				Json{
					{"playable_floor", 2},
					{"x", 7}, {"y", 9}, {"layer", 19}, {"tile", 1337}
				}
			})},
            {"player_minimaps", Json{{
                "local:alice", Json{{"floors", Json::array({Json{
                    {"playable_floor", 2}, {"width", 2}, {"height", 2},
                    {"runs", Json::array({Json::array({0, 1, 1}),
                        Json::array({2, 2, 3})})}
                }})}}
            }}}
        }}
    });
    document["players"].push_back(Json{
        {"player_id", "local:alice"},
        {"identity_kind", "local_character"},
        {"map_file", "village.lmp"},
        {"instance_id", "world"},
        {"revision", 17},
        {"playable_floor", 2},
		{"authored_map_layer", 2},
        {"position", Json::array({128.125, 96.5, -1.75})},
        {"rotation", Json::array({1.25, -0.2, 0.1})}
    });
    return document;
}

bool writeLoadEqual(
    const std::filesystem::path& path,
    const AutomatiaSave::Json& expected)
{
    EXPECT(AutomatiaSave::validate(expected).ok);
    EXPECT(AutomatiaSave::writeAtomic(path, expected).ok);
    AutomatiaSave::Json loaded;
    EXPECT(AutomatiaSave::load(path, loaded).ok);
    EXPECT(loaded == expected);
    return true;
}

bool testWorldSaveAndPlacementContracts()
{
    using AutomatiaSave::Json;
    Json schemaThree = makeSpatialWorldDocument();
    EXPECT(schemaThree["schema_version"] == 4);
    EXPECT(AutomatiaSave::validate(schemaThree).ok);
    EXPECT(schemaThree["map_instances"][0]["playable_floors"].size() == 2);
    EXPECT(schemaThree["players"][0]["playable_floor"] == 2);
	EXPECT(schemaThree["players"][0]["authored_map_layer"] == 2);
    EXPECT(schemaThree["map_instances"][0]["persistent_state"]
		["tile_states"].size() == 2);

	// Early schema-3 saves predate the independent authored-layer field. They
	// remain valid and are migrated only through explicit derived-stack metadata.
	Json schemaThreeWithoutAuthoredLayer = schemaThree;
	schemaThreeWithoutAuthoredLayer["schema_version"] = 3;
	schemaThreeWithoutAuthoredLayer["players"][0].erase("authored_map_layer");
	for (const char* collection : {
		"dynamic_world_items", "dynamic_boulders", "mechanisms"})
	{
		schemaThreeWithoutAuthoredLayer["map_instances"][0]
			["persistent_state"][collection][0].erase("authored_map_layer");
	}
	EXPECT(AutomatiaSave::validate(schemaThreeWithoutAuthoredLayer).ok);

    // Schema 1/2 remain readable as one implicit floor Z0.
	Json schemaTwo = schemaThreeWithoutAuthoredLayer;
    schemaTwo["schema_version"] = 2;
    schemaTwo["map_instances"][0].erase("playable_floors");
    schemaTwo["players"][0].erase("playable_floor");
    EXPECT(AutomatiaSave::validate(schemaTwo).ok);

    Json schemaOne = schemaTwo;
    schemaOne["schema_version"] = 1;
    schemaOne.erase("party");
    EXPECT(AutomatiaSave::validate(schemaOne).ok);

    Json missingZ0 = schemaThree;
    missingZ0["map_instances"][0]["playable_floors"] = Json::array({2});
    EXPECT(!AutomatiaSave::validate(missingZ0));

    Json duplicateFloor = schemaThree;
    duplicateFloor["map_instances"][0]["playable_floors"] =
        Json::array({0, 2, 2});
    EXPECT(!AutomatiaSave::validate(duplicateFloor));

    Json missingPlayerFloor = schemaThree;
    missingPlayerFloor["players"][0].erase("playable_floor");
    EXPECT(!AutomatiaSave::validate(missingPlayerFloor));

    Json unknownPlayerFloor = schemaThree;
    unknownPlayerFloor["players"][0]["playable_floor"] = 7;
    EXPECT(!AutomatiaSave::validate(unknownPlayerFloor));

    Json invalidPosition = schemaThree;
    invalidPosition["players"][0]["position"][2] =
        std::numeric_limits<double>::infinity();
    EXPECT(!AutomatiaSave::validate(invalidPosition));

	Json invalidPlayerLayer = schemaThree;
	invalidPlayerLayer["players"][0]["authored_map_layer"] =
		AUTHORED_MAP_LAYER_COUNT;
	EXPECT(!AutomatiaSave::validate(invalidPlayerLayer));

	Json invalidEntityLayer = schemaThree;
	invalidEntityLayer["map_instances"][0]["persistent_state"]
		["dynamic_world_items"][0]["authored_map_layer"] = -1;
	EXPECT(!AutomatiaSave::validate(invalidEntityLayer));

	Json unknownEntityFloor = schemaThree;
	unknownEntityFloor["map_instances"][0]["persistent_state"]
		["dynamic_boulders"][0]["playable_floor"] = 7;
	EXPECT(!AutomatiaSave::validate(unknownEntityFloor));

	Json duplicateTileKey = schemaThree;
	duplicateTileKey["map_instances"][0]["persistent_state"]
		["tile_states"].push_back(
			duplicateTileKey["map_instances"][0]["persistent_state"]
				["tile_states"][0]);
	EXPECT(!AutomatiaSave::validate(duplicateTileKey));

    const auto unique =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path()
        / ("barony-stage4c-save-" + std::to_string(unique));
    EXPECT(std::filesystem::create_directories(directory));
    EXPECT(writeLoadEqual(directory / "schema3.json", schemaThree));
	EXPECT(writeLoadEqual(
		directory / "schema3-pre-authored-layer.json",
		schemaThreeWithoutAuthoredLayer));
    EXPECT(writeLoadEqual(directory / "schema2.json", schemaTwo));
    EXPECT(writeLoadEqual(directory / "schema1.json", schemaOne));
    std::error_code cleanupError;
    std::filesystem::remove_all(directory, cleanupError);
    EXPECT(!cleanupError);

    const std::string game = readFile(sourcePath("src/game.cpp"));
    EXPECT(!game.empty());
    EXPECT(contains(game, "struct AutomatiaSavedPlayerPlacement"));
    EXPECT(contains(game, "PlayableFloorId playableFloor"));
	EXPECT(contains(game, "Sint16 authoredMapLayer"));
    EXPECT(contains(game, "{\"playable_floor\", placement.playableFloor}"));
	EXPECT(contains(game, "savedPlayer[\"authored_map_layer\"]"));
    EXPECT(contains(game, "applyAutomatiaPlayableFloorPlacement("));
    EXPECT(contains(game, "placement.playableFloor,"));
    EXPECT(contains(game, "placement.z,"));
    EXPECT(contains(game, "restorePersistentMinimap()"));
    return true;
}

bool testMinimapContracts()
{
    const std::string game = readFile(sourcePath("src/game.cpp"));
    EXPECT(!game.empty());
    EXPECT(contains(game, "Per-character explored minimap state."));
    EXPECT(contains(game, "PersistentMinimapFloorRegistry"));
    EXPECT(contains(game, "std::unordered_map<PlayableFloorId, PersistentMinimapState>"));
    EXPECT(contains(game, "persistentPlayerMinimapRegistry"));
    EXPECT(contains(game, "savedPlayer[\"floors\"]"));
    EXPECT(contains(game, "\"playable_floor\", playableFloor"));
    EXPECT(contains(game, "restorePersistentMinimap()"));
    EXPECT(contains(game, "persistentMinimapClearedPlayableFloor"));
    return true;
}

bool testDivergentMapAndLateJoinContracts()
{
    const std::array<std::uint8_t, 4> entity = {'E', 'N', 'T', 'U'};
    const std::array<std::uint8_t, 4> movement = {'P', 'M', 'O', 'V'};
    const std::array<std::uint8_t, 4> tile = {'M', 'A', 'P', 'T'};
    const std::array<std::uint8_t, 4> globalChat = {'M', 'S', 'G', 'S'};
    const std::array<std::uint8_t, 4> partyState = {'P', 'T', 'Y', 'S'};
    EXPECT(packetUsesActiveMapScope(entity.data(), entity.size()));
    EXPECT(packetUsesActiveMapScope(movement.data(), movement.size()));
    EXPECT(packetUsesActiveMapScope(tile.data(), tile.size()));
    EXPECT(!packetUsesActiveMapScope(globalChat.data(), globalChat.size()));
    EXPECT(!packetUsesActiveMapScope(partyState.data(), partyState.size()));

    LateJoinSnapshotTransaction transaction;
    EXPECT(transaction.begin(77, 19, 2, 6));
    EXPECT(transaction.acceptChunk(77, 19, 1, 3, 101)
        == LateJoinChunkResult::Accepted);
    EXPECT(transaction.acceptChunk(77, 19, 0, 3, 100)
        == LateJoinChunkResult::Complete);
    EXPECT(transaction.authorize());
    EXPECT(transaction.acceptChunk(77, 20, 0, 3, 100)
        != LateJoinChunkResult::Accepted);

    using namespace LateJoinProtocol;
    Begin begin;
    begin.transferId = 91;
    begin.instanceRevision = 19;
    begin.chunkCount = 1;
    begin.totalBytes = 3;
    begin.snapshotChecksum = crc32(
        reinterpret_cast<const std::uint8_t*>("xyz"), 3);
    begin.sessionKey = 123;
    const auto encoded = encodeBegin(begin);
    Begin decoded;
    EXPECT(decodeBegin(encoded.data(), encoded.size(), decoded));
    EXPECT(decoded.instanceRevision == 19);

    const std::string net = readFile(sourcePath("src/net.cpp"));
    EXPECT(!net.empty());
    EXPECT(contains(net, "record[17] = 5;"));
    EXPECT(contains(net, "writeFixed(record, positionOffset + 8, authoritativePlayer->z);"));
    EXPECT(contains(net, "positionOffset + 24"));
    EXPECT(contains(net, "authoritativePlayer->playableFloor"));
    EXPECT(contains(net, "authoritativePlayer->spatialRevision"));
    EXPECT(contains(net, "staged.z = decode(8);"));
    EXPECT(contains(net, "staged.playableFloor"));
    EXPECT(contains(net, "staged.spatialRevision"));
    EXPECT(contains(net, "applyAutomatiaPlayableFloorPlacement("));
    EXPECT(contains(net, "placement.playableFloor,"));
    EXPECT(contains(net, "placement.spatialRevision,"));
    EXPECT(contains(net, "placement.z,"));
    EXPECT(ReconnectToken::isValid(
        "0123456789abcdef0123456789abcdef"));
    return true;
}

bool testPersistenceAndSpawnSourceContracts()
{
    const std::string game = readFile(sourcePath("src/game.cpp"));
    const std::string gib = readFile(sourcePath("src/actgib.cpp"));
    const std::string magic = readFile(sourcePath("src/magic/actmagic.cpp"));
    const std::string spellCasting = readFile(sourcePath("src/magic/castSpell.cpp"));
    const std::string magicCore = readFile(sourcePath("src/magic/magic.cpp"));
    const std::string monster = readFile(sourcePath("src/actmonster.cpp"));
    const std::string item = readFile(sourcePath("src/actitem.cpp"));
    EXPECT(!game.empty());
    EXPECT(!gib.empty());
    EXPECT(!magic.empty());
    EXPECT(!spellCasting.empty());
    EXPECT(!magicCore.empty());
    EXPECT(!monster.empty());
    EXPECT(!item.empty());

    EXPECT(contains(game, "struct PersistentWorldItemState"));
    EXPECT(contains(game, "struct PersistentBoulderState"));
    EXPECT(contains(game, "struct PersistentTileState"));
    EXPECT(contains(game, "real_t monsterSavedZ = 0.0;"));
    EXPECT(contains(game, "persistent[\"dynamic_world_items\"]"));
    EXPECT(contains(game, "persistent[\"dynamic_boulders\"]"));
    EXPECT(contains(game, "persistent[\"tile_states\"]"));
    EXPECT(contains(game, "persistent[\"mechanisms\"]"));
    EXPECT(contains(game, "{\"position\", {item.x, item.y, item.z}}"));
    EXPECT(contains(game, "{\"playable_floor\", item.playableFloor}"));
    EXPECT(contains(game, "{\"position\", {boulder.x, boulder.y, boulder.z}}"));
    EXPECT(contains(game, "{\"playable_floor\", boulder.playableFloor}"));
    EXPECT(contains(game, "PersistentTileKey"));
    EXPECT(contains(game, "PlayableFloorId playableFloor"));

    EXPECT(contains(gib, "entity->z = z;"));
    EXPECT(contains(gib, "parentent->z - 4"));
    EXPECT(contains(gib, "newEntityWithSpatialContext"));
    EXPECT(contains(magic, "entity->z = parentent->z"));
    EXPECT(contains(magic, "newEntityWithSpatialContext"));
    EXPECT(contains(magic, "inheritSpatialContextFrom"));
    EXPECT(contains(magic, "dropped->inheritSpatialContextFrom(parent);"));
    EXPECT(contains(spellCasting, "dropped->inheritSpatialContextFrom(target);"));
    EXPECT(contains(spellCasting, "dropped->inheritSpatialContextFrom(caster);"));
    EXPECT(contains(magicCore, "dropped->inheritSpatialContextFrom(target);"));
    EXPECT(contains(monster, "entity->z = 6;"));
    EXPECT(contains(monster, "entity->inheritSpatialContextFrom(my);"));
    EXPECT(contains(monster, "dropped->inheritSpatialContextFrom(this);"));
    EXPECT(contains(item, "my->z += ITEM_VELZ;"));
    EXPECT(contains(item, "newEntityWithSpatialContext"));
    EXPECT(contains(item, "dropped->inheritSpatialContextFrom(monsterInteracting);"));

    const std::string player = readFile(sourcePath("src/actplayer.cpp"));
    EXPECT(contains(player, "bodypart->z = my->z;"));
    EXPECT(contains(player, "newEntityWithSpatialContext"));
    EXPECT(contains(player, "inheritSpatialContextFrom"));
    return true;
}

bool testPlayableZDataFoundationContract()
{
    const std::string playableZ = readFile(sourcePath("src/playable_z.hpp"));
    const std::string mainHeader = readFile(sourcePath("src/main.hpp"));
    const std::string entityHeader = readFile(sourcePath("src/entity.hpp"));
    const std::string entityShared = readFile(sourcePath("src/entity_shared.cpp"));
    const std::string files = readFile(sourcePath("src/files.cpp"));
    const std::string game = readFile(sourcePath("src/game.cpp"));
    const std::string worldState = readFile(sourcePath("src/world_state.hpp"));
    const std::string worldSave = readFile(sourcePath("src/automatia_world_save.cpp"));
    const std::string collision = readFile(sourcePath("src/collision.cpp"));
    const std::string net = readFile(sourcePath("src/net.cpp"));
    const std::string entity = readFile(sourcePath("src/entity.cpp"));
    const std::string maps = readFile(sourcePath("src/maps.cpp"));
    const std::string playableZMap = readFile(sourcePath("src/playable_z_map.cpp"));

    EXPECT(!playableZ.empty());
    EXPECT(contains(playableZ, "using PlayableFloorId = std::int16_t;"));
    EXPECT(contains(playableZ, "DEFAULT_PLAYABLE_FLOOR = 0"));
    EXPECT(contains(playableZ, "MAX_PLAYABLE_FLOORS_PER_MAP = 32"));
    EXPECT(contains(playableZ, "struct SpatialSpawnContext"));
    EXPECT(contains(playableZ, "struct PlayableFloorData"));
    EXPECT(contains(playableZ, "struct PlayableFloorTable"));

    EXPECT(contains(mainHeader, "PlayableFloorTable playableFloors;"));
    EXPECT(contains(entityHeader, "PlayableFloorId playableFloor"));
    EXPECT(contains(entityHeader, "std::uint64_t spatialRevision"));
    EXPECT(contains(entityHeader, "SpatialSpawnContext spatialSpawnContext() const"));
    EXPECT(contains(entityShared, "newEntityWithSpatialContext"));
    EXPECT(contains(worldState, "std::vector<PlayableFloorId> playableFloors"));
    EXPECT(contains(worldSave, "{\"playable_floors\", std::move(playableFloors)}"));

    EXPECT(contains(files, "BARONY LMPV4.9"));
    EXPECT(contains(files, "loadPlayableZExtension"));
    EXPECT(contains(files, "savePlayableZExtension"));
    EXPECT(AutomatiaSave::CURRENT_SCHEMA_VERSION == 4);

    // Z2A begins real floor isolation while preserving local continuous z.
    const std::string distance = section(
        collision, "real_t entityDist(Entity* my, Entity* your)",
        "Entity* entityClicked");
    EXPECT(!distance.empty());
    EXPECT(contains(distance, "playableFloor"));
    EXPECT(contains(entityHeader, "bool setPlayableFloor(PlayableFloorId newPlayableFloor);"));
    EXPECT(contains(readFile(sourcePath("src/game.hpp")), "additionalFloorGrids"));
    EXPECT(contains(readFile(sourcePath("src/game.hpp")), "getTileList(int x, int y, PlayableFloorId playableFloor)"));

    // Z2B adds the explicit geometry access layer. Nonzero floors must never
    // silently fall back to map.tiles / floor Z0.
    EXPECT(contains(mainHeader, "tilesForPlayableFloor"));
    EXPECT(contains(mainHeader, "ensurePlayableFloorGeometry"));
    EXPECT(contains(mainHeader, "Sint32 tileAt"));
    EXPECT(contains(mainHeader, "bool setTileAt"));
    EXPECT(contains(mainHeader, "setTileAttribute"));
    EXPECT(!contains(collision, "map.tiles["));

    const std::string draw = readFile(sourcePath("src/draw.cpp"));
    const std::string opengl = readFile(sourcePath("src/opengl.cpp"));
    const std::string player = readFile(sourcePath("src/actplayer.cpp"));
    EXPECT(contains(draw, "getCameraPlayableFloor"));
    EXPECT(contains(draw, "tilesForPlayableFloorRendering(renderFloor)"));
    EXPECT(contains(draw, "entityVisibleOnCameraFloor"));
    EXPECT(contains(opengl, "chunksByPlayableFloor"));
    EXPECT(contains(opengl, "tilesForPlayableFloorRendering(playableFloor)"));
    EXPECT(contains(opengl, "shouldGenerateFallbackCeiling(rebuildClouds)"));
    EXPECT(contains(opengl, "chunk.build("));
    EXPECT(contains(opengl, "renderFloor"));
    EXPECT(contains(player, "movementMap.tileAttributeMask("));
    EXPECT(contains(player, "movementTileAttributes & map_t::TILE_ATTRIBUTE_SLIPPERY"));
    EXPECT(contains(game, "originalFloorTiles"));
    EXPECT(contains(game, "PWTZ"));
    EXPECT(contains(net, "{'PWTZ'"));
    EXPECT(contains(entity, "mapTileDiggable(hit.mapx, hit.mapy, playableFloor)"));
    EXPECT(contains(entity, "\"WALZ\""));
    EXPECT(contains(net, "{'WALZ'"));
    EXPECT(contains(maps,
        "map->ensurePlayableFloorGeometryForEntity(entity->playableFloor)"));
    EXPECT(contains(maps,
        "if ( !map->ensurePlayableFloorGeometryForEntity(entity->playableFloor) )"));
    EXPECT(contains(maps,
        "Rejected entity on playable floor %d at layer %d"));
    EXPECT(contains(maps,
        "messagePlayer(0, MESSAGE_STATUS, \"Map error: an object on floor %d was skipped"));
    const std::string mapEntityFloorGeometry = section(
        playableZMap,
        "bool map_t::ensurePlayableFloorGeometryForEntity(",
        "bool map_t::findLowerPlayableFloorLanding(");
    EXPECT(!mapEntityFloorGeometry.empty());
    EXPECT(contains(mapEntityFloorGeometry,
        "existingFloor && !existingFloor->derivedFromMapLayers"));
    EXPECT(contains(mapEntityFloorGeometry,
        "existingFloor->tiles.size() == tileCount"));
    EXPECT(contains(mapEntityFloorGeometry,
        "return ensurePlayableFloorGeometry(playableFloor, false)"));
    EXPECT(contains(maps, "newEntityWithSpatialContext"));
    EXPECT(contains(maps, "postProcessEntity->playableFloor"));
    EXPECT(contains(game, "transitionAutomatiaPlayerThroughPlayableFloorEndpoint"));
    EXPECT(contains(files, "Z3 loaded map"));
    EXPECT(contains(files, "authored ZTRN endpoints may transition players between them"));
    return true;
}

bool testZ2CRuntimeIsolationContracts()
{
    const std::string playableZ = readFile(sourcePath("src/playable_z.hpp"));
    const std::string lightHeader = readFile(sourcePath("src/light.hpp"));
    const std::string light = readFile(sourcePath("src/light.cpp"));
    const std::string objects = readFile(sourcePath("src/objects.cpp"));
    const std::string game = readFile(sourcePath("src/game.cpp"));
    const std::string gameHeader = readFile(sourcePath("src/game.hpp"));
    const std::string entityShared = readFile(sourcePath("src/entity_shared.cpp"));
    const std::string worldState = readFile(sourcePath("src/world_state.cpp"));
    const std::string net = readFile(sourcePath("src/net.cpp"));
    const std::string netHeader = readFile(sourcePath("src/net.hpp"));
    const std::string packetScope = readFile(sourcePath("src/world_packet_scope.hpp"));
    const std::string itemUsage = readFile(sourcePath("src/item_usage_funcs.cpp"));
    const std::string gib = readFile(sourcePath("src/actgib.cpp"));
    const std::string actGeneral = readFile(sourcePath("src/actgeneral.cpp"));
    const std::string spriteFx = readFile(sourcePath("src/actsprite.cpp"));
    const std::string actMagic = readFile(sourcePath("src/magic/actmagic.cpp"));
    const std::string magic = readFile(sourcePath("src/magic/magic.cpp"));
    const std::string handMagic = readFile(sourcePath("src/magic/act_HandMagic.cpp"));
    const std::string castSpell = readFile(sourcePath("src/magic/castSpell.cpp"));
    const std::string soundGame = readFile(sourcePath("src/engine/audio/sound_game.cpp"));
    const std::string opengl = readFile(sourcePath("src/opengl.cpp"));
    const std::string draw = readFile(sourcePath("src/draw.cpp"));
    const std::string playableZMap = readFile(sourcePath("src/playable_z_map.cpp"));
    const std::string sourceCMake = readFile(sourcePath("src/CMakeLists.txt"));

    EXPECT(!playableZMap.empty());
    EXPECT(contains(playableZMap, "map_t::tilesForPlayableFloor"));
    EXPECT(contains(playableZMap, "map_t::ensurePlayableFloorGeometry"));
    EXPECT(contains(playableZMap, "map_t::tileAt"));
    const std::string playableZMapSourceEntry =
        "\"${CMAKE_CURRENT_SOURCE_DIR}/playable_z_map.cpp\"";
    const std::size_t playableZMapGameEntry = sourceCMake.find(playableZMapSourceEntry);
    EXPECT(playableZMapGameEntry != std::string::npos);
    EXPECT(sourceCMake.find(playableZMapSourceEntry, playableZMapGameEntry + 1)
        != std::string::npos);

    EXPECT(contains(playableZ, "activeRuntimeSpatialContext"));
    EXPECT(contains(playableZ, "ScopedPlayableFloorRuntimeContext"));
    EXPECT(contains(playableZ, "playableFloorsShareRuntimeScope"));
    EXPECT(contains(entityShared, "activeRuntimeSpatialContext()"));
    EXPECT(contains(game, "ScopedPlayableFloorRuntimeContext playableFloorRuntimeScope"));

    EXPECT(contains(lightHeader, "struct PlayableFloorLightmapBuffers"));
    EXPECT(contains(lightHeader, "PlayableFloorId playableFloor;"));
    EXPECT(contains(lightHeader, "lightmapForPlayableFloor"));
    EXPECT(contains(light, "lightSphereShadowOnPlayableFloor"));
    EXPECT(contains(light, "makeLightTileQuery("));
    EXPECT(contains(light, "map.tilesForPlayableFloor(playableFloor)"));
    EXPECT(contains(light, "const LightTileQuery& query"));
    EXPECT(contains(objects, "newLightOnPlayableFloor"));
    EXPECT(contains(worldState, "AdditionalPlayableFloorLightmaps"));
    EXPECT(contains(worldState, "swapAdditionalPlayableFloorLightmaps"));
    EXPECT(contains(opengl, "lightmapSmoothedForPlayableFloor"));
    EXPECT(contains(draw, "lightmapForPlayableFloor"));

    EXPECT(contains(readFile(sourcePath("src/game.hpp")), "#define ENTITY_PACKET_LENGTH 58"));
    EXPECT(contains(net, "kEntityPlayableFloorOffset = 48"));
    EXPECT(contains(net, "kEntitySpatialRevisionLowOffset = 50"));
    EXPECT(contains(net, "serverPlayerCanReceivePlayableFloorUpdates"));
    EXPECT(contains(net, "serverPlayerCanReceiveEntityUpdates"));
    EXPECT(contains(net, "receivedEntitySpatialContext"));
    EXPECT(contains(net, "serverSpawnMiscParticlesAtLocationWithSpatialContext"));
    EXPECT(contains(net, "receivedSpatialContextAt"));
    EXPECT(contains(net, "receivedSpatialContextAt(10)"));
    EXPECT(contains(net, "receivedSpatialContextAt(12)"));
    EXPECT(contains(net, "receivedSpatialContextAt(13)"));
    EXPECT(contains(net, "receivedSpatialContextAt(14)"));
    EXPECT(contains(netHeader, "serverPlayerCanReceivePlayableFloorUpdates"));
    EXPECT(contains(packetScope, "{'A', 'L', 'I', 'Z'}"));
    EXPECT(contains(itemUsage, "\"ALIZ\""));
    EXPECT(contains(itemUsage, "addLightOnPlayableFloor"));

    EXPECT(contains(net, "map.setTileAttribute(x, y, layer, flagSet, true, playableFloor)"));
    EXPECT(contains(gib, "map.tileAt(ox, oy, FLOORLAYER, playableFloor)"));
    EXPECT(contains(gib, "serverPlayerCanReceiveEntityUpdates(c, gib)"));
    EXPECT(contains(gib, "serverPlayerCanReceiveEntityUpdates(c, my)"));
    EXPECT(contains(gib, "serverPlayerCanReceiveEntityUpdates(c, parentent)"));
    EXPECT(contains(gib, "net_packet->len = 34"));
    EXPECT(contains(net, "receivedSpatialContextAt(24)"));
    EXPECT(contains(net, "ScopedPlayableFloorRuntimeContext spatialScope(parent->spatialSpawnContext())"));
    EXPECT(!contains(gib, "map.tiles["));
    EXPECT(contains(actGeneral, "serverPlayerCanReceiveEntityUpdates(c, my)"));
    EXPECT(contains(actGeneral, "serverPlayerCanReceiveEntityUpdates(i, entity)"));
    EXPECT(contains(actGeneral, "serverPlayerCanReceiveEntityUpdates(i, ent)"));
    EXPECT(contains(actGeneral, "\"BELI\""));
    EXPECT(contains(net, "ScopedPlayableFloorRuntimeContext spatialScope(entity->spatialSpawnContext())"));

    EXPECT(contains(spriteFx, "spatialContext.playableFloor"));
    EXPECT(contains(spriteFx, "net_packet->len = 20"));
    EXPECT(contains(spriteFx, "net_packet->len = 22"));
    EXPECT(contains(actMagic, "serverPlayerCanReceivePlayableFloorUpdates"));
    EXPECT(contains(actMagic, "map.setTileAt(hit.mapx, hit.mapy, OBSTACLELAYER, 0, playableFloor)"));
    EXPECT(contains(actMagic, "TileEntityList.getEntitiesWithinRadius(x / 16, y / 16, 1 + (radius / 16), my->playableFloor, nearbyTileLists)"));
    EXPECT(!contains(actMagic, "map.tiles["));
    EXPECT(!contains(magic, "map.tiles["));
    EXPECT(!contains(handMagic, "map.tiles["));
    EXPECT(!contains(castSpell, "map.tiles["));
    EXPECT(contains(castSpell, "caster->playableFloor"));
    EXPECT(contains(soundGame, "serverPlayerCanReceivePlayableFloorUpdates("));
    EXPECT(contains(soundGame, "c, activeRuntimePlayableFloor())"));
    return true;
}

bool testStagedMapAmbienceOwnershipContracts()
{
	const std::string soundHeader =
		readFile(sourcePath("src/engine/audio/sound.hpp"));
	const std::string soundBackend =
		readFile(sourcePath("src/engine/audio/sound.cpp"));
	const std::string soundGame =
		readFile(sourcePath("src/engine/audio/sound_game.cpp"));
	const std::string drawHeader = readFile(sourcePath("src/draw.hpp"));
	const std::string drawSource = readFile(sourcePath("src/draw.cpp"));
	const std::string openGLSource = readFile(sourcePath("src/opengl.cpp"));
	const std::string activationSource = readFile(
		sourcePath("src/automatia_world_activation.cpp"));
	const std::string worldState = readFile(sourcePath("src/world_state.cpp"));
	EXPECT(!soundHeader.empty());
	EXPECT(!soundBackend.empty());
	EXPECT(!soundGame.empty());
	EXPECT(!drawHeader.empty());
	EXPECT(!drawSource.empty());
	EXPECT(!openGLSource.empty());
	EXPECT(!activationSource.empty());
	EXPECT(!worldState.empty());

	// Candidate activation may reserve the visibility-return registry, which
	// invalidates unordered-map iterators. Check the explicit retained-entry
	// discriminator and readiness gates before the irreversible active-key commit.
	EXPECT(contains(drawHeader,
		"bool readyFor(const map_t& sourceMap"));
	const std::string chunkCacheReceipt = section(openGLSource,
		"bool PreparedChunkCache::readyFor(",
		"bool prepareChunkCache(");
	EXPECT(!chunkCacheReceipt.empty());
	EXPECT(contains(chunkCacheReceipt, "sourceTiles == nullptr"));
	EXPECT(contains(chunkCacheReceipt,
		"sourceMap.tilesForPlayableFloorRendering(playableFloor)"));
	EXPECT(contains(chunkCacheReceipt, "mapInstanceKey != expectedMapInstanceKey"));
	EXPECT(contains(chunkCacheReceipt,
		"expectedChunkCount != chunksWide * chunksHigh"));
	EXPECT(contains(chunkCacheReceipt,
		"floorCache->second.chunks.size() != expectedChunkCount"));
	EXPECT(contains(chunkCacheReceipt,
		"IllusionMagic::visualRevision() != illusionVisualRevision"));
	const std::string tileIndexReceipt = section(activationSource,
		"bool PreparedWorldActivationPlan::tileIndexReadyFor(",
		"bool PreparedWorldActivationPlan::preparePathMaps(");
	EXPECT(!tileIndexReceipt.empty());
	EXPECT(contains(tileIndexReceipt,
		"candidate.entities != impl->preparedEntities"));
	EXPECT(contains(activationSource,
		"entity->myTileListNode == receipt.tileNode"));
	EXPECT(contains(tileIndexReceipt,
		"visitedEntityCount == candidate.entities->size"));
	EXPECT(contains(tileIndexReceipt, "runtimeUid <= -3"));
	EXPECT(contains(tileIndexReceipt,
		"!isSupportedUnindexedSharedSentinel(*entity)"));
	EXPECT(contains(tileIndexReceipt,
		"isSupportedPlayerHudBehavior(*entity)"));
	EXPECT(contains(tileIndexReceipt,
		"hasFiniteCoordinatesOutsideTileIndex(*entity)"));
	EXPECT(contains(activationSource,
		"entity.behavior == &actLeftHandMagic"));
	EXPECT(contains(tileIndexReceipt, "node->prev != previousEntityNode"));
	EXPECT(contains(tileIndexReceipt, "entity != receipt.entity"));
	EXPECT(contains(tileIndexReceipt,
		"entity->playableFloor != receipt.playableFloor"));
	EXPECT(contains(tileIndexReceipt, "receipt.tileNode->list != expectedBucket"));
	EXPECT(contains(tileIndexReceipt,
		"receiptIndex == impl->indexedEntities.size()"));
	EXPECT(contains(activationSource,
		"if (!tileIndexReadyFor(publishedMap) || !destination.isEmpty())"));
	EXPECT(contains(openGLSource, "staged.sourceTiles = sourceTiles;"));
	EXPECT(contains(openGLSource, "staged.mapInstanceKey = mapInstanceKey;"));
	const std::string activateWorld = section(worldState,
		"bool WorldState::activate(",
		"\nconst MapInstance* WorldState::activeInstance()");
	EXPECT(!activateWorld.empty());
	EXPECT(contains(activateWorld,
		"const bool retainedCandidateVisibility"));
	EXPECT(contains(activateWorld,
		"if (retainedCandidateVisibility && stagedVisibilityEntry->second)"));
	EXPECT(contains(activateWorld, "stagedVisibilityEntry = inserted.first;"));
	EXPECT(contains(activateWorld,
		"if (!activationPlan.tileIndexReadyFor(*destinationStorage))"));
	EXPECT(contains(activateWorld,
		"if (!activationPlan.tileIndexReadyFor(map))"));
	EXPECT(contains(activateWorld,
		"preparedCandidateChunkCache.readyFor(map,"));
	EXPECT(contains(activateWorld,
		"!visibilityReturnEntry->second->ready()"));
	const std::size_t preparedTileGate = activateWorld.find(
		"if (!activationPlan.tileIndexReadyFor(*destinationStorage))");
	const std::size_t stagedTileGate = activateWorld.find(
		"if (!activationPlan.tileIndexReadyFor(map))");
	const std::size_t chunkCacheGate = activateWorld.find(
		"preparedCandidateChunkCache.readyFor(map,");
	const std::size_t activeKeyCommit = activateWorld.find(
		"publication.commit(activeKey);\n");
	EXPECT(preparedTileGate != std::string::npos
		&& stagedTileGate != std::string::npos
		&& chunkCacheGate != std::string::npos
		&& activeKeyCommit != std::string::npos
		&& preparedTileGate < activeKeyCommit
		&& stagedTileGate < activeKeyCommit
		&& chunkCacheGate < activeKeyCommit);
	const std::size_t candidatePlayerPreflight = activateWorld.find(
		"bool candidatePlayerSlotsPublished = true;");
	const std::size_t candidatePlayerPayloadReturn = activateWorld.find(
		"returnPayloadToStagingForTransaction(");
	const std::string candidatePlayerPreflightSource = section(activateWorld,
		"bool candidatePlayerSlotsPublished = true;",
		"/*\n     * Never change only the identity.");
	EXPECT(!candidatePlayerPreflightSource.empty());
	EXPECT(contains(candidatePlayerPreflightSource,
		"binding.candidatePlayer->entity"));
	EXPECT(contains(candidatePlayerPreflightSource,
		"node->element == currentCandidateEntity"));
	EXPECT(contains(candidatePlayerPreflightSource,
		"map.entities_map.find(entityUid)"));
	EXPECT(contains(candidatePlayerPreflightSource,
		"currentCandidateEntity->getStats()"));
	EXPECT(candidatePlayerPreflight != std::string::npos
		&& candidatePlayerPayloadReturn != std::string::npos
		&& candidatePlayerPreflight < candidatePlayerPayloadReturn
		&& candidatePlayerPreflight < activeKeyCommit);

	const std::size_t ambienceOutcomeGate = activateWorld.find(
		"if (!preparedAmbience.readyForCommit())");
	const std::size_t oldEntityIndexClear = activateWorld.find(
		"clearEntityTileIndex(preparedCurrentReferences.entities)");
	EXPECT(ambienceOutcomeGate != std::string::npos
		&& oldEntityIndexClear != std::string::npos
		&& ambienceOutcomeGate < oldEntityIndexClear
		&& ambienceOutcomeGate < activeKeyCommit);
	EXPECT(contains(activateWorld,
		"prepared ambience has no complete commit outcome"));

	const std::size_t runtimeReferencesPrepared = activateWorld.find(
		"PreparedRuntimeReferences preparedCurrentReferences;");
	const std::size_t currentRuntimeReferencesReady = activateWorld.find(
		"preparedCurrentReferences.readyFor(*current, map)");
	const std::size_t destinationRuntimeReferencesReady = activateWorld.find(
		"preparedDestinationReferences.readyFor(");
	EXPECT(runtimeReferencesPrepared != std::string::npos
		&& currentRuntimeReferencesReady != std::string::npos
		&& destinationRuntimeReferencesReady != std::string::npos
		&& runtimeReferencesPrepared < currentRuntimeReferencesReady
		&& currentRuntimeReferencesReady < oldEntityIndexClear
		&& destinationRuntimeReferencesReady < oldEntityIndexClear
		&& currentRuntimeReferencesReady < activeKeyCommit
		&& destinationRuntimeReferencesReady < activeKeyCommit);
	EXPECT(contains(activateWorld,
		"runtime references could not be prepared"));

	const std::string stagedRegistration = section(worldState,
		"bool WorldState::registerStagedCandidateInstance(",
		"bool WorldState::unregisterStagedCandidateInstance(");
	EXPECT(!stagedRegistration.empty());
	const std::size_t stagedReferencesReady = stagedRegistration.find(
		"!preparedReferences.readyFor(preparedInstance, stagedMap)");
	const std::size_t stagedReferencesPublished = stagedRegistration.find(
		"publishRuntimeReferences(preparedInstance, preparedReferences);");
	EXPECT(stagedReferencesReady != std::string::npos
		&& stagedReferencesPublished != std::string::npos
		&& stagedReferencesReady < stagedReferencesPublished);

	const std::string runtimeReferenceReceipt = section(worldState,
		"struct PreparedRuntimeReferences",
		"bool mapListContainsEntityPointer(");
	EXPECT(!runtimeReferenceReceipt.empty());
	EXPECT(contains(runtimeReferenceReceipt,
		"bool readyFor("));
	EXPECT(contains(runtimeReferenceReceipt,
		"instance.loadedMap != &loadedMap"));
	EXPECT(contains(runtimeReferenceReceipt,
		"instance.identity.mapFile != identity.mapFile"));
	EXPECT(contains(runtimeReferenceReceipt,
		"instance.identity.revision != identity.revision"));
	EXPECT(contains(runtimeReferenceReceipt,
		"instanceKey != verticalNavigation.instanceKey()"));
	EXPECT(contains(runtimeReferenceReceipt,
		"verticalNavigation.revision() == 0"));
	EXPECT(contains(runtimeReferenceReceipt,
		"tiles != loadedMap.tiles"));
	EXPECT(contains(runtimeReferenceReceipt,
		"width != loadedMap.width"));
	EXPECT(contains(runtimeReferenceReceipt,
		"playableFloors[index] != expectedFloor"));
	EXPECT(contains(runtimeReferenceReceipt,
		"!verticalNavigation.hasFloor(expectedFloor)"));

	const std::string ambienceSync = section(soundGame,
		"void syncMapAmbience(", "void updateMapAmbience()");
	EXPECT(!ambienceSync.empty());
	const std::size_t ambienceSyncGate = ambienceSync.find(
		"if (!prepared.readyForCommit())");
	const std::size_t ambienceSyncCommit = ambienceSync.find(
		"commitPreparedMapAmbience(prepared)");
	EXPECT(ambienceSyncGate != std::string::npos
		&& ambienceSyncCommit != std::string::npos
		&& ambienceSyncGate < ambienceSyncCommit);

	const std::size_t ordinaryChunkPreparationGate = activateWorld.find(
		"if (!headless && !activatingStagedCandidate)");
	const std::size_t ordinaryChunkPreparation = activateWorld.find(
		"prepareChunkCache(*destinationStorage,", ordinaryChunkPreparationGate);
	const std::size_t ordinaryChunkReadiness = activateWorld.find(
		"preparedCandidateChunkCache.readyFor(*destinationStorage,",
		ordinaryChunkPreparationGate);
	const std::size_t ordinaryChunkOwnershipTransfer = activateWorld.rfind(
		"commitPreparedChunkCache(preparedCandidateChunkCache);");
	EXPECT(ordinaryChunkPreparationGate != std::string::npos
		&& ordinaryChunkPreparation != std::string::npos
		&& ordinaryChunkReadiness != std::string::npos
		&& ordinaryChunkOwnershipTransfer != std::string::npos
		&& ordinaryChunkPreparation < activeKeyCommit
		&& ordinaryChunkReadiness < activeKeyCommit
		&& activeKeyCommit < ordinaryChunkOwnershipTransfer);
	EXPECT(!contains(activateWorld, "clearChunks();"));
	EXPECT(!contains(activateWorld, "createChunks();"));

	const std::size_t ordinaryVisibilityPreparation = activateWorld.find(
		"preparedOrdinaryVisibilityState.prepare(");
	const std::size_t ordinaryVisibilityPublish = activateWorld.find(
		"preparedOrdinaryVisibilityState.publish(*destinationStorage)");
	const std::size_t ordinaryVisibilityRetirement = activateWorld.find(
		"preparedOrdinaryVisibilityState.retireDisplaced()");
	EXPECT(ordinaryVisibilityPreparation != std::string::npos
		&& ordinaryVisibilityPublish != std::string::npos
		&& ordinaryVisibilityRetirement != std::string::npos
		&& ordinaryVisibilityPreparation < activeKeyCommit
		&& ordinaryVisibilityPublish < activeKeyCommit
		&& activeKeyCommit < ordinaryVisibilityRetirement);
	const std::string ordinaryVisibilityDetachCall =
		"preparedOrdinaryVisibilityState.detach();";
	const std::size_t ordinaryVisibilityRollbackOne = activateWorld.find(
		ordinaryVisibilityDetachCall, ordinaryVisibilityPublish);
	const std::size_t ordinaryVisibilityRollbackTwo =
		ordinaryVisibilityRollbackOne == std::string::npos
			? std::string::npos
			: activateWorld.find(ordinaryVisibilityDetachCall,
				ordinaryVisibilityRollbackOne + 1);
	const std::size_t ordinaryVisibilityRollbackThree =
		ordinaryVisibilityRollbackTwo == std::string::npos
			? std::string::npos
			: activateWorld.find(ordinaryVisibilityDetachCall,
				ordinaryVisibilityRollbackTwo + 1);
	const std::size_t ordinaryVisibilityRollbackFour =
		ordinaryVisibilityRollbackThree == std::string::npos
			? std::string::npos
			: activateWorld.find(ordinaryVisibilityDetachCall,
				ordinaryVisibilityRollbackThree + 1);
	EXPECT(ordinaryVisibilityRollbackOne != std::string::npos
		&& ordinaryVisibilityRollbackTwo != std::string::npos
		&& ordinaryVisibilityRollbackThree != std::string::npos
		&& ordinaryVisibilityRollbackFour != std::string::npos
		&& ordinaryVisibilityRollbackFour < activeKeyCommit);
	EXPECT(!contains(activateWorld, "resetMapVisibilityState(map)"));
	const std::string visibilityRetirement = section(drawSource,
		"void PreparedMapVisibilityState::retireDisplaced()",
		"bool PreparedMapVisibilityState::ready()");
	EXPECT(!visibilityRetirement.empty());
	EXPECT(contains(visibilityRetirement, "std::free(view.displacedVismap)"));
	EXPECT(contains(visibilityRetirement, "view.bufferPublished = false"));
	EXPECT(contains(visibilityRetirement, "view.cachePublished = false"));

	const std::size_t ordinaryLightmapPreparation = activateWorld.find(
		"ensureActiveLightmapDimensions(map)", ordinaryVisibilityPublish);
	const std::size_t ordinaryAmbientPreparation = activateWorld.find(
		"initializeMapAmbientLightmap(map)", ordinaryLightmapPreparation);
	const std::size_t ordinaryLightmapRollback = activateWorld.find(
		"swapLoadedMapState(map, *destinationStorage);",
		ordinaryAmbientPreparation);
	EXPECT(ordinaryLightmapPreparation != std::string::npos
		&& ordinaryAmbientPreparation != std::string::npos
		&& ordinaryLightmapRollback != std::string::npos
		&& ordinaryLightmapPreparation < ordinaryAmbientPreparation
		&& ordinaryAmbientPreparation < ordinaryLightmapRollback
		&& ordinaryLightmapRollback < activeKeyCommit);
	EXPECT(activateWorld.find("ensureActiveLightmapDimensions(map)",
		activeKeyCommit) == std::string::npos);
	EXPECT(activateWorld.find("initializeMapAmbientLightmap(map)",
		activeKeyCommit) == std::string::npos);
	const std::size_t destinationPathMapPreparation = activateWorld.find(
		"activationPlan.preparePathMaps(");
	const std::size_t destinationGateGraphPreparation = activateWorld.find(
		"activationPlan.prepareGateGraphs(", destinationPathMapPreparation);
	const std::size_t destinationPathRuntimePreparation = activateWorld.find(
		"preparedDestinationPathRuntime.prepare(", destinationGateGraphPreparation);
	const std::size_t destinationPathRuntimeReady = activateWorld.find(
		"if (!preparedDestinationPathRuntime.ready(",
		destinationPathRuntimePreparation);
	const std::size_t destinationPathPayloadMatch = activateWorld.find(
		"preparedDestinationPathRuntime.matchesCandidatePayload(",
		destinationPathRuntimeReady);
	const std::size_t ordinaryPathRuntimePublication = activateWorld.find(
		"preparedDestinationPathRuntime.publish(map, pathPublicationError)");
	const std::size_t displacedPathRuntimeReplacement = activateWorld.find(
		"replaceDisplacedRuntime(");
	const std::size_t pathMapOwnershipPreflight = activateWorld.find(
		"canCommitPublishedOwnership()");
	const std::size_t pathMapOwnershipTransfer = activateWorld.find(
		"commitPublishedOwnership(");
	const std::size_t pathOwnershipFinalization = activateWorld.find(
		"preparedDestinationPathRuntime.commitPublishedOwnership(");
	const std::size_t replacedPathMapRetirement = activateWorld.find(
		"retireUnaliasedPathMaps(", activeKeyCommit);
	EXPECT(destinationPathMapPreparation != std::string::npos
		&& destinationGateGraphPreparation != std::string::npos
		&& destinationPathRuntimePreparation != std::string::npos
		&& destinationPathRuntimeReady != std::string::npos
		&& destinationPathPayloadMatch != std::string::npos
		&& ordinaryPathRuntimePublication != std::string::npos
		&& displacedPathRuntimeReplacement != std::string::npos
		&& pathMapOwnershipPreflight != std::string::npos
		&& pathMapOwnershipTransfer != std::string::npos
		&& pathOwnershipFinalization != std::string::npos
		&& replacedPathMapRetirement != std::string::npos
		&& destinationPathMapPreparation < activeKeyCommit
		&& destinationGateGraphPreparation < activeKeyCommit
		&& destinationPathRuntimePreparation < activeKeyCommit
		&& destinationPathRuntimePreparation < destinationPathRuntimeReady
		&& destinationPathRuntimeReady < destinationPathPayloadMatch
		&& destinationPathPayloadMatch < activeKeyCommit
		&& ordinaryPathRuntimePublication < activeKeyCommit
		&& displacedPathRuntimeReplacement < activeKeyCommit
		&& pathMapOwnershipPreflight < activeKeyCommit
		&& activeKeyCommit < pathOwnershipFinalization
		&& activeKeyCommit < pathMapOwnershipTransfer
		&& pathMapOwnershipTransfer < replacedPathMapRetirement
		&& pathOwnershipFinalization < replacedPathMapRetirement);
	EXPECT(!contains(activateWorld, "generatePathMaps();"));
	const std::size_t shopMaskPreparationFailure = activateWorld.find(
		"if (!preparedShopArea)");
	EXPECT(shopMaskPreparationFailure != std::string::npos
		&& shopMaskPreparationFailure < activeKeyCommit
		&& !contains(activateWorld, "shopAreaAllocationFailed"));

	const std::string publicationPredicate = section(activationSource,
		"bool PreparedWorldActivationPlan::completeForWorldPublication()",
		"void PreparedWorldActivationPlan::publishTileIndex(");
	EXPECT(!publicationPredicate.empty());
	EXPECT(contains(publicationPredicate, "worldPublicationReceiptComplete"));
	EXPECT(contains(publicationPredicate, "tileIndexReadyFor"));
	EXPECT(!contains(publicationPredicate, "return false;"));
	const std::size_t publicationReceiptRecord = activateWorld.find(
		"activationPlan.recordWorldPublicationReadiness(map, readinessReceipt);");
	const std::size_t publicationReceiptGate = activateWorld.find(
		"if (!activationPlan.completeForWorldPublication())");
	EXPECT(publicationReceiptRecord != std::string::npos
		&& publicationReceiptGate != std::string::npos
		&& activeKeyCommit != std::string::npos
		&& publicationReceiptRecord < publicationReceiptGate
		&& publicationReceiptGate < activeKeyCommit);
	EXPECT(contains(activateWorld, "readinessReceipt.mapStorageAndRegistry"));
	EXPECT(contains(activateWorld,
		"stagedPublication->stagedStorage == destinationStorage"));
	EXPECT(contains(activateWorld, "destination->loadedMap == destinationStorage"));
	EXPECT(contains(activateWorld, "candidateShopAreaReadyForCommit"));
	EXPECT(contains(activateWorld, "readinessReceipt.runtimeReferences"));
	EXPECT(contains(activateWorld, "readinessReceipt.playerStatOwnership"));
	EXPECT(contains(activateWorld, "readinessReceipt.playerOccupancy"));
	EXPECT(contains(activateWorld, "readinessReceipt.pathRuntime"));
	EXPECT(contains(activateWorld, "readinessReceipt.runtimeLights"));
	EXPECT(contains(activateWorld, "readinessReceipt.rendererResources"));
	EXPECT(contains(activateWorld, "readinessReceipt.rngStreams"));
	EXPECT(contains(activateWorld, "readinessReceipt.ambienceToken"));
	EXPECT(contains(activateWorld, "readinessReceipt.noFailAuthoritativeCommitTail"));

	// This is a production-source contract test, not a claim that a physical
	// audio device was opened. Readback must not consume OpenAL's global error
	// queue, and logical gain may advance only after the backend value matches.
	const std::string checkedGain = section(soundBackend,
		"bool OPENAL_Channel_SetVolumeVerified(",
		"\n#ifdef AUTOMATIA_GAME_TEST_SEAMS");
	EXPECT(!checkedGain.empty());
	EXPECT(contains(soundHeader, "bool OPENAL_Channel_SetVolumeVerified("));
	EXPECT(contains(soundHeader, "bool OPENAL_Channel_SetLoopVerified("));
	EXPECT(contains(checkedGain, "alSourcef(channel->id, AL_GAIN, expectedGain)"));
	EXPECT(contains(checkedGain, "alGetSourcef(channel->id, AL_GAIN, &actualGain)"));
	EXPECT(!contains(checkedGain, "alGetError"));
	EXPECT(contains(checkedGain, "if (verified)"));
	EXPECT(contains(checkedGain, "channel->volume = volume;"));

	const std::string prepareAmbience = section(soundGame,
		"bool prepareMapAmbience(", "MapAmbienceCommitResult commitPreparedMapAmbience(");
	EXPECT(!prepareAmbience.empty());
	EXPECT(contains(soundHeader, "bool readyForCommit() const noexcept;"));
	const std::string ambienceReceipt = section(soundGame,
		"bool PreparedMapAmbience::readyForCommit() const noexcept",
		"\nvoid stopMapAmbience()");
	EXPECT(!ambienceReceipt.empty());
	EXPECT(contains(ambienceReceipt, "Impl::Action::NoChange"));
	EXPECT(contains(ambienceReceipt, "Impl::Action::Stop"));
	EXPECT(contains(ambienceReceipt, "Impl::Action::Replace"));
	EXPECT(contains(ambienceReceipt, "staged.channel && staged.sound"));
	EXPECT(contains(ambienceReceipt, "staged.signature.empty()"));
	EXPECT(contains(ambienceReceipt, "staged.instanceKey.empty()"));
	EXPECT(contains(prepareAmbience, "OPENAL_Channel_SetChannelGroup("));
	EXPECT(contains(prepareAmbience, "OPENAL_Channel_SetLoopVerified("));
	EXPECT(!contains(prepareAmbience, "OPENAL_SetLoop("));
	EXPECT(contains(prepareAmbience, "OPENAL_Channel_SetVolumeVerified("));
	EXPECT(contains(prepareAmbience, "staged.channel, staged.targetVolume"));
	EXPECT(contains(prepareAmbience,
		"OPENAL_Channel_SetVolumeVerified(staged.channel, 0.f)"));
	EXPECT(contains(prepareAmbience, "OPENAL_Channel_Play(staged.channel)"));
	EXPECT(contains(activateWorld,
		"ambienceCommitResult == MapAmbienceCommitResult::PreviousRetained"));
	EXPECT(contains(activateWorld, "presentation fallback"));
	const std::size_t candidateGainArgument = prepareAmbience.find(
		"staged.channel, staged.targetVolume");
	const std::size_t candidateGainCall = prepareAmbience.rfind(
		"OPENAL_Channel_SetVolumeVerified(", candidateGainArgument);
	const std::size_t candidateStart = prepareAmbience.find(
		"OPENAL_Channel_Play(staged.channel)");
	EXPECT(candidateGainCall != std::string::npos
		&& candidateGainArgument != std::string::npos
		&& candidateGainCall < candidateGainArgument
		&& candidateGainArgument < candidateStart);

	const std::string commitAmbience = section(soundGame,
		"MapAmbienceCommitResult commitPreparedMapAmbience(",
		"\n#if defined(AUTOMATIA_GAME_TEST_SEAMS) && defined(USE_OPENAL)");
	EXPECT(!commitAmbience.empty());
	const std::size_t publicationGainArgument = commitAmbience.find(
		"staged.channel, staged.targetVolume");
	EXPECT(publicationGainArgument != std::string::npos);
	const std::size_t verifiedPublicationGain = commitAmbience.rfind(
		"OPENAL_Channel_SetVolumeVerified(", publicationGainArgument);
	EXPECT(verifiedPublicationGain != std::string::npos);
	const std::size_t oldChannelRetirement = commitAmbience.find(
		"fadeAndStopMapAmbience(mapAmbienceFadeOutMilliseconds)",
		verifiedPublicationGain);
	EXPECT(oldChannelRetirement != std::string::npos);
	EXPECT(verifiedPublicationGain < oldChannelRetirement);
	EXPECT(commitAmbience.find("OPENAL_Channel_SetVolume(", oldChannelRetirement)
		== std::string::npos);
	EXPECT(contains(soundHeader, "MapAmbienceCommitResult commitPreparedMapAmbience("));
	EXPECT(contains(commitAmbience, "MapAmbienceCommitResult::PreviousRetained"));
	EXPECT(contains(commitAmbience, "MapAmbienceCommitResult::Applied"));
	EXPECT(contains(commitAmbience, "retaining the prior channel"));
	EXPECT(contains(soundGame, "mapAmbienceFailNextCommitGainForTesting = true;"));
	EXPECT(contains(soundGame, "retained candidate is retired by token teardown only"));
	EXPECT(contains(soundGame,
		"failed commit preserves prior ambience identity so the destination can be retried"));
	const std::string ambienceUpdate = section(soundGame,
		"void updateMapAmbience()", "#endif\n}");
	EXPECT(!ambienceUpdate.empty());
	EXPECT(contains(ambienceUpdate,
		"OPENAL_Channel_SetVolumeVerified("));
	EXPECT(contains(ambienceUpdate,
		"mapAmbienceChannel, mapAmbienceTargetVolume * progress"));
	EXPECT(contains(ambienceUpdate,
		"mapAmbienceFadingChannel,"));
	EXPECT(contains(ambienceUpdate, "mayRetireFadingChannel"));
	const std::size_t verifiedFadeOut = ambienceUpdate.find(
		"mapAmbienceFadingChannel,");
	const std::size_t retireOldSound = ambienceUpdate.find(
		"OPENAL_Sound_Release(mapAmbienceFadingSound)");
	EXPECT(verifiedFadeOut != std::string::npos && retireOldSound != std::string::npos
		&& verifiedFadeOut < retireOldSound);
	return true;
}

bool testZ3FloorTransitionContracts()
{
    const std::string entityHeader = readFile(sourcePath("src/entity.hpp"));
    const std::string entity = readFile(sourcePath("src/entity.cpp"));
    const std::string files = readFile(sourcePath("src/files.cpp"));
    const std::string gameHeader = readFile(sourcePath("src/game.hpp"));
    const std::string game = readFile(sourcePath("src/game.cpp"));
    const std::string ladder = readFile(sourcePath("src/actladder.cpp"));
    const std::string maps = readFile(sourcePath("src/maps.cpp"));
    const std::string net = readFile(sourcePath("src/net.cpp"));
    const std::string packetScope = readFile(sourcePath("src/world_packet_scope.hpp"));
    const std::string player = readFile(sourcePath("src/player.cpp"));
    const std::string interface = readFile(sourcePath("src/interface/interface.cpp"));
    const std::string clickDescription = readFile(sourcePath("src/interface/clickdescription.cpp"));
    const std::string cmake = readFile(sourcePath("CMakeLists.txt"));

    EXPECT(contains(entityHeader, "playableFloorTransitionEnabled"));
    EXPECT(contains(entityHeader, "playableFloorTransitionDestination"));
    EXPECT(contains(entityHeader, "playableFloorTransitionTargetPersistentID"));
    EXPECT(contains(entityHeader, "bool transitionToPlayableFloor("));
    EXPECT(contains(entity, "Entity::transitionToPlayableFloor("));
    EXPECT(contains(entity, "map.tileAt(tileX, tileY, FLOORLAYER, newPlayableFloor)"));
    EXPECT(contains(entity, "setPlayableFloor(newPlayableFloor)"));

    EXPECT(contains(files, "\"ZTRN\""));
    EXPECT(contains(files, "PlayableFloorTransitionAssignment"));
    EXPECT(contains(files, "source->second->playableFloorTransitionEnabled = true"));
    EXPECT(contains(files, "authored ZTRN endpoints may transition players between them"));

    EXPECT(contains(gameHeader, "transitionAutomatiaPlayerThroughPlayableFloorEndpoint"));
    EXPECT(contains(gameHeader, "applyAutomatiaPlayableFloorPlacement"));
    EXPECT(contains(gameHeader, "void actPlayableFloorTransition(Entity* my);"));
    EXPECT(contains(ladder, "void actPlayableFloorTransition(Entity* my)"));
    EXPECT(contains(ladder, "transitionAutomatiaPlayerThroughPlayableFloorEndpoint(i, my)"));
    EXPECT(contains(maps, "entity->behavior = &actPlayableFloorTransition"));
    EXPECT(contains(player, "parent->behavior == &actPlayableFloorTransition"));
    EXPECT(contains(player, "playerEntity->playableFloor"));
    EXPECT(!contains(player, "map.tiles["));
    EXPECT(contains(interface, "selectedEntity.behavior == &actPlayableFloorTransition"));
    EXPECT(contains(clickDescription, "entity->behavior == &actPlayableFloorTransition"));
    EXPECT(contains(game, "std::memcpy(net_packet->data, \"PZTR\", 4)"));
    EXPECT(contains(game, "serverPlayerCanReceiveActiveMapUpdates(recipient)"));
    EXPECT(contains(game, "capturePersistentMinimap(false)"));
    EXPECT(contains(game, "restorePersistentMinimap()"));

    EXPECT(contains(net, "{'PZTR'"));
    EXPECT(contains(packetScope, "{'P', 'Z', 'T', 'R'}"));
    EXPECT(contains(net, "receivedSpatialContext.spatialRevision < entity->spatialRevision"));
    EXPECT(contains(net, "receivedSpatialContext.playableFloor != entity->playableFloor"));
    EXPECT(contains(net, "pendingTunnelSpawn.playableFloor"));
    EXPECT(contains(net, "if (net_packet->len >= 30)"));
    EXPECT(contains(net, "applyAutomatiaPlayableFloorPlacement("));
    EXPECT(contains(net, "Runtime STRT requested unavailable floor"));

    EXPECT(contains(cmake, "--automatia-stage4d-z3-transition-characterization"));
    EXPECT(contains(game, "--automatia-stage4d-z3-transition-characterization"));
    return true;
}

bool testZ33LayerAuthoringCorrectionContracts()
{
    const std::string entityHeader = readFile(sourcePath("src/entity.hpp"));
    const std::string playableZHeader = readFile(sourcePath("src/playable_z.hpp"));
    const std::string playableZMap = readFile(sourcePath("src/playable_z_map.cpp"));
	const std::string verticalNavigationMap =
		readFile(sourcePath("src/vertical_navigation_map.cpp"));
    const std::string editorHeader = readFile(sourcePath("src/editor.hpp"));
    const std::string editor = readFile(sourcePath("src/editor.cpp"));
    const std::string buttons = readFile(sourcePath("src/buttons.cpp"));
    const std::string draw = readFile(sourcePath("src/draw.cpp"));
    const std::string files = readFile(sourcePath("src/files.cpp"));
    const std::string maps = readFile(sourcePath("src/maps.cpp"));
    const std::string game = readFile(sourcePath("src/game.cpp"));
    const std::string gameHeader = readFile(sourcePath("src/game.hpp"));
    const std::string entityShared = readFile(sourcePath("src/entity_shared.cpp"));
    const std::string mainHeader = readFile(sourcePath("src/main.hpp"));
    const std::string opengl = readFile(sourcePath("src/opengl.cpp"));
    const std::string light = readFile(sourcePath("src/light.cpp"));
    const std::string player = readFile(sourcePath("src/actplayer.cpp"));
    const std::string hudWeapon = readFile(sourcePath("src/acthudweapon.cpp"));
    const std::string handMagic = readFile(sourcePath("src/magic/act_HandMagic.cpp"));
    const std::string actLadder = readFile(sourcePath("src/actladder.cpp"));
    const std::string collisionSource = readFile(sourcePath("src/collision.cpp"));
    const std::string torchSource = readFile(sourcePath("src/acttorch.cpp"));
    const std::string flameSource = readFile(sourcePath("src/actflame.cpp"));
    const std::string campfireSource = readFile(sourcePath("src/actcampfire.cpp"));
    const std::string spriteSource = readFile(sourcePath("src/actsprite.cpp"));
    const std::string netSource = readFile(sourcePath("src/net.cpp"));
    const std::string entitySource = readFile(sourcePath("src/entity.cpp"));
	const std::string scoresSource = readFile(sourcePath("src/scores.cpp"));
	const std::string automatiaSaveSource =
		readFile(sourcePath("src/automatia_save.cpp"));
	const std::string gameUiSource = readFile(sourcePath("src/ui/GameUI.cpp"));

    // The existing Zed layer selector is the only vertical authoring control.
    EXPECT(!contains(editorHeader, "editorPlayableFloor"));
    EXPECT(!contains(editorHeader, "butPlayableFloor"));
    EXPECT(!contains(editor, "buttonPlayableFloor"));
    EXPECT(!contains(buttons, "butPlayableFloor"));

    // Zed keeps authored map-layer selection explicit and separately reports
    // whether the corresponding playable-floor identity exists in this map.
    EXPECT(contains(editor, "MAP LAYER"));
    EXPECT(contains(editor, "PLAYABLE FLOOR"));
    EXPECT(contains(editor, "map.playableFloors.hasFloor("));
    EXPECT(contains(editor, "static_cast<PlayableFloorId>(drawlayer)"));
    EXPECT(contains(editor, "ID: not mapped"));
    EXPECT(contains(editor, "Change Current Map Layer:"));
    EXPECT(contains(editor, "Tile Stack  Ctrl+L"));
    EXPECT(contains(draw, "const bool lowerTileStackLayer = alllayers"));
    EXPECT(contains(draw, "Map layer: %d"));

    // Dedicated stairs are authored directly on the ordinary drawlayer.
    EXPECT(contains(editor, "Z STAIR UP (next map layer)"));
    EXPECT(contains(editor, "Z STAIR DOWN (previous map layer)"));
    EXPECT(contains(editor, "authoredMapLayerStairTransitionIsInRange("));
    EXPECT(contains(editor, "source and destination floors must be within"));
    EXPECT(!contains(editor, "spriteLayerToEntityZ"));
    EXPECT(contains(editor, "entity->verticalLayerTransitionDelta = 1"));
    EXPECT(contains(editor, "entity->verticalLayerTransitionDelta = -1"));
    EXPECT(contains(editor, "entity->verticalLayerTransitionPitch = 0"));
    EXPECT(contains(editor, "entity->verticalLayerTransitionRoll = -90"));
    EXPECT(contains(editor, "entity->floorDecorationHeightOffset = -35"));
    EXPECT(contains(editor,
        "Z STAIR UP selected on map layer %d -> %d."));
    EXPECT(contains(editor,
        "Z STAIR DOWN selected on map layer %d -> %d."));
    EXPECT(!contains(editor,
        "Z STAIR UP must be on a wall layer with room for floor/walls/ceiling above."));
    EXPECT(!contains(editor,
        "Z STAIR DOWN must be on map layer 2 or above."));

	// Zed uses one normal-radius light on the camera's physical slice. Creating
	// one light per authored layer would stack their contributions in the shared
	// Playable-Z light volume and overexpose the 3D preview.
	const std::string editorPreviewLight = section(
		editor,
		"Keep the editor preview light local to the camera's current",
		"using Editor3DPreviewState");
	EXPECT(contains(editorPreviewLight, "entityZToLightmapLayer(camera.z)"));
	EXPECT(contains(editorPreviewLight, "light_t* editor3DCameraLight"));
	EXPECT(contains(editorPreviewLight, "editor3DCameraLightLayer"));
	EXPECT(contains(editorPreviewLight, "\"editor\""));
	EXPECT(!contains(editorPreviewLight, "editor3DActiveLightLayers"));
	EXPECT(!contains(editorPreviewLight, "for ( int lightLayer"));
	EXPECT(!contains(editorPreviewLight, "\"editor\",\n"));

    // The old always-on hover overlay is gone; normal sprite hover/selection UI
    // owns transient editor feedback instead.
    EXPECT(!contains(draw, "zStairLabel"));
    EXPECT(!contains(draw, "L%d -> L%d"));

    // Z3.3F makes stairs decoration-compatible: model, 8-way direction,
    // height/X/Y offsets, wall attachment and interaction text all persist.
    EXPECT(contains(entityHeader, "verticalLayerTransitionModel"));
    EXPECT(contains(entityHeader, "exit direction: E,SE,S,SW,W,NW,N,NE"));
    EXPECT(contains(buttons, "Z Stair Properties:"));
    EXPECT(contains(buttons, "verticalLayerTransitionDelta"));
    EXPECT(contains(editor, "Floors (+up/-down)"));
    EXPECT(contains(editor, "spacing = layerStair ? 32 : 36"));
    EXPECT(contains(editor, "inputstr = spriteProperties[editproperty]"));
    EXPECT(contains(entityHeader, "playableZStairTraversalActive = false"));
    EXPECT(contains(buttons, "floorDecorationHeightOffset"));
    EXPECT(contains(buttons, "floorDecorationXOffset"));
    EXPECT(contains(buttons, "floorDecorationYOffset"));
    EXPECT(contains(buttons, "floorDecorationDestroyIfNoWall"));
    const auto confirmation = section(buttons, "void buttonSpritePropertiesConfirm(button_t* my)",
        "static void hideFocusedEditorButtons");
    const auto stairEdit = section(confirmation, "case 41:", "case 42:");
    // Properties 6..9 are numeric for stairs, not decoration text buffers.
    EXPECT(!stairEdit.empty());
    EXPECT(!contains(stairEdit, "writeDecorationInteractTextFromSpriteProperties"));
    EXPECT(!contains(stairEdit, "->skill["));
    EXPECT(contains(editor, "editorStairDelta("));
    EXPECT(contains(stairEdit, "editorStairDelta("));
    EXPECT(contains(stairEdit, "static_cast<Sint16>(delta)"));
    const auto guard = section(stairEdit, "if ( !delta )", "->verticalLayerTransitionModel");
    EXPECT(contains(guard, "return;"));
    // A script-fired shot belongs to the shooter floor. Without the assignment it
    // defaulted to floor 0, invisible to the active-floor scripting queries.
    const std::string samLua = readFile(sourcePath("src/sam/framework/sam_lua_runtime.cpp"));
    const std::string projectileSpawn = section(samLua,
        "unsigned long long spawnProjectile(int owner",
        "void dispatchProjectileHit");
    EXPECT(!projectileSpawn.empty());
    EXPECT(contains(projectileSpawn, "setPlayableFloor(shooter->playableFloor)"));
    EXPECT(contains(projectileSpawn, "authoredMapLayer = shooter->authoredMapLayer"));
    EXPECT(contains(projectileSpawn, "setPlayableFloor(activeRuntimePlayableFloor())"));
    EXPECT(contains(files, "decorationRecords"));
    EXPECT(contains(files, "220U"));
    EXPECT(contains(files, "interactText"));
    EXPECT(contains(maps, "entity->z = 7.5 - entity->floorDecorationHeightOffset * 0.25"));
    EXPECT(contains(maps, "entity->floorDecorationXOffset * 0.25"));
    EXPECT(contains(maps, "entity->yaw = entity->verticalLayerTransitionYawDegrees * (PI / 180.0)"));
    EXPECT(contains(editor, "Yaw (-180..180)"));
    EXPECT(contains(editor, "entity->verticalLayerTransitionYawDegrees"));
    EXPECT(contains(actLadder, "selectedEntity[i] != my && client_selected[i] != my"));
    EXPECT(contains(verticalNavigationMap, "destinationTileX = sourceTileX + stairExitDX[stairRotation]"));
    EXPECT(contains(actLadder, "playableLayerStairHasRequiredWall"));
    EXPECT(contains(actLadder, "playableLayerStairInteractText"));
    EXPECT(contains(actLadder, "SV_FLAG_SMOOTH_STAIR_TRANSITIONS"));
    EXPECT(contains(actLadder, "beginSmoothStairTraversal"));
    EXPECT(contains(actLadder, "updateSmoothStairTraversals"));
    // Traversal progress follows the player's authored exit-direction travel,
    // not a fixed countdown. Keep checking the height interpolation, the
    // in-progress retain path, and the terminal floor-commit cleanup together.
    EXPECT(contains(actLadder,
        "return std::clamp(forwardDistance / traversal.rampLength, 0.0, 1.0);"));
    EXPECT(contains(actLadder,
        "const real_t progress = stairRampProgress(traversal, *traveler);"));
    EXPECT(contains(actLadder,
        "traveler->z = traversal.startZ - 16.0 * traversal.floorDelta * progress;"));
    EXPECT(contains(actLadder,
        "if (progress < 1.0)\n\t\t{\n\t\t\t++it;\n\t\t\tcontinue;\n\t\t}"));
    EXPECT(contains(actLadder,
        "traveler->playableZStairTraversalActive = false;\n\t\tconst bool transitioned"));

    // Nonzero gameplay floors are derived from the existing map-layer stack,
    // not from a second editor-authored geometry stack.
    EXPECT(contains(playableZHeader, "derivedFromMapLayers"));
    EXPECT(contains(playableZMap, "authoredLayer = relativeLayer + playableFloor"));
    EXPECT(contains(playableZMap, "authoredLayer = layer + playableFloor"));
    EXPECT(contains(maps, "authoredMapLayer"));
    EXPECT(contains(maps, "entity->verticalLayerTransitionDelta != 0"));
    EXPECT(contains(maps, "static_cast<PlayableFloorId>(std::max(0, authoredMapLayer - 1))"));
    EXPECT(contains(maps, "static_cast<PlayableFloorId>(authoredMapLayer)"));
    EXPECT(!contains(maps, "entity->z += 16.0 * static_cast<real_t>(authoredMapLayer)"));
    EXPECT(contains(maps, "ScopedPlayableFloorRuntimeContext authoredFloorContext"));

    // ZLDR stairs now perform a real one-layer transition without paired ZTRN
    // endpoints while legacy ZTRN maps remain supported.
    EXPECT(contains(files, "\"ZLDR\""));
    EXPECT(contains(files, "\"ZTRN\""));
    EXPECT(contains(game, "sourceEndpoint->verticalLayerTransitionDelta != 0"));
    EXPECT(contains(game, "map.ensurePlayableFloorGeometry(destinationFloor, false)"));
	EXPECT(contains(game, "resolveVerticalLayerStairDestination("));
	EXPECT(contains(verticalNavigationMap,
		"stairExitDX[8] = {1, 1, 0, -1, -1, -1, 0, 1}"));
	EXPECT(contains(verticalNavigationMap,
		"rebuildVerticalNavigationGraphFromMap("));
    EXPECT(contains(game, "verticalLayerTransitionRotation"));
    EXPECT(contains(game, "no safe adjacent landing tile"));
    EXPECT(contains(game, "net_packet->len = 43"));
    EXPECT(contains(game, "used authored layer stair"));
    EXPECT(contains(maps, "entity->behavior = &actPlayableFloorTransition"));
    EXPECT(contains(entityShared,
        "entityNew->verticalLayerTransitionDelta = entityToCopy->verticalLayerTransitionDelta"));
    EXPECT(contains(entityShared,
        "entityNew->verticalLayerTransitionModel = entityToCopy->verticalLayerTransitionModel"));
    EXPECT(contains(entityShared,
        "entityNew->floorDecorationHeightOffset = entityToCopy->floorDecorationHeightOffset"));

    // Z3.3C keeps the authored map stack continuous for rendering. Changing
    // collision floors must not discard lower geometry, entities, or lights.
    EXPECT(contains(mainHeader, "tilesForPlayableFloorRendering"));
    EXPECT(contains(playableZMap, "playableFloorUsesAuthoredLayerStack"));
    EXPECT(contains(mainHeader, "playableFloorsShareRenderedWorld"));
    EXPECT(contains(playableZMap, "playableFloorsShareRenderedWorld"));
    EXPECT(contains(playableZMap, "return tilesForPlayableFloor(playableFloor)"));
    EXPECT(contains(draw, "tilesForPlayableFloorRendering"));
    EXPECT(contains(opengl, "tilesForPlayableFloorRendering"));
    EXPECT(contains(draw, "entitySharesRenderedWorld(entity->playableFloor)"));
    EXPECT(!contains(draw, "entity->playableFloor <= cameraFloor"));
    EXPECT(contains(player, "structuralCameraOffset"));
    EXPECT(contains(player, "mapLayerWorldZ(my->structuralMapLayer())"));
    EXPECT(!contains(player, "-32.0 * static_cast<real_t>(my->playableFloor)"));
    EXPECT(contains(light, "map.playableFloorUsesAuthoredLayerStack(playableFloor)"));

    // Z3.3D/Z3.3E repairs the first real upstairs rendering regressions.
    // Structural wall layers expose a walkable top cap. HUD entities calculate
    // their local placement from the legacy camera-local Z while the OpenGL
    // OVERDRAW transform continues to cancel the real world camera transform.
    EXPECT(contains(opengl, "topExposed"));
    EXPECT(contains(opengl, "const float topHeight = z * 32.f - 16.f"));
    EXPECT(!contains(opengl, "authoredStackHudCameraZ"));
    EXPECT(contains(draw, "getCameraHudLocalZ"));
    EXPECT(contains(
        draw,
        "- 2.0 * mapLayerWorldZ(playerEntity->structuralMapLayer())"));
    EXPECT(!contains(draw, "+ 32.0 * static_cast<real_t>(floor)"));
    EXPECT(contains(hudWeapon, "getCameraHudLocalZ(HUDWEAPON_PLAYERNUM)"));
    EXPECT(contains(hudWeapon, "getCameraHudLocalZ(HUDSHIELD_PLAYERNUM)"));
    EXPECT(contains(handMagic, "getCameraHudLocalZ(HANDMAGIC_PLAYERNUM)"));

    // Correctness first for the whole authored stack: the old 2D occlusion
    // solver may not erase geometry above or below any stacked camera floor.
    EXPECT(contains(draw, "authoredStackWorld"));
    EXPECT(contains(draw, "map.hasAuthoredPlayableFloorStack()"));
    EXPECT(contains(draw, "*disabled || authoredStackWorld"));
    EXPECT(contains(draw, "updateRendererVisibilityMap("));
    EXPECT(contains(draw, "true"));

    // Z3.4A gives every editor sprite an explicit structural layer identity.
    // assignActions must never guess a floor from arbitrary legacy/runtime z.
    EXPECT(contains(entityHeader, "authoredMapLayer"));
    EXPECT(contains(files, "\"ELYR\""));
    EXPECT(contains(files, "editorVersion >= 49"));
    EXPECT(contains(files, "entity->authoredMapLayer = 0"));
    EXPECT(contains(files, "kPlayableZLegacyBakedEntityZVersion"));
    EXPECT(contains(files, "entity->z -= mapLayerWorldZ(entity->structuralMapLayer())"));
    EXPECT(contains(maps, "static_cast<int>(entity->authoredMapLayer)"));
    EXPECT(!contains(section(maps, "void assignActions(", "int loadMainMenuMap("),
        "std::round(-entity->z / 16.0)"));
    EXPECT(contains(entityShared, "static_cast<Sint16>(source->structuralMapLayer())"));

    // First broad sprite-runtime isolation pass: tile/entity neighborhood scans
    // for mechanisms, wind and boulders stay on the owning playable floor.
    const std::string mechanisms = readFile(sourcePath("src/mechanisms.cpp"));
    const std::string boulder = readFile(sourcePath("src/actboulder.cpp"));
    const std::string door = readFile(sourcePath("src/actdoor.cpp"));
    const std::string gate = readFile(sourcePath("src/actgate.cpp"));
    const std::string arrowTrap = readFile(sourcePath("src/actarrowtrap.cpp"));
    const std::string bearTrap = readFile(sourcePath("src/actbeartrap.cpp"));
    const std::string general = readFile(sourcePath("src/actgeneral.cpp"));
    const std::string summonTrap = readFile(sourcePath("src/actsummontrap.cpp"));
    const std::string magicTrap = readFile(sourcePath("src/actmagictrap.cpp"));
    const std::string item = readFile(sourcePath("src/actitem.cpp"));
    const std::string monster = readFile(sourcePath("src/actmonster.cpp"));
    const std::string gold = readFile(sourcePath("src/actgold.cpp"));
    const std::string arrow = readFile(sourcePath("src/actarrow.cpp"));
    const std::string thrown = readFile(sourcePath("src/actthrown.cpp"));
    const std::string pedestal = readFile(sourcePath("src/actpedestal.cpp"));
    const std::string headstone = readFile(sourcePath("src/actheadstone.cpp"));
    const std::string itemsSource = readFile(sourcePath("src/items.cpp"));
    const std::string itemTool = readFile(sourcePath("src/item_tool.cpp"));
    const std::string duck = readFile(sourcePath("src/monster_duck.cpp"));
    EXPECT(contains(entityHeader, "checkTileForEntity(int x, int y, PlayableFloorId playableFloor)"));
    EXPECT(contains(entityHeader, "getPowerablesOnTile(int x, int y, list_t** list, PlayableFloorId playableFloor)"));
    EXPECT(contains(mechanisms, "getPowerablesOnTile(tx, ty, &return_val, playableFloor)"));
    EXPECT(contains(mechanisms, "entity1->playableFloor != wind->playableFloor"));
    EXPECT(contains(boulder, "map.tileAt(x, y, FLOORLAYER, my->playableFloor)"));
    EXPECT(contains(door, "entity->playableFloor != my->playableFloor"));
    EXPECT(contains(gate, "entity->playableFloor != playableFloor"));
    EXPECT(contains(arrowTrap, "map.tileAt(checkx, checky, OBSTACLELAYER, my->playableFloor)"));
    EXPECT(contains(arrowTrap, "newEntityWithSpatialContext("));
    EXPECT(contains(mechanisms, "newEntityWithSpatialContext("));
    EXPECT(contains(maps, "newEntityWithSpatialContext(186, 0, map->entities, nullptr, entity)"));
    EXPECT(contains(maps, "newEntityWithSpatialContext(doorFrameSprite(), 0, map->entities, nullptr, entity)"));
    EXPECT(contains(bearTrap, "entity->playableFloor != my->playableFloor"));
    const std::string breakableFactory = section(
        general, "Entity* Entity::createBreakableCollider(", "void actColliderDecoration(");
    EXPECT(contains(breakableFactory, "parent->spatialSpawnContext()"));
    EXPECT(contains(breakableFactory, "activeRuntimeSpatialContext()"));
    EXPECT(contains(breakableFactory, "map.entities, nullptr, colliderContext"));
    EXPECT(!contains(breakableFactory, "parent ? parent : this"));
    EXPECT(contains(general, "FLOORLAYER, child->playableFloor"));
    EXPECT(contains(summonTrap, "map.tileAt(x, y, FLOORLAYER, my->playableFloor)"));
    EXPECT(contains(magicTrap, "map.tileAt(checkx, checky, OBSTACLELAYER, my->playableFloor)"));
    EXPECT(contains(item, "FLOORLAYER, my->playableFloor"));
    EXPECT(contains(gold, "FLOORLAYER, my->playableFloor"));
    EXPECT(contains(arrow, "const Sint32 floorTile = map.tileAt(tileX, tileY, FLOORLAYER, my->playableFloor)"));
    EXPECT(contains(thrown, "const Sint32 floorTile = map.tileAt(tileX, tileY, FLOORLAYER, my->playableFloor)"));
    EXPECT(!contains(thrown, "swimmingtiles[map.tiles[index]]"));
    EXPECT(contains(magicTrap, "entity->playableFloor != playableFloor"));
    const std::string daedalusInteract = section(
        magicTrap, "void daedalusShrineInteract(", "void Entity::actDaedalusShrine()");
    EXPECT(contains(daedalusInteract, "entity->playableFloor != my->playableFloor"));
    EXPECT(!contains(daedalusInteract, "entity->playableFloor != playableFloor"));
    EXPECT(contains(pedestal, "entity->playableFloor != playableFloor"));
    EXPECT(contains(gold, "entity->playableFloor != my->playableFloor"));
    EXPECT(contains(headstone, "entity->playableFloor != my->playableFloor"));

    // Z3.4B restores the palette-selection behavior lost during Z3.4A and
    // makes the Hermit's runtime duck participate in persistent-world state.
    EXPECT(contains(gameHeader, "automatiaPersistentHermitDuckExists"));
    EXPECT(contains(game, "monsterSavedDuckType"));
    EXPECT(contains(game, "\"monster_duck_type\""));
    EXPECT(contains(game, "savedState.monsterSavedDuckSpecialState"));
    EXPECT(contains(game, "savedState.monsterSavedType == DUCK_SMALL"));
    EXPECT(contains(game, "automatiaPersistentHermitDuckExists("));
    EXPECT(contains(itemTool, "summon->persistentDynamicMonster = true"));
    EXPECT(contains(itemsSource, "newEntityWithSpatialContext("));
    EXPECT(contains(itemsSource, "players[player]->entity); // thrown duck inherits the player's floor"));
    EXPECT(contains(itemsSource, "-1, 1, map.entities, nullptr, players[player]->entity"));
    EXPECT(contains(itemTool, "sprite, 1, map.entities, nullptr, thrown"));
    EXPECT(contains(duck, "newEntityWithSpatialContext(2229, 1, map.entities, nullptr, my)"));
    EXPECT(contains(duck, "createWaterSplash(real_t x, real_t y, int lifetime, const Entity* source)"));
    EXPECT(contains(player, "duckPersistedInWorld"));

    // Z3.4C makes structural ownership universal instead of treating stairs as
    // the only editor object that understands drawlayer. Every palette-created
    // sprite records drawlayer explicitly; selection/copy/group tools use that
    // identity rather than reverse-engineering it from model-height Z. Runtime
    // local Entity::z survives creation/loading and world placement adds the
    // explicit authored structural layer for ordinary entities and stairs.
    EXPECT(contains(editor, "entity->authoredMapLayer = static_cast<Sint16>("));
    EXPECT(contains(editor, "std::min(placementDrawLayer, MAPLAYERS - 1)"));
    EXPECT(contains(editor, "entityAuthoredSpriteLayer("));
    EXPECT(!contains(editor, "entityZToSpriteLayer("));
    EXPECT(contains(editor, "snapshot->playableFloor ="));
    EXPECT(contains(editor, "pastedEntity->playableFloor ="));
    EXPECT(contains(maps, "authoredMapLayer > 0 || entity->verticalLayerTransitionDelta != 0"));
    EXPECT(contains(maps, "entity->playableFloor = authoredPlayableFloor;"));
    EXPECT(contains(mainHeader, "mapLayerWorldZ"));
    EXPECT(contains(entityHeader, "int structuralMapLayer() const"));
    EXPECT(contains(entityHeader, "return z + mapLayerWorldZ(structuralMapLayer())"));
	EXPECT(contains(entityHeader, "const int localLayerDelta = static_cast<int>(z / 16.0)"));
	EXPECT(contains(entityHeader, "authoredLayer - localLayerDelta"));
	EXPECT(contains(entityHeader, "int visualLightmapLayer() const"));
	EXPECT(contains(entityHeader, "map.hasAuthoredPlayableFloorStack()"));
	EXPECT(contains(entityHeader, "return structuralLightmapLayer();"));
	EXPECT(contains(entityHeader, "return 0;"));
    EXPECT(contains(opengl, "entity->worldRenderZ()"));
    EXPECT(contains(opengl, "entityRenderZ(entity)"));
    EXPECT(contains(opengl, "entityRenderZ(entity) + zOffset"));
    const std::string entityRenderZ = section(
        opengl, "static real_t entityRenderZ(", "void glDrawVoxel(");
    EXPECT(!contains(entityRenderZ, "#ifndef EDITOR"));
    EXPECT(contains(draw, "entity->structuralMapLayer() != drawlayer"));
    EXPECT(contains(draw, "entity->structuralLightmapLayer()"));
    EXPECT(contains(draw, "uniform float uLightLayer"));
    EXPECT(contains(
        draw,
        "WorldPos.z / 32.0 + uLightLayer * uMapDims.y"));
    EXPECT(contains(opengl, "entity->visualLightmapLayer()"));
    EXPECT(!contains(draw, "-entity->z / 16.0"));
    EXPECT(!contains(draw, "entityZToEditorLayer"));
    EXPECT(contains(playableZHeader, "activeRuntimeStructuralMapLayer"));
    EXPECT(contains(light, "activeRuntimeStructuralMapLayer()"));
	EXPECT(contains(light, "blockingLayer = layer + OBSTACLELAYER"));
	EXPECT(contains(light, "&& map.hasAuthoredPlayableFloorStack()"));
	EXPECT(contains(light, "lightCrossesOpenStructuralLayers("));
	EXPECT(contains(light, "light.contributionLayerCount = count"));
	EXPECT(contains(light, "map.hasAuthoredPlayableFloorStack()"));
    EXPECT(contains(torchSource, "my->structuralLightmapLayer()"));
    EXPECT(contains(flameSource, "parentent->structuralLightmapLayer()"));
    EXPECT(contains(flameSource, "newEntityWithSpatialContext("));
    EXPECT(contains(campfireSource, "my->structuralLightmapLayer()"));
    EXPECT(contains(spriteSource, "my->inheritSpatialContextFrom(parent)"));
    EXPECT(contains(netSource, "receivedAuthoredMapLayerForFloor"));
    EXPECT(contains(netSource, "map.playableFloorUsesAuthoredLayerStack(playableFloor)"));
    EXPECT(contains(netSource, "candidate->playableFloor != packetPlayableFloor"));
    EXPECT(contains(entitySource, "map.playableFloorUsesAuthoredLayerStack(newPlayableFloor)"));
    EXPECT(contains(entitySource, "local-z + mapLayerWorldZ(authoredMapLayer)"));
    EXPECT(contains(entitySource, "newEntityWithSpatialContext(166, 1, map.entities, nullptr, this)"));
    EXPECT(contains(entitySource, "itemModel(myStats->weapon), 1, map.entities, nullptr, this"));
    EXPECT(contains(netSource, "entity->applySpatialSpawnContext(receivedSpatialContext)"));

	// Sprite 119 is the historical ceiling model editor object. Runtime and
	// Zed preview both treat -24 as its local model height. Old one-floor maps
	// remain metadata-classified legacy maps, while modern authored placement
	// receives mapLayerWorldZ() through the ordinary entity render path once.
	const std::string ceilingAssign = section(
		maps, "// ceiling tile:", "// spell trap ceiling");
	EXPECT(contains(ceilingAssign, "case 119:"));
	EXPECT(contains(ceilingAssign, "entity->z = -24;"));
	EXPECT(contains(ceilingAssign, "entity->sprite = 621;"));
	EXPECT(contains(ceilingAssign, "entity->behavior = &actCeilingTile;"));
	EXPECT(contains(ceilingAssign, "entity->flags[PASSABLE] = true;"));
	EXPECT(contains(ceilingAssign, "entity->flags[BLOCKSIGHT] = false;"));
	EXPECT(contains(editor, "const bool isCeilingTile"));
	EXPECT(contains(editor, "editorSpriteType == 10"));
	EXPECT(contains(editor, "entity->ceilingTileModel != 0"));
	EXPECT(contains(editor, ": 621;"));
	EXPECT(contains(editor, "entity->z = -24;"));
	EXPECT(contains(editor, "entity->ceilingTileDir * (PI / 2)"));
	const std::string authoredStackClassifier = section(
		playableZMap,
		"bool map_t::hasAuthoredPlayableFloorStack() const",
		"const Sint32* map_t::tilesForPlayableFloorRendering");
	EXPECT(contains(authoredStackClassifier, "floor.id > DEFAULT_PLAYABLE_FLOOR"));
	EXPECT(contains(authoredStackClassifier, "floor.derivedFromMapLayers"));
	EXPECT(!contains(authoredStackClassifier, "sprite"));
	const std::string ghostPacketHandler = section(
		netSource, "{'GHOS', []()", "// tried to update");
	EXPECT(contains(ghostPacketHandler, "newEntityWithSpatialContext("));
	EXPECT(contains(ghostPacketHandler, "players[player]->entity"));
	const std::string spiritGhostCamera = section(
		player, "if ( player->ghost.isSpiritGhost() )", "camang = my->yaw;");
	EXPECT(contains(spiritGhostCamera, "camz += structuralCameraOffset;"));
	const std::string deathCamera = section(
		player, "void actDeathCam(Entity* my)", "#define PLAYER_INIT");
	EXPECT(contains(deathCamera, "my->inheritSpatialContextFrom(entity);"));
	EXPECT(contains(deathCamera,
		"map.playableFloorUsesAuthoredLayerStack(my->playableFloor)"));
	EXPECT(contains(deathCamera,
		"2.0 * mapLayerWorldZ(my->structuralMapLayer())"));
	EXPECT(contains(deathCamera,
		"camz = my->z * 2.f + structuralCameraOffset;"));
	EXPECT(!contains(deathCamera, "camz = my->z * 2.f;"));
	const std::string automatonDeathCamera = section(
		netSource, "case PARTICLE_EFFECT_PLAYER_AUTOMATON_DEATH:",
		"case PARTICLE_EFFECT_ENSEMBLE_OTHER_CAST:");
	EXPECT(contains(automatonDeathCamera,
		"Entity* deathcam = newEntityWithSpatialContext("));
	EXPECT(contains(automatonDeathCamera,
		"-1, 1, map.entities, nullptr, entity"));
	EXPECT(!contains(automatonDeathCamera,
		"Entity* entity = newEntity(-1, 1, map.entities, nullptr);"));
	const std::string clientDeathCamera = section(
		netSource, "{'UDIE', []()", "//deleteSaveGame");
	EXPECT(contains(clientDeathCamera,
		"Player::getPlayerInteractEntity(clientnum)"));
	EXPECT(contains(clientDeathCamera,
		"Entity* deathcam = newEntityWithSpatialContext("));
	EXPECT(contains(clientDeathCamera,
		"-1, 1, map.entities, nullptr, deathCameraSource"));
	EXPECT(!contains(clientDeathCamera,
		"Entity* entity = newEntity(-1, 1, map.entities, nullptr);"));
    EXPECT(contains(game, "authored_map_layer"));
    EXPECT(contains(game, "applyPersistentDynamicSpatialContext("));
    EXPECT(contains(game, "savedState.authoredMapLayer"));
	EXPECT(contains(scoresSource, "automatia_character_authored_map_layer"));
	EXPECT(contains(game, "returnAnchorAuthoredMapLayer"));
	EXPECT(contains(game, "returnPlacement.authoredMapLayer"));
	EXPECT(contains(automatiaSaveSource, "validatePersistentSpatialState("));
	EXPECT(contains(automatiaSaveSource,
		"duplicate floor/x/y/layer key"));

    // The editor's 3D preview must honor authored sky/skybox state even when
    // smooth lighting is disabled; otherwise Chunk::build synthesizes a false
    // stone ceiling that the real game does not render.
    EXPECT(contains(opengl, "const bool authoredSky = !strncmp(map.name, \"Hell\", 4) || map.skybox != 0"));
    EXPECT(contains(opengl, "const bool skyVisible = authoredSky;"));
    EXPECT(contains(opengl, "const bool skyVisible = authoredSky && smoothlighting;"));

    // Persistent Hermit ducks keep a durable owner slot in addition to the
    // transient entity UID. Old Z3.4B saves can still derive the owner from
    // duck_type, while restored ducks rebind to players[owner]->entity.
    EXPECT(contains(game, "monsterSavedDuckOwner"));
    EXPECT(contains(game, "\"monster_duck_owner\""));
    EXPECT(contains(itemTool, "setAttribute(\"duck_owner\""));
    EXPECT(contains(duck, "resolveHermitDuckOwner"));
    EXPECT(contains(duck, "players[owner]->entity"));
    EXPECT(contains(duck, "leaderTemporarilyUnavailable"));
    EXPECT(contains(duck, "leaderOnOtherPlayableFloor"));
    EXPECT(contains(monster, "durableOwnerPlayer"));
    EXPECT(contains(monster, "leader && leader->playableFloor != my->playableFloor"));

    // Missing tiles on an authored upper floor can now be real ledges. Player
    // collision permits the move only when a valid lower stacked landing exists;
    // actPlayer then performs a floor transition and damage is proportional to
    // the number of structural floors crossed. No lower landing preserves the
    // original bottomless-pit death path.
    EXPECT(contains(mainHeader, "findLowerPlayableFloorLanding"));
    EXPECT(contains(playableZMap, "for ( int candidate = static_cast<int>(fromFloor) - 1"));
    EXPECT(contains(collisionSource, "playerHasLowerStackedLanding"));
    EXPECT(contains(gameHeader, "fallAutomatiaPlayerToLowerPlayableFloor"));
    EXPECT(contains(game, "fallAutomatiaPlayerToLowerPlayableFloor("));
	EXPECT(contains(game,
		"fallAutomatiaPlayerFollowersToLowerPlayableFloor("));
	EXPECT(contains(game, "resolveLowerPlayableFloorLandingPosition("));
	EXPECT(contains(game, "playableFloorPlacementFootprintIsSafe("));
    EXPECT(contains(game, "broadcastAutomatiaPlayerFloorPlacement(playerIndex)"));
	EXPECT(contains(game, "players[playerIndex]->hud.magicLeftHand"));
	EXPECT(contains(game, "playerBoundSustainedLight"));
	EXPECT(contains(game, "attached->removeLightField()"));
	EXPECT(contains(gameUiSource, "playerEntity->worldRenderZ() * 2"));
	EXPECT(contains(gameUiSource,
		"mapLayerWorldZ(playerEntity->structuralMapLayer()) * 2"));
    EXPECT(contains(player, "const int fallDamage = std::max(1, floorsFallen)"));
    EXPECT(contains(player, "stackedFallHandledOrPending = true"));
    EXPECT(contains(
        player,
        "!levitating && prevlevitating && !stackedFallHandledOrPending"));
    const std::string pitHandling = section(
        player, "bool stackedFallHandledOrPending = false;", "if ( levitating )");
    EXPECT(contains(pitHandling, "if ( !levitating"));
    const std::size_t lowerLandingCheck =
        pitHandling.find("map.findLowerPlayableFloorLanding(");
    const std::size_t destructivePitDeath =
        pitHandling.find("playerStats->HP = 0;");
    EXPECT(lowerLandingCheck != std::string::npos);
    EXPECT(destructivePitDeath != std::string::npos);
    EXPECT(lowerLandingCheck < destructivePitDeath);
    EXPECT(contains(pitHandling, "multiplayer == CLIENT"));
    EXPECT(contains(pitHandling, "my->structuralMapLayer() > 0"));
    EXPECT(contains(player, "KilledBy::BOTTOMLESS_PIT"));
    return true;
}

bool testStackedFollowerAndWorldSpriteContracts()
{
	const std::string game = readFile(sourcePath("src/game.cpp"));
	const std::string gameUi = readFile(sourcePath("src/ui/GameUI.cpp"));
	const std::string interfaceSource = readFile(sourcePath("src/interface/interface.cpp"));
	const std::string interfaceHeader = readFile(sourcePath("src/interface/interface.hpp"));
	const std::string minimap = readFile(sourcePath("src/interface/drawminimap.cpp"));
	const std::string net = readFile(sourcePath("src/net.cpp"));
	const std::string sprites = readFile(sourcePath("src/actsprite.cpp"));
	const std::string playerActions = readFile(sourcePath("src/actplayer.cpp"));
	const std::string magicParticles = readFile(sourcePath("src/magic/actmagic.cpp"));
	const std::string drawSource = readFile(sourcePath("src/draw.cpp"));
	const std::string playerAim = readFile(sourcePath("src/player.cpp"));
	const std::string handMagic = readFile(sourcePath("src/magic/act_HandMagic.cpp"));
	const std::string monster = readFile(sourcePath("src/actmonster.cpp"));
	const std::string entitySource = readFile(sourcePath("src/entity.cpp"));
	const std::string followerVertical = readFile(
		sourcePath("src/follower_vertical_navigation.cpp"));
	const std::string hostileVertical = readFile(
		sourcePath("src/hostile_vertical_navigation.cpp"));
	EXPECT(!game.empty());
	EXPECT(!gameUi.empty());
	EXPECT(!interfaceSource.empty());
	EXPECT(!interfaceHeader.empty());
	EXPECT(!minimap.empty());
	EXPECT(!net.empty());
	EXPECT(!sprites.empty());
	EXPECT(!playerActions.empty());
	EXPECT(!magicParticles.empty());
	EXPECT(!drawSource.empty());
	EXPECT(!playerAim.empty());
	EXPECT(!handMagic.empty());
	EXPECT(!monster.empty());
	EXPECT(!entitySource.empty());
	EXPECT(!followerVertical.empty());
	EXPECT(!hostileVertical.empty());

	// Ordinary stair/endpoint PZTRs do not instant-teleport followers: Z4C
	// consumes Z4B routes and uses the generic authoritative non-player
	// transaction with ordinary ENTU replication. A player pit fall is the
	// narrow exception because no authored transition graph edge exists for the
	// drop; owned followers on the source floor share that fall transaction.
	const std::string followerFloorTransition = section(
		game,
		"bool transitionAutomatiaNonPlayerEntityToPlayableFloor(",
		"bool applyAutomatiaPlayableFloorPlacement(");
	EXPECT(contains(followerFloorTransition, "multiplayer == CLIENT"));
	EXPECT(contains(followerFloorTransition, "entity.behavior == &actPlayer"));
	EXPECT(contains(followerFloorTransition, "entity.transitionToPlayableFloor("));
	EXPECT(contains(followerFloorTransition,
		"syncAutomatiaNonPlayerEntitySpatialAttachments(entity)"));
	EXPECT(contains(followerFloorTransition,
		"sendEntityUDPToActiveMap(&entity, recipient, true)"));
	EXPECT(!contains(game,
		"transitionAutomatiaPlayerFollowersToPlayableFloor(playerIndex, entity)"));
	EXPECT(contains(game,
		"fallAutomatiaPlayerFollowersToLowerPlayableFloor("));
	const std::string playerFloorPlacement = section(
		game,
		"bool applyAutomatiaPlayableFloorPlacement(",
		"bool fallAutomatiaPlayerToLowerPlayableFloor(");
	const std::string playerFall = section(
		game,
		"bool fallAutomatiaPlayerToLowerPlayableFloor(",
		"bool transitionAutomatiaPlayerThroughPlayableFloorEndpoint(");
	EXPECT(!contains(playerFloorPlacement,
		"fallAutomatiaPlayerFollowersToLowerPlayableFloor("));
	EXPECT(contains(playerFall,
		"fallAutomatiaPlayerFollowersToLowerPlayableFloor("));
	EXPECT(contains(followerFloorTransition,
		"follower->playableFloor != sourceFloor"));
	EXPECT(contains(followerVertical, "generateCrossFloorPath("));
	EXPECT(contains(followerVertical, "GENERATE_PATH_ALLY_FOLLOW"));
	EXPECT(contains(followerVertical, "follower.monsterSetPathToLocation("));
	EXPECT(contains(followerVertical,
		"transitionAutomatiaNonPlayerEntityToPlayableFloor("));
	EXPECT(contains(followerVertical,
		"worldState.playerSharesActiveInstance(ownerPlayer)"));
	EXPECT(contains(monster,
		"updateAutomatiaFollowerVerticalNavigation("));
	EXPECT(contains(monster,
		"currentTarget == nullptr\n"
		"\t\t\t\t&& !my->followerVerticalNavigationActive"));

	// Z4D is a second generic consumer of the Z4A/B/C core. It continues only
	// an already legitimate player target, parks the legacy attack target while
	// floors differ, and rejects divergent MapInstances, stationary authored
	// NPCs, passive factions, client authority, and unreachable routes.
	EXPECT(contains(hostileVertical, "generateCrossFloorPath("));
	EXPECT(contains(hostileVertical,
		"GENERATE_PATH_TO_HUNT_MONSTER_TARGET"));
	EXPECT(contains(hostileVertical, "monster.monsterSetPathToLocation("));
	EXPECT(contains(hostileVertical,
		"transitionAutomatiaNonPlayerEntityToPlayableFloor("));
	EXPECT(contains(hostileVertical,
		"worldState.playerSharesActiveInstance(player)"));
	EXPECT(contains(hostileVertical, "monster.checkEnemy(&target, stats, targetStats)"));
	EXPECT(contains(hostileVertical, "STAT_FLAG_NPC"));
	EXPECT(contains(hostileVertical, "customDialogueID"));
	EXPECT(contains(hostileVertical, "monster.monsterAllyIndex < 0"));
	EXPECT(contains(hostileVertical, "multiplayer == CLIENT"));
	EXPECT(!contains(hostileVertical, "MINIMIMIC"));
	EXPECT(!contains(hostileVertical, "SAM_FRAMEWORK"));
	EXPECT(contains(monster,
		"updateAutomatiaHostileVerticalNavigation(*my, myReflex)"));
	EXPECT(contains(monster,
		"entity->playableFloor != my->playableFloor"));
	EXPECT(contains(monster,
		"!my->hostileVerticalNavigationActive"));
	EXPECT(contains(monster,
		"worldState.playerSharesActiveInstance(c)"));
	const std::string targetAcquisition = section(
		entitySource,
		"void Entity::monsterAcquireAttackTarget(",
		"bool Entity::monsterReleaseAttackTarget(");
	EXPECT(contains(targetAcquisition,
		"target.playableFloor != playableFloor"));
	EXPECT(contains(targetAcquisition,
		"worldState.playerSharesActiveInstance(player)"));
	const std::string monsterAttack = section(
		monster,
		"void Entity::handleMonsterAttack(",
		"bool Entity::handleMonsterSpecialAttack(");
	EXPECT(contains(monsterAttack,
		"target->playableFloor != playableFloor"));
	EXPECT(contains(game, "void translateAutomatiaWorldAttachments("));
	EXPECT(contains(game, "entity, entity.x - previousX, entity.y - previousY"));

	// Divergent .lmp transitions preserve the copied Stat, but the re-created
	// follower is clamped to the returning player's active floor/arrival area.
	const std::string followerMapTransfer = section(
		game,
		"struct TransferredFollower",
		"if ( !worldState.activate(sourceKey) )");
	EXPECT(contains(followerMapTransfer, "follower->inheritSpatialContextFrom(destinationEntity)"));
	EXPECT(contains(followerMapTransfer, "destinationEntity->playableFloor"));
	EXPECT(contains(followerMapTransfer, "playableFloorPlacementFootprintIsSafe("));
	EXPECT(contains(followerMapTransfer, "follower->x = followerX"));

	// All world-space speech/callout paths use structural world height rather
	// than a local entity Z, including custom dialogue choices.
	const std::string dialogueCoordinates = section(
		gameUi,
		"void Player::WorldUI_t::WorldTooltipDialogue_t::Dialogue_t::updateWorldCoordinates()",
		"void Player::WorldUI_t::WorldTooltipDialogue_t::Dialogue_t::rebuildCustomChoiceText()");
	EXPECT(contains(dialogueCoordinates, "mapLayerWorldZ(parentEnt->structuralMapLayer())"));
	EXPECT(contains(dialogueCoordinates, "parentEnt->worldRenderZ()"));
	EXPECT(contains(gameUi, "enemyDetails->worldZ = entity->worldRenderZ()"));
	EXPECT(contains(interfaceSource, "mapLayerWorldZ(entity->structuralMapLayer())"));
	EXPECT(contains(interfaceSource, "callout.z = entity->worldRenderZ()"));
	const std::string nametag = section(
		sprites, "void actSpriteNametag(Entity* my)", "void actSpriteWorldTooltip(Entity* my)");
	EXPECT(contains(nametag, "my->inheritSpatialContextFrom(parent)"));

	// Command-wheel point pings carry a playable floor, render at that
	// structural height, and are hidden from world/minimap views on another
	// floor. Existing 18-byte CALL packets remain accepted and derive their
	// floor from the sender when that actor is present.
	EXPECT(contains(interfaceHeader, "PlayableFloorId playableFloor"));
	EXPECT(contains(interfaceSource, "callout.z = callout.localZ + mapLayerWorldZ"));
	EXPECT(contains(interfaceSource, "static_cast<Uint16>(callout.playableFloor)"));
	EXPECT(contains(interfaceSource, "net_packet->len = 20"));
	EXPECT(contains(interfaceSource, "callout.second.playableFloor != viewingEntity->playableFloor"));
	EXPECT(contains(minimap, "callout.second.playableFloor != localPlayerEntity->playableFloor"));
	EXPECT(contains(net, "net_packet->len >= 20"));

	// Follower move-to and callout ground selection use the current player
	// entity as their floor reference. The marker itself inherits that same
	// spatial context instead of silently rendering on floor zero. Guard the
	// level-camera path as well: it must advance and terminate rather than
	// looping forever on tan(0).
	const std::string commandTargeting = section(
		playerActions,
		"static void projectCommandTargetOnPlayerFloor(",
		"/*-------------------------------------------------------------------------------");
	EXPECT(contains(commandTargeting, "floorReference.playableFloor"));
	EXPECT(contains(commandTargeting, "std::max<real_t>("));
	EXPECT(contains(commandTargeting, "step < maximumSteps"));
	EXPECT(contains(playerActions, "projectCommandTargetOnPlayerFloor(player.playernum, *my, true"));
	EXPECT(contains(playerActions, "projectCommandTargetOnPlayerFloor(PLAYER_NUM, *player->entity, true"));
	EXPECT(contains(playerActions, "FOLLOWER_TARGET_PARTICLE, 0, my"));
	EXPECT(contains(magicParticles, "spatialReference ? spatialReference : uidToEntity(uid)"));
	// Camera Z includes an authored-floor world offset. Camera-driven actions
	// must remove it before intersecting their local ground plane; otherwise an
	// upper-floor cursor resolves the distant floor-zero target.
	const std::string cameraAim = section(
		drawSource, "real_t getCameraAimLocalZ(int player)", "/*-------------------------------------------------------------------------------");
	EXPECT(contains(cameraAim, "cameras[player].z - structuralCameraOffset"));
	EXPECT(contains(cameraAim, "mapLayerWorldZ(playerEntity->structuralMapLayer())"));
	EXPECT(contains(playerActions, "real_t startZ = getCameraAimLocalZ(player) + startZOffset"));
	EXPECT(contains(playerAim, "getCameraAimLocalZ(player.playernum) - 2.5"));
	EXPECT(contains(handMagic, "startz = getCameraAimLocalZ(player) + *cvar_rangefinderStartZ"));
	return true;
}

}

int main()
{
    return testAuthoredLayerStairFloorBounds()
        && testEntityLocalZContracts()
        && testOneFloorCollisionContracts()
        && testMapFormatContracts()
        && testWorldSaveAndPlacementContracts()
        && testMinimapContracts()
        && testDivergentMapAndLateJoinContracts()
        && testPersistenceAndSpawnSourceContracts()
        && testPlayableZDataFoundationContract()
        && testZ2CRuntimeIsolationContracts()
		&& testStagedMapAmbienceOwnershipContracts()
        && testZ3FloorTransitionContracts()
        && testZ33LayerAuthoringCorrectionContracts()
		&& testStackedFollowerAndWorldSpriteContracts()
        ? 0
        : 1;
}
