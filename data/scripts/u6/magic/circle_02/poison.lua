local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x17c, caster)

if actor == nil then return end

local return_val = spell_poison_actor(caster, actor)
if return_val == false then return false end -- a refused 0x2C20F stops (plan 109i-42 §163)
_G.g_u6_spell_result = (return_val == -1) and 0xfe or return_val -- [U6 orig] plan 109 §513 2b EBB2: 0x226D9 EBB2 = 21BF2's ax (0xFE poisoned: the helper's -1)

if return_val == 2 then
	magic_no_effect()
elseif return_val == 1 then
	magic_failed()
end
