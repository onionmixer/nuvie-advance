#ifndef _PARTY_H_
#define _PARTY_H_
/*
 *  Party.h
 *  Nuvie
 *
 *  Created by Eric Fry on Tue May 06 2003.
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

#include <set>
#include <string>
//#include <cassert>
#include "ObjManager.h"
#include "Map.h"

class Configuration;
class Game;
class Actor;
class ActorManager;
class MapCoord;
class Map;
class NuvieIO;
class PartyPathFinder;
class PartySeek;

typedef enum { TARGET_ACTOR, TARGET_LOCATION, TARGET_NONE } CombatTargetType;

struct CombatTarget {
	CombatTargetType type;
	uint8 actor_num;
	MapCoord loc;
};

struct PartyMember {
char name[14];
Actor *actor;
//bool inactive; // true if not in formation
uint8 combat_position;
sint8 form_x; // relative position left or right of leader
sint8 form_y; // relative position in front or in back of leader
              // (leader is at 0,0 in formation)
CombatTarget target;
};

#define PARTY_MAX_MEMBERS 256 // (plan 112t: ds:8E50 is a byte; the roster has 16)
#define PARTY_NAME_MAX_LENGTH 13

#define PARTY_KEEP_PARTY_FLAG true

/* party walking formations: */
#define PARTY_FORM_STANDARD 0
#define PARTY_FORM_COLUMN   1
#define PARTY_FORM_ROW      2
#define PARTY_FORM_DELTA    3
#define PARTY_FORM_COMBAT   7
#define PARTY_FORM_REST     8

/*   0 <- standard  *
 *  1 2             *
 * 4 3 5            *
 *  6 7             *
 *                  *
 * 0 <- column      * 3210 <- row
 * 1                * 7654
 * 2                *
 * 3...             *
 *                  *
 *    0 <- delta
 *   172
 *  38 94
 * 5A   B6
 *
 * (Combat positions are dynamic, based on combat mode)
 */

class Party {
 protected:
 friend class PartyPathFinder;
 Game *game; // get pointers here to avoid construct order issues in loadGame()
 Configuration *config;
 ActorManager *actor_manager;
 Map *map;
 PartyPathFinder *pathfinder;

 PartyMember member[PARTY_MAX_MEMBERS];
 uint8 lightsources;
 uint8 num_in_party; // number of party members.
 // [U6 orig] plan 109 S15a: ds:3533..3542 (OBJLIST 0xFE0..0xFEF) - the 16 roster bytes as the original keeps them, the
 // tail past the count included (the join 0x1EF66 writes [n], LEAVE 0x1F048 / the death 0x2C2E5 pull i < n down,
 // boarding 0x2722E writes [n] = 0, the load / save move all 16)
 uint8 u6_roster_raw[PARTY_MAX_MEMBERS]; // (plan 112t: past 16 a copy of what lies behind it, u6_past_refresh)
 // [U6 orig] plan 109 S15a-2: ds:3236 (OBJLIST 0xF00..0xFDF) - 16 names x 14 bytes as the original keeps them
 char u6_names_raw[16 * 14];
 bool u6_names_strcpy(int dst, int src); // 0x3C20E between slots (to the NUL, bounded by the block)
 public:
 const uint8 *u6_raw_roster() const { return u6_roster_raw; }
 const char *u6_raw_names() const { return u6_names_raw; } // plan 109 §513 W6-1b-2b-1 (ds:3236, read only)
 void u6_board_raw(); // 0x2722E:68-72
 void u6_poke_roster(int k, uint8 a); // plan 112s: ds:3533 + k / ds:8E50 written as plain bytes
 void u6_poke_count(uint8 n);
 void u6_poke_name(int k, uint8 v); // plan 112t: ds:3236 + k
 bool u6_pull_past(int i);          // plan 113l: slot i of a party of more than 16 pulled out of the bytes, the members made of them again
 bool u6_death_pull(Actor *actor, bool reselected = false);  // plan 113l: the dead member's (0x2C4C8..0x2C525, before 0x1AFFA); its remove_actor then only refits nuvie's views
 int u6_pulled = -1; bool u6_pulling = false;
 bool u6_removed();
 void u6_refit_view(); // plan 129
 void u6_members_read();             // plan 113l: the first 16 members and the rest are what the bytes say
 void u6_past_refresh();            // plan 112t: the members past the 16th are the bytes behind the roster, as they are now
 void u6_slot16_raw(uint8 a) { u6_roster_raw[16] = a; } // plan 113o O4: ds:3543 (Player::u6_cast_caster) behind a roster of 16
 void u6_window_slot(uint8 a); // plan 113o O4: ds:3543 = the attack spell's caster
 void u6_window_fixup(bool bits = false);       // plan 113o O4: 0x2A8DA inside the attack spell window; bits: its start alone (before 0x2A86A)
 uint8 u6_count() const { return num_in_party; }
 void u6_poked();
 void u6_raw_sync(); // the first n bytes = the members (a safety net; logged when they differed)
 protected:
 uint8 formation; // walking formation
 uint16 prev_leader_x; // last location of leader
 uint16 prev_leader_y;

 bool autowalk; // party is automatically walking to a destination
 bool in_vehicle; //Party is in a vehicle.
 bool in_combat_mode;
 uint8 u6_saved_wt; // [U6 orig] ds:2CC4: the designated member's worktype before 0x2B1AC / 0x13B62 / the solo key / 0x2B0B8 made it 2

 bool defer_removing_dead_members;
 // [U6 orig] plan 109 §377: dead actors that stay in the roster - the death 0x2C4AC-0x2C536 pulls only the first slot
 // of a member twice in the roster (0x1EF66), and a load keeps whatever the roster holds; the cleanup loops pass them
 std::set<uint8> u6_dead_kept;
public:
 void u6_dead_kept_erase(uint8 n) { u6_dead_kept.erase(n); }
 void u6_dead_kept_insert(uint8 n) { u6_dead_kept.insert(n); }
 void u6_roster_one(); // [U6 orig] plan 112d: Armageddon's 8E50 = 1
 bool u6_dead_keeps(Actor *a);
protected:

 Obj *rest_campfire;
 uint64_t rest_campfire_token; // plan 109i-42 §117: the campfire may be deleted before rest_sleep (a resurrection's cleanup)

 public:

 Party(Configuration *cfg);
 virtual ~Party();

 virtual bool init(Game *g, ActorManager *am);
 virtual bool load(NuvieIO *objlist);
 virtual bool save(NuvieIO *objlist);

 // Basic methods
 void follow(sint8 rel_x, sint8 rel_y, Actor *anchor = NULL, bool teleport = false); // follow in direction leader moved (U6: anchor = the actor that stepped)
 void u6_formation_after_teleport(Actor *anchor = NULL); // U6: original 0x185BE - formation x5 (teleport mode), mpts = dex
                                                        // (plan 109 §496: an anchor - roster slot 0 - runs it as 0x185BE does)
 bool u6_formation_step(bool teleport); // U6: one formation update without movement-point cost
 bool u6_rest_room(MapCoord &loc); // U6: original 3x3 room check for Rest (0x39F44)
 void u6_party_mode_reset(); // U6: original party-mode reset 0x2B1AC
 void u6_combat_entry(); // U6: original combat entry 0x2B0B8 (the 'C' command and the combat load)
 bool u6_raise_selection(); // plan 109 §458: 0x1890C aboard - the selection leaves the vehicle (record 0 stays: the ghost)
 bool u6_arrest_aboard();   // plan 109 §469: 0x2994E aboard - the party taken out of the vehicle (record 0 stays: the ghost)
 void u6_party_mode(bool u6_erase = true); // S14b-4: false when the caller erased first (a death) // U6: original party mode 0x13B62 (plan 109i-20)
 void u6_solo_mode(int k); // U6: the original solo key's worktype writes and selection (0x13FB4..0x14063)
 static bool u6_unfit(Actor *a); // U6: status & 0x16, corpser flag (movement flags & 0x10) or charmed (object flags & 4)
 void u6_aboard_bits(bool window = false);   // U6: the head of 0x2A8DA (plan 131 U14)
 void u6_control_fixup(); // U6: original controlled-member fix-up 0x2A8DA (plan 109i-41a-1b-2)
 bool move(uint16 dx, uint16 dy, uint8 dz);
 void show(); // Actor::show()
 void hide(); // Actor::hide()
 virtual bool dismount_from_horses();
 virtual void update_music(); // set music depending on party location
 void u6_music_377c8(); // [U6 orig] 0x377C8: the original's song choice (plan 109i-42 §34)
 virtual void split_gold();
 virtual void gather_gold();
 bool add_actor(Actor *actor);
 bool remove_actor(Actor *actor, bool keep_party_flag=false);
 bool remove_dead_actor(Actor *actor);
 bool resurrect_dead_members();
 void heal();
 void cure();
 void set_ethereal(bool ethereal);
 //void set_active(uint8 member_num, bool state) { member[member_num].inactive = !state; }
 uint8 get_formation() { return formation; } // walking formation
 void set_formation(uint8 val) { formation = val; reform_party(); }
 // Properties
 uint8 get_party_size();
 virtual uint8 get_party_max() { return(8); } // U6
 sint8 get_leader(); // returns -1 if party has no leader and can't move
 MapCoord get_leader_location();
 MapCoord get_location(uint8 m = 0);
 MapCoord get_formation_coords(uint8 m);
 void set_in_vehicle(bool value);
 void set_in_combat_mode(bool value);
 bool is_in_vehicle() { return in_vehicle; }
 void u6_set_in_vehicle_raw(bool value) { in_vehicle = value; } // plan 109i-42 §72: no music / combat side effects
 // plan 109i-42 §224: 0x274B5(1)'s result on nuvie in the middle of an aboard switch walk (the original's party is on foot
 // since it): actor 0 emptied and parked as u6_vehicle_leave does, the old skiff / raft made an object (not on the map),
 // in_vehicle off raw. Returns that object (NULL: the vehicle is neither)
 Obj *u6_leave_vehicle_raw();
 bool is_in_combat_mode() { return in_combat_mode; }
 uint8 u6_saved_worktype() const { return u6_saved_wt; }
 void u6_set_saved_worktype(uint8 wt) { u6_saved_wt = wt; } // [U6 orig] ds:2CC4 from the shadow model's run (plan 109i-42 ds2CC4)
 Actor *get_slowest_actor(); // actor with lowest move count

 // Check specific actors
 uint8 get_actor_num(uint8 member_num); //get actor id_n from party_member num.
 Actor *get_actor(uint8 member_num);
 sint8 get_member_num(Actor *actor);
 sint8 get_member_num(uint8 a);
 Actor *get_leader_actor();
 char *get_actor_name(uint8 member_num);
 bool is_leader(Actor *actor) { return(get_member_num(actor) == get_leader()); }
 bool contains_actor(Actor *actor);
 bool contains_actor(uint8 actor_num);

 // Check entire party
 bool is_at(uint16 x, uint16 y, uint8 z, uint32 threshold = 0);
 bool is_at(MapCoord &xyz, uint32 threshold = 0);
 bool is_anyone_at(uint16 x, uint16 y, uint8 z, uint32 threshold = 0);
 bool is_anyone_at(MapCoord &xyz, uint32 threshold = 0);
 bool has_obj(uint16 obj_n, uint8 quality, bool match_zero_qual=true);
 bool remove_obj(uint16 obj_n, uint8 quality);
 Actor *who_has_obj(uint16 obj_n, uint8 quality, bool match_zero_qual=true);
 Obj *get_obj(uint16 obj_n, uint8 quality, bool match_qual_zero=true, uint8 frame_n = 0, bool match_frame_n = false);
 bool is_horsed(); // is anyone on a horse?
 bool is_everyone_horsed();
 Obj *get_food(); // used while resting

 // Automatic-walking. These methods should be replaced with ActorActions.
 void walk(MapCoord *walkto, MapCoord *teleport, uint32 step_delay = 0, bool u6_level_change = false); // plan 109 §497: 0x186DE (else 0x18668(1))
 void walk(MapCoord *walkto, uint32 step_delay = 0) { walk(walkto, NULL, step_delay); }
 void u6_walk_old_centre();   // plan 109 §497: 0x183B2's 0x1838C on the old centre (no shadow list)
 void walk(Obj *moongate, MapCoord *teleport, uint32 step_delay = 0);
 bool enter_vehicle(Obj *ship_obj, uint32 step_delay = 0);
 void exit_vehicle(uint16 x, uint16 y, uint16 z);
 void stop_walking(bool force_music_change, const void *u6_pause_owner = NULL);
 bool get_autowalk() { return(autowalk); }
 void rest_gather();
 void rest_sleep(uint8 hours, Actor *guard);
 Actor *u6_slot_actor(int k);        // plan 113o O3: roster[k] read now (past the 16th the bytes behind it, as they are now); NULL past the count
 std::string u6_slot_name(int k);    // ds:3236 + 14 * k up to its NUL, as the original prints it
 bool can_rest(std::string &err_str);
 bool u6_rest_not_wilderness(MapCoord loc); // original 0x39D53
 bool u6_rest_ambush(); // [U6 orig] FUN_39c8_0309 (0x39F89): spawn 1..8 hostile animals around the camp

 void set_combat_target(uint8 member_num, Actor *target);
 void set_combat_target(uint8 member_num, MapCoord target);
 void clear_combat_target(uint8 member_num);
 CombatTarget get_combat_target(uint8 member_num);
 bool has_light_source();
 void add_light_source() { lightsources++; /* fprintf(stderr, "lightsources = %d\n", lightsources); */ }
 void subtract_light_source() { /*assert(lightsources != 0);*/
                                lightsources--; /*fprintf(stderr, "lightsources = %d\n", lightsources); */ }
 void update_light_sources();

 bool combat_changes_music, vehicles_change_music;

 protected:
 void reform_party(); // call when adding or removing members

};

#endif /* _PARTY_H_ */
