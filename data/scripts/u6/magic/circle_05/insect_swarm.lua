-- [U6 orig] 0x2458F (plan 112b): eight insects, each made on the centre square and moved, or deleted after 8 blocked tries
local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()

magic_casting_effect()
magic_casting_fade_effect(caster)
if not current() then return false end

for i = 1, 8 do
	local actor = u6_spell_summon(0x157) --insect
	if actor == false then return false end
	if actor ~= nil then u6_spell_own(actor, caster.align, WT_ASSAULT) end
end

u6_spell_success() -- [U6 orig] 0x24687: also when none was placed
