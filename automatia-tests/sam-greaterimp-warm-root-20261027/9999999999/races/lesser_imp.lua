-- Built with the S.A.M block builder. Edit freely — this is just Lua.
-- This class has 3 abilities. They share one on_event (and/or one on_tick)
-- because a script may only define each handler once.

function on_event(event)
  if event.name == "player.on_floor_change" then
    -- Fires when a player descends to a new floor.
    -- NOTE: good place to reset per-floor sam_save_data state
    local player = event.player
    if sam_get_race(player) == "greater_imp:lesser_imp" then
      sam_apply_effect(player, "LEVITATING", 10000000)
    end
  elseif event.name == "player.on_hit" then
    -- Fires when a player's melee weapon hits an entity.
    -- NOTE: melee only; lethal is 0/1
    local player = event.player
    if sam_get_race(player) == "greater_imp:lesser_imp" and sam_get_equipped_item_id(player, "WEAPON") == nil then
      sam_set_stat(player, "MP", sam_get_stat(player, "MP") + math.floor(sam_get_stat(player, "MAXMP") * 5 / 100))
    end
  elseif event.name == "game.on_game_start" then
    -- Fires when a new game begins.
    local player = event.player
    if sam_get_race(player) == "greater_imp:lesser_imp" then
      sam_grant_spell(player, "SPELL_LIGHTNING")
      sam_grant_spell(player, "SPELL_AMPLIFY_MAGIC")
    end
  end
end
