-- [U6 orig] 0x25320 (plan 112c): A0AB[roster[2C54]] & 2 -> "No effect", else the flag, the fade 0x37940(1, the caster),
-- [U6 orig] "Success"; texts only, no sound
local caster = magic_get_caster()
if caster.visible == true then
	caster.visible = false
	fade_actor_blue(caster)
	print("\nSuccess\n")
else
	print("\nNo effect\n")
end
