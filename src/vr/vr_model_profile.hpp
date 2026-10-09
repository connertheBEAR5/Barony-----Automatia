#pragma once

#include "vr/vr_item_pose.hpp"

#include <rapidjson/document.h>

#include <string>

namespace AutomatiaVR
{
namespace ModelProfiles
{
enum class Hand
{
    Generic,
    Left,
    Right
};

enum class SaveResult
{
    Saved,
    ExportRequired,
    Error
};

// Portable model identities are always slash-normalized paths inside the
// selected mod. Absolute paths and parent traversal are deliberately rejected.
bool normalizeModelIdentity(const std::string& input, std::string& output);
bool validTransform(const ItemPoses::Transform& transform);
bool sameTransform(const ItemPoses::Transform& left,
    const ItemPoses::Transform& right, float epsilon = .00001f);
ItemPoses::Transform neutralTransform();
void resetPosition(ItemPoses::Transform& transform);
void resetRotation(ItemPoses::Transform& transform);
void resetScale(ItemPoses::Transform& transform);
void resetAll(ItemPoses::Transform& transform);

class Document
{
public:
    Document();

    bool loadText(const std::string& text, std::string& error);
    bool loadFile(const std::string& path, std::string& error);
    std::string serialize() const;

    bool profile(const std::string& modelIdentity, const std::string& profileName,
        Hand hand, ItemPoses::Transform& transform) const;
    bool updateProfile(const std::string& modelIdentity,
        const std::string& profileName, Hand hand,
        const ItemPoses::Transform& transform, std::string& error);

    SaveResult saveAtomic(const std::string& path, bool targetWritable,
        std::string& error) const;

private:
    rapidjson::Document root;
    void reset();
};
}
}
