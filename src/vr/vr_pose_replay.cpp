#include "vr/vr_pose_replay.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

namespace AutomatiaVR
{

namespace
{

constexpr std::size_t MAX_REPLAY_BYTES = 128U * 1024U * 1024U;

bool finite(const float value)
{
	return std::isfinite(static_cast<double>(value));
}

bool readFloat(const Json& value, float& output, const char* field,
	std::string& error)
{
	if (!value.is_number())
	{
		error = std::string("VR replay field '") + field + "' must be numeric";
		return false;
	}
	output = value.get<float>();
	if (!finite(output))
	{
		error = std::string("VR replay field '") + field + "' must be finite";
		return false;
	}
	return true;
}

bool readVector(const Json& value, Vec3& output, const char* field,
	std::string& error)
{
	if (!value.is_array() || value.size() != 3)
	{
		error = std::string("VR replay field '") + field + "' must contain 3 values";
		return false;
	}
	return readFloat(value[0], output.x, field, error)
		&& readFloat(value[1], output.y, field, error)
		&& readFloat(value[2], output.z, field, error);
}

bool readQuaternion(const Json& value, Quaternion& output, const char* field,
	std::string& error)
{
	if (!value.is_array() || value.size() != 4)
	{
		error = std::string("VR replay field '") + field + "' must contain x,y,z,w";
		return false;
	}
	if (!readFloat(value[0], output.x, field, error)
		|| !readFloat(value[1], output.y, field, error)
		|| !readFloat(value[2], output.z, field, error)
		|| !readFloat(value[3], output.w, field, error))
	{
		return false;
	}
	if (!normalizeQuaternion(output))
	{
		error = std::string("VR replay field '") + field + "' has an invalid quaternion";
		return false;
	}
	return true;
}

Json quaternionToJson(const Quaternion& quaternion)
{
	return Json{ quaternion.x, quaternion.y, quaternion.z, quaternion.w };
}

Json sampleToJson(const PoseSample& sample)
{
	return Json{
		{"automation_tick", sample.automationTick},
		{"render_frame", sample.renderFrame},
		{"hmd", poseToJson(sample.hmd)},
		{"left", {
			{"grip", poseToJson(sample.left.grip)},
			{"aim", poseToJson(sample.left.aim)}
		}},
		{"right", {
			{"grip", poseToJson(sample.right.grip)},
			{"aim", poseToJson(sample.right.aim)}
		}}
	};
}

bool readUnsigned(const Json& document, const char* field,
	std::uint64_t& output, std::string& error)
{
	if (!document.contains(field) || !document[field].is_number_unsigned())
	{
		error = std::string("VR replay field '") + field + "' is required and unsigned";
		return false;
	}
	output = document[field].get<std::uint64_t>();
	return true;
}

bool readController(const Json& document, ControllerPose& output,
	std::string& error)
{
	if (!document.is_object())
	{
		error = "VR controller pose must be an object";
		return false;
	}
	if (document.contains("grip")
		&& !poseFromJson(document["grip"], output.grip, error))
	{
		return false;
	}
	if (document.contains("aim")
		&& !poseFromJson(document["aim"], output.aim, error))
	{
		return false;
	}
	return true;
}

bool readSample(const Json& document, PoseSample& output, std::string& error)
{
	if (!document.is_object()
		|| !readUnsigned(document, "automation_tick", output.automationTick, error)
		|| !readUnsigned(document, "render_frame", output.renderFrame, error)
		|| !document.contains("hmd")
		|| !poseFromJson(document["hmd"], output.hmd, error)
		|| !output.hmd.valid)
	{
		if (error.empty()) error = "VR replay sample is missing required HMD/controller fields";
		return false;
	}
	// Controller tracking can be temporarily unavailable. The optional fields
	// remain invalid and the runtime consumer handles that without fabricating a
	// pose or falling back to live controller coordinates.
	if (document.contains("left") && !readController(document["left"], output.left, error))
		return false;
	if (document.contains("right") && !readController(document["right"], output.right, error))
		return false;
	return validatePoseSample(output, error);
}

bool keyLess(const PoseSample& left, const PoseSample& right)
{
	return left.automationTick < right.automationTick
		|| (left.automationTick == right.automationTick
			&& left.renderFrame < right.renderFrame);
}

} // namespace

const char* providerKindName(const ProviderKind kind)
{
	switch (kind)
	{
	case ProviderKind::Live: return "LIVE";
	case ProviderKind::Recorded: return "RECORDED";
	case ProviderKind::Synthetic: return "SYNTHETIC";
	}
	return "UNKNOWN";
}

bool normalizeQuaternion(Quaternion& quaternion)
{
	if (!finite(quaternion.x) || !finite(quaternion.y)
		|| !finite(quaternion.z) || !finite(quaternion.w))
	{
		return false;
	}
	const double lengthSquared = static_cast<double>(quaternion.x) * quaternion.x
		+ static_cast<double>(quaternion.y) * quaternion.y
		+ static_cast<double>(quaternion.z) * quaternion.z
		+ static_cast<double>(quaternion.w) * quaternion.w;
	if (!std::isfinite(lengthSquared) || lengthSquared < 1e-12)
	{
		return false;
	}
	const float inverseLength = static_cast<float>(1.0 / std::sqrt(lengthSquared));
	quaternion.x *= inverseLength;
	quaternion.y *= inverseLength;
	quaternion.z *= inverseLength;
	quaternion.w *= inverseLength;
	return true;
}

Json poseToJson(const TrackedPose& pose)
{
	Quaternion orientation = pose.orientation;
	if (pose.valid) normalizeQuaternion(orientation);
	return Json{
		{"valid", pose.valid},
		{"position", {pose.position.x, pose.position.y, pose.position.z}},
		{"orientation", quaternionToJson(orientation)}
	};
}

bool poseFromJson(const Json& document, TrackedPose& pose, std::string& error)
{
	if (!document.is_object()
		|| !document.contains("valid") || !document["valid"].is_boolean()
		|| !document.contains("position")
		|| !document.contains("orientation"))
	{
		error = "VR pose requires valid, position, and orientation fields";
		return false;
	}
	pose.valid = document["valid"].get<bool>();
	if (!readVector(document["position"], pose.position, "position", error)
		|| !readQuaternion(document["orientation"], pose.orientation, "orientation", error))
	{
		return false;
	}
	if (pose.valid && !normalizeQuaternion(pose.orientation))
	{
		error = "VR pose has an invalid quaternion";
		return false;
	}
	return true;
}

bool validatePoseSample(const PoseSample& sample, std::string& error)
{
	if (!sample.hmd.valid)
	{
		error = "VR replay requires a valid HMD pose";
		return false;
	}
	if (sample.renderFrame == 0)
	{
		error = "VR replay render_frame must be non-zero";
		return false;
	}
	const TrackedPose* poses[] = {
		&sample.hmd, &sample.left.grip, &sample.left.aim,
		&sample.right.grip, &sample.right.aim };
	for (const TrackedPose* pose : poses)
	{
		if (!finite(pose->position.x) || !finite(pose->position.y)
			|| !finite(pose->position.z)
			|| !finite(pose->orientation.x) || !finite(pose->orientation.y)
			|| !finite(pose->orientation.z) || !finite(pose->orientation.w))
		{
			error = "VR replay contains a non-finite pose value";
			return false;
		}
		if (pose->valid)
		{
			Quaternion copy = pose->orientation;
			if (!normalizeQuaternion(copy))
			{
				error = "VR replay contains an invalid tracked quaternion";
				return false;
			}
		}
	}
	return true;
}

bool serialize(const Replay& replay, Json& document, std::string& error)
{
	if (replay.version != POSE_REPLAY_VERSION)
	{
		error = "unsupported VR replay version for serialization";
		return false;
	}
	if (replay.trackingSpace != "recentered_local"
		|| replay.units != "meters"
		|| replay.orientationOrder != "xyzw"
		|| replay.sampleTiming != "render_frame"
		|| replay.originMode != "yaw_recentered"
		|| !finite(replay.worldScale) || replay.worldScale <= 0.f)
	{
		error = "VR replay metadata is unsupported or invalid";
		return false;
	}
	if (replay.samples.size() > MAX_POSE_SAMPLES)
	{
		error = "VR replay contains too many samples";
		return false;
	}
	Json samples = Json::array();
	PoseSample previous;
	bool hasPrevious = false;
	for (const PoseSample& source : replay.samples)
	{
		PoseSample sample = source;
		if (!validatePoseSample(sample, error)) return false;
		if (hasPrevious && !keyLess(previous, sample))
		{
			error = "VR replay samples are not in strict tick/frame order";
			return false;
		}
		previous = sample;
		hasPrevious = true;
		samples.push_back(sampleToJson(sample));
	}
	document = {
		{"automatia_vr_replay_version", replay.version},
		{"tracking_space", replay.trackingSpace},
		{"units", replay.units},
		{"orientation_order", replay.orientationOrder},
		{"sample_timing", replay.sampleTiming},
		{"origin_mode", replay.originMode},
		{"world_scale", replay.worldScale},
		{"samples", samples}
	};
	error.clear();
	return true;
}

bool deserialize(const Json& document, Replay& replay, std::string& error)
{
	try
	{
		if (!document.is_object()
			|| !document.contains("automatia_vr_replay_version")
			|| !document["automatia_vr_replay_version"].is_number_unsigned())
		{
			error = "VR replay version is required";
			return false;
		}
		const std::uint32_t version =
			document["automatia_vr_replay_version"].get<std::uint32_t>();
		if (version == 0 || version > POSE_REPLAY_VERSION)
		{
			error = version > POSE_REPLAY_VERSION
				? "VR replay was created by a newer unsupported version"
				: "VR replay version 0 is unsupported";
			return false;
		}
		if (!document.contains("tracking_space") || !document["tracking_space"].is_string()
			|| !document.contains("units") || !document["units"].is_string()
			|| !document.contains("orientation_order") || !document["orientation_order"].is_string()
			|| !document.contains("sample_timing") || !document["sample_timing"].is_string()
			|| !document.contains("origin_mode") || !document["origin_mode"].is_string()
			|| !document.contains("world_scale") || !document["world_scale"].is_number()
			|| !document.contains("samples") || !document["samples"].is_array())
		{
			error = "VR replay metadata or samples are missing";
			return false;
		}
		replay = Replay{};
		replay.version = version;
		replay.trackingSpace = document["tracking_space"].get<std::string>();
		replay.units = document["units"].get<std::string>();
		replay.orientationOrder = document["orientation_order"].get<std::string>();
		replay.sampleTiming = document["sample_timing"].get<std::string>();
		replay.originMode = document["origin_mode"].get<std::string>();
		replay.worldScale = document["world_scale"].get<float>();
		if (replay.trackingSpace != "recentered_local"
			|| replay.units != "meters"
			|| replay.orientationOrder != "xyzw"
			|| replay.sampleTiming != "render_frame"
			|| replay.originMode != "yaw_recentered"
			|| !finite(replay.worldScale) || replay.worldScale <= 0.f)
		{
			error = "VR replay metadata is incompatible with this provider";
			return false;
		}
		if (document["samples"].size() > MAX_POSE_SAMPLES)
		{
			error = "VR replay contains too many samples";
			return false;
		}
		for (const Json& value : document["samples"])
		{
			PoseSample sample;
			if (!readSample(value, sample, error)) return false;
			if (!replay.samples.empty() && !keyLess(replay.samples.back(), sample))
			{
				error = "VR replay samples are not in strict tick/frame order";
				return false;
			}
			replay.samples.push_back(sample);
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "malformed VR replay: " + std::string(exception.what());
		return false;
	}
}

bool save(const std::string& path, const Replay& replay, std::string& error)
{
	Json document;
	if (!serialize(replay, document, error)) return false;
	const std::filesystem::path destination(path);
	std::error_code ec;
	if (!destination.parent_path().empty())
		std::filesystem::create_directories(destination.parent_path(), ec);
	if (ec)
	{
		error = "unable to create VR replay directory: " + ec.message();
		return false;
	}
	const std::filesystem::path temporary = destination.string() + ".tmp";
	std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
	if (!output)
	{
		error = "unable to open VR replay file: " + destination.string();
		return false;
	}
	output << document.dump(2) << '\n';
	output.close();
	if (!output)
	{
		error = "unable to flush VR replay file: " + destination.string();
		return false;
	}
	std::filesystem::remove(destination, ec);
	ec.clear();
	std::filesystem::rename(temporary, destination, ec);
	if (ec)
	{
		error = "unable to publish VR replay file: " + ec.message();
		return false;
	}
	error.clear();
	return true;
}

bool load(const std::string& path, Replay& replay, std::string& error)
{
	std::error_code ec;
	const std::uintmax_t size = std::filesystem::file_size(path, ec);
	if (ec)
	{
		error = "missing VR replay file: " + path;
		return false;
	}
	if (size > MAX_REPLAY_BYTES)
	{
		error = "VR replay exceeds the 128 MiB safety limit";
		return false;
	}
	std::ifstream input(path, std::ios::binary);
	if (!input)
	{
		error = "unable to open VR replay file: " + path;
		return false;
	}
	try
	{
		return deserialize(Json::parse(input), replay, error);
	}
	catch (const std::exception& exception)
	{
		error = "malformed VR replay file: " + std::string(exception.what());
		return false;
	}
}

bool LiveVRTrackingProvider::sample(
	std::uint64_t,
	std::uint64_t,
	PoseSample&)
{
	// The OpenXR backend is the live provider. It owns runtime calls and feeds
	// the resulting raw-equivalent sample through this same data boundary.
	return false;
}

bool SyntheticVRTrackingProvider::sample(
	const std::uint64_t automationTick,
	const std::uint64_t renderFrame,
	PoseSample& output)
{
	output = PoseSample{};
	output.automationTick = automationTick;
	output.renderFrame = renderFrame == 0 ? 1 : renderFrame;
	const float offset = static_cast<float>(automationTick % 1000U) * 0.001f;
	output.hmd = TrackedPose{ true, { offset, 1.4f, -0.25f }, { 0.f, 0.f, 0.f, 1.f } };
	output.left.grip = TrackedPose{ true, { offset - 0.2f, 1.2f, -0.4f }, { 0.f, 0.f, 0.f, 1.f } };
	output.left.aim = TrackedPose{ true, { offset - 0.2f, 1.2f, -0.7f }, { 0.f, 0.f, 0.f, 1.f } };
	output.right.grip = TrackedPose{ true, { offset + 0.2f, 1.2f, -0.4f }, { 0.f, 0.f, 0.f, 1.f } };
	output.right.aim = TrackedPose{ true, { offset + 0.2f, 1.2f, -0.7f }, { 0.f, 0.f, 0.f, 1.f } };
	return true;
}

void RecordedVRTrackingProvider::setReplay(const Replay& replay)
{
	replayData = replay;
	cursor = 0;
	configured = true;
}

void RecordedVRTrackingProvider::clear()
{
	replayData = Replay{};
	cursor = 0;
	configured = false;
}

bool RecordedVRTrackingProvider::hasReplay() const
{
	return configured && !replayData.samples.empty();
}

const Replay& RecordedVRTrackingProvider::replay() const
{
	return replayData;
}

bool RecordedVRTrackingProvider::sample(
	const std::uint64_t automationTick,
	const std::uint64_t renderFrame,
	PoseSample& output)
{
	if (!hasReplay()) return false;
	const PoseSample key{ automationTick, renderFrame };
	if (keyLess(key, replayData.samples.front())) return false;
	while (cursor + 1 < replayData.samples.size()
		&& !keyLess(key, replayData.samples[cursor + 1]))
	{
		++cursor;
	}
	output = replayData.samples[cursor];
	return true;
}

ProviderKind TrackingProviderRouter::kind() const
{
	return activeProvider->kind();
}

bool TrackingProviderRouter::sample(
	const std::uint64_t automationTick,
	const std::uint64_t renderFrame,
	PoseSample& output)
{
	return activeProvider->sample(automationTick, renderFrame, output);
}

void TrackingProviderRouter::setRecordedReplay(const Replay& replay)
{
	recordedProvider.setReplay(replay);
	activeProvider = &recordedProvider;
}

void TrackingProviderRouter::clearRecordedReplay()
{
	recordedProvider.clear();
	activeProvider = &liveProvider;
}

void TrackingProviderRouter::setSyntheticProvider()
{
	activeProvider = &syntheticProvider;
}

void TrackingProviderRouter::clearSyntheticProvider()
{
	activeProvider = &liveProvider;
}

bool TrackingProviderRouter::hasRecordedReplay() const
{
	return recordedProvider.hasReplay();
}

const Replay& TrackingProviderRouter::recordedReplay() const
{
	return recordedProvider.replay();
}

void PoseReplayRecorder::start(const std::string& outputPath)
{
	destination = outputPath;
	replayData = Replay{};
	recording = true;
}

void PoseReplayRecorder::clear()
{
	recording = false;
	destination.clear();
	replayData = Replay{};
}

bool PoseReplayRecorder::active() const { return recording; }
bool PoseReplayRecorder::hasSamples() const { return !replayData.samples.empty(); }
const std::string& PoseReplayRecorder::outputPath() const { return destination; }

bool PoseReplayRecorder::record(const PoseSample& source, std::string& error)
{
	if (!recording) return true;
	if (replayData.samples.size() >= MAX_POSE_SAMPLES)
	{
		error = "VR pose recording reached its sample limit";
		return false;
	}
	PoseSample sample = source;
	if (!validatePoseSample(sample, error)) return false;
	if (!sample.hmd.valid)
	{
		error = "VR pose recording requires a valid HMD pose";
		return false;
	}
	TrackedPose* poses[] = {
		&sample.hmd, &sample.left.grip, &sample.left.aim,
		&sample.right.grip, &sample.right.aim };
	for (TrackedPose* pose : poses)
	{
		if (pose->valid && !normalizeQuaternion(pose->orientation))
		{
			error = "VR pose recording contains an invalid quaternion";
			return false;
		}
	}
	if (!replayData.samples.empty()
		&& !keyLess(replayData.samples.back(), sample))
	{
		error = "VR pose recording received out-of-order samples";
		return false;
	}
	replayData.samples.push_back(sample);
	return true;
}

bool PoseReplayRecorder::snapshot(Replay& replay, std::string& error) const
{
	Json ignored;
	if (!serialize(replayData, ignored, error)) return false;
	replay = replayData;
	error.clear();
	return true;
}

bool PoseReplayRecorder::saveNow(std::string& error) const
{
	if (destination.empty())
	{
		error = "VR pose recording has no output path";
		return false;
	}
	return save(destination, replayData, error);
}

TrackingProviderRouter& trackingProvider()
{
	static TrackingProviderRouter router;
	return router;
}

PoseReplayRecorder& poseReplayRecorder()
{
	static PoseReplayRecorder recorder;
	return recorder;
}

bool configurePoseReplayRecording(const std::string& path, std::string& error)
{
	if (path.empty())
	{
		error = "VR recording path is empty";
		return false;
	}
	poseReplayRecorder().start(path);
	error.clear();
	return true;
}

bool configurePoseReplayPlayback(const std::string& path, std::string& error)
{
	Replay replay;
	if (!load(path, replay, error)) return false;
	trackingProvider().setRecordedReplay(replay);
	error.clear();
	return true;
}

bool importPoseReplayDocument(const Json& document, std::string& error)
{
	Replay replay;
	if (!deserialize(document, replay, error)) return false;
	trackingProvider().setRecordedReplay(replay);
	error.clear();
	return true;
}

bool exportCurrentPoseReplay(Json& document, std::string& error)
{
	Replay replay;
	if (poseReplayRecorder().hasSamples())
	{
		if (!poseReplayRecorder().snapshot(replay, error)) return false;
	}
	else if (trackingProvider().hasRecordedReplay())
	{
		replay = trackingProvider().recordedReplay();
	}
	else
	{
		error = "no VR pose samples are available";
		return false;
	}
	return serialize(replay, document, error);
}

bool writePoseReplayRecording(std::string& error)
{
	if (!poseReplayRecorder().active())
	{
		error = "VR pose recording is not active";
		return false;
	}
	return poseReplayRecorder().saveNow(error);
}

void finishPoseReplayRecording()
{
	if (!poseReplayRecorder().active()) return;
	// Saving is explicit so the application shutdown path can report failures
	// through Barony's logger instead of silently discarding an I/O error.
	poseReplayRecorder().clear();
}

bool poseReplayRecordingActive()
{
	return poseReplayRecorder().active();
}

bool poseReplayPlaybackActive()
{
	return trackingProvider().kind() == ProviderKind::Recorded
		&& trackingProvider().hasRecordedReplay();
}

ProviderKind activeProviderKind()
{
	return trackingProvider().kind();
}

} // namespace AutomatiaVR
