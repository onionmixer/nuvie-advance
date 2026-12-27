local caster = magic_get_caster()
if u6_read_keeps_focus then u6_read_keeps_focus() end -- [U6 orig] 0x24298
local actor = select_actor_with_projectile(0x18b, caster)

if actor == nil then return end

-- [U6 orig] plan 109 §513 R2b-2b3b-1e: 0x24235's 0x1E2B5 of the victim (E70D) comes before the text 0x1608 - in the latent state
-- it hangs at the victim's first glyph cell (r2b2/b26 K1)
if u6_latent_pickpocket then u6_latent_pickpocket(actor) end

print("Which object: ") -- [U6 orig] plan 109 §513 PB-4a: ds:1608 (a trailing space)

local obj = get_obj_from_inventory(actor)

-- [U6 orig] plan 109 §513 PB-4a: 24235.c 59-79 - after the read 0x17099: 0x8E and B6B3 != -1 -> the record's name (0x1D15C), else
-- [U6 orig] "nothing" (ds:14B6 "%s\n"); then B6B3 alone decides (-1 / an actor < 0x100 / flags & 0x18 == 0 -> "No effect"), the
-- [U6 orig] record committed whatever ended the read (ESC after the cursor's ESC steals the cell's record: the original's bug chain).
-- [U6 orig] Without the read's result (no binding, B6B3 not modelled) nuvie's object stands.
local named = false
if u6_pickpocket_read then
	local is_8e, rec, value, held = u6_pickpocket_read()
	if is_8e ~= nil then
		named = true
		if is_8e and rec ~= -1 and value ~= nil then
			if value.luatype == "actor" then print(Actor.u6_name(value).."\n")
			elseif u6_obj_name then print(u6_obj_name(value).."\n") else print(value.name.."\n") end
		else
			print("nothing\n")
		end
		if rec < 0x100 or held ~= true or value == nil then obj = nil else obj = value end
	end
end
if not named then
	if obj == nil then print("nothing\n") elseif u6_obj_name then print(u6_obj_name(obj).."\n") else print(obj.name.."\n") end
end

if obj ~= nil then

	-- [U6 orig] plan 109 §513 PB-2: 24235.c 81 0x1E8B6(victim, r) before the weight check - a readied amulet of submission refused, a
	-- readied lit torch burnt out; then nothing else of the spell runs (no text, karma or sound)
	if u6_pickpocket_guard and u6_pickpocket_guard(caster, actor, obj) ~= 0 then
		if u6_pickpocket_end then u6_pickpocket_end(0) end -- [U6 orig] PB-3: 0x24463 -> 0x2455E E70D / E70B = 0
		return
	end

	-- [U6 orig] plan 109 §513 C1a / C1b: 24235.c 84-86 - 0x1D998(the caster), then the caster's capacity with the object's
	-- own weight (nuvie tested the victim's Actor.can_carry_obj)
	local fits
	if u6_pickpocket_carry_ok then fits = u6_pickpocket_carry_ok(caster, obj) else fits = Actor.can_carry_obj(actor, obj) end
	if fits == false then
		print("\nCan't carry!\n") -- [U6 orig] PB-2: 0x1617 "\nCan't carry!\n"
		if u6_pickpocket_end then u6_pickpocket_end(1) end -- [U6 orig] PB-3: 0x2449C -> 0x2454D (the zero guard's end)
		return
	end

	if u6_pickpocket_flight then u6_pickpocket_flight(caster, actor, obj) -- [U6 orig] 0x244D1 0x1D59F (plan 109 §513 F9)
	else projectile(obj.tile_num, actor.x, actor.y, caster.x, caster.y, 2) end
	u6_pickpocket_take(caster, actor, obj) -- [U6 orig] 0x24509 / 0x2451C (plan 109i-42 §205)
	if u6_cache_count_actor then u6_cache_count_actor(caster) end -- [U6 orig] plan 109 §513 C1a: 24235.c 105 0x1E272(roster[2C54])
	if u6_cache_fill_actor then u6_cache_fill_actor(caster) end   -- (C2a: its slots)
	if u6_e70f_1e272 then u6_e70f_1e272() end -- (2b: its 0x1E27E and 0x1DF45's grid - the cells)
	player_subtract_karma(5)
	print("\nSuccess\n") -- [U6 orig] 0x24537-0x24568: the text alone, no 0x36E85 (plan 128)
	-- [U6 orig] plan 109 §513 PB-3: 0x2454D-0x24563 - 04B3 = 2C54, 07CE = 0, 033A++, then E70D / E70B = 0
	if u6_pickpocket_end then u6_pickpocket_end(1) end
else
	magic_no_effect()
	if u6_pickpocket_end then u6_pickpocket_end(0) end -- [U6 orig] PB-3: no record (0x24422 -> 0x2455E) E70D / E70B = 0
end
