#include "automatia_replay.hpp"

#include <cassert>
#include <string>

int main()
{
	AutomatiaReplay::RingBuffer ring(2);
	ring.record({1, {{"MoveForward", 1.0f, true}}});
	ring.record({2, {{"MoveForward", 0.0f, false}}});
	ring.record({3, {{"Use", 0.0f, true}}});
	assert(ring.size() == 2);
	assert(ring.frames().front().tick == 2);
	assert(ring.snapshotSince(3).size() == 1);

	AutomatiaReplay::Log log;
	log.checkpointTick = 2;
	log.failureTick = 3;
	log.frames = ring.frames();
	AutomatiaReplay::Json document;
	std::string error;
	if (!AutomatiaReplay::serialize(log, document, error)) return 1;

	AutomatiaReplay::Log restored;
	if (!AutomatiaReplay::deserialize(document, restored, error)) return 1;
	assert(restored.version == AutomatiaReplay::CURRENT_VERSION);
	assert(restored.frames.size() == 2);
	assert(restored.frames[1].actions[0].action == "Use");
	assert(restored.frames[0].actions[0].consumed == false);
	assert(restored.frames[0].actions[0].heldTicks == 0);

	// Existing v1 documents keep their original field set and version after a
	// read/write cycle, even though the in-memory v2 type has additional fields.
	AutomatiaReplay::Log legacyV1;
	legacyV1.version = 1;
	legacyV1.checkpointTick = 20;
	legacyV1.failureTick = 21;
	legacyV1.frames = {{20, {{"Attack", 1.0f, true, true, 17}}, true}};
	AutomatiaReplay::Json legacyV1Document;
	if (!AutomatiaReplay::serialize(legacyV1, legacyV1Document, error)) return 1;
	assert(legacyV1Document["replay_version"] == 1);
	assert(!legacyV1Document["frames"][0].contains("input_disabled"));
	assert(!legacyV1Document["frames"][0]["actions"][0].contains("consumed"));
	assert(!legacyV1Document["frames"][0]["actions"][0].contains("held_ticks"));
	AutomatiaReplay::Log restoredV1;
	if (!AutomatiaReplay::deserialize(legacyV1Document, restoredV1, error)) return 1;
	assert(restoredV1.version == 1);
	assert(!restoredV1.frames[0].inputDisabled);
	assert(!restoredV1.frames[0].actions[0].consumed);
	assert(restoredV1.frames[0].actions[0].heldTicks == 0);
	AutomatiaReplay::Json legacyV1RoundTrip;
	if (!AutomatiaReplay::serialize(restoredV1, legacyV1RoundTrip, error)) return 1;
	assert(legacyV1RoundTrip == legacyV1Document);

	AutomatiaReplay::Log v2;
	v2.checkpointTick = 30;
	v2.failureTick = 31;
	v2.frames = {
		{30, {{"Attack", 0.75f, true, true, 28}}, true},
		{31, {{"Attack", 0.0f, false, false, 0}}, false}
	};
	AutomatiaReplay::Json v2Document;
	if (!AutomatiaReplay::serialize(v2, v2Document, error)) return 1;
	assert(v2Document["replay_version"] == 2);
	assert(v2Document["frames"][0]["input_disabled"] == true);
	assert(v2Document["frames"][0]["actions"][0]["consumed"] == true);
	assert(v2Document["frames"][0]["actions"][0]["held_ticks"] == 28);
	AutomatiaReplay::Log restoredV2;
	if (!AutomatiaReplay::deserialize(v2Document, restoredV2, error)) return 1;
	assert(restoredV2.version == 2);
	assert(restoredV2.frames[0].inputDisabled);
	assert(restoredV2.frames[0].actions[0].consumed);
	assert(restoredV2.frames[0].actions[0].heldTicks == 28);

	AutomatiaReplay::Json malformedV2 = v2Document;
	malformedV2["frames"][0].erase("input_disabled");
	if (AutomatiaReplay::deserialize(malformedV2, restoredV2, error)) return 1;
	malformedV2 = v2Document;
	malformedV2["frames"][0]["actions"][0].erase("consumed");
	if (AutomatiaReplay::deserialize(malformedV2, restoredV2, error)) return 1;
	malformedV2 = v2Document;
	malformedV2["frames"][0]["actions"][0]["held_ticks"] = 4294967296ULL;
	if (AutomatiaReplay::deserialize(malformedV2, restoredV2, error)) return 1;
	malformedV2 = v2Document;
	malformedV2["frames"][1]["tick"] = malformedV2["frames"][0]["tick"];
	if (AutomatiaReplay::deserialize(malformedV2, restoredV2, error)) return 1;

	AutomatiaReplay::Json malformed = document;
	malformed["frames"][0]["actions"][0].erase("name");
	if (AutomatiaReplay::deserialize(malformed, restored, error)) return 1;
	assert(!error.empty());

	AutomatiaReplay::Json future = document;
	future["replay_version"] = 99;
	if (AutomatiaReplay::deserialize(future, restored, error)) return 1;
	future["replay_version"] = 4294967297ULL;
	if (AutomatiaReplay::deserialize(future, restored, error)) return 1;

	// MCP raw input has an independent versioned stream. Logical frame replay
	// remains separate and continues to serialize semantic/action state only.
	AutomatiaReplay::ActionStream actionStream;
	actionStream.checkpointTick = 100;
	actionStream.failureTick = 103;
	actionStream.sessionId = "test-session";
	actionStream.buildIdentity = "test-build";
	actionStream.events = {
		{1, 100, 10, "key_down", "A"},
		{2, 100, 10, "mouse_move", {}, {}, 12, 20, 1280, 720},
		{3, 101, 11, "mouse_button_down", {}, "left", 24, 30, 1280, 720},
		{4, 101, 11, "mouse_button_up", {}, "left", 24, 30, 1280, 720}
	};
	AutomatiaReplay::Json actionDocument;
	if (!AutomatiaReplay::serializeActionStream(actionStream, actionDocument, error)) return 1;
	assert(actionDocument["format"] == "barony-automatia-mcp-action-stream");
	assert(actionDocument["action_stream_version"] == 1);
	assert(actionDocument["source"] == "mcp");
	assert(!actionDocument.contains("replay_version"));
	AutomatiaReplay::ActionStream restoredActionStream;
	if (!AutomatiaReplay::deserializeActionStream(actionDocument, restoredActionStream, error)) return 1;
	assert(restoredActionStream.events.size() == 4);
	assert(restoredActionStream.events[0].type == "key_down");
	assert(restoredActionStream.events[1].type == "mouse_move");
	assert(restoredActionStream.events[2].sequence < restoredActionStream.events[3].sequence);
	assert(restoredActionStream.events[2].button == "left");
	assert(restoredActionStream.events[2].windowWidth == 1280);
	for (const auto& actionEvent : restoredActionStream.events)
	{
		AutomatiaReplay::ActionPlaybackDispatch dispatch;
		if (!AutomatiaReplay::makeActionPlaybackDispatch(actionEvent, dispatch, error)) return 1;
		assert(dispatch.sequence == actionEvent.sequence);
		assert(dispatch.tick == actionEvent.tick);
		assert(dispatch.frame == actionEvent.frame);
		if (actionEvent.type == "key_down" || actionEvent.type == "key_up")
		{
			assert(dispatch.kind == AutomatiaReplay::ActionPlaybackDispatchKind::KEY);
			assert(dispatch.key == actionEvent.key);
			assert(dispatch.down == (actionEvent.type == "key_down"));
		}
		else if (actionEvent.type == "mouse_move")
		{
			assert(dispatch.kind == AutomatiaReplay::ActionPlaybackDispatchKind::MOUSE_MOVE);
			assert(dispatch.x == actionEvent.x && dispatch.y == actionEvent.y);
			assert(dispatch.windowWidth == actionEvent.windowWidth);
			assert(dispatch.windowHeight == actionEvent.windowHeight);
		}
		else
		{
			assert(dispatch.kind == AutomatiaReplay::ActionPlaybackDispatchKind::MOUSE_BUTTON);
			assert(dispatch.button == actionEvent.button);
			assert(dispatch.down == (actionEvent.type == "mouse_button_down"));
			assert(dispatch.x == actionEvent.x && dispatch.y == actionEvent.y);
		}
	}
	AutomatiaReplay::ActionEvent invalidDispatchEvent = restoredActionStream.events.front();
	invalidDispatchEvent.type = "unsupported";
	AutomatiaReplay::ActionPlaybackDispatch invalidDispatch;
	if (AutomatiaReplay::makeActionPlaybackDispatch(invalidDispatchEvent, invalidDispatch, error)) return 1;
	assert(!error.empty());
	invalidDispatchEvent = restoredActionStream.events.front();
	invalidDispatchEvent.sequence = 0;
	if (AutomatiaReplay::makeActionPlaybackDispatch(invalidDispatchEvent, invalidDispatch, error)) return 1;
	assert(!error.empty());

	AutomatiaReplay::Json malformedActions = actionDocument;
	malformedActions["events"][1]["sequence"] = 1;
	if (AutomatiaReplay::deserializeActionStream(malformedActions, restoredActionStream, error)) return 1;
	assert(!error.empty());

	malformedActions = actionDocument;
	malformedActions["events"][1]["x"] = 1280;
	if (AutomatiaReplay::deserializeActionStream(malformedActions, restoredActionStream, error)) return 1;

	malformedActions = actionDocument;
	malformedActions["events"][0]["consumed"] = false;
	if (AutomatiaReplay::deserializeActionStream(malformedActions, restoredActionStream, error)) return 1;

	malformedActions = actionDocument;
	malformedActions["events"][0]["unexpected"] = true;
	if (AutomatiaReplay::deserializeActionStream(malformedActions, restoredActionStream, error)) return 1;

	AutomatiaReplay::Json futureActionStream = actionDocument;
	futureActionStream["action_stream_version"] = 99;
	if (AutomatiaReplay::deserializeActionStream(futureActionStream, restoredActionStream, error)) return 1;

	AutomatiaReplay::ActionStream invalidSequence = actionStream;
	invalidSequence.events[1].sequence = invalidSequence.events[0].sequence;
	if (AutomatiaReplay::serializeActionStream(invalidSequence, actionDocument, error)) return 1;

	AutomatiaReplay::ActionStream invalidRange = actionStream;
	invalidRange.events[0].tick = 99;
	if (AutomatiaReplay::serializeActionStream(invalidRange, actionDocument, error)) return 1;
	AutomatiaReplay::ActionStream outOfOrderTicks = actionStream;
	outOfOrderTicks.events[2].tick = 102;
	if (AutomatiaReplay::serializeActionStream(outOfOrderTicks, actionDocument, error)) return 1;

	AutomatiaReplay::ActionStream invalidKey = actionStream;
	invalidKey.events[0].key = "NotAllowlisted";
	if (AutomatiaReplay::serializeActionStream(invalidKey, actionDocument, error)) return 1;

	AutomatiaReplay::ActionStreamRecorder recorder;
	if (!recorder.begin("record-session", "record-build", 200, error)) return 1;
	AutomatiaReplay::ActionEvent recordedKey;
	recordedKey.tick = 200;
	recordedKey.frame = 20;
	recordedKey.type = "key_down";
	recordedKey.key = "W";
	if (!recorder.record(recordedKey, error)) return 1;
	AutomatiaReplay::ActionEvent recordedMouse;
	recordedMouse.tick = 201;
	recordedMouse.frame = 21;
	recordedMouse.type = "mouse_move";
	recordedMouse.x = 10;
	recordedMouse.y = 12;
	recordedMouse.windowWidth = 800;
	recordedMouse.windowHeight = 600;
	if (!recorder.record(recordedMouse, error)) return 1;
	AutomatiaReplay::ActionStream recorderSnapshot;
	if (!recorder.snapshot(202, recorderSnapshot, error)) return 1;
	assert(recorderSnapshot.events.size() == 2);
	assert(recorderSnapshot.events[0].sequence == 1);
	assert(recorderSnapshot.events[1].sequence == 2);
	assert(recorderSnapshot.failureTick == 202);
	AutomatiaReplay::Json recordedDocument;
	if (!AutomatiaReplay::serializeActionStream(recorderSnapshot, recordedDocument, error)) return 1;
	AutomatiaReplay::ActionStream loadedRecordedStream;
	if (!AutomatiaReplay::deserializeActionStream(recordedDocument, loadedRecordedStream, error)) return 1;
	assert(loadedRecordedStream.sessionId == recorderSnapshot.sessionId);
	assert(loadedRecordedStream.buildIdentity == recorderSnapshot.buildIdentity);
	assert(loadedRecordedStream.checkpointTick == recorderSnapshot.checkpointTick);
	assert(loadedRecordedStream.failureTick == recorderSnapshot.failureTick);
	AutomatiaReplay::ActionStreamPlayback recordedPlayback;
	if (!recordedPlayback.start(loadedRecordedStream, "record-build", 800, 600, error)) return 1;
	AutomatiaReplay::ActionEvent replayedEvent;
	bool replayEventAvailable = false;
	if (!recordedPlayback.next(199, true, replayedEvent, replayEventAvailable, error)
		|| replayEventAvailable) return 1;
	if (!recordedPlayback.next(200, true, replayedEvent, replayEventAvailable, error)
		|| !replayEventAvailable || replayedEvent.sequence != recorderSnapshot.events[0].sequence
		|| replayedEvent.type != recorderSnapshot.events[0].type
		|| replayedEvent.key != recorderSnapshot.events[0].key
		|| replayedEvent.tick != recorderSnapshot.events[0].tick
		|| replayedEvent.frame != recorderSnapshot.events[0].frame) return 1;
	if (!recordedPlayback.next(200, true, replayedEvent, replayEventAvailable, error)
		|| replayEventAvailable) return 1; // A stationary simulation tick pauses the cursor.
	if (!recordedPlayback.next(201, true, replayedEvent, replayEventAvailable, error)
		|| !replayEventAvailable || replayedEvent.sequence != recorderSnapshot.events[1].sequence
		|| replayedEvent.type != recorderSnapshot.events[1].type
		|| replayedEvent.x != recorderSnapshot.events[1].x
		|| replayedEvent.y != recorderSnapshot.events[1].y
		|| replayedEvent.tick != recorderSnapshot.events[1].tick
		|| replayedEvent.frame != recorderSnapshot.events[1].frame
		|| replayedEvent.windowWidth != recorderSnapshot.events[1].windowWidth
		|| replayedEvent.windowHeight != recorderSnapshot.events[1].windowHeight) return 1;
	if (!recordedPlayback.next(201, true, replayedEvent, replayEventAvailable, error)
		|| replayEventAvailable || recordedPlayback.active()) return 1;
	recorder.stop();
	if (recorder.snapshot(202, recorderSnapshot, error)) return 1;

	AutomatiaReplay::ActionStreamRecorder failingRecorder;
	if (!failingRecorder.begin("record-session", "record-build", 200, error)) return 1;
	recordedKey.tick = 199;
	if (failingRecorder.record(recordedKey, error)) return 1;
	assert(!failingRecorder.active());
	if (failingRecorder.snapshot(202, recorderSnapshot, error)) return 1;

	// Version-1 action streams have a total event cap, not a smaller per-tick
	// cap. Playback must be able to consume a legal same-tick burst completely.
	AutomatiaReplay::ActionStreamRecorder burstRecorder;
	if (!burstRecorder.begin("burst-session", "burst-build", 300, error)) return 1;
	for (std::size_t index = 0; index < 129; ++index)
	{
		AutomatiaReplay::ActionEvent burstEvent;
		burstEvent.tick = 300;
		burstEvent.frame = 30;
		burstEvent.type = "key_down";
		burstEvent.key = "W";
		if (!burstRecorder.record(burstEvent, error)) return 1;
	}
	AutomatiaReplay::ActionStream burstStream;
	if (!burstRecorder.snapshot(300, burstStream, error)) return 1;
	AutomatiaReplay::Json burstDocument;
	if (!AutomatiaReplay::serializeActionStream(burstStream, burstDocument, error)) return 1;
	AutomatiaReplay::ActionStream restoredBurst;
	if (!AutomatiaReplay::deserializeActionStream(burstDocument, restoredBurst, error)) return 1;
	assert(restoredBurst.events.size() == 129);
	AutomatiaReplay::ActionStreamPlayback burstPlayback;
	if (!burstPlayback.start(restoredBurst, "burst-build", 800, 600, error)) return 1;
	for (std::size_t index = 0; index < restoredBurst.events.size(); ++index)
	{
		if (!burstPlayback.next(300, true, replayedEvent, replayEventAvailable, error)
			|| !replayEventAvailable || replayedEvent.sequence != index + 1) return 1;
	}
	if (!burstPlayback.next(300, true, replayedEvent, replayEventAvailable, error)
		|| replayEventAvailable || burstPlayback.active()
		|| !burstPlayback.completedNormally()) return 1;

	AutomatiaReplay::ActionStreamPlayback playback;
	if (playback.start(actionStream, "different-build", 1280, 720, error)) return 1;
	if (!playback.start(actionStream, "test-build", 1280, 720, error)) return 1;
	AutomatiaReplay::ActionEvent dueEvent;
	bool available = false;
	if (!playback.next(99, true, dueEvent, available, error) || available) return 1;
	if (!playback.next(100, true, dueEvent, available, error) || !available
		|| dueEvent.type != "key_down" || dueEvent.sequence != 1) return 1;
	if (!playback.next(100, true, dueEvent, available, error) || !available
		|| dueEvent.type != "mouse_move" || dueEvent.sequence != 2) return 1;
	if (!playback.next(100, true, dueEvent, available, error) || available) return 1;
	if (!playback.next(101, true, dueEvent, available, error) || !available
		|| dueEvent.sequence != 3) return 1;
	if (!playback.next(101, true, dueEvent, available, error) || !available
		|| dueEvent.sequence != 4) return 1;
	if (!playback.next(101, true, dueEvent, available, error) || available
		|| playback.active() || !playback.completedNormally()
		|| playback.eventCount() != actionStream.events.size()) return 1;

	// Regression fixture from the preserved Session 1 capsule. Absolute event
	// ticks retain their checkpoint-relative offsets and are not rebased to UI_READY.
	AutomatiaReplay::ActionStream capsuleSchedule;
	capsuleSchedule.checkpointTick = 1211;
	capsuleSchedule.failureTick = 3303;
	capsuleSchedule.sessionId = "preserved-session1-capsule";
	capsuleSchedule.buildIdentity = "capsule-build";
	capsuleSchedule.events = {
		{1, 2778, 557, "key_down", "W"},
		{2, 2788, 559, "key_up", "W"}
	};
	if (!playback.start(capsuleSchedule, "capsule-build", 1280, 720, error)) return 1;
	for (const std::uint64_t earlyTick : {1211ULL, 1221ULL, 1231ULL, 2777ULL})
	{
		if (!playback.next(earlyTick, true, dueEvent, available, error) || available) return 1;
	}
	if (!playback.next(2778, true, dueEvent, available, error) || !available
		|| dueEvent.sequence != 1 || dueEvent.tick != 2778
		|| dueEvent.tick - capsuleSchedule.checkpointTick != 1567) return 1;
	if (!playback.next(2778, true, dueEvent, available, error) || available) return 1;
	if (!playback.next(2787, true, dueEvent, available, error) || available) return 1;
	if (!playback.next(2788, true, dueEvent, available, error) || !available
		|| dueEvent.sequence != 2 || dueEvent.tick != 2788
		|| dueEvent.tick - capsuleSchedule.checkpointTick != 1577
		|| dueEvent.tick - capsuleSchedule.events[0].tick != 10) return 1;
	if (!playback.next(2788, true, dueEvent, available, error) || available
		|| playback.active() || !playback.completedNormally()) return 1;

	// UI_READY/focus arriving after an event's tick fails explicitly, never shifts
	// or bunches the event at activation time.
	if (!playback.start(capsuleSchedule, "capsule-build", 1280, 720, error)) return 1;
	if (playback.next(2779, true, dueEvent, available, error) || playback.active()
		|| playback.completedNormally()
		|| error.find("missed a scheduled simulation tick") == std::string::npos) return 1;
	// A focus loss cancels active replay rather than pausing unsafe input; pending
	// UI_READY activation independently waits for fresh positive focus (UI tests).
	if (!playback.start(capsuleSchedule, "capsule-build", 1280, 720, error)) return 1;
	if (playback.next(1211, false, dueEvent, available, error) || playback.active()) return 1;
	if (!playback.start(actionStream, "test-build", 1024, 768, error)) return 1;
	if (!playback.next(100, true, dueEvent, available, error) || !available) return 1;
	if (playback.next(100, true, dueEvent, available, error) || playback.active()) return 1;
	return 0;
}
