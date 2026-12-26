local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x18b, caster)

if actor == nil then return end

if actor.visible == true and actor_can_turn_invisible(actor.obj_n) == true then
    fade_actor_blue(actor) --FIXME we should fade out at the same time as fading blue.
	actor.visible = false
	magic_success()
else
	_G.g_u6_spell_result = 2 -- [U6 orig] plan 125: 0x2274A / 0x22758 -> 0x22951
	magic_no_effect()
end

