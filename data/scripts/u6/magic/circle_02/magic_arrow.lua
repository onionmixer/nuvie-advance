local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x236, caster)

if actor == nil then return end

local random = math.random

-- [U6 orig] plan 125: 0x21338 - whole numbers at both divisions
if math.floor((math.floor(actor_dex_adj(actor) / 2) + 0x1e - actor_int_adj(caster)) / 2) <= random(1, 0x1e) then
	
	-- [U6 orig] 0x21C45: HIT, EXP, yell (0x21C8D), "\n" (0x21C97), wound (0x21CA2) (plan 109i-42 §160)
	local dmg = random(1, 0xa)
	local exp = actor_hit(actor, dmg)
	if exp ~= 0 then
		caster.exp = caster.exp + exp
	end
	actor_yell_for_help(caster, actor, 1)
	print("\n")
	actor_wound_msg(actor)
	_G.g_u6_spell_result = 0xff -- [U6 orig] 0x21CA7 (plan 109i-42 §165)

else
	_G.g_u6_spell_result = 1 -- [U6 orig] 0x21C5D
	magic_failed()
end
