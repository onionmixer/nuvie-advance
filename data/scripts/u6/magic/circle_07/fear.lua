-- [U6 orig] 0x23A6A (plan 112a): not alignment 0x40 (good), 0x2B472 not resisted, then the kind's flag 2 clear -> worktype 0x13
return u6_area_spell(function(actor, caster)
	if actor.align ~= ALIGNMENT_GOOD and actor_int_check(actor, caster) == false then
		local actor_base = actor_tbl[actor.obj_n]
		if actor_base == nil or actor_base[20] == 0 then -- if not undead
			actor.wt = WT_UNK_13
		end
	end
end)
