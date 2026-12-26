magic_casting_fade_effect()
magic_casting_effect()
timer_set(TIMER_LIGHT, 0x64)
if advance_time(0) == false then return false end -- [U6 orig] plan 125: 0x13305(0) - the light is seen at once
