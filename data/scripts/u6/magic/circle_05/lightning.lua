local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x188, caster)

if actor == nil then return end

-- [U6 orig] 0x2264D: HIT, EXP, "\n" (0x22682), wound (0x2268D), yell (0x226A8) (plan 109i-42 §160); an NPC cast's
-- [U6 orig] text is off (ds:04A5, plan 109i-42 §156)
local exp = actor_hit(actor, math.random(1, 30))
local receiver = u6_spell_exp_actor(caster) -- plan 109 S15: 0x22667 / 0x22696
if exp ~= 0 then
	receiver.exp = receiver.exp + exp
end
print("\n")
actor_wound_msg(actor)
actor_yell_for_help(receiver, actor, 1)
_G.g_u6_spell_result = 0xff -- [U6 orig] plan 125: 0x226AD -> 0x226BE