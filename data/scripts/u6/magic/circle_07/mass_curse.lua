local current = u6_effects_call_guard()
if not current() then return false end
-- [U6 orig] plan 109 §513 F6a: 0x2362A's 0x236E7 38962 footprint (the numeric EC1E list in order, duplicates kept; its
-- [U6 orig] flight effects F4), then the case per listed actor < 0x100 (cs table 0x265A)
local caster = magic_get_caster()
local loc = select_location_with_projectile(0x18b, caster)

if not current() then return false end

if loc == nil then return end

local hit_items, good = explosion(0x17f,loc.x,loc.y,true)
if good == false or not current() then return false end

for k,v,numeric_word in pairs(hit_items) do
	if v.luatype == "actor" then
		if is_god_mode_enabled() == false or v.in_party == false then
			v.cursed = true -- [U6 orig] 0x23777: ds:A0AB[a] |= 0x40
		end
		if not current() then return false end
	end
end

if not current() then return false end
u6_mass_spell_success() -- [U6 orig] 0x23830 (plan 109i-42 §165)
