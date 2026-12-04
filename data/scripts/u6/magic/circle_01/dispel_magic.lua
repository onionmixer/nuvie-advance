local actor = select_actor_with_projectile(0x17f)

if actor == nil then return end

local cleared = magic_remove_actor_enchantments(actor)
if cleared == nil then return false end -- the effects call was refused (plan 109 §513 F6b)
if cleared == true then
	magic_success()
else
	magic_no_effect()
end
