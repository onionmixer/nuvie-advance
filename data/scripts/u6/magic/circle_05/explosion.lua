local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
local loc = select_location_with_projectile(0x189, caster)
if not current() then return false end

if loc == nil then return end

local hit_items, good = explosion(0x17e, loc.x,loc.y,true)
if good == false or not current() then return false end
  
for k,v,numeric_word in pairs(hit_items) do
	if v.luatype == "actor" then
		if spell_take_fire_dmg(caster, v, numeric_word) == false then return false end
		if not current() then return false end
	end
	if g_avatar_died == true then
		break -- don't keep casting once Avatar is dead
	end
end

if not current() then return false end
return explode_surrounding_objects(loc.x, loc.y, loc.z)
