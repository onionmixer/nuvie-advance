  local current = u6_effects_call_guard()
  if not current() then return false end
  local caster = magic_get_caster()
  local actor = select_actor_with_projectile(0x17e, caster)
  if not current() then return false end
  
  if actor == nil then return end
  
  local ret = spell_take_fire_dmg(caster, actor)
  -- [U6 orig] 0x226B7: 0 (immune) -> EBB2 2 -> "\nNo effect\n" (0x22A44) and the failure sound (plan 109i-42 §164)
  if ret == 0 then _G.g_u6_spell_result = 2 magic_no_effect() end
  if ret == 1 then _G.g_u6_spell_result = 0xff end -- [U6 orig] 0x226BE (plan 109i-42 §165); 0 -> 2 at 0x22951
  return ret
