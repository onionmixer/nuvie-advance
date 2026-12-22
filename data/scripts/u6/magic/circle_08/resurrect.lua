local current = u6_effects_call_guard()
local obj = select_obj()
if not current() then return false end

magic_casting_fade_effect()

-- [U6 orig] 0x22DA7-0x22DB3: no record, or Armageddon -> "No effect"
if obj == nil or g_armageddon == true then
	magic_no_effect()
	return
end

-- [U6 orig] 0x22DB5: 0x37940(1, the record) - an actor's record too (plan 109i-42 §185)
local is_actor = obj.luatype == "actor"
if is_actor then fade_actor_blue(obj) else fade_obj_blue(obj) end
if not current() then return false end

-- [U6 orig] 0x22DC2-0x22E2B (plan 112c): the types 0x153, 0x162, 0x155, 0x154 (a living mouse's record as well) and the
-- [U6 orig] quality byte: 0xE0.. -> "No effect", 0 -> the text alone
local n = obj.obj_n
local quality = is_actor and Actor.u6_record_quality(obj) or obj.quality
if (n ~= 0x153 and n ~= 0x162 and n ~= 0x155 and n ~= 0x154) or quality >= 0xe0 then
	magic_no_effect()
	return
end
if quality == 0 then
	print("\nThe corpse is too old!\n")
	return
end
if is_actor then
	if u6_shadow_active() then u6_spell_stop("resurrection: a living actor's record as the corpse (not translated)") return false end
	magic_no_effect()
	return
end

-- [U6 orig] 0x22E40: 0x22B02(the record); nuvie's own way without the shadow list, also when it was just stopped (nothing
-- changed then)
if not Actor.u6_resurrect_corpse(obj) then
	local dead = Actor.get(quality)
	if dead == nil or dead.temp then -- (records 203.. are temporary in old saves)
		magic_no_effect()
		return
	end
	Actor.resurrect(dead, obj.x, obj.y, obj.z, obj)
end
magic_success()
_G.g_u6_spell_result = 0 -- [U6 orig] 0x22E60: EBB2 0 after a resurrection only (plan 109i-42 §165)
