-- [U6 orig] 0x23CBD (plan 112b), Conjure 0x31: the kind is drawn before the effects
local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
local i = math.random(0, 0xf)

local obj_n = 0

if i <= 3 then
	obj_n = 0x173 --troll
elseif i <= 6 then 
	obj_n = 0x156 --giant rat
elseif i <= 9 then
	obj_n = 0x169 --giant spider
elseif i <= 0xc then
	obj_n = 0x158 --giant bat
else
	obj_n = 0x166 --snake
end

magic_casting_effect()
magic_casting_fade_effect(caster)
if not current() then return false end

local actor = u6_spell_summon(obj_n)
if actor == false then return false end
if actor == nil then
	play_sfx(SFX_FAILURE) -- [U6 orig] 0x23E53: the sound alone, no text
	return
end

u6_spell_success()
u6_spell_own(actor, caster.align, WT_ASSAULT)
if u6_spell_effects(2, "conjure") == false then return false end -- [U6 orig] 0x23E32-0x23E3D
