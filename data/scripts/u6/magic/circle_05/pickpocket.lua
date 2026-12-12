local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x18b, caster)

if actor == nil then return end

-- [U6 orig] plan 109 §513 R2b-2b3b-1e: 0x24235's 0x1E2B5 of the victim (E70D) comes before the text 0x1608 - in the latent state
-- it hangs at the victim's first glyph cell (r2b2/b26 K1)
if u6_latent_pickpocket then u6_latent_pickpocket(actor) end

print("Which object:")

local obj = get_obj_from_inventory(actor)

if obj ~= nil then
	print(obj.name.."\n")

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
	magic_success()
	-- [U6 orig] plan 109 §513 PB-3: 0x2454D-0x24563 - 04B3 = 2C54, 07CE = 0, 033A++, then E70D / E70B = 0
	if u6_pickpocket_end then u6_pickpocket_end(1) end
else
	magic_no_effect()
	if u6_pickpocket_end then u6_pickpocket_end(0) end -- [U6 orig] PB-3: no record (0x24422 -> 0x2455E) E70D / E70B = 0
end
