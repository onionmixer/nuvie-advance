local current = u6_effects_call_guard()
if not current() then return false end
-- [U6 orig] plan 109 §513 F6a: 0x2362A's 0x236E7 38962 footprint (the numeric EC1E list in order, duplicates kept; its
-- [U6 orig] flight effects F4), then the case per listed actor < 0x100 (cs table 0x265A)
local loc = select_location_with_projectile(0x18b)

if not current() then return false end

if loc == nil then return end

local hit_items, good = explosion(0x17f,loc.x,loc.y,true)
if good == false or not current() then return false end

for k,v,numeric_word in pairs(hit_items) do
	if v.luatype == "actor" then
		-- [U6 orig] 0x2373E: ds:9FAB[a] &= 0xFB, then objw[a] = ds:8C30[a] unconditionally (the full saved word)
		v.asleep = false
		if numeric_word ~= nil then Actor.u6_restore_word(v) end
		if not current() then return false end
	end
end

if not current() then return false end
u6_mass_spell_success() -- [U6 orig] 0x23830 (plan 109i-42 §165)
