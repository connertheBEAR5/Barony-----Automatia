local passed, failed = 0, 0
local phase = 0
local phaseTicks = 0
local startX, startY
local playerUid

local function check(label, ok, details)
  if ok then passed = passed + 1 else failed = failed + 1 end
  sam_log((ok and "PASS  " or "FAIL  ") .. "3.8 input: " .. label .. " (" .. tostring(details) .. ")")
end

local function near(a, b, epsilon)
  return type(a) == "number" and math.abs(a - b) <= epsilon
end

function on_tick(event)
  phaseTicks = phaseTicks + 1
  if phase == 0 then
    playerUid = sam_get_player_uid(0)
    local x, y = sam_get_position_precise(playerUid)
    startX, startY = x, y
    check("player position available", playerUid ~= nil and x ~= nil and y ~= nil,
      tostring(playerUid) .. ":" .. tostring(x) .. "," .. tostring(y))

    local facingSet = sam_set_facing(0, math.pi / 2)
    local yaw = sam_get_facing(0)
    check("set facing updates player yaw", facingSet and near(yaw, math.pi / 2, 0.02), yaw)

    local held = sam_hold_input(0, "Move Forward", 1.0)
    check("hold input accepted", held == true, held)
    phase = 1
    phaseTicks = 0
    return
  end

  if phase == 1 and phaseTicks == 2 then
    check("held action reaches bound-action query", sam_is_action_held(0, "Move Forward") == true,
      sam_is_action_held(0, "Move Forward"))
  elseif phase == 1 and phaseTicks == 42 then
    local x, y = sam_get_position_precise(playerUid)
    check("held input moves player through game controls",
      x ~= nil and y ~= nil and (math.abs(x - startX) > 1 or math.abs(y - startY) > 1),
      tostring(startX) .. "," .. tostring(startY) .. " -> " .. tostring(x) .. "," .. tostring(y))
    local released = sam_release_input(0, "Move Forward")
    check("release input accepted", released == true, released)
    phase = 2
    phaseTicks = 0
    return
  end

  if phase == 2 and phaseTicks == 2 then
    check("released action is no longer held", sam_is_action_held(0, "Move Forward") == false,
      sam_is_action_held(0, "Move Forward"))
    local pressed = sam_press_input(0, "Turn Left", 8)
    check("timed press accepted", pressed == true, pressed)
    phase = 3
    phaseTicks = 0
    return
  end

  if phase == 3 and phaseTicks == 2 then
    check("timed press reaches bound-action query", sam_is_action_held(0, "Turn Left") == true,
      sam_is_action_held(0, "Turn Left"))
  elseif phase == 3 and phaseTicks == 12 then
    check("timed press expires", sam_is_action_held(0, "Turn Left") == false,
      sam_is_action_held(0, "Turn Left"))
    sam_log(string.format("SAM 3.8 INPUT FIXTURE: %d passed, %d failed", passed, failed))
    sam_test_done(passed, failed)
    phase = 4
  end
end
