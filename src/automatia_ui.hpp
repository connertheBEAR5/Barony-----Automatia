#pragma once

// Milestone 5's protocol surface is deliberately independent of Barony's
// widget implementation.  This keeps command parsing and telemetry format
// tests cheap, and makes the external control boundary easy to audit.

#include "sam/framework/nlohmann/json.hpp"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace AutomatiaReplay { struct ActionStream; }

namespace AutomatiaUI
{

using Json = nlohmann::json;

constexpr std::uint32_t UI_STATE_VERSION = 1;
constexpr std::uint32_t CONTROL_PROTOCOL_VERSION = 1;
constexpr std::uint32_t AUTOMATIA_MOUSE_DEVICE_MARKER = 0xA75D31C4;
constexpr std::uint32_t AUTOMATIA_REPLAY_MOUSE_DEVICE_MARKER = 0xA75D31C5;

// Runtime-owned deadlines, not a second agent round trip. Check before every
// simulation step, including catch-up steps between rendered frames.
struct KeyTapDeadline
{
	std::uint64_t tick;
	std::uint64_t frame;
	std::uint64_t monotonicMs;
	bool expired(std::uint64_t nowTick, std::uint64_t nowFrame,
		std::uint64_t nowMs, bool focused, bool playerAvailable) const
	{
		return !focused || !playerAvailable || nowTick < tick || nowMs < monotonicMs
			|| nowTick - tick >= 2 || nowFrame - frame >= 2
			|| nowMs - monotonicMs >= 100;
	}
};

enum class LifecycleStage { PROCESS_STARTED, INITIALIZING, UI_READY, RUNNING, FAILED, STOPPED };

inline const char* lifecycleStageName(LifecycleStage stage)
{
	switch (stage)
	{
	case LifecycleStage::PROCESS_STARTED: return "PROCESS_STARTED";
	case LifecycleStage::INITIALIZING: return "INITIALIZING";
	case LifecycleStage::UI_READY: return "UI_READY";
	case LifecycleStage::RUNNING: return "RUNNING";
	case LifecycleStage::FAILED: return "FAILED";
	case LifecycleStage::STOPPED: return "STOPPED";
	}
	return "FAILED";
}

enum class CommandKind
{
	UNKNOWN,
	GET_UI_STATE,
	GET_AUTOMATION_STATE,
	UI_UP,
	UI_DOWN,
	UI_LEFT,
	UI_RIGHT,
	UI_CONFIRM,
	UI_CANCEL,
	CAPTURE_EVIDENCE,
	ARM_BUG_CAPSULE_CHECKPOINT,
	CAPTURE_BUG_CAPSULE,
	SKIP_STORY_INTRO,
	KEY_DOWN,
	KEY_UP,
	KEY_TAP,
	KEY_RELEASE_ALL,
	MOUSE_MOVE,
	MOUSE_DOWN,
	MOUSE_UP,
	MOUSE_CLICK,
	MOUSE_RELEASE_ALL,
	QUIT
};

inline bool diagnosticRestoreReadOnlyCommandAllowed(const CommandKind kind)
{
	return kind == CommandKind::GET_UI_STATE
		|| kind == CommandKind::GET_AUTOMATION_STATE
		|| kind == CommandKind::CAPTURE_EVIDENCE
		|| kind == CommandKind::QUIT;
}

struct Command
{
	CommandKind kind = CommandKind::UNKNOWN;
	std::string argument;
	std::string requestId;
};

// Source-aware held-key state. Native and Automatia inputs contribute
// independently to the effective state consumed by Barony; releasing one
// source never clears a key still held by the other source.
class KeyboardKeyState
{
public:
	bool observe(int key, bool down, bool automatiaSource)
	{
		auto& source = automatiaSource ? automatiaHeld : physicalHeld;
		if (down) source.insert(key);
		else source.erase(key);
		return isDown(key);
	}

	bool isDown(int key) const
	{
		return physicalHeld.count(key) != 0 || automatiaHeld.count(key) != 0;
	}
	bool isPhysicalDown(int key) const { return physicalHeld.count(key) != 0; }
	bool isAutomatiaDown(int key) const { return automatiaHeld.count(key) != 0; }
	void clearAutomatia() { automatiaHeld.clear(); }
	const std::unordered_set<int>& automatiaKeys() const { return automatiaHeld; }

private:
	std::unordered_set<int> physicalHeld;
	std::unordered_set<int> automatiaHeld;
};

inline bool keyboardCommandsEnabled(bool uiEnabled, bool keyboardEnabled)
{
	return uiEnabled && keyboardEnabled;
}

inline bool keyboardPressAllowed(bool uiEnabled, bool keyboardEnabled, bool uiReady,
	bool windowFocused, bool focusSampleFresh)
{
	return keyboardCommandsEnabled(uiEnabled, keyboardEnabled) && uiReady
		&& windowFocused && focusSampleFresh;
}

// Preserve the earlier policy-helper signature for existing in-tree callers.
inline bool keyboardPressAllowed(bool uiEnabled, bool keyboardEnabled, bool windowFocused)
{
	return keyboardPressAllowed(uiEnabled, keyboardEnabled, true, windowFocused, true);
}

// Releases deliberately do not depend on current focus. The owned SDL process
// must always be able to clear its own held keys after a focus transition.
inline bool keyboardReleaseAllowed(bool uiEnabled, bool keyboardEnabled)
{
	return keyboardCommandsEnabled(uiEnabled, keyboardEnabled);
}

inline bool storyIntroSkipAllowed(bool uiEnabled, bool uiReady, bool focused,
	bool focusSampleFresh, bool storyActive, bool singlePlayer)
{
	return uiEnabled && uiReady && focused && focusSampleFresh
		&& storyActive && singlePlayer;
}

inline bool mouseCommandsEnabled(bool uiEnabled, bool mouseEnabled)
{
	return uiEnabled && mouseEnabled;
}

inline bool mousePressAllowed(bool uiEnabled, bool mouseEnabled, bool uiReady,
	bool windowFocused, bool focusSampleFresh)
{
	return mouseCommandsEnabled(uiEnabled, mouseEnabled) && uiReady
		&& windowFocused && focusSampleFresh;
}

inline bool mouseReleaseAllowed(bool uiEnabled, bool mouseEnabled)
{
	return mouseCommandsEnabled(uiEnabled, mouseEnabled);
}

inline bool mouseCoordinatesInBounds(int x, int y, int width, int height)
{
	return x >= 0 && y >= 0 && width > 0 && height > 0 && x < width && y < height;
}

inline bool isAutomatiaMouseDevice(std::uint32_t deviceId)
{
	return deviceId == AUTOMATIA_MOUSE_DEVICE_MARKER
		|| deviceId == AUTOMATIA_REPLAY_MOUSE_DEVICE_MARKER;
}

inline bool isReplayAutomatiaMouseDevice(std::uint32_t deviceId)
{
	return deviceId == AUTOMATIA_REPLAY_MOUSE_DEVICE_MARKER;
}

inline bool isOwnedAutomatiaMouseEvent(std::uint32_t eventWindowId,
	std::uint32_t ownedWindowId, std::uint32_t deviceId)
{
	return ownedWindowId != 0 && eventWindowId == ownedWindowId
		&& isAutomatiaMouseDevice(deviceId);
}

enum class InjectedMouseEventKind { MOTION, BUTTON_DOWN, BUTTON_UP, OTHER };

inline bool injectedMouseEventAllowed(InjectedMouseEventKind eventKind,
	std::uint32_t windowId, std::uint32_t ownedWindowId, std::uint32_t deviceId,
	bool uiEnabled, bool mouseEnabled, bool uiReady, bool focused, bool focusFresh,
	bool diagnosticRestoreMode = false)
{
	if (!isAutomatiaMouseDevice(deviceId)) return true;
	if (!isOwnedAutomatiaMouseEvent(windowId, ownedWindowId, deviceId)) return false;
	if (diagnosticRestoreMode && isReplayAutomatiaMouseDevice(deviceId)) return false;
	if (eventKind == InjectedMouseEventKind::BUTTON_UP) return true;
	if (!mouseCommandsEnabled(uiEnabled, mouseEnabled)) return false;
	return (eventKind == InjectedMouseEventKind::MOTION
			|| eventKind == InjectedMouseEventKind::BUTTON_DOWN)
		&& mousePressAllowed(uiEnabled, mouseEnabled, uiReady, focused, focusFresh);
}

inline bool focusSampleIsFresh(std::uint64_t nowMs, std::uint64_t sampledAtMs,
	std::uint64_t maximumAgeMs)
{
	return nowMs >= sampledAtMs && nowMs - sampledAtMs <= maximumAgeMs;
}

// A numeric SDL window ID is not a native HWND.  Require a real SDL window,
// its keyboard-focus pointer, and its SDL input-focus flag.  On platforms where
// a native foreground check is required, fail closed if that check is missing
// or does not identify the same game window.  UI readiness is intentionally a
// separate condition and is never evidence of focus.
inline bool gameWindowFocusConfirmed(std::uint32_t sdlWindowId,
	bool sdlKeyboardFocusMatches, bool sdlInputFocus,
	bool nativeCheckRequired, bool nativeCheckAvailable,
	bool nativeForegroundMatches)
{
	return sdlWindowId != 0 && sdlKeyboardFocusMatches && sdlInputFocus
		&& (!nativeCheckRequired || (nativeCheckAvailable && nativeForegroundMatches));
}

struct FocusTransition
{
	std::uint64_t monotonicTimestampMs = 0;
	std::uint64_t frameNumber = 0;
	std::uint32_t sdlWindowId = 0;
	bool sdlKeyboardFocus = false;
	bool sdlInputFocus = false;
	bool nativeCheckRequired = false;
	bool nativeCheckAvailable = false;
	bool nativeForegroundMatches = false;
	bool overallFocused = false;
	std::string reason;

	bool sameSignals(const FocusTransition& other) const
	{
		return sdlWindowId == other.sdlWindowId
			&& sdlKeyboardFocus == other.sdlKeyboardFocus
			&& sdlInputFocus == other.sdlInputFocus
			&& nativeCheckRequired == other.nativeCheckRequired
			&& nativeCheckAvailable == other.nativeCheckAvailable
			&& nativeForegroundMatches == other.nativeForegroundMatches
			&& overallFocused == other.overallFocused;
	}

	Json toJson() const
	{
		return Json{
			{"monotonic_timestamp_ms", monotonicTimestampMs},
			{"frame_number", frameNumber},
			{"sdl_window_id", sdlWindowId},
			{"sdl_keyboard_focus", sdlKeyboardFocus},
			{"sdl_input_focus", sdlInputFocus},
			{"native_foreground_check_required", nativeCheckRequired},
			{"native_foreground_check_available", nativeCheckAvailable},
			{"native_foreground_match", nativeCheckAvailable ? Json(nativeForegroundMatches) : Json(nullptr)},
			{"overall_focus", overallFocused},
			{"reason", reason}
		};
	}
};

class FocusTransitionHistory
{
public:
	static constexpr std::size_t CAPACITY = 32;

	bool observe(FocusTransition sample)
	{
		const bool eventRecord = sample.reason == "SDL_WINDOWEVENT_FOCUS_LOST"
			|| sample.reason == "SDL_WINDOWEVENT_FOCUS_GAINED";
		if (!entries.empty() && entries.back().sameSignals(sample) && !eventRecord)
		{
			return false;
		}
		if (sample.reason.empty())
		{
			sample.reason = entries.empty() ? "initial_sample" : "sampled_state_change";
		}
		if (entries.size() == CAPACITY)
		{
			entries.erase(entries.begin());
		}
		entries.push_back(std::move(sample));
		return true;
	}

	void clear() { entries.clear(); }
	std::size_t size() const { return entries.size(); }
	const std::vector<FocusTransition>& samples() const { return entries; }

	Json toJson() const
	{
		Json result = Json::array();
		for (const auto& entry : entries)
		{
			result.push_back(entry.toJson());
		}
		return result;
	}

private:
	std::vector<FocusTransition> entries;
};

struct UiState
{
	std::uint32_t version = UI_STATE_VERSION;
	std::string context = "UNKNOWN";
	std::string screen = "UNKNOWN";
	std::string focusedWidget;
	std::string selectedItem;
	std::string modal;
	std::vector<std::string> menuPath;
	std::string tab;
	bool textInput = false;
	bool keyboardNavigation = false;
	bool mouseRequired = true;
};

inline const char* commandName(const CommandKind kind)
{
	switch (kind)
	{
	case CommandKind::GET_UI_STATE: return "get_ui_state";
	case CommandKind::GET_AUTOMATION_STATE: return "get_automation_state";
	case CommandKind::UI_UP: return "ui_up";
	case CommandKind::UI_DOWN: return "ui_down";
	case CommandKind::UI_LEFT: return "ui_left";
	case CommandKind::UI_RIGHT: return "ui_right";
	case CommandKind::UI_CONFIRM: return "ui_confirm";
	case CommandKind::UI_CANCEL: return "ui_cancel";
	case CommandKind::CAPTURE_EVIDENCE: return "capture_evidence";
	case CommandKind::ARM_BUG_CAPSULE_CHECKPOINT: return "arm_bug_capsule_checkpoint";
	case CommandKind::CAPTURE_BUG_CAPSULE: return "capture_bug_capsule";
	case CommandKind::SKIP_STORY_INTRO: return "skip_story_intro";
	case CommandKind::KEY_DOWN: return "key_down";
	case CommandKind::KEY_UP: return "key_up";
	case CommandKind::KEY_TAP: return "key_tap";
	case CommandKind::KEY_RELEASE_ALL: return "key_release_all";
	case CommandKind::MOUSE_MOVE: return "mouse_move";
	case CommandKind::MOUSE_DOWN: return "mouse_down";
	case CommandKind::MOUSE_UP: return "mouse_up";
	case CommandKind::MOUSE_CLICK: return "mouse_click";
	case CommandKind::MOUSE_RELEASE_ALL: return "mouse_release_all";
	case CommandKind::QUIT: return "quit";
	case CommandKind::UNKNOWN: break;
	}
	return "unknown";
}

inline const char* semanticAction(const CommandKind kind)
{
	switch (kind)
	{
	case CommandKind::UI_UP: return "MenuUp";
	case CommandKind::UI_DOWN: return "MenuDown";
	case CommandKind::UI_LEFT: return "MenuLeft";
	case CommandKind::UI_RIGHT: return "MenuRight";
	case CommandKind::UI_CONFIRM: return "MenuConfirm";
	case CommandKind::UI_CANCEL: return "MenuCancel";
	default: return nullptr;
	}
}

inline bool isNavigationCommand(const CommandKind kind)
{
	return semanticAction(kind) != nullptr;
}

inline std::string trim(const std::string& value)
{
	std::size_t first = 0;
	while (first < value.size()
		&& std::isspace(static_cast<unsigned char>(value[first])))
	{
		++first;
	}
	std::size_t last = value.size();
	while (last > first
		&& std::isspace(static_cast<unsigned char>(value[last - 1])))
	{
		--last;
	}
	return value.substr(first, last - first);
}

inline bool validCapsuleArgument(const std::string& value)
{
	if (value.empty() || value.size() > 96)
	{
		return false;
	}
	for (const unsigned char character : value)
	{
		if (!std::isalnum(character) && character != '-' && character != '_')
		{
			return false;
		}
	}
	return true;
}

inline Command parseCommand(const std::string& line, std::string& error)
{
	error.clear();
	std::string value = trim(line);
	if (value.empty())
	{
		error = "empty command";
		return {};
	}

	std::string requestId;
	if (value[0] == '@')
	{
		const std::size_t idEnd = value.find_first_of(" \t");
		if (idEnd == std::string::npos || idEnd < 2 || idEnd > 65)
		{
			error = "invalid request identifier";
			return {};
		}
		requestId = value.substr(1, idEnd - 1);
		for (const unsigned char character : requestId)
		{
			if (!std::isalnum(character) && character != '-' && character != '_')
			{
				error = "invalid request identifier";
				return {};
			}
		}
		value = trim(value.substr(idEnd + 1));
		if (value.empty())
		{
			error = "missing command after request identifier";
			return {};
		}
	}
	std::size_t separator = value.find_first_of(" \t");
	const std::string name = value.substr(0, separator);
	const std::string argument = separator == std::string::npos
		? std::string{} : trim(value.substr(separator + 1));
	Command command;
	command.requestId = requestId;
	if (name == "get_ui_state") command.kind = CommandKind::GET_UI_STATE;
	else if (name == "get_automation_state") command.kind = CommandKind::GET_AUTOMATION_STATE;
	else if (name == "ui_up") command.kind = CommandKind::UI_UP;
	else if (name == "ui_down") command.kind = CommandKind::UI_DOWN;
	else if (name == "ui_left") command.kind = CommandKind::UI_LEFT;
	else if (name == "ui_right") command.kind = CommandKind::UI_RIGHT;
	else if (name == "ui_confirm") command.kind = CommandKind::UI_CONFIRM;
	else if (name == "ui_cancel") command.kind = CommandKind::UI_CANCEL;
	else if (name == "capture_evidence") command.kind = CommandKind::CAPTURE_EVIDENCE;
	else if (name == "arm_bug_capsule_checkpoint") command.kind = CommandKind::ARM_BUG_CAPSULE_CHECKPOINT;
	else if (name == "capture_bug_capsule") command.kind = CommandKind::CAPTURE_BUG_CAPSULE;
	else if (name == "skip_story_intro") command.kind = CommandKind::SKIP_STORY_INTRO;
	else if (name == "key_down") command.kind = CommandKind::KEY_DOWN;
	else if (name == "key_up") command.kind = CommandKind::KEY_UP;
	else if (name == "key_tap") command.kind = CommandKind::KEY_TAP;
	else if (name == "key_release_all") command.kind = CommandKind::KEY_RELEASE_ALL;
	else if (name == "mouse_move") command.kind = CommandKind::MOUSE_MOVE;
	else if (name == "mouse_down") command.kind = CommandKind::MOUSE_DOWN;
	else if (name == "mouse_up") command.kind = CommandKind::MOUSE_UP;
	else if (name == "mouse_click") command.kind = CommandKind::MOUSE_CLICK;
	else if (name == "mouse_release_all") command.kind = CommandKind::MOUSE_RELEASE_ALL;
	else if (name == "quit") command.kind = CommandKind::QUIT;
	else
	{
		error = "unknown command: " + name;
		return {};
	}

	if (command.kind == CommandKind::SKIP_STORY_INTRO && !argument.empty())
	{
		error = "story skip accepts no arguments";
		return {};
	}
	if (command.kind == CommandKind::ARM_BUG_CAPSULE_CHECKPOINT
		|| command.kind == CommandKind::CAPTURE_BUG_CAPSULE)
	{
		if ((command.kind == CommandKind::ARM_BUG_CAPSULE_CHECKPOINT
				&& !validCapsuleArgument(argument))
			|| (command.kind == CommandKind::CAPTURE_BUG_CAPSULE
				&& !argument.empty() && !validCapsuleArgument(argument)))
		{
			error = "capsule name must contain only letters, digits, '-' or '_'";
			return {};
		}
		command.argument = argument;
	}
	else if (command.kind == CommandKind::KEY_DOWN
		|| command.kind == CommandKind::KEY_UP
		|| command.kind == CommandKind::KEY_TAP)
	{
		if (argument.empty() || argument.size() > 32)
		{
			error = argument.empty() ? "keyboard command requires an SDL key name"
				: "SDL key name is too long";
			return {};
		}
		for (const unsigned char character : argument)
		{
			if (character < 32 || character == 127)
			{
				error = "SDL key name contains an invalid character";
				return {};
			}
		}
		command.argument = argument;
	}
	else if (command.kind == CommandKind::MOUSE_MOVE
		|| command.kind == CommandKind::MOUSE_DOWN
		|| command.kind == CommandKind::MOUSE_UP
		|| command.kind == CommandKind::MOUSE_CLICK)
	{
		// Full command-specific validation is performed by the runtime parser.
		// Bound the wire payload here so malformed stdin cannot grow unbounded.
		if (argument.empty() || argument.size() > 64)
		{
			error = "mouse command requires bounded arguments";
			return {};
		}
		for (const unsigned char character : argument)
		{
			if (character < 32 || character == 127)
			{
				error = "mouse command contains an invalid character";
				return {};
			}
		}
		command.argument = argument;
	}
	else if (!argument.empty())
	{
		error = std::string(commandName(command.kind)) + " does not accept an argument";
		return {};
	}
	return command;
}

inline Json uiStateToJson(const UiState& state)
{
	return Json{
		{"ui_state_version", state.version},
		{"context", state.context},
		{"screen", state.screen},
		{"focused_widget", state.focusedWidget},
		{"selected_item", state.selectedItem},
		{"modal", state.modal.empty() ? Json(nullptr) : Json(state.modal)},
		{"menu_path", state.menuPath},
		{"tab", state.tab.empty() ? Json(nullptr) : Json(state.tab)},
		{"text_input", state.textInput},
		{"keyboard_navigation", state.keyboardNavigation},
		{"mouse_required", state.mouseRequired}
	};
}

inline bool actionStreamPlaybackCanQueue(
	const bool automationEnabled,
	const bool hasOwnedSession,
	const bool hasWindow,
	const bool singlePlayer,
	const bool splitScreen)
{
	return automationEnabled && hasOwnedSession && hasWindow
		&& singlePlayer && !splitScreen;
}

inline bool actionStreamPlaybackCanActivatePending(
	const bool uiReady,
	const bool focused,
	const bool focusFresh)
{
	return uiReady && focused && focusFresh;
}

inline bool actionStreamPlaybackSessionAllowed(
	const bool automationEnabled,
	const bool hasOwnedSession,
	const bool hasWindow,
	const bool uiReady,
	const bool singlePlayer,
	const bool splitScreen,
	const bool focused,
	const bool focusFresh)
{
	return automationEnabled && hasOwnedSession && hasWindow && uiReady
		&& singlePlayer && !splitScreen && focused && focusFresh;
}

inline bool actionStreamPlaybackCanQueueInMode(const bool diagnosticRestoreMode,
	const bool automationEnabled, const bool hasOwnedSession, const bool hasWindow,
	const bool singlePlayer, const bool splitScreen)
{
	return !diagnosticRestoreMode && actionStreamPlaybackCanQueue(
		automationEnabled, hasOwnedSession, hasWindow, singlePlayer, splitScreen);
}

inline bool actionStreamPlaybackCanActivatePendingInMode(const bool diagnosticRestoreMode,
	const bool uiReady, const bool focused, const bool focusFresh)
{
	return !diagnosticRestoreMode
		&& actionStreamPlaybackCanActivatePending(uiReady, focused, focusFresh);
}

inline bool actionStreamPlaybackSessionAllowedInMode(const bool diagnosticRestoreMode,
	const bool automationEnabled, const bool hasOwnedSession, const bool hasWindow,
	const bool uiReady, const bool singlePlayer, const bool splitScreen,
	const bool focused, const bool focusFresh)
{
	return !diagnosticRestoreMode && actionStreamPlaybackSessionAllowed(
		automationEnabled, hasOwnedSession, hasWindow, uiReady, singlePlayer,
		splitScreen, focused, focusFresh);
}

// Diagnostic restore and unsupported full-state schemas must never activate
// replay. The last argument is false until native restoration has been
// validated for the captured full-state schema.
inline bool capsuleReplayPlaybackAllowed(const bool diagnosticRestoreMode,
	const bool restoreSucceeded, const bool replayDataPresent,
	const bool nativeFullStateRestoreSupported)
{
	return !diagnosticRestoreMode && restoreSucceeded && replayDataPresent
		&& nativeFullStateRestoreSupported;
}

inline bool replayOriginInputDispatchAllowed(const bool diagnosticRestoreMode)
{
	return !diagnosticRestoreMode;
}

template <typename Container, typename Release>
inline void releaseHeldInputs(Container& heldInputs, Release release)
{
	for (auto input = heldInputs.begin(); input != heldInputs.end();)
	{
		if (release(*input)) input = heldInputs.erase(input);
		else ++input;
	}
}

template <typename Push, typename Cancel, typename HasPendingCleanup>
inline bool dispatchActionStreamPush(const bool replayDispatchAllowed, Push push,
	const std::uint64_t failedSequence,
	const std::string& reason, Cancel cancel,
	HasPendingCleanup hasPendingCleanup, Json& failureRecord)
{
	if (!replayDispatchAllowed)
	{
		failureRecord = Json{{"type", "action_stream_playback"}, {"status", "suppressed"},
			{"failed_sequence", failedSequence},
			{"reason", "diagnostic restore mode forbids replay input"},
			{"cleanup_pending", hasPendingCleanup()}};
		return false;
	}
	if (push())
	{
		failureRecord = Json::object();
		return true;
	}
	cancel();
	failureRecord = Json{{"type", "action_stream_playback"}, {"status", "partial"},
		{"failed_sequence", failedSequence}, {"reason", reason},
		{"cleanup_pending", hasPendingCleanup()}};
	return false;
}

// Natural playback completion is provisional until replay-generated SDL input
// is drained and acknowledged. A successful terminal result also waits until
// at least one actual simulation tick has consumed that input. Failed delivery
// or incomplete release cleanup can still terminate as FAILED after the poll.
class PlaybackCompletionBarrier
{
public:
	enum class Result { WAITING, COMPLETE, FAILED };

	void begin() { pending = true; }
	void cancel() { pending = false; }
	bool isPending() const { return pending; }
	Result afterDrainedPoll(bool acknowledgementsComplete, bool inputsClean,
		bool simulationAdvanced)
	{
		if (!pending) return Result::WAITING;
		if (!acknowledgementsComplete || !inputsClean)
		{
			pending = false;
			return Result::FAILED;
		}
		if (!simulationAdvanced) return Result::WAITING;
		pending = false;
		return Result::COMPLETE;
	}

private:
	bool pending = false;
};

inline Json gameplayStateResponse(Json state, const std::string& sessionId,
	const std::string& lifecycleStage, const bool fresh,
	const std::uint64_t frame, const std::uint64_t monotonicSampleMs)
{
	state["gameplay_state_version"] = 1;
	state["session_id"] = sessionId.empty() ? Json(nullptr) : Json(sessionId);
	state["lifecycle_stage"] = lifecycleStage;
	state["fresh"] = fresh;
	state["sample_frame"] = frame;
	state["sample_monotonic_ms"] = monotonicSampleMs;
	return state;
}

// Runtime functions are implemented in automatia_ui.cpp and are no-ops unless
// the explicit automation/debug UI mode is enabled.
void enable(bool value);
void enableKeyboard(bool value);
void enableMouse(bool value);
bool setDiagnosticRestoreMode(bool value);
bool diagnosticRestoreMode();
std::uint64_t replayOriginEventsDispatched();
std::uint64_t replayOriginEventsConsumed();
void setDiagnosticCapsuleContext(const std::string& capsuleIdentity, bool actionStreamPresent);
void setDiagnosticNativeRestoreStatus(bool succeeded, const std::string& detail = {});
// Fatal startup-only restore failure: publish diagnostics and FAILED readiness,
// disable all automation input paths, and clear queued replay work.
void reportStartupRestoreFailure(const std::string& detail);
bool setSessionId(const std::string& value);
bool enabled();
bool keyboardEnabled();
bool mouseEnabled();
bool isInjectedKeyboardEvent(std::uint8_t markerA, std::uint8_t markerB);
bool isReplayKeyboardEvent(std::uint8_t markerA, std::uint8_t markerB);
// Shared production SDL keyboard-event boundary used by game.cpp's event loop.
// Returns false only when an injected press fails its ownership/focus checks.
bool dispatchKeyboardInputEvent(int key, bool down, std::uint32_t windowId,
	std::uint8_t markerA, std::uint8_t markerB);
bool observeKeyboardEvent(int key, bool down, bool automatiaSource, bool replaySource = false);
void recordConsumedKeyboardEvent(int key, bool down, bool replaySource = false,
	const char* consumptionPath = "SDL_PollEvent");
bool allowInjectedKeyboardPress(int key, std::uint32_t windowId, bool replaySource);
void processInputSafetyBoundary();
bool beginActionStreamRecording(const std::string& buildIdentity, std::uint64_t checkpointTick, std::string& error);
bool snapshotActionStream(std::uint64_t failureTick, AutomatiaReplay::ActionStream& stream, std::string& error);
void stopActionStreamRecording();
bool actionStreamRecordingFailed();
bool actionStreamRecordingActive();
bool startActionStreamPlayback(const AutomatiaReplay::ActionStream& stream,
	const std::string& buildIdentity, std::string& error);
bool queueActionStreamPlayback(const AutomatiaReplay::ActionStream& stream,
	const std::string& buildIdentity, std::string& error);
void cancelActionStreamPlayback();
void shutdownKeyboard();
void shutdownMouse();
bool allowInjectedMouseEvent(std::uint32_t eventType, std::uint32_t windowId,
	std::uint32_t deviceId, std::uint8_t button, int x, int y);
void observeInjectedMouseEvent(std::uint32_t eventType, std::uint32_t windowId,
	std::uint32_t deviceId, std::uint8_t button, int x, int y);
Json currentUiState();
Json currentGameplayStateSnapshot(bool gameplayContext);
void observeWindowFocusEvent(std::uint32_t windowId, bool gained);
// Dispatch due replay events before SDL polling. True means playback was active
// for this input batch, so the caller must not skip scheduled simulation ticks.
bool processActionStreamPlaybackBeforeInput();
void processFrameBeforeGui();
void processFrameAfterGui();
void processPlaybackAcknowledgementBoundary(bool simulationAdvanced);

} // namespace AutomatiaUI
