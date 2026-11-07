local active = u6_shadow_active()
local obj = select_obj()

magic_casting_fade_effect()

if obj == nil then magic_no_effect() return end

local found = false

fade_obj_blue(obj)

-- [U6 orig] 0x23148 (plan 109i-42 §181): after the fade, a chest 0x62 or a door 0x129-0x12C only; 0x19FA2(0x16, 0x151,
-- [U6 orig] it) - a direct trap of quality 0x16 - else EBB2 2 "No effect"; then 0x1AC65(0x21B03(0x16, 0x151, it)), the
-- [U6 orig] first such trap among the descendants - through the shadow model (Obj.removeFromCont of any 337 stopped it).
if not ((obj.obj_n >= 297 and obj.obj_n <= 300) or obj.obj_n == 98) then
  _G.g_u6_spell_result = 2
  return magic_no_effect()
end

if active then
  local done = u6_spell_untrap(obj)
  if done == 1 then return magic_success() end
  if done == 0 then
    _G.g_u6_spell_result = 2
    return magic_no_effect()
  end
  return
end

  local child
  for child in container_objs(obj) do  -- look through container for effect object. 
    if child.obj_n == 337 then --effect
      found = true
      Obj.removeFromCont(child)
      break
    end
  end

if found == true then
	magic_success()
else
	_G.g_u6_spell_result = 2
	magic_no_effect()
end
