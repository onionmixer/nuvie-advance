magic_casting_effect()
if g_armageddon == false then
	party_resurrect_dead_members()
end
party_heal()
party_mode_reset() -- [U6 orig] party-mode reset 0x2B1AC: combat off, worktypes, Shamino warning ds:17B6 re-armed (0x1890C:44, unconditional)
player_move(0x133, 0x160, 0, true)
get_LB_to_throne()
play_sfx(SFX_KAL_LOR, true) -- [U6 orig] 0x1890C:58 sfx 0x15 after the teleport, time skip and redraw

-- [U6 orig] Help uses party_teleport_wrapper mode 0 (0x1890C:43 -> 0x18668 -> 0x183B2 with mode 0): no
-- [U6 orig] walk-in animation and no fade at all, the view simply switches to the castle after the time
-- [U6 orig] skip. nuvie's fade_in only undoes the darkening of magic_casting_effect().
fade_in()