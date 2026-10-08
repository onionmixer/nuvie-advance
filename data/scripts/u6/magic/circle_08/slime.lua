local loc = player_get_location()
local caster = magic_get_caster()
local x = loc.x - 5
local y = loc.y - 5
local z = loc.z

magic_casting_fade_effect(caster)

for x = loc.x - 5,loc.x + 5 do
	for y = loc.y - 5,loc.y + 5 do
		local actor = map_get_actor(x, y, z)

		if actor ~= nil then
			local actor_type = actor_tbl[actor.obj_n]
			
			if actor.align == ALIGNMENT_EVIL and (actor_type == nil or actor_type[12] == 0) then
				if actor_int_check(actor, caster) == false then
					
					-- [U6 orig] Slime 0x233B4: every qualifying actor in the 11x11 box (EVIL alignment bits == 0x20,
					-- [U6 orig] resist roll 0x2AF72 failed, type not immune) is turned into a slime (0x177) in one pass
					-- [U6 orig] and the screen is redrawn once afterwards - there is no per-actor fade.
					actor.base_obj_n = 0x177 --convert actor into slime
					if actor.temp == true then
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
slime_update_frames()
