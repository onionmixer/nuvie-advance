local current = u6_effects_call_guard()
if not current() then return false end
local caster = magic_get_caster()
local actor = select_actor_with_projectile(0x18c, caster)
if not current() then return false end

if actor == nil then return end

local ret = spell_kill_actor(caster, actor)
if ret == false then return false end

if ret == 2 then
	magic_no_effect()
elseif ret == 1 then
	magic_failed()
end


