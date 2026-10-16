local dir = get_direction("Direction-")
-- [U6 orig] 0x2541B: a direction prints "<Dir>.\n" (ds:1573); anything else prints "nowhere.\n" (ds:1661) and
-- then still sets the wind to ds:B6D9, the last direction read (0x25443 -> 0x2545C) (plan 49)
if dir == nil or dir == DIR_NONE then
	print("nowhere.\n")
	dir = direction_last_input()
else
	print("`"..direction_string(dir)..".\n")
end

wind_set_dir(dir)