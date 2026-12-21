-- [U6 orig] Seance 0x24CF0 (plan 109i-42 §170): "On whom: " (ds:149D, ds:DEE), "\n", the fade; no record, or a type other
-- [U6 orig] than 0x153 dead body / 0x162 mouse / 0x155 dead gargoyle / 0x154 dead cyclops -> "\nNo effect\n" and sound 0xD;
-- [U6 orig] else the record's 0x1D15C name + "\n" and the conversation 0x1EA97 with the actor its quality byte names.
-- [U6 orig] No range or path test, no "nothing" echo.
local caster = magic_get_caster()
local loc = select_location_with_prompt("On whom: ")
print("\n")
magic_casting_fade_effect(caster)

local item = nil
if loc ~= nil then
	item = map_get_actor(loc)
	if item == nil then item = map_get_obj(loc) end
end

-- [U6 orig] Quenton's ghost (actor 91, type 0x160) is not in the list: "No effect" (plan 109i-42 §172, the user's decision:
-- [U6 orig] as the original; nuvie 4604da31's Malignant Manor branch - talk flag 7 and a conversation - is removed)

local obj_n = item and item.obj_n
if obj_n ~= 0x153 and obj_n ~= 0x162 and obj_n ~= 0x155 and obj_n ~= 0x154 then
	magic_no_effect()
	return
end

local name, quality
if item.luatype == "actor" then
	name = Actor.u6_name(item)
	quality = Actor.u6_record_quality(item)
else
	name = u6_obj_name(item)
	quality = item.quality
end
if name == nil then return end
print(name.."\n")
if quality == nil then return end

-- [U6 orig] plan 109 §513 2b C3b: 0x24DA2 EBB4 = 1, the talk 0x1EA97 (the opening's moan / no dead refusal / no look text),
-- [U6 orig] 0x24DC5 EBB4 = 0 (Event::u6_seance_talk; nuvie's Actor.talk skipped the talk's refusals)
u6_seance_talk(Actor.get(quality))
