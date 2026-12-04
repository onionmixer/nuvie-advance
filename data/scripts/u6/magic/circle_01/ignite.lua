local current = u6_effects_call_guard()
if not current() then return false end
local obj = select_obj_with_projectile(0x18d)
if not current() then return false end

if obj == nil then return end

-- [U6 orig] plan 109 §513 2b EBB2 E4a: 0x21E8F's refusals (0x21EB5-0x21F01) -> EBB2 2 (0x21F03): a type outside torch 0x5A /
-- [U6 orig] fireplace 0xA4 / candle 0x7A / campfire 0xFD / brazier 0xCE / candelabra 0x91 / powder keg 0xDF, a brazier past frame 1,
-- [U6 orig] Ignite on a lit object (frame bit 0 set). Each stores 2 and ends at "No effect" below
local u6_refused = obj ~= nil and (not (obj.obj_n == 0x5a or obj.obj_n == 0xa4 or obj.obj_n == 0x7a or obj.obj_n == 0xfd
	or obj.obj_n == 0xce or obj.obj_n == 0x91 or obj.obj_n == 0xdf) or (obj.obj_n == 0xce and obj.frame_n > 1)
	or obj.frame_n % 2 == 1)

if obj.obj_n == 122 or --candle
	obj.obj_n == 145 or --candelabra
	obj.obj_n == 164 or --fireplace
	obj.obj_n == 90 or --torch
	(obj.obj_n == 206 and obj.frame_n == 0) then --flaming brazier
		fade_obj_blue(obj)
end

if u6_refused then
	_G.g_u6_spell_result = 2 -- [U6 orig] 0x21F03
	return magic_no_effect()
end

if obj.obj_n == 90 then --torch (plan 109 §513 E4b-2: the original's general path, not ported yet)
	if obj.frame_n == 0 or obj.frame_n == 2 then
		Obj.use(obj) -- we want to use usecode to remove the torch
		return magic_success()
	end
	return magic_no_effect()
end

if obj.obj_n == 0xdf and obj.frame_n == 0 then --unlit keg (plan 109 §513 E4b-3: the original's 0x21F0B, not ported yet)
	if use_keg(obj, true) == false or not current() then return false end
	return magic_success()
end

-- [U6 orig] plan 109 §513 2b EBB2 E4b-1: 0x21F90 - every other accepted (unlit) object: frame | 1, A0AB |= 0x80; then Success
u6_obj_light(obj, obj.frame_n + 1, true)
return magic_success()
