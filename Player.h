#ifndef __Player_h__
#define __Player_h__

/*
 *  player.h
 *  Nuvie
 *
 *  Created by Eric Fry on Sun Mar 23 2003.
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
#include "Actor.h"

#define MOVE_COST_USE 5

class Configuration;
class GameClock;
class Actor;
class ActorManager;
class MapWindow;
class Party;
class NuvieIO;

class Player
{
 Configuration *config;
 int game_type;
 GameClock *clock;
 Party *party;
 bool party_mode;
 uint8 u6_solo_mode = 0xFF; // original signed mode byte, independent of the currently selected roster slot
 bool mapwindow_centered;
 Actor *actor;
 ActorManager *actor_manager;
 ObjManager *obj_manager;

// char name[14]; We can get the name from the player actor. --SB-X
 uint8 gender;

 uint8 questf;
 uint8 karma;
 uint16 gargishf; // learned Gargish ([U6 orig] the word ds:2CA8, tested as != 0; plan 113e)
 uint8 alcohol; // number of alcoholic drinks consumed
 bool u6_walk_blocked; // [U6 orig] ds:17AE: the last step failed the passability test (0x25D7F) (plan 47)
 sint32 u6_lq_x = -1, u6_lq_y = -1; // plan 109 F4c-1 A: the square of the step's last 0x25D7F (its first_at's residue)

 MapWindow *map_window;
 
 sint8 current_weapon;
 // plan 109i-42 §154: U6's Attack takes 0x2D7B5's list (ds:EC0E) once per command; current_weapon indexes it
 std::vector<Obj *> u6_weapons;
 // [U6 orig] plan 109 §513 2b D2a: ds:EC0E[8], the list's record words (0x2D7F5; the tail past the count keeps older words) and
 // the words as built - an out-of-range byte ds:E6F9 + 04B3 (N 0x515..0x524) may change one before 0x2D865 reads it
 uint16 u6_ec0e[8] = {};
 uint16 u6_ec0e_built[8] = {};
 bool u6_ec0e_changed(int i);
 public:
 Actor *u6_weapon_actor_at(int i);   // plan 109 §513 D2b-2a: a changed word naming an actor record the attack takes as its weapon
 // plan 109 §513 D2b-2b-1: a changed word naming a free object record (type / frame / qty word from the model) the melee attack
 // reads only; u6_free_phantom gives a script-owned Obj of those words (new per call: the Lua GC deletes it)
 bool u6_weapon_free_at(int i, uint16 *type, uint8 *frame, uint16 *qtyw, Actor **who = NULL);
 Obj *u6_free_phantom(int i);
 Obj *u6_current_weapon_phantom() { return current_weapon >= 0 ? u6_free_phantom(current_weapon) : NULL; }
 bool u6_current_weapon_free() { uint16 t, q; uint8 f; return current_weapon >= 0 && u6_weapon_free_at(current_weapon, &t, &f, &q); }
 std::string u6_free_name(int i);    // 0x1D15C for a record >= 0x100: the tile name of type + frame (0x1D0DB)
 private:         // the entry's word differs from the built one: the model is stopped (D2b: not ported)
 CombatType u6_tool_type;             // a listed weapon without a CombatType (scythe, hoe ...): its type for the range test

 Obj *u6_weapon_at(int i);            // the entry while it is still one of the actor's readied direct objects, else NULL
 const CombatType *u6_combat_type();  // the current weapon's type for the range tests (bare hands: the actor's own)

 public:
 // [U6 orig] plan 109 §513 2b D2a: byte hi / lo of EC0E[k] - v < 0 reads it, else writes v; the byte / the new word
 int u6_ec0e_byte(int k, bool hi, int v) {
   uint16 &w = u6_ec0e[k];
   if(v < 0) return hi ? (w >> 8) : (w & 0xFF);
   w = hi ? (uint16)((w & 0xFF) | ((v & 0xFF) << 8)) : (uint16)((w & 0xFF00) | (v & 0xFF));
   return w;
 }
 bool u6_keep_centre = false; // plan 109i-41a: set_actor / move for a path the original writes no centre on (break off combat, leaving a vehicle)

 Player(Configuration *cfg);

 bool init(ObjManager *om, ActorManager *am, MapWindow *mw, GameClock *c, Party *p);
 void init();
 bool load(NuvieIO *objlist);
 bool save(NuvieIO *objlist);

 Actor *find_actor();
 void update_player(Actor *next_player, bool preserve_worktype=false);

 bool is_mapwindow_centered()            { return(mapwindow_centered); }
 void set_mapwindow_centered(bool state, bool refresh = true);

 bool is_in_vehicle() { return (get_actor()->get_actor_num() == 0); }
 // [U6 orig] ds:2C54 == ds:8E50 (the selected roster index equals the party count): the original's one 'aboard' test,
 // read at 36 places (plan 109i-42 §209). nuvie keeps no selector byte; see Player.cpp.
 bool u6_aboard();

 Party *get_party()      { return(party); }
 bool set_party_mode(Actor *new_actor, bool preserve_worktype = false);
 bool set_solo_mode(Actor *new_actor, bool preserve_worktype = false, int u6_slot = -1);
 bool in_party_mode()    { return(party_mode); }
 sint8 u6_solo_member() const { return (sint8)u6_solo_mode; }
 void u6_remove_party_slot(uint8 slot)
   {
    if((sint8)u6_solo_mode >= slot) { --u6_solo_mode; party_mode = (sint8)u6_solo_mode < 0; }
    // [U6 orig] plan 109 §379: 0x2C4E2-0x2C4EB - 2C54 above the removed slot comes down (2C54 == it: 0x13B62 reselects)
    if(u6_sel_slot > (sint8)slot) --u6_sel_slot; else if(u6_sel_slot == (sint8)slot) u6_sel_slot = -1;
   }
 // [U6 orig] plan 109 §379: ds:2C54 as a slot number - a member twice in the roster (0x1EF66) can be selected in its
 // second slot (the solo key 0x13AE6(k), a load); -1: the first slot holding the player actor (every other selection)
 sint8 u6_sel_slot = -1;
 sint8 u6_selected_slot();

 void set_karma(uint8 val) { karma = val; }
 uint8 get_karma()         { return(karma); }
 void add_karma(uint8 val = 1);
 void subtract_karma(uint8 val = 1);
 void subtract_movement_points(uint8 points);
 uint8 get_alcohol() const { return alcohol; }
 void add_alcohol(uint8 val = 1) { alcohol = clamp_max(alcohol+val, 255); }
 void dec_alcohol(uint8 val = 1) { if(alcohol > val) { alcohol -= val; } else { alcohol = 0; } }

 void set_quest_flag(uint8 val) { questf = val; }
 uint8 get_quest_flag()         { return(questf); }
 void set_gargish_flag(uint16 val) { gargishf = val; }
 uint16 get_gargish_flag()         { return(gargishf); }

 void set_actor(Actor *new_actor, bool preserve_worktype = false);
 Actor *get_actor();
 // [U6 orig] plan 109 S15b: the attack spell window 0x2D4C0-0x2D58D - ds:2C54 saved (S), 0x10 with roster[0x10] (ds:3543)
 // = the caster; a death inside pulls it down (0x2C4E2-0x2C4EB); closed: 2C54 = S again
 bool u6_cast_win = false;
 int u6_cast_S = 0, u6_cast_sel = 0, u6_cast_caster = 0; // (u6_cast_caster: ds:3543 itself, the 17th slot of the roster - plan 113o O4)
 bool u6_cast_centre = false; // plan 113o O4: the centre was a value of its own before the window
 void u6_restore_selector(int S, const char *why); // S15b / S15e: 2C54 = S after the roster shrank
 int u6_selected_num(); // roster[2C54]'s record: the window's raw byte / the caster, else the player actor's number
 bool u6_death_selected(Actor *victim); // 0x2C4D4: 2C54 == the victim's slot (before the compaction)
 void u6_select_raw(Actor *a) { actor = a; u6_sel_slot = -1; }
 // [U6 orig] plan 109 S15b-2a: the runtime selector alias - ds:2C54 == ds:8E50 with the party on the map (the attack
 // spell window closed so); the player actor is roster[n] = T. u6_aboard() reads it; any other selection clears it
 bool u6_alias = false;
 // [U6 orig] plan 112f R4c: ds:2C54 (this value) past ds:8E50 on roster[2C54] = record 0 - Armageddon deleted the companions
 // inside the ship: not "aboard" for the 2C54 == 8E50 tests, though the Avatar is inside record 0 (Party::is_in_vehicle)
 int u6_past = 0;
 bool u6_past_count();
 void u6_past_stop(const char *what); // a command whose 2C54 / 8E50 tests are not translated for that state
 void u6_set_alias(Actor *t) { actor = t; u6_alias = true; } // plan 109i-42 §224: ds:2C54 only (an aboard switch walk's hit: 0x274B5(1) selected roster[0]); no worktype / centre side effects
 void get_location(uint16 *ret_x, uint16 *ret_y, uint8 *ret_level);
 uint8 get_location_level();

 const char *get_name();
 void set_gender(uint8 val) { gender = val; }
 const char *get_gender_title();
 uint8 get_gender()         { return(gender); }

 bool check_moveRelative(sint16 rel_x, sint16 rel_y, sint8 u6_dir = -1); // u6_dir: the step direction before any slide (U6)
 bool u6_step_commit(sint16 rel_x, sint16 rel_y, sint8 u6_dir, uint16 dx, uint16 dy, uint8 dz); // [U6 orig] 0x27B0A..0x27CEB (plan 109i-42 §39)
 bool u6_step_updated; // the step's 0x1838C already ran (plan 109i-42 §39)
 bool get_u6_walk_blocked() { return u6_walk_blocked; }
 void set_u6_walk_blocked(bool v) { u6_walk_blocked = v; }
 void moveRelative(sint16 rel_x, sint16 rel_y, bool mouse_movement = false);
 void try_open_door(uint16 x, uint16 y, uint8 z);
 void move(sint16 new_x, sint16 new_y, uint8 new_level, bool teleport);
 private:
 void u6_move_unshadowed(sint16 new_x, sint16 new_y, uint8 new_level, bool teleport); // plan 109 §496
 void u6_roster_to(uint16 x, uint16 y, uint8 z);   // plan 109 §497: 0x185BE (the part §496 / §497 share)
 public:
 void u6_teleport(sint16 new_x, sint16 new_y, uint8 new_level); // [U6 orig] 0x18668 in mode 0 (plan 109i-42-1)
 void u6_park_party(uint16 x, uint16 y);  // [U6 orig] plan 109 §496: 0x183B2's parking - every member to (x, y, 0xF), hidden
 void u6_level_change_unshadowed(uint16 x, uint16 y, uint8 z, bool refresh); // [U6 orig] plan 109 §497: 0x186DE after its 0x183B2(2)
 void moveLeft();
 void moveRight();
 void moveUp();
 void moveDown();
 void pass();
 void repairShip();

 uint32 get_walk_delay();
 bool check_walk_delay(bool now = false);

 bool weapon_can_hit(uint16 x, uint16 y);
 void attack_select_init(bool use_attack_text = true, bool u6_shared_cursor = false);
 bool attack_select_next_weapon(bool add_newline = false, bool use_attack_text = true);

 void attack(MapCoord target, Actor *target_actor);
 sint8 get_current_weapon() { return current_weapon; }
 Obj *u6_current_weapon_obj() { return current_weapon >= 0 ? u6_weapon_at(current_weapon) : NULL; }
 Actor *u6_current_weapon_actor() { return current_weapon >= 0 ? u6_weapon_actor_at(current_weapon) : NULL; } // plan 109 §513 D2b-2a
 // [U6 orig] plan 109i-42 §194: ds:04A7, the record the Attack command's first input picked (0x2DB69); -1 none. A global
 // of the original (not per party member, not saved, never reset by a load)
 int u6_attack_record;
 bool u6_attack_key;                  // §194: the command came from the keyboard's A (0x13CE9), not the icon (0x81)
 bool u6_cursor_world(uint16 wx, uint16 wy);   // the cursor on a world square of the map window (false: not shown)
 void u6_attack_recentre(uint16 range);        // 0x2DBDE(5, 5, cursor) > range: the cursor to the centre (5, 5)
 uint16 u6_first_attack_range();

 protected:
 
 bool attack_select_weapon_at_location(sint8 location, bool add_newline = false, bool use_attack_text = true);
};

#endif /* __Player_h__ */
