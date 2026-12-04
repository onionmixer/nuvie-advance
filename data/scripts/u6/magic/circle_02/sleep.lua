  local caster = magic_get_caster()
  local actor = select_actor_with_projectile(0x17d, caster)
  
  if actor == nil then return end
  
  local ret = spell_put_actor_to_sleep(caster,actor)
  if ret == false then return end
  _G.g_u6_spell_result = ret -- [U6 orig] plan 109 §513 2b EBB2: 0x2263F EBB2 = 21B90's ax (1 resisted / 0xFE asleep / 2 immune)
  
  if ret == 1 then
  		magic_failed()
  elseif ret == 2 then
  		magic_no_effect()
  end
