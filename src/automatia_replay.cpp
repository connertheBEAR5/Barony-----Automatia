#include "automatia_replay.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace AutomatiaReplay
{

namespace
{

constexpr std::size_t MAX_FRAMES_ON_DISK = 60U * 60U * 10U;
constexpr std::size_t MAX_ACTIONS_PER_FRAME = 512U;
constexpr std::size_t MAX_ACTION_NAME = 128U;
constexpr std::size_t MAX_ACTION_KEY_NAME = 32U;
constexpr std::size_t MAX_ACTION_BUILD_IDENTITY = 128U;
constexpr std::size_t MAX_ACTION_SESSION_ID = 64U;

bool actionEventHasType(const std::string& type)
{
	return type == "key_down" || type == "key_up" || type == "mouse_move"
		|| type == "mouse_button_down" || type == "mouse_button_up";
}

bool validateActionEvent(const ActionEvent& event, std::string& error)
{
	if (!actionEventHasType(event.type))
	{
		error = "action event type is not supported";
		return false;
	}
	if (event.type == "key_down" || event.type == "key_up")
	{
		static const std::set<std::string> allowedKeys = {
			"W", "A", "S", "D", "Space", "Up", "Down", "Left", "Right",
			"Left Shift", "Right Shift", "Left Ctrl", "Right Ctrl", "E", "F",
			"Q", "R", "Tab", "Escape", "Return", "1", "2", "3", "4", "5",
			"6", "7", "8", "9"
		};
		if (event.key.empty() || event.key.size() > MAX_ACTION_KEY_NAME
			|| allowedKeys.count(event.key) == 0
			|| !event.button.empty() || event.x != 0 || event.y != 0
			|| event.windowWidth != 0 || event.windowHeight != 0)
		{
			error = "keyboard action event has invalid or extraneous fields";
			return false;
		}
		for (const unsigned char character : event.key)
		{
			if (character < 32 || character == 127)
			{
				error = "keyboard action event key contains an invalid character";
				return false;
			}
		}
		return true;
	}
	if (!event.key.empty() || event.windowWidth <= 0 || event.windowHeight <= 0
		|| event.windowWidth > MAX_ACTION_STREAM_WINDOW_DIMENSION
		|| event.windowHeight > MAX_ACTION_STREAM_WINDOW_DIMENSION
		|| event.x < 0 || event.y < 0
		|| event.x >= event.windowWidth || event.y >= event.windowHeight)
	{
		error = "mouse action event has invalid coordinates or window geometry";
		return false;
	}
	if (event.type == "mouse_move")
	{
		if (!event.button.empty())
		{
			error = "mouse motion action must not specify a button";
			return false;
		}
	}
	else if (event.button != "left" && event.button != "right")
	{
		error = "mouse button action has an unsupported button";
		return false;
	}
	return true;
}

bool actionEventDocumentHasExactFields(const Json& document,
	const std::vector<std::string>& fields)
{
	if (!document.is_object() || document.size() != fields.size()) return false;
	for (const std::string& field : fields)
	{
		if (!document.contains(field)) return false;
	}
	return true;
}

bool readUnsigned(
	const Json& object,
	const char* name,
	std::uint64_t& value,
	std::string& error
)
{
	if (!object.contains(name) || !object[name].is_number_unsigned())
	{
		error = std::string("replay field '") + name + "' must be an unsigned integer";
		return false;
	}
	value = object[name].get<std::uint64_t>();
	return true;
}

} // namespace

RingBuffer::RingBuffer(const std::size_t maxFrames)
	: maxFrames(std::max<std::size_t>(1, maxFrames))
{
	storedFrames.reserve(this->maxFrames);
}

void RingBuffer::clear()
{
	storedFrames.clear();
}

void RingBuffer::record(Frame frame)
{
	std::sort(
		frame.actions.begin(),
		frame.actions.end(),
		[](const ActionState& lhs, const ActionState& rhs)
		{
			return lhs.action < rhs.action;
		});
	if (storedFrames.size() == maxFrames)
	{
		storedFrames.erase(storedFrames.begin());
	}
	storedFrames.push_back(std::move(frame));
}

std::size_t RingBuffer::size() const
{
	return storedFrames.size();
}

std::size_t RingBuffer::capacity() const
{
	return maxFrames;
}

const std::vector<Frame>& RingBuffer::frames() const
{
	return storedFrames;
}

std::vector<Frame> RingBuffer::snapshotSince(const std::uint64_t tick) const
{
	std::vector<Frame> result;
	for (const Frame& frame : storedFrames)
	{
		if (frame.tick >= tick)
		{
			result.push_back(frame);
		}
	}
	return result;
}

bool serialize(const Log& log, Json& document, std::string& error)
{
	if (log.version < MIN_SUPPORTED_VERSION || log.version > CURRENT_VERSION)
	{
		error = "unsupported replay version for serialization";
		return false;
	}
	if (log.failureTick < log.checkpointTick)
	{
		error = "replay failure tick precedes checkpoint tick";
		return false;
	}
	if (log.frames.size() > MAX_FRAMES_ON_DISK)
	{
		error = "replay contains too many frames";
		return false;
	}

	document = Json::object();
	document["format"] = "barony-automatia-logical-replay";
	document["replay_version"] = log.version;
	document["checkpoint_tick"] = log.checkpointTick;
	document["failure_tick"] = log.failureTick;
	document["frames"] = Json::array();
	std::uint64_t previousV2Tick = 0;
	bool hasPreviousV2Tick = false;
	for (const Frame& frame : log.frames)
	{
		if (log.version >= 2 && hasPreviousV2Tick
			&& frame.tick <= previousV2Tick)
		{
			error = "replay v2 input snapshot ticks must be strictly increasing";
			return false;
		}
		previousV2Tick = frame.tick;
		hasPreviousV2Tick = true;
		if (frame.tick < log.checkpointTick || frame.tick > log.failureTick)
		{
			error = "replay frame is outside the checkpoint/failure interval";
			return false;
		}
		if (frame.actions.size() > MAX_ACTIONS_PER_FRAME)
		{
			error = "replay frame contains too many logical actions";
			return false;
		}
		Json actions = Json::array();
		std::set<std::string> names;
		for (const ActionState& action : frame.actions)
		{
			if (action.action.empty() || action.action.size() > MAX_ACTION_NAME)
			{
				error = "replay action name is empty or too long";
				return false;
			}
			if (!std::isfinite(action.analog)
				|| action.analog < -1.0f || action.analog > 1.0f)
			{
				error = "replay action analog value is invalid";
				return false;
			}
			if (!names.insert(action.action).second)
			{
				error = "replay frame contains a duplicate logical action";
				return false;
			}
			Json actionDocument = Json::object();
			actionDocument["name"] = action.action;
			actionDocument["analog"] = action.analog;
			actionDocument["binary"] = action.binary;
			if (log.version >= 2)
			{
				actionDocument["consumed"] = action.consumed;
				actionDocument["held_ticks"] = action.heldTicks;
			}
			actions.push_back(std::move(actionDocument));
		}
		Json frameDocument = Json::object();
		frameDocument["tick"] = frame.tick;
		frameDocument["actions"] = std::move(actions);
		if (log.version >= 2)
		{
			frameDocument["input_disabled"] = frame.inputDisabled;
		}
		document["frames"].push_back(std::move(frameDocument));
	}
	error.clear();
	return true;
}

bool deserialize(const Json& document, Log& log, std::string& error)
{
	try
	{
	if (!document.is_object())
	{
		error = "replay document must be an object";
		return false;
	}
	if (document.value("format", std::string{})
		!= "barony-automatia-logical-replay")
	{
		error = "replay document format is not recognized";
		return false;
	}
	if (!document.contains("replay_version")
		|| !document["replay_version"].is_number_unsigned())
	{
		error = "replay_version is required";
		return false;
	}
	const std::uint64_t encodedVersion =
		document["replay_version"].get<std::uint64_t>();
	if (encodedVersion > CURRENT_VERSION)
	{
		error = "replay was created by a newer unsupported version";
		return false;
	}
	const std::uint32_t version = static_cast<std::uint32_t>(encodedVersion);
	if (version < MIN_SUPPORTED_VERSION)
	{
		error = "replay_version 0 is unsupported";
		return false;
	}
	if (!readUnsigned(document, "checkpoint_tick", log.checkpointTick, error)
		|| !readUnsigned(document, "failure_tick", log.failureTick, error))
	{
		return false;
	}
	if (log.failureTick < log.checkpointTick)
	{
		error = "replay failure tick precedes checkpoint tick";
		return false;
	}
	if (!document.contains("frames") || !document["frames"].is_array())
	{
		error = "replay frames array is required";
		return false;
	}
	if (document["frames"].size() > MAX_FRAMES_ON_DISK)
	{
		error = "replay contains too many frames";
		return false;
	}

	Log parsed;
	parsed.version = version;
	parsed.checkpointTick = log.checkpointTick;
	parsed.failureTick = log.failureTick;
	for (const Json& frameDocument : document["frames"])
	{
		if (!frameDocument.is_object())
		{
			error = "replay frame must be an object";
			return false;
		}
		Frame frame;
		if (!readUnsigned(frameDocument, "tick", frame.tick, error))
		{
			return false;
		}
		if (version >= 2)
		{
			if (!frameDocument.contains("input_disabled")
				|| !frameDocument["input_disabled"].is_boolean())
			{
				error = "replay v2 frame input_disabled is required and must be boolean";
				return false;
			}
			frame.inputDisabled = frameDocument["input_disabled"].get<bool>();
		}
		if (frame.tick < parsed.checkpointTick || frame.tick > parsed.failureTick)
		{
			error = "replay frame is outside the checkpoint/failure interval";
			return false;
		}
		if (!frameDocument.contains("actions")
			|| !frameDocument["actions"].is_array()
			|| frameDocument["actions"].size() > MAX_ACTIONS_PER_FRAME)
		{
			error = "replay frame actions are missing or too large";
			return false;
		}
		std::set<std::string> names;
		for (const Json& actionDocument : frameDocument["actions"])
		{
			if (!actionDocument.is_object()
				|| !actionDocument.contains("name")
				|| !actionDocument["name"].is_string()
				|| !actionDocument.contains("analog")
				|| !actionDocument["analog"].is_number()
				|| !actionDocument.contains("binary")
				|| !actionDocument["binary"].is_boolean())
			{
				error = "replay action is missing required fields";
				return false;
			}
			if (version >= 2
				&& (!actionDocument.contains("consumed")
					|| !actionDocument["consumed"].is_boolean()
					|| !actionDocument.contains("held_ticks")
					|| !actionDocument["held_ticks"].is_number_unsigned()
					|| actionDocument["held_ticks"].get<std::uint64_t>()
						> std::numeric_limits<std::uint32_t>::max()))
			{
				error = "replay v2 action consumption or held tick state is invalid";
				return false;
			}
			ActionState action;
			action.action = actionDocument["name"].get<std::string>();
			action.analog = actionDocument["analog"].get<float>();
			action.binary = actionDocument["binary"].get<bool>();
			if (version >= 2)
			{
				action.consumed = actionDocument["consumed"].get<bool>();
				action.heldTicks = actionDocument["held_ticks"].get<std::uint32_t>();
			}
			if (action.action.empty() || action.action.size() > MAX_ACTION_NAME
				|| !std::isfinite(action.analog)
				|| action.analog < -1.0f || action.analog > 1.0f
				|| !names.insert(action.action).second)
			{
				error = "replay action has invalid or duplicate data";
				return false;
			}
			frame.actions.push_back(std::move(action));
		}
		parsed.frames.push_back(std::move(frame));
	}
	std::sort(
		parsed.frames.begin(),
		parsed.frames.end(),
		[](const Frame& lhs, const Frame& rhs) { return lhs.tick < rhs.tick; });
	if (version >= 2)
	{
		for (std::size_t index = 1; index < parsed.frames.size(); ++index)
		{
			if (parsed.frames[index - 1].tick == parsed.frames[index].tick)
			{
				error = "replay v2 contains duplicate input snapshot ticks";
				return false;
			}
		}
	}
	log = std::move(parsed);
	error.clear();
	return true;
	}
	catch (const std::exception& exception)
	{
		error = "malformed replay data: " + std::string(exception.what());
		return false;
	}
}

bool serializeActionStream(const ActionStream& stream, Json& document,
	std::string& error)
{
	if (stream.version != CURRENT_ACTION_STREAM_VERSION)
	{
		error = "unsupported action-stream version for serialization";
		return false;
	}
	if (stream.failureTick < stream.checkpointTick)
	{
		error = "action-stream failure tick precedes checkpoint tick";
		return false;
	}
	if (stream.sessionId.empty() || stream.sessionId.size() > MAX_ACTION_SESSION_ID
		|| stream.buildIdentity.empty()
		|| stream.buildIdentity.size() > MAX_ACTION_BUILD_IDENTITY)
	{
		error = "action-stream session or build identity is invalid";
		return false;
	}
	if (stream.events.size() > MAX_ACTION_STREAM_EVENTS)
	{
		error = "action stream contains too many events";
		return false;
	}

	Json events = Json::array();
	std::uint64_t previousSequence = 0;
	std::uint64_t previousTick = stream.checkpointTick;
	std::uint64_t previousFrame = 0;
	bool firstEvent = true;
	for (const ActionEvent& event : stream.events)
	{
		if (!validateActionEvent(event, error)) return false;
		if (event.sequence == 0 || event.sequence <= previousSequence)
		{
			error = "action event sequence must be positive and strictly increasing";
			return false;
		}
		if (event.tick < stream.checkpointTick || event.tick > stream.failureTick
			|| event.tick < previousTick)
		{
			error = "action event tick is outside the ordered checkpoint/failure interval";
			return false;
		}
		if (!firstEvent && event.frame < previousFrame)
		{
			error = "action event frame must be nondecreasing";
			return false;
		}
		Json item = {
			{"sequence", event.sequence}, {"tick", event.tick},
			{"frame", event.frame}, {"type", event.type}, {"consumed", true}
		};
		if (event.type == "key_down" || event.type == "key_up")
		{
			item["key"] = event.key;
		}
		else
		{
			item["x"] = event.x;
			item["y"] = event.y;
			item["window_width"] = event.windowWidth;
			item["window_height"] = event.windowHeight;
			if (event.type != "mouse_move") item["button"] = event.button;
		}
		events.push_back(std::move(item));
		previousSequence = event.sequence;
		previousTick = event.tick;
		previousFrame = event.frame;
		firstEvent = false;
	}

	document = {
		{"format", "barony-automatia-mcp-action-stream"},
		{"action_stream_version", stream.version},
		{"source", "mcp"},
		{"checkpoint_tick", stream.checkpointTick},
		{"failure_tick", stream.failureTick},
		{"session_id", stream.sessionId},
		{"build_identity", stream.buildIdentity},
		{"events", std::move(events)}
	};
	error.clear();
	return true;
}

bool deserializeActionStream(const Json& document, ActionStream& stream,
	std::string& error)
{
	try
	{
		const std::vector<std::string> rootFields = {
			"format", "action_stream_version", "source", "checkpoint_tick",
			"failure_tick", "session_id", "build_identity", "events"
		};
		if (!actionEventDocumentHasExactFields(document, rootFields))
		{
			error = "action-stream document has missing or unknown fields";
			return false;
		}
		if (!document["format"].is_string()
			|| document["format"].get<std::string>()
				!= "barony-automatia-mcp-action-stream"
			|| !document["source"].is_string()
			|| document["source"].get<std::string>() != "mcp")
		{
			error = "action-stream format or source is not recognized";
			return false;
		}
		if (!document["action_stream_version"].is_number_unsigned())
		{
			error = "action_stream_version must be an unsigned integer";
			return false;
		}
		const std::uint64_t version =
			document["action_stream_version"].get<std::uint64_t>();
		if (version != CURRENT_ACTION_STREAM_VERSION)
		{
			error = version > CURRENT_ACTION_STREAM_VERSION
				? "action stream was created by a newer unsupported version"
				: "action_stream_version is unsupported";
			return false;
		}

		ActionStream parsed;
		parsed.version = static_cast<std::uint32_t>(version);
		if (!readUnsigned(document, "checkpoint_tick", parsed.checkpointTick, error)
			|| !readUnsigned(document, "failure_tick", parsed.failureTick, error))
		{
			return false;
		}
		if (parsed.failureTick < parsed.checkpointTick)
		{
			error = "action-stream failure tick precedes checkpoint tick";
			return false;
		}
		if (!document["session_id"].is_string()
			|| !document["build_identity"].is_string())
		{
			error = "action-stream session and build identity must be strings";
			return false;
		}
		parsed.sessionId = document["session_id"].get<std::string>();
		parsed.buildIdentity = document["build_identity"].get<std::string>();
		if (parsed.sessionId.empty() || parsed.sessionId.size() > MAX_ACTION_SESSION_ID
			|| parsed.buildIdentity.empty()
			|| parsed.buildIdentity.size() > MAX_ACTION_BUILD_IDENTITY)
		{
			error = "action-stream session or build identity is invalid";
			return false;
		}
		if (!document["events"].is_array()
			|| document["events"].size() > MAX_ACTION_STREAM_EVENTS)
		{
			error = "action-stream events are missing or too large";
			return false;
		}

		std::uint64_t previousSequence = 0;
		std::uint64_t previousTick = parsed.checkpointTick;
		std::uint64_t previousFrame = 0;
		bool firstEvent = true;
		for (const Json& item : document["events"])
		{
			if (!item.is_object() || !item.contains("type")
				|| !item["type"].is_string())
			{
				error = "action event type is missing or invalid";
				return false;
			}
			ActionEvent event;
			event.type = item["type"].get<std::string>();
			std::vector<std::string> fields = {
				"sequence", "tick", "frame", "type", "consumed"
			};
			if (event.type == "key_down" || event.type == "key_up")
			{
				fields.push_back("key");
			}
			else if (event.type == "mouse_move")
			{
				fields.insert(fields.end(), {"x", "y", "window_width", "window_height"});
			}
			else if (event.type == "mouse_button_down" || event.type == "mouse_button_up")
			{
				fields.insert(fields.end(), {"button", "x", "y", "window_width", "window_height"});
			}
			else
			{
				error = "action event type is not supported";
				return false;
			}
			if (!actionEventDocumentHasExactFields(item, fields)
				|| !item["consumed"].is_boolean()
				|| !item["consumed"].get<bool>())
			{
				error = "action event has missing, unknown, or unconsumed fields";
				return false;
			}
			if (!readUnsigned(item, "sequence", event.sequence, error)
				|| !readUnsigned(item, "tick", event.tick, error)
				|| !readUnsigned(item, "frame", event.frame, error))
			{
				return false;
			}
			if (event.type == "key_down" || event.type == "key_up")
			{
				if (!item["key"].is_string())
				{
					error = "keyboard action event key must be a string";
					return false;
				}
				event.key = item["key"].get<std::string>();
			}
			else
			{
				auto readCoordinate = [&](const char* name, int& value) -> bool
				{
					if (!item[name].is_number_integer()
						&& !item[name].is_number_unsigned()) return false;
					if (item[name].is_number_unsigned())
					{
						const std::uint64_t raw = item[name].get<std::uint64_t>();
						if (raw > static_cast<std::uint64_t>(
							MAX_ACTION_STREAM_WINDOW_DIMENSION)) return false;
						value = static_cast<int>(raw);
						return true;
					}
					const std::int64_t raw = item[name].get<std::int64_t>();
					if (raw < 0 || raw > MAX_ACTION_STREAM_WINDOW_DIMENSION) return false;
					value = static_cast<int>(raw);
					return true;
				};
				if (!readCoordinate("x", event.x) || !readCoordinate("y", event.y)
					|| !readCoordinate("window_width", event.windowWidth)
					|| !readCoordinate("window_height", event.windowHeight))
				{
					error = "mouse action event coordinates must be bounded integers";
					return false;
				}
				if (event.type != "mouse_move")
				{
					if (!item["button"].is_string())
					{
						error = "mouse button action must be a string";
						return false;
					}
					event.button = item["button"].get<std::string>();
				}
			}
			if (!validateActionEvent(event, error)) return false;
			if (event.sequence == 0 || event.sequence <= previousSequence)
			{
				error = "action event sequence must be positive and strictly increasing";
				return false;
			}
			if (event.tick < parsed.checkpointTick || event.tick > parsed.failureTick
				|| event.tick < previousTick)
			{
				error = "action event tick is outside the ordered checkpoint/failure interval";
				return false;
			}
			if (!firstEvent && event.frame < previousFrame)
			{
				error = "action event frame must be nondecreasing";
				return false;
			}
			parsed.events.push_back(std::move(event));
			previousSequence = parsed.events.back().sequence;
			previousTick = parsed.events.back().tick;
			previousFrame = parsed.events.back().frame;
			firstEvent = false;
		}
		stream = std::move(parsed);
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "malformed action-stream data: " + std::string(exception.what());
		return false;
	}
}

bool makeActionPlaybackDispatch(const ActionEvent& event,
	ActionPlaybackDispatch& dispatch, std::string& error)
{
	if (event.sequence == 0)
	{
		error = "playback dispatch event sequence must be positive";
		return false;
	}
	if (!validateActionEvent(event, error)) return false;
	ActionPlaybackDispatch planned;
	planned.sequence = event.sequence;
	planned.tick = event.tick;
	planned.frame = event.frame;
	planned.x = event.x;
	planned.y = event.y;
	planned.windowWidth = event.windowWidth;
	planned.windowHeight = event.windowHeight;
	if (event.type == "key_down" || event.type == "key_up")
	{
		planned.kind = ActionPlaybackDispatchKind::KEY;
		planned.key = event.key;
		planned.down = event.type == "key_down";
	}
	else if (event.type == "mouse_move")
	{
		planned.kind = ActionPlaybackDispatchKind::MOUSE_MOVE;
	}
	else
	{
		planned.kind = ActionPlaybackDispatchKind::MOUSE_BUTTON;
		planned.button = event.button;
		planned.down = event.type == "mouse_button_down";
	}
	dispatch = std::move(planned);
	error.clear();
	return true;
}

bool ActionStreamRecorder::begin(const std::string& sessionId,
	const std::string& buildIdentity, const std::uint64_t checkpointTick,
	std::string& error)
{
	stop();
	current.sessionId = sessionId;
	current.buildIdentity = buildIdentity;
	current.checkpointTick = checkpointTick;
	current.failureTick = checkpointTick;
	Json validation;
	if (!serializeActionStream(current, validation, error))
	{
		recorderFailed = true;
		return false;
	}
	recording = true;
	return true;
}

bool ActionStreamRecorder::record(ActionEvent event, std::string& error)
{
	if (!recording || recorderFailed)
	{
		error = "action-stream recorder is not active";
		return false;
	}
	if (current.events.size() >= MAX_ACTION_STREAM_EVENTS)
	{
		recording = false;
		recorderFailed = true;
		error = "action-stream recorder event limit reached";
		return false;
	}
	if (!validateActionEvent(event, error))
	{
		recording = false;
		recorderFailed = true;
		return false;
	}
	if (event.tick < current.checkpointTick
		|| (!current.events.empty()
			&& (event.tick < current.events.back().tick
				|| event.frame < current.events.back().frame)))
	{
		recording = false;
		recorderFailed = true;
		error = "action-stream recorder observed non-monotonic tick or frame";
		return false;
	}
	event.sequence = static_cast<std::uint64_t>(current.events.size()) + 1;
	current.events.push_back(std::move(event));
	error.clear();
	return true;
}

bool ActionStreamRecorder::snapshot(const std::uint64_t failureTick,
	ActionStream& stream, std::string& error) const
{
	if (recorderFailed)
	{
		error = "action-stream recording failed; refusing incomplete trace";
		return false;
	}
	if (!recording)
	{
		error = "action-stream recorder is not active";
		return false;
	}
	ActionStream result = current;
	result.failureTick = failureTick;
	Json validation;
	if (!serializeActionStream(result, validation, error)) return false;
	stream = std::move(result);
	error.clear();
	return true;
}

void ActionStreamRecorder::stop()
{
	current = ActionStream{};
	recording = false;
	recorderFailed = false;
}

bool ActionStreamPlayback::start(const ActionStream& input,
	const std::string& expectedBuildIdentity, const int windowWidth,
	const int windowHeight, std::string& error)
{
	cancel();
	if (expectedBuildIdentity.empty() || input.buildIdentity != expectedBuildIdentity)
	{
		error = "action-stream build identity is incompatible";
		return false;
	}
	if (windowWidth <= 0 || windowHeight <= 0
		|| windowWidth > MAX_ACTION_STREAM_WINDOW_DIMENSION
		|| windowHeight > MAX_ACTION_STREAM_WINDOW_DIMENSION)
	{
		error = "playback window geometry is invalid";
		return false;
	}
	Json validation;
	if (!serializeActionStream(input, validation, error)) return false;
	stream = input;
	nextIndex = 0;
	targetWidth = windowWidth;
	targetHeight = windowHeight;
	playbackActive = true;
	playbackCompletedNormally = false;
	error.clear();
	return true;
}

bool ActionStreamPlayback::next(const std::uint64_t currentTick,
	const bool focused, ActionEvent& event, bool& available, std::string& error)
{
	available = false;
	if (!playbackActive)
	{
		error = "action-stream playback is not active";
		return false;
	}
	if (!focused)
	{
		cancel();
		error = "action-stream playback cancelled because game focus was lost";
		return false;
	}
	if (nextIndex >= stream.events.size())
	{
		playbackActive = false;
		playbackCompletedNormally = true;
		error.clear();
		return true;
	}
	const ActionEvent& candidate = stream.events[nextIndex];
	// Event ticks are recorded in the checkpoint's simulation clock. Restore
	// restores that same clock, so the serialized event tick is the absolute due
	// tick. UI_READY/focus activation must not rebase the event to startup time.
	if (currentTick < candidate.tick)
	{
		error.clear();
		return true;
	}
	if (currentTick > candidate.tick)
	{
		cancel();
		error = "action-stream playback missed a scheduled simulation tick";
		return false;
	}
	if (candidate.type.rfind("mouse_", 0) == 0
		&& (candidate.windowWidth != targetWidth || candidate.windowHeight != targetHeight))
	{
		cancel();
		error = "action-stream playback window geometry is incompatible";
		return false;
	}
	event = candidate;
	++nextIndex;
	available = true;
	error.clear();
	return true;
}

void ActionStreamPlayback::cancel()
{
	stream = ActionStream{};
	nextIndex = 0;
	targetWidth = 0;
	targetHeight = 0;
	playbackActive = false;
	playbackCompletedNormally = false;
}

} // namespace AutomatiaReplay
