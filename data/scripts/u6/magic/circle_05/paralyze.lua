local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x17f, caster)

-- [U6 orig] plan 109i-42 §192: no target (0x224B2-0x22501, before 0x2251B) keeps EBB2 as it was - the attack's 0x2D56C reads
-- [U6 orig] that (nuvie wrote 1 here). plan 109i-42 §156: the god-mode return is nuvie's own: the NPC branch prints nothing
if actor == nil then return end
if is_god_mode_enabled() and actor.in_party then
	_G.g_u6_spell_result = 1
	return
end
print("\n")

if Actor.u6_hit(actor, true) == false then return false end -- [U6 orig] plan 125: 0x2C20F(a)
actor.paralyzed = true
print(Actor.u6_name(actor).." is paralyzed.\n") -- [U6 orig] 0x2270B: 0x1D15C's name (plan 109i-42 §157)
magic_success() -- [U6 orig] plan 125: EBB2 stays 0 -> 0x22A62
-- [U6 orig] no hand-over: 0x2A8DA does it at the next update (plan 109i-41a-1b-2)

