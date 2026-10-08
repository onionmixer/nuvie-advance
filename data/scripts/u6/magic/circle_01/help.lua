magic_casting_effect()
play_sfx(SFX_KAL_LOR, true)
if g_armageddon == false then
	party_resurrect_dead_members()
end
party_heal()
player_move(0x133, 0x160, 0, true)
get_LB_to_throne()

-- [U6 orig] Help uses party_teleport_wrapper mode 0 (0x1890C:43 -> 0x18668 -> 0x183B2 with mode 0): no
-- [U6 orig] walk-in animation and no fade at all, the view simply switches to the castle after the time
-- [U6 orig] skip. nuvie's fade_in only undoes the darkening of magic_casting_effect().
fade_in()