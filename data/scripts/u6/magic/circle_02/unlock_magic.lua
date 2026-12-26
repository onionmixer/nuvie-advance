local obj = select_obj()

magic_casting_fade_effect()

if obj == nil then magic_no_effect() return end

-- [U6 orig] spell dispatcher 0x22EB4 case 23: doors with frame & 0xC == 0xC (12-15) -> door routine 0x320D4
-- [U6 orig] with the magic_unlock flag: "unlocked!" + frame^8 (-> 4-7); chests frame 3 -> 1; anything else
-- [U6 orig] result 2 (No effect). nuvie used frame >= 13 and so missed frame 12.
if obj.obj_n >= 297 and obj.obj_n <= 300 and obj.frame_n >= 12 then --magically locked door
	obj.frame_n = obj.frame_n - 8
	_G.g_u6_spell_result = 0xff -- [U6 orig] 0x23112 -> 0x23140 (plan 109i-42 §165)
	return print("\nunlocked!\n");
elseif obj.obj_n == 0x62 and obj.frame_n == 3 then --magically locked chest
	obj.frame_n = 1
	_G.g_u6_spell_result = 0xff -- [U6 orig] 0x2313B -> 0x23140 (plan 109i-42 §165)
	print("\nunlocked!\n")
	if not obj.on_map then u6_redraw_1df45() end -- [U6 orig] plan 109 §513 2b-3: 0x3224C's tail (0x2313B)
	return;
end

_G.g_u6_spell_result = 2 -- [U6 orig] plan 125: 0x23119 / 0x2312D -> 0x23192
magic_no_effect()
