#include "vr/vr_model_profile.hpp"

#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

#ifdef WINDOWS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace AutomatiaVR
{
namespace ModelProfiles
{
namespace
{
constexpr int kSchemaVersion = 1;
constexpr float kMinimumScale = .05f;
constexpr float kMaximumScale = 4.f;
constexpr float kMaximumPositionMeters = 10.f;
constexpr float kMaximumRotationDegrees = 36000.f;

bool finiteBounded(const float value, const float maximum)
{
    return std::isfinite(value) && std::fabs(value) <= maximum;
}

bool readVec3(const rapidjson::Value& object, const char* name,
    std::array<float, 3>& destination)
{
    if (!object.IsObject() || !object.HasMember(name)
        || !object[name].IsArray() || object[name].Size() != 3)
    {
        return false;
    }
    const auto& value = object[name];
    for (rapidjson::SizeType index = 0; index < 3; ++index)
    {
        if (!value[index].IsNumber()) return false;
        const double component = value[index].GetDouble();
        if (!std::isfinite(component)
            || std::fabs(component) > std::numeric_limits<float>::max())
        {
            return false;
        }
        destination[index] = static_cast<float>(component);
    }
    return true;
}

bool applyTransform(const rapidjson::Value& value,
    ItemPoses::Transform& destination)
{
    if (!value.IsObject()) return false;
    std::array<float, 3> components{};
    if (readVec3(value, "position_meters", components))
        destination.positionMeters = components;
    if (readVec3(value, "rotation_degrees", components))
        destination.rotationDegrees = components;
    if (readVec3(value, "focal", components)) destination.focal = components;
    if (readVec3(value, "model_forward", components)) destination.modelForward = components;
    if (readVec3(value, "model_up", components)) destination.modelUp = components;
    if (readVec3(value, "grip_point", components))
    {
        destination.gripPoint = components;
        destination.useGripPoint = true;
    }
    if (value.HasMember("scale"))
    {
        if (!value["scale"].IsNumber()) return false;
        const double scale = value["scale"].GetDouble();
        if (!std::isfinite(scale)) return false;
        destination.scale = static_cast<float>(scale);
    }
    return validTransform(destination);
}

rapidjson::Value vec3(const std::array<float, 3>& value,
    rapidjson::Document::AllocatorType& allocator)
{
    rapidjson::Value result(rapidjson::kArrayType);
    for (const float component : value) result.PushBack(component, allocator);
    return result;
}

void setOrAdd(rapidjson::Value& object, const char* name,
    rapidjson::Value&& value, rapidjson::Document::AllocatorType& allocator)
{
    const auto member = object.FindMember(name);
    if (member == object.MemberEnd())
        object.AddMember(rapidjson::Value(name, allocator), std::move(value), allocator);
    else
        member->value = std::move(value);
}

void writeTransform(rapidjson::Value& object,
    const ItemPoses::Transform& transform,
    rapidjson::Document::AllocatorType& allocator)
{
    setOrAdd(object, "position_meters", vec3(transform.positionMeters, allocator), allocator);
    setOrAdd(object, "rotation_degrees", vec3(transform.rotationDegrees, allocator), allocator);
    setOrAdd(object, "scale", rapidjson::Value(transform.scale), allocator);
    if (transform.useGripPoint)
        setOrAdd(object, "grip_point", vec3(transform.gripPoint, allocator), allocator);
}

rapidjson::Value& objectMember(rapidjson::Value& parent, const char* name,
    rapidjson::Document::AllocatorType& allocator)
{
    auto member = parent.FindMember(name);
    if (member == parent.MemberEnd())
    {
        parent.AddMember(rapidjson::Value(name, allocator),
            rapidjson::Value(rapidjson::kObjectType), allocator);
        member = parent.FindMember(name);
    }
    else if (!member->value.IsObject())
    {
        member->value.SetObject();
    }
    return member->value;
}

std::string temporaryPathFor(const std::string& path)
{
    return path + ".tmp";
}
}

bool normalizeModelIdentity(const std::string& input, std::string& output)
{
    output.clear();
    if (input.empty() || input.size() > 1024) return false;
    std::string normalized = input;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    while (normalized.rfind("./", 0) == 0) normalized.erase(0, 2);
    if (normalized.empty() || normalized.front() == '/'
        || normalized.find(':') != std::string::npos)
    {
        return false;
    }
    std::filesystem::path path(normalized);
    std::filesystem::path clean;
    for (const auto& part : path)
    {
        const std::string component = part.string();
        if (component.empty() || component == ".") continue;
        if (component == "..") return false;
        clean /= part;
    }
    output = clean.generic_string();
    if (output.empty() || output.size() < 4) return false;
    std::string suffix = output.substr(output.size() - 4);
    std::transform(suffix.begin(), suffix.end(), suffix.begin(),
        [](const unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return suffix == ".vox";
}

bool validTransform(const ItemPoses::Transform& transform)
{
    for (const float value : transform.positionMeters)
        if (!finiteBounded(value, kMaximumPositionMeters)) return false;
    for (const float value : transform.rotationDegrees)
        if (!finiteBounded(value, kMaximumRotationDegrees)) return false;
    if (!std::isfinite(transform.scale)
        || transform.scale < kMinimumScale || transform.scale > kMaximumScale)
    {
        return false;
    }
    return true;
}

bool sameTransform(const ItemPoses::Transform& left,
    const ItemPoses::Transform& right, const float epsilon)
{
    for (int axis = 0; axis < 3; ++axis)
    {
        if (std::fabs(left.positionMeters[axis] - right.positionMeters[axis]) > epsilon
            || std::fabs(left.rotationDegrees[axis] - right.rotationDegrees[axis]) > epsilon)
        {
            return false;
        }
    }
    return std::fabs(left.scale - right.scale) <= epsilon;
}

ItemPoses::Transform neutralTransform()
{
    ItemPoses::Transform result{};
    result.scale = 1.f;
    return result;
}

void resetPosition(ItemPoses::Transform& transform)
{
    transform.positionMeters = {};
}

void resetRotation(ItemPoses::Transform& transform)
{
    transform.rotationDegrees = {};
}

void resetScale(ItemPoses::Transform& transform)
{
    transform.scale = 1.f;
}

void resetAll(ItemPoses::Transform& transform)
{
    resetPosition(transform);
    resetRotation(transform);
    resetScale(transform);
}

Document::Document()
{
    reset();
}

void Document::reset()
{
    root.SetObject();
    auto& allocator = root.GetAllocator();
    root.AddMember("schema_version", kSchemaVersion, allocator);
    root.AddMember("models", rapidjson::Value(rapidjson::kObjectType), allocator);
}

bool Document::loadText(const std::string& text, std::string& error)
{
    if (text.empty())
    {
        reset();
        error.clear();
        return true;
    }
    rapidjson::Document parsed;
    parsed.Parse(text.data(), text.size());
    if (parsed.HasParseError() || !parsed.IsObject())
    {
        error = "VR held-model JSON is malformed.";
        return false;
    }
    if (!parsed.HasMember("schema_version") || !parsed["schema_version"].IsInt()
        || parsed["schema_version"].GetInt() < 1)
    {
        error = "VR held-model JSON requires schema_version 1 or newer.";
        return false;
    }
    if (parsed.HasMember("models") && !parsed["models"].IsObject())
    {
        error = "VR held-model JSON 'models' must be an object.";
        return false;
    }
    root.Swap(parsed);
    if (!root.HasMember("models"))
        root.AddMember("models", rapidjson::Value(rapidjson::kObjectType), root.GetAllocator());
    error.clear();
    return true;
}

bool Document::loadFile(const std::string& path, std::string& error)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        if (!std::filesystem::exists(path))
        {
            reset();
            error.clear();
            return true;
        }
        error = "Could not open existing VR held-model JSON.";
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(input)),
        std::istreambuf_iterator<char>());
    return loadText(text, error);
}

std::string Document::serialize() const
{
    rapidjson::StringBuffer buffer;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
    writer.SetIndent(' ', 2);
    root.Accept(writer);
    return { buffer.GetString(), buffer.GetSize() };
}

bool Document::profile(const std::string& modelIdentity,
    const std::string& profileName, const Hand hand,
    ItemPoses::Transform& transform) const
{
    std::string identity;
    if (!normalizeModelIdentity(modelIdentity, identity)
        || !root.HasMember("models") || !root["models"].IsObject()) return false;
    const auto model = root["models"].FindMember(identity.c_str());
    if (model == root["models"].MemberEnd() || !model->value.IsObject()
        || !model->value.HasMember("profiles") || !model->value["profiles"].IsObject())
    {
        return false;
    }
    const auto profile = model->value["profiles"].FindMember(profileName.c_str());
    if (profile == model->value["profiles"].MemberEnd() || !profile->value.IsObject())
        return false;
    ItemPoses::Transform resolved{};
    resolved.scale = 1.f;
    if (!applyTransform(profile->value, resolved)) return false;
    if (hand != Hand::Generic)
    {
        const char* handName = hand == Hand::Left ? "left" : "right";
        if (profile->value.HasMember(handName)
            && !applyTransform(profile->value[handName], resolved)) return false;
    }
    transform = resolved;
    return true;
}

bool Document::updateProfile(const std::string& modelIdentity,
    const std::string& profileName, const Hand hand,
    const ItemPoses::Transform& transform, std::string& error)
{
    std::string identity;
    if (!normalizeModelIdentity(modelIdentity, identity))
    {
        error = "Model identity must be a mod-relative .vox path.";
        return false;
    }
    if (profileName.empty() || profileName.size() > 128)
    {
        error = "Profile name is invalid.";
        return false;
    }
    if (!validTransform(transform))
    {
        error = "Transform contains non-finite or out-of-range values.";
        return false;
    }
    auto& allocator = root.GetAllocator();
    auto& modelsObject = objectMember(root, "models", allocator);
    auto modelMember = modelsObject.FindMember(identity.c_str());
    if (modelMember == modelsObject.MemberEnd())
    {
        rapidjson::Value key(identity.c_str(), allocator);
        rapidjson::Value model(rapidjson::kObjectType);
        model.AddMember("model", rapidjson::Value(identity.c_str(), allocator), allocator);
        model.AddMember("profiles", rapidjson::Value(rapidjson::kObjectType), allocator);
        modelsObject.AddMember(std::move(key), std::move(model), allocator);
        modelMember = modelsObject.FindMember(identity.c_str());
    }
    auto& profiles = objectMember(modelMember->value, "profiles", allocator);
    auto profileMember = profiles.FindMember(profileName.c_str());
    if (profileMember == profiles.MemberEnd())
    {
        profiles.AddMember(rapidjson::Value(profileName.c_str(), allocator),
            rapidjson::Value(rapidjson::kObjectType), allocator);
        profileMember = profiles.FindMember(profileName.c_str());
    }
    else if (!profileMember->value.IsObject())
    {
        profileMember->value.SetObject();
    }
    rapidjson::Value* destination = &profileMember->value;
    if (hand != Hand::Generic)
    {
        destination = &objectMember(profileMember->value,
            hand == Hand::Left ? "left" : "right", allocator);
    }
    writeTransform(*destination, transform, allocator);
    error.clear();
    return true;
}

SaveResult Document::saveAtomic(const std::string& path,
    const bool targetWritable, std::string& error) const
{
    if (!targetWritable)
    {
        error = "The selected mod is read-only; export the profile instead.";
        return SaveResult::ExportRequired;
    }
    const std::string contents = serialize();
    rapidjson::Document validation;
    validation.Parse(contents.data(), contents.size());
    if (validation.HasParseError() || !validation.IsObject())
    {
        error = "Serialized VR held-model JSON failed validation.";
        return SaveResult::Error;
    }
    std::error_code filesystemError;
    const std::filesystem::path destination(path);
    std::filesystem::create_directories(destination.parent_path(), filesystemError);
    if (filesystemError)
    {
        error = "Could not create the VR profile directory.";
        return SaveResult::ExportRequired;
    }
    const std::string temporary = temporaryPathFor(path);
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output)
        {
            error = "Could not write beside the selected mod; export is required.";
            return SaveResult::ExportRequired;
        }
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.flush();
        if (!output)
        {
            output.close();
            std::filesystem::remove(temporary, filesystemError);
            error = "Writing the temporary VR profile failed.";
            return SaveResult::Error;
        }
    }
    {
        std::ifstream input(temporary, std::ios::binary);
        const std::string staged((std::istreambuf_iterator<char>(input)),
            std::istreambuf_iterator<char>());
        rapidjson::Document stagedValidation;
        stagedValidation.Parse(staged.data(), staged.size());
        if (!input || stagedValidation.HasParseError() || !stagedValidation.IsObject())
        {
            input.close();
            std::filesystem::remove(temporary, filesystemError);
            error = "The temporary VR profile failed read-back validation.";
            return SaveResult::Error;
        }
    }
#ifdef WINDOWS
    if (!MoveFileExA(temporary.c_str(), path.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        std::filesystem::remove(temporary, filesystemError);
        error = "Could not atomically replace the VR profile JSON.";
        return SaveResult::Error;
    }
#else
    if (std::rename(temporary.c_str(), path.c_str()) != 0)
    {
        std::filesystem::remove(temporary, filesystemError);
        error = "Could not atomically replace the VR profile JSON.";
        return SaveResult::Error;
    }
#endif
    error.clear();
    return SaveResult::Saved;
}
}
}
