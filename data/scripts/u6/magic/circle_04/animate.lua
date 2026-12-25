-- [U6 orig] Animate 0x30: 0x223BC(caster, -1, 8, 0x17F, spell) case 0x22780 (plan 109i-42 §183). 0x223D1 takes the
-- [U6 orig] controlled actor (ds:3533[ds:2C54]) before the target is chosen. A shadow active at the start never falls
-- [U6 orig] back to nuvie's own path; a stop or reload while choosing ends the spell (no creation).
local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
local active = u6_shadow_active()
local leader = Actor.get(u6_selected_num()) -- plan 113o O4: roster[2C54] (the attack spell window: its caster)
local obj = select_obj_with_projectile(0x17f, caster)
if not current() then return false end

if obj == nil then return end

-- [U6 orig] 0x1D766: no slot for basetile[type] + frame -> 0x22951: EBB2 = 2, "\nNo effect\n" + 0xD
if not obj_is_readiable(obj) then
	_G.g_u6_spell_result = 2
	magic_no_effect()
	return
end

-- [U6 orig] 0x363E9(ds:2C5A, y, x, type): the type alone (frame 0), result unchecked; then the status alignment bits
-- [U6 orig] from the controlled actor, worktype 8 (nuvie: ALIGNMENT_GOOD), then 0x1AC65(the object) - its children
-- [U6 orig] onto the square - through the shadow model (map_remove_obj stopped it and lost them); then "\nSuccess\n" + 0xE
local target = active and u6_omon("rec", obj) -- plan 112r: 0x1AC65 below goes by the record's number
local actor = Actor.new(obj.obj_n, obj.x, obj.y, obj.z, leader.align, WT_ASSAULT)
if not current() then return false end
if active and actor == nil and u6_omon("last") ~= nil then
	if not u6_omon("animate", target, u6_omon("last"), leader.align) then return false end
elseif active then
	if u6_spell_animate(obj, actor, leader) ~= 1 then return false end
else
	map_remove_obj(obj)
end
magic_success()
