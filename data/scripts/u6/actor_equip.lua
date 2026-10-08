-- [U6 orig] Monster equipment, a transcription of 0x3600E (FUN_35f5_00be), called by the monster constructor
-- 0x363E9 after the stats and body records. Pure: it only draws random numbers through rnd(lo, hi) (inclusive,
-- like the original rand 0x3B8F9) and returns what the original creates, in creation order:
--   { obj_n, frame_n, qword (original quantity word: qty | quality << 8), flags (original record flags), parent }
-- parent = 0: the actor's inventory, otherwise the index of the container item (the chest) in the list.
-- monster_idx is the monster's index in the original monster table (0 = acid slug 364, 0x13 = gargoyle 362);
-- lists = actor_tbl[obj_n][22..25] (spells, weapons, armour, treasure; equal to the original tables, plan 28 §10.1).
-- Checked against the original machine code (Unicorn, injected random numbers): tools/compare/u6_equip_check.py.

local food_tbl = { 129, 133, 128 } -- ds:28A3

function u6_monster_equipment(monster_idx, spells, weapons, armour, treasure, rnd)
	local out = {}
	local function add(obj_n, frame_n, qword, flags, parent)
		out[#out + 1] = { obj_n = obj_n, frame_n = frame_n, qword = qword, flags = flags, parent = parent }
		return #out
	end

	-- spell charges: always, qty 1, quality = spell; flags 0x38 then |= 2
	for _, b in ipairs(spells) do
		add(0x150, 0, b * 256 + 1, 0x3A, 0)
	end

	-- weapons: entry i (1-based) only when rnd(1, 2^i) == 1
	local chance = 2
	for _, b in ipairs(weapons) do
		if rnd(1, chance) == 1 then
			local count = 1
			if b == 0x24 or b == 0x25 or b == 0x26 then -- spear, throwing axe, dagger
				count = rnd(6, 12)
			end
			for _ = 1, count do
				add(b, 0, 0, 0x39, 0)
				if b == 0x29 or b == 0x36 then -- bow, magic bow
					add(0x37, 0, rnd(12, 24), 0x31, 0)
				end
				if b == 0x2A or b == 0x32 then -- crossbow, triple crossbow
					add(0x38, 0, rnd(12, 24), 0x31, 0)
				end
			end
		end
		chance = chance * 2
	end

	-- armour
	chance = 2
	for _, b in ipairs(armour) do
		if rnd(1, chance) == 1 then
			add(b, 0, 1, 0x39, 0)
		end
		chance = chance * 2
	end

	-- treasure
	chance = 2
	for _, b in ipairs(treasure) do
		if rnd(1, chance) == 1 then
			if b == 0x62 then -- chest (frame 1) and its contents
				local chest = add(0x62, 1, rnd(1, 100), 0x29, 0)
				if rnd(0, 1) ~= 0 and monster_idx ~= 0 then
					add(0x151, 0, 0x1600, 0x29, chest) -- effect: qty 0, quality 22
				end
				if rnd(0, 3) ~= 0 then
					add(0x58, 0, rnd(1, 100), 0x29, chest)
				end
				if rnd(0, 3) ~= 0 then
					local f = food_tbl[rnd(0, 2) + 1]
					add(f, 0, rnd(1, 10), 0x29, chest)
				end
				if rnd(0, 3) == 0 then
					add(0x5A, 0, rnd(1, 6), 0x29, chest)
				end
				if rnd(0, 10) == 0 then
					add(0x4D, 0, rnd(1, 4), 0x29, chest)
				end
			elseif b == 0x3A then -- 'spell' treasure: gold, food, a potion
				if rnd(0, 3) ~= 0 and monster_idx ~= 0x13 then
					add(0x58, 0, rnd(1, 100), 0x31, 0)
				end
				if rnd(0, 3) == 0 then
					local f = food_tbl[rnd(0, 2) + 1]
					add(f, 0, rnd(1, 10), 0x31, 0)
				end
				if rnd(0, 3) == 0 then
					add(0x113, rnd(0, 7), 1, 0x31, 0)
				end
			elseif b == 0x58 then -- gold
				local a = rnd(1, 30)
				add(0x58, 0, a + rnd(1, 30), 0x31, 0)
			else
				add(b, 0, 1, 0x31, 0)
			end
		end
		chance = chance * 2
	end
	return out
end
