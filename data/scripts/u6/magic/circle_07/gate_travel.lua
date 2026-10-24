print("To phase ")
-- [U6 orig] plan 109i-42-2b-3: with the shadow list the original's parse 0x2F895(0): an empty input or any character
-- [U6 orig] other than a digit fails (nuvie's strtol accepts a numeric prefix)
local shadow = u6_shadow_active()
local phase
if shadow then
	local s = input_select(nil,true)
	phase = 0
	if s == nil or #s == 0 then phase = -1 end
	for i = 1, (s and #s or 0) do
		local c = string.byte(s, i)
		if c < 48 or c > 57 then phase = -2; break end
		phase = phase * 10 + c - 48
	end
else
	phase = input_select_integer(nil,true)
end


print("\n")

magic_casting_fade_effect()

if shadow then
	-- [U6 orig] 0x2411A: phase 1..8 and any of the moonstone's x / y / z non-zero -> 0x1887A(phase - 1) (combat off in
	-- [U6 orig] there, the teleport 0x18668(1) on the shadow list), else the failure sound 0x36E85(0, 0xD)
	local loc = (phase > 0 and phase < 9) and g_moonstone_loc_tbl[phase] or nil
	if loc ~= nil and (loc.x ~= 0 or loc.y ~= 0 or loc.z ~= 0) then
		u6_gate_travel(phase - 1)
	else
		play_sfx(SFX_FAILURE)
	end
elseif phase > 0 and phase < 9 and g_moonstone_loc_tbl[phase].x ~= 0 then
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
