local USE_EVENT_USE = 0x01

function use_telescope(obj, actor)
	if obj.on_map == true then
		mapwindow_center_at_location(obj.x, obj.y, obj.z)
	else -- FIXME - should probably work in the inventory (can't be done without cheating though)
		print("Not usable\n")
		return
	end
	-- [U6 orig] use_telescope 0x35127 (plan 109i-32): the centre ds:2C56/2C58 jumps to the telescope - 0x1CB82,
	-- [U6 orig] 0x1838C (the window / cache refresh on that centre: cleanup, eggs, moongates) and 0x12C6C - then
	-- [U6 orig] "Direction-" (ds:2799). A direction key prints "<Dir>.\n", sets ds:05E8 = 1 and 2A48 = 1 (the same
	-- [U6 orig] three calls), then moves the centre one tile per step, up to 41 steps, stopping after the step whose
	-- [U6 orig] map tile under the centre (0x18C09's low byte) is >= 0xFC; then 05E8 = 0, the old centre, 0x1CB82,
	-- [U6 orig] 0x1838C, 2A48 = 1, 0x12C6C and "\n%s\n" with "Done". A non-direction key prints "nowhere.\n"
	-- [U6 orig] (ds:1F7A) and returns at once; the original leaves the centre at the telescope until the next
	-- [U6 orig] writer of 2C56 (plan 109i-41a: the next step attempt 0x278AA, a teleport, a selection, ...) and the
	-- [U6 orig] screen as the step drew it. The centre on entry is saved (0x35134/0x3513A) for the end's restore.
	local s_on, s_x, s_y = u6_view_centre_state()
	local cx, cy, cz = obj.x, obj.y, obj.z
	local ok = u6_view_step(cx, cy, cz, 0, 0, true)
	local dir = really_get_direction("Direction-")
	if dir == nil or dir == DIR_NONE then
		print("nowhere.\n")
		return
	end
	local dir_string = direction_string(dir)
	dir_string = dir_string:gsub("^%l", string.upper)
	print(dir_string..".\n")

	mapwindow_set_enable_blacking(false)
	if ok then ok = u6_view_step(cx, cy, cz, 1, 1, true) end
	for i=0,40 do
		if not ok then break end
		cx, cy = direction_get_loc(dir, cx, cy)
		mapwindow_center_at_location(cx, cy, cz)
		ok = u6_view_step(cx, cy, cz, 1, 0, true)
		script_wait(50)
		if map_get_tile_num(cx, cy, cz, true) >= 0xfc then break end -- the original map tile (0x18C09), not objects
	end

	script_wait(600)

	mapwindow_set_enable_blacking(true)
	-- [U6 orig] plan 109i-41a: 0x35228/0x3522E put the saved centre back (an explicit one too), then 0x1CB82 / 0x1838C
	u6_view_step(s_x, s_y, cz, 0, 2, s_on)
	mapwindow_center_at_location(s_x, s_y, cz)
	print("\nDone\n")

end

local usecode_table = {
[154]=use_telescope
}

function has_usecode(obj, usecode_type)
	if usecode_type == USE_EVENT_USE and usecode_table[obj.obj_n] ~= nil then
		return true
	end

	return false
end

function use_obj(obj, actor)
	if type(usecode_table[obj.obj_n]) == "function" then
		local func = usecode_table[obj.obj_n]
		if func ~= nil then
			print("\n")
			func(obj, actor)
		end
	else
		use_obj_on(obj, actor, usecode_table[obj.obj_n])
	end
end

function move_obj(obj, rel_x, rel_y)
  return false
end

function is_ranged_select(operation)
    return false
end
