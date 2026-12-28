-- [U6 orig] plan 109i-42 §156: ds:04A5, the switch of the scroll output routines (0x1753A / 0x17A13 / 0x17C83 print
-- [U6 orig] nothing while it is 0). An NPC's spell attack turns it off around the spell routine (0x2D501 / 0x2D522) and the
-- [U6 orig] hit routine 0x2C2E5 turns it on for its own body (save / 1 / restore). Only Lua print is gated here: prompts,
-- [U6 orig] input and the engine's own scroll text are not (recorded boundary).
U6_SCROLL_OUTPUT = 1
if U6_RAW_PRINT == nil then U6_RAW_PRINT = print end
function print(...)
   if U6_SCROLL_OUTPUT == 0 then return end
   return U6_RAW_PRINT(...)
end
g_u6_spell_result = 0 -- [U6 orig] ds:EBB2: 0x223BC's spell result (0xFE a new charm, 1 resisted)

io.stderr:write("actor.lua get here\n")


--Worktypes      
WT_NOTHING                = 0x0  --do nothing

WT_FOLLOW                 = 0x1  --follow avatar (in party)

WT_PLAYER                 = 0x2  --player mode

WT_FRONT                  = 0x3  --combat front
WT_REAR                   = 0x4  --combat rear
WT_FLANK                  = 0x5  --combat flank
WT_BERSERK                = 0x6  --combat berserk
WT_RETREAT                = 0x7  --combat retreat
WT_BELL_RINGER            = 0x98 -- [U6 orig] dispatcher 0x29BDA case 0x98 (0x29F78): rings the town bell on the hour
-- [U6 orig] bell ringer state: hour-changed flag (objlist 0x1C18 / ds:2C71, set by the clock tick 0x13305:280),
-- [U6 orig] strike counter ds:28BD (0x4010D), bell base tile 862 (basetile[236]); see actor_wt_bell_ringer.
g_bell_last_hour = -1
g_bell_hour_changed = false
g_bell_strikes = 0
g_bell_anim = -1
local g_bell_model_active = nil
-- Compatibility reservations never cross either model-ownership transition.
local function bell_compat_sync()
   local active = u6_ambient("active")
   if active ~= g_bell_model_active then
      if active and g_bell_strikes > 0 and g_bell_anim ~= -1 then anim_stop(g_bell_anim) end
      g_bell_last_hour = clock_get_hour()
      g_bell_hour_changed = false
      g_bell_strikes = 0
      g_bell_model_active = active
   end
   return not active
end
WT_ASSAULT                = 0x8  --combat assault
WT_FLEE                   = 0x9  --run away from party
WT_LIKE                   = 0xa  --like the party. eg dog
WT_UNFRIENDLY             = 0xb  --wander around but attack if any party member gets too close.
WT_WANDER_NEAR_PLAYER     = 0xc  --guards use this.
WT_TANGLE                 = 0xd  --tangle vine
WT_STATIONARY             = 0xe  --stationary attack
WT_GUARD_WALK_EAST_WEST   = 0xf
WT_GUARD_WALK_NORTH_SOUTH = 0x10
--11
WT_GUARD_ARREST_PLAYER    = 0x12
WT_UNK_13                 = 0x13 -- [U6 orig] dispatch table maps 0x13 to the same flee/timid handler (0x2EEC2) as
                                 -- [U6 orig] 7 (retreat), 9 (flee) and 0x9A (mouse); fear (0x23A6A) and repel undead
                                 -- [U6 orig] (0x25495:3567) set it. nuvie's actor_wt_timid mapping matches.

WT_WALK_TO_LOCATION       = 0x86
WT_FACE_NORTH             = 0x87
WT_FACE_EAST              = 0x88
WT_FACE_SOUTH             = 0x89
WT_FACE_WEST              = 0x8a
WT_WALK_NORTH_SOUTH       = 0x8b
WT_WALK_EAST_WEST         = 0x8c
WT_WALK_SOUTH_NORTH       = 0x8d
WT_WALK_WEST_EAST         = 0x8e
WT_WANDER_AROUND          = 0x8f
WT_WORK                   = 0x90
WT_SLEEP                  = 0x91


WT_UNK_94                 = 0x94
WT_PLAY_LUTE              = 0x95
WT_BEG                    = 0x96

WT_BELL_RINGER            = 0x98
WT_BRAWLING               = 0x99
WT_MOUSE                  = 0x9a
WT_ATTACK_PARTY           = 0x9b


wt_rear_max_monster = nil
wt_rear_min_monster = nil
wt_rear_max_party = nil
wt_rear_min_party = nil
      
combat_avg_x, combat_avg_y, party_avg_x, party_avg_y = -1, -1, -1, -1
      
wt_front_target_actor = nil

wt_num_monsters_near = 0

g_update_volcano = false;

--Actor stats table
--[objnum] = {str,dex,int,hp,dmg,alignment,can talk,drops blood,?,?,?,lives in water,flies-immune to tremor,repel undead,poisonous,strength_based,double dmg from fire,immune to magic (fire only),immune to poison,undead and immune to death spells,immune to sleep spell,{spell table},{weapon table},{armor table},{treasure table},exp_related see actor_hit()}
actor_tbl = {
--Acid Slug
[364] = {5, 5, 2, 10, 1, ALIGNMENT_CHAOTIC, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, {}, {}, {}, {}, 0},
--Alligator
[429] = {20, 10, 3, 30, 10, ALIGNMENT_CHAOTIC, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, {}, {}, {}, {}, 6},
--Ant, Giant
[427] = {16, 15, 2, 10, 8, ALIGNMENT_CHAOTIC, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, {}, {}, {}, {}, 3},
--Avatar
[410] = {25, 25, 25, 30, 4, ALIGNMENT_GOOD, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Bat, Giant
[344] = {5, 25, 4, 5, 6, ALIGNMENT_CHAOTIC, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Peasant
[384] = {8, 8, 9, 6, 3, ALIGNMENT_CHAOTIC, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {38,34}, {185}, {}, 0},
--Bird
[356] = {1, 28, 4, 3, 1, ALIGNMENT_NEUTRAL, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
----Child
[381] = {8, 8, 9, 6, 2, ALIGNMENT_CHAOTIC, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Corpser
[357] = {17, 6, 3, 40, 15, ALIGNMENT_CHAOTIC, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, {}, {}, {}, {}, 0},
--Cow
[428] = {14, 7, 5, 10, 3, ALIGNMENT_NEUTRAL, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {}, {}, {129}, 0},
--Cyclops
[424] = {27, 8, 7, 40, 20, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {44,33,34}, {20,3,13}, {98}, 4},
--Daemon
[367] = {35, 26, 31, 100, 20, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 1, {17,128,34,80}, {}, {}, {}, 10},
--Deer
[350] = {11, 18, 5, 8, 2, ALIGNMENT_NEUTRAL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {129}, 0},
--Dog
[349] = {5, 16, 8, 6, 3, ALIGNMENT_NEUTRAL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Dragon
[411] = {40, 35, 27, 150, 30, ALIGNMENT_EVIL, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, {34,83,68,96,119}, {}, {}, {98,88,88}, 12},
--Drake
[369] = {22, 22, 13, 50, 10, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, {34,68}, {}, {}, {88,88}, 4},
--Woman 
[387] = {10, 14, 15, 8, 4, ALIGNMENT_NEUTRAL, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {38}, {185}, {88}, 0},
--Farmer 
[385] = {15, 15, 10, 8, 4, ALIGNMENT_NEUTRAL, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {105,101}, {17}, {88}, 0},
--Fighter
[376] = {20, 17, 11, 20, 6, ALIGNMENT_CHAOTIC, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {43,42}, {21,10,3,22}, {88,88}, 0},
--Gargoyle, Winged
[362] = {15, 32, 33, 50, 6, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1, {68,65,69}, {46,41,47,49}, {18,1}, {58}, 5},
--Gargoyle, Worker
[363] = {25, 19, 8, 30, 15, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {34,49,37}, {1,9,18,20}, {}, 10},
--Gazer
[355] = {2, 10, 21, 20, 1, ALIGNMENT_EVIL, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1, {20,68,80}, {}, {}, {}, 0},
--Ghost
[352] = {1, 10, 9, 20, 12, ALIGNMENT_EVIL, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1, {128,99}, {}, {}, {}, 0},
--Gremlin
[353] = {2, 26, 7, 5, 1, ALIGNMENT_CHAOTIC, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Guard ([U6 orig] STR 30: 0x3CEA:0x82 + 53, plan 112r)
[382] = {30, 30, 9, 100, 8, ALIGNMENT_EVIL, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {42,47}, {22,10,3}, {88}, 0},
--Headless
[370] = {19, 13, 8, 20, 12, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {34,36}, {17,9}, {88}, 2},
--Horse
[430] = {22, 27, 7, 15, 3, ALIGNMENT_NEUTRAL, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Horse with rider
[431] = {22, 27, 7, 15, 3, ALIGNMENT_NEUTRAL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Hydrae
[374] = {26, 11, 2, 50, 15, ALIGNMENT_CHAOTIC, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, {69,96,98,68}, {}, {}, {}, 0},
--Insects
[343] = {1, 40, 1, 1, 1, ALIGNMENT_CHAOTIC, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, {}, {}, {}, {}, 0},
--Jester
[383] = {14, 16, 12, 8, 4, ALIGNMENT_CHAOTIC, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {38,33}, {17}, {88}, 0},
--Lord British
[409] = {30, 30, 30, 255, 255, ALIGNMENT_GOOD, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {}, {}, {}, 30},
--Musician 
[386] = {12, 16, 14, 8, 4, ALIGNMENT_CHAOTIC, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {41,33,43}, {19,1,9}, {88,158}, 0},
--Mage
[378] = {10, 14, 22, 30, 4, ALIGNMENT_EVIL, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {17,34,20,49,68,80,69,83}, {38}, {17,1}, {58,98,88}, 0},
--Merchant 
[380] = {12, 12, 18, 8, 4, ALIGNMENT_EVIL, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {38,43}, {17,1}, {88}, 0},
--Mimic
[98] = {22, 9, 8, 30, 15, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 1, {18,80}, {}, {}, {98,98}, 5},
--Mongbat
[372] = {20, 27, 13, 30, 20, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, {}, {38,43,36,37}, {9,17,18}, {98,88}, 4},
--Mouse
[354] = {2, 25, 3, 5, 2, ALIGNMENT_NEUTRAL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Rabbit
[359] = {3, 9, 3, 5, 2, ALIGNMENT_NEUTRAL, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Rat, Giant
[342] = {5, 13, 4, 8, 6, ALIGNMENT_CHAOTIC, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, {}, {}, {}, {}, 0},
--Reaper
[347] = {21, 20, 16, 30, 20, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, {17,80,66,68}, {}, {}, {58,88}, 4},
--Rot Worm
[360] = {3, 17, 2, 5, 2, ALIGNMENT_CHAOTIC, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, {}, {}, {}, {}, 0},
--Scorpion, Giant
[426] = {13, 13, 3, 20, 8, ALIGNMENT_CHAOTIC, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, {}, {}, {}, {}, 3},
--Sea Serpent
[346] = {17, 17, 9, 70, 30, ALIGNMENT_EVIL, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, {34,83,51}, {}, {}, {}, 2},
--Sheep
[348] = {5, 10, 4, 6, 2, ALIGNMENT_NEUTRAL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {129}, 0},
--Ship
[412] = {30, 30, 30, 30, 30, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 30},
--Silver Serpent
[413] = {60, 21, 8, 200, 60, ALIGNMENT_CHAOTIC, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 15},
--Skeleton
[368] = {10, 14, 7, 20, 6, ALIGNMENT_EVIL, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 1, 1, 1, {}, {43,36,37,41,38}, {9,1}, {88}, 0},
--Slime
[375] = {6, 6, 2, 15, 4, ALIGNMENT_CHAOTIC, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 1, {}, {}, {}, {}, 0},
--Snake
[358] = {3, 7, 6, 5, 2, ALIGNMENT_CHAOTIC, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 1},
--Spider, Giant
[361] = {9, 11, 4, 10, 8, ALIGNMENT_CHAOTIC, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, {89}, {}, {}, {129}, 0},
--Squid, Giant
[345] = {24, 20, 8, 50, 20, ALIGNMENT_EVIL, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, {17,68}, {}, {}, {}, 0},
--Swashbuckler
[377] = {15, 18, 12, 15, 4, ALIGNMENT_CHAOTIC, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {43,41,33}, {19,1,9}, {88,88}, 0},
--Tangle Vine
[366] = {20, 25, 1, 30, 1, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, {}, {}, {}, {}, 4},
--Troll
[371] = {18, 14, 9, 15, 6, ALIGNMENT_EVIL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {37,36,43,41,34}, {9,18,1,19}, {98,88,88}, 4},
--Villager
[379] = {11, 12, 12, 8, 4, ALIGNMENT_CHAOTIC, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, {}, {43,33}, {17}, {88}, 0},
--Wisp
[373] = {1, 40, 20, 40, 1, ALIGNMENT_CHAOTIC, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 1, 1, {20,69,129}, {}, {}, {}, 0},
--Wolf
[351] = {8, 16, 8, 8, 4, ALIGNMENT_CHAOTIC, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--TV Flower
[365] = {20, 5, 1, 30, 1, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1, {20}, {}, {}, {}, 4},
--Skiff
[414] = {20, 20, 20, 20, 20, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 20},
--Raft
[415] = {10, 10, 10, 10, 10, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 10},
--Balloon
[423] = {10, 10, 10, 10, 10, ALIGNMENT_CHAOTIC, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 10},
--Cat
[388] = {4, 18, 8, 6, 2, ALIGNMENT_NEUTRAL, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0},
--Sinjen (Yew Stocks guy)
[263] = {11, 12, 12, 8, 4, ALIGNMENT_CHAOTIC, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, {}, {}, 0}
}

monster_inv_food = { 129, 133, 128 } --portion of meat, ham, loaf of bread

function actor_put_to_sleep(actor)
	-- [U6 orig] status4 + 2B5A4, including actor0/dead and the pre-dismount dead capture.
	return Actor.u6_sleep(actor)
end

function actor_can_turn_invisible(obj_n)

	if obj_n < 0x1aa and obj_n ~= 0x19b and obj_n ~= 0x176 and obj_n ~= 0x19d and obj_n ~= 0x177 then --giant scorpion, dragon, hydra, silver serpent, slime
		return true
	end

	return false
end

-- [U6 orig] FUN_2aff_0482 (ours 0x2B472). All 9 original call sites pass (target, caster): sleep 0x21B90,
-- [U6 orig] damage spells 0x21CB4, charm 0x21D63, kill 0x21E06, slime 0x233B4, fear 0x23A6A, 0x23AD5 (x2),
-- [U6 orig] confuse 0x23CBD. Rule: resisted <=> (int_adj(target)/2 + 15 - int_adj(caster)) > rand(1..30),
-- [U6 orig] so a clever TARGET resists more and a clever CASTER overcomes more. nuvie had the two roles
-- [U6 orig] swapped in this formula (docs/plan/12 G1). int_adj (0x2B448): int, -3 when cursed, min 1.
-- returns true if the defender RESISTS (every caller treats true as spell failure)
function actor_int_check(defender, attacker)

   if is_god_mode_enabled() then
      if defender.in_party then
        return true
      end
      if attacker.in_party then
        return false
      end
   end
   if (math.floor(actor_int_adj(defender) / 2) + 15) - actor_int_adj(attacker) > math.random(1, 30) then
      return true -- defender resisted
   end
   
   return false
-- if((actor1_int_adj / 2 + 15) - actor2_int_adj > random(1,30))
--return 

end

-- [U6 orig] plan 131 U12: the status bit 0x80 - record 0 has it while it is the vehicle the party is aboard (0x2722E writes 0xC0);
-- nuvie's actor 0 leaves it out (U6ObjListBridge::vehicle_rec0_stats)
local function u6_party_bit(actor)
   if actor.in_party == true then return true end
   if actor.actor_num ~= 0 or not u6_is_aboard() then return false end
   local n = actor.obj_n
   return n == 0x19c or n == 0x19e or n == 0x19f or n == 0x1a7
end

function subtract_movement_pts(actor, pts)
   if actor.obj_n == 0x1af then pts = math.floor(pts / 2) end --if horse with rider
    
   -- [U6 orig] 0x26CC4 (FUN_25d7_0f54): after the rider halving, if (timer[10] (objlist 0x1C0D) == 0 or the
   -- [U6 orig] actor is not in the party) then { if timer[7] (objlist 0x1C0A) != 0 and the actor is EVIL or
   -- [U6 orig] CHAOTIC then pts = pts * 2 } else pts = pts / 2; then minimum 1. No spell in the shipped game
   -- [U6 orig] is known to set timers 7/10 (only the generic decrement at 0x13305:33 writes them), so this
   -- [U6 orig] normally changes nothing, but it is the original rule.
   if timer_get(10) == 0 or not u6_party_bit(actor) then
      if timer_get(7) ~= 0 and (actor.align == ALIGNMENT_EVIL or actor.align == ALIGNMENT_CHAOTIC) then
         pts = pts * 2
      end
   else
      pts = math.floor(pts / 2)
   end
   
   if pts < 1 then pts = 1 end
   
   actor.mpts = actor.mpts - pts

   -- [U6 orig] plan 109i-42 §228: a selected Avatar is raised inside the hit (0x2C2E5 -> 0x2A8DA; nuvie: after the
   -- [U6 orig] action's cost); an unselected one waits for the loop's 0x2A8DA (0x2ADFF after the worktype, 0x2AB7A)
   if g_avatar_died == true and g_avatar_died_selected then
      if actor_avatar_death() == false then return false end
   end
end

-- [U6 orig] nuvie direction -> original direction code (0 N, 1 NE, 2 E .. 7 NW), for actor.move_dir
local u6_orig_dir = {[DIR_NORTH]=0, [DIR_NORTHEAST]=1, [DIR_EAST]=2, [DIR_SOUTHEAST]=3,
                     [DIR_SOUTH]=4, [DIR_SOUTHWEST]=5, [DIR_WEST]=6, [DIR_NORTHWEST]=7}
-- [U6 orig] the original direction code -> nuvie direction (the inverse of u6_orig_dir)
local u6_nuvie_dir = {[0]=DIR_NORTH, [1]=DIR_NORTHEAST, [2]=DIR_EAST, [3]=DIR_SOUTHEAST,
                      [4]=DIR_SOUTH, [5]=DIR_SOUTHWEST, [6]=DIR_WEST, [7]=DIR_NORTHWEST}

-- [U6 orig] plan 126: 0x28F67 - the square the actor stands on (terrain and every record over it) and 5
function subtract_map_movement_pts(actor)
   subtract_movement_pts(actor, Actor.u6_walk_cost(actor))
end

-- [U6 orig] ds:17B2 - a party member may step onto another member's square; 0 only inside 0x29317
unk_30A72 = 1

function actor_move(actor, direction, flag)
   ----dgb("actor_move("..actor.name..", "..direction_string(direction)..", "..flag..") actor("..actor.x..","..actor.y..")\n");
   local x,y,z = actor.x, actor.y, actor.z
   if direction == DIR_NORTH then y = y - 1 end
   if direction == DIR_SOUTH then y = y + 1 end
   if direction == DIR_EAST then x = x + 1 end
   if direction == DIR_WEST then x = x - 1 end
   -- [U6 orig] 0x29046 steps an odd (diagonal) direction too, by ds:1A2 / ds:1AA (plan 102d; 0x291E0 is the other rule)
   if direction == DIR_NORTHEAST then x = x + 1; y = y - 1 end
   if direction == DIR_SOUTHEAST then x = x + 1; y = y + 1 end
   if direction == DIR_SOUTHWEST then x = x - 1; y = y + 1 end
   if direction == DIR_NORTHWEST then x = x - 1; y = y - 1 end
   
   -- [U6 orig] 0x29046 turns after the relocation: the step direction into the movement flags, ds:17A3 = 1, then the
   -- [U6 orig] facing 0x263D4 (Actor.u6_face, plan 102a; a failed step does not turn). A silver serpent's relocation
   -- [U6 orig] (0x1B26F) tests the old head frame; the facing has no serpent branch (nuvie still turns it afterwards).
   local serpent = actor.obj_n == 0x19d
   -- [U6 orig] plan 126: 0x2905A - the cost comes first, a refused step costs it too
   subtract_map_movement_pts(actor)
   -- [U6 orig] plan 126: 0x2908E..0x290C5 - in combat mode a member steps no further than 8 squares from the centre
   if actor.in_party == true and party_is_in_combat_mode() then
      local cx, cy = u6_view_centre()
      if math.abs(cx - x) > 8 or math.abs(cy - y) > 8 then return 0 end
   end
   local did_move = Actor.move(actor, x, y, z)
   if not did_move and not actor.relocation_refused and unk_30A72 ~= 0 and actor.in_party == true and Actor.u6_step_probe(actor, x, y, z, true) then
      did_move = Actor.u6_step_over(actor, x, y, z)
   end
   -- [U6 orig] 0x29046 does not look at the relocation result once can_move_to has passed: a refused serpent
   -- [U6 orig] step still counts as a step (direction recorded, frame turned, 1 returned).
   -- [U6 orig] plan 109 §409: the same for a cut actor record without a list predecessor (0x1B26F fails, 0x290F6 untested)
   local counted = did_move or actor.relocation_refused
   if serpent and counted then Actor.u6_serpent_turned(actor, direction, did_move) end -- plan 102d: 0x1A17E's frames
      
   if counted then
      if u6_orig_dir[direction] ~= nil then actor.move_dir = u6_orig_dir[direction] end -- [U6 orig] 0x29046:27-29 records the step direction
      if not serpent and u6_orig_dir[direction] ~= nil then Actor.u6_face(actor, u6_orig_dir[direction], true) end
      if did_move and actor.obj_n == 0x177 then slime_update_frames() end
      ----dgb("actor_move() did move actor("..actor.x..","..actor.y..")\n");
   end
   
   return counted and 1 or 0
end

function actor_move_diagonal(actor, x_direction, y_direction)
   if actor.obj_n == 0x19d then return 0 end -- [U6 orig] 0x291E0 (0x291F6): a silver serpent never steps diagonally
   local x,y,z = actor.x, actor.y, actor.z
   local direction
   
   if y_direction == DIR_NORTH then
      y = y - 1
      direction = x_direction == DIR_EAST and DIR_NORTHEAST or DIR_NORTHWEST
   end
   if y_direction == DIR_SOUTH then
      y = y + 1
      direction = x_direction == DIR_EAST and DIR_SOUTHEAST or DIR_SOUTHWEST
   end
   if x_direction == DIR_EAST then
      x = x + 1
      direction = y_direction == DIR_NORTH and DIR_NORTHEAST or DIR_SOUTHEAST
   end
   if x_direction == DIR_WEST then
      x = x - 1
      direction = y_direction == DIR_NORTH and DIR_NORTHWEST or DIR_SOUTHWEST
   end

   ----dgb("actor_move_diagonal("..actor.name..", "..direction_string(direction)..")\n");
   -- [U6 orig] plan 126: 0x29211 - the cost first; then one of the two squares beside the diagonal must let the actor in (ds:17B2 = 1)
   subtract_map_movement_pts(actor)
   if not Actor.u6_step_probe(actor, x, actor.y, z, true) and not Actor.u6_step_probe(actor, actor.x, y, z, true) then unk_30A72 = 0 return 0 end
   unk_30A72 = 0
   -- [U6 orig] 0x291E0 turns only after a step, to (d1 + d2) >> 1 / 7 (plan 102a; nuvie turned to y_direction first)
   local did_move = Actor.move(actor, x, y, z)
   -- [U6 orig] plan 109 §409: 0x291E0 does not test 0x1B26F's return either (0x292D9) - a cut actor record without a list
   -- [U6 orig] predecessor stays, the step counts (a serpent's refusal here is left as it was)
   local counted_d = did_move or (actor.relocation_refused and actor.obj_n ~= 0x19d)
   
   if counted_d then
      ----dgb("did move\n");
      if u6_orig_dir[direction] ~= nil then actor.move_dir = u6_orig_dir[direction] end -- [U6 orig] 0x291E0:38-40 records the step direction
      if u6_orig_dir[direction] ~= nil then Actor.u6_face(actor, u6_orig_dir[direction], true) end
      if actor.obj_n == 0x177 then slime_update_frames() end

      --dgb("set dir = "..direction_string(direction).." y_dir ="..direction_string(y_direction).." ")
   end
   
   return counted_d and 1 or 0
end

-- [U6 orig] 0x13305 -> 0x12F9B (plan 109i-14): with the shadow list the original selector (u6_standing_hazard), else Lua's
function actor_standing_dmg(actor)
	local r = u6_standing_hazard(actor)
	if r == nil and actor.z > 5 then return true end -- plan 109i-42-2a: a parked record (level 0xF) has no map square
	if r == nil then return actor_map_dmg(actor, actor.x, actor.y, actor.z) end
	return r
end

function actor_map_dmg(actor, map_x, map_y, map_z)
	local obj_n = actor.obj_n
	local actor_type = actor_tbl[obj_n]

	if actor.alive == false or actor.hit_flag == true then
		return
	end

	if obj_n ~= 0x1a7 and obj_n ~= 0x19e and obj_n ~= 0x19f and obj_n ~= 0x19c --balloon, skiff, raft, ship, immune to map dmg
	   and (actor_type == nil or actor_type[13] == 0) and actor.protected == false and actor.in_vehicle == false then
		local map_tile = map_get_dmg_tile_num(map_x, map_y, map_z)
		if map_tile ~= nil then
			if actor_tile_dmg(actor, map_tile) == false then return false end
			
			if map_tile == 732 then
				local trap_obj = map_get_obj(map_x, map_y, map_z, 0xad) --trap
				if trap_obj ~= nil then
					trap_obj.invisible = false
				end
			end
		end
	end
end

-- [U6 orig] 0x12CCD (plan 109i): MF8 before dead, per-effect protection/immunity, and original RNG order.
-- Hit/wake/sleep callbacks are the following 109i stage; the 0x12CB6 flushes sit where 0x12CCD calls them (plan 109i-12).
function actor_tile_dmg(actor, map_tile)
		u6_sched_live("code", "tile") -- plan 113s S3: 0x12CCD
		if is_god_mode_enabled() and actor.in_party then
			return
		end
		local obj_n = actor.obj_n
		local actor_type = actor_tbl[actor.obj_n]
		local dmg = 0
		local random = math.random
		-- [U6 orig] plan 109 §383 (F4c-1 A): a member whose record a block read made a contained object - 0x12CCD reads the
		-- [U6 orig] record: its word (the object's) for the type index / flags and the 0x169 / 0x16E tests, its children for
		-- [U6 orig] the boots, its flag 0x40 for 0x2B3D7; status and STR are the member's. Effects that write the word or
		-- [U6 orig] go through a lethal 0x2C2E5 are not translated: a typed stop (§386: a non-lethal hit is translated)
		local a_word, a_sleep_imm, a_poison_imm, a_fire_imm, a_fire_x2, a_boots, a_cursed = u6_f4c_a(actor)
		local a_mode = a_word ~= nil
		if a_mode then obj_n = a_word; actor_type = nil end
		if map_tile ~= nil then
			actor.hit_flag = true
			if actor.alive == false then return end
			if map_tile == 564 then
				--web
				if actor.protected == false then
					local str = actor_str_adj(actor)
					if a_mode then str = actor.str; if a_cursed then str = (str <= 3) and 1 or (str - 3) end end
					-- [U6 orig] 0x12D93-0x12DBD: even a giant spider consumes the STR/roll before its type exception.
					if str < random(1, 0x1e) and obj_n ~= 0x169 then
						actor.paralyzed = true
						print("`"..Actor.u6_name(actor).." is stuck in a web!\n") -- [U6 orig] 0x12DC8: 0x1D15C's name (plan 109i-42 §157)
					end
				end
			elseif (map_tile >= 2 and map_tile <= 5) or map_tile == 1165 then --swamp tiles or poison field.
				--poison
				local swamp_boots = false
				if map_tile ~= 1165 then
					-- [U6 orig] 0x12DE6: direct readied 0x1C records, any frame/quality, before the protected check.
					if a_mode then swamp_boots = a_boots else
					for obj in actor_inventory(actor, false) do
						if obj.obj_n == 0x1c and obj.readied == true then swamp_boots = true; break end
					end
					end
				end
				if swamp_boots == false then
					if actor.protected == false and (actor_type == nil or actor_type[19] == 0) and not (a_mode and a_poison_imm) and actor.poisoned == false then --19 immune to poison
						-- (§392: 0x2C20F wakes a sleeper by writing the record's word - the object's here; Actor.u6_hit does)
						print("`"..Actor.u6_name(actor).." poisoned!\n") -- [U6 orig] 0x12E53, "`%s poisoned!\n": 0x1D15C's name (plan 109i-42 §157)
						if u6_effects_flush(true) == false then return false end -- [U6 orig] 0x12CB6 (plan 109i-12)
						if not Actor.u6_hit(actor) then return false end -- 0x12CB6 remains a following stage
						actor.poisoned = true -- 0x12CCD: message, hit/wake, then poison
						u6_set_033a() -- [U6 orig] plan 109 §513 2b-4a: 0x12E78-0x12E7D - flag 8, then 033A = 1
					end
				end
			elseif (map_tile >= 220 and map_tile <= 223) or map_tile == 890 or map_tile == 1124 or map_tile == 1125 or map_tile == 1130 or map_tile == 1131 or map_tile == 1164 or map_tile == 1193 then
				--fire
				-- [U6 orig] 0x12E85: protection and type flags bit 3 reject before consuming any roll.
				if actor.protected or (actor_type ~= nil and actor_type[18] == 1) or (a_mode and a_fire_imm) then return end
				if map_tile == 1164 then
					dmg = random(1, 0x1e)
				else
					dmg = random(1, 8)
				end
				if (actor_type ~= nil and actor_type[17] == 1) or (a_mode and a_fire_x2) then --double damage from fire
					dmg = dmg * 2
				end
				if u6_effects_flush(true) == false then return false end -- [U6 orig] 0x12CB6 (plan 109i-12)
				
				local _, hit_ok = actor_hit(actor, dmg, nil)
				return hit_ok

			elseif map_tile == 732 or map_tile == 1010 then
				--trap, log saw

				if actor.protected == false then
					if u6_effects_flush(true) == false then return false end -- [U6 orig] 0x12CB6 (plan 109i-12)
					local _, hit_ok = actor_hit(actor, random(1, 0x1e), nil)
					return hit_ok
				end

			elseif (map_tile >= 1458 and map_tile <= 1463) then
				if actor.protected == false and obj_n ~= 0x16e then --tangle vine
					if u6_effects_flush(true) == false then return false end -- [U6 orig] 0x12CB6 (plan 109i-12)
					local _, hit_ok = actor_hit(actor, random(1, 8), nil)
					return hit_ok
				end
			elseif map_tile == 562 or map_tile == 731 then
				--force field, spikes
				if actor.protected == false then
					if u6_effects_flush(true) == false then return false end -- [U6 orig] 0x12CB6 (plan 109i-12)
					local _, hit_ok = actor_hit(actor, random(1, 8), nil)
					return hit_ok
				end
					
			elseif map_tile == 1167 then
				--sleepfield
				if actor.protected == false and (actor_type == nil or actor_type[21] == 0) and not (a_mode and a_sleep_imm) and actor.asleep == false then --21 immune to sleep spell
					if u6_effects_flush(true) == false then return false end -- [U6 orig] 0x12CB6 (plan 109i-12)
					if Actor.u6_hit(actor, true) == false then return false end
					if actor_put_to_sleep(actor) == false then return false end
				end
			end
		end

end

function actor_get_max_magic_points(actor)
   local obj_n = actor.obj_n -- [U6 orig] plan 125: 0x2B549 - the record's type as it is now (0x1AF on a horse: none)
   if obj_n == 410 then --avatar
      return actor.int * 2
   end
   
   if obj_n == 378 then --mage
      return actor.int
   end
   
   if obj_n == 377 or obj_n == 386 then --swashbuckler, musician
      return math.floor(actor.int/2)
   end
   
   return 0
end

function actor_str_adj(actor)
   
   local str = actor.str

   if actor.cursed == false then return str end
   
   if str <= 3 then
      return 1
   end
   
   return str - 3
end

function actor_dex_adj(actor)
   
   local dex = actor.dex
   if actor.cursed == true then
      if dex <= 3 then
         dex = 1
      else
         dex = dex - 3
      end
   end
        
   -- [U6 orig] 0x2B401 (plan 109i-42 §140): the time stop byte ds:2C6A (timer 14) is read live and spares a party
   -- [U6 orig] member (status 0x80); a sleeping actor (status 4) is 1 either way.
   if (is_time_stopped() and actor.in_party == false) or actor.asleep == true then
     dex = 1
   end
   
   return dex
end

function actor_int_adj(actor)
   local int = actor.int

   if actor.cursed == true then
     int = int - 3
     if int < 1 then int = 1 end -- [U6 orig] 0x2B448: the minimum under the curse only
   end
   
   return int
end

--
-- actor_combat_hit_check(attacker, foe, weapon_obj)
--

function actor_combat_hit_check(attacker, foe, weapon_obj)

   if foe == nil then return false end
	if is_god_mode_enabled() and attacker.in_party then
		return true
	end
	if foe.luatype ~= "actor" or weapon_obj.obj_n == 48 then --48 glass sword
      --dgb(foe.luatype)
		return true
	end

	local use_str = false
	local obj_n = weapon_obj.obj_n

	if weapon_obj == attacker then
		if actor_tbl[obj_n] ~= nil and actor_tbl[obj_n][16] == 1 then --actor uses strength ([U6 orig] plan 112q: 2C8BF.c 17 - no such type: 2CEA:0240 = 0x6000, dexterity)
			use_str = true
		end
	else
		if obj_n == 4 or obj_n == 34 or obj_n == 39 or obj_n == 44 then --spiked helm, club, mace, two-handed hammer
			use_str = true
		end
	end
   
   local attack_role
   
   if use_str then
      attack_role = actor_str_adj(attacker)
   else
      attack_role = actor_dex_adj(attacker)
   end
   
   local foe_dex = actor_dex_adj(foe)
   local roll = math.random(1,30)
   
   --dgb("foe_dex = "..foe_dex.." attack_role = "..attack_role.." random(1,30) = "..roll.."\n\n")
   
   -- [U6 orig] 0x2C8BF (plan 109i-42 §140): r = 0x3B8F9(30, 1); 0x2C96C `cmp r, (d + 30 - a) / 2; jl miss` - a miss only
   -- [U6 orig] when r is below the half (C division towards 0; with a negative numerator no roll misses either way)
   if math.floor((foe_dex + 30 - attack_role) / 2) > roll then
      return false
   end
   
   return true
end

--
-- actor_init(actor)
--

-- [U6 orig] plan 112r: 0x363E9 for an object record: the type's stats in actor_init's random order, then its equipment (0x3600E)
function u6_omon_stats(obj_n)
	local b = actor_tbl[obj_n]
	if b == nil then return 10, 10, 10, 30, 0x20 end
	local str = actor_randomise_stat(b[1])
	local dex = actor_randomise_stat(b[2])
	local int = actor_randomise_stat(b[3])
	local hp = actor_randomise_stat(b[4])
	return str, dex, int, hp, ((b[6] - 1) % 4) * 32
end

function u6_omon_things(rec, obj_n, budget)
	local b = actor_tbl[obj_n]
	if b == nil then return end
	local monster_idx = -1
	if obj_n == 364 then monster_idx = 0 elseif obj_n == 362 then monster_idx = 0x13 end
	local items, a0aa_or = u6_monster_equipment(monster_idx, b[22], b[23], b[24], b[25], math.random, budget)
	if a0aa_or ~= 0 then u6_alias_a0aa_or(a0aa_or) end
	local made = {}
	for k, it in ipairs(items) do
		made[k] = u6_omon("thing", it.parent ~= 0 and made[it.parent] or rec, it.obj_n, it.frame_n, it.qword, it.flags)
		if made[k] == nil or made[k] < 0 then return end
	end
end

g_actor_copied = false -- plan 125: the next actor_init is for a record 0x2C14F copies over (nothing is rolled); once

function actor_init(actor, alignment, from_egg)

 local actor_base = actor_tbl[actor.obj_n]
 if g_actor_copied then actor_base = nil g_actor_copied = false end
 if actor_base ~= nil then
 
   actor.str = actor_randomise_stat(actor_base[1])
   actor.dex = actor_randomise_stat(actor_base[2])
   actor.int = actor_randomise_stat(actor_base[3])
   local hp = actor_randomise_stat(actor_base[4])
   actor.hp = hp
   actor.level = math.floor((hp % 256 + 29) / 30) -- [U6 orig] 0x363E9 reads the byte it has stored (plan 112r)
   actor.align = actor_base[6]
 else
   actor.str = 10
   actor.dex = 10
   actor.int = 10
   actor.hp = 30
   actor.level = 1
   --actor.status = 32
 end
 
   if alignment ~= nil and alignment ~= ALIGNMENT_DEFAULT then
      actor.align = alignment
   end
   
   actor.wt = 8
   actor.combat_mode = 8
   actor.magic = actor_get_max_magic_points(actor)
   actor.mpts = actor.dex
   actor.exp = 100
   
	if actor.obj_n == 0x16d and from_egg ~= true then --tangle vine pod. Add tangle vines. [U6 orig] eggs grow them in 0x366B0 (U6EggHatch)
		local actor_x = actor.x
		local actor_y = actor.y
		local actor_z = actor.z
		local a

    	if map_can_put(actor_x + 1, actor_y, actor_z) then
    		a = Actor.new(0x16e, actor_x + 1, actor_y, actor_z, actor.align, WT_TANGLE)
    		if a ~= nil then a.direction = DIR_EAST; a.move_dir = 2 end -- plan 109i-42 §219i/j: the hatch's movement bits
    	end
     	if map_can_put(actor_x - 1, actor_y, actor_z) then
     		a = Actor.new(0x16e, actor_x - 1, actor_y, actor_z, actor.align, WT_TANGLE)
     		if a ~= nil then a.direction = DIR_WEST; a.move_dir = 6 end -- plan 109i-42 §219i/j: the hatch's movement bits
     	end 
     	if map_can_put(actor_x, actor_y + 1, actor_z) then
     		a = Actor.new(0x16e, actor_x, actor_y + 1, actor_z, actor.align, WT_TANGLE)
     		if a ~= nil then a.direction = DIR_SOUTH; a.move_dir = 4 end -- plan 109i-42 §219i/j: the hatch's movement bits
     	end  
		if map_can_put(actor_x, actor_y - 1, actor_z) then
     	   	a = Actor.new(0x16e, actor_x, actor_y - 1, actor_z, actor.align, WT_TANGLE)
     	   	if a ~= nil then a.direction = DIR_NORTH; a.move_dir = 0 end -- plan 109i-42 §219i/j: the hatch's movement bits
     	end    	
	end
   
 if actor_base ~= nil then
   -- [U6 orig] equipment = 0x3600E (u6_monster_equipment in u6/actor_equip.lua, checked against the original code):
   -- spell charges, then weapons / armour / treasure where list entry i is given with chance 1 in 2^i, chest
   -- contents, ammunition. The original's quantity word is qty | quality << 8 (gold: a 16-bit quantity); the original
   -- creates weapons and the chest's effect with quantity 0, kept as 0 except for stackables (nuvie needs >= 1).
   local monster_idx = -1 -- only index 0 (acid slug) and 0x13 (gargoyle) matter in 0x3600E
   if actor.obj_n == 364 then monster_idx = 0 elseif actor.obj_n == 362 then monster_idx = 0x13 end
   -- [U6 orig] plan 109i-40d2e: with the shadow list the records the pool still has after the bodies (u6_construct_budget)
   local items, a0aa_or = u6_monster_equipment(monster_idx, actor_base[22], actor_base[23], actor_base[24], actor_base[25], math.random, u6_construct_budget(actor))
   if a0aa_or ~= 0 then u6_alias_a0aa_or(a0aa_or) end
   local made = {}
   for k, it in ipairs(items) do
      local obj = Obj.new(it.obj_n, it.frame_n)
      if it.obj_n == 0x58 then
         obj.qty = it.qword
         obj.quality = 0
      else
         obj.qty = it.qword % 256
         obj.quality = math.floor(it.qword / 256)
      end
      if obj.qty == 0 and obj.stackable and it.obj_n ~= 0x151 then -- (the chest's effect keeps its 0: plan 112s)
         obj.qty = 1
      end
      obj.status = it.flags
      made[k] = obj
      if it.parent ~= 0 then
         Obj.moveToCont(obj, made[it.parent])
      else
         Actor.inv_add_obj(actor, obj)
         -- [U6 orig] 0x3600E creates weapons / armour (0x39) and spell charges (0x38 | 2) readied (0x18); nuvie keeps the
         -- [U6 orig] ones without a slot readied too (plan 109i-42 §155 / §153)
         if bit32.band(it.flags, 0x18) == 0x18 then
            Actor.inv_ready_obj(actor, obj)
         end
      end
      -- [U6 orig] 0x1A968 creates every record with 0x20 (temporary); inv_add_obj clears it, so set it again: a
      -- cleaned-up monster's equipment spilled on the map (0x1AC65) is then removed by the same cleanup (0x1AE6A)
      obj.temporary = true
   end
 end
end

-- [objectnum] = range
   g_range_weapon_tbl = {
      [40] = 2, -- morning star
      [47] = 2, -- halberd
      [38] = 3, -- dagger
      [83] = 5, -- flask of oil
      [33] = 4, -- sling
      [37] = 3, -- throwing axe
      [36] = 4, -- spear
      [41] = 5, -- bow
      [42] = 7, -- crossbow
      [57] = 7, -- spellbook
      [336] = 5, -- charge
      [49] = 5, -- boomerang
      [50] = 7, -- triple crossbow
      [412] = 5, -- ship
      [91] = 4, -- Zu Ylem
      [54] = 7, -- magic bow
      [79] = 7, -- lightning wand
      [80] = 7, -- fire wand
   }

-- [U6 orig] 0x2D33F-0x2D36F: the weapons that are ranged at any distance (plan 99)
g_u6_ranged_weapon = { [0x21] = true, [0x25] = true, [0x29] = true, [0x2a] = true, [0x31] = true, [0x53] = true,
                       [0x32] = true, [0x5b] = true, [0x4f] = true, [0x50] = true }

local projectile_weapon_tbl = 
{
--obj_n = {tile_num, initial_tile_rotation, speed, rotation_amount}
[33] = {398, 0, 2, 0}, -- sling
[36] = {547, 45,3, 0}, -- spear
[37] = {548, 0, 2, 10}, -- throwing axe
[38] = {549, 0, 2, 10}, -- dagger
[41] = {566, 90,4, 0}, -- bow
[42] = {567, 90,4, 0}, -- crossbow
[49] = {560, 0, 4, 10}, -- boomerang
[83] = {601, 0, 2, 0}, -- flask of oil
[50] = {567, 90,4, 0}, -- triple crossbow
[412] = {399, 0,2, 0}, -- ship
[91] = {612, 0, 2, 10}, -- Zu Ylem
[54] = {566, 90,4, 0}, -- magic bow
[79] = {392, 0, 2, 0}, -- lightning wand
[80] = {393, 0, 2, 0}, -- fire wand
}

weapon_dmg_tbl = {
[4] = 4, --spiked helm
[33] = 6, --sling
[34] = 8, --club
[35] = 8, --main gauche
[36] = 10, --spear
[37] = 10, --throwing axe
[38] = 6, --dagger
[39] = 15, --mace
[40] = 15, --morning star
[41] = 10, --bow
[42] = 12, --crossbow
[43] = 15, --sword
[44] = 20, --two-handed hammer
[45] = 20, --two-handed axe
[46] = 20, --two-handed sword
[47] = 30, --halberd
[49] = 8, --boomerang
[50] = 12, --triple crossbow
[48] = 255, --glass sword
[13] = 4, --spiked shield
[221] = 90, --cannon
[83] = 4, --flask of oil
[54] = 20, --magic bow
[109] = 2, --rolling pin
[100] = 6, --scythe
[101] = 4, --pitchfork
[103] = 4, --pick
[104] = 4, --shovel
[105] = 4, --hoe
[113] = 4, --cleaver
[114] = 4, --knife
[141] = 4, --decorative sword
[412] = 30, --ship
[91] = 0, --Zu Ylem
[78] = 4, --staff
[79] = 30, --lightning wand
[80] = 20, --fire wand
}

armour_tbl =
{
[1] = 1, --leather helm
[2] = 2, --chain coif
[3] = 3, --iron helm
[4] = 3, --spiked helm
[5] = 2, --winged helm
[6] = 2, --brass helm
[7] = 3, --Gargoyle Helm
[8] = 5, --magic helm
[9] = 2, --wooden shield
[10] = 3, --curved heater
[11] = 3, --winged shield
[12] = 3, --kite shield
[13] = 2, --spiked shield
[14] = 2, --black shield
[15] = 4, --door shield
[16] = 5, --magic shield
[17] = 1, --cloth armour
[18] = 2, --leather armor
[19] = 3, --ring mail
[20] = 4, --scale mail
[21] = 5, --chain mail
[22] = 7, --plate mail
[23] = 10, --magic armour
[35] = 1, --main gauche
[24] = 2, --spiked collar
[256] = 5, --protection ring
}

function get_weapon_dmg(weapon_obj_n)
   local dmg = weapon_dmg_tbl[weapon_obj_n]
   
   if dmg == nil and actor_tbl[weapon_obj_n] ~= nil then
      dmg = actor_tbl[weapon_obj_n][5]
   end
   
   return dmg
end

function actor_get_ac(actor)

   local ac = 0
   local obj
     
   for obj in actor_inventory(actor) do
      if obj.readied then
      
         local armour = armour_tbl[obj.obj_n]
         if armour ~= nil then
            ac = ac + armour
         end
      end
   end

   if actor.cursed == true then
      ac = ac - 3
   end
   
   if actor.protected == true then
      ac = ac + 3
   end
   
   return ac
end

function actor_select_obj_from_tbl(actor, obj_list_tbl)
	local obj
	local selected_obj = nil
	local random = math.random
	for obj in actor_inventory(actor) do
		if obj_list_tbl[obj.obj_n] ~= nil then
			if selected_obj == nil or random(0, 1) ~= 0 then -- [U6 orig] 0x2CAD9: a later one replaces the choice on 1 (plan 126)
				selected_obj = obj
			end
		end
	end
	
	return selected_obj
end

-- [U6 orig] plan 126: 0x2CF8D / 0x2CFD3 - 0x1AC65 on the thing's record, no unready before it
local function actor_u6_lose_obj(actor, obj)
	if u6_model_active() then return u6_f4c_a_child_vanish(obj) end
	Actor.inv_remove_obj(actor, obj)
	return true
end

function acid_slug_dissolve_item(target_actor)
	local acid_slug_items = { [0x2] = 1,
	[0x3] = 1,
	[0x4] = 1,
	[0x5] = 1,
	[0x7] = 1,
	[0x0A] = 1,
	[0x0B] = 1,
	[0x0C] = 1,
	[0x0D] = 1,
	[0x0F] = 1,
	[0x13] = 1,
	[0x14] = 1,
	[0x15] = 1,
	[0x16] = 1,
	[0x23] = 1,
	[0x26] = 1,
	[0x2B] = 1,
	[0x71] = 1,
	[0x72] = 1 }
	
	local obj = actor_select_obj_from_tbl(target_actor, acid_slug_items)
	
	if obj ~= nil then
		if play_sfx(SFX_SLUG_DISSOLVE, true, true) == false then return false end -- plan 109i-23: a refused checked wait stops here
		print("A slug dissolves "..Actor.u6_name(target_actor).."'s "..u6_obj_name(obj).."!\n") -- [U6 orig] 0x2CF57 / 0x2CF6B: 0x1D15C's names (plan 109i-39b, 109i-42 §157)
		if not actor_u6_lose_obj(target_actor, obj) then return false end
		obj = nil
	end
end

function gremlin_steal_item(target_actor)
	local gremlin_items = { [0x80] = 1,
	[0x81] = 1,
	[0x82] = 1,
	[0x83] = 1,
	[0x84] = 1,
	[0x85] = 1,
	[0x87] = 1,
	[0xD1] = 1,
	[0xD2] = 1,
	[0xD3] = 1 }
	
	local obj = actor_select_obj_from_tbl(target_actor, gremlin_items)
	
	if obj ~= nil then
		if play_sfx(SFX_FAILURE, true, true) == false then return false end -- plan 109i-23: a refused checked wait stops here
		print("`"..Actor.u6_name(target_actor).." has been robbed!\n") -- [U6 orig] 0x2CFB5, "`%s has been robbed!\n": 0x1D15C's name (plan 109i-42 §157)
		if not actor_u6_lose_obj(target_actor, obj) then return false end
		obj = nil
	end
end

g_take_hit_depth = 0 -- plan 109i-42 §229: inside actor_take_hit's hit
function actor_take_hit(attacker, defender, max_dmg)
   -- [U6 orig] plan 126 G11: 0x2CD26 takes the name first; 0x2C2E5 takes a dead companion out of the roster (its type's name then)
   local actor_name = defender.luatype == "actor" and Actor.u6_name(defender) or nil
   if attacker.obj_n == 357 then --corpser
      attacker.frame_n = 1 --reveal corpser.
   end
   if max_dmg == -1 then
      max_dmg = 1
   elseif max_dmg > 1 and max_dmg ~= 255 then
      max_dmg = math.random(1, max_dmg)
   end
   
   local ac
   local defender_type = defender.luatype
   if defender_type == "actor" then
      ac = actor_get_ac(defender)
      if max_dmg ~= 255 and ac > 0 then
         max_dmg = max_dmg - math.random(1, ac)
      end
      --dgb("\nac = "..ac.."\n")
   else
      ac = 0 --object
   end
   if is_god_mode_enabled() then
     if defender_type == "actor" and defender.in_party then
--        print("`"..defender.name.." grazed.\n")
        return
     elseif attacker.in_party then
        max_dmg = 255
     end 
   end
   if max_dmg > 0 then
      if defender_type == "actor" and defender.wt > 1 and defender.wt < 16 then
         -- [U6 orig] combat_apply_damage 0x2CD10:47-57 — when the (post-armour) damage is >= 1, the victim is an
         -- [U6 orig] actor in a combat worktype (2..15) and the attacker is adjacent (|dx|<2 and |dy|<2), the
         -- [U6 orig] victim's combat_target (objlist 0x18F1) becomes the attacker's index. Used by
         -- [U6 orig] combat_range_check_target to suppress ranged attacks while engaged in melee.
         if attacker.luatype == "actor" and abs(defender.x - attacker.x) < 2 and abs(defender.y - attacker.y) < 2 then
            defender.combat_target = attacker.actor_num
         end
      end

      -- [U6 orig] plan 109i-42 §229: the attack's hit (0x2CD10 -> 0x2C2E5) raises a selected dead Avatar inside it
      -- [U6 orig] (0x2A8DA -> 0x2A86A -> 0x1890C); the attack then reads his HP again (2CD10:69) and goes on
      g_take_hit_depth = g_take_hit_depth + 1
      g_hit_name = nil
      local call_ok, exp_gained, hit_ok = pcall(actor_hit, defender, max_dmg, attacker)
      if actor_name ~= nil then actor_name = g_hit_name or actor_name end
      g_take_hit_depth = g_take_hit_depth - 1
      if not call_ok then error(exp_gained, 0) end
      if hit_ok == false then return false end
      
      attacker.exp = attacker.exp + exp_gained
   else
      -- [U6 orig] 0x2CD26: a grazed object's name follows ds:049D (plan 109i-39b)
      local name = actor_name or u6_obj_name(defender) -- [U6 orig] 0x2CD26 (the name kept for 0x2CDBD): 0x1D15C's name (plan 109i-42 §157)
      -- [U6 orig] plan 125: 0x2CD10's param < 1 -> 0x2C20F first: the flash, the movement flag 8, a sleeper wakes
      local shown
      if defender_type == "actor" then shown = Actor.u6_hit(defender, true) else shown = u6_object_flash(defender) end
      if not shown then return false end
      print("`"..name.." grazed.\n")
   end
   
   if defender_type == "actor" then
      
      actor_yell_for_help(attacker, defender, max_dmg)
      
      local defender_obj_n = defender.obj_n
      
      if defender.alive == true 
        or defender_obj_n == 0x1a7 --balloon
        or defender_obj_n == 0x19e --skiff
        or defender_obj_n == 0x19f --raft
        or defender_obj_n == 0x19c then --ship
        
         local attacker_obj_n = attacker.obj_n
         
         if attacker_obj_n == 0x165 then --corpser
         	if play_sfx(SFX_CORPSER_DRAGGED_UNDER, true, true) == false then return false end -- plan 109i-23: a refused checked wait stops here
            print("`"..actor_name.." dragged under!\n") -- [U6 orig] 0x2CD26: 0x1D15C's name (plan 109i-42 §157)
            defender.corpser_flag = true
            -- [U6 orig] no hand-over here: 0x2A8DA does it at the next update (plan 109i-41a-1b-2)
         end
        
         if attacker_obj_n == 0x16c then --acid slug
         	if acid_slug_dissolve_item(defender) == false then return false end
         end
         
         if attacker_obj_n == 0x161 then --gremlin
         	if gremlin_steal_item(defender) == false then return false end
         end
         
         local actor_type = actor_tbl[attacker_obj_n]
         if actor_type ~= nil and actor_type[15] == 1 and math.random(0, 3) == 0 then -- [U6 orig] plan 130: 0x2CFEB..0x2D013: any record, a vehicle (0) too
         	defender.poisoned = true
         	print("`"..actor_name.." poisoned!\n") -- [U6 orig] 0x2CD26: 0x1D15C's name (plan 109i-42 §157)
         end
         
         if max_dmg > 0 then
         	actor_wound_msg(defender) -- [U6 orig] 0x2D041: 0x2C97F with no newline before it (plan 109i-42 §159)
         end
      else
         print("`"..actor_name.." killed!\n") -- [U6 orig] 0x2CD26: 0x1D15C's name (plan 109i-42 §157)
         --FIXME do party roster change. maybe
      end
      
   end
end

local function actor_hit_body(defender, max_dmg, attacker, no_hit_anim)
	
	local defender_obj_n = defender.obj_n
	local exp_gained = 0
	max_dmg = max_dmg % 0x10000
	if max_dmg >= 0x8000 then return 0, true end -- 0x2C2F0: signed word negative, before any hit
	-- [U6 orig] plan 109 §386 (F4c-1 A): 0x2C2E5's type tests (0x1A7, 0x35F9B == 0x1F, 0x19E / 0x19F, the 0x30 split) read
	-- [U6 orig] the record's word - a contained object's for a member whose record a block read took; HP, worktype and
	-- [U6 orig] status are the member's
	local a_word = nil
	if defender.luatype == "actor" then a_word = u6_f4c_a(defender) end
	if a_word ~= nil then defender_obj_n = a_word end
	
	if defender_obj_n == 0x1a7 then -- balloon.
		return 0, true
	end
	
	if defender.luatype == "actor" then
		if is_god_mode_enabled() then
			if defender.in_party then
				return 0, true
			else
				max_dmg = 255
			end
		end
		--actor logic here
		-- (§392: 0x2C20F wakes a sleeper by writing the record's word - the block object's for such a member; Actor.u6_hit does)
		if not Actor.u6_hit(defender, no_hit_anim == nil) then return 0, false end
		if defender_obj_n == 409 then --lord british
			defender.hp = 0xff
		elseif defender_obj_n == 414 or defender_obj_n == 415 then --skiff, raft
			-- hit random party member.
			local num_in_party = party_get_size()
			local party_member_num = 0
			if num_in_party > 1 then
				party_member_num = math.random(0, num_in_party - 1)
			end
			
			local rand_party_member = party_get_member(party_member_num)
			local _, hit_ok = actor_hit(rand_party_member, max_dmg, attacker)
			if hit_ok == false then return 0, false end
			if actor_wound_msg(rand_party_member) then g_hit_name = Actor.u6_name(rand_party_member) end -- plan 130: 0x1D15C's one buffer (ds:D7DC), which 0x2CD10 prints again
			-- [U6 orig] 0x2C386: 0x2C97F right after the member's hit (plan 109i-42 §159)
		else
			-- actor hit logic here
			if max_dmg >= defender.hp then
				-- [U6 orig] plan 109 §399 (F4c-1 A): 0x2C2E5's death branch runs on the record - a contained object's here (its
				-- [U6 orig] word's type, 0x2B5A4, the roster's removal, 0x1AFFA). Actor.u6_dies tries it on a copy of the model
				-- [U6 orig] first and makes the defined shape; anything else is its typed stop. The experience (status 0x20, by
				-- [U6 orig] the record's type) is not translated for such a member
				local a_dying = a_word ~= nil
				-- [U6 orig] plan 109 §440: 0x2C2E5:148-153 - status & 0x20, then 0x35F9B finds the record's word type in the type
				-- [U6 orig] list (-1: none, no experience) and sums its six table bytes / 4: for such a member the record's type
				if defender_obj_n == 412 and defender.actor_num == 0 and u6_shadow_active() then
					-- [U6 orig] plan 130: 0x2C3A9 - the party's ship, whatever its hit points: a raft where it is, 10 hit points
					u6_attack_forget(defender)
					if not u6_ship_break() then return 0, false end
					defender.hp = 10
					u6_panel_hit(0)
					return 0, true
				end
				u6_attack_forget(defender) -- [U6 orig] 0x2C39C-0x2C3A3: ds:04A7 == the dying actor -> -1, first (plan 109i-42 §194)

				-- [U6 orig] plan 109 §448: a slime split off a contained member record carries the member's status (0x80 nuvie's
				-- [U6 orig] party bit): 0x2C2E5:141 charges karma 5 by (status & 0x60) == 0, and it is never drawn
				local d_split, d_status = u6_f4c_slime(defender)
				if defender.hp ~= 0 then
					if d_split then
						if math.floor(d_status / 0x20) % 4 == 0 then player_subtract_karma(5) end
					-- [U6 orig] plan 109 §507: 0x2C2E5:141-144 - any dying actor whose status alignment bits are 00 (nuvie's
					-- [U6 orig] neutral, Actor.h:431) costs karma 5 (0x11FB8, 0 at the floor), party or not, whoever killed it; the
					-- [U6 orig] ship (0x19C) takes its own branch before it (no karma)
					elseif defender_obj_n ~= 412 and defender.align == ALIGNMENT_NEUTRAL then player_subtract_karma(5) end
					defender.hp = 0
--					defender.alive = false -- This doesn't work. The variable is get only
					if alignment_is_evil(defender.align) then
						local actor_base = actor_tbl[a_dying and a_word or defender.obj_n]
						if actor_base ~= nil then
							--exp = (base_str + base_dex + base_int + base_hp + base_dmg + base_exp_gain) / 4
							exp_gained = math.floor((actor_base[1] + actor_base[2] + actor_base[3] + actor_base[4] + actor_base[5] + actor_base[26]) / 4)
						end
					end
					
					-- (flags[r] &= 0xFD: the record's byte - the block object's for an F4c-1 A member, cleared in the model)
					if not a_dying and not d_split then defender.visible = true end
					
					-- [U6 orig] plan 109 §471 (codex): 0x2C2E5's ship destruction picks the hull by 0x1A62D - on the ghost ship (the
					-- party not aboard) not translated
					if defender.obj_n == 412 and defender.actor_num == 0 and u6_shadow_active() and Actor.get_player_actor().actor_num ~= 0 then
						u6_vehicle_untranslated("the ghost ship destroyed (0x2C2E5's hull pick, plan 107d)")
					end
					if defender.obj_n == 412 and defender.actor_num == 0 then --handle ship destruction
						Actor.unlink_surrounding_objs(defender, true) --unlink ship front/back and make objects temporary.
						defender.base_obj_n = 0x19f --raft
						-- [U6 orig] plan 126: 0x2C2E5 changes the record where it is, no step (nuvie tossed the raft to a side)
						defender.hp = 10
						--defender.mpts = 1
						party_move(defender.x, defender.y, defender.z)
					else
						local dead_ok, keep_wt
						if a_dying then
							-- (actor_dead's gazer / fade / in-vehicle rules read the hidden actor's type: not the record's)
							local done, refused, kw = Actor.u6_dies(defender)
							if refused or not done then return 0, false end
							dead_ok, keep_wt = true, kw
							if defender.actor_num == 1 then   -- [U6 orig] plan 109 §451: as actor_dead's (the raise 0x2A8DA -> 0x1890C)
								g_avatar_died = true
								g_avatar_died_selected = u6_selected_num() == 1 and u6_window_sel() ~= 0x10
							end
						else
							dead_ok, keep_wt = actor_dead(defender)
						end
						if dead_ok == false then return 0, false end

						-- [U6 orig] plan 109i-42 §75: a selected member's death in a gathering ran 0x13B62, whose WT 1 stays
						if keep_wt ~= true then defender.wt = WT_NOTHING end
						-- [U6 orig] 0x2C545..0x2C559: the fix-up 0x2A8DA when the selected actor is the victim (after the
						-- [U6 orig] death's own 0x13B62 for a selected member, usually not; plan 109i-41a-1b-2)
						if is_selected_actor(defender) then
							-- [U6 orig] plan 109i-42 §84: 0x2A8DA's 0x2A90C -> 0x2A86A -> 0x1890C inside this hit when the
							-- [U6 orig] selected Avatar died in a ground down-ladder walk (nuvie defers it to actor_update_all
							-- [U6 orig] elsewhere); the game loop is not run meanwhile (no fades, no waited sounds)
							-- [U6 orig] plan 109i-42 §229: inside an attack's hit too (actor_take_hit), without the presentation pump
							-- [U6 orig] plan 109i-42 §230 / §231 / §232: a search pass's, the player's own step's and Get's tile damage mark it in C++
							-- [U6 orig] plan 109i-42 §238: the time step 0x13305's poison and standing damage through g_take_hit_depth
							-- [U6 orig] plan 113o O4: 0x2A86A returns at once with 2C54 == 0x10 (0x2A870): an Avatar killed by his own attack
							-- [U6 orig] spell is not raised inside it, the next 0x2A8DA does (the turn's, 2C54 put back) - or a later
							-- [U6 orig] victim's inside the window, once 2C54 is below
							local wsel = u6_window_sel()
							if wsel ~= 0x10 and (u6_gather_avatar_death() or (g_take_hit_depth > 0 and (defender.actor_num == 1 or (g_avatar_died and wsel ~= nil)))) then
								if wsel ~= nil then party_u6_control_fixup(true) end
								if actor_avatar_death(true) == false then return 0, false end
							end
							party_u6_control_fixup()
						end
					end	
				elseif is_selected_actor(defender) then
					local wsel = u6_window_sel() -- plan 113o O4: a dead Avatar rises here too, inside the attack spell window
					if wsel ~= nil and wsel ~= 0x10 and g_avatar_died and g_take_hit_depth > 0 then
						party_u6_control_fixup(true)
						if actor_avatar_death(true) == false then return 0, false end
					end
					party_u6_control_fixup() -- [U6 orig] 0x2C3F2 -> 0x2C545: a hit on 0 HP goes to the same test
				end
			else
				-- (§386: the 0x30 split copies the record and reads its raw square - not translated for such a member)
				defender.hp = defender.hp - max_dmg
				if defender.wt == WT_FLEE then --flee
					defender.wt = WT_ASSAULT --assault
				end
				if a_word ~= nil and defender_obj_n == 375 then
					-- [U6 orig] plan 109 §445: 0x2C2E5:103-122 on a representation-A record of the slime type - 8 tries around
					-- [U6 orig] its raw square (0x3B8F9(2,0) - 1), 0x25D7F(y, x, r), 0x1AA00 + 0x2C14F(new, r), 0x1A081
					local sx, sy, head, head_level = u6_f4c_a_slime_pos(defender)
					if sx == nil then u6_f4c_a_stop("a hit on a slime-typed record: no position"); return 0, false end
					if slime_split_orig(defender, sx, sy, head_level, true) == false then return 0, false end
				elseif defender_obj_n == 375 and u6_shadow_active() then --slime
					-- [U6 orig] plan 109 §508: the map slime's split in the original's order on the model (as the A record's)
					-- (codex: 0x1AA00 / 0x2C14F leave the reused slot's level - the free head's - untouched)
					local sx, sy, head, head_level = u6_f4c_a_slime_pos(defender)
					if sx == nil then u6_slime_stop("the hit slime's record is not on the map"); return 0, false end
					if slime_split_orig(defender, sx, sy, head_level, false) == false then return 0, false end
				elseif defender_obj_n == 375 then --slime
					slime_divide(defender)
				end
			end
		end
		u6_panel_hit(defender.actor_num) -- [U6 orig] 0x2C2E5's end (2C2E5.c 195-226): his hit points on the party list (plan 113n)
	else
		--object logic here
		if defender_obj_n == 0x16e then -- tangle vine
			-- [U6 orig] the attack prints its own "\n" (3D85:1BD0, 0x2D8B3) after the target; nuvie's attack output has
			-- [U6 orig] none, so the vine's message keeps its blank line here (0x2C2E5's branch prints the bare text)
			print("\n")
		end
		-- [U6 orig] 0x2C2E5: full-word stack class, byte durability, trap first, then original del/spill; a trail 0x16E
		-- [U6 orig] kills its owner vine (plan 109i-42 §138)
		if u6_object_damage(defender, max_dmg) == false then return 0, false end
	end
	
	return exp_gained, true
end

-- [U6 orig] plan 109i-42 §156: 0x2C2E5 saves ds:04A5, sets 1 for its body and restores it (0x2C313-0x2C319, 0x2C8AE-0x2C8B1)
function actor_hit(defender, max_dmg, attacker, no_hit_anim)
   local old = U6_SCROLL_OUTPUT
   U6_SCROLL_OUTPUT = 1
   local r = table.pack(pcall(actor_hit_body, defender, max_dmg, attacker, no_hit_anim))
   U6_SCROLL_OUTPUT = old
   if not r[1] then error(r[2], 0) end
   return table.unpack(r, 2, r.n)
end

-- [U6 orig] 0x2C97F: the wound text - "`%s " (ds:1BD2, 0x1D15C's name) and critical / heavily / lightly / barely,
-- nothing for a balloon, hp 0 or di 4. lead: nuvie's own text before it, printed only with it (plan 109i-42 §158:
-- the original Get 0x31110 prints its '\n' itself, whatever the hp).
function actor_wound_msg(actor, lead)

	-- (§386: 0x2C97F tests the record's word - a contained object's for a member whose record a block read took)
	local w_word = u6_f4c_a(actor)
	if (w_word or actor.obj_n) == 0x1a7 then return end --balloon
	
	local hp = actor.hp
	
	if hp == 0 then return end
	
	local di = math.floor((hp * 4) / actor.max_hp)
	
	local s
	
	if di < 4 then
		s = (lead or "").."`"..Actor.u6_name(actor).." " -- [U6 orig] 0x2C9C2, ds:1BD2 "`%s ": 0x1D15C's name (plan 109i-42 §157)
	end
	
	if di == 0 then
		s = s.."critical!\n"
		local wt = actor.wt
		if actor_int_adj(actor) >= 5 and wt ~= WT_BERSERK and wt ~= WT_STATIONARY and wt > WT_FRONT then
			actor.wt = WT_RETREAT
		end
	elseif di < 4 then
	
		if di == 1 then
			s = s.."heavily "
		elseif di == 2 then
			s = s.."lightly "
		elseif di == 3 then
			s = s.."barely "
		end
		s = s.."wounded.\n"
	end
	
	if s ~= nil then
		print(s)
		if U6_SCROLL_OUTPUT == 0 then u6_sched_live("prompt") end -- [U6 orig] plan 129: 0x2C9D5 - 033B = 1 though a foe's spell holds the text back
		return true -- plan 130: the name was made (ds:D7DC)
	end
end

-- [U6 orig] Wing Strike 0x2502C, the dragon on the target's square (plan 109i-42 §161): rand(1, 0x14) 0x252A7, HIT
-- 0x252AD, the EXP to ds:3533[ds:2C54] 0x252C6 - the caster: an NPC cast sets that slot to itself, 0x2D4C0-0x2D4D0,
-- restored 0x2D58D (plan 109i-42 §162) - the wound text 0x252CC; no newline, no yell.
-- Called by WingStrikeEffect at its hit; false when the hit was refused (nothing after it).
function u6_wing_strike_hit(actor)
	local exp, hit_ok = actor_hit(actor, math.random(1, 0x14))
	if hit_ok == false then return false end
	if exp ~= 0 then
		local p = u6_spell_exp_actor(magic_get_caster()) -- plan 109 S15: 0x252B5
		p.exp = p.exp + exp
	end
	actor_wound_msg(actor)
	return true
end

-- nuvie's callers print a newline with the wound text (the spell / use callers are not audited per 0x2C97F caller yet;
-- combat 0x2CD10 and the skiff hit 0x2C2E5 print none and call actor_wound_msg: plan 109i-42 §158 / §159)
function actor_hit_msg(actor)
	actor_wound_msg(actor, "\n")
end

function actor_dead(actor)
	local actor_base = actor_tbl[actor.obj_n]
	if actor_base ~= nil then
		if actor.obj_n == 0x163 then --gazer
			Actor.new(0x157, actor.x, actor.y, actor.z) --insect
		end
		
		if actor_base[9] == 1 then --fades away. magical creature.
			Actor.fade_out(actor, 20) --FIXME make fade speed configurable.
		end
	end
	
	local in_vehicle = actor.in_vehicle
	if u6_f4c_slime(actor) then in_vehicle = false end -- [U6 orig] plan 109 §448: a split slime's 0x80 is no membership
	-- [U6 orig] plan 109 §458: a member's death aboard is 0x2C2E5 on a record inside record 0 (its corpse from the packed
	-- bytes, the record to level 0xF) - nuvie's raft rule below leaves the model as it was: a typed stop with the shadow
	if in_vehicle and u6_shadow_active() then
		-- [U6 orig] plan 109 §459: 0x2C2E5's death branch on the record inside record 0 (Actor.u6_dies: as a contained
		-- member record's - 0x2B5A4, the roster, 0x1AFFA's corpse from the packed bytes, the record to level 0xF)
		local done, refused, keep_wt = Actor.u6_dies(actor)
		if refused or not done then return false end
		if actor.actor_num == 1 then
			g_avatar_died = true
			g_avatar_died_selected = u6_selected_num() == 1 and u6_window_sel() ~= 0x10
		end
		return true, keep_wt
	end

	-- [U6 orig] 0x2C2E5's death branch for the list (plan 100): 0x2B5A4 (the death look, blood for flag 0x2000 /
	-- [U6 orig] 0x187 / 0x188; flag 0x800 / 0x1000 types deleted) and 0x1AFFA (the corpse with the actor's things).
	-- [U6 orig] Actor.u6_dies does all of it in the original order and returns false for what is not translated yet
	-- [U6 orig] (the gazer's insects above, the horse, the dragon, large bodies, the slime ...): then the old path below.
	-- [U6 orig] the Avatar too (plan 103c): he stays in party slot 0 and the resurrection 0x1890C raises him from the corpse
	if in_vehicle == false then
		local done, refused, keep_wt = Actor.u6_dies(actor)
		if refused then return false end
		if done then
			if actor.actor_num == 1 then
				g_avatar_died = true
				-- [U6 orig] plan 109i-42 §221: whether the Avatar was the selected actor at his death (0x2C2E5 runs 0x2A8DA
				-- [U6 orig] in the hit only then; an unselected Avatar waits for the turn loop's next 0x2A8DA)
				g_avatar_died_selected = u6_selected_num() == 1 and u6_window_sel() ~= 0x10 -- plan 109 S15b: roster[2C54] (the window's byte)
			end
			return true, keep_wt
		end
	end

	if in_vehicle == false and actor_base ~= nil and actor_base[8] == 1 or actor.obj_n == 0x187 or actor.obj_n == 0x188 then --farmer, musician
		--add some blood.
		--dgb("\nAdding Blood\n")
		local blood_obj = Obj.new(0x152, math.random(0,2))
		blood_obj.temporary = true
		Obj.moveToMap(blood_obj, actor.x, actor.y, actor.z)
	end

	if actor.actor_num ~= 1 then --avatar
		local create_body = true
		if in_vehicle == true then
			create_body = false -- don't drop body when party member dies on raft.
		end
		
		if actor_is_readiable_obj(actor) then
			local animated_obj = Obj.new(actor.obj_n)
			Obj.moveToMap(animated_obj, actor.x, actor.y, actor.z)
		end
		if actor.obj_n == 431 then --horse with rider
			Actor.new(430, actor.x, actor.y, actor.z, ALIGNMENT_NEUTRAL, 12) --horse, wt wander
		end
		Actor.kill(actor, create_body)
	else
		actor.hp = 0 -- hackish way of making the Avatar not extinguish his torch
		g_avatar_died = true
		g_avatar_died_selected = u6_selected_num() == 1 and u6_window_sel() ~= 0x10 -- plan 109i-42 §221; plan 109 S15b: roster[2C54]
	end
	
	if actor.obj_n == 0x177 then
		slime_update_frames()
	end
end

-- [U6 orig] plan 109 §445 / §508: 0x2C2E5:103-122 - 8 tries around the record's raw square sx, sy: x then y from
-- [U6 orig] 0x3B8F9(2, 0) - 1 (-1..+1; nuvie's math.random has the range, not the DOS generator's sequence), 0x25D7F(y, x, r)
-- [U6 orig] on the model; when it answers 1: 0x1AA00 (-1 at once when the actor free count ds:E6E2 is 0: no split), 0x2C14F
-- [U6 orig] (the slime's word not copied) and 0x1A081 (u6_f4c_a_slime_copy), "Slime divides!", done. False: stopped
function slime_split_orig(defender, sx, sy, head_level, is_a)
	local z = player_get_location().z
	local wrap = (z == 0) and 1024 or 256
	for i = 1, 8 do
		local nx = (math.random(0, 2) + sx - 1) % wrap
		local ny = (math.random(0, 2) + sy - 1) % wrap
		local can = u6_f4c_a_slime_can(defender, nx, ny)
		if can == nil or can < 0 then return false end
		if can == 1 then
			if u6_f4c_actor_free_n() == 0 then return true end      -- (codex: count 0 -> 0x1AA00 returns -1 at once)
			if u6_omon("next") then -- plan 112r: the split's slime is an object record
				if not u6_omon("slime", defender, nx, ny) then return false end
				print("Slime divides!\n")
				return true
			end
			local new = nil
			-- [U6 orig] plan 125: 0x1AA00 + 0x2C14F roll nothing (0x363E9 is not called)
			g_actor_copied = true
			if not u6_next_free_actor_none() then new = Actor.new(0x177, nx, ny, z) end
			g_actor_copied = false
			if new == nil or not u6_f4c_a_slime_copy(new, defender, head_level) then
				if is_a then u6_f4c_a_stop("a hit on a slime-typed record: the split's actor was not made as the original's")
				else u6_slime_stop("the new slime was not made as the original's (nuvie's actor slots / the model's record)") end
				return false
			end
			print("Slime divides!\n")
			return true
		end
	end
	return true
end

function slime_divide(slime)

	local random = math.random
	local from_x, from_y, from_z = slime.x, slime.y, slime.z
	local i
	for i=1,8 do

		local new_x = random(0, 2) + from_x - 1   -- [U6 orig] plan 109 §508: 0x3B8F9(2, 0) - 1 (-1..+1; without the shadow list)
		local new_y = random(0, 2) + from_y - 1

		if map_can_put(new_x, new_y, from_z) then
			if Actor.clone(slime, new_x, new_y, from_z) == nil then return end   -- (plan 109 §509: no slime made, no message)
			slime_update_frames()
			print("Slime divides!\n")
			return
		end
	end
end
--[[
function bitor(x, y)
 local p = 1
  while p < x do p = p + p end
  while p < y do p = p + p end
  local z = 0 
  repeat
   if p <= x or p <= y then
     z = z + p 
     if p <= x then 
     x = x - p 
     end 
     if p <= y then y = y - p end
   
   end
  p = p * 0.5
  until p < 1
  return z
end 
--]]
function slime_update_frames()
	-- [U6 orig] plan 109 §508: 0x1A081 - the slots E0..FF only, their four neighbours among them on the level ds:2C5A (the
	-- [U6 orig] model's with the shadow list, else nuvie's actors); nuvie's old rule (1..FF, map_get_actor) differed
	u6_slime_frames()
end

function combat_range_check_target(actor_attacking)
   -- [U6 orig] combat_range_check_target = ours 0x2BA3E (Ghidra FUN_2aff_0a4e). Returns 1 (here: false, which
   -- [U6 orig] makes actor_attack cancel the ranged attack) when the attacker is in a combat worktype (2..15), its
   -- [U6 orig] combat_target byte (objlist 0x18F1) names another actor that exists (obj_n ~= 0), is alive
   -- [U6 orig] (status&0x10 clear), not asleep (&4), not paralyzed (&2), not corpser-dragged (move_flags&0x10),
   -- [U6 orig] stands adjacent (|dx|<2, |dy|<2), and time is not stopped or that actor is in the party.
   -- [U6 orig] The byte is context dependent (path slot in worktypes 0x83..0x85); the wt 2..15 guard keeps that out.
   if actor_attacking.wt > 1 and actor_attacking.wt < 0x10 then
      local target_num = actor_attacking.combat_target
      if target_num ~= actor_attacking.actor_num then
         local target = Actor.get(target_num)
         if target ~= nil and target.obj_n ~= 0 and target.alive == true and target.asleep == false
            and target.paralyzed == false and target.corpser_flag == false then
            -- [U6 orig] plan 112p: the record's own bytes - of one that is a contained thing its parent word, not a square
            local tx, ty = target.x, target.y
            if u6_f4c_a(target) ~= nil then tx, ty = u6_record_xy(target_num) end
            if tx ~= nil and abs(actor_attacking.x - tx) < 2 and abs(actor_attacking.y - ty) < 2
               and (is_time_stopped() == false or target.in_party == true) then
               return false
            end
         end
      end
   end

return true
end

--check for arrows or bolts if attacking with a bow or crossbow
-- [U6 orig] attack_with_weapon 0x2D19A-0x2D1DB: 0x19FA2(-1, 0x37 / 0x38, attacker) - a direct arrow / bolt record of
-- [U6 orig] the attacker (one in a bag does not count; the count is not looked at) (plan 99)
function out_of_ammo(attacker, weapon, print_message)

   local weapon_obj_n = weapon.obj_n

   if (weapon_obj_n == 41 or weapon_obj_n == 54) and Actor.u6_has_ammo(attacker, 55) == false then --bow, magic bow, arrows
      if(print_message) then
         print("Out of arrows!\n")
      end
      return true --no arrows, bail out
   end
   if (weapon_obj_n == 42 or weapon_obj_n == 50) and Actor.u6_has_ammo(attacker, 56) == false then --crossbow, triple crossbow, bolts
      if(print_message) then
         print("Out of bolts!\n")
      end
      return true --no bolts, bail out
   end
   return false
end

--
-- actor_attack(attacker, target, weapon)
--

function actor_attack(attacker, target_x, target_y, target_z, weapon, foe, from_player)

   local random = math.random
   local weapon_obj_n = weapon.obj_n
   local weapon_quality = weapon.quality

   -- [U6 orig] plan 109 §513 W6-1b-6a-2d-2: a latched Attack's stale B6B3 off the aimed square - 0x2D13D:71 EC9E = B6B3,
   -- [U6 orig] the roll and the damage go to its owner 0x2D04C (an object too); the square stays the aim (range / facing).
   -- [U6 orig] Before the self test: 0x2D865 compared B6B3 with the attacker, not the aimed square's actor
   local latched_raw = nil
   if from_player == true then
      local lf, lraw = u6_latched_target()
      if lf ~= nil then foe = lf; latched_raw = lraw end
   end
	-- [U6 orig] plan 129: only B6B3 itself is compared with the attacker (0x2D865:41); a part of his own (the ship's bow, >= 0x100)
	-- [U6 orig] goes on to 0x2D13D: its range, roll, shot and sound, no damage (0x2D13D:183 / 191)
	if foe ~= nil and foe.actor_num == attacker.actor_num and not u6_shadow_active() then
		print("\n"..attacker.name.." is try to attack itself. Report me!\n")  -- this shouldn't happen
		return
	end
   
   -- [U6 orig] plan 128: the player's EC9E is B6B3, the square's record whatever its tile (0x15747; a black square: 0x2D865:46-49)
   -- [U6 orig] - map_get_obj leaves out a shadow and the like (flags3 & 0x10), which the original hits as any thing (0x2CD10)
   local thing_raw = nil
   if foe == nil and from_player == true and u6_shadow_active() then
      local owner, compat, raw = u6_combat_obj_at(target_x, target_y, attacker, true)
      if compat == false and owner ~= nil and owner.luatype ~= "actor" then foe, thing_raw = owner, raw end
   end
   if foe == nil then
      foe = map_get_obj(target_x, target_y, target_z);
   end
   
   --dgb("\nactor_attack()\nrange = " .. get_attack_range(attacker.x,attacker.y, target_x, target_y).." weapon range="..get_weapon_range(weapon_obj_n))
   if weapon_obj_n ~= attacker.obj_n then
      --dgb("\nweapon = "..weapon.name.."obj_n = "..weapon_obj_n.."\n")
   end
   
   if Actor.get_range(attacker, target_x, target_y) > get_weapon_range(weapon_obj_n) then
      return
   end

   --check for arrows or bolts if attacking with a bow or crossbow

   if (out_of_ammo(attacker, weapon, false) == true) then
      return --no arrows or bolts, bail out
   end


   local x_diff = target_x - attacker.x
   local y_diff = target_y - attacker.y
   local attacker_direction
   
   if abs(x_diff) <= abs(y_diff) then
     attacker_direction = (y_diff >= 0) and DIR_SOUTH or DIR_NORTH
   else
     attacker_direction = (x_diff >= 0) and DIR_EAST or DIR_WEST
   end

   -- [U6 orig] 0x2D13D (plan 102b): the axis direction above in the original numbering; a ship 0x19C takes its side
   -- [U6 orig] towards a target along its axis (else it keeps its course, movement flags & 7); the direction goes into
   -- [U6 orig] the movement flags, then the facing 0x263D4 with ds:17A3 = 0 (a ship or a silver serpent is not turned)
   local actor_obj_n = attacker.obj_n
   local d8 = u6_orig_dir[attacker_direction]
   if actor_obj_n == 0x19c then
      local m = attacker.move_dir
      if bit32.band(bit32.bxor(bit32.band(m, 6), d8), 2) == 0 then d8 = bit32.bxor(d8, 2) else d8 = m end
   end
   attacker.move_dir = d8
   if actor_obj_n ~= 0x19c and actor_obj_n ~= 0x19d then
      Actor.u6_face(attacker, d8, false)
   end

   if actor_obj_n >= 0x170 and actor_obj_n <= 0x174 then -- skeleton, mongbat
      local frame_n = attacker.frame_n
      attacker.frame_n = (frame_n - (frame_n % 4)) + 2
   end

   -- [U6 orig] plan 126: 0x2D2F8 - 0x12CB6: a screen still owed is shown before the shot or the blow (its idle pass draws numbers)
   if u6_effects_flush(true) == false then return false end
   
   local is_range_weapon = false

   -- [U6 orig] attack_with_weapon 0x2D310-0x2D376 (plan 99): ranged when the target square is not next to the attacker
   -- [U6 orig] or the weapon is a sling, throwing axe, bow, crossbow, boomerang, oil, triple crossbow, Zu Ylem or a wand.
   -- [U6 orig] An adjacent spear, dagger, magic bow or ship is a melee attack (nuvie used projectile_weapon_tbl here).
   if weapon_obj_n ~= 40 and weapon_obj_n ~= 47 then -- morning star, halberd
      if abs(x_diff) > 1 or abs(y_diff) > 1 or g_u6_ranged_weapon[weapon_obj_n] == true then
         is_range_weapon = true
         if combat_range_check_target(attacker) == false then
            -- [U6 orig] 0x2D13D returns 1; the player's 0x2D865:52-55 plays sound 0xC (SFX_FAILURE: 0x370FC's sweep
            -- [U6 orig] 800 / 2000 / 50 / 1) and prints "`%s interferes!\n" with its combat_target (plan 109i-42 §149)
            if from_player == true then
               local blocker = Actor.get(attacker.combat_target)
               play_sfx(SFX_FAILURE)
               print("`"..Actor.u6_name(blocker).." interferes!\n") -- [U6 orig] 0x2D9DB: 0x1D15C's name (plan 109i-42 §157)
            end
            return 1
         end
      end
   end
     
   local dmg = get_weapon_dmg(weapon_obj_n)
   -- [U6 orig] plan 109 §513 2b D2b-1: 0x2C0D4 reads the creature damage only for a record below 0x100 (the attacker's bare
   -- [U6 orig] hands); an object record takes the weapon table 1B0B / 1B55 (== weapon_dmg_tbl) or nothing (0x2D13D: 1). Normal
   -- [U6 orig] play's weapon objects are table types; an Attack's changed EC0E word can name any object
   if weapon.luatype ~= "actor" then dmg = weapon_dmg_tbl[weapon_obj_n] end
   if dmg == nil then
      dmg = 1
   end
   
   -- [U6 orig] sub_1EABC = ours 0x2D04C combat_resolve_target_index (Ghidra FUN_2aff_205c). Original: idx = f(target):
   -- [U6 orig]   if obj_n(target)==425 HYDRA_BODY: find HYDRA(374) actor at body pos minus frame offset table (ds:1A2/ds:1AA) via map_objects_first_at(party_leader_z,y,x) and return it;
   -- [U6 orig]   if obj_n>=426 or in {411 DRAGON,412 SHIP,413 SILVER_SERPENT} and idx>=0x100: return multitile_find_head(idx) (ours 0x19613); else return target unchanged.
   -- [U6 orig]   Effect: damage/effects below are applied to the resolved index (hydra head).
   -- [U6 orig]   nuvie equivalent: body tiles are surrounding Objs with quality = actor id (U6Actor::init_surrounding_obj)
   -- [U6 orig]   and map_get_actor() resolves them via ActorManager::get_actor(..., inc_surrounding_objs=true); the
   -- [U6 orig]   original offset tables ds:1A2/ds:1AA match init_hydra's 8 placements exactly (verified 2026-10-07).
   -- [U6 orig]   Only the foe==nil -> map_get_obj() path above (line ~1356) could still target the body Obj. See docs/gaps/combat-ai.md
   --FIXME run unknown func sub_1EABC here.
   local player_loc = player_get_location()  
   -- [U6 orig] 0x2D426 (the wisp's relocation) and 0x2D628 (the swing sound within 6): the centre ds:2C56/2C58 on the
   -- [U6 orig] map level (plan 109i-41a-2a); player_loc.z stays the level
   local cx, cy = u6_view_centre()

   if weapon_obj_n == 0x150 or weapon_obj_n == 0x39 then --charge, spellbook

      if weapon_quality == 0x81 and actor_obj_n == 0x175 then -- special wisp magic (wisp teleport), wisp
                  
         -- [U6 orig] 0x2D437..0x2D43E: 0x2B2CC with flag 0 - no exclusion box around the centre
         if toss_actor(attacker, cx, cy, player_loc.z, 0) == true then
         
            print("Wisp teleports!\n")
         end

         return
      end

      -- [U6 orig] attack_with_weapon 0x2D13D (0x2D471-0x2D4BC): for a spellbook (0x39) only,
      -- [U6 orig] circle = quality/16 + 1; if the attacker's magic (ds:9AF5) < circle or level (ds:8E4C) < circle
      -- [U6 orig] the attack is cancelled silently (return 0, no message); otherwise magic -= circle before the
      -- [U6 orig] spell routine (0x25495) runs. Charges (0x150) skip the check. No reagents are consumed on this
      -- [U6 orig] path (the reagent helper 0x217AF is only called by the Cast command 0x259E6). docs/plan/19 F16a.
      if weapon_obj_n == 0x39 then
         local circle = math.floor(weapon_quality / 16) + 1
         if attacker.magic < circle or attacker.level < circle then
            return
         end
         attacker.magic = attacker.magic - circle
      end
      -- [U6 orig] plan 109 S15b: 0x2D4C0-0x2D4D0 - 2C54 saved, 0x10, roster[0x10] = the caster (closed below, 0x2D58A)
      local u6_win = u6_cast_window(true, attacker)
      local function u6_win_close() if u6_win then u6_cast_window(false); u6_win = false end end
      -- [U6 orig] plan 109i-42 §255: 0x2D13D:130 B6B3 = 0x2D04C(EC9E) before the spell routine (after the magic test)
      u6_resolve_pick_rec()
      
      -- [U6 orig] plan 109i-42 §156: 0x2D501 ds:04A5 = 0, the spell routine 0x25495(1, quality), 0x2D522 ds:04A5 = 1 (set,
      -- [U6 orig] not restored); then "%s is charmed.\n" (ds:1BD7) for 'P' when EBB2 == 0xFE, "%s is paralyzed.\n" (ds:1BE7)
      -- [U6 orig] for 'E' when EBB2 == 0 - the target's 0x1D15C name, no capital or article
      -- [U6 orig] EBB2 is not reset here: the spell routine does it for its own family (plan 109i-42 §165, magic_cast_spell)
      U6_SCROLL_OUTPUT = 0
      -- [U6 orig] plan 126 G14: B6B3 / B6AF / B6B1 are the picked record and its square (0x2D4D5-0x2D4F3), not whoever stands there
      local u6_target = {x = target_x, y = target_y, z = target_z}
      if foe ~= nil and foe.luatype == "actor" then u6_target.x, u6_target.y, u6_target.u6_actor = foe.x, foe.y, foe end
      local ok, cast = pcall(magic_cast_spell, weapon_quality, attacker, u6_target)
      U6_SCROLL_OUTPUT = 1
      if not ok then u6_win_close(); error(cast, 0) end
      if cast == false then u6_win_close(); return false end -- refused / replaced effects (magic_cast_spell)
      
      if foe ~= nil and foe.luatype == "actor" then
         if weapon_quality == 0x50 and g_u6_spell_result == 0xfe then
            u6_sched_live("quiet", Actor.u6_name(foe) .. " is charmed.\n") -- plan 129: these two leave 033B alone (2D13D.c:133-140)
         elseif weapon_quality == 0x45 and g_u6_spell_result == 0 then
            u6_sched_live("quiet", Actor.u6_name(foe) .. " is paralyzed.\n")
         end
      end
      u6_win_close() -- [U6 orig] 0x2D58A-0x2D58D after the messages
      
      return
   end
   

   --weapon here.

   local hit_actor = actor_combat_hit_check(attacker, foe, weapon)
   local num_bolts
   local missed_target = false
   local triple_ends = nil   -- plan 109i-42 §143b: the bolts' end squares from the model flight
   
   if is_range_weapon == true and u6_shadow_active() then
      -- [U6 orig] 0x2D13D's ranged path on the model (plan 109i-42 §141 / §142; IDA 0x2D593-0x2D668):
      -- [U6 orig] 1. the first roll only against an actor owner (else var_10 stays -1: decided after the flight);
      -- [U6 orig] 2. a missed roll scatters x then y by rnd(0,2) - 1, ec9e = 0x2B8E1(y, x, a) and its owner 0x2D04C,
      -- [U6 orig]    var_10 = -1 (no roll yet);
      -- [U6 orig] 3. 0x2BB89: the flight 0x2BB2F / 0x37CBD - an end short of the request (blocked, range cut) makes
      -- [U6 orig]    ec9e the end square's record (0x37CBD:293-301), its owner (0x2D615) - then the animation and the
      -- [U6 orig]    weapon's spend (the jump table, a wand's draw);
      -- [U6 orig] 4. 0x2D645: var_10 == -1 -> a roll against an actor, an object is hit, nothing misses.
      -- [U6 orig] There is no line check before the roll: a blocked first hit lands on the blocker's record.
      local pending = not (foe ~= nil and foe.luatype == "actor")
      -- [U6 orig] plan 109i-42 §145: ds:EC9E as a scatter / a blocked flight leaves it (the raw 0x2B8E1 record, before
      -- [U6 orig] 0x2D04C) for the spend's jump table; nil set = untouched (the spend keeps nuvie's end-square guess)
      local ec9e_set, ec9e_raw = false, nil
      -- [U6 orig] plan 109i-42 §147: the first ds:EC9E is b6b3 (0x2D13D:71). An AI work type sets it to its target actor
      -- [U6 orig] (0x2DF2E, 0x2E7E2, 0x2EC2A, 0x2F2DE, 0x2F4E6); the player's is 0x2B8E1 of the target square (0x15747:17,
      -- [U6 orig] 0x2D865:48). nuvie's Event may pick another actor than that record's owner (it skips the player and
      -- [U6 orig] good party members): then the spend keeps its end-square guess rather than mixing two targets.
      if from_player == true and latched_raw ~= nil then
         ec9e_set, ec9e_raw = true, latched_raw   -- (W6-1b-6a-2d-2: the stale B6B3 as the first EC9E)
      elseif thing_raw ~= nil then
         ec9e_set, ec9e_raw = true, thing_raw     -- (plan 128: the thing's own record)
      elseif from_player == true then
         local owner, first_compat, first_raw = u6_combat_obj_at(target_x, target_y, attacker, true)
         if first_compat == false and ((owner == nil and foe == nil)
            or (owner ~= nil and foe ~= nil and owner.luatype == "actor" and foe.luatype == "actor" and owner == foe)) then
            ec9e_set, ec9e_raw = true, first_raw
         end
      elseif foe ~= nil and foe.luatype == "actor" then
         ec9e_set, ec9e_raw = true, foe
      end
      if pending == false and hit_actor == false then
         target_x = target_x + random(0, 2) - 1
         target_y = target_y + random(0, 2) - 1
         local scatter_compat, scatter_raw
         foe, scatter_compat, scatter_raw = u6_combat_obj_at(target_x, target_y, attacker, true)
         if scatter_compat == false then ec9e_set, ec9e_raw = true, scatter_raw end
         pending = true
      end
      -- [U6 orig] the triple crossbow (0x2D13D:87, 0x2BB89): n = min(its bolts, 3) paths - the target and the two side
      -- [U6 orig] squares 0x2BB89 looks up from target - attacker (§143b); 0x2D677 below takes each path's end
      local paths = 1
      if weapon_obj_n == 0x32 then
         num_bolts = Actor.inv_get_obj_total_qty(attacker, 0x38)
         if num_bolts > 3 then num_bolts = 3 end
         paths = num_bolts
      end
      local end_x, end_y, reached, end_rec, compat, last_x, last_y, end_raw, e1x, e1y, e2x, e2y =
         u6_attack_flight(attacker, target_x, target_y, get_weapon_range(weapon_obj_n), paths, weapon)
      -- [U6 orig] plan 109 §513 F2: the flight's own effects (37CBD 0x37CD2 / 0x3833D / 0x3867B / 0x38818 / 0x3882F) run
      -- [U6 orig] inside 0x2BB89's los, before 0x2D609 returns: before the visual and the deferred hit roll (a refusal stops
      -- [U6 orig] the model; the triple crossbow's paths: none yet, F2b)
      if compat ~= true then u6_flight_effects("attack") end
      if compat ~= true and weapon_obj_n == 0x32 then
         triple_ends = {{x=end_x, y=end_y, z=target_z}, {x=e1x, y=e1y, z=target_z}, {x=e2x, y=e2y, z=target_z}}
      end
      if compat == true then
         -- the model stopped: nuvie's line check for the rest of this attack (a miss when another square stops it)
         end_x, end_y = map_line_hit_check(attacker.x, attacker.y, target_x, target_y, attacker.z)
         if foe ~= nil and (foe.x ~= end_x or foe.y ~= end_y) then
            local impact_actor = map_get_actor(end_x, end_y, attacker.z)
            if impact_actor == nil or impact_actor ~= foe then
               hit_actor = false
               pending = false
            end
         end
      elseif reached == false then
         foe = end_rec
         ec9e_set, ec9e_raw = true, end_raw
      end
      if compat == true then ec9e_set = false end
      target_x, target_y = end_x, end_y
      if compat == true then last_x, last_y = nil, nil end
      if combat_range_weapon_1D5F9(attacker, target_x, target_y, target_z, foe, weapon, triple_ends, num_bolts, last_x, last_y, ec9e_set, ec9e_raw) == false then return false end
      if pending == true then
         hit_actor = actor_combat_hit_check(attacker, foe, weapon)
      end
   elseif is_range_weapon == true then
      --FIXME might need to get new foe here.
      target_x, target_y = map_line_hit_check(attacker.x, attacker.y, target_x, target_y, attacker.z)

     local failed_line_check = false
     -- [U6 orig] attack_with_weapon 0x2D13D never compares the impact point with the target's anchor
     -- [U6 orig] position: the projectile engine (0x37CBD:299) re-reads the target index from the impact
     -- [U6 orig] tile and combat_resolve_target_index turns a body tile into its head actor, so aiming at a
     -- [U6 orig] multi-tile body still hits the head. nuvie's map_line_hit_check returns the missile-boundary
     -- [U6 orig] tile when blocked; keep that as a miss, but accept the impact tile when the actor standing
     -- there (body tiles resolve through surrounding objs) is the same actor (Actor __eq compares actor_num).
     if foe ~= nil and (foe.x ~= target_x or foe.y ~= target_y) then
        local impact_actor = map_get_actor(target_x, target_y, attacker.z)
        if impact_actor == nil or impact_actor ~= foe then
           hit_actor = false
           failed_line_check = true
        end
     end

      if hit_actor == false and failed_line_check == false then
         if foe ~= nil then
            target_x = target_x + random(0, 2) - 1
            target_y = target_y + random(0, 2) - 1
            local new_foe = map_get_actor(target_x, target_y, attacker.z)
            -- Actor __eq (actor_num) makes this comparison meaningful; before it, two lookups of the same
            -- actor always compared unequal and a multi-tile actor got a second hit check on a miss.
            if new_foe ~= foe then -- make sure multi-tile actors don't get attacked again on a miss
               foe = new_foe
               hit_actor = actor_combat_hit_check(attacker, foe, weapon)
            end
         end
      end
      
      if weapon_obj_n == 0x32 then --triple crossbow
         num_bolts = Actor.inv_get_obj_total_qty(attacker, 0x38)
         --dgb("total num_bolts = "..num_bolts.."\n")
         if num_bolts > 3 then num_bolts = 3 end
      end
      
      if failed_line_check == false then
      --FIXME might need to get new foe here.
      target_x, target_y = map_line_hit_check(attacker.x, attacker.y, target_x, target_y, attacker.z)

         if foe ~= nil and (foe.x ~= target_x or foe.y ~= target_y) then
            local impact_actor = map_get_actor(target_x, target_y, attacker.z) -- same rule as above (multi-tile body tiles)
            if impact_actor == nil or impact_actor ~= foe then
               hit_actor = false -- leaving off line check bool since triple bolts should probably do damage
            end
         end
      end
      if combat_range_weapon_1D5F9(attacker, target_x, target_y, target_z, foe, weapon) == false then return false end
      
      
   else --standard weapon
      if actor_find_max_xy_distance(attacker, cx, cy) < 6 then
         --play_sound_effect(0x11, 0);
         if play_sfx(SFX_ATTACK_SWING, true, true) == false then return false end -- plan 109i-23: a refused checked wait stops here
      end
   end
   
   if weapon_obj_n == 0x32 and triple_ends ~= nil then
      -- [U6 orig] 0x2D677-0x2D6D4 (plan 109i-42 §143b): bolt i > 0 - ec9e = 0x2B8E1(its end square), the owner 0x2D04C,
      -- [U6 orig] then 0x2C8BF unconditionally (an empty square still rolls: -1 < 0x100; an object is hit without a roll);
      -- [U6 orig] bolt 0 keeps the post-flight target and roll. Damage when hit, the record exists and is not the
      -- [U6 orig] attacker; no half damage for the triple crossbow
      for i=1,num_bolts do
         local bolt_foe, bolt_hit = foe, hit_actor
         if i > 1 then
            bolt_foe = u6_combat_obj_at(triple_ends[i].x, triple_ends[i].y, attacker, true)
            if bolt_foe == nil then
               random(1, 30)
               bolt_hit = false
            else
               bolt_hit = actor_combat_hit_check(attacker, bolt_foe, weapon)
            end
         end
         if bolt_hit == true and bolt_foe ~= nil and bolt_foe ~= attacker then
            if actor_take_hit(attacker, bolt_foe, dmg) == false then return false end
            -- [U6 orig] plan 109i-42 §241: 0x2D13D:165-177 goes on with the next bolt after the Avatar's death
         end
      end
   elseif weapon_obj_n == 0x32 then --triple crossbow

      local off = ((attacker.y - target_y + 5) * 11) + (attacker.x - target_x + 5)
      local i
      for i=1,num_bolts do
      
         if i > 1 then
            --dgb("num_bolts = "..num_bolts.." off = "..off.." target_x = "..target_x.." target_y = "..target_y.."attacker.x = "..attacker.x.." attacker.y = "..attacker.y.."\n\n")
            local t = g_projectile_offset_tbl[i-1][off+1]
            
            foe = map_get_actor(target_x + movement_offset_x_tbl[t+1], target_y + movement_offset_y_tbl[t+1], player_loc.z)
            --dgb("new_x = "..target_x + movement_offset_x_tbl[t+1].." new_y = "..target_y + movement_offset_y_tbl[t+1].."\n");
            if failed_line_check == true then
                hit_actor = false
            else
                target_x, target_y = map_line_hit_check(attacker.x, attacker.y, target_x, target_y, attacker.z)
                if foe ~= nil and foe.x == target_x and foe.y == target_y then
                    hit_actor = actor_combat_hit_check(attacker, foe, weapon);
                else
                    hit_actor = false
                end
            end
         end

         if hit_actor == true then
            --dgb("triple xbow hit actor dmg = "..dmg.."\n");
            if actor_take_hit(attacker, foe, dmg) == false then return false end
            -- [U6 orig] plan 109i-42 §241: 0x2D13D:165-177 goes on with the next bolt after the Avatar's death
         end

      end
   else

      -- [U6 orig] 0x2D13D (2D13D:180, plan 109i-42 §141): no damage when the target is the attacker itself (a scatter
      -- [U6 orig] onto its own square); the roll was still made
      if hit_actor == true and foe ~= nil and foe ~= attacker then

         local actor_base = actor_tbl[foe.obj_n]
         if actor_base ~= nil and actor_base[14] == 1 -- takes half dmg
            and weapon_obj_n ~= 0x30 and weapon_obj_n ~= 0x32 and weapon_obj_n ~= 0x36 then --glass sword, triple crossbow, magic bow
            dmg = math.floor((dmg + 1) / 2)
         end
         
         if weapon_obj_n ~= 0x5b then --Zu Ylem
            if actor_take_hit(attacker, foe, dmg) == false then return false end
         end
      
         if weapon_obj_n == 0x30 then
            -- [U6 orig] 0x2D741-0x2D758: the damage, the message, then 0x1AC65(weapon) (plan 99)
            print("Thy sword hath shattered!\n")
            Actor.u6_attack_destroy(attacker, weapon)
         end
      end
      
      if weapon_obj_n == 0x31 then --boomerang
         if attacker.x ~= 0 and attacker.y ~= 0 then --hack to stop return projectile if the avatar has died
            -- [U6 orig] plan 109 §513 F11: 2D13D 196-200 37CBD(1, basetile[0x31], 100, the attack's stop, the attacker) - drawn
            -- [U6 orig] from the stop back to the attacker (tests from the attacker, sound local_256 - u, 0x12C6C); the
            -- [U6 orig] visual flies to that path's stop (the token keeps the rect)
            local tile = projectile_weapon_tbl[weapon_obj_n][1]
            local _, hx, hy = map_los_range_check(target_x, target_y, attacker.x, attacker.y, attacker.z, 100, tile, 1)
            u6_flight_effects("boomerang")
            projectile(tile, target_x, target_y, hx, hy, projectile_weapon_tbl[weapon_obj_n][3], projectile_weapon_tbl[weapon_obj_n][4])
         end
      end
   end
end


function combat_range_weapon_1D5F9(attacker, target_x, target_y, target_z, foe, weapon, triple_ends, num_bolts, last_x, last_y, ec9e_set, ec9e_raw)

   local weapon_obj_n = weapon.obj_n
   local random = math.random
   
   if weapon_obj_n == 0x32 and triple_ends ~= nil then
      -- [U6 orig] plan 109i-42 §143b: 0x37CBD draws each of the n paths to the end it reached
      local targets = {}
      for i=1,num_bolts do targets[i] = triple_ends[i] end
      projectile_anim_multi(projectile_weapon_tbl[weapon_obj_n][1], attacker.x, attacker.y, targets, projectile_weapon_tbl[weapon_obj_n][3], 0, projectile_weapon_tbl[weapon_obj_n][2])
   elseif weapon_obj_n == 0x32 then --triple cross bow
      local index = ((attacker.y - target_y + 5) * 11) + (attacker.x - target_x + 5) + 1
      local triple_crossbow_targets = {
                      {x=target_x,
                       y=target_y,
                       z=target_z}, 
                      {x=target_x + movement_offset_x_tbl[g_projectile_offset_tbl[1][index]+1],
                       y=target_y + movement_offset_y_tbl[g_projectile_offset_tbl[1][index]+1],
                       z=target_z},
                      {x=target_x + movement_offset_x_tbl[g_projectile_offset_tbl[2][index]+1],
                       y=target_y + movement_offset_y_tbl[g_projectile_offset_tbl[2][index]+1],
                       z=target_z}
                    }
                    
      projectile_anim_multi(projectile_weapon_tbl[weapon_obj_n][1], attacker.x, attacker.y, triple_crossbow_targets, projectile_weapon_tbl[weapon_obj_n][3], 0, projectile_weapon_tbl[weapon_obj_n][2])
   else    
      projectile(projectile_weapon_tbl[weapon_obj_n][1], attacker.x, attacker.y, target_x, target_y, projectile_weapon_tbl[weapon_obj_n][3], projectile_weapon_tbl[weapon_obj_n][4])
   end
    
   -- [U6 orig] ranged_projectile 0x2BB89's weapon jump table 0x2BD86-0x2C0D1 (plan 99, pathfinder/U6Combat.h): arrows /
   -- [U6 orig] bolts, the thrown weapon, oil and its fire field, Zu Ylem, the wands; the end square is nuvie's impact
   -- [U6 orig] square. The wand's draw (0x3B8F9(100, 1) == 37) is made here, for wands only, as before.
   local rnd = 0
   if weapon_obj_n == 0x4f or weapon_obj_n == 0x50 then --lightning wand, fire wand
      rnd = random(1, 100)
   end
   -- [U6 orig] plan 109i-42 §144: the jump table's EBFE / EC00 from the model flight (nil: the end square)
   local sleep_target, vanished = Actor.u6_attack_spend(attacker, weapon, target_x, target_y, rnd, last_x, last_y, ec9e_set, ec9e_raw)
   if weapon_obj_n == 0x5b and sleep_target ~= nil then
      --Zu Ylem: spent with or without a target; the raw target of the end square sleeps
      if spell_put_actor_to_sleep(attacker, sleep_target) == false then return false end
   end
   if vanished then
      print("A wand has vanished!\n")
   end
   
   return 1
end

--
-- actor_get_weapon()
--
function actor_get_weapon(attacker, foe)
   
   if foe == nil then
      -- [U6 orig] plan 126 G18: 0x2DF2E calls 0x2DC33 without a target too - only its draws are left
      for obj in actor_inventory(attacker) do
         if obj.readied == true and (obj.obj_n == 0x39 or obj.obj_n == 0x150) and math.random(0,3) == 0 and timer_get(TIMER_STORM) == 0
            and math.random(0, obj.quality) < 16 then
            break
         end
      end
      return nil
   end
   
   -- [U6 orig] plan 109i-42 §155: 0x2DC33(foe, attacker) - the distance 0x2DBDE is ds:196C of the raw coordinate
   -- [U6 orig] differences (no map seam wrap); the attacker's readied direct records in chain order, party or not: a
   -- [U6 orig] spellbook 0x39 / charge 0x150 is taken at once when 0x3B8F9(3,0) == 0, then ds:2C69 (storm) == 0, then
   -- [U6 orig] 0x3B8F9(quality,0) < 16; otherwise (that object too) the strictly higher 0x2C0D4 damage (the weapon table
   -- [U6 orig] for a record >= 0x100; best starts at 0) whose range 0x2BA04 reaches; else the attacker (bare hands)
   -- [U6 orig] plan 109i-42 §219c: 0x2DC33 reads both records' ds:6828 (a party member inside record 0: (0, Y & 0x3C0))
   local ax, ay = u6_actor_record_xy(attacker)
   local fx, fy = u6_actor_record_xy(foe)
   local range = get_combat_range(math.abs(fx - ax), math.abs(fy - ay))
   local max_dmg = 0
   local obj, weapon
   
   for obj in actor_inventory(attacker) do
      if obj.readied == true then
         local obj_n = obj.obj_n
         if (obj_n == 0x39 or obj_n == 0x150) and math.random(0,3) == 0 and timer_get(TIMER_STORM) == 0
            and math.random(0, obj.quality) < 16 then
            return obj
         end
         local dmg = weapon_dmg_tbl[obj_n]
         if dmg ~= nil and dmg > max_dmg and get_weapon_range(obj_n) >= range then
            max_dmg = dmg
            weapon = obj
         end
      end
   end
   
   if weapon == nil then --attack with bare hands.
   	weapon = attacker
   end
   
   --dgb("weapon: "..weapon.name.." dmg="..get_weapon_dmg(weapon.obj_n).."\n")
      	
   return weapon
end

--
-- actor_calculate_avg_coords()
--
-- [U6 orig] a 16-bit signed result: the original's mul / sub keep AX (plan 109i-42 §219d, §219e)
local function u6_s16(v)
   v = v % 65536
   if v >= 32768 then v = v - 65536 end
   return v
end

-- [U6 orig] plan 109 §513 2b D1: ds:EBE9 / EBF5 / EBF7 are words (actor indices; EBF7 -1 none) - here wt_rear_max_party /
-- [U6 orig] wt_rear_min_party (nil = 0, record 0) and wt_front_target_actor (nil = -1). An out-of-range byte write ds:E6F9 + 04B3
-- [U6 orig] (N 0x4F0..0x4FF) replaces one byte: the word as an Actor below 0x100, EBF7's 0xFFFF as nil, else the number (an
-- [U6 orig] object record's index 0x100..0x1FF, or EBF7's 0xFF00 / 0xFF01 / 0x00FF). v nil: read the byte. Called from C++.
function u6_n_word_byte(name, hi, v, nil_word)
   local g = _G[name]
   local w
   if g == nil then w = nil_word elseif type(g) == "number" then w = g else w = g.actor_num end
   if v == nil then
      if hi then return math.floor(w / 256) % 256 end
      return w % 256
   end
   if hi then w = (w % 256) + v * 256 else w = w - (w % 256) + v end
   if w == 0xffff and nil_word == 0xffff then _G[name] = nil
   elseif w < 0x100 then _G[name] = Actor.get(w)
   else _G[name] = w end
   return w
end

-- [U6 orig] plan 109 §513 2b D1: 0x2E4B9 reads EBE9 / EBF5 only as indices of the position bytes ds:6828 + 3w (0x2E6D9-0x2E70C,
-- [U6 orig] 0x2E74E-0x2E781): an Actor -> its record's X / Y (§219a), a number (an object record after a byte write) -> the model's
-- [U6 orig] X(r) / Y(r) (nil: no model - the caller stops)
local function u6_rear_xy(v)
   if type(v) == "number" then return u6_record_xy(v, "rear worktype: EBE9 / EBF5 as a record") end
   return u6_actor_record_xy(v)
end

function actor_calculate_avg_coords()
   u6_sched_live("code", "average") -- plan 113s S3c-4b
   local n = 0
   local avg_x = 0
   local avg_y = 0
   
   -- [U6 orig] 0x2A57C/0x2A5F9..0x2A638/0x2A7EB (plan 109i-41a-2a): the fallback, the monster filter and the no-monster
   -- [U6 orig] combat point all use the centre ds:2C56/2C58
   local player_x, player_y = u6_view_centre()
   
   -- [U6 orig] 0x2A4B6:96-99/165-168 offsets by roster slot 0's last step direction (movement flags & 7,
   -- [U6 orig] 8 directions), not by the controlled actor's facing (nuvie used player.direction, 4 directions).
   local roster0 = party_get_member(0)
   local player_dir = roster0 ~= nil and roster0.move_dir or 0
      
   local actor
   -- [U6 orig] plan 109i-42 §219e: 0x2A4B6 reads the records' ds:6828 (aboard / in the selector alias the roster is
   -- [U6 orig] inside record 0: (0, Y & 0x3C0))
   for actor in party_members() do
      if actor.wt ~= WT_FLANK and actor.wt ~= WT_BERSERK then
         local x, y = u6_actor_record_xy(actor)
         n = n + 1
         avg_x = avg_x + x
         avg_y = avg_y + y
      end
   end
   
   if n > 0 then
      -- [U6 orig] 0x2A4B6:52: (sum + (party_size >> 1)) / n -- the rounding term is half the PARTY SIZE,
      -- [U6 orig] not half of the counted members n (nuvie used floor(sum / n)).
      local half_size = math.floor(party_get_size() / 2)
      party_avg_x = math.floor((avg_x + half_size) / n)
      party_avg_y = math.floor((avg_y + half_size) / n)
   else
      party_avg_x = player_x
      party_avg_y = player_y
   end
  
   n = 0
   avg_x = 0
   avg_y = 0
   
   local i 
   for i=1,0xff do -- [U6 orig] 0x2A4B6:66 starts at 1 (record 0 is skipped)
      actor = Actor.get(i)
      
      -- [U6 orig] 0x2A5A4: the whole type/frame word != 0; the X / Y from ds:6828 (§219e)
      if (actor.obj_n ~= 0 or actor.frame_n ~= 0) and actor.alive then
         if (actor.align == ALIGNMENT_EVIL or actor.align == ALIGNMENT_CHAOTIC) then
            local x, y = u6_actor_record_xy(actor)
            if actor.wt ~= WT_RETREAT or (abs(x -  player_x) <= 5 and abs(y - player_y) <= 5) then
               if abs(x - player_x) < 0x18 and abs(y - player_y) < 0x18 then
                  n = n + 1
                  avg_x = avg_x + x
                  avg_y = avg_y + y
               end
            end
         end
      end
   end
   
   wt_num_monsters_near = n
         
   if n > 0 then
      combat_avg_x = math.floor((avg_x + n / 2) / n)
      combat_avg_y = math.floor((avg_y + n / 2) / n)
      
      wt_rear_max_monster = nil
      wt_rear_min_monster = nil
      --wt_rear_max_party = nil
      --wt_rear_min_party = nil
      
      local tmp_x = combat_avg_x - party_avg_x
      local tmp_y = combat_avg_y - party_avg_y
      
      wt_front_target_actor = nil
      local min_m_pos = 0
      local max_m_pos = 0
      local min_p_pos = 0
      local max_p_pos = 0
      --var_16 = 0x8000
      
      local var_A
      for i=0,0xff do
         actor = Actor.get(i)
         if actor.alive and (actor.wt == WT_FRONT or actor.wt == WT_PLAYER) then -- [U6 orig] 0x2A4B6:110 no obj_n test
            --var_C = ((actor.x - party_avg_x) * tmp_x) + ((actor.y - party_avg_y) * tmp_y)
            -- [U6 orig] §219e: the record's X / Y; 16-bit (mul keeps AX, 0x2A6F2-0x2A756), compared signed
            local fx, fy = u6_actor_record_xy(actor)
            var_A = u6_s16(((fx - party_avg_x) * tmp_y) - ((fy - party_avg_y) * tmp_x))
          --  --dgb("ok "..actor.name.."\n")
            -- [U6 orig] plan 126 G19: the side is status 0x80 - a boarded record 0's 0xC0 (nuvie's in_party leaves it out)
            if actor.in_party == false and not (i == 0 and actor.align == ALIGNMENT_GOOD) then
               if wt_front_target_actor == nil then wt_front_target_actor = actor end
               if var_A > max_m_pos then max_m_pos, wt_rear_max_monster = var_A, actor end
               if var_A < min_m_pos then min_m_pos, wt_rear_min_monster = var_A, actor end
            else
           --dgb("yup var_A["..i.."] = "..var_A.."\n") 
               if var_A > max_p_pos then
               	--dgb("var_A > max_p_pos\n")
               	max_p_pos, wt_rear_max_party = var_A, actor
               end
               if var_A < min_p_pos then
                --dgb("var_A < min_p_pos\n")
               	min_p_pos, wt_rear_min_party = var_A, actor
               end
               --if var_C > var_16 then var_16, unk_3DEAD = var_C, actor end           
            end
         end
      end
      -- [U6 orig] 0x2A4B6: only the monster-side records (first/max/min, ds:EBF7/EBF1/EBF9) are reset to -1
      -- [U6 orig] here; the party-side max/min (ds:EBE9/EBF5) are never reset and keep their previous
      -- [U6 orig] values when no party member has a positive/negative cross product. Their initial value is 0
      -- [U6 orig] (startup zeroes ds:322E..EDF9), i.e. actor record 0 -- see actor_wt_rear.
   else
      -- [U6 orig] 0x2A4B6:92-93: with no monster near, the Shamino egg-hatch warning (ds:17B6) is re-armed.
      g_hear_something_warned = false
      --this is used by party members when in combat_front worktype.
      combat_avg_x = player_x + movement_offset_x_tbl[player_dir + 1]
      combat_avg_y = player_y + movement_offset_y_tbl[player_dir + 1]            
   end
   
   if combat_avg_x == party_avg_x and combat_avg_y == party_avg_y then
      combat_avg_x = combat_avg_x + movement_offset_x_tbl[player_dir + 1]
      -- [U6 orig] 0x2A857 (plan 113s S3c-2c: and 7; an altered byte makes it and 2: 0, 0, 2, 2, 0, 0, 2, 2)
      local y_dir = player_dir
      if u6_sched_live("code", "avg") then y_dir = math.floor(player_dir / 2) % 2 * 2 end
      -- [U6 orig] 0x2A860 (plan 113s S3c-4: an altered byte adds it to ds:EB81)
      local y_add = movement_offset_y_tbl[y_dir + 1]
      if not u6_sched_live("code", "avgy", y_add) then combat_avg_y = combat_avg_y + y_add end
   end
   --dgb("PartyAvg("..party_avg_x..","..party_avg_y..") CombatAvg("..combat_avg_x..","..combat_avg_y..") Player("..player_x..","..player_y..") Dir = "..player_dir.." numMonsters = "..wt_num_monsters_near.."\n")
end
--[[
function trace (event, line)
local s = debug.getinfo(2).name
if s == nil then
	s = "Unk"
end
io.stderr:write(s .. ":" .. line.."\n")
end

   debug.sethook(trace, "l")
--]]

--
-- [U6 orig] R[ds:2C54] == the actor (plan 109i-41a-1b-2)
function is_selected_actor(actor)
   -- [U6 orig] plan 109 S15b: roster[2C54] - inside the attack spell window the window's byte (u6_selected_num)
   return actor ~= nil and u6_selected_num() == actor.actor_num
end

-- [U6 orig] plan 109i-42 §218: whether 0x2AB7A's scan can pick a WT-2 actor at all - one on the map (0x2AC84), on the
-- view level, inside the window (status / mpts aside: they change by themselves). None: the selector alias's soft-lock
local function u6_wt_player_on_map(var_C, var_A, win_w, z)
   for i = 0, 0xff do
      local a = Actor.get(i)
      if a.obj_n ~= 0 and a.wt == WT_PLAYER and a.z == z and u6_actor_on_map(a)
         and (a.x - var_C) % win_w <= 0x27 and (a.y - var_A) % win_w <= 0x27 then
         return true
      end
   end
   return false
end

-- actor_update_all()
--
function actor_update_all()
   u6_sched_live("turn") -- plan 112t
   u6_sched_takeover() -- plan 109 S6f-3: nuvie's own schedules take over after the original list model stopped (nuvie only)
   local volcano_generation, volcano_active, volcano_failed = u6_effects_call_state()
   if volcano_failed then return false end
   if volcano_active then g_update_volcano = false end -- discard compatibility reservations on model ownership
--dgb("actor_update_all()\n")
   if g_avatar_died == true then
      -- [U6 orig] plan 109i-42 §227: 0x2AB7A's first 0x2A8DA raises the dead Avatar (0x2A86A -> 0x1890C) and returns into
      -- [U6 orig] the loop - its control fix-ups and the actor turns follow (no return here)
      if actor_avatar_death() == false then return false end
   end

   party_u6_control_fixup() -- [U6 orig] 0x2AB83: 0x2A8DA, the controlled member's fix-up (plan 109i-41a-1b-2)

   local sched_live = u6_sched_live()
   if sched_live then
      -- [U6 orig] plan 109 schedule S6c-2: 0x2AB7A's head in order - 0x2A8DA, 0x2A4B6, 0x2A3BA, then the leader's target
      actor_calculate_avg_coords()
      if not u6_sched_live("pass") then return false end
   end

   -- [U6 orig] actor_update_all 0x2AB7A:24 — at the start of the update the party leader's combat_target
   -- [U6 orig] (objlist 0x18F1 byte) is reset to itself (= no target) when its worktype is 2..15.
   local leader_actor = Actor.get_player_actor()
   if leader_actor ~= nil and leader_actor.wt > 1 and leader_actor.wt < 0x10 then
      leader_actor.combat_target = leader_actor.actor_num
   end
   
   if not sched_live then actor_calculate_avg_coords() end

   -- Inactive compatibility only. Active hour detection runs after clock_inc in the original turn boundary.
   local bell_compat = bell_compat_sync()
   local cur_hour_for_bell = clock_get_hour()
   if bell_compat and g_bell_last_hour ~= cur_hour_for_bell then
      if g_bell_last_hour ~= -1 then g_bell_hour_changed = true end
      g_bell_last_hour = cur_hour_for_bell
   end

   local actor
   local selected_actor
   -- 2ABC3 fixes the coordinate mask once, after the prefix; the global layer itself is read each scan.
   local _, _, initial_level = u6_view_centre()
   local win_w = initial_level == 0 and 1024 or 256
   repeat
      selected_actor = nil
      local di = 0
      local dex_6 = 1
      repeat
         -- [U6 orig] 0x2ABE2/0x2ABEE (plan 109i-41a-2a): the window origin is (ds:2C56/2C58 - 16) & 0x3F8 - the centre,
         -- [U6 orig] not the selected actor; 0x2ACBA..0x2ACE2 then take ((X - origin) & mask) > 0x27 as outside (mask 0xFF
         -- [U6 orig] underground, 0x3FF on the surface, 0x2ABC3): a one-sided window 0..39 from the origin
         local cx, cy, player_z = u6_view_centre()
         local var_C = (cx - 16) % 1024
         var_C = var_C - var_C % 8
         local var_A = (cy - 16) % 1024
         var_A = var_A - var_A % 8
         
         -- [U6 orig] actor_update_all 0x2AB7A:37-45: for every party slot 1.., if that member's worktype is
         -- [U6 orig] FOLLOW (1) and its mpts < 1, the slot-0 member's mpts are set to 0 - the leader waits for
         -- [U6 orig] lagging followers. (nuvie previously clamped the follower's own negative mpts to 0 here,
         -- [U6 orig] which the original never does.)
         local party_size = party_get_size()
         if party_size > 1 then
            local first_member = party_get_member(0)
            for slot = 1, party_size - 1 do
               local member = party_get_member(slot)
               if member ~= nil and member.wt == WT_FOLLOW and member.mpts < 1 then
                  if first_member ~= nil then first_member.mpts = 0 end
                  break
               end
            end
         end
         
         for i=0,0xff do
            local actor = Actor.get(i)
            -- [U6 orig] plan 109i-42 §218: 0x2AC84 - only records on the map (a party inside record 0 is not a candidate)
            -- [U6 orig] S6c-2: with the machine live a sleeping actor is a candidate when its wt is 0x80 (0x2AC6A)
            if actor.obj_n ~= 0 and actor.z == player_z and actor.mpts > 0 and actor.paralyzed == false and (actor.asleep == false or (sched_live and actor.wt == 0x80)) and actor.wt ~= WT_NOTHING and actor.alive == true and u6_actor_on_map(actor) then
                  if (actor.x - var_C) % win_w > 0x27 or (actor.y - var_A) % win_w > 0x27 then
                     if sched_live then
                        -- [U6 orig] 0x2ACE4..0x2AD26: 0x2868C for 0x83..0x86, slot / 0x81 for 0x83..0x85, mpts 0 (any wt)
                        if actor.wt >= 0x83 and actor.wt <= 0x86 then
                           if not u6_sched_live("outside", actor.actor_num) then return false end
                        else
                           actor.mpts = 0
                        end
                     elseif actor.wt >= 0x83 and actor.wt <= 0x86 then
                        -- [U6 orig] 0x2868C: no teleport when the actor (0x286E2..0x2870A) or its schedule square
                        -- [U6 orig] (0x28760..0x28788, tested with the actor's level) lies within the centre +-5 (inclusive)
                        local sched_loc = actor.sched_loc
                        local near = function(x, y) return cx - 5 <= x and x <= cx + 5 and cy - 5 <= y and y <= cy + 5 end
                        if not near(actor.x, actor.y) and not near(sched_loc.x, sched_loc.y) then
                        	Actor.u6_schedule_move(actor, sched_loc.x, sched_loc.y, sched_loc.z) -- [U6 orig] 0x2ACF6 -> 0x2868C: ds:06E6 = 0
                        	actor_wt_walk_to_location(actor) --this will cancel the pathfinder and set the new worktype
                        	subtract_movement_pts(actor, 10)
                        	----dgb("\nActor SCHEDULE TELEPORT "..actor.actor_num.." to ("..sched_loc.x..","..sched_loc.y..","..sched_loc.z..")\n")
                        end
                     end
                  else
                     if actor.wt ~= WT_FOLLOW then
                        if actor.wt == 0x80 then
                           if sched_live then
                              if not u6_sched_live("adopt", actor.actor_num) then return false end   -- [U6 orig] 0x2AD3A: 0x27FE6
                           else
                              -- actor_set_worktype_from_schedule(actor)
                              actor.wt = actor.sched_wt
                           end
                        end
                        
                        local dx = (actor.mpts * dex_6) - actor.dex * di
                        if actor.mpts >= actor.dex or dx > 0 or dx == 0 and actor.dex > dex_6 then
                           selected_actor = actor
                           di = actor.mpts
                           dex_6 = actor.dex
                        end
                        
                        if actor.mpts >= actor.dex then
                           break
                        end
                     end
                  end
            end
         end
         
         if di <= 0 then
            -- [U6 orig] 0x2AD9E..0x2ADC0: every actor slot's movement points, mpts < 0 ? mpts + DEX : DEX, then 0x13305(1)
            for i = 0, 0xff do
               local a = Actor.get(i)
               if a.mpts >= 0 then a.mpts = a.dex else a.mpts = a.mpts + a.dex end
            end
            if advance_time(1, true) == false then return false end
            -- [U6 orig] plan 109i-42 §218 (user decision 2026-11-13): no WT-2 actor can be picked - the original refills and
            -- runs turns here for ever (the selector alias, §207); nuvie stays in this loop as well and per turn takes
            -- only the window's quit request
            if not u6_wt_player_on_map(var_C, var_A, win_w, player_z) and u6_softlock_quit() then return false end
         end
      until di > 0

      if selected_actor.corpser_flag == true then
         if actor_corpser_regurgitation(selected_actor) == false then return false end
      end
      
      if selected_actor.corpser_flag == false then
         if selected_actor.wt ~= WT_PLAYER and selected_actor.wt ~= WT_FOLLOW then
            --dgb("perform_worktype("..selected_actor.name.."("..selected_actor.actor_num..") dex = "..selected_actor.dex.." mpts = "..selected_actor.mpts..").\n")
            if u6_sched_live("actor") == false then return false end -- plan 112t: 0x29BDA
            if perform_worktype(selected_actor) == false then return false end
            -- [U6 orig] sub_1C34A = ours 0x2A8DA (Ghidra legacy_1C34A / FUN_25d7_4b6a): 0x2ADFF, after the worktype
            -- [U6 orig] plan 109i-42 §221: its 9FAC & 0x10 test raises a dead Avatar here (0x2A912 -> 0x2A86A -> 0x1890C),
            -- [U6 orig] the loop then goes on (selected_actor, the level mask kept as the original's local_a / 2ABC3).
            -- [U6 orig] 0x2A8DA's aboard bits come first in the original - a death aboard is nuvie's old path (no such case)
            if g_avatar_died == true then
               if actor_avatar_death() == false then return false end
            end
            party_u6_control_fixup()
            if selected_actor.wt > 1 and selected_actor.wt < 0x10 then
               -- [U6 orig] actor_update_all 0x2AB7A:118 — after the actor's worktype ran, its combat_target
               -- [U6 orig] (objlist 0x18F1 byte, far ptr ds:342F) is reset to its own index when wt is 2..15.
               -- [U6 orig] (resolves the old FIXME 'targetting?? do *(&objlist_ptr_unk_18f1 + actor_num) = actor_num')
               selected_actor.combat_target = selected_actor.actor_num
            end
         end
         
         -- [U6 orig] 2AE29: common pending flush, including WT1/2, before choosing the next actor.
         if u6_effects_flush() == false then return false end
      end

   until selected_actor.obj_n ~= 0 and selected_actor.wt == WT_PLAYER and selected_actor.corpser_flag == false
   
   -- [U6 orig] plan 109i-42 §218: 0x2AE4E-0x2AE94 - aboard (ds:2C54 == ds:8E50) the candidate becomes 0, which is
   -- roster[n] or not in the roster at all: the selection is never changed
   -- [U6 orig] plan 109 §499 (codex): 0x2AE6E..0x2AE94 select the WT-2 record only when it is in the roster (0x13AE6(i));
   -- one that is not (the ghost record 0 the party left, an NPC) leaves the selection as it is
   local in_roster = false   -- (codex: the roster slots - .in_party is the status bit 0x80, which the ghost record 0 keeps)
   if selected_actor ~= nil then
      for i = 0, party_get_size() - 1 do
         local m = party_get_member(i)
         if m ~= nil and m.actor_num == selected_actor.actor_num then in_roster = true; break end
      end
   end
   if selected_actor ~= nil and not u6_is_aboard() and (in_roster or selected_actor == Actor.get_player_actor()) then --swap player to next party member with 'command' combat worktype. (S15b-2a: the alias too)
    local old_player = Actor.get_player_actor()
	if selected_actor.actor_num ~= old_player.actor_num then u6_sched_live("code", "select") end -- plan 113s S3c-1: 0x13AF3 (0x2AE7E's 0x13AE6)
	player_set_actor(selected_actor, true) -- [U6 orig] plan 129: 0x13AE6 writes no worktype (the one left may have had 1: the attack spell window)
   end
   
	u6_sched_live("turnend") -- plan 113s S3c-2: 0x2AB7A ends here, 0x1312A is 0x13C64's own call
	if volcano_active then
		if u6_volcano("update", volcano_generation) == false then return false end
	elseif g_update_volcano == true then
		local obj = find_volcano_near_player()
		if obj ~= nil then
			if obj.obj_n == 307 then --volcano
				play_sfx(SFX_EARTH_QUAKE, false)
				quake_start(1,200)
			else
				-- [U6 orig] volcano_update = ours 0x1312A (Ghidra FUN_11fb_117a): a fumarole erupts only when
				-- [U6 orig] rand(0..1) == 0 (FUN_3b8d_0029(1,0), inclusive range); otherwise screen_quake(2,10).
				-- [U6 orig] Volcanoes (checked first) always quake. The eruption spawns a temporary fumarole at
				-- [U6 orig] the same spot and explode_obj removes it (same as Obj.new + explode_obj here).
				-- math.random used directly: actor_update_all() has no local 'random' alias.
				if math.random(0, 1) == 0 then
					local temp_fumarole = Obj.new(obj) --duplicate the fumarole object so we can explode it.
					if explode_obj(temp_fumarole) == false then return false end
				else
					play_sfx(SFX_EARTH_QUAKE, false)
					quake_start(1,200) -- original: screen_quake(2,10); QuakeEffect units differ, nuvie's volcano quake reused
				end
			end
		end
		g_update_volcano = false
	end
   
   display_prompt(true)
end

-- [U6 orig] plan 109i-42 §221: turn_loop - the turn loop's 0x13305(1) (0x2AB7A:105)
function advance_time(num_turns, turn_loop)
	local volcano_generation, volcano_active, volcano_failed = u6_effects_call_state()
	if volcano_failed then return false end
	if volcano_active then g_update_volcano = false end
	local bell_compat = bell_compat_sync()
	local teleport = num_turns >= 60
	--dgb("advance_time("..num_turns..")")
	local time_stop_timer = timer_get(TIMER_TIME_STOP)
	
	if time_stop_timer ~= 0 then
		if time_stop_timer > num_turns then
			timer_set(TIMER_TIME_STOP, time_stop_timer - num_turns)
			return
		end
		
		timer_set(TIMER_TIME_STOP, 0)
	end
	
	timer_update_all(num_turns)

	-- [U6 orig] bell strike countdown (0x37345: strikes-- every 16 sound ticks, animation stopped at 0);
	-- approximated per game turn here.
	if bell_compat and g_bell_strikes > 0 then
		g_bell_strikes = g_bell_strikes - 1
		if g_bell_strikes > 0 then
			play_sfx(SFX_BELL, false)
		elseif g_bell_anim ~= -1 then
			anim_stop(g_bell_anim)
		end
	end
	
	--update keg timer. explode kegs.
	if u6_advance_keg_timer(num_turns) == false then return false end

	-- [U6 orig] 13392: after keg expiry, before actor equipment/status RNG.
	if volcano_active and u6_volcano("turn", volcano_generation) == false then return false end
	local random = math.random
	local cloak_readied = false
	local ring_kept = false -- [U6 orig] plan 112u: 0x13305's local_a - false at each party record, true by a ring 0x102 that stays; a record outside the party keeps the last one
	local torch_lit = false -- [U6 orig] 0x13305's [bp-0xC]: a lit torch kept this turn (plan 109i-29b)
	local i
	for i=0,0xff do
		local actor = Actor.get(i)

		if actor.obj_n ~= 0 then
			-- [U6 orig] plan 109i-42-2a: the movement points are refilled by the turn dispatcher 0x2AD9E..0x2ADC0 before its
			-- [U6 orig] 0x13305(1) (actor_update_all below), not by 0x13305 itself (its other callers do not refill)
			-- [U6 orig] a FOLLOW member held by a corpser rolls its escape inside the party formation (0x26F03 ->
			-- [U6 orig] 0x26D19), now done by PartyPathFinder::u6_follow; no roll here any more.

			-- [U6 orig] plan 109 §385 (F4c-1 A): for a member whose record a block read made a contained object the walk
			-- [U6 orig] 13305:63-138 follows the record's children, the timers 13305:141-192 read the record's flags (the
			-- [U6 orig] object's). Where neither side has anything to act on both do nothing; otherwise not translated
			local a_bits, a_readied = u6_f4c_a_rec(actor)
			local a_skip_walk = false
			if a_bits ~= nil then
				-- [U6 orig] plan 109 §442: the walk follows the record's children (a contained object's contents: not readied, but
				-- [U6 orig] not state 0x10 either - a lit torch in it burns, 13305:65-82), not the hidden member's inventory
				local kids, why = u6_f4c_a_children(actor)
				if kids == false then u6_f4c_a_stop("the time step's equipment walk: "..tostring(why)); return false end
				if kids ~= nil then ring_kept = false end          -- [U6 orig] local_a = 0 (13305:61); nil: not in the party
				for _, obj in ipairs(kids or {}) do
					local vanish = nil
					if obj.obj_n == 0x5a and obj.frame_n == 1 then
						if random(0, 1) == 0 then
							torch_lit = true
						else
							local lit = u6_torch_burn(obj, num_turns)
							if lit == nil then return false end
							if lit then torch_lit = true end
						end
					elseif obj.obj_n == 0x102 then
						-- [U6 orig] plan 109 §443 (13305:84-94): 429 in 1000 - flags[r] &= 0xFD (the A object's byte) and it
						-- [U6 orig] vanishes; else local_a = 1 (the invisibility timer below leaves the bit)
						if random(0, 1000) == 429 then
							u6_f4c_a_flags_clear(actor, 0x02); vanish = "ring"
							if u6_ring_screen() == false then return false end
						else
							ring_kept = true
						end
					elseif obj.obj_n == 0x101 then
						-- [U6 orig] 13305:96-114: HP = min(HP + turns, 0x2B519 = level * 30 clamped to 1..255); 734 in 1000 vanishes
						local mx = actor.level * 30
						if mx == 0 then mx = 1 end
						if mx > 255 then mx = 255 end
						if actor.hp + num_turns < mx then actor.hp = actor.hp + num_turns else actor.hp = mx end
						if random(0, 1000) == 734 then vanish = "ring" end
					elseif obj.obj_n == 0x51 then
						-- [U6 orig] 13305:116-127: 588 in 1000 vanishes (ds:04B9 = 0: the storm timer), else the cloak counts
						if random(0, 1000) == 588 then vanish = "cloak"; timer_set(TIMER_STORM, 0) else cloak_readied = true end
					end
					if vanish ~= nil then
						-- [U6 orig] 13305:127-133: "A %s has vanished!" (3D32:040E, ds:03D1 / 03D6), 0x194C:17A5
						-- [U6 orig] (the sound 0x36E2:0065(0, 0xC) is not played - as the normal branch)
						print("A "..vanish.." has vanished!\n")
						if not u6_f4c_a_child_vanish(obj) then return false end
					end
				end
				a_skip_walk = true
			end
			if actor.in_party == true and not a_skip_walk then
				-- [U6 orig] plan 112u: every direct child whose state is not 0x10 - also a thing just taken out of a bag (state 8)
				ring_kept = false
				local worn = u6_worn_children(actor)
				local by_model = worn ~= nil
				if not by_model then
					worn = {}
					for obj in actor_inventory(actor) do
						if obj.readied == true then worn[#worn + 1] = obj end
					end
				end
				for _, obj in ipairs(worn) do
					local obj_n = obj.obj_n
					local obj_name = nil
					if obj_n == 0x5a and obj.frame_n == 1 then --lit torch
						-- [U6 orig] 0x13417..0x13477 (plan 109i-29b): a 0 keeps the fuel; otherwise more fuel than the
						-- [U6 orig] turns burns them, else the torch burns out; a torch still lit is kept for the light level
						-- [U6 orig] plan 109i-33: the fuel byte against the turns (signed word); a burned-out torch is
						-- [U6 orig] deleted (0x1AC65) after "A torch burned out.", not unreadied
						if random(0, 1) == 0 then
							torch_lit = true
						else
							local lit = u6_torch_burn(obj, num_turns)
							if lit == nil then return false end
							if lit then torch_lit = true end
						end
					elseif obj_n == 0x102 then --invisibility ring
						if random(0, 1000) == 429 then
							actor.visible = true -- [U6 orig] 13305:88: flags &= 0xFD, another ring or not
							if u6_ring_screen() == false then return false end -- [U6 orig] 13305:89-90, before the message
							obj_name = "ring"
						else
							ring_kept = true
						end
					elseif obj_n == 0x101 then -- regeneration ring
						-- [U6 orig] 0x13305:96-102: the original increments DAT_033A here (when the status view shows this
						-- [U6 orig] actor and hp < max); 0x13A67 treats that byte as a "redraw status view" flag. nuvie's
						-- [U6 orig] hp setter refreshes the party view itself, so nothing to port.
						local hp = actor.hp + num_turns
						local max_hp = actor.max_hp
						if hp > max_hp then
							hp = max_hp
						end
						actor.hp = hp
						
						if random(0, 1000) == 734 then
							obj_name = "ring"
						end
					elseif obj_n == 0x51 then --storm cloak
						if random(0, 1000) == 588 then
							obj_name = "cloak"
							timer_set(TIMER_STORM, 0)
						else
							cloak_readied = true
						end
					end
					
					if obj_name ~= nil then
						print("A "..obj_name.." has vanished!\n")
						if by_model then
							-- [U6 orig] 13305:131: 0x1AC65, no unready before it
							if not u6_f4c_a_child_vanish(obj) then return false end
						else
							Actor.inv_remove_obj(actor, obj)
							if obj_n == 0x102 then actor.visible = true end -- (nuvie's unready of one of two rings hides the wearer again)
						end
					end
				end
			end
			-- [U6 orig] plan 109i-42 §238: 0x13305's slot loop (57-231) - the poison hit (222-226) and 0x12F9B (228) raise a
			-- [U6 orig] selected Avatar inside the hit (0x2C2E5:186 -> 0x2A8DA -> 0x2A86A -> 0x1890C, its nested 0x13305(15));
			-- [U6 orig] the loop then goes on with the next slots, the party at the castle
			g_take_hit_depth = g_take_hit_depth + 1
			local step_ok, step_r = pcall(function()
				local j
				for j=1,num_turns do
					if actor_update_flags(actor, ring_kept) == false then return false end
				end
				if actor_standing_dmg(actor) == false then return false end
				return true
			end)
			g_take_hit_depth = g_take_hit_depth - 1
			if not step_ok then error(step_r, 0) end
			if step_r == false then return false end
			actor.hit_flag = false
		end
	end

	if cloak_readied == true then
		timer_set(TIMER_STORM, 1)
	end

	local minute = clock_get_minute()
	
	clock_inc(num_turns)
	if minute + num_turns >= 60 then u6_sched_live("code", "hour") end -- plan 113s S3c-2: 13305's party loop 0x13859, before the moon
	u6_moon_update() -- [U6 orig] 0x13867..0x1393F: the moon state after the clock, only when the hour changed (plan 109i-42-2b-3)
	u6_wind_turn() -- [U6 orig] 0x13950 0x132A6(0): the wind's chance to change, every call (plan 109i-42 §31)
	if not bell_compat then u6_ambient("turn") end
	
	if minute + num_turns >= 60 then

		update_actor_schedules(teleport)
		
		--update magic points
		local party_actor
		for party_actor in party_members() do 
			local max_magic = actor_get_max_magic_points(party_actor)
			-- [U6 orig] plan 109 §387 (F4c-1 A): 13305:261-263 picks the roster records by their word's type (0x19A, 0x17A,
			-- [U6 orig] 0x179, 0x182) - a contained object's word for a member whose record a block read took: no points
			-- [U6 orig] then. (An object word of one of those four types: 0x2B549's maximum by that word - a typed stop)
			local a_w = u6_f4c_a(party_actor)
			if a_w ~= nil then
				if a_w == 0x19a or a_w == 0x17a or a_w == 0x179 or a_w == 0x182 then
					-- [U6 orig] plan 109 §439: 13305:263-269 - the MP byte += the level byte (8 bits), then clamped to
					-- [U6 orig] 0x2B549's maximum by the record's word type (0x19A INT * 2, 0x17A INT, 0x179 / 0x182 INT / 2),
					-- [U6 orig] even a maximum of 0 (ds:033A's redraw flag is not modelled)
					local amax = (a_w == 0x19a and party_actor.int * 2) or (a_w == 0x17a and party_actor.int) or math.floor(party_actor.int / 2)
					local apts = (party_actor.magic + party_actor.level) % 256
					if amax < apts then apts = amax end
					party_actor.magic = apts
					u6_set_033a() -- [U6 orig] plan 109 §513 2b-4a: 13305 0x1384D - 033A++ for each such member
				end
				max_magic = 0
			end
			if max_magic ~= 0 then -- Avatar, Mage, Swashbuckler, Musician
				local magic_pts = party_actor.magic + party_actor.level
				if magic_pts > max_magic then
					magic_pts = max_magic
				end
				party_actor.magic = magic_pts
			end
			-- [U6 orig] plan 109 §513 2b-4a: 13305 0x1384D - 033A++ for every member of these types, whatever the maximum
			local t = party_actor.obj_n
			if a_w == nil and (t == 0x19a or t == 0x17a or t == 0x179 or t == 0x182) then u6_set_033a() end
		end
		
		player_dec_alcohol(1)
	end
	-- [U6 orig] 0x13959..0x13A0E: the light level after the clock, its 0x18F86 when it changed (plan 109i-29b)
	if u6_view_light_turn(torch_lit) == false then return false end
	u6_window_reset() -- [U6 orig] plan 109 §513 C3-1b: 0x13A17 / 0x13A5A - the window 0xB6D0 again
	-- [U6 orig] plan 109i-42 §221: 0x13305 raises nobody (no 0x2A8DA / 0x2A86A / 0x1890C among its calls). In the turn
	-- [U6 orig] loop an unselected Avatar killed here (poison, 13305:218-225) stays dead until the loop's next 0x2A8DA
	-- [U6 orig] (0x2ADFF after an NPC's worktype, or the next 0x2AB7A) - a party member's turn first returns to the
	-- [U6 orig] player with him dead (0x2AB7A:123-137), and Q saves him so (0x14EDF). A selected Avatar is raised in the
	-- [U6 orig] hit itself (0x2C2E5 -> 0x2A8DA); nuvie raises him here, at the end of the time step (an approximation).
	-- [U6 orig] plan 109i-42 §228: every caller alike (repair 0x3A194, rest 0x3A1DD, arrest 0x298D0 go on after their
	-- [U6 orig] 0x13305; the next 0x2A8DA raises an unselected Avatar)
	if g_avatar_died == true and g_avatar_died_selected then
		if actor_avatar_death() == false then return false end
	end
	
	if not volcano_active and random(0,7) == 0 then
		g_update_volcano = true
	end
end

function actor_update_flags(actor, ring_kept)
	-- (plan 113b)
	local was_dead, had_inv, had_cur, had_chm = not actor.alive, actor.visible == false, actor.cursed == true, actor.charmed == true

	local random = math.random
	-- [U6 orig] plan 109 §393 (F4c-1 A): the invisibility / curse / charm timers (13305:141-192), 0x2B448 / 0x2B3D7's curse
	-- [U6 orig] test and 0x2B04E read and clear the record's flags byte ds:A0AB[r] - the block object's for a member whose
	-- [U6 orig] record a block read made a contained object: its bits 0x02 / 0x40 / 0x04; the hidden actor's own
	-- [U6 orig] visible / cursed / charmed are not the original's and are neither read nor written here
	local a_inv, a_cur, a_chm = u6_f4c_a_flags(actor)
	local a_mode = a_inv ~= nil
	local function a_cursed() local _, c = u6_f4c_a_flags(actor); return c == true end
	local function int_adj()
		if not a_mode then return actor_int_adj(actor) end
		local i = actor.int
		if a_cursed() then
			i = i - 3
			if i < 1 then i = 1 end
		end
		return i
	end
	local function str_adj()
		if not a_mode then return actor_str_adj(actor) end
		local s = actor.str
		if not a_cursed() then return s end
		if s <= 3 then return 1 end
		return s - 3
	end

	-- [U6 orig] plan 113b: 0x13305:57-231 tests the word only - a dead actor rolls too, and a poisoned one is "hit" at 0 HP
	if a_mode then
		-- (the ring flag local_a: the equipment walk has stopped before for a record with such a child, §385)
		if a_inv and not ring_kept and random(0, 0x3f) == 0 then   -- [U6 orig] 13305:141 local_a == 0 (§443)
			if int_adj() <= random(1, 0x1e) then u6_f4c_a_flags_clear(actor, 0x02) end
		end
		if actor.protected == true and random(0, 0x3f) == 0 then
			if int_adj() <= random(1, 0x1e) then actor.protected = false end
		end
		if a_cursed() and random(0, 15) == 0 then
			if int_adj() >= random(1, 0x1e) then u6_f4c_a_flags_clear(actor, 0x40) end
		end
		if a_chm and random(0, 7) == 0 then
			if int_adj() >= random(1, 0x1e) then
				-- [U6 orig] 0x2B04E: flags[r] &= 0xFB (the object's byte); the alignment bits and the worktype are the member's
				u6_f4c_a_flags_clear(actor, 0x04)
				actor.align = actor.old_align
				actor_u6_reassert_party_state(actor)
			end
		end
		if actor.paralyzed == true and random(0, 3) == 0 then
			if str_adj() >= random(1, 0x1e) then actor.paralyzed = false end
		end
	end

	do
		-- [U6 orig] status timer 0x13305:83/141: the invisibility wear-off is skipped while a party member's
		-- [U6 orig] invisibility ring (0x102) survives its own 1/1001 vanish roll (local_a, tested before the draw; plan 112u).
		if not a_mode and actor.visible == false and not ring_kept and random(0, 0x3f) == 0 then
			if actor_int_adj(actor) <= random(1, 0x1e) then
				actor.visible = true
			end
		end
		
		if not a_mode and actor.protected == true and random(0, 0x3f) == 0 then
			if actor_int_adj(actor) <= random(1, 0x1e) then
				actor.protected = false
			end
		end
		
		if not a_mode and actor.cursed == true and random(0, 15) == 0 then
			if actor_int_adj(actor) >= random(1, 0x1e) then
				actor.cursed = false
			end
		end
		
		if not a_mode and actor.charmed == true and random(0, 7) == 0 then
			if actor_int_adj(actor) >= random(1, 0x1e) then
				actor_remove_charm(actor)
			end
		end
		
		if not a_mode and actor.paralyzed == true and random(0, 3) == 0 then
			if actor_str_adj(actor) >= random(1, 0x1e) then
				actor.paralyzed = false -- [U6 orig] 0x1369E: no hand-over (0x2A8DA; plan 109i-41a-1b-2)
			end
		end
		
		if actor.asleep == true and actor.wt ~= WT_SLEEP and random(0, 15) == 0 then
			-- (§392: 0x13705 restores the record's word from ds:8C30 - the block object's word for an F4c-1 A member)
			actor.asleep = false
			actor.hit_flag = true
			Actor.u6_restore_word(actor) -- 0x13705: restore the full raw word, not nuvie's old-frame cache
			-- [U6 orig] no hand-over (0x2A8DA; plan 109i-41a-1b-2)
		end
		
		if actor.poisoned == true and actor.protected == false and random(0, 7) == 0 then
			local _, hit_ok = actor_hit(actor, 1) -- 0x1968 stays 1; the original hit rectangle itself limits display
			if hit_ok == false then return false end
		end
	end
	if was_dead and not actor.alive then
		-- (the parked record's bytes, which a save writes: its status and the flags just rolled away)
		Actor.u6_dead_rolled(actor, (had_inv and actor.visible and 0x02 or 0) + (had_chm and not actor.charmed and 0x04 or 0) + (had_cur and not actor.cursed and 0x40 or 0))
	end

end

function actor_corpser_regurgitation(actor)
   --dgb("actor_corpser_regurgitation("..actor.name..")\n");
   if actor.corpser_flag == false then return end
   
   if actor.wt == WT_PLAYER then
      print("\n"..Actor.u6_name(actor)..":\nARGH!\n") -- [U6 orig] 0x26D38: 0x1D15C's name (plan 109i-42 §157)
   end
   
   local random = math.random
   local val = random(1, 0x1e)
     
   if val < actor_str_adj(actor) then
      play_sfx(SFX_CORPSER_REGURGITATE, true)
      print(Actor.u6_name(actor).." regurgitated!\n") -- [U6 orig] 0x26D75: 0x1D15C's name printed as it is (no capital), then " regurgitated!\n" (plan 109i-42 §157)
      actor.corpser_flag = false -- [U6 orig] 0x26D95: no hand-over (0x2A8DA; plan 109i-41a-1b-2)
   else
      local _, hit_ok = actor_hit(actor, random(1, 0xf))
      if hit_ok == false then return false end
      actor.mpts = 0
   end
   
end

-- [U6 orig] the worktype part of remove_charm 0x2B04E, also run for uncharmed party members on every
-- [U6 orig] dispatch (0x29BDA head). alignment GOOD for party members; worktype = combat_mode when the
-- [U6 orig] combat flag (objlist 0x1C69) is set, else NOTHING in solo mode (0x1C6A != 0xFF), else FOLLOW.
function actor_u6_reassert_party_state(actor)
	if u6_party_bit(actor) then
		actor.align = ALIGNMENT_GOOD
	end
	if party_is_in_combat_mode() then
		actor.wt = actor.combat_mode
	elseif player_is_in_solo_mode() then
		actor.wt = WT_NOTHING
	else
		actor.wt = WT_FOLLOW
	end
end

function actor_remove_charm(actor)

	if actor.charmed == true then
		actor.charmed = false;
		actor.align = actor.old_align
		-- [U6 orig] 0x2B04E: no hand-over (0x2A8DA; plan 109i-41a-1b-2)
		-- [U6 orig] remove_charm 0x2B04E (FUN_2aff_005e): after restoring the alignment (party -> GOOD) the
		-- [U6 orig] worktype is restored for ANY actor: combat-mode flag (objlist 0x1C69) != 0 -> the actor's
		-- [U6 orig] saved combat_mode (objlist 0x12F1); else solo byte (objlist 0x1C6A) == 0xFF (party mode)
		-- [U6 orig] -> 1 FOLLOW, otherwise (solo mode) -> 0 NOTHING.
		actor_u6_reassert_party_state(actor)
		return true
	end
	
	return false
end

function actor_yell_for_help(attacking_actor, defending_actor, dmg)

   if defending_actor.hp == 0 then
     return
   end

   if defending_actor.luatype == "actor" and defending_actor.align == ALIGNMENT_NEUTRAL and defending_actor.in_party == false then
      local actor_base = actor_tbl[defending_actor.obj_n]

      if attacking_actor.wt == WT_PLAYER and actor_base ~= nil then
         if actor_base[7] ~= 0 and dmg > 0 then  --[7] == can_talk 
            print("`"..Actor.u6_name(defending_actor).." yells for help!\n") -- [U6 orig] 0x2CC70: 0x1D15C's name (plan 109i-42 §157)
            activate_city_guards()
         end
      end

      if defending_actor.wt >= 0x80 then
         if attacking_actor.wt == WT_PLAYER then
            if defending_actor.obj_n == 0x188 then -- musician
               -- [U6 orig] plan 109 S8b: 0x2CC0E:34 - the full saved word ds:8C30 (with the original list model)
               if u6_model_active() then Actor.u6_restore_word(defending_actor)
               else defending_actor.frame_n = defending_actor.old_frame_n end
            end
            defending_actor.wt = WT_ATTACK_PARTY
         end

      else

         if attacking_actor.align ~= ALIGNMENT_GOOD then
            defending_actor.align = ALIGNMENT_GOOD
         else
            defending_actor.align = ALIGNMENT_CHAOTIC
         end

         if defending_actor.temp == true then
            defending_actor.wt = WT_ASSAULT
         end
      end

   end

end

function can_get_obj_override(obj) --meat, ribs, dead animal. These are toptile objects and need an override check.
	if obj.obj_n == 209 or obj.obj_n == 210 or obj.obj_n == 211 then
		return true
	end
	return false
end

function actor_get_obj(actor, obj)

	if obj.getable == false then
		print("\n\nNot possible.")
		return false
	end
	
	if Actor.can_carry_obj_weight(actor, obj) == false then
		print("\n\nThe total is too heavy.")
		return false
	end

	local player_loc = player_get_location()
	local i
	local caught_stealing = false
	if player_loc.z == 0 and obj.ok_to_take == false then --stealing logic only applies to surface level.
		player_subtract_karma(1)
		if play_sfx(SFX_FAILURE, true, true) == false then return false end -- plan 109i-23: a refused checked wait stops here
		for i=1,0xff do --perm actors (temporary ones are records 0xE0.., or 203.. in old saves)
			local actor = Actor.get(i)

			if actor.obj_n ~= 0 and actor.temp == false and actor.alive == true and actor.z == player_loc.z and actor.in_party == false and actor.align == ALIGNMENT_NEUTRAL and actor.asleep == false then
				if actor_find_max_xy_distance(actor, player_loc.x, player_loc.y) < 0x6 then
					print("\n\n\"Stop Thief!!!\"\n")
					activate_city_guards()
					caught_stealing = true
					break
				end
			end
		end
		
		if caught_stealing == false then
			print("\n\nStealing!!!\n")
		end
	end
	
	obj.ok_to_take = true

   Obj.moveToInv(obj, actor.actor_num)
   subtract_movement_pts(actor, 3)

	return true
end

function activate_city_guards()
--dgb("activate_city_guards()")
   -- [U6 orig] plan 109 S8b: with the original list model the C++ 0x2CAFE (Event::u6_city_alarm: karma -5, raw
   -- worktype bytes, the lute player's saved word); this Lua copy stays for nuvie's own lists
   if u6_city_alarm() then return end
   local i
   local player_loc = player_get_location()
   local cx, cy = u6_view_centre() -- [U6 orig] 0x2CB66 (guards < 0x20) / 0x2CBAA (others < 6): the centre (plan 109i-41a-2a)
   
   player_subtract_karma(5)
   
   for i=1,0xff do
      local actor = Actor.get(i)
   
      if actor.alive == true and actor.z == player_loc.z and actor.in_party == false and actor.align == ALIGNMENT_NEUTRAL then
         if actor.obj_n == 0x17e then -- guard
            if actor_find_max_xy_distance(actor, cx, cy) < 0x20 then
               actor.wt = WT_GUARD_ARREST_PLAYER
            end
         else
            if actor.wt ~= WT_STATIONARY 
             and actor.wt ~= WT_NOTHING
             and actor.wt ~= WT_PLAYER
             and actor.paralyzed == false
             and actor.asleep == false
             and actor.corpser_flag == false then
               if actor_find_max_xy_distance(actor, cx, cy) < 0x6 then
                  if actor.wt < 0x80 then
                     actor.wt = WT_UNK_13
                  else
                     if actor.wt > 0x86 then
                        if actor.obj_n == 0x188 then
                           actor.frame_n = actor.old_frame_n
                        end
                        actor.wt = WT_ATTACK_PARTY
                     end
                  end
               end
            end
         end
      end
   end
end

function actor_catch_up_to_party(actor)
   local target_actor = nil
   local actor_x = actor.x
   local actor_y = actor.y
   local var_2 = 0x32
   local party_actor
   local random = math.random

   for party_actor in party_members() do 

      if party_actor.alive == true and actor_ok_to_attack(actor, party_actor) == true then
   
         -- [U6 orig] plan 109i-42 §219a: 0x29723 reads roster[i]'s ds:6828 (a member inside record 0: (0, Y & 0x3C0))
         local party_actor_x, party_actor_y = u6_actor_record_xy(party_actor)
         local var_4 = (party_actor_x - actor_x) * (party_actor_x - actor_x) + (party_actor_y - actor_y) * (party_actor_y - actor_y)
         if var_4 < var_2 or var_4 == var_2 and random(0, 1) ~= 0 then
            var_2 = var_4
            target_actor = party_actor
         end
      end
   end

   if target_actor == nil then
      actor_move_towards_loc(actor, party_avg_x, party_avg_y)
      return false 
   end

   local tx, ty = u6_actor_record_xy(target_actor)
   actor_move_towards_loc(actor, tx, ty)

   tx, ty = u6_actor_record_xy(target_actor)                          -- [U6 orig] read again after the move
   if abs(tx - actor.x) > 1 or abs(ty - actor.y) > 1 then
     return false
   end

   return true --reached party
end

function caught_by_guard(actor)

   local lord_british = Actor.get(6)
   
   -- [U6 orig] guard arrest 0x298D0 (FUN_25d7_3b60): if talk-flag byte 5 (objlist 0x17F1+5 = actor 5's
   -- [U6 orig] flags, ds:B2F0) bit 0x80 is clear - the copy-protection questions have not been answered -
   -- [U6 orig] the guard just goes back to its post (wt 0x81) and nobody is arrested.
   if Actor.get_talk_flag(Actor.get(5), 7) == false then
      actor.wt = 0x81
      return
   end
   -- [U6 orig] otherwise: "\n\"Thou art under arrest!\"\n\n\"Wilt thou come quietly?\"" (3D32:25F), wait for Y/N;
   -- [U6 orig] Y: awaken text (3D32:297), full redraw (0x39231), party teleport mode 0 (no fade/walk-in) to
   -- [U6 orig] (0xE7,0xBA,0), advance 60 min until hour 8, lockpicks (0x3F) deleted, keys (0x40) of quality 9
   -- [U6 orig] moved into the desk (0xB1) at (0xEB,0xB7), the steel door (300) at (0xE7,0xB8) set to frame 9;
   -- [U6 orig] N: "No\n\n\"Then defend thyself, rogue!\"\n" (3D32:2D9), city guards activated, this guard and
   -- [U6 orig] every wt 0x12 actor -> wt 8 ASSAULT, alignment EVIL. The nuvie fades are presentation only.
   
   Actor.show_portrait(actor)
   
   print("\n\"Thou art under arrest!\"\n\n\"Wilt thou come quietly?\"\n\n:")
   
   local var_6 = input_select("yn", false)
   
   actor.wt = 0x81
   
   Actor.hide_portrait()
   
   if var_6 == "Y" then
      print("es\n\nThe guard strikes thee unconscious!\n\nThou dost awaken to...\n")
      -- [U6 orig] sub_2ACA1 = ours 0x39231 (Ghidra FUN_3789_09a1, 0x24 bytes): the full redraw - 0x391CC, 17B0 = 0,
      -- [U6 orig] 2A48 = 1, 0x1297E(1), 0x18146, 0x18F86 (with the shadow list; plan 109i-42 §81)
      u6_full_redraw(false)
      
      fade_out()
      
      if party_is_in_combat_mode() then
         party_mode_reset() -- [U6 orig] party-mode reset 0x2B1AC: combat off, worktypes, Shamino warning ds:17B6 re-armed (0x298D0:25, only in combat)
      end
   
      -- [U6 orig] 0x2994E -> 0x18668 -> 0x185BE moves the whole roster and runs 0x13B62 after placing it - with the shadow
      -- [U6 orig] list the translated 0x18668 (plan 109i-42-1), without it Player::move's own 0x185BE (plan 109 §496)
      -- [U6 orig] plan 109 §469: aboard, the jail's window writes the roster out with the vehicle's block (record 0 stays)
      if u6_shadow_active() and party_u6_arrest_aboard() == false then return false end
      player_move(0xe7, 0xba, 0, true)
   
      local cur_hour = clock_get_hour()
      while cur_hour ~= 8 do
         if advance_time(60) == false then return false end
      	cur_hour = clock_get_hour()
      	--FIXME need to pause and update screen so player can see the sun-moon display move.
      end
   
      for party_actor in party_members() do 
         for var_4 in actor_inventory(party_actor, true) do -- recursively search containers in inventory.
            -- [U6 orig] sub_CC5E = ours 0x1B1EE (Ghidra FUN_194c_1d2e, 0x32 bytes). objlist_obj_flags = file 0x000 (ds:A0AB); &0x18 = position type container/inventory.
            --if((*(var_4 + objlist_obj_flags) & 0x18) == 0 || sub_CC5E(var_4, *(di + objlist_party_roster)) == 0)
            --   break
   
            if var_4.obj_n == 0x3f then --lockpick
               Actor.inv_remove_obj(party_actor, var_4)
            end
   
            if var_4.obj_n == 0x40 and var_4.quality == 9 then --key
            
               local obj = map_get_obj(0xeb, 0xb7, 0, 0xb1) --desk
               if obj ~= nil then
                  Obj.moveToCont(var_4, obj)
               end
            end   
         end
      end
 
      local obj = map_get_obj(0xe7, 0xb8, 0, 0x12c) --steal door
      if obj ~= nil then
         obj.frame_n = 9 --close and lock door.
      end
      
      u6_music_select() -- [U6 orig] plan 109i-42 §274: 0x298D0's 09A8 (0x29A91) after the door, before 12C6C
      fade_in()
      
   --[[
      -- [U6 orig] word_31D08 = ours 0x40298 (ds:2A48); sub_E5F2 = ours 0x1CB82 (Ghidra FUN_194c_33ca, 0x45B bytes); sub_46DC = ours 0x12C6C (FUN_11fb_0cdc, xref-heavy). Not yet analysed.
      word_31D08 = 1
      sub_E5F2()
      music_play_song()
      ax = sub_46DC()
   --]]
   else
   
      print("o\n\n\"Then defend thyself, rogue!\"\n")
      activate_city_guards()
      actor.wt = WT_ASSAULT
      actor.align = ALIGNMENT_EVIL
   
      local i 
      for i=0,0xff do -- [U6 orig] plan 109 S8b: 0x298D0:72 from record 0 (codex)
         local a = Actor.get(i)
         if a.wt == WT_GUARD_ARREST_PLAYER then
            a.wt = WT_ASSAULT
            a.align = ALIGNMENT_EVIL
         end
      end
   
   end

   return
end

-- [U6 orig] ds:1BB8; plan 109i-42 §219i: entries 17-18 are the two bytes after the table ("wa" of a string) that 0x2F3C2's
-- [U6 orig] trail index old*2 + new/2 reaches for old 7 (NW) and a step S / W (the bridge keeps frame & 0x3F: 55 / 33)
local tangle_vine_frame_n_tbl = {
1, 3, 1, 4,
5, 0, 4, 0,
1, 2, 1, 5,
2, 0, 3, 0,
119, 97
}

function move_tanglevine(actor, new_direction)
   local actor_x = actor.x
   local actor_y = actor.y
   -- [U6 orig] plan 109i-42 §219i: 0x2F3C2 takes the last step from the movement flags & 7 (actor.move_dir, original
   -- [U6 orig] numbering, read before the step), not the facing; a step with (new xor old) == 4 is refused. A new vine
   -- [U6 orig] keeps the reused slot's flags (odd values included)
   local old8 = actor.move_dir
   local new8 = u6_orig_dir[new_direction]
   
   if bit32.bxor(new8, old8) ~= 4 then

      if actor_move(actor, new_direction, 1) ~= 0 then
         local player_loc = player_get_location()

         -- [U6 orig] 0x2F3C2 (plan 109i-42 §138): sub_1A867(z, y, x, qword = vine << 8, flags 0x20, 0x16E | frame << 10) -
         -- [U6 orig] a temporary trail whose quality is the vine's actor number (shadow model record included)
         u6_vine_trail(actor, actor_x, actor_y, player_loc.z, tangle_vine_frame_n_tbl[old8 * 2 + math.floor(new8 / 2) + 1])
         
         actor.frame_n = tangle_vine_frame_n_tbl[new_direction * 4 + math.random(0, 3) + 1]

         return true
      end
   end

   return false
end

function actor_wt_front(actor)
	--dgb("actor_wt_front("..actor.name..")\n")
	local front = actor_wt_front_1FB6E(actor)
	if front == false then return false end -- plan 109i-24
	if front ~= 0 then
		if actor.in_party == true then 
			if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
		else
			if actor_find_max_xy_distance(actor, party_avg_x, party_avg_y) >= 8 then
				subtract_movement_pts(actor, 5)
			else
				if actor ~= wt_front_target_actor then
					if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
				else
					if math.random(0, 7) ~= 0 then
						if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
					else
						actor_move_towards_loc(actor, party_avg_x, party_avg_y)
					end
				end
			end
		end
		
		return
	end
	
	return
end

function actor_wt_front_1FB6E(actor)
   --dgb("actor_wt_front_1FB6E()\n")
   -- [U6 orig] 0x2E109-0x2E128: (EBFB == 0 or EBF7 == 0 - actor 0) and not party; nil (EBF7 = -1) kept as a defensive
   -- [U6 orig] guard (a non-party front actor is itself a formation candidate after a fresh 0x2A4B6)
   if (wt_num_monsters_near == 0 or wt_front_target_actor == nil or wt_front_target_actor.actor_num == 0) and actor.in_party == false then
      subtract_movement_pts(actor, 5)
      return 1
   end
   
   local player_loc = player_get_location()
   -- [U6 orig] 0x2E15C/0x2E172/0x2E25A/0x2E29A (plan 109i-41a-2a): a party member's reference is roster slot 0 (ds:3533),
   -- [U6 orig] not the selected actor
   local roster0 = party_get_member(0)
   
   local centre_x,centre_y,diff_x,diff_y,var_1E,var_24,var_14,var_12,var_20,var_1C,var_10,target_x,target_y,var_E
   -- [U6 orig] plan 109i-42 §219f: 0x2E0FE reads the records' ds:6828 (the actor, EBF7, roster[0], the reference)
   local actor_x, actor_y = u6_actor_record_xy(actor)
   if actor.in_party == false then 
      centre_x = party_avg_x
      centre_y = party_avg_y
      local fx, fy = u6_actor_record_xy(wt_front_target_actor)
      diff_x = fx - centre_x
      diff_y = fy - centre_y
   else
      centre_x, centre_y = u6_actor_record_xy(roster0)
      diff_x = combat_avg_x - centre_x
      diff_y = combat_avg_y - centre_y
   end
   
   --dgb("actor_wt_front_1FB6E() actor = ("..actor_x..","..actor_y..") centre = ("..centre_x..","..centre_y..") player = ("..player_loc.x..","..player_loc.y..")\n")
   var_1E = u6_s16((actor_x - centre_x) * diff_y - (actor_y - centre_y) * diff_x)   -- [U6 orig] §219f: a word
   if var_1E <= 0 then
      var_24 = 0
   else
      var_24 = 1
   end
   
   if var_1E == 0 then
      var_24 = math.random(0, 1)
   end
   
   if diff_y <= 0 then
      var_14 = -1
   else
      var_14 = 1
   end
   
   if diff_x <= 0 then
      var_12 = 1
   else
      var_12 = -1
   end
   
   if var_24 == 0 then
      var_14 = -var_14
      var_12 = -var_12
   end
   
   local tmp_actor
   if actor.in_party == true then
      tmp_actor = roster0
   else
      tmp_actor = wt_front_target_actor
   end
   
   --dgb("tmp_actor = "..tmp_actor.name.." at ("..tmp_actor.x..","..tmp_actor.y..")\n")
   -- [U6 orig] 0x2E262..0x2E2F1: 16-bit words - the products' low words, signed sums, CWD / word IDIV (toward 0)
   local s16 = function(v) return (v + 0x8000) % 0x10000 - 0x8000 end
   local idiv = function(a, b) local q = a / b; if q < 0 then return math.ceil(q) end return math.floor(q) end
   local ref_x, ref_y = u6_actor_record_xy(tmp_actor)
   var_20 = s16((ref_x - centre_x) * diff_x + (ref_y - centre_y) * diff_y)
   if roster0 ~= nil and tmp_actor.actor_num == roster0.actor_num then -- 0x2E29A: the reference is roster slot 0
      var_20 = s16(var_20 + abs(diff_x) + abs(diff_y))
   end
   
   var_1C = s16(diff_x * diff_x + diff_y * diff_y)
   if var_1C == 0 then
      var_1C = 1
   end
   
   --dgb("getting target var_20 = "..var_20.." diff_x = "..diff_x.." diff_y = "..diff_y.." var_1C = "..var_1C.."\n")
   target_x = s16(idiv(s16(var_20 * diff_x), var_1C) + centre_x)
   target_y = s16(idiv(s16(var_20 * diff_y), var_1C) + centre_y)
   
   unk_30A72 = 0
   
   -- [U6 orig] 0x2E2FD..0x2E320: the cache origin ds:BBC8/BBCA of the last 0x18146 ((centre - 16) & 0x3F8), signed
   local chunk_x, chunk_y = u6_cache_origin()
   if chunk_x == nil then
      local cx, cy = u6_view_centre()
      chunk_x = (cx - 16) % 1024; chunk_x = chunk_x - chunk_x % 8
      chunk_y = (cy - 16) % 1024; chunk_y = chunk_y - chunk_y % 8
   end
   
   local found_actor = false
   repeat
      if target_x < chunk_x or chunk_x + 0x27 < target_x or target_y < chunk_y or chunk_y + 0x27 < target_y or (actor_x == target_x and actor_y == target_y) then
         unk_30A72 = 1
         --dgb("combat_front returned. too far away. actor=("..actor_x..","..actor_y..") target=("..target_x..","..target_y..") chunk=("..chunk_x..","..chunk_y..")\n")
         return 1
      end
   
      -- [U6 orig] §219f: 0x19FFD(y, x, 0) - an actor whose record is on the square (not map_get_actor's native squares,
      -- [U6 orig] actor 0, body parts); the trials are words, |s16(trial - k)| by 0x3C3B:000C (abs16), x when ex < ey
      found_actor = u6_actor_at_record(target_x, target_y) ~= nil
   
      if found_actor then
         var_10 = s16((target_x + var_14 - centre_x) * diff_x + (target_y - centre_y) * diff_y)
         var_E = s16((target_x - centre_x) * diff_x + (target_y + var_12 - centre_y) * diff_y)
         local function abs16(v) v = s16(v); if v < 0 then v = s16(-v) end; return v end
   
         if abs16(var_10 - var_20) < abs16(var_E - var_20) then
            target_x = target_x + var_14
         else
            target_y = target_y + var_12
         end
      end
   until found_actor == false
   
   
   local mpts = actor.mpts
   if actor_move_towards_loc(actor, target_x, target_y) ~= 0 then
      local ax, ay = u6_actor_record_xy(actor)                         -- [U6 orig] fresh record reads after the move
      if actor.in_party == false or ax == target_x and ay == target_y then
         return 0
      end
   
      if wt_num_monsters_near == 0 then
         actor.mpts = mpts
      end
   
      if actor_move_towards_loc(actor, target_x, target_y) ~= 0 then
         return 0
      end
   else
      actor.mpts = mpts
   end
   
   if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
   
   return 0
end

function actor_wt_rear(actor)
   --dgb("actor_wt_rear()\n")
   local var_C = 0
   local player_loc = {}
   player_loc.x, player_loc.y = u6_view_centre() -- [U6 orig] 0x2E4D8/0x2E635/0x2E647: the centre (plan 109i-41a-2a)
   local var_2,var_4,avg_y,avg_x,dx,ax,avg_x_diff, avg_y_diff
   if actor.in_party == false then
      
      if wt_num_monsters_near == 0 then subtract_movement_pts(actor, 5) return end
      
      var_4 = wt_rear_min_monster
      var_2 = wt_rear_max_monster
      
      if var_4 == nil then var_4 = actor end
      if var_2 == nil then var_2 = actor end
      
      avg_x = combat_avg_x
      avg_y = combat_avg_y
      avg_x_diff = party_avg_x - combat_avg_x
      avg_y_diff = party_avg_y - combat_avg_y
      
   else
      
      if wt_num_monsters_near == 0 then actor_move_towards_loc(actor, player_loc.x, player_loc.y) return end
      
      var_4 = wt_rear_max_party
      var_2 = wt_rear_min_party
      -- [U6 orig] actor_wt_rear 0x2E4B9:43: the party-side indices are used as they are (no self fallback,
      -- [U6 orig] unlike the monster side). They start as 0 = actor record 0, modelled here with Actor.get(0).
      if var_4 == nil then var_4 = Actor.get(0) end
      if var_2 == nil then var_2 = Actor.get(0) end
      avg_x = party_avg_x
      avg_y = party_avg_y
      avg_x_diff = combat_avg_x - party_avg_x
      avg_y_diff = combat_avg_y - party_avg_y
   end
   
   local var_10 = 0x7fff
   local align = actor.align
   local i, var_12
   for i=0,0xff do
      local a = Actor.get(i)
      
      if a.alive and a.wt == WT_FRONT and a.align == align then
         
         -- [U6 orig] plan 109i-42 §219g: 0x2E4B9 reads the records' ds:6828; the dots / crosses are words (mul, add / sub
         -- [U6 orig] dx, ax: 0x2E5B7-0x2E5D6, 0x2E602-0x2E620, 0x2E6B6-0x2E6D4, 0x2E6ED-0x2E70C, 0x2E762-0x2E781)
         local ax_, ay_ = u6_actor_record_xy(a)
         var_12 = u6_s16((ax_ - avg_x) * avg_x_diff + (ay_ - avg_y) * avg_y_diff)

         if var_12 < var_10 then var_10 = var_12 end
         
      end
      
   end
   
   local actor_x, actor_y = u6_actor_record_xy(actor)
   var_12 = u6_s16((actor_x - avg_x) * avg_x_diff + (actor_y - avg_y) * avg_y_diff)
   local mpts = actor.mpts
   -- [U6 orig] C = 1 when the move returned 0 (`neg ax; sbb ax, ax; inc ax`); nuvie had (r and -1 or 0) + 1 - always 0, the
   -- [U6 orig] number 0 being true in Lua: a failed formation move never fell back to the attack
   local function failed(r) if r == 0 then return 1 end return 0 end
   local var_C 
   if actor.in_party == false or actor_find_max_xy_distance(actor, player_loc.x, player_loc.y) <= 3 then
      
      if var_12 < var_10 then
         
         var_12 = u6_s16((actor_x - avg_x) * avg_y_diff - (actor_y - avg_y) * avg_x_diff)
         
         local s4x, s4y = u6_rear_xy(var_4)
         if s4x == nil then return false end
         if u6_s16((s4x - avg_x) * avg_y_diff - (s4y - avg_y) * avg_x_diff) >= var_12 then
            
            local s2x, s2y = u6_rear_xy(var_2)
            if s2x == nil then return false end
            if u6_s16((s2x - avg_x) * avg_y_diff - (s2y - avg_y) * avg_x_diff) <= var_12 then
               
               var_C = 1
               
            else
               
               var_C = failed(actor_move_towards_loc(actor, actor_x + avg_y_diff, actor_y - avg_x_diff))
            end
            
         else
            
            var_C = failed(actor_move_towards_loc(actor, actor_x - avg_y_diff, actor_y + avg_x_diff))
         end
         
      else
         
         var_C = failed(actor_move_towards_loc(actor, actor_x - avg_x_diff, actor_y - avg_y_diff))
      end
      
   else
      
      var_C = failed(actor_move_towards_loc(actor, player_loc.x, player_loc.y))
   end
   
   if var_C ~= 0 then
      
      actor.mpts = mpts
      if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
   end


end

function actor_wt_flank(actor)

   -- [U6 orig] 0x2E7FC/0x2E81D/0x2E82F/0x2E9A9..0x2EA05: the centre (plan 109i-41a-2a)
   local player_x, player_y = u6_view_centre()
   
   local random = math.random
   local abs = abs
   
   if wt_num_monsters_near == 0 or actor.in_party == false and actor_find_max_xy_distance(actor, player_x, player_y) > 7 then
   
      if actor.in_party == true and actor_find_max_xy_distance(actor, player_x, player_y) > 2 then
         local mpts = actor.mpts
         actor_move_towards_loc(actor, player_x, player_y)
         actor.mpts = mpts
      end
   
      subtract_movement_pts(actor, 5)
      return 
   end
   
   local actor_align = actor.align
   -- [U6 orig] plan 109i-42 §219d: 0x2E7E2 reads the attacker's / each candidate's / the target's ds:6828; the
   -- [U6 orig] determinants are 16-bit (mul keeps AX, sub dx, ax: 0x2E8A1-0x2E8B2, 0x2EA32-0x2EA50), compared signed
   local actor_x, actor_y = u6_actor_record_xy(actor)
   local tmp_x = combat_avg_x - party_avg_x
   local tmp_y = combat_avg_y - party_avg_y
   local var_20 = u6_s16((actor_x - party_avg_x) * tmp_y - (actor_y - party_avg_y) * tmp_x)
   
   local var_1E, var_10, var_E
   
   if var_20 <= 0 then
   
      var_1E = 0
   else
   
      var_1E = 1
   end
   
   if var_20 == 0 then
   
      var_1E = random(0, 1)
   end
   if var_1E == 0 then
   
      var_10 = -tmp_y
      var_E = tmp_x
      var_20 = u6_s16(-var_20)
   else
   
      var_10 = tmp_y
      var_E = -tmp_x
   end
   
   local var_1A = -0x8000
   local target_actor = nil
   
   local i, tmp_actor
   for i=0,0xff do                                                      -- [U6 orig] 0..255, objw != 0 (export 62-64)
      tmp_actor = Actor.get(i)
   
      if tmp_actor ~= nil
       and tmp_actor.obj_n ~= 0
       and tmp_actor.alive == true
       and tmp_actor.align ~= actor_align
       and actor_ok_to_attack(actor, tmp_actor) == true
       and (actor_align ~= ALIGNMENT_GOOD or alignment_is_evil(tmp_actor.align) == true)
       and (actor_align ~= ALIGNMENT_EVIL or tmp_actor.align == ALIGNMENT_GOOD or tmp_actor.align == ALIGNMENT_CHAOTIC) then
      
         local target_x, target_y = u6_actor_record_xy(tmp_actor)

         if (tmp_actor.wt ~= WT_RETREAT and tmp_actor.wt ~= WT_FLEE and tmp_actor.wt ~= WT_MOUSE or player_x - 5 <= target_x and player_x + 5 >= target_x and player_y - 5 <= target_y and player_y + 5 >= target_y)
          and (abs(target_x - player_x) <= 7 and abs(target_y - player_y) <= 7 or abs(target_x - actor_x) <= 5 and abs(target_y - actor_y) <= 5) then

            local var_1C = u6_s16((target_x - party_avg_x) * tmp_y - (target_y - party_avg_y) * tmp_x)
            if var_1E == 0 then
            
               var_1C = u6_s16(-var_1C)
            end
   
            if var_1C > var_1A then
            
               var_1A = var_1C
               target_actor = tmp_actor
            end
         end
      end
   end
   
   if target_actor == nil then
      actor_move_towards_player(actor)
      return
   end
   
   u6_set_pick_rec(target_actor) -- [U6 orig] plan 109i-42 §245: 0x2E7E2 B6B3 = the best candidate (2E7E2:97)
   g_obj = target_actor
   tmp_x, tmp_y = u6_actor_record_xy(target_actor)                      -- [U6 orig] export 98-99
   local foe_x, foe_y = tmp_x, tmp_y
   
   local should_move_actor = false
   local weapon_obj = actor_get_weapon(actor, target_actor)
   local weapon_range = get_weapon_range(weapon_obj.obj_n)
   -- [U6 orig] plan 109i-42 §219c: 0x2E7E2 |dx| < 8, |dy| < 8, ds:196C <= the range, then LOS 0x2BB2F (export 100-108)
   if abs(tmp_x - actor_x) < 8 and abs(tmp_y - actor_y) < 8 and Actor.get_range(actor, tmp_x, tmp_y) <= weapon_range then
   
      if sub_1D59F(actor, tmp_x, tmp_y, weapon_range) == false then
         if random(0, 1) == 0 then
            -- [U6 orig] plan 109i-42 §219b: 0x2E7E2 (export 113-126) - (aX + dy, aY - dx) or (aX - dy, aY + dx)
            tmp_x = foe_y - actor_y + actor_x
            tmp_y = actor_y - (foe_x - actor_x)
         else
            tmp_x = actor_x - (foe_y - actor_y)
            tmp_y = foe_x - actor_x + actor_y
         end
         should_move_actor = true
      else
         if actor_attack(actor, tmp_x, tmp_y, actor.z, weapon_obj, target_actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
         subtract_movement_pts(actor, 10)
      end
   else
   
      if var_10 <= 0 then
      
         if var_10 < 0 then
         
            tmp_x = tmp_x - 1
         end
      else
      
         tmp_x = tmp_x + 1
      end
      if var_E <= 0 then
         if var_E < 0 then
            tmp_y = tmp_y - 1
         end
      else
         tmp_y = tmp_y + 1
      end
      should_move_actor = true
   end
   
   if should_move_actor == true then
   
      local mpts = actor.mpts
      if actor_move_towards_loc(actor, tmp_x, tmp_y) == 0 then
      
         actor.mpts = mpts
         if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
      end
   end
   
   return 
end


function actor_wt_berserk(actor)
   local target_actor = nil
   local alignment = actor.align
   -- [U6 orig] plan 109i-42 §219c: 0x2EC2A - the attacker's and each candidate's ds:6828; the scan is 0..255
   -- [U6 orig] (0x2EC7A) and drops an empty record (objw 0, 0x2EC83)
   local actor_x, actor_y = u6_actor_record_xy(actor)
   local max_stats = 0

   local i
   for i=0,0xff do
      local tmp_actor = Actor.get(i)
      local cand_x, cand_y = u6_actor_record_xy(tmp_actor)

      if tmp_actor ~= nil
       and tmp_actor.obj_n ~= 0
       and tmp_actor.alive == true
       and tmp_actor.actor_num ~= actor.actor_num
       and math.max(abs(cand_x - actor_x), abs(cand_y - actor_y)) <= 8
       and actor_ok_to_attack(actor, tmp_actor) == true
       and (alignment ~= ALIGNMENT_GOOD or tmp_actor.align == ALIGNMENT_EVIL)
       and (alignment ~= ALIGNMENT_EVIL or tmp_actor.align == ALIGNMENT_GOOD)
       and (alignment ~= ALIGNMENT_CHAOTIC or (tmp_actor.align ~= ALIGNMENT_CHAOTIC and tmp_actor.align ~= ALIGNMENT_NEUTRAL)) then
         local combined_stats = tmp_actor.str + tmp_actor.dex + tmp_actor.int
         if combined_stats > max_stats then
            max_stats = combined_stats
            target_actor = tmp_actor
         end
      end
   end

   if target_actor == nil then
      if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
      subtract_movement_pts(actor, 5)
      return
   end

   local target_x, target_y = u6_actor_record_xy(target_actor)
   local foe_x, foe_y = target_x, target_y
   local weapon_obj = actor_get_weapon(actor, target_actor)
   local weapon_range = get_weapon_range(weapon_obj.obj_n)

   -- [U6 orig] plan 109i-42 §219c: 0x2ED97-0x2EDBE |dx| < 8, |dy| < 8, ds:196C <= the range; LOS 0x2BB2F (0x2EDD9)
   if abs(target_x - actor_x) < 8 and abs(target_y - actor_y) < 8 and Actor.get_range(actor, target_x, target_y) <= weapon_range then

      u6_set_pick_rec(target_actor) -- [U6 orig] plan 109i-42 §245: 0x2EC2A B6B3 = the target in range (2ED25:34)
      --g_obj = target_actor
      if sub_1D59F(actor, target_x, target_y, weapon_range) == false then
      
         if math.random(0, 1) == 0 then
            -- [U6 orig] plan 109i-42 §219b: 0x2EC2A (0x2EE02..; continuation 0x2ED25) - (aX + dy, aY - dx) or (aX - dy, aY + dx)
            target_x = foe_y - actor_y + actor_x
            target_y = actor_y - (foe_x - actor_x)
         else
            target_x = actor_x - (foe_y - actor_y)
            target_y = foe_x - actor_x + actor_y
         end
      else
         if actor_attack(actor, target_x, target_y, actor.z, weapon_obj, target_actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
         subtract_movement_pts(actor, 15)
         return
      end

   end

   local mpts = actor.mpts
   if actor_move_towards_loc(actor, target_x, target_y) == 0 then
      actor.mpts= mpts
      if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
   end

   subtract_movement_pts(actor, 5)
   return
end

function actor_wt_guard_arrest_player(actor)
	if actor_catch_up_to_party(actor) == true then
		return caught_by_guard(actor)
	end
end

function actor_wt_combat_tanglevine(actor)
   local random = math.random
   local di
   local abs = abs
   
   local target = actor_find_target(actor)
   u6_set_pick_rec(target) -- [U6 orig] plan 109i-42 §245: 0x2F4E6 B6B3 = 0x2DD5E(actor) (2F4E6:16)
   if target ~= nil then

      -- [U6 orig] plan 109i-42 §219h: 0x2F4E6 reads the target's and the vine's ds:6828
      local target_x, target_y = u6_actor_record_xy(target)
      local actor_x, actor_y = u6_actor_record_xy(actor)
      if abs(target_x - actor_x) < 2 and abs(target_y - actor_y) < 2 and random(0, 1) ~= 0 then
      
         if actor_attack(actor, target_x, target_y, actor.z, actor, target) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
         subtract_movement_pts(actor, 10)
         return
      end

      if abs(target_x - actor_x) < 5 and abs(target_y - actor_y) < 5 and random(0, 3) == 0 then
      
         target_x = target_x - actor_x
         target_y = target_y - actor_y

         if abs(target_x) <= abs(target_y) then
         
            di = (target_y <= 0) and DIR_NORTH or DIR_SOUTH

            if move_tanglevine(actor, di) == false then -- [U6 orig] 0x2F615: a failed step tries the other axis (plan 109i-42 §138)
            
               di = (target_x <= 0) and DIR_WEST or DIR_EAST
               move_tanglevine(actor, di)
               return
            end
         
         else
         
            di = (target_x <= 0) and DIR_WEST or DIR_EAST

            if move_tanglevine(actor, di) == false then -- [U6 orig] 0x2F63B: a failed step tries the other axis (plan 109i-42 §138)
            
               di = (target_y <= 0) and DIR_NORTH or DIR_SOUTH
               move_tanglevine(actor, di)
               return
            end
         end
      end
   end

   if random(0, 3) == 0 then

      di = random(0, 3) --random direction north south east west
      -- [U6 orig] plan 109i-42 §219i: 0x2F66B compares 2*r with the movement flags & 7 (not the facing); equal -> xor 4
      if actor.move_dir == u6_orig_dir[di] then
      
         di = direction_reverse(di)
      end 

      move_tanglevine(actor, di)

   else
      actor.mpts = 0
   end

   return 
end


function actor_wt_combat_stationary(actor)
   local rand = math.random
   local align = actor.align
   if align == ALIGNMENT_NEUTRAL then

      subtract_movement_pts(actor, 5)
      return
   end

   local i
   for i=1,0x10 do

      local target_x = rand(0, 8) + actor.x - 4
      local target_y = rand(0, 8) + actor.y - 4
      -- [U6 orig] 0x2F2DE (plan 109i-42 §139): t = 0x2B8E1(y, x, actor) - the square's record, a body object stays an
      -- [U6 orig] object (no 0x2D04C here) - then t < 0x100, 0x2B827(t, actor) and a different nonzero alignment; no
      -- [U6 orig] alive test (0x2B8E1 prefers a living actor; a dead one is taken when it is the only one it accepts).
      -- [U6 orig] Without the shadow model nuvie's lookup (map_get_actor) and its alive test remain.
      local target_actor, compat = u6_combat_obj_at(target_x, target_y, actor)
      if compat ~= true then u6_set_pick_rec(target_actor) end -- [U6 orig] plan 109i-42 §245: 0x2F2DE B6B3 = each try's 0x2B8E1 (2F2DE:21)

      if target_actor ~= nil and target_actor.luatype == "actor" and actor_ok_to_attack(actor, target_actor) == true
         and (compat ~= true or target_actor.alive == true) and target_actor.align ~= align and target_actor.align ~= ALIGNMENT_NEUTRAL then
      
         if actor_attack(actor, target_x, target_y, actor.z, actor_get_weapon(actor, target_actor), target_actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
         subtract_movement_pts(actor, 10)
         return
      end

   end

   subtract_movement_pts(actor, 5)
   
   return
end

function actor_wt_walk_straight(actor)
   if math.random(0, 1) == 0 then subtract_movement_pts(actor, 5) return end
   
   -- [U6 orig] 0x29ED9 (plan 102d): on the schedule spot (x and y) a pacing worktype 0x8B-0x8E starts with
   -- [U6 orig] (wt - 0x8B) * 2, otherwise (and a guard 0xF / 0x10 always) the direction is the movement flags' last
   -- [U6 orig] step; blocked: the movement points back and the opposite direction once (dir ^ 4). A step that is
   -- [U6 orig] blocked twice leaves the movement flags as they were.
   local wt = actor.wt
   local d8
   if wt < WT_WALK_NORTH_SOUTH then
      d8 = actor.move_dir
   else
      local sched = actor.sched_loc
      if sched ~= nil and actor.x == sched.x and actor.y == sched.y then
         d8 = (wt - WT_WALK_NORTH_SOUTH) * 2
      else
         d8 = actor.move_dir
      end
   end
   
   local mpts = actor.mpts

   if actor_move(actor, u6_nuvie_dir[d8], 1) == 0 then
      actor.mpts = mpts
      actor_move(actor, u6_nuvie_dir[bit32.bxor(d8, 4)], 1)
   end
   
end

function actor_wt_wander_around(actor)
   local rand = math.random
   if rand(0, 7) ~= 0 then subtract_movement_pts(actor, 5) return end

   local random_wander_range = function ()
      local i = 0 
      while rand(0, 1) ~= 0 do i = i + 1 end
      if rand(0, 1) ~= 0 then i = -i end
      return i
   end
   
   local abs=abs
   local sched = actor.sched_loc
   -- [U6 orig] plan 109i-42 §219j: 0x29134 measures the record's ds:6828 X / Y against the schedule square
   local rec_x, rec_y = u6_actor_record_xy(actor)
   local sched_x_offset = rec_x - sched.x;
   local sched_y_offset = rec_y - sched.y;
   local direction
   
   if abs(sched_y_offset) - abs(sched_x_offset) >= random_wander_range() then
      direction = (random_wander_range() <= sched_y_offset) and DIR_NORTH or DIR_SOUTH
   else
      direction = (random_wander_range() <= sched_x_offset) and DIR_WEST or DIR_EAST
   end

   -- [U6 orig] plan 109i-42 §219j: 0x29134 writes nothing before 0x29046 (a refused step changes no state; the counted
   -- [U6 orig] step records the direction and turns the actor) - no direction state here (as walk-straight, plan 102d)
   actor_move(actor, direction, 1)

   return
end

function actor_move_towards_player(actor)
local rand = math.random
if actor.wt ~= WT_STATIONARY then
   if actor.in_party == true then
      local x,y = u6_view_centre() -- [U6 orig] 0x29576/0x29590/0x295A7: the centre (plan 109i-41a-2a)
      -- [U6 orig] 0x2954B: step toward the leader when NOT on the leader's square (x or y differs), 1 in 4
      if (actor.x ~= x or actor.y ~= y) and rand(0, 3) == 0 then
         actor_move_towards_loc(actor, x, y)
         return
      end
   end
      
   if rand(0, 7) == 0 then
      actor_move(actor, rand(0, 3), 1)
      return
   end
end
subtract_movement_pts(actor, 5)
end

function actor_wt_attack(actor)
	if u6_sched_live("code", "case", WT_ASSAULT) == false then return false end -- plan 113s S3c-3a: 0x2DF2E
--dgb("actor_wt_attack()\n");

   g_obj = actor_find_target(actor)
   u6_set_pick_rec(g_obj) -- [U6 orig] plan 109i-42 §245: 0x2DF2E B6B3 = 0x2DD5E(actor) (2DF2E:15)
   if g_obj ~= nil then
   	--dgb("target at ("..g_obj.x..","..g_obj.y..")\n")
   end
   
   local weapon_obj = actor_get_weapon(actor, g_obj)
   
   if g_obj ~= nil then

      -- [U6 orig] plan 109i-42 §219a: 0x2DF2E reads the target's (and the attacker's) ds:6828 for the range, the attack
      -- square and the sidesteps
      local target_x, target_y = u6_actor_record_xy(g_obj)
      local foe_x, foe_y = target_x, target_y
      local actor_x, actor_y = u6_actor_record_xy(actor)
      local weapon_range = get_weapon_range(weapon_obj.obj_n)

      if abs(target_x - actor_x) < 8 and abs(target_y - actor_y) < 8 and 
       Actor.get_range(actor, target_x, target_y) <= weapon_range then

         if sub_1D59F(actor, target_x, target_y, weapon_range, 0) == true then
            if actor_attack(actor, foe_x, foe_y, g_obj.z, weapon_obj, g_obj) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
            subtract_movement_pts(actor, 10)
            return
         end

         if math.random(0, 1) == 0 then
         
            -- [U6 orig] plan 109i-42 §219b: 0x2E08A-0x2E0BF / 0x2E050-0x2E085 - a quarter turn about the attacker:
            -- (aX + dy, aY - dx) or (aX - dy, aY + dx) (nuvie had aY - tX - aX and aX - tY - aY)
            target_x = foe_y - actor_y + actor_x
            target_y = actor_y - (foe_x - actor_x)
         
         else
         
            target_x = actor_x - (foe_y - actor_y)
            target_y = foe_x - actor_x + actor_y
         end

         actor_move_towards_loc(actor, target_x, target_y)
         return
      end

      if actor.wt ~= 3 then actor_move_towards_loc(actor, target_x, target_y) return end

      subtract_movement_pts(actor, 5)
      return
   end

   if actor.wt ~= 3 then actor_move_towards_player(actor) return end


   subtract_movement_pts(actor, 5)

end

function actor_wt_timid(actor)
	local cx, cy = u6_view_centre() -- [U6 orig] 0x2EECE: the centre (plan 109i-41a-2a)
	-- [U6 orig] plan 109i-42 §219l: 0x2EEC2 reads the actor's ds:6828 for the centre distance, the offsets and the destination
	local ax, ay = u6_actor_record_xy(actor)
	if math.max(abs(ax - cx), abs(ay - cy)) > 7 then
	   actor.mpts = 0
	   return
	end
	local target = actor_find_target(actor)
	if target == nil then
	   actor_move_towards_player(actor)
	   return
	end
	-- [U6 orig] plan 109i-42 §219a: 0x2EEC2 - the found target's ds:6828 minus the actor's
	local target_x, target_y = u6_actor_record_xy(target)
	local diff_x = target_x - ax
	local diff_y = target_y - ay
	local var_4
	if actor.wt ~= WT_RETREAT then
	   var_4 = 3
	else
	   var_4 = 8
	end
	
	if abs(diff_x) < var_4 and abs(diff_y) < var_4 then
	   local var_2 = actor.mpts
	   if actor_move_towards_loc(actor, ax - diff_x, ay - diff_y) == 0 then
	      -- [U6 orig] plan 109i-42 §219l: 0x2EFC3 restores the points before the WT 0x9A / 9 test (the dispatcher's
	      -- [U6 orig] no-spend charge 0x29FBA, actor.lua perform_worktype, then takes 10)
	      actor.mpts = var_2
	      if actor.wt ~= WT_MOUSE and actor.wt ~= WT_FLEE then
	         if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
	      end
	   end
	else
	   if actor.align == ALIGNMENT_GOOD and actor.wt ~= WT_FLEE and actor.wt ~= WT_MOUSE then
	      actor_move_towards_loc(actor, party_avg_x, party_avg_y)
	   else
	      actor_move_towards_player(actor)
	   end
	end
	
	if actor.wt == WT_RETREAT then
	   if math.random(0, 3) == 0 then
	      -- [U6 orig] plan 109i-42 §219l: 0x2B519 = clamp(level * 30, 1, 255) (nuvie compared and divided by the level);
	      -- [U6 orig] back to the combat mode (ds:9E35) as a byte copy
	      local mx = actor.level * 30
	      if mx < 1 then mx = 1 elseif mx > 255 then mx = 255 end
	      if mx > actor.hp then
	         actor.hp = actor.hp + 1
	      end
	
	      if math.floor((actor.hp * 4) / mx) > 0 then
	         Actor.u6_set_worktype(actor, actor.combat_mode)
	      end
	   end
	end
end

function actor_wt_like(actor)
	local actor_x = actor.x
	local actor_y = actor.y
	local party_actor
	local random = math.random
	
	for party_actor in party_members() do

	   local px, py = u6_actor_record_xy(party_actor) -- [U6 orig] plan 109i-42 §219a: 0x2F06F reads roster[i]'s ds:6828
	   if abs(px - actor_x) < 3 and abs(py - actor_y) < 3 then
	      if random(0, 1) == 0 then
	         actor_move_towards_loc(actor, party_avg_x, party_avg_y)
	         return
	      end
	
	      break
	   end
	end
	
	if random(0, 1) == 0 then
	   subtract_movement_pts(actor, 5)
	else
	   if random(0, 1) == 0 then
	      if random(0, 1) == 0 then
	         actor_y = actor_y - 10
	      else
	         actor_y = actor_y + 10
	      end
	   else
	      if random(0, 1) == 0 then
	         actor_x = actor_x - 10
	      else
	         actor_x = actor_x + 10
	      end
	   end
	   actor_move_towards_loc(actor, actor_x, actor_y)
	end
	
	return
end

function actor_wt_unfriendly(actor)
	local actor_x = actor.x
	local actor_y = actor.y
	local party_actor
	local random = math.random
	
	for party_actor in party_members() do
	   local px, py = u6_actor_record_xy(party_actor) -- [U6 orig] plan 109i-42 §219a: 0x2F1A7 reads roster[i]'s ds:6828
	   if abs(px - actor_x) < 3 and abs(py - actor_y) < 3 then
	
	      if random(0, 7) == 0 then
	         actor.wt = WT_ASSAULT
	         if actor_wt_attack(actor) == false then return false end -- plan 109i-24: a refused attack ends the dispatch (perform_worktype)
	         return 
	      end
	
	      break
	   end
	end
	
	if random(0, 1) == 0 then
	   subtract_movement_pts(actor, 5)
	else
	   if random(0, 1) == 0 then
	      if random(0, 1) == 0 then
	         actor_y = actor_y - 10
	      else
	         actor_y = actor_y + 10
	      end
	   else
	      if random(0, 1) == 0 then
	         actor_x = actor_x - 10
	      else
	         actor_x = actor_x + 10
	      end
	   end
	   actor_move_towards_loc(actor, actor_x, actor_y)
	end
	
	return
end

-- [U6 orig] worktype 0x98 bell ringer, dispatcher 0x29BDA case 0x98 at 0x29F78: if the hour-changed flag
-- [U6 orig] (0x404C1) is set, clear it, strikes (0x4010D) = hour % 12 with 0 -> 12, and start the animation
-- [U6 orig] of the bell's base tile (sub_11FF9(1, basetile[236])). The sound tick 0x37345 decrements the
-- [U6 orig] strike counter every 16 ticks and stops the animation (sub_11FF9(0, tile)) when it reaches 0.
-- [U6 orig] Then the default cost 5 (+10 in the common tail when the points did not change).
-- Active model: no immediate audio. Inactive compatibility retains the older per-turn output policy.
function actor_wt_bell_ringer(actor)
   if not bell_compat_sync() then
      u6_ambient("bell")
   elseif g_bell_hour_changed == true then
      g_bell_hour_changed = false
      g_bell_strikes = clock_get_hour() % 12
      if g_bell_strikes == 0 then g_bell_strikes = 12 end
      if g_bell_anim == -1 then
         local n = anim_get_number_of_entries()
         for i = 0, n - 1 do
            if anim_get_first_frame(i) == 862 then g_bell_anim = i break end
         end
      end
      if g_bell_anim ~= -1 then anim_play(g_bell_anim) end
      play_sfx(SFX_BELL, false)
   end
   subtract_movement_pts(actor, 5)
end

function actor_wt_walk_to_location(actor)
	-- [U6 orig] schedule walking step (0x291E0 -> walk_cost 0x28F67): charged BEFORE the step from the
	-- [U6 orig] square the actor stands on: 5 + map tile impedance (tileflag1>>4 unless impassable) + the
	-- [U6 orig] impedance of the objects on that square; charged even when the step turns out blocked.
	local step_cost = 5 + map_get_impedence(actor.x, actor.y, actor.z, false)
	Actor.walk_path(actor)
	if Actor.is_at_scheduled_location(actor) then
		actor.wt = actor.sched_wt
		if actor.wt == WT_SLEEP then
			-- add extinguish light source code if actors with a light source actually go to sleep
			actor_wt_sleep(actor)
		end
	end

	-- [U6 orig] wt 0x86 is not in the original dispatch table; the original schedule walking happens under
	-- [U6 orig] wt 0x83..0x85 (0x295ED) with the step cost above (walk_cost 0x28F67), applied here per step.
	subtract_movement_pts(actor, step_cost)
end

function actor_wt_sleep(actor)
--dgb("actor_wt_sleep("..actor.name..") at "..actor.x..","..actor.y..","..actor.z.."\n")
	local obj = map_get_obj(actor.x, actor.y, actor.z, 0xa3) --bed
	if obj ~= nil then
		if obj.frame_n == 1 or obj.frame_n == 5 then --horizontal bed
			actor.obj_n = 0x92 -- person sleeping
			actor.frame_n = 0
		else
			if obj.frame_n == 7 or obj.frame_n == 10 then --vertical bed
				actor.obj_n = 0x92 -- person sleeping
				actor.frame_n = 1
			end
		end
	end
end

function actor_wt_beg(actor)
	-- [U6 orig] 0x29E2D/0x29E41 (plan 109i-41a-2a): the schedule square ([bp-0xc]/[bp-0xa], 0x29C4E..0x29C69) within 5 of
	-- [U6 orig] the centre on both axes (no level test here; the dispatcher has one)
	local sched = actor.sched_loc
	local cx, cy = u6_view_centre()
	if abs(sched.x - cx) < 5 and abs(sched.y - cy) < 5 then
		if actor_catch_up_to_party(actor) == true then
			actor.wt = WT_WORK
			Actor.talk(actor)
			u6_music_select() -- [U6 orig] plan 109i-42 §274: 0x29B78 then 09A8 (0x29B89)
		end
	else
		actor_wt_wander_around(actor)
	end
end

function actor_wt_brawling(actor)
	if math.random(0, 3) == 0 then
		local target = actor_find_target(actor)
		-- [U6 orig] 0x29DA3..0x29DF6 (plan 109i-41a-2a): the target within 5 of the schedule square; next to it, 0x2C20F
		-- [U6 orig] (Actor.u6_hit) and a step back toward the schedule square
		local sched = actor.sched_loc
		-- [U6 orig] plan 109i-42 §219h: both 0x2AFFB read the records' ds:6828 - the target's against the schedule square,
		-- [U6 orig] the brawler's against the target's; the pursuit goes to the target's record square
		local tx, ty = 0, 0
		if target ~= nil then tx, ty = u6_actor_record_xy(target) end
		if target ~= nil and math.max(abs(tx - sched.x), abs(ty - sched.y)) < 5 then
			local bx, by = u6_actor_record_xy(actor)
			if math.max(abs(bx - tx), abs(by - ty)) < 2 then
				if Actor.u6_hit(target) == false then return false end
				actor_move_towards_loc(actor, sched.x, sched.y)
			else
				actor_move_towards_loc(actor, tx, ty)
			end
			
			return
		end
	end
	
	actor_wt_wander_around(actor)
end

-- [U6 orig] FUN_1464_0069 (0x146A9): 8-way direction from screen pixel offsets, arguments (y, x) with the
-- [U6 orig] screen centre at (0x58, 0x58). Far regime (dx < -24 or dx >= 24 or dy < -24 or dy >= 24): integer
-- [U6 orig] ratio rules pick a cardinal when one axis dominates (ratio > 1), else the diagonal. Near regime:
-- [U6 orig] an 8px grid, -1 when inside the centre cell. Returns 0..7 = N,NE,E,SE,S,SW,W,NW, -1 = none.
u6_dir_names = {[0]="North", "Northeast", "East", "Southeast", "South", "Southwest", "West", "Northwest"}
function u6_direction_from_pixels(py, px)
   local cx, cy = 0x58, 0x58
   local dir = -1
   if px < cx - 24 or px >= cx + 24 or py < cy - 24 or py >= cy + 24 then
      local adx, ady = math.abs(px - cx), math.abs(py - cy)
      if ady < adx then
         if ady == 0 or math.floor(adx / ady) > 1 then
            if px < cx then dir = 6 else dir = 2 end
         end
      elseif adx == 0 or math.floor(ady / adx) > 1 then
         if py < cy then dir = 0 else dir = 4 end
      end
      if dir == -1 then
         if px < cx then
            if py < cy then dir = 7 else dir = 5 end
         else
            if py < cy then dir = 1 else dir = 3 end
         end
      end
   elseif px < cx - 8 then
      if py < cy - 8 then dir = 7 elseif py < cy + 8 then dir = 6 else dir = 5 end
   elseif px < cx + 8 then
      if py < cy - 8 then dir = 0 elseif py < cy + 8 then dir = -1 else dir = 4 end
   else
      if py < cy - 8 then dir = 1 elseif py < cy + 8 then dir = 2 else dir = 3 end
   end
   return dir
end

-- [U6 orig] egg_spawn 0x366B0:196-207. Called from EggManager::spawn_egg after a hatch. When the warning is
-- [U6 orig] armed (ds:17B6 == 0) and an EVIL/CHAOTIC actor hatched from a non-temporary egg: with 75%
-- [U6 orig] (rand(0..3) ~= 0), actor 3 (Shamino) in the party, alive and within Chebyshev distance < 6 of
-- [U6 orig] the leader, print 'Shamino says, "I hear something to the <dir>!"' (dir = direction of the egg
-- [U6 orig] from the leader, 0x146A9 on 16px tile offsets). The warning is then disarmed whether or not the
-- [U6 orig] message was printed; it is re-armed in actor_calculate_avg_coords when no monster is near and
-- [U6 orig] by the original's party-mode reset 0x2B1AC: Help/death, boarding and 'Break off combat' always;
-- [U6 orig] ladder/hole, Gate Travel and arrest only while in combat; load only while not in combat
-- [U6 orig] (Party::u6_party_mode_reset, Lua party_mode_reset()).
g_hear_something_warned = false
function egg_hatched(x, y, z, evil_spawned)
   if g_hear_something_warned == true or evil_spawned ~= true then return end
   -- [U6 orig] plan 109i-35: 0x36C93..0x36D16 take the direction and Shamino's distance (0x2AFFB) from the centre
   -- [U6 orig] ds:2C56/2C58, not the leader (the telescope's view hatches eggs too); 0x146A9 subtracts the same
   -- [U6 orig] reference byte 04CA/04CB the caller adds, so 0x58 on both sides gives the same direction
   local cx, cy = u6_view_centre()
   local dir = u6_direction_from_pixels((y - cy) * 16 + 0x58, (x - cx) * 16 + 0x58)
   if math.random(0, 3) ~= 0 then
      local shamino = Actor.get(3)
      local sx, sy = 0, 0 -- [U6 orig] plan 129: 0x2AFFB reads his record - aboard (0x27463) it is at 0,0, whatever the level
      if shamino ~= nil and party_is_in_vehicle() == false then sx, sy = shamino.x, shamino.y end
      if shamino ~= nil and shamino.in_party == true and shamino.alive == true
         and math.max(math.abs(sx - cx), math.abs(sy - cy)) < 6 then
         print("Shamino says, \"I hear something to the "..(u6_dir_names[dir] or "nowhere").."!\"\n")
      end
   end
   g_hear_something_warned = true
end

wt_tbl = {
[WT_NOTHING] = {"WT_NOTHING", perform_worktype},
[WT_FRONT] = {"WT_FRONT", actor_wt_front},
[WT_REAR] = {"WT_REAR", actor_wt_rear},
[WT_FLANK] = {"WT_FLANK", actor_wt_flank},
[WT_BERSERK] = {"WT_BERSERK", actor_wt_berserk},
[WT_RETREAT] = {"WT_RETREAT", actor_wt_timid},
[WT_ASSAULT] = {"WT_ASSAULT", actor_wt_attack},
[WT_FLEE] = {"WT_FLEE", actor_wt_timid},
[WT_LIKE] = {"WT_LIKE", actor_wt_like},
[WT_UNFRIENDLY] = {"WT_UNFRIENDLY", actor_wt_unfriendly},
[WT_WANDER_NEAR_PLAYER] = {"WT_WANDER_NEAR_PLAYER", actor_move_towards_player},
[WT_TANGLE] = {"WT_TANGLE", actor_wt_combat_tanglevine},
[WT_STATIONARY] = {"WT_STATIONARY", actor_wt_combat_stationary},
[WT_GUARD_WALK_EAST_WEST] = {"WT_GUARD_WALK_EAST_WEST", actor_wt_walk_straight},
[WT_GUARD_WALK_NORTH_SOUTH] = {"WT_GUARD_WALK_NORTH_SOUTH", actor_wt_walk_straight},
--11
[WT_GUARD_ARREST_PLAYER] = {"WT_GUARD_ARREST_PLAYER", actor_wt_guard_arrest_player},
[WT_UNK_13] = {"WT_UNK_13", actor_wt_timid},
[WT_WALK_TO_LOCATION] = {"WT_WALK_TO_LOCATION", actor_wt_walk_to_location},
[WT_WALK_NORTH_SOUTH] = {"WT_WALK_NORTH_SOUTH", actor_wt_walk_straight},
[WT_WALK_EAST_WEST]   = {"WT_WALK_EAST_WEST", actor_wt_walk_straight},
[WT_WALK_SOUTH_NORTH] = {"WT_WALK_SOUTH_NORTH", actor_wt_walk_straight},
[WT_WALK_WEST_EAST]   = {"WT_WALK_WEST_EAST", actor_wt_walk_straight},
[WT_WANDER_AROUND] = {"WT_WANDER_AROUND", actor_move_towards_player},
[WT_WORK] = {"WT_WORK", actor_wt_wander_around},
[WT_UNK_94] = {"WT_UNK_94", actor_wt_wander_around},
[WT_BEG] = {"WT_BEG", actor_wt_beg},
[WT_ATTACK_PARTY] = {"WT_ATTACK_PARTY", actor_wt_attack},
[WT_BRAWLING] = {"WT_BRAWLING", actor_wt_brawling},
[WT_MOUSE] = {"WT_MOUSE", actor_wt_timid},
-- [U6 orig] dispatch table: 0x96 and 0x97 share the beg handler thunk (0x29E2A); 0x98 is the bell ringer (0x29F78).
[0x97] = {"WT_UNK_97", actor_wt_beg},
[WT_BELL_RINGER] = {"WT_BELL_RINGER", actor_wt_bell_ringer}

--[WT_] = {"WT_", actor_wt_rear}
}

function actor_ok_to_attack(actor, target_actor, same_level)

   if target_actor.visible == false and (target_actor.in_party == false or actor.in_party == false) then return false end
   
   if same_level ~= true and target_actor.z ~= actor.z then return false end -- (plan 113r: the caller compared the records' levels)
   
   if target_actor.obj_n == 0x165 and target_actor.frame_n == 0 then return false end --corpser underground
   
   if target_actor.corpser_flag == true then return false end

   -- [U6 orig] combat_can_target(target, attacker) = ours 0x2B827 (Ghidra FUN_2aff_0837; called from
   -- [U6 orig] combat_find_target 0x21FC2). Conditions, all ANDed: visible (or both in party), not
   -- [U6 orig] corpser-dragged (move_flags&0x10), obj_n word != 0x165, NOT tileflag3[basetile+frame] & 0x10
   -- [U6 orig] (Ignore), same z. nuvie had every condition except the Ignore check (added 2026-10-07).
   -- tile_num = base tile + frame (Actor::get_tile -> get_tile(get_tile_num()+frame_n), Tile::tile_num = i)
   if tile_get_flag(target_actor.tile_num, 3, 4) == true then return false end

   return true

end

function actor_find_target(actor)

   local target_actor = nil
   local align = actor.align
   -- [U6 orig] plan 109i-42 §219a: 0x2DD5E reads the attacker's and each candidate's ds:6828 - a party member inside
   -- record 0 (aboard / the selector alias) is at (0, Y & 0x3C0), not at its native square
   local actor_x, actor_y = u6_actor_record_xy(actor)
   local var_2 = 0x7fff
   local i
   -- [U6 orig] 0x2DD5E (0x2DEAE/0x2DEC1): a retreating target only within the centre +-5 (plan 109i-41a-2a)
   local player_x, player_y = u6_view_centre()
               
   for i=0,0xff do

      local tmp_actor = Actor.get(i)

      if tmp_actor.obj_n ~= 0 and tmp_actor.alive == true and tmp_actor.actor_num ~= actor.actor_num and actor_ok_to_attack(actor, tmp_actor) == true then
      
         if actor.wt == WT_FLEE or
            actor.wt == WT_MOUSE or 
            actor.wt == WT_UNK_13 or
            actor.wt == WT_RETREAT or
            actor.wt == WT_BRAWLING or 
            (align ~= ALIGNMENT_NEUTRAL or actor.wt == WT_ATTACK_PARTY and tmp_actor.align == ALIGNMENT_GOOD) and
            (align ~= ALIGNMENT_CHAOTIC or tmp_actor.align ~= ALIGNMENT_CHAOTIC) and
            tmp_actor.align ~= ALIGNMENT_NEUTRAL and
            (align ~= ALIGNMENT_GOOD or alignment_is_evil(tmp_actor.align) == true) and
            (align ~= ALIGNMENT_EVIL or tmp_actor.align == ALIGNMENT_GOOD or tmp_actor.align == ALIGNMENT_CHAOTIC) then
         
            local target_x, target_y = u6_actor_record_xy(tmp_actor)

            -- [U6 orig] 0x2AFFB: Chebyshev from the attacker's ds:6828 as well
            if math.max(abs(target_x - actor_x), abs(target_y - actor_y)) <= 8 and (tmp_actor.wt ~= WT_RETREAT or abs(target_x - player_x) <= 5 and abs(target_y - player_y) <= 5) then
            
               local var_6 = (target_x - actor_x)^2 + (target_y - actor_y)^2 
               if var_6 < var_2 or var_6 == var_2 and math.random(0, 1) ~= 0 then
               
                  var_2 = var_6
                  target_actor = tmp_actor
               end
            end
         end
      end

   end

   return target_actor
end

-- [U6 orig] sub_1D59F = los_range_check, ours 0x2BB2F (Ghidra FUN_2aff_0b3f): projectile_engine(0, tile, range,
-- [U6 orig] &y, &x, 1, actor_y, actor_x) 0x37CBD. The attack worktype (0x2E7E2:107, 0x2DF2E:37) calls it with
-- [U6 orig] tile 0 and range = weapon range, so the 4th argument here is the numeric weapon range (the caller at
-- [U6 orig] actor_attack_target passes get_weapon_range(weapon_obj.obj_n)). Rules: 16x-pixel Bresenham, start
-- [U6 orig] tile untested, range table ds:196C (= g_combat_range_tbl), map tile stops unless adjacent window,
-- [U6 orig] missile-boundary object/actor tiles stop, a boundary target still counts as reached.
-- [U6 orig] Previously map_can_reach_point (nuvie lineTest): tested the start tile, no window exception,
-- [U6 orig] forced-passable objects negated map boundaries, no range table. See docs/plan/11.
-- [U6 orig] tile 0 (plan 109 §513 E2c-a): the 7th argument 0 = an undrawn path for the dirty-rect state (U6DirtyRect.h)
-- [U6 orig] plan 109 §513 F1b: 37CBD's 0x1297E(0) / 36E85(0, 0) run for this undrawn path too (a refusal stops the model)
function sub_1D59F(actor, target_x, target_y, weapon_range)
   local reached, x, y = map_los_range_check(actor.x, actor.y, target_x, target_y, actor.z, weapon_range, 0)
   u6_flight_effects("combat los")
   return reached, x, y
end



function perform_worktype(actor)
   
   -- [U6 orig] plan 109 schedule S6c-2: with the machine live, 0x29BDA for the schedule worktypes (0x81, 0x83..0x86) runs
   -- [U6 orig] in the bridge in its own order (no party pre-call needed: a party member keeps nuvie's path)
   if u6_sched_live() and actor.wt >= 0x81 and actor.wt <= 0x86 and not (u6_party_bit(actor) and actor.charmed == false) then
      if not u6_sched_live("dispatch", actor.actor_num) then return false end
      return
   end

   -- [U6 orig] worktype dispatcher 0x29BDA (jump table cs:3F1B/3F5D = linear 0x29C8B/0x29CCD, 33 entries):
   -- [U6 orig] a worktype without a handler costs 5; after ANY handler (and after that default 5) the
   -- [U6 orig] common tail at 0x29FBA subtracts a further 10 when the movement points are unchanged
   -- [U6 orig] (both through subtract_movement_pts, so the rider/timer modifiers apply). nuvie used to
   -- [U6 orig] subtract 10 only when the points had reached 0.
   local mpts_before = actor.mpts

   -- [U6 orig] dispatcher 0x29BDA head: a party member (status 0x80) that is NOT charmed (obj flag 0x04) goes
   -- [U6 orig] through remove_charm (0x2B04E) on EVERY dispatch - alignment back to GOOD and worktype back to
   -- [U6 orig] combat_mode (combat flag set) / NOTHING (solo mode) / FOLLOW (party mode) - before the worktype
   -- [U6 orig] table lookup. So e.g. a fear/flee worktype on a party member lasts a single dispatch.
   if u6_party_bit(actor) and actor.charmed == false then
      actor_u6_reassert_party_state(actor)
   end

   if is_time_stopped() then -- [U6 orig] 0x29C01 reads ds:2C6A at every actor's turn: 0x2ADC6's 0x13305 can end the time stop inside 0x2AB7A
      actor.mpts = 0
      return
   end
   if u6_sched_live("code", "case", actor.wt) == false then return false end -- plan 113s S3c-3a: the case's own door
   if wt_tbl[actor.wt] == nil then
      subtract_movement_pts(actor, 5)
   else
      --dgb("wt = "..wt_tbl[actor.wt][1].."\n")
      if actor.mpts > 0 then
         local func = wt_tbl[actor.wt][2]
         if func(actor) == false then return false end
      end
   end
   
   if actor.mpts == mpts_before then subtract_movement_pts(actor, 0xa) end
   
end

-- [U6 orig] plan 109i-43-3: the rest step's 0x29BDA(guard) in the dispatcher's own order - a party member that is not
-- [U6 orig] charmed is put back first (0x29BE5..0x29BF4, 0x2B04E), then a time stop or another level than the centre's
-- [U6 orig] leaves it with no movement points (0x29C01..0x29C26), else the worktype runs (perform_worktype)
function u6_rest_guard_turn(actor)
   if u6_sched_live("actor") == false then return false end -- plan 112t
   if actor.in_party == true and actor.charmed == false then
      actor_u6_reassert_party_state(actor)
   end
   if is_time_stopped() or actor.z ~= player_get_location().z then
      actor.mpts = 0
      return true
   end
   return perform_worktype(actor) ~= false
end

function spell_put_actor_to_sleep(attacker, foe, numeric_word)

   --dgb("spell_put_actor_to_sleep("..attacker.name..",foe)\n")
   
   -- [U6 orig] 0x21B90: the type is objw[a] & 0x3FF - the footprint's numeric word when given (plan 109 §513 F6b)
   local actor_base = actor_tbl[numeric_word and numeric_word % 1024 or foe.obj_n]
   if actor_base == nil or actor_base[21] == 0 then -- 21 is immune to sleep
      if actor_int_check(foe, attacker) == false then
         if Actor.u6_hit(foe, true) == false then return false end
         if actor_put_to_sleep(foe) == false then return false end
         return 0xfe
      else
         return 1
      end
   end
   
   return 2
end

-- [U6 orig] 0x21BF2 (Poison, Poison Wind; plan 109i-42 §163): immune only by the current type's flag (seg 2CEA:0242 & 4,
-- [U6 orig] 0x21C13 = actor_tbl[19]); an unknown type - a sleeper's body 0x153 - reads 2CEA:0240 = 0x6000, not immune.
-- [U6 orig] Then the resistance 0x212F2, status |= 8 (0x21C2D) and 0x2C20F (0x21C33: flash, hit flag, a sleeper woken).
function spell_poison_actor(attacker, foe, numeric_word)
	local actor_base = actor_tbl[numeric_word and numeric_word % 1024 or foe.obj_n] -- the footprint's word (plan 109 §513 F7)
	if actor_base ~= nil and actor_base[19] == 1 then return 2 end --immune to poison
	
	if math.floor((math.floor(actor_str_adj(foe) / 2) + 0x1e - actor_int_adj(attacker)) / 2) <= math.random(1, 0x1e) then
		foe.poisoned = true
		if not Actor.u6_hit(foe) then return false end
		return -1
	end
	
	return 1
end

-- [U6 orig] plan 109 S15: the spell routines read ds:3533[ds:2C54] again after each hit for the EXP and the yell's
-- [U6 orig] attacker (0x222F2:23/25, 0x220F8:18/19/32, 0x22667/0x22696, 0x24FCB/0x24FF0, 0x24C92, 0x252B5): inside the
-- [U6 orig] attack spell window the caster (roster[0x10]) until a party member's death there moves 2C54 to 0x0F (raw
-- [U6 orig] roster[15], often 0 = record 0); outside it the selected member (nuvie's caster there)
function u6_spell_exp_actor(caster)
   local n = u6_selected_num()
   if n == nil or n < 0 then return caster end
   return Actor.get(n)
end

function spell_take_fire_dmg(attacker, foe, numeric_word)
   local current = u6_effects_call_guard()
   if not current() then return false end
   local actor_base = actor_tbl[numeric_word and numeric_word % 1024 or foe.obj_n]
   -- [U6 orig] 0x222F2 (plan 109i-42 §164): immune only by the type flag & 8 (0x2231D; an unknown type, index -1, skips
   -- [U6 orig] it), double by & 0x10 (index -1 reads 2CEA:0240 = 0x6000: not doubled); 0 when immune, 1 after the damage
   if actor_base ~= nil and actor_base[18] == 1 then return 0 end --immune to fire
   
   local dmg = math.random(1, 0x14)
   
   if actor_base ~= nil and actor_base[17] == 1 then dmg = dmg * 2 end --double dmg from fire
   
   local exp, good = actor_hit(foe, dmg)
   if good == false or not current() then return false end
   local receiver = u6_spell_exp_actor(attacker) -- plan 109 S15: 0x2236D / 0x22390
   if exp ~= 0 then         
      receiver.exp = receiver.exp + exp
   end
   
   -- [U6 orig] 0x222F2: HIT, EXP, "\n" (0x22388), yell (0x223A2), wound (0x223A8) (plan 109i-42 §160)
   print("\n")
   actor_yell_for_help(receiver, foe, 1)
   if not current() then return false end
   actor_wound_msg(foe)
   if not current() then return false end
   return 1
end

function spell_charm_actor(attacker, foe)
	if actor_int_check(foe, attacker) == true then g_u6_spell_result = 1 return false end -- [U6 orig] 0x21DFC
	
	if foe.charmed == true then
		actor_remove_charm(foe)
	else
		foe.charmed = true
		foe.old_align = foe.align
		foe.align = attacker.align
		-- [U6 orig] charm 0x21D63: after saving the old alignment the target's worktype becomes 8 (ASSAULT) and
		-- [U6 orig] FUN_2aff_121f (0x2C20F) is called: hit flash, hit flag, and a sleeping target is woken
		-- [U6 orig] (asleep flag cleared, obj/frame word restored from the old-frame table).
		Actor.u6_set_worktype(foe, WT_ASSAULT)
		if not Actor.u6_hit(foe) then return false end
		print("\n"..Actor.u6_name(foe).." is charmed.\n") -- [U6 orig] 0x21DCD: 0x1D15C's name (plan 109i-42 §157)
		g_u6_spell_result = 0xfe -- [U6 orig] 0x21DE6
		-- [U6 orig] no hand-over (0x2A8DA; plan 109i-41a-1b-2)
	end
	
	return true
end

function spell_kill_actor(attacker, foe, numeric_word)
	local current = u6_effects_call_guard()
	if not current() then return false end
	if foe.alive == false then return 2 end -- [U6 orig] 21E24: dead before immunity and resistance RNG.
	local actor_base = actor_tbl[numeric_word and numeric_word % 1024 or foe.obj_n]
	if actor_base ~= nil and actor_base[20] == 1 then return 2 end --immune to corp spells
	
	if actor_int_check(foe, attacker) == true then return 1 end
	
	local exp, good = actor_hit(foe, foe.hp)
	if good == false or not current() then return false end
	if exp ~= 0 then         
		attacker.exp = attacker.exp + exp
	end
	
	-- [U6 orig] 0x21E06: HIT, EXP, yell (0x21E6F), wound (0x21E75), no newline (plan 109i-42 §160)
	actor_yell_for_help(attacker, foe, 1)
	if not current() then return false end
	actor_wound_msg(foe)
	if not current() then return false end
	
	return -1
end

function spell_hit_actor(attacker, foe, spell_num)

	if actor_int_check(foe, attacker) == true then g_u6_spell_result = 1 return false end -- [U6 orig] 0x21CD9
	local random = math.random
	local dmg = 0
	
	if spell_num == 5 then
		dmg = random(1, 0xa)
	elseif spell_num == 0x62 then
		dmg = random(1, 0x1e)
	elseif spell_num == 0x32 then
		dmg = foe.hp - 1
	end
	
	print("\n") -- [U6 orig] 0x21CB4: "\n" (0x21D27), HIT, EXP, yell (0x21D48), wound (0x21D51) (plan 109i-42 §160)
	
	local exp = actor_hit(foe, dmg)
	if exp ~= 0 then         
		attacker.exp = attacker.exp + exp
	end
	
	actor_yell_for_help(attacker, foe, dmg) -- [U6 orig] 0x21D48: the damage (Disable at hp 1: 0, no yell; plan 109i-42 §169)
	
	actor_wound_msg(foe)
	g_u6_spell_result = 0xff -- [U6 orig] 0x21D56 (plan 109i-42 §165)
	
	return true
end

-- [U6 orig] 0x2C20F (plan 106, as the charm spell above): the hit flag and flash, and a sleeping actor is woken (its
-- [U6 orig] word back from the old-frame table)
local function u6_hit_wake(actor)
	return Actor.u6_hit(actor)
end

-- [U6 orig] the trap 0x31F33 (plan 106), called by the chest / door Use before the trap is deleted (C++): random 0..3 -
-- [U6 orig] Acid: damage 1..20 to the target, newline, wound message (0x2C97F); Poison: the target poisoned (no
-- [U6 orig] immunity check), 0x2C20F; Bomb / Gas: each actor of the explosion 0x17E / 0x17C at (x, y) as Acid / Poison.
-- [U6 orig] plan 109 §513 F12: Bomb / Gas are 38962(0x17E / 0x17C, y, x) (0x32007 / 0x3206B) - the checked footprint list in
-- [U6 orig] order (duplicates kept) with its flight effects (F4); each listed actor as Acid / Poison (capstone 0x31FF3-0x320A0).
local function u6_trap_effect_body(actor, x, y)
	local random = math.random
	local effect_type = random(0, 3)
	if effect_type == 0 then
		print("Acid!\n")
		local _, hit_ok = actor_hit(actor, random(1, 0x14))
		if hit_ok == false then return false end
		print("\n") -- [U6 orig] 0x31FCB putchar('\n'), 0x31FD1 the wound text (plan 109i-42 §161)
		actor_wound_msg(actor)
	elseif effect_type == 1 then
		print("Poison!\n")
		actor.poisoned = true
		if not u6_hit_wake(actor) then return false end
	elseif effect_type == 2 then
		print("Bomb!\n")
		local current = u6_effects_call_guard()
		local hit_items, good = explosion(0x17e, x, y, true) -- [U6 orig] 0x32007 38962(0x17E, y, x)
		if good == false or not current() then return false end
		for k,v in pairs(hit_items) do
			if v.luatype == "actor" then
				local _, hit_ok = actor_hit(v, random(1, 0x14))
				if hit_ok == false or not current() then return false end
				print("\n") -- [U6 orig] 0x32038 putchar('\n'), 0x32043 the wound text (plan 109i-42 §161)
				actor_wound_msg(v)
			end
		end
	else
		print("Gas!\n")
		local current = u6_effects_call_guard()
		local hit_items, good = explosion(0x17c, x, y, true) -- [U6 orig] 0x3206B 38962(0x17C, y, x)
		if good == false or not current() then return false end
		for k,v in pairs(hit_items) do
			if v.luatype == "actor" then
				v.poisoned = true
				if not u6_hit_wake(v) or not current() then return false end
			end
		end
	end
    return true
end

-- [U6 orig] plan 109i-42 §240: the trap's hits are 0x2C2E5, whose 0x2A8DA (186) raises a selected Avatar inside them;
-- [U6 orig] the trap then prints '\n' and the wound text for him (full HP: none)
function u6_trap_effect(actor, x, y)
	g_take_hit_depth = g_take_hit_depth + 1
	local ok, r = pcall(u6_trap_effect_body, actor, x, y)
	g_take_hit_depth = g_take_hit_depth - 1
	if not ok then error(r, 0) end
	return r
end

function actor_use_effect(actor, effect)
	local random = math.random
	local effect_type = random(0, 3)
    Obj.removeFromEngine(effect) -- moved here so it won't be seen in chest
	if effect_type == 0 then
		print("Acid!\n")
		actor_hit(actor, random(1, 0x14))
		
	elseif effect_type == 1 then
		print("Poison!\n")
		actor.poisoned = true
		hit_anim(actor.x, actor.y)
		
	elseif effect_type == 2 then
		print("Bomb!\n")
		local hit_items = explosion(0x17e, actor.x, actor.y)
  
		for k,v in pairs(hit_items) do
			if v.luatype == "actor" then
				actor_hit(v, random(1, 0x14))
			end
		end
		
	elseif effect_type == 3 then
		print("Gas!\n")
		local hit_items = explosion(0x17c, actor.x, actor.y)
  
		for k,v in pairs(hit_items) do
			if v.luatype == "actor" then
				v.poisoned = true
				hit_anim(v.x, v.y)
			end
		end
	end

end

function actor_resurrect(actor)
	local karma = player_get_karma()
	if karma < 98 then
		actor.exp = math.floor((actor.exp * karma) / 100)
	end
end

function get_LB_to_throne()
	local cur_hour = clock_get_hour()
-- LB is on throne at 8-12 and 14-18
	-- [U6 orig] Help 0x1890C:49-52: while the hour is < 8, 12..13 or > 17 the clock advances 15 minutes
	-- [U6 orig] at a time (FUN_11fb_1355(0xF)) with an actor update (FUN_25d7_464a) per step.
	while cur_hour < 8 or cur_hour > 17 or (cur_hour > 11 and cur_hour < 14) do
		if advance_time(15) == false then return false end
		-- [U6 orig] plan 109 schedule S6d-2: with the machine live the step's 0x2A3BA, ds:17A1 = 1 (0x18AD9 / 0x18ADE)
		if u6_sched_live() and not u6_sched_live("pass17a1") then return false end
		cur_hour = clock_get_hour()
	end
    return true
end

local avatar_reviving = false
local function avatar_death_body(nopump)
	u6_sched_live("code", "raise") -- plan 113s S3: 0x2A86A
	local function refused()
		g_avatar_died = true
		return false
	end
	
	--FIXME the hit tile is displayed constantly while the death tune is playing.
	g_avatar_died = false -- before get_LB_to_throne()
	local avatar = Actor.get(1)
	if avatar.obj_n == 431 then --horse with rider
		if not Actor.u6_dismount(avatar) then return refused() end
	end
	-- [U6 orig] plan 103c: an Avatar that died through Actor.u6_dies lies as a corpse and is hidden; only the old path
	-- [U6 orig] (a type u6_dies does not take) still makes him look dead by sleeping
	local corpse_death = avatar.alive == false
	if not corpse_death then
		avatar.asleep = true --we do this so it looks like the avatar is dead.
	end
	u6_song_request(0) -- [U6 orig] plan 109i-42 §274: 0x2A86A's 091A(0) (0x2A875) before the message
	print("\nAn unending darkness engulfs thee...\n\n")
	play_sfx(SFX_AVATAR_DEATH, not nopump)
	-- [U6 orig] 0x2A8B0 ds:0340 = 1, 0x2A8B6 0x39231 the full redraw (with the shadow list; plan 109i-42 §81); the fade is
	-- [U6 orig] nuvie's presentation of the wait 0x3B832(0x1E) (output RNG)
	u6_full_redraw(true)
	u6_sched_live("code", "wait") -- plan 113s S3c-2: 0x2A8BF's 0x3B832
	if not nopump then fade_out() end
	print("A voice in the darkness intones, \"KAL LOR!\"\n")
	if not corpse_death then
		avatar.asleep = false
	end
	-- [U6 orig] the resurrection's 0x18668 -> 0x183B2 dismounts inside 0x189D2's ds:06E6 = 0 (unless 0x18146 rewrote it;
	-- [U6 orig] plan 109i-19): the new horses get no step effects
	if party_dismount_from_horses(true) == false then return refused() end
	-- [U6 orig] 0x1890C (plan 103c): with the shadow list active its model raises every dead party member from its
	-- [U6 orig] corpse in actor order (the Avatar by 0x1B112, the others by 0x22B02 around the corpse and back into the
	-- [U6 orig] party), sets the party's status / HP = level * 30 / movement points = DEX, turns worktype 0x9B into 0x81,
	-- [U6 orig] deletes the temporary guards 0x17E and clears the timers. Otherwise the old path.
	local done = false
	if g_armageddon == false then
		done = Actor.u6_resurrect_party()
		if not done then
			party_resurrect_dead_members()
		end
	else
		-- [U6 orig] plan 112o: 0x2A86A / 0x1890C never look at ds:033D (Armageddon)
		if u6_shadow_active() then done = Actor.u6_resurrect_party() end
		if not done and corpse_death then
			Actor.resurrect(avatar, avatar.x, avatar.y, avatar.z) -- the Avatar is raised even under Armageddon
		end
	end

	if not done then
		--unready inventory objects.
		for obj in actor_inventory(avatar) do
			if obj.readied and obj.obj_n ~= 76 then -- don't display message for amulet of submission
					Actor.inv_unready_obj(avatar, obj)
			end
		end
		party_heal() -- need to heal before player_move
	end
	-- [U6 orig] plan 109 S8a: 0x1890C turns worktype 0x9B into 0x81 for records 0..0xDF (raw, no temp test) in its record
	-- loop, before its 0x13B62 / 0x2B1AC / teleport / time skip; with the original schedule machine live the old path
	-- does the same (nuvie's own schedules keep the old 0x86 below)
	if not done and u6_sched_live() then
		for i=0,0xdf do
			local actor = Actor.get(i)
			if actor.wt == WT_ATTACK_PARTY then Actor.u6_set_worktype(actor, 0x81) end
		end
	end
	party_update_leader()
	-- [U6 orig] plan 109 §458: aboard, 0x1890C's 2C54 = 0xFF and 0x13B62's 0x13AE6(0) leave the vehicle (record 0 stays)
	if party_u6_raise_selection() == false then return refused() end
	u6_sched_live("code", "select") -- plan 113s S3c-1: 0x13AF3 (0x1890C wrote 0xFF into 2C54: always another slot)
	party_u6_party_mode() -- [U6 orig] 0x1890C's 0x13B62 (0x18AB3) before 0x2B1AC and the teleport (plan 109i-20)
	party_mode_reset() -- [U6 orig] party-mode reset 0x2B1AC: combat off, worktypes, Shamino warning ds:17B6 re-armed (0x1890C:44, unconditional)
	player_move(0x133, 0x160, 0, true)
	party_exit_vehicle(0x133, 0x160, 0)
	if get_LB_to_throne() == false then return refused() end
	-- [U6 orig] Help/resurrection routine 0x1890C: the "KAL LOR" sound (sfx 0x15) is played only after the
	-- [U6 orig] teleport to the castle, the time skip and the redraw (0x1890C:56-59) - so the hit tile is no
	-- [U6 orig] longer on screen while it plays. nuvie used to play it before the teleport.
	play_sfx(SFX_KAL_LOR, not nopump)
	if u6_spell_effects(4, "resurrection") == false then return refused() end -- [U6 orig] plan 125: 0x18B05-0x18B1C - 2A48 = 1, 0x1CB82, 0x12C6C
	u6_music_select() -- [U6 orig] plan 109i-42 §274: 0x1890C's 09A8 (0x18B21)
	u6_set_033a() -- [U6 orig] plan 109 §513 2b-4a: 0x1890C 0x18B26 - 033A = 1

	if not done then
		for i=0,0xff do
			local actor = Actor.get(i)
			actor.mpts = 0
			if actor.temp == false and actor.wt == WT_ATTACK_PARTY then
				actor.wt = WT_WALK_TO_LOCATION -- nuvie's own schedules (the live machine wrote 0x81 above)
			end
		end
		avatar.mpts=1

		-- a dead Avatar was raised by Actor::resurrect, which already applied the karma (plan 103c)
		if not corpse_death then
			actor_resurrect(avatar)
		end
	end
	-- [U6 orig] plan 113l L5: 0x1890C writes no worktype after its teleport (a number twice in the roster leaves the Avatar 1)
	if not (done and u6_shadow_active()) then party_set_party_mode() end -- combat was already broken off by party_mode_reset()
	if not nopump then fade_in() end
	return true
end

function actor_avatar_death(nopump)
	if avatar_reviving then return false end
	avatar_reviving = true
	party_u6_control_fixup(false, true) -- [U6 orig] plan 131 U14: 0x2A8DA clears the vehicle's bits before 0x2A86A
	local ok, result = pcall(avatar_death_body, nopump)
	avatar_reviving = false
	if not ok then
		g_avatar_died = true
		error(result, 0)
	end
	return result
end

io.stderr:write("actor.lua loaded\n")
