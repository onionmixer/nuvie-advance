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

-- nuvie extension, not in the original (Malignant Manor's seance patch, nuvie 4604da31): Quenton's ghost (actor 91,
-- type 0x160) gets talk flag 7 and a conversation. The original rejects it (0x160 is not in the list): "No effect".
if item ~= nil and item.luatype == "actor" and item.actor_num == 91 and item.obj_n == 0x160 then
	print(Actor.u6_name(item).."\n")
	Actor.set_talk_flag(item, 7)
	actor_talk(item)
	return
end

local obj_n = item and item.obj_n
if obj_n ~= 0x153 and obj_n ~= 0x162 and obj_n ~= 0x155 and obj_n ~= 0x154 then
	magic_no_effect()
	return
end

if item.luatype == "actor" then
	-- [U6 orig] an actor record's "quality" byte (ds:4EE5) is its quantity's high byte, not modelled by nuvie: name only
	print(Actor.u6_name(item).."\n")
	return
end

print(u6_obj_name(item).."\n")
Actor.talk(Actor.get(item.quality))
