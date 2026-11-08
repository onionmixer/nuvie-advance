local obj = select_obj()

magic_casting_fade_effect()

-- [U6 orig] 0x22DB5: 0x37940(1, the record) - the chosen record fades blue even when it is an actor (plan 109i-42 §185: the
-- [U6 orig] Enter key's record can be one), then the corpse type test fails -> "No effect"
if obj ~= nil and g_armageddon == false and obj.luatype == "actor" then
  fade_actor_blue(obj)
  magic_no_effect()
elseif obj ~= nil and g_armageddon == false then
  fade_obj_blue(obj)
-- if statement is redundant with ObjManager::is_corpse(Obj *obj) but not really worth adding to the scripting language
  --dead body, mouse, dead gargoyle, dead cyclops;
  if (obj.obj_n == 339 or obj.obj_n == 0x162 or obj.obj_n == 0x155 or obj.obj_n == 0x154 or
      obj.obj_n == 349 or obj.obj_n == 134) then --dog, horse carcass
    local body_actor = nil
    if obj.quality ~= 0 then body_actor = Actor.get(obj.quality) end
    if obj.quality == 0 or (body_actor ~= nil and body_actor.temp == false) then -- temporary actors (records 0xE0.., or 203.. in old saves) stay dead
      if obj.quality ~= 0 then
        local actor = body_actor
        Actor.resurrect(actor, obj.x, obj.y, obj.z, obj)
        _G.g_u6_spell_result = 0 -- [U6 orig] 0x22E60: EBB2 0 after a resurrection only (plan 109i-42 §165)
        magic_success()
      else
        print("\nThe corpse is too old!\n")
      end
    end
  else
    magic_no_effect()
  end
else
  magic_no_effect()
end


