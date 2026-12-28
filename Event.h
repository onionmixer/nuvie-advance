#ifndef __Event_h__
#define __Event_h__

/*
 *  Event.h
 *  Nuvie
 *
 *  Created by Eric Fry on Wed Mar 26 2003.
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
#include <list>
#include <string>

#include <SDL.h>
#include <script/Script.h>

#include "ObjManager.h"
//#include "GUI_CallBack.h"
#include "CallBack.h"
#include "KeysEnum.h"

class View;
class Actor;
class CallbackTarget;
class Configuration;
class Converse;
class Book;
class Game;
class TimeQueue;
class MapWindow;
class MsgScroll;
class GameClock;
class Player;
class ViewManager;
class InventoryView;
class SpellView;
class UseCode;
class GUI;
class GUI_Dialog;
class Magic;
class KeyBinder;
class FpsCounter;
class ScriptThread;

#define NUVIE_INTERVAL    50
#define PUSH_FROM_PLAYER false
#define PUSH_FROM_OBJECT true

// result of mapping a UI drag onto an original command (plan 28 22.6)
typedef enum { U6DRAG_LEGACY, U6DRAG_REFUSED, U6DRAG_DONE } U6DragResult;

typedef enum {
 LOOK_MODE=0,
 USE_MODE,
 GET_MODE,
 MOVE_MODE,
 DROP_MODE,
 TALK_MODE, /* finding an actor to talk to */
 ATTACK_MODE,
 PUSH_MODE,
 REST_MODE, /* modes before this need targets if using the command bar selected action */
 CAST_MODE,
 COMBAT_MODE, /* only used to cancel previous actions */
 SPELL_MODE, //direct spell casting without spell select etc.
 EQUIP_MODE,
 WAIT_MODE, /* waiting for something, optionally display prompt when finished */
 INPUT_MODE,
 MULTIUSE_MODE,
 KEYINPUT_MODE,
 SCRIPT_MODE
} EventMode;

extern uint32 nuvieGameCounter;

// type of input that event may collect and send somewhere
#define EVENTINPUT_MAPCOORD 0
#define EVENTINPUT_KEY      1
#define EVENTINPUT_STRING   2
#define EVENTINPUT_OBJECT   3
#define EVENTINPUT_MAPCOORD_DIR 4
#define EVENTINPUT_SPELL_NUM 5

struct EventInput_s
{
    uint8 type; // 0=loc,1=key,2=str,3=obj,4=actor
//    union
//    {
        SDL_Keycode key; // last key entered, if capturing input
        ActionKeyType action_key_type; // last ActionKeyType entered if capturing input
        MapCoord *loc; // target location, or direction if relative ???
        std::string *str; // ???
//    };
    void set_loc(MapCoord c);
    EventInput_s() : loc(0), str(0), obj(0), actor(0), use_square_valid(false), use_x(0), use_y(0), get_direction(false), get_text(false), target_init(0), select_from_inventory(false), select_range(0), u6_map_pick(false) { spell_num = 0; type = 0; }
    ~EventInput_s();

    Obj *obj; // top object at loc (or object from inventory)
    Actor *actor; // actor at loc
    bool use_square_valid; // [U6 orig] command selection XY; FFFF is a valid inventory coordinate
    uint16 use_x, use_y;
    bool get_direction; // if true, entering directions selects a target
    bool get_text; // if true, the MsgScroll is polled for text input
    MapCoord *target_init; // where MapWindow cursor is centered when targeting
    bool select_from_inventory; // if true, objects from inventory will be selected (and not from the map)
    uint8 select_range; // limits movement of MapWindow cursor from center
    sint16 spell_num;
    bool u6_map_pick; // [U6 orig] plan 109i-42 §185: this MAPCOORD is a map square pick (select_target), not an actor by number / icon
};
typedef struct EventInput_s EventInput;

class Event : public CallBack
{
friend class Magic; // FIXME
 Configuration *config;
 GUI *gui;
 Game *game;
 ObjManager *obj_manager;
 MapWindow *map_window;
 MsgScroll *scroll;
 GameClock *clock;
 Player *player;
 Converse *converse;
 ViewManager *view_manager;
 UseCode *usecode;
 Magic *magic;
 KeyBinder *keybinder;
 GUI_Dialog *gamemenu_dialog;

 SDL_Event event;
 EventMode mode, last_mode;
 EventInput input; // collected/received input (of any type)
// std::vector<EventMode> mode_stack; // current mode is at the end of the list
 int ts; //timestamp for TimeLeft() method.
 char alt_code_str[4]; // string representation of alt-code input
 uint8 alt_code_len; // how many characters have been input for alt-code
 bool u6_tk_alt_partial = false;
 uint16 active_alt_code; // alt-code that needs more input
 uint8 alt_code_input_num; // alt-code can get multiple inputs

 TimeQueue *time_queue, *game_time_queue;
 Obj *drop_obj;
 uint16 drop_qty;
 sint32 drop_x, drop_y; // only to allow pre-targeting from MapWindow, feel free to ignore this
 uint8 rest_time; // How many hours?
 const void *u6_rest_gather_owner;
 const void *u6_rest_timer_owner; // plan 109i-42 §114-e: the TimedRest that owns REST_MODE; endAction does not clear it
 uint8 rest_guard; // Who will guard?
 sint16 u6_rest_guard_rec = -1; // [U6 orig] 0x3A1DD's [bp-0Ch]: the guard's record, chosen before the gathering (plan 113o O3); -1 nobody
 Obj *push_obj;
 Actor *push_actor;

 bool drop_from_key;
 bool u6_drop_key_panel = false; // [U6 orig] §219x: the keyboard D (0x13D9E) - its panel switch, one shot around ActionDrop's newAction
 bool showingDialog;
 bool showingQuitDialog;
 bool ignore_timeleft; // do not wait for NUVIE_INTERVAL
 bool move_in_inventory;
 // [U6 orig] keyboard Move of an inventory object, cmd_move 0x3151B from 0x318D9 (plan 28 14)
 bool u6_inv_move;        // the original inventory Move is running for push_obj
 bool u6_inv_asking_qty;  // waiting for the "How many? " answer
 uint16 u6_inv_qty;       // the quantity chosen (0x30A4E)
 Actor *u6_inv_owner;     // roster[ds:04B3]: the moving actor (not always push_obj's holder: E70D's page, outside holders, the latch)
 sint16 u6_inv_src_oob;   // [U6 orig] plan 109 §513 R2b-2c-2: 0x3151B's iVar11 = 04B3 kept before the pick (3151B.c 135) - past the roster
 sint16 u6_inv_src_slot;  // N (else -1), in it the inventory view's member (latched: 04C0's, R2b-2c-5 M1): the class-8 gate / E6F9 clear use them (3151B.c 214)
 // a UI drag mapped onto the inventory Move (plan 28 22): the destination chosen by the drop, given to the
 // command when it asks "To " (u6_move_inv_ask_target)
 Actor *u6_inv_preset_actor;
 Obj *u6_inv_preset_obj;
 // [U6 orig] Drop command 0x30B6A (plan 28 16)
 bool u6_drop_cmd;        // this Drop was opened as a command (drop_start); MapWindow drags clear it
 bool u6_drop_active;     // the original Drop runs for drop_obj
 bool u6_drop_latch_next = false, u6_drop_latched = false, u6_latch_focused = false;
 void u6_drop_location_raw(); // [U6 orig] §220h / W6-1b-6b-2a: a non-pick code at Drop's Location (30B6A.c 50: B6AF / B6B1 as they are)
 void u6_release_inv_focus();
 bool u6_raw_a9_key_reader(); // W6-1b-6b-2b-4: 0xA9 in the instrument / fountain / a 0x17099 key wait // [U6 orig] plan 109 §513 W6-1b-6b-2a: the inventory widget's GUI focus released after a read's end
 bool u6_attack_latched = false; // [U6 orig] plan 109 §513 W6-1b-6a-2d-1: an Attack whose first read was the latch's 0x8E
 bool u6_attack_cell = false;
 bool u6_attack_hidden_first = false;
 void u6_clamp_attack_cell(uint16 range);
 // [U6 orig] plan 109 §513 W6-1b-6a-2c-3b-1: ds:0497 (set by the idle TAB 0x16D89, cleared by a focus-1 Enter with 04BE = 0) and
 // a latched map Move's direction read with the map focus (u6_mdir 1 / 0 after space / ESC, -1 none); the latch's focus
 int u6_0497 = 0;
 int u6_mdir_cx = 5, u6_mdir_cy = 5;
 int u6_prompt_cx = 5, u6_prompt_cy = 5; // PB-4b-5c-5b-18: 0493 / 0494 of Move's first read (5c-2c: a spell's square read) when a press picked; u6_prompt_cell: known
 bool u6_prompt_cell = false, u6_digit_pick = false;
 int u6_icon_cx = 5, u6_icon_cy = 5; // the idle cell when a command began
 void u6_mdir_begin(int focus, int cx, int cy);
 void u6_icon_place_cell();
 bool u6_latch_keep_stats = false; // PB-4b-5c-5b-12: a latched map Move from the stats focus keeps the stats panel
 int u6_latch_cx = 5, u6_latch_cy = 5; // ds:0493 / 0494 when the latch was pressed
 int u6_latch_focus_kind = 0; // 1 the map cursor, 2 the inventory, 3 the idle party list (EQUIP_MODE when the latch was pressed)
 bool u6_mdir_key(const SDL_Event *event);
 void u6_mdir_nowhere(bool a9);  // W6-1b-6a-2c-3b: the read's end that is not 0x80 ("nowhere.", after 0xA9 the latch's "what?")
 bool u6_use_latched = false; // [U6 orig] plan 109 §513 W6-1b-6a-2c-4: a Use completed by the latch (no visibility gate: 35809 has none)
 bool u6_move_latch_next = false, u6_inv_latched = false; // [U6 orig] plan 109 §513 W6-1b-6a-2c-3: an inventory Move begun by the latch
 bool u6_move_latched_target() { return mode == INPUT_MODE && last_mode == PUSH_MODE && u6_inv_move && push_obj && u6_inv_latched && !u6_inv_asking_qty && !input.get_text; } // [U6 orig] plan 109 §513 W6-1b-6a-2c-2: a Drop begun by the latch's 0x8E
 bool u6_drop_asking;     // waiting for the "How many? " answer
 // a UI drag mapped onto the Drop command (plan 28 23): the square of the drop, given when it asks "Location: "
 bool u6_drop_preset;
 MapCoord u6_drop_preset_loc;
 struct U6DropLanding { Obj *src; Actor *owner; uint16 qty; MapCoord from, req; Obj *first; bool accepts, support, ring; Actor *holder; bool asked; } u6_drop_l; // (owner: the actor roster[04B3]; holder: whom the record is under - plan 109 §513 3a-2)
 bool in_control_cheat;
 bool looking_at_spellbook;
 bool direction_selects_target;

 Uint32 fps_timestamp;
 uint16 fps_counter;
 FpsCounter *fps_counter_widget;
 ScriptThread *scriptThread;
 unsigned long long u6_magic_prompt, u6_magic_focus_token, u6_magic_view_version;
 unsigned long long u6_magic_content_version;
 unsigned u6_magic_prompt_generation;
 bool u6_pp_prompt; // plan 109 §513 PB-3: the open U6 inventory prompt is Pickpocket's (its script does 0x24235's end)
 InventoryView *u6_magic_prompt_view;
 void remember_u6_magic_prompt();
 bool is_u6_magic_input() const;
 void finish_u6_magic_prompt(bool close);
 void u6_handled_panel_refresh(View *tk_panel, bool draw_cursor = true, int member = -1, bool use_key_read = false);

 public:
 static void u6_unready_fx(Actor *owner, Obj *s); // [U6 orig] 0x1E937(owner, rec) (plan 109 §513 F-fade-c2)
 Event(Configuration *cfg);
 virtual ~Event();

 bool init(ObjManager *om, MapWindow *mw, MsgScroll *ms, Player *p, Magic *mg,
           GameClock *gc, ViewManager *vm, UseCode *uc, GUI *g, KeyBinder *kb);
 GUI_Dialog *get_gamemenu_dialog() { return gamemenu_dialog; }
 TimeQueue *get_time_queue() { return(time_queue); }
 TimeQueue *get_game_time_queue() { return(game_time_queue); }
 EventMode get_mode() { return(mode); }
 void u6_claim_rest_gather(const void *owner) { u6_rest_gather_owner = owner; }
 bool u6_owns_rest_gather(const void *owner) const { return u6_rest_gather_owner == owner; }
 bool u6_release_rest_gather(const void *owner, bool cancel);
 void u6_claim_rest_timer(const void *owner) { u6_rest_timer_owner = owner; } // a newer rest replaces an older one
 bool u6_owns_rest_timer(const void *owner) const { return u6_rest_timer_owner == owner; }
 void u6_release_rest_timer(const void *owner) { if(u6_rest_timer_owner == owner) u6_rest_timer_owner = NULL; }
 EventMode get_last_mode() { return(last_mode); }
 void selftest_magic_prompt_cleanup() { finish_u6_magic_prompt(true); }
 void set_mode(EventMode new_mode);

 bool is_direction_selecting_targets() { return direction_selects_target; }
 void set_direction_selects_target(bool val) { direction_selects_target = val; }
 bool using_pickpocket_cheat;
 bool cursor_mode;
 void update_timers();
 bool update();
 bool u6_idle_input_poll(); // false: refused effects prefix, retain input for the next native frame
 bool handleEvent(const SDL_Event *event);
 void request_input(CallBack *caller, void *user_data=NULL);
 void target_spell();
 void close_spellbook();
// Prompt for input.
// obsolete:
// void useselect_mode(Obj *src, const char *prompt = NULL); // deprecated
// void freeselect_mode(Obj *src, const char *prompt = NULL); // deprecated
 void get_scroll_input(const char *allowed = NULL, bool can_escape = true, bool using_target_cursor = false, bool set_numbers_only_to_true = true);
 void get_inventory_obj(Actor *actor, bool getting_target = true);
 void get_spell_num(Actor *caster, Obj *spell_container, Obj *second_container = NULL);
// void get_amount();
 void get_direction(const char *prompt);
 void get_direction(const MapCoord &from, const char *prompt);
 void get_target(const char *prompt);
 void get_target(const MapCoord &init, const char *prompt);
// void get_obj_from_inventory(Actor *actor, const char *prompt);
 void display_portrait(Actor *actor, const char *name = NULL);
 void display_look_portrait(Actor *actor);
// Start a new action, setting a new mode and prompting for input.
 bool newAction(EventMode new_mode);
// void doAction(sint16 rel_x = 0, sint16 rel_y = 0);
// void doAction(Obj *obj);
 void doAction(int u6_tk_rec = -2, sint8 u6_tk_return_focus = -1);
 void cancelAction();
 void endAction(bool prompt = false);
// Send input back to Event, performing an action for the current mode.
 bool select_obj(Obj *obj, Actor *actor=NULL, const MapCoord *use_square=NULL);
 bool select_view_obj(Obj *obj, Actor *actor, const MapCoord *use_square=NULL);
 bool select_actor(Actor *actor, bool icon = false); // (icon: the panel's owner icon)
 bool select_direction(sint16 rel_x, sint16 rel_y);
 bool select_target(uint16 x, uint16 y, uint8 z=0, sint8 sub_x = -1, sint8 sub_y = -1); // sub: the mouse pixel inside the square (plan 38)
 bool select_party_member(uint8 num);
 bool select_spell_num(sint16 spell_num);
// bool select_obj(Obj *obj = NULL, Actor *actor = NULL);
// bool select_obj(sint16 rel_x, sint16 rel_y);
// There is no "select_text", as Event polls MsgScroll for new input.
// Similiarly, a "select_key" is unnecessary. The following method
// starts sending all keyboard input to 'caller'. (with the CB_DATA_READY message)
 void key_redirect(CallBack *caller, void *user_data);
 void cancel_key_redirect();

 /* These will be replaced in the future with an InputAction class. */
 bool move(sint16 rel_x, sint16 rel_y);

 bool use_start();
 bool use(sint16 rel_x, sint16 rel_y);
 bool use(MapCoord coord);
 bool use(Obj *obj, const MapCoord *use_square=NULL);
 bool use(Actor *actor, uint16 x, uint16 y);

 bool get_start();
 bool get(MapCoord coord);
 bool get(sint16 rel_x, sint16 rel_y);
 bool perform_get(Obj *obj, Obj *container_obj = NULL, Actor *actor = NULL);

 bool look_start();
 void u6_look_ground(bool in_map, uint16 x, uint16 y, uint16 z);
 bool lookAtCursor(bool delayed = false, uint16 x = 0, uint16 y  = 0,  uint8 z = 0, Obj *obj = NULL, Actor *actor = NULL);
 bool look(Obj *obj);
 bool look(Actor *actor);
 bool search(Obj *obj);
 bool search(Obj *obj, const MapCoord *at);

 bool talk_start();
 bool talk_cursor();
 bool talk(Actor *actor, const char *label = NULL);
 bool talk(Obj *obj);
 bool perform_talk(Actor *actor, const char *label = NULL);

 bool attack();

 bool push_start();
 bool pushFrom(Obj *obj);
 bool pushFrom(sint16 rel_x, sint16 rel_y);
 bool pushFrom(MapCoord target);
 bool pushTo(Obj *obj, Actor *actor);
 bool pushTo(sint16 rel_x, sint16 rel_y, bool push_from=PUSH_FROM_PLAYER);
 // [U6 orig] Move-command destination rule of the original (move_dest_blocked 0x3143B / can_move_to 0x25D7F /
 // objs_support_at 0x309C0). See nuvie_advance reverse/notes/movement.md.
 bool u6_objs_support_at(uint16 x, uint16 y, uint8 z);
 bool u6_move_dest_passable(uint16 x, uint16 y, uint8 z);
 bool u6_move_dest_blocked(MapCoord from, uint8 dir); // [U6 orig] 0x3143B (dir = original 0..7 index)
 bool u6_telekinesis_move(Obj *obj, sint16 dx, sint16 dy); // [U6 orig] 0x23E67's move (plan 109i-42 §173): true moved
 bool u6_container_accepts(Obj *dest, Obj *src); // [U6 orig] 0x2F739
 bool u6_use_spent = false;      // plan 118: a Use has spent its points, its 0x18F86 / 0x12C6C (0x35F43) are to come
 unsigned u6_use_gen = 0;        // (the model's generation then)
 void u6_use_paid();
 void u6_use_tail(bool ending);
 void u6_move_map(MapCoord from, MapCoord to, sint16 dx, sint16 dy); // [U6 orig] cmd_move 0x3151B map record
 bool u6_move_inv_start(Obj *obj); // [U6 orig] cmd_move 0x3151B inventory record: 0x3190B-0x3196C
 void u6_move_inv_quantity(const std::string &str, bool escaped); // [U6 orig] 0x30A4E answer
 uint16 u6_quantity_answer(const std::string &str, bool escaped, uint16 units); // [U6 orig] 0x2F895 + 0x30A4E
 void u6_move_inv_ask_target();
 void u6_move_inv_target(Obj *obj, Actor *actor, const MapCoord *loc); // [U6 orig] 0x31971-0x31F2D
 bool u6_actor_available(Actor *a, const char *site = "?"); // [U6 orig] 0x1EE03 (plan 109i-30: the view image)
 MapCoord u6_centre_loc(); // [U6 orig] ds:2C56/2C58 on the selected actor's level (plan 109i-41a-2)
 std::string u6_name(Obj *o); // [U6 orig] 0x1D15C + "%s": the name with ds:049D (plan 109i-39)
 std::string actor_text_name(Actor *a); // U6: 0x1D15C (U6Actor::u6_name, plan 109i-42 §157); other games: get_name
 void u6_move_inv_end(bool prompt);
 bool u6_inv_waiting_quantity() { return u6_inv_move && u6_inv_asking_qty; }
 // [U6 orig] the original has no drag-and-drop (0x16399: a press is the only event, plan 28 22.1); a nuvie drag
 // of an object held by a party member becomes the keyboard Move with the dropped-on target
 U6DragResult u6_drag_check(Obj *src, Obj *dest1 = NULL, Obj *dest2 = NULL);
 U6DragResult u6_drag_inv_check(Obj *src, Obj *hit_obj, Obj *shown_cont, Actor *view_actor = NULL);
 U6DragResult u6_drag_inv(Obj *src, Actor *view_actor, Obj *hit_obj, Obj *shown_cont, bool up_icon);
 U6DragResult u6_drag_actor(Obj *src, Actor *a);
 U6DragResult u6_drag_doll(Obj *src, Actor *a); // plan 32: a drop on a doll = Ready (another member's: Move, then Ready)
 U6DragResult u6_drag_target_check(Obj *obj, Actor *a); // plan 34: a held object (u6_drag_check) or a map object (Get)
 U6DragResult u6_drag_get_check(Obj *obj, Actor *a);
 U6DragResult u6_drag_get(Obj *obj, Actor *a, bool doll);
 Obj *u6_drag_get_run(Obj *obj); // the keyboard Get on a dragged map object's square; the record it took if the leader holds it (go on), else NULL
 Obj *u6_get_select(MapCoord coord); // [U6 orig] cmd_get's square selection (0x30FA1-0x30FEC, 0x2FFA9)
 void u6_drag_move(Obj *src, Actor *target_actor, Obj *target_obj);
 bool u6_ready(Obj *obj);
 bool u6_e70d_shown_holder(Actor *holder); // plan 109 §513 3d
 void u6_ready_slotless(Actor *h, Obj *o); // plan 109 §513 C2a-2 // [U6 orig] Ready 0x1E69B (plan 28 24)
 bool u6_unready(Obj *obj); // [U6 orig] Unready 0x1E988 (plan 28 25)
 bool u6_unready_cut(int r); // plan 112j: the same on a number whose record is outside the main list
 void u6_doll_cut_pick(int r); // plan 112j: the inventory doll's pick of such a number
 U6DragResult u6_drag_map_check(Obj *src);
 U6DragResult u6_drag_map(Obj *src, uint16 x, uint16 y, uint8 z);
 U6DragResult u6_drag_map_obj_check(Obj *obj); // plan 33: a map object dropped on a map square = Move
 U6DragResult u6_drag_map_obj(Obj *obj, uint16 x, uint16 y, uint8 z, uint8 sub_x = 8, uint8 sub_y = 8);
 static sint8 u6_press_dir(sint16 rx, sint16 ry); // [U6 orig] 0x146A9 relative to the reference point (plan 37)
 static void u6_dir_step(sint8 d, sint16 &dx, sint16 &dy); // the one-square step of direction d (0 N .. 7 NW; -1: 0,0)
 bool u6_get(MapCoord coord); // [U6 orig] cmd_get 0x30F85 for a map square
 bool u6_get_rec(Obj *r, MapCoord coord); // [U6 orig] 0x30F85 from the record on (plan 109 §513 W6-1b-6a-2c-1)
 void u6_city_alarm(); // [U6 orig] 0x2CAFE ("Stop Thief!!!")
 void set_u6_drop_command(bool v) { u6_drop_cmd = v; }
 bool u6_drop_instant; // test hook only (u6_selftest_drop / u6_selftest_drag*): land without the flight animation
 bool u6_drop_waiting_quantity() { return u6_drop_active && u6_drop_asking; }
 bool u6_drop_select(Obj *obj); // [U6 orig] cmd_drop 0x30B6A up to the quantity
 void u6_drop_quantity(const std::string &str, bool escaped);
 void u6_drop_ask_location();
 void u6_drop_target(const MapCoord *loc); // [U6 orig] 0x30C3B-0x30D51
 void u6_drop_land(); // [U6 orig] 0x30D56-0x30F6C, at the end of U6DropEffect

 void solo_mode(uint32 actor_num);
 bool party_mode();
 bool toggle_combat();

 bool ready(Obj *obj, Actor *actor = NULL);
 bool unready(Obj *obj);

 bool drop_start();
 bool drop_select(Obj *obj, uint16 qty = 0);
 bool drop_count(uint16 qty);
 bool perform_drop();
 void set_drop_from_key(bool closing_gumps) { drop_from_key = closing_gumps; }
 void set_u6_drop_key_panel(bool v) { u6_drop_key_panel = v; } // §219x: the keyboard D's panel switch (one shot)
 bool u6_icon_command = false; // [U6 orig] plan 109i-42 §220d: a command-bar icon (0x141E1 writes no focus), one shot around try_selected_action's newAction
 void u6_icon_prompt_focus(int prev); // §220d
 bool drop(Obj *obj, uint16 qty, uint16 x, uint16 y);
 bool drop(uint16 x, uint16 y) { return(drop(drop_obj, drop_qty, x, y)); }
 void set_drop_target(uint16 x, uint16 y) { drop_x = sint32(x); drop_y = sint32(y); }
 bool can_move_obj_between_actors(Obj *obj, Actor *src_actor, Actor *target_actor, bool display_name = false);
 void display_not_aboard_vehicle(bool show_prompt = true);
 void display_move_text(Actor *target_actor, Obj *obj);
 bool can_get_to_actor(Actor *actor, uint16 x, uint16 y);
 bool using_control_cheat() { return in_control_cheat; }
 void set_control_cheat(bool control_cheat) { in_control_cheat = control_cheat; }
 bool is_looking_at_spellbook() { return looking_at_spellbook; }
 unsigned long long u6_look_panel_version = 0;
 void u6_prepare_inventory_member(Actor *reader);
 View *u6_look_prev_view = NULL;   // plan 109 §513 3e: 0x302F7's saved 04C0 (the view before the spell list)
 bool u6_spellbook_look_end();     // plan 109 §513 3e: 0x302F7:172-175 (classic U6)
 void set_looking_at_spellbook(bool looking) { looking_at_spellbook = looking; }

 bool rest();
 bool rest_input(uint16 input);

 void cast_spell_directly(uint8 spell_num);
 bool can_target_icon(); // Target the actor or container tile in inventory and party view

 // these are both for mouse-using convenience
 void walk_to_mouse_cursor(uint32 mx, uint32 my);
 // [U6 orig] mouse walking from the map (plan 47): ds:B6D9 the last direction input, ds:04C6/04C8 the walk target
 // square and ds:0527/0529 the pointer square it was taken at (all -1 = none, B6D9 starts 0).
 sint8 u6_b6d9;
 sint16 u6_tx, u6_ty, u6_ptx, u6_pty;
 sint8 u6_held_override; // U6_SELFTEST: -1 = SDL mouse state, 0/1 = whether a left or right button is held
 // [U6 orig] a direction prompt read with ds:04BE = 0 (Wind Change 0x25427, Telekinesis 0x24000, pick/shovel
 // 0x3466A, telescope 0x35187): a map press is 0x146A9 against the reference ds:04CA/04CB - the view centre, or the
 // object for Telekinesis (plan 49). pending: a script asked for a direction, set when the prompt opens.
 bool u6_press_dir_input, u6_press_dir_pending, u6_dir_ref_set;
 sint16 u6_dir_ref_x, u6_dir_ref_y;
 void u6_press_dir_begin();
 void u6_press_dir_end();
 bool u6_buttons_held();
 void u6_walk_target_reset() { u6_tx = u6_ty = -1; }
 // [U6 orig] ds:B6A3/B6A5 (plan 102b): the pixel of the last map press, or the top-left pixel of the square a target was
 // taken at with the keyboard (0x16399), in the 11x11 view (square i = pixels 16i..16i+15, the leader's centre 0x58).
 // Talk, Look, Get, Move and Use turn the selected party member towards it (0x146A9 -> 0x263D4). Original screen only.
 sint16 u6_cursor_px, u6_cursor_py;
 bool u6_cursor_active();
 // [U6 orig] 0x1641C-0x16423 (plan 109 §513 4b-3q1): every poll of a key read with a button down copies the mouse there
 sint16 u6_right_px = 0x58, u6_right_py = 0x58; // the last right press (a command run on the release took its 0xA9 there)
 bool u6_held_read() const;
 void u6_held_poll(bool fresh = false); // fresh: called for the press itself (04BC 1)
 void u6_held_direction();
 void u6_press_ref(sint16 &cx, sint16 &cy);
 // [U6 orig] 0x16125 (plan 109 §513 4b-3q3): with 0492 2 on 0x92 / 0x90 every call writes B6A3 / B6A5 = the cursor's cell
 bool u6_focus2_frame();                  // ... and 0x1297E(1) erases the panel's cursor
 bool u6_focus2();                        // 0492 is 2, whatever nuvie shows
 void u6_panel_pixel(bool enter = false); // 0x16125(0) / (1); enter: 0x16125(2), the table's pixel
 void u6_panel_cell_pixel(int c, int r, bool enter = false);
 bool u6_release_acts = false;            // a button's release is handled: nuvie's action of a press (the original polls the held button after it)
 struct U6PressPixel { // a command run after its press: its own pixel while it runs, then the last held one again
  Event *e; sint16 x, y; bool on;
  U6PressPixel(Event *ev) : e(ev), x(0), y(0), on(false) {}
  void take(sint16 px, sint16 py) { on = true; x = e->u6_cursor_px; y = e->u6_cursor_py; e->u6_note_cursor(px, py); }
  ~U6PressPixel() { if(on) e->u6_note_cursor(x, y); }
 };
 void u6_note_cursor(sint16 px, sint16 py) { if(u6_cursor_active()) { u6_cursor_px = px; u6_cursor_py = py; } }
 void u6_note_cursor_square(uint16 x, uint16 y, uint8 z);
 bool u6_in_dir_prompt(); // a direction prompt the original reads with ds:04BE = 0 (no target): B6A3 is not written
 void u6_face_cursor();
 bool u6_aboard_use_refused(Obj *obj, Actor *actor); // [U6 orig] 0x35785 (plan 109i-42 §211)
 void u6_selected_xy(int *x, int *y); // [U6 orig] roster[2C54]'s X/Y (plan 109i-42 §217b)
 bool u6_spellbook_opens(Obj *obj); // [U6 orig] 0x302F7's spellbook test (plan 109i-42 §217b)
 void u6_walk_target_update(sint16 px, sint16 py, bool new_press);
 int u6_walk_sample(uint32 mx, uint32 my, bool sample_new, bool &walk_new, sint8 delay_override = -1);
 void multiuse(uint16 wx, uint16 wy);

 void alt_code(const char *cs);
 bool u6_cast_reading() const; // plan 109 §513 4b-3o3: a Cast spell's target / direction read waits in 0x17099
 void u6_cast_read_poll();     // its 0x16399 flush and 0x154AE's cell, when 0xB6BE is the window
 void u6_raw_page(bool down); // plan 109 §513 C3-1b: the raw codes 0x95 / 0x96
 int u6_alt_digit(SDL_Keycode k); // plan 109 §513 W2: an Alt digit during the Look wait - -1 none, 0 collected, else the code
 void u6_key_question(uint8 c);  // plan 113a: Ctrl-E 0x05 / Ctrl-R 0x12 / Ctrl-S 0xAA
 uint8 u6_question_focus = 0; // (0492 when it was asked: 1 the map cursor, 2 the inventory's, 3 another; 0 none)
 void u6_question_end(bool yes);
 void u6_raw_code(uint16 c);       // plan 109 §513 W6-1a: a raw code 128..255 (a BIOS character)
 void u6_rest_guard_cancel();
 bool u6_rest_guard_key(const SDL_Event *event, GUI_Widget *locked);
 bool u6_gui_alt_key(const SDL_Event *ev, GUI_Widget *locked); // plan 109 §513 W6-1b-1a: the GUI's Alt-digit decoder
 void u6_raw_char(uint16 c, const char *str);                 // its character, by the waiting reader
 bool u6_raw_panel(uint16 c, int *tk_member = NULL, bool use_key_read = false);          // 0x17099's own codes (true: handled in the read)
 void u6_raw_party_view();                                    // 0x17134 -> 0x171B7
 void u6_raw_member(int d, int *tk_member = NULL);             // 0x17178 / 0x1715C
 bool u6_raw_view(View *v, int *tk_member = NULL);            // plan 109 §513 W6-1b-2a: 0x1713C / 0x17154
 bool u6_raw_view_known(View *v, int member, std::string &why);
 bool u6_raw_root(int rec, bool reset_row = true);           // plan 109 §513 W6-1b-3a: E709 = rec, 0x1E272 (0x171E4 also 07CE = 0)
 void u6_burn_out_torch(Obj *obj, Actor *holder); // plan 112k R8: 0x1E8B6's lit torch
 void u6_guard_1e8b6(Obj *obj);
 bool u6_drop_map_contained(Obj *o); // plan 109 §513 R2b-2c-5 B1
 bool u6_inv_at_to() const { return u6_inv_move && !u6_inv_asking_qty; } // plan 109 §513 R2b-2c-5 M1 (test only): the inventory Move's To read
 Actor *u6_member_04b3();                                     // plan 109 §513 W6-1b-4a: roster[04B3] (04C0's view's member)
 bool u6_raw_up();                                            // 0x171AF
 int u6_up_record();                                          // 0x171CB: the container root's place word as a record (-1 a map record)
 bool u6_tk_own_root(int rec, int member);                     // plan 109 §513 4b-3n1: rec is member's actor or a container it holds
 bool u6_raw_ready(bool ready);                               // plan 109 §513 W6-1b-4a: 0x171F4 / 0x171FB
 Obj *u6_raw_ready_obj(bool ready);                           // its record test: B6B3's object, or NULL (traced, W6-1b-4b)
 void u6_raw_repeat();                                        // plan 109 §513 W6-1b-6a-1: 0x17109
 bool u6_raw_spell_page(uint16 c);                            // plan 109 §513 W6-1b-5a: 0xA2..0xA5
 void u6_raw_direction_key();
 void u6_cast_list_return(uint16 c);                          // plan 109 §513 W6-1a-2a: 0x259E6's test of a returned key
 void u6_cast_repeat();                                        // PB-4b-5c-5d-2: 0x17109 in the Cast list's read
 void u6_cast_map_open();                                        // PB-4b-5c-5c: the icon's list opened with 0492 1
 void u6_cast_given(int member);                                 // PB-4b-5c-5c: 0x8E with the square set by the map cursor (member: a digit's, else -1)
 bool u6_tk_supplied();                                          // PB-4b-5c-5c: Telekinesis with 0x25495's argument 1
 sint8 u6_list_given = -1;                                       // PB-4b-5c-5c: during u6_cast_given's / u6_cast_supply's target_spell: 0492 there
 void u6_cast_supply();                                          // PB-4b-5c-5c-2b: 0x259E6's [bp-4] = 1 with the pick words as they stand
 static bool u6_list_raw_key(SDL_Keycode sym);                   // PB-4b-5c-5c-2b: a key the Cast list returns raw
 bool u6_cast_extended_key(const SDL_Keysym &key);
 bool u6_cast_mouse(uint8 own);                                  // PB-4b-5c-5c-2b / 5d-1: a press in the Cast list's read
 bool u6_look_list_mouse(uint8 own);
 bool u6_ench_inv = false;                                      // PB-4b-5c-5d-4c-2: Enchant's list read with the inventory over the list (04C0 0x92)
 bool u6_ench_switched() const;                                 // (that state while Enchant's read waits)
 bool u6_ench_cursor = false;                                   // PB-4b-5c-5d-4c-1: the map cursor shown for Enchant's list at 0492 1 (hidden when it closes)
 bool u6_ench_focus1_key(const SDL_Event *event);              // PB-4b-5c-5d-4c-1: Enchant's list keys with 0492 1 (true: taken)
 int u6_ench_0492() const;                                      // PB-4b-5c-5d-4a: 0492 in that read when known (the target given in the Cast's list), else -1
 int u6_obj_press_cx = 5, u6_obj_press_cy = 5;                 // PB-4b-5c-5d-4d: a spell's object read ended by a map press with the map cursor shown (0492 1):
 bool u6_obj_press_map = false, u6_obj_press_inv = false;      // (PB-4b-5c-5d-4e: _inv - the inventory cursor shown: 0492 2)
 bool u6_ench_inv_read = false;                                // (5d-5: that read took the inventory's GUI focus - released at its end)
 sint8 u6_ench_start2 = -1;                                     // PB-4b-5c-5d-5: Enchant dispatched at 0492 2 (1: on the inventory, 0: another panel)
 void u6_ench_focus_commit();                                   // (5d-4e: the Cast end's commit flag from the list's 0492)
 bool u6_ench_own_read() const;
 void u6_ench_focus2_tab();                                     // PB-4b-5c-5d-4e: TAB in Enchant's list at 0492 2 under 04C0 0xA1
                                // its cell (0493 / 0494) before nuvie moved the cursor
 void u6_ench_set0492(sint8 v);                                 // (Enchant's list: the 0492 its keys write)
 sint8 u6_ench_read0492 = -1;                                    // PB-4b-5c-5d-4b: 0492 left by Enchant's own target read, -1 not known
 bool u6_ench_keys_traced = false;                              // (its key stop traced once per list)
 bool u6_ench_read() const;                                      // PB-4b-5c-5d-3c: Enchant's spell list waits (0x2498C)
 int u6_ench_spell(int rec);                                     // 0x249CA: EBB6[rec], -1 not a spell nuvie knows (traced)
 void u6_ench_return(uint16 c);                                  // 0x249AA's test of the code the read returned
 bool u6_ench_mouse(uint8 own);                                  // a press in it
 void u6_cast_list_raw(uint16 c);                             // W6-1a-2a: a raw code in the Cast icon's list
 bool u6_cast_foreign = false;                                // plan 109 §513 W6-1a-2b-1: 04C0 switched away from 0xA1 in the Cast list
 bool u6_cast_foreign_key(const SDL_Event *event);            // W6-1a-2b-1: a key read by 0x16399 with 0492 = 0 there
 bool u6_alt_text_owned = false;                               // plan 109 §513 W6-2: Alt digits decoded here (Windows' own char follows)
 bool u6_key_has_high_text();                                 // W6-2: the KEYDOWN's own TEXTINPUT is a CP437 high byte
 const char *u6_key_text();                                   // W6-2: the KEYDOWN's own TEXTINPUT (NULL: none queued)
 int u6_key_ascii(const SDL_Event *ev, bool shifted_fallback = false); // plan 109 §513 W6-1a-2b-2: the key's BIOS ASCII (-1 none)
 void u6_cast_foreign_code(uint16 c);                         // W6-1a-2b-2: a 0x17099 code after a switch in the Cast list
 int u6_cast_focus = 0;                                       // plan 109 §513 W6-1a-2b-3a: ds:0492 in that read (1: the map cursor)
 sint8 u6_cast_0492 = 0;                                     // PB-4b-5b: the Cast's ds:0492 at its dispatch (0x25495): entry key 3 / icon the idle focus, the list's writes
 int u6_mdir = -1; // [U6 orig] plan 109 §513 W6-1b-6a-2c-3b: a latched map Move's direction read focus (1 map, 2 inventory, 0 none; -1 off)
 void u6_mdir_inv_enter();       // W6-1b-6a-2c-3b-2: 0492 = 2's Enter (0x1595D gives 0 for a Move: the read goes on)
 void u6_mdir_panel_code(int code); // PB-4b-5c-5b-12: a panel code with 0492 2 (a press, Enter)
 bool u6_mdir_code_key(const SDL_Event *event); // PB-4b-5c-5b-14: 27A9's panel keys in Move's direction read (false: returned)
 bool u6_mdir_panel_key(const SDL_Event *event); // PB-4b-5c-5b-12: the keys with 0492 2 on the stats / the party list
 void u6_mdir_inv_tab();         // 0492 = 2 -> 1
 void u6_mdir_inv_off();         // space / ESC: 0x16125(0), 0492 = 0
 bool u6_mdir_inv_key(SDL_Keysym key); // the inventory cursor's other keys (InventoryView::KeyDown)
 sint8 u6_cast_cx = 5, u6_cast_cy = 5;                        // W6-1a-2b-3a: ds:0493 / 0494 (the cursor's cell, 0..10)
 void u6_cast_focus_close(bool keep0492 = false);             // W6-1a-2b-3a: 0492 = 0, the cursor hidden (keep0492: no 0492 write - PB-4b-5b)
 void u6_cast_inv_open();                                     // plan 109 §513 W6-1a-2b-3b-1: 0492 = 2, the inventory cursor
 void u6_cast_inv_enter();                                    // W6-1a-2b-3b-1: its Enter (0x16125(2), 0x1595D, 0x15747)
 void u6_cast_inv_tab();                                      // W6-1a-2b-3b-1: its TAB (0x16125(0), 0492 = 1)
 void u6_cast_stats_enter();                                  // plan 109 §513 W6-1a-2b-3b-2: the stats cursor's Enter (0x158F7)
 void u6_read_stats_cursor_save();                                  // W6-1a-2b-3b-2: the stats button kept as the shared 0499 / 049A
 void u6_cast_up();                                           // plan 109 §513 W6-1a-2b-4b: 0x9F in the Cast list
 void u6_latch_complete();                                    // plan 109 §513 W6-1b-6a-2: the latch's 0x8E ends the target read
 void u6_read_panel_cursor_show(int c, int r);                      // W6-1a-2b-3b-2: 0492 = 2's cursor on the shown panel at 0499 / 049A
 bool u6_text_char(const SDL_Event *ev, GUI_Widget *locked);  // W6-2: a composed character as its CP437 byte                                 // plan 109 §513 W6-1c-2: B6D9's direction key, queued first
 bool u6_look_raw(uint16 c);                                  // plan 109 §513 W6-1b-1b-i: a code inside the Look wait
 void u6_look_refresh();                                      // its 0x13A67
 int u6_alt_len() const { return alt_code_len; }               // (test only)
 void alt_code_input(const char *in);
 void clear_alt_code() { alt_code_str[0] = '\0'; alt_code_len = 0; u6_tk_alt_partial = false; }
 void u6_tk_drop_alt() { if(u6_tk_alt_partial) clear_alt_code(); }
 bool alt_code_teleport(const char *location_string);
 void alt_code_infostring();
 void alt_code_teleport_menu(uint32 selection);
 bool alt_code_teleport_to_person(uint32 npc);

 void wait();
 void set_ignore_timeleft(bool newsetting) { ignore_timeleft = newsetting; }
 EventInput *get_input() { return &input; }
 // These cursor methods are use to make sure Event knows where the cursor is
 // when objects are selected with ENTER. (since MapWindow and InventoryView
 // may each independantly show/hide their own cursors)
 void moveCursorToMapWindow(bool ToggleCursor = false);
 void moveCursorToInventory();
 void u6_idle_map_cursor(); // [U6 orig] plan 109i-42 §220a: the idle TAB's map cursor (0x16D89, ds:0492 0 -> 1)
 bool u6_hidden_attack_key(bool tab);
 bool u6_prompt_was_hidden = false; // [U6 orig] §220h: the hidden state the last endAction cleared
 int u6_drop_cx = 5, u6_drop_cy = 5; // plan 129: the map cursor's cell (0493 / 0494) as "Drop-" left it
 bool u6_drop_src_hidden = false; // §220h: Drop's object picked with no cursor (0492 0 kept by 0x30B6A), past the quantity
 bool u6_spell_hidden = false; // PB-4b-5c-1: a focus-0 spell's target read started with no cursor (until TAB / its end)
 sint8 u6_tk_focus = -1; // [U6 orig] 0x23EB2: interactive Telekinesis target, 0 hidden, 1 map, 2 panel, -1 untracked
 bool u6_tk_opening = false;
 int u6_tk_dir_rec = -1; // [U6 orig] B6B3 before 0x24031
 // [U6 orig] plan 114c: Telekinesis and Move read B6B3 again after their direction read; F keys, digits, the panel's buttons and cells
 // change it meanwhile. rec0: at the read's start (NO_DIR_REC: no such read), changed: the new one if it differs at the end
 enum { NO_DIR_REC = -2 };
 int u6_dir_rec0 = NO_DIR_REC, u6_dir_rec_changed = NO_DIR_REC;
 void u6_dir_panel_tail(int code, int c, bool icon, bool up, bool mapf, bool no_cursor, bool spell2);
 bool u6_take_dir_rec(int &rec, Actor *&a, Obj *&o, bool &known); // true: another record; known false: nuvie has nothing for it
 bool u6_move_033a_asked(); void u6_move_end_033a();
 void u6_dir_rec_move(Actor *a, Obj *o, const MapCoord &to);      // 0x1B26F(B6B3)
 bool u6_tk_panel_input(const SDL_Event *event);
 void u6_tk_panel_fallback();
 bool u6_tk_panel_ready();
 bool u6_tk_key_ready();
 bool u6_tk_alt_ready();
 bool u6_tk_raw_direction();
 bool u6_tk_raw_repeat(); // 4b-3p: 0x17109 in Telekinesis's target read
 bool u6_tk_raw_panel(uint16 code);
 void u6_tk_panel_move(View *panel, int dx, int dy, int dir);
 bool u6_tk_panel_enter(View *panel, SDL_Keycode sym);
 bool u6_tk_returned_key(const SDL_Event *event, int &dir, int &code);
 bool u6_tk_target_key(const SDL_Event *event);
 bool u6_tk_return(int dir);
 bool u6_tk_member_key(int code, SDL_Keycode sym, int button = -1);
 bool u6_tk_member_ready(int code, int member, bool oob_ok = false);
 bool u6_tk_view_code(int code);
 void u6_tk_member_action(int code, int member, SDL_Keycode sym, bool clear_miss);
 bool u6_tk_mouse(uint8 own);
 bool u6_spell_location_ready(int rec, int x, int y, bool square, uint16 &level, uint8 spell = 0x15);
 void u6_spell_location_resume(int rec, int x, int y, uint16 level, sint8 return_focus);
 bool u6_spell_pick_cell(int cx, int cy, uint8 spell = 0x15);
 bool u6_spell_location_end(int rec, int x, int y, int map_dark = -1, sint8 return_focus = -1, int dir = -1, int cx = -1, int cy = -1, uint8 spell = 0x15);
 void u6_tk_panel_erase(View *panel);
 void u6_tk_reset();
 bool u6_spell_dir_hidden = false; // PB-4b-5c-3a: a spell's direction read (04BE 0) with no keyboard cursor (0497 0)
 bool u6_shared_cell(int &cx, int &cy) const { cx = u6_sdir_cx; cy = u6_sdir_cy; return u6_cell_known; }
 int u6_shared_range() const { return u6_sdir_range; }
 int u6_0497_get() const { return u6_0497; } // PB-4b-5c-3b-1 (the test op u6-0497, read-only)
 bool u6_spell_dir_focus = false; // PB-4b-5c-3b-1: the map focus (0492 1) in a spell's direction read, its cell 0493 / 0494 below
 // [U6 orig] 0x16DCB / 0x16B23: idle and spell directions share the screen cell, even after ESC.
 bool u6_cell_known = false; // logical coordinates are valid
 void u6_store_cell(int cx, int cy);
 int u6_sdir_cx = 5, u6_sdir_cy = 5;
 sint8 u6_sdir_range = 7; // ds:0495
 void u6_seed_cell();
 void u6_move_cell(int dx, int dy);
 void u6_spell_step_cell(int dx, int dy, bool screen = true);
 void u6_place_cell();
 bool u6_spell_dir_inv = false; // PB-4b-5c-3b-2a: the inventory focus (0492 2, 04C0 0x92) in a spell's direction read
 bool u6_spell_dir_retained = false; // PB-4b-5c-3b-2b-3: 0492 still 2 on party (0x171B7) or stats (0x1713C)
 bool u6_idle_stats_cursor(int dir = -1);
 bool u6_idle_stats();
 bool u6_idle_party();
 void u6_sdir_stats_cursor(int c, bool show); // 0x16125 on stats, including the restored panel at the Cast's end
 void u6_sdir_stats_enter();             // 0x158F7 with 04BE 0
 void u6_sdir_map_focus(bool show);      // 0x12AD9 / 0x169C7: show the retained cell or leave focus hidden
 enum U6PanelRead { U6_WIND_DIR, U6_TK_TARGET, U6_TK_DIR };
 bool u6_cast_panel_start(U6PanelRead read);
 void u6_cast_panel_cursor(View *panel, bool draw = true); // draw: 0x16125(1), else the pixels only
 void u6_panel_button_pixels(int c) { u6_cursor_px = 0xB0 + 0x10 * c; u6_cursor_py = 0x58; } // [U6 orig] 0x161DB
 void u6_spell_inv_open(bool from_map, bool tk_target);
 void u6_sdir_inv_open(bool from_map);    // PB-4b-5c-3b-2a: TAB from 0492 0 (16399.c 91-93) or from the map focus (216-229)
 bool u6_sdir_inv_active();               // PB-4b-5c-3b-2a: that read still open
 void u6_sdir_inv_left(bool read_open);   // PB-4b-5c-3b-2a: its focus taken away by a nuvie route with no original key (no commit)
 void u6_sdir_inv_enter();                // PB-4b-5c-3b-2b: its Enter (0x1595D with 04BE 0)
 const char *u6_sdir_inv_cell(bool doll, int x, int y); // PB-4b-5c-3b-2b-2: that Enter on a cell (0xA7 / 0xA8 / 0xA0); a stop's text or NULL
 const char *u6_dir_cell_do(bool doll, int rec); // PB-4b-5c-5b-11: 0x15B43-0x15C23 on the record picked (Enter, a press)
 bool u6_sdir_inv_key(SDL_Keysym key);    // PB-4b-5c-3b-2a: its keys but the directions (InventoryView::KeyDown)
 bool u6_spell_dir_keep_pick = false; // PB-4b-5c-3b-1: the read's returned key keeps B6AF / B6B1 (cancelAction's clear skipped)
 bool u6_instrument_read();
 void u6_instrument_return(SDL_Keycode key);
 void u6_use_read_combat(InventoryView *iv);
 bool u6_scroll_read_return(bool well, uint16 code);
 bool u6_use_read_panel_key(const SDL_Event *event);
 int u6_spell_panel_action(int ch, int fkey, int button = -1);
 bool u6_sdir_panel_key(const SDL_Event *event); // PB-4b-5c-3a / 3b-1: a panel key of the logical view (a traced stop, 3c)
 int u6_spell_dir_key(SDL_Keycode ds, int &ddx, int &ddy);
 void u6_spell_dir_return(); // PB-4b-5c-3b-1: the direction read's returned key (not 0x80)
 bool u6_spell_hidden_key(const SDL_Event *event); // PB-4b-5c-1: its keys (true: taken)
 bool u6_prompt_no_cursor = false; // [U6 orig] plan 109i-42 §220c: a Look / Talk / Drop prompt whose cursor space / ESC hid (ds:0492 = 0)
 bool u6_drop_location_prompt(); // §220h
 int u6_inv_root = 0; // [U6 orig] plan 109i-42 §220m: ds:E709 - the record (actor number / object record) whose inventory the panel last drew (0x1E2B5, the container moves 0x171D9 / 0x171E1); BSS 0 at start, kept by a reload
 void u6_note_inventory_root(bool drawn_over = false); // §220m: call when the shown inventory changes (W6-1b-2a': or is drawn over the Look panel)
 bool u6_empty_inventory_pick(); // [U6 orig] §220n: an empty grid / doll slot picked in a command prompt (B6B3 -1); true if handled
 int u6_pick_x = 0, u6_pick_y = 0; // [U6 orig] plan 109i-42 §220o: ds:B6AF / B6B1, the last picked square (BSS 0 at start; -1 after a Cast's choice)
 bool u6_cast_icon = false;
 bool u6_talk_cmd = false; // [U6 orig] plan 109i-42 §274: a Talk command's 0x142B4 09A8 still due
 bool u6_talk_redirect = false; // plan 109 §513 2b C3b: a shrine / statue talk (the speaker is its quality actor)
 bool u6_talk_seance = false;   // plan 109 §513 2b C3b: the Seance's talk (0x24CF0: no Talk name prints)
 bool u6_seance_talk(Actor *actor); // plan 109 §513 2b C3b: 0x24DA2-0x24DC5
 bool u6_rest_song = false; // §274: the Rest command's 0x142F8 09A8 still due
 void u6_rest_song_end(); // §220o: the current Cast came from the command-bar icon (ds:0492 left as it was, not 3)
 void u6_set_pick(int x, int y) { if(game_type_u6()) { u6_pick_x = x; u6_pick_y = y; } }
 // [U6 orig] plan 109i-42 §244 (S14 step 1): ds:B6B3, the last picked record or row (BSS 0 at start: entry 0x10000 zeroes
 // DS:322E..EDF9; -1: a pick or a key that gave none). Written by the map and panel picks and the keys, read by the commands
 int u6_pick_rec = 0;
 MapCoord u6_look_at; // [U6 orig] plan 124: the picked square of the Look that runs (B6AF / B6B1)
 Obj *u6_look_first = NULL; // the thing picked when Look moved on to another record (tiles 0x4DC / 0x4DD)
 void u6_prompt(); // [U6 orig] plan 124: the prompt with its line break
 void u6_look_and_end(Obj *obj); // a Look at a thing without a pick (a double click): its search, the prompt
 bool u6_latch_pending = false; // [U6 orig] plan 109 §513 W6-1b-6b-1: ds:0578 left set - the next command read is 0x8E
 bool u6_use_stale = false; // [U6 orig] plan 109 §513 W6-1b-6b-2b-2: the potion / orb read ended by 0xA9 - the helper goes on with the words as they are
 int u6_pick_dark = 0; // [U6 orig] §246: ds:B6DF, 0x15747's black view tile (BSS 0)
 bool u6_map_pick_query(int x, int y, int z, int &rec, int &dark);
 bool u6_pick_is_black(uint16 x, uint16 y, Obj *obj); // plan 128: 0x15747's test, the picked square alone
 Obj *u6_pick_ignored(int x, int y, int z, Obj *found); // plan 128
 void u6_cursor_screen(); // plan 129: 0x1297E(1) after a taken step of the map cursor or a TAB
 int u6_cursor_focus();
 int u6_tab_before(const SDL_Event *e); // (-1: no TAB)
 void u6_tab_after(int before, unsigned screens);
 Obj *u6_look_part(int x, int y, int z); // plan 129
 bool u6_look_unseen(Actor *actor); // plan 131 U4
 Actor *u6_pick_man(int x, int y, int z, Actor *found); // plan 128: of several on the square the one 0x2B8E1 names
 bool u6_map_pick_rec(int x, int y, int z); // 0x15747's map branch on the model (kept when the model cannot say: false)
 void u6_pick_command(char cmd); // §246: Get 0x30F85 / Use 0x35809 / Look 0x302F7's own B6B3 changes on the model
 bool game_type_u6();
 void u6_place_look_cursor();
 bool u6_look_panel_key(const SDL_Event *event, GUI_Widget *locked);
 bool u6_look_panel_shown();
 bool u6_look_list_tab(Actor *reader);
 void u6_look_panel_enter(SpellView *sv);
 void u6_look_panel_move(int dir);
 bool u6_look_panel_shortcut(const SDL_Keysym &key);
 void u6_look_panel_code(uint16 code);
 int u6_read_panel_key_code(const SDL_Keysym &key, bool shifted_fallback = false);
 void u6_look_list_focus(uint8 focus);
 bool u6_look_list_map_pick();
 bool u6_look_list_party_pick(uint8 slot);
 uint8 u6_look_list_0492 = 0; // [U6 orig] plan 109 §513 W6-1b-6b-3b: ds:0492 at the Look's spell-list read (0 / 1 map / 2 inventory)
 bool u6_use_first_hidden = false, u6_use_first_free = false, u6_enter_pick = false; // [U6 orig] §220p: Use's first read ended hidden / free; a map-cursor Enter pick
 bool u6_use_target_prompt(); // §220p: Use's key / lockpick / potion / orb target read
 void u6_use_target_entry(); // §220p: called by request_input
 void u6_prompt_hide_cursor(); // §220d/f/p
 // [U6 orig] plan 109 S14a: 0x16125(0)'s 0x15747 call with the inventory focus (ds:0492 2, 04C0 0x92) - B6B3 / B6AF /
 // B6B1 / B6DF from the inventory cursor cell. values(): false when nuvie cannot say (no model, cursor hidden, ...)
 bool u6_panel_cursor_values(int &rec, int &px, int &py, bool need_shown = true);
 // [U6 orig] plan 109 S14b-1: the command common end 0x142CA -> 0x14303 -> 0x16125(0) -> 0x145D3 (Cast, Talk, Look,
 // Get, Drop, Move, Use, Rest): u6_cmd_focus2 = the command's last read ended with 0492 still 2
 bool u6_cmd_focus2 = false;
 bool u6_cmd_sdir_retained = false; // PB-4b-5c-3b-2b-3: direction read ended at 0492 2, apply the shared cell to EBAB
 // [U6 orig] 0x3A205 / 0x3A386: the saved entry focus and the guard read.
 uint8 u6_rest_entry_focus = 0;
 bool u6_rest_guard_read = false;
 bool u6_rest_guard_live();
 void u6_rest_guard_close();
  bool u6_rest_guard_screen(); // plan 126 G17: 0x3A3CD
 void u6_rest_guard_return(uint16 code);
 void u6_rest_guard_map_pick(const MapCoord &loc);
 bool u6_rest_focus2 = false; // S14b-3: 0x3A1DD's 0492 at the Rest start was 2
 // S14b-2: a prompt inside the command - 0492 != 0 -> 0x16125(0), 0492 = new (only 2 keeps the inventory focus)
 void u6_focus2_erase(int new_0492) { int r, x, y; if(u6_cmd_focus2 && u6_panel_cursor_values(r, x, y, false)) u6_panel_cursor_commit(r, x, y); if(u6_cmd_focus2) u6_oob_icon_restore(false); u6_cmd_focus2 = new_0492 == 2; }
 // S14b-2: 0x30A4E's quantity read - 0x16125(0) with B6B3 and 0492 saved and put back after the read (B6AF / B6B1 /
 // B6DF keep the erase's values)
 void u6_quantity_erase() { int saved = u6_pick_rec; bool f = u6_cmd_focus2; u6_focus2_erase(0); u6_pick_rec = saved; u6_cmd_focus2 = f; }
 void u6_cmd_complete() { int r, x, y; if(u6_cmd_focus2 && u6_panel_cursor_values(r, x, y, false)) u6_panel_cursor_commit(r, x, y); if(u6_cmd_focus2) u6_oob_icon_restore(false); u6_cmd_focus2 = false; }
 void u6_panel_cursor_commit(int rec, int px, int py);
 void u6_command_checkpoint(); // plan 109 §513 2b-1: 0x13C64's top (0x13A67 on ds:033A) before the next command is read   // 0x16125(0) (plan 109 §513: a doll slot left drawn as a grid cell)
 bool u6_command_read_ready();
 void u6_prompt_flush();
 bool u6_prompt_hold(); bool u6_turn_wait(); bool u6_press_waits();
  bool u6_bare_update; // plan 126 (test only): update() called alone, no frame around it - no turns to wait for
 int u6_lv_area = -1, u6_lv_loc = -1, u6_lv_rec = -1, u6_lv_px = -1, u6_lv_py = -1; Obj *u6_lv_obj = NULL; bool u6_lv_ok = false;
 void u6_panel_cursor_erase() { int r, x, y; if(u6_panel_cursor_values(r, x, y)) u6_panel_cursor_commit(r, x, y); u6_oob_icon_restore(); }
 void u6_oob_icon_restore(bool need_shown = true); // plan 109 §513 W6-1b-2b-1: 0x16125(0)'s command icon with 04B3 past the roster (false: 0492 2 kept by a command, nuvie's cursor hidden)
 void u6_end_1e272(Actor *a, const char *what); // plan 109 §513 W6-1b-2b-2b-2: Ready's / Unready's end 0x1E272(roster[04B3]), E709 kept
 bool u6_oob_gate(Obj *obj, Actor *h, Actor *a, bool ready); // plan 109 §513 W6-1b-2b-2b
 bool u6_oob_clear_stop(const char *cmd, int n = -2);        // (n: the 04B3 kept; -2 = the current u6_oob)
 void u6_move_count_current(const char *site);            // plan 109 §513 R2b-2c-2: 0x1D998(ds:3533[04B3]) with 04B3 as it is now                   // plan 109 §513 2b C3a: Drop / Move's E6F9 + 04B3 write
 void u6_note_mouse_event(const SDL_Event *e, sint32 x, sint32 y); // plan 109 §513 W6-1b-2b-2a: ds:3416's snapshot from a mouse event
 // S14b-4: 0x16125(0) from outside a prompt (the solo key 0x1408B, party mode 0x13B62): the idle focus, else a command's
 void u6_focus_clear(); // S14d: 0x14090
 void u6_erase_any() { int r, x, y; if(mode == EQUIP_MODE && input.select_from_inventory && u6_panel_cursor_values(r, x, y)) { u6_panel_cursor_commit(r, x, y); u6_oob_icon_restore(); }
   else if(u6_cmd_focus2) { if(u6_panel_cursor_values(r, x, y, false)) u6_panel_cursor_commit(r, x, y); u6_oob_icon_restore(false); } }
 bool u6_key_cmd = false; // S14a: a command key (A / C / D / G / M / U / T / L / R), not an icon or the mouse
 void u6_prompt_free_cursor(); // §220f/p
 // [U6 orig] plan 109 §513 PB-4a: Pickpocket's object read 0x17099 (24235.c 59-79) - its result as the original leaves it:
 // u6_pp_8e = the read returned 0x8E, B6B3 = u6_pick_rec; u6_pp_ok false when a write of B6B3 during the read was not modelled
 // (nuvie's object then stands); u6_pp_res = a result not yet taken by the script (u6_pickpocket_read)
 bool u6_pp_8e = false, u6_pp_ok = true, u6_pp_res = false;
 bool u6_pp_read() const;
 bool u6_pickpocket_result(bool &is_8e, int &rec);
 bool u6_pp_key(const SDL_Event *event);
 static bool u6_modifier_only(SDL_Keycode sym);
 void u6_pp_unknown();
 void u6_pp_panel_key(int ch, int fkey);
 void u6_pp_star();
 void u6_pp_stats_enter();
 void u6_pp_stats_button(int b); // plan 109 §513 PB-4b-4b-3: 0x158F7's code for the stats button b, by 0x17099
 void u6_pp_row_enter(int x); // plan 109 §513 PB-4b-2b-2
 void u6_pp_party(); // plan 109 §513 PB-4b-2c
 void u6_pp_map_on(bool centre); // plan 109 §513 PB-4b-3a
 void u6_pp_map_tab(); // plan 109 §513 PB-4b-3a
 void u6_pp_map_end(const MapCoord &loc, Actor *a); // plan 109 §513 PB-4b-3b / 4a: the read's end on a square / member
 // [U6 orig] plan 109 §513 PB-4b-4a: the mouse in Pickpocket's read - 0x15D54 with 04BE 1 (R0 the map, R1 the command icons, R3 the
 // rest; R2 the panel: the widgets). u6_mouse_fresh = 04BC (the left / right buttons were all up before this event);
 // u6_pp_mouse_own = the SDL buttons whose press the hook took (their release is taken too)
 bool u6_mouse_fresh = false, u6_pp_mouse_claimed = false;
 bool u6_b64f_80 = false; // [U6 orig] PB-4b-5c-5b-2a: ds:B64F == 0x80, the last fresh press was a walk or a direction
 bool u6_press_80 = false; // (the rule at that press; the route that walks / answers takes it over)
 bool u6_press_code_80();
 bool u6_eye_mouse(uint8 own); // plan 109 §513 PB-4b-5c-5b-16: Wizard Eye's reads
 void u6_note_prompt_cell(); // PB-4b-5c-5b-18
 sint8 u6_eye_dir();
 sint8 u6_eye_poll();
 bool u6_eye_reads(); // PB-4b-5c-5b-17
 void u6_eye_key(const SDL_Keysym &key);
 bool u6_eye_char(int ch, int fkey);
 void u6_eye_raw(uint16 c);
 // [U6 orig] plan 109 §513 PB-4b-5c-5b-19: ds:0492 in Wizard Eye's reads (0, 1, 2), its cell u6_sdir_cx / cy; u6_eye_0492: the Cast's 0492 as its list
 // left it (-1 unknown); u6_eye_read: the eye's reads say the Cast's 0492 at its end
 sint8 u6_eye_focus = 0, u6_eye_0492 = -1;
 bool u6_eye_read = false;
 void u6_eye_begin(bool reads);
 void u6_eye_end();
 void u6_eye_show();
 void u6_eye_move(sint8 d);
 bool u6_eye_focus_key(int ch);
 sint8 u6_key_direction(const SDL_Keysym &key);
 bool u6_peer_read = false; // plan 125: the Peer spell waits for its key
 bool u6_peer_key(const SDL_Keysym &key, char ascii);
 int u6_peer_panel_enter(); // plan 127
 void u6_leave_cross(); // [U6 orig] plan 128
 bool u6_cross_noted = false; int u6_noted_cx = 5, u6_noted_cy = 5; // the cell before nuvie moved its cursor to a press
 void u6_peer_focus(sint8 focus);
 void u6_peer_end();
 void u6_eye_enter();
 void u6_eye_panel(uint16 code);
 void u6_open_inv_panel(InventoryView *iv, int slot);
 bool u6_loop_mouse(uint8 own); // plan 109 §513 PB-4b-5c-5b-7: the command loop's presses off the map, the icons and the panel
 bool u6_party_arrow_mouse(uint8 own);
 bool u6_first_target_mouse(uint8 own);
 void u6_press_pass();
 bool u6_dir_read(); // a direction prompt's read on the original's screen (04BE 0)
 bool u6_dir_mouse(uint8 own);
 bool u6_dir_mouse_off(uint8 own); // PB-4b-5c-5b-9: its fresh presses off the map
 bool u6_dir_mouse_panel(sint16 x, sint16 y); // PB-4b-5c-5b-10 / 5b-11: the panel's buttons, arrows, the list, the inventory's cells
 void u6_dir_return(); // a direction read ends by a code that is not 0x80
 bool u6_walk_read(); // the command loop's read is running
 bool u6_walk_press(); // a button held on the map since a 0x80 press
 bool u6_walk_resume(); // the command loop's poll with a button held since a 0x80 press
 // [U6 orig] PB-4b-5c-5b-5: the BIOS keyboard buffer while the mouse walk's polls give a code - the last key (0x39C2C(1) empties it)
 bool u6_walk_polled();
 bool u6_keep_key(const SDL_Event *e);
 bool u6_fresh_key; // plan 126: a key just pressed is being dispatched (no auto-repeat): a step takes no pace
 void u6_kept_give(bool drained);
 void u6_kept_drop() { u6_kept.clear(); u6_kept_alt.clear(); u6_kept_n = u6_kept_text = 0; }
 std::vector<SDL_Event> u6_kept, u6_kept_alt; // the key's events; Alt's digits before the third
 uint8 u6_kept_n = 0, u6_kept_text = 0; // the keys in the buffer (15 at most); the next TEXTINPUT: 1 the kept key's, 2 a lost key's
 uint32 u6_idle_since = 0; // the ticks since when the command loop has been idle, 0 = not idle
 bool u6_dir_answered = false; // a held button answered a direction read since the last mouse event
 uint8 u6_pp_mouse_own = 0;
 bool u6_scroll_read_key(const SDL_Keysym &key, char ascii);
 uint8 u6_use_read_mouse_own = 0;
 bool u6_use_read_mouse(const SDL_Event *e, bool routable, GUI_Widget *locked);
 uint16 u6_use_read_mouse_panel(sint16 x, sint16 y, bool guard, bool cast = false);
 bool u6_pp_mouse(const SDL_Event *e, bool routable);
 void u6_pp_mouse_discarded(const SDL_Event *e);
 static bool u6_pp_obj_zone(sint16 x, sint16 y); // plan 109 §513 PB-4b-4b-1: 0x15747's object rectangles (04C0 0x92)
 bool u6_panel_obj_hit(sint16 x, sint16 y, int &rec, int &px, int &py);
 bool u6_pp_obj_hit(sint16 x, sint16 y, int &rec, int &px, int &py); // plan 109 §513 PB-4b-4b-2: 0x1E4B7 / 0x1E55E's B6B3 / B6AF / B6B1 (false: unknown)
 void u6_pp_mouse_panel(sint16 x, sint16 y);
 void u6_pp_mouse_stats(sint16 x, sint16 y); // plan 109 §513 PB-4b-4b-3: 0x158F7 by the mouse
 void u6_pp_mouse_list(sint16 x, sint16 y); // plan 109 §513 PB-4b-4b-4: 0x1585F by the mouse
 static bool u6_ordinary_ground_command(EventMode command);
 bool u6_ordinary_ground_read();
 bool u6_plain_key(const SDL_Event *e); // plan 113s S3
 bool u6_first_prompt(); // §220c: the first-level object prompt of Look, Talk or Drop (0x1421B -> 0x17099)
 bool u6_prompt_key(const SDL_Event *event); // §220c: true if the key was taken

 void toggleFpsDisplay();
 void close_gumps();
 bool do_not_show_target_cursor;
 bool dont_show_target_cursor();
 bool input_really_needs_directon();
 void quitDialog();
 void saveDialog();
 void gameMenuDialog();
 bool actor_exists(Actor *a);

/* FIXME: Some of the above (action) functions can be removed from public, so
   that we don't need to check for WAIT mode in all of them. */
 protected:

 inline Uint32 TimeLeft();

 uint16 callback(uint16 msg, CallBack *caller, void *data);
 bool handleSDL_KEYDOWN (const SDL_Event *event);
 const char *print_mode(EventMode mode);
 void try_next_attack();

};


#endif /* __Event_h__ */
