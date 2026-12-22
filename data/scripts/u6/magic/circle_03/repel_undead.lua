-- [U6 orig] 0x23B5A (plan 112a): the kind's flag 0x80, 0x2B472 not resisted -> worktype 0x13
return u6_area_spell(function(actor, caster)
	local actor_type = actor_tbl[actor.obj_n]
	if actor_type ~= nil and actor_type[14] == 1 and actor_int_check(actor, caster) == false then --14 repel undead flag
		actor.wt = WT_UNK_13
		dbg("setting actor["..actor.actor_num.."] to timid worktype.\n")
	end
end)
