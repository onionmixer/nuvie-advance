local caster = magic_get_caster()
local active = u6_shadow_active()
local obj = select_obj()
if obj == nil then return end

-- [U6 orig] Enchant 0x24810 (plan 109i-42 §182): not a staff 0x4E -> "\nNo effect\n" + 0xD
if obj.obj_n ~= 0x4e then --staff
	magic_no_effect()
	return
end

-- [U6 orig] 0x248D7-0x2490C: exactly 10 direct records (any type, 0x19D00 / 0x19D59) -> "\nIt's full\n" + 0xD, before the
-- [U6 orig] spell is asked for (nuvie asked first and tested >= 10)
local i = 0
for child in container_objs(obj) do
	i = i + 1
end
if i == 10 then
	print("\nIt's full\n")
	play_sfx(SFX_FAILURE)
	return
end

-- [U6 orig] "With: " (ds:1632), the spell, then the fade 0x37940(0, caster) whatever was chosen; a spell (Enchant itself
-- [U6 orig] too - nuvie refused it) -> its syllables and 0x1B701(spell << 8 | 1, 0x150, staff) through the shadow model
-- [U6 orig] (Obj.moveToCont of an invisible charge stopped it); none -> "none\n"; then "\n" - no sound
print("With: ")
local spell_num = select_spell()
magic_casting_fade_effect(caster)

if spell_num ~= nil then
	magic_print_invocation_string(spell_num)
	if active then
		if u6_spell_enchant(obj, spell_num) ~= 1 then return end
	else
		local charge = Obj.new(336,0, spell_num)
		charge.status = 0x29 -- [U6 orig] 0x1A968's flags: contained, ok to take, temporary (no invisible bit)
		Obj.moveToCont(charge, obj)
	end
else
	print("none\n")
end
print("\n")
