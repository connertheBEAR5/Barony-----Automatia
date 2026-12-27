#include "automatia_ui.hpp"

#include "automatia_evidence.hpp"
#include "automatia_network_session.hpp"
#include "automatia_replay.hpp"
#include "input.hpp"
#include "main.hpp"
#include "game.hpp"
#include "menu.hpp"
#include "ui/Button.hpp"
#include "ui/Frame.hpp"
#include "ui/MainMenu.hpp"
#include "ui/Widget.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <deque>
#include <iostream>
#include <map>
#include <sstream>
#include <unordered_set>

#if defined(_WIN32) || defined(WINDOWS)
#include <conio.h>
#include <windows.h>
#include <SDL_syswm.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif

namespace AutomatiaUI
{

namespace
{

bool gEnabled = false;
bool gKeyboardEnabled = false;
bool gMouseEnabled = false;
std::string gSessionId;
std::string gInputBuffer;
std::deque<Command> gCommands;
std::string gLastUiState;
bool gHasLastUiState = false;
std::string gInjectedAction;
int gInjectedOwner = 0;
constexpr Uint8 AUTOMATIA_KEY_MARKER_A = 0xA7;
constexpr Uint8 AUTOMATIA_KEY_MARKER_B = 0x5D;
constexpr Uint8 AUTOMATIA_REPLAY_KEY_MARKER_A = 0xA7;
constexpr Uint8 AUTOMATIA_REPLAY_KEY_MARKER_B = 0x5E;
constexpr std::size_t MAX_AUTOMATIA_HELD_KEYS = 32;
KeyboardKeyState gKeyboardState;
std::unordered_set<SDL_Keycode> gOwnedKeys;
std::map<SDL_Keycode, KeyTapDeadline> gTapReleaseFrames;
std::map<SDL_Keycode, std::string> gKeyboardRequestIds;
Json gRecentKeyboardConsumptions = Json::array();
std::unordered_set<Uint8> gOwnedMouseButtons;
std::map<Uint8, std::uint64_t> gMouseTapReleaseFrames;
int gMouseX = 0;
int gMouseY = 0;
std::uint64_t gFrameSequence = 0;
bool gUiReadyEmitted = false;
bool gFocusLostEventObserved = false;
bool gDiagnosticRestoreMode = false;
std::uint64_t gReplayOriginEventsDispatched = 0;
std::uint64_t gReplayOriginEventsConsumed = 0;
std::string gDiagnosticCapsuleIdentity;
bool gDiagnosticActionStreamPresent = false;
std::string gDiagnosticNativeRestoreStatus = "NOT_STARTED";
std::string gDiagnosticNativeRestoreDetail;
FocusTransitionHistory gFocusHistory;
AutomatiaReplay::ActionStreamRecorder gActionStreamRecorder;
Json gLastValidRecordingState;
Json gPreviousRecordingMap;
std::string gRecordingCapsuleName;
std::uint64_t gRecordingCheckpointTick = 0;
bool gRecordingFailurePersisted = false;
AutomatiaReplay::ActionStreamPlayback gActionStreamPlayback;
std::unordered_set<SDL_Keycode> gPlaybackHeldKeys;
std::unordered_set<Uint8> gPlaybackHeldMouseButtons;
struct PendingPlaybackKeyConsumption
{
	std::uint64_t sequence = 0;
	std::uint64_t checkpointTick = 0;
	std::uint64_t expectedTick = 0;
	std::uint64_t expectedFrame = 0;
	SDL_Keycode key = SDLK_UNKNOWN;
	bool down = false;
};
std::deque<PendingPlaybackKeyConsumption> gPendingPlaybackKeyConsumptions;
struct PendingPlaybackMouseConsumption
{
	std::uint64_t sequence = 0;
	std::uint64_t checkpointTick = 0;
	std::uint64_t expectedTick = 0;
	std::uint64_t expectedFrame = 0;
	std::string type;
	std::string button;
	int x = 0;
	int y = 0;
};
std::deque<PendingPlaybackMouseConsumption> gPendingPlaybackMouseConsumptions;
bool gPendingActionStreamPlayback = false;
AutomatiaReplay::ActionStream gPendingActionStream;
std::string gPendingActionStreamBuild;
std::size_t gPlaybackExpectedEventCount = 0;
bool gPlaybackTerminalEmitted = false;
std::string gPlaybackTerminalStatus = "NOT_STARTED";
PlaybackCompletionBarrier gPlaybackCompletionBarrier;

std::string actionStreamKeyName(const int key)
{
	switch (key)
	{
	case SDLK_w: return "W"; case SDLK_a: return "A"; case SDLK_s: return "S"; case SDLK_d: return "D";
	case SDLK_SPACE: return "Space"; case SDLK_UP: return "Up"; case SDLK_DOWN: return "Down";
	case SDLK_LEFT: return "Left"; case SDLK_RIGHT: return "Right";
	case SDLK_LSHIFT: return "Left Shift"; case SDLK_RSHIFT: return "Right Shift";
	case SDLK_LCTRL: return "Left Ctrl"; case SDLK_RCTRL: return "Right Ctrl";
	case SDLK_e: return "E"; case SDLK_f: return "F"; case SDLK_q: return "Q"; case SDLK_r: return "R";
	case SDLK_TAB: return "Tab"; case SDLK_ESCAPE: return "Escape"; case SDLK_RETURN: return "Return";
	case SDLK_1: return "1"; case SDLK_2: return "2"; case SDLK_3: return "3"; case SDLK_4: return "4";
	case SDLK_5: return "5"; case SDLK_6: return "6"; case SDLK_7: return "7"; case SDLK_8: return "8"; case SDLK_9: return "9";
	default: return {};
	}
}

SDL_Keycode actionStreamKeyCode(const std::string& key)
{
	if (key == "W") return SDLK_w; if (key == "A") return SDLK_a;
	if (key == "S") return SDLK_s; if (key == "D") return SDLK_d;
	if (key == "Space") return SDLK_SPACE; if (key == "Up") return SDLK_UP;
	if (key == "Down") return SDLK_DOWN; if (key == "Left") return SDLK_LEFT;
	if (key == "Right") return SDLK_RIGHT; if (key == "Left Shift") return SDLK_LSHIFT;
	if (key == "Right Shift") return SDLK_RSHIFT; if (key == "Left Ctrl") return SDLK_LCTRL;
	if (key == "Right Ctrl") return SDLK_RCTRL; if (key == "E") return SDLK_e;
	if (key == "F") return SDLK_f; if (key == "Q") return SDLK_q; if (key == "R") return SDLK_r;
	if (key == "Tab") return SDLK_TAB; if (key == "Escape") return SDLK_ESCAPE;
	if (key == "Return") return SDLK_RETURN;
	if (key.size() == 1 && key[0] >= '1' && key[0] <= '9') return SDLK_1 + (key[0] - '1');
	return SDLK_UNKNOWN;
}

void emitProtocolRecord(const Json& record)
{
	const std::string line = "AUTOMATIA_UI " + record.dump() + "\n";
	std::fwrite(line.data(), 1, line.size(), stdout);
	std::fflush(stdout);
}

void emitDiagnosticRestoreState()
{
	if (!gDiagnosticRestoreMode) return;
	const std::string capsuleIdentity = gDiagnosticCapsuleIdentity.substr(0, 256);
	const std::string restoreDetail = gDiagnosticNativeRestoreDetail.substr(0, 512);
	emitProtocolRecord(Json{
		{"control_protocol_version", CONTROL_PROTOCOL_VERSION},
		{"type", "diagnostic_restore"},
		{"diagnostic_restore_mode", true},
		{"capsule_identity", capsuleIdentity.empty()
			? Json(nullptr) : Json(capsuleIdentity)},
		{"action_stream_present", gDiagnosticActionStreamPresent},
		{"action_stream_status", gDiagnosticActionStreamPresent
			? "INTENTIONALLY_INACTIVE" : "NO_ACTION_STREAM"},
		{"playback_queue_activated", gPendingActionStreamPlayback
			|| gActionStreamPlayback.active()},
		{"native_restore_status", gDiagnosticNativeRestoreStatus},
		{"native_restore_detail", restoreDetail},
		{"replay_origin_events_dispatched", gReplayOriginEventsDispatched},
		{"replay_origin_events_consumed", gReplayOriginEventsConsumed}
	});
}

void emitLifecycle(const LifecycleStage stage)
{
	Json event = {{"control_protocol_version", CONTROL_PROTOCOL_VERSION},
		{"type", "readiness"}, {"stage", lifecycleStageName(stage)}};
	emitProtocolRecord(event);
}

std::uint64_t monotonicMilliseconds()
{
	return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count());
}

FocusTransition sampleCurrentFocus(const char* reason)
{
	FocusTransition sample;
	sample.monotonicTimestampMs = monotonicMilliseconds();
	sample.frameNumber = gFrameSequence;
	sample.sdlWindowId = screen ? SDL_GetWindowID(screen) : 0;
	sample.sdlKeyboardFocus = screen && SDL_GetKeyboardFocus() == screen;
	sample.sdlInputFocus = screen
		&& (SDL_GetWindowFlags(screen) & SDL_WINDOW_INPUT_FOCUS) != 0;
#if defined(_WIN32) || defined(WINDOWS)
	sample.nativeCheckRequired = true;
	if (screen)
	{
		SDL_SysWMinfo windowInfo{};
		SDL_VERSION(&windowInfo.version);
		if (SDL_GetWindowWMInfo(screen, &windowInfo) == SDL_TRUE
			&& windowInfo.subsystem == SDL_SYSWM_WINDOWS
			&& windowInfo.info.win.window)
		{
			sample.nativeCheckAvailable = true;
			sample.nativeForegroundMatches = GetForegroundWindow() == windowInfo.info.win.window;
		}
	}
#endif
	sample.overallFocused = !gFocusLostEventObserved
		&& gameWindowFocusConfirmed(sample.sdlWindowId, sample.sdlKeyboardFocus,
			sample.sdlInputFocus, sample.nativeCheckRequired,
			sample.nativeCheckAvailable, sample.nativeForegroundMatches);
	sample.reason = reason ? reason : "sampled_state_change";
	return sample;
}

void persistFocusTransition(const FocusTransition& sample)
{
	auto& evidence = AutomatiaEvidence::controller();
	if (evidence.enabled() && !evidence.completed())
	{
		evidence.recordEvent("window_focus_transition", Json{
			{"tick", ticks}, {"focus", sample.toJson()}});
	}
}

void recordFocusSample(const char* reason)
{
	const FocusTransition sample = sampleCurrentFocus(reason);
	if (gFocusHistory.observe(sample))
	{
		persistFocusTransition(sample);
	}
}

Json currentFocusDiagnostics(const char* reason = "mcp_state_query")
{
	const FocusTransition sample = sampleCurrentFocus(reason);
	if (gFocusHistory.observe(sample))
	{
		persistFocusTransition(sample);
	}
	const std::uint64_t nowMs = monotonicMilliseconds();
	const std::uint64_t sampleAgeMs = nowMs >= sample.monotonicTimestampMs
		? nowMs - sample.monotonicTimestampMs : 0;
	const bool fresh = focusSampleIsFresh(nowMs, sample.monotonicTimestampMs, 1000);
	int logicalWidth = 0;
	int logicalHeight = 0;
	int drawableWidth = 0;
	int drawableHeight = 0;
	if (screen)
	{
		SDL_GetWindowSize(screen, &logicalWidth, &logicalHeight);
		SDL_GL_GetDrawableSize(screen, &drawableWidth, &drawableHeight);
	}
	return Json{
		{"game_window_id", sample.sdlWindowId},
		{"game_window_focused", sample.overallFocused},
		{"sdl_keyboard_focus_matches_game_window", sample.sdlKeyboardFocus},
		{"sdl_window_input_focus", sample.sdlInputFocus},
		{"native_foreground_check_available", sample.nativeCheckAvailable},
		{"native_foreground_matches_game_window",
			sample.nativeCheckAvailable ? Json(sample.nativeForegroundMatches) : Json(nullptr)},
		{"native_foreground_check_required", sample.nativeCheckRequired},
		{"focus_state_fresh", fresh},
		{"focus_sample_age_ms", sampleAgeMs},
		{"focus_sample_monotonic_ms", sample.monotonicTimestampMs},
		{"focus_sample_frame", sample.frameNumber},
		{"focus_history", gFocusHistory.toJson()},
		{"window_logical_size", {logicalWidth, logicalHeight}},
		{"window_drawable_size", {drawableWidth, drawableHeight}},
		{"ui_ready", gEnabled && gUiReadyEmitted}
	};
}

void emitResponse(const Command& command, bool accepted,
	const std::string& error = {}, const Json& extra = Json::object());

bool recordingPlayerAvailable()
{
	const Json state = currentGameplayStateSnapshot(!intro && !loading && !loadnextlevel);
	return state.contains("local_player") && state["local_player"].is_object()
		&& state["local_player"].contains("alive") && state["local_player"]["alive"] == true;
}

// SDL_KEYUP's game-input effect is precisely these source-aware state updates.
// Apply them synchronously on the game thread, so queue failure or catch-up
// simulation cannot prolong an owned hold. A cancelled queued down is rejected
// at consumption because it no longer belongs to gOwnedKeys.
void releaseOwnedKeyboardKey(const SDL_Keycode key, const char* reason)
{
	if (gKeyboardState.isAutomatiaDown(key))
	{
		observeKeyboardEvent(key, false, true);
		recordConsumedKeyboardEvent(key, false, false, reason);
	}
	gOwnedKeys.erase(key);
	gTapReleaseFrames.erase(key);
	gKeyboardRequestIds.erase(key);
}

bool pushKeyboardEvent(const SDL_Keycode key, const bool down, const bool replaySource = false)
{
	if (replaySource && !replayOriginInputDispatchAllowed(gDiagnosticRestoreMode)) return false;
	SDL_Event event{};
	event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
	event.key.type = event.type;
	event.key.timestamp = SDL_GetTicks();
	event.key.windowID = screen ? SDL_GetWindowID(screen) : 0;
	event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
	event.key.repeat = 0;
	event.key.padding2 = replaySource ? AUTOMATIA_REPLAY_KEY_MARKER_A : AUTOMATIA_KEY_MARKER_A;
	event.key.padding3 = replaySource ? AUTOMATIA_REPLAY_KEY_MARKER_B : AUTOMATIA_KEY_MARKER_B;
	event.key.keysym.scancode = SDL_GetScancodeFromKey(key);
	event.key.keysym.sym = key;
	event.key.keysym.mod = SDL_GetModState();
	const bool pushed = SDL_PushEvent(&event) == 1;
	if (pushed && replaySource) ++gReplayOriginEventsDispatched;
	return pushed;
}

bool pushMouseMotionEvent(const int x, const int y, const bool replaySource = false)
{
	if (replaySource && !replayOriginInputDispatchAllowed(gDiagnosticRestoreMode)) return false;
	SDL_Event event{};
	event.type = SDL_MOUSEMOTION;
	event.motion.type = SDL_MOUSEMOTION;
	event.motion.timestamp = SDL_GetTicks();
	event.motion.windowID = screen ? SDL_GetWindowID(screen) : 0;
	event.motion.which = replaySource ? AUTOMATIA_REPLAY_MOUSE_DEVICE_MARKER
		: AUTOMATIA_MOUSE_DEVICE_MARKER;
	event.motion.state = 0;
	event.motion.x = x;
	event.motion.y = y;
	// Absolute game-local placement must not generate camera/relative motion.
	event.motion.xrel = 0;
	event.motion.yrel = 0;
	const bool pushed = SDL_PushEvent(&event) == 1;
	if (pushed && replaySource) ++gReplayOriginEventsDispatched;
	return pushed;
}

bool pushMouseButtonEvent(const Uint8 button, const bool down, const int x, const int y,
	const bool replaySource = false)
{
	if (replaySource && !replayOriginInputDispatchAllowed(gDiagnosticRestoreMode)) return false;
	SDL_Event event{};
	event.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
	event.button.type = event.type;
	event.button.timestamp = SDL_GetTicks();
	event.button.windowID = screen ? SDL_GetWindowID(screen) : 0;
	event.button.which = replaySource ? AUTOMATIA_REPLAY_MOUSE_DEVICE_MARKER
		: AUTOMATIA_MOUSE_DEVICE_MARKER;
	event.button.button = button;
	event.button.state = down ? SDL_PRESSED : SDL_RELEASED;
	event.button.clicks = down ? 1 : 0;
	event.button.x = x;
	event.button.y = y;
	const bool pushed = SDL_PushEvent(&event) == 1;
	if (pushed && replaySource) ++gReplayOriginEventsDispatched;
	return pushed;
}

void releasePlaybackInputs()
{
	releaseHeldInputs(gPlaybackHeldKeys,
		[](const SDL_Keycode key) { return pushKeyboardEvent(key, false, true); });
	releaseHeldInputs(gPlaybackHeldMouseButtons,
		[](const Uint8 button) {
			return pushMouseButtonEvent(button, false, gMouseX, gMouseY, true);
		});
}

void cancelPlaybackWithCleanup()
{
	gPlaybackCompletionBarrier.cancel();
	if (gActionStreamPlayback.active() || gPendingActionStreamPlayback)
		gPlaybackTerminalStatus = "CANCELLED";
	gActionStreamPlayback.cancel();
	gPendingActionStreamPlayback = false;
	gPendingActionStream = AutomatiaReplay::ActionStream{};
	gPendingActionStreamBuild.clear();
	releasePlaybackInputs();
}

void emitActionPlaybackTerminalIfReady(const bool simulationAdvanced)
{
	if (gPlaybackTerminalEmitted || !gPlaybackCompletionBarrier.isPending())
	{
		return;
	}
	const bool countsMatch = gReplayOriginEventsDispatched == gPlaybackExpectedEventCount
		&& gReplayOriginEventsConsumed == gPlaybackExpectedEventCount
		&& gPendingPlaybackKeyConsumptions.empty()
		&& gPendingPlaybackMouseConsumptions.empty();
	const bool inputsClean = gPendingPlaybackKeyConsumptions.empty()
		&& gPendingPlaybackMouseConsumptions.empty()
		&& gPlaybackHeldKeys.empty() && gPlaybackHeldMouseButtons.empty();
	const auto completion = gPlaybackCompletionBarrier.afterDrainedPoll(
		countsMatch, inputsClean, simulationAdvanced);
	if (completion == PlaybackCompletionBarrier::Result::WAITING) return;
	gPlaybackTerminalStatus = completion == PlaybackCompletionBarrier::Result::COMPLETE
		? "COMPLETE" : "FAILED";
	gPlaybackTerminalEmitted = true;
	Json terminal{
		{"status", gPlaybackTerminalStatus},
		{"expected_event_count", gPlaybackExpectedEventCount},
		{"dispatched_event_count", gReplayOriginEventsDispatched},
		{"consumed_event_count", gReplayOriginEventsConsumed},
		{"held_key_count", gPlaybackHeldKeys.size()},
		{"held_button_count", gPlaybackHeldMouseButtons.size()},
		{"pending_release_count", gPendingPlaybackKeyConsumptions.size()
			+ gPendingPlaybackMouseConsumptions.size()},
		{"tick", ticks}, {"frame", gFrameSequence}
	};
	AutomatiaEvidence::controller().recordEvent(
		"mcp_action_stream_playback_terminal", terminal);
	Json protocolRecord = terminal;
	protocolRecord["control_protocol_version"] = CONTROL_PROTOCOL_VERSION;
	protocolRecord["type"] = "action_stream_playback";
	emitProtocolRecord(protocolRecord);
}

void dispatchActionPlaybackFrame()
{
	if (gDiagnosticRestoreMode) return;
	if (!gActionStreamPlayback.active())
	{
		if (!gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty())
			releasePlaybackInputs();
		return;
	}
	const Json focus = currentFocusDiagnostics("action_stream_playback_guard");
	const bool focused = focus.value("ui_ready", false)
		&& focus.value("game_window_focused", false)
		&& focus.value("focus_state_fresh", false);
	for (std::size_t dispatched = 0;
		dispatched < AutomatiaReplay::MAX_ACTION_STREAM_EVENTS;
		++dispatched)
	{
		AutomatiaReplay::ActionEvent event;
		bool available = false;
		std::string error;
		if (!gActionStreamPlayback.next(ticks, focused, event, available, error))
		{
			cancelPlaybackWithCleanup();
			emitProtocolRecord(Json{{"type", "action_stream_playback"}, {"status", "stopped"}, {"reason", error}});
			AutomatiaEvidence::controller().recordEvent("mcp_action_stream_replay_cancelled", Json{
				{"reason", error}, {"owned_session_id", gSessionId},
				{"tick", ticks}, {"frame", gFrameSequence},
				{"cleanup_pending", !gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty()}});
			return;
		}
		if (!available)
		{
			if (!gActionStreamPlayback.active())
			{
				releasePlaybackInputs();
				if (gActionStreamPlayback.completedNormally())
					gPlaybackCompletionBarrier.begin();
			}
			return;
		}
		AutomatiaReplay::ActionPlaybackDispatch plan;
		if (!AutomatiaReplay::makeActionPlaybackDispatch(event, plan, error))
		{
			Json failureRecord;
			if (!dispatchActionStreamPush(replayOriginInputDispatchAllowed(gDiagnosticRestoreMode),
				[] { return false; }, event.sequence,
				"replay event could not be translated: " + error,
				cancelPlaybackWithCleanup, [] {
					return !gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty();
				}, failureRecord))
			{
				emitProtocolRecord(failureRecord);
				AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_rejected", Json{
					{"sequence", event.sequence}, {"reason", error},
					{"tick", ticks}, {"frame", gFrameSequence}});
			}
			return;
		}
		const std::uint64_t checkpointTick = gActionStreamPlayback.checkpointTick();
		const std::uint64_t checkpointOffset = event.tick - checkpointTick;
		if (plan.kind == AutomatiaReplay::ActionPlaybackDispatchKind::KEY)
		{
			const SDL_Keycode key = actionStreamKeyCode(plan.key);
			if (key == SDLK_UNKNOWN)
			{
				Json failureRecord;
				if (!dispatchActionStreamPush(replayOriginInputDispatchAllowed(gDiagnosticRestoreMode),
					[] { return false; }, plan.sequence,
					"replay key could not be translated", cancelPlaybackWithCleanup, [] {
						return !gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty();
					}, failureRecord)) emitProtocolRecord(failureRecord);
				return;
			}
			Json failureRecord;
			AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_queued", Json{
			{"sequence", plan.sequence}, {"type", plan.down ? "key_down" : "key_up"},
			{"key", plan.key}, {"checkpoint_tick", checkpointTick},
			{"expected_source_tick", event.tick}, {"checkpoint_relative_offset", checkpointOffset},
			{"expected_source_frame", event.frame},
				{"timing_aligned", ticks == event.tick},
				{"tick", ticks}, {"frame", gFrameSequence}});
			if (!dispatchActionStreamPush(replayOriginInputDispatchAllowed(gDiagnosticRestoreMode),
				[&] { return pushKeyboardEvent(key, plan.down, true); },
				plan.sequence, "SDL event queue rejected replay input",
				cancelPlaybackWithCleanup, [] {
					return !gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty();
				}, failureRecord))
			{
				emitProtocolRecord(failureRecord);
				AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_rejected", Json{
					{"sequence", plan.sequence}, {"type", plan.down ? "key_down" : "key_up"},
					{"key", plan.key}, {"reason", failureRecord.value("reason", "dispatch failed")},
					{"tick", ticks}, {"frame", gFrameSequence}});
				return;
			}
			gPendingPlaybackKeyConsumptions.push_back({plan.sequence, checkpointTick,
				event.tick, event.frame, key, plan.down});
			if (plan.down) gPlaybackHeldKeys.insert(key);
			else gPlaybackHeldKeys.erase(key);
			AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_dispatched", Json{
				{"sequence", plan.sequence}, {"type", plan.down ? "key_down" : "key_up"},
			{"key", plan.key}, {"checkpoint_tick", checkpointTick},
			{"expected_source_tick", event.tick}, {"checkpoint_relative_offset", checkpointOffset},
			{"expected_source_frame", event.frame},
				{"timing_aligned", ticks == event.tick},
				{"tick", ticks}, {"frame", gFrameSequence}});
		}
		else if (plan.kind == AutomatiaReplay::ActionPlaybackDispatchKind::MOUSE_MOVE)
		{
			AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_queued", Json{
				{"sequence", plan.sequence}, {"type", "mouse_move"},
				{"x", plan.x}, {"y", plan.y},
			{"checkpoint_tick", checkpointTick}, {"expected_source_tick", event.tick},
			{"expected_source_frame", event.frame},
				{"checkpoint_relative_offset", checkpointOffset},
				{"timing_aligned", ticks == event.tick},
				{"tick", ticks}, {"frame", gFrameSequence}});
			Json failureRecord;
			if (!dispatchActionStreamPush(replayOriginInputDispatchAllowed(gDiagnosticRestoreMode),
				[&] { return pushMouseMotionEvent(plan.x, plan.y, true); },
				plan.sequence, "SDL event queue rejected replay input",
				cancelPlaybackWithCleanup, [] {
					return !gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty();
				}, failureRecord))
			{
				emitProtocolRecord(failureRecord);
				AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_rejected", Json{
					{"sequence", plan.sequence}, {"type", "mouse_move"},
					{"reason", failureRecord.value("reason", "dispatch failed")},
					{"tick", ticks}, {"frame", gFrameSequence}});
				return;
			}
			gMouseX = plan.x; gMouseY = plan.y;
			gPendingPlaybackMouseConsumptions.push_back({plan.sequence, checkpointTick,
				event.tick, event.frame, "mouse_move", {}, plan.x, plan.y});
			AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_dispatched", Json{
				{"sequence", plan.sequence}, {"type", "mouse_move"},
				{"x", plan.x}, {"y", plan.y},
			{"checkpoint_tick", checkpointTick}, {"expected_source_tick", event.tick},
			{"expected_source_frame", event.frame},
				{"checkpoint_relative_offset", checkpointOffset},
				{"timing_aligned", ticks == event.tick},
				{"tick", ticks}, {"frame", gFrameSequence}});
		}
		else
		{
			const Uint8 button = plan.button == "left" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;
			AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_queued", Json{
				{"sequence", plan.sequence}, {"type", plan.down ? "mouse_button_down" : "mouse_button_up"},
				{"button", plan.button}, {"x", plan.x}, {"y", plan.y},
			{"checkpoint_tick", checkpointTick}, {"expected_source_tick", event.tick},
			{"expected_source_frame", event.frame},
				{"checkpoint_relative_offset", checkpointOffset},
				{"timing_aligned", ticks == event.tick},
				{"tick", ticks}, {"frame", gFrameSequence}});
			Json failureRecord;
			if (!dispatchActionStreamPush(replayOriginInputDispatchAllowed(gDiagnosticRestoreMode),
				[&] {
				return pushMouseButtonEvent(button, plan.down, plan.x, plan.y, true);
			}, plan.sequence, "SDL event queue rejected replay input",
				cancelPlaybackWithCleanup, [] {
					return !gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty();
				}, failureRecord))
			{
				emitProtocolRecord(failureRecord);
				AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_rejected", Json{
					{"sequence", plan.sequence}, {"type", plan.down ? "mouse_button_down" : "mouse_button_up"},
					{"reason", failureRecord.value("reason", "dispatch failed")},
					{"tick", ticks}, {"frame", gFrameSequence}});
				return;
			}
			gMouseX = plan.x; gMouseY = plan.y;
			if (plan.down) gPlaybackHeldMouseButtons.insert(button);
			else gPlaybackHeldMouseButtons.erase(button);
			gPendingPlaybackMouseConsumptions.push_back({plan.sequence, checkpointTick,
				event.tick, event.frame,
				plan.down ? "mouse_button_down" : "mouse_button_up",
				plan.button, plan.x, plan.y});
			AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_dispatched", Json{
				{"sequence", plan.sequence}, {"type", plan.down ? "mouse_button_down" : "mouse_button_up"},
				{"button", plan.button}, {"x", plan.x}, {"y", plan.y},
			{"checkpoint_tick", checkpointTick}, {"expected_source_tick", event.tick},
			{"expected_source_frame", event.frame},
				{"checkpoint_relative_offset", checkpointOffset},
				{"timing_aligned", ticks == event.tick},
				{"tick", ticks}, {"frame", gFrameSequence}});
		}
	}
}

void activatePendingActionStreamPlayback()
{
	if (!gPendingActionStreamPlayback) return;
	// Restore runs before the first UI frame and the process may not yet own
	// foreground focus. Keep the validated stream pending until a fresh positive
	// focus sample exists; startActionStreamPlayback remains the authoritative
	// authorization, ownership, single-player, UI_READY, and focus gate.
	const Json focus = currentFocusDiagnostics("action_stream_playback_pending_guard");
	if (!actionStreamPlaybackCanActivatePendingInMode(gDiagnosticRestoreMode,
		focus.value("ui_ready", false),
		focus.value("game_window_focused", false),
		focus.value("focus_state_fresh", false))) return;
	AutomatiaReplay::ActionStream stream = std::move(gPendingActionStream);
	std::string buildIdentity = std::move(gPendingActionStreamBuild);
	gPendingActionStreamPlayback = false;
	gPendingActionStream = AutomatiaReplay::ActionStream{};
	gPendingActionStreamBuild.clear();
	std::string error;
	if (!startActionStreamPlayback(stream, buildIdentity, error))
	{
		AutomatiaEvidence::controller().recordEvent("mcp_action_stream_replay_blocked", Json{
			{"reason", error}, {"owned_session_id", gSessionId}, {"tick", ticks},
			{"frame", gFrameSequence}});
		return;
	}
	AutomatiaEvidence::controller().recordEvent("mcp_action_stream_replay_started", Json{
		{"owned_session_id", gSessionId}, {"recorded_session_id", stream.sessionId},
		{"recorded_build_identity", stream.buildIdentity},
		{"playback_clock", "checkpoint_absolute_simulation_ticks"},
		{"event_count", stream.events.size()}, {"checkpoint_tick", stream.checkpointTick},
		{"ui_ready", focus.value("ui_ready", false)},
		{"game_window_focused", focus.value("game_window_focused", false)},
		{"focus_state_fresh", focus.value("focus_state_fresh", false)},
		{"sdl_keyboard_focus_matches_game_window",
			focus.value("sdl_keyboard_focus_matches_game_window", false)},
		{"sdl_window_input_focus", focus.value("sdl_window_input_focus", false)},
		{"native_foreground_check_required",
			focus.value("native_foreground_check_required", false)},
		{"native_foreground_check_available",
			focus.value("native_foreground_check_available", false)},
		{"native_foreground_matches_game_window",
			focus.value("native_foreground_matches_game_window", false)},
		{"activation_tick", ticks}, {"tick", ticks}, {"frame", gFrameSequence}});
}

bool parseBoundedInteger(const std::string& value, int& output)
{
	if (value.empty() || value.size() > 6) return false;
	try
	{
		std::size_t parsed = 0;
		const int converted = std::stoi(value, &parsed, 10);
		if (parsed != value.size() || converted < 0 || converted > 16384) return false;
		output = converted;
		return true;
	}
	catch (const std::exception&)
	{
		return false;
	}
}

bool parseMousePayload(const Command& command, Uint8& button, int& x, int& y,
	std::string& error)
{
	std::istringstream arguments(command.argument);
	std::vector<std::string> values;
	std::string value;
	while (arguments >> value)
	{
		if (values.size() >= 3)
		{
			error = "mouse command has too many arguments";
			return false;
		}
		values.push_back(value);
	}
	const bool needsButton = command.kind == CommandKind::MOUSE_DOWN
		|| command.kind == CommandKind::MOUSE_UP || command.kind == CommandKind::MOUSE_CLICK;
	if (needsButton)
	{
		if (values.empty() || (values[0] != "left" && values[0] != "right"))
		{
			error = "mouse button must be left or right";
			return false;
		}
		button = values[0] == "left" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;
		values.erase(values.begin());
	}
	const bool needsCoordinates = command.kind != CommandKind::MOUSE_UP;
	if (needsCoordinates)
	{
		if (values.size() != 2 || !parseBoundedInteger(values[0], x)
			|| !parseBoundedInteger(values[1], y))
		{
			error = "mouse coordinates must be bounded non-negative integers";
			return false;
		}
	}
	else if (!values.empty())
	{
		error = "mouse_up accepts only a button name";
		return false;
	}
	return true;
}

void persistMouseEvent(const char* stage, const char* eventType, const Uint8 button,
	const int x, const int y, const bool accepted)
{
	auto& evidence = AutomatiaEvidence::controller();
	if (!evidence.enabled() || evidence.completed()) return;
	const char* buttonName = button == SDL_BUTTON_LEFT ? "left"
		: button == SDL_BUTTON_RIGHT ? "right" : "none";
	evidence.recordEvent("mouse_input", Json{
		{"session_id", gSessionId.empty() ? Json(nullptr) : Json(gSessionId)},
		{"tick", ticks}, {"frame", gFrameSequence}, {"sdl_window_id", screen ? SDL_GetWindowID(screen) : 0},
		{"stage", stage},
		{"event_type", eventType}, {"button", buttonName},
		{"x_window_logical", x}, {"y_window_logical", y},
		{"accepted", accepted}, {"source", "automatia_game_window_sdl"}
	});
}

bool physicalKeyIsDown(const SDL_Keycode key)
{
	if (gKeyboardState.isPhysicalDown(key)) return true;
	const SDL_Scancode scancode = SDL_GetScancodeFromKey(key);
	if (scancode == SDL_SCANCODE_UNKNOWN) return false;
	int count = 0;
	const Uint8* state = SDL_GetKeyboardState(&count);
	return state && scancode >= 0 && scancode < count && state[scancode] != 0;
}

Json keyboardStateDocument()
{
	std::vector<SDL_Keycode> keys(gOwnedKeys.begin(), gOwnedKeys.end());
	for (const auto key : gKeyboardState.automatiaKeys())
	{
		if (std::find(keys.begin(), keys.end(), static_cast<SDL_Keycode>(key)) == keys.end())
			keys.push_back(static_cast<SDL_Keycode>(key));
	}
	std::sort(keys.begin(), keys.end());
	Json held = Json::array();
	for (const SDL_Keycode key : keys)
	{
		const char* name = SDL_GetKeyName(key);
		held.push_back(Json{
			{"key", name ? name : ""},
			{"automatia_owned", gOwnedKeys.count(key) != 0},
			{"automatia_down", gKeyboardState.isAutomatiaDown(key)},
			{"physical_down", gKeyboardState.isPhysicalDown(key)},
			{"input_down", Input::keys[key]},
			{"keystatus_down", keystatus[key]}
		});
	}
	return Json{{"enabled", gKeyboardEnabled}, {"held", held}};
}

Json mouseStateDocument()
{
	std::vector<Uint8> buttons(gOwnedMouseButtons.begin(), gOwnedMouseButtons.end());
	std::sort(buttons.begin(), buttons.end());
	Json held = Json::array();
	for (const Uint8 button : buttons)
	{
		held.push_back(button == SDL_BUTTON_LEFT ? "left"
			: button == SDL_BUTTON_RIGHT ? "right" : "unknown");
	}
	return Json{{"enabled", gMouseEnabled}, {"held_buttons", held},
		{"coordinate_space", "SDL_WINDOW_LOGICAL"},
		{"x", gMouseX}, {"y", gMouseY}};
}

bool resolveKey(const Command& command, SDL_Keycode& key, std::string& error)
{
	key = SDL_GetKeyFromName(command.argument.c_str());
	if (key == SDLK_UNKNOWN)
	{
		error = "unknown SDL key name";
		return false;
	}
	return true;
}

void handleKeyboardCommand(const Command& command)
{
	const bool releaseCommand = command.kind == CommandKind::KEY_UP
		|| command.kind == CommandKind::KEY_RELEASE_ALL;
	const bool commandAllowed = releaseCommand
		? keyboardReleaseAllowed(gEnabled, gKeyboardEnabled)
		: keyboardCommandsEnabled(gEnabled, gKeyboardEnabled);
	if (!commandAllowed)
	{
		emitResponse(command, false, "keyboard control is disabled");
		return;
	}
	if (command.kind == CommandKind::KEY_RELEASE_ALL)
	{
		std::vector<SDL_Keycode> keys(gOwnedKeys.begin(), gOwnedKeys.end());
		std::sort(keys.begin(), keys.end());
		bool accepted = true;
		for (const SDL_Keycode key : keys)
		{
			releaseOwnedKeyboardKey(key, "runtime_release_all");
		}
		emitResponse(command, accepted,
			accepted ? std::string{} : "SDL rejected one or more key-up events",
			Json{{"released_count", keys.size()}, {"source", "automatia_debug_keyboard"},
				{"tick", ticks}});
		return;
	}
	// SDL_PushEvent is process-local, but refuse new presses unless the owned
	// Barony window is the focused SDL keyboard target. Releases remain allowed
	// while unfocused so stale held input can always be cleared.
	const Json focus = currentFocusDiagnostics();
	const bool windowFocused = focus.at("game_window_focused").get<bool>();
	const bool uiReady = focus.at("ui_ready").get<bool>();
	const bool focusFresh = focus.at("focus_state_fresh").get<bool>();
	if ((command.kind == CommandKind::KEY_DOWN || command.kind == CommandKind::KEY_TAP)
		&& !keyboardPressAllowed(gEnabled, gKeyboardEnabled, uiReady, windowFocused, focusFresh))
	{
		Json diagnostic = focus;
		diagnostic["source"] = "automatia_debug_keyboard";
		diagnostic["tick"] = ticks;
		emitResponse(command, false,
			!uiReady ? "AutomatiaUI is not ready" : !focusFresh
				? "game-window focus sample is stale"
				: "game window does not have confirmed keyboard focus", diagnostic);
		return;
	}

	SDL_Keycode key = SDLK_UNKNOWN;
	std::string error;
	if (!resolveKey(command, key, error))
	{
		emitResponse(command, false, error, Json{{"key_name", command.argument},
			{"source", "automatia_debug_keyboard"}, {"tick", ticks}});
		return;
	}
	const char* canonicalName = SDL_GetKeyName(key);
	const std::string keyName = canonicalName ? canonicalName : command.argument;
	if (command.kind == CommandKind::KEY_DOWN || command.kind == CommandKind::KEY_TAP)
	{
		if ((gActionStreamRecorder.active() || gActionStreamRecorder.failed())
			&& (gActionStreamRecorder.failed() || command.kind != CommandKind::KEY_TAP || gRecordingFailurePersisted || !recordingPlayerAvailable()))
		{
			emitResponse(command, false,
				"recording requires an atomic key_tap and an available living local player");
			return;
		}
		if (::command || inputstr != nullptr || SDL_IsTextInputActive())
		{
			emitResponse(command, false,
				"keyboard injection is blocked while text input is active",
				Json{{"key", keyName}, {"source", "automatia_debug_keyboard"}, {"tick", ticks}});
			return;
		}
		if (command.kind == CommandKind::KEY_TAP && gOwnedKeys.count(key))
		{
			emitResponse(command, false, "key is already held by Automatia",
				Json{{"key", keyName}, {"source", "automatia_debug_keyboard"}, {"tick", ticks}});
			return;
		}
		if (!gOwnedKeys.count(key) && physicalKeyIsDown(key))
		{
			emitResponse(command, false, "key is already held by the physical keyboard",
				Json{{"key", keyName}, {"source", "automatia_debug_keyboard"}, {"tick", ticks}});
			return;
		}
		if (!gOwnedKeys.count(key))
		{
			if (gOwnedKeys.size() >= MAX_AUTOMATIA_HELD_KEYS)
			{
				emitResponse(command, false, "Automatia held-key limit reached",
					Json{{"key", keyName}, {"source", "automatia_debug_keyboard"}, {"tick", ticks}});
				return;
			}
			if (!pushKeyboardEvent(key, true))
			{
				emitResponse(command, false, "SDL rejected the key-down event",
					Json{{"key", keyName}, {"source", "automatia_debug_keyboard"}, {"tick", ticks}});
				return;
			}
			gOwnedKeys.insert(key);
		}
		gKeyboardRequestIds[key] = command.requestId;
		if (command.kind == CommandKind::KEY_TAP)
			gTapReleaseFrames[key] = KeyTapDeadline{ticks, gFrameSequence, monotonicMilliseconds()};
		else
			gTapReleaseFrames.erase(key);
		emitResponse(command, true, {}, Json{{"key", keyName},
			{"phase", command.kind == CommandKind::KEY_TAP ? "tap_queued" : "down_queued"},
			{"consumed", false}, {"maximum_simulation_ticks", command.kind == CommandKind::KEY_TAP ? Json(2) : Json(nullptr)},
			{"source", "automatia_debug_keyboard"}, {"tick", ticks}});
		return;
	}

	if (!gOwnedKeys.count(key))
	{
		emitResponse(command, true, {}, Json{{"key", keyName}, {"phase", "up_already"},
			{"source", "automatia_debug_keyboard"}, {"tick", ticks}});
		return;
	}
	if (!pushKeyboardEvent(key, false))
	{
		emitResponse(command, false, "SDL rejected the key-up event",
			Json{{"key", keyName}, {"source", "automatia_debug_keyboard"}, {"tick", ticks}});
		return;
	}
	gOwnedKeys.erase(key);
	gTapReleaseFrames.erase(key);
	emitResponse(command, true, {}, Json{{"key", keyName}, {"phase", "up_queued"},
		{"source", "automatia_debug_keyboard"}, {"tick", ticks}});
}

void releaseOwnedMouseButtons(const Command* command)
{
	std::vector<Uint8> buttons(gOwnedMouseButtons.begin(), gOwnedMouseButtons.end());
	std::sort(buttons.begin(), buttons.end());
	bool accepted = true;
	std::size_t released = 0;
	for (const Uint8 button : buttons)
	{
		if (pushMouseButtonEvent(button, false, gMouseX, gMouseY))
		{
			gOwnedMouseButtons.erase(button);
			gMouseTapReleaseFrames.erase(button);
			++released;
			persistMouseEvent("EVENT_QUEUED", "button_up", button, gMouseX, gMouseY, true);
		}
		else
		{
			accepted = false;
			persistMouseEvent("EVENT_REJECTED", "button_up", button, gMouseX, gMouseY, false);
		}
	}
	if (command)
	{
		emitResponse(*command, accepted,
			accepted ? std::string{} : "SDL rejected one or more mouse-button releases",
			Json{{"phase", accepted ? "release_queued" : "release_incomplete"},
				{"released_count", released}, {"source", "automatia_game_window_sdl"},
				{"tick", ticks}});
	}
}

void handleMouseCommand(const Command& command)
{
	const bool releaseCommand = command.kind == CommandKind::MOUSE_UP
		|| command.kind == CommandKind::MOUSE_RELEASE_ALL;
	if (releaseCommand ? !mouseReleaseAllowed(gEnabled, gMouseEnabled)
		: !mouseCommandsEnabled(gEnabled, gMouseEnabled))
	{
		emitResponse(command, false, "mouse control is disabled",
			Json{{"source", "automatia_game_window_sdl"}, {"tick", ticks}});
		return;
	}
	if (command.kind == CommandKind::MOUSE_RELEASE_ALL)
	{
		releaseOwnedMouseButtons(&command);
		return;
	}

	Uint8 button = 0;
	int x = gMouseX;
	int y = gMouseY;
	std::string error;
	if (!parseMousePayload(command, button, x, y, error))
	{
		persistMouseEvent("COMMAND_REJECTED", "invalid", button, x, y, false);
		emitResponse(command, false, error,
			Json{{"source", "automatia_game_window_sdl"}, {"tick", ticks}});
		return;
	}
	int width = 0;
	int height = 0;
	if (!screen || SDL_GetWindowID(screen) == 0)
	{
		emitResponse(command, false, "owned SDL game window is unavailable");
		return;
	}
	SDL_GetWindowSize(screen, &width, &height);
	if (command.kind != CommandKind::MOUSE_UP
		&& !mouseCoordinatesInBounds(x, y, width, height))
	{
		persistMouseEvent("COMMAND_REJECTED", "out_of_bounds", button, x, y, false);
		emitResponse(command, false, "mouse coordinates are outside the owned game window",
			Json{{"window_logical_width", width}, {"window_logical_height", height},
				{"source", "automatia_game_window_sdl"}, {"tick", ticks}});
		return;
	}

	if (command.kind == CommandKind::MOUSE_UP)
	{
		if (!gOwnedMouseButtons.count(button))
		{
			emitResponse(command, true, {}, Json{{"phase", "up_already"},
				{"button", button == SDL_BUTTON_LEFT ? "left" : "right"},
				{"source", "automatia_game_window_sdl"}, {"tick", ticks}});
			return;
		}
		if (!pushMouseButtonEvent(button, false, gMouseX, gMouseY))
		{
			persistMouseEvent("EVENT_REJECTED", "button_up", button, gMouseX, gMouseY, false);
			emitResponse(command, false, "SDL rejected the mouse-button release");
			return;
		}
		gOwnedMouseButtons.erase(button);
		gMouseTapReleaseFrames.erase(button);
		persistMouseEvent("EVENT_QUEUED", "button_up", button, gMouseX, gMouseY, true);
		emitResponse(command, true, {}, Json{{"phase", "up_queued"},
			{"button", button == SDL_BUTTON_LEFT ? "left" : "right"},
			{"event_consumed", false}, {"tick", ticks}});
		return;
	}

	const Json focus = currentFocusDiagnostics();
	const bool focusAllowed = mousePressAllowed(gEnabled, gMouseEnabled,
		focus.at("ui_ready").get<bool>(), focus.at("game_window_focused").get<bool>(),
		focus.at("focus_state_fresh").get<bool>());
	if (!focusAllowed)
	{
		persistMouseEvent("COMMAND_REJECTED", "focus_guard", button, x, y, false);
		Json diagnostic = focus;
		diagnostic["source"] = "automatia_game_window_sdl";
		diagnostic["tick"] = ticks;
		emitResponse(command, false, !focus.value("ui_ready", false)
			? "AutomatiaUI is not ready"
			: !focus.value("focus_state_fresh", false)
				? "game-window focus sample is stale"
				: "game window does not have confirmed SDL/native focus", diagnostic);
		return;
	}
	if ((command.kind == CommandKind::MOUSE_DOWN || command.kind == CommandKind::MOUSE_CLICK)
		&& gOwnedMouseButtons.count(button))
	{
		emitResponse(command, false, "mouse button is already held by Automatia",
			Json{{"button", button == SDL_BUTTON_LEFT ? "left" : "right"}, {"tick", ticks}});
		return;
	}
	if ((command.kind == CommandKind::MOUSE_DOWN || command.kind == CommandKind::MOUSE_CLICK)
		&& gOwnedMouseButtons.size() >= 2)
	{
		emitResponse(command, false, "Automatia held-mouse-button limit reached");
		return;
	}
	if (!pushMouseMotionEvent(x, y))
	{
		persistMouseEvent("EVENT_REJECTED", "motion", button, x, y, false);
		emitResponse(command, false, "SDL rejected the game-window mouse-motion event");
		return;
	}
	gMouseX = x;
	gMouseY = y;
	persistMouseEvent("EVENT_QUEUED", "motion", 0, x, y, true);
	if (command.kind == CommandKind::MOUSE_MOVE)
	{
		emitResponse(command, true, {}, Json{{"phase", "motion_queued"},
			{"event_consumed", false}, {"coordinate_space", "SDL_WINDOW_LOGICAL"},
			{"x", x}, {"y", y}, {"window_logical_width", width},
			{"window_logical_height", height}, {"source", "automatia_game_window_sdl"},
			{"tick", ticks}});
		return;
	}
	if (!pushMouseButtonEvent(button, true, x, y))
	{
		persistMouseEvent("EVENT_REJECTED", "button_down", button, x, y, false);
		emitResponse(command, false, "SDL rejected the game-window mouse-button event");
		return;
	}
	gOwnedMouseButtons.insert(button);
	persistMouseEvent("EVENT_QUEUED", "button_down", button, x, y, true);
	if (command.kind == CommandKind::MOUSE_CLICK)
	{
		gMouseTapReleaseFrames[button] = gFrameSequence + 2;
	}
	emitResponse(command, true, {}, Json{{"phase", command.kind == CommandKind::MOUSE_CLICK
			? "click_down_queued_release_scheduled" : "down_queued"},
		{"event_consumed", false}, {"button", button == SDL_BUTTON_LEFT ? "left" : "right"},
		{"coordinate_space", "SDL_WINDOW_LOGICAL"}, {"x", x}, {"y", y},
		{"window_logical_width", width}, {"window_logical_height", height},
		{"source", "automatia_game_window_sdl"}, {"tick", ticks}});
}

std::string normalizeIdPart(const std::string& value)
{
	std::string result;
	for (const unsigned char character : value)
	{
		if (std::isalnum(character))
		{
			result.push_back(static_cast<char>(std::toupper(character)));
		}
		else if (result.empty() || result.back() != '_')
		{
			result.push_back('_');
		}
	}
	while (!result.empty() && result.back() == '_')
	{
		result.pop_back();
	}
	return result;
}

std::string stableWidgetId(const UiState& state, const std::string& widget)
{
	if (widget == "button" && state.screen == "TITLE_SCREEN")
	{
		return "TITLE_SCREEN.START";
	}
	if (widget == "Play Game") return "MAIN_MENU.SINGLE_PLAYER";
	if (widget == "Multiplayer") return "MAIN_MENU.MULTIPLAYER";
	if (widget == "Settings")
	{
		return state.screen == "PAUSE" ? "PAUSE.SETTINGS" : "MAIN_MENU.SETTINGS";
	}
	if (widget == "Adventure Archives") return "MAIN_MENU.ADVENTURE_ARCHIVES";
	if (widget == "Quit") return "MAIN_MENU.QUIT";
	if (widget == "Editor") return "MAIN_MENU.EDITOR";
	if (widget == "Back to Game") return "PAUSE.RESUME";
	if (widget == "Quit to Main Menu") return "PAUSE.QUIT_TO_MAIN_MENU";
	const std::string part = normalizeIdPart(widget);
	if (part.empty()) return {};
	return state.screen + "." + part;
}

std::string widgetPath(const Widget* widget, std::vector<std::string>& path)
{
	path.clear();
	for (const Widget* current = widget; current; current = current->getParent())
	{
		if (current->getName() && *current->getName())
		{
			path.emplace_back(current->getName());
		}
	}
	std::reverse(path.begin(), path.end());
	return widget && widget->getName() ? widget->getName() : std::string{};
}

UiState buildState()
{
	UiState state;
	state.context = MainMenu::main_menu_frame ? "MENU" : "GAME";
	state.screen = MainMenu::main_menu_frame ? "MAIN_MENU" : "GAME";

	if (MainMenu::main_menu_frame)
	{
		if (MainMenu::main_menu_frame->findFrame("start"))
		{
			state.screen = "TITLE_SCREEN";
		}
		else if (MainMenu::main_menu_frame->findFrame("settings"))
		{
			state.screen = "SETTINGS";
		}
		else if (gamePaused)
		{
			state.screen = "PAUSE";
		}
		else if (MainMenu::main_menu_frame->findFrame("lobby"))
		{
			state.screen = "MULTIPLAYER";
		}

		if (auto* dimmer = MainMenu::main_menu_frame->findFrame("dimmer"))
		{
			state.modal = "DIMMER";
			for (const Widget* child : dimmer->getWidgets())
			{
				if (child->getName() && *child->getName())
				{
					state.modal = child->getName();
					break;
				}
			}
		}

		const int owner = MainMenu::getMenuOwner();
		const Widget* selected = MainMenu::main_menu_frame->findSelectedWidget(owner);
		if (selected)
		{
			state.selectedItem = selected->getName() ? selected->getName() : "";
			widgetPath(selected, state.menuPath);
			state.focusedWidget = stableWidgetId(state, state.selectedItem);
		}
		state.keyboardNavigation =
			Input::inputs[owner].getPlayerControlType()
			== Input::PLAYER_CONTROLLED_BY_KEYBOARD;
		state.mouseRequired = selected == nullptr;
		if (state.screen == "SETTINGS")
		{
			static const struct
			{
				const char* name;
				const char* id;
			} settingsTabs[] = {
				{"General", "GENERAL"}, {"Video", "VIDEO"},
				{"Audio", "AUDIO"}, {"Controls", "CONTROLS"},
				{"Online", "ONLINE"}, {"Game", "GAME"}
			};
			if (Frame* settings = MainMenu::main_menu_frame->findFrame("settings"))
			{
				for (const auto& tab : settingsTabs)
				{
					const Button* button = settings->findButton(tab.name);
					if (button && std::string(button->getBackground())
						== "*images/ui/Main Menus/Settings/Settings_Button_SubTitleSelect00.png")
					{
						state.tab = tab.id;
						break;
					}
				}
			}
		}
	}
	else
	{
		state.keyboardNavigation =
			Input::inputs[clientnum].getPlayerControlType()
			== Input::PLAYER_CONTROLLED_BY_KEYBOARD;
		state.mouseRequired = false;
	}
	state.textInput = inputstr != nullptr || command;
	return state;
}

Json currentStateDocument()
{
	return uiStateToJson(buildState());
}

void emitResponse(const Command& command, const bool accepted,
	const std::string& error, const Json& extra)
{
	Json response = {
		{"control_protocol_version", CONTROL_PROTOCOL_VERSION},
		{"type", "response"},
		{"command", commandName(command.kind)},
		{"accepted", accepted}
	};
	if (!command.requestId.empty()) response["request_id"] = command.requestId;
	if (!error.empty()) response["error"] = error;
	for (const auto& item : extra.items()) response[item.key()] = item.value();
	emitProtocolRecord(response);
	if (AutomatiaEvidence::controller().enabled())
	{
		AutomatiaEvidence::controller().recordEvent(
			"ui_command", Json{{"tick", ticks}, {"response", response}});
	}
}

void emitParseError(const std::string& error)
{
	Command command;
	command.kind = CommandKind::UNKNOWN;
	emitResponse(command, false, error);
}

void enqueueLine(const std::string& line)
{
	std::string error;
	Command command = parseCommand(line, error);
	if (!error.empty())
	{
		emitParseError(error);
		return;
	}
	gCommands.push_back(std::move(command));
}

void consumeInputBytes(const char* bytes, const std::size_t count)
{
	for (std::size_t index = 0; index < count; ++index)
	{
		const char character = bytes[index];
		if (character == '\n')
		{
			enqueueLine(gInputBuffer);
			gInputBuffer.clear();
		}
		else if (character != '\r')
		{
			if (gInputBuffer.size() < 512) gInputBuffer.push_back(character);
		}
	}
}

void pollInput()
{
#if defined(_WIN32) || defined(WINDOWS)
	HANDLE handle = GetStdHandle(STD_INPUT_HANDLE);
	if (!handle || handle == INVALID_HANDLE_VALUE) return;
	DWORD fileType = GetFileType(handle);
	if (fileType == FILE_TYPE_PIPE)
	{
		DWORD available = 0;
		while (PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr)
			&& available > 0)
		{
			char buffer[256];
			DWORD read = 0;
			if (!ReadFile(handle, buffer,
				std::min<DWORD>(available, sizeof(buffer)), &read, nullptr) || read == 0)
			{
				break;
			}
			consumeInputBytes(buffer, read);
		}
	}
	else if (fileType == FILE_TYPE_CHAR)
	{
		while (_kbhit())
		{
			const int character = _getch();
			if (character == '\r' || character == '\n')
			{
				enqueueLine(gInputBuffer);
				gInputBuffer.clear();
			}
			else if (character == 8 && !gInputBuffer.empty()) gInputBuffer.pop_back();
			else if (character >= 32 && gInputBuffer.size() < 512) gInputBuffer.push_back(static_cast<char>(character));
		}
	}
#else
	const int descriptor = fileno(stdin);
	if (descriptor < 0) return;
	fd_set readSet;
	FD_ZERO(&readSet);
	FD_SET(descriptor, &readSet);
	timeval timeout{0, 0};
	if (select(descriptor + 1, &readSet, nullptr, nullptr, &timeout) <= 0) return;
	char buffer[256];
	const ssize_t count = read(descriptor, buffer, sizeof(buffer));
	if (count > 0) consumeInputBytes(buffer, static_cast<std::size_t>(count));
#endif
}

void injectNavigation(const Command& command)
{
	const char* action = semanticAction(command.kind);
	if (!action) return;
	const int owner = MainMenu::getMenuOwner();
	Input& input = Input::inputs[owner];
	input.setSemanticInput(action, 1.f, true);
	// doFrames runs after the normal simulation update.  One extra update is
	// required to make this one-frame semantic command visible to Widget::
	// handleInput(); it is only reachable in explicit debug UI mode.
	input.update();
	gInjectedAction = action;
	gInjectedOwner = owner;
}

void handleCommand(const Command& command)
{
	if (command.kind == CommandKind::GET_UI_STATE)
	{
		emitResponse(command, true, {}, Json{{"ui_state", currentStateDocument()}});
		return;
	}
	if (command.kind == CommandKind::GET_AUTOMATION_STATE)
	{
		Json uiState = currentStateDocument();
		Json gameplayState = gameplayStateResponse(
			currentGameplayStateSnapshot(uiState.value("context", std::string{}) == "GAME"),
			gSessionId, gUiReadyEmitted ? "UI_READY" : "INITIALIZING", true,
			gFrameSequence, monotonicMilliseconds());
		Json state = {
		{"ui_state", uiState},
			{"gameplay_state", gameplayState},
			{"enabled", gEnabled},
			{"keyboard_enabled", gKeyboardEnabled},
			{"keyboard", keyboardStateDocument()},
			{"keyboard_events", gRecentKeyboardConsumptions},
			{"mouse", mouseStateDocument()},
			{"diagnostic_restore_mode", gDiagnosticRestoreMode},
			{"capsule_identity", gDiagnosticCapsuleIdentity.empty()
				? Json(nullptr) : Json(gDiagnosticCapsuleIdentity)},
			{"action_stream_present", gDiagnosticActionStreamPresent},
			{"action_stream_status", gDiagnosticRestoreMode
				? (gDiagnosticActionStreamPresent ? "INTENTIONALLY_INACTIVE" : "NO_ACTION_STREAM")
				: "NORMAL_REPLAY_MODE"},
			{"playback_queue_activated", gPendingActionStreamPlayback
				|| gActionStreamPlayback.active()},
			{"playback_terminal_status", gPlaybackTerminalStatus},
			{"playback_expected_event_count", gPlaybackExpectedEventCount},
			{"playback_held_key_count", gPlaybackHeldKeys.size()},
			{"playback_held_button_count", gPlaybackHeldMouseButtons.size()},
			{"playback_pending_consumption_count", gPendingPlaybackKeyConsumptions.size()},
			{"native_restore_status", gDiagnosticNativeRestoreStatus},
			{"native_restore_detail", gDiagnosticNativeRestoreDetail},
			{"replay_origin_events_dispatched", gReplayOriginEventsDispatched},
			{"replay_origin_events_consumed", gReplayOriginEventsConsumed},
			{"local_only", true},
		{"external_control", "stdin"}
		};
		const Json focus = currentFocusDiagnostics();
		for (const auto& item : focus.items()) state[item.key()] = item.value();
		emitResponse(command, true, {}, state);
		return;
	}
	if (gDiagnosticRestoreMode
		&& !diagnosticRestoreReadOnlyCommandAllowed(command.kind))
	{
		emitResponse(command, false,
			"diagnostic restore mode permits telemetry only; gameplay control is disabled");
		return;
	}
	if (isNavigationCommand(command.kind))
	{
		injectNavigation(command);
		emitResponse(command, true);
		return;
	}
	if (command.kind == CommandKind::KEY_DOWN || command.kind == CommandKind::KEY_UP
		|| command.kind == CommandKind::KEY_TAP || command.kind == CommandKind::KEY_RELEASE_ALL)
	{
		handleKeyboardCommand(command);
		return;
	}
	if (command.kind == CommandKind::MOUSE_MOVE || command.kind == CommandKind::MOUSE_DOWN
		|| command.kind == CommandKind::MOUSE_UP || command.kind == CommandKind::MOUSE_CLICK
		|| command.kind == CommandKind::MOUSE_RELEASE_ALL)
	{
		handleMouseCommand(command);
		return;
	}
	if (command.kind == CommandKind::CAPTURE_EVIDENCE)
	{
		auto& evidence = AutomatiaEvidence::controller();
		if (!evidence.enabled() || evidence.completed())
		{
			emitResponse(command, false, "evidence is not active; launch with --automatia-results");
			return;
		}
		if (!evidence.screenshotsEnabled())
		{
			emitResponse(command, false,
				"screenshots are disabled; launch with --automatia-screenshots");
			return;
		}
		evidence.requestScreenshot("computer_use", ticks);
		evidence.recordEvent("computer_use_capture", Json{
			{"tick", ticks}, {"ui_state", currentStateDocument()}});
		emitResponse(command, true, {}, Json{{"screenshot_reason", "computer_use"}});
		return;
	}
	if (command.kind == CommandKind::ARM_BUG_CAPSULE_CHECKPOINT)
	{
		std::string error;
		if (!automatiaArmBugCapsuleCheckpoint(command.argument, error))
		{
			emitResponse(command, false, error);
			return;
		}
		gRecordingCapsuleName = command.argument;
		emitResponse(command, true, {}, Json{
			{"session_id", gSessionId}, {"capsule_name", command.argument},
			{"checkpoint_tick", ticks}, {"action_stream_recording", actionStreamRecordingActive()}});
		return;
	}
	if (command.kind == CommandKind::CAPTURE_BUG_CAPSULE)
	{
		if (gRecordingFailurePersisted)
		{
			emitResponse(command, false, "recording aborted; diagnostic evidence retained, replay_ready=false");
			return;
		}
		std::string error;
		if (!automatiaCaptureBugCapsule(command.argument, error))
		{
			emitResponse(command, false, error);
			return;
		}
		emitResponse(command, true, {}, Json{
			{"session_id", gSessionId}, {"capsule_name", command.argument},
			{"capsule_path", automatiaLastBugCapsulePath()}});
		return;
	}
	if (command.kind == CommandKind::SKIP_STORY_INTRO)
	{
		const Json focus = currentFocusDiagnostics();
		const bool focusFresh = focus.value("focus_state_fresh", false)
			&& focus.value("focus_sample_age_ms", std::uint64_t{1001}) <= 1000;
		const bool focused = focus.value("game_window_focused", false)
			&& focus.value("sdl_keyboard_focus_matches_game_window", false)
			&& focus.value("sdl_window_input_focus", false)
			&& (!focus.value("native_foreground_check_required", false)
				|| (focus.value("native_foreground_check_available", false)
					&& focus.value("native_foreground_matches_game_window", false)));
		const bool storyActive = MainMenu::isStoryIntroActive();
		const bool singlePlayer = multiplayer == SINGLE
			&& !AutomatiaNetworkSession::enabled();
		if (!storyIntroSkipAllowed(gEnabled, gUiReadyEmitted, focused,
			focusFresh, storyActive, singlePlayer))
		{
			if (!storyActive && singlePlayer && gUiReadyEmitted)
			{
				emitResponse(command, true, {}, Json{
					{"skipped", false}, {"story_intro_active", false},
					{"ui_state", currentStateDocument()}});
			}
			else
			{
				emitResponse(command, false,
					"story skip requires fresh focus, UI_READY, an active story, and a local single-player session",
					Json{{"skipped", false}, {"story_intro_active", storyActive}});
			}
			return;
		}
		const bool skipped = MainMenu::automatiaSkipStoryIntro();
		const bool stillActive = MainMenu::isStoryIntroActive();
		emitResponse(command, skipped && !stillActive,
			skipped && !stillActive ? std::string{} :
				std::string("existing story skip callback did not complete the transition"),
			Json{{"skipped", skipped && !stillActive},
				{"story_intro_active", stillActive},
				{"ui_state", currentStateDocument()}});
		return;
	}
	if (command.kind == CommandKind::QUIT)
	{
		shutdownKeyboard();
		shutdownMouse();
		mainloop = 0;
		emitResponse(command, true);
		emitLifecycle(LifecycleStage::STOPPED);
		return;
	}
	emitResponse(command, false, "unsupported command");
}

} // namespace

void processPlaybackAcknowledgementBoundary(const bool simulationAdvanced)
{
	emitActionPlaybackTerminalIfReady(simulationAdvanced);
}

void enable(const bool value)
{
	gEnabled = value;
	if (value)
	{
		gUiReadyEmitted = false;
		gFocusLostEventObserved = false;
		gFocusHistory.clear();
		gReplayOriginEventsDispatched = 0;
		gReplayOriginEventsConsumed = 0;
		gPlaybackExpectedEventCount = 0;
		gPlaybackTerminalEmitted = false;
		gPlaybackTerminalStatus = "NOT_STARTED";
		gPlaybackCompletionBarrier.cancel();
		emitLifecycle(LifecycleStage::INITIALIZING);
	}
	if (!value)
	{
		shutdownKeyboard();
		shutdownMouse();
		gMouseEnabled = false;
		gSessionId.clear();
		gFocusLostEventObserved = false;
		gFocusHistory.clear();
		gInputBuffer.clear();
		gCommands.clear();
		gLastUiState.clear();
		gHasLastUiState = false;
		gInjectedAction.clear();
		gPendingActionStreamPlayback = false;
		gPendingActionStream = AutomatiaReplay::ActionStream{};
		gPendingActionStreamBuild.clear();
		gPendingPlaybackKeyConsumptions.clear();
		gPendingPlaybackMouseConsumptions.clear();
			gDiagnosticRestoreMode = false;
			gReplayOriginEventsDispatched = 0;
			gReplayOriginEventsConsumed = 0;
			gPlaybackExpectedEventCount = 0;
			gPlaybackTerminalEmitted = false;
			gPlaybackTerminalStatus = "NOT_STARTED";
			gPlaybackCompletionBarrier.cancel();
			gDiagnosticCapsuleIdentity.clear();
			gDiagnosticActionStreamPresent = false;
			gDiagnosticNativeRestoreStatus = "NOT_STARTED";
			gDiagnosticNativeRestoreDetail.clear();
	}
}

void enableKeyboard(const bool value)
{
	gKeyboardEnabled = value && !gDiagnosticRestoreMode;
	if (!value) shutdownKeyboard();
}

void enableMouse(const bool value)
{
	gMouseEnabled = value && !gDiagnosticRestoreMode;
	if (!value) shutdownMouse();
}

bool setDiagnosticRestoreMode(const bool value)
{
	if (gUiReadyEmitted || gActionStreamPlayback.active()
		|| gPendingActionStreamPlayback || !gPlaybackHeldKeys.empty()
		|| !gPlaybackHeldMouseButtons.empty())
	{
		return false;
	}
	gDiagnosticRestoreMode = value;
	if (value)
	{
		gKeyboardEnabled = false;
		gMouseEnabled = false;
		gReplayOriginEventsDispatched = 0;
		gReplayOriginEventsConsumed = 0;
	}
	return true;
}

bool diagnosticRestoreMode() { return gDiagnosticRestoreMode; }
std::uint64_t replayOriginEventsDispatched() { return gReplayOriginEventsDispatched; }
std::uint64_t replayOriginEventsConsumed() { return gReplayOriginEventsConsumed; }

void setDiagnosticCapsuleContext(const std::string& capsuleIdentity,
	const bool actionStreamPresent)
{
	if (!gDiagnosticRestoreMode) return;
	gDiagnosticCapsuleIdentity = capsuleIdentity;
	gDiagnosticActionStreamPresent = actionStreamPresent;
	emitDiagnosticRestoreState();
}

void setDiagnosticNativeRestoreStatus(const bool succeeded,
	const std::string& detail)
{
	if (!gDiagnosticRestoreMode) return;
	gDiagnosticNativeRestoreStatus = succeeded ? "RESTORED" : "FAILED";
	gDiagnosticNativeRestoreDetail = detail;
	emitDiagnosticRestoreState();
}

void reportStartupRestoreFailure(const std::string& detail)
{
	gKeyboardEnabled = false;
	gMouseEnabled = false;
	shutdownKeyboard();
	shutdownMouse();
	gPendingActionStreamPlayback = false;
	gPendingActionStream = AutomatiaReplay::ActionStream{};
	gPendingActionStreamBuild.clear();
	cancelActionStreamPlayback();
	setDiagnosticNativeRestoreStatus(false, detail);
	if (gEnabled && !gUiReadyEmitted)
	{
		emitLifecycle(LifecycleStage::FAILED);
	}
}

bool setSessionId(const std::string& value)
{
	if (value.size() != 36) return false;
	for (std::size_t i = 0; i < value.size(); ++i)
	{
		const char c = value[i];
		if (i == 8 || i == 13 || i == 18 || i == 23)
		{
			if (c != '-') return false;
		}
		else if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
	}
	gSessionId = value;
	return true;
}

bool enabled()
{
	return gEnabled;
}

bool keyboardEnabled()
{
	return gKeyboardEnabled;
}

bool mouseEnabled()
{
	return gMouseEnabled;
}

bool isInjectedKeyboardEvent(const std::uint8_t markerA, const std::uint8_t markerB)
{
	return (markerA == AUTOMATIA_KEY_MARKER_A && markerB == AUTOMATIA_KEY_MARKER_B)
		|| isReplayKeyboardEvent(markerA, markerB);
}

bool isReplayKeyboardEvent(const std::uint8_t markerA, const std::uint8_t markerB)
{
	return markerA == AUTOMATIA_REPLAY_KEY_MARKER_A
		&& markerB == AUTOMATIA_REPLAY_KEY_MARKER_B;
}

bool observeKeyboardEvent(const int key, const bool down, const bool automatiaSource,
	const bool replaySource)
{
	const bool effectiveDown = gKeyboardState.observe(key, down, automatiaSource);
	keystatus[static_cast<SDL_Keycode>(key)] = effectiveDown;
	Input::keys[static_cast<SDL_Keycode>(key)] = effectiveDown;
	if (automatiaSource && AutomatiaEvidence::controller().enabled()
		&& !AutomatiaEvidence::controller().completed())
	{
		const char* keyName = SDL_GetKeyName(static_cast<SDL_Keycode>(key));
		AutomatiaEvidence::controller().recordEvent("keyboard_input", Json{
			{"tick", ticks}, {"key", keyName ? keyName : ""},
			{"phase", down ? "down" : "up"},
			{"source", replaySource ? "automatia_action_stream_replay" : "automatia_debug_keyboard"},
			{"effective_down", effectiveDown}
		});
	}
	return effectiveDown;
}

void recordConsumedKeyboardEvent(const int key, const bool down, const bool replaySource,
	const char* consumptionPath)
{
	if (replaySource) ++gReplayOriginEventsConsumed;
	const std::string name = actionStreamKeyName(key);
	Json consumed = Json{
		{"key", name}, {"phase", down ? "down" : "up"}, {"tick", ticks},
		{"frame", gFrameSequence}, {"consumed", true}, {"session_id", gSessionId},
		{"request_id", gKeyboardRequestIds.count(key) ? gKeyboardRequestIds.at(key) : ""},
		{"effective_down", gKeyboardState.isDown(key)}, {"consumption_path", consumptionPath}};
	gRecentKeyboardConsumptions.push_back(consumed);
	if (gRecentKeyboardConsumptions.size() > 32) gRecentKeyboardConsumptions.erase(gRecentKeyboardConsumptions.begin());
	AutomatiaEvidence::controller().recordEvent("keyboard_event_consumed", consumed);
	if (replaySource)
	{
		auto pending = std::find_if(gPendingPlaybackKeyConsumptions.begin(),
			gPendingPlaybackKeyConsumptions.end(), [key, down](const PendingPlaybackKeyConsumption& item) {
				return item.key == key && item.down == down;
			});
		Json details{{"type", down ? "key_down" : "key_up"}, {"key", name},
			{"tick", ticks}, {"frame", gFrameSequence}, {"source", "automatia_action_stream_replay"}};
		if (pending != gPendingPlaybackKeyConsumptions.end())
		{
			details["sequence"] = pending->sequence;
			details["checkpoint_tick"] = pending->checkpointTick;
			details["expected_source_tick"] = pending->expectedTick;
			details["checkpoint_relative_offset"] = pending->expectedTick - pending->checkpointTick;
			details["expected_source_frame"] = pending->expectedFrame;
			details["timing_aligned"] = ticks == pending->expectedTick;
			details["consumption_tick_delta"] = ticks >= pending->expectedTick
				? ticks - pending->expectedTick : pending->expectedTick - ticks;
			gPendingPlaybackKeyConsumptions.erase(pending);
		}
		else
		{
			details["sequence"] = nullptr;
			details["correlation"] = "unmatched_replay_keyboard_event";
		}
		AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_consumed", details);
	}
	if (!gActionStreamRecorder.active() || name.empty()) return;
	AutomatiaReplay::ActionEvent event;
	event.tick = ticks; event.frame = gFrameSequence;
	event.type = down ? "key_down" : "key_up"; event.key = name;
	std::string ignored;
	gActionStreamRecorder.record(std::move(event), ignored);
}

bool beginActionStreamRecording(const std::string& buildIdentity,
	const std::uint64_t checkpointTick, std::string& error)
{
	gActionStreamRecorder.stop();
	if (!gEnabled || gSessionId.empty()) { error = "MCP session is unavailable"; return false; }
	if (!gOwnedKeys.empty() || !gOwnedMouseButtons.empty())
	{
		error = "release all owned input before arming an action recording";
		return false;
	}
	gRecordingCheckpointTick = checkpointTick;
	gRecordingFailurePersisted = false;
	gLastValidRecordingState = currentGameplayStateSnapshot(!intro && !loading);
	gPreviousRecordingMap = gLastValidRecordingState.value("map", Json(nullptr));
	return gActionStreamRecorder.begin(gSessionId, buildIdentity, checkpointTick, error);
}

bool allowInjectedKeyboardPress(const int key, const std::uint32_t windowId, const bool replaySource)
{
	if (replaySource && gDiagnosticRestoreMode) return false;
	const Json focus = currentFocusDiagnostics("keyboard_event_consume_guard");
	const bool owned = replaySource ? std::any_of(gPendingPlaybackKeyConsumptions.begin(),
		gPendingPlaybackKeyConsumptions.end(), [key](const PendingPlaybackKeyConsumption& item) {
			return item.key == key && item.down;
		}) : gOwnedKeys.count(key) != 0;
	const bool allowed = owned && !gSessionId.empty() && screen && windowId == SDL_GetWindowID(screen)
		&& keyboardPressAllowed(gEnabled, gKeyboardEnabled, focus.value("ui_ready", false),
			focus.value("game_window_focused", false), focus.value("focus_state_fresh", false))
		&& !gActionStreamRecorder.failed()
		&& (!gActionStreamRecorder.active() || (!gRecordingFailurePersisted && recordingPlayerAvailable()));
	if (!allowed)
	{
		if (replaySource) cancelPlaybackWithCleanup();
		else releaseOwnedKeyboardKey(key, "runtime_rejected_press_cleanup");
		AutomatiaEvidence::controller().recordEvent("keyboard_event_rejected", Json{
			{"key", actionStreamKeyName(key)}, {"tick", ticks}, {"consumed", false},
			{"reason", "owned press cancelled, unfocused, or player unavailable"}});
	}
	return allowed;
}

bool dispatchKeyboardInputEvent(const int key, const bool down,
	const std::uint32_t windowId, const std::uint8_t markerA,
	const std::uint8_t markerB)
{
	const bool automatiaKeyEvent = isInjectedKeyboardEvent(markerA, markerB);
	const bool replayKeyEvent = isReplayKeyboardEvent(markerA, markerB);
	if (down && automatiaKeyEvent
		&& !allowInjectedKeyboardPress(key, windowId, replayKeyEvent))
	{
		return false;
	}

	observeKeyboardEvent(key, down, automatiaKeyEvent, replayKeyEvent);
	if (automatiaKeyEvent)
	{
		recordConsumedKeyboardEvent(key, down, replayKeyEvent);
	}
	if (down)
	{
		const char* const keyName = SDL_GetKeyName(static_cast<SDL_Keycode>(key));
		Input::lastInputOfAnyKind = keyName ? keyName : "";
	}
	return true;
}

void processInputSafetyBoundary()
{
	if (!gEnabled || (gOwnedKeys.empty() && !gActionStreamRecorder.active())) return;
	const Json state = currentGameplayStateSnapshot(!intro && !loading && !loadnextlevel);
	const bool alive = state.contains("local_player") && state["local_player"].is_object()
		&& state["local_player"].contains("alive") && state["local_player"]["alive"] == true;
	const Json currentMap = state.value("map", Json(nullptr));
	const bool mapChanged = gActionStreamRecorder.active() && currentMap != gPreviousRecordingMap;
	const Json focus = currentFocusDiagnostics("input_safety_boundary");
	const bool focused = focus.value("game_window_focused", false)
		&& focus.value("focus_state_fresh", false) && focus.value("ui_ready", false);
	const bool recording = gActionStreamRecorder.active();
	const bool interrupted = recording && !gOwnedKeys.empty() && !focused;
	const std::vector<SDL_Keycode> keys(gOwnedKeys.begin(), gOwnedKeys.end());
	for (const auto key : keys)
	{
		const auto tap = gTapReleaseFrames.find(key);
		if (!focused || gActionStreamRecorder.failed() || (recording && (!alive || mapChanged || gRecordingFailurePersisted))
			|| (tap != gTapReleaseFrames.end()
				&& tap->second.expired(ticks, gFrameSequence, monotonicMilliseconds(), focused, !recording || alive)))
			releaseOwnedKeyboardKey(key, "runtime_input_safety_boundary");
	}
	if (!recording) return;
	if (mapChanged || !alive || interrupted)
	{
		if (!gRecordingFailurePersisted)
		{
			AutomatiaReplay::ActionStream stream;
			Json partial = nullptr;
			std::string error;
			if (gActionStreamRecorder.snapshot(ticks, stream, error))
				AutomatiaReplay::serializeActionStream(stream, partial, error);
			AutomatiaEvidence::controller().recordEvent("recording_failure_diagnostics", Json{
				{"tick", ticks}, {"failure_tick", ticks}, {"replay_ready", false},
				{"reason", !alive ? "local player unavailable or dead" : (mapChanged ? "map transition during recording" : "focus lost during recorded input")},
				{"checkpoint_tick", gRecordingCheckpointTick}, {"capsule_name", gRecordingCapsuleName},
				{"last_valid_player_telemetry", gLastValidRecordingState}, {"gameplay_state", state},
				{"partial_action_stream", partial}, {"action_stream_error", error},
				{"keyboard", keyboardStateDocument()}});
			gRecordingFailurePersisted = true;
		}
	}
	if (alive && !gRecordingFailurePersisted) gLastValidRecordingState = state;
	gPreviousRecordingMap = currentMap;
}

bool snapshotActionStream(const std::uint64_t failureTick,
	AutomatiaReplay::ActionStream& stream, std::string& error)
{
	return gActionStreamRecorder.snapshot(failureTick, stream, error);
}

void stopActionStreamRecording() { gActionStreamRecorder.stop(); }
bool actionStreamRecordingFailed() { return gActionStreamRecorder.failed(); }
bool actionStreamRecordingActive() { return gActionStreamRecorder.active(); }

bool startActionStreamPlayback(const AutomatiaReplay::ActionStream& stream,
	const std::string& buildIdentity, std::string& error)
{
	const Json focus = currentFocusDiagnostics("action_stream_playback_start_guard");
	const bool sessionReady = gEnabled && !gSessionId.empty() && screen && gUiReadyEmitted
		&& multiplayer == SINGLE && !splitscreen;
	const bool focusReady = focus.value("game_window_focused", false)
		&& focus.value("focus_state_fresh", false);
	if (!actionStreamPlaybackSessionAllowedInMode(gDiagnosticRestoreMode,
		gEnabled, !gSessionId.empty(), screen != nullptr,
		gUiReadyEmitted, multiplayer == SINGLE, splitscreen,
		focus.value("game_window_focused", false), focus.value("focus_state_fresh", false)))
	{
		error = gDiagnosticRestoreMode
			? "diagnostic restore mode forbids action-stream playback"
			: sessionReady && !focusReady
			? "action-stream playback requires fresh positive game-window focus"
			: "owned single-player automation game session is unavailable";
		return false;
	}
	int width = 0;
	int height = 0;
	SDL_GetWindowSize(screen, &width, &height);
	gActionStreamRecorder.stop();
	cancelPlaybackWithCleanup();
	if (!gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty()
		|| !gPendingPlaybackKeyConsumptions.empty()
		|| !gPendingPlaybackMouseConsumptions.empty())
	{
		error = "previous playback input releases or event consumptions are still pending";
		return false;
	}
	if (!gActionStreamPlayback.start(stream, buildIdentity, width, height, error))
	{
		return false;
	}
	gPlaybackExpectedEventCount = stream.events.size();
	gPlaybackTerminalEmitted = false;
	gPlaybackTerminalStatus = "ACTIVE";
	return true;
}

bool queueActionStreamPlayback(const AutomatiaReplay::ActionStream& stream,
	const std::string& buildIdentity, std::string& error)
{
	if (!actionStreamPlaybackCanQueueInMode(gDiagnosticRestoreMode, gEnabled,
		!gSessionId.empty(), screen != nullptr,
		multiplayer == SINGLE, splitscreen))
	{
		error = gDiagnosticRestoreMode
			? "diagnostic restore mode forbids action-stream playback"
			: "owned single-player automation game session is unavailable";
		return false;
	}
	if (gPendingActionStreamPlayback || gActionStreamPlayback.active()
		|| !gPlaybackHeldKeys.empty() || !gPlaybackHeldMouseButtons.empty())
	{
		error = "another action-stream playback or cleanup is already active";
		return false;
	}
	int width = 0;
	int height = 0;
	SDL_GetWindowSize(screen, &width, &height);
	// Validate the stream/build/geometry now without dispatching input. Initialize
	// the actual replay cursor only after the owned gameplay UI publishes UI_READY.
	AutomatiaReplay::ActionStreamPlayback validation;
	if (!validation.start(stream, buildIdentity, width, height, error))
		return false;
	validation.cancel();
	if (gUiReadyEmitted)
		return startActionStreamPlayback(stream, buildIdentity, error);
	gPendingActionStream = stream;
	gPendingActionStreamBuild = buildIdentity;
	gPendingActionStreamPlayback = true;
	AutomatiaEvidence::controller().recordEvent("mcp_action_stream_replay_queued", Json{
		{"owned_session_id", gSessionId}, {"recorded_session_id", stream.sessionId},
		{"event_count", stream.events.size()}, {"tick", ticks}, {"frame", gFrameSequence}});
	error.clear();
	return true;
}

void cancelActionStreamPlayback() { cancelPlaybackWithCleanup(); }

void shutdownKeyboard()
{
	cancelPlaybackWithCleanup();
	const std::vector<int> heldKeys(gKeyboardState.automatiaKeys().begin(),
		gKeyboardState.automatiaKeys().end());
	for (const int key : heldKeys)
	{
		releaseOwnedKeyboardKey(key, "runtime_shutdown");
	}
	for (const SDL_Keycode key : gOwnedKeys)
	{
		if (!gKeyboardState.isAutomatiaDown(key))
		{
			// A key-down may still be queued and not yet consumed by SDL_PollEvent.
			pushKeyboardEvent(key, false);
		}
	}
	gKeyboardState.clearAutomatia();
	gOwnedKeys.clear();
	gTapReleaseFrames.clear();
}

void shutdownMouse()
{
	for (const Uint8 button : gOwnedMouseButtons)
	{
		if (screen) pushMouseButtonEvent(button, false, gMouseX, gMouseY);
	}
	gOwnedMouseButtons.clear();
	gMouseTapReleaseFrames.clear();
}

bool allowInjectedMouseEvent(const std::uint32_t eventType, const std::uint32_t windowId,
	const std::uint32_t deviceId, const std::uint8_t button, const int x, const int y)
{
	if (!isAutomatiaMouseDevice(deviceId)) return true;
	InjectedMouseEventKind kind = InjectedMouseEventKind::OTHER;
	if (eventType == SDL_MOUSEMOTION) kind = InjectedMouseEventKind::MOTION;
	else if (eventType == SDL_MOUSEBUTTONDOWN) kind = InjectedMouseEventKind::BUTTON_DOWN;
	else if (eventType == SDL_MOUSEBUTTONUP) kind = InjectedMouseEventKind::BUTTON_UP;

	Json focus = Json::object();
	if (kind == InjectedMouseEventKind::MOTION || kind == InjectedMouseEventKind::BUTTON_DOWN)
		focus = currentFocusDiagnostics("mouse_event_consume_guard");
	const bool allowed = injectedMouseEventAllowed(kind, windowId,
		screen ? SDL_GetWindowID(screen) : 0, deviceId, gEnabled, gMouseEnabled,
		focus.value("ui_ready", false), focus.value("game_window_focused", false),
		focus.value("focus_state_fresh", false), gDiagnosticRestoreMode);
	if (!allowed)
		persistMouseEvent("EVENT_REJECTED_AT_GAME_INPUT", "ownership_or_focus_guard",
			button, x, y, false);
	return allowed;
}

void observeInjectedMouseEvent(const std::uint32_t eventType,
	const std::uint32_t windowId, const std::uint32_t deviceId,
	const std::uint8_t button, const int x, const int y)
{
	const std::uint32_t ownedWindowId = screen ? SDL_GetWindowID(screen) : 0;
	if (!gEnabled || !isOwnedAutomatiaMouseEvent(windowId, ownedWindowId, deviceId)) return;
	if (isReplayAutomatiaMouseDevice(deviceId))
	{
		++gReplayOriginEventsConsumed;
		const std::string type = eventType == SDL_MOUSEMOTION ? "mouse_move"
			: eventType == SDL_MOUSEBUTTONDOWN ? "mouse_button_down"
			: eventType == SDL_MOUSEBUTTONUP ? "mouse_button_up" : "unknown";
		const std::string buttonName = button == SDL_BUTTON_LEFT ? "left"
			: button == SDL_BUTTON_RIGHT ? "right" : "";
		auto pending = std::find_if(gPendingPlaybackMouseConsumptions.begin(),
			gPendingPlaybackMouseConsumptions.end(), [&](const PendingPlaybackMouseConsumption& item) {
				return item.type == type && item.x == x && item.y == y
					&& (type == "mouse_move" || item.button == buttonName);
			});
		Json details{{"type", type}, {"tick", ticks}, {"frame", gFrameSequence},
			{"source", "automatia_action_stream_replay"}, {"x", x}, {"y", y}};
		if (type != "mouse_move") details["button"] = buttonName;
		if (pending != gPendingPlaybackMouseConsumptions.end())
		{
			const std::int64_t consumptionTickDelta = ticks >= pending->expectedTick
				? static_cast<std::int64_t>(ticks - pending->expectedTick)
				: -static_cast<std::int64_t>(pending->expectedTick - ticks);
			details["sequence"] = pending->sequence;
			details["checkpoint_tick"] = pending->checkpointTick;
			details["expected_source_tick"] = pending->expectedTick;
			details["checkpoint_relative_offset"] = pending->expectedTick - pending->checkpointTick;
			details["expected_source_frame"] = pending->expectedFrame;
			details["timing_aligned"] = ticks == pending->expectedTick;
			details["consumption_tick_delta"] = consumptionTickDelta;
			gPendingPlaybackMouseConsumptions.erase(pending);
		}
		else
		{
			details["sequence"] = nullptr;
			details["correlation"] = "unmatched_replay_mouse_event";
		}
		AutomatiaEvidence::controller().recordEvent("mcp_action_stream_event_consumed", details);
	}
	const char* eventName = eventType == SDL_MOUSEMOTION ? "motion_consumed"
		: eventType == SDL_MOUSEBUTTONDOWN ? "button_down_consumed"
		: eventType == SDL_MOUSEBUTTONUP ? "button_up_consumed" : "unknown_consumed";
	persistMouseEvent("EVENT_CONSUMED_BY_GAME_INPUT", eventName, button, x, y, true);
	if (gActionStreamRecorder.active())
	{
		AutomatiaReplay::ActionEvent event;
		event.tick = ticks; event.frame = gFrameSequence;
		event.type = eventType == SDL_MOUSEMOTION ? "mouse_move"
			: eventType == SDL_MOUSEBUTTONDOWN ? "mouse_button_down" : "mouse_button_up";
		if (event.type != "mouse_move") event.button = button == SDL_BUTTON_LEFT ? "left" : button == SDL_BUTTON_RIGHT ? "right" : "";
		event.x = x; event.y = y;
		if (screen) SDL_GetWindowSize(screen, &event.windowWidth, &event.windowHeight);
		std::string ignored;
		gActionStreamRecorder.record(std::move(event), ignored);
	}
}

Json currentUiState()
{
	return currentStateDocument();
}

void observeWindowFocusEvent(const std::uint32_t windowId, const bool gained)
{
	if (!gEnabled || !screen)
	{
		return;
	}
	const std::uint32_t ownedWindowId = SDL_GetWindowID(screen);
	if (ownedWindowId == 0 || windowId == 0 || windowId != ownedWindowId)
	{
		return;
	}
	gFocusLostEventObserved = !gained;
	recordFocusSample(gained ? "SDL_WINDOWEVENT_FOCUS_GAINED" : "SDL_WINDOWEVENT_FOCUS_LOST");
}

void processFrameBeforeGui()
{
	if (!gEnabled) return;
	if (!gUiReadyEmitted)
	{
		gUiReadyEmitted = true;
		emitLifecycle(LifecycleStage::UI_READY);
	}
	++gFrameSequence;
	processInputSafetyBoundary();
	recordFocusSample("frame_sample");
	for (auto iterator = gMouseTapReleaseFrames.begin(); iterator != gMouseTapReleaseFrames.end(); )
	{
		if (iterator->second <= gFrameSequence)
		{
			const Uint8 button = iterator->first;
			if (pushMouseButtonEvent(button, false, gMouseX, gMouseY))
			{
				gOwnedMouseButtons.erase(button);
				persistMouseEvent("EVENT_QUEUED", "button_up", button, gMouseX, gMouseY, true);
				iterator = gMouseTapReleaseFrames.erase(iterator);
			}
			else
			{
				iterator->second = gFrameSequence + 1;
				++iterator;
			}
		}
		else ++iterator;
	}
	pollInput();
	if (!gCommands.empty())
	{
		Command command = std::move(gCommands.front());
		gCommands.pop_front();
		handleCommand(command);
	}
}

bool processActionStreamPlaybackBeforeInput()
{
	if (!gEnabled) return false;
	activatePendingActionStreamPlayback();
	const bool playbackWasActive = gActionStreamPlayback.active();
	dispatchActionPlaybackFrame();
	return playbackWasActive;
}

void processFrameAfterGui()
{
	if (!gEnabled) return;
	if (!gInjectedAction.empty())
	{
		Input::inputs[gInjectedOwner].clearSemanticInput(gInjectedAction);
		gInjectedAction.clear();
	}
	const Json state = currentStateDocument();
	const std::string serialized = state.dump();
	if (!gHasLastUiState || serialized != gLastUiState)
	{
		gLastUiState = serialized;
		gHasLastUiState = true;
		auto& evidence = AutomatiaEvidence::controller();
		if (evidence.enabled() && !evidence.completed())
		{
			evidence.recordUiState(state, ticks);
		}
	}
}

} // namespace AutomatiaUI
