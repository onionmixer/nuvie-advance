io.stderr:write("Magic init\n");
magic_syllable_tbl = {a = "An", b = "Bet", c = "Corp", d = "Des", e = "Ex", f = "Flam", g = "Grav", h = "Hur",
                      i = "In", j = "Jux", k = "Kal", l = "Lor", m = "Mani", n = "Nox", o = "Ort", p = "Por",
                      q = "Quas", r = "Rel", s = "Sanct", t = "Tym", u = "Uus", v = "Vas", w = "Wis", x = "Xen",
                      y = "Ylem", z = "Zu"}
magic = {}
magic_invocations = {}

function magic_print_invocation_string(spell_num)
	local i
	-- [U6 orig] 0x249D0 (plan 109 §513 PB-4b-5c-5d-3b): a number without a spell prints the words its byte reaches
	local odd = magic[spell_num+1] == nil and u6_odd_spell_words and u6_odd_spell_words(spell_num)
	if odd then print(odd) return end
	local invocation = magic_spell_invocation(spell_num)
	
	for i = 1,#invocation do
		if i ~= 1 then
			print(" ")
		end
		local l = string.sub(invocation, i, i)
		local word = magic_syllable_tbl[l]
		print(word ~= nil and u6_sched_live ~= nil and u6_sched_live("syllable", string.byte(l) - 97, word) or word) -- plan 113s S3c-6
	end
end

run_magic_script = function(invocation)
	local spell_num = magic_invocations[invocation]
    if spell_num == nil then
      io.stderr:write("No magic script found for invocation \"" .. invocation .. "\"\n");
      return
    end

--io.stderr:write("Running script \"" .. magic_invocations[invocation].script .."\"\n");
	
    --run_script(magic_invocations[invocation].script)
    return magic_cast_spell(spell_num, nil, nil)
end

g_magic_target = nil
g_magic_caster = nil
g_magic_spell_num = nil

-- [U6 orig] 0x23AD5 (plan 112a: Repel Undead 0x29, Reveal 0x47, Confuse 0x52, Fear 0x63): the fade, then x and y from the centre
-- [U6 orig] (ds:2C56 / 2C58) - 7 to + 7, x outside; each square's first record only (0x19C1A); then "Success" and its sound.
-- effect(actor, caster) gets the squares' actors; reveal: Reveal's work on the record is native. false: the call was refused
function u6_area_spell(effect, reveal)
	local current = u6_effects_call_guard()
	if not current() then return false end
	local caster = magic_get_caster()
	magic_casting_fade_effect(caster)
	if not current() then return false end
	local cx, cy, level = u6_view_centre()
	for x = cx - 7, cx + 7 do
		for y = cy - 7, cy + 7 do
			local rec, modelled = u6_area_first(x, y, reveal)
			if not current() then return false end
			if not modelled then -- nuvie's own lookup without the shadow list
				rec = map_get_actor(x, y, level)
				if reveal and rec ~= nil then rec.visible = true end
			end
			if effect ~= nil and rec ~= nil and rec.luatype == "actor" then effect(rec, caster) end
		end
	end
	-- [U6 orig] 0x23C35-0x23C4D: for every caster; an NPC's text is held back by ds:04A5 = 0 (0x2D501, print() here), the sound is not
	print("\nSuccess\n")
	play_sfx(SFX_SUCCESS)
end

-- [U6 orig] plan 112b: one draw of a square for the summoning spells: x, then y = the centre ds:2C56 / 2C58 + rand(0, 10) - 5
function u6_spell_square()
	local cx, cy, z = u6_view_centre()
	local wrap = (z == 0) and 1024 or 256
	local x = math.random(0, 10) + cx - 5
	local y = math.random(0, 10) + cy - 5
	return x % wrap, y % wrap, z
end

-- [U6 orig] plan 112b: 0x23D22-0x23E4E / 0x245C4-0x24676: 0x363E9 makes the creature on the centre square (its stats and things
-- [U6 orig] drawn first), up to 8 draws of a square tested by 0x25D7F with it as the mover; the first good one gets it (0x1B26F,
-- [U6 orig] the square's damage included), else 0x1AC65. Returns the actor, nil when every try was blocked, false after a stop
function u6_spell_summon(obj_n)
	local current = u6_effects_call_guard()
	local cx, cy, cz = u6_view_centre()
	local actor = Actor.new(obj_n, cx, cy, cz)
	if not current() then return false end
	local rec = u6_omon("last") -- plan 112r: made of an object record: { omon = record } stands for it
	if actor == nil and rec ~= nil then
		for i = 1, 8 do
			local x, y = u6_spell_square()
			local ok = u6_omon("can", rec, x, y)
			if not current() then return false end
			if ok then
				u6_omon("move", rec, x, y)
				if not current() then return false end
				return { omon = rec, int = u6_omon("int", rec) }
			end
		end
		u6_omon("unmake", rec)
		if not current() then return false end
		return nil
	end
	if actor == nil then
		-- [U6 orig] 0x363E9's -1 is not tested: 0x25D7F reads the mover's kind from objw[-1] = ds:3546, a far pointer's segment
		if u6_shadow_active() then u6_spell_stop("summoning spell: no free actor (record -1, ds:3546: not translated)") return false end
		return nil
	end
	for i = 1, 8 do
		local x, y = u6_spell_square()
		local ok = u6_spell_can_place(actor, x, y)
		if not current() then return false end
		if ok then
			u6_spell_move(actor, x, y)
			if not current() then return false end
			return actor
		end
	end
	u6_spell_unmake(actor)
	if not current() then return false end
	return nil
end

-- [U6 orig] plan 112b: status[r] & 0x9F | the alignment bits, worktype[r] (a creature its square's damage killed is gone in nuvie)
function u6_spell_own(actor, align, worktype)
	if type(actor) == "table" then u6_omon("own", actor.omon, align, worktype) return end -- plan 112r
	if actor.obj_n == 0 or actor.alive == false then return end
	actor.align = align
	u6_status_sync(actor)
	Actor.u6_set_worktype(actor, worktype)
end

-- [U6 orig] plan 112b: "\n%s\n" and the sound 0xE for every caster (an NPC's text is held back by print())
function u6_spell_success()
	print("\nSuccess\n")
	play_sfx(SFX_SUCCESS)
end

-- [U6 orig] ds:EBB2 (plan 109i-42 §165, §192): the 0x223BC spells (0x2251B) and the 0x22EB4 spells (0x23065) set it to 0
-- [U6 orig] once the target passed the common tests (a record, the path, the kind; 0x22EB4 the range too) - a missing /
-- [U6 orig] blocked / wrong-kind / out-of-range target keeps the old value. u6_ebb2_accept() at the selectors' accepting
-- [U6 orig] returns (and Disable's range test). Resurrect clears it only when it raises (0x22E60); the mass spells' 0x2362A
-- [U6 orig] reads the last value (0x23830).
local U6_EBB2_RESET = {}
for _,n in ipairs({0x03,0x04,0x05,0x06,0x08,0x11,0x12,0x14,0x19,0x20,0x21,0x22,0x28,0x30,0x34,0x43,0x44,0x45,0x50,0x51,0x58,0x60,0x65,
                   0x01,0x02,0x16,0x17,0x18,0x24,0x32}) do U6_EBB2_RESET[n] = true end

-- [U6 orig] 0x2251B / 0x23065 (plan 109i-42 §192): the accepted target's reset; returns its arguments
function u6_ebb2_accept(...)
	if select('#', ...) > 0 and (...) ~= nil and U6_EBB2_RESET[g_magic_spell_num] then
		g_u6_spell_result = 0
		-- [U6 orig] plan 109i-42 §247: the same branch (0x223BC:69-71 / 0x22EB4:58-59) first writes B6B3 = 0x2D04C(B6B3)
		u6_set_pick_rec((...), true)
	end
	return ...
end

-- [U6 orig] 0x2362A's end (0x23830-0x23840): "\nSuccess\n" when EBB2 is not FF, printed only (no sound)
function u6_mass_spell_success()
	if g_u6_spell_result ~= 0xff then print("\nSuccess\n") end
end

function magic_cast_spell(spell_num, caster, target)
	local generation, active = u6_effects_call_state()
	local old_caster, old_target, old_spell = g_magic_caster, g_magic_target, g_magic_spell_num
	g_magic_target = target
	g_magic_caster = caster
	g_magic_spell_num = spell_num
	-- [U6 orig] plan 109i-42 §239: every spell damage is 0x2C2E5, whose 0x2A8DA (186) raises a selected Avatar inside it
	g_take_hit_depth = g_take_hit_depth + 1
	local ok, result = pcall(function()
		if magic[spell_num+1] ~= nil then
			return run_script(magic[spell_num+1].script)
		end
	end)
	g_take_hit_depth = g_take_hit_depth - 1
	g_magic_caster, g_magic_target, g_magic_spell_num = old_caster, old_target, old_spell
	if not ok then error(result, 0) end
	local current_generation, current_active, refused = u6_effects_call_state()
	if refused or current_generation ~= generation or (active and not current_active) then return false end
	-- [U6 orig] the spell routine 0x25495 always ends at 0x259D6: 0x18F86, 0x12C6C - after every handler, whatever its
	-- [U6 orig] result (plan 109i-42 §179); its three callers (Cast 0x25CCA, the spellbook / charge attack 0x2D51D, the
	-- [U6 orig] staff 0x32C84) all come here
	if active and u6_spell_effects(1, "tail") == false then return false end
	-- [U6 orig] 0x259D6 raises nobody: an unselected dead Avatar waits for the next 0x2A8DA (plan 109i-42 §239; the
	-- [U6 orig] selected one rose inside the hit) - kept for a selected death outside an actor_hit
	if g_avatar_died == true and g_avatar_died_selected then
		if actor_avatar_death() == false then return false end
	end
	return result
end

function magic_spell_name(spell_num)
	-- [U6 orig] 0x232B1 (plan 109 §513 PB-4b-5c-5d-3b-2): Detect Magic's only use, a charge whose number names no spell
	local odd = u6_odd_spell_name and u6_odd_spell_name(spell_num)
	if odd then return odd end
	if magic[spell_num+1] ~= nil then
		local name = magic[spell_num+1].name
		return u6_sched_live ~= nil and u6_sched_live("spellname", spell_num, name) or name -- plan 113s S3c-6: ds:0C24's text as it is now
	end
	
	return "Unknown"
end

function magic_spell_invocation(spell_num)
	if magic[spell_num+1] ~= nil then
		return magic[spell_num+1].invocation
	end

	return ""
end

function magic_get_spell_list()
	local list = {}
	local insert = table.insert
	local k,v
	for k,v in pairs(magic) do
			insert(list, v)
	end
	
	return list
end

magic_init = function(name, invocation, reagents, circle, num, script)
	local spell_num = (circle-1) * 16 + (num-1); 
    local spell = {name=name,invocation=invocation,reagents=reagents,circle=circle,spell_num=spell_num,script=script}

    magic[spell_num+1] = spell
    magic_invocations[string.lower(invocation)] = spell_num

    io.stderr:write("Init Magic: " .. name .. " I: " .. invocation .. "\n")
end

function select_location_with_prompt(prompt)
if g_magic_target ~= nil then return g_magic_target end

print(prompt)
return get_target()
end

function select_location()
	return select_location_with_prompt("Location: ")
end

local function u6_record_name(rec)
	if rec == nil then return "nothing" end
	if rec.luatype == "actor" then return Actor.u6_name(rec) end -- [U6 orig] 0x1D15C of the raw record
	return u6_obj_name(rec) -- [U6 orig] plan 125: 0x1D15C's name, its plural part by ds:049D
end

select_actor = function()
	if g_magic_target ~= nil then return g_magic_target.u6_actor or map_get_actor(g_magic_target) end -- (u6_actor: plan 126 G14)
	
	print("On whom: ");

	local current = u6_effects_call_guard()
	local loc = get_target()
	-- [U6 orig] plan 109i-42 §185: Disable 0x22EB4(kind 1) - the Enter key's record (0x15747 -> 0x2B8E1, as §184), its raw name;
	-- [U6 orig] a record >= 0x100 -> "No effect" after the fade (the range test before it cannot fail for an Enter square: the
	-- [U6 orig] cursor stays within 5 of the centre)
	local rec, modelled = u6_spell_enter_record(loc, 1)
	if not current() then return end
	if modelled then
		print(u6_record_name(rec).."\n")
		if rec ~= nil and rec.luatype == "actor" then return rec end
		return nil
	end
	local actor
	
	if loc ~= nil then
		actor = map_get_actor(loc)
	end
	
	if actor == nil then
		print("nothing\n");
	else
		print(Actor.u6_name(actor).."\n"); -- [U6 orig] 0x22F62: 0x1D15C's name (plan 109i-42 §157)
		-- [U6 orig] 0x22EB4 tests the range after the fade (Disable's script, plan 109i-42 §169)
	end

	return actor
end

-- [U6 orig] plan 109i-42 §185: the record kinds of select_obj's handlers - 0x22EB4's object spells -1 (an actor -> "No effect",
-- [U6 orig] then 0x2D04C), Enchant 0x24810 and Resurrect 0x22D11 0 (the raw record, no 0x2D04C)
local U6_SELECT_OBJ_KIND = {[0x01]=-1,[0x02]=-1,[0x16]=-1,[0x17]=-1,[0x18]=-1,[0x24]=-1,[0x61]=0,[0x75]=0}

select_obj = function()
	-- [U6 orig] plan 109 §513 2b-4b: Enchant 0x24810 begins with 04C0 = 0x92 and 0x1E2B5(2C54) (0x24827-0x24833), with or
	-- [U6 orig] without a target, before its text
	if g_magic_spell_num == 0x61 then u6_draw_1e2b5() end
	if g_magic_target ~= nil then
		if g_magic_target.u6_actor ~= nil and (U6_SELECT_OBJ_KIND[g_magic_spell_num] or 0) < 0 then return nil end -- [U6 orig] 0x2303C: an actor record -> "No effect" (plan 126 G14)
		return u6_ebb2_accept(map_get_obj(g_magic_target))
	end

	-- [U6 orig] Resurrect 0x22D16: "On whom: " (ds:0DEE); the others "On what: " (ds:0DEC)
	print(g_magic_spell_num == 0x75 and "On whom: " or "On what: ");
	-- [U6 orig] plan 109 §513 2b-4b: Resurrect 0x22D2D-0x22D45 - after its text, with no target given: 0x1E2B5 (2C54)
	if g_magic_spell_num == 0x75 and not (u6_target_given and u6_target_given()) then u6_draw_1e2b5() end -- (0x22D27, PB-4b-5c-5c-2c)

	local current = u6_effects_call_guard()
	local obj = get_obj()
	local lx, ly, lz = u6_magic_select_loc()
	local kind = U6_SELECT_OBJ_KIND[g_magic_spell_num]
	-- [U6 orig] a map square pick: the record 0x15747 -> 0x2B8E1 gives (as §184); a panel pick keeps the picked object
	local rec, modelled = nil, false
	if lx ~= nil and kind ~= nil then rec, modelled = u6_spell_enter_record({x=lx, y=ly, z=lz}, kind) end
	if not current() then return end
	if modelled then
		print(u6_record_name(rec).."\n")
		if rec == nil then return nil end
		if rec.luatype == "actor" then
			if kind < 0 then return nil end -- 0x2303C: kind -1, a record < 0x100 -> "No effect"
			-- an actor of the staff's type 0x4E (an animated staff) would make Enchant count an actor's records - not
			-- supported: "No effect"
			if g_magic_spell_num == 0x61 and rec.obj_n == 0x4E then return nil end
			return rec
		end
		obj = rec
		local u6_no_range = {[0x01]=true,[0x02]=true,[0x16]=true,[0x17]=true,[0x18]=true,[0x24]=true,[0x61]=true,[0x75]=true}
		if obj.on_map and not u6_no_range[g_magic_spell_num] and out_of_spell_range(obj.x, obj.y) then return end
		return u6_ebb2_accept(obj)
	end
	
	if obj == nil then
		print("nothing\n");
	else
		print(obj.name .. "\n");
		-- [U6 orig] 0x22FF9-0x23015 (plan 109i-42 §169): the 0x22EB4 object spells (Detect Magic / Trap, Trap, Untrap, Lock,
		-- [U6 orig] Unlock Magic) have no range test; nor has Enchant's 0x24810 (plan 109i-42 §182) or Resurrect's 0x22D11 (112c)
		local u6_no_range = {[0x01]=true,[0x02]=true,[0x16]=true,[0x17]=true,[0x18]=true,[0x24]=true,[0x61]=true,[0x75]=true}
		if obj.on_map and not u6_no_range[g_magic_spell_num] and out_of_spell_range(obj.x, obj.y) then return end
	end

	return u6_ebb2_accept(obj)
end

function select_actor_or_obj()
	if g_magic_target ~= nil then return map_get_obj(g_magic_target) end

	local is_player = caster_is_player()

	local loc = select_location_with_prompt("On whom: ") -- [U6 orig] ds:DEE (plan 109i-42 §170)
	local actor = map_get_actor(loc)
	local obj
	if actor == nil then
		obj = map_get_obj(loc)
		actor = obj
		if is_player == true then
			if obj ~= nil then
				print(obj.name.."\n")
			else
				print("nothing\n")
			end
		end
	elseif is_player == true then
		print(Actor.u6_name(actor).."\n") -- [U6 orig] 0x24D89 (the original names only a corpse type there): 0x1D15C's name (plan 109i-42 §157)
	end

	magic_casting_fade_effect(caster)
	if loc == nil or actor == nil then magic_no_effect() return end
	if (obj == nil or obj.on_map) and out_of_spell_range(loc.x, loc.y) then return end

	return actor
end

-- [U6 orig] 0x2BB2F(tile, 8, &y, &x, caster) from 0x223BC / 0x24235 (plan 109i-42 §167): the original path rules (range
-- [U6 orig] table ds:196C <= 8, both axes < 8; Map::u6_los_range_check, plan 11) on the caster's level; the projectile
-- [U6 orig] flies to the stop square, which the original writes back into the target coordinates - so its later
-- [U6 orig] "|d| > 8 -> Out of range" test (0x22A82-0x22AC8) never holds and a failure is "Blocked!".
-- [U6 orig] plan 109 §513 F9: Pickpocket's return flight 0x24235 -> 0x1D59F(basetile[type] + frame, 8, &caster y, &caster x,
-- [U6 orig] the target) (24235.c 51-54, 90-95): the path from the target to the caster, drawn with the object's original tile
-- [U6 orig] (dirty rect, in-flight effects, 0x12C6C); its result is ignored - the take follows whatever it reached
function u6_pickpocket_flight(caster, actor, obj)
	local tile = obj.tile_num_original
	local reached, hit_x, hit_y = map_los_range_check(actor.x, actor.y, caster.x, caster.y, actor.z, 8, tile)
	u6_flight_effects("pickpocket") -- (a refusal is the model's named stop, as u6_spell_path)
	projectile(tile, actor.x, actor.y, hit_x, hit_y, 2)
	return reached, hit_x, hit_y
end

function u6_spell_path(projectile_tile, caster, loc)
	-- [U6 orig] the tile also gives 37CBD's dirty rect (plan 109 §513 E2c-b1); projectile() is that call's own flight
	local reached, hit_x, hit_y = map_los_range_check(caster.x, caster.y, loc.x, loc.y, caster.z, 8, projectile_tile)
	-- [U6 orig] the flight's own sounds / palette ticks and its 0x12C6C (37CBD 0x3833D / 0x3867B / 0x3882F, plan 109 §513 F1),
	-- [U6 orig] before the spell's own work; a refusal is a named stop of the shadow model (the magic guard ends the spell)
	u6_flight_effects("spell path")
	projectile(projectile_tile, caster.x, caster.y, hit_x, hit_y, 4)
	return reached, hit_x, hit_y
end

-- [U6 orig] plan 109i-42 §184: the record of a chosen square for the 0x223BC spells and Pickpocket - the Enter key's
-- [U6 orig] 0x15747: shown in the last view (E567 / D7F5), then 0x2B8E1(y, x, the controlled actor): an eligible living
-- [U6 orig] actor first, else the first eligible record, else the first record (an invisible non-party actor, an Ignore
-- [U6 orig] tile...). Only for an interactive choice: a supplied target (g_magic_target: the attack's spell 0x2D51D puts
-- [U6 orig] its own b6b3) keeps nuvie's lookup. Returns the record (Actor / Obj / nil) and true, or nil and false when
-- [U6 orig] the model does not answer (no shadow, outside the 11x11 cursor area): the caller's nuvie lookup.
function u6_spell_enter_record(loc, kind)
	if g_magic_target ~= nil or loc == nil then return nil, false end
	return u6_spell_target(loc.x, loc.y, loc.z, kind)
end

function select_actor_with_projectile(projectile_tile, caster)

	if caster == nil then caster = magic_get_caster() end

	local is_player = caster_is_player()
	local current = u6_effects_call_guard()
	
	local loc = select_location_with_prompt("On whom: ") -- [U6 orig] ds:DEE (0x223BC, plan 109i-42 §170)
	local rec, modelled = u6_spell_enter_record(loc, 1)
	if not current() then return end
	if modelled then
		-- [U6 orig] 0x2245E: the raw record's name; the fade; the path; no record -> "No effect"; a failed path -> Blocked;
		-- [U6 orig] the kind test on the raw record (0x224DF: >= 0x100, a body record too, -> "No effect"), then 0x2D04C
		-- [U6 orig] (an actor stays itself). Pickpocket 0x24235: the kind before the path's result, no 0x2D04C.
		if is_player == true then print(u6_record_name(rec).."\n") end
		magic_casting_fade_effect(caster)
		local reached = u6_spell_path(projectile_tile, caster, loc)
		local is_actor = rec ~= nil and rec.luatype == "actor"
		if g_magic_spell_num == 0x46 then
			if not is_actor then magic_no_effect() return end
			if not reached then
				print("\nBlocked\n") play_sfx(SFX_FAILURE)
				return
			end
			return rec
		end
		if rec == nil then magic_no_effect() return end
		if not reached then magic_blocked() return end
		if not is_actor then magic_no_effect() return end
		return u6_ebb2_accept(rec)
	end
	-- [U6 orig] plan 126 G14: an attack's spell takes the picked record (0x2D4D5), also with two on one square
	local actor = g_magic_target ~= nil and g_magic_target.u6_actor or map_get_actor(loc)
	if actor == nil then
		local obj = map_get_obj(loc)
		if is_player == true then
			if obj ~= nil then
				print(obj.name.."\n")
			else
				print("nothing\n")
			end
		end
	elseif is_player == true then
		print(Actor.u6_name(actor).."\n") -- [U6 orig] 0x2245E: 0x1D15C's name (plan 109i-42 §157)
	end
	
	magic_casting_fade_effect(caster)
	if loc == nil then magic_no_effect() return end
	local reached, hit_x, hit_y = u6_spell_path(projectile_tile, caster, loc)
	-- [U6 orig] Pickpocket 0x24235 tests the target kind first (line 49) and then prints "\nBlocked\n" (ds:14BA + ds:DE4)
	if g_magic_spell_num == 0x46 then
		if actor == nil then magic_no_effect() return end
		if not reached then
			print("\nBlocked\n") play_sfx(SFX_FAILURE)
			return
		end
		return actor
	end
	-- [U6 orig] 0x223BC: a square with no record -> "No effect" whatever the path; a failed path -> "\nBlocked!\n"; then the kind test
	if actor == nil and map_get_obj(loc) == nil then magic_no_effect() return end
	if not reached then magic_blocked() return end
	if actor == nil then magic_no_effect() return end

	return u6_ebb2_accept(actor)
end

function select_actor_or_obj_with_projectile(projectile_tile, caster)

	if caster == nil then caster = magic_get_caster() end

	local loc = select_location_with_prompt("On what: ")
	local item, reached
	-- [U6 orig] 0x23EB7-0x23F39: name B6B3, fly even to an empty square.
	if g_magic_spell_num == 0x15 and g_magic_target == nil and loc and loc.u6_tk_rec ~= nil then
		local current = u6_effects_call_guard()
		local rec = loc.u6_tk_rec
		local function path_state(...)
			if not current() then return end
			return loc.u6_tk_path(caster.actor_num, rec, loc.x, loc.y, loc.z, ...)
		end
		if not path_state() then return end
		if rec >= 0x100 then item = loc.u6_tk_obj
		elseif rec >= 0 then item = Actor.get(rec) end
		print(rec >= 0x100 and u6_obj_name(item) or u6_record_name(item))
		print("\n")
		if not path_state() then return end
		magic_casting_fade_effect(caster)
		local x, y = path_state()
		if not x then return end
		local source = caster
		if x ~= caster.x or y ~= caster.y or loc.z ~= caster.z then source = {x=x, y=y, z=loc.z} end
		local hx, hy
		reached, hx, hy = u6_spell_path(projectile_tile, source, loc)
		if reached then
			if not path_state() then return end
		elseif not path_state(hx, hy) then return end
	else
		item = map_get_actor(loc)
		if item == nil then item = map_get_obj(loc) end
		print(u6_record_name(item))
		print("\n")
		magic_casting_fade_effect(caster)
		if loc == nil then magic_no_effect() return end
		reached = u6_spell_path(projectile_tile, caster, loc)
	end

	-- [U6 orig] 0x23F43: no record or an actor before the blocked flight test.
	if item == nil or item.luatype == "actor" then magic_no_effect() return end
	if not reached then
		print("\nBlocked\n") play_sfx(SFX_FAILURE)
		return
	end

	return item
end

function select_obj_with_projectile(projectile_tile, caster)

	if caster == nil then caster = magic_get_caster() end

	local current = u6_effects_call_guard()
	local loc = select_location_with_prompt("On what: ") -- [U6 orig] ds:DEC (0x223BC, plan 109i-42 §170)
	local rec, modelled = u6_spell_enter_record(loc, -1)
	if not current() then return end
	if modelled then
		-- [U6 orig] plan 109i-42 §184: as select_actor_with_projectile; the kind test 0x224EA: an actor -> "No effect" except
		-- [U6 orig] Dispel Field 0x21 (it gets the actor and the square)
		print(u6_record_name(rec).."\n")
		magic_casting_fade_effect(caster)
		local reached = u6_spell_path(projectile_tile, caster, loc)
		if rec == nil then magic_no_effect() return end
		if not reached then magic_blocked() return end
		if rec.luatype == "actor" and g_magic_spell_num ~= 0x21 then magic_no_effect() return end
		return u6_ebb2_accept(rec), loc
	end
	local obj = map_get_obj(loc)
	-- [U6 orig] 0x224EA: an actor record -> "No effect" except Dispel Field 0x21 (plan 126 G14)
	if g_magic_target ~= nil and g_magic_target.u6_actor ~= nil then
		if g_magic_spell_num ~= 0x21 then obj = nil elseif u6_model_active() then obj = g_magic_target.u6_actor end -- (without the model: the thing on the square)
	end
	if obj == nil then
		print("nothing\n");
	else
		print(obj.name.."\n");
	end

	magic_casting_fade_effect(caster)
	if loc == nil then magic_no_effect() return end
	local reached = u6_spell_path(projectile_tile, caster, loc)
	-- [U6 orig] 0x223BC (as select_actor_with_projectile): no record -> "No effect"; a failed path -> "\nBlocked!\n"
	if obj == nil and map_get_actor(loc) == nil then magic_no_effect() return end
	if not reached then magic_blocked() return end
	if obj == nil then magic_no_effect() return end

	return u6_ebb2_accept(obj), loc -- the chosen square too: Dispel Field's 0x229AD walks it (plan 109i-42 §178)
end

function select_location_with_projectile(projectile_tile, caster)

if caster == nil then caster = magic_get_caster() end

local loc = select_location_with_prompt("Location: ")

-- [U6 orig] 0x2362A (mass) / 0x2386F (fields), plan 109i-42 §168: "\n" (0x2367D / 0x238BF), the fade, no coordinates ->
-- [U6 orig] "No effect"; the path 0x2BB2F(tile, 8) failing -> "\nBlocked\n" (ds:14BA + ds:DE4) and sound 0xD - no range message
print("\n")
magic_casting_fade_effect(caster)
if loc == nil then magic_no_effect() return end
if not u6_spell_path(projectile_tile, caster, loc) then
	print("\nBlocked\n") play_sfx(SFX_FAILURE)
	return
end

return loc
end

function select_spell()
	return get_spell()
end

function out_of_spell_range(target_x, target_y)
	if Actor.get_range(magic_get_caster(), target_x, target_y) > 7 then
		print("\nout of range\n")
		return true
	else
		return false
	end
end

function caster_get_location()	  
	 if g_magic_caster ~= nil then
	  	return {x = g_magic_caster.x, y = g_magic_caster.y, z = g_magic_caster.z}
	  end
	  
	  return player_get_location()
end

function magic_get_caster()
	if g_magic_caster ~= nil then return g_magic_caster end

	return Actor.get_player_actor()
end

function caster_is_player()
	if g_magic_caster == nil then return true end
	
	return false
end

function magic_casting_effect()
	local magic_level = math.floor(g_magic_spell_num / 0x10);

	play_sfx(SFX_CASTING_MAGIC_P1 + magic_level, true)
	play_sfx(SFX_CASTING_MAGIC_P2 + magic_level)
	-- [U6 orig] 0x21145 (plan 113g): the screen is xored while the two tones sound, circle * 4000 + 10000 units each
	xor_effect(math.floor(2 * ((magic_level + 1) * 4000 + 10000) * 259 / 3000)) -- (plan 126 3-A: a step is 129.5 cycles of the 3000 a ms)
end

function magic_casting_fade_effect(caster)
	if caster == nil then caster = magic_get_caster() end
	-- [U6 orig] 0x37940(0, caster) on the model (plan 109 §513 F-fade-a); nuvie's own fade only without it
	if u6_fade(0, caster) ~= false then return end
	Actor.black_fade_effect(caster, 12, 20) -- 12 = colour red. 20 = fade_speed
end

-- [U6 orig] 0x2227B (plan 109 §513 F6b; Dispel 0x2259A, Mass Dispel 0x2379A): the fade 0x37940(1, a), then status 4 (and
-- [U6 orig] objw[a] = ds:8C30[a]), 8, 2, charm (0x2B04E). true when anything was cleared (the original returns the
-- [U6 orig] opposite); nil when the effects call was refused during the fade
function magic_remove_actor_enchantments(actor)
	local current = u6_effects_call_guard()
	if not current() then return nil end
	local success = false
	fade_actor_blue(actor)
	if not current() then return nil end
	if actor.asleep == true then
		actor.asleep = false
		if u6_model_active() then Actor.u6_restore_word(actor) end
		success = true
	end
	if actor.poisoned == true then
		actor.poisoned = false
		success = true
	end
	if actor.paralyzed == true then -- was the nil field "paralysed": paralysis was never cleared
		actor.paralyzed = false
		success = true
	end

	if actor_remove_charm(actor) == true then
		success = true
	end

	return success
end


-- [U6 orig] plan 109 §513 F7: 0x38A7B's five squares - v = ds:19B1[(ty - cy + 5) * 11 + (tx - cx)] (the table here: [1] = its
-- [U6 orig] high nibbles h, [2] = its low nibbles l), [t, t + d[h], t + d[l], t + 2d[h], t + 2d[l]]. nuvie read the mirrored
-- [U6 orig] entry (caster - target) in the order [t, l, 2l, h, 2h]: 100 of the 120 offsets within 5 gave other squares.
-- Beyond the 11 x 11 table (the original reads further ds bytes; the model path handles |d| <= 8) only the target.
function magic_wind_targets(caster, target_x, target_y)
	local target_z = caster.z
	local dx, dy = target_x - caster.x, target_y - caster.y
	local targets = {{x=target_x, y=target_y, z=target_z}}
	if dx < -5 or dx > 5 or dy < -5 or dy > 5 then return targets end
	local index = ((dy + 5) * 11) + (dx + 5) + 1
	local h = g_projectile_offset_tbl[1][index] + 1
	local l = g_projectile_offset_tbl[2][index] + 1
	local hx, hy = movement_offset_x_tbl[h], movement_offset_y_tbl[h]
	local lx, ly = movement_offset_x_tbl[l], movement_offset_y_tbl[l]
	table.insert(targets, {x=target_x + hx, y=target_y + hy, z=target_z})
	table.insert(targets, {x=target_x + lx, y=target_y + ly, z=target_z})
	table.insert(targets, {x=target_x + hx + hx, y=target_y + hy + hy, z=target_z})
	table.insert(targets, {x=target_x + lx + lx, y=target_y + ly + ly, z=target_z})
	return targets
end

function magic_wind(tile_num, caster, target_x, target_y)
	return projectile_anim_multi(tile_num, caster.x, caster.y, magic_wind_targets(caster, target_x, target_y), 3, 1, 0)
end

function magic_wind_spell(spell_num, tile_num)
	local current = u6_effects_call_guard()
	if not current() then return false end

	local caster = magic_get_caster()
	local loc = select_location()
	if not current() then return false end

	print("\n")
	-- [U6 orig] plan 125: 0x24E78 - "\n", 0x37940(0, the caster), then the square: none (Esc) or the caster's own -> "No effect"
	magic_casting_fade_effect(caster)
	if not current() then return false end

	if loc == nil or (loc.x == caster.x and loc.y == caster.y) then return magic_no_effect() end

	-- (plan 128: with the model u6_flight_effects shows the flight)
	local hit_items = {}
	if not u6_flight_ready() then hit_items = magic_wind(tile_num, caster, loc.x, loc.y) end
	if not current() then return false end
	-- [U6 orig] plan 109 §513 F7: with the shadow model the joint 5-ray flight 0x38A7B itself (its steps, rect, EC1E / EBFE,
	-- [U6 orig] in-flight effects: 36E85(u, 0x10), palette ticks, no 0x12C6C) and its list: every entry < 0x100 by the
	-- [U6 orig] cs 0x3EC7 case (0x24F61..0x25021), no caster exclusion (the start square is never tested)
	local handled, list = u6_wind_flight(caster, loc.x, loc.y, tile_num)
	if handled == nil then return false end
	if handled then
		if u6_flight_effects("wind") == false then return false end
		hit_items = list
	end

	local k, v, numeric_word
	for k,v,numeric_word in pairs(hit_items) do
		if not current() then return false end
		if v.luatype == "actor" and (handled or v.actor_num ~= caster.actor_num) then
			if spell_num == 83 then --flame wind
				if spell_take_fire_dmg(caster, v, numeric_word) == false then return false end -- [U6 orig] 0x24F97 0x222F2(a)
				
			elseif spell_num == 87 then --poison wind
				if spell_poison_actor(caster, v, numeric_word) == false then return false end -- a refused 0x2C20F stops (plan 109i-42 §163)
				
			elseif spell_num == 98 then --energy wind
				local exp = actor_hit(v, math.random(1, 0x1e))
				local receiver = u6_spell_exp_actor(caster) -- plan 109 S15: 0x24FCB / 0x24FF0
				if exp ~= 0 then         
					receiver.exp = receiver.exp + exp
				end
						
				-- [U6 orig] 0x24FC4-0x25002 (energy wind): HIT, EXP, wound, yell, no newline (plan 109i-42 §160)
				actor_wound_msg(v)
				actor_yell_for_help(receiver, v, 1)
				
			elseif spell_num == 113 then --death wind
				if spell_kill_actor(caster, v, numeric_word) == false then return false end -- [U6 orig] 0x25009 0x21E06(a, u)
			end
			-- [U6 orig] plan 109i-42 §241: 0x24E78 goes on after the Avatar's death
		end
	end
end

-- [U6 orig] plan 127: the spells' result sounds 0xE / 0xD (0x22A7A .., 0x22AF5 ..) come for every caster; ds:04A5 = 0 (0x2D501, print()) holds back the text of an attack's spell only
function magic_success()
	print("\nSuccess\n")
	play_sfx(SFX_SUCCESS)
end

function magic_no_effect()
	print("\nNo effect\n")
	play_sfx(SFX_FAILURE)
end

function magic_blocked()
	print("\nBlocked!\n")
	play_sfx(SFX_FAILURE)
end

function magic_failed()
	print("\nFailed\n")
	play_sfx(SFX_FAILURE)
end

function magic_not_possible()
	print("\nNot possible\n")
	play_sfx(SFX_FAILURE)
end

do
local init
--name, cast directly keys, reagents, level, level index, spell file
--MANDRAKE_ROOT 0x01, NIGHTSHADE 0x02, BLACK_PEARL 0x04, BLOOD_MOSS 0x08, SPIDER_SILK 0x10, GARLIC 0x20, GINSENG 0x40, SULFUROUS_ASH 0x80
--add reagent numbers together for reagents argument
magic_init("Create Food", "imy", 0x61, 1, 1, "u6/magic/circle_01/create_food.lua");
magic_init("Detect Magic", "wo", 0x82, 1, 2, "u6/magic/circle_01/detect_magic.lua");
magic_init("Detect Trap", "wj", 0x82, 1, 3, "u6/magic/circle_01/detect_trap.lua");
magic_init("Dispel Magic", "ajo", 0x60, 1, 4, "u6/magic/circle_01/dispel_magic.lua");
magic_init("Douse", "af", 0x24, 1, 5, "u6/magic/circle_01/douse.lua");
magic_init("Harm", "am", 0x12, 1, 6, "u6/magic/circle_01/harm.lua");
magic_init("Heal", "im", 0x50, 1, 7, "u6/magic/circle_01/heal.lua");
magic_init("Help", "kl", 0x00, 1, 8, "u6/magic/circle_01/help.lua");
magic_init("Ignite", "if", 0x84, 1, 9, "u6/magic/circle_01/ignite.lua");
magic_init("Light", "il", 0x80, 1, 10, "u6/magic/circle_01/light.lua");

magic_init("Infravision", "ql", 0x82, 2, 1, "u6/magic/circle_02/infravision.lua");
magic_init("Magic Arrow", "oj", 0x84, 2, 2, "u6/magic/circle_02/magic_arrow.lua");
magic_init("Poison", "inp", 0x0e, 2, 3, "u6/magic/circle_02/poison.lua");
magic_init("Reappear", "iy", 0x1c, 2, 4, "u6/magic/circle_02/reappear.lua");
magic_init("Sleep", "iz", 0x16, 2, 5, "u6/magic/circle_02/sleep.lua");
magic_init("Telekinesis", "opy", 0x0d, 2, 6, "u6/magic/circle_02/telekinesis.lua");
magic_init("Trap", "ij", 0x12, 2, 7, "u6/magic/circle_02/trap.lua");
magic_init("Unlock Magic", "ep", 0x88, 2, 8, "u6/magic/circle_02/unlock_magic.lua");
magic_init("Untrap", "aj", 0x88, 2, 9, "u6/magic/circle_02/untrap.lua");
magic_init("Vanish", "ay", 0x2c, 2, 10, "u6/magic/circle_02/vanish.lua");

magic_init("Curse", "as", 0xa2, 3, 1, "u6/magic/circle_03/curse.lua");
magic_init("Dispel Field", "ag", 0x84, 3, 2, "u6/magic/circle_03/dispel_field.lua");
magic_init("Fireball", "pf", 0x84, 3, 3, "u6/magic/circle_03/fireball.lua");
magic_init("Great Light", "vl", 0x81, 3, 4, "u6/magic/circle_03/great_light.lua");
magic_init("Lock", "ap", 0xa8, 3, 5, "u6/magic/circle_03/magic_lock.lua");
magic_init("Mass Awaken", "avz", 0x60, 3, 6, "u6/magic/circle_03/mass_awaken.lua");
magic_init("Mass Sleep", "vz", 0x52, 3, 7, "u6/magic/circle_03/mass_sleep.lua");
magic_init("Peer", "vwy", 0x03, 3, 8, "u6/magic/circle_03/peer.lua");
magic_init("Protection", "is", 0xe0, 3, 9, "u6/magic/circle_03/protection.lua");
magic_init("Repel Undead", "axc", 0xa0, 3, 10, "u6/magic/circle_03/repel_undead.lua");

magic_init("Animate", "oy", 0x89, 4, 1, "u6/magic/circle_04/animate.lua");
magic_init("Conjure", "kx", 0x11, 4, 2, "u6/magic/circle_04/conjure.lua");
magic_init("Disable", "avm", 0x13, 4, 3, "u6/magic/circle_04/disable.lua");
magic_init("Fire Field", "ifg", 0x94, 4, 4, "u6/magic/circle_04/fire_field.lua");
magic_init("Great Heal", "vm", 0x51, 4, 5, "u6/magic/circle_04/great_heal.lua");
magic_init("Locate", "iw", 0x02, 4, 6, "u6/magic/circle_04/locate.lua");
magic_init("Mass Dispel", "vajo", 0x16, 4, 7, "u6/magic/circle_04/mass_dispel.lua"); -- [U6 orig] plan 125: ds:0D44's masks for these three
magic_init("Poison Field", "ing", 0x54, 4, 8, "u6/magic/circle_04/poison_field.lua");
magic_init("Sleep Field", "izg", 0x60, 4, 9, "u6/magic/circle_04/sleep_field.lua");
magic_init("Wind Change", "rh", 0x88, 4, 10, "u6/magic/circle_04/wind_change.lua");

magic_init("Energy Field", "isg", 0x15, 5, 1, "u6/magic/circle_05/energy_field.lua");
magic_init("Explosion", "vpf", 0x8d, 5, 2, "u6/magic/circle_05/explosion.lua");
magic_init("Insect Swarm", "kbx", 0x98, 5, 3, "u6/magic/circle_05/insect_swarm.lua");
magic_init("Invisibility", "sl", 0x0a, 5, 4, "u6/magic/circle_05/invisibility.lua");
magic_init("Lightning", "og", 0x85, 5, 5, "u6/magic/circle_05/lightning.lua");
magic_init("Paralyze", "axp", 0x96, 5, 6, "u6/magic/circle_05/paralyze.lua");
magic_init("Pickpocket", "py", 0x1a, 5, 7, "u6/magic/circle_05/pickpocket.lua");
magic_init("Reveal", "asl", 0x13, 5, 8, "u6/magic/circle_05/reveal.lua");
magic_init("Seance", "kmc", 0x9b, 5, 9, "u6/magic/circle_05/seance.lua");
magic_init("X-ray", "wy", 0x81, 5, 10, "u6/magic/circle_05/xray.lua");

magic_init("Charm", "axe", 0x16, 6, 1, "u6/magic/circle_06/charm.lua");
magic_init("Clone", "iqx", 0xdb, 6, 2, "u6/magic/circle_06/clone.lua");
magic_init("Confuse", "vq", 0x03, 6, 3, "u6/magic/circle_06/confuse.lua");
magic_init("Flame Wind", "fh", 0x89, 6, 4, "u6/magic/circle_06/flame_wind.lua");
magic_init("Hail Storm", "kdy", 0x0d, 6, 5, "u6/magic/circle_06/hail_storm.lua");
magic_init("Mass Protect", "vis", 0xe1, 6, 6, "u6/magic/circle_06/mass_protect.lua");
magic_init("Negate Magic", "ao", 0xa1, 6, 7, "u6/magic/circle_06/negate_magic.lua");
magic_init("Poison Wind", "nh", 0x8a, 6, 8, "u6/magic/circle_06/poison_wind.lua");
magic_init("Replicate", "iqy", 0xda, 6, 9, "u6/magic/circle_06/replicate.lua");
magic_init("Web", "idp", 0x10, 6, 10, "u6/magic/circle_06/web.lua");

magic_init("Chain Bolt", "vog", 0x8d, 7, 1, "u6/magic/circle_07/chain_bolt.lua");
magic_init("Enchant", "ioy", 0x91, 7, 2, "u6/magic/circle_07/enchant.lua");
magic_init("Energy Wind", "gh", 0x8b, 7, 3, "u6/magic/circle_07/energy_wind.lua");
magic_init("Fear", "qc", 0x23, 7, 4, "u6/magic/circle_07/fear.lua");
magic_init("Gate Travel", "vrp", 0x85, 7, 5, "u6/magic/circle_07/gate_travel.lua");
magic_init("Kill", "ic", 0x86, 7, 6, "u6/magic/circle_07/kill.lua");
magic_init("Mass Curse", "vas", 0xa3, 7, 7, "u6/magic/circle_07/mass_curse.lua");
magic_init("Mass Invis", "vsl", 0x0f, 7, 8, "u6/magic/circle_07/mass_invisibility.lua");
magic_init("Wing Strike", "kox", 0x99, 7, 9, "u6/magic/circle_07/wing_strike.lua");
magic_init("Wizard Eye", "pow", 0x9f, 7, 10, "u6/magic/circle_07/wizard_eye.lua");

magic_init("Armageddon", "vcbm", 0x00, 8, 1, "u6/magic/circle_08/armageddon.lua");
magic_init("Death Wind", "ch", 0x8b, 8, 2, "u6/magic/circle_08/death_wind.lua");
magic_init("Eclipse", "val", 0xab, 8, 3, "u6/magic/circle_08/eclipse.lua");
magic_init("Mass Charm", "vaxe", 0x17, 8, 4, "u6/magic/circle_08/mass_charm.lua");
magic_init("Mass Kill", "vc", 0x87, 8, 5, "u6/magic/circle_08/mass_kill.lua");
magic_init("Resurrect", "imc", 0xf9, 8, 6, "u6/magic/circle_08/resurrect.lua");
magic_init("Slime", "vrx", 0xb, 8, 7, "u6/magic/circle_08/slime.lua");
magic_init("Summon", "kxc", 0x39, 8, 8, "u6/magic/circle_08/summon.lua");
magic_init("Time Stop", "at", 0x29, 8, 9, "u6/magic/circle_08/time_stop.lua");
magic_init("Tremor", "vpy", 0x89, 8, 10, "u6/magic/circle_08/tremor.lua");

magic_init("Monster Invisible", "", 0x00, 8, 17, "u6/magic/circle_08/monster_invisible.lua");

end

magic_load = nil
