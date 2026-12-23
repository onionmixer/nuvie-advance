local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x17f, caster)
if not current() then return false end

if actor == nil then return end

-- [U6 orig] 0x228FE (plan 112b): the square first - 0x25D7F with the target as the mover -, then 0x363E9 makes the clone there
-- [U6 orig] (no relocation, so no damage by the square); its frame is the constructor's
for i = 1, 8 do
	local x, y, z = u6_spell_square()
	local ok = u6_spell_can_place(actor, x, y)
	if not current() then return false end
	if ok then
		local clone_actor = Actor.new(actor.obj_n, x, y, z)
		if not current() then return false end
		if clone_actor == nil and u6_omon("last") ~= nil then clone_actor = { omon = u6_omon("last") } end -- plan 112r: of an object record
		if clone_actor == nil then
			-- [U6 orig] 0x363E9's -1 is not tested: status[-1] / worktype[-1] are written
			if u6_shadow_active() then u6_spell_stop("clone: no free actor (record -1: not translated)") return false end
			magic_no_effect()
			return
		end
		u6_spell_own(clone_actor, actor.align, actor.wt) -- [U6 orig] 0x22979-0x229A7: the target's bits and worktype byte
		if u6_spell_effects(2, "clone") == false then return false end -- [U6 orig] 0x22623-0x2262E
		u6_spell_success()
		return
	end
end

_G.g_u6_spell_result = 2 -- [U6 orig] 0x22951: all 8 tries blocked -> EBB2 2
print("\nNo effect\n")
play_sfx(SFX_FAILURE)
