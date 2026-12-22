local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
magic_casting_fade_effect(caster)
if not current() then return false end
magic_casting_effect()
-- [U6 orig] 0x2536C (plan 112a): the centre ds:2C56 / 2C58, times 4 below the surface (ds:2C5A ~= 0)
local x,y,z = u6_view_centre()
if z ~= 0 then x, y = x * 4, y * 4 end
x,y = math.floor(x / 8), math.floor(y / 8)
local lat,lon
if x > 38 then x, lon = x - 38, "E" else x, lon = 38 - x, "W" end
if y > 45 then y, lat = y - 45, "S" else y, lat = 45 - y, "N" end
print("\n"..y.."{"..lat..", "..x.."{"..lon.."\n");
