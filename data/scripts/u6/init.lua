local lua_file = nil

--load common functions
lua_file = nuvie_load("common/common.lua"); lua_file();


SFX_BLOCKED = 0
SFX_HIT = 1
SFX_FOUNTAIN = 2
SFX_DEATH = 3
SFX_RUBBER_DUCK = 4
SFX_BROKEN_GLASS = 5
SFX_BELL = 6
SFX_FIRE = 7
SFX_CLOCK = 8
SFX_PROTECTION_FIELD = 9
SFX_WATER_WHEEL = 10
SFX_MISSLE = 11
SFX_EXPLOSION = 12
SFX_ATTACK_SWING = 13
SFX_SUCCESS = 14
SFX_FAILURE = 15
SFX_CORPSER_DRAGGED_UNDER = 16
SFX_CORPSER_REGURGITATE = 17
SFX_CASTING_MAGIC_P1 = 18
SFX_CASTING_MAGIC_P1_2 = 19
SFX_CASTING_MAGIC_P1_3 = 20
SFX_CASTING_MAGIC_P1_4 = 21
SFX_CASTING_MAGIC_P1_5 = 22
SFX_CASTING_MAGIC_P1_6 = 23
SFX_CASTING_MAGIC_P1_7 = 24
SFX_CASTING_MAGIC_P1_8 = 25
SFX_CASTING_MAGIC_P2 = 26
SFX_CASTING_MAGIC_P2_2 = 27
SFX_CASTING_MAGIC_P2_3 = 28
SFX_CASTING_MAGIC_P2_4 = 29
SFX_CASTING_MAGIC_P2_5 = 30
SFX_CASTING_MAGIC_P2_6 = 31
SFX_CASTING_MAGIC_P2_7 = 32
SFX_CASTING_MAGIC_P2_8 = 33
SFX_AVATAR_DEATH = 34
SFX_KAL_LOR = 35
SFX_SLUG_DISSOLVE = 36
SFX_HAIL_STONE = 37

SFX_EARTH_QUAKE = 39
SFX_HAIL_HIT_ACTOR = 40

FADE_COLOR_RED = 12
FADE_COLOR_BLUE = 9

TIMER_LIGHT = 0
TIMER_INFRAVISION = 1
TIMER_STORM = 13
TIMER_TIME_STOP = 14
TIMER_ECLIPSE = 15

OBJLIST_OFFSET_VANISH_OBJ = 0x1c13
OBJLIST_OFFSET_MOONSTONES = 0x1c1b
OBJLIST_OFFSET_KEG_TIMER  = 0x1c4b

g_vanish_obj = {["obj_n"] = 0, ["frame_n"] = 0}

g_keg_timer = 0
g_keg_record = 0 -- [U6 orig] DS2CA6 / OBJLIST1C4D, numeric reservation, not a pointer.
g_keg_generation = nil
g_armageddon = false
g_avatar_died = false -- used so we don't keep casting once Avatar is dead
g_avatar_died_selected = false -- plan 109i-42 §221: the Avatar was the selected actor at his death
function is_avatar_dead()
	return g_avatar_died
end

--used with triple crossbow and magic wind spells.
g_projectile_offset_tbl = 
{
 {
  4,5,5,5,5,6,6,6,6,6,6,
  4,4,5,5,5,6,6,6,6,6,7,
  4,4,4,5,5,6,6,6,6,7,7,
  4,4,4,4,5,6,6,6,7,7,7,
  4,4,4,4,4,6,6,7,7,7,7,
  4,4,4,4,4,0,0,0,0,0,0,
  3,3,3,3,2,2,0,0,0,0,0,
  3,3,3,2,2,2,1,0,0,0,0,
  3,3,2,2,2,2,1,1,0,0,0,
  3,2,2,2,2,2,1,1,1,0,0,
  2,2,2,2,2,2,1,1,1,1,0
 },
 {
  2,2,2,2,2,2,3,3,3,3,4,
  1,2,2,2,2,2,3,3,3,4,4,
  1,1,2,2,2,2,3,3,4,4,4,
  1,1,1,2,2,2,3,4,4,4,4,
  1,1,1,1,2,2,4,4,4,4,4,
  0,0,0,0,0,0,4,4,4,4,4,
  0,0,0,0,0,6,6,5,5,5,5,
  0,0,0,0,7,6,6,6,5,5,5,
  0,0,0,7,7,6,6,6,6,5,5,
  0,0,7,7,7,6,6,6,6,6,5,
  0,7,7,7,7,6,6,6,6,6,6
 }
}

--moonstone data is loaded from objlist in load_game()
g_moonstone_loc_tbl =
{
 {x=0x3A7, y=0x106, z=0},
 {x=0x1F7, y=0x166, z=0},
 {x=0x9F,  y=0x3AE, z=0},
 {x=0x127, y=0x26,  z=0},
 {x=0x33F, y=0x0A6, z=0},
 {x=0x147, y=0x336, z=0},
 {x=0x17,  y=0x16,  z=1},
 {x=0x397, y=0x3A6, z=0}
} 

g_show_stealing = config_get_boolean_value("config/ultima6/show_stealing")

-- some common functions

function set_g_show_stealing(stealing)
	g_show_stealing = stealing
end

function dbg(msg_string)
	--io.stderr:write(msg_string)
end

function alignment_is_evil(align)
   if align == ALIGNMENT_EVIL or align == ALIGNMENT_CHAOTIC then return true end
   
   return false
end

function advance_game_time(nturns)
 if nturns == 0 then return end

 coroutine.yield("adv_game_time", nturns);
end

function get_obj_from_inventory(actor)
	local obj = coroutine.yield("inv_obj", actor)
	return obj
end

function get_obj()
	local obj = coroutine.yield("obj")
	return obj
end

function actor_talk(actor)
	coroutine.yield("talk", actor)
	return
end

function get_spell()
	local spell_num = coroutine.yield("spell")
	return spell_num
end

function obj_new(obj_n, frame_n, status, qty, quality, x, y, z)
  local obj = {}
  
  obj["obj_n"] = obj_n or 0
  obj["frame_n"] = frame_n or 0
  obj["status"] = status or 0
  obj["qty"] = qty or 0
  obj["quality"] = quality or 0

  obj["x"] = x or 0
  obj["y"] = y or 0
  obj["z"] = z or 0

  return obj
end

--FIXME need a better way of doing this. Remove need for deprecated setfenv() function.
function run_script(script)
  local t = {};
  setmetatable(t, {__index = _G});
  local body = nuvie_load(script);
  setfenv(body, t);
  return body();
end

function look_obj(obj)
   -- [U6 orig] plan 109i-39: 0x30527..0x3064B - the count / article and name (0x2FED1, its value picks It / They), the
   -- weight own + contents as a signed word shown when non-zero and below 255 (" %d.%d stones": quotient then
   -- remainder, truncated), the damage (". It" without the weight, "," before an armour value, else " and") and the
   -- armour (always " and can absorb"); every printed number sets ds:049D, whose '\\s' sections follow
   local text, n = u6_look_count(obj)
   print("Thou dost see " .. text);
   local weight = u6_look_weight(obj)
   local shown = weight ~= 0 and weight < 255
   if shown then
      if n == 1 then
         print(". It weighs");
      else
         print(". They weigh");
      end
      local q = weight >= 0 and math.floor(weight / 10) or -math.floor(-weight / 10)
      local r = weight - q * 10
      print(string.format(" %d.%d stones", q, r));
      u6_text_number(q) u6_text_number(r)
   end

   local dmg = weapon_dmg_tbl[obj.obj_n] or 0
   local ac = armour_tbl[obj.obj_n] or 0
   if dmg > 0 then
      if not shown then
         print(". It")
      elseif ac ~= 0 then
         print(",")
      else
         print(" and")
      end
      u6_text_number(dmg)
      print(" can do "..dmg.." point"..(dmg ~= 1 and "s" or "").." of damage")
   end
   if ac > 0 then
      u6_text_number(ac)
      print(" and can absorb "..ac.." point"..(ac ~= 1 and "s" or "").." of damage")
   end

   -- [U6 orig] plan 124: the texts, the clocks; 1: read, no search; 2: the line is ended, the search follows
   local rest = u6_look_rest(obj)
   if rest == 1 then
      print("\n")
      return false
   elseif rest == 3 then -- (plan 128: the original's window - the prompt brings its own line, after the turn)
      return false
   elseif rest == 2 then
      return true
   end

   print(".\n");
   local player_loc = player_get_location();
   if g_show_stealing == true and obj.getable == true and player_loc.z == 0 and obj.ok_to_take == false then
      if math.abs(player_loc.x - obj.x) > 1 or math.abs(player_loc.y - obj.y) > 1 then
        print("PRIVATE PROPERTY\n")
      else
        print("PRIVATE PROPERTY")
      end
   end
   
   return true
end

function player_subtract_karma(k)
	local karma = player_get_karma() - k
	if karma < 0 then karma = 0 end
	
	player_set_karma(karma)
end

function player_add_karma(k)
local karma = player_get_karma() + k
if karma >= 100 then karma = 99 end

player_set_karma(karma)
end

function party_heal()
	for actor in party_members() do
		actor.asleep = false
		actor.poisoned = false
		actor.paralyzed = false	
		actor_remove_charm(actor)
		actor.hp = actor.max_hp
	end
end

function explosion(tile_num, x, y, checked)
	local current
	if checked then current=u6_effects_call_guard();if not current() then return {},false end end
	play_sfx(SFX_EXPLOSION)
	if current and not current() then return {},false end
	return explosion_start(tile_num, x, y, checked)
end

function projectile(tile_num, start_x, start_y, end_x, end_y, speed, spin)

	if spin == nil then spin = 0 end
	
	local rotate_offset = 0
	local src_tile_y_offset = 0
	
	if tile_num == 547 then --spear
		rotate_offset = 45
	elseif tile_num == 566 then --bow
		rotate_offset = 90
		src_tile_y_offset = 4
	elseif tile_num == 567 then --crossbow
		rotate_offset = 90 
		src_tile_y_offset = 3
	end
	
	play_sfx(SFX_MISSLE)
	projectile_anim(tile_num, start_x, start_y, end_x, end_y, speed, false, rotate_offset, spin, src_tile_y_offset)
end

-- [U6 orig] 0x37940(1, the record) on the model (plan 109 §513 F-fade-b); nuvie's own fade only without it (or unlisted)
function fade_obj_blue(obj)
  if u6_fade(1, obj) ~= false then return end
  fade_obj(obj, FADE_COLOR_BLUE, 20)
end

-- [U6 orig] 0x37940(1, actor) on the model (plan 109 §513 F-fade-a); nuvie's own fade only without it
function fade_actor_blue(actor)
	if u6_fade(1, actor) ~= false then return end
	Actor.black_fade_effect(actor, FADE_COLOR_BLUE, 20)
end

function fade_obj_out(obj)
	obj.invisible = true
	fade_tile(obj.x, obj.y, obj.z, obj.tile_num)
	obj.invisible = false
end

function fade_obj_in(obj)
	obj.invisible = true
	fade_tile(obj.x, obj.y, obj.z, nil, obj.tile_num)
	obj.invisible = false
end

function fade_actor_in(actor)
	local new_tile_num = actor.tile_num
	actor.visible = false
	fade_tile(actor.x, actor.y, actor.z, nil, new_tile_num)
	actor.visible = true
end

--tile_num, readied location
local g_readiable_objs_tbl = {
[0x200] = 0, [0x201] = 0, [0x202] = 0, [0x203] = 0, [0x204] = 0, [0x205] = 0, [0x206] = 0, [0x207] = 0,

[0x219] = 1, [0x250] = 1, [0x251] = 1, [0x252] = 1, [0x217] = 1, [0x101] = 1,

[0x220] = 2, [0x221] = 2, [0x223] = 2, [0x224] = 2, [0x225] = 2, [0x226] = 2, [0x227] = 2, [0x22A] = 2,
[0x22F] = 2, [0x230] = 2, [0x238] = 2, [0x254] = 2, [0x256] = 2, [0x255] = 2, [0x259] = 2, [0x262] = 2,
[0x263] = 2, [0x264] = 2, [0x270] = 2, [0x271] = 2, [0x272] = 2, [0x273] = 2, [0x274] = 2, [0x275] = 2,
[0x279] = 2, [0x27D] = 2, [0x27E] = 2, [0x27F] = 2, [0x280] = 2, [0x281] = 2, [0x28C] = 2, [0x28E] = 2,
[0x29D] = 2, [0x2A2] = 2, [0x2A3] = 2, [0x2B9] = 2,

[0x210] = 4, [0x211] = 4, [0x212] = 4, [0x213] = 4, [0x214] = 4, [0x215] = 4, [0x216] = 4, [0x218] = 4,
[0x219] = 4, [0x28c] = 4, [0x28e] = 4, [0x29d] = 4, [0x257] = 4,
[0x208] = 5, [0x209] = 5, [0x20a] = 5, [0x20b] = 5, [0x20c] = 5, [0x20d] = 5, [0x20e] = 5, [0x20f] = 5,
[0x222] = 5,

[0x21a] = 7, [0x21b] = 7,

[0x228] = 8, [0x229] = 8, [0x231] = 8, [0x235] = 8, [0x22b] = 8, [0x22c] = 8, [0x22d] = 8, [0x22e] = 8,

[0x258] = 9, [0x37d] = 9, [0x37e] = 9, [0x37f] = 9
}

function actor_is_readiable_obj(actor)
	if g_readiable_objs_tbl[actor.tile_num] ~= nil then
		return true
	end
	
	return false
end

function obj_is_readiable(obj)
	if g_readiable_objs_tbl[obj.tile_num] ~= nil then
		return true
	end

	return false
end

function is_time_stopped()
	if timer_get(TIMER_TIME_STOP) ~= 0 then return true end
	
	return false
end

function load_game()
	objlist_seek(OBJLIST_OFFSET_VANISH_OBJ)
	local tmp_obj_dat = objlist_read2()

	-- [U6 orig] ds:2C6C (OBJLIST 0x1C13) is the whole object word: type | frame << 10 (plan 109i-42 §177)
	local obj_n = tmp_obj_dat % 1024
	local frame_n = math.floor(tmp_obj_dat / 1024)
	
	g_vanish_obj.obj_n = obj_n
	g_vanish_obj.frame_n = frame_n

	--Load moonstone locations.
	objlist_seek(OBJLIST_OFFSET_MOONSTONES)
	
	for i=1,8 do
	
		local x = objlist_read2()
		local y = objlist_read2()
		local z = objlist_read2()
		dbg("moonstone["..i.."] at ("..x..","..y..","..z..")\n")
		g_moonstone_loc_tbl[i] = {x=x, y=y, z=z}
	end

	objlist_seek(OBJLIST_OFFSET_KEG_TIMER)
	g_keg_timer = objlist_read2()
	g_keg_record = objlist_read2()
	local keg_generation, keg_active = u6_effects_call_state()
	g_keg_generation = keg_active and keg_generation or nil
	set_g_armageddon(false)
	g_avatar_died = false
	if Actor.get(1).alive == false then
		g_avatar_died = true -- [U6 orig] plan 103c: a dead Avatar (saved before his resurrection) is raised at the next check
		g_avatar_died_selected = false -- [U6 orig] plan 109i-42 §221: saved unselected (the turn loop's next 0x2A8DA)
	end
	if party_is_in_combat_mode() == false then
		-- [U6 orig] the start load (main 0x1190E) runs no 0x2B1AC: an original-image start load keeps the saved worktypes, targets and ds:2CC4
		if not u6_load_keeps_party() then
			party_mode_reset() -- [U6 orig] party-mode reset 0x2B1AC: combat off, worktypes, Shamino warning ds:17B6 re-armed (load 0x149D7:27, only when not in combat)
		end
	else
		party_u6_combat_entry() -- [U6 orig] combat entry 0x2B0B8 (start load 0x11F7C, restore 0x14A4F: in combat)
	end
end

function save_game()
	objlist_seek(OBJLIST_OFFSET_VANISH_OBJ)
	
	-- [U6 orig] the whole object word, as 0x225D6 stores it in ds:2C6C (plan 109i-42 §177)
	local tmp_obj_dat = g_vanish_obj.obj_n + g_vanish_obj.frame_n * 1024

	objlist_write2(tmp_obj_dat)
	
	--Save moonstone locations
	objlist_seek(OBJLIST_OFFSET_MOONSTONES)
	
	for i=1,8 do
		local loc = g_moonstone_loc_tbl[i]
		objlist_write2(loc.x)
		objlist_write2(loc.y)
		objlist_write2(loc.z)
	end
	
	objlist_seek(OBJLIST_OFFSET_KEG_TIMER)
	objlist_write2(g_keg_timer)
	objlist_write2(g_keg_record)
end

function moonstone_set_loc(phase, x, y, z)
	if phase < 1 or phase > 8 then return false end

	g_moonstone_loc_tbl[phase] = {x=x, y=y, z=z}
	return true
end

function moonstone_get_loc(phase)
	if phase < 1 or phase > 8 then return nil end
	
	return g_moonstone_loc_tbl[phase]
end

-- [U6 orig] 0x131CA, run by every cache refresh (0x18146, i.e. after each move/teleport/load) and on each new hour
-- [U6 orig] (0x13949): only the buried moonstones on the current level inside the 40x40 cache box
-- [U6 orig] ((x-16) & ~7 .. +39) are looked at; a missing gate (base type 0x55, any frame) is created as 0x455 with the
-- [U6 orig] temporary flag (0x1A867 adds 0x20), a visible one is deleted when no moon is up. No x ~= 0 test.
function update_moongates(show_moongates)
	local p = player_get_location()
	local ox = bit32.band(p.x - 16, 0x3F8)
	local oy = bit32.band(p.y - 16, 0x3F8)
	-- [U6 orig] 0x13212..0x1322E test the cache origin ds:BBC8/BBCA (and its level), which follows the centre - the
	-- telescope's view while it looks (plan 109i-32), not the player
	local cx, cy, cz = u6_cache_origin()
	if cx ~= nil then ox, oy, p = cx, cy, {z = cz} end
	for i,loc in ipairs(g_moonstone_loc_tbl) do
		if loc.z == p.z and loc.x >= ox and loc.x < ox + 0x28 and loc.y >= oy and loc.y < oy + 0x28 then
			local moongate = map_get_obj(loc.x, loc.y, loc.z, 0x55) --moongate
			if show_moongates == true then
				-- [U6 orig] plan 109i-40d2f: 0x1326C's result is not looked at - with the shadow list's pool empty no gate
				if moongate == nil and u6_obj_pool_free() ~= 0 then
					moongate = Obj.new(0x55, 1)
					moongate.temporary = true
					Obj.moveToMap(moongate, loc)
				end
			else --hide moongate
				if moongate ~= nil then
					map_remove_obj(moongate)
				end
			end
		end
	end
end

function use_keg(obj, magic)
	local current = u6_effects_call_guard()
	if not current() then return false end
	if g_keg_generation ~= nil and g_keg_timer ~= 0 and not u6_effects_call_current(g_keg_generation, true) then return false end
	local gen, active = u6_effects_call_state()
	if active then
		local good, record, held = u6_keg("record", gen, obj)
		if not good or not current() then return false end
		if obj.frame_n ~= 0 then
			print("\nNo effect\n")
		elseif not magic and g_keg_timer ~= 0 then -- 33200 tests any nonzero word.
			print("\nNot now\n")
		else
			obj.frame_n = 1
			g_keg_timer = 3
			g_keg_record = record
			g_keg_generation = gen
			if magic then return u6_keg("redraw", gen) and current() end -- 21F2D overwrites a pending reservation.
			print("\nPowder lit!\n")
			if held then u6_redraw_1df45() end -- [U6 orig] plan 109 §513 2b-3: 0x331E9 - a keg not on the map: 0x1DF45
			if not current() then return false end
			if not held and u6_explosion_finish(gen) == false then return false end
		end
		return current()
	end
	if obj.frame_n ~= 0 then
		print("\nNo effect\n")
		return
	end
	
	if g_keg_timer > 0 then
		print("\nNot now\n")
	else
		obj.frame_n = 1
		g_keg_generation = nil -- initially inactive compatibility reservation
		print("\nPowder lit!\n")
		if not obj.on_map then u6_redraw_1df45() end -- [U6 orig] plan 109 §513 2b-3: 0x331E9 (not on the map: 0x1DF45)
		g_keg_timer = 3
	end
end

-- Keep the initial operation snapshot across waits; never recapture a stopped call as compatibility.
function u6_effects_call_guard()
	local generation, active = u6_effects_call_state()
	return function() return u6_effects_call_current(generation, active) end
end

function explode_keg()
	local current = u6_effects_call_guard()
	if not current() then return false end
	if g_keg_generation ~= nil and not u6_effects_call_current(g_keg_generation, true) then return false end
	local gen, active = u6_effects_call_state()
	if active then
		-- [U6 orig] 13389: one numeric source; no map/party search and no prefetched Obj.
		local good, source = u6_keg("object", gen, g_keg_record)
		if not good or not current() then return false end
		local completed = explode_obj(source)
		return completed ~= false and current()
	end
	--try to find lit keg on the current game map.
	local loc = player_get_location()
	for obj in find_obj(loc.z, 223, 1) do --keg obj, frame_n = 1
		if obj ~= nil then
			if explode_obj(obj) == false then return false end
			if not current() then return false end
		end
	end
	
	--try to explode lit kegs in the party's inventory
	local party_actor
	for party_actor in party_members() do
		local obj = Actor.inv_get_obj_n(party_actor, 223, 1) --keg with frame_n = 1
		if obj ~= nil then
			if explode_obj(obj, party_actor) == false then return false end
			if not current() then return false end
		end
	end
end

function u6_advance_keg_timer(num_turns)
	local current = u6_effects_call_guard()
	if not current() then return false end
	if g_keg_generation ~= nil and g_keg_timer ~= 0 and not u6_effects_call_current(g_keg_generation, true) then return false end
	local _, active = u6_effects_call_state()
	if active then
		-- [U6 orig] 1336B: signed comparison BEFORE the nonzero test; word subtraction wraps.
		local timer, turns = g_keg_timer % 0x10000, num_turns % 0x10000
		local signed_timer = timer < 0x8000 and timer or timer - 0x10000
		local signed_turns = turns < 0x8000 and turns or turns - 0x10000
		if signed_timer > signed_turns then
			g_keg_timer = (timer - turns) % 0x10000
		elseif timer ~= 0 then
			g_keg_timer = 0
			if explode_keg() == false or not current() then return false end
		end
	elseif g_keg_timer > 0 then
		g_keg_timer = g_keg_timer - num_turns
		if g_keg_timer <= 0 then
			g_keg_timer = 0
			if explode_keg() == false or not current() then return false end
		end
	end
	return true
end

function explode_obj(obj, actor)
	local current = u6_effects_call_guard()
	if not current() then return false end
	local gen, active, failed = u6_effects_call_state()
	if failed then return false end
	if active then
		-- [U6 orig] 333BB: top-owner XY, delete, shared 38962 list; no early Avatar resurrection.
		local good, x, y, z = u6_explosion_source(gen, obj)
		if not good or not current() then return false end
		local targets, completed = explosion(0x189, x, y, true)
		if completed == false or not current() then return false end
		-- [U6 orig] plan 109i-42 §240: each hit is 0x2C2E5, whose 0x2A8DA (186) raises a selected Avatar inside it; the
		-- [U6 orig] loop goes on with the other targets
		g_take_hit_depth = g_take_hit_depth + 1
		local loop_ok, loop_r = pcall(function()
			for _, victim, numeric_word, damageable in pairs(targets) do
				if not current() then return false end
				-- 3345E..3346D passes current word & 3FF to 1B687 before damage RNG.
				if damageable then
					local _, hit_good = actor_hit(victim, math.random(1, 0x3c))
					if hit_good == false or not current() then return false end
				end
			end
			return true
		end)
		g_take_hit_depth = g_take_hit_depth - 1
		if not loop_ok then error(loop_r, 0) end
		if loop_r == false then return false end
		if not current() then return false end
		if explode_surrounding_objects(x, y, z) == false or not current() then return false end
		return u6_explosion_finish(gen)
	end
	dbg("Exploding "..obj.name.."\n")
	local x, y, z
	
	if actor ~= nil then
		x = actor.x
		y = actor.y
		z = actor.z
	else
		x = obj.x
		y = obj.y
		z = obj.z
	end
	
	Obj.removeFromEngine(obj)
	if not current() then return false end
	
	local hit_items = explosion(0x189, x, y)
	if not current() then return false end
	local random = math.random
	local k, v
	for k,v in pairs(hit_items) do
		if not current() then return false end
		if v.luatype == "actor" then
			local _, good = actor_hit(v, random(1, 0x3c))
			if good == false then return false end
			if not current() then return false end
		end
		if g_avatar_died == true then
			if explode_surrounding_objects(x, y, z) == false then return false end
			if actor_avatar_death(Actor.get(1)) == false then return false end
			return -- don't keep exploding once Avatar is dead
		end
	end
	
	return explode_surrounding_objects(x, y, z)
end

function explode_surrounding_objects(x, y, z)	
	local current = u6_effects_call_guard()
	if not current() then return false end
	local gen, active, failed = u6_effects_call_state()
	if failed then return false end
	if active then return u6_explosion_chain(gen, x, y, z) end
	-- [U6 orig] 33271: compatibility backend, same box/priority/frame test.
	local doors = {300,297,298,299}
	for sx = x - 2,x + 2 do
		for sy = y - 2,y + 1 do
			local keg = map_get_obj(sx, sy, z, 223, true)
			if keg ~= nil then
				keg.frame_n = 1
				if explode_obj(keg) == false then return false end
				if not current() then return false end
			end
			for _,kind in ipairs(doors) do
				local door = map_get_obj(sx, sy, z, kind, true)
				if door ~= nil and math.floor(door.frame_n / 4) % 4 ~= 3 then
					Obj.removeFromEngine(door)
					print("\nThe door is blown up!\n")
					break
				end
			end
		end
	end
	return true
end

function set_g_armageddon(val)
	g_armageddon = val
	set_armageddon(val)
end

function create_object_needs_quan(obj_n)
-- obj.stackable is already checked
	return false
end

--load actor functions
local actor_equip_load = nuvie_load("u6/actor_equip.lua"); actor_equip_load() -- [U6 orig] 0x3600E transcription
actor_load = nuvie_load("u6/actor.lua");
if type(actor_load) == "function" then
   actor_load()
else
   if type(actor_load) == "string" then
      io.stderr:write(actor_load);
   end
end

-- init magic
magic_init = nuvie_load("u6/magic.lua"); magic_init();

-- init usecode
usecode_init = nuvie_load("u6/usecode.lua"); usecode_init();

player_init = nuvie_load("u6/player.lua"); player_init();

