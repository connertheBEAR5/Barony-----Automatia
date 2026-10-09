#include "vr/vr_model_profile.hpp"

#include <rapidjson/document.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>

namespace
{
constexpr float kEpsilon = .0001f;

void require(const bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "vr_model_profile_tests: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool near(const float left, const float right)
{
    return std::fabs(left - right) <= kEpsilon;
}

void requireTransform(const AutomatiaVR::ItemPoses::Transform& value,
    const std::array<float, 3>& position,
    const std::array<float, 3>& rotation, const float scale)
{
    for (int axis = 0; axis < 3; ++axis)
    {
        require(near(value.positionMeters[axis], position[axis]),
            "position did not round-trip");
        require(near(value.rotationDegrees[axis], rotation[axis]),
            "rotation did not round-trip");
    }
    require(near(value.scale, scale), "scale did not round-trip");
}
}

int main()
{
    using namespace AutomatiaVR;
    using namespace AutomatiaVR::ModelProfiles;

    std::string error;
    std::string identity;
    require(normalizeModelIdentity("models\\weapons\\SWORD.VOX", identity)
            && identity == "models/weapons/SWORD.VOX",
        "portable identities normalize separators and accept case-insensitive .vox");
    require(!normalizeModelIdentity("C:/mods/sword.vox", identity),
        "absolute drive paths must be rejected");
    require(!normalizeModelIdentity("../sword.vox", identity),
        "parent traversal must be rejected");
    require(!normalizeModelIdentity("models/sword.png", identity),
        "non-voxel identities must be rejected");

    Document malformed;
    require(!malformed.loadText("{", error), "malformed JSON must be rejected");
    require(!malformed.loadText("{\"models\":{}}", error),
        "missing schema version must be rejected");
    require(!malformed.loadText("{\"schema_version\":1,\"models\":[]}", error),
        "non-object model table must be rejected");

    Document document;
    const char* existing = R"json({
      "schema_version": 7,
      "future_top_level": { "keep": true },
      "models": {
        "models/weapons/sword.vox": {
          "model": "models/weapons/sword.vox",
          "future_model_field": 42,
          "profiles": {
            "default": {
              "position_meters": [0.01, 0.02, -0.03],
              "rotation_degrees": [1.0, 2.0, 3.0],
              "scale": 1.1,
              "future_profile_field": "preserve",
              "left": {
                "position_meters": [-0.04, 0.05, 0.06],
                "future_hand_field": 99
              }
            },
            "future_profile": { "future": true }
          }
        }
      }
    })json";
    require(document.loadText(existing, error), "future schema JSON should load");

    ItemPoses::Transform generic{};
    generic.scale = 1.f;
    require(document.profile("models/weapons/sword.vox", "default",
        Hand::Generic, generic), "generic profile should resolve");
    requireTransform(generic, { .01f, .02f, -.03f }, { 1.f, 2.f, 3.f }, 1.1f);

    ItemPoses::Transform left{};
    left.scale = 1.f;
    require(document.profile("models/weapons/sword.vox", "default",
        Hand::Left, left), "left profile should resolve");
    requireTransform(left, { -.04f, .05f, .06f }, { 1.f, 2.f, 3.f }, 1.1f);

    ItemPoses::Transform right{};
    right.positionMeters = { .125f, -.25f, .375f };
    right.rotationDegrees = { 15.f, -30.f, 45.f };
    right.scale = .85f;
    require(document.updateProfile("models/weapons/sword.vox", "default",
        Hand::Right, right, error), "right profile should update");
    ItemPoses::Transform resolvedRight{};
    resolvedRight.scale = 1.f;
    require(document.profile("models/weapons/sword.vox", "default",
        Hand::Right, resolvedRight), "right profile should resolve");
    requireTransform(resolvedRight, right.positionMeters,
        right.rotationDegrees, right.scale);

    const std::string serialized = document.serialize();
    rapidjson::Document parsed;
    parsed.Parse(serialized.data(), serialized.size());
    require(!parsed.HasParseError() && parsed.IsObject(),
        "serialized profile must be valid JSON");
    require(parsed["schema_version"].GetInt() == 7,
        "future schema version must be preserved");
    require(parsed.HasMember("future_top_level")
            && parsed["future_top_level"]["keep"].GetBool(),
        "unknown top-level fields must be preserved");
    const auto& savedModel = parsed["models"]["models/weapons/sword.vox"];
    require(savedModel["future_model_field"].GetInt() == 42,
        "unknown model fields must be preserved");
    const auto& savedProfile = savedModel["profiles"]["default"];
    require(std::string(savedProfile["future_profile_field"].GetString()) == "preserve",
        "unknown profile fields must be preserved");
    require(savedProfile["left"]["future_hand_field"].GetInt() == 99,
        "unknown hand fields must be preserved");
    require(savedModel["profiles"].HasMember("future_profile"),
        "unrelated profiles must be preserved");

    ItemPoses::Transform invalid = right;
    invalid.positionMeters[0] = std::numeric_limits<float>::quiet_NaN();
    require(!validTransform(invalid), "NaN position must be rejected");
    invalid = right;
    invalid.rotationDegrees[1] = std::numeric_limits<float>::infinity();
    require(!validTransform(invalid), "infinite rotation must be rejected");
    invalid = right;
    invalid.scale = .049f;
    require(!validTransform(invalid), "too-small scale must be rejected");
    invalid.scale = 4.01f;
    require(!validTransform(invalid), "too-large scale must be rejected");
    require(validTransform(right), "representative authored transform must be valid");

    require(sameTransform(right, right), "unchanged transform must not be dirty");
    auto dirty = right;
    dirty.rotationDegrees[2] += .5f;
    require(!sameTransform(right, dirty), "rotation edit must become dirty");
    dirty = right;
    resetAll(dirty);
    requireTransform(dirty, {}, {}, 1.f);
    require(sameTransform(dirty, neutralTransform()),
        "reset-all must produce the production neutral transform");

    require(document.saveAtomic("ignored.json", false, error)
            == SaveResult::ExportRequired,
        "read-only mods must require export without writing");

    const auto tempRoot = std::filesystem::temp_directory_path()
        / ("barony_vr_model_profile_" + std::to_string(std::rand()));
    const auto output = tempRoot / "vr" / "held_models.json";
    require(document.saveAtomic(output.string(), true, error) == SaveResult::Saved,
        "writable profile must save atomically");
    require(std::filesystem::exists(output), "atomic save must create destination");
    require(!std::filesystem::exists(output.string() + ".tmp"),
        "atomic save must not leave its temporary file behind");
    Document reloaded;
    require(reloaded.loadFile(output.string(), error), "saved profile must reload");
    ItemPoses::Transform diskRight{};
    diskRight.scale = 1.f;
    require(reloaded.profile("models/weapons/sword.vox", "default",
        Hand::Right, diskRight), "saved right-hand profile must resolve");
    requireTransform(diskRight, right.positionMeters,
        right.rotationDegrees, right.scale);
    require(reloaded.serialize().find("future_top_level") != std::string::npos,
        "atomic save must preserve unknown fields on disk");
    std::error_code removeError;
    std::filesystem::remove_all(tempRoot, removeError);
    require(!removeError, "test-owned temporary profile directory must clean up");

    return EXIT_SUCCESS;
}
