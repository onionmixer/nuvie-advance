local caster = magic_get_caster()
local actor = select_actor()

magic_casting_fade_effect()

if actor == nil then magic_no_effect() return end

-- [U6 orig] 0x22EB4 after the fade (plan 109i-42 §169): raw axis differences from the caster > 8 -> "\nOut of range!\n"
-- [U6 orig] (ds:14CF, ds:DE2) and sound 0xD; no path test
if math.abs(actor.x - caster.x) > 8 or math.abs(actor.y - caster.y) > 8 then
	if caster_is_player() then print("\nOut of range!\n") play_sfx(SFX_FAILURE) end
	return
end

u6_ebb2_accept(actor) -- [U6 orig] 0x23065 after the range test (plan 109i-42 §192)

if spell_hit_actor(caster, actor, 50) == false then -- 50 = disable spell number
	magic_failed()
end