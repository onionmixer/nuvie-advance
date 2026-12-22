-- [U6 orig] 0x259C4 -> 0x25463 (plan 112c): the records 0..254 but 1 and 5 are deleted (255 stays), then 0x18F86, 0x12C6C.
-- [U6 orig] ds:033D is set after them; here it is set first, as Actor.kill reads it to drop everything without a corpse
set_g_armageddon(true)
magic_casting_effect()
for i=1,0xfe do
   local actor = Actor.get(i)
   if i ~= 1 and i ~= 5 and actor ~= nil and actor.alive then --don't kill the Avatar or Lord British.
   	Actor.kill(actor, false) --false = don't create body
   end
end
if u6_spell_effects(1, "armageddon") == false then return false end
