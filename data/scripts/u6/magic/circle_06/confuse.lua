-- [U6 orig] 0x23BE1 (plan 112a): alignment 0x20 (evil) only, 0x2B472 not resisted -> worktype 8, alignment bits 0 (neutral)
return u6_area_spell(function(actor, caster)
	if actor.align == ALIGNMENT_EVIL and actor_int_check(actor, caster) == false then
		actor.wt = WT_ASSAULT
		actor.align = ALIGNMENT_NEUTRAL
		u6_status_sync(actor)
	end
end)
