local caster = magic_get_caster()
item = select_actor_or_obj_with_projectile(0x17f)

if item == nil then return end

if item.luatype == "obj" then
	-- [U6 orig] 0x23F84-0x23FD1 (plan 109i-42 §171): crank / lever and the weight test come before the object's fade
	if item.obj_n == 0x120 or item.obj_n == 0x10c then --crank, lever
		Obj.use(item)
	elseif u6_obj_type_weight(item.obj_n) ~= 0 then -- [U6 orig] 0x23FA8: the raw weight byte ds:B417 (plan 109i-42 §173)
		fade_obj_blue(item)
		-- [U6 orig] 0x24000: the direction's map presses count from the object (ds:04CA/04CB, plan 49); a direction
		-- prints "<Dir>\n" (ds:14B6), anything else "nowhere\n" (ds:15F5) and nothing moves
		direction_set_reference(item.x, item.y)
		local dir = get_direction("Direction-")
		if dir == nil or dir == DIR_NONE then
			print("nowhere\n")
			return
		end
		print("`"..direction_string(dir).."\n")
		-- [U6 orig] 0x3143B with the object as the mover, the relocation 0x1B26F and a cannon's turn (plan 109i-42 §173)
		local new_x, new_y = direction_get_loc(dir, item.x, item.y)
		if u6_telekinesis_move(item, new_x - item.x, new_y - item.y) then
			-- [U6 orig] 0x240DF: 0x18F86 after the relocation 0x1B26F (and a cannon's turn) (plan 109i-42 §179)
			if u6_spell_effects(0, "telekinesis") == false then return false end
		end
	else
		print("\nNot Possible\n")
	end
else
	magic_no_effect() --do nothing with actors.
end
