local caster = magic_get_caster()
local obj = select_obj_with_projectile(0x17f, caster)

if obj == nil then return end

-- [U6 orig] 0x227F4 (plan 109i-42 §178): no tileflag3 bit 8 -> EBB2 1, "\nFailed\n" + 0xD (nuvie said "No effect"). Else
-- [U6 orig] at most 8 tries around the map centre ds:2C56 / 2C58 (not the caster): x = rand(0, 10) + cx - 5, then y the
-- [U6 orig] same; 0x1A80C(1, frame, type) at (x, y, ds:2C5A), 0x2F82E (take), 0x25D7F(y, x, it) - true -> Success, false
-- [U6 orig] -> 0x1AC65 and the next try; 8 refusals -> EBB2 1, "\nFailed\n". Through the shadow model (Obj.moveToMap
-- [U6 orig] stopped it; nuvie tested map_can_put_obj).
if tile_get_flag(obj.tile_num, 3, 3) == true then

	local random = math.random
	local cx, cy, level = u6_view_centre()
	local loc = {z = level}
	local i

	for i=1,8 do
		loc.x = cx + random(0, 10) - 5
		loc.y = cy + random(0, 10) - 5

		local made, replicated_obj = u6_spell_replicate(obj.obj_n, obj.frame_n, loc.x, loc.y, level)
		if made == 1 then
			-- [U6 orig] 0x228C9-0x228D4: ds:2A48 = 1, 0x18F86, 0x12C6C (plan 109i-42 §179)
			if u6_spell_effects(2, "replicate") == false then return false end
			if replicated_obj ~= nil then fade_obj_in(replicated_obj) end -- (nil, plan 112q: the new thing is an actor's record, drawn already)
			return magic_success()
		elseif made ~= 0 then
			-- no active shadow: nuvie's own placement from this try on
			if map_can_put_obj(loc) == true then
				local replicated_obj = Obj.new(obj.obj_n, obj.frame_n)
				replicated_obj.qty = 1
				replicated_obj.status = 0x21 --OK, TEMP
				Obj.moveToMap(replicated_obj, loc)
				fade_obj_in(replicated_obj)
				return magic_success()
			end
		end
	end

	_G.g_u6_spell_result = 1
	magic_failed()
else
	_G.g_u6_spell_result = 1
	magic_failed()
end
