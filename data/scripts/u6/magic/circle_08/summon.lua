-- [U6 orig] 0x23CBD (plan 112b), Summon 0x77: Conjure's kind is drawn here too and not used
local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
math.random(0, 0xf)

magic_casting_effect()
magic_casting_fade_effect(caster)
if not current() then return false end

local actor = u6_spell_summon(0x16f) --daemon
if actor == false then return false end
if actor == nil then
	play_sfx(SFX_FAILURE) -- [U6 orig] 0x23E53: the sound alone, no text
	return
end

-- [U6 orig] 0x23DC5-0x23DEF: the daemon resists the caster (0x2B472) -> chaotic
local align = caster.align
if actor_int_check(actor, caster) == true then
	align = ALIGNMENT_CHAOTIC
	print("\nHostile daemon summoned.\n")
	play_sfx(SFX_FAILURE)
else
	u6_spell_success()
end
u6_spell_own(actor, align, WT_ASSAULT)
if u6_spell_effects(2, "summon") == false then return false end -- [U6 orig] 0x23E32-0x23E3D
