local caster = magic_get_caster()

local x = caster.x
local y = caster.y
local z = caster.z
local loc_x = x
local loc_y = y

local current = u6_effects_call_guard()
magic_casting_fade_effect(caster)
if not current() then return false end

-- [U6 orig] plan 125: 0x24C0A 0x3914D(3, 0x14) - twenty shaken pictures (two draws, the sound 8's forty each), 0x12C6C; then the squares around the
-- centre ds:2C56 / 2C58, each one's first record 0x19C1A (a thing on top hides the actor). nil: no model
local shaken = u6_quake(3, 0x14)
if shaken == false then return false end
if shaken == nil then
	play_sfx(SFX_EARTH_QUAKE, false)
	quake_start(1,1024)
else
	x, y, z = u6_view_centre()
	loc_x, loc_y = x, y
end

local random = math.random

for x = x - 5,loc_x + 5 do
	for y = y - 5,loc_y + 5 do
		local actor = nil
		if shaken then
			local ok, r = u6_slime_first(x, y, z, x == loc_x - 5 and y == loc_y - 5)
			if not ok then return false end
			if r >= 0 and r < 0x100 then actor = Actor.get(r) end
		else
			actor = map_get_actor(x, y, z)
		end

		if actor ~= nil then
			if actor.align == ALIGNMENT_EVIL then
				local actor_base = actor_tbl[actor.obj_n]
				if actor_base == nil or actor_base[13] == 0 then -- 13 is immune to tremor
					local exp = actor_hit(actor, random(1, 0x1e))
					if exp ~= 0 then
						local receiver = u6_spell_exp_actor(caster) -- plan 109 S15: 0x24C92
						receiver.exp = receiver.exp + exp
					end
					print("\n") -- [U6 orig] 0x24BED: HIT, EXP, "\n" (0x24CAD), wound (0x24CB5) (plan 109i-42 §160)
					actor_wound_msg(actor)
					-- [U6 orig] plan 109i-42 §241: 0x24BED goes on after the Avatar's death
				end
			end
		end
	end
end

print("\nSuccess\n")

