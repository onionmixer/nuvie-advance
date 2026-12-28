SDLK_UP           = 82 + 1073741824
SDLK_DOWN         = 81 + 1073741824
SDLK_RIGHT        = 79 + 1073741824
SDLK_LEFT         = 80 + 1073741824

g_img_tbl = {}

-- [U6 orig] karma [692]: 75 in u.exe's data, never set back - after a refused creation (plan 112w) the next goes on from it
g_karma = 75

local function poll_for_esc()
	local input = input_poll()
	if input ~= nil and input == 27 then
		return true
	end
	
	return false
end

local function wait_for_input()
	local input = nil
	while input == nil do
		canvas_update()
		input = input_poll()
			if input ~= nil then
				break
			end
	end
	
	return input
end

local function should_exit(input)
	if input ~=nil and input == 27 then
		return true
	end
	
	return false
end

local function fade_out()
	local i
	for i=0xff,0,-3 do
		canvas_set_opacity(i)
		canvas_update()
	end
	
	return false
end

local function fade_out_sprite(sprite, speed)
	local i
	if speed ~= nil then
		speed = -speed
	else
		speed = -3
	end
	
	for i=0xff,0,speed do
		sprite.opacity = i
		canvas_update()
	end

	return false
end

local function fade_in()
	local i
	for i=0x0,0xff,3 do
		canvas_set_opacity(i)
		canvas_update()
	end

	return false
end

local function fade_in_sprite(sprite, speed)
	local i
	if speed ~= nil then
		speed = speed
	else
		speed = 3
	end

	for i=0,0xff,speed do
		sprite.opacity = i
		canvas_update()
	end

	return false
end

local function load_images(filename)
	g_img_tbl = image_load_all(filename)
end

-- [U6 orig] 0x236D4, the palette fade step (plan 52): per component the distance and direction; M = the largest
-- distance, every error starts at M / 2 and M calls step. A call adds the distance to the error and, when the error
-- is above M (not equal), takes M off and moves the component one. After M steps the next call ends (0). No final
-- snap: with M = 1 nothing moves. The components are 6 bit DAC values.
local function u6_dda_new(cur, tgt)
	local st = {cur = cur, delta = {}, dir = {}, err = {}, max = 0}
	local i
	for i = 1, #cur do
		local d = cur[i] - tgt[i]
		if d < 0 then
			d = -d
			st.dir[i] = 1
		else
			st.dir[i] = -1
		end
		st.delta[i] = d
		if d > st.max then
			st.max = d
		end
	end
	local e = math.floor(st.max / 2)
	for i = 1, #cur do
		st.err[i] = e
	end
	st.left = st.max
	return st
end

local function u6_dda_step(st)
	local left = st.left
	st.left = left - 1
	if left == 0 then
		return false
	end
	local i
	for i = 1, #st.cur do
		st.err[i] = st.err[i] + st.delta[i]
		if st.err[i] > st.max then
			st.err[i] = st.err[i] - st.max
			st.cur[i] = st.cur[i] + st.dir[i]
		end
	end
	return true
end

-- the palette as 6 bit components (r, g, b per colour); the cutscene keeps 8 bit values (6 bit << 2)
local function u6_palette_read(colours)
	local c = {}
	local i
	for i = 1, #colours do
		local r, g, b = canvas_get_palette_entry(colours[i])
		c[#c+1] = math.floor(r / 4)
		c[#c+1] = math.floor(g / 4)
		c[#c+1] = math.floor(b / 4)
	end
	return c
end

local function u6_palette_write(colours, c)
	local i
	for i = 1, #colours do
		canvas_set_palette_entry(colours[i], c[i*3-2] * 4, c[i*3-1] * 4, c[i*3] * 4)
	end
end

-- [U6 orig] 0x2381D, fade in (plan 52): the colours drawn start as the start colour (0x22D9F: the screen's top left
-- pixel), then step to their palette values; a retrace (here canvas_update) for the start and after each step, M + 1
-- in all. The sprites to show are made visible before the call; no input is read.
local function u6_palette_fade_in(colours, start_idx)
	local sr, sg, sb = canvas_get_palette_entry(start_idx)
	local tgt = u6_palette_read(colours)
	local cur = {}
	local i
	for i = 1, #colours do
		cur[#cur+1] = math.floor(sr / 4)
		cur[#cur+1] = math.floor(sg / 4)
		cur[#cur+1] = math.floor(sb / 4)
	end
	u6_palette_write(colours, cur)
	canvas_update()
	local st = u6_dda_new(cur, tgt)
	while u6_dda_step(st) do
		u6_palette_write(colours, st.cur)
		canvas_update()
	end
end

-- [U6 orig] 0x23A16, fade out (plan 52): the colours on screen step to the value of colour target_idx; a retrace first
-- (0x23B06, no write), then a write and a retrace per step: M writes, M + 1 retraces. No input is read.
local function u6_palette_fade_out(colours, target_idx)
	local tr, tg, tb = canvas_get_palette_entry(target_idx)
	canvas_update()
	local cur = u6_palette_read(colours)
	local tgt = {}
	local i
	for i = 1, #colours do
		tgt[#tgt+1] = math.floor(tr / 4)
		tgt[#tgt+1] = math.floor(tg / 4)
		tgt[#tgt+1] = math.floor(tb / 4)
	end
	local st = u6_dda_new(cur, tgt)
	while u6_dda_step(st) do
		u6_palette_write(colours, st.cur)
		canvas_update()
	end
end

-- [U6 orig] the dissolve's Galois LFSR taps by register size in bits, ds:4966 + bits * 4 (plan 58)
local U6_DISSOLVE_TAPS = {
	[2] = 0x3, [3] = 0x6, [4] = 0xc, [5] = 0x14, [6] = 0x30, [7] = 0x60, [8] = 0xb8, [9] = 0x110, [10] = 0x240,
	[11] = 0x500, [12] = 0xca0, [13] = 0x1b00, [14] = 0x3500, [15] = 0x6000, [16] = 0xb400, [17] = 0x12000,
	[18] = 0x20400, [19] = 0x72000, [20] = 0x90000, [21] = 0x140000, [22] = 0x300000, [23] = 0x420000,
	[24] = 0xd80000, [25] = 0x1200000, [26] = 0x3880000, [27] = 0x7200000, [28] = 0x9000000, [29] = 0x14000000,
	[30] = 0x32800000, [31] = 0x48000000, [32] = 0xa3000000
}

-- [U6 orig] 0x23F2C, the pixel dissolve (plan 58): a Galois LFSR (seeded 3, then one bit per halving of w and of h,
-- every bit set) steps right (the taps XORed in when a 1 falls out); x = the low bits (as many as w needs), y = the rest.
-- Every (x, y) inside w x h is copied from src to dst once, (0, 0) last; a retrace (here canvas_update) after every
-- floor((w*h - 1) / (7n + 1)) pixels and none after the last batch. x0, y0: the window's origin in both images (0x24081
-- takes one per descriptor; the callers here use the same) (plan 59).
local function u6_dissolve(dst, src, w, h, n, x0, y0)
	x0 = x0 or 0
	y0 = y0 or 0
	local state = 3
	local xmask = 1
	local xshift = 1
	local bits = 2
	local v = bit32.rshift(w, 1)
	while v ~= 0 do
		state = bit32.bor(bit32.lshift(state, 1), 1)
		xmask = bit32.bor(bit32.lshift(xmask, 1), 1)
		xshift = xshift + 1
		bits = bits + 1
		v = bit32.rshift(v, 1)
	end
	v = bit32.rshift(h, 1)
	while v ~= 0 do
		state = bit32.bor(bit32.lshift(state, 1), 1)
		bits = bits + 1
		v = bit32.rshift(v, 1)
	end
	local taps = U6_DISSOLVE_TAPS[bits]
	local count = bit32.band(w * h - 1, 0xffff)
	local batch = math.floor(count / (n * 7 + 1))
	local left = batch
	while count ~= 0 do
		local carry = bit32.band(state, 1)
		state = bit32.rshift(state, 1)
		if carry ~= 0 then
			state = bit32.bxor(state, taps)
		end
		local x = bit32.band(state, xmask)
		local y = bit32.band(bit32.rshift(state, xshift), 0xffff)
		if x < w and y < h then
			image_copy_pixel(dst, src, x0 + x, y0 + y)
			left = left - 1
			if left == 0 then
				canvas_update()
				left = batch
			end
			count = count - 1
		end
	end
	image_copy_pixel(dst, src, x0, y0)
end

-- [U6 orig] palette 0 written back with a retrace every 16 colours (0x11309)
local function palette0_restore()
	canvas_set_palette("palettes.int", 0)
	local i
	for i = 1, 16 do
		canvas_update()
	end
end

-- the colours a full screen image shows: its own and the cleared background 0 where it leaves pixels uncovered
local function u6_screen_colours(img)
	local colours = image_used_colours(img)
	if colours[1] ~= 0 then
		table.insert(colours, 1, 0)
	end
	return colours
end

g_clock_tbl = {}

local function load_clock()
	g_clock_tbl["h1"] = sprite_new(nil, 0xdd, 0x14, true)
	g_clock_tbl["h2"] = sprite_new(nil, 0xdd+4, 0x14, true)
	g_clock_tbl["m1"] = sprite_new(nil, 0xdd+0xa, 0x14, true)
	g_clock_tbl["m2"] = sprite_new(nil, 0xdd+0xe, 0x14, true)
end

local function display_clock()
	local t = os.date("*t")
	local hour = t.hour
	local minute = t.min
	
	if hour > 12 then
		hour = hour - 12
	end
	if hour == 0 then -- [U6 orig] the hour table ds:130A shows midnight as 12 (plan 50)
		hour = 12
	end
	
	if hour < 10 then
		g_clock_tbl["h1"].image = g_img_tbl[12]
	else
		g_clock_tbl["h1"].image = g_img_tbl[3]
	end
	
	if hour >= 10 then
		hour = hour - 10
	end

	g_clock_tbl["h2"].image = g_img_tbl[hour+2]

	g_clock_tbl["m1"].image = g_img_tbl[math.floor(minute / 10) + 2]
	g_clock_tbl["m2"].image = g_img_tbl[(minute % 10) + 2]
		
end

g_lounge_tbl = {}

g_tv_base_x = 0xe5
g_tv_base_y = 0x32

local function load_lounge()

	g_lounge_tbl["bg0"] = sprite_new(g_img_tbl[15], 210, 0, true)
	g_lounge_tbl["bg"] = sprite_new(g_img_tbl[0], 0, 0, true)
	g_lounge_tbl["bg1"] = sprite_new(g_img_tbl[1], 320, 0, true)
	g_lounge_tbl["avatar"] = sprite_new(g_img_tbl[0xd], 0, 63, true)

	g_lounge_tbl["tv"] = {sprite_new(nil, g_tv_base_x ,g_tv_base_y, true), sprite_new(nil, g_tv_base_x ,g_tv_base_y, true), sprite_new(nil, g_tv_base_x ,g_tv_base_y, true), sprite_new(nil, g_tv_base_x ,g_tv_base_y, true), sprite_new(nil, g_tv_base_x ,g_tv_base_y, true)}

	for i=1,5 do
		local sprite = g_lounge_tbl["tv"][i]
		sprite.clip_x = g_tv_base_x
		sprite.clip_y = g_tv_base_y
		sprite.clip_w = 57
		sprite.clip_h = 37
	end

	g_lounge_tbl["finger"] = sprite_new(g_img_tbl[0xe], 143, 91, true)
	
	g_lounge_tbl["tv_static"] = image_new(57,37)
	
	load_clock()
end

g_tv_loop_pos = 0
g_tv_loop_cnt = 0
g_tv_rot_counter = 0 -- [U6 orig] ds:12FE, the 0x8B palette rotation counter (plan 50)
g_tv_cur_pos = 1
g_tv_cur_program = 3

g_tv_news_image = 0
g_tv_news_image_tbl = {0x5,0x6,0x7,0x0D,0x0E,0x18,0x19,0x1F,0x20}

g_tv_programs = {
{0x82,0x82,0x80,0x3,0x2,0x8A,0x2,0x8A,0x1,0x8A,0x1,0x8A,0x0,0x8A,0x0,0x8A,0x1,0x8A,0x1,0x81}, --breathing
{0x82,0x82,0x80,0x28,0x3,0x8B,0x81}, --intestines
{0x82,0x82,0x80,0x4,0x4,0x81,0x80,0x4,0x8,0x81,0x80,0x4,0x9,0x81,0x80,0x4,0x0A,0x81,0x80,0x4,0x0B,0x81,0x80,0x4,0x0C,0x81}, --vacuum
{0x82,0x82,0x87,0x80,0x46,0x0F,0x86,0x84,0x9,0x10,0x10,0x10,0x11,0x11,0x11,0x12,0x12,0x12,0x81}, --tv anchor man
{0x82,0x82,0x80,0x32,0x83,0x81}, --endless road
{0x82,0x82,0x80,0x5,0x27,0x8A,0x28,0x8A,0x29,0x81,0x80,0x6,0x2A,0x8A,0x2A,0x8A,0x2B,0x8A,0x2B,0x8A,0x2C,0x8A,0x2C,0x8A,0x2D,0x8A,0x2D,0x81,0x80,0x0A,0x2E,0x8A,0x2F,0x8A,0x30,0x8A,0x84,0x9,0x2E,0x2E,0x2E,0x2F,0x2F,0x2F,0x30,0x30,0x30,0x8A,0x2E,0x8A,0x2F,0x8A,0x30,0x81}, --rock band
{0x82,0x82,0x80,0x55,0x16,0x17,0x84,0x0C,0x13,0x13,0x13,0x13,0x14,0x14,0x14,0x14,0x15,0x15,0x15,0x15,0x88,0x81,0x80,0x0F,0x16,0x84,0x2,0x1A,0x1B,0x89,0x88,0x81,0x80,0x3,0x16,0x1A,0x89,0x88,0x81,0x80,0x3,0x16,0x1C,0x88,0x81,0x80,0x3,0x16,0x1D,0x88,0x81,0x80,0x3,0x16,0x1E,0x88,0x81,0x80,0x3,0x16,0x23,0x88,0x81,0x80,0x3,0x16,0x24,0x88,0x81,0x80,0x32,0x16,0x88,0x81} --pledge now!
}


g_tv_x_off = {
0x0,0x0,0x0,0x0,0x0,0x1F,0x1F,0x1F,0x0,0x0,0x0,0x0,0x0,0x1F,0x1F,
0x0,0x9,0x9,0x9,0x0C,0x0C,0x0C,0x0,0x4,0x1F,0x1F,0x4,0x0,0x4,
0x4,0x4,0x1F,0x1F,0x0,0x0,0x6,0x6,0x8,0x4,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0
}

g_tv_y_off = {
0x0,0x0,0x0,0x0,0x0,0x2,0x2,0x2,0x0,0x0,0x0,0x0,0x0,0x2,0x2,0x0,0x7,0x7,
0x7,0x3,0x3,0x3,0x0,0x2,0x2,0x2,0x0,0x0,0x0,0x0,0x1,0x2,0x2,0x0,0x0,0x3,
0x8,0x1D,0x1C,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,0x0,
0x0,0x0
}

g_tv_pledge_counter = 0 -- [U6 orig] ds:1300 (plan 61)
g_tv_last_pick = -1     -- [U6 orig] ds:1302, the position 0x84 picked last, kept across programs
g_tv_road_offset = 0xe  -- [U6 orig] ds:1306

-- [U6 orig] TV command 0x88 (0x1740A-0x17429, plan 61): the counter goes up (8 bits); while its bit 2 is set the pledge
-- image 0x25 + bit 4 shows: 4 on, 4 off, the image changing every 16
local function tv_pledge_step(c)
	c = (c + 1) % 256
	if math.floor(c / 4) % 2 == 1 then
		return c, 37 + math.floor(c / 16) % 2
	end
	return c, nil
end

-- [U6 orig] TV command 0x83 (0x172C0-0x172CB): tested before the decrement, so the offset runs 0xE..0 (15 values)
local function tv_road_step(r)
	if r == 0 then
		return 0xe
	end
	return r - 1
end

-- [U6 orig] TV command 0x84 (0x17382-0x173CA): one of the n positions after first - 1, picked again while it is the
-- position picked last time (by any program)
local function tv_pick(first, n, last, rnd)
	local si
	repeat
		si = first + rnd(1, n)
	until si ~= last
	return si
end

-- [U6 orig] the TV static (0x1708D-0x170E4, plan 61): the code bytes of u.exe from cs:(rand & 0xE00), one per pixel of
-- the TV window, colour 15 for a set low bit; the window narrows when the scroll takes its left edge off the screen
local function tv_static_image()
	local w = 57
	if g_tv_base_x < 0 then
		w = 57 + g_tv_base_x
	end
	local img = g_lounge_tbl["tv_static"]
	if g_lounge_tbl["tv_static_w"] ~= w then
		img = image_new(w, 37)
		g_lounge_tbl["tv_static"] = img
		g_lounge_tbl["tv_static_w"] = w
	end
	image_static_u6(img, math.random(0, 7) * 0x200)
	return img
end

local function display_tv_sprite(s_idx, image_num)
	local sprite = g_lounge_tbl.tv[s_idx]
	if sprite ~= nil then
		sprite.image = g_img_tbl[0x10+image_num]
		sprite.x = g_tv_base_x + g_tv_x_off[image_num+1]
		sprite.y = g_tv_base_y + g_tv_y_off[image_num+1]
		if g_tv_base_x < 0 then
			sprite.clip_x = 0
		else
			sprite.clip_x = g_tv_base_x
		end
		sprite.clip_y = g_tv_base_y
		sprite.visible = true
	end
end

local function display_tv()
	local should_exit = false
	local s_idx = 1
	for i=1,5 do
		g_lounge_tbl["tv"][i].visible = false
	end
	
	g_lounge_tbl.finger.visible = false
	
	while should_exit == false do
		local item = g_tv_programs[g_tv_cur_program][g_tv_cur_pos]
		if item < 0x80 then
			display_tv_sprite(s_idx, item)
			s_idx = s_idx + 1
		elseif item == 0x82 then
			--static
			local sprite = g_lounge_tbl.tv[s_idx]
			if sprite ~= nil then
				sprite.image = tv_static_image()
				if g_tv_base_x < 0 then
					sprite.x = 0
				else
					sprite.x = g_tv_base_x
				end
				sprite.y = g_tv_base_y
				-- as display_tv_sprite: the clip starts at the screen edge once the TV scrolls off it (plan 54)
				if g_tv_base_x < 0 then
					sprite.clip_x = 0
				else
					sprite.clip_x = g_tv_base_x
				end
				sprite.clip_y = g_tv_base_y
				sprite.visible = true
			end
			g_lounge_tbl.finger.visible = true
			should_exit = true
		elseif item == 0x80 then --loop start
			g_tv_cur_pos = g_tv_cur_pos + 1
			g_tv_loop_cnt = g_tv_programs[g_tv_cur_program][g_tv_cur_pos]
			g_tv_loop_pos = g_tv_cur_pos
		elseif item == 0x81 then --loop end
			if g_tv_loop_cnt > 0 then
				g_tv_cur_pos = g_tv_loop_pos
				g_tv_loop_cnt = g_tv_loop_cnt - 1
			end
			should_exit = true
		elseif item == 0x83 then --endless road
			g_tv_road_offset = tv_road_step(g_tv_road_offset)
			g_tv_y_off[0x23] = 0x15 - g_tv_road_offset
			display_tv_sprite(s_idx, 0x22)
			s_idx = s_idx + 1
			g_tv_y_off[0x23] = 0x24 - g_tv_road_offset
			display_tv_sprite(s_idx, 0x22)
			s_idx = s_idx + 1
			display_tv_sprite(s_idx, 0x21)
			s_idx = s_idx + 1
		elseif item == 0x84 then --select random image from list.
			local rand_len = g_tv_programs[g_tv_cur_program][g_tv_cur_pos+1]
			g_tv_last_pick = tv_pick(g_tv_cur_pos + 1, rand_len, g_tv_last_pick, math.random)
			item = g_tv_programs[g_tv_cur_program][g_tv_last_pick]
			display_tv_sprite(s_idx, item)
			s_idx = s_idx + 1
			g_tv_cur_pos = g_tv_cur_pos + 1 + rand_len
		elseif item == 0x86 then --display news image
			display_tv_sprite(s_idx, g_tv_news_image)
			s_idx = s_idx + 1
		elseif item == 0x87 then --select news image
			g_tv_news_image = g_tv_news_image_tbl[math.random(1, 9)]
		elseif item == 0x88 then --pledge now!
			local pledge
			g_tv_pledge_counter, pledge = tv_pledge_step(g_tv_pledge_counter)
			if pledge ~= nil then
				display_tv_sprite(s_idx, pledge)
				s_idx = s_idx + 1
			end
		elseif item == 0x89 then
			display_tv_sprite(s_idx, math.random(50, 52))
			s_idx = s_idx + 1
		elseif item == 0x8a then
			should_exit = true
		elseif item == 0x8b then
			-- [U6 orig] 0x170F2: every fourth call rotates the six entries 0xE0-0xE5 (plan 50)
			if g_tv_rot_counter == 3 then
				g_tv_rot_counter = 0
				canvas_rotate_palette(0xe0, 6)
			else
				g_tv_rot_counter = g_tv_rot_counter + 1
			end
		end
		
		g_tv_cur_pos = g_tv_cur_pos + 1
		if g_tv_programs[g_tv_cur_program][g_tv_cur_pos] == nil then
			g_tv_cur_program = g_tv_cur_program + 1
			g_tv_cur_pos = 1
			
			if g_tv_programs[g_tv_cur_program] == nil then
				g_tv_cur_program = 1
			end
		end
	end
end

g_tv_update = true

local function display_lounge()
	display_clock()
	if g_tv_update == true then
		display_tv()
		g_tv_update = false
	else
		g_tv_update = true
	end
end

-- [U6 orig] the lounge scroll 0x18119-0x1820C (plan 54), at scroll position si: 0xF from si 0x87 at
-- (si - 0x87) * 10 / 0x24 + 0x140 - si + 0x4D (never negative here, so floor = the original IDIV); image 0 at -si,
-- image 1 at 0x140 - si, 0xD at -2 * si; the TV window from 0xE5 - si (0x181E7-0x18203 with 0x171AF-0x171BB); the clock
-- from 0xDD - si (0x1786C).
local function lounge_scroll_set(si)
	if si >= 0x87 then
		g_lounge_tbl.bg0.x = math.floor((si - 0x87) * 10 / 0x24) + 0x140 - si + 0x4d
		g_lounge_tbl.bg0.visible = true
	else
		g_lounge_tbl.bg0.visible = false
	end
	g_lounge_tbl.bg.x = -si
	g_lounge_tbl.bg1.x = 0x140 - si
	g_lounge_tbl.avatar.x = -2 * si
	g_tv_base_x = 0xe5 - si
	g_clock_tbl["h1"].x = 0xdd - si
	g_clock_tbl["h2"].x = 0xdd + 4 - si
	g_clock_tbl["m1"].x = 0xdd + 0xa - si
	g_clock_tbl["m2"].x = 0xdd + 0xe - si
end

local function hide_lounge_tv()
	local i
	for i = 1, 5 do
		g_lounge_tbl["tv"][i].visible = false
	end
end

local function hide_lounge()

	g_lounge_tbl["bg0"].visible = false
	g_lounge_tbl["bg"].visible = false
	g_lounge_tbl["bg1"].visible = false
	g_lounge_tbl["avatar"].visible = false
	-- the TV sprites one by one, the finger and the clock (plan 54)
	hide_lounge_tv()
	g_lounge_tbl["finger"].visible = false
	g_clock_tbl["h1"].visible = false
	g_clock_tbl["h2"].visible = false
	g_clock_tbl["m1"].visible = false
	g_clock_tbl["m2"].visible = false
end

-- [U6 orig] 0x171CA -> 0x171E1 in the lounge and the window scene (plans 53, 55): a left or right button held is waited out (the key buffer is
-- left alone, 0x171FC-0x1720D) and counts as input; a digit picks the TV program (0x17165: digit % 7, from its start)
-- and is no input; any other key is returned (27 = ESC). Keys are getch bytes (input_getch, plan 87): an extended key
-- gives 0 (no input) and its scan code next time (input, or a digit for 0x30-0x39). Bytes 0x80-0xFF, which the
-- original tests with a sign-extended index outside the ctype table, are taken as keys.
local function intro_key()
	if input_mouse_held() then
		-- [U6 orig] the wait draws nothing: the frame shown last stays, the stars and palette turns go on (plan 72)
		canvas_hold_frame(true)
		while input_mouse_held() do
			canvas_update()
			input_pump()
		end
		canvas_hold_frame(false)
		return 1
	end
	local input = input_getch()
	if input == nil or input == 0 then
		return nil
	end
	if input >= 0x30 and input <= 0x39 then
		g_tv_cur_program = (input - 0x30) % 7 + 1
		g_tv_cur_pos = 1
		return nil
	end
	return input
end

-- [U6 orig] a wait on 0x171E1 (plan 73): the screen drawn again (the original copies it each time round) until a key,
-- a held button or anything but a digit / a mouse press event; ESC is a key like the others there (no ds:58F0)
local function key_wait()
	local input = nil
	while input == nil do
		canvas_update()
		input = intro_key()
	end
	return input
end

-- [U6 orig] 0x14E3E, the gypsy scene's wait (plan 74): the screen drawn again each time round; a held left/right button is
-- waited out without drawing (the frame shown stays), then the pointer picks 'A' (x 0x116-0x125) or 'B' (x 0x127-0x136,
-- y 0xAE-0xBC both, edges included) or 1; a key read after that wins: one getch byte (input_getch, plan 86), a-z
-- upper-cased (0x14FCD-0x14FE6). An extended key gives 0 and its scan code is the next call's byte (F7 0x41 'A', F8
-- 0x42 'B'). Digits are plain keys here (not 0x171E1).
local function gypsy_wait(redraw)
	while true do
		-- [U6 orig] 0x14F0E-0x14F19: the scene drawn again each time round (plan 75)
		if redraw ~= nil then
			redraw()
		end
		canvas_update()
		input_pump()
		local result = nil
		if input_mouse_held() then
			canvas_hold_frame(true)
			while input_mouse_held() do
				canvas_update()
				input_pump()
			end
			canvas_hold_frame(false)
			local mx = get_mouse_x()
			local my = get_mouse_y()
			if my >= 0xae and my <= 0xbc and mx >= 0x116 and mx <= 0x125 then
				result = 0x41
			elseif my >= 0xae and my <= 0xbc and mx >= 0x127 and mx <= 0x136 then
				result = 0x42
			else
				result = 1
			end
		end
		local input = input_getch()
		if input ~= nil then
			if input >= 0x61 and input <= 0x7a then
				result = input - 0x20
			else
				result = input
			end
		end
		if result ~= nil then
			return result
		end
	end
end

-- [U6 orig] 0x198E1 (plan 53): the screen fades out to colour 0 and the buffers are cleared. The palette write that
-- follows (0x11309, ds:4A40) is left to main_menu_load.
local function intro_escape()
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_set_update_interval(25)
	-- [U6 orig] 0x19955 stops the INT 1Ch palette rotation after the fade (plan 56)
	canvas_timer_rotate_palette(0, 0)
end

-- [U6 orig] 0x17EAD-0x17F83 runs [6836]/400 rounds before the first text; [6836] counts busy loops in one timer tick
-- (0x248DE) and is not clamped here. 50 is [6836] = 20000, the fast end that plan 23 took for 0x17980. A round is one
-- TV step, two nuvie updates (display_lounge runs the TV every other update).
local LOUNGE_DELAY_ROUNDS = 50
-- [U6 orig] the scroll step calib(2, 10) (0x18100), 2 at the fast end of mode 0x13 (plan 54)
local LOUNGE_SCROLL_STEP = 2

-- [U6 orig] the text rounds 0x17F86-0x18023 / 0x1804B-0x180E8: until 0x171CA gives something; ESC goes to 0x198E1
local function lounge_wait_text()
	local input = nil
	while input == nil do
		display_lounge()
		canvas_update()
		input = intro_key()
	end
	if input == 27 then
		intro_escape()
		return false
	end
	return true
end

local function lounge_sequence()

	load_lounge()

	canvas_set_palette("palettes.int", 1)

	-- [U6 orig] 0x17DB7-0x17E5B (plan 53): TV program 2 from its start (0x17165(2)); text 0 is only prepared and its
	-- key buffer emptied (0x19A0B(0)); image 0, 0xD and the clock fade in from colour 0 (0x2381D). The finger 0xE is
	-- drawn only in a round whose TV step ended in static (ds:606E), so it starts hidden.
	g_tv_cur_program = 3
	g_tv_cur_pos = 1
	g_lounge_tbl.finger.visible = false
	display_clock()
	input_flush_keys()
	canvas_set_update_interval(14)
	u6_palette_fade_in(canvas_used_colours(), 0)
	canvas_set_update_interval(25)

	-- [U6 orig] 0x17E9F: one key check; only ESC counts
	if intro_key() == 27 then
		intro_escape()
		return false
	end

	-- [U6 orig] 0x17EAD-0x17F83: the rounds before the first text, without the text box; input ends them early
	local input = nil
	local i
	for i = 1, LOUNGE_DELAY_ROUNDS * 2 do
		display_lounge()
		canvas_update()
		input = intro_key()
		if input ~= nil then
			break
		end
	end
	if input == 27 then
		intro_escape()
		return false
	end

	local scroll_img = image_load("blocks.shp", 1)
	local scroll = sprite_new(scroll_img, 1, 0x9f, true)

	image_print_u6(scroll_img, "Upon your world, five seasons have passed since your triumphant homecoming from Britannia.", 7, 10, 304, 15, 2, 0x3e) -- [U6 orig] 0x19c70

	if lounge_wait_text() == false then
		return false
	end
	-- [U6 orig] 0x18030-0x1803E and 0x19A0B(1) empty the key buffer
	input_flush_keys()

	scroll_img = image_load("blocks.shp", 2)
	image_print_u6(scroll_img, "You have traded the Avatar's life of peril and adventure for the lonely serenity of a world at peace. But television supermen cannot take the place of friends who died at your side!", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x19ccb

	scroll.image = scroll_img
	scroll.x = 1
	scroll.y = 0x98

	if lounge_wait_text() == false then
		return false
	end
	-- [U6 orig] 0x19A0B(2) empties the key buffer
	input_flush_keys()

	scroll_img = image_load("blocks.shp", 0)
	image_print_u6(scroll_img, "Outside, a chill wind rises...", 7, 8, 234, 7, 2, 0x3e) -- [U6 orig] 0x19d40

	scroll.image = scroll_img
	scroll.x = 0x21
	scroll.y = 0x9d

	-- [U6 orig] 0x18100-0x1827B (plan 54): the step is calib(2, 10) = 2 at the fast end (mode 0x13); a round is drawn,
	-- waits for the retrace (0x18227) and checks a key (0x171CA): input jumps to the last round (si = 0x140 - step),
	-- ESC goes to 0x198E1. The round at si = 0x140 is drawn once and its key is checked too. The TV runs while its
	-- window is on screen and si < 0x12C (0x181D6); the finger is not drawn in the scroll.
	canvas_set_update_interval(14)
	local si = 0
	while true do
		lounge_scroll_set(si)
		if 0x11d - si > 0 and si < 0x12c then
			display_tv()
		else
			hide_lounge_tv()
		end
		g_lounge_tbl.finger.visible = false
		display_clock()
		canvas_update()
		local last = (si == 0x140)
		input = intro_key()
		if input == 27 then
			intro_escape()
			return false
		end
		if last then
			break
		end
		if input ~= nil then
			si = 0x140 - LOUNGE_SCROLL_STEP
		end
		si = si + LOUNGE_SCROLL_STEP
		if si >= 0x140 then
			si = 0x140
		end
	end
	canvas_set_update_interval(25)

	-- [U6 orig] 0x1834E-0x1835D: the screen stays as it is until 0x171CA gives something; ESC goes to 0x198E1
	input = nil
	while input == nil do
		canvas_update()
		input = intro_key()
	end
	if input == 27 then
		intro_escape()
		return false
	end
	
	hide_lounge()
	scroll.visible = false
	
	return true
end

g_window_tbl = {}
-- [U6 orig] storm window scene of u.exe 0x17A36 (loop 0x18413-0x18912) with the cloud routines 0x174FC/0x1758D
-- [U6 orig] and the rain routines 0x176AA/0x176C8; speeds use the fast-MCGA end of the original CPU calibration
-- [U6 orig] 0x17980 (cloud speed 2, big cloud layer 1, rain spawn divisor 4). docs/plan/23.
local STORM_RAIN_MAX = 149     -- 0x176AA: limit = count(150) - 1
local function storm_rain_spawn_pos()
	-- 0x176E6-0x17743: x = rand%(xmax-xmin+21)+xmin-10, y = rand%9+ymin-4 on the 320x200 viewport
	return math.random(0, 339) - 10, math.random(0, 8) - 4
end

local function load_window()
	local rand = math.random
	g_window_tbl["cloud_x"] = -400   -- 0x1757E: big cloud layer x, y = -5
	
	g_window_tbl["sky"] = sprite_new(g_img_tbl[1], 0, 0, true)
	-- 0x174FC: 5 small clouds, x = rand%319 - 400, y = rand%30, image (rand&1)+2; drawn before the big layer
	g_window_tbl["clouds"] = {}
	g_window_tbl["cloud_pos"] = {}
	local i
	for i=1,5 do
		local c = {x = rand(0,318) - 400, y = rand(0,29), img = rand(2,3)}
		table.insert(g_window_tbl["cloud_pos"], c)
		table.insert(g_window_tbl["clouds"], sprite_new(g_img_tbl[c.img], c.x, c.y, true))
	end
	g_window_tbl["cloud1"] = sprite_new(g_img_tbl[0], g_window_tbl["cloud_x"], -5, true)
	g_window_tbl["cloud2"] = sprite_new(g_img_tbl[0], g_window_tbl["cloud_x"] - 320, -5, true)
	
	g_window_tbl["lightning"] = sprite_new(nil, 0, 0, false)
	g_window_tbl["ground"] = sprite_new(g_img_tbl[10], 0, 0x4c, true)
	g_window_tbl["trees"] = sprite_new(g_img_tbl[8], 0, 0, true)

	g_window_tbl["strike_img"] = rand(19,23)
	g_window_tbl["strike"] = sprite_new(g_img_tbl[g_window_tbl["strike_img"]], 158, 114, false)
	
	-- 0x176AA: up to 149 drops; a new drop is drawn at its spawn position and again after moving in the same
	-- frame (0x17754-0x17859), so one extra sprite shows the spawn position for that frame only.
	local rain = {}
	for i = 0,STORM_RAIN_MAX-1 do
		rain[i] = sprite_new(g_img_tbl[4], 0, 0, false)
	end
	g_window_tbl["rain"] = rain
	g_window_tbl["rain_spawn"] = sprite_new(g_img_tbl[4], 0, 0, false)
	
	-- [U6 orig] the window (0x1860D) is drawn before the frame 0x1C (0x18689) (plan 55)
	g_window_tbl["window"] = sprite_new(g_img_tbl[26], 0x39, 0, true)
	g_window_tbl["frame"] = sprite_new(g_img_tbl[28], 0, 0, true)
	g_window_tbl["door_left"] = sprite_new(g_img_tbl[24], 320, 0, true)
	g_window_tbl["door_right"] = sprite_new(g_img_tbl[25], 573, 0, true)
		
	g_window_tbl["drops"] = 0
	g_window_tbl["lightning_counter"] = 0
	g_window_tbl["storm_frames"] = 0     -- [bp-0x1a]
	g_window_tbl["storm_started"] = false -- [bp-0x14], set at the end of the first frame
	
end

local function hide_window()
	g_window_tbl["sky"].visible = false
	g_window_tbl["cloud1"].visible = false
	g_window_tbl["cloud2"].visible = false

	local i
	for i=1,5 do
		g_window_tbl["clouds"][i].visible = false
	end

	g_window_tbl["lightning"].visible = false
	g_window_tbl["ground"].visible = false
	g_window_tbl["trees"].visible = false

	g_window_tbl["strike"].visible = false

	for i = 0,STORM_RAIN_MAX-1 do
		g_window_tbl["rain"][i].visible = false
	end
	g_window_tbl["rain_spawn"].visible = false

	g_window_tbl["frame"].visible = false
	g_window_tbl["window"].visible = false
	g_window_tbl["door_left"].visible = false
	g_window_tbl["door_right"].visible = false

end

-- striking: the original stage 3 (0x184F0, 0x18505, 0x18623 force the flash and window 0x1B only then) (plan 55)
local function display_window(striking)

	local i
	local rain = g_window_tbl["rain"]
	local rand = math.random

	-- lightning 0x18438-0x184CF
	if rand(0,5) == 0 and g_window_tbl["storm_frames"] >= 60 and g_window_tbl["lightning_counter"] == 0
	   and g_window_tbl["storm_started"] == true then
		g_window_tbl["lightning_counter"] = rand(1, 4)
		g_window_tbl["lightning"].image = g_img_tbl[11 + rand(0,7)]
		g_window_tbl["lightning_x"] = rand(0,319)
		g_window_tbl["lightning_y"] = rand(0,46)
	end

	if g_window_tbl["lightning_counter"] > 0 then
		g_window_tbl["lightning"].visible = true
		g_window_tbl["lightning"].x = g_window_tbl["lightning_x"] + rand(0, 2) - 2
		g_window_tbl["lightning"].y = g_window_tbl["lightning_y"] + rand(0, 2) - 2
	else
		g_window_tbl["lightning"].visible = false
	end

	-- palette 0x184E5-0x1856A
	if g_window_tbl["storm_started"] == true and (g_window_tbl["lightning_counter"] > 0 or striking)
	   and (rand(0,2) ~= 0 or striking) then
		canvas_set_palette_entry(0x58, 0x40,0x94,0xfc)
		canvas_set_palette_entry(0x5a, 0x40,0x94,0xfc)
		canvas_set_palette_entry(0x5c, 0x40,0x94,0xfc)
	else
		canvas_set_palette_entry(0x58, 0x20,0xa4,0x80)
		canvas_set_palette_entry(0x5a, 0x14,0x8c,0x74)
		canvas_set_palette_entry(0x5c, 0x0c,0x74,0x68)
	end

	-- strike image 0x185B0-0x185CF: a different one of 19..23 every frame
	local img = g_window_tbl["strike_img"]
	repeat img = rand(19,23) until img ~= g_window_tbl["strike_img"]
	g_window_tbl["strike_img"] = img
	g_window_tbl["strike"].image = g_img_tbl[img]

	-- window 0x1860D-0x18672
	if (g_window_tbl["lightning_counter"] > 0 and rand(0,1) ~= 0) or striking then
		g_window_tbl["window"].image = g_img_tbl[27]
	else
		g_window_tbl["window"].image = g_img_tbl[26]
	end

	-- small clouds 0x1758D: show at the current position, then reselect if past the right edge, then move by 2
	for i,c in ipairs(g_window_tbl["cloud_pos"]) do
		local cloud = g_window_tbl["clouds"][i]
		cloud.x = c.x
		cloud.y = c.y
		cloud.image = g_img_tbl[c.img]
		if c.x > 319 then
			c.x = rand(0,318) - 460
			c.y = rand(0,29)
			c.img = rand(2,3)
		end
		c.x = c.x + 2
	end

	-- big cloud layer 0x17646-0x176A2: show at x and x-320, then x += 1, wrap only when exactly 320
	g_window_tbl["cloud1"].x = g_window_tbl["cloud_x"]
	g_window_tbl["cloud2"].x = g_window_tbl["cloud_x"] - 320
	g_window_tbl["cloud_x"] = g_window_tbl["cloud_x"] + 1
	if g_window_tbl["cloud_x"] == 320 then
		g_window_tbl["cloud_x"] = 0
	end

	-- rain 0x176C8
	g_window_tbl["rain_spawn"].visible = false
	if g_window_tbl["drops"] < STORM_RAIN_MAX and rand(0,3) == 0 then
		local d = rain[g_window_tbl["drops"]]
		d.image = g_img_tbl[rand(4,7)]
		d.x, d.y = storm_rain_spawn_pos()
		g_window_tbl["rain_spawn"].image = d.image
		g_window_tbl["rain_spawn"].x = d.x
		g_window_tbl["rain_spawn"].y = d.y
		g_window_tbl["rain_spawn"].visible = true
		g_window_tbl["drops"] = g_window_tbl["drops"] + 1
	end
	for i = 0,g_window_tbl["drops"]-1 do
		local d = rain[i]
		d.visible = true
		d.x = d.x + 2
		d.y = d.y + 10
		if d.y > 199 then
			d.y = rand(0, 8) - 4   -- 0x177D8: y, x, then image
			d.x = rand(0, 339) - 10
			d.image = g_img_tbl[rand(4,7)]
		end
	end

	-- frame end 0x18812/0x188E7/0x188F0
	g_window_tbl["storm_started"] = true
	if g_window_tbl["lightning_counter"] > 0 then
		g_window_tbl["lightning_counter"] = g_window_tbl["lightning_counter"] - 1
	end
	-- 0x188F0-0x188FC: the old value 1000 goes back to 900 (plan 55)
	if g_window_tbl["storm_frames"] == 1000 then
		g_window_tbl["storm_frames"] = 900
	else
		g_window_tbl["storm_frames"] = g_window_tbl["storm_frames"] + 1
	end
end

-- [U6 orig] the window texts 0x19A0B(3, 4, 5, 6, 8) (plan 55); preparing one empties the key buffer (0x19A23)
local function window_text(scroll, n)
	local scroll_img
	-- [U6 orig] text 3's box is at x 0 (0x19D8E), the others at 1
	scroll.x = 1
	if n == 3 then
		scroll.x = 0
		scroll_img = image_load("blocks.shp", 1)
		image_print_u6(scroll_img, "...and in moments, the storm is upon you.", 8, 14, 303, 15, 2, 0x3e) -- [U6 orig] 0x19d8e
	elseif n == 4 then
		scroll_img = image_load("blocks.shp", 1)
		image_print_u6(scroll_img, "Tongues of lightning lash the sky, conducting an unceasing crescendo of thunder....", 7, 10, 303, 15, 3, 0x3e) -- [U6 orig] 0x19ddc
	elseif n == 5 then
		scroll_img = image_load("blocks.shp", 1)
		image_print_u6(scroll_img, "In a cataclysm of sound and light, a bolt of searing blue fire strikes the earth!", 7, 10, 303, 15, 3, 0x3e) -- [U6 orig] 0x19e37
	elseif n == 6 then
		scroll_img = image_load("blocks.shp", 1)
		image_print_u6(scroll_img, "Lightning among the stones!\nIs this a sign from distant Britannia?", 7, 10, 303, 15, 2, 0x3e) -- [U6 orig] 0x19e92
	else
		scroll_img = image_load("blocks.shp", 2)
		image_print_u6(scroll_img, "You bolt from your house, stumbling, running blind in the storm. Into the forest, down the path, through the rain... to the stones.", 7, 12, 303, 23, 3, 0x3e) -- [U6 orig] 0x19eed
	end
	scroll.image = scroll_img
	input_flush_keys()
end

-- [U6 orig] the window scene 0x18360-0x18977 (plan 55): stages 0-7 in [bp-0x18], a frame per retrace (0x23682).
--   0: frame 0x1C, no text; after 40 frames (0x18901) or a key, stage 1.
--   1-3: frame 0x1C and texts 3, 4, 5; a key prepares the next text. Stage 3 is the strike: it forces the flash and
--        window 0x1B, and the strike shows in stage 3 and in stage 4 while si < 0xA0 (0x185D1).
--   4: the scroll, frame at -si, doors 0x18/0x19 at 0x140 - si and 0x140 - si + 0xFD, the window at 0x39 - si;
--      si += calib(4, 12), past 0x140 stage 5. A key goes to stage 5.
--   5: the doors at 0 and 0xFD; a key opens them (stage 6).
--   6: the doors at -si and 0xFD + si, no text; si += calib(1, 5), past 0x4B text 8 and stage 7. A key does the same.
--   7: only the outside and text 8; a key ends the scene.
-- The automatic changes of stages 4 and 6 happen while drawing, before the key of that frame (0x1875B, 0x18806).
local WINDOW_SCROLL_STEP = 4 -- calib(4, 12), fast end of mode 0x13
local WINDOW_DOOR_STEP = 1   -- calib(1, 5)

local function window_sequence()
	load_images("intro_2.shp")
	
	load_window()
	
	canvas_set_palette("palettes.int", 2)

	local tbl = g_window_tbl
	local scroll = sprite_new(nil, 1, 0x98, false)
	window_text(scroll, 3)

	canvas_set_update_interval(14)
	local stage = 0
	local si = 0
	local input
	local done = false
	while done == false do
		tbl["strike"].visible = (stage == 3 or (stage == 4 and si < 0xa0))
		display_window(stage == 3)

		local text = true
		tbl["window"].visible = stage < 5
		tbl["window"].x = 0x39 - si
		tbl["frame"].visible = stage <= 4
		tbl["door_left"].visible = stage >= 4 and stage <= 6
		tbl["door_right"].visible = stage >= 4 and stage <= 6
		if stage <= 3 then
			tbl["frame"].x = 0
			if stage == 0 then
				text = false
			end
		elseif stage == 4 then
			tbl["frame"].x = -si
			tbl["door_left"].x = 0x140 - si
			tbl["door_right"].x = 0x140 - si + 0xfd
			si = si + WINDOW_SCROLL_STEP
			if si > 0x140 then
				stage = 5
				si = 0
			end
		elseif stage == 5 then
			tbl["door_left"].x = 0
			tbl["door_right"].x = 0xfd
		elseif stage == 6 then
			tbl["door_left"].x = -si
			tbl["door_right"].x = 0xfd + si
			text = false
			si = si + WINDOW_DOOR_STEP
			if si > 0x4b then
				window_text(scroll, 8)
				si = 0
				stage = 7
			end
		end
		scroll.visible = text
		canvas_update()

		input = intro_key()
		if input == 27 then
			intro_escape()
			return false
		end
		if input ~= nil then
			if stage == 0 or stage == 4 then
				stage = stage + 1
				si = 0
			elseif stage == 1 then
				window_text(scroll, 4)
				stage = 2
			elseif stage == 2 then
				window_text(scroll, 5)
				stage = 3
			elseif stage == 3 then
				window_text(scroll, 6)
				stage = 4
			elseif stage == 5 then
				stage = 6
			elseif stage == 6 then
				window_text(scroll, 8)
				stage = 7
				si = 0
			else
				done = true
			end
		end
		if tbl["storm_frames"] >= 40 and stage == 0 then
			stage = 1
		end
	end

	-- [U6 orig] 0x18919-0x18977: one more key check, then the whole screen fades out to colour 0 (0x23A16)
	if intro_key() == 27 then
		intro_escape()
		return false
	end
	u6_palette_fade_out(canvas_used_colours(), 0)
	hide_window()
	scroll.visible = false
	canvas_set_update_interval(25)
	return true
end

g_pal_counter = 0

g_stones_tbl = {}

-- [U6 orig] the stones scene steps, fast end of mode 0x13 (plan 56): the hand calib(4, 10), the gate calib(2, 8)
local STONES_HAND_STEP = 4
local STONES_GATE_STEP = 2
-- [U6 orig] the scroll up and down calib(2, 8), the avatar's walk calib(1, 3) (plan 57)
local STONES_SCROLL_STEP = 2
local STONES_WALK_STEP = 1

-- [U6 orig] 0x18F19-0x18FCA / 0x19121-0x191D2 (plan 57): the scene raised by si: image 5 at -si, the cover at
-- 0x66 - si, the gate at 5 - si (its clip stays at rows 0-0x65), rows from clear_y down cleared to 0 ([573C], here a
-- clip on the background, the only image reaching them), then the hand 6 at 0xC8 - 2 si
local function stones_scroll_set(si, clear_y)
	local bg = g_stones_tbl["bg"]
	bg.y = -si
	bg.clip_x = 0
	bg.clip_y = 0
	bg.clip_w = 320
	bg.clip_h = clear_y
	g_stones_tbl["gate_cover"].y = 0x66 - si
	g_stones_tbl["moon_gate"].y = 5 - si
	g_stones_tbl["hand"].y = 0xc8 - 2 * si
end

-- [U6 orig] a text wait of the stones scene: a frame, then 0x171CA until input; ESC goes to 0x198E1. With gate_shake,
-- the gate is drawn at (0x7C + rand&1, 5 + rand&gate_shake) every frame (0x19310-0x19324, 0x193F3-0x19407).
local function stones_wait(gate_shake)
	local input = nil
	while input == nil do
		if gate_shake ~= nil then
			g_stones_tbl["moon_gate"].x = 0x7c + math.random(0, 1)
			g_stones_tbl["moon_gate"].y = 5 + math.random(0, gate_shake)
		end
		canvas_update()
		input = intro_key()
	end
	if input == 27 then
		intro_escape()
		return false
	end
	return true
end

local function stones_sequence()

	load_images("intro_3.shp")

	canvas_set_palette("palettes.int", 3)

	g_stones_tbl["bg"] = sprite_new(g_img_tbl[0], 0, 0, true)
	g_stones_tbl["stone_cover"] = sprite_new(g_img_tbl[3], 0x96, 0x64, false)
	g_stones_tbl["gate_cover"] = sprite_new(g_img_tbl[4], 0x5e, 0x66, false)
	g_stones_tbl["hand"] = sprite_new(g_img_tbl[1], 0xbd, 0xc7, false)
	g_stones_tbl["moon_gate"] = sprite_new(g_img_tbl[2], 0x7c, 0x64, false)
	g_stones_tbl["moon_gate"].clip_x = 0
	g_stones_tbl["moon_gate"].clip_y = 0
	g_stones_tbl["moon_gate"].clip_w = 320
	g_stones_tbl["moon_gate"].clip_h = 0x66
	g_stones_tbl["avatar"] = sprite_new(g_img_tbl[7], -2, 0x12, false)

	-- [U6 orig] 0x18A5C-0x18B05 (plan 56): palette 3, a key check (ESC ends), text 9 prepared (the key buffer
	-- emptied), image 0 fades in from colour 0, a key check, then the INT 1Ch palette rotation 0x1744C starts
	if intro_key() == 27 then
		intro_escape()
		return false
	end

	local scroll_img = image_load("blocks.shp", 2)
	local scroll = sprite_new(scroll_img, 1, 0xc, false)

	image_print_u6(scroll_img, "Near the stones, the smell of damp, blasted earth hangs in the air. In a frozen moment of lightning-struck daylight, you glimpse a tiny obsidian stone in the midst of the circle!", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x19f55
	input_flush_keys()

	canvas_set_update_interval(14)
	u6_palette_fade_in(canvas_used_colours(), 0)
	canvas_set_update_interval(25)
	if intro_key() == 27 then
		intro_escape()
		return false
	end
	canvas_timer_rotate_palette(0x90, 16)

	-- [U6 orig] 0x18B08-0x18B46: three frames without the text, input ends them early
	local input = nil
	local i
	for i = 1, 3 do
		canvas_update()
		input = intro_key()
		if input ~= nil then
			break
		end
	end
	if input == 27 then
		intro_escape()
		return false
	end

	-- [U6 orig] 0x18B49-0x18B82: text 9 until input
	scroll.visible = true
	input = nil
	while input == nil do
		canvas_update()
		input = intro_key()
	end
	if input == 27 then
		intro_escape()
		return false
	end

	-- [U6 orig] 0x18BE2-0x18CF4: text 10; the hand rises from 0xC7 to 0x54 over the stone cover, input jumps to 0x54
	scroll_img = image_load("blocks.shp", 0)
	image_print_u6(scroll_img, "Wondering, you pick it up....", 7, 8, 234, 7, 2, 0x3e) -- [U6 orig] 0x19fca
	scroll.image = scroll_img
	scroll.x = 0x21
	scroll.y = 0x1e
	input_flush_keys()
	g_stones_tbl["stone_cover"].visible = true
	g_stones_tbl["hand"].visible = true

	local si = 0xc7
	while true do
		g_stones_tbl["hand"].y = si
		canvas_update()
		local last = (si == 0x54)
		input = intro_key()
		if input == 27 then
			intro_escape()
			return false
		end
		if last then
			break
		end
		if input ~= nil then
			si = STONES_HAND_STEP + 0x54
		end
		si = si - STONES_HAND_STEP
		if si <= 0x54 then
			si = 0x54
		end
	end

	-- [U6 orig] 0x18CF7-0x18D08: text 11 is prepared (the key buffer emptied) but not shown yet; the screen stays until
	-- input. ESC is not checked here: the flag stays and the first gate frame is drawn before the scene ends.
	local text11 = image_load("blocks.shp", 1)
	image_print_u6(text11, "...and from the heart of the stones, a softly glowing door ascends in silence!", 7, 10, 303, 15, 3, 0x3e) -- [U6 orig] 0x1a018
	input_flush_keys()
	input = nil
	while input == nil do
		canvas_update()
		input = intro_key()
	end
	local esc = (input == 27)

	-- [U6 orig] 0x18D0A-0x18DFD: image 5, the gate cover, the hand at 0x54; the gate rises from 0x65 to 6 clipped to
	-- rows 0-0x65; input jumps to 6
	g_stones_tbl["bg"].image = g_img_tbl[5]
	g_stones_tbl["stone_cover"].visible = false
	g_stones_tbl["gate_cover"].visible = true
	g_stones_tbl["hand"].y = 0x54
	g_stones_tbl["moon_gate"].visible = true
	scroll.image = text11
	scroll.x = 0x1
	scroll.y = 0xa0

	si = 0x65
	while true do
		g_stones_tbl["moon_gate"].y = si
		canvas_update()
		local last = (si == 6)
		input = intro_key()
		if input == 27 or esc then
			intro_escape()
			return false
		end
		if last then
			break
		end
		if input ~= nil then
			si = STONES_GATE_STEP + 6
		end
		si = si - STONES_GATE_STEP
		if si <= 6 then
			si = 6
		end
	end

	-- [U6 orig] 0x18E00-0x18EEB: the gate at 5, the hand goes down from 0x54 to 0xCC; input jumps to 0xCC. No ESC check
	-- here: ESC only ends the descent and the scene ends after the next input (0x18EEE-0x18EFD).
	g_stones_tbl["moon_gate"].y = 5
	si = 0x54
	while true do
		g_stones_tbl["hand"].y = si
		canvas_update()
		local last = (si == 0xcc)
		input = intro_key()
		if input == 27 then
			esc = true
		end
		if last then
			break
		end
		if input ~= nil then
			si = 0xcc - STONES_HAND_STEP
		end
		si = si + STONES_HAND_STEP
		if si >= 0xcc then
			si = 0xcc
		end
	end

	-- [U6 orig] 0x18EEE-0x18EFD: the screen stays until input (the hand is below the screen); then ESC ends
	input = nil
	while input == nil do
		canvas_update()
		input = intro_key()
	end
	if input == 27 or esc then
		intro_escape()
		return false
	end

	-- [U6 orig] 0x18F00-0x1901B (plan 57): the scene goes up 0x3F by 2 while the hand holding the stone rises; input
	-- ends it where it is, ESC goes to 0x198E1. No text.
	g_stones_tbl["hand"].image = g_img_tbl[6]
	g_stones_tbl["hand"].x = 0x9b
	g_stones_tbl["hand"].visible = true
	scroll.visible = false

	si = 0
	while true do
		stones_scroll_set(si, 0xc7 - si)
		canvas_update()
		input = intro_key()
		if input == 27 then
			intro_escape()
			return false
		end
		if input ~= nil or si == 0x3f then
			break
		end
		si = si + STONES_SCROLL_STEP
		if si >= 0x3f then
			si = 0x3f
		end
	end

	-- [U6 orig] 0x1901E-0x190F0: text 12 over the raised scene; rows from 0x87 cleared (one more than the last
	-- frame above)
	stones_scroll_set(0x3f, 0x87)
	scroll_img = image_load("blocks.shp", 2)
	image_print_u6(scroll_img, "Exultant memories wash over you as you clutch the stone. When last you saw an orb such as this, it was cast down by Lord British to banish the tyrant Blackthorn!", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1a073
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0x98
	scroll.visible = true
	input_flush_keys()
	if stones_wait() == false then
		return false
	end

	-- [U6 orig] 0x190F3-0x19220: back down from 0x3F to 0 by 2, as above; no text
	scroll.visible = false
	si = 0x3f
	while true do
		stones_scroll_set(si, 0xc7 - si)
		canvas_update()
		input = intro_key()
		if input == 27 then
			intro_escape()
			return false
		end
		if input ~= nil or si == 0 then
			break
		end
		si = si - STONES_SCROLL_STEP
		if si <= 0 then
			si = 0
		end
	end

	-- [U6 orig] 0x19223-0x192AE: text 13 over the scene at rest, without the hand
	stones_scroll_set(0, 200)
	g_stones_tbl["hand"].visible = false
	scroll_img = image_load("blocks.shp", 2)
	image_print_u6(scroll_img, "But your joy soon gives way to apprehension.\n\nThe gate to Britannia has always been blue...\nas blue as the morning sky.", 7, 8, 303, 31, 2, 0x3e) -- [U6 orig] 0x1a0db
	scroll.image = scroll_img
	scroll.visible = true
	input_flush_keys()
	if stones_wait() == false then
		return false
	end

	-- [U6 orig] 0x192B1-0x1934F: text 14, the gate shakes by rand&1 both ways
	scroll_img = image_load("blocks.shp", 1)
	image_print_u6(scroll_img, "Abruptly, the portal quivers and begins to sink into the ground.  Its crimson light wanes!", 7, 10, 303, 15, 3, 0x3e) -- [U6 orig] 0x1a143
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0xa0
	input_flush_keys()
	if stones_wait(1) == false then
		return false
	end

	-- [U6 orig] 0x19352-0x19432: text 15; colour 0x19 goes black (VGA, kept for later); the gate shakes by rand&3 down
	scroll_img = image_load("blocks.shp", 1)
	image_print_u6(scroll_img, "Desperation makes the decision an easy one.", 7, 14, 303, 15, 2, 0x3e) -- [U6 orig] 0x1a19e
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0xa0
	input_flush_keys()
	local pal19 = {canvas_get_palette_entry(0x19)}
	canvas_set_palette_entry(0x19, 0, 0, 0)
	if stones_wait(3) == false then
		return false
	end

	-- [U6 orig] 0x19435-0x19576: the avatar walks into the gate: image 7 + si/3 at (-2, 0x12 - si), si 0 to 0x3B by 1,
	-- the gate shaking; input ends it where it is, ESC goes to 0x198E1. No text.
	scroll.visible = false
	g_stones_tbl["avatar"].visible = true
	si = 0
	while true do
		g_stones_tbl["moon_gate"].x = 0x7c + math.random(0, 1)
		g_stones_tbl["moon_gate"].y = 5 + math.random(0, 3)
		g_stones_tbl["avatar"].image = g_img_tbl[7 + math.floor(si / 3)]
		g_stones_tbl["avatar"].x = -2
		g_stones_tbl["avatar"].y = 0x12 - si
		canvas_update()
		input = intro_key()
		if input == 27 then
			intro_escape()
			return false
		end
		if input ~= nil or si == 0x3b then
			break
		end
		si = si + STONES_WALK_STEP
		if si >= 0x3b then
			si = 0x3b
		end
	end

	-- [U6 orig] 0x19579-0x19665 (plan 58): the scene without the avatar is kept (rows 0-0x65 into 0x5BBC) while the
	-- screen still shows the last walking frame; a key check; the avatar's last image 0x1A at (-2, -42) is shown; a key
	-- check. Then the kept scene dissolves over the screen rows 0-0x65 (0x23F2C, n 0x1E), which takes the avatar away.
	local walk_gate_x = g_stones_tbl["moon_gate"].x
	local walk_gate_y = g_stones_tbl["moon_gate"].y
	g_stones_tbl["moon_gate"].x = 0x7c
	g_stones_tbl["moon_gate"].y = 5
	g_stones_tbl["avatar"].visible = false
	local kept = canvas_snapshot()
	g_stones_tbl["moon_gate"].x = walk_gate_x
	g_stones_tbl["moon_gate"].y = walk_gate_y
	g_stones_tbl["avatar"].visible = true
	if intro_key() == 27 then
		intro_escape()
		return false
	end

	g_stones_tbl["moon_gate"].x = 0x7c
	g_stones_tbl["moon_gate"].y = 5
	g_stones_tbl["avatar"].image = g_img_tbl[0x1a]
	g_stones_tbl["avatar"].x = -2
	g_stones_tbl["avatar"].y = -42
	canvas_update()
	if intro_key() == 27 then
		intro_escape()
		return false
	end

	local shown = canvas_snapshot()
	local screen = sprite_new(shown, 0, 0, true)
	g_stones_tbl["avatar"].visible = false
	canvas_set_update_interval(14)
	u6_dissolve(shown, kept, 320, 0x66, 0x1e)
	canvas_set_update_interval(25)
	screen.visible = false
	if intro_key() == 27 then
		intro_escape()
		return false
	end

	-- [U6 orig] 0x19796-0x19861: the gate sinks from 5 to 0x65 by 2 (clipped at row 0x65); input jumps to 0x65
	si = 5
	while true do
		g_stones_tbl["moon_gate"].y = si
		canvas_update()
		local last = (si == 0x65)
		input = intro_key()
		if input == 27 then
			intro_escape()
			return false
		end
		if last then
			break
		end
		if input ~= nil then
			si = 0x65 - STONES_GATE_STEP
		end
		si = si + STONES_GATE_STEP
		if si >= 0x65 then
			si = 0x65
		end
	end

	-- [U6 orig] 0x19864-0x198DF: colour 0x19 back to the value kept at text 15; a key check first (input leaves the
	-- last sinking frame); otherwise image 0 and the stone cover over a cleared screen until input. Every end goes
	-- through 0x198E1: the screen fades out to colour 0 with the rotation still on, then the rotation stops.
	canvas_set_palette_entry(0x19, pal19[1], pal19[2], pal19[3])
	input = intro_key()
	if input == nil then
		g_stones_tbl["bg"].image = g_img_tbl[0]
		g_stones_tbl["moon_gate"].visible = false
		g_stones_tbl["gate_cover"].visible = false
		g_stones_tbl["avatar"].visible = false
		g_stones_tbl["stone_cover"].visible = true
		while input == nil do
			canvas_update()
			input = intro_key()
		end
	end
	intro_escape()

	return input ~= 27
end

local function logo_retraces(n)
	local i
	for i = 1, n do
		canvas_update()
	end
end

-- [U6 orig] 0x171CA -> 0x171E1, the logo key check (plan 52): a left or right button held is waited out (the hold
-- grows); only ESC ends. A digit picks the TV program there, but the lounge start sets program 2 again (0x17DE1:
-- 0x17165(2)) and nuvie's lounge does not, so a digit is only taken here. An ESC that comes while a button is held
-- is read at a check after it is let go: the wait leaves the key buffer alone and returns 1, no ESC (plan 72).
local function logo_key()
	if input_mouse_held() then
		-- [U6 orig] the wait draws nothing: the frame shown last stays (plan 72)
		canvas_hold_frame(true)
		while input_mouse_held() do
			canvas_update()
			input_pump()
		end
		canvas_hold_frame(false)
		return false
	end
	-- [U6 orig] getch bytes (plan 87): only ESC counts; a digit's TV pick does not show, the lounge starts the TV over
	return input_getch() == 27
end

-- [U6 orig] 0x17C4A-0x17C79 / 0x17D35-0x17D64: 50 retraces, a key check before each. ESC goes to 0x198E1, which fades
-- the screen out to colour 0 and clears it; returns true then, with the update interval back to 25.
local function logo_hold(colours, sprite)
	local i
	for i = 1, 50 do
		if logo_key() then
			u6_palette_fade_out(colours, 0)
			sprite.visible = false
			canvas_set_update_interval(25)
			return true
		end
		canvas_update()
	end
	return false
end

local function play()
mouse_cursor_set_pointer(0)
mouse_cursor_visible(false)
load_images("intro_1.shp")
music_play("bootup.m")
--[ [
-- [U6 orig] the logos use palette record 1 (0x17ABA: 0x1BFE2(1)) (plan 50)
canvas_set_palette("palettes.int", 1)
-- [U6 orig] the logos run on the retrace (70 Hz); the interval goes back to 25 on every way out (plan 52)
canvas_set_update_interval(14)
-- [U6 orig] 0x11371 saves the palette with a retrace every 16 colours (0x17AC5); 0x1133D restores it the same way
logo_retraces(16)
-- [U6 orig] 0x17AD4: a key check before the logos; ESC leaves through 0x19943 with nothing drawn (plan 53)
if logo_key() then
	canvas_set_update_interval(25)
	return
end

-- [U6 orig] 0x17BB5-0x17DB4 (plan 52): each logo fades in from colour 0 (0x2381D), holds 50 retraces and fades out to
-- colour 0 (0x23A16); then the screen is cleared and the palette restored. The original draws 0x46 into the back
-- buffer before fading out 0x45; here the sprite is the screen, so the image changes after the fade.
local background = sprite_new(g_img_tbl[0x45])
background.x = 0
background.y = 0
background.opacity = 0xff
local colours = u6_screen_colours(background.image)
background.visible = true
music_play("bootup.m")
u6_palette_fade_in(colours, 0)
if logo_hold(colours, background) then return end
u6_palette_fade_out(colours, 0)
background.visible = false
canvas_set_palette("palettes.int", 1)
logo_retraces(16)

background.image = g_img_tbl[0x46]
colours = u6_screen_colours(background.image)
background.visible = true
u6_palette_fade_in(colours, 0)
if logo_hold(colours, background) then return end
u6_palette_fade_out(colours, 0)
background.visible = false
canvas_set_palette("palettes.int", 1)
logo_retraces(16)

-- [U6 orig] 0x17DA9: one more key check on the cleared screen; ESC leaves through 0x198E1 (nothing shown to fade)
if logo_key() then
	canvas_set_update_interval(25)
	return
end
canvas_set_update_interval(25)

if lounge_sequence() == false then
	return 
end

if window_sequence() == false then
	return
end

--] ]
stones_sequence()
end

local function gypsy_ab_select(question, redraw)
	local a_lookup_tbl = {
	0, 0, 0, 0, 0, 0, 0, 1,
	1, 1, 1, 1, 1, 2, 2, 2,
	2, 2, 3, 3, 3, 3, 4, 4,
	4, 5, 5, 6,
	}
	
	local b_lookup_tbl = {
	1, 2, 3, 4, 5, 6, 7, 2,
	3, 4, 5, 6, 7, 3, 4, 5,
	6, 7, 4, 5, 6, 7, 5, 6,
	7, 6, 7, 7,
	}
	-- [U6 orig] 0x14FF9 (plan 77): 0x14E3E(1) again and again until 'A' or 'B' (keys upper-cased, a click on a button
	-- after the release); other keys and clicks are ignored, an extended key's scan code counts as a letter (plan 86)
	local key = nil
	while key ~= 0x41 and key ~= 0x42 do
		key = gypsy_wait(redraw)
	end
	if key == 0x41 then
		return a_lookup_tbl[question - 104] + 1
	end
	return b_lookup_tbl[question - 104] + 1
end


local gypsy_question_text = {
"\"Entrusted to deliver an uncounted purse of gold, thou dost meet a poor beggar. Dost thou A) deliver the gold Honestly, knowing the trust in thee was well-placed; or B) show Compassion and give the beggar a coin, knowing it won't be missed?\127",
"\"Thou has been prohibited by thy absent Lord from joining thy friends in a close-pitched battle. Dost thou A) refrain, so thou may Honestly claim obedience; or B) show Valor and aid thy comrades, knowing thou may deny it later?\127",
"\"A merchant owes thy friend money, now long past due. Thou dost see the same merchant drop a purse of gold. Dost thou A) Honestly return the purse intact; or B) Justly give thy friend a portion of the gold first?\127",
"\"Thee and thy friend are valiant but penniless warriors. Thou both set forth to slay a mighty dragon. Thy friend dost think he slew it, but the killing blow was thine. Dost thou A) Honestly claim the reward; or B) Sacrifice the gold for the sake of thy friendship?\127",
"\"Thou art sworn to protect thy Lord at any cost, yet thou knowest he hath committed a crime. Authorities ask thee of the affair. Dost thou A) Break thine oath by Honestly speaking; or B) uphold Honor by silently keeping thine oath?\127",
"\"Thy friend doth seek admittance to thy spiritual order. Thou art asked to vouch for his purity of spirit, of which thou art uncertain. Dost thou A) Honestly express thy doubt; or B) Vouch for him, hoping for his Spiritual improvement?\127",
"\"Thy Lord doth mistakenly believe he slew a dragon. Thou hast proof that thy lance felled the beast. When asked, dost thou A) Honestly claim the kill; or B) Humbly permit thy Lord his belief?\127",
"\"Thou dost manage to disarm thy mortal enemy in a duel. He is at thy mercy. Dost thou A) Show Compassion by permitting him to yield; or B) Slay him, as expected of a Valiant duelist?\127",
"\"After twenty years thou hast found the slayer of thy best friends. The villain proves to be a man who provides the sole support for a young girl. Dost thou A) Spare him in Compassion for the child; or B) Slay him in the name of Justice?\127",
"\"Thee and thy friends hath been routed and ordered to retreat. In defiance of thy orders, dost thou A) Stop in Compassion to aid a wounded comrade; or B) Sacrifice thyself to slow the pursuing enemy so that others might escape?\127",
"\"Thou art sworn to uphold a Lord who doth participate in the forbidden torture of prisoners. Each night their cries of pain reach thee. Dost thou A) Show Compassion by reporting the deeds; or B) Honor thy oath and ignore the deeds?\127",
"\"Thou hast been taught to preserve all life as sacred. A man lies fatally stung by a venomous serpent. He prays for a merciful death. Dost thou A) Show Compassion and end his pain; or B) heed thy Spiritual beliefs and turn away?\127",
"\"The Captain of the King's Guard asks that one among thee visit a hospital to cheer the children with tales of valiant personal deeds. Dost thou A) Show thy Compassion and play the braggart; or B) Humbly let another go?\127",
"\"Thou hast been sent to secure a needed treaty with a distant Lord. Thy host is agreeable to thy proposal but insults thy country at dinner. Dost thou A) Valiantly bear the slurs; or B) Justly rise and demand an apology?\127",
"\"A burly knight accosts thee and demands thy food. Dost thou A) Valiantly refuse and engage the knight, or B) Sacrifice thy rations unto the hungry knight?\127",
"\"During battle thou art ordered to guard thy commander's empty tent. The battle goes poorly and thou dost yearn to aid thy fellows. Dost thou A) Valiantly enter the battle; or B) Honor thy post as guard?\127",
"\"A local bully pushes for a fight. Dost thou A) Valiantly trounce the rogue; or B) Decline, knowing in thy Spirit that no lasting good will come of it?\127",
"\"Although a simple fisherman, thou art also a skillful swordsman. Thy Lord dost seek to assemble a peacetime guard. Dost thou A) Answer the call, so that all may witness thy Valor; or B) Humbly decline the offer to join thy Lord's largely ceremonial knighthood?\127",
"\"During a pitched battle, thou dost see a fellow desert his post, endangering many. As he flees, he is set upon by several enemies. Dost thou A) Justly let him fight alone; or B) Risk the Sacrifice of thine own life to aid him?\127",
"\"Thou hast sworn to do thy Lord's bidding in all. He covets a piece of land and orders its owner removed. Dost thou A) Serve Justice, refusing to act, thus being disgraced; or B) Honor thine oath and evict the landowner?\127",
"\"Thou dost believe that virtue resides in all people. Thou dost see a rogue steal from thy Lord. Dost thou A) Call him to Justice; or B) Personally try to sway him back to the Spiritual path of good?\127",
"\"Unwitnessed, thou hast slain a mighty dragon in defense of thy life. A poor warrior claims the offered reward. Dost thou A) Justly step forward to claim the bounty; or B) Humbly go about thy life, secure in thy self-esteem?\127",
"\"Thou art a bounty hunter sworn to return an alleged murderer. After his capture, thou dost come to believe him innocent. Dost thou A) Sacrifice thy sizable bounty for thy belief; or B) Honor thine oath to return him as promised?\127",
"\"Thou hast spent thy life in charitable and righteous work. Thine uncle the innkeeper lies ill and asks thee to take over his tavern. Dost thou A) Sacrifice thy life of purity to aid thy kin; or B) Decline and follow the call of Spirituality?\127",
"\"Thou art an elderly, wealthy merchant. Thy end is near. Dost thou A) Sacrifice all thy wealth to feed hundreds of starving children, receiving public adulation; or B) Humbly live out thy life, willing thy fortune to thy heirs?\127",
"\"In thy youth thou didst pledge to marry thy sweetheart. Now thou art on a sacred quest in distant lands. Thy sweetheart doth ask thee to keep thy vow. Dost thou A) Honor thy pledge to wed; or B) Follow thy Spiritual crusade?\127",
"\"Though thou art but a peasant shepherd, thou art discovered to be the sole descendant of a noble family long thought extinct. Dost thou A) Honorably take up the arms of thy ancestors; or B) Humbly resume thy life of simplicity and peace?\127",
"\"Thy parents wish thee to become an apprentice. Two positions are available. Dost thou A) Become an acolyte in a worthy Spiritual order; or B) Become an assistant to a humble village cobbler?\127",
}

	local gypsy_questions = {
	-1, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F,
	0x69, -1, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75,
	0x6A, 0x70, -1, 0x76, 0x77, 0x78, 0x79, 0x7A,
	0x6B, 0x71, 0x76, -1, 0x7B, 0x7C, 0x7D, 0x7E,
	0x6C, 0x72, 0x77, 0x7B, -1, 0x7F, 0x80, 0x81,
	0x6D, 0x73, 0x78, 0x7C, 0x7F, -1, 0x82, 0x83,
	0x6E, 0x74, 0x79, 0x7D, 0x80, 0x82, -1, 0x84,
	0x6F, 0x75, 0x7A, 0x7E, 0x81, 0x83, 0x84, -1,
	}
	
	g_str = 0xf
	g_dex = 0xf
	g_int = 0xf

	g_question_tbl = {0, 1, 2, 3, 4, 5, 6, 7}

-- [U6 orig] 0x14DD3(order, n) (plan 77): rand % (n * n) + n swaps of two places rand % n (the first, then the second)
local function shuffle_question_tbl(shuffle_len)
	local c = math.random(0, 0x7fff) % (shuffle_len * shuffle_len) + shuffle_len

	for i=1,c,1 do
		local j = math.random(0, 0x7fff) % shuffle_len + 1
		local k = math.random(0, 0x7fff) % shuffle_len + 1
	
		local tmp = g_question_tbl[j]
	
		g_question_tbl[j] = g_question_tbl[k]
		g_question_tbl[k] = tmp
	end
	
end

-- [U6 orig] the gypsy scene's drawing, 0x14758 / 0x150A0 (plan 75): a pure module checked against u.exe under Unicorn
-- (tools/compare/u6_gypsy_check.py); its draw lists are shown with a pool of sprites
local gypsy_scene = nuvie_load("u6/intro_gypsy.lua")()

-- [U6 orig] 0x143EC (plan 76): the jar liquid, rows [5AF0]..107 of x 147-172, from u.exe's code bytes at
-- cs:(rand % 0x800) through the stripe cells
local function gypsy_bubbles()
	local st = g_gypsy_tbl["state"]
	local cells = {}
	local i
	for i = 0, 15 do
		cells[i + 1] = st.cells[i]
	end
	image_bubbles_u6(g_gypsy_tbl["jar_liquid"].image, math.random(0, 0x7fff) % 0x800, st.g5af0 - 79, cells)
	g_gypsy_tbl["jar_liquid"].visible = true
end

-- shows a draw list (the events since the background, gypsy 0 at (0, -20) being the background sprite): the draws
-- before the jar go to pool A, the jar and the stream to pool B (the jar liquid sprite lies between them, as the
-- original draws its bubbles there)
local function gypsy_render(list)
	local a, b = g_gypsy_tbl["pool_a"], g_gypsy_tbl["pool_b"]
	local na, nb = 0, 0
	local start = 1
	local i
	for i = 1, #list do
		local e = list[i]
		if e[1] == "draw" and e[2] == 0 and e[3] == 0 and e[4] == -20 then
			start = i + 1
		end
	end
	local after_jar = false
	for i = start, #list do
		local e = list[i]
		if e[1] == "draw" then
			if e[2] == 16 and e[3] == 0x8e then
				after_jar = true
			end
			local spr
			if after_jar then
				nb = nb + 1
				spr = b[nb]
			else
				na = na + 1
				spr = a[na]
			end
			spr.image = g_gypsy_img_tbl[e[2]]
			spr.x = e[3]
			spr.y = e[4]
			spr.visible = true
		elseif e[1] == "bubbles" then
			gypsy_bubbles()
		end
	end
	for i = na + 1, #a do
		a[i].visible = false
	end
	for i = nb + 1, #b do
		b[i].visible = false
	end
end

-- the scene at rest as 0x14E3E draws it each time round: 0x14758(0, 0, 1)
local function gypsy_render_rest()
	local list = {}
	gypsy_scene.scene(g_gypsy_tbl["state"], 0, 0, 1, list)
	gypsy_render(list)
end

-- [U6 orig] 0x150A0 (plan 75): the pour of vial (1-based here), each copy one CPU-speed frame (25 ms); n = calib(3, 0)
-- = 3 at the fast end. The stats stay with gypsy_ask_questions (plan 77).
local function gypsy_pour(vial)
	gypsy_scene.pour(g_gypsy_tbl["state"], vial - 1, function(list)
		gypsy_render(list)
		canvas_update()
	end, 3)
end

local function gypsy_ask_questions(num_questions, scroll)
	
	local strength_adjustment_tbl = { 0, 0, 2, 0, 1, 1, 1, 0 }
	local dex_adjustment_tbl = { 0, 2, 0, 1, 1, 0, 1, 0 } 
	local int_adjustment_tbl = { 2, 0, 0, 1, 0, 1, 1, 0 }
	
	for i=0,num_questions-1,1 do
		local q = gypsy_questions[g_question_tbl[i*2+1]*8 + g_question_tbl[i*2+2] + 1]
	
		local scroll_img = image_load("blocks.shp", 3)
		scroll.image = scroll_img
		image_print_u6(scroll_img, gypsy_question_text[q - 104], 7, 9, 303, 55, 3, 0x3e) -- [U6 orig] 0x1a408-0x1b0a4 (texts 0x69-0x84)
		input_flush_keys() -- [U6 orig] 0x19A23
	
		local vial = gypsy_ab_select(q, gypsy_render_rest)
	
		gypsy_pour(vial)
		
		g_str = g_str + strength_adjustment_tbl[vial]
		g_dex = g_dex + dex_adjustment_tbl[vial]
		g_int = g_int + int_adjustment_tbl[vial]
		-- [U6 orig] 0x150CF-0x150D5: bottle 7 (humility) adds 3 to the karma byte [692] (plan 81)
		if vial == 8 then
			g_karma = g_karma + 3
		end
	
		g_question_tbl[i+1] = vial-1
	
		--io.stderr:write(q.." "..vial.."("..g_str..","..g_dex..","..g_int..")\n")
	end
end



-- [U6 orig] the vellum window 0x565F, x 18-300, y 80-197 (plans 51, 60; also the character creation, plan 79)
local ACK_X0, ACK_Y0, ACK_X1, ACK_Y1 = 0x12, 0x50, 0x12c, 0xc5

g_keycode_tbl =
{
[32]=" ",
[39]="'",
[44]=",",
[45]="-",
[46]=".",
[48]="0",
[49]="1",
[50]="2",
[51]="3",
[52]="4",
[53]="5",
[54]="6",
[55]="7",
[56]="8",
[57]="9",
[65]="A",
[66]="B",
[67]="C",
[68]="D",
[69]="E",
[70]="F",
[71]="G",
[72]="H",
[73]="I",
[74]="J",
[75]="K",
[76]="L",
[77]="M",
[78]="N",
[79]="O",
[80]="P",
[81]="Q",
[82]="R",
[83]="S",
[84]="T",
[85]="U",
[86]="V",
[87]="W",
[88]="X",
[89]="Y",
[90]="Z",

[97]="a",
[98]="b",
[99]="c",
[100]="d",
[101]="e",
[102]="f",
[103]="g",
[104]="h",
[105]="i",
[106]="j",
[107]="k",
[108]="l",
[109]="m",
[110]="n",
[111]="o",
[112]="p",
[113]="q",
[114]="r",
[115]="s",
[116]="t",
[117]="u",
[118]="v",
[119]="w",
[120]="x",
[121]="y",
[122]="z",
}
-- [U6 orig] the line input 0x1109A with its key read 0x10F7C (plan 79), drawn into img (the vellum picture) at (rx, ry):
-- each key read counts retraces (14 ms) from 0 and every 20th one draws the cursor '_' in the current colour, which
-- then turns 0x3D <-> 0x31 (first 0x3D); a key erases it. ESC, or CR with nothing typed, gives nil; CR gives the text;
-- BS / left erase the last letter; letters, digits, space - ' . , are added below maxlen (other punctuation and right
-- end the key read but are dropped). With echo false (the gender) the first letter is not drawn and ends the input.
-- The line (rx .. rx + rxmax, ry .. ry + 8) is drawn again in 0x3D on 0x31.
local function u6_line_input(img, rx, ry, rxmax, maxlen, echo, fg)
	fg = fg or 0x3d -- (plan 112v: the transferred character's new name is typed in colour 0)
	local text = ""
	local cx = image_print_u6(img, "", rx, ry, rxmax, 8, 0, fg, true)
	canvas_set_update_interval(14)
	while true do
		local frames = 0
		local colour = fg
		local key = nil
		while key == nil do
			canvas_update()
			frames = frames + 1
			if frames == 20 then
				frames = 0
				image_print_u6(img, "_", rx + cx, ry, 8, 8, 0, colour, true)
				if colour == fg then
					colour = 0x31
				else
					colour = fg
				end
			end
			-- [U6 orig] 0x10FE4-0x11052 (plan 84): one getch byte; CR, BS, ESC, space and ctype digits / letters /
			-- punctuation (0x21-0x7E) end the key read. A 0 is followed at once by its scan code: Left (0x4B) is BS,
			-- Right (0x4D) is 0x15, other scan codes are dropped. Other bytes (a lone 0x15 = Ctrl-U too) are dropped
			-- and the blinking goes on.
			local input = input_getch()
			if input == 0 then
				local sc = input_getch()
				if sc == 0x4b then
					key = 8
				elseif sc == 0x4d then
					key = 0x15
				end
			elseif input ~= nil and (input == 8 or input == 13 or input == 27 or (input >= 0x20 and input <= 0x7e)) then
				key = input
			end
		end
		image_print_u6(img, "_", rx + cx, ry, 8, 8, 0, 0x31, true)
		if key == 27 or (key == 13 and text == "") then
			canvas_set_update_interval(25)
			return nil
		elseif key == 13 then
			canvas_set_update_interval(25)
			return text
		elseif key == 8 then
			if text ~= "" then
				text = string.sub(text, 1, -2)
				cx = image_print_u6(img, text, rx, ry, rxmax, 8, 0, fg, true)
			end
		elseif g_keycode_tbl[key] ~= nil and string.len(text) < maxlen then
			text = text .. g_keycode_tbl[key]
			if not echo then
				canvas_set_update_interval(25)
				return text
			end
			cx = image_print_u6(img, text, rx, ry, rxmax, 8, 0, fg, true)
		end
	end
end

-- [U6 orig] 0x1122B (plan 80): the menu of the portrait screen. rects are {xmin, xmax, ymin, ymax} (both ends in),
-- keys the letters, both in the same order; returns the 0-based number of the first key or rectangle chosen. A key
-- (0x217EA / 0x20F95 getch, upper-cased by 0x2240F) is matched first; then a press of the left or right button
-- returns the first rectangle under the mouse (0x234E7), unless the button was already down on entry and has not
-- been let go since. A press outside dragged in still counts. One byte is read each time round (input_getch, plan
-- 83): an extended key gives 0 first (no match, the mouse is looked at) and its scan code next time round, matched
-- like a letter (Down 0x50 'P', Delete 0x53 'S', F7 0x41 'A', F9 0x43 'C', Ctrl-F4 0x61 'A', ...).
local function u6_menu_select(rects, keys)
	input_pump()
	local held = input_mouse_held()
	while true do
		canvas_update()
		input_pump()
		if not input_mouse_held() then
			held = false
		end
		local input = input_getch()
		if input ~= nil then
			if input >= 0x61 and input <= 0x7a then -- [U6 orig] 0x2240F: ctype ds:41BB bit 8 is set for 'a'-'z' only
				input = input - 0x20
			end
			for i = 1, #keys do
				if keys[i] == input then
					return i - 1
				end
			end
		end
		if input_mouse_held() and not held then
			local mx = get_mouse_x()
			local my = get_mouse_y()
			for i = 1, #rects do
				local r = rects[i]
				if mx >= r[1] and mx <= r[2] and my >= r[3] and my <= r[4] then
					return i - 1
				end
			end
		end
	end
end

-- [U6 orig] 0x12FB7-0x13105 (plan 80): S, P, C, A and ESC (Abort's rectangle copied) in 0x58FE..0x5936
local PORTRAIT_MENU_RECTS = {{0x5e, 0x97, 0x70, 0x7f}, {0x3e, 0x97, 0x81, 0x90}, {0x56, 0x97, 0x92, 0xa1},
	{0x50, 0x97, 0xa3, 0xb2}, {0x50, 0x97, 0xa3, 0xb2}}
local PORTRAIT_MENU_KEYS = {0x53, 0x50, 0x43, 0x41, 0x1b} -- ds:0463 "SPTA\27" with [465] = 'C'

local PORTRAIT_TRANSFER_KEYS = {0x53, 0x50, 0x54, 0x41, 0x1b} -- [465] = 'T'

-- the vellum pictures' interior x 28-292, y 87-189 filled with 0x31
local function vellum_clear(img)
	image_print_u6(img, "", 10, 7, 264, 102, 2, 0x3d)
end

-- the portrait screen's sprites (over the vellum picture, not shown yet); go is the picture of Continue / Transfer
local function portrait_sprites(go)
	-- [U6 orig] 0x13261-0x132F1 (plan 80): vellum1 pictures 3, 0x12, 0x10 (12FB7(1): 1) and 4
	load_images("vellum1.shp")
	local p = {}
	p.new_sex = sprite_new(g_img_tbl[3], 0x5e, 0x70, false)
	p.new_portrait = sprite_new(g_img_tbl[0x12], 0x3e, 0x81, false)
	p.go = sprite_new(g_img_tbl[go], 0x56, 0x92, false)
	p.esc_abort = sprite_new(g_img_tbl[4], 0x50, 0xa3, false)
	-- [U6 orig] 0x133A4-0x133D5: the montage picture (56 x 64) drawn in the box x 0xC3-0x102, y 0x76-0xAD (64 x 56)
	-- filled with 0x31, so its last 8 rows are cut
	p.montage = image_load_all("montage.shp")
	p.avatar = sprite_new(p.montage[0], 0xc3, 0x76, false)
	p.avatar.clip_x = 0xc3
	p.avatar.clip_y = 0x76
	p.avatar.clip_w = 64
	p.avatar.clip_h = 56
	return p
end

local function portrait_show(p, visible)
	p.new_sex.visible = visible
	p.new_portrait.visible = visible
	p.go.visible = visible
	p.esc_abort.visible = visible
	p.avatar.visible = visible
end

-- [U6 orig] 0x12FB7 (plans 80, 112v): the portrait screen for the character c (name, gender 1 = male, portrait) on the
-- vellum picture img; true for Continue / Transfer (the pictures stay), false for Abort (they go)
local function portrait_screen(img, p, c, keys)
	-- the window filled with 0x31 again (the texts go), a line of 0x3D at y 98 from x 30 to 291 (0x13158-0x1322D), the
	-- name centred in x 30-291 at y 89 (0x13237-0x1325E) and the four pictures
	vellum_clear(img)
	image_draw_line(img, 12, 18, 275, 18, 0x3d) -- the horizontal line stops before ex - 1: x 12-273
	image_print_u6(img, c.name, 12, 9, 261, 7, 2, 0x3d, true)
	portrait_show(p, true)
	while true do
		-- [U6 orig] 0x133A4: [5A6A] = ([5A46] == 'F' and 0 or 6) + [5A2E]; gender 0 is female
		p.avatar.image = p.montage[c.gender*6+c.portrait]
		local k = u6_menu_select(PORTRAIT_MENU_RECTS, keys)
		if k == 0 then
			c.gender = 1 - c.gender -- [U6 orig] 0x12B8F: "Male" <-> "Female"
		elseif k == 1 then
			c.portrait = (c.portrait + 1) % 6
		elseif k == 2 then
			return true
		else
			portrait_show(p, false)
			return false
		end
	end
end

-- [U6 orig] 19A0B's text 0x3E6 (0x1BA94, plan 112w) on the cleared screen: blocks 1 at (1, 72), then 0x171E1; cleared
local function game_in_progress()
	canvas_hide_all_sprites()
	local img = image_load("blocks.shp", 1)
	image_print_u6(img, "A game is already in progress.  Please run the install program to create a new character disk.", 7, 8, 303, 15, 2, 0x3e)
	local box = sprite_new(img, 1, 0x48, true)
	input_flush_keys()
	key_wait()
	box.visible = false
	canvas_update()
end

-- [U6 orig] 0x14066: the new character c into savegame\\objlist (nuvie: config/newgamedata, for SaveGame's new game).
-- false, and nothing written, when the savegame has a character already (its portrait byte 0x1C72; plan 112w)
local function new_character_write(c)
	if u6_game_in_progress() then
		return false
	end
	config_set("config/newgame", true)
	config_set("config/ultima6/new_savegame", false)

	config_set("config/newgamedata/name", c.name)
	config_set("config/newgamedata/gender", c.gender)
	config_set("config/newgamedata/portrait", c.portrait)
	config_set("config/newgamedata/str", c.str)
	config_set("config/newgamedata/dex", c.dex)
	config_set("config/newgamedata/int", c.int)
	config_set("config/newgamedata/karma", c.karma) -- [U6 orig] 0x140D3-0x140D9: [692] into objlist 0x1BF9
	-- [U6 orig] 0x140FA-0x1413B (plan 112v): 0xC02 / 0xC03, 0xE01 and 0xFF2
	config_set("config/newgamedata/exp", c.exp)
	config_set("config/newgamedata/hp", c.hp)
	config_set("config/newgamedata/level", c.level)

	-- [U6 orig] 0x1414D-0x14170: the character goes to disk at once (savegame\\objlist), not only at the first save (plan 82)
	config_write()
	return true
end

local function create_character()
	music_play("create.m")
	
	local bubbles = sprite_new(image_new(100,100, 0), 110, 30, false)
	-- [U6 orig] 0x155D2-0x155EF (plan 79): the vellum at (18, 80) in the window 0x565F (its last column cut, plan 60)
	local bg = sprite_new(image_load("vellum1.shp", 0), 0x12, 0x50, false)
	bg.clip_x = ACK_X0
	bg.clip_y = ACK_Y0
	bg.clip_w = ACK_X1 - ACK_X0 + 1
	bg.clip_h = ACK_Y1 - ACK_Y0 + 1
	local name = sprite_new(nil, 0x34, 0x78, false)
	name.text = ""
	local input = nil
	local gender = 0

	-- [U6 orig] [5A2E] = 0 at 0x155FB, kept when Abort goes back to the name
	local c = { name = "", gender = 0, portrait = 0 }
	local pictures = portrait_sprites(0x10)
	local first = true

	while true do
		mouse_cursor_visible(false) -- 0x15614

		-- [U6 orig] 0x1418A: the window x 28-292, y 87-189 filled with 0x31, then (shrunk to x 44-276, y 103-173) the
		-- prompt centred at y 103 in 0x3D; the first time ([59B8] = 0) the window fades in (0x14294), later it is
		-- copied
		image_print_u6(bg.image, "", 10, 7, 264, 102, 2, 0x3d)
		image_print_u6(bg.image, "By what name shalt thou be called?", 26, 23, 232, 8, 2, 0x3d)
		if first then
			first = false
			bg.visible = true
			canvas_set_update_interval(14)
			u6_palette_fade_in(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
			canvas_set_update_interval(25)
		end

		local named = false
		while true do
			-- [U6 orig] 0x142DB: the lines from y 119 cleared (to y 175), the name typed at (53, 119), at most 13
			image_print_u6(bg.image, "", 26, 39, 232, 56, 0, 0x3d)
			local text = u6_line_input(bg.image, 35, 39, 223, 13, true)
			if text == nil then
				break
			end
			name.text = text
			-- [U6 orig] 0x14311-0x14340: the name centred at y 119, the gender question at y 135
			image_print_u6(bg.image, text, 26, 39, 232, 8, 2, 0x3d, true)
			image_print_u6(bg.image, "And art thou Male, or Female?", 26, 55, 232, 8, 2, 0x3d)
			-- [U6 orig] 0x14343-0x14385: one letter at (157, 151) until M or F; ESC goes back to the name
			local g
			repeat
				g = u6_line_input(bg.image, 139, 71, 119, 1, false)
				if g ~= nil then
					g = string.upper(g)
				end
			until g == nil or g == "M" or g == "F"
			if g ~= nil then
				if g == "M" then
					gender = 1 --male
				else
					gender = 0 --female
				end
				named = true
				break
			end
		end
		if not named then
			-- [U6 orig] 0x15621 / 0x15646-0x156A9: cancelled: the window fades out to colour 0 and is cleared, palette 0
			-- comes back; the caller fades the menu in again
			canvas_set_update_interval(14)
			u6_palette_fade_out(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
			bg.visible = false
			name.visible = false
			bubbles.visible = false
			palette0_restore()
			canvas_set_update_interval(25)
			return false
		end

		mouse_cursor_visible(true) -- 0x15629
		-- [U6 orig] 0x12FB7(0); 0x13465 returns 0 for A / ESC and 0x15638 goes back to 0x15614: the name again, without a
		-- fade
		c.name = name.text
		c.gender = gender
		if portrait_screen(bg.image, pictures, c, PORTRAIT_MENU_KEYS) then
			break
		end
	end
	-- [U6 orig] 0x15737-0x158BD (plan 73): the screen fades out to colour 0 and is cleared, palette 4 (16 retraces), the
	-- woods drawn behind and faded in
	mouse_cursor_visible(false)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_set_palette("palettes.int", 4)
	local i
	for i = 1, 16 do
		canvas_update()
	end
	local woods_img_tbl = image_load_all("woods.shp")
	local woods = sprite_new(woods_img_tbl[0], 0, 0, true)
	local woods1 = sprite_new(woods_img_tbl[1], 0x140, 0, true)
	local scroll_img = image_load("blocks.shp", 1)
	local scroll = sprite_new(scroll_img, 1, 0xa0, false)
	u6_palette_fade_in(canvas_used_colours(), 0)
	canvas_set_update_interval(25)

	-- [U6 orig] 0x158FA-0x1596E: text 0x64 over the woods until 0x171E1 gives input
	image_print_u6(scroll_img, "\"Welcome, O Seeker!\127", 7, 14, 303, 15, 2, 0x3e) -- [U6 orig] 0x1a1ec
	scroll.visible = true
	key_wait()

	-- [U6 orig] 0x15970-0x15A68: the woods scroll left by calib(2,10) = 2 (si 0 .. 0xBF, 97 frames, 0xBF drawn too) with
	-- a retrace each frame and no box; input jumps to 0xBF
	scroll.visible = false
	local woods_step = 2 -- calib(2, 10) at the fast end
	local si = 0
	local woods_done = false
	canvas_set_update_interval(14)
	while not woods_done do
		woods_done = (si == 0xbf)
		woods.x = -si
		woods1.x = 0x140 - si
		canvas_update()
		if intro_key() ~= nil then
			si = 0xbf - woods_step
		end
		si = si + woods_step
		if si >= 0xbf then
			si = 0xbf
		end
	end
	canvas_set_update_interval(25)

	-- [U6 orig] 0x15A6B-0x15BAF: texts 0x65 and 0x66 over the scrolled woods, each until 0x171E1 gives input
	scroll_img = image_load("blocks.shp", 2)
	scroll.x = 1
	scroll.y = 0x98
	image_print_u6(scroll_img, "A lonely stroll along an unfamiliar forest path brings you upon a curious gypsy wagon, its exotic colors dappled in the summer shade.", 7, 12, 303, 23, 3, 0x3e) -- [U6 orig] 0x1a23e
	scroll.image = scroll_img
	scroll.visible = true
	key_wait()

	scroll_img = image_load("blocks.shp", 2)
	image_print_u6(scroll_img, "A woman's voice rings out with friendship, beckoning you into across the wagon's threshold and, as it happens, into another life....", 7, 12, 303, 23, 3, 0x3e) -- [U6 orig] 0x1a2a6
	scroll.image = scroll_img
	key_wait()

	-- [U6 orig] 0x15BB3-0x15C96: the woods once more without the box, then the screen fades out to colour 0 and is
	-- cleared
	scroll.visible = false
	canvas_update()
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_set_update_interval(25)
	-- [U6 orig] 0x15CBC-0x15CD0 (plan 74): palette 5, a retrace every 16 colours
	canvas_set_update_interval(14)
	canvas_set_palette("palettes.int", 5)
	for i = 1, 16 do
		canvas_update()
	end
	canvas_set_update_interval(25)
	
	g_gypsy_img_tbl = image_load_all("gypsy.shp")
	
	bg.image = g_gypsy_img_tbl[0]
	bg.x = 0
	bg.y = -20
	bg.visible = true
	
	-- [U6 orig] the scene is drawn by 0x14758 (plan 75): pool A (the arm, the vials and their liquids), the jar liquid
	-- (nuvie's until plan 76), pool B (the jar, the stream); the box is made again after them so that it is drawn on top
	g_gypsy_tbl = {}
	g_gypsy_tbl["state"] = gypsy_scene.new_state()
	g_gypsy_tbl["pool_a"] = {}
	for i = 1, 32 do
		g_gypsy_tbl["pool_a"][i] = sprite_new(nil, 0, 0, false)
	end
	-- [U6 orig] the jar window 0x5AE6: x 147-172, y 79-107 at most (plan 76)
	g_gypsy_tbl["jar_liquid"] = sprite_new(image_new(26, 29, 0xff), 147, 79, false)
	g_gypsy_tbl["pool_b"] = {}
	for i = 1, 4 do
		g_gypsy_tbl["pool_b"][i] = sprite_new(nil, 0, 0, false)
	end
	scroll.visible = false
	scroll = sprite_new(nil, 1, 0x7c, false)
	gypsy_render_rest()

	-- [U6 orig] 0x15E59-0x15E70 (plan 74): the scene (gypsy 0, the vials, the jar) fades in from colour 0, no box yet
	canvas_set_update_interval(14)
	u6_palette_fade_in(canvas_used_colours(), 0)
	canvas_set_update_interval(25)

	-- [U6 orig] 0x15EA0-0x15EC7: texts 0x67 and 0x68 (box (1, 124) picture 3), each prepared (keys emptied) and waited
	-- for by 0x14E3E(0)
	scroll.x = 1
	scroll.y = 0x7c

	local scroll_img = image_load("blocks.shp", 3)
	scroll.image = scroll_img
	image_print_u6(scroll_img, "\"At last thou hast come to fulfill thy destiny,\127 the gypsy says. She smiles, as if in great relief.\n\n\"Sit before me now, and I shall pour the light of Virtue into the shadows of thy future.\127", 7, 19, 303, 39, 3, 0x3e) -- [U6 orig] 0x1a30e
	input_flush_keys()
	scroll.visible = true
	gypsy_wait(gypsy_render_rest)

	scroll_img = image_load("blocks.shp", 3)
	scroll.image = scroll_img
	image_print_u6(scroll_img, "On a wooden table eight bottles stand, a rainbow of bubbling liquids.\n\n\"Behold the Virtues of the Avatar,\127 the woman says. \"Let us begin the casting!\127", 7, 19, 303, 39, 3, 0x3e) -- [U6 orig] 0x1a38b
	input_flush_keys()
	gypsy_wait(gypsy_render_rest)
	canvas_set_palette_entry(19, 200, 200, 200) -- fix mouse cursor
	canvas_set_palette_entry(27, 68, 68, 68) -- fix mouse cursor

	mouse_cursor_visible(true)
	local a_button = sprite_new(g_gypsy_img_tbl[7], 0x117, 0xae, true)
	local b_button = sprite_new(g_gypsy_img_tbl[8], 0x128, 0xae, true)

	g_str = 0xf
	g_dex = 0xf
	g_int = 0xf
	g_question_tbl = {0, 1, 2, 3, 4, 5, 6, 7} -- [U6 orig] 0x15D9D-0x15DB8: at each creation (plan 112w)
	

	
	shuffle_question_tbl(8)
	gypsy_ask_questions(4, scroll)

	shuffle_question_tbl(4)
	
	gypsy_ask_questions(2, scroll)
	gypsy_ask_questions(1, scroll)
	
	a_button.visible = false
	b_button.visible = false
	mouse_cursor_visible(false)
	
	scroll_img = image_load("blocks.shp", 3)
	scroll.image = scroll_img
	local path_text = lang_text("\"The path of the Avatar lies beneath thy feet, worthy {s},\127 the gypsy intones. With a mysterious smile, she passes you the flask of shimmering liquids. \"Drink of these waters and go forth among our people, who shall receive thee in joy!\127", name.text) -- (plan 137: in the language of the configuration)
	image_print_u6(scroll_img, path_text or "\"The path of the Avatar lies beneath thy feet, worthy "..name.text..",\127 the gypsy intones. With a mysterious smile, she passes you the flask of shimmering liquids. \"Drink of these waters and go forth among our people, who shall receive thee in joy!\127", 7, 16, 303, 47, 3, 0x3e, path_text and "utf8" or true) -- [U6 orig] 0x1b110
	-- [U6 orig] 0x15FC4-0x15FD3 (plan 77): text 0x85 prepared (keys emptied) and waited for by 0x14E3E(0); any key goes on
	input_flush_keys()
	gypsy_wait(gypsy_render_rest)

	-- [U6 orig] 0x15FD8-0x1603D (plan 78): the screen fades out to colour 0 and is cleared, palette 6 (16 retraces); the
	-- bubbles fill the flask window x 116-203, y 35-127 (0x143EC with the stripes' cells) under the flask (198)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_set_palette("palettes.int", 6)
	for i = 1, 16 do
		canvas_update()
	end
	bubbles.image = image_new(88, 93, 0xff)
	bubbles.x = 116
	bubbles.y = 35
	local function flask_bubbles()
		local st = g_gypsy_tbl["state"]
		local cells = {}
		local k
		for k = 0, 15 do
			cells[k + 1] = st.cells[k]
		end
		image_bubbles_u6(bubbles.image, math.random(0, 0x7fff) % 0x800, 0, cells)
	end
	flask_bubbles()
	bubbles.visible = true
	bg.image = g_gypsy_img_tbl[198]
	bg.x = 0
	bg.y = 0
	bg.visible = true

	-- [U6 orig] 0x16070-0x1608A: text 0x86 prepared (keys emptied), the flask fades in from colour 0 without the box
	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	scroll.x = 1
	scroll.y = 0x98
	image_print_u6(scroll_img, "As you drink from the flask, vertigo overwhelms you. A soothing mist obscures the gypsy's face, and you sink without fear into an untroubled sleep.", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b191
	input_flush_keys()
	u6_palette_fade_in(canvas_used_colours(), 0)
	canvas_set_update_interval(25)

	-- [U6 orig] 0x160C2-0x16130: bubbles, flask, box, until 0x171E1 gives input
	scroll.visible = true
	input = nil
	while input == nil do
		flask_bubbles()
		canvas_update()
		input = intro_key()
	end

	-- [U6 orig] 0x16132-0x161A3: once more without the box, then the screen fades out to colour 0x75
	scroll.visible = false
	flask_bubbles()
	canvas_update()
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0x75)

	-- [U6 orig] 0x162BC-0x16326 (VGA): the screen filled with 0x75, palette 6 again (16 retraces), the vision (199)
	-- drawn behind with text 0x87 prepared (keys emptied), faded in from colour 0x75
	canvas_hide_all_sprites()
	canvas_set_bg_color(0x75)
	canvas_set_palette("palettes.int", 6)
	for i = 1, 16 do
		canvas_update()
	end
	bg.image = g_gypsy_img_tbl[199]
	bg.x = 0
	bg.y = 0
	bg.visible = true
	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	image_print_u6(scroll_img, "You wake in a different time, upon another world's shore. Though the Avatar's quests bring you both triumph and tragedy, never do you stray from the path of the Eight Virtues.", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b1f9
	input_flush_keys()
	u6_palette_fade_in(canvas_used_colours(), 0x75)
	canvas_set_bg_color(0)
	canvas_set_update_interval(25)

	-- [U6 orig] 0x163D1: 0x24933(2000), a busy delay of 2000 // 55 = 36 BIOS ticks (about 1.977 s; 79 updates here)
	for i = 1, 79 do
		canvas_update()
	end

	-- [U6 orig] 0x163E9-0x1650A: each text shown, the next prepared (keys emptied), then 0x171E1 until input
	scroll.visible = true
	canvas_update()
	local next_img = image_load("blocks.shp", 2)
	image_print_u6(next_img, "The sagas of Ultima IV and Ultima V chronicle your perilous travels, and your name and your deeds are written forever among Britannia's legends....", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b261
	input_flush_keys()
	key_wait()

	scroll.image = next_img
	scroll.y = 0x98
	canvas_update()
	next_img = image_load("blocks.shp", 2)
	image_print_u6(next_img, "Finally, tempered by your struggles against the enemies of Virtue, you are proven ready to answer the epic challenge of Ultima VI!", 7, 12, 303, 23, 3, 0x3e) -- [U6 orig] 0x1b2c9
	input_flush_keys()
	key_wait()

	scroll.image = next_img
	canvas_update()
	key_wait()

	-- [U6 orig] 0x16520-0x165C3: the vision once more without the box, then the screen fades out to colour 0 and is
	-- cleared
	scroll.visible = false
	canvas_update()
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_update()
	canvas_set_update_interval(25)
	
	-- [U6 orig] 0x16620-0x1662C: experience, hp and level of a new character
	c.str, c.dex, c.int, c.karma = g_str, g_dex, g_int, g_karma
	c.exp, c.hp, c.level = 0x172, 0x5a, 3
	local written = new_character_write(c)
	
	g_gypsy_img_tbl = nil
	g_gypsy_tbl = nil
	
	if not written then -- 0x16670-0x16736 (plan 112w)
		palette0_restore() -- 0x165FE
		game_in_progress()
	end
	music_stop() -- [U6 orig] 0x16753-0x1675B: music 0 (stop) after the character is written
	return written, not written
end

-- [U6 orig] u.exe's 16-bit signed words and idiv (plan 112v)
local function u6_s16(v)
	v = v % 0x10000
	if v >= 0x8000 then
		v = v - 0x10000
	end
	return v
end
local function u6_idiv(a, b)
	local q = a / b
	if q < 0 then
		q = math.ceil(q) + 0 -- (+ 0: no "-0")
	else
		q = math.floor(q)
	end
	return q, a - q * b
end

-- [U6 orig] ds:040C, nine bytes each: Ultima IV's classes, and the one an Avatar gets
local U4_CLASSES = {[0]="Mage", "Bard", "Fighter", "Druid", "Tinker", "Paladin", "Ranger", "Shepherd", "Avatar"}

-- [U6 orig] 0x1282D: an Ultima IV strength, dexterity or intelligence for Ultima VI
local function u4_stat(n)
	if n < 10 then
		return n
	elseif n < 30 then
		return u6_idiv(n - 9, 2) + 10
	end
	return u6_idiv(n - 30, 4) + 20
end

-- [U6 orig] 0x12630 / 0x1276D: the first character of an Ultima IV party.sav (its record is at 8) or an Ultima V
-- saved.gam (at 2); bytes past a short file's end are 0 here (whatever the heap held in the original)
local function transfer_old(kind, data)
	local function byte(o)
		return string.byte(data, o + 1) or 0
	end
	local function word(o)
		return byte(o) + byte(o + 1) * 256
	end
	local function name(o)
		local t = string.sub(data, o + 1, o + 8)
		local e = string.find(t, "%z")
		if e ~= nil then
			t = string.sub(t, 1, e - 1)
		end
		return t
	end
	local o = {}
	if kind == 4 then
		o.name = name(8 + 0x14)
		o.str, o.dex, o.int = u6_s16(word(8 + 6)), u6_s16(word(8 + 8)), u6_s16(word(8 + 0xa))
		o.male = byte(8 + 0x24) == 0x0b
		-- the eight virtues' karma, 0x148 + 6 .. 0x148 + 0x14: all 0 is an Avatar
		local class = 8
		local i
		for i = 0, 7 do
			if word(0x148 + 6 + 2 * i) ~= 0 then
				class = byte(8 + 0x25)
			end
		end
		o.class = U4_CLASSES[class] or ""
		o.exp = u6_s16(word(8 + 4))
		o.level = u6_idiv(word(8 + 2), 100) -- the most hp, div (unsigned)
		o.magic = u6_s16(word(8 + 0xc))
	else
		o.name = name(2)
		o.str, o.dex, o.int = byte(2 + 0xc), byte(2 + 0xd), byte(2 + 0xe)
		o.male = byte(2 + 9) == 0x0b
		o.class = "Avatar"
		o.exp = u6_s16(word(2 + 0x14))
		o.level = byte(2 + 0x16)
		o.magic = byte(2 + 0xf)
	end
	return o
end

-- [U6 orig] 0x12863 / 0x12904: the Ultima VI character made of it
local function transfer_new(kind, o, portrait)
	local c = { name = o.name, portrait = portrait }
	if o.male then
		c.gender = 1
	else
		c.gender = 0
	end
	if kind == 4 then
		c.str, c.dex, c.int = u4_stat(o.str), u4_stat(o.dex), u4_stat(o.int)
	else
		c.str, c.dex, c.int = o.str, o.dex, o.int
	end
	c.new_exp = u6_idiv(o.exp, 10)
	c.level = 1
	local si = u6_idiv(o.exp, 1000)
	while si > 0 do
		c.level = c.level + 1
		si = math.floor(si / 2)
	end
	return c
end

-- [U6 orig] 0x12990: the old character's column (x 83, colour 2) and the new one's (x 164, colour 9) in x 83-291,
-- y 99-174
local function transfer_columns(img, o, c)
	local utf8 = true
	local function word(english) -- (plan 137: the words of the table, not the name)
		local text = lang_text(english)
		if text ~= nil then
			utf8 = "utf8"
		end
		return text or english
	end
	local function column(name, male, class, ...)
		local sex = "Female"
		if male then
			sex = "Male"
		end
		return table.concat({name, word(sex), word(class), ...}, "\n")
	end
	image_print_u6(img, "", 65, 19, 208, 75, 0, 2)
	local old = column(o.name, o.male, o.class, o.str, o.dex, o.int, o.magic, o.exp, o.level)
	local new = column(c.name, c.gender == 1, "Avatar", c.str, c.dex, c.int, c.int, c.new_exp, c.level)
	if utf8 == "utf8" then -- (the names are the bytes of a file)
		image_print_u6(img, o.name, 65, 21, 208, 7, 0, 2, true)
		image_print_u6(img, string.sub(old, string.len(o.name) + 2), 65, 29, 208, 65, 0, 2, utf8)
		image_print_u6(img, c.name, 146, 21, 127, 7, 0, 9, true)
		image_print_u6(img, string.sub(new, string.len(c.name) + 2), 146, 29, 127, 65, 0, 9, utf8)
	else
		image_print_u6(img, old, 65, 21, 208, 73, 0, 2, true)
		image_print_u6(img, new, 146, 21, 127, 73, 0, 9, true)
	end
end

-- [U6 orig] 0x12C06-0x12C61: N, S, C, A and ESC (Abort's rectangle copied) in 0x58FE..0x5936
local COMPARE_MENU_RECTS = {{0x1c, 0x5d, 0xae, 0xbd}, {0x5f, 0x98, 0xae, 0xbd}, {0x9a, 0xdb, 0xae, 0xbd},
	{0xdd, 0x124, 0xae, 0xbd}, {0xdd, 0x124, 0xae, 0xbd}}
local COMPARE_MENU_KEYS = {0x4e, 0x53, 0x43, 0x41, 0x1b} -- ds:045D "NSCA\27"

-- [U6 orig] 0x12BC2: the old and the new character side by side; true for Continue, false for Abort
local function transfer_compare(img, buttons, kind, o, c)
	mouse_cursor_visible(false)
	vellum_clear(img)
	local title = "Ultima V"
	if kind == 4 then
		title = "Ultima IV"
	end
	image_print_u6(img, title, 65, 9, 80, 7, 0, 0x3d)
	image_print_u6(img, "Ultima VI", 146, 9, 127, 7, 0, 0x3d)
	image_draw_line(img, 12, 18, 275, 18, 0x3d)
	local fields, utf8 = {"Name", "Sex", "Class", "Str", "Dex", "Int", "Magic", "Exp", "Level"}, true
	for i, english in ipairs(fields) do -- (plan 137: each in the language of the configuration)
		local text = lang_text(english)
		if text ~= nil then
			fields[i], utf8 = text, "utf8"
		end
	end
	image_print_u6(img, table.concat(fields, "\n"), 12, 21, 47, 73, 1, 0x3d, utf8)
	transfer_columns(img, o, c)
	local i
	for i = 1, #buttons do
		buttons[i].visible = true
	end
	mouse_cursor_visible(true)
	local go = nil
	while go == nil do
		local k = u6_menu_select(COMPARE_MENU_RECTS, COMPARE_MENU_KEYS)
		if k == 0 then
			-- [U6 orig] 0x12F08-0x12F3E: the new name's line cleared from x 164 (0x20E1A), a name typed there; ESC or CR
			-- alone keeps the old one
			mouse_cursor_visible(false)
			local text = u6_line_input(img, 146, 21, 127, 13, true, 0)
			if text ~= nil then
				c.name = text
			end
			transfer_columns(img, o, c)
			mouse_cursor_visible(true)
		elseif k == 1 then
			c.gender = 1 - c.gender
			transfer_columns(img, o, c)
		else
			go = (k == 2)
		end
	end
	mouse_cursor_visible(false)
	for i = 1, #buttons do
		buttons[i].visible = false
	end
	return go
end

-- [U6 orig] 0x13470: the drive screen. The buttons are DOS's drives (int 21h 0Eh), at most eleven; dosbox-x has 26.
-- Returns 4 (Ultima IV) or 5 (Ultima V) and the file, or nil: ESC, or no character found.
local TRANSFER_DRIVES = 11
local function transfer_drive(bg, drives, first)
	local img = bg.image
	local rects = {}
	local keys = {}
	local i
	for i = 1, TRANSFER_DRIVES do
		rects[i] = {31 + 17 * (i - 1), 46 + 17 * (i - 1), 0xae, 0xbd}
		keys[i] = 0x40 + i
	end
	rects[TRANSFER_DRIVES + 1] = {0xdd, 0x124, 0xae, 0xbd}
	keys[TRANSFER_DRIVES + 1] = 0x1b
	vellum_clear(img)
	image_print_u6(img, "TRANSFER A CHARACTER", 12, 9, 262, 8, 2, 0x3d)
	image_print_u6(img, "Enter the letter of the\nfloppy/hard drive containing your\nUltima V Britannia\nor Ultima IV Player disk....", 12, 41, 262, 53, 2, 0x3d)
	image_draw_line(img, 12, 18, 275, 18, 0x3d)
	for i = 1, #drives do
		drives[i].visible = true
	end
	bg.visible = true
	if first then -- [U6 orig] 0x13856: [59B8] = 0, only the first time
		canvas_set_update_interval(14)
		u6_palette_fade_in(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
		canvas_set_update_interval(25)
	end
	mouse_cursor_visible(true)
	local k = u6_menu_select(rects, keys)
	local kind, data
	if k < TRANSFER_DRIVES then
		kind, data = u6_transfer_read(string.char(keys[k + 1]))
		if kind == nil then
			-- [U6 orig] 0x13952-0x139EC: BEL, then y 100-189 cleared and the text; a key or button goes on
			if not u6_bell() then
				canvas_set_update_interval(14)
				for i = 1, 24 do
					canvas_update()
				end
				canvas_set_update_interval(25)
			end
			mouse_cursor_visible(false)
			for i = 1, #drives do
				drives[i].visible = false
			end
			image_print_u6(img, "", 12, 20, 262, 89, 2, 0x3d)
			image_print_u6(img, "No character found!  If you wish to transfer a character from a hard disk it must be saved in a subdirectory called \"\\ULTIMA\".", 12, 41, 262, 68, 2, 0x3d)
			key_wait()
		end
	end
	mouse_cursor_visible(false)
	for i = 1, #drives do
		drives[i].visible = false
	end
	return kind, data
end

-- [U6 orig] 0x13A06 (plan 112v), between the menu window's fade-out and its coming back (selected_transfer_character):
-- the drive screen, the two characters, the portrait screen; Abort goes one screen back. true when a character was made; false, true when
-- it was refused (plan 112w).
local function transfer_character()
	local bg = sprite_new(image_load("vellum1.shp", 0), 0x12, 0x50, false)
	bg.clip_x = ACK_X0
	bg.clip_y = ACK_Y0
	bg.clip_w = ACK_X1 - ACK_X0 + 1
	bg.clip_h = ACK_Y1 - ACK_Y0 + 1
	local pictures = portrait_sprites(1)
	local drives = {}
	local i
	for i = 1, TRANSFER_DRIVES do
		drives[i] = sprite_new(g_img_tbl[i + 4], 31 + 17 * (i - 1), 0xae, false)
	end
	drives[#drives + 1] = sprite_new(g_img_tbl[4], 0xdd, 0xae, false)
	local buttons = {sprite_new(g_img_tbl[2], 0x1c, 0xae, false), sprite_new(g_img_tbl[3], 0x5f, 0xae, false),
		sprite_new(g_img_tbl[0x10], 0x9a, 0xae, false), sprite_new(g_img_tbl[4], 0xdd, 0xae, false)}

	local portrait = 0 -- [5A2E], kept when Abort goes back to the drives
	local first = true
	local made = nil
	while made == nil do
		local kind, data = transfer_drive(bg, drives, first)
		first = false
		if kind == nil then
			break
		end
		local o = transfer_old(kind, data)
		local c = transfer_new(kind, o, portrait)
		while made == nil and transfer_compare(bg.image, buttons, kind, o, c) do
			mouse_cursor_visible(true)
			if portrait_screen(bg.image, pictures, c, PORTRAIT_TRANSFER_KEYS) then
				made = c
			end
			mouse_cursor_visible(false)
			portrait = c.portrait
		end
	end
	portrait_show(pictures, false)
	bg.visible = false
	if made == nil then
		return false
	end
	-- [U6 orig] 0x14066: the experience's two bytes by idiv 0x100, the hp level x 30 and at most 255
	local q, r = u6_idiv(made.new_exp, 0x100)
	made.exp = r % 0x100 + (q % 0x100) * 0x100
	made.hp = math.min(made.level * 30, 255)
	made.str, made.dex, made.int = made.str % 0x100, made.dex % 0x100, made.int % 0x100
	made.karma = g_karma -- [692]
	if new_character_write(made) then
		return true
	end
	game_in_progress() -- 0x13E05-0x13F4F: the screen cleared at once
	return false, true
end

local function ack_header(scroll_img)
	image_print(scroll_img, "Ultima VI", 7, 303, 115, 9, 0x3d)
	image_print(scroll_img, "A Lord British Production", 7, 303, 63, 17, 0x3d)
	-- [U6 orig] 0x169DA-0x16A56: the text window x 28..292 filled one line at y 106 with 0x3D (plan 51)
	image_draw_line(scroll_img, 10, 26, 274, 26, 0x3d)
end

-- [U6 orig] 0x171E1, the credits' page wait (plan 51): a left or right button held is waited out and advances
-- (before any key); a digit picks the TV program (0x17165: digit % 7) and does not advance; any other key advances
local function wait_for_ack_input()
	while true do
		canvas_update()
		if input_mouse_held() then
			-- [U6 orig] the wait draws nothing and leaves the key buffer alone (plan 72)
			canvas_hold_frame(true)
			while input_mouse_held() do
				canvas_update()
				input_pump()
			end
			canvas_hold_frame(false)
			return 1
		end
		local input = input_getch() -- getch bytes (plan 87): 0 is an extended key's first byte, no input
		if input ~= nil then
			if input >= 0x30 and input <= 0x39 then
				g_tv_cur_program = (input - 0x30) % 7 + 1
				g_tv_cur_pos = 1
			elseif input ~= 0 then
				return input
			end
		end
	end
end


local function acknowledgements()

	-- [U6 orig] the vellum at (18, 80): 0x1693C-0x16959; the text offsets below already assume it (plan 51). It is
	-- drawn into the window, so its last column (x 301) is cut (plan 60).
	local bg = sprite_new(image_load("vellum1.shp", 0), 0x12, 0x50, false)
	bg.clip_x = ACK_X0
	bg.clip_y = ACK_Y0
	bg.clip_w = ACK_X1 - ACK_X0 + 1
	bg.clip_h = ACK_Y1 - ACK_Y0 + 1
	
	ack_header(bg.image)

	image_print(bg.image, "Produced by", 7, 303, 106, 32, 0xC)
	image_print(bg.image, "Richard Garriott and Warren Spector", 7, 303, 28, 40, 0x3d)

	image_print(bg.image, "Executive Producer", 7, 303, 82, 56, 0xC)
	image_print(bg.image, "Dallas Snell", 7, 303, 106, 64, 0x3d)
	
	image_print(bg.image, "Programming", 7, 303, 104, 80, 0xC)
	image_print(bg.image, "Cheryl Chen    John Miles", 7, 303, 67, 88, 0x3d)
	image_print(bg.image, "Herman Miller    Gary Scott Smith", 7, 303, 40, 96, 0x3d)
	
	-- [U6 orig] 0x16B2F: the first page fades in over the vellum window (0x2381D) (plan 60); the later pages are copied
	-- in at once (0x16BEE)
	bg.visible = true
	canvas_set_update_interval(14)
	u6_palette_fade_in(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	canvas_set_update_interval(25)
	local input
		
	wait_for_ack_input()
		
	bg.image = image_load("vellum1.shp", 0)
	
	ack_header(bg.image)
	
	image_print(bg.image, "Writing", 7, 303, 120, 47, 0xC)
	image_print(bg.image, "Stephen Beeman    Dr. Cat    \39Manda Dee", 7, 303, 25, 55, 0x3d)
	image_print(bg.image, "Richard Garriott    Greg Malone", 7, 303, 46, 63, 0x3d)
	image_print(bg.image, "John Miles    Herman Miller", 7, 303, 61, 71, 0x3d)
	image_print(bg.image, "Todd Porter    Warren Spector", 7, 303, 50, 79, 0x3d)
							
	wait_for_ack_input()
	
	bg.image = image_load("vellum1.shp", 0)
	
	ack_header(bg.image)
	
	image_print(bg.image, "Art", 7, 303, 132, 31, 0xC)
	image_print(bg.image, "Keith Berdak    Daniel Bourbonnais", 7, 303, 37, 39, 0x3d)
	image_print(bg.image, "Jeff Dee    \39Manda Dee", 7, 303, 75, 47, 0x3d)
	image_print(bg.image, "Glen Johnson    Denis Loubet", 7, 303, 56, 55, 0x3d)
		
	image_print(bg.image, "Music", 7, 303, 126, 71, 0xC)
	image_print(bg.image, "Ken Arnold    Iolo Fitzowen", 7, 303, 61, 79, 0x3d)
	image_print(bg.image, "Herman Miller    Todd Porter", 7, 303, 56, 87, 0x3d)
	
	wait_for_ack_input()
	
	bg.image = image_load("vellum1.shp", 0)
	
	ack_header(bg.image)
		
	image_print(bg.image, "Quality Assurance", 7, 303, 87, 31, 0xC)
	image_print(bg.image, "Paul Malone    Mike Romero", 7, 303, 62, 39, 0x3d)
	image_print(bg.image, "Marc Schaefgen    John Watson", 7, 303, 49, 47, 0x3d) -- [U6 orig] ds:0F2C (0x16CE2)
	
	image_print(bg.image, "Additional Support", 7, 303, 84, 63, 0xC)
	image_print(bg.image, "Michelle Caddel    Melanie Fleming", 7, 303, 39, 71, 0x3d)
	image_print(bg.image, "Alan Gardner    Jeff Hillhouse", 7, 303, 51, 79, 0x3d)
	image_print(bg.image, "Sherry Hunter    Steve Muchow", 7, 303, 49, 87, 0x3d)
	image_print(bg.image, "Cheryl Neeld", 7, 303, 104, 95, 0x3d)
			
	wait_for_ack_input()
						
	-- [U6 orig] 0x16D9B-0x16DB0: the vellum window fades out to colour 0 and is cleared (plan 60)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	bg.visible = false
	canvas_set_update_interval(25)
	
	return true
end


-- [U6 orig] 0x1F094-0x1F125, the gargoyle intro's end (ESC or not) (plan 62): the INT 1Ch callback stops first (the
-- stars written so far stay), the screen fades out to colour 0, is cleared, palette 0 is written back (0x11309) and the
-- music stops; ds:575A = 0 then makes the menu draw itself again
local function intro_exit()
	canvas_stars_stop()
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_stars_flush()
	palette0_restore()
	canvas_set_update_interval(25)
	music_stop()
end

-- [U6 orig] 0x1C66E: 0x1F12B (-> 0x171CA) again and again until it gives nothing (digits pick the TV program, a held
-- button is waited out); true when an ESC came by (ds:58F0 stays set) (plan 62)
local function garg_key_drain()
	local esc = false
	local input = intro_key()
	while input ~= nil do
		if input == 27 then
			esc = true
		end
		input = intro_key()
	end
	return esc
end

-- [U6 orig] a key wait of the gargoyle intro (plan 62): the keys drained (0x1C66E), then 0x1F12B until input, the screen
-- untouched (the stars stay); false (after intro_exit) on ESC
local function garg_wait()
	local esc = garg_key_drain()
	local input = nil
	while input == nil do
		canvas_update()
		input = intro_key()
	end
	if input == 27 or esc then
		intro_exit()
		return false
	end
	return true
end

local function intro_wait()
	if should_exit(wait_for_input()) == true then
		intro_exit()
		return false
	end
		
	return true
end

-- [U6 orig] the crowds' approach 0x1CB8E-0x1CCD3 (plan 62): one DDA (0x236D4) takes (x1, y1, x2, y2) from
-- (-84, 0x6D, 0x140, 0xC8) to ds:40C4 (-8, 77, 182, 79), calib(1, 4) = 1 step a frame at the fast end
local GARG_CROWD_STEPS = 1

local function intro()
	local input
	local intro_img_tbl = image_load_all("intro.shp")
	
	local bg = sprite_new(intro_img_tbl[6], 0, 0, false)
	local moongate = sprite_new(intro_img_tbl[7], 0x78, 0x3a, false)
	local gargs_left = sprite_new(intro_img_tbl[3], -84, 0x6d, false)
	local gargs_right = sprite_new(intro_img_tbl[4], 0x140, 0xc8, false)
	local garg_body = sprite_new(intro_img_tbl[8], 0xd5, 0x8d, false)
	local garg_head = sprite_new(intro_img_tbl[11], 0x123, 0x9b, false)
	-- [U6 orig] the companions are drawn as pictures 0, 2, 1 (0x1E4FF-0x1E560 and later)
	local dupre = sprite_new(intro_img_tbl[0], -0x20, 0x7a, false)
	local shamino = sprite_new(intro_img_tbl[2], 0x44, 0x7a, false)
	local iolo = sprite_new(intro_img_tbl[1], 0xa8, 0xca, false)

	local avatar = sprite_new(intro_img_tbl[9], 0x31, 0x44, false)	
	local alter = sprite_new(intro_img_tbl[5], 0, 0x70, false)
	local ropes = sprite_new(intro_img_tbl[12], 0xd2, 0x84, false)
	-- [U6 orig] 0x1C55F (plan 63): nine pixels of colour 0xAD drawn after the ropes from the gate scene on (gaps C2)
	local fragment = {}
	local fragment_img = image_new(1, 1, 0xad)
	local fragment_pos = {{0x58, 0x55}, {0x57, 0x56}, {0x58, 0x56}, {0x59, 0x56}, {0x57, 0x57}, {0x58, 0x57}, {0x59, 0x57},
	                      {0x57, 0x58}, {0x58, 0x58}}
	local k
	for k = 1, 9 do
		fragment[k] = sprite_new(fragment_img, fragment_pos[k][1], fragment_pos[k][2], false)
	end

	-- [U6 orig] 0x1C87A-0x1C8EB (plan 62): palette 7 (its loader waits 16 retraces) and kept (0x11371, 16 more) on a
	-- cleared screen, the music, then the background and the altar fade in
	canvas_set_update_interval(14)
	canvas_set_palette("palettes.int", 7)
	local i
	for i = 1, 32 do
		canvas_update()
	end
	music_play("intro.m")
	bg.visible = true
	alter.visible = true
	u6_palette_fade_in(canvas_used_colours(), 0)
	canvas_set_update_interval(25)

	-- [U6 orig] 0x1C929-0x1CAE1: the stars shuffled, the first group written white, the callback 0x1C1E2 started
	canvas_stars_start("starpos.dat", 0xc1)

	local scroll_img = image_load("blocks.shp", 2)
	local scroll = sprite_new(scroll_img, 1, 0x98, false)
	-- the dissolves' cover, the last sprite (plan 64)
	local cover = sprite_new(nil, 0, 0, false)
	
	image_print_u6(scroll_img, "Dazed, you emerge from the portal to find yourself standing on a desolate plain. Nearby rests a massive rune-struck altar, shrouded in moonlit fog.", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b324
	input_flush_keys()

	-- [U6 orig] 0x1CAF4: 0x1C53A(10), a delay of 10 units (0x199C4) broken by a key; its length on a fast machine is not
	-- known statically: one update here (plan 62)
	canvas_update()
	input = intro_key()
	if input == 27 then
		intro_exit()
		return
	end

	-- [U6 orig] 0x1CB0B-0x1CB40: text 0xC8 copied to the screen, then the key wait
	scroll.visible = true
	canvas_stars_flush()
	if garg_wait() == false then return end
	
	-- [U6 orig] 0x1CB43-0x1CB8B: text 0xC9
	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	image_print_u6(scroll_img, "At first the plain is still. Then a hundred voices raise a slow, deathlike song, drawing closer and closer with each passing moment. You are seized by an urge to run...", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b38c
	input_flush_keys()
	canvas_stars_flush()
	if garg_wait() == false then return end

	-- [U6 orig] 0x1CB8E-0x1CCD3: the crowds' approach; a key takes the DDA to its end in that frame
	scroll.visible = false
	local esc = garg_key_drain()
	gargs_left.visible = true
	gargs_right.visible = true
	local crowd = {-84, 0x6d, 0x140, 0xc8}
	local st = u6_dda_new(crowd, {-8, 77, 182, 79})
	local done = false
	while true do
		input = intro_key()
		if input ~= nil then
			if input == 27 then
				esc = true
			end
			while u6_dda_step(st) do
			end
			done = true
		end
		if esc then
			intro_exit()
			return
		end
		if not done then
			for i = 1, GARG_CROWD_STEPS do
				if u6_dda_step(st) == false then
					done = true
					break
				end
			end
		end
		gargs_left.x = st.cur[1]
		gargs_left.y = st.cur[2]
		gargs_right.x = st.cur[3]
		gargs_right.y = st.cur[4]
		canvas_stars_flush()
		canvas_update()
		if done then
			break
		end
	end

	-- [U6 orig] 0x1CCD6-0x1CE52: text 0xCA shown at once; 0xCB and 0xCC are each drawn behind the screen and shown when
	-- the key that ends the wait before them comes (the crowds at (-8, 0x4D) and (0xB6, 0x4F): 0x1C170(0, 0, 0))
	scroll_img = image_load("blocks.shp", 0)
	scroll.image = scroll_img
	scroll.x = 0x21
	scroll.y = 0x9d
	scroll.visible = true
	image_print_u6(scroll_img, "...but you have no place to go.", 7, 8, 234, 7, 2, 0x3e) -- [U6 orig] 0x1b401
	input_flush_keys()
	canvas_stars_flush()
	if garg_wait() == false then return end
	
	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0x98
	image_print_u6(scroll_img, "Before you can offer a protest to the creatures who surround you, scaly claws grasp your body.", 7, 12, 303, 23, 3, 0x3e) -- [U6 orig] 0x1b453
	input_flush_keys()
	canvas_stars_flush()
	if garg_wait() == false then return end

	scroll_img = image_load("blocks.shp", 1)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0xa0
	image_print_u6(scroll_img, "With unearthly strength, the monsters bind you to the altar stone!", 7, 10, 303, 15, 2, 0x3e) -- [U6 orig] 0x1b4ae
	input_flush_keys()
	avatar.visible = true
	ropes.visible = true
	canvas_stars_flush()
	if garg_wait() == false then return end
	
	-- [U6 orig] 0x1CE52-0x1D004 (plan 63): text 0xCD prepared, the winged priest (body 8, head 0xB) rises from y 0x8D to
	-- 0x1E by calib(2,5) = 2 while its x offset comes down from 0x46 by 2; at y <= 0x3C with the offset not yet 0 it
	-- jitters by rand%8 - 3. The crowds kneel (y + 4). No text box. A key jumps to y 0x1E keeping the offset.
	local sway = {d1 = 0, d2 = 0, dir1 = 1, dir2 = 1}
	-- lim: the value that turns a crowd back (3; 4 from the priest's fall on, 0x1E342)
	local function sway_step(lim)
		lim = lim or 3
		if math.random(0, 2) ~= 0 then
			sway.d1 = sway.d1 + sway.dir1
		end
		if math.abs(sway.d1) == lim then
			sway.dir1 = -sway.dir1
			sway.d1 = sway.d1 + sway.dir1
		end
		if math.random(0, 2) ~= 0 then
			sway.d2 = sway.d2 + sway.dir2
		end
		if math.abs(sway.d2) == lim then
			sway.dir2 = -sway.dir2
			sway.d2 = sway.d2 + sway.dir2
		end
	end
	-- 0x1C170(d1, d2, dy), dy 4 unless given
	local function crowds_at(d1, d2, dy)
		dy = dy or 4
		gargs_left.x = -8 + d1
		gargs_left.y = 0x4d + dy
		gargs_right.x = 0xb6 + d2
		gargs_right.y = 0x4f + dy
	end

	scroll.visible = false
	scroll_img = image_load("blocks.shp", 1)
	image_print_u6(scroll_img, "Kneeling, the hordes sway and chant as a stately winged nightmare steps forward.", 7, 10, 303, 15, 2, 0x3e) -- [U6 orig] 0x1b500
	input_flush_keys()
	esc = garg_key_drain()
	crowds_at(0, 0)
	garg_body.visible = true
	garg_head.visible = true
	local step = 2 -- calib(2, 5) at the fast end
	local xoff = 0x46
	local si = 0x8d
	while true do
		local jitter = math.random(0, 7) + xoff - 3
		local xd = xoff
		if si <= 0x3c and xoff ~= 0 then
			xd = jitter
		end
		garg_body.x = xd + 0x90
		garg_body.y = si
		garg_head.x = xd + 0xde
		garg_head.y = si + 0xe
		canvas_stars_flush()
		canvas_update()
		local last = (si == 0x1e)
		if xoff ~= 0 then
			xoff = xoff - step
			if xoff < 0 then
				xoff = 0
			end
		end
		input = intro_key()
		if input == 27 then
			esc = true
		end
		if esc then
			intro_exit()
			return
		end
		if last then
			break
		end
		if input ~= nil then
			si = step + 0x1e
		end
		si = si - step
		if si <= 0x1e then
			si = 0x1e
		end
	end

	-- [U6 orig] 0x1D007-0x1D45E: texts 0xCD, 0xCE, 0xCF over the swaying crowds (each one left/right by 1 with 2/3 odds,
	-- turning back at 3: -2..2), the priest at (0x90, 0x1E)/(0xDE, 0x2C); a frame is drawn, then the sway moves, then a
	-- key ends the wait (ESC, also one met while draining, is handled after it)
	garg_body.x = 0x90
	garg_body.y = 0x1e
	garg_head.x = 0xde
	garg_head.y = 0x2c
	-- rage (0xD6 on): the crowds at dy 6 - rand%4 each frame and the sway turning back at 4
	local function sway_wait(rage)
		local esc_drained = garg_key_drain()
		local key = nil
		while key == nil do
			if rage then
				crowds_at(sway.d1, sway.d2, 6 - math.random(0, 3))
			else
				crowds_at(sway.d1, sway.d2)
			end
			canvas_stars_flush()
			canvas_update()
			if rage then
				sway_step(4)
			else
				sway_step()
			end
			key = intro_key()
		end
		if key == 27 or esc_drained then
			intro_exit()
			return false
		end
		return true
	end

	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0xa0
	scroll.visible = true
	if sway_wait() == false then return end

	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0x98
	image_print_u6(scroll_img, "The leader unwraps a velvet covered, brass-bound book and recites from it in a formal, stilted tongue.", 7, 12, 303, 23, 3, 0x3e) -- [U6 orig] 0x1b55b
	input_flush_keys()
	if sway_wait() == false then return end

	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	image_print_u6(scroll_img, "Shouts and jeers explode from the masses as the priest slams shut the book. In his hand a malignant dagger drips with moonlight.", 7, 12, 303, 23, 3, 0x3e) -- [U6 orig] 0x1b5b6
	input_flush_keys()
	if sway_wait() == false then return end

	-- [U6 orig] 0x1D460-0x1D64E: text 0xD0; the gate (7) rises behind the crowds from y 0x86 to 0x3A by calib(2,5) = 2
	-- (39 frames, 0x3A drawn too) with the sway going on and the fragment (0x1C55F) shown; a key jumps to 0x3A
	scroll_img = image_load("blocks.shp", 1)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0xa0
	image_print_u6(scroll_img, "You close your eyes. A dying scream, certainly your own, curdles the air.", 7, 10, 303, 15, 2, 0x3e) -- [U6 orig] 0x1b61e
	input_flush_keys()
	esc = garg_key_drain()
	moongate.visible = true
	for k = 1, 9 do
		fragment[k].visible = true
	end
	si = 0x86
	while true do
		moongate.y = si
		crowds_at(sway.d1, sway.d2)
		canvas_stars_flush()
		canvas_update()
		local last = (si == 0x3a)
		sway_step()
		input = intro_key()
		if input == 27 then
			esc = true
		end
		if esc then
			intro_exit()
			return
		end
		if last then
			break
		end
		if input ~= nil then
			si = step + 0x3a
		end
		si = si - step
		if si <= 0x3a then
			si = 0x3a
		end
	end

	-- [U6 orig] 0x1D651-0x1D777: the last frame stays (the sprites where they were drawn) until a key, then the scene is
	-- drawn again without the text, the crowds where the sway has moved them
	input = nil
	while input == nil do
		canvas_update()
		input = intro_key()
	end
	if input == 27 then
		intro_exit()
		return
	end
	scroll.visible = false
	crowds_at(sway.d1, sway.d2)
	canvas_stars_flush()
	canvas_update()

	-- [U6 orig] 0x1D77C-0x1D8CA (plan 64): the back buffer cleared and dissolved over the screen (0x23F2C, n 0: one
	-- retrace), the screen goes black
	local scene_sprites = {bg, moongate, gargs_left, gargs_right, garg_body, garg_head, avatar, alter, ropes}
	local shown = canvas_snapshot()
	canvas_stars_flush()
	cover.image = shown
	cover.visible = true
	canvas_set_update_interval(14)
	u6_dissolve(shown, image_new(320, 200, 0), 320, 200, 0)
	local k2
	for k2 = 1, #scene_sprites do
		scene_sprites[k2].visible = false
	end
	for k2 = 1, 9 do
		fragment[k2].visible = false
	end
	cover.visible = false
	canvas_set_update_interval(25)

	-- [U6 orig] 0x1D8D2-0x1DB82: four pages, each faded in on the black screen, waited for, faded out, cleared, and the
	-- palette kept at the start (7) written back with a retrace every 16 colours (0x1133D)
	-- [U6 orig] 0x1B679, 0x1B6CB, 0x1B71D, 0x1B76F: centred (align 2) in the window at (8, 94), xmax 303, ymax 7
	local pages = {
		"Catcalls, the dagger, a scream, Death....",
		"Pandemonium. Shrieks of rage, of terror.",
		"From the inevitable, an impossibility emerges.",
		"You are still alive.",
	}
	scroll.x = 0x1
	scroll.y = 0x50
	for k2 = 1, 4 do
		scroll_img = image_load("blocks.shp", 1)
		scroll.image = scroll_img
		image_print_u6(scroll_img, pages[k2], 7, 14, 303, 7, 2, 0x3e)
		input_flush_keys()
		scroll.visible = true
		canvas_stars_flush()
		canvas_set_update_interval(14)
		u6_palette_fade_in(canvas_used_colours(), 0)
		canvas_set_update_interval(25)
		if garg_wait() == false then return end
		canvas_set_update_interval(14)
		u6_palette_fade_out(canvas_used_colours(), 0)
		scroll.visible = false
		canvas_set_palette("palettes.int", 7)
		for i = 1, 16 do
			canvas_update()
		end
		canvas_set_update_interval(25)
	end

	-- [U6 orig] 0x1DB87-0x1DD62: the scene drawn again behind the black screen (the gate at 0x3A, the crowds without sway
	-- at (-8, 0x51)/(0xB6, 0x53), the priest, the fragment, no text) and dissolved in (n 0)
	moongate.y = 0x3a
	gargs_left.x = -8
	gargs_left.y = 0x51
	gargs_right.x = 0xb6
	gargs_right.y = 0x53
	for k2 = 1, #scene_sprites do
		scene_sprites[k2].visible = true
	end
	for k2 = 1, 9 do
		fragment[k2].visible = true
	end
	canvas_stars_flush()
	local scene = canvas_snapshot()
	local black = image_new(320, 200, 0)
	cover.image = black
	cover.visible = true
	canvas_set_update_interval(14)
	u6_dissolve(black, scene, 320, 200, 0)
	cover.visible = false
	canvas_stars_flush()
	canvas_set_update_interval(25)

	-- [U6 orig] 0x1DD6B-0x1DF05 (plan 65): the keys drained, then calib(15,40)/2 = 7 frames (the fast end) of the scene
	-- with the swaying crowds, head 0xB and the fragment; the sway moves after each frame. A key ends them without the
	-- ESC check (ds:58F0 stays set and is handled after text 0xD5); with no key a set ESC ends the intro.
	esc = garg_key_drain()
	local crossbow = 15 -- calib(15, 40) at the fast end ([bp-0x16])
	for k2 = 1, math.floor(crossbow / 2) do
		crowds_at(sway.d1, sway.d2)
		canvas_stars_flush()
		canvas_update()
		sway_step()
		input = intro_key()
		if input ~= nil then
			if input == 27 then
				esc = true
			end
			break
		end
		if esc then
			intro_exit()
			return
		end
	end

	-- [U6 orig] 0x1DF08-0x1E032: head 0xA (the bolt), the crowds drawn without sway (the sway kept), the fragment; the
	-- screen copied calib(15,40)/2 + 1 = 8 times (no wait between, here one update each); no key is read
	garg_head.image = intro_img_tbl[10]
	crowds_at(0, 0)
	for k2 = 1, math.floor(crossbow / 2) + 1 do
		canvas_stars_flush()
		canvas_update()
	end

	-- [U6 orig] 0x1E034-0x1E1CA: text 0xD5 prepared (box (1, 0x98) picture 2), the keys drained, then the swaying scene
	-- with head 0xA and the box, no fragment, until a key; a set ESC (also an earlier one) ends the intro then
	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0x98
	image_print_u6(scroll_img, "Silent red light fills the darkness. There is the wooden clack of a crossbow, and a violet- fletched rose blooms in the priest's barren forehead.", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b7c1
	input_flush_keys()
	for k2 = 1, 9 do
		fragment[k2].visible = false
	end
	scroll.visible = true
	if sway_wait() == false then return end
	if esc then
		intro_exit()
		return
	end

	scroll.visible = false

	-- [U6 orig] 0x1E1CB-0x1E3D4 (plan 66): the keys drained, then the priest's body (8) and head (0xA) fall from y 0x1E
	-- to 0x8D by calib(4,10) = 4 (29 frames, 0x8D drawn too), drifting by rand%9 - 3 a frame; the crowds rage (dy 6 -
	-- rand%4, sway turning back at 4). A key jumps to 0x8D; ESC (also one met while draining) ends the intro after
	-- the frame.
	esc = garg_key_drain()
	local fall_step = 4 -- calib(4, 10) at the fast end
	local fx = 0
	local fy = 0x1e
	local fall_done = false
	while not fall_done do
		fall_done = (fy == 0x8d)
		fx = fx + math.random(0, 8) - 3
		crowds_at(sway.d1, sway.d2, 6 - math.random(0, 3))
		garg_body.x = fx + 0x90
		garg_body.y = fy
		garg_head.x = fx + 0xde
		garg_head.y = fy + 0xe
		canvas_stars_flush()
		canvas_update()
		sway_step(4)
		input = intro_key()
		if input ~= nil then
			fy = 0x8d - fall_step
			if input == 27 then
				esc = true
			end
		end
		if esc then
			intro_exit()
			return
		end
		fy = fy + fall_step
		if fy >= 0x8d then
			fy = 0x8d
		end
	end

	-- [U6 orig] 0x1E3D5-0x1E639 (plan 67): the keys drained; one DDA (0x236D4) takes the companions (pictures 0, 2, 1)
	-- from (-32, 0x7A), (0x44, 0x7A), (0xA8, 0xCA) to (0x63, 0x28), (0xB7, 0x35), (0xF0, 0x3E), calib(3,9) = 3 steps a
	-- frame (47 frames); the priest is no longer drawn, the crowds rage. A key takes the DDA to its end in that frame;
	-- ESC (also one met while draining) ends the intro before the frame is drawn.
	esc = garg_key_drain()
	local comp = {-0x20, 0x7a, 0x44, 0x7a, 0xa8, 0xca}
	local cst = u6_dda_new(comp, {0x63, 0x28, 0xb7, 0x35, 0xf0, 0x3e})
	local comp_step = 3 -- calib(3, 9) at the fast end
	local comp_done = false
	while true do
		input = intro_key()
		if input ~= nil then
			if input == 27 then
				esc = true
			end
			while u6_dda_step(cst) do
			end
			comp_done = true
		end
		if esc then
			intro_exit()
			return
		end
		local n = 0
		while n < comp_step and not comp_done do
			if u6_dda_step(cst) == false then
				comp_done = true
			end
			n = n + 1
		end
		garg_body.visible = false
		garg_head.visible = false
		crowds_at(sway.d1, sway.d2, 6 - math.random(0, 3))
		dupre.x = cst.cur[1]
		dupre.y = cst.cur[2]
		shamino.x = cst.cur[3]
		shamino.y = cst.cur[4]
		iolo.x = cst.cur[5]
		iolo.y = cst.cur[6]
		dupre.visible = true
		shamino.visible = true
		iolo.visible = true
		canvas_stars_flush()
		canvas_update()
		sway_step(4)
		if comp_done then
			break
		end
	end

	-- [U6 orig] 0x1E63C-0x1E803: text 0xD6 prepared (box (1, 0x98) picture 2), the keys drained, then the raging scene
	-- with the companions at their ends, the ropes and the box until a key (ESC handled after it)
	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0x98
	image_print_u6(scroll_img, "Friendly faces vault from a newborn moongate, while a rain of quarrels holds the furious mob at bay. The knight Dupre's sword flashes twice in the darkness, slicing away your bonds!", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b829
	input_flush_keys()
	scroll.visible = true
	if sway_wait(true) == false then return end

	-- [U6 orig] 0x1E804-0x1EA48 (plan 68): the keys drained; a second DDA takes the companions and the avatar (9) from
	-- (0x63, 0x28), (0xB7, 0x35), (0xF0, 0x3E), (0x31, 0x44) to (0x12, 0x8E), (0x12, 0x8E), (0x76, 0x7A), (0x31, 0x8A)
	-- with the step kept from 0x1E42D (3: 56 frames); no ropes, no box. Keys and ESC as in the first DDA.
	esc = garg_key_drain()
	local cst2 = u6_dda_new({0x63, 0x28, 0xb7, 0x35, 0xf0, 0x3e, 0x31, 0x44}, {0x12, 0x8e, 0x12, 0x8e, 0x76, 0x7a, 0x31, 0x8a})
	local esc_done = false
	while true do
		input = intro_key()
		if input ~= nil then
			if input == 27 then
				esc = true
			end
			while u6_dda_step(cst2) do
			end
			esc_done = true
		end
		if esc then
			intro_exit()
			return
		end
		local n = 0
		while n < comp_step and not esc_done do
			if u6_dda_step(cst2) == false then
				esc_done = true
			end
			n = n + 1
		end
		scroll.visible = false
		ropes.visible = false
		crowds_at(sway.d1, sway.d2, 6 - math.random(0, 3))
		dupre.x = cst2.cur[1]
		dupre.y = cst2.cur[2]
		shamino.x = cst2.cur[3]
		shamino.y = cst2.cur[4]
		iolo.x = cst2.cur[5]
		iolo.y = cst2.cur[6]
		avatar.x = cst2.cur[7]
		avatar.y = cst2.cur[8]
		canvas_stars_flush()
		canvas_update()
		sway_step(4)
		if esc_done then
			break
		end
	end

	-- [U6 orig] 0x1EA4B-0x1EC6A: texts 0xD7 and 0xD8 (box (1, 0x98) picture 2), each over the raging scene without the
	-- companions and the avatar (gate, crowds, altar, box) until a key (ESC handled after it)
	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	image_print_u6(scroll_img, "\"Quickly, old friend! To the gate!\127 Accompanied by the swordsman Shamino and a grinning, crossbow-wielding Iolo the Bard, Dupre thrusts a spare sword into your hand.", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b89e
	input_flush_keys()
	dupre.visible = false
	shamino.visible = false
	iolo.visible = false
	avatar.visible = false
	scroll.visible = true
	if sway_wait(true) == false then return end

	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	image_print_u6(scroll_img, "Snatching the fallen priest's book, Iolo dives into the redness with Shamino at his heels. The howling throng surges forward, all of one terrible mind.", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1b917
	input_flush_keys()
	if sway_wait(true) == false then return end

	-- [U6 orig] 0x1EC6B-0x1EDD0 (plan 69): text 0xD9 (box (1, 0xA0) picture 1), the keys drained, then the gate sinks
	-- from y 0x3A to 0x86 by calib(1,3) = 1 (77 frames, 0x86 drawn too) behind the raging crowds; a key jumps to 0x86,
	-- ESC (also one met while draining) ends the intro after the frame
	scroll_img = image_load("blocks.shp", 1)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0xa0
	image_print_u6(scroll_img, "The gate wanes rapidly as you and Dupre charge through...", 7, 10, 303, 15, 2, 0x3e) -- [U6 orig] 0x1b97f
	input_flush_keys()
	scroll.visible = true
	esc = garg_key_drain()
	local gate_step = 1 -- calib(1, 3) at the fast end
	local gy = 0x3a
	local gate_done = false
	while not gate_done do
		gate_done = (gy == 0x86)
		moongate.y = gy
		crowds_at(sway.d1, sway.d2, 6 - math.random(0, 3))
		canvas_stars_flush()
		canvas_update()
		sway_step(4)
		input = intro_key()
		if input ~= nil then
			gy = 0x86 - gate_step
			if input == 27 then
				esc = true
			end
		end
		if esc then
			intro_exit()
			return
		end
		gy = gy + gate_step
		if gy >= 0x86 then
			gy = 0x86
		end
	end

	-- [U6 orig] 0x1EDD3-0x1EFA8: texts 0xDA (box (0x21, 0x9D) picture 0) and 0xDB (box (1, 0x98) picture 2), each over
	-- the raging crowds and the altar without the gate until a key (ESC handled after it)
	scroll_img = image_load("blocks.shp", 0)
	scroll.image = scroll_img
	scroll.x = 0x21
	scroll.y = 0x9d
	image_print_u6(scroll_img, "...but not rapidly enough.", 8, 8, 234, 7, 2, 0x3e) -- [U6 orig] 0x1b9cd
	input_flush_keys()
	moongate.visible = false
	if sway_wait(true) == false then return end

	scroll_img = image_load("blocks.shp", 2)
	scroll.image = scroll_img
	scroll.x = 0x1
	scroll.y = 0x98
	image_print_u6(scroll_img, "From the mob's vanguard, three of the abominations scramble toward the gate. Driven by fury, the creatures hurl their bodies into the portal's last handspan of light!", 7, 8, 303, 31, 3, 0x3e) -- [U6 orig] 0x1ba1f
	input_flush_keys()
	if sway_wait(true) == false then return end

	-- [U6 orig] 0x1EFA9-0x1F093: the keys drained, then calib(15,40)/2 = 7 frames of the raging crowds and the altar
	-- without the box; any key (or a set ESC) ends them at once, then the intro's end (0x1F094)
	esc = garg_key_drain()
	scroll.visible = false
	for k2 = 1, math.floor(crossbow / 2) do
		crowds_at(sway.d1, sway.d2, 6 - math.random(0, 3))
		canvas_stars_flush()
		canvas_update()
		sway_step(4)
		input = intro_key()
		if input ~= nil or esc then
			break
		end
	end

	intro_exit()
end

g_menu_pal =
{
	{232,96,0},
	{236,128,0},
	{244,164,0},
	{248,200,0},
	{252,252,84},
	{248,200,0},
	{244,164,0},
	{236,128,0},
	{232,96,0}
}

g_menu_pal_idx = { 14, 33, 34, 35, 36 }

-- [U6 orig] ds:01A8, the song the music routine 0x1259A last started; the menu starts ultima.m on entry only when
-- another one is on (0x114F9-0x11509, plan 85). nil after a stop.
local g_menu_song = nil
local function menu_music(name)
	music_play(name)
	g_menu_song = name
end

local function main_menu_set_pal(idx)
	local i
	
	for i = 1,5,1 do
		local colour = g_menu_pal[5+(i-1)-idx]
		canvas_set_palette_entry(g_menu_pal_idx[i], colour[1], colour[2], colour[3])
	end
end

-- [U6 orig] the main menu drawing 0x1150B-0x11835, done whenever ds:575A is 0 (plan 59): palette 0 written with a
-- retrace every 16 colours (0x11309); the title (titles 0 at (0x13, 0)) fades in over its window rows 0-0x3F
-- (0x2381D); the subtitle (titles 1 at (0x3B, 0x2F)) dissolves in over its 206x29 window (0x23F2C, n 10); the menu
-- (mainmenu 0 at (0x31, 0x53)) fades in over its window (0x31, 0x53)-(0x12B, 0xC4). Retrace timing throughout.
local function main_menu_draw()
	canvas_hide_all_sprites()
	canvas_set_update_interval(14)
	canvas_set_palette("palettes.int", 0)
	local i
	for i = 1, 16 do
		canvas_update()
	end

	g_menu["title"].visible = true
	canvas_set_opacity(0xff)
	u6_palette_fade_in(canvas_used_colours(0, 0, 319, 0x3f), 0)

	local before = canvas_snapshot()
	g_menu["subtitle"].visible = true
	local after = canvas_snapshot()
	local cover = g_menu["dissolve"]
	cover.image = before
	cover.visible = true
	u6_dissolve(before, after, 206, 29, 10, 0x3b, 0x2f)
	cover.visible = false

	g_menu["menu"].opacity = 0xff
	g_menu["menu"].visible = true
	u6_palette_fade_in(canvas_used_colours(0x31, 0x53, 0x12b, 0xc4), 0)
	canvas_set_update_interval(25)
end

local function main_menu_load()
	menu_music("ultima.m")
	g_menu = {}

	local title_img_tbl = image_load_all("titles.shp")
	g_menu["title"] = sprite_new(title_img_tbl[0], 0x13, 0, false)
	g_menu["subtitle"] = sprite_new(title_img_tbl[1], 0x3b, 0x2f, false)

	g_menu["menu"] = sprite_new(image_load("mainmenu.shp", 0), 0x31, 0x53, false)
	-- the subtitle dissolve's cover, the last sprite so that it is drawn over the menu ones (plan 59)
	g_menu["dissolve"] = sprite_new(nil, 0, 0, false)

	main_menu_draw()
	mouse_cursor_visible(true)
end

	g_menu_idx = 0

-- [U6 orig] u.exe ds:0194: set once the Introduction was chosen from the menu (0x122EB); a new character that was
-- created before that sees it first (0x12319)
local g_intro_seen = false

local function selected_intro()
	mouse_cursor_visible(false)
	main_menu_set_pal(0)
	-- [U6 orig] 0x1C6D4: the menu screen fades out to colour 0 and is cleared (plan 62)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_set_update_interval(25)
	intro()
	g_intro_seen = true
	menu_music("ultima.m")
	g_menu_idx = 0 -- [U6 orig] back in the menu at the first item (0x118C0; main_menu re-checks the item under the cursor, plan 85)
	-- [U6 orig] the Introduction's end sets ds:575A to 0 (0x1F118): the whole menu is drawn again (plan 59)
	main_menu_draw()
	main_menu_set_pal(g_menu_idx)
	mouse_cursor_visible(true)
end

-- [U6 orig] ds:575A = 0 after a refused character (plan 112w): the menu from its beginning, music 1 first (0x11500)
local function main_menu_again()
	menu_music("ultima.m")
	g_menu_idx = 0
	main_menu_draw()
	main_menu_set_pal(g_menu_idx)
end

-- [U6 orig] 0x1557E-0x155CD around the character creation (plan 79): the menu under the vellum window fades out to
-- colour 0, the window is cleared and palette 0 written back (0x11309); after a cancel (0x15646-0x15734) the creation
-- fades out the same way and the kept menu fades back in, then music 0 (ultima.m)
local function selected_create_character()
	main_menu_set_pal(1)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	g_menu["menu"].visible = false
	palette0_restore()
	canvas_set_update_interval(25)
	local made, refused = create_character()
	if made then
		return true
	end
	if refused then
		main_menu_again()
		return false
	end
	canvas_set_update_interval(14)
	g_menu["menu"].opacity = 0xff
	g_menu["menu"].visible = true
	u6_palette_fade_in(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	canvas_set_update_interval(25)
	g_menu_idx=0
	main_menu_set_pal(g_menu_idx)
	menu_music("ultima.m")
	return false
end

-- [U6 orig] the whole screen fades to colour 0 and is cleared: the Introduction's start (0x1C6D4) and Journey Onward
-- (0x16E53)
local function u6_screen_fade_out()
	mouse_cursor_visible(false)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(), 0)
	canvas_hide_all_sprites()
	canvas_set_update_interval(25)
end

-- [U6 orig] 0x122C0's Transfer a Character (0x1232C, plan 112v): both ways out clear the window at once (0x13F9A, no
-- fade), write palette 0 back and fade the kept menu in; an accepted character then sees the Introduction first unless
-- it was seen (0x1234E; it starts with the whole screen fading out, 0x1C6D4), and Journey Onward fades the screen out too
-- (0x16E53)
local function selected_transfer_character()
	music_play("create.m") -- 0x13A0D: music 4, before the fade
	main_menu_set_pal(2)
	mouse_cursor_visible(false)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	g_menu["menu"].visible = false
	palette0_restore()
	canvas_set_update_interval(25)
	local accepted, refused = transfer_character()
	if refused then
		music_stop() -- 0x14055
		main_menu_again()
		return false
	end
	canvas_set_update_interval(14)
	palette0_restore()
	g_menu["menu"].opacity = 0xff
	g_menu["menu"].visible = true
	u6_palette_fade_in(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	canvas_set_update_interval(25)
	g_menu_idx = 0
	main_menu_set_pal(g_menu_idx)
	music_stop() -- [U6 orig] 0x14055: music 0
	g_menu_song = nil
	if not accepted then
		return false
	end
	u6_screen_fade_out()
	if g_intro_seen == false then
		intro()
	end
	return true
end

-- [U6 orig] 0x16766-0x16DF8 around the credits (plan 60): the menu under the vellum window fades out to colour 0
-- (0x1690E), the window is cleared and palette 0 restored (0x1692A); after the credits the window fades out and is
-- cleared again, palette 0 is restored (0x16DB7) and the kept menu fades back in (0x16DCB). ds:575A stays 1: the menu
-- is not drawn again.
local function selected_acknowledgments()
	main_menu_set_pal(3)
	canvas_set_update_interval(14)
	u6_palette_fade_out(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	g_menu["menu"].visible = false
	palette0_restore()
	canvas_set_update_interval(25)

	acknowledgements()

	canvas_set_update_interval(14)
	palette0_restore()
	g_menu["menu"].opacity = 0xff
	g_menu["menu"].visible = true
	u6_palette_fade_in(canvas_used_colours(ACK_X0, ACK_Y0, ACK_X1, ACK_Y1), 0)
	canvas_set_update_interval(25)
	g_menu_idx=0
	main_menu_set_pal(g_menu_idx)
end

-- [U6 orig] u.exe 0x113A5: the item rectangles (0x1185C-0x118BB), tested inclusively (0x234E7)
local function main_menu_item_at(x, y)
	if x < 58 or x > 262 then
		return nil
	end
	if y >= 87 and y <= 107 then
		return 0
	elseif y >= 108 and y <= 127 then
		return 1
	elseif y >= 128 and y <= 148 then
		return 2
	elseif y >= 149 and y <= 168 then
		return 3
	elseif y >= 169 and y <= 193 then
		return 4
	end
	return nil
end

-- [U6 orig] u.exe 0x113A5 (plan 85). Entry (0x114F9-0x118D5): ultima.m unless it is on, the cursor shown, item 0, not
-- over an item, the last mouse position taken as (x + 1, y) so that the first pass looks at the item under the cursor.
-- Each pass (0x118D8-0x11CA9): the mouse read once; the highlight of the current item written (VGA); if the mouse
-- moved, the item under it becomes current and "over" tells whether it is on one; one getch byte (input_getch): a 0
-- is followed at once by its scan code (Up / Left 0x48 / 0x4B and Down / Right 0x4D / 0x50 move without wrapping,
-- not upper-cased), else upper-cased (0x2240F): CR takes the current item, Ctrl-Q (0x11) quits, I C T A J take their
-- item (highlight written at once), '1'-'9', '0', '-', '=' play songs 1-12; then a left / right button held (as read
-- at the start of the pass) while over an item takes the current item. Taking an item other than the credits stops
-- the music (0x11CCD-0x11CDA). The caller calls the menu again after each sub-screen (0x122C7-0x12376).
local function main_menu()
	g_menu["title"].visible = true
	g_menu["subtitle"].visible = true
	g_menu["menu"].visible = true

	local song_names = {
		"ultima.m",
		"bootup.m",
		"intro.m",
		"create.m",
		"forest.m",
		"hornpipe.m",
		"engage.m",
		"stones.m",
		"dungeon.m",
		"brit.m",
		"gargoyle.m",
		"end.m"
	}
	local letter_items = { [0x49] = 0, [0x43] = 1, [0x54] = 2, [0x41] = 3, [0x4a] = 4 }
	local over, last_x, last_y

	local function menu_enter()
		if g_menu_song ~= "ultima.m" then
			menu_music("ultima.m")
		end
		mouse_cursor_visible(true)
		g_menu_idx = 0
		over = false
		last_x = get_mouse_x() + 1
		last_y = get_mouse_y()
	end

	menu_enter()
	while true do
		canvas_update()
		input_pump()
		local mx = get_mouse_x()
		local my = get_mouse_y()
		local held = input_mouse_held()
		main_menu_set_pal(g_menu_idx)
		if mx ~= last_x or my ~= last_y then
			over = false
			last_x = mx
			last_y = my
			local idx = main_menu_item_at(mx, my)
			if idx ~= nil then
				g_menu_idx = idx
				over = true
			end
		end

		local choice = nil
		local input = input_getch()
		if input == 0 then
			local sc = input_getch()
			if (sc == 0x48 or sc == 0x4b) and g_menu_idx > 0 then
				g_menu_idx = g_menu_idx - 1
			elseif (sc == 0x4d or sc == 0x50) and g_menu_idx < 4 then
				g_menu_idx = g_menu_idx + 1
			end
		elseif input ~= nil then
			if input >= 0x61 and input <= 0x7a then
				input = input - 0x20
			end
			if input == 0x0d then
				choice = g_menu_idx
			elseif input == 0x11 then
				return "Q"
			elseif letter_items[input] ~= nil then
				g_menu_idx = letter_items[input]
				main_menu_set_pal(g_menu_idx)
				choice = g_menu_idx
			elseif input >= 0x31 and input <= 0x39 then
				menu_music(song_names[input - 0x30])
			elseif input == 0x30 then
				menu_music(song_names[10])
			elseif input == 0x2d then
				menu_music(song_names[11])
			elseif input == 0x3d then
				menu_music(song_names[12])
			end
		end
		if choice == nil and held and over then
			choice = g_menu_idx
		end

		if choice ~= nil and choice ~= 3 then
			music_stop()
			g_menu_song = nil
		end
		if choice == 0 then
			selected_intro()
			menu_enter()
		elseif choice == 1 then
			if selected_create_character() == true then
				if g_intro_seen == false then -- [U6 orig] 0x12319
					canvas_hide_all_sprites()
					intro()
				end
				return "J"
			end
			menu_enter()
		elseif choice == 2 then
			if selected_transfer_character() == true then
				return "J"
			end
			menu_enter()
		elseif choice == 3 then
			selected_acknowledgments()
			menu_enter()
		elseif choice == 4 then
			main_menu_set_pal(4)
			u6_screen_fade_out() -- (plan 112v: the palette fade)
			return "J" -- journey onward
		end
	end
end

play()
-- [U6 orig] every way out of the opening sequence has faded the screen out already (0x198E1, plans 52-58); the
-- stones' INT 1Ch palette rotation is stopped there too (0x19955), this only makes sure of it
canvas_timer_rotate_palette(0, 0)

g_img_tbl = nil
g_clock_tbl = nil
g_lounge_tbl = nil
g_window_tbl = nil
g_stones_tbl = nil

canvas_hide_all_sprites()

main_menu_load()

if main_menu() == "Q" then -- returns "Q" for quit or "J" for Journey Onward
	config_set("config/quit", true)
end

music_stop()
canvas_hide_all_sprites()
canvas_hide()
