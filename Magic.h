#ifndef __Magic_h__
#define __Magic_h__

/*
 *  Magic.h
 *  Nuvie
 *
 *  Created by Pieter Luteijn on Mon Nov 15 2004,
 *  Copyright (c) 2004. All rights reserved.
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

#include <stdlib.h>
#include "Event.h"
#include "CallBack.h"
#include "MsgScroll.h"

#define REAGENT_U6_MANDRAKE_ROOT 0x01
#define REAGENT_U6_NIGHTSHADE    0x02
#define REAGENT_U6_BLACK_PEARL   0x04
#define REAGENT_U6_BLOOD_MOSS    0x08
#define REAGENT_U6_SPIDER_SILK   0x10
#define REAGENT_U6_GARLIC        0x20
#define REAGENT_U6_GINSENG       0x40
#define REAGENT_U6_SULFUROUS_ASH 0x80

#define MAX_SCRIPT_LENGTH 65000
#define MAX_TOKEN_LENGTH 255 
#define MAX_STACK_DEPTH 255 

#define MAGIC_STATE_READY 	   0x00
#define MAGIC_STATE_SELECT_SPELL   0x01
#define MAGIC_STATE_PROCESS_SCRIPT 0x02
#define MAGIC_STATE_ACQUIRE_TARGET 0x03
#define MAGIC_STATE_ACQUIRE_INPUT  0x04
#define MAGIC_STATE_ACQUIRE_DIRECTION  0x05
#define MAGIC_STATE_ACQUIRE_INV_OBJ  0x06
#define MAGIC_STATE_TALK_TO_ACTOR 0x07
#define MAGIC_STATE_ACQUIRE_SPELL  0x08
#define MAGIC_STATE_ACQUIRE_OBJ    0x09

#define MAGIC_ALL_SPELLS 255

class ScriptThread;
class TimedCallback;
class NuvieIOFileRead;

class Spell {
  public: /* saves using dumb get / set functions */
	uint8 num;
	char * name; // eg. "Heal" 
	char * invocation; // eg. "im" 
	uint8 reagents; // reagents used
	
	Spell(uint8 new_num, const char *new_name="undefined name",const char *new_invocation="kawo", uint8 new_reagents=255) {
	  num=new_num;
	  name=strdup(new_name);
	  invocation=strdup(new_invocation);
	  reagents=new_reagents;
	};
	~Spell(){
	  free(name);
	  free(invocation);
	}
};

class Magic : public CallBack {
  private:
    Spell *spell[256]; // spell list;
    char cast_buffer_str[26]; // buffer for spell syllables typed.
    uint8 cast_buffer_len; // how many characters typed in the spell buffer.
    MsgScroll::U6Mark cast_mark[4]; // plan 125: where each syllable began on the scroll
    Event *event;
    //Actor *target_actor;
    Obj *target_object;
    uint8 state;
    
    ScriptThread *magic_script;
    void u6_cast_end(); // plan 109 §513 W6-1a-2a: the second EBAB restore
    TimedCallback *u6_script_timer;
    bool u6_refused;
    bool check_u6_resume();
    void detach_u6_timer();
    Obj *spellbook_obj;
    Obj *spellbook2_obj; // [U6 orig] plan 109i-42 §186: ds:EB98, the last other readied spellbook (EB96 = spellbook_obj)
    // [U6 orig] plan 109i-42 §180: a staff's Use (0x32BC7) deletes its charge after the spell routine returned
    // [U6 orig] plan 109 §513 PB-4b-5a: focus0 - ds:0492 was 0 when Use's read picked the staff (the spell routine starts with it)
    struct U6Staff { Actor *holder; Obj *staff; int rec; uint8 spell; bool set; bool focus0; };
    U6Staff u6_staff_staged, u6_staff_cur;
    bool u6_cast_f0_staged = false, u6_cast_f0_cur = false; // PB-4b-5b: a Cast dispatched at 0492 0 (staged in cast(), current while its spell runs)
    bool u6_cast_read_staged = false; // PB-4b-5c-1: that Cast reads its target (not a map route: 259E6.c 41-44 param_1 1, no read)
    bool u6_given_staged = false, u6_given_cur = false; // PB-4b-5c-5c-2c: 0x25495's argument 1 (a map route: the target given), staged as u6_cast_f0
    uint8 u6_spell_read = 0; // PB-4b-5c-1: the running focus-0 spell's first target read - 0 none, 1 pending, 2 taken
    MapCoord u6_select_loc; bool u6_select_valid = false;
    sint16 u6_select_rec = -2; // [U6 orig] PB-4b-5c-5c: B6B3 given to a spell (a roster digit 0x16D3F, a returned key: no square lookup); -1 FFFF, -2 not given
    void u6_staff_finish(const U6Staff &s);
    /* TODO
     * add a register array, or a pointer to a list of variables?
     */
  public: 
    Magic();
    ~Magic();
    bool init(Event *evt);
    
    bool read_spell_list();
    void clear_cast_buffer() { cast_buffer_str[0] = '\0'; cast_buffer_len = 0; }
    bool start_new_spell();
    Obj *book_equipped();
    sint16 u6_typed_spell(); // plan 125: the book's spell of the typed letters, -1: none
    bool cast(uint16 *resolved_spell = NULL);
    bool cast_spell_directly(uint8 spell_num);
    bool u6_action_refused() const { return u6_refused; }
    void u6_staff_stage(Actor *holder, Obj *staff, int rec, uint8 spell, bool focus0 = false) { u6_staff_staged = { holder, staff, rec, spell, true, focus0 }; }
    bool u6_read_keeps = false, u6_cross_kept = false; // [U6 orig] plan 128: Pickpocket puts 0492 back after its victim's read (0x24298)
    bool u6_staff_running() const { return u6_staff_cur.set; } // (PB-4b-5c-5d-4b: the running spell came from a staff's Use)
    bool u6_staff_focus0() const { return u6_staff_cur.set && u6_staff_cur.focus0; } // (PB-4b-5a: the running spell came from a staff at 0492 0)
    bool u6_spell_focus0() const { return u6_staff_focus0() || u6_cast_f0_cur; } // (PB-4b-5b: or a Cast at 0492 0 - 24235.c 60-62)
    bool u6_target_given() const { return u6_given_cur; } // (PB-4b-5c-5c-2c: Resurrect's 0x22D27)
    uint8 u6_take_spell_read() { uint8 r = u6_spell_read; if(r == 1) u6_spell_read = 2; return r; } // (PB-4b-5c-1: 1 = this read starts hidden)
    void u6_staff_unstage() { u6_staff_staged.set = false; } // the Use always clears what the cast did not take
    void display_spell_incantation(uint8 index);
    static bool u6_odd_name(uint8 n, std::string &name);   // (PB-4b-5c-5d-3b-2: Detect Magic's name of a number without a spell)
    static std::string u6_syllable(int k);     // (plan 113s S3c-6)
    static const char *u6_odd_words(uint8 n);   // (PB-4b-5c-5d-3b: the words of a number without a spell)

    uint16 callback(uint16 msg, CallBack *caller, void *data = NULL);
    bool process_script_return(uint8 ret);
    bool resume(MapCoord location, int u6_tk_rec = -2);
    bool u6_location_spell(uint8 spell_num);
    bool u6_tk_current(struct lua_State *caller = NULL);
    bool resume(uint8 dir);
    bool resume_with_spell_num(uint8 spell_num);
    bool resume(Obj *obj);
    bool resume();
    bool is_waiting_for_location() { if(magic_script && state == MAGIC_STATE_ACQUIRE_TARGET) return true; else return false; }
    bool is_waiting_for_direction() { if(magic_script && state == MAGIC_STATE_ACQUIRE_DIRECTION) return true; else return false; }
    bool is_waiting_for_inventory_obj() { if(magic_script && state == MAGIC_STATE_ACQUIRE_INV_OBJ) return true; else return false; }
    bool is_waiting_for_obj() { if(magic_script && state == MAGIC_STATE_ACQUIRE_OBJ) return true; else return false; }
    // [U6 orig] plan 109i-42 §185: the map square of the Obj being resumed (a select_target pick), read once by select_obj
    void u6_select_set(const MapCoord &c) { u6_select_loc = c; u6_select_valid = true; }
    void u6_set_select_rec(sint16 r) { u6_select_rec = r; }
    sint16 u6_get_select_rec() const { return u6_select_rec; }
    void u6_select_clear() { u6_select_valid = false; }
    bool u6_select_take(MapCoord &c) { if(!u6_select_valid) return false; c = u6_select_loc; u6_select_valid = false; return true; }
    bool is_waiting_to_talk() { if(state == MAGIC_STATE_TALK_TO_ACTOR) return true; else return false; }
    bool is_waiting_for_spell() { if(magic_script && state == MAGIC_STATE_ACQUIRE_SPELL) return true; else return false; }
    bool is_selecting_spell() { if(magic_script && state == MAGIC_STATE_SELECT_SPELL) return true; else return false; }
    bool u6_choosing_spell() const { return state == MAGIC_STATE_SELECT_SPELL; } // plan 109i-42 §188: the Cast prompt (no script yet)

    bool is_waiting_to_resume() { if(magic_script) return true; else return false; }

    Spell *get_spell(uint8 spell_num) { return spell[spell_num]; }
    Obj *get_spellbook_obj() { return spellbook_obj; }
    Obj *get_spellbook2_obj() { return spellbook2_obj; }
    // [U6 orig] plan 109i-42 §186: 0x25CEF / 0x2490F - the actor's readied 0x39 in inventory (chain) order, the first -> b1
    // (ds:EB96), every later one -> b2 (ds:EB98, the last wins); NULL when none
    static void u6_readied_books(Actor *actor, Obj *&b1, Obj *&b2);
    // [U6 orig] 0x213E1 - the spell bitmap ds:EB9A of the two books (init: the quality-0 books get their first new spell);
    // false when no bit is set
    static bool u6_spell_bits(Obj *b1, Obj *b2, uint16 bits[8], bool init);
    // [U6 orig] a book's quality byte (ds:4EE5 + 2r) written, in the shadow model too
    static void u6_book_quality(Obj *book, uint8 q);
    static bool u6_spell_bit(const uint16 bits[8], uint8 n) { return n < 0x80 && ((bits[n >> 4] >> (n & 15)) & 1); }

    Actor *get_actor_from_script();
    void show_spell_description(uint8 index);
private:
    bool spellbook_has_spell(Obj *book, uint8 spell_index);
    void display_ingredients(uint8 index);

};


#endif /* __Magic_h__ */
