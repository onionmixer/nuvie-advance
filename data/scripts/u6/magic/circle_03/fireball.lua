  local current = u6_effects_call_guard()
  if not current() then return false end
  local caster = magic_get_caster()
  local actor = select_actor_with_projectile(0x17e, caster)
  if not current() then return false end
  
  if actor == nil then return end
  
  return spell_take_fire_dmg(caster, actor)
