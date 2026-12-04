local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x17f, caster)

if actor == nil then return end

fade_actor_blue(actor)

if actor.alive == true then
	actor.hp = actor.max_hp
	magic_success()
else
	_G.g_u6_spell_result = 2 -- [U6 orig] plan 109 §513 2b EBB2 E2: 0x2221E - a dead target (ds:9FAB & 0x10) -> EBB2 2, no heal
	magic_no_effect()
end
