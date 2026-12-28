#ifndef __U6Actor_h__
#define __U6Actor_h__

/*
 *  U6Actor.h
 *  Nuvie
 *
 *  Created by Eric Fry on Sun Jul 27 2003.
 *  Copyright (c) Nuvie Team 2003. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 *
 */

#include "Actor.h"
#include "ActorList.h"
#include "U6CanMoveTo.h"

#define MOVETYPE_U6_NONE       0
#define MOVETYPE_U6_LAND       1
#define MOVETYPE_U6_WATER_LOW  2 // skiffs, rafts
#define MOVETYPE_U6_WATER_HIGH 3 // ships
#define MOVETYPE_U6_AIR_LOW    4 // balloon, birds... this movetype cannot cross mountain tops.
#define MOVETYPE_U6_AIR_HIGH   5 // dragons
#define MOVETYPE_U6_ETHEREAL   6

#define REMOVE_SURROUNDING_OBJS true

#define ACTOR_MOVEMENT_FLAGS_CORPSER  0x10

typedef struct {
 uint16 base_obj_n;
 uint8 frames_per_direction;
 uint8 tiles_per_direction;
 uint8 tiles_per_frame;
 uint8 tile_start_offset; //used for ships where the frame_n starts at 8
 uint16 dead_obj_n;
 uint8 dead_frame_n;
 bool can_laydown;
 bool can_sit;
 ActorTileType tile_type;
 uint8 movetype;
 uint16 twitch_rand; //used to control how frequently an actor twitches, lower numbers twitch more
 uint8 body_armor_class;
} U6ActorType;

class U6Actor: public Actor
{
 protected:

 const U6ActorType *actor_type;
 const U6ActorType *base_actor_type;
 uint8 current_movetype;

 sint8 walk_frame_inc; // added to walk_frame each step

 public:

 U6Actor(Map *m, ObjManager *om, GameClock *c);
 ~U6Actor();

 // Read-only metrics for the U6_SELFTEST fixture registered by Script.
 uint8 u6_selftest_light_sources() const { return light_source.size(); }
 uint8 u6_selftest_readied_armor() const { return readied_armor_class; }

 bool u6_can_ready_spill(Obj *source, const std::vector<Obj *> &children);
 bool keep_slotless_readied() { return true; }
 void rebuild_readied_slots();

 bool init(uint8 obj_status=NO_OBJ_STATUS);
 virtual uint16 get_downward_facing_tile_num();
 bool updateSchedule(uint8 hour, bool teleport = false);
 void set_worktype(uint8 new_worktype, bool init = false);
 void u6_load_worktype(uint8 new_worktype);
 void revert_worktype();
 void change_base_obj_n(uint16 val);
 void u6_word_alone(uint16 type); // plan 130: another type, frame 0; nothing else of the record
 void set_direction(uint8 d);
 void face_location(uint16 lx, uint16 ly);
 void clear();
 bool move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags=0);
 bool check_move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags=0);
 int u6_walk_cost(); // [U6 orig] 0x28F67 (plan 126)
 bool u6_move_inner(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags);
 static bool u6_can_place(Actor *a, Obj *o, uint16 x, uint16 y, uint8 z, bool avoid_danger = true, bool swap_ok = false); // [U6 orig] 0x25D7F for egg placement 0x2B2CC
 // [U6 orig] 0x25D7F with a mover and the records given by the shadow model (the resurrection's square search, plan 103c)
 static bool u6_can_move_items(const U6CanMoveTo::Mover &mover, int leader, uint16 x, uint16 y, uint16 z,
                               const std::vector<U6CanMoveTo::Item> &items, bool avoid_danger = true, bool swap_ok = false,
                               bool *danger = NULL, int terrain = -1, bool *walked = NULL);
 void twitch();
 void do_twitch();
 void die(bool create_body=true);
 void set_paralyzed(bool paralyzed);
 void set_protected(bool val);
 void set_charmed(bool val);
 void set_corpser_flag(bool val);
 void set_cursed(bool val);
 void set_asleep(bool val);
 void set_ethereal(bool val) { current_movetype = val ? MOVETYPE_U6_ETHEREAL: actor_type->movetype; ethereal = val; }

 uint8 get_object_readiable_location(Obj *obj);
 const CombatType *get_object_combat_type(uint16 obj_n);
 ActorTileType get_tile_type() { return(actor_type->tile_type); }
 Obj *inventory_get_food(Obj *container=0);
 uint8 get_maxhp() { const int l = get_level(); return l == 0 ? 1 : l * 30 <= 255 ? l * 30 : 255; } // [U6 orig] 0x2B519 (through ds:8E4C; level 0 gives 1, plan 113o O3)
 uint8 get_maxmagic();

 bool weapon_can_hit(const CombatType *weapon, Actor *target, uint16 *hit_x, uint16 *hit_y);

 bool is_immobile(); // frozen by worktype or status
 bool can_twitch();

 bool get_corpser_flag() { return(movement_flags & ACTOR_MOVEMENT_FLAGS_CORPSER); }
 bool can_be_passed(Actor *other);
 bool u6_can_step(uint16 new_x, uint16 new_y, uint16 new_z, ActorMoveFlags flags, int leader = -2);
 uint8 u6_move_reason; // [U6 orig] why the last check_move said no (U6CanMoveTo::Reason)
 bool u6_door_type(); // [U6 orig] type flag 0x4000 (actor_type_index table): opens and closes doors itself
 void u6_door_helper(uint16 dx, uint16 dy, uint8 dz, bool closing); // [U6 orig] 0x27D71
 bool will_not_talk();

 void set_actor_obj_n(uint16 new_obj_n);
 void u6_restore_base_obj(); // [U6 orig] 0x13705 / 0x2CBE5: full word from far ds:8C30
 std::string u6_name(); // [U6 orig] 0x1D15C: an actor record's name in combat / command text (plan 109i-42 §157)
 std::string u6_name(uint16 cur_word); // (plan 109 §513 D2b-2b-2a: with the record's current word ds:3548 given - the model's)
 static bool u6_flash(int x, int y); // [U6 orig] plan 125: 0x2C20F's display for a record >= 0x100 at x, y
 bool u6_hit(bool show = true); // [U6 orig] 0x2C20F: display first, then latest slot's MF/wake/full word
 bool u6_rider_lies_down(); // plan 112m: 0x2B5A4 for a living rider of the schedule
 bool u6_sleep(); // status4 + 2B5A4 only; hit/immune/int checks belong to the caller
 bool u6_rest_heal(); // [U6 orig] 0x3A0E7 without its text (a night at an inn, a camp); true: points were missing
 bool u6_rest_look(); // [U6 orig] plan 109i-43-3: the rest's 0x2B5A4 alone (no asleep status, no hit result)
 void pathfind_to(MapCoord &d);
 void handle_lightsource(uint8 hour);

 uint8 get_hp_text_color();
 uint8 get_str_text_color() { return 0x48; }
 uint8 get_dex_text_color() { return 0x48; }

 protected:
 bool init_ship();
 bool init_splitactor(uint8 obj_status); //cows, horses etc.
 bool init_dragon();
 bool init_hydra();
 bool init_silver_serpent();
 void init_new_silver_serpent(sint16 embryo_qty = -1); // -1: not spawned from an egg (nuvie random length)
 void gather_snake_objs_from_map(Obj *start_obj, uint16 ax, uint16 ay, uint16 az);
 bool sit_on_chair(Obj *obj);

 inline void discover_direction();
 void setup_walk_to_location();
 void wt_sleep(bool init = false);
 void wt_play_lute();

 inline const U6ActorType *get_actor_type(uint16 new_obj_n);

 inline bool has_surrounding_objs();
 inline void remove_surrounding_objs_from_map();
 inline void add_surrounding_objs_to_map();
 inline void move_surrounding_objs_relative(sint16 rel_x, sint16 rel_y);
 inline void move_silver_serpent_objs_relative(sint16 rel_x, sint16 rel_y);
 inline void set_direction_of_surrounding_objs(uint8 new_direction);
 inline void set_direction_of_surrounding_ship_objs(uint8 new_direction);
 inline void set_direction_of_surrounding_splitactor_objs(uint8 new_direction);
 inline void set_direction_of_surrounding_dragon_objs(uint8 new_direction);

 inline void twitch_surrounding_objs();
 inline void twitch_surrounding_dragon_objs();
 inline void twitch_surrounding_hydra_objs();
 inline void twitch_obj(Obj *obj);

 inline void clear_surrounding_objs_list(bool delete_objs=false);
 inline void init_surrounding_obj(uint16 x, uint16 y, uint8 z, uint16 actor_obj_n, uint16 obj_frame_n);

 const CombatType *get_hand_combat_type();

 void print();
 const char *get_worktype_string(uint32 wt);
 void inventory_make_all_objs_ok_to_take();
 public:
 // [U6 orig] plan 100: a death through Lua actor_dead - 0x2B5A4 + 0x1AFFA (the death look, blood, the corpse with the
 // actor's things; 0x800 / 0x1000 types deleted). false: a type / case not translated (the caller keeps its old path)
 bool u6_dies(bool *refused = NULL, bool *keep_wt = NULL); // keep_wt: 0x13B62 wrote the WT inside the death (plan 109i-42 §75)
 void u6_dismount_word(uint16 word); // 34D08, update native caches without init/clear or scalar side effects
 void u6_drop_bodies();                        // [U6 orig] plan 108b: a dead horse's rear (0x1AC65(0x19613(a)))
 static void u6_slime_frames();               // [U6 orig] 0x1A081 on nuvie's actors (plan 106)
 // [U6 orig] plan 102a: the facing 0x263D4 (dir8: the original direction 0 N .. 7 NW; stepped = ds:17A3, set by the
 // step callers 0x29046 / 0x291E0 / 0x2787E / 0x26F03). The shadow's model decides while it is active, else the old rule.
 void u6_face(sint8 dir8, bool stepped, bool player_commit = false, bool any_dir = false);   // any_dir: plan 113o O3
 // nuvie's direction only (no frame, walk phase or body change): Lua state writes and the egg hatch's direction bits
 void u6_set_dir_state(uint8 d) { if(d < 4) direction = d; }
 // [U6 orig] a word's type changed with its frame kept, (w & 0xFC00) + t (the camp's musician 0x182 <-> 0x188, plan
 // 102b): obj_n and actor_type only - base type, saved frame, body and seat state stay
 void u6_set_type_keep_frame(uint16 t);
 // [U6 orig] plan 102c: an actor word's frame from the original model (direction / walk decoded), and the movement flags
 int u6_take_frame(int f);
 void u6_set_move_flags(uint8 v) { movement_flags = v; }
 // [U6 orig] plan 102d: a silver serpent's counted step; framed = the bridge put 0x1A17E's frames on it in this step
 void u6_serpent_turned(uint8 d, bool moved);
 bool u6_serpent_framed;
 bool u6_door_step;                            // plan 109b: the step gives the door helper its squares
 uint16 u6_door_old_x, u6_door_old_y;
 protected:
 void u6_walk_frame_from_frame();
 void u6_cyclops_shake();
};

// [U6 orig] plan 99: what one attack spends (the weapon jump table of 0x2BB89, the glass sword / wand 0x1AC65,
// attack_with_weapon's ammunition gate 0x19FA2); the shadow's model decides while it is active
// §145: ec9e_given >= -1 is ds:EC9E as the attack left it (a scatter / a blocked flight); U6_EC9E_NONE: nuvie's end-square guess
#define U6_EC9E_NONE (-0x10000)
bool u6_attack_spend(Actor *attacker, Obj *weapon, uint16 x, uint16 y, int rnd, Actor **sleep_target, bool *vanished, int lx = -1, int ly = -1, int ec9e_given = U6_EC9E_NONE);
void u6_attack_destroy(Actor *attacker, Obj *weapon);
bool u6_attack_has_ammo(Actor *attacker, uint16 type);

#endif /* __U6Actor_h__ */
