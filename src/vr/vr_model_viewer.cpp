#include "vr/vr_model_viewer.hpp"

#if defined(AUTOMATIA_OPENXR)

#include "files.hpp"
#include "init.hpp"
#include "vr/vr_model_profile.hpp"
#include "vr/vr_ui_math.hpp"

#include <physfs.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>

namespace AutomatiaVR
{
namespace ModelViewer
{
namespace
{
constexpr const char* kProfileRelativePath = "vr/held_models.json";
constexpr const char* kProfileName = "default";
constexpr Sint32 kMaximumDimension = 512;
// A single 512^3 slab can be valid dimensionally but can exhaust memory while
// generating its preview mesh. Keep individual axes permissive for long tools,
// while bounding the total untrusted mod allocation to 16 MiB of voxels.
constexpr std::uint64_t kMaximumVoxelCount = 16ull * 1024ull * 1024ull;

struct ViewerState
{
    bool open = false;
    bool writable = false;
    bool attached = false;
    bool rightHand = true;
    bool anchorValid = false;
    Step step = Step::Normal;
    std::string modRoot;
    std::string modDisplayName;
    std::string profilePathOverride;
    std::string modelPath;
    std::string directory;
    std::string status;
    std::vector<BrowserEntry> entries;
    ItemPoses::Transform transform{};
    ItemPoses::Transform savedTransform{};
    bool savedProfileExists = false;
    ModelProfiles::Document document;
    voxel_t* voxel = nullptr;
    polymodel_t poly{};
    XrPosef anchor{};
};

ViewerState state;

std::string normalizedRoot(const std::string& input)
{
    std::error_code error;
    const auto canonical = std::filesystem::weakly_canonical(input, error);
    std::string result = (error ? std::filesystem::path(input).lexically_normal()
        : canonical).generic_string();
    while (result.size() > 1 && result.back() == '/') result.pop_back();
#ifdef WINDOWS
    std::transform(result.begin(), result.end(), result.begin(),
        [](const unsigned char value) { return static_cast<char>(std::tolower(value)); });
#endif
    return result;
}

bool sourceBelongsToSelectedMod(const std::string& virtualPath)
{
    const char* realDirectory = PHYSFS_getRealDir(virtualPath.c_str());
    return realDirectory
        && normalizedRoot(realDirectory) == normalizedRoot(state.modRoot);
}

bool safeRelativeDirectory(const std::string& input, std::string& output)
{
    output.clear();
    std::string normalized = input;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    if (!normalized.empty() && (normalized.front() == '/'
        || normalized.find(':') != std::string::npos)) return false;
    std::filesystem::path clean;
    for (const auto& part : std::filesystem::path(normalized))
    {
        const std::string component = part.string();
        if (component.empty() || component == ".") continue;
        if (component == "..") return false;
        clean /= part;
    }
    output = clean.generic_string();
    return true;
}

bool caseInsensitiveVox(const std::string& name)
{
    if (name.size() < 4) return false;
    std::string suffix = name.substr(name.size() - 4);
    std::transform(suffix.begin(), suffix.end(), suffix.begin(),
        [](const unsigned char value) { return static_cast<char>(std::tolower(value)); });
    return suffix == ".vox";
}

bool refreshBrowser(std::string& error)
{
    state.entries.clear();
    char** list = PHYSFS_enumerateFiles(state.directory.c_str());
    if (!list)
    {
        error = "Could not enumerate the selected mod directory.";
        return false;
    }
    for (char** cursor = list; *cursor; ++cursor)
    {
        const std::string name = *cursor;
        const std::string relative = state.directory.empty()
            ? name : state.directory + "/" + name;
        PHYSFS_Stat stat{};
        if (!PHYSFS_stat(relative.c_str(), &stat)) continue;
        if (stat.filetype == PHYSFS_FILETYPE_DIRECTORY
            && sourceBelongsToSelectedMod(relative))
        {
            state.entries.push_back({ name, relative, true });
        }
        else if (stat.filetype == PHYSFS_FILETYPE_REGULAR
            && caseInsensitiveVox(name) && sourceBelongsToSelectedMod(relative))
        {
            state.entries.push_back({ name, relative, false });
        }
    }
    PHYSFS_freeList(list);
    std::sort(state.entries.begin(), state.entries.end(),
        [](const BrowserEntry& left, const BrowserEntry& right) {
            if (left.directory != right.directory) return left.directory > right.directory;
            return left.name < right.name;
        });
    error.clear();
    return true;
}

bool readExact(PHYSFS_File* file, void* destination, const PHYSFS_uint64 bytes)
{
    return file && destination
        && PHYSFS_readBytes(file, destination, bytes) == static_cast<PHYSFS_sint64>(bytes);
}

Sint32 littleEndianSint32(const Uint8* bytes)
{
    const std::uint32_t value = static_cast<std::uint32_t>(bytes[0])
        | (static_cast<std::uint32_t>(bytes[1]) << 8u)
        | (static_cast<std::uint32_t>(bytes[2]) << 16u)
        | (static_cast<std::uint32_t>(bytes[3]) << 24u);
    return static_cast<Sint32>(value);
}

voxel_t* loadViewerVoxel(const std::string& identity, std::string& error)
{
    PHYSFS_File* file = PHYSFS_openRead(identity.c_str());
    if (!file)
    {
        error = "The selected .vox file could not be opened.";
        return nullptr;
    }
    std::array<Uint8, 12> header{};
    if (!readExact(file, header.data(), header.size()))
    {
        PHYSFS_close(file);
        error = "The selected .vox header is truncated.";
        return nullptr;
    }
    const Sint32 sizeX = littleEndianSint32(header.data());
    const Sint32 sizeY = littleEndianSint32(header.data() + 4);
    const Sint32 sizeZ = littleEndianSint32(header.data() + 8);
    if (sizeX == 542658390)
    {
        PHYSFS_close(file);
        error = "MagicaVoxel .vox is unsupported; export Barony slab .vox format.";
        return nullptr;
    }
    if (sizeX <= 0 || sizeY <= 0 || sizeZ <= 0
        || sizeX > kMaximumDimension || sizeY > kMaximumDimension
        || sizeZ > kMaximumDimension)
    {
        PHYSFS_close(file);
        error = "The selected .vox has invalid or unsafe dimensions.";
        return nullptr;
    }
    const std::uint64_t voxelCount = static_cast<std::uint64_t>(sizeX)
        * static_cast<std::uint64_t>(sizeY) * static_cast<std::uint64_t>(sizeZ);
    constexpr std::uint64_t paletteBytes = 256u * 3u;
    if (voxelCount == 0 || voxelCount > kMaximumVoxelCount
        || voxelCount > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())
        || PHYSFS_fileLength(file) < static_cast<PHYSFS_sint64>(12u + voxelCount + paletteBytes))
    {
        PHYSFS_close(file);
        error = "The selected .vox data is truncated or too large.";
        return nullptr;
    }
    auto* model = static_cast<voxel_t*>(std::calloc(1, sizeof(voxel_t)));
    if (!model)
    {
        PHYSFS_close(file);
        error = "Not enough memory to load the selected model.";
        return nullptr;
    }
    model->sizex = sizeX;
    model->sizey = sizeY;
    model->sizez = sizeZ;
    model->data = static_cast<Uint8*>(std::malloc(static_cast<std::size_t>(voxelCount)));
    if (!model->data || !readExact(file, model->data, voxelCount)
        || !readExact(file, model->palette, paletteBytes))
    {
        PHYSFS_close(file);
        std::free(model->data);
        std::free(model);
        error = "The selected .vox data could not be read completely.";
        return nullptr;
    }
    PHYSFS_close(file);
    for (auto& color : model->palette)
    {
        color[0] = static_cast<Uint8>(color[0] << 2u);
        color[1] = static_cast<Uint8>(color[1] << 2u);
        color[2] = static_cast<Uint8>(color[2] << 2u);
    }
    error.clear();
    return model;
}

void releaseModel()
{
    if (state.poly.vao) glDeleteVertexArrays(1, &state.poly.vao);
    if (state.poly.positions) glDeleteBuffers(1, &state.poly.positions);
    if (state.poly.colors) glDeleteBuffers(1, &state.poly.colors);
    if (state.poly.normals) glDeleteBuffers(1, &state.poly.normals);
    if (state.poly.faces) std::free(state.poly.faces);
    state.poly = {};
    if (state.voxel)
    {
        std::free(state.voxel->data);
        std::free(state.voxel);
        state.voxel = nullptr;
    }
}

bool generatePreviewMesh(std::string& error)
{
    voxel_t* temporaryModels[2]{ nullptr, state.voxel };
    polymodel_t temporaryPolyModels[2]{};
    voxel_t** savedModels = models;
    polymodel_t* savedPolyModels = polymodels;
    const Uint32 savedModelCount = nummodels;
    const bool savedUseModelCache = useModelCache;
    models = temporaryModels;
    polymodels = temporaryPolyModels;
    nummodels = 2;
    useModelCache = false;
    generatePolyModels(1, 2, true);
    generateVBOs(1, 2);
    models = savedModels;
    polymodels = savedPolyModels;
    nummodels = savedModelCount;
    useModelCache = savedUseModelCache;
    state.poly = temporaryPolyModels[1];
    if (!state.poly.faces || state.poly.numfaces == 0 || !state.poly.positions)
    {
        error = "The voxel model produced no renderable faces.";
        releaseModel();
        return false;
    }
    return true;
}

std::string profilePath()
{
    if (!state.profilePathOverride.empty()) return state.profilePathOverride;
    return (std::filesystem::path(state.modRoot) / kProfileRelativePath).string();
}

void setNeutralTransform()
{
    state.transform = ModelProfiles::neutralTransform();
    state.savedTransform = state.transform;
    state.savedProfileExists = false;
}

void updateDirtyStatus()
{
    if (dirty())
        state.status = "Unsaved changes";
    else
        state.status = state.savedProfileExists
            ? "Transform matches the saved generic default profile."
            : "Transform matches the unsaved neutral default.";
}

bool loadDocument(std::string& error)
{
    if (state.writable) return state.document.loadFile(profilePath(), error);
    if (!sourceBelongsToSelectedMod(kProfileRelativePath))
        return state.document.loadText({}, error);
    PHYSFS_File* file = PHYSFS_openRead(kProfileRelativePath);
    if (!file)
    {
        error = "Could not read the archived VR held-model profile.";
        return false;
    }
    const PHYSFS_sint64 length = PHYSFS_fileLength(file);
    if (length < 0 || length > 4 * 1024 * 1024)
    {
        PHYSFS_close(file);
        error = "Archived VR held-model JSON is invalid or too large.";
        return false;
    }
    std::string text(static_cast<std::size_t>(length), '\0');
    const bool read = length == 0
        || PHYSFS_readBytes(file, text.data(), length) == length;
    PHYSFS_close(file);
    if (!read)
    {
        error = "Could not read the archived VR held-model profile completely.";
        return false;
    }
    return state.document.loadText(text, error);
}

std::string safeExportStem()
{
    std::string result = state.modDisplayName.empty() ? "mod" : state.modDisplayName;
    for (char& value : result)
    {
        if (!std::isalnum(static_cast<unsigned char>(value)) && value != '-' && value != '_')
            value = '_';
    }
    return result;
}
}

bool open(const std::string& modRoot, const std::string& modName,
    std::string& error, const std::string& profilePathOverride)
{
    close(true);
    std::error_code filesystemError;
    const std::filesystem::path rootPath(modRoot);
    if (!std::filesystem::exists(rootPath, filesystemError))
    {
        error = "The selected mod path no longer exists.";
        return false;
    }
    state.modRoot = modRoot;
    state.modDisplayName = modName;
    state.profilePathOverride = profilePathOverride;
    state.writable = !profilePathOverride.empty()
        || std::filesystem::is_directory(rootPath, filesystemError);
    state.open = true;
    setNeutralTransform();
    if (!loadDocument(error))
    {
        close(true);
        return false;
    }
    if (!refreshBrowser(error))
    {
        close(true);
        return false;
    }
    state.status = state.writable
        ? "Choose a .vox model from the selected mod."
        : "This mod is read-only. Profiles can be exported.";
    error.clear();
    return true;
}

void close(const bool discardChanges)
{
    if (state.open && dirty() && !discardChanges) return;
    releaseModel();
    state = ViewerState{};
}

bool isOpen() { return state.open; }
bool hasModel() { return state.voxel && state.poly.numfaces > 0; }
bool attached() { return state.attached; }
bool attachedToRightHand() { return state.rightHand; }
const std::string& modName() { return state.modDisplayName; }
const std::string& modelIdentity() { return state.modelPath; }
const std::string& browserDirectory() { return state.directory; }
const std::vector<BrowserEntry>& browserEntries() { return state.entries; }
const std::string& status() { return state.status; }
bool writableMod() { return state.writable; }

bool dirty()
{
    return hasModel()
        && !ModelProfiles::sameTransform(state.transform, state.savedTransform);
}

bool enterDirectory(const std::string& relativePath, std::string& error)
{
    std::string safe;
    if (!safeRelativeDirectory(relativePath, safe))
    {
        error = "Directory is outside the selected mod.";
        return false;
    }
    PHYSFS_Stat stat{};
    if (!PHYSFS_stat(safe.c_str(), &stat)
        || stat.filetype != PHYSFS_FILETYPE_DIRECTORY)
    {
        error = "The selected folder is unavailable.";
        return false;
    }
    state.directory = safe;
    return refreshBrowser(error);
}

bool browserUp(std::string& error)
{
    if (state.directory.empty()) return refreshBrowser(error);
    const auto slash = state.directory.find_last_of('/');
    state.directory = slash == std::string::npos ? std::string{}
        : state.directory.substr(0, slash);
    return refreshBrowser(error);
}

bool selectModel(const std::string& relativePath, std::string& error)
{
    std::string identity;
    if (!ModelProfiles::normalizeModelIdentity(relativePath, identity)
        || !sourceBelongsToSelectedMod(identity))
    {
        error = "The selected .vox is not inside the selected mod.";
        return false;
    }
    PHYSFS_Stat stat{};
    if (!PHYSFS_stat(identity.c_str(), &stat)
        || stat.filetype != PHYSFS_FILETYPE_REGULAR || stat.filesize < 12)
    {
        error = "The selected .vox file is missing or too small.";
        return false;
    }
    releaseModel();
    state.voxel = loadViewerVoxel(identity, error);
    if (!state.voxel) return false;
    if (!generatePreviewMesh(error)) return false;
    state.modelPath = identity;
    state.attached = false;
    state.anchorValid = false;
    setNeutralTransform();
    ItemPoses::Transform existing{};
    existing.scale = 1.f;
    if (state.document.profile(identity, kProfileName,
        ModelProfiles::Hand::Generic, existing))
    {
        state.transform = existing;
        state.savedTransform = existing;
        state.savedProfileExists = true;
        state.status = "Existing generic default hand profile loaded.";
    }
    else
    {
        state.status = "No saved profile. Adjust and save a default hand profile.";
    }
    error.clear();
    return true;
}

bool reloadModel(std::string& error)
{
    if (state.modelPath.empty())
    {
        error = "Choose a model first.";
        return false;
    }
    const auto saved = state.transform;
    const auto savedBaseline = state.savedTransform;
    const bool profileExists = state.savedProfileExists;
    const bool wasAttached = state.attached;
    const bool wasRight = state.rightHand;
    const std::string path = state.modelPath;
    if (!selectModel(path, error)) return false;
    state.transform = saved;
    state.savedTransform = savedBaseline;
    state.savedProfileExists = profileExists;
    state.attached = wasAttached;
    state.rightHand = wasRight;
    state.status = "Model reloaded from the selected mod.";
    return true;
}

void attach(const bool rightHand)
{
    if (!hasModel()) return;
    state.attached = true;
    state.rightHand = rightHand;
    state.status = rightHand ? "Hand Alignment: Right grip pose"
        : "Hand Alignment: Left grip pose";
}

void detach()
{
    state.attached = false;
    state.anchorValid = false;
    state.status = "Standalone preview (viewer-space only).";
}

void recenter()
{
    state.anchorValid = false;
    state.status = "Viewer recentered; saved hand offset is unchanged.";
}

const ItemPoses::Transform& transform() { return state.transform; }

void adjustPosition(const int axis, const int direction)
{
    if (!hasModel() || axis < 0 || axis >= 3 || direction == 0) return;
    constexpr float values[3]{ .001f, .005f, .025f };
    state.transform.positionMeters[axis] += direction * values[static_cast<int>(state.step)];
    updateDirtyStatus();
}

void adjustRotation(const int axis, const int direction)
{
    if (!hasModel() || axis < 0 || axis >= 3 || direction == 0) return;
    constexpr float values[3]{ .5f, 2.5f, 10.f };
    state.transform.rotationDegrees[axis] += direction * values[static_cast<int>(state.step)];
    updateDirtyStatus();
}

void adjustScale(const int direction)
{
    if (!hasModel() || direction == 0) return;
    constexpr float values[3]{ .01f, .05f, .25f };
    state.transform.scale = std::max(.05f, std::min(4.f,
        state.transform.scale + direction * values[static_cast<int>(state.step)]));
    updateDirtyStatus();
}

void resetPosition()
{
    if (!hasModel()) return;
    ModelProfiles::resetPosition(state.transform);
    updateDirtyStatus();
}
void resetRotation()
{
    if (!hasModel()) return;
    ModelProfiles::resetRotation(state.transform);
    updateDirtyStatus();
}
void resetScale()
{
    if (!hasModel()) return;
    ModelProfiles::resetScale(state.transform);
    updateDirtyStatus();
}
void resetAll()
{
    if (!hasModel()) return;
    ModelProfiles::resetAll(state.transform);
    updateDirtyStatus();
}
Step step() { return state.step; }
void setStep(const Step value)
{
    if (value >= Step::Fine && value <= Step::Coarse) state.step = value;
}
const char* stepName()
{
    static constexpr const char* names[]{ "Fine", "Normal", "Coarse" };
    return names[static_cast<int>(state.step)];
}

bool loadExisting(std::string& error)
{
    if (state.modelPath.empty())
    {
        error = "Choose a model first.";
        return false;
    }
    if (!loadDocument(error)) return false;
    ItemPoses::Transform existing{};
    existing.scale = 1.f;
    if (!state.document.profile(state.modelPath, kProfileName,
        ModelProfiles::Hand::Generic, existing))
    {
        error = "No saved default profile exists for this model and hand.";
        return false;
    }
    state.transform = state.savedTransform = existing;
    state.savedProfileExists = true;
    state.status = "Existing profile reloaded.";
    error.clear();
    return true;
}

bool save(std::string& error)
{
    if (state.modelPath.empty())
    {
        error = "Choose a model first.";
        return false;
    }
    if (!state.document.updateProfile(state.modelPath, kProfileName,
        ModelProfiles::Hand::Generic,
        state.transform, error)) return false;
    const auto result = state.document.saveAtomic(profilePath(), state.writable, error);
    if (result != ModelProfiles::SaveResult::Saved) return false;
    state.savedTransform = state.transform;
    state.savedProfileExists = true;
    state.status = "Saved vr/held_models.json atomically.";
    return true;
}

bool exportProfile(std::string& exportedPath, std::string& error)
{
    if (state.modelPath.empty())
    {
        error = "Choose a model first.";
        return false;
    }
    if (!state.document.updateProfile(state.modelPath, kProfileName,
        ModelProfiles::Hand::Generic,
        state.transform, error)) return false;
    const std::filesystem::path exportPath = std::filesystem::path(outputdir)
        / "vr_exports" / (safeExportStem() + "_held_models.json");
    const auto result = state.document.saveAtomic(exportPath.string(), true, error);
    if (result != ModelProfiles::SaveResult::Saved) return false;
    exportedPath = exportPath.string();
    // Export is the durable save path for archives and other read-only mods.
    // Treat it as the current baseline so closing does not immediately demand
    // a mod-local save that cannot succeed.
    state.savedTransform = state.transform;
    state.savedProfileExists = true;
    state.status = "Profile exported outside the read-only mod.";
    return true;
}

bool renderData(const voxel_t*& voxel, const polymodel_t*& poly,
    ItemPoses::Transform& transform, bool& handAttached, bool& rightHand,
    XrPosef& viewerAnchor, const XrPosef& headPose)
{
    if (!isOpen() || !hasModel()) return false;
    if (!state.anchorValid)
    {
        state.anchor = {};
        state.anchor.orientation = UiMath::yawOnly(headPose.orientation);
        const auto offset = UiMath::rotate(state.anchor.orientation, { 0.f, -.08f, -1.15f });
        state.anchor.position = { headPose.position.x + offset.x,
            headPose.position.y + offset.y, headPose.position.z + offset.z };
        state.anchorValid = true;
    }
    voxel = state.voxel;
    poly = &state.poly;
    transform = state.transform;
    handAttached = state.attached;
    rightHand = state.rightHand;
    viewerAnchor = state.anchor;
    return true;
}
}
}

#endif
