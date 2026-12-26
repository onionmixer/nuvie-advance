local generation, active = u6_effects_call_state()
local function current_call()
	local now, running, refused = u6_effects_call_state()
	return now == generation and not refused and (not active or running)
end
magic_casting_effect()
if not current_call() then return false end
-- [U6 orig] Help runs the resurrection routine 0x1890C as well (0x25653, spell table entry 7): with the shadow list the
-- [U6 orig] model raises the dead party members from their corpses and sets the party's status / HP / movement points
-- [U6 orig] (plan 103c); otherwise nuvie's old resurrection and healing
local done = false
u6_sched_live("code", "raise") -- plan 113s S3: 0x1890C
if g_armageddon == false then
	done = Actor.u6_resurrect_party()
	if not current_call() then return false end
	if not done then
		party_resurrect_dead_members()
		if not current_call() then return false end
	end
elseif u6_shadow_active() then
	done = Actor.u6_resurrect_party() -- [U6 orig] plan 112o: 0x25653 -> 0x1890C, no look at ds:033D (Armageddon)
	if not current_call() then return false end
end
if not done then
	party_heal()
	if not current_call() then return false end
end
-- [U6 orig] plan 109 §467: aboard, 0x1890C's 2C54 = 0xFF and 0x13B62's 0x13AE6(0) leave the vehicle (record 0 stays; a
-- [U6 orig] living leader inside record 0: the level-0xF window on its packed bytes first)
if party_u6_raise_selection() == false or not current_call() then return false end
u6_sched_live("code", "select") -- plan 113s S3c-1: 0x13AF3 (0x1890C wrote 0xFF into 2C54: always another slot)
party_u6_party_mode() -- [U6 orig] 0x1890C's 0x13B62 (0x18AB3) before the reset and the teleport: a solo player returns to
                      -- [U6 orig] party mode and the whole roster is moved (plan 109i-20)
if not current_call() then return false end
party_mode_reset() -- [U6 orig] party-mode reset 0x2B1AC: combat off, worktypes, Shamino warning ds:17B6 re-armed (0x1890C:44, unconditional)
if not current_call() then return false end
player_move(0x133, 0x160, 0, true)
if not current_call() then return false end
if get_LB_to_throne() == false or not current_call() then return false end
play_sfx(SFX_KAL_LOR, true) -- [U6 orig] 0x1890C:58 sfx 0x15 after the teleport, time skip and redraw
if u6_spell_effects(4, "help") == false then return false end -- [U6 orig] plan 125: 0x18B05-0x18B1C - 2A48 = 1, 0x1CB82, 0x12C6C
u6_music_select() -- [U6 orig] plan 109i-42 §274: 0x1890C's 09A8 (0x18B21)
if not current_call() then return false end
u6_set_033a() -- [U6 orig] plan 109 §513 2b-4a: 0x1890C 0x18B26 - 033A = 1

-- [U6 orig] Help uses party_teleport_wrapper mode 0 (0x1890C:43 -> 0x18668 -> 0x183B2 with mode 0): no
-- [U6 orig] walk-in animation and no fade at all, the view simply switches to the castle after the time
-- [U6 orig] skip. nuvie's fade_in only undoes the darkening of magic_casting_effect().
fade_in()
