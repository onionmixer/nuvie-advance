/*
 *  Event.cpp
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

#include <cassert>
#include <cstring>
#include "SDL.h"

#include "nuvieDefs.h"
#include "U6misc.h"
#include "Configuration.h"
#include "Game.h"
#include "GameClock.h"
#include "MapWindow.h"
#include "U6UseCode.h"
#include "MsgScroll.h"
#include "TileManager.h"
#include "ActorManager.h"
#include "Actor.h"
#include "U6Actor.h"
#include "U6ObjList.h"
#include "U6ObjListBridge.h"
#include "U6PastDS.h"
#include "U6Search.h"
#include "U6Combat.h"
#include "Weather.h"
#include "SoundManager.h"
#include "Converse.h"
#include "Player.h"
#include "Party.h"
#include "Book.h"
#include "ViewManager.h"
#include "PortraitView.h"
#include "TimedEvent.h"
#include "InventoryView.h"
#include "InventoryWidget.h"
#include "PartyView.h"
#include "ActorView.h"
#include "CommandBar.h"
#include "Event.h"
#include "Script.h"
#include "script/U6DosKey.h"
#include "U6objects.h"
#include "Effect.h"
#include "EffectManager.h"
#include "NuvieIOFile.h"

#include "SaveManager.h"
#include "Magic.h"

#include "GUI_YesNoDialog.h"
#include "GameMenuDialog.h"

#include "views/InventoryWidget.h"
#include "Keys.h"
#include "SpellView.h"

#include "FpsCounter.h"
#include "DollWidget.h"

using std::string;

EventInput_s::~EventInput_s() {
  if (target_init) delete target_init;
  if (str) delete str;
  if (loc) delete loc;
}

void EventInput_s::set_loc(MapCoord c) {
  if ((type == EVENTINPUT_MAPCOORD || type == EVENTINPUT_MAPCOORD_DIR) && loc != 0) delete loc;
  loc = new MapCoord(c);
}

Event::Event(Configuration *cfg) {
  config = cfg;
  clear_alt_code();
  active_alt_code = 0;
  alt_code_input_num = 0;

  game = Game::get_game();
  gui = NULL;
  obj_manager = NULL;
  map_window = NULL;
  scroll = NULL;
  clock = NULL;
  player = NULL;
  view_manager = NULL;
  usecode = NULL;
  magic = NULL;
  u6_magic_prompt=0;u6_magic_focus_token=0;u6_magic_view_version=0;u6_pp_prompt=false;
  u6_magic_content_version=0;
  u6_magic_prompt_generation=0;u6_magic_prompt_view=NULL;
  drop_obj = NULL;
  ts = 0;
  drop_qty = 0;
  drop_x = drop_y = -1;
  rest_time = 0;
  u6_rest_gather_owner = NULL;
  u6_rest_timer_owner = NULL;
  rest_guard = 0;
  push_obj = NULL;
  push_actor = NULL;
  drop_from_key = false;
  move_in_inventory = false;
  u6_inv_move = false;
  u6_inv_asking_qty = false;
  u6_inv_qty = 0;
  u6_inv_owner = NULL;
  u6_inv_src_oob = -1;
  u6_inv_src_slot = -1;
  u6_b6d9 = 0;
  u6_tx = u6_ty = u6_ptx = u6_pty = -1;
  u6_held_override = -1;
  u6_press_dir_input = u6_press_dir_pending = u6_dir_ref_set = false;
  u6_dir_ref_x = u6_dir_ref_y = 0;
  u6_cursor_px = u6_cursor_py = 0x58;
  u6_inv_preset_actor = NULL;
  u6_inv_preset_obj = NULL;
  u6_drop_cmd = false;
  u6_drop_active = false;
  u6_drop_asking = false;
  u6_drop_preset = false;
  memset(&u6_drop_l, 0, sizeof(u6_drop_l));
  u6_drop_instant = false;
  time_queue = game_time_queue = NULL;
  showingDialog = false;
  gamemenu_dialog = NULL;
  ignore_timeleft = false;
  in_control_cheat = false;
  looking_at_spellbook = false;
  using_pickpocket_cheat = false;
  do_not_show_target_cursor = false;
  config->value("config/input/direction_selects_target", direction_selects_target, true);

  mode = MOVE_MODE;
  last_mode = MOVE_MODE;

  fps_timestamp = 0;
  fps_counter = 0;

  scriptThread = NULL;
}

Event::~Event() {
  delete time_queue;
  delete game_time_queue;
}

bool Event::init(ObjManager *om, MapWindow *mw, MsgScroll *ms, Player *p, Magic *mg,
                 GameClock *gc, ViewManager *vm, UseCode *uc, GUI *g, KeyBinder *kb) {
  gui = g;
  obj_manager = om;
  map_window = mw;
  scroll = ms;
  clock = gc;
  player = p;
  view_manager = vm;
  usecode = uc;

  mode = MOVE_MODE;
  last_mode = MOVE_MODE;
  input.get_direction = false;
  input.get_text = false;
  cursor_mode = false;
  u6_fresh_key = false; u6_bare_update = false;
  input.target_init = NULL;

  time_queue = new TimeQueue;
  game_time_queue = new TimeQueue;
  magic = mg;
  keybinder = kb;

  fps_timestamp = clock->get_ticks();

  fps_counter_widget = new FpsCounter(game);
  gui->AddWidget(fps_counter_widget);
  fps_counter_widget->Hide();
  scriptThread = NULL;

  return true;
}

void Event::update_timers() {
  if(game->get_game_type()!=NUVIE_GAME_U6)
  {
    time_queue->call_timers(clock->get_ticks());
    game_time_queue->call_timers(clock->get_game_ticks());
    return;
  }
  U6ObjListBridge *b=U6ObjListBridge::get();
  const unsigned gen=b->generation(); const bool active=b->active(), guarded=b->effect_busy();
  uint32 now=clock->get_ticks();
  while(!b->effects_frame_refused() && time_queue->call_timer(now))
    if(guarded && (gen!=b->generation() || (active && !b->active()))) b->effects_note_refused();
  now=clock->get_game_ticks();
  while(!b->effects_frame_refused() && game_time_queue->call_timer(now))
    if(guarded && (gen!=b->generation() || (active && !b->active()))) b->effects_note_refused();
}

// [U6 orig] 0x154AE/0x39C2C: keyboard-zero sets ds:033E before the later mouse handler.
// Peek without consuming/reordering SDL's queue. A full modifier-only prefix is not proof of no keyboard input.
bool Event::u6_idle_input_poll()
{
  if(game->get_game_type() != NUVIE_GAME_U6) return true;
  if(!u6_bare_update && u6_prompt_hold()) return true; // [U6 orig] plan 126 G17: 0x145FD - a command just over: the others' turns before the next read
  SDL_PumpEvents();
  std::vector<SDL_Event> keys(8);
  for(;;)
  {
#if SDL_VERSION_ATLEAST(2, 0, 0)
    int n=SDL_PeepEvents(&keys[0], (int)keys.size(), SDL_PEEKEVENT, SDL_KEYDOWN, SDL_KEYDOWN);
#else
    int n=SDL_PeepEvents(&keys[0], (int)keys.size(), SDL_PEEKEVENT, SDL_KEYDOWNMASK);
#endif
    if(n<0) return true; // an observation error cannot establish keyboard-zero
    for(int i=0; i<n; ++i)
      switch(keys[i].key.keysym.sym)
      {
      case SDLK_LSHIFT: case SDLK_RSHIFT: case SDLK_LCTRL: case SDLK_RCTRL:
      case SDLK_LALT: case SDLK_RALT: case SDLK_CAPSLOCK:
#if SDL_VERSION_ATLEAST(2, 0, 0)
      case SDLK_LGUI: case SDLK_RGUI: case SDLK_NUMLOCKCLEAR: case SDLK_SCROLLLOCK:
#else
      case SDLK_LMETA: case SDLK_RMETA: case SDLK_LSUPER: case SDLK_RSUPER: case SDLK_NUMLOCK: case SDLK_SCROLLOCK:
#endif
        break;
      default: return true;
      }
    if((size_t)n<keys.size())
    {
      // [U6 orig] plan 109i-43: the rest owns the game (its own 0x1CB82 / 0x12C6C), the input loop is not running
      if(U6ObjListBridge::get()->rest_owner || U6ObjListBridge::get()->xray_owner || U6ObjListBridge::get()->view_owner) return true;
      // [U6 orig] plan 129: 0x15541's 033E = 1 stands before its 0x12C6C, which puts it back to 0. While nuvie's animations wait
      // (a dissolving screen: the original reads no key then) neither happens - a 1 left here moved the men at the turn's first pass
      if(game->anims_paused()) return true;
      U6ObjListBridge::get()->effect_input_idle();
      if(U6ObjListBridge::get()->effect_dispatch()==U6ObjListBridge::EFFECTS_REFUSED) return false;
      U6ObjListBridge::get()->palette_tick(); // [U6 orig] plan 109 S6-0: 0x15553 0x114D0 after 0x12C6C
      return true;
    }
    if(keys.size()>=65536) return true; // truncated/continually changing queue: retain the previous state
    keys.resize(keys.size()*2);
  }
}

/* [U6 orig] plan 109 §513 2b-1: the command loop 0x13C64 calls 0x13A67 before every command read (13C64.c:13-14): with
 * ds:033A set the status panel is drawn again. nuvie's counterpart: before each input event is dispatched and once a
 * frame, while a command can be read - MOVE_MODE / EQUIP_MODE, the user not paused (a flight / conversation), no
 * effect, rest or model operation running. The model's 033A (its writers test the synced status view) and nuvie's
 * own (ViewManager::u6_033a_if_shown, the shadow stopped) are consumed here */
/* [U6 orig] plan 126: the command loop is at its read (0x13C87 / 0x13C98): no command, talk, line input, wait or effect is on */
bool Event::u6_command_read_ready() {
  if (!game_type_u6() || (mode != MOVE_MODE && mode != EQUIP_MODE) || game->user_paused() || game->get_converse()->running()
      || scroll->is_talking() || scroll->is_input_open() || scroll->get_page_break())
    return false;
  if (u6_use_spent || (view_manager->get_portrait_view() && view_manager->get_portrait_view()->get_waiting())) // (u6_use_spent: plan 118, the Use's end is to come)
    return false;
  U6ObjListBridge *b = U6ObjListBridge::get();
  return !b->effect_busy() && !b->effects_frame_refused() && !b->rest_owner && !b->in_operation();
}

/* [U6 orig] plan 126: 0x14611 - ds:033B's prompt when the others' turns are over (usually printed by actor_update_all's end already) */
void Event::u6_prompt_flush() {
  if (scroll->u6_prompt_due && u6_command_read_ready() && !game->get_actor_manager()->turn_pending())
    scroll->u6_prompt_show();
}

/* plan 126: a command's end: the keys that came with it wait for the next read, after the turns and the prompt (0x39C2C: the last one) */
bool Event::u6_prompt_hold() {
  return (scroll->u6_prompt_due || game->get_actor_manager()->turn_pending()) && u6_command_read_ready()
         && !game->get_gui()->get_locked_widget(); // (a menu's own keys)
}

/* [U6 orig] plan 126: 0x145FD - the others' turns come when the command is over (a talk, a flight, a Use's end) */
bool Event::u6_turn_wait() {
  return scroll->u6_prompt_due && !u6_command_read_ready();
}

/* plan 126: a press of the button that came with the command's last key: the next command's, after the turns and the prompt */
bool Event::u6_press_waits() {
  SDL_Event e;
  return u6_prompt_hold() && SDL_PeepEvents(&e, 1, SDL_PEEKEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) == 1 && e.type == SDL_MOUSEBUTTONDOWN;
}

void Event::u6_command_checkpoint() {
  if (!game_type_u6() || (mode != MOVE_MODE && mode != EQUIP_MODE) || game->user_paused())
    return;
  // [U6 orig] plan 109 §513 W6-1b-1b-i: inside the Look wait 0x17099 runs 0x13A67 only after a code it handles (u6_look_raw)
  if (view_manager->get_portrait_view() && view_manager->get_portrait_view()->get_waiting())
    return;
  U6ObjListBridge *b = U6ObjListBridge::get();
  if (b->effect_busy() || b->effects_frame_refused() || b->rest_owner || b->in_operation())
    return;
  view_manager->u6_view_state_sync();
  if (b->take_033a())
    view_manager->u6_set_033a();
  view_manager->u6_panel_refresh();
  // [U6 orig] W6-1b-6b-1: the loop's next read takes the latch's 0x8E - in no table: "what?" (13C64.c 45-51); kept while the
  // scroll owns the input (no command read there yet)
  if (u6_latch_pending && !scroll->is_input_open() && mode != KEYINPUT_MODE && !u6_prompt_hold()) { // (plan 126: after the turns and the prompt)
    u6_latch_pending = false;
    u6_raw_code(0x8E);
  }
}

/* [U6 orig] plan 109 §513 W6-1b-2b-2a: the mouse struct ds:3416 as the input wait's poll (16399's FUN_3af3_009f) leaves it -
 * the event's own buttons and coordinates (x / y: the event's, scaled by GUI::HandleEvent before its SDL2 rewrite to the
 * current state). Called by GUI::HandleEvent before any routing: every dispatch path (Event::update, Game::update_once, GUI::Run),
 * after Event::update's checkpoint (0x13A67 draws with the struct before this event) */
void Event::u6_note_mouse_event(const SDL_Event *e, sint32 x, sint32 y) {
  view_manager->u6_mouse_begin(); // (normally done at the loop's start already)
  uint8 btn = view_manager->u6_mouse_btn;
  const uint8 old = btn & 3;
  if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
    const uint8 bit = e->button.button == SDL_BUTTON_LEFT ? 1 : e->button.button == SDL_BUTTON_RIGHT ? 2 : 0;
    btn = e->type == SDL_MOUSEBUTTONDOWN ? (btn | bit) : (btn & ~bit);
  } else if (e->type == SDL_MOUSEMOTION)
    btn = (uint8)(((e->motion.state & SDL_BUTTON_LMASK) ? 1 : 0) | ((e->motion.state & SDL_BUTTON_RMASK) ? 2 : 0));
  else
    return;
  view_manager->u6_mouse_note(btn, x, y);
  if (!(btn & 1) || (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT))
    map_window->u6_left_gesture(false); // (4b-3q1: the left gesture is over; MapWindow::MouseDown sets the new one)
  // [U6 orig] plan 109 §513 PB-4b-4a: 16399.c 38-53 - no button: 04BA = 04BC = 0; a button: 04BC = (04BA was 0), and on every such
  // poll B6A3 / B6A5 = the mouse x / y (3418 / 341A). Telekinesis checks routing first in u6_pp_mouse.
  u6_mouse_fresh = old == 0 && (btn & 3) != 0;
  u6_dir_answered = false;
  if (u6_mouse_fresh) { // [U6 orig] 0x16438: the press's own code (its route takes it over)
    u6_b64f_80 = false;
    u6_press_80 = u6_press_code_80();
    map_window->set_walking(false); // (PB-4b-5c-5b-8: a walk since an older press - its press route starts the new one)
  }
  if (e->type != SDL_MOUSEMOTION)
    u6_release_acts = e->type == SDL_MOUSEBUTTONUP;
  if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_RIGHT) {
    u6_right_px = view_manager->u6_mouse_x;
    u6_right_py = view_manager->u6_mouse_y;
  }
  if ((btn & 3) != 0 && game_type_u6() && u6_pp_read()) {
    u6_cursor_px = view_manager->u6_mouse_x;
    u6_cursor_py = view_manager->u6_mouse_y;
  }
}

/* [U6 orig] plan 109 §513 4b-3q1: a key read of 0x16399 is running - the command loop, a command's target, the Look wait, the
 * scroll's page break or line, the Cast list, a spell's target */
bool Event::u6_held_read() const {
  GUI *g = game->get_gui();
  if (game->user_paused() || g->get_block_input() || view_manager->gumps_are_active())
    return false;
  U6ObjListBridge *b = U6ObjListBridge::get();
  if (b->effect_busy() || b->effects_frame_refused() || b->rest_owner || b->in_operation())
    return false;
  GUI_Widget *locked = g->get_locked_widget();
  if (locked) {
    PortraitView *pv = view_manager->get_portrait_view();
    if (locked == (GUI_Widget *) scroll)
      return scroll->is_input_open() || scroll->get_page_break();
    return pv && locked == (GUI_Widget *) pv && pv->get_waiting();
  }
  // (4b-3q2: the Cast list and the other key redirects, the spells' target reads, the spellbook opened by Look)
  return mode == MOVE_MODE || mode == EQUIP_MODE || mode == ATTACK_MODE || mode == INPUT_MODE || mode == KEYINPUT_MODE
         || (mode == LOOK_MODE && looking_at_spellbook) || u6_ench_read() || u6_ench_switched();
}

/* [U6 orig] plan 109 §513 4b-3q1: 0x163FE-0x16423 - with a button down every poll copies the mouse to B6A3 / B6A5, before the
 * keyboard (0x1645E), whatever the region and whether the press is new. nuvie's own left gesture on the map (a click's Look, a
 * double click's Use, a drag) keeps its press pixel */
void Event::u6_held_poll(bool fresh) {
  if (!game_type_u6() || !(view_manager->u6_mouse_btn & 3) || !u6_cursor_active() || !u6_held_read()
      || map_window->u6_left_gesture((view_manager->u6_mouse_btn & 1) != 0 && (mode == MOVE_MODE || mode == EQUIP_MODE)))
    return;
  u6_cursor_px = view_manager->u6_mouse_x;
  u6_cursor_py = view_manager->u6_mouse_y;
  if (!fresh) // (the press itself: the press routes)
    u6_held_direction();
}

static int u6_queue_first(const std::vector<SDL_Event> &ours);
static bool u6_alt_number_key(const SDL_Keysym &key);

bool Event::u6_dir_read() {
  return u6_cursor_active() && mode == INPUT_MODE && input.get_direction && u6_in_dir_prompt();
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-4: the presses of a direction read that are no direction. A second button (04BC 0, 0x16416) is
 * no press, wherever it is (the held poll goes on: u6_held_direction); a fresh right press on the map with a right-click command is 0xA9 with 0x15747's pick (0x15DCD-0x15E98).
 * The others: u6_dir_mouse_off (off the map), the widgets */
bool Event::u6_dir_mouse(uint8 own) {
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  if (!(own & ((1 << SDL_BUTTON_LEFT) | (1 << SDL_BUTTON_RIGHT))))
    return false;
  const bool a9 = u6_mouse_fresh && (own & (1 << SDL_BUTTON_RIGHT)) && game->get_command_bar()->get_selected_action() != -1
                  && x >= 8 && x <= 0xA7 && y >= 8 && y <= 0xA7;
  if (u6_mouse_fresh && !a9)
    return u6_dir_mouse_off(own);
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  if (a9) {
    const uint8 z = player->get_actor()->get_z();
    const uint16 wx = WRAPPED_COORD(map_window->get_cur_x() + (x >> 4), z), wy = WRAPPED_COORD(map_window->get_cur_y() + (y >> 4), z);
    u6_set_pick(wx, wy);
    u6_map_pick_rec(wx, wy, z);
    u6_raw_repeat();
  }
  return true;
}

/* [U6 orig] 0x15DC6-0x15E27: a fresh press's code is 0x80 - the command loop or a direction prompt (04BE 0), the map's region,
 * a direction, not the right button with a right-click command (0xA9) */
bool Event::u6_press_code_80() {
  const bool prompt = u6_dir_read();
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  if (!u6_cursor_active() || (!prompt && mode != MOVE_MODE && mode != EQUIP_MODE && !map_window->u6_wizard_eye_active()) || x < 8 || x > 0xA7 || y < 8 || y > 0xA7
      || ((view_manager->u6_mouse_btn & 2) && game->get_command_bar()->get_selected_action() != -1))
    return false;
  sint16 cx = 0x58, cy = 0x58;
  if (prompt)
    u6_press_ref(cx, cy);
  return u6_press_dir((sint16)(x - cx), (sint16)(y - cy)) >= 0;
}

/* [U6 orig] ds:04CA / 04CB, the pixel a direction prompt's press is taken from: 0x58 for the view centre, or the byte
 * 0x58 + 16 * (object - view centre) - Telekinesis 0x24006-0x24022, Move's "To " 0x31623-0x31640 */
void Event::u6_press_ref(sint16 &cx, sint16 &cy) {
  cx = cy = 0x58;
  uint16 rx, ry;
  if (u6_dir_ref_set) {
    rx = (uint16) u6_dir_ref_x;
    ry = (uint16) u6_dir_ref_y;
  } else if (last_mode == PUSH_MODE && (push_obj || push_actor)) {
    rx = push_actor ? push_actor->get_x() : push_obj->x;
    ry = push_actor ? push_actor->get_y() : push_obj->y;
  } else
    return;
  uint8 z;
  map_window->get_level(&z);
  const sint16 wrap = (sint16)(WRAPPED_COORD(-1, z) + 1);
  sint16 dx = (sint16) WRAPPED_COORD(rx - (map_window->get_cur_x() + 5), z), dy = (sint16) WRAPPED_COORD(ry - (map_window->get_cur_y() + 5), z);
  if (dx >= wrap / 2) dx -= wrap;
  if (dy >= wrap / 2) dy -= wrap;
  cx = (sint16)((0x58 + 16 * dx) & 0xFF);
  cy = (sint16)((0x58 + 16 * dy) & 0xFF);
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b: in a direction prompt (04BE 0) a held button's poll on the map writes B6D9 (0x15DC6-0x15E27)
 * before 0x1643D drops its 0x80 (B64F != 0x80: the last fresh press was no direction and no walk). Not at the centre, not with the right button when
 * there is a right-click command (0x15DCD: ds:2CC5). Wind Change's "nowhere." sets the wind to it (0x2545C).
 * PB-4b-5c-5b-2a: with B64F 0x80 (held since a walk's or a direction's press) the code is returned and answers the read, but for the
 * direction of a blocked step (0x15E07: ds:17AE, d == B6D9). The command loop: u6_walk_resume
 * PB-4b-5c-5b-3: the command loop's polls (0x13C9D, 04BE 0) write B6D9 too, from the view centre; with B64F 0x80 the walk does
 * (Wizard Eye's: u6_eye_poll) */
void Event::u6_held_direction() {
  if (map_window->u6_wizard_eye_active())
    return;
  const bool prompt = u6_dir_read();
  if (!prompt && (u6_b64f_80 || map_window->u6_walking() || (mode != MOVE_MODE && mode != EQUIP_MODE) || game->get_gui()->get_locked_widget()))
    return;
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  if (x < 8 || x > 0xA7 || y < 8 || y > 0xA7) // ds:052B's region 0
    return;
  if ((view_manager->u6_mouse_btn & 2) && game->get_command_bar()->get_selected_action() != -1)
    return;
  sint16 cx = 0x58, cy = 0x58;
  if (prompt)
    u6_press_ref(cx, cy);
  const sint8 d = u6_press_dir((sint16)(x - cx), (sint16)(y - cy));
  if (d < 0 || (player->get_u6_walk_blocked() && d == u6_b6d9)) // (0x15E1E: no code, no write)
    return;
  u6_b6d9 = d;
  if (u6_b64f_80) {
    u6_dir_answered = true;
    SDL_Rect a = map_window->GetRect();
    map_window->select_target(a.x + x, a.y + y); // (as a press there)
  }
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-2b: the command loop's poll (0x13C9D) returns 0x80 for a button held since a walk's or a
 * direction's press (0x1643D-0x1645A), so the party walks on after a direction answer or a command given during a walk. The original
 * has no wait but the command's own turn (0x145FD); a command takes no time here, so one normal step's time passes first. Asked by
 * MapWindow::update while not walking */
bool Event::u6_walk_resume() {
  if (!u6_walk_read()) {
    u6_idle_since = 0;
    return false;
  }
  const uint32 now = clock->get_ticks();
  if (u6_idle_since == 0) {
    u6_idle_since = now ? now : 1;
    u6_walk_target_reset(); // (0x15735: the other reads' polls)
  }
  return u6_walk_press() && (sint32)(now - u6_idle_since) >= 125; // (Player::get_walk_delay's normal step)
}

bool Event::u6_walk_read() {
  return u6_cursor_active() && !map_window->u6_wizard_eye_active() && (mode == MOVE_MODE || u6_idle_party()) && u6_held_read() && !u6_latch_pending
         && !game->get_gui()->get_locked_widget(); // (a portrait or a page break: another read)
}

bool Event::u6_walk_press() {
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  return u6_b64f_80 && (view_manager->u6_mouse_btn & 3) && x >= 8 && x <= 0xA7 && y >= 8 && y <= 0xA7
         && (!(view_manager->u6_mouse_btn & 2) || game->get_command_bar()->get_selected_action() == -1);
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-5: the command loop's polls give the held button's 0x80 (0x15DC6-0x15E27: a direction, not the
 * blocked step's), so 0x1645A returns before the keyboard is read */
bool Event::u6_walk_polled() {
  if (map_window->u6_wizard_eye_active()) // (PB-4b-5c-5b-17: the eye's polls)
    return !map_window->u6_eye_end_pending && u6_b64f_80 && u6_eye_dir() >= 0;
  if (!u6_walk_read() || !u6_walk_press() || (!(view_manager->u6_mouse_btn & 2) && !map_window->will_walk_with_left_button()))
    return false;
  const sint8 d = u6_press_dir((sint16)(view_manager->u6_mouse_x - 0x58), (sint16)(view_manager->u6_mouse_y - 0x58));
  return d >= 0 && (map_window->u6_walk_first() || !player->get_u6_walk_blocked() || d != u6_b6d9);
}

// a key the BIOS gives a character or an extended code for (INT 16h AH 0 / 1: no F11 / F12)
static bool u6_bios_key(const SDL_Keycode k) {
  return (k > 0 && k < 0x100) || (k >= SDLK_F1 && k <= SDLK_F10) || (k >= SDLK_INSERT && k <= SDLK_UP) || (k >= SDLK_KP_DIVIDE && k <= SDLK_KP_PERIOD);
}

static bool u6_use_read_bios_key(const SDL_Keysym &key) {
  // The gameplay reader uses the legacy BIOS interface (no F11 / F12).
  if (key.sym == SDLK_F11 || key.sym == SDLK_F12)
    return false;
  const SDL_Scancode scan = key.scancode == SDL_SCANCODE_UNKNOWN ? SDL_GetScancodeFromKey(key.sym) : key.scancode;
  Uint16 word;
  return U6DosKey::bios_key(scan, key.mod, &word);
}

static bool u6_use_read_printable(const SDL_Keysym &key, char ascii) {
  // The scroll's ASCII helper leaves Ctrl/Alt chords as their base characters.
  return !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE)) && isprint((unsigned char) ascii);
}

/* [U6 orig] PB-4b-5c-5b-5: while the walk's polls give a code the keys stay in the BIOS buffer: 15, the later ones lost. The next read
 * (0x154AE, 0x39C2C with ds:04AB 1) empties it and returns the last key: only that one is kept. nuvie's own switches act at once */
bool Event::u6_keep_key(const SDL_Event *e) {
  if (e->type == SDL_KEYUP) {
    if (e->key.keysym.sym == SDLK_LALT || e->key.keysym.sym == SDLK_RALT)
      u6_kept_alt.clear();
    u6_kept_text = 0;
    return false;
  }
  if (e->type == SDL_TEXTINPUT && u6_kept_text) { // (the first text after its key, before the next key event: u6_key_text)
    if (u6_kept_text == 1)
      u6_kept.push_back(*e);
    u6_kept_text = 0;
    return true;
  }
  if (e->type != SDL_KEYDOWN && e->type != SDL_TEXTINPUT)
    return false;
  u6_kept_text = 0;
  const bool down = e->type == SDL_KEYDOWN;
  if (down && !u6_bios_key(e->key.keysym.sym))
    return false;
  if (!u6_walk_polled() && !U6ObjListBridge::get()->view_owner && !u6_prompt_hold()) // (plan 124: the telescope 0x35127 reads nothing after its direction)
    return false;
  std::vector<SDL_Event> key(1, *e);
  if (down) {
    switch (keybinder->GetActionKeyType(keybinder->get_ActionType(e->key.keysym))) {
      case TOGGLE_AUDIO_KEY: case TOGGLE_MUSIC_KEY: case TOGGLE_SFX_KEY: case TOGGLE_FPS_KEY: case TOGGLE_FULLSCREEN_KEY:
      case DECREASE_DEBUG_KEY: case INCREASE_DEBUG_KEY:
        return false;
      default: break;
    }
    u6_kept_text = 2;
    if (u6_alt_number_key(e->key.keysym)) { // (one character: u6_gui_alt_key)
      u6_kept_alt.push_back(*e);
      if (u6_kept_alt.size() < 3)
        return true;
      key.swap(u6_kept_alt);
      u6_kept_alt.clear();
    }
  }
  if (u6_kept_n >= 15)
    return true;
  u6_kept_n++;
  u6_kept.swap(key);
  if (down)
    u6_kept_text = 1;
  return true;
}

/* PB-4b-5c-5b-5: the first read without the walk's code - the kept key acts as a key pressed now, before the events after the one that
 * ended the walk. drained: SDL's queue is empty - a button SDL has up but the snapshot down was released without an event */
void Event::u6_kept_give(bool drained) {
  if ((u6_kept.empty() && u6_kept_alt.empty()) || U6ObjListBridge::get()->view_owner || u6_prompt_hold())
    return;
  if (drained && !u6_buttons_held())
    view_manager->u6_mouse_btn = 0;
  if ((map_window->u6_wizard_eye_active() ? map_window->u6_eye_end_pending : !u6_held_read()) || u6_walk_polled())
    return;
  std::vector<SDL_Event> key(u6_kept);
  key.insert(key.end(), u6_kept_alt.begin(), u6_kept_alt.end()); // (Alt's first digits: the GUI's decoder goes on with them)
  u6_kept_drop();
  u6_queue_first(key);
}

bool Event::update() {
  bool idle = true;
  game->get_map_window()->u6_effect_frame_begin();
  // timed
  update_timers();
  if(game->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->effects_frame_refused()) return false;

  if(game->get_game_type()==NUVIE_GAME_U6) view_manager->u6_mouse_begin(); // plan 109 §513 W6-1b-2b-2a: FUN_3af3_0000's first poll
  if(game->get_game_type()==NUVIE_GAME_U6) u6_kept_give(false);
  if(game->get_game_type()==NUVIE_GAME_U6) {
    u6_use_tail(false); // plan 118: a Use whose text, shot or script has ended since
    if(U6ObjListBridge::get()->effects_frame_refused()) return false;
    u6_prompt_flush();
  }
  if(!u6_idle_input_poll()) return false; // refused prefix: leave native input queued for the next frame
  // polled
  SDL_Event event;
  while (game_type_u6() ? (u6_kept_give(false), !u6_press_waits() && SDL_PollEvent(&event)) : SDL_PollEvent(&event)) {
    idle = false;
    if (game_type_u6() && u6_keep_key(&event)) // (PB-4b-5c-5b-5)
      continue;
    u6_use_tail(false); // plan 118: (the last event answered a Use's question)
    u6_command_checkpoint(); // [U6 orig] plan 109 §513 2b-1: 0x13A67 before the command read
    const int tab = u6_tab_before(&event);
    const unsigned screens = map_window->u6_screens;
    GUI_status result=gui->HandleEvent(&event);
    if(game->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->effects_frame_refused()) return false;
    switch (result) {
      case GUI_PASS :
        if (handleEvent(&event) == false) {
          game->quit();
          return false;
        }
        u6_tab_after(tab, screens);
        if(game->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->effects_frame_refused()) return false;
        if(!game->playing()) return false; // (plan 113a: the keys after a confirmed exit are not commands)
        break;

      case GUI_QUIT : game->quit();
        return false;

      default :
        u6_tab_after(tab, screens); // (a panel took it)
        if(game->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->effects_frame_refused()) return false;
        break;
    }
  }

  if (idle)
    gui->Idle(); // run Idle() for all widgets

  if (showingDialog) // temp. fix to show normal cursor over quit dialog
    game->set_mouse_pointer(0);

  if (game_type_u6()) u6_kept_give(true);
  u6_command_checkpoint(); // [U6 orig] plan 109 §513 2b-1: the panel redrawn before the next read, not at the next key only
  u6_held_poll(); // [U6 orig] plan 109 §513 4b-3q1: the next read's poll
  u6_release_acts = false;
  return true;
}

bool Event::game_type_u6() { return game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style(); }

bool Event::handleSDL_KEYDOWN(const SDL_Event *event) {
  // [U6 orig] PB-4b-5c-5d-4c-2: Enchant's list read (CAST_MODE here) with the inventory over the list - 0x16399's keys over the switched
  // panel as in the Cast's (u6_cast_foreign_key); the inventory takes Enter / TAB / the directions first (InventoryView, u6_cast_focus 2)
  if (u6_ench_switched() && event->key.keysym.sym == SDLK_TAB && (event->key.keysym.mod & KMOD_SHIFT)
      && !(event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))) {
    u6_ench_return(0); // (Shift+TAB: BIOS 0x10F, no table entry - returned raw at any 0492: "none")
    return true;
  }
  if (u6_ench_switched() && u6_cast_foreign_key(event))
    return true;
  // when casting the magic class will handle keyboard events
  if (mode == KEYINPUT_MODE) {
    const SDL_Keysym &key = event->key.keysym;
    SDL_Keycode sym = key.sym;
    ActionKeyType action_key_type = OTHER_KEY;

    // [U6 orig] plan 109i-42 §220o: the Cast icon leaves ds:0492 at 0 (the key C sets 3), so the list (04C0 = 0xA1) takes
    // only Enter, space / ESC, the directions and the page keys (0x16F4F-0x17044); another key returns raw to 0x259E6
    // (0x25A72-0x25AC6): B6AF == -1 -> "nothing"; else B6B1 == -1 -> EBB6[B6B3] (W6-1a-2a: u6_cast_list_return - a cell
    // past the page is the traced bug chain); else the cursor's spell (EBB3) cast as a map press does ([bp-4] = 1: no
    // redraw, no book writes) - the pick words not rewritten
    if (u6_cast_extended_key(key) || u6_cast_foreign_key(event))
      return true;
    if (game_type_u6() && u6_cast_icon && callback_target == (CallBack *) magic && magic->u6_choosing_spell()
        && (event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) == 0) {
      if (u6_list_raw_key(sym)) {
        u6_cast_list_return(0); // (W6-1a-2a: 0x259E6's test of a returned key, shared with the raw codes)
        return true;
      }
    }

    // [U6 orig] plan 109i-42 §188: at the Cast prompt (0x16693) every letter A-Z is a syllable - the list has no script yet,
    // so is_selecting_spell() was false and 'q' (always-available quit) never reached Magic. Unmodified letters / Backspace
    // go to Magic while it holds the key redirect in SELECT_SPELL; Ctrl / Alt combinations keep their bindings.
    const bool u6_typing = game->get_game_type() == NUVIE_GAME_U6 && callback_target == (CallBack *) magic
                           && magic->u6_choosing_spell() && (event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) == 0;
    const bool instrument = u6_instrument_read();
    const bool instrument_text = instrument && u6_use_read_printable(key, get_ascii_char_from_keysym(key));
    if (!instrument_text
        && !((magic->is_selecting_spell() || u6_typing) && ((sym >= SDLK_a && sym <= SDLK_z) || sym == SDLK_BACKSPACE))
        && !(!instrument && (magic->is_waiting_for_location() || last_mode == USE_MODE) && sym >= SDLK_1 && sym <= SDLK_9)) {
      ActionType a = keybinder->get_ActionType(key);
      action_key_type = keybinder->GetActionKeyType(a);
      switch (action_key_type) {
        default: if (keybinder->handle_always_available_keys(a)) return true;
          break;
      }
    }
    input.type = EVENTINPUT_KEY;
    input.key = sym;
    input.action_key_type = action_key_type;
    if (instrument) {
      if (!u6_use_read_bios_key(key) || u6_use_read_panel_key(event))
        return true;
      const int ascii = u6_key_ascii(event);
      // [U6 orig] 0x39C64: keypad 1-9 are extended; KP0 can return ASCII '0'.
      int digit = -1;
      if (!(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))) {
        if (sym == SDLK_KP_0 && (key.mod & KMOD_NUM))
          digit = SDLK_0;
        else if ((sym < SDLK_KP_DIVIDE || sym > SDLK_KP_PERIOD) && ascii >= '0' && ascii <= '9')
          digit = ascii;
      }
      u6_instrument_return(digit >= 0 ? digit : SDLK_UNKNOWN);
      return true;
    }
    // callback should return a true value if it handled the event
    if (action_key_type != CANCEL_ACTION_KEY && message(CB_DATA_READY, (char *) &input))
      return true;
    callback_target = 0;
    endAction(); // no more keys for you! (end KEYINPUT_MODE)
    keybinder->HandleEvent(event);
    return true;
  }

  if (u6_mdir_key(event))
    return true;
  if (u6_prompt_key(event))
    return true;

  SDL_Keymod mods = SDL_GetModState();
  // alt-code input
  // [U6 orig] plan 109 §513 W6-1c-2: in classic U6 the key's own modifiers too - a direction key put in for a raw 0x80
  // (KMOD_NONE, the keypad for the diagonals) while Alt is still held is no Alt digit
  if ((mods & KMOD_ALT) && (!game_type_u6() || (event->key.keysym.mod & KMOD_ALT))) {
    // [U6 orig] plan 109 §513 C3-1b: DOS Alt + three digits is a BIOS character - 0x16399 returns it raw in any of its
    // states (16399.c 27-29), so the digits also count with the panel cursor / a pending target (only 149 / 150 act there)
    if (mode == MOVE_MODE || (game_type_u6() && !game->is_new_style() && (mode == EQUIP_MODE || mode == INPUT_MODE
                                                                     || mode == ATTACK_MODE))) // (W6-1a: Attack's prompt)
      switch (event->key.keysym.sym) {
        case SDLK_KP_0:
        case SDLK_0: alt_code_str[alt_code_len++] = '0';
          break;

        case SDLK_KP_1:
        case SDLK_1: alt_code_str[alt_code_len++] = '1';
          break;

        case SDLK_KP_2:
        case SDLK_2: alt_code_str[alt_code_len++] = '2';
          break;

        case SDLK_KP_3:
        case SDLK_3: alt_code_str[alt_code_len++] = '3';
          break;

        case SDLK_KP_4:
        case SDLK_4: alt_code_str[alt_code_len++] = '4';
          break;

        case SDLK_KP_5:
        case SDLK_5: alt_code_str[alt_code_len++] = '5';
          break;

        case SDLK_KP_6:
        case SDLK_6: alt_code_str[alt_code_len++] = '6';
          break;

        case SDLK_KP_7:
        case SDLK_7: alt_code_str[alt_code_len++] = '7';
          break;

        case SDLK_KP_8:
        case SDLK_8: alt_code_str[alt_code_len++] = '8';
          break;

        case SDLK_KP_9:
        case SDLK_9: alt_code_str[alt_code_len++] = '9';
          break;
        default: keybinder->HandleEvent(event);
          return true;
      }
    if (alt_code_len != 0) {
      alt_code_str[alt_code_len] = '\0';
      if (alt_code_len == 3) {
        alt_code(alt_code_str);
        clear_alt_code();
      }
    }
    return true;
  }

  u6_fresh_key = game_type_u6() && event->key.repeat == 0; // plan 126: (an arrow held down keeps nuvie's pace)
  keybinder->HandleEvent(event);
  u6_fresh_key = false;

  return true;
}

void Event::target_spell() {
  input.type = EVENTINPUT_KEY;
  input.key = SDLK_RETURN; // only needed to overwrite old value so it isn't a number or backspace
  input.action_key_type = DO_ACTION_KEY;
  message(CB_DATA_READY, (char *) &input);
  callback_target = 0;
  endAction();
  doAction();
}

void Event::close_spellbook() {
  if (callback_target) {
    callback_target = 0;
    endAction();
  }
  cancelAction();
}

bool Event::handleEvent(const SDL_Event *event) {
  if (game->user_paused())
    return true;
  // plan 113a: an answer already given to Exit / Save / Restore comes before the next key
  if (event->type == SDL_KEYDOWN && input.get_text && scroll->has_input()
      && (active_alt_code == 0x1005 || active_alt_code == 0x1012 || active_alt_code == 0xAA)) {
    endAction();
    alt_code_input(scroll->get_input().c_str());
    if (!game->playing())
      return true;
  }

  switch (event->type) {
    case SDL_MOUSEMOTION: break;
    case SDL_MOUSEBUTTONDOWN: break;
    case SDL_KEYUP:
      if (event->key.keysym.sym == SDLK_RALT
          || event->key.keysym.sym == SDLK_LALT) {
        clear_alt_code();
      }
      break;

    case SDL_KEYDOWN: handleSDL_KEYDOWN(event);
      break;

    case SDL_QUIT : quitDialog();
      break;

    default: break;
  }

  if (input.get_text && scroll->has_input()) {
    if (active_alt_code) {
      endAction(); // exit INPUT_MODE
      alt_code_input(scroll->get_input().c_str());
    } else {
      doAction();
    }
  }
  return true;
}

void Event::get_direction(const char *prompt) {
//    use_obj = src;
  assert(mode != INPUT_MODE);
  set_mode(INPUT_MODE); // saves previous mode
  if (prompt)
    scroll->display_string(prompt);
  input.get_direction = true;
  u6_dir_rec_changed = NO_DIR_REC;
  u6_dir_rec0 = game_type_u6() && !game->is_new_style() ? u6_pick_rec : (int) NO_DIR_REC;

  moveCursorToMapWindow();
  map_window->centerCursor();
  map_window->set_show_cursor(false);
//    map_window->set_show_use_cursor(true); // set in moveCursorToMapWindow()
  if (do_not_show_target_cursor && direction_selects_target)
    map_window->set_show_use_cursor(false);
  input.target_init = new MapCoord(map_window->get_cursorCoord()); // depends on MapWindow size
  if (u6_press_dir_pending) { // a script's direction prompt (plan 49)
    u6_press_dir_pending = false;
    u6_press_dir_begin();
  }
  u6_cast_read_poll(); // [U6 orig] 4b-3o3: the read's entry flushes the line (16399.c 19-21) before its first key
}

/* [U6 orig] the direction prompts read with ds:04BE = 0 (plan 49): map presses become 0x146A9 directions against
 * the reference ds:04CA/04CB, and the pointer shows them (0x1483B). U6 original style, the classic view only. */
void Event::u6_press_dir_begin() {
  if (game->get_game_type() != NUVIE_GAME_U6 || !game->is_orig_style()
      || map_window->get_interface() != INTERFACE_NORMAL) {
    u6_dir_ref_set = false;
    return;
  }
  u6_press_dir_input = true;
  if (u6_dir_ref_set) // the pointer arrows from the object's square (on the view, as Telekinesis picks it)
    map_window->set_mousecenter(u6_dir_ref_x - map_window->get_cur_x(), u6_dir_ref_y - map_window->get_cur_y());
  else
    map_window->reset_mousecenter();
}

/* [U6 orig] the reference goes back to the view centre (Telekinesis 0x240E4/0x240E9, Move 0x31840). */
void Event::u6_press_dir_end() {
  if (u6_press_dir_input || u6_dir_ref_set)
    map_window->reset_mousecenter();
  u6_press_dir_input = false;
  u6_dir_ref_set = false;
}
/* This version of get_direction() doesn't show the cursor. */
void Event::get_direction(const MapCoord &from, const char *prompt) {
  get_direction(prompt);
  map_window->moveCursor(from.x - map_window->get_cur_x(), from.y - map_window->get_cur_y());
  input.target_init->x = from.x;
  input.target_init->y = from.y;
  if (input_really_needs_directon()) // actually getting a direction
  {
    if (!direction_selects_target)
      map_window->set_show_cursor(true);
    map_window->set_show_use_cursor(false);
    map_window->set_mousecenter(from.x - map_window->get_cur_x(), from.y - map_window->get_cur_y());
  }
}

void Event::get_target(const char *prompt) {
//    use_obj = src;
  assert(mode != INPUT_MODE);
  set_mode(INPUT_MODE); // saves previous mode
  if (prompt)
    scroll->display_string(prompt);
  input.get_direction = false;

  map_window->centerCursor();
  moveCursorToMapWindow();
}

void Event::get_target(const MapCoord &init, const char *prompt) {
  get_target(prompt);
  map_window->moveCursor(init.x, init.y);
}

/* Switch focus to MsgScroll and start getting user input. */
void Event::get_scroll_input(const char *allowed,
                             bool can_escape,
                             bool using_target_cursor,
                             bool set_numbers_only_to_true) {
  assert(scroll);
  if (!using_target_cursor) {
    assert(mode != INPUT_MODE);
    set_mode(INPUT_MODE); // saves previous mode
  }
  input.get_text = true;
  scroll->set_input_mode(true, allowed, can_escape, using_target_cursor, set_numbers_only_to_true);
//no need to grab focus because any input will eventually reach MsgScroll,
//    scroll->grab_focus();
}

void Event::get_inventory_obj(Actor *actor, bool getting_target) {
  bool owned=is_u6_magic_input();
  const bool u6_pp_cell = u6_prompt_cell; // (PB-4b-5c-5c-2c: the victim chosen by a press - the cell before it)
  u6_prompt_cell = false;
  const MapCoord u6_pp_mc = map_window->get_cursorCoord(); // (PB-4b-3a: the target read's cell in the view, 0493 / 0494)
  const sint16 u6_pp_cx = (sint16) WRAPPED_COORD(u6_pp_mc.x - map_window->get_cur_x(), u6_pp_mc.z), u6_pp_cy = (sint16) (u6_pp_mc.y - map_window->get_cur_y());
  if(owned && !u6_magic_prompt) u6_magic_prompt=view_manager->begin_u6_prompt();
  if (getting_target) {
    get_target("");
    moveCursorToInventory();
  } else if (!game->is_new_style())
    view_manager->set_inventory_mode();
  if (game->is_new_style()) {
    //view_manager->set_inventory_mode();
    if(owned) view_manager->open_u6_prompt_views(actor,u6_magic_prompt);
    else {
      view_manager->open_container_view(actor); //FIXME need to open container gump in pickpocket mode.
      view_manager->open_doll_view(actor);
    }
  } else {
    // [U6 orig] plan 109 §513 P1: a party-member target too (24235.c 48-53: E70D lo := B6B3, any actor) - shown as E70D's
    view_manager->get_inventory_view()->set_actor(actor, true, game_type_u6() && actor->is_in_party());
    // [U6 orig] plan 109 §513 2b-4b: Pickpocket 0x24358-0x24392 - E70D = the target, 0x1E2B5: its first page and list, the
    // doll drawn whole (the cursor trace gone), the status number
    if (game_type_u6() && view_manager->get_inventory_view()->get_inventory_widget()) {
      view_manager->u6_set_e70d(actor); // [U6 orig] plan 109 §513 2c-1: 0x2438E E70D = the target (PB-3: cleared at the end 0x2455E)
      if(owned) u6_pp_prompt = true;    // (PB-3: the script's end writes 04B3 / 033A - not the prompt's finish)
      // [U6 orig] plan 109 §513 PB-4b-3a: 24235.c 26-31 / 56-62 leave 0493 / 0494 where the target read put them (a panel TAB
      // shows the map cursor there, 16399.c 231-233); get_target centred nuvie's
      if(owned && getting_target) {
        if(u6_pp_cell) // [U6 orig] PB-4b-5c-5c-2c: 0x15DC6 - a press writes no 0493 / 0494
          map_window->moveCursorRelative(u6_prompt_cx - 5, u6_prompt_cy - 5); // (from get_target's centre)
        else
          map_window->moveCursor(u6_pp_cx, u6_pp_cy); // (window cells; outside the window: kept centred)
      }
      if(owned) { u6_pp_8e = false; u6_pp_ok = true; u6_pp_res = true; } // (PB-4a: the read's result, taken by the script)
      view_manager->get_inventory_view()->get_inventory_widget()->set_container(NULL);
      view_manager->u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x1E2B5 -> 0x1E272 (the cells before 0x1DF45's doll)
      view_manager->u6_status_number(false);
      view_manager->u6_e70f_capture();
      if(owned && magic && magic->u6_spell_focus0()) { // (PB-4b-5b: a Cast dispatched at 0492 0 too - Magic::cast's u6f0)
        // [U6 orig] plan 109 §513 PB-4b-5a: 24235.c 26-31 restore 0492 after the victim read and 60-62 set 0492 = 2 / 0x16125(1) only
        // when it is not 0 - a staff used at 0492 0 reads the object with no cursor: the state u6_pp_key's ESC leaves, without its
        // commit (B6B3 / B6AF / B6B1 the victim's); 0499 / 049A and 0493 / 0494 kept (16399.c 89-104: TAB -> 0492 2, the cursor)
        InventoryView *ivk = view_manager->get_inventory_view();
        ivk->set_show_cursor(false);
        if (gui->get_focused_widget() == ivk)
          ivk->release_focus();
        map_window->set_show_cursor(false);
        map_window->set_show_use_cursor(false);
        input.select_from_inventory = false;
        u6_prompt_no_cursor = true;
      } else if(owned)
        u6_panel_pixel(); // 0x243B9: 0x16125(1)
    }
  }
  if(owned) remember_u6_magic_prompt();
}

bool Event::is_u6_magic_input() const
{
  if(game->get_game_type()!=NUVIE_GAME_U6 || !magic) return false;
  bool casting=mode==CAST_MODE || mode==SPELL_MODE
      || ((mode==INPUT_MODE || mode==KEYINPUT_MODE) && (last_mode==CAST_MODE || last_mode==SPELL_MODE));
  return casting && (magic->is_waiting_for_inventory_obj() || magic->is_waiting_for_obj() || magic->is_waiting_for_location());
}

void Event::remember_u6_magic_prompt()
{
  if(!is_u6_magic_input()) return;
  if(!u6_magic_prompt) u6_magic_prompt=view_manager->begin_u6_prompt();
  u6_magic_prompt_view=view_manager->get_inventory_view();
  u6_magic_focus_token=gui->input_focus_generation();
  u6_magic_view_version=view_manager->u6_current_view_version();
  u6_magic_content_version=u6_magic_prompt_view->u6_actor_version();
  u6_magic_prompt_generation=U6ObjListBridge::get()->generation();
}

void Event::finish_u6_magic_prompt(bool close)
{
  if(!u6_magic_prompt) return;
  unsigned long long owner=u6_magic_prompt;u6_magic_prompt=0; // consume once, including nested cleanup
  const bool pp=u6_pp_prompt;u6_pp_prompt=false;
  view_manager->finish_u6_prompt_views(owner,close);
  InventoryView *view=u6_magic_prompt_view;u6_magic_prompt_view=NULL;
  if(game->is_new_style() || !view || view!=view_manager->get_inventory_view()) return;
  bool focus_owned=gui->get_focused_widget()==view && gui->input_focus_generation()==u6_magic_focus_token;
  if(focus_owned)
  { view->set_show_cursor(false);view->release_focus(); }
  ActorView *pav=view_manager->get_actor_view();
  if(pp && game_type_u6() && pav && view_manager->get_current_view()==pav && pav->get_show_cursor())
  { // (plan 109 §513 PB-4b-2b-1: the read's stats cursor hidden as the inventory's; 0499 / 049A = its button, 3 - 16125.c 27-32)
    if(view) view->u6_cursor_set_0499(pav->u6_cursor_button(),3);
    pav->set_show_cursor(false);
  }
  if(focus_owned && view_manager->get_current_view()==view
     && view_manager->u6_current_view_version()==u6_magic_view_version
     && view->u6_actor_version()==u6_magic_content_version
     && U6ObjListBridge::get()->generation()==u6_magic_prompt_generation)
  {
    // [U6 orig] plan 109 §513 PB-3: Pickpocket's end (04B3 = 2C54 / 033A on the zero guard only, E70D = 0 always) is its
    // script's (ViewManager::u6_pickpocket_end) - the cancel's finish runs before the script resumes with nil
    if(!(pp && game_type_u6()))
      {
       Party *party=game->get_party();int leader=party->get_leader();
       if(leader>=0 && leader<party->get_party_size() && party->get_actor(leader)) view->set_party_member(leader);
       if(game_type_u6()) view_manager->u6_set_033a();
      }
  }
}

void Event::get_spell_num(Actor *caster, Obj *spell_container, Obj *second_container) {
  //get_target("");
  u6_ench_keys_traced = false; // (PB-4b-5c-5d-4a)
  u6_ench_inv = false; // (PB-4b-5c-5d-4c-2)
  // [U6 orig] PB-4b-5c-5d-4b: the target read before this list ended with 0492 0 - Enter on the map cursor (16399.c 241-249) or the
  // cursor hidden (a press keeps 0492: 41-58); the script reached here inside that pick. A read begun at the key C's 3 (a row press in
  // its list) is not modelled: nuvie's cursor there is no 0492 1; nor a staff's Use (u6_cast_0492 is the last Cast's there)
  u6_ench_read0492 = (magic && !magic->u6_staff_running() && u6_cast_0492 != 3 && (u6_enter_pick || u6_prompt_was_hidden)) ? 0 : -1;
  // [U6 orig] PB-4b-5c-5d-4d: a press with the map cursor shown (0492 1) returns 0x8E with 0492 / 0493 / 0494 untouched (0x15D54, 0x15747):
  // the list read starts at 0492 1 with the cursor where the read had it (u6_note_prompt_cell, before nuvie moved it to the press)
  if (u6_ench_read0492 < 0 && magic && !magic->u6_target_given() && !magic->u6_staff_running() && u6_cast_0492 != 3 && !u6_enter_pick
      && !u6_prompt_was_hidden && u6_obj_press_map) {
    u6_ench_read0492 = 1;
    u6_cast_cx = (sint8) u6_obj_press_cx;
    u6_cast_cy = (sint8) u6_obj_press_cy;
  }
  // [U6 orig] PB-4b-5c-5d-4e: a read ended at 0492 2 (an inventory Enter, 16399.c 255-265, or a press with the inventory cursor) keeps 0492 2
  // into the list read under 04C0 0xA1; 0493 / 0494 as the read left them (the press's noted cell; an inventory Enter does not move the map cursor)
  if (u6_ench_read0492 < 0 && magic && !magic->u6_target_given() && !magic->u6_staff_running() && u6_cast_0492 != 3 && !u6_enter_pick
      && !u6_prompt_was_hidden && u6_cmd_focus2) {
    int cx = u6_obj_press_cx, cy = u6_obj_press_cy;
    if (!u6_obj_press_inv)
      map_window->u6_cursor_cell(cx, cy);
    if (cx >= 0 && cx <= 10 && cy >= 0 && cy <= 10) {
      u6_ench_read0492 = 2;
      u6_cast_cx = (sint8) cx;
      u6_cast_cy = (sint8) cy;
    }
  }
  u6_obj_press_map = u6_obj_press_inv = false;
  view_manager->set_spell_mode(caster, spell_container, true, second_container);
  view_manager->get_current_view()->grab_focus();
  // [U6 orig] PB-4b-5c-5d-4c-1: a target given in the Cast's list at 0492 1 - the list read keeps 0492 1, and the map view draws its cursor
  // at 0493 / 0494 (0x11FB:09CE) - nuvie left its cursor hidden on the pressed square
  if (game_type_u6() && !game->is_new_style() && u6_cursor_active() && magic
      && ((magic->u6_target_given() && u6_cast_0492 == 1) || (!magic->u6_target_given() && u6_ench_read0492 == 1))) {
    map_window->centerCursor();
    map_window->moveCursorRelative(u6_cast_cx - 5, u6_cast_cy - 5);
    map_window->set_show_cursor(true);
    u6_ench_cursor = true;
  }
}

/* Send all keyboard input to caller, with user_data.
   ESC always cancels sending any further input. */
void Event::key_redirect(CallBack *caller, void *user_data) {
  assert(mode != INPUT_MODE && mode != KEYINPUT_MODE);
  request_input(caller, user_data);
  set_mode(KEYINPUT_MODE); // saves previous mode
}

void Event::cancel_key_redirect() {
  assert(mode == KEYINPUT_MODE);
  endAction();
}

/* Switch focus to PortraitView, display a portrait, and wait for user input. */
void Event::display_portrait(Actor *actor, const char *name) {
  view_manager->set_portrait_mode(actor, (char *) name);
  view_manager->get_portrait_view()->set_waiting(true);
}

void Event::display_look_portrait(Actor *actor)
{
	const uint8 number = actor->get_actor_num();
	const bool legacy_caption = number >= 189 &&
	                            (number <= 191 || (number <= 200 && actor->get_obj_n() == 0));
	if(game->get_game_type() == NUVIE_GAME_U6 && !legacy_caption)
	{
		const std::string caption = game->get_converse()->u6_portrait_caption(actor);
		display_portrait(actor, caption.c_str());
	}
	else
		display_portrait(actor);
}

/* Set callback & callback_user_data so that a message will be sent to the
 * caller when input has been gathered. */
void Event::request_input(CallBack *caller, void *user_data) {
  callback_target = caller;
  callback_user_data = (char *) user_data;
  u6_use_target_entry(); // [U6 orig] §220p
}

// typically this will be coming from inventory
bool Event::select_obj(Obj *obj, Actor *actor, const MapCoord *use_square) {
  if (looking_at_spellbook && view_manager->get_spell_view() != NULL) {
    view_manager->get_spell_view()->close_look();
    return false;
  }
  assert(mode == INPUT_MODE);
  //assert(input.select_from_inventory == true);

  // [U6 orig] plan 109i-42 §248 (S14 step 4b): a prompt's pick of an object - from the inventory grid / doll (0x1E4B7:26
  // E70F[cell], 0x1E55E:26-30 E6E4[slot]) its record; a map object (multiuse, a drag) goes through 0x15747's map branch;
  // the owner icon / an actor alone (0x1E4B7:22 E709) its number
  if (game_type_u6()) {
    const bool pp = u6_pp_read();
    if (pp) u6_pp_8e = true; // [U6 orig] plan 109 §513 PB-4a: a pick ends Pickpocket's read with 0x8E
    if (obj && obj->is_on_map()) {
      u6_map_pick_rec(obj->x, obj->y, obj->z);
      if (pp) u6_pp_ok = false; // (a map object: the mouse - PB-4b)
    } else if (obj) {
      int r = U6ObjListBridge::get()->active() ? U6ObjListBridge::get()->obj_record(obj) : -1;
      if (r >= 0)
        u6_pick_rec = r;
      else if (pp)
        u6_pp_ok = false;
    } else if (actor)
      u6_pick_rec = actor->get_actor_num();
    else if (pp)
      u6_pp_ok = false;
  }
  input.type = EVENTINPUT_OBJECT;
  input.obj = obj;
  input.actor = actor;
  input.use_square_valid = use_square != NULL;
  if (use_square) { input.use_x = use_square->x; input.use_y = use_square->y; }
  endAction(); // mode = prev_mode
  doAction();
  return true;
}

/* [U6 orig] plan 109i-42 §244: 0x15747's map branch - B6B3 = 0x2B8E1(the square, roster[2C54]) when the last view showed
 * it, else FFFF (spell_target, §184). Without the model, inside another operation or outside its 11x11 area the mirror
 * keeps its value (nuvie cannot say what the original wrote). */
bool Event::u6_map_pick_query(int x, int y, int z, int &rec, int &dark) {
  if (!game_type_u6())
    return false;
  U6ObjListBridge *b = U6ObjListBridge::get();
  if (!b->active() || !b->idle_for_query())
    return false;
  const unsigned gen = b->generation();
  bool ok = false;
  rec = b->spell_target(x, y, z, 0, ok, &dark, true);
  return ok && b->active() && b->generation() == gen;
}

/* [U6 orig] plan 128: 0x15747 asks only whether the picked square itself is shown (E567 / D7F5) - a thing whose right or lower
 * neighbour square is black is picked all the same (nuvie's own test hides it) */
bool Event::u6_pick_is_black(uint16 x, uint16 y, Obj *obj) {
  int rec = -1, dark = 0;
  if (game->is_orig_style() && !game->using_hackmove() && u6_map_pick_query(x, y, map_window->get_cursorCoord().z, rec, dark)) // plan 129: also a square no light reaches (0x1BC), which nuvie draws over
    return rec < 0 && dark;
  return map_window->tile_is_black(x, y, game_type_u6() ? NULL : obj);
}

/* [U6 orig] plan 128: the pick takes the square's record whatever its tile (0x2B8E1); only Get and Use pass over a tile with
 * flags3 & 0x10 (0x2FFA9). nuvie's map lookup leaves such a thing (a shadow ..) out for every command: the record when it is one,
 * else what was found */
Obj *Event::u6_pick_ignored(int x, int y, int z, Obj *found) {
  int rec, dark;
  if (!u6_map_pick_query(x, y, z, rec, dark) || rec < 0x100)
    return found;
  Obj *o = U6ObjListBridge::get()->record_obj(rec);
  if (!o || !o->is_on_map() || o->x != x || o->y != y || o->z != z)
    return found;
  Tile *t = game->get_tile_manager()->get_original_tile(obj_manager->get_obj_tile_num(o->obj_n) + o->frame_n);
  return t && (t->flags3 & TILEFLAG_IGNORE) ? o : found;
}

/* [U6 orig] plan 128: with several men on one square the command's is the record 0x15747 gets from 0x2B8E1 (the square's list order, a
 * dead one last) - nuvie's lookup (found) takes the lowest number. A picked thing or an unseen man leaves nuvie's own rules. */
Actor *Event::u6_pick_man(int x, int y, int z, Actor *found) {
  int rec, dark;
  if (!found || map_window->get_interface() != INTERFACE_NORMAL || !u6_map_pick_query(x, y, z, rec, dark) || rec < 0 || rec >= 0x100 || rec == found->get_actor_num())
    return found;
  Actor *a = game->get_actor_manager()->get_actor((uint8) rec);
  return a && a->is_visible() ? a : found;
}

/* [U6 orig] plan 129: 0x302F7:62-68 - a picked part (>= 0x100: the ship's bow, a dragon's wing) is looked at as a thing, not as the one it
 * belongs to; only a tangle vine's 0x1AE and the bodies 0x18D..0x18F are resolved. NULL: not a part */
Obj *Event::u6_look_part(int x, int y, int z) {
  int rec, dark;
  if (map_window->get_interface() != INTERFACE_NORMAL || !u6_map_pick_query(x, y, z, rec, dark) || rec < 0x100)
    return NULL;
  bool ok = false;
  U6ObjListBridge *b = U6ObjListBridge::get();
  const int r = b->pick_transform('L', rec, x, y, player->u6_aboard(), false, ok);
  return ok && r >= 0x100 ? b->command_obj(rec) : NULL;
}

bool Event::u6_map_pick_rec(int x, int y, int z) {
  int rec, dark;
  if (!u6_map_pick_query(x, y, z, rec, dark))
    return false;
  u6_pick_rec = rec;
  u6_pick_dark = dark;
  return true;
}

/* [U6 orig] plan 109i-42 §246 (S14 step 3): the command's own B6B3 changes after a map pick - Get 0x30F85:18-23, Use
 * 0x35809:14-28, Look 0x302F7:32-85 - on the model (pick_transform); kept when the model cannot say */
void Event::u6_pick_command(char cmd) {
  if (!game_type_u6())
    return;
  U6ObjListBridge *b = U6ObjListBridge::get();
  if (!b->active() || !b->idle_for_query())
    return;
  const unsigned gen = b->generation();
  bool ok = false;
  int r = b->pick_transform(cmd, u6_pick_rec, u6_pick_x, u6_pick_y, player->u6_aboard(), u6_pick_dark != 0, ok);
  if (ok && b->active() && b->generation() == gen)
    u6_pick_rec = r;
}

bool Event::select_actor(Actor *actor, bool icon) {
  assert(mode == INPUT_MODE);
  MapCoord loc = actor->get_location();
  u6_set_pick(actor->get_x(), actor->get_y()); // [U6 orig] §220o: a number key (0x16D4E / 0x16D54: the member's square)
  if (game_type_u6() && (player->u6_aboard() || (icon && u6_use_target_prompt()))) {
    // [U6 orig] plan 109 S15b-2 #12a: 0x16D42 with 2C54 == 8E50 takes the centre 2C56 / 2C58 (the frozen alias centre); plan 123:
    // so does the owner icon (0x1E4B7) - used for the second reads of a Use only (the key measures its range from it)
    uint16 cx, cy;
    Game::get_game()->get_map_window()->u6_effect_centre(cx, cy);
    u6_set_pick(cx, cy);
    if (icon)
      loc = MapCoord(cx, cy, player->get_actor()->get_z());
    u6_pick_dark = 0;
  }
  if (game_type_u6())
    u6_pick_rec = actor->get_actor_num(); // [U6 orig] §244: 0x16D3F B6B3 = the roster entry (16399:361)
  // [U6 orig] plan 109 §513 PB-4a: Pickpocket's read - the owner icon (InventoryView::select_objAtCursor): 0x1595D gives 0 with
  // 04BE = 1 (1595D.c 17-21), 0x15747 -> 0x1E4B7 B6B3 = E709 (the shown actor), returns 1 -> 0x8E (16399.c 255-264)
  if (u6_pp_read())
    u6_pp_8e = true;

  input.type = EVENTINPUT_MAPCOORD;
  input.u6_map_pick = false;
  input.use_square_valid = false;
  input.actor = actor;
  input.set_loc(loc);
  endAction(); // mode = prev_mode
  doAction();
  return true;
}

bool Event::select_direction(sint16 rel_x, sint16 rel_y) {
  assert(mode == INPUT_MODE);
  if (u6_tk_focus == 1 && u6_cell_known && u6_sdir_range == -1)
    return u6_spell_pick_cell(5 + rel_x, 5 + rel_y); // 0x16B38: adjacent pick, no cell write
  assert(input.get_direction == true);
  if (u6_first_prompt()) { // [U6 orig] §220o: Get / Move / Use's adjacent pick (0x16B38 -> 0x15747: the square)
    MapCoord pl = player->get_actor()->get_location();
    u6_set_pick(WRAPPED_COORD(pl.x + rel_x, pl.z), WRAPPED_COORD(pl.y + rel_y, pl.z));
    u6_map_pick_rec(WRAPPED_COORD(pl.x + rel_x, pl.z), WRAPPED_COORD(pl.y + rel_y, pl.z), pl.z); // §244: B6B3 too
  }

  input.type = EVENTINPUT_MAPCOORD_DIR;
  input.use_square_valid = false;
  input.set_loc(MapCoord(rel_x, rel_y));
  // assumes mapwindow cursor is at the location
  const MapCoord at = map_window->get_cursorCoord();
  input.actor = u6_pick_man(at.x, at.y, at.z, map_window->get_actorAtCursor());
  input.obj = map_window->get_objAtCursor();
  endAction(); // mode = prev_mode
  doAction();
  return true;
}

// the one-square step of an original direction 0 N .. 7 NW (0x146A9's numbering)
static const sint8 u6_dir_step_x[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, u6_dir_step_y[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };

void Event::u6_dir_step(sint8 d, sint16 &dx, sint16 &dy) {
  if (d < 0 || d > 7) {
    dx = dy = 0;
    return;
  }
  dx = u6_dir_step_x[d];
  dy = u6_dir_step_y[d];
}

// automatically converted to direction if requested
bool Event::select_target(uint16 x, uint16 y, uint8 z, sint8 sub_x, sint8 sub_y) {
  input.use_square_valid = false;
  // FIXME: is this even correct behavior?! if an arrow key is used, a direction
  // should be returned, but you can still select any target with the mouse
  // (which works, but then what's the point of using directions?)
  if (input.get_direction) {
    // [U6 orig] the Move's "To " (plan 38): 0x3161D sets ds:04BE = 0, so a map press is a direction - 0x146A9 of the
    // press against the selected record's square centre (0x31623-0x31640 from ds:6828[B6B3]; here the object's or
    // actor's own location, as pushTo moves it - not target_init, the clicked square, which can be another square of
    // a large object); the centre gives no direction ("nowhere.", 0x31659). sub: the press pixel inside its square,
    // from the mouse only.
    if (sub_x >= 0 && sub_y >= 0 && game->get_game_type() == NUVIE_GAME_U6
        && map_window->get_interface() == INTERFACE_NORMAL && last_mode == PUSH_MODE && (push_obj || push_actor)) {
      sint16 ref_x = push_actor ? push_actor->get_x() : push_obj->x, ref_y = push_actor ? push_actor->get_y() : push_obj->y;
      const sint16 wrap = (sint16)(WRAPPED_COORD(-1, z) + 1); // (bytes there: the same over the world's seam)
      sint16 dx = (sint16) WRAPPED_COORD(x - ref_x, z), dy = (sint16) WRAPPED_COORD(y - ref_y, z);
      if (dx >= wrap / 2) dx -= wrap;
      if (dy >= wrap / 2) dy -= wrap;
      sint8 d = u6_press_dir((sint16)(16 * dx + sub_x - 8), (sint16)(16 * dy + sub_y - 8));
      if (d < 0)
        return select_direction(0, 0);
      if (game->is_orig_style())
        u6_b6d9 = d; // [U6 orig] 0x15E27: only a direction writes B6D9
      u6_b64f_80 = u6_press_80; // (0x16438)
      return select_direction(u6_dir_step_x[d], u6_dir_step_y[d]);
    }
    if (sub_x >= 0 && sub_y >= 0 && u6_press_dir_input) {
      // [U6 orig] the other direction prompts (plan 49): 0x146A9 of the press pixel on the original screen against
      // the reference pixel ds:04CA/04CB - 0x58 for the view centre, or (0x58 + 16 * (object - view centre)) as a
      // byte for Telekinesis (0x24006-0x24022)
      sint16 vx = map_window->get_cur_x(), vy = map_window->get_cur_y();
      // the press pixel: view square i covers pixels [16i, 16i + 16) (0x15694: px >> 4), the centre square 5 has 0x58
      sint16 px = (sint16)(16 * WRAPPED_COORD(x - vx, z) + sub_x), py = (sint16)(16 * WRAPPED_COORD(y - vy, z) + sub_y);
      sint16 cx, cy;
      u6_press_ref(cx, cy);
      sint8 d = u6_press_dir((sint16)(px - cx), (sint16)(py - cy));
      if (d < 0)
        return select_direction(0, 0);
      u6_b6d9 = d; // [U6 orig] 0x15E27, skipped at the centre (0x15DF5)
      u6_b64f_80 = u6_press_80; // (0x16438)
      return select_direction(u6_dir_step_x[d], u6_dir_step_y[d]);
    }
    return select_direction(x - input.target_init->x,
                            y - input.target_init->y);
  }
  if (mode != ATTACK_MODE) // FIXME: make ATTACK_MODE use INPUT_MODE
  {                       // need to handle weapon range
    assert(mode == INPUT_MODE);

    if (u6_tk_focus == 2 && (sub_x < 0 || sub_y < 0 || u6_enter_pick))
      u6_tk_reset(); // [U6 orig] 0x15E2D: only a map press carries panel focus
    input.type = EVENTINPUT_MAPCOORD;
    input.u6_map_pick = true;
    input.set_loc(MapCoord(x, y, z));
    u6_set_pick(x, y); // [U6 orig] §220o: a map pick (0x15747: 0x15767 / 0x15778)
    u6_map_pick_rec(x, y, z); // [U6 orig] §244: and B6B3 (0x157D5 / 0x157DE)
    // assumes mapwindow cursor is at the location
    input.actor = u6_pick_man(x, y, z, map_window->get_actorAtCursor());
    input.obj = map_window->get_objAtCursor();
    endAction(); // mode = prev_mode
  }
  doAction();
  return true;
}

// called when selecting an actor by number
bool Event::select_party_member(uint8 num) {
  Party *party = player->get_party();
  if (num < party->get_party_size()) {
    u6_digit_pick = true; // [U6 orig] 0x16D31: 0492 = 0
    select_actor(party->get_actor(num));
    u6_digit_pick = false;
    return true;
  }
  return false;
}

bool Event::select_spell_num(sint16 spell_num) {
  //assert(mode == INPUT_MODE);
  //assert(input.select_from_inventory == true);



  input.type = EVENTINPUT_SPELL_NUM;
  input.spell_num = spell_num;
  //endAction(); // mode = prev_mode
  u6_ench_focus_commit();
  game->get_view_manager()->close_spell_mode();
  u6_ench_inv = false; // (PB-4b-5c-5d-4c-2: the switched read ends with the list)
  if (u6_ench_cursor) { // [U6 orig] PB-4b-5c-5d-4c-1: the original keeps 0492 (1 after a returned key) into the idle - the focus a Cast
    u6_ench_cursor = false; // leaves is not modelled (nuvie's idle has no cursor mode here): the cursor goes with the list
    map_window->set_show_cursor(false);
  }
  doAction();
  return true;
}

// [U6 orig] 0x171B7 keeps 0492 = 2 on 0x91. 0x16125 draws no cursor there.
bool Event::u6_idle_party() {
  return mode == EQUIP_MODE && !cursor_mode && input.select_from_inventory && game_type_u6()
         && view_manager->get_current_view() == view_manager->get_party_view()
         && view_manager->u6_logical_view() == view_manager->get_party_view();
}

// move the cursor or walk around; do action for direction-targeted modes
bool Event::move(sint16 rel_x, sint16 rel_y) {
  MapCoord cursor_coord;

  if (game->user_paused())
    return false;
  // [U6 orig] a direction key sets ds:B6D9 when it is read (0x164F1-0x16552), whatever takes it (plan 47)
  if (game->get_game_type() == NUVIE_GAME_U6 && (rel_x != 0 || rel_y != 0))
    u6_b6d9 = get_original_dir_code(get_direction_code(rel_x, rel_y));
  EventMode current_mode;
  if (last_mode == MULTIUSE_MODE && game->get_party()->is_in_combat_mode())
    current_mode = ATTACK_MODE;
  else if (u6_idle_party())
    current_mode = MOVE_MODE; // [U6 orig] 0x1411E walks, then 0x14127 skips 0x145D3
  else
    current_mode = mode;

  switch (current_mode) {
    case ATTACK_MODE     :
      if (mode == ATTACK_MODE && u6_attack_cell) {
        if (u6_attack_hidden_first && (rel_x || rel_y)) {
          cancelAction(); // [U6 orig] 0x165FC / 0x2DB6C: 0x80 rejects the read after B6D9 is set.
          break;
        }
        // [U6 orig] 0x16B23: only an accepted map step writes 0493/0494.
        const int nx = u6_sdir_cx + rel_x, ny = u6_sdir_cy + rel_y;
        if (nx >= 0 && nx <= 10 && ny >= 0 && ny <= 10 && map_window->get_show_cursor()
            && game->get_script()->call_get_combat_range(abs(nx - 5), abs(ny - 5)) <= u6_sdir_range)
          u6_move_cell(rel_x, rel_y);
        break;
      }
      cursor_coord = map_window->get_cursorCoord();
      cursor_coord.x = WRAPPED_COORD(cursor_coord.x + rel_x, cursor_coord.z);
      cursor_coord.y = WRAPPED_COORD(cursor_coord.y + rel_y, cursor_coord.z);
      if (!player->weapon_can_hit(cursor_coord.x, cursor_coord.y))
        break;
      DEBUG(0, LEVEL_DEBUGGING, "attack select(%d,%d)\n", cursor_coord.x, cursor_coord.y);
      map_window->moveCursorRelative(rel_x, rel_y);
      break;

    case EQUIP_MODE      :
      if (game_type_u6() && cursor_mode && u6_cell_known)
        u6_move_cell(rel_x, rel_y);
      else
        map_window->moveCursorRelative(rel_x, rel_y);
      break;

    case INPUT_MODE      : {
      if (u6_tk_focus == 1 && u6_cell_known) {
        if (u6_sdir_range == -1)
          select_direction(rel_x, rel_y);
        else
          u6_spell_step_cell(rel_x, rel_y);
        break;
      }
      if (u6_cell_known && u6_sdir_range == -1 && map_window->get_show_cursor()
          && magic && magic->u6_location_spell(0x46)) {
        // 0x24283 inherits 0495. 0x16B38 picks from the stored cell without writing it.
        u6_spell_pick_cell(u6_sdir_cx + rel_x, u6_sdir_cy + rel_y, 0x46);
        break;
      }
      bool needs_dir = input_really_needs_directon();
      if (last_mode == CAST_MODE && u6_cursor_active() && map_window->get_show_cursor()
          && !input.get_direction && !needs_dir && !input.select_from_inventory
          && (magic->is_waiting_for_obj() || magic->is_waiting_for_location())) {
        if (u6_sdir_range != -1)
          u6_spell_step_cell(rel_x, rel_y);
        else if (u6_cell_known) {
          if (magic->is_waiting_for_obj())
            u6_spell_pick_cell(u6_sdir_cx + rel_x, u6_sdir_cy + rel_y);
          else if (magic->u6_location_spell(0x15))
            u6_spell_pick_cell(5 + rel_x, 5 + rel_y);
        }
        break;
      }
      if (!direction_selects_target && needs_dir) {
        cursor_coord = map_window->get_cursorCoord();
        cursor_coord.x = WRAPPED_COORD(cursor_coord.x + rel_x, cursor_coord.z);
        cursor_coord.y = WRAPPED_COORD(cursor_coord.y + rel_y, cursor_coord.z);
        if (input.target_init->distance(cursor_coord) > 1)
          break;
      } else if (last_mode == CAST_MODE) {
        cursor_coord = map_window->get_cursorCoord();
        cursor_coord.x = WRAPPED_COORD(cursor_coord.x + rel_x, cursor_coord.z);
        cursor_coord.y = WRAPPED_COORD(cursor_coord.y + rel_y, cursor_coord.z);
        if (player->get_actor()->get_range(cursor_coord.x, cursor_coord.y) > 7)
          break;
      }
      // 0x16B23: only a free map step writes 0493/0494. An adjacent
      // direction pick can move the widget with its logical cell still at C.
      if (!input.get_direction && !needs_dir && map_window->get_show_cursor()
          && !input.select_from_inventory && (u6_ordinary_ground_read() || u6_use_target_prompt())) {
        int cx, cy;
        map_window->u6_cursor_cell(cx, cy);
        const int nx = cx + rel_x, ny = cy + rel_y;
        if (nx < 0 || nx > 10 || ny < 0 || ny > 10)
          break; // range 7 covers the entire 11x11 viewport
        map_window->moveCursorRelative(rel_x, rel_y);
        map_window->u6_cursor_cell(cx, cy);
        if (cx == nx && cy == ny) {
          u6_store_cell(cx, cy);
          u6_cursor_screen();
        }
        break;
      }
      if (game_type_u6() && game->is_orig_style() && map_window->get_interface() == INTERFACE_NORMAL
          && !needs_dir && !input.get_direction && map_window->get_show_cursor() && !input.select_from_inventory) {
        // plan 129: any other free map cursor (Drop's "Location: ", Move's "To "): 0x16ACA-0x16B35, the range 7
        int cx, cy;
        map_window->u6_cursor_cell(cx, cy);
        const int nx = cx + rel_x, ny = cy + rel_y;
        if (nx < 0 || nx > 10 || ny < 0 || ny > 10)
          break;
        map_window->moveCursorRelative(rel_x, rel_y);
        map_window->u6_cursor_cell(cx, cy);
        if (last_mode == DROP_MODE && !drop_obj) {
          u6_drop_cx = cx;
          u6_drop_cy = cy;
        }
        if (cx == nx && cy == ny)
          u6_cursor_screen();
        break;
      }
      map_window->moveCursorRelative(rel_x, rel_y);
      if (direction_selects_target && needs_dir) {
        if (!u6_in_dir_prompt()) // [U6 orig] a direction key taking a target: its square's top-left pixel (plan 102b)
          u6_note_cursor_square(map_window->get_cursorCoord().x, map_window->get_cursorCoord().y, map_window->get_cursorCoord().z);
        select_direction(rel_x, rel_y);
      }
      break;
    }
    default              :
      if (player->check_walk_delay(u6_fresh_key) && !view_manager->gumps_are_active()) {
        player->moveRelative(rel_x, rel_y);
        game->time_changed();
      }
      break;
  }

  return true;
}

/* Begin a conversation with an actor if him/her/it is willing to talk.
 * Returns true if conversation starts.
 */
bool Event::perform_talk(Actor *actor, const char *label) {
  ActorManager *actor_manager = game->get_actor_manager();
  Actor *pc = player->get_actor();
  uint8 id = actor->get_actor_num();

  if (game->get_game_type() != NUVIE_GAME_U6) {
    return game->get_script()->call_talk_to_actor(actor);
  }
  if (label)
    scroll->display_string(label);
  // [U6 orig] plan 109i-42 §274: 0x1EA97 stops the song (0x1EBC1) before 20AD3's refusals and runs 09A8 (0x1EBD5) after
  // them; Converse::start does both itself when it is reached
  U6ObjListBridge *u6b = U6ObjListBridge::get()->active() ? U6ObjListBridge::get() : NULL;
  if (u6b) u6b->song_request(0);
  struct SongAfter { U6ObjListBridge *b; bool on; ~SongAfter() { if (b && on) b->music_select(); } } song_after = { u6b, true };

  // [U6 orig] plan 109 §430: 0x20AD3 has no "Not in vehicle" refusal (nuvie's; not in game.exe). Its order: on screen
  // (0x1EE03: aboard - 2C54 == 8E50 - a party record is on screen), solo, No response, then "Talking to yourself?"
  // (0x20C39: the record against roster[2C54]) - the U6 self test moves below
  if (game->get_game_type() != NUVIE_GAME_U6 && actor->is_in_vehicle()) {
    scroll->display_string("Not in vehicle.\n");
    return false;
  }
  if (game->get_game_type() != NUVIE_GAME_U6 && id == pc->get_actor_num())    // actor is controlled by player
  {
    // Note: being the player, this should ALWAYS use the real name
    scroll->display_string(actor->get_name());
    scroll->display_string("\n");
    scroll->display_string("Talking to yourself?\n");
    return false;
  }
  // [U6 orig] plan 109 §513 2b C3b: 0x20AD3 prints no name - 0x1EBEC (Talk) prints it before, the Seance 0x24CF0 its record's
  // own; u6_talk_seance skips nuvie's name prints. u6_talk_redirect: the shrine / statue speaker (0x20B25-0x20B59: E796 = the
  // quality actor) - 0x20B8C skips the refusals for a speaker other than the record selected
  const bool nm = !u6_talk_seance && !label;
  // [U6 orig] plan 125: 0x1EC73-0x1EC98 - a party record or one not met 0x1D15C's name (the roster's), else 0x1ED50's: the script's,
  // empty when there is no script
  auto name = [&]() -> std::string {
    if (actor->is_in_party() || !actor->is_met())
      return actor_text_name(actor);
    const char *n = game->get_converse()->npc_name(id);
    return n ? n : "";
  };
  const uint8 ebb4 = view_manager->u6_ebb4_get();
  if (actor->is_in_party() && (game->get_game_type() == NUVIE_GAME_U6 ? !u6_actor_available(actor, "talk") // [U6 orig] 0x1EE03 (§430)
                                                                      : !actor->is_onscreen())) {
    if (nm) scroll->display_string(name());
    scroll->display_string("\n");
    scroll->display_string("Not on screen.\n");
    return false;
  }
  // FIXME: this check and the "no response" messages should be in Converse
  if (!player->in_party_mode() && !pc->is_avatar()) //only the avatar can talk in solo mode
  {
    // always display look-string on failure
    if (nm) scroll->display_string(name());
    scroll->display_string("\n");
    scroll->display_string("Not in solo mode.\n");
  } else if ((id == 0 || id >= 0xE0) && !actor->is_alive() && ebb4) {
    // [U6 orig] plan 109 §513 2b C3b: 0x20B5C - the speaker 0 or >= 0xE0, dead (9FAB & 0x10), EBB4 set: ds:A38
    if (nm) scroll->display_string(name());
    scroll->display_string("\nYou hear a deep moan.\n");
  // [U6 orig] 0x20B97-0x20C12: A50 tests status, current worktype, then alignment.
  // Use the worktypes directly here. U6Actor::will_not_talk() also tests Armageddon (A51 below).
  } else if (!u6_talk_redirect && ((!actor->is_alive() && !ebb4)
      || actor->is_sleeping() || actor->is_paralyzed()
      || actor->get_worktype() == 0x9B || actor->get_worktype() == 0x13
      || actor->get_worktype() == 0x07 || actor->get_worktype() == 0x12
      || actor->get_alignment() == ACTOR_ALIGNMENT_EVIL
      || actor->get_alignment() == ACTOR_ALIGNMENT_CHAOTIC)) {
    // always display name or look-string on failure
    if (nm) scroll->display_string(name());
    scroll->display_string("\n\nNo response\n");
  } else if (game->is_armageddon()) {
    // [U6 orig] plan 109 §513 2b C3b: 0x20C23 - ds:033D (Armageddon) set: ds:A51, the speaker redirected or not
    if (nm) scroll->display_string(name());
    scroll->display_string("\nNo response\n");
  } else if (game->get_game_type() == NUVIE_GAME_U6 && id == pc->get_actor_num()) { // [U6 orig] 0x20C39 (§430)
    if (nm) scroll->display_string(name());
    scroll->display_string("\n");
    scroll->display_string("Talking to yourself?\n");
  } else {
    // [U6 orig] 0x20AD3: past the "No response" test the selected party member turns to the cursor pixel before the
    // [U6 orig] script is loaded; the other actor is not turned (plan 102b; nuvie turned both towards each other)
    u6_face_cursor();
    song_after.on = false;                     // Converse::start does its own stop and 09A8 (§272)
    Converse *converse = game->get_converse();
    if (converse->start(actor))    // load and begin npc script
    {
      const bool original_opening = converse->uses_u6_original_scroll() && !ebb4;
      if (nm)
      {
        // [U6 orig] 0x1EC73-0x1EC98: select the record or met name; 0x20D3C supplies the opening line breaks.
        if (original_opening && !u6_talk_redirect && (!actor->is_met() || actor->is_in_party()))
          scroll->display_string(actor_text_name(actor));
        else
          scroll->display_string(actor->get_name());
      }
      if ((nm || label) && !original_opening)
        scroll->display_string("\n");
      return (true);
    }
    // some actor that has no script: always display look-string on failure
    // [U6 orig] plan 109 §430: 0x1EBEC's name - a party record or one not met (ds:B2EB & 1) 0x1D15C's, else 0x1EDC6's
    // (a party record: its roster name either way); then 0x20AD3's "\nFunny, no response.\n" (ds:0A76)
    if (nm && game->get_game_type() == NUVIE_GAME_U6)
      scroll->display_string(name());
    else if (nm)
      scroll->display_string(actor_manager->look_actor(actor));
    scroll->display_string("\n");
    scroll->display_string("Funny, no response.\n");
  }
  return (false);
}

/* Talk to `actor'. Return to the prompt if no conversation starts.
 * Returns the result of the talk function.
 */
bool Event::talk(Actor *actor, const char *label) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_TALK); // plan 112t
  bool talking = true;
  if (game->user_paused())
    return (false);

  endAction();

  if (!actor) {
    scroll->display_string("nothing!\n");
    talking = false;
  } else if (!perform_talk(actor, label))
    talking = false;

  if (!talking) {
//        scroll->display_string("\n");
//        scroll->display_prompt();
    endAction(true);
  }
  return (talking);
}

/* [U6 orig] plan 109 §513 2b C3b: the Seance's talk 0x24DA2-0x24DC5 - EBB4 = 1, the talk 0x1EA97 (0x20AD3's opening with
 * EBB4 set: the moan, no dead refusal, no portrait / look text; no Talk name prints - 0x24CF0 printed the record's), synchronous
 * as in the original (the update loop until the conversation ends), then EBB4 = 0 whether or not a talk started */
bool Event::u6_seance_talk(Actor *actor) {
  view_manager->u6_ebb4_set(1);
  u6_talk_seance = true;
  const bool started = actor && perform_talk(actor);
  u6_talk_seance = false;
  if (started)
    game->update_until_converse_finished();
  view_manager->u6_ebb4_set(0);
  return started;
}

bool Event::talk_cursor() {
  Actor *actor = map_window->get_actorAtCursor();
  if (actor && actor->is_visible())
    return talk(actor);
  return talk(map_window->get_objAtCursor());
}

bool Event::talk_start() {
  if (game->user_paused())
    return (false);
  close_gumps();
  get_target("Talk-");
  return true;
}

/* You can talk to some objects using their quality as actor number. */
bool Event::talk(Obj *obj) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_TALK); // plan 112t
  ActorManager *actor_manager = game->get_actor_manager();
  if (obj) {
    if (game->get_game_type() == NUVIE_GAME_U6) {
      if (obj->obj_n == OBJ_U6_SHRINE
          || obj->obj_n == OBJ_U6_STATUE_OF_MONDAIN
          || obj->obj_n == OBJ_U6_STATUE_OF_MINAX
          || obj->obj_n == OBJ_U6_STATUE_OF_EXODUS)
      {
        u6_talk_redirect = true; // [U6 orig] plan 109 §513 2b C3b: E796 = the quality actor, not the record selected
        // [U6 orig] 0x1EBEC / 0x1EC39-0x1EC71: the picked type selects ds:0970 "shrine" or ds:0977 "statue".
        const char *label = obj->obj_n == OBJ_U6_SHRINE ? "shrine" : "statue";
        const bool r = talk(actor_manager->get_actor(obj->quality), label);
        u6_talk_redirect = false;
        return r;
      }
    } else {
      endAction();
      bool status = game->get_script()->call_talk_to_obj(obj);
      if (status == false) {
        scroll->command_prompt();
      }
      return status;
    }
  }
  scroll->display_string("nothing!\n");
  endAction();
  scroll->command_prompt();
  return (false);
}

void Event::u6_clamp_attack_cell(uint16 range) {
  // [U6 orig] 0x2DB27-0x2DB5F / 0x2D865: replace 0495 and publish the resulting cell.
  u6_sdir_range = range;
  player->u6_attack_recentre(range);
  int cx, cy;
  map_window->u6_cursor_cell(cx, cy);
  u6_store_cell(cx, cy);
}

void Event::try_next_attack() {
  map_window->u6_cross = false; // [U6 orig] 0x2DA27 / 0x2DA89
  if (Game::get_game()->get_actor_manager()->get_avatar()->get_hp() == 0) // need to end turn if Avatar died
  {
    endAction();
    Game::get_game()->get_actor_manager()->startActors();
    return;
  } else if (player->attack_select_next_weapon(true) == false) {
    player->subtract_movement_points(10);
    game->get_actor_manager()->startActors(); // end player turn
    endAction();
  } else {
    if (game->get_game_type() == NUVIE_GAME_U6) {
      if (view_manager->u6_033a_pending() || U6ObjListBridge::get()->peek_033a()) { U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_PANEL); } // plan 113s S3c-1: 0x2DB8A
      // [U6 orig] plan 109i-42 §194: 0x2D865:67-72 - the next weapon's range 0x2BA04; a cursor beyond it goes to 5, 5
      Obj *w = player->u6_current_weapon_obj();
      Actor *wa = w ? NULL : player->u6_current_weapon_actor(); // plan 109 §513 D2b-2a: an actor record's type
      if (w || wa || player->u6_current_weapon_free()) {
        // A free record is taken only with range 1 (0x2BA04).
        const uint16 range = w || wa ? game->get_script()->call_get_weapon_range(w ? w->obj_n : wa->get_obj_n()) : 1;
        if (u6_attack_cell) {
          // [U6 orig] 0x2DA27-0x2DA5E: a mouse pick leaves the stored cell for the next read.
          u6_place_cell();
          u6_clamp_attack_cell(range);
        } else
          player->u6_attack_recentre(range);
      }
    }
    map_window->set_show_cursor(true);
    mode = ATTACK_MODE; // FIXME: need to return after WAIT_MODE
    //endAction(false);
    //newAction(ATTACK_MODE);
  }
}

bool Event::attack() {
  U6ObjListBridge::get()->code_run(U6RefCode::H_ATTACK); // plan 112t
  u6_attack_hidden_first = false; // A mouse pick can finish the hidden first read.
  // [U6 orig] 0x2D865 ends every attempt with ds:1A27 + 1 (plan 109i-42 §143b) - after the attack, on every way out
  struct U6AttackStep {
    bool on;
    U6AttackStep(bool u6) : on(u6) {}
    ~U6AttackStep() { if(on) U6ObjListBridge::get()->player_attack_step(); }
  } u6_attack_step(game->get_game_type() == NUVIE_GAME_U6);
  // [U6 orig] plan 109 §513 W6-1b-6a-2d-1: after the latch 0x2D865 reads B6B3 / B6DF / B6AF / B6B1 as they are - the target
  // square is B6AF / B6B1, not the cursor's
  const bool latched = u6_attack_latched;
  u6_attack_latched = false; // (the first weapon only: the next weapon's read is ordinary)
  if (!latched)
    u6_leave_cross();
  if (game_type_u6() && !game->is_new_style())
    map_window->set_show_cursor(false); // [U6 orig] plan 128: Enter's 0x16A3A - no cross in the attack's pictures; after a press u6_cross
  MapCoord target = latched ? MapCoord((uint16) u6_pick_x, (uint16) u6_pick_y, player->get_actor()->get_z())
                            : map_window->get_cursorCoord();
  // [U6 orig] plan 109i-42 §194: 0x2DB66-0x2DB69 - ds:04A7 = b6b3 after the command's first input only (0x15747's map
  // record: the last view's shown square, then 0x2B8E1 with the controlled actor; else -1), before 0x2D865's ammo / name
  // plan 109i-42 §195: the same input's b6b3 / b6df name the target in 0x2D865 (every weapon's input)
  bool u6_ok = false;
  int u6_r = -1, u6_dark = 0;
  const bool latched_neg = latched && (u6_pick_x < 0 || u6_pick_y < 0);
  bool u6_latched_off = false; // (W6-1b-6a-2d-2: the stale B6B3 is not the square's record)
  if (latched && game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active()) {
    // the stale words; equal to the record the ordinary pick of that square gives -> the ordinary square attack (2d-1),
    // otherwise (B6B3 off the hit square: 0x2D13D's EC9E = B6B3) a named stop for 2d-2, the square attack kept
    u6_r = (sint16) u6_pick_rec;
    u6_dark = u6_pick_dark;
    u6_ok = true;
    if (U6ObjListBridge::get()->atk_index == 0)
      player->u6_attack_record = u6_r;
    if (!U6ObjListBridge::get()->active())
      u6_ok = false;
  } else if (game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active()) {
    u6_r = U6ObjListBridge::get()->spell_target(target.x, target.y, target.z, 0, u6_ok, &u6_dark);
    if (U6ObjListBridge::get()->atk_index == 0)
      player->u6_attack_record = u6_ok ? u6_r : -1;
    if (u6_ok) {
      u6_pick_rec = u6_r; // [U6 orig] §244: every weapon's input is 0x17099 -> 0x15747 (0x2DB5F, 0x2DB8F)
      u6_pick_dark = u6_dark;
    }
    if (!U6ObjListBridge::get()->active())
      u6_ok = false;
  }
  Actor *p = player->get_actor();
  Actor *actor = latched ? (latched_neg ? NULL : game->get_actor_manager()->get_actor(target.x, target.y, target.z))
                         : map_window->get_actorAtCursor();
  bool tile_is_black = !latched && map_window->tile_is_black(target.x, target.y); // (the original reads B6DF only)

  // plan 109i-42 §154: U6 names the weapon by its place in 0x2D7B5's list, not by a slot
  Obj *cur_weapon = game->get_game_type() == NUVIE_GAME_U6 ? player->u6_current_weapon_obj() : p->get_weapon_obj(player->get_current_weapon());
  Actor *cur_weapon_actor = (game->get_game_type() == NUVIE_GAME_U6 && !cur_weapon) ? player->u6_current_weapon_actor() : NULL; // (D2b-2a)
  Obj *cur_weapon_phantom = (game->get_game_type() == NUVIE_GAME_U6 && !cur_weapon && !cur_weapon_actor) ? player->u6_current_weapon_phantom() : NULL; // (D2b-2b-1, script-owned)
  if (game->get_script()->call_out_of_ammo(p, cur_weapon ? cur_weapon : cur_weapon_phantom, true, cur_weapon_actor)) {
    // the function prints out the message
    try_next_attack(); // SE and MD have weapons that need ammo and only take up 1 slot
    return true;
  } else if (latched_neg && u6_ok && u6_r < 0 && !u6_dark
             && (abs(u6_pick_x - (int) p->get_x()) >= 8 || abs(u6_pick_y - (int) p->get_y()) >= 8)
             && (cur_weapon || cur_weapon_actor || cur_weapon_phantom
                 ? game->get_script()->call_get_weapon_range(cur_weapon ? cur_weapon->obj_n : cur_weapon_actor ? cur_weapon_actor->get_obj_n()
                                                                                                    : cur_weapon_phantom->obj_n) : 1) < 9) {
    // [U6 orig] 0x2D865 with a panel press's words (B6B3 -1, B6B1 -1): the terrain name of that square (0x18C09 masks it), "\n", then
    // 0x2D13D: 0x2DBDE gives 9 for 8 squares and more, above the weapon's range -> 2: "Out of range!", 04A7 = -1, the sound
    U6ObjListBridge *b = U6ObjListBridge::get();
    const int t = b->terrain_tile(b->model(), b->model().level, u6_pick_y, u6_pick_x);
    scroll->display_string(t >= 0 && t < 2048 ? game->get_tile_manager()->u6_look_text((uint16) t, MsgScroll::u6_plural) : "");
    scroll->display_string(".\n\nOut of range!\n");
    map_window->set_show_cursor(false);
    player->u6_attack_record = -1;
    game->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
    try_next_attack();
    return true;
  } else if (latched_neg && u6_ok && u6_r != p->get_actor_num()) {
    // [U6 orig] W6-1b-6a-2d-1: B6AF / B6B1 with -1 (an inventory pick's words) - 0x2D865 reads that square (the terrain name
    // 0x17E4:0DC9, or after "nothing!" / the name 0x1D351 / 0x2AFF:214D): not modelled - a named stop, the command ended
    if (u6_r < 0 && u6_dark)
      scroll->display_string("nothing!\n");
    else if (u6_r >= 0) {
      Actor *ra = u6_r < 0x100 ? game->get_actor_manager()->get_actor((uint8)u6_r) : NULL;
      Obj *ro = u6_r >= 0x100 ? U6ObjListBridge::get()->record_obj(u6_r) : NULL;
      scroll->display_string(ra ? actor_text_name(ra) : ro ? u6_name(ro) : std::string(""));
      scroll->display_string(".\n");
    }
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: latched Attack at the square %d,%d (W6-1b-6a-2d, recorded)\n", u6_pick_x, u6_pick_y);
    player->subtract_movement_points(10);
    endAction(true);
    return true;
  } else if (u6_ok) {
    if (latched && !latched_neg && u6_r >= 0 && u6_r != p->get_actor_num() && U6ObjListBridge::get()->idle_for_query()) {
      // (W6-1b-6a-2d-1, after the ammo check: the stale B6B3 against the record an ordinary pick of the square gives)
      bool okn = false;
      int dn = 0;
      int rn = U6ObjListBridge::get()->spell_target(target.x, target.y, target.z, 0, okn, &dn);
      if (okn && rn != u6_r) {
        // [U6 orig] W6-1b-6a-2d-2: 0x2D13D:71 EC9E = the stale B6B3 - the hit / damage go to it, the square stays the aim
        U6ObjListBridge::get()->latched_ec9e = u6_r;
        u6_latched_off = true;
        if (getenv("U6_OBJLIST_TRACE"))
          fprintf(stderr, "U6OBJLIST latched Attack: EC9E = B6B3 %d off the hit square %d,%d (record %d there)\n",
                  u6_r, (int) target.x, (int) target.y, rn);
      }
    }
    // [U6 orig] plan 109i-42 §195: 0x2D865 (export 2D865_FUN_2aff_2875.c:26-45) - b6b3 < 0: b6df ? "nothing!\n" : 0x1D0DB(0x18C09 terrain tile) "%s.\n";
    // b6b3 == the controlled actor: "pass.\n" (no attack, next weapon); else 0x1D15C(b6b3) "%s.\n"
    U6ObjListBridge *b = U6ObjListBridge::get();
    if (u6_r < 0) {
      if (u6_dark)
        scroll->display_string("nothing!\n");
      else {
        int t = b->terrain_tile(b->model(), b->model().level, target.y, target.x);
        scroll->display_string(t >= 0 && t < 2048 ? game->get_tile_manager()->u6_look_text((uint16)t, MsgScroll::u6_plural) : "");
        scroll->display_string(".\n");
      }
    } else if (u6_r == p->get_actor_num()) {
      scroll->display_string("pass.\n");
      try_next_attack();
      return true;
    } else {
      Actor *ra = u6_r < 0x100 ? game->get_actor_manager()->get_actor((uint8)u6_r) : NULL;
      Obj *ro = u6_r >= 0x100 ? b->record_obj(u6_r) : NULL;
      scroll->display_string(ra ? actor_text_name(ra) : ro ? u6_name(ro) : std::string(""));
      scroll->display_string(".\n");
    }
    // [U6 orig] plan 109i-42 §247: 0x2D865:46-49 - a target other than the attacker with B6B3 < 0 (a black square) takes
    // B6B3 = 0x2B8E1(B6B1, B6AF, the attacker) before 0x2D13D
    int struck = u6_r;
    if (u6_r < 0 && b->active() && b->idle_for_query()) {
      const unsigned g0 = b->generation();
      bool ok2 = false;
      int r2 = b->combat_obj_at(target.x, target.y, p, ok2);
      if (ok2 && b->active() && b->generation() == g0)
        struck = u6_pick_rec = r2;
    }
    // plan 128: the one struck is the one named, a companion too (0x2D13D: EC9E = B6B3); the controlled actor's own square gives
    // b6b3 = itself (pass above). Without such a record nuvie's choice: another actor on a party member's square
    if (u6_latched_off) // [U6 orig] W6-1b-6a-2d-2: the foe is the stale record (an actor here; an object through the Lua)
      actor = u6_r < 0x100 ? game->get_actor_manager()->get_actor((uint8) u6_r) : NULL;
    else if (struck > 0 && struck < 0x100)
      actor = game->get_actor_manager()->get_actor((uint8) struck);
    else if (actor && actor->is_in_party() && actor->get_alignment() == ACTOR_ALIGNMENT_GOOD) {
      Actor *a = game->get_actor_manager()->get_actor(actor->get_x(), actor->get_y(), actor->get_z(), true, actor);
      if (a)
        actor = a;
    }
  } else if (tile_is_black)
    scroll->display_string("nothing!\n");
  else if (actor) {
    if (actor->get_actor_num() == player->get_actor()->get_actor_num() //don't attack yourself.
        || (actor->is_in_party() && actor->get_alignment() == ACTOR_ALIGNMENT_GOOD)) {
      ActorManager *actor_manager = game->get_actor_manager();
      Actor *a = actor_manager->get_actor(actor->get_x(), actor->get_y(), actor->get_z(), true, actor);
      if (a) // exclude previous target if we find another actor
        actor = a;
      else if (actor->get_actor_num() == player->get_actor()->get_actor_num()) {
        scroll->display_string("pass.\n");
        if (game->get_game_type() == NUVIE_GAME_U6) {
          // [U6 orig] 0x2D865:38-80 (plan 109i-42 §149): "pass." makes no attack; the attempt still counts (ds:1A27 + 1) and
          // the command goes on with the next weapon, or ends with 0x2DA99's one cost 0x26CC4(10) (0x2DBC6)
          try_next_attack();
          return true;
        }
        player->subtract_movement_points(10);
        endAction(true);
        return true;
      }
    }
    if (actor->is_visible()) {
      // [U6 orig] 0x2D926: 0x1D15C's name, then ds:1BF9 "%s.\n" (plan 109i-42 §157)
      scroll->display_string(actor_text_name(actor));
      scroll->display_string(".\n");
    }
  }
  if (!u6_ok && (!actor || !actor->is_visible()) && !tile_is_black) {
    Obj *obj = map_window->get_objAtCursor();
    if (obj && (!obj->is_on_map() || !map_window->tile_is_black(obj->x, obj->y, obj))) {
      scroll->display_string(game->get_game_type() == NUVIE_GAME_U6 ? u6_name(obj) // [U6 orig] 0x2D926 (plan 109i-39b)
                             : std::string(obj_manager->get_obj_name(obj->obj_n, obj->frame_n)));
      scroll->display_string(".\n");
    } else {
      scroll->display_string(game->get_game_map()->look(target.x, target.y, target.z));
      scroll->display_string(".\n");
    }
  }

  // [U6 orig] plan 126 3-B: 0x2D865 clears 04BE / 0492 after the last weapon (2D865.c 77-78) - its cursor stays on the target
  // while the missile flies and the hit flashes
  if (!u6_cursor_active())
    map_window->set_show_cursor(false);
  // [U6 orig] 0x2D865:45-46 (plan 109i-42 §149): "\n" (ds:1BD0) after the target's name, before 0x2D13D; Player::attack's
  // "Out of range!\n" follows it
  if (game->get_game_type() == NUVIE_GAME_U6)
    scroll->display_string("\n");
  player->attack(target, actor);
  U6ObjListBridge::get()->latched_ec9e = -1; // (the first weapon's attack only)

  try_next_attack();

  return true;
}

bool Event::get_start() {
  if (game->user_paused())
    return false;
  if (game->get_script()->call_is_ranged_select(GET))
    get_target("Get-");
  else
    get_direction("Get-");
  return true;
}

bool Event::push_start() {
  if (game->user_paused())
    return false;
  push_obj = NULL;
  push_actor = NULL;
  if (game->get_script()->call_is_ranged_select(MOVE))
    get_target("Move-");
  else
    get_direction("Move-");
  return true;
}

/* Get object into an actor. (no mode change) */
bool Event::perform_get(Obj *obj, Obj *container_obj, Actor *actor) {
  bool got_object = false;
  bool can_perform_get = false;
  //float weight;
  if (game->user_paused())
    return (false);

  if (obj) {
    if (!actor)
      actor = player->get_actor();

    if (obj->is_on_map() && u6_pick_is_black(obj->x, obj->y, obj)) {
      scroll->display_string("nothing");
    } else {
      scroll->display_string(obj_manager->look_obj(obj));

      if (game->using_hackmove())
        can_perform_get = true;
      else if (!map_window->can_get_obj(actor, obj)) {
        scroll->display_string("\n\nCan't reach it.");
      } else if (obj->is_on_map()) {
        MapCoord target(obj->x, obj->y, obj->z);
        if (!game->get_script()->call_is_ranged_select(GET)
            && player->get_actor()->get_location().distance(target) > 1
            && map_window->get_interface() == INTERFACE_NORMAL) {
          scroll->display_string("\n\nOut of range!");
        } else if (obj_manager->obj_is_damaging(obj, actor)) {
          return false;
        } else {
          can_perform_get = true;
        }
      } else {
        can_perform_get = true;
      }
    }
  } else
    scroll->display_string("nothing");

  if (can_perform_get) {
    // perform GET usecode (can't add to container)
    if (usecode->has_getcode(obj) && (usecode->get_obj(obj, actor) == false)) {
      game->get_script()->call_actor_subtract_movement_points(actor, 3);
      scroll->command_prompt();
      map_window->updateBlacking();
      return (false); // ???
    }

    got_object = game->get_script()->call_actor_get_obj(actor, obj, container_obj);
  }

  scroll->display_string("\n");
  scroll->command_prompt();
  map_window->updateBlacking();
  return (got_object);
}

/* Get object at selected position, and end action. */
bool Event::get(sint16 rel_x, sint16 rel_y) {
  uint16 x, y;
  uint8 level;

  player->get_location(&x, &y, &level);
  return get(MapCoord((uint16) (x + rel_x), (uint16) (y + rel_y), level));
}

bool Event::get(MapCoord coord) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_GET); // plan 112t
  if (game->get_game_type() == NUVIE_GAME_U6 && map_window->get_interface() == INTERFACE_NORMAL) {
    bool got = u6_get(coord);
    view_manager->update();
    endAction();
    return got;
  }
  Obj *obj = obj_manager->get_obj(coord.x, coord.y, coord.z, OBJ_SEARCH_TOP, OBJ_EXCLUDE_IGNORED);
  bool got_object;
  if (!game->is_new_style())
    got_object = perform_get(obj, view_manager->get_inventory_view()->get_inventory_widget()->get_container(),
                             player->get_actor());
  else
    got_object = perform_get(obj, NULL, player->get_actor());
  view_manager->update(); //redraw views to show new item.
  endAction();

  return got_object;
}

bool Event::use_start() {
  if (game->user_paused())
    return false;
  if (game->get_script()->call_is_ranged_select(USE))
    get_target("Use-");
  else
    get_direction("Use-");

  return true;
}

/* [U6 orig] plan 118: every Use that passes the tests before the table 0x6467 ends at 0x35F2C - 5 points, 0x18F86 (the view 0x1EE03 and
 * the idle passes read) and 0x12C6C - after all its handler did: here a Use may still wait for a text, a shot, its script or the Cast it
 * began when use() returns, so the two calls are made at the command's end or, later, in the first frame nothing is waited for */
void Event::u6_use_paid() {
  if (!game_type_u6())
    return;
  u6_use_spent = true;
  u6_use_gen = U6ObjListBridge::get()->generation();
  u6_use_tail(false);
}

void Event::u6_use_tail(bool ending) {
  if (!u6_use_spent)
    return;
  U6ObjListBridge *b = U6ObjListBridge::get();
  if (u6_use_gen != b->generation()) { // (another game was loaded)
    u6_use_spent = false;
    return;
  }
  if (game->user_paused() || scroll->is_input_open() || (usecode && usecode->is_script_running())
      || (!ending && mode != MOVE_MODE && mode != USE_MODE)) // (USE_MODE: an instrument's last key in the original+ styles leaves it)
    return;
  u6_use_spent = false;
  b->spell_effects(1, "use");
}

bool Event::use(Obj *obj, const MapCoord *use_square) {
  u6_use_spent = false;
  U6ObjListBridge::get()->code_run(U6RefCode::H_USE); // plan 112t
  U6ObjListBridge::CallOwner owner(U6ObjListBridge::get());
  const bool was_active = owner.bridge->active();
  const auto cancelled = [&]() { return game->get_game_type() == NUVIE_GAME_U6
      && (!owner.same() || (was_active && !owner.bridge->active())); };
  if (game->user_paused())
    return false;
  if (!u6_use_latched && obj && obj->is_on_map() && u6_pick_is_black(obj->x, obj->y, obj)) { // (W6-1b-6a-2c-4: not after the latch)
    Obj *bottom_obj = obj_manager->get_obj(obj->x, obj->y, obj->z, false);
    if (game->get_game_type() == NUVIE_GAME_U6 && bottom_obj->obj_n == OBJ_U6_SECRET_DOOR // hack for frame 2
        && !map_window->tile_is_black(obj->x, obj->y, bottom_obj))
      obj = bottom_obj;
    else
      obj = NULL;
  }
  if (!obj) {
    scroll->display_string("nothing\n");
    endAction(true);
    return true;
  }
  MapCoord target(obj->x, obj->y, obj->z);
  MapCoord player_loc = player->get_actor()->get_location();
  bool display_prompt = true;

  scroll->display_string(u6_name(obj)); // [U6 orig] 0x358CF: the name alone (plan 109i-39b)
  scroll->display_string("\n");

  bool usable = usecode->has_usecode(obj);
  // [U6 orig] 0x35910 (plan 109i-42 §211): aboard (ds:2C54 == ds:8E50) 0x35785 refuses with "\n" + "Not while aboard
  // ship!\n" after the usable test 0x2F86E (type only: the ten types are always usable there, whatever the frame) and
  // before the turn and the range tests
  bool aboard_refused = game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard() && u6_aboard_use_refused(obj, NULL);
  // [U6 orig] 0x35947 skips map range for flags&0x18; orb 0x57 also skips the door reach predicate 0x21B69.
  // A map container's child has parent data in x/y, not map coordinates. Correct the orb and passthroughs here.
  bool map_container_orb = game->get_game_type() == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_ORB_OF_THE_MOONS
      && obj->is_in_container() && !obj->is_in_inventory();
  bool passthrough = game->get_game_type() == NUVIE_GAME_U6
      && (obj->obj_n == OBJ_U6_V_PASSTHROUGH || obj->obj_n == OBJ_U6_H_PASSTHROUGH);
  bool map_container_passthrough = passthrough && obj->is_in_container() && !obj->is_in_inventory();
  bool map_container_crate = game->get_game_type() == NUVIE_GAME_U6
      && (obj->obj_n == OBJ_U6_CRATE || obj->obj_n == OBJ_U6_BARREL)
      && obj->is_in_container() && !obj->is_in_inventory();
  bool map_container_use = map_container_orb || map_container_passthrough || map_container_crate;
  // [U6 orig] 0x35A3A/0x21B69: a map crank is not a door and skips the reach barrier; the adjacent range test still applies.
  bool map_crank = game->get_game_type() == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_CRANK && obj->is_on_map();
  // [U6 orig] 0x21B69 returns false for BA/C0: crate/barrel Use skips the door-only reach predicate too.
  bool map_crate = game->get_game_type() == NUVIE_GAME_U6 && obj->is_on_map()
      && (obj->obj_n == OBJ_U6_CRATE || obj->obj_n == OBJ_U6_BARREL);
  // [U6 orig] 0x359C1-0x359E3: Use range also reads B6AF/B6B1, with signed 16-bit abs and no map wrapping.
  uint16 use_x = use_square ? use_square->x : obj->x, use_y = use_square ? use_square->y : obj->y;
  // [U6 orig] plan 109i-42 §219p: 0x359C1-0x359E3 measure every map record from the picked square B6AF / B6B1 (the
  // anchor only when no square was picked), signed 16-bit differences, no world wrap
  bool out_of_use_range = (map_crate || game->get_game_type() == NUVIE_GAME_U6)
      ? (U6Combat::abs16((int)use_x-player_loc.x) >= 2 || U6Combat::abs16((int)use_y-player_loc.y) >= 2)
      : player_loc.distance(target) > 1;
  // [U6 orig] plan 109i-42 §217: 0x359C1-0x359E3 measure from roster[2C54]'s location bytes - in the selector alias the
  // member inside record 0 reads (0, Y & 0x3C0): raw signed differences, no wrap
  int sel_x, sel_y;
  if (game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->selected_in_record0(player->get_actor(), &sel_x, &sel_y))
    out_of_use_range = U6Combat::abs16((int)use_x - sel_x) >= 2 || U6Combat::abs16((int)use_y - sel_y) >= 2;
  // [U6 orig] 0x35A3A/0x21B69: map vehicles also skip the door-only reach barrier.
  bool map_vehicle = game->get_game_type() == NUVIE_GAME_U6 && obj->is_on_map()
      && (obj->obj_n == OBJ_U6_SHIP || obj->obj_n == OBJ_U6_SKIFF || obj->obj_n == OBJ_U6_RAFT
          || obj->obj_n == OBJ_U6_INFLATED_BALLOON);
  bool u6 = game->get_game_type() == NUVIE_GAME_U6;
  // [U6 orig] plan 109 §513 2c-1 stage 3c-1: 0x35A9C compares ds:2C54 with ds:04B3 (the panel's member slot), not the
  // holder - with E70D's actor shown (Pickpocket's target kept) the slot is the inventory view's member
  Actor *u6_slot_04b3 = obj->get_actor_holding_obj();
  if (game_type_u6() && u6_slot_04b3) {
    InventoryView *iv = view_manager->get_inventory_view();
    if (iv && view_manager->get_current_view() == (View *)iv && iv->u6_e70d_shown() && u6_slot_04b3 == view_manager->u6_e70d_actor()) {
      Actor *member = player->get_party()->get_actor(iv->get_party_member_num());
      if (member)
        u6_slot_04b3 = member;
    }
  }
  bool u6_not_in_hand = u6 && obj->is_readied() && obj->obj_n != OBJ_U6_TORCH
      && (player->u6_aboard() || u6_slot_04b3 != player->get_actor());
  if (usable && !aboard_refused && obj->is_on_map())
    u6_face_cursor(); // [U6 orig] 0x35809: a usable map record turns the selected member before the range test (plan 102b)
  if(cancelled()) return true;
  if (aboard_refused) {
    scroll->display_string("\nNot while aboard ship!\n");
  } else if (!usable) {
    scroll->display_string("\nNot usable\n");
    DEBUG(0, LEVEL_DEBUGGING, "Object %d:%d\n", obj->obj_n, obj->frame_n);
  } else if (!obj->is_in_inventory() && !map_container_use && map_window->get_interface() == INTERFACE_NORMAL
      && !(game->get_game_type() == NUVIE_GAME_U6 && obj->is_in_container()) // [U6 orig] §219p: 0x35947 (& 0x18) skips the range
      && !game->get_script()->call_is_ranged_select(USE) && out_of_use_range) {
    scroll->display_string("\nOut of range!\n");
    if (map_crate)
      DEBUG(0, LEVEL_DEBUGGING, "selected Use square out of range: %u,%u\n", use_x, use_y);
    else
      DEBUG(0, LEVEL_DEBUGGING, "distance to object: %d\n", player_loc.distance(target));
  } else if (u6 && obj->is_on_map() && U6ObjListBridge::get()->use_blocked(obj) == 1) {
    // [U6 orig] plan 109i-42 §219m: 0x35A3A-0x35A99 after the range test - a door whose square's first record is not a
    // door / flags3 & 0x10 tile, or a secret door under another record: "Not now!", ending at 0x35F4D (no 0x26CC4 cost)
    scroll->display_string("\nNot now!\n");
  } else if (u6_not_in_hand) {
    // [U6 orig] plan 109i-42 §219m: 0x35A9C-0x35ACA - the selected slot (ds:2C54) is not the viewed inventory's (ds:04B3),
    // a readied record, not a torch 0x5A: "Must be in your hand.", no cost. A readied object is picked from its
    // holder's doll, so the holder stands for 04B3; aboard the selected slot is the party count (no member)
    scroll->display_string("\nMust be in your hand.\n");
  } else if (!game_type_u6() // [U6 orig] plan 109 §513 3c-1: 0x35809 has no on-screen test ("Not on screen." ds:0A13 is Talk's only)
      && !player->in_party_mode() && obj->is_in_inventory() && !obj->get_actor_holding_obj()->is_onscreen()) {
    scroll->display_string("\nNot on screen.\n");
  } else if (game->get_game_type() != NUVIE_GAME_U6 // [U6 orig] §219m: the original Use has no reach / wall / line test
      && !obj->is_in_inventory() && !map_container_use && !map_crank && !map_crate && !passthrough && !map_vehicle && !game->get_script()->call_is_ranged_select(USE)
      && !map_window->can_get_obj(player->get_actor(), obj) && player_loc != target) {
    scroll->display_string("\nCan't reach it\n");
  } else // Usable
  {
    display_prompt = use_square ? usecode->use_obj_at(obj, player->get_actor(), use_square->x, use_square->y)
                               : usecode->use_obj(obj, player->get_actor());
    if(cancelled()) return true; // the old Use cannot charge or finish a newly loaded command
    player->subtract_movement_points(MOVE_COST_USE);
    u6_use_paid();
  }

  if (mode == USE_MODE && usecode->get_running_script() == NULL) // check mode because UseCode may have changed it
    endAction(display_prompt);
  return true;
}

bool Event::use(Actor *actor, uint16 x, uint16 y) {
  u6_use_spent = false;
  U6ObjListBridge::get()->code_run(U6RefCode::H_USE); // plan 112t
  U6ObjListBridge::CallOwner owner(U6ObjListBridge::get());
  const bool was_active = owner.bridge->active();
  const auto cancelled = [&]() { return game->get_game_type() == NUVIE_GAME_U6
      && (!owner.same() || (was_active && !owner.bridge->active())); };
  if (game->user_paused())
    return false;
  bool display_prompt = true;
  Obj *obj = actor->make_obj();
  // [U6 orig] 0x35910 (plan 109i-42 §211): aboard, 0x35785 of the actor record (its own vehicle - roster[2C54] - is not
  // refused); the ten types are usable in the original whatever nuvie's usecode table says
  bool aboard_refused = game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard() && u6_aboard_use_refused(NULL, actor);
  // [U6 orig] plan 109 §513 W6-1b-6a-2c-4: after the latch 0x35809 has no visibility test and names every record (28-36),
  // then the usable test (39-41: "\nNot usable\n")
  const bool latched = u6_use_latched;
  const bool blk = !latched && u6_pick_is_black(x, y, NULL);

  if (!blk && (latched || aboard_refused || usecode->has_usecode(actor))) {
    if (game->get_game_type() == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_HORSE_WITH_RIDER)
      scroll->display_string("horse");
    else if (latched)
      scroll->display_string(actor_text_name(actor)); // [U6 orig] W6-1b-6a-2c-4: 0x1D15C of the actor record (a member: its roster name)
    else
      scroll->display_string(u6_name(obj)); // [U6 orig] 0x358CF: the name alone (plan 109i-39b)
    scroll->display_string("\n");
  }
  if (latched && !aboard_refused && !usecode->has_usecode(actor)) {
    scroll->display_string("\nNot usable\n");
  } else if (!blk && aboard_refused) {
    scroll->display_string("\nNot while aboard ship!\n");
  } else if (!blk && usecode->has_usecode(actor)) {
    MapCoord player_loc = player->get_actor()->get_location();
    MapCoord target = MapCoord(x, y, player_loc.z);

    u6_face_cursor(); // [U6 orig] 0x35809: a usable map record turns the selected member before the range test (plan 102b)
    if(cancelled()) { delete_obj(obj); return true; }
    int sel_x, sel_y; // [U6 orig] plan 109i-42 §217: the alias's hidden selected member's location bytes (raw differences)
    bool alias_sel = game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->selected_in_record0(player->get_actor(), &sel_x, &sel_y);
    if (!alias_sel && game->get_game_type() == NUVIE_GAME_U6) { sel_x = player_loc.x; sel_y = player_loc.y; alias_sel = true; } // [U6 orig] §219p: signed, no wrap
    if ((alias_sel ? (U6Combat::abs16((int)x - sel_x) >= 2 || U6Combat::abs16((int)y - sel_y) >= 2) : player_loc.distance(target) > 1)
        && map_window->get_interface() == INTERFACE_NORMAL) {
      scroll->display_string("\nOut of range!\n");
      DEBUG(0, LEVEL_DEBUGGING, "distance to object: %d\n", player_loc.distance(target));
    } else if (game->get_game_type() != NUVIE_GAME_U6 && !can_get_to_actor(actor, x, y)) // [U6 orig] §219o: 0x35809-0x35AF2 has no line test for an actor
      scroll->display_string("\nBlocked.\n");
    else {
      U6ObjListBridge::get()->use_actor_target = actor->get_actor_num();   // plan 109 §474: the Use is about this actor
      display_prompt = usecode->use_obj(obj, player->get_actor());
      U6ObjListBridge::get()->use_actor_target = -1;
      if(cancelled()) { delete_obj(obj); return true; }
      player->subtract_movement_points(5);
      u6_use_paid();
    }
  } else {
    scroll->display_string("nothing\n");
    DEBUG(0, LEVEL_DEBUGGING, "Object %d:%d\n", obj->obj_n, obj->frame_n);
  }
// FIXME: usecode might request input, causing the obj to be accessed again,
// so we can't delete it in that case
  assert(mode == USE_MODE || game->user_paused());
  delete_obj(obj); // we were using an actor so free the temp Obj
  if (mode == USE_MODE) // check mode because UseCode may have changed it
    endAction(display_prompt);
  return (true);
}

bool Event::use(sint16 rel_x, sint16 rel_y) {
  map_window->centerCursor();
  map_window->moveCursorRelative(rel_x, rel_y);
  return use(map_window->get_cursorCoord());
}

static Obj *u6_get_under(ObjManager *om, TileManager *tm, uint16 x, uint16 y, uint8 z, Obj *except);

bool Event::use(MapCoord coord) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_USE); // plan 112t
  if (game->user_paused())
    return false;
  u6_pick_command('U'); // [U6 orig] §246: 0x35809:14-28 (the B6B3 mirror)

  /* [U6 orig] plan 109i-42 §213: aboard (ds:2C54 == ds:8E50, roster[2C54] = record 0) the picked record is 0x15747's
   * (the view test, then 0x2B8E1 with the vehicle: a live selectable actor before the objects there), turned by 0x2D04C
   * (a horse's rear -> its head, a part of the boarded ship -> record 0); an actor stays the target - 0x35847 skips the
   * not-aboard redirect to the object under it (0x2FFA9) unless its tile is Ignore (tileflag3 & 0x10). An actor whose
   * type is not usable (ds:1C30) gets its 0x1D15C name and "\nNot usable\n". Only for actor 0 aboard: in the selector
   * alias the selected member is inside record 0 and the bridge's query stops for it (with the position helpers, B).
   * Bounded: the Ignore redirect looks at the objects anchored on the actor's square (0x2FFA9 also sees covering
   * ones); an object record keeps nuvie's lookup below. */
  if (game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard() && (player->get_actor()->get_actor_num() == 0
      || U6ObjListBridge::get()->selected_in_record0(player->get_actor()))) { // §217: also the alias's hidden selected member
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bool ok = false;
    int r = bridge->active() ? bridge->spell_target(coord.x, coord.y, coord.z, 0, ok) : -1;
    if (ok && r >= 0) {
      bool rok = false;
      r = bridge->combat_resolve(r, rok);
      ok = rok;
    }
    if (ok && r < 0) {
      scroll->display_string("nothing\n");
      endAction(true);
      return true;
    }
    if (ok && r < 0x100) {
      Actor *a = game->get_actor_manager()->get_actor((uint8)r);
      Tile *t = game->get_tile_manager()->get_original_tile(obj_manager->get_obj_tile_num(a->get_obj_n()) + a->get_frame_n());
      if (t && (t->flags3 & TILEFLAG_IGNORE)) {
        Obj *under = u6_get_under(obj_manager, game->get_tile_manager(), a->get_x(), a->get_y(), a->get_z(), NULL);
        if (!under) {
          scroll->display_string("nothing\n");
          endAction(true);
          return true;
        }
        // [U6 orig] 0x358AA: the redirected record goes through 0x2D04C again (a body part -> its owner)
        int ur = bridge->obj_record(under);
        bool uok = false;
        int rr = ur >= 0 ? bridge->combat_resolve(ur, uok) : -1;
        if (!uok || rr < 0 || rr >= 0x100)
          return use(under, &coord);
        a = game->get_actor_manager()->get_actor((uint8)rr);
      }
      if (u6_aboard_use_refused(NULL, a) || usecode->has_usecode(a))
        return use(a, coord.x, coord.y);
      scroll->display_string(actor_text_name(a));
      scroll->display_string("\n");
      scroll->display_string("\nNot usable\n");
      endAction(true);
      return true;
    }
  }

  /* [U6 orig] plan 129: 0x35809:14-28 - a picked part (a dragon's wing ..) is turned into the one it belongs to, and he into the thing
   * under his own square (0x2FFA9); the range is measured to the aimed square */
  int prec, pdark;
  if (game_type_u6() && map_window->get_interface() == INTERFACE_NORMAL && !player->u6_aboard()
      && u6_map_pick_query(coord.x, coord.y, coord.z, prec, pdark) && prec >= 0x100) {
    U6ObjListBridge *b = U6ObjListBridge::get();
    Obj *part = b->command_obj(prec);
    bool ok = false;
    const int r = part && part->is_actor_obj() ? b->pick_transform('U', prec, coord.x, coord.y, false, false, ok) : -1;
    if (ok && r < 0) {
      scroll->display_string("nothing\n");
      endAction(true);
      return true;
    }
    if (ok && r < 0x100) {
      Actor *a = game->get_actor_manager()->get_actor((uint8) r);
      if (usecode->has_usecode(a))
        return use(a, coord.x, coord.y);
      scroll->display_string(actor_text_name(a));
      scroll->display_string("\n\nNot usable\n");
      endAction(true);
      return true;
    }
    if (Obj *o = ok ? b->command_obj(r) : NULL)
      return use(o, &coord);
  }

  if (!u6_pick_is_black(coord.x, coord.y, NULL)) {
    Actor *actor = u6_pick_man(coord.x, coord.y, coord.z, game->get_actor_manager()->get_actor(coord.x, coord.y, coord.z));
    Obj *obj = map_window->get_objAtCoord(coord, OBJ_SEARCH_TOP, OBJ_EXCLUDE_IGNORED, true);

    if (obj && obj->is_on_map() && u6_pick_is_black(obj->x, obj->y, obj)) {
      Obj *bottom_obj = obj_manager->get_obj(obj->x, obj->y, obj->z, false);
      if (game->get_game_type() == NUVIE_GAME_U6 && bottom_obj->obj_n == OBJ_U6_SECRET_DOOR // hack for frame 2
          && !map_window->tile_is_black(obj->x, obj->y, bottom_obj))
        obj = bottom_obj;
      else
        obj = NULL;
    }
    bool visible_actor = actor && actor->is_visible();

    if (obj && (!visible_actor || !usecode->has_usecode(actor)))
      return (use(obj, &coord));
    if (visible_actor) {
      return (use(actor, coord.x, coord.y));
    }
  }

  scroll->display_string("nothing\n");
  endAction(true);
  return true;
}

bool Event::look_start() {
  if (game->user_paused())
    return (false);
  get_target("Look-");
  return true;
}

/* Returns true if object can be searched. (false if prompt shouldn't be shown)
 */
bool Event::look(Obj *obj) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_LOOK); // plan 112t
  if (game->user_paused())
    return (false);

  if (obj) {
    if (game->get_game_type() == NUVIE_GAME_U6 && !u6_look_first) { // (plan 124: uVar11 is the picked thing's type - a sign's)
      if (obj->obj_n == OBJ_U6_STATUE_OF_MONDAIN
          || obj->obj_n == OBJ_U6_STATUE_OF_MINAX
          || obj->obj_n == OBJ_U6_STATUE_OF_EXODUS) {
        Actor *actor = game->get_actor_manager()->get_actor(obj->quality);
        look(actor);
        return false;
      } else if (obj->obj_n == OBJ_U6_SPELLBOOK && u6_spellbook_opens(obj)) {
        // [U6 orig] plan 109i-42 §217b: a refused spellbook takes the ordinary Look below (its search finds nothing)
        looking_at_spellbook = true;
        u6_look_panel_version = 0;
        // [U6 orig] plan 109 §513 W6-1b-6b-3b: the list's 0x17099 read keeps the pick's ds:0492 - 0 after Enter on the map
        // cursor (16399.c 243-249) or a cursor hidden by space / ESC, 2 for the inventory focus (S14b-1), else 1 (a mouse
        // result leaves it, 16399.c 41-58)
        u6_look_list_0492 = (u6_enter_pick || u6_prompt_was_hidden) ? 0 : u6_cmd_focus2 ? 2 : 1;
        map_window->u6_cross = false; // (the list's read has its own cursor)
        game->get_script()->call_look_obj(obj);
        Actor *reader = obj->get_actor_holding_obj();
        if (!reader)
          reader = player->get_actor();
        if (game_type_u6()) {
          // [U6 orig] plan 109 §513 3e: 302F7.c 131-132 compare the book's immediate parent with roster[0..8) - a book in a
          // bag, or one an actor outside the roster holds (E70D), is read with the selected actor's reagents
          Actor *direct = obj->is_in_inventory() && !obj->is_in_container() ? obj->get_actor_holding_obj() : NULL;
          const uint8 *ro = player->get_party()->u6_raw_roster();
          reader = player->get_actor();
          for (int i = 0; direct && i < 8; i++)
            if (ro[i] == direct->get_actor_num()) { reader = direct; break; }
        }
        // [U6 orig] plan 109i-42 §263: 0x302F7:128-136 - only the book record's own first word (its parent when held)
        // equal to a roster entry selects a member for the list; otherwise the selected actor's reagents are counted
        if (game_type_u6() && U6ObjListBridge::get()->active())
        {
          int rd = U6ObjListBridge::get()->book_reader(obj);
          reader = rd >= 0 ? game->get_actor_manager()->get_actor((uint8)rd) : player->get_actor();
        }
        view_manager->close_all_gumps();
        if (game_type_u6())
          u6_look_prev_view = view_manager->get_current_view(); // [U6 orig] plan 109 §513 3e: uVar12 = 04C0 before 0xA1
        view_manager->set_spell_mode(reader, obj, false);
        view_manager->get_current_view()->grab_focus();
        if (u6_cursor_active() && u6_look_list_0492 == 1 && u6_cell_known)
          u6_place_look_cursor();
        return false;
      }
    }
    obj_manager->print_obj(obj, false); // DEBUG
/*      if(game->is_new_style())
      {
    	  new TextEffect(obj_manager->look_obj(obj, true), MapCoord((obj->x - map_window->get_cur_x())*16,(obj->y-map_window->get_cur_y())*16,obj->z));
      }*/
    if (game->get_script()->call_look_obj(obj) == false) {
      if (scroll->u6_window_style())
        scroll->command_prompt(); // [U6 orig] plan 128: 0x145FD - the others' turns after a text read too, then the prompt
      else
        scroll->display_prompt();
      return false;
    }
  }

  return true;
}

// [U6 orig] plan 109i-42 §217b: Look 0x302F7 / 0x2FD67 measure from roster[2C54]'s location bytes - in the selector alias
// the member inside record 0 reads (0, Y & 0x3C0) (§217), else the selected (player) actor's square
void Event::u6_selected_xy(int *x, int *y) {
  if (U6ObjListBridge::get()->selected_in_record0(player->get_actor(), x, y))
    return;
  *x = player->get_actor()->get_x();
  *y = player->get_actor()->get_y();
}

// [U6 orig] 0x302F7 (0x30700..): a spellbook that is not readable opens the spell list only if 0x19D00 finds a direct
// child and the picked square B6AF/B6B1 is within 1 of roster[2C54] (signed 16-bit abs, no wrap) or the book is contained
// (flags & 0x18). A spellbook's tile is a single square, so B6AF/B6B1 is its own square. INTERFACE_NORMAL as look_sign.
void Event::u6_place_look_cursor() {
  u6_place_cell();
  map_window->set_show_cursor(true);
}

bool Event::u6_look_panel_shown() {
  return u6_look_panel_version && u6_look_panel_version == view_manager->u6_current_view_version()
      && view_manager->get_current_view() == view_manager->u6_logical_view();
}

bool Event::u6_look_panel_key(const SDL_Event *event, GUI_Widget *locked) {
  return event->type == SDL_KEYDOWN && !locked && mode == LOOK_MODE && looking_at_spellbook
      && u6_cursor_active() && u6_look_panel_shown()
      && view_manager->get_spell_view()->u6_look_key(event->key.keysym);
}

// [U6 orig] 0x16979 / 0x16D89: TAB moves between the map and the panel cursor.
bool Event::u6_look_list_tab(Actor *reader) {
  const bool switched = u6_look_panel_shown();
  const uint8 focus = u6_look_list_0492;
  InventoryView *iv = view_manager->get_inventory_view();
  if (!focus) {
    if (!switched)
      return false;
    u6_seed_cell();
  }
  if (focus == 2 || (!focus && view_manager->get_current_view() != iv)) {
    u6_look_list_focus(1);
    return true;
  }
  u6_look_list_focus(2);
  if (view_manager->get_current_view() != iv) {
    if (!switched)
      view_manager->get_spell_view()->release_focus();
    view_manager->set_current_view(iv);
    u6_look_panel_version = view_manager->u6_current_view_version();
    u6_prepare_inventory_member(switched ? player->get_actor() : reader);
    view_manager->u6_set_033a();
    view_manager->u6_panel_refresh();
  }
  iv->set_show_cursor(true);
  u6_panel_pixel();
  return true;
}

// [U6 orig] 0x17099: handled panel codes redraw and continue the Look read.
void Event::u6_look_panel_code(uint16 code) {
  View *panel = view_manager->get_current_view();
  ActorView *av = view_manager->get_actor_view();
  InventoryView *iv = view_manager->get_inventory_view();
  const bool panel_focus = u6_look_list_0492 == 2;
  int col = 0, row = 3;
  if (panel_focus) {
    if (panel == av)
      col = av->u6_cursor_button();
    else
      iv->u6_cursor_0499(col, row);
  }
  if (code == 0x91) { // [U6 orig] 0x17134 -> 0x171B7: clear focus without committing a pick.
    if (u6_look_list_0492 == 1)
      map_window->set_show_cursor(false);
    iv->set_show_cursor(false);
    u6_look_list_0492 = 0;
    u6_cmd_focus2 = false;
  }
  u6_raw_panel(code);
  u6_look_panel_version = view_manager->u6_current_view_version();
  if (panel_focus && code != 0x91) {
    if (code == 0x90)
      row = 3;
    u6_read_panel_cursor_show(col, row);
  }
}

bool Event::u6_look_panel_shortcut(const SDL_Keysym &key) {
  if (key.sym == SDLK_F9 || (key.sym == SDLK_F10 && view_manager->get_current_view() == view_manager->get_party_view()))
    return false;
  const int code = u6_read_panel_key_code(key, true);
  if (code == -1) { // [U6 orig] 0x16E31-0x16E52: combat button coordinates before decoding.
    u6_cursor_px = 0xF8;
    u6_cursor_py = 0x60;
    u6_use_read_combat(view_manager->get_inventory_view());
  } else if (code)
    u6_look_panel_code(code);
  return code != 0;
}

void Event::u6_look_panel_move(int dir) {
  if (view_manager->get_current_view() == view_manager->get_actor_view()) {
    u6_panel_cursor_erase();
    u6_sdir_stats_cursor(view_manager->get_actor_view()->u6_cursor_button() + u6_dir_step_x[dir], true);
  } else
    view_manager->get_inventory_view()->u6_cursor_move(u6_dir_step_x[dir], u6_dir_step_y[dir]);
}

// [U6 orig] 0x16A58: decode the command row before taking an object-read result.
void Event::u6_look_panel_enter(SpellView *sv) {
  u6_panel_pixel(true);
  if (view_manager->get_current_view() == view_manager->get_actor_view()) {
    const int code = u6_spell_panel_action(-1, -1, view_manager->get_actor_view()->u6_cursor_button());
    if (code == 0x92)
      u6_pick_rec = -1;
    u6_look_panel_code(code);
    return;
  }
  int area, x, y;
  view_manager->get_inventory_view()->u6_cursor_cell(area, x, y);
  if (area == 3) { // INVAREA_COMMAND
    const int code = u6_spell_panel_action(-1, -1, x);
    if (code == -1) {
      u6_use_read_combat(view_manager->get_inventory_view());
      u6_pick_dark = 0;
      u6_pick_rec = -1;
      u6_set_pick(-1, -1);
    } else {
      if (code == 0x90)
        u6_pick_rec = -1;
      u6_look_panel_code(code);
    }
    return;
  }
  int rec, px, py;
  if (!u6_panel_cursor_values(rec, px, py)) {
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: Look inventory pick outside the model\n");
    return;
  }
  u6_pick_dark = 0;
  u6_pick_rec = rec;
  u6_set_pick(px, py);
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST Look inventory code 8E record %d pick %d,%d focus %u\n",
            rec, px, py, (unsigned) u6_look_list_0492);
  sv->u6_look_result(0x8E, rec);
}

void Event::u6_look_list_focus(uint8 focus) {
  if (u6_look_list_0492 == 1)
    map_window->set_show_cursor(false);
  if (u6_look_list_0492 == 2 && u6_look_panel_shown()) {
    u6_panel_cursor_erase();
    u6_read_stats_cursor_save();
    view_manager->get_actor_view()->set_show_cursor(false);
    view_manager->get_inventory_view()->set_show_cursor(false);
  }
  u6_look_list_0492 = focus;
  u6_cmd_focus2 = false; // The Look read owns its panel focus.
  if (focus == 1 && u6_cell_known)
    u6_place_look_cursor();
}

// [U6 orig] 0x16A3A–0x16A52: use the retained cell and the ordinary map pick.
bool Event::u6_look_list_map_pick() {
  const MapCoord c = map_window->get_cursorCoord();
  u6_note_cursor_square(c.x, c.y, c.z);
  u6_set_pick(c.x, c.y);
  u6_pick_dark = 0;
  return u6_map_pick_rec(c.x, c.y, c.z);
}

// [U6 orig] 0x16D2B–0x16D86: only eligible top-row party slots give a pick.
bool Event::u6_look_list_party_pick(uint8 slot) {
  Party *party = player->get_party();
  if (slot >= party->get_party_size())
    return false;
  Actor *member = party->get_actor(slot);
  if (!member)
    return false;
  const MapCoord c = player->u6_aboard() ? u6_centre_loc() : member->get_location();
  u6_set_pick(c.x, c.y);
  u6_pick_rec = member->get_actor_num();
  u6_pick_dark = 0;
  return true;
}

/* [U6 orig] plan 109 §513 2c-1 stage 3e: every close of the Look's spell list ends at 302F7.c 172-175 - 04B3 = 0 (0x13A67
 * puts the solo slot there: set_party_member's clamp), 033A = 1, 04C0 = the view before the list (nuvie went to the
 * inventory view and kept the member). E70D stays: 0x1E2B5 still draws its actor. */
bool Event::u6_spellbook_look_end() {
  View *v = u6_look_prev_view;
  u6_look_prev_view = NULL;
  const bool had_panel = u6_look_panel_version != 0;
  const bool switched = u6_look_panel_shown();
  if (u6_cursor_active())
    u6_look_list_focus(0);
  u6_look_panel_version = 0;
  SpellView *sv = view_manager->get_spell_view();
  // A replacement or load invalidates the overdraw restore, even if it shows the same panel again.
  if (had_panel && !switched)
    return true;
  if (!game_type_u6() || !v || !sv || v == (View *)sv
      || (!switched && view_manager->get_current_view() != (View *)sv))
    return false;
  if (!switched)
    sv->release_focus();
  view_manager->set_current_view(v);
  v->set_party_member(0);
  view_manager->u6_set_033a();
  return true;
}

bool Event::u6_spellbook_opens(Obj *obj) {
  if (obj->container_count_objects() == 0)
    return false;
  if (!obj->is_on_map() || map_window->get_interface() != INTERFACE_NORMAL)
    return true;
  int sel_x, sel_y;
  u6_selected_xy(&sel_x, &sel_y);
  return U6Combat::abs16((int)obj->x - sel_x) < 2 && U6Combat::abs16((int)obj->y - sel_y) < 2;
}

/* Returns true if there was a portrait for actor. */
bool Event::look(Actor *actor) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_LOOK); // plan 112t
  ActorManager *actor_manager = game->get_actor_manager();
  sint16 p_id = -1; // party member number of actor
  bool had_portrait = false;

  if (game->user_paused())
    return (false);

  // [U6 orig] plan 109i-42 §219w: 0x302F7 calls the Look panel 0x2F969 (portrait / doll) only when not aboard (2C54 !=
  // 8E50); the statues' actors (no word, nuvie's statue redirect) keep nuvie's portrait (recorded)
  bool u6_aboard_look = game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard() && actor->get_obj_n() != 0;
  if (actor->get_actor_num() != 0 && !u6_aboard_look) {
    display_look_portrait(actor);
    had_portrait = view_manager->get_portrait_view()->get_waiting();
  }

  actor_manager->print_actor(actor); // DEBUG
  // [U6 orig] plan 109i-42 §219v: 0x302F7's actor branch - "Thou dost see ", then for a record without the party bit (or
  // aboard: 2C54 == 8E50) 0x2FED1's article of the CURRENT word's tile (0x2FCAE; an actor type is never a counted stack
  // class), then 0x1D15C (U6Actor::u6_name: the roster name of a party member, the saved word when asleep / dead, else
  // the current word) and LF. The statues' actors (no word: nuvie's statue redirect) keep the old text (recorded).
  if (game->get_game_type() == NUVIE_GAME_U6 && actor->get_obj_n() != 0) {
    U6Actor *ua = static_cast<U6Actor *>(actor);
    std::string s = "Thou dost see ";
    if (!(ua->u6_status_byte() & 0x80) || player->u6_aboard()) {
      static const char *art[4] = { "", "a ", "an ", "the " };
      uint16 tile = obj_manager->get_obj_tile_num(actor->get_obj_n()) + actor->get_frame_n();
      s += art[game->get_tile_manager()->u6_article(tile) & 3];
    }
    s += ua->u6_name();
    s += "\n";
    scroll->display_string(s);
    return (had_portrait);
  }
  scroll->display_string("Thou dost see ");
  // show real actor name and portrait if in avatar's party
  if ((p_id = player->get_party()->get_member_num(actor)) >= 0)
    scroll->display_string(player->get_party()->get_actor_name(p_id));
  else
    scroll->display_string(actor_manager->look_actor(actor, true));
  scroll->display_string("\n");
  return (had_portrait);
}

bool Event::search(Obj *obj) {
  return search(obj, NULL);
}

bool Event::search(Obj *obj, const MapCoord *at) { // (at: plan 109 §513 W6-1b-6a-2b - the latched Look's B6AF / B6B1)
  MapCoord player_loc = player->get_actor()->get_location(),
      target_loc = at ? *at : map_window->get_cursorCoord();

  if (game->user_paused())
    return (false);

  // [U6 orig] Look's search 0x30031 with the shadow list (plan 105); otherwise nuvie's per-type search below
  if (game->get_game_type() == NUVIE_GAME_U6 && obj->get_engine_loc() == OBJ_LOC_MAP) {
    bool active = U6ObjListBridge::get()->active();
    int rs = static_cast<U6UseCode *>(usecode)->u6_search(obj, target_loc.x, target_loc.y);
    if (rs >= 0)
      return (rs > 0);
    if (active) return false; // a refused original search must not dump through native search
  }

  if (obj->get_engine_loc() == OBJ_LOC_MAP && player_loc.distance(target_loc) <= 1) {
    scroll->display_string("\nSearching here, you find ");
    if (!usecode->search_obj(obj, player->get_actor()))
      scroll->display_string("nothing.\n");
    else {
      scroll->display_string(".\n");
      map_window->updateBlacking(); // secret doors
    }
    return (true);
  }
  return (false);
}

/* [U6 orig] 0x303B3-0x30464: Look with no record or an invisible one - a map pixel: B6AF / B6B1 = its square, the terrain's article and
 * name; else "nothing" and the words as they are; ".\n"; next to the selected member (each axis, no wrap) the search's "nothing" */
void Event::u6_look_ground(bool in_map, uint16 x, uint16 y, uint16 z) {
  scroll->display_string("Thou dost see ");
  if (in_map) {
    WRAP_COORD(x, z); // (both wrapped before the read, as Map::look; get_cursorCoord leaves y as it is)
    WRAP_COORD(y, z);
    u6_set_pick(x, y);
    Map *gm = game->get_game_map();
    // (the window's word layer on 0xF / 0xFFFF, as MapWindow::generateTmpMap)
    const uint8 *md = (z == 0xF || z == 0xFFFF) ? gm->u6_word_map(z) : gm->get_map_data(z);
    const uint16 w = gm->get_width(z);
    scroll->display_string(md ? game->get_tile_manager()->lookAtTile(md[y * w + x], 0, true) : "nothing");
  } else
    scroll->display_string("nothing");
  scroll->display_string(".\n");
  int sx = 0, sy = 0;
  u6_selected_xy(&sx, &sy); // (roster[2C54]'s record: 302F7.c 33-36)
  if (abs((int) u6_pick_x - sx) < 2 && abs((int) u6_pick_y - sy) < 2)
    scroll->display_string("\nSearching here, you find nothing.\n");
}

/* [U6 orig] plan 124: a double click's Look has no pick: the thing's own square. (nuvie's shortcut; the original's needs the L key) */
void Event::u6_look_and_end(Obj *obj) {
  u6_look_at = MapCoord(obj->x, obj->y, obj->z);
  const bool more = look(obj);
  if (more && game->get_game_type() == NUVIE_GAME_U6) {
    if (obj->is_on_map())
      search(obj, &u6_look_at);
    endAction(true);
  } else
    endAction(false); // FIXME: should be in look()
}

bool Event::u6_look_unseen(Actor *actor) {
  return game_type_u6() && actor && actor->is_invisible() && U6ObjListBridge::get()->active();
}

// looks at the whatever is at MapWindow cursor location
bool Event::lookAtCursor(bool delayed, uint16 x, uint16 y, uint8 z, Obj *obj, Actor *actor) {
  bool display_prompt = true;

  if (!delayed) {
    x = map_window->get_cursorCoord().x;
    y = map_window->get_cursorCoord().y;
    z = map_window->get_cursorCoord().z;
    obj = map_window->get_objAtCursor();
    actor = map_window->get_actorAtCursor();
    if (mode == LOOK_MODE && input.u6_map_pick)
      obj = u6_pick_ignored(x, y, z, obj);
    actor = u6_pick_man(x, y, z, actor);
    if (Obj *part = actor && mode == LOOK_MODE ? u6_look_part(x, y, z) : NULL) {
      actor = NULL;
      obj = part;
    }
  } // (a held click's two were picked at the press: MapWindow::MouseDown)

  if (obj && obj->is_on_map() && ((obj->status & OBJ_STATUS_INVISIBLE) || u6_pick_is_black(x, y, obj))) {
    Obj *bottom_obj = obj_manager->get_obj(x, y, z, false);
    if (game->get_game_type() == NUVIE_GAME_U6 && bottom_obj && bottom_obj->obj_n == OBJ_U6_SECRET_DOOR // hack for frame 2
        && !map_window->tile_is_black(x, y, bottom_obj))
      obj = bottom_obj;
    else
      obj = NULL;
  }
  if (game->user_paused())
    return false;

  if (u6_pick_is_black(x, y, NULL))
    scroll->display_string("Thou dost see darkness.\n");
  else if (u6_look_unseen(actor)) // [U6 orig] plan 131 U4: 0x302F7 - the picked man's A0AB & 2: the bare square, "Searching here, .." beside it
    u6_look_ground(true, x, y, z);
  else if (actor && actor->is_visible())
    display_prompt = !look(actor);
  else if (obj) {
    const MapCoord at(x, y, z); // (a held click's too: the pressed square)
    u6_look_at = at;
    if (game_type_u6() && obj->is_on_map()) {
      // [U6 orig] plan 124: 0x305A1-0x305F4 - the second half of a wide sign (tiles 0x4DC / 0x4DD): the first thing of the square above /
      // to the left is named, weighed, read; the count or article stays the picked one's
      const uint16 tile = obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n;
      U6ObjListBridge *b = U6ObjListBridge::get();
      if ((tile == 0x4DC || tile == 0x4DD) && b->active() && b->idle_for_query()) {
        bool ok = false;
        const int r = b->pick_transform('L', b->obj_record(obj), at.x, at.y, player->u6_aboard(), false, ok);
        Obj *to = ok && r >= 0x100 ? b->command_obj(r) : NULL;
        if (to && to != obj) {
          u6_look_first = obj;
          obj = to;
        }
      }
    }
    const bool more = look(obj);
    u6_look_first = NULL;
    if (more)
      search(obj, game_type_u6() ? &at : NULL);
    else
      display_prompt = false;
  } else if (game_type_u6())
    u6_look_ground(true, x, y, z);
  else // ground
  {
    scroll->display_string("Thou dost see ");
/*   if(game->is_new_style())
     new TextEffect(game->get_game_map()->look(x, y, z), MapCoord((x - map_window->get_cur_x())*16,(y-map_window->get_cur_y())*16,z));*/
    scroll->display_string(game->get_game_map()->look(x, y, z));
    scroll->display_string("\n");
  }

  endAction(display_prompt);
  return true;
}

bool Event::pushTo(Obj *obj, Actor *actor) {
  bool ok = false;

  if (obj) {
    if (game->get_game_type() == NUVIE_GAME_SE || push_obj != obj)
      scroll->display_string(obj_manager->look_obj(obj));
    scroll->display_string("\n");

    if (obj_manager->can_store_obj(obj, push_obj)) {
      if (obj->is_in_inventory()) {
        Actor *src_actor = game->get_player()->get_actor();
        Actor *target_actor = obj->get_actor_holding_obj();
        if (can_move_obj_between_actors(push_obj, src_actor, target_actor, false))
          obj_manager->moveto_container(push_obj, obj);
        scroll->message("\n\n");
        endAction();
        return (true);
      }
      ok = obj_manager->moveto_container(push_obj, obj);
    }
  } else {
    if (actor) {
      Actor *src_actor;
      if (push_obj->is_in_inventory())
        src_actor = push_obj->get_actor_holding_obj();
      else
        src_actor = game->get_player()->get_actor();

      if (can_move_obj_between_actors(push_obj, src_actor, actor, true))
        obj_manager->moveto_inventory(push_obj, actor);
      scroll->message("\n\n");
      endAction();
      return (true);
    } else {
      scroll->message("nobody.\n\n");
      endAction();
      return false;
    }
  }

  if (!ok) {
    if (obj == push_obj) {
      if (game->get_game_type() == NUVIE_GAME_MD)
        scroll->display_string("\nAn item can't be placed inside itself!\n\n");
      else if (game->get_game_type() == NUVIE_GAME_SE)
        scroll->display_string("\nYou can't do that!\n\n");
      else if (obj->container)
        scroll->display_string("\nHow can a container go into itself!\n\n");
      else
        scroll->display_string("\nnot a container\n\n");
    } else if (game->get_game_type() == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_VORTEX_CUBE)
      scroll->display_string("\nOnly moonstones can go into the vortex cube.\n\n");
    else if (game->get_game_type() == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_SPELLBOOK) {
      if (push_obj->obj_n == OBJ_U6_SPELL)
        scroll->display_string("\nThe spellbook already has this spell.\n\n");
      else
        scroll->display_string("\nOnly spells can go into the spellbook.\n\n");
    } else if (game->get_game_type() == NUVIE_GAME_U6 && !obj->container)
      scroll->display_string("\nnot a container\n\n");
    else if (game->get_game_type() == NUVIE_GAME_U6)
      scroll->display_string("\nNot possible!\n\n");
    else
      scroll->display_string("\nYou can't do that!\n\n");
  }

  scroll->display_prompt();
  endAction();
  return (true);
}

/* Move selected object in direction relative to object.
 * (coordinates can be relative to player or object)
 */
bool Event::pushTo(sint16 rel_x, sint16 rel_y, bool push_from) {
  Tile *obj_tile;
  bool can_move = false; // some checks must determine if object can_move
  Map *map = game->get_game_map();
  MapCoord pusher = player->get_actor()->get_location();
  MapCoord from, to; // absolute locations: object, target
  sint16 pushrel_x, pushrel_y; // direction relative to object
  LineTestResult lt;
  Script *script = game->get_script();

  if (game->user_paused())
    return (false);

  if (!push_actor && !push_obj) {
    scroll->display_string("what?\n");
    scroll->command_prompt();
    endAction();
    return (false);
  }

  bool u6_map_move = (game->get_game_type() == NUVIE_GAME_U6 && map_window->get_interface() == INTERFACE_NORMAL);
  if (push_actor && !u6_map_move) {
    if (!push_actor->can_be_moved() || push_actor->get_tile_type() != ACTOR_ST) {
      scroll->display_string("Not possible\n");
      scroll->command_prompt();
      endAction();
      return false;
    }
    from = push_actor->get_location();
  } else if (push_actor) {
    from = push_actor->get_location();
  } else {
    if (push_obj->is_on_map()) {
      from = MapCoord(push_obj->x, push_obj->y, push_obj->z);
    } else {
      // exchange inventory.
      Actor *src_actor = push_obj->get_actor_holding_obj();
      if (!src_actor) // container on the map (container gump)
        src_actor = player->get_actor();
//            if(src_actor)
      {
        Actor *target_actor = map->get_actor(rel_x, rel_y, src_actor->get_z());
        if (can_move_obj_between_actors(push_obj, src_actor, target_actor, true)) {
          obj_manager->moveto_inventory(push_obj, target_actor);
          script->call_actor_subtract_movement_points(src_actor, 5);
        }
      }
      scroll->message("\n\n");
      endAction();
      return (true);
    }
  }

  if (push_from == PUSH_FROM_PLAYER) // coordinates must be converted
  {
    to.x = pusher.x + rel_x;
    to.y = pusher.y + rel_y;
  } else {
    to.x = from.x + rel_x;
    to.y = from.y + rel_y;
  }
  pushrel_x = to.x - from.x;
  pushrel_y = to.y - from.y;

  if (map_window->get_interface() == INTERFACE_NORMAL || push_actor) {
    // you can only push one space at a time
    pushrel_x = (pushrel_x == 0) ? 0 : (pushrel_x < 0) ? -1 : 1;
    pushrel_y = (pushrel_y == 0) ? 0 : (pushrel_y < 0) ? -1 : 1;
  }
  to.x = from.x + pushrel_x;
  to.y = from.y + pushrel_y;
  to.z = from.z;

  scroll->display_string(get_direction_name(pushrel_x, pushrel_y));
  scroll->display_string(u6_map_move ? ".\n" : ".\n\n"); // [U6 orig] 0x31677 "%s.\n"

  if (pushrel_x == 0 && pushrel_y == 0) {
    if (u6_map_move) u6_prompt(); else scroll->display_prompt();
    endAction();
    return true;
  }
  if (u6_map_move) {
    u6_move_map(from, to, pushrel_x, pushrel_y);
    u6_prompt();
    endAction();
    return true;
  }
  CanDropOrMoveMsg can_move_check;
  if (push_obj
      && (can_move_check = map_window->can_drop_or_move_obj(to.x, to.y, player->get_actor(), push_obj))
      != MSG_SUCCESS) {
//        scroll->display_string("Blocked.\n");  // using text from can_drop_or_move_obj
    map_window->display_can_drop_or_move_msg(can_move_check, "");
    endAction(true);
    return true;
  }
  DEBUG(0, LEVEL_WARNING, "deduct moves from player\n");
  if (push_actor) {
    // if actor can take a step, do so; else 50% chance of pushing them
    if (push_actor == player->get_actor()) {
      if (player->check_walk_delay() && !view_manager->gumps_are_active()) {
        player->moveRelative(pushrel_x, pushrel_y);
        game->time_changed();
      }
    } else if (map->lineTest(to.x, to.y, to.x, to.y, to.z, LT_HitActors | LT_HitUnpassable, lt))
      scroll->display_string("Blocked.\n\n");
    else if (!push_actor->moveRelative(pushrel_x, pushrel_y)) {
      if (U6ObjListBridge::code_rand() % 2) // already checked if target is passable
      {
        push_actor->move(to.x, to.y, from.z, ACTOR_FORCE_MOVE | ACTOR_IGNORE_DANGER);
        player->subtract_movement_points(5);
      } else
        scroll->display_string("Failed.\n\n");
    }
  } else {
    if (map_window->get_interface() != INTERFACE_IGNORE_BLOCK
        && map_window->blocked_by_wall(player->get_actor(), push_obj)) {
      scroll->display_string("Blocked.\n\n");
    } else if (!usecode->has_movecode(push_obj) || usecode->move_obj(push_obj, pushrel_x, pushrel_y)) {
      if (game->get_game_type() == NUVIE_GAME_U6 && (push_obj->obj_n == OBJ_U6_SKIFF
          || push_obj->obj_n == OBJ_U6_RAFT)) {
        Obj *to_obj = obj_manager->get_obj(to.x, to.y, to.z, true);
        if (to_obj) {
          if (obj_manager->can_store_obj(to_obj, push_obj))
            can_move = obj_manager->moveto_container(push_obj, to_obj);
        } else if (map->lineTest(to.x, to.y, to.x, to.y, to.z, LT_HitActors | LT_HitUnpassable, lt)) {
          if (!lt.hitActor && map->is_water(to.x, to.y, to.z))
            can_move = obj_manager->move(push_obj, to.x, to.y, to.z);
        } else
          can_move = obj_manager->move(push_obj, to.x, to.y, to.z);
      } else if (map_window->get_interface() != INTERFACE_IGNORE_BLOCK &&
          map->lineTest(to.x,
                        to.y,
                        to.x,
                        to.y,
                        to.z,
                        LT_HitActors | LT_HitUnpassable,
                        lt,
                        0,
                        game->get_game_type() == NUVIE_GAME_U6 ? NULL
                                                               : push_obj)) //FIXME should we exclude push_obj for U6 too? (U6 + INTERFACE_NORMAL now takes the u6_move_dest_blocked branch above; this path remains for U6 with other interfaces)
      {
        if (lt.hitObj) {
          if (obj_manager->can_store_obj(lt.hitObj, push_obj)) //if we are moving onto a container.
          {
            can_move = obj_manager->moveto_container(push_obj, lt.hitObj);
          } else {
            // We can place an object on a bench or table. Or on any other object if
            // the object is passable and not on a boundary.

            obj_tile = obj_manager->get_obj_tile(lt.hitObj->obj_n, lt.hitObj->frame_n);
            if ((obj_tile->flags3 & TILEFLAG_CAN_PLACE_ONTOP) ||
                (obj_tile->passable && !map->is_boundary(lt.hit_x, lt.hit_y, lt.hit_level))) {
              /* do normal move if no usecode or return from usecode was true */
              //if(!usecode->has_movecode(push_obj) || usecode->move_obj(push_obj,pushrel_x,pushrel_y))
              can_move = obj_manager->move(push_obj, to.x, to.y, from.z);
            }
          }
        }
      } else {
        Obj *obj = obj_manager->get_obj(to.x, to.y, to.z);
        if (map_window->get_interface() == INTERFACE_IGNORE_BLOCK
            && map->get_actor(to.x, to.y, to.z)) {} // don't allow moving under actor
        else if (obj && obj_manager->can_store_obj(obj, push_obj)) //if we are moving onto a container.
        {
          can_move = obj_manager->moveto_container(push_obj, obj);
        } else {
          /* do normal move if no usecode or return from usecode was true */
          //if(!usecode->has_movecode(push_obj) || usecode->move_obj(push_obj,pushrel_x,pushrel_y))
          can_move = obj_manager->move(push_obj, to.x, to.y, from.z);
        }
      }
      if (!can_move)
        scroll->display_string("Blocked.\n\n");
    }
    if (can_move)
      player->subtract_movement_points(5);
  }
  scroll->display_prompt();
  endAction();
  return (true);
}

/* [U6 orig] objs_support_at 0x309C0: walk the objects on the tile (nuvie: top-most first, end()->prev);
 * a Support tile (flags3 & CAN_PLACE_ONTOP) -> true, a Blocking tile (flags1 & BLOCKING) met first -> false. */
bool Event::u6_objs_support_at(uint16 x, uint16 y, uint8 z) {
  U6LList *list = obj_manager->get_obj_list(x, y, z);
  if (!list)
    return false;
  for (U6Link *link = list->end(); link != NULL; link = link->prev) {
    Obj *o = (Obj *)link->data;
    Tile *t = game->get_tile_manager()->get_original_tile(obj_manager->get_obj_tile_num(o->obj_n) + o->frame_n);
    if (!t)
      continue;
    if (t->flags3 & TILEFLAG_CAN_PLACE_ONTOP)
      return true;
    if (t->flags1 & TILEFLAG_BLOCKING)
      return false;
  }
  return false;
}

/* [U6 orig] P(q) = can_move_to(q, mover) || objs_support_at(q) (0x3143B ORs the two tests), with can_move_to
 * 0x25D7F for the moved record itself (U6Actor::u6_can_place: actor or object mover, pathfinder/U6CanMoveTo.h).
 * The original reads the danger global 3F004, which is 0 here: only the walks 0x29046 / 0x291E0 set it and both
 * clear it before they return - a damaging square is not refused (plan 109i-42 §114-k). */
bool Event::u6_move_dest_passable(uint16 x, uint16 y, uint8 z) {
  if (!push_actor && !push_obj) // [U6 orig] plan 114c: record -1, its word ds:3546
    return U6ObjListBridge::get()->no_slot_can_move(x, y) == 1 || u6_objs_support_at(x, y, z);
  if (U6Actor::u6_can_place(push_actor, push_actor ? NULL : push_obj, x, y, z, false, true)) // (plan 128: ds:17B2 is 1 - over another member)
    return true;
  return u6_objs_support_at(x, y, z);
}

/* [U6 orig] original direction index (0x3151B ds:B6D9, step tables ds:01A2 dx / ds:01AA dy):
 * 0=N 1=NE 2=E 3=SE 4=S 5=SW 6=W 7=NW. */
static const sint8 u6_dir_dx[10] = { 2, 0, 1, 1, 1, 0, -1, -1, -1, -1 };   // ds:01A1..01AA (index dir + 1)
static const sint8 u6_dir_dy[10] = { -1, -1, -1, 0, 1, 1, 1, 0, -1, 0x26 }; // ds:01A9..01B2 (index dir + 1)
static uint8 u6_dir_index(sint16 dx, sint16 dy) {
  for (uint8 d = 0; d < 8; d++)
    if (u6_dir_dx[d + 1] == dx && u6_dir_dy[d + 1] == dy)
      return d;
  return 0;
}

/* [U6 orig] move_dest_blocked 0x3143B(dir, y, x, mover): blocked = !P(src + step[dir]) ||
 * (dir odd && !P(src + step[dir - 1]) && !P(src + step[dir + 1])). The neighbours are read at ds:01A1+dir /
 * ds:01A3+dir (dx) and ds:01A9+dir / ds:01AB+dir (dy); for NW (7) the second one runs past the dx table into
 * dy[0] and past the dy table into ds:01B2 = 0x26, so the original tests (x - 1, y + 38) instead of north. */
bool Event::u6_move_dest_blocked(MapCoord from, uint8 dir) {
  uint16 mask = (from.z == 0) ? 0x3FF : 0xFF;
  if (!u6_move_dest_passable((from.x + u6_dir_dx[dir + 1]) & mask, (from.y + u6_dir_dy[dir + 1]) & mask, from.z))
    return true;
  if (dir & 1) { // (plan 128: the second one is asked only when the first is refused - the question reads the map, ds:B784..)
    if (!u6_move_dest_passable((from.x + u6_dir_dx[dir]) & mask, (from.y + u6_dir_dy[dir]) & mask, from.z)
        && !u6_move_dest_passable((from.x + u6_dir_dx[dir + 2]) & mask, (from.y + u6_dir_dy[dir + 2]) & mask, from.z))
      return true;
  }
  return false;
}

bool Event::u6_take_dir_rec(int &rec, Actor *&a, Obj *&o, bool &known) {
  rec = u6_dir_rec_changed;
  u6_dir_rec_changed = NO_DIR_REC;
  if (rec == NO_DIR_REC || !U6ObjListBridge::get()->active())
    return false;
  a = rec >= 0 && rec < 0x100 ? game->get_actor_manager()->get_actor((uint8) rec) : NULL;
  o = rec >= 0x100 ? U6ObjListBridge::get()->command_obj(rec) : NULL;
  known = rec < 0 || a || o;
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST %sthe direction read changed B6B3 to %d%s\n", known ? "" : "stop: ", rec, known ? "" : ", a record without an object (recorded)");
  return true;
}

/* [U6 orig] plan 114c: 0x1B26F(the level, y, x, B6B3) with the record chosen during the direction read. Record -1: nothing. The centre
 * 2C56 / 2C58 stays when the leader is moved; the next step puts it right. A held thing gets the map's flags, no unready effect. */
void Event::u6_dir_rec_move(Actor *a, Obj *o, const MapCoord &to) {
  U6ObjListBridge *bridge = U6ObjListBridge::get();
  if (a && a->get_actor_num() == 0)
    bridge->rec0_to_map(to.x, to.y, to.z);
  else if (a) {
    const bool leader = a == player->get_actor();
    uint16 cx, cy;
    map_window->u6_effect_centre(cx, cy);
    if (leader)
      map_window->u6_centre_override(true, cx, cy);
    a->move(to.x, to.y, to.z, ACTOR_FORCE_MOVE | ACTOR_IGNORE_DANGER);
    if (leader)
      map_window->centerMap(cx, cy, to.z);
  } else if (o && o->obj_n == OBJ_U6_AMULET_OF_SUBMISSION)
    bridge->rec_refused(o, to.x, to.y, to.z); // (0x1B28D; 033A first)
  else if (o) {
    Obj *first = NULL;
    bridge->cmd_move_map_begin(o, to.x, to.y, to.z, &first);
    obj_manager->unlink_from_engine(o, false);
    obj_manager->moveto_map(o, to);
    bridge->cmd_move_map_end(U6OL_MOVE_MAP_RELOCATE, o, NULL, false, false, to.x, to.y, to.z);
  }
}

/* [U6 orig] Telekinesis 0x23E67 after the direction (plan 109i-42 §173): 0x3143B(dir, y, x, the object) from the
 * object's own square (the Move command's rule, the object as the mover) -> "\nBlocked\n" (no sound, no cannon turn);
 * else the relocation 0x1B26F (the shadow model's cmd_move_map, as cmd_move) and a cannon 0xDD's frame (dir >> 1) & 3
 * (0x240B2). */
bool Event::u6_telekinesis_move(Obj *obj, sint16 dx, sint16 dy) {
  if (!obj || !obj->is_on_map())
    return false;
  MapCoord from(obj->x, obj->y, obj->z);
  uint8 dir = u6_dir_index(dx, dy);
  Actor *old_actor = push_actor;
  Obj *old_obj = push_obj;
  push_actor = NULL;
  push_obj = obj;
  int rec = 0;
  Actor *rec_actor = NULL;
  Obj *rec_obj = NULL;
  bool known = true;
  const bool changed = u6_take_dir_rec(rec, rec_actor, rec_obj, known); // [U6 orig] 0x2407A / 0x2409F / 0x240B8
  if (!known)
    return false;
  if (changed) {
    push_actor = rec_actor;
    push_obj = rec_obj;
  }
  bool blocked = u6_move_dest_blocked(from, dir);
  push_actor = old_actor;
  push_obj = old_obj;
  if (blocked) {
    scroll->display_string("\nBlocked\n");
    return false;
  }
  uint16 mask = (from.z == 0) ? 0x3FF : 0xFF;
  MapCoord to((from.x + u6_dir_dx[dir + 1]) & mask, (from.y + u6_dir_dy[dir + 1]) & mask, from.z);
  U6ObjListBridge *bridge = U6ObjListBridge::get();
  if (changed) {
    const bool cannon = obj->obj_n == OBJ_U6_CANNON;
    u6_dir_rec_move(rec_actor, rec_obj, to);
    if (cannon) // (the type of the thing picked first)
      bridge->rec_frame(rec, (dir >> 1) & 3);
    return true;
  }
  Obj *first = NULL;
  bridge->cmd_move_map_begin(obj, to.x, to.y, to.z, &first);
  obj_manager->move(obj, to.x, to.y, to.z);
  if (obj->obj_n == OBJ_U6_CANNON)
    obj->frame_n = (dir >> 1) & 3;
  bridge->cmd_move_map_end(U6OL_MOVE_MAP_RELOCATE, obj, NULL, false, false, to.x, to.y, to.z);
  return true;
}

/* [U6 orig] effective strength 0x2B3D7: STR (ds:8C4A), minus 3 when the record flag 0x40 (cursed) is set,
 * at least 1. */
static int u6_effective_str(Actor *a) {
  int s = a->get_strength();
  if (a->is_cursed()) {
    s -= 3;
    if (s < 1)
      s = 1;
  }
  return s;
}

/* [U6 orig] 0x2F739(src, dest): dest exists, dest type is in ds:1C00 {0x62,0x63,0x39,0xBA,0xBC,0xBF,0xC0,
 * 0x153,0x3E} (0x2F712) but is neither 0x39 nor 0x153, dest 0x62/0xBA/0xC0 only with frame 0, src is an object
 * (record >= 0x100) whose type is not 0x62/0xBA/0xC0. */
bool Event::u6_container_accepts(Obj *dest, Obj *src) {
  static const uint16 tbl[9] = { 0x62, 0x63, 0x39, 0xBA, 0xBC, 0xBF, 0xC0, 0x153, 0x3E };
  if (!dest || !src)
    return false;
  bool in_tbl = false;
  for (int i = 0; i < 9; i++)
    if (tbl[i] == dest->obj_n)
      in_tbl = true;
  if (!in_tbl || dest->obj_n == 0x39 || dest->obj_n == 0x153)
    return false;
  if ((dest->obj_n == 0x62 || dest->obj_n == 0xBA || dest->obj_n == 0xC0) && dest->frame_n != 0)
    return false;
  if (src->obj_n == 0x62 || src->obj_n == 0xBA || src->obj_n == 0xC0)
    return false;
  return true;
}

/* [U6 orig] cmd_move 0x3151B, map record after the direction (0x316A8-0x318D6):
 *  weight byte 0 or type 0x19B -> "\nNot possible\n";
 *  an actor: 0x212AC(actor, leader) = rand(1..30) < ((S(actor)/2 + 30) - S(leader)) / 2 (S = 0x2B3D7, C
 *    division), or the actor is the leader, or (frame & 3) == 3 except type 0x153 -> "\nFailed\n" (no cost);
 *  5 movement points from the leader (0x26CC4, before the destination is judged);
 *  the first record at the destination (original square order = nuvie top-most) accepts the object
 *    (0x2F739) and the object with its contents weighs < 0xFF (0x1D8B1 + 0x1D957) -> into it (0x1B59D state 8);
 *  else 0x3143B blocked -> "\nBlocked\n" (a cannon 0xDD still turns to (dir >> 1) & 3 when its frame differs
 *    from dir >> 1); else a cannon whose frame differs only turns; else the record is relocated (0x1B26F).
 * Not verified: whether an actor standing on the destination is the square's first record (nuvie never
 * inserts into a container under an actor) - the shadow model compares the two decisions (plan 28 19.8). */
/* [U6 orig] plan 124: 033A is 0 when a command begins (0x13A67 before the read); what nuvie has pending when the "To " is answered belongs to
 * something else (a step's update after the M key) and stays */
bool Event::u6_move_033a_asked() {
  return U6ObjListBridge::get()->peek_033a() || view_manager->u6_033a_pending();
}

void Event::u6_move_end_033a() { // [U6 orig] plan 114c: 0x31F22, 033A = 0 - what 0x1B26F asked for is not drawn
  U6ObjListBridge::get()->take_033a();
  view_manager->u6_clear_033a();
}

static uint16 u6_weight_own(ObjManager *om, Obj *o);
static uint16 u6_weight_desc(ObjManager *om, Obj *o);
void Event::u6_move_map(MapCoord from, MapCoord to, sint16 dx, sint16 dy) {
  // [U6 orig] the destination wraps by level as the original masks it (0x1B26F relocation 0x1B34B, the dungeon record
  // lookup 0x19C1A, the map lookup 0x18C09 with ds:05CA); pushTo adds the step unmasked. Only to - from, dx and dy stay.
  // With the original data an outward push at a map edge is always blocked (plan 39); this keeps ObjManager::move from
  // storing an unwrapped coordinate.
  uint16 wrap_mask = (to.z == 0) ? 0x3FF : 0xFF;
  to.x &= wrap_mask;
  to.y &= wrap_mask;
  Actor *leader = player->get_actor();
  U6ObjListBridge *bridge = U6ObjListBridge::get();
  int rec = 0;
  Actor *rec_actor = NULL;
  Obj *rec_obj = NULL;
  bool known = true;
  const bool asked = u6_move_033a_asked();
  const bool changed = u6_take_dir_rec(rec, rec_actor, rec_obj, known); // [U6 orig] 0x3168F.. read B6B3 again
  if (!known)
    return;
  if (changed) {
    push_actor = rec_actor;
    push_obj = rec_obj;
  }
  const uint16 word_m1 = (uint16) (changed && rec < 0 ? bridge->ds_get(0x3546) | (bridge->ds_get(0x3547) << 8) : 0);
  uint16 type = push_actor ? push_actor->get_obj_n() : push_obj ? push_obj->obj_n : word_m1 & 0x3FF;
  if (changed && type == 0) // (a free actor's record: nuvie keeps no word for it)
    type = (uint16) ((bridge->ds_get(0x3548 + 2 * rec) | (bridge->ds_get(0x3549 + 2 * rec) << 8)) & 0x3FF);
  InventoryWidget *grid = changed && rec_obj && !rec_obj->is_on_map() && view_manager->get_current_view() == (View *) view_manager->get_inventory_view()
                          ? view_manager->get_inventory_view()->get_inventory_widget() : NULL;
  if (obj_manager->get_obj_weight_unscaled(type) == 0 || type == 0x19B) {
    scroll->display_string("\nNot possible\n");
    if (!asked)
      u6_move_end_033a();
    return;
  }
  if (push_actor || !push_obj) {
    int str = push_actor ? u6_effective_str(push_actor) : bridge->ds_get(0x8C49); // (record -1: the byte before ds:8C4A)
    if (!push_actor && (bridge->ds_get(0xA0AA) & 0x40))
      str = str - 3 < 1 ? 1 : str - 3;
    int threshold = ((str / 2 + 30) - u6_effective_str(leader)) / 2;
    int r = U6ObjListBridge::code_rand() % 30 + 1;
    const int frame = push_actor ? push_actor->get_frame_n() : word_m1 >> 10;
    if (r < threshold || push_actor == leader || ((frame & 3) == 3 && type != 0x153)) {
      scroll->display_string("\nFailed\n");
      return;
    }
  }
  player->subtract_movement_points(5);

  uint8 dir = u6_dir_index(dx, dy);
  Obj *dest = NULL;
  if (push_obj && !game->get_actor_manager()->get_actor(to.x, to.y, to.z, false)) {
    U6LList *list = obj_manager->get_obj_list(to.x, to.y, to.z);
    if (list && list->end())
      dest = (Obj *)list->end()->data;
  }
  // [U6 orig] 0x31693-0x316A5 / 0x3179C: 0x1D8B1 + 0x1D957 as a 16-bit word, signed compare with 0xFF
  bool light = push_obj && (sint16)(uint16)(u6_weight_own(obj_manager, push_obj) + u6_weight_desc(obj_manager, push_obj)) < 0xFF;
  bool insert = push_obj && u6_container_accepts(dest, push_obj) && light;
  // shadow model: the original's own first record at the destination, judged the same way
  bool orig_insert = false;
  if (push_obj) {
    Obj *first = NULL;
    bridge->cmd_move_map_begin(push_obj, to.x, to.y, to.z, &first);
    orig_insert = u6_container_accepts(first, push_obj) && light;
  }
  if (insert) {
    if (grid)
      grid->u6_keep_drawn();
    if (changed)
      obj_manager->unlink_from_engine(push_obj, false); // (0x1B59D: no unready effect)
    obj_manager->moveto_container(push_obj, dest, false); // [U6 orig] 0x317A9 0x1B59D: no stacking
    bridge->cmd_move_map_end(U6OL_MOVE_MAP_INSERT, push_obj, dest, insert, orig_insert, to.x, to.y, to.z);
    if (game_type_u6())
      bridge->spell_effects(0, "move"); // [U6 orig] plan 118: 0x318C2 0x18F86 (not after "Blocked")
    if (!asked)
      u6_move_end_033a();
    return;
  }
  bool turn = push_obj && push_obj->obj_n == OBJ_U6_CANNON && push_obj->frame_n != (dir >> 1);
  U6ObjListMove kind = U6OL_MOVE_MAP_NONE;
  const bool blocked = u6_move_dest_blocked(from, dir);
  if (blocked) {
    scroll->display_string("\nBlocked\n");
    if (turn)
      push_obj->frame_n = (dir >> 1) & 3;
  } else if (turn) {
    push_obj->frame_n = (dir >> 1) & 3;
  } else if (changed) {
    if (push_obj) // (u6_dir_rec_move makes the command's record itself)
      bridge->cmd_move_map_end(U6OL_MOVE_MAP_NONE, push_obj, NULL, false, false, to.x, to.y, to.z);
    if (grid)
      grid->u6_keep_drawn();
    u6_dir_rec_move(push_actor, push_obj, to);
    if (game_type_u6())
      bridge->spell_effects(0, "move");
    if (!asked)
      u6_move_end_033a();
    return;
  } else if (push_actor) {
    push_actor->move(to.x, to.y, to.z, ACTOR_FORCE_MOVE | ACTOR_IGNORE_DANGER);
  } else {
    obj_manager->move(push_obj, to.x, to.y, to.z);
    kind = U6OL_MOVE_MAP_RELOCATE;
  }
  if (push_obj)
    bridge->cmd_move_map_end(kind, push_obj, NULL, insert, orig_insert, to.x, to.y, to.z);
  if (!blocked && game_type_u6())
    bridge->spell_effects(0, "move");
  if (!blocked && !asked)
    u6_move_end_033a();
}

/* [U6 orig] 0x1B687 as cmd_move and 0x30A4E call it, with the masked type (0x31568-0x31571, 0x30A5F):
 * gold 0x58 -> 4 (16-bit quantity), the 21 types of ds:0765 -> 2 (low quantity byte), anything else 0. */
static int u6_move_stack_class(uint16 obj_n) {
  if (obj_n == 0x58)
    return 4;
  for (int i = 0; i < 21; i++)
    if (U6ObjList::DS_765[i] == obj_n)
      return 2;
  return 0;
}

static bool u6_reduced_weight(uint16 obj_n) { // [U6 orig] 0x1D88A, table ds:081F
  static const uint16 tbl[9] = { 0x58, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48 };
  for (int i = 0; i < 9; i++)
    if (tbl[i] == obj_n)
      return true;
  return false;
}

/* [U6 orig] 0x1D8B1, 16-bit as the original: quantity = word (class 4), low byte (class 2; a frame-1 torch
 * counts 1) or 1; weight byte * quantity (low word); reduced types: signed word / 10; exactly 0xFF -> 10000. */
static uint16 u6_weight_own(ObjManager *om, Obj *o) {
  int cls = u6_move_stack_class(o->obj_n);
  uint16 q = 1;
  if (cls == 4)
    q = o->qty;
  else if (cls == 2)
    q = (o->obj_n == 0x5A && o->frame_n == 1) ? 1 : (o->qty & 0xFF);
  uint16 w = (uint16)(om->get_obj_weight_unscaled(o->obj_n) * q);
  if (u6_reduced_weight(o->obj_n))
    w = (uint16)((sint16)w / 10);
  if (w == 0xFF)
    w = 10000;
  return w;
}

static uint16 u6_weight_desc(ObjManager *om, Obj *o) { // [U6 orig] 0x1D957: every record below o, word sum
  uint16 w = 0;
  if (o->container)
    for (U6Link *link = o->container->start(); link != NULL; link = link->next) {
      Obj *c = (Obj *)link->data;
      w = (uint16)(w + u6_weight_own(om, c) + u6_weight_desc(om, c));
    }
  return w;
}

/* [U6 orig] 0x1D998 for an actor: readied direct children add their weight byte to E6F4, the others
 * 0x1D8B1 + 0x1D957 to E6F7 (word sums). Returns E6F4 + E6F7. */
static uint16 u6_carry_total(ObjManager *om, Actor *a) {
  uint16 e6f4 = 0, e6f7 = 0;
  U6LList *inv = a->get_inventory_list();
  if (inv)
    for (U6Link *link = inv->start(); link != NULL; link = link->next) {
      Obj *c = (Obj *)link->data;
      if (U6ObjListBridge::get()->inventory_weight_readied(c))
        e6f4 = (uint16)(e6f4 + om->get_obj_weight_unscaled(c->obj_n));
      else
        e6f7 = (uint16)(e6f7 + u6_weight_own(om, c) + u6_weight_desc(om, c));
    }
  return (uint16)(e6f4 + e6f7);
}

/* Take qty units of a stack for an inventory Move. Unlike get_obj_from_stack this also splits a readied
 * stack ([U6 orig] 0x30A4E gives a readied record the quantity 1), and the copy has no location, so moving
 * it does not unlink anything. qty >= the stack: the record itself. */
static Obj *u6_copy_units(ObjManager *om, Obj *src, uint16 qty); // plan 109 §513 3a-1 (defined below)
static Obj *u6_take_units(ObjManager *om, Obj *src, uint16 qty) {
  if (qty >= src->qty)
    return src;
  Obj *part = om->copy_obj(src);
  part->set_noloc();
  part->qty = qty;
  src->qty -= qty;
  if (src->obj_n == OBJ_U6_GOLD)
    src->quality = (uint8)(src->qty >> 8); // plan 109i-42 section 205: gold's two bytes are one word
  return part;
}

// [U6 orig] plan 109i-42 section 205: the result of a gold landing: a new record, frame 0 (0x1B701 / 0x1A867 take the masked type)
static Obj *u6_new_gold(uint16 qty) {
  Obj *part = new Obj;
  part->obj_n = OBJ_U6_GOLD;
  part->qty = qty;
  part->quality = (uint8)(qty >> 8);
  return part;
}

static bool u6_is_move_container(uint16 obj_n) { // [U6 orig] 0x2F712, table ds:1C00
  static const uint16 tbl[9] = { 0x62, 0x63, 0x39, 0xBA, 0xBC, 0xBF, 0xC0, 0x153, 0x3E };
  for (int i = 0; i < 9; i++)
    if (tbl[i] == obj_n)
      return true;
  return false;
}

static bool u6_is_inside(Obj *o, Obj *ancestor) { // o is somewhere below ancestor (0x1B1EE)
  for (Obj *p = o->get_container_obj(); p != NULL; p = p->get_container_obj())
    if (p == ancestor)
      return true;
  return false;
}

/* [U6 orig] 0x1EE03(a): aboard a vehicle (ds:2C54 == party count, 0x27463) a party member always counts;
 * otherwise a must lie within leader +-4 on both axes (signed, no wrap, no level test) on a square the
 * screen shows (E567 drawn objects / D7F5 tile not black 0xFF/0x1BC). With the shadow's view image the
 * original test runs on it (plan 109i-30); without it nuvie's tile_is_black approximates the screen. */
/* [U6 orig] plan 109i-39: a thing's name printed alone (0x1D15C + "%s"), its '/' sections chosen by ds:049D */
std::string Event::u6_name(Obj *o) {
  if (game->get_game_type() != NUVIE_GAME_U6)
    return obj_manager->look_obj(o);
  return static_cast<U6UseCode *>(usecode)->u6_name(o);
}

// an actor's name in command text: U6 0x1D15C (U6Actor::u6_name, plan 109i-42 §157), other games get_name
std::string Event::actor_text_name(Actor *a) {
  if (game->get_game_type() == NUVIE_GAME_U6)
    return static_cast<U6Actor *>(a)->u6_name();
  return a->get_name();
}

/* [U6 orig] the centre ds:2C56/2C58 (MapWindow::u6_effect_centre) with the level of the selected actor (ds:2C5A) */
MapCoord Event::u6_centre_loc() {
  MapCoord l = player->get_actor()->get_location();
  map_window->u6_effect_centre(l.x, l.y);
  return l;
}

bool Event::u6_actor_available(Actor *a, const char *site) {
  if (game->get_game_type() == NUVIE_GAME_U6) {
    int r = U6ObjListBridge::get()->view_available(a->get_actor_num(), site);
    if (r >= 0)
      return r != 0;
  }
  if (player->u6_aboard() && a->is_in_party()) // [U6 orig] 0x1EE0E: ds:2C54 == ds:8E50 (plan 109i-42 §216)
    return true;
  MapCoord l = u6_centre_loc(); // [U6 orig] 0x1EE31..0x1EE9C: the centre, -5 < d < 5 (plan 109i-41a-2)
  int dx = (int)a->get_x() - (int)l.x, dy = (int)a->get_y() - (int)l.y;
  if (dx <= -5 || dx >= 5 || dy <= -5 || dy >= 5)
    return false;
  return !map_window->tile_is_black(a->get_x(), a->get_y());
}

static void u6_unready_effect(Actor *owner, Obj *s); // (F-fade-c2a, at Drop)

void Event::u6_move_inv_end(bool prompt) {
  endAction(prompt);
}

/* [U6 orig] cmd_move 0x3151B for an inventory record (0x318D9): only for U6, the keyboard command and an
 * object held by a party member, or held outside the party when the owner is roster[04B3] (R2b-2c-5 M1), or - begun by the latch - a
 * record inside a map container (M2); other cases keep nuvie's path. The readied amulet / lit torch guard 0x1E8B6
 * runs before this, in select_view_obj (usecode cannot_unready). */
bool Event::u6_move_inv_start(Obj *obj) {
  if (game->get_game_type() != NUVIE_GAME_U6 || !move_in_inventory || mode != PUSH_MODE)
    return false;
  Actor *holder = obj->get_actor_holding_obj();
  // [U6 orig] plan 109 §513 R2b-2c-5 M2: begun by the latch, a record inside a map container (flags 8, no actor above it) takes 3151B.c's
  // held branch (35: flags & 0x18 != 0) - moved by roster[04B3], the stacks' 0x1B8B8 over its parent (the bag, 226)
  const bool u6_mapc = !holder && u6_move_latch_next && u6_drop_map_contained(obj);
  if (!holder && !u6_mapc)
    return false;
  Actor *owner = holder;
  // [U6 orig] plan 109 §513 2c-1 stage 3b-3: 0x3151B's checks are roster[04B3]'s (the panel's member: 0x1ECB:0153 its
  // availability, "yourself" against it, 0x1E937 its ring) - a record of E70D's actor shown (Pickpocket's target kept) is
  // moved by that member; the subtraction / root tests stay the source's (its parent / holder)
  InventoryView *u6_iv = view_manager->get_inventory_view();
  bool u6_shown = game_type_u6() && u6_iv && view_manager->get_current_view() == (View *)u6_iv;
  // [U6 orig] plan 109 §513 R2b-2c-5 M1: 0x3151B has no holder test (3151B.c 25: only FFFF / E709) - a record held outside the party
  // is moved by roster[04B3] (as Drop, R2b-2c-4 D2): taken when the owner below is that actor - 04B3 past the roster (u6_oob's
  // byte), begun by the latch (04C0's view's member), or the shown inventory view's member = u6_member_04b3()
  const bool u6_outside_ok = game_type_u6() && (view_manager->u6_oob >= 0 || (u6_move_latch_next && u6_member_04b3() != NULL)
                             || (u6_shown && player->get_party()->get_actor(u6_iv->get_party_member_num()) == u6_member_04b3()));
  if (holder && !holder->is_in_party() && !(u6_shown && u6_iv->u6_e70d_shown() && view_manager->u6_e70d_actor() == holder) && !u6_outside_ok)
    return false;
  if (u6_shown) {
    Actor *member = player->get_party()->get_actor(u6_iv->get_party_member_num());
    if (member)
      owner = member;
  }
  // [U6 orig] plan 109 §513 W6-1b-6a-2c-3: begun by the latch the actor is roster[04B3] whatever the panel shows - R2b-2c-5 M1: 04C0's
  // view's member (u6_member_04b3, the availability 0x1ECB:0153 at 3151B.c 123); iVar11 (the transfer's owner / class-8 index) is
  // taken again at the To read (3151B.c 135, after the quantity): u6_move_inv_ask_target
  u6_inv_latched = u6_move_latch_next;
  u6_move_latch_next = false;
  if (u6_inv_latched && u6_iv) {
    Actor *member = player->get_party()->get_actor(u6_iv->get_party_member_num());
    Actor *r04 = view_manager->u6_oob >= 0 ? NULL : u6_member_04b3();
    if (r04)
      member = r04;
    if (member)
      owner = member;
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST move: latched, owner %d holder %d\n", owner ? owner->get_actor_num() : -1, holder ? holder->get_actor_num() : -1);
  }
  // [U6 orig] plan 109 §513 R2b-2c-2: 0x3151B's actor is ds:3533[04B3] (3151B.c 118 / 123, 171 / 207 through iVar11) - with
  // 04B3 past the roster the byte ds:3533 + N, whatever the panel shows; iVar11 = 04B3 is kept before the pick (135): an arrow
  // (0x1715C / 0x17178) during "To " changes 04B3, not the actor / the class-8 index (214); the counts read 04B3 again (204 / 229)
  u6_inv_src_oob = (game_type_u6() && view_manager->u6_oob >= 0) ? (sint16)view_manager->u6_oob : -1;
  u6_inv_src_slot = u6_iv ? (sint16)u6_iv->get_party_member_num() : -1;
  if (u6_inv_latched && u6_inv_src_oob < 0 && view_manager->u6_logical_view())
    u6_inv_src_slot = (sint16)view_manager->u6_logical_view()->get_party_member_num(); // (R2b-2c-5 M1: 04B3 in 04C0's view)
  if (u6_inv_src_oob >= 0) {
    const uint16 off = (uint16)(0x3533 + u6_inv_src_oob);
    uint8 r = 0;
    Actor *ra = view_manager->u6_ds_byte(off, r) ? game->get_actor_manager()->get_actor(r) : NULL;
    if (!ra) {
      if (getenv("U6_SCROLL_TRACE"))
        fprintf(stderr, "U6OOB move %d: roster byte ds:%04X not modelled (named stop)\n", (int)u6_inv_src_oob, (unsigned)off); // (test only)
      endAction(true);
      return true;
    }
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB move %d: actor ds:%04X = %d (holder %d)\n", (int)u6_inv_src_oob, (unsigned)off, (int)r, holder ? holder->get_actor_num() : -1); // (test only)
    owner = ra;
  }
  if (!owner) { // (M2: a map container's record with no actor resolved - a guard: without an inventory view this stops instead of NULL)
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: latched Move of a map container's record with no owner (R2b-2c-5 M2)\n");
    u6_inv_latched = false;
    endAction(true);
    return true;
  }
  push_obj = obj;
  u6_inv_move = true;
  u6_inv_owner = owner;
  u6_inv_qty = 0;
  scroll->display_string(u6_name(obj)); // [U6 orig] 0x3154C: the name alone, ds:049D as it is (plan 109i-39)
  scroll->display_string("\n");
  if (!u6_actor_available(owner, "move-owner")) {
    scroll->display_string("\nThis person is not around!\n");
    u6_move_inv_end(true);
    return true;
  }
  // [U6 orig] 0x30A4E: class 0, readied or exactly one unit -> 1 without asking
  int cls = u6_move_stack_class(obj->obj_n);
  uint16 units = cls == 4 ? obj->qty : cls == 2 ? (obj->qty & 0xFF) : 1;
  if (cls == 0 || obj->is_readied() || units == 1) {
    u6_inv_qty = 1;
    u6_move_inv_ask_target();
    return true;
  }
  scroll->display_string("How many? ");
  u6_quantity_erase(); // [U6 orig] plan 109 S14b-2: 0x30A4E:23-31
  u6_inv_asking_qty = true;
  get_scroll_input(NULL, true, false, false); // [U6 orig] 0x1737A takes any printable character
  scroll->set_input_keyboard_only(); // [U6 orig] 0x1737A ignores the mouse (plan 42)
  if (game->is_orig_style())
    scroll->set_input_max_length(4); // [U6 orig] plan 123: 0x30AE4
  return true;
}

/* [U6 orig] 0x2F895 mode 0 on the 0x1737A text (at most 4 characters: later keys are ignored), then 0x30A4E:
 * digits accumulate in 16 bits, any other character -> -2, empty -> -1 (all) unless ESC (ds:04AD) -> -2;
 * -1 prints the available amount "%d\n"; above it (signed), 0 or -2 print "0   \n" and end; else "\n". */
/* [U6 orig] 0x2F895 mode 0 on the 0x1737A text (at most 4 characters: later keys are ignored), then 0x30A4E:
 * digits accumulate in 16 bits, any other character -> -2, empty -> -1 (all) unless ESC (ds:04AD) -> -2;
 * -1 prints the available amount "%d\n"; above it (signed), 0 or -2 print "0   \n" and give 0; else "\n".
 * Shared by the inventory Move and Drop. */
uint16 Event::u6_quantity_answer(const std::string &str, bool escaped, uint16 units) {
  std::string t = escaped ? std::string() : str.substr(0, 4);
  sint16 v;
  if (t.empty())
    v = escaped ? -2 : -1;
  else {
    uint16 acc = 0;
    bool bad = false;
    for (size_t i = 0; i < t.size(); i++) {
      if (t[i] < '0' || t[i] > '9') {
        bad = true;
        break;
      }
      acc = (uint16)(acc * 10 + (t[i] - '0'));
    }
    v = bad ? -2 : (sint16)acc;
  }
  if (v == -1) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d\n", (int)(sint16)units);
    MsgScroll::u6_number((sint16)units); // [U6 orig] 0x30B1D's "%d\n" sets ds:049D (plan 109i-39)
    scroll->display_string(buf);
    return units;
  }
  if (v > (sint16)units || v == 0 || v == -2) {
    scroll->u6_line_rewind(); // [U6 orig] plan 123: 0x30B3D - the column after the question
    scroll->display_string("0   \n");
    return 0;
  }
  scroll->display_string("\n");
  return (uint16)v;
}

void Event::u6_move_inv_quantity(const std::string &str, bool escaped) {
  u6_inv_asking_qty = false;
  int cls = u6_move_stack_class(push_obj->obj_n);
  uint16 units = cls == 4 ? push_obj->qty : (push_obj->qty & 0xFF);
  u6_inv_qty = u6_quantity_answer(str, escaped, units);
  if (u6_inv_qty == 0) {
    u6_move_inv_end(true);
    return;
  }
  u6_move_inv_ask_target();
}

/* [U6 orig] plan 109 §513 R2b-2c-2: Move's counts 0x1D998(ds:3533[04B3]) (3151B.c 204 / 229) read 04B3 when they run - an arrow
 * during "To " may have changed it. Past the roster the byte ds:3533 + N now (looked up each time: N may reach bytes nuvie does
 * not model, e.g. ds:3544.. after F4e); in the roster 04C0's view's member (R2b-2c-5 M1 begun by the latch, M3 any: 0x91 / 0x99 / 0x9A
 * in the To read). */
void Event::u6_move_count_current(const char *site) {
  if (game_type_u6() && view_manager->u6_oob >= 0) {
    const uint16 off = (uint16)(0x3533 + view_manager->u6_oob);
    uint8 r = 0;
    Actor *ra = view_manager->u6_ds_byte(off, r) ? game->get_actor_manager()->get_actor(r) : NULL;
    if (ra) {
      view_manager->u6_cache_count(ra);
      if (getenv("U6_SCROLL_TRACE"))
        fprintf(stderr, "U6OOB move count %s actor %d e6f6 %d\n", site, (int)r, (int)view_manager->u6_cache_e6f6()); // (test only)
      return;
    }
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB move count %s: roster byte ds:%04X not modelled (named stop: the member's count)\n", site, (unsigned)off); // (test only)
  }
  // [U6 orig] plan 109 §513 R2b-2c-5 M1: begun by the latch, roster[04B3] now = 04C0's view's member (the stats view's on another member);
  // M3: not latched too - the To read 0x17099 takes 0x91 (04B3 0) / 0x99 / 0x9A and redraws: 3151B.c 204 / 229 read 04B3 then, not iVar11
  Actor *r04 = (game_type_u6() && view_manager->u6_oob < 0) ? u6_member_04b3() : NULL;
  if (r04) {
    view_manager->u6_cache_count(r04);
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST move count %s actor %d e6f6 %d\n", site, r04->get_actor_num(), (int)view_manager->u6_cache_e6f6()); // (test only)
    return;
  }
  view_manager->u6_cache_count_member();
}

void Event::u6_move_inv_ask_target() {
  scroll->display_string("To ");
  if (push_obj->obj_n == 0x4C) { // [U6 orig] 0x3193F: the amulet never moves (readied or not)
    scroll->display_string("\n\nMagical energy prevents you from removing the amulet.\n");
    u6_move_inv_end(true);
    return;
  }
  u6_focus2_erase(1); // [U6 orig] plan 109 S14b-2: 0x3151B:141-144 (0495 = 7, 0x16125(0), 0492 = 1) after the amulet
  // [U6 orig] plan 109 §513 R2b-2c-5 M1: 3151B.c 134-135 - iVar11 = 04B3 after the quantity read, before To: begun by the latch (04B3
  // in the roster) the transfer's owner ("yourself", 0x1E937) and the class-8 index are 04C0's view's member then
  if (game_type_u6() && u6_inv_latched && u6_inv_src_oob < 0 && view_manager->u6_logical_view()) {
    Actor *r04 = u6_member_04b3();
    if (r04) {
      u6_inv_owner = r04;
      u6_inv_src_slot = (sint16)view_manager->u6_logical_view()->get_party_member_num();
    }
  }
  get_target("");
  if (u6_inv_latched && !u6_latch_focused && mode == INPUT_MODE) {
    // [U6 orig] W6-1b-6a-2c-3: the latched read left 0492 = 0 - 140-144 are skipped: no cursor; a raw key -> "nobody."
    map_window->set_show_cursor(false);
    u6_prompt_no_cursor = true;
  }
  if (u6_inv_preset_actor || u6_inv_preset_obj) { // a drag (plan 28 22): the dropped-on target, as if clicked
    Actor *a = u6_inv_preset_actor;
    Obj *o = u6_inv_preset_obj;
    u6_inv_preset_actor = NULL;
    u6_inv_preset_obj = NULL;
    if (a)
      select_actor(a);
    else
      select_obj(o, NULL);
  }
}

/* [U6 orig] 0x31971-0x31F2D: the destination of an inventory Move. */
void Event::u6_move_inv_target(Obj *obj, Actor *actor, const MapCoord *loc) {
  Obj *src = push_obj;
  Actor *owner = u6_inv_owner;
  Actor *leader = player->get_actor();
  int cls = u6_move_stack_class(src->obj_n);
  uint16 qty = u6_inv_qty;
  const bool asked = u6_move_033a_asked();
  // the map square picked (if any): the turn uses B6A3/B6A5 instead (plan 102b); the range test reads it (0x319AF)

  if (!obj && !actor) {
    scroll->display_string("nobody.\n");
    u6_move_inv_end(true);
    return;
  }
  // [U6 orig] plan 109 §513 3b-1: the destination is the picked record B6B3 - a panel pick gives the object (and nuvie also
  // its holder): the record branch; only an actor alone (a map square, the owner icon) is the actor branch
  if (obj && !obj->is_on_map() && game_type_u6()) // (a map pick keeps nuvie's actor-first order: unchanged here)
    actor = NULL;
  if (actor) {
    // [U6 orig] 0x3198C..0x3199E: only a map record (flags & 0x18 == 0) is tested here - an actor held in a
    // container (the roster aboard) goes on to the actor checks (plan 109i-30)
    U6ObjListBridge *ob = U6ObjListBridge::get();
    bool on_map = !ob->active() || (ob->model().flags[actor->get_actor_num()] & 0x18) == 0;
    if (on_map && !u6_actor_available(actor, "move-target")) {
      scroll->display_string("\n\nOut of range!\n");
      u6_move_inv_end(true);
      return;
    }
    if (actor == owner) { // 0x31BB4: "yourself." then the leader's turn and cost
      scroll->display_string("yourself.\n");
    } else {
      scroll->display_string(actor_text_name(actor)); // [U6 orig] 0x31A0B: 0x1D15C's name, then ".\n" (plan 109i-42 §157)
      scroll->display_string(".\n");
      if (!u6_actor_available(actor, "move-actor")) {
        scroll->display_string("\nThis person is not around!\n");
        u6_move_inv_end(true);
        return;
      }
      if (!actor->is_in_party()) {
        scroll->display_string("\nOnly within the party!\n");
        u6_move_inv_end(true);
        return;
      }
      view_manager->u6_cache_count(actor); // [U6 orig] plan 109 §513 C1a: 0x31A5E 0x1D998(B6B3) - the target's counts
      // [U6 orig] 0x31A63-0x31ACA: signed 16-bit capacity test
      uint16 w;
      if (cls != 0) {
        w = (uint16)(obj_manager->get_obj_weight_unscaled(src->obj_n) * qty);
        if (u6_reduced_weight(src->obj_n))
          w = (uint16)((sint16)w / 10);
      } else {
        U6ObjListBridge::get()->cut_ring_walk(src, "move", "0x1D957"); // [U6 orig] plan 112l O1: 3151B.c 0x1D957 over the moved record
        w = (uint16)(u6_weight_own(obj_manager, src) + u6_weight_desc(obj_manager, src));
      }
      sint16 cap = (sint16)(actor->get_strength() * 20);
      // [U6 orig] plan 109 §513 C1b: 0x31AC4 reads the cache 0x31A5E just counted over the target
      sint16 total = (sint16)(uint16)(w + (view_manager->u6_cache_classic() ? view_manager->u6_cache_load() : u6_carry_total(obj_manager, actor)));
      if (cap < total) {
        scroll->display_string("\nCan't carry!\n");
        u6_move_count_current("cant-carry"); // [U6 orig] plan 109 §513 C1a / R2b-2c-2: 0x31AE3 0x1D998(roster[04B3]) - 04B3 now
        u6_move_inv_end(true);
        return;
      }
      // [U6 orig] plan 109 §513 C2a-3b: 3151B.c 211-219 - a readied source moved to another actor than roster[the source slot]
      // clears its cached slot (0x1E644), class 8 also E6F9[that slot] / E6EE
      if (src->is_readied() && owner != actor) {
        const bool two = U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(src->obj_n) + src->frame_n) == 8;
        // [U6 orig] plan 109 §513 2b C3a: 0x31B36 writes ds:E6F9 + 04B3 = 0 - with 04B3 past the roster that byte, through the gate;
        // a byte it does not model, or a write changing E709: a named stop before the move (0x31A5E's count of the target above is
        // the original's too)
        if (two && u6_inv_src_oob >= 0 && u6_oob_clear_stop("move", u6_inv_src_oob)) { // (R2b-2c-2: the N kept, 3151B.c 135 / 214)
          u6_move_inv_end(true);
          return;
        }
        u6_unready_effect(owner, src); // [U6 orig] 0x31AF6 0x1E937(roster[iVar11], rec) - before the slot cache (3151B.c 207)
        view_manager->u6_cache_clear_record(U6ObjListBridge::get()->thing_rec(src), two, u6_inv_src_slot, // (R2b-2c-2: iVar11 kept)
                                            game_type_u6() && u6_inv_src_oob >= 0, u6_inv_src_oob);
      } else
        u6_unready_effect(owner, src); // [U6 orig] 0x31AF6 (F-fade-c2b)
      if (cls == 0 && U6ObjListBridge::get()->cut_rec(src) >= 0) // [U6 orig] plan 112k R7: 0x1B59D brings a cut record back
        U6ObjListBridge::get()->cut_into(src, 0x10, actor, NULL, false);
      else {
      U6ObjListBridge::get()->cmd_move_inv_begin(src, owner);
      // [U6 orig] plan 109 §513 3b-2: class 2 as gold - a new part merged into the target (0x1B701, the chosen record's
      // quality), then 0x1B8B8 over the subtree of the source's parent (3151B.c 225), not units taken from the chosen stack
      Actor *src_holder = src->get_actor_holding_obj();
      U6LList *src_scope = src->is_in_container() ? src->get_container_obj()->container : NULL;
      uint16 qword = (uint16)(((uint16)src->quality << 8) | (qty & 0xFF));
      Obj *part = cls == 4 ? u6_new_gold(qty) : cls != 0 ? u6_copy_units(obj_manager, src, qty) : src;
      if (part == src && src_holder && src_holder != owner && !src_holder->is_in_party() && src->is_in_inventory())
        src_holder->inventory_remove_obj(src, false); // plan 109 §513 3b-3: from an NPC only the record moves (no unready code)
      if (cls != 0)
        obj_manager->moveto_inventory(part, actor);
      else
        actor->inventory_add_object(part, NULL, false); // [U6 orig] 0x31B9D 0x1B59D: no stacking
      if (cls == 2 && obj_manager->is_stackable(part) && (part->qty >> 8) == 0 && part->quality != 0)
        part->qty = (uint16)((part->quality << 8) | (part->qty & 0xFF)); // (an unmerged part keeps its quality for the save)
      // [U6 orig] plan 109 §513 R2b-2c-5 M2: a map container's child has no holder - 3151B.c 226's 0x1B8B8 is over its parent (the bag)
      // all the same: the walk over src_scope through the acting member (the helpers use `this` only for a NULL / own-inventory scope)
      Actor *sub = src_holder ? src_holder : (src_scope ? owner : NULL);
      if (cls == 4 && sub) // [U6 orig] 0x31B8D: 0x1B8B8 over the subtree of the source's parent (section 205; 3b-3: the holder)
        sub->u6_subtract_gold(qty, src_scope);
      else if (cls != 0 && sub)
        sub->u6_subtract_units(src->obj_n, qword, src_scope);
      U6ObjListBridge::get()->cmd_move_inv_end(cls != 0 ? U6OL_MOVE_ACTOR_STACK : U6OL_MOVE_ACTOR_OBJ, src, part, actor, NULL, qty, true);
      }
      U6UseCode::unready_fx_obj = NULL; // (F-fade-c2b: the ring's flag / cloak's timer / fade were 0x1E937's at 0x31AF6)
      u6_move_count_current("after"); // [U6 orig] plan 109 §513 C1a / R2b-2c-2: 0x31BAD 0x1D998(roster[04B3]) after the transfer - 04B3 now
    }
    // [U6 orig] 0x3151B (Ghidra 3151B_FUN_2f69_1e8b.c:229-234): after the transfer or "yourself." the leader turns to B6A3/B6A5 - whatever the
    // [U6 orig] target was picked with (plan 102b)
    u6_face_cursor();
    player->subtract_movement_points(5);
    if (view_manager->get_current_view() == (View *)view_manager->get_inventory_view())
      { view_manager->u6_cache_count_shown(); view_manager->u6_e70f_clear(); } // [U6 orig] plan 109 §513 C1a / 2b: 0x31F1D 0x1E272(E709) when 04C0 is 0x92
    if (view_manager->u6_latent_1df45_hang(true, "move"))
      return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3d: that 0x1E272's 0x1DF45 hangs at the window's first glyph cell (the latent state)
    view_manager->u6_status_number(true); // [U6 orig] 0x31F11..0x31F1D: 0x1E272 at the common end (plan 109i-39b2)
    if (view_manager->get_current_view() == (View *)view_manager->get_inventory_view())
      view_manager->u6_e70f_capture(); // (2b: its 0x1DF45's grid)
    if (!asked)
      u6_move_end_033a(); // [U6 orig] plan 124: 0x31F22 - an open bag stays open
    u6_move_inv_end(true);
    return;
  }

  // a record >= 0x100
  if (obj->is_on_map()) {
    // [U6 orig] 0x319AF..0x319D3 (plan 109i-41a-2): the picked square B6AF/B6B1 against the centre ds:2C56/2C58
    MapCoord c = u6_centre_loc();
    int px = loc ? loc->x : obj->x, py = loc ? loc->y : obj->y;
    if (abs(px - (int)c.x) > 1 || abs(py - (int)c.y) > 1)
      scroll->display_string("\n\nOut of range!\n");
    else
      scroll->display_string("nobody.\n");
    u6_move_inv_end(true);
    return;
  }
  const char *msg = NULL;
  std::string bag;
  if (u6_is_move_container(obj->obj_n)) { // [U6 orig] plan 112o: 0x314F9, the topmost holder of both
    U6ObjListBridge::get()->ring_top(obj);
    U6ObjListBridge::get()->ring_top(src);
  }
  if (!u6_is_move_container(obj->obj_n))
    msg = "\n\nnot a container\n";
  else if (obj->get_actor_holding_obj() != src->get_actor_holding_obj())
  { // [U6 orig] 0x31C5D (plan 113s S3c-6: the text as it is now)
    bag = U6ObjListBridge::get()->ds_text(0x2002, "\n\nCan't move to another person's bag.\n");
    msg = bag.c_str();
  }
  else if (U6ObjListBridge::get()->active() && U6ObjListBridge::get()->thing_rec(src) >= 0 && U6ObjListBridge::get()->thing_rec(src) < 0x100)
    msg = "\n\nIt's too big to fit inside a container.\n"; // [U6 orig] plan 112q: 3151B.c 247 (ds:2029): a thing that is an actor's record
  else if (src->is_readied())
    msg = "\n\nYou have to unready it first.\n";
  else if (obj == src)
    msg = "\n\nHow can a container go into itself!\n";
  else if (obj->obj_n == OBJ_U6_SPELLBOOK && src->obj_n != OBJ_U6_SPELL)
    msg = "\n\nOnly spells can go into the spellbook.\n";
  else if (obj->obj_n == OBJ_U6_VORTEX_CUBE && src->obj_n != 0x49)
    msg = "\n\nOnly moonstones can go into the vortex cube.\n";
  if (msg) {
    scroll->display_string(msg);
    u6_move_inv_end(true);
    return;
  }
  bool out_of = (src->get_container_obj() == obj);
  if (out_of && obj->obj_n == OBJ_U6_SPELLBOOK && src->obj_n == OBJ_U6_SPELL) {
    scroll->display_string("\n\nSpells are not suppose to be taken out from the Spellbook.\n");
    u6_move_inv_end(true);
    return;
  }
  scroll->display_string(out_of ? "out of " : "into ");
  player->subtract_movement_points(5); // [U6 orig] charged before the move
  // [U6 orig] out of: to the parent of the container (0x1B59D state 8 even under an actor);
  // into: 0x1B59D refuses a container moved into its own descendant, the command goes on regardless
  Obj *dest_obj = out_of ? obj->get_container_obj() : obj;
  Actor *dest_actor = (out_of && !dest_obj) ? obj->get_actor_holding_obj() : NULL;
  if (U6ObjListBridge::get()->cut_rec(obj) >= 0) { // [U6 orig] plan 112k R7: into a spellbook outside the main list
    if (cls != 0)
      U6ObjListBridge::get()->hook_unsupported("move of a stack into a cut container");
    else
      U6ObjListBridge::get()->cut_put_in(src, obj);
    push_obj = NULL; // (its object is gone)
  } else {
  U6ObjListBridge::get()->cmd_move_inv_begin(src, owner);
  bool moved = out_of || !u6_is_inside(obj, src);
  Obj *part = src;
  Actor *src_holder = src->get_actor_holding_obj(); // plan 109 §513 3b-3: the source's holder (E70D: an NPC, not the acting member)
  if (moved) {
    if (cls == 4) { // [U6 orig] 0x31DD8-0x31DF4 / 0x31EAF-0x31ECB: the stored word (section 205); the source goes first, its children spilling
      part = u6_new_gold(qty);
      if (src->qty == qty)
        (src_holder ? src_holder : owner)->u6_delete_gold(src); // (the children spill to the source's parent; src is freed)
      else {
        src->qty = (uint16)(src->qty - qty);
        src->quality = (uint8)(src->qty >> 8);
      }
    } else
      part = cls != 0 ? u6_take_units(obj_manager, src, qty) : src;
    if (part == src && src_holder && src_holder != owner && !src_holder->is_in_party() && src->is_in_inventory())
      src_holder->inventory_remove_obj(src, false); // plan 109 §513 3b-3: from an NPC only the record moves (no unready code)
    if (dest_obj)
      obj_manager->moveto_container(part, dest_obj, cls != 0); // [U6 orig] class 0: 0x1B59D, no stacking
    else if (dest_actor) {
      if (cls != 0)
        obj_manager->moveto_inventory(part, dest_actor);
      else
        dest_actor->inventory_add_object(part, NULL, false);
    }
  }
  U6ObjListBridge::get()->cmd_move_inv_end(cls != 0 ? U6OL_MOVE_CONT_STACK : U6OL_MOVE_CONT_OBJ, src, part, NULL, obj, qty, moved);
  }
  scroll->display_string(u6_name(obj)); // [U6 orig] 0x31EFB: the container's name alone (plan 109i-39)
  scroll->display_string("\n");
  if (view_manager->get_current_view() == (View *)view_manager->get_inventory_view())
    { view_manager->u6_cache_count_shown(); view_manager->u6_e70f_clear(); } // [U6 orig] plan 109 §513 C1a / 2b: 0x31F1D 0x1E272(E709) when 04C0 is 0x92
  if (view_manager->u6_latent_1df45_hang(true, "move"))
    return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3d: as above (a move into a held container: the later records move up)
  view_manager->u6_status_number(true); // [U6 orig] 0x31F1D: 0x1E272 after the name (plan 109i-39b2)
  if (view_manager->get_current_view() == (View *)view_manager->get_inventory_view())
    view_manager->u6_e70f_capture(); // (2b: its 0x1DF45's grid)
  if (!asked)
    u6_move_end_033a();
  u6_move_inv_end(true);
}

/* A UI drag (plan 28 22). [U6 orig] the original has no drag-and-drop: 0x16399 latches a press (ds:04BA/04BC,
 * B64F) and a release only clears the latch, so every mouse object action is a command plus a target press
 * (0x15D54 / 0x15747 / 0x17099). nuvie's drag of an object held by a party member is therefore run as the
 * keyboard Move (0x3151B) with the dropped-on actor or container as the "To " target: same text, quantity
 * question, checks, cost and shadow transaction. Other sources keep nuvie's paths (LEGACY); a drag while another
 * command is running is refused, as an original press there would only pick that command's target. */
U6DragResult Event::u6_drag_check(Obj *src, Obj *dest1, Obj *dest2) {
  if (game->get_game_type() != NUVIE_GAME_U6 || !src)
    return U6DRAG_LEGACY;
  Actor *holder = src->get_actor_holding_obj();
  if (!holder || !holder->is_in_party())
    return U6DRAG_LEGACY;
  // a container on the map (or in one): the original's equivalent is a Drop on its square, not a Move (plan 28
  // 22.7, later stage) - keep nuvie's path for now
  Obj *dests[2] = { dest1, dest2 };
  for (int i = 0; i < 2; i++) {
    Actor *dh = dests[i] ? dests[i]->get_actor_holding_obj() : NULL;
    if (dests[i] && (!dh || !dh->is_in_party()))
      return U6DRAG_LEGACY;
  }
  if (mode != MOVE_MODE && mode != EQUIP_MODE)
    return U6DRAG_REFUSED;
  return U6DRAG_DONE;
}

/* Dropped in an inventory view (InventoryWidget: hit_obj = the object under the cursor, shown_cont = the
 * container the view shows, up_icon = the icon that leads to its parent) or a container view (ContainerWidget:
 * shown_cont only). The container a Move would take the object out of is never the target of a plain drop
 * there (0x3151B: target == parent = "out of"), except where the drop means "up": the up icon, or the root of
 * the holder's own inventory for an object in a bag (one level, as the original's out-of). */
/* The check both the widget's accept and u6_drag_inv use, so the two always agree. */
/* A map object (plan 35): [U6 orig] the Get command (to the leader), then this drop for the object the leader now
 * holds; only when the drop's containers are held by party members (a container on the map: 22d, nuvie's drag). */
U6DragResult Event::u6_drag_inv_check(Obj *src, Obj *hit_obj, Obj *shown_cont, Actor *view_actor) {
  Obj *hit_cont = (hit_obj && u6_is_move_container(hit_obj->obj_n)) ? hit_obj : NULL;
  if (src && src->is_on_map()) {
    Obj *dests[2] = { shown_cont, hit_cont };
    for (int i = 0; i < 2; i++) {
      Actor *dh = dests[i] ? dests[i]->get_actor_holding_obj() : NULL;
      if (dests[i] && (!dh || !dh->is_in_party()))
        return U6DRAG_LEGACY;
    }
    return u6_drag_get_check(src, view_actor);
  }
  return u6_drag_check(src, shown_cont, hit_cont);
}

U6DragResult Event::u6_drag_inv(Obj *src, Actor *view_actor, Obj *hit_obj, Obj *shown_cont, bool up_icon) {
  U6DragResult r = u6_drag_inv_check(src, hit_obj, shown_cont, view_actor);
  if (r != U6DRAG_DONE)
    return r;
  if (src->is_on_map()) { // plan 35
    // a cell that is not a container means the view's root / shown container; and the Get may merge into a stack
    // there, which list_add_obj frees - so it is not kept
    if (hit_obj && !u6_is_move_container(hit_obj->obj_n))
      hit_obj = NULL;
    Obj *got = u6_drag_get_run(src); // the record the Get selected on src's square (plan 109i10c legacy-get)
    if (got)
      u6_drag_inv(got, view_actor, hit_obj, shown_cont, up_icon);
    return U6DRAG_DONE;
  }
  Actor *holder = src->get_actor_holding_obj();
  Obj *parent = src->get_container_obj();
  Obj *target = NULL;
  bool root = false;
  if (up_icon) {
    Obj *up = shown_cont ? shown_cont->get_container_obj() : NULL;
    if (shown_cont && parent == shown_cont)
      target = shown_cont; // out of the shown container
    else if (up)
      target = up;
    else
      root = true;
  } else if (hit_obj && u6_is_move_container(hit_obj->obj_n))
    target = hit_obj;
  else if (shown_cont)
    target = shown_cont;
  else
    root = true;
  if (hit_obj == src && !up_icon)
    return U6DRAG_DONE; // dropped back on itself: no command
  if (!root) {
    if (target == parent && !(up_icon && target == shown_cont))
      return U6DRAG_DONE; // dropped where it already is
    u6_drag_move(src, NULL, target);
    return U6DRAG_DONE;
  }
  if (view_actor && view_actor != holder)
    u6_drag_move(src, view_actor, NULL);
  else if (src->is_readied())
    unready(src); // [U6 orig] the Unready command (0x1E988 from a doll press, 0xA8); no list change
  else if (parent)
    u6_drag_move(src, NULL, parent); // out of its bag, one level up
  return U6DRAG_DONE;
}

/* Dropped on an actor: a party view portrait or the actor's square on the map. */
U6DragResult Event::u6_drag_actor(Obj *src, Actor *a) {
  if (src && src->is_on_map())
    return u6_drag_get(src, a, false); // plan 34
  U6DragResult r = u6_drag_check(src);
  if (r != U6DRAG_DONE)
    return r;
  if (a)
    u6_drag_move(src, a, NULL);
  return U6DRAG_DONE;
}

/* Dropped on a doll (plan 32). [U6 orig] there is no drag: pressing an object in the inventory panel (0x9B) gives
 * 0xA7 -> 0x1E69B Ready unless it is a container of table ds:1C00 other than the spellbook (0x15B4D-0x15B72; the
 * jump table of 0x17099 at 0x170D5). So the holder's own object is Readied (a container: no command - pressing one
 * opens it, 0xA0); another member's object is first Moved to the doll's actor (0x3151B), then Readied when that
 * Move finished at once with the object now there (a quantity question leaves the Ready out; so does a readied
 * amulet or lit torch, which select_view_obj hands to its usecode - the torch is freed there; and a readied stack,
 * whose one moved unit is a new object). */
U6DragResult Event::u6_drag_doll(Obj *src, Actor *a) {
  if (src && src->is_on_map())
    return u6_drag_get(src, a, true); // plan 34
  U6DragResult r = u6_drag_check(src);
  if (r != U6DRAG_DONE || !a)
    return r;
  if (src->get_actor_holding_obj() != a) {
    bool may_ready = !(src->is_readied() && usecode->cannot_unready(src));
    u6_drag_move(src, a, NULL);
    if (!may_ready || mode != MOVE_MODE || src->get_actor_holding_obj() != a)
      return U6DRAG_DONE;
  }
  if (src->is_readied() || (u6_is_move_container(src->obj_n) && src->obj_n != OBJ_U6_SPELLBOOK))
    return U6DRAG_DONE;
  ready(src, a);
  return U6DRAG_DONE;
}

/* The accept check of a drop on an actor (a map square, a portrait, a doll): a map object is a Get, any other
 * object goes by u6_drag_check (plan 34). Accept and perform (u6_drag_actor / u6_drag_doll) split the same way. */
U6DragResult Event::u6_drag_target_check(Obj *obj, Actor *a) {
  if (obj && obj->is_on_map())
    return u6_drag_get_check(obj, a);
  return u6_drag_check(obj);
}

/* A map object dropped on an actor, a portrait or a doll (plan 34). [U6 orig] the Get command 0x30F85 (it always
 * gives to the leader, at once, plan 28 15) on the object's square, then - for another party member - the Move to
 * that member (0x3151B, u6_drag_actor), or for a doll the doll's Ready (u6_drag_doll: Move first for another
 * member). On the leader's level, for the leader or a party member; anything else keeps nuvie's drag (LEGACY).
 * [U6 orig] plan 109i10c legacy-get: the Get works on the record its selector picks on that square (B6B3, replaced
 * by 0x2FFA9 for an actor or an ignored tile), so when that is not the dragged object the selected record is the one
 * taken and moved on - the drag no longer falls back to nuvie's own Get (Lua actor_get_obj). With the normal
 * interface MapWindow drags get_obj's top non-ignored object (or a neighbour's top two-square one), which the
 * selector also picks on its base square; only the current-tile / original-tile ignore flag can tell them apart. */
U6DragResult Event::u6_drag_get_check(Obj *obj, Actor *a) {
  if (game->get_game_type() != NUVIE_GAME_U6 || !obj || !a || !obj->is_on_map()
      || map_window->get_interface() != INTERFACE_NORMAL)
    return U6DRAG_LEGACY;
  Actor *leader = player->get_actor();
  if (obj->z != leader->get_z() || (a != leader && !a->is_in_party()))
    return U6DRAG_LEGACY;
  if (mode != MOVE_MODE && mode != EQUIP_MODE)
    return U6DRAG_REFUSED;
  return U6DRAG_DONE;
}

/* The keyboard Get (u6_selftest_get's sequence), the direction given as the arrow keys give it (select_direction,
 * relative to the leader - select_target would take it from the map cursor). The Get leaves the object with the
 * leader (a stack merge keeps it, list_add_obj); a lit torch is readied by the Get and goes no further (a Move would
 * burn it out, select_view_obj). */
Obj *Event::u6_drag_get_run(Obj *obj) {
  Actor *leader = player->get_actor();
  Obj *sel = u6_get_select(MapCoord(obj->x, obj->y, obj->z)); // what the Get below takes (NULL: "nothing")
  newAction(GET_MODE);
  if (mode == INPUT_MODE && input.get_direction)
    select_direction((sint16)obj->x - (sint16)leader->get_x(), (sint16)obj->y - (sint16)leader->get_y());
  for (int k = 0; k < 4 && mode != MOVE_MODE; k++)
    endAction();
  if (mode == MOVE_MODE && sel && sel->get_actor_holding_obj() == leader && !sel->is_readied())
    return sel;
  return NULL;
}

U6DragResult Event::u6_drag_get(Obj *obj, Actor *a, bool doll) {
  U6DragResult r = u6_drag_get_check(obj, a);
  if (r != U6DRAG_DONE)
    return r;
  Actor *leader = player->get_actor();
  Obj *got = u6_drag_get_run(obj);
  if (!got)
    return U6DRAG_DONE;
  if (doll)
    u6_drag_doll(got, a);
  else if (a != leader)
    u6_drag_actor(got, a);
  return U6DRAG_DONE;
}

/* An inventory object dropped on a map square without an actor (plan 28 23): [U6 orig] the Drop command 0x30B6A
 * with that square as the "Location: " answer. The original-style Drop runs only with the normal interface
 * (u6_drop_select), so other interfaces keep nuvie's drag. */
U6DragResult Event::u6_drag_map_check(Obj *src) {
  U6DragResult r = u6_drag_check(src);
  if (r == U6DRAG_DONE && map_window->get_interface() != INTERFACE_NORMAL)
    return U6DRAG_LEGACY;
  return r;
}

/* The sequence of u6_selftest_drop: DROP_MODE, the object, (the quantity), then the location from the preset.
 * The preset is set only once the command waits for its object, and stays only while the quantity question is
 * open (the readied amulet / lit torch guard, a refused newAction or an immediate drop leave none). */
U6DragResult Event::u6_drag_map(Obj *src, uint16 x, uint16 y, uint8 z) {
  U6DragResult r = u6_drag_map_check(src);
  if (r != U6DRAG_DONE)
    return r;
  newAction(DROP_MODE);
  if (mode != INPUT_MODE || drop_obj)
    return U6DRAG_DONE; // refused (aboard a vehicle, paused)
  u6_drop_preset = true;
  u6_drop_preset_loc = MapCoord(x, y, z);
  select_view_obj(src, src->get_actor_holding_obj());
  if (!u6_drop_waiting_quantity())
    u6_drop_preset = false;
  return U6DRAG_DONE;
}

/* A map object dropped on a map square without an actor (plan 33). [U6 orig] the Move command 0x3151B on the
 * object's square, with the direction towards the drop square: name, "Out of range!" unless adjacent to the leader,
 * the leader turns, "To " + direction, then the move (pushFrom(MapCoord) / pushTo / u6_move_map) - no get usecode and
 * no line test, unlike nuvie's drag (move_on_drop, can_get_obj). The direction is the sign of the offset, one square;
 * the original's press direction 0x146A9 uses the slope beyond the 3x3 box (0x147B1, a known approximation, as for
 * nuvie's mouse direction in the keyboard Move). The keyboard Move (pushFrom(MapCoord), the leader's level) takes the
 * square's top object, or a visible actor there, and no object on the leader's own square: when that is not the
 * dragged object, nuvie's drag stays (LEGACY). The offset ignores the map wrap, as before. Accept and perform share
 * this check. */
U6DragResult Event::u6_drag_map_obj_check(Obj *obj) {
  if (game->get_game_type() != NUVIE_GAME_U6 || !obj || !obj->is_on_map()
      || map_window->get_interface() != INTERFACE_NORMAL)
    return U6DRAG_LEGACY;
  Actor *pl = player->get_actor();
  if (obj->z != pl->get_z() || (obj->x == pl->get_x() && obj->y == pl->get_y()))
    return U6DRAG_LEGACY;
  Actor *a = game->get_actor_manager()->get_actor(obj->x, obj->y, obj->z);
  if ((a && a->is_visible()) || obj_manager->get_obj(obj->x, obj->y, obj->z) != obj)
    return U6DRAG_LEGACY;
  if (mode != MOVE_MODE && mode != EQUIP_MODE)
    return U6DRAG_REFUSED;
  return U6DRAG_DONE;
}

/* [U6 orig] 0x146A9 (plan 37): the direction of a press (X, Y) from the reference (cx, cy) - here rx = X - cx,
 * ry = Y - cy in 320x200 screen pixels. 0 N, 1 NE, 2 E, 3 SE, 4 S, 5 SW, 6 W, 7 NW, -1 none. Inside the box
 * [-24, 24) x [-24, 24) (0x146DC) a 3x3 grid split at -8 / +8 (0x1471A); outside, the slope (0x147B1): the axis when
 * the other delta is 0 or the integer ratio (idiv) is 2 or more, else the diagonal; cx > X is west, cy > Y north. */
sint8 Event::u6_press_dir(sint16 rx, sint16 ry) {
  if (rx >= -24 && rx < 24 && ry >= -24 && ry < 24) {
    if (rx < -8)
      return ry < -8 ? 7 : (ry < 8 ? 6 : 5);
    if (rx < 8)
      return ry < -8 ? 0 : (ry < 8 ? -1 : 4);
    return ry < -8 ? 1 : (ry < 8 ? 2 : 3);
  }
  int adx = abs(rx), ady = abs(ry);
  sint8 d = -1;
  if (adx > ady) {
    if (ady == 0 || adx / ady >= 2)
      d = rx < 0 ? 6 : 2;
  } else if (adx == 0 || ady / adx >= 2)
    d = ry < 0 ? 0 : 4;
  if (d == -1)
    d = rx < 0 ? (ry < 0 ? 7 : 5) : (ry < 0 ? 1 : 3);
  return d;
}

/* [U6 orig] plan 102b: ds:B6A3/B6A5 are kept for the classic view of the original screen (the fixed 11x11 map whose
 * centre square has pixel 0x58) */
bool Event::u6_cursor_active() {
  return game->get_game_type() == NUVIE_GAME_U6 && game->is_orig_style()
      && map_window->get_interface() == INTERFACE_NORMAL;
}

// [U6 orig] a target taken with the keyboard: the square's top-left pixel (0x16399: (ds:0493 << 4, ds:0494 << 4) on
// Enter, square * 16 for a direction key that selects)
void Event::u6_note_cursor_square(uint16 x, uint16 y, uint8 z) {
  if (!u6_cursor_active())
    return;
  sint16 vx = map_window->get_cur_x(), vy = map_window->get_cur_y();
  u6_cursor_px = (sint16)(16 * WRAPPED_COORD(x - vx, z));
  u6_cursor_py = (sint16)(16 * WRAPPED_COORD(y - vy, z));
}

// Move's "To " (0x3161D) and the other ds:04BE = 0 prompts (plan 49) ask for a direction, not a target
bool Event::u6_in_dir_prompt() {
  return u6_press_dir_input || (last_mode == PUSH_MODE && (push_obj || push_actor));
}

/* [U6 orig] 0x35785(r) (plan 109i-42 §211), asked by Use 0x35910 aboard: the types ds:1D59 - inflated balloon 0x1A7,
 * balloon plans 0x10E, cannon 0xDD, balloon 0x1A4, horse 0x1AE, ladder 0x131, raft 0x19F, ship 0x19C, skiff 0x19E,
 * staff 0x4E - are refused, unless r is roster[2C54] itself (the boarded vehicle; a part of the boarded ship is turned
 * into it by 0x2D04C -> 0x19613 - nuvie: the vehicle actor's surrounding objects) or a skiff uses a ship. So aboard
 * the only switch to another vehicle by Use is skiff -> ship: 0x34919 (no xrefs) is reached only through the handler
 * table after 0x35910. roster[2C54] is nuvie's player actor (actor 0 aboard, the selected member in the alias). */
bool Event::u6_aboard_use_refused(Obj *obj, Actor *actor) {
  static const uint16 types[] = { 0x1A7, 0x10E, 0xDD, 0x1A4, 0x1AE, 0x131, 0x19F, 0x19C, 0x19E, 0x4E };
  uint16 t = obj ? obj->obj_n : actor->get_obj_n();
  bool listed = false;
  for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++)
    if (types[i] == t)
      listed = true;
  if (!listed)
    return false;
  Actor *c = player->get_actor();
  if (actor && actor == c)
    return false;
  if (obj && c) {
    std::list<Obj *> *parts = c->get_surrounding_obj_list();
    if (parts)
      for (std::list<Obj *>::iterator it = parts->begin(); it != parts->end(); it++)
        if (*it == obj)
          return false;
  }
  if (c && c->get_obj_n() == OBJ_U6_SKIFF && t == OBJ_U6_SHIP)
    return false;
  return true;
}

/* [U6 orig] Talk 0x20AD3, Look 0x302F7, Get 0x30F85, Move 0x3151B and Use 0x35809: d = 0x146A9(B6A5, B6A3) against
 * the reference 0x58, 0x58 (Move changes it only after its first turn); d != -1 turns the selected party member
 * through 0x263D4 (ds:17A3 = 0). Aboard the turned actor is roster[2C54] too - the vehicle, record 0 (Talk 0x20C77,
 * Look 0x3033E, Use 0x35977; plan 109i-42 §212): with ds:17A3 = 0 the facing turns only a skiff 0x19E (one frame a
 * direction); the ship, the raft and the balloon keep their word (U6ObjListBridge::actor_face's replica). */
void Event::u6_face_cursor() {
  Actor *a = player->get_actor();
  if (!u6_cursor_active() || a == NULL || (a->get_actor_num() == 0 && !player->u6_aboard()))
    return;
  sint8 d = u6_press_dir((sint16)(u6_cursor_px - 0x58), (sint16)(u6_cursor_py - 0x58));
  if (d >= 0) {
    static_cast<U6Actor *>(a)->u6_face(d, false);
    // [U6 orig] every command turn 0x263D4 (Talk 0x20C77, Look 0x3033E, Get 0x3102C, Move 0x315E7 / 0x31BE6, Use
    // 0x35977) is followed by 0x18F86 - the view the next 0x1EE03 reads (plan 109i-30); refused inside a command
    if (!U6ObjListBridge::get()->effect_render(true) && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST turn: 0x18F86 not run (no shadow / command open / refused)\n");
  }
}

/* sub_x, sub_y: the drop pixel inside its square (0..15). [U6 orig] the Move sets the reference to the object's square
 * centre (0x3161D-0x31640: ((x - leader x) << 4) + 0x58, the leader's square being pixels 80..95 of the map, 0x15694),
 * and a map press during "To " gives 0x146A9 of the press against it (plan 37 1 / 6). The square delta takes no map
 * wrap, as before (pushTo does not wrap its destination, plan 37 5). */
U6DragResult Event::u6_drag_map_obj(Obj *obj, uint16 x, uint16 y, uint8 z, uint8 sub_x, uint8 sub_y) {
  U6DragResult r = u6_drag_map_obj_check(obj);
  if (r != U6DRAG_DONE)
    return r;
  uint16 ox = obj->x, oy = obj->y;
  uint8 oz = obj->z;
  sint8 d = u6_press_dir((sint16)(16 * ((sint16)x - (sint16)ox) + sub_x - 8), (sint16)(16 * ((sint16)y - (sint16)oy) + sub_y - 8));
  if (d < 0)
    return U6DRAG_DONE; // dropped back on its square (0x146A9's centre): no command
  newAction(PUSH_MODE);
  if (mode != INPUT_MODE)
    return U6DRAG_DONE; // refused (aboard a vehicle)
  endAction(); // the square is given
  pushFrom(MapCoord(ox, oy, oz));
  if (mode == INPUT_MODE) { // the direction is asked
    endAction();
    pushTo(u6_dir_step_x[d], u6_dir_step_y[d], PUSH_FROM_OBJECT);
  }
  return U6DRAG_DONE;
}

/* The keyboard sequence of u6_selftest_move_inv: PUSH_MODE, the object, (the quantity), then the target, given by
 * u6_move_inv_ask_target from the preset. The preset stays only while the quantity question is open; every other
 * way out (guarded readied object, refused owner, newAction failure, the move done) clears it here. */
void Event::u6_drag_move(Obj *src, Actor *target_actor, Obj *target_obj) {
  u6_inv_preset_actor = target_actor;
  u6_inv_preset_obj = target_obj;
  newAction(PUSH_MODE);
  if (mode == INPUT_MODE && !push_obj && !push_actor)
    select_view_obj(src, src->get_actor_holding_obj());
  if (!(mode == INPUT_MODE && u6_inv_waiting_quantity())) {
    u6_inv_preset_actor = NULL;
    u6_inv_preset_obj = NULL;
  }
}

static bool u6_tile_ignored(ObjManager *om, TileManager *tm, Obj *o) { // flags3 & 0x10 (ds:B3EF)
  Tile *t = tm->get_original_tile(om->get_obj_tile_num(o->obj_n) + o->frame_n);
  return t && (t->flags3 & TILEFLAG_IGNORE);
}

/* [U6 orig] 0x2FFA9(r): the first record on r's own square (original order = nuvie list end -> start)
 * that is not r, not on an ignored tile and an object (> 0xFF). */
static Obj *u6_get_under(ObjManager *om, TileManager *tm, uint16 x, uint16 y, uint8 z, Obj *except) {
  U6LList *list = om->get_obj_list(x, y, z);
  if (!list)
    return NULL;
  for (U6Link *link = list->end(); link != NULL; link = link->prev) {
    Obj *o = (Obj *)link->data;
    if (o != except && !u6_tile_ignored(om, tm, o))
      return o;
  }
  return NULL;
}

static bool u6_all_ok_to_take(Obj *o) { // [U6 orig] 0x2F7E3: o and everything below it carry flag 0x01
  if (!o->is_ok_to_take())
    return false;
  if (o->container)
    for (U6Link *link = o->container->start(); link != NULL; link = link->next)
      if (!u6_all_ok_to_take((Obj *)link->data))
        return false;
  return true;
}

static int u6_cheb(Actor *a, uint16 x, uint16 y) { // [U6 orig] 0x2AFFB: unwrapped max(|dx|, |dy|)
  int dx = abs((int)a->get_x() - (int)x), dy = abs((int)a->get_y() - (int)y);
  return dx > dy ? dx : dy;
}

/* [U6 orig] 0x2CAFE: karma -5; every record 0..0xFF with a type, on the current level, alive, out of the party
 * and neutral: a guard 0x17E within 0x20 of the leader gets worktype 0x12; anyone else whose worktype is not
 * 0x0E / 0, not paralyzed / asleep / dead, not a corpser and within 6 gets 0x13 (worktype < 0x80) or, above
 * 0x86, 0x9B (a lute player 0x188 first gets its saved object word back). Worktypes are written as plain
 * bytes (nuvie's setters wake, re-anchor and change frames; the original does not). */
void Event::u6_city_alarm() {
  player->subtract_karma(5);
  ActorManager *am = game->get_actor_manager();
  MapCoord l = u6_centre_loc(); // [U6 orig] 0x2CB66/0x2CBAA: the centre (plan 109i-41a-2)
  for (int i = 0; i < 0x100; i++) {
    Actor *a = am->get_actor((uint8)i);
    if (!a || (a->get_obj_n() == 0 && a->get_frame_n() == 0) || a->get_z() != l.z || !a->is_alive() || a->is_in_party() // the full word (codex)
        || a->get_alignment() != ACTOR_ALIGNMENT_NEUTRAL)
      continue;
    if (a->get_obj_n() == 0x17E) {
      if (u6_cheb(a, l.x, l.y) < 0x20)
        a->u6_set_worktype_byte(0x12);
      continue;
    }
    uint8 wt = a->get_worktype();
    if (wt == 0x0E || wt == 0 || a->is_paralyzed() || a->is_sleeping() || a->get_corpser_flag())
      continue;
    if (u6_cheb(a, l.x, l.y) >= 6)
      continue;
    if (wt < 0x80)
      a->u6_set_worktype_byte(0x13);
    else if (wt > 0x86) {
      if (a->get_obj_n() == 0x188)
        static_cast<U6Actor *>(a)->u6_restore_base_obj();
      a->u6_set_worktype_byte(0x9B);
    }
  }
}

/* [U6 orig] plan 124: 0x1462B - every prompt is "\n%s:\n%>" (ds:048A), with its own line break */
void Event::u6_prompt() {
  scroll->command_prompt(); // (plan 126: once the others' turns are over)
}

/* [U6 orig] cmd_get 0x30F85 for the square `coord' (plan 28 15). Returns whether something was taken. */
Obj *Event::u6_get_select(MapCoord coord) {
  TileManager *tm = game->get_tile_manager();
  // selection (0x30FA1-0x30FEC, 0x2FFA9)
  Obj *r = NULL;
  Actor *a = u6_pick_man(coord.x, coord.y, coord.z, game->get_actor_manager()->get_actor(coord.x, coord.y, coord.z));
  if (a && a->is_visible())
    r = u6_get_under(obj_manager, tm, a->get_x(), a->get_y(), a->get_z(), NULL); // [U6 orig] plan 128: 0x2FFA9 looks on the picked man's own square
  else {
    r = obj_manager->get_obj(coord.x, coord.y, coord.z, OBJ_SEARCH_TOP, OBJ_INCLUDE_IGNORED);
    if (r && u6_tile_ignored(obj_manager, tm, r))
      r = u6_get_under(obj_manager, tm, r->x, r->y, r->z, r);
  }
  return r;
}

bool Event::u6_get(MapCoord coord) {
  u6_pick_command('G'); // [U6 orig] §246: 0x30F85:18-23 (the B6B3 mirror; the selection below is nuvie's lookup)
  return u6_get_rec(u6_get_select(coord), coord);
}

// [U6 orig] 0x30F85 from the record on (25..): r the record, coord its B6AF / B6B1 (plan 109 §513 W6-1b-6a-2c-1: the latched
// Get passes the stale B6B3's object and B6AF / B6B1)
bool Event::u6_get_rec(Obj *r, MapCoord coord) {
  Actor *leader = player->get_actor();
  if (!r || !r->is_on_map()) {
    scroll->display_string("nothing\n");
    u6_prompt();
    return false;
  }
  u6_face_cursor(); // [U6 orig] 0x30F85: 0x146A9(B6A5, B6A3) -> 0x263D4 before the name (plan 102b)
  scroll->display_string(static_cast<U6UseCode *>(usecode)->u6_count_name(r)); // [U6 orig] 0x3103B 0x2FED1 + 0x31043 the name (plan 109i-39)
  scroll->display_string("\n");
  if (abs((int)coord.x - (int)leader->get_x()) > 1 || abs((int)coord.y - (int)leader->get_y()) > 1) {
    scroll->display_string("\nOut of range!\n");
    u6_prompt();
    return false;
  }
  // [U6 orig] 0x310EC-0x3111B (plan 109i-42 §158): tileflag[basetile[type] + frame] & 8 -> printf("\n%s", "Not
  // possible") without a newline after it, 0x12CCD tile damage on the selected actor, putchar('\n'), 0x2C97F wound
  // text (Lua actor_wound_msg), then the command ends with no cost; the prompt is nuvie's, as for the other refusals here
  Tile *rt = game->get_tile_manager()->get_original_tile(obj_manager->get_obj_tile_num(r->obj_n) + r->frame_n);
  if (rt && rt->damages) {
    scroll->display_string("\nNot possible");
    // [U6 orig] plan 109i-42 §232: 0x30F85:148 0x12CCD on the selected actor (17: uVar5) - a selected Avatar killed here is
    // raised inside the hit (0x2C2E5:186 -> 0x2A8DA -> 0x2A86A -> 0x1890C); then 149 '\n' and 150 0x2C97F for him (full HP:
    // no text)
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    const bool armed = bridge->arm_avatar_raise(leader);
    const bool dmg_ok = game->get_script()->call_actor_tile_dmg(leader, rt->tile_num);
    if (bridge->avatar_raise_taken(armed) && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST get: the Avatar raised inside the hit, now at %d,%d,%d\n", leader->get_x(), leader->get_y(), leader->get_z());
    if (!dmg_ok)
      return false;
    scroll->display_string("\n");
    if (!game->get_script()->call_actor_wound_msg(leader))
      return false;
    u6_prompt();
    return false;
  }
  // [U6 orig] plan 109 §513 C1a: 30F85.c 53-55 / 116-118 / 141-143 - E6F6's counts around the Get: 2C54 != 04B3 or
  // 04C0 != 0x92 counts roster[2C54] first; a Get by the shown member in the inventory recounts it (0x1E272); 2C54 != 04B3
  // ends with roster[04B3] (after Not possible / too heavy / the Get alike)
  Actor *u6_member = player->get_party()->get_actor(view_manager->get_inventory_view()->get_party_member_num());
  const bool u6_same = leader == u6_member;
  const bool u6_92 = view_manager->get_current_view() == (View *)view_manager->get_inventory_view();
  if (!u6_same || !u6_92)
    view_manager->u6_cache_count(leader);
  // weight (0x3111E-0x311DF), signed 16-bit as the original
  uint16 w = (uint16)(u6_weight_own(obj_manager, r) + u6_weight_desc(obj_manager, r));
  if ((w == 0 && !u6_reduced_weight(r->obj_n)) || (sint16)w >= 10000 || r->obj_n == 0x19B) {
    scroll->display_string("\nNot possible\n");
    if (!u6_same)
      view_manager->u6_cache_count_member();
    u6_prompt();
    return false;
  }
  sint16 cap = (sint16)(leader->get_strength() * 20);
  // [U6 orig] plan 109 §513 C1b: 0x311CB reads the cache - counted over roster[2C54] above unless 2C54 == 04B3 with 04C0 0x92,
  // where it is the shown root's (a bag's contents when the panel shows a bag: the original's)
  if (cap < (sint16)(uint16)(w + (view_manager->u6_cache_classic() ? view_manager->u6_cache_load() : u6_carry_total(obj_manager, leader)))) {
    scroll->display_string("\nThe total is too heavy.\n");
    if (!u6_same)
      view_manager->u6_cache_count_member();
    u6_prompt();
    return false;
  }
  player->subtract_movement_points(3);
  bool stolen = !u6_all_ok_to_take(r); // before nuvie's inventory insertion marks it
  int cls = u6_move_stack_class(r->obj_n);
  if (cls == 2 && (r->obj_n != OBJ_U6_TORCH || r->frame_n == 0) && (r->qty & 0xFF) == 0 && obj_manager->u6_stack2_target(leader->get_inventory_list(), r->obj_n, r->quality) == NULL) {
    // [U6 orig] plan 109 §513 R2b-2c-5 K1e-a: a zero count adds nothing (1B701.c 57) and with no target 0x1B701 returns -1 - Get
    // deletes the source only for a record (30F85.c 110-113): it stays on the map; the rest of Get runs (reachable for the reduced
    // types 0x41-0x48: a zero weight passes the check above; a framed torch is 0x1B59D's, 30F85.c 66-67)
    U6ObjListBridge::get()->cmd_get_begin(r);
    U6ObjListBridge::get()->cmd_get_end(r, leader, U6OL_GET_STACK, coord.z == 0);
  } else if (cls != 0 && (r->obj_n != OBJ_U6_TORCH || r->frame_n == 0)) {
    U6ObjListBridge::get()->cmd_get_begin(r);
    obj_manager->moveto_inventory(r, leader); // 0x1B701 + delete: merged into the leader's stack
    U6ObjListBridge::get()->cmd_get_end(r, leader, U6OL_GET_STACK, coord.z == 0);
  } else if (r->obj_n == OBJ_U6_TORCH && r->frame_n == 1) {
    // [U6 orig] 0x31249: a lit torch is readied as it is (its qty is its remaining life); the hands are checked
    // only while the inventory view shows the leader (slots 2 and 5 = nuvie ACTOR_ARM / ACTOR_ARM_2)
    // (a two-handed object takes both: the original's ds:E6EE = 1)
    Actor *shown = view_manager->get_inventory_view()->get_inventory_widget()->get_actor();
    if (view_manager->u6_slots_live()) {
      // [U6 orig] plan 109 §513 C2a: 30F85.c 72-82 - with 2C54 == 04B3 the cached hands decide and take the record:
      // E6E8 empty -> it; else E6EE taken -> "No free hand" (no later recount); else E6EE
      if (u6_same) {
        int rec = U6ObjListBridge::get()->obj_record(r);
        if (view_manager->u6_cache_slot(2) == 0)
          view_manager->u6_cache_set_slot(2, rec);
        else if (view_manager->u6_cache_slot(5) != 0) {
          scroll->display_string("No free hand\n");
          u6_prompt();
          return false;
        } else
          view_manager->u6_cache_set_slot(5, rec);
      }
    } else if (shown == leader && leader->inventory_get_readied_object(ACTOR_ARM) != NULL
        && (leader->inventory_get_readied_object(ACTOR_ARM_2) != NULL || leader->is_double_handed_obj_readied())) {
      scroll->display_string("No free hand\n");
      u6_prompt();
      return false;
    }
    U6ObjListBridge::get()->cmd_get_begin(r);
    obj_manager->moveto_inventory(r, leader); // lit: adds the light once
    // [U6 orig] plan 109i-42 §153: 0x1B59D(0x18) readies it first in the chain whatever the hands hold; no slot -> readied
    // without one, and the slots follow 0x1DA30 (which can hide another readied object instead)
    if (!leader->add_readied_object(r))
      r->readied();
    if (leader->has_slotless_readied())
      leader->rebuild_readied_slots();
    U6ObjListBridge::get()->cmd_get_end(r, leader, U6OL_GET_TORCH, coord.z == 0);
  } else {
    if (r->obj_n == OBJ_U6_CANDLE || r->obj_n == OBJ_U6_CANDELABRA) { // [U6 orig] 0x312A0: frame 0
      r->frame_n = 0;
      r->status &= ~OBJ_STATUS_LIT; // unlit before nuvie's insertion would light the actor
    }
    if (r->obj_n == OBJ_U6_CHEST && r->frame_n == 0) // [U6 orig] 0x312C5
      r->frame_n = 1;
    if (r->obj_n == OBJ_U6_MOONSTONE) // [U6 orig] 0x312F8: its buried place is forgotten (0x131CA updates later)
      game->get_weather()->set_moonstone(r->frame_n, MapCoord(0, 0, 0));
    if (r->obj_n == OBJ_U6_INFLATED_BALLOON) // [U6 orig] 0x3133D (unreachable: weight byte 255 -> 10000)
      r->obj_n = OBJ_U6_BALLOON;
    U6ObjListBridge::get()->cmd_get_begin(r);
    obj_manager->moveto_inventory(r, leader);
    U6ObjListBridge::get()->cmd_get_end(r, leader, U6OL_GET_OBJ, coord.z == 0);
  }
  if (u6_same && u6_92)
    { view_manager->u6_cache_count_member(); view_manager->u6_cache_fill_member(); view_manager->u6_e70f_clear(); } // [U6 orig] plan 109 §513 C1a / C2a / 2b: 0x3137B 0x1E272(roster[04B3])
  if (u6_same && u6_92 && view_manager->u6_latent_1df45_hang(true, "get"))
    return true; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3b: that 0x1E272's 0x1DF45 hangs at the first glyph cell (the latent ECC4 state)
  view_manager->u6_status_number(true); // [U6 orig] 0x3137B: 0x1E272 redraws the inventory (plan 109i-39b2)
  if (u6_same && u6_92)
    view_manager->u6_e70f_capture(); // (2b: its 0x1DF45's grid)
  // [U6 orig] theft 0x31380-0x3140D (surface only)
  if (stolen && coord.z == 0) {
    r->set_ok_to_take(true, true);
    player->subtract_karma(1);
    game->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
    bool seen = false;
    ActorManager *am = game->get_actor_manager();
    for (int i = 1; i < 0xE0 && !seen; i++) {
      Actor *w8 = am->get_actor((uint8)i);
      if (w8 && w8->get_alignment() == ACTOR_ALIGNMENT_NEUTRAL && u6_actor_available(w8, "theft") && !w8->is_sleeping())
        seen = true;
    }
    if (seen) {
      scroll->display_string("\n\"Stop Thief!!!\"\n");
      u6_city_alarm();
    } else
      scroll->display_string("\nStealing!!!\n");
  }
  if (game_type_u6())
    U6ObjListBridge::get()->spell_effects(0, "get"); // [U6 orig] plan 118: 0x3140F 0x18F86
  if (!u6_same)
    view_manager->u6_cache_count_member(); // [U6 orig] plan 109 §513 C1a: 0x3142A 0x1D998(roster[04B3])
  u6_prompt();
  map_window->updateBlacking();
  return true;
}

/* [U6 orig] the records covering a square in the original order as nuvie approximates it (see u6_fill_query):
 * visible actors first, then the objects based there (list end -> start), then double-width / -height objects
 * anchored east, south and south-east whose tile covers this square (0x19C1A / 0x199FF). */
struct U6CoverRec { Obj *obj; Actor *actor; };
static void u6_covering(Game *game, uint16 x, uint16 y, uint8 z, std::vector<U6CoverRec> &out) {
  ObjManager *om = game->get_obj_manager();
  TileManager *tm = game->get_tile_manager();
  ActorManager *am = game->get_actor_manager();
  const sint8 ax[4] = {0, 1, 0, 1}, ay[4] = {0, 0, 1, 1};
  const uint8 need[4] = {0, TILEFLAG_DOUBLE_WIDTH, TILEFLAG_DOUBLE_HEIGHT, TILEFLAG_DOUBLE_WIDTH | TILEFLAG_DOUBLE_HEIGHT};
  for (int a = 0; a < 4; a++) {
    uint16 x2 = WRAPPED_COORD(x + ax[a], z), y2 = WRAPPED_COORD(y + ay[a], z);
    if (a == 0)
      for (uint16 i = 0; i < ACTORMANAGER_MAX_ACTORS; i++) {
        Actor *o = am->get_actor((uint8)i);
        if (o && o->is_visible() && o->get_obj_n() != 0 && o->get_x() == x2 && o->get_y() == y2 && o->get_z() == z) {
          U6CoverRec r = { NULL, o };
          out.push_back(r);
        }
      }
    U6LList *list = om->get_obj_list(x2, y2, z);
    if (!list)
      continue;
    for (U6Link *link = list->end(); link != NULL; link = link->prev) {
      Obj *o = (Obj *)link->data;
      if (a != 0) {
        Tile *t = tm->get_original_tile(om->get_obj_tile_num(o->obj_n) + o->frame_n);
        if (!t || (t->flags2 & need[a]) != need[a])
          continue;
      }
      U6CoverRec r = { o, NULL };
      out.push_back(r);
    }
  }
}

/* [U6 orig] 0x309C0 over the covering records: the first one whose base tile (type + frame) has flags3 & 2
 * supports, one with flags1 & 2 met before stops the scan. */
static bool u6_support_covering(Game *game, const std::vector<U6CoverRec> &recs) {
  ObjManager *om = game->get_obj_manager();
  TileManager *tm = game->get_tile_manager();
  for (size_t i = 0; i < recs.size(); i++) {
    uint16 n = recs[i].obj ? recs[i].obj->obj_n : recs[i].actor->get_obj_n();
    uint8 f = recs[i].obj ? recs[i].obj->frame_n : (uint8)recs[i].actor->get_frame_n();
    Tile *t = tm->get_original_tile(om->get_obj_tile_num(n) + f);
    if (!t)
      continue;
    if (t->flags3 & TILEFLAG_CAN_PLACE_ONTOP)
      return true;
    if (t->flags1 & TILEFLAG_BLOCKING)
      return false;
  }
  return false;
}

/* Take qty units away from an inventory stack ([U6 orig] 0x1B8B8 on the owner; nuvie takes them from the
 * chosen stack): the whole record leaves the engine and is deleted when nothing remains. */
/* plan 109 §513 3a-1: a new object of src's kind (type, frame, quality, status) with qty units - src untouched (0x1B8B8 takes
 * the units from the owner's tree afterwards) */
static Obj *u6_copy_units(ObjManager *om, Obj *src, uint16 qty) {
  Obj *n = om->copy_obj(src);
  n->set_noloc();
  n->qty = qty;
  return n;
}

static void u6_remove_units(ObjManager *om, Obj *src, uint16 qty) {
  if (qty >= src->qty) {
    om->unlink_from_engine(src);
    delete_obj(src);
  } else
    src->qty -= qty;
}

/* plan 109 §513 R2b-2c-5 B1: a record inside a container whose outermost container lies on the map (no actor above it) - B2: any stack class */
bool Event::u6_drop_map_contained(Obj *o) {
  if (!o || !o->is_in_container() || o->get_actor_holding_obj())
    return false;
  Obj *root = o->get_container_obj(true);
  return root && root->is_on_map();
}

/* [U6 orig] cmd_drop 0x30B6A (plan 28 16), for a Drop command on a held object (a party member's, or one held outside the party
 * whose drop the original's actor roster[04B3] makes: R2b-2c-4 D2), or - begun by the latch - a record inside a map container
 * (R2b-2c-5 B1 / B2). */
bool Event::u6_drop_select(Obj *obj) {
  // [U6 orig] plan 109 §513 R2b-2c-5 B1: begun by the latch, a record inside a map container (flags 8, no actor above it) goes on
  // (30B6A.c 25 tests only FFFF / & 0x18 == 0 / E709): dropped by roster[04B3] - B2: a stack too, its units taken by 0x1B8B8 over uVar4's
  // tree (30B6A.c 124 / 150), never from the chosen stack: the bag's stack keeps them (u6_drop_land's owner subtraction already)
  const bool u6_mapc = game_type_u6() && u6_drop_latch_next && obj && u6_drop_map_contained(obj);
  if (game->get_game_type() != NUVIE_GAME_U6 || map_window->get_interface() != INTERFACE_NORMAL || !u6_drop_cmd
      || !obj || (!obj->is_in_inventory() && !u6_mapc))
    return false;
  Actor *holder = obj->get_actor_holding_obj();
  if (!holder && !u6_mapc)
    return false;
  Actor *owner = holder;
  // [U6 orig] plan 109 §513 2c-1 stage 3a-2: 0x30B6A's actor is roster[04B3] (30B6A.c: uVar4), the panel's member, not the
  // record's holder - a record of E70D's actor (Pickpocket's target shown) is dropped by that member: its moves, line of
  // sight, ring and the 0x1B8B8 subtraction are the member's; the record leaves the NPC
  InventoryView *u6_iv = view_manager->get_inventory_view();
  bool u6_shown = game_type_u6() && u6_iv && view_manager->get_current_view() == (View *)u6_iv;
  // [U6 orig] plan 109 §513 R2b-2c-4 D2: 0x30B6A has no holder test (30B6A.c 25: only FFFF / A0AB & 0x18 == 0 / E709) - a record held
  // outside the party (ds:3533[N]'s page past the roster, E70D's page with 04B3 past the roster, a stale latched B6B3) is dropped by
  // roster[04B3]; taken here when the owner below is that actor: 04B3 past the roster (u6_oob's byte), begun by the latch (R2b-2c-5
  // G1: the owner, the class-8 slot and 0x1D998's actor are 04C0's view's member = u6_member_04b3, whatever the panel), or the shown
  // inventory view's member (the owner on that path) = roster[04B3]. (The shown path when 04C0 is not the shown inventory view keeps
  // the inventory view's member: an outside holder refused there - recorded)
  const bool u6_outside_ok = game_type_u6() && (view_manager->u6_oob >= 0 || (u6_drop_latch_next && u6_member_04b3() != NULL)
                             || (u6_shown && player->get_party()->get_actor(u6_iv->get_party_member_num()) == u6_member_04b3()));
  if (holder && !holder->is_in_party() && !(u6_shown && u6_iv->u6_e70d_shown() && view_manager->u6_e70d_actor() == holder) && !u6_outside_ok)
    return false;
  if (u6_shown) {
    Actor *member = player->get_party()->get_actor(u6_iv->get_party_member_num());
    if (member)
      owner = member;
  }
  // [U6 orig] plan 109 §513 W6-1b-6a-2c-2: begun by the latch, the actor is always roster[04B3] (30B6A.c 37: uVar4, taken before
  // the reads) - R2b-2c-5 G1: 04C0's view's member (u6_member_04b3), not the inventory view's, when another panel is 04C0 (the stats
  // view on another member); 04B3 past the roster: ds:3533[N] below
  u6_drop_latched = u6_drop_latch_next;
  u6_drop_latch_next = false;
  if (u6_drop_latched && u6_iv) {
    Actor *member = player->get_party()->get_actor(u6_iv->get_party_member_num());
    Actor *r04 = view_manager->u6_oob >= 0 ? NULL : u6_member_04b3();
    if (r04)
      member = r04;
    if (member)
      owner = member;
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST drop: latched, owner %d holder %d\n", owner ? owner->get_actor_num() : -1, holder ? holder->get_actor_num() : -1);
  }
  // [U6 orig] plan 109 §513 R2b-2c-1a: 0x30B6A's actor uVar4 = ds:3533[04B3] (30B6A.c 37) - with 04B3 past the roster that byte is
  // no member's but a modelled table's (ViewManager::u6_ds_byte: N 0x10 the caster byte 3543, 0x11..0x14 the far pointer 3544, 0x15..0x1814 the record words); every later use is that
  // actor (30B6A.c 38-150: the location, 0x1E937, 0x1D998, the moves, the flight source, the distance, 0x1B8B8). A byte not modelled:
  // a named stop before the drop (nothing written)
  if (game_type_u6() && view_manager->u6_oob >= 0) {
    const uint16 off = (uint16)(0x3533 + view_manager->u6_oob);
    uint8 r = 0;
    Actor *ra = view_manager->u6_ds_byte(off, r) ? game->get_actor_manager()->get_actor(r) : NULL;
    if (!ra) {
      if (getenv("U6_SCROLL_TRACE"))
        fprintf(stderr, "U6OOB drop %d: roster byte ds:%04X not modelled (named stop)\n", view_manager->u6_oob, off); // (test only)
      u6_drop_latched = false;
      endAction(true);
      return true;
    }
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB drop %d: actor ds:%04X = %d (holder %d)\n", view_manager->u6_oob, off, ra->get_actor_num(), holder ? holder->get_actor_num() : -1); // (test only)
    owner = ra;
  }
  if (!owner) { // (B1: a map container's record with no actor resolved - a guard only: the latched branch requires roster[04B3] and
                // the inventory view gives the owner; without an inventory view this stops instead of dereferencing NULL)
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: latched Drop of a map container's record with no owner (R2b-2c-5 B1)\n");
    u6_drop_latched = false;
    endAction(true);
    return true;
  }
  drop_obj = obj;
  u6_drop_active = true;
  u6_drop_asking = false;
  u6_drop_src_hidden = u6_prompt_was_hidden; // [U6 orig] §220h: the pick's endAction just ran (select_obj -> endAction -> doAction)
  if (u6_drop_latched) // [U6 orig] W6-1b-6a-2c-2: the latched read leaves 0492 as it was - no focus: the Location read has none
    u6_drop_src_hidden = !u6_latch_focused;
  u6_drop_l.src = obj;
  u6_drop_l.owner = owner;
  u6_drop_l.holder = holder;
  scroll->display_string(u6_name(obj)); // [U6 orig] 0x30BA5: the name alone (plan 109i-39)
  scroll->display_string("\n");
  if (drop_from_key)
    close_gumps();
  int cls = u6_move_stack_class(obj->obj_n);
  uint16 units = cls == 4 ? obj->qty : cls == 2 ? (obj->qty & 0xFF) : 1;
  if (cls == 0 || obj->is_readied() || units == 1) { // [U6 orig] 0x30A4E
    u6_drop_l.qty = 1;
    u6_drop_ask_location();
    return true;
  }
  scroll->display_string("How many? ");
  u6_quantity_erase(); // [U6 orig] plan 109 S14b-2: 0x30A4E:23-31
  u6_drop_asking = true;
  get_scroll_input(NULL, true, false, false);
  scroll->set_input_keyboard_only(); // [U6 orig] 0x1737A ignores the mouse (plan 42)
  if (game->is_orig_style())
    scroll->set_input_max_length(4); // [U6 orig] plan 123: 0x30AE4
  return true;
}

void Event::u6_drop_quantity(const std::string &str, bool escaped) {
  u6_drop_asking = false;
  int cls = u6_move_stack_class(drop_obj->obj_n);
  uint16 units = cls == 4 ? drop_obj->qty : (drop_obj->qty & 0xFF);
  u6_drop_l.qty = u6_quantity_answer(str, escaped, units);
  if (u6_drop_l.qty == 0) {
    endAction(true);
    return;
  }
  u6_drop_ask_location();
}

void Event::u6_drop_ask_location() {
  drop_qty = u6_drop_l.qty; // the DROP_MODE handler's "quantity known" state
  scroll->display_string("Location: ");
  // [U6 orig] plan 109 S14b-2: 0x30B6A:46-49 - 0492 != 0 -> 0x16125(0), 0492 = 1. A drag (u6_drop_preset) forces nuvie's
  // inventory selection whatever the focus was, so it erases nothing (nuvie cannot say; recorded)
  if (u6_drop_preset) u6_cmd_focus2 = false; else u6_focus2_erase(1);
  get_target("");
  if (u6_drop_preset) { // a drag (plan 28 23): the dropped-on square, as if clicked
    u6_drop_preset = false;
    MapCoord l = u6_drop_preset_loc;
    select_target(l.x, l.y, l.z);
    return;
  }
  if (game_type_u6() && mode == INPUT_MODE && map_window->get_show_cursor()) // plan 129: 0493 / 0494 stay where "Drop-" left them
    map_window->moveCursorRelative(u6_drop_cx - 5, u6_drop_cy - 5);
  // [U6 orig] plan 109i-42 §220h: 0x30B6A keeps ds:0492 = 0 (no cursor) if the object was picked with none
  if (u6_drop_src_hidden && game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && mode == INPUT_MODE) {
    map_window->set_show_cursor(false);
    u6_prompt_no_cursor = true;
  }
}

static void u6_cmd_fade(Actor *m); // (F-fade-c1, below)

/* [U6 orig] plan 109 §513 F-fade-c2a: 0x1E937(owner, rec) (1E937.c) - a readied invisibility ring 0x102: owner A0AB &= 0xFD
 * (whatever else it wears); a readied storm cloak 0x51: ds:2C69 = 0; either: 0x37940(1, owner). The move's unready usecode
 * skips these writes once (U6UseCode::unready_fx_obj) */
static void u6_unready_effect(Actor *owner, Obj *s)
{
  if (!owner || !s->is_readied() || (s->obj_n != OBJ_U6_INVISIBILITY_RING && s->obj_n != OBJ_U6_STORM_CLOAK))
    return;
  if (s->obj_n == OBJ_U6_INVISIBILITY_RING)
    owner->set_invisible(false);
  else
    Game::get_game()->get_clock()->set_timer(GAMECLOCK_TIMER_U6_STORM, 0);
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST unready effect owner %u type %x storm %u\n", (unsigned)owner->get_actor_num(), (unsigned)s->obj_n,
            (unsigned)Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_U6_STORM));
  U6UseCode::unready_fx_obj = s;
  u6_cmd_fade(owner);
}

void Event::u6_unready_fx(Actor *owner, Obj *s) { u6_unready_effect(owner, s); } // (F-fade-c2c: Pickpocket's 0x244DF)

void Event::u6_drop_target(const MapCoord *loc) {
  Obj *s = drop_obj;
  U6UseCode::unready_fx_obj = NULL;
  Actor *owner = u6_drop_l.owner;
  u6_drop_l.asked = u6_move_033a_asked(); // (plan 124: pending from before the Location read, not Drop's)
  scroll->display_string("\n");
  bool ok = (loc != NULL);
  std::vector<U6CoverRec> recs;
  if (ok) {
    MapCoord o = owner->get_location();
    uint16 x = loc->x, y = loc->y;
    u6_covering(game, x, y, o.z, recs);
    Obj *first = (!recs.empty() && recs[0].obj) ? recs[0].obj : NULL;
    bool support = u6_support_covering(game, recs);
    bool accepts = first && u6_container_accepts(first, s);
    // [U6 orig] 0x30B6A: can_move_to with ds:17B4 = 0 (only the walks 0x29046 / 0x291E0 set it) - a damaging
    // square is not refused (plan 109i-42 §114-k)
    bool m = U6Actor::u6_can_place(NULL, s, x, y, o.z, false);
    ok = (m || support || accepts);
    if(ok) {
      ok = game->get_game_map()->u6_los_range_check(o.x, o.y, x, y, o.z, 8, NULL, NULL, 0); // [U6 orig] 0x30CA7 tile 0 (§513 E2c-a)
      U6ObjListBridge::get()->flight_effects("drop gate");   // [U6 orig] its 0x1297E(0) / 36E85(0, 0) (§513 F1b; a refusal stops the model)
    }
    u6_drop_l.from = o;
    u6_drop_l.req = MapCoord(x, y, o.z);
    u6_drop_l.first = first;
    u6_drop_l.accepts = accepts;
    u6_drop_l.support = support;
  }
  if (!ok) { // [U6 orig] 0x30CB0
    scroll->display_string("\nNot possible\n");
    endAction(true);
    return;
  }
  u6_drop_l.src = s;
  u6_drop_l.ring = false; // (F-fade-c2a: the ring's flag is 0x1E937's, below)
  if (s->is_readied()) { // [U6 orig] plan 109 §513 C2a-3b: 30B6A.c 64-72 - a readied record's cached slot (0x1E644), class 8 E6F9 / E6EE
    const bool two = U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(s->obj_n) + s->frame_n) == 8;
    // [U6 orig] plan 109 §513 2b C3a: 0x30CF8 writes ds:E6F9 + 04B3 = 0 - with 04B3 past the roster that byte (E727 / E7A1 /
    // E7A3..E7A6 included), through the gate; a byte it does not model, or a write changing E709: a named stop before the drop
    if (two && u6_oob_clear_stop("drop")) {
      endAction(true);
      return;
    }
    u6_unready_effect(owner, s); // [U6 orig] 0x30CC6 0x1E937(owner, rec) - before the slot cache (30B6A.c 64)
    // [U6 orig] plan 109 §513 R2b-2c-5 G1: ds:E6F9 + 04B3 read when written (30B6A.c 70, after the Location read) - begun by the latch,
    // 04B3 is 04C0's view's member (the stats view's on another member). L1: not latched too - the Location read 0x17099 takes
    // 0x91 (04B3 0) / 0x99 / 0x9A (04B3 +- 1) and redraws (0x17364 -> 0x13A67): 04B3 is 04C0's view's member now, uVar4 the pick's
    int fslot = view_manager->get_inventory_view()->get_party_member_num();
    if (game_type_u6() && view_manager->u6_oob < 0 && view_manager->u6_logical_view())
      fslot = view_manager->u6_logical_view()->get_party_member_num();
    view_manager->u6_cache_clear_record(U6ObjListBridge::get()->thing_rec(s), two, fslot,
                                        game_type_u6() && view_manager->u6_oob >= 0);
  }
  if (game_type_u6() && view_manager->u6_oob >= 0)
    view_manager->u6_cache_count(owner); // [U6 orig] plan 109 §513 R2b-2c-1a: 0x1D998(uVar4) - ds:3533[04B3] past the roster (30B6A.c 74)
  else if (game_type_u6()) { // [U6 orig] plan 109 §513 C1a / R2b-2c-5 G1: 0x30D04 0x1D998(uVar4) after 0x1E937 - the owner taken at
    // the pick (roster[04B3] then: the latched one, or the inventory view's member); L1: not the member 04B3 names after the Location read
    view_manager->u6_cache_count(owner);
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST drop count actor %d e6f6 %d\n", owner->get_actor_num(), view_manager->u6_cache_e6f6()); // (test only)
  } else
  view_manager->u6_cache_count_member();
  if (game_type_u6() && view_manager->u6_oob >= 0 && getenv("U6_SCROLL_TRACE"))
    fprintf(stderr, "U6OOB drop count actor %d e6f6 %d\n", owner->get_actor_num(), view_manager->u6_cache_e6f6()); // (test only, R2b-2c-1a)
  game->get_script()->call_actor_subtract_movement_points(owner, 3); // [U6 orig] 0x30D0E, before the flight
  // [U6 orig] plan 109 §513 F10: 0x30D2D 1D59F(basetile[type] + frame, 8, &y, &x, owner) - the drawn path owner -> target
  // (30B6A.c 75-78: the dirty rect, the in-flight effects, 0x12C6C); the landing uses its stop (30B6A.c 91), which equals
  // the gate's (the same range / boundary rules, no map change between) - a difference is a named stop
  const uint16 t0 = (uint16)(obj_manager->get_obj_tile_num(s->obj_n) + s->frame_n);
  {
    uint16 hx = u6_drop_l.req.x, hy = u6_drop_l.req.y;
    game->get_game_map()->u6_los_range_check(u6_drop_l.from.x, u6_drop_l.from.y, u6_drop_l.req.x, u6_drop_l.req.y, u6_drop_l.from.z, 8, &hx, &hy, t0);
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST drop flight tile %u from %u,%u stop %u,%u req %u,%u\n", (unsigned)t0, (unsigned)u6_drop_l.from.x,
              (unsigned)u6_drop_l.from.y, (unsigned)hx, (unsigned)hy, (unsigned)u6_drop_l.req.x, (unsigned)u6_drop_l.req.y);
    U6ObjListBridge::get()->flight_effects("drop");
    if (hx != u6_drop_l.req.x || hy != u6_drop_l.req.y)
      U6ObjListBridge::get()->hook_unsupported("drop: the drawn flight's stop differs from the gate's");
  }
  Tile *tile = game->get_tile_manager()->get_original_tile(t0); // (the original tile: TossAnim's visual keeps the token)
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST drop visual tile %d\n", tile ? (int)tile->tile_num : -1);
  endAction(false);
  set_mode(MOVE_MODE);
  new U6DropEffect(tile, u6_drop_l.from, u6_drop_instant ? u6_drop_l.from : u6_drop_l.req);
}

void Event::u6_drop_land() {
  U6DropLanding l = u6_drop_l;
  memset(&u6_drop_l, 0, sizeof(u6_drop_l));
  Obj *s = l.src;
  if (!s)
    { U6UseCode::unready_fx_obj = NULL; return; }
  int cls = u6_move_stack_class(s->obj_n);
  bool adjacent = abs((int)l.req.x - (int)l.from.x) <= 1 && abs((int)l.req.y - (int)l.from.y) <= 1;
  U6ObjListBridge *bridge = U6ObjListBridge::get(); // shadow model (plan 28 18): begin / end around each change
  // [U6 orig] plan 112k R7: a record outside the main list - 0x1AC65 clears its word, 0x1B59D brings it back, 0x1B26F does nothing
  // (0x2F82E marks it); a stack kind goes as any (a new record, 0x1B8B8 over the owner's tree)
  const bool cut = cls == 0 && bridge->cut_rec(s) >= 0;
  // [U6 orig] plan 124: the amulet 0x4C stays with its holder (0x1B26F / 0x1B59D refuse it, their results are not looked at)
  const bool stays = !cut && bridge->drop_stays(s, l.accepts && !l.support, l.req.x, l.req.y, l.req.z);
  if (!cut && !stays) bridge->cmd_drop_begin(s, l.owner, l.qty);
  if (stays) {
    // (the flight alone)
  } else if (!adjacent && obj_manager->is_breakable(s)) { // [U6 orig] 0x30DA1, table ds:1C12
    game->get_sound_manager()->playSfx(NUVIE_SFX_BROKEN_GLASS); // 0x30E4A before the message
    if (cls != 0) {
      // [U6 orig] plan 109 §513 3a-1: 0x30E4A's 0x1B8B8 over the owner's tree (30B6A.c 143), not the chosen stack
      if (cls == 4) u6_remove_units(obj_manager, s, l.qty);
      else l.owner->u6_subtract_units(s->obj_n, (uint16)(((uint16)s->quality << 8) | (l.qty & 0xFF)));
      bridge->cmd_drop_end(U6OL_DROP_BREAK_STACK, s, NULL, NULL, l.req.x, l.req.y, l.req.z);
    } else if (cut) {
      bridge->cut_delete(s);
    } else if (s->obj_n == OBJ_U6_DRAGON_EGG || s->obj_n == OBJ_U6_MIRROR) {
      s->frame_n = (s->obj_n == OBJ_U6_DRAGON_EGG) ? 1 : 2;
      obj_manager->moveto_map(s, l.req);
      s->set_ok_to_take(true, true);
      bridge->cmd_drop_end(U6OL_DROP_BREAK_FRAME, s, s, NULL, l.req.x, l.req.y, l.req.z);
    } else {
      // [U6 orig] 0x1AC65: the children go back to s's parent (not stacked, their own contents kept)
      Obj *parent = s->get_container_obj();
      Actor *holder = s->get_actor_holding_obj();
      while (s->container && s->container->start()) {
        Obj *c = (Obj *)s->container->start()->data;
        if (parent)
          obj_manager->moveto_container(c, parent, false);
        else if (holder)
          holder->inventory_add_object(c, NULL, false);
        else
          break;
      }
      obj_manager->unlink_from_engine(s);
      delete_obj(s);
      bridge->cmd_drop_end(U6OL_DROP_BREAK_DELETE, s, NULL, NULL, l.req.x, l.req.y, l.req.z);
    }
    scroll->display_string("\nIt broke!\n");
  } else if (cut) {
    if (l.accepts && !l.support)
      bridge->cut_into(s, 8, NULL, l.first, true);
    else
      bridge->cut_mark_ok(s);
  } else if (l.accepts && !l.support) { // [U6 orig] 0x30E5E: into the first record at the asked square
    // [U6 orig] plan 109 §513 3a-1: class 2 as gold - a new part (0x30EB1's 0x1B701, the chosen record's quality), then
    // 0x1B8B8 over the owner's tree (30B6A.c 124), not units taken from the chosen stack
    Obj *part = cls == 4 ? u6_new_gold(l.qty) : cls != 0 ? u6_copy_units(obj_manager, s, l.qty) : s;
    // (R2b-2c-5 B2: a map container's stack landing in its own container merges there - add_and_stack deletes s: its type and
    // quality read first)
    const uint16 s_n = s->obj_n;
    const uint8 s_q = s->quality;
    if (part == s && l.holder && l.holder != l.owner && !l.holder->is_in_party() && s->is_in_inventory())
      l.holder->inventory_remove_obj(s, false); // plan 109 §513 3a-2: as above (0x1B59D moves the record)
    obj_manager->moveto_container(part, l.first, cls != 0);
    // (nuvie keeps a stackable's quality in qty's high byte for the save; a merge added the target's word, an unmerged
    // part has only its count - its quality is put back there)
    if (cls == 2 && obj_manager->is_stackable(part) && (part->qty >> 8) == 0 && part->quality != 0)
      part->qty = (uint16)((part->quality << 8) | (part->qty & 0xFF));
    part->set_ok_to_take(true, true);
    if (cls == 4) // [U6 orig] 0x30F50 after 0x30EB1: over the owner's subtree (section 205)
      l.owner->u6_subtract_gold(l.qty);
    else if (cls != 0)
      l.owner->u6_subtract_units(s_n, (uint16)(((uint16)s_q << 8) | (l.qty & 0xFF)));
    bridge->cmd_drop_end(cls != 0 ? U6OL_DROP_CONT_STACK : U6OL_DROP_CONT_OBJ, s, part, l.first, l.req.x, l.req.y, l.req.z);
  } else if (cls != 0) { // [U6 orig] 0x30F05: a new frame-0 record (0x1A867 marks it temporary)
    Obj *n = obj_manager->copy_obj(s);
    n->set_noloc();
    n->qty = l.qty;
    n->frame_n = 0;
    n->status = OBJ_STATUS_TEMPORARY | OBJ_STATUS_OK_TO_TAKE; // on the map, unlit
    if (cls == 4) { // [U6 orig] 0x30F50: over the owner's subtree (section 205)
      n->quality = (uint8)(n->qty >> 8);
      l.owner->u6_subtract_gold(l.qty);
    } else { // [U6 orig] plan 109 §513 3a-1: 0x30F50's 0x1B8B8 over the owner's tree (30B6A.c 104), the floor record keeps s's quality
      l.owner->u6_subtract_units(s->obj_n, (uint16)(((uint16)s->quality << 8) | (l.qty & 0xFF)));
      if (obj_manager->is_stackable(n) && n->quality != 0) // (0x134C's word: quality << 8 | count - nuvie's save reads qty's high byte)
        n->qty = (uint16)((n->quality << 8) | (n->qty & 0xFF));
    }
    n->x = l.req.x;
    n->y = l.req.y;
    n->z = l.req.z;
    obj_manager->add_obj(n, OBJ_ADD_TOP);
    bridge->cmd_drop_end(U6OL_DROP_MAP_STACK, s, n, NULL, l.req.x, l.req.y, l.req.z);
  } else { // [U6 orig] 0x30F57: relocated
    // [U6 orig] plan 109 §513 3a-2: from an NPC (E70D's) only the record moves (0x1B26F): no unready code on the NPC - the
    // ring's 0x1E937 is the member's (below)
    if (l.holder && l.holder != l.owner && !l.holder->is_in_party() && s->is_in_inventory())
      l.holder->inventory_remove_obj(s, false);
    obj_manager->moveto_map(s, l.req);
    s->set_ok_to_take(true, true);
    bridge->cmd_drop_end(U6OL_DROP_MAP_OBJ, s, s, NULL, l.req.x, l.req.y, l.req.z);
  }
  U6UseCode::unready_fx_obj = NULL; // (F-fade-c2a: the ring's flag was 0x1E937's at the target, 0x30CC6)
  if (game_type_u6())
    bridge->spell_effects(0, "drop"); // [U6 orig] plan 124: 0x30F6C 0x18F86
  if (!l.asked)
    u6_move_end_033a(); // [U6 orig] plan 124: 0x30F71, 033A = 0 - an open bag stays open
  view_manager->update();
  view_manager->u6_cache_count_shown(); // [U6 orig] plan 109 §513 C1a: 0x30F7A 0x1E272(E709) counts the shown root
  view_manager->u6_e70f_clear(); // (2b: 0x1E27E, unconditional - 0x30F76)
  if (view_manager->u6_latent_1df45_hang(true, "drop"))
    return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3c: that 0x1E272's 0x1DF45 hangs at the window's first glyph cell (the latent state;
            // only the inventory view is modelled - 0x1DF45 also draws over other panels but 0x91: recorded)
  view_manager->u6_status_number(true); // [U6 orig] 0x30F7A: 0x1E272 after the landing (plan 109i-39b2)
  view_manager->u6_e70f_after_status(); // (its 0x1DF45's grid - 07CE corrected on any panel)
  if (getenv("U6_SELFTEST")) // tools/compare/u6_drop_selftest.lua: the animated landing happens after the hook
    fprintf(stderr, "SELFTEST drop landed at %d,%d,%d (from %d,%d) user_paused %d\n", l.req.x, l.req.y, l.req.z,
            l.from.x, l.from.y, (int)game->user_paused());
}

bool Event::pushFrom(Obj *obj) {
  // [U6 orig] plan 109i-42 §220m: 0x3151B refuses B6B3 == E709 (the inventory root - here a shown container) first
  if (game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && obj
      && U6ObjListBridge::get()->obj_record(obj) == u6_inv_root) {
    scroll->display_string("nothing\n");
    endAction(true);
    return false;
  }
  if (u6_move_inv_start(obj))
    return true;
  scroll->display_string(obj_manager->look_obj(obj));
  push_obj = obj;
  if (game->get_game_type() == NUVIE_GAME_MD)
    get_target("\nWhere? ");
  else
    get_target("\nTo ");
  return true;
}

/* Select object to move. */
bool Event::pushFrom(sint16 rel_x, sint16 rel_y) {
  MapCoord from = player->get_actor()->get_location();
  MapCoord target = MapCoord(from.x + rel_x, from.y + rel_y, from.z);
  return pushFrom(target);
}

/* Select object to move. */
bool Event::pushFrom(MapCoord target) {
  ActorManager *actor_manager = game->get_actor_manager();
  Script *script = game->get_script();
  MapCoord from = player->get_actor()->get_location();

  if (game->user_paused())
    return (false);

  map_window->set_show_use_cursor(false);
  if (from.x != target.x || from.y != target.y) {
    push_obj = u6_pick_ignored(target.x, target.y, from.z, obj_manager->get_obj(target.x, target.y, from.z));
  }
  push_actor = u6_pick_man(target.x, target.y, from.z, actor_manager->get_actor(target.x, target.y, from.z));
  // [U6 orig] plan 109i-42 §220l: Move 0x3151B with no record picked (B6B3 0xFFFF; 0x15747 picks none on an unseen square)
  // prints "%s\n" (ds:1D6D) with "nothing" (ds:0DE6 -> ds:1420) - no period
  const char *u6_nothing = (game->get_game_type() == NUVIE_GAME_U6 && map_window->get_interface() == INTERFACE_NORMAL)
                           ? "nothing\n" : "nothing.\n";
  if (u6_pick_is_black(target.x, target.y, push_obj)) {
    scroll->display_string(u6_nothing);
    endAction(true);
    return false;
  }
  if (push_obj && game->get_game_type() != NUVIE_GAME_U6
      && (obj_manager->get_obj_weight(push_obj, OBJ_WEIGHT_EXCLUDE_CONTAINER_ITEMS) == 0))
    push_obj = NULL; // nuvie: immovable objects count as "nothing." (U6 handles weight 0 below)

  // [U6 orig] plan 109i-42 §220m: 0x3151B refuses B6B3 == E709 - the record whose inventory the panel last drew (an
  // actor - 0x2B8E1 picks it before the square's objects - or a shown container) - with "nothing\n", before its name
  if (game->get_game_type() == NUVIE_GAME_U6 && map_window->get_interface() == INTERFACE_NORMAL && !game->is_new_style()) {
    bool actor_pick = push_actor && push_actor->is_visible();
    if ((actor_pick && push_actor->get_actor_num() == u6_inv_root)
        || (!actor_pick && push_obj && U6ObjListBridge::get()->obj_record(push_obj) == u6_inv_root)) {
      scroll->display_string(u6_nothing);
      endAction(true);
      return false;
    }
  }
  if (push_actor && push_actor->is_visible()) {
    scroll->display_string(actor_text_name(push_actor)); // [U6 orig] 0x3154C: 0x1D15C's name (plan 109i-42 §157)
    push_obj = NULL;
  } else if (push_obj) {
    scroll->display_string(game->get_game_type() == NUVIE_GAME_U6 ? u6_name(push_obj) : std::string(obj_manager->look_obj(push_obj)));
    push_actor = NULL;
  } else {
    scroll->display_string(u6_nothing);
    endAction(true);
    return false;
  }

  if (game->get_game_type() == NUVIE_GAME_U6 && map_window->get_interface() == INTERFACE_NORMAL) {
    // [U6 orig] cmd_move = ours 0x3151B (key 'M' = command 0x87, executed at 0x14293; 0x23E67 is the
    // [U6 orig] Telekinesis spell 0x15 and stays in Lua). Map record branch, in this order (plan 28 13.5/13.7):
    // [U6 orig]  name + "\n"; the record must be adjacent to the leader (|dx|,|dy| <= 1 against ds:2C56/2C58,
    // [U6 orig]  no wrap) else "\nOut of range!\n"; the leader turns towards it (0x146A9 -> 0x263D4);
    // [U6 orig]  "To " + direction (pushTo). The 'nothing' case of 0x31523 (selected record == the displayed
    // [U6 orig]  inventory root ds:E709) is not ported.
    scroll->display_string("\n");
    MapCoord c = u6_centre_loc(); // [U6 orig] 0x31587..0x315AB: against the centre (plan 109i-41a-2)
    if (abs((int)target.x - (int)c.x) > 1 || abs((int)target.y - (int)c.y) > 1) {
      scroll->display_string("\nOut of range!\n");
      endAction(true);
      return true;
    }
    u6_face_cursor(); // [U6 orig] 0x315C1-0x315E7: 0x146A9(B6A5, B6A3) -> 0x263D4 (plan 102b)
    // [U6 orig] the "To " reference is the selected record's own square (0x31623-0x31640 from ds:6828[B6B3]), not the
    // pressed one (a large object's other square): mousecenter for the pointer, as select_target for the click (plan 40)
    MapCoord ref = push_actor ? push_actor->get_location() : MapCoord(push_obj->x, push_obj->y, push_obj->z);
    const int focus = u6_prompt_was_hidden || u6_enter_pick || u6_digit_pick ? 0 : u6_cmd_focus2 ? 2 : 1; // ds:0492 after the pick
    const bool cell = u6_prompt_cell;
    u6_prompt_cell = false;
    get_direction(MapCoord(ref.x, ref.y), "To ");
    // [U6 orig] PB-4b-5c-5b-13: 04BE 0 and 0497 0: 0492 0 at the next draw (0x12ABE-0x12AD4) or key (0x165C1-0x165D6); else it stays
    if (u6_0497 == 0 || focus == 0)
      u6_mdir = 0;
    else if (cell) // (PB-4b-5c-5b-18)
      u6_mdir_begin(focus, u6_prompt_cx, u6_prompt_cy);
    if (focus != 0 && (u6_0497 != 0 ? !cell : focus == 2) && getenv("U6_OBJLIST_TRACE")) // (2 with 0497 0: 0x16125(0) writes B6B3, read again by the Move; no cell: a drag)
      fprintf(stderr, "U6OBJLIST stop: an ordinary Move's direction read with 0492 %d, 0497 %d (PB-4b-5c-5b-13, recorded)\n", focus, u6_0497);
    return true;
  }

  if (from.distance(target) > 1 && !script->call_is_ranged_select(MOVE)
      && map_window->get_interface() == INTERFACE_NORMAL) {
    scroll->display_string("\n\nOut of range!\n");
    endAction(true);
  } else if (map_window->get_interface() != INTERFACE_NORMAL
      && ((push_obj && !map_window->can_get_obj(player->get_actor(), push_obj))
          || (push_actor && !can_get_to_actor(push_actor, target.x, target.y)))) {
    scroll->display_string("\n\nCan't reach it\n");
    endAction(true);
  } else {
    get_direction(MapCoord(target.x, target.y), "\nTo ");
  }
  return true;
}

bool Event::actor_exists(Actor *a) {
  if (a->get_z() > 5 || a->get_actor_num() == 0
      || ((a->is_temp() || a->get_strength() == 0) && a->get_x() == 0 && a->get_y() == 0
          && a->get_z() == 0) // temp actor that has been cleaned up or invalid normal npc
    /*|| strcmp(a->get_name(true), "Nothing") == 0*/) { // This last one probably isn't needed anymore
    scroll->display_string("\nnpc is invalid or at invalid location");
    return false;
  }
  return true;
}

/* Send input to active alt-code. */
/* [U6 orig] plan 109 §513 C3-1b: 0x1E45A (down) / 0x1E48E (up) - the window 0xB6BE first; down while 07CE + 4 < E6F6,
 * up while 07CE > 3: 07CE += / -= 4, 0x1DF45 (the inventory; over the stats panel; not on the party list), then 0xB6D0;
 * refused, 0xB6BE stays the current window (1E45A.c / 1E48E.c) */
/* [U6 orig] plan 109 §513 W6-1b-1a: the BIOS keeps Alt + keypad digits as one character until Alt goes up (39C2C
 * returns it); nuvie decodes them in GUI::HandleEvent - the KEYDOWN Alt + digit consumed, Alt's KEYUP clears and goes on.
 * Classic U6 only; not while a nuvie modal / the Look wait (PortraitView's lock: its own decoder, W2 / W6-1a) holds the
 * input - MsgScroll's lock while it reads is a game read. */
/* [U6 orig] plan 109 §513 W6-2: DOS's keyboard driver hands the BIOS one CP437 byte per key, a dead key's composition
 * (û 0x96, ò 0x95) or a key that types é (0x82) alike. SDL 2.0.20 gives the base key's KEYDOWN and the composed character
 * as SDL_TEXTINPUT (X11 SDL_x11events.c 1041-1046; Windows WM_CHAR 966-990; Cocoa insertText 60-69; an IBus commit
 * without the KEYDOWN, SDL_ibus.c 128). A text of one code point in CP437 0x80..0xFF is that byte (-1 otherwise). */
static const uint16 u6_cp437_high[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

static int u6_cp437_byte(const char *t) {
  const unsigned char *s = (const unsigned char *) t;
  uint32 cp; int n;
  if (s[0] < 0x80) return -1;
  else if ((s[0] & 0xE0) == 0xC0) { cp = s[0] & 0x1F; n = 1; }
  else if ((s[0] & 0xF0) == 0xE0) { cp = s[0] & 0x0F; n = 2; }
  else return -1; // (CP437's characters are all in the BMP: no 4-byte form)
  for (int i = 1; i <= n; i++) {
    if ((s[i] & 0xC0) != 0x80) return -1;
    cp = (cp << 6) | (s[i] & 0x3F);
  }
  if (cp < (n == 1 ? 0x80u : 0x800u)) return -1; // an overlong form is no character
  if (s[n + 1] != 0) return -1; // one character only
  for (int b = 0; b < 128; b++)
    if (u6_cp437_high[b] == cp) return 0x80 + b;
  return -1;
}

/* W6-2: the key's own text decides (the first TEXTINPUT before the next key event; TEXTEDITING / other events skipped);
 * not queued yet -> one more pump (Windows' cut-off, SDL_windowsevents.c 1506-1518) */
const char *Event::u6_key_text() {
  static char text[32];
  for (int pass = 0; pass < 2; pass++) {
    static SDL_Event q[256]; // (more queued non-key events before the text: the key acts, then the byte - recorded)
    const int n = SDL_PeepEvents(q, 256, SDL_PEEKEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT);
    for (int i = 0; i < n; i++) {
      if (q[i].type == SDL_KEYDOWN || q[i].type == SDL_KEYUP)
        return NULL;
      if (q[i].type == SDL_TEXTINPUT) {
        memcpy(text, q[i].text.text, sizeof(text));
        text[sizeof(text) - 1] = '\0';
        return text;
      }
    }
    if (pass == 0)
      SDL_PumpEvents();
  }
  return NULL;
}

bool Event::u6_key_has_high_text() {
  const char *t = u6_key_text();
  return t && u6_cp437_byte(t) >= 0;
}

/* [U6 orig] plan 109 §513 W6-1a-2b-2: the BIOS ASCII of a key - the layout's character, as the DOS keyboard driver gives it:
 * the key's own TEXTINPUT when it is one printable ASCII character; the keypad's * / + - by their keys; else (no text:
 * text input off, an IME) the unshifted key's own code (recorded); -1 none */
int Event::u6_key_ascii(const SDL_Event *ev, bool shifted_fallback) {
  const SDL_Keycode sym = ev->key.keysym.sym;
  if (ev->key.keysym.mod & KMOD_CTRL)
    return -1; // (Ctrl + a key: a control code or an extended key in the BIOS - none of the printable ones)
  if (sym == SDLK_KP_MULTIPLY) return '*';
  if (sym == SDLK_KP_DIVIDE) return '/';
  if (sym == SDLK_KP_PLUS) return '+';
  if (sym == SDLK_KP_MINUS) return '-';
  const char *t = u6_key_text();
  if (t)
    return t[0] >= 0x20 && t[0] <= 0x7E && t[1] == '\0' ? t[0] : -1;
  if (ev->key.keysym.mod & KMOD_SHIFT) {
    if (shifted_fallback) {
      if (sym == SDLK_8) return '*';
      if (sym == SDLK_EQUALS) return '+';
      if (sym == SDLK_BACKQUOTE) return '~';
    }
  } else if (sym >= 0x20 && sym <= 0x7E)
    return (int) sym;
  return -1;
}

bool Event::u6_instrument_read() {
  if (!game_type_u6() || !game->is_orig_style() || mode != KEYINPUT_MODE || last_mode != USE_MODE || !usecode
      || callback_target != static_cast<CallBack *>(static_cast<U6UseCode *>(usecode)) || !callback_user_data)
    return false;
  const uint16 n = reinterpret_cast<const Obj *>(callback_user_data)->obj_n;
  return n == OBJ_U6_PANPIPES || n == OBJ_U6_HARPSICHORD || n == OBJ_U6_HARP || n == OBJ_U6_LUTE || n == OBJ_U6_XYLOPHONE;
}

// [U6 orig] 0x32A08-0x32A1A: a digit plays and reads again; a returned exit is spent.
void Event::u6_instrument_return(SDL_Keycode key) {
  input.key = key;
  if (!message(CB_DATA_READY, (char *) &input)) {
    callback_target = 0;
    endAction(); // KEYINPUT -> USE_MODE
    if (mode == USE_MODE)
      endAction(true);
  }
}

void Event::u6_use_read_combat(InventoryView *iv) {
  const int member = iv->get_party_member_num();
  if (member > 0 && member < game->get_party()->get_party_size())
    iv->simulate_CB_callback();
}

// [U6 orig] 0x16DE9-0x16F4C: ordinary panel keys (DS:098B = 0). Tab keeps its existing path.
bool Event::u6_use_read_panel_key(const SDL_Event *event) {
  const SDL_Keysym &key = event->key.keysym;
  const SDL_Keycode sym = key.sym;
  View *panel = view_manager->u6_logical_view();
  if (sym == SDLK_TAB || !panel || panel->Status() != WIDGET_VISIBLE
      || (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE)))
    return false;

  const bool fn = sym >= SDLK_F1 && sym <= SDLK_F10;
  if (fn && ((key.mod & KMOD_SHIFT) || (sym == SDLK_F10 && panel == view_manager->get_party_view())))
    return false;
  const int fkey = fn ? sym - SDLK_F1 : -1;
  int ch = fn ? -1 : u6_key_ascii(event);
  if (ch < 0 && (key.mod & KMOD_SHIFT)) {
    if (sym == SDLK_8)
      ch = '*';
    else if (sym == SDLK_EQUALS)
      ch = '+';
    else if (sym == SDLK_BACKQUOTE)
      ch = '~';
  }
  const int code = u6_spell_panel_action(ch, fkey);
  if (!code)
    return false;
  if (code < 0) { // [U6 orig] 0x16E31-0x16E52: inventory combat hit always keeps reading.
    u6_use_read_combat(view_manager->get_inventory_view());
    return true;
  }
  if (code == 0x90 || code == 0x92)
    u6_pick_rec = fkey;
  return u6_raw_panel((uint16) code, NULL, true);
}

bool Event::u6_scroll_read_key(const SDL_Keysym &key, char ascii) {
  if (!u6_use_read_printable(key, ascii) && keybinder->handle_always_available_keys(keybinder->get_ActionType(key)))
    return true;
  const bool well = scroll->u6_fountain_question();
  if (!well && !(u6_peer_read && u6_cursor_active()) && key.sym == SDLK_TAB && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE)))
    return false;
  if (!u6_use_read_bios_key(key))
    return true;
  if (u6_peer_read && !well && u6_peer_key(key, ascii))
    return true;

  SDL_Event ev = {};
  ev.key.keysym = key;
  if (u6_use_read_panel_key(&ev))
    return true;
  return u6_scroll_read_return(well, (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE)) ? 0 : (uint8) ascii);
}

/* [U6 orig] plan 125: Peer's key 0x39C16 with the map focus the Cast's Enter left (0492 1; an icon's: 0, any key ends it): Space / ESC only 0492 = 0
 * (0x169F7), an arrow moves the cell and shows the map again with it (0x16ACA, 0x1297E(1) over the view), Enter, 'C' and a member's digit take their pick
 * and end it (0x16A16, 0x16D14), the others end it. true: the key is used up.
 * Plan 127: TAB (0x16979-0x169EB, 0x16D89-0x16DD6; 04BE 1) changes 0492 - 1: 2, the inventory of the selected member unless it shows; 2: 1; 0: 2 on the
 * inventory, else 1, the cell 5,5 - and shows the map again (0x1297E(1)). 0492 2: an arrow moves the panel's cell, Enter 0x1595D / 0x15747 */
bool Event::u6_peer_key(const SDL_Keysym &key, char ascii) {
  if (u6_cast_0492 < 0 || u6_cast_0492 > 2 || !u6_cursor_active())
    return false;
  InventoryView *iv = view_manager->get_inventory_view();
  View *v = view_manager->u6_logical_view();
  const bool panel = u6_cast_0492 == 2 && (v == (View *) iv || v == (View *) view_manager->get_actor_view());
  if ((key.sym == SDLK_ESCAPE && !(key.mod & KMOD_ALT)) // (the BIOS: Ctrl + ESC 011B too)
      || (key.sym == SDLK_SPACE && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))) {
    if (u6_cast_0492 == 0)
      return false;
    if (panel)
      u6_tk_panel_erase(v); // 0x16125(0)
    u6_peer_focus(0);
    return true;
  }
  if (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
    return false;
  if (key.sym == SDLK_TAB) {
    if (u6_cast_0492 == 0 && v != (View *) iv && v != (View *) view_manager->get_actor_view() && v != (View *) view_manager->get_party_view())
      return false; // (04C0 0x9E / 0xA1)
    map_window->set_overlay(NULL);
    if (u6_cast_0492 == 1 || (u6_cast_0492 == 0 && v == (View *) iv)) {
      if (u6_cast_0492 == 0)
        u6_seed_cell();
      u6_cast_0492 = 2;
      if (v != (View *) iv)
        u6_open_inv_panel(iv, player->u6_aboard() ? 0 : player->u6_selected_slot());
      u6_cast_panel_cursor((View *) iv);
    } else {
      if (u6_cast_0492 == 0)
        u6_seed_cell();
      else if (panel)
        u6_tk_panel_erase(v);
      u6_cast_0492 = 1;
    }
    u6_peer_focus(u6_cast_0492);
    if (U6ObjListBridge::get()->active())
      map_window->u6_effect_screen(1);
    return true;
  }
  const sint8 d = u6_key_direction(key);
  if (u6_cast_0492 != 1) {
    if (d >= 0) {
      if (!panel) {
        u6_b6d9 = d; // (0x164EC; 0x80 is returned)
        return false;
      }
      sint16 dx, dy;
      u6_dir_step(d, dx, dy);
      u6_tk_panel_move(v, dx, dy, d);
      u6_peer_focus(2);
      return true;
    }
    if (panel && (key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER))
      return u6_peer_panel_enter() == 0;
    return false;
  }
  if (d >= 0) {
    sint16 dx, dy;
    u6_dir_step(d, dx, dy);
    if (!u6_cell_known)
      u6_store_cell(5, 5);
    u6_b6d9 = d;
    const int cx = u6_sdir_cx, cy = u6_sdir_cy;
    u6_spell_step_cell(dx, dy, false);
    if (cx != u6_sdir_cx || cy != u6_sdir_cy) { // (a refused step draws nothing)
      map_window->set_overlay(NULL);
      u6_place_cell();
      map_window->set_show_cursor(true);
      if (U6ObjListBridge::get()->active())
        map_window->u6_effect_screen(1); // 0x1297E(1)
    }
    return true;
  }
  const int kept = u6_0497; // (04BE 1: 0x16A20 leaves it)
  u6_eye_focus = 1;
  if (u6_eye_focus_key(key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER ? 13 : (uint8) ascii))
    u6_cast_0492 = 0;
  u6_eye_focus = 0;
  u6_0497 = kept;
  return false;
}

// plan 127: 0492 = focus, the cursors nuvie shows for it
/* [U6 orig] plan 128: a read of 0x17099 / 0x16399 ends - ds:0492 stays 1 after a press on the map (0x15747) or a direction key (0x16B38), the cross at
 * its cell; Enter (0x16A3A), a digit (0x16D31) and the Esc before the last (0x165D6) left 0. The Move's "To " (04BE 0, 0497 0) loses it at the next draw */
void Event::u6_leave_cross() {
  const bool noted = u6_cross_noted;
  u6_cross_noted = false;
  map_window->u6_cross = false;
  if (!game_type_u6() || game->is_new_style())
    return;
  map_window->u6_cross_cx = map_window->u6_cross_cy = 5;
  if (noted) {
    map_window->u6_cross_cx = u6_noted_cx;
    map_window->u6_cross_cy = u6_noted_cy;
  } else if (map_window->get_show_cursor())
    map_window->u6_cursor_cell(map_window->u6_cross_cx, map_window->u6_cross_cy);
  const bool shown = map_window->get_show_cursor() || (map_window->get_show_use_cursor() && last_mode != PUSH_MODE);
  map_window->u6_cross = shown && !input.select_from_inventory && !u6_enter_pick && !u6_digit_pick && (mode == ATTACK_MODE ? noted : !u6_prompt_was_hidden); // (Attack's Enter comes without a press)
}

void Event::u6_peer_focus(sint8 focus) {
  u6_cast_0492 = focus;
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  View *v = view_manager->get_current_view();
  if (focus == 1)
    u6_place_cell();
  map_window->set_show_cursor(focus == 1);
  if (iv)
    iv->set_show_cursor(focus == 2 && v == (View *) iv);
  if (av)
    av->set_show_cursor(focus == 2 && v == (View *) av);
}

/* [U6 orig] plan 127: 0x16A61-0x16AB3 with 04BE 1 - 0x16125(2), 0x1595D / 0x158F7: a button's code is done by 0x17099, which reads on; without a
 * code 0x15747's pick at the pixel ends the read (1), nothing there: read on (0) */
int Event::u6_peer_panel_enter() {
  InventoryView *iv = view_manager->get_inventory_view();
  View *v = view_manager->u6_logical_view();
  int c, r;
  iv->u6_cursor_0499(c, r);
  u6_panel_pixel(true);
  if (r >= 3 || v != (View *) iv) {
    const int code = u6_spell_panel_action(-1, -1, c);
    if (code > 0) {
      if (code == 0x90 || code == 0x92)
        u6_pick_rec = -1;
      u6_raw_panel((uint16) code, NULL, true);
      return 0;
    }
    if (code < 0)
      iv->simulate_CB_callback();
  }
  int rec, px, py;
  const bool hit = u6_panel_obj_hit(u6_cursor_px, u6_cursor_py, rec, px, py);
  u6_pick_dark = 0;
  u6_set_pick(-1, -1);
  u6_pick_rec = rec;
  if (hit) {
    u6_pick_x = px;
    u6_pick_y = py;
  }
  return hit || (r < 3 && !U6ObjListBridge::get()->active()); // (without the model no record is known: a cell ends the read all the same)
}

// [U6 orig] plan 127: the read's end keeps 0492; the Cast's common end does 0x14306's 0x16125(0) on the panel it then has (as u6_eye_end)
void Event::u6_peer_end() {
  if (mode == CAST_MODE && u6_cursor_active() && u6_cast_0492 >= 0 && u6_cast_0492 <= 2) {
    u6_cmd_focus2 = u6_cmd_sdir_retained = u6_cast_0492 == 2;
    if (view_manager->get_inventory_view())
      view_manager->get_inventory_view()->set_show_cursor(false);
    if (view_manager->get_actor_view())
      view_manager->get_actor_view()->set_show_cursor(false);
  }
}

bool Event::u6_scroll_read_return(bool well, uint16 code) {
  if (well)
    return scroll->u6_fountain_answer(code);

  // [U6 orig] 0x35738-0x3573D: the Codex discards the returned word and resumes the ending.
  scroll->set_input_mode(false);
  return true;
}

/* W6-2: the composed byte goes where a completed Alt code goes: the GUI decoder's reader (u6_raw_char), the Look wait
 * (PortraitView 262-268: its own codes, else the frame ends); another nuvie modal drops it (recorded) */
bool Event::u6_text_char(const SDL_Event *ev, GUI_Widget *locked) {
  const int c = u6_cp437_byte(ev->text.text);
  if (c < 0)
    return false;
  if (u6_alt_text_owned) { // Windows' own Alt + keypad character, after this decoder had the digits
    u6_alt_text_owned = false;
    return true;
  }
  char str[12];
  snprintf(str, sizeof(str), "%d", c);
  clear_alt_code();
  PortraitView *pv = view_manager->get_portrait_view();
  if (pv && locked == (GUI_Widget *) pv && pv->get_waiting()) {
    if (!u6_look_raw((uint16) c))
      pv->u6_end_frame();
    return true;
  }
  const bool scroll_reads = locked == (GUI_Widget *) scroll && (scroll->is_input_open() || scroll->get_page_break());
  if (locked && !scroll_reads)
    return true;
  if (getenv("U6_SCROLL_TRACE"))
    fprintf(stderr, "U6RAWTEXT %d\n", c); // (test only)
  u6_raw_char((uint16) c, str);
  return true;
}

static bool u6_alt_number_key(const SDL_Keysym &key) {
  const SDL_Keycode k = key.sym;
  return (key.mod & KMOD_ALT) && ((k >= SDLK_0 && k <= SDLK_9) || (k >= SDLK_KP_1 && k <= SDLK_KP_0));
}

bool Event::u6_gui_alt_key(const SDL_Event *ev, GUI_Widget *locked) {
  if (!game_type_u6())
    return false;
  if (ev->type == SDL_TEXTINPUT)
    return u6_text_char(ev, locked);
  if (ev->type == SDL_KEYDOWN) {
    const SDL_Keycode k0 = ev->key.keysym.sym;
    const bool alt0 = k0 == SDLK_LALT || k0 == SDLK_RALT;
    if (!alt0) {
      u6_alt_text_owned = u6_alt_number_key(ev->key.keysym);
      if (!u6_alt_text_owned && u6_key_has_high_text())
        return true; // [U6 orig] W6-2: the key's byte is its composed character (the TEXTINPUT next), not the key
    }
  }
  if (ev->type == SDL_KEYUP) {
    if (ev->key.keysym.sym == SDLK_LALT || ev->key.keysym.sym == SDLK_RALT) {
      clear_alt_code();
      // W6-2: Windows puts its own Alt + keypad character after the release; no such text next -> nothing is owned
      if (u6_alt_text_owned)
        u6_alt_text_owned = u6_key_has_high_text();
    }
    return false;
  }
  if (ev->type != SDL_KEYDOWN)
    return false;
  // a page break waits on 0x17099 too (MsgScroll locks itself for it, set_page_break)
  const bool scroll_reads = locked == (GUI_Widget *) scroll && (scroll->is_input_open() || scroll->get_page_break());
  if (locked && !scroll_reads)
    return false;
  const SDL_Keycode k = ev->key.keysym.sym;
  // [U6 orig] Alt alone is no BIOS key (39C2C): it does not end a page break
  if ((k == SDLK_LALT || k == SDLK_RALT) && scroll_reads && scroll->get_page_break())
    return true;
  if (!(ev->key.keysym.mod & KMOD_ALT))
    return false;
  char d = 0;
  if (k >= SDLK_0 && k <= SDLK_9) d = (char)('0' + (k - SDLK_0));
  else if (k >= SDLK_KP_1 && k <= SDLK_KP_9) d = (char)('1' + (k - SDLK_KP_1));
  else if (k == SDLK_KP_0) d = '0';
  if (!d)
    return false;
  // [U6 orig] 0x39C2C: only the complete character reaches 0x23EB2. Keep Windows text ownership separate.
  const bool tk = u6_tk_alt_ready();
  if (!tk)
    u6_tk_drop_alt();
  else if (!alt_code_len)
    u6_tk_alt_partial = true;
  if (alt_code_len < 3) alt_code_str[alt_code_len++] = d;
  alt_code_str[alt_code_len] = '\0';
  if (alt_code_len == 3) {
    char str[4]; memcpy(str, alt_code_str, 4);
    clear_alt_code();
    u6_raw_char((uint16)strtol(str, NULL, 10), str);
  }
  return true;
}

/* [U6 orig] plan 109 §513 W6-1b-6b-2b-4: 0xA9 in a Use helper's one-key 0x17099 read - it returns 2CC5 (0x17359), not a
 * digit / 'Y' / a wait's own key: the instrument 0x329EA ends playing (ds:3117 & 2 is 0 for every command code), the
 * fountain 0x3452B declines ("\n"), the vortex cube 0x3563C's key wait ends; then the latch left unless 2CC5 is 0x82 /
 * 0x89 / 0xAA. nuvie drops a raw code in a key redirect / a yes-no read and sends 0xA9 past a key wait (u6_raw_panel) */
bool Event::u6_raw_a9_key_reader() {
  if (!game_type_u6())
    return false;
  CommandBar *cb = game->get_command_bar();
  const sint8 pa = cb ? cb->get_selected_action() : -1;
  const int c = pa < 0 ? 0xFF : 0x81 + pa;
  const bool latch = c != 0x82 && c != 0x89 && c != 0xAA;
  // [U6 orig] W6-1b-6b-4a: in a talk the 0x17099 readers are its '*' wait (0x17A13 case 0x2A / 0x201EB case 203: ends on
  // any code), the automatic break (0x1753A: space / CR / ESC / 0x8F only), ASKC (the list, upper-cased: 20AD3.c 194-200)
  // and INPUTNUM (digits: 2F69:0205); the line editor 0x1737A is not one - 0xA9 is dropped there, no latch. 2CC5 ends the
  // '*' wait (the latch left - the talk's next read or, after the talk, the loop's "what?"); the others refuse 2CC5 and
  // then the latch's 0x8E (read on: the latch used). nuvie sent 0xA9 on to u6_raw_panel / u6_raw_repeat in a talk
  if (game->get_converse() && game->get_converse()->running()) {
    if (scroll->get_page_break()) {
      if (scroll->u6_break_is_explicit()) {
        if (latch)
          u6_latch_pending = true; // (first: the text the break releases may reach the next '*' at once)
        scroll->u6_end_page_break();
      }
      return true;
    }
    if (scroll->is_input_open() && !scroll->u6_line_input() && scroll->u6_permit()) {
      for (const char *p = scroll->u6_permit(); *p; p++) {
        uint8 u = (uint8)*p;
        if (u >= 'a' && u <= 'z') u -= 0x20;
        if (u == c || (latch && u == 0x8E))
          DEBUG(0, LEVEL_WARNING, "plan 109 W6-1b-6b-4a: a talk list read takes 0x%02X (%s) - not modelled, a named stop\n", u, scroll->u6_permit());
      }
    }
    return true;
  }
  // [U6 orig] W6-1b-6b-3: the Look's spell list (302F7.c 141-175: 04C0 0xA1, 0x17099) - 2CC5 is not 0x8E: "%s" ds:1DBF + 7
  // (".\n"), 04B3 = 0, 033A = 1, 04C0 back (SpellView::close_look -> u6_spellbook_look_end); then the latch left
  if (looking_at_spellbook && view_manager->get_spell_view() && view_manager->get_current_view() == (View *) view_manager->get_spell_view()) {
    scroll->display_string(".\n");
    view_manager->get_spell_view()->close_look();
    if (latch)
      u6_latch_pending = true;
    return true;
  }
  U6UseCode *uc = static_cast<U6UseCode *>(usecode);
  if (mode == KEYINPUT_MODE && usecode && callback_target == static_cast<CallBack *>(uc) && callback_user_data) {
    const uint16 n = ((Obj *) callback_user_data)->obj_n;
    if (n == OBJ_U6_PANPIPES || n == OBJ_U6_HARPSICHORD || n == OBJ_U6_HARP || n == OBJ_U6_LUTE || n == OBJ_U6_XYLOPHONE) {
      input.type = EVENTINPUT_KEY; // (a key that is not a digit: play_instrument leaves the mode; the key is not passed on)
      input.key = SDLK_UNKNOWN;
      input.action_key_type = OTHER_KEY;
      if (!message(CB_DATA_READY, (char *) &input)) {
        callback_target = 0;
        endAction(); // (KEYINPUT -> USE_MODE)
        if (mode == USE_MODE)
          endAction(true); // (0x329EA returns: the Use command ends - nuvie waited for the passed-on key)
      }
      if (latch)
        u6_latch_pending = true;
      return true;
    }
    return false;
  }
  if (scroll->is_input_open() && usecode && scroll->u6_input_target() == static_cast<CallBack *>(uc) && scroll->u6_input_user_data()
      && ((Obj *) scroll->u6_input_user_data())->obj_n == OBJ_U6_FOUNTAIN && scroll->u6_permit() && !strcmp(scroll->u6_permit(), "yn")) {
    scroll->cancel_input_request(); // (no callback: no echo, no "\n" of nuvie's answer path)
    scroll->set_input_mode(false);
    uc->u6_fountain_decline();
    if (latch)
      u6_latch_pending = true;
    return true;
  }
  if (scroll->u6_key_wait_on()) { // (a verified 0x17099 key wait: any code ends it)
    scroll->set_input_mode(false);
    if (latch)
      u6_latch_pending = true;
    return true;
  }
  return false;
}

/* [U6 orig] plan 109 §513 W6-1b-1a: the character by its reader. The line editor 0x1737A takes 0x20..0x7E only; the
 * spell letters / the key redirections (KEYINPUT) take none (W6-1a-2: the Cast icon's list); a 0x17099 read handles its
 * own codes in place and reads on (0x1736F), ends an any-key wait, and finds no high code in a list of allowed keys (Y / N,
 * ASKC, INPUTNUM: it reads on); a talk's page break (0xCB WAIT) ends; nothing else in a talk; otherwise as before
 * (alt_code: 149 / 150, the W6-1a raw codes, nuvie's codes). */
void Event::u6_raw_char(uint16 c, const char *str) {
  const bool talk = game->get_converse() && game->get_converse()->running();
  if (!talk && u6_rest_guard_live() && !game->user_paused() && !view_manager->gumps_are_active()) {
    if (!u6_raw_panel(c, NULL, true))
      u6_rest_guard_return(c);
    return;
  }
  if (map_window->u6_wizard_eye_active() && u6_cursor_active()) { // (PB-4b-5c-5b-17)
    u6_eye_raw(c);
    return;
  }
  if (c == 0xA9 && u6_raw_a9_key_reader())
    return;
  // [U6 orig] plan 109 §513 W6-1b-5a: the Cast icon's list reads 0x17099 (0x25A6A) - its page buttons act there; the other
  // panel codes 0x17099 would handle there too are W6-1a-2's (not yet); the typed spell letters drop them all (0x16399)
  // [U6 orig] W6-1c-2: 0x80 in the spell letters / the Cast list is the direction key of B6D9 there (0x16399 / 0x19D6)
  if (mode == KEYINPUT_MODE && c == 0x80 && !scroll->u6_line_input()) {
    u6_raw_direction_key();
    return;
  }
  if (mode == KEYINPUT_MODE && u6_cast_icon && callback_target == (CallBack *) magic && magic && magic->u6_choosing_spell()
      && !scroll->u6_line_input()) {
    if (u6_cast_foreign) {
      u6_cast_foreign_code(c);
      return;
    }
    if (c >= 0xA2 && c <= 0xA5)
      u6_raw_spell_page(c);
    else
      u6_cast_list_raw(c); // W6-1a-2a
    return;
  }
  if (scroll->u6_line_input() || mode == KEYINPUT_MODE)
    return;
  if (u6_tk_alt_ready()) {
    if (c == 0x80 && u6_tk_raw_direction())
      return;
    if (c == 0xA9 && u6_tk_raw_repeat())
      return;
    if (((c >= 0x90 && c <= 0x96) || c == 0x99 || c == 0x9A || c == 0x9F || c == 0xA0 || (c >= 0xA2 && c <= 0xA8)) && u6_tk_raw_panel(c))
      return;
    // [U6 orig] 0x170BF, 0x17359: return without a pick.
    if (((c >= 0x81 && c <= 0x8F) || c == 0x97 || c == 0x98 || (c >= 0x9B && c <= 0x9E)
         || c == 0xA1 || (c >= 0xAA && c <= 0xFF)) && u6_tk_return(-1))
      return;
    if (u6_tk_focus == 2)
      u6_tk_panel_fallback();
  }
  if (u6_mdir > 0 && mode == INPUT_MODE && last_mode == PUSH_MODE) { // (PB-4b-5c-5b-12: Move's direction read)
    if (u6_mdir == 2 && ((c >= 0x90 && c <= 0x96) || c == 0x99 || c == 0x9A || c == 0x9F)) {
      u6_mdir_panel_code(c);
      return;
    }
    if (c == 0x91) // (0x17134)
      u6_mdir = 0;
  }
  if (u6_raw_panel(c)) {
    if ((c == 0x95 || c == 0x96 || c == 0x9F || c == 0xA0 || c == 0xA7 || c == 0xA8) && u6_focus2())
      u6_panel_pixel(); // [U6 orig] 0x17200: 0x16125(1)
    return;
  }
  if (scroll->is_input_open()) {
    if (!scroll->u6_fountain_answer(c) && scroll->u6_any_key_wait())
      scroll->set_input_mode(false);
    return;
  }
  if (scroll->get_page_break()) {
    scroll->u6_end_page_break();
    return;
  }
  if (talk)
    return;
  alt_code(str);
}

/* [U6 orig] plan 109 §513 W6-1b-1a: 0x17099's codes 0x90..0xA9 (table cs:0x170D5) are handled inside the read, then
 * 0x13A67 (u6_panel_refresh) and the read goes on. Done: 149 / 150, 0x91, 0x93 / 0x94, 0x99 / 0x9A, 0xA6; the others
 * (0x90 0x92 0x9F 0xA0 0xA2..0xA5 0xA7..0xA9: W6-1b-2..6) are taken with no effect yet. With the portrait panel shown
 * (04C0 0x9E: a talk / a Look) a 033A writer makes 0x13A67 run 0x2F969 again - W6-1b-1b; no effect yet. */
bool Event::u6_raw_panel(uint16 c, int *tk_member, bool use_key_read) {
  if (c < 0x90 || c > 0xA9 || c == 0x97 || c == 0x98 || (c >= 0x9B && c <= 0x9E) || c == 0xA1)
    return false;
  // (04C0's view: a finished Look leaves its panel shown with 04C0 restored - the codes act again)
  const bool portrait = view_manager->u6_logical_view() == (View *) view_manager->get_portrait_view();
  switch (c) {
    case 0x95:
    case 0x96:
      u6_raw_page(c == 0x96);
      if (!tk_member && !use_key_read)
        return true;
      if (tk_member && u6_tk_focus == 2)
        u6_cast_panel_cursor(view_manager->u6_logical_view()); // [U6 orig] 0x17200 before 0x17364
      break;
    case 0x91:
      if (portrait) return true; // (W6-1b-1b)
      if (tk_member) { // [U6 orig] 0x17134, 0x171B7: hide without a pick, keep the map cell.
        u6_tk_focus = 0;
        u6_prompt_hide_cursor();
        u6_spell_hidden = true;
        view_manager->u6_set_logical(view_manager->get_party_view());
        *tk_member = 0;
        view_manager->u6_oob_clear("0x171BD"); // 04B3 = 0 (the refresh's setter runs only for another member)
        view_manager->u6_set_033a();
        break;
      }
      if (use_key_read) { // [U6 orig] 0x17134: clear selection while the same reader owns input.
        const bool prompt_hidden = u6_prompt_no_cursor;
        u6_prompt_hide_cursor();
        u6_prompt_no_cursor = prompt_hidden;
      }
      u6_raw_party_view();
      break;
    case 0x93:
    case 0x94:
      if (portrait) return true; // (W6-1b-1b)
      view_manager->get_party_view()->u6_raw_scroll(c == 0x93 ? -1 : 1); // 0x1718D / 0x17193: byte 07CC -/+ 1
      view_manager->u6_set_033a();
      break;
    case 0x99:
    case 0x9A:
      if (portrait) return true; // (W6-1b-1b)
      u6_raw_member(c == 0x99 ? 1 : -1, tk_member);
      break;
    case 0x90: // 0x1713C: 04C0 = 0x90 (the stats)
    case 0x92: // 0x17154: 04C0 = 0x92 (the inventory)
      if (portrait) return true; // (inside the Look wait: W6-1b-2a')
      if (!u6_raw_view(c == 0x90 ? (View *) view_manager->get_actor_view() : (View *) view_manager->get_inventory_view(), tk_member))
        return true; // (W6-1b-2b: no effect, no refresh)
      break;
    case 0x9F: // 0x171AF: up from the shown root
    case 0xA0: // 0x171DE: E709 = B6B3
      if (tk_member && c == 0x9F && !view_manager->get_inventory_view()->get_inventory_widget()->get_container()) {
        // [U6 orig] 4b-3n2: E709 < 0x100 -> 0x171B7 (04C0 = 0x91, 04B3 = 0, 033A), 0x17364 - not 0x17134's 0492 = 0, not 0x17200
        if (u6_tk_focus == 2 && input.select_from_inventory)
          u6_release_inv_focus(); // (0492 2 kept on the party list: no inventory selection there)
        view_manager->u6_set_logical(view_manager->get_party_view());
        *tk_member = 0;
        view_manager->u6_oob_clear("0x171BD");
        view_manager->u6_set_033a();
        break;
      }
      if (tk_member) { // [U6 orig] 4b-3n1: typed in the read (0x1595D gives no 9F / A0 with 04BE 1) - 0x171E4, 0x17200, 0x17364
        const int rec = c == 0xA0 ? (sint16) u6_pick_rec : u6_up_record();
        if (!u6_tk_own_root(rec, *tk_member) || !u6_raw_root(rec)) {
          if (getenv("U6_OBJLIST_TRACE")) // (another actor's root: the key / mouse guards test the member's actor - a later step)
            fprintf(stderr, "U6OBJLIST stop: Telekinesis %02X root %d: not modelled\n", c, rec);
          return true;
        }
        if (u6_tk_focus == 2)
          u6_cast_panel_cursor(view_manager->u6_logical_view()); // 0x17200: 0x16125(1)
        break;
      }
      if (c == 0x9F)
        u6_raw_up();
      else
        u6_raw_root((sint16) u6_pick_rec);
      break;
    case 0xA7: // 0x171F4: Ready 0x1E69B(B6B3)
    case 0xA8: // 0x171FB: Unready 0x1E988(B6B3)
      if (tk_member) { // [U6 orig] 4b-3n3: typed in the read - 0x17200 and 0x17364 after it, refused ("Can't be readied!") or not
        Obj *o = u6_raw_ready_obj(c == 0xA7);
        if (!o) { // (W6-1b-4b: the record's own odd route in 0x1E69B / 0x1E988 - nothing changed)
          if (getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST stop: Telekinesis %02X B6B3 %d: not modelled\n", c, (int) (sint16) u6_pick_rec);
          return true;
        }
        if (c == 0xA7)
          u6_ready(o);
        else
          u6_unready(o);
        if (u6_tk_focus == 2)
          u6_cast_panel_cursor(view_manager->u6_logical_view());
        break;
      }
      u6_raw_ready(c == 0xA7);
      break;
    case 0xA2: // W6-1b-5a: the spell list's circle / page buttons (0x1720B / 0x17299 / 0x17303 / 0x1724F) while it shows
    case 0xA3:
    case 0xA4:
    case 0xA5:
      if (tk_member) {
        // [U6 orig] 4b-3o1: typed in the read - EBB1 / EBAD..EBB0, then 0x21833 over 04C0's panel whatever it is (counts: roster[04B3]'s
        // reagents), 0xB6D0 the current window at its end; 0492, 04C0, 04B3, the pick and 033A stay, no 0x17200. 0x17056's cursor move
        // needs 0496 (0x1603C, the list's arrow keys): 0 here. Then 0x17364: a pending 033A redraws the panel over the page
        SpellView *sv = view_manager->get_spell_view(); // (u6_tk_raw_panel: classic, a target)
        if (c == 0xA2 || c == 0xA5)
          sv->u6_circle_key(c == 0xA5);
        else
          sv->u6_page_key(c == 0xA4, false);
        view_manager->u6_spell_page_over(sv, game->get_party()->get_actor((uint8) *tk_member));
        view_manager->u6_spell_cursor_low = u6_tk_focus == 2; // [U6 orig] 4b-3o2: no 0x16125 here - the page covers the cursor
        break;
      }
      u6_raw_spell_page(c);
      return true; // (0x1735E: no 033A of their own)
    case 0xA9: // 0x17109: the right-click command ds:2CC5 (W6-1b-6a-1)
      u6_raw_repeat();
      return true;
    case 0xA6: // 0x1735E: nothing, 033A not set
      break;
    default:
      return true;
  }
  if (tk_member) {
    u6_handled_panel_refresh(view_manager->u6_logical_view(), u6_tk_focus == 2, *tk_member);
    return true;
  }
  u6_handled_panel_refresh(NULL, true, -1, use_key_read);
  if (use_key_read && u6_peer_read && u6_cursor_active()) { // [U6 orig] plan 127: 0x17134 (0x91) 0492 = 0; else the refresh's 0x16125(1), 0492 as it is
    if (u6_cast_0492 == 2 && c != 0x91)
      u6_cast_panel_cursor(view_manager->u6_logical_view());
    u6_peer_focus(c == 0x91 ? 0 : u6_cast_0492);
  }
  if (c == 0x90 && !use_key_read)
    u6_idle_stats_cursor();
  return true;
}

// [U6 orig] 0x17364 -> 0x13A67: take pending DS:033A for handled codes, including clamped
// member steps and paging in the well question, instrument redirects and Codex wait.
// Their refresh emits zero scroll bytes and leaves the reader's lock, callback and redirect active.
void Event::u6_handled_panel_refresh(View *tk_panel, bool draw_cursor, int member, bool use_key_read) {
  const bool tracked = member >= 0;
  if (use_key_read || tk_panel || u6_sdir_inv_active() || u6_dir_read() || map_window->u6_wizard_eye_active()) { // (PB-4b-5c-5b-11: Move's and the Use reads too; 5b-17)
    if (!tracked)
      view_manager->u6_view_state_sync();
    if (U6ObjListBridge::get()->take_033a())
      view_manager->u6_set_033a();
  }
  const bool redraw = tk_panel && view_manager->u6_033a_pending();
  if (redraw) {
    const sint8 solo = player->u6_solo_member(); // 0x13A79: 04B3 before the redraw
    if (solo >= 0 && solo < game->get_party()->get_party_size())
      member = solo;
    if (member >= 0 && member != tk_panel->get_party_member_num())
      tk_panel->set_party_member((uint8) member);
  }
  view_manager->u6_panel_refresh();
  if (tracked && draw_cursor) {
    if (u6_tk_focus != 2 || !u6_tk_panel_ready() || view_manager->get_current_view() != tk_panel || !magic->u6_tk_current())
      return;
    InventoryView *iv = view_manager->get_inventory_view();
    if (tk_panel == iv && !input.select_from_inventory) { // 0x16E95 / 0x16F3A: stats or party to inventory
      iv->set_show_cursor(true);
      iv->grab_focus();
      input.select_from_inventory = true;
    }
  }
  if (redraw && draw_cursor)
    u6_cast_panel_cursor(tk_panel); // 0x13ADB: 0x16125(1)
}

/* [U6 orig] plan 109 §513 W6-1b-3a: 0x171E4 - E709 = rec, 07CE = 0 (byte_3E01E), 0x1E272(E709) (0x1DA30, 0x1DF45), 0x16125(1);
 * 04C0 / 04B3 / E70D / 033A untouched. The list shows rec's own children; 0x1DF45's weight line follows E709's place words
 * to the holding actor (1DF45.c 80-81). nuvie: the inventory widget's actor = that actor, its container = rec's object (the
 * view's member and E70D kept). A map record or no record (a place word read as a parent, record 0xFFFF): W6-1b-3b - no
 * effect yet (traced). false: no effect. */
bool Event::u6_raw_root(int rec, bool reset_row) {
  InventoryView *iv = view_manager->get_inventory_view();
  InventoryWidget *w = iv ? iv->get_inventory_widget() : NULL;
  if (!w)
    return false;
  Actor *holder = NULL;
  Obj *cont = NULL;
  if (rec >= 0 && rec < 0x100) {
    holder = game->get_actor_manager()->get_actor((uint8) rec);
  } else if (rec >= 0x100) {
    cont = U6ObjListBridge::get()->record_obj(rec);
    Obj *top = cont;
    while (top && top->get_engine_loc() == OBJ_LOC_CONT)
      top = (Obj *) top->parent;
    if (top && (top->get_engine_loc() == OBJ_LOC_INV || top->get_engine_loc() == OBJ_LOC_READIED))
      holder = top->get_actor_holding_obj();
  }
  if (!holder) {
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6RAWPANEL E709 %d not under an actor (W6-1b-3b)\n", rec); // (test only)
    return false;
  }
  w->u6_set_root(holder, cont); // (one 0x1DA30 for the new root: a container root keeps E6F4 / the slots)
  if (reset_row)
    w->u6_set_row(0);
  u6_note_inventory_root(true);
  view_manager->u6_cache_fill_shown();
  w->Redraw();
  view_manager->u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x171ED 0x1E272 clears the cells (the capture: the redraw's end)
  if (view_manager->u6_latent_1df45_hang(true, "raw"))
    return true; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3h: in the latent state that 0x1DF45 hangs at the new list's first glyph cell (inventory view only)
  view_manager->u6_redraw_1df45_ungated();
  return true;
}

/* [U6 orig] plan 109 §513 W6-1b-4a: 0x171F4 / 0x171FB - Ready / Unready of B6B3 as it stands (no test that it is under
 * roster[04B3] or E709): a record an actor holds (in its inventory / a bag in it / readied) - not readied for 0xA7, readied
 * for 0xA8 - goes through u6_ready / u6_unready (roster[04B3]'s strength and effects, the holder's slots). Anything else (a
 * map record, an actor record, -1, the other readied state): W6-1b-4b - no effect yet, traced. */
Obj *Event::u6_raw_ready_obj(bool ready) {
  const sint16 rec = (sint16) u6_pick_rec;
  Obj *o = rec >= 0x100 ? U6ObjListBridge::get()->record_obj(rec) : NULL;
  Actor *h = o ? o->get_actor_holding_obj() : NULL;
  if (!o || !h || (ready ? o->is_readied() : !o->is_readied())) {
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6RAWPANEL %s B6B3 %d (W6-1b-4b)\n", ready ? "ready" : "unready", (int) rec); // (test only)
    return NULL;
  }
  return o;
}

bool Event::u6_raw_ready(bool ready) {
  Obj *o = u6_raw_ready_obj(ready);
  if (!o)
    return false;
  return ready ? u6_ready(o) : u6_unready(o);
}

/* [U6 orig] plan 109 §513 W6-1b-6a-1: 0x17109 returns ds:2CC5 to the reader (0x17099's default) - 0x82 Cast / 0x89 Rest
 * / 0xAA as they are, any other with the latch ds:0578 = 1 (the next 0x17099 returns 0x8E at once, 0x170A1, no 0x16399).
 * In the command loop: no command (0xFF) -> "what?"; Cast / Rest -> that command; a command that reads no target (Combat)
 * or is refused -> the latch's 0x8E at the next read: "what?" (CommandBar::try_selected_action_a9's end). A command that
 * reads a target takes the latched 0x8E with the stale B6B3 / B6AF / B6B1 - W6-1b-6a-2; a prompt / the Look wait / a talk's
 * read gets 2CC5 itself - W6-1b-6b: no effect yet (traced). */
void Event::u6_raw_repeat() {
  CommandBar *cb = game->get_command_bar();
  if (cb && mode == INPUT_MODE && !input.get_text
      && (u6_drop_location_prompt() || (last_mode == PUSH_MODE && (push_obj || push_actor) && !u6_inv_asking_qty))) {
    // [U6 orig] W6-1b-6b-2a: 0xA9 in a command's second read - it gets 2CC5 (0x17359): Drop's Location takes B6AF / B6B1
    // whatever the code (30B6A.c 50), a map Move's To: not 0x80 -> "nowhere." (3151B.c 54), an inventory Move's target:
    // not 0x8E -> "nobody." (146-150); then the latch left set unless 2CC5 is 0x82 / 0x89 / 0xAA
    const sint8 pa = cb->get_selected_action();
    const int c = pa < 0 ? 0xFF : 0x81 + pa;
    if (u6_drop_location_prompt())
      u6_drop_location_raw();
    else if (!u6_inv_move)
      u6_mdir_nowhere(false);
    else {
      const bool inv = input.select_from_inventory;
      endAction(); // (INPUT -> PUSH_MODE)
      if (inv)
        u6_release_inv_focus();
      u6_move_inv_target(NULL, NULL, NULL);
    }
    if (c != 0x82 && c != 0x89 && c != 0xAA)
      u6_latch_pending = true;
    return;
  }
  if (cb && mode == INPUT_MODE && last_mode == USE_MODE && usecode
      && ((usecode->is_script_running() && usecode->get_running_script()->get_state() == NUVIE_SCRIPT_GET_DIRECTION)
          || (callback_target == static_cast<CallBack *>(static_cast<U6UseCode *>(usecode)) && callback_user_data
              && (((Obj *) callback_user_data)->obj_n == OBJ_U6_SHOVEL || ((Obj *) callback_user_data)->obj_n == OBJ_U6_PICK)))) {
    // [U6 orig] W6-1b-6b-2b-3: the telescope 0x35127 (the Lua script's "Direction-") / shovel / pick 0x34656 direction read gets
    // 2CC5, not 0x80 -> "nowhere." (35127.c / 34656.c 61-62): nuvie's cancel there (the script resumed with nil / the
    // callback's USE_EVENT_INPUT_CANCEL); then the latch left unless 2CC5 is 0x82 / 0x89 / 0xAA
    const sint8 pa = cb->get_selected_action();
    const int c = pa < 0 ? 0xFF : 0x81 + pa;
    const bool inv = input.select_from_inventory;
    cancelAction();
    if (inv)
      u6_release_inv_focus();
    if (c != 0x82 && c != 0x89 && c != 0xAA)
      u6_latch_pending = true;
    return;
  }
  if (cb && mode == INPUT_MODE && (last_mode == CAST_MODE || last_mode == SPELL_MODE) && magic && magic->is_waiting_for_direction()) {
    // [U6 orig] PB-4b-5c-5b-4: a spell's direction read (0x24031 / 0x2542D) gets 2CC5, not 0x80 -> "nowhere"; the latch as above
    const sint8 pa = cb->get_selected_action();
    const int c = pa < 0 ? 0xFF : 0x81 + pa;
    u6_spell_dir_return();
    if (c != 0x82 && c != 0x89 && c != 0xAA)
      u6_latch_pending = true;
    return;
  }
  if (cb && mode == INPUT_MODE && u6_use_target_prompt()) {
    const uint16 un = ((Obj *) callback_user_data)->obj_n;
    if (un == OBJ_U6_KEY || un == OBJ_U6_LOCK_PICK) {
      // [U6 orig] W6-1b-6b-2b-1: the key / lockpick's "On " (0x3241E): the read gets 2CC5, not 0x8E -> 0x32648 "%s\n"
      // "nothing" (IDA 0x3246F-0x32656), the helper's cancel as for any returned key; then the latch left unless 2CC5 is
      // 0x82 / 0x89 / 0xAA. An inventory focus in that read: its GUI focus released after the end (endAction hides it only)
      const sint8 pa = cb->get_selected_action();
      const int c = pa < 0 ? 0xFF : 0x81 + pa;
      const bool inv = input.select_from_inventory;
      cancelAction();
      if (inv)
        u6_release_inv_focus();
      if (c != 0x82 && c != 0x89 && c != 0xAA)
        u6_latch_pending = true;
      return;
    }
    // [U6 orig] W6-1b-6b-2b-2: the potion (0x32EC2) / orb (0x34E19) read gets 2CC5 and does not look at it - the helper goes on
    // with B6B3 / B6AF / B6B1 as they are (no 0x16399 on this path); the cancel carries them (u6_use_stale)
    const sint8 pa = cb->get_selected_action();
    const int c = pa < 0 ? 0xFF : 0x81 + pa;
    const bool inv = input.select_from_inventory;
    u6_use_stale = true;
    cancelAction();
    u6_use_stale = false;
    if (inv)
      u6_release_inv_focus();
    if (c != 0x82 && c != 0x89 && c != 0xAA)
      u6_latch_pending = true;
    return;
  }
  if (cb && ((mode == INPUT_MODE && u6_first_prompt() && !u6_drop_location_prompt()) || mode == ATTACK_MODE)) {
    // [U6 orig] W6-1b-6b-1: 0xA9 inside a command's own target read (0x14251 for 0x83..0x88, 0x2DB5F / 0x2DB8F): the read
    // gets 2CC5 (0x17359), not 0x8E - the command's "what?" (0x142BB / 0x2DBA5); 0x17109 left ds:0578 = 1 unless 2CC5 is
    // 0x82 / 0x89 / 0xAA: the loop's next read is 0x8E (13C64.c 45-51: "what?")
    const sint8 pa = cb->get_selected_action();
    const int c = pa < 0 ? 0xFF : 0x81 + pa;
    if (c != 0x82 && c != 0x89 && c != 0xAA)
      u6_latch_pending = true;
    cancelAction();
    return;
  }
  if (!cb || (mode != MOVE_MODE && mode != EQUIP_MODE)) {
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6RAWPANEL a9 mode %d (W6-1b-6b)\n", (int) mode); // (test only)
    return;
  }
  const sint8 a = cb->get_selected_action();
  const bool idle_party = u6_idle_party();
  u6_latch_focused = mode == EQUIP_MODE && !idle_party; // keep 0xA9's old party handling
  u6_latch_focus_kind = idle_party ? 3 : !u6_latch_focused ? 0 : cursor_mode ? 1 : input.select_from_inventory ? 2 : 0;
  u6_latch_cx = u6_cell_known ? u6_sdir_cx : 5; // (the command's start forgets the cell)
  u6_latch_cy = u6_cell_known ? u6_sdir_cy : 5;
  if (u6_latch_focus_kind == 1) { // (W6-1b-6a-2c-3b-1: 0493 / 0494 - the command start recentres the cursor)
    map_window->u6_cursor_cell(u6_latch_cx, u6_latch_cy);
  }
  if (a < 0) {
    u6_raw_code(0xFF); // (2CC5 = 0xFF: in no table - "what?", the focus cleared)
    u6_latch_pending = true; // [U6 orig] W6-1b-6b-1: 0x17109 compares 0x82 / 0x89 / 0xAA only - 0xFF leaves 0578 = 1 too
    return;
  }
  if (a == 1 || a == 8) { // 0x82 Cast / 0x89 Rest: returned with no latch
    u6_raw_code((uint16)(0x81 + a));
    return;
  }
  if (a == 9) { // Combat reads no target: the latch's 0x8E at the next read - "what?" and 0492 = 0 (13C64.c 45-50)
    const bool focused = mode == EQUIP_MODE;
    cb->try_selected_action_a9();
    if (focused) { // (newAction went to MOVE_MODE directly: the inventory focus cleared here, as u6_focus_clear does)
      InventoryView *iv = view_manager->get_inventory_view();
      iv->set_show_cursor(false);
      if (gui->get_focused_widget() == iv)
        iv->release_focus();
      ActorView *av = view_manager->get_actor_view();
      if (av) av->set_show_cursor(false);
      input.select_from_inventory = false;
      map_window->set_show_cursor(false);
      cursor_mode = false;
    }
    return;
  }
  if (a == 0) { // [U6 orig] W6-1b-6a-2d-1: Attack 0x2DA99's own first read (0x2DB5F) takes the latch's 0x8E
    cb->try_selected_action_a9(); // ("Attack-": ATTACK_MODE, not an input mode; a refusal back in MOVE_MODE: the latch's "what?")
    if (mode != ATTACK_MODE)
      return;
    const sint16 b = (sint16) u6_pick_rec;
    U6ObjListBridge *ob = U6ObjListBridge::get();
    if (b >= 0 && ob->active() && b < U6ObjList::N && (ob->model().flags[b] & 0x18)) {
      cancelAction(); // (0x2DB72-0x2DBA5: a contained record -> "what?"; 04A7 = B6B3, the cost - Event::cancelAction)
      return;
    }
    u6_attack_latched = true;
    attack();
    u6_attack_latched = false;
    return;
  }
  if (a >= 2 && a <= 7) { // [U6 orig] W6-1b-6a-2a / 2b / 2c-1..4: Talk / Look / Get / Drop / Move / Use - the loop's read (0x14251) takes the latch's 0x8E
    // [U6 orig] PB-4b-5c-5b-12: Move keeps 04C0 0x90 under the stats focus (a map record; a contained one and the other commands: the inventory shown, recorded)
    U6ObjListBridge *ob = U6ObjListBridge::get();
    const sint16 b = (sint16) u6_pick_rec;
    u6_latch_keep_stats = a == 6 && u6_latch_focus_kind == 2 && view_manager->get_current_view() == (View *) view_manager->get_actor_view()
                          && b >= 0 && b != u6_inv_root && ob->active() && b < U6ObjList::N && !(ob->model().flags[b] & 0x18);
    cb->try_selected_action_a9(); // ("Talk-" / "Look-" / "Get-" / "Drop-" / "Move-" / "Use-"; a refused start: the latch's "what?")
    u6_latch_keep_stats = false;
    if (mode == INPUT_MODE && (last_mode == TALK_MODE || last_mode == LOOK_MODE || last_mode == GET_MODE || last_mode == DROP_MODE
        || last_mode == PUSH_MODE || last_mode == USE_MODE))
      u6_latch_complete();
    return;
  }
  if (getenv("U6_SCROLL_TRACE"))
    fprintf(stderr, "U6RAWPANEL a9 command %d (W6-1b-6a-2b..d)\n", (int) a); // (test only)
}

/* [U6 orig] plan 109 §513 W6-1b-6a-2a: the latch's 0x8E (0x170A1-0x170B1) ends a command's target read with no 0x16399 /
 * 0x15747 - its handler takes B6B3 / B6AF / B6B1 as they are. Talk 0x1EBEC(1, B6B3, 2C54): 0..0xFF is that actor (no
 * visibility test), a record above is its object (the shrine / the statues talk, anything else "nothing!"), FFFF
 * "nothing!". The pick words are not written here (select_target / select_actor would). */
void Event::u6_latch_complete() {
  const sint16 b6b3 = (sint16) u6_pick_rec;
  if (last_mode == TALK_MODE) {
    // (input.select_from_inventory kept: the latched read leaves 0492 as it was - with the inventory focus the command's
    // common end commits the cursor cell, endAction's u6_cmd_focus2)
    if (b6b3 >= 0 && b6b3 <= 0xFF) {
      input.type = EVENTINPUT_MAPCOORD;
      input.u6_map_pick = false;
      input.actor = game->get_actor_manager()->get_actor((uint8) b6b3);
      input.obj = NULL;
      if (input.actor)
        input.set_loc(input.actor->get_location());
    } else {
      input.type = EVENTINPUT_OBJECT;
      input.obj = b6b3 >= 0x100 ? U6ObjListBridge::get()->command_obj(b6b3) : NULL;
      input.actor = NULL;
      if (b6b3 >= 0x100 && !input.obj && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST latch Talk: record %d has no object (recorded)\n", (int) b6b3);
    }
    endAction(); // (mode = prev_mode)
    doAction();
    return;
  }
  if (last_mode == USE_MODE) {
    // [U6 orig] W6-1b-6a-2c-4: 0x35809 with the words as they are - 14-23 the 'U' transform (FFFF with B6AF set and not
    // aboard: the 0x2FFA9(-1) alias square), FFFF -> "nothing"; a record / actor: the ported Use with B6AF / B6B1 as the
    // range's square (no visibility gate, every record named)
    endAction(); // (mode = USE_MODE)
    u6_pick_command('U');
    const sint16 b = (sint16) u6_pick_rec;
    U6ObjListBridge *ob = U6ObjListBridge::get();
    Obj *o = (ob->active() && b >= 0x100 && b < U6ObjList::N) ? ob->command_obj(b) : NULL;
    Actor *ra = (b >= 0 && b < 0x100) ? game->get_actor_manager()->get_actor((uint8) b) : NULL;
    if (b < 0 || (!o && !ra)) {
      if (b >= 0 && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: latched Use's record %d has no object (W6-1b-6a-2c-4, recorded)\n", (int) b);
      scroll->display_string("nothing\n");
      endAction(true);
      return;
    }
    const MapCoord sq((uint16) u6_pick_x, (uint16) u6_pick_y, player->get_actor()->get_z());
    U6ObjListBridge::CallOwner uowner(ob);
    const bool uwas_active = ob->active();
    u6_use_latched = true;
    if (o)
      use(o, &sq);
    else
      use(ra, sq.x, sq.y);
    u6_use_latched = false;
    if (!uowner.same() || (uwas_active && !ob->active()))
      return;
    // (as doAction's USE branch after the use: a handler's second read opens its prompt - an ordinary read, the latch spent)
    ScriptThread *us = usecode ? usecode->get_running_script() : NULL;
    if (us != NULL) {
      switch (us->get_state()) {
        case NUVIE_SCRIPT_GET_DIRECTION : get_direction(""); break;
        case NUVIE_SCRIPT_GET_OBJ : get_target(""); break;
      }
    }
    if (mode == USE_MODE && (us == NULL || us->is_running() == false))
      endAction(true);
    return;
  }
  if (last_mode == PUSH_MODE) {
    // [U6 orig] W6-1b-6a-2c-3: 0x3151B with B6B3 as it is: FFFF or E709 -> "nothing"; the name (29-32); a map record (35..):
    // the range from B6AF / B6B1 to the centre, the turn, "To " from the record's own square (6828[B6B3]) and the direction
    // read (the latch is spent: an ordinary read); a contained record: the inventory Move (0x1E8B6 guard, roster[04B3])
    const sint16 b = (sint16) u6_pick_rec;
    U6ObjListBridge *ob = U6ObjListBridge::get();
    const bool live = ob->active() && b >= 0 && b < U6ObjList::N;
    if (b < 0 || b == u6_inv_root || !live) {
      scroll->display_string("nothing\n");
      endAction(); // (INPUT -> PUSH_MODE)
      endAction(true);
      return;
    }
    if ((ob->model().flags[b] & 0x18) == 0) {
      Actor *ra = b < 0x100 ? game->get_actor_manager()->get_actor((uint8) b) : NULL;
      Obj *ro = b >= 0x100 ? ob->command_obj(b) : NULL;
      endAction(); // (mode = PUSH_MODE)
      if (!ra && !ro) {
        if (getenv("U6_OBJLIST_TRACE"))
          fprintf(stderr, "U6OBJLIST stop: latched Move's map record %d has no object (W6-1b-6a-2c-3, recorded)\n", (int) b);
        scroll->display_string("nothing\n");
        endAction(true);
        return;
      }
      scroll->display_string(ra ? actor_text_name(ra) : u6_name(ro));
      scroll->display_string("\n");
      const MapCoord c = u6_centre_loc(); // (2C56 / 2C58: 3151B.c 36-37)
      if (abs(u6_pick_x - (int) c.x) > 1 || abs(u6_pick_y - (int) c.y) > 1) {
        scroll->display_string("\nOut of range!\n");
        endAction(true);
        return;
      }
      u6_face_cursor();
      map_window->set_show_use_cursor(false);
      push_obj = ro;
      push_actor = ra;
      const MapCoord ref = ra ? ra->get_location() : MapCoord(ro->x, ro->y, ro->z);
      get_direction(MapCoord(ref.x, ref.y), "To ");
      if (u6_latch_focused && (u6_latch_focus_kind == 1 || u6_latch_focus_kind == 2) && mode == INPUT_MODE)
        u6_mdir_begin(u6_latch_focus_kind, u6_latch_cx, u6_latch_cy); // [U6 orig] W6-1b-6a-2c-3b-1 / 3b-2 (0493 / 0494 where the idle cursor was; 0492 2: for a later TAB)
      else if (u6_latch_focus_kind == 0 && mode == INPUT_MODE)
        u6_mdir = 0; // (PB-4b-5c-5b-13: 0492 0)
      return;
    }
    Obj *o = b >= 0x100 ? ob->command_obj(b) : NULL;
    InventoryView *miv = view_manager->get_inventory_view();
    const bool mshown = miv && view_manager->get_current_view() == (View *) miv;
    Actor *mh = o ? o->get_actor_holding_obj() : NULL;
    // [U6 orig] plan 109 §513 R2b-2c-5 M2: a record inside a map container goes on (3151B.c 35: the held branch), moved by roster[04B3]
    const bool mmapc = o && !mh && u6_drop_map_contained(o) && (view_manager->u6_oob >= 0 || u6_member_04b3() != NULL);
    if (!mmapc && (!o || !o->is_in_inventory() || !mh
        || (!mh->is_in_party() && !(mshown && miv->u6_e70d_shown() && view_manager->u6_e70d_actor() == mh)
            && !(view_manager->u6_oob >= 0 || u6_member_04b3() != NULL)))) { // (as u6_move_inv_start, R2b-2c-5 M1: the latched owner is roster[04B3])
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: latched Move of record %d outside the party's inventory (W6-1b-6a-2c-3, recorded)\n", (int) b);
      scroll->display_string("nothing\n");
      endAction();
      endAction(true);
      return;
    }
    if (usecode->cannot_unready(o)) { // (as select_view_obj)
      endAction();
      scroll->display_string(u6_name(o)); // (0x1D15C: the name with ds:049D's plural, 30B6A.c 30 / 3151B.c 30)
      scroll->display_string("\n");
      u6_guard_1e8b6(o);
      view_manager->u6_cache_count_shown();
      view_manager->u6_e70f_1e272(); // [U6 orig] plan 109 §513 2b: that 0x1E272(E709) - the cells, 07CE corrected (no redraw: recorded)
      endAction(true);
      set_mode(MOVE_MODE);
      return;
    }
    input.type = EVENTINPUT_OBJECT;
    input.obj = o;
    input.actor = NULL;
    input.use_square_valid = false;
    u6_move_latch_next = true;
    endAction(); // (mode = PUSH_MODE)
    doAction(); // (move_in_inventory, pushFrom(obj) -> u6_move_inv_start)
    u6_move_latch_next = false;
    return;
  }
  if (last_mode == DROP_MODE) {
    // [U6 orig] W6-1b-6a-2c-2: 0x30B6A with B6B3 as it is (24-28): FFFF, A0AB & 0x18 = 0 or E709 -> "nothing", the end; a
    // contained record goes on as a picked one (the 0x1E8B6 guard as select_view_obj, then drop_select -> u6_drop_select);
    // B6AF / B6B1 are not written (no 0x15747 on this path) - the Location read's raw key uses them
    const sint16 b = (sint16) u6_pick_rec;
    U6ObjListBridge *ob = U6ObjListBridge::get();
    const bool live = ob->active() && b >= 0 && b < U6ObjList::N;
    Obj *o = (live && b >= 0x100) ? ob->command_obj(b) : NULL;
    if (b < 0 || !live || (ob->model().flags[b] & 0x18) == 0 || b == u6_inv_root) {
      scroll->display_string("nothing\n");
      endAction(); // (INPUT -> DROP_MODE)
      endAction(true);
      return;
    }
    InventoryView *div = view_manager->get_inventory_view();
    const bool dshown = div && view_manager->get_current_view() == (View *) div;
    Actor *dh = o ? o->get_actor_holding_obj() : NULL;
    // [U6 orig] plan 109 §513 R2b-2c-5 B1 / B2: a record inside a map container (any stack class) goes on, dropped by roster[04B3]
    const bool dmapc = o && !dh && u6_drop_map_contained(o) && (view_manager->u6_oob >= 0 || u6_member_04b3() != NULL);
    if (!dmapc && (!o || !o->is_in_inventory() || !dh
        || (!dh->is_in_party() && !(dshown && div->u6_e70d_shown() && view_manager->u6_e70d_actor() == dh)
            && !(view_manager->u6_oob >= 0 || u6_member_04b3() != NULL)))) {
      // (as u6_drop_select, R2b-2c-4 D2 / R2b-2c-5 G1: the latched owner is roster[04B3]; B1 / B2: a map container's record taken)
      // an actor record, or (roster[04B3] not resolved) one held outside the party: the original goes on -
      // nuvie's drop takes those not
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: latched Drop of record %d outside the party's inventory (W6-1b-6a-2c-2, recorded)\n", (int) b);
      scroll->display_string("nothing\n");
      endAction();
      endAction(true);
      return;
    }
    if (usecode->cannot_unready(o)) { // (as select_view_obj: the name, the guard's text, 0x1E272(E709))
      endAction(); // (mode = DROP_MODE)
      scroll->display_string(u6_name(o)); // (0x1D15C: the name with ds:049D's plural, 30B6A.c 30 / 3151B.c 30)
      scroll->display_string("\n");
      u6_guard_1e8b6(o);
      view_manager->u6_cache_count_shown();
      view_manager->u6_e70f_1e272(); // [U6 orig] plan 109 §513 2b: that 0x1E272(E709) - the cells, 07CE corrected (no redraw: recorded)
      endAction(true);
      set_mode(MOVE_MODE);
      return;
    }
    input.type = EVENTINPUT_OBJECT;
    input.obj = o;
    input.actor = NULL;
    input.use_square_valid = false;
    u6_drop_latch_next = true;
    endAction(); // (mode = DROP_MODE)
    doAction();
    u6_drop_latch_next = false;
    return;
  }
  if (last_mode == GET_MODE) {
    // [U6 orig] W6-1b-6a-2c-1: 0x30F85 with the words as they are - 18-23 the 'G' transform (FFFF with B6AF != -1: the
    // 0x2FFA9(-1) alias square), 25 FFFF or A0AB & 0x18 -> "nothing"; a record: its own get (B6AF / B6B1 for the range);
    // an actor (left by B6AF = -1): 0x2FED1 + 0x1D15C, then Out of range / Not possible (58)
    endAction(); // (mode = GET_MODE)
    u6_pick_command('G');
    const sint16 b = (sint16) u6_pick_rec;
    U6ObjListBridge *ob = U6ObjListBridge::get();
    const bool live = ob->active() && b >= 0 && b < U6ObjList::N;
    const MapCoord at((uint16) u6_pick_x, (uint16) u6_pick_y, player->get_actor()->get_z());
    if (b < 0 || (live && (ob->model().flags[b] & 0x18))) {
      scroll->display_string("nothing\n");
      u6_prompt();
    } else if (b >= 0x100) {
      Obj *o = ob->command_obj(b);
      if (!o && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: latched Get's record %d has no object (W6-1b-6a-2c-1, recorded)\n", (int) b);
      u6_get_rec(o, at);
      view_manager->update();
    } else {
      Actor *ra = game->get_actor_manager()->get_actor((uint8) b);
      u6_face_cursor();
      std::string pre;
      if (live) { // 0x2FED1: the count word, else the article of the record's tile
        const U6ObjList::Mem &mm = ob->model();
        int n = 0;
        if (U6Search::count_word(mm.objw[b], mm.flags[b], mm.qty[b], &n)) {
          char nb[16];
          snprintf(nb, sizeof(nb), "%d ", n);
          pre = nb;
          MsgScroll::u6_number(n);
        } else {
          static const char *art[4] = { "", "a ", "an ", "the " };
          pre = art[game->get_tile_manager()->u6_article(obj_manager->get_obj_tile_num(mm.objw[b] & 0x3FF) + (mm.objw[b] >> 10))];
        }
      }
      scroll->display_string(pre + (ra ? actor_text_name(ra) : std::string()));
      scroll->display_string("\n");
      int sx = 0, sy = 0;
      u6_selected_xy(&sx, &sy); // (6828[3533[2C54]])
      if (abs((int) u6_pick_x - sx) >= 2 || abs((int) u6_pick_y - sy) >= 2)
        scroll->display_string("\nOut of range!\n");
      else
        scroll->display_string("\nNot possible\n"); // (a damaging actor tile first, 30F85.c 45-47: not met by actor types - recorded)
      u6_prompt();
    }
    endAction();
    return;
  }
  if (last_mode == LOOK_MODE) {
    // [U6 orig] W6-1b-6a-2b: 0x302F7 with the words as they are. The cursor's square from B6A3 / B6A5 (0x1464:0069 turns
    // the selected member there when it is a map pixel); B6DF != 0: "darkness."; B6B3 FFFF or flags & 2 (an invisible
    // actor / object): a map pixel's square - B6AF / B6B1 written from it - and its terrain's name, else "nothing"; then
    // ".\n" and, with B6AF / B6B1 next to the selected member, the search's "nothing"; otherwise the record (0x1AE and the
    // actors resolved, the 0x4DC / 0x4DD tiles: pick_transform 'L') is described
    const bool in_map = u6_cursor_px < 0xA8 && u6_cursor_py < 0xA8 && u6_cursor_px >= 0 && u6_cursor_py >= 0;
    if (in_map) {
      map_window->centerCursor();
      map_window->moveCursorRelative((sint16) ((u6_cursor_px >> 4) - 5), (sint16) ((u6_cursor_py >> 4) - 5));
    }
    endAction(); // (mode = LOOK_MODE)
    u6_face_cursor(); // (0x146A9 turns for any pixel off the centre's box, a map pixel or not)
    Actor *ra = (b6b3 >= 0 && b6b3 < 0x100) ? game->get_actor_manager()->get_actor((uint8) b6b3) : NULL;
    Obj *ro = b6b3 >= 0x100 ? U6ObjListBridge::get()->command_obj(b6b3) : NULL;
    const bool hidden = b6b3 == -1 || (ra && ra->is_invisible()) || (ro && (ro->status & OBJ_STATUS_INVISIBLE));
    if (u6_pick_dark) {
      scroll->display_string("Thou dost see darkness.\n");
      endAction(true);
      return;
    }
    if (hidden || (!ra && !ro)) {
      MapCoord c = map_window->get_cursorCoord();
      u6_look_ground(in_map, c.x, c.y, c.z);
      endAction(true);
      return;
    }
    u6_pick_command('L'); // (the record's own transform, 302F7.c 57-85)
    const sint16 r2 = (sint16) u6_pick_rec;
    Actor *a2 = (r2 >= 0 && r2 < 0x100) ? game->get_actor_manager()->get_actor((uint8) r2) : NULL;
    Obj *o2 = r2 >= 0x100 ? U6ObjListBridge::get()->command_obj(r2) : NULL;
    if (a2) {
      bool prompt = !look(a2);
      endAction(prompt);
    } else if (o2) {
      const MapCoord at((uint16) u6_pick_x, (uint16) u6_pick_y, o2->z);
      u6_look_at = at;
      const uint16 rt = ro ? obj_manager->get_obj_tile_num(ro->obj_n) + ro->frame_n : 0;
      u6_look_first = (ro != o2 && (rt == 0x4DC || rt == 0x4DD)) ? ro : NULL; // (0x1AE's other part: before the article)
      bool prompt = look(o2);
      u6_look_first = NULL;
      if (prompt && o2->is_on_map()) {
        search(o2, &at); // (0x2F69:09A1 with B6AF / B6B1 as they are; the original's listing at that square: recorded)
      }
      endAction(prompt);
    } else {
      scroll->display_string("Thou dost see nothing.\n");
      endAction(true);
    }
  }
}

/* [U6 orig] plan 109 §513 W6-1a-2b-1: after 0x90 / 0x91 / 0x92 in the Cast list 04C0 is that panel and 0492 0, so 0x16399
 * (16399.c 89-107) opens a focus only on TAB and passes every other key through the panel's own keys (27A9: '*' '/' '+'
 * '-' and the F keys -> 0x9x, 384-436) - the list's own handling (438: ESC -> 0x8F, Enter -> the spell) is 04C0 0xA1's.
 * Enter / ESC (no B6AF / B6B1 write) / the directions (0x80) / letters / the rest return to 0x259E6's test. A modifier
 * alone is no BIOS key. TAB's focus and the panel keys are 2b-3 / 2b-2 (dropped, traced). */
/* [U6 orig] W6-1a-2b-1: 04C0 is that panel now - 0x17099's codes act on it; this stage's: the switches, 0x93 / 0x94,
 * 0x99 / 0x9A, 0xA6; a returned code goes to 0x259E6's test; the others (the pages / roots over it, Ready, the hidden
 * list's page buttons) are 2b-4 / 2c / 5b's (traced) */
void Event::u6_cast_foreign_code(uint16 c) {
  if ((c >= 0x90 && c <= 0x94) || c == 0x99 || c == 0x9A || c == 0xA6) {
    if (c == 0x90 || c == 0x91 || c == 0x92)
      u6_cast_list_raw(c);
    else
      u6_raw_panel(c);
  } else if (c == 0x95 || c == 0x96) {
    u6_raw_page(c == 0x96); // (W6-1a-2b-4a: over that panel - the existing model: skipped on the party list)
  } else if (c == 0xA0) {
    u6_raw_root((sint16) u6_pick_rec); // (W6-1a-2b-4b: over that panel as outside)
  } else if (c == 0x9F) {
    u6_cast_up();
  } else if (c >= 0xA2 && c <= 0xA5) {
    // [U6 orig] W6-1a-2b-4c: the hidden list's page keys - EBB1 / EBAD..EBB0 as in the list, then 0x21833 over this panel
    SpellView *sv = view_manager->get_spell_view();
    if (sv) {
      if (c == 0xA2 || c == 0xA5)
        sv->u6_circle_key(c == 0xA5);
      else
        sv->u6_page_key(c == 0xA4, false);
      view_manager->u6_spell_page_over(sv);
    }
  } else if (c == 0xA7 || c == 0xA8) {
    u6_raw_panel(c); // (W6-1a-2c: on that panel as outside)
  } else if (c == 0xA9)
    u6_cast_repeat();
  else
    u6_cast_list_return(c);
  if ((c == 0x95 || c == 0x96 || c == 0x9F || c == 0xA0 || c == 0xA7 || c == 0xA8) && u6_focus2())
    u6_panel_pixel(); // [U6 orig] 0x17200: 0x16125(1)
}

/* [U6 orig] W6-1a-2b-3b-2: 0499 / 049A are one pair - leaving the stats cursor keeps its button as (0499, 049A = 3) for the
 * inventory cursor's next opening */
void Event::u6_read_stats_cursor_save() {
  ActorView *av = view_manager->get_actor_view();
  InventoryView *iv = view_manager->get_inventory_view();
  if (av && iv && av->get_show_cursor())
    iv->u6_cursor_set_0499(av->u6_cursor_button(), 3);
}

/* [U6 orig] W6-1a-2b-4b: 0x9F in the Cast list (0x171AF): an actor root is 0x171B7 - the party list as a switch (04C0 =
 * 0x91, 04B3 = 0, 033A), 0492 untouched (0x17134's write skipped): a panel cursor is hidden but its 0492 = 2 stays; a
 * contained / held root goes up (0x171E4 - drawn over the list or that panel) */
void Event::u6_cast_up() {
  InventoryView *iv = view_manager->get_inventory_view();
  InventoryWidget *w = iv ? iv->get_inventory_widget() : NULL;
  if (!w)
    return;
  const bool actor_root = w->get_container() == NULL;
  if (!actor_root) {
    u6_raw_up();
    return;
  }
  if (u6_cast_focus == 2) {
    u6_read_stats_cursor_save(); // (the shared 0499 / 049A kept in the inventory cursor)
    iv->set_show_cursor(false);
    if (view_manager->get_actor_view()) view_manager->get_actor_view()->set_show_cursor(false);
  }
  u6_raw_up(); // (the logical party list, member 0, 033A)
  u6_cast_foreign = true;
  view_manager->u6_panel_refresh();
  if (u6_cast_focus == 1)
    map_window->set_show_cursor(true); // (the map cursor stays drawn over the map)
}

void Event::u6_cast_focus_close(bool keep0492) {
  if (!keep0492)
    u6_cast_0492 = 0; // [U6 orig] PB-4b-5b: the dispatch value (0x91 too with the focus already 0)
  if (u6_cast_focus == 0)
    return;
  if (u6_cast_focus == 2)
    u6_read_stats_cursor_save();
  if (u6_cast_focus == 2 && view_manager->get_inventory_view())
    view_manager->get_inventory_view()->set_show_cursor(false);
  if (u6_cast_focus == 2 && view_manager->get_actor_view())
    view_manager->get_actor_view()->set_show_cursor(false);
  u6_cast_focus = 0;
  map_window->set_show_cursor(false);
}

/* [U6 orig] plan 109 §513 W6-1a-2b-3b-1: 0492 = 2 with 04C0 0x92 (16399.c 91-93 from 0492 0, 216-229 from 1): the inventory
 * cursor (0x16125(1)) where 0499 / 049A were left (InventoryView's cursor cell); the map cursor not drawn */
void Event::u6_cast_inv_open() {
  map_window->set_show_cursor(false);
  u6_cast_focus = 2;
  u6_cast_0492 = 2; // (PB-4b-5b)
  if (view_manager->get_inventory_view())
    view_manager->get_inventory_view()->set_show_cursor(true);
  u6_panel_pixel();
}

/* [U6 orig] W6-1a-2b-3b-1: Enter in 0492 = 2 (16399.c 255-265): 0x16125(2), then 0x1595D at the cursor - with 04BE = 1 (the
 * Cast, 0x1421B): the icons 0xB0 / 0xC0 / 0xD0 / 0xE0 (nuvie's command icons 0..3) -> 0x9A / 0x91 / 0x90 with B6B3 = FFFF /
 * 0x99, done in place by 0x17099 (0x91 writes 0492 = 0; the stats' 0492 = 2 is 2b-3b-2: closed, traced); the combat
 * icon 0xF0 (4) is 2b-3b-3 (traced); the cells and the top icon give 0, then 0x15747 picks (1E4B7 / 1E55E: B6B3 the
 * record or FFFF for an empty slot, B6AF the slot or the root's square, B6B1) and returns non-zero: 0x8E (230C) */
void Event::u6_cast_inv_enter() {
  InventoryView *iv = view_manager->get_inventory_view();
  if (!iv)
    return;
  int area, x, y;
  iv->u6_cursor_cell(area, x, y);
  u6_panel_pixel(true);
  if (area == 3) { // INVAREA_COMMAND
    static const uint16 codes[4] = { 0x9A, 0x91, 0x90, 0x99 };
    if (x == 4) {
      // [U6 orig] W6-1a-2b-3b-3: the combat icon (B6A3 0xF0, B6A5 0x58) - 0x1595D with 04B3 != 0 steps that member's combat
      // mode (0x159A4-0x15A29: 9E35 + 1, 9 -> 2; the worktype too in combat, ds:2CC2, for a member other than ds:2C54, not
      // charmed - nuvie's u6_combat_button) and gives 0; 04B3 = 0 gives 0 without it. Then 0x15747 (04BE = 1): its 0x92
      // branch writes B6AF = B6B1 = FFFF, 0x1E4B7 / 0x1E55E find no cell (B6B3 = FFFF, 0), B6DF = 0 - it returns 0, so no
      // 0x8E (16399.c 260): the read goes on with the cursor
      iv->simulate_CB_callback();
      u6_pick_dark = 0;
      u6_pick_rec = -1;
      u6_pick_x = u6_pick_y = -1;
      return;
    }
    if (x < 0 || x > 3)
      return;
    if (codes[x] == 0x90)
      u6_pick_rec = -1; // (0x1595D: B6B3 = FFFF; 0492 stays 2 - the stats cursor, W6-1a-2b-3b-2)
    u6_cast_foreign_code(codes[x]);
    return;
  }
  int rec, px, py;
  if (!u6_panel_cursor_values(rec, px, py)) {
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: Cast list's inventory pick without the model (W6-1a-2b-3b-1, recorded)\n");
    return;
  }
  u6_pick_dark = 0; // [U6 orig] 0x15747 writes B6DF = 0 first (15747.c 9)
  u6_pick_rec = rec;
  u6_pick_x = px;
  u6_pick_y = py;
  u6_cast_focus_close(true); // [U6 orig] PB-4b-5b: 16399.c 255-265 - the 0x8E with 0492 still 2 (no write)
  u6_cast_list_return(0x8E);
}

/* [U6 orig] plan 109 §513 W6-1a-2b-3b-2: 0492 = 2's cursor where 0499 / 049A are (shared by both panels): 04C0 0x90 -> 049A =
 * 3, 0499 <= 3 (16125.c 27-32) on the stats buttons (nuvie's 0..3 = 0xB0..0xE0, the original's order); 0x92 -> that cell */
void Event::u6_read_panel_cursor_show(int c, int r) {
  View *lv = view_manager->u6_logical_view();
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  if (av && lv == (View *) av) {
    if (iv) iv->set_show_cursor(false);
    av->moveCursorToButton((sint8) (c < 0 ? 0 : (c > 3 ? 3 : c)));
    av->set_show_cursor(true);
  } else if (iv && lv == (View *) iv) {
    if (av) av->set_show_cursor(false);
    iv->u6_cursor_set_0499(c, r);
    iv->set_show_cursor(true);
  }
  u6_panel_pixel();
}

/* [U6 orig] W6-1a-2b-3b-2: the stats cursor's Enter - 0x16125(2) (the cursor's pixels only: B6A3 = 0499 * 16 + 0xB0, B6A5 = 0x58)
 * then 0x158F7: 0499 0 / 1 / 2 / 3 -> 0x9A / 0x91 / 0x92 with B6B3 = FFFF / 0x99, done in place by 0x17099 (0x91 writes
 * 0492 = 0; 0x92 keeps 0492 = 2: the inventory cursor on 0499 / 049A = 3) - the pick words otherwise untouched */
void Event::u6_cast_stats_enter() {
  ActorView *av = view_manager->get_actor_view();
  if (!av)
    return;
  static const uint16 codes[4] = { 0x9A, 0x91, 0x92, 0x99 };
  const int b = av->u6_cursor_button();
  if (b < 0 || b > 3)
    return;
  u6_panel_pixel(true);
  if (codes[b] == 0x92)
    u6_pick_rec = -1;
  u6_cast_foreign_code(codes[b]);
}

/* [U6 orig] plan 109 §513 W6-1b-2b-1: 0x16125(0) erasing a command-row cursor redraws that cell's icon by 04B3 (16125.c 13-24)
 * - past the roster the panel's own draw left 0x184 out, the erase draws it (the inventory / the stats panel) */
void Event::u6_oob_icon_restore(bool need_shown) {
  if (!game_type_u6() || view_manager->u6_oob < 0)
    return;
  View *cv = view_manager->get_current_view();
  if (cv == (View *) view_manager->get_inventory_view())
    view_manager->get_inventory_view()->u6_oob_restore_icon(need_shown);
  else if (cv == (View *) view_manager->get_actor_view())
    view_manager->get_actor_view()->u6_oob_restore_icon(need_shown);
}

/* [U6 orig] W6-1a-2b-3b-1: TAB in 0492 = 2 (16399.c 231-234): 0x16125(0), 0492 = 1 - the map cursor where 0493 / 0494 were */
void Event::u6_cast_inv_tab() {
  int r, x, y;
  if (u6_panel_cursor_values(r, x, y)) // [U6 orig] 0x16125(0) writes the departure cell's B6B3 / B6AF / B6B1 (S14a)
    u6_panel_cursor_commit(r, x, y);
  u6_oob_icon_restore();
  u6_read_stats_cursor_save();
  if (view_manager->get_inventory_view())
    view_manager->get_inventory_view()->set_show_cursor(false);
  if (view_manager->get_actor_view())
    view_manager->get_actor_view()->set_show_cursor(false); // (W6-1a-2b-3b-2: the stats cursor's TAB too, 04C0 kept)
  u6_cast_focus = 1;
  u6_cast_0492 = 1; // (PB-4b-5b)
  map_window->centerCursor();
  map_window->moveCursorRelative(u6_cast_cx - 5, u6_cast_cy - 5);
  map_window->set_show_cursor(true);
}

/* [U6 orig] PB-4b-5c-5c: the Cast icon keeps 0492 (0x141E1). With 1 the map cursor stays over the list at 0493 / 0494 and 0x16399
 * gives it the keys (u6_cast_foreign_key, as over a switched panel) */
void Event::u6_cast_map_open() {
  u6_cast_focus = 1;
  u6_cast_cx = u6_sdir_cx;
  u6_cast_cy = u6_sdir_cy;
  u6_place_cell();
  map_window->set_show_cursor(true);
}

/* [U6 orig] PB-4b-5c-5c: 0x8E from the map cursor (Enter 0x16A0F, a digit 0x16D2B): B6AF / B6B1 set -> 0x259E6's [bp-4] = 1 - the
 * spell skips its first target read (0x25495's argument) and takes the pick words; Wind Change (0x2541B) still reads its
 * direction. 0492 0; 0497 stays set (04BE 1) */
void Event::u6_cast_given(int member) {
  if (u6_ench_switched()) { // [U6 orig] PB-4b-5c-5d-4c-2: the same 0x8E goes to Enchant's 0x249AA, not 0x259E6
    u6_ench_return(0x8E);
    return;
  }
  SpellView *sv = view_manager->get_spell_view();
  if (!sv)
    return u6_cast_list_return(0x8E);
  const int cx = u6_cast_cx, cy = u6_cast_cy, gx = u6_pick_x, gy = u6_pick_y;
  u6_sdir_cx = cx;
  u6_sdir_cy = cy;
  u6_cell_known = true;
  u6_sdir_range = 7;
  u6_0497 = 1; // (0492 1 in this list comes from a TAB only: 0x169BC / 0x16DD6)
  sv->u6_set_map_cast(true);
  u6_list_given = 0;
  u6_cmd_focus2 = false;
  target_spell();
  u6_list_given = -1;
  if (mode != INPUT_MODE || !magic || !(magic->is_waiting_for_location() || magic->is_waiting_for_obj()) || u6_tk_supplied())
    return;
  if (member >= 0) {
    if (magic->is_waiting_for_obj())
      magic->u6_set_select_rec((sint16) u6_pick_rec); // (B6B3 the member, wherever it stands)
    select_party_member((uint8) member);
    magic->u6_set_select_rec(-2);
    return;
  }
  uint8 level; // (as the ordinary read's Enter)
  map_window->get_level(&level);
  u6_place_cell();
  u6_enter_pick = true;
  select_target((uint16) gx, (uint16) gy, level);
  u6_enter_pick = false;
}

/* [U6 orig] PB-4b-5c-5c: 0x23EA6 - the argument 1 skips Telekinesis' target read: 0x23EB7 takes B6B3 / B6AF / B6B1 as a press in
 * that read leaves them, 0492 as it stands for the direction read. doAction has just opened the read (u6_tk_focus) */
bool Event::u6_tk_supplied() {
  if (u6_tk_focus < 0 || mode != INPUT_MODE || !magic || !magic->is_waiting_for_location())
    return false;
  uint16 level;
  if (!u6_spell_location_ready(u6_pick_rec, u6_pick_x, u6_pick_y, true, level)) {
    u6_tk_reset();
    u6_cell_known = false;
    return false;
  }
  u6_spell_location_resume(u6_pick_rec, u6_pick_x, u6_pick_y, level, u6_tk_focus);
  return true;
}

// 0x169AC: inventory 92 uses the reader's roster slot (slot 0 aboard).
void Event::u6_prepare_inventory_member(Actor *reader) {
  InventoryView *iv = view_manager->get_inventory_view();
  const int slot = player->u6_aboard() || !reader ? 0 : game->get_party()->get_member_num(reader);
  iv->u6_set_solo_clamp_off(true);
  iv->set_party_member((uint8) (slot < 0 ? 0 : slot));
  iv->u6_set_solo_clamp_off(false);
}

bool Event::u6_cast_foreign_key(const SDL_Event *event) {
  const bool own = !u6_cast_foreign && u6_cast_focus == 1 && view_manager->u6_cast_list; // (PB-4b-5c-5c: 04C0 still 0xA1)
  if (!game_type_u6() || !(u6_cast_foreign || own))
    return false;
  if ((mode != KEYINPUT_MODE || callback_target != (CallBack *) magic || !magic || !magic->u6_choosing_spell()) && !u6_ench_switched()) {
    u6_cast_foreign = false;
    u6_cast_focus_close(true); // (nuvie's stale cleanup, no 0492 write)
    return false;
  }
  const SDL_Keycode sym = event->key.keysym.sym;
  const SDL_Keymod mod = (SDL_Keymod) event->key.keysym.mod;
  if (sym == SDLK_LSHIFT || sym == SDLK_RSHIFT || sym == SDLK_LCTRL || sym == SDLK_RCTRL || sym == SDLK_LALT || sym == SDLK_RALT
      || sym == SDLK_LGUI || sym == SDLK_RGUI || sym == SDLK_CAPSLOCK || sym == SDLK_NUMLOCKCLEAR || sym == SDLK_SCROLLLOCK
      || sym == SDLK_MODE)
    return true;
  if (own && (mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
    return false; // (nuvie's bindings, as in the list)
  if (mod & KMOD_ALT)
    return true; // (Alt + digits: the GUI decoder's; another Alt key: no BIOS character here - recorded)
  // [U6 orig] W6-1a-2b-3a: TAB with 0492 = 0 (16399.c 89-104): 04C0 0x90 / 0x91 -> 0492 = 1, the map cursor at cell
  // (5, 5) (0493 / 0494; 0495 = 7: every cell of the 11 x 11 view, §220a); 04C0 0x92 -> 0492 = 2 (2b-3b, traced)
  View *fv = view_manager->u6_logical_view();
  if (sym == SDLK_TAB && u6_cast_focus == 0) {
    u6_cast_cx = u6_cast_cy = 5;
    if (u6_cursor_active())
      u6_seed_cell(); // 0x16DC9 for the panel beneath the list.
    if (fv == (View *) view_manager->get_inventory_view()) {
      u6_cast_inv_open(); // (W6-1a-2b-3b-1: 04C0 0x92 -> 0492 = 2)
      return true;
    }
    u6_cast_focus = 1;
    u6_cast_0492 = 1; // (PB-4b-5b)
    map_window->centerCursor(); // (the view's centre - the 11 x 11 view's cell (5, 5), any window size)
    map_window->set_show_cursor(true);
    return true;
  }
  if (u6_cast_focus == 2 && sym == SDLK_TAB) {
    u6_cast_inv_tab(); // [U6 orig] W6-1a-2b-4b: 0492 = 2 with 04C0 0x91 (after 0x9F): 16399.c 231-234 - 0492 = 1
    return true;
  }
  if (u6_cast_focus == 2 && (sym == SDLK_SPACE || sym == SDLK_ESCAPE)) {
    int r, x, y;
    if (u6_panel_cursor_values(r, x, y)) // [U6 orig] W6-1a-2b-3b-1: 16399.c 377-378 - 0x16125(0) (the cell's words), 0492 = 0
      u6_panel_cursor_commit(r, x, y);
    u6_oob_icon_restore(); // (W6-1b-2b-1: 0x16125(0)'s command icon)
    u6_cast_focus_close(); // (the read goes on)
    return true;
  }
  if (u6_cast_focus == 1) {
    // [U6 orig] W6-1a-2b-3a: 0492 = 1 (16399.c 215-376): TAB -> the inventory cursor (2b-3b, traced); a direction (0x80,
    // B6D9) moves the cell inside 0..10; Enter -> 0x8E: 0492 = 0, 0x15747 at the cell (B6AF / B6B1 = the square, B6B3 its
    // record); '1'.. (a member) -> 0x8E: B6DF = 0, 0492 = 0, B6B3 = that actor, B6AF / B6B1 its square; space / ESC ->
    // 0492 = 0, the read goes on; any other key goes on to the panel's keys (27A9) below with the focus kept. The keypad's
    // 1-9 are scan codes with NumLock on too (0x39C64-0x39C83, PB-4b-5c-5b-15): its directions, 5 another key.
    static const struct { SDL_Keycode k; int d; } dirs[] = {
      { SDLK_UP, 0 }, { SDLK_RIGHT, 2 }, { SDLK_DOWN, 4 }, { SDLK_LEFT, 6 }, { SDLK_HOME, 7 }, { SDLK_PAGEUP, 1 },
      { SDLK_END, 5 }, { SDLK_PAGEDOWN, 3 } };
    static const struct { SDL_Keycode k; int d; } kp[] = {
      { SDLK_KP_8, 0 }, { SDLK_KP_9, 1 }, { SDLK_KP_6, 2 }, { SDLK_KP_3, 3 }, { SDLK_KP_2, 4 }, { SDLK_KP_1, 5 },
      { SDLK_KP_4, 6 }, { SDLK_KP_7, 7 } };
    int dir = -1;
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) if (dirs[i].k == sym) dir = dirs[i].d;
    for (size_t i = 0; i < sizeof(kp) / sizeof(kp[0]); i++) if (kp[i].k == sym) dir = kp[i].d;
    if (sym == SDLK_TAB) {
      // [U6 orig] W6-1a-2b-3b-1: 16399.c 216-229 - 0492 = 2; 04C0 != 0x92: 04B3 = 2C54 (aboard: 0), 04C0 = 0x92, 033A = 1,
      // 0x13A67; then the inventory cursor
      InventoryView *iv = view_manager->get_inventory_view();
      if (iv && fv != (View *) iv) {
        u6_prepare_inventory_member(player->get_actor());
        view_manager->u6_set_logical((View *) iv);
        view_manager->u6_set_033a();
        view_manager->u6_panel_refresh();
      }
      if (own) { // [U6 orig] PB-4b-5c-5c: 0x169AC - 04C0 0x92 over the list, as its 0x92
        u6_cast_foreign = true;
      }
      u6_cast_inv_open();
      return true;
    }
    if (dir >= 0) {
      u6_b6d9 = dir;
      const int nx = u6_cast_cx + u6_dir_step_x[dir], ny = u6_cast_cy + u6_dir_step_y[dir];
      if (nx >= 0 && nx <= 10 && ny >= 0 && ny <= 10) {
        u6_cast_cx = (sint8) nx;
        u6_cast_cy = (sint8) ny;
        map_window->moveCursorRelative(u6_dir_step_x[dir], u6_dir_step_y[dir]);
        if (own || u6_cell_known) {
          u6_sdir_cx = nx;
          u6_sdir_cy = ny;
        }
        u6_cursor_screen();
      }
      return true;
    }
    const int dch = sym == SDLK_KP_5 ? -1 : u6_key_ascii(event);
    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || dch == 'c' || dch == 'C') { // (PB-4b-5c-5c: 0x16610: 04C2 0x82's letter is Enter)
      const MapCoord c = map_window->get_cursorCoord();
      u6_cast_focus_close();
      u6_cursor_px = u6_cast_cx << 4; // [U6 orig] 0x16A3F-0x16A52
      u6_cursor_py = u6_cast_cy << 4;
      u6_pick_dark = 0; // [U6 orig] 0x15747 writes B6DF = 0 first (15747.c 9); the model's square sets it again
      u6_set_pick(c.x, c.y);
      if (!u6_map_pick_rec(c.x, c.y, c.z) && u6_ench_switched()) { // (PB-4b-5c-5d-4c-2: B6B3 would be the stale commit)
        if (getenv("U6_OBJLIST_TRACE"))
          fprintf(stderr, "U6OBJLIST stop: Enchant's switched list Enter at 0492 1 - the cell's record not known (PB-4b-5c-5d-4c-2, recorded)\n");
        return true;
      }
      u6_cast_given(-1);
      return true;
    }
    if (sym == SDLK_SPACE || sym == SDLK_ESCAPE) {
      u6_cast_focus_close();
      if (own && view_manager->get_spell_view())
        view_manager->get_spell_view()->u6_list_focus_hide();
      return true;
    }
    const int size0 = game->get_party()->get_party_size();
    if (dch > '0' && dch - '1' < size0) {
      Actor *a = game->get_party()->get_actor((uint8) (dch - '1'));
      u6_cast_focus_close();
      if (a) {
        u6_set_pick(a->get_x(), a->get_y());
        if (player->u6_aboard()) { // (select_actor: 0x16D42 with 2C54 == 8E50 takes the centre)
          uint16 ax, ay;
          map_window->u6_effect_centre(ax, ay);
          u6_set_pick(ax, ay);
        }
        u6_pick_rec = a->get_actor_num();
        u6_pick_dark = 0;
        u6_cast_given(dch - '1');
      } else
        u6_cast_list_return(0x8E);
      return true;
    }
  }
  const int code = u6_read_panel_key_code(event->key.keysym);
  if (code == -1)
    view_manager->get_inventory_view()->simulate_CB_callback();
  else if (code)
    u6_cast_foreign_code((uint16) code);
  else
    u6_cast_list_return(0); // (none of these is 0x8E)
  return true;
}

// [U6 orig] 0x16DE9–0x16F4C: decode the panel's keys before returning a raw key.
int Event::u6_read_panel_key_code(const SDL_Keysym &key, bool shifted_fallback) {
  const SDL_Keycode sym = key.sym;
  const bool fn = sym >= SDLK_F1 && sym <= SDLK_F10;
  const int fkey = fn && !(key.mod & (KMOD_SHIFT | KMOD_CTRL)) ? (int) (sym - SDLK_F1) : -1;
  SDL_Event event = {};
  event.key.keysym = key;
  const int ch = fn ? -1 : u6_key_ascii(&event, shifted_fallback);
  const int code = u6_spell_panel_action(ch, fkey);
  if (code == 0x90 || code == 0x92)
    u6_pick_rec = fkey;
  return code;
}

/* [U6 orig] plan 109 §513 W6-1a-2a: 0x259E6's test of the key its 0x17099 read returned (259E6.c 36-43): taken when it is
 * 0x8E with B6B3 != FFFF, or B6AF != FFFF - else "nothing"; B6AF or B6B1 = FFFF -> EBB6[B6B3] (local_6 = 0: the row's
 * spell, both books written, no pick word written); both set -> EBB3, the cursor's spell, as a map press (local_6 = 1).
 * B6B3 outside the page's cells (or an empty cell, FF) reads past EBB6 - a bug chain: traced, the cancel (recorded). */
void Event::u6_cast_list_return(uint16 c) {
  if (u6_ench_switched()) { // [U6 orig] PB-4b-5c-5d-4c-2: a code out of 0x17099 in Enchant's switched read -> 0x249AA
    u6_ench_return(c);
    return;
  }
  SpellView *sv = view_manager->get_spell_view();
  const bool taken = (c == 0x8E && u6_pick_rec != -1) || u6_pick_x != -1;
  if (!taken || !sv) {
    set_mode(CAST_MODE); // as SpellView::cancel_spell: "nothing"
    cancelAction();
    return;
  }
  if (u6_pick_x == -1 || u6_pick_y == -1) {
    const int cell = (int) u6_pick_rec;
    const uint8 q = (cell >= 0 && cell < 8) ? sv->u6_cell_spell(cell) : 0xFF;
    if (q == 0xFF) {
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: Cast list's EBB6[%d] read past the page, B6AF %d B6B1 %d (W6-1a-2a, recorded)\n", cell,
                (int) u6_pick_x, (int) u6_pick_y);
      set_mode(CAST_MODE);
      cancelAction();
      return;
    }
    sv->u6_set_row_spell(q, true);
    target_spell();
    return;
  }
  u6_cast_supply(); // the raw branch writes neither word (Magic::cast's map path keeps them)
}

/* [U6 orig] PB-4b-5c-5d-2: 0x17109 in the Cast list's read (its own or a switched one; a typed 0xA9 only - a press on the map is 0x8E there, 0x15DC6): 2CC5 goes
 * back to 0x25A72 (never 0x8E: B6AF decides); the latch 0578 unless it is 0x82 / 0x89 / 0xAA - the next 0x17099 is 0x8E at once (0x170A1): the
 * spell's read after a given target (doAction, u6_eye_begin, a talk) or the command loop's ("what?"). With B6AF set and no B6B1 the
 * spell's first target read would take it: traced, no latch (recorded). None for original_plus and a square off the map: nuvie's spell asks */
void Event::u6_cast_repeat() {
  CommandBar *cb = game->get_command_bar();
  const sint8 pa = cb ? cb->get_selected_action() : -1;
  const int c = pa < 0 ? 0xFF : 0x81 + pa;
  u6_latch_pending = u6_cursor_active() && c != 0x82 && c != 0x89 && c != 0xAA; // (first: the spell can reach its next read inside)
  if (u6_latch_pending && u6_pick_x != -1 && u6_pick_y == -1) {
    u6_latch_pending = false;
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: 0xA9 in the Cast list with B6AF %d and no B6B1 - the latch (PB-4b-5c-5d-2, recorded)\n", (int) u6_pick_x);
  }
  u6_cast_list_return(0xFF);
}

/* [U6 orig] PB-4b-5c-5c-2b: 0x25AB5 - both words set: [bp-4] = 1, the spell's first target read is skipped (0x25495's argument): it takes
 * B6B3 / B6AF / B6B1 as they stand, B6B3 FFFF ("nothing") and a record that is not on that square too. 0492 as the list left it.
 * Not for original_plus and a square off the level's map: the spell asks */
void Event::u6_cast_supply() {
  SpellView *sv = view_manager->get_spell_view();
  if (!sv)
    return;
  sv->u6_set_map_cast(true);
  if (!u6_cursor_active()) {
    target_spell();
    return;
  }
  const int rec = (sint16) u6_pick_rec, x = u6_pick_x, y = u6_pick_y;
  if (u6_cast_focus == 1) { // (0492 1 in this read comes from a TAB only: 0x169BC / 0x16DD6)
    u6_sdir_cx = u6_cast_cx;
    u6_sdir_cy = u6_cast_cy;
    u6_cell_known = true;
    u6_sdir_range = 7;
    u6_0497 = 1;
  }
  const sint8 focus = u6_cast_0492;
  u6_cmd_focus2 = focus == 2; // (0x14306: the panel cell at the Cast's end)
  u6_list_given = focus;
  target_spell();
  u6_list_given = -1;
  if (mode != INPUT_MODE || !magic || !(magic->is_waiting_for_location() || magic->is_waiting_for_obj()))
    return;
  uint8 level;
  map_window->get_level(&level);
  const int last = WRAPPED_COORD(-1, level);
  if (x < 0 || y < 0 || x > last || y > last) {
    u6_latch_pending = false;
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: a Cast's given target %d,%d off the map (PB-4b-5c-5c-2b, recorded)\n", x, y);
    return;
  }
  if (u6_tk_supplied())
    return;
  input.type = EVENTINPUT_MAPCOORD;
  input.u6_map_pick = input.use_square_valid = false;
  input.actor = NULL;
  input.obj = NULL;
  input.set_loc(MapCoord((uint16) x, (uint16) y, level));
  magic->u6_set_select_rec((sint16) rec);
  endAction();
  u6_cmd_focus2 = focus == 2; // (endAction took the read's)
  doAction();
  magic->u6_set_select_rec(-2);
}

/* [U6 orig] 0x16F4F-0x17044: with 04C0 0xA1 only space / ESC, Enter, the directions (and TAB with 0492) are the list's own */
bool Event::u6_list_raw_key(SDL_Keycode sym) {
  return (sym >= SDLK_a && sym <= SDLK_z) || (sym >= SDLK_0 && sym <= SDLK_9) || sym == SDLK_BACKSPACE || sym == SDLK_DELETE
         || (sym >= 0x21 && sym <= 0x2F) || (sym >= 0x3A && sym <= 0x40) || (sym >= 0x5B && sym <= 0x60) || (sym >= 0x7B && sym <= 0x7E);
}

bool Event::u6_cast_extended_key(const SDL_Keysym &key) {
  if (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
    return false;
  const bool shift_tab = key.sym == SDLK_TAB && (key.mod & KMOD_SHIFT);
  const bool plain_fkey = key.sym >= SDLK_F1 && key.sym <= SDLK_F10 && !(key.mod & KMOD_SHIFT);
  if (!(shift_tab || (plain_fkey && !u6_cast_foreign)) || !u6_cursor_active() || mode != KEYINPUT_MODE
      || !magic || callback_target != (CallBack *) magic || !magic->u6_choosing_spell() || !view_manager->u6_cast_list)
    return false;

  // [U6 orig] 0x16965 swallows these at focus 3. A1 bypasses the F-key mappings and 0x1704D returns the key.
  if (u6_cast_icon)
    u6_cast_list_return(0); // the Cast caller only distinguishes 0x8E from these raw keys
  else if (u6_cast_0492 != 3)
    return false;
  return true;
}

/* [U6 orig] plan 109 §513 W6-1a-2a: a raw code in the Cast icon's list (04C0 = 0xA1, 0x17099's table 0x170D5): 0x93 / 0x94
 * 07CC -/+ 1, 0x99 / 0x9A 04B3 +/- 1 (B6B3 = FFFF), then 0x13A67 - 04C0 0xA1 is no panel of its table: 0x16125(1) only, the
 * list stays drawn; 0xA6 nothing; a code it returns (0x97 / 0x98 / 0x9B..0x9E / 0xA1, 0xA9's 2CC5 - its latch is 6a-2's -
 * and every code outside 0x90..0xA9, 16399.c 438-470) goes back to 0x259E6. The panel switches / the overdrawn pages
 * (0x90 / 0x91 / 0x92 / 0x9F / 0xA0 / 0x95 / 0x96: W6-1a-2b) and Ready / Unready of the spell cell (0xA7 / 0xA8:
 * W6-1a-2c) are not done yet (traced). */
void Event::u6_cast_list_raw(uint16 c) {
  // [U6 orig] 0x17134 / 0x171AF: a switched list can take TAB and directions
  // in 0x16399. Its working cell (u6_cast_cx/cy) is separate in nuvie.
  // PB-4b-5c-5c-2b: kept in step with 0493 / 0494 while they are known.
  if ((c == 0x90 || c == 0x91 || c == 0x92 || c == 0x9F) && u6_cell_known) {
    u6_cast_cx = (sint8) u6_sdir_cx;
    u6_cast_cy = (sint8) u6_sdir_cy;
  }
  switch (c) {
    case 0x93:
    case 0x94:
      view_manager->get_party_view()->u6_raw_scroll(c == 0x93 ? -1 : 1); // (a hidden view: drawn when shown)
      view_manager->u6_set_033a();
      break;
    case 0x99:
    case 0x9A:
      u6_raw_member(c == 0x99 ? 1 : -1); // 04C0's view: the list (its member is 04B3)
      break;
    case 0xA6:
      return;
    case 0x90: // [U6 orig] W6-1a-2b-1: 0x1713C / 0x17154 / 0x17134 - 04C0 = that panel (04B3 rules as outside), 033A ->
    case 0x92: // 0x13A67 draws it over the list; 0x259E6 still reads 0x17099 (u6_cast_foreign)
    {
      // (W6-1a-2b-3b-2: with 0492 = 2 the shared 0499 / 049A carry over to the new panel's cursor)
      int c0 = 0, r0 = 3;
      if (u6_cast_focus == 2) {
        View *lv0 = view_manager->u6_logical_view();
        if (lv0 == (View *) view_manager->get_actor_view()) { c0 = view_manager->get_actor_view()->u6_cursor_button(); r0 = 3; }
        else view_manager->get_inventory_view()->u6_cursor_0499(c0, r0); // (the inventory's cell, or kept there: 0x9F's party list)
      }
      if (u6_raw_view(c == 0x90 ? (View *) view_manager->get_actor_view() : (View *) view_manager->get_inventory_view())) {
        u6_cast_foreign = true;
        view_manager->u6_panel_refresh();
        if (u6_cast_focus == 2) {
          if (c == 0x90) { r0 = 3; if (c0 > 3) c0 = 3; } // (16125.c 27-32)
          u6_read_panel_cursor_show(c0, r0);
        }
      }
      return;
    }
    case 0x91:
      u6_cast_focus_close(); // [U6 orig] W6-1a-2b-3a: 0x17134 writes 0492 = 0 (byte_3DCE2)
      u6_raw_party_view();
      u6_cast_foreign = true;
      view_manager->u6_panel_refresh();
      return;
    case 0x95: // [U6 orig] W6-1a-2b-4a: 0x17199 / 0x171A4 -> 0x1E48E / 0x1E45A: 07CE -/+ 4, 0x1DF45 over the list
    case 0x96:
      u6_raw_page(c == 0x96);
      return;
    case 0xA0: // [U6 orig] W6-1a-2b-4b: 0x171DE - E709 = B6B3 (the list's cell, or stale: a small value is an actor number),
      u6_raw_root((sint16) u6_pick_rec); // 07CE = 0, 0x1E272 over the list (the spell view's overdraw)
      return;
    case 0x9F: // [U6 orig] W6-1a-2b-4b: 0x171AF - an actor root: 0x171B7 (04C0 = 0x91, 04B3 = 0, 033A; 0492 untouched)
      u6_cast_up();
      return;
    case 0xA7: // [U6 orig] W6-1a-2c: 0x171F4 / 0x171FB - Ready / Unready of B6B3 as it stands (the list's cell is an
    case 0xA8: // actor record: W6-1b-4b, traced); the end's 0x1E272(roster[04B3]) draws over the list; then 0x16125(1)
      u6_raw_ready(c == 0xA7);
      break;
    case 0xA9:
      u6_cast_repeat();
      return;
    default:
      u6_cast_list_return(c);
      return;
  }
  if (view_manager->u6_033a_pending()) { // 0x13A67 with 04C0 = 0xA1: its default 0x16125(1), 033A = 0
    U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_PANEL, 0x0BCC9); // plan 113s S3c-1
    view_manager->u6_clear_033a();
    view_manager->u6_status_number(false, false); // (plan 109 §513 2b: 0x16125(1) draws no doll - the snapshot kept)
  }
}

/* [U6 orig] plan 109 §513 W6-1c-2: 0x16399 turns every direction key into 0x80 with ds:B6D9 set (the table 0x164A4) - a
 * raw 0x80 is that key for B6D9's direction. Where a focus / a prompt / the spell input takes the key itself, the key of
 * that direction (the arrows; the keypad 9 / 3 / 1 / 7 for the diagonals, nuvie's walk bindings) is put at the front of the
 * SDL queue (the events already queued after it stay after it, as the BIOS buffer keeps the order). The page break, the
 * any-key waits, Y / N and the Look wait keep their raw-code handling (u6_raw_char / PortraitView). */
void Event::u6_raw_direction_key() {
  static const SDL_Keycode keys[8] = { SDLK_UP, SDLK_KP_9, SDLK_RIGHT, SDLK_KP_3, SDLK_DOWN, SDLK_KP_1, SDLK_LEFT, SDLK_KP_7 };
  static const SDL_Scancode scans[8] = { SDL_SCANCODE_UP, SDL_SCANCODE_KP_9, SDL_SCANCODE_RIGHT, SDL_SCANCODE_KP_3,
                                         SDL_SCANCODE_DOWN, SDL_SCANCODE_KP_1, SDL_SCANCODE_LEFT, SDL_SCANCODE_KP_7 };
  if (u6_b6d9 < 0 || u6_b6d9 > 7)
    return;
  std::vector<SDL_Event> ours(2);
  memset(&ours[0], 0, 2 * sizeof(SDL_Event));
  ours[0].type = SDL_KEYDOWN; ours[0].key.state = SDL_PRESSED; ours[0].key.keysym.mod = KMOD_NONE;
  ours[0].key.keysym.sym = keys[u6_b6d9]; ours[0].key.keysym.scancode = scans[u6_b6d9];
  ours[1] = ours[0];
  ours[1].type = SDL_KEYUP; ours[1].key.state = SDL_RELEASED;
  const int lost = u6_queue_first(ours);
  if (lost && getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST raw direction key: %d events not queued back\n", lost);
  // (the key is nuvie's default binding of that walk direction - a rebound key map would route it elsewhere: recorded)
}

// the whole queue taken out (in chunks), ours first, then the held ones back in their order -> the events not queued
static int u6_queue_first(const std::vector<SDL_Event> &ours) {
  std::vector<SDL_Event> held(ours);
  SDL_PumpEvents();
  for (;;) {
    SDL_Event chunk[64];
    const int n = SDL_PeepEvents(chunk, 64, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT);
    if (n <= 0)
      break;
    held.insert(held.end(), chunk, chunk + n);
  }
  int lost = 0;
  for (size_t i = 0; i < held.size(); i++)
    lost += SDL_PushEvent(&held[i]) == 1 ? 0 : 1;
  return lost;
}

/* [U6 orig] plan 109 §513 W6-1b-5a: 0xA2 / 0xA5 -> SpellView::u6_circle_key, 0xA3 / 0xA4 -> u6_page_key (no cursor move) -
 * while the spell list shows (the Cast icon's list, Look's spell book); with no list: the stale EBxx drawn - W6-1b-5b */
bool Event::u6_raw_spell_page(uint16 c) {
  SpellView *sv = view_manager->get_spell_view();
  if (!sv || view_manager->get_current_view() != (View *) sv || sv->u6_is_kept()) {
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6RAWPANEL spell page %x with no list (W6-1b-5b)\n", (unsigned) c); // (test only)
    return false;
  }
  if (c == 0xA2 || c == 0xA5)
    sv->u6_circle_key(c == 0xA5);
  else
    sv->u6_page_key(c == 0xA4, false);
  return true;
}

/* [U6 orig] 0x171AF: E709 < 0x100 (an actor root) -> 0x171B7 (04C0 = 0x91, 04B3 = 0, 033A); else E709 = its place word
 * (0x171D5: in a container -> the parent record; held / readied -> the actor) -> 0x171E4 (u6_raw_root) */
bool Event::u6_raw_up() {
  InventoryView *iv = view_manager->get_inventory_view();
  InventoryWidget *w = iv ? iv->get_inventory_widget() : NULL;
  if (!w)
    return false;
  Obj *c = (Obj *) w->get_container();
  if (!c) {
    view_manager->u6_set_logical((View *) view_manager->get_party_view());
    view_manager->get_party_view()->set_party_member(0);
    view_manager->u6_set_033a();
    return true;
  }
  if (c->get_engine_loc() == OBJ_LOC_CONT && c->parent)
    return u6_raw_root(U6ObjListBridge::get()->obj_record((Obj *) c->parent));
  if (c->get_engine_loc() == OBJ_LOC_INV || c->get_engine_loc() == OBJ_LOC_READIED) {
    Actor *a = c->get_actor_holding_obj();
    return a ? u6_raw_root(a->get_actor_num()) : false;
  }
  return u6_raw_root(-1); // (a map record: its x / y word as a parent - W6-1b-3b)
}

// [U6 orig] 0x171CB: E709's place word - in a container the parent record, held / readied the actor; -1 otherwise.
int Event::u6_up_record() {
  InventoryWidget *w = view_manager->get_inventory_view() ? view_manager->get_inventory_view()->get_inventory_widget() : NULL;
  Obj *c = w ? (Obj *) w->get_container() : NULL;
  if (!c)
    return -1;
  if (c->get_engine_loc() == OBJ_LOC_CONT && c->parent)
    return U6ObjListBridge::get()->obj_record((Obj *) c->parent);
  if (c->get_engine_loc() == OBJ_LOC_INV || c->get_engine_loc() == OBJ_LOC_READIED) {
    Actor *a = c->get_actor_holding_obj();
    return a ? a->get_actor_num() : -1;
  }
  return -1;
}

// plan 109 §513 4b-3n1: the tracked key / mouse guards take only the member's own roots (its actor, a container it holds).
bool Event::u6_tk_own_root(int rec, int member) {
  Actor *pa = game->get_party()->get_actor(member);
  if (!pa || rec < 0)
    return false;
  if (rec < 0x100)
    return rec == pa->get_actor_num();
  Obj *top = U6ObjListBridge::get()->record_obj(rec);
  while (top && top->get_engine_loc() == OBJ_LOC_CONT)
    top = (Obj *) top->parent;
  return top && (top->get_engine_loc() == OBJ_LOC_INV || top->get_engine_loc() == OBJ_LOC_READIED)
         && top->get_actor_holding_obj() == pa;
}

// [U6 orig] 0x1D4DA / 0x1E2B5 past the roster. E70D skips the inventory name.
bool Event::u6_raw_view_known(View *v, int member, std::string &why) {
  if (v == view_manager->get_inventory_view() && view_manager->u6_e70d_actor())
    return true;
  Actor *a;
  std::string name;
  if (!view_manager->u6_oob_panel(member, a, name, why))
    return false;
  if (v == view_manager->get_actor_view()) {
    const char *pw = NULL;
    unsigned char *pd = view_manager->get_actor_view()->u6_oob_portrait(a, pw);
    if (pd)
      free(pd);
    else if (pw && !strncmp(pw, "portrait index", 14)) {
      why = pw;
      return false;
    }
  }
  return true;
}

/* [U6 orig] plan 109 §513 W6-1b-2a: 0x1713C / 0x17154 - 04C0 = 0x90 / 0x92; B6B3 >= 0 (a signed word, `jge` 0x17147) ->
 * 04B3 = B6B3 with no bounds test; 033A = 1 -> 0x13A67 (2CC3's solo slot over 04B3, then the panel of 04B3). 04B3 past the
 * roster without solo: the panel reads ds:3236 + 0xE * 04B3 / ds:3533 + 04B3 (1D4DA.c 18-22) - W6-1b-2b; until then
 * the code has no effect at all (no 04C0 / 04B3 half state left behind; recorded, U6RAWPANEL trace). false: no effect. */
bool Event::u6_raw_view(View *v, int *tk_member) {
  if (tk_member) { // [U6 orig] 0x17142: stage 04B3 until 0x13A79, before the widget rebuilds its cache.
    view_manager->u6_set_logical(v);
    if ((sint16) u6_pick_rec >= 0)
      *tk_member = (sint16) u6_pick_rec;
    view_manager->u6_set_033a();
    return true;
  }
  View *lv = view_manager->u6_logical_view();
  const int size = game->get_party()->get_party_size();
  int m = view_manager->u6_oob >= 0 ? (int) view_manager->u6_oob : lv ? (int) lv->get_party_member_num() : 0; // (04B3 kept)
  const sint16 b6b3 = (sint16) u6_pick_rec;
  if (b6b3 >= 0)
    m = b6b3;
  const sint8 solo = player->u6_solo_member(); // 0x13A6E-0x13A79: with 033A set 04B3 = 2CC3 first
  if (solo >= 0 && solo < size)
    m = solo;
  if (m >= size) {
    // [U6 orig] plan 109 §513 W6-1b-2b-1: 04B3 = m past the roster - the panel 0x1D4DA / 0x1E2B5 reads ds:3533 + m and
    // ds:3236 + 0xE m. Taken when those bytes are modelled (ViewManager::u6_oob_panel); else a named stop (no effect)
    std::string why;
    const bool ok = game_type_u6() && !game->is_new_style() && u6_raw_view_known(v, m, why);
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6RAWPANEL 04B3 %d past the roster: %s\n", m, ok ? "taken" : why.c_str()); // (test only)
    if (!ok)
      return false;
    view_manager->u6_oob = (sint16) m;
    view_manager->u6_set_logical(v);
    view_manager->u6_set_033a();
    v->Redraw(); // (an already shown panel is drawn anew at 0x13A67)
    return true;
  }
  v->u6_set_solo_clamp_off(true);
  v->set_party_member((uint8) m);
  v->u6_set_solo_clamp_off(false);
  view_manager->u6_set_logical(v);
  view_manager->u6_set_033a();
  return true;
}

/* [U6 orig] 0x17134: 0492 = 0 (the focus cleared - an idle one ends, a pending prompt keeps its command with no cursor),
 * then 0x171B7: 04C0 = 0x91, 04B3 = 0, 033A = 1 */
void Event::u6_raw_party_view() {
  if (mode == EQUIP_MODE)
    u6_focus_clear();
  else if (mode == INPUT_MODE || mode == ATTACK_MODE)
    u6_prompt_hide_cursor();
  u6_question_focus = 0;
  view_manager->set_current_view((View *) view_manager->get_party_view()); // (not set_party_mode: no cursor moves)
  view_manager->get_party_view()->set_party_member(0);
  view_manager->u6_set_033a();
}

/* [U6 orig] 0x17178: 04B3 < 8E50 - 1 -> + 1; 0x1715C: 04B3 > 0 -> - 1; then 033A = 1, B6B3 = 0xFFFF (0x1716A-0x1716F);
 * the panel kept (04B3 is the current view's member here); out of bounds nothing */
void Event::u6_raw_member(int d, int *tk_member) {
  View *v = view_manager->u6_logical_view(); // (W6-1b-1b-i: 04C0's view)
  if (!v)
    return;
  if (view_manager->u6_oob >= 0) { // [U6 orig] plan 109 §513 W6-1b-2b-1: 04B3 past the roster (signed compares)
    if (d > 0)
      return;                       // 0x17178: 04B3 < 8E50 - 1 false
    u6_pick_rec = -1;               // 0x1716F
    view_manager->u6_oob_step(v);   // 0x1715C: 04B3 - 1, 033A
    if (tk_member)
      *tk_member = v->get_party_member_num(); // (the read's refresh: the member the step set, inside the roster)
    return;
  }
  const int m = v->get_party_member_num(), size = game->get_party()->get_party_size();
  if (d > 0 ? m >= size - 1 : m <= 0)
    return;
  if (tk_member) { // [U6 orig] 0x17166 / 0x17187, 0x1716A, 0x1716F
    *tk_member = m + d;
    view_manager->u6_set_033a();
    u6_pick_rec = -1;
    return;
  }
  u6_pick_rec = -1;
  view_manager->u6_set_033a();
  v->set_party_member((uint8)(m + d));
}

/* [U6 orig] plan 109 §513 W6-1b-1b-i: inside 0x2F969's wait (04C0 = 0x9E, 033A already raised by its panel) a code
 * 0x17099 handles is done in place, then 0x1735E -> 0x13A67 and the wait reads on. Done: 149 / 150 (the page over the
 * panel), 0x91 (04C0 = 0x91, member 0), 0x93 / 0x94, 0x99 / 0x9A (04C0's member), 0xA6; the others (W6-1b-2..6) taken
 * with no effect. false: not 0x17099's - the caller ends the wait frame (W6-1a). */
bool Event::u6_look_raw(uint16 c) {
  if (c < 0x90 || c > 0xA9 || c == 0x97 || c == 0x98 || (c >= 0x9B && c <= 0x9E) || c == 0xA1)
    return false;
  PartyView *party_view = view_manager->get_party_view();
  switch (c) {
    case 0x95:
    case 0x96:
      u6_raw_page(c == 0x96);
      break;
    case 0x91: // 0x17134 -> 0x171B7 (0492 = 0: no focus during the wait)
      view_manager->u6_set_logical((View *) party_view);
      party_view->set_party_member(0);
      view_manager->u6_set_033a();
      break;
    case 0x93:
    case 0x94:
      party_view->u6_raw_scroll(c == 0x93 ? -1 : 1);
      view_manager->u6_set_033a();
      break;
    case 0x99:
    case 0x9A:
      u6_raw_member(c == 0x99 ? 1 : -1);
      break;
    case 0x9F: // W6-1b-3a: up / E709 = B6B3 (no 04C0 / 033A of their own; 0x13A67 below as 033A stands)
      u6_raw_up();
      break;
    case 0xA0:
      u6_raw_root((sint16) u6_pick_rec);
      break;
    case 0xA7: // W6-1b-4a
    case 0xA8:
      u6_raw_ready(c == 0xA7);
      break;
    case 0xA9: { // [U6 orig] W6-1b-6b-3: 0x17109 returns 2CC5 - 0x2F969's wait ends (the caller ends this frame); unless 2CC5 is
      // 0x82 / 0x89 / 0xAA ds:0578 is left: in a nested wait the outer 0x17099 reads on and takes it (0x8E) - that frame ends
      // too, the latch spent; otherwise the loop's next read takes it ("what?")
      CommandBar *lcb = game->get_command_bar();
      const sint8 pa = lcb ? lcb->get_selected_action() : -1;
      const int lc = pa < 0 ? 0xFF : 0x81 + pa;
      if (lc != 0x82 && lc != 0x89 && lc != 0xAA) {
        PortraitView *lpv = view_manager->get_portrait_view();
        if (lpv && lpv->u6_depth() >= 2)
          lpv->u6_end_frame(); // (the inner frame here; the caller ends the outer one)
        else
          u6_latch_pending = true;
      }
      return false;
    }
    case 0x90: // W6-1b-2a': 04C0 = 0x90 / 0x92, 04B3 by B6B3 (past the roster without solo: no effect yet, W6-1b-2b)
    case 0x92:
      if (!u6_raw_view(c == 0x90 ? (View *) view_manager->get_actor_view() : (View *) view_manager->get_inventory_view()))
        return true;
      break;
    default:
      break;
  }
  u6_look_refresh();
  return true;
}

/* [U6 orig] 0x13A67 inside the Look wait: 033A set -> 2CC3's solo slot (View::set_party_member's clamp), then by 04C0:
 * 0x9E -> 0x2F969(roster[04B3]) - a nested Look with its own wait frame (the frame's end does 0x13AD7-0x13AE0); 0x91 ->
 * 0x1D25C over the panel; then 033A = 0. (0x90 / 0x92 are not reached here before W6-1b-2.) */
void Event::u6_look_refresh() {
  if (!view_manager->u6_033a_pending())
    return;
  U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_PANEL); // plan 113s S3c-1: 0x13A6E
  PortraitView *pv = view_manager->get_portrait_view();
  View *lv = view_manager->u6_logical_view();
  if (lv == (View *) pv) {
    const sint8 solo = player->u6_solo_member(); // 0x13A6E-0x13A79: 04B3 = 2CC3 when set
    if (solo >= 0 && solo < (sint8) game->get_party()->get_party_size() && solo != (sint8) pv->get_party_member_num())
      pv->set_party_member((uint8) solo);
    Actor *a = game->get_party()->get_actor(pv->get_party_member_num());
    if (a) {
      display_look_portrait(a); // the fill, its 033A, a new frame (04C0 0x9E kept in it)
      return;
    }
  } else if (lv == (View *) view_manager->get_party_view() || lv == (View *) view_manager->get_actor_view()
             || lv == (View *) view_manager->get_inventory_view()) {
    view_manager->u6_over_prepare(lv); // 0x1D25C / 0x1D4DA / 0x1E2B5's state; the Look panel stays the widget
    pv->u6_set_over(lv);
    pv->Redraw();
  }
  view_manager->u6_clear_033a();
}

/* [U6 orig] plan 109 §513 W6-1a: a raw code 0x80..0xFF from 0x16399 (the BIOS character).
 * - a line input (0x1737A takes 0x20..0x7E) or a Y / N loop (0x17099 until Y / N) drops it;
 * - a target prompt reads it once (Attack 0x2DB5F, Get / Drop / Move / Talk / Look / Use 0x14251): 0x8E selects at the
 *   cursor (Enter), anything else is an unmapped key there ("what?\n" 0x2DBA5 / 0x142BB; Drop's "Location: " ignores the
 *   code and uses B6AF / B6B1, -1 after an inventory pick 0x15747 - as ESC) - nuvie's wrong-key path (cancelAction);
 * - the key redirections (KEYINPUT_MODE: the spell letters take 0x41..0x5A only, 16399.c 118-171) drop it (the Cast
 *   icon's list "other key" route is W6-1a-2);
 * - otherwise 0x13C64 tries 0x13CBD (letters), the digits, 0x140B6: 0x81..0x8A run Attack / Cast / Talk / Look / Get /
 *   Drop / Move / Use / Rest / Combat without the letters' setup (0x13CE9-0x13E5D) - the icons' path
 *   (CommandBar::try_selected_action); 0x8F Pass (0x14395, the handler of space / ESC); 0xAA "Save game? " (0x1430E);
 *   anything else "what?\n" and the focus cleared (13C64.c 45-50). */
void Event::u6_raw_code(uint16 c) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_KEY); // plan 113s S3
  // (0x90..0xA9 that 0x17099 handles itself, table cs:0x170D5, take the W6-1b route before this - 0x97 / 0x98 / 0x9B..0x9E /
  // 0xA1 are its default and go on)
  if (c >= 0x90 && c <= 0xA9 && c != 0x97 && c != 0x98 && !(c >= 0x9B && c <= 0x9E) && c != 0xA1)
    return;
  // [U6 orig] plan 109 §513 W6-1c-1: 0x80 with no focus reaches 0x13C64 -> 0x1411E: player_move 0x2787E(ds:B6D9) - the
  // last direction input, as an arrow key walks (Event::move writes B6D9 back the same); with a focus / a prompt the cursor
  // moves inside 0x16399 (W6-1c-2: no effect yet)
  if (c == 0x80) {
    if ((mode == MOVE_MODE || u6_idle_party()) && !cursor_mode && u6_b6d9 >= 0 && u6_b6d9 < 8)
      move(u6_dir_step_x[u6_b6d9], u6_dir_step_y[u6_b6d9]);
    else if (mode == EQUIP_MODE || mode == INPUT_MODE || mode == ATTACK_MODE)
      u6_raw_direction_key(); // W6-1c-2: a focus / a target prompt moves its cursor inside 0x16399, as the direction key
    return;
  }
  if (scroll->is_input_open() || mode == KEYINPUT_MODE)
    return;
  if (mode != MOVE_MODE && mode != EQUIP_MODE) {
    if (c == 0x8E)
      doAction();
    else
      keybinder->handle_wrong_key_pressed();
    return;
  }
  if (c >= 0x81 && c <= 0x8A) {
    game->get_command_bar()->try_selected_action((sint8)(c - 0x81)); // (the idle focus kept, §220d)
    return;
  }
  if (mode == EQUIP_MODE && c != 0xAA) // (0xAA: 0x1430E's N keeps it, plan 113a)
    cancelAction(); // (the idle panel focus cleared: 0x16125(0) / 13C64.c 49)
  if (c == 0x8F) {
    cancelAction(); // MOVE_MODE: Player::pass, as space
    return;
  }
  if (c == 0xAA) {
    if (game->is_armageddon()) { // [U6 orig] 0x1430E: ds:033D set - no text, 0x145DD (the prompt, plan 113a)
      scroll->command_prompt();
      return;
    }
    u6_key_question(0xAA);
    return;
  }
  keybinder->handle_wrong_key_pressed();
}

/* [U6 orig] plan 113a: 0x1412A "Exit to DOS?" (Ctrl-E, Ctrl-Q, Alt-X) and 0x14358 "Restore game? " (Ctrl-R): 0x17099 until
 * Y / N, "%c\n"; N: 0x145DD, the prompt. (At the command prompt only: u6_at_command_prompt.) */
void Event::u6_key_question(uint8 c) {
  if (mode != MOVE_MODE && mode != EQUIP_MODE)
    return;
  u6_question_focus = mode != EQUIP_MODE ? 0 : cursor_mode ? 1 : view_manager->get_inventory_view()->get_show_cursor() ? 2 : 3;
  scroll->display_string(c == 0xAA ? "Save game? " : c == 0x12 ? "Restore game? " : "Exit to DOS?");
  active_alt_code = c == 0xAA ? c : 0x1000 | c;
  get_scroll_input("yn", false); // (0x17099 until Y / N)
}

/* The answer's "%c\n". N goes to 0x145DD: an idle focus (0492) stays; Y of Save / Restore clears it (0x145C5, 0x149D7). */
void Event::u6_question_end(bool yes) {
  active_alt_code = 0;
  if (mode == EQUIP_MODE && u6_question_focus == 1) { // (the input mode took nuvie's cursors)
    cursor_mode = true;
    map_window->set_show_cursor(true);
  } else if (mode == EQUIP_MODE && u6_question_focus == 2) {
    view_manager->get_inventory_view()->set_show_cursor(true);
    view_manager->get_inventory_view()->grab_focus();
  }
  if ((yes || !u6_question_focus) && mode == EQUIP_MODE) // (0: 0x17134 cleared it during the question)
    cancelAction();
  scroll->display_string("\n");
}

int Event::u6_alt_digit(SDL_Keycode k) {
  char d = 0;
  if (k >= SDLK_0 && k <= SDLK_9) d = (char)('0' + (k - SDLK_0));
  else if (k >= SDLK_KP_1 && k <= SDLK_KP_9) d = (char)('1' + (k - SDLK_KP_1));
  else if (k == SDLK_KP_0) d = '0';
  if (!d)
    return -1;
  u6_tk_drop_alt();
  if (alt_code_len < 3) alt_code_str[alt_code_len++] = d;
  alt_code_str[alt_code_len] = '\0';
  if (alt_code_len == 3) {
    const uint16 c = (uint16)strtol(alt_code_str, NULL, 10);
    clear_alt_code(); // (W6-1b-1b-i: the code is routed by the caller - u6_look_raw pages for 149 / 150)
    return c ? c : 1;
  }
  return 0;
}

// [U6 orig] plan 109 §513 4b-3o3: 0x17099 of a Cast spell's target (04BE 1) or direction read. (nuvie's gumps take the input: not waiting.)
bool Event::u6_cast_reading() const {
  return mode == INPUT_MODE && last_mode == CAST_MODE && magic
      && (magic->is_waiting_for_location() || magic->is_waiting_for_obj() || magic->is_waiting_for_direction())
      && !game->user_paused() && !view_manager->gumps_are_active();
}

void Event::u6_cast_read_poll() {
  if (u6_cast_reading())
    view_manager->u6_ptext_wait_cell();
}

void Event::u6_raw_page(bool down) {
  InventoryView *iv = view_manager->get_inventory_view();
  InventoryWidget *w = iv ? iv->get_inventory_widget() : NULL;
  if (!w)
    return;
  view_manager->u6_window = 0xB6BE;
  const uint32 skipped = w->u6_row_offset() * 4, shown = w->u6_shown_count();
  bool ok = down ? skipped + 4 < shown : skipped > 3;
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST raw page %s: 07CE %u E6F6 %u %s\n", down ? "down" : "up", skipped, shown, ok ? "paged" : "refused");
  if (!ok) {
    u6_cast_read_poll(); // (0xB6BE stays: the read's next 0x154AE is there)
    return;
  }
  w->u6_set_row(w->u6_row_offset() + (down ? 1 : -1));
  if (view_manager->u6_latent_1df45_hang(true, "page"))
    return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3j: 0x1E45A / 0x1E48E's 0x1DF45 in the latent state hangs at the first glyph cell (inventory view only)
  w->Redraw();
  view_manager->u6_redraw_1df45_ungated();
  view_manager->u6_window = 0xB6D0;
}

void Event::alt_code_input(const char *in) {
  ActorManager *am = game->get_actor_manager();
  Actor *a = am->get_actor((uint8) strtol(in, NULL, 10));
  static string teleport_string = "";
  static Obj obj;
  uint8 a_num = 0;
  switch (active_alt_code) {
    case 0x1005:   // [U6 orig] plan 113a: 0x1415A - Y ends the game
    case 0x1012: { // [U6 orig] plan 113a: 0x14385 - Y: 0x149D7
      const bool yes = in && (in[0] == 'y' || in[0] == 'Y'), leave = active_alt_code == 0x1005;
      u6_question_end(yes);
      if (yes && leave) {
        game->quit();
        break;
      }
      if (yes) {
        close_gumps();
        game->get_save_manager()->u6_restore();
      }
      scroll->command_prompt();
      break;
    }
    case 0xAA: { // [U6 orig] plan 109 §513 W6-1a: 0x1430E's answer
      const bool yes = in && (in[0] == 'y' || in[0] == 'Y');
      u6_question_end(yes);
      if (yes)
        game->get_save_manager()->quiet_save(0); // (0x14EDF prints nothing)
      scroll->command_prompt(); // (plan 113a: 0x14627's "\n%s:\n%>")
      break;
    }
    case 300: // show NPC portrait (FIXME: should be show portrait number)
      if (a) {
        am->print_actor(a); //print actor debug info
        display_portrait(a);
      }
      scroll->display_string("\n");
      active_alt_code = 0;
      break;

    case 301: // Show Midgame graphics
      game->get_script()->call_play_midgame_sequence((uint16) strtol(in, NULL, 10));
      scroll->display_string("\n");
      active_alt_code = 0;
      break;

    case 400: // talk to NPC (FIXME: get portrait and inventory too)
      a_num = (uint8) strtol(in, NULL, 10);
      if (a_num == 0 || !game->get_converse()->start(a_num)) {
        scroll->command_prompt();
      }
      active_alt_code = 0;
      break;

/*        case 214:
            alt_code_teleport(in); //teleport player & party to location string
            scroll->command_prompt();
            active_alt_code = 0;
            break;
*/

    case 214: // teleport player & party to location string
      teleport_string += " ";
      teleport_string += in;
      ++alt_code_input_num;
      if (alt_code_input_num == 1) {
        if (game->get_game_type() == NUVIE_GAME_U6)
          scroll->display_string("\n<uai>: ");
        else
          scroll->display_string("\ny: ");
        get_scroll_input(NULL, true, false, false);
      } else if (alt_code_input_num == 2) {
        if (game->get_game_type() == NUVIE_GAME_U6)
          scroll->display_string("\n<zi>: ");
        else
          scroll->display_string("\nz: ");
        get_scroll_input(NULL, true, false, false);
      } else {
        alt_code_teleport(teleport_string.c_str());
        scroll->command_prompt();
        teleport_string = "";
        alt_code_input_num = 0;
        active_alt_code = 0;
      }
      break;

    case 314: // teleport player & party to selected location
      if (strtol(in, NULL, 10) != 0)
        alt_code_teleport_menu((uint32) strtol(in, NULL, 10));
      if (strtol(in, NULL, 10) == 0 || alt_code_input_num > 2) {
        scroll->command_prompt();
        alt_code_input_num = 0;
        active_alt_code = 0;
      }
      break;

    case 414: // teleport player & party to NPC location
      if (actor_exists(a))
        alt_code_teleport_to_person((uint32) strtol(in, NULL, 10));
      scroll->display_string("\n\n");
      scroll->display_prompt();
      active_alt_code = 0;
      break;

    case 500: // control/watch anyone
      if (!actor_exists(a)) {
        scroll->display_string("\n\n");
      } else if (!a->is_alive()) {
        scroll->display_string("\n");
        scroll->display_string(a->get_name(true));
        scroll->display_string(" is dead\n\n");
      } else {
        player->set_actor(a);
        player->set_mapwindow_centered(true);
        if (!game->is_new_style())
          view_manager->set_inventory_mode(); // reset inventoryview
        if (game->get_party()->contains_actor(player->get_actor())) {
          in_control_cheat = false;
          uint8 member_num = game->get_party()->get_member_num(player->get_actor());
          if (!game->is_new_style())
            view_manager->get_inventory_view()->set_party_member(member_num);
        } else {
          in_control_cheat = true;
          if (!game->is_new_style())
            view_manager->get_inventory_view()->set_actor(player->get_actor());
        }
        game->get_party()->update_light_sources();
        scroll->display_string("\n\n");
      }
      scroll->display_prompt();
      active_alt_code = 0;
      break;

    case 501: // resurrect npc
    {
      if (!actor_exists(a)) {
        // Do nothing. It already prints a message
      } else if (a->is_alive()) {
        scroll->display_string("\n");
        scroll->display_string(a->get_name(true));
        scroll->display_string(" is not dead.");
      } else {
        bool failed = true;
        for (int i = 1; i < 8; i++) {
          uint16 newx = U6ObjListBridge::code_rand() % 10 + player->get_actor()->get_x() - 5;
          uint16 newy = U6ObjListBridge::code_rand() % 10 + player->get_actor()->get_y() - 5;
          if (a->move(newx, newy, player->get_actor()->get_z())) {
            failed = false;
            MapCoord res_loc(newx, newy, player->get_actor()->get_z());
            a->resurrect(res_loc);
          }
        }
        if (failed) // No location found. Resurrect anyway.
          a->resurrect(player->get_actor()->get_location());
      }
      scroll->display_string("\n\n");
      scroll->display_prompt();
      active_alt_code = 0;
      break;
    }
    case 456: // polymorph
      if (alt_code_input_num == 0) {
        obj.obj_n = strtol(in, NULL, 10);
        scroll->display_string("\nNpc number? ");
        get_scroll_input();
        ++alt_code_input_num;
      } else {
        a->morph(obj.obj_n);
        scroll->display_string("\nMorphed!\n\n");
        scroll->display_prompt();
        alt_code_input_num = 0;
        active_alt_code = 0;
      }
      break;
  }
}

/* Get an alt-code from `cs' and use it.
 */
void Event::alt_code(const char *cs) {
  uint16 c = (uint16) strtol(cs, NULL, 10);
  // [U6 orig] plan 109 §513 C3-1b: Alt+149 / Alt+150 are the BIOS characters 0x95 / 0x96 (39C2C.c 39-45) - 0x17099's
  // cases 149 / 150 page the inventory with no test (IDA 0x17199 / 0x171A4)
  if (game_type_u6() && !game->is_new_style() && (c == 149 || c == 150)) {
    u6_raw_page(c == 150);
    return;
  }
  // [U6 orig] plan 109 §513 W6-1a: any Alt + 128..255 is that BIOS character, a raw code for 0x16399 / 0x17099 / 0x13C64 (the
  // tables 0x13CBD / 0x140B6). 213..215 are nuvie's codes for the original's 0xD5..0xD7; nuvie's 216 / 222 act only with
  // the cheats enabled (the original has no 0xD8 / 0xDE: "what?")
  if (game_type_u6() && !game->is_new_style() && c >= 128 && c <= 255 && c != 213 && c != 214 && c != 215
      && !((c == 216 || c == 222) && game->are_cheats_enabled())) {
    u6_raw_code(c);
    return;
  }
  if (mode != MOVE_MODE && !u6_idle_party()) // [U6 orig] 0x140B6 also dispatches 0xD5..0xD7 on party
    return;
  player->u6_past_stop("an Alt code");
  switch (c) {
    case 300: // display portrait by number
      scroll->display_string("Portrait? ");
      get_scroll_input();
      active_alt_code = c;
      break;

    case 301: // display midgame sequence
      scroll->display_string("Midgame? ");
      get_scroll_input();
      active_alt_code = c;
      break;

    case 400: // talk to anyone (FIXME: get portrait and inventory too)
      scroll->display_string("Npc number? ");
      get_scroll_input();
      active_alt_code = c;
      break;

    case 500: // control/watch anyone
      if (player->is_in_vehicle()
          || game->get_party()->is_in_combat_mode()) {
        if (player->is_in_vehicle())
          display_not_aboard_vehicle(false);
        else
          scroll->display_string("\nNot while in combat mode!\n\n");
        scroll->display_prompt();
        active_alt_code = 0;
        break;
      }
      scroll->display_string("Npc number? ");
      get_scroll_input();
      active_alt_code = c;
      break;

    case 501: // resurrect npc
      if (player->is_in_vehicle()) {
        display_not_aboard_vehicle(false);
        scroll->display_prompt();
        active_alt_code = 0;
        break;
      }
      scroll->display_string("Npc number? ");
      get_scroll_input();
      active_alt_code = c;
      break;

    case 456: // polymorph
      scroll->display_string("Object number? ");
      get_scroll_input();
      active_alt_code = c;
      break;

    case 213:alt_code_infostring();
      active_alt_code = 0;
      break;

/*        case 214:
            scroll->display_string("Location: \n",2);
            scroll->display_string(" ",0);
            get_scroll_input();
            active_alt_code = c;
            break;
*/
    case 214:
      // [U6 orig] 0x14501: aboard is ds:2C54 == ds:8E50 (Player::u6_aboard, plan 109i-42 §210)
      if (game->get_game_type() == NUVIE_GAME_U6 ? player->u6_aboard() : player->is_in_vehicle()) {
        if (game->get_game_type() == NUVIE_GAME_U6)
          scroll->display_string("\n<nat uail abord wip!>\n");
        else
          display_not_aboard_vehicle();
        if (scroll->u6_window_style())
          scroll->command_prompt(); // [U6 orig] plan 128: 0x14516 -> 0x145DD, the others' turns after a refusal too
        else
          scroll->display_prompt();
        active_alt_code = 0;
      } else {
        if (game->get_game_type() == NUVIE_GAME_U6)
          scroll->display_string("\n<gotu eks>: ");
        else
          scroll->display_string("\ngoto x: ");
        get_scroll_input(NULL, true, false, false);
        active_alt_code = c;
      }
      break;

    case 215:
      //clock->advance_to_next_hour();
      if(!game->get_script()->call_advance_time(60)) { active_alt_code = 0; break; }
      // [U6 orig] plan 109 schedule S6d-2: 0x1459B - 0x13305(0x3C), then ds:17A1 = 1, 0x2A3BA, ds:17A1 = 0
      if(game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::sched_live_on() && U6ObjListBridge::get()->active())
      {
        U6ObjListBridge::get()->sched_f17a1 = 1;
        U6ObjListBridge::get()->sched_pass_live();
        U6ObjListBridge::get()->sched_f17a1 = 0;
      }
      scroll->display_string(clock->get_time_string());
      scroll->command_prompt();
      game->time_changed();
      active_alt_code = 0;
      break;

    case 216:scroll->display_string(clock->get_time_string());
      scroll->command_prompt();
      active_alt_code = 0;
      break;
    case 222: {
      bool ethereal = !game->is_ethereal();
      game->set_ethereal(ethereal);
      game->get_party()->set_ethereal(ethereal);
      const char *message = ethereal ? "Party desolidifies!\n\n" : "Party solidifies!\n\n";
      scroll->message(message);
      break;
    }
    case 314: // teleport player & party to selected location
      if (player->is_in_vehicle()) {
        display_not_aboard_vehicle();
        active_alt_code = 0;
      } else {
        alt_code_teleport_menu(0);
        active_alt_code = c;
      }
      break;

    case 414: // teleport player & party to NPC location
      if (player->is_in_vehicle()) {
        display_not_aboard_vehicle();
        active_alt_code = 0;
        break;
      }
      scroll->display_string("Npc number? ");
      get_scroll_input();
      active_alt_code = c;
      break;

    case 600: // map editor
      view_manager->open_mapeditor_view();
      active_alt_code = 0;
      break;

    default: // attempt to handle the altcode with lua script.
      Game::get_game()->get_script()->call_handle_alt_code(c);
      scroll->display_prompt();
      break;
  }
}

bool Event::alt_code_teleport(const char *location_string) {
  char *next_num;
  uint16 x, y, z;

  if (!location_string || !strlen(location_string))
    return false;

  x = strtol(location_string, &next_num, 16);
  y = strtol(next_num, &next_num, 16);
  z = strtol(next_num, &next_num, 16);

  if ((x == 0 && y == 0) || z > 5)
    return false;
  if (game->get_game_type() == NUVIE_GAME_U6) {
    player->u6_teleport(x, y, z); // [U6 orig] the coordinate cheat 0x1458F: 0x18668(0) (plan 109i-42-1)
    if (U6ObjListBridge::get()->active() && !player->u6_aboard())
      U6ObjListBridge::get()->music_select(); // [U6 orig] plan 109i-42 §274: then 09A8 (0x14594)
  } else
    player->move(x, y, z, true);

  // This is a bit of a hack but we would like to update the music when teleporting.
  game->get_party()->update_music();

  return true;
}

// changed to show time instead of date (SB-X)
void Event::alt_code_infostring() {
  char buf[24]; // kkhhmmxxxyyyz
  uint8 karma;
  uint8 hour;
  uint8 minute;
  uint16 x, y;
  uint8 z;

  karma = player->get_karma();
  player->get_location(&x, &y, &z);

  hour = clock->get_hour();
  minute = clock->get_minute();

  sprintf(buf, "%02d%02d%02d%03X%03X%x", karma, hour, minute, x, y, z);

  scroll->display_string(buf);
  scroll->display_string("\n");
  new PeerEffect((x - x % 8) - 18, (y - y % 8) - 18, z); // wrap to chunk boundary, and center
  // in 11x11 MapWindow
}

/* Move player to NPC location. */
bool Event::alt_code_teleport_to_person(uint32 npc) {
  ActorManager *actor_manager = game->get_actor_manager();
  MapCoord actor_location = actor_manager->get_actor(npc)->get_location();
  // [U6 orig] plan 109i-42-2b-3: nuvie's own cheat - U6 takes the original's teleport 0x18668(0), as the coordinate cheat
  if (game->get_game_type() == NUVIE_GAME_U6)
    player->u6_teleport(actor_location.x, actor_location.y, actor_location.z);
  else
    player->move(actor_location.x, actor_location.y, actor_location.z, true);
  if (!actor_manager->toss_actor(player->get_actor(), 2, 2))
    actor_manager->toss_actor(player->get_actor(), 4, 4);
  return (true);
}

/* Display teleport destinations, get input. */
void Event::alt_code_teleport_menu(uint32 selection) {
  static uint8 category = 0;
  const char *teleport_dest = "";
  if (alt_code_input_num == 0) // select category
  {
    if (game->get_game_type() == NUVIE_GAME_U6) {
      scroll->display_string("\nLazy Teleporters' Menu!\n");
      scroll->display_string(" 1) Cities\n");
      scroll->display_string(" 2) Major Areas\n");
      scroll->display_string(" 3) Shrines\n");
      scroll->display_string(" 4) Gargoyles\n");
      scroll->display_string(" 5) Dungeons\n");
      scroll->display_string(" 6) More Dungeons\n");
      scroll->display_string(" 7) Other\n");
      scroll->display_string("Category? ");
      get_scroll_input("01234567");
    } else if (game->get_game_type() == NUVIE_GAME_SE) {
      scroll->display_string("\nLazy Teleporters' Menu!\n");
      scroll->display_string(" 1) Villages\n");
      scroll->display_string(" 2) More Villages\n");
      scroll->display_string(" 3) S. Places\n");
      scroll->display_string(" 4) Resources\n");
      scroll->display_string(" 5) Teleport Pads\n");
      scroll->display_string(" 6) Caves\n");
      scroll->display_string(" 7) Myrm. Holes\n");
      scroll->display_string("Category? ");
      get_scroll_input("01234567");
    }
  } else if (alt_code_input_num == 1) // selected category, select location
  {
    category = selection;
    scroll->display_string("\n");
    if (game->get_game_type() == NUVIE_GAME_U6) {
      switch (selection) {
        case 1:scroll->display_string("Cities\n");
          scroll->display_string(" 1) Britain\n");
          scroll->display_string(" 2) Trinsic\n");
          scroll->display_string(" 3) Yew\n");
          scroll->display_string(" 4) Minoc\n");
          scroll->display_string(" 5) Moonglow\n");
          scroll->display_string(" 6) Jhelom\n");
          scroll->display_string(" 7) Skara Brae\n");
          scroll->display_string(" 8) New Magincia\n");
          if (!game->is_new_style())
            scroll->display_string(" 9) Buc's Den\n");
          else
            scroll->display_string(" 9) Buccaneer's Den\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 2:scroll->display_string("Major Areas\n");
          scroll->display_string(" 1) Cove\n");
          scroll->display_string(" 2) Paws\n");
          scroll->display_string(" 3) Serpent's Hold\n");
          scroll->display_string(" 4) Empath Abbey\n");
          scroll->display_string(" 5) Lycaeum\n");
          scroll->display_string(" 6) Library\n");
          scroll->display_string(" 7) Sutek's Island\n");
          scroll->display_string(" 8) Stonegate\n");
          scroll->display_string(" 9) The Codex\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 3:scroll->display_string("Shrines\n");
          scroll->display_string(" 1) Honesty\n");
          scroll->display_string(" 2) Compassion\n");
          scroll->display_string(" 3) Valor\n");
          scroll->display_string(" 4) Justice\n");
          scroll->display_string(" 5) Sacrifice\n");
          scroll->display_string(" 6) Honor\n");
          scroll->display_string(" 7) Humility\n");
          scroll->display_string(" 8) Spirituality\n");
          scroll->display_string("Location? ");
          get_scroll_input("012345678");
          break;
        case 4:scroll->display_string("Gargoyles\n");
          if (!game->is_new_style())
            scroll->display_string(" 1) Hall\n");
          else
            scroll->display_string(" 1) Hall of Knowledge\n");
          scroll->display_string(" 2) Singularity\n");
          scroll->display_string(" 3) King's Temple\n");
          scroll->display_string(" 4) Tomb of Kings\n");
          scroll->display_string(" 5) Hythloth\n");
          scroll->display_string(" 6) Control\n");
          scroll->display_string(" 7) Passion\n");
          scroll->display_string(" 8) Diligence\n");
          scroll->display_string("Location? ");
          get_scroll_input("012345678");
          break;
        case 5:scroll->display_string("Dungeons\n");
          scroll->display_string(" 1) Ant Mound\n");
          if (!game->is_new_style())
            scroll->display_string(" 2) Buc's Cave\n");
          else
            scroll->display_string(" 2) Buccaneer's Cave\n");
          scroll->display_string(" 3) Covetous\n");
          scroll->display_string(" 4) Crypts\n");
          scroll->display_string(" 5) Cyclops Cave\n");
          scroll->display_string(" 6) Deceit\n");
          scroll->display_string(" 7) Despise\n");
          scroll->display_string(" 8) Destard\n");
          if (!game->is_new_style())
            scroll->display_string(" 9) Heftimus's\n");
          else
            scroll->display_string(" 9) Heftimus's Cave\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 6:scroll->display_string("More Dungeons\n");
          scroll->display_string(" 1) Hero's Hole\n");
          scroll->display_string(" 2) Hythloth\n");
          scroll->display_string(" 3) Pirate Cave\n");
          scroll->display_string(" 4) Sewers\n");
          scroll->display_string(" 5) Shame\n");
          scroll->display_string(" 6) Spider Cave\n");
          scroll->display_string(" 7) Sutek's Island\n");
          scroll->display_string(" 8) Swamp Cave\n");
          scroll->display_string(" 9) Wrong\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 7:scroll->display_string("Other\n");
          scroll->display_string(" 1) Iolo's Hut\n");
          scroll->display_string(" 2) Lumberjack\n");
          scroll->display_string(" 3) Saw Mill\n");
          scroll->display_string(" 4) Thieves Guild\n");
          scroll->display_string(" 5) Wisps\n");
          scroll->display_string(" 6) Dagger Isle\n");
          scroll->display_string(" 7) Shipwreck\n");
          scroll->display_string(" 8) Phoenix\n");
          scroll->display_string("Location? ");
          get_scroll_input("012345678");
          break;
      }
    } else if (game->get_game_type() == NUVIE_GAME_SE) {
      switch (selection) {
        case 1:scroll->display_string("Villages\n");
          scroll->display_string(" 1) Barako\n");
          scroll->display_string(" 2) Kurak\n");
          scroll->display_string(" 3) Pindiro\n");
          scroll->display_string(" 4) Yolaru\n");
          scroll->display_string(" 5) Tichticatl\n");
          scroll->display_string(" 6) Jukari\n");
          scroll->display_string(" 7) Disquiqui\n");
          scroll->display_string(" 8) Barrab\n");
          scroll->display_string(" 9) Urali\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 2:scroll->display_string("More Villages\n");
          scroll->display_string(" 1) Haakur\n");
          scroll->display_string(" 2) Sakkhra\n");
          scroll->display_string(" 3) Old Pindiro\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123");
          break;
        case 3:scroll->display_string("Special Places\n");
          scroll->display_string(" 1) Laboratory\n");
          scroll->display_string(" 2) Drum Hill\n");
          scroll->display_string(" 3) Topuru's Isle\n");
          scroll->display_string(" 4) Gem Stand\n");
          if (!game->is_new_style())
            scroll->display_string(" 5) Thunderer\n");
          else
            scroll->display_string(" 5) Thunderer Peak\n");
          scroll->display_string(" 6) Great Mesa\n");
          scroll->display_string(" 7) Kotl City\n");
          scroll->display_string(" 8) Disq. Tyran.\n");
          scroll->display_string(" 9) Silverback\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 4:scroll->display_string("Resources\n");
          scroll->display_string(" 1) Sulphur Pits\n");
          scroll->display_string(" 2) Tar Pits\n");
          scroll->display_string(" 3) Pot.Nitrate\n");
          scroll->display_string(" 4) Yucca Plants\n");
          scroll->display_string(" 5) Bamboo\n");
          scroll->display_string(" 6) River Banks\n");
          scroll->display_string(" 7) Corn Stalks\n");
          scroll->display_string(" 8) Blue Stone\n");
          scroll->display_string("Location? ");
          get_scroll_input("012345678");
          break;
        case 5:scroll->display_string("Teleport Pads\n");
          scroll->display_string(" 1) Barako\n");
          scroll->display_string(" 2) Dead Pad\n");
          if (!game->is_new_style())
            scroll->display_string(" 3) K./Y.\n");
          else
            scroll->display_string(" 3) Kurak/Yolaru\n");
          scroll->display_string(" 4) Nahuatla\n");
          scroll->display_string(" 5) Jukari\n");
          scroll->display_string(" 6) Disquiqui\n");
          scroll->display_string(" 7) Barrab\n");
          scroll->display_string(" 8) Sakkhra\n");
          scroll->display_string(" 9) Hub\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 6:scroll->display_string("Caves\n");
          scroll->display_string(" 1) Spider\n");
          scroll->display_string(" 2) Jukari Ritual\n");
          scroll->display_string(" 3) Silverback\n");
          scroll->display_string(" 4) Fritz\n");
          scroll->display_string(" 5) Urali Spirit\n");
          scroll->display_string(" 6) Urali Chief\n");
          scroll->display_string(" 7) To Urali\n");
          scroll->display_string(" 8) From Urali\n");
          scroll->display_string(" 9) Denys\n");
          scroll->display_string("Location? ");
          get_scroll_input("0123456789");
          break;
        case 7:scroll->display_string("Myrmidex Holes\n");
          if (!game->is_new_style())
            scroll->display_string(" 1) S of Disq.\n");
          else
            scroll->display_string(" 1) S of Disquiqui\n");
          if (!game->is_new_style())
            scroll->display_string(" 2) W of G. Mesa\n");
          else
            scroll->display_string(" 2) W of Great Mesa\n");
          scroll->display_string(" 3) W of Hub\n");
          if (!game->is_new_style())
            scroll->display_string(" 4) E of Drum H.\n");
          else
            scroll->display_string(" 4) E of Drum Hill\n");
          scroll->display_string(" 5) SW of Kurak\n");
          scroll->display_string(" 6) Old Pindiro\n");
          scroll->display_string(" 7) S of Pindiro\n");
          scroll->display_string("Location? ");
          get_scroll_input("01234567");
          break;
      }
    }
  } else if (alt_code_input_num == 2) // selected location, teleport
  {
    if (game->get_game_type() == NUVIE_GAME_U6) {
      switch (category) {
        case 1:
          if (selection == 1) // Britain
            teleport_dest = "133 1a3 0";
          else if (selection == 2) // Trinsic
            teleport_dest = "19b 2e2 0";
          else if (selection == 3) // Yew
            teleport_dest = "ec a7 0";
          else if (selection == 4) // Minoc
            teleport_dest = "254 63 0";
          else if (selection == 5) // Moonglow
            teleport_dest = "38a 203 0";
          else if (selection == 6) // Jhelom
            teleport_dest = "a0 36b 0";
          else if (selection == 7) // Skara Brae
            teleport_dest = "54 203 0";
          else if (selection == 8) // New Magincia
            teleport_dest = "2e3 2ab 0";
          else if (selection == 9) // Buc's Den
            teleport_dest = "246 274 0";
          break;
        case 2:
          if (selection == 1) // Cove
            teleport_dest = "223 163 0";
          else if (selection == 2) // Paws
            teleport_dest = "198 264 0";
          else if (selection == 3) // Serpent's Hold
            teleport_dest = "22e 3bc 0";
          else if (selection == 4) // Empath Abbey
            teleport_dest = "83 db 0";
          else if (selection == 5) // Lycaeum
            teleport_dest = "37b 1a4 0";
          else if (selection == 6) // Library
            teleport_dest = "37b 1b4 0";
          else if (selection == 7) // Sutek's Island
            teleport_dest = "316 3d4 0";
          else if (selection == 8) // Stonegate
            teleport_dest = "25f 11d 0";
          else if (selection == 9) // The Codex
            teleport_dest = "39b 354 0";
          break;
        case 3:
          if (selection == 1) // Honesty
            teleport_dest = "3a7 109 0";
          else if (selection == 2) // Compassion
            teleport_dest = "1f7 168 0";
          else if (selection == 3) // Valor
            teleport_dest = "9f 3b1 0";
          else if (selection == 4) // Justice
            teleport_dest = "127 28 0";
          else if (selection == 5) // Sacrifice
            teleport_dest = "33e a6 0";
          else if (selection == 6) // Honor
            teleport_dest = "147 339 0";
          else if (selection == 7) // Humility
            teleport_dest = "397 3a8 0";
          else if (selection == 8) // Spirituality
            teleport_dest = "18 16 1";
          break;
        case 4:
          if (selection == 1) // Hall of Knowledge
            teleport_dest = "7f af 5";
          else if (selection == 2) // Temple of Singularity
            teleport_dest = "7f 37 5";
          else if (selection == 3) // Temple of Kings
            teleport_dest = "7f 50 5";
          else if (selection == 4) // Tomb of Kings
            teleport_dest = "7f 9 4";
          else if (selection == 5) // Hythloth exit
            teleport_dest = "dc db 5";
          else if (selection == 6) // Shrine of Control
            teleport_dest = "43 2c 5";
          else if (selection == 7) // Shrine of Passion
            teleport_dest = "bc 2c 5";
          else if (selection == 8) // Shrine of Diligence
            teleport_dest = "6c dc 5";
          break;
        case 5:
          if (selection == 1) // Ant Mound
            teleport_dest = "365 bb 0";
          else if (selection == 2) // Buc's Cave
            teleport_dest = "234 253 0";
          else if (selection == 3) // Covetous
            teleport_dest = "273 73 0";
          else if (selection == 4) // Crypts
            teleport_dest = "364 15a 0";
          else if (selection == 5) // Cyclops Cave
            teleport_dest = "b9 1b5 0";
          else if (selection == 6) // Deceit
            teleport_dest = "3c4 136 0";
          else if (selection == 7) // Despise
            teleport_dest = "16D 10a 0";
          else if (selection == 8) // Destard
            teleport_dest = "11c 292 0";
          else if (selection == 9) // Heftimus's
            teleport_dest = "84 35b 0";
          break;
        case 6:
          if (selection == 1) // Hero's Hole
            teleport_dest = "15c 32a 0";
          else if (selection == 2) // Hythloth
            teleport_dest = "3b4 3a4 0";
          else if (selection == 3) // Pirate Cave
            teleport_dest = "2c3 342 0";
          else if (selection == 4) // Sewers
            teleport_dest = "123 17a 0";
          else if (selection == 5) // Shame
            teleport_dest = "eb 19b 0";
          else if (selection == 6) // Spider Cave
            teleport_dest = "5c fb 0";
          else if (selection == 7) // Sutek's Island
            teleport_dest = "316 3d4 0";
          else if (selection == 8) // Swamp Cave
            teleport_dest = "263 16c 0";
          else if (selection == 9) // Wrong
            teleport_dest = "1f4 53 0";
          break;
        case 7:
          if (selection == 1) // Iolo's Hut
            teleport_dest = "c3 e8 0";
          else if (selection == 2) // Lumberjack (Yew)
            teleport_dest = "b2 94 0";
          else if (selection == 3) // Saw Mill (Minoc)
            teleport_dest = "2a4 65 0";
          else if (selection == 4) // Thieves Guild
            teleport_dest = "233 25e 0";
          else if (selection == 5) // Wisps
            teleport_dest = "a5 115 0";
          else if (selection == 6) // Dagger Island
            teleport_dest = "3a9 d3 0";
          else if (selection == 7) // Shipwreck
            teleport_dest = "1aa 3a6 0";
          else if (selection == 8) // Phoenix
            teleport_dest = "76 46 3";
          break;
      }
    } else if (game->get_game_type() == NUVIE_GAME_SE) {
      // Modifications needed when collision working
      // Currently NPC's end in 'bad spots' on some locations
      switch (category) {
        case 1:
          if (selection == 1) // Barako
            teleport_dest = "153 d1 0";
          else if (selection == 2) // Kurak
            teleport_dest = "19c 11a 0";
          else if (selection == 3) // Pindiro
            teleport_dest = "244 7f 0";
          else if (selection == 4) // Yolaru
            teleport_dest = "24b 142 0";
          else if (selection == 5) // Tichticatl
            teleport_dest = "242 22f 0";
          else if (selection == 6) // Jukari
            teleport_dest = "2ad 331 0";
          else if (selection == 7) // Disquiqui
            teleport_dest = "17d 228 0";
          else if (selection == 8) // Barrab
            teleport_dest = "f3 27a 0";
          else if (selection == 9) // Urali
            teleport_dest = "3e5 157 0";
          break;
        case 2:
          if (selection == 1) // Haakur
            teleport_dest = "34d 28e 0";
          else if (selection == 2) // Sakkhra
            teleport_dest = "6c 25e 0";
          else if (selection == 3) // Old Pindiro
            teleport_dest = "18e 2f 0";
          break;
        case 3:
          if (selection == 1) // Laboratory
            teleport_dest = "1db 18a 0";
          else if (selection == 2) // Drum Hill
            teleport_dest = "216 1c8 0";
          else if (selection == 3) // Topuru's Isle
            teleport_dest = "10e b9 0";
          else if (selection == 4) // Gem Stand
            teleport_dest = "a9 1e4 0";
          else if (selection == 5) // Thunderer Peak
            teleport_dest = "d8 192 0";
          else if (selection == 6) // Great Mesa
            teleport_dest = "c2 210 0";
          else if (selection == 7) // Kotl City ??? Approx
            teleport_dest = "bd 1c9 0";
          else if (selection == 8) // Disq. Tyran.
            teleport_dest = "1a6 249 0";
          else if (selection == 9) // Silverback
            teleport_dest = "110 49 0";
          break;
        case 4:
          if (selection == 1) // Sulphur Pits
            teleport_dest = "2da 2bb 0";
          else if (selection == 2) // Tar Pits
            teleport_dest = "1c3 150 0";
          else if (selection == 3) // Pot.Nitrate
            teleport_dest = "2dd 19e 0";
          else if (selection == 4) // Yucca Plants
            teleport_dest = "19f 115 0";
          else if (selection == 5) // Bamboo
            teleport_dest = "2fe 23e 0";
          else if (selection == 6) // River Banks
            teleport_dest = "253 5e 0";
          else if (selection == 7) // Corn Stalks
            teleport_dest = "18b 221 0";
          else if (selection == 8) // Blue Stone
            teleport_dest = "a8 259 0";
          break;
        case 5:
          if (selection == 1) // Barako
            teleport_dest = "178 ac 0";
          else if (selection == 2) // Dead Pad
            teleport_dest = "198 1e 0";
          else if (selection == 3) // Kurak/Yolaru
            teleport_dest = "216 11d 0";
          else if (selection == 4) // Nahuatla
            teleport_dest = "26b 259 0";
          else if (selection == 5) // Jukari
            teleport_dest = "2ba 306 0";
          else if (selection == 6) // Disquiqui
            teleport_dest = "171 25b 0";
          else if (selection == 7) // Barrab
            teleport_dest = "ce 26a 0";
          else if (selection == 8) // Sakkhra
            teleport_dest = "67 266 0";
          else if (selection == 9) // Hub
            teleport_dest = "b8 1c6 0";
          break;
        case 6:
          if (selection == 1) // Spider
            teleport_dest = "389 2ed 0";
          else if (selection == 2) // Jukari Ritual
            teleport_dest = "3a1 34d 0";
          else if (selection == 3) // Silverback
            teleport_dest = "123 45 0";
          else if (selection == 4) // Fritz
            teleport_dest = "1f1 4d 0";
          else if (selection == 5) // Urali Spirit
            teleport_dest = "3bc ec 0";
          else if (selection == 6) // Urali Chief
            teleport_dest = "3db 19e 0";
          else if (selection == 7) // To Urali
            teleport_dest = "2ad 176 0";
          else if (selection == 8) // From Urali
            teleport_dest = "335 15e 0";
          else if (selection == 9) // Denys
            teleport_dest = "2d5 19e 0";
          break;
        case 7:
          if (selection == 1) // S of Disquiqui
            teleport_dest = "15e 277 0";
          else if (selection == 2) // W of Great Mesa
            teleport_dest = "8d 1fc 0";
          else if (selection == 3) // W of Hub
            teleport_dest = "8d 1ca 0";
          else if (selection == 4) // E of Drum Hill
            teleport_dest = "27b 1d3 0";
          else if (selection == 5) // SW of Kurak
            teleport_dest = "173 14f 0";
          else if (selection == 6) // Old Pindiro
            teleport_dest = "189 45 0";
          else if (selection == 7) // S of Pindiro
            teleport_dest = "257 dc 0";
          break;
      }
    }
    if (strlen(teleport_dest)) {
      scroll->display_string("\n(");
      scroll->display_string(teleport_dest);
      scroll->display_string(")\n");
      alt_code_teleport(teleport_dest);
    }
  }
  ++alt_code_input_num;
}

void Event::wait() {
  if (!ignore_timeleft)
    SDL_Delay(TimeLeft());
}

//Protected

inline Uint32 Event::TimeLeft() {
  static Uint32 next_time = 0;
  Uint32 now;

  now = clock->get_ticks();
  if (fps_counter == 60) {
    fps_counter = 0;
    float fps = 1000 / ((float) (now - fps_timestamp) / 60);
    //printf("FPS: %f %d\n", fps, (uint32)(now - fps_timestamp));
    fps_counter_widget->setFps(fps);
    fps_timestamp = now;
  } else
    fps_counter++;

  if (next_time <= now) {
    next_time = now + NUVIE_INTERVAL;
    return (0);
  }
  Uint32 delay = next_time - now;
  next_time += NUVIE_INTERVAL;
  return (delay);
}

void Event::toggleFpsDisplay() {
  if (fps_counter_widget->Status() == WIDGET_VISIBLE)
    fps_counter_widget->Hide();
  else
    fps_counter_widget->Show();
  if (!game->is_new_style())
    game->get_gui()->force_full_redraw();
}

void Event::quitDialog() {
  GUI_Widget *quit_dialog;
  if (mode == MOVE_MODE || mode == EQUIP_MODE) {
    map_window->set_looking(false);
    map_window->set_walking(false);
    showingDialog = true;

    close_gumps();
    uint16 x_off = game->get_game_x_offset();
    uint16 y_off = game->get_game_y_offset();

    x_off += (game->get_game_width() - 170) / 2;
    y_off += (game->get_game_height() - 80) / 2;
    quit_dialog = (GUI_Widget *) new GUI_YesNoDialog(gui,
                                                     x_off,
                                                     y_off,
                                                     170,
                                                     80,
                                                     "Do you want to Quit",
                                                     (GUI_CallBack *) this,
                                                     (GUI_CallBack *) this);

    gui->AddWidget(quit_dialog);
    gui->lock_input(quit_dialog);
  }

  return;
}

void Event::saveDialog() {
  close_gumps();

  SaveManager *save_manager = game->get_save_manager();
  if (mode == EQUIP_MODE)
    cancelAction();
  if (mode == MOVE_MODE) {
    map_window->set_looking(false);
    map_window->set_walking(false);
    save_manager->create_dialog();
  }
  return;
}

void Event::gameMenuDialog() {
  if (mode == MOVE_MODE && !view_manager->gumps_are_active()) {
    showingDialog = true;
    map_window->set_looking(false);
    map_window->set_walking(false);
    gamemenu_dialog = new GameMenuDialog((GUI_CallBack *) this);
    gui->AddWidget(gamemenu_dialog);
    gui->lock_input(gamemenu_dialog);
#ifdef HAVE_JOYSTICK_SUPPORT
    keybinder->set_enable_joy_repeat(false);
#endif
  } else
    cancelAction();
}

uint16 Event::callback(uint16 msg, CallBack *caller, void *data) {
  GUI_Widget *widget;

  switch (msg) // Handle callback from quit dialog.
  {
    case YESNODIALOG_CB_YES : showingDialog = false;
      game->get_gui()->unlock_input();
      return GUI_QUIT;
    case YESNODIALOG_CB_NO : widget = (GUI_Widget *) data;
      widget->Delete();

      showingDialog = false;
      if (gamemenu_dialog != NULL)
        gui->lock_input(gamemenu_dialog);
      else
        game->get_gui()->unlock_input();
      return GUI_YUM;
    case GAMEMENUDIALOG_CB_DELETE : showingDialog = false;
      gamemenu_dialog = NULL;
#ifdef HAVE_JOYSTICK_SUPPORT
      keybinder->set_enable_joy_repeat(true);
#endif
      return GUI_YUM;
  }

  return GUI_PASS;
}

/* Switch to solo mode.
 */
void Event::solo_mode(uint32 party_member) {
  Actor *actor = player->get_party()->get_actor(party_member);

  if (game->user_paused())
    return;
  player->u6_past_stop("solo mode");

  if (!actor)
    return;

  bool u6 = game->get_game_type() == NUVIE_GAME_U6;
  if (!u6 && player->is_in_vehicle())
    return;

  // [U6 orig] the solo key (0x13C64, plan 109i-42 ds2CC4): an unfit member (status & 0x16, corpser flag, charmed)
  // "fails to respond" first, then aboard "Not while aboard ship!" (0x315), then "Not in combat mode!" (0x435)
  if (u6 && Party::u6_unfit(actor))
    scroll->display_fmt_string("%s fails to respond.\n", actor->get_name());
  else if (u6 && player->u6_aboard()) // [U6 orig] 0x13F8F: ds:2C54 == ds:8E50 (plan 109i-42 §210)
    scroll->display_string("Not while aboard ship!\n");
  else if (player->get_party()->is_in_combat_mode())
    scroll->display_string("Not in combat mode!\n");
  else if (u6 || player->set_solo_mode(actor)) {
    // [U6 orig] plan 126 G10: 0x13AE6(k) with k == ds:2C54 returns at once (0x13AF1) - no refresh, no redraw
    const bool changed = !u6 || (player->u6_cast_win ? player->u6_cast_sel : player->u6_selected_slot()) != (int)party_member;
    if (u6)
      player->get_party()->u6_solo_mode(party_member); // ds:2CC4 restore / snapshot, WT 1 -> 0, selection, WT 2
    if (u6 && view_manager->get_current_view() != (View *)view_manager->get_party_view())
      view_manager->u6_set_033a(); // [U6 orig] plan 109 §513 2b-4a: 0x14066-0x1406E - 033A = 1 unless the party list (0x91)
    scroll->display_string("Solo mode\n");
    if (u6) u6_erase_any(); // [U6 orig] plan 109 S14b-4: 0x1408B - before the panel shows the new member (033A redraw later)
    if (u6) u6_focus_clear(); // [U6 orig] plan 109 S14d: 0x14090 - 0492 0 after the solo command
    player->set_mapwindow_centered(true, changed || in_control_cheat);
    if (!u6)
      actor->set_worktype(0x02); // Player
    if (in_control_cheat)
      game->get_party()->update_light_sources();
    in_control_cheat = false;

    if (game->is_new_style()) {// do nothing for now
    } else if (view_manager->get_current_view() == view_manager->get_inventory_view())
      view_manager->get_inventory_view()->set_party_member(party_member);
    else if (view_manager->get_current_view() == view_manager->get_actor_view())
      view_manager->get_actor_view()->set_party_member(party_member);
  }
  scroll->command_prompt();
}

/* Switch to party mode. */
bool Event::party_mode() {
  bool was_in_control_cheat; // go in party mode no matter what (we know are we not in combat or vehicle)
  MapCoord leader_loc;
  player->u6_past_stop("party mode");
  if (in_control_cheat) {
    in_control_cheat = false;
    was_in_control_cheat = true;
    view_manager->set_party_mode();
    game->get_party()->update_light_sources();
  } else
    was_in_control_cheat = false;
  Actor *actor = player->get_party()->get_actor(0);
  assert(actor); // there must be a leader

  if (game->user_paused() && !was_in_control_cheat) // don't return if died in control cheat
    return false;

  bool u6 = game->get_game_type() == NUVIE_GAME_U6;
  // [U6 orig] 0x13E84: ds:2C54 == ds:8E50 (Player::u6_aboard, plan 109i-42 §210)
  if (u6 ? player->u6_aboard() : player->is_in_vehicle()) {
    if (!u6)
      return false;
    scroll->display_string("Not while aboard ship!\n"); // [U6 orig] 0x13E84 -> 0x141B8 (plan 109i-41a-2)
    scroll->command_prompt();
    return false;
  }

  bool success = false;
  leader_loc = actor->get_location();
  // [U6 orig] 0x13E9A..0x13F15 (plan 109i-41a-2): every member within 8 of the centre ds:2C56/2C58 on both axes
  // (signed, no level test); then "Party mode" and 0x13B62
  bool here = was_in_control_cheat;
  if (u6 && !here) {
    MapCoord c = u6_centre_loc();
    Party *party = player->get_party();
    here = true;
    for (int i = 0; i < party->get_party_size() && here; i++) {
      Actor *m = party->get_actor(i);
      here = abs((int)c.x - (int)m->get_x()) <= 8 && abs((int)c.y - (int)m->get_y()) <= 8;
    }
  } else if (!here)
    here = player->get_party()->is_at(leader_loc, 6);

  if (player->get_party()->is_in_combat_mode())
    scroll->display_string("Not in combat mode!\n");
  else if (here) {
    if (u6) {
      success = true;
      scroll->display_string("Party mode\n");
      const bool changed = (player->u6_cast_win ? player->u6_cast_sel : player->u6_selected_slot()) != 0; // plan 126 G10 (0x13AF1)
      player->get_party()->u6_party_mode();
      player->set_mapwindow_centered(true, changed || was_in_control_cheat);
      u6_focus_clear(); // [U6 orig] plan 109 S14d: 0x13F35-0x14090 (04BE 0, 0492 0) after the success
    } else if (player->set_party_mode(player->get_party()->get_actor(0))) {
      success = true;
      scroll->display_string("Party mode\n");
      player->set_mapwindow_centered(true);
    }
  } else
    scroll->display_string("Not everyone is here.\n");
  scroll->command_prompt();
  return success;
}

/* Switch to or from combat mode. */
bool Event::toggle_combat() {
  Party *party = player->get_party();
  bool combat_mode = !party->is_in_combat_mode();

  bool u6 = game->get_game_type() == NUVIE_GAME_U6;
  // [U6 orig] 0x14178: "Not in solo mode!\n" (ds:2CC3 >= 0); in combat "Break off combat!\n" with no aboard test;
  // aboard "Not while aboard ship!\n" (the one aboard text) only when beginning; then the prompt 0x145DD (plan 45)
  if (!player->in_party_mode()) {
    scroll->display_string(u6 ? "Not in solo mode!\n" : "Not in solo mode.\n");
    scroll->command_prompt();
  } else if ((u6 ? player->u6_aboard() : party->is_in_vehicle()) && !(u6 && party->is_in_combat_mode())) { // 0x141AF (§210)
    if (u6) {
      scroll->display_string("Not while aboard ship!\n");
      scroll->command_prompt();
    } else
      display_not_aboard_vehicle();
  } else if (in_control_cheat) {
    scroll->display_string("\nNot while using control cheat!\n");
    scroll->command_prompt();
  } else if(u6 && !combat_mode && party->is_in_combat_mode()) {
    // [U6 orig] 'Break off combat' 0x141A7 runs the party-mode reset 0x2B1AC, which keeps the selected member
    // (ds:2C54) and the centre; the command's end 0x145FD runs actor_update_all, whose fix-up 0x2A8DA (0x2AB83)
    // brings control back to roster slot 0 when that one is fit (plan 109i-41a-1b-2)
    party->u6_party_mode_reset();
  } else if(u6 && combat_mode)
    party->u6_combat_entry(); // [U6 orig] "Begin combat!" (0x22E) then 0x2B0B8 (0x141D9)
  else
    party->set_in_combat_mode(combat_mode);

  if (party->is_in_combat_mode() == combat_mode) {
    if (combat_mode)
      scroll->display_string("Begin combat!\n");
    else {
      scroll->display_string("Break off combat!\n");
      if(u6)
        {
         // [U6 orig] 0x145FD: actor_update_all (its fix-up first) before the prompt (plan 109i-41a-1b-2)
         scroll->command_prompt();
         game->get_actor_manager()->startActors(); // (the new window style too)
         return true;
        }
      player->set_actor(party->get_leader_actor()); // return control to leader
      player->set_mapwindow_centered(true); // center mapwindow
    }
    scroll->command_prompt();

    return true;
  }

  return false;
}

/* Make actor wear an object they are holding. */
bool Event::ready(Obj *obj, Actor *actor) {
  if (!actor)
    actor = game->get_actor_manager()->get_actor(obj->x);
  bool readied = false;

  if (game->user_paused())
    return (false);

  Actor *holder = obj->get_actor_holding_obj();
  // [U6 orig] plan 109 §513 2c-1 stage 3d: 0x1E69B also readies a record of E70D's actor shown (Pickpocket's target)
  if (game->get_game_type() == NUVIE_GAME_U6 && holder && (holder->is_in_party() || u6_e70d_shown_holder(holder)) && !obj->is_readied()
      && !(obj->obj_n == OBJ_U6_TORCH && obj->frame_n != 0)) // an unreadied lit torch: not in the original (plan 31)
    return u6_ready(obj);

  scroll->display_fmt_string("Ready-%s\n", obj_manager->look_obj(obj, false));
  float obj_weight = obj_manager->get_obj_weight(obj, OBJ_WEIGHT_INCLUDE_CONTAINER_ITEMS,
                                                 OBJ_WEIGHT_DO_SCALE, OBJ_WEIGHT_EXCLUDE_QTY);
  float equip_weight = actor->get_inventory_equip_weight() + obj_weight;
  float total_weight = actor->get_inventory_weight();

  if (obj->get_actor_holding_obj() != actor)
    total_weight += obj_weight;

  if ((actor->get_strength() < equip_weight
      || actor->get_strength() * 2 < total_weight) && !game->using_hackmove())
    scroll->display_string("\nToo heavy!\n");
    // perform READY usecode
  else if (actor->can_ready_obj(obj) && usecode->has_readycode(obj) && (usecode->ready_obj(obj, actor) == false)) {
    scroll->display_string("\n");
    scroll->display_prompt();
    return (obj->is_readied()); // handled by usecode
  } else if (obj->is_in_container() && obj->get_actor_holding_obj() != actor
      && !Game::get_game()->get_map_window()->can_get_obj(actor, obj->get_container_obj()))
    scroll->display_string("\nCan't reach it\n");
  else if (!(readied = actor->add_readied_object(obj))) {
    if (actor->get_object_readiable_location(obj) == ACTOR_NOT_READIABLE)
      scroll->display_string("\nCan't be readied!\n");
    else
      scroll->display_string("\nNo place to put!\n");
  }
  scroll->display_string("\n");
  scroll->display_prompt();
  return (readied);
}

/* [U6 orig] Ready 0x1E69B for an object a party member holds (plan 28 24), from the inventory view (code 0xA7) or
 * the doll. The holder O is both the displayed actor and the first actor above the record in the original. Order:
 * "Ready-" + name; 0x1D766 class -1 -> "Can't be readied!"; weight byte + the holder's readied weight bytes
 * (E6F4, 16-bit) > STR * 10 (signed) -> "Too heavy!"; the slot (hands first-free, two-handed both, rings either -
 * the same choices as E6E4's 2/5 and 3/6 rules) taken -> "No place to put!"; else 0x1B59D(0x18, O, r), then the
 * invisibility ring sets O's flag 0x02 and the storm cloak ds:2C69 = 0x14 (0x1E863-0x1E884). No movement cost.
 * The amulet of submission (0x4C) is refused by 0x1B59D without a word (ds:065A clear). A torch readies a new record
 * taken from its stack (plan 31, 0x1E7EC). */
/* plan 109 §513 2c-1 stage 3d: the holder is E70D's actor while the inventory view shows it (classic U6) */
bool Event::u6_e70d_shown_holder(Actor *holder) {
  InventoryView *iv = view_manager->get_inventory_view();
  if (game_type_u6() && holder && iv && view_manager->get_current_view() == (View *)iv && iv->u6_oob_root() == holder)
    return true; // [U6 orig] plan 109 §513 W6-1b-2b-1: 0x1E2B5's root E709 with 04B3 past the roster - not a member's either
  return game_type_u6() && holder && iv && view_manager->get_current_view() == (View *)iv && iv->u6_e70d_shown()
      && holder == view_manager->u6_e70d_actor();
}

/* [U6 orig] plan 109 §513 C2a-2: 0x1B59D(0x18, root, r) / 0x1A968's readied record when the cache allowed a slot nuvie's
 * live slots refuse - out of any bag to the holder's inventory head, readied without a slot, the slots rebuilt (§153) */
void Event::u6_ready_slotless(Actor *h, Obj *o) {
  if (o->is_in_container() || !o->is_in_inventory())
    h->inventory_add_object(o, NULL, false);
  h->u6_inventory_to_front(o);
  o->readied();
  h->rebuild_readied_slots();
}

/* [U6 orig] plan 109 §513 W6-1b-4a: roster[04B3] - the member of 04C0's view (with E70D shown: the inventory view's member) */
Actor *Event::u6_member_04b3() {
  if (view_manager->u6_oob >= 0) { // [U6 orig] plan 109 §513 W6-1b-2b-1: roster[04B3] past the roster = ds:3533 + N (A)
    uint8 r;
    if (!view_manager->u6_ds_byte((uint16)(0x3533 + view_manager->u6_oob), r)) {
      if (getenv("U6_SCROLL_TRACE"))
        fprintf(stderr, "U6OOB roster[04B3] %d not modelled (stop)\n", view_manager->u6_oob); // (test only)
      return NULL;
    }
    return game->get_actor_manager()->get_actor(r);
  }
  View *lv = view_manager->u6_logical_view();
  return lv ? player->get_party()->get_actor(lv->get_party_member_num()) : NULL;
}

/* [U6 orig] plan 109 §513 W6-1b-2b-2b: Ready 0x1E69B / Unready 0x1E988 with 04B3 = N past the roster (A = roster[N]), predicted
 * before any output from the state the code reads next (no cache / object change here):
 * - the class-8 byte write ds:E6F9 + N (Ready: live slots, a readiable class whose weight passes, class 8 with cache slots 2 and
 *   5 empty - 1E69B.c 31-42; Unready: not the amulet, live slots, class 8 - 1E988.c 17-27): stop when that byte is not modelled
 *   (ViewManager::u6_e6f9_n_modelled);
 * - a write to E709's bytes (N 0x10 / 0x11) that changes E709: a named stop (the panel would show another root - staged);
 * - the end 0x1E272(A) (Ready: the chosen cached slot free - the amulet too - or, without live slots, a non-amulet nuvie can
 *   ready; Unready: always, 1E988.c 41) reads roster[N] again: with a torch from N 0x15 (a record word's byte) a named stop.
 *   (2b-2b-2: the end keeps E709 - Event::u6_end_1e272 - so E709 != A needs no stop) */
bool Event::u6_oob_gate(Obj *obj, Actor *h, Actor *a, bool ready) {
  const int n = view_manager->u6_oob;
  const int cls = U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n);
  const bool slots = view_manager->u6_slots_live();
  const bool amulet = obj->obj_n == OBJ_U6_AMULET_OF_SUBMISSION;
  bool will_write = false, will_end = true;
  if (ready) {
    uint16 e6f4 = 0; // (as u6_ready: the cache in the classic mode, else the readied direct children's weight bytes)
    if (view_manager->u6_cache_classic())
      e6f4 = view_manager->u6_cache_e6f4();
    else if (U6LList *inv = h->get_inventory_list())
      for (U6Link *link = inv->start(); link != NULL; link = link->next)
        if (U6ObjListBridge::get()->inventory_weight_readied((Obj *)link->data))
          e6f4 = (uint16)(e6f4 + obj_manager->get_obj_weight_unscaled(((Obj *)link->data)->obj_n));
    will_end = false;
    if (cls != 0xFFFF && !((sint16)(uint16)(obj_manager->get_obj_weight_unscaled(obj->obj_n) + e6f4) > (sint16)(a->get_strength() * 10))) {
      if (slots) {
        const int c2 = view_manager->u6_cache_slot(2), c5 = view_manager->u6_cache_slot(5), c3 = view_manager->u6_cache_slot(3);
        int s = cls;
        if (cls == 8) { if (c2 != 0) s = 2; else if (c5 != 0) s = 5; else { s = 2; will_write = true; } }
        else if (cls == 2 && c2 != 0 && c5 == 0) s = 5;
        else if (cls == 5 && c5 != 0 && c2 == 0) s = 2;
        else if (cls == 9) s = c3 == 0 ? 3 : 6;
        will_end = will_write || view_manager->u6_cache_slot(s) == 0;
      } else
        will_end = !amulet && h->can_ready_obj(obj);
    }
  } else
    will_write = !amulet && slots && cls == 8;
  const uint8 v = ready ? 1 : 0;
  char why[96]; why[0] = '\0';
  // [U6 orig] plan 109 §513 R2b-2c-4: Unready's class-8 store with 04B3 0x5CB (1E988.c 24) writes ECC4 lo := 0 - in the latent state
  // already 0 (the refresh store 0x1E435 that made it; ECC4 only at start-up 0x3789A): no change, Unready goes on to its 0x1E272. Ready's
  // 1 would change the driver pointer: still a stop
  const bool onto0 = !ready && will_write && n == 0x5CB && view_manager->u6_text_pair_frozen();
  if (onto0 && getenv("U6_SCROLL_TRACE"))
    fprintf(stderr, "U6OOB unready %d: write ds:ECC4 = 0 onto 0 (latent)\n", n); // (test only)
  if (will_write && !onto0 && !view_manager->u6_e6f9_n_modelled(n, v))
    snprintf(why, sizeof(why), "write ds:%04X = %d not modelled", (unsigned)((0xE6F9 + n) & 0xFFFF), v);
  else if (will_end && n >= 0x15 && obj->obj_n == OBJ_U6_TORCH)
    // the end reads roster[04B3] again (1E69B.c 87, 1E988.c 41); from N 0x15 that byte is a record word's (ds:3548..), and a torch
    // splits / merges / deletes records here - A at the end not predicted
    snprintf(why, sizeof(why), "a torch with roster byte ds:%04X in the record words", (unsigned)(0x3533 + n));
  else if (will_write && view_manager->u6_e6f9_n_e709(n, v) != u6_inv_root)
    snprintf(why, sizeof(why), "write ds:%04X = %d changes E709 %d -> %d", (unsigned)((0xE6F9 + n) & 0xFFFF), v, u6_inv_root,
             view_manager->u6_e6f9_n_e709(n, v));
  if (!why[0])
    return true;
  if (getenv("U6_SCROLL_TRACE"))
    fprintf(stderr, "U6OOB %s %d: %s (named stop)\n", ready ? "ready" : "unready", n, why); // (test only)
  return false;
}

/* [U6 orig] plan 109 §513 2b C3a: Drop's 0x30CF8 / Move's 0x31B36 write ds:E6F9 + 04B3 = 0 for a readied class-8 record. With 04B3
 * past the roster: a byte not modelled, or a write changing E709 (N 0x10 / 0x11 - the panel's root afterwards not modelled, as
 * Ready / Unready's gate) -> a named stop (true) before any change */
bool Event::u6_oob_clear_stop(const char *cmd, int n_kept) {
  const int n = n_kept == -2 ? view_manager->u6_oob : n_kept;
  if (!game_type_u6() || n < 0)
    return false;
  if (n_kept != -2 && getenv("U6_SCROLL_TRACE"))
    fprintf(stderr, "U6OOB %s gate n %d (current %d)\n", cmd, n, view_manager->u6_oob); // (test only, R2b-2c-2: the N kept)
  // [U6 orig] plan 109 §513 R2b-2c-1b: Drop's 0x30CF8 with 04B3 0x5CB writes ECC4 lo := 0 - in the latent state already 0 (the
  // refresh store 0x1E435 that made it; ECC4 is written only at start-up 0x3789A): no change, the drop goes on (b32 N5CB: after
  // that write Drop runs to its end, whose 0x1DF45 is the latent model's). R2b-2c-3: Move's 0x31B36 with iVar11 0x5CB (the N kept
  // before its pick, 3151B.c 135 / 214) the same - reached when its actor ds:3533[0x5CB] passes 0x1EE03. (Unready's 0x1EA13: u6_oob_gate, R2b-2c-4)
  if ((!strcmp(cmd, "drop") || !strcmp(cmd, "move")) && n == 0x5CB && view_manager->u6_text_pair_frozen()) {
    if (getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB %s %d: write ds:ECC4 = 0 onto 0 (latent)\n", cmd, n); // (test only)
    return false;
  }
  char why[96]; why[0] = '\0';
  if (!view_manager->u6_e6f9_n_modelled(n, 0))
    snprintf(why, sizeof(why), "write ds:%04X = 0 not modelled", (unsigned)((0xE6F9 + n) & 0xFFFF));
  else if (view_manager->u6_e6f9_n_e709(n, 0) != u6_inv_root)
    snprintf(why, sizeof(why), "write ds:%04X = 0 changes E709 %d -> %d", (unsigned)((0xE6F9 + n) & 0xFFFF), u6_inv_root,
             view_manager->u6_e6f9_n_e709(n, 0));
  if (!why[0])
    return false;
  if (getenv("U6_SCROLL_TRACE"))
    fprintf(stderr, "U6OOB %s %d: %s (named stop)\n", cmd, n, why); // (test only)
  return true;
}

/* [U6 orig] plan 109 §513 W6-1b-2b-2b-2: Ready's / Unready's end 0x1E272(roster[04B3]) (1E69B.c 87, 1E988.c 41): the E70F cells
 * cleared, E6E4 cleared (A < 0x100: a roster byte), 0x1DA30(A) - E6F6 / E6F7 / E6F4, the slots, the two-hand byte at A's roster
 * index - then 0x1DF45 over E709, which none of them writes (IDA: no E709 xref in 0x1E272 / 0x1DA30 / 0x1E69B / 0x1E988): E709's
 * list and top icon, its holder's STR, A's counts / weights / doll. Neither a non-torch Ready (0x1B59D) nor a non-torch Unready
 * writes 033A, so 0x171F4 / 0x171FB's 0x13A67 leaves this panel (1E69B.c 78-80, 1E988.c 30-33; a torch's 0x1AC65 / 0x1A968 may set it). nuvie: the widget's root (E709) kept, the
 * caches from a, the 0x1DF45 redraw (over the stats / Look / Cast list too); the E70F cells cleared (0x1E27E) before it and
 * written by its grid (plan 109 §513 2b) */
void Event::u6_end_1e272(Actor *a, const char *what) {
  view_manager->u6_cache_count(a);
  view_manager->u6_cache_fill(a, NULL, true);
  view_manager->u6_e70f_clear();
  if (view_manager->u6_latent_1df45_hang(true, what))
    return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3e: in the latent state 0x1DF45 hangs at the window's first glyph cell (the inventory view only)
  view_manager->u6_redraw_1df45_ungated();
}

/* [U6 orig] plan 109 §513 F-fade-c1: a command's 0x37940(1, O) - the model's fade; nuvie's own only without the model */
static void u6_cmd_fade(Actor *m)
{
  if (U6ObjListBridge::get()->fade(1, m->get_actor_num()) == 0) {
    AsyncEffect *e = new AsyncEffect(new TileBlackFadeEffect(m, 9, 20));
    e->run();
  }
}

bool Event::u6_ready(Obj *obj) {
  Actor *h = obj->get_actor_holding_obj();
  // [U6 orig] plan 109 §513 3d: 0x1E69B's uVar3 = roster[04B3] - its strength, the ring's flag 2 and 0x37940's square;
  // the record readies on its root actor (h). With E70D shown that is the inventory view's member, not h
  Actor *m = h;
  if (game_type_u6()) { // [U6 orig] W6-1b-4a: always roster[04B3] (a raw 0xA7's stale B6B3 may be another holder's record)
    Actor *member = u6_member_04b3();
    if (!member && view_manager->u6_oob >= 0)
      return false; // plan 109 §513 W6-1b-2b-1: roster[04B3] past the roster not modelled - a named stop before any change
    if (member && view_manager->u6_oob >= 0 && !u6_oob_gate(obj, h, member, true))
      return false; // plan 109 §513 W6-1b-2b-2b: a named stop before any change
    if (member)
      m = member;
  } else if (u6_e70d_shown_holder(h)) {
    Actor *member = player->get_party()->get_actor(view_manager->get_inventory_view()->get_party_member_num());
    if (member)
      m = member;
  }
  bool torch = obj->obj_n == OBJ_U6_TORCH;
  scroll->display_string("Ready-");
  scroll->display_string(torch ? std::string("torch") : u6_name(obj)); // [U6 orig] ds:08CB "torch\n" for 0x5A, else 0x1E6F0 the name alone
  scroll->display_string("\n");
  int cls = U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n);
  uint16 e6f4 = 0; // [U6 orig] 0x1D998 / 0x1DA30: weight bytes of the readied direct children
  U6LList *inv = h->get_inventory_list();
  if (inv)
    for (U6Link *link = inv->start(); link != NULL; link = link->next) {
      Obj *c = (Obj *)link->data;
      if (U6ObjListBridge::get()->inventory_weight_readied(c))
        e6f4 = (uint16)(e6f4 + obj_manager->get_obj_weight_unscaled(c->obj_n));
    }
  if (view_manager->u6_cache_classic())
    e6f4 = view_manager->u6_cache_e6f4(); // [U6 orig] plan 109 §513 C1b: 0x1E72F reads the cache (no recount before it)
  bool readied = false;
  uint16 ring_obj = 0; // plan 109 §513 F-fade-c1
  // [U6 orig] plan 109 §513 C2a-2: 1E69B.c 39-70 - the slot comes from the cache (E6E4..), not the holder's live slots:
  // class 8: E6E8 empty -> E6EE empty ? 2 (E6EE = 1, E6F9[04B3] = 1) : 5, else 2; class 2 over a taken E6E8 with E6EE empty
  // -> 5; class 5 over a taken E6EE with E6E8 empty -> 2; a ring -> E6EA empty ? 3 : 6; the Ready runs only if that slot
  // is 0 ("No place to put!" otherwise). Then the record is readied on its root (0x1B59D / 0x1A968) and the slot written
  const bool slots = view_manager->u6_slots_live();
  int u6s = (int)cls;
  bool u6_free = true;
  // (the choice - and its class-8 marks - runs after the class / weight gates, as 1E69B.c 26-39)
  auto u6_choose = [&]() {
  if (slots && cls != 0xFFFF) {
    const int c2 = view_manager->u6_cache_slot(2), c5 = view_manager->u6_cache_slot(5), c3 = view_manager->u6_cache_slot(3);
    if (cls == 8) {
      if (c2 != 0) u6s = 2;
      else if (c5 != 0) u6s = 5;
      else { u6s = 2; view_manager->u6_cache_set_slot(5, 1); view_manager->u6_cache_set_flag_member(); }
    } else if (cls == 2 && c2 != 0 && c5 == 0) u6s = 5;
    else if (cls == 5 && c5 != 0 && c2 == 0) u6s = 2;
    else if (cls == 9) u6s = c3 == 0 ? 3 : 6;
    u6_free = view_manager->u6_cache_slot(u6s) == 0;
  }
  };
  if (cls == 0xFFFF)
    scroll->display_string("\nCan't be readied!\n");
  else if ((sint16)(uint16)(obj_manager->get_obj_weight_unscaled(obj->obj_n) + e6f4) > (sint16)(m->get_strength() * 10))
    scroll->display_string("\nToo heavy!\n");
  else if ((u6_choose(), false)) {
    // (never taken: the slot choice of the cache, after the gates)
  } else if (obj->obj_n == OBJ_U6_AMULET_OF_SUBMISSION) { // the slot test comes first (0x1E7BB), then 0x1B59D refuses
    if (slots ? !u6_free : h->inventory_get_readied_object(ACTOR_NECK) != NULL)
      scroll->display_string("\nNo place to put!\n");
    else if (slots) {
      // [U6 orig] plan 109 §513 C2a-2: past the slot test 0x1B59D refuses without a word, and Ready goes on - the slot takes
      // its return (the record), E6F6 - 1, then 0x1E272(roster[04B3])
      view_manager->u6_cache_set_slot(u6s, U6ObjListBridge::get()->thing_rec(obj));
      if (game_type_u6() && m && (view_manager->u6_oob >= 0 || (m->is_in_party() && !u6_e70d_shown_holder(h)))) // (W6-1b-2b-1: 0x1E272(A) past the roster)
        u6_end_1e272(m, "ready"); // (W6-1b-4a / 2b-2b-2: 0x1E272(roster[04B3]), E709 kept)
      else {
        view_manager->u6_cache_count_member();
        view_manager->u6_cache_fill_member();
        view_manager->u6_e70f_1e272(); // (plan 109 §513 2b: that 0x1E272's cells, 07CE corrected; no redraw - recorded)
      }
    }
  } else if (torch) {
    // [U6 orig] 0x1E7EC-0x1E82B (plan 31): the stack's count - 1 (0x1AC65 at 0), and a new torch is readied:
    // 0x1A968(A, 1, 0x18, 0x5A) - frame 0, quantity 1, quality 0, flags 0x38 (temporary; nuvie keeps its ok-to-take
    // on inventory objects, see Actor::inventory_add_object)
    if (slots ? !u6_free : !h->can_ready_obj(obj))
      scroll->display_string("\nNo place to put!\n");
    else {
      U6ObjListBridge *bridge = U6ObjListBridge::get();
      bridge->cmd_ready_torch_begin(obj, h);
      bool direct = obj->is_in_inventory() && !obj->is_in_container() && obj->get_actor_holding_obj() == h;
      Obj *t = obj_manager->get_obj_from_stack(obj, 1); // obj itself when it is the last one
      if (t != obj)
        h->inventory_add_object_nostack(t);
      readied = h->add_readied_object(t);
      if (!readied && slots) { u6_ready_slotless(h, t); readied = true; } // C2a-2: the cache allowed it (0x1A968 readies it)
      if (readied && slots)
        view_manager->u6_cache_set_slot(u6s, bridge->obj_record(t));
      if (readied && t == obj && direct)
        h->u6_inventory_to_front(t); // [U6 orig] the last one too: 0x1A968 puts the new record after the actor (§154)
      t->quality = 0;
      t->status = (t->status & (OBJ_STATUS_MASK_GET | OBJ_STATUS_OK_TO_TAKE)) | OBJ_STATUS_TEMPORARY;
      bridge->cmd_ready_torch_end(obj, t, readied);
    }
  } else {
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bridge->cmd_ready_begin(obj, h);
    bool direct = obj->is_in_inventory() && !obj->is_in_container() && obj->get_actor_holding_obj() == h;
    if (slots && !u6_free)
      readied = false; // [U6 orig] plan 109 §513 C2a-2: the cached slot is taken
    else {
      readied = h->add_readied_object(obj);
      if (!readied && slots) { u6_ready_slotless(h, obj); readied = true; direct = false; } // C2a-2: 0x1B59D(0x18) whatever h's live slots
      if (readied && slots)
        view_manager->u6_cache_set_slot(u6s, bridge->thing_rec(obj));
    }
    if (readied && direct)
      h->u6_inventory_to_front(obj); // [U6 orig] 0x1E836 0x1B59D(0x18): the record right after the actor (plan 109i-42 §154)
    bridge->cmd_ready_end(obj, readied);
    if (!readied)
      scroll->display_string("\nNo place to put!\n");
    else if (obj->obj_n == OBJ_U6_INVISIBILITY_RING || obj->obj_n == OBJ_U6_STORM_CLOAK)
      ring_obj = obj->obj_n;   // plan 109 §513 F-fade-c1: after 0x1E853's 0x1E272 below (1E69B.c 84-94)
  }
  if (readied) {
    // [U6 orig] plan 109 §513 W6-1b-4a / 2b-2b-2: 0x1E853 0x1E272(roster[04B3]) - only after a Ready: 0x1DA30(roster[04B3]), 0x1DF45
    // over E709 (07CE kept, E709 kept - Event::u6_end_1e272)
    // (with E70D shown - Pickpocket's loop 0x24235 - nuvie keeps its cache-only end: what that loop redraws after the Ready
    // is W6-1b-4b's)
    if (getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST ready: 0x1E853 0x1E272 refresh\n"); // (F-fade-c1 order check)
    if (game_type_u6() && m && (view_manager->u6_oob >= 0 || (m->is_in_party() && !u6_e70d_shown_holder(h)))) // (W6-1b-2b-1: 0x1E272(A) past the roster)
      u6_end_1e272(m, "ready");
    else {
      view_manager->u6_cache_count_member(); // [U6 orig] plan 109 §513 C1a: 0x1E853 0x1E272(roster[04B3]) - only after a Ready
      view_manager->u6_cache_fill_member(); // (C2a: its slots)
      view_manager->u6_e70f_clear(); // (2b: 0x1E27E)
      view_manager->u6_status_number(true); // [U6 orig] 0x1E852: 0x1E272 (plan 109i-39b2)
      view_manager->u6_e70f_after_status(); // (its 0x1DF45's grid - 07CE corrected on any panel)
    }
  }
  if (ring_obj && m) {
    if (ring_obj == OBJ_U6_INVISIBILITY_RING)
      m->set_invisible(true);
    else
      game->get_clock()->set_timer(GAMECLOCK_TIMER_U6_STORM, 0x14);
    // [U6 orig] 0x37940(1, O) for both (0x1E870 jumps to 0x1E889), O = roster[04B3] - after 0x1E272 (F-fade-c1)
    u6_cmd_fade(m);
  }
  scroll->display_string("\n");
  scroll->display_prompt();
  return readied;
}

/* [U6 orig] Unready 0x1E988 for a readied object a party member holds (plan 28 25), from the doll (code 0xA8).
 * "Unready-" + name; the amulet of submission (0x1E8B6) -> "\n" + "Magical energy prevents you from removing the
 * amulet." + "\n", nothing else; otherwise the slot is cleared, 0x1E937 turns the invisibility ring's flag 0x02 off
 * (even with another such ring on) and the storm cloak's ds:2C69 to 0, both with 0x37940, and the record's state
 * becomes 0x10 where it is (0x1EA53, no relink). Then the screen and the prompt; no movement cost.
 * Torches (plan 31): a lit one burns out (0x1E8B6), an unlit one joins the holder's torch stack (0x1EA1E). */
bool Event::u6_unready(Obj *obj) {
  if (game_type_u6() && U6ObjListBridge::get()->active() && U6ObjListBridge::get()->thing_rec(obj) == 1)
    return false; // [U6 orig] plan 112q: 1E988.c 14 does nothing at all for record 1 (a thing made of the Avatar's record)
  Actor *h = obj->get_actor_holding_obj();
  // [U6 orig] plan 109 §513 3d-2: 0x1E988's uVar1 = roster[04B3] - 0x1E937's ring flag 2 and 0x37940's square; the slot
  // and the state 0x10 stay the holder's. With E70D shown that is the inventory view's member
  Actor *m = h;
  if (game_type_u6()) { // [U6 orig] W6-1b-4a: always roster[04B3]
    Actor *member = u6_member_04b3();
    if (!member && view_manager->u6_oob >= 0)
      return false; // plan 109 §513 W6-1b-2b-1: roster[04B3] past the roster not modelled - a named stop before any change
    if (member && view_manager->u6_oob >= 0 && !u6_oob_gate(obj, h, member, false))
      return false; // plan 109 §513 W6-1b-2b-2b: a named stop before any change
    if (member)
      m = member;
  } else if (u6_e70d_shown_holder(h)) {
    Actor *member = player->get_party()->get_actor(view_manager->get_inventory_view()->get_party_member_num());
    if (member)
      m = member;
  }
  scroll->display_string("Unready-");
  scroll->display_string(u6_name(obj)); // [U6 orig] 0x1E9A0: the name alone (plan 109i-39)
  scroll->display_string("\n");
  bool done = false;
  // [U6 orig] plan 109 §513 C2a-3b: 1E988.c 20-27 - unless 0x1E8B6 refused (the amulet), 0x1E644 clears the record's cached
  // slot (a lit torch's too, after its deletion: the number is compared), class 8 also E6F9[04B3] / E6EE
  if (obj->obj_n != OBJ_U6_AMULET_OF_SUBMISSION)
    view_manager->u6_cache_clear_record(U6ObjListBridge::get()->thing_rec(obj), U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n) == 8,
                                        game_type_u6() && view_manager->u6_oob >= 0 ? view_manager->u6_oob // (W6-1b-2b-1: 04B3 past the roster; the byte below)
                                        : game_type_u6() && view_manager->u6_logical_view() // (W6-1b-4a: E6F9[04B3], 04C0's view's member)
                                          ? view_manager->u6_logical_view()->get_party_member_num()
                                          : view_manager->get_inventory_view()->get_party_member_num(),
                                        game_type_u6() && view_manager->u6_oob >= 0); // (2b-2b: the byte ds:E6F9 + 04B3)
  if (obj->obj_n == OBJ_U6_AMULET_OF_SUBMISSION)
    scroll->display_string("\nMagical energy prevents you from removing the amulet.\n");
  else if (obj->obj_n == OBJ_U6_TORCH && obj->frame_n == 1) {
    u6_burn_out_torch(obj, h); // [U6 orig] 0x1E8B6 (plan 31), no 0x1E937
    done = true;
  } else if (obj->obj_n == OBJ_U6_TORCH) {
    // [U6 orig] 0x1EA1E-0x1EA51 (plan 31): an unlit torch joins O's torch stack, 0x1AC65(r) + 0x1B701(1, 0x5A, O);
    // without one 0x1B701 makes a new record, flags 0x31 (temporary, ok to take). nuvie's list_add_obj merges into
    // the first such stack, keeping obj and freeing that stack: obj takes over the stack's status bits (ok-to-take
    // stays nuvie's, set on every inventory object).
    // [U6 orig] plan 109 §513 3d-3: O is roster[04B3] (1E988.c 28: 0x194C:0AE2(0, 0x5A, uVar1)) - with E70D shown the
    // member: its first direct quality-0 torch (0x19FA2 / 0x19EF7) takes the NPC's (0x17A5 + 0x1B701); with none the
    // original reads flags[-1] = ds:A0AA, actor 255's status byte 9FAB[255]: bit 0x10 takes it too, else 0x1EA53
    // unreadies it where it is (the NPC keeps it, state 0x10)
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    // (the same search for a party holder: its own readied torch counts when its quality byte is 0 - 0x1A968 makes 0)
    Actor *dst = m;
    bool found = false;
    U6LList *ml = m->get_inventory_list();
    for (U6Link *link = ml ? ml->start() : NULL; link != NULL && !found; link = link->next) {
      Obj *e = (Obj *)link->data;
      found = e->obj_n == OBJ_U6_TORCH && e->quality == 0 && (!bridge->dat0656() || !e->is_readied());
    }
    Actor *a255 = game->get_actor_manager()->get_actor(255);
    bool take = found || (a255 && (a255->get_status_flags() & 0x10));
    int model_take = bridge->unready_torch_takes(dst); // with the shadow: the model's chain decides (irregular chains)
    if (model_take >= 0)
      take = model_take == 1;
    bridge->cmd_unready_torch_check(obj, h, dst);
    if (!take) {
      h->remove_readied_object(obj, false); // 0x1EA53: & 0xE7 | 0x10 where it is
      bridge->cmd_unready_torch_end(obj, false);
      done = true;
    } else {
    h->remove_readied_object(obj, false);
    h->inventory_remove_obj(obj, false);
    // (plan 109 §513 R2b-2c-5 K1a: ObjManager::u6_stack2_add sets the flags - a merge keeps the stack's bits, a new record 0x31)
    dst->inventory_add_object(obj, NULL, true);
    bridge->cmd_unready_torch_end(obj, false);
    done = true;
    }
  } else {
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bridge->cmd_unready_check(obj, h); // no transaction: nothing here may add, remove or move an object
    h->remove_readied_object(obj, false);
    bridge->cmd_unready_end(obj);
    done = true;
    if (obj->obj_n == OBJ_U6_INVISIBILITY_RING || obj->obj_n == OBJ_U6_STORM_CLOAK) {
      if (obj->obj_n == OBJ_U6_INVISIBILITY_RING)
        m->set_invisible(false);
      else
        game->get_clock()->set_timer(GAMECLOCK_TIMER_U6_STORM, 0);
      // [U6 orig] 0x1E937's 0x37940(1, O); the original fades before the item's & 0xE7 | 0x10 (1E988.c 20-35) - the fade runs
      // after the bridge's command here (it refuses inside one); neither 0x37940 nor 0x1CB82 reads an inventory record
      // (the area walk skips flags & 0x18) - plan 109 §513 F-fade-c1
      u6_cmd_fade(m);
    }
  }
  if (game_type_u6() && m && (view_manager->u6_oob >= 0 || (m->is_in_party() && !u6_e70d_shown_holder(h)))) { // (E70D shown: as Ready, W6-1b-4b; W6-1b-2b-1: 0x1E272(A) past the roster)
    u6_end_1e272(m, "unready"); // [U6 orig] W6-1b-4a / 2b-2b-2: 0x1EA73 0x1E272(roster[04B3]) - also after a refusal (1E988.c 41), E709 kept
  } else {
  view_manager->u6_cache_count_member(); // [U6 orig] plan 109 §513 C1a: 0x1EA73 0x1E272(roster[04B3]) - also after a refusal (1E988.c 41)
  view_manager->u6_cache_fill_member(); // (C2a: its slots)
  view_manager->u6_e70f_clear(); // (2b: 0x1EA73's 0x1E27E runs after a refusal too - the cells; the redraw stays done-only)
  if (done) {
    view_manager->u6_status_number(true); // [U6 orig] 0x1EA72: 0x1E272 (plan 109i-39b2)
    view_manager->u6_e70f_after_status(); // (its 0x1DF45's grid - 07CE corrected on any panel)
  } else
    view_manager->u6_e70f_1e272(); // (2b: the refusal's 0x1DF45 - 07CE corrected, the cells; no redraw - recorded)
  }
  scroll->display_string("\n");
  scroll->display_prompt();
  return done;
}

/* [U6 orig] plan 112j: 0x1E988 asks for no list - on a record outside the main list (nuvie has no object for it) it
 * writes the same texts, cache, flag / timer and state; u6_unready's order */
bool Event::u6_unready_cut(int r) {
  U6ObjListBridge *bridge = U6ObjListBridge::get();
  Actor *m = u6_member_04b3();
  const bool oob = view_manager->u6_oob >= 0;
  const int w = bridge->record_word(r), t = w & 0x3FF, f = w >> 10;
  if (!m && !oob) {
    bridge->hook_unsupported("unready of a record cut out of the main list without a member");
    return false;
  }
  if (oob) { // [U6 orig] plan 112l O3: 1E988 does not ask for the list - u6_unready's own stops, before any change
    if (!m)
      return false;
    Obj probe; // (the gate reads the type and frame only)
    probe.obj_n = (uint16)t;
    probe.frame_n = (uint8)f;
    if (!u6_oob_gate(&probe, m, m, false))
      return false;
  }
  const int tile = obj_manager->get_obj_tile_num(t) + f;
  scroll->display_string("Unready-");
  scroll->display_string(game->get_tile_manager()->u6_look_text(tile, MsgScroll::u6_plural));
  scroll->display_string("\n");
  bool done = false;
  if (t != OBJ_U6_AMULET_OF_SUBMISSION)
    view_manager->u6_cache_clear_record(r, U6ObjList::slot_of_tile(tile) == 8,
        oob ? view_manager->u6_oob : view_manager->u6_logical_view() ? view_manager->u6_logical_view()->get_party_member_num()
                                        : view_manager->get_inventory_view()->get_party_member_num(), oob);
  if (t == OBJ_U6_AMULET_OF_SUBMISSION)
    scroll->display_string("\nMagical energy prevents you from removing the amulet.\n");
  else {
    const bool lit = t == OBJ_U6_TORCH && f == 1;
    if (!bridge->cut_unready(r, lit ? 1 : t == OBJ_U6_TORCH ? 2 : 0, m))
      return false; // a named stop
    done = true;
    if (lit) {
      map_window->updateBlacking();
      scroll->display_string("\nA torch burned out.\n"); // (1E8B6: after 0x1AC65)
    }
    if (t == OBJ_U6_INVISIBILITY_RING || t == OBJ_U6_STORM_CLOAK) {
      if (t == OBJ_U6_INVISIBILITY_RING)
        m->set_invisible(false);
      else
        game->get_clock()->set_timer(GAMECLOCK_TIMER_U6_STORM, 0);
      u6_cmd_fade(m);
    }
  }
  u6_end_1e272(m, "unready");
  scroll->display_string("\n");
  scroll->display_prompt();
  return done;
}

void Event::u6_doll_cut_pick(int r) {
  if (game->user_paused())
    return;
  if (mode == MOVE_MODE || mode == EQUIP_MODE) {
    u6_unready_cut(r);
    return;
  }
  // [U6 orig] plan 112k R7: the prompt takes the number as any - the commands read its bytes; what changes the list is the bridge's
  // (cut_*). Pickpocket fills the cache from the main list right before its read: no cut number there
  if (mode == INPUT_MODE && !u6_pp_read()) {
    if (Obj *o = U6ObjListBridge::get()->cut_obj(r))
      select_view_obj(o, view_manager->get_inventory_view()->get_inventory_widget()->get_actor());
    return;
  }
  const char *c = last_mode == USE_MODE ? "Use" : last_mode == LOOK_MODE ? "Look" : last_mode == GET_MODE ? "Get"
                : last_mode == DROP_MODE ? "Drop" : last_mode == PUSH_MODE ? "Move"
                : last_mode == CAST_MODE || last_mode == SPELL_MODE ? "Cast" : "another command";
  U6ObjListBridge::get()->hook_unsupported((std::string(c) + " on a record cut out of the main list, picked on the doll").c_str());
}

/* Make actor hold an object they are wearing. */
bool Event::unready(Obj *obj) {
  Actor *actor = game->get_actor_manager()->get_actor(obj->x);

  if (game->user_paused())
    return (false);

  Actor *holder = obj->get_actor_holding_obj();
  // [U6 orig] plan 109 §513 3d-2 / 3d-3: 0x1E988 also unreadies a record of E70D's actor shown
  if (game->get_game_type() == NUVIE_GAME_U6 && holder && obj->is_readied()
      && (holder->is_in_party() || u6_e70d_shown_holder(holder)))
    return u6_unready(obj);

  scroll->display_fmt_string("Unready-%s\n", obj_manager->look_obj(obj, false));

  // perform unREADY usecode
  if (usecode->has_readycode(obj) && (usecode->ready_obj(obj, actor) == false)) {
    scroll->display_string("\n");
    scroll->display_prompt();
    return (!obj->is_readied()); // handled by usecode
  }

  actor->remove_readied_object(obj, false); // already ran usecode so don't run when unequipping

  scroll->display_string("\n");
  scroll->display_prompt();
  return (true);
}

bool Event::drop_start() {
  if (game->user_paused())
    return false;
  drop_obj = NULL;
  drop_qty = 0;
  drop_x = drop_y = -1;
  u6_drop_cmd = true; // [U6 orig] a Drop command; MapWindow's inventory-to-map drag clears it
  u6_drop_src_hidden = false; // §220h
  u6_drop_cx = u6_drop_cy = 5;

//    get_obj_from_inventory(some actor, "Drop-");
//    get_obj_from_inventory("Drop-");
  get_target("Drop-");
//    moveCursorToInventory(); done in newAction()
  return true;
}

/* Print object name and select it as object to be dropped. If qty is 0, the
 * amount to drop may be requested.
 */
bool Event::drop_select(Obj *obj, uint16 qty) {
  if (game->user_paused())
    return false;
  if (qty == 0 && u6_drop_select(obj))
    return true;

  drop_obj = obj;
  scroll->display_string(drop_obj ? obj_manager->look_obj(drop_obj) : "nothing");
  scroll->display_string("\n");
  if (drop_from_key)
    close_gumps();
  if (drop_obj) {
    if (qty == 0 && obj_manager->is_stackable(drop_obj) && drop_obj->qty > 1) {
      scroll->display_string("How many? ");
//            newAction(DROPCOUNT_MODE);
      get_scroll_input(); // "How many?"
      return true;
    }
    drop_count(1);
  } else endAction(true);

  return true;
}

/* Select quantity of `drop_obj' to be dropped. (qty 0 = drop nothing) */
bool Event::drop_count(uint16 qty) {
  if (game->user_paused())
    return (false);

  drop_qty = qty;
  scroll->display_string("\n");

  if (drop_qty != 0) {
    if (drop_x == -1)
      get_target("Location:");
    else // h4x0r3d by SB-X... eventually integrate MapWindow dragndrop better with this drop-action
    {
      scroll->display_string("Location:");
      perform_drop(); // use already selected target: drop_x,drop_y
    }
  } else
    endAction(true); // cancelled

  return true;
}

/* Make actor holding selected object drop it at cursor coordinates. Wait for
 * drop effect to complete before ending the action.
 */
bool Event::perform_drop() {
  if (game->user_paused())
    return false;
  if (drop_x == -1 || drop_y == -1) {
    if (input.loc == NULL) {
      scroll->display_string("Not possible\n");
      endAction(true);
      return false;
    }

    if (drop_x == -1) drop_x = input.loc->x;
    if (drop_y == -1) drop_y = input.loc->y;
  }

  return (drop(drop_obj, drop_qty, uint16(drop_x), uint16(drop_y)));
}

/* Make actor holding object drop it at x,y. */
bool Event::drop(Obj *obj, uint16 qty, uint16 x, uint16 y) {
  U6ObjListBridge::get()->code_run(U6RefCode::H_DROP); // plan 112t
  if (game->user_paused())
    return false;

  bool drop_from_map = obj->get_engine_loc() == OBJ_LOC_MAP;

  Actor *actor = (obj->is_in_inventory()) // includes held containers
                 ? obj->get_actor_holding_obj()
                 : player->get_actor();
  MapCoord actor_loc = actor->get_location();
  MapCoord drop_loc(x, y, actor_loc.z);
/* not used in the original game engine
    sint16 rel_x = x - actor_loc.x;
    sint16 rel_y = y - actor_loc.y;
    if(rel_x != 0 || rel_y != 0)
    {
        scroll->display_string(get_direction_name(rel_x, rel_y));
        scroll->display_string(".");
    }*/
  CanDropOrMoveMsg can_drop;
  if (!drop_from_map // already checked in map window
      && (can_drop = map_window->can_drop_or_move_obj(drop_loc.x, drop_loc.y, actor, obj)) != MSG_SUCCESS) {
//        scroll->display_string("\n\nNot possible\n"); // using text from can_drop_or_move_obj
    map_window->display_can_drop_or_move_msg(can_drop, "\n\n");
    endAction(true); // because the DropEffect is never called to do this
    return false;
  }

  // all object management is contained in the effect (use requested quantity)
  if (!usecode->has_dropcode(obj)
      || usecode->drop_obj(obj, actor, drop_loc.x, drop_loc.y, qty ? qty : obj->qty)) {
    bool interface_fullscreen = map_window->get_interface() != INTERFACE_NORMAL;
    if (interface_fullscreen) {
      if (qty < obj->qty && obj_manager->is_stackable(obj))
        obj = obj_manager->get_obj_from_stack(obj, qty);
      Obj *dest_obj = obj_manager->get_obj(drop_loc.x, drop_loc.y, drop_loc.z);
      if (obj_manager->can_store_obj(dest_obj, obj))
        obj_manager->moveto_container(obj, dest_obj);
      else
        obj_manager->moveto_map(obj, drop_loc);
    } else if (drop_from_map) {
      if (qty >= obj->qty || !obj_manager->is_stackable(obj))
        obj_manager->remove_obj_from_map(obj); // stop ghosting from drop effect
    }

    if (!drop_from_map) // preserve ok to take if it was never in inventory
      obj->status |= OBJ_STATUS_OK_TO_TAKE;

    if (!interface_fullscreen)
      new DropEffect(obj, qty ? qty : obj->qty, actor, &drop_loc);
    if (drop_from_map && map_window->original_obj_loc.distance(drop_loc) > 1) // get plus drop
      player->subtract_movement_points(6); // get plus drop
    else if (drop_from_map) // move
      player->subtract_movement_points(5);
    else
      game->get_script()->call_actor_subtract_movement_points(actor, 3);
    scroll->message("\n\n");
    endAction(false);
    set_mode(MOVE_MODE);
    return true;
  }
  // handled by usecode
  endAction(true); // because the DropEffect is never called to do this
  return false;
}

bool Event::u6_release_rest_gather(const void *owner, bool cancel) {
  if(u6_rest_gather_owner != owner) return false;
  u6_rest_gather_owner = NULL;
  if(cancel) {
    rest_time = rest_guard = 0;
    endAction(true);
  }
  return true;
}

/* [U6 orig] plan 109i-42 §274: the Rest command's 09A8 (0x142F8) once, at whichever way the rest ends */
void Event::u6_rest_song_end() {
  if (!u6_rest_song)
    return;
  u6_rest_song = false;
  if (U6ObjListBridge::get()->active())
    U6ObjListBridge::get()->music_select();
}

bool Event::rest() {
  U6ObjListBridge::get()->code_run(U6RefCode::H_REST); // plan 112t
  if (rest_time != 0) // already got time & started the campfire; time to Rest
  {
    assert(last_mode == REST_MODE); // we'll need to clear Rest mode after
    // exiting Wait mode
    // [U6 orig] plan 113o O3: the guard is the record chosen before the gathering - a death there moves the members' slots
    Actor *guard = game_type_u6() ? (u6_rest_guard_rec >= 0 ? game->get_actor_manager()->get_actor((uint8) u6_rest_guard_rec) : NULL)
                                  : (rest_guard ? player->get_party()->get_actor(rest_guard - 1) : NULL);
    player->get_party()->rest_sleep(rest_time, guard);
    return true;
  }
  // [U6 orig] plan 109i-42 §274: Rest 0x142D8 - not aboard: 091A(8) (0x142E5) before 3A1DD, 09A8 (0x142F8) after it
  if (game_type_u6() && U6ObjListBridge::get()->active() && !player->u6_aboard()) {
    U6ObjListBridge::get()->song_request(8);
    u6_rest_song = true;
  }
  scroll->display_string("Rest");

  string err_str;
  if (!player->get_party()->can_rest(err_str)) {
    scroll->display_string(err_str);
    scroll->display_string("\n");
    endAction(true);
    return false;
  }

  if (player->get_actor()->get_obj_n() == OBJ_U6_SHIP) {
    scroll->display_string("\n");
    player->repairShip();
    endAction(true);
  } else {
    scroll->display_string("\nHow many hours? ");
    get_scroll_input("0123456789");
  }
  return true;
}

// [U6 orig] 0x15747: a map answer takes a new square and record.
void Event::u6_rest_guard_map_pick(const MapCoord &loc) {
  u6_pick_rec = -1;
  u6_pick_dark = 0;
  u6_set_pick(loc.x, loc.y);
  if (!u6_map_pick_rec(loc.x, loc.y, loc.z) && !U6ObjListBridge::get()->active()
      && !map_window->tile_is_black(loc.x, loc.y)) {
    Actor *actor = game->get_actor_manager()->get_actor(loc.x, loc.y, loc.z);
    if (actor && actor->is_visible())
      u6_pick_rec = actor->get_actor_num();
  }
}

bool Event::u6_rest_guard_live() {
  return u6_rest_guard_read && mode == REST_MODE && u6_cursor_active()
      && player->get_party()->get_party_size() > 1 && !player->get_party()->is_in_combat_mode()
      && !(game->get_converse() && game->get_converse()->running());
}

void Event::u6_rest_guard_cancel() {
  if (u6_rest_guard_read) {
    if (mode == REST_MODE)
      endAction(false);
    else
      u6_rest_guard_close();
  }
}

// [U6 orig] 0x3A3C8: clear 0492 when the guard read returns.
void Event::u6_rest_guard_close() {
  if (!u6_rest_guard_read)
    return;
  u6_rest_guard_read = false;
  if (map_window->get_show_cursor() || input.select_from_inventory)
    u6_prompt_hide_cursor();
  u6_prompt_no_cursor = false;
}

// [U6 orig] plan 126 G17: 0x3A3CD - one 0x12C6C after the guard's key (false: refused, the Rest is over)
bool Event::u6_rest_guard_screen() {
  if (!U6ObjListBridge::get()->active() || U6ObjListBridge::get()->effect_dispatch(false, true) != U6ObjListBridge::EFFECTS_REFUSED)
    return true;
  endAction(true);
  return false;
}

// [U6 orig] 0x3A38E-0x3A429: the hidden raw digit writes only B6B3 and B6AF.
void Event::u6_rest_guard_return(uint16 code) {
  Party *party = player->get_party();
  const bool map = map_window->get_show_cursor();
  if (code >= '1' && code < '0' + party->get_party_size() + (map ? 1 : 0)
      && (map || u6_rest_entry_focus == 0)) {
    Actor *actor = party->get_actor(code - '1');
    u6_pick_rec = actor->get_actor_num();
    if (map) { // [U6 orig] 0x16D05-0x16D86: the common reader supplies the full pick.
      const MapCoord loc = player->u6_aboard() ? u6_centre_loc() : actor->get_location();
      u6_pick_dark = 0;
      u6_set_pick(loc.x, loc.y);
    } else
      u6_pick_x = actor->get_x();
    code = 0x8E;
  }
  u6_rest_guard_close();
  if (!u6_rest_guard_screen())
    return;
  rest_guard = 0;
  Actor *guard = NULL;
  if (code == 0x8E && u6_pick_rec >= 0 && u6_pick_rec < 0x100 && u6_pick_x != -1) {
    Actor *actor = game->get_actor_manager()->get_actor(u6_pick_rec);
    if (actor && actor->is_in_party()) { // DS:9FAB[record] & 0x80
      guard = actor;
      const int member = party->get_member_num(actor);
      if (member >= 0)
        rest_guard = member + 1;
      else if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST Rest: guard record %d has no gather slot\n", (int) u6_pick_rec);
    }
  }
  if (guard) {
    scroll->display_string(actor_text_name(guard));
    scroll->display_string("\n");
  } else
    scroll->display_string("none\n");
  u6_rest_guard_rec = guard ? guard->get_actor_num() : -1;
  party->rest_gather();
}

// [U6 orig] 0x16399 / 0x16D05: focus consumes navigation and map picks before the raw return.
bool Event::u6_rest_guard_key(const SDL_Event *event, GUI_Widget *locked) {
  if (!u6_rest_guard_live() || locked || event->type != SDL_KEYDOWN || game->user_paused()
      || view_manager->gumps_are_active())
    return false;
  const SDL_Keysym &key = event->key.keysym;
  const int ch = u6_key_ascii(event);
  if (!u6_use_read_printable(key, ch) && keybinder->handle_always_available_keys(keybinder->get_ActionType(key)))
    return true;
  if (!u6_use_read_bios_key(key) || u6_use_read_panel_key(event))
    return true;

  const bool map = map_window->get_show_cursor();
  const bool inv = input.select_from_inventory;
  if (!(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE | KMOD_SHIFT))) {
    if (key.sym == SDLK_TAB) {
      if (!map && !inv)
        u6_seed_cell();
      if (map || (!inv && view_manager->u6_logical_view() == view_manager->get_inventory_view()))
        u6_pp_map_tab();
      else {
        if (inv)
          u6_panel_cursor_erase();
        u6_place_cell();
        u6_pp_map_on(false);
      }
      return true;
    }
    if ((map || inv) && (key.sym == SDLK_ESCAPE || key.sym == SDLK_SPACE)) {
      if (inv)
        u6_panel_cursor_erase();
      u6_prompt_hide_cursor();
      return true;
    }
    int dx, dy;
    const int dir = u6_spell_dir_key(key.sym, dx, dy);
    if (dir >= 0 && (map || inv)) {
      u6_b6d9 = dir;
      if (map)
        u6_move_cell(dx, dy);
      else
        u6_tk_panel_move(view_manager->u6_logical_view(), dx, dy, dir);
      return true;
    }
    if ((map || inv) && (key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER)) {
      if (map) {
        u6_rest_guard_map_pick(map_window->get_cursorCoord());
        u6_rest_guard_return(0x8E);
      } else {
        u6_panel_pixel(true);
        const uint16 code = u6_use_read_mouse_panel(u6_cursor_px, u6_cursor_py, true);
        if (code && !u6_raw_panel(code, NULL, true))
          u6_rest_guard_return(code);
      }
      return true;
    }
  }
  u6_rest_guard_return((key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI | KMOD_MODE)) || ch < 0 ? 0 : ch);
  return true;
}

/* Get hours to Rest, or number of party member who will guard. These must be
   entered in order. */
bool Event::rest_input(uint16 input) {
  Party *party = player->get_party();
  scroll->set_input_mode(false);
  scroll->display_string("\n");
  if (rest_time == 0) {
    rest_time = input;
    if (rest_time == 0) {
      endAction(true);
      return false;
    }
    if (party->get_party_size() > 1) {
      scroll->display_string("Who will guard? ");
      if (u6_cursor_active()) {
        // [U6 orig] 0x3A35C-0x3A386: set 04BE and draw the map cursor only for nonzero entry focus.
        u6_rest_guard_read = true;
        if (u6_rest_entry_focus != 0) {
          if (u6_rest_entry_focus == 2) {
            u6_cmd_focus2 = true;
            u6_focus2_erase(1);
          }
          u6_sdir_range = 7; // 0x3A374: only the range changes.
          if (u6_cell_known)
            u6_place_cell();
          else
            map_window->centerCursor();
          u6_pp_map_on(false);
        }
        return true;
      }
      // [U6 orig] plan 109 S14b-3: 0x3A1DD:67-73 - with the Rest's start focus 0x16125(0), 0492 = 1
      if (u6_rest_focus2) { u6_cmd_focus2 = true; u6_focus2_erase(1); }
      u6_rest_focus2 = false;
      get_target("");
      get_scroll_input("0123456789", true, true);
    } else {
      u6_rest_guard_rec = -1;
      party->rest_gather(); // nobody can guard; start now
    }
  } else {
    rest_guard = input;
    // [U6 orig] plan 109i-42 §247: 0x3A1DD:75-77 - a digit '1' .. '0' + n - 1 (strictly below n) with no map cursor writes
    // B6B3 = that roster entry (the last member's digit does not)
    if (game_type_u6() && rest_guard >= 1 && rest_guard < party->get_party_size() && party->get_actor(rest_guard - 1))
      u6_pick_rec = party->get_actor(rest_guard - 1)->get_actor_num();
    if (!u6_rest_guard_screen())
      return false;
    if (rest_guard > party->get_party_size())
      rest_guard = 0;
    if (rest_guard == 0)
      scroll->display_string("none\n");
    else {
      scroll->display_string(party->get_actor(rest_guard - 1)->get_name());
      scroll->display_string("\n");
    }
    scroll->display_string("\n");
    u6_rest_guard_rec = rest_guard ? party->get_actor(rest_guard - 1)->get_actor_num() : -1;
    party->rest_gather();
  }
  return true;
}

void Event::cast_spell_directly(uint8 spell_num) {
  endAction(false);
  newAction(SPELL_MODE);
  input.type = EVENTINPUT_KEY;
  input.spell_num = spell_num;
  doAction();
}

/* Walk the player towards the mouse cursor. (just 1 space for now) */
void Event::walk_to_mouse_cursor(uint32 mx, uint32 my) {
// FIXME: might add generic walk_to() action to Player
// player->walk_to(uint16 x, uint16 y, uint16 move_max, uint16 timeout_seconds);
//    int wx, wy;
  sint16 rx, ry;

  if (game->user_paused() || !player->check_walk_delay())
    return;

  // Mouse->World->RelativeDirection
//    map_window->mouseToWorldCoords((int)mx, (int)my, wx, wy);
  map_window->get_movement_direction((uint16) mx, (uint16) my, rx, ry);
  player->moveRelative(rx, ry, true);
  game->time_changed();
}

/* [U6 orig] ds:04BA: a left or right mouse button is held (0x163D4-0x163F2; the middle one is not read). */
bool Event::u6_buttons_held() {
  if (u6_held_override >= 0)
    return u6_held_override != 0;
  return (SDL_GetMouseState(NULL, NULL) & (SDL_BUTTON(SDL_BUTTON_LEFT) | SDL_BUTTON(SDL_BUTTON_RIGHT))) != 0;
}

/* [U6 orig] 0x15694: the walk target square ds:04C6/04C8 for a map press at the original screen pixel px, py.
 * A new press or no target takes the square under the pointer; while the button is held it is kept unless the
 * leader stands in its column within 1 row, or in its row within 1 column, or the pointer is on another view
 * square than when it was taken (ds:0527/0529). 16-bit signed arithmetic, no map wrap (plan 47). */
void Event::u6_walk_target_update(sint16 px, sint16 py, bool new_press) {
  sint16 si = px >> 4, di = py >> 4;
  MapCoord c = u6_centre_loc(); // ds:2C56/2C58 (plan 109i-41a-2)
  sint16 cx = (sint16)c.x, cy = (sint16)c.y;
  bool update = new_press || u6_tx == -1;
  if (!update) {
    bool near = false;
    if (u6_tx == cx && abs((sint16)(u6_ty - cy)) < 2)       // 0x156D3-0x156EB
      near = true;
    else if (u6_ty == cy && abs((sint16)(u6_tx - cx)) < 2)  // 0x156ED-0x15705
      near = true;
    update = near || si != u6_ptx || di != u6_pty;          // 0x15707-0x15711
  }
  if (update) {                                             // 0x15713-0x1572F
    u6_tx = (sint16)(si + cx - 5);
    u6_ty = (sint16)(di + cy - 5);
    u6_ptx = si;
    u6_pty = di;
  }
}

/* One mouse walking sample at the screen point mx, my (plan 47), as the map press 0x15DC6 handles it in the main
 * loop (ds:04BE = 0): the target (0x15694), the direction (0x146A9), then [U6 orig] 0x15E07-0x15E1E: while the
 * button stays held, a direction equal to ds:B6D9 after a blocked step (ds:17AE) gives no key; else the walk key
 * 0x80 with ds:B6D9 = d. sample_new: the press's first sample; walk_new: its first step not tried yet (a new press
 * always walks, also when the walk delay holds it back). delay_override: -1 Player::check_walk_delay, 0/1 for
 * U6_SELFTEST. Returns 0 no key, 1 suppressed, 2 held back by the walk delay, 3 step tried. */
int Event::u6_walk_sample(uint32 mx, uint32 my, bool sample_new, bool &walk_new, sint8 delay_override) {
  if (game->user_paused())
    return 0;
  if (mode != MOVE_MODE && !u6_idle_party()) { // outside the main loop: no target (ds:04C4 = 0, 0x15735)
    u6_walk_target_reset();
    return 0;
  }
  SDL_Rect a = map_window->GetRect();
  sint16 px = (sint16)((int)mx - a.x), py = (sint16)((int)my - a.y); // the original screen pixel (plan 40)
  if (px < 8 || px >= 0xA8 || py < 8 || py >= 0xA8) // outside the map area: a held press gives no key
    return 0;
  if ((view_manager->u6_mouse_btn & 2) && game->get_command_bar()->get_selected_action() != -1) // 0x15DCD-0x15DE3 (PB-4b-5c-5b-8)
    return 0;
  u6_walk_target_update(px, py, sample_new);
  sint16 rx, ry;
  uint8 mptr = 1;
  map_window->get_movement_direction((uint16) mx, (uint16) my, rx, ry, &mptr);
  sint8 d = (sint8)mptr - 2;
  if (d < 0)                      // the centre: 0x8F on a new press (MapWindow::MouseDown passes), else nothing
    return 0;
  if (!walk_new && player->get_u6_walk_blocked() && d == u6_b6d9)
    return 1;
  u6_b6d9 = d;
  bool ready = delay_override >= 0 ? delay_override != 0 : player->check_walk_delay();
  if (!ready)
    return 2;
  walk_new = false;
  if (u6_idle_party())
    U6ObjListBridge::get()->code_run(U6RefCode::H_KEY); // plan 113s S3: ds:0492 2 (a held button, without an event)
  player->moveRelative(rx, ry, true);
  game->time_changed();
  return 3;
}

/* Talk to NPC, read a sign, or use an object at map coordinates.
 * FIXME: should be able to handle objects from inventory
 */
void Event::multiuse(uint16 wx, uint16 wy) {
  ActorManager *actor_manager = game->get_actor_manager();
  Obj *obj = NULL;
  Actor *actor = NULL, *player_actor = player->get_actor();
  player->u6_past_stop("multi-use");
  bool using_actor = false; //, talking = false;
  MapCoord player_location(player_actor->get_location());
  MapCoord target(player_actor->get_location()); // changes to target location
  bool in_combat = player->get_party()->is_in_combat_mode();

  if (game->user_paused() || map_window->tile_is_black(wx, wy))
    return;

  obj = obj_manager->get_obj(wx, wy, target.z);
  actor = actor_manager->get_actor(wx, wy, target.z);

  // use object or actor?
  if (actor) {
    if ((!actor->is_visible() && !in_combat) || (in_combat
        && (actor->get_actor_num() == player->get_actor()->get_actor_num() //don't attack yourself.
            || actor->get_alignment() == ACTOR_ALIGNMENT_GOOD))) {
      Actor *a = actor_manager->get_actor(actor->get_x(), actor->get_y(), actor->get_z(), true, actor);
      if (a || (!in_combat && (!actor->is_visible() // null invisible actors if not in combat and no one is found
          || (actor == player_actor && !game->is_new_style()
              && actor->get_actor_num() != 0)))) // pass if in combat if player and not showing inventory
        actor = a;
    }

    if (actor) {
      using_actor = true;
      target.x = actor->get_location().x;
      target.y = actor->get_location().y;
      DEBUG(0, LEVEL_DEBUGGING, "Use actor at %d,%d\n", target.x, target.y);
    }
  }
  if (obj && !using_actor) {
    target.x = obj->x;
    target.y = obj->y;
    DEBUG(0, LEVEL_DEBUGGING, "Use object at %d,%d\n", obj->x, obj->y);
  }

  if (in_combat && (obj || using_actor)) {
    if (!using_actor || actor->get_alignment() != ACTOR_ALIGNMENT_GOOD) {
      newAction(ATTACK_MODE);
      if (get_mode() == ATTACK_MODE) {
        map_window->moveCursor(wx - map_window->get_cur_x(), wy - map_window->get_cur_y());
        select_target(uint16(wx), uint16(wy), target.z);
      }
      return;
    }
  }

  if (using_actor) // use or talk to an actor
  {
    if (using_pickpocket_cheat && game->are_cheats_enabled()) {
      get_inventory_obj(actor, false);
      return;
    }
    bool can_use;
    if (game->get_game_type() == NUVIE_GAME_U6 && (actor->get_actor_num() == 132 // Smith
        || actor->get_actor_num() == 130)) // Pushme Pullyu
      can_use = false;
    else
      can_use = usecode->has_usecode(actor);
    if (can_use) {
      scroll->display_string("Use-", MSGSCROLL_NO_MAP_DISPLAY);
      set_mode(USE_MODE);
      use(actor, wx, wy);
    } else {
      if (game->is_new_style() && actor == actor_manager->get_player()) {
        //open inventory here.
        view_manager->open_doll_view(in_control_cheat ? actor : NULL);
      } else if (target == player_location)
        using_actor = false;
      else {
        newAction(TALK_MODE);
        talk(actor);
      }
    }
    if (using_actor)
      return;
  }
  if (!obj)
    return;
  else if (usecode->is_readable(obj)) {
    scroll->display_string("Look-", MSGSCROLL_NO_MAP_DISPLAY);
    set_mode(LOOK_MODE);
    if (obj->is_on_map())
      u6_face_cursor(); // [U6 orig] 0x302F7's turn (plan 102b)
    u6_look_and_end(obj);
  } else if (game->get_game_type() == NUVIE_GAME_U6
      && (obj->obj_n == OBJ_U6_SHRINE
          || obj->obj_n == OBJ_U6_STATUE_OF_MONDAIN
          || obj->obj_n == OBJ_U6_STATUE_OF_MINAX
          || obj->obj_n == OBJ_U6_STATUE_OF_EXODUS)) {
    scroll->display_string("Talk-", MSGSCROLL_NO_MAP_DISPLAY);
    set_mode(TALK_MODE);
    talk(obj);
  } else // use a real object
  {
    if (newAction(USE_MODE)) {
      MapCoord square(wx, wy, target.z); // [U6 orig] §219p: the picked square is the range test's B6AF / B6B1
      select_obj(obj, NULL, game->get_game_type() == NUVIE_GAME_U6 ? &square : NULL);
    }
  }
}

/* Do the final action for the current mode, with a selected target. */
void Event::doAction(int u6_tk_rec, sint8 u6_tk_return_focus) {
  if (game->user_paused())
    return;

  if (mode == MOVE_MODE || u6_idle_party()) {
    // [U6 orig] Enter on 0x91 misses 0x16A62 and reaches 0x145B6 / 0x145D3.
    if (mode == EQUIP_MODE)
      input.select_from_inventory = false;
    scroll->display_string("what?\n", MSGSCROLL_NO_MAP_DISPLAY);
    endAction(true);
    return;
  }
  if (mode == INPUT_MODE) // set input to current cursor coord
  {
    if (input.get_text) {
      if (last_mode == REST_MODE && rest_time != 0 && !scroll->has_input()) {
        select_target(map_window->get_cursorCoord().x,
                      map_window->get_cursorCoord().y,
                      map_window->get_cursorCoord().z);
        return;
      }
      assert(scroll->has_input()); // doAction should only be called when input is ready
      assert(input.str == 0);
      input.str = new string(scroll->get_input());
      endAction();
      doAction();
    } else if (input.select_from_inventory) { // some redirection here...
      u6_panel_pixel(true); // [U6 orig] 16399.c 108-115: the command's own letter is Enter - 0x16125(2)
      view_manager->get_inventory_view()->select_objAtCursor();
    } else {
      if (!u6_in_dir_prompt()) // [U6 orig] Enter on the map cursor: (ds:0493 << 4, ds:0494 << 4) (plan 102b)
        u6_note_cursor_square(map_window->get_cursorCoord().x, map_window->get_cursorCoord().y, map_window->get_cursorCoord().z);
      u6_enter_pick = true; // [U6 orig] §220p: Enter on the map cursor leaves 0492 = 0 (0x16A3A)
      select_target(map_window->get_cursorCoord().x, map_window->get_cursorCoord().y, map_window->get_cursorCoord().z);
      u6_enter_pick = false;
    }
    // the above function will switch back to the previous mode that
    // started getting input, and call doAction() again, which should
    // eventually result in an endAction()
    return;
  } else if (callback_target) // send input elsewhere
  {
    message(CB_DATA_READY, (char *) &input);
    callback_target = 0;
    if(game->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->effects_frame_refused())
    { endAction(false);return; }
    endAction(true);
    return;
  }

  if (mode == LOOK_MODE) {
    if (looking_at_spellbook && view_manager->get_spell_view() != NULL) {
      view_manager->get_spell_view()->close_look();
      return;
    }
    if (input.type == EVENTINPUT_MAPCOORD && input.u6_map_pick)
      u6_pick_command('L'); // [U6 orig] §246: 0x302F7:32-85 (the B6B3 mirror)
    // [U6 orig] 0x302F7 turns the selected party member first, whatever is looked at (plan 102b; 4b-3q3: a target in an
    // inventory too, by the cursor cell's pixel 0x16125(2) or the mouse)
    if (input.type == EVENTINPUT_MAPCOORD || (input.type == EVENTINPUT_OBJECT && input.obj))
      u6_face_cursor();
    if (input.type == EVENTINPUT_OBJECT && input.obj && (!input.obj->is_on_map()
        || (!(input.obj->status & OBJ_STATUS_INVISIBLE)
            && !u6_pick_is_black(input.obj->x, input.obj->y, input.obj)))) {   // look() returns false if prompt was already printed
      u6_look_at = MapCoord(input.obj->x, input.obj->y, input.obj->z);
      bool prompt_in_endAction = look(input.obj);
      if (prompt_in_endAction && game_type_u6() && input.obj->is_on_map())
        search(input.obj, &u6_look_at);
      endAction(prompt_in_endAction);
    } else if (Obj *part = input.type == EVENTINPUT_MAPCOORD && input.actor && input.u6_map_pick && input.loc
                           ? u6_look_part(input.loc->x, input.loc->y, input.loc->z) : NULL) {
      u6_look_at = MapCoord(input.loc->x, input.loc->y, input.loc->z);
      const bool more = look(part);
      if (more)
        search(part, &u6_look_at);
      endAction(more);
    } else if (input.type == EVENTINPUT_MAPCOORD && input.actor && input.actor->is_visible() && !(input.u6_map_pick && u6_look_unseen(input.actor))) {
      bool prompt = !look(input.actor);
      endAction(prompt);
    } else if (game_type_u6() && input.type == EVENTINPUT_MAPCOORD && input.actor && !input.u6_map_pick
               && !input.actor->is_invisible()) {
      // [U6 orig] plan 109 §431: a number key / portrait sets B6B3 = roster[n] and B6DF = 0 (0x16D2B-0x16D3F) also aboard,
      // where the member is hidden inside the vehicle; 0x302F7 takes the actor branch unless flags[r] & 2 (invisible)
      bool prompt = !look(input.actor);
      endAction(prompt);
    } else {
      lookAtCursor();
    }
  } else if (mode == TALK_MODE) {
    int r = -1, dark = 0;
    // [U6 orig] plan 109i-42 §274: the Talk command 0x142A1 runs 1EBEC then 09A8 (0x142B4) whatever happened
    u6_talk_cmd = game_type_u6() && U6ObjListBridge::get()->active();
    if (input.type == EVENTINPUT_OBJECT)
      talk(input.obj);
    else if (input.type == EVENTINPUT_MAPCOORD && input.actor && input.actor->is_visible())
      talk(input.actor);
    // [U6 orig] plan 109 §430: a number key / portrait / owner icon (select_actor) sets B6B3 = roster[n] (0x16D36-0x16D3F)
    // also aboard, where the member is hidden inside the vehicle - 0x1EBEC / 0x20AD3 talk to that record
    else if (game_type_u6() && input.type == EVENTINPUT_MAPCOORD && input.actor && !input.u6_map_pick)
      talk(input.actor);
    // [U6 orig] plan 125: 0x1EBEC goes by the record alone (B6B3 0..0xFF) - an invisible one under the cursor answers too
    else if (u6_talk_cmd && input.type == EVENTINPUT_MAPCOORD && input.u6_map_pick && input.loc
             && u6_map_pick_query(input.loc->x, input.loc->y, input.loc->z, r, dark) && r >= 0 && r < 0x100)
      talk(game->get_actor_manager()->get_actor((uint8) r));
    else
      talk_cursor();
    if (u6_talk_cmd && !game->get_converse()->running()) {
      u6_talk_cmd = false;
      U6ObjListBridge::get()->music_select();
      u6_cmd_complete(); // [U6 orig] plan 109 S14b-1: 0x142B4 then 0x142CA -> 0x14306
    }
    endAction();
  } else if (mode == USE_MODE) {

    U6ObjListBridge::CallOwner owner(U6ObjListBridge::get());
    const bool was_active = owner.bridge->active();
    const auto cancelled = [&]() { return game->get_game_type() == NUVIE_GAME_U6
        && (!owner.same() || (was_active && !owner.bridge->active())); };
    if (usecode) {
      ScriptThread *usecode_script = usecode->get_running_script();
      if (usecode_script != NULL) {
        uint8 script_state = usecode_script->get_state();
        switch (script_state) {
          case NUVIE_SCRIPT_GET_DIRECTION :
            if (input.type == EVENTINPUT_MAPCOORD_DIR) {
              usecode_script->resume_with_direction(get_direction_code(input.loc->sx, input.loc->sy));
              if(cancelled()) return;
            }
            break;
          case NUVIE_SCRIPT_GET_OBJ :usecode_script->resume_with_obj(input.obj);
            if(cancelled()) return;
            if (!game->is_new_style()) {
              view_manager->get_inventory_view()->release_focus();
              sint8 leader = game->get_party()->get_leader();
              if (leader >= 0) {
                view_manager->get_inventory_view()->set_party_member(leader);
              }
            } else
              view_manager->close_all_gumps();
            break;
        }
      } else {
//          if(game->is_new_style()) // don't do this it wll crash when using containers inside a gump
//            view_manager->close_all_gumps();

        if (input.type == EVENTINPUT_OBJECT) {
          MapCoord square(input.use_x, input.use_y);
          use(input.obj, input.use_square_valid ? &square : NULL);
        }
        else if (input.type == EVENTINPUT_MAPCOORD_DIR) {
          // [U6 orig] plan 109i-42 §213: aboard the pick goes through use(MapCoord) - the original's record, not the cursor's actor
          bool u6_aboard_pick = game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard()
              && (player->get_actor()->get_actor_num() == 0 || U6ObjListBridge::get()->selected_in_record0(player->get_actor())); // §217
          if (!u6_aboard_pick && input.actor && input.actor->is_visible() && usecode->has_usecode(input.actor)) {
            MapCoord loc = game->get_player()->get_actor()->get_location();
            use(input.actor, loc.x + input.loc->sx, loc.y + input.loc->sy);
          } else
            use(input.loc->sx, input.loc->sy);
        } else if (input.type == EVENTINPUT_MAPCOORD && game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard()
                   && !input.u6_map_pick && input.actor && player->get_party()->contains_actor(input.actor)) {
          // [U6 orig] plan 109i-42 §216: a party member picked by number (0x16D2B-0x16D86: b6b3 = roster[n - 1]; aboard
          // B6AF / B6B1 = the centre) or by its icon is the Use target itself: 0x35847 keeps it aboard (no redirect to an
          // object under it), the name 0x1D15C, then 0x2F86E - a party member's type is not usable -> "\nNot usable\n".
          // A refused type (§211) or one with a usecode goes to use(Actor*) on the centre (its own name text - recorded).
          Actor *member = input.actor;
          if (u6_aboard_use_refused(NULL, member) || usecode->has_usecode(member)) {
            MapCoord c = u6_centre_loc();
            use(member, c.x, c.y);
          } else {
            scroll->display_string(actor_text_name(member));
            scroll->display_string("\n");
            scroll->display_string("\nNot usable\n");
            endAction(true);
          }
        } else if (input.type == EVENTINPUT_MAPCOORD) {
          use(*input.loc);
        } else {
          scroll->display_string("what?\n");
          endAction(true);
        }
      }

      if(cancelled()) return;
      usecode_script = usecode->get_running_script();
      if (usecode_script != NULL) {
        uint8 script_state = usecode_script->get_state();
        switch (script_state) {
          case NUVIE_SCRIPT_GET_DIRECTION : get_direction("");
            break;
          case NUVIE_SCRIPT_GET_OBJ : get_target("");
            break;
        }
      }

      if (mode == USE_MODE && (usecode_script == NULL || usecode_script->is_running() == false)) {
        endAction(true);
      }
    }

    // assert(mode != USE_MODE);
  } else if (mode == GET_MODE) {
    // [U6 orig] plan 109i-42 §220e: Get 0x30F85 refuses a contained record (A0AB & 0x18 != 0) with "%s\n" "nothing"
    // (an inventory pick: the mouse, the inventory focus after TAB, the a9 paths); nuvie took it into the inventory
    if (game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && input.type == EVENTINPUT_OBJECT
        && input.obj && !input.obj->is_on_map()) {
      scroll->display_string("nothing\n"); // as u6_get's refusal
      if (game_type_u6()) u6_prompt(); else scroll->display_prompt();
    } else if (input.type == EVENTINPUT_OBJECT)
      perform_get(input.obj);
    else if (input.type == EVENTINPUT_MAPCOORD_DIR)
      get(input.loc->sx, input.loc->sy);
    else if (input.type == EVENTINPUT_MAPCOORD)
      get(*input.loc);
    else {
      scroll->display_string("what?\n");
      endAction(true);
    }
    endAction();
  } else if (mode == ATTACK_MODE) {
    attack();
  } else if (mode == PUSH_MODE) {
    if (u6_inv_move && push_obj) { // [U6 orig] inventory Move 0x3151B: quantity answer, then the destination
      if (u6_inv_asking_qty) {
        std::string str = input.str ? *input.str : std::string();
        u6_move_inv_quantity(str, scroll->was_input_escaped());
      } else
        u6_move_inv_target(input.obj, input.actor, input.type == EVENTINPUT_MAPCOORD ? input.loc : NULL);
      return;
    }
    assert(
        input.type == EVENTINPUT_MAPCOORD_DIR || input.type == EVENTINPUT_OBJECT || input.type == EVENTINPUT_MAPCOORD);
    if (input.type == EVENTINPUT_MAPCOORD_DIR) {
      if (!push_obj && !push_actor)
        pushFrom(input.loc->sx, input.loc->sy);
      else
        pushTo(input.loc->sx, input.loc->sy, PUSH_FROM_OBJECT);
    } else if (input.type == EVENTINPUT_MAPCOORD && !move_in_inventory) {
      if (!push_obj && !push_actor)
        pushFrom(*input.loc);
      else
        pushTo(input.loc->x, input.loc->y);
    } else {
      if (!push_obj) {
        move_in_inventory = true;
        pushFrom(input.obj);
      } else {
        pushTo(input.obj, input.actor);
      }
    }
  } else if (mode == DROP_MODE) // called repeatedly
  {
    if (u6_drop_active && drop_obj) { // [U6 orig] Drop 0x30B6A: quantity answer, then the location
      if (u6_drop_asking) {
        std::string str = input.str ? *input.str : std::string();
        u6_drop_quantity(str, scroll->was_input_escaped());
      } else
        u6_drop_target(input.type == EVENTINPUT_MAPCOORD ? input.loc : NULL);
      return;
    }
    if (!drop_obj) {
      // [U6 orig] plan 109i-42 §219z: Drop 0x30B6A refuses a map pick (B6B3 -1, or A0AB & 0x18 == 0: a map record or
      // actor) with "%s\n" (ds:1D6D) and "nothing" (ds:0DE6 -> ds:1420), whatever the focus (0492 1 or 2); nuvie
      // ended silently for a map-cursor pick (D, TAB back to the map). An actor by number (select_actor) is unchanged.
      if (game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style()
          && input.type == EVENTINPUT_MAPCOORD && input.u6_map_pick) {
        scroll->display_string("nothing\n");
        return endAction(true);
      }
      // [U6 orig] plan 109i-42 §220d: 0x30B6A takes the record picked whatever the focus (an inventory click with no
      // cursor or the map cursor: 0x15EE1 -> 0x15747 -> 8E), so an object pick does not end here
      bool u6_obj_pick = game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && input.type == EVENTINPUT_OBJECT;
      if (input.select_from_inventory == false && !u6_obj_pick)
        return endAction(true);

      if (input.type == EVENTINPUT_MAPCOORD) {
        scroll->display_string("nothing\n");
        return endAction(true);
      }

      assert(input.type == EVENTINPUT_OBJECT);
      drop_select(input.obj);
    } else if (!drop_qty) {
      assert(input.str);
      if (strncmp(input.str->c_str(), "", input.str->length()) == 0) {
        char buf[6];
        snprintf(buf, sizeof(buf), "%u", drop_obj->qty);
        scroll->display_string(buf);
        drop_count(drop_obj->qty);
      } else
        drop_count(strtol(input.str->c_str(), NULL, 10));
    } else
      perform_drop();
  } else if (mode == REST_MODE) {
    if (rest_time != 0 && !input.str) {
      sint8 party_num;
      if (input.actor)
        party_num = game->get_party()->get_member_num(input.actor) + 1;
      else
        party_num = 0;
      rest_input(party_num > 0 ? party_num : 0);
      return;
    }
    assert(input.str);
    if (strncmp(input.str->c_str(), "", input.str->length()) == 0) {
      if (rest_time == 0)
        scroll->display_string("0");
      rest_input(0);
    } else
      rest_input(strtol(input.str->c_str(), NULL, 10));
  } else if (mode == CAST_MODE || mode == SPELL_MODE) {
    sint8 u6_dir_focus = -1;
    sint8 u6_read_range = -1;
    const bool pickpocket_adjacent = u6_tk_rec != -2 && magic->u6_location_spell(0x46);
    const auto refused = [&]() -> bool {
      if(game->get_game_type()!=NUVIE_GAME_U6 || !magic->u6_action_refused()) return false;
      u6_pp_res=false; // (PB-4a: the script does not resume - no read result left for a later one)
      finish_u6_magic_prompt(true);
      endAction(false);return true;
    };
    if (input.type == EVENTINPUT_MAPCOORD) {
      if (magic->is_waiting_for_location()) {
        // [U6 orig] 0x16A3A hides on Enter. A press (0x15E2D) keeps the target's focus through 0x24031.
        if (u6_tk_return_focus >= 0)
          u6_dir_focus = u6_tk_return_focus; // [U6 orig] 0x23EB7 -> 0x24031 keeps 0492
        else if (u6_tk_rec >= 0x100)
          u6_dir_focus = 0; // [U6 orig] 0x16A3A -> 0x24031: sticky, cursor hidden
        else if (input.u6_map_pick && u6_tk_focus >= 0 && u6_cmd_focus2 == (u6_tk_focus == 2) && u6_prompt_was_hidden == (u6_tk_focus == 0))
          u6_dir_focus = u6_enter_pick ? 0 : u6_tk_focus;
        u6_tk_focus = -1;
        bool resumed = magic->resume(*input.loc, u6_tk_rec);
        if (resumed && u6_latch_pending && magic->is_waiting_for_direction()) {
          // [U6 orig] 4b-3p: 0x170A1 - the latch: the direction read is 0x8E at once (no 0x16399), not 0x80: "nowhere" (23E67.c 87-91)
          u6_latch_pending = false;
          u6_press_dir_pending = false;
          u6_press_dir_end(); // (04CA / 04CB)
          resumed = magic->resume();
        }
        if (u6_tk_rec != -2 && u6_cmd_focus2) {
          if (!resumed)
            u6_cmd_focus2 = false;
          else if (!magic->is_waiting_for_direction() && view_manager->get_current_view() == view_manager->get_inventory_view())
            u6_cast_panel_cursor(view_manager->get_inventory_view()); // [U6 orig] 0x25CD8 -> 0x14306
        }
      } else if (magic->is_waiting_for_obj()) {
        // [U6 orig] plan 109i-42 §185: a map pick's square goes with the Obj to select_obj (0x15747 -> 0x2B8E1 picks the
        // record from it); only for the length of this resume - the script reads it before its next wait
        if (game->get_game_type() == NUVIE_GAME_U6 && (input.u6_map_pick || magic->u6_get_select_rec() != -2) && input.loc)
          magic->u6_select_set(*input.loc);
        input.u6_map_pick = false;
        magic->resume(input.obj);
        magic->u6_select_clear();
      } else if (u6_pp_read()) {
        // [U6 orig] plan 109 §513 PB-4a: Pickpocket's read ended by the owner icon (select_actor: 0x8E, B6B3 = E709), a map
        // square / member (u6_pp_map_end: the keys PB-4b-3b, the mouse PB-4b-4a) or a map click that reached MapWindow (nuvie's
        // nil, not modelled) - the script resumes once and the prompt ends as an object pick's
        if (!u6_pp_8e) u6_pp_ok = false;
        magic->resume();
        if(refused()) return;
        finish_u6_magic_prompt(false);
      } else {
        magic->resume();
        if(refused()) return;
        if (!game->is_new_style() && game->get_party()->get_leader() != -1)
          view_manager->get_inventory_view()->set_party_member(game->get_party()->get_leader());
      }
    } else if (input.type == EVENTINPUT_MAPCOORD_DIR) {
      magic->resume(get_direction_code(input.loc->sx, input.loc->sy));
    } else if (input.type == EVENTINPUT_OBJECT) {
      bool scoped=game->get_game_type()==NUVIE_GAME_U6 && u6_magic_prompt;
      magic->resume(input.obj);
      if(refused()) return;
      if(scoped) finish_u6_magic_prompt(false);
      else if (!game->is_new_style() && game->get_party()->get_leader() != -1) {
        view_manager->get_inventory_view()->release_focus();
        view_manager->get_inventory_view()->set_party_member(game->get_party()->get_leader());
      } else
        view_manager->get_inventory_view()->Hide();
    } else if (input.type == EVENTINPUT_SPELL_NUM) {
      if (input.spell_num != -1)
        magic->resume_with_spell_num(input.spell_num);
      else
        magic->resume();
    } else {
      if (mode == CAST_MODE) {
        // [U6 orig] 0x259E6: save the selection route before cast closes the list.
        SpellView *sv = view_manager->get_spell_view();
        const sint8 focus = u6_list_given >= 0 ? u6_list_given : !u6_cast_foreign && view_manager->u6_cast_list && sv
                             ? sv->u6_list_dispatch_focus() : -1; // (PB-4b-5c-5c: 0x16A3A / 0x16D31 wrote 0492 0)
        const bool map_cast = sv && sv->u6_is_map_press();
        uint16 spell;
        if (focus == 1 && sv->u6_list_enter()) // (a given target: focus 0)
          u6_cast_0492 = 1; // [U6 orig] PB-4b-5c-5b-19: 0x16F8A before 0x259E6's EBAB refresh (0x16125(1): 0492 2 only)
        u6_eye_0492 = focus;
        const bool ench_iv = view_manager->u6_cast_ebab == (View *) view_manager->get_inventory_view(); // (EBAB, the panel before the Cast's list)
        const bool done = magic->cast(&spell); // (Wizard Eye runs in it)
        u6_eye_0492 = -1;
        if (done && u6_cursor_active() && u6_cast_0492 != 0 && u6_list_given < 0 && !magic->u6_target_given()) {
          // [U6 orig] 0x22429 / 0x22F29: these two readers take range 8 from their callers.
          // Pickpocket and Telekinesis inherit 0495. Supplied picks skip the DOS read.
          switch (spell) {
            case 0x03: case 0x04: case 0x05: case 0x06: case 0x08: case 0x11: case 0x12:
            case 0x14: case 0x19: case 0x20: case 0x21: case 0x22: case 0x28: case 0x30:
            case 0x34: case 0x43: case 0x44: case 0x45: case 0x50: case 0x51: case 0x58:
            case 0x60: case 0x65:
            case 0x01: case 0x02: case 0x16: case 0x17: case 0x18: case 0x24: case 0x32:
              u6_read_range = 8;
              break;
          }
        }
        if (done && focus == u6_cast_0492) {
          if (spell == 0x39 && u6_cast_icon)
            u6_dir_focus = focus;
          else if (spell == 0x15 && (focus == 0 || focus == 1 || (focus == 2 && u6_cursor_active())) && magic->is_waiting_for_location())
            u6_tk_focus = focus; // [U6 orig] 0x23EA6: no focus or cell reset. A given target: the read is opened for u6_tk_supplied only
          else if (spell == 0x15 && focus == 3 && map_cast && magic->is_waiting_for_location())
            u6_tk_focus = 0; // [U6 orig] PB-4b-5c-5c: the key C (0497 0): the direction read's 0x165D6 writes 0492 0
          else if (spell == 0x61 && focus == 2 && u6_cursor_active() && magic->is_waiting_for_obj() && !magic->u6_target_given())
            u6_ench_start2 = ench_iv ? 1 : 0; // [U6 orig] PB-4b-5c-5d-5: a row press keeps 0492 2 (0x15C80); Enchant 0x24810 no 0492 write
        }
      } else
        magic->cast_spell_directly(input.spell_num);
    }

    if (u6_latch_pending && magic->is_waiting_for_direction()) {
      // [U6 orig] PB-4b-5c-5d-2: 0x2542D takes the latch's 0x8E (0x170A1, no 0x16399) - Wind Change "nowhere.", the wind B6D9
      u6_latch_pending = false;
      u6_press_dir_pending = false;
      u6_press_dir_end();
      magic->resume();
    }
    if(refused()) return;
    finish_u6_magic_prompt(false);
    for (; magic->is_waiting_to_talk();) {
      talk(magic->get_actor_from_script());
      magic->resume();
      if(refused()) return;
    }

    // [U6 orig] PB-4b-5c-5c-2c: 0x22419-0x2242C / 0x24283-0x24290 - 0493 / 0494 as the Cast left them, a given target's too
    const bool u6_cell = u6_tk_focus < 0 && u6_cell_known && is_u6_magic_input();
    // [U6 orig] 0x22419 / 0x24283: keep the cell through the target read and Pickpocket's victim read.
    if (!u6_cursor_active() && u6_tk_focus < 0 && !pickpocket_adjacent && !magic->u6_location_spell(0x46)
        && (is_u6_magic_input() || magic->is_waiting_for_spell()))
      u6_cell_known = false;
    if (magic->is_waiting_for_location() || magic->is_waiting_for_obj()) {
      if (u6_read_range >= 0)
        u6_sdir_range = u6_read_range;
      u6_obj_press_map = u6_obj_press_inv = false; // (PB-4b-5c-5d-4d / 4e: a new read)
      get_target("");
      if (u6_cell)
        u6_place_cell();
      if (u6_ench_start2 >= 0) {
        // [U6 orig] PB-4b-5c-5d-5: Enchant's read at 0492 2 under 04C0 0x92 (0x24810, 0x17099 -> 0x16399, no cursor write): the inventory
        // cursor at 0499 / 049A, 0493 / 0494 kept for a TAB - as the hidden read's TAB to the inventory, without its 5, 5
        InventoryView *eiv = view_manager->get_inventory_view();
        if (u6_ench_start2 == 1 && eiv && view_manager->get_current_view() == (View *) eiv) {
          map_window->set_show_cursor(false);
          eiv->set_show_cursor(true);
          eiv->grab_focus();
          u6_ench_inv_read = true;
          input.select_from_inventory = true;
          u6_panel_pixel();
        } else if (getenv("U6_OBJLIST_TRACE"))
          fprintf(stderr, "U6OBJLIST stop: Enchant's read at 0492 2 from a non-inventory panel (04C0 forced 0x92, PB-4b-5c-5d-5, recorded)\n");
        u6_ench_start2 = -1;
      }
      if (u6_tk_focus == 2 && !u6_cast_panel_start(U6_TK_TARGET)) {
        u6_tk_focus = -1;
        u6_cell_known = false;
      }
      if (u6_tk_focus == 1 && u6_cell_known)
        u6_place_cell();
      // [U6 orig] PB-4b-5c-1: a spell dispatched at 0492 0 reads its target with no cursor (223BC.c 32-37: 04BE = 1, 0495 only
      // when 0492 != 0, 0x17099; 24235.c 26-31 the same, 0492 saved / restored) - the first read only; a later read's 0492
      // (TAB / map Enter / an inventory pick / the mouse) is unmodelled: a traced stop
      const uint8 sr = game_type_u6() && mode == INPUT_MODE ? magic->u6_take_spell_read() : 0;
      if (sr == 1) {
        u6_prompt_hide_cursor();
        u6_spell_hidden = true;
      } else if (sr == 2 && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: a focus-0 spell's later target read (PB-4b-5c-3, recorded)\n");
    }
    else if (magic->is_waiting_for_direction()) {
      get_direction("");
      // [U6 orig] PB-4b-5c-3a: a spell's direction read is 0x17099 with 04BE = 0 (Wind Change 0x25427-0x2542D; Telekinesis
      // 23E67.c 63-69); each time the read reaches 16399.c 84-87 with 04BE 0 and 0497 0 it runs 0x16125(0) and 0492 = 0 - no
      // keyboard cursor. nuvie's get_direction shows the use cursor (0492 1's, §220e). With 0497 set (sticky: TAB from 0492 0, 101-102)
      // 0492 stays as it stood. At focus 1 draw the known cell (0x12AD9), leaving the pixels and picks alone.
      // Unverified sticky Cast starts keep nuvie's cursor and the traced stop.
      if (game_type_u6() && !game->is_new_style() && mode == INPUT_MODE && (last_mode == CAST_MODE || last_mode == SPELL_MODE)) {
        if (u6_0497 == 0 || last_mode == SPELL_MODE || u6_dir_focus == 0) {
          map_window->set_show_use_cursor(false);
          map_window->set_show_cursor(false);
          u6_spell_dir_hidden = true;
        } else if (u6_dir_focus == 1 && u6_cell_known) {
          u6_sdir_map_focus(true);
        } else if (u6_dir_focus != 2 || !u6_cast_panel_start(input.type == EVENTINPUT_MAPCOORD ? U6_TK_DIR : U6_WIND_DIR)) {
          u6_cell_known = false;
          if (getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST stop: a Cast spell's direction read with 0497 set (PB-4b-5c-3b-2, recorded)\n");
        }
      }
    }
    else if (magic->is_waiting_for_inventory_obj()) {
      Actor *victim = magic->get_actor_from_script();
      get_inventory_obj(victim);
      if (u6_latch_pending && victim && u6_pp_read()) {
        // [U6 orig] PB-4b-5c-5d-2: 0x243BE takes the latch's 0x8E - B6B3 is the victim still: its name, "No effect"
        u6_latch_pending = false;
        u6_pp_8e = true;
        map_window->set_show_cursor(false);
        endAction();
        magic->resume(); // (not by doAction: the user still paused by the spell's path)
        if(refused()) return;
        finish_u6_magic_prompt(false);
        endAction(true);
      }
    } else if (magic->is_waiting_for_spell()) {
      const bool latch = u6_latch_pending; // [U6 orig] PB-4b-5c-5d-3a: 0x2498C takes it - B6B3 the staff's record still
      u6_latch_pending = false;
      if (game->get_game_type() == NUVIE_GAME_U6) {
        // [U6 orig] plan 109i-42 §186: Enchant 0x2490F-0x2496B looks for the controlled actor's readied books again
        // (nuvie used the last Cast's book); none: the original's 0x213E1 walks record 0 (EB96 = 0, unguarded) -
        // unsupported, no list and no spell ("none")
        Obj *b1, *b2;
        Magic::u6_readied_books(player->get_actor(), b1, b2);
        if (b1 == NULL) {
          if (getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST spell list: no readied spellbook (the original walks record 0) - unsupported, none\n");
          u6_ench_read0492 = -1; // (PB-4b-5c-5d-4e: no list read - the commit flag kept)
          select_spell_num(-1);
        } else {
          get_spell_num(player->get_actor(), b1, b2);
          const int latched = latch ? u6_ench_spell((sint16) u6_pick_rec) : -1;
          if (latched >= 0) {
            view_manager->close_spell_mode();
            magic->resume_with_spell_num((uint8) latched); // (not by doAction: the user still paused by the spell's path)
            if(refused()) return;
            finish_u6_magic_prompt(false);
            endAction(true);
          }
        }
      } else
        get_spell_num(player->get_actor(), magic->get_spellbook_obj());
    } else {
      endAction(true);
    }
  } else if (mode == MULTIUSE_MODE) {
    if (input.loc) // on map
    {
      set_mode(MOVE_MODE);
      multiuse(input.loc->sx, input.loc->sy);
    } else // tryed on views/gumps
    {
      Obj *obj = input.obj; // newAction(USE_MODE) will NULL input.obj
      if (!obj) // not sure if this is needed
      {
        set_mode(MOVE_MODE);
        return;
      }

      if (usecode->is_readable(obj)) // look at a scroll or book
      {
        set_mode(LOOK_MODE);
        u6_look_and_end(obj);
        return;
      }
      set_mode(USE_MODE);
      use(obj);
    }
  } else if (cursor_mode) {
    MapCoord loc = map_window->get_cursorCoord(); // need to preserve locations if a target is needed
    uint16 cursor_x = loc.x - map_window->get_cur_x();
    uint16 cursor_y = loc.y - map_window->get_cur_y();
    bool u6 = game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style();
    if (u6)
      u6_0497 = 0; // [U6 orig] W6-1b-6a-2c-3b-1: 16399.c 242-246 - the focus-1 Enter with 04BE = 0 clears 0497

    // [U6 orig] plan 109i-42 §220a: Enter on the idle map cursor (0x16A0F): without a right-click command (ds:2CC5 ==
    // 0xFF) the key is 0x8E, which no main-loop table takes: "what?\n" (0x3D32:00CC) - nuvie's idle Enter path
    if (u6 && game->get_command_bar()->get_selected_action() == -1) {
      map_window->set_show_cursor(false);
      cursor_mode = false;
      set_mode(MOVE_MODE);
      doAction();
      return;
    }
    if (!game->get_command_bar()->try_selected_action_a9()) // no input needed
    {
      map_window->set_show_cursor(false);
      return;
    }
    map_window->moveCursor(cursor_x, cursor_y);
    if (u6) // [U6 orig] §220a: Enter writes B6A3/B6A5 = 16 * the cursor (0x16A3F-0x16A52)
      u6_note_cursor_square(loc.x, loc.y, loc.z);
    u6_enter_pick = true; // [U6 orig] §220p: the idle Enter too (0x16A3A)
    select_target(loc.x, loc.y, loc.z); // the returned location
    u6_enter_pick = false;
  } else if (mode == SCRIPT_MODE) {
    if(scriptThread != NULL) {
      uint8 script_state = scriptThread->get_state();
      switch (script_state) {
        case NUVIE_SCRIPT_GET_DIRECTION :
          if (input.type == EVENTINPUT_MAPCOORD_DIR) {
            scriptThread->resume_with_direction(get_direction_code(input.loc->sx, input.loc->sy));
          }
          break;
        case NUVIE_SCRIPT_GET_TARGET :
        case NUVIE_SCRIPT_GET_OBJ :
          if (input.type == EVENTINPUT_MAPCOORD) {
            scriptThread->resume_with_location(MapCoord(input.loc->x, input.loc->y, input.loc->z));
          }
          break;
        default: break;
      }

      script_state = scriptThread->get_state();
      switch (script_state) {
        case NUVIE_SCRIPT_GET_DIRECTION :
          get_direction("");
          break;
        case NUVIE_SCRIPT_GET_TARGET :
            get_target("");
          break;

        case NUVIE_SCRIPT_FINISHED:
          delete scriptThread;
          scriptThread = NULL;
          endAction(true);
          return;

        default: break;
      }
    }
  } else
    cancelAction();
}

/* Cancel the action for the current mode, switch back to MOVE_MODE if possible. */
void Event::cancelAction() {
  if (game->user_paused())
    return;
  if (view_manager->gumps_are_active() && (magic == NULL || !magic->is_waiting_for_inventory_obj()))
    return close_gumps();
  if (mode == INPUT_MODE) // cancel action of previous mode
  {
    // [U6 orig] plan 109i-42 §220k: the first target read of a command (0x14251) ends with "what?\n" on any result but
    // 0x8E (0x142BB) - Use too; nuvie's USE_MODE cancel printed nothing. Decided here, in INPUT, before endAction (Use's
    // sub-prompts - scripts, callbacks, an instrument's key redirect - keep their own texts)
    if (game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && last_mode == USE_MODE && u6_first_prompt()) {
      endAction(); // back to USE_MODE
      scroll->display_string("what?\n");
      endAction(true);
      return;
    }
    bool scoped=game->get_game_type()==NUVIE_GAME_U6 && u6_magic_prompt;
    if(scoped) finish_u6_magic_prompt(true);
    if (magic != NULL && magic->is_waiting_for_inventory_obj()) {
      if(scoped) { /* the prompt's own UI was already released above */ }
      else if (!game->is_new_style() && game->get_party()->get_leader() != -1) {
        view_manager->get_inventory_view()->release_focus();
        view_manager->get_inventory_view()->set_party_member(game->get_party()->get_leader());
      } else
        view_manager->get_inventory_view()->Hide();
    } else {
      if (usecode) {
        if (usecode->is_script_running()) {
          // [U6 orig] plan 123: 0x35197 - no direction for the telescope (U6's one use script): the panel stays as it is
          if (!game->is_new_style() && game->get_game_type() == NUVIE_GAME_U6)
            view_manager->get_inventory_view()->release_focus();
          else if (!game->is_new_style()
              && game->get_party()->get_leader() != -1) //FIXME consolidate this logic with magic script logic above
          {
            view_manager->get_inventory_view()->release_focus();
            view_manager->get_inventory_view()->set_party_member(game->get_party()->get_leader());
          }
//              else
//                  view_manager->close_all_gumps();
        }
      }
      if (last_mode == DROP_MODE && drop_obj && u6_drop_active && u6_drop_asking) {
        scroll->display_string("0   \n"); // [U6 orig] 0x30B43: an abandoned quantity counts as 0
        endAction();
        endAction(true);
        return;
      }
      if (last_mode == PUSH_MODE) {
        if (push_obj && u6_inv_move && u6_inv_asking_qty) {
          scroll->display_string("0   \n"); // [U6 orig] 0x30B43: an abandoned quantity counts as 0
          endAction();
          endAction(true);
          return;
        }
        if (push_obj || push_actor) {
          if (move_in_inventory)
            scroll->display_string("nobody.\n");
          else
            scroll->display_string("nowhere.\n");
          endAction();
          endAction(true);
          return;
        }
      }
    }
    endAction();
    cancelAction();
    return;
  }

  if (mode == MOVE_MODE) {
    player->pass();
  } else if (mode == CAST_MODE || (game->get_game_type()==NUVIE_GAME_U6 && mode==SPELL_MODE)) {
    const bool tk_hit = u6_spell_dir_keep_pick && u6_cmd_focus2 && magic->is_waiting_for_location();
    u6_ench_focus_commit(); // (PB-4b-5c-5d-4e: a cancel of Enchant's list)
    if (u6_ench_inv) { // (PB-4b-5c-5d-4c-2: a cancel of Enchant's switched read - no close_spell_mode on this path)
      u6_ench_inv = false;
      u6_cast_foreign = false;
      u6_cast_focus_close(true);
    }
    if (u6_ench_cursor) { // (PB-4b-5c-5d-4d: the list's map cursor, when the cancel bypasses select_spell_num)
      u6_ench_cursor = false;
      map_window->set_show_cursor(false);
    }
    if (u6_spell_dir_keep_pick) // (PB-4b-5c-3b-1: a direction read's returned key writes no B6AF / B6B1 - 16399.c 438-442 is 04C0 0xA1's)
      u6_spell_dir_keep_pick = false; // (consumed here, before the script resumes)
    else
      u6_set_pick(-1, -1); // [U6 orig] §220o: the list's cancel (0x16F7B) / the typed cancel (0x1695F)
    if (magic->is_waiting_to_resume()) {
      if (!magic->resume() && tk_hit)
        u6_cmd_focus2 = false; // [U6 orig] 0x14306: no panel commit on a refused resume
    } else {

      scroll->display_string("nothing\n");
      view_manager->u6_ebab_later = view_manager->u6_cast_list; // [U6 orig] W6-1a-2a: "nothing" (259E6.c 114-118)
      view_manager->close_spell_mode();
      view_manager->u6_ebab_later = false;
      view_manager->u6_cast_ebab = NULL; // (the only restore: no spell runs)
      if (mode == CAST_MODE && u6_cursor_active())
        u6_cast_0492 = 0; // [U6 orig] 0x14306 -> 0x145D3: clear focus after the chooser closes.
      // [U6 orig] plan 109i-42 §189: the original's cancel (0x1682C / 0x16F64 -> 0x8F, 0x259E6 "nothing") ends the Cast and
      // the next command runs. nuvie left Magic as the key redirect's target (SpellView::cancel_spell, Esc / Space / the
      // mouse), so the next doAction() went to Magic and ended there (a direct cast, a Get / Look target, ...)
      if (game->get_game_type() == NUVIE_GAME_U6 && callback_target == (CallBack *) magic) {
        callback_target = NULL;
        callback_user_data = NULL;
      }
    }
    if(game->get_game_type()==NUVIE_GAME_U6 && magic->u6_action_refused())
    { u6_pp_res=false;finish_u6_magic_prompt(true);endAction(false);return; } // (PB-4a: no read result left behind)
    // [U6 orig] 0x25CD8 -> 0x14306: normal pixels of the restored inventory before the common erase.
    if (tk_hit && u6_cmd_focus2 && view_manager->get_current_view() == view_manager->get_inventory_view())
      u6_cast_panel_cursor(view_manager->get_inventory_view());
  } else if (mode == USE_MODE) {
    if (usecode->is_script_running()) {
      usecode->get_running_script()->resume_with_nil();
    }

    if (callback_target) {
      message(CB_INPUT_CANCELED, (char *) &input);
      callback_target = NULL;
      callback_user_data = NULL;
    }
  } else if (mode == EQUIP_MODE) {
    // [U6 orig] plan 109i-42 §220b: space / ESC with a cursor up and no command (0x169EB): 0x16125(0) restores the
    // inventory highlight, ds:0492 = 0 (no cursor), the key swallowed; the panel stays. nuvie kept the inventory cursor,
    // its focus and select_from_inventory after endAction
    if (game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style()) {
      InventoryView *iv = view_manager->get_inventory_view();
      if (input.select_from_inventory)
        u6_panel_cursor_erase(); // [U6 orig] plan 109 S14a: 16399:377 - 0x16125(0) before the cursor goes
      iv->set_show_cursor(false);
      if (gui->get_focused_widget() == iv) // release_focus clears the GUI's focus whatever it is
        iv->release_focus();
      input.select_from_inventory = false;
    }
    endAction();
    return;
  } else if (looking_at_spellbook && view_manager->get_spell_view() != NULL) {
    view_manager->get_spell_view()->close_look();
    return;
  } else {
    scroll->display_string("what?\n");
    if (mode == ATTACK_MODE) {
      // [U6 orig] plan 109i-42 §248 (S14 step 5): 0x2DB66-0x2DB69 copy B6B3 to 04A7 after the first input whatever its
      // result - an ESC leaves B6B3 as its last writer set it (0x17099 does not write it), so 04A7 takes that record
      if (game_type_u6() && U6ObjListBridge::get()->atk_index == 0)
        player->u6_attack_record = u6_pick_rec;
      player->subtract_movement_points(10);
      game->get_actor_manager()->startActors(); // end player turn
      endAction();
      return;
    }
  }

  endAction(true);
}

/* Request new EventMode, for selecting a target.
 * Returns true the mode is changed. (basically if a new "select an
 * object/direction for this action" prompt is displayed)
 */
bool Event::newAction(EventMode new_mode) {
  u6_use_first_hidden = u6_use_first_free = false; // §220p: not left to a later command
  map_window->set_looking(false);
  map_window->set_walking(false);
  u6_idle_since = 0; // (PB-4b-5c-5b-2b)

  if (game->user_paused())
    return (false);
  if (new_mode != MOVE_MODE)
    player->u6_past_stop("a command");
  if (game->get_game_type() == NUVIE_GAME_U6) { // plan 112t: the functions 0x13C64 calls for the keys
    U6ObjListBridge::get()->code_run(U6RefCode::H_KEY); // plan 113s S3
    U6ObjListBridge::get()->code_command(new_mode == USE_MODE ? U6RefCode::H_USE : new_mode == LOOK_MODE ? U6RefCode::H_LOOK : new_mode == GET_MODE ? U6RefCode::H_GET
        : new_mode == DROP_MODE ? U6RefCode::H_DROP : new_mode == TALK_MODE ? U6RefCode::H_TALK : new_mode == ATTACK_MODE ? U6RefCode::H_ATTACK
        : new_mode == PUSH_MODE ? U6RefCode::H_MOVE : new_mode == REST_MODE ? U6RefCode::H_REST : new_mode == CAST_MODE || new_mode == SPELL_MODE ? U6RefCode::H_CAST : 0);
  }
  u6_rest_gather_owner = NULL; // a new command cannot be ended by a retired rest timer
  // [U6 orig] plan 109i-42 §220a: a key command from the idle map cursor clears it (0x13E10 / 0x13E34 call 0x16125(0));
  // [U6 orig] plan 109i-42 §220d: the focus before an icon command - 0 no cursor (MOVE_MODE), 1 the idle map cursor,
  // 2 the inventory focus (EQUIP_MODE); keyed on the mode (a cancelled focus leaves select_from_inventory)
  // [U6 orig] 0x141E1 keeps the party focus for Cast. Other commands keep their old routing.
  if (u6_idle_party() && !(new_mode == CAST_MODE && u6_icon_command))
    input.select_from_inventory = false;
  int u6_prev_focus = mode != EQUIP_MODE ? 0 : cursor_mode ? 1 : input.select_from_inventory ? 2 : 0;
  // [U6 orig] plan 109 S14a: the key stubs 0x13CEF (A) / 0x13D7B (C) / 0x13DA4 (D) / 0x13E13 (G M U) / 0x13E37 (T L R)
  // call 0x16125(0) first; an icon (0x141E1) and the mouse do not
  if (u6_prev_focus == 2 && u6_key_cmd && !u6_icon_command)
    u6_panel_cursor_erase();
  // [U6 orig] plan 109 S14b-3: the command's start focus - a key stub sets 0492 (D 2: 0x13DAE, C 3, the others 1); an
  // icon (0x141E1) and the mouse keep it; Attack does not reach the common end
  {
    bool key = u6_key_cmd && !u6_icon_command;
    u6_cmd_focus2 = new_mode != ATTACK_MODE && (key ? new_mode == DROP_MODE : u6_prev_focus == 2);
    u6_rest_focus2 = new_mode == REST_MODE && u6_cmd_focus2; // 0x3A1DD:31 cVar3
    if (new_mode == REST_MODE && u6_cursor_active())
      u6_rest_entry_focus = key ? 1 : u6_prev_focus; // [U6 orig] 0x3A205
  }
  // Combat and a refused Cast set MOVE_MODE directly, so hide the cursor here
  if (cursor_mode && game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style())
    map_window->set_show_cursor(false);
  cursor_mode = false;
// FIXME: make ATTACK_MODE use INPUT_MODE
  if (mode == ATTACK_MODE && new_mode == ATTACK_MODE) {
    close_gumps();
    doAction();
    return (mode == ATTACK_MODE);
  }
  if (looking_at_spellbook && view_manager->get_spell_view() != NULL) // pushed L while looking at spell book
  {
    view_manager->get_spell_view()->close_look();
    return false;
  }
  // since INPUT_MODE must be set to get input, it wouldn't make sense that
  // a mode would be requested again to complete the action
  assert(mode != new_mode);

  // called again (same key pressed twice); equivalent of pressing ENTER so call doAction() to set input
  if (mode == INPUT_MODE && new_mode == last_mode) {
    doAction();
    return (!(mode == MOVE_MODE));
  } else if (mode != MOVE_MODE && mode != EQUIP_MODE) // already in another mode; exit
  {
    cancelAction();
    return (false);
  }
  // [U6 orig] PB-4b-5c-3b-2c-1: after 0x16125(0) the idle key stubs clear 0497 (A 0x13CF4, C 0x13D80, D 0x13DA9,
  // G M U 0x13E18, T L R 0x13E3C), before 0x141F7. A key inside a command read never reaches those stubs.
  const bool u6_attack_command = new_mode == ATTACK_MODE && u6_cursor_active()
      && (u6_icon_command || player->u6_attack_key);
  if (game_type_u6()) {
    if (u6_key_cmd && !u6_icon_command)
      u6_0497 = 0;
    // [U6 orig] 0x141E1 keeps the cell even from focus 2. Other prompts can move it
    // (0x16B23) or restrict its range (Attack, 0x2BA04).
    u6_prompt_cell = false;
    u6_icon_cx = u6_cell_known ? u6_sdir_cx : 5; // (PB-4b-5c-5b-18: 0493 / 0494 for u6_icon_place_cell)
    u6_icon_cy = u6_cell_known ? u6_sdir_cy : 5;
    const bool rest = u6_cursor_active() && new_mode == REST_MODE;
    const bool ordinary = u6_cursor_active() && u6_ordinary_ground_command(new_mode);
    if (u6_cursor_active() && new_mode == CAST_MODE && u6_key_cmd && !u6_icon_command) {
      u6_store_cell(5, 5); // [U6 orig] 0x13D8A -> 0x13E46: keep focus 3 and sticky 0.
      u6_sdir_range = 7;
    } else if ((ordinary || rest) && u6_key_cmd && !u6_icon_command) {
      u6_store_cell(5, 5); // 0x13E10 / 0x13E34
      u6_sdir_range = new_mode == GET_MODE || new_mode == USE_MODE || new_mode == PUSH_MODE ? -1 : 7;
    } else if (!u6_attack_command && !((ordinary || rest) && u6_icon_command) && new_mode != COMBAT_MODE && new_mode != SPELL_MODE
             && !(new_mode == CAST_MODE && u6_icon_command))
      u6_cell_known = false;
  }
  move_in_inventory = false;

  set_mode(new_mode);
  if (new_mode != COMBAT_MODE)
    game->set_mouse_pointer(1);
  switch (new_mode) {
    case CAST_MODE:
      u6_cast_icon = u6_icon_command && game_type_u6(); // [U6 orig] §220o
      // [U6 orig] PB-4b-5b: 0492 at the Cast's start - the key C 3 (0x13D85), the icon keeps the idle focus (0x141E1; the
      // list under an entry 1 / 2 is unmodelled - PB-4b-5b-x, recorded)
      u6_cast_0492 = u6_cast_icon ? (sint8) u6_prev_focus : 3;
      /* TODO check if spellbook ready before changing mode */
      scroll->display_string("Cast-");
      // [U6 orig] 0x141E1/0x141F7: aboard, "Cast-" + "Not while aboard ship!\n" before any spellbook test; the only way
      // into the spell routine 0x25CEF is this command (its one caller 0x14249), so this also covers use_spellbook
      if (game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard()) { // ds:2C54 == ds:8E50 (plan 109i-42 §210)
        u6_cmd_focus2 = false; // [U6 orig] plan 109 S14b-3: 0x141F7 refuses before 0x1421B - no common end 0x14306
        scroll->display_string("Not while aboard ship!\n");
        endAction(true);
        return false;
      }
      if (!magic->start_new_spell()) {
        u6_cmd_complete(); // [U6 orig] plan 109 S14b-3: 0x25CEF returns to 0x1424E -> 0x142CA -> 0x16125(0)
        mode = MOVE_MODE;
        scroll->command_prompt();
      } else {
        key_redirect((CallBack *) magic, NULL);
        if (u6_cast_icon && u6_cast_0492 == 1 && u6_cell_known && u6_cursor_active())
          u6_cast_map_open();
      }
      break;
    case SPELL_MODE: break;
    case LOOK_MODE: look_start();
      u6_icon_prompt_focus(u6_prev_focus);
      break;
    case TALK_MODE: talk_start();
      u6_icon_prompt_focus(u6_prev_focus);
      break;
    case USE_MODE: use_start();
      u6_icon_prompt_focus(u6_prev_focus); // [U6 orig] §220f: the icon's Use (0x1421B directly) keeps the idle focus
      break;
    case GET_MODE:
      // [U6 orig] 0x141E1/0x141F7: "Get-" + "Not while aboard ship!\n" aboard (plan 30; ds:2C54 == ds:8E50, §210)
      if (game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard()) {
        u6_cmd_focus2 = false; // [U6 orig] plan 109 S14b-3: 0x141F7 refuses before 0x1421B - no common end 0x14306
        scroll->display_string("Get-");
        scroll->display_string("Not while aboard ship!\n");
        endAction(true);
        return false;
      }
      get_start();
      u6_icon_prompt_focus(u6_prev_focus); // §220f
      break;
    case MULTIUSE_MODE: get_target("");
      if (game->get_party()->is_in_combat_mode())
        player->attack_select_init(false);
      break;
    case ATTACK_MODE: close_gumps();
      // [U6 orig] 0x2DAAA: ds:2C54 == ds:8E50 (plan 109i-42 §210) and roster[2C54]'s type (the player actor) not 0x19C
      if (game->get_game_type() == NUVIE_GAME_U6
          && player->u6_aboard()
          && player->get_actor()->get_obj_n() != OBJ_U6_SHIP) {
        // [U6 orig] 0x2DA99: "Attack" + "-" + "Not while aboard ship!\n" (the one aboard text, no balloon one) when
        // aboard anything but the ship 0x19C, then the common prompt 0x145DD (plan 44)
        scroll->display_string("Attack-");
        scroll->display_string("Not while aboard ship!\n");
        endAction(true);
        return false;
      }
      if (game->get_game_type() != NUVIE_GAME_U6) {
        scriptThread = game->get_script()->call_function_in_thread("player_attack");
        mode = SCRIPT_MODE;
        scriptThread->start();
        switch (scriptThread->get_state()) {
          case NUVIE_SCRIPT_GET_TARGET: get_target(""); break;
        }
        break;
      }
      // [U6 orig] 0x2DB0C: 0x2D7B5 counts the readied weapons into ds:1A25 and sets ds:1A27 = 0 (plan 109i-42 §143b)
      U6ObjListBridge::get()->player_attack_begin(player->get_actor());
      u6_attack_cell = u6_attack_command;
      player->attack_select_init(true, u6_attack_cell);
      if (u6_attack_cell) {
        // [U6 orig] 0x1416A keeps the map cell and focus. Keyboard A sets its own start cell.
        if (u6_icon_command)
          u6_icon_place_cell();
        u6_clamp_attack_cell(player->u6_first_attack_range());
      }
      u6_attack_hidden_first = u6_attack_cell && u6_icon_command && u6_prev_focus == 0;
      if (u6_attack_cell && u6_icon_command && u6_prev_focus == 2)
        moveCursorToMapWindow(); // Keep the pre-existing map Attack from panel focus.
      else
        map_window->set_show_cursor(!u6_attack_hidden_first);
      break;
    case PUSH_MODE:
      // [U6 orig] 0x141E1/0x141F7: Cast, Get, Drop and Move (table cs:2106) print "%s-" and then
      // "Not while aboard ship!\n" (2D32:0315) while the party is aboard (ds:2C54 == ds:8E50, Player::u6_aboard, §210)
      if (game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard()) {
        u6_cmd_focus2 = false; // [U6 orig] plan 109 S14b-3: 0x141F7 refuses before 0x1421B - no common end 0x14306
        scroll->display_string("Move-");
        scroll->display_string("Not while aboard ship!\n");
        endAction(true);
        return false;
      }
      push_start();
      u6_icon_prompt_focus(u6_prev_focus); // §220f
      break;
    case DROP_MODE:
      // [U6 orig] 0x141E1/0x141F7: "Drop-" + "Not while aboard ship!\n" aboard (before the EQUIP fallthrough; §210)
      if (game->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard()) {
        u6_cmd_focus2 = false; // [U6 orig] plan 109 S14b-3: 0x141F7 refuses before 0x1421B - no common end 0x14306
        scroll->display_string("Drop-");
        scroll->display_string("Not while aboard ship!\n");
        endAction(true);
        return false;
      }
      // [U6 orig] plan 109i-42 §219x: the keyboard D (0x13D9E -> 0x13DCA), not aboard: a panel other than the selected
      // member's inventory (04C0 != 0x92 or 04B3 != 2C54) becomes it, dirty, the refresh 0x13A67 (its solo clamp)
      if (game->get_game_type() == NUVIE_GAME_U6 && u6_drop_key_panel && !game->is_new_style()) {
        sint8 sel = player->u6_selected_slot();
        InventoryView *iv = view_manager->get_inventory_view();
        // (R2b-2c-1a: 04B3 past the roster is never 2C54 - 13DE0 compares the whole word)
        if (sel >= 0 && (view_manager->get_current_view() != iv || iv->get_party_member_num() != (uint8)sel || view_manager->u6_oob >= 0)) {
          view_manager->set_inventory_mode();
          iv->set_party_member((uint8)sel);
          view_manager->u6_set_033a();     // [U6 orig] plan 109 §513 2b-4a: 0x13DF4 033A = 1, then 0x13A67 at once (0x13DFA)
          view_manager->u6_panel_refresh();
        }
      }
      drop_start();
      // [U6 orig] plan 109i-42 §220d: an icon Drop keeps the idle focus - no cursor or the map cursor: no inventory focus
      // and the panel kept (0x141E1 writes neither 0492 nor 04C0); the inventory focus: as below
      if (u6_icon_command && game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && u6_prev_focus != 2) {
        u6_icon_prompt_focus(u6_prev_focus);
        break;
      }
      // drop to EQUIP_MODE (move cursor to inventory)
      if (u6_key_cmd && !u6_icon_command && game_type_u6()) { // [U6 orig] 0x13DC0-0x13E01: 0499 = 3, 049A = 0, 0x16125(1)
        view_manager->get_inventory_view()->u6_cursor_set_0499(3, 0);
        moveCursorToInventory();
        u6_panel_pixel();
        break;
      }
      if (u6_icon_command && game_type_u6())
        u6_icon_place_cell(); // (the inventory focus: for a later TAB)
    case EQUIP_MODE: // if this was called from moveCursorToInventory, the
      // mode has now changed, so it wont be called again
      moveCursorToInventory();
      break;
//		case DROPCOUNT_MODE:
//			get_scroll_input(); /* "How many?" */
//			break;
    case REST_MODE:rest_time = rest_guard = 0;
      rest();
      break;
    case COMBAT_MODE: toggle_combat();
      mode = MOVE_MODE;
      break;
    default: cancelAction(); // "what?"
      return (false);
  }
  return (true); // ready for object/direction
}

/* Revert to default MOVE_MODE. (walking)
 * This clears visible cursors, and resets all variables used by actions.
 */
void Event::endAction(bool prompt) {
  u6_attack_hidden_first = false;
  u6_attack_cell = false; // [U6 orig] 0x2DBCB-0x2DBD6: Attack teardown keeps the cell.
  u6_rest_guard_close();
  u6_tk_drop_alt();
  const bool tk_panel = u6_tk_focus == 2;
  u6_tk_opening = false;
  u6_tk_dir_rec = -1;
  if (u6_dir_rec0 != NO_DIR_REC && u6_dir_rec0 != u6_pick_rec)
    u6_dir_rec_changed = u6_pick_rec;
  u6_dir_rec0 = NO_DIR_REC;
  const bool sdir_inv = u6_spell_dir_inv; // (PB-4b-5c-3b-2a: the inventory widget's GUI focus released below, however the read ends)
  const bool sdir_retained = u6_spell_dir_retained;
  const bool mdir2 = u6_mdir == 2; // (PB-4b-5c-5b-12: 0492 2 on any panel, kept to the common end)
  u6_mdir = -1; // [U6 orig] W6-1b-6a-2c-3b-1: the focused direction read ends with its prompt (any way)
  if (last_mode == USE_MODE && u6_first_prompt()) { // [U6 orig] §220p: Use's first read ends - its cursor state for the helper
    u6_use_first_hidden = u6_prompt_no_cursor;
    u6_use_first_free = !input.get_direction;
  }
  u6_prompt_was_hidden = u6_prompt_no_cursor; // §220h: read by u6_drop_select right after the object pick
  u6_prompt_no_cursor = false; // [U6 orig] §220c: the prompt is over
  u6_spell_hidden = false; // (PB-4b-5c-1)
  if (mode != INPUT_MODE || last_mode != CAST_MODE || input.type != EVENTINPUT_MAPCOORD || !input.u6_map_pick)
    u6_tk_focus = -1;
  u6_spell_dir_hidden = false; // (PB-4b-5c-3a)
  u6_spell_dir_focus = false; // (PB-4b-5c-3b-1)
  u6_spell_dir_inv = false; // (PB-4b-5c-3b-2a)
  u6_spell_dir_retained = false;
  u6_rest_gather_owner = NULL;
  if (prompt) {
    scroll->command_prompt();
  }

  if (mode == PUSH_MODE) {
    push_obj = NULL;
    push_actor = NULL;
    map_window->reset_mousecenter();
    u6_inv_move = false;
    u6_inv_asking_qty = false;
    u6_inv_qty = 0;
    u6_inv_owner = NULL;
    u6_inv_preset_actor = NULL;
    u6_inv_preset_obj = NULL;
  } else if (mode == DROP_MODE) {
    drop_obj = NULL;
    drop_qty = 0;
    u6_drop_active = false;
    u6_drop_asking = false;
    u6_drop_preset = false;
    drop_from_key = false;
  } else if (mode == REST_MODE) {
    rest_time = rest_guard = 0;
    scroll->set_using_target_cursor(false);
    u6_rest_song_end();
  }
  if (cursor_mode || mode == EQUIP_MODE) {
    cursor_mode = false;
    map_window->set_show_cursor(false);
  }
  if (mode == ATTACK_MODE) // FIXME: make ATTACK_MODE use INPUT_MODE
  {
    map_window->set_show_cursor(false);
  }

  // Revert to the previous mode, instead of MOVE_MODE.
  /* Switching from INPUT_MODE, clear state indicating the type of input
       to return, but leave returned input. Clear returned input only when
       entering INPUT_MODE, or deleting Event. */
  if (/*game->user_paused() ||*/ mode == INPUT_MODE || mode == KEYINPUT_MODE) {
    // [U6 orig] plan 109 S14b-1: an inventory pick leaves ds:0492 at 2 (16399:255) until the command's common end; a
    // cursor hidden by space / ESC (0492 0) or a map read (0492 1) does not
    if (mode == INPUT_MODE && game_type_u6() && !input.get_text) { // S14b-3: a text read (0x16D3A / 0x1737A) keeps 0492
      u6_cmd_focus2 = tk_panel || sdir_retained || mdir2 || (input.select_from_inventory && !u6_prompt_was_hidden);
      u6_cmd_sdir_retained = (tk_panel || sdir_retained || sdir_inv) && last_mode == CAST_MODE;
      if (sdir_retained && last_mode == SPELL_MODE && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: a direct cast's direction read - retained focus 2 (no common end commit, PB-4b-5c-3b-2b-3a, recorded)\n");
    }
    if (mode == INPUT_MODE)
      u6_press_dir_end(); // plan 49
    if (mode == INPUT_MODE && !input.get_text)
      u6_leave_cross();
    mode = last_mode;
//        callback_target = 0;
    input.get_text = false;
//        input.select_from_inventory = false; // indicates cursor location
    input.get_direction = false;
    do_not_show_target_cursor = false;
    map_window->set_show_use_cursor(false);
    map_window->set_show_cursor(false);
    if (!game->is_new_style())
      view_manager->get_inventory_view()->set_show_cursor(false);
    if (sdir_inv || tk_panel || mdir2 || u6_ench_inv_read) // after taking the command's focus above (5d-5: Enchant's read begun at 0492 2)
      u6_release_inv_focus();
    u6_ench_inv_read = false;
//    game->set_mouse_pointer(0);
    return;
  } else if (!looking_at_spellbook) {
    // [U6 orig] PB-4b-5c-3b-2b-3: 0x25CD8 restores EBAB before 0x14306. Stats forces even an
    // inventory cell onto the command row. Inventory keeps the shared cell, party skips the erase.
    if (mode == CAST_MODE && u6_cmd_sdir_retained) {
      u6_cmd_sdir_retained = false;
      ActorView *av = view_manager->get_actor_view();
      InventoryView *iv = view_manager->get_inventory_view();
      if (u6_cmd_focus2 && av && iv && view_manager->get_current_view() == av) {
        int c, r;
        iv->u6_cursor_0499(c, r);
        u6_sdir_stats_cursor(c, false);
      }
    }
    // [U6 orig] plan 109 S14b-1: the command's own end (Talk ends after its conversation: talk / Converse)
    if (game_type_u6() && (mode == CAST_MODE || mode == LOOK_MODE || mode == GET_MODE || mode == DROP_MODE
        || mode == PUSH_MODE || mode == USE_MODE || mode == REST_MODE)) {
      u6_use_tail(true);
      u6_cmd_complete();
    }
    set_mode(MOVE_MODE);
  }

  map_window->updateBlacking();
}
// save current mode if switching to WAIT_MODE or INPUT_MODE
void Event::set_mode(EventMode new_mode) {
  if (new_mode != REST_MODE)
    u6_rest_guard_close();
  DEBUG(0,
        LEVEL_DEBUGGING,
        "new mode = %s,  mode = %s, last mode = %s\n",
        print_mode(new_mode),
        print_mode(mode),
        print_mode(last_mode));
  if (new_mode == WAIT_MODE && (last_mode == EQUIP_MODE || last_mode == REST_MODE))
    last_mode = mode;
  else if ((new_mode == INPUT_MODE || new_mode == KEYINPUT_MODE))
    last_mode = mode;
  else
    last_mode = MOVE_MODE;
  mode = new_mode;
  if (mode != WAIT_MODE && map_window) { // (plan 128: a new read, or the command over)
    map_window->u6_cross = false;
    u6_cross_noted = false;
  }

  // re-init input state
  if (mode == INPUT_MODE || mode == KEYINPUT_MODE) {
    if (input.target_init) delete input.target_init;
    if (input.str) delete input.str;
    if (input.loc) delete input.loc;
    input.target_init = 0;
    input.str = 0;
    input.loc = 0;
    input.actor = 0;
    input.obj = 0;
    input.use_square_valid = false;
  }
}

void Event::moveCursorToInventory() {
  if (push_actor)
    return;
  if (u6_tk_focus >= 0) {
    u6_tk_drop_alt();
    u6_tk_focus = -1; // outside the tracked TAB routes
    u6_cell_known = false;
  }
  cursor_mode = false;
  if (mode == MOVE_MODE)
    newAction(EQUIP_MODE);
  else {
    map_window->set_show_cursor(false); // hide both MapWindow cursors
    map_window->set_show_use_cursor(false);
    if (!game->is_new_style()) {
      view_manager->get_inventory_view()->set_show_cursor(true);
      view_manager->get_inventory_view()->grab_focus(); // Inventory wants keyboard input
    } else {
      //view_manager->open_container_view(player->get_actor());
    }
  }
  input.select_from_inventory = true;
  remember_u6_magic_prompt();
}

// Note that the cursor is not recentered here.
void Event::moveCursorToMapWindow(bool ToggleCursor) {
  u6_spell_dir_inv = false; // (PB-4b-5c-3b-2a: TAB passed by one of nuvie's gumps - nuvie's own direction cursor from here)
  u6_spell_dir_retained = false;
  input.select_from_inventory = false;
  if (!game->is_new_style()) {
    view_manager->get_inventory_view()->set_show_cursor(false);
    view_manager->get_inventory_view()->release_focus();
  } else {
    //Removed due to delete issues while dragging. view_manager->close_container_view(player->get_actor());
  }
  if (input.get_direction) // show the correct MapWindow cursor
    map_window->set_show_use_cursor(true);
  else if (ToggleCursor && mode == EQUIP_MODE) {
    // [U6 orig] plan 109i-42 §220a: TAB with the inventory focus (0x169C7) goes to the map cursor (ds:0492 = 1) whatever
    // the right-click command. 0493/0494 stay put. Keep nuvie's centre when the cell is unknown.
    if (game->get_command_bar()->get_selected_action() == -1
        && !(game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style()))
      mode = MOVE_MODE;
    else {
      cursor_mode = true;
      if (game_type_u6() && u6_cell_known)
        u6_place_cell();
      else
        map_window->centerCursor();
      map_window->set_show_cursor(true);
    }
  } else
    map_window->set_show_cursor(true);

//    map_window->grab_focus(); FIXME add move() and keyhandler to MapWindow, and uncomment this
}

/* [U6 orig] plan 109 S14a: 0x16125(0) -> 0x15747 with ds:0492 == 2 and ds:04C0 == 0x92 (16125:13 / :72; 15747:31-41):
 * B6DF = 0; B6AF = B6B1 = -1; 0x1E4B7 - a grid cell: B6B3 = E70F[cell] (0 -> -1), B6AF = cell + 1; the owner icon:
 * B6B3 = E709, B6AF / B6B1 = the centre ds:2C56 / 2C58 when E709 < 0x100, else B6AF = 0; otherwise B6B3 = -1 and
 * 0x1E55E - a doll slot (the original slot by screen position): B6B3 = E6E4[slot] (0 / 1 -> -1), B6AF = slot; else -1.
 * nuvie's inventory view with its cursor shown stands for 0492 2 / 04C0 0x92; the caller checks the moment. */
/* [U6 orig] 0x16125(0): the cursor erased - the cell's values into the pick (B6B3 / B6AF / B6B1 / B6DF). Plan 109 §513:
 * 16125.c:62-82 redraws a doll slot holding a record (ds:049A 0..2, 0x15747 0x9B: all eight slots, ds:054B / ds:0559) with
 * the grid's 0x15371 - its quantity stays drawn until the doll's next full redraw 0x1DB44 (the DollWidget trace). The cell
 * is the one u6_panel_cursor_values last computed when it is these values */
void Event::u6_panel_cursor_commit(int rec, int px, int py) {
  U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_FOCUS); // plan 113s S3c-3a: 0x162A3
  u6_panel_pixel();
  u6_pick_rec = rec; u6_pick_x = px; u6_pick_y = py; u6_pick_dark = 0;
  if (u6_lv_ok && (u6_lv_area == 0 || u6_lv_area == 2) && rec >= 0 && rec == u6_lv_rec && px == u6_lv_px && py == u6_lv_py) { // plan 113s S3c-2c
    const int w = U6ObjListBridge::get()->record_word(rec);
    if (w >= 0) U6ObjListBridge::get()->code_raw(game->get_obj_manager()->get_obj_tile_num(w & 0x3FF) + (w >> 10 & 0x3F));
  }
  if (u6_lv_ok && u6_lv_area == 2 && u6_lv_obj && rec == u6_lv_rec && px == u6_lv_px && py == u6_lv_py) {
    if (view_manager->u6_latent_doll_hang((uint8)u6_lv_loc, u6_lv_obj))
      return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-2b: 16125.c 73-80's 0x15371 in the latent state - a stack's digit plot never returns
    InventoryView *iv = view_manager->get_inventory_view();
    if (iv && iv->get_doll_widget()) iv->get_doll_widget()->u6_trace_mark((uint8)u6_lv_loc, u6_lv_obj, view_manager->u6_window);
  } else if (u6_lv_ok && u6_lv_area == 0 && u6_lv_obj && rec >= 0 && rec == u6_lv_rec && px == u6_lv_px && py == u6_lv_py) {
    // [U6 orig] plan 109 §513 C3: 16125.c 73-80 - a grid cell (049A 0..2, 0x9B, B6B3 >= 0) is redrawn by 0x15371 in the
    // current window (0xB6D0 in play): its glyph -2 until the next 0x1DF45
    InventoryView *iv = view_manager->get_inventory_view();
    if (iv && iv->get_inventory_widget()) iv->get_inventory_widget()->u6_grid_trace_mark(px - 1, u6_lv_obj, view_manager->u6_window);
  } else if (u6_lv_ok && u6_lv_area == 2 && !u6_lv_obj && rec < 0 && rec == u6_lv_rec && px == u6_lv_px && py == u6_lv_py) {
    // [U6 orig] plan 109 §513 C2a-3c-2: 16125.c 83-93 - B6B3 < 0: (049A, 0499) == (1, 2), the original slot 5 = nuvie's
    // ACTOR_ARM_2 (location 4), with (E70D ? E70B : E6F9[04B3]) is 0x185, else 0x19A. (A record 0 / 1 in nuvie's slot:
    // not reproduced.)
    InventoryView *iv = view_manager->get_inventory_view();
    if (iv && iv->get_doll_widget())
      iv->get_doll_widget()->u6_trace_tile_mark((uint8)u6_lv_loc, (u6_lv_loc == 4 && view_manager->u6_two_hand_flag()) ? 0x185 : 0x19A);
  }
  u6_lv_ok = false;
}

bool Event::u6_panel_cursor_values(int &rec, int &px, int &py, bool need_shown) {
  u6_lv_ok = false;
  if (!game_type_u6() || game->is_new_style())
    return false;
  U6ObjListBridge *b = U6ObjListBridge::get();
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  if (b->active() && av && view_manager->get_current_view() == av) { // [U6 orig] S14b-4: 04C0 0x90 (15747:43-47)
    if (need_shown && !av->get_show_cursor())
      return false;
    rec = px = py = -1;
    return true;
  }
  if (!b->active() || !iv || view_manager->get_current_view() != iv || (need_shown && !iv->get_show_cursor()))
    return false;
  int area, x, y;
  iv->u6_cursor_cell(area, x, y);
  rec = -1; px = -1; py = -1;
  if (area == 0) { // INVAREA_LIST: the visible cell (get_objAtCursor is scroll-adjusted, as E70F)
    Obj *o = iv->get_objAtCursor();
    if (o) {
      rec = b->obj_record(o);
      if (rec < 0)
        return false; // an object the model has no record for: nuvie cannot say
    }
    px = y * 4 + x + 1;
  } else if (area == 1) { // INVAREA_TOP: E709
    if (u6_inv_root == -2)
      return false;
    rec = u6_inv_root;
    if (u6_inv_root < 0x100) {
      uint16 cx, cy;
      map_window->u6_effect_centre(cx, cy);
      px = cx; py = cy;
    } else
      px = 0;
  } else if (area == 2) { // INVAREA_DOLL: nuvie location -> the original slot (0x1E55E's rectangles)
    static const int orig_slot[8] = {0, 1, 4, 2, 5, 3, 6, 7};
    if (x < 0 || x > 7)
      return false;
    Obj *o = iv->get_objAtCursor();
    if (o) {
      rec = b->obj_record(o);
      if (rec < 0)
        return false;
      if (rec == 0 || rec == 1)
        rec = -1;
    } else
      rec = view_manager->u6_doll_cut(x); // plan 112j: B6B3 = the number, its record outside the main list too
    px = orig_slot[x];
  } // INVAREA_COMMAND: -1 / -1 / -1
  // plan 109 §513: the cell these values describe, for the doll trace of the commit (0x16125(0)) that takes them
  u6_lv_area = area; u6_lv_loc = x; u6_lv_obj = (area == 2 || area == 0) ? iv->get_objAtCursor() : NULL; // (C3: the grid cell too)
  u6_lv_rec = rec; u6_lv_px = px; u6_lv_py = py; u6_lv_ok = true;
  return true;
}

/* [U6 orig] plan 109 S14d: ds:0492 = 0 after a successful solo / party command (0x14090) from the idle focus - the
 * cursors hidden, the inventory focus released and nuvie back in MOVE_MODE, as the EQUIP cancel does (no erase here:
 * the command erased already) */
void Event::u6_focus_clear() {
  if (!game_type_u6() || game->is_new_style() || mode != EQUIP_MODE)
    return;
  InventoryView *iv = view_manager->get_inventory_view();
  iv->set_show_cursor(false);
  if (gui->get_focused_widget() == iv)
    iv->release_focus();
  ActorView *av = view_manager->get_actor_view();
  if (av) av->set_show_cursor(false);
  input.select_from_inventory = false;
  endAction(); // EQUIP_MODE -> the map cursor hidden, MOVE_MODE
}

/* §220d / §220f / §220p: an INPUT prompt with no cursor (ds:0492 = 0: the §220c state) */
void Event::u6_prompt_hide_cursor() {
  map_window->set_show_use_cursor(false); // §220f: Get / Move / Use's direction prompt cursor
  map_window->set_show_cursor(false); // also the inventory / actor view cursors
  InventoryView *iv = view_manager->get_inventory_view();
  if (gui->get_focused_widget() == iv)
    iv->release_focus();
  input.select_from_inventory = false;
  u6_prompt_no_cursor = true;
}

/* §220f / §220p: a direction prompt made a free cursor (ds:0495 = 7) */
void Event::u6_prompt_free_cursor() {
  if (input.get_direction) {
    input.get_direction = false;
    map_window->set_show_use_cursor(false);
    map_window->centerCursor();
    map_window->set_show_cursor(true);
  }
}

/* [U6 orig] plan 109i-42 §220p: Use's second-target reads with 04BE = 1 - key / lockpick 0x3241E ("On "), potion 0x32EC2
 * ("On whom: "), orb 0x34E19 ("Where: "): 0x17099 with the first read's prompt rules (§220c). Their pending object is
 * callback_user_data (request_input). */
bool Event::u6_use_target_prompt() {
  if (!game_type_u6() || mode != INPUT_MODE || last_mode != USE_MODE || input.get_text || !callback_target || !callback_user_data)
    return false;
  if (callback_target != static_cast<CallBack *>(static_cast<U6UseCode *>(usecode)))
    return false;
  uint16 n = ((Obj *) callback_user_data)->obj_n;
  return n == OBJ_U6_KEY || n == OBJ_U6_LOCK_PICK || n == OBJ_U6_POTION || n == OBJ_U6_ORB_OF_THE_MOONS;
}

/* [U6 orig] §220p: the helper's cursor - key 0x32453-0x32467: 0492 != 0 -> 0x16125(0), 0492 = 1, 0495 kept; potion /
 * orb: 0492 != 0 -> 1, 0495 = 7. 0492 is 0 when the first read ended with no cursor (§220c) or by Enter on the map
 * cursor (0x16A3A, in a prompt and idle); a free first read (0495 = 7: the hidden TAB 0x16DD1, the icon from the idle
 * cursor) leaves the key's "On " free. nuvie's get_direction / get_target show a cursor (adjacent for the key). */
void Event::u6_use_target_entry() {
  if (!u6_use_target_prompt())
    return;
  u6_focus2_erase(1); // [U6 orig] plan 109 S14b-2: key 0x3245D / potion 0x32EE7 / orb 0x34E57 - 0x16125(0), 0492 = 1
  bool hide = u6_use_first_hidden || u6_enter_pick, free_cursor = u6_use_first_free;
  u6_use_first_hidden = u6_use_first_free = false;
  if (hide)
    u6_prompt_hide_cursor();
  else {
    if (u6_cursor_active()) {
      const uint16 obj = ((Obj *) callback_user_data)->obj_n;
      if (obj == OBJ_U6_POTION || obj == OBJ_U6_ORB_OF_THE_MOONS)
        u6_sdir_range = 7; // 0x32EF1 / 0x34E61
      if (u6_cell_known)
        free_cursor = u6_sdir_range == 7;
    }
    if (free_cursor)
      u6_prompt_free_cursor();
    if (u6_cursor_active() && u6_cell_known)
      u6_place_cell();
  }
}

/* [U6 orig] plan 109i-42 §220d: after an icon's Look / Talk / Drop prompt started (get_target showed the centred map
 * cursor): the idle focus kept - 0: no cursor (the §220c state: TAB brings one, other keys "what?", the mouse picks);
 * 1: the map cursor at its cell (0493 / 0494 kept, PB-4b-5c-5b-18); 2: the inventory focus (the cell for a later TAB). */
void Event::u6_icon_prompt_focus(int prev) {
  if (!u6_icon_command || game->get_game_type() != NUVIE_GAME_U6 || game->is_new_style() || mode != INPUT_MODE)
    return;
  if (prev == 0) {
    u6_prompt_hide_cursor();
  } else if (prev == 1) {
    // [U6 orig] §220f: Get / Move / Use from the icon skip 0x13E10 (0495 = 0xFF): the idle map cursor's 0495 = 7
    // (0x16DD1) stays - a free cursor, not the adjacent-square prompt
    u6_prompt_free_cursor();
    u6_icon_place_cell();
  } else if (prev == 2) {
    u6_icon_place_cell();
    input.get_direction = false; // §220f: the inventory focus kept (Get / Move / Use pick from it)
    map_window->set_show_use_cursor(false); // before: it hides the inventory cursor too
    if (u6_latch_keep_stats) { // (the latch answers this read at once)
      input.select_from_inventory = true;
      return;
    }
    moveCursorToInventory(); // INPUT_MODE: the inventory cursor on the current inventory view
  }
}

// (no visibility setter: those hide the panel's cursors)
void Event::u6_icon_place_cell() {
  map_window->centerCursor();
  map_window->moveCursorRelative(u6_icon_cx - 5, u6_icon_cy - 5);
  u6_drop_cx = u6_icon_cx; // (plan 129: Drop's second read starts there)
  u6_drop_cy = u6_icon_cy;
}

/* [U6 orig] plan 109i-42 §220m: ds:E709 is set only when the inventory panel (0x92) is drawn (0x1E2B5: roster[04B3],
 * or E70D) and by the container moves in it (0x171D9 the parent, 0x171E1 the entered container); the party list
 * (0x1D25C) and status (0x1D4DA) draws keep it. nuvie: called when the inventory view becomes current, when its
 * member / actor changes while current, and when its widget enters / leaves a container while current. */
void Event::u6_note_inventory_root(bool drawn_over) {
  if (game->get_game_type() != NUVIE_GAME_U6 || game->is_new_style())
    return;
  InventoryView *iv = view_manager->get_inventory_view();
  if (!iv || (view_manager->get_current_view() != iv && !drawn_over) || !iv->get_inventory_widget())
    return;
  InventoryWidget *w = iv->get_inventory_widget();
  Obj *c = w->get_container();
  if (c) {
    int r = U6ObjListBridge::get()->obj_record(c);
    u6_inv_root = r >= 0 ? r : -2; // a container without a record (the shadow off): no match
  } else if (w->get_actor())
    u6_inv_root = w->get_actor()->get_actor_num();
}

/* [U6 orig] plan 109i-42 §220n: an empty inventory grid / doll slot picked (the mouse 0x15ED7 -> 0x15747, the keyboard
 * Enter 0x16A62 -> 0x15747: B6B3 -1, B6B1 -1; the read returns 0x8E) ends the command with its own "nothing": Look
 * 0x302F7 "Thou dost see " + "nothing" + ".\n" (ds:1DC9 / 1DE3 / 1DC6), Talk 0x1EBEC "nothing!\n" (ds:097E), Get /
 * Drop / Move / Use "%s\n" "nothing"; Drop's "Location: " -> "\n\nNot possible\n" (§220h). Other prompts: false. */
bool Event::u6_empty_inventory_pick() {
  if (game->get_game_type() != NUVIE_GAME_U6 || game->is_new_style() || mode != INPUT_MODE)
    return false;
  if (u6_drop_location_prompt()) { // checked first: u6_first_prompt takes it too
    endAction();
    u6_drop_target(NULL);
    return true;
  }
  if (u6_pp_read()) { // [U6 orig] plan 109 §513 PB-4a: Pickpocket's read - 1E4B7.c 24-31 / 0x1E55E: B6B3 -1, return 1 -> 0x8E
    u6_set_pick(0, -1);
    u6_pick_rec = -1;
    u6_pp_8e = true;
    cancelAction(); // (the script resumes with nil: "nothing" then "No effect" - 24235.c 59-79)
    return true;
  }
  if (u6_use_target_prompt()) { // [U6 orig] §220p: B6B3 -1 - key "nothing" (0x32477), potion "nothing", orb "Failed"
    u6_set_pick(0, -1);
    u6_pick_rec = -1; // [U6 orig] §248: the empty cell's B6B3 -1 (0x1E4B7:27-28 / 0x1E55E:33-34)
    cancelAction();
    return true;
  }
  if (!u6_first_prompt())
    return false;
  u6_set_pick(0, -1); // [U6 orig] §220o: an empty inventory / doll pick still sets B6B1 -1 (0x15821)
  u6_pick_rec = -1; // [U6 orig] §248: and B6B3 -1 (0x1E4B7:27-28 / 0x1E55E:33-34)
  EventMode m = last_mode;
  endAction(); // INPUT -> the command's mode
  switch (m) {
    case LOOK_MODE:
      u6_face_cursor(); // [U6 orig] 302F7.c 26 (4b-3q3)
      scroll->display_string("Thou dost see nothing.\n");
      break;
    case TALK_MODE: scroll->display_string("nothing!\n"); break;
    case GET_MODE:
      scroll->display_string("nothing\n");
      u6_prompt();
      endAction();
      return true;
    default: scroll->display_string("nothing\n"); break; // Drop, Move, Use
  }
  endAction(true);
  return true;
}

/* [U6 orig] plan 109i-42 §220c: the first-level object prompt of Look, Talk and Drop (0x1421B: 04BE = 1, 0x17099; a
 * result other than 0x8E prints "what?\n", 0x142BB). Get / Move / Use start a direction prompt in nuvie (is_ranged_select
 * false) - not here (recorded). */
bool Event::u6_pp_read() const {
  return game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && u6_pp_prompt && u6_pp_res
         && magic && magic->is_waiting_for_inventory_obj();
}

/* [U6 orig] plan 109 §513 PB-4a: the script takes the read's result once (24235.c 59-79): false when there is none or B6B3 was
 * not modelled */
bool Event::u6_pickpocket_result(bool &is_8e, int &rec) {
  const bool had = u6_pp_res && u6_pp_ok;
  u6_pp_res = false;
  is_8e = u6_pp_8e; rec = u6_pick_rec;
  return had && game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style();
}

bool Event::u6_ordinary_ground_command(EventMode command) {
  return command == GET_MODE || command == LOOK_MODE || command == USE_MODE
      || command == PUSH_MODE || command == TALK_MODE;
}

// [U6 orig] plan 113s S3: space and the four arrows on the map (ds:0492 0, the panel ds:04C0 0x91) go through 0x16399 and 0x13C64 to
// 0x14395 / 0x1411E past nothing that only a key reaches (the doors of U6RefCode's H_KEY)
bool Event::u6_plain_key(const SDL_Event *e) {
  if (e->type == SDL_KEYDOWN) {
    if (e->key.keysym.mod & (KMOD_SHIFT | KMOD_CTRL | KMOD_ALT))
      return false;
    switch (e->key.keysym.sym) {
      case SDLK_SPACE: break;
      case SDLK_UP: case SDLK_DOWN: case SDLK_LEFT: case SDLK_RIGHT:
        if (keybinder->GetActionKeyType(keybinder->get_ActionType(e->key.keysym)) > SOUTH_WEST_KEY) // (bound to something else)
          return false;
        break;
      default: return false;
    }
  } else if (e->type != SDL_TEXTINPUT || strcmp(e->text.text, " ")) // (space's own character)
    return false;
  return mode == MOVE_MODE && !cursor_mode && !input.select_from_inventory && !game->get_gui()->get_locked_widget()
         && view_manager->u6_logical_view() == view_manager->get_party_view() && view_manager->get_current_view() == view_manager->get_party_view();
}

bool Event::u6_ordinary_ground_read() {
  return u6_cursor_active() && u6_ordinary_ground_command(last_mode) && u6_first_prompt()
      && !u6_use_target_prompt();
}

bool Event::u6_first_prompt() {
  if (game->get_game_type() != NUVIE_GAME_U6 || game->is_new_style() || mode != INPUT_MODE || input.get_text
      || callback_target != NULL || (magic && magic->is_waiting_for_inventory_obj()) || u6_magic_prompt)
    return false;
  // [U6 orig] §220e: Get / Move / Use (0x13E10: 0495 = 0xFF) start nuvie's direction prompt (is_ranged_select false);
  // after the hidden-cursor TAB it is a free cursor (0495 = 7, get_direction cleared) - both forms count
  if (last_mode == GET_MODE || (last_mode == USE_MODE && !usecode->is_script_running())
      || (last_mode == PUSH_MODE && !push_obj && !push_actor && !u6_inv_move))
    return true;
  if (u6_drop_location_prompt()) // §220h: Drop's "Location: " (0x30B6A reads through 0x17099 with 04BE = 1)
    return true;
  return !input.get_direction
      && (last_mode == LOOK_MODE || last_mode == TALK_MODE || (last_mode == DROP_MODE && !drop_obj));
}

/* [U6 orig] plan 109i-42 §220c: 0x16399 in a command's prompt (04BE = 1). With a cursor (ds:0492 1 / 2) space / ESC
 * (0x169EB) only turn it off - 0x16125(0), 0492 = 0, the key swallowed (0x16DE4) - and the prompt waits. With no cursor
 * (0x165F5 -> 0x16D89) TAB brings one back (an inventory panel: the inventory, else the map cursor at the centre) and
 * an ordinary key (Enter, space, ESC, letters, digits, directions - the letter -> Enter and digit mappings need 0492 != 0)
 * is returned to the command: "what?\n" (0x142BB). Modified keys keep their bindings. */
/* [U6 orig] plan 109 §513 W6-1b-6a-2c-3b-1: a latched map Move's direction read (3151B.c 53-55: 0x17099 -> 0x16399, 04BE = 0)
 * begun with the map focus (0492 = 1): a direction moves the cell (0..10), Enter / 'M' (04C2 0x87, 16399.c 108-115) -> 0x8E,
 * or 0xA9 with 0497 and a right-click command (240-251: 0497 = 0, B6A3 / B6A5 = the cell's pixels) - not 0x80: "nowhere."
 * and, after 0xA9, the latch's 0x8E at the loop's next read: "what?"; a member's digit (352-362: B6DF 0, B6B3, B6AF / B6B1)
 * -> 0x8E: "nowhere."; space / ESC -> 0492 = 0, the read goes on (nuvie's direction prompt: a direction moves the record,
 * another key "nowhere."); 0492 = 0's TAB opens the panel's focus again (89-104). The inventory focus is 3b-2 (recorded).
 * PB-4b-5c-5b-13: an ordinary Move's read begins here with u6_mdir 0 (pushFrom) */
bool Event::u6_mdir_key(const SDL_Event *event) {
  if (u6_mdir < 0)
    return false;
  if (!game_type_u6() || mode != INPUT_MODE || last_mode != PUSH_MODE || (!push_obj && !push_actor) || u6_inv_move) {
    u6_mdir = -1;
    return false;
  }
  if (event->type != SDL_KEYDOWN)
    return false;
  const SDL_Keycode sym = event->key.keysym.sym;
  const SDL_Keymod mod = (SDL_Keymod) event->key.keysym.mod;
  if (mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
    return false;
  View *fv = view_manager->u6_logical_view();
  if (u6_mdir == 2)
    return fv != (View *) view_manager->get_inventory_view() && u6_mdir_panel_key(event); // (the inventory cursor's keys: InventoryView::KeyDown -> u6_mdir_inv_*)
  if (u6_mdir == 0) {
    if (direction_selects_target && (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_m)) { // (PB-4b-5c-5b-13: 0x165F5 -> 0x16D89: returned;
                                                                                                    // without nuvie's option they confirm its cursor)
      u6_mdir_nowhere(false);
      return true;
    }
    const ActionKeyType kt = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
    if (kt != TOGGLE_CURSOR_KEY && (sym != SDLK_TAB || (mod & KMOD_SHIFT))) { // (Shift + TAB is no 9)
      // [U6 orig] PB-4b-5c-5b-14: 0x16D89 -> 27A9 (0x16DE9): the panel's keys, the read goes on; a direction is 0x80 (0x164A4's table); any other key is returned
      if (game->user_paused() || view_manager->gumps_are_active() || (kt <= SOUTH_WEST_KEY && sym != SDLK_PERIOD) // ('.': a binding without a type, 0)
          || (!direction_selects_target && (kt == DO_ACTION_KEY || sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_m)))
        return false; // (nuvie's direction prompt)
      int dx, dy;
      if (u6_spell_dir_key(sym, dx, dy) >= 0) // (Home, End, PgUp, PgDn: bound to the text scroll / home_key)
        return move(dx, dy);
      if (!u6_modifier_only(sym) && !u6_mdir_code_key(event))
        u6_mdir_nowhere(false);
      return true;
    }
    if (fv != (View *) view_manager->get_inventory_view() && fv != (View *) view_manager->get_actor_view() && fv != (View *) view_manager->get_party_view()) {
      u6_mdir_nowhere(false); // (0x16D8F, 0x16DB5: 04C0 0x9E / 0xA1 - returned)
      return true;
    }
    u6_mdir_cx = u6_mdir_cy = 5; // (0x16DC9-0x16DD6, with either focus)
    if (u6_cursor_active())
      u6_seed_cell();
    else
      u6_0497 = 1;
    if (fv == (View *) view_manager->get_inventory_view()) { // (16399.c 89-104: 04C0 0x92 -> 0492 = 2)
      InventoryView *fiv = view_manager->get_inventory_view();
      u6_mdir = 2;
      fiv->set_show_cursor(true);
      fiv->grab_focus();
      input.select_from_inventory = true;
      u6_panel_pixel();
      return true;
    }
    u6_mdir = 1;
    map_window->centerCursor();
    map_window->set_show_cursor(true);
    return true;
  }
  static const struct { SDL_Keycode k; int d; } dirs[] = {
    { SDLK_UP, 0 }, { SDLK_RIGHT, 2 }, { SDLK_DOWN, 4 }, { SDLK_LEFT, 6 }, { SDLK_HOME, 7 }, { SDLK_PAGEUP, 1 },
    { SDLK_END, 5 }, { SDLK_PAGEDOWN, 3 } };
  static const struct { SDL_Keycode k; int d; } kp[] = {
    { SDLK_KP_8, 0 }, { SDLK_KP_9, 1 }, { SDLK_KP_6, 2 }, { SDLK_KP_3, 3 }, { SDLK_KP_2, 4 }, { SDLK_KP_1, 5 },
    { SDLK_KP_4, 6 }, { SDLK_KP_7, 7 } };
  // [U6 orig] PB-4b-5c-5b-15: 0x39C64-0x39C83: the keypad's 1-9 are 0x147-0x151 whatever NumLock says - never a roster digit
  int dir = -1;
  for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) if (dirs[i].k == sym) dir = dirs[i].d;
  for (size_t i = 0; i < sizeof(kp) / sizeof(kp[0]); i++) if (kp[i].k == sym) dir = kp[i].d;
  if (dir >= 0) {
    u6_b6d9 = dir;
    const int nx = u6_mdir_cx + u6_dir_step_x[dir], ny = u6_mdir_cy + u6_dir_step_y[dir];
    if (nx >= 0 && nx <= 10 && ny >= 0 && ny <= 10) {
      u6_mdir_cx = nx;
      u6_mdir_cy = ny;
      if (u6_cursor_active())
        u6_store_cell(nx, ny);
      map_window->moveCursorRelative(u6_dir_step_x[dir], u6_dir_step_y[dir]);
      u6_cursor_screen();
    }
    return true;
  }
  if (sym == SDLK_SPACE || sym == SDLK_ESCAPE) {
    u6_mdir = 0; // (0492 = 0: the cursor gone, the read goes on)
    map_window->set_show_cursor(false);
    return true;
  }
  if (sym == SDLK_TAB) {
    // [U6 orig] W6-1b-6a-2c-3b-2: 16399.c 216-229 - 0492 = 2; 04C0 != 0x92: 04B3 = 2C54 (aboard 0), 04C0 = 0x92, 033A, 0x13A67
    InventoryView *iv = view_manager->get_inventory_view();
    if (!iv)
      return true;
    if (fv != (View *) iv) {
      Actor *pa = player->get_actor();
      int slot = player->u6_aboard() || !pa ? 0 : game->get_party()->get_member_num(pa);
      if (slot < 0) slot = 0;
      iv->u6_set_solo_clamp_off(true);
      iv->set_party_member((uint8) slot);
      iv->u6_set_solo_clamp_off(false);
      view_manager->u6_set_logical((View *) iv);
      view_manager->u6_set_033a();
      view_manager->u6_panel_refresh();
    }
    u6_mdir = 2;
    map_window->set_show_cursor(false);
    iv->set_show_cursor(true);
    iv->grab_focus();
    input.select_from_inventory = true;
    u6_panel_pixel();
    return true;
  }
  if (sym == SDLK_LSHIFT || sym == SDLK_RSHIFT || sym == SDLK_LCTRL || sym == SDLK_RCTRL || sym == SDLK_LALT || sym == SDLK_RALT
      || sym == SDLK_LGUI || sym == SDLK_RGUI || sym == SDLK_CAPSLOCK || sym == SDLK_NUMLOCKCLEAR || sym == SDLK_SCROLLLOCK
      || sym == SDLK_MODE)
    return true; // (a modifier alone: no BIOS key)
  int digit = -1;
  if (sym >= SDLK_1 && sym <= SDLK_9) digit = (int) (sym - SDLK_1);
  const bool enter = sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_m;
  Party *party = game->get_party();
  // (any other key reaches 27A9: the panel's keys, u6_mdir_code_key, else returned - not 0x80: "nowhere.")
  if (!enter && !(digit >= 0 && digit < party->get_party_size()) && u6_mdir_code_key(event))
    return true;
  if (!enter && !(digit >= 0 && digit < party->get_party_size()))
    digit = -1;
  bool a9 = false;
  if (enter) {
    a9 = u6_0497 != 0 && game->get_command_bar()->get_selected_action() >= 0;
    u6_0497 = 0;
    u6_cursor_px = (sint16) (u6_mdir_cx << 4);
    u6_cursor_py = (sint16) (u6_mdir_cy << 4);
    u6_map_pick_rec(map_window->get_cursorCoord().x, map_window->get_cursorCoord().y, map_window->get_cursorCoord().z); // (0x15747 at the cell)
    u6_set_pick(map_window->get_cursorCoord().x, map_window->get_cursorCoord().y);
  } else if (digit >= 0) {
    Actor *m = party->get_actor((uint8) digit);
    if (m) {
      u6_pick_dark = 0;
      u6_pick_rec = m->get_actor_num();
      if (player->u6_aboard()) { const MapCoord c = u6_centre_loc(); u6_set_pick(c.x, c.y); }
      else u6_set_pick(m->get_x(), m->get_y());
    }
  }
  u6_mdir_nowhere(a9);
  return true;
}

void Event::u6_mdir_nowhere(bool a9) {
  map_window->set_show_cursor(false);
  endAction(); // (INPUT -> PUSH_MODE; 0492 = 2 kept to the common end, which commits the cell - 0x1464:01FB)
  if (input.select_from_inventory) // (nuvie's own TAB in an ordinary Move: u6_mdir -1)
    u6_release_inv_focus();
  scroll->display_string("nowhere.\n");
  push_obj = NULL;
  push_actor = NULL;
  endAction(true);
  if (a9) { // (the latch set again: the command loop's next read is 0x8E - "what?")
    scroll->display_string("what?\n");
    u6_prompt();
  }
}

/* [U6 orig] PB-4b-5c-5b-18: Move's "To " (0x3161D-0x3164F writes none of 0492 / 0493 / 0494) begun with 0497 1 and 0492 1 / 2 kept: after a latch, or after a first read
 * with TAB from 0492 0 (0x16DD6) or an icon's (0x141E1) and a press. cx, cy: 0493 / 0494 */
void Event::u6_mdir_begin(int focus, int cx, int cy) {
  InventoryView *iv = view_manager->get_inventory_view();
  View *v = view_manager->u6_logical_view();
  const bool stats = v == (View *) view_manager->get_actor_view();
  if (focus == 2 && !stats && v != (View *) iv) {
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: map Move's direction read with the focus on another panel (recorded)\n");
    return;
  }
  u6_mdir = focus;
  u6_mdir_cx = cx;
  u6_mdir_cy = cy;
  map_window->set_show_use_cursor(false);
  if (focus == 1) { // (0492 = 1)
    map_window->centerCursor();
    map_window->moveCursorRelative(cx - 5, cy - 5);
    map_window->set_show_cursor(true);
    return;
  }
  map_window->set_show_cursor(false);
  if (stats) { // PB-4b-5c-5b-12: 04C0 0x90 - the stats cursor at 0499; the read's start writes no pixel
    const sint16 px = u6_cursor_px, py = u6_cursor_py;
    int c, r;
    iv->u6_cursor_0499(c, r);
    u6_release_inv_focus();
    u6_sdir_stats_cursor(c, true);
    u6_cursor_px = px;
    u6_cursor_py = py;
    return;
  }
  iv->set_show_cursor(true); // W6-1b-6a-2c-3b-2: the inventory cursor where it was
  iv->grab_focus();
  input.select_from_inventory = true;
}

/* PB-4b-5c-5b-18: the cell of Move's first read (0493 / 0494), taken before nuvie moves its cursor to a press; pushFrom uses it once.
 * PB-4b-5c-5c-2c: a spell's square read too (Pickpocket's get_inventory_obj) */
void Event::u6_note_prompt_cell() {
  u6_cross_noted = true;
  u6_noted_cx = u6_noted_cy = 5;
  if (map_window->get_show_cursor())
    map_window->u6_cursor_cell(u6_noted_cx, u6_noted_cy);
  u6_prompt_cell = false;
  u6_obj_press_map = u6_obj_press_inv = false; // (PB-4b-5c-5d-4d: a spell's object read - the map cursor shown, not the inventory's: 0492 1;
  if (game_type_u6() && mode == INPUT_MODE && is_u6_magic_input() && magic->is_waiting_for_obj() && !u6_prompt_no_cursor // 4e: the inventory's: 2)
      && (input.select_from_inventory || map_window->get_show_cursor())) {
    map_window->u6_cursor_cell(u6_obj_press_cx, u6_obj_press_cy);
    const bool in = u6_obj_press_cx >= 0 && u6_obj_press_cx <= 10 && u6_obj_press_cy >= 0 && u6_obj_press_cy <= 10;
    u6_obj_press_map = in && !input.select_from_inventory;
    u6_obj_press_inv = in && input.select_from_inventory;
  }
  const bool spell = is_u6_magic_input() && magic->is_waiting_for_location();
  if (!game_type_u6() || mode != INPUT_MODE || (!spell && (last_mode != PUSH_MODE || push_obj || push_actor)))
    return;
  map_window->u6_cursor_cell(u6_prompt_cx, u6_prompt_cy);
  u6_prompt_cell = u6_prompt_cx >= 0 && u6_prompt_cx <= 10 && u6_prompt_cy >= 0 && u6_prompt_cy <= 10;
}

/* [U6 orig] W6-1b-6a-2c-3b-2: 0492 = 2 in the latched map Move's direction read (04BE = 0, 04C2 0x87). Enter (16399.c 255-262):
 * 0x16125(2) then 0x1595D - for the Move a cell gives 0 (1595D.c 21: 04C2 0x87) and 04BE is 0: the read goes on (the cell's
 * pixels B6A3 / B6A5 of 0x16125(2): u6_panel_pixel); the command icons and the top icon give their codes (u6_mdir_panel_code). TAB: 0x16125(0), 0492 = 1 (the map cursor at 0493 / 0494). space / ESC:
 * 0x16125(0), 0492 = 0, the read goes on. Another key reaches 27A9 and is returned: "nowhere." */
void Event::u6_mdir_inv_enter() {
  InventoryView *iv = view_manager->get_inventory_view();
  int area = 0, x = 0, y = 0;
  if (iv)
    iv->u6_cursor_cell(area, x, y);
  u6_panel_pixel(true);
  if (area == 3 && x == 4) // (INVAREA_COMMAND: the combat icon, code 0)
    iv->simulate_CB_callback();
  else if (area == 3 && x >= 0 && x < 4) {
    static const uint8 codes[4] = { 0x9A, 0x91, 0x90, 0x99 };
    if (x == 2)
      u6_pick_rec = -1;
    u6_mdir_panel_code(codes[x]);
  } else if (area == 1) // (INVAREA_TOP: 1595D.c - B6A3 0x110..0x11F, B6A5 0x10..0x1F with 04BE 0 -> 0x9F, 0x171AF in 0x17099)
    u6_mdir_panel_code(0x9F);
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-12: a panel code with 0492 2 in Move's direction read, by a press or by Enter: 0x17099 does it, 0x13A67 follows (0x17364).
 * 0492 2 stays with the stats (0x90: the cursor at the same 0499, 049A 3) and the party list (an actor root's 0x9F, 0x171B7: no cursor), 0x91 (0x17134) gives 0.
 * u6_mdir 2 on the stats / the list: no select_from_inventory, no GUI focus (u6_mdir_panel_key) */
void Event::u6_mdir_panel_code(int code) {
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  const bool no_cursor = u6_prompt_no_cursor, up = code == 0x9F && iv->get_inventory_widget()->get_container();
  int c, r;
  iv->u6_cursor_0499(c, r);
  u6_raw_panel((uint16) code);
  u6_prompt_no_cursor = no_cursor; // (u6_raw_party_view's: 0492 0 is u6_mdir 0 here)
  if (code == 0x95 || code == 0x96) {
    u6_panel_pixel(); // (0x17200: 0x16125(1))
    u6_handled_panel_refresh(NULL);
  }
  View *v = view_manager->get_current_view();
  if (code == 0x91)
    u6_mdir = 0;
  else if (v != (View *) iv) {
    u6_release_inv_focus();
    if (code == 0x90 && v == (View *) av)
      u6_sdir_stats_cursor(c, true);
  } else {
    if (!input.select_from_inventory || !iv->get_show_cursor() || gui->get_focused_widget() != iv) {
      iv->set_show_cursor(true);
      iv->grab_focus();
      input.select_from_inventory = true;
    }
    if (code == 0x92 || up)
      u6_panel_pixel(); // (0x13ADB; 0x17200)
  }
}

/* [U6 orig] PB-4b-5c-5b-12: the keys of Move's direction read with 0492 2 on the stats / the party list. The eight directions: 0x16CAD moves the stats cursor (erased and
 * drawn anew when blocked too); on the list none takes them: 0x80. Enter / 'M' on the stats: 0x16A7A, 0x158F7's code; the list: returned (0x16A72). TAB 0x169C7 -> 0492 1;
 * space / ESC 0x169EB -> 0492 0. 27A9's panel keys: u6_mdir_code_key; any other key is returned: "nowhere." */
bool Event::u6_mdir_panel_key(const SDL_Event *event) {
  const SDL_Keycode sym = event->key.keysym.sym;
  ActorView *av = view_manager->get_actor_view();
  const bool stats = view_manager->get_current_view() == (View *) av;
  if (game->user_paused() || u6_modifier_only(sym))
    return true;
  int dx, dy;
  const int dir = u6_spell_dir_key(sym, dx, dy);
  if (dir >= 0) {
    u6_b6d9 = dir;
    if (stats) {
      u6_panel_cursor_erase();
      u6_sdir_stats_cursor(av->u6_cursor_button() + dx, true);
    } else {
      map_window->moveCursorRelative(dx, dy); // (as Event::move: select_direction reads the cursor's square)
      select_direction(dx, dy);
    }
  } else if (stats && (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_m)) {
    static const uint8 codes[4] = { 0x9A, 0x91, 0x92, 0x99 };
    const int b = av->u6_cursor_button();
    u6_panel_pixel(true);
    if (b == 2)
      u6_pick_rec = -1;
    if (b >= 0 && b < 4)
      u6_mdir_panel_code(codes[b]);
  } else if (sym == SDLK_TAB)
    u6_mdir_inv_tab();
  else if (sym == SDLK_SPACE || sym == SDLK_ESCAPE)
    u6_mdir_inv_off();
  else if (!u6_mdir_code_key(event))
    u6_mdir_nowhere(false);
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-14: 27A9 (0x16DE9-0x16F4C) in Move's direction read, whatever 0492 is: the panel's keys by 04C0 - 0x17099 does the code, 0x13A67 follows
 * (0x17364), the read goes on. F1..: B6B3 = the row, '*': FFFF (0x16EA0); '`' / '~': B6A3 F8, B6A5 60, 0x1595D, code 0. 0492 stays but for 0x91 (0x17134: 0).
 * true too for a key without a BIOS code; false: the key is returned */
bool Event::u6_mdir_code_key(const SDL_Event *event) {
  const SDL_Keycode sym = event->key.keysym.sym;
  const SDL_Keymod mod = (SDL_Keymod) event->key.keysym.mod;
  const bool fn = sym >= SDLK_F1 && sym <= SDLK_F10;
  if ((sym & SDLK_SCANCODE_MASK) && !fn && !(sym >= SDLK_KP_DIVIDE && sym <= SDLK_KP_PERIOD) && sym != SDLK_INSERT)
    return true; // (F11, Print Screen, a media key: no BIOS key; the directions were taken before)
  const int fkey = fn && !(mod & KMOD_SHIFT) ? (int) (sym - SDLK_F1) : -1, ch = fn ? -1 : u6_key_ascii(event);
  if (ch < 0 && (mod & KMOD_SHIFT) && sym > 0x20 && sym <= 0x7E && !(sym >= SDLK_a && sym <= SDLK_z)) {
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: Move's direction read - a shifted key without text (PB-4b-5c-5b-14, recorded)\n");
    return true;
  }
  const int code = u6_spell_panel_action(ch, fkey);
  if (!code)
    return false;
  if (code < 0) {
    u6_cursor_px = 0xF8;
    u6_cursor_py = 0x60;
    view_manager->get_inventory_view()->simulate_CB_callback(); // (04B3 0: nothing)
    return true;
  }
  if (code == 0x90 || code == 0x92)
    u6_pick_rec = fkey;
  if (u6_mdir == 2)
    u6_mdir_panel_code(code);
  else {
    const bool mapf = map_window->get_show_cursor(), no_cursor = u6_prompt_no_cursor;
    u6_raw_panel((uint16) code);
    u6_prompt_no_cursor = no_cursor; // (as u6_dir_mouse_panel)
    if (code == 0x91)
      u6_mdir = 0;
    else if (mapf)
      map_window->set_show_cursor(true);
  }
  return true;
}

void Event::u6_mdir_inv_tab() {
  int r, x, y;
  if (u6_panel_cursor_values(r, x, y))
    u6_panel_cursor_commit(r, x, y);
  u6_oob_icon_restore(); // (W6-1b-2b-1: 0x16125(0)'s command icon)
  InventoryView *iv = view_manager->get_inventory_view();
  if (iv) {
    iv->set_show_cursor(false);
    if (gui->get_focused_widget() == iv)
      iv->release_focus();
  }
  input.select_from_inventory = false;
  u6_mdir = 1;
  map_window->centerCursor();
  map_window->moveCursorRelative(u6_mdir_cx - 5, u6_mdir_cy - 5);
  map_window->set_show_cursor(true);
}

void Event::u6_mdir_inv_off() {
  int r, x, y;
  if (u6_panel_cursor_values(r, x, y))
    u6_panel_cursor_commit(r, x, y);
  u6_oob_icon_restore(); // (W6-1b-2b-1: 0x16125(0)'s command icon)
  InventoryView *iv = view_manager->get_inventory_view();
  if (iv) {
    iv->set_show_cursor(false);
    if (gui->get_focused_widget() == iv)
      iv->release_focus();
  }
  input.select_from_inventory = false;
  map_window->set_show_cursor(false); // (the stats cursor too)
  u6_mdir = 0;
}

bool Event::u6_mdir_inv_key(SDL_Keysym key) {
  const SDL_Keycode sym = key.sym;
  if (sym == SDLK_LSHIFT || sym == SDLK_RSHIFT || sym == SDLK_LCTRL || sym == SDLK_RCTRL || sym == SDLK_LALT || sym == SDLK_RALT
      || sym == SDLK_LGUI || sym == SDLK_RGUI || sym == SDLK_CAPSLOCK || sym == SDLK_NUMLOCKCLEAR || sym == SDLK_SCROLLLOCK
      || sym == SDLK_MODE || (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
    return false;
  if (sym == SDLK_SPACE || sym == SDLK_ESCAPE) {
    u6_mdir_inv_off();
    return true;
  }
  SDL_Event ev;
  memset(&ev, 0, sizeof(ev));
  ev.type = SDL_KEYDOWN;
  ev.key.state = SDL_PRESSED;
  ev.key.keysym = key;
  if (!u6_mdir_code_key(&ev)) // (PB-4b-5c-5b-14)
    u6_mdir_nowhere(false);
  return true;
}

// [U6 orig] 0x16DE9-0x16F4C: 0 returns, -1 calls 0x1595D, otherwise a 0x17099 code.
int Event::u6_spell_panel_action(int ch, int fkey, int button) {
  const int size = game->get_party()->get_party_size();
  const bool member = fkey >= 0 && fkey < size;
  View *panel = view_manager->u6_logical_view();
  if (!panel)
    return 0;
  if (panel == view_manager->get_party_view()) {
    const int top = view_manager->get_party_view()->u6_row_offset();
    if (ch == '+' && top < size - 5) return 0x94;
    if (ch == '-' && top != 0) return 0x93;
    return member ? 0x92 : 0;
  }
  const bool inv = panel == view_manager->get_inventory_view();
  if (!inv && panel != view_manager->get_actor_view())
    return 0;
  // [U6 orig] 0x1595D / 0x158F7: the same actions on the button row.
  if (ch == '*' || button == 2) return inv ? 0x90 : 0x92;
  if (ch == '/' || fkey == 9 || button == 1) return 0x91;
  if (ch == '+' || button == 3) return 0x99;
  if (ch == '-' || button == 0) return 0x9A;
  if (inv && (ch == '`' || ch == '~' || button == 4)) return -1;
  return member ? (inv ? 0x92 : 0x90) : 0;
}

/* [U6 orig] PB-4b-5c-3a / 3b-1: a key of a spell's direction read that reaches 27A9 as a panel key of 04C0 (16399.c 383-436); plan 114c:
 * done in place by 0x17099 as in Move's read (u6_mdir_code_key), the read goes on. A shifted printable key without its text: a traced stop */
bool Event::u6_sdir_panel_key(const SDL_Event *event) {
  const SDL_Keycode ds = event->key.keysym.sym;
  const ActionKeyType dk = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
  const int dfk = (ds >= SDLK_F1 && ds <= SDLK_F10 && !(event->key.keysym.mod & (KMOD_SHIFT | KMOD_CTRL))) ? (int) (ds - SDLK_F1) : -1;
  const int dch = (ds >= SDLK_F1 && ds <= SDLK_F10) ? -1 : u6_key_ascii(event);
  const bool dshift = dk != CANCEL_ACTION_KEY && ds != SDLK_ESCAPE && ds != SDLK_SPACE && dch < 0 && (event->key.keysym.mod & KMOD_SHIFT)
                      && ds > 0x20 && ds <= 0x7E && !(ds >= SDLK_a && ds <= SDLK_z);
  if (dshift) {
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: a spell's direction read - a shifted key without text (PB-4b-5c-3c, recorded)\n");
    return true;
  }
  const int code = u6_spell_panel_action(dch, dfk);
  if (!code)
    return false;
  if (game->user_paused())
    return true;
  InventoryView *iv = view_manager->get_inventory_view();
  if (code < 0) {
    u6_cursor_px = 0xF8;
    u6_cursor_py = 0x60;
    iv->simulate_CB_callback(); // (04B3 0: nothing)
    return true;
  }
  if (code == 0x90 || code == 0x92)
    u6_pick_rec = dfk; // (-1: '*')
  const bool mapf = map_window->get_show_cursor(), no_cursor = u6_prompt_no_cursor, spell2 = u6_spell_dir_inv || u6_spell_dir_retained;
  int c, r;
  iv->u6_cursor_0499(c, r);
  u6_raw_panel((uint16) code);
  u6_dir_panel_tail(code, c, false, false, mapf, no_cursor, spell2);
  return true;
}

/* [U6 orig] PB-4b-5c-3b-1: the direction read's returned key (not 0x80): Wind Change "nowhere.\n" (0x25437), Telekinesis 0x15F5 -
 * nuvie's cancel resumes the script with nil. 16399.c writes B6AF / B6B1 for it only as its Enter / digit picks (241-253,
 * 357-374) - the cancel's clear (Cast's list cancel, 438-442) skipped. endAction clears the read's flags */
void Event::u6_spell_dir_return() {
  map_window->set_show_cursor(false);
  u6_spell_dir_keep_pick = true;
  cancelAction(); // (endAction releases the inventory focus; early returns - paused / gumps - leave the read)
  u6_spell_dir_keep_pick = false;
}

void Event::u6_tk_reset() {
  u6_tk_drop_alt();
  if (u6_tk_focus == 2) {
    map_window->set_show_cursor(false);
    u6_release_inv_focus();
    u6_cell_known = false;
  }
  u6_tk_focus = -1;
  u6_tk_opening = false;
  u6_tk_dir_rec = -1;
  view_manager->u6_spell_cursor_low = false;
}

bool Event::u6_tk_panel_ready() {
  View *panel = view_manager->u6_logical_view();
  return mode == INPUT_MODE && last_mode == CAST_MODE && magic && magic->is_waiting_for_location()
      && u6_cursor_active() && !game->user_paused() && !gui->get_locked_widget() && !view_manager->gumps_are_active()
      && panel && panel == view_manager->get_current_view() && view_manager->get_inventory_view()
      && (panel == view_manager->get_inventory_view() || panel == view_manager->get_actor_view() || panel == view_manager->get_party_view());
}

// [U6 orig] 0x162A4 -> 0x15747: E70F / E6E4 survive reagent use. Redraw only a matching live cell.
void Event::u6_tk_panel_erase(View *panel) {
  if (panel == view_manager->get_party_view())
    return;
  U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_FOCUS); // plan 113s S3c-3a: 0x162A3, whatever the cell holds
  u6_cast_panel_cursor(panel, false);
  int c, r;
  view_manager->get_inventory_view()->u6_cursor_0499(c, r);
  view_manager->u6_page_cell(c, r); // (4b-3o2: redrawn over the spell page)
  int rec, px, py;
  bool known = u6_panel_cursor_values(rec, px, py);
  InventoryView *iv = view_manager->get_inventory_view();
  if (panel == iv && U6ObjListBridge::get()->active()) {
    int area, x, y;
    iv->u6_cursor_cell(area, x, y);
    if (area == 0) {
      const int cell = y * 4 + x, cached = view_manager->u6_cache_cell(cell);
      if (cached >= 0) {
        rec = cached ? cached : -1;
        px = cell + 1;
        py = -1;
        known = true;
      }
    } else if (area == 2 && x >= 0 && x < 8 && view_manager->u6_cache_slots_known()) {
      static const int slot[8] = {0, 1, 4, 2, 5, 3, 6, 7};
      px = slot[x];
      py = -1;
      rec = view_manager->u6_cache_slot(px);
      if (rec == 0 || rec == 1)
        rec = -1;
      known = true;
    }
  }
  if (known)
    u6_panel_cursor_commit(rec, px, py);
  u6_oob_icon_restore();
}

// [U6 orig] 0x164EC-0x16558: both tables in B6D9 order. Defer the write until fallback is ruled out.
int Event::u6_spell_dir_key(SDL_Keycode ds, int &ddx, int &ddy) {
  static const struct { SDL_Keycode k; sint8 x, y; } dirk[] = {
    { SDLK_UP, 0, -1 }, { SDLK_PAGEUP, 1, -1 }, { SDLK_RIGHT, 1, 0 }, { SDLK_PAGEDOWN, 1, 1 }, { SDLK_DOWN, 0, 1 },
    { SDLK_END, -1, 1 }, { SDLK_LEFT, -1, 0 }, { SDLK_HOME, -1, -1 } };
  static const struct { SDL_Keycode k; sint8 x, y; } kpk[] = {
    { SDLK_KP_8, 0, -1 }, { SDLK_KP_9, 1, -1 }, { SDLK_KP_6, 1, 0 }, { SDLK_KP_3, 1, 1 }, { SDLK_KP_2, 0, 1 },
    { SDLK_KP_1, -1, 1 }, { SDLK_KP_4, -1, 0 }, { SDLK_KP_7, -1, -1 } };
  for (size_t i = 0; i < sizeof(dirk) / sizeof(dirk[0]); i++)
    if (ds == dirk[i].k) { ddx = dirk[i].x; ddy = dirk[i].y; return i; }
  for (size_t i = 0; i < sizeof(kpk) / sizeof(kpk[0]); i++)
    if (ds == kpk[i].k) { ddx = kpk[i].x; ddy = kpk[i].y; return i; }
  return -1;
}

// [U6 orig] 0x165F5, 0x16A58, 0x16D05: only the map takes C and roster digits.
// Party has no panel cursor to move or pick. Leave unknown BIOS keys to nuvie.
bool Event::u6_tk_returned_key(const SDL_Event *event, int &dir, int &code) {
  const SDL_Keysym &key = event->key.keysym;
  const SDL_Keycode sym = key.sym;
  if (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI) || sym == SDLK_TAB || u6_key_has_high_text())
    return false;
  int dx, dy;
  dir = u6_spell_dir_key(sym, dx, dy);
  if (dir >= 0 || sym == SDLK_RETURN || sym == SDLK_KP_ENTER)
    return u6_tk_focus == 0 || (u6_tk_focus == 2 && view_manager->u6_logical_view() == view_manager->get_party_view());
  if (sym == SDLK_ESCAPE || sym == SDLK_SPACE)
    return u6_tk_focus == 0;
  if (sym == SDLK_BACKSPACE || sym == SDLK_KP_5 || sym == SDLK_INSERT || sym == SDLK_DELETE)
    return true;
  if (sym >= SDLK_F1 && sym <= SDLK_F10) {
    code = u6_spell_panel_action(-1, key.mod & KMOD_SHIFT ? -1 : sym - SDLK_F1);
    return !code;
  }
  if ((sym < SDLK_SPACE || sym > 0x7E) && sym != SDLK_KP_PLUS && sym != SDLK_KP_MINUS
      && sym != SDLK_KP_MULTIPLY && sym != SDLK_KP_DIVIDE && sym != SDLK_KP_0 && sym != SDLK_KP_PERIOD)
    return false;
  int ch = u6_key_ascii(event);
  if (ch < 0 && sym >= SDLK_a && sym <= SDLK_z && !u6_key_text())
    ch = sym;
  if (u6_tk_focus == 1 && (ch == 'c' || ch == 'C' || (ch >= '1' && ch <= '9' && ch - '1' < game->get_party()->get_party_size())))
    return false;
  if (ch < 0)
    return false;
  code = u6_spell_panel_action(ch, -1);
  return !code;
}

// [U6 orig] the codes whose handling with 04B3 past the roster (0x17142) is modelled: the combat icon (0x15971 tests 04B3 != 0,
// 0x159A4 loads ds:3533 + 04B3), 0x9A (0x1715C: 04B3 - 1), 0x99 (0x17178: nothing), 0x90 / 0x92 (0x17142: u6_tk_view_code),
// 0x91 (0x171BD: 04B3 = 0), 0x93 / 0x94 (0x1718D / 0x17193: 07CC -/+ 1 and 033A; 04B3 kept, N redrawn),
// 0x95 / 0x96 (0x17199 / 0x171A4: 04B3 pushed but never read by 0x1E48E / 0x1E45A - the pages of the list last drawn).
// The other codes with it: later steps.
static bool u6_tk_oob_code(int code) {
  return code <= 0 || (code >= 0x90 && code <= 0x96) || code == 0x99 || code == 0x9A;
}

// [U6 orig] 0x16DE9-0x16F4C: direct panel keys, no 0x16125(0) on the way out.
bool Event::u6_tk_member_key(int code, SDL_Keycode sym, int button) {
  if (!code || (sym == SDLK_F10 && code != 0x91))
    return false;
  const int member = view_manager->u6_logical_view()->get_party_member_num();
  // [U6 orig] 0x15971: the combat icon reads ds:3533 + 04B3, also past the roster (0x17142); other codes: u6_tk_oob_code.
  if (!u6_tk_member_ready(code, member, view_manager->u6_oob >= 0 && u6_tk_oob_code(code)))
    return false;
  if (u6_tk_focus == 2)
    u6_tk_opening = false;
  if (button >= 0) {
    u6_panel_button_pixels(button); // [U6 orig] 0x161DB, then the identical hit at 0x1637C
    u6_panel_button_pixels(button);
  } else if (code < 0) { // 0x16E31: grave keeps the pick.
    u6_cursor_px = 0xF8;
    u6_cursor_py = 0x60;
  }
  u6_tk_member_action(code, member, sym, button >= 0);
  return true;
}

// [U6 orig] 0x1713C / 0x17154 -> 0x17142: 04B3 = B6B3 when B6B3 >= 0 (no test against 8E50), else 04B3 kept; 0x13A79: solo first.
// true: handled here (past the roster, or a named stop); false: u6_raw_panel goes on as in party.
bool Event::u6_tk_view_code(int code) {
  InventoryView *iv = view_manager->get_inventory_view();
  View *v = code == 0x90 ? (View *) view_manager->get_actor_view() : (View *) iv;
  const sint16 rec = (sint16) u6_pick_rec;
  const int solo = player->u6_solo_member();
  const int m = solo >= 0 ? solo : rec >= 0 ? rec : view_manager->u6_oob >= 0 ? view_manager->u6_oob
                                                  : view_manager->u6_logical_view()->get_party_member_num();
  if (m >= game->get_party()->get_party_size()) {
    std::string why;
    if (u6_raw_view_known(v, m, why)) {
      if (v != iv || view_manager->u6_e6f9_n_modelled(m, 0)) {
        // 0x17142: 04B3 = B6B3 with no test against 8E50; 0x13A67 draws 0x1D4DA / 0x1E2B5 of it, then 0x16125(1) (a cursor at 0492 2 only).
        // The read and 0492 stay. The view's own member: set_party_member would end u6_oob.
        if (u6_tk_focus == 2)
          u6_tk_opening = false;
        if (code == 0x90 && input.select_from_inventory)
          u6_release_inv_focus();
        view_manager->u6_oob = (sint16) m;
        view_manager->u6_set_logical(v);
        view_manager->u6_set_033a();
        u6_handled_panel_refresh(v, u6_tk_focus == 2, v->get_party_member_num());
        return true;
      }
      why = "write ds:E6F9 + N not modelled"; // 0x1E435
    }
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: Telekinesis %02X member %d: %s\n", code, m, why.c_str());
    return true;
  }
  // 04B3 back inside the roster: the target drawn for m. The inventory's past-roster display ends in its set_party_member here
  // (also when the stats took the roster member first: the inventory is not rebound then - its E6F6 counts at its own draw).
  if (view_manager->u6_oob >= 0 || (v == iv && iv->u6_oob_shown()))
    v->set_party_member((uint8) m);
  return false;
}

// [U6 orig] 0x170D5: no F-key or star write to B6B3 before a typed panel code.
bool Event::u6_tk_raw_panel(uint16 code) {
  View *panel = view_manager->u6_logical_view();
  InventoryView *iv = view_manager->get_inventory_view();
  int member = panel->get_party_member_num();
  const bool oob = view_manager->u6_oob >= 0 && u6_tk_oob_code(code);
  if (!u6_tk_member_ready(code, member, oob) || (panel == iv && iv->u6_oob_shown() != oob)
      || iv->is_picking_pocket()
      || ((code == 0x93 || code == 0x94) && !view_manager->get_party_view()))
    return false;
  if ((code == 0x90 || code == 0x92) && u6_tk_view_code(code))
    return true;
  if ((code == 0x9F || code == 0xA0 || code == 0xA7 || code == 0xA8) // [U6 orig] 4b-3n1 / 3n2 / 3n3: the inventory panel on E709; others the fallback
      && (panel != iv || !iv->get_inventory_widget() || iv->selftest_locked() || u6_inv_root < 0
          || (iv->get_inventory_widget()->get_container()
                ? U6ObjListBridge::get()->obj_record(iv->get_inventory_widget()->get_container()) != u6_inv_root
                : !iv->get_inventory_widget()->get_actor() || iv->get_inventory_widget()->get_actor()->get_actor_num() != u6_inv_root)))
    return false;
  if (code == 0x95 || code == 0x96) {
    // 0x1E48E / 0x1E45A use the retained E709 even on stats or party.
    InventoryWidget *w = iv->get_inventory_widget();
    if (!w || iv->selftest_locked() || u6_inv_root < 0
        || (w->get_container() ? U6ObjListBridge::get()->obj_record(w->get_container()) != u6_inv_root
                               : !w->get_actor() || w->get_actor()->get_actor_num() != u6_inv_root))
      return false;
  }
  if (code >= 0xA2 && code <= 0xA5) { // [U6 orig] 4b-3o1: the spell page
    SpellView *sv = view_manager->get_spell_view();
    if (!sv || !sv->u6_classic_view())
      return false;
    if (sv->u6_page_no_target(code)) { // (nothing changed, the read goes on)
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: Telekinesis %02X spell page target FF: not modelled\n", code);
      return true;
    }
  }
  if (u6_tk_focus == 2)
    u6_tk_opening = false;
  if (code == 0x90 && input.select_from_inventory)
    u6_release_inv_focus();
  const bool handled = u6_raw_panel(code, &member);
  u6_cast_read_poll(); // (A7 / A8 print)
  return handled;
}

bool Event::u6_tk_member_ready(int code, int member, bool oob_ok) {
  View *panel = view_manager->u6_logical_view();
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  const bool side = u6_tk_focus == 2;
  Party *party = game->get_party();
  const int size = party->get_party_size();
  if (u6_spell_hidden != (u6_tk_focus == 0) || (u6_tk_focus && (!u6_cell_known || u6_0497 != 1))
      || iv->get_show_cursor() != input.select_from_inventory || (gui->get_focused_widget() == iv) != input.select_from_inventory
      || (av && av->get_show_cursor() != (side && panel == av)) || (view_manager->u6_oob >= 0 && !oob_ok)
      || member >= size || player->u6_solo_member() >= size || using_control_cheat()
      || (code == 0x90 && !av) || (code == 0x91 && !view_manager->get_party_view())
      || ((panel != av || code == 0x92) && (!iv->get_inventory_widget() || iv->selftest_locked()))
      || !magic->u6_tk_current() || !U6ObjListBridge::get()->idle_for_query())
    return false;
  for (int i = 0; i < size; i++)
    if (!party->get_actor(i))
      return false;

  // 0x159A4 with 04B3 past the roster: the icon must hit the out-of-party inventory (u6_oob_combat_icon).
  if (code < 0 && (oob_ok ? panel != iv || !iv->u6_oob_shown()
                          : (panel == iv && iv->u6_oob_shown()) || (member && party->get_actor(member)->get_combat_mode() > ACTOR_WT_ASSAULT)))
    return false;

  return true;
}

void Event::u6_tk_member_action(int code, int member, SDL_Keycode sym, bool clear_miss) {
  if (code <= 0) {
    if (code < 0)
      view_manager->get_inventory_view()->simulate_CB_callback();
    if (clear_miss) { // [U6 orig] 0x16A9E / 0x15ED7: only inventory zero takes 0x15747.
      u6_pick_dark = 0;
      u6_set_pick(-1, -1);
      u6_pick_rec = -1;
    }
    return;
  }
  if (code == 0x90 || code == 0x92)
    u6_pick_rec = sym >= SDLK_F1 && sym < SDLK_F10 ? sym - SDLK_F1 : -1; // 0x16E6F / 0x16EF4, '*' at 0x16EA0
  if ((code == 0x90 || code == 0x92) && u6_tk_view_code(code)) // (keys / buttons: B6B3 -1 or a roster index)
    return; // (past the roster it releases the inventory focus after its check; a named stop keeps it, as typed codes)
  if (code == 0x90 && input.select_from_inventory)
    u6_release_inv_focus();
  u6_raw_panel(code, &member);
}

bool Event::u6_tk_key_ready() {
  return u6_tk_focus >= 0 && u6_tk_focus <= 2 && u6_tk_panel_ready() && u6_prompt_no_cursor == (u6_tk_focus == 0)
      && input.select_from_inventory == (u6_tk_focus == 2 && view_manager->get_current_view() == view_manager->get_inventory_view())
      && map_window->get_show_cursor() == (u6_tk_focus == 1);
}

bool Event::u6_tk_alt_ready() {
  return u6_tk_key_ready() && u6_spell_hidden == (u6_tk_focus == 0) && !scroll->is_input_open() && !scroll->get_page_break()
      && !scroll->u6_line_input() && !(game->get_converse() && game->get_converse()->running())
      && magic->u6_tk_current() && U6ObjListBridge::get()->idle_for_query();
}

bool Event::u6_tk_target_key(const SDL_Event *event) {
  if (!u6_tk_key_ready())
    return false;
  const SDL_Keysym &key = event->key.keysym;
  if (u6_modifier_only(key.sym))
    return true;
  if ((key.mod & KMOD_ALT) && !(key.mod & (KMOD_CTRL | KMOD_GUI | KMOD_SHIFT))) {
    // [U6 orig] 0x1655A-0x165BC: select via 0x15CAD and keep reading.
    static const SDL_Keycode letters[] = { SDLK_a, SDLK_c, SDLK_t, SDLK_l, SDLK_g, SDLK_d, SDLK_m, SDLK_u, SDLK_r, SDLK_b };
    for (size_t i = 0; i < sizeof(letters) / sizeof(letters[0]); i++)
      if (key.sym == letters[i] && game->get_command_bar() && u6_tk_alt_ready()) {
        u6_tk_opening = false;
        game->get_command_bar()->select_action(i);
        return true;
      }
    return false;
  }
  int dir, code = 0;
  if (!u6_tk_returned_key(event, dir, code))
    return u6_tk_member_key(code, key.sym);
  return u6_tk_return(dir);
}

// [U6 orig] 0x16B5C / 0x16610: an adjacent direction or Enter takes 0x15747's square.
bool Event::u6_spell_pick_cell(int cx, int cy, uint8 spell) {
  const bool object_read = magic->is_waiting_for_obj();
  if ((!object_read && !magic->u6_location_spell(spell)) || !player->get_actor())
    return false;
  const MapCoord centre = u6_centre_loc();
  const int x = centre.x + cx - 5, y = centre.y + cy - 5;
  int rec, dark;
  if (x != WRAPPED_COORD(x, centre.z) || y != WRAPPED_COORD(y, centre.z)
      || !u6_map_pick_query(x, y, centre.z, rec, dark))
    return false;
  if (object_read) {
    u6_cursor_px = cx * 16;
    u6_cursor_py = cy * 16;
    u6_set_pick(x, y);
    u6_pick_rec = rec;
    u6_pick_dark = dark;
    input.type = EVENTINPUT_MAPCOORD;
    input.u6_map_pick = true;
    input.set_loc(MapCoord(x, y, centre.z));
    input.obj = U6ObjListBridge::get()->record_obj(rec);
    endAction();
    doAction();
    return true;
  }
  return u6_spell_location_end(rec, x, y, dark, -1, -1, cx, cy, spell);
}

// [U6 orig] 0x17044 -> 0x23EB7: ignore AX, retain the pick even when only X exists.
bool Event::u6_tk_return(int dir) {
  const int rec = u6_pick_rec, x = u6_pick_x, y = u6_pick_y;
  if (x != -1 && y != -1)
    return u6_spell_location_end(rec, x, y, u6_pick_dark, u6_tk_focus, dir);
  if (!magic->u6_tk_current() || !U6ObjListBridge::get()->idle_for_query())
    return false;
  if (dir >= 0)
    u6_b6d9 = dir;
  u6_spell_dir_return();
  return true;
}

// [U6 orig] 0x1E52D / 0x16D2B: the record and the flight destination are independent.
bool Event::u6_spell_location_ready(int rec, int x, int y, bool square, uint16 &level, uint8 spell) {
  U6ObjListBridge *b = U6ObjListBridge::get();
  map_window->get_word_level(&level);
  int sx, sy;
  if (!magic->u6_location_spell(spell) || !b->idle_for_query() || level > 5 || level != b->model().level
      || !player->get_actor() || !b->record_xy(player->get_actor()->get_actor_num(), sx, sy)
      || x < 0 || x == 0xFFFF || y == 0xFFFF)
    return false;
  if (square) {
    Obj *obj = b->record_obj(rec);
    if (y < 0 || rec < -1 || (rec >= 0x100 && (!obj || b->obj_record(obj) != rec)))
      return false;
  } else if (y != -1 && (rec < 0 || rec >= 0x100))
    return false;
  if (rec >= 0 && rec < 0x100 && !game->get_actor_manager()->get_actor((uint8)rec))
    return false;
  return true;
}

bool Event::u6_spell_location_end(int rec, int x, int y, int map_dark, sint8 return_focus, int dir, int cx, int cy, uint8 spell) {
  uint16 level;
  if (!u6_spell_location_ready(rec, x, y, return_focus >= 0 || map_dark >= 0, level, spell))
    return false;
  if (return_focus >= 0) {
    if (dir >= 0)
      u6_b6d9 = dir; // [U6 orig] 0x164EC: no 0x15747 on a returned key
  } else if (map_dark >= 0) {
    // [U6 orig] 0x16A06-0x16A55, 0x15748-0x15814: 04BE keeps 0497 and skips A9.
    u6_tk_focus = 0;
    u6_cursor_px = (cx < 0 ? u6_sdir_cx : cx) << 4;
    u6_cursor_py = (cy < 0 ? u6_sdir_cy : cy) << 4;
    u6_pick_dark = 0;
    u6_set_pick(x, y);
    u6_pick_rec = rec;
    u6_pick_dark = map_dark;
  } else if (u6_tk_focus == 2) {
    u6_cast_panel_cursor(view_manager->get_inventory_view(), false); // 0x16125(2)
    u6_pick_dark = 0;
    u6_set_pick(-1, -1);
    u6_pick_x = x;
    if (y != -1)
      u6_pick_y = y;
    u6_pick_rec = rec;
    if (y == -1) {
      u6_spell_dir_return(); // 0x23EB7: a container top has no Y
      return true;
    }
  } else {
    u6_pick_dark = 0;
    u6_tk_focus = 0;
    u6_pick_rec = rec;
    u6_set_pick(x, y);
  }
  u6_spell_location_resume(rec, x, y, level, return_focus);
  return true;
}

void Event::u6_spell_location_resume(int rec, int x, int y, uint16 level, sint8 return_focus) {
  input.type = EVENTINPUT_MAPCOORD;
  input.u6_map_pick = input.use_square_valid = false;
  input.actor = NULL;
  input.obj = NULL;
  input.set_loc(MapCoord(x, y, level));
  endAction();
  doAction(rec, return_focus);
}

// [U6 orig] 0x1595D / 0x158F7 (iv NULL): buttons 0..4, arrows 5/6, miss -1.
static int u6_panel_mouse_button(sint16 x, sint16 y, InventoryView *iv) {
  if (y >= 0x58)
    return x >= 0xB0 && x <= (iv ? 0xFF : 0xEF) ? (x - 0xB0) >> 4 : -1;
  InventoryWidget *w = iv ? iv->get_inventory_widget() : NULL;
  if (x >= 0xF0 && x <= 0xF7 && w) {
    const int skipped = w->u6_row_offset() * 4, shown = (int) w->u6_shown_count();
    if (y >= 0x20 && y <= 0x27 && skipped != 0)
      return 5;
    if (y >= 0x48 && y <= 0x4F && shown - skipped > 0xC)
      return 6;
  }
  return -1;
}

struct U6PartyHit { int code; bool write_row; sint16 row; };

// [U6 orig] 0x1585F: 0x15889 / 0x158AB write B6B3 even when 0x158B9 drops the code.
static U6PartyHit u6_panel_mouse_list(sint16 x, sint16 y, int top, int size) {
  if (y <= 0x18)
    return {};
  if (x > 0xB0) {
    const auto sar4 = [](int v) { return v >= 0 ? v >> 4 : -((-v + 15) >> 4); }; // (the 8086 sar: rounds down)
    const sint16 row = (sint16) (sar4(y - (x > 0xC0 ? 0x1C : 0x18)) + top);
    return {size > row ? (x > 0xC0 ? 0x90 : 0x92) : 0, true, row};
  }
  if (y < 0x28 && top != 0)
    return {0x93, false, 0};
  if (y >= 0x58 && top < size - 5)
    return {0x94, false, 0};
  return {};
}

static bool u6_party_arrow_band(sint16 x, sint16 y) {
  return x >= 0xA8 && x <= 0xB0
      && ((y >= 0x19 && y <= 0x27) || (y >= 0x58 && y <= 0x67));
}

struct U6MouseHit {
  enum { MAP, BAR, PANEL, REST } region;
  sint8 command;
};

// [U6 orig] 0x15D54: first match in DS:052B, command index at 0x15E46.
static U6MouseHit u6_mouse_hit(sint16 x, sint16 y) {
  if (x >= 8 && x <= 0xA7) {
    if (y >= 8 && y <= 0xA7)
      return {U6MouseHit::MAP, -1};
    if (y >= 0xB0 && y <= 0xBF)
      return {U6MouseHit::BAR, (sint8) ((x - 8) >> 4)};
  }
  if (x >= 0xA8 && x <= 0x137 && y >= 8 && y <= 0x67)
    return {U6MouseHit::PANEL, -1};
  return {U6MouseHit::REST, -1};
}

// [U6 orig] 0x15E9F with 04BE=1: decode controls first, then 0x15EE1's object-zone fallback.
uint16 Event::u6_use_read_mouse_panel(sint16 x, sint16 y, bool guard, bool cast) {
  View *panel = view_manager->u6_logical_view();
  if (!panel || panel->Status() != WIDGET_VISIBLE)
    return 0;
  if (panel == view_manager->get_party_view()) {
    const U6PartyHit hit = u6_panel_mouse_list(x, y, view_manager->get_party_view()->u6_row_offset(),
                                             game->get_party()->get_party_size());
    if (hit.write_row)
      u6_pick_rec = hit.row;
    return hit.code;
  }

  InventoryView *iv = view_manager->get_inventory_view();
  const bool inv = panel == iv;
  if (!inv && panel != view_manager->get_actor_view())
    return 0;
  const int button = u6_panel_mouse_button(x, y, inv ? iv : NULL);
  if (button == 4) {
    u6_use_read_combat(iv);
    if (!cast)
      return 0;
  } else if (button >= 0) {
    const int code = button == 5 ? 0x95 : button == 6 ? 0x96 : u6_spell_panel_action(-1, -1, button);
    if (code == 0x90 || code == 0x92)
      u6_pick_rec = -1;
    return code;
  }
  if (cast && inv) {
    // 0x15747 clears the pick before testing the inventory rectangles.
    u6_pick_dark = 0;
    u6_pick_rec = -1;
    u6_set_pick(-1, -1);
  }
  if (inv && u6_pp_obj_zone(x, y)) {
    int rec, px, py;
    const bool picked = u6_panel_obj_hit(x, y, rec, px, py);
    if (guard && !U6ObjListBridge::get()->active() && u6_inv_root >= 0 && u6_inv_root < 0x100
        && x >= 0x110 && x <= 0x11F && y >= 0x10 && y <= 0x1F) {
      uint16 cx, cy;
      map_window->u6_effect_centre(cx, cy);
      rec = u6_inv_root;
      px = cx;
      py = cy;
    }
    if (picked || guard) {
      // [U6 orig] 0x15EE1: a guard read takes even a missed hit as a fresh pick.
      u6_pick_rec = rec;
      u6_pick_dark = 0;
      u6_set_pick(px, py);
    }
    return 0x8E; // 0x15747 reports a rectangle hit even for an empty slot.
  }
  return 0;
}

// A press claimed by the reader owns its release even after the view changes or Use completes.
bool Event::u6_use_read_mouse(const SDL_Event *e, bool routable, GUI_Widget *locked) {
  if ((e->type != SDL_MOUSEBUTTONDOWN && e->type != SDL_MOUSEBUTTONUP)
      || (e->button.button != SDL_BUTTON_LEFT && e->button.button != SDL_BUTTON_RIGHT))
    return false;
  const uint8 own = (uint8) (1u << e->button.button);
  const bool owned = (u6_use_read_mouse_own & own) != 0;
  u6_use_read_mouse_own &= (uint8) ~own;
  if (e->type == SDL_MOUSEBUTTONUP)
    return owned;
  if (!routable || game->user_paused() || view_manager->gumps_are_active() || !game->is_orig_style())
    return false;

  const bool move_source = last_mode == PUSH_MODE && map_window->get_interface() == INTERFACE_NORMAL
      && u6_first_prompt();
  // A row press can switch panels while the DOS button latch is still held.
  if (move_source && !u6_mouse_fresh && u6_use_read_mouse_own) {
    u6_use_read_mouse_own |= own;
    return true;
  }

  const bool well = scroll->u6_fountain_question(), wait = scroll->u6_key_wait_on();
  const bool instrument = u6_instrument_read();
  const bool guard = u6_rest_guard_live();
  if (locked && !(locked == scroll && (well || wait)))
    return false;
  View *panel = view_manager->u6_logical_view();
  const bool move_party = move_source
      && panel && panel == view_manager->get_party_view() && panel == view_manager->get_current_view()
      && panel->Status() == WIDGET_VISIBLE;
  if (!well && !wait && !instrument && !guard && !move_party)
    return false;

  // [U6 orig] 248a: 0x14251 -> 0x17099 handles party codes inside Move's source read.
  // Leave the other mouse regions on Move's existing source paths.
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  const U6MouseHit zone = u6_mouse_hit(x, y);
  if (move_party && zone.region != U6MouseHit::PANEL)
    return false;
  u6_use_read_mouse_own |= own;
  if (!u6_mouse_fresh)
    return true;
  if (move_party) {
    const uint16 code = u6_use_read_mouse_panel(x, y, false);
    if (code)
      u6_raw_panel(code, NULL, true);
    return true;
  }

  // 0x1642B: use the scaled event snapshot before SDL rewrites widget coordinates.
  uint16 code = 0;
  switch (zone.region) {
    case U6MouseHit::PANEL:
      code = u6_use_read_mouse_panel(x, y, guard);
      break;
    case U6MouseHit::MAP:
      if (guard) {
        const uint8 z = player->get_actor()->get_z();
        u6_rest_guard_map_pick(MapCoord(WRAPPED_COORD(map_window->get_cur_x() + (x >> 4), z),
                                      WRAPPED_COORD(map_window->get_cur_y() + (y >> 4), z), z));
      }
      code = 0x8E;
      break;
    case U6MouseHit::BAR:
      if (e->button.button == SDL_BUTTON_RIGHT)
        game->get_command_bar()->select_action(zone.command); // 0x15CAD
      else
        code = 0x81 + zone.command;
      break;
    case U6MouseHit::REST:
      u6_set_pick(-1, -1);
      code = 0x8F;
      break;
  }
  if (code && !u6_raw_panel(code, NULL, true)) {
    if (guard)
      u6_rest_guard_return(code);
    else if (instrument) {
      input.type = EVENTINPUT_KEY;
      input.action_key_type = OTHER_KEY;
      u6_instrument_return(SDLK_UNKNOWN);
    } else
      u6_scroll_read_return(well, code);
  }
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-16: a press while Wizard Eye reads (0x24B1B: 04BE 0). Only 0x80 moves the eye and counts (0x24B22); every
 * other code is the next read. Fresh: the map's direction 0x80 (u6_eye_poll moves), its centre 0x8F; 0xA9 (the right button, 2CC5 set) 0x15747's pick, 2CC5's
 * code and at most the latch's 0x8E (0x17107-0x17131): nothing is run; an icon left 0x81 + n, right 2CC5 (0x15CAD); region 3 0x8F, B6AF = B6B1 = -1. A
 * second button: nothing. The panel's codes 0x17099 does itself (5b-17: u6_dir_mouse_panel) */
bool Event::u6_eye_mouse(uint8 own) {
  if (!map_window->u6_wizard_eye_active() || !u6_cursor_active())
    return false;
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  if (!u6_mouse_fresh || map_window->u6_eye_end_pending)
    return true;
  u6_b64f_80 = u6_press_80; // (0x16438)
  const bool right = (own & (1 << SDL_BUTTON_RIGHT)) != 0, a9 = right && game->get_command_bar()->get_selected_action() != -1;
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  const U6MouseHit zone = u6_mouse_hit(x, y);
  if (zone.region == U6MouseHit::BAR) {
    if (right)
      game->get_command_bar()->select_action(zone.command);
  } else if (zone.region == U6MouseHit::REST)
    u6_set_pick(-1, -1);
  else if (zone.region == U6MouseHit::MAP) {
    if (a9) {
      const uint8 z = player->get_actor()->get_z();
      const uint16 wx = WRAPPED_COORD(map_window->get_cur_x() + (x >> 4), z), wy = WRAPPED_COORD(map_window->get_cur_y() + (y >> 4), z);
      u6_set_pick(wx, wy);
      u6_map_pick_rec(wx, wy, z);
    }
  } else if (a9) { // (0x15E95-0x15E98, as u6_dir_mouse_off)
    int rec = -1, px = -1, py = -1;
    if (view_manager->u6_logical_view() == (View *) view_manager->get_inventory_view() && u6_pp_obj_zone(x, y))
      u6_panel_obj_hit(x, y, rec, px, py);
    u6_pick_dark = 0;
    u6_pick_rec = rec;
    u6_set_pick(px, py);
  } else {
    if (!u6_dir_mouse_panel(x, y) && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: a panel press in Wizard Eye's read (recorded)\n");
    u6_eye_show(); // (a changed panel hides nuvie's cursor; 0492 stays)
  }
  return true;
}

/* plan 109 §513 PB-4b-5c-5b-17: the eye still reads (its loop's events may go on). A panel's change clears the GUI focus (ViewManager::set_current_view), the
 * eye's keys come by it; the kept key is given back. The end leaves the queue to the command loop (0x24B79-0x24B8D: no read) */
bool Event::u6_eye_reads() {
  if (!map_window->u6_wizard_eye_active() || map_window->u6_eye_end_pending)
    return false;
  if (gui->get_focused_widget() != map_window)
    map_window->grab_focus();
  u6_kept_give(false);
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-19: 0492 when the eye begins. 0497 0: its first read's 0x16125(0) and 0492 = 0 (0x165C1-0x165D6). 0497 1 (TAB before an
 * icon Cast: 0x141E1 writes neither): the Cast's 0492 and the cell stay. The crystal ball clears 0492 before its questions (0x34FC5). reads: not ended
 * by its start square (then 0492 is left alone) */
void Event::u6_eye_begin(bool reads) {
  u6_eye_focus = 0;
  u6_eye_read = reads;
  if (reads)
    u6_latch_pending = false; // [U6 orig] PB-4b-5c-5d-2: 0x24B1B's first read takes the latch's 0x8E - only 0x80 moves the eye
  if (mode == CAST_MODE && u6_0497 != 0) {
    if (u6_eye_0492 >= 0 && u6_eye_0492 <= 2 && u6_eye_0492 == u6_cast_0492 && (u6_eye_0492 != 1 || u6_cell_known)) {
      u6_eye_focus = u6_eye_0492;
      u6_eye_read = true;
    } else if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: Wizard Eye begun with 0497 set and an unknown 0492 or cell (PB-4b-5c-5b-19, recorded)\n");
  } else if (mode == CAST_MODE && reads) {
    u6_cmd_complete(); // (0x16125(0) for an 0492 2 the Cast kept)
    u6_cast_0492 = 0;
  }
  u6_eye_show();
}

/* [U6 orig] PB-4b-5c-5b-19: the eye's end keeps 0492 (none of 0x24B79-0x24BD6 writes it). A Cast: 0x25CD8 restores EBAB (0x13A67: 0x16125(1)), then 0x14306's
 * 0x16125(0) on that panel (endAction). The ball's Use has its 0x14306 at once; nuvie's command is already over: the 0x16125(0) here */
void Event::u6_eye_end() {
  if (mode == CAST_MODE && u6_eye_read) {
    u6_cast_0492 = u6_eye_focus;
    u6_cmd_focus2 = u6_cmd_sdir_retained = u6_eye_focus == 2;
  } else if (mode != CAST_MODE && u6_eye_focus == 2)
    u6_tk_panel_erase(view_manager->u6_logical_view());
  u6_eye_focus = 0;
  map_window->set_show_cursor(false); // (the panels' too)
  input.select_from_inventory = false;
}

// PB-4b-5c-5b-19: nuvie's cursors as 0492 and the panel (04C0) say; no pixel written (a press's stays)
void Event::u6_eye_show() {
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  View *v = view_manager->get_current_view();
  if (u6_eye_focus == 1)
    u6_place_cell();
  map_window->set_show_cursor(u6_eye_focus == 1);
  if (u6_eye_focus != 2)
    return;
  if (v == (View *) iv)
    iv->set_show_cursor(true);
  else if (v == (View *) av) { // (0x16198: 049A = 3, 0499 <= 3)
    int c, r;
    iv->u6_cursor_0499(c, r);
    c = c < 0 ? 0 : c > 3 ? 3 : c;
    iv->u6_cursor_set_0499(c, 3);
    av->moveCursorToButton(c);
    av->set_show_cursor(true);
  }
}

/* [U6 orig] PB-4b-5c-5b-19: a direction key (0x80) by 0492: 1 the cell (0x16ACA-0x16B38), 2 the cell of the inventory or the stats (0x16B77, 0x16CC2); else, 2
 * on the party list too, returned: the eye moves */
void Event::u6_eye_move(sint8 d) {
  sint16 dx, dy;
  u6_dir_step(d, dx, dy);
  View *v = view_manager->u6_logical_view();
  if (u6_eye_focus == 1) {
    u6_b6d9 = d;
    u6_move_cell(dx, dy);
  } else if (u6_eye_focus == 2 && v == view_manager->get_current_view()
             && (v == (View *) view_manager->get_inventory_view() || v == (View *) view_manager->get_actor_view())) {
    u6_tk_panel_move(v, dx, dy, d);
    u6_eye_show();
  } else
    map_window->u6_eye_go(d);
}

/* [U6 orig] PB-4b-5c-5b-19: the keys 0492 takes in the eye's read; false: the others, returned or 27A9's. TAB from 0 (0x16D89-0x16DD6): the inventory 2, else 1;
 * cell 5,5, 0497 1. From 1 (0x16979): 2, the inventory of the selected member unless it shows. From 2 (0x169DD): 0x16125(0), 1. Space / ESC 0x16125(0), 0: the eye goes on. 1: Enter
 * ('C' with 04C2 0x82, 'U' 0x88) 0492 0, 0497 0, the cell's pixel and 0x15747's pick - 0x8E / 0xA9, returned: nothing; a digit the member's pick, 0492 0 (0x16D14-0x16D5A). 2: Enter ('U'
 * with 0x88) 0x16125(2), 0x1595D / 0x158F7 (u6_eye_enter) */
bool Event::u6_eye_focus_key(int ch) {
  InventoryView *iv = view_manager->get_inventory_view();
  View *v = view_manager->u6_logical_view();
  const bool cast = mode == CAST_MODE;
  if (ch >= 'a' && ch <= 'z')
    ch -= 'a' - 'A';
  if (ch == 9) {
    if (u6_eye_focus == 0) {
      u6_eye_focus = v == (View *) iv ? 2 : 1;
      u6_seed_cell();
      u6_place_cell();
    } else if (u6_eye_focus == 1) {
      u6_eye_focus = 2;
      if (v != (View *) iv)
        u6_open_inv_panel(iv, player->u6_aboard() ? 0 : player->u6_selected_slot());
    } else {
      u6_tk_panel_erase(v);
      u6_eye_focus = 1;
    }
    if (u6_eye_focus == 2)
      u6_cast_panel_cursor(view_manager->u6_logical_view()); // 0x16125(1)
  } else if (u6_eye_focus == 0 || (u6_eye_focus == 2 && ch == 13 && v == (View *) view_manager->get_party_view()))
    return false;
  else if (ch == 0x20 || ch == 0x1B) {
    if (u6_eye_focus == 2)
      u6_tk_panel_erase(v);
    u6_eye_focus = 0;
  } else if (ch == 13 || (!cast && ch == 'U') || (cast && ch == 'C' && u6_eye_focus == 1)) {
    if (u6_eye_focus == 2)
      u6_eye_enter();
    else {
      const uint8 z = player->get_actor()->get_z();
      const uint16 wx = WRAPPED_COORD(map_window->get_cur_x() + u6_sdir_cx, z), wy = WRAPPED_COORD(map_window->get_cur_y() + u6_sdir_cy, z);
      u6_eye_focus = 0;
      u6_0497 = 0;
      u6_cursor_px = (sint16) (u6_sdir_cx << 4);
      u6_cursor_py = (sint16) (u6_sdir_cy << 4);
      u6_set_pick(wx, wy);
      u6_map_pick_rec(wx, wy, z);
    }
  } else if (u6_eye_focus == 1 && ch >= '1' && ch < '1' + (int) game->get_party()->get_party_size()) {
    Actor *a = game->get_party()->get_actor((uint8) (ch - '1'));
    uint16 x = a->get_x(), y = a->get_y();
    if (player->u6_aboard()) // (0x16D42: 2C56 / 2C58, the eye's)
      map_window->u6_effect_centre(x, y);
    u6_eye_focus = 0;
    u6_pick_dark = 0;
    u6_pick_rec = a->get_actor_num();
    u6_set_pick(x, y);
  } else
    return false;
  u6_eye_show();
  return true;
}

// [U6 orig] PB-4b-5c-5b-19: 0x16A61 in the eye's read - 0x1595D on the inventory, 0x158F7 on the stats; returned on the party list (the codes: u6_spell_panel_action's)
void Event::u6_eye_enter() {
  InventoryView *iv = view_manager->get_inventory_view();
  View *v = view_manager->u6_logical_view();
  const bool inv = v == (View *) iv;
  if (v != view_manager->get_current_view() || (!inv && v != (View *) view_manager->get_actor_view()))
    return;
  int area = 3, x = 0, y = 0;
  if (inv)
    iv->u6_cursor_cell(area, x, y);
  else
    x = view_manager->get_actor_view()->u6_cursor_button();
  u6_panel_pixel(true); // 0x16125(2)
  if (area == 3) { // INVAREA_COMMAND
    const int code = u6_spell_panel_action(-1, -1, x);
    if (code < 0)
      iv->simulate_CB_callback();
    if (code == 0x90 || code == 0x92)
      u6_pick_rec = -1;
    if (code > 0)
      u6_eye_panel((uint16) code);
  } else if (area == 1) // INVAREA_TOP
    u6_eye_panel(0x9F);
  else {
    const char *stop = u6_sdir_inv_cell(area == 2, x, y);
    if (stop && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: Wizard Eye's read - the inventory focus's Enter on %s, recorded)\n", stop);
  }
}

// [U6 orig] PB-4b-5c-5b-19: a panel code 0x17099 does in the eye's read: 0x91 0492 = 0 (0x17134); 0x17200's codes 0x16125(1)
void Event::u6_eye_panel(uint16 code) {
  if (code == 0x91)
    u6_eye_focus = 0;
  if (!u6_raw_panel(code))
    return;
  if (u6_eye_focus == 2 && (code == 0x95 || code == 0x96 || code == 0x9F || code == 0xA0 || code == 0xA7 || code == 0xA8))
    u6_panel_pixel();
  if (code == 0x95 || code == 0x96)
    u6_handled_panel_refresh(NULL); // (0x17364)
  u6_eye_show();
}

// the direction (0 N .. 7 NW) of a key, -1: none
sint8 Event::u6_key_direction(const SDL_Keysym &key) {
  static const struct { ActionKeyType t; SDL_Keycode k, kp; } dirs[] = { // (0 N .. 7 NW)
    { NORTH_KEY, SDLK_UP, SDLK_KP_8 }, { NORTH_EAST_KEY, SDLK_PAGEUP, SDLK_KP_9 }, { EAST_KEY, SDLK_RIGHT, SDLK_KP_6 }, { SOUTH_EAST_KEY, SDLK_PAGEDOWN, SDLK_KP_3 },
    { SOUTH_KEY, SDLK_DOWN, SDLK_KP_2 }, { SOUTH_WEST_KEY, SDLK_END, SDLK_KP_1 }, { WEST_KEY, SDLK_LEFT, SDLK_KP_4 }, { NORTH_WEST_KEY, SDLK_HOME, SDLK_KP_7 } };
  const SDL_Keycode sym = key.sym;
  const ActionKeyType t = keybinder->GetActionKeyType(keybinder->get_ActionType(key));
  const bool ctl = (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) != 0;
  for (sint8 d = 0; d < 16; d++) // (nuvie's bindings first; '.': a binding without a type, 0)
    if (d < 8 ? t == dirs[d].t && sym != SDLK_PERIOD : !ctl && (sym == dirs[d - 8].k || sym == dirs[d - 8].kp))
      return d & 7;
  return -1;
}

/* [U6 orig] PB-4b-5c-5b-17: a key of the eye's read (04BE 0; 0492 1 / 2: u6_eye_focus_key, u6_eye_move). The eight directions (0x164A4, the keypad's whatever NumLock says) 0x80; ESC 0x1B the end
 * (0x24B7F; Space, nuvie's other cancel key, is only returned); 27A9's panel keys are done inside the read; the others are returned: the next read */
void Event::u6_eye_key(const SDL_Keysym &key) {
  if (map_window->u6_eye_end_pending || u6_modifier_only(key.sym))
    return;
  const SDL_Keycode sym = key.sym;
  const ActionType a = keybinder->get_ActionType(key);
  const ActionKeyType t = keybinder->GetActionKeyType(a);
  const bool ctl = (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) != 0;
  const sint8 dir = u6_key_direction(key);
  if (dir >= 0) {
    u6_eye_move(dir);
    return;
  }
  if (sym == SDLK_ESCAPE ? !(key.mod & KMOD_ALT) : t == CANCEL_ACTION_KEY && !(sym >= 0x20 && sym <= 0x7E)) { // (the BIOS: Ctrl + ESC 011B too, Alt + ESC not)
    if (!u6_eye_focus_key(0x1B))
      map_window->u6_wizard_eye_finish();
    return;
  }
  if (!ctl) {
    const bool fn = sym >= SDLK_F1 && sym <= SDLK_F10;
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SDL_KEYDOWN;
    ev.key.state = SDL_PRESSED;
    ev.key.keysym = key;
    const int ch = sym == SDLK_TAB || t == TOGGLE_CURSOR_KEY ? 9 : sym == SDLK_RETURN || sym == SDLK_KP_ENTER ? 13 : fn || sym == SDLK_KP_5 ? -1 : u6_key_ascii(&ev);
    if (ch < 0 && (key.mod & KMOD_SHIFT) && sym > 0x20 && sym <= 0x7E && !(sym >= SDLK_a && sym <= SDLK_z) && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: Wizard Eye's read - a shifted key without text (recorded)\n");
    if (u6_eye_char(ch, fn && !(key.mod & KMOD_SHIFT) ? (int) (sym - SDLK_F1) : -1))
      return;
  }
  keybinder->handle_always_available_keys(a);
}

/* [U6 orig] PB-4b-5c-5b-17: 0x16D89-0x16F4C in the eye's read: the focus's keys, the panel's keys by 04C0; F1..: B6B3 = the row, '*' FFFF */
bool Event::u6_eye_char(int ch, int fkey) {
  if (u6_eye_focus_key(ch))
    return true;
  const int code = u6_spell_panel_action(ch, fkey);
  if (!code)
    return false;
  if (code < 0) {
    u6_cursor_px = 0xF8;
    u6_cursor_py = 0x60;
    view_manager->get_inventory_view()->simulate_CB_callback(); // (04B3 0: nothing)
    return true;
  }
  if (code == 0x90 || code == 0x92)
    u6_pick_rec = fkey;
  u6_eye_panel((uint16) code);
  return true;
}

/* [U6 orig] PB-4b-5c-5b-17: a raw code (Alt + digits) in the eye's read: 0x80 the step of B6D9, 0x1B the end, 0x90.. 0x17099's; 2CC5's (0xA9) and the commands'
 * codes are returned: nothing - never a command inside the running spell */
void Event::u6_eye_raw(uint16 c) {
  if (map_window->u6_eye_end_pending)
    return;
  if (c == 0x80) {
    if (u6_b6d9 >= 0 && u6_b6d9 < 8)
      u6_eye_move(u6_b6d9);
  } else if (c == 0x1B) {
    if (!u6_eye_focus_key(0x1B))
      map_window->u6_wizard_eye_finish();
  } else if (c < 0x80)
    u6_eye_char(c, -1);
  else if (c >= 0xA2 && c <= 0xA5) {
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: the spell page %02X over the panel in Wizard Eye's read (0x21833, recorded)\n", c);
  } else if (c != 0xA9)
    u6_eye_panel(c);
}

// (u6_eye_poll's test, nothing written: the held button's direction, -1 the centre, -2 no map code)
sint8 Event::u6_eye_dir() {
  const uint8 btn = view_manager->u6_mouse_btn & 3;
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  if (!(u6_held_override >= 0 ? u6_held_override != 0 : btn != 0) || x < 8 || x > 0xA7 || y < 8 || y > 0xA7
      || ((btn & 2) && game->get_command_bar()->get_selected_action() != -1))
    return -2;
  return u6_press_dir((sint16)(x - 0x58), (sint16)(y - 0x58));
}

/* [U6 orig] PB-4b-5c-5b-16: one read of the eye with a button held - the direction it moves by, -1 none. 0x15DC6-0x15E27: not the right button with a right-click
 * command, not the centre; 04C4 is 0 here (no walk target: 0x15735), 17AE 0; B6D9 is written before 0x1643D drops the code (B64F != 0x80) */
sint8 Event::u6_eye_poll() {
  if (!(u6_held_override >= 0 ? u6_held_override != 0 : (view_manager->u6_mouse_btn & 3) != 0))
    return -1;
  u6_cursor_px = view_manager->u6_mouse_x;
  u6_cursor_py = view_manager->u6_mouse_y;
  const sint8 d = u6_eye_dir();
  if (d > -2)
    u6_walk_target_reset();
  if (d < 0)
    return -1;
  u6_b6d9 = d;
  return u6_b64f_80 ? d : -1;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-7: a fresh press in the command loop - ds:052B's region 3 (the map window's border left, top and
 * bottom, the message scroll, the rest) is 0x8F, B6AF = B6B1 = -1 (0x15EFD-0x15F0D), whatever the right-click command. The border's right strip
 * (x A8-AF, y 8-67) is the panel's: 0xA9 for the right button with a right-click command, else no code (0x1595D's 0x15747 above y 0x58, 0x158F7; the party
 * list's arrows). Neither walks: B64F is no 0x80.
 * PB-4b-5c-5b-8: a second button while the other is held is no press (04BC 0, 0x16404-0x16416), wherever it is: only the held poll goes on */
bool Event::u6_loop_mouse(uint8 own) {
  if (!(own & ((1 << SDL_BUTTON_LEFT) | (1 << SDL_BUTTON_RIGHT))) || !u6_cursor_active()
      || (mode != MOVE_MODE && mode != EQUIP_MODE) || !u6_held_read() || u6_latch_pending || map_window->u6_wizard_eye_active()
      || game->get_gui()->get_locked_widget())
    return false;
  if (!u6_mouse_fresh) {
    if (!(view_manager->u6_mouse_btn & ((own & (1 << SDL_BUTTON_LEFT)) ? 2 : 1)))
      return false; // (the same button again, its release lost: the widgets)
    u6_pp_mouse_own |= own;
    u6_pp_mouse_claimed = true;
    return true;
  }
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  const U6MouseHit zone = u6_mouse_hit(x, y);
  const bool panel = zone.region == U6MouseHit::PANEL;
  const bool strip = panel && x < 0xB0;
  const bool roster = u6_idle_party();
  const bool selected_right = (own & (1 << SDL_BUTTON_RIGHT)) && game->get_command_bar()->get_selected_action() != -1;
  // [U6 orig] 0x15E75-0x15E9C: the repeat takes the whole panel before its rows, arrows and buttons, whatever 04C0; 0x15747 picks
  // only in 0x92's object rectangles (an empty cell too)
  const bool a9 = selected_right && panel;
  int hit_rec = -1, hit_x = -1, hit_y = -1;
  if (a9 && view_manager->u6_logical_view() == (View *) view_manager->get_inventory_view() && u6_pp_obj_zone(x, y)
      && !u6_panel_obj_hit(x, y, hit_rec, hit_x, hit_y))
    return false; // (unknown words: the widgets)
  const bool map_a9 = selected_right && roster && zone.region == U6MouseHit::MAP;
  if (map_a9) {
    const uint8 z = player->get_actor()->get_z();
    const uint16 wx = WRAPPED_COORD(map_window->get_cur_x() + (x >> 4), z);
    const uint16 wy = WRAPPED_COORD(map_window->get_cur_y() + (y >> 4), z);
    if (!u6_map_pick_rec(wx, wy, z))
      return false;
    u6_set_pick(wx, wy);
  } else if (zone.region != U6MouseHit::REST && !strip && !a9) {
    return false;
  }
  if (strip && !a9 && view_manager->get_current_view() == (View *) view_manager->get_party_view())
    return false; // the roster arrow route follows the command loop
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  if (map_a9) {
    u6_raw_repeat();
    return true;
  }
  if (!panel) {
    u6_set_pick(-1, -1);
    u6_press_pass();
    return true;
  }
  if (a9 || (y < 0x58 && view_manager->u6_logical_view() == (View *) view_manager->get_inventory_view())) { // 0x15747 off the cells and the doll
    u6_pick_dark = 0;
    u6_pick_rec = hit_rec;
    u6_set_pick(hit_x, hit_y);
  }
  if (a9)
    u6_raw_repeat();
  return true;
}

/* [U6 orig] PB-4b-5c-5c-2b / 5d-1: 0x15D54 with 04BE 1 in the Cast's list read (the key C's too) and over a list switched to a panel. Fresh presses:
 * the map 0x8E with 0x15747's picks, either button (0x15E2D); an icon left 0x81 + n, returned (0x15E46), right ds:2CC5 only (0x15CAD); the list's
 * panel 0x15C2B, either button; the rest 0x8F with B6AF = B6B1 = -1 (0x15EFD). A second button: no press (0x16416). 0492 and its cell kept.
 * (04BE skips A9.) A left press on the map in the own list is SpellView::MouseDown's. */
bool Event::u6_cast_mouse(uint8 own) {
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  SpellView *sv = view_manager->get_spell_view();
  const bool list = !u6_cast_foreign && view_manager->u6_cast_list && sv && view_manager->get_current_view() == (View *) sv && sv->u6_classic_view();
  if (!(list || (u6_cast_foreign && u6_cast_icon)) || !u6_cursor_active() || mode != KEYINPUT_MODE || callback_target != (CallBack *) magic || !magic
      || !magic->u6_choosing_spell() || !u6_held_read() || game->get_gui()->get_locked_widget()
      || !(own & ((1 << SDL_BUTTON_LEFT) | (1 << SDL_BUTTON_RIGHT))))
    return false;
  if (!u6_mouse_fresh) {
    if (!(view_manager->u6_mouse_btn & ((own & (1 << SDL_BUTTON_LEFT)) ? 2 : 1)))
      return false; // (the same button again, its release lost: the widgets)
    u6_pp_mouse_own |= own;
    u6_pp_mouse_claimed = true;
    return true;
  }
  const U6MouseHit zone = u6_mouse_hit(x, y);
  const bool right = (own & (1 << SDL_BUTTON_RIGHT)) != 0, on_map = zone.region == U6MouseHit::MAP;
  if (on_map && !right && list)
    return false;
  if (list || !on_map) {
    u6_pp_mouse_own |= own;
    u6_pp_mouse_claimed = true;
    u6_cursor_px = x;
    u6_cursor_py = y;
    if (on_map) // (GUI coordinates)
      sv->MouseDown(x + game->get_game_x_offset(), y + game->get_game_y_offset(), SDL_BUTTON_LEFT);
    else if (zone.region == U6MouseHit::PANEL) {
      if (list)
        sv->u6_press_panel(x, y);
      else {
        const uint16 code = u6_use_read_mouse_panel(x, y, false, true);
        if (getenv("U6_OBJLIST_TRACE"))
          fprintf(stderr, "U6OBJLIST Cast panel code %02X\n", (unsigned) code);
        if (code == 0x8E)
          u6_cast_list_return(0x8E);
        else if (code)
          u6_cast_foreign_code(code);
      }
    } else if (zone.region == U6MouseHit::REST) {
      u6_set_pick(-1, -1);
      u6_cast_list_return(0x8F);
    } else if (right)
      game->get_command_bar()->select_action(zone.command);
    else
      u6_cast_list_return((uint16) (0x81 + zone.command));
    return true;
  }
  const uint8 z = player->get_actor()->get_z();
  const uint16 wx = WRAPPED_COORD(map_window->get_cur_x() + (x >> 4), z), wy = WRAPPED_COORD(map_window->get_cur_y() + (y >> 4), z);
  if (!u6_map_pick_rec(wx, wy, z))
    return false; // (the model cannot say: nothing, as before)
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  u6_cursor_px = x;
  u6_cursor_py = y;
  u6_set_pick(wx, wy);
  u6_cast_supply();
  return true;
}

// [U6 orig] 0x15D54: fresh mouse presses during Look's object read with A1 visible.
bool Event::u6_look_list_mouse(uint8 own) {
  SpellView *sv = view_manager->get_spell_view();
  const bool switched = u6_look_panel_shown();
  if (!u6_cursor_active() || mode != LOOK_MODE || !looking_at_spellbook || !u6_held_read() || gui->get_locked_widget()
      || !sv || (!switched && view_manager->get_current_view() != (View *) sv) || !sv->u6_classic_view() || sv->u6_is_kept()
      || !(own & ((1 << SDL_BUTTON_LEFT) | (1 << SDL_BUTTON_RIGHT))))
    return false;
  if (!u6_mouse_fresh) {
    if (!(view_manager->u6_mouse_btn & ((own & (1 << SDL_BUTTON_LEFT)) ? 2 : 1)))
      return false;
    u6_pp_mouse_own |= own;
    u6_pp_mouse_claimed = true;
    return true;
  }

  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  if (x < 0 || x > 0x13F || y < 0 || y > 0xC7)
    return false;
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  u6_note_cursor(x, y);

  const U6MouseHit zone = u6_mouse_hit(x, y);
  uint8 code = 0;
  switch (zone.region) {
    case U6MouseHit::PANEL:
      code = switched ? u6_use_read_mouse_panel(x, y, false, true) : sv->u6_press_panel(x, y, true);
      break;
    case U6MouseHit::MAP: {
      const uint8 z = player->get_actor()->get_z();
      const uint16 wx = WRAPPED_COORD(map_window->get_cur_x() + (x >> 4), z);
      const uint16 wy = WRAPPED_COORD(map_window->get_cur_y() + (y >> 4), z);
      u6_set_pick(wx, wy);
      if (!u6_map_pick_rec(wx, wy, z)) {
        if (getenv("U6_OBJLIST_TRACE"))
          fprintf(stderr, "U6OBJLIST stop: Look spell list mouse map pick query failed at %u,%u (HEAD fallback)\n",
                  (unsigned) wx, (unsigned) wy);
        sv->close_look();
        return true;
      }
      code = 0x8E;
      break;
    }
    case U6MouseHit::BAR:
      if (own & (1 << SDL_BUTTON_RIGHT))
        game->get_command_bar()->select_action(zone.command);
      else
        code = 0x81 + zone.command;
      break;
    case U6MouseHit::REST:
      u6_set_pick(-1, -1);
      code = 0x8F;
      break;
  }
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST Look mouse code %02X record %d pick %d,%d focus %u\n",
            (unsigned) code, u6_pick_rec, u6_pick_x, u6_pick_y, (unsigned) u6_look_list_0492);
  if (switched && zone.region == U6MouseHit::PANEL && code && code != 0x8E)
    u6_look_panel_code(code);
  else if (code >= 0xA2 && code <= 0xA5)
    u6_raw_spell_page(code);
  else if (code)
    sv->u6_look_result(code, code == 0x8E ? u6_pick_rec : -1);
  return true;
}

bool Event::u6_ench_read() const {
  SpellView *sv = view_manager->get_spell_view();
  return game->get_game_type() == NUVIE_GAME_U6 && magic && magic->is_waiting_for_spell() && sv && sv->u6_event_read() && view_manager->get_current_view() == (View *) sv;
}

/* [U6 orig] PB-4b-5c-5d-4a: a target given by a press in the Cast's list (0x25AB5) skips Enchant's target read (0x24849): its list
 * read (0x2498C) has the Cast list's 0492; else the 0492 its own target read left (u6_ench_read0492). -1: not modelled */
int Event::u6_ench_0492() const {
  if (!u6_ench_read())
    return -1;
  return magic->u6_target_given() ? u6_cast_0492 : u6_ench_read0492; // (PB-4b-5c-5d-4b: after its own target read)
}

/* [U6 orig] PB-4b-5c-5d-3a / 5d-3c: 0x249C6-0x249CA - the spell EBB6[B6B3] with no bound test: 0..7 the page's cells (a row, or the actor of
 * that number), 0x100..0xBFF ds:ECB6..F7B5 (U6PastDS.h). 8..0xFF (EBBE.., live variables), a byte nuvie does not know and a number
 * without a spell: -1, a traced stop */
int Event::u6_ench_spell(int rec) {
  SpellView *sv = view_manager->get_spell_view();
  int b = -1;
  if (rec >= 0 && rec < 8 && sv)
    b = sv->u6_cell_spell(rec);
  else if (rec >= 0x100 && rec < 0xC00)
    b = U6PastDS::read((uint16) (0xEBB6 + rec), view_manager->u6_text_pair_frozen());
  // (PB-4b-5c-5d-3b: a number without a spell is taken too, with its odd words)
  if (b >= 0 && ((b < 0x80 && magic->get_spell((uint8) b) != NULL) || Magic::u6_odd_words((uint8) b) != NULL))
    return b;
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST stop: Enchant's list - EBB6[%d] is %d, no known number (PB-4b-5c-5d-3b, recorded)\n", rec, b);
  return -1;
}

/* [U6 orig] PB-4b-5c-5d-4c-1: Enchant's list read (04C0 0xA1, 04BE 1) with 0492 1 - 16399.c 215-376, then 27A9 breaks to the 0xA1 block
 * (438-470) and the loop returns any nonzero code: a direction (0x80) moves 0493 / 0494 inside 0..10, B6D9, the read goes on (not the list
 * cursor); Enter or 'C' (04C2 0x82, 97-109) -> 0492 0, B6A3 / B6A5 = cell << 4, 0x15747 at the cell, 0x8E; '1'.. below 8E50 -> B6DF 0,
 * 0492 0, B6B3 the member's actor, B6AF / B6B1 its square, 0x8E; space / ESC -> 0x16125(0), 0492 0, the read goes on; TAB -> 0492 2 with
 * 04C0 0x92 (not modelled: false, nuvie's key); any other key returned raw -> 0x249AA "none". The Cast list's own keys: u6_cast_foreign_key */
bool Event::u6_ench_focus1_key(const SDL_Event *event) {
  const SDL_Keycode sym = event->key.keysym.sym;
  if (sym == SDLK_TAB && !(event->key.keysym.mod & KMOD_SHIFT)) {
    // [U6 orig] PB-4b-5c-5d-4c-2: 16399.c 216-229 - 0492 2; 04C0 != 0x92: 04B3 = 2C54's slot (aboard 0), 04C0 = 0x92, 033A = 1, 0x13A67
    // (the inventory over the list); 0x16125(1); the read goes on over that panel (u6_cast_foreign's keys, Enchant's 0x249AA)
    InventoryView *iv = view_manager->get_inventory_view();
    if (!iv)
      return false;
    if (view_manager->u6_logical_view() != (View *) iv) {
      Actor *pa = player->get_actor();
      int slot = player->u6_aboard() || !pa ? 0 : game->get_party()->get_member_num(pa);
      if (slot < 0) slot = 0;
      iv->u6_set_solo_clamp_off(true);
      iv->set_party_member((uint8) slot);
      iv->u6_set_solo_clamp_off(false);
      view_manager->u6_set_logical((View *) iv);
      view_manager->u6_set_033a();
      view_manager->u6_panel_refresh();
    }
    u6_cast_foreign = true;
    u6_ench_inv = true;
    u6_cast_inv_open();
    return true;
  }
  static const struct { SDL_Keycode k; int d; } dirs[] = {
    { SDLK_UP, 0 }, { SDLK_RIGHT, 2 }, { SDLK_DOWN, 4 }, { SDLK_LEFT, 6 }, { SDLK_HOME, 7 }, { SDLK_PAGEUP, 1 },
    { SDLK_END, 5 }, { SDLK_PAGEDOWN, 3 }, { SDLK_KP_8, 0 }, { SDLK_KP_9, 1 }, { SDLK_KP_6, 2 }, { SDLK_KP_3, 3 },
    { SDLK_KP_2, 4 }, { SDLK_KP_1, 5 }, { SDLK_KP_4, 6 }, { SDLK_KP_7, 7 } };
  int dir = -1;
  for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) if (dirs[i].k == sym) dir = dirs[i].d;
  if (dir >= 0) {
    u6_b6d9 = dir;
    const int nx = u6_cast_cx + u6_dir_step_x[dir], ny = u6_cast_cy + u6_dir_step_y[dir];
    if (u6_sdir_range == -1) { // [U6 orig] 0x16B38: adjacent pick with focus and cell retained
      const MapCoord centre = u6_centre_loc();
      const int x = centre.x + nx - 5, y = centre.y + ny - 5;
      u6_cursor_px = nx * 16;
      u6_cursor_py = ny * 16;
      u6_pick_dark = 0;
      u6_set_pick(x, y);
      if (u6_map_pick_rec(x, y, centre.z))
        u6_ench_return(0x8E);
      return true;
    }
    // [U6 orig] 0x16ACA-0x16B29: same bounds and signed range as u6_spell_step_cell.
    if (nx < 0 || nx > 10 || ny < 0 || ny > 10
        || game->get_script()->call_get_combat_range(abs(nx - 5), abs(ny - 5)) > u6_sdir_range)
      return true;
    u6_cast_cx = (sint8) nx;
    u6_cast_cy = (sint8) ny;
    map_window->moveCursorRelative(u6_dir_step_x[dir], u6_dir_step_y[dir]);
    u6_store_cell(nx, ny);
    u6_cursor_screen();
    return true;
  }
  const int dch = sym == SDLK_KP_5 ? -1 : u6_key_ascii(event);
  const int size = game->get_party()->get_party_size();
  if (sym == SDLK_SPACE || sym == SDLK_ESCAPE) {
    u6_ench_set0492(0);
    map_window->set_show_cursor(false);
    return true;
  }
  if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || dch == 'c' || dch == 'C') {
    const MapCoord c = map_window->get_cursorCoord();
    u6_ench_set0492(0);
    map_window->set_show_cursor(false);
    u6_cursor_px = u6_cast_cx << 4; // [U6 orig] 0x16A3F-0x16A52
    u6_cursor_py = u6_cast_cy << 4;
    u6_pick_dark = 0; // (15747.c 9: B6DF = 0 first)
    u6_set_pick(c.x, c.y);
    if (!u6_map_pick_rec(c.x, c.y, c.z)) { // (the model cannot say what 0x15747 names: the list stays)
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: Enchant's list Enter at 0492 1 - the cell's record not known (PB-4b-5c-5d-4c-1, recorded)\n");
      return true;
    }
    u6_ench_return(0x8E);
    return true;
  }
  if (dch > '0' && dch - '1' < size) {
    Actor *a = game->get_party()->get_actor((uint8) (dch - '1'));
    if (!a) { // (no actor for a roster slot below the size: not reached in nuvie)
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: Enchant's list digit at 0492 1 - no actor (PB-4b-5c-5d-4c-1, recorded)\n");
      return true;
    }
    u6_ench_set0492(0);
    map_window->set_show_cursor(false);
    u6_set_pick(a->get_x(), a->get_y());
    if (player->u6_aboard()) { // (0x16D42 with 2C54 == 8E50: the centre)
      uint16 ax, ay;
      map_window->u6_effect_centre(ax, ay);
      u6_set_pick(ax, ay);
    }
    u6_pick_rec = a->get_actor_num();
    u6_pick_dark = 0;
    u6_ench_return(0x8E);
    return true;
  }
  const bool bios = (sym >= 0x08 && sym <= 0x7E) || (sym >= SDLK_F1 && sym <= SDLK_F10)
                    || (sym >= SDLK_KP_DIVIDE && sym <= SDLK_KP_PERIOD) || sym == SDLK_INSERT || sym == SDLK_DELETE;
  if (!bios)
    return false;
  u6_ench_return(0);
  return true;
}

void Event::u6_ench_set0492(sint8 v) {
  u6_cast_0492 = v;
  if (magic && !magic->u6_target_given())
    u6_ench_read0492 = v; // (PB-4b-5c-5d-4d: after its own target read u6_ench_0492 reads this one)
}

/* [U6 orig] PB-4b-5c-5d-4e: TAB at 0492 2 under 04C0 0xA1 (16399.c 215-235): 0x16125(0) does nothing there (16125.c 12), 0492 1, the map
 * cursor drawn at 0493 / 0494 (0x11FB:09CE); the read goes on (then u6_ench_focus1_key) */
/* [U6 orig] PB-4b-5c-5d-4e: the Cast's end commits the panel cell (0x14306 -> 0x16125(0)) only with 0492 still 2 - when Enchant's list
 * ends (a pick or a cancel) the flag follows the list's 0492 */
void Event::u6_ench_focus_commit() {
  if (!game_type_u6() || !magic || !magic->is_waiting_for_spell())
    return;
  const int f = (u6_ench_inv || magic->u6_target_given()) ? u6_cast_0492 : u6_ench_read0492;
  if (f >= 0)
    u6_cmd_focus2 = f == 2;
}

bool Event::u6_ench_own_read() const {
  return magic && !magic->u6_target_given();
}

void Event::u6_ench_focus2_tab() {
  if (!u6_ench_own_read()) { // The supplied staff leaves 0493 / 0494 in the shared cell.
    u6_cast_cx = (sint8) u6_sdir_cx;
    u6_cast_cy = (sint8) u6_sdir_cy;
  }
  u6_ench_set0492(1);
  map_window->centerCursor();
  map_window->moveCursorRelative(u6_cast_cx - 5, u6_cast_cy - 5);
  map_window->set_show_cursor(true);
  u6_ench_cursor = true;
}

bool Event::u6_ench_switched() const {
  return u6_ench_inv && mode == CAST_MODE && game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style() && magic && magic->is_waiting_for_spell();
}

/* [U6 orig] 0x249AA: not 0x8E, or B6B3 FFFF -> "none"; else EBB6[B6B3] (a stop: the list stays) */
void Event::u6_ench_return(uint16 c) {
  if (c != 0x8E || u6_pick_rec == -1) {
    select_spell_num(-1);
    return;
  }
  const int b = u6_ench_spell((sint16) u6_pick_rec);
  if (b >= 0)
    select_spell_num((sint16) b);
}

/* [U6 orig] PB-4b-5c-5d-3c: a fresh press in Enchant's list (04BE 1, 04C0 0xA1: 0x15D54 as in the Cast's): the map by either button 0x8E with 0x15747's
 * pick; the panel 0x15C2B; the bar's left 0x81 + n, its right 2CC5 only; the rest 0x8F with B6AF = B6B1 = -1.
 * With another panel over the list (u6_ench_switched) the same read decodes that panel by 04C0 (0x15E9F-0x15EFB): a control code acts inside
 * 0x17099 and the read goes on, an inventory cell or root hit (0x1595D 0, then 0x15747) is 0x8E */
bool Event::u6_ench_mouse(uint8 own) {
  const bool list = u6_ench_read();
  if (!(list || u6_ench_switched()) || !u6_cursor_active() || !u6_held_read() || game->get_gui()->get_locked_widget()
      || !(own & ((1 << SDL_BUTTON_LEFT) | (1 << SDL_BUTTON_RIGHT))))
    return false;
  if (!u6_mouse_fresh && !(view_manager->u6_mouse_btn & ((own & (1 << SDL_BUTTON_LEFT)) ? 2 : 1)))
    return false; // (the same button again, its release lost: the widgets)
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  if (!u6_mouse_fresh)
    return true;
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  const U6MouseHit zone = u6_mouse_hit(x, y);
  u6_cursor_px = x;
  u6_cursor_py = y;
  if (zone.region == U6MouseHit::MAP) {
    const uint8 z = player->get_actor()->get_z();
    const uint16 wx = WRAPPED_COORD(map_window->get_cur_x() + (x >> 4), z), wy = WRAPPED_COORD(map_window->get_cur_y() + (y >> 4), z);
    u6_set_pick(wx, wy);
    if (u6_map_pick_rec(wx, wy, z))
      u6_ench_return(0x8E);
    else if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: a map press in Enchant's list, %d,%d unknown to the model (PB-4b-5c-5d-3c, recorded)\n", wx, wy);
  } else if (zone.region == U6MouseHit::PANEL) {
    if (list)
      view_manager->get_spell_view()->u6_press_panel(x, y);
    else {
      const uint16 code = u6_use_read_mouse_panel(x, y, false, true);
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST Enchant panel code %02X rec %d\n", (unsigned) code, (int) (sint16) u6_pick_rec);
      if (code == 0x8E)
        u6_ench_return(0x8E);
      else if (code)
        u6_cast_foreign_code(code);
    }
  } else if (zone.region == U6MouseHit::REST) {
    u6_set_pick(-1, -1);
    u6_ench_return(0x8F);
  } else if (own & (1 << SDL_BUTTON_RIGHT))
    game->get_command_bar()->select_action(zone.command);
  else
    u6_ench_return((uint16) (0x81 + zone.command));
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-9: a direction read's fresh press off the map (04BE 0). Region 3: 0x8F with B6AF = B6B1 = -1 (0x15EFD);
 * an icon by the left button 0x81 + n (0x15E46) - returned, the command not run; by the right button only ds:2CC5 (0x15E60), the read goes on. The
 * panel with the right button and a right-click command: 0xA9 (0x15E7F-0x15E98, 0x15747's picks). The map border's right strip is the panel's: else no code (the
 * party list's arrows apart).
 * The panel else, the strip too: u6_dir_mouse_panel; what it leaves of the panel goes to the widgets */
bool Event::u6_dir_mouse_off(uint8 own) {
  if (!u6_held_read() || game->get_gui()->get_locked_widget())
    return false;
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  const U6MouseHit zone = u6_mouse_hit(x, y);
  if (zone.region == U6MouseHit::MAP)
    return false;
  const bool right = (own & (1 << SDL_BUTTON_RIGHT)) != 0, panel = zone.region == U6MouseHit::PANEL;
  const bool a9 = panel && right && game->get_command_bar()->get_selected_action() != -1;
  if (panel && !a9 && !u6_dir_mouse_panel(x, y) && x >= 0xB0) // (the strip under it is MapWindow's: never passed on)
    return false;
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  if (panel && !a9)
    return true;
  if (zone.region == U6MouseHit::BAR) {
    if (right)
      game->get_command_bar()->select_action(zone.command);
    else
      u6_dir_return();
    return true;
  }
  if (!panel) {
    u6_set_pick(-1, -1);
    u6_dir_return();
    return true;
  }
  int rec = -1, px = -1, py = -1;
  if (view_manager->u6_logical_view() == (View *) view_manager->get_inventory_view() && u6_pp_obj_zone(x, y)
      && !u6_panel_obj_hit(x, y, rec, px, py) && getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST a panel press in a direction read: the cell unknown (recorded)\n");
  u6_pick_dark = 0;
  u6_pick_rec = rec;
  u6_set_pick(px, py);
  u6_raw_repeat();
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5b-10: a direction read's fresh press on the panel (04BE 0, no 0xA9): 0x15E9F by 04C0 - the list 0x1585F, the
 * stats 0x158F7, the inventory 0x1595D. 0x17099 does these codes (0x90-0x96, 0x99, 0x9A) itself, then 0x13A67 (0x17364); the read goes on. 0492 stays but for 0x91
 * (0x17134: 0). The combat icon steps the mode in the decoder, code 0. No code in the inventory above its buttons: 0x15747's miss (0x15B3C: not for
 * Move, not for x F0-F7). PB-4b-5c-5b-11: the owner icon 0x9F (0x15AFC: Move too); a cell or a doll slot, not for Move: 0x15747's pick, then as Enter
 * there (u6_dir_cell_do). 5b-12: Move with 0492 2: u6_mdir_panel_code. false, the widgets: a cell nuvie cannot say, another panel, the inventory cursor in a Use read (recorded). Move reads B6B3 again after its direction (0x3168F-0x318AF): the B6B3 written here is moved there - not modelled, push_obj is */
bool Event::u6_dir_mouse_panel(sint16 x, sint16 y) {
  View *v = view_manager->u6_logical_view();
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  PartyView *pv = view_manager->get_party_view();
  const bool inv = v == (View *) iv, list = v == (View *) pv;
  if (!iv || !av || !pv || (!inv && !list && v != (View *) av) || game->user_paused() || view_manager->gumps_are_active())
    return false;
  const bool eye = map_window->u6_wizard_eye_active(), move = !eye && last_mode == PUSH_MODE; // (PB-4b-5c-5b-17: Wizard Eye's read, 0492 0)
  const bool spell = u6_sdir_inv_active(), spell2 = spell && (u6_spell_dir_inv || u6_spell_dir_retained);
  const bool mdir2 = move && u6_mdir == 2;
  if (!eye && !spell2 && !mdir2 && input.select_from_inventory)
    return false;
  const bool mapf = map_window->get_show_cursor(), no_cursor = u6_prompt_no_cursor;
  const bool zone = inv && u6_pp_obj_zone(x, y), icon = zone && x >= 0xF8 && y < 0x20;
  if (zone && !icon) {
    if (move) // (0x15B31: 04C2 0x87)
      return true;
    int rec, px, py;
    if (!u6_panel_obj_hit(x, y, rec, px, py)) {
      if (getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST a panel press in a direction read: the cell unknown (recorded)\n");
      return false;
    }
    u6_pick_dark = 0;
    u6_pick_rec = rec;
    u6_set_pick(px, py);
    if (rec < 0)
      return true;
    const char *stop = u6_dir_cell_do(x < 0xF8, rec);
    if (stop && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: a direction read - a press on %s, recorded)\n", stop);
    if (u6_dir_read()) {
      u6_prompt_no_cursor = no_cursor;
      if (mapf)
        map_window->set_show_cursor(true);
    }
    return true;
  }
  const bool up = icon && iv->get_inventory_widget()->get_container();
  int code = 0;
  if (icon)
    code = 0x9F;
  else if (list) {
    const U6PartyHit hit = u6_panel_mouse_list(x, y, pv->u6_row_offset(), game->get_party()->get_party_size());
    if (hit.write_row)
      u6_pick_rec = hit.row;
    code = hit.code;
  } else {
    const int b = u6_panel_mouse_button(x, y, inv ? iv : NULL);
    if (b == 4)
      iv->simulate_CB_callback(); // (04B3 0: nothing)
    else if (b >= 0)
      code = b == 5 ? 0x95 : b == 6 ? 0x96 : u6_spell_panel_action(-1, -1, b);
    else if (inv && y < 0x58 && (x < 0xF0 || x > 0xF7) && !move) {
      u6_pick_dark = 0;
      u6_pick_rec = -1;
      u6_set_pick(-1, -1);
    }
    if (code == 0x90 || code == 0x92)
      u6_pick_rec = -1;
  }
  int c, r;
  iv->u6_cursor_0499(c, r);
  if (code && mdir2)
    u6_mdir_panel_code(code);
  else if (code && eye) {
    u6_eye_panel((uint16) code);
    return true;
  } else if (code)
    u6_raw_panel((uint16) code);
  if (code && !mdir2)
    u6_dir_panel_tail(code, c, icon, up, mapf, no_cursor, spell2);
  return true;
}

/* [U6 orig] a direction read's panel code (0x90..0x9A, 0x9F), pressed or typed, after u6_raw_panel: the read goes on with its cursor and
 * focus. c: the shared column 0499 before the code; mapf: 0492 1; spell2: a spell's read with 0492 2 */
void Event::u6_dir_panel_tail(int code, int c, bool icon, bool up, bool mapf, bool no_cursor, bool spell2) {
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  PartyView *pv = view_manager->get_party_view();
  u6_prompt_no_cursor = no_cursor; // (u6_raw_party_view's: 0492 0 is the read's own state here)
  if (code == 0x95 || code == 0x96) {
    if (u6_focus2())
      u6_panel_pixel(); // (0x17200: 0x16125(1))
    u6_handled_panel_refresh(NULL);
  }
  if (spell2 && code != 0x91) {
    if (code == 0x90 && view_manager->get_current_view() == (View *) av) {
      u6_spell_dir_hidden = false;
      u6_spell_dir_retained = true;
      u6_sdir_stats_cursor(c, true);
    } else if (code == 0x92 && view_manager->get_current_view() == (View *) iv)
      u6_sdir_inv_open(false);
    else if (icon && up)
      u6_panel_pixel(); // (0x17200)
    else if (icon && view_manager->get_current_view() == (View *) pv) { // (0x171B7: 0492 2 kept, as u6_sdir_inv_enter)
      u6_spell_dir_hidden = false;
      u6_spell_dir_retained = true;
    }
  } else if (code != 0x91) {
    if (mapf)
      map_window->set_show_cursor(true);
  } else if (u6_sdir_inv_active())
    u6_sdir_map_focus(false);
  else if (u6_mdir > 0)
    u6_mdir = 0;
}

/* [U6 orig] a direction read that gets another code than 0x80: "nowhere." - Move's To (0x31659), Wind Change (0x25437), Telekinesis (0x2403B, no period), the pick / shovel
 * and the telescope (0x34656, 0x35127). As u6_raw_repeat, without the latch */
void Event::u6_dir_return() {
  if (last_mode == PUSH_MODE && (push_obj || push_actor)) {
    u6_mdir_nowhere(false);
    return;
  }
  if ((last_mode == CAST_MODE || last_mode == SPELL_MODE) && magic && magic->is_waiting_for_direction()) {
    u6_spell_dir_return();
    return;
  }
  const bool inv = input.select_from_inventory;
  cancelAction();
  if (inv)
    u6_release_inv_focus();
}

// [U6 orig] a press's 0x8F in the command loop: 0x14395-0x143C6, Pass and ds:0492 = 0
void Event::u6_press_pass() {
  if (u6_idle_party())
    u6_focus_clear();
  else if (mode == EQUIP_MODE)
    cancelAction(); // (ends the focus only)
  if (mode == MOVE_MODE)
    cancelAction();
}

// [U6 orig] 0x1641C, 0x15E2D-0x15EFD: held polls move pixels only. No stationary or post-spell polls here.
bool Event::u6_tk_mouse(uint8 own) {
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  View *panel = view_manager->u6_logical_view();
  const U6MouseHit zone = u6_mouse_hit(x, y);
  const bool bar = zone.region == U6MouseHit::BAR, side = zone.region == U6MouseHit::PANEL;
  const bool held = !u6_mouse_fresh && view_manager->u6_mouse_btn;
  const bool press = own && (zone.region != U6MouseHit::MAP || held);
  if ((!press && !held) || u6_tk_focus > 2 || !u6_tk_panel_ready())
    return false;
  InventoryView *iv = view_manager->get_inventory_view();
  const bool inv = panel == iv, object = side && inv && u6_pp_obj_zone(x, y);
  PartyView *pv = view_manager->get_party_view();
  int member = panel->get_party_member_num();
  U6PartyHit hit = {};
  int code = 0;
  if (u6_mouse_fresh && side && panel == pv) {
    hit = u6_panel_mouse_list(x, y, pv->u6_row_offset(), game->get_party()->get_party_size());
    code = hit.code;
  } else if (u6_mouse_fresh && side && !object) {
    const int button = u6_panel_mouse_button(x, y, inv ? iv : NULL);
    if (button >= 0) {
      code = button == 5 ? 0x95 : button == 6 ? 0x96 : u6_spell_panel_action(-1, -1, button);
      if (!code)
        return false;
    }
  }
  // [U6 orig] 0x15E75 -> 0x1595D / 0x158F7 / 0x15747 and the held poll 0x1641C have no 04B3 guard (0x15971 tests only 04B3 != 0, no
  // roster bound): an out-of-party panel (0x17142) takes presses as in party, on the caches of the root drawn (the icon:
  // u6_oob_combat_icon). Fresh bar / outside presses: not yet.
  const bool oob = view_manager->u6_oob >= 0 && panel != pv && (side || !u6_mouse_fresh);
  if (u6_prompt_no_cursor != (u6_tk_focus == 0) || map_window->get_show_cursor() != (u6_tk_focus == 1)
      || input.select_from_inventory != (u6_tk_focus == 2 && inv) || (inv && iv->u6_oob_shown() != oob)
      || !u6_tk_member_ready(code, member, oob && u6_tk_oob_code(code)))
    return false;
  if (inv) {
    InventoryWidget *w = iv->get_inventory_widget();
    if (u6_inv_root < 0
        || (w->get_container() ? U6ObjListBridge::get()->obj_record(w->get_container()) != u6_inv_root
                               : !w->get_actor() || (!oob && w->get_actor() != game->get_party()->get_actor(member))
                                 || w->get_actor()->get_actor_num() != u6_inv_root))
      return false;
  }

  int rec, px, py;
  uint16 level;
  if (u6_mouse_fresh && object && (!u6_panel_obj_hit(x, y, rec, px, py)
      || (py != -1 && !u6_spell_location_ready(rec, px, py, false, level))))
    return false;
  const bool left = view_manager->u6_mouse_btn & 1;
  const bool square = u6_pick_x != -1 && u6_pick_y != -1;
  if (u6_mouse_fresh && bar && ((!left && !game->get_command_bar())
      || (left && square && !u6_spell_location_ready(u6_pick_rec, u6_pick_x, u6_pick_y, true, level))))
    return false;
  if (press) {
    u6_pp_mouse_own |= own;
    u6_pp_mouse_claimed = true;
  }
  if (!view_manager->u6_mouse_btn)
    return press;
  if (u6_mouse_fresh)
    u6_tk_opening = false;
  u6_cursor_px = x;
  u6_cursor_py = y;
  if (!u6_mouse_fresh)
    return press;
  if (zone.region == U6MouseHit::REST) {
    // [U6 orig] 0x15EFD-0x15F10: 0x8F keeps B6B3 and B6DF.
    u6_pick_y = -1;
    u6_pick_x = -1;
    u6_spell_dir_return();
    return true;
  }
  if (bar) {
    // [U6 orig] 0x15E3C-0x15E72: left returns with the old pick (0x23EB7), right only selects.
    if (!left)
      game->get_command_bar()->select_action(zone.command);
    else if (square)
      u6_spell_location_resume(u6_pick_rec, u6_pick_x, u6_pick_y, level, u6_tk_focus);
    else
      u6_spell_dir_return();
    return true;
  }
  if (panel == pv) {
    if (hit.write_row)
      u6_pick_rec = hit.row;
    if (code)
      u6_raw_panel(code, &member); // [U6 orig] 0x17142: a negative row keeps 04B3.
    return true;
  }
  if (!object) {
    u6_tk_member_action(code, member, SDLK_UNKNOWN, inv);
    return true;
  }

  // [U6 orig] 0x15747 -> 0x1E4B7 then 0x1E55E. Keep 0492 and the old cell for 0x162A4.
  u6_pick_dark = 0;
  u6_set_pick(-1, -1);
  if (x >= 0xF8 && y >= 0x20) {
    u6_pick_rec = rec;
    u6_pick_x = px;
  } else {
    if (x < 0xF8)
      u6_pick_rec = -1;
    u6_pick_x = px;
    if (py != -1)
      u6_pick_y = py;
    u6_pick_rec = rec;
  }
  if (py == -1)
    u6_spell_dir_return();
  else
    u6_spell_location_resume(rec, px, py, level, u6_tk_focus);
  return true;
}

// [U6 orig] 0x16A75-0x16AB3: 0x16125(2), then 0x1595D / 0x158F7. Only zero takes 0x15747.
bool Event::u6_tk_panel_enter(View *panel, SDL_Keycode sym) {
  InventoryView *iv = view_manager->get_inventory_view();
  int area, loc, row, c, r;
  iv->u6_cursor_cell(area, loc, row);
  iv->u6_cursor_0499(c, r);
  if (area == 3 || panel != iv) {
    if (area != 3 || r != 3 || c < 0 || c > 4 || (panel != iv && (c > 3 || view_manager->get_actor_view()->u6_cursor_button() != c))
        || u6_tk_focus != 2 || u6_prompt_no_cursor || map_window->get_show_cursor() || input.select_from_inventory != (panel == iv)
        || u6_key_has_high_text())
      return false;
    return u6_tk_member_key(u6_spell_panel_action(-1, -1, c), sym, c);
  }
  int x, y, rec, px, py;
  if (area == 1) {
    InventoryWidget *w = iv->get_inventory_widget();
    if (!w || !iv->get_show_cursor() || !input.select_from_inventory || r >= 0
        || !u6_panel_obj_hit(0x110, 0x10, rec, px, py))
      return false;
    if (w->get_container() ? U6ObjListBridge::get()->obj_record(w->get_container()) != rec
                           : !w->get_actor() || w->get_actor()->get_actor_num() != rec)
      return false;
    return u6_spell_location_end(rec, px, py);
  }
  if (area == 0 && c >= 3 && c <= 6 && r >= 0 && r <= 2) {
    x = 0xC8 + 0x10 * c;
    y = 0x20 + 0x10 * r;
  } else if (area == 2 && iv->get_doll_widget()) {
    DollWidget *doll = iv->get_doll_widget();
    const SDL_Rect *hit = doll->get_item_hit_rect(loc);
    if (!hit)
      return false;
    x = doll->area.x - game->get_game_x_offset() + hit->x;
    y = doll->area.y - game->get_game_y_offset() + hit->y;
  } else
    return false;
  if (!u6_panel_obj_hit(x, y, rec, px, py) || py != -1)
    return false;

  u6_tk_opening = false;
  u6_cast_panel_cursor(iv, false); // 0x16125(2)
  u6_cursor_px = x;
  u6_cursor_py = y;
  u6_pick_dark = 0;
  u6_set_pick(-1, -1);
  u6_pick_rec = area == 0 ? rec : -1; // 0x1E4B7 misses before 0x1E55E
  u6_pick_x = px;
  if (area == 2)
    u6_pick_rec = rec;
  u6_spell_dir_return(); // 0x23EB7: missing B6B1, resume with nil
  return true;
}

// [U6 orig] 4b-3p: 0x17109 returns 2CC5 without a pick. The latch 0578, left unless 2CC5 is 0x82 / 0x89 / 0xAA, is the 0x8E of the
// next 0x17099: the direction read when the spell gets there (doAction: never opened), else the command loop's "what?" (u6_command_checkpoint).
bool Event::u6_tk_raw_repeat() {
  CommandBar *cb = game->get_command_bar();
  const sint8 pa = cb ? cb->get_selected_action() : -1;
  const int c = pa < 0 ? 0xFF : 0x81 + pa;
  u6_latch_pending = c != 0x82 && c != 0x89 && c != 0xAA; // (first: the script can reach its direction read in this resume)
  if (u6_tk_return(-1))
    return true;
  u6_latch_pending = false;
  return false;
}

// [U6 orig] 0x16AB6: typed 0x80 uses B6D9. Only the scans at 0x164EC-0x16558 write it.
bool Event::u6_tk_raw_direction() {
  View *panel = view_manager->u6_logical_view();
  if (!u6_tk_focus || (u6_tk_focus == 2 && panel == view_manager->get_party_view()))
    return u6_tk_return(-1);
  if (!u6_cell_known || u6_0497 != 1 || u6_b6d9 < 0 || u6_b6d9 > 7)
    return false;
  sint16 dx, dy;
  u6_dir_step(u6_b6d9, dx, dy);
  if (u6_tk_focus == 1) {
    return move(dx, dy);
  }

  InventoryView *iv = view_manager->get_inventory_view();
  const int member = panel->get_party_member_num();
  // 0x16AB6 tests no 04B3: an out-of-party panel (0x17142) moves as in party, on the caches of the root drawn.
  const bool oob = view_manager->u6_oob >= 0;
  if (!u6_tk_member_ready(0, member, oob) || (panel == iv && iv->u6_oob_shown() != oob))
    return false;
  int c, r;
  iv->u6_cursor_0499(c, r);
  if (panel == iv) {
    InventoryWidget *w = iv->get_inventory_widget();
    int area, x, y;
    iv->u6_cursor_cell(area, x, y);
    if (iv->is_picking_pocket() || u6_inv_root < 0 || c < 0 || c > 6 || r < -1 || r > 3 || (r == 3 && c > 4)
        || (w->get_container() ? U6ObjListBridge::get()->obj_record(w->get_container()) != u6_inv_root
                               : !w->get_actor() || (!oob && w->get_actor() != game->get_party()->get_actor(member))
                                 || w->get_actor()->get_actor_num() != u6_inv_root)
        || (area == 0 && view_manager->u6_cache_cell(y * 4 + x) < 0)
        || (area == 2 && (x < 0 || x > 7 || !iv->get_doll_widget() || !view_manager->u6_cache_slots_known())))
      return false;
  } else if (r != 3 || c < 0 || c > 3 || c != view_manager->get_actor_view()->u6_cursor_button())
    return false;
  u6_tk_panel_move(panel, dx, dy, -1);
  return true;
}

void Event::u6_tk_panel_move(View *panel, int dx, int dy, int dir) {
  InventoryView *iv = view_manager->get_inventory_view();
  if (panel == iv) {
    int x, y;
    iv->u6_cursor_0499(x, y);
    const int row = y;
    const InventoryView::U6CursorStep step = iv->u6_cursor_step(x, y, dx, dy);
    if (dir >= 0)
      u6_b6d9 = dir; // [U6 orig] 0x16BFD: even on an ignored key
    if (step == InventoryView::U6_PAGE_UP || step == InventoryView::U6_PAGE_DOWN) {
      iv->u6_cursor_set_0499(x, row); // [U6 orig] 0x16C22 / 0x16C3D: keep 049A, no erase
      u6_raw_page(step == InventoryView::U6_PAGE_DOWN);
      u6_cast_panel_cursor(iv); // 0x17200 before 0x17364
      u6_handled_panel_refresh(iv);
    } else if (step == InventoryView::U6_MOVE) {
      u6_tk_panel_erase(iv); // [U6 orig] 0x16BB9, 0x16CA2: erase once, then draw
      iv->u6_cursor_set_0499(x, y);
      u6_cast_panel_cursor(iv);
    }
  } else {
    if (dir >= 0)
      u6_b6d9 = dir;
    const int c = view_manager->get_actor_view()->u6_cursor_button() + dx;
    u6_tk_panel_erase(panel); // [U6 orig] 0x16CF5: even on a vertical or blocked move
    u6_sdir_stats_cursor(c, true);
    view_manager->u6_spell_cursor_low = false; // 0x16125(1)
  }
  u6_tk_opening = false;
}

// [U6 orig] 0x23EB2: leave a map press to 0x15E2D. Take panel keys before the widgets.
bool Event::u6_tk_panel_input(const SDL_Event *event) {
  if (event->type == SDL_MOUSEBUTTONDOWN) {
    const int x = event->button.x - game->get_game_x_offset(), y = event->button.y - game->get_game_y_offset();
    if ((event->button.button == SDL_BUTTON_LEFT || event->button.button == SDL_BUTTON_RIGHT)
        && x >= 8 && x <= 0xA7 && y >= 8 && y <= 0xA7)
      return false;
  } else if (event->type != SDL_KEYDOWN)
    return false;
  else if ((u6_alt_number_key(event->key.keysym) || u6_key_has_high_text()) && u6_tk_alt_ready())
    return false; // 0x39C2C: let the GUI decoder finish the character
  else if (u6_tk_target_key(event))
    return true;
  else if (u6_modifier_only(event->key.keysym.sym))
    return false;
  else if (!(event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) && u6_tk_panel_ready() && u6_cell_known && u6_0497 == 1) {
    const SDL_Keysym key = event->key.keysym;
    ActorView *av = view_manager->get_actor_view();
    InventoryView *iv = view_manager->get_inventory_view();
    View *panel = view_manager->u6_logical_view();
    if ((panel == iv || panel == av) && (key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER) && u6_tk_panel_enter(panel, key.sym))
      return true;
    int dx, dy;
    const int dir = u6_spell_dir_key(key.sym, dx, dy);
    if (dir >= 0 && (panel == iv || panel == av)) {
      u6_tk_panel_move(panel, dx, dy, dir);
      return true;
    }
    const ActionKeyType kt = keybinder->GetActionKeyType(keybinder->get_ActionType(key));
    const bool tab = kt == TOGGLE_CURSOR_KEY;
    if (tab || kt == CANCEL_ACTION_KEY || key.sym == SDLK_ESCAPE || key.sym == SDLK_SPACE) {
      u6_tk_panel_erase(panel);
      u6_tk_opening = false;
      u6_tk_focus = tab ? 1 : 0; // [U6 orig] 0x169C7 / 0x169EB keep 0493..0495 and 0497
      if (tab) {
        u6_release_inv_focus();
        u6_place_cell();
        map_window->set_show_cursor(true);
      } else {
        u6_prompt_hide_cursor();
        u6_spell_hidden = true;
      }
      return true;
    }
  }

  u6_tk_panel_fallback();
  return false;
}

void Event::u6_tk_panel_fallback() {
  u6_tk_reset(); // (4b-3q3: the opening's cursor pixel stays, as the original's)
  map_window->centerCursor();
  map_window->set_show_cursor(true);
  if (getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST stop: Telekinesis panel target input (PB-4b-5c-3b-2c-4b-1, recorded)\n");
}

// [U6 orig] 0x25C17 restores EBAB once. 0x24031 keeps the panel and the map press's pixels and pick.
bool Event::u6_cast_panel_start(U6PanelRead read) {
  InventoryView *iv = view_manager->get_inventory_view();
  View *panel = view_manager->u6_logical_view();
  if (u6_0497 != 1 || !u6_cell_known || !iv || !panel || view_manager->get_current_view() != panel
      || (panel != iv && panel != view_manager->get_actor_view() && panel != view_manager->get_party_view())
      || (read != U6_TK_DIR && view_manager->u6_cast_ebab != panel))
    return false;

  map_window->set_show_use_cursor(false);
  map_window->set_show_cursor(false);
  if (read == U6_TK_TARGET) {
    u6_tk_opening = true;
    if (panel == iv) {
      iv->set_show_cursor(true);
      iv->grab_focus();
      input.select_from_inventory = true;
    } else if (panel == view_manager->get_party_view()) {
      // [U6 orig] 0x16125 skips party. Keep the row press (0x16416), without held polls.
      u6_cursor_px = view_manager->u6_mouse_x;
      u6_cursor_py = view_manager->u6_mouse_y;
    }
  } else if (panel == iv)
    u6_sdir_inv_open(false);
  else {
    u6_spell_dir_hidden = u6_spell_dir_focus = u6_spell_dir_inv = false;
    u6_spell_dir_retained = true;
    u6_release_inv_focus();
  }
  if (read == U6_TK_DIR) {
    u6_tk_dir_rec = u6_pick_rec;
    if (panel == view_manager->get_actor_view())
      view_manager->get_actor_view()->set_show_cursor(true);
  } else
    u6_cast_panel_cursor(panel);
  return true;
}

// [U6 orig] 0x13ADB -> 0x16125(1): restore-time cursor pixels, no pick.
void Event::u6_cast_panel_cursor(View *panel, bool draw) {
  int c, r;
  if (draw)
    view_manager->u6_spell_cursor_low = false; // [U6 orig] 4b-3o2: 0x16D over whatever the panel shows, the spell page too
  view_manager->get_inventory_view()->u6_cursor_0499(c, r);
  if (panel == view_manager->get_party_view())
    return;
  if (panel == view_manager->get_actor_view())
    return u6_sdir_stats_cursor(c, true);
  u6_panel_cell_pixel(c, r);
}

/* [U6 orig] 16125.c 34-56: the pixel of the cell 0499 / 049A = c / r; 84-87 (Enter) the table ds:054B / 0559, whose y differs
 * in the doll's columns only */
void Event::u6_panel_cell_pixel(int c, int r, bool enter) {
  static const uint8 doll_y[3][3] = { { 0x18, 0x10, 0x18 }, { 0x28, 0x28, 0x28 }, { 0x38, 0x40, 0x38 } };
  if (r < 0) {
    u6_cursor_px = 0x110;
    u6_cursor_py = 0x10;
  } else if (r >= 3) {
    u6_panel_button_pixels(c);
  } else if (c < 3) {
    u6_cursor_px = 0xB0 + 0x18 * c;
    u6_cursor_py = enter ? doll_y[r][c] : 0x18 + 0x14 * r;
  } else {
    u6_cursor_px = 0xC8 + 0x10 * c;
    u6_cursor_py = 0x20 + 0x10 * r;
  }
}

/* [U6 orig] plan 109 §513 4b-3q3: 0x16125's write; the caller knows that 0492 is 2. By 04C0: the party list and others none */
void Event::u6_panel_pixel(bool enter) {
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  View *lv = view_manager->u6_logical_view();
  if (!u6_cursor_active() || u6_release_acts || !iv || !lv || (mode == EQUIP_MODE && cursor_mode)) // (0492 1: F1 shows nuvie's cursor)
    return;
  int c, r;
  iv->u6_cursor_0499(c, r);
  if (lv == (View *) av) {
    if (av->get_show_cursor())
      c = av->u6_cursor_button();
    u6_panel_cell_pixel(c < 0 ? 0 : (c > 3 ? 3 : c), 3);
  } else if (lv == (View *) iv)
    u6_panel_cell_pixel(c, r, enter);
}

/* [U6 orig] plan 113s S3c-3a: 0x12ABE-0x12AD4 - with ds:04BE and ds:0497 0 a frame 0x1297E(1) erases the panel's cursor. 04BE is 1 from the
 * command's start (0x1421B) to its end (0x142CA, 0x142FD); 0 in the idle read, a direction prompt, Wizard Eye (0x24B0F); 1 in Telekinesis' choice of the lever (0x23EAC, u6_tk_focus) */
bool Event::u6_focus2_frame() {
  return game_type_u6() && u6_0497 == 0 && u6_tk_focus < 0 && (mode == EQUIP_MODE || u6_dir_read() || map_window->u6_wizard_eye_active()) && u6_focus2();
}

bool Event::u6_focus2() {
  if (!game_type_u6())
    return false;
  if (map_window->u6_wizard_eye_active())
    return u6_eye_focus == 2;
  if (u6_tk_focus >= 0)
    return u6_tk_focus == 2;
  if (mode == LOOK_MODE && looking_at_spellbook && u6_look_panel_shown())
    return u6_look_list_0492 == 2;
  if (mode == KEYINPUT_MODE || mode == CAST_MODE) // (the Cast's list and its EBAB refresh, 259E6.c 82-84)
    return u6_cast_0492 == 2;
  if (mode == INPUT_MODE && (u6_mdir == 2 || u6_spell_dir_retained)) // (PB-4b-5c-5b-12: the stats / the list in a direction read)
    return true;
  return (mode == EQUIP_MODE || mode == INPUT_MODE || mode == ATTACK_MODE) && !cursor_mode && input.select_from_inventory;
}

/* [U6 orig] PB-4b-5c-3b-2a: the inventory focus (0492 2, 04C0 0x92) in a spell's direction read (04BE 0). Opened by TAB from
 * 0492 0 with the inventory panel (16399.c 91-93: 0x16125(1); 0497 1 at 102 - the caller) or from the map focus (216-229: with
 * 04C0 != 0x92 04B3 = 2C54 (aboard 0), 04C0 = 0x92, 033A, 0x13A67; then 0x16125(1); 0497 untouched). The cursor at 0499 / 049A
 * (the inventory cursor's cell as it was; the pixels B6A3 / B6A5 of 0x16125(1) and of each move not modelled - recorded). Its keys (u6_sdir_inv_key; the directions in InventoryView::KeyDown - 292-342 with
 * B6D9, u6_cursor_move): Enter (255-266: 0x16125(2), 0x1595D with 04BE 0 and 04C2 0x82) - u6_sdir_inv_enter; TAB
 * (230-233) -> 0x16125(0), 0492 1 - the map cursor at 0493 / 0494; space / ESC (377-381) -> 0x16125(0), 0492 0, the read goes
 * on; 'C' is Enter only with 0492 1 (108-117), a digit picks only with 0492 1 (357-358) - here returned keys; the panel keys of
 * 0x92 (27A9) - PB-4b-5c-3c; any other key returned, 0492 2 kept to the Cast's end: 0x16125(0) there (u6_cmd_focus2 taken by
 * endAction, u6_cmd_complete). nuvie's direct SPELL_MODE route has no such end: a traced stop (recorded) */
void Event::u6_sdir_inv_open(bool from_map) {
  u6_spell_inv_open(from_map, false);
}

// [U6 orig] 0x16986: 04B3 = slot, 04C0 = 0x92, 033A, 0x13A67
void Event::u6_open_inv_panel(InventoryView *iv, int slot) {
  iv->u6_set_solo_clamp_off(true);
  iv->set_party_member((uint8) (slot < 0 ? 0 : slot));
  iv->u6_set_solo_clamp_off(false);
  view_manager->u6_set_logical((View *) iv);
  view_manager->u6_set_033a();
  view_manager->u6_panel_refresh();
}

// [U6 orig] 0x16986 / 0x16DA6: only a change of panel refreshes the inventory.
void Event::u6_spell_inv_open(bool from_map, bool tk_target) {
  InventoryView *iv = view_manager->get_inventory_view();
  if (!iv)
    return;
  if (from_map && view_manager->u6_logical_view() != (View *) iv) {
    Actor *pa = player->get_actor();
    u6_open_inv_panel(iv, player->u6_aboard() || !pa ? 0 : (tk_target ? player->u6_selected_slot() : game->get_party()->get_member_num(pa)));
  }
  map_window->set_show_cursor(false);
  if (tk_target) {
    u6_tk_focus = 2;
    u6_tk_opening = false;
    u6_cast_panel_cursor(iv);
  } else {
    u6_spell_dir_hidden = false;
    u6_spell_dir_focus = false;
    u6_spell_dir_retained = false;
    u6_spell_dir_inv = true;
  }
  iv->set_show_cursor(true);
  iv->grab_focus();
  input.select_from_inventory = true;
  if (!tk_target)
    u6_panel_pixel(); // 0x16125(1) (Telekinesis: above)
}

bool Event::u6_sdir_inv_active() {
  return game_type_u6() && mode == INPUT_MODE && (last_mode == CAST_MODE || last_mode == SPELL_MODE) && magic
         && magic->is_waiting_for_direction();
}

/* PB-4b-5c-3b-2a: the inventory focus lost with no original key behind it: nuvie's own view change (Ctrl-1.. show_stats: no DOS
 * key) or the read gone without its endAction. No commit (no 0x16125(0)); a read still open goes on with no cursor (0492 0) */
void Event::u6_sdir_inv_left(bool read_open) {
  if (!u6_spell_dir_inv && !u6_spell_dir_retained)
    return;
  u6_spell_dir_inv = false;
  u6_spell_dir_retained = false;
  u6_spell_dir_hidden = read_open;
  view_manager->get_inventory_view()->set_show_cursor(false);
  u6_release_inv_focus();
}

/* [U6 orig] PB-4b-5c-3b-2b: Enter in that focus (16399.c 255-265: 0x16125(2), no commit - its B6A3 / B6A5
 * modelled for the stats icon and the actor root's top icon; 0x1595D with 04BE 0). Its codes are
 * done in place by 0x17099, then 0x1735E -> 0x13A67 and the read goes on - no code reaches the spell. The command icons: 0xB0 ->
 * 0x9A (0x1715C), 0xE0 -> 0x99 (0x17178): the member before / after, B6B3 = FFFF, nothing at the ends; 0xC0 -> 0x91 (0x17134):
 * 0492 = 0, the party panel; the combat icon 0xF0 (0x159A4-0x15A31): the member's mode (in combat the
 * worktype of an uncharmed member other than 2C54's too: View::u6_combat_button), 04B3 0 nothing - 0 returned, and with
 * 04BE 0 no 0x15747 after it (the Cast list's, u6_cast_inv_enter, has one); the top icon over a container root -> 0x9F (0x171CB: up).
 * A cell: u6_sdir_inv_cell. The stats icon 0xD0: B6B3 = FFFF, 0x90, 0492 2 kept (0x1713C).
 * The 0x13A67 after each code takes the model's 033A too (u6_raw_panel): a trap / torch record deleted in the shown inventory (1AC65.c), a torch made there (1A968.c) - the member's inventory
 * drawn again from the root (0x1E2B5). The Cast leaves it set too, by every reagent spent from the shown inventory (0x217AF -> 1B8B8.c, after
 * 259E6.c's 0x13A67 before the spell; U6ObjListBridge::cast_reagent) */
void Event::u6_sdir_inv_enter() {
  InventoryView *iv = view_manager->get_inventory_view();
  if (!iv)
    return;
  int area, x, y;
  iv->u6_cursor_cell(area, x, y);
  InventoryWidget *w = iv->get_inventory_widget();
  const char *stop = NULL;
  u6_panel_pixel(true); // [U6 orig] 0x16A7A: 0x16125(2), whatever 04BE is (4b-3q4a)
  if (area == 3) { // INVAREA_COMMAND
    if (x == 0 || x == 3)
      u6_raw_panel(x == 0 ? 0x9A : 0x99);
    else if (x == 1) {
      u6_raw_panel(0x91); // (the inventory left: u6_sdir_inv_left - the read goes on with no cursor)
      u6_prompt_no_cursor = false; // (u6_prompt_hide_cursor's: this read's 0492 0 is u6_spell_dir_hidden; left set, endAction would
                                   // drop a later inventory focus's common-end commit)
    } else if (x == 4)
      iv->simulate_CB_callback();
    else if (x == 2) {
      u6_pick_rec = -1;
      u6_raw_panel(0x90);
      if (view_manager->get_current_view() == view_manager->get_actor_view()) {
        // ViewManager released the inventory focus. 0x13A67 draws the stats cursor at the same button.
        u6_spell_dir_hidden = false;
        u6_spell_dir_retained = true;
        u6_sdir_stats_cursor(x, true);
      }
    }
  } else if (area == 1) { // INVAREA_TOP
    if (w) {
      // [U6 orig] PB-4b-5c-3b-2b-3a: 0x16125(2) at 049A -1, then 0x9F on an actor
      // (0x171AF -> 0x171B7) skips 0x17134's focus clear. The view change releases GUI focus.
      const bool actor_root = !w->get_container();
      u6_raw_panel(0x9F);
      if (actor_root && view_manager->get_current_view() == view_manager->get_party_view()) {
        u6_spell_dir_hidden = false;
        u6_spell_dir_retained = true;
      }
    }
  } else
    stop = u6_sdir_inv_cell(area == 2, x, y);
  if (stop && getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST stop: a spell's direction read - the inventory focus's Enter on %s, recorded)\n", stop);
}

/* [U6 orig] PB-4b-5c-3b-2b-2: that Enter on a grid cell (x, y) or a doll location x - 0x1595D (0x15B27-0x15C23; 04BE 0, 04C2 0x82) takes
 * 0x15747: B6DF = 0, B6AF / B6B1 = FFFF, then 0x1E4B7 (the grid: B6B3 = E70F[cell], 0 -> FFFF, B6AF = cell + 1) or 0x1E55E (the doll:
 * B6B3 = E6E4[slot], 0 / 1 -> FFFF, B6AF = the slot) - the caches, not the live lists (they differ after a used-up reagent). B6B3 FFFF:
 * 0, nothing more. The doll: 0xA8, Unready. The grid: a type not in ds:1C00 (0x2F712), or the spellbook 0x39: 0xA7, Ready; the chest
 * 0x62 with frame & 2: "It's locked.\n" (ds:05A8), "\n<leader>:\n>" (ds:05B6), 0x1753A(FFFF), 0; with frame 1 and a trap (a child 0x151, quality 0x16):
 * 0x31F33, ds:05B6, then as every container 0xA0: E709 = it (0x171DE). The trap's deletion under the shown member sets 033A, so
 * the 0x13A67 after that 0xA0 goes back to the member's root at once. Returns the traced stop's text, else NULL */
const char *Event::u6_sdir_inv_cell(bool doll, int x, int y) {
  static const int orig_slot[8] = {0, 1, 4, 2, 5, 3, 6, 7}; // (nuvie location -> the original slot, as u6_panel_cursor_values)
  U6ObjListBridge *b = U6ObjListBridge::get();
  int rec = -1, px = -1, py = -1;
  bool known = b->active() && (doll ? x >= 0 && x <= 7 && view_manager->u6_cache_slots_known() : view_manager->u6_cache_cell(y * 4 + x) >= 0);
  if (known) {
    px = doll ? orig_slot[x] : y * 4 + x + 1;
    rec = doll ? view_manager->u6_cache_slot(px) : view_manager->u6_cache_cell(px - 1);
    if (rec == 0 || (doll && rec == 1))
      rec = -1;
  } else if (!u6_panel_cursor_values(rec, px, py))  // (a cache nuvie cannot say: the live grid cell; the doll's slot
    return "a cell without the model (PB-4b-5c-3b-2b-2";       // as last filled, as the idle Enter - ViewManager::u6_doll_pick)
  u6_pick_dark = 0;
  u6_pick_rec = rec;
  u6_pick_x = px;
  u6_pick_y = py;
  return rec < 0 ? NULL : u6_dir_cell_do(doll, rec);
}

/* [U6 orig] PB-4b-5c-3b-2b-2, 5b-11: 0x15B43-0x15C23 with B6B3 = rec and the code's 0x17099, for Enter and for a press. With 0492 2 0x17200's 0x16125(1)
 * gives the pixel of the cursor's cell (here after u6_raw_panel's 0x13A67, which does not move that cell; a grid cell's two pixels are the same for Enter) */
const char *Event::u6_dir_cell_do(bool doll, int rec) {
  U6ObjListBridge *b = U6ObjListBridge::get();
  const bool spell = u6_sdir_inv_active(), focus = u6_spell_dir_inv;
  Obj *o = b->record_obj(rec);
  if (!o) { // (a freed record still in the cache: the original goes on with it - the grid's type 0: Ready, the doll's: Unready)
    if (u6_focus2())
      u6_panel_pixel();
    u6_handled_panel_refresh(NULL); // (0x17364)
    return "a cell whose record has no object (PB-4b-5c-3b-2b-2";
  }
  if (doll || !u6_is_move_container(o->obj_n) || o->obj_n == OBJ_U6_SPELLBOOK) {
    u6_raw_panel(doll ? 0xA8 : 0xA7);
    if (u6_focus2())
      u6_panel_pixel();
    return NULL;
  }
  if (o->obj_n == OBJ_U6_CHEST && (o->frame_n & 2)) {
    scroll->display_string("It's locked.\n\n");
    scroll->display_prompt();
    return NULL;
  }
  if (o->obj_n == OBJ_U6_CHEST && o->frame_n == 1 && map_window->u6_wizard_eye_active()) { // (PB-4b-5c-5b-17: 0x31F33 finds no trap: opened)
    Obj *trap = NULL;
    if (b->trap_find(o, &trap) < 0 || trap)
      return "a trapped chest in Wizard Eye's read (PB-4b-5c-5b-17";
  } else if (o->obj_n == OBJ_U6_CHEST && o->frame_n == 1) {
    const unsigned gen = b->generation();
    const bool active = b->active();
    const int trap = ((U6UseCode *)usecode)->u6_trap(o, u6_member_04b3()); // 0x31F33: -1 refused, 0 none, 1 done
    // (the trap's script ran: a refused effect, a stopped or replaced model, the read gone or the chest away - nuvie's own ends)
    const bool open = spell ? u6_sdir_inv_active() && (!focus || u6_spell_dir_inv) : u6_dir_read();
    if (trap < 0 || b->effects_frame_refused() || b->generation() != gen || b->active() != active || !open || (active && b->record_obj(rec) != o))
      return "a trapped chest whose trap was refused or ended the read (PB-4b-5c-3b-2b-2";
    if (trap) {
      scroll->display_string("\n");
      scroll->display_prompt();
    }
  }
  u6_raw_panel(0xA0);
  if (u6_focus2())
    u6_panel_pixel();
  return NULL;
}

bool Event::u6_idle_stats() {
  ActorView *av = view_manager->get_actor_view();
  return game_type_u6() && !game->is_new_style() && map_window->get_interface() == INTERFACE_NORMAL
      && (mode == MOVE_MODE || mode == EQUIP_MODE) && u6_held_read() && !game->get_converse()->running()
      && !game->get_gui()->get_locked_widget() && !scroll->is_input_open() && !scroll->get_page_break()
      && !u6_latch_pending && !u6_rest_guard_read && u6_tk_focus < 0 && !map_window->u6_wizard_eye_active()
      && av && view_manager->get_current_view() == av && view_manager->u6_logical_view() == av;
}

// [U6 orig] 0x1713C -> 0x13ADB keeps 0499. 0x164EC / 0x16CAD redraw even a blocked move.
bool Event::u6_idle_stats_cursor(int dir) {
  ActorView *av = view_manager->get_actor_view();
  if (!game_type_u6() || mode != EQUIP_MODE || cursor_mode || !input.select_from_inventory
      || !av || view_manager->get_current_view() != av || view_manager->u6_logical_view() != av)
    return false;
  int c, r;
  if (dir < 0)
    view_manager->get_inventory_view()->u6_cursor_0499(c, r);
  else {
    u6_b6d9 = dir;
    c = av->u6_cursor_button() + u6_dir_step_x[dir];
  }
  u6_sdir_stats_cursor(c, true);
  return true;
}

// [U6 orig] PB-4b-5c-3b-2b-3b: 0x16125 on 0x90. Keep 0499 / 049A in the inventory cursor
// on every draw, before either ViewManager or MapWindow hides the stats cursor.
void Event::u6_sdir_stats_cursor(int c, bool show) {
  ActorView *av = view_manager->get_actor_view();
  if (c < 0) c = 0;
  if (c > 3) c = 3;
  view_manager->get_inventory_view()->u6_cursor_set_0499(c, 3);
  av->moveCursorToButton(c);
  av->set_show_cursor(show);
  if (!u6_release_acts) // (4b-3q4a: as u6_panel_pixel - an idle click's press pixel stays)
    u6_panel_button_pixels(c);
}

// [U6 orig] 0x16A7D -> 0x158F7. The pixels already name the button. Only 0x92 clears B6B3
// here. 0x1715C / 0x17178 clear it on a successful member step, 0x17134 clears 0492.
void Event::u6_sdir_stats_enter() {
  static const uint16 codes[4] = { 0x9A, 0x91, 0x92, 0x99 };
  const int b = view_manager->get_actor_view()->u6_cursor_button();
  if (b < 0 || b > 3)
    return;
  if (codes[b] == 0x92)
    u6_pick_rec = -1;
  u6_raw_panel(codes[b]);
  if (codes[b] == 0x91)
    u6_prompt_no_cursor = false; // u6_sdir_inv_left set u6_spell_dir_hidden
  else if (codes[b] == 0x92 && view_manager->get_current_view() == view_manager->get_inventory_view())
    u6_sdir_inv_open(false); // keep 04B3 and the shared button, restore GUI focus
}

// [U6 orig] 0x169C7 / 16399.c 377-381: after 0x16125(0), a no-op on 0x91, keep 0493 / 0494 and 0497.
void Event::u6_sdir_map_focus(bool show) {
  u6_spell_dir_inv = false;
  u6_spell_dir_retained = false;
  u6_spell_dir_hidden = !show;
  u6_spell_dir_focus = show;
  if (show) {
    map_window->set_show_use_cursor(false);
    u6_place_cell();
    map_window->set_show_cursor(true);
  }
}

bool Event::u6_sdir_inv_key(SDL_Keysym key) {
  if (view_manager->gumps_are_active())
    return false; // (nuvie's gumps: no write here, the read and its focus stay)
  if (u6_modifier_only(key.sym))
    return true;
  if (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
    return false;
  if (game->user_paused())
    return true;
  const ActionKeyType kt = keybinder->GetActionKeyType(keybinder->get_ActionType(key));
  InventoryView *iv = view_manager->get_inventory_view();
  if (kt == DO_ACTION_KEY || key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER) {
    u6_sdir_inv_enter();
    return true;
  }
  const bool tab = kt == TOGGLE_CURSOR_KEY;
  if (tab || kt == CANCEL_ACTION_KEY || key.sym == SDLK_ESCAPE || key.sym == SDLK_SPACE) {
    int r, x, y;
    if (u6_panel_cursor_values(r, x, y))
      u6_panel_cursor_commit(r, x, y); // (0x16125(0) from 0492 2: the cell's B6B3 / B6AF / B6B1)
    u6_oob_icon_restore(); // (W6-1b-2b-1: 0x16125(0)'s command icon)
    if (iv) {
      iv->set_show_cursor(false);
      if (gui->get_focused_widget() == iv)
        iv->release_focus();
    }
    input.select_from_inventory = false;
    u6_sdir_map_focus(tab);
    return true;
  }
  SDL_Event ev;
  memset(&ev, 0, sizeof(ev));
  ev.type = SDL_KEYDOWN;
  ev.key.state = SDL_PRESSED;
  ev.key.keysym = key;
  if (u6_sdir_panel_key(&ev))
    return true;
  if (last_mode == SPELL_MODE && getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST stop: a direct cast's direction read - a returned key with the inventory focus (no common end commit, PB-4b-5c-3b-2a, recorded)\n");
  u6_spell_dir_return();
  return true;
}

/* [U6 orig] PB-4b-5c-1: a focus-0 spell's target read with no cursor (0x17099, 04BE = 1, 0492 0): 16399.c 89-104 TAB -> 04C0 0x92:
 * 0492 2, the inventory cursor; else 1, the map cursor at 0493 / 0494 = 5, 5 (0495 7, 0497 1); the panel keys of 04C0 in place
 * (16399.c 384-436 - u6_pp_key's per-view sets) - not modelled here: a traced stop, the read goes on (PB-4b-5c-2); any other key
 * returned -> 223BC.c 38-44 / 24235.c 32-47 with the stale B6B3 / B6AF / B6B1, at least one -1 on every 0492-0 route (the row
 * press, a returned key's row branch, the staff's doll / grid pick): "nothing", "No effect" - nuvie's cancel (resume nil) */
bool Event::u6_spell_hidden_key(const SDL_Event *event) {
  if (event->type != SDL_KEYDOWN)
    return false;
  if (u6_spell_dir_focus) {
    // [U6 orig] PB-4b-5c-3b-1: the direction read (04BE 0) with the map focus (0492 1, after TAB): a direction (16399.c 268-290)
    // moves 0493 / 0494 within 0..10 (0495 7 covers the 11x11 view; out of it the key is swallowed), B6D9 set, nothing returned;
    // Enter or 'C' (04C2 0x82, 108-117) -> 241-253: 0x8E, or 0xA9 with 0497 and a right-click command (2CC5 != 0xFF, 244-246),
    // 0497 = 0 (247), 0492 = 0 (249) - 0x17099's
    // 0x17109 returns 2CC5 to the reader and sets the latch 0578 unless 0x82 / 0x89 / 0xAA (u6_raw_repeat) -;
    // B6A3 / B6A5 = 0493 / 0494 << 4 (250-251), 0x15747 at the cell (FUN_1464_1107); a member's digit (357-374: B6DF 0, 0492 0, B6B3 =
    // roster[n], B6AF / B6B1 its square, aboard 2C56 / 2C58) -> 0x8E; neither is 0x80: the returned key (u6_spell_dir_return);
    // space / ESC (377-381) -> 0492 0, the read goes on with no cursor; TAB (216-229) -> 0492 2 - PB-4b-5c-3b-2a; the panel keys of
    // 04C0 (27A9) - PB-4b-5c-3c; any other key returned. A mouse press in this focus is nuvie's (recorded)
    if (!game_type_u6() || mode != INPUT_MODE || !(last_mode == CAST_MODE || last_mode == SPELL_MODE) || !magic
        || !magic->is_waiting_for_direction()) {
      u6_spell_dir_focus = false;
      return false;
    }
    if (view_manager->gumps_are_active())
      return false; // (nuvie's gumps: cancelAction would close them and leave the read - no write here)
    const SDL_Keycode fs = event->key.keysym.sym;
    if (u6_modifier_only(fs))
      return true;
    if (event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
      return false;
    if (game->user_paused())
      return true;
    static const struct { SDL_Keycode k; sint8 x, y; } fdir[] = {
      { SDLK_UP, 0, -1 }, { SDLK_PAGEUP, 1, -1 }, { SDLK_RIGHT, 1, 0 }, { SDLK_PAGEDOWN, 1, 1 }, { SDLK_DOWN, 0, 1 },
      { SDLK_END, -1, 1 }, { SDLK_LEFT, -1, 0 }, { SDLK_HOME, -1, -1 },
      { SDLK_KP_8, 0, -1 }, { SDLK_KP_9, 1, -1 }, { SDLK_KP_6, 1, 0 }, { SDLK_KP_3, 1, 1 }, { SDLK_KP_2, 0, 1 },
      { SDLK_KP_1, -1, 1 }, { SDLK_KP_4, -1, 0 }, { SDLK_KP_7, -1, -1 } };
    for (size_t i = 0; i < sizeof(fdir) / sizeof(fdir[0]); i++)
      if (fs == fdir[i].k) {
        u6_b6d9 = get_original_dir_code(get_direction_code(fdir[i].x, fdir[i].y)); // (0x164F1-0x16552)
        u6_move_cell(fdir[i].x, fdir[i].y);
        return true;
      }
    const ActionKeyType fk = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
    if (fk == TOGGLE_CURSOR_KEY) {
      u6_sdir_inv_open(true); // [U6 orig] PB-4b-5c-3b-2a: 16399.c 216-229 (0497 untouched)
      return true;
    }
    if (fk == CANCEL_ACTION_KEY || fs == SDLK_ESCAPE || fs == SDLK_SPACE) {
      map_window->set_show_cursor(false);
      u6_spell_dir_focus = false;
      u6_spell_dir_hidden = true;
      return true;
    }
    // (the keypad's 1..9 - KP5 too, scan 0x4C - are 0x100 + scan whatever NumLock, 39C2C.c 39-46: no digit, no text)
    const bool fkp = fs >= SDLK_KP_1 && fs <= SDLK_KP_9;
    const int fch = (fs >= SDLK_F1 && fs <= SDLK_F10) || fkp ? -1 : u6_key_ascii(event);
    if (fs == SDLK_RETURN || fs == SDLK_KP_ENTER || (fs == SDLK_c && fch < 0) || fch == 'C' || fch == 'c') { // (the key's text first)
      CommandBar *fcb = game->get_command_bar();
      const sint8 pa = fcb ? fcb->get_selected_action() : -1;
      if (u6_0497 != 0 && pa >= 0) { // (0xA9)
        const int c = 0x81 + pa;
        if (c != 0x82 && c != 0x89 && c != 0xAA)
          u6_latch_pending = true;
      }
      u6_0497 = 0;
      u6_cursor_px = (sint16) (u6_sdir_cx << 4);
      u6_cursor_py = (sint16) (u6_sdir_cy << 4);
      const MapCoord c = map_window->get_cursorCoord();
      u6_map_pick_rec(c.x, c.y, c.z); // (0x15747 at the cell)
      u6_set_pick(c.x, c.y);
      u6_spell_dir_return();
      return true;
    }
    const int fsize = game->get_party()->get_party_size();
    if (fch > '0' && fch - '1' < fsize) {
      Actor *m = game->get_party()->get_actor((uint8) (fch - '1'));
      if (m) {
        const MapCoord l = player->u6_aboard() ? u6_centre_loc() : m->get_location();
        u6_pick_dark = 0;
        u6_pick_rec = m->get_actor_num();
        u6_set_pick(l.x, l.y);
        u6_spell_dir_return();
        return true;
      }
    }
    if (u6_sdir_panel_key(event))
      return true;
    u6_spell_dir_return();
    return true;
  }
  if (u6_spell_dir_hidden || u6_spell_dir_retained) {
    // [U6 orig] PB-4b-5c-3b-2b-3a: 0492 2 on the party panel misses both the Enter and direction
    // handlers (0x16A62, 0x16B62, 0x16CAD). As at 0492 0 these keys return, as do digits and letters.
    // [U6 orig] PB-4b-5c-3a: the direction read with 0492 0 (16399.c 89-107): TAB (04C0 != 0x9E / 0xA1, 098B 0 - inside a Cast spell
    // 04C0 is EBAB, 259E6.c 82; in nuvie never 0x9E / 0xA1: u6_restore_ebab maps those to the inventory - a nuvie route constraint) opens a focus (0492 1 / 2, 0493 = 0494 = 5, 0495 7, 0497 1 at
    // 92-102 - PB-4b-5c-3b-1), the keys then reach 27A9 where the panel keys of 04C0 act (383-436 - PB-4b-5c-3c), any other key is
    // returned: the eight direction keys (the arrows, Home / PgUp / End / PgDn, the keypad whatever NumLock - 39C2C.c 39-46 returns
    // scans 0x47..0x51 but 0x4A / 0x4E as 0x100 + scan) are 0x80 with B6D9 (0x164F1-0x16552) - the direction, taken here whatever
    // nuvie binds them to or direction_selects_target says; Enter / ESC / a letter are not ("nowhere.\n" for Wind Change 0x25437,
    // 0x15F5 for Telekinesis 23E67.c 87-88) - nuvie's cancel resumes the script with nil
    ActorView *av = view_manager->get_actor_view();
    const bool stats = u6_spell_dir_retained && av && view_manager->get_current_view() == av;
    if (!u6_sdir_inv_active()) {
      if (stats) av->set_show_cursor(false);
      u6_spell_dir_hidden = false;
      u6_spell_dir_retained = false;
      return false;
    }
    if (view_manager->gumps_are_active())
      return false; // (nuvie's gumps: cancelAction would close them and leave the read - no write here)
    const SDL_Keycode ds = event->key.keysym.sym;
    if (u6_modifier_only(ds))
      return true;
    if (event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
      return false;
    if (u6_spell_dir_retained && game->user_paused())
      return true;
    int ddx, ddy;
    const int dir = u6_spell_dir_key(ds, ddx, ddy);
    if (dir >= 0) {
      if (game->user_paused())
        return true; // (as Event::move: no key read while paused)
      u6_b6d9 = dir;
      if (stats) { // [U6 orig] 0x16CAD: erase even for a vertical or blocked move, then redraw
        u6_panel_cursor_erase();
        u6_sdir_stats_cursor(av->u6_cursor_button() + ddx, true);
        return true;
      }
      map_window->moveCursorRelative(ddx, ddy); // (as Event::move's INPUT_MODE: select_direction reads the cursor's square)
      select_direction(ddx, ddy); // (0x80: the direction; endAction clears the flag)
      return true;
    }
    const ActionKeyType dk = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
    if (stats && (dk == DO_ACTION_KEY || ds == SDLK_RETURN || ds == SDLK_KP_ENTER)) {
      u6_sdir_stats_enter();
      return true;
    }
    if (u6_spell_dir_retained && (dk == TOGGLE_CURSOR_KEY || dk == CANCEL_ACTION_KEY || ds == SDLK_ESCAPE || ds == SDLK_SPACE)) {
      if (stats) {
        u6_panel_cursor_erase();
        av->set_show_cursor(false);
      }
      u6_sdir_map_focus(dk == TOGGLE_CURSOR_KEY);
      return true;
    }
    if (dk == TOGGLE_CURSOR_KEY) {
      if (game->user_paused())
        return true;
      if (view_manager->u6_logical_view() == (View *) view_manager->get_inventory_view()) { // (04C0 0x92: 0492 2, 0x16125(1))
        u6_sdir_inv_open(false); // [U6 orig] PB-4b-5c-3b-2a: 16399.c 91-93
        u6_seed_cell();
        return true;
      }
      // [U6 orig] PB-4b-5c-3b-1: 16399.c 96-102 - 0492 1, the map cursor at the view's centre (0493 = 0494 = 5), 0495 7, 0497 1
      u6_seed_cell();
      u6_sdir_map_focus(true);
      return true;
    }
    if (u6_sdir_panel_key(event))
      return true;
    u6_spell_dir_return();
    return true;
  }
  if (u6_tk_focus >= 0 && (game->user_paused() || view_manager->gumps_are_active()))
    return false;
  if ((u6_tk_focus == 1 || (u6_tk_focus == 0 && u6_spell_hidden)) && u6_tk_target_key(event))
    return true;
  if (!u6_spell_hidden) {
    // [U6 orig] PB-4b-5c-2a: any spell's location / object read with its cursor shown (0492 1 / 2): space / ESC (16399.c 239)
    // -> 0x16125(0), 0492 = 0, the key swallowed (377-381) - the read goes on with no cursor (then the keys below: TAB, the panel
    // keys, returned). 0x16125(0) commits only with 0492 2 (16125.c 12, 71-72): 0x15747 - inventory 15747.c 31-34 (both words -1,
    // then 1E4B7.c: a cell B6B3 = E70F[cell] or -1, B6AF = cell + 1 (25-30); the owner icon B6B3 = E709 and for an actor the map
    // centre (15-22)), stats 43-47 (all three -1). With 0492 1 (the map cursor) no pick word - a panel switch ('*', 384-388) keeps
    // 0492, so a stats / inventory cursor nuvie shows beside the map cursor is not 0492 2
    if (!game_type_u6() || u6_prompt_no_cursor || mode != INPUT_MODE || !(last_mode == CAST_MODE || last_mode == SPELL_MODE) || !magic
        || !(magic->is_waiting_for_location() || magic->is_waiting_for_obj()) || (event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
      return false;
    const SDL_Keycode cs = event->key.keysym.sym;
    const bool tk_map = u6_tk_focus == 1 && u6_cell_known && u6_0497 == 1
        && map_window->get_show_cursor() && u6_tk_panel_ready();
    const ActionKeyType ck = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
    if (tk_map) {
      int dx, dy;
      const int dir = u6_spell_dir_key(cs, dx, dy);
      if (dir >= 0) {
        // [U6 orig] 0x164EC, 0x16ACA: matching walk bindings already do both in move().
        static const ActionKeyType walk[] = { NORTH_KEY, NORTH_EAST_KEY, EAST_KEY, SOUTH_EAST_KEY,
                                              SOUTH_KEY, SOUTH_WEST_KEY, WEST_KEY, NORTH_WEST_KEY };
        if (ck == walk[dir] || !magic->u6_tk_current() || !U6ObjListBridge::get()->idle_for_query())
          return false;
        u6_b6d9 = dir;
        return move(dx, dy);
      }
      const int ch = cs >= SDLK_SPACE && cs < SDLK_SCANCODE_MASK ? u6_key_ascii(event) : -1;
      if (cs == SDLK_RETURN || cs == SDLK_KP_ENTER || (cs == SDLK_c && ch < 0) || ch == 'C' || ch == 'c') {
        return u6_spell_pick_cell(u6_sdir_cx, u6_sdir_cy);
      }
      // [U6 orig] 0x16D05: ordinary digits only
      Party *party = game->get_party();
      if (ch >= '1' && ch <= '9' && ch - '1' < party->get_party_size()) {
        const int rec = party->u6_raw_roster()[ch - '1'];
        int x, y;
        if (player->u6_aboard()) {
          const MapCoord centre = u6_centre_loc();
          x = centre.x;
          y = centre.y;
        } else if (!U6ObjListBridge::get()->record_xy(rec, x, y))
          return false;
        return u6_spell_location_end(rec, x, y);
      }
    }
    if (tk_map && ck == TOGGLE_CURSOR_KEY) {
      u6_spell_inv_open(true, true);
      return true;
    }
    if (!(ck == CANCEL_ACTION_KEY || cs == SDLK_ESCAPE || cs == SDLK_SPACE))
      return false;
    InventoryView *civ = view_manager->get_inventory_view();
    ActorView *cav = view_manager->get_actor_view();
    const bool inv = civ && civ->get_show_cursor() && input.select_from_inventory;
    const bool act = cav && cav->get_show_cursor() && view_manager->get_current_view() == (View *) cav; // (04C0 0x90: 15747.c 43-47 all three -1)
    const bool mapc = map_window->get_show_cursor(); // (0492 1)
    if (!inv && !act && !mapc)
      return false;
    if (!mapc && (inv || act))
      u6_panel_cursor_erase(); // (the commit and the cell's redraw, before the cursors go)
    if (u6_tk_focus == 1) {
      if (!mapc)
        u6_tk_drop_alt();
      u6_tk_focus = mapc ? 0 : -1; // [U6 orig] 0x169EB: ESC/space hides the map cursor
    }
    u6_prompt_hide_cursor();
    u6_spell_hidden = true;
    return true;
  }
  if (!u6_prompt_no_cursor || mode != INPUT_MODE || !(last_mode == CAST_MODE || last_mode == SPELL_MODE) || !magic
      || !(magic->is_waiting_for_location() || magic->is_waiting_for_obj())) {
    u6_spell_hidden = false;
    return false;
  }
  const SDL_Keycode sym = event->key.keysym.sym;
  if (u6_modifier_only(sym))
    return true; // (no BIOS key: the read goes on)
  if (event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
    return false; // (nuvie's hot keys; the original's Alt codes in a read - recorded)
  ActionKeyType kt = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
  InventoryView *iv = view_manager->get_inventory_view();
  if (kt == TOGGLE_CURSOR_KEY) {
    u6_spell_hidden = false;
    u6_prompt_no_cursor = false;
    u6_0497 = 1; // [U6 orig] PB-4b-5c-3b-1: 16399.c 102 (the sticky 0497; 04C0 0x9E / 0xA1 are not a Cast spell's in nuvie - u6_restore_ebab)
    if (iv && view_manager->u6_logical_view() == (View *) iv) { // (04C0 0x92: 0492 2 - the logical panel, as the panel keys below)
      if (u6_tk_focus == 0 && u6_tk_panel_ready()) {
        u6_spell_inv_open(false, true);
        u6_seed_cell(); // [U6 orig] 0x16DC9 after 0x16125(1)
        return true;
      }
      if (u6_tk_focus == 0) {
        u6_tk_drop_alt();
        u6_tk_focus = -1;
        u6_cell_known = false;
      } else if (u6_cursor_active())
        u6_seed_cell(); // [U6 orig] 0x16DC9: TAB from hidden.
      map_window->centerCursor(); // [U6 orig] PB-4b-5c-5c-2c: 0x16DC9 (the map cursor not shown)
      iv->set_show_cursor(true);
      iv->grab_focus();
      input.select_from_inventory = true;
      u6_panel_pixel();
    } else { // (0492 1: the map cursor at 5, 5)
      if (u6_tk_focus == 0) {
        u6_seed_cell(); // [U6 orig] 0x16DC9: TAB from hidden
        u6_tk_focus = 1;
      } else if (u6_cursor_active())
        u6_seed_cell(); // [U6 orig] 0x16DC9: TAB from hidden.
      map_window->centerCursor();
      map_window->set_show_cursor(true);
      input.select_from_inventory = false;
    }
    return true;
  }
  const bool esc = kt == CANCEL_ACTION_KEY || sym == SDLK_ESCAPE || sym == SDLK_SPACE;
  const int fkey = (sym >= SDLK_F1 && sym <= SDLK_F10 && !(event->key.keysym.mod & (KMOD_SHIFT | KMOD_CTRL))) ? (int) (sym - SDLK_F1) : -1;
  const int ch = (sym >= SDLK_F1 && sym <= SDLK_F10) ? -1 : u6_key_ascii(event);
  const bool shifted = !esc && ch < 0 && (event->key.keysym.mod & KMOD_SHIFT) && sym > 0x20 && sym <= 0x7E
                       && !(sym >= SDLK_a && sym <= SDLK_z);
  const int code = u6_spell_panel_action(ch, fkey);
  if (code && !shifted) {
    if (code < 0) {
      u6_cursor_px = 0xF8; // [U6 orig] 0x16E31-0x16E52: combat button, no 0x17099 code
      u6_cursor_py = 0x60;
      iv->simulate_CB_callback();
      return true;
    }
    if (code == 0x90 || code == 0x92)
      u6_pick_rec = fkey; // [U6 orig] 0x16EA0: -1 for '*'
    u6_raw_panel((uint16) code);
    u6_prompt_hide_cursor(); // (0492 0: 0x13A67's 0x16125(1) draws no cursor)
    u6_spell_hidden = true;
    return true;
  }
  if (shifted) { // (a shifted printable key without its text - maybe a panel key: not modelled, as Pickpocket's)
    if (getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST stop: a focus-0 spell's hidden target read - a shifted key without text (PB-4b-5c-2, recorded)\n");
    return true;
  }
  // [U6 orig] PB-4b-5c-2a: all three stale words valid, whatever wrote them (e.g. the owner icon's commit, 1E4B7.c 15-22) - the
  // original names that record and reads its square (223BC.c 38-90 / 24235.c 32-62); nuvie's cancel resumes nil: a traced stop
  // (PB-4b-5c-4)
  if (u6_pick_rec != -1 && u6_pick_x != -1 && u6_pick_y != -1 && getenv("U6_OBJLIST_TRACE"))
    fprintf(stderr, "U6OBJLIST stop: a spell read's returned key with all pick words valid (PB-4b-5c-4, recorded)\n");
  u6_spell_hidden = false;
  u6_prompt_no_cursor = false;
  cancelAction(); // returned
  return true;
}

bool Event::u6_prompt_key(const SDL_Event *event) {
  if (u6_spell_hidden_key(event))
    return true;
  if (event->type == SDL_KEYDOWN && u6_pp_read()) {
    // [U6 orig] plan 109 §513 PB-4b-1: a modifier / lock key alone gives no BIOS key - the read goes on (consumed: the
    // keybinder would cancel an unbound key, Keys.cpp handle_wrong_key_pressed)
    if (u6_modifier_only(event->key.keysym.sym))
      return true;
    if (!(event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
      return u6_pp_key(event);
  }
  if (event->type != SDL_KEYDOWN || !(u6_first_prompt() || u6_use_target_prompt() || u6_move_latched_target())) // §220p: Use's second reads too
    return false;
  if (event->key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
    return false;
  ActionKeyType kt = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
  bool cancel_key = kt == CANCEL_ACTION_KEY || event->key.keysym.sym == SDLK_ESCAPE;
  InventoryView *iv = view_manager->get_inventory_view();
  if (!u6_prompt_no_cursor) {
    if (!cancel_key || !(map_window->get_show_cursor() || map_window->get_show_use_cursor() || iv->get_show_cursor()))
      return false;
    if (input.select_from_inventory)
      u6_panel_cursor_erase(); // [U6 orig] plan 109 S14a: 16399:377 - 0x16125(0) before the cursors go
    map_window->set_show_use_cursor(false); // §220e: the direction prompt's cursor
    map_window->set_show_cursor(false); // also the inventory / actor view cursors
    if (gui->get_focused_widget() == iv) // release_focus clears the GUI's focus whatever it is
      iv->release_focus();
    input.select_from_inventory = false;
    u6_prompt_no_cursor = true;
    return true;
  }
  if (kt == TOGGLE_CURSOR_KEY) {
    if (u6_cursor_active()) {
      View *panel = view_manager->u6_logical_view();
      if (panel == view_manager->get_portrait_view() || panel == view_manager->get_spell_view()
          || (game->get_converse() && game->get_converse()->running()))
        return true; // 0x16D8F-0x16DC7: no focus or cell write.
      u6_seed_cell();
    } else if (last_mode == PUSH_MODE)
      u6_0497 = 1;
    u6_prompt_no_cursor = false;
    input.get_direction = false; // [U6 orig] §220e: 0x16DD1 0495 = 7 - Get / Move / Use get a free cursor (any square)
    map_window->centerCursor(); // 0x16DC9: 0493 = 0494 = 5 with either focus
    u6_drop_cx = u6_drop_cy = 5;
    if (view_manager->get_current_view() == iv) { // 0x16DA6: the inventory focus (0492 = 2), the panel kept
      iv->set_show_cursor(true);
      iv->grab_focus();
      input.select_from_inventory = true;
      u6_panel_pixel();
    } else { // 0x16DBD: the map cursor (0492 = 1)
      map_window->set_show_cursor(true);
      input.select_from_inventory = false;
    }
    return true;
  }
  u6_prompt_no_cursor = false;
  if (u6_move_latched_target()) { // [U6 orig] W6-1b-6a-2c-3: 3151B.c 146-150 - not 0x8E -> "nobody.\n"
    endAction(); // (INPUT -> PUSH_MODE)
    u6_move_inv_target(NULL, NULL, NULL);
    return true;
  }
  if (u6_drop_location_prompt()) { // [U6 orig] §220h: the raw key reaches 0x30B6A: B6B1 -1 -> "\n" "\nNot possible\n"
    u6_drop_location_raw();
    return true;
  }
  cancelAction(); // the command's "what?\n" (§220p: the helper's own cancel: "nothing" / "nothing" / "Failed")
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-3b: the read ends on a square / a member as select_actor's pick does - Cast's MAPCOORD resume
 * (cancelAction would clear B6AF / B6B1); endAction hides the cursors as for every end */
void Event::u6_pp_map_end(const MapCoord &loc, Actor *a) {
  map_window->set_show_cursor(false); // (0492 = 0 for the keys; the mouse leaves 0492 - endAction hides it anyway)
  input.type = EVENTINPUT_MAPCOORD;
  input.u6_map_pick = false;
  input.use_square_valid = false;
  input.obj = NULL;
  input.actor = a;
  input.set_loc(loc);
  endAction();
  doAction();
}

bool Event::u6_party_arrow_mouse(uint8 own) {
  if (!(own & ((1 << SDL_BUTTON_LEFT) | (1 << SDL_BUTTON_RIGHT))) || !u6_cursor_active()
      || !u6_held_read() || u6_latch_pending || map_window->u6_wizard_eye_active()
      || scroll->get_page_break() || scroll->is_input_open() || game->get_converse()->running())
    return false;
  PartyView *pv = view_manager->get_party_view();
  if (!pv || view_manager->get_current_view() != pv || view_manager->u6_logical_view() != pv
      || pv->Status() != WIDGET_VISIBLE)
    return false;
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  // The widget also accepts y=24 at x=168..175. DOS rejects it.
  if (!u6_party_arrow_band(x, y) && !(y == 0x18 && x >= 0xA8 && x < 0xB0))
    return false;
  const bool idle = mode == MOVE_MODE || u6_idle_party();
  const bool target = u6_first_prompt() || u6_use_target_prompt() || mode == ATTACK_MODE
      || (u6_cast_reading() && (magic->is_waiting_for_location() || magic->is_waiting_for_obj()));
  if (!idle && !target)
    return false;

  // [U6 orig] 0x1585F -> 0x1718D/0x17193: scroll on fresh down and keep reading.
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  if (u6_mouse_fresh) {
    const U6PartyHit hit = u6_panel_mouse_list(x, y, pv->u6_row_offset(), game->get_party()->get_party_size());
    if (hit.code)
      u6_raw_panel(hit.code);
  }
  return true;
}

bool Event::u6_first_target_mouse(uint8 own) {
  if (!u6_mouse_fresh || !(own & ((1 << SDL_BUTTON_LEFT) | (1 << SDL_BUTTON_RIGHT)))
      || !u6_cursor_active() || !u6_held_read() || u6_latch_pending || map_window->u6_wizard_eye_active()
      || scroll->get_page_break() || scroll->is_input_open() || game->get_converse()->running())
    return false;
  const bool first = u6_first_prompt() && !u6_use_target_prompt()
      && (u6_ordinary_ground_command(last_mode) || (last_mode == DROP_MODE && !drop_obj));
  if (!first && mode != ATTACK_MODE)
    return false;

  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  const U6MouseHit zone = u6_mouse_hit(x, y);
  // The right frame overlaps the DOS panel gutter. Its roster arrows ran above.
  const bool gutter = zone.region == U6MouseHit::PANEL && x < 0xB0;
  if (zone.region != U6MouseHit::REST && !gutter)
    return false;

  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  if (!gutter) {
    // 0x15EFD: return 8F with only B6B1/B6AF cleared. The command handles 8F directly.
    u6_set_pick(-1, -1);
    cancelAction();
  }
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-4a: the mouse in Pickpocket's read - 16399.c 38-62's poll calls 0x15D54 (line 55; IDA 0x15D54-
 * 0x15F17 - Ghidra's body is broken) with 04BE = 1. Its region table ds:052B (inclusive, the first match): R0 (8, 8)-(0xA7, 0xA7) the map, R1 (8, 0xB0)-
 * (0xA7, 0xBF) the command icons, R2 (0xA8, 8)-(0x137, 0x67) the panel, R3 (0, 0)-(0x13F, 0xC7) the rest. Every case needs the fresh
 * press 04BC (0x15DC6.. / 0x15E3C / 0x15E75 / 0x15EFD), any DOS button (the middle one is none):
 *  R0 -> 0x15747 (15747.c 9-30: B6AF / B6B1 = (x >> 4) + 2C56 - 5 / (y >> 4) + 2C58 - 5, B6B3 = 0x2B8E1's record or -1) -> 0x8E;
 *  R1 -> left (B72B & 1, 0x15E46): 0x81 + ((x - 8) >> 4) returned; right only: 0x15CAD (ds:2CC5 + its underline), no key;
 *  R2 -> by 04C0 (0x1585F / 0x158F7 / 0x1595D + 0x15747): 0x92 outside the object zones u6_pp_mouse_panel (PB-4b-4b-1), in them
 *     u6_pp_obj_hit (PB-4b-4b-2); 0x90 u6_pp_mouse_stats (PB-4b-4b-3); 0x91 u6_pp_mouse_list (PB-4b-4b-4);
 *  R3 -> 0x8F, B6AF = B6B1 = -1 (0x15F04-0x15F0D), returned.
 * No mouse code writes 0492 / 0493 / 0494. The hook runs at GUI::HandleEvent's top (after the snapshot): a press it takes in R0 /
 * R1 / R2 (the inventory panel; an object zone only when u6_pp_obj_hit knows it) / R3 never reaches a widget, nor does its release. Only the original layout (the rectangles); synthetic clicks bypass it.
 * Limits: the seam / map edges (the model refuses: unknown), B6AF / B6B1 -1 after R1's cancel (the returned keys'), a press
 * discarded during an effect and still held when the read starts (the original acts on its first poll) */
bool Event::u6_pp_mouse(const SDL_Event *e, bool routable) {
  GUI_Widget *locked = gui->get_locked_widget();
  const bool visible_lock = locked && locked->Status() == WIDGET_VISIBLE;
  if (u6_use_read_mouse(e, routable, visible_lock ? locked : NULL)) {
    u6_pp_mouse_claimed = true;
    return true;
  }
  routable = routable && !visible_lock;
  if (routable && u6_tk_focus >= 0 && e->type != SDL_MOUSEBUTTONDOWN && !u6_mouse_fresh && view_manager->u6_mouse_btn)
    u6_tk_mouse(0); // 0x1641C: motion or one button still down on release
  u6_pp_mouse_claimed = false;
  if (e->type != SDL_MOUSEBUTTONDOWN && e->type != SDL_MOUSEBUTTONUP)
    return false;
  const uint8 own = (uint8) (e->button.button < 8 ? 1u << e->button.button : 0);
  if (!own)
    return false; // (a button the mask cannot hold: routed as before, its release too)
  if (e->type == SDL_MOUSEBUTTONUP) {
    if (!(u6_pp_mouse_own & own))
      return false;
    u6_pp_mouse_own &= (uint8) ~own;
    u6_pp_mouse_claimed = routable; // (a drag / a lock in between: its release routed - the drop / the lock see it)
    return u6_pp_mouse_claimed;
  }
  u6_pp_mouse_own &= (uint8) ~own;
  if (routable && u6_eye_mouse(own))
    return true;
  if (routable && u6_tk_focus >= 0)
    return u6_tk_mouse(own);
  if (routable && (u6_dir_read() || (u6_dir_answered && !u6_mouse_fresh))) // (this event's poll may have answered the read: 04BC 0 still)
    return u6_dir_mouse(own);
  if (routable && (u6_loop_mouse(own) || u6_cast_mouse(own) || u6_ench_mouse(own)))
    return true;
  if (routable && u6_look_list_mouse(own))
    return true;
  if (!routable || !game_type_u6() || !game->is_orig_style())
    return false;
  if (!u6_pp_read())
    return u6_party_arrow_mouse(own) || u6_first_target_mouse(own);
  const sint16 x = view_manager->u6_mouse_x, y = view_manager->u6_mouse_y;
  const U6MouseHit zone = u6_mouse_hit(x, y);
  const bool r0 = zone.region == U6MouseHit::MAP, r1 = zone.region == U6MouseHit::BAR, r2 = zone.region == U6MouseHit::PANEL;
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  const bool stats = r2 && av && view_manager->u6_logical_view() == (View *) av; // (04C0 0x90: 0x158F7 - PB-4b-4b-3)
  PartyView *pv = view_manager->get_party_view();
  const bool list = r2 && !stats && pv && view_manager->u6_logical_view() == (View *) pv; // (04C0 0x91: 0x1585F - PB-4b-4b-4)
  if (r2 && !stats && !list && (!iv || view_manager->u6_logical_view() != (View *) iv))
    return false; // (no panel of the read's: the widgets)
  const bool acts = u6_mouse_fresh && (e->button.button == SDL_BUTTON_LEFT || e->button.button == SDL_BUTTON_RIGHT);
  const bool oz = r2 && !stats && !list && u6_pp_obj_zone(x, y);
  int hr = -1, hx = -1, hy = -1;
  if (oz && acts && !u6_pp_obj_hit(x, y, hr, hx, hy))
    return false; // (PB-4b-4b-2: a cell / slot / owner the model cannot say - the widget, as before)
  u6_pp_mouse_own |= own;
  u6_pp_mouse_claimed = true;
  const uint8 btn = view_manager->u6_mouse_btn & 3;
  if (!acts)
    return true; // (04BC 0 / no DOS button: nothing - the hold's polls only move B6A3 / B6A5)
  if (oz) {
    // [U6 orig] PB-4b-4b-2: 0x15747's hit -> 0x9B / 0x9C, 0x15D54 returns 0x8E: the read ends with B6B3 (24235.c 64-79 takes it)
    u6_pick_dark = 0;
    u6_pick_rec = hr; u6_pick_x = hx; u6_pick_y = hy;
    u6_pp_ok = true; // (B6B3 / B6AF / B6B1 written whole)
    u6_pp_8e = true;
    u6_pp_map_end(MapCoord(player->get_actor()->get_location()), NULL);
    return true;
  }
  if (stats) {
    u6_pp_mouse_stats(x, y);
    return true;
  }
  if (list) {
    u6_pp_mouse_list(x, y);
    return true;
  }
  if (r2) {
    u6_pp_mouse_panel(x, y);
    return true;
  }
  if (r0) {
    uint16 ecx, ecy;
    map_window->u6_effect_centre(ecx, ecy);
    const uint8 z = player->get_actor()->get_z();
    const MapCoord loc((uint16) WRAPPED_COORD((int) ecx + (x >> 4) - 5, z), (uint16) ((int) ecy + (y >> 4) - 5), z);
    u6_pp_ok = u6_map_pick_rec(loc.x, loc.y, loc.z); // (refused - the model off / busy / the seam: unknown)
    u6_set_pick(loc.x, loc.y);
    u6_pp_8e = true;
    u6_pp_map_end(loc, NULL);
    return true;
  }
  if (r1 && !(btn & 1)) {
    game->get_command_bar()->select_action(zone.command); // (0x15CAD: the right-click command; the read goes on)
    return true;
  }
  u6_prompt_no_cursor = false;
  cancelAction(); // (R1 left: 0x81 + n; R3: 0x8F - returned: "nothing", B6B3 as committed; the cancel writes B6AF / B6B1 -1)
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-4b-1: 0x15747's object rectangles with 04C0 0x92 (15747.c 31-41): 0x1E4B7 - the grid x 0xF8-0x137
 * y 0x20-0x4F, the owner icon x 0x110-0x11F y 0x10-0x1F (1E4B7.c 8-11) -, 0x1E55E - the doll slots: x 0xC8-0xD7 y 0x10-0x1F (0), x 0xB0-0xBF
 * y 0x18-0x47 (1-3), x 0xE0-0xEF y 0x18-0x47 (4-6), x 0xC8-0xD7 y 0x40-0x4F (7) (1E55E.c 6-13): a hit there, an empty cell too, is 0x8E */
bool Event::u6_pp_obj_zone(sint16 x, sint16 y) {
  return (x >= 0xF8 && x <= 0x137 && y >= 0x20 && y <= 0x4F) || (x >= 0x110 && x <= 0x11F && y >= 0x10 && y <= 0x1F)
         || (x >= 0xC8 && x <= 0xD7 && ((y >= 0x10 && y <= 0x1F) || (y >= 0x40 && y <= 0x4F)))
         || ((x >= 0xB0 && x <= 0xBF) || (x >= 0xE0 && x <= 0xEF)) && y >= 0x18 && y <= 0x47;
}

/* [U6 orig] plan 109 §513 PB-4b-4b-2: a fresh press in 0x15747's object rectangles with 04C0 0x92 (15747.c 9, 31-41): B6DF = 0,
 * B6AF = B6B1 = -1; 0x1E4B7 (1E4B7.c 8-30) - the grid: B6B3 = E70F[((x - 0xF8) >> 4) + ((y - 0x20) >> 4) * 4] (0 -> -1), then B6AF = the
 * cell + 1; the owner icon: E709 < 0x100 -> B6AF / B6B1 = ds:2C56 / 2C58 (the effect centre), else B6AF = 0; then B6B3 = E709; a miss
 * writes B6B3 = -1 and 0x1E55E (1E55E.c 6-36) takes the doll: B6AF = the slot, B6B3 = E6E4[slot] (0 / 1 -> -1; slot 7 = E6F2). The
 * values come from the caches the original reads (ViewManager's E70F / E6E4 as last captured / filled, Event::u6_inv_root); false
 * when one is unknown (a capture / fill that stopped, E709 -2) or the record has no nuvie object for the script (Script.cpp
 * u6_pickpocket_read) - the caller leaves the press to the widgets then */
bool Event::u6_pp_obj_hit(sint16 x, sint16 y, int &rec, int &px, int &py) {
  if (!u6_panel_obj_hit(x, y, rec, px, py))
    return false;
  if (rec >= 0x100) {
    U6ObjListBridge *b = U6ObjListBridge::get();
    if (!b->active() || !b->record_obj(rec))
      return false;
  }
  return true;
}

// [U6 orig] 0x1E4B7 / 0x1E55E: only Pickpocket needs the object behind the record.
bool Event::u6_panel_obj_hit(sint16 x, sint16 y, int &rec, int &px, int &py) {
  rec = px = py = -1;
  if (!U6ObjListBridge::get()->active())
    return false; // (the shadow off: none of the caches is kept)
  if (x >= 0xF8 && x <= 0x137 && y >= 0x20 && y <= 0x4F) {
    const int cell = ((x - 0xF8) >> 4) + ((y - 0x20) >> 4) * 4, v = view_manager->u6_cache_cell(cell);
    if (v < 0)
      return false;
    rec = v ? v : -1;
    px = cell + 1;
  } else if (x >= 0x110 && x <= 0x11F && y >= 0x10 && y <= 0x1F) {
    if (u6_inv_root < 0)
      return false; // (-2: a container the model has no record for)
    rec = u6_inv_root;
    if (rec < 0x100) {
      uint16 cx, cy;
      map_window->u6_effect_centre(cx, cy);
      px = cx; py = cy;
    } else
      px = 0;
  } else {
    int slot;
    if (x >= 0xC8 && x <= 0xD7 && y >= 0x10 && y <= 0x1F) slot = 0;
    else if (x >= 0xB0 && x <= 0xBF && y >= 0x18 && y <= 0x47) slot = ((y - 0x18) >> 4) + 1;
    else if (x >= 0xE0 && x <= 0xEF && y >= 0x18 && y <= 0x47) slot = ((y - 0x18) >> 4) + 4;
    else if (x >= 0xC8 && x <= 0xD7 && y >= 0x40 && y <= 0x4F) slot = 7;
    else return false;
    if (!view_manager->u6_cache_slots_known())
      return false;
    const int v = view_manager->u6_cache_slot(slot);
    rec = (v == 0 || v == 1) ? -1 : v;
    px = slot;
  }
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-4b-1: a fresh press on the inventory panel (04C0 0x92) outside the object zones - 0x15D54 R2 ->
 * 0x1595D (1595D.c 13-21 the guards - 098B 0 here (1 only in Talk), 04BE 1 -, 56-84 the arrows / the row, 86-105 the combat step): the combat
 * icon x 0xF0-0xFF y 0x58-0x67 (04B3 != 0: roster[04B3]'s mode stepped) and 0;
 * y >= 0x58: x 0xB0-0xBF 0x9A, 0xC0-0xCF 0x91, 0xD0-0xDF 0x90 (B6B3 -1), 0xE0-0xEF 0x99 - 0x17099's codes as the command row's Enter
 * (u6_pp_row_enter, PB-4b-2b-2); x 0xF0-0xF7 y < 0x58: y 0x20-0x27 with 07CE != 0 0x95, y 0x48-0x4F with E6F6 - 07CE > 0xC 0x96
 * (0x17199 / 0x171A4: 0x1E48E / 0x1E45A - u6_raw_page); any other 0 -> 0x15747 (15747.c 9 / 31-41): B6AF = B6B1 = -1, 0x1E4B7 /
 * 0x1E55E miss: B6B3 -1, B6DF 0 - no code, the read goes on. The map focus (0492 1) stays: no mouse code writes 0492 (0x91 does: 0).
 * 0x16125(1) after a code with 0492 2 (B6A3 / B6A5 = the cursor cell's pixel, 16125.c 37-60): the page here, the others by 0x13A67 (u6_panel_refresh) */
void Event::u6_pp_mouse_panel(sint16 x, sint16 y) {
  const bool mapf = !u6_prompt_no_cursor && map_window->get_show_cursor();
  const int act = u6_panel_mouse_button(x, y, view_manager->get_inventory_view());
  if (act >= 0 && act <= 4)
    u6_pp_row_enter(act);
  else if (act >= 5) {
    u6_raw_page(act == 6); // (0x1E48E / 0x1E45A's own tests inside)
    if (u6_focus2())
      u6_panel_pixel(); // [U6 orig] 0x17200: 0x16125(1) (4b-3q4b2)
  } else {
    u6_pick_rec = -1; u6_pick_x = -1; u6_pick_y = -1; u6_pick_dark = 0;
  }
  if (mapf && act != 1)
    u6_pp_map_on(false); // (as PB-4b-3c's panel keys: the map cursor where it stands)
}

/* [U6 orig] plan 109 §513 PB-4b-4b-3: a fresh press on the stats panel (04C0 0x90) - 0x15D54 R2 -> 0x158F7 (158F7.c 8-30): y > 0x57 with
 * x 0xB0-0xBF 0x9A, 0xC0-0xCF 0x91, 0xD0-0xDF 0x92 (B6B3 = -1), 0xE0-0xEF 0x99 -> 0x17099 as the stats cursor's Enter (u6_pp_stats_button);
 * anything else 0: no 0x15747 for 0x90, nothing written, the read goes on. The stats cursor stays on its button (no 0x16125(2) - the
 * click's pixel is B6A3 / B6A5); the map focus stays but for 0x91 (0492 = 0), as u6_pp_mouse_panel. 0x16125(1)'s pixel: u6_panel_refresh */
void Event::u6_pp_mouse_stats(sint16 x, sint16 y) {
  const int b = u6_panel_mouse_button(x, y, NULL);
  if (b < 0)
    return;
  const bool mapf = !u6_prompt_no_cursor && map_window->get_show_cursor();
  u6_pp_stats_button(b);
  if (mapf && b != 1)
    u6_pp_map_on(false);
}

/* [U6 orig] plan 109 §513 PB-4b-4b-4: a fresh press on the party list (04C0 0x91) - 0x15D54 R2 -> 0x1585F (IDA 0x1585F-0x158F6): y <= 0x18
 * 0; x > 0xC0 -> 0x90 with B6B3 = ((y - 0x1C) sar 4) + 07CC, x > 0xB0 -> 0x92 with B6B3 = ((y - 0x18) sar 4) + 07CC - the code kept only
 * while 8E50 > B6B3 (signed; B6B3 stays written either way; y 0x19-0x1B in the names: 07CC - 1, so -1 with 07CC 0 and 04B3 kept);
 * x <= 0xB0: y < 0x28 with 07CC != 0 -> 0x93, y >= 0x58 with 07CC < 8E50 - 5 -> 0x94; else 0 (no 0x15747 for 0x91). 0x17099:
 * 0x90 / 0x92 0x1713C / 0x17154 (04C0, B6B3 >= 0 -> 04B3, 033A: the 0x92 one is the list's F-key path u6_pp_panel_key(-1, n)), 0x93 /
 * 0x94 0x1718D / 0x17193 (07CC -/+ 1, 033A, as '-' / '+'). No code writes 0492: the map focus stays */
void Event::u6_pp_mouse_list(sint16 x, sint16 y) {
  PartyView *pv = view_manager->get_party_view();
  ActorView *av = view_manager->get_actor_view();
  if (!pv || !av)
    return;
  const U6PartyHit hit = u6_panel_mouse_list(x, y, pv->u6_row_offset(), game->get_party()->get_party_size());
  const bool mapf = !u6_prompt_no_cursor && map_window->get_show_cursor();
  if (hit.write_row)
    u6_pick_rec = hit.row;
  const int code = hit.code;
  if (!code)
    return;
  if (code == 0x92)
    u6_pp_panel_key(-1, u6_pick_rec);
  else if (code == 0x90) {
    if (u6_raw_view((View *) av) && view_manager->u6_033a_pending())
      view_manager->u6_panel_refresh();
  } else {
    pv->u6_raw_scroll(code == 0x94 ? 1 : -1); // (0x17193 / 0x1718D: 07CC +- 1, 033A)
    view_manager->u6_set_033a();
    view_manager->u6_panel_refresh();
  }
  if (mapf)
    u6_pp_map_on(false);
}

/* plan 109 §513 PB-4b-4a: a release discarded while an effect runs (Game::update_once) ends the hook's ownership of its button */
void Event::u6_pp_mouse_discarded(const SDL_Event *e) {
  if ((e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP)
      && e->button.button < 8)
    u6_use_read_mouse_own &= (uint8) ~(1u << e->button.button);
  if (e->type == SDL_MOUSEBUTTONUP && e->button.button < 8)
    u6_pp_mouse_own &= (uint8) ~(1u << e->button.button);
}

/* [U6 orig] plan 109 §513 PB-4a: Pickpocket's object read (0x243A9: 0492 = 2, the inventory cursor; 0x17099 with 04BE = 1).
 * The cursor shown: ESC / space -> 16399.c 377-379: 0x16125(0) (0x15747 at the cell: B6B3 = its record or -1), 0492 = 0, the read goes
 * on; no cursor: TAB -> 16399.c 89-93 (04C0 0x92: 0492 = 2, the cursor again), ESC / space -> returned (not 0x8E: "nothing", then
 * 24235.c 64-79 test B6B3 as committed - a record under the cursor is stolen, the original's bug chain).
 * PB-4b-1: every other key the read returns (16399.c 239-375 -> 27A9, no panel key -> 0x17099: a code outside 0x90..0xA9) - with
 * the cursor (InventoryView passed it: not a direction / Enter / TAB) letters, digits, Backspace ...; without it Enter and
 * the directions too - ends the read the same way, no erase (B6B3 = the last commit: a direction's departed cell, ESC's, or
 * the victim). The panel's own keys (16399.c 384-436): '+', '-', '`', '~', F1.. under 8E50 - PB-4b-2a, u6_pp_panel_key; '*'
 * and the stats panel's keys - PB-4b-2b-1, u6_pp_star / u6_pp_stats_enter; '/', F10 (0x91) and the party list's keys -
 * PB-4b-2c, u6_pp_party; TAB and the map focus (0492 1) - PB-4b-3a, u6_pp_map_on / u6_pp_map_tab; its Enter / 'C' / digits -
 * PB-4b-3b; its panel keys - PB-4b-3c */
bool Event::u6_pp_key(const SDL_Event *event) {
  ActionKeyType kt = keybinder->GetActionKeyType(keybinder->get_ActionType(event->key.keysym));
  const SDL_Keycode sym = event->key.keysym.sym;
  const bool esc = kt == CANCEL_ACTION_KEY || sym == SDLK_ESCAPE || sym == SDLK_SPACE; // (0x1B / 0x20: 16399.c 239)
  InventoryView *iv = view_manager->get_inventory_view();
  // (the panel keys as u6_cast_list's: F1.. unmodified only, 0x13B + n; the characters by u6_key_ascii)
  const int fkey = (sym >= SDLK_F1 && sym <= SDLK_F10 && !(event->key.keysym.mod & (KMOD_SHIFT | KMOD_CTRL))) ? (int) (sym - SDLK_F1) : -1;
  const int ch = (sym >= SDLK_F1 && sym <= SDLK_F10) ? -1 : u6_key_ascii(event);
  // (a shifted printable non-letter key without its text - maybe '*' / '+' / '~' - counts as one: not modelled; a shifted
  // letter is a capital, returned; space / ESC stay 16399.c 239's)
  const bool shifted = !esc && ch < 0 && (event->key.keysym.mod & KMOD_SHIFT) && sym > 0x20 && sym <= 0x7E
                       && !(sym >= SDLK_a && sym <= SDLK_z);
  const bool panel = ch == '*' || ch == '/' || ch == '+' || ch == '-' || ch == '`' || ch == '~' || fkey == 9
                     || (fkey >= 0 && fkey < game->get_party()->get_party_size()) || shifted;
  // [U6 orig] PB-4b-2b-1: '*' switches the victim's inventory and 04B3's stats (u6_pp_star); on the stats panel (04C0 0x90,
  // 16399.c 397-417) '`' / '~' are no panel keys - returned; '/' / F10 -> 0x91 (u6_pp_party); TAB -> the map cursor (PB-4b-3a); with its
  // cursor ESC / space erase it (0x16125(0): -1), 0492 = 0, the read goes on; any other key returned
  ActorView *av = view_manager->get_actor_view();
  const bool stats = av && view_manager->u6_logical_view() == (View *) av;
  // [U6 orig] PB-4b-3a: the map focus (0492 1: a panel TAB, 16399.c 231-233, or a no-cursor TAB on the stats / the list, 89-104).
  // TAB -> 16399.c 216-230: 0492 = 2, with 04C0 != 0x92 04B3 = 2C54 (0 aboard), 04C0 = 0x92, 033A, 0x13A67 (E70D: the victim),
  // then 0x16125(1) (u6_pp_map_tab); ESC / space -> 16399.c 377-379 (0x16125(0) draws nothing with 0492 1), 0492 = 0, the read
  // goes on; a direction -> 16399.c 268-290 the cursor moved, no pick word (Event::move: INPUT_MODE's range 7 from the player
  // for the view's 0..10 / 0495 test - recorded); Enter, 'C' (04C2 0x82), '1'.. (16399.c 108-117 / 241-253 / 357-374: 0x8E with
  // the square's / member's picks) - PB-4b-3b; the panel keys (27A9 with 0492 1) - PB-4b-3c: as with 0492 0, the map focus kept
  // ('/' / F10: 0492 0); any other key returned
  if (!u6_prompt_no_cursor && map_window->get_show_cursor()) {
    if (kt == TOGGLE_CURSOR_KEY) {
      u6_pp_map_tab();
      return true;
    }
    if (esc) {
      map_window->set_show_cursor(false);
      u6_prompt_no_cursor = true;
      return true;
    }
    if (kt >= WEST_KEY && kt <= SOUTH_WEST_KEY)
      return false; // (the keypad with NumLock too: 39C2C.c 39-46 returns scans 0x47..0x51 other than '-' / '+' as 0x100 + scan, 16399.c 268: 0x80)
    const int msize = game->get_party()->get_party_size();
    // [U6 orig] PB-4b-3b: Enter, or 'C' (16399.c 108-117: 04C2 0x82 with 0492 1; 'c' upper-cased by 0x3CE63, 16399.c 69-70) -> 16399.c 241-253:
    // 04BE 1 skips 0497 / 0xA9, 0492 = 0, B6A3 / B6A5 = 0493 / 0494 << 4, 0x15747 (15747.c: B6AF / B6B1 the square, B6B3 = 0x2B8E1's
    // record when E567 / D7F5 show one, else -1 and B6DF) -> 0x8E; a digit '1'.. (ch - '1' < 8E50; 16399.c 357-374) -> B6DF 0,
    // 0492 = 0, B6B3 = roster[n], B6AF / B6B1 its square (aboard 2C56 / 2C58) -> 0x8E. The read ends as an owner-icon pick
    // (u6_pp_map_end: Cast's MAPCOORD resume - cancelAction would clear B6AF / B6B1); 24235.c 59-79: the name, "No effect"
    // (an actor, -1, or a map record: flags & 0x18 == 0, 199FF.c 57-58)
    if (kt == DO_ACTION_KEY || sym == SDLK_RETURN || sym == SDLK_KP_ENTER || ch == 'C' || ch == 'c') {
      const MapCoord c = map_window->get_cursorCoord();
      uint16 ecx, ecy; // (0493 / 0494 count from 2C56 - 5 / 2C58 - 5, the 11x11 view - spell_target's frame - not nuvie's window)
      map_window->u6_effect_centre(ecx, ecy);
      u6_cursor_px = (sint16) (16 * WRAPPED_COORD(c.x - ((int) ecx - 5), c.z));
      u6_cursor_py = (sint16) (16 * (c.y - ((int) ecy - 5)));
      u6_pp_ok = u6_map_pick_rec(c.x, c.y, c.z); // (a new B6B3 whole; false: not modelled - the model off / busy / outside 11x11)
      u6_set_pick(c.x, c.y);
      u6_pp_8e = true;
      u6_pp_map_end(c, NULL);
      return true;
    }
    if (ch > '0' && ch - '1' < msize) {
      Actor *m = game->get_party()->get_actor((uint8) (ch - '1'));
      if (m) {
        const MapCoord l = player->u6_aboard() ? u6_centre_loc() : m->get_location();
        u6_pick_dark = 0;
        u6_pick_rec = m->get_actor_num();
        u6_set_pick(l.x, l.y);
        u6_pp_8e = true;
        u6_pp_ok = true;
        u6_pp_map_end(l, m);
        return true;
      }
    }
    // (the panel keys of 04C0's view only, 16399.c 384-434: on the stats '`' / '~', on the list '/', '*', '`', '~', F10 under
    // 10 members and '+' / '-' out of range are returned keys there too)
    PartyView *mpv = view_manager->get_party_view();
    const bool on_list = mpv && view_manager->u6_logical_view() == (View *) mpv, fk = fkey >= 0 && fkey < msize;
    const bool live_panel = on_list ? (ch == '+' && (int) mpv->u6_row_offset() < msize - 5) || (ch == '-' && mpv->u6_row_offset() != 0) || fk
                                    : ch == '*' || ch == '/' || fkey == 9 || ch == '+' || ch == '-' || fk || (!stats && (ch == '`' || ch == '~'));
    // [U6 orig] PB-4b-3c: a panel key of 04C0's view (27A9 as with 0492 0) -> 0x17099's code ('`' / '~' on the inventory: 0x1595D inside
    // 0x16399, 16399.c 392-396, the key dropped at 454-455); only 0x91 writes 0492 (0x17134: 0),
    // 0x13A67's 0x16125(1) draws nothing with 0492 1 and the map redraw keeps the cursor at 0493 / 0494 (1297E.c 62-76): the panel
    // changes as in the no-cursor focus (PB-4b-2a / 2b-1 / 2c) and the map focus stays; '/' / F10 -> the list, 0492 0
    if (live_panel && !shifted) {
      if (on_list) {
        if (fk)
          u6_pp_panel_key(-1, fkey); // (0x92: the victim's inventory, E70D)
        else {
          mpv->u6_raw_scroll(ch == '+' ? 1 : -1); // (0x94 / 0x93: 07CC +- 1, 033A)
          view_manager->u6_set_033a();
          view_manager->u6_panel_refresh();
        }
      } else if (ch == '*')
        u6_pp_star();
      else if (ch == '/' || fkey == 9) {
        u6_pp_party(); // (u6_raw_party_view: the map cursor hidden, no cursor - 0492 0)
        return true;
      } else
        u6_pp_panel_key(ch, fkey);
      u6_pp_map_on(false); // (0492 1 kept: the map cursor where it stands)
      return true;
    }
    if (shifted)
      u6_pp_ok = false; // (a shifted key without its text: not modelled)
    cancelAction(); // returned with the map cursor drawn
    return true;
  }
  // [U6 orig] PB-4b-2c: the party list (04C0 0x91, 0492 0 - u6_pp_party), 16399.c 420-434: '+' with 07CC < 8E50 - 5 -> 0x94,
  // '-' with 07CC != 0 -> 0x93 (the list scrolled, the read goes on); F1.. (n < 8E50) -> B6B3 = n, 0x92 (0x17154: the victim's
  // inventory again through E70D, no cursor); TAB -> 0492 = 1, the map cursor centred (16399.c 89-104: PB-4b-3a); any
  // other key - '/', F10, '*', '`', '~', ESC, Enter, the directions, '+' / '-' out of range - returned (B6B3 as it stands)
  PartyView *pv = view_manager->get_party_view();
  if (pv && view_manager->u6_logical_view() == (View *) pv) {
    const int size = game->get_party()->get_party_size(), top = (int) pv->u6_row_offset();
    if ((ch == '+' && top < size - 5) || (ch == '-' && top != 0)) {
      pv->u6_raw_scroll(ch == '+' ? 1 : -1); // (0x17193 / 0x1718D: 07CC +- 1, 033A)
      view_manager->u6_set_033a();
      view_manager->u6_panel_refresh();
    } else if (fkey >= 0 && fkey < size)
      u6_pp_panel_key(-1, fkey);
    else if (kt == TOGGLE_CURSOR_KEY)
      u6_pp_map_on(true); // (PB-4b-3a: 16399.c 89-104 - 04C0 0x91: 0492 = 1, 0493 = 0494 = 5, 0495 = 7)
    else {
      u6_prompt_no_cursor = false;
      cancelAction(); // returned
    }
    return true;
  }
  if (ch == '*') {
    u6_pp_star();
    return true;
  }
  if (ch == '/' || fkey == 9) { // [U6 orig] PB-4b-2c: 16399.c 389 / 404 - 0x91 from the inventory or the stats panel, either focus
    u6_pp_party();
    return true;
  }
  if (stats && (ch == '`' || ch == '~')) {
    cancelAction(); // (returned: B6B3 as it stands)
    return true;
  }
  if (stats && kt == TOGGLE_CURSOR_KEY && av->get_show_cursor() && !u6_prompt_no_cursor) {
    // [U6 orig] PB-4b-3a: 16399.c 231-233 - 0x16125(0) at the button (B6B3 = B6AF = B6B1 = -1), 0492 = 1: the map cursor where it is
    u6_panel_cursor_erase();
    if (iv) iv->u6_cursor_set_0499(av->u6_cursor_button(), 3); // (the shared pair, as ESC's)
    av->set_show_cursor(false);
    u6_pp_map_on(false);
    return true;
  }
  if (stats && kt == TOGGLE_CURSOR_KEY) {
    u6_pp_map_on(true); // (PB-4b-3a: no cursor - 16399.c 89-104, 04C0 0x90: 0492 = 1, the cursor centred)
    return true;
  }
  if (stats && av->get_show_cursor() && !u6_prompt_no_cursor && !panel) {
    if (esc) {
      u6_panel_cursor_erase(); // 0x16125(0) at the button: B6B3 = B6AF = B6B1 = -1 (S14b-4)
      if (iv) iv->u6_cursor_set_0499(av->u6_cursor_button(), 3); // (0499 / 049A = button, 3: the shared pair, for a later TAB)
      av->set_show_cursor(false);
      if (iv && gui->get_focused_widget() == iv)
        iv->release_focus();
      input.select_from_inventory = false;
      u6_prompt_no_cursor = true;
      return true;
    }
    cancelAction(); // returned with the stats cursor drawn
    return true;
  }
  // [U6 orig] PB-4b-2a: '+' / '-' / F1.. / '`' / '~' in either focus - the read goes on (u6_pp_panel_key)
  if (ch == '+' || ch == '-' || ch == '`' || ch == '~' || (fkey >= 0 && fkey != 9 && fkey < game->get_party()->get_party_size())) {
    u6_pp_panel_key(ch, fkey);
    return true;
  }
  if (kt == TOGGLE_CURSOR_KEY && !u6_prompt_no_cursor && iv && !iv->get_show_cursor() && view_manager->get_current_view() == iv) {
    u6_pp_map_on(false); // [U6 orig] PB-4b-3a: 16399.c 231-233 (InventoryView::KeyDown committed the cell, 0x16125(0))
    return true;
  }
  if (!u6_prompt_no_cursor) {
    if (!esc && !panel && kt != TOGGLE_CURSOR_KEY && iv && iv->get_show_cursor()) {
      cancelAction(); // returned with the cursor drawn (PB-4b-1): the script resumes with nil, B6B3 as committed
      return true;
    }
    if (!esc || !iv || !iv->get_show_cursor())
      return false;
    int r, x, y;
    if (u6_panel_cursor_values(r, x, y))
      u6_panel_cursor_commit(r, x, y);
    else
      u6_pp_ok = false; // (the cell's record unknown to the model)
    u6_oob_icon_restore();
    iv->set_show_cursor(false);
    map_window->set_show_cursor(false);
    if (gui->get_focused_widget() == iv)
      iv->release_focus();
    input.select_from_inventory = false;
    u6_prompt_no_cursor = true;
    return true;
  }
  if (kt == TOGGLE_CURSOR_KEY && iv && view_manager->get_current_view() == iv) {
    u6_seed_cell();
    map_window->centerCursor(); // [U6 orig] PB-4b-3a: 16399.c 98-101 - 0493 = 0494 = 5 (the map cursor not shown)
    u6_prompt_no_cursor = false;
    iv->set_show_cursor(true);
    iv->grab_focus();
    input.select_from_inventory = true;
    u6_panel_pixel();
    u6_magic_focus_token = gui->input_focus_generation(); // (the prompt's finish releases the re-grabbed focus)
    return true;
  }
  u6_prompt_no_cursor = false;
  if (panel || kt == TOGGLE_CURSOR_KEY)
    u6_pp_ok = false; // (PB-4b-2; TAB outside the inventory view: not modelled)
  cancelAction(); // returned: the script resumes with nil
  return true;
}

/* [U6 orig] plan 109 §513 PB-4b-2a: the panel keys of Pickpocket's read that keep its panel (16399.c 384-436 -> 0x17099, then
 * 0x13A67): '+' / '-' -> 0x99 / 0x9A (0x17178 / 0x1715C: 04B3 +- 1 in bounds, 033A, B6B3 = FFFF); F1.. (n < 8E50) -> B6B3 = n,
 * 0x92 (0x17154: 04B3 = B6B3, 033A); 0x13A67 -> 0x1E2B5 (with E70D set its E709 = E70D: the victim's grid and doll again,
 * 1E2B5.c 44-52; 04B3 only for the combat line) and 0x16125(1) the cursor
 * at 0499 / 049A (with 0492 2). '`' / '~' -> 0x1595D at 0xF8, 0x60 (1595D.c 14-15 / 87-104): roster[04B3]'s combat mode
 * stepped (04B3 0: nothing), the key dropped. EBB5 stays 1 through the read: the refresh's E70D display keeps the prompt's
 * pickpocket flags (InventoryView::u6_pp_view_restore) */
void Event::u6_pp_panel_key(int ch, int fkey) {
  InventoryView *iv = view_manager->get_inventory_view();
  if (!iv)
    return;
  if (ch == '`' || ch == '~') {
    u6_cursor_px = 0xF8; // [U6 orig] PB-4b-3c: 16399.c 392-394 - B6A3 / B6A5 = 0xF8 / 0x60 (the combat icon) before 0x1595D
    u6_cursor_py = 0x60;
    iv->simulate_CB_callback(); // (the combat button: cur_party_member = 04B3)
    return;
  }
  ActorView *av = view_manager->get_actor_view();
  const bool stats = av && view_manager->u6_logical_view() == (View *) av; // (PB-4b-2b-1: F1.. -> B6B3 = n, 0x90 there, 16399.c 416-419)
  const bool shown = stats && av->get_show_cursor();
  if (ch == '+' || ch == '-')
    u6_raw_member(ch == '+' ? 1 : -1);
  else {
    u6_pick_rec = fkey;
    u6_raw_view(stats ? (View *) av : (View *) iv);
  }
  if (view_manager->u6_033a_pending()) {
    const int b = shown ? av->u6_cursor_button() : 0;
    view_manager->u6_panel_refresh();
    if (stats) {
      if (shown) u6_read_panel_cursor_show(b, 3); // (0x16125(1): the stats cursor at its button again)
    } else
      iv->u6_pp_view_restore();
  }
}

/* [U6 orig] plan 109 §513 PB-4b-2b-1: '*' in Pickpocket's read (16399.c 385-388 / 398-402): B6B3 = FFFF and 0x90 from the
 * inventory, 0x92 from the stats panel -> 0x1713C / 0x17154 (B6B3 < 0: 04B3 kept), 033A -> 0x13A67: 0x1D4DA(04B3) - the
 * member's stats, no E70D - or 0x1E2B5 - E70D's victim again (1E2B5.c 44-52) -, then 0x16125(1): with 0492 2 on the stats
 * panel 049A = 3, 0499 <= 3 (16125.c 27-32), back in the inventory that command-row cell; with 0492 0 nothing drawn */
void Event::u6_pp_star() {
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  if (!iv || !av)
    return;
  const bool stats = view_manager->u6_logical_view() == (View *) av;
  const bool shown = !u6_prompt_no_cursor && (stats ? av->get_show_cursor() : iv->get_show_cursor());
  int c = 0, r = 3;
  if (stats) c = av->u6_cursor_button();
  else iv->u6_cursor_0499(c, r);
  u6_pick_rec = -1;
  if (!u6_raw_view(stats ? (View *) iv : (View *) av))
    return;
  view_manager->u6_panel_refresh();
  if (stats)
    iv->u6_pp_view_restore();
  if (shown) {
    u6_read_panel_cursor_show(c > 3 && !stats ? 3 : c, 3);
    if (stats) { // (the view switch released the inventory's focus - ViewManager::set_current_view: the prompt's again)
      iv->grab_focus();
      input.select_from_inventory = true;
      u6_magic_focus_token = gui->input_focus_generation();
    }
  } else {
    iv->set_show_cursor(false);
    av->set_show_cursor(false);
  }
}

/* [U6 orig] plan 109 §513 PB-4b-2b-1: the stats cursor's Enter in Pickpocket's read - 0x16125(2), then 0x158F7 by button:
 * 0 0x9A, 1 0x91 (the party list: u6_pp_party), 2 0x92 with B6B3 = FFFF ('*'), 3 0x99 - never 0, so no 0x8E (16399.c 255-262) */
void Event::u6_pp_stats_enter() {
  ActorView *av = view_manager->get_actor_view();
  u6_panel_pixel(true);
  if (av)
    u6_pp_stats_button(av->u6_cursor_button());
}

/* [U6 orig] plan 109 §513 PB-4b-4b-3: 0x158F7's code for the stats button b (0..3 = x 0xB0 / 0xC0 / 0xD0 / 0xE0) done by 0x17099 - the
 * cursor's Enter and the mouse (u6_pp_mouse_stats) share it */
void Event::u6_pp_stats_button(int b) {
  if (b == 2)
    u6_pp_star();
  else if (b == 0 || b == 3)
    u6_pp_panel_key(b == 3 ? '+' : '-', -1);
  else
    u6_pp_party(); // (0x91: the party list - PB-4b-2c)
}

/* [U6 orig] plan 109 §513 PB-4b-2b-2: Enter on the victim's command row in Pickpocket's read (0492 2, 04C0 0x92, 049A 3: first
 * placed by '*' twice or left there before the Cast; EBB5 keeps the directions off it - u6_cursor_move; E70D's 0x1E2B5 draws no
 * icons). 16399.c 255-264: 0x16125(2) (B6A3 = 0xB0 + 0499 * 0x10, B6A5 = 0x58), 0x1595D (1595D.c 66-84): 0 0x9A, 1 0x91, 2 0x90
 * with B6B3 = FFFF, 3 0x99 - through 27A9 unchanged to 0x17099, as the keys '-' / '/' / '*' / '+'; 4: 04B3 != 0 roster[04B3]'s
 * combat mode stepped (1595D.c 14-15 / 86-105), 0; 04B3 0 -> 0. A 0 with 04BE 1 -> 0x15747 at (0xF0, 0x58): B6AF = B6B1 = -1,
 * 0x1E4B7 / 0x1E55E miss (B6B3 = FFFF), B6DF = 0, 0 - no 0x8E, the read goes on with the cursor drawn */
void Event::u6_pp_row_enter(int x) {
  InventoryView *iv = view_manager->get_inventory_view();
  if (!iv)
    return;
  if (x == 2)
    u6_pp_star();
  else if (x == 0 || x == 3)
    u6_pp_panel_key(x == 3 ? '+' : '-', -1);
  else if (x == 4) {
    iv->simulate_CB_callback(); // (cur_party_member = 04B3; 0: nothing)
    u6_pick_rec = -1; u6_pick_x = -1; u6_pick_y = -1; u6_pick_dark = 0; // (0x15747 at 0xF0, 0x58)
  } else
    u6_pp_party(); // (0x91: the party list - PB-4b-2c)
}

/* [U6 orig] plan 109 §513 PB-4b-2c: 0x91 in Pickpocket's read ('/' / F10 on the inventory or the stats panel, the stats button 1,
 * the victim's row icon 1): 0x17134 0492 = 0, 0x171B7 04C0 = 0x91, 04B3 = 0, 033A -> 0x13A67 the party list (07CC kept); no
 * 0x16125(0) - B6B3 / B6AF / B6B1 stay, the shared 0499 / 049A stay (a drawn stats cursor wrote (button, 3): 16125.c 27-32);
 * the read goes on with no cursor, E70D / EBB5 kept (the list's keys: u6_pp_key) */
void Event::u6_pp_party() {
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  if (!iv || !av)
    return;
  if (view_manager->u6_logical_view() == (View *) av && av->get_show_cursor() && !u6_prompt_no_cursor)
    iv->u6_cursor_set_0499(av->u6_cursor_button(), 3);
  av->set_show_cursor(false);
  iv->set_show_cursor(false);
  u6_raw_party_view(); // (u6_prompt_hide_cursor: no commit, the focus released, select_from_inventory false)
  view_manager->u6_panel_refresh();
}

/* [U6 orig] plan 109 §513 PB-4b-3a: 0492 = 1 in Pickpocket's read - the map cursor shown, the inventory focus released;
 * centre: the no-cursor TAB (16399.c 98-101: 0493 = 0494 = 5, 0495 = 7); else where it stands (a panel TAB keeps 0493 / 0494) */
void Event::u6_pp_map_on(bool centre) {
  InventoryView *iv = view_manager->get_inventory_view();
  if (iv && gui->get_focused_widget() == iv)
    iv->release_focus();
  input.select_from_inventory = false;
  u6_prompt_no_cursor = false;
  if (centre) {
    u6_seed_cell();
    map_window->centerCursor();
  }
  map_window->set_show_cursor(true); // (also hides the panel cursors)
}

/* [U6 orig] plan 109 §513 PB-4b-3a: TAB in the map focus (16399.c 216-230): 0492 = 2; 04C0 != 0x92 -> 04B3 = 2C54 (0 aboard),
 * 04C0 = 0x92, 033A, 0x13A67 (2CC3's solo slot over 04B3; 0x1E2B5: E70D's victim); 0x16125(1) - the inventory cursor at 0499 / 049A */
void Event::u6_pp_map_tab() {
  InventoryView *iv = view_manager->get_inventory_view();
  if (!iv)
    return;
  map_window->set_show_cursor(false);
  map_window->set_show_use_cursor(false);
  if (view_manager->u6_logical_view() != (View *) iv) {
    const int size = game->get_party()->get_party_size();
    sint8 slot = player->u6_aboard() ? 0 : player->u6_selected_slot();
    const sint8 solo = player->u6_solo_member();
    if (solo >= 0 && solo < size)
      slot = solo;
    view_manager->set_current_view((View *) iv);
    if (slot >= 0) // (as ActionToggleCursor's map TAB, KeyActions.cpp)
      iv->set_party_member((uint8) slot);
    view_manager->u6_set_033a();
    view_manager->u6_panel_refresh();
    iv->u6_pp_view_restore();
  }
  u6_prompt_no_cursor = false;
  iv->set_show_cursor(true);
  iv->grab_focus();
  input.select_from_inventory = true;
  u6_panel_pixel();
  u6_magic_focus_token = gui->input_focus_generation(); // (the prompt's finish releases the re-grabbed focus)
}

/* plan 109 §513 PB-4b-1: a cursor move / TAB that could not commit its cell (0x16125(0) unknown to the model) leaves B6B3 stale:
 * Pickpocket's read result is not used then (the old path) */
void Event::u6_pp_unknown() {
  if (u6_pp_read())
    u6_pp_ok = false;
}

/* plan 109 §513 PB-4b-1: a modifier / lock key alone (no BIOS key; the list of u6_mdir_inv_key) */
bool Event::u6_modifier_only(SDL_Keycode sym) {
  return sym == SDLK_LSHIFT || sym == SDLK_RSHIFT || sym == SDLK_LCTRL || sym == SDLK_RCTRL || sym == SDLK_LALT || sym == SDLK_RALT
         || sym == SDLK_LGUI || sym == SDLK_RGUI || sym == SDLK_CAPSLOCK || sym == SDLK_NUMLOCKCLEAR || sym == SDLK_SCROLLLOCK
         || sym == SDLK_MODE;
}

void Event::u6_drop_location_raw() {
  const bool inv = input.select_from_inventory;
  endAction(); // INPUT -> DROP_MODE, as a selection does
  if (inv)
    u6_release_inv_focus();
  // [U6 orig] plan 109 §513 W6-1b-6a-2c-2: 30B6A.c 50-58 read B6AF / B6B1 whatever the key - after the latch they are the
  // stale words (only a Drop begun by the latch: nuvie's mouse grid / doll picks do not write them - recorded)
  if (u6_drop_latched && u6_pick_x != -1 && u6_pick_y != -1) {
    const MapCoord l((uint16) u6_pick_x, (uint16) u6_pick_y, player->get_actor()->get_z());
    u6_drop_target(&l);
  } else
    u6_drop_target(NULL);
}

// (the inventory widget's GUI focus released after the read's end - endAction hides its cursor only)
void Event::u6_release_inv_focus() {
  InventoryView *iv = view_manager->get_inventory_view();
  if (iv && gui->get_focused_widget() == iv)
    iv->release_focus();
  input.select_from_inventory = false;
}

bool Event::u6_drop_location_prompt() {
  return mode == INPUT_MODE && last_mode == DROP_MODE && drop_obj && u6_drop_active && !u6_drop_asking && !input.get_text;
}

/* [U6 orig] plan 109i-42 §220a: TAB with no cursor (ds:0492 == 0, no command) and a panel other than the inventory
 * (0x16D89): ds:0492 = 1, the cursor at the view centre (0493 = 0494 = 5), 0495 = 7 (every square of the 11 x 11 view is
 * within it, ds:196C), the sticky 0497 = 1. Here nuvie's EQUIP_MODE with cursor_mode: the directions move the cursor
 * (Event::move), Enter runs the right-click command at it or "what?" (doAction), space / ESC end it (cancelAction). */
void Event::u6_idle_map_cursor() {
  if (game->user_paused())
    return;
  map_window->set_looking(false); // as newAction
  map_window->set_walking(false);
  set_mode(EQUIP_MODE);
  game->set_mouse_pointer(1);
  moveCursorToMapWindow(); // select_from_inventory false, the inventory cursor hidden, the map cursor shown
  map_window->centerCursor();
  cursor_mode = true;
  u6_seed_cell();
}

bool Event::u6_hidden_attack_key(bool tab) {
  if (mode != ATTACK_MODE || !u6_attack_hidden_first)
    return false;
  if (game->user_paused())
    return true;
  if (tab) {
    // [U6 orig] 0x16DC9: open the map read at the centre with range 7 and sticky focus.
    u6_seed_cell();
    u6_place_cell();
    moveCursorToMapWindow();
    u6_attack_hidden_first = false;
  } else
    cancelAction(); // [U6 orig] 0x2DB6C: raw Enter uses the same rejection as 0x80.
  return true;
}

// [U6 orig] 0x16DCB-0x16DD6: TAB from focus 0, range 7 covers the whole map.
void Event::u6_seed_cell() {
  u6_store_cell(5, 5);
  u6_sdir_range = 7;
  u6_0497 = 1;
}

void Event::u6_store_cell(int cx, int cy) {
  u6_sdir_cx = cx;
  u6_sdir_cy = cy;
  u6_cell_known = true;
}

// [U6 orig] 0x16ACA-0x16B38: reject both coordinates together, B6D9 already set.
void Event::u6_move_cell(int dx, int dy) {
  const int nx = u6_sdir_cx + dx, ny = u6_sdir_cy + dy;
  if (nx < 0 || nx > 10 || ny < 0 || ny > 10)
    return;
  u6_sdir_cx = nx;
  u6_sdir_cy = ny;
  u6_place_cell();
  u6_cursor_screen();
}

/* [U6 orig] plan 129: 0x16B2C / 0x16D9B: a step of the map cursor that is taken, and a TAB that leaves a cursor, draw the view
 * (0x1297E(1): in the rain its 200 random numbers); a refused step and a panel's own cursor do not */
void Event::u6_cursor_screen() {
  if (game_type_u6() && U6ObjListBridge::get()->active() && map_window->get_interface() == INTERFACE_NORMAL)
    map_window->u6_effect_screen(1);
}

// the focus as shown: 1 the map cursor, 2 a panel's, 0 none (ds:0492)
int Event::u6_cursor_focus() {
  if (!game_type_u6())
    return 0;
  if (map_window->get_show_cursor() || map_window->get_show_use_cursor())
    return 1;
  InventoryView *iv = view_manager->get_inventory_view();
  ActorView *av = view_manager->get_actor_view();
  return (iv && iv->get_show_cursor()) || (av && av->get_show_cursor()) ? 2 : 0;
}

int Event::u6_tab_before(const SDL_Event *e) {
  if (!game_type_u6() || e->type != SDL_KEYDOWN)
    return -1;
  const bool tab = e->key.keysym.sym == SDLK_TAB && !(e->key.keysym.mod & (KMOD_SHIFT | KMOD_CTRL | KMOD_ALT | KMOD_GUI));
  return tab || keybinder->GetActionKeyType(keybinder->get_ActionType(e->key.keysym)) == TOGGLE_CURSOR_KEY ? u6_cursor_focus() : -1;
}

void Event::u6_tab_after(int before, unsigned screens) {
  if (before < 0 || screens != map_window->u6_screens) // (Peer's own TAB has drawn already)
    return;
  if (u6_cursor_focus() != 0) // (0x16DDF, 0x279B: any TAB that ends with a cursor, one the panel refuses too)
    u6_cursor_screen();
}

// [U6 orig] 0x16ACA-0x16B29: bounds first, then the signed range from the view centre.
void Event::u6_spell_step_cell(int dx, int dy, bool screen) {
  int cx, cy;
  map_window->u6_cursor_cell(cx, cy);
  const int nx = (u6_cell_known ? u6_sdir_cx : cx) + dx;
  const int ny = (u6_cell_known ? u6_sdir_cy : cy) + dy;
  if (nx < 0 || nx > 10 || ny < 0 || ny > 10
      || game->get_script()->call_get_combat_range(abs(nx - 5), abs(ny - 5)) > u6_sdir_range)
    return;
  map_window->moveCursorRelative(nx - cx, ny - cy);
  map_window->u6_cursor_cell(cx, cy);
  if (cx == nx && cy == ny) {
    u6_store_cell(cx, cy);
    if (screen)
      u6_cursor_screen();
  }
}

void Event::u6_place_cell() {
  map_window->centerCursor();
  map_window->moveCursorRelative(u6_sdir_cx - 5, u6_sdir_cy - 5);
}

static const char eventModeStrings[][17] = {
    "LOOK_MODE",
    "USE_MODE",
    "GET_MODE",
    "MOVE_MODE",
    "DROP_MODE",
    "TALK_MODE", /* finding an actor to talk to */
    "ATTACK_MODE",
    "PUSH_MODE",
    "REST_MODE",
    "CAST_MODE",
    "COMBAT_MODE", /* only used to cancel previous actions */
    "SPELL_MODE", //direct spell casting without spell select etc.
    "EQUIP_MODE",
    "WAIT_MODE", /* waiting for something, optionally display prompt when finished */
    "INPUT_MODE",
    "MULTIUSE_MODE",
    "KEYINPUT_MODE",
    "SCRIPT_MODE"
};

const char *Event::print_mode(EventMode mode) {
  return eventModeStrings[mode];
}

bool Event::can_target_icon() {
  if (mode == INPUT_MODE && (last_mode == TALK_MODE
      || last_mode == CAST_MODE || last_mode == SPELL_MODE
      || last_mode == LOOK_MODE || move_in_inventory
      || last_mode == USE_MODE || last_mode == REST_MODE))
    return true;
  else
    return false;
}

void Event::display_not_aboard_vehicle(bool show_prompt) {
  if (player->get_actor()->get_obj_n() == OBJ_U6_INFLATED_BALLOON)
    scroll->display_string("Not while aboard balloon!\n\n");
  else
    scroll->display_string("Not while aboard ship!\n\n");
  if (show_prompt)
    scroll->display_prompt();
}

bool Event::can_move_obj_between_actors(Obj *obj,
                                        Actor *src_actor,
                                        Actor *target_actor,
                                        bool display_name) // exchange inventory
{
  MapCoord from = src_actor->get_location();

  if (target_actor) {
    if (display_name) {
      scroll->display_string(target_actor == src_actor ? "yourself" : target_actor->get_name());
      scroll->display_string(".");
    }

    if (!target_actor->is_in_party() && target_actor != player->get_actor()) {
      scroll->display_string("\n\nOnly within the party!");
      return false;
    }

    if (game->using_hackmove())
      return true;
    if (player->is_in_vehicle()) {
      display_not_aboard_vehicle();
      return false;
    }

    if (target_actor == src_actor && obj->is_in_inventory())
      return true;

    MapCoord to = target_actor->get_location();

    if (!map_window->tile_is_black(from.x, from.y)
        && !map_window->tile_is_black(to.x, to.y)) {
      if (from.distance(to) < 5 || (map_window->get_interface() != INTERFACE_NORMAL
          && target_actor->is_onscreen() && src_actor->is_onscreen())) {
        if (game->get_script()->call_actor_get_obj(target_actor, obj))
          return true;
      } else
        scroll->display_string("\n\nOut of range!");
    } else
      scroll->display_string("\n\nBlocked!"); // original said Out of Range!
  } else
    scroll->display_string("\n\nnobody.");

  return false;
}

void Event::display_move_text(Actor *target_actor, Obj *obj) {
  scroll->display_string("Move-");
  scroll->display_string(obj_manager->look_obj(obj, OBJ_SHOW_PREFIX));
  if (game->get_game_type() == NUVIE_GAME_MD)
    scroll->display_string("\nWhere? ");
  else
    scroll->display_string(" To ");
  scroll->display_string(target_actor->get_name());
  scroll->display_string(".");
}

bool Event::can_get_to_actor(Actor *actor, uint16 x, uint16 y) // need the exact tile
{
  if (map_window->get_interface() == INTERFACE_IGNORE_BLOCK
      || player->get_actor() == actor)
    return true;

  LineTestResult lt;
  Map *map = game->get_game_map();
  MapCoord player_loc = player->get_actor()->get_location();

// FIXME false obj matches can occur (should be extremly rare)
  if (map->lineTest(player_loc.x, player_loc.y, x, y, player_loc.z, LT_HitUnpassable, lt)
      && (!lt.hitObj || lt.hitObj->quality != actor->get_actor_num())) // actor part
    return false;

  return true;
}

/* [U6 orig] 0x1E8B6 (plan 31): a readied lit torch is deleted, "\n" + "A torch burned out.\n" (2D32:01F3); obj is freed */
void Event::u6_burn_out_torch(Obj *obj, Actor *holder) {
  U6ObjListBridge *bridge = U6ObjListBridge::get();
  bridge->cmd_unready_torch_check(obj, holder);
  usecode->destroy_obj(obj, 0, false); // unreadies it, and takes the light off when lit
  map_window->updateBlacking();
  bridge->cmd_unready_torch_end(obj, true); // obj is freed: not read
  scroll->display_string("\nA torch burned out.\n"); // (after 0x1AC65)
}

/* [U6 orig] plan 112k R8: Drop 0x30B6A / Move 0x3151B run 0x1E8B6 on the picked readied record - the lit torch goes whoever holds it
 * (no party test there), in a transaction of the model as Unready's; the amulet's text and a cut record's stand-in: the usecode */
void Event::u6_guard_1e8b6(Obj *obj) {
  Actor *holder = obj->get_actor_holding_obj();
  if (game_type_u6() && holder && obj->is_readied() && obj->obj_n == OBJ_U6_TORCH && obj->frame_n == 1
      && U6ObjListBridge::get()->cut_rec(obj) < 0)
    u6_burn_out_torch(obj, holder);
  else
    usecode->ready_obj(obj, holder);
}

bool Event::select_view_obj(Obj *obj, Actor *actor, const MapCoord *use_square) {
  // [U6 orig] §220o: an inventory / doll pick (0x15821: both -1, then 0x1E50A the cell, 0x1E57C.. the doll slot; B6B1 -1)
  u6_set_pick(use_square && use_square->y == 0xFFFF ? (int)use_square->x : 0, -1);
  if ((last_mode == CAST_MODE || last_mode == SPELL_MODE)
      && !magic->is_waiting_for_obj() && !magic->is_waiting_for_inventory_obj())
    cancelAction();
  else {
    if (!obj || push_actor != NULL)
      return false;
    if (usecode->cannot_unready(obj) && ((last_mode == DROP_MODE && drop_obj == NULL)
        || (last_mode == PUSH_MODE && push_obj == NULL))) {
      if (game_type_u6() && U6ObjListBridge::get()->active() && U6ObjListBridge::get()->obj_record(obj) >= 0)
        u6_pick_rec = U6ObjListBridge::get()->obj_record(obj); // [U6 orig] plan 112k R8: the read's B6B3, as select_obj
      scroll->display_string(obj_manager->look_obj(obj, false));
      scroll->display_string("\n");
      u6_guard_1e8b6(obj);
      view_manager->u6_cache_count_shown(); // [U6 orig] plan 109 §513 C1a: the refusal's 0x1E272(E709) (30B6A.c 160, 3151B.c 120)
      view_manager->u6_e70f_1e272(); // (2b: the cells, 07CE corrected; no redraw - recorded)
      endAction(true);
      set_mode(MOVE_MODE);
    } else
      select_obj(obj, actor, use_square);
  }
  return true;
}

void Event::close_gumps() {
//	if(game->is_new_style())
  {
    view_manager->close_all_gumps();
  }
}

bool Event::dont_show_target_cursor() {
  if (do_not_show_target_cursor || push_actor)
    return true;
  else
    return false;
}

bool Event::input_really_needs_directon() {
  if ((input.get_direction && (map_window->get_interface() == INTERFACE_NORMAL || last_mode == CAST_MODE)) ||
      dont_show_target_cursor())
    return true;
  else
    return false;
}
