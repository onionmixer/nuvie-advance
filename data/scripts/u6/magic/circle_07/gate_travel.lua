print("To phase ")
local phase = input_select_integer(nil,true)


print("\n")

magic_casting_fade_effect()

if phase > 0 and phase < 9 and g_moonstone_loc_tbl[phase].x ~= 0 then
	-- [U6 orig] Gate Travel 0x2411A -> 0x1887A -> party_teleport_wrapper(1, moonstone z, y, x) 0x18668:
	-- [U6 orig] mode 1 (0x183B2) first lets every party member step towards the leader's square and vanish
	-- [U6 orig] there (up to 30 redraw frames), then the party reappears at the moonstone location
	-- [U6 orig] (0x185BE, formation x5). nuvie's walk-then-teleport (TimedPartyMove, as for dungeon
	-- [U6 orig] entrances) reproduces that: walk to the leader's square, then teleport.
	if party_is_in_combat_mode() then
		party_mode_reset() -- [U6 orig] party-mode reset 0x2B1AC: combat off, worktypes, Shamino warning ds:17B6 re-armed (0x1887A:6, only in combat)
	end
	local leader = Actor.get_player_actor()
	party_use_entrance(leader.x, leader.y, leader.z, g_moonstone_loc_tbl[phase].x, g_moonstone_loc_tbl[phase].y, g_moonstone_loc_tbl[phase].z)
else
	play_sfx(SFX_FAILURE)
end
