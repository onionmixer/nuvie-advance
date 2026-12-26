local loc = player_get_location()
local caster = magic_get_caster()
local x = loc.x - 5
local y = loc.y - 5
local z = loc.z

magic_casting_fade_effect(caster)

for x = loc.x - 5,loc.x + 5 do
	for y = loc.y - 5,loc.y + 5 do
		-- [U6 orig] plan 109 §510: 233B4.c:16-17 - the square's first record (0x19C1A), an actor only when it is below 0x100
		-- [U6 orig] (an object first hides the actor); without the shadow list (or after a stop) nuvie's map_get_actor
		local actor = nil
		local ok, r = false, -1
		if u6_shadow_active() then ok, r = u6_slime_first(x, y, z, x == loc.x - 5 and y == loc.y - 5) end
		if ok then
			if r >= 0 and r < 0x100 then actor = Actor.get(r) end
		else
			actor = map_get_actor(x, y, z)
		end

		if actor ~= nil then
			local actor_type = actor_tbl[actor.obj_n]
			
			if actor.align == ALIGNMENT_EVIL and (actor_type == nil or actor_type[12] == 0) then
				if actor_int_check(actor, caster) == false then
					
					-- [U6 orig] Slime 0x233B4: every qualifying actor in the 11x11 box (EVIL alignment bits == 0x20,
					-- [U6 orig] resist roll 0x2AF72 failed, type not immune) is turned into a slime (0x177) in one pass
					-- [U6 orig] and the screen is redrawn once afterwards - there is no per-actor fade.
					-- [U6 orig] plan 109 §509: 233B4.c:22 writes the record's word 0x177 (frame 0) and nothing else - nuvie's
					-- [U6 orig] type change re-inits the actor (moves = DEX): the movement points are put back
					local mp = actor.mpts
					actor.base_obj_n = 0x177 --convert actor into slime
					actor.mpts = mp
					-- [U6 orig] plan 109 §509: 233B4.c:22 - a record above 0xDF loses every record under it (0x19D00 / 0x1AC65)
					-- (codex: without the shadow list nuvie's temp flag - saves of the old numbering keep temporary actors at 203..223;
					--  a stopped translation falls back to nuvie's removal)
					local stripped = false
					if u6_shadow_active() and actor.actor_num > 0xDF then stripped = u6_slime_strip(actor) >= 0 end
					if not stripped and not u6_shadow_active() and actor.temp == true then
						--remove inventory
						local obj
						for obj in actor_inventory(actor) do
							Actor.inv_remove_obj(actor, obj)
						end
					end
				end
			end
		end
	end
end
-- [U6 orig] plan 109 §509: no 0x1A081 after Slime - 0x233B4 and the spell routine's tail 0x259D6 (0x18F86, 0x12C6C) do not
-- [U6 orig] call it; the converted slimes keep frame 0 until a later 0x1A081. With the shadow list the model takes the new
-- [U6 orig] words (the bridge's payload sync, outside a vehicle sequence's update)
if u6_shadow_active() then u6_sync_words() end
-- [U6 orig] plan 125: 0x2349C..0x234A7 - ds:2A48 = 1, 0x18F86, 0x12C6C (the spell routine's tail 0x259D6 comes after)
if u6_spell_effects(2, "slime") == false then return false end
