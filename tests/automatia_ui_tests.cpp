#include "automatia_ui.hpp"
#include "automatia_resource_path.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <set>
#include <chrono>
#include <fstream>

int main()
{
	using namespace AutomatiaUI;
	// Exercise the same native resolver used by physfsFormatMapName with real
	// files and distinct CWD/data roots. Never create fixtures in the repository.
	const auto originalCwd = std::filesystem::current_path();
	const auto resourceTestRoot = std::filesystem::temp_directory_path()
		/ ("automatia-resource-path-" + std::to_string(
			std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(resourceTestRoot / "session/maps");
	std::filesystem::create_directories(resourceTestRoot / "licensed/maps");
	const std::string fixtureName = "maps/automatia_recording_room_v1.lmp";
	std::ofstream(resourceTestRoot / "session" / fixtureName) << "isolated";
	std::ofstream(resourceTestRoot / "licensed" / fixtureName) << "licensed";
	std::filesystem::current_path(resourceTestRoot / "session");
	const auto isolatedMap = BaronyResourcePaths::absoluteMapSource("./", fixtureName);
	assert(std::filesystem::path(isolatedMap).is_absolute());
	assert(std::filesystem::equivalent(isolatedMap, resourceTestRoot / "session" / fixtureName));
	std::string isolatedContents;
	std::ifstream(isolatedMap) >> isolatedContents;
	assert(isolatedContents == "isolated");
	const auto licensedRoot = (resourceTestRoot / "licensed").string();
	const auto licensedMap = BaronyResourcePaths::absoluteMapSource(licensedRoot.c_str(), fixtureName);
	assert(std::filesystem::equivalent(licensedMap, resourceTestRoot / "licensed" / fixtureName));
	assert(BaronyResourcePaths::absoluteMapSource(nullptr, fixtureName).empty());
	assert(BaronyResourcePaths::absoluteMapSource("", fixtureName).empty());
	std::filesystem::current_path(originalCwd);
	std::filesystem::remove_all(resourceTestRoot);
	std::string error;
	const KeyTapDeadline tap{1733, 50, 1000};
	assert(!tap.expired(1733, 50, 1000, true, true));
	assert(!tap.expired(1734, 51, 1010, true, true));
	assert(tap.expired(1735, 51, 1010, true, true));
	// No GUI frame or another MCP call is needed, even for 628 catch-up ticks.
	assert(tap.expired(2361, 50, 1010, true, true));
	assert(tap.expired(1733, 52, 1010, true, true));
	assert(tap.expired(1733, 50, 1100, true, true));
	assert(tap.expired(1733, 50, 1000, false, true));
	assert(tap.expired(1733, 50, 1000, true, false));
	assert(tap.expired(0, 50, 1000, true, true));

	const Command correlatedState = parseCommand("@abc-12 get_ui_state", error);
	assert(error.empty() && correlatedState.requestId == "abc-12");
	const Command correlatedKey = parseCommand("@req_7 key_down W", error);
	assert(error.empty() && correlatedKey.requestId == "req_7");
	assert(correlatedKey.kind == CommandKind::KEY_DOWN && correlatedKey.argument == "W");
	assert(parseCommand("@bad! get_ui_state", error).kind == CommandKind::UNKNOWN);
	assert(!error.empty());
	const Command skipStory = parseCommand("@story-9 skip_story_intro", error);
	assert(error.empty() && skipStory.kind == CommandKind::SKIP_STORY_INTRO);
	assert(std::string(commandName(skipStory.kind)) == "skip_story_intro");
	assert(skipStory.argument.empty() && skipStory.requestId == "story-9");
	assert(parseCommand("skip_story_intro arbitrary", error).kind == CommandKind::UNKNOWN);
	assert(!error.empty());
	assert(storyIntroSkipAllowed(true, true, true, true, true, true));
	assert(!storyIntroSkipAllowed(false, true, true, true, true, true));
	assert(!storyIntroSkipAllowed(true, false, true, true, true, true));
	assert(!storyIntroSkipAllowed(true, true, false, true, true, true));
	assert(!storyIntroSkipAllowed(true, true, true, false, true, true));
	assert(!storyIntroSkipAllowed(true, true, true, true, false, true));
	assert(!storyIntroSkipAllowed(true, true, true, true, true, false));
	assert(std::string(lifecycleStageName(LifecycleStage::UI_READY)) == "UI_READY");
	// Capsule restore may queue playback before the first gameplay UI frame,
	// but it must still belong to an enabled, owned, windowed single-player session.
	assert(actionStreamPlaybackCanQueue(true, true, true, true, false));
	assert(!actionStreamPlaybackCanQueue(false, true, true, true, false));
	assert(!actionStreamPlaybackCanQueue(true, false, true, true, false));
	assert(!actionStreamPlaybackCanQueue(true, true, false, true, false));
	assert(!actionStreamPlaybackCanQueue(true, true, true, false, false));
	assert(!actionStreamPlaybackCanQueue(true, true, true, true, true));
	assert(!actionStreamPlaybackCanQueueInMode(true, true, true, true, true, false));
	assert(actionStreamPlaybackCanQueueInMode(false, true, true, true, true, false));
	assert(actionStreamPlaybackCanActivatePending(true, true, true));
	assert(!actionStreamPlaybackCanActivatePendingInMode(true, true, true, true));
	assert(actionStreamPlaybackCanActivatePendingInMode(false, true, true, true));
	assert(!actionStreamPlaybackCanActivatePendingInMode(true, false, true, true));
	assert(!actionStreamPlaybackCanActivatePendingInMode(true, true, false, true));
	assert(!actionStreamPlaybackCanActivatePendingInMode(true, true, true, false));
	assert(!actionStreamPlaybackCanActivatePending(false, true, true));
	assert(!actionStreamPlaybackCanActivatePending(true, false, true));
	assert(!actionStreamPlaybackCanActivatePending(true, true, false));
	assert(actionStreamPlaybackSessionAllowed(true, true, true, true, true, false, true, true));
	assert(!actionStreamPlaybackSessionAllowedInMode(true, true, true, true, true, true, false, true, true));
	assert(actionStreamPlaybackSessionAllowedInMode(false, true, true, true, true, true, false, true, true));
	assert(!actionStreamPlaybackSessionAllowed(false, true, true, true, true, false, true, true));
	assert(!actionStreamPlaybackSessionAllowed(true, false, true, true, true, false, true, true));
	assert(!actionStreamPlaybackSessionAllowed(true, true, false, true, true, false, true, true));
	assert(!actionStreamPlaybackSessionAllowed(true, true, true, false, true, false, true, true));
	assert(!actionStreamPlaybackSessionAllowed(true, true, true, true, false, false, true, true));
	assert(!actionStreamPlaybackSessionAllowed(true, true, true, true, true, true, true, true));
	assert(!actionStreamPlaybackSessionAllowed(true, true, true, true, true, false, false, true));
	assert(!actionStreamPlaybackSessionAllowed(true, true, true, true, true, false, true, false));
	std::set<int> playbackHeldInputs{1, 2};
	releaseHeldInputs(playbackHeldInputs, [](const int input) { return input == 1; });
	assert(playbackHeldInputs.size() == 1 && playbackHeldInputs.count(2) == 1);
	releaseHeldInputs(playbackHeldInputs, [](const int) { return true; });
	assert(playbackHeldInputs.empty());
	bool playbackCancelledOnPushFailure = false;
	std::set<int> pendingCleanup{3};
	Json partialPlayback;
	const bool acceptedAfterFailure = dispatchActionStreamPush(true, [] { return false; }, 17,
		"SDL event queue rejected replay input",
		[&] { playbackCancelledOnPushFailure = true; },
		[&] { return !pendingCleanup.empty(); }, partialPlayback);
	assert(!acceptedAfterFailure);
	assert(playbackCancelledOnPushFailure);
	assert(partialPlayback.at("type") == "action_stream_playback");
	assert(partialPlayback.at("status") == "partial");
	assert(partialPlayback.at("failed_sequence") == 17);
	assert(partialPlayback.at("reason") == "SDL event queue rejected replay input");
	assert(partialPlayback.at("cleanup_pending") == true);
	bool cancelledAfterAcceptedPush = false;
	Json noFailureRecord;
	assert(dispatchActionStreamPush(true, [] { return true; }, 18, "unused",
		[&] { cancelledAfterAcceptedPush = true; }, [] { return false; }, noFailureRecord));
	assert(!cancelledAfterAcceptedPush && noFailureRecord.empty());
	bool diagnosticPushCalled = false;
	bool diagnosticCancelCalled = false;
	Json diagnosticSuppression;
	assert(!dispatchActionStreamPush(false, [&] { diagnosticPushCalled = true; return true; },
		19, "unused", [&] { diagnosticCancelCalled = true; }, [] { return false; },
		diagnosticSuppression));
	assert(!diagnosticPushCalled && !diagnosticCancelCalled);
	assert(diagnosticSuppression.at("status") == "suppressed");
	assert(!capsuleReplayPlaybackAllowed(true, true, true, true));
	assert(!capsuleReplayPlaybackAllowed(true, false, true, true));
	assert(!capsuleReplayPlaybackAllowed(false, false, true, true));
	assert(capsuleReplayPlaybackAllowed(false, true, true, true));
	assert(!capsuleReplayPlaybackAllowed(false, true, false, true));
	assert(!capsuleReplayPlaybackAllowed(false, true, true, false));
	assert(!replayOriginInputDispatchAllowed(true));
	assert(replayOriginInputDispatchAllowed(false));
	assert(diagnosticRestoreReadOnlyCommandAllowed(CommandKind::GET_AUTOMATION_STATE));
	assert(diagnosticRestoreReadOnlyCommandAllowed(CommandKind::CAPTURE_EVIDENCE));
	assert(diagnosticRestoreReadOnlyCommandAllowed(CommandKind::QUIT));
	assert(!diagnosticRestoreReadOnlyCommandAllowed(CommandKind::UI_CANCEL));
	assert(!diagnosticRestoreReadOnlyCommandAllowed(CommandKind::KEY_TAP));
	assert(!diagnosticRestoreReadOnlyCommandAllowed(CommandKind::MOUSE_CLICK));
	// At both recorded movement ticks, even UI_READY, focus regain, or a later
	// cancellation cannot open the production replay-dispatch policy gate.
	int diagnosticDispatches = 0;
	for (const std::uint64_t tick : {1396ULL, 1397ULL})
	{
		(void)tick;
		assert(!dispatchActionStreamPush(replayOriginInputDispatchAllowed(true),
			[&] { ++diagnosticDispatches; return true; }, tick,
			"unused", [] {}, [] { return false; }, diagnosticSuppression));
	}
	assert(diagnosticDispatches == 0);
	// UI_READY/focus can permit normal activation, but cannot override the separate diagnostic-mode gate.
	assert(actionStreamPlaybackCanActivatePending(true, true, true));
	assert(!actionStreamPlaybackCanActivatePending(false, true, true));
	// A failed release remains pending for a later cleanup attempt after playback
	// has terminated, rather than being falsely reported as fully cleaned up.
	releaseHeldInputs(pendingCleanup, [](const int) { return false; });
	assert(pendingCleanup.count(3) == 1);
	releaseHeldInputs(pendingCleanup, [](const int) { return true; });
	assert(pendingCleanup.empty());
	PlaybackCompletionBarrier completionBarrier;
	assert(completionBarrier.afterDrainedPoll(true, true, false) == PlaybackCompletionBarrier::Result::WAITING);
	completionBarrier.begin();
	// Final SDL dispatch is still outstanding before the next poll; a single
	// post-drain boundary can complete only after its consumption acknowledgement.
	assert(completionBarrier.isPending());
	assert(completionBarrier.afterDrainedPoll(true, true, true) == PlaybackCompletionBarrier::Result::COMPLETE);
	assert(!completionBarrier.isPending());
	completionBarrier.begin();
	assert(completionBarrier.afterDrainedPoll(false, true, true) == PlaybackCompletionBarrier::Result::FAILED);
	completionBarrier.begin();
	assert(completionBarrier.afterDrainedPoll(true, false, true) == PlaybackCompletionBarrier::Result::FAILED);
	completionBarrier.begin();
	completionBarrier.cancel();
	assert(completionBarrier.afterDrainedPoll(true, true, false) == PlaybackCompletionBarrier::Result::WAITING);
	const Json menuTelemetry = gameplayStateResponse(
		Json{{"map", nullptr}, {"local_player", nullptr},
			{"unavailable", Json{{"local_player", "UI context is not active gameplay"}}}},
		"", "UI_READY", true, 42, 123456);
	assert(menuTelemetry.at("gameplay_state_version") == 1);
	assert(menuTelemetry.at("session_id").is_null());
	assert(menuTelemetry.at("lifecycle_stage") == "UI_READY");
	assert(menuTelemetry.at("fresh") == true);
	assert(menuTelemetry.at("sample_frame") == 42);
	assert(menuTelemetry.at("sample_monotonic_ms") == 123456);
	assert(menuTelemetry.at("local_player").is_null());
	assert(menuTelemetry.at("unavailable").at("local_player")
		== "UI context is not active gameplay");

	const Command up = parseCommand("ui_up", error);
	assert(error.empty());
	assert(up.kind == CommandKind::UI_UP);
	assert(std::string(semanticAction(up.kind)) == "MenuUp");
	assert(isNavigationCommand(up.kind));

	const Command capture = parseCommand("capture_bug_capsule stair_transition", error);
	assert(error.empty());
	assert(capture.kind == CommandKind::CAPTURE_BUG_CAPSULE);
	assert(capture.argument == "stair_transition");

	const Command unnamedCapture = parseCommand("capture_bug_capsule", error);
	assert(error.empty());
	assert(unnamedCapture.kind == CommandKind::CAPTURE_BUG_CAPSULE);
	assert(unnamedCapture.argument.empty());

	const Command invalid = parseCommand("execute_shell dir", error);
	assert(invalid.kind == CommandKind::UNKNOWN);
	assert(!error.empty());

	const Command extraArgument = parseCommand("ui_cancel now", error);
	assert(extraArgument.kind == CommandKind::UNKNOWN);
	assert(!error.empty());

	const Command unsafeName = parseCommand("capture_bug_capsule ../escape", error);
	assert(unsafeName.kind == CommandKind::UNKNOWN);
	assert(!error.empty());

	const Command keyDown = parseCommand("key_down W", error);
	assert(error.empty() && keyDown.kind == CommandKind::KEY_DOWN);
	assert(keyDown.argument == "W");
	const Command keyUp = parseCommand("key_up Left Shift", error);
	assert(error.empty() && keyUp.kind == CommandKind::KEY_UP);
	assert(keyUp.argument == "Left Shift");
	const Command keyTap = parseCommand("key_tap Space", error);
	assert(error.empty() && keyTap.kind == CommandKind::KEY_TAP);
	const Command releaseAll = parseCommand("key_release_all", error);
	assert(error.empty() && releaseAll.kind == CommandKind::KEY_RELEASE_ALL);
	const Command mouseMove = parseCommand("mouse_move 200 100", error);
	assert(error.empty() && mouseMove.kind == CommandKind::MOUSE_MOVE);
	assert(mouseMove.argument == "200 100");
	const Command mouseDown = parseCommand("mouse_down left 200 100", error);
	assert(error.empty() && mouseDown.kind == CommandKind::MOUSE_DOWN);
	const Command mouseUp = parseCommand("mouse_up right", error);
	assert(error.empty() && mouseUp.kind == CommandKind::MOUSE_UP);
	const Command mouseClick = parseCommand("mouse_click right 1000 600", error);
	assert(error.empty() && mouseClick.kind == CommandKind::MOUSE_CLICK);
	const Command mouseRelease = parseCommand("mouse_release_all", error);
	assert(error.empty() && mouseRelease.kind == CommandKind::MOUSE_RELEASE_ALL);
	assert(parseCommand("mouse_release_all extra", error).kind == CommandKind::UNKNOWN);
	assert(!error.empty());
	const Command oversizedMouse = parseCommand("mouse_move " + std::string(65, '1'), error);
	assert(oversizedMouse.kind == CommandKind::UNKNOWN && !error.empty());
	assert(parseCommand("key_down", error).kind == CommandKind::UNKNOWN);
	assert(!error.empty());
	assert(parseCommand("key_up " + std::string(33, 'x'), error).kind == CommandKind::UNKNOWN);
	assert(!error.empty());
	const Command multiwordKey = parseCommand("key_down W extra", error);
	assert(multiwordKey.kind == CommandKind::KEY_DOWN);
	assert(multiwordKey.argument == "W extra"); // SDL runtime validation rejects unknown names.
	assert(parseCommand("key_release_all W", error).kind == CommandKind::UNKNOWN);
	assert(!error.empty());
	assert(std::string(commandName(CommandKind::KEY_TAP)) == "key_tap");

	KeyboardKeyState keyState;
	assert(!keyState.isDown('w'));
	assert(!keyboardCommandsEnabled(false, false));
	assert(!keyboardCommandsEnabled(true, false));
	assert(!keyboardCommandsEnabled(false, true));
	assert(keyboardCommandsEnabled(true, true));
	assert(!keyboardPressAllowed(false, true, true));
	assert(!keyboardPressAllowed(true, false, true));
	assert(!keyboardPressAllowed(true, true, false));
	assert(keyboardPressAllowed(true, true, true));
	assert(gameWindowFocusConfirmed(2, true, true, false, false, false));
	assert(gameWindowFocusConfirmed(2, true, true, true, true, true));
	assert(!gameWindowFocusConfirmed(2, false, false, false, false, false));
	assert(!gameWindowFocusConfirmed(2, true, false, false, false, false));
	assert(!gameWindowFocusConfirmed(0, true, true, false, false, false));
	assert(!gameWindowFocusConfirmed(2, true, true, true, false, false));
	assert(!gameWindowFocusConfirmed(2, true, true, true, true, false));
	// Focus moving away and returning is sampled anew, not inferred from readiness.
	assert(!gameWindowFocusConfirmed(2, false, false, true, true, false));
	assert(gameWindowFocusConfirmed(2, true, true, true, true, true));
	assert(keyboardPressAllowed(true, true, true, true, true));
	assert(!keyboardPressAllowed(true, true, false, true, true));
	assert(!keyboardPressAllowed(true, true, true, true, false));
	assert(keyboardReleaseAllowed(true, true)); // key-up remains available without focus.
	assert(!mouseCommandsEnabled(false, true));
	assert(!mouseCommandsEnabled(true, false));
	assert(mouseCommandsEnabled(true, true));
	assert(!mousePressAllowed(true, true, false, true, true));
	assert(!mousePressAllowed(true, true, true, false, true));
	assert(!mousePressAllowed(true, true, true, true, false));
	assert(mousePressAllowed(true, true, true, true, true));
	assert(mouseReleaseAllowed(true, true)); // button-up remains allowed after focus loss.
	assert(!mouseCoordinatesInBounds(-1, 0, 1280, 720));
	assert(!mouseCoordinatesInBounds(1280, 0, 1280, 720));
	assert(!mouseCoordinatesInBounds(0, 720, 1280, 720));
	assert(mouseCoordinatesInBounds(1279, 719, 1280, 720));
	assert(isAutomatiaMouseDevice(AUTOMATIA_MOUSE_DEVICE_MARKER));
	assert(!isAutomatiaMouseDevice(AUTOMATIA_MOUSE_DEVICE_MARKER - 1));
	assert(isOwnedAutomatiaMouseEvent(7, 7, AUTOMATIA_MOUSE_DEVICE_MARKER));
	assert(!isOwnedAutomatiaMouseEvent(8, 7, AUTOMATIA_MOUSE_DEVICE_MARKER));
	assert(!isOwnedAutomatiaMouseEvent(7, 0, AUTOMATIA_MOUSE_DEVICE_MARKER));
	assert(!isOwnedAutomatiaMouseEvent(7, 7, AUTOMATIA_MOUSE_DEVICE_MARKER - 1));
	assert(injectedMouseEventAllowed(InjectedMouseEventKind::BUTTON_DOWN, 7, 7,
		AUTOMATIA_MOUSE_DEVICE_MARKER, true, true, true, true, true));
	assert(!injectedMouseEventAllowed(InjectedMouseEventKind::BUTTON_DOWN, 7, 7,
		AUTOMATIA_MOUSE_DEVICE_MARKER, true, true, true, false, true));
	assert(!injectedMouseEventAllowed(InjectedMouseEventKind::MOTION, 7, 7,
		AUTOMATIA_MOUSE_DEVICE_MARKER, true, true, true, true, false));
	assert(injectedMouseEventAllowed(InjectedMouseEventKind::BUTTON_UP, 7, 7,
		AUTOMATIA_MOUSE_DEVICE_MARKER, true, true, true, false, false));
	assert(injectedMouseEventAllowed(InjectedMouseEventKind::BUTTON_UP, 7, 7,
		AUTOMATIA_MOUSE_DEVICE_MARKER, false, false, false, false, false));
	assert(injectedMouseEventAllowed(InjectedMouseEventKind::BUTTON_DOWN, 7, 7,
		99, true, true, true, false, false)); // physical events retain normal handling.
	assert(!focusSampleIsFresh(2000, 500, 1000));
	assert(focusSampleIsFresh(1500, 500, 1000));
	assert(!focusSampleIsFresh(499, 500, 1000));
	// SDL and native foreground disagreement is fail-closed even when SDL says focused.
	assert(!gameWindowFocusConfirmed(2, true, true, true, true, false));

	FocusTransitionHistory focusHistory;
	FocusTransition focusedSample;
	focusedSample.monotonicTimestampMs = 1000;
	focusedSample.frameNumber = 10;
	focusedSample.sdlWindowId = 2;
	focusedSample.sdlKeyboardFocus = true;
	focusedSample.sdlInputFocus = true;
	focusedSample.nativeCheckRequired = true;
	focusedSample.nativeCheckAvailable = true;
	focusedSample.nativeForegroundMatches = true;
	focusedSample.overallFocused = true;
	focusedSample.reason = "initial_sample";
	assert(focusHistory.observe(focusedSample));
	FocusTransition repeatedSample = focusedSample;
	repeatedSample.monotonicTimestampMs = 1016;
	repeatedSample.frameNumber = 11;
	repeatedSample.reason = "frame_sample";
	assert(!focusHistory.observe(repeatedSample));
	assert(focusHistory.size() == 1);
	// A short loss and recovery between MCP queries is retained from SDL events.
	FocusTransition lostSample = focusedSample;
	lostSample.monotonicTimestampMs = 1020;
	lostSample.frameNumber = 11;
	lostSample.sdlKeyboardFocus = false;
	lostSample.sdlInputFocus = false;
	lostSample.nativeForegroundMatches = false;
	lostSample.overallFocused = false;
	lostSample.reason = "SDL_WINDOWEVENT_FOCUS_LOST";
	assert(focusHistory.observe(lostSample));
	FocusTransition restoredSample = focusedSample;
	restoredSample.monotonicTimestampMs = 1035;
	restoredSample.frameNumber = 12;
	restoredSample.reason = "SDL_WINDOWEVENT_FOCUS_GAINED";
	assert(focusHistory.observe(restoredSample));
	assert(focusHistory.size() == 3);
	assert(focusHistory.samples()[1].reason == "SDL_WINDOWEVENT_FOCUS_LOST");
	assert(focusHistory.samples()[2].overallFocused);
	assert(focusHistory.toJson().size() == 3);
	const Json focusRecord = focusHistory.samples()[0].toJson();
	assert(focusRecord.contains("sdl_window_id"));
	assert(focusRecord.contains("native_foreground_match"));
	assert(!focusRecord.contains("hwnd"));
	assert(!focusRecord.contains("window_title"));
	for (std::uint64_t i = 0; i < 40; ++i)
	{
		FocusTransition changed = focusedSample;
		changed.monotonicTimestampMs = 2000 + i;
		changed.frameNumber = 20 + i;
		changed.sdlKeyboardFocus = (i % 2) == 0;
		changed.sdlInputFocus = changed.sdlKeyboardFocus;
		changed.nativeForegroundMatches = changed.sdlKeyboardFocus;
		changed.overallFocused = changed.sdlKeyboardFocus;
		changed.reason = "frame_sample";
		focusHistory.observe(changed);
	}
	assert(focusHistory.size() == FocusTransitionHistory::CAPACITY);
	focusHistory.clear();
	assert(focusHistory.size() == 0);
	assert(keyState.observe('w', true, false)); // physical W is down.
	assert(keyState.isPhysicalDown('w'));
	assert(keyState.observe('w', true, true)); // both sources held.
	assert(keyState.observe('w', false, true)); // releasing Automatia preserves physical W.
	assert(keyState.observe('w', false, false) == false);
	assert(keyState.observe('a', true, true));
	keyState.clearAutomatia();
	assert(!keyState.isDown('a'));

	UiState state;
	state.context = "MENU";
	state.screen = "SETTINGS";
	state.focusedWidget = "SETTINGS.VIDEO.FULLSCREEN";
	state.selectedItem = "setting_fullscreen";
	state.modal = "video";
	state.menuPath = {"main_menu", "settings", "video"};
	state.tab = "VIDEO";
	state.keyboardNavigation = true;
	state.mouseRequired = false;
	const Json document = uiStateToJson(state);
	assert(document.at("ui_state_version").get<std::uint32_t>() == UI_STATE_VERSION);
	assert(document.at("screen") == "SETTINGS");
	assert(document.at("focused_widget") == "SETTINGS.VIDEO.FULLSCREEN");
	assert(document.at("menu_path").size() == 3);
	assert(document.at("keyboard_navigation").get<bool>());
	assert(!document.at("mouse_required").get<bool>());

	const Command commands[] = {
		parseCommand("get_ui_state", error),
		parseCommand("get_automation_state", error),
		parseCommand("ui_down", error),
		parseCommand("ui_left", error),
		parseCommand("ui_right", error),
		parseCommand("ui_confirm", error),
		parseCommand("ui_cancel", error),
		parseCommand("capture_evidence", error),
		parseCommand("quit", error)
	};
	for (const Command& command : commands)
	{
		assert(command.kind != CommandKind::UNKNOWN);
	}
	return 0;
}
