local active = u6_shadow_active()
local obj = select_obj()

magic_casting_fade_effect()

if obj == nil then magic_no_effect() return end

fade_obj_blue(obj)

-- [U6 orig] 0x2319A (plan 109i-42 §181): after the fade 0x37940(1, it), a chest 0x62 or a door 0x129-0x12C (0x21B69,
-- [U6 orig] ds:0EDA) only; 0x19FA2(0x16, 0x151, it) - a direct trap of quality 0x16 - means EBB2 2 "No effect"; else
-- [U6 orig] 0x1B701(0x1601, 0x151, it): a trap of quality 0x16, count 1 - through the shadow model (Obj.moveToCont of a
-- [U6 orig] quality 0 effect stopped it). A shadow active at the start never falls back to nuvie's own path.
if not ((obj.obj_n >= 297 and obj.obj_n <= 300) or obj.obj_n == 98) then
  _G.g_u6_spell_result = 2
  return magic_no_effect()
end

if active then
  local made = u6_spell_trap(obj)
  if made == 1 then return magic_success() end
  if made == 0 then
    _G.g_u6_spell_result = 2
    return magic_no_effect()
  end
  return
end

  -- find existing effect in obj container.
  local found_effect = false
  local child
  for child in container_objs(obj) do
    if child ~= nil and child.obj_n == 337 then
      found_effect = true
    end
  end

  child = nil

  --add effect if no existing effect found in container.
  if found_effect == false then
    local effect = Obj.new(337)
    Obj.moveToCont(effect, obj)
    effect = nil
    obj = nil
    return magic_success()
  end

_G.g_u6_spell_result = 2
magic_no_effect()

obj = nil
