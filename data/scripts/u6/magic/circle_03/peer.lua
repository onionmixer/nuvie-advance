-- [U6 orig] plan 125: 0x257B0..0x257EE - 0x37940(0, the caster), 0x22205, 0x3282F(0), "Done"
local current = u6_effects_call_guard()
magic_casting_fade_effect()
if not current() then return false end
magic_casting_effect()
peer_effect()
if not current() then return false end
print("\nDone\n")
