local obj = select_obj()

magic_casting_fade_effect()

if obj == nil then magic_no_effect() return end
-- [U6 orig] 0x230C5-0x230E0: a chest goes through the chest routine and EBB2 FF (0x23140), whatever its frame (plan 109i-42 §165)
if obj.obj_n == 0x62 then _G.g_u6_spell_result = 0xff end

if obj.obj_n >= 297 and obj.obj_n <= 300 then
   -- [U6 orig] door lock routine 0x320D4 called with the magic_lock flag (spell dispatcher 0x22EB4 case 36,
   -- [U6 orig] args (0,1,0,door)): frames 0-3 (open) "Can't (Un)lock an opened door"; 4-7 (closed)
   -- [U6 orig] "magically locked!" + frame^8 (-> 12-15); 8-11 (key locked) "magically locked!" + frame^4
   -- [U6 orig] (-> 12-15); 12-15 (magically locked) "magically locked!" with no change. The spell result
   -- [U6 orig] stays 0, which prints the generic Success.
   if obj.frame_n <= 3 then
      print("\nCan't (Un)lock an opened door\n")
   elseif obj.frame_n <= 7 then
      obj.frame_n = obj.frame_n + 8
      print("\nmagically locked!\n")
   elseif obj.frame_n <= 11 then
      obj.frame_n = obj.frame_n + 4
      print("\nmagically locked!\n")
   else
      print("\nmagically locked!\n")
   end
   magic_success()
elseif obj.obj_n == 0x62 and (obj.frame_n == 1 or obj.frame_n == 2) then
	obj.frame_n = 3
	print("\nmagically locked!\n")
	if not obj.on_map then u6_redraw_1df45() end -- [U6 orig] plan 109 §513 2b-3: 0x3224C's tail (0x230DB)
elseif obj.obj_n == 0x62 then
	-- [U6 orig] 0x3224C(0, 1, 0, chest), frames 0 / 3: '\n' and "%s\n" "No effect" (0x323A1, ds:0DE0), no change; EBB2 FF makes
	-- [U6 orig] the 0x22EB4 tail silent - no failure sound (plan 109i-42 §166)
	print("\nNo effect\n")
	if not obj.on_map then u6_redraw_1df45() end -- [U6 orig] plan 109 §513 2b-3: 0x3224C's tail, the No effect too
else
  _G.g_u6_spell_result = 2 -- [U6 orig] plan 125: 0x230CA -> 0x23192
  magic_no_effect()
end

