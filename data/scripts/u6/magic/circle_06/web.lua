local caster = magic_get_caster()

local loc = select_location_with_prompt("Location: ")

print("\n")

magic_casting_fade_effect(caster)

if loc == nil then magic_no_effect() return end

local target_x = loc.x
local target_y = loc.y
local target_z = caster.z


local targets = {}
local i,j
for i=target_x-1,target_x+1 do
	for j = target_y-1,target_y+1 do
		table.insert(targets,{x=i,y=j,z=target_z})
	end
end

if not u6_flight_ready() then projectile_anim_multi(564, caster.x, caster.y, targets, 2, 0, 0) end --564 = web tile num; (plan 128: with the model u6_flight_effects shows the flight)

-- [U6 orig] 0x38BAE: 0x37CBD(0xC, the web tile, range 7) with the eight neighbours and the centre at once - false
-- [U6 orig] when any of the nine stops short. Each target's stop rule is 0x2BB2F's (flags 4 / 8 only change sound and
-- [U6 orig] drawing), and the lost step of the targets after a stopped one never changes a reached square (plan
-- [U6 orig] 109i-42 §176), so the nine checks together are the same test. A failure is "\nBlocked\n" + sound 0xD.
-- [U6 orig] plan 109 §513 F5: with the shadow model the joint 9-ray flight itself (its steps, rect, EC1E / EBFE and its
-- [U6 orig] in-flight effects: 36E85(u, 0x10), palette ticks, no 0x12C6C); the outcome equals the nine checks (§176)
local handled, reached = u6_web_flight(caster, target_x, target_y)
if handled == nil then return false end
if handled then
	if u6_flight_effects("web") == false then return false end
else
	reached = true
	for k,v in ipairs(targets) do
		if not map_los_range_check(caster.x, caster.y, v.x, v.y, target_z, 7) then reached = false end
	end
end

if not reached then
	print("\nBlocked\n") play_sfx(SFX_FAILURE)
	return
end

-- [U6 orig] 0x246AC: per square (x outer, y inner) a temporary web made at (0, 0), moved there when 0x25D7F allows it,
-- [U6 orig] else deleted - through the shadow model (Obj.moveToMap stopped it) - then "\nSuccess\n" + sound 0xE
local made = u6_spell_web(target_x, target_y, target_z)
if made == 1 then
	-- [U6 orig] 0x247C7: 0x18F86 after the nine squares, before "Success" (plan 109i-42 §179)
	if u6_spell_effects(0, "web") == false then return false end
else
	local k, v
	for k,v in ipairs(targets) do
		if map_can_put_obj(v) then
			local obj = Obj.new(0x35, 0) --web obj
			Obj.moveToMap(obj, v)
		end
	end
end

magic_success()
