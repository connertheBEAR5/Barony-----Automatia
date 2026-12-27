#pragma once

// Device-independent, application-level VR pose recording.  This header does
// not expose OpenXR structs or runtime handles so the format and provider
// characterization tests can run without a headset or OpenXR session.

#include "sam/framework/nlohmann/json.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace AutomatiaVR
{

using Json = nlohmann::json;

constexpr std::uint32_t POSE_REPLAY_VERSION = 1;
constexpr std::size_t MAX_POSE_SAMPLES = 1000000;

struct Vec3
{
	float x = 0.f;
	float y = 0.f;
	float z = 0.f;
};

// Persistent orientation order is always x, y, z, w.
struct Quaternion
{
	float x = 0.f;
	float y = 0.f;
	float z = 0.f;
	float w = 1.f;
};

struct TrackedPose
{
	bool valid = false;
	Vec3 position;
	Quaternion orientation;
};

struct ControllerPose
{
	// Grip is the pose consumed by tracked hands, held items, gestures, and
	// world interaction.  Aim is the separate ray pose used by the tablet/UI.
	TrackedPose grip;
	TrackedPose aim;
};

struct PoseSample
{
	std::uint64_t automationTick = 0;
	std::uint64_t renderFrame = 0;
	TrackedPose hmd;
	ControllerPose left;
	ControllerPose right;
};

struct Replay
{
	std::uint32_t version = POSE_REPLAY_VERSION;
	std::string trackingSpace = "recentered_local";
	std::string units = "meters";
	std::string orientationOrder = "xyzw";
	std::string sampleTiming = "render_frame";
	std::string originMode = "yaw_recentered";
	float worldScale = 1.f;
	std::vector<PoseSample> samples;
};

enum class ProviderKind
{
	Live,
	Recorded,
	Synthetic
};

const char* providerKindName(ProviderKind kind);

bool normalizeQuaternion(Quaternion& quaternion);
bool validatePoseSample(const PoseSample& sample, std::string& error);
bool serialize(const Replay& replay, Json& document, std::string& error);
bool deserialize(const Json& document, Replay& replay, std::string& error);
bool save(const std::string& path, const Replay& replay, std::string& error);
bool load(const std::string& path, Replay& replay, std::string& error);
Json poseToJson(const TrackedPose& pose);
bool poseFromJson(const Json& document, TrackedPose& pose, std::string& error);

class IVRTrackingProvider
{
public:
	virtual ~IVRTrackingProvider() = default;
	virtual ProviderKind kind() const = 0;
	virtual bool sample(
		std::uint64_t automationTick,
		std::uint64_t renderFrame,
		PoseSample& output) = 0;
};

class LiveVRTrackingProvider final : public IVRTrackingProvider
{
public:
	ProviderKind kind() const override { return ProviderKind::Live; }
	bool sample(
		std::uint64_t automationTick,
		std::uint64_t renderFrame,
		PoseSample& output) override;
};

// Deterministic offline trajectory used by provider characterization. It is
// intentionally a core provider only; a full headset-free Barony renderer is
// outside this milestone because the existing renderer still requires an
// OpenXR session.
class SyntheticVRTrackingProvider final : public IVRTrackingProvider
{
public:
	ProviderKind kind() const override { return ProviderKind::Synthetic; }
	bool sample(
		std::uint64_t automationTick,
		std::uint64_t renderFrame,
		PoseSample& output) override;
};

class RecordedVRTrackingProvider final : public IVRTrackingProvider
{
public:
	ProviderKind kind() const override { return ProviderKind::Recorded; }
	void setReplay(const Replay& replay);
	void clear();
	bool hasReplay() const;
	const Replay& replay() const;
	bool sample(
		std::uint64_t automationTick,
		std::uint64_t renderFrame,
		PoseSample& output) override;

private:
	Replay replayData;
	std::size_t cursor = 0;
	bool configured = false;
};

class TrackingProviderRouter
{
public:
	ProviderKind kind() const;
	bool sample(
		std::uint64_t automationTick,
		std::uint64_t renderFrame,
		PoseSample& output);
	void setRecordedReplay(const Replay& replay);
	void clearRecordedReplay();
	void setSyntheticProvider();
	void clearSyntheticProvider();
	bool hasRecordedReplay() const;
	const Replay& recordedReplay() const;

private:
	LiveVRTrackingProvider liveProvider;
	RecordedVRTrackingProvider recordedProvider;
	SyntheticVRTrackingProvider syntheticProvider;
	IVRTrackingProvider* activeProvider = &liveProvider;
};

class PoseReplayRecorder
{
public:
	void start(const std::string& outputPath);
	void clear();
	bool active() const;
	bool hasSamples() const;
	const std::string& outputPath() const;
	bool record(const PoseSample& sample, std::string& error);
	bool snapshot(Replay& replay, std::string& error) const;
	bool saveNow(std::string& error) const;

private:
	bool recording = false;
	std::string destination;
	Replay replayData;
};

TrackingProviderRouter& trackingProvider();
PoseReplayRecorder& poseReplayRecorder();

bool configurePoseReplayRecording(const std::string& path, std::string& error);
bool configurePoseReplayPlayback(const std::string& path, std::string& error);
bool importPoseReplayDocument(const Json& document, std::string& error);
bool exportCurrentPoseReplay(Json& document, std::string& error);
bool writePoseReplayRecording(std::string& error);
void finishPoseReplayRecording();
bool poseReplayRecordingActive();
bool poseReplayPlaybackActive();
ProviderKind activeProviderKind();

} // namespace AutomatiaVR
