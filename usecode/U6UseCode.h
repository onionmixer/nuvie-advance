#ifndef __U6UseCode_h__
#define __U6UseCode_h__
/*
 *  U6UseCode.h
 *  Nuvie
 *
 *  Created by Eric Fry on Fri May 30 2003.
 *  Copyright (c) 2003. All rights reserved.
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

#include "ObjManager.h"
#include "TimedEvent.h"
#include "UseCode.h"
//object numbers
#include "U6objects.h"

#define U6_LORD_BRITISH_ACTOR_NUM 5 /*change to U6_NPC_LORD_BRITISH?*/
#define U6_SHERRY_ACTOR_NUM       9
#define U6_BEHLEM_ACTOR_NUM       164

#define U6_LORD_BRITISH_ORB_CHECK_FLAG 0x20 // this is set if the player has asked LB about the orb of moons

class U6UseCode;
class CallBack;
class Configuration;
class NuvieIO;
class MsgScroll;

// U6ObjectType properties
#define OBJTYPE_NONE      0x0000
#define OBJTYPE_FOOD      0x0001 /* food or drink */
#define OBJTYPE_CONTAINER 0x0002 /* must be set on empty bag,crate,backpack */
#define OBJTYPE_BOOK      0x0004 /* has book data (signs, paintings, books) */

#define TORCH_LIGHT_LEVEL    3

typedef struct // object properties & usecode
{
    uint16 obj_n; // type
    uint8 frame_n; // 0xFF matches any frame
    uint8 dist; // distance to trigger (depends on event, usually 0)
    UseCodeEvent trigger; // accepted event(s)
    bool (U6UseCode::*usefunc)(Obj *, UseCodeEvent); // usecode function
    uint16 flags; // properties (OBJTYPE)
} U6ObjectType;

typedef enum
{
	LAT,
	LON
} U6UseCodeLatLonEnum;

class U6UseCode: public UseCode, public CallBack
{
 public:
    // [U6 orig] plan 109 §513 F-fade-c2a: a command ran 0x1E937 (flag / 2C69 / fade) for this readied record before its move;
    // the move's unready usecode (storm_cloak / magic_ring) then skips those writes once
    static Obj *unready_fx_obj;

 U6UseCode(Game *g, Configuration *cfg);
 ~U6UseCode();

 bool use_obj(Obj *obj, Actor *actor);
 bool use_obj_at(Obj *obj, Actor *actor, uint16 x, uint16 y);
 bool u6_use_crate(Obj *obj, bool square_valid, uint16 x, uint16 y);
 bool look_obj(Obj *obj, Actor *actor);
 int u6_look_rest(Obj *obj); // [U6 orig] plan 124: 0x302F7 after the armour
 bool u6_read_text(int quality, Obj *obj); // 0x2FE1F
 bool pass_obj(Obj *obj, Actor *actor, uint16 x, uint16 y);
 bool search_obj(Obj *obj, Actor *actor);
 std::string u6_count_name(Obj *o, int *count = NULL, Obj *named = NULL); // [U6 orig] 0x2FED1 (returns the count, 1 for an article) + 0x1D15C
 std::string u6_name(Obj *o);       // [U6 orig] 0x1D15C alone: the name with the current ds:049D (plan 109i-39)
 int u6_trap(Obj *obj, Actor *viewer = NULL, bool strict = false); // 0x31F33: -1 refused, 0 absent, 1 executed
 bool u6_object_flash(Obj *obj);                // [U6 orig] plan 125: 0x2C20F on a thing's record; false: refused
 bool u6_object_damage(Obj *obj, int amount);   // [U6 orig] 0x2C2E5's ordinary object branch; true only on completion
 void u6_search_any(Obj *obj, uint16 x, uint16 y); // 0x30031 with the shadow list, else nuvie's search
 bool use_container_nuvie(Obj *obj); // legacy other-actor / ship extension API
 bool u6_dismount_square(Actor *rider, uint8 level, uint16 *x, uint16 *y); // [U6 orig] 0x34C80's square (plan 108, no shadow)
 bool u6_use_key(Obj *k, Obj *t, Actor *who, int dx, int dy);             // [U6 orig] 0x3241E after the target (plan 109)
 bool u6_dismount(Actor *rider); // [U6 orig] 0x34C80, scalar preservation / explicit refusal (109i-3)
 bool u6_converse_sleep(); // [U6 orig] the conversation opcode 0x9E: 0x207C8 (plan 125); false: nuvie's own SleepEffect
 bool u6_converse_horse(Actor *buyer); // [U6 orig] the conversation opcode 0x9C: 0x34AC1(p = 0) (plan 109i-21)
 bool u6_party_dismount();                      // [U6 orig] 0x183B2's rider loop (plan 107c)
 void u6_consume(Obj *obj, int rule);           // [U6 orig] plan 110a: count byte - 1 or 0x1AC65
 int u6_search(Obj *obj, uint16 x, uint16 y); // [U6 orig] 0x30031 with the shadow list (plan 105): -1 not handled
 bool move_obj(Obj *obj, sint16 rel_x, sint16 rel_y);
 bool load_obj(Obj *obj);
 bool message_obj(Obj *obj, CallbackMessage msg, void *msg_data);
 bool ready_obj(Obj *obj, Actor *actor);
 bool get_obj(Obj *obj, Actor *actor);
 bool drop_obj(Obj *obj, Actor *actor, uint16 x, uint16 y, uint16 qty = 0);

 bool has_usecode(Obj *obj, UseCodeEvent ev = USE_EVENT_USE);
 bool has_usecode(Actor *actor, UseCodeEvent ev = USE_EVENT_USE);
 bool cannot_unready(Obj *obj);

 bool is_door(Obj *obj) { return(obj->obj_n >= 297 && obj->obj_n <= 300); }
 bool is_unlocked_door(Obj *obj) { return(is_door(obj) && obj->frame_n != 9 && obj->frame_n != 11); }
 bool is_locked_door(Obj *obj)   { return(is_door(obj) && (obj->frame_n == 9 || obj->frame_n == 11)); }
 bool is_magically_locked_door(Obj *obj) { return(is_door(obj) && (obj->frame_n == 13 || obj->frame_n == 15)); }
 bool is_closed_door(Obj *obj)   { return(is_door(obj) && obj->frame_n > 3); }

 bool is_chest(Obj *obj) { return(obj->obj_n == OBJ_U6_CHEST); }
 bool is_closed_chest(Obj *obj) { return(is_chest(obj) && obj->frame_n > 0); }
 bool is_locked_chest(Obj *obj) { return(is_chest(obj) && obj->frame_n == 2); }
 bool is_magically_locked_chest(Obj *obj) { return(is_chest(obj) && obj->frame_n == 3); }
 void unlock_chest(Obj *obj) { if(is_locked_chest(obj)) obj->frame_n = 1; return; }
 void lock_chest(Obj *obj) { if(is_chest(obj) && obj->frame_n == 1) obj->frame_n = 2; return; }

 bool is_locked(Obj *obj) { return(is_locked_door(obj) || is_locked_chest(obj)); }
 bool is_magically_locked(Obj *obj) { return(is_magically_locked_door(obj) || is_magically_locked_chest(obj)); }
 void unlock(Obj *obj);
 void lock(Obj *obj);

 bool is_food(Obj *obj);
 bool is_container(Obj *obj);
 bool is_container(uint16 obj_n, uint8 frame_n);
 bool is_readable(Obj *obj);

 uint16 callback(uint16 msg, CallBack *caller, void *data = NULL);

 protected:
 bool uc_event(const U6ObjectType *type, UseCodeEvent ev, Obj *obj);
 inline const U6ObjectType *get_object_type(uint16 n, uint8 f, UseCodeEvent ev = 0);

 public:
// usecode
 bool use_orb(Obj *obj, UseCodeEvent ev);
 bool use_moonstone(Obj *obj, UseCodeEvent ev);
 bool use_door(Obj *obj, UseCodeEvent ev);
 bool use_secret_door(Obj *obj, UseCodeEvent ev);
 bool use_ladder(Obj *obj, UseCodeEvent ev);
 bool use_passthrough(Obj *obj, UseCodeEvent ev);
 bool use_switch(Obj *obj, UseCodeEvent ev);
 bool use_crank(Obj *obj, UseCodeEvent ev);
 bool use_silver_horn(Obj *obj, UseCodeEvent ev);
 bool use_food(Obj *obj, UseCodeEvent ev);
 bool use_firedevice(Obj *obj, UseCodeEvent ev);
 bool u6_not_usable_late(Obj *obj, UseCodeEvent ev); // [U6 orig] §219s: 0x35EAB "Not usable" after the dispatch
 bool use_fan(Obj *obj, UseCodeEvent ev);
 bool use_sextant(Obj *obj, UseCodeEvent ev);
 bool use_staff(Obj *obj, UseCodeEvent ev);
 bool use_container(Obj *obj, UseCodeEvent ev);
 bool use_rune(Obj *obj, UseCodeEvent ev);
 bool use_vortex_cube(Obj *obj, UseCodeEvent ev);
 bool use_key(Obj *obj, UseCodeEvent ev);
 bool u6_key_prompting = false; // [U6 orig] §220p: use_key's "On " pending (was the macro's static)
 bool use_boat(Obj *obj, UseCodeEvent ev);
 bool u6_vehicle_cargo(Obj *source, MapCoord where, bool apply); // inactive 1AC65 spill; active bridge applies its own result
 inline Obj *use_boat_find_center(Obj *obj);
 inline bool use_boat_find_land(uint16 *x, uint16 *y, uint8 *z);
 bool u6_vehicle_find_land(Actor *vehicle, uint16 *x, uint16 *y, uint8 *z);
 bool u6_vehicle_out_of_range(Obj *obj);
 bool u6_use_ghost_vehicle(Obj *obj);       // plan 109 §474: 0x34919 -> 0x2722E(0) on the ghost record 0
 void u6_board_view(); // plan 126 G16
 bool u6_board_written_out_vehicle();       // plan 109 §512: 0x2722E's tail on a vehicle record its walk wrote out
 bool u6_step_handler(Actor *selected); // [U6 orig] plan 109i-42-2b-2: 0x275BD after a step
 bool u6_vehicle_switch(Obj *target);
 void u6_vehicle_leave(Actor *vehicle); // leave_vehicle(1) 0x274B5: party onto the vehicle's own square
 void u6_board_vehicle_stats(Actor *vehicle, Obj *obj, bool reset = true);
 void u6_inventory_view_state(int &slot, bool &shown); // plan 109i-40d2b: ds:04B3 / 04C0 for ds:033A // board_vehicle 0x2722E: reset, leader stats, hp = qty
 bool u6_vehicle_exit_to_skiff();
 bool use_balloon_plans(Obj *obj, UseCodeEvent ev);
 bool use_balloon(Obj *obj, UseCodeEvent ev);
 bool use_cow(Obj *obj, UseCodeEvent ev);
 bool use_well(Obj *obj, UseCodeEvent ev);
 Actor *u6_use_actor();
 Obj *u6_direct_obj(Actor *a, uint16 obj_n);
 bool u6_make(int kind);
 // [U6 orig] plan 110c-2: ds:2C6F (fished this hour) and the last hour seen (ds:0369)
 uint8 u6_fished;
 sint32 u6_fish_hours;
 void u6_fish_hour_check();
 void u6_add_meat(Actor *a, int count = 1); // 0x1B701(count, 0x81, a): the fountain (1), Create Food (1..10)
 void u6_fish_load(NuvieIO *objlist);
 void u6_fish_save(NuvieIO *objlist);
 bool use_churn(Obj *obj, UseCodeEvent ev);
 bool use_beehive(Obj *obj, UseCodeEvent ev);
 bool use_horse(Obj *obj, UseCodeEvent ev);
 bool use_potion(Obj *obj, UseCodeEvent ev);
    bool u6_xray_spell(Obj *potion); // plan 113g
    bool u6_potion_effect(Obj *potion, class U6Actor *target); // plan 122
    void u6_potion_on_record(int b, Obj *ro, Obj *potion);
    void u6_potion_used(Obj *potion);
 void u6_fountain_decline(); // plan 109 §513 W6-1b-6b-2b-4: 0x3452B's non-Y end without the key's echo ("\n", 0x1D25:0CF5) // plan 109 §513 W6-1b-6b-2b-2: the latched potion's party test is 9FAB & 0x80
 bool use_bell(Obj *obj, UseCodeEvent ev);
 bool use_fishing_pole(Obj *obj, UseCodeEvent ev);
 bool use_shovel(Obj *obj, UseCodeEvent ev);
 bool use_fountain(Obj *obj, UseCodeEvent ev);
 bool use_rubber_ducky(Obj *obj, UseCodeEvent ev);
 bool use_crystal_ball(Obj *obj, UseCodeEvent ev);
 bool use_harpsichord(Obj *obj, UseCodeEvent ev);
 bool play_instrument(Obj *obj, UseCodeEvent ev);
 bool pass_quest_barrier(Obj *obj, UseCodeEvent ev);
 bool enter_dungeon(Obj *obj, UseCodeEvent ev);
 bool enter_moongate(Obj *obj, UseCodeEvent ev);
// bool search_container(Obj *obj, UseCodeEvent ev);
 bool use_powder_keg(Obj *obj, UseCodeEvent ev);
 bool use_cannon(Obj *obj, UseCodeEvent ev);
 bool sundial(Obj *obj, UseCodeEvent ev);
 bool torch(Obj *obj, UseCodeEvent ev);
 bool use_spellbook(Obj *obj, UseCodeEvent ev);
 bool use_peer_gem(Obj *obj, UseCodeEvent ev);
 bool magic_ring(Obj *obj, UseCodeEvent ev);
 bool storm_cloak(Obj *obj, UseCodeEvent ev);
 bool amulet_of_submission(Obj *obj, UseCodeEvent ev);
 bool gargish_vocabulary(Obj *obj, UseCodeEvent ev);
 
 protected:
// supplementary
 void remove_gargoyle_egg(uint16 x, uint16 y, uint8 z);
 Obj *drawbridge_find(Obj *crank_obj);
 void drawbridge_open(uint16 x, uint16 y, uint8 level, uint16 b_width);
 void drawbridge_close(uint16 x, uint16 y, uint8 level, uint16 b_width);
 bool drawbridge_remove(uint16 x, uint16 y, uint8 level, uint16 *bridge_width);
 bool use_firedevice_message(Obj *obj, bool lit);
 void lock_door(Obj *obj);
 void unlock_door(Obj *obj);
 Obj *bell_find(Obj *chain_obj);
 void sundial_set_shadow(Obj *sundial, uint8 hour);
 void extinguish_torch(Obj *obj);
 void light_torch(Obj *obj);
 bool u6_use_torch(Obj *obj);
 bool process_effects(Obj *container_obj, Actor *actor);
 bool window_open_trap(Obj *container_obj, Actor *viewer);   // [U6 orig] 0x1595D's trap (plan 109)
 Actor *u6_trap_viewer(Actor *viewer); // plan 109 §513 3c-2b: 0x31F33's held-record target roster[04B3] (E70D's actor -> the member)
 void u6_ball_read(Obj *obj);
 void u6_ball_refused();
 sint16 parseLatLongString(U6UseCodeLatLonEnum mode, std::string *input);
 
 inline bool use_find_water(uint16 *x, uint16 *y, uint8 *z);
};

#endif /* __U6UseCode_h__ */
