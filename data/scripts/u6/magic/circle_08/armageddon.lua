-- [U6 orig] 0x259C4 -> 0x25463 (plans 112c, 112d): the records 0..254 but 1 and 5 are deleted by 0x1AC65 (255 stays; no
-- [U6 orig] death, no corpse), then 0x18F86, 0x12C6C, ds:033D = 1 and the party count ds:8E50 = 1
magic_casting_effect()
if u6_armageddon() then
   if u6_spell_effects(1, "armageddon") == false then return false end
   set_g_armageddon(true)
   u6_party_one()
   return
end
-- nuvie's own way without the shadow list (or a named stop): the flag first, Actor.kill reads it to drop everything
-- without a corpse
set_g_armageddon(true)
for i=1,0xfe do
   local actor = Actor.get(i)
   if i ~= 1 and i ~= 5 and actor ~= nil and actor.alive and actor.obj_n ~= 0 then --don't kill the Avatar or Lord British.
   	Actor.kill(actor, false) --false = don't create body
   end
end
u6_party_one() -- 0x2548E whatever is left of the roster (dead members)
if u6_spell_effects(1, "armageddon") == false then return false end
