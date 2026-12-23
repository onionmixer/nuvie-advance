  loc = select_location_with_projectile(0x17e)

  if loc == nil then return end
  
  -- [U6 orig] 0x2386F (plan 109i-42 §174): the field record made through the shadow model, then 0x25D7F with it:
  -- [U6 orig] "\nSuccess\n" with no sound, or deleted again and "Not possible"; -1: no active shadow (nuvie's path)
  local made, field = u6_spell_field(317, loc.x, loc.y, loc.z)
  if made == 1 then
  	-- [U6 orig] 0x23A09-0x23A14: ds:2A48 = 1, 0x18F86, 0x12C6C before "Success" (plan 109i-42 §179)
  	if u6_spell_effects(2, "field") == false then return false end
  	if field ~= nil then fade_obj_in(field) end -- (nil, plan 112q: the new thing is an actor's record, drawn already)
  	if caster_is_player() then print("\nSuccess\n") end
  elseif made == 0 then
  	magic_not_possible()
  elseif map_can_put_obj(loc) and map_is_water(loc.x,loc.y,loc.z) == false then
     obj = Obj.new(317); --fire field
     obj.temporary = true
     obj.x,obj.y,obj.z = loc.x,loc.y,loc.z
     Obj.moveToMap(obj)
     fade_obj_in(obj)
     magic_success()
  else
     magic_not_possible()
  end