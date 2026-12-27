#include "vr/vr_pose_replay.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>

using namespace AutomatiaVR;

static TrackedPose pose(float x, float y, float z, bool valid = true)
{
	TrackedPose result;
	result.valid = valid;
	result.position = {x, y, z};
	result.orientation = {0.f, 0.f, 0.f, 2.f};
	return result;
}

static PoseSample sample(std::uint64_t tick, std::uint64_t frame, float x)
{
	PoseSample result;
	result.automationTick = tick;
	result.renderFrame = frame;
	result.hmd = pose(x, 1.4f, -0.5f);
	result.left.grip = pose(x - 0.2f, 1.2f, -0.4f);
	result.left.aim = pose(x - 0.2f, 1.2f, -0.7f);
	result.right.grip = pose(x + 0.2f, 1.2f, -0.4f);
	result.right.aim = pose(x + 0.2f, 1.2f, -0.7f);
	return result;
}

int main()
{
	Replay replay;
	replay.samples.push_back(sample(100, 1, 0.f));
	replay.samples.push_back(sample(101, 2, 0.1f));

	Json document;
	std::string error;
	assert(serialize(replay, document, error));
	assert(document["automatia_vr_replay_version"] == POSE_REPLAY_VERSION);

	Replay roundTrip;
	assert(deserialize(document, roundTrip, error));
	assert(roundTrip.samples.size() == 2);
	assert(std::fabs(roundTrip.samples[0].hmd.orientation.w - 1.f) < 0.00001f);
	assert(std::fabs(roundTrip.samples[1].hmd.position.x - 0.1f) < 0.00001f);

	// The file format does not require a controller to be tracked on every
	// frame. Invalid controller records remain explicit and never become live
	// fallback poses during playback.
	Replay optionalReplay;
	PoseSample optionalSample = sample(102, 3, 0.2f);
	optionalSample.left.grip.valid = false;
	optionalSample.right.aim.valid = false;
	optionalReplay.samples.push_back(optionalSample);
	Json optionalDocument;
	assert(serialize(optionalReplay, optionalDocument, error));
	Replay optionalRoundTrip;
	assert(deserialize(optionalDocument, optionalRoundTrip, error));
	assert(!optionalRoundTrip.samples[0].left.grip.valid);
	assert(!optionalRoundTrip.samples[0].right.aim.valid);

	Json future = document;
	future["automatia_vr_replay_version"] = POSE_REPLAY_VERSION + 1;
	assert(!deserialize(future, roundTrip, error));
	assert(error.find("newer unsupported") != std::string::npos);

	Replay bad = replay;
	bad.samples[0].hmd.position.x = std::numeric_limits<float>::quiet_NaN();
	assert(!serialize(bad, document, error));
	bad = replay;
	bad.samples[0].hmd.orientation = {0.f, 0.f, 0.f, 0.f};
	assert(!serialize(bad, document, error));

	// Canonicalization is independent of object addresses and controller
	// collection order because the document contains only explicit fields.
	Replay reconstructed = replay;
	Json reconstructedDocument;
	assert(serialize(reconstructed, reconstructedDocument, error));
	assert(serialize(replay, document, error));
	assert(document == reconstructedDocument);

	trackingProvider().clearRecordedReplay();
	assert(activeProviderKind() == ProviderKind::Live);
	trackingProvider().setRecordedReplay(replay);
	assert(activeProviderKind() == ProviderKind::Recorded);
	PoseSample output;
	assert(!trackingProvider().sample(99, 1, output));
	assert(trackingProvider().sample(100, 1, output));
	assert(output.hmd.position.x == replay.samples[0].hmd.position.x);
	assert(trackingProvider().sample(101, 2, output));
	assert(output.hmd.position.x == replay.samples[1].hmd.position.x);
	// Once the recorded tail ends, the final sample is held; no live provider
	// fallback is possible through the router.
	assert(trackingProvider().sample(999, 999, output));
	assert(output.hmd.position.x == replay.samples.back().hmd.position.x);
	trackingProvider().setSyntheticProvider();
	assert(activeProviderKind() == ProviderKind::Synthetic);
	assert(trackingProvider().sample(123, 7, output));
	assert(output.hmd.valid);
	assert(output.renderFrame == 7);
	trackingProvider().clearSyntheticProvider();
	assert(activeProviderKind() == ProviderKind::Live);

	PoseReplayRecorder& recorder = poseReplayRecorder();
	recorder.clear();
	recorder.start("vr_pose_replay_test.json");
	assert(recorder.record(sample(200, 10, 0.f), error));
	PoseSample nonCanonical = sample(201, 11, 1.f);
	assert(recorder.record(nonCanonical, error));
	Replay recorded;
	assert(recorder.snapshot(recorded, error));
	assert(std::fabs(recorded.samples[0].hmd.orientation.w - 1.f) < 0.00001f);
	recorder.clear();

	const std::filesystem::path path =
		std::filesystem::temp_directory_path() / "barony_automatia_vr_pose_test.json";
	assert(save(path.string(), replay, error));
	Replay loaded;
	assert(load(path.string(), loaded, error));
	assert(loaded.samples.size() == replay.samples.size());
	std::error_code ec;
	std::filesystem::remove(path, ec);

	trackingProvider().clearRecordedReplay();
	return 0;
}
