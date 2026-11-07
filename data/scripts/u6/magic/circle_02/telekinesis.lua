local caster = magic_get_caster()
item = select_actor_or_obj_with_projectile(0x17f)

if item == nil then return end

if item.luatype == "obj" then
	-- [U6 orig] 0x23F84-0x23FD1 (plan 109i-42 §171): crank / lever and the weight test come before the object's fade
	if item.obj_n == 0x120 or item.obj_n == 0x10c then --crank, lever
		Obj.use(item)
	elseif item.weight >= 0.01 then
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
		local new_x, new_y = direction_get_loc(dir, item.x, item.y)
		if map_can_put_obj(new_x, new_y, item.z) == true then
			Obj.moveToMap(item, new_x, new_y, item.z)
		else
			print("\nBlocked\n")
		end
	else
		print("\nNot Possible\n")
	end
else
	magic_no_effect() --do nothing with actors.
end
