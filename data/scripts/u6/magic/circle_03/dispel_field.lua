-- Dispel Field,  An Grav

-- 317 Fire Field
-- 318 Poison Field
-- 319 Protection Field
-- 320 Sleep Field

local obj, loc = select_obj_with_projectile(0x17f)

if obj == nil then return end

-- [U6 orig] 0x229AD (plan 109i-42 §178): every record covering the square (0x19C1A on the level ds:2C5A, 0x199FF) - not
-- [U6 orig] only the top one - and the first field 0x13D-0x140 goes to 0x1AC65, then 0x2C20F's hit and the redraw,
-- [U6 orig] "\nSuccess\n" + 0xE; no field -> EBB2 2, "\nNo effect\n" + 0xD. Through the shadow model (map_remove_obj
-- [U6 orig] stopped it).
local _, _, level = u6_view_centre()
local made = u6_spell_dispel_field(loc.x, loc.y, level)
if made == 1 then
  if u6_square_flash(loc.x, loc.y) == false then return false end -- [U6 orig] plan 125: 0x229EB 0x2C20F(the deleted record)
  -- [U6 orig] 0x229F0: 0x18F86 after 0x2C20F's hit (plan 109i-42 §179)
  if u6_spell_effects(0, "dispel") == false then return false end
  return magic_success()
elseif made == 0 then
  _G.g_u6_spell_result = 2
  return magic_no_effect()
end

if obj.obj_n >= 317 and obj.obj_n <= 320 then
  hit_anim(obj.x, obj.y)
  map_remove_obj(obj)
  obj = nil
  return magic_success()
end


obj = nil
magic_no_effect()
