#include "vr/vr_item_pose.hpp"
#include "vr/vr_model_profile.hpp"

#if defined(AUTOMATIA_OPENXR)

#include "files.hpp"
#include "game.hpp"

#include <physfs.h>
#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace AutomatiaVR
{
namespace ItemPoses
{
namespace
{
constexpr const char* kConfigurationPath = "vr_hand_items.json";
constexpr const char* kAuthoredModelsPath = "vr/held_models.json";
constexpr const char* kModelListPath = "models/models.txt";
constexpr std::size_t kMaximumConfigurationBytes = 1024 * 1024;
constexpr std::size_t kMaximumAuthoredModelsBytes = 4 * 1024 * 1024;

struct Patch
{
    Transform value{};
    bool position = false;
    bool rotation = false;
    bool focal = false;
    bool modelForward = false;
    bool modelUp = false;
    bool gripPoint = false;
    bool scale = false;
};

struct Entry
{
    Patch common{};
    Patch left{};
    Patch right{};
};

struct Database
{
    std::array<Transform, 2> bare{};
    std::array<Transform, 2> equipped{};
    std::unordered_map<int, Entry> categories;
    std::unordered_map<int, Entry> models;
    std::unordered_map<int, Entry> authoredModels;
    std::unordered_map<int, Entry> items;
    struct Profile
    {
        Entry bare{};
        Entry equipped{};
        std::unordered_map<int, Entry> categories;
        std::unordered_map<int, Entry> models;
        std::unordered_map<int, Entry> items;
    };
    std::unordered_map<std::string, Profile> profiles;
    std::string source;
    unsigned int nextSourceCheck = 0;
    bool initialized = false;
};

Database database;

bool readVec3(const rapidjson::Value& object, const char* name,
    std::array<float, 3>& output)
{
    if (!object.HasMember(name)) return false;
    const auto& value = object[name];
    if (!value.IsArray() || value.Size() != 3) return false;
    for (rapidjson::SizeType index = 0; index < 3; ++index)
    {
        if (!value[index].IsNumber()) return false;
        const double component = value[index].GetDouble();
        if (!std::isfinite(component)
            || std::abs(component) > std::numeric_limits<float>::max())
        {
            return false;
        }
        output[index] = static_cast<float>(component);
    }
    return true;
}

Patch readPatch(const rapidjson::Value& value)
{
    Patch patch{};
    if (!value.IsObject()) return patch;
    patch.position = readVec3(value, "position_meters", patch.value.positionMeters);
    patch.rotation = readVec3(value, "rotation_degrees", patch.value.rotationDegrees);
    patch.focal = readVec3(value, "focal", patch.value.focal);
    patch.modelForward = readVec3(value, "model_forward", patch.value.modelForward);
    patch.modelUp = readVec3(value, "model_up", patch.value.modelUp);
    patch.gripPoint = readVec3(value, "grip_point", patch.value.gripPoint);
    if (patch.gripPoint)
    {
        for (float& component : patch.value.gripPoint)
        {
            component = std::max(0.f, std::min(1.f, component));
        }
        patch.value.useGripPoint = true;
    }
    if (value.HasMember("scale") && value["scale"].IsNumber())
    {
        const double configuredScale = value["scale"].GetDouble();
        if (std::isfinite(configuredScale))
        {
            patch.value.scale = std::max(.05f,
                std::min(4.f, static_cast<float>(configuredScale)));
            patch.scale = true;
        }
    }
    return patch;
}

Entry readEntry(const rapidjson::Value& value)
{
    Entry entry{};
    if (!value.IsObject()) return entry;
    entry.common = readPatch(value);
    if (value.HasMember("left")) entry.left = readPatch(value["left"]);
    if (value.HasMember("right")) entry.right = readPatch(value["right"]);
    return entry;
}

void apply(Transform& destination, const Patch& patch)
{
    if (patch.position) destination.positionMeters = patch.value.positionMeters;
    if (patch.rotation) destination.rotationDegrees = patch.value.rotationDegrees;
    if (patch.focal) destination.focal = patch.value.focal;
    if (patch.modelForward) destination.modelForward = patch.value.modelForward;
    if (patch.modelUp) destination.modelUp = patch.value.modelUp;
    if (patch.gripPoint)
    {
        destination.gripPoint = patch.value.gripPoint;
        destination.useGripPoint = true;
    }
    if (patch.scale) destination.scale = patch.value.scale;
}

void apply(Transform& destination, const Entry& entry, bool rightHand)
{
    apply(destination, entry.common);
    apply(destination, rightHand ? entry.right : entry.left);
}

bool integerKey(const char* text, int& result)
{
    if (!text || !*text) return false;
    errno = 0;
    char* end = nullptr;
    const long parsed = std::strtol(text, &end, 10);
    if (errno || !end || *end != '\0' || parsed < 0 || parsed > 0x7fffffffL)
    {
        return false;
    }
    result = static_cast<int>(parsed);
    return true;
}

void readTable(const rapidjson::Value& root, const char* name,
    std::unordered_map<int, Entry>& destination)
{
    if (!root.HasMember(name) || !root[name].IsObject()) return;
    for (auto member = root[name].MemberBegin(); member != root[name].MemberEnd(); ++member)
    {
        int key = -1;
        if (integerKey(member->name.GetString(), key) && member->value.IsObject())
        {
            destination[key] = readEntry(member->value);
        }
    }
}

void resetDefaults()
{
    database.bare = {};
    database.equipped = {};
    // First-person voxel models were authored for a flat viewmodel. The
    // tracked-controller presentation needs a smaller physical object. Keep
    // the generic grip neutral: long weapons need a high-Z handle anchor, but
    // applying that anchor to shields, books, bows and tools makes those
    // objects orbit around an unrelated edge. vr_hand_items.json supplies
    // model-specific handle anchors for the lengthwise weapon models.
    for (int hand = 0; hand < 2; ++hand)
    {
        database.bare[hand].scale = .85f;
        database.bare[hand].positionMeters = { 0.f, 0.f, -.015f };
        database.bare[hand].focal = { 0.f, 0.f, -1.5f };
        database.equipped[hand].scale = .78f;
        database.equipped[hand].positionMeters = { 0.f, 0.f, 0.f };
        database.equipped[hand].focal = { 0.f, 0.f, 0.f };
        database.equipped[hand].gripPoint = { .5f, .5f, .5f };
        database.equipped[hand].useGripPoint = true;
        // First-person weapons run from their usable end at low voxel Z to the
        // handle at high voxel Z. OpenXR defines grip -Z along the tube formed
        // by the curled fingers, from little finger toward thumb, so a weapon
        // held naturally extends from its handle along grip -Z.
        database.equipped[hand].modelForward = { 0.f, 0.f, -1.f };
        database.equipped[hand].modelUp = { 0.f, 1.f, 0.f };
    }
    database.categories.clear();
    database.models.clear();
    database.authoredModels.clear();
    database.items.clear();
    database.profiles.clear();
}

void readProfile(const rapidjson::Value& value, Database::Profile& profile)
{
    if (!value.IsObject()) return;
    if (value.HasMember("defaults") && value["defaults"].IsObject())
    {
        const auto& defaults = value["defaults"];
        if (defaults.HasMember("bare_hand"))
            profile.bare = readEntry(defaults["bare_hand"]);
        if (defaults.HasMember("equipped_item"))
            profile.equipped = readEntry(defaults["equipped_item"]);
    }
    readTable(value, "categories", profile.categories);
    readTable(value, "models", profile.models);
    readTable(value, "items", profile.items);
}

std::string sourceFor(const char* path)
{
    const char* real = PHYSFS_getRealDir(path);
    if (!real) return {};
    PHYSFS_Stat stat{};
    if (!PHYSFS_stat(path, &stat)) return std::string(real);
    // Include metadata, not only the mount path, so artists can tune the
    // installed JSON while the game is running and see it reload next second.
    return std::string(real) + "|" + std::to_string(stat.modtime)
        + "|" + std::to_string(stat.filesize);
}

std::string configurationSource()
{
    return sourceFor(kConfigurationPath) + ";" + sourceFor(kAuthoredModelsPath)
        + ";" + sourceFor(kModelListPath);
}

bool readVirtualText(const char* path, const std::size_t maximumBytes,
    std::string& text)
{
    text.clear();
    PHYSFS_File* file = PHYSFS_openRead(path);
    if (!file) return false;
    const PHYSFS_sint64 length = PHYSFS_fileLength(file);
    if (length <= 0 || static_cast<PHYSFS_uint64>(length) > maximumBytes)
    {
        PHYSFS_close(file);
        return false;
    }
    text.resize(static_cast<std::size_t>(length));
    const bool complete = PHYSFS_readBytes(file, text.data(), length) == length;
    PHYSFS_close(file);
    if (!complete) text.clear();
    return complete;
}

std::string comparableModelIdentity(const std::string& input)
{
    std::string identity;
    if (!ModelProfiles::normalizeModelIdentity(input, identity)) return {};
#ifdef WINDOWS
    std::transform(identity.begin(), identity.end(), identity.begin(),
        [](const unsigned char value) { return static_cast<char>(std::tolower(value)); });
#endif
    return identity;
}

void loadAuthoredModels()
{
    std::string modelList;
    std::string authoredText;
    if (!readVirtualText(kAuthoredModelsPath, kMaximumAuthoredModelsBytes, authoredText))
        return;
    if (!readVirtualText(kModelListPath, kMaximumConfigurationBytes, modelList))
    {
        printlog("[AUTOMATIA VR] Ignoring %s because %s could not be read.",
            kAuthoredModelsPath, kModelListPath);
        return;
    }

    std::unordered_map<std::string, int> modelIds;
    std::istringstream lines(modelList);
    std::string line;
    int model = 0;
    while (std::getline(lines, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string identity = comparableModelIdentity(line);
        if (!identity.empty()) modelIds[identity] = model;
        ++model;
    }

    rapidjson::Document document;
    document.Parse(authoredText.data(), authoredText.size());
    if (document.HasParseError() || !document.IsObject()
        || !document.HasMember("schema_version")
        || !document["schema_version"].IsInt()
        || document["schema_version"].GetInt() < 1
        || !document.HasMember("models") || !document["models"].IsObject())
    {
        printlog("[AUTOMATIA VR] Ignoring invalid %s.", kAuthoredModelsPath);
        return;
    }

    for (auto member = document["models"].MemberBegin();
        member != document["models"].MemberEnd(); ++member)
    {
        const std::string identity = comparableModelIdentity(member->name.GetString());
        const auto modelId = modelIds.find(identity);
        if (identity.empty() || modelId == modelIds.end() || !member->value.IsObject()
            || !member->value.HasMember("profiles")
            || !member->value["profiles"].IsObject()) continue;
        const auto profile = member->value["profiles"].FindMember("default");
        if (profile == member->value["profiles"].MemberEnd()
            || !profile->value.IsObject()) continue;
        database.authoredModels[modelId->second] = readEntry(profile->value);
    }
    printlog("[AUTOMATIA VR] Loaded %zu model alignment profile(s) from %s.",
        database.authoredModels.size(), kAuthoredModelsPath);
}

void load()
{
    resetDefaults();
    File* file = openDataFile(kConfigurationPath, "rb");
    if (!file)
    {
        printlog("[AUTOMATIA VR] Hand-item pose config not found; using built-in defaults.");
        loadAuthoredModels();
        return;
    }
    const std::size_t bytes = file->size();
    if (bytes == 0 || bytes > kMaximumConfigurationBytes)
    {
        FileIO::close(file);
        printlog("[AUTOMATIA VR] Ignoring invalid hand-item pose config size: %zu bytes.", bytes);
        loadAuthoredModels();
        return;
    }
    std::vector<char> buffer(bytes + 1, '\0');
    const std::size_t read = file->read(buffer.data(), 1, bytes);
    FileIO::close(file);
    if (read != bytes)
    {
        printlog("[AUTOMATIA VR] Unable to read all of %s; using built-in hand poses.",
            kConfigurationPath);
        loadAuthoredModels();
        return;
    }
    rapidjson::Document document;
    document.Parse(buffer.data(), bytes);
    if (document.HasParseError() || !document.IsObject()
        || !document.HasMember("version") || !document["version"].IsInt()
        || (document["version"].GetInt() != 1
            && document["version"].GetInt() != 2
            && document["version"].GetInt() != 3))
    {
        printlog("[AUTOMATIA VR] Invalid %s (schema version 1, 2 or 3 required, parse offset %zu); using built-in hand poses.",
            kConfigurationPath, static_cast<std::size_t>(document.GetErrorOffset()));
        loadAuthoredModels();
        return;
    }
    if (document.HasMember("defaults") && document["defaults"].IsObject())
    {
        const auto& defaults = document["defaults"];
        if (defaults.HasMember("bare_hand"))
        {
            const auto entry = readEntry(defaults["bare_hand"]);
            apply(database.bare[0], entry, false);
            apply(database.bare[1], entry, true);
        }
        if (defaults.HasMember("equipped_item"))
        {
            const auto entry = readEntry(defaults["equipped_item"]);
            apply(database.equipped[0], entry, false);
            apply(database.equipped[1], entry, true);
        }
    }
    readTable(document, "categories", database.categories);
    readTable(document, "models", database.models);
    readTable(document, "items", database.items);
    if (document.HasMember("interaction_profiles")
        && document["interaction_profiles"].IsObject())
    {
        const auto& profiles = document["interaction_profiles"];
        for (auto member = profiles.MemberBegin(); member != profiles.MemberEnd(); ++member)
        {
            if (member->value.IsObject())
                readProfile(member->value, database.profiles[member->name.GetString()]);
        }
    }
    loadAuthoredModels();
    printlog("[AUTOMATIA VR] Loaded hand-item poses from %s (%zu item, %zu model, %zu category, %zu controller-profile overrides).",
        kConfigurationPath, database.items.size(), database.models.size(),
        database.categories.size(), database.profiles.size());
}
}

void updateConfiguration()
{
    // `ticks` is process-global and can rewind when a session returns to the
    // title map, so also check the less-than case.
    if (database.initialized && ticks < database.nextSourceCheck
        && database.nextSourceCheck - ticks <= TICKS_PER_SECOND * 2)
    {
        return;
    }
    database.nextSourceCheck = ticks + TICKS_PER_SECOND;
    const std::string source = configurationSource();
    if (!database.initialized || source != database.source)
    {
        database.initialized = true;
        database.source = source;
        load();
    }
}

Transform resolve(bool equipped, int itemType, int category, int model,
    bool rightHand, const char* interactionProfile)
{
    updateConfiguration();
    Transform result = equipped ? database.equipped[rightHand ? 1 : 0]
        : database.bare[rightHand ? 1 : 0];
    auto applyFound = [&](const std::unordered_map<int, Entry>& table, int key)
    {
        const auto found = table.find(key);
        if (found != table.end()) apply(result, found->second, rightHand);
    };
    if (equipped)
    {
        applyFound(database.categories, category);
        applyFound(database.models, model);
        applyFound(database.authoredModels, model);
        applyFound(database.items, itemType);
    }
    else
    {
        applyFound(database.models, model);
    }
    if (interactionProfile && *interactionProfile)
    {
        const auto profile = database.profiles.find(interactionProfile);
        if (profile != database.profiles.end())
        {
            const auto& layer = profile->second;
            apply(result, equipped ? layer.equipped : layer.bare, rightHand);
            auto applyProfile = [&](const std::unordered_map<int, Entry>& table, int key)
            {
                const auto found = table.find(key);
                if (found != table.end()) apply(result, found->second, rightHand);
            };
            if (equipped)
            {
                applyProfile(layer.categories, category);
                applyProfile(layer.models, model);
                applyProfile(layer.items, itemType);
            }
            else
            {
                applyProfile(layer.models, model);
            }
        }
    }
    return result;
}
}
}

#endif
