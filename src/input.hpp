//! @file input.hpp

#pragma once

#include "main.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <vector>

class GameController;

//! The Input class provides a way to bind physical keys to abstract names like "Move Forward",
//! collect the input data from the physical devices, and provide it back to you for any purpose.
class Input {
public:
	Input() = default;
	Input(const Input&) = delete;
	Input(Input&&) = delete;
	~Input() = default;

	Input& operator=(const Input&) = delete;
	Input& operator=(Input&&) = delete;

	//! one input for each player
	static Input inputs[MAXPLAYERS];
	int player = 0;

	//! set default bindings for all players
	static void defaultBindings();

	//! input mapping
	struct binding_t {
		std::string input = "";
		float analog = 0.f; // input power [0.0 - 1.0]
		bool binary = false; // input is "active" (ie button is pressed or not)
		bool consumed = false; // input is "consumed" (ie it has been used for an action)
		Uint32 heldTicks = 0; // tick when the binding was first activated

		//! bind type
		enum bindtype_t {
			INVALID,
			KEYBOARD,
			CONTROLLER_AXIS,
			CONTROLLER_BUTTON,
			MOUSE_BUTTON,
			JOYSTICK_AXIS,
			JOYSTICK_BUTTON,
			JOYSTICK_HAT,
			//JOYSTICK_BALL,
			NUM
		};
		bindtype_t type = INVALID;

		//! keyboard binding info
		SDL_Keycode keycode = SDLK_UNKNOWN;

		//! gamepad binding info
		int padIndex = -1;
		SDL_GameController* pad = nullptr;
		SDL_GameControllerAxis padAxis = SDL_GameControllerAxis::SDL_CONTROLLER_AXIS_INVALID;
		SDL_GameControllerButton padButton = SDL_GameControllerButton::SDL_CONTROLLER_BUTTON_INVALID;
		bool padAxisNegative = false;

		//! joystick binding info
		SDL_Joystick* joystick = nullptr;
		int joystickAxis = 0;
		bool joystickAxisNegative = false;
		int joystickButton = 0;
		int joystickHat = 0;
		Uint8 joystickHatState = 0;

		//! mouse button info
		int mouseButton = 0;

		//! checks type is a gamepad-adjacent input (i.e not keyboard or mouse)
		bool isBindingUsingGamepad() const { return (type != KEYBOARD && type != MOUSE_BUTTON && type != INVALID); }
		bool isBindingUsingKeyboard() const { return (type == KEYBOARD || type == MOUSE_BUTTON); }
	};

	//! Pointer-free action state used by deterministic logical replay. Physical
	//! binding configuration remains local and is not changed by applying it.
	struct replay_action_state_t
	{
		std::string action;
		float analog = 0.f;
		bool binary = false;
		bool consumed = false;
		Uint32 heldTicks = 0;
	};

	//! A validated logical-action snapshot staged without changing the live Input.
	//! Prepare it before an irreversible world publication, then publish on the
	//! same Input instance while its configured action set remains unchanged.
	class PreparedReplaySnapshot
	{
	public:
		PreparedReplaySnapshot() = default;
		PreparedReplaySnapshot(const PreparedReplaySnapshot&) = delete;
		PreparedReplaySnapshot& operator=(const PreparedReplaySnapshot&) = delete;
		PreparedReplaySnapshot(PreparedReplaySnapshot&& other) noexcept;
		PreparedReplaySnapshot& operator=(PreparedReplaySnapshot&& other) noexcept;

		bool readyForPublication() const noexcept;
		bool publish() noexcept;

	private:
		friend class Input;
		struct staged_action_state_t
		{
			binding_t* binding = nullptr;
			float analog = 0.f;
			bool binary = false;
			bool consumed = false;
			Uint32 heldTicks = 0;
		};

		Input* owner_ = nullptr;
		std::uint64_t actionSetRevision_ = 0;
		bool disabled_ = false;
		bool prepared_ = false;
		std::vector<staged_action_state_t> actions_;
	};

	//! useful way to get direct access to bindings
	auto& getBindings() const { return bindings; }

	//! useful way to get direct access to more bindings
	auto& getKeyboardBindings() { return kb_bindings; }
	auto& getSystemKeyboardBindings() { return kb_system_bindings; }
	auto& getGamepadBindings() { return gamepad_bindings; }
	auto& getSystemGamepadBindings() { return gamepad_system_bindings; }
	auto& getJoystickBindings() { return joystick_bindings; }
	auto& getSystemJoystickBindings() { return joystick_system_bindings; }
	void setKeyboardBindings(std::unordered_map<std::string, std::string>& toSet) { kb_bindings = toSet; }
	void setGamepadBindings(std::unordered_map<std::string, std::string>& toSet) { gamepad_bindings = toSet; }
	void setJoystickBindings(std::unordered_map<std::string, std::string>& toSet) { joystick_bindings = toSet; }

	//! controller type
	enum playerControlType_t {
		PLAYER_CONTROLLED_BY_INVALID,
		PLAYER_CONTROLLED_BY_KEYBOARD,
		PLAYER_CONTROLLED_BY_CONTROLLER,
		PLAYER_CONTROLLED_BY_JOYSTICK,
		NUM
	};
	playerControlType_t getPlayerControlType();

	//! disable all bindings temporarily
	void setDisabled(bool _disabled) { disabled = _disabled; }

	//! get the status of disabled variable
	auto isDisabled() const { return disabled; }

	//! gets the analog value of a particular input binding
	//! @param binding the binding to query
	//! @return the analog value (range = -1.f : +1.f)
	float analog(const char* binding) const;
	template <std::size_t N>
	float analog(const char (&binding)[N]) const
	{
		return analogWithHash(binding, bindingLiteralHash(binding));
	}

	//! gets the binary value of a particular input binding
	//! @param binding the binding to query
	//! @return the bool value (false = not pressed, true = pressed)
	bool binary(const char* binding) const;
	template <std::size_t N>
	bool binary(const char (&binding)[N]) const
	{
		return binaryWithHash(binding, bindingLiteralHash(binding));
	}

	//! gets the binary value of a particular input binding, if it's not been consumed
	//! releasing the input and retriggering it "unconsumes"
	//! @param binding the binding to query
	//! @return the bool value (false = not pressed, true = pressed)
	bool binaryToggle(const char* binding) const;
	template <std::size_t N>
	bool binaryToggle(const char (&binding)[N]) const
	{
		return binaryToggleWithHash(binding, bindingLiteralHash(binding));
	}

	//! consume an input action no matter what
	//! @param binding the binding to be consumed
	//! @return true if the toggle was consumed (ie the button was pressed)
	bool consumeBinary(const char* binding);
	template <std::size_t N>
	bool consumeBinary(const char (&binding)[N])
	{
		return consumeBinaryWithHash(binding, bindingLiteralHash(binding));
	}

	//! consume an input action, if it is being pressed
	//! @param binding the binding to be consumed
	//! @return true if the toggle was consumed (ie the button was pressed)
	bool consumeBinaryToggle(const char* binding);
	template <std::size_t N>
	bool consumeBinaryToggle(const char (&binding)[N])
	{
		return consumeBinaryToggleWithHash(binding, bindingLiteralHash(binding));
	}

	//! gets the 'held' button value of a particular input binding, if it's not been consumed
	//! requires the button to be held for 'BUTTON_HELD_TICKS' to return true
	//! @param binding the binding to query
	//! @return the bool value (false = not pressed, true = pressed for greater than tick time)
	bool binaryHeldToggle(const char* binding) const;
	template <std::size_t N>
	bool binaryHeldToggle(const char (&binding)[N]) const
	{
		return binaryHeldToggleWithHash(binding, bindingLiteralHash(binding));
	}

	//! gets the input mapped to a particular input binding
	//! @param binding the binding to query
	//! @return the input mapped to the given binding
	const char* binding(const char* binding) const;
	template <std::size_t N>
	const char* binding(const char (&binding)[N]) const
	{
		return bindingWithHash(binding, bindingLiteralHash(binding));
	}

	//! bind the given action to the given input
	//! @param name the action to bind
	//! @param input the input to bind to the action
	void bind(const char* binding, const char* input);

	//! refresh bindings (eg after a new controller is detected)
	void refresh();

	//! updates the state of all current bindings from the physical devices
	void update();

	//! Supplies an action-level input source without pretending to be a
	//! keyboard, mouse, or SDL controller.  Presentation backends such as
	//! OpenXR use this to feed the same semantic actions consumed by desktop
	//! gameplay.  Values persist until changed or clearSemanticInputs() is
	//! called, and are merged with any real fallback device assigned to the
	//! same local player.
	void setSemanticInput(const char* action, float analog, bool binary);
	void setSemanticInput(const std::string& action, float analog, bool binary);
	void clearSemanticInput(const char* action);
	void clearSemanticInput(const std::string& action);
	void clearSemanticInputs();

	//! Atomically replace the callback-visible action state for an exact logical
	//! replay tick. The snapshot must contain each configured action exactly once.
	bool applyReplaySnapshot(
		const std::vector<replay_action_state_t>& snapshot,
		bool snapshotDisabled,
		std::string& error);

	//! Validate and allocate a logical snapshot token without changing this Input.
	//! The token is invalidated if the configured action set is structurally changed.
	bool prepareReplaySnapshot(
		const std::vector<replay_action_state_t>& snapshot,
		bool snapshotDisabled,
		PreparedReplaySnapshot& prepared,
		std::string& error);

	//! updates the state of release consumed variable on bindings (needs to happen exactly once per game tick)
	void updateReleaseConsumed();

	//! if true, Y axis for mouse/gamepads/joysticks is inverted
	bool inverted = false;

	//! return the binding_t struct for the input name
	binding_t input(const char* binding) const;
	template <std::size_t N>
	binding_t input(const char (&binding)[N]) const
	{
		return inputWithHash(binding, bindingLiteralHash(binding));
	}
    
    enum class ControllerType {
        PlayStation,
        NintendoSwitch,
        Xbox,
        SteamDeck,
    };
    
    static ControllerType getControllerType(int index);
    static const char* getKeyboardGlyph(int index);
    static const char* getControllerGlyph(int index);
    ControllerType getControllerType() const;
    const char* getKeyboardGlyph() const;
    const char* getControllerGlyph() const;
    
	static std::string getGlyphPathForInput(const char* input, bool pressed = false, ControllerType type = ControllerType::Xbox);
	static std::string getGlyphPathForBinding(const binding_t& binding, bool pressed = false);
	std::string getGlyphPathForBinding(const char* binding, bool pressed = false) const;

	static float getJoystickRebindingDeadzone() { return rebinding_deadzone; }
	static float getAnalogToggleThreshold() { return analogToggleThreshold; }

	//! list of connected input devices
	static std::string lastInputOfAnyKind;
	static int waitingToBindControllerForPlayer;
	static std::unordered_map<int, SDL_GameController*> gameControllers;
	static std::unordered_map<int, SDL_Joystick*> joysticks;
    static std::unordered_map<SDL_Keycode, bool> keys;
	static bool mouseButtons[18];
	static const int MOUSE_WHEEL_UP;
	static const int MOUSE_WHEEL_DOWN;

	//! consume inputs related to the players face-hotbar if it is open
	void consumeBindingsSharedWithFaceHotbar();

	//! consume bindings that all use the same input as given binding
	void consumeBindingsSharedWithBinding(const char* binding);

	//! return true if binding conflicts with system binding (i.e left/right click, scroll wheel)
	bool bindingIsSharedWithKeyboardSystemBinding(const char* binding);
 
    //! get list of bindings for given input
    std::vector<std::string> getBindingsForInput(const char* input) const;
    
private:
	static std::size_t bindingHash(const std::string_view value) noexcept
	{
		uint32_t hash = 2166136261u;
		for ( const char character : value )
		{
			hash ^= static_cast<unsigned char>(character);
			hash *= 16777619u;
		}
		return hash;
	}
	template <std::size_t N>
	static constexpr std::size_t bindingLiteralHash(const char (&value)[N]) noexcept
	{
		uint32_t hash = 2166136261u;
		for ( std::size_t index = 0; index + 1 < N && value[index] != '\0'; ++index )
		{
			hash ^= static_cast<unsigned char>(value[index]);
			hash *= 16777619u;
		}
		return hash;
	}
	struct BindingHash
	{
		std::size_t operator()(const std::string& value) const noexcept
		{
			return Input::bindingHash(value);
		}
		std::size_t operator()(const char* value) const noexcept
		{
			return Input::bindingHash(value ? std::string_view(value) : std::string_view{});
		}
	};
	struct KeycodeHash
	{
		std::size_t operator()(const std::string& value) const noexcept
		{
			return std::hash<std::string_view>{}(value);
		}
		std::size_t operator()(const char* value) const noexcept
		{
			return std::hash<std::string_view>{}(value ? std::string_view(value) : std::string_view{});
		}
	};
	std::unordered_map<std::string, binding_t, BindingHash> bindings;
	std::uint64_t actionSetRevision = 0;
	struct semantic_input_t
	{
		float analog = 0.f;
		bool binary = false;
	};
	std::unordered_map<std::string, semantic_input_t, BindingHash> semantic_inputs;
	const binding_t* findBindingWithHash(const char* binding, std::size_t hash) const;
	float analogWithHash(const char* binding, std::size_t hash) const;
	bool binaryWithHash(const char* binding, std::size_t hash) const;
	bool binaryToggleWithHash(const char* binding, std::size_t hash) const;
	bool consumeBinaryWithHash(const char* binding, std::size_t hash);
	bool consumeBinaryToggleWithHash(const char* binding, std::size_t hash);
	bool binaryHeldToggleWithHash(const char* binding, std::size_t hash) const;
	const char* bindingWithHash(const char* binding, std::size_t hash) const;
	binding_t inputWithHash(const char* binding, std::size_t hash) const;
	binding_t* findBinding(const char* binding);
	const binding_t* findBinding(const char* binding) const;
	template <std::size_t N>
	const binding_t* findBinding(const char (&binding)[N]) const
	{
		return findBindingWithHash(binding, bindingLiteralHash(binding));
	}
	template <std::size_t N>
	binding_t* findBinding(const char (&binding)[N])
	{
		return const_cast<binding_t*>(
			static_cast<const Input*>(this)->findBinding(binding));
	}

	//! bindings written by the config file
	std::unordered_map<std::string, std::string> kb_bindings;
	std::unordered_map<std::string, std::string> gamepad_bindings;
	std::unordered_map<std::string, std::string> joystick_bindings;

	//! default system bindings, likely not changeable
	std::unordered_map<std::string, std::string> kb_system_bindings;
	std::unordered_map<std::string, std::string> gamepad_system_bindings;
	std::unordered_map<std::string, std::string> joystick_system_bindings;

	bool disabled = false;

	//! converts the given input to a boolean value
	//! @return the converted value
	static bool binaryOf(binding_t& binding);

	//! converts the given input to a float value
	//! @return the converted value
	static float analogOf(binding_t& binding);

	//! mouse sensitivity
	static const float sensitivity;

	//! joystick deadzone
	static const float deadzone;

	//! joystick deadzone for rebinding
	static const float rebinding_deadzone;

	//! analog binding threshold
	static const float analogToggleThreshold;

	//! map of scancodes to input names
	static std::unordered_map<std::string, SDL_Keycode, KeycodeHash> keycodeNames;
	static SDL_Keycode getKeycodeFromName(const char* name);

	//! number of game ticks to consider a button 'held' for long-press actions
	static const Uint32 BUTTON_HELD_TICKS;

	//! number of game ticks to for analog button to repeatedly send
	static const Uint32 BUTTON_ANALOG_REPEAT_TICKS;
};
