local current = u6_effects_call_guard()
if not current() then return false end
magic_casting_fade_effect()
if not current() then return false end

local foes_present = false

-- [U6 orig] plan 125: 0x250F7-0x252ED on the model: the two things 0x19B made, 0x18F86 + 0x12C6C; ten squares on with the same after each, the
-- hit at the target's column; both deleted. nil: no model - nuvie's own flight
local function flight(actor)
	local x, y = actor.x, actor.y
	local over = u6_wing(0, x, y)
	if over == nil then return wing_strike_effect(actor) end
	local ok = over ~= false and u6_spell_effects(1, "wing") ~= false
	local step = 1
	while ok and step <= 10 do
		over = u6_wing(step, x)
		ok = over ~= false and u6_spell_effects(1, "wing") ~= false
		if ok and over == 1 then ok = u6_wing_strike_hit(actor) ~= false end
		step = step + 1
	end
	return u6_wing(11) ~= false and ok
end

local i
for i=1,0xff do
	local actor = Actor.get(i)

	if actor.obj_n ~= 0 and actor.alive == true and actor.visible == true and alignment_is_evil(actor.align) then

		local target_x = actor.x
		local target_y = actor.y
	
		-- [U6 orig] 0x250BF-0x250F4 (plan 112a): within 5 of the centre, 5 included; the level is not compared
		local cx, cy = u6_view_centre()
		if math.abs(target_x - cx) <= 5 and math.abs(target_y - cy) <= 5 then
			if flight(actor) == false then return false end
			foes_present = true
		end
		-- [U6 orig] plan 109i-42 §241: 0x2502C goes on after the Avatar's death
	end
end

if foes_present == false then
	print("\nNo foes.\n")
	play_sfx(SFX_FAILURE)
end

