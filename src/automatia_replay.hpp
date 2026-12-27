#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sam/framework/nlohmann/json.hpp"

namespace AutomatiaReplay
{

using Json = nlohmann::json;

constexpr std::uint32_t MIN_SUPPORTED_VERSION = 1;
constexpr std::uint32_t CURRENT_VERSION = 2;
constexpr std::size_t DEFAULT_MAX_FRAMES = 30U * 50U;
constexpr std::uint32_t CURRENT_ACTION_STREAM_VERSION = 1;
constexpr std::size_t MAX_ACTION_STREAM_EVENTS = 100000;
constexpr int MAX_ACTION_STREAM_WINDOW_DIMENSION = 16384;

struct ActionState
{
	std::string action;
	float analog = 0.0f;
	bool binary = false;
	bool consumed = false;
	std::uint32_t heldTicks = 0;
};

struct Frame
{
	std::uint64_t tick = 0;
	std::vector<ActionState> actions;
	bool inputDisabled = false;
};

struct Log
{
	std::uint32_t version = CURRENT_VERSION;
	std::uint64_t checkpointTick = 0;
	std::uint64_t failureTick = 0;
	std::vector<Frame> frames;
};

// Raw MCP-originated input is a separate format from logical per-frame replay.
// It is intentionally not embedded in Log so replay v1 hashes and consumers
// retain their existing meaning.
struct ActionEvent
{
	std::uint64_t sequence = 0;
	std::uint64_t tick = 0;
	std::uint64_t frame = 0;
	std::string type;
	std::string key;
	std::string button;
	int x = 0;
	int y = 0;
	int windowWidth = 0;
	int windowHeight = 0;
};

enum class ActionPlaybackDispatchKind { KEY, MOUSE_MOVE, MOUSE_BUTTON };

struct ActionPlaybackDispatch
{
	std::uint64_t sequence = 0;
	std::uint64_t tick = 0;
	std::uint64_t frame = 0;
	ActionPlaybackDispatchKind kind = ActionPlaybackDispatchKind::KEY;
	std::string key;
	std::string button;
	bool down = false;
	int x = 0;
	int y = 0;
	int windowWidth = 0;
	int windowHeight = 0;
};

struct ActionStream
{
	std::uint32_t version = CURRENT_ACTION_STREAM_VERSION;
	std::uint64_t checkpointTick = 0;
	std::uint64_t failureTick = 0;
	std::string sessionId;
	std::string buildIdentity;
	std::vector<ActionEvent> events;
};

// Game-thread-owned recorder for consumed MCP input edges. Sequence numbers are
// assigned at append time so keyboard and mouse share one observed order.
class ActionStreamRecorder
{
public:
	bool begin(const std::string& sessionId, const std::string& buildIdentity,
		std::uint64_t checkpointTick, std::string& error);
	bool record(ActionEvent event, std::string& error);
	bool snapshot(std::uint64_t failureTick, ActionStream& stream,
		std::string& error) const;
	void stop();
	bool active() const { return recording && !recorderFailed; }
	bool failed() const { return recorderFailed; }

private:
	ActionStream current;
	bool recording = false;
	bool recorderFailed = false;
};

// Side-effect-free replay cursor. Runtime dispatch remains the caller's
// responsibility and must preserve process ownership/input guards.
class ActionStreamPlayback
{
public:
	bool start(const ActionStream& stream, const std::string& expectedBuildIdentity,
		int windowWidth, int windowHeight,
		std::string& error);
	bool next(std::uint64_t currentTick, bool focused, ActionEvent& event,
		bool& available, std::string& error);
	void cancel();
	bool active() const { return playbackActive; }
	bool completedNormally() const { return playbackCompletedNormally; }
	std::size_t eventCount() const { return stream.events.size(); }
	std::uint64_t checkpointTick() const { return stream.checkpointTick; }

private:
	ActionStream stream;
	std::size_t nextIndex = 0;
	int targetWidth = 0;
	int targetHeight = 0;
	bool playbackActive = false;
	bool playbackCompletedNormally = false;
};

class RingBuffer
{
public:
	explicit RingBuffer(std::size_t maxFrames = DEFAULT_MAX_FRAMES);

	void clear();
	void record(Frame frame);
	std::size_t size() const;
	std::size_t capacity() const;
	const std::vector<Frame>& frames() const;
	std::vector<Frame> snapshotSince(std::uint64_t tick) const;

private:
	std::size_t maxFrames;
	std::vector<Frame> storedFrames;
};

bool serialize(const Log& log, Json& document, std::string& error);
bool deserialize(const Json& document, Log& log, std::string& error);
bool serializeActionStream(const ActionStream& stream, Json& document, std::string& error);
bool deserializeActionStream(const Json& document, ActionStream& stream, std::string& error);
bool makeActionPlaybackDispatch(const ActionEvent& event,
	ActionPlaybackDispatch& dispatch, std::string& error);

} // namespace AutomatiaReplay
