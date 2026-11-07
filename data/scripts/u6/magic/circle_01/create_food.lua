magic_casting_effect()
magic_casting_fade_effect()

local qty = math.random(1,10)

-- [U6 orig] 0x23C5A (plan 109i-42 §175): 0x1B701(qty, 0x81, the caster) - merged into the first unreadied quality-0 meat
-- [U6 orig] stack or a new temporary record, through the shadow model (Obj.moveToInv stopped it) - then "\nCreate %d food.\n"
u6_create_food(magic_get_caster(), qty)

print("\nCreate " .. qty .. " food.\n")

