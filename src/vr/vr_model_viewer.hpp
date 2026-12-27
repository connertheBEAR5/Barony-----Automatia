#pragma once

#include "main.hpp"
#include "vr/vr_item_pose.hpp"

#include <string>
#include <vector>

#if defined(AUTOMATIA_OPENXR)
#include <openxr/openxr.h>
#endif

struct polymodel_t;
struct voxel_t;

namespace AutomatiaVR
{
namespace ModelViewer
{
enum class Step
{
    Fine,
    Normal,
    Coarse
};

struct BrowserEntry
{
    std::string name;
    std::string relativePath;
    bool directory = false;
};

bool open(const std::string& modRoot, const std::string& modName,
    std::string& error, const std::string& profilePathOverride = {});
void close(bool discardChanges = false);
bool isOpen();
bool dirty();
bool hasModel();
bool attached();
bool attachedToRightHand();
const std::string& modName();
const std::string& modelIdentity();
const std::string& browserDirectory();
const std::vector<BrowserEntry>& browserEntries();
const std::string& status();
bool writableMod();

bool enterDirectory(const std::string& relativePath, std::string& error);
bool browserUp(std::string& error);
bool selectModel(const std::string& relativePath, std::string& error);
bool reloadModel(std::string& error);
void attach(bool rightHand);
void detach();
void recenter();

const ItemPoses::Transform& transform();
void adjustPosition(int axis, int direction);
void adjustRotation(int axis, int direction);
void adjustScale(int direction);
void resetPosition();
void resetRotation();
void resetScale();
void resetAll();
Step step();
void setStep(Step step);
const char* stepName();

bool loadExisting(std::string& error);
bool save(std::string& error);
bool exportProfile(std::string& exportedPath, std::string& error);

#if defined(AUTOMATIA_OPENXR)
// Called by the existing tracked-hand renderer so alignment uses exactly the
// same OpenXR grip pose and Barony coordinate conversion as gameplay.
bool renderData(const voxel_t*& voxel, const polymodel_t*& poly,
    ItemPoses::Transform& transform, bool& handAttached, bool& rightHand,
    XrPosef& viewerAnchor, const XrPosef& headPose);
#endif
}
}
