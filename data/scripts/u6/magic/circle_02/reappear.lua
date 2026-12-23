local caster = magic_get_caster()

local loc = select_location_with_prompt("Location: ")

-- [U6 orig] 0x234B2 (plan 109i-42 §177): "\n" (ds:14A6) after the selection, then the fade
print("\n")

magic_casting_fade_effect(caster)

if loc == nil or g_vanish_obj.obj_n == 0 then magic_no_effect() return end

-- [U6 orig] 0x2BB2F(0x17F, range 8): a failed path is "\nBlocked\n" (ds:DE4) + sound 0xD
local reached, sx, sy = map_los_range_check(caster.x, caster.y, loc.x, loc.y, caster.z, 8, 0x17f) -- tile: the dirty rect (§513 E2c-b1)
u6_flight_effects("reappear") -- [U6 orig] the flight's own sounds / palette ticks / 0x12C6C (37CBD, plan 109 §513 F1)
projectile(0x17f, caster.x, caster.y, sx, sy, 2)

if not reached then
	if caster_is_player() then print("\nBlocked\n") play_sfx(SFX_FAILURE) end
	return
end

-- [U6 orig] 0x1A80C(1, the frame, the type) at the target, 0x2F82E (the take bit), 0x25D7F: true -> "\nSuccess\n" + 0xE
-- [U6 orig] and only then ds:2C6C = 0; false -> the record deleted, "\nNo effect\n" + 0xD, the word kept. -1: no active
-- [U6 orig] shadow (nuvie's path)
local made, obj = u6_spell_reappear(g_vanish_obj.obj_n, g_vanish_obj.frame_n, loc.x, loc.y, caster.z)
if made == 1 then
	-- [U6 orig] 0x235C7-0x235D2: ds:2A48 = 1, 0x18F86, 0x12C6C before "Success" (plan 109i-42 §179)
	if u6_spell_effects(2, "reappear") == false then return false end
	if obj ~= nil then fade_obj_in(obj) end -- (nil, plan 112q: the new thing is an actor's record, drawn already)
	magic_success()
	g_vanish_obj.obj_n = 0
	g_vanish_obj.frame_n = 0
	return
elseif made == 0 then
	magic_no_effect()
	return
end

obj = Obj.new(g_vanish_obj.obj_n, g_vanish_obj.frame_n)
obj.qty = 1
obj.status = 0x21 --OK, TEMP
if map_can_put_obj(loc) == false then
	magic_no_effect()
else
	Obj.moveToMap(obj, loc)
	fade_obj_in(obj)
	magic_success()
	g_vanish_obj.obj_n = 0
	g_vanish_obj.frame_n = 0
end
