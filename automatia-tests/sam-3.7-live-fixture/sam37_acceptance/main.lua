local pass, fail = 0, 0
-- on_tick runs only during unpaused gameplay. Start the short verification window
-- immediately so the fixture does not depend on an undocumented event payload field.
local ticksLeft = 20
local spellId = "automatia_acceptance:mystic_spark"

local function check(name, ok, detail)
  if ok then
    pass = pass + 1
  else
    fail = fail + 1
  end
  sam_log((ok and "PASS  " or "FAIL  ") .. name .. " (" .. tostring(detail) .. ")")
end

local function contains(values, expected)
  for _, value in ipairs(values or {}) do
    if value == expected then return true end
  end
  return false
end

function on_tick(event)
  if ticksLeft == nil then return end
  ticksLeft = ticksLeft - 1
  if ticksLeft > 0 then return end
  ticksLeft = nil

  local race = sam_get_race(0)
  check("3.7 race selected", race == "automatia_acceptance:ratcaller", race)

  local knownSpells = sam_get_spells(0) or {}
  check("3.7 innate custom spell learned", contains(knownSpells, spellId), table.concat(knownSpells, ","))

  local customSpellType = nil
  for _, entry in ipairs(sam_get_hotbar(0) or {}) do
    if entry.kind == "spell" and tonumber(entry.type) and entry.type >= 2000 then
      customSpellType = entry.type
      break
    end
  end
  check("3.6 custom race spell placed on hotbar", customSpellType ~= nil, customSpellType)

  local playerUid = sam_get_player_uid(0)
  check("player UID available", playerUid ~= nil, playerUid)
  local spawned = playerUid and sam_spawn_monsters(playerUid, "rat", 1) or 0
  check("acceptance rat spawned", spawned == 1, spawned)

  check("custom spellbook granted", sam_grant_item(0, "automatia_acceptance:mystic_book"), "mystic_book")
  check("3.7 on-hit weapon granted", sam_grant_item(0, "automatia_acceptance:rime_blade"), "rime_blade")

  local linkedSpellType = nil
  for _, item in ipairs(sam_get_inventory(0) or {}) do
    local tomeSpell = sam_get_tome_spell(item.uid)
    if tomeSpell ~= nil then
      linkedSpellType = tomeSpell
      break
    end
  end
  check("custom spellbook resolves its spell", linkedSpellType ~= nil and linkedSpellType == customSpellType,
    tostring(linkedSpellType) .. " / " .. tostring(customSpellType))

  local foundRat, friendlyRat = false, false
  for _, uid in ipairs(sam_get_nearby_entities(0, 8) or {}) do
    if sam_get_entity_type(uid) == "monster" and sam_get_monster_type(uid) == "rat" then
      foundRat = true
      friendlyRat = sam_is_friend(playerUid, uid) == true
      break
    end
  end
  check("3.7 recruits rat remains friendly", foundRat and friendlyRat, "found=" .. tostring(foundRat) .. ", friend=" .. tostring(friendlyRat))

  sam_log(string.format("SAM 3.7 LIVE FIXTURE: %d passed, %d failed", pass, fail))
  sam_test_done(pass, fail)
end
