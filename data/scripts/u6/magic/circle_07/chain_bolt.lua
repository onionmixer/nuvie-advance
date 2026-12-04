local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x188, caster)

if actor == nil then return end

local random = math.random

-- [U6 orig] 0x220F8, the first target: HIT, "\n" (0x2211F), EXP, yell (0x2214F), wound (0x22155) (plan 109i-42 §160)
local exp, hit_ok = actor_hit(actor, random(1, 0x1e))
if hit_ok == false then return false end -- a refused hit / resurrection (plan 109i-42 §239)
print("\n")
local receiver = u6_spell_exp_actor(caster) -- plan 109 S15: 0x22126 / 0x2213D
if exp ~= 0 then
	receiver.exp = receiver.exp + exp
end
actor_yell_for_help(receiver, actor, 1)
actor_wound_msg(actor)

local i,j

-- [U6 orig] 0x220F8:21-35: at most six more targets (local_c < 6), no stop on the Avatar's death - a selected Avatar
-- [U6 orig] is raised inside his hit (0x2C2E5:186, plan 109i-42 §239), an unselected one waits for 0x2A8DA
for i=0,5 do
	local var_c = 32769
	local new_target = nil
	for j=1,0xff do
		local tmp_actor = Actor.get(j)

		if tmp_actor.obj_n ~= 0 and tmp_actor.alive == true and tmp_actor.actor_num ~= actor.actor_num and actor_ok_to_attack(actor, tmp_actor) == true then
			local target_x = tmp_actor.x
			local target_y = tmp_actor.y

			if tmp_actor.z == caster.z and target_x > caster.x - 5 and target_x < caster.x + 5 and target_y > caster.y - 5 and target_y < caster.y + 5 then

				local val = (target_x - actor.x) * (target_x - actor.x) + (target_y - actor.y) * (target_y - actor.y)
				dbg("and here val = "..val.."\n")
				if val > 0 then
					if val <= var_c then
						if val == var_c then
							if random(0, 1) == 0 then
								new_target = tmp_actor
							end
						else
							var_c = val
							new_target = tmp_actor
						end
					end
				end
			end
		end
	end
	
	if new_target == nil then
		break
	end
	
	-- [U6 orig] plan 109 §513 F13: 0x2215E 1D59F(0x188, 8, &y, &x, the current target) - the drawn hop path (dirty rect, the
	-- [U6 orig] flight effects, 0x12C6C); not reached -> the spell ends here, no hit (220F8 24-28); the visual to its stop
	local reached, hx, hy = map_los_range_check(actor.x, actor.y, new_target.x, new_target.y, caster.z, 8, 0x188)
	u6_flight_effects("chain bolt")
	projectile(0x188, actor.x, actor.y, hx, hy, 2, 0)
	if reached == false then return end
	
	actor = new_target
	
	-- [U6 orig] 0x221C3-0x221F4, a later target: HIT, EXP, "\n", wound; no yell (plan 109i-42 §160)
	local exp, hit_ok = actor_hit(actor, random(1, 0x1e))
	if hit_ok == false then return false end
	if exp ~= 0 then
		local receiver = u6_spell_exp_actor(caster) -- plan 109 S15: 0x221D1
		receiver.exp = receiver.exp + exp
	end

	print("\n")
	actor_wound_msg(actor)
end