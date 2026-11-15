local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
local loc = select_location_with_projectile(0x188, caster)
if not current() then return false end

if loc == nil then return end

local hit_items, good = explosion(0x18c,loc.x,loc.y,true)
if good == false or not current() then return false end

local k,v

for k,v,numeric_word in pairs(hit_items) do
	if v.luatype == "actor" then
		if spell_kill_actor(caster, v, numeric_word) == false then return false end
		if not current() then return false end
	end
	-- [U6 orig] plan 109i-42 §241: 0x2362A goes on after the Avatar's death (a selected one rose inside his hit)
end

if not current() then return false end
if explode_surrounding_objects(loc.x, loc.y, loc.z) == false then return false end
u6_mass_spell_success() -- [U6 orig] 0x23830 (plan 109i-42 §165)
