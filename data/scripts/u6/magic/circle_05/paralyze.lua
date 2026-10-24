local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x17f, caster)

if actor == nil then return end
if is_god_mode_enabled() and actor.in_party then
	return
end
print("\n")

hit_anim(actor.x, actor.y)
actor.paralyzed = true
print(actor.name.." is paralyzed.\n")
-- [U6 orig] no hand-over: 0x2A8DA does it at the next update (plan 109i-41a-1b-2)

