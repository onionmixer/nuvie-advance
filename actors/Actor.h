#ifndef __Actor_h__
#define __Actor_h__

/*
 *  Actor.h
 *  Nuvie
 *
 *  Created by Eric Fry on Thu Mar 20 2003.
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
#include <vector>
#include <list>
#include <string>
#include <map>

using std::map;
using std::list;
using std::string;
using std::vector;
#include "ActorList.h"
#include "Map.h"
#include "ObjManager.h"

#define ACTOR_NO_READIABLE_LOCATION -1
#define ACTOR_HEAD   0
#define ACTOR_NECK   1
#define ACTOR_BODY   2
#define ACTOR_ARM    3
#define ACTOR_ARM_2  4
#define ACTOR_HAND   5
#define ACTOR_HAND_2 6
#define ACTOR_FOOT   7
#define ACTOR_NOT_READIABLE 8

// actor alignment
#define ACTOR_ALIGNMENT_DEFAULT 0
#define ACTOR_ALIGNMENT_NEUTRAL 1
#define ACTOR_ALIGNMENT_EVIL    2
#define ACTOR_ALIGNMENT_GOOD    3 
#define ACTOR_ALIGNMENT_CHAOTIC 4

// move-flags
#define ACTOR_FORCE_MOVE    1
#define ACTOR_IGNORE_OTHERS 2
#define ACTOR_OPEN_DOORS    4
#define ACTOR_IGNORE_DANGER 8
#define ACTOR_IGNORE_MOVES 0x10
#define ACTOR_IGNORE_PARTY_MEMBERS 0x20 // only used in Actor::check_move. In U6, player diagonal movement
                                        // between two blocked tiles isn't allowed (non-party actors block)
#define ACTOR_U6_RELOCATE 0x40 // active Player's 1B26F after 25D7F: preserve body/refusal rules, no new passability/passcode

// push-flags (exclusive)
#define ACTOR_PUSH_ANYWHERE 0
#define ACTOR_PUSH_HERE     1
#define ACTOR_PUSH_FORWARD  2

#define ACTOR_SHOW_BLOOD true
#define ACTOR_FORCE_HIT true

#define ACTOR_STATUS_PROTECTED 0x1
#define ACTOR_STATUS_PARALYZED 0x2
#define ACTOR_STATUS_ASLEEP    0x4
#define ACTOR_STATUS_POISONED  0x8
#define ACTOR_STATUS_DEAD      0x10
#define ACTOR_STATUS_ATTACK_EVIL 0x20
#define ACTOR_STATUS_ATTACK_GOOD 0x40
#define ACTOR_STATUS_IN_PARTY  0x80
#define ACTOR_STATUS_ALIGNMENT_MASK 0x60

#define ACTOR_MOVEMENT_HIT_FLAG 0x8
#define ACTOR_MOVEMENT_FLAGS_OLD_ALIGNMENT_MASK 0x60

#define ACTOR_OBJ_FLAG_
#define ACTOR_NO_ERROR 0
#define ACTOR_OUT_OF_MOVES 1
#define ACTOR_BLOCKED 2
#define ACTOR_BLOCKED_BY_OBJECT 3
#define ACTOR_BLOCKED_BY_ACTOR 4

#define ACTOR_MAX_READIED_OBJECTS 8

#define ACTOR_WT_FOLLOW 1
#define ACTOR_WT_PLAYER 2
#define ACTOR_WT_RANGED 4
#define ACTOR_WT_RETREAT 7
#define ACTOR_WT_ASSAULT 8

#define ACTOR_CHANGE_BASE_OBJ_N true

#define ACTOR_VEHICLE_ID_N 0
#define ACTOR_AVATAR_ID_N  1

#define INV_EXCLUDE_READIED_OBJECTS false
#define INV_INCLUDE_READIED_OBJECTS true

#define ACTOR_MD_OBJ_FLAG_HYPOXIA 6
#define ACTOR_MD_OBJ_FLAG_FRENZY  7

#define ACTOR_MD_STATUS_FLAG_COLD 0

class Map;
class MapCoord;
class UseCode;
class ActorPathFinder;
class U6LList;
class GameClock;
class Path;

typedef struct {
uint16 x;
uint16 y;
uint8 z;
uint8 hour;
uint8 day_of_week; // 0 = any day 1..7
uint8 worktype;
} Schedule;

typedef enum { ATTACK_TYPE_NONE, ATTACK_TYPE_HAND, ATTACK_TYPE_THROWN, ATTACK_TYPE_MISSLE } AttackType;

typedef struct {
uint16 obj_n;

union { uint8 defence;
        uint8 defense;
};
union {uint8 attack;
       uint8 damage;
};

uint16 hit_range;
AttackType attack_type;

uint16 missle_tile_num;
uint16 thrown_obj_n;

bool breaks_on_contact;
} CombatType;

typedef struct {
Obj *obj;
const CombatType *combat_type;
bool double_handed;
} ReadiedObj;

typedef uint8 ActorErrorCode;
typedef struct {
    ActorErrorCode err;
    Obj *blocking_obj;
    Actor *blocking_actor;
} ActorError;

typedef uint8 ActorMoveFlags;

typedef enum {
 ACTOR_ST, // single tile
 ACTOR_DT, // double tile
 ACTOR_QT, // quad tile
 ACTOR_MT  // multi tile
} ActorTileType;

class Actor
{
 friend class ActorManager;
 friend class MapWindow;
 friend class Party;
 friend class Player;
 friend class U6UseCode;

 public:
 struct cmp_level {
    bool operator()(Actor *a1, Actor *a2) const { return(a1->level > a2->level); } };

 struct cmp_dex {
    bool operator()(Actor *a1, Actor *a2) const { return(a1->dex > a2->dex); } };

 struct cmp_moves {
    bool operator()(Actor *a1, Actor *a2) const { return(a1->moves > a2->moves); } };

 struct cmp_move_fraction {
    bool operator()(Actor *a1, Actor *a2) const {
    if(a1->dex==0) { a1->dex=1;
                     DEBUG(0,LEVEL_WARNING,"%s (%d) has 0 dex!\n",a1->get_name(),a1->id_n); }
    if(a2->dex==0) { a2->dex=1;
                     DEBUG(0,LEVEL_WARNING,"%s (%d) has 0 dex!\n",a2->get_name(),a2->id_n); }
    return(a1->moves/a1->dex > a2->moves/a2->dex); } };

 struct cmp_distance_to_loc {
    MapCoord cmp_loc;
    void operator()(const MapCoord &cmp_loc2) { cmp_loc = cmp_loc2; }
    bool operator()(Actor *a1, Actor *a2) {
        MapCoord loc1(a1->x, a1->y, a1->z);
        MapCoord loc2(a2->x, a2->y, a2->z);
        return(loc1.distance(cmp_loc) < loc2.distance(cmp_loc)); } };

 protected:

 uint8 id_n;

 Map *map;
 ObjManager *obj_manager;
 GameClock *clock;
 UseCode *usecode;
 ActorPathFinder *pathfinder;

 uint16 x;
 uint16 y;
 uint16 z;

 uint8 worktype;
 MapCoord work_location;
 uint32 move_time; // time (in clock ticks) of last update() (for display)
                     // FIXME: replace with animation
 uint16 obj_n;
 uint16 frame_n;
 uint16 base_obj_n;
 uint16 old_frame_n;
 uint16 u6_saved_word; // [U6 orig] far ds:8C30, file 0x15F1: raw word, independent of nuvie's base/frame caches

 uint8 direction;
 uint8 walk_frame;
 
 uint8 obj_flags;
 uint8 status_flags;
 uint8 talk_flags;
 uint8 movement_flags; //0x19f1
 // [U6 orig] objlist 0x18f1 byte (far ptr ds:342F). In combat worktypes (2..15) it is the index of the actor that
 // last hit us from an adjacent tile (combat_apply_damage 0x2CD10), reset to our own index after our worktype
 // runs (actor_update_all 0x2AB7A). Path worktypes (0x83..0x85) store a movement-path slot here instead, and
 // party code stores roster slots; the raw value is preserved and only interpreted when worktype is 2..15.
 uint8 combat_target;

 bool ethereal; 
 bool can_move;
 bool temp_actor;
 bool met_player;

 bool visible_flag;
// bool active; // "cached in"

 sint8 moves; // number of moves actor has this turn
 uint8 light; // level of light around actor (normally 0)
 vector<uint8> light_source;

 ActorError error_struct; // error/status; result of previous action

 uint8 strength;
 uint8 dex;
 uint8 intelligence;
 uint8 hp;
 uint8 level;
 uint16 exp;
 uint8 magic;
 uint8 combat_mode;
 uint8 alignment;
 
 uint8 body_armor_class;
 uint8 readied_armor_class;
 
 string name;

 ReadiedObj *readied_objects[ACTOR_MAX_READIED_OBJECTS];
 public:
 void u6_replace_readied(Obj *old_obj, Obj *new_obj); // plan 109i-42 section 205: the slot holding old_obj now holds new_obj
 protected:
 int readied_remove_depth; // §153: nested remove_readied_object calls (readycode can re-enter); rebuild at the outer end
 bool readied_parsing;      // §197: inventory_parse_readied_objects runs (its readied objects are not all slotted yet)

 Schedule **sched;
 int num_schedules;

 U6LList *obj_inventory;

 //current schedule pos;
 uint16 sched_pos;

 list<Obj *> surrounding_objects; //used for multi-tile actors.
 std::map<uint16, uint16> *custom_tile_tbl;

 public:

 Actor(Map *m, ObjManager *om, GameClock *c);
 virtual ~Actor();

 virtual bool init(uint8 obj_status=NO_OBJ_STATUS);
 void init_from_obj(Obj *obj, bool change_base_obj=false);

 bool is_avatar() { return(id_n==ACTOR_AVATAR_ID_N); }
 bool is_onscreen() { return(MapCoord(x,y,z).is_visible()); }
 bool is_in_party() { return ((status_flags & ACTOR_STATUS_IN_PARTY) == ACTOR_STATUS_IN_PARTY); }
 bool is_in_vehicle();
 bool is_visible() { return visible_flag; }
 bool is_alive() { return (status_flags & ACTOR_STATUS_DEAD) ? false : true; }
 bool is_nearby(Actor *other);
 bool is_nearby(uint8 actor_num);
 bool is_nearby(MapCoord &where, uint8 thresh = 5);
 bool is_at_position(Obj *obj);
 virtual bool is_passable();
 bool is_temp() { return temp_actor; }

 //for lack of a better name:
 bool is_met() { return(talk_flags & 0x01); }
 bool is_poisoned() { return(status_flags & ACTOR_STATUS_POISONED); }
 bool is_invisible() { return(obj_flags & OBJ_STATUS_INVISIBLE); }
 virtual bool is_immobile(); // frozen by worktype or status
 virtual bool is_sleeping() { return(status_flags & ACTOR_STATUS_ASLEEP); }
 // plan 109i-42 §153: U6 keeps readied objects without a slot (the original's slot cache is rebuilt from the chain)
 virtual bool keep_slotless_readied() { return false; }
 virtual void rebuild_readied_slots() { }
 bool has_slotless_readied();
 void u6_inventory_to_front(Obj *obj);  // plan 109i-42 §154: 0x1B59D's place - right after the actor in the chain
 bool weapon_can_hit_type(uint16 obj_n, uint16 target_x, uint16 target_y); // the range test by weapon type
 void attack_with(Obj *weapon, MapCoord target, Actor *foe, Actor *weapon_actor = NULL);    // Actor::attack with the weapon object (U6 list)
 virtual bool is_paralyzed() { return(status_flags & ACTOR_STATUS_PARALYZED); }
 virtual bool is_protected() { return(status_flags & ACTOR_STATUS_PROTECTED); }
 virtual bool is_charmed() { return(obj_flags & OBJ_STATUS_CHARMED); }
 virtual bool is_cursed() { return(obj_flags & OBJ_STATUS_CURSED); }
 virtual bool get_corpser_flag() { return false; }
 bool is_hit() { return(movement_flags & ACTOR_MOVEMENT_HIT_FLAG); }
 // [U6 orig] movement flags bits 0-2 (objlist 0x19F1): last step direction in the original code 0 N .. 7 NW,
 // [U6 orig] written by player_move 0x2787E and the AI step wrappers 0x29046/0x291E0, read by party_formation
 // [U6 orig] 0x26F03 (non-human leaders) and actor_calculate_avg_coords 0x2A4B6.
 uint8 get_u6_move_dir() { return(movement_flags & 7); }
 void set_u6_move_dir(sint8 dir) { if(dir >= 0) movement_flags = (movement_flags & 0xf8) | (dir & 7); }

 void set_name(const char *actor_name) {  name=actor_name; }
 const char *get_name(bool force_real_name = false);

 void get_location(uint16 *ret_x, uint16 *ret_y, uint8 *ret_level);
 MapCoord get_location();

 uint16 get_tile_num();
 Tile *get_tile();
 virtual uint16 get_downward_facing_tile_num();
 uint8 get_actor_num() { return(id_n); }
 uint8 get_status_flags() { return(status_flags); }     // [U6 orig] objlist 0x800 status byte
 uint8 get_movement_flags() { return(movement_flags); } // [U6 orig] objlist 0x19F1 movement flags
 void set_movement_flags(uint8 f) { movement_flags = f; } // (plan 107b: 0x1B26F with ds:06E6 clears bit 3)
 bool relocation_refused; // U6: the last move passed the passability test but the relocation itself refused it (serpent)
 uint8 get_talk_flags() { return(talk_flags); }
 // [U6 orig] plan 112s: the worktype (ds:3544), combat mode (9E35), combat target (342F) and level (8E4C) tables are reached through far
 // pointers a monster made of an object record can overwrite: with one altered (its bit in u6_tab_alt) every access goes where it leads
 enum { U6_TAB_WT, U6_TAB_CM, U6_TAB_SI, U6_TAB_CT, U6_TAB_LV };
 static uint8 u6_tab_alt;
 static uint8 u6_tab_get(int t, int i);
 static void u6_tab_put(int t, int i, uint8 v);
 bool u6_tab_moved(int t) const { return (u6_tab_alt & (1 << t)) != 0; }
 uint8 u6_raw_tab(int t) const { return t == U6_TAB_WT ? worktype : t == U6_TAB_CM ? combat_mode : t == U6_TAB_CT ? combat_target : level; }
 void u6_raw_tab_set(int t, uint8 v) { if(t == U6_TAB_WT) worktype = v; else if(t == U6_TAB_CM) combat_mode = v; else if(t == U6_TAB_CT) combat_target = v; else level = v; }
 uint8 get_combat_target() { return u6_tab_moved(U6_TAB_CT) ? u6_tab_get(U6_TAB_CT, id_n) : combat_target; }
 void set_combat_target(uint8 target_num) { if(u6_tab_moved(U6_TAB_CT)) u6_tab_put(U6_TAB_CT, id_n, target_num); else combat_target = target_num; }
 virtual ActorTileType get_tile_type() { return(ACTOR_ST); }

 uint16 get_frame_n() { return(frame_n); }
 uint16 get_old_frame_n() { return(old_frame_n); }
 uint16 get_u6_saved_word() const { return u6_saved_word; }
 void u6_set_saved_word(uint16 word) { u6_saved_word = word; } // original 2B60B writer, not a native base-type setter
 uint16 get_x() { return(x); }
 uint16 get_y() { return(y); }
 uint8  get_z() { return(z); }
 
 uint8 get_strength() { return(strength); }
 uint8 get_dexterity() { return(dex); }
 uint8 get_intelligence() { return(intelligence); }
 uint8 get_hp() { return(hp); }
 virtual uint8 get_hp_text_color() { return 0; }
 virtual uint8 get_str_text_color() { return 0; }
 virtual uint8 get_dex_text_color() { return 0; }

 uint8 get_level() { return u6_tab_moved(U6_TAB_LV) ? u6_tab_get(U6_TAB_LV, id_n) : level; }
 uint16 get_exp() { return(exp); }
 uint8 get_magic() { return(magic); }
 uint8 get_alignment() { return(alignment); }
 uint8 get_old_alignment() { return ((movement_flags & ACTOR_MOVEMENT_FLAGS_OLD_ALIGNMENT_MASK) >> 5) + 1; }
 sint8 get_moves_left() { return(moves); }
 virtual uint8 get_maxhp() { return 0; }
 virtual uint8 get_maxmagic() { return 0; }
 bool get_obj_flag(uint8 bitFlag) { return bitFlag < 8 ? (obj_flags & (1<<bitFlag)) : false; }
 bool get_status_flag(uint8 bitFlag) { return bitFlag < 8 ? (status_flags & (1<<bitFlag)) : false; }

 uint16 get_base_obj_n() { return base_obj_n; }
 virtual void change_base_obj_n(uint16 val) { base_obj_n = obj_n = val; frame_n = 0;}
 void set_obj_n(uint16 val) { obj_n = val; }
 void set_frame_n(uint16 val) { frame_n = val; }
 void set_strength(uint8 val) { strength = val; }
 void set_dexterity(uint8 val) { dex = val; }
 void set_intelligence(uint8 val) { intelligence = val; }
 void set_hp(uint8 val);
 void set_level(uint8 val) { if(u6_tab_moved(U6_TAB_LV)) u6_tab_put(U6_TAB_LV, id_n, val); else level = val; }
 void set_exp(uint16 val) { exp = clamp_max(val, 9999); }
 void set_magic(uint8 val) { magic = val; }
 void set_alignment(uint8 a) { alignment = a; }
 // [U6 orig] plan 109 §509: 0x21D63 replaces the saved bits (4D4C = 4D4C & 0x9F | 9FAB & 0x60) - nuvie only ORed them in
 void set_old_alignment(uint8 a) { if(a > 0 && a < 5) { movement_flags = (movement_flags & ~ACTOR_MOVEMENT_FLAGS_OLD_ALIGNMENT_MASK) | ((a - 1) << 5); } }
 uint8 get_light_level();
 void add_light(uint8 val);
 void subtract_light(uint8 val);
 void heal() { set_hp(get_maxhp()); }
 void cure();
 void set_moves_left(sint8 val);
 void u6_set_mpts(uint8 val) { moves = val < 0x80 ? int(val) : int(val) - 0x100; } // original byte, without dex/-127 clamp
 void set_dead_flag(bool value);
 virtual void update_time() { set_moves_left(get_moves_left() + get_dexterity()); }
 void set_poisoned(bool poisoned);
 virtual void set_paralyzed(bool paralyzed) { return; }
 virtual void set_protected(bool val) { return; }
 virtual void set_charmed(bool val) { return; }
 virtual void set_corpser_flag(bool val) { return; }
 virtual void set_cursed(bool val) { return; }
 virtual void set_asleep(bool val) { return; }
 void set_obj_flag(uint8 bitFlag, bool value);
 void set_status_flag(uint8 bitFlag, bool value);
 void set_hit_flag(bool val);

 void set_invisible(bool invisible);
 void set_custom_tile_num(uint16 obj_num, uint16 tile_num);

 uint8 get_worktype();
 void u6_set_worktype_byte(uint8 wt) { if(u6_tab_moved(U6_TAB_WT)) u6_tab_put(U6_TAB_WT, id_n, wt); else worktype = wt; } // [U6 orig] a plain worktype byte write (0x2CAFE): no setter side effects
 uint8 get_sched_worktype();
 virtual void set_worktype(uint8 new_worktype, bool init = false);
 uint8 get_combat_mode() { return u6_tab_moved(U6_TAB_CM) ? u6_tab_get(U6_TAB_CM, id_n) : combat_mode; }
 void set_combat_mode(uint8 new_mode);
 // [U6 orig] plain byte writes of the resurrection 0x1890C / 0x22B02 / 0x1EF66 (plan 103c): status ds:9FAB (nuvie keeps
 // the alignment bits in a field of its own), object flags ds:A0AB, combat mode far ds:9E35 - no setter side effects
 void u6_set_status_byte(uint8 s) { status_flags = s; alignment = ((s & ACTOR_STATUS_ALIGNMENT_MASK) >> 5) + 1; }
 uint8 u6_status_byte() { return (status_flags & ~ACTOR_STATUS_ALIGNMENT_MASK) | (((alignment - 1) << 5) & ACTOR_STATUS_ALIGNMENT_MASK); }
 void u6_and_obj_flags(uint8 mask) { obj_flags &= mask; }
 uint8 u6_obj_flags_byte() { return obj_flags; }
 void u6_set_obj_flags_byte(uint8 f) { obj_flags = f; }   // plan 109 §508: 0x2C14F's ds:A0AB copy (a raw byte)
 void u6_place(uint16 nx, uint16 ny, uint8 nz) { x = nx; y = ny; z = nz; }   // 0x1B26F's result, not a nuvie step
 void u6_set_combat_mode_byte(uint8 c) { if(u6_tab_moved(U6_TAB_CM)) u6_tab_put(U6_TAB_CM, id_n, c); else combat_mode = c; }
 void u6_poke_hp(uint8 v) { hp = v; }                                        // plan 112r: raw bytes a write past another table left
 void u6_poke_exp(uint16 v) { exp = v; }
 virtual void revert_worktype() { }

 uint8 get_direction() { return(direction); }
 void set_direction(sint16 rel_x, sint16 rel_y);
 virtual void set_direction(uint8 d);
 void face_location(MapCoord &loc);
 virtual void face_location(uint16 lx, uint16 ly);
 void face_actor(Actor *a);

 void set_talk_flags(uint8 newflags) { talk_flags = newflags; }
 uint8 get_flag(uint8 bitflag);
 void set_flag(uint8 bitflag);
 void clear_flag(uint8 bitflag);
 void show();
 void hide();
 void set_error(ActorErrorCode err);
 void clear_error();
 ActorError *get_error();

 list<Obj *> *get_surrounding_obj_list() { return surrounding_objects.empty() ? NULL : &surrounding_objects; }
 void add_surrounding_obj(Obj *obj);
 void unlink_surrounding_objects(bool make_objects_temporary=false);

 bool moveRelative(sint16 rel_x, sint16 rel_y, ActorMoveFlags flags=0);
 virtual bool move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags=0);
 virtual bool check_move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags=0);
 bool check_moveRelative(sint16 rel_x, sint16 rel_y, ActorMoveFlags flags=0);

 virtual bool can_be_moved();
 virtual bool can_be_passed(Actor *other);
 virtual void update();
 void set_in_party(bool state, bool keep_worktype = false); // keep_worktype: U6 original-image load (the saved WT byte stays)
 void set_pathfinder(ActorPathFinder *new_pf, Path *path_type=0);
 ActorPathFinder *get_pathfinder() { return(pathfinder); }
 void delete_pathfinder();
 virtual void pathfind_to(MapCoord &d);
 void pathfind_to(uint16 gx, uint16 gy, uint8 gz=255);
 bool walk_path();
 virtual void preform_worktype() { return; }

 // combat methods
 //void attack(MapCoord pos); // attack at a given map location
 Obj *get_weapon_obj(sint8 readied_obj_location);
 void attack(sint8 readied_obj_location, MapCoord target, Actor *foe = NULL);
 const CombatType *get_weapon(sint8 readied_obj_location);
 void attract_to(Actor *target);
 void repel_from(Actor *target);
 
 void hit(uint8 dmg, bool force_hit=false);
 void reduce_hp(uint8 amount);
 virtual void die(bool create_body=true);
 void resurrect(MapCoord new_position, Obj *body_obj=NULL);
 uint8 get_range(uint16 target_x, uint16 target_y);
 bool weapon_can_hit(const CombatType *weapon, uint16 target_x, uint16 target_y);
 virtual bool weapon_can_hit(const CombatType *weapon, Actor *target, uint16 *hit_x, uint16 *hit_y) { *hit_x = target->get_x(); *hit_y = target->get_y(); return true; }
 void display_condition();
 ActorList *find_enemies(); // returns list or 0 if no enemies nearby
 
 U6LList *get_inventory_list();
 bool inventory_has_object(uint16 obj_n, uint8 qual = 0, bool match_quality = OBJ_MATCH_QUALITY, uint8 frame_n = 0, bool match_frame_n = OBJ_NOMATCH_FRAME_N);
 uint32 inventory_count_objects(bool inc_readied_objects);
 uint32 inventory_count_object(uint16 obj_n);
 Obj *inventory_get_object(uint16 obj_n, uint8 qual = 0, bool match_quality = OBJ_MATCH_QUALITY, uint8 frame_n = 0, bool match_frame_n = OBJ_NOMATCH_FRAME_N);
 bool is_double_handed_obj_readied();
 Obj *inventory_get_readied_object(uint8 location);
 sint16 inventory_get_readied_obj_n(uint8 location) { return (inventory_get_readied_object(location) == NULL ? -1 : inventory_get_readied_object(location)->obj_n); }
 virtual Obj *inventory_get_food(Obj *container=0) { return 0; }
 const CombatType *inventory_get_readied_object_combat_type(uint8 location);
 bool inventory_add_object(Obj *obj, Obj *container = 0, bool stack=true);
 bool inventory_add_object_nostack(Obj *obj, Obj *container = 0) { return inventory_add_object(obj, container, false); }
 void inventory_del_all_objs(bool run_usecode = true);
 bool inventory_remove_obj(Obj *obj, bool run_usecode = true);
 Obj *inventory_new_object(uint16 obj_n, uint32 qty, uint8 quality = 0);
 uint32 inventory_del_object(uint16 obj_n, uint32 qty, uint8 quality);
 uint16 u6_subtract_gold(uint16 need, U6LList *scope = NULL); // plan 109i-42 section 205: 0x1B8B8 for gold
 uint16 u6_subtract_units(uint16 type, uint16 qword, U6LList *scope = NULL); // plan 109 §513 3a-1: 0x1B8B8 for any stack type
 void u6_delete_gold(Obj *o);
 float inventory_get_max_weight() { return((strength * 2)); }
 float get_inventory_weight();
 float get_inventory_equip_weight();
 uint32 u6_inventory_load_int();
 void u6_inventory_sums(uint16 *e6f4, uint16 *e6f7); // U6: the two word sums 0x1D998 / 0x1DA30 keep in ds:E6F4 / E6F7
 void inventory_drop_all();
 void all_items_to_container(Obj *container_obj, bool stack);
 bool can_carry_weight(Obj *obj);
 bool can_carry_weight(float obj_weight); // return from get_obj_weight()
 virtual bool can_carry_object(uint16 obj_n, uint32 qty = 0);
 virtual bool can_carry_object(Obj *obj);

 virtual uint8 get_object_readiable_location(Obj *obj);
 virtual const CombatType *get_object_combat_type(uint16 obj_n) { return NULL; }
 
 bool can_ready_obj(Obj *obj);
 bool add_readied_object(Obj *obj);
 void remove_readied_object(Obj *obj, bool run_usecode = true); // run_usecode to stop from running usecode twice or an infinite loop
 void remove_readied_object(uint8 location, bool run_usecode = true);

 void remove_all_readied_objects();
 bool has_readied_objects();
 sint8 count_readied_objects(sint32 obj_n = -1, sint16 frame_n = -1, sint16 quality = -1);

 virtual void twitch() { return; }
 bool push(Actor *pusher, uint8 where = ACTOR_PUSH_ANYWHERE);

 Obj *make_obj();
 uint16 get_obj_n() { return(obj_n); }
 virtual void clear();
 virtual bool morph(uint16 obj_n); // change actor type
 
 bool get_schedule_location(MapCoord *loc);
 bool is_at_scheduled_location();
 int get_number_of_schedules() { return num_schedules; }
 Schedule *get_schedule(uint8 index);
 virtual bool will_not_talk() { return false; }
 uint16 get_custom_tile_num(uint16 obj_num);
 protected:

 void loadSchedule(unsigned char *schedule_data, uint16 num);
 virtual bool updateSchedule(uint8 hour, bool teleport = false);
 uint16 getSchedulePos(uint8 hour);
 // plan 109 S6f-3: nuvie's own schedules take over after the original list model stopped (no original counterpart)
 void u6_schedule_refresh_pos(uint8 hour) { if(sched && sched[0]) sched_pos = getSchedulePos(hour); }
 bool u6_schedule_takeover(uint8 hour);
// uint16 getSchedulePos(uint8 hour, uint8 day_of_week);
// inline uint16 Actor::getSchedulePos(uint8 hour);

 void inventory_parse_readied_objects(); //this is used to initialise the readied_objects array on load.
 
 virtual const CombatType *get_hand_combat_type() { return NULL; }

 virtual void set_ethereal(bool val) { ethereal = val; }
 virtual void print();
 virtual void handle_lightsource(uint8 hour) { return; }
 virtual const char *get_worktype_string(uint32 wt) { return NULL; }

 Obj *find_body();
 uint16 get_tile_num(uint16 obj_num);
 uint8 get_num_light_sources() { return light_source.size(); }

 private:

};

const char *get_actor_alignment_str(uint8 alignment);

#endif /* __Actor_h__ */
