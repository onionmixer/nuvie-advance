local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x17f, caster)

-- plan 109i-42 §156: these returns are nuvie's own (no target / god mode): the NPC branch prints no result for them
if actor == nil then _G.g_u6_spell_result = 1 return end
if is_god_mode_enabled() and actor.in_party then
	_G.g_u6_spell_result = 1
	return
end
print("\n")

hit_anim(actor.x, actor.y)
actor.paralyzed = true
print(Actor.u6_name(actor).." is paralyzed.\n") -- [U6 orig] 0x2270B: 0x1D15C's name (plan 109i-42 §157)
-- [U6 orig] no hand-over: 0x2A8DA does it at the next update (plan 109i-41a-1b-2)

