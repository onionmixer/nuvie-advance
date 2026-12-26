local caster = magic_get_caster()
local obj = select_obj_with_projectile(0x17f, caster)
  
if obj == nil then return end

-- [U6 orig] 0x225D6: tileflag3 (ds:B3EF = tileflag + 0x1400) bit 8 of the object's tile; else EBB2 = 2 -> "\nNo effect\n"
if tile_get_flag(obj.tile_num, 3, 3) == true then
 	g_vanish_obj.obj_n = obj.obj_n
	g_vanish_obj.frame_n = obj.frame_n
  
	fade_obj_out(obj)
	-- [U6 orig] ds:2C6C = the word, then 0x1AC65: the contents are spilled onto the square (plan 109i-42 §177), through
	-- [U6 orig] the shadow model (map_remove_obj stopped it and lost the contents); -1: no active shadow (nuvie's path)
	if u6_spell_vanish(obj) == 1 then
		-- [U6 orig] 0x22623-0x2262E: ds:2A48 = 1, 0x18F86, 0x12C6C after 0x1AC65 (plan 109i-42 §179)
		if u6_spell_effects(2, "vanish") == false then return false end
	else
		map_remove_obj(obj)
	end
  
	magic_success()
else
	_G.g_u6_spell_result = 2 -- [U6 orig] plan 125: 0x2260A -> 0x22951
	magic_no_effect()
end
