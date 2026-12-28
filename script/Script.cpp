/*
 *  Script.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Wed Aug 23 2006.
 *  Copyright (c) 2006. All rights reserved.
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
#include <stack>
#include <cassert>
#include <memory>
#include <new>
#include "nuvieDefs.h"
#include "NuvieIO.h"
#include "Configuration.h"
#include "U6misc.h"
#include "U6objects.h"

#include "Game.h"
#include "GameClock.h"
#include "EggManager.h"
#include "Effect.h"
#include "EffectManager.h"
#include "MsgScroll.h"
#include "TestInput.h" // (test only)
#include "FontManager.h"
#include "Player.h"
#include "U6Actor.h"
#include "Party.h"
#include "ActorManager.h"
#include "TileManager.h"
#include "ViewManager.h"
#include "SpellView.h"
#include "InventoryView.h"
#include "PartyView.h"
#include "InventoryWidget.h"
#include "ActorView.h"
#include "PortraitView.h"
#include "ContainerWidget.h"
#include "ContainerWidgetGump.h"
#include "ContainerViewGump.h"
#include "DollWidget.h"
#include "CommandBar.h"
#include "keybinding/KeyActions.h" // plan 109i-42 §194: the keyboard Attack for the self-test
#include "MapWindow.h"
#include "Background.h" // plan 109 §513 N12 (test op bg-show)
#include "GUI.h"
#include "SaveManager.h"
#include "U6ObjListBridge.h"
#include "U6DirtyRect.h"
#include "ConverseInterpret.h"
#include "Converse.h"
#include "TimedEvent.h"
#include "U6UseCode.h"
#include "Actor.h"
#include "Weather.h"
#include "UseCode.h"
#include "SoundManager.h"
#include "Console.h"
#include "Cursor.h"

#include "Script.h"
#include "ScriptActor.h"
#include "ScriptCutscene.h"
#include "Magic.h"
#include "TMXMap.h"

#include <math.h>
#include "U6Lib_n.h"
#include "U6DrvBlock.h"
#include "U6MusicDriver.h"

#include "lua.hpp"


///
// @module script
//

/***
An in-game object
@table Obj
@string[readonly] luatype This returns "obj"
@int x x position
@int y y position
@int z z position
@tparam[readonly] MapCoord| xyz The object's Location in a MapCoord table.
@int obj_n object number
@int frame_n frame number
@int quality
@int qty quantity
@string[readonly] name The object name from the 'look' table.
@string[readonly] look_string A printable look description
     a book
     an elephant
     5 torches
@bool[readonly] on_map Is the object on the map?
@bool[readonly] in_container Is the object in a container?
@field parent (Obj|Actor) The parent of this object. Either an object if this object is in a container. Or an Actor if this object is in an inventory.
@bool[readonly] readied Is this object readied in someone's inventory?
@bool[readonly] stackable Is this object able to be stacked together?
@number[readonly] weight The object's weight
@int[readonly] tile_num The tile number corresponding to the obj_n + frame_num values
@bool[readonly] getable Is this object getable by the player?
@bool ok_to_take Is it considered stealing if the player gets this object?
@int status Object status
@bool invisible Toggle object visibility
@bool[writeonly] temporary Toggle temporary status *writeonly*

 */

/***
A map coordinate
@table MapCoord
@int x
@int y
@int z 0 for the 1024x1024 surface level, 1..5 for the dungeon levels
 */

/***
An actor schedule entry
@table Schedule
@int day_of_week
@int worktype
@int x
@int y
@int z
 */

extern bool nscript_new_actor_var(lua_State *L, uint16 actor_num);

struct ScriptObjRef
{
   uint16 refcount;
   iAVLKey key;

   ScriptObjRef()
   {
      refcount = 0;
      key = -1;
   };
};

static iAVLTree *script_obj_list;

static iAVLKey get_iAVLKey(const void *item)
{
   return ((ScriptObjRef *)item)->key;
}

static NuvieIO *g_objlist_file = NULL;

// used for garbage collection.
//returns current object reference count. Or -1 on error.
static sint32 nscript_inc_obj_ref_count(Obj *obj);
static sint32 nscript_dec_obj_ref_count(Obj *obj);

bool nscript_get_location_from_args(lua_State *L, uint16 *x, uint16 *y, uint8 *z, int lua_stack_offset=1);
Obj *nscript_get_obj_from_args(lua_State *L, int lua_stack_offset);
extern Actor *nscript_get_actor_from_args(lua_State *L, int lua_stack_offset=1);

void nscript_new_obj_var(lua_State *L, Obj *obj);

inline bool nscript_obj_init_from_obj(lua_State *L, Obj *dst_obj);
inline bool nscript_obj_init_from_args(lua_State *L, int nargs, Obj *s_obj);
static int nscript_obj_newobj(lua_State *L);
int nscript_obj_new(lua_State *L, Obj *obj);
static int nscript_obj_gc(lua_State *L);
static int nscript_obj_get(lua_State *L);
static int nscript_obj_set(lua_State *L);
static int nscript_obj_movetomap(lua_State *L);
static int nscript_u6_telekinesis_move(lua_State *L);
static int nscript_u6_obj_type_weight(lua_State *L);
static int nscript_u6_spell_field(lua_State *L);
static int nscript_u6_spell_web(lua_State *L);
static int nscript_u6_spell_vanish(lua_State *L);
static int nscript_u6_spell_animate(lua_State *L);
static int nscript_u6_spell_reappear(lua_State *L);
static int nscript_u6_spell_dispel_field(lua_State *L);
static int nscript_u6_spell_effects(lua_State *L);
static int nscript_u6_armageddon(lua_State *L);
static int nscript_u6_party_one(lua_State *L);
static int nscript_u6_flight_effects(lua_State *L);
static int nscript_u6_flight_ready(lua_State *L);
static int nscript_u6_read_keeps_focus(lua_State *L);
static int nscript_u6_spell_trap(lua_State *L);
static int nscript_u6_spell_untrap(lua_State *L);
static int nscript_u6_spell_enchant(lua_State *L);
static int nscript_u6_odd_spell_words(lua_State *L);
static int nscript_u6_odd_spell_name(lua_State *L);
static int nscript_u6_spell_replicate(lua_State *L);
static int nscript_u6_create_food(lua_State *L);
static int nscript_obj_movetoinv(lua_State *L);
static int nscript_obj_movetocont(lua_State *L);
static int nscript_obj_use(lua_State *L);
static int nscript_obj_removefromengine(lua_State *L);

static int nscript_container_remove_obj(lua_State *L);

static const struct luaL_Reg nscript_objlib_f[] =
{
   { "new", nscript_obj_newobj },
   { "moveToMap", nscript_obj_movetomap },
   { "moveToInv", nscript_obj_movetoinv },
   { "moveToCont", nscript_obj_movetocont },
   { "removeFromCont", nscript_container_remove_obj },
   { "removeFromEngine", nscript_obj_removefromengine },
   { "use", nscript_obj_use },

   { NULL, NULL }
};
static const struct luaL_Reg nscript_objlib_m[] =
{
   { "__index", nscript_obj_get },
   { "__newindex", nscript_obj_set },
   { "__gc", nscript_obj_gc },
   { NULL, NULL }
};

static int nscript_u6link_gc(lua_State *L);

static const struct luaL_Reg nscript_u6linklib_m[] =
{
   { "__gc", nscript_u6link_gc },
   { NULL, NULL }
};

static int nscript_u6link_recursive_gc(lua_State *L);

static const struct luaL_Reg nscript_u6linkrecursivelib_m[] =
{
   { "__gc", nscript_u6link_recursive_gc },
   { NULL, NULL }
};

static int nscript_print(lua_State *L);
static int nscript_clear_scroll(lua_State *L);
static int nscript_display_prompt(lua_State *L);
//no longer used -- static int nscript_get_target(lua_State *L);
static int nscript_load(lua_State *L);

static int nscript_config_get_boolean_value(lua_State *L);
static int nscript_config_get_game_type(lua_State *L);
static int nscript_config_get_language(lua_State *L);

static int nscript_objlist_seek(lua_State *L);
static int nscript_u6_test_save(lua_State *L);
static int nscript_u6_f4c_a(lua_State *L);
static int nscript_u6_f4c_a_rec(lua_State *L);
static int nscript_u6_f4c_a_children(lua_State *L);
static int nscript_u6_f4c_a_child_vanish(lua_State *L);
static int nscript_u6_worn_children(lua_State *L);
static int nscript_u6_ring_screen(lua_State *L);
static int nscript_u6_f4c_a_slime_pos(lua_State *L);
static int nscript_u6_f4c_a_slime_can(lua_State *L);
static int nscript_u6_f4c_a_slime_copy(lua_State *L);
static int nscript_u6_slime_frames(lua_State *L);
static int nscript_u6_slime_stop(lua_State *L);
static int nscript_u6_sync_words(lua_State *L);
static int nscript_u6_obj_light(lua_State *L);
static int nscript_u6_record_xy(lua_State *L);
static int nscript_u6_spell_delete_obj(lua_State *L);
static int nscript_u6_slime_strip(lua_State *L);
static int nscript_u6_slime_first(lua_State *L);
static int nscript_u6_f4c_slime(lua_State *L);
static int nscript_u6_f4c_actor_free_n(lua_State *L);
static int nscript_u6_next_free_actor_none(lua_State *L);
static int nscript_u6_f4c_a_stop(lua_State *L);
static int nscript_u6_f4c_a_flags(lua_State *L);
static int nscript_u6_f4c_a_death_trial(lua_State *L);
static int nscript_u6_f4c_a_flags_clear(lua_State *L);
static int nscript_u6_test_load(lua_State *L);
static int nscript_u6_load_keeps_party(lua_State *L);
static int nscript_u6_shadow_active(lua_State *L);
static int nscript_u6_redraw_1df45(lua_State *L);
static int nscript_u6_set_033a(lua_State *L);
static int nscript_u6_idle_tick(lua_State *L); // plan 113m
static int nscript_u6_random(lua_State *L)
{
   if(U6ObjListBridge::get()->active()) U6ObjListBridge::get()->code_use(U6ObjListBridge::CodeFate::RANDOM);
   const int n = lua_gettop(L);
   lua_pushvalue(L, lua_upvalueindex(1)); lua_insert(L, 1);
   lua_call(L, n, 1);
   return 1;
}
static int nscript_u6_window_reset(lua_State *L); // plan 109 §513 C3-1b
static int nscript_u6_cache_count_actor(lua_State *L);
static int nscript_u6_pickpocket_carry_ok(lua_State *L);
static int nscript_u6_cache_fill_actor(lua_State *L);
static int nscript_u6_e70f_1e272(lua_State *L);
static int nscript_u6_draw_1e2b5(lua_State *L);
static int nscript_u6_target_given(lua_State *L);
static int nscript_u6_latent_pickpocket(lua_State *L);
static int nscript_u6_model_active(lua_State *L);
static int nscript_u6_cast_window(lua_State *L);
static int nscript_u6_selected_num(lua_State *L);
static int nscript_u6_window_sel(lua_State *L);
static int nscript_u6_is_aboard(lua_State *L);
static int nscript_u6_sched_takeover(lua_State *L);
static int nscript_u6_city_alarm(lua_State *L);
static int nscript_u6_sched_live(lua_State *L);
static int nscript_u6_full_redraw(lua_State *L);
static int nscript_u6_gather_avatar_death(lua_State *L);
static int nscript_u6_set_pick_rec(lua_State *L);
static int nscript_u6_music_select(lua_State *L);
static int nscript_u6_song_request(lua_State *L);
static int nscript_u6_resolve_pick_rec(lua_State *L);
static int nscript_u6_test_search(lua_State *L);
static int nscript_u6_test_player_step(lua_State *L);
static int nscript_u6_selftest_settle_load(lua_State *L);
static int nscript_u6_selftest_hit_rain(lua_State *L);
static int nscript_u6_selftest_sleep_graph(lua_State *L);
static int nscript_u6_selftest_effects(lua_State *L);
static int nscript_u6_test_use_actor(lua_State *L);
static int nscript_u6_test_converse_horse(lua_State *L);
static int nscript_u6_test_use_key(lua_State *L);
static int nscript_u6_test_window_open(lua_State *L);
static int nscript_u6_object_damage(lua_State *L);
static int nscript_u6_object_flash(lua_State *L);
static int nscript_u6_square_flash(lua_State *L);
static int nscript_u6_quake(lua_State *L);
static int nscript_u6_wing(lua_State *L);
static int nscript_u6_test_window_click(lua_State *L);
static int nscript_u6_test_crate_select(lua_State *L);
static int nscript_objlist_read1(lua_State *L);
static int nscript_objlist_write1(lua_State *L);
static int nscript_objlist_read2(lua_State *L);
static int nscript_objlist_write2(lua_State *L);

static int nscript_game_get_ui_style(lua_State *L);
static int nscript_player_get_name(lua_State *L);
static int nscript_player_get_gender(lua_State *L);
static int nscript_player_get_location(lua_State *L);
static int nscript_player_get_karma(lua_State *L);
static int nscript_player_set_karma(lua_State *L);
static int nscript_player_dec_alcohol(lua_State *L);
static int nscript_player_move(lua_State *L);
static int nscript_u6_selftest_move(lua_State *L);
static int nscript_u6_selftest_move_inv(lua_State *L);
static int nscript_u6_selftest_get(lua_State *L);
static int nscript_u6_selftest_use_at(lua_State *L);
static int nscript_u6_selftest_drag(lua_State *L);
static int nscript_u6_selftest_drag_map(lua_State *L);
static int nscript_u6_selftest_ready(lua_State *L);
static int nscript_u6_selftest_unready(lua_State *L);
static int nscript_u6_selftest_drop(lua_State *L);
static int nscript_u6_selftest_new_action(lua_State *L);
static int nscript_u6_selftest_spell_view(lua_State *L);
static int nscript_u6_selftest_attack_begin(lua_State *L);
static int nscript_u6_selftest_attack_at(lua_State *L);
static int nscript_u6_selftest_drag_map_obj(lua_State *L);
static int nscript_u6_selftest_press_dir(lua_State *L);
static int nscript_u6_selftest_move_click(lua_State *L);
static int nscript_u6_selftest_move_dir(lua_State *L);
static int nscript_u6_selftest_mouse_pointer(lua_State *L);
static int nscript_u6_selftest_mouse_walk(lua_State *L);
static int nscript_u6_selftest_rpress(lua_State *L);
static int nscript_u6_selftest_rsetup(lua_State *L);
static int nscript_u6_selftest_rstate(lua_State *L);
static int nscript_u6_selftest_walk(lua_State *L);
static int nscript_u6_selftest_walk_probe(lua_State *L);
static int nscript_u6_selftest_walk_set(lua_State *L);
static int nscript_u6_selftest_gui_key(lua_State *L);
static int nscript_u6_selftest_dir(lua_State *L);
static int nscript_u6_selftest_answer(lua_State *L);
static int nscript_u6_seance_talk(lua_State *L); // plan 109 §513 2b C3b
static int nscript_u6_selftest_use(lua_State *L);
static int nscript_player_set_actor(lua_State *L);
static int nscript_player_is_in_solo_mode(lua_State *L);

static int nscript_party_is_in_combat_mode(lua_State *L);
static int nscript_party_set_combat_mode(lua_State *L);
static int nscript_party_mode_reset(lua_State *L);
static int nscript_party_set_party_mode(lua_State *L);
static int nscript_party_u6_party_mode(lua_State *L);
static int nscript_party_u6_raise_selection(lua_State *L);
static int nscript_party_u6_arrest_aboard(lua_State *L);
static int nscript_u6_vehicle_untranslated(lua_State *L);
static int nscript_u6_ship_break(lua_State *L); // plan 130
static int nscript_party_u6_combat_entry(lua_State *L);
static int nscript_party_u6_control_fixup(lua_State *L);
static int nscript_party_move(lua_State *L);
static int nscript_party_use_entrance(lua_State *L);
static int nscript_party_get_size(lua_State *L);
static int nscript_party_get_member(lua_State *L);
static int nscript_party_update_leader(lua_State *L);
static int nscript_party_resurrect_dead_members(lua_State *L);
static int nscript_party_exit_vehicle(lua_State *L);
static int nscript_party_set_in_vehicle(lua_State *L);
static int nscript_party_is_in_vehicle(lua_State *L);
static int nscript_party_dismount_from_horses(lua_State *L);
static int nscript_party_show_all(lua_State *L);
static int nscript_party_hide_all(lua_State *L);

static int nscript_timer_set(lua_State *L);
static int nscript_timer_get(lua_State *L);
static int nscript_timer_update_all(lua_State *L);

static int nscript_clock_get_year(lua_State *L);
static int nscript_clock_get_month(lua_State *L);
static int nscript_clock_get_day(lua_State *L);
static int nscript_clock_get_minute(lua_State *L);
static int nscript_clock_get_hour(lua_State *L);
static int nscript_clock_inc(lua_State *L);
static int nscript_u6_ambient(lua_State *L);
static int nscript_u6_volcano(lua_State *L);
static int nscript_u6_explosion_chain(lua_State *L);
static int nscript_u6_vine_trail(lua_State *L);
static int nscript_u6_combat_obj_at(lua_State *L);
static int nscript_u6_latched_target(lua_State *L);
static int nscript_u6_attack_forget(lua_State *L);
static int nscript_u6_spell_target(lua_State *L);
static int nscript_u6_magic_select_loc(lua_State *L);
static int nscript_u6_tk_path(lua_State *L);
static int nscript_u6_attack_flight(lua_State *L);
static int nscript_u6_web_flight(lua_State *L);
static int nscript_u6_wind_flight(lua_State *L);
static int nscript_u6_fade(lua_State *L);
static int nscript_u6_explosion_source(lua_State *L);
static int nscript_u6_keg(lua_State *L);
static int nscript_u6_explosion_finish(lua_State *L);
static int nscript_u6_effects_flush(lua_State *L);
static int nscript_u6_view_light_turn(lua_State *L);
static int nscript_u6_standing_hazard(lua_State *L);
static int nscript_u6_effects_call_state(lua_State *L);
static int nscript_u6_effects_call_current(lua_State *L);

static int nscript_wind_set(lua_State *L);
static int nscript_wind_get(lua_State *L);
static int nscript_direction_set_reference(lua_State *L);
static int nscript_direction_last_input(lua_State *L);

static int nscript_input_select(lua_State *L);
static int nscript_input_select_integer(lua_State *L);

//obj manager
static int nscript_objs_at_loc(lua_State *L);
static int nscript_find_volcano_obj_near_player(lua_State *L);
static int nscript_map_get_obj(lua_State *L);
static int nscript_map_remove_obj(lua_State *L);
static int nscript_map_is_water(lua_State *L);
static int nscript_map_is_on_screen(lua_State *L);
static int nscript_map_get_impedence(lua_State *L);
static int nscript_map_get_tile_num(lua_State *L);
static int nscript_map_get_dmg_tile_num(lua_State *L);
static int nscript_map_line_test(lua_State *L);
static int nscript_map_line_hit_check(lua_State *L);
static int nscript_map_los_range_check(lua_State *L);

static int nscript_map_can_put_actor(lua_State *L);
static int nscript_map_can_put_obj(lua_State *L);
static int nscript_map_enable_temp_actor_cleaning(lua_State *L);

static int nscript_map_export_tmx_files(lua_State *L);

static int nscript_tileset_export(lua_State *L);

static int nscript_tile_get_flag(lua_State *L);
static int nscript_tile_get_description(lua_State *L);

static int nscript_anim_get_number_of_entries(lua_State *L);
static int nscript_anim_get_tile(lua_State *L);
static int nscript_anim_get_first_frame(lua_State *L);
static int nscript_anim_set_first_frame(lua_State *L);
static int nscript_anim_play(lua_State *L);
static int nscript_anim_stop(lua_State *L);

//Misc
static int nscript_new_hit_entities_tbl_var(lua_State *L, ProjectileEffect *effect);
static int nscript_quake_start(lua_State *L);
static int nscript_explosion_start(lua_State *L);
static int nscript_projectile_anim(lua_State *L);
static int nscript_projectile_anim_multi(lua_State *L);
static int nscript_hit_anim(lua_State *L);
static int nscript_usecode_look(lua_State *L);

static int nscript_fade_out(lua_State *L);
static int nscript_fade_in(lua_State *L);
static int nscript_fade_tile(lua_State *L);
static int nscript_black_fade_obj(lua_State *L);

static int nscript_xor_effect(lua_State *L);
static int nscript_xray_effect(lua_State *L);

static int nscript_peer_effect(lua_State *L);
static int nscript_wing_strike_effect(lua_State *L);
static int nscript_hail_storm_effect(lua_State *L);
static int nscript_wizard_eye_effect(lua_State *L);


static int nscript_play_end_sequence(lua_State *L);

static int nscript_play_sfx(lua_State *L);
static int nscript_is_god_mode_enabled(lua_State *L);
static int nscript_set_armageddon(lua_State *L);

static int nscript_mouse_cursor_show(lua_State *L);
static int nscript_mouse_cursor_set_pointer(lua_State *L);

static int nscript_wait(lua_State *L);

static int nscript_mapwindow_center_at_loc(lua_State *L);
static int nscript_mapwindow_get_loc(lua_State *L);
static int nscript_mapwindow_set_loc(lua_State *L);
static int nscript_mapwindow_set_enable_blacking(lua_State *L);
static int nscript_u6_view_step(lua_State *L);
static int nscript_u6_torch_burn(lua_State *L);
static int nscript_u6_view_centre_clear(lua_State *L);
static int nscript_u6_cache_origin(lua_State *L);
static int nscript_u6_obj_pool_free(lua_State *L);
static int nscript_u6_moon_update(lua_State *L);
static int nscript_u6_gate_travel(lua_State *L);
static int nscript_u6_wind_turn(lua_State *L);
static int nscript_u6_panel_hit(lua_State *L); // plan 113n
static int nscript_u6_construct_budget(lua_State *L);
static int nscript_u6_alias_a0aa_or(lua_State *L);
static int nscript_u6_view_centre(lua_State *L);
static int nscript_u6_area_first(lua_State *L);
static int nscript_u6_spell_can_place(lua_State *L);
static int nscript_u6_spell_move(lua_State *L);
static int nscript_u6_spell_unmake(lua_State *L);
static int nscript_u6_omon(lua_State *L);
static int nscript_u6_spell_stop(lua_State *L);
static int nscript_u6_status_sync(lua_State *L);
static int nscript_u6_actor_on_map(lua_State *L);
static int nscript_u6_actor_record_xy(lua_State *L);
static int nscript_u6_actor_record_xyz(lua_State *L);
static int nscript_u6_actor_at_record(lua_State *L);
static int nscript_u6_softlock_quit(lua_State *L);
static int nscript_u6_view_centre_state(lua_State *L);
static int nscript_u6_text_number(lua_State *L);
static int nscript_u6_look_count(lua_State *L);
static int nscript_u6_pickpocket_take(lua_State *L);
static int nscript_u6_pickpocket_guard(lua_State *L);
static int nscript_u6_pickpocket_end(lua_State *L);
static int nscript_u6_pickpocket_read(lua_State *L);
static int nscript_u6_look_weight(lua_State *L);
static int nscript_u6_look_rest(lua_State *L);
static int nscript_u6_obj_name(lua_State *L);

static int nscript_load_text_from_lzc(lua_State *L);

static int nscript_display_text_in_scroll_gump(lua_State *L);

static int nscript_lock_inventory_view(lua_State *L);
static int nscript_unlock_inventory_view(lua_State *L);

//Iterators
int nscript_u6llist_iter(lua_State *L);
int nscript_u6llist_iter_recursive(lua_State *L);
int nscript_party_iter(lua_State *L);

static int nscript_party(lua_State *L);
static int nscript_container(lua_State *L);
int nscript_init_u6link_iter(lua_State *L, U6LList *list, bool is_recursive);

static int nscript_find_obj(lua_State *L);
static int nscript_find_obj_from_area(lua_State *L);

Script *Script::script = NULL;

static int lua_error_handler(lua_State *L)
{
	//lua_getfield(L, LUA_GLOBALSINDEX, "debug");
	lua_getglobal(L, "debug");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return 1;
	}
	lua_getfield(L, -1, "traceback");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 2);
	lua_call(L, 2, 1);
	return 1;
}

static bool get_tbl_field_sint16(lua_State *L, const char *index, sint16 *field, int table_stack_offset = -2)
{
   lua_pushstring(L, index);
   lua_gettable(L, table_stack_offset);

   if(!lua_isnumber(L, -1))
      return false;

   *field = (sint16)lua_tonumber(L, -1);
   lua_pop(L, 1);
   return true;
}

static bool get_tbl_field_as_wrapped_coord(lua_State *L, const char *index, uint16 *field, uint8 map_level, int table_stack_offset = -2)
{
  sint16 coord;
  if(get_tbl_field_sint16(L,index,&coord, table_stack_offset) == false)
  {
    return false;
  }

  *field = wrap_signed_coord(coord, map_level);

  return true;
}

static bool get_tbl_field_uint16(lua_State *L, const char *index, uint16 *field, int table_stack_offset = -2)
{
   lua_pushstring(L, index);
   lua_gettable(L, table_stack_offset);

   if(!lua_isnumber(L, -1))
      return false;

   *field = (uint16)lua_tonumber(L, -1);
   lua_pop(L, 1);
   return true;
}

static bool get_tbl_field_uint8(lua_State *L, const char *index, uint8 *field, int table_stack_offset = -2)
{
   lua_pushstring(L, index);
   lua_gettable(L, table_stack_offset);

   if(!lua_isnumber(L, -1))
      return false;

   *field = (uint8)lua_tonumber(L, -1);
   lua_pop(L, 1);
   return true;
}

static bool get_tbl_field_string(lua_State *L, const char *index, char *field, uint16 max_len)
{
   lua_pushstring(L, index);
   lua_gettable(L, -2);

   if(!lua_isstring(L, -1))
      return false;

   size_t size;
   const char *string = lua_tolstring(L, -1, &size);
   if(size > max_len)
	   size = max_len;

   memcpy(field, string, size);
   field[size] = '\0';

   lua_pop(L, 1);
   return true;
}

bool ScriptThread::u6_tk_current(lua_State *caller) const
{
   return u6_location_spell(0x15, caller);
}

bool ScriptThread::u6_location_spell(uint8 spell_num, lua_State *caller) const
{
   U6ObjListBridge *b = U6ObjListBridge::get();
   if((caller && caller != L) || state != NUVIE_SCRIPT_GET_TARGET || !u6_magic_active
      || !b->active() || b->generation() != u6_magic_generation || b->effects_frame_refused())
      return false;
   lua_getglobal(L, "g_magic_spell_num");
   const bool matches = lua_tointeger(L, -1) == spell_num;
   lua_pop(L, 1);
   return matches;
}

uint8 ScriptThread::resume_with_location(MapCoord loc, int u6_tk_rec)
{
   lua_newtable(L);
   lua_pushstring(L, "x");
   lua_pushinteger(L, loc.x);
   lua_settable(L, -3);

   lua_pushstring(L, "y");
   lua_pushinteger(L, loc.y);
   lua_settable(L, -3);

   lua_pushstring(L, "z");
   lua_pushinteger(L, loc.z);
   lua_settable(L, -3);

   // [U6 orig] 0x23EE4 names B6B3. -2 omits the field, -1 is an empty pick.
   if(u6_tk_rec != -2)
   {
      lua_pushinteger(L, u6_tk_rec);
      lua_setfield(L, -2, "u6_tk_rec");
      if(u6_tk_rec >= 0x100)
      {
         nscript_obj_new(L, U6ObjListBridge::get()->record_obj(u6_tk_rec));
         lua_setfield(L, -2, "u6_tk_obj");
      }
      lua_pushinteger(L, Game::get_game()->get_event()->u6_pick_dark);
      lua_pushcclosure(L, nscript_u6_tk_path, 1);
      lua_setfield(L, -2, "u6_tk_path");
   }
   return resume(1);
}

uint8 ScriptThread::resume_with_direction(uint8 dir)
{
   lua_pushinteger(L, dir);

   return resume(1);
}

uint8 ScriptThread::resume_with_spell_num(uint8 spell_num)
{
   lua_pushinteger(L, spell_num);

   return resume(1);
}

uint8 ScriptThread::resume_with_obj(Obj *obj)
{
	if(obj)
	{
		nscript_new_obj_var(L, obj);
		return resume(1);
	}

	return resume(0);
}

uint8 ScriptThread::resume_with_nil()
{
	return resume(0);
}

namespace {
const char *const u6_magic_globals[]={"g_magic_caster","g_magic_target","g_magic_spell_num"};
}

void ScriptThread::finish_u6_magic_guard(bool restore)
{
   if(!u6_magic_guard || !u6_magic_started) return;
   for(unsigned i=0;i<3;++i)
   {
      if(u6_magic_refs[i]==LUA_NOREF) continue;
      if(restore)
      {
         if(u6_magic_refs[i]==LUA_REFNIL) lua_pushnil(L);
         else lua_rawgeti(L,LUA_REGISTRYINDEX,u6_magic_refs[i]);
         lua_setglobal(L,u6_magic_globals[i]);
      }
      luaL_unref(L,LUA_REGISTRYINDEX,u6_magic_refs[i]);u6_magic_refs[i]=LUA_NOREF;
   }
}

bool ScriptThread::check_u6_magic_guard()
{
   if(!u6_magic_guard || !u6_magic_started) return true;
   U6ObjListBridge *b=U6ObjListBridge::get();
   if(state==NUVIE_SCRIPT_REFUSED || b->effects_frame_refused()
      || u6_magic_generation!=b->generation() || (u6_magic_active && !b->active()))
   {
      b->effects_note_refused();finish_u6_magic_guard(true);
      state=NUVIE_SCRIPT_REFUSED;return false;
   }
   return true;
}

uint8 ScriptThread::resume(int narg)
{
   if(u6_magic_guard && !u6_magic_started)
   {
      U6ObjListBridge *b=U6ObjListBridge::get();
      u6_magic_started=true;u6_magic_active=b->active();u6_magic_generation=b->generation();
      for(unsigned i=0;i<3;++i)
      { lua_getglobal(L,u6_magic_globals[i]);u6_magic_refs[i]=luaL_ref(L,LUA_REGISTRYINDEX); }
   }
   if(!check_u6_magic_guard()) return state;
   const char *s;
   int ret = lua_resume(L, NULL, narg);

   if(!check_u6_magic_guard()) return state;

   state = NUVIE_SCRIPT_ERROR;

   if(ret == 0)
   {
      lua_gc(L, LUA_GCCOLLECT, 0); //FIXME! How often should we collect the garbage?
      state = NUVIE_SCRIPT_FINISHED;
   }
   else if(ret == LUA_YIELD)
   {
      if(lua_gettop(L) >= 1)
      {
         s = lua_tostring(L, 1);
         if(s)
         {
            if(!strcmp(s, "target"))
            {
               state = NUVIE_SCRIPT_GET_TARGET;
            }
            else if(!strcmp(s, "dir"))
            {
               if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                  Game::get_game()->get_event()->u6_press_dir_pending = true; // [U6 orig] 04BE = 0 (plan 49)
               state = NUVIE_SCRIPT_GET_DIRECTION;
            }
            else if(!strcmp(s, "need_dir")) // input_really_needs_directon()
            {
               Game::get_game()->get_event()->do_not_show_target_cursor = true;
               if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                  Game::get_game()->get_event()->u6_press_dir_pending = true; // [U6 orig] 04BE = 0 (plan 49)
               state = NUVIE_SCRIPT_GET_DIRECTION;
            }
            else if(!strcmp(s, "spell"))
            {
               state = NUVIE_SCRIPT_GET_SPELL;
            }
            else if(!strcmp(s, "inv_obj"))
            {
            	Actor *actor = nscript_get_actor_from_args(L, 2);
            	data = actor->get_actor_num();
            	state = NUVIE_SCRIPT_GET_INV_OBJ;
            }
            else if(!strcmp(s, "obj"))
            {
                state = NUVIE_SCRIPT_GET_OBJ;
            }
            else if(!strcmp(s, "player_obj"))
            {
                state = NUVIE_SCRIPT_GET_PLAYER_OBJ;
            }
            else if(!strcmp(s, "talk"))
            {
            	Actor *actor = nscript_get_actor_from_args(L, 2);
            	data = actor->get_actor_num();
               if(!u6_magic_guard) return NUVIE_SCRIPT_TALK_TO_ACTOR;
               state = NUVIE_SCRIPT_TALK_TO_ACTOR;
            }
            else if(!strcmp(s, "adv_game_time"))
            {
               if(lua_gettop(L) < 2)
                  data = 0;
               data = lua_tointeger(L, 2);
               state = NUVIE_SCRIPT_ADVANCE_GAME_TIME;
            }
         }
      }
   }

   if(state == NUVIE_SCRIPT_ERROR)
   {
     DEBUG(0, LEVEL_ERROR, "%s\n", lua_tostring(L, lua_gettop(L)));
   }

   if(!check_u6_magic_guard()) return state;
   if(ret!=LUA_YIELD) finish_u6_magic_guard(ret!=0);

   return state;
}


Script::Script(Configuration *cfg, GUI *gui, SoundManager *sm, nuvie_game_t type)
{
   const char *path;
   size_t len;
   config = cfg;
   gametype = type;
   script = this;
   soundManager = sm;

   script_obj_list = iAVLAllocTree(get_iAVLKey);

   L = luaL_newstate();
   luaL_openlibs(L);
   // plan 113s S3c-4b: math.random is 0x3B8F9 for the U6 scripts (the same function behind it, the same numbers)
   lua_getglobal(L, "math"); lua_getfield(L, -1, "random"); lua_pushcclosure(L, nscript_u6_random, 1); lua_setfield(L, -2, "random"); lua_pop(L, 1);

   luaL_newmetatable(L, "nuvie.U6Link");
   luaL_register(L, NULL, nscript_u6linklib_m);

   luaL_newmetatable(L, "nuvie.U6LinkRecursive");
   luaL_register(L, NULL, nscript_u6linkrecursivelib_m);

   luaL_newmetatable(L, "nuvie.Obj");
   //lua_pushvalue(L, -1); //duplicate metatable
   //lua_setfield(L, -2, "__index"); // add __index to metatable
   luaL_register(L, NULL, nscript_objlib_m);

   luaL_register(L, "Obj", nscript_objlib_f);

   lua_pushcfunction(L, nscript_load);
   lua_setglobal(L, "nuvie_load");

   lua_pushcfunction(L, nscript_config_get_boolean_value);
   lua_setglobal(L, "config_get_boolean_value");

   lua_pushcfunction(L, nscript_config_get_game_type);
   lua_setglobal(L, "config_get_game_type");

   lua_pushcfunction(L, nscript_config_get_language);
   lua_setglobal(L, "config_get_language");

   nscript_init_actor(L);
   nscript_init_cutscene(L, cfg, gui, sm);

   lua_pushcfunction(L, nscript_objlist_seek);
   lua_setglobal(L, "objlist_seek");

   lua_pushcfunction(L, nscript_u6_test_save);
   lua_setglobal(L, "u6_test_save");
   lua_pushcfunction(L, nscript_u6_test_load);
   lua_setglobal(L, "u6_test_load");
   lua_pushcfunction(L, nscript_u6_load_keeps_party);
   lua_setglobal(L, "u6_load_keeps_party");

   lua_pushcfunction(L, nscript_u6_shadow_active);
   lua_setglobal(L, "u6_shadow_active");
   lua_pushcfunction(L, nscript_u6_redraw_1df45);
   lua_setglobal(L, "u6_redraw_1df45");
   lua_pushcfunction(L, nscript_u6_set_033a);
   lua_setglobal(L, "u6_set_033a");
   lua_pushcfunction(L, nscript_u6_idle_tick);
   lua_setglobal(L, "u6_idle_tick");

   lua_pushcfunction(L, nscript_u6_window_reset);
   lua_setglobal(L, "u6_window_reset");
   lua_pushcfunction(L, nscript_u6_cache_count_actor);
   lua_setglobal(L, "u6_cache_count_actor");
   lua_pushcfunction(L, nscript_u6_pickpocket_carry_ok);
   lua_setglobal(L, "u6_pickpocket_carry_ok");
   lua_pushcfunction(L, nscript_u6_cache_fill_actor);
   lua_setglobal(L, "u6_cache_fill_actor");
   lua_pushcfunction(L, nscript_u6_e70f_1e272);
   lua_setglobal(L, "u6_e70f_1e272");
   lua_pushcfunction(L, nscript_u6_draw_1e2b5);
   lua_setglobal(L, "u6_draw_1e2b5");
   lua_pushcfunction(L, nscript_u6_target_given);
   lua_setglobal(L, "u6_target_given");

   lua_pushcfunction(L, nscript_u6_latent_pickpocket);
   lua_setglobal(L, "u6_latent_pickpocket");
   lua_pushcfunction(L, nscript_u6_f4c_a);
   lua_setglobal(L, "u6_f4c_a");
   lua_pushcfunction(L, nscript_u6_f4c_a_stop);
   lua_setglobal(L, "u6_f4c_a_stop");
   lua_pushcfunction(L, nscript_u6_slime_frames);
   lua_setglobal(L, "u6_slime_frames");
   lua_pushcfunction(L, nscript_u6_slime_stop);
   lua_setglobal(L, "u6_slime_stop");
   lua_pushcfunction(L, nscript_u6_spell_delete_obj);
   lua_setglobal(L, "u6_spell_delete_obj");
   lua_pushcfunction(L, nscript_u6_record_xy);
   lua_setglobal(L, "u6_record_xy");
   lua_pushcfunction(L, nscript_u6_obj_light);
   lua_setglobal(L, "u6_obj_light");
   lua_pushcfunction(L, nscript_u6_sync_words);
   lua_setglobal(L, "u6_sync_words");
   lua_pushcfunction(L, nscript_u6_slime_strip);
   lua_setglobal(L, "u6_slime_strip");
   lua_pushcfunction(L, nscript_u6_slime_first);
   lua_setglobal(L, "u6_slime_first");
   lua_pushcfunction(L, nscript_u6_f4c_a_rec);
   lua_setglobal(L, "u6_f4c_a_rec");
   lua_pushcfunction(L, nscript_u6_f4c_a_children);
   lua_setglobal(L, "u6_f4c_a_children");
   lua_pushcfunction(L, nscript_u6_f4c_a_child_vanish);
   lua_setglobal(L, "u6_f4c_a_child_vanish");
   lua_pushcfunction(L, nscript_u6_worn_children);
   lua_setglobal(L, "u6_worn_children");
   lua_pushcfunction(L, nscript_u6_ring_screen);
   lua_setglobal(L, "u6_ring_screen");
   lua_pushcfunction(L, nscript_u6_f4c_a_slime_pos);
   lua_setglobal(L, "u6_f4c_a_slime_pos");
   lua_pushcfunction(L, nscript_u6_f4c_a_slime_can);
   lua_setglobal(L, "u6_f4c_a_slime_can");
   lua_pushcfunction(L, nscript_u6_f4c_a_slime_copy);
   lua_setglobal(L, "u6_f4c_a_slime_copy");
   lua_pushcfunction(L, nscript_u6_f4c_slime);
   lua_setglobal(L, "u6_f4c_slime");
   lua_pushcfunction(L, nscript_u6_f4c_actor_free_n);
   lua_setglobal(L, "u6_f4c_actor_free_n");
   lua_pushcfunction(L, nscript_u6_next_free_actor_none);
   lua_setglobal(L, "u6_next_free_actor_none");

   lua_pushcfunction(L, nscript_u6_f4c_a_flags);
   lua_setglobal(L, "u6_f4c_a_flags");

   lua_pushcfunction(L, nscript_u6_f4c_a_death_trial);
   lua_setglobal(L, "u6_f4c_a_death_trial");

   lua_pushcfunction(L, nscript_u6_f4c_a_flags_clear);
   lua_setglobal(L, "u6_f4c_a_flags_clear");

   lua_pushcfunction(L, nscript_u6_sched_live);
   lua_setglobal(L, "u6_sched_live");

   lua_pushcfunction(L, nscript_u6_model_active);
   lua_setglobal(L, "u6_model_active");

   lua_pushcfunction(L, nscript_u6_sched_takeover);
   lua_setglobal(L, "u6_sched_takeover");

   lua_pushcfunction(L, nscript_u6_cast_window);
   lua_setglobal(L, "u6_cast_window");

   lua_pushcfunction(L, nscript_u6_selected_num);
   lua_setglobal(L, "u6_selected_num");
   lua_pushcfunction(L, nscript_u6_window_sel);
   lua_setglobal(L, "u6_window_sel");

   lua_pushcfunction(L, nscript_u6_is_aboard);
   lua_setglobal(L, "u6_is_aboard");

   lua_pushcfunction(L, nscript_u6_city_alarm);
   lua_setglobal(L, "u6_city_alarm");

   lua_pushcfunction(L, nscript_u6_full_redraw);
   lua_setglobal(L, "u6_full_redraw");

   lua_pushcfunction(L, nscript_u6_gather_avatar_death);
   lua_setglobal(L, "u6_gather_avatar_death");

   lua_pushcfunction(L, nscript_u6_set_pick_rec);
   lua_setglobal(L, "u6_set_pick_rec");

   lua_pushcfunction(L, nscript_u6_music_select);
   lua_setglobal(L, "u6_music_select");

   lua_pushcfunction(L, nscript_u6_song_request);
   lua_setglobal(L, "u6_song_request");

   lua_pushcfunction(L, nscript_u6_resolve_pick_rec);
   lua_setglobal(L, "u6_resolve_pick_rec");

   lua_pushcfunction(L, nscript_u6_test_search);
   lua_setglobal(L, "u6_test_search");

   lua_pushcfunction(L, nscript_u6_test_player_step);
   lua_setglobal(L, "u6_test_player_step");

   lua_pushcfunction(L, nscript_u6_test_use_actor);
   lua_setglobal(L, "u6_test_use_actor");

   lua_pushcfunction(L, nscript_u6_test_converse_horse);
   lua_setglobal(L, "u6_test_converse_horse");

   lua_pushcfunction(L, nscript_u6_test_use_key);
   lua_setglobal(L, "u6_test_use_key");

   lua_pushcfunction(L, nscript_u6_test_window_open);
   lua_setglobal(L, "u6_test_window_open");
   lua_pushcfunction(L, nscript_u6_object_damage);
   lua_setglobal(L, "u6_object_damage");
   lua_pushcfunction(L, nscript_u6_object_flash);
   lua_setglobal(L, "u6_object_flash");
   lua_pushcfunction(L, nscript_u6_square_flash);
   lua_setglobal(L, "u6_square_flash");
   lua_pushcfunction(L, nscript_u6_quake);
   lua_setglobal(L, "u6_quake");
   lua_pushcfunction(L, nscript_u6_wing);
   lua_setglobal(L, "u6_wing");
   lua_pushcfunction(L, nscript_u6_test_window_click);
   lua_setglobal(L, "u6_test_window_click");
   if(getenv("U6_SELFTEST"))
   {
      lua_pushcfunction(L, nscript_u6_test_crate_select);
      lua_setglobal(L, "u6_test_crate_select");
   }

   lua_pushcfunction(L, nscript_objlist_read1);
   lua_setglobal(L, "objlist_read1");

   lua_pushcfunction(L, nscript_objlist_write1);
   lua_setglobal(L, "objlist_write1");

   lua_pushcfunction(L, nscript_objlist_read2);
   lua_setglobal(L, "objlist_read2");

   lua_pushcfunction(L, nscript_objlist_write2);
   lua_setglobal(L, "objlist_write2");

   lua_pushcfunction(L, nscript_clear_scroll);
   lua_setglobal(L, "clear_scroll");

   lua_pushcfunction(L, nscript_print);
   lua_setglobal(L, "print");

   lua_pushcfunction(L, nscript_display_prompt);
   lua_setglobal(L, "display_prompt");

   lua_pushcfunction(L, nscript_input_select);
   lua_setglobal(L, "input_select");

   lua_pushcfunction(L, nscript_input_select_integer);
   lua_setglobal(L, "input_select_integer");

   lua_pushcfunction(L, nscript_play_end_sequence);
   lua_setglobal(L, "play_end_sequence");

   lua_pushcfunction(L, nscript_play_sfx);
   lua_setglobal(L, "play_sfx");

   lua_pushcfunction(L, nscript_party);
   lua_setglobal(L, "party_members");

   lua_pushcfunction(L, nscript_container);
   lua_setglobal(L, "container_objs");

   lua_pushcfunction(L, nscript_find_obj);
   lua_setglobal(L, "find_obj");

   lua_pushcfunction(L, nscript_find_obj_from_area);
   lua_setglobal(L, "find_obj_from_area");

   lua_pushcfunction(L, nscript_timer_set);
   lua_setglobal(L, "timer_set");

   lua_pushcfunction(L, nscript_timer_get);
   lua_setglobal(L, "timer_get");

   lua_pushcfunction(L, nscript_timer_update_all);
   lua_setglobal(L, "timer_update_all");

   lua_pushcfunction(L, nscript_clock_get_year);
   lua_setglobal(L, "clock_get_year");

   lua_pushcfunction(L, nscript_clock_get_month);
   lua_setglobal(L, "clock_get_month");

   lua_pushcfunction(L, nscript_clock_get_day);
   lua_setglobal(L, "clock_get_day");

   lua_pushcfunction(L, nscript_clock_get_minute);
   lua_setglobal(L, "clock_get_minute");

   lua_pushcfunction(L, nscript_clock_get_hour);
   lua_setglobal(L, "clock_get_hour");

   lua_pushcfunction(L, nscript_clock_inc);
   lua_setglobal(L, "clock_inc");
   lua_pushcfunction(L, nscript_u6_ambient);
   lua_setglobal(L, "u6_ambient");
   lua_pushcfunction(L, nscript_u6_volcano);
   lua_setglobal(L, "u6_volcano");
   lua_pushcfunction(L, nscript_u6_explosion_chain);
   lua_setglobal(L, "u6_explosion_chain");
   lua_pushcfunction(L, nscript_u6_vine_trail);
   lua_setglobal(L, "u6_vine_trail");
   lua_pushcfunction(L, nscript_u6_combat_obj_at);
   lua_setglobal(L, "u6_combat_obj_at");
   lua_pushcfunction(L, nscript_u6_latched_target);
   lua_setglobal(L, "u6_latched_target");
   lua_pushcfunction(L, nscript_u6_attack_forget);
   lua_setglobal(L, "u6_attack_forget");

   lua_pushcfunction(L, nscript_u6_spell_target);
   lua_setglobal(L, "u6_spell_target");

   lua_pushcfunction(L, nscript_u6_magic_select_loc);
   lua_setglobal(L, "u6_magic_select_loc");
   lua_pushcfunction(L, nscript_u6_attack_flight);
   lua_setglobal(L, "u6_attack_flight");
   lua_pushcfunction(L, nscript_u6_web_flight);
   lua_setglobal(L, "u6_web_flight");

   lua_pushcfunction(L, nscript_u6_wind_flight);
   lua_setglobal(L, "u6_wind_flight");

   lua_pushcfunction(L, nscript_u6_fade);
   lua_setglobal(L, "u6_fade");
   lua_pushcfunction(L, nscript_u6_explosion_source);
   lua_setglobal(L, "u6_explosion_source");
   lua_pushcfunction(L, nscript_u6_keg);
   lua_setglobal(L, "u6_keg");
   lua_pushcfunction(L, nscript_u6_explosion_finish);
   lua_setglobal(L, "u6_explosion_finish");
   lua_pushcfunction(L, nscript_u6_effects_flush);
   lua_setglobal(L, "u6_effects_flush");

   lua_pushcfunction(L, nscript_u6_view_light_turn);
   lua_setglobal(L, "u6_view_light_turn");
   lua_pushcfunction(L, nscript_u6_standing_hazard);
   lua_setglobal(L, "u6_standing_hazard");
   lua_pushcfunction(L, nscript_u6_effects_call_state);
   lua_setglobal(L, "u6_effects_call_state");
   lua_pushcfunction(L, nscript_u6_effects_call_current);
   lua_setglobal(L, "u6_effects_call_current");

   lua_pushcfunction(L, nscript_wind_set);
   lua_setglobal(L, "wind_set_dir");

   lua_pushcfunction(L, nscript_wind_get);
   lua_setglobal(L, "wind_get_dir");

   lua_pushcfunction(L, nscript_direction_set_reference);
   lua_setglobal(L, "direction_set_reference");

   lua_pushcfunction(L, nscript_direction_last_input);
   lua_setglobal(L, "direction_last_input");

   lua_pushcfunction(L, nscript_tile_get_flag);
   lua_setglobal(L, "tile_get_flag");

   lua_pushcfunction(L, nscript_tile_get_description);
   lua_setglobal(L, "tile_get_description");

   lua_pushcfunction(L, nscript_anim_get_number_of_entries);
   lua_setglobal(L, "anim_get_number_of_entries");

   lua_pushcfunction(L, nscript_anim_get_tile);
   lua_setglobal(L, "anim_get_tile");

   lua_pushcfunction(L, nscript_anim_set_first_frame);
   lua_setglobal(L, "anim_set_first_frame");

   lua_pushcfunction(L, nscript_anim_get_first_frame);
   lua_setglobal(L, "anim_get_first_frame");

   lua_pushcfunction(L, nscript_anim_play);
   lua_setglobal(L, "anim_play");

   lua_pushcfunction(L, nscript_anim_stop);
   lua_setglobal(L, "anim_stop");

   lua_pushcfunction(L, nscript_objs_at_loc);
   lua_setglobal(L, "objs_at_loc");
   
   lua_pushcfunction(L, nscript_find_volcano_obj_near_player);
   lua_setglobal(L, "find_volcano_near_player");

   lua_pushcfunction(L, nscript_map_get_obj);
   lua_setglobal(L, "map_get_obj");

   lua_pushcfunction(L, nscript_map_remove_obj);
   lua_setglobal(L, "map_remove_obj");

   lua_pushcfunction(L, nscript_map_is_water);
   lua_setglobal(L, "map_is_water");

   lua_pushcfunction(L, nscript_map_is_on_screen);
   lua_setglobal(L, "map_is_on_screen");

   lua_pushcfunction(L, nscript_map_get_impedence);
   lua_setglobal(L, "map_get_impedence");

   lua_pushcfunction(L, nscript_map_get_tile_num);
   lua_setglobal(L, "map_get_tile_num");

   lua_pushcfunction(L, nscript_map_get_dmg_tile_num);
   lua_setglobal(L, "map_get_dmg_tile_num");

   lua_pushcfunction(L, nscript_map_can_put_actor);
   lua_setglobal(L, "map_can_put");

   lua_pushcfunction(L, nscript_map_can_put_obj);
   lua_setglobal(L, "map_can_put_obj");

   lua_pushcfunction(L, nscript_map_enable_temp_actor_cleaning);
   lua_setglobal(L, "map_enable_temp_actor_cleaning");

   lua_pushcfunction(L, nscript_map_line_test);
   lua_setglobal(L, "map_can_reach_point");

   lua_pushcfunction(L, nscript_map_line_hit_check);
   lua_setglobal(L, "map_line_hit_check");

   lua_pushcfunction(L, nscript_map_los_range_check);
   lua_setglobal(L, "map_los_range_check");

   lua_pushcfunction(L, nscript_map_export_tmx_files);
   lua_setglobal(L, "map_export_tmx_files");

   lua_pushcfunction(L, nscript_tileset_export);
   lua_setglobal(L, "tileset_export");

   lua_pushcfunction(L, nscript_game_get_ui_style);
   lua_setglobal(L, "game_get_ui_style");

   lua_pushcfunction(L, nscript_player_get_name);
   lua_setglobal(L, "player_get_name");

   lua_pushcfunction(L, nscript_player_get_gender);
   lua_setglobal(L, "player_get_gender");

   lua_pushcfunction(L, nscript_player_get_location);
   lua_setglobal(L, "player_get_location");

   lua_pushcfunction(L, nscript_player_get_karma);
   lua_setglobal(L, "player_get_karma");

   lua_pushcfunction(L, nscript_player_set_karma);
   lua_setglobal(L, "player_set_karma");

   lua_pushcfunction(L, nscript_player_dec_alcohol);
   lua_setglobal(L, "player_dec_alcohol");

   lua_pushcfunction(L, nscript_player_move);
   lua_setglobal(L, "player_move");

   if(getenv("U6_SELFTEST")) // test hook for tools/compare/u6_moves_selftest.py only (plan 28 2b-2b)
   {
      lua_pushcfunction(L, nscript_u6_selftest_settle_load);
      lua_setglobal(L, "u6_selftest_settle_load");
      lua_pushcfunction(L, nscript_u6_selftest_hit_rain);
      lua_setglobal(L, "u6_selftest_hit_rain");
      lua_pushcfunction(L, nscript_u6_selftest_sleep_graph);
      lua_setglobal(L, "u6_selftest_sleep_graph");
      lua_pushcfunction(L, nscript_u6_selftest_effects);
      lua_setglobal(L, "u6_selftest_effects");
      lua_pushcfunction(L, nscript_u6_selftest_move);
      lua_setglobal(L, "u6_selftest_move");
      lua_pushcfunction(L, nscript_u6_selftest_move_inv);
      lua_setglobal(L, "u6_selftest_move_inv");
      lua_pushcfunction(L, nscript_u6_selftest_drag);
      lua_setglobal(L, "u6_selftest_drag");
      lua_pushcfunction(L, nscript_u6_selftest_drag_map);
      lua_setglobal(L, "u6_selftest_drag_map");
      lua_pushcfunction(L, nscript_u6_selftest_ready);
      lua_setglobal(L, "u6_selftest_ready");
      lua_pushcfunction(L, nscript_u6_selftest_answer);
      lua_setglobal(L, "u6_selftest_answer");
      lua_pushcfunction(L, nscript_u6_selftest_use);
      lua_setglobal(L, "u6_selftest_use");
      lua_pushcfunction(L, nscript_u6_selftest_unready);
      lua_setglobal(L, "u6_selftest_unready");
      lua_pushcfunction(L, nscript_u6_selftest_get);
      lua_setglobal(L, "u6_selftest_get");
      lua_pushcfunction(L, nscript_u6_selftest_use_at);
      lua_setglobal(L, "u6_selftest_use_at");
      lua_pushcfunction(L, nscript_u6_selftest_drop);
      lua_setglobal(L, "u6_selftest_drop");
      lua_pushcfunction(L, nscript_u6_selftest_new_action);
      lua_setglobal(L, "u6_selftest_new_action");
      lua_pushcfunction(L, nscript_u6_selftest_spell_view);
      lua_setglobal(L, "u6_selftest_spell_view");
      lua_pushcfunction(L, nscript_u6_selftest_attack_begin);
      lua_setglobal(L, "u6_selftest_attack_begin");
      lua_pushcfunction(L, nscript_u6_selftest_attack_at);
      lua_setglobal(L, "u6_selftest_attack_at");
      lua_pushcfunction(L, nscript_u6_selftest_drag_map_obj);
      lua_setglobal(L, "u6_selftest_drag_map_obj");
      lua_pushcfunction(L, nscript_u6_selftest_press_dir);
      lua_setglobal(L, "u6_selftest_press_dir");
      lua_pushcfunction(L, nscript_u6_selftest_move_click);
      lua_setglobal(L, "u6_selftest_move_click");
      lua_pushcfunction(L, nscript_u6_selftest_move_dir);
      lua_setglobal(L, "u6_selftest_move_dir");
      lua_pushcfunction(L, nscript_u6_selftest_mouse_pointer);
      lua_setglobal(L, "u6_selftest_mouse_pointer");
      lua_pushcfunction(L, nscript_u6_selftest_mouse_walk);
      lua_setglobal(L, "u6_selftest_mouse_walk");
      lua_pushcfunction(L, nscript_u6_selftest_rpress);
      lua_setglobal(L, "u6_selftest_rpress");
      lua_pushcfunction(L, nscript_u6_selftest_rsetup);
      lua_setglobal(L, "u6_selftest_rsetup");
      lua_pushcfunction(L, nscript_u6_selftest_rstate);
      lua_setglobal(L, "u6_selftest_rstate");
      lua_pushcfunction(L, nscript_u6_selftest_walk);
      lua_setglobal(L, "u6_selftest_walk");
      lua_pushcfunction(L, nscript_u6_selftest_walk_probe);
      lua_setglobal(L, "u6_selftest_walk_probe");
      lua_pushcfunction(L, nscript_u6_selftest_walk_set);
      lua_setglobal(L, "u6_selftest_walk_set");
      lua_pushcfunction(L, nscript_u6_selftest_gui_key);
      lua_setglobal(L, "u6_selftest_gui_key");
      lua_pushcfunction(L, nscript_u6_selftest_dir);
      lua_setglobal(L, "u6_selftest_dir");
   }

   lua_pushcfunction(L, nscript_player_set_actor);
   lua_setglobal(L, "player_set_actor");

   lua_pushcfunction(L, nscript_u6_seance_talk); // plan 109 §513 2b C3b: the Seance's talk (EBB4 around it)
   lua_setglobal(L, "u6_seance_talk");

   lua_pushcfunction(L, nscript_player_is_in_solo_mode);
   lua_setglobal(L, "player_is_in_solo_mode");

   lua_pushcfunction(L, nscript_party_get_size);
   lua_setglobal(L, "party_get_size");

   lua_pushcfunction(L, nscript_party_get_member);
   lua_setglobal(L, "party_get_member");

   lua_pushcfunction(L, nscript_party_is_in_combat_mode);
   lua_setglobal(L, "party_is_in_combat_mode");

   lua_pushcfunction(L, nscript_party_set_combat_mode);
   lua_setglobal(L, "party_set_combat_mode");

   lua_pushcfunction(L, nscript_party_mode_reset);
   lua_setglobal(L, "party_mode_reset");

   lua_pushcfunction(L, nscript_party_set_party_mode);
   lua_setglobal(L, "party_set_party_mode");

   lua_pushcfunction(L, nscript_party_u6_party_mode);
   lua_setglobal(L, "party_u6_party_mode");
   lua_pushcfunction(L, nscript_party_u6_raise_selection);
   lua_setglobal(L, "party_u6_raise_selection");
   lua_pushcfunction(L, nscript_party_u6_arrest_aboard);
   lua_setglobal(L, "party_u6_arrest_aboard");
   lua_pushcfunction(L, nscript_u6_vehicle_untranslated);
   lua_setglobal(L, "u6_vehicle_untranslated");
   lua_pushcfunction(L, nscript_u6_ship_break);
   lua_setglobal(L, "u6_ship_break");

   lua_pushcfunction(L, nscript_party_u6_combat_entry);
   lua_setglobal(L, "party_u6_combat_entry");

   lua_pushcfunction(L, nscript_party_u6_control_fixup);
   lua_setglobal(L, "party_u6_control_fixup");

   lua_pushcfunction(L, nscript_party_move);
   lua_setglobal(L, "party_move");

   lua_pushcfunction(L, nscript_party_use_entrance);
   lua_setglobal(L, "party_use_entrance");

   lua_pushcfunction(L, nscript_party_update_leader);
   lua_setglobal(L, "party_update_leader");

   lua_pushcfunction(L, nscript_party_resurrect_dead_members);
   lua_setglobal(L, "party_resurrect_dead_members");

   lua_pushcfunction(L, nscript_party_exit_vehicle);
   lua_setglobal(L, "party_exit_vehicle");

   lua_pushcfunction(L, nscript_party_set_in_vehicle);
   lua_setglobal(L, "party_set_in_vehicle");
   lua_pushcfunction(L, nscript_party_is_in_vehicle);
   lua_setglobal(L, "party_is_in_vehicle");

   lua_pushcfunction(L, nscript_party_dismount_from_horses);
   lua_setglobal(L, "party_dismount_from_horses");

   lua_pushcfunction(L, nscript_party_show_all);
   lua_setglobal(L, "party_show_all");

   lua_pushcfunction(L, nscript_party_hide_all);
   lua_setglobal(L, "party_hide_all");

   lua_pushcfunction(L, nscript_quake_start);
   lua_setglobal(L, "quake_start");

   lua_pushcfunction(L, nscript_explosion_start);
   lua_setglobal(L, "explosion_start");

   lua_pushcfunction(L, nscript_projectile_anim);
   lua_setglobal(L, "projectile_anim");

   lua_pushcfunction(L, nscript_projectile_anim_multi);
   lua_setglobal(L, "projectile_anim_multi");

   lua_pushcfunction(L, nscript_hit_anim);
   lua_setglobal(L, "hit_anim");

   lua_pushcfunction(L, nscript_usecode_look);
   lua_setglobal(L, "usecode_look");

   lua_pushcfunction(L, nscript_fade_out);
   lua_setglobal(L, "fade_out");
   
   lua_pushcfunction(L, nscript_fade_in);
   lua_setglobal(L, "fade_in");

   lua_pushcfunction(L, nscript_fade_tile);
   lua_setglobal(L, "fade_tile");

   lua_pushcfunction(L, nscript_black_fade_obj);
   lua_setglobal(L, "fade_obj");

   lua_pushcfunction(L, nscript_xor_effect);
   lua_setglobal(L, "xor_effect");

   lua_pushcfunction(L, nscript_xray_effect);
   lua_setglobal(L, "xray_effect");

   lua_pushcfunction(L, nscript_peer_effect);
   lua_setglobal(L, "peer_effect");

   lua_pushcfunction(L, nscript_wing_strike_effect);
   lua_setglobal(L, "wing_strike_effect");

   lua_pushcfunction(L, nscript_u6_telekinesis_move);
   lua_setglobal(L, "u6_telekinesis_move");

   lua_pushcfunction(L, nscript_u6_obj_type_weight);
   lua_setglobal(L, "u6_obj_type_weight");

   lua_pushcfunction(L, nscript_u6_spell_field);
   lua_setglobal(L, "u6_spell_field");

   lua_pushcfunction(L, nscript_u6_spell_web);
   lua_setglobal(L, "u6_spell_web");

   lua_pushcfunction(L, nscript_u6_spell_vanish);
   lua_setglobal(L, "u6_spell_vanish");

   lua_pushcfunction(L, nscript_u6_spell_animate);
   lua_setglobal(L, "u6_spell_animate");

   lua_pushcfunction(L, nscript_u6_spell_reappear);
   lua_setglobal(L, "u6_spell_reappear");

   lua_pushcfunction(L, nscript_u6_spell_dispel_field);
   lua_setglobal(L, "u6_spell_dispel_field");

   lua_pushcfunction(L, nscript_u6_armageddon);
   lua_setglobal(L, "u6_armageddon");
   lua_pushcfunction(L, nscript_u6_party_one);
   lua_setglobal(L, "u6_party_one");
   lua_pushcfunction(L, nscript_u6_spell_effects);
   lua_setglobal(L, "u6_spell_effects");

   lua_pushcfunction(L, nscript_u6_flight_effects);
   lua_setglobal(L, "u6_flight_effects");
   lua_pushcfunction(L, nscript_u6_flight_ready);
   lua_setglobal(L, "u6_flight_ready");
   lua_pushcfunction(L, nscript_u6_read_keeps_focus);
   lua_setglobal(L, "u6_read_keeps_focus");

   lua_pushcfunction(L, nscript_u6_spell_trap);
   lua_setglobal(L, "u6_spell_trap");

   lua_pushcfunction(L, nscript_u6_spell_untrap);
   lua_setglobal(L, "u6_spell_untrap");

   lua_pushcfunction(L, nscript_u6_spell_enchant);
   lua_setglobal(L, "u6_spell_enchant");

   lua_pushcfunction(L, nscript_u6_odd_spell_words);
   lua_setglobal(L, "u6_odd_spell_words");

   lua_pushcfunction(L, nscript_u6_odd_spell_name);
   lua_setglobal(L, "u6_odd_spell_name");

   lua_pushcfunction(L, nscript_u6_spell_replicate);
   lua_setglobal(L, "u6_spell_replicate");

   lua_pushcfunction(L, nscript_u6_create_food);
   lua_setglobal(L, "u6_create_food");

   lua_pushcfunction(L, nscript_hail_storm_effect);
   lua_setglobal(L, "hail_storm_effect");

   lua_pushcfunction(L, nscript_wizard_eye_effect);
   lua_setglobal(L, "wizard_eye_effect");

   lua_pushcfunction(L, nscript_is_god_mode_enabled);
   lua_setglobal(L, "is_god_mode_enabled");

   lua_pushcfunction(L, nscript_set_armageddon);
   lua_setglobal(L, "set_armageddon");

   lua_pushcfunction(L, nscript_mouse_cursor_show);
   lua_setglobal(L, "mouse_cursor_visible");

   lua_pushcfunction(L, nscript_mouse_cursor_set_pointer);
   lua_setglobal(L, "mouse_cursor_set_pointer");

   lua_pushcfunction(L, nscript_wait);
   lua_setglobal(L, "script_wait");

   lua_pushcfunction(L, nscript_mapwindow_center_at_loc);
   lua_setglobal(L, "mapwindow_center_at_location");

   lua_pushcfunction(L, nscript_mapwindow_get_loc);
   lua_setglobal(L, "mapwindow_get_location");

   lua_pushcfunction(L, nscript_mapwindow_set_loc);
   lua_setglobal(L, "mapwindow_set_location");

   lua_pushcfunction(L, nscript_mapwindow_set_enable_blacking);
   lua_setglobal(L, "mapwindow_set_enable_blacking");

   lua_pushcfunction(L, nscript_u6_view_step);
   lua_setglobal(L, "u6_view_step");

   lua_pushcfunction(L, nscript_u6_torch_burn);
   lua_setglobal(L, "u6_torch_burn");

   lua_pushcfunction(L, nscript_u6_view_centre_clear);
   lua_setglobal(L, "u6_view_centre_clear");
   lua_pushcfunction(L, nscript_u6_actor_on_map);
   lua_setglobal(L, "u6_actor_on_map");
   lua_pushcfunction(L, nscript_u6_actor_record_xy);
   lua_setglobal(L, "u6_actor_record_xy");
   lua_pushcfunction(L, nscript_u6_actor_record_xyz);
   lua_setglobal(L, "u6_actor_record_xyz");
   lua_pushcfunction(L, nscript_u6_actor_at_record);
   lua_setglobal(L, "u6_actor_at_record");
   lua_pushcfunction(L, nscript_u6_softlock_quit);
   lua_setglobal(L, "u6_softlock_quit");

   lua_pushcfunction(L, nscript_u6_cache_origin);
   lua_setglobal(L, "u6_cache_origin");
   lua_pushcfunction(L, nscript_u6_obj_pool_free);
   lua_setglobal(L, "u6_obj_pool_free");
   lua_pushcfunction(L, nscript_u6_moon_update);
   lua_setglobal(L, "u6_moon_update");
   lua_pushcfunction(L, nscript_u6_gate_travel);
   lua_setglobal(L, "u6_gate_travel");
   lua_pushcfunction(L, nscript_u6_panel_hit);
   lua_setglobal(L, "u6_panel_hit");

   lua_pushcfunction(L, nscript_u6_wind_turn);
   lua_setglobal(L, "u6_wind_turn");
   lua_pushcfunction(L, nscript_u6_construct_budget);
   lua_setglobal(L, "u6_construct_budget");
   lua_pushcfunction(L, nscript_u6_alias_a0aa_or);
   lua_setglobal(L, "u6_alias_a0aa_or");

   lua_pushcfunction(L, nscript_u6_spell_can_place);
   lua_setglobal(L, "u6_spell_can_place");
   lua_pushcfunction(L, nscript_u6_spell_move);
   lua_setglobal(L, "u6_spell_move");
   lua_pushcfunction(L, nscript_u6_spell_unmake);
   lua_setglobal(L, "u6_spell_unmake");
   lua_pushcfunction(L, nscript_u6_omon);
   lua_setglobal(L, "u6_omon");
   lua_pushcfunction(L, nscript_u6_spell_stop);
   lua_setglobal(L, "u6_spell_stop");
   lua_pushcfunction(L, nscript_u6_area_first);
   lua_setglobal(L, "u6_area_first");
   lua_pushcfunction(L, nscript_u6_status_sync);
   lua_setglobal(L, "u6_status_sync");
   lua_pushcfunction(L, nscript_u6_view_centre);
   lua_setglobal(L, "u6_view_centre");
   lua_pushcfunction(L, nscript_u6_view_centre_state);
   lua_setglobal(L, "u6_view_centre_state");

   lua_pushcfunction(L, nscript_u6_text_number);
   lua_setglobal(L, "u6_text_number");

   lua_pushcfunction(L, nscript_u6_look_count);
   lua_setglobal(L, "u6_look_count");
   lua_pushcfunction(L, nscript_u6_pickpocket_take);
   lua_setglobal(L, "u6_pickpocket_take");
   lua_pushcfunction(L, nscript_u6_pickpocket_guard);
   lua_setglobal(L, "u6_pickpocket_guard");
   lua_pushcfunction(L, nscript_u6_pickpocket_read);
   lua_setglobal(L, "u6_pickpocket_read");

   lua_pushcfunction(L, nscript_u6_pickpocket_end);
   lua_setglobal(L, "u6_pickpocket_end");

   lua_pushcfunction(L, nscript_u6_look_rest);
   lua_setglobal(L, "u6_look_rest");
   lua_pushcfunction(L, nscript_u6_look_weight);
   lua_setglobal(L, "u6_look_weight");

   lua_pushcfunction(L, nscript_u6_obj_name);
   lua_setglobal(L, "u6_obj_name");

   lua_pushcfunction(L, nscript_load_text_from_lzc);
   lua_setglobal(L, "load_text_from_lzc");

   lua_pushcfunction(L, nscript_display_text_in_scroll_gump);
   lua_setglobal(L, "display_text_in_scroll_gump");

   lua_pushcfunction(L, nscript_lock_inventory_view);
   lua_setglobal(L, "lock_inventory_view");

   lua_pushcfunction(L, nscript_unlock_inventory_view);
   lua_setglobal(L, "unlock_inventory_view");

   seed_random();

   lua_getglobal(L, "package");
   lua_pushstring(L, "path");
   lua_gettable(L, -2);

   path = lua_tolstring(L, -1, &len);
   DEBUG(0, LEVEL_INFORMATIONAL, "lua path = %s\n", path);

}

Script::~Script()
{
   if(L)
      lua_close(L);
}

bool Script::init()
{
	std::string dir, path;
	config->value("config/datadir", dir, "");
	build_path(dir, "scripts", path);
	dir = path;

	std::string game_tag = get_game_tag(gametype);
	stringToLower(game_tag);

	build_path(dir, game_tag, path);

	dir = path;
	build_path(dir, "init.lua", path);
	ConsoleAddInfo("Loading init.lua");

	std::string init_str = "init = nuvie_load(\"";
	init_str.append(game_tag);
	init_str.append("/init.lua\"); init()");

	if(run_script(init_str.c_str()) == false)
	{
		std::string errorStr = "Loading ";
		errorStr.append(path);
		ConsoleAddError(errorStr);
		return false;
	}

	return true;
}

void Script::seed_random()
{
   //Seed the lua random number generator.
   //seed with a random number from NUVIE_RAND()
   //this should be seeded at this point.

   //lua_getfield(L, LUA_GLOBALSINDEX, "math");
   lua_getglobal(L, "math");
   lua_getfield(L, -1, "randomseed");
   lua_remove(L, -2);
   lua_pushnumber(L, NUVIE_RAND());
   lua_pcall(L, 1, 0, 0);

   return;
}

bool Script::run_script(const char *script)
{
   if(luaL_dostring(L, script) != 0)
   {
      DEBUG(0, LEVEL_ERROR, "Script Error: %s\n", luaL_checkstring(L, -1));
      return false;
   }

   return true;
}

bool Script::play_cutscene(const char *script_file)
{
	string script_file_path = "";
	config->value("config/GameID", script_file_path);
	script_file_path += script_file;

	ConsoleHide();
#if !SDL_VERSION_ATLEAST(2, 0, 0)
   SDL_EnableKeyRepeat(SDL_DEFAULT_REPEAT_DELAY/2,SDL_DEFAULT_REPEAT_INTERVAL*2);
#endif

	return run_lua_file(script_file_path.c_str());
}

MovementStatus Script::call_player_before_move_action(sint16 *rel_x, sint16 *rel_y)
{
  lua_getglobal(L, "player_before_move_action");
  lua_pushinteger(L, *rel_x);
  lua_pushinteger(L, *rel_y);

  if(call_function("player_before_move_action", 2, 3))
  {
     if(!lua_isnil(L, -2)) {
        *rel_x = (sint16)lua_tointeger(L, -2);
     }
     if(!lua_isnil(L, -1)) {
        *rel_y = (sint16)lua_tointeger(L, -1);
     }

     switch(lua_tointeger(L,-3)) {
        case 0 : return CAN_MOVE;
        case 1 : return BLOCKED;
        case 2 : return FORCE_MOVE;
        default : break;
     }
  }
   return CAN_MOVE;
}


bool Script::call_player_post_move_action(bool didMove)
{
  lua_getglobal(L, "player_post_move_action");
  lua_pushboolean(L, didMove);

  return call_function("player_post_move_action", 1, 0);
}

bool Script::call_player_pass()
{
   lua_getglobal(L, "player_pass");

   return call_function("player_pass", 0, 0);
}

bool Script::call_actor_update_all()
{
   lua_getglobal(L, "actor_update_all");
   const bool called = call_function("actor_update_all", 0, 1);
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6) U6ObjListBridge::get()->code_turn(2); // plan 113s S3c-2
   if(!called) return false;
   bool ok=!(lua_isboolean(L,-1) && !lua_toboolean(L,-1));
   lua_pop(L,1);
   return ok;
}

// plan 112r: 0x363E9's stats of a type (STR, DEX, INT, HP, status byte) and 0x3600E for a monster made of an object record
bool Script::call_u6_omon_stats(int type, int *s)
{
   lua_getglobal(L, "u6_omon_stats");
   lua_pushinteger(L, type);
   if(!call_function("u6_omon_stats", 1, 5)) return false;
   for(int i = 0; i < 5; i++) s[i] = (int)lua_tointeger(L, i - 5);
   lua_pop(L, 5);
   return true;
}

bool Script::call_u6_omon_things(int r, int type, int budget)
{
   lua_getglobal(L, "u6_omon_things");
   lua_pushinteger(L, r); lua_pushinteger(L, type); lua_pushinteger(L, budget);
   return call_function("u6_omon_things", 3, 0);
}

bool Script::call_actor_init(Actor *actor, uint8 alignment, bool from_egg)
{
   lua_getglobal(L, "actor_init");
   nscript_new_actor_var(L, actor->get_actor_num());
   lua_pushinteger(L, alignment);
   lua_pushboolean(L, from_egg); // [U6 orig] hatched by 0x366B0: the egg code itself grows tangle vines (after placement)

   return call_function("actor_init", 3, 0);
}

bool Script::call_actor_attack(Actor *actor, MapCoord location, Obj *weapon, Actor * foe, Actor *weapon_actor)
{
   lua_getglobal(L, "actor_attack");
   nscript_new_actor_var(L, actor->get_actor_num());
   //nscript_new_actor_var(L, foe->get_actor_num());
   uint8 num_arg = 7;
   lua_pushnumber(L, (lua_Number)location.x);
   lua_pushnumber(L, (lua_Number)location.y);
   lua_pushnumber(L, (lua_Number)location.z);
   if(weapon == NULL)
      nscript_new_actor_var(L, (weapon_actor ? weapon_actor : actor)->get_actor_num()); // (D2b-2a: another actor record as the weapon)
   else
      nscript_obj_new(L, weapon);
   if(foe == NULL)
      lua_pushnil(L);
   else
      nscript_new_actor_var(L, foe->get_actor_num());
   // plan 109i-42 §147: the 7th argument marks a player attack (Actor::attack is reached only from Player::attack); the
   // U6 script then takes 0x15747 / 0x2D865's b6b3 - the raw 0x2B8E1 record of the target square - as the first ds:EC9E
   lua_pushboolean(L, 1);

   if(call_function("actor_attack", num_arg, 1) == false)
   {
      return false;
   }
   bool ok = !lua_isboolean(L,-1) || lua_toboolean(L,-1) != 0;
   lua_pop(L,1);
   if(!ok) return false;

   Game::get_game()->get_map_window()->updateBlacking(); // the script might have updated the blocking objects. eg broken a door.
   return true;
}

bool Script::call_load_game(NuvieIO *objlist)
{
	return call_loadsave_game("load_game", objlist);
}

bool Script::call_selftest_after_load()
{
    if(!getenv("U6_SELFTEST") || u6_after_load_running) return true;
    lua_getglobal(L,"u6_selftest_after_load");
    if(!lua_isfunction(L,-1)) { lua_pop(L,1); return true; }
    u6_after_load_running=true;
    bool result=call_function("u6_selftest_after_load",0,0);
    u6_after_load_running=false;
    return result;
}

void Script::call_selftest_rest(const char *at, int v)
{
    lua_getglobal(L,"u6_selftest_rest");
    if(!lua_isfunction(L,-1)) { lua_pop(L,1); return; }
    lua_pushstring(L,at); lua_pushinteger(L,v);
    call_function("u6_selftest_rest",2,0);
}

bool Script::call_save_game(NuvieIO *objlist)
{
	return call_loadsave_game("save_game", objlist);
}

bool Script::call_loadsave_game(const char *function, NuvieIO *objlist)
{
	g_objlist_file = objlist;
	lua_getglobal(L, function);

	bool result = call_function(function, 0, 0);

	// [U6 orig] plan 110c-2: ds:2C6F (fished this hour) is in the saved block (objlist 0x1C16)
	Game *game = Game::get_game();
	if(objlist && game->get_game_type() == NUVIE_GAME_U6)
	{
		U6UseCode *uc = (U6UseCode *)game->get_usecode();
		if(!strcmp(function, "load_game"))
			uc->u6_fish_load(objlist);
		else
			uc->u6_fish_save(objlist);
	}

	g_objlist_file = NULL;
	return result;
}

bool Script::call_actor_map_dmg(Actor *actor, MapCoord location)
{

   lua_getglobal(L, "actor_map_dmg");
   nscript_new_actor_var(L, actor->get_actor_num());
   //nscript_new_actor_var(L, foe->get_actor_num());
   lua_pushnumber(L, (lua_Number)location.x);
   lua_pushnumber(L, (lua_Number)location.y);
   lua_pushnumber(L, (lua_Number)location.z);

   if(!call_function("actor_map_dmg", 4, 1)) return false;
   bool ok = !lua_isboolean(L,-1) || lua_toboolean(L,-1) != 0;
   lua_pop(L,1);
   return ok;
}

/* [U6 orig] egg_spawn 0x366B0:196-207 prints Shamino's "I hear something to the %s!" after a hatch that
 * created an EVIL/CHAOTIC actor from a non-temporary egg; the rule lives in u6/actor.lua egg_hatched(). */
bool Script::call_egg_hatched(uint16 x, uint16 y, uint8 z, bool evil_spawned)
{
   lua_getglobal(L, "egg_hatched");
   lua_pushnumber(L, (lua_Number)x);
   lua_pushnumber(L, (lua_Number)y);
   lua_pushnumber(L, (lua_Number)z);
   lua_pushboolean(L, evil_spawned);

   return call_function("egg_hatched", 4, 0);
}

bool Script::call_actor_tile_dmg(Actor *actor, uint16 tile_num)
{

   lua_getglobal(L, "actor_tile_dmg");
   nscript_new_actor_var(L, actor->get_actor_num());
   lua_pushnumber(L, (lua_Number)tile_num);


   if(!call_function("actor_tile_dmg", 2, 1)) return false;
   bool ok = !lua_isboolean(L,-1) || lua_toboolean(L,-1) != 0;
   lua_pop(L,1);
   return ok;
}

bool Script::call_actor_wound_msg(Actor *actor)
{
   lua_getglobal(L, "actor_wound_msg");
   nscript_new_actor_var(L, actor->get_actor_num());
   return call_function("actor_wound_msg", 1, 0);
}

bool Script::call_wing_strike_hit(Actor *actor)
{
   lua_getglobal(L, "u6_wing_strike_hit");
   nscript_new_actor_var(L, actor->get_actor_num());
   if(!call_function("u6_wing_strike_hit", 1, 1)) return false;
   bool ok = !lua_isboolean(L,-1) || lua_toboolean(L,-1) != 0;
   lua_pop(L,1);
   return ok;
}

bool Script::call_actor_hit(Actor *actor, uint8 dmg, bool display_hit_msg, bool no_hit_anim)
{
   lua_getglobal(L, "actor_hit");
   nscript_new_actor_var(L, actor->get_actor_num());
   lua_pushnumber(L, (lua_Number)dmg);
   // no_hit_anim: actor_hit's 4th argument (attacker nil) - Actor.u6_hit(a, false), ds:1968 = 0 (plan 109 §513 F8a)
   if(no_hit_anim) { lua_pushnil(L); lua_pushboolean(L, true); }

   if(call_function("actor_hit", no_hit_anim ? 4 : 2, 2) == false)
	   return false;
   bool ok = !lua_isboolean(L,-1) || lua_toboolean(L,-1) != 0;
   lua_pop(L,2);
   if(!ok) return false;

   if(display_hit_msg)
   {
	   lua_getglobal(L, "actor_hit_msg");
	   nscript_new_actor_var(L, actor->get_actor_num());

	   return call_function("actor_hit_msg", 1, 0);
   }

   return true;
}

bool Script::call_look_obj(Obj *obj)
{
   lua_getglobal(L, "look_obj");

   nscript_obj_new(L, obj);

   if(call_function("look_obj", 1, 1) == false)
	   return false;

   return lua_toboolean(L,-1);
}

int Script::call_obj_get_readiable_location(Obj *obj)
{
   lua_getglobal(L, "obj_get_readiable_location");

   nscript_obj_new(L, obj);

   if(call_function("obj_get_readiable_location", 1, 1) == false)
	   return -1;

   return lua_tointeger(L,-1);
}

uint8 Script::actor_get_max_magic_points(Actor *actor)
{
	lua_getglobal(L, "actor_get_max_magic_points");
	nscript_new_actor_var(L, actor->get_actor_num());

	if(call_function("actor_get_max_magic_points", 1, 1) == false)
		return 0;
	return (uint8)lua_tointeger(L,-1);
}

bool Script::call_actor_get_obj(Actor *actor, Obj *obj, Obj *container)
{
   int num_args = 2;
   lua_getglobal(L, "actor_get_obj");
   nscript_new_actor_var(L, actor->get_actor_num());
   nscript_obj_new(L, obj);

   if(container)
   {
      nscript_obj_new(L, container);
      num_args++;
   }
   if(call_function("actor_get_obj", num_args, 1) == false)
	   return false;

   return lua_toboolean(L,-1);
}

/* [U6 orig] the party-mode reset 0x2B1AC clears the Shamino "I hear something" flag ds:17B6 (u6/actor.lua egg_hatched). */
void Script::u6_rearm_hear_something_warning()
{
   lua_pushboolean(L, 0);
   lua_setglobal(L, "g_hear_something_warned");
}

/* [U6 orig] plan 109 §513 2b EBB2 E5: ds:EBB2 as the Lua global g_u6_spell_result (actor.lua 11; the stores are 0..0xFF) - the
 * out-of-range byte writes / reads ds:E6F9 + 04B3 reach it as N 0x4B9 (ViewManager). Stack balanced; a non-number reads 0 */
uint8 Script::u6_spell_result()
{
   lua_getglobal(L, "g_u6_spell_result");
   uint8 v = lua_isnumber(L, -1) ? (uint8)((int)lua_tointeger(L, -1) & 0xFF) : 0;
   lua_pop(L, 1);
   return v;
}

void Script::u6_set_spell_result(uint8 v)
{
   lua_pushinteger(L, v);
   lua_setglobal(L, "g_u6_spell_result");
}

// plan 113s S3c-7: the Lua global is there and true
bool Script::u6_global_true(const char *name)
{
   lua_getglobal(L, name);
   const bool v = lua_toboolean(L, -1) != 0;
   lua_pop(L, 1);
   return v;
}

bool Script::u6_creature_type(int t)
{
   lua_getglobal(L, "actor_tbl");
   bool r = false;
   if(lua_istable(L, -1))
     {
      lua_rawgeti(L, -1, t);
      r = !lua_isnil(L, -1);
      lua_pop(L, 1);
     }
   lua_pop(L, 1);
   return r;
}

int Script::u6_n_word_byte(const char *name, bool hi, int v, int nil_word)
{
   lua_getglobal(L, "u6_n_word_byte");
   lua_pushstring(L, name);
   lua_pushboolean(L, hi);
   if(v < 0) lua_pushnil(L); else lua_pushinteger(L, v);
   lua_pushinteger(L, nil_word);
   if(lua_pcall(L, 4, 1, 0) != 0)
   {
      ConsoleAddError(std::string("u6_n_word_byte: ") + lua_tostring(L, -1));
      lua_pop(L, 1);
      return -1;
   }
   int r = lua_isnumber(L, -1) ? (int)lua_tointeger(L, -1) : -1;
   lua_pop(L, 1);
   return r;
}

bool Script::call_actor_move_towards_loc(Actor *actor, sint16 x, sint16 y)
{
   lua_getglobal(L, "actor_move_towards_loc");
   nscript_new_actor_var(L, actor->get_actor_num());
   lua_pushinteger(L, x);
   lua_pushinteger(L, y);
   if(call_function("actor_move_towards_loc", 3, 1) == false)
      return false;
   bool moved = lua_isnumber(L, -1) && lua_tointeger(L, -1) == 1; // Lua 0 is truthy; compare the integer
   lua_pop(L, 1);
   return moved;
}

bool Script::call_actor_corpser_regurgitation(Actor *actor)
{
   lua_getglobal(L, "actor_corpser_regurgitation");
   nscript_new_actor_var(L, actor->get_actor_num());
   // plan 109i-34: U6 reads the result - false is a refused hit (actor_hit), nil / anything else carries on
   const bool checked = gametype == NUVIE_GAME_U6;
   if(call_function("actor_corpser_regurgitation", 1, checked ? 1 : 0) == false)
      return false;
   if(checked)
   {
      bool good = !lua_isboolean(L, -1) || lua_toboolean(L, -1) != 0;
      lua_pop(L, 1);
      return good;
   }
   return true;
}

bool Script::call_actor_subtract_movement_points(Actor *actor, uint8 points)
{
   lua_getglobal(L, "subtract_movement_pts");
   nscript_new_actor_var(L, actor->get_actor_num());
   lua_pushnumber(L, (lua_Number)points);

   const bool checked=gametype==NUVIE_GAME_U6;
   if(call_function("subtract_movement_pts", 2, checked ? 1 : 0) == false)
	   return false;

   if(checked)
   {
      bool good=!lua_isboolean(L,-1) || lua_toboolean(L,-1)!=0;
      lua_pop(L,1);return good;
   }

   return true;
}

bool Script::call_actor_resurrect(Actor *actor)
{
   lua_getglobal(L, "actor_resurrect");
   nscript_new_actor_var(L, actor->get_actor_num());

   if(call_function("actor_resurrect", 1, 0) == false)
	   return false;

   return true;
}

bool Script::call_u6_rest_guard_turn(Actor *actor)
{
   lua_getglobal(L, "u6_rest_guard_turn");
   nscript_new_actor_var(L, actor->get_actor_num());
   if(!call_function("u6_rest_guard_turn", 1, 1)) return false;
   bool ok=!(lua_isboolean(L,-1) && !lua_toboolean(L,-1));
   lua_pop(L,1);
   return ok;
}

uint8 Script::call_actor_str_adj(Actor *actor)
{
  lua_getglobal(L, "actor_str_adj");
  nscript_new_actor_var(L, actor->get_actor_num());

  if(call_function("actor_str_adj", 1, 1) == false)
    return 0;
  uint8 value = (uint8)lua_tointeger(L,-1);
  lua_pop(L,1);
  return value;
}

uint8 Script::call_actor_dex_adj(Actor *actor)
{
  lua_getglobal(L, "actor_dex_adj");
  nscript_new_actor_var(L, actor->get_actor_num());

  if(call_function("actor_dex_adj", 1, 1) == false)
    return 0;
  uint8 value = (uint8)lua_tointeger(L,-1);
  lua_pop(L,1);
  return value;
}

uint8 Script::call_actor_int_adj(Actor *actor)
{
  lua_getglobal(L, "actor_int_adj");
  nscript_new_actor_var(L, actor->get_actor_num());

  if(call_function("actor_int_adj", 1, 1) == false)
    return 0;
  uint8 value = (uint8)lua_tointeger(L,-1);
  lua_pop(L,1);
  return value;
}

bool Script::call_use_keg(Obj *obj)
{
   lua_getglobal(L, "use_keg");

   nscript_obj_new(L, obj);

   if(call_function("use_keg", 1, 1) == false)
	   return false;
   bool good=!lua_isboolean(L,-1) || lua_toboolean(L,-1)!=0;
   lua_pop(L,1);return good;
}

bool Script::call_explode_obj(Obj *obj)
{
   lua_getglobal(L,"explode_obj");nscript_obj_new(L,obj);
   if(!call_function("explode_obj",1,1)) return false;
   bool good=!lua_isboolean(L,-1) || lua_toboolean(L,-1)!=0;
   lua_pop(L,1);return good;
}

bool Script::call_has_usecode(Obj *obj, UseCodeEvent usecode_type)
{
  lua_getglobal(L, "has_usecode");

  nscript_obj_new(L, obj);
  lua_pushnumber(L, (lua_Number)usecode_type);

  if(call_function("has_usecode", 2, 1) == false)
    return false;

  return lua_toboolean(L,-1);
}

ScriptThread *Script::call_use_obj(Obj *obj, Actor *actor)
{
  ScriptThread *t = NULL;
  lua_State *s;

  s = lua_newthread(L);

  lua_getglobal(s, "use_obj");

  nscript_obj_new(s, obj);
  nscript_new_actor_var(s, actor->get_actor_num());

  //FIXME wrap stacktrace dumping logic here as per call_function method.

  t = new ScriptThread(s, 2);
  //if(nscript_call_function(L, "use_obj", 2, 0, true) == false)
  //  return false;

  return t;
}

bool Script::call_ready_obj(Obj *obj, Actor *actor)
{
  lua_getglobal(L, "ready_obj");

  nscript_obj_new(L, obj);
  nscript_new_actor_var(L, actor->get_actor_num());

  if(call_function("ready_obj", 2, 1) == false)
    return false;

  return lua_toboolean(L,-1);
}

bool Script::call_move_obj(Obj *obj, sint16 rel_x, sint16 rel_y)
{
  lua_getglobal(L, "move_obj");

  nscript_obj_new(L, obj);
  lua_pushnumber(L, (lua_Number)rel_x);
  lua_pushnumber(L, (lua_Number)rel_y);

  if(call_function("move_obj", 3, 1) == false)
    return false;

  return lua_toboolean(L,-1);
}

bool Script::call_handle_alt_code(uint16 altcode)
{
   lua_getglobal(L, "handle_alt_code");
   lua_pushnumber(L, (lua_Number)altcode);

   if(call_function("handle_alt_code", 1, 0) == false)
     return false;

   return true;
}

bool Script::call_magic_get_spell_list(Spell **spell_list)
{
	lua_getglobal(L, "magic_get_spell_list");

	if(call_function("magic_get_spell_list", 0, 1) == false)
		return false;

	for(int i=1;;i++)
	{
		lua_pushinteger(L, i);
		lua_gettable(L, -2);

		if(!lua_istable(L, -1)) //we've hit the end of our targets
		{
			printf("end = %d",i);
			lua_pop(L, 1);
			break;
		}

		uint16 num;
		uint8 re;
		char name[13];
		char invocation[5];

		get_tbl_field_uint16(L, "spell_num", &num);
		get_tbl_field_uint8(L, "reagents", &re);
		get_tbl_field_string(L, "name", name, 12);
		get_tbl_field_string(L, "invocation", invocation, 4);

		if(num < 256 && spell_list[num] == NULL)
		{
			spell_list[num] = new Spell((uint8)num, (const char *)name, (const char *)invocation, re);
			printf("num = %d, reagents = %d, name = %s invocation = %s\n", num, re, name, invocation);
		}

		lua_pop(L, 1);
	}

	return true;
}

bool Script::call_actor_use_effect(Obj *effect_obj, Actor *actor)
{
	lua_getglobal(L, "actor_use_effect");
	nscript_new_actor_var(L, actor->get_actor_num());
	nscript_obj_new(L, effect_obj);

	return call_function("actor_use_effect", 2, 0);
}

bool Script::call_u6_trap_effect(Actor *actor, uint16 x, uint16 y)
{
	lua_getglobal(L, "u6_trap_effect");
	nscript_new_actor_var(L, actor->get_actor_num());
	lua_pushinteger(L, x);
	lua_pushinteger(L, y);

	if(!call_function("u6_trap_effect", 3, 1)) return false;
	bool ok = !lua_isboolean(L,-1) || lua_toboolean(L,-1) != 0;
	lua_pop(L,1);
	return ok;
}

bool Script::call_can_get_obj_override(Obj *obj)
{
	lua_getglobal(L, "can_get_obj_override");
	nscript_obj_new(L, obj);

	if(call_function("can_get_obj_override", 1, 1) == false)
		return false;

   return lua_toboolean(L,-1);
}

bool Script::call_out_of_ammo(Actor *attacker, Obj *weapon, bool print_message, Actor *weapon_actor)
{
	lua_getglobal(L, "out_of_ammo");
	nscript_new_actor_var(L, attacker->get_actor_num());
	if(weapon == NULL)
		nscript_new_actor_var(L, (weapon_actor ? weapon_actor : attacker)->get_actor_num()); // (plan 109 §513 D2b-2a)
	else
		nscript_obj_new(L, weapon);
	lua_pushboolean(L, print_message);

	if(call_function("out_of_ammo", 3, 1) == false)
		return false;

	return lua_toboolean(L,-1);
}

bool Script::call_is_avatar_dead()
{
	lua_getglobal(L, "is_avatar_dead");
	if(call_function("is_avatar_dead", 0, 1) == false)
		return false;
	bool dead=lua_toboolean(L,-1)!=0;
    lua_pop(L,1);
    return dead;
}

bool Script::call_is_ranged_select(UseCodeType operation)
{
  lua_getglobal(L, "is_ranged_select");
  lua_pushstring(L, useCodeTypeToString(operation));

  if(call_function("is_ranged_select", 1, 1) == false)
    return false;
  return lua_toboolean(L,-1);
}

bool Script::call_function(const char *func_name, int num_args, int num_return, bool print_stacktrace)
{
	int start_idx = lua_gettop(L);
	int error_index = 0;

	if(print_stacktrace)
	{
		error_index = lua_gettop(L) - num_args;
		lua_pushcfunction(L, lua_error_handler);
		lua_insert(L, error_index);
	}

	int result = lua_pcall(L, num_args, num_return, error_index);
	if(result != 0)
	{
		if(!nscript_window_closed) // (plan 113e: the window closed during a cutscene is no error)
			DEBUG(0, LEVEL_ERROR, "Script Error: %s(), %s\n", func_name, luaL_checkstring(L, -1));
		nscript_window_closed = false;
		lua_pop(L,1);
	}

	if(print_stacktrace)
	{
		lua_remove(L, error_index);
	}

	if(lua_gettop(L) + num_args + 1 != start_idx + num_return)
		DEBUG(0, LEVEL_ERROR, "lua stack error!");

	return (result != 0) ? false : true;
}

ScriptThread *Script::call_function_in_thread(const char *function_name)
{
   ScriptThread *t = NULL;
   lua_State *s;

   s = lua_newthread(L);

   lua_getglobal(s, function_name);

   //FIXME wrap stacktrace dumping logic here as per call_function method.

   t = new ScriptThread(s, 0);

   return t;
}

bool Script::run_lua_file(const char *filename)
{
	std::string dir, path;
	Script::get_script()->get_config()->value("config/datadir", dir, "");

	build_path(dir, "scripts", path);
	dir = path;
	build_path(dir, filename, path);

	if(luaL_loadfile(L, path.c_str()) != 0)
	{
		DEBUG(0, LEVEL_ERROR, "loading script file %s", path.c_str() );
		return false;
	}

	return call_function(path.c_str(), 0, 0);
}

bool Script::call_moonstone_set_loc(uint8 phase, MapCoord location)
{
   lua_getglobal(L, "moonstone_set_loc");

   lua_pushnumber(L, (lua_Number)phase);
   lua_pushnumber(L, (lua_Number)location.x);
   lua_pushnumber(L, (lua_Number)location.y);
   lua_pushnumber(L, (lua_Number)location.z);

   return call_function("moonstone_set_loc", 4, 0);
}

MapCoord Script::call_moonstone_get_loc(uint8 phase)
{
   MapCoord loc(0,0,0);

   lua_getglobal(L, "moonstone_get_loc");

   lua_pushnumber(L, (lua_Number)phase);

   if(call_function("moonstone_get_loc", 1, 1) == false)
	   return loc;

   get_tbl_field_uint16(L, "x", &loc.x);
   get_tbl_field_uint16(L, "y", &loc.y);
   get_tbl_field_uint8(L, "z", &loc.z);

   return loc;
}

bool Script::call_update_moongates(bool visible)
{
   lua_getglobal(L, "update_moongates");

   lua_pushboolean(L, visible);

   return call_function("update_moongates", 1, 0);
}

bool Script::call_advance_time(uint16 minutes)
{
	lua_getglobal(L, "advance_time");

	lua_pushnumber(L, (lua_Number)minutes);

	if(!call_function("advance_time", 1, 1)) return false;
	bool ok = !lua_isboolean(L,-1) || lua_toboolean(L,-1) != 0;
	lua_pop(L,1);
	return ok;
}

bool Script::call_set_g_show_stealing(bool stealing)
{
	lua_getglobal(L, "set_g_show_stealing");
	lua_pushboolean(L, stealing);

	if(call_function("set_g_show_stealing", 1, 0) == false)
		return false;
	return true;
}

uint8 Script::call_get_combat_range(uint16 absx, uint16 absy)
{
	lua_getglobal(L, "get_combat_range");
	lua_pushnumber(L, (lua_Number)absx);
	lua_pushnumber(L, (lua_Number)absy);
	if(call_function("get_combat_range", 2, 1) == false)
		return 9;
	return (uint8)lua_tointeger(L,-1);
}

uint8 Script::call_get_weapon_range(uint16 obj_n)
{
	lua_getglobal(L, "get_weapon_range");
	lua_pushnumber(L, (lua_Number)obj_n);
	if(call_function("get_weapon_range", 1, 1) == false)
		return 1;
	return (uint8)lua_tointeger(L,-1);
}

uint8 Script::call_play_midgame_sequence(uint16 seq_num)
{
  lua_getglobal(L, "play_midgame_sequence");
  lua_pushnumber(L, (lua_Number)seq_num);
  if(call_function("play_midgame_sequence", 1, 1) == false)
    return 1;
  return (uint8)lua_tointeger(L,-1);
}

bool Script::call_talk_script(uint8 script_number)
{
  lua_getglobal(L, "talk_script");
  lua_pushnumber(L, (lua_Number)script_number);
  if(call_function("talk_script", 1, 0) == false)
    return false;
  return true;
}

bool Script::call_talk_to_obj(Obj *obj) {
   lua_getglobal(L, "talk_to_obj");

   nscript_obj_new(L, obj);

   if(call_function("talk_to_obj", 1, 1) == false)
      return false;

   return (bool)lua_toboolean(L,-1);
}

bool Script::call_talk_to_actor(Actor *actor) {
   lua_getglobal(L, "talk_to_actor");

   nscript_new_actor_var(L, actor->get_actor_num());

   if(call_function("talk_to_actor", 1, 1) == false)
      return false;

   return (bool)lua_toboolean(L, -1);
}

bool Script::call_is_container_obj(uint16 obj_n)
{
    lua_getglobal(L, "is_container_obj");
    lua_pushnumber(L, (lua_Number)obj_n);
    call_function("is_container_object", 1, 1);
    return (bool)lua_toboolean(L,-1);
}

uint8 Script::call_get_portrait_number(Actor *actor)
{
   lua_getglobal(L, "get_portrait_number");
   nscript_new_actor_var(L, actor->get_actor_num());
   if(call_function("get_portrait_number", 1, 1) == false)
      return 1;
   return (uint8)lua_tointeger(L,-1);
}

bool Script::call_player_attack()
{
   lua_getglobal(L, "player_attack");

   return call_function("player_attack", 0, 0);
}

uint16 Script::call_get_tile_to_object_mapping(uint16 tile_n)
{
	lua_getglobal(L, "get_tile_to_object_mapping");
	lua_pushnumber(L, (lua_Number)tile_n);
	call_function("get_tile_to_object_mapping", 1, 1);
	return(lua_tounsigned(L,-1));
}

bool Script::call_is_tile_object(uint16 obj_n)
{
	lua_getglobal(L, "is_tile_object");
	lua_pushnumber(L, (lua_Number)obj_n);
	call_function("is_tile_object", 1, 1);
	return(lua_toboolean(L,-1));
}

ScriptThread *Script::new_thread(const char *scriptfile)
{
   ScriptThread *t = NULL;
   lua_State *s;

   s = lua_newthread(L);
   lua_getglobal(s, "run_script");
   lua_pushstring(s, scriptfile);

   t = new ScriptThread(s, 1);

   return t;
}

ScriptThread *Script::new_thread_from_string(const char *script)
{
   ScriptThread *t = NULL;
   lua_State *s;

   s = lua_newthread(L);

   if(luaL_loadbuffer(s, script, strlen(script), "nuvie") != 0)
      return NULL;

   t = new ScriptThread(s, 0);

   return t;
}

bool nscript_get_location_from_args(lua_State *L, uint16 *x, uint16 *y, uint8 *z, int lua_stack_offset)
{
   if(lua_istable(L, lua_stack_offset))
   {
      if(!get_tbl_field_uint8(L, "z", z, lua_stack_offset)) return false;
      if(!get_tbl_field_as_wrapped_coord(L, "x", x, *z, lua_stack_offset)) return false;
      if(!get_tbl_field_as_wrapped_coord(L, "y", y, *z, lua_stack_offset)) return false;
   }
   else
   {
      if(lua_isnil(L, lua_stack_offset)) return false;
      *z = (uint8)luaL_checkinteger(L,  lua_stack_offset + 2);
      *x = wrap_signed_coord((sint16)luaL_checkinteger(L, lua_stack_offset), *z);
      *y = wrap_signed_coord((sint16)luaL_checkinteger(L, lua_stack_offset + 1), *z);
   }

   return true;
}

Obj *nscript_get_obj_from_args(lua_State *L, int lua_stack_offset)
{
	   Obj **s_obj = (Obj **)luaL_checkudata(L, lua_stack_offset, "nuvie.Obj");
	   if(s_obj == NULL)
		   return NULL;

	   return *s_obj;
}

void nscript_new_obj_var(lua_State *L, Obj *obj)
{
	Obj **p_obj;
    p_obj = (Obj **)lua_newuserdata(L, sizeof(Obj *));

    luaL_getmetatable(L, "nuvie.Obj");
    lua_setmetatable(L, -2);

    *p_obj = obj;

    nscript_inc_obj_ref_count(obj);
}

/***
Create a new Obj.
This function can clone and existing object or create a new object from one or more parameters.
@function Obj.new
@tparam[opt] Obj obj Object to clone
@int[opt] obj_n Object number
@int[opt] frame_n Frame number
@int[opt] quality Quality
@int[opt] qty Quantity
@int[opt] x x map position
@int[opt] y y map position
@int[opt] z z map position
@treturn Obj The newly created object
@within Object
 */
static int nscript_obj_newobj(lua_State *L)
{
   return nscript_obj_new(L, NULL);
}

int nscript_obj_new(lua_State *L, Obj *obj)
{
   Obj **p_obj;

   p_obj = (Obj **)lua_newuserdata(L, sizeof(Obj *));

   luaL_getmetatable(L, "nuvie.Obj");
   lua_setmetatable(L, -2);

   if(obj == NULL)
   {
      obj = new Obj();

      if(lua_gettop(L) > 1) // do we have arguments?
      {
         if(lua_isuserdata(L, 1)) // do we have an obj
         {
            if(nscript_obj_init_from_obj(L, obj) == false)
               return 0;
         }
         else // init object from arguments
         {
            if(nscript_obj_init_from_args(L, lua_gettop(L) - 1, obj) == false)
               return 0;
         }
      }
   }

   *p_obj = obj;

   nscript_inc_obj_ref_count(obj);

   return 1;
}

sint32 nscript_inc_obj_ref_count(Obj *obj)
{
   ScriptObjRef *obj_ref;
   iAVLKey key = (iAVLKey)obj;

   obj_ref = (ScriptObjRef *)iAVLSearch(script_obj_list, key);
   if(obj_ref == NULL)
   {
      obj->set_in_script(true); // mark as being used by script engine.
      obj_ref =  new ScriptObjRef();
      obj_ref->key = (iAVLKey)obj;
      iAVLInsert(script_obj_list, obj_ref);
   }

   obj_ref->refcount++;

   return (sint32)obj_ref->refcount;
}

sint32 nscript_dec_obj_ref_count(Obj *obj)
{
   ScriptObjRef *obj_ref;
   iAVLKey key = (iAVLKey)obj;

   obj_ref = (ScriptObjRef *)iAVLSearch(script_obj_list, key);
   if(obj_ref == NULL)
      return -1;


   obj_ref->refcount--;

   if(obj_ref->refcount == 0)
   {
      iAVLDelete(script_obj_list, key);
      delete obj_ref;
      obj->set_in_script(false); //nolonger being referenced by the script engine.
      return 0;
   }

   return obj_ref->refcount;
}

inline bool nscript_obj_init_from_obj(lua_State *L, Obj *s_obj)
{
   Obj **tmp_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   if(tmp_obj == NULL)
     return false;

   Obj *ptr = *tmp_obj;
   if(ptr == NULL)
      return false;

   s_obj->obj_n = ptr->obj_n;
   s_obj->frame_n = ptr->frame_n;
   s_obj->quality = ptr->quality;
   s_obj->qty = ptr->qty;
   s_obj->x = ptr->x;
   s_obj->y = ptr->y;
   s_obj->z = ptr->z;

   return true;
}

inline bool nscript_obj_init_from_args(lua_State *L, int nargs, Obj *s_obj)
{
   uint8 i = nargs;

   if(i)
   {
      if(!lua_isnil(L, 1))
         s_obj->obj_n = (uint16)lua_tointeger(L, 1);
      i--;
   }

   if(i)
   {
      if(!lua_isnil(L, 2))
         s_obj->frame_n = (uint8)lua_tointeger(L, 2);
      i--;
   }

   if(i)
   {
      if(!lua_isnil(L, 3))
         s_obj->quality = (uint8)lua_tointeger(L, 3);
      i--;
   }

   if(i)
   {
      if(!lua_isnil(L, 4))
         s_obj->qty = (uint16)lua_tointeger(L, 4);
      i--;
   }

   if(i)
   {
      if(!lua_isnil(L, 5))
         s_obj->x = (uint16)lua_tointeger(L, 5);
      i--;
   }

   if(i)
   {
      if(!lua_isnil(L, 6))
         s_obj->y = (uint16)lua_tointeger(L, 6);
      i--;
   }

   if(i)
   {
      if(!lua_isnil(L, 7))
         s_obj->z = (uint8)lua_tointeger(L, 7);
      i--;
   }

   return true;
}

static int nscript_obj_gc(lua_State *L)
{
   //DEBUG(0, LEVEL_INFORMATIONAL, "\nObj garbage Collection!\n");

   Obj **p_obj = (Obj **)lua_touserdata(L, 1);
   Obj *obj;

   if(p_obj == NULL)
      return false;

   obj = *p_obj;

   if(nscript_dec_obj_ref_count(obj) == 0) // no longer referenced by the script engine
   {
      // remove object if it is not referenced by the game engine.
      if(obj->get_engine_loc() == OBJ_LOC_NONE)
         delete_obj(obj);
   }

   return 0;
}

/*
   static inline Obj *nscript_get_obj_ptr(ScriptObj *s_obj)
   {
   if(s_obj)
   {
    if(s_obj->obj_ptr)
      return s_obj->obj_ptr;
    else
      return &s_obj->script_obj;
   }

   return NULL;
   }
 */

static void nscript_update_obj_location_variables(Obj *obj, uint16 x, uint16 y, uint8 z)
{
  if(obj->is_on_map())
  {
    Game::get_game()->get_obj_manager()->move(obj, x, y, z);
  }
  else
  {
    obj->x = x;
    obj->y = y;
    obj->z = z;
  }
}

static int nscript_obj_set(lua_State *L)
{
   Obj **s_obj;
   Obj *obj;
   //Obj *ptr;
   const char *key;

   s_obj = (Obj **)lua_touserdata(L, 1);
   if(s_obj == NULL)
      return 0;

   obj = *s_obj;
   if(obj == NULL)
      return 0;

   // ptr = nscript_get_obj_ptr(s_obj);

   key = lua_tostring(L, 2);

   if(!strcmp(key, "x"))
   {
      nscript_update_obj_location_variables(obj, (uint16)lua_tointeger(L, 3), obj->y, obj->z);
      return 0;
   }

   if(!strcmp(key, "y"))
   {
      nscript_update_obj_location_variables(obj, obj->x, (uint16)lua_tointeger(L, 3), obj->z);
      return 0;
   }

   if(!strcmp(key, "z"))
   {
      nscript_update_obj_location_variables(obj, obj->x, obj->y, (uint8)lua_tointeger(L, 3));
      return 0;
   }

   if(!strcmp(key, "obj_n"))
   {
      obj->obj_n = (uint16)lua_tointeger(L, 3);
      return 0;
   }

   if(!strcmp(key, "frame_n"))
   {
      obj->frame_n = (uint8)lua_tointeger(L, 3);
      return 0;
   }

   if(!strcmp(key, "quality"))
   {
      obj->quality = (uint8)lua_tointeger(L, 3);
      return 0;
   }

   if(!strcmp(key, "qty"))
   {
      obj->qty = (uint8)lua_tointeger(L, 3);
      return 0;
   }

   if(!strcmp(key, "status"))
   {
      obj->status = (uint8)lua_tointeger(L, 3);
      return 0;
   }

   if(!strcmp(key, "invisible"))
   {
      obj->set_invisible((bool)lua_toboolean(L, 3));
      return 0;
   }

   if(!strcmp(key, "ok_to_take"))
   {
	   obj->set_ok_to_take((bool)lua_toboolean(L, 3));
	   return 0;
   }

   if(!strcmp(key, "temporary"))
   {
	   obj->set_temporary((bool)lua_toboolean(L, 3));
	   return 0;
   }

   return 0;
}

static int nscript_obj_get(lua_State *L)
{
   Obj **s_obj;
   Obj *obj;
   const char *key;

   s_obj = (Obj **)lua_touserdata(L, 1);
   if(s_obj == NULL)
      return 0;

   obj = *s_obj;
   if(obj == NULL)
      return 0;

   //ptr = nscript_get_obj_ptr(s_obj);

   key = lua_tostring(L, 2);

   if(!strcmp(key, "luatype"))
   {
      lua_pushstring(L, "obj"); return 1;
   }

   if(!strcmp(key, "x"))
   {
      lua_pushinteger(L, obj->x); return 1;
   }

   if(!strcmp(key, "y"))
   {
      lua_pushinteger(L, obj->y); return 1;
   }

   if(!strcmp(key, "z"))
   {
      lua_pushinteger(L, obj->z); return 1;
   }

   if(!strcmp(key, "obj_n"))
   {
      lua_pushinteger(L, obj->obj_n); return 1;
   }

   if(!strcmp(key, "frame_n"))
   {
      lua_pushinteger(L, obj->frame_n); return 1;
   }

   if(!strcmp(key, "quality"))
   {
      lua_pushinteger(L, obj->quality); return 1;
   }

   if(!strcmp(key, "qty"))
   {
      lua_pushinteger(L, obj->qty); return 1;
   }

   if(!strcmp(key, "name"))
   {
      ObjManager *obj_manager = Game::get_game()->get_obj_manager();
      lua_pushstring(L, obj_manager->get_obj_name(obj->obj_n, obj->frame_n));
      return 1;
   }
/*
   if(!strcmp(key, "container"))
   {
	   U6LList *obj_list = obj->container;
	   if(obj_list == NULL)
	      return 0;

	   U6Link *link = obj_list->start();

	   lua_pushcfunction(L, nscript_u6llist_iter);

	   U6Link **p_link = (U6Link **)lua_newuserdata(L, sizeof(U6Link *));
	   *p_link = link;

	   luaL_getmetatable(L, "nuvie.U6Link");
	   lua_setmetatable(L, -2);

	   return 2;
   }
*/
   if(!strcmp(key, "look_string"))
   {
      ObjManager *obj_manager = Game::get_game()->get_obj_manager();
      lua_pushstring(L, obj_manager->look_obj(obj, true)); return 1;
   }
   
   if(!strcmp(key, "on_map"))
   {
      lua_pushboolean(L, (int)obj->is_on_map()); return 1;
   }

   if(!strcmp(key, "in_container"))
   {
      lua_pushboolean(L, (int)obj->is_in_container()); return 1;
   }

   if(!strcmp(key, "readied"))
   {
      lua_pushboolean(L, (int)obj->is_readied()); return 1;
   }

   if(!strcmp(key, "stackable"))
   {
      ObjManager *obj_manager = Game::get_game()->get_obj_manager();
      lua_pushboolean(L, (int)obj_manager->is_stackable(obj)); return 1;
   }

   if(!strcmp(key, "status"))
   {
      lua_pushnumber(L, obj->status); return 1;
   }

   if(!strcmp(key, "weight"))
   {
      ObjManager *obj_manager = Game::get_game()->get_obj_manager();
      float weight = obj_manager->get_obj_weight(obj,OBJ_WEIGHT_INCLUDE_CONTAINER_ITEMS,OBJ_WEIGHT_DONT_SCALE);
      weight = floorf(weight); //get rid of the tiny fraction
      weight /= 10; //now scale.
      lua_pushnumber(L, (lua_Number)weight); return 1;
   }

   if(!strcmp(key, "tile_num"))
   {
      ObjManager *obj_manager = Game::get_game()->get_obj_manager();
      Tile *tile = obj_manager->get_obj_tile(obj->obj_n, obj->frame_n);
      lua_pushinteger(L, (int)tile->tile_num); return 1;
   }

   if(!strcmp(key, "tile_num_original"))
   {
      ObjManager *obj_manager = Game::get_game()->get_obj_manager();
      TileManager *tile_manager = Game::get_game()->get_tile_manager();
      Tile *tile = tile_manager->get_original_tile(obj_manager->get_obj_tile_num(obj->obj_n)+obj->frame_n);
      lua_pushinteger(L, (int)tile->tile_num); return 1;
   }


   if(!strcmp(key, "getable"))
   {
	   ObjManager *obj_manager = Game::get_game()->get_obj_manager();
	   lua_pushboolean(L, (int)obj_manager->can_get_obj(obj)); return 1;
   }

   if(!strcmp(key, "ok_to_take"))
   {
	   lua_pushboolean(L, (int)obj->is_ok_to_take()); return 1;
   }

   if(!strcmp(key, "parent"))
   {
     Obj *parent_container = obj->get_container_obj();
     if(parent_container)
     {
       nscript_new_obj_var(L, parent_container);
       return 1;
     }
     else if(obj->is_in_inventory()) {
       Actor *parent_actor = obj->get_actor_holding_obj();
       if(parent_actor)
       {
         nscript_new_actor_var(L, parent_actor->get_actor_num());
         return 1;
       }
     }
   }

   if(!strcmp(key, "xyz"))
   {
      lua_newtable(L);
      lua_pushstring(L, "x");
      lua_pushinteger(L, obj->x);
      lua_settable(L, -3);

      lua_pushstring(L, "y");
      lua_pushinteger(L, obj->y);
      lua_settable(L, -3);

      lua_pushstring(L, "z");
      lua_pushinteger(L, obj->z);
      lua_settable(L, -3);

      return 1;
   }

   if(!strcmp(key, "invisible"))
   {
      lua_pushboolean(L, (int)obj->is_invisible()); return 1;
   }

   return 0;
}

/***
Move an object to the map.
@function Obj.moveToMap
@tparam Obj obj Object to move
@tparam[opt] MapCoord|x,y,z location Map location. If not supplied the location will be taken from the object's x,y and z variables
@within Object
 */
/* u6_telekinesis_move(obj, dx, dy): Telekinesis' move of a map object (plan 109i-42 §173, Event::u6_telekinesis_move):
 * true when it moved. U6 only. */
static int nscript_u6_telekinesis_move(lua_State *L)
{
   Game *g = Game::get_game();
   Obj *obj = nscript_get_obj_from_args(L, 1);
   if(obj == NULL || g->get_game_type() != NUVIE_GAME_U6) return 0;
   sint16 dx = (sint16)luaL_checkinteger(L, 2), dy = (sint16)luaL_checkinteger(L, 3);
   lua_pushboolean(L, g->get_event()->u6_telekinesis_move(obj, dx, dy));
   return 1;
}

/* u6_create_food(actor, count): Create Food's 0x1B701(count, 0x81, the caster) through U6UseCode::u6_add_meat (plan 109i-42
 * §175; the shadow model's meat_add). U6 only. */
static int nscript_u6_create_food(lua_State *L)
{
   Game *g = Game::get_game();
   Actor *actor = nscript_get_actor_from_args(L, 1);
   if(actor == NULL || g->get_game_type() != NUVIE_GAME_U6) return 0;
   int count = (int)luaL_checkinteger(L, 2);
   static_cast<U6UseCode *>(g->get_usecode())->u6_add_meat(actor, count);
   return 0;
}

/* u6_spell_field(type, x, y, z): the field spells' creation through the shadow model (plan 109i-42 §174,
 * U6ObjListBridge::spell_field): 1 and the field object, 0 (Not possible), or -1 (no active shadow: the caller's own path) */
static int nscript_u6_spell_field(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   int type = (int)luaL_checkinteger(L, 1), x = (int)luaL_checkinteger(L, 2), y = (int)luaL_checkinteger(L, 3), z = (int)luaL_checkinteger(L, 4);
   Obj *made = NULL;
   int r = U6ObjListBridge::get()->spell_field(type, x, y, z, &made);
   lua_pushinteger(L, r);
   if(made) { nscript_obj_new(L, made); return 2; }
   return 1;
}

/* u6_spell_web(x, y, z): Web's nine webs around (x, y) through the shadow model (plan 109i-42 §176,
 * U6ObjListBridge::spell_web): 1 and the number made, or -1 (no active shadow: the caller's own path) */
static int nscript_u6_spell_web(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   int x = (int)luaL_checkinteger(L, 1), y = (int)luaL_checkinteger(L, 2), z = (int)luaL_checkinteger(L, 3);
   int count = 0;
   int r = U6ObjListBridge::get()->spell_web(x, y, z, &count);
   lua_pushinteger(L, r);
   lua_pushinteger(L, count);
   return 2;
}

/* u6_spell_vanish(obj): Vanish's deletion through the shadow model (plan 109i-42 §177, U6ObjListBridge::spell_vanish) -
 * the contents spilled onto the square as the original 0x1AC65: 1, or -1 (no active shadow / refused: the caller's path) */
static int nscript_u6_spell_vanish(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   Obj *obj = nscript_get_obj_from_args(L, 1);
   if(obj == NULL) return 0;
   lua_pushinteger(L, U6ObjListBridge::get()->spell_vanish(obj));
   return 1;
}

/* u6_spell_animate(obj, actor, leader): Animate's status / worktype check and 0x1AC65 through the shadow model (plan 109i-42
 * §183, U6ObjListBridge::spell_animate) - actor is Actor.new's result: nil (no free actor) stays NULL, not actor 0 as
 * nscript_get_actor_from_args would read it: 1, or -1 (no active shadow / stopped) */
static int nscript_u6_spell_animate(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   Obj *obj = nscript_get_obj_from_args(L, 1);
   if(obj == NULL) return 0;
   Actor *actor = lua_isnoneornil(L, 2) ? NULL : nscript_get_actor_from_args(L, 2);
   Actor *leader = lua_isnoneornil(L, 3) ? NULL : nscript_get_actor_from_args(L, 3);
   lua_pushinteger(L, U6ObjListBridge::get()->spell_animate(obj, actor, leader));
   return 1;
}

/* u6_spell_reappear(obj_n, frame_n, x, y, z): Reappear's object through the shadow model (plan 109i-42 §177,
 * U6ObjListBridge::spell_reappear): 1 and the object, 0 (No effect: deleted again), or -1 (no active shadow) */
static int nscript_u6_spell_reappear(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   int obj_n = (int)luaL_checkinteger(L, 1), frame_n = (int)luaL_checkinteger(L, 2);
   int x = (int)luaL_checkinteger(L, 3), y = (int)luaL_checkinteger(L, 4), z = (int)luaL_checkinteger(L, 5);
   Obj *made = NULL;
   int r = U6ObjListBridge::get()->spell_reappear((obj_n & 0x3FF) | (frame_n << 10), x, y, z, &made);
   lua_pushinteger(L, r);
   if(made) { nscript_obj_new(L, made); return 2; }
   return 1;
}

/* u6_spell_trap(obj) / u6_spell_untrap(obj): Trap / Untrap through the shadow model (plan 109i-42 §181,
 * U6ObjListBridge::spell_trap / spell_untrap): 1 done, 0 No effect, -1 no active shadow / stopped */
static int nscript_u6_spell_trap(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   Obj *obj = nscript_get_obj_from_args(L, 1);
   if(obj == NULL) return 0;
   lua_pushinteger(L, U6ObjListBridge::get()->spell_trap(obj));
   return 1;
}

/* u6_odd_spell_name(number): Detect Magic's name of a number without a spell (Magic::u6_odd_name), nil when it has one / not known */
static int nscript_u6_odd_spell_name(lua_State *L)
{
   const int n = (int)luaL_checkinteger(L, 1);
   std::string name;
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6 || n < 0 || n > 0xFF || !Magic::u6_odd_name((uint8)n, name)) return 0;
   lua_pushstring(L, name.c_str());
   return 1;
}

/* u6_odd_spell_words(number): the text of a number without a spell (Magic::u6_odd_words), nil when not known */
static int nscript_u6_odd_spell_words(lua_State *L)
{
   const int n = (int)luaL_checkinteger(L, 1);
   const char *words = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && n >= 0 && n < 0x100 ? Magic::u6_odd_words((uint8)n) : NULL;
   if(words == NULL) return 0;
   lua_pushstring(L, words);
   return 1;
}

/* u6_spell_enchant(staff, spell): Enchant's charge through the shadow model (plan 109i-42 §182,
 * U6ObjListBridge::spell_enchant): 1 made, -1 no active shadow / stopped */
static int nscript_u6_spell_enchant(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   Obj *obj = nscript_get_obj_from_args(L, 1);
   if(obj == NULL) return 0;
   lua_pushinteger(L, U6ObjListBridge::get()->spell_enchant(obj, (int)luaL_checkinteger(L, 2)));
   return 1;
}

static int nscript_u6_spell_untrap(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   Obj *obj = nscript_get_obj_from_args(L, 1);
   if(obj == NULL) return 0;
   lua_pushinteger(L, U6ObjListBridge::get()->spell_untrap(obj));
   return 1;
}

/* u6_spell_effects(mode, what): a spell's explicit 0x18F86 (mode 0), 0x18F86 + 0x12C6C (1) or ds:2A48 = 1 and both (2), 2A48 = 1, 0x1CB82 and 0x12C6C (4)
 * through the shadow model (plan 109i-42 §179, U6ObjListBridge::spell_effects): false when refused (the caller stops) */
static int nscript_u6_spell_effects(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) { lua_pushboolean(L, true); return 1; }
   int mode = (int)luaL_checkinteger(L, 1);
   const char *what = luaL_optstring(L, 2, "spell");
   if(mode < 0 || (mode > 2 && mode != 4)) return luaL_error(L, "u6_spell_effects: mode 0..2, 4");
   lua_pushboolean(L, U6ObjListBridge::get()->spell_effects(mode, what));
   return 1;
}

/* u6_armageddon(): the records' deletion of 0x25463 (plan 112d, U6ObjListBridge::armageddon); u6_party_one(): 8E50 = 1 */
static int nscript_u6_armageddon(lua_State *L)
{
   lua_pushboolean(L, Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->armageddon());
   return 1;
}

static int nscript_u6_party_one(lua_State *L)
{
   Game *g = Game::get_game();
   if(g->get_game_type() != NUVIE_GAME_U6) return 0;
   // [U6 orig] plan 112e E2: 0x25463 leaves 2C54 = k: k == 1 equals the new count (the runtime alias, as LEAVE's), above it the
   // deleted member stays selected until 0x2AB7A meets a WT-2 member of the roster
   Player *pl = g->get_player();
   // plan 112f R4a: aboard 2C54 = 8E50 = n; armageddon() kept it before the vehicle's deletion
   const int k = U6ObjListBridge::get()->arma_sel >= 0 ? U6ObjListBridge::get()->arma_sel : pl->u6_selected_slot();
   U6ObjListBridge::get()->arma_sel = -1;
   g->get_party()->u6_roster_one();
   if(k > g->get_party()->get_party_size() && g->get_party()->is_in_vehicle() && pl->get_actor()->get_actor_num() == 0
      && U6ObjListBridge::get()->active() && (k > 15 ? U6ObjListBridge::get()->ds_get(0x3533 + k) : g->get_party()->u6_raw_roster()[k]) == 0)
   {
     pl->u6_past = k; // plan 112f R4c: the ship goes on under roster[k] = 0
     if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST armageddon: 2C54 %d past count %d on the ship, the party inside\n", k, g->get_party()->get_party_size());
   }
   else if(k > 0 && U6ObjListBridge::get()->active()) pl->u6_restore_selector(k, "armageddon");
   return 0;
}

/* u6_flight_effects(what): the in-flight effects of the drawn path map_los_range_check just computed (plan 109 §513 F1,
 * U6ObjListBridge::flight_effects): false when refused (a named stop of the shadow model) */
static int nscript_u6_flight_effects(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) { lua_pushboolean(L, true); return 1; }
   lua_pushboolean(L, U6ObjListBridge::get()->flight_effects(luaL_optstring(L, 1, "flight")));
   return 1;
}

/* u6_flight_ready(): the flight's pictures will come with u6_flight_effects (plan 128) - nothing to draw before */
static int nscript_u6_flight_ready(lua_State *L)
{
   lua_pushboolean(L, Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->flight_ready());
   return 1;
}

/* u6_read_keeps_focus(): Pickpocket's victim read puts ds:0492 back when it is over (0x2428F-0x24298; plan 128) */
static int nscript_u6_read_keeps_focus(lua_State *L)
{
   Magic *magic = Game::get_game()->get_magic();
   if(magic && Game::get_game()->get_game_type() == NUVIE_GAME_U6) magic->u6_read_keeps = !magic->u6_target_given();
   return 0;
}

/* u6_spell_dispel_field(x, y, z): Dispel Field's search and deletion through the shadow model (plan 109i-42 §178,
 * U6ObjListBridge::spell_dispel_field): 1 (deleted), 0 (no field: No effect), or -1 (no active shadow / stopped) */
static int nscript_u6_spell_dispel_field(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   int x = (int)luaL_checkinteger(L, 1), y = (int)luaL_checkinteger(L, 2), z = (int)luaL_checkinteger(L, 3);
   lua_pushinteger(L, U6ObjListBridge::get()->spell_dispel_field(x, y, z));
   return 1;
}

/* u6_spell_replicate(obj_n, frame_n, x, y, z): one Replicate try through the shadow model (plan 109i-42 §178,
 * U6ObjListBridge::spell_replicate): 1 and the object, 0 (refused: deleted again), or -1 (no active shadow) */
static int nscript_u6_spell_replicate(lua_State *L)
{
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
   int obj_n = (int)luaL_checkinteger(L, 1), frame_n = (int)luaL_checkinteger(L, 2);
   int x = (int)luaL_checkinteger(L, 3), y = (int)luaL_checkinteger(L, 4), z = (int)luaL_checkinteger(L, 5);
   Obj *made = NULL;
   int r = U6ObjListBridge::get()->spell_replicate((obj_n & 0x3FF) | (frame_n << 10), x, y, z, &made);
   lua_pushinteger(L, r);
   if(made) { nscript_obj_new(L, made); return 2; }
   return 1;
}

/* u6_obj_type_weight(obj_n): the raw weight byte of a type (tileflag + 0x1000, the original ds:B417; plan 109i-42 §173) */
static int nscript_u6_obj_type_weight(lua_State *L)
{
   uint16 obj_n = (uint16)luaL_checkinteger(L, 1);
   lua_pushinteger(L, Game::get_game()->get_obj_manager()->get_obj_weight_unscaled(obj_n & 0x3FF));
   return 1;
}

static int nscript_obj_movetomap(lua_State *L)
{
   ObjManager *obj_manager = Game::get_game()->get_obj_manager();

   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   Obj *obj;

   obj = *s_obj;

   MapCoord loc;
   if(lua_gettop(L) >= 2)
   {
	   if(nscript_get_location_from_args(L, &loc.x, &loc.y, &loc.z, 2) == false)
		   return 0;
   }
   else
   {
	   loc.x = obj->x;
	   loc.y = obj->y;
	   loc.z = obj->z;
   }

   if(obj)
   {
      if(obj_manager->moveto_map(obj, loc) == false)
      {
         //delete map_obj;
         return luaL_error(L, "moving obj to map!");
      }

      //s_obj->obj_ptr = map_obj;
   }

   return 0;
}

/***
Move an object into an Actor's inventory
@function Obj.moveToInv
@tparam Obj obj Object to move
@int actor_num Actor number
@within Object
 */
static int nscript_obj_movetoinv(lua_State *L)
{
   ObjManager *obj_manager = Game::get_game()->get_obj_manager();
   ActorManager *actor_manager = Game::get_game()->get_actor_manager();
   Actor *actor;

   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   Obj *obj;

   obj = *s_obj;

   if(lua_gettop(L) < 2)
      return luaL_error(L, "You must supply an Actor # to Obj.moveToInv()");

   actor = actor_manager->get_actor(lua_tointeger(L, 2));

   if(actor == NULL)
      return luaL_error(L, "Getting Actor (%d)", lua_tointeger(L, 2));

   if(obj)
   {
      if(obj_manager->moveto_inventory(obj, actor) == false)
      {
         //delete inv_obj;
         return luaL_error(L, "moving obj to actor inventory!");
      }

      //s_obj->obj_ptr = inv_obj;
   }


   return 0;
}

/***
Move an object into a container
@function Obj.moveToCont
@tparam Obj obj Object to move
@tparam Obj container Container object to move into
@within Object
 */
static int nscript_obj_movetocont(lua_State *L)
{
   ObjManager *obj_manager = Game::get_game()->get_obj_manager();
   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   Obj *obj;
   Obj *container_obj;

   obj = *s_obj;

   if(obj == NULL)
      return 0;

   if(lua_gettop(L) < 2)
      return luaL_error(L, "You must supply an Object to move into in Obj.moveToCont()");

   s_obj = (Obj **)luaL_checkudata(L, 2, "nuvie.Obj");
   container_obj = *s_obj;

   if(container_obj)
   {
      if(obj_manager->moveto_container(obj, container_obj) == false)
      {
         return luaL_error(L, "moving obj into container!");
      }
   }

   //pos = lua_tointeger(L, 2);

   return 0;
}

/***
Remove an object from its container.
The object will be unlinked from the engine after this operation. It will be freed after it goes out of scope.
@function Obj.removeFromCont
@tparam Obj obj Object to move
@within Object
 */
static int nscript_container_remove_obj(lua_State *L)
{
   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   Obj *obj;
   Obj *cont_obj;

   obj = *s_obj;

   if(obj == NULL)
      return luaL_error(L, "getting obj!");

   cont_obj = obj->get_container_obj();

   if(cont_obj == NULL)
      return luaL_error(L, "obj not in a container!");

   if(cont_obj->remove(obj) == false)
      return luaL_error(L, "removing obj from container!");

   return 0;
}

/***
Call the old C++ usecode logic for a given object. (U6)
@function Obj.use
@tparam Obj obj Object to use
@tparam[opt] int x Command selection X (U6 inventory: visible slot + 1)
@tparam[opt] int y Command selection Y (U6 inventory: 65535); supply both coordinates
@within Object
 */
static int nscript_obj_use(lua_State *L)
{
   UseCode *usecode = Game::get_game()->get_usecode();
   Player *player = Game::get_game()->get_player();
   Actor *actor = player->get_actor();

   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   Obj *obj;

   obj = *s_obj;

   bool square = lua_gettop(L) >= 2;
   uint16 x = 0, y = 0;
   if(square)
   {
      x = (uint16)luaL_checkinteger(L, 2);
      y = (uint16)luaL_checkinteger(L, 3);
   }

   if(obj)
   {
      if(square) usecode->use_obj_at(obj, actor, x, y);
      else usecode->use_obj(obj, actor);
   }


   return 0;
}

/***
Remove an object from the game engine.
The object will be unlinked from the engine after this operation. It will be freed after it goes out of scope.
@function Obj.removeFromEngine
@tparam Obj obj Object to unlink
@within Object
 */
static int nscript_obj_removefromengine(lua_State *L)
{
   ObjManager *obj_manager = Game::get_game()->get_obj_manager();
   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");

   Obj *obj;

   obj = *s_obj;

   if(obj)
   {
       obj_manager->unlink_from_engine(obj);
   }

   return 0;
}

/* release last iter U6Link if required. */
static int nscript_u6link_gc(lua_State *L)
{
   U6Link **s_link = (U6Link **)luaL_checkudata(L, 1, "nuvie.U6Link");
   U6Link *link = *s_link;

   if(link == NULL)
      return 0;

   releaseU6Link(link);

   printf("U6Link garbage collector!!");
   return 0;
}

/* free up resources for a recursive U6Link iterator. */
static int nscript_u6link_recursive_gc(lua_State *L)
{
   std::stack<U6Link *> **s_stack = (std::stack<U6Link *> **)luaL_checkudata(L, 1, "nuvie.U6LinkRecursive");
   std::stack<U6Link *> *s = *s_stack;

   if(s->empty() == false)
   {
      for(; !s->empty(); s->pop())
      {
          U6Link *link = s->top();

          if(link != NULL)
             releaseU6Link(link);
      }
   }

   delete s;

   //printf("U6LinkResursive garbage collector!!\n");
   return 0;
}

/***
   Clear the message scroll
   @function clear_scroll
 */
static int nscript_clear_scroll(lua_State *L)
{
  MsgScroll *scroll = Game::get_game()->get_scroll();
  if(scroll)
  {
    scroll->clear_scroll();
  }

  return 0;
}

/***
   Print a string to the message scroll
   @function print
   @param string the string to print
*/
static int nscript_print(lua_State *L)
{
   MsgScroll *scroll = Game::get_game()->get_scroll();
   const char *string = luaL_checkstring(L, 1);
   if(scroll)
   {
	   scroll->display_string(string);
   }
   else
   {
	   printf("%s", string);
   }
   return 0;
}

/***
   Print the prompt string to the message scroll
   @function display_prompt
   @param string the string to print
*/
static int nscript_display_prompt(lua_State *L)
{
   MsgScroll *scroll = Game::get_game()->get_scroll();

   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->is_orig_style())
   {
      // [U6 orig] plan 126: 0x14611 - ds:033B (a command's end, a text of the turns)
      if(scroll->can_display_prompt())
         scroll->u6_prompt_due = true;
      scroll->u6_prompt_show();
      return 0;
   }
   if(!scroll->can_display_prompt())
      return 0;

   bool newline = lua_toboolean(L, 1);
   if(newline)
      scroll->display_string("\n");
   scroll->display_prompt();
   return 0;
}

/***
   Load a lua script from the data/scripts/ directory
   @function nuvie_load
   @param path lua file relative to data/scripts directory
   @return contents of the lua file as a function block on success.
           A string is returned on compilation failure.
           nil is returned if the file cannot be opened
 */
static int nscript_load(lua_State *L)
{
   const char *file = luaL_checkstring(L, 1);
   string dir;
   string path;

   Script::get_script()->get_config()->value("config/datadir", dir, "");

   build_path(dir, "scripts", path);
   dir = path;
   build_path(dir, file, path);

   if(luaL_loadfile(L, path.c_str()) == LUA_ERRFILE)
   {
     lua_pop(L, 1);
     return 0;
   }

   return 1;
}

/***
   Get a boolean value for a given key from the config file
   @function config_get_boolean_value
   @param config_key config key to be retrieved
   @return boolean config value
 */
static int nscript_config_get_boolean_value(lua_State *L)
{
	bool value;
	const char *config_key = luaL_checkstring(L, 1);
	Script::get_script()->get_config()->value(std::string(config_key), value);

	lua_pushboolean(L, value);
	return 1;
}

/***
   Get the currently running game type
   @function config_get_game_type
   @return a two character string representing the current game type. "U6", "MD" or "SE"
 */
static int nscript_config_get_game_type(lua_State *L)
{
  lua_pushstring(L, get_game_tag(Game::get_game()->get_game_type()));
  return 1;
}

/***
   Get the currently selected language
   @function config_get_language
   @return a two character string representing the currently selected language. "en" is the default if no language has been selected.
 */
static int nscript_config_get_language(lua_State *L)
{
  std::string value;
  Script::get_script()->get_config()->value(config_get_game_key(Script::get_script()->get_config()) + "/language", value, "en");
  lua_pushstring(L, value.c_str());
  return 1;
}

/***
   Seek to a given position in the objlist data
   @function objlist_seek
   @param position position to seek to in bytes relative to the start of the file
 */
/* plan 104 self-test only (env U6_SELFTEST): a quick save number n; returns whether it was written */
static int nscript_u6_test_save(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL)
		return 0;
	lua_pushboolean(L, Game::get_game()->get_save_manager()->selftest_save((int)luaL_checkinteger(L, 1)));
	return 1;
}

/* [U6 orig] plan 109i-42 ds2CC4 residual b: whether the load being finished is an original-image start load, which runs
   no party-mode reset 0x2B1AC when not in combat (main 0x1190E); a restore (0x149D7) or a nuvie-format save resets */
static int nscript_u6_load_keeps_party(lua_State *L)
{
	SaveManager *sm = Game::get_game()->get_save_manager();
	lua_pushboolean(L, sm && sm->u6_load_keeps_party());
	return 1;
}

static int nscript_u6_test_load(lua_State *L)
{
    if(!getenv("U6_SELFTEST")) return 0;
    lua_pushboolean(L,Game::get_game()->get_save_manager()->selftest_load((int)luaL_checkinteger(L,1)));
    return 1;
}

/* plan 104 self-test only (env U6_SELFTEST): whether the original-order shadow list is active */
/* [U6 orig] plan 109 schedule S6c-2: u6_sched_live() -> bool (the original schedule machine live); u6_sched_live(op, a):
 * "pass" -> 0x2A3BA, "outside" -> 0x2AB7A's out-of-window branch, "adopt" -> 0x27FE6, "dispatch" -> 0x29BDA (wt 0x81,
 * 0x83..0x86) - false when refused (the shadow stopped) */
static int nscript_u6_sched_live(lua_State *L)
{
   U6ObjListBridge *b = U6ObjListBridge::get();
   bool on = U6ObjListBridge::sched_live_on() && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && b->active();
   if(lua_gettop(L) < 1) { lua_pushboolean(L, on); return 1; }
   const char *op = luaL_checkstring(L, 1);
   if(!strcmp(op, "prompt")) { if(Game::get_game()->is_orig_style()) Game::get_game()->get_scroll()->u6_prompt_due = true; return 0; } // plan 129: ds:033B = 1
   if(!strcmp(op, "quiet")) { Game::get_game()->get_scroll()->u6_quiet_text(luaL_checkstring(L, 2)); return 0; } // plan 129: a text without it
   if(!strcmp(op, "code")) // plan 113s S3: a function of U6RefCode's guards is entered; false: stopped
   {
      const char *f = luaL_checkstring(L, 2);
      if(!strcmp(f, "case")) { lua_pushboolean(L, b->code_case(luaL_checkinteger(L, 3))); return 1; } // S3c-3a: 0x29BDA's case
      if(!strcmp(f, "average")) { b->code_use(U6ObjListBridge::CodeFate::AVERAGE); lua_pushboolean(L, b->active()); return 1; } // S3c-4b: 0x2A4B6
      if(!strcmp(f, "armour")) { lua_pushboolean(L, b->code_altered(0x2E39D, 0x06)); return 1; } // S3c-6: 0x3615D
      if(!strcmp(f, "avg")) { lua_pushboolean(L, b->code_changed(0x22A99, 0x02)); return 1; } // S3c-2c: 0x2A857
      if(!strcmp(f, "avgy")) // S3c-4: 0x2A860 adds its word to ds:EB81
      {
         const bool to = b->code_changed(0x22AA2, 0x81);
         if(to) { const int a = 0xEB81, w = std::max(b->ds_get(a), 0) + 256 * std::max(b->ds_get(a + 1), 0) + luaL_checkinteger(L, 3); b->ds_put(a, w & 0xFF); b->ds_put(a + 1, (w >> 8) & 0xFF); }
         lua_pushboolean(L, to); return 1;
      }
      const U6RefCode::Guards h = !strcmp(f, "tile") ? U6RefCode::H_TILE : !strcmp(f, "raise") ? U6RefCode::H_RAISE : !strcmp(f, "equip") ? U6RefCode::H_EQUIP : 0;
      if(!strcmp(f, "wait") || !strcmp(f, "hour")) { b->code_use(f[0] == 'w' ? U6ObjListBridge::CodeFate::WAIT : U6ObjListBridge::CodeFate::HOUR); lua_pushboolean(L, b->active()); return 1; } // S3c-2
      if(!strcmp(f, "select")) { U6ObjListBridge::CodeScope code(b, U6RefCode::H_SELECT); lua_pushboolean(L, code.ok); return 1; } // S3c-1: 0x13AF3
      if(!h) return luaL_error(L, "u6_sched_live code: %s", f);
      lua_pushboolean(L, b->code_run(h));
      return 1;
   }
   if(!strcmp(op, "syllable")) { lua_pushstring(L, b->syllable_text(luaL_checkinteger(L, 2), luaL_checkstring(L, 3)).c_str()); return 1; }
   if(!strcmp(op, "spellname")) { lua_pushstring(L, b->spell_text((uint8)luaL_checkinteger(L, 2), luaL_checkstring(L, 3)).c_str()); return 1; } // plan 113s S3c-6
   if(!strcmp(op, "turnend")) { b->code_turn(2); return 0; } // plan 113s S3c-2: 0x2AB7A has returned (0x1312A's volcano comes after it)
   if(!strcmp(op, "turn") || !strcmp(op, "actor")) { lua_pushboolean(L, b->code_turn(op[0] == 'a')); return 1; }   // plan 112t: 0x2AB7A, 0x29BDA
   if(!on) { lua_pushboolean(L, false); return 1; }
   int a = lua_gettop(L) >= 2 ? luaL_checkinteger(L, 2) : -1;
   if(!strcmp(op, "pass17a1"))
   {   // [U6 orig] S6d-2: a pass with ds:17A1 = 1 (0x18ACD..0x18AFF, the resurrection's 15-minute steps)
      b->sched_f17a1 = 1; bool r = b->sched_pass_live(); b->sched_f17a1 = 0;
      lua_pushboolean(L, r && b->active()); return 1;
   }
   bool ok = !strcmp(op, "pass") ? b->sched_pass_live() : !strcmp(op, "outside") ? b->sched_outside_live(a)
           : !strcmp(op, "adopt") ? b->sched_adopt_live(a) : !strcmp(op, "dispatch") ? b->sched_dispatch_live(a) : false;
   lua_pushboolean(L, ok && b->active()); return 1;
}

/* [U6 orig] plan 109 S8b: u6_model_active() -> whether the original list model follows this game (u6_shadow_active() is
 * the same, plan 128); u6_city_alarm() -> 0x2CAFE (Event::u6_city_alarm) with the model active, true when run */
static int nscript_u6_model_active(lua_State *L)
{
	lua_pushboolean(L, Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active());
	return 1;
}

/* [U6 orig] plan 109 S15b: u6_cast_window(true, caster) / u6_cast_window(false) - the attack spell window 0x2D4C0-0x2D58D:
 * 2C54 saved (S: aboard the count, else the selected member's slot), 0x10 with roster[0x10] = the caster; closed, S
 * again: S below the count selects the member now in slot S raw (no centre / worktype; a death pulled the others down);
 * S at or past the count (the runtime alias) keeps nuvie's selection for now (plan S15b-2, recorded) */
static int nscript_u6_cast_window(lua_State *L)
{
	Game *g = Game::get_game();
	if(g->get_game_type() != NUVIE_GAME_U6) return 0;
	Player *pl = g->get_player(); Party *pa = g->get_party();
	if(lua_toboolean(L, 1))
	{
		if(pl->u6_cast_win) { lua_pushboolean(L, false); return 1; }
		int n = pa->get_party_size();
		int S = pl->u6_aboard() ? n : pl->u6_selected_slot();
		uint16 *cn = (uint16 *)luaL_testudata(L, 2, "nuvie.Actor");
		if(S < 0 || !cn) { lua_pushboolean(L, false); return 1; }
		if(n == 16 && pa->is_in_vehicle() && *cn != 0 && U6ObjListBridge::get()->active())
			U6ObjListBridge::get()->stop("an attack spell with exactly 16 in the party aboard: ds:3543 is the vehicle's slot (not translated)");
		MapWindow *mw = g->get_map_window();
		uint16 cx, cy;
		mw->u6_effect_centre(cx, cy);
		pl->u6_cast_centre = mw->u6_centre_on;
		mw->u6_centre_override(true, cx, cy);             // plan 113o O4: 2C56 / 2C58 stay whoever dies, until 0x13B62 / 0x2A8DA write them
		pl->u6_cast_S = S; pl->u6_cast_sel = 0x10; pl->u6_cast_win = true;
		pa->u6_window_slot((uint8)*cn);
		lua_pushboolean(L, true); return 1;
	}
	if(!pl->u6_cast_win) return 0;
	MapWindow *mw = g->get_map_window();
	uint16 cx, cy;
	mw->u6_effect_centre(cx, cy);
	pl->u6_cast_win = false;
	pl->u6_restore_selector(pl->u6_cast_S, "cast window");
	Actor *sel = pl->get_actor();                         // plan 113o O4: 0x2D58A writes 2C54 alone, no centre
	mw->u6_centre_override(pl->u6_alias || pl->u6_cast_centre || !sel || sel->get_x() != cx || sel->get_y() != cy, cx, cy);
	return 0;
}

/* plan 109 S15b-2a: u6_is_aboard() -> ds:2C54 == ds:8E50 (the vehicle or the runtime alias; Player::u6_aboard) */
static int nscript_u6_is_aboard(lua_State *L)
{
	lua_pushboolean(L, Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? Game::get_game()->get_player()->u6_aboard() : Game::get_game()->get_party()->is_in_vehicle());
	return 1;
}

/* plan 109 S15b: u6_selected_num() -> roster[2C54]'s record (the attack spell window's byte inside it) */
static int nscript_u6_selected_num(lua_State *L)
{
	lua_pushinteger(L, Game::get_game()->get_player()->u6_selected_num());
	return 1;
}

/* plan 113o O4: u6_window_sel() -> ds:2C54 inside the attack spell window, else nil; 0x10 (0x2A86A raises nobody) also past the
 * count (0x2A8DA returns before it) */
static int nscript_u6_window_sel(lua_State *L)
{
	Player *pl = Game::get_game()->get_player();
	if(!pl->u6_cast_win) return 0;
	lua_pushinteger(L, pl->u6_cast_sel > (int)Game::get_game()->get_party()->get_party_size() ? 0x10 : pl->u6_cast_sel);
	return 1;
}

/* plan 109 S6f-3: u6_sched_takeover() - nuvie's own schedules after the original list model stopped (a no-op otherwise) */
static int nscript_u6_sched_takeover(lua_State *L)
{
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		Game::get_game()->get_actor_manager()->u6_schedule_takeover();
	return 0;
}

static int nscript_u6_city_alarm(lua_State *L)
{
	bool on = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active();
	if(on) Game::get_game()->get_event()->u6_city_alarm();
	lua_pushboolean(L, on);
	return 1;
}

/* plan 109 §383: u6_f4c_a(actor) - nothing unless the actor's record is a contained object (F4c-1 A); else the record's
 * word type, its type flags' sleep / poison / fire immunity and double fire damage bits (1 / 4 / 8 / 0x10), a readied
 * 0x1C among the record's children, the record's flag 0x40 (0x2B3D7's -3). u6_f4c_a_stop(what): the typed stop. */
static int nscript_u6_f4c_a(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	int word, tf; bool boots, cursed;
	if(!U6ObjListBridge::get()->f4c_a_info(a, &word, &tf, &boots, &cursed))
		return 0;
	lua_pushinteger(L, word);
	lua_pushboolean(L, (tf & 1) != 0); lua_pushboolean(L, (tf & 4) != 0); lua_pushboolean(L, (tf & 8) != 0);
	lua_pushboolean(L, (tf & 0x10) != 0); lua_pushboolean(L, boots); lua_pushboolean(L, cursed);
	return 7;
}

/* plan 109 §385: u6_f4c_a_rec(actor) - for such a member: whether the record's flags byte (ds:A0AB, the object's) has a
 * bit 0x13305's timers read (0x02 / 0x04 / 0x40), and whether the record has a child the equipment walk 13305:63-138
 * acts on (it follows the record's children) */
/* [U6 orig] plan 109 §442: the time step's equipment walk 13305:63-138 on a representation-A member's record r: its direct
 * children 0x19D00 / 0x19D59 (the model's first_child / next_child, ds:0656 kept) whose state is not 0x10, in that
 * order, as nuvie's bound objects -> a table of objects, or false and the reason (a child without an object) */
static int nscript_u6_f4c_a_children(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	U6ObjListBridge *br = U6ObjListBridge::get();
	int word, tf; bool boots, cursed;
	if(!a || !br->f4c_a_info(a, &word, &tf, &boots, &cursed))
		return 0;
	const U6ObjList::Mem &mm = br->model();
	const int r = a->get_actor_num();
	std::vector<Obj *> objs;
	if((a->u6_status_byte() & 0x80) == 0)	// [U6 orig] 13305: not in the party - no walk (plan 112p)
		return 0;
	if(br->own_ring(r))	// [U6 orig] plan 112p: made inside itself - 19D00 / 19D59 give it for ever
		br->u6_hang("time step", "0x13305");
	for(int c = mm.first_child(r), g = 0; c >= 0 && g <= U6ObjList::N; c = mm.next_child(r, c), g++)
	{
		if((mm.flags[c] & 0x18) == 0x10)
			continue;
		Obj *o = br->record_obj(c);
		if(!o) { lua_pushboolean(L, 0); lua_pushfstring(L, "record %d (a child of member record %d) has no object", c, r); return 2; }
		objs.push_back(o);
	}
	lua_newtable(L);
	for(size_t i = 0; i < objs.size(); i++) { lua_pushinteger(L, (lua_Integer)(i + 1)); nscript_obj_new(L, objs[i]); lua_settable(L, -3); }
	return 1;
}

/* plan 109 §445: the slime split of a representation-A record - its raw square, the actor free chain's head and that
 * slot's level (u6_f4c_a_slime_pos), 0x25D7F for a square (u6_f4c_a_slime_can: 1 / 0 / -1), 0x2C14F + 0x1A081 on the new
 * slime (u6_f4c_a_slime_copy) */
// plan 109 §448: the model's actor free count ds:E6E2 (-1 without the shadow)
static int nscript_u6_f4c_actor_free_n(lua_State *L)
{
	U6ObjListBridge *br = U6ObjListBridge::get();
	lua_pushinteger(L, br->active() ? br->model().actor_free_n : -1);
	return 1;
}

// plan 109 §448: nuvie has no free temporary actor slot (ActorManager::u6_next_free_actor)
static int nscript_u6_next_free_actor_none(lua_State *L)
{
	lua_pushboolean(L, Game::get_game()->get_actor_manager()->u6_next_free_actor() < 0);
	return 1;
}

// plan 109 §448: a slime split off a contained member record (with the shadow): true and its status byte
static int nscript_u6_f4c_slime(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(!br->active() || !br->f4c_slime.count(*n)) { lua_pushboolean(L, 0); return 1; }
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	lua_pushboolean(L, 1);
	lua_pushinteger(L, a ? a->u6_status_byte() : 0);
	return 2;
}

static int nscript_u6_f4c_a_slime_pos(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	int x, y, head, lv;
	if(!U6ObjListBridge::get()->f4c_a_slime_pos(a, x, y, head, lv)) return 0;
	lua_pushinteger(L, x); lua_pushinteger(L, y); lua_pushinteger(L, head); lua_pushinteger(L, lv);
	return 4;
}
static int nscript_u6_f4c_a_slime_can(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	lua_pushinteger(L, U6ObjListBridge::get()->f4c_a_slime_can(a, (int)luaL_checkinteger(L, 2), (int)luaL_checkinteger(L, 3)));
	return 1;
}
/* [U6 orig] plan 109 §508: 0x1A081 - with the shadow list on the model's records (the level ds:2C5A) and projected onto
 * nuvie's actors, else on nuvie's actors (U6Actor::u6_slime_frames) */
static int nscript_u6_slime_frames(lua_State *L)
{
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
	if(br->active())
	{
		// (codex: a slime nuvie made by a word the model did not get - the Slime spell's base_obj_n - would be left out of the
		//  model's frames: not translated, a named stop rather than a silent difference)
		ActorManager *am = Game::get_game()->get_actor_manager();
		for(int i = 0xE0; i < 0x100; i++)
		{
			Actor *a = am->get_actor((uint8)i);
			if(a && a->get_obj_n() == 0x177 && a->is_alive() && (br->model().objw[i] & 0x3FF) != 0x177)
				{ br->stop("slime frames: a slime the model's record does not carry (its word changed outside the model: not translated)"); return 0; }
		}
		br->slime_frames();
	}
	else U6Actor::u6_slime_frames();
	return 0;
}

// [U6 orig] plan 109 §513 2b EBB2 E4b-2a: u6_spell_delete_obj(obj, what) - a spell's 0x1AC65 of its object (Douse's lit torch,
// 0x21F47) through the shadow model (U6ObjListBridge::spell_delete_obj): 1 deleted, -1 stopped; no active model: a map object
// goes to ObjManager::u6_delete_obj_spill (1), any other is refused before a change (0)
static int nscript_u6_spell_delete_obj(lua_State *L)
{
	Obj *obj = nscript_get_obj_from_args(L, 1);
	const char *what = luaL_optstring(L, 2, "spell");
	if(obj == NULL) { lua_pushinteger(L, 0); return 1; }
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(br->active()) { lua_pushinteger(L, br->spell_delete_obj(obj, what)); return 1; }
	if(!obj->is_on_map()) { lua_pushinteger(L, 0); return 1; }
	Game::get_game()->get_obj_manager()->u6_delete_obj_spill(obj);
	lua_pushinteger(L, 1);
	return 1;
}

// [U6 orig] 0x2BB2F starts at the saved caster's record. 0x38896/0x388AF change only X,Y.
static int nscript_u6_tk_path(lua_State *L)
{
	Game *g = Game::get_game();
	Event *e = g->get_event();
	U6ObjListBridge *b = U6ObjListBridge::get();
	int x, y;
	if(!g->get_magic()->u6_tk_current(L) || e->get_mode() != CAST_MODE
	   || e->u6_pick_dark != lua_tointeger(L, lua_upvalueindex(1))
	   || luaL_checkinteger(L, 2) != e->u6_pick_rec || luaL_checkinteger(L, 3) != e->u6_pick_x
	   || luaL_checkinteger(L, 4) != e->u6_pick_y || luaL_checkinteger(L, 5) != b->model().level
	   || !b->record_xy(luaL_checkinteger(L, 1), x, y))
		return 0;
	if(lua_gettop(L) == 7)
		e->u6_set_pick(luaL_checkinteger(L, 6), luaL_checkinteger(L, 7));
	lua_pushinteger(L, x);
	lua_pushinteger(L, y);
	return 2;
}

// [U6 orig] plan 109 §513 2b D1: u6_record_xy(r, what) - record r's position bytes (U6ObjListBridge::record_xy); no model or r out
// of range: the model is stopped (if active) with what, and nothing is returned
static int nscript_u6_record_xy(lua_State *L)
{
	int r = (int)luaL_checkinteger(L, 1), x, y;
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(!br->record_xy(r, x, y))
	{
		if(br->active()) br->stop(std::string(luaL_optstring(L, 2, "record position")) + ": no record " + std::to_string(r));
		return 0;
	}
	lua_pushinteger(L, x); lua_pushinteger(L, y);
	return 2;
}

// [U6 orig] plan 109 §513 2b EBB2 E4b-1: u6_obj_light(obj, frame, lit) - 0x21E8F's Douse / Ignite effect on an accepted object:
// the word's frame (0x21F69 / 0x21F90) and A0AB bit 0x80 (OBJ_STATUS_LIT), in nuvie and in the model's record
static int nscript_u6_obj_light(lua_State *L)
{
	Obj *obj = nscript_get_obj_from_args(L, 1);
	if(obj == NULL) return 0;
	obj->frame_n = (uint8)luaL_checkinteger(L, 2);
	bool lit = lua_toboolean(L, 3) != 0;
	if(lit) obj->status |= OBJ_STATUS_LIT; else obj->status &= ~OBJ_STATUS_LIT;
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(br->active()) br->mirror_lit(obj, lit);
	return 0;
}

// plan 109 §509: nuvie's actor / object words into the model (U6ObjListBridge::sync_payload) - not inside a vehicle
// sequence's update, where the model is ahead of nuvie (as ObjManager::u6_update)
static int nscript_u6_sync_words(lua_State *L)
{
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(br->active() && !br->in_seq_update()) br->sync_payload();
	return 0;
}

// plan 109 §510: u6_slime_first(x, y, z, first) - ok (false: stopped / inactive), the square's first record (-1 none)
static int nscript_u6_slime_first(lua_State *L)
{
	int r = -1;
	int ok = U6ObjListBridge::get()->slime_first(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2), luaL_checkinteger(L, 3), &r,
		lua_toboolean(L, 4) != 0);
	lua_pushboolean(L, ok == 1);
	lua_pushinteger(L, r);
	return 2;
}

// plan 109 §509: u6_slime_strip(actor) - the Slime spell's deletion of a converted record's things (U6ObjListBridge::slime_strip)
static int nscript_u6_slime_strip(lua_State *L)
{
	Actor *a = nscript_get_actor_from_args(L);
	lua_pushinteger(L, a ? U6ObjListBridge::get()->slime_strip(a) : -1);
	return 1;
}

// plan 109 §508: a slime split the bridge cannot translate - a named stop
static int nscript_u6_slime_stop(lua_State *L)
{
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(br->active()) br->stop(std::string("slime split: ") + luaL_checkstring(L, 1) + " (not translated)");
	return 0;
}

static int nscript_u6_f4c_a_slime_copy(lua_State *L)
{
	uint16 *n1 = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	uint16 *n2 = (uint16 *)luaL_checkudata(L, 2, "nuvie.Actor");
	ActorManager *am = Game::get_game()->get_actor_manager();
	lua_pushboolean(L, U6ObjListBridge::get()->f4c_a_slime_copy(am->get_actor((uint8)*n1), am->get_actor((uint8)*n2), (int)luaL_checkinteger(L, 3)));
	return 1;
}

/* plan 109 §443: a representation-A record's child vanishes (deleted in the model and nuvie) -> true, or false (stopped) */
static int nscript_u6_f4c_a_child_vanish(lua_State *L)
{
	Obj *o = nscript_get_obj_from_args(L, 1);
	lua_pushboolean(L, o != NULL && U6ObjListBridge::get()->f4c_a_child_vanish(o));
	return 1;
}

/* [U6 orig] plan 112u: the time step's equipment walk 0x13305:63-138 of a party record - its direct children in chain
 * order whose state is not 0x10: the readied ones (0x18) and what came out of a bag (state 8: 0x31E2B) until its block is
 * written out (0x1BA62). Only the types the walk acts on (a lit torch, the rings 0x101 / 0x102, the cloak 0x51), as a
 * table of objects; nothing without the model */
static int nscript_u6_worn_children(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(!br->active())
		return 0;
	const U6ObjList::Mem &mm = br->model();
	const int r = (uint8)*n;
	if(br->own_ring(r))
		br->u6_hang("time step", "0x13305");
	std::vector<Obj *> objs;
	for(int c = mm.first_child(r), g = 0; c >= 0 && g <= U6ObjList::N; c = mm.next_child(r, c), g++)
	{
		const int t = mm.objw[c] & 0x3FF;
		if((mm.flags[c] & 0x18) == 0x10 || !((t == 0x5A && (mm.objw[c] >> 10) == 1) || t == 0x101 || t == 0x102 || t == 0x51))
			continue;
		Obj *o = br->thing_of(c);	// (an actor's record can be such a thing: plan 112q)
		if(!o || o->obj_n != t)
			{ br->stop("time step: a worn thing's record has no object"); return 0; }
		objs.push_back(o);
	}
	lua_newtable(L);
	for(size_t i = 0; i < objs.size(); i++) { lua_pushinteger(L, (lua_Integer)(i + 1)); nscript_obj_new(L, objs[i]); lua_settable(L, -3); }
	return 1;
}

// [U6 orig] plan 112u: 0x13305:89-90 - ds:2A48 = 1, 0x1297E(1): the redraw when an invisibility ring vanishes (its rain draws)
static int nscript_u6_ring_screen(lua_State *L)
{
	U6ObjListBridge *br = U6ObjListBridge::get();
	const bool active = br->active();
	if(active) br->effect_exchange(1);
	lua_pushboolean(L, Game::get_game()->get_map_window()->u6_effect_screen(1) && br->active() == active);
	return 1;
}

static int nscript_u6_f4c_a_rec(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	int word, tf; bool boots, cursed;
	U6ObjListBridge *br = U6ObjListBridge::get();
	if(!br->f4c_a_info(a, &word, &tf, &boots, &cursed))
		return 0;
	const U6ObjList::Mem &mm = br->model();
	const int r = a->get_actor_num();
	bool readied = false;
	int steps = 0;
	if(a->u6_status_byte() & 0x80)	// [U6 orig] 13305: the walk is for the party's records only (plan 112p: any actor's record can be such)
	for(int c = mm.first_child(r); c >= 0 && (mm.flags[c] & 0x18) && steps++ <= U6ObjList::N; c = mm.nxt[c])
	{	// the walk's items (13305:65-138): not state 0x10; a lit torch 0x5A frame 1, the rings 0x101 / 0x102, the cloak 0x51
		const int t = mm.objw[c] & 0x3FF;
		if(mm.parent(c) == r && (mm.flags[c] & 0x18) != 0x10
		   && ((t == 0x5A && (mm.objw[c] >> 10) == 1) || t == 0x101 || t == 0x102 || t == 0x51)) { readied = true; break; }
	}
	lua_pushboolean(L, (mm.flags[r] & 0x46) != 0);
	lua_pushboolean(L, readied);
	return 2;
}

/* [U6 orig] plan 109 §393: the flags byte ds:A0AB[r] of a member whose record is a contained object (F4c-1 A) - its bits
 * 0x02 (invisible), 0x40 (cursed), 0x04 (charmed) as three booleans; nothing for any other actor */
static int nscript_u6_f4c_a_flags(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	int f = U6ObjListBridge::get()->f4c_a_flags(a);
	if(f < 0)
		return 0;
	lua_pushboolean(L, (f & 0x02) != 0);
	lua_pushboolean(L, (f & 0x40) != 0);
	lua_pushboolean(L, (f & 0x04) != 0);
	return 3;
}

static int nscript_u6_f4c_a_death_trial(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	U6ObjListBridge::get()->f4c_a_death_trial(Game::get_game()->get_actor_manager()->get_actor((uint8)*n));
	return 0;
}

static int nscript_u6_f4c_a_flags_clear(lua_State *L)
{
	uint16 *n = (uint16 *)luaL_checkudata(L, 1, "nuvie.Actor");
	Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)*n);
	lua_pushboolean(L, U6ObjListBridge::get()->f4c_a_flags_write(a, luaL_checkinteger(L, 2), 0));
	return 1;
}

static int nscript_u6_f4c_a_stop(lua_State *L)
{
	U6ObjListBridge::get()->f4c_a_stop(luaL_checkstring(L, 1));
	return 0;
}

/* [U6 orig] plan 109 §513 2b-3: a direct 0x1DF45 from a Lua-side counterpart (the keg 0x331E9, Lock / Unlock Magic's
 * 0x3224C) - ViewManager::u6_redraw_1df45 */
/* [U6 orig] plan 109 §513 2b-4a: ds:033A from a Lua-side counterpart (Help / death 0x1890C, the hourly MP 0x13305, the
 * swamp poison 0x12CCD) - ViewManager::u6_set_033a */
/* [U6 orig] plan 109 §513 2b-4b: Resurrect / Enchant's 0x1E2B5 before the pick - ViewManager::u6_draw_1e2b5 */
static int nscript_u6_draw_1e2b5(lua_State *L)
{
	Game::get_game()->get_view_manager()->u6_draw_1e2b5();
	return 0;
}

/* [U6 orig] plan 109 §513 PB-4b-5c-5c-2c: the running spell's argument [bp+6] (0x25495) - its target was given, no target read */
static int nscript_u6_target_given(lua_State *L)
{
	Magic *m = Game::get_game()->get_magic();
	lua_pushboolean(L, m && m->u6_target_given());
	return 1;
}

/* [U6 orig] plan 109 §513 R2b-2b3b-1e: Pickpocket's 0x1E2B5 of the victim in the latent state - ViewManager::u6_latent_pickpocket */
static int nscript_u6_latent_pickpocket(lua_State *L)
{
	Actor *actor = nscript_get_actor_from_args(L, 1);
	if(actor)
		Game::get_game()->get_view_manager()->u6_latent_pickpocket(actor);
	return 0;
}

static int nscript_u6_set_033a(lua_State *L)
{
	Game::get_game()->get_view_manager()->u6_set_033a();
	return 0;
}

/* [U6 orig] plan 113m: the 0x12C6C of 0x1890C (0x18B1C, after the sound; its timers are 0) - 0x12023's counter and tiles only */
static int nscript_u6_idle_tick(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && b->active())
	{
		if(!b->idle_tick()) b->vehicle_untranslated("0x1890C's 0x12C6C: an animated tile's number");
		else { b->view_pass(); b->bb_capture(true); }   // plan 113o O3b: 0x1CB82 before it, its 1297E(1): what was written on the screen's map window goes
	}
	return 0;
}

/* [U6 orig] plan 109 §513 C1b: Pickpocket 24235.c 84-86 - 0x1D998(caster), then STR[caster] * 20 < 0x1D8B1(obj) (its own
 * weight, not its contents) + E6F7 + E6F4 (signed words) refuses; u6_pickpocket_carry_ok(caster, obj) -> true when it fits */
static int nscript_u6_pickpocket_carry_ok(lua_State *L)
{
	Actor *a = nscript_get_actor_from_args(L, 1);
	Obj *o = nscript_get_obj_from_args(L, 2);
	if(!a || !o) { lua_pushboolean(L, false); return 1; }
	ViewManager *vm = Game::get_game()->get_view_manager();
	vm->u6_cache_count(a);
	uint16 own = (uint16)Game::get_game()->get_obj_manager()->u6_obj_weight_int(o, false);
	uint16 load = vm->u6_cache_classic() ? vm->u6_cache_load() : (uint16)a->u6_inventory_load_int(); // (no cache outside classic U6)
	lua_pushboolean(L, !((sint16)(a->get_strength() * 20) < (sint16)(uint16)(own + load)));
	return 1;
}

/* plan 109 §513 C2a: u6_cache_fill_actor(actor) - 0x1E272's slot fill (after a clear) over that actor */
static int nscript_u6_cache_fill_actor(lua_State *L)
{
	Actor *a = nscript_get_actor_from_args(L, 1);
	if(a)
		Game::get_game()->get_view_manager()->u6_cache_fill(a, NULL, true);
	return 0;
}

/* plan 109 §513 2b: u6_e70f_1e272() - a 0x1E272 whose redraw nuvie does not model (Pickpocket's 0x24532): the E70F cells
 * cleared (0x1E27E) and written by its 0x1DF45's grid over E709 */
static int nscript_u6_e70f_1e272(lua_State *L)
{
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		Game::get_game()->get_view_manager()->u6_e70f_1e272();
	return 0;
}

/* plan 109 §513 C1a: u6_cache_count_actor(actor) - the original's 0x1D998 / 0x1E272 count (ds:E6F6) over that actor */
static int nscript_u6_cache_count_actor(lua_State *L)
{
	Actor *a = nscript_get_actor_from_args(L, 1);
	if(a)
		Game::get_game()->get_view_manager()->u6_cache_count(a);
	return 0;
}

/* [U6 orig] plan 109 §513 C3-1b: 0x13305 (advance_time) ends with 0x13A17 (0xB6B5) / 0x13A5A (0xB6D0) after the light */
static int nscript_u6_window_reset(lua_State *L)
{
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		Game::get_game()->get_view_manager()->u6_window = 0xB6D0;
	return 0;
}

static int nscript_u6_redraw_1df45(lua_State *L)
{
	Game::get_game()->get_view_manager()->u6_redraw_1df45();
	return 0;
}

static int nscript_u6_shadow_active(lua_State *L)
{
	return nscript_u6_model_active(L); // plan 128: it answered in the tests only - the scripts' branches on it were off in a real game
}

/* [U6 orig] plan 109i-42 §81: u6_full_redraw(set_0340) - 0x39231, the full redraw of the Avatar's death (0x2A86A, which
   writes 0340 = 1 just before it: set_0340) and of the arrest (0x298D0); with the shadow list only (U6ObjListBridge::
   full_redraw). Returns whether it was done (false: the shadow is off or stopped there - nuvie's own path goes on). */
static int nscript_u6_full_redraw(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	if(lua_toboolean(L, 1))
		b->effect_enabled(1); // [U6 orig] 0x2A8B0: ds:0340 = 1
	lua_pushboolean(L, b->active() && b->full_redraw());
	return 1;
}

/* [U6 orig] plan 109i-42 §84: whether the selected Avatar's death just made is inside a gathering walk that runs 0x2A86A /
   0x1890C right there (0x2C559 -> 0x2A8DA -> 0x2A90C); reading it clears the mark */
/* [U6 orig] plan 109i-42 §245 (S14 step 2): u6_set_pick_rec(v) - ds:B6B3 = v as the original's writer does: nil -> FFFF, a
   number as it is, an actor -> its number, an object -> its record (kept when the model has none) */
static int nscript_u6_set_pick_rec(lua_State *L)
{
	Event *ev = Game::get_game()->get_event();
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6)
		return 0;
	if(lua_isnoneornil(L, 1))
		ev->u6_pick_rec = -1;
	else if(lua_type(L, 1) == LUA_TNUMBER)
		ev->u6_pick_rec = (int)(sint16)lua_tointeger(L, 1);          // a word, signed as the original's compares
	else if(uint16 *an = (uint16 *)luaL_testudata(L, 1, "nuvie.Actor"))
		ev->u6_pick_rec = *an;
	else if(Obj **op = (Obj **)luaL_testudata(L, 1, "nuvie.Obj"))
	{
		int r = (*op && U6ObjListBridge::get()->active()) ? U6ObjListBridge::get()->obj_record(*op) : -1;
		if(r >= 0)
		{
			// [U6 orig] plan 109i-42 §247: u6_set_pick_rec(obj, true) - 0x2D04C of the record first (0x223BC:71, 0x22EB4:59)
			if(lua_toboolean(L, 2) && r >= 0x100 && U6ObjListBridge::get()->idle_for_query())
			{
				bool rok = false;
				// (plan 112k R9: a contained record - 0x2D04C only reads its word, no map binding to compare; as pick_transform)
				int q = U6ObjListBridge::get()->combat_resolve(r, rok, !(U6ObjListBridge::get()->model().flags[r] & 0x18));
				if(!rok)
					return 0;
				r = q;
			}
			ev->u6_pick_rec = r;
		}
	}
	return 0;                                                           // any other value: unchanged
}

/* [U6 orig] plan 109i-42 §255 (S14 step 7): 0x2D13D:130 - a spellbook / 0x150 attack's spell branch writes B6B3 =
   0x2D04C(EC9E), EC9E being that attack's B6B3 (2D13D:71: the player's input / an AI worktype's target, both on the mirror);
   ds:B6B3 = 0x2D04C(ds:B6B3) on the model's words only (the mirror may hold any stale value: 0 at start, a freed record);
   unchanged when the model cannot answer */
static int nscript_u6_resolve_pick_rec(lua_State *L)
{
	Event *ev = Game::get_game()->get_event();
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6)
		return 0;
	U6ObjListBridge *b = U6ObjListBridge::get();
	int r0 = ev->u6_pick_rec;
	if(!b->active() || !b->idle_for_query())
		return 0;
	bool rok = false;
	int q = b->combat_resolve(r0, rok, false);                       // a number only: no binding compared, no stop
	if(!rok)
		return 0;
	ev->u6_pick_rec = q;
	if(getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr, "U6OBJLIST pick record resolve: %d -> %d\n", r0, q);
	return 0;
}

/* [U6 orig] plan 109i-42 §274: u6_music_select() = 09A8 (0x377C8), u6_song_request(n) = 091A(n) (0x3773A) - the bridge's
   ds:28C0 / shared buffer state (nuvie's playback is its own); for the Lua ports of Help / death / arrest / the beggar */
static int nscript_u6_music_select(lua_State *L)
{
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active())
		U6ObjListBridge::get()->music_select();
	return 0;
}

static int nscript_u6_song_request(lua_State *L)
{
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active())
		U6ObjListBridge::get()->song_request((int)luaL_checkinteger(L, 1));
	return 0;
}

static int nscript_u6_gather_avatar_death(lua_State *L)
{
	lua_pushboolean(L, U6ObjListBridge::get()->take_gather_avatar());
	return 1;
}

/* plan 105 self-test only (env U6_SELFTEST): Look's search 0x30031 of obj by the selected actor (U6UseCode::u6_search);
   returns -1 (not handled), 0 (the original prints nothing) or 1 (searched) */
static int nscript_u6_test_search(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL || Game::get_game()->get_game_type() != NUVIE_GAME_U6)
		return 0;
	Obj *obj = nscript_get_obj_from_args(L, 1);
	if(obj == NULL)
		return 0;
	lua_pushinteger(L, static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_search(obj, obj->x, obj->y));
	return 1;
}

/* 109g self-test: execute the pending map/list update without teleporting the player. */
static int nscript_u6_selftest_settle_load(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL || Game::get_game()->get_game_type() != NUVIE_GAME_U6)
		return 0;
	Game *game = Game::get_game();
	MapCoord p = game->get_player()->get_actor()->get_location();
	// Tests injected during Lua load_game precede SaveGame's pending map/list update.
	game->get_obj_manager()->update(p.x, p.y, p.z, false);
	return 0;
}

/* 109i-2 self-test only: exercise the real hit rain scope / screen boundary / redraw.
 * Scope callbacks are protected so even a failed nested test balances the production frame stack. */
static int nscript_u6_selftest_hit_rain(lua_State *L)
{
	Game *game = Game::get_game();
	if(!getenv("U6_SELFTEST") || game->get_game_type() != NUVIE_GAME_U6) return 0;
	int op = luaL_checkinteger(L,1);
	MapWindow *map = game->get_map_window();
	if(op == 0)
	{
		luaL_checktype(L,2,LUA_TFUNCTION);
		lua_pushvalue(L,2);
		map->u6_hit_display_begin();
		int error = lua_pcall(L,0,0,0);
		map->u6_hit_display_end();
		if(error) return lua_error(L);
	}
	else if(op == 1) map->u6_hit_rain_screen();
	else if(op == 2) game->update_once_display();
	else return luaL_error(L,"unknown hit rain test operation");
	return 0;
}

namespace {
class U6IdleInputProbe : public GUI_Widget
{
public:
    int seen, first, last; bool reset_model, refuse_on_event;
    U6IdleInputProbe(bool r) : GUI_Widget(NULL,0,0,320,200), seen(0), first(-1), last(-1), reset_model(r), refuse_on_event(false) {}
    GUI_status HandleEvent(const SDL_Event *) override
    {
        int value=U6ObjListBridge::get()->effect_idle_enable();
        if(!seen) first=value;
        last=value; ++seen;
        if(reset_model) { U6ObjListBridge::get()->reset(); U6ObjListBridge::get()->effect_idle_state(111,7); reset_model=false; }
        if(refuse_on_event) U6ObjListBridge::get()->effects_note_refused();
        return GUI_YUM;
    }
    void Display(bool) override {}
};
class U6EffectsTimerProbe : public TimedEvent
{
public:
    int seen; bool refuse;
    explicit U6EffectsTimerProbe(bool r) : TimedEvent(0,TIMER_IMMEDIATE), seen(0), refuse(r)
    { tq_can_delete=false; }
    void timed(uint32) override
    {
        ++seen;
        if(refuse) U6ObjListBridge::get()->effects_note_refused();
        else (void)NUVIE_RAND(); // witness: this draw must not follow a refused callback
    }
};
char async_pause_owners[2];
class U6AsyncTimerProbe : public U6EffectsTimerProbe
{
    int action, resources;
public:
    explicit U6AsyncTimerProbe(int a, int r=0) : U6EffectsTimerProbe(false), action(a), resources(r) {}
    void timed(uint32) override
    {
        ++seen;
        U6ObjListBridge *b=U6ObjListBridge::get();
        Game *g=Game::get_game();
        if(resources&1)
        {
            g->u6_effect_pause(&async_pause_owners[1],PAUSE_WORLD|PAUSE_ANIMS,true);
            g->u6_effect_user_pause(&async_pause_owners[1],true);
        }
        if(resources&2) g->get_gui()->block(); // an independent owner reacquires even if already blocked
        if(resources&4) g->unpause_user(); // legacy must never borrow a checked wait's lease
        if(resources&8) g->get_view_manager()->get_inventory_view()->grab_focus();
        if(resources&128)
        {
            g->get_view_manager()->get_inventory_view()->set_actor(g->get_actor_manager()->get_actor(2));
            if(resources&8) g->get_view_manager()->get_inventory_view()->grab_focus();
        }
        if(resources&16) g->get_view_manager()->set_party_mode();
        if(resources&64) g->get_view_manager()->close_all_gumps();
        if(resources&(32|64))
        {
            Actor *a=g->get_actor_manager()->get_actor(1);
            g->get_view_manager()->open_container_view(a);g->get_view_manager()->open_doll_view(a);
        }
        if(action==1) b->effects_note_refused();
        else if(action==2) b->reset();
        else if(action==3) b->hook_unsupported("selftest Async timer stop");
        else { fprintf(stderr,"SELFTEST ASYNC witness ran\n"); (void)NUVIE_RAND(); return; }
        fprintf(stderr,"SELFTEST ASYNC injected action=%d depth=%d frame=%d\n",action,b->effect_busy(),b->effects_frame_refused());
    }
};
U6AsyncTimerProbe *async_first=NULL,*async_second=NULL;
class U6ShutdownWitness : public Effect
{
    bool notified;
public:
    explicit U6ShutdownWitness(Effect *child) : notified(false)
    { effect_manager->watch_effect(this,child); }
    ~U6ShutdownWitness()
    {
        fprintf(stderr,"SELFTEST %s shutdown suppressed normal completion\n",
            effect_manager->is_shutting_down() && !notified ? "PASS" : "FAIL");
    }
    uint16 callback(uint16,CallBack *,void *) override { notified=true; return 0; }
};
SleepEffect *native_sleep_probe=NULL;
class U6NativeSleepWitness : public CallBack
{
public:
    unsigned normal=0,cancelled=0;
    uint16 callback(uint16 msg,CallBack *,void *) override
    {
        if(msg==EFFECT_CB_COMPLETE) ++normal;
        else if(msg==EFFECT_CB_CANCELLED) ++cancelled;
        return 0;
    }
} native_sleep_witness;
Effect *fade_chain_probe=NULL;
U6NativeSleepWitness fade_chain_witness;
Obj fade_chain_object; // OUT captures pixels only; this object is never inserted into a map.
Effect *fade_chain_child()
{
    if(VanishEffect *v=dynamic_cast<VanishEffect *>(fade_chain_probe)) return v->selftest_child();
    if(FadeObjectEffect *f=dynamic_cast<FadeObjectEffect *>(fade_chain_probe)) return f->selftest_child();
    return NULL;
}
int fade_chain_state(lua_State *L)
{
    lua_newtable(L);
    lua_pushboolean(L,fade_chain_probe && fade_chain_probe->is_defunct());lua_setfield(L,-2,"done");
    lua_pushboolean(L,fade_chain_probe && fade_chain_probe->is_wait_cancelled());lua_setfield(L,-2,"cancelled");
    lua_pushboolean(L,fade_chain_child()!=NULL);lua_setfield(L,-2,"child");
    lua_pushinteger(L,fade_chain_witness.normal);lua_setfield(L,-2,"normal_notifications");
    lua_pushinteger(L,fade_chain_witness.cancelled);lua_setfield(L,-2,"cancel_notifications");
    return 1;
}
int native_sleep_state(lua_State *L,Game *g)
{
    lua_newtable(L);
    lua_pushinteger(L,native_sleep_probe ? (int)native_sleep_probe->selftest_phase() : -1);lua_setfield(L,-2,"phase");
    lua_pushboolean(L,native_sleep_probe && native_sleep_probe->selftest_timer_live());lua_setfield(L,-2,"timer_live");
    lua_pushboolean(L,native_sleep_probe && native_sleep_probe->selftest_child());lua_setfield(L,-2,"child");
    lua_pushboolean(L,native_sleep_probe && native_sleep_probe->is_defunct());lua_setfield(L,-2,"done");
    lua_pushboolean(L,native_sleep_probe && native_sleep_probe->is_wait_cancelled());lua_setfield(L,-2,"cancelled");
    lua_pushinteger(L,native_sleep_witness.normal);lua_setfield(L,-2,"normal_notifications");
    lua_pushinteger(L,native_sleep_witness.cancelled);lua_setfield(L,-2,"cancel_notifications");
    lua_pushinteger(L,g->get_clock()->get_hour());lua_setfield(L,-2,"hour");
    lua_pushinteger(L,g->get_clock()->get_minute());lua_setfield(L,-2,"minute");
    lua_pushinteger(L,g->get_party()->get_actor(0)->get_hp());lua_setfield(L,-2,"hp");
    lua_pushinteger(L,g->selftest_user_pause_count());lua_setfield(L,-2,"pause_count");
    return 1;
}
}

/* 109i-7 self-test only: observe the real idle/tile/poll entry points; no normal game API is added. */
static int nscript_u6_selftest_effects(lua_State *L)
{
    Game *g=Game::get_game(); U6ObjListBridge *b=U6ObjListBridge::get();
    if(!getenv("U6_SELFTEST") || g->get_game_type()!=NUVIE_GAME_U6) return 0;
    const char *op=luaL_checkstring(L,1);
    bool render_ok=false, sound_ok=false;
    int dispatch_result=-1;
    if(!strcmp(op,"state"))
    {
        if(lua_gettop(L)>1) b->effect_idle_state(luaL_checkinteger(L,2),luaL_checkinteger(L,3));
        if(lua_gettop(L)>3) b->effect_exchange(luaL_checkinteger(L,4));
        if(lua_gettop(L)>4) b->actor_hit_result(g->get_actor_manager()->get_actor(1),false,luaL_checkinteger(L,5));
    }
    else if(!strcmp(op,"dispatch-state"))
    {
        b->effect_pending(luaL_checkinteger(L,2));
        b->effect_enabled(luaL_checkinteger(L,3));
        b->effect_quake(luaL_checkinteger(L,4));
        g->get_map_window()->u6_effect_frame_begin();
    }
    else if(!strcmp(op,"fade-chain-start"))
    {
        const char *kind=luaL_checkstring(L,2);
        if(fade_chain_probe || FadeEffect::selftest_current()) return luaL_error(L,"Fade chain already pending");
        if(!strcmp(kind,"wait")) fade_chain_probe=new VanishEffect(VANISH_WAIT);
        else if(!strcmp(kind,"nowait")) fade_chain_probe=new VanishEffect(VANISH_NOWAIT);
        else if(!strcmp(kind,"object-out")) fade_chain_probe=new FadeObjectEffect(&fade_chain_object,FADE_OUT);
        else return luaL_error(L,"bad Fade chain fixture");
        fade_chain_witness.normal=fade_chain_witness.cancelled=0;
        fade_chain_probe->retain();
        g->get_effect_manager()->watch_effect(&fade_chain_witness,fade_chain_probe,true);
        return fade_chain_state(L);
    }
    else if(!strcmp(op,"fade-chain-finish") || !strcmp(op,"fade-chain-refuse"))
    {
        if(!fade_chain_probe || !fade_chain_child()) return luaL_error(L,"no pending Fade chain");
        if(!strcmp(op,"fade-chain-refuse"))
        {
            FadeEffect *fade=dynamic_cast<FadeEffect *>(fade_chain_child());
            if(!fade) return luaL_error(L,"chain fixture child is not Fade");
            // Fixture only: real Fade cleanup, then an injected typed dependency result.
            // Live Fade checked cancellation and its overlay contract remain unfinished.
            fade->delete_self();
            fade_chain_probe->callback(EFFECT_CB_CANCELLED,NULL,fade);
        }
        else
        {
            const uint32 start=SDL_GetTicks();
            while(!fade_chain_probe->is_defunct())
            {
                if(SDL_GetTicks()-start>10000 || b->effects_frame_refused()) return luaL_error(L,"Fade chain timeout");
                g->update_once(false);g->update_once_display();
            }
        }
        g->get_effect_manager()->update_effects();
        return fade_chain_state(L);
    }
    else if(!strcmp(op,"fade-chain-release") || !strcmp(op,"fade-chain-destroy"))
    {
        if(!fade_chain_probe) return luaL_error(L,"no Fade chain fixture");
        bool destroy=!strcmp(op,"fade-chain-destroy");
        if(!destroy && !fade_chain_probe->is_defunct()) return luaL_error(L,"Fade chain still pending");
        if(destroy)
        {
            if(FadeEffect *fade=dynamic_cast<FadeEffect *>(fade_chain_child())) fade->delete_self();
            g->get_effect_manager()->unwatch_effect(&fade_chain_witness,fade_chain_probe);
        }
        Effect *old=fade_chain_probe;fade_chain_probe=NULL;old->release();
        if(destroy) g->get_effect_manager()->delete_effect(old);
        g->get_effect_manager()->update_effects();
        if(!FadeEffect::selftest_current()) g->get_map_window()->set_overlay(NULL);
        return fade_chain_state(L);
    }
    else if(!strcmp(op,"sleep-probe-start"))
    {
        int hour=luaL_checkinteger(L,2),minute=luaL_checkinteger(L,3);
        if(native_sleep_probe || FadeEffect::selftest_current() || hour<0 || hour>23 || minute<0 || minute>59)
            return luaL_error(L,"bad native Sleep fixture");
        for(unsigned i=0;i<g->get_party()->get_party_size();++i)
        {
            Actor *actor=g->get_party()->get_actor(i);actor->set_hp(actor->get_maxhp());
        }
        Actor *actor=g->get_party()->get_actor(0);actor->set_hp(actor->get_maxhp()-2);
        native_sleep_witness.normal=native_sleep_witness.cancelled=0;
        if(lua_toboolean(L,4))
        {
            char until[16];snprintf(until,sizeof(until),"%d:%d",hour,minute);
            native_sleep_probe=new SleepEffect(std::string(until));
        }
        else native_sleep_probe=new SleepEffect((uint8)hour);
        native_sleep_probe->retain();
        g->get_effect_manager()->watch_effect(&native_sleep_witness,native_sleep_probe,true);
        return native_sleep_state(L,g);
    }
    else if(!strcmp(op,"sleep-probe-until"))
    {
        int phase=luaL_checkinteger(L,2);
        if(!native_sleep_probe || phase<1 || phase>3) return luaL_error(L,"bad Sleep phase fixture");
        const uint32 start=SDL_GetTicks();
        while(native_sleep_probe->selftest_phase()!=(unsigned)phase && !native_sleep_probe->is_defunct())
        {
            if(SDL_GetTicks()-start>10000 || b->effects_frame_refused()) return luaL_error(L,"native Sleep phase timeout");
            g->update_once(false);
            if(native_sleep_probe->selftest_phase()!=(unsigned)phase) g->update_once_display();
        }
        g->get_effect_manager()->update_effects();
        return native_sleep_state(L,g);
    }
    else if(!strcmp(op,"sleep-probe-refuse"))
    {
        if(!native_sleep_probe || !native_sleep_probe->selftest_child()) return luaL_error(L,"Sleep refusal requires child");
        Effect *child=native_sleep_probe->selftest_child();
        FadeEffect *fade=dynamic_cast<FadeEffect *>(child);
        if(!fade) return luaL_error(L,"Sleep fixture child is not Fade");
        // Fixture only: concrete normal cleanup precedes an injected typed dependency outcome.
        // This does not enable Fade checked cancellation or claim its overlay refusal contract.
        fade->delete_self();
        native_sleep_probe->callback(EFFECT_CB_CANCELLED,NULL,child);
        g->get_effect_manager()->update_effects();
        return native_sleep_state(L,g);
    }
    else if(!strcmp(op,"sleep-probe-state")) return native_sleep_state(L,g);
    else if(!strcmp(op,"sleep-probe-release") || !strcmp(op,"sleep-probe-destroy"))
    {
        if(!native_sleep_probe) return luaL_error(L,"no Sleep fixture");
        bool destroy=!strcmp(op,"sleep-probe-destroy");
        if(!destroy && !native_sleep_probe->is_defunct()) return luaL_error(L,"Sleep still pending");
        SleepEffect *old=native_sleep_probe;native_sleep_probe=NULL;old->release();
        if(destroy)
        {
            g->get_effect_manager()->unwatch_effect(&native_sleep_witness,old);
            g->get_effect_manager()->delete_effect(old);
        }
        g->get_effect_manager()->update_effects();
        if(!FadeEffect::selftest_current()) g->get_map_window()->set_overlay(NULL);
        return native_sleep_state(L,g);
    }
    else if(!strcmp(op,"dispatch-callback"))
        b->selftest_effects_callback(luaL_checkinteger(L,2),luaL_checkinteger(L,3),
            luaL_optinteger(L,4,0),luaL_optinteger(L,5,0),luaL_optinteger(L,6,0));
    else if(!strcmp(op,"dispatch") || !strcmp(op,"dispatch-pending") || !strcmp(op,"dispatch-depth") || !strcmp(op,"dispatch-txn") || !strcmp(op,"dispatch-explicit"))
    {
        bool depth=!strcmp(op,"dispatch-depth") || !strcmp(op,"dispatch-explicit");
        bool txn=!strcmp(op,"dispatch-txn");
        if(depth) b->effect_begin();
        if(txn) b->txn_begin(U6OL_COMMAND);
        dispatch_result=b->effect_dispatch(!strcmp(op,"dispatch-pending"),!strcmp(op,"dispatch-explicit"));
        if(depth) b->effect_end();
        if(txn) b->txn_end();
    }
    else if(!strcmp(op,"display")) g->update_once_display();
    else if(!strcmp(op,"sound-update")) g->get_sound_manager()->update();
    else if(!strcmp(op,"call-actor-update")) { lua_pushboolean(L,g->get_script()->call_actor_update_all()); return 1; }
    else if(!strcmp(op,"word-event-step")) { // §102: real Event entry and pending actor turn, including checked cancellation
        Event *ev=g->get_event(); Player *p=g->get_player();
        if(ev->get_mode()!=MOVE_MODE || g->user_paused()) return luaL_error(L,"word Event fixture is not ready");
        uint32 before=g->get_clock()->get_turn();
        SDL_Delay(p->get_walk_delay()+1);
        bool accepted=ev->move((sint16)luaL_checkinteger(L,2),(sint16)luaL_checkinteger(L,3));
        g->get_actor_manager()->moveActors();
        g->get_actor_manager()->moveActors(); // a cancelled turn must now wait, rather than rerun the selector
        lua_pushboolean(L,accepted);lua_pushboolean(L,p->get_u6_walk_blocked());
        lua_pushinteger(L,before);lua_pushinteger(L,g->get_clock()->get_turn());
        lua_pushboolean(L,g->user_paused());return 5;
    }
    else if(!strcmp(op,"move-actors")) { g->get_actor_manager()->startActors(); g->get_actor_manager()->moveActors(); }
    else if(!strcmp(op,"toggle-combat")) { lua_pushboolean(L,g->get_event()->toggle_combat()); return 1; } // plan 109i-41a-1b-2: the 'C' command's body
    else if(!strcmp(op,"walk-pause-start"))
    {
        if(g->get_party()->get_autowalk()) return luaL_error(L,"walk pause fixture already moving");
        MapCoord here=g->get_player()->get_actor()->get_location();
        g->get_party()->walk(&here,&here,1); // actual Party entry; no coordinate change in this fixture
    }
    else if(!strcmp(op,"walk-pause-until-stop"))
    {
        const uint32 start=SDL_GetTicks();
        while(g->get_party()->get_autowalk())
        {
            if(SDL_GetTicks()-start>10000 || b->effects_frame_refused()) return luaL_error(L,"walk pause fixture timeout");
            g->update_once(false);g->update_once_display();
        }
    }
    else if(!strcmp(op,"walk-pause-legacy-world"))
    {
        if(lua_toboolean(L,2)) g->pause_world();else g->unpause_world();
    }
    else if(!strcmp(op,"async-pause")) g->pause_user();
    else if(!strcmp(op,"async-unpause")) g->unpause_user();
    else if(!strcmp(op,"async-owner"))
    {
        int owner=luaL_checkinteger(L,2);
        if(owner<1 || owner>2) return luaL_error(L,"bad pause owner");
        const void *token=&async_pause_owners[owner-1];
        int mask=luaL_checkinteger(L,3);bool on=lua_toboolean(L,4);
        if(mask&~(PAUSE_USER|PAUSE_ANIMS|PAUSE_WORLD)) return luaL_error(L,"bad pause mask");
        if(mask&PAUSE_USER) g->u6_effect_user_pause(token,on);
        g->u6_effect_pause(token,mask&(PAUSE_ANIMS|PAUSE_WORLD),on);
    }
    else if(!strcmp(op,"async-gui"))
    {
        if(lua_toboolean(L,2)) g->get_gui()->block();else g->get_gui()->unblock();
    }
    else if(!strcmp(op,"async-magic-resume"))
    { lua_pushboolean(L,g->get_magic()->resume());return 1; }
    else if(!strcmp(op,"async-magic-replace"))
    { lua_pushboolean(L,g->get_magic()->cast_spell_directly(luaL_checkinteger(L,2)));return 1; }
    else if(!strcmp(op,"async-magic-paid"))
    {
        Magic *magic=g->get_magic();
        if(!magic->start_new_spell()) return luaL_error(L,"paid Cast fixture needs a readied book");
        Spell *spell=magic->get_spell(luaL_checkinteger(L,2));
        if(!spell) return luaL_error(L,"paid Cast fixture needs a known spell");
        // Feed the existing invocation callback, then execute the actual prerequisites/cost path.
        Event *event=g->get_event();EventInput *input=event->get_input();input->type=EVENTINPUT_KEY;
        for(const char *p=spell->invocation;*p;++p)
        { input->key=(SDL_Keycode)(unsigned char)*p;magic->callback(CB_DATA_READY,event,input); }
        lua_pushboolean(L,magic->cast());return 1;
    }
    else if(!strcmp(op,"async-magic-target"))
    {
        g->get_event()->select_target(luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4));
        return 0;
    }
    else if(!strcmp(op,"async-magic-select"))
    {
        Obj **obj=(Obj **)luaL_checkudata(L,2,"nuvie.Obj");
        g->get_event()->select_view_obj(*obj,g->get_player()->get_actor());return 0;
    }
    else if(!strcmp(op,"async-same-obj"))
    {
        Obj **a=(Obj **)luaL_checkudata(L,2,"nuvie.Obj");Obj **c=(Obj **)luaL_checkudata(L,3,"nuvie.Obj");
        lua_pushboolean(L,*a==*c);return 1;
    }
    else if(!strcmp(op,"async-ui-escape")) { g->get_event()->cancelAction();return 0; }
    else if(!strcmp(op,"async-ui-open"))
    {
        Actor *actor=g->get_actor_manager()->get_actor(luaL_checkinteger(L,2));
        g->get_view_manager()->open_container_view(actor);g->get_view_manager()->open_doll_view(actor);
    }
    else if(!strcmp(op,"async-ui-repeat")) g->get_event()->selftest_magic_prompt_cleanup();
    else if(!strcmp(op,"async-ui-clear")) g->get_view_manager()->close_all_gumps();
    else if(!strcmp(op,"async-magic-object"))
    {
        Obj *probe=new Obj();
        // A stale action must reject before ScriptThread can create a Lua Obj reference.
        bool good=g->get_magic()->resume(probe);
        bool untouched=!probe->is_script_obj();
        if(untouched) delete probe;
        lua_pushboolean(L,!good && untouched);return 1;
    }
    else if(!strcmp(op,"async-model-reset")) b->reset();
    else if(!strcmp(op,"async-model-stop")) b->hook_unsupported("selftest suspended Magic stop");
    else if(!strcmp(op,"async-quit")) g->quit();
    else if(!strcmp(op,"xor-rune-binding"))
    {
        Obj *o=nscript_get_obj_from_args(L,2);
        if(!o || !b->selftest_render_binding(o,lua_toboolean(L,3))) return luaL_error(L,"Rune fixture binding change failed");
    }
    else if(!strcmp(op,"explosion-plan"))
    {
        U6ExplosionFootprint::State plan;
        bool ok=b->explosion_footprint(b->generation(),luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4),plan);
        lua_newtable(L);lua_pushboolean(L,ok);lua_setfield(L,-2,"good");
        if(ok) {
            for(int i=0;i<64;++i) { lua_pushinteger(L,plan.hits[i]);lua_rawseti(L,-2,i+1); }
            lua_pushinteger(L,plan.last_x);lua_setfield(L,-2,"last_x");
            lua_pushinteger(L,plan.last_y);lua_setfield(L,-2,"last_y");
        }
        return 1;
    }
    else if(!strcmp(op,"cannon-object"))
    {
        int r=luaL_checkinteger(L,2);
        if(!b->active() || r<0x100 || r>=U6ObjList::N) return luaL_error(L,"bad Cannon input object record");
        nscript_new_obj_var(L,b->record_obj(r));return 1;
    }
    else if(!strcmp(op,"cannon-first"))
    {
        // Read a copied numeric query; observing test input must not change the live iterator.
        if(!b->active()) return luaL_error(L,"Cannon input needs active model");
        std::unique_ptr<U6ObjList::Mem> state(new U6ObjList::Mem(b->model()));
        int r=state->first_at(luaL_checkinteger(L,4),luaL_checkinteger(L,3),luaL_checkinteger(L,2),
                              state->tf2tab,state->bttab);
        lua_pushinteger(L,r);return 1;
    }
    else if(!strcmp(op,"cannon-checked"))
    {
        // Fixture-only source: it lives across the wait and is never inserted into map/model lists.
        Obj source;source.obj_n=OBJ_U6_CANNON;source.frame_n=luaL_checkinteger(L,5);
        source.x=luaL_checkinteger(L,2);source.y=luaL_checkinteger(L,3);source.z=luaL_checkinteger(L,4);
        CannonballEffect *c=new CannonballEffect(&source);c->retain();
        U6NativeSleepWitness witness;g->get_effect_manager()->watch_effect(&witness,c,true);
        bool good=(new AsyncEffect(c))->run_checked(*c);
        g->get_effect_manager()->update_effects();g->get_effect_manager()->update_effects();
        lua_newtable(L);
        lua_pushboolean(L,good);lua_setfield(L,-2,"good");
        lua_pushboolean(L,c->is_defunct());lua_setfield(L,-2,"done");
        lua_pushboolean(L,c->is_wait_cancelled());lua_setfield(L,-2,"cancelled");
        lua_pushinteger(L,witness.normal);lua_setfield(L,-2,"normal_notifications");
        lua_pushinteger(L,witness.cancelled);lua_setfield(L,-2,"cancel_notifications");
        c->release();g->get_effect_manager()->update_effects();
        g->get_effect_manager()->unwatch_effect(&witness);
        return 1;
    }
    else if(!strcmp(op,"xor-checked"))
    {
        const char *mode=luaL_checkstring(L,2);
        SDL_Surface *foreign=NULL;
        if(!strcmp(mode,"existing"))
        {
            foreign=g->get_map_window()->get_sdl_surface();
            SDL_FillRect(foreign,NULL,0x35);g->get_map_window()->set_overlay(foreign);
        }
        XorEffect *x=new XorEffect(15,true);x->retain();
        if(!strcmp(mode,"replace"))
        {
            foreign=g->get_map_window()->get_sdl_surface();
            SDL_FillRect(foreign,NULL,0x35);g->get_map_window()->set_overlay(foreign);
        }
        else if(!strcmp(mode,"same") || !strcmp(mode,"get"))
        {
            foreign=g->get_map_window()->peek_overlay();
            if(!foreign) return luaL_error(L,"Xor fixture has no overlay");
            if(!strcmp(mode,"same")) g->get_map_window()->set_overlay(foreign);
            else g->get_map_window()->get_overlay();
        }
        else if(!strcmp(mode,"clear")) g->get_map_window()->set_overlay(NULL);
        else if(!strcmp(mode,"direct")) x->cancel_wait(); // no global fence: checked wait must observe the child
        uint64_t token=g->get_map_window()->get_overlay_generation();
        std::vector<uint8> pixels;
        if(foreign) pixels.assign((uint8 *)foreign->pixels,(uint8 *)foreign->pixels+foreign->pitch*foreign->h);
        U6NativeSleepWitness witness;g->get_effect_manager()->watch_effect(&witness,x,true);
        bool good=(new AsyncEffect(x))->run_checked(*x);
        g->get_effect_manager()->update_effects();g->get_effect_manager()->update_effects();
        bool preserved=foreign && g->get_map_window()->peek_overlay()==foreign
            && g->get_map_window()->get_overlay_generation()==token
            && !memcmp(foreign->pixels,pixels.data(),pixels.size());
        lua_newtable(L);
        lua_pushboolean(L,good);lua_setfield(L,-2,"good");
        lua_pushboolean(L,x->is_defunct());lua_setfield(L,-2,"done");
        lua_pushboolean(L,x->is_wait_cancelled());lua_setfield(L,-2,"cancelled");
        lua_pushboolean(L,preserved);lua_setfield(L,-2,"foreign_preserved");
        lua_pushinteger(L,witness.normal);lua_setfield(L,-2,"normal_notifications");
        lua_pushinteger(L,witness.cancelled);lua_setfield(L,-2,"cancel_notifications");
        x->release();g->get_effect_manager()->update_effects();
        g->get_effect_manager()->unwatch_effect(&witness);
        if(foreign && g->get_map_window()->peek_overlay()==foreign)g->get_map_window()->set_overlay(NULL);
        return 1;
    }
    else if(!strcmp(op,"async-normal"))
    {
        const char *kind=luaL_checkstring(L,2);Effect *child=NULL;
        if(!strcmp(kind,"xor")) child=new XorEffect(30);
        else if(!strcmp(kind,"vanish")) child=new VanishEffect(VANISH_WAIT);
        else if(!strcmp(kind,"projectile"))
        {
            MapCoord from=g->get_player()->get_actor()->get_location();
            MapCoord to(luaL_checkinteger(L,3),luaL_checkinteger(L,4),from.z);
            child=new ProjectileEffect(399,from,to,32,false,0,0,0);
        }
        else return luaL_error(L,"bad normal effect fixture");
        child->retain();
        AsyncEffect *wait=new AsyncEffect(child);wait->run();
        bool done=child->is_defunct();child->release();
        g->get_effect_manager()->update_effects();g->get_effect_manager()->update_effects();
        lua_pushboolean(L,done);return 1;
    }
    else if(!strcmp(op,"async-shutdown"))
    {
        HitEffect *hit=new HitEffect(g->get_player()->get_actor());
        new AsyncEffect(hit); // the child precedes its retaining Async in the manager
        U6TimedWait *timer=new U6TimedWait();timer->start_timer(10000);
        new AsyncEffect(timer);
        new U6ShutdownWitness(hit);
        new U6ShutdownWitness(timer);
        new U6ShutdownWitness(new VanishEffect(VANISH_WAIT));
        g->quit(); // run the actual Game destructor after the load hook returns
    }
    else if(!strcmp(op,"async-collect"))
    {
        if(b->effect_busy()) return luaL_error(L,"collect requires the outside caller boundary");
        g->get_effect_manager()->update_effects();g->get_effect_manager()->update_effects();
    }
    else if(!strcmp(op,"async-counts"))
    {
        lua_newtable(L);
        lua_pushboolean(L,g->get_party()->get_autowalk());lua_setfield(L,-2,"autowalk");
        lua_pushboolean(L,g->get_player()->is_mapwindow_centered());lua_setfield(L,-2,"camera_centered");
        lua_pushinteger(L,g->get_effect_manager()->selftest_size());lua_setfield(L,-2,"effects");
        lua_pushinteger(L,g->get_effect_manager()->selftest_watches());lua_setfield(L,-2,"watches");
        lua_pushinteger(L,g->get_map_window()->get_anim_manager()->selftest_size());lua_setfield(L,-2,"anims");
        lua_pushinteger(L,g->selftest_user_pause_count());lua_setfield(L,-2,"pause_count");
        lua_pushboolean(L,g->anims_paused());lua_setfield(L,-2,"anims_paused");
        lua_pushboolean(L,g->world_paused());lua_setfield(L,-2,"world_paused");
        lua_pushboolean(L,g->get_actor_manager()->get_update());lua_setfield(L,-2,"actors_running");
        lua_pushboolean(L,g->get_gui()->get_block_input());lua_setfield(L,-2,"gui_blocked");
        lua_pushboolean(L,g->get_magic()->u6_action_refused());lua_setfield(L,-2,"magic_refused");
        lua_pushboolean(L,g->get_magic()->is_waiting_to_resume());lua_setfield(L,-2,"magic_waiting");
        lua_pushboolean(L,g->get_gui()->get_focused_widget()==g->get_view_manager()->get_inventory_view());lua_setfield(L,-2,"inventory_focus");
        lua_pushboolean(L,g->get_view_manager()->get_current_view()==g->get_view_manager()->get_inventory_view());lua_setfield(L,-2,"inventory_current");
        lua_pushinteger(L,g->get_view_manager()->selftest_gumps());lua_setfield(L,-2,"gumps");
        lua_pushinteger(L,g->get_view_manager()->selftest_prompt_gumps());lua_setfield(L,-2,"prompt_gumps");
        lua_pushboolean(L,g->get_view_manager()->get_inventory_view()->get_party_member_num()==g->get_party()->get_member_num(g->get_actor_manager()->get_actor(2)));lua_setfield(L,-2,"foreign_inventory_actor");
        return 1;
    }
    else if(!strcmp(op,"async-timer"))
    {
        U6TimedWait *timer=new U6TimedWait();timer->start_timer(10000);
        AsyncEffect *wait=new AsyncEffect(timer);
        lua_pushboolean(L,wait->run_checked(*timer));return 1;
    }
    else if(!strcmp(op,"async-arm"))
    {
        int action=luaL_checkinteger(L,2);
        if(action<1 || action>3 || async_first || async_second) return luaL_error(L,"bad Async timer fixture");
        // U6EffectsTimerProbe sets tq_can_delete=false; this external owner releases both after run returns.
        async_first=new U6AsyncTimerProbe(action,luaL_optinteger(L,3,0));async_second=new U6AsyncTimerProbe(0);
        g->get_event()->get_time_queue()->add_timer(async_first);
        g->get_event()->get_time_queue()->add_timer(async_second);
    }
    else if(!strcmp(op,"async-unarm"))
    {
        if(!async_first || !async_second) return luaL_error(L,"Async fixture was not armed");
        int first=async_first->seen,second=async_second->seen;
        g->get_event()->get_time_queue()->remove_timer(async_first);
        g->get_event()->get_time_queue()->remove_timer(async_second);
        delete async_first;delete async_second;async_first=async_second=NULL;
        lua_newtable(L);
        lua_pushinteger(L,first);lua_setfield(L,-2,"first");
        lua_pushinteger(L,second);lua_setfield(L,-2,"second");
        lua_pushboolean(L,b->effects_frame_refused());lua_setfield(L,-2,"frame_refused");
        lua_pushboolean(L,g->user_paused());lua_setfield(L,-2,"user_paused");
        return 1;
    }
    else if(!strcmp(op,"fade-startup") || !strcmp(op,"fade-shared-control") || !strcmp(op,"fade-regular"))
    {
        if(FadeEffect::selftest_current() || g->user_paused() || b->effect_busy() || b->effects_frame_refused())
            return luaL_error(L,"fade probe requires an unpaused clean boundary");
        bool startup=strcmp(op,"fade-regular")!=0;
        FadeEffect *fade=NULL;
        if(startup)
        {
            g->update_once(false); // real first MapWindow::update, never recreate its static startup hook
            fade=FadeEffect::selftest_current();
            if(!fade || fade->is_defunct() || !dynamic_cast<GameFadeInEffect *>(fade))
                return luaL_error(L,"fade probe did not reach the actual first startup instance");
            if(!strcmp(op,"fade-shared-control")) fade->selftest_shared_pixels();
        }
        else fade=new FadeEffect(FADE_PIXELATED_ONTOP,FADE_IN,(uint32)0);
        fade->retain(); // AsyncEffect is manager-owned; retain the fade separately until observations finish
        AsyncEffect *wait=new AsyncEffect(fade); wait->run(false);
        uint32 calls=fade->selftest_pixel_calls();
        bool isolated=fade->selftest_private_pixels(),done=fade->is_defunct();
        fade->release();
        g->get_effect_manager()->update_effects();
        g->get_effect_manager()->update_effects(); // fade can precede the Async which releases its last retain
        lua_newtable(L);
        lua_pushinteger(L,calls);lua_setfield(L,-2,"calls");
        lua_pushboolean(L,isolated);lua_setfield(L,-2,"private");
        lua_pushboolean(L,done);lua_setfield(L,-2,"done");
        lua_pushboolean(L,g->user_paused());lua_setfield(L,-2,"user_paused");
        lua_pushboolean(L,FadeEffect::selftest_current()!=NULL);lua_setfield(L,-2,"current");
        return 1;
    }
    else if(!strcmp(op,"callback-fence"))
    {
        int kind=luaL_checkinteger(L,2), entry=luaL_checkinteger(L,3);
        if(kind<0 || kind>2 || entry<0 || entry>1) return luaL_error(L,"bad callback fence fixture");
        SDL_Event ev; while(SDL_PollEvent(&ev)) {} // isolate the two queued witnesses
        U6IdleInputProbe *probe=new U6IdleInputProbe(false);
        GUI *gui=g->get_gui(); GUI_Widget *old=gui->get_locked_widget();
        if(gui->AddWidget(probe)<0) { delete probe; return luaL_error(L,"callback probe allocation failed"); }
        gui->lock_input(probe); probe->refuse_on_event=kind==2;
        U6EffectsTimerProbe first(true),second(false),other(false);
        TimeQueue *queue=kind ? g->get_event()->get_game_time_queue() : g->get_event()->get_time_queue();
        TimeQueue *other_queue=g->get_event()->get_game_time_queue();
        if(kind<2) { queue->add_timer(&first); queue->add_timer(&second); }
        if(kind==0) other_queue->add_timer(&other);
        memset(&ev,0,sizeof(ev));ev.type=SDL_MOUSEBUTTONDOWN;ev.button.button=SDL_BUTTON_LEFT;
        SDL_PushEvent(&ev); SDL_PushEvent(&ev);
        if(entry) g->update_once(true); else g->get_event()->update();
        int remaining=0; while(SDL_PollEvent(&ev)) ++remaining;
        queue->remove_timer(&first);queue->remove_timer(&second);other_queue->remove_timer(&other);
        gui->lock_input(old);gui->removeWidget(probe);
        lua_newtable(L);
        lua_pushinteger(L,first.seen);lua_setfield(L,-2,"first_timer");
        lua_pushinteger(L,second.seen);lua_setfield(L,-2,"second_timer");
        lua_pushinteger(L,other.seen);lua_setfield(L,-2,"other_timer");
        lua_pushinteger(L,probe->seen);lua_setfield(L,-2,"seen");
        lua_pushinteger(L,remaining);lua_setfield(L,-2,"remaining");
        lua_pushboolean(L,b->effects_frame_refused());lua_setfield(L,-2,"frame_refused");
        delete probe; return 1;
    }
    else if(!strcmp(op,"render-state"))
        b->selftest_render_state(luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4),luaL_checkinteger(L,5));
    else if(!strcmp(op,"rear-owner-guard")) { // §108: scoped ownership corruption, restored before returning to Lua
        bool intact=b->selftest_rear_owner_guard(luaL_checkinteger(L,2),luaL_checkinteger(L,3));
        lua_pushboolean(L,intact); lua_pushboolean(L,b->active()); return 2;
    }
    else if(!strcmp(op,"actor-move-flags")) { // §107: raw fixture at the actual Use boundary, after 13305(0)
        int id=luaL_checkinteger(L,2);
        if(id<0 || id>255) return luaL_error(L,"invalid actor movement flags fixture");
        Actor *a=g->get_actor_manager()->get_actor((uint8)id);
        if(!a) return luaL_error(L,"missing actor movement flags fixture");
        if(lua_gettop(L)>=3) {
            int flags=luaL_checkinteger(L,3);
            if(flags<0 || flags>255) return luaL_error(L,"invalid raw actor movement flags");
            a->set_movement_flags((uint8)flags);
        }
        lua_pushinteger(L,a->get_movement_flags()); return 1;
    }
    else if(!strcmp(op,"actor-status"))
    {
        int a=luaL_checkinteger(L,2);
        if(a<0 || a>255) return luaL_error(L,"bad raw actor status fixture");
        g->get_actor_manager()->get_actor(a)->u6_set_status_byte(luaL_checkinteger(L,3));
    }
    else if(!strcmp(op,"saved-word")) // plan 109i-42 §157: raw saved word ds:8C30 fixture (Actor.u6_name's sleep/death branch)
    {
        int a=luaL_checkinteger(L,2);
        if(a<0 || a>255) return luaL_error(L,"bad raw saved word fixture");
        g->get_actor_manager()->get_actor(a)->u6_set_saved_word((uint16)luaL_checkinteger(L,3));
    }
    else if(!strcmp(op,"sound")) sound_ok=b->effect_sound();
    else if(!strcmp(op,"sound-depth") || !strcmp(op,"sound-txn"))
    {
        bool depth=!strcmp(op,"sound-depth");
        if(depth) b->effect_begin(); else b->txn_begin(U6OL_COMMAND);
        sound_ok=b->effect_sound();
        if(depth) b->effect_end(); else b->txn_end();
    }
    else if(!strcmp(op,"sound-state"))
        b->selftest_ambient(luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4),luaL_checkinteger(L,5),luaL_checkinteger(L,6));
    else if(!strcmp(op,"sound-failure")) b->selftest_ambient_failure(luaL_checkinteger(L,2));
    else if(!strcmp(op,"ambient-ends")) // plan 109 §513 E2a (test only): U6Ambient::ends_in_list on an injected state -
    {                                   // (count, type0..3, song, position, driver, tick, clock, bell, limit, time_stop)
        U6Ambient::State s; U6Render::State r;
        r.list.count=(uint16)luaL_checkinteger(L,2);
        for(int i=0;i<4;++i) r.list.type[i]=(uint16)luaL_checkinteger(L,3+i);
        r.song=(uint8)luaL_checkinteger(L,7); r.position=(uint8)luaL_checkinteger(L,8);
        s.driver=(uint16)luaL_checkinteger(L,9); const uint16 tick=(uint16)luaL_checkinteger(L,10);
        s.clock_strikes=(uint8)luaL_checkinteger(L,11); s.bell_strikes=(uint8)luaL_checkinteger(L,12);
        s.limit=(uint16)luaL_checkinteger(L,13);
        if(!U6Ambient::valid_tune(r)) return luaL_error(L,"bad ambient-ends tune");
        lua_pushboolean(L,U6Ambient::ends_in_list(s,r,tick,(uint8)luaL_checkinteger(L,14)));
        lua_pushinteger(L,r.position); return 2;
    }
    else if(!strcmp(op,"dirty-rect"))   // plan 109 §513 E2c-a (test only): U6DirtyRect's state (0 BSS0 / 1 RESET / 2
    {                                   // UNKNOWN / 3 KNOWN) before an optional set to the 2nd argument (3: + 4 words)
        const uint8_t before=U6DirtyRect::state();
        if(lua_gettop(L)>=2) { const lua_Integer v=luaL_checkinteger(L,2); if(v<0 || v>3) return luaL_error(L,"bad dirty-rect state");
            if(v==3) for(int i=0;i<4;++i) U6DirtyRect::known_words()[i]=(uint16_t)luaL_checkinteger(L,3+i);   // KNOWN: + 4 words
            U6DirtyRect::state()=(uint8_t)v; }
        lua_pushinteger(L,before); return 1;
    }
    else if(!strcmp(op,"dirty-path"))   // plan 109 §513 E2c-b1 (test only): U6DirtyRect::drawn_rect(fx, fy, tx, ty, tile, cx,
    {                                   // cy, stop) -> code (0 unchanged / 1 words / 2 residue), ECBC, ECBE, ECC0, ECC2
        uint16_t w[4]={0,0,0,0};
        const int code=U6DirtyRect::drawn_rect((int)luaL_checkinteger(L,2),(int)luaL_checkinteger(L,3),(int)luaL_checkinteger(L,4),
            (int)luaL_checkinteger(L,5),(uint16_t)luaL_checkinteger(L,6),(int)luaL_checkinteger(L,7),(int)luaL_checkinteger(L,8),
            (int32_t)luaL_checkinteger(L,9),w);
        lua_pushinteger(L,code); for(int i=0;i<4;++i) lua_pushinteger(L,w[i]); return 5;
    }
    else if(!strcmp(op,"dirty-visual")) // plan 109 §513 E2c-b1 (test only): U6DirtyRect::projectile_visual(tile, fx, fy, tx, ty,
        { uint16_t vx[2],vy[2]; vx[0]=vx[1]=(uint16_t)luaL_checkinteger(L,5); vy[0]=vy[1]=(uint16_t)luaL_checkinteger(L,6);   // single)
          U6DirtyRect::projectile_visual((uint16_t)luaL_checkinteger(L,2),(uint16_t)luaL_checkinteger(L,3),(uint16_t)luaL_checkinteger(L,4),
            lua_toboolean(L,7)!=0 ? 1 : 2,vx,vy);                   // single false: several targets (the target twice)
          lua_pushinteger(L,U6DirtyRect::state()); return 1; }
    else if(!strcmp(op,"dirty-visual-multi")) // plan 109 §513 F2c (test only): projectile_visual(tile, fx, fy, x1, y1, ...) -> the state
        { const int cnt=(lua_gettop(L)-4)/2; uint16_t vx[3]={0,0,0},vy[3]={0,0,0};
          for(int i=0;i<cnt && i<3;++i) { vx[i]=(uint16_t)luaL_checkinteger(L,5+2*i); vy[i]=(uint16_t)luaL_checkinteger(L,6+2*i); }
          U6DirtyRect::projectile_visual((uint16_t)luaL_checkinteger(L,2),(uint16_t)luaL_checkinteger(L,3),(uint16_t)luaL_checkinteger(L,4),
            cnt<=3 ? cnt : -1,vx,vy);
          lua_pushinteger(L,U6DirtyRect::state()); return 1; }
    else if(!strcmp(op,"flight-audio")) // plan 109 §513 F1 (test only): the flight sound's audio flag (-1 native, 0 / 1 forced),
    {                                   // returns the palette count ds:01D2 before the set
        U6ObjListBridge *fb=U6ObjListBridge::get(); const uint8 before=fb->pal_count;
        if(lua_gettop(L)>=2) fb->selftest_flight_audio=(int)luaL_checkinteger(L,2);
        lua_pushinteger(L,before); return 1;
    }
    else if(!strcmp(op,"dirty-words"))  // plan 109 §513 E2c-b1 (test only): state, then ECBC..ECC2 when known (else -1)
    {
        uint16_t w[4]; const bool ok=U6DirtyRect::words(w);
        lua_pushinteger(L,U6DirtyRect::state()); for(int i=0;i<4;++i) lua_pushinteger(L,ok ? (lua_Integer)w[i] : -1);
        lua_pushboolean(L,U6DirtyRect::token().on); return 6;
    }
    else if(!strcmp(op,"hour-flag")) g->get_clock()->set_u6_hour_flag(luaL_checkinteger(L,2));
    else if(!strcmp(op,"render")) render_ok=b->effect_render();
    else if(!strcmp(op,"view-load")) render_ok=b->view_load();   // plan 109i-29c: the load's view hook, as after the update
    else if(!strcmp(op,"view-frame")) render_ok=b->effect_render(true); // plan 109i-30: a 0x18F86 (the original teleport's 0x186B7)
    else if(!strcmp(op,"view-mode")) // plan 109i-39b2: the status panel - 0 party list, 1 inventory, 2 stats
    {
        int v=luaL_checkinteger(L,2);
        if(v==0) g->get_view_manager()->set_party_mode();
        else if(v==1) g->get_view_manager()->set_inventory_mode();
        else g->get_view_manager()->set_actor_mode();
    }
    else if(!strcmp(op,"avail")) render_ok=b->view_available((uint8)luaL_checkinteger(L,2),"probe")==1; // plan 109i-30: 0x1EE03(a)
    else if(!strcmp(op,"unbound")) { lua_pushinteger(L,b->unbound_resident()); return 1; } // plan 109i-40d1
    else if(!strcmp(op,"player-snapshot")) { // §110: read-only sparse state for an original Player oracle
        std::vector<uint8> bytes;
        if(!b->selftest_player_snapshot(bytes)) return 0;
        lua_pushlstring(L,(const char *)&bytes[0],bytes.size()); return 1;
    }
    else if(!strcmp(op,"word-world-state")) { // plan 109i-42 §99: full globals, separate from packed actor locations
        if(!b->active()) return 0;
        uint16 z; g->get_map_window()->get_word_level(&z);
        lua_pushinteger(L,(uint16)b->model().level); lua_pushinteger(L,z);
        lua_pushinteger(L,g->get_actor_manager()->world_level()); return 3;
    }
    else if(!strcmp(op,"word-walk-type")) { // §101 structural movement control; no polymorph spell claim
        Actor *a=g->get_player()->get_actor(); uint16 word=(uint16)luaL_checkinteger(L,2);
        if(!a || !b->active() || b->movement_level(a,a->get_z())!=0xFFFF || (a->get_surrounding_obj_list() && !a->get_surrounding_obj_list()->empty())
           || ((word&0x3FF)!=OBJ_U6_BIRD && (word&0x3FF)!=(a->get_u6_saved_word()&0x3FF)))
            return luaL_error(L,"word walk type needs the bodyless FFFF Avatar and bird/original word");
        uint16 previous=b->model().objw[a->get_actor_num()];
        static_cast<U6Actor *>(a)->u6_dismount_word(word); b->actor_word_written(a);
        lua_pushinteger(L,previous); return 1;
    }
    else if(!strcmp(op,"word-viewport")) { // plan 109i-42 §98: real boundary fill/draw, with exact viewport restoration
        uint16 z=(uint16)luaL_checkinteger(L,2), before;
        MapWindow *mw=g->get_map_window(); mw->get_word_level(&before);
        sint16 bx=mw->get_cur_x(), by=mw->get_cur_y(); int mx,my; b->centre_model(mx,my);
        std::vector<uint16> tiles; uint16 x=0,y=0,w=0,h=0;
        MapWindow::WordViewBlack black;
        bool ok=mw->u6_selftest_word_view(z,tiles,x,y,w,h,&black);
        uint16 after; mw->get_word_level(&after); int ax,ay; b->centre_model(ax,ay);
        Actor *p=g->get_player()->get_actor();
        bool alias=g->get_game_map()->get_actor(p->get_x(),p->get_y(),0xFFFF)==NULL
            && g->get_actor_manager()->get_actor(p->get_x(),p->get_y(),0xFFFF)==NULL
            && g->get_game_map()->get_actor(p->get_x(),p->get_y(),0x100)==NULL
            && g->get_actor_manager()->get_actor(p->get_x(),p->get_y(),0x100)==NULL
            && !g->get_game_map()->is_passable(379,90,0x100)
            && !g->get_game_map()->is_passable_from_dir(379,90,0x100,0)
            && g->get_game_map()->get_dmg_tile(379,90,0x100)==NULL
            && !g->get_game_map()->can_put_obj(379,90,0x100);
        std::string bytes; for(size_t i=0;i<tiles.size();i++) { bytes+=(char)(tiles[i]&0xFF); bytes+=(char)(tiles[i]>>8); }
        lua_pushboolean(L,ok); lua_pushlstring(L,bytes.data(),bytes.size());
        lua_pushinteger(L,x); lua_pushinteger(L,y); lua_pushinteger(L,w); lua_pushinteger(L,h);
        lua_pushboolean(L,before==after && bx==mw->get_cur_x() && by==mw->get_cur_y() && mx==ax && my==ay);
        lua_pushboolean(L,alias);
        std::string black_bytes; for(size_t i=0;i<black.tiles.size();i++) { black_bytes+=(char)(black.tiles[i]&0xFF); black_bytes+=(char)(black.tiles[i]>>8); }
        lua_pushlstring(L,black_bytes.data(),black_bytes.size());
        lua_pushinteger(L,black.x); lua_pushinteger(L,black.y); lua_pushboolean(L,black.xray);
        return 12;
    }
    else if(!strcmp(op,"native-word-update")) { // plan 109i-42 §97: real cleanup/window/cache on a word layer
        if(!b->active()) return 0;
        uint16 z=(uint16)luaL_checkinteger(L,2);
        Obj *probe=nscript_get_obj_from_args(L,3); // test uses a permanent map object, which cleanup cannot delete
        if(!probe || (probe->status & OBJ_STATUS_TEMPORARY)) return luaL_error(L,"permanent probe required");
        uint16 x,y; g->get_map_window()->u6_effect_centre(x,y);
        unsigned generation=b->generation();
        g->get_obj_manager()->u6_update(x,y,z,false);
        if(b->generation()!=generation || !b->active()) return 0; // the callback may have freed probe and replaced the model
        int temps=0; ActorManager *am=g->get_actor_manager();
        for(int i=203;i<256;i++) { Actor *a=am->get_actor(i); if(a && a->get_obj_n() && am->is_temp_actor(a)) temps++; }
        lua_pushinteger(L,b->model().level); lua_pushinteger(L,(uint16)b->model().win_level);
        lua_pushinteger(L,b->model().obj_free_n); lua_pushinteger(L,temps);
        lua_pushboolean(L,g->get_obj_manager()->u6_resident(probe));
        return 5;
    }
    else if(!strcmp(op,"native-update-call")) { // §114: include inactive compatibility, no borrowed probe/model after Lua
        uint16 z=(uint16)luaL_checkinteger(L,2), x,y; bool teleport=lua_toboolean(L,3)!=0;
        g->get_map_window()->u6_effect_centre(x,y);
        unsigned generation=b->generation(); bool was_active=b->active();
        g->get_obj_manager()->u6_update(x,y,z,teleport);
        lua_pushboolean(L,b->generation()==generation && (!was_active || b->active())); return 1;
    }
    else if(!strcmp(op,"native-update-last")) { // §114: read only, after callback replacement/abort
        uint16 x,y; uint8 z; g->get_obj_manager()->u6_selftest_last_update(x,y,z);
        lua_pushinteger(L,x); lua_pushinteger(L,y); lua_pushinteger(L,z); return 3;
    }
    else if(!strcmp(op,"sequence-clean")) { // §114: no borrowed hook/overlay survives a returned sequence
        lua_pushboolean(L,b->selftest_sequence_clean()); return 1;
    }
    else if(!strcmp(op,"constructor-pending")) { // §114: explicitly injected previous borrowed scalar for the native test
        ActorManager *am=g->get_actor_manager();
        if(lua_gettop(L)>1) am->u6_pending_serpent_qty=(sint16)luaL_checkinteger(L,2);
        lua_pushinteger(L,am->u6_pending_serpent_qty); return 1;
    }
    else if(!strcmp(op,"constructor-state")) { // §114: native state, including free slots hidden from the model view
        ActorManager *am=g->get_actor_manager();
        lua_pushinteger(L,am->u6_pending_serpent_qty);
        lua_pushboolean(L,b->selftest_construct_clean());
        std::string bytes;
        auto word=[&](unsigned n) { bytes+=(char)(n&0xFF); bytes+=(char)((n>>8)&0xFF); };
        for(unsigned i=0;i<0x100;i++) {
            Actor *a=am->get_actor((uint8)i);
            word(a!=NULL);
            if(!a) continue;
            word(a->get_obj_n()); word(a->get_frame_n()); word(a->get_worktype()); word(a->is_visible());
            word(a->get_x()); word(a->get_y()); word(a->get_z());
        }
        lua_pushlstring(L,bytes.data(),bytes.size()); return 3;
    }
    else if(!strcmp(op,"egg-registered")) { // §114: inspect registration, without dereferencing the borrowed Obj
        lua_pushboolean(L,g->get_egg_manager()->egg_token(nscript_get_obj_from_args(L,2))!=0); return 1;
    }
    else if(!strcmp(op,"egg-lifetime-check")) { // §114: deterministic same-address reuse, separate from the live world
        EggManager eggs(g->get_config(),NUVIE_GAME_U6,g->get_game_map());
        Obj *p=new Obj(); p->obj_n=OBJ_U6_EGG;
        bool ok=true; unsigned checks=0;
        auto check=[&](bool v) { ok=ok&&v; ++checks; };
        eggs.add_egg(p); uint64_t reg=eggs.egg_token(p);
        eggs.add_egg(p); eggs.ensure_egg(p);
        check(reg && eggs.egg_token(p)==reg && eggs.get_egg_list()->size()==1);
        uint64_t first=eggs.watch_object(p), second=eggs.watch_object(p);
        check(first && first==second && eggs.object_alive(p,first));
        eggs.unwatch_object(p,first); check(eggs.object_alive(p,second));
        eggs.unwatch_object(p,second); check(!eggs.object_alive(p,second));
        first=eggs.watch_object(p); second=eggs.watch_object(p);
        eggs.remove_egg(p); check(!eggs.egg_token(p) && eggs.get_egg_list()->empty());
        eggs.add_egg(p); check(eggs.egg_token(p)!=reg && eggs.object_alive(p,first));
        p->obj_n=1; eggs.forget_object(p);
        check(!eggs.egg_token(p) && !eggs.object_alive(p,first) && eggs.get_egg_list()->empty());
        p->~Obj(); p=new(p) Obj(); p->obj_n=OBJ_U6_EGG;
        eggs.add_egg(p); uint64_t fresh=eggs.watch_object(p);
        check(fresh!=first && eggs.egg_token(p)!=reg && eggs.object_alive(p,fresh));
        eggs.unwatch_object(p,first); eggs.unwatch_object(p,second);
        check(eggs.object_alive(p,fresh));
        eggs.clean(true); check(!eggs.object_alive(p,fresh) && !eggs.egg_token(p));
        eggs.add_egg(p); uint64_t after=eggs.watch_object(p);
        check(after!=fresh && eggs.egg_token(p)!=reg);
        eggs.unwatch_object(p,fresh); check(eggs.object_alive(p,after));
        eggs.unwatch_object(p,after); check(!eggs.object_alive(p,after));
        eggs.clean(true); delete p;
        lua_pushboolean(L,ok); lua_pushinteger(L,checks); return 2;
    }
    else if(!strcmp(op,"save-centre-word")) { // plan 109i-42 §96: exercise the production metadata writer in memory
        if(!b->active()) return 0;
        int z=(int)luaL_checkinteger(L,2); // read Lua arguments before changing the model
        int cx=(int)luaL_checkinteger(L,3), cy=(int)luaL_checkinteger(L,4);
        uint8 bytes[0x1C03]; memset(bytes,0xA5,sizeof(bytes));
        NuvieIOBuffer out; if(!out.open(bytes,sizeof(bytes),false)) return 0;
        MapWindow *mw=g->get_map_window();
        bool on=mw->u6_centre_on; uint16 oldx=mw->u6_centre_x, oldy=mw->u6_centre_y;
        int old=b->model().level;
        mw->u6_centre_override(true,(uint16)cx,(uint16)cy);
        b->model().level=z;
        b->write_save_centre(&out);
        b->model().level=old; // restore before any Lua allocation / error path
        mw->u6_centre_override(on,oldx,oldy);
        lua_pushlstring(L,(const char *)bytes,sizeof(bytes));
        lua_pushinteger(L,b->model().level);
        lua_pushinteger(L,g->get_player()->get_actor()->get_z());
        return 3;
    }
    else if(!strcmp(op,"word-terrain-query")) { // §107: explicit live or discarded terrain host
        lua_pushinteger(L,b->selftest_terrain_query(luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4),lua_toboolean(L,5)!=0));
        return 1;
    }
    else if(!strcmp(op,"word-terrain-trial")) { // §106: the production copied-model update, then discard
        lua_pushboolean(L,b->selftest_terrain_trial(luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4)));
        return 1;
    }
    else if(!strcmp(op,"word-terrain-state")) { // §106: read-only state after the real update/load path
        if(!b->active()) return 0;
        const U6TerrainCache::State &t=b->model().terrain;
        lua_newtable(L);
        lua_pushlstring(L,(const char *)t.map.table,sizeof(t.map.table)); lua_setfield(L,-2,"raw");
        lua_pushlstring(L,(const char *)t.tiles,sizeof(t.tiles)); lua_setfield(L,-2,"tiles");
        lua_pushlstring(L,(const char *)t.chunks,sizeof(t.chunks)); lua_setfield(L,-2,"chunks");
        uint32 meta[]={t.map.level,t.map.slots[0],t.map.slots[1],t.map.slots[2],t.map.slots[3],
            t.origin_x,t.origin_y,t.mask,t.offset_x,t.offset_y,t.previous_x,t.previous_y,t.previous_z,
            t.chunks_cursor,t.chunks_open?1u:0u,b->model().terrain_attached?1u:0u,
            uint32(t.map.revision),uint32(t.map.revision>>32)};
        lua_newtable(L);
        for(unsigned i=0;i<sizeof(meta)/sizeof(meta[0]);++i) { lua_pushinteger(L,meta[i]); lua_rawseti(L,-2,i+1); }
        lua_setfield(L,-2,"meta");
        lua_newtable(L);
        for(unsigned i=0;i<16;++i) { lua_pushinteger(L,t.ids[i]); lua_rawseti(L,-2,i+1); }
        lua_setfield(L,-2,"ids");
        lua_newtable(L);
        for(unsigned i=0;i<16;++i) { lua_pushinteger(L,t.ranks[i]); lua_rawseti(L,-2,i+1); }
        lua_setfield(L,-2,"ranks");
        return 1;
    }
    else if(!strcmp(op,"word-projection-flags")) { // §112: current animation remap's native boundary/window flags
        std::string flags;
        for(int i=0;i<256;i++) flags+=(char)g->get_tile_manager()->get_tile(i)->flags2;
        lua_pushlstring(L,flags.data(),flags.size()); return 1;
    }
    else if(!strcmp(op,"word-projection-tile")) { // §112: a readonly scalar query with full word coordinates
        lua_pushinteger(L,b->terrain_projection_tile(luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4)));
        return 1;
    }
    else if(!strcmp(op,"word-projection")) { // §112: production render provider; no logical F-map opening
        uint16 z=luaL_checkinteger(L,2); Map *map=g->get_game_map();
        const uint8 *p=map->u6_word_map(z);
        if(p) lua_pushlstring(L,(const char *)p,256*256); else lua_pushnil(L);
        lua_pushboolean(L,p && p==map->u6_word_map(z));
        lua_pushboolean(L,map->get_map_data(0xF)==NULL);
        return 3;
    }
    else if(!strcmp(op,"word-map")) { // plan 109i-42 §93: the word-layer provider, without changing the live centre
        Map *map=g->get_game_map(); const uint8 *p=map->u6_word_map(0xFFFF);
        if(p) lua_pushlstring(L,(const char *)p,256*256); else lua_pushnil(L);
        lua_pushboolean(L,p && p==map->u6_word_map(0xFFFF));
        bool same=true; for(int z=0;z<=5;z++) same=same && map->u6_word_map(z)==map->get_map_data(z);
        lua_pushboolean(L,same); lua_pushboolean(L,map->u6_word_map(6)==NULL && map->u6_word_map(0xFFFE)==NULL);
        return 4;
    }
    else if(!strcmp(op,"view-level")) { uint8 lv=0; uint16 vx=0,vy=0; g->get_map_window()->get_level(&lv); g->get_map_window()->get_pos(&vx,&vy); lua_pushinteger(L,lv); lua_pushinteger(L,vx); lua_pushinteger(L,vy); return 3; } // plan 109 §512 (test only): the map window's level and corner
    else if(!strcmp(op,"centre-model")) { int cx,cy; b->centre_model(cx,cy); lua_pushinteger(L,cx); lua_pushinteger(L,cy); return 2; } // plan 109i-41a: read only
    else if(!strcmp(op,"centre-set")) { g->get_map_window()->u6_centre_override(true,(uint16)luaL_checkinteger(L,2),(uint16)luaL_checkinteger(L,3)); return 0; } // plan 109i-41a-2: an explicit centre
    else if(!strcmp(op,"centre-clear")) { g->get_map_window()->u6_centre_override(false,0,0); return 0; } // plan 109 §457 (test only): the window's own centre again
    else if(!strcmp(op,"party-mode-cmd")) { lua_pushboolean(L,g->get_event()->party_mode()); return 1; } // plan 109i-41a-2: the '0' command's body
    else if(!strcmp(op,"actor-free")) { lua_pushinteger(L,b->active()?b->model().actor_free_n:-1); return 1; } // plan 109i-40e1
    else if(!strcmp(op,"rest-ambush")) { lua_pushboolean(L,g->get_party()->u6_rest_ambush()); return 1; }   // plan 109i-40e1
    else if(!strcmp(op,"rest-start")) { lua_pushboolean(L,g->get_event()->newAction(REST_MODE)); lua_pushinteger(L,g->get_event()->get_mode()); return 2; } // plan 109i-43: the R command (answers through u6_selftest_answer)
    else if(!strcmp(op,"rest-check")) { std::string e; bool ok=g->get_party()->can_rest(e); lua_pushboolean(L,ok); lua_pushstring(L,e.c_str()); return 2; } // plan 109i-43
    else if(!strcmp(op,"input-poll")) { Event *e=g->get_event(); bool r=false; if(e->get_input()->get_text && g->get_scroll()->has_input()) { e->doAction(); r=true; } lua_pushboolean(L,r); return 1; } // plan 109i-43: Event::handleEvent's input tail without an SDL event
    else if(!strcmp(op,"gargish-word")) { lua_pushinteger(L,g->get_player()->get_gargish_flag()); return 1; } // plan 113e (read only)
    else if(!strcmp(op,"rest-counter")) { if(lua_gettop(L)>=2) g->get_clock()->set_rest_counter((uint8)luaL_checkinteger(L,2)); lua_pushinteger(L,g->get_clock()->get_rest_counter()); return 1; } // plan 109i-43: ds:2C4B
    else if(!strcmp(op,"rest-state")) { lua_pushinteger(L,g->get_event()->get_mode()); lua_pushboolean(L,g->user_paused()); return 2; } // plan 109i-43
    else if(!strcmp(op,"party-add")) { Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); Party *p=g->get_party(); bool ok=a && !p->contains_actor(a) && p->get_party_size()<PARTY_MAX_MEMBERS && p->add_actor(a); if(ok) U6ObjListBridge::get()->status_sync(a); lua_pushboolean(L,ok); return 1; } // plan 109i-42 §42/§45: a member joins (test only), as the conversation's JOIN
    else if(!strcmp(op,"pass")) { g->get_player()->pass(); lua_pushboolean(L,1); return 1; } // plan 109i-42 ds2CC4: the pass command (Player::pass)
    else if(!strcmp(op,"solo")) { g->get_event()->solo_mode((uint32)luaL_checkinteger(L,2)); lua_pushboolean(L,!g->get_player()->in_party_mode()); return 1; } // plan 109i-42 §49: the keyboard's solo mode (Event::solo_mode)
    else if(!strcmp(op,"check-move")) { Actor *a=g->get_player()->get_actor(); uint16 x=(uint16)luaL_checkinteger(L,2), y=(uint16)luaL_checkinteger(L,3); bool ok=a->check_move(x,y,a->get_z(),(ActorMoveFlags)(ACTOR_IGNORE_DANGER|ACTOR_IGNORE_PARTY_MEMBERS)); lua_pushboolean(L,ok); lua_pushinteger(L,g->get_game_type()==NUVIE_GAME_U6?static_cast<U6Actor *>(a)->u6_move_reason:-1); return 2; } // plan 109i-42 §42: the step's passability test (0x25D7F) and its reason
    else if(!strcmp(op,"pool-free")) { lua_pushinteger(L,b->active()?b->model().obj_free_n:-1); lua_pushinteger(L,b->active()?b->model().obj_free:-1); return 2; } // plan 109i-40d2a; plan 112i: the head
    else if(!strcmp(op,"pool-reserve") || !strcmp(op,"pool-release")) // plan 109i-40d2 scene tests: an exhausted pool
    {
        // test only: free records taken off the model's free list (as if in use elsewhere) until K are left, and put
        // back in the same order - the original's allocator only pops that list
        static std::vector<int> held; static unsigned held_gen=0;
        if(!b->active()) { lua_pushinteger(L,-1); return 1; }
        U6ObjList::Mem &mm=b->model();
        if(!strcmp(op,"pool-reserve"))
        {
            int k=luaL_checkinteger(L,2);
            if(!held.empty() && held_gen!=b->generation()) held.clear();
            held_gen=b->generation();
            while(mm.obj_free_n>k && mm.obj_free_n>0) { int r=mm.obj_free; held.push_back(r); mm.obj_free=mm.nxt[r]; mm.obj_free_n--; }
        }
        else if(held_gen==b->generation())
        {
            while(!held.empty()) { int r=held.back(); held.pop_back(); mm.nxt[r]=mm.obj_free; mm.obj_free=r; mm.obj_free_n++; }
        }
        else held.clear();
        lua_pushinteger(L,mm.obj_free_n); return 1;
    }
    else if(!strcmp(op,"inv-page")) { // plan 109 §513 (test only): the grid's page key (1 down / -1 up) on the real widget; moved, row
        InventoryWidget *w=g->get_view_manager()->get_inventory_view()->get_inventory_widget();
        bool moved = luaL_checkinteger(L,2) > 0 ? w->down_arrow() : w->up_arrow();
        w->Display(true);   // (the real drawing after it: display_arrows' own row reset)
        lua_pushboolean(L,moved); lua_pushinteger(L,w->u6_row_offset()); return 2; }
    else if(!strcmp(op,"inv-arrows")) { lua_pushinteger(L,g->get_view_manager()->get_inventory_view()->get_inventory_widget()->selftest_arrows); return 1; } // plan 109 §513 the row (test only): the last display_arrows' arrows (1 top, 2 bottom)
    else if(!strcmp(op,"inv-cursor-slot")) { // plan 109 §513 (test only): the inventory cursor put on doll location n (no erase)
        g->get_view_manager()->get_inventory_view()->moveCursorToSlot((uint8)luaL_checkinteger(L,2)); return 0; }
    else if(!strcmp(op,"u6-slot")) { lua_pushinteger(L,g->get_view_manager()->u6_cache_slot((int)luaL_checkinteger(L,2))); return 1; } // plan 109 §513 C2b-2 (test only): E6E4[k]
    else if(!strcmp(op,"u6-slot-set")) { g->get_view_manager()->u6_cache_set_slot((int)luaL_checkinteger(L,2),(int)luaL_checkinteger(L,3)); return 0; } // plan 109 §513 PB-4b-4b-2 (test only): E6E4[k] = v (the other hand's mark 1)
    else if(!strcmp(op,"u6-cache-unknown")) { g->get_view_manager()->selftest_cache_unknown(); return 0; } // plan 109 §513 PB-4b-4b-2 (test only): E70F / E6E4 marked unknown
    else if(!strcmp(op,"u6-doll-loc")) // plan 109 §513 C2b-2 (test only): the doll location whose cache slot holds record r, or -1
    {
        static const int orig_slot[8] = {0, 1, 4, 2, 5, 3, 6, 7};
        int r=(int)luaL_checkinteger(L,2), loc=-1; ViewManager *vm=g->get_view_manager();
        for(int k=0;k<8 && loc<0;k++) if(vm->u6_cache_slot(orig_slot[k])==r) loc=k;
        lua_pushinteger(L,loc); return 1;
    }
    else if(!strcmp(op,"alt-digits")) // plan 109 §513 C3-1b (test only): Alt held, the keypad digits of str as SDL delivers them (the
    {                                   // GUI, then Event::handleEvent on GUI_PASS), each after the command checkpoint as Event::update
        const char *str=luaL_checkstring(L,2); SDL_Keymod old=SDL_GetModState(); SDL_SetModState((SDL_Keymod)(old|KMOD_LALT));
        for(const char *c=str; *c; c++)
        {
            if(*c<'0' || *c>'9') continue;
            SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.mod=KMOD_LALT;
            ev.key.keysym.sym = *c=='0' ? SDLK_KP_0 : (SDL_Keycode)(SDLK_KP_1 + (*c - '1'));
            ev.key.keysym.scancode = *c=='0' ? SDL_SCANCODE_KP_0 : (SDL_Scancode)(SDL_SCANCODE_KP_1 + (*c - '1'));
            g->get_event()->u6_command_checkpoint();
            if(GUI::get_gui()->HandleEvent(&ev)==GUI_PASS) g->get_event()->handleEvent(&ev);
        }
        SDL_SetModState(old);
        lua_pushinteger(L,(int)g->get_event()->get_mode()); return 1;
    }
    else if(!strcmp(op,"e70f-cells")) { // plan 109 §513 2b (test only, read-only): the 12 E70F cells, comma separated
        ViewManager *vm=g->get_view_manager(); std::string out; char t[16];
        for(int k=0;k<12;k++) { snprintf(t,sizeof(t),k?",%d":"%d",vm->selftest_e70f(k)); out+=t; }
        lua_pushstring(L,out.c_str()); return 1; }
    else if(!strcmp(op,"doll-snap-flag")) { // plan 109 §513 2b (test only, read-only): the inventory doll's saved 0x1DB44 flag (-1: no snapshot)
        InventoryView *iv=g->get_view_manager()->get_inventory_view(); DollWidget *dw=iv?iv->get_doll_widget():NULL;
        lua_pushinteger(L,(dw&&dw->u6_snap_ok)?(dw->u6_snap_flag?1:0):-1); return 1; }
    else if(!strcmp(op,"ptext-set")) { // plan 109 §513 2b combat icon (test only): one cell of 0xB6BE's model (an overlay to see a fill)
        const lua_Integer r=luaL_checkinteger(L,2), c=luaL_checkinteger(L,3);
        if(r>=0 && r<12 && c>=0 && c<18) g->get_view_manager()->u6_ptext.ch[r][c]=(uint8)luaL_checkinteger(L,4);
        return 0; }
    else if(!strcmp(op,"ptext-cells")) // plan 109 §513 C3-1b (test only): 0xB6BE's model - "row col" then 12 rows of 17 hex chars (0: none)
    {
        ViewManager *vm=g->get_view_manager(); std::string out; char t[16];
        snprintf(t,sizeof(t),"%d %d\n",vm->u6_ptext.row,vm->u6_ptext.col); out+=t;
        for(int r=0;r<12;r++) { for(int c=0;c<18;c++) { snprintf(t,sizeof(t),"%02x",vm->u6_ptext.ch[r][c]); out+=t; } out+="\n"; }
        lua_pushstring(L,out.c_str()); return 1;
    }
    else if(!strcmp(op,"u6-cache-set")) { // plan 109 §513 W1 (test only): E6F6 / E6F4 / E6F7 (the displayed weights read them)
        g->get_view_manager()->u6_cache_set((uint8)luaL_checkinteger(L,2),(uint16)luaL_checkinteger(L,3),(uint16)luaL_checkinteger(L,4)); return 0; }
    else if(!strcmp(op,"u6-weights")) { // plan 109 §513 W1 (test only): the E: / I: strings as the panel computes them
        char e[16]="",i[16]=""; Actor *a=g->get_view_manager()->get_inventory_view()->get_inventory_widget()->get_actor();
        g->get_view_manager()->u6_weight_strings(a,e,i,sizeof(e),true); lua_pushstring(L,e); lua_pushstring(L,i); return 2; }
    else if(!strcmp(op,"stats-vals")) { // plan 109 §513 W4 (test only): the stats panel's member and the values it prints
        ActorView *av=g->get_view_manager()->get_actor_view(); Party *pt=g->get_party(); uint8 k=av->get_party_member_num(); Actor *a=pt->get_actor(k);
        char t[200];
        snprintf(t,sizeof(t),"%s|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d",pt->get_actor_name(k),a->get_strength(),a->get_dexterity(),a->get_intelligence(),
                 a->get_magic(),a->get_maxmagic(),a->get_hp(),a->get_maxhp(),a->get_level(),a->get_exp(),a->is_poisoned()?1:0);
        lua_pushstring(L,t); return 1; }
    else if(!strcmp(op,"portrait-state")) { // plan 109 §513 W2 (test only): the Look panel waiting, its overdraw
        PortraitView *pv=g->get_view_manager()->get_portrait_view(); lua_pushboolean(L,pv && pv->get_waiting()); lua_pushboolean(L,pv && pv->u6_overdraw);
        lua_pushinteger(L,pv ? (int)pv->u6_depth() : 0); lua_pushboolean(L,pv && pv->u6_party_over_shown());
        ViewManager *pvm=g->get_view_manager(); View *ov=pv ? pv->u6_over_view : NULL;
        lua_pushinteger(L,!ov ? 0 : ov==(View *)pvm->get_party_view() ? 1 : ov==(View *)pvm->get_actor_view() ? 2 : 3); return 5; } // (2a': the overlay's view) // (W6-1b-1b-i: the wait depth, the party list over)
    else if(!strcmp(op,"u6-window")) { lua_pushinteger(L,g->get_view_manager()->u6_window); return 1; } // plan 109 §513 C3-1b (test only): ds:04DF
    else if(!strcmp(op,"panel-pixels")) // plan 109 §513 C3-2 (test only): the current view repainted (Display(true)), then the panel's
    {                                     // raw pixels x 176..319, y 8..95 (R), the palette (P), tiles 0x19B and the inventory icon's (T), the icon tile (I)
        // (C3-1b: the height read first - 96 for the window 0xB6BE's 12 rows; the stats view's draw leaves a value on this stack)
        const int ph=lua_type(L,2)==LUA_TNUMBER ? (int)lua_tointeger(L,2) : 88;
        ViewManager *vm=g->get_view_manager(); View *cv=vm->get_current_view(); if(!cv) return 0;
        cv->Display(!lua_toboolean(L,3)); // (4b-3o2: [3] true - as a normal frame draws it)
        Screen *scr=g->get_screen(); TileManager *tm=g->get_tile_manager(); std::string out; char t[48];
        snprintf(t,sizeof(t),"R 176 8 144 %d ",ph); out+=t; for(int py=8;py<8+ph;py++) for(int px=176;px<320;px++) { snprintf(t,sizeof(t),"%x,",(unsigned)scr->selftest_raw(px,py)); out+=t; } out+="\n";
        out+="P "; for(int i=0;i<256;i++) { snprintf(t,sizeof(t),"%x,",(unsigned)scr->selftest_colour((uint8)i)); out+=t; } out+="\n";
        InventoryWidget *w=vm->get_inventory_view()->get_inventory_widget(); Actor *a=w ? w->get_actor() : NULL;
        int icon=a ? (int)a->get_downward_facing_tile_num() : -1;
        int tl[2]={0x19B,icon};
        for(int k=0;k<2;k++) { if(tl[k]<0) continue; const Tile *tile=tm->get_tile(tl[k]); snprintf(t,sizeof(t),"T %d ",tl[k]); out+=t; for(int i=0;i<256;i++) { snprintf(t,sizeof(t),"%x,",(unsigned)tile->data[i]); out+=t; } out+="\n"; }
        snprintf(t,sizeof(t),"I %d\n",icon); out+=t;
        lua_pushstring(L,out.c_str()); return 1;
    }
    else if(!strcmp(op,"doll-press")) // plan 109 §513 C2b-2 (test only): a left press on the inventory doll's slot k
    {
        DollWidget *dw=g->get_view_manager()->get_inventory_view()->get_doll_widget(); if(!dw) return 0;
        lua_pushinteger(L, dw->selftest_press((uint8)luaL_checkinteger(L,2))); return 1;
    }
    else if(!strcmp(op,"u6-two-hand")) // plan 109 §513 C2a-3c-2 (test only): [v] E6F9[04B3] = v; the flag 0x16125 reads
    {
        ViewManager *vm=g->get_view_manager();
        if(lua_gettop(L) >= 2) vm->selftest_set_two_hand_flag((uint8)luaL_checkinteger(L,2));
        lua_pushboolean(L, vm->u6_two_hand_flag()); return 1;
    }
    else if(!strcmp(op,"doll-pixels")) // plan 109 §513 (test only): the inventory's doll drawn (DollWidget::Display) over slots filled
    {                                  // with palette index fill, then per location its object, the trace and the 16 x 16 pixels
        uint8 fillc=(uint8)luaL_checkinteger(L,2); DollWidget *dw=g->get_view_manager()->get_inventory_view()->get_doll_widget(); if(!dw) return 0;
        Screen *scr=g->get_screen(); TileManager *tm=g->get_tile_manager(); ObjManager *om=g->get_obj_manager(); std::string out; char t[64];
        Actor *a=g->get_view_manager()->get_inventory_view()->get_inventory_widget()->get_actor(); if(!a) return 0;
        for(int k=0;k<8;k++) { uint16 x,y; dw->selftest_slot_xy((uint8)k,x,y); scr->fill(fillc,x,y,16,16); }
        dw->Display(true);
        std::set<int> tiles;
        for(int k=0;k<8;k++)
        {
            uint16 x,y; dw->selftest_slot_xy((uint8)k,x,y); Obj *o=a->inventory_get_readied_object((uint8)k);
            int tn=o ? (int)(om->get_obj_tile_num(o->obj_n)+o->frame_n) : -1; if(tn>=0) tiles.insert(tn);
            snprintf(t,sizeof(t),"D %d %x %d %u %u %d %d ",k,o?o->obj_n:0xFFFF,o?o->frame_n:0,o?(unsigned)o->qty:0u,o?(unsigned)o->quality:0u,tn,(o && dw->u6_trace_at((uint8)k)==o)?1:0); out+=t;
            for(int py=0;py<16;py++) for(int px=0;px<16;px++) { snprintf(t,sizeof(t),"%x,",(unsigned)scr->selftest_raw(x+px,y+py)); out+=t; }
            out+="\n";
        }
        out+="P "; for(int i=0;i<256;i++) { snprintf(t,sizeof(t),"%x,",(unsigned)scr->selftest_colour((uint8)i)); out+=t; } out+="\n";
        tiles.insert(410); tiles.insert(411); tiles.insert(389);
        for(std::set<int>::iterator it=tiles.begin();it!=tiles.end();++it) { const Tile *tl=tm->get_tile(*it); snprintf(t,sizeof(t),"T %d ",*it); out+=t; for(int i=0;i<256;i++) { snprintf(t,sizeof(t),"%x,",(unsigned)tl->data[i]); out+=t; } out+="\n"; }
        lua_pushstring(L,out.c_str()); return 1;
    }
    else if(!strcmp(op,"cell-pixels")) // plan 109 §513 (test only): a grid drawn by the real widget over a known background (the
    {                                     // cells' area filled with palette index fill first), then per cell its object (type, frame,
        // qty, quality, tile) and the surface's 16 x 16 raw pixels; the palette's surface colours; the tiles drawn, 410 / 411.
        // which "inv": the actor target's InventoryWidget (the original's grid; nuvie's container gumps have no original)
        const char *which=luaL_checkstring(L,2); uint8 fillc=(uint8)luaL_checkinteger(L,4); ViewManager *vm=g->get_view_manager();
        Screen *scr=g->get_screen(); TileManager *tm=g->get_tile_manager(); ObjManager *om=g->get_obj_manager(); std::string out; char t[48];
        std::vector<Obj *> objs; std::vector<std::pair<uint16,uint16> > xy;
        if(!strcmp(which,"inv"))
        {
            Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,3)); if(!a) return 0;
            vm->set_inventory_mode(); InventoryWidget *w=vm->get_inventory_view()->get_inventory_widget();
            if(w->get_actor()!=a || w->get_container()) w->set_actor(a); // (plan 109 §513 C3: kept otherwise - its cursor traces)
            w->selftest_set_row(0);
            for(int k=0;k<12;k++) { uint16 x,y; w->selftest_cell_xy(k,x,y); scr->fill(fillc,x,y,16,16); }
            w->Display(true);
            for(int k=0;k<12;k++) { uint16 x,y; w->selftest_cell_xy(k,x,y); xy.push_back(std::make_pair(x,y)); objs.push_back(w->selftest_grid_obj(k)); }
        }
        else
            return 0;
        for(size_t k=0;k<objs.size();k++)
        {
            Obj *o=objs[k]; uint16 x=xy[k].first, y=xy[k].second;
            snprintf(t,sizeof(t),"C %d %x %d %u %u %d ",(int)k,o?o->obj_n:0xFFFF,o?o->frame_n:0,o?(unsigned)o->qty:0u,o?(unsigned)o->quality:0u,o?(int)(om->get_obj_tile_num(o)+o->frame_n):-1); out+=t;
            for(int py=0;py<16;py++) for(int px=0;px<16;px++) { snprintf(t,sizeof(t),"%x,",(unsigned)scr->selftest_raw(x+px,y+py)); out+=t; }
            out+="\n";
        }
        out+="P "; for(int i=0;i<256;i++) { snprintf(t,sizeof(t),"%x,",(unsigned)scr->selftest_colour((uint8)i)); out+=t; } out+="\n";
        std::set<int> done;
        for(size_t k=0;k<objs.size();k++)
        {
            Obj *o=objs[k]; if(!o) continue; int tn=om->get_obj_tile_num(o)+o->frame_n; if(!done.insert(tn).second) continue; const Tile *tl=tm->get_tile(tn);
            snprintf(t,sizeof(t),"T %d ",tn); out+=t; for(int i=0;i<256;i++) { snprintf(t,sizeof(t),"%x,",(unsigned)tl->data[i]); out+=t; } out+="\n";
        }
        for(int tn=410;tn<=411;tn++) { const Tile *tl=tm->get_tile(tn); snprintf(t,sizeof(t),"T %d ",tn); out+=t; for(int i=0;i<256;i++) { snprintf(t,sizeof(t),"%x,",(unsigned)tl->data[i]); out+=t; } out+="\n"; }
        lua_pushstring(L,out.c_str()); return 1;
    }
    else if(!strcmp(op,"qty-draws")) // plan 109i-42 §205: the counts the real grid passes to display_qty_string (actor grid, or a gump container)
    {
        std::vector<uint16> drawn; const char *which=luaL_checkstring(L,2); ViewManager *vm=g->get_view_manager(); std::string cells; char t[32];
        if(!strcmp(which,"inv"))
        {
            Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,3)); if(!a) return 0;
            vm->set_inventory_mode(); InventoryWidget *w=vm->get_inventory_view()->get_inventory_widget();
            w->set_actor(a); w->selftest_set_row(0); w->selftest_qty_sink=&drawn; w->Display(true); w->selftest_qty_sink=NULL;
            for(int k=0;k<12;k++) { Obj *o=w->selftest_grid_obj(k); if(o) { snprintf(t,sizeof(t),"%x:%d:%u;",o->obj_n,o->frame_n,(unsigned)o->qty); cells+=t; } }
        }
        else
        {
            Obj *c=nscript_get_obj_from_args(L,3); if(!c) return 0;
            vm->open_container_view(c); ContainerViewGump *v=vm->selftest_container_view(c);
            ContainerWidgetGump *w=v ? v->selftest_widget() : NULL; if(!w) return 0;
            w->selftest_set_row(0); w->selftest_qty_sink=&drawn; w->Display(true); w->selftest_qty_sink=NULL;
            for(int k=0;k<12;k++) { Obj *o=w->selftest_grid_obj(k); if(o) { snprintf(t,sizeof(t),"%x:%d:%u;",o->obj_n,o->frame_n,(unsigned)o->qty); cells+=t; } }
        }
        std::string s; for(size_t k=0;k<drawn.size();k++) { snprintf(t,sizeof(t),"%s%u",k ? "," : "",(unsigned)drawn[k]); s+=t; }
        lua_pushstring(L,s.c_str()); lua_pushstring(L,cells.c_str()); return 2;
    }
    else if(!strcmp(op,"converse-del") || !strcmp(op,"converse-count")) // plan 109i-42 §205: the real DELETE opcode / OBJCOUNT expression (npc, word, qual, quant)
    {
        struct ConvOp : public U6ConverseInterpret { ConvOp(Converse *c) : U6ConverseInterpret(c) { }
            bool run(stack<converse_typed_value> &s) { return op(s); } bool ev(stack<converse_typed_value> &s) { return evop(s); }
            converse_value top(stack<converse_typed_value> &s) { return pop_arg(s); } };
        ConvOp interp(g->get_converse()); stack<converse_typed_value> s; converse_typed_value v; v.type=0;
        if(!strcmp(op,"converse-del"))
        {
            v.val=(converse_value)luaL_checknumber(L,5); s.push(v); v.val=(converse_value)luaL_checknumber(L,4); s.push(v);
            v.val=(converse_value)luaL_checknumber(L,3); s.push(v); v.val=(converse_value)luaL_checknumber(L,2); s.push(v);
            v.val=U6OP_DELETE; s.push(v); interp.run(s); return 0;
        }
        v.val=(converse_value)luaL_checknumber(L,2); s.push(v); v.val=(converse_value)luaL_checknumber(L,3); s.push(v);
        v.val=U6OP_OBJCOUNT; s.push(v); interp.ev(s); lua_pushnumber(L,(lua_Number)interp.top(s)); return 1;
    }
    else if(!strcmp(op,"converse-new")) // plan 109i-42 §205: the real NEW opcode (ConverseInterpret::op) with npc, word, qual, quant
    {
        struct NewOp : public U6ConverseInterpret { NewOp(Converse *c) : U6ConverseInterpret(c) { } bool run(stack<converse_typed_value> &s) { return op(s); } };
        stack<converse_typed_value> s; converse_typed_value v; v.type=0;
        v.val=(converse_value)luaL_checknumber(L,5); s.push(v); v.val=(converse_value)luaL_checknumber(L,4); s.push(v);
        v.val=(converse_value)luaL_checknumber(L,3); s.push(v); v.val=(converse_value)luaL_checknumber(L,2); s.push(v);
        v.val=U6OP_NEW; s.push(v);
        NewOp interp(g->get_converse()); interp.run(s); return 0;
    }
    else if(!strcmp(op,"converse-join") || !strcmp(op,"converse-leave")) // plan 109i-42 §210: the real JOIN / LEAVE expression (npc) -> its value
    {
        struct PartyOp : public U6ConverseInterpret { PartyOp(Converse *c) : U6ConverseInterpret(c) { }
            bool ev(stack<converse_typed_value> &s) { return evop(s); } converse_value top(stack<converse_typed_value> &s) { return pop_arg(s); } };
        PartyOp interp(g->get_converse()); stack<converse_typed_value> s; converse_typed_value v; v.type=0;
        v.val=(converse_value)luaL_checknumber(L,2); s.push(v);
        v.val=!strcmp(op,"converse-join") ? U6OP_JOIN : U6OP_LEAVE; s.push(v);
        interp.ev(s); lua_pushnumber(L,(lua_Number)interp.top(s)); return 1;
    }
    else if(!strcmp(op,"use-key")) { // plan 109i-42 §216: Use, then the digit key k as SDL delivers it (ActionSoloMode's INPUT_MODE branch) -> the mode after
        Event *e=g->get_event(); int k=luaL_checkinteger(L,2);
        if(e->get_mode()!=MOVE_MODE || k<1 || k>9) return luaL_error(L,"use-key needs MOVE_MODE and a digit 1-9");
        e->newAction(USE_MODE);
        if(e->get_mode()==INPUT_MODE) {
            SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.mod=KMOD_NONE;
            ev.key.keysym.sym=(SDL_Keycode)(SDLK_0+k); ev.key.keysym.scancode=(SDL_Scancode)(SDL_SCANCODE_1+k-1);
            if(GUI::get_gui()->HandleEvent(&ev)==GUI_PASS) e->handleEvent(&ev);
        }
        lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"talk-key") || !strcmp(op,"look-key")) { // plan 109 §430 / §431 (test only): Talk / Look, then the digit key k as SDL delivers it (as use-key) -> the mode after, converse running
        Event *e=g->get_event(); int k=luaL_checkinteger(L,2);
        if(e->get_mode()!=MOVE_MODE || k<1 || k>9) return luaL_error(L,"talk-key / look-key needs MOVE_MODE and a digit 1-9");
        e->newAction(!strcmp(op,"look-key") ? LOOK_MODE : TALK_MODE);
        if(e->get_mode()==INPUT_MODE) {
            SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.mod=KMOD_NONE;
            ev.key.keysym.sym=(SDL_Keycode)(SDLK_0+k); ev.key.keysym.scancode=(SDL_Scancode)(SDL_SCANCODE_1+k-1);
            if(GUI::get_gui()->HandleEvent(&ev)==GUI_PASS) e->handleEvent(&ev);
        }
        lua_pushinteger(L,(int)e->get_mode()); lua_pushboolean(L,g->get_converse()->running()); return 2; }
    else if(!strcmp(op,"use-at")) { // plan 109i-42 §213: Use with the map square x, y, z picked (the cursor on it, B6A3/B6A5, Event::select_target - a direction in U6) -> the mode after
        Event *e=g->get_event(); int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3), z=luaL_checkinteger(L,4);
        if(e->get_mode()!=MOVE_MODE) return luaL_error(L,"use-at needs MOVE_MODE");
        if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6SCROLL-MARK use-at begin %d,%d,%d paused %d\n", x, y, z, (int)g->user_paused()); // plan 109 §428 (test only)
        const bool na = e->newAction(USE_MODE);
        if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6SCROLL-MARK use-at newAction %d mode %d\n", (int)na, (int)e->get_mode());
        if(e->get_mode()==INPUT_MODE) { MapWindow *mw=g->get_map_window(); MapCoord c=mw->get_cursorCoord(); mw->moveCursorRelative((sint16)(x-c.x),(sint16)(y-c.y));
            e->u6_note_cursor_square((uint16)x,(uint16)y,(uint8)z);
            const bool st = e->select_target((uint16)x,(uint16)y,(uint8)z);
            if(getenv("U6_SCROLL_TRACE")) { MapCoord c2=g->get_map_window()->get_cursorCoord(); fprintf(stderr, "U6SCROLL-MARK select_target %d mode %d cursor %d,%d\n", (int)st, (int)e->get_mode(), c2.x, c2.y); } }
        lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"pump-until-unpaused")) { // plan 109 §429 (test only): frames (update_once, as the fade / sleep probes) until the user pause ends - the frames / ms used, or false
        const uint32 start=SDL_GetTicks(); int frames=0; U6ObjListBridge *pb=U6ObjListBridge::get();
        while(g->user_paused())
        {
            if(SDL_GetTicks()-start>10000 || pb->effects_frame_refused()) { lua_pushboolean(L,0); lua_pushinteger(L,frames); return 2; }
            g->update_once(false); g->update_once_display(); frames++;
        }
        g->get_effect_manager()->update_effects();
        if(pb->effects_frame_refused()) { lua_pushboolean(L,0); lua_pushinteger(L,frames); return 2; } // (codex: a refusal on the last frame)
        lua_pushinteger(L,frames); lua_pushinteger(L,(int)(SDL_GetTicks()-start)); lua_pushinteger(L,(int)g->get_event()->get_mode()); return 3; }
    else if(!strcmp(op,"chain-reach")) { // plan 109 §449 (test only): 0x1AB25 from a square's position word - does the
        // next walk reach a map record on that square (a split slime there would find its predecessor)?
        int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3), z=luaL_checkinteger(L,4);
        U6ObjListBridge *br=U6ObjListBridge::get(); if(!br->active()) return 0;
        U6ObjList::Mem &mm=br->model();
        int w=(x | ((y & 0x3F) << 10)) & 0xFFFF; if(w & 0x8000) w -= 0x10000;
        int i=w, n=0, hit=-1;
        while(i>=0 && i<U6ObjList::N && n<U6ObjList::N) { if(!(mm.flags[i]&0x18) && mm.X(i)==x && mm.Y(i)==y && mm.Z(i)==z) { hit=i; break; } i=mm.nxt[i]; n++; }
        lua_pushinteger(L,w); lua_pushinteger(L,hit); lua_pushinteger(L,n); return 3; }
    else if(!strcmp(op,"actor-drawn")) { // plan 109 §447 (test only): Actor::is_visible (drawn; Lua's .visible is "not invisible")
        Actor *ac=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); lua_pushboolean(L, ac && ac->is_visible()); return 1; }
    else if(!strcmp(op,"f4c-a-word")) { // plan 109 §439 (test only): a representation-A member's record word (f4c_a_word_write) -> its result
        Actor *ac=nscript_get_actor_from_args(L,2); int w=luaL_checkinteger(L,3);
        lua_pushinteger(L, ac ? U6ObjListBridge::get()->f4c_a_word_write(ac, w) : -2); return 1; }
    else if(!strcmp(op,"get-at") || !strcmp(op,"talk-at")) { // plan 109 §430 (test only): Get / Talk with the map square picked, as look-at
        Event *e=g->get_event(); int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3), z=luaL_checkinteger(L,4);
        const bool talk=!strcmp(op,"talk-at");
        if(e->get_mode()!=MOVE_MODE) return luaL_error(L,"%s needs MOVE_MODE",op);
        if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6SCROLL-MARK %s begin %d,%d,%d paused %d\n", op, x, y, z, (int)g->user_paused());
        const bool na = e->newAction(talk ? TALK_MODE : GET_MODE);
        if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6SCROLL-MARK %s newAction %d mode %d\n", op, (int)na, (int)e->get_mode());
        if(e->get_mode()==INPUT_MODE) { MapWindow *mw=g->get_map_window(); MapCoord c=mw->get_cursorCoord(); mw->moveCursorRelative((sint16)(x-c.x),(sint16)(y-c.y));
            e->u6_note_cursor_square((uint16)x,(uint16)y,(uint8)z);
            const bool st = e->select_target((uint16)x,(uint16)y,(uint8)z);
            if(getenv("U6_SCROLL_TRACE")) { MapCoord c2=g->get_map_window()->get_cursorCoord(); fprintf(stderr, "U6SCROLL-MARK select_target %d mode %d cursor %d,%d\n", (int)st, (int)e->get_mode(), c2.x, c2.y); } }
        lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"look-at")) { // plan 109i-42 §212: Look with the map square x, y, z picked (B6A3/B6A5 = its top-left pixel, Event::select_target) -> the mode after
        Event *e=g->get_event(); int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3), z=luaL_checkinteger(L,4);
        if(e->get_mode()!=MOVE_MODE) return luaL_error(L,"look-at needs MOVE_MODE");
        if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6SCROLL-MARK look-at begin %d,%d,%d paused %d\n", x, y, z, (int)g->user_paused()); // plan 109 §428 (test only)
        const bool na = e->newAction(LOOK_MODE);
        if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6SCROLL-MARK look-at newAction %d mode %d\n", (int)na, (int)e->get_mode());
        if(e->get_mode()==INPUT_MODE) { MapWindow *mw=g->get_map_window(); MapCoord c=mw->get_cursorCoord(); mw->moveCursorRelative((sint16)(x-c.x),(sint16)(y-c.y)); // the cursor on the square, as the keys move it
            e->u6_note_cursor_square((uint16)x,(uint16)y,(uint8)z);
            const bool st = e->select_target((uint16)x,(uint16)y,(uint8)z);
            if(getenv("U6_SCROLL_TRACE")) { MapCoord c2=g->get_map_window()->get_cursorCoord(); fprintf(stderr, "U6SCROLL-MARK select_target %d mode %d cursor %d,%d\n", (int)st, (int)e->get_mode(), c2.x, c2.y); } }
        lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"cursor-square")) { g->get_event()->u6_note_cursor_square((uint16)luaL_checkinteger(L,2),(uint16)luaL_checkinteger(L,3),(uint8)luaL_checkinteger(L,4)); return 0; } // plan 109i-42 §211: B6A3/B6A5 as a keyboard target on that square (Event::u6_note_cursor_square)
    else if(!strcmp(op,"target-actor")) { // plan 109 §513 R2b-2c-5 M1 (test only): an inventory Move's "To " answered by an actor pick (the original's
        // click: 0x8E with B6B3 = that actor) - Event::select_actor; only at the To read (not the quantity's text input)
        Event *e=g->get_event(); Actor *ac=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2));
        bool ok = ac && e->get_mode()==INPUT_MODE && e->u6_inv_at_to(); if(ok) e->select_actor(ac); lua_pushboolean(L,ok); return 1; }
    else if(!strcmp(op,"use-actor")) { // plan 109i-42 §211: the Use command with the actor's square picked (Event::select_actor -> use(MapCoord)) -> the mode after
        Actor *ac=nscript_get_actor_from_args(L,2); Event *e=g->get_event();
        if(!ac || e->get_mode()!=MOVE_MODE) return luaL_error(L,"use-actor needs an actor in MOVE_MODE");
        e->newAction(USE_MODE); if(e->get_mode()==INPUT_MODE) e->select_actor(ac);
        lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"use-on")) { // plan 109i-42 §218: Use the object, then the actor at its target prompt (Event::select_obj -> select_actor) -> the mode after
        Obj *o=nscript_get_obj_from_args(L,2); Actor *ac=nscript_get_actor_from_args(L,3); Event *e=g->get_event();
        if(!o || !ac || e->get_mode()!=MOVE_MODE) return luaL_error(L,"use-on needs an object and an actor in MOVE_MODE");
        e->newAction(USE_MODE); if(e->get_mode()==INPUT_MODE) e->select_obj(o,NULL); if(e->get_mode()==INPUT_MODE) e->select_actor(ac);
        lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"multiuse")) { // plan 109i-42 §219p (test only): Event::multiuse(x, y) as the map's double click -> the mode after
        Event *e=g->get_event(); if(e->get_mode()!=MOVE_MODE) return luaL_error(L,"multiuse needs MOVE_MODE");
        e->multiuse((uint16)luaL_checkinteger(L,2),(uint16)luaL_checkinteger(L,3)); lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"key-tab")) { // plan 109i-42 §219y (test only): a TAB key as SDL delivers it (GUI::HandleEvent, then Event::handleEvent on GUI_PASS) -> the mode, select_from_inventory
        SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.mod=KMOD_NONE; ev.key.keysym.sym=SDLK_TAB; ev.key.keysym.scancode=SDL_SCANCODE_TAB;
        if(GUI::get_gui()->HandleEvent(&ev)==GUI_PASS) g->get_event()->handleEvent(&ev);
        lua_pushinteger(L,(int)g->get_event()->get_mode()); lua_pushboolean(L,g->get_event()->get_input()->select_from_inventory); return 2; }
    else if(!strcmp(op,"key-sym")) { // plan 109i-42 §220a (test only): a key as SDL delivers it (GUI::HandleEvent, then Event::handleEvent on GUI_PASS) -> the mode
        static const struct { const char *n; SDL_Keycode sym; SDL_Scancode sc; } keys[] = {
            { "tab", SDLK_TAB, SDL_SCANCODE_TAB }, { "return", SDLK_RETURN, SDL_SCANCODE_RETURN }, { "space", SDLK_SPACE, SDL_SCANCODE_SPACE },
            { "escape", SDLK_ESCAPE, SDL_SCANCODE_ESCAPE }, { "backspace", SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE }, { "right", SDLK_RIGHT, SDL_SCANCODE_RIGHT }, { "left", SDLK_LEFT, SDL_SCANCODE_LEFT },
            { "up", SDLK_UP, SDL_SCANCODE_UP }, { "down", SDLK_DOWN, SDL_SCANCODE_DOWN }, { "b", SDLK_b, SDL_SCANCODE_B },
            { "l", SDLK_l, SDL_SCANCODE_L }, { "t", SDLK_t, SDL_SCANCODE_T }, { "d", SDLK_d, SDL_SCANCODE_D }, { "c", SDLK_c, SDL_SCANCODE_C }, { "1", SDLK_1, SDL_SCANCODE_1 },
            { "g", SDLK_g, SDL_SCANCODE_G }, { "m", SDLK_m, SDL_SCANCODE_M }, { "u", SDLK_u, SDL_SCANCODE_U },
            { "f2", SDLK_F2, SDL_SCANCODE_F2 }, { "f1", SDLK_F1, SDL_SCANCODE_F1 }, { "f4", SDLK_F4, SDL_SCANCODE_F4 },
            { "kp*", SDLK_KP_MULTIPLY, SDL_SCANCODE_KP_MULTIPLY }, { "kp+", SDLK_KP_PLUS, SDL_SCANCODE_KP_PLUS },
            { "minus", SDLK_MINUS, SDL_SCANCODE_MINUS }, { "a", SDLK_a, SDL_SCANCODE_A },
            { "kp7", SDLK_KP_7, SDL_SCANCODE_KP_7 }, { "kp9", SDLK_KP_9, SDL_SCANCODE_KP_9 }, { "kp1", SDLK_KP_1, SDL_SCANCODE_KP_1 },
            { "kp3", SDLK_KP_3, SDL_SCANCODE_KP_3 }, { "0", SDLK_0, SDL_SCANCODE_0 },
            { "home", SDLK_HOME, SDL_SCANCODE_HOME }, { "pagedown", SDLK_PAGEDOWN, SDL_SCANCODE_PAGEDOWN } }; // plan 109 S14a: a; S14c: the keypad diagonals; S14d: 0 // §220c: l t d c 1; §220e: g m u; §249: f2; §255: f1 f4 kp* kp+ minus // §513 PB-4b-5c-3a: home pagedown
        const char *n=luaL_checkstring(L,2); size_t i=0;
        for(; i<sizeof(keys)/sizeof(keys[0]) && strcmp(n,keys[i].n); i++) ;
        if(i==sizeof(keys)/sizeof(keys[0])) return luaL_error(L,"key-sym: unknown key");
        SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.mod=KMOD_NONE; ev.key.keysym.sym=keys[i].sym; ev.key.keysym.scancode=keys[i].sc;
        g->get_event()->u6_command_checkpoint(); // plan 109 §513 2b-1: as Event::update before it dispatches an event
        if(GUI::get_gui()->HandleEvent(&ev)==GUI_PASS) g->get_event()->handleEvent(&ev);
        lua_pushinteger(L,(int)g->get_event()->get_mode()); return 1; }
    else if(!strcmp(op,"inv-cursor-cell")) { // plan 109 §513 2b-2 (test only): the inventory cursor put on grid cell (x, y), no erase
        InventoryView *iv=g->get_view_manager()->get_inventory_view(); iv->moveCursorToInventory((uint8)luaL_checkinteger(L,2),(uint8)luaL_checkinteger(L,3));
        iv->selftest_update_cursor(); return 0; } // (get_objAtCursor hit-tests the pixels)
    else if(!strcmp(op,"inv-mouse-down")) { InventoryWidget *w=g->get_view_manager()->get_inventory_view()->get_inventory_widget(); w->selftest_mouse_down_arrow(); lua_pushinteger(L,w->u6_row_offset()); return 1; } // plan 109 §513 C1a (test only): a click on the down arrow -> the row
    else if(!strcmp(op,"obj-record")) { Obj **o=(Obj **)luaL_checkudata(L,2,"nuvie.Obj"); lua_pushinteger(L,b->obj_record(*o)); return 1; } // plan 109 §513 C2a-3b (test only, read-only)
    else if(!strcmp(op,"actor-free-n")) { if(!lua_isnoneornil(L,2)) b->selftest_set_actor_free_n((int)luaL_checkinteger(L,2)); lua_pushinteger(L,b->selftest_actor_free_n()); return 1; } // plan 109 §513 C2a-3a (test only): ds:E6E2 in the model
    else if(!strcmp(op,"u6-slot0")) { lua_pushinteger(L,g->get_view_manager()->u6_cache_slot(0)); return 1; } // plan 109 §513 C2a-2 (test only, read-only): E6E4
    else if(!strcmp(op,"u6-slots")) { ViewManager *vm=g->get_view_manager(); lua_pushinteger(L,vm->u6_cache_slot(2)); lua_pushinteger(L,vm->u6_cache_slot(5)); return 2; } // plan 109 §513 C2a (test only, read-only): E6E8 / E6EE
    else if(!strcmp(op,"u6-load")) { ViewManager *vm=g->get_view_manager(); lua_pushinteger(L,vm->u6_cache_e6f4()); lua_pushinteger(L,vm->u6_cache_e6f7()); return 2; } // plan 109 §513 C1b (test only, read-only)
    else if(!strcmp(op,"u6-e6f6")) { lua_pushinteger(L,g->get_view_manager()->u6_cache_e6f6()); return 1; } // plan 109 §513 C1a (test only, read-only)
    else if(!strcmp(op,"inv-mouse-top")) { g->get_view_manager()->get_inventory_view()->get_inventory_widget()->selftest_mouse_top(); return 0; } // plan 109 §513 (test only)
    else if(!strcmp(op,"inv-mouse-cell")) { // plan 109 §513 2b-2 (test only): a left click on grid cell k of the real widget
        InventoryWidget *w=g->get_view_manager()->get_inventory_view()->get_inventory_widget(); int k=(int)luaL_checkinteger(L,2);
        SDL_Rect area=w->GetRect(); int x=area.x+8+16*(k%4)+8, y=area.y+16+16*(k/4)+8;
        w->MouseDown(x,y,1); w->MouseUp(x,y,1); w->MouseDelayed(x,y,1); return 0; }
    else if(!strcmp(op,"inv-state")) { // plan 109 §513 2b-2 (test only): the shown member slot, the row, the container shown (its record or -1)
        InventoryView *iv=g->get_view_manager()->get_inventory_view(); InventoryWidget *w=iv->get_inventory_widget();
        lua_pushinteger(L,iv->get_party_member_num()); lua_pushinteger(L,w->u6_row_offset()); lua_pushinteger(L,w->get_container() ? b->obj_record(w->get_container()) : -1);
        lua_pushboolean(L,g->get_view_manager()->get_current_view()==(View *)iv); lua_pushinteger(L,w->get_container() ? (int)w->get_container()->obj_n : -1); return 5; }
    else if(!strcmp(op,"spell-over")) { // plan 109 §513 W6-1a-2b-4c (test only, read-only): the page drawn over a switched panel - the flag, its 12 rows ('.' empty, '>' 0x1A)
        ViewManager *vm=g->get_view_manager(); std::string rows;
        if(lua_toboolean(L,2)) { vm->u6_spell_page_over(vm->get_spell_view()); vm->u6_spell_cells=(uint32)luaL_optinteger(L,3,0); vm->u6_spell_under_1df45=lua_toboolean(L,4); } // (plan 137: draw it now, these squares put back, 0x1DF45 over it)
        std::string english; for(int r=0;r<12;r++) for(int c=0;c<18;c++) { char b[3]; snprintf(b,sizeof(b),"%02x",vm->lang_ch[r][c]); english+=b; }
        for(int r=0;r<12;r++) { if(r) rows+="|"; for(int c=0;c<18;c++) { uint8 ch=vm->u6_spell_text.ch[r][c]; rows+=(ch==0?'.':(ch==0x1A?'>':(ch==' '?'_':(char)ch))); } }
        lua_pushboolean(L,vm->u6_spell_over); lua_pushstring(L,rows.c_str()); lua_pushstring(L,english.c_str()); return 3; }
    else if(!strcmp(op,"inv-placed")) { lua_pushboolean(L,g->get_view_manager()->get_inventory_view()->u6_placed()); return 1; } // (W6-1a-2b-4a, test only, read-only)
    else if(!strcmp(op,"spell-overdraw")) { lua_pushinteger(L,g->get_view_manager()->get_spell_view()->u6_overdraw); return 1; } // plan 109 §513 W6-1a-2b-4a (test only, read-only): 0 / 1 whole / 2 residue
    else if(!strcmp(op,"actor-cursor")) { ActorView *av=g->get_view_manager()->get_actor_view(); lua_pushboolean(L,av->get_show_cursor()); lua_pushinteger(L,av->u6_cursor_button()); return 2; } // plan 109 §513 W6-1a-2b-3b-2 (test only, read-only): the stats cursor shown, its button
    else if(!strcmp(op,"inv-cursor-button")) { // plan 109 §513 W6-1a-2b-3b-1 (test only): the inventory cursor put on command icon n (0..4), no erase
        InventoryView *iv=g->get_view_manager()->get_inventory_view(); iv->moveCursorToButton((uint8)luaL_checkinteger(L,2)); iv->selftest_update_cursor(); return 0; }
    else if(!strcmp(op,"inv-cursor-top")) { // plan 109 §513 2b-2 (test only): the inventory cursor put on the top icon, no erase
        InventoryView *iv=g->get_view_manager()->get_inventory_view(); iv->moveCursorToTop(); iv->selftest_update_cursor(); return 0; }
    else if(!strcmp(op,"use-cell")) { // plan 109 §513 2b-3 (test only): the Use command, then grid cell k chosen by the keyboard -> the mode after
        Event *ev=g->get_event(); InventoryView *iv=g->get_view_manager()->get_inventory_view(); int k=(int)luaL_checkinteger(L,2);
        if(ev->get_mode()==MOVE_MODE) ev->newAction(USE_MODE);
        if(ev->get_mode()!=INPUT_MODE) return luaL_error(L,"use-cell needs the Use input");
        iv->moveCursorToInventory((uint8)(k%4),(uint8)(k/4)); iv->selftest_update_cursor(); iv->select_objAtCursor();
        lua_pushinteger(L,(int)ev->get_mode()); return 1; }
    else if(!strcmp(op,"use-slot")) { // plan 109 §513 3c-1 (test only): the Use command, then doll location n chosen by the keyboard -> the mode after
        Event *ev=g->get_event(); InventoryView *iv=g->get_view_manager()->get_inventory_view(); int n=(int)luaL_checkinteger(L,2);
        if(ev->get_mode()==MOVE_MODE) ev->newAction(USE_MODE);
        if(ev->get_mode()!=INPUT_MODE) return luaL_error(L,"use-slot needs the Use input");
        iv->moveCursorToSlot((uint8)n); iv->selftest_update_cursor(); iv->select_objAtCursor();
        lua_pushinteger(L,(int)ev->get_mode()); return 1; }
    else if(!strcmp(op,"u6-solo")) { lua_pushinteger(L,(int)g->get_player()->u6_solo_member()); return 1; } // plan 109 §513 2b-4a (test only, read-only)
    else if(!strcmp(op,"pickpocket-show")) { // plan 109 §513 2b-4b (test only): Event::get_inventory_obj on actor n (the pickpocket's inventory)
        Actor *ac=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); if(!ac) return 0;
        g->get_event()->get_inventory_obj(ac, false);
        lua_pushinteger(L,(int)g->get_view_manager()->get_inventory_view()->get_inventory_widget()->get_actor()->get_actor_num()); return 1; }
    else if(!strcmp(op,"inv-row-set")) { g->get_view_manager()->get_inventory_view()->get_inventory_widget()->u6_set_row((uint16)luaL_checkinteger(L,2)); return 0; } // plan 109 §513 PB-3 (test only): ds:07CE's row, nothing drawn
    else if(!strcmp(op,"inv-actor")) { Actor *a=g->get_view_manager()->get_inventory_view()->get_inventory_widget()->get_actor(); lua_pushinteger(L,a ? (int)a->get_actor_num() : -1); return 1; } // plan 109 §513 2c-1 (test only, read-only)
    else if(!strcmp(op,"portrait")) { Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); if(a) g->get_view_manager()->set_portrait_mode(a,a->get_name()); return 0; } // plan 109 §513 2c-1 (test only): the Look / talk portrait
    else if(!strcmp(op,"talk-inventory")) { // plan 109 §513 2c-2 (test only): the talk opcode 0xBE's handler for NPC n with the argument
        Actor *ac=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); g->get_view_manager()->u6_talk_inventory(ac,(int)luaL_checkinteger(L,3));
        Actor *a=g->get_view_manager()->get_inventory_view()->get_inventory_widget()->get_actor(); lua_pushinteger(L,a ? (int)a->get_actor_num() : -1); return 1; }
    else if(!strcmp(op,"alt-release")) { // plan 109 §513 W6-1b-1a (test only): Alt's KEYUP as SDL delivers it (the GUI, then Event on GUI_PASS)
        const int before=g->get_event()->u6_alt_len();
        SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYUP; ev.key.state=SDL_RELEASED; ev.key.keysym.sym=SDLK_LALT; ev.key.keysym.scancode=SDL_SCANCODE_LALT;
        if(GUI::get_gui()->HandleEvent(&ev)==GUI_PASS) g->get_event()->handleEvent(&ev);
        lua_pushinteger(L,g->get_event()->u6_alt_len()); lua_pushinteger(L,before); return 2; } // -> the digits pending after, before
    else if(!strcmp(op,"u6-logical")) { ViewManager *vm=g->get_view_manager(); View *lv=vm->u6_logical_view(); // plan 109 §513 W6-1b-1b-i (test only): 04C0's view (0 inventory, 1 party, 2 stats, 3 other), 033A
        lua_pushinteger(L,lv==(View *)vm->get_inventory_view() ? 0 : lv==(View *)vm->get_party_view() ? 1 : lv==(View *)vm->get_actor_view() ? 2 : 3); lua_pushinteger(L,vm->u6_033a_pending()); lua_pushinteger(L,lv ? (int)lv->get_party_member_num() : -1); return 3; }
    else if(!strcmp(op,"cast-focus")) { // plan 109 §513 W6-1a-2b-3a (test only, read-only): the Cast list's focus, its cell, the map cursor's square and shown flag
        Event *ce=g->get_event(); MapCoord c=g->get_map_window()->get_cursorCoord();
        lua_pushinteger(L,ce->u6_cast_focus); lua_pushinteger(L,ce->u6_cast_cx); lua_pushinteger(L,ce->u6_cast_cy); lua_pushinteger(L,c.x); lua_pushinteger(L,c.y);
        lua_pushboolean(L,g->get_map_window()->get_show_cursor()); return 6; }
    else if(!strcmp(op,"cast-state")) { // plan 109 §513 W6-1a-2a (test only, read-only): EBAB's view (-1 none, 0 inventory, 1 party, 2 stats, 3 other), the Cast list flag, the first readied spellbook's quality
        ViewManager *vm=g->get_view_manager(); View *e=vm->u6_cast_ebab; int k=e==NULL?-1:e==(View *)vm->get_inventory_view()?0:e==(View *)vm->get_party_view()?1:e==(View *)vm->get_actor_view()?2:3;
        int q=-1; Actor *av=g->get_actor_manager()->get_actor(1); // (the Avatar)
        if(av) { U6LList *inv=av->get_inventory_list(); if(inv) for(U6Link *l=inv->start(); l; l=l->next) { Obj *o=(Obj *)l->data; if(o->obj_n==0x39 && o->is_readied()) { q=o->quality; break; } } }
        lua_pushinteger(L,k); lua_pushboolean(L,vm->u6_cast_list); lua_pushinteger(L,q); return 3; }
    else if(!strcmp(op,"held-override")) { g->get_event()->u6_held_override=(sint8)luaL_checkinteger(L,2); if(lua_gettop(L)>=4) { sint32 wx, wy; g->get_screen()->selftest_warp_mouse((sint32)luaL_checkinteger(L,3)+(sint32)g->get_game_x_offset(), (sint32)luaL_checkinteger(L,4)+(sint32)g->get_game_y_offset(), &wx, &wy); } return 0; } // plan 109 §513 PB-4b-5c-5b-2b (test only)
    else if(!strcmp(op,"event-update")) { Event *ev=g->get_event(); ev->u6_bare_update=true; bool ok=ev->update(); ev->u6_bare_update=false; lua_pushboolean(L,ok); return 1; } // plan 109 §513 W6-1c-2 (test only): one Event::update (the queued events)
    else if(!strcmp(op,"inv-cursor-pos")) { int ar,x,y; g->get_view_manager()->get_inventory_view()->u6_cursor_cell(ar,x,y); lua_pushinteger(L,ar); lua_pushinteger(L,x); lua_pushinteger(L,y); return 3; } // (W6-1c-2, test only)
    else if(!strcmp(op,"spell-page")) { SpellView *sv=g->get_view_manager()->get_spell_view(); if(!sv) return 0; // plan 109 §513 W6-1b-5a (test only): EBB1, EBAD..EBB0, the list shown
        lua_pushinteger(L,sv->u6_page_ebb1()); for(int k=0;k<4;k++) lua_pushinteger(L,sv->u6_page_tgt(k)); lua_pushboolean(L,g->get_view_manager()->get_current_view()==(View *)sv); return 6; }
    else if(!strcmp(op,"inv-root")) { lua_pushinteger(L,g->get_event()->u6_inv_root); return 1; } // plan 109 §513 W6-1b-2a' (test only): ds:E709 as noted
    else if(!strcmp(op,"pick-rec-set")) { g->get_event()->u6_pick_rec=(int)luaL_checkinteger(L,2); return 0; } // plan 109 §513 W6-1b-2a (test only): B6B3
    else if(!strcmp(op,"party-row")) { PartyView *pv=g->get_view_manager()->get_party_view(); lua_pushinteger(L,pv->u6_row_offset()); lua_pushinteger(L,g->get_party()->get_party_size()); lua_pushboolean(L,pv->needs_redraw()); return 3; } // plan 109 §513 W6-1b-1a (test only): 07CC, 8E50, a redraw due
    else if(!strcmp(op,"page-break")) { MsgScroll *m=g->get_scroll(); if(lua_toboolean(L,2)) m->set_page_break(); lua_pushboolean(L,m->get_page_break()); return 1; } // plan 109 §513 W6-1b-1a (test only): a page break set (MsgScroll locks itself), its state
    else if(!strcmp(op,"alt-press")) { // plan 109 §513 W6-1b-1a (test only): Alt's own KEYDOWN as SDL delivers it
        SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.sym=SDLK_LALT; ev.key.keysym.scancode=SDL_SCANCODE_LALT; ev.key.keysym.mod=KMOD_LALT;
        if(GUI::get_gui()->HandleEvent(&ev)==GUI_PASS) g->get_event()->handleEvent(&ev);
        lua_pushboolean(L,g->get_scroll()->get_page_break()); return 1; }
    else if(!strcmp(op,"view-state")) { // plan 109 §513 2c-1 stage 2 (test only, read-only): the current view (0 inventory, 1 party, 2 actor, 3 other) and its member
        ViewManager *vm=g->get_view_manager(); View *cv=vm->get_current_view(); int k=cv==(View *)vm->get_inventory_view()?0:cv==(View *)vm->get_party_view()?1:cv==(View *)vm->get_actor_view()?2:3;
        lua_pushinteger(L,k); lua_pushinteger(L,cv ? (int)cv->get_party_member_num() : -1); return 2; }
    else if(!strcmp(op,"drop-instant")) { g->get_event()->u6_drop_instant = lua_toboolean(L,2) != 0; return 0; } // plan 109 §513 3a-2 (test only): land a Drop without the flight
    else if(!strcmp(op,"u6-033a")) { // plan 109 §513 2b-4a (test only, read-only): ViewManager's pending ds:033A
        lua_pushinteger(L,g->get_view_manager()->u6_033a_pending()); lua_pushinteger(L, U6ObjListBridge::get()->peek_033a() ? 1 : 0); return 2; } // (plan 124: and the model's, taken at the next checkpoint)
    else if(!strcmp(op,"u6-checkpoint")) { // plan 109 §513 2b-1 (test only): Event::update's command checkpoint (0x13A67) now
        g->get_event()->u6_command_checkpoint(); return 0; }
    else if(!strcmp(op,"prompt-hidden")) { Event *e=g->get_event(); lua_pushboolean(L,e->u6_prompt_no_cursor); lua_pushboolean(L,e->u6_use_first_hidden); lua_pushboolean(L,g->get_magic()->u6_spell_focus0()); lua_pushinteger(L,e->u6_cast_0492); return 4; } // plan 109 §513 PB-4b-5a (test only): ds:0492 0 in the prompt, Use's first read ended hidden, the running spell at 0492 0 (a staff / PB-4b-5b a Cast), the Cast's dispatch 0492
    else if(!strcmp(op,"cursor-state")) { // plan 109i-42 §220a (test only): mode, select_from_inventory, cursor_mode, the map cursor shown, its window x / y, inventory current / focused
        Event *e=g->get_event(); MapWindow *mw=g->get_map_window(); MapCoord c=mw->get_cursorCoord(); ViewManager *vm=g->get_view_manager();
        lua_pushinteger(L,(int)e->get_mode()); lua_pushboolean(L,e->get_input()->select_from_inventory); lua_pushboolean(L,e->cursor_mode);
        lua_pushboolean(L,mw->selftest_show_cursor()); lua_pushinteger(L,(int)WRAPPED_COORD(c.x-mw->get_cur_x(),c.z)); lua_pushinteger(L,(int)(c.y-mw->get_cur_y()));
        lua_pushboolean(L,vm->get_current_view()==vm->get_inventory_view()); lua_pushboolean(L,g->get_gui()->get_focused_widget()==vm->get_inventory_view()); return 8; }
    else if(!strcmp(op,"terrain-name")) { int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3), z=luaL_checkinteger(L,4); Map *mp=g->get_game_map(); unsigned char *md=mp->get_map_data((uint16)z); lua_pushstring(L, md ? g->get_tile_manager()->lookAtTile(md[y*mp->get_width((uint16)z)+x],0,true) : ""); return 1; } // (W6-1b-6a-2b, test only, read-only)
    else if(!strcmp(op,"key-wait-open")) { MsgScroll *ms=g->get_scroll(); ms->display_string("WAIT\n"); ms->set_input_mode(true, NULL, true); ms->u6_set_key_wait(); ms->request_input(NULL, NULL); lua_pushboolean(L,ms->u6_key_wait_on()); return 1; } // plan 109 §513 W6-1b-6b-2b-4 (test only): a 0x17099 key wait as 0x35738's
    else if(!strcmp(op,"input-open")) { lua_pushboolean(L,g->get_scroll()->is_input_open()); return 1; } // (test only, read-only)
    else if(!strcmp(op,"status-byte")) { Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); if(!a) return 0; lua_pushinteger(L,a->u6_status_byte()); return 1; } // (test only, read-only)
    else if(!strcmp(op,"status-byte-set")) { Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); if(a) a->u6_set_status_byte((uint8)luaL_checkinteger(L,3)); return 0; } // plan 109 §513 W6-1b-6b-2b-2 (test only): ds:9FAB[n]
    else if(!strcmp(op,"latch-pending")) { lua_pushboolean(L,g->get_event()->u6_latch_pending); lua_pushboolean(L,g->user_paused()); return 2; } // plan 109 §513 W6-1b-6b-2b-2 (test only, read-only): ds:0578 left set, the user paused
    else if(!strcmp(op,"cursor-px")) { Event *e=g->get_event(); lua_pushinteger(L,e->u6_cursor_px); lua_pushinteger(L,e->u6_cursor_py); return 2; } // plan 109 §513 PB-4b-3b (test only): B6A3 / B6A5 read
    else if(!strcmp(op,"cursor-px-set")) { Event *e=g->get_event(); e->u6_cursor_px=(sint16)luaL_checkinteger(L,2); e->u6_cursor_py=(sint16)luaL_checkinteger(L,3); return 0; } // plan 109 §513 W6-1b-6a-2b (test only): B6A3 / B6A5
    else if(!strcmp(op,"map-cursor-pixels")) { // Test the drawn cursor mask at a specified 16x16 map cell.
        MapWindow *mw = g->get_map_window();
        const int x = mw->X() + 16 * luaL_checkinteger(L, 2), y = mw->Y() + 16 * luaL_checkinteger(L, 3);
        g->get_gui()->Display();
        Screen *screen = g->get_screen();
        const Tile *tile = g->get_tile_manager()->get_cursor_tile();
        int count = 0, matching = 0;
        for(int dy = 0; dy < 16; dy++)
            for(int dx = 0; dx < 16; dx++) {
                const uint8 color = tile->data[dy * 16 + dx];
                if(color == 0xff)
                    continue;
                count++;
                if(screen->selftest_raw(x + dx, y + dy) == screen->selftest_colour(color))
                    matching++;
            }
        lua_pushinteger(L, matching);
        lua_pushinteger(L, count);
        return 2;
    }
    else if(!strcmp(op,"look-list-0492")) { Event *e=g->get_event(); lua_pushinteger(L,e->u6_look_list_0492); lua_pushboolean(L,e->is_looking_at_spellbook()); lua_pushboolean(L,e->u6_cmd_focus2); return 3; } // plan 109 §513 W6-1b-6b-3b (test only, read-only)
    else if(!strcmp(op,"oob-state")) { // plan 109 §513 W6-1b-2b-1 (test only, read-only): 04B3 past the roster, its panel bytes
        ViewManager *vm=g->get_view_manager(); InventoryView *iv=vm->get_inventory_view();
        Actor *a=NULL; std::string nm, why; bool ok = vm->u6_oob >= 0 && vm->u6_oob_panel(vm->u6_oob, a, nm, why);
        std::string hex; char b[8]; if(ok) for(size_t k=0;k<nm.size();k++){ snprintf(b,sizeof(b),"%02X",(uint8)nm[k]); hex+=b; }
        char out[2048]; snprintf(out,sizeof(out),"n %d a %d name %s why %s ioob %d icons %d root %d e70d %d e70b %d e6f9 %d,%d,%d,%d,%d,%d,%d,%d,%d member %d flag %d lb %d rb %d cur %d cm %d",
          (int)vm->u6_oob, a ? (int)a->get_actor_num() : -1, hex.empty() ? "-" : hex.c_str(), ok ? "-" : (why.empty() ? "none" : why.c_str()),
          iv->u6_oob_shown() ? 1 : 0, iv->u6_oob_icons_shown() ? 1 : 0, g->get_event()->u6_inv_root, vm->selftest_e70d(), vm->selftest_e70b(),
          vm->selftest_e6f9(0),vm->selftest_e6f9(1),vm->selftest_e6f9(2),vm->selftest_e6f9(3),vm->selftest_e6f9(4),vm->selftest_e6f9(5),vm->selftest_e6f9(6),vm->selftest_e6f9(7),vm->selftest_e6f9(8),
          (int)(vm->get_current_view() ? vm->get_current_view()->get_party_member_num() : -1), vm->u6_two_hand_flag() ? 1 : 0,
          vm->get_current_view() ? vm->get_current_view()->u6_button_shown(0) : -1, vm->get_current_view() ? vm->get_current_view()->u6_button_shown(1) : -1,
          iv->selftest_show_cursor() ? 1 : 0, a ? (int)a->get_combat_mode() : -1);
        lua_pushstring(L,out); return 1; }
    else if(!strcmp(op,"actor-key")) { // plan 109 §513 W6-1b-2b-1 (test only): the stats panel's cursor shown (0492 2 with 04C0 0x90) and a direction key
        ActorView *av=g->get_view_manager()->get_actor_view(); av->set_show_cursor(true);
        SDL_Keysym ks; memset(&ks,0,sizeof(ks)); ks.sym = luaL_checkinteger(L,2) < 0 ? SDLK_LEFT : SDLK_RIGHT; ks.scancode = luaL_checkinteger(L,2) < 0 ? SDL_SCANCODE_LEFT : SDL_SCANCODE_RIGHT;
        lua_pushinteger(L,(int)av->selftest_key(ks)); return 1; }
    else if(!strcmp(op,"event-unready")) { Obj *o=nscript_get_obj_from_args(L,2); lua_pushboolean(L,o && g->get_event()->unready(o)); return 1; } // plan 109 §513 W6-1b-2b-1 (test only)
    else if(!strcmp(op,"event-ready")) { Obj *o=nscript_get_obj_from_args(L,2); lua_pushboolean(L,o && g->get_event()->ready(o)); return 1; } // plan 109 §513 W6-1b-2b-1 (test only): Event::ready as the panel's pick calls it, nothing around it
    else if(!strcmp(op,"mouse-ds-set")) { ViewManager *vm=g->get_view_manager(); vm->u6_mouse_btn=(uint8)luaL_checkinteger(L,2); // plan 109 §513 W6-1b-2b-2a (test only): ds:3416's snapshot
        vm->u6_mouse_x=(sint16)luaL_checkinteger(L,3); vm->u6_mouse_y=(sint16)luaL_checkinteger(L,4); vm->u6_mouse_seen=true; return 0; }
    else if(!strcmp(op,"e6f9-hi")) { ViewManager *vm=g->get_view_manager(); char b[64]; // plan 109 §513 W6-1b-2b-2b (test only, read-only): ds:E702..E708
        snprintf(b,sizeof(b),"%d,%d,%d,%d,%d,%d,%d",vm->selftest_e6f9_hi(0),vm->selftest_e6f9_hi(1),vm->selftest_e6f9_hi(2),vm->selftest_e6f9_hi(3),vm->selftest_e6f9_hi(4),vm->selftest_e6f9_hi(5),vm->selftest_e6f9_hi(6));
        lua_pushstring(L,b); return 1; }
    else if(!strcmp(op,"mouse-button")) { // plan 109 §513 PB-4b-4a (test only): a press / release (1 down / 0 up, SDL button) at the 320 x 200 pixel x, y
        const bool down=luaL_checkinteger(L,2)!=0; const int bt=(int)luaL_checkinteger(L,3);   // through GUI::HandleEvent, the pointer warped there
        const sint32 ox=(sint32)luaL_checkinteger(L,4), oy=(sint32)luaL_checkinteger(L,5);
        sint32 wx, wy; g->get_screen()->selftest_warp_mouse(ox+(sint32)g->get_game_x_offset(), oy+(sint32)g->get_game_y_offset(), &wx, &wy);
        SDL_Event e; memset(&e,0,sizeof(e)); e.type=down?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP; e.button.button=(Uint8)bt;
        e.button.state=down?SDL_PRESSED:SDL_RELEASED; e.button.clicks=1; e.button.x=wx; e.button.y=wy;
        Event *ev=g->get_event(); ev->u6_pp_mouse_claimed=false;
        g->get_gui()->HandleEvent(&e); ViewManager *vm=g->get_view_manager();
        char b[160]; snprintf(b,sizeof(b),"snap %d %d %d ev %d %d claimed %d",(int)vm->u6_mouse_btn,(int)vm->u6_mouse_x,(int)vm->u6_mouse_y,
          (int)e.button.x-(int)g->get_game_x_offset(),(int)e.button.y-(int)g->get_game_y_offset(),ev->u6_pp_mouse_claimed?1:0);
        lua_pushinteger(L,ev->get_mode()); lua_pushstring(L,b); return 2; }
    else if(!strcmp(op,"u6-shared-cell")) { // test only, read-only
        int x, y;
        lua_pushboolean(L, g->get_event()->u6_shared_cell(x, y));
        lua_pushinteger(L, x);
        lua_pushinteger(L, y);
        return 3;
    }
    else if(!strcmp(op,"u6-shared-range")) {
        lua_pushinteger(L, g->get_event()->u6_shared_range());
        return 1;
    }
    else if(!strcmp(op,"party-attack-location")) {
        Party *party = g->get_party();
        CombatTarget target = party->get_combat_target(party->get_member_num(g->get_player()->get_actor()));
        if (target.type != TARGET_LOCATION)
            return 0;
        lua_pushinteger(L, target.loc.x);
        lua_pushinteger(L, target.loc.y);
        return 2;
    }
    else if(!strcmp(op,"u6-0497")) { lua_pushinteger(L,g->get_event()->u6_0497_get()); return 1; } // plan 109 §513 PB-4b-5c-3b-1 (test only, read-only): ds:0497
    else if(!strcmp(op,"cmdbar-selected")) { lua_pushinteger(L,g->get_command_bar()->get_selected_action()); return 1; } // plan 109 §513 PB-4b-4a (test only, read-only): ds:2CC5's mirror
    else if(!strcmp(op,"mouse-event")) { // plan 109 §513 W6-1b-2b-2a (test only): a mouse motion (state mask, window x / y) through GUI::HandleEvent
        SDL_Event e; memset(&e,0,sizeof(e)); e.type=SDL_MOUSEMOTION; e.motion.state=(Uint32)luaL_checkinteger(L,2);
        e.motion.x=(sint32)luaL_checkinteger(L,3); e.motion.y=(sint32)luaL_checkinteger(L,4);
        sint32 sx=e.motion.x, sy=e.motion.y;
        g->get_screen()->u6_event_coords(&sx,&sy);
        g->get_gui()->HandleEvent(&e); ViewManager *vm=g->get_view_manager();
        char b[160]; snprintf(b,sizeof(b),"scaled %d %d off %d %d snap %d %d %d seen %d",(int)sx,(int)sy,(int)g->get_game_x_offset(),(int)g->get_game_y_offset(),
          (int)vm->u6_mouse_btn,(int)vm->u6_mouse_x,(int)vm->u6_mouse_y,vm->u6_mouse_seen?1:0);
        lua_pushstring(L,b); return 1; }
    else if(!strcmp(op,"e7a1")) { lua_pushinteger(L,g->get_view_manager()->u6_e7a1_get()); return 1; } // plan 109 §513 2b C3a (test only, read-only): ds:E7A1
    else if(!strcmp(op,"e6f9-n-write")) { // plan 109 §513 2b C3a (test only): Ready / Unready's byte write ds:E6F9 + n = v through the gate -> modelled
        ViewManager *vm=g->get_view_manager(); const int n=(int)luaL_checkinteger(L,2); const uint8 v=(uint8)luaL_checkinteger(L,3);
        const bool m=vm->u6_e6f9_n_modelled(n,v); if(m) vm->u6_e6f9_n_write(n,v); lua_pushboolean(L,m); return 1; }
    else if(!strcmp(op,"status-set")) { // plan 109 §513 2b C3b (test only): the actor's status bit (index: 4 dead, 2 asleep; ds:9FAB) on / off
        Actor *ac=nscript_get_actor_from_args(L,2); if(!ac) return 0; ac->set_status_flag((uint8)luaL_checkinteger(L,3), lua_toboolean(L,4)); return 0; }
    else if(!strcmp(op,"perform-talk")) { // plan 109 §513 2b C3b (test only): Event::perform_talk (the U6 gate), the shrine / statue redirect flag -> started
        Actor *ac=nscript_get_actor_from_args(L,2); Event *e=g->get_event(); if(!ac) return 0;
        e->u6_talk_redirect = lua_toboolean(L,3); e->u6_talk_seance = lua_toboolean(L,4); const bool st = e->perform_talk(ac);
        e->u6_talk_redirect = false; e->u6_talk_seance = false; lua_pushboolean(L,st); return 1; } // (arg 4: the Seance's no-name gate)
    else if(!strcmp(op,"c3a-byte")) { lua_pushinteger(L,g->get_view_manager()->selftest_c3a_byte((int)luaL_checkinteger(L,2))); return 1; } // plan 109 §513 2b C3a (test only, read-only): the modelled byte ds:E6F9 + n (-1 other n)
    else if(!strcmp(op,"e7a1-set")) { g->get_view_manager()->selftest_set_e7a1((uint16)luaL_checkinteger(L,2)); return 0; } // plan 109 §513 2b C3a (test only)
    else if(!strcmp(op,"buf4d50-word")) { // plan 109 §513 2b C3a (test only, read-only): the mirror's word at off (-1 past it / inactive)
        U6ObjListBridge *b=U6ObjListBridge::get(); const uint32 off=(uint32)luaL_checkinteger(L,2);
        const std::vector<uint8> &bf=b->buf4d50();
        lua_pushinteger(L,(b->active()&&bf.size()>=2&&off<=bf.size()-2)?(bf[off]|(bf[off+1]<<8)):-1); return 1; }
    else if(!strcmp(op,"buf4d50-hex")) { // plan 109 §513 2b C3a (test only, read-only): the mirror's bytes [off, off + n) as hex, "??" unknown
        U6ObjListBridge *b=U6ObjListBridge::get(); const uint32 off=(uint32)luaL_checkinteger(L,2), n=(uint32)luaL_checkinteger(L,3);
        if(!b->active()) { lua_pushnil(L); return 1; }
        std::string out; char h[4];
        for(uint32 k=off; k<off+n && k<b->buf4d50().size(); k++) { if(b->buf4d50_known(k)) snprintf(h,sizeof(h),"%02x",b->buf4d50()[k]); else snprintf(h,sizeof(h),"??"); out+=h; }
        lua_pushstring(L,out.c_str()); return 1; }
    else if(!strcmp(op,"conv-db")) { // plan 109 §513 2b C3a (test only): the running conversation's data helpers -> result, stopped
        ConverseInterpret *ci=g->get_converse()->running()?g->get_converse()->selftest_interp():NULL;
        if(!ci) { lua_pushnil(L); lua_pushboolean(L,0); return 2; }
        const char *kind=luaL_checkstring(L,2); const uint32 loc=(uint32)luaL_checkinteger(L,3), idx=(uint32)luaL_checkinteger(L,4);
        // (E7A1 0: nuvie's own helpers scan / write the script buffer unchecked past its end - a string / set probe is refused there)
        if(g->get_view_manager()->u6_e7a1_get()==0 && strcmp(kind,"int") && loc>=g->get_converse()->selftest_script_len()) { lua_pushnil(L); lua_pushboolean(L,0); return 2; }
        if(!strcmp(kind,"int")) lua_pushinteger(L,(lua_Integer)ci->get_db_integer(loc,idx));
        else if(!strcmp(kind,"str")) { char *s=ci->get_db_string(loc,idx); if(s) { lua_pushstring(L,s); free(s); } else lua_pushnil(L); }
        else if(!strcmp(kind,"set")) { ci->set_db_integer(loc,idx,(converse_value)luaL_checkinteger(L,5)); lua_pushnil(L); }
        else if(!strcmp(kind,"find")) lua_pushinteger(L,(lua_Integer)ci->find_db_string(loc,luaL_checkstring(L,5)));
        else lua_pushnil(L);
        lua_pushboolean(L,ci->end()); return 2; }
    else if(!strcmp(op,"e70f-set")) { g->get_view_manager()->selftest_set_e70f((int)luaL_checkinteger(L,2),(uint16)luaL_checkinteger(L,3)); return 0; } // plan 109 §513 2b (test only): cell k = v
    else if(!strcmp(op,"e6f9-set")) { g->get_view_manager()->selftest_set_e6f9((int)luaL_checkinteger(L,2),(uint8)luaL_checkinteger(L,3)); return 0; } // plan 109 §513 W6-1b-2b-1 (test only)
    else if(!strcmp(op,"view-arrow")) { View *cv=g->get_view_manager()->get_current_view(); // plan 109 §513 W6-1b-2b-1 (test only): the panel's arrow icon (View::callback)
        bool r = cv ? (luaL_checkinteger(L,2) < 0 ? cv->prev_party_member() : cv->next_party_member()) : false; lua_pushboolean(L,r); return 1; }
    else if(!strcmp(op,"oob-stats-row0")) { // plan 109 §513 W6-1b-2b-1 (test only, read-only): row 0 of 0x1D4DA's cells for A and the name past the roster
        ViewManager *vm=g->get_view_manager(); Actor *a=NULL; std::string nm, why; std::string out="-";
        if(vm->u6_oob >= 0 && vm->u6_oob_panel(vm->u6_oob, a, nm, why)) { ViewManager::U6PanelText be, af; vm->u6_stats_cells(a, nm.c_str(), be, af); out="";
          char t[8]; for(int c=0;c<18;c++){ snprintf(t,sizeof(t),"%02x",be.ch[0][c]); out+=t; } }
        lua_pushstring(L,out.c_str()); return 1; }
    else if(!strcmp(op,"cast-caster-set")) { g->get_player()->u6_cast_caster=(int)luaL_checkinteger(L,2); return 0; } // plan 109 §513 W6-1b-2b-1 (test only): ds:3543 as a past 0x2D13D left it
    else if(!strcmp(op,"oob-clear")) { g->get_view_manager()->u6_oob_clear("test"); return 0; } // plan 109 §513 RE1 (test only): 04B3 back to its slot (the original route never changed it), no redraw
    else if(!strcmp(op,"e70d-e70b-set")) { g->get_view_manager()->selftest_set_e70d_e70b((int)luaL_checkinteger(L,2),(int)luaL_checkinteger(L,3)); return 0; } // plan 109 §513 W6-1b-2b-1 (test only)
    else if(!strcmp(op,"page-break-kind")) { MsgScroll *m=g->get_scroll(); lua_pushboolean(L,m->get_page_break()); lua_pushboolean(L,m->u6_break_is_explicit()); return 2; } // plan 109 §513 W6-1b-6b-4a (test only, read-only): a page break, a '*' one
    else if(!strcmp(op,"converse-running")) { lua_pushboolean(L,g->get_converse()->running()); return 1; } // plan 109 §513 W6-1b-6a-2a (test only, read-only)
    else if(!strcmp(op,"converse-stop")) { g->get_converse()->stop(); lua_pushboolean(L,g->get_converse()->running()); return 1; } // plan 109 §513 (test only): Converse::stop, the end "bye" reaches
    else if(!strcmp(op,"party-remove-tail")) { Party *pt=g->get_party(); int n=pt->get_party_size(); Actor *ac=lua_isnumber(L,2)?g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)):n>1?pt->get_actor(n-1):NULL; // plan 109 §513 (test only): the living last member (plan 113l: or the given actor) leaves
        if(ac&&lua_isnumber(L,2)) b->converse_leave_drop(ac); if(ac) pt->remove_actor(ac); lua_pushinteger(L,pt->get_party_size()); return 1; }
    else if(!strcmp(op,"converse-start")) { // (test only) Converse::start without Actor.talk's update loop -> started
        Actor *ac=nscript_get_actor_from_args(L,2); lua_pushboolean(L,ac && g->get_converse()->start(ac)); return 1; }
    else if(!strcmp(op,"converse-step")) { // (test only) one Converse::continue_script -> running, the scroll's input open, a page break
        Converse *cv=g->get_converse();
        if(g->get_scroll()->get_page_break()) { SDL_Keysym k; memset(&k,0,sizeof(k)); k.sym=SDLK_RETURN; g->get_scroll()->KeyDown(k); } // (a page break: Return, MsgScroll::KeyDown)
        if(cv->running()) cv->continue_script();
        lua_pushboolean(L,cv->running()); lua_pushboolean(L,g->get_scroll()->is_input_open()); lua_pushboolean(L,g->get_scroll()->get_page_break());
        if(cv->get_allowed_input()) lua_pushstring(L,cv->get_allowed_input()); else lua_pushnil(L); return 4; }
    else if(!strcmp(op,"screen-canon")) { // plan 116a (test only): the colours really on the screen, each as the first palette index of that colour ("ff": of none), 320 x 200, then that index for 0..255; [2] true: a frame first
        if(lua_toboolean(L,2)) g->get_gui()->Display();
        std::string s; char e[4]; Screen *sc=g->get_screen(); std::map<uint32,int> first; for(int i=0;i<256;i++) first.insert(std::make_pair(sc->selftest_colour((uint8)i),i));
        for(int y=0;y<200;y++) for(int x=0;x<320;x++) { std::map<uint32,int>::const_iterator k=first.find(sc->selftest_raw((uint16)(x+g->get_game_x_offset()),(uint16)(y+g->get_game_y_offset()))); snprintf(e,sizeof(e),"%02x",k==first.end()?0xFF:k->second); s+=e; }
        for(int i=0;i<256;i++) { snprintf(e,sizeof(e),"%02x",first[sc->selftest_colour((uint8)i)]); s+=e; }
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"view-light")) { uint8 l; if(!b->view_light_byte(l)) return 0; lua_pushinteger(L,l); return 1; } // plan 129 (test only, read-only): ds:2C55
    else if(!strcmp(op,"light-map")) { // plan 117 (test only): the light of the 11 x 11 cells, nuvie's screen and the model's view; [2] true: a frame first
        if(lua_toboolean(L,2)) g->get_gui()->Display();
        uint8 v[121]; const bool now=b->view_lights(v); std::string s=now?"1 ":"0 "; char e[4];
        for(int i=0;i<121;i++) { snprintf(e,sizeof(e),"%02x",g->get_screen()->selftest_light(i%11,i/11)); s+=e; } s+=" ";
        for(int i=0;now && i<121;i++) { snprintf(e,sizeof(e),"%02x",v[i]); s+=e; }
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"latent-clock")) { uint16 x,y; lua_pushboolean(L,g->get_map_window()->u6_latent_clock(x,y)); return 1; } // plan 116a (test only, read-only)
    else if(!strcmp(op,"save-dialog")) { g->get_event()->saveDialog(); return 0; } // plan 116a (test only): as ActionSaveDialog
    else if(!strcmp(op,"bar-show")) { g->get_command_bar()->Show(); return 0; } // plan 116 (test only): as Game.cpp 415 after the hook
    else if(!strcmp(op,"frame-show")) { g->get_map_window()->Show(); g->get_gui()->force_full_redraw(); g->get_gui()->Display(); return 0; } // plan 128 (test only): what a frame of play leaves on the screen
    else if(!strcmp(op,"map-press")) { MapWindow *w=g->get_map_window(); SDL_Rect a=w->GetRect(); w->select_target(a.x+(int)luaL_checkinteger(L,2),a.y+(int)luaL_checkinteger(L,3)); return 0; } // plan 128 (test only): a press that ends a read, its pixel in the window
    else if(!strcmp(op,"map-show")) { g->get_map_window()->Show(); return 0; } // plan 109 §513 R2b-2b3b-1f (test only): as Game.cpp 391 after the hook
    else if(!strcmp(op,"bg-show")) { g->get_background()->Show(); return 0; } // plan 109 §513 N12 (test only): as Game.cpp 388 after the hook
    else if(!strcmp(op,"console-hide")) { ConsoleHide(); return 0; } // plan 109 §513 N12 (test only): as Game.cpp 362 (the hook runs inside load_save, Game.cpp 351)
    else if(!strcmp(op,"pix-dump")) { // plan 109 §513 N12 (test only): one GUI pass, then 0x1E2B5's fill rect (0xA8,6)-(0x138,0x67) raw and the palette
        g->get_gui()->Display(); Screen *s=g->get_screen(); const int ox=g->get_game_x_offset(), oy=g->get_game_y_offset();
        fprintf(stderr, "U6PIX 168 6 145 98 ");
        for(int y=6;y<=0x67;y++) for(int x=0xA8;x<=0x138;x++) fprintf(stderr, "%x,", (unsigned)s->selftest_raw(x+ox, y+oy));
        fprintf(stderr, "\nU6PIXPAL ");
        for(int i=0;i<256;i++) fprintf(stderr, "%x,", (unsigned)s->selftest_colour((uint8)i));
        fprintf(stderr, "\n"); return 0; }
    else if(!strcmp(op,"eye-keys")) { // plan 109 §513 R2b-2b3b-1f (test only): "right left up down escape" words -> MapWindow::u6_eye_feed
        std::string s=luaL_checkstring(L,2), w; std::vector<std::string> &q=g->get_map_window()->u6_eye_feed; q.clear(); s+=' '; // (PB-4b-5c-5b-16: the mouse's words: MapWindow::u6_eye_feed_next)
        for(size_t i=0;i<s.size();i++) { if(s[i]!=' ') w+=s[i]; else if(!w.empty()) { q.push_back(w); w.clear(); } }
        lua_pushinteger(L,(int)q.size()); return 1; }
    else if(!strcmp(op,"scroll-show")) { g->get_scroll()->Show(); return 0; } // plan 109i-42 §220j (test only): the after-load hook runs before Game::loadGame's scroll->Show() (Game.cpp 392); a hidden MsgScroll gets no locked input (GUI.cpp 354)
    else if(!strcmp(op,"text-key")) { // plan 109 §513 W6-2 (test only): KEYDOWN(sym) (0: none), TEXTINPUT(s) (""), a second TEXTINPUT, KEYUP - pushed, then one Event::update
        const SDL_Keycode sym=(SDL_Keycode)luaL_checkinteger(L,2); const char *t1=luaL_optstring(L,3,""); const char *t2=luaL_optstring(L,4,"");
        const SDL_Keymod kmod=(SDL_Keymod)luaL_optinteger(L,5,KMOD_NONE); // (W6-1a-2b-2: the KEYDOWN's modifiers)
        const bool hold_key=lua_toboolean(L,6); // Defer KEYUP until a later text-key call with -sym.
        SDL_Event ev; int pushed=0;
        if(sym>0) { memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.mod=kmod; ev.key.keysym.sym=sym; ev.key.keysym.scancode=SDL_GetScancodeFromKey(sym); pushed+=SDL_PushEvent(&ev); }
        if(sym<0) { memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYUP; ev.key.state=SDL_RELEASED; ev.key.keysym.mod=KMOD_NONE; ev.key.keysym.sym=-sym; ev.key.keysym.scancode=SDL_GetScancodeFromKey(-sym); pushed+=SDL_PushEvent(&ev); } // (a release alone, first: -sym)
        const char *ts[2]={t1,t2};
        for(int k=0;k<2;k++) if(*ts[k]) { memset(&ev,0,sizeof(ev)); ev.type=SDL_TEXTINPUT; strncpy(ev.text.text,ts[k],sizeof(ev.text.text)-1); pushed+=SDL_PushEvent(&ev); }
        if(sym>0 && !hold_key) { memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYUP; ev.key.state=SDL_RELEASED; ev.key.keysym.mod=KMOD_NONE; ev.key.keysym.sym=sym; ev.key.keysym.scancode=SDL_GetScancodeFromKey(sym); pushed+=SDL_PushEvent(&ev); }
        bool ok=g->get_event()->update();
        lua_pushinteger(L,(int)g->get_event()->get_mode()); lua_pushboolean(L,ok); lua_pushinteger(L,pushed); return 3; }
    else if(!strcmp(op,"push-keys")) { // plan 124 (test only): KEYDOWN (TEXTINPUT) KEYUP of each key code pushed to SDL, no Event::update -> the events pushed
        int pushed=0;
        for(int k=2;k<=lua_gettop(L);k++) {
            const SDL_Keycode sym=(SDL_Keycode)luaL_checkinteger(L,k); SDL_Event ev;
            memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.sym=sym; ev.key.keysym.scancode=SDL_GetScancodeFromKey(sym); pushed+=SDL_PushEvent(&ev)==1;
            if(sym>=0x20 && sym<0x7F) { memset(&ev,0,sizeof(ev)); ev.type=SDL_TEXTINPUT; ev.text.text[0]=(char)sym; pushed+=SDL_PushEvent(&ev)==1; }
            memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYUP; ev.key.state=SDL_RELEASED; ev.key.keysym.sym=sym; ev.key.keysym.scancode=SDL_GetScancodeFromKey(sym); pushed+=SDL_PushEvent(&ev)==1;
        }
        lua_pushinteger(L,pushed); return 1; }
    else if(!strcmp(op,"real-key")) { // plan 109i-42 §220j (test only): KEYDOWN + KEYUP pushed to SDL, then one Event::update (the real loop: GUI, Event on GUI_PASS, its scroll-input tail) -> the mode, update's result, the events left
        static const struct { const char *n; SDL_Keycode sym; SDL_Scancode sc; } keys[] = {
            { "tab", SDLK_TAB, SDL_SCANCODE_TAB }, { "return", SDLK_RETURN, SDL_SCANCODE_RETURN }, { "space", SDLK_SPACE, SDL_SCANCODE_SPACE },
            { "escape", SDLK_ESCAPE, SDL_SCANCODE_ESCAPE }, { "right", SDLK_RIGHT, SDL_SCANCODE_RIGHT }, { "left", SDLK_LEFT, SDL_SCANCODE_LEFT },
            { "d", SDLK_d, SDL_SCANCODE_D }, { "1", SDLK_1, SDL_SCANCODE_1 }, { "2", SDLK_2, SDL_SCANCODE_2 },
            { "y", SDLK_y, SDL_SCANCODE_Y }, { "n", SDLK_n, SDL_SCANCODE_N } }; // plan 109 §513 W6-1a: y n (the release ends the input)
        const char *n=luaL_checkstring(L,2); size_t i=0;
        for(; i<sizeof(keys)/sizeof(keys[0]) && strcmp(n,keys[i].n); i++) ;
        if(i==sizeof(keys)/sizeof(keys[0])) return luaL_error(L,"real-key: unknown key");
        SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=SDL_KEYDOWN; ev.key.state=SDL_PRESSED; ev.key.keysym.mod=KMOD_NONE; ev.key.keysym.sym=keys[i].sym; ev.key.keysym.scancode=keys[i].sc;
        int pushed=SDL_PushEvent(&ev); ev.type=SDL_KEYUP; ev.key.state=SDL_RELEASED; pushed+=SDL_PushEvent(&ev);
        bool ok=g->get_event()->update();
        SDL_PumpEvents(); int left=SDL_PeepEvents(NULL,0,SDL_PEEKEVENT,SDL_FIRSTEVENT,SDL_LASTEVENT);
        lua_pushinteger(L,(int)g->get_event()->get_mode()); lua_pushboolean(L,ok); lua_pushinteger(L,pushed); lua_pushinteger(L,left); return 4; }
    else if(!strcmp(op,"scroll-input")) { MsgScroll *m=g->get_scroll(); lua_pushboolean(L,!m->has_input()); lua_pushboolean(L,g->get_gui()->get_locked_widget()==(GUI_Widget *)m); lua_pushboolean(L,m->Status()==WIDGET_VISIBLE); return 3; } // §220j (test only): text input open, the GUI locked to the scroll, the scroll visible
    else if(!strcmp(op,"cmd-hit")) { // plan 109i-42 §220d (test only): a command-bar icon's left click as CommandBar::hit (MOVE / EQUIP only) -> the mode
        Event *e=g->get_event(); if(e->get_mode()==MOVE_MODE || e->get_mode()==EQUIP_MODE) g->get_command_bar()->try_selected_action((sint8)luaL_checkinteger(L,2));
        lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"view-pick")) { Obj *o=nscript_get_obj_from_args(L,2); if(!o) return luaL_error(L,"view-pick needs an object"); lua_pushboolean(L,g->get_view_manager()->get_inventory_view()->select_obj(o)); lua_pushinteger(L,(int)g->get_event()->get_mode()); return 2; } // §220d (test only): InventoryView::select_obj as its INVSELECT callback
    else if(!strcmp(op,"prompt-state")) { Event *e=g->get_event(); lua_pushinteger(L,(int)e->get_last_mode()); lua_pushboolean(L,e->get_input()->get_direction); lua_pushboolean(L,e->get_input()->get_text); lua_pushboolean(L,g->get_map_window()->get_show_use_cursor()); return 4; } // §220e: + the use cursor // plan 109i-42 §220c (test only): last_mode, get_direction, get_text
    else if(!strcmp(op,"inv-cursor")) { lua_pushboolean(L,g->get_view_manager()->get_inventory_view()->selftest_show_cursor()); return 1; } // plan 109i-42 §220b (test only): the inventory cursor shown
    else if(!strcmp(op,"cmd-select")) { g->get_command_bar()->select_action((sint8)luaL_checkinteger(L,2)); lua_pushinteger(L,g->get_command_bar()->get_selected_action()); return 1; } // plan 109i-42 §220a (test only): the right-click command (CommandBar::select_action)
    else if(!strcmp(op,"cmdbar-show")) { g->get_command_bar()->Show(); return 0; } // (test only): Game shows the bar after the load hook
    else if(!strcmp(op,"drop-key")) { // plan 109i-42 §219z (test only): the D key's ActionDrop from MOVE_MODE, no cleanup -> the mode, select_from_inventory
        Event *e=g->get_event(); if(e->get_mode()!=MOVE_MODE) return luaL_error(L,"drop-key needs MOVE_MODE");
        ActionDrop(NULL); lua_pushinteger(L,(int)e->get_mode()); lua_pushboolean(L,e->get_input()->select_from_inventory); return 2; }
    else if(!strcmp(op,"select-member")) { // plan 109i-42 §219z (test only): Event::select_party_member(n) in INPUT_MODE, as a number key in a prompt -> the mode after
        Event *e=g->get_event(); if(e->get_mode()!=INPUT_MODE) return luaL_error(L,"select-member needs INPUT_MODE");
        e->select_party_member((uint8)luaL_checkinteger(L,2)); lua_pushinteger(L,(int)e->get_mode()); return 1; }
    else if(!strcmp(op,"use-blocked")) { lua_pushinteger(L,b->use_blocked(nscript_get_obj_from_args(L,2))); return 1; } // plan 109i-42 §219m: 0x35A3A's barrier for the object (1 = "Not now!"; test only)
    else if(!strcmp(op,"alt-code")) { g->get_event()->alt_code(luaL_checkstring(L,2)); lua_pushinteger(L,(int)g->get_event()->get_mode()); return 1; } // plan 109i-42 §210: Event::alt_code as the ALT digits give it -> the mode after
    else if(!strcmp(op,"sel-past")) { lua_pushinteger(L,g->get_player()->u6_past); lua_pushboolean(L,g->get_party()->is_in_vehicle()); lua_pushboolean(L,g->get_party()->has_light_source()); return 3; } // plan 112f R4c (test only)
    else if(!strcmp(op,"actor-shown")) { lua_pushboolean(L,g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2))->is_visible()); return 1; } // plan 112f (test only)
    else if(!strcmp(op,"free-head")) { lua_pushinteger(L,b->active()?b->model().actor_free:-1); return 1; } // plan 112e (test only): ds:BDD6
    else if(!strcmp(op,"arma-ghost")) { int a=(int)luaL_checkinteger(L,2); lua_pushboolean(L,b->arma_ghost(a)); lua_pushboolean(L,g->get_actor_manager()->get_actor((uint8)a)->is_visible()); return 2; } // plan 112e (test only): a record with a word on the actor free chain; drawn
    else if(!strcmp(op,"model-actor")) { int a=(int)luaL_checkinteger(L,2); Actor *ac=(a>=0 && a<256)?g->get_actor_manager()->get_actor((uint8)a):NULL; lua_pushinteger(L,(b->active() && ac)?b->model().astat[a]:-1); lua_pushinteger(L,(b->active() && ac)?b->model().flags[a]:-1); lua_pushinteger(L,ac?ac->u6_obj_flags_byte():-1); return 3; } // plan 109i-42 §138: the model's status / flags bytes and nuvie's object flags (read only)
    else if(!strcmp(op,"triple-squares")) { // plan 109i-42 §143b: triple_squares(ax, ay, tx, ty) with the counters given (read only, restored)
        uint16 c0=b->atk_count,i0=b->atk_index; b->atk_count=(uint16)luaL_checkinteger(L,6); b->atk_index=(uint16)luaL_checkinteger(L,7);
        uint16 xs[3],ys[3]; bool ok=b->triple_squares((int)luaL_checkinteger(L,2),(int)luaL_checkinteger(L,3),(uint16)luaL_checkinteger(L,4),(uint16)luaL_checkinteger(L,5),xs,ys);
        b->atk_count=c0; b->atk_index=i0;
        lua_pushboolean(L,ok); for(int i=1;i<3;++i) { lua_pushinteger(L,ok?xs[i]:-1); lua_pushinteger(L,ok?ys[i]:-1); } return 5; }
    else if(!strcmp(op,"atk-counters-set")) { b->atk_count=(uint16)luaL_checkinteger(L,2); b->atk_index=(uint16)luaL_checkinteger(L,3); return 0; } // plan 109i-42 §143b (test only)
    else if(!strcmp(op,"atk-begin")) { b->player_attack_begin(nscript_get_actor_from_args(L,2)); lua_pushinteger(L,b->atk_count); lua_pushinteger(L,b->atk_index); return 2; } // §143b: 0x2D7B5's count (test only)
    else if(!strcmp(op,"attack-name")) { // plan 109i-42 §195 (read only but the query's own sync): the square's 0x15747 record, b6df, terrain tile, its 0x1D0DB text
        int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3); bool ok=false; int dark=0;
        int r=b->active() ? b->spell_target(x,y,b->model().level,0,ok,&dark) : -1;
        int t=(ok && b->active()) ? b->terrain_tile(b->model(),b->model().level,y,x) : -1;
        lua_pushboolean(L,ok); lua_pushinteger(L,r); lua_pushinteger(L,dark); lua_pushinteger(L,t);
        lua_pushstring(L,t>=0 && t<2048 ? g->get_tile_manager()->u6_look_text((uint16)t,MsgScroll::u6_plural) : ""); return 5;
    }
    else if(!strcmp(op,"atk-record")) { lua_pushinteger(L,g->get_player()->u6_attack_record); return 1; } // plan 109i-42 §194: ds:04A7 (read only)
    else if(!strcmp(op,"pick-rec")) { Event *pe=g->get_event(); lua_pushinteger(L,pe->u6_pick_rec); lua_pushinteger(L,pe->u6_pick_x); lua_pushinteger(L,pe->u6_pick_y); lua_pushinteger(L,pe->u6_pick_dark); return 4; } // plan 109 S14a: also B6AF / B6B1 / B6DF // plan 109i-42 §244: ds:B6B3 (read only)
    else if(!strcmp(op,"atk-counters")) { lua_pushinteger(L,b->atk_count); lua_pushinteger(L,b->atk_index); return 2; } // plan 109i-42 §143b (read only)
    else if(!strcmp(op,"actor-status-get")) { Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); lua_pushinteger(L,a?a->u6_status_byte():-1); return 1; } // plan 109i-40d2a
    else if(!strcmp(op,"render-badbinding") || !strcmp(op,"render-badidle"))
    {
        Obj *o=nscript_get_obj_from_args(L,2);
        if(!o || o->obj_n!=0x7B) return luaL_error(L,"renderer fixture needs 0x7B object");
        if(!b->selftest_render_binding(o,false)) return luaL_error(L,"renderer fixture has no removable binding");
        if(!strcmp(op,"render-badidle"))
        {
            bool was=g->anims_paused();
            if(was) g->unpause_anims();
            uint16 x,y; g->get_map_window()->u6_effect_centre(x,y);
            b->idle_step(x,y);
            if(was) g->pause_anims();
        }
        else render_ok=b->effect_render();
        if(!b->selftest_render_binding(o,true)) return luaL_error(L,"renderer fixture binding restore failed");
    }
    else if(!strcmp(op,"weight-object"))
    {
        Obj *o=nscript_get_obj_from_args(L,2);if(!o) return luaL_error(L,"missing weight fixture object");
        ObjManager *om=g->get_obj_manager();int r=b->obj_record(o);
        lua_newtable(L);
        lua_pushinteger(L,om->u6_obj_weight_int(o,false));lua_setfield(L,-2,"own");
        lua_pushinteger(L,om->u6_obj_weight_int(o,true));lua_setfield(L,-2,"full");
        lua_pushinteger(L,o->qty);lua_setfield(L,-2,"qty");
        lua_pushinteger(L,o->quality);lua_setfield(L,-2,"quality");
        lua_pushinteger(L,r>=0x100 && b->record_obj(r)==o ? b->model().qty[r] : -1);lua_setfield(L,-2,"model_qty");
        return 1;
    }
    else if(!strcmp(op,"weight-cancarry"))
    {
        lua_Number input=luaL_checknumber(L,2);
        if(!(input>=0 && input<(lua_Number)0x100000000ULL)) return luaL_error(L,"bad CANCARRY fixture operand");
        uint32 id=(uint32)input;
        if((lua_Number)id!=input) return luaL_error(L,"CANCARRY fixture operand must be an integer");
        int current=luaL_optinteger(L,3,-1);
        if(current < -1 || current > 255) return luaL_error(L,"bad CANCARRY fixture NPC");
        Converse *owner=g->get_converse();bool started=false;
        if(current>=0)
        {
            if(g->get_game_type()!=NUVIE_GAME_U6 || g->is_new_style()
                || g->get_converse_gump_type()!=CONVERSE_GUMP_DEFAULT
                || g->get_event()->get_mode()!=MOVE_MODE || owner->running()
                || g->user_paused() || g->get_gui()->get_block_input() || g->get_view_manager()->selftest_gumps())
                return luaL_error(L,"CANCARRY NPC fixture needs an idle classic conversation UI");
            if(!owner->start((uint8)current)) return luaL_error(L,"CANCARRY fixture conversation start failed");
            started=true;
        }
        class CarryProbe : public ConverseInterpret
        {
        public:
            CarryProbe(Converse *owner) : ConverseInterpret(owner) {}
            bool run(uint32 id, converse_value &result)
            {
                stack<converse_typed_value> operands;
                converse_typed_value v={U6OP_VAR,(converse_value)id};operands.push(v);
                v.val=U6OP_CANCARRY;operands.push(v);
                if(!evop(operands) || operands.size()!=1) return false;
                result=operands.top().val;return true;
            }
        };
        converse_value result=0;bool good;
        { CarryProbe probe(owner);good=probe.run(id,result); }
        if(started)
        {
            owner->stop();
            if(owner->running() || g->user_paused() || g->get_gui()->get_block_input()
                || g->get_event()->get_mode()!=MOVE_MODE)
                return luaL_error(L,"CANCARRY fixture conversation did not close cleanly");
        }
        if(!good) return luaL_error(L,"CANCARRY fixture evaluation failed");
        lua_pushinteger(L,(sint32)result);lua_pushboolean(L,!owner->running());return 2;
    }
    else if(!strcmp(op,"weight-state"))
    {
        int id=luaL_checkinteger(L,2);if(id<0 || id>255) return luaL_error(L,"bad weight fixture actor");
        Actor *a=g->get_actor_manager()->get_actor((uint8)id);
        uint32 native_load=0, model_load=0;int native_ready=0, model_ready=0;
        U6LList *inv=a->get_inventory_list();
        for(U6Link *p=inv ? inv->start() : NULL;p;p=p->next)
        {
            Obj *o=(Obj *)p->data;int r=b->obj_record(o);
            bool n=o->is_readied(), m=b->active() && r>=0x100 && b->record_obj(r)==o
                && b->model().objw[r] ? (b->model().flags[r]&0x18)==0x18 : n;
            uint32 raw=g->get_obj_manager()->get_obj_weight_unscaled(o->obj_n);
            uint32 full=g->get_obj_manager()->u6_obj_weight_int(o,true);
            native_load+=n ? raw : full;model_load+=m ? raw : full;
            native_ready+=n;model_ready+=m;
        }
        lua_newtable(L);
        lua_pushinteger(L,a->u6_inventory_load_int());lua_setfield(L,-2,"load");
        lua_pushinteger(L,native_load);lua_setfield(L,-2,"native_load");
        lua_pushinteger(L,model_load);lua_setfield(L,-2,"model_load");
        lua_pushinteger(L,native_ready);lua_setfield(L,-2,"native_ready");
        lua_pushinteger(L,model_ready);lua_setfield(L,-2,"model_ready");
        uint16 e6f4,e6f7;char es[16],is[16];
        a->u6_inventory_sums(&e6f4,&e6f7); // plan 109i10c weight-display: the status view's sums and strings
        lua_pushinteger(L,e6f4);lua_setfield(L,-2,"e6f4");
        lua_pushinteger(L,e6f7);lua_setfield(L,-2,"e6f7");
        if(g->get_view_manager()->u6_weight_strings(a,es,is,sizeof(es)))
        {
            lua_pushstring(L,es);lua_setfield(L,-2,"e_string");
            lua_pushstring(L,is);lua_setfield(L,-2,"i_string");
        }
        return 1;
    }
    else if(!strcmp(op,"readied-state"))
    {
        int id=luaL_checkinteger(L,2);if(id<0 || id>255) return luaL_error(L,"bad readied fixture actor");
        Actor *a=g->get_actor_manager()->get_actor((uint8)id);
        lua_newtable(L);
        lua_pushinteger(L,static_cast<U6Actor *>(a)->u6_selftest_light_sources());lua_setfield(L,-2,"light_sources");
        lua_pushinteger(L,static_cast<U6Actor *>(a)->u6_selftest_readied_armor());lua_setfield(L,-2,"armor");
        lua_pushinteger(L,a->get_light_level());lua_setfield(L,-2,"light_level");
        lua_pushboolean(L,g->get_party()->has_light_source());lua_setfield(L,-2,"party_light");
        lua_newtable(L);
        for(int i=0;i<ACTOR_MAX_READIED_OBJECTS;++i)
        {
            Obj *o=a->inventory_get_readied_object(i);
            lua_pushinteger(L,o ? o->quality : -1);lua_rawseti(L,-2,i);
        }
        lua_setfield(L,-2,"slot_quality");
        return 1;
    }
    else if(!strcmp(op,"record")) { lua_pushinteger(L,b->obj_record(nscript_get_obj_from_args(L,2))); return 1; }
    else if(!strcmp(op,"inv-cell")) { // plan 109 S14c (test only, read-only): the inventory cursor's area, x, y, shown count
        InventoryView *iv=g->get_view_manager()->get_inventory_view(); int ar, cx, cy; iv->u6_cursor_cell(ar, cx, cy);
        lua_pushinteger(L,ar); lua_pushinteger(L,cx); lua_pushinteger(L,cy); lua_pushinteger(L,(int)iv->get_inventory_widget()->u6_shown_count()); return 4; }
    else if(!strcmp(op,"inv-row")) { lua_pushinteger(L,g->get_view_manager()->get_inventory_view()->get_inventory_widget()->u6_row_offset()); return 1; } // S14c (test only)
    else if(!strcmp(op,"select-raw")) { // plan 109 S15e (test only): ds:2C54 = the actor's slot, no worktype / centre (Player::u6_select_raw)
        Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); if(a) g->get_player()->u6_select_raw(a);
        lua_pushboolean(L, a != NULL); return 1; }
    else if(!strcmp(op,"pick-seed")) { // plan 109 S14a (test only): B6B3 / B6AF / B6B1 / B6DF fixture values
        Event *pe=g->get_event(); pe->u6_pick_rec=luaL_checkinteger(L,2); pe->u6_pick_x=luaL_checkinteger(L,3); pe->u6_pick_y=luaL_checkinteger(L,4); pe->u6_pick_dark=luaL_checkinteger(L,5); return 0; }
    else if(!strcmp(op,"converse-cd")) { // plan 109 S8a (test only): the conversation's worktype opcode 0xCD on actor a, value v
        Actor *ca = Game::get_game()->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2));
        if(ca) ConverseInterpret::u6_op_worktype(ca, (uint32)luaL_checkinteger(L,3));
        lua_pushboolean(L, ca != NULL); return 1;
    }
    else if(!strcmp(op,"freel-probe")) { // plan 109 free L F4 (test only, a copy of the model): the free records before the
        // junction L (d0), then a block read of d0 + 5 map records on row 360 (sorting after record 0 at the castle
        // centre) - its free_collide and merge_hang (the original's 0x1C2AF never ends there)
        U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active() || br->model().free_link < 0) return 0;
        std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(br->model()));
        int d=0; for(int i=t->obj_free; i>=0 && i<U6ObjList::N && i!=t->free_link && d<=U6ObjList::N; i=t->nxt[i]) d++;
        std::vector<U6ObjList::Rec8> recs(d+5);
        for(int k=0;k<d+5;k++) { int x=300+(k%40), y=360+k/40; int loc=x|y<<10; U6ObjList::Rec8 &r=recs[k];
            r.b[0]=0; r.b[1]=loc&0xFF; r.b[2]=(loc>>8)&0xFF; r.b[3]=(loc>>16)&0xFF; r.b[4]=0x58; r.b[5]=0; r.b[6]=1; r.b[7]=0; }
        t->load_merge(recs);
        // plan 109 F4a/F4c stage 1: the kinds handed out (0 free, 1 L, 2 actor, 3 object, 4 end) and the first non-free
        int kinds[5]={0,0,0,0,0}, first_rec=-1, first_kind=-1;
        for(size_t q=0;q+2<t->alloc_log.size();q+=3) { int kk=t->alloc_log[q+2]; if(kk>=0&&kk<5) kinds[kk]++; if(kk!=0&&first_kind<0) { first_kind=kk; first_rec=t->alloc_log[q+1]; } }
        lua_pushinteger(L,d); lua_pushinteger(L,t->free_collide); lua_pushinteger(L,t->merge_hang);
        char kb[96]; snprintf(kb,sizeof(kb),"free %d L %d actor %d object %d end %d first %d:%d",kinds[0],kinds[1],kinds[2],kinds[3],kinds[4],first_rec,first_kind);
        lua_pushstring(L,kb); return 4; }
    else if(!strcmp(op,"player-level")) { // plan 109 S15b-2d (test only): Player::get_location_level and the actor's z
        lua_pushinteger(L, g->get_player()->get_location_level()); lua_pushinteger(L, g->get_player()->get_actor()->get_z()); return 2; }
    else if(!strcmp(op,"stale-count")) { // plan 109 S7e restore (test only): object records outside the main list with a
        // nonzero word (0x1CFDD keeps the payload of records a reload does not reach) and the first of them
        U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active()) return 0;
        std::vector<char> lv = br->model().live_set(); int n=0, first=-1;
        for(int r=0x101;r<U6ObjList::N;r++) if(!lv[r] && br->model().objw[r]!=0) { n++; if(first<0) first=r; }
        lua_pushinteger(L,n); lua_pushinteger(L,first); return 2; }
    else if(!strcmp(op,"f4c-rec")) { // plan 109 F4c-2a (test only): actor record r in the model - flags, word, quantity,
        // position, reachable from nxt[0x100], cut, the model's taken record, and whether the consumed object is unbound
        int r=luaL_checkinteger(L,2); U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active() || r < 0 || r >= 0x100) return 0;
        const U6ObjList::Mem &mm = br->model();
        char e[240]; snprintf(e,sizeof(e),"flags %02x word %04x qty %d at %d,%d,%d reachable %d cut %d taken %d consumed %d",
            mm.flags[r]&0xFF, mm.objw[r]&0xFFFF, mm.qty[r]&0xFFFF, mm.X(r), mm.Y(r), mm.Z(r), (int)mm.reachable(r),
            (int)(!mm.dropped.empty() && mm.dropped[r]), mm.f4c_taken, (int)(br->f4c_consumed && br->obj_record(br->f4c_consumed) < 0));
        if(br->f4c_contained.count(r) && br->f4c_contained[r])   // plan 109 §384: the block's object (representation A)
            snprintf(e+strlen(e),sizeof(e)-strlen(e)," cobj %x:%d", br->f4c_contained[r]->obj_n, br->f4c_contained[r]->frame_n);
        lua_pushstring(L,e); return 1; }
    else if(!strcmp(op,"body-attach")) { // plan 109 §391 (test only): an on-map object into actor k's body list
        int k=luaL_checkinteger(L,2); Obj *o=nscript_get_obj_from_args(L,3);
        Actor *ak = k >= 1 && k < 0x100 ? g->get_actor_manager()->get_actor((uint8)k) : NULL;
        if(!ak || !o || !o->is_on_map()) { lua_pushboolean(L,0); return 1; }
        ak->add_surrounding_obj(o); lua_pushboolean(L,1); return 1; }
    else if(!strcmp(op,"egg-scan")) { // plan 109 §389 (test only): the egg selection 0x36D4E at x, y on the current level
        int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3); U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active()) { lua_pushboolean(L,0); return 1; }
        g->get_egg_manager()->spawn_eggs((uint16)x,(uint16)y,(uint8)br->model().level,false);
        lua_pushboolean(L,1); return 1; }
    else if(!strcmp(op,"f4e-ds")) { // plan 109 §427 (test only): the 0x100 bytes a worktype pointer W:0008 would give from the live
        // model's tables in the reference environment's data segment - hex, or false with the reason
        int w=luaL_checkinteger(L,2); U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active()) { lua_pushboolean(L,0); return 1; }
        U6ObjListBridge::f4e_ds_image(br->model(), br->f4e_ds, br->f4e_ds_known);
        U6ObjListBridge::f4e_win_image(br->model(), br->f4e_win, br->f4e_win_known); // plan 109 §436 (the live model's window as it stands)
        if(lua_gettop(L) >= 3 && lua_toboolean(L,3)) { // plan 109 §428: fill the OBJLIST-copied bytes from a pattern (1: low byte of the offset, 2: its high byte)
            const int pk = lua_tointeger(L,3);
            std::vector<unsigned char> pat(0x1C73); for(size_t i = 0; i < pat.size(); i++) pat[i] = (unsigned char)(pk == 2 ? (i >> 8) : (i & 0xFF));
            br->f4e_ds_from_objlist(&pat[0], pat.size());
            br->f4e_heap_from_objlist(&pat[0], pat.size(), &pat[0x11F1]); } // plan 109 §433: the worktype block from the same pattern
        else br->f4e_heap_ok = false;
        br->f4e_w = w & 0xFFFF;
        uint8 ob[0x100]; std::string why;
        if(!br->f4e_worktype_bytes(ob, why)) { lua_pushboolean(L,0); lua_pushstring(L, why.c_str()); return 2; }
        if(br->f4e_wt_late) { lua_pushboolean(L,0); lua_pushstring(L, "late: bytes from OBJLIST not filled"); return 2; }
        std::string hx; char e[4];
        for(int k = 0; k < 0x100; k++) { snprintf(e, sizeof(e), "%02x", ob[k]); hx += e; }
        lua_pushstring(L, hx.c_str()); return 1; }
    else if(!strcmp(op,"cut-nopred")) { // plan 109 §409 (test only): the first actor (from the given number on) whose map
        // record is cut out of the main list and has no list predecessor (0x1AB25 fails); nothing when there is none
        int from=lua_gettop(L) >= 2 ? luaL_checkinteger(L,2) : 1; U6ObjListBridge *br=U6ObjListBridge::get();
        for(int i = from < 1 ? 1 : from; br->active() && i < 0x100; i++)
            if(br->cut_no_pred(g->get_actor_manager()->get_actor((uint8)i))) { lua_pushinteger(L, i); return 1; }
        return 0; }
    else if(!strcmp(op,"f4c-children")) { // plan 109 §394 (test only): record r's children as 0x19D00 / 0x19D59 walk them -
        // "rec:flags:word:engine-loc(parent actor / container type)" each; "?" when no nuvie object is bound
        int r=luaL_checkinteger(L,2); U6ObjListBridge *br=U6ObjListBridge::get(); std::string s;
        if(!br->active() || r < 0 || r >= U6ObjList::N) { lua_pushboolean(L,0); return 1; }
        const U6ObjList::Mem &mm = br->model(); int n = 0;
        for(int c = mm.first_child(r); c >= 0 && n < 64; c = mm.next_child(r, c), n++)
        {
            char b[96]; Obj *o = br->record_obj(c);
            if(o) snprintf(b,sizeof(b),"%d:%02x:%04x:%d(%d) ", c, mm.flags[c], mm.objw[c], (int)o->get_engine_loc(),
                           o->is_in_inventory(false) ? (int)o->get_actor_holding_obj()->get_actor_num() : o->is_in_container() ? (int)o->get_container_obj()->obj_n : -1);
            else snprintf(b,sizeof(b),"%d:%02x:%04x:? ", c, mm.flags[c], mm.objw[c]);
            s += b;
        }
        lua_pushstring(L, s.c_str()); return 1; }
    else if(!strcmp(op,"f4c-flag")) { // plan 109 §393 (test only): set bits (0x02 / 0x04 / 0x40) in an F4c-1 A record's flags byte;
        // returns the byte and the block object's status after
        int r=luaL_checkinteger(L,2), v=luaL_checkinteger(L,3); U6ObjListBridge *br=U6ObjListBridge::get();
        Actor *ar = r >= 1 && r < 0x100 ? g->get_actor_manager()->get_actor((uint8)r) : NULL;
        if(!br->active() || !ar || br->f4c_a_flags(ar) < 0) { lua_pushboolean(L,0); return 1; }
        if(v) br->f4c_a_flags_write(ar, 0, v);
        lua_pushinteger(L, br->model().flags[r]); lua_pushinteger(L, br->f4c_contained[r]->status); return 2; }
    else if(!strcmp(op,"f4c-b3")) { // plan 109 §383 (test only): the byte 3 of a contained member record (F4c-1 A) in the
        // model - the residue a write-out left there (0x1BA62's [bp-4]); only for such a record
        int r=luaL_checkinteger(L,2), v=luaL_checkinteger(L,3); U6ObjListBridge *br=U6ObjListBridge::get();
        Actor *ar = r >= 1 && r < 0x100 ? g->get_actor_manager()->get_actor((uint8)r) : NULL;
        int aw, af; bool ab, ac;
        if(!br->active() || !ar || !br->f4c_a_info(ar, &aw, &af, &ab, &ac)) { lua_pushboolean(L,0); return 1; }
        br->model().pos[3 * r + 2] = (uint8)v;
        lua_pushboolean(L,1); return 1; }
    else if(!strcmp(op,"f4a-rec")) { // plan 109 F4a-1c (test only): record r's nuvie object - bound, its location kind,
        // held by the F4a holder, cut
        int r=luaL_checkinteger(L,2); U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active() || r < 0 || r >= U6ObjList::N) return 0;
        Obj *o = br->record_obj(r);
        lua_pushboolean(L, o != NULL); lua_pushinteger(L, o ? o->get_engine_loc() : -1);
        lua_pushboolean(L, o && br->f4a_holder && o->get_engine_loc() == OBJ_LOC_CONT && o->get_container_obj() == br->f4a_holder);
        lua_pushboolean(L, !br->model().dropped.empty() && br->model().dropped[r]); return 4; }
    else if(!strcmp(op,"live-create")) { // plan 109 F4a (test only): n creates of a temporary type-0x58 object at x, y on the
        // live model and nuvie as 0x1A867 (EggManager's create_map form, inside an egg transaction); returns the last record
        int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3), n=luaL_optinteger(L,4,1); U6ObjListBridge *br=U6ObjListBridge::get();
        const int tp=luaL_optinteger(L,5,0x58);              // (plan 109 §383: another type, e.g. a poison field 0x13E)
        const int qw=luaL_optinteger(L,6,1);                  // (plan 112j: the quantity word)
        if(!br->active()) return 0;
        int z=br->model().level, last=-1, k=0;
        br->txn_begin(U6OL_EGG);
        for(;k<n && br->active();k++) {
            Obj *o = new Obj(); o->obj_n = tp; o->frame_n = 0; o->x = x; o->y = y; o->z = z; o->qty = qw & 0xFF; o->quality = qw >> 8; o->status = OBJ_STATUS_TEMPORARY;
            g->get_obj_manager()->add_obj(o,OBJ_ADD_TOP);
            br->mirror_create_on_map(o,z,y,x,qw,0,tp);
            last = br->active() ? br->obj_record(o) : -1; }
        br->txn_end();
        lua_pushinteger(L,k); lua_pushinteger(L,last); lua_pushboolean(L,br->active()); return 3; }
    else if(!strcmp(op,"live-keep")) { // plan 112j (test only): record r and its object are no longer temporary (as a map's egg)
        int r=luaL_checkinteger(L,2); U6ObjListBridge *br=U6ObjListBridge::get(); Obj *o = br->active() ? br->record_obj(r) : NULL;
        if(br->active() && r>=0 && r<0x100) { g->get_actor_manager()->get_actor((uint8)r)->set_obj_flag(5,false); br->selftest_keep(r); return 0; }   // (plan 112k: an actor)
        if(!o) return 0;
        if(o->status & OBJ_STATUS_TEMPORARY) { g->get_obj_manager()->temp_obj_list_remove(o); o->status &= ~OBJ_STATUS_TEMPORARY; }
        br->selftest_keep(r); lua_pushboolean(L,br->active()); return 1; }
    else if(!strcmp(op,"live-create-in")) { // plan 112h (test only): a thing of type tp created inside record p's object as 0x1A968
        int p=luaL_checkinteger(L,2), tp=luaL_checkinteger(L,3); U6ObjListBridge *br=U6ObjListBridge::get();
        Obj *po = br->active() ? br->record_obj(p) : NULL; if(!po) return 0;
        const int qw=luaL_optinteger(L,4,1);                  // (plan 112j: the quantity word)
        Obj *o = new Obj(); o->obj_n = tp; o->qty = qw & 0xFF; o->quality = qw >> 8; o->status = OBJ_STATUS_TEMPORARY;
        br->txn_begin(U6OL_EGG);
        po->make_container(); po->container->addAtPos(0,o); o->set_in_container(po);
        br->mirror_create_in(o,po,qw,8,tp);
        br->txn_end();
        lua_pushinteger(L,br->active()?br->obj_record(o):-1); return 1; }
    else if(!strcmp(op,"noslot-move")) { lua_pushinteger(L,U6ObjListBridge::get()->no_slot_can_move(luaL_checkinteger(L,2),luaL_checkinteger(L,3))); return 1; } // plan 112n (test only): 0x25D7F for record -1
    else if(!strcmp(op,"noobj-next")) { const int k=luaL_optinteger(L,2,0); if(k) U6ObjListBridge::get()->test_noobj_actor = k; else U6ObjListBridge::get()->test_noobj = true; return 0; } // plan 112n (test only)
    else if(!strcmp(op,"cut-record")) { lua_pushinteger(L,U6ObjListBridge::get()->selftest_cut(luaL_checkinteger(L,2))); return 1; } // plan 112i (test only)
    else if(!strcmp(op,"cut-none")) { lua_pushboolean(L,b->selftest_cut_none()); return 1; } // plan 112k R7 (test only): cut-record's mark off when nothing is cut any more
    else if(!strcmp(op,"rec-state")) { // plan 112k R7 (test only, read-only): record r in the main list, cut, bound, on the free chain; the free head, its count, the stand-ins
        const int r=luaL_checkinteger(L,2); if(!b->active()) return 0; const U6ObjList::Mem &mm=b->model();
        lua_pushboolean(L,mm.reachable(r)); lua_pushboolean(L,b->record_cut(r)); lua_pushboolean(L,b->record_obj(r)!=NULL); lua_pushboolean(L,mm.on_free_chain(r));
        lua_pushinteger(L,mm.obj_free); lua_pushinteger(L,mm.obj_free_n); lua_pushinteger(L,b->selftest_stand_ins()); return 7; }
    else if(!strcmp(op,"cut-sweep")) { lua_pushstring(L,b->selftest_cut_sweep().c_str()); return 1; } // plan 112l (test only, read-only)
    else if(!strcmp(op,"keg-sweep")) { lua_pushstring(L,b->selftest_keg_sweep().c_str()); return 1; } // plan 112j (test only, read-only)
    else if(!strcmp(op,"set-free-head")) { lua_pushboolean(L,b->selftest_free_head(luaL_checkinteger(L,2),luaL_optinteger(L,3,-2))); return 1; } // plan 112p (test only): the free chain comes to record r
    else if(!strcmp(op,"shared-search")) { b->selftest_shared(luaL_checkinteger(L,2),luaL_checkinteger(L,3),luaL_checkinteger(L,4),luaL_checkinteger(L,5),luaL_checkinteger(L,6)); return 0; } // plan 112r (test only, on copies)
    else if(!strcmp(op,"actor-tail")) { lua_pushboolean(L,b->selftest_actor_tail(luaL_checkinteger(L,2))); return 1; } // plan 112r (test only): actor record r as the actor free chain's last one
    else if(!strcmp(op,"free-link")) { lua_pushboolean(L,b->selftest_free_link(luaL_checkinteger(L,2),luaL_checkinteger(L,3))); return 1; } // plan 112r (test only)
    else if(!strcmp(op,"slime-in")) { lua_pushinteger(L,b->selftest_slime_in(luaL_checkinteger(L,2),luaL_checkinteger(L,3))); return 1; } // plan 112p (test only)
    else if(!strcmp(op,"actor-kind")) { // plan 112p (test only, read-only): actor a's record - 'A' a contained thing, 'B' a map thing, 'S' a slime with the bit, '-'; its thing's type and location
        const int a=luaL_checkinteger(L,2); Obj *o=b->thing_of(a);
        lua_pushstring(L,b->f4c_slime.count(a)?"S":o?"A":b->f4c_actors.count(a)?"B":"-"); lua_pushinteger(L,o?o->obj_n:-1); lua_pushinteger(L,o?(int)o->get_engine_loc():-1); return 3; }
    else if(!strcmp(op,"actor-head")) { lua_pushboolean(L,b->selftest_actor_head(luaL_checkinteger(L,2))); return 1; } // plan 112r (test only): the actor free chain comes to record r
    else if(!strcmp(op,"dig-hole")) { // plan 112r (test only): the hole U6UseCode::use_shovel digs at (0x2C3, 0x343), wherever the digger is
        const int res=b->shovel_dig(0x2C3,0x343,0,0,0,0); Obj *h=NULL; if(b->active() && !b->dig_no_record()) { h=new Obj(); h->obj_n=OBJ_U6_HOLE; h->x=0x2C3; h->y=0x343; h->z=0; h->quality=0x13; h->qty=0; h->status=OBJ_STATUS_TEMPORARY; g->get_obj_manager()->add_obj(h,OBJ_ADD_TOP); }
        b->dig_end(h); lua_pushinteger(L,res); lua_pushinteger(L,h?b->obj_record(h):-1); return 2; }
    else if(!strcmp(op,"omon-tables")) { fprintf(stderr,"SELFTEST TAB %s %s\n",luaL_checkstring(L,2),b->selftest_omon_tables().c_str()); return 0; } // plan 112r (test only, read-only): the per-actor tables, the window, the blocks after ds:3544
    else if(!strcmp(op,"roster-bytes")) { // plan 113k (test only, read-only): ds:3533..3542
        std::string s; char e[4]; for(int i=0;i<16;i++) { snprintf(e,sizeof(e),"%02x",g->get_party()->u6_raw_roster()[i]); s+=e; } snprintf(e,sizeof(e),"%02x",b->ds_get(0x3543)&0xFF); s+=e; lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"tab-put")) { b->tab_put(0,luaL_checkinteger(L,2),luaL_checkinteger(L,3)); return 0; } // plan 113l (test only): a worktype byte
    else if(!strcmp(op,"tab-bytes")) { // plan 113l (test only, read-only): the 256 worktypes through the pointer as it is, the idle counter of the shown frame
        std::string s; char e[8]; for(int i=0;i<256;i++) { snprintf(e,sizeof(e),"%02x",b->tab_get(0,i)&0xFF); s+=e; } snprintf(e,sizeof(e)," %u",b->effect_idle_counter()); s+=e;
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"screen-n")) { lua_pushboolean(L,g->get_map_window()->u6_effect_screen(luaL_checkinteger(L,2))); return 1; } // plan 113l (test only): 0x1297E(n)
    else if(!strcmp(op,"solo-raw")) { g->get_party()->u6_solo_mode((int)luaL_checkinteger(L,2)); g->get_player()->set_mapwindow_centered(true); return 0; } // plan 113l (test only): the solo key's writes
    else if(!strcmp(op,"select-bytes")) { // plan 113l (test only): ds:2C54, 2CC3, 2CC4 (set with an argument), the centre 2C56 / 2C58 / 2C5A
        Party *pa=g->get_party(); if(lua_gettop(L)>=2) pa->u6_set_saved_worktype((uint8)luaL_checkinteger(L,2));
        uint16 cx,cy; g->get_map_window()->u6_effect_centre(cx,cy); char t[80];
        snprintf(t,sizeof(t),"%d %d %d %d %d %d",g->get_player()->u6_cast_win ? g->get_player()->u6_cast_sel : g->get_player()->u6_past_count() ? g->get_player()->u6_past : g->get_player()->u6_aboard() ? (int)pa->u6_count() : (int)g->get_player()->u6_selected_slot(),(int)(uint8)g->get_player()->u6_solo_member(),(int)pa->u6_saved_worktype(),cx,cy,b->model().level);
        lua_pushstring(L,t); return 1; }
    else if(!strcmp(op,"panel-refresh")) { g->get_view_manager()->u6_set_033a(); g->get_view_manager()->u6_panel_refresh(); return 0; } // plan 113n (test only): 033A = 1, 0x13A67
    else if(!strcmp(op,"panel-time")) { // plan 113n (test only): the clock's hour, day, month, the eclipse's timer; the moons of it
        GameClock *c=g->get_clock(); const int h=(int)luaL_checkinteger(L,2),d=(int)luaL_checkinteger(L,3); c->u6_poke_time((uint8)h,(uint8)d,(uint8)luaL_checkinteger(L,4),(int)luaL_optinteger(L,7,-1));
        c->set_timer(GAMECLOCK_TIMER_U6_ECLIPSE,(uint8)luaL_checkinteger(L,5)); if(lua_toboolean(L,6)) b->moon_update(d,h); return 0; }
    else if(!strcmp(op,"panel-scroll")) { g->get_view_manager()->get_party_view()->u6_raw_scroll((int)luaL_checkinteger(L,2)); return 0; } // plan 113n (test only): ds:07CC
    else if(!strcmp(op,"panel-state")) { lua_pushstring(L,b->panel_state(lua_toboolean(L,2)).c_str()); return 1; } // plan 113n (test only, read-only)
    else if(!strcmp(op,"ebbe-dec")) { lua_pushboolean(L,b->ebbe_dec((int)luaL_checkinteger(L,2))); return 1; } // plan 115a (test only): a cast's 0x21827
    else if(!strcmp(op,"gui-menu")) { g->get_event()->gameMenuDialog(); lua_pushboolean(L,g->get_gui()->get_locked_widget()!=NULL); return 1; } // plan 136 f (test only)
    else if(!strcmp(op,"gui-quit")) { g->get_event()->quitDialog(); lua_pushboolean(L,g->get_gui()->get_locked_widget()!=NULL); return 1; } // plan 136 f (test only)
    else if(!strcmp(op,"gui-mouse")) { // plan 136 f (test only): a press ([4] true) or release of the left button for the open dialog; its answer (-1: no dialog)
        GUI_Widget *w=g->get_gui()->get_locked_widget(); if(!w) { lua_pushinteger(L,-1); return 1; }
        SDL_Event ev; memset(&ev,0,sizeof(ev)); ev.type=lua_toboolean(L,4)?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP; ev.button.button=SDL_BUTTON_LEFT;
        ev.button.x=luaL_checkinteger(L,2)+g->get_game_x_offset(); ev.button.y=luaL_checkinteger(L,3)+g->get_game_y_offset(); lua_pushinteger(L,(int)w->HandleEvent(&ev)); return 1; }
    else if(!strcmp(op,"gui-notice")) { new TextEffect(luaL_checkstring(L,2)); g->get_map_window()->get_anim_manager()->update(); return 0; } // plan 136 f (test only)
    else if(!strcmp(op,"gui-newbar")) { // plan 136 f (test only): the command bar of the new style with a chosen command
        if(!g->get_new_command_bar()) g->init_new_command_bar();
        CommandBar *bar=g->get_new_command_bar(); if(!bar) { lua_pushboolean(L,0); return 1; }
        bar->Show(); SDL_Keysym k; memset(&k,0,sizeof(k)); k.sym=SDLK_RIGHT; k.scancode=SDL_GetScancodeFromKey(SDLK_RIGHT); for(int i=luaL_optinteger(L,2,0); i>0; i--) ((GUI_Widget *)bar)->KeyDown(k);
        lua_pushboolean(L,1); return 1; }
    else if(!strcmp(op,"gui-shot")) { // plan 136 f (test only): a full frame, 320 x 200, five bits of each colour
        g->get_gui()->force_full_redraw(); g->get_gui()->Display(); SDL_Surface *sf=g->get_screen()->get_sdl_surface(); std::string s; char e[5];
        for(int y=0;y<200;y++) for(int x=0;x<320;x++) { const int bpp=sf->format->BytesPerPixel; const Uint8 *q=(const Uint8 *)sf->pixels+(y+g->get_game_y_offset())*sf->pitch+(x+g->get_game_x_offset())*bpp;
            Uint32 v=0; memcpy(&v,q,bpp); Uint8 r,gg,bb; SDL_GetRGB(v,sf->format,&r,&gg,&bb); snprintf(e,sizeof(e),"%04x",(r>>3)<<10|(gg>>3)<<5|bb>>3); s+=e; }
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"screen-index")) { // plan 115a (test only): the screen's palette indices, 320 x 200; [2] true: a frame first
        if(lua_toboolean(L,2)) g->get_gui()->Display();
        std::string s; char e[4]; Screen *sc=g->get_screen(); for(int y=0;y<200;y++) for(int x=0;x<320;x++) { snprintf(e,sizeof(e),"%02x",sc->u6_index_at((uint16)(x+g->get_game_x_offset()),(uint16)(y+g->get_game_y_offset()))&0xFF); s+=e; }
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"past-bytes")) { // plan 115a (test only, read-only): n bytes from ds:a past the segment's variables (U6PastDS.h; "--": not known)
        std::string s; char e[12]; const int a=luaL_checkinteger(L,2),n=luaL_checkinteger(L,3); for(int i=0;i<n;i++) { const int v=U6PastDS::read((uint16)(a+i),false); if(v<0) s+="--"; else { snprintf(e,sizeof(e),"%02x",v); s+=e; } }
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"peer-start")) { MapCoord c=g->get_player()->get_actor()->get_location(); new PeerEffect(c.x,c.y,c.z); return 0; } // plan 115a (test only)
    else if(!strcmp(op,"stray-song")) { std::string s; char e[16]; U6MusicDriver::Stray &t=U6MusicDriver::stray(); snprintf(e,sizeof(e),"%d:",(int)t.song); s=e; for(int i=0;i<U6MusicDriver::Stray::N;i++) { snprintf(e,sizeof(e)," %d",(int)t.v[i]); s+=e; } { std::lock_guard<std::mutex> lk(t.lock); snprintf(e,sizeof(e)," after %d",(int)t.after.size()); s+=e; for(size_t i=0x3150;i<0x3160&&i<t.after.size();i++) { snprintf(e,sizeof(e),"%s%02x",i==0x3150?" ":"",t.after[i]); s+=e; } } lua_pushstring(L,s.c_str()); return 1; } // plan 115a (test only, read-only)
    else if(!strcmp(op,"win-bytes")) { lua_pushstring(L,b->win_bytes().c_str()); return 1; } // plan 113p (test only, read-only)
    else if(!strcmp(op,"ds-bytes")) { // plan 113l (test only, read-only): n bytes from ds:a ("--": not known)
        std::string s; char e[4]; const int a=luaL_checkinteger(L,2),n=luaL_checkinteger(L,3); for(int i=0;i<n;i++) { const int v=b->ds_get(a+i); if(v<0) s+="--"; else { snprintf(e,sizeof(e),"%02x",v&0xFF); s+=e; } }
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"ref-bytes")) { // plan 113s (test only, read-only): n bytes of the reference environment's memory from a linear address ("--": not known)
        std::string s; char e[4]; const long a=(long)luaL_checkinteger(L,2); const int n=luaL_checkinteger(L,3); for(int i=0;i<n;i++) { const int v=b->ref_peek(a+i); if(v<0) s+="--"; else { snprintf(e,sizeof(e),"%02x",v&0xFF); s+=e; } }
        lua_pushstring(L,s.c_str()); return 1; }
    else if(!strcmp(op,"ref-poke")) { lua_pushboolean(L,b->selftest_ref_poke((long)luaL_checkinteger(L,2),luaL_checkinteger(L,3))); return 1; } // plan 113s S3c-2c (test only)
    else if(!strcmp(op,"tile-data")) { const Tile *t=g->get_tile_manager()->get_tile(luaL_checkinteger(L,2)); std::string h; char e[4]; for(int i=0;i<256;i++) { snprintf(e,sizeof(e),"%02x",t->data[i]); h+=e; } lua_pushstring(L,h.c_str()); return 1; } // (test only)
    else if(!strcmp(op,"alcohol")) { g->get_player()->add_alcohol((uint8)luaL_checkinteger(L,2)); return 0; } // plan 113s S3c-4b (test only)
    else if(!strcmp(op,"type")) { const char *t=luaL_checkstring(L,2); for(; *t; t++) if(*t=='\b') g->get_scroll()->input_buf_remove_char(); else g->get_scroll()->input_buf_add_char(*t); return 0; } // (test only)
    else if(!strcmp(op,"prompt")) { MsgScroll *ms=g->get_scroll(); ms->display_string("\n"); ms->display_prompt(); return 0; } // plan 113s S3c-4b (test only)
    else if(!strcmp(op,"prompt-show")) { lua_pushboolean(L,g->get_scroll()->u6_prompt_show()); return 1; } // plan 126 (test only): the prompt a harness without the main loop still owes
    else if(!strcmp(op,"window-text")) { std::string r; for(int y=0; y<10; y++) for(int x=0; x<17; x++) { char h[4]; snprintf(h,sizeof(h),"%02X",g->get_scroll()->u6_cell_char(x,y)&0xFF); r+=h; } lua_pushstring(L,r.c_str()); return 1; } // plan 126 (test only)
    else if(!strcmp(op,"lang-window")) { lua_pushstring(L,g->get_scroll()->lang_window_text().c_str()); return 1; } // plan 135 d (test only, read-only): the candidates' window
    else if(!strcmp(op,"lang-test-method")) { InputMethod *m=new TestInput(); m->set_toggle(g->get_config(),g->get_keybinder()); g->get_scroll()->lang_set_method(m); return 0; } // plan 135 d (test only)
    else if(!strcmp(op,"lang-line")) { lua_pushstring(L,g->get_scroll()->lang_state().c_str()); return 1; } // plan 135 (test only, read-only): the talk's line in the translation's language
    else if(!strcmp(op,"scroll-click")) { // plan 135 (test only): the left button let go over the last word of the window that is the text -> found
        MsgScroll *m=g->get_scroll(); const std::string word=luaL_checkstring(L,2);
        for(int y=m->area.h/8-1;y>=0;y--) for(int x=0;x<m->area.w/8;x++) if(m->get_token_string_at_pos(m->area.x+8*x+4,m->area.y+8*y+4)==word) { m->MouseUp(m->area.x+8*x+4,m->area.y+8*y+4,SDL_BUTTON_LEFT); lua_pushboolean(L,1); return 1; }
        lua_pushboolean(L,0); return 1; }
    else if(!strcmp(op,"scroll-count")) { lua_pushstring(L,g->get_scroll()->lang_count(lua_toboolean(L,2)).c_str()); return 1; } // plan 136 (test only): what the window counts since the last call with true
    else if(!strcmp(op,"scroll-mark")) { static MsgScroll::U6Mark mark; if(lua_toboolean(L,2)) lua_pushboolean(L,g->get_scroll()->u6_erase_to(mark)); else { mark = g->get_scroll()->u6_mark(); lua_pushboolean(L,1); } return 1; } // plan 136 (test only): a mark taken; [2] true: back to it
    else if(!strcmp(op,"scroll-autobreak")) { g->get_scroll()->set_autobreak(lua_toboolean(L,2)); return 0; } // plan 136 (test only)
    else if(!strcmp(op,"read-text")) { // plan 137 (test only): the text n, of a thing of the type given (then in the gumps)
      Obj thing; const int type = luaL_optint(L,3,0); thing.obj_n = type; if(!lua_isnoneornil(L,4)) g->get_player()->set_gargish_flag(lua_toboolean(L,4)); if(type) g->set_using_text_gumps(true);
      lua_pushboolean(L,((U6UseCode *)g->get_usecode())->u6_read_text(luaL_checkint(L,2),type ? &thing : NULL)); return 1; }
    else if(!strcmp(op,"utf8-text")) { lua_pushboolean(L,g->get_scroll()->display_utf8(luaL_checkstring(L,2))); return 1; } // plan 133 (test only)
    else if(!strcmp(op,"utf8-remove")) { g->get_scroll()->remove_char(); return 0; } // plan 133 (test only): the window's last character
    else if(!strcmp(op,"utf8-width")) { MsgText t(luaL_checkstring(L,2),g->get_font_manager()->get_font(0)); t.utf8=true; lua_pushinteger(L,t.getDisplayWidth()); lua_pushinteger(L,t.length()); return 2; } // plan 133 (test only)
    else if(!strcmp(op,"bag-text")) { g->get_scroll()->display_string(b->ds_text(0x2002,"\n\nCan't move to another person's bag.\n")); return 0; } // plan 113s S3c-6 (test only): Event.cpp prints it so
    else if(!strcmp(op,"spell-describe")) { g->get_magic()->show_spell_description((uint8)luaL_checkinteger(L,2)); return 0; } // plan 113s S3c-6 (test only)
    else if(!strcmp(op,"text-line")) { lua_pushstring(L,g->get_scroll()->u6_test_line((int)luaL_checkinteger(L,2)).c_str()); return 1; } // plan 113s S3c-4 (test only, read-only)
    else if(!strcmp(op,"music")) { g->get_sound_manager()->musicPlay(luaL_checkstring(L,2),0); return 0; } // plan 113s S3c-4 (test only): a new song
    else if(!strcmp(op,"music-off")) { g->get_sound_manager()->set_music_enabled(false); return 0; } // (test only)
    else if(!strcmp(op,"code-poke")) { const long a=(long)luaL_checkinteger(L,2); const int v=b->ref_peek(a); lua_pushboolean(L,lua_isnoneornil(L,3)?b->selftest_code_poke(a,(v<0?0:v)^0xFF):b->ref_poke(a,(int)luaL_checkinteger(L,3))); { char act[24]; snprintf(act,sizeof(act),"%llX",b->selftest_code_active()); lua_pushstring(L,act); } lua_pushboolean(L,b->active()); return 3; } // plan 113s S3 (test only): an altered code byte, as code_write takes it (S3c-1: with this value, as a write through an altered pointer)
    else if(!strcmp(op,"written-blocks")) { const U6ObjList::Mem &mm=b->model(); std::string t; char c[8]; // plan 113p (test only, read-only): the blocks written out since the load - block:records
        for(std::map<int,std::vector<U6ObjList::Rec8> >::const_iterator i=mm.tmp_files.begin(); i!=mm.tmp_files.end(); ++i) if(mm.tmp_flag[i->first]) {
            snprintf(c,sizeof(c),"%d:",i->first); t+=c;
            for(size_t k=0;k<i->second.size();k++) for(int j=0;j<8;j++) { snprintf(c,sizeof(c),"%02x",i->second[k].b[j]); t+=c; }
            t+=" "; }
        lua_pushstring(L,t.c_str()); return 1; }
    else if(!strcmp(op,"slot-bytes")) { const U6ObjList::Mem &mm=b->model(); char t[160]; const uint16 *ms=mm.terrain.map.slots; // plan 113o (test only, read-only): ds:06E8..06EF, 06F0, 06F2 - the loaded blocks; 05D0..05D8: the map cache; 28C0, 2CC2
        snprintf(t,sizeof(t),"%d %d %d %d %d %d %d %d %d %d %d %d %d",mm.slots[0],mm.slots[1],mm.slots[2],mm.slots[3],mm.win_origin,mm.win_level,mm.terrain.map.level,ms[0],ms[1],ms[2],ms[3],b->song_loaded(),(int)g->get_party()->is_in_combat_mode()); lua_pushstring(L,t); return 1; }
    else if(!strcmp(op,"shown-actors")) { std::string t; char c[8]; snprintf(c,sizeof(c),"%d|",(int)g->get_player()->get_actor()->get_actor_num()); t=c; for(int i=0;i<0x100;i++) if(g->get_actor_manager()->get_actor((uint8)i)->is_visible()) { snprintf(c,sizeof(c),"%d ",i); t+=c; } lua_pushstring(L,t.c_str()); return 1; } // plan 113o O2 (test only, read-only)
    else if(!strcmp(op,"body-parts")) { std::string t; char c[80];   // plan 113o (test only, read-only): the large bodies' parts as nuvie has them - actor:record:x,y,z,type,frame,height in its square's list (-1: off the map)
        for(int i=0;i<256;i++) { Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)i); std::list<Obj *> *l=a?a->get_surrounding_obj_list():NULL;
            for(std::list<Obj *>::iterator k=l?l->begin():std::list<Obj *>::iterator(); l && k!=l->end(); ++k) {
                int h=-1, j=0; U6LList *q=(*k)->is_on_map()?Game::get_game()->get_obj_manager()->get_obj_list((*k)->x,(*k)->y,(*k)->z):NULL;
                for(U6Link *w=q?q->start():NULL; w; w=w->next, j++) if(w->data==*k) h=j;
                snprintf(c,sizeof(c),"%d:%d:%d,%d,%d,%d,%d,%d ",i,b->obj_record(*k),(*k)->x,(*k)->y,(*k)->z,(*k)->obj_n,(*k)->frame_n,h); t+=c; } }
        lua_pushstring(L,t.c_str()); return 1; }
    else if(!strcmp(op,"step-form")) { lua_pushinteger(L,b->step_formation(g->get_player()->get_actor())); return 1; } // plan 113o (test only): 0x26F03(0, roster[2C54])
    else if(!strcmp(op,"party-count")) { g->get_party()->u6_poke_count((uint8)luaL_checkinteger(L,2)); return 0; } // plan 113k (test only): ds:8E50
    else if(!strcmp(op,"teleport")) { // plan 113k (test only): 0x18668(mode, 0, y, x)
        const int cx=(int)luaL_optinteger(L,6,-1),cy=(int)luaL_optinteger(L,7,-1); if(cx>=0) g->get_map_window()->u6_centre_override(true,(uint16)cx,(uint16)cy); // (plan 113l: another centre 2C56 / 2C58)
        b->tele_ladder_avatar=cx>=0; const bool ok=b->teleport_wrapper((int)luaL_checkinteger(L,2),(int)luaL_checkinteger(L,3),(int)luaL_checkinteger(L,4),(int)luaL_optinteger(L,5,0),cx,cy,true); b->tele_ladder_avatar=false;
        lua_pushboolean(L,ok); return 1; }
    else if(!strcmp(op,"raw-dump")) { // plan 112p (test only, read-only): the record arrays, the square cache and the free heads as the original's data segment has them
        if(!b->active()) return 0; const U6ObjList::Mem &mm=b->model(); std::string s; char e[8];
        auto wd=[&](int v) { snprintf(e,sizeof(e),"%02x%02x",v&0xFF,(v>>8)&0xFF);s+=e; }; auto by=[&](int v) { snprintf(e,sizeof(e),"%02x",v&0xFF);s+=e; };
        const int N=U6ObjList::N; for(int i=0;i<N;i++) wd(mm.nxt[i]); for(int i=0;i<N;i++) by(mm.flags[i]); for(int i=0;i<3*N;i++) by(mm.pos[i]);
        for(int i=0;i<N;i++) wd(mm.objw[i]); for(int i=0;i<N;i++) wd(mm.qty[i]); for(int i=0;i<1600;i++) wd(mm.cache[i]);
        wd(mm.bdd8);wd(mm.bbc8);wd(mm.bbca);wd(mm.actor_free);wd(mm.actor_free_n);wd(mm.obj_free);wd(mm.obj_free_n);wd(mm.level);
        fprintf(stderr,"SELFTEST RAW %s %s\n",luaL_checkstring(L,2),s.c_str()); return 0; }
    else if(!strcmp(op,"actor-in")) { lua_pushinteger(L,b->selftest_actor_in(luaL_checkinteger(L,2),luaL_checkinteger(L,3))); return 1; } // plan 112o (test only)
    else if(!strcmp(op,"doll-cut")) { // plan 112j (test only): the doll pick of location l when its record is cut; the number or -1
        const int r=g->get_view_manager()->u6_doll_cut((uint8)luaL_checkinteger(L,2)); if(r>=0) g->get_event()->u6_doll_cut_pick(r);
        lua_pushinteger(L,r); return 1; }
    else if(!strcmp(op,"inv-cont-set")) { // plan 112i (test only): the inventory widget's open container = record r's object
        g->get_view_manager()->get_inventory_view()->get_inventory_widget()->set_container(b->record_obj(luaL_checkinteger(L,2))); return 0; }
    else if(!strcmp(op,"body-parts")) { // plan 112i (test only, read-only): the records of actor a's body list, in its order
        std::list<Obj *> *l=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2))->get_surrounding_obj_list(); int n=0;
        lua_newtable(L); for(std::list<Obj *>::iterator i=l?l->begin():std::list<Obj *>::iterator(); l && i!=l->end(); ++i) { lua_pushinteger(L,b->obj_record(*i)); lua_rawseti(L,-2,++n); }
        return 1; }
    else if(!strcmp(op,"model-chain")) { // plan 112h (test only, read-only): the main list from nxt[0x100], a line each on stderr
        const char *tag=luaL_checkstring(L,2); if(!b->active()) return 0;
        const U6ObjList::Mem &mm=b->model(); int n=0;
        for(int r=mm.nxt[U6ObjList::SENTINEL]; r>=0 && r<U6ObjList::N && n<=U6ObjList::N; r=mm.nxt[r], n++)
            fprintf(stderr,"SELFTEST CHAIN %s %d %02x %02x%02x%02x %04x %04x\n",tag,r,mm.flags[r]&0xFF,mm.pos[3*r]&0xFF,mm.pos[3*r+1]&0xFF,mm.pos[3*r+2]&0xFF,mm.objw[r]&0xFFFF,mm.qty[r]&0xFFFF);
        lua_pushinteger(L,n); lua_pushinteger(L,mm.level); return 2; }
    else if(!strcmp(op,"freel-create")) { // plan 109 F4a (test only, a copy): create_on_map at x, y past the junction -
        // the record it takes, front (cycle) or back, and the records dropped from the main list (actors / objects)
        int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3); U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active() || br->model().free_link < 0) return 0;
        std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(br->model()));
        int fillers = 0;   // arg 4: fill the free records ahead of L first (creates at fx, fy)
        if(lua_toboolean(L,4)) { int fx=luaL_checkinteger(L,5), fy=luaL_checkinteger(L,6);
            while(t->obj_free >= 0 && t->obj_free != t->free_link && fillers < 4000) { t->create_on_map(t->level, fy, fx, 1, 0, 0x58); fillers++; } }
        std::vector<int> before; t->chain(before);
        int i4 = t->head_tent(1, y, x);
        int pos0 = -1, pos4 = -1;
        for(size_t q=0;q<before.size();q++) { if(before[q]==0) pos0=(int)q; if(before[q]==i4) pos4=(int)q; }
        int r = t->create_on_map(t->level, y, x, 1, 0, 0x58);
        std::vector<int> after; int n = t->chain(after);
        bool cyc = n > U6ObjList::N;
        std::vector<char> in(U6ObjList::N, 0); if(!cyc) for(size_t q=0;q<after.size();q++) if(after[q]>=0&&after[q]<U6ObjList::N) in[after[q]]=1;
        int da=0, dob=0, first=-1, last=-1, dmap=0;
        if(!cyc) for(size_t q=0;q<before.size();q++) if(!in[before[q]]) { if(before[q]<0x100) { da++; if((t->flags[before[q]]&0x18)==0) dmap++; } else dob++; if(first<0) first=before[q]; last=before[q]; }
        std::string seg;   // the first dropped records: number, flags, parent word (contained) and the roster
        { int shown=0; if(!cyc) for(size_t q=0;q<before.size()&&shown<8;q++) if(!in[before[q]]) { int rr=before[q]; char f[48];
            snprintf(f,sizeof(f)," %d:%02x/%d", rr, t->flags[rr]&0xFF, (t->flags[rr]&0x18) ? t->parent(rr) : -1); seg+=f; shown++; } }
        { char f[64]; snprintf(f,sizeof(f)," roster"); seg+=f; for(int k=0;k<6;k++){ snprintf(f,sizeof(f)," %d", t->roster[k]); seg+=f; } }
        char e[260]; snprintf(e,sizeof(e),"fillers %d took %d i4 %d pos0 %d pos4 %d cycle %d dropped actors %d objects %d first %d last %d obj_free %d (kind %d) map actors %d",
            fillers, r, i4, pos0, pos4, (int)cyc, da, dob, first, last, t->obj_free, t->alloc_kind(t->obj_free, NULL), dmap);
        lua_pushstring(L,(std::string(e)+" |"+seg).c_str()); return 1; }
    else if(!strcmp(op,"inv-cycle")) { // plan 109 F4-2 (test only, a copy): the main list's last two records made a cycle,
        // then 0x1BFE7 (fix_inventory) - inv_hang, no endless loop; arg 1: a control without the cycle
        U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active()) return 0;
        std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(br->model()));
        std::vector<int> ch; t->chain(ch);
        if(ch.size() < 2) return 0;
        if(!lua_toboolean(L,2)) t->nxt[ch.back()] = ch[ch.size()-2];
        t->fix_inventory();
        lua_pushinteger(L,t->inv_hang); lua_pushinteger(L,(int)ch.size()); return 2; }
    else if(!strcmp(op,"save-trial")) { // plan 109 F4c (test only): the save's trial on a copy (write-out and re-read), no save
        U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active()) return 0;
        lua_pushinteger(L, br->save_probe_run()); return 1; }
    else if(!strcmp(op,"u6-update")) { // plan 109 F4c (test only): the live window update at x, y on the model's level
        // (ObjManager::u6_update -> the bridge's window move: block write-outs and reads on the model and nuvie)
        int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3); U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active()) return 0;
        g->get_obj_manager()->u6_update((uint16)x,(uint16)y,(uint16)br->model().level,false);
        lua_pushboolean(L, br->active()); return 1; }
    else if(!strcmp(op,"effect-screen")) { // plan 109 S7e restore (test only): 0x1297E's screen (MapWindow::u6_effect_screen,
        // which captures the drawn back buffer)
        lua_pushboolean(L, g->get_map_window()->u6_effect_screen(0)); return 1; }
    else if(!strcmp(op,"freel-end")) { // plan 109 F4e (test only, a copy): the free chain ending at L with records counted
        U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active() || br->model().free_link < 0) return 0;
        std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(br->model()));
        const int Lr=t->free_link; t->obj_free=Lr; t->nxt[Lr]=-1; t->obj_free_n=2;
        std::vector<U6ObjList::Rec8> recs(2);
        for(int k=0;k<2;k++) { int loc=(300+k)|(360<<10); U6ObjList::Rec8 &r=recs[k];
            r.b[0]=0; r.b[1]=loc&0xFF; r.b[2]=(loc>>8)&0xFF; r.b[3]=(loc>>16)&0xFF; r.b[4]=0x58; r.b[5]=0; r.b[6]=1; r.b[7]=0; }
        t->load_merge(recs);
        std::string sq; char e[24];
        for(size_t q=0;q+2<t->alloc_log.size();q+=3) { snprintf(e,sizeof(e),"%s%d:%d",sq.empty()?"":",",t->alloc_log[q+1],t->alloc_log[q+2]); sq+=e; }
        lua_pushstring(L,sq.c_str()); lua_pushinteger(L,t->free_end); lua_pushinteger(L,t->uninit);
        lua_pushinteger(L,br->model().free_end); return 4; }
    else if(!strcmp(op,"model-pos")) { // plan 109 S15b-2d-2 (test only, read-only): record r's X, Y, Z in the model
        int r=luaL_checkinteger(L,2); U6ObjListBridge *br=U6ObjListBridge::get();
        if(!br->active() || r<0 || r>=U6ObjList::N) return 0;
        const U6ObjList::Mem &mm=br->model(); lua_pushinteger(L,mm.X(r)); lua_pushinteger(L,mm.Y(r)); lua_pushinteger(L,mm.Z(r)); return 3; }
    else if(!strcmp(op,"actor-model")) { // plan 109 S8a (test only, read-only): nuvie status, model status, model word, nuvie word, saved word
        int a = luaL_checkinteger(L,2);
        Actor *ca = Game::get_game()->get_actor_manager()->get_actor((uint8)a);
        U6ObjListBridge *br = U6ObjListBridge::get();
        if(!ca || !br->active()) return 0;
        const U6ObjList::Mem &mm = br->model();
        lua_pushinteger(L, ca->u6_status_byte()); lua_pushinteger(L, mm.astat[a]); lua_pushinteger(L, mm.objw[a]);
        lua_pushinteger(L, (ca->get_obj_n() & 0x3FF) | ((ca->get_frame_n() & 0x3F) << 10)); lua_pushinteger(L, ca->get_u6_saved_word());
        return 5;
    }
    else if(!strcmp(op,"model-rec")) { // plan 109i-42 §198: read-only, record r's flags, parent, word and quantity word in the model
        int r=luaL_checkinteger(L,2); if(!b->active() || r<0 || r>=U6ObjList::N) return 0;
        const U6ObjList::Mem &mm=b->model();
        lua_pushinteger(L,mm.flags[r]); lua_pushinteger(L,mm.parent(r)); lua_pushinteger(L,mm.objw[r]); lua_pushinteger(L,mm.qty[r]);
        lua_pushinteger(L,mm.X(r)); lua_pushinteger(L,mm.Y(r)); lua_pushinteger(L,mm.Z(r)); lua_pushinteger(L,mm.nxt[r]); return 8; // plan 112f
    }
    else if(!strcmp(op,"rec-census")) { // plan 109 §513 D2b-2b-2b (test only, read-only probe): records 0x100..N-1 as 'b' (a nuvie Obj
        // bound), 'f' (record_free), 's' (the sentinel 0x100), else 'u'; returns the counts and the 'u' records reachable from an
        // EC0E word (0x101..0x1FF, k00 / k01) as "rec:flags:parent:word"
        if(!b->active()) return 0;
        const bool all=lua_gettop(L)>=2 && lua_isstring(L,2) && !strcmp(lua_tostring(L,2),"all"); // (D2b-2b-2c: every 'u' record)
        const U6ObjList::Mem &mm=b->model(); int nb=0, nf=0, nu=0; std::string out; char t[48];
        for(int r=0x100; r<U6ObjList::N; r++) {
            if(r==U6ObjList::SENTINEL) continue;
            if(b->record_obj(r)) { nb++; continue; }
            if(b->record_free(r)) { nf++; continue; }
            nu++;
            if(all || r<0x200 || (r&0xFF)<=1) { snprintf(t,sizeof(t),out.empty()?"%d:%d:%d:%d":",%d:%d:%d:%d",r,mm.flags[r],mm.parent(r),mm.objw[r]); out+=t; }
        }
        lua_pushinteger(L,nb); lua_pushinteger(L,nf); lua_pushinteger(L,nu); lua_pushstring(L,out.c_str()); return 4;
    }
    else if(!strcmp(op,"model-nxt")) { // plan 109 §513 2b (test only, read-only): the raw chain after record r - nxt[r], nxt[nxt[r]], ...
        // (count values, stopping at -1), each "rec:flags:w0" - the test's own 0x19D00 / 0x19D59 walk in Python
        int r=luaL_checkinteger(L,2), n=luaL_checkinteger(L,3); if(!b->active() || r<0 || r>=U6ObjList::N || n<1 || n>4096) return 0;
        const U6ObjList::Mem &mm=b->model(); std::string out; char t[40];
        for(int k=0, c=mm.nxt[r]; k<n && c>=0 && c<U6ObjList::N; k++, c=mm.nxt[c]) { snprintf(t,sizeof(t),k?",%d:%d:%d":"%d:%d:%d",c,mm.flags[c],mm.w0(c)); out+=t; }
        lua_pushstring(L,out.c_str()); return 1;
    }
    else if(!strcmp(op,"grid")) { // plan 109i-42 §198: the records in grid cells 0..11 of the inventory widget ("inv") or the
        // gump container view ("gump", opened on the object) showing container obj, -1 for an empty cell; the page
        // scrolled down by the optional row count
        const char *which=luaL_checkstring(L,2); Obj *c=nscript_get_obj_from_args(L,3); if(!c) return 0;
        int row=lua_isnumber(L,4) ? (int)lua_tointeger(L,4) : 0;
        std::string s; char t[16];
        if(!strcmp(which,"inv")) {
            g->get_view_manager()->u6_panel_refresh(); // plan 109 §513 2b-2: a pending 033A first (the fixture is set after it)
            InventoryWidget *w=g->get_view_manager()->get_inventory_view()->get_inventory_widget(); w->set_container(c); w->selftest_set_row(row);
            for(int k=0;k<12;k++) { Obj *o=w->selftest_grid_obj(k); snprintf(t,sizeof(t),"%s%d",k ? "," : "",o ? b->obj_record(o) : -1); s+=t; }
        } else {
            g->get_view_manager()->open_container_view(c); ContainerViewGump *v=g->get_view_manager()->selftest_container_view(c);
            ContainerWidgetGump *w=v ? v->selftest_widget() : NULL; if(!w) return 0;
            w->selftest_set_row(row);
            for(int k=0;k<12;k++) { Obj *o=w->selftest_grid_obj(k); snprintf(t,sizeof(t),"%s%d",k ? "," : "",o ? b->obj_record(o) : -1); s+=t; }
        }
        lua_pushstring(L,s.c_str()); return 1;
    }
    else if(!strcmp(op,"model-qty-set")) { int r=luaL_checkinteger(L,2); bool ok=b->active() && r>=0x100 && r<U6ObjList::N; // plan 109 §513 PB-4b-5c-5d-3b-2 (test only)
        if(ok) b->model().qty[r]=(uint16)luaL_checkinteger(L,3); lua_pushboolean(L,ok); return 1; }
    else if(!strcmp(op,"model-qty")) { int r=luaL_checkinteger(L,2); lua_pushinteger(L,(b->active() && r>=0 && r<U6ObjList::N)?b->model().qty[r]:-1); return 1; } // plan 109i-42 §186: read-only, the model's quantity word (count / quality byte)
    else if(!strcmp(op,"readied-slots")) { // plan 109i-42 §153: read-only, "loc:record:double_handed" per occupied nuvie slot
        int id=luaL_checkinteger(L,2); if(id<0 || id>255) return luaL_error(L,"bad readied-slots actor");
        Actor *a=g->get_actor_manager()->get_actor((uint8)id); if(!a) return 0;
        std::string s; char t[32];
        for(int k=0;k<ACTOR_MAX_READIED_OBJECTS;k++) {
            Obj *o=a->inventory_get_readied_object((uint8)k); if(!o) continue;
            snprintf(t,sizeof(t),"%s%d:%d:%d",s.empty() ? "" : ",",k,b->obj_record(o),(int)a->is_double_handed_obj_readied());
            s+=t;
        }
        lua_pushstring(L,s.c_str()); return 1;
    }
    else if(!strcmp(op,"inventory-member")) { // §153: the inventory view on party member n (ds:04B3), unlocked
        InventoryView *iv=g->get_view_manager()->get_inventory_view();
        iv->lock_to_actor(false); g->get_view_manager()->set_inventory_mode(); // set_current_view copies the old view's member
        lua_pushboolean(L,iv->set_party_member((uint8)luaL_checkinteger(L,2))); return 1;
    }
    else if(!strcmp(op,"stats-member")) { // plan 113q (test only): the stats view on party member n (ds:04B3)
        ViewManager *vm=g->get_view_manager(); vm->set_actor_mode(); lua_pushboolean(L,vm->get_actor_view()->set_party_member((uint8)luaL_checkinteger(L,2))); return 1;
    }
    else if(!strcmp(op,"panel-portrait")) { // plan 113q (test only): the Look / the talk's portrait of actor n, the loading console gone as in play
        Actor *a=g->get_actor_manager()->get_actor((uint8)luaL_checkinteger(L,2)); ConsoleHide(); g->get_gui()->force_full_redraw(); g->get_gui()->Display();
        if(lua_toboolean(L,3)) g->get_converse()->show_portrait(a->get_actor_num());
        else g->get_view_manager()->set_portrait_mode(a,g->get_converse()->u6_portrait_caption(a).c_str());
        return 0;
    }
    else if(!strcmp(op,"combat-button")) { // plan 109 §380 (test only): the inventory panel's combat mode button (0x159A4)
        InventoryView *iv=g->get_view_manager()->get_inventory_view();
        if(g->get_view_manager()->get_current_view()!=iv) { lua_pushboolean(L,0); return 1; }
        iv->simulate_CB_callback(); lua_pushboolean(L,1); return 1;
    }
    else if(!strcmp(op,"inventory-shown")) { // §153: the inventory widget's actor and the view's party slot
        InventoryView *iv=g->get_view_manager()->get_inventory_view(); Actor *a=iv->get_inventory_widget()->get_actor();
        lua_pushinteger(L,a ? a->get_actor_num() : -1); lua_pushinteger(L,iv->get_party_member_num()); return 2;
    }
    else if(!strcmp(op,"arrays-cmp")) { // plan 109i-42 §277 (test only): (seg file) -> differences of 9E35 / 4D4C / 8C30 / 8E4C and actor 0's worktype
        std::vector<uint8> seg(0x10000, 0); FILE *f = fopen(luaL_checkstring(L,2), "rb");
        bool rd = f && fread(&seg[0], 1, 0x10000, f) == 0x10000; if(f) fclose(f);
        if(!rd) return 0;
        ActorManager *amg = g->get_actor_manager(); int d[5] = { 0, 0, 0, 0, 0 };
        for(int a = 0; a < 0x100; a++) { Actor *ac = amg->get_actor((uint8)a); if(!ac) continue;
            if(ac->get_combat_mode() != seg[0x85B8 + a]) d[0]++;
            if(ac->get_movement_flags() != seg[0x88B8 + a]) d[1]++;
            if(ac->get_u6_saved_word() != (seg[0x89B8 + 2 * a] | seg[0x89B9 + 2 * a] << 8)) d[2]++;
            if(ac->get_level() != seg[0x8BB8 + a]) d[3]++; }
        if(amg->get_actor(0) && amg->get_actor(0)->get_worktype() != seg[0x84B8]) d[4]++;
        // S6e-1: the schedule arrays as the live machine holds them - 3544, 9491, 342F, 8C42
        int e[4] = { 0, 0, 0, 0 };
        for(int a = 0; a < 0x100; a++) { Actor *ac = amg->get_actor((uint8)a); if(!ac) continue;
            if(ac->get_worktype() != seg[0x84B8 + a]) e[0]++;
            if(b->sched_store.index[a] != seg[0x86B8 + a]) e[1]++;
            if(ac->get_combat_target() != seg[0x87B8 + a]) e[2]++;
            if(b->sched_store.path[a] != seg[0x8CB8 + a]) e[3]++; }
        for(int i = 0; i < 5; i++) lua_pushinteger(L, d[i]);
        for(int i = 0; i < 4; i++) lua_pushinteger(L, e[i]); return 9; }
    else if(!strcmp(op,"sched-hourly")) { // plan 109 schedule S2a (test only): (hour, day, file_wt) -> ok, text
        std::string o; bool ok = b->sched_dry_hourly(luaL_checkinteger(L,2), luaL_checkinteger(L,3), lua_toboolean(L,4) != 0, o,
                                                     lua_gettop(L) >= 5 ? luaL_checkinteger(L,5) : -1, lua_gettop(L) >= 6 ? luaL_checkinteger(L,6) : 0,
                                                     lua_gettop(L) >= 7 ? luaL_checkinteger(L,7) : 1);
        lua_pushboolean(L, ok); lua_pushstring(L, o.c_str()); return 2; }
    else if(!strcmp(op,"sched-ds1c8")) { // plan 109 S6-0 (test only): -> hex of ds:1C8..1D2 now, and of the whole table's sha-able hex
        uint8 t[0x108]; b->sched_ds1a2(t); char h[0x211]; for(int i = 0; i < 0x108; i++) snprintf(h + 2 * i, 3, "%02x", t[i]);
        std::string all(h); lua_pushstring(L, all.substr(2 * 0x26, 22).c_str()); lua_pushstring(L, all.c_str()); return 2; }
    else if(!strcmp(op,"sched-ds1a2")) { // plan 109 schedule S2c (test only): (hex of 0x108 bytes) -> ok
        const char *h = luaL_checkstring(L,2); size_t n = strlen(h); std::vector<uint8> v;
        for(size_t i = 0; i + 1 < n; i += 2) { unsigned x = 0; sscanf(h + i, "%2x", &x); v.push_back((uint8)x); }
        b->sched_ds1a2_test = v; lua_pushboolean(L, v.size() == 0x108); return 1; }
    else if(!strcmp(op,"sched-pass-live")) { // plan 109 S6b (test only): ([f17a1]) -> ok
        b->sched_f17a1 = lua_gettop(L) >= 2 ? luaL_checkinteger(L,2) : 0;
        bool ok = b->sched_pass_live(); b->sched_f17a1 = 0;
        lua_pushboolean(L, ok); return 1; }
    else if(!strcmp(op,"sched-phase")) { // plan 109 S6c (test only): (what 2/3/4) -> calls, ok - every actor 2..0xDF that is a
        // 0x2AB7A candidate (word, wt, status bits 2/4(unless wt 0x80)/0x10, mpts > 0, A0AB & 0x18 == 0, z == 2C5A) and:
        // 2 out of the window with wt 0x83..0x86; 3 in the window with wt 0x80; 4 in the window with wt 0x81 / 0x83..0x86
        int wh = luaL_checkinteger(L,2), n = 0; bool ok = true;
        ActorManager *am = g->get_actor_manager();
        if(wh == 5)
        {   // the turn loop's refill 0x2AD9E..0x2ADC0 (raw, every slot): mpts < 0 ? mpts + DEX : DEX
            for(int a = 0; a < 0x100; a++) { Actor *ac = am->get_actor((uint8)a); if(!ac) continue; int mp = (sint8)(uint8)ac->get_moves_left();
                ac->u6_set_mpts((uint8)(mp < 0 ? mp + ac->get_dexterity() : ac->get_dexterity())); }
            lua_pushinteger(L, 0x100); lua_pushboolean(L, true); return 2;
        }
        if(wh == 7)
        {   // test fixture (S6d-1): the first in-window non-party actor 2..0xDF with a word and wt >= 0x87 gets wt 0x82 and
            // path slot / object index 342F = (actor & 3) (raw) - 0x29E90's chair / bed / plate / pull chain search
            U6ObjList::Mem &mm = b->model(); int mask = mm.level == 0 ? 0x3FF : 0xFF;
            for(int a = 2; a < 0xE0; a++) { Actor *ac = am->get_actor((uint8)a);
                if(!ac || !mm.objw[a] || (mm.astat[a] & 0x80) || (mm.flags[a] & 0x18) || mm.Z(a) != mm.level || ac->get_worktype() < 0x87) continue;
                if(((mm.X(a) - ((mm.ctr_x - 0x10) & 0x3F8)) & mask) >= 0x28 || ((mm.Y(a) - ((mm.ctr_y - 0x10) & 0x3F8)) & mask) >= 0x28) continue;
                ac->u6_set_worktype_byte(0x82); ac->set_combat_target((uint8)(a & 3)); lua_pushinteger(L, a); lua_pushboolean(L, true); return 2; }
            lua_pushinteger(L, -1); lua_pushboolean(L, true); return 2;
        }
        if(wh == 6)
        {   // test fixture: the first in-window non-party actor 2..0xDF with a word and wt >= 0x81 gets wt 0x80 (raw)
            U6ObjList::Mem &mm = b->model(); int mask = mm.level == 0 ? 0x3FF : 0xFF;
            for(int a = 2; a < 0xE0; a++) { Actor *ac = am->get_actor((uint8)a);
                if(!ac || !mm.objw[a] || (mm.astat[a] & 0x80) || (mm.flags[a] & 0x18) || mm.Z(a) != mm.level || ac->get_worktype() < 0x81) continue;
                if(((mm.X(a) - ((mm.ctr_x - 0x10) & 0x3F8)) & mask) >= 0x28 || ((mm.Y(a) - ((mm.ctr_y - 0x10) & 0x3F8)) & mask) >= 0x28) continue;
                ac->u6_set_worktype_byte(0x80); lua_pushinteger(L, a); lua_pushboolean(L, true); return 2; }
            lua_pushinteger(L, -1); lua_pushboolean(L, true); return 2;
        }
        for(int a = 2; a < 0xE0 && ok; a++)
        {
            U6ObjList::Mem &mm = b->model(); Actor *ac = am->get_actor((uint8)a);
            if(!ac || mm.objw[a] == 0) continue;
            int w = ac->get_worktype(), st = mm.astat[a], mp = (sint8)(uint8)ac->get_moves_left();
            if(w == 0 || (st & 2) || ((st & 4) && w != 0x80) || (st & 0x10) || mp <= 0 || (mm.flags[a] & 0x18) || mm.Z(a) != mm.level) continue;   // (codex) the full word 2C5A
            int mask = mm.level == 0 ? 0x3FF : 0xFF;
            bool in = ((mm.X(a) - ((mm.ctr_x - 0x10) & 0x3F8)) & mask) < 0x28 && ((mm.Y(a) - ((mm.ctr_y - 0x10) & 0x3F8)) & mask) < 0x28;
            // wh 2: every out-of-window candidate (mpts 0; the teleport only for 0x83..0x86)
            bool take = wh == 2 ? !in : wh == 3 ? (in && w == 0x80) : (in && (w >= 0x81 && w <= 0x86) && !((st & 0x80) && !(mm.flags[a] & 4)));
            if(!take) continue;
            n++;
            ok = wh == 2 ? b->sched_outside_live(a) : wh == 3 ? b->sched_adopt_live(a) : b->sched_dispatch_live(a);
        }
        lua_pushinteger(L, n); lua_pushboolean(L, ok); return 2; }
    else if(!strcmp(op,"horse-recs")) { // plan 112m (test only, read-only): the 0x1AE / 0x1AF records on the map (record:word:xyz:flags:next), nuvie's
        // objects of them (record:word:xyz:owner:temporary), the free chains' heads and counts
        if(!b->active()) return 0;
        const U6ObjList::Mem &mm = b->model(); std::string dm, dn; char q[80]; ActorManager *am = g->get_actor_manager();
        for(int r = 0; r < U6ObjList::N; r++)
        {
            const int ty = mm.objw[r] & 0x3FF;
            if((ty != 0x1AE && ty != 0x1AF) || (mm.flags[r] & 0x18)) continue;
            snprintf(q, sizeof(q), "%03x:%04x:%06x:%02x:%d,", r, mm.objw[r], mm.X(r) | mm.Y(r) << 10 | mm.Z(r) << 20, mm.flags[r], mm.nxt[r]); dm += q;
            if(r < 0x100) continue;
            Obj *ob = b->record_obj(r); int own = -1, here = 0;
            if(ob) if(U6LList *sq = g->get_obj_manager()->get_obj_list(ob->x, ob->y, ob->z)) for(U6Link *k = sq->start(); k; k = k->next) here += k->data == ob;
            for(int k = 0; ob && k < 0x100; k++)
            {
                Actor *ac = am->get_actor((uint8)k); std::list<Obj *> *l = ac ? ac->get_surrounding_obj_list() : NULL;
                if(l && std::find(l->begin(), l->end(), ob) != l->end()) own = own < 0 ? k : 999;
            }
            if(ob) snprintf(q, sizeof(q), "%03x:%04x:%06x:%d:%d:%d,", r, ob->obj_n | ob->frame_n << 10, ob->x | ob->y << 10 | ob->z << 20, own, (int)ob->is_temporary(), here); else snprintf(q, sizeof(q), "%03x:none,", r);
            dn += q;
        }
        std::string mf; for(int k = 2; k < 0xE0; k++) { Actor *ac = am->get_actor((uint8)k); snprintf(q, sizeof(q), "%02x", ac ? ac->get_movement_flags() : 0); mf += q; }
        snprintf(q, sizeof(q), "%d %d %d %d", mm.actor_free, mm.actor_free_n, mm.obj_free, mm.obj_free_n);
        lua_pushstring(L, ((dm.empty() ? std::string("-") : dm) + " " + (dn.empty() ? std::string("-") : dn) + " " + mf + " " + q).c_str()); return 1; }
    else if(!strcmp(op,"sched-entry-live")) { // plan 109 S6c (test only): (what 2 outside / 3 adopt / 4 dispatch, actor) -> ok
        int wh = luaL_checkinteger(L,2), a = luaL_checkinteger(L,3);
        lua_pushboolean(L, wh == 2 ? b->sched_outside_live(a) : wh == 3 ? b->sched_adopt_live(a) : b->sched_dispatch_live(a)); return 1; }
    else if(!strcmp(op,"sched-snap")) { // plan 109 S6a (test only): sync, then hour day | index | wt | model words | nuvie words | status | mpts | target (actors 2..0xDF)
        if(!b->active()) return 0;
        if(lua_gettop(L) >= 2 && lua_toboolean(L,2)) b->sync_payload_public();   // only the first (after the test's mutation)
        ActorManager *am = g->get_actor_manager(); std::string o; char t[16];
        snprintf(t, sizeof(t), "%d %d", g->get_clock()->get_hour(), g->get_clock()->get_day()); o += t;
        for(int k = 0; k < 9; k++)
        {
            o += " ";
            for(int a = 2; a < 0xE0; a++)
            {
                Actor *ac = am->get_actor((uint8)a);
                switch(k) {
                case 7: { int v = b->model().X(a) | b->model().Y(a) << 10 | b->model().Z(a) << 20; snprintf(t, sizeof(t), "%06x", v); break; }
                case 8: { int v = ac ? (ac->get_x() | ac->get_y() << 10 | ac->get_z() << 20) : 0; snprintf(t, sizeof(t), "%06x", v); break; }
                case 0: snprintf(t, sizeof(t), "%02x", b->sched_store.index[a]); break;
                case 1: snprintf(t, sizeof(t), "%02x", ac ? ac->get_worktype() : 0); break;
                case 2: snprintf(t, sizeof(t), "%04x", b->model().objw[a]); break;
                case 3: snprintf(t, sizeof(t), "%04x", ac ? b->actor_word(ac) : 0); break;
                case 4: snprintf(t, sizeof(t), "%02x", b->model().astat[a]); break;
                case 5: snprintf(t, sizeof(t), "%02x", ac ? (uint8)ac->get_moves_left() : 0); break;
                default: snprintf(t, sizeof(t), "%02x", ac ? ac->get_combat_target() : 0); break; }
                o += t;
            }
        }
        o += " ";
        for(int i = 0; i < 0x100; i++) { snprintf(t, sizeof(t), "%02x", b->sched_store.path[i]); o += t; }
        o += " ";
        for(int i = 0; i < 24; i++) { snprintf(t, sizeof(t), "%02x", b->sched_store.slots[i]); o += t; }
        snprintf(t, sizeof(t), " %02x %d %d", b->sched_proc.g[5], b->sched_proc.tele_budget, b->sched_proc.search_count); o += t;
        {   // S6c: the doors / passthroughs on the map: record:word:xyz in the model, then nuvie's object frame / square
            std::string dm, dn; U6ObjList::Mem &mm = b->model(); char q[40];
            for(int r = 0x100; r < U6ObjList::N; r++)
            {
                int ty = mm.objw[r] & 0x3FF;
                if(!mm.objw[r] || (mm.flags[r] & 0x18) || !((ty >= 0x129 && ty <= 0x12C) || ty == 0x116 || ty == 0x118)) continue;
                snprintf(q, sizeof(q), "%03x:%04x:%06x,", r, mm.objw[r], mm.X(r) | mm.Y(r) << 10 | mm.Z(r) << 20); dm += q;
                Obj *ob = b->record_obj(r);
                if(ob) snprintf(q, sizeof(q), "%03x:%04x:%06x,", r, ob->obj_n | ob->frame_n << 10, ob->x | ob->y << 10 | ob->z << 20); else snprintf(q, sizeof(q), "%03x:none,", r);
                dn += q;
            }
            o += " " + (dm.empty() ? std::string("-") : dm) + " " + (dn.empty() ? std::string("-") : dn);
        }
        {   // S6e-2: the planner overlay - known mask then bytes (unknown as "..")
            std::string pw;
            for(int i = 0; i < 0x1280; i++) { if(b->planner_known[i]) { snprintf(t, sizeof(t), "%02x", b->planner_ws[i]); pw += t; } else pw += ".."; }
            o += " " + pw;
        }
        lua_pushstring(L, o.c_str()); return 1; }
    else if(!strcmp(op,"sched-store")) { // plan 109 schedule S1 (test only): (kind 0 index / 1 path / 2 slots, i [, v]) -> loaded, byte
        int k = luaL_checkinteger(L,2), i = luaL_checkinteger(L,3);
        U6ObjListBridge::SchedStore &st = b->sched_store;
        uint8 *a = k == 0 ? st.index : k == 1 ? st.path : st.slots; int n = k == 2 ? 24 : 0x100;
        if(i < 0 || i >= n) return 0;
        if(lua_gettop(L) >= 4) a[i] = (uint8)luaL_checkinteger(L,4);
        lua_pushboolean(L, st.loaded); lua_pushinteger(L, a[i]); return 2; }
    else if(!strcmp(op,"sched-cmp")) { // plan 109i-42 §278 (test only): (seg file) -> differences of the schedule buffer against [0x7900, 0x84B8)
        std::vector<uint8> seg(0x10000, 0), sb; FILE *f = fopen(luaL_checkstring(L,2), "rb");
        bool rd = f && fread(&seg[0], 1, 0x10000, f) == 0x10000; if(f) fclose(f);
        if(!rd || !b->bb_schedule(sb)) return 0;
        int diff = 0; for(int i = 0; i < 0xBB8; i++) if(sb[i] != seg[0x7900 + i]) diff++;
        lua_pushinteger(L, diff); return 1; }
    else if(!strcmp(op,"mapcache-cmp")) { // plan 109i-42 §275 (test only): (seg file) -> differences of the model's map cache against [0x8DB8, 0x93B8)
        std::vector<uint8> seg(0x10000, 0); FILE *f = fopen(luaL_checkstring(L,2), "rb");
        bool rd = f && fread(&seg[0], 1, 0x10000, f) == 0x10000; if(f) fclose(f);
        if(!rd || !b->active()) return 0;
        int diff = 0; for(int i = 0; i < 0x600; i++) if(b->model().terrain.map.table[i] != seg[0x8DB8 + i]) diff++;
        lua_pushinteger(L, diff); return 1; }
    else if(!strcmp(op,"buf4d50-cmp")) { // plan 109i-42 §274 (test only): (seg file) -> the song, differences against [0x93B8, 0xBBB8)
        std::vector<uint8> seg(0x10000, 0); FILE *f = fopen(luaL_checkstring(L,2), "rb");
        bool rd = f && fread(&seg[0], 1, 0x10000, f) == 0x10000; if(f) fclose(f);
        if(!rd) return 0;
        const std::vector<uint8> &bf = b->buf4d50(); int diff = 0;
        for(int i = 0; i < 0x2800 && i < (int)bf.size(); i++) if(bf[i] != seg[0x93B8 + i]) diff++;
        lua_pushinteger(L, b->song_loaded()); lua_pushinteger(L, diff); return 2; }
    else if(!strcmp(op,"bb-water")) { // plan 109i-42 §270 (test only): (counter, seg file) -> compared, differences over the tile memory 0xBBC0..
        std::vector<uint8> seg(0x10000, 0), mem; FILE *f = fopen(luaL_checkstring(L,3), "rb");
        bool rd = f && fread(&seg[0], 1, 0x10000, f) == 0x10000; if(f) fclose(f);
        if(!rd || !b->bb_tile_memory((unsigned)luaL_checkinteger(L,2), mem)) return 0;
        int cmp = 0, diff = 0;
        for(int o = 0xBBC0; o < 0x10000 && (size_t)(o - 0xBBC0) < mem.size(); o++) { cmp++; if(mem[o - 0xBBC0] != seg[o]) diff++; }
        lua_pushinteger(L,cmp); lua_pushinteger(L,diff); return 2; }
    else if(!strcmp(op,"bb-render")) { // plan 109i-42 §268 (test only): (ds file, seg file) -> compared, differences, unknown cells' bytes
        std::vector<uint8> ds(0x10000, 0), seg(0x10000, 0), buf, known;
        FILE *f1 = fopen(luaL_checkstring(L,2), "rb"), *f2 = fopen(luaL_checkstring(L,3), "rb");
        bool rd = f1 && f2 && fread(&ds[0], 1, 0x10000, f1) == 0x10000 && fread(&seg[0], 1, 0x10000, f2) == 0x10000;
        if(f1) fclose(f1); if(f2) fclose(f2);
        // (plan 109 §416: an optional 4th argument - the idle counter whose water tiles are drawn; none: water unknown)
        if(!rd || !b->bb_render_ds(&ds[0], buf, known, lua_gettop(L) >= 4 ? (int)luaL_checkinteger(L,4) : -1)) return 0;
        int cmp = 0, diff = 0, unk = 0;
        for(int i = 0; i < 176 * 176; i++) {
            if(i < 0x770 || (i >= 0x6000 && i < 0x61DC)) continue;   // the save's entries and table overwrote these
            if(!known[i]) { unk++; continue; }
            cmp++; if(buf[i] != seg[i]) diff++;
        }
        if(getenv("U6_BB_OUT")) { FILE *fo = fopen(getenv("U6_BB_OUT"), "wb"); if(fo) { fwrite(&buf[0], 1, buf.size(), fo); fwrite(&known[0], 1, known.size(), fo); fclose(fo); } }   // §417 (measurement)
        if(getenv("U6_BB_CELLS"))   // plan 109 §416 (measurement): the cells that differ, with their base tile and object chain
            for(int row = 0; row < 11; row++) for(int col = 0; col < 11; col++) {
                int dc = 0;
                for(int r = 0; r < 16; r++) for(int c = 0; c < 16; c++) { int i = (row * 16 + r) * 176 + col * 16 + c; if(known[i] && buf[i] != seg[i]) dc++; }
                if(!dc) continue;
                int k = ds[(uint16)(0xE567 + row * 11 + col)], nk = 0; std::string ch;
                while(k && nk++ < 8) { char e[16]; snprintf(e, sizeof(e), " %04x", ds[(uint16)(0xD5DC + 2 * k)] | ds[(uint16)(0xD5DD + 2 * k)] << 8); ch += e; k = ds[(uint16)(0xE5E0 + k)]; }
                fprintf(stderr, "U6OBJLIST bb cell %d,%d base %04x chain%s: %d bytes differ\n", row, col, ds[(uint16)(0xD7F5 + 2 * (row * 11 + col))] | ds[(uint16)(0xD7F6 + 2 * (row * 11 + col))] << 8, ch.c_str(), dc);
            }
        lua_pushinteger(L,cmp); lua_pushinteger(L,diff); lua_pushinteger(L,unk); return 3; }
    else if(!strcmp(op,"spell-count")) { SpellView *sv=g->get_view_manager()->get_spell_view(); int n=luaL_checkinteger(L,2); if(!sv || n<0 || n>255) return 0; lua_pushinteger(L,sv->u6_shown_count((uint8)n)); return 1; } // plan 109i-42 §263 (test only)
    else if(!strcmp(op,"fn-project")) { b->fn_project("selftest"); lua_pushboolean(L,b->active()); return 1; } // plan 109i-42 §258 (test only): a frame's projection
    else if(!strcmp(op,"lit-torch")) { lua_pushboolean(L,b->party_lit_torch()); return 1; } // §153: view_load's torch input
    else if(!strcmp(op,"model-children")) { // plan 109i-42 §151: read-only, the model's direct children of r in chain order (0x19D00 / 0x19D59)
        int r=luaL_checkinteger(L,2); if(!b->active() || r<0 || r>=U6ObjList::N) return 0;
        const U6ObjList::Mem &mm=b->model(); std::string s; char t[16];
        for(int c=mm.first_child(r); c>=0; c=mm.next_child(r,c)) { snprintf(t,sizeof(t),"%s%d",s.empty() ? "" : ",",c); s+=t; }
        lua_pushstring(L,s.c_str()); lua_pushinteger(L,mm.dat0656); return 2;
    }
    else if(!strcmp(op,"model-square")) { // plan 109i-42 §193: read-only, the map object records (>= 0x100) placed exactly on x,y,z in chain order
        int x=luaL_checkinteger(L,2), y=luaL_checkinteger(L,3), z=luaL_checkinteger(L,4); if(!b->active()) return 0;
        const U6ObjList::Mem &mm=b->model(); std::string s; char t[16]; int steps=0;
        for(int c=mm.nxt[0x100]; c>=0 && c<U6ObjList::N && ++steps<=U6ObjList::N; c=mm.nxt[c])
            if(c>=0x100 && mm.objw[c] && (mm.flags[c]&0x18)==0 && mm.X(c)==x && mm.Y(c)==y && mm.Z(c)==z)
                { snprintf(t,sizeof(t),"%s%d",s.empty() ? "" : ",",c); s+=t; }
        lua_pushstring(L,s.c_str()); return 1;
    }
    else if(!strcmp(op,"search-body")) { // plan 109i-42 §196: u6_search(obj) with actor 0's body list changed for the call
        // ("drop": its first part out, "dup": its first part twice), restored after - the search's body validation
        Obj *o=nscript_get_obj_from_args(L,2); const char *how=luaL_checkstring(L,3);
        Actor *a=g->get_actor_manager()->get_actor(0); std::list<Obj *> *parts=a ? a->get_surrounding_obj_list() : NULL;
        if(!o || !parts || parts->empty() || (strcmp(how,"drop") && strcmp(how,"dup"))) return luaL_error(L,"bad search-body");
        std::list<Obj *> saved=*parts;
        if(!strcmp(how,"drop")) parts->pop_front(); else parts->push_back(parts->front());
        int rs=static_cast<U6UseCode *>(g->get_usecode())->u6_search(o,o->x,o->y);
        *parts=saved;
        lua_pushinteger(L,rs); return 1;
    }
    else if(!strcmp(op,"body-list")) { // plan 109i-42 §150: read-only, an actor's own body list "rec,x,y,z,frame,quality,actorobj;..."
        int id=luaL_checkinteger(L,2); if(id<0 || id>255) return luaL_error(L,"bad body-list actor");
        Actor *a=g->get_actor_manager()->get_actor((uint8)id);
        std::list<Obj *> *parts=a ? a->get_surrounding_obj_list() : NULL;
        std::string s; char t[96];
        if(parts)
            for(std::list<Obj *>::iterator i=parts->begin(); i!=parts->end(); ++i)
            {
                snprintf(t,sizeof(t),"%s%d,%d,%d,%d,%d,%d,%d",s.empty() ? "" : ";",b->obj_record(*i),(*i)->x,(*i)->y,(*i)->z,
                         (*i)->frame_n,(*i)->quality,(int)(*i)->is_actor_obj());
                s+=t;
            }
        lua_pushinteger(L,parts ? (int)parts->size() : 0); lua_pushstring(L,s.c_str()); return 2;
    }
    else if(!strcmp(op,"redraw")) { g->get_gui()->force_full_redraw(); g->get_gui()->Display(); }
    else if(!strcmp(op,"map-display")) { // plan 109 §513 R2b-2b3b-1c (test only): the next play frame's map draw - the selftest's after-load
        MapWindow *mw = g->get_map_window();   // runs before Game shows the map window, so GUI::Display skips it
        if(mw) { mw->updateBlacking(); mw->Display(true); }
    }
    else if(!strcmp(op,"seed-query"))
        b->selftest_idle_query_seed(luaL_checkinteger(L,2),luaL_checkinteger(L,3));
    else if(!strcmp(op,"step") || !strcmp(op,"depth") || !strcmp(op,"txn") || !strcmp(op,"badbody") || !strcmp(op,"sharedbody"))
    {
        Actor *a=NULL; std::list<Obj *> *parts=NULL, saved;
        if(!strcmp(op,"badbody") || !strcmp(op,"sharedbody"))
        {
            int id=luaL_checkinteger(L,2); if(id<0 || id>255) return luaL_error(L,"bad idle actor");
            a=g->get_actor_manager()->get_actor(id); parts=a ? a->get_surrounding_obj_list() : NULL;
            if(!parts || parts->empty()) return luaL_error(L,"idle body fixture has no body");
            if(!strcmp(op,"sharedbody"))
            {
                Obj *body=parts->front(); int other=luaL_checkinteger(L,3);
                if(other<0 || other>255 || other==id) return luaL_error(L,"bad second idle actor");
                Actor *o=g->get_actor_manager()->get_actor(other); parts=o ? o->get_surrounding_obj_list() : NULL;
                if(!parts) return luaL_error(L,"second idle actor has no body list");
                saved=*parts; parts->push_back(body);
            }
            else { saved=*parts; parts->pop_front(); }
        }
        bool depth=!strcmp(op,"depth"), txn=!strcmp(op,"txn");
        if(depth) b->effect_begin();
        if(txn) b->txn_begin(U6OL_COMMAND);
        uint16 cx,cy; g->get_map_window()->u6_effect_centre(cx,cy);
        b->tiles_before_idle(); b->idle_step(cx,cy);
        if(depth) { b->effect_input_idle(); b->effect_end(); }
        if(txn) b->txn_end();
        if(parts) *parts=saved; // no GUI callback runs in the pure idle phase, including its refusal
    }
    else if(!strcmp(op,"native-step")) g->update_once(false);
    else if(!strcmp(op,"turn-due")) { lua_pushboolean(L,g->get_scroll()->u6_prompt_due || g->get_actor_manager()->turn_pending()); return 1; } // plan 126 (test only, read-only)
    else if(!strcmp(op,"play-frame")) { g->play_frame(); Event *e=g->get_event(); lua_pushboolean(L,!g->get_scroll()->u6_prompt_due && !g->get_actor_manager()->turn_pending() && e->u6_command_read_ready()); return 1; } // plan 126 (test only): one pass of the main loop -> at the next command's read
    else if(!strcmp(op,"hour-reference")) g->get_tile_manager()->update_timed_tiles(g->get_clock()->get_hour());
    else if(!strcmp(op,"index")) g->get_tile_manager()->set_tile_index(luaL_checkinteger(L,2),luaL_checkinteger(L,3));
    else if(!strcmp(op,"tiles"))
    {
        lua_pushboolean(L,g->get_tile_manager()->u6_update_at_counter(luaL_checkinteger(L,2))); return 1;
    }
    else if(!strcmp(op,"flag"))
    {
        g->get_tile_manager()->u6_set_anim_flag(luaL_checkinteger(L,2),luaL_checkinteger(L,3)); return 0;
    }
    else if(!strcmp(op,"pause"))
    {
        bool was=g->anims_paused(); g->pause_anims(); b->tiles_before_idle();
        if(!was) g->unpause_anims();
    }
    else if(!strcmp(op,"stop")) b->hook_unsupported("109i-7 intentional self-test boundary");
    else if(!strcmp(op,"reset")) b->reset();
    else if(!strcmp(op,"input"))
    {
        int kind=luaL_checkinteger(L,2); bool reset=lua_toboolean(L,3); int entry=luaL_optinteger(L,4,0);
        if(kind<0 || kind>5 || entry<0 || entry>3 || g->get_gui()->get_block_input()) return luaL_error(L,"bad/blocked input probe");
        U6IdleInputProbe *probe=new U6IdleInputProbe(reset); GUI *gui=g->get_gui();
        GUI_Widget *old=gui->get_locked_widget();
        if(gui->AddWidget(probe)<0) { delete probe; return luaL_error(L,"input probe allocation failed"); }
        gui->lock_input(probe);
        SDL_Event ev; memset(&ev,0,sizeof(ev));
        if(kind==1 || kind==2 || kind==4 || kind==5)
        {
            ev.type=SDL_KEYDOWN; ev.key.keysym.sym=kind==1 ? SDLK_F12 : SDLK_LSHIFT;
            int n=kind>=4 ? 40 : 1;
            for(int i=0;i<n;++i) SDL_PushEvent(&ev);
            if(kind==5) { ev.key.keysym.sym=SDLK_F12; SDL_PushEvent(&ev); }
        }
        else if(kind==3) { ev.type=SDL_MOUSEBUTTONDOWN; ev.button.button=SDL_BUTTON_LEFT; SDL_PushEvent(&ev); }
        bool was=g->anims_paused();
        if(entry) g->pause_anims();
        if(entry==3) b->effect_begin();
        if(!entry) g->get_event()->update(); else g->update_once(entry!=2);
        if(entry==3) b->effect_end();
        if(entry && !was) g->unpause_anims();
        gui->lock_input(old); gui->removeWidget(probe);
        int seen=probe->seen,first=probe->first,last=probe->last; delete probe;
        lua_pushinteger(L,seen); lua_pushinteger(L,first); lua_pushinteger(L,last); return 3;
    }
    else if(strcmp(op,"query")) return luaL_error(L,"unknown effects probe");
    lua_newtable(L);
    lua_pushinteger(L,b->effect_idle_counter()); lua_setfield(L,-2,"counter");
    lua_pushinteger(L,b->effect_idle_enable()); lua_setfield(L,-2,"enable");
    lua_pushinteger(L,b->effect_exchange()); lua_setfield(L,-2,"exchange");
    lua_pushinteger(L,b->effect_pending()); lua_setfield(L,-2,"pending");
    lua_pushinteger(L,b->effect_enabled()); lua_setfield(L,-2,"gate");
    lua_pushinteger(L,b->effect_quake()); lua_setfield(L,-2,"quake");
    lua_pushinteger(L,dispatch_result); lua_setfield(L,-2,"dispatch_result");
    lua_pushboolean(L,b->effects_frame_refused()); lua_setfield(L,-2,"frame_refused");
    lua_pushboolean(L,g->user_paused()); lua_setfield(L,-2,"user_paused");
    lua_pushboolean(L,b->active()); lua_setfield(L,-2,"active");
    lua_pushboolean(L,render_ok); lua_setfield(L,-2,"render_ok");
    lua_pushboolean(L,sound_ok); lua_setfield(L,-2,"sound_ok");
    const U6Ambient::State &ss=b->ambient_state();
    lua_pushinteger(L,ss.clock_strikes); lua_setfield(L,-2,"clock_strikes");
    lua_pushinteger(L,ss.bell_strikes); lua_setfield(L,-2,"bell_strikes");
    lua_pushinteger(L,ss.limit); lua_setfield(L,-2,"limit"); // (§513 E2c-b2 test: ds:28BE)
    lua_pushinteger(L,ss.previous_hour); lua_setfield(L,-2,"previous_hour");
    lua_pushinteger(L,ss.driver); lua_setfield(L,-2,"driver");
    lua_pushinteger(L,ss.port); lua_setfield(L,-2,"port");
    lua_pushinteger(L,g->get_clock()->get_u6_hour_flag()); lua_setfield(L,-2,"hour_flag");
    lua_pushinteger(L,b->ambient_samples()); lua_setfield(L,-2,"samples");
    lua_pushboolean(L,b->ambient_complete()); lua_setfield(L,-2,"complete");
    lua_newtable(L); const std::vector<uint16> &ev=b->ambient_events();
    for(size_t i=0;i<ev.size();++i) { lua_pushinteger(L,ev[i]); lua_rawseti(L,-2,i+1); }
    lua_setfield(L,-2,"sound_events");
    const U6Render::State &rs=b->effect_render_state();
    lua_pushinteger(L,rs.selection); lua_setfield(L,-2,"selection");
    lua_pushinteger(L,rs.musician); lua_setfield(L,-2,"musician");
    lua_pushinteger(L,rs.position); lua_setfield(L,-2,"position");
    lua_pushinteger(L,rs.song); lua_setfield(L,-2,"song");
    lua_pushinteger(L,rs.list.count); lua_setfield(L,-2,"count");
    lua_newtable(L);
    for(int i=0;i<4;++i) { lua_pushinteger(L,rs.list.type[i]); lua_rawseti(L,-2,i+1); }
    lua_setfield(L,-2,"types");
    lua_newtable(L);
    for(int i=0;i<4;++i) { lua_pushinteger(L,rs.list.distance[i]); lua_rawseti(L,-2,i+1); }
    lua_setfield(L,-2,"distances");
    lua_pushinteger(L,g->get_tile_manager()->get_tile_index(861)); lua_setfield(L,-2,"sun");
    lua_pushinteger(L,g->get_tile_manager()->get_tile_index(862)); lua_setfield(L,-2,"bell_tile");
    lua_newtable(L); std::vector<uint32> query; b->selftest_idle_query(query);
    for(size_t i=0;i<query.size();++i) { lua_pushnumber(L,query[i]); lua_rawseti(L,-2,i+1); }
    lua_setfield(L,-2,"query");
    lua_newtable(L); TileManager *tm=g->get_tile_manager();
    for(int i=0;i<tm->get_number_of_animations();++i)
    { lua_pushinteger(L,tm->get_anim_tile(i) < 2048 ? tm->get_tile_index(tm->get_anim_tile(i)) : -1); lua_rawseti(L,-2,i+1); }
    lua_setfield(L,-2,"tiles");
    return 1;
}

/* 109i-5 self-test only: inspect egg membership, or inject/restore an inconsistent actual ownership graph.
 * These raw mutations deliberately bypass bridge hooks so the production sleep preflight can be tested. */
static int nscript_u6_selftest_sleep_graph(lua_State *L)
{
	Game *game=Game::get_game();
	if(!getenv("U6_SELFTEST") || game->get_game_type()!=NUVIE_GAME_U6) return 0;
	int op=luaL_checkinteger(L,1);
	Obj *o=nscript_get_obj_from_args(L,2);
	if(!o) return luaL_error(L,"sleep graph needs an object");
	if(op==0)
	{
		int n=0; std::list<Egg *> *eggs=game->get_egg_manager()->get_egg_list();
		for(std::list<Egg *>::iterator i=eggs->begin();i!=eggs->end();++i) if((*i)->obj==o) ++n;
		lua_pushinteger(L,n); return 1;
	}
	Obj *parent=nscript_get_obj_from_args(L,3);
	if(!parent) return luaL_error(L,"sleep graph needs a parent");
	if(op==1)
	{
		if(U6ObjListBridge::get()->obj_record(o)>=0 || o->get_engine_loc()!=OBJ_LOC_NONE)
			return luaL_error(L,"injected child must be unbound and detached");
		parent->make_container(); parent->container->add(o); o->set_in_container(parent);
	}
	else if(op==2) o->set_in_container(parent); // list stays with its original parent
	else if(op==3)
	{
		if(!parent->container || !parent->container->remove(o)) return luaL_error(L,"injected child disappeared");
		o->set_noloc();
	}
	else return luaL_error(L,"unknown sleep graph operation");
	lua_pushboolean(L,true); return 1;
}

/* plan 107 self-test only (env U6_SELFTEST): one step of the player (Player::moveRelative(dx, dy)), as a key press
   would make it - the vehicle actor sails; returns the player's new x, y */
static int nscript_u6_test_player_step(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL)
		return 0;
	Player *player = Game::get_game()->get_player();
	player->moveRelative((sint16)luaL_checkinteger(L, 1), (sint16)luaL_checkinteger(L, 2));
	MapCoord p = player->get_actor()->get_location();
	lua_pushinteger(L, p.x);
	lua_pushinteger(L, p.y);
	lua_pushboolean(L, player->get_u6_walk_blocked());
	return 3;
}

/* plan 108 self-test only (env U6_SELFTEST): the player's Use of an actor (a horse, the player's own mount), as
   Event::use(Actor *) makes it */
static int nscript_u6_test_use_actor(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL)
		return 0;
	Actor *actor = nscript_get_actor_from_args(L);
	if(actor == NULL)
		return 0;
	Obj *obj = actor->make_obj();
	U6ObjListBridge::get()->use_actor_target = actor->get_actor_num();   // (as Event::use(Actor *), plan 109 §474)
	Game::get_game()->get_usecode()->use_obj(obj, Game::get_game()->get_player()->get_actor());
	U6ObjListBridge::get()->use_actor_target = -1;
	delete_obj(obj);
	return 0;
}

/* plan 109i-21 self-test only (env U6_SELFTEST): the conversation opcode 0x9C HORSE for the actor (U6UseCode::u6_converse_horse) */
static int nscript_u6_test_converse_horse(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL || Game::get_game()->get_game_type() != NUVIE_GAME_U6)
		return 0;
	Actor *actor = nscript_get_actor_from_args(L);
	if(actor == NULL)
		return 0;
	lua_pushboolean(L, static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_converse_horse(actor));
	return 1;
}

/* plan 109 self-test only (env U6_SELFTEST): the player's Use of key k on target t after the target was chosen
   (U6UseCode::u6_use_key, 0x3241E) */
static int nscript_u6_test_use_key(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL || Game::get_game()->get_game_type() != NUVIE_GAME_U6)
		return 0;
	Obj *k = nscript_get_obj_from_args(L, 1);
	Obj *t = nscript_get_obj_from_args(L, 2);
	if(k == NULL || t == NULL)
		return 0;
	static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_use_key(k, t, NULL, t->is_on_map() ? t->x - Game::get_game()->get_player()->get_actor()->get_x() : 0,
			t->is_on_map() ? t->y - Game::get_game()->get_player()->get_actor()->get_y() : 0);
	return 0;
}

// [U6 orig] plan 125: 0x2C20F on a thing (a graze, 0x2CD10); false: refused
static int nscript_u6_object_flash(lua_State *L)
{
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
	lua_pushboolean(L, static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_object_flash(nscript_get_obj_from_args(L, 1)));
	return 1;
}

// [U6 orig] plan 125: u6_square_flash(x, y): 0x2C20F on a record just deleted (Dispel Field 0x229EB) - its X / Y are still there; false: refused
static int nscript_u6_square_flash(lua_State *L)
{
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
	lua_pushboolean(L, U6Actor::u6_flash((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2)));
	return 1;
}

// [U6 orig] plan 125: u6_quake(magnitude, count): Tremor's 0x3914D (U6ObjListBridge::spell_quake); nil: no shadow model, false: refused
static int nscript_u6_quake(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6 || !b->active()) return 0;
	lua_pushboolean(L, b->spell_quake((uint16)luaL_checkinteger(L, 1), (uint16)luaL_checkinteger(L, 2)));
	return 1;
}

/* [U6 orig] plan 125: u6_wing(step, x, y): Wing Strike's flying thing 0x2502C (U6ObjListBridge::wing): 0 made, 1..10 one square on, 11 gone.
 * 1: over the target's column, 0: not, false: refused; nil: no shadow model */
static int nscript_u6_wing(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	const int step = (int)luaL_checkinteger(L, 1);
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6 || (step != 11 && !b->active())) return 0;
	const int over = b->wing(step, (int)luaL_optinteger(L, 2, 0), (int)luaL_optinteger(L, 3, 0));
	if(over < 0) lua_pushboolean(L, false); else lua_pushinteger(L, over);
	return 1;
}

// [U6 orig] 0x2C2E5: production Lua object-hit bridge (plan 109d).
static int nscript_u6_object_damage(lua_State *L)
{
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6) return 0;
	Obj *obj = nscript_get_obj_from_args(L, 1);
	int amount = (int)luaL_checkinteger(L, 2);
	lua_pushboolean(L, static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_object_damage(obj,amount));
	return 1;
}

/* plan 109 self-test only (env U6_SELFTEST): opening chest c in actor a's inventory window (0x1595D's trap, as
   InventoryWidget::try_click makes it); returns whether a trap went off */
static int nscript_u6_test_window_open(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL)
		return 0;
	Obj *c = nscript_get_obj_from_args(L, 1);
	Actor *a = nscript_get_actor_from_args(L, 2);
	if(c == NULL || a == NULL)
		return 0;
	lua_pushboolean(L, Game::get_game()->get_usecode()->window_open_trap(c, a));
	return 1;
}

/* U6_SELFTEST only: inject the selection boundary, then run the real widget or keyboard handler (plan 109c).
 * Returns opened, mode, original-container retained, and widget selection cleared (nil for keyboard).
 * No mouse routing or drawing is simulated. */
static int nscript_u6_test_window_click(lua_State *L)
{
	Game *game = Game::get_game();
	if(getenv("U6_SELFTEST") == NULL || game->get_game_type() != NUVIE_GAME_U6) return 0;
	Obj *obj = nscript_get_obj_from_args(L, 1);
	Actor *actor = nscript_get_actor_from_args(L, 2);
	Obj *shown = lua_isnoneornil(L, 3) ? NULL : nscript_get_obj_from_args(L, 3);
	std::string kind = luaL_checkstring(L, 4);
	if(!obj || !actor) return 0;
	bool opened = false, retained = false, cleared = false;
	if(kind == "keyboard")
	{
		InventoryView *view = game->get_view_manager()->get_inventory_view();
		InventoryWidget *widget = view->get_inventory_widget();
		Actor *old_actor = widget->get_actor(); Obj *old_container = widget->get_container();
		widget->set_actor(actor); widget->set_container(shown);
		view->select_obj(obj);
		opened = widget->get_container() == obj;
		retained = widget->get_container() == shown;
		widget->set_actor(old_actor); widget->set_container(old_container);
	}
	else if(kind == "inventory")
	{
		struct TestWidget : InventoryWidget
		{
			TestWidget(Configuration *cfg) : InventoryWidget(cfg) {}
			bool click(Obj *o, Actor *a, Obj *shown, bool &retained, bool &cleared)
			{
				actor = a; container_obj = shown; selected_obj = o; try_click();
				retained = container_obj == shown; cleared = selected_obj == NULL && ready_obj == NULL;
				return container_obj == o;
			}
		} widget(game->get_config());
		opened = widget.click(obj,actor,shown,retained,cleared);
	}
	else if(kind == "container")
	{
		struct TestWidget : ContainerWidget
		{
			TestWidget(Configuration *cfg) : ContainerWidget(cfg) {}
			bool click(Obj *o, Actor *a, Obj *shown, bool &retained, bool &cleared)
			{
				actor = a; container_obj = shown; selected_obj = o; try_click();
				retained = container_obj == shown; cleared = selected_obj == NULL && ready_obj == NULL;
				return container_obj == o;
			}
		} widget(game->get_config());
		opened = widget.click(obj,actor,shown,retained,cleared);
	}
	lua_pushboolean(L, opened);
	lua_pushinteger(L, (int)game->get_event()->get_mode());
	lua_pushboolean(L, retained);
	if(kind == "keyboard") lua_pushnil(L);
	else lua_pushboolean(L, cleared);
	return 4;
}

// 109h: real classic inventory handlers from a supplied window/cursor boundary, not SDL routing/drawing.
// kind, shown container, visible slot (zero-based), scroll rows. Returns mode, valid selection X/Y.
static int nscript_u6_test_crate_select(lua_State *L)
{
	Game *game = Game::get_game();
	if(!getenv("U6_SELFTEST") || game->get_game_type() != NUVIE_GAME_U6) return 0;
	std::string kind = luaL_checkstring(L,1);
	Obj *shown = nscript_get_obj_from_args(L,2);
	int slot = (int)luaL_checkinteger(L,3), scroll = (int)luaL_optinteger(L,4,0);
	Event *event = game->get_event();
	InventoryView *view = game->get_view_manager()->get_inventory_view();
	InventoryWidget *widget = view->get_inventory_widget();
	Actor *old_actor = widget->get_actor(); Obj *old_container = widget->get_container();
	if(kind != "double" && event->get_mode() == MOVE_MODE) event->newAction(USE_MODE);
	if(kind != "double" && event->get_mode() != INPUT_MODE) return luaL_error(L,"crate selection needs input mode");
	game->get_view_manager()->set_inventory_mode(); // install/layout the real view before using pixel cursor positions
	game->get_view_manager()->u6_panel_refresh(); // plan 109 §513 2b-2: the view change's 033A before the fixture
	widget->set_actor(game->get_player()->get_actor()); widget->set_container(shown);
	for(int i = 0; i < scroll; ++i) widget->down_arrow();
	SDL_Rect area = widget->GetRect();
	int x = area.x+8+16*(slot%4)+8, y = area.y+16+16*(slot/4)+8;
	if(kind == "keyboard")
	{
		view->moveCursorToInventory(slot%4,slot/4);
		view->moveCursorRelative(0,0); // refresh pixel cursor as the real arrow-key handler does
		view->select_objAtCursor();
	}
	else if(kind == "top-keyboard")
	{
		view->moveCursorToTop(); view->select_objAtCursor();
	}
	else if(kind == "top-mouse") widget->MouseUp(area.x+40,area.y+8,1);
	else if(kind == "mouse") widget->MouseDown(x,y,1);
	else if(kind == "right")
	{
		CommandBar *bar = game->get_command_bar();
		sint8 old = bar->get_selected_action();
		bar->set_selected_action(7); // Use (the selected command already requested its target)
		widget->MouseDown(x,y,3);
		bar->set_selected_action(old);
	}
	else if(kind == "double") { widget->MouseDown(x,y,1); widget->MouseDouble(x,y,1); }
	else if(kind == "gump")
	{
		struct TestWidget : ContainerWidget
		{
			TestWidget(Configuration *cfg) : ContainerWidget(cfg) {}
			void click(Actor *a, Obj *c, int slot, int scroll)
			{
				actor = a; container_obj = c; cols = 3; rows = 4; row_offset = scroll;
				MouseDown(area.x+16*(slot%cols)+8,area.y+16*(slot/cols)+8,1);
			}
		} gump(game->get_config());
		gump.click(game->get_player()->get_actor(),shown,slot,scroll);
	}
	else if(kind == "gump-keyboard")
	{
		struct TestWidget : ContainerWidgetGump
		{
			TestWidget(Configuration *cfg) : ContainerWidgetGump(cfg) {}
			void click(Actor *a, Obj *c, int slot, int scroll)
			{
				actor = a; container_obj = c; cols = 3; rows = 4; row_offset = scroll;
				SDL_Keysym key; memset(&key,0,sizeof(key));
				key.sym = SDLK_DOWN;
				for(int i = 0; i < slot/cols; ++i) KeyDown(key);
				key.sym = SDLK_RIGHT;
				for(int i = 0; i < slot%cols; ++i) KeyDown(key);
				key.sym = SDLK_RETURN; KeyDown(key);
			}
		} gump(game->get_config());
		gump.click(game->get_player()->get_actor(),shown,slot,scroll);
	}
	else return luaL_error(L,"unknown crate selection kind");
	lua_pushinteger(L,event->get_mode());
	EventInput *input = event->get_input();
	lua_pushboolean(L,input->use_square_valid);
	lua_pushinteger(L,input->use_x); lua_pushinteger(L,input->use_y);
	widget->set_actor(old_actor); widget->set_container(old_container);
	return 4;
}

static int nscript_objlist_seek(lua_State *L)
{
	uint32 position = (uint32)lua_tointeger(L, 1);
	if(g_objlist_file)
		g_objlist_file->seek(position);

	return 0;
}

/***
   Read a 1 byte integer number from the current position in the objlist data.
   The current position is incremented by 1 after the read.
   @function objlist_read1
   @return value
 */
static int nscript_objlist_read1(lua_State *L)
{
  if(g_objlist_file)
  {
    lua_pushinteger(L, g_objlist_file->read1());
    return 1;
  }

  return 0;
}

/***
   Overwrite objlist data at the current position with a 1 byte unsigned number.
   The current position is incremented by 1 after the write.
   @function objlist_write1
   @param value number to write. This number will be cast to uint8
   @return true on success false on failure

 */
static int nscript_objlist_write1(lua_State *L)
{
  bool ret = false;
  uint8 value = (uint8)lua_tointeger(L, 1);
  if(g_objlist_file)
  {
    ret = g_objlist_file->write1(value);
  }

  lua_pushboolean(L, ret);
  return 1;
}

/***
   Read a 2 byte integer number from the current position in the objlist data.
   The current position is incremented by 2 after the read.
   @function objlist_read2
   @return value
 */
static int nscript_objlist_read2(lua_State *L)
{
	if(g_objlist_file)
	{
		lua_pushinteger(L, g_objlist_file->read2());
		return 1;
	}

	return 0;
}

/***
   Overwrite objlist data at the current position with a 2 byte unsigned number.
   The current position is incremented by 2 after the write.
   @function objlist_write2
   @param value number to write. This number will be cast to uint16
   @return true on success false on failure

 */
static int nscript_objlist_write2(lua_State *L)
{
	bool ret = false;
	uint16 value = (uint16)lua_tointeger(L, 1);
	if(g_objlist_file)
	{
		ret = g_objlist_file->write2(value);
	}

	lua_pushboolean(L, ret);
	return 1;
}

/***
Get the currently selected UI style
@function game_get_ui_style
@return The UI style

-   0 = Original style
-   1 = New style
-   2 = Original+ cutoff map
-   3 = Original+ full map
 */
static int nscript_game_get_ui_style(lua_State *L)
{
  lua_pushinteger(L, Game::get_game()->get_game_style());
  return 1;
}

/***
Get the player name
@function player_get_name
@return string player name
@within player
 */
static int nscript_player_get_name(lua_State *L)
{
   Player *player = Game::get_game()->get_player();
   if(player)
   {
      lua_pushstring(L, player->get_name());
      return 1;
   }

   return 0;
}

/***
Get the gender of the player
@function player_get_gender
@return

- 0 = Male
- 1 = Female
@within player
 */
static int nscript_player_get_gender(lua_State *L)
{
  uint8 gender = 0;
  Player *player = Game::get_game()->get_player();
  if(player)
  {
    gender = player->get_gender();
  }

  lua_pushinteger(L, gender);
  return 1;
}

/***
Get the location of the player
@function player_get_location
@treturn MapCoord
@within player
 */
static int nscript_player_get_location(lua_State *L)
{
   Player *player = Game::get_game()->get_player();

   uint16 x, y;
   uint8 z;

   player->get_actor()->get_location(&x, &y, &z);

   lua_newtable(L);
   lua_pushstring(L, "x");
   lua_pushinteger(L, x);
   lua_settable(L, -3);

   lua_pushstring(L, "y");
   lua_pushinteger(L, y);
   lua_settable(L, -3);

   lua_pushstring(L, "z");
   lua_pushinteger(L, z);
   lua_settable(L, -3);

   return 1;
}

/***
Get the player's karma value (U6)
@function player_get_karma
@return karma value
@within player
 */
static int nscript_player_get_karma(lua_State *L)
{
	Player *player = Game::get_game()->get_player();
	lua_pushinteger(L, player->get_karma());
	return 1;
}

/***
Set the karma value for the player (U6)
@function player_set_karma
@param value new karma value
@within player
 */
static int nscript_player_set_karma(lua_State *L)
{
	Player *player = Game::get_game()->get_player();
	player->set_karma((uint8)lua_tointeger(L, 1));
	return 0;
}

/***
Decrement the player's alcohol counter (U6)

If value is greater than the counter the the counter is left at zero.
@function player_dec_alcohol
@param value number to decrement counter by
@within player
 */
static int nscript_player_dec_alcohol(lua_State *L)
{
	Player *player = Game::get_game()->get_player();
	player->dec_alcohol((uint8)lua_tointeger(L, 1));
	return 0;
}

/***
Check to see if the party is currently in combat mode
@function party_is_in_combat_mode
@treturn boolean true if the party is in combat mode otherwise false
@within party
 */
/***
U6: the original party-mode reset 0x2B1AC (combat off, worktypes, Shamino warning re-armed)
@function party_mode_reset
@within party
 */
static int nscript_party_mode_reset(lua_State *L)
{
	Game::get_game()->get_party()->u6_party_mode_reset();
	return 0;
}

static int nscript_party_is_in_combat_mode(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	lua_pushboolean(L, party->is_in_combat_mode());
	return 1;
}

/***
Toggle combat mode
@function party_set_combat_mode
@tparam boolean value
@within party
 */
static int nscript_party_set_combat_mode(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	party->set_in_combat_mode(lua_toboolean(L, 1));
	return 0;
}

/***
Set party mode. The first member in the party becomes the leader.
@function party_set_party_mode
@within party
 */
static int nscript_party_set_party_mode(lua_State *L)
{
	Player *player = Game::get_game()->get_player();
	player->set_party_mode(player->get_party()->get_actor(0));

	return 0;
}

/***
U6: the original party mode 0x13B62 (roster 0 controlled, uncharmed members follow, solo mode given up; plan 109i-20)
@function party_u6_party_mode
@within party
 */
static int nscript_party_u6_party_mode(lua_State *L)
{
	Game::get_game()->get_party()->u6_party_mode();
	return 0;
}

// plan 109 §458: a vehicle path not translated yet (a typed stop with the shadow; nothing without it)
static int nscript_u6_ship_break(lua_State *L)
{
   lua_pushboolean(L, U6ObjListBridge::get()->ship_break());
   return 1;
}

static int nscript_u6_vehicle_untranslated(lua_State *L)
{
	const char *why = luaL_checkstring(L, 1);
	if(U6ObjListBridge::get()->active()) U6ObjListBridge::get()->vehicle_untranslated(why);
	return 0;
}

// plan 109 §469: 0x2994E aboard - the party taken out of the vehicle (record 0 stays on the map)
static int nscript_party_u6_arrest_aboard(lua_State *L)
{
	lua_pushboolean(L, Game::get_game()->get_party()->u6_arrest_aboard());
	return 1;
}

// plan 109 §458: 0x1890C aboard - the selection 0x13AE6(0) leaves the vehicle (record 0 stays on the map)
static int nscript_party_u6_raise_selection(lua_State *L)
{
	lua_pushboolean(L, Game::get_game()->get_party()->u6_raise_selection());
	return 1;
}

/***
U6: the original combat entry 0x2B0B8 (combat worktypes, no targets, the designated member WT 2, ds:2CC4)
@function party_u6_combat_entry
@within party
 */
static int nscript_party_u6_combat_entry(lua_State *L)
{
	Game::get_game()->get_party()->u6_combat_entry();
	return 0;
}

/***
U6: the original controlled-member fix-up 0x2A8DA (plan 109i-41a-1b-2)
@function party_u6_control_fixup
@within party
 */
static int nscript_party_u6_control_fixup(lua_State *L)
{
	Game *g = Game::get_game();
	if(lua_toboolean(L, 1))                               // plan 113o O4: record 0's bits alone (before 0x2A86A), in the attack spell window
	{
		if(g->get_player()->u6_cast_win) g->get_party()->u6_window_fixup(true);
		return 0;
	}
	if(lua_toboolean(L, 2))                               // plan 131 U14: aboard, record 0's bits before 0x2A86A (outside that window)
	{
		g->get_party()->u6_aboard_bits();
		return 0;
	}
	g->get_party()->u6_control_fixup();
	return 0;
}

/***
Move party to a given map location
@function party_move
@tparam MapCoord|x,y,z location map location to move party to.
@within party
 */
static int nscript_party_move(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	uint16 x, y;
	uint8 z;

	if(nscript_get_location_from_args(L, &x, &y, &z) == false)
		return 0;

	party->move(x, y, z);

	return 0;
}

/***
Walk party members to an entrance and teleport them to the exit on the other side.

__Warning:__ This function uses an old timer based class. So it will execute synchronously on subsequent calls to the main update loop.

__FIXME:__ This logic should probably be done in pure script with pathfinder helper functions. ;-)

@function party_use_entrance
@tparam x,y,z entrance entrance location
@tparam MapCoord|x,y,z exit exit location
@within party
 */
static int nscript_party_use_entrance(lua_State *L)
{
  Party *party = Game::get_game()->get_party();

  MapCoord entrance;
  MapCoord exit;

  if(nscript_get_location_from_args(L, &entrance.x, &entrance.y, &entrance.z) == false)
    return 0;
  if(nscript_get_location_from_args(L, &exit.x, &exit.y, &exit.z, 4) == false)
    return 0;

  party->walk(&entrance, &exit);

  return 0;
}

/***
Move player to given map location
@function player_move
@tparam MapCoord|x,y,z location map location to move player to.
@bool teleport spawn eggs if true
@within player
 */
static int nscript_player_move(lua_State *L)
{
	Player *player = Game::get_game()->get_player();
	uint16 x, y;
	uint8 z;

	if(nscript_get_location_from_args(L, &x, &y, &z) == false)
		return 0;

	// [U6 orig] plan 109i-42-1: a teleport (the arrest, Help / death) is 0x18668 in mode 0
	if(lua_toboolean(L, 4) && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		player->u6_teleport(x, y, z);
	else
		player->move(x, y, z, lua_toboolean(L, 4));

	return 0;
}

/* u6_selftest_move(rel_x, rel_y, dir_x, dir_y): run the Move command on the square (rel_x, rel_y) from the
 * player and push it by (dir_x, dir_y), as the keyboard does (PUSH_MODE -> pushFrom -> pushTo). Returns the
 * event mode afterwards. Registered only with U6_SELFTEST set (plan 28 2b-2b self-test). */
static int nscript_u6_selftest_move(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	sint16 rx = (sint16)luaL_checkinteger(L, 1), ry = (sint16)luaL_checkinteger(L, 2);
	sint16 dx = (sint16)luaL_checkinteger(L, 3), dy = (sint16)luaL_checkinteger(L, 4);

	event->newAction(PUSH_MODE);            // asks for the target (INPUT_MODE)
	if(event->get_mode() == INPUT_MODE)
		event->endAction();                  // the target was given: back to PUSH_MODE
	bool asked = false;
	if(event->get_mode() == PUSH_MODE)
	{
		event->pushFrom(rx, ry);
		asked = (event->get_mode() == INPUT_MODE); // pushFrom asked for the direction
	}
	if(asked)
	{
		event->endAction();                  // the direction was given
		event->pushTo(dx, dy, PUSH_FROM_OBJECT);
	}
	for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE && event->get_mode() != INPUT_MODE; k++)
		event->endAction();
	if(event->get_mode() == INPUT_MODE)    // should not happen: leave the input mode too
	{
		event->endAction();
		if(event->get_mode() != MOVE_MODE)
			event->endAction();
	}
	lua_pushboolean(L, asked);
	return 1;
}

/* u6_selftest_move_inv(obj, actor_num, target_obj, qty_text, escape): the keyboard Move of an inventory object
 * through the same Event steps as the inventory view: PUSH_MODE -> select_view_obj(obj, holder) -> the quantity
 * answer (qty_text, or ESC) when asked -> select_actor(actor_num) or select_obj(target_obj) (nil and 0: cancel).
 * Registered only with U6_SELFTEST set (plan 28 14). Returns whether the quantity was asked. */
static int nscript_u6_selftest_move_inv(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	Obj *src = nscript_get_obj_from_args(L, 1);
	Actor *target_actor = NULL;
	if(lua_tointeger(L, 2) != 0)
		target_actor = Game::get_game()->get_actor_manager()->get_actor((uint8)lua_tointeger(L, 2));
	Obj *target_obj = lua_isnoneornil(L, 3) ? NULL : nscript_get_obj_from_args(L, 3);
	std::string text = lua_isstring(L, 4) ? lua_tostring(L, 4) : "";
	bool escape = lua_toboolean(L, 5);
	bool asked = false;

	event->newAction(PUSH_MODE);                       // asks for the object (INPUT_MODE)
	if(event->get_mode() == INPUT_MODE)
		event->select_view_obj(src, src->get_actor_holding_obj());
	if(event->get_mode() == INPUT_MODE && event->u6_inv_waiting_quantity())
	{
		asked = true;
		Game::get_game()->get_scroll()->set_input_mode(false);
		event->endAction();                            // back to PUSH_MODE, as after the text input
		event->u6_move_inv_quantity(text, escape);
	}
	if(event->get_mode() == INPUT_MODE && lua_isstring(L, 7)) // plan 109 §513 R2b-2c-2 (test only): Alt + keypad codes typed during "To " (as
	{                                                       // the op alt-digits: 0x17099 takes the panel codes inside the pick, then goes on)
		const char *str = lua_tostring(L, 7); SDL_Keymod old = SDL_GetModState(); SDL_SetModState((SDL_Keymod)(old | KMOD_LALT));
		for(const char *c = str; *c; c++)
		{
			if(*c < '0' || *c > '9') continue;
			SDL_Event ev; memset(&ev, 0, sizeof(ev)); ev.type = SDL_KEYDOWN; ev.key.state = SDL_PRESSED; ev.key.keysym.mod = KMOD_LALT;
			ev.key.keysym.sym = *c == '0' ? SDLK_KP_0 : (SDL_Keycode)(SDLK_KP_1 + (*c - '1'));
			ev.key.keysym.scancode = *c == '0' ? SDL_SCANCODE_KP_0 : (SDL_Scancode)(SDL_SCANCODE_KP_1 + (*c - '1'));
			event->u6_command_checkpoint();
			if(GUI::get_gui()->HandleEvent(&ev) == GUI_PASS) event->handleEvent(&ev);
		}
		SDL_SetModState(old);
	}
	if(event->get_mode() == INPUT_MODE)
	{
		if(target_actor)
			event->select_actor(target_actor);
		else if(target_obj && lua_toboolean(L, 6)) // plan 109 §513 3b-1 (test only): as InventoryView's pick - the object and its holder
			event->select_view_obj(target_obj, target_obj->get_actor_holding_obj());
		else if(target_obj)
			event->select_obj(target_obj, NULL);
		else
			event->cancelAction();
	}
	for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
		event->endAction();
	lua_pushboolean(L, asked);
	return 1;
}

/* Answer an open "How many? " (inventory Move or Drop) through the real text input: the keys reach
 * MsgScroll::KeyDown, then Event::doAction as Event::update does when the scroll has input. */
static bool u6_selftest_answer(const std::string &text, bool escape)
{
	Event *event = Game::get_game()->get_event();
	MsgScroll *scroll = Game::get_game()->get_scroll();
	if(event->get_mode() != INPUT_MODE || !(event->u6_inv_waiting_quantity() || event->u6_drop_waiting_quantity()))
		return false;
	SDL_Keysym k;
	memset(&k, 0, sizeof(k));
	for(size_t i = 0; i < text.size() && !escape; i++)
	{
		k.sym = (SDL_Keycode)text[i];
		scroll->KeyDown(k);
	}
	k.sym = escape ? SDLK_ESCAPE : SDLK_RETURN;
	scroll->KeyDown(k);
	if(event->get_mode() == INPUT_MODE && scroll->has_input())
		event->doAction();
	return true;
}

/* u6_selftest_drag(kind, src, actor_num, hit_obj, shown_cont, up_icon, qty_text, escape, leave): a UI drop as the widgets
 * hand it to Event (plan 28 22): kind "inv" = Event::u6_drag_inv(src, actor, hit_obj, shown_cont, up_icon) (an
 * inventory or container view), "actor" = Event::u6_drag_actor(src, actor) (a portrait / the actor's square), "doll"
 * = Event::u6_drag_doll(src, actor) (the actor's doll, plan 32). When
 * the quantity is asked, the answer goes through the real text input: the keys reach MsgScroll::KeyDown, then
 * Event::doAction as Event::update does when the scroll has input; leave = true keeps the question open, and kind
 * "answer" (no drop) answers an open one. Returns the U6DragResult (-1 for "answer") and whether asked.
 * Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_drag(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	std::string kind = luaL_checkstring(L, 1);
	Obj *src = kind == "answer" ? NULL : nscript_get_obj_from_args(L, 2);
	Actor *actor = NULL;
	if(lua_tointeger(L, 3) != 0)
		actor = Game::get_game()->get_actor_manager()->get_actor((uint8)lua_tointeger(L, 3));
	Obj *hit_obj = lua_isnoneornil(L, 4) ? NULL : nscript_get_obj_from_args(L, 4);
	Obj *shown_cont = lua_isnoneornil(L, 5) ? NULL : nscript_get_obj_from_args(L, 5);
	bool up_icon = lua_toboolean(L, 6);
	std::string text = lua_isstring(L, 7) ? lua_tostring(L, 7) : "";
	bool escape = lua_toboolean(L, 8);
	bool leave = lua_toboolean(L, 9);

	int r = -1;
	event->u6_drop_instant = true; // an answer may finish a dragged Drop: land without the flight
	if(kind == "actor")
		r = (int)event->u6_drag_actor(src, actor);
	else if(kind == "inv")
		r = (int)event->u6_drag_inv(src, actor, hit_obj, shown_cont, up_icon);
	else if(kind == "doll")
		r = (int)event->u6_drag_doll(src, actor);
	bool asked = !leave && (kind == "answer" || r == (int)U6DRAG_DONE) && u6_selftest_answer(text, escape);
	event->u6_drop_instant = false;
	lua_pushinteger(L, r);
	lua_pushboolean(L, asked);
	return 2;
}

/* u6_selftest_drag_map(src, x, y, qty_text, escape, leave): an inventory object dropped on the map square x,y as
 * MapWindow hands it to Event::u6_drag_map (plan 28 23); the Drop lands without the flight (u6_drop_instant) and a
 * quantity question is answered through the real text input unless leave. Returns the U6DragResult and whether
 * asked. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_drag_map(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	Obj *src = nscript_get_obj_from_args(L, 1);
	if(src == NULL)
		return luaL_error(L, "u6_selftest_drag_map: no object");
	uint16 x = (uint16)luaL_checkinteger(L, 2), y = (uint16)luaL_checkinteger(L, 3);
	std::string text = lua_isstring(L, 4) ? lua_tostring(L, 4) : "";
	bool escape = lua_toboolean(L, 5);
	bool leave = lua_toboolean(L, 6);
	Actor *holder = src->get_actor_holding_obj();
	uint8 z = holder ? holder->get_z() : Game::get_game()->get_player()->get_actor()->get_z();

	event->u6_drop_instant = true;
	int r = (int)event->u6_drag_map(src, x, y, z);
	bool asked = !leave && r == (int)U6DRAG_DONE && u6_selftest_answer(text, escape);
	event->u6_drop_instant = false;
	lua_pushinteger(L, r);
	lua_pushboolean(L, asked);
	return 2;
}

/* u6_selftest_ready(obj): Event::ready as the inventory view and the doll call it (plan 28 24), with the object's
 * holder. Returns whether the object is readied. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_ready(lua_State *L)
{
	Obj *obj = nscript_get_obj_from_args(L, 1);
	if(obj == NULL)
		return luaL_error(L, "u6_selftest_ready: no object");
	// plan 109 §513 C2a-2 (test only): a panel Ready picks from the shown member, so its cache (0x1E2B5's fill) is the
	// holder's - show the holder as the inventory view does for the Ready, then put the previous member back
	Game *g = Game::get_game();
	Actor *holder = obj->get_actor_holding_obj();
	InventoryView *iv = g->get_view_manager()->get_inventory_view();
	// (a locked view - an NPC's inventory shown - is left as it is)
	bool shown = holder && g->get_game_type() == NUVIE_GAME_U6 && !g->is_new_style() && g->get_party()->contains_actor(holder)
	             && !iv->selftest_locked();
	uint8 old = iv->get_party_member_num();
	const sint16 old_oob = g->get_view_manager()->u6_oob; // (plan 109 §513 W6-1b-2b-1: the test helper puts 04B3 back as it was)
	View *old_view = g->get_view_manager()->get_current_view();
	uint8 old_view_member = old_view ? old_view->get_party_member_num() : 0;
	if(shown)
	{
		g->get_view_manager()->set_inventory_mode();
		iv->set_party_member((uint8)g->get_party()->get_member_num(holder));
	}
	bool r = g->get_event()->ready(obj, holder);
	if(shown)
	{
		iv->set_party_member(old);
		if(old_view && old_view != (View *)iv)
		{
			g->get_view_manager()->set_current_view(old_view); // (Move's acting member follows the shown view: 3b-3)
			old_view->set_party_member(old_view_member);       // (set_current_view copies the inventory's member)
		}
		if(old_oob >= 0) g->get_view_manager()->u6_oob = old_oob;
	}
	lua_pushboolean(L, r);
	return 1;
}

/* u6_selftest_unready(obj): Event::unready as the doll calls it (plan 28 25). Returns its result. Registered only with
 * U6_SELFTEST. */
static int nscript_u6_selftest_unready(lua_State *L)
{
	Obj *obj = nscript_get_obj_from_args(L, 1);
	if(obj == NULL)
		return luaL_error(L, "u6_selftest_unready: no object");
	lua_pushboolean(L, Game::get_game()->get_event()->unready(obj));
	return 1;
}

/* u6_selftest_new_action(name): start the command "get", "cast", "move" or "drop" with Event::newAction as the keyboard
 * does (Drop: set_drop_from_key first, as ActionDrop), then cancel it (back to MOVE_MODE). Returns newAction's result
 * (false: refused, e.g. aboard a vehicle), whether a target or spell was being asked for, and whether the mode right
 * after newAction was MOVE_MODE. Registered only with U6_SELFTEST (plan 30). */
/* u6_selftest_attack_begin(): the Attack command as the keyboard starts it (Event::newAction(ATTACK_MODE)) from MOVE_MODE
 * (plan 109i-42 §149). Returns whether ATTACK_MODE followed. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_attack_begin(lua_State *L)
{
	Game *g = Game::get_game();
	Event *event = g->get_event();
	if(event->get_mode() != MOVE_MODE)
		return luaL_error(L, "u6_selftest_attack_begin: not in MOVE_MODE");
	// plan 109i-42 §194: "key" as the keyboard's ActionAttack (0x13CE9), "icon" as the command bar (0x81 -> 0x1416A)
	std::string how = lua_gettop(L) >= 1 && lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
	if(how == "key")
		ActionAttack(NULL);
	else if(how == "icon")
		g->get_command_bar()->try_selected_action(0);
	else
		event->newAction(ATTACK_MODE);
	lua_pushboolean(L, event->get_mode() == ATTACK_MODE);
	MapCoord c = g->get_map_window()->get_cursorCoord();
	lua_pushinteger(L, c.x);
	lua_pushinteger(L, c.y);
	return 3;
}

/* u6_selftest_attack_at(x, y): in ATTACK_MODE the cursor put on the square x,y (relative to the map window, as
 * Player::attack_select_init does) and Return (Event::doAction -> Event::attack, plan 109i-42 §149). The square must be
 * one the direction keys could reach (Player::weapon_can_hit, Event::move); the cursor is read back. Returns whether
 * ATTACK_MODE (a next weapon) or MOVE_MODE (the command ended) followed. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_attack_at(lua_State *L)
{
	uint16 x = (uint16)luaL_checkinteger(L, 1), y = (uint16)luaL_checkinteger(L, 2);
	Game *g = Game::get_game();
	Event *event = g->get_event();
	if(event->get_mode() != ATTACK_MODE)
		return luaL_error(L, "u6_selftest_attack_at: not in ATTACK_MODE");
	bool far = lua_gettop(L) >= 3 && lua_toboolean(L, 3);   // plan 109i-42 §194: a mouse pick beyond the range
	if(!far && !g->get_player()->weapon_can_hit(x, y))
		return luaL_error(L, "u6_selftest_attack_at: the square is out of the weapon's range");
	MapWindow *mw = g->get_map_window();
	uint16 mx, my;
	uint8 mz;
	mw->get_pos(&mx, &my, &mz);
	mw->moveCursor(x - mx, y - my);
	MapCoord c = mw->get_cursorCoord();
	if(c.x != x || c.y != y)
		return luaL_error(L, "u6_selftest_attack_at: the cursor is not on the square");
	event->doAction();
	lua_pushboolean(L, event->get_mode() == ATTACK_MODE);
	lua_pushboolean(L, event->get_mode() == MOVE_MODE);
	MapCoord after = mw->get_cursorCoord();             // plan 109i-42 §194: where the next weapon's prompt left the cursor
	lua_pushinteger(L, after.x);
	lua_pushinteger(L, after.y);
	return 4;
}

static int nscript_u6_selftest_new_action(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	std::string name = luaL_checkstring(L, 1);
	EventMode m;
	if(name == "get")
		m = GET_MODE;
	else if(name == "cast")
		m = CAST_MODE;
	else if(name == "move")
		m = PUSH_MODE;
	else if(name == "drop")
		m = DROP_MODE;
	else if(name == "attack")
		m = ATTACK_MODE;
	else if(name == "combat")
		m = COMBAT_MODE;
	else if(name == "rest")
		m = REST_MODE;
	else if(name == "party" || name == "solo1")
		m = MOVE_MODE;                     // keys only: '0' party mode, '1' solo mode as member 0
	else
		return luaL_error(L, "u6_selftest_new_action: unknown command");
	if(event->get_mode() != MOVE_MODE)
		return luaL_error(L, "u6_selftest_new_action: not in MOVE_MODE");

	// plan 109i-42 §210: "key" delivers the bound key as SDL does (GUI::HandleEvent, then Event::handleEvent ->
	// KeyBinder::DoAction and its action function), else Event::newAction directly
	bool key = lua_gettop(L) >= 2 && std::string(luaL_checkstring(L, 2)) == "key";
	if(m == MOVE_MODE && !key)
		return luaL_error(L, "u6_selftest_new_action: party / solo1 need \"key\"");
	bool r;
	if(key)
	{
		static const struct { const char *n; SDL_Keycode sym; SDL_Scancode sc; } keys[] = {
			{ "get", SDLK_g, SDL_SCANCODE_G }, { "cast", SDLK_c, SDL_SCANCODE_C }, { "move", SDLK_m, SDL_SCANCODE_M },
			{ "drop", SDLK_d, SDL_SCANCODE_D }, { "attack", SDLK_a, SDL_SCANCODE_A }, { "combat", SDLK_b, SDL_SCANCODE_B },
			{ "rest", SDLK_r, SDL_SCANCODE_R }, { "party", SDLK_0, SDL_SCANCODE_0 }, { "solo1", SDLK_1, SDL_SCANCODE_1 } };
		SDL_Event ev;
		memset(&ev, 0, sizeof(ev));
		ev.type = SDL_KEYDOWN;
		ev.key.state = SDL_PRESSED;
		ev.key.keysym.mod = KMOD_NONE;
		for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
			if(name == keys[i].n) { ev.key.keysym.sym = keys[i].sym; ev.key.keysym.scancode = keys[i].sc; }
		if(GUI::get_gui()->HandleEvent(&ev) == GUI_PASS)
			event->handleEvent(&ev);
		r = event->get_mode() != MOVE_MODE;
	}
	else
	{
		if(m == DROP_MODE)
			event->set_drop_from_key(true);
		r = event->newAction(m);
	}
	bool idle = (event->get_mode() == MOVE_MODE);
	bool asking = (event->get_mode() == INPUT_MODE || event->get_mode() == KEYINPUT_MODE);
	if(event->get_mode() == KEYINPUT_MODE)   // the spell view is open: as SpellView::cancel_spell
	{
		event->set_mode(CAST_MODE);
		event->cancelAction();
	}
	else if(event->get_mode() == INPUT_MODE)
		event->cancelAction();
	for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
		event->endAction();
	lua_pushboolean(L, r);
	lua_pushboolean(L, asking);
	lua_pushboolean(L, idle);
	return 3;
}

/* u6_selftest_spell_view(cmd, ...) (plan 109i-42 §186, U6_SELFTEST only): the spell list view as the player drives it.
 *  "cast"        Event::newAction(CAST_MODE) from MOVE_MODE -> newAction's result, the view open (KEYINPUT_MODE)
 *  "look", book  Look-, then the book picked (Event::select_obj) -> the view open
 *  "state"       SpellView::u6_selftest_state() (nil when the view is not the current view)
 *  "move", d     a cursor move (0 up, 1 down, 2 left, 3 right)
 *  "enter"       the view's DO_ACTION_KEY branch (Look: the description, Enchant: select_spell_num); for Cast (GUI_PASS)
 *                the key's Event path (Magic::callback passes DO_ACTION -> endAction -> doAction), as Event::target_spell
 *  "cancel"      SpellView::cancel_spell (§189: the production function)
 *  "mapclick", x, y (§190) a left press on map square (x, y) through SpellView::MouseDown (the map left of the view)
 *  "mouse", x, y, b (§189) SpellView::MouseDown at (x, y) inside the view; "target" (§189) Event's input target
 *  "press", key  (§187) up / down / left / right / home / end / kp7 / kp3 / return through SpellView::KeyDown -> "pass" / "yum"
 *  "key", k      (§188) a-z / backspace / return / space as SDL delivers it (GUI first, then Event) -> "pass" / "yum"
 *  "page"        (§187) SpellView::u6_selftest_page() (nil when the view is not current); "click", row; "button", 0 / 1;
 *                "wheel", step
 * Returns the mode name after the command as the last value. */
static int nscript_u6_selftest_spell_view(lua_State *L)
{
	Game *g = Game::get_game();
	Event *event = g->get_event();
	SpellView *view = g->get_view_manager()->get_spell_view();
	std::string cmd = luaL_checkstring(L, 1);
	int n = 0;
	if(cmd == "cast")
	{
		if(event->get_mode() != MOVE_MODE)
			return luaL_error(L, "u6_selftest_spell_view: not in MOVE_MODE");
		lua_pushboolean(L, event->newAction(CAST_MODE));
		n = 1;
	}
	else if(cmd == "look")
	{
		Obj *obj = nscript_get_obj_from_args(L, 2);
		if(obj == NULL || event->get_mode() != MOVE_MODE)
			return luaL_error(L, "u6_selftest_spell_view: look needs a book in MOVE_MODE");
		event->newAction(LOOK_MODE);
		if(event->get_mode() != INPUT_MODE)
			return luaL_error(L, "u6_selftest_spell_view: Look did not ask");
		lua_pushboolean(L, event->select_obj(obj, NULL));
		n = 1;
	}
	else if(cmd == "state")
	{
		if(view && g->get_view_manager()->get_current_view() == (View *)view)
			lua_pushstring(L, view->u6_selftest_state().c_str());
		else
			lua_pushnil(L);
		n = 1;
	}
	else if(cmd == "move")
		view->u6_selftest_move((int)luaL_checkinteger(L, 2));
	else if(cmd == "enter")
	{
		if(view->u6_selftest_action() == GUI_PASS)
			event->target_spell();
	}
	else if(cmd == "press")   // plan 109i-42 §187: a key through SpellView::KeyDown (the focused view first, as the GUI)
	{
		std::string k = luaL_checkstring(L, 2);
		SDL_Keysym ks;
		memset(&ks, 0, sizeof(ks));
		ks.mod = KMOD_NONE;
		if(k == "up") { ks.sym = SDLK_UP; ks.scancode = SDL_SCANCODE_UP; }
		else if(k == "down") { ks.sym = SDLK_DOWN; ks.scancode = SDL_SCANCODE_DOWN; }
		else if(k == "left") { ks.sym = SDLK_LEFT; ks.scancode = SDL_SCANCODE_LEFT; }
		else if(k == "right") { ks.sym = SDLK_RIGHT; ks.scancode = SDL_SCANCODE_RIGHT; }
		else if(k == "home") { ks.sym = SDLK_HOME; ks.scancode = SDL_SCANCODE_HOME; }
		else if(k == "end") { ks.sym = SDLK_END; ks.scancode = SDL_SCANCODE_END; }
		else if(k == "kp7") { ks.sym = SDLK_KP_7; ks.scancode = SDL_SCANCODE_KP_7; }
		else if(k == "kp3") { ks.sym = SDLK_KP_3; ks.scancode = SDL_SCANCODE_KP_3; }
		else if(k == "return") { ks.sym = SDLK_RETURN; ks.scancode = SDL_SCANCODE_RETURN; }
		else return luaL_error(L, "u6_selftest_spell_view: unknown key");
		GUI_status s = view->KeyDown(ks);
		if(s == GUI_PASS && k == "return")   // Cast: the key reaches Event (Magic::callback passes DO_ACTION -> doAction)
			event->target_spell();
		lua_pushstring(L, s == GUI_PASS ? "pass" : "yum");
		n = 1;
	}
	else if(cmd == "key")     // plan 109i-42 §188: a key as SDL delivers it: GUI::HandleEvent, then (GUI_PASS) Event::handleEvent
	{
		std::string k = luaL_checkstring(L, 2);
		SDL_Event ev;
		memset(&ev, 0, sizeof(ev));
		ev.type = SDL_KEYDOWN;
		ev.key.state = SDL_PRESSED;
		ev.key.keysym.mod = KMOD_NONE;
		if(k.size() == 1 && k[0] >= 'a' && k[0] <= 'z') { ev.key.keysym.sym = (SDL_Keycode)k[0]; ev.key.keysym.scancode = (SDL_Scancode)(SDL_SCANCODE_A + (k[0] - 'a')); }
		else if(k == "backspace") { ev.key.keysym.sym = SDLK_BACKSPACE; ev.key.keysym.scancode = SDL_SCANCODE_BACKSPACE; }
		else if(k == "return") { ev.key.keysym.sym = SDLK_RETURN; ev.key.keysym.scancode = SDL_SCANCODE_RETURN; }
		else if(k == "space") { ev.key.keysym.sym = SDLK_SPACE; ev.key.keysym.scancode = SDL_SCANCODE_SPACE; }
		else if(k == "escape") { ev.key.keysym.sym = SDLK_ESCAPE; ev.key.keysym.scancode = SDL_SCANCODE_ESCAPE; }
		else if(k == "up") { ev.key.keysym.sym = SDLK_UP; ev.key.keysym.scancode = SDL_SCANCODE_UP; }
		else if(k == "down") { ev.key.keysym.sym = SDLK_DOWN; ev.key.keysym.scancode = SDL_SCANCODE_DOWN; }
		else if(k == "left") { ev.key.keysym.sym = SDLK_LEFT; ev.key.keysym.scancode = SDL_SCANCODE_LEFT; }
		else if(k == "right") { ev.key.keysym.sym = SDLK_RIGHT; ev.key.keysym.scancode = SDL_SCANCODE_RIGHT; }
		else return luaL_error(L, "u6_selftest_spell_view: unknown key");
		GUI_status s = GUI::get_gui()->HandleEvent(&ev);
		if(s == GUI_PASS)
			event->handleEvent(&ev);
		lua_pushstring(L, s == GUI_PASS ? "pass" : "yum");
		n = 1;
	}
	else if(cmd == "page")
	{
		if(view && g->get_view_manager()->get_current_view() == (View *)view)
			lua_pushstring(L, view->u6_selftest_page().c_str());
		else
			lua_pushnil(L);
		n = 1;
	}
	else if(cmd == "click")
		view->u6_selftest_click((int)luaL_checkinteger(L, 2));
	else if(cmd == "button")
		view->u6_selftest_button((int)luaL_checkinteger(L, 2));
	else if(cmd == "wheel")
		view->MouseWheel(0, (sint32)luaL_checkinteger(L, 2));
	else if(cmd == "cancel")   // plan 109i-42 §189: SpellView::cancel_spell itself (it was duplicated here)
		view->u6_selftest_cancel();
	else if(cmd == "mouse")    // §189: SpellView::MouseDown at (x, y) inside the view, button 1 left / 3 right
		view->u6_selftest_mouse((int)luaL_checkinteger(L, 2), (int)luaL_checkinteger(L, 3), (int)luaL_checkinteger(L, 4));
	else if(cmd == "mapclick") // plan 109i-42 §190: a left press at the centre of map square (x, y), through SpellView::MouseDown
	{
		MapWindow *mw = g->get_map_window();
		SDL_Rect mr = mw->GetRect();
		int px = mr.x + ((int)luaL_checkinteger(L, 2) - mw->get_cur_x()) * 16 + 8;
		int py = mr.y + ((int)luaL_checkinteger(L, 3) - mw->get_cur_y()) * 16 + 8;
		view->MouseDown(px, py, SDL_BUTTON_LEFT);
	}
	else if(cmd == "target")   // §189: Event's input target: "magic", "none" or "other"
	{
		CallBack *c = event->CallBack::get_target(); // Event::get_target(prompt) hides it
		lua_pushstring(L, c == NULL ? "none" : c == (CallBack *)g->get_magic() ? "magic" : "other");
		n = 1;
	}
	else
		return luaL_error(L, "u6_selftest_spell_view: unknown command");
	EventMode m = event->get_mode();
	lua_pushstring(L, m == MOVE_MODE ? "move" : m == KEYINPUT_MODE ? "keyinput" : m == INPUT_MODE ? "input" : m == CAST_MODE ? "cast"
	               : m == LOOK_MODE ? "look" : m == SPELL_MODE ? "spell" : "other");
	return n + 1;
}

/* u6_selftest_drag_map_obj(obj, x, y [, sub_x, sub_y]): a map object dropped on the map square x,y (at the pixel
 * sub_x, sub_y inside it, default the centre 8, 8) as MapWindow hands it to Event::u6_drag_map_obj (plans 33, 37).
 * Returns the U6DragResult. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_drag_map_obj(lua_State *L)
{
	Obj *obj = nscript_get_obj_from_args(L, 1);
	uint16 x = (uint16)luaL_checkinteger(L, 2), y = (uint16)luaL_checkinteger(L, 3);
	if(obj == NULL)
		return luaL_error(L, "u6_selftest_drag_map_obj: no object");
	uint8 sub_x = lua_isnoneornil(L, 4) ? 8 : (uint8)luaL_checkinteger(L, 4);
	uint8 sub_y = lua_isnoneornil(L, 5) ? 8 : (uint8)luaL_checkinteger(L, 5);
	lua_pushinteger(L, (int)Game::get_game()->get_event()->u6_drag_map_obj(obj, x, y, obj->z, sub_x, sub_y));
	return 1;
}

/* u6_selftest_move_click(rx, ry, tx, ty, sub_x, sub_y): the keyboard Move of the square (rx, ry) from the player, then
 * at "To " a map click on the square (tx, ty) from the object, at the pixel sub_x, sub_y inside it, given to
 * Event::select_target as MapWindow::select_target gives it (plan 38). Returns whether "To " was asked and whether the
 * click ended the command (MOVE_MODE), both read before any cleanup. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_move_click(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	sint16 rx = (sint16)luaL_checkinteger(L, 1), ry = (sint16)luaL_checkinteger(L, 2);
	sint16 tx = (sint16)luaL_checkinteger(L, 3), ty = (sint16)luaL_checkinteger(L, 4);
	sint8 sx = (sint8)luaL_checkinteger(L, 5), sy = (sint8)luaL_checkinteger(L, 6);
	MapCoord p = Game::get_game()->get_player()->get_actor()->get_location();
	bool asked = false, ended = false;

	event->newAction(PUSH_MODE);
	if(event->get_mode() == INPUT_MODE)
		event->endAction();                  // the square is given (back to PUSH_MODE)
	if(event->get_mode() == PUSH_MODE)
	{
		event->pushFrom(rx, ry);
		asked = (event->get_mode() == INPUT_MODE); // "To "
	}
	if(asked)
	{
		event->select_target((uint16)(p.x + rx + tx), (uint16)(p.y + ry + ty), p.z, sx, sy);
		ended = (event->get_mode() == MOVE_MODE);
	}
	for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
		event->endAction();
	lua_pushboolean(L, asked);
	lua_pushboolean(L, ended);
	return 2;
}

/* u6_selftest_move_dir(lx, ly) / u6_selftest_mouse_pointer(lx, ly) / u6_selftest_mouse_walk(lx, ly): at the map window
 * pixel lx, ly (from the window's own origin), MapWindow::get_movement_direction's pointer number, the pointer
 * MapWindow::mouse_pointer_at gives (-1: none), and a mouse walk step as Event::walk_to_mouse_cursor takes it
 * (get_movement_direction, then Player::moveRelative - without its walk delay and pause tests). Plan 40.
 * Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_move_dir(lua_State *L)
{
	MapWindow *mw = Game::get_game()->get_map_window();
	SDL_Rect a = mw->GetRect();
	sint16 rx, ry;
	uint8 mptr = 0;
	mw->get_movement_direction((uint16)(a.x + luaL_checkinteger(L, 1)), (uint16)(a.y + luaL_checkinteger(L, 2)), rx, ry, &mptr);
	lua_pushinteger(L, mptr);
	lua_pushinteger(L, rx);
	lua_pushinteger(L, ry);
	return 3;
}

static int nscript_u6_selftest_mouse_pointer(lua_State *L)
{
	MapWindow *mw = Game::get_game()->get_map_window();
	Event *event = Game::get_game()->get_event();
	SDL_Rect a = mw->GetRect();
	bool input = lua_toboolean(L, 3); // inside the Get command's direction prompt (INPUT_MODE, centred)
	if(input)
		event->newAction(GET_MODE);
	lua_pushinteger(L, mw->mouse_pointer_at((uint32)(a.x + luaL_checkinteger(L, 1)), (uint32)(a.y + luaL_checkinteger(L, 2))));
	lua_pushinteger(L, (int)event->get_mode());
	if(input)
	{
		if(event->get_mode() == INPUT_MODE)
			event->cancelAction();
		for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
			event->endAction();
	}
	return 2;
}

static int nscript_u6_selftest_mouse_walk(lua_State *L)
{
	MapWindow *mw = Game::get_game()->get_map_window();
	SDL_Rect a = mw->GetRect();
	sint16 rx, ry;
	mw->get_movement_direction((uint16)(a.x + luaL_checkinteger(L, 1)), (uint16)(a.y + luaL_checkinteger(L, 2)), rx, ry);
	Game::get_game()->get_player()->moveRelative(rx, ry, true);
	lua_pushinteger(L, rx);
	lua_pushinteger(L, ry);
	return 2;
}

/* u6_selftest_rpress(widget, phase, lx, ly): a right mouse button event on a widget, split as the GUI dispatches
 * it (plan 46): "down"/"up" = GUI::right_event_begin + the widget's MouseDown/MouseUp + right_event_end;
 * "down_begin", "down_disp", "down_end" and the "up_" parts for nesting; "drop_down"/"drop_up" = an event loop
 * dropping it (right_event_discarded); "ldown" = the widget's MouseDown for the left button only (no GUI part).
 * widget: "party", "inv", "doll", "map", "bar"; lx, ly from its own origin.
 * The handlers are called directly (no routing, no SDL coordinate replacement). Returns the handler's status
 * (-1 when no handler ran). Registered only with U6_SELFTEST. */
static GUI::RightEventSave u6_rpress_save[8];
static int u6_rpress_depth = 0;

static int nscript_u6_selftest_rpress(lua_State *L)
{
	std::string w = luaL_checkstring(L, 1), phase = luaL_checkstring(L, 2);
	int lx = (int)luaL_optinteger(L, 3, 0), ly = (int)luaL_optinteger(L, 4, 0);
	Game *game = Game::get_game();
	GUI *gui = GUI::get_gui();
	ViewManager *vm = game->get_view_manager();
	GUI_Widget *widget = NULL;
	if(w == "party")
		widget = vm->get_party_view();
	else if(w == "inv")
		widget = vm->get_inventory_view()->get_inventory_widget();
	else if(w == "doll")
		widget = vm->get_inventory_view()->get_doll_widget();
	else if(w == "map")
		widget = game->get_map_window();
	else if(w == "bar")
		widget = game->get_command_bar();
	if(!widget)
		return luaL_error(L, "u6_selftest_rpress: no widget %s", w.c_str());
	SDL_Rect a = widget->GetRect();
	int x = a.x + lx, y = a.y + ly;
	bool down = phase == "drop_down" || phase.compare(0, 4, "down") == 0;
	bool begin = phase == "down" || phase == "up" || phase == "down_begin" || phase == "up_begin";
	bool disp = phase == "down" || phase == "up" || phase == "down_disp" || phase == "up_disp";
	bool end = phase == "down" || phase == "up" || phase == "down_end" || phase == "up_end";
	SDL_Event e;
	memset(&e, 0, sizeof(e));
	e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
	e.button.button = SDL_BUTTON_RIGHT;
	e.button.x = x;
	e.button.y = y;
	int st = -1;
	if(phase == "drop_down" || phase == "drop_up")
		gui->right_event_discarded(&e);
	if(begin)
	{
		if(u6_rpress_depth >= 8)
			return luaL_error(L, "u6_selftest_rpress: nested too deep");
		gui->right_event_begin(&e, u6_rpress_save[u6_rpress_depth++]);
	}
	if(disp)
		st = (int)(down ? widget->MouseDown(x, y, SDL_BUTTON_RIGHT) : widget->MouseUp(x, y, SDL_BUTTON_RIGHT));
	if(phase == "ldown")
		st = (int)widget->MouseDown(x, y, SDL_BUTTON_LEFT);
	if(end)
	{
		if(u6_rpress_depth <= 0)
			return luaL_error(L, "u6_selftest_rpress: end without begin");
		gui->right_event_end(&e, u6_rpress_save[--u6_rpress_depth]);
	}
	lua_pushinteger(L, st);
	return 1;
}

/* u6_selftest_rsetup(action, view): select the command bar action (CommandBar::set_selected_action, no run) and
 * show the "party" or "inv" view; a pending scroll page break is turned as a key would (MsgScroll::KeyDown).
 * Plan 46, U6_SELFTEST only. */
static int nscript_u6_selftest_rsetup(lua_State *L)
{
	Game *game = Game::get_game();
	MsgScroll *scroll = game->get_scroll();
	for(int k = 0; k < 8 && scroll->get_page_break(); k++)
	{
		SDL_Keysym ks;
		memset(&ks, 0, sizeof(ks));
		ks.sym = SDLK_SPACE;
		scroll->KeyDown(ks);
	}
	game->get_command_bar()->set_selected_action((sint8)luaL_checkinteger(L, 1));
	std::string view = luaL_checkstring(L, 2);
	if(view == "party")
		game->get_view_manager()->set_party_mode();
	else
		game->get_view_manager()->set_inventory_mode();
	return 0;
}

/* u6_selftest_rstate(): combat mode, event mode, selected action, then whether the preconditions of a delivered
 * right press hold: U6 classic style, party mode, not aboard, not paused, no control cheat, GUI not locked or
 * blocked, no scroll input or page break, current view is the party view. Plan 46, U6_SELFTEST only. */
static int nscript_u6_selftest_rstate(lua_State *L)
{
	Game *game = Game::get_game();
	Event *event = game->get_event();
	GUI *gui = GUI::get_gui();
	MsgScroll *scroll = game->get_scroll();
	lua_pushboolean(L, game->get_party()->is_in_combat_mode());
	lua_pushinteger(L, (int)event->get_mode());
	lua_pushinteger(L, game->get_command_bar()->get_selected_action());
	std::string bad; // the preconditions that do not hold
	if(game->get_game_type() != NUVIE_GAME_U6 || game->is_new_style()) bad += " style";
	if(!game->get_player()->in_party_mode()) bad += " solo";
	if(game->get_party()->is_in_vehicle()) bad += " aboard";
	if(game->user_paused()) bad += " paused";
	if(event->using_control_cheat()) bad += " cheat";
	if(gui->get_locked_widget() != NULL) bad += " locked";
	if(gui->get_block_input()) bad += " blocked";
	if(!scroll->has_input()) bad += " scroll_input";
	if(scroll->get_page_break()) bad += " page_break";
	lua_pushboolean(L, bad.empty());
	lua_pushboolean(L, game->get_view_manager()->get_current_view() == (View *)game->get_view_manager()->get_party_view());
	lua_pushstring(L, bad.c_str());
	return 6;
}

/* u6_selftest_walk(phase, lx, ly, delay, held): mouse walking from the map through MapWindow's own functions (plan
 * 47). phase "start" = MapWindow::u6_walk_start (a new walking press, as MouseDown/MouseHeld do); "sample" =
 * MapWindow::u6_walk_update at the map window pixel lx, ly (from its own origin) with delay nil = the real walk
 * delay, true/false = ready or not, and held (nil = SDL state) for a left or right button. Returns the sample's
 * result (0 no key, 1 suppressed, 2 delayed, 3 step tried; -1 for "start"), ds:17AE, the player's x, y, ds:B6D9 and
 * the target ds:04C6/04C8. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_walk(lua_State *L)
{
	Game *game = Game::get_game();
	MapWindow *mw = game->get_map_window();
	Event *event = game->get_event();
	std::string phase = luaL_checkstring(L, 1);
	int r = -1;
	if(phase == "start")
		mw->u6_walk_start();
	else
	{
		SDL_Rect a = mw->GetRect();
		sint8 delay = lua_isnoneornil(L, 4) ? -1 : (lua_toboolean(L, 4) ? 1 : 0);
		event->u6_held_override = lua_isnoneornil(L, 5) ? -1 : (lua_toboolean(L, 5) ? 1 : 0);
		r = mw->u6_walk_update(a.x + (int)luaL_checkinteger(L, 2), a.y + (int)luaL_checkinteger(L, 3), delay);
		event->u6_held_override = -1;
	}
	MapCoord p = game->get_player()->get_actor()->get_location();
	lua_pushinteger(L, r);
	lua_pushboolean(L, game->get_player()->get_u6_walk_blocked());
	lua_pushinteger(L, p.x);
	lua_pushinteger(L, p.y);
	lua_pushinteger(L, event->u6_b6d9);
	lua_pushinteger(L, event->u6_tx);
	lua_pushinteger(L, event->u6_ty);
	return 7;
}

/* u6_selftest_walk_probe(dx, dy[, ox, oy]): whether the player actor passes the square (dx, dy) from it (or from ox, oy) (U6Actor::check_move
 * with the flags Player::moveRelative uses for the passability test). For choosing test squares only (plan 47). */
static int nscript_u6_selftest_walk_probe(lua_State *L)
{
	Actor *a = Game::get_game()->get_player()->get_actor();
	MapCoord p = a->get_location();
	if(!lua_isnoneornil(L, 3)) // from the square (ox, oy) instead of the player's
	{
		p.x = (uint16)luaL_checkinteger(L, 3);
		p.y = (uint16)luaL_checkinteger(L, 4);
	}
	lua_pushboolean(L, a->check_move(p.x + (sint16)luaL_checkinteger(L, 1), p.y + (sint16)luaL_checkinteger(L, 2), p.z,
	                                 ACTOR_IGNORE_DANGER | ACTOR_IGNORE_PARTY_MEMBERS));
	return 1;
}

/* u6_selftest_walk_set(b6d9, blocked): set ds:B6D9 and ds:17AE and drop the walk target (plan 47). */
static int nscript_u6_selftest_walk_set(lua_State *L)
{
	Game *game = Game::get_game();
	game->get_event()->u6_b6d9 = (sint8)luaL_checkinteger(L, 1);
	game->get_player()->set_u6_walk_blocked(lua_toboolean(L, 2));
	game->get_event()->u6_walk_target_reset();
	return 0;
}

/* u6_selftest_gui_key(which): a KEYDOWN through GUI::HandleEvent ("scroll" = Scroll Lock, "shift" = left Shift),
 * then the walk target ds:04C6/04C8 (plan 48). Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_gui_key(lua_State *L)
{
	std::string which = luaL_checkstring(L, 1);
	SDL_Event e;
	memset(&e, 0, sizeof(e));
	e.type = SDL_KEYDOWN;
	e.key.keysym.sym = (which == "shift") ? SDLK_LSHIFT : SDLK_SCROLLLOCK;
	GUI::get_gui()->HandleEvent(&e);
	Event *event = Game::get_game()->get_event();
	lua_pushinteger(L, event->u6_tx);
	lua_pushinteger(L, event->u6_ty);
	return 2;
}

/* plan 109 §513 2b C3b: u6_seance_talk(actor) - Event::u6_seance_talk (0x24DA2-0x24DC5): EBB4 = 1, the talk, EBB4 = 0 */
static int nscript_u6_seance_talk(lua_State *L)
{
	Actor *actor = nscript_get_actor_from_args(L);
	lua_pushboolean(L, Game::get_game()->get_event()->u6_seance_talk(actor));
	return 1;
}

/* u6_selftest_answer(text, escape=false): answer the message scroll's open input with text (plan 110c-4): the characters go into
 * its input buffer and the input ends (MsgScroll::set_input_mode(false) calls the requester back with the text).
 * Returns whether an input was open. Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_answer(lua_State *L)
{
	MsgScroll *scroll = Game::get_game()->get_scroll();
	std::string text = luaL_checkstring(L, 1);
	bool open = scroll->is_input_open();
	if(open)
	{
		for(size_t i = 0; i < text.size(); i++)
			if(text[i] == '\b') scroll->input_buf_remove_char();
			else scroll->input_buf_add_char(text[i]);
		if(lua_toboolean(L, 2))
		{
			SDL_Keysym key; memset(&key, 0, sizeof(key)); key.sym = SDLK_ESCAPE;
			scroll->KeyDown(key);
		}
		else scroll->set_input_mode(false);
	}
	lua_pushboolean(L, open);
	std::string remaining = scroll->get_input(); // empty if the callback opened another input
	lua_pushlstring(L, remaining.data(), remaining.size());
	return 2;
}

/* u6_selftest_use(obj): the Use command through Event as the keyboard does it (newAction(USE_MODE), then the object
 * selected), so a usecode prompt such as the shovel's direction returns to USE_MODE and reaches the usecode (plan
 * 110c-3; Obj.use calls the usecode directly from MOVE_MODE). Returns the event mode afterwards, then the
 * pre-command visibility and native reach diagnostics (the object may be deleted by Use). U6_SELFTEST only. */
static int nscript_u6_selftest_use(lua_State *L)
{
	if(getenv("U6_SELFTEST") == NULL) return 0;
	Event *event = Game::get_game()->get_event();
	Obj *obj = nscript_get_obj_from_args(L, 1);
	// Read arguments before visibility/reach/newAction call back into Lua on this same state.
	bool square_valid = lua_gettop(L) >= 2;
	MapCoord square(0,0);
	if(square_valid)
	{
		square.x = (uint16)luaL_checkinteger(L,2);
		square.y = (uint16)luaL_checkinteger(L,3);
	}
	MapWindow *window = Game::get_game()->get_map_window();
	bool visible = obj && (!obj->is_on_map() || !window->tile_is_black(obj->x,obj->y,obj));
	bool reachable = obj && window->can_get_obj(Game::get_game()->get_player()->get_actor(),obj);
	if(obj && event->get_mode() == MOVE_MODE)
	{
		event->newAction(USE_MODE);
		if(event->get_mode() == INPUT_MODE)
		{
			event->select_obj(obj, NULL, square_valid ? &square : NULL);
		}
	}
	lua_pushinteger(L, (int)event->get_mode());
	lua_pushboolean(L, visible);
	lua_pushboolean(L, reachable);
	return 3;
}

/* u6_selftest_dir(action, a, b): direction prompts (plan 49). "cast" a = spell number (Event::cast_spell_directly);
 * "click" a, b = map window pixel (from its own origin) -> Event::select_target of that square with the pixel inside
 * it; "get" = newAction(GET_MODE); "end" = leave INPUT_MODE (endAction until MOVE_MODE); "escape_cast" = Escape as
 * cancelAction handles it in CAST_MODE (end the prompt, Magic::resume with nil); "state" a, b = also the
 * pointer at that pixel. Returns the event mode, the direction-prompt flag, the reference flag, the mousecenter
 * x, y and the pointer (-2 when not asked). Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_dir(lua_State *L)
{
	Game *game = Game::get_game();
	Event *event = game->get_event();
	MapWindow *mw = game->get_map_window();
	std::string action = luaL_checkstring(L, 1);
	int a = (int)luaL_optinteger(L, 2, 0), b = (int)luaL_optinteger(L, 3, 0);
	int pointer = -2;
	SDL_Rect r = mw->GetRect();
	if(action == "cast")
		event->cast_spell_directly((uint8)a);
	else if(action == "click")
	{
		uint8 z = game->get_player()->get_actor()->get_location().z;
		event->select_target((uint16)WRAPPED_COORD(mw->get_cur_x() + a / 16, z), (uint16)WRAPPED_COORD(mw->get_cur_y() + b / 16, z), z,
		                     (sint8)(a % 16), (sint8)(b % 16));
	}
	else if(action == "get")
		event->newAction(GET_MODE);
	else if(action == "use") // (test only) the Use command's prompt - answered by "direction" / "click" as a key / press
		event->newAction(USE_MODE);
	else if(action == "multiuse") // (test only) a map double-click on the square a, b (Event::multiuse)
		event->multiuse((uint16)a, (uint16)b);
	else if(action == "direction") // plan 109i-32: a direction key answering a script's direction prompt
		event->select_direction((sint16)a, (sint16)b);
	else if(action == "escape_cast") // Escape as Event::cancelAction does it in CAST_MODE: the prompt ends, the
	{                                 // spell script resumes with nil
		if(event->get_mode() == INPUT_MODE)
			event->endAction();
		game->get_magic()->resume();
		for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
			event->endAction();
	}
	else if(action == "end")
	{
		if(event->get_mode() == INPUT_MODE)
			event->cancelAction();
		for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
			event->endAction();
	}
	else if(action == "state")
		pointer = mw->mouse_pointer_at((uint32)(r.x + a), (uint32)(r.y + b));
	lua_pushinteger(L, (int)event->get_mode());
	lua_pushboolean(L, event->u6_press_dir_input);
	lua_pushboolean(L, event->u6_dir_ref_set);
	lua_pushinteger(L, mw->get_mousecenter_x());
	lua_pushinteger(L, mw->get_mousecenter_y());
	lua_pushinteger(L, pointer);
	return 6;
}

/* u6_selftest_press_dir(rx, ry): Event::u6_press_dir (0x146A9, plan 37), for comparing it with the Python port.
 * Registered only with U6_SELFTEST. */
static int nscript_u6_selftest_press_dir(lua_State *L)
{
	lua_pushinteger(L, (int)Event::u6_press_dir((sint16)luaL_checkinteger(L, 1), (sint16)luaL_checkinteger(L, 2)));
	return 1;
}


/* [U6 orig] plan 109 §513 R2b-2c-5 PB-2: Pickpocket's 0x1E8B6(victim, r) (24235.c 81, 1E8B6.c) after the name, before the weight check -
 * for a readied record only: the amulet of submission -> 0x90E "\n%s\n" with Unready's amulet message, 1; a lit torch -> 0x1AC65 deletes
 * it, 0x865 "\n" + 2D32:01F3 "A torch burned out.\n", 2. On non-zero 24235 skips the weight check, the flight, the take, 0x1E272, the text
 * and the karma (and 04B3 / 07CE / 033A). u6_pickpocket_guard(caster, victim, obj) -> 0, 1, 2, or 3 for a named stop before any change
 * (nuvie's readied state differs from the record's, or a lit torch holding objects: 0x1AC65 would spill them). */
/* [U6 orig] plan 109 §513 PB-3: u6_pickpocket_end(k) - 0x24235's end after the target: k 1 = the zero guard (04B3 = 2C54, 07CE = 0,
 * 033A++), k 0 = the guard / the cancel; E70D = E70B = 0 on both (ViewManager::u6_pickpocket_end) */
static int nscript_u6_pickpocket_end(lua_State *L)
{
	Game::get_game()->get_view_manager()->u6_pickpocket_end(luaL_checkinteger(L, 1) != 0);
	return 0;
}

/* [U6 orig] plan 109 §513 PB-4a: u6_pickpocket_read() -> 8e, B6B3, its record (Actor < 0x100 / Obj / nil), held - Pickpocket's object
 * read as 24235.c 59-79 leave it (Event::u6_pickpocket_result, taken once); held = the record's flags & 0x18 != 0 (24235.c 64-79,
 * the model's word - a parked map record F4a-1c stays 0). nil when there is no result or B6B3 was not modelled (the script keeps nuvie's object) */
static int nscript_u6_pickpocket_read(lua_State *L)
{
	bool is_8e = false;
	int rec = -1;
	if(!Game::get_game()->get_event()->u6_pickpocket_result(is_8e, rec) || rec > 0xFFFF)
		return 0;
	lua_pushboolean(L, is_8e);
	lua_pushinteger(L, rec);
	bool held = false;
	if(rec < 0)
		lua_pushnil(L);
	else if(rec < 0x100) {
		if(!nscript_new_actor_var(L, (uint16)rec)) lua_pushnil(L);
	} else {
		U6ObjListBridge *b = U6ObjListBridge::get();
		Obj *o = b->active() ? b->record_obj(rec) : NULL;
		if(o) { nscript_obj_new(L, o); held = (b->model().flags[rec] & 0x18) != 0; }
		else { lua_settop(L, 0); return 0; } // (a record the model holds no object for: not modelled)
	}
	lua_pushboolean(L, held);
	return 4;
}

static int nscript_u6_pickpocket_guard(lua_State *L)
{
	Game *game = Game::get_game();
	Actor *victim = nscript_get_actor_from_args(L, 2);
	Obj *obj = nscript_get_obj_from_args(L, 3);
	int ret = 0;
	if(victim && obj && game->get_game_type() == NUVIE_GAME_U6
	   && (obj->obj_n == OBJ_U6_AMULET_OF_SUBMISSION || (obj->obj_n == OBJ_U6_TORCH && obj->frame_n == 1)))
	{
		U6ObjListBridge *bridge = U6ObjListBridge::get();
		MsgScroll *scroll = game->get_scroll();
		if(!bridge->pickpocket_guard_ok(obj, victim))
			ret = 3;
		else if(!obj->is_readied())
			ret = 0;
		else if(obj->obj_n == OBJ_U6_AMULET_OF_SUBMISSION)
		{
			scroll->display_string("\nMagical energy prevents you from removing the amulet.\n");
			ret = 1;
		}
		else if(obj->container && obj->container->start())
		{
			bridge->stop("pickpocket: a lit torch holding objects (0x1AC65 spills them) - not translated");
			ret = 3;
		}
		else if(!bridge->cmd_unready_torch_check(obj, victim))
			ret = 3;
		else
		{
			game->get_usecode()->destroy_obj(obj, 0, false); // unreadies it, and takes the light off
			game->get_map_window()->updateBlacking();
			bridge->cmd_unready_torch_end(obj, true); // obj is freed: not read
			scroll->display_string("\n");
			scroll->display_string("A torch burned out.\n");
			ret = 2;
		}
	}
	lua_pushinteger(L, ret);
	return 1;
}

/* [U6 orig] plan 109i-42 §205: Pickpocket 0x24235 line 96-103: class of the masked type: 0 moves the record whole (0x1B59D keeps its other
 * flags); else 0x1B701(the selected word, type, caster) then 0x1B8B8(the selected word re-read, type, target). The second read
 * sees the addition when the caster takes its own first gold. */
static int nscript_u6_pickpocket_take(lua_State *L)
{
	Game *game = Game::get_game();
	Actor *caster = nscript_get_actor_from_args(L, 1), *target = nscript_get_actor_from_args(L, 2);
	Obj *obj = nscript_get_obj_from_args(L, 3);
	if(!caster || !target || !obj)
		return 0;
	// [U6 orig] plan 109 §513 F-fade-c2c: 0x244DF 0x1E937(the target, the object) after the flight, before the move (24235.c 96)
	if(game->get_game_type() == NUVIE_GAME_U6)
		Event::u6_unready_fx(target, obj);
	struct FxClear { Obj *o; ~FxClear() { if(U6UseCode::unready_fx_obj == o) U6UseCode::unready_fx_obj = NULL; } } fx_clear = { obj }; // (a slotless record runs no usecode; only this call's marker)
	U6ObjListBridge::get()->pickpocket_begin(caster, target, obj); // [U6 orig] plan 109 §513 PB-1a / PB-1b: the take as a command
	if(obj->obj_n == OBJ_U6_GOLD)
	{
		uint16 word = obj->qty;
		if(caster == target)
		{
			Obj *first = NULL;
			for(U6Link *link = caster->get_inventory_list()->start(); link != NULL && first == NULL; link = link->next)
				if(((Obj *)link->data)->obj_n == OBJ_U6_GOLD)
					first = (Obj *)link->data;
			if(first == obj)
				word = (uint16)(word + word);
		}
		Obj *part = new Obj;
		part->obj_n = OBJ_U6_GOLD;
		part->qty = obj->qty;
		part->quality = (uint8)(part->qty >> 8);
		caster->inventory_add_object(part, NULL, true);
		target->u6_subtract_gold(word);
		U6ObjListBridge::get()->pickpocket_end(caster, target, obj); // (PB-1b: obj may be gone - the stack path never reads it)
		return 0;
	}
	if(game->get_game_type() == NUVIE_GAME_U6 && U6ObjList::Mem::stack_class(obj->obj_n) == 2)
	{
		// [U6 orig] plan 109 §513 R2b-2c-5 P2: class 2 as gold - 0x1B701(word, masked type, caster) adds a part (a new frame-0
		// record or a merge, u6_stack2_add), then 0x1B8B8(word re-read, type, target) over the target's subtree in chain order
		// (the first matching records, not the chosen one; quality >= 0x80 matches nothing: the chosen record stays). The re-read
		// differs only when the caster takes its own record and 0x1B701 merges into it (the first direct, unreadied one of the type,
		// quality equal or q >= 0x80): lo + lo, or 0x90 when full - nuvie's merge deletes obj there, so the word is taken before.
		const uint16 type = obj->obj_n;
		const uint8 q = obj->quality;
		const uint8 lo = (uint8)(obj->qty & 0xFF);
		uint16 word = (uint16)(((uint16)q << 8) | lo);
		if(caster == target)
		{
			Obj *first = NULL;
			for(U6Link *link = caster->get_inventory_list()->start(); link != NULL && first == NULL; link = link->next)
			{
				Obj *e = (Obj *)link->data;
				if(e->obj_n == type && !e->is_readied() && (q >= 0x80 || e->quality == q))
					first = e;
			}
			if(first == obj)
				word = (uint16)(((uint16)q << 8) | (lo + lo < 0x91 ? lo + lo : 0x90));
		}
		if(lo != 0) // (1B701.c 57: a zero count adds nothing - no record; 0x1B8B8 still runs and deletes the first zero-count records)
		{
			Obj *part = new Obj;
			part->obj_n = type;
			part->quality = q;
			part->qty = (uint16)(((uint16)q << 8) | lo);
			caster->inventory_add_object(part, NULL, true);
		}
		target->u6_subtract_units(type, word);
		U6ObjListBridge::get()->pickpocket_end(caster, target, obj); // (PB-1b: obj may be gone - the stack path never reads it)
		return 0;
	}
	if(U6ObjList::Mem::stack_class(obj->obj_n) != 0)
		caster->inventory_add_object(obj, NULL, true);
	else if(game->get_game_type() == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_AMULET_OF_SUBMISSION)
		; // [U6 orig] plan 109 §513 PB-2: 0x1B59D refuses 0x4C while ds:065A is clear (set only inside death 0x1AFFA / resurrection 0x1B112): nothing moves
	else
	{
		uint8 status = obj->status;
		caster->inventory_add_object(obj, NULL, false);
		obj->status = status;
	}
	U6ObjListBridge::get()->pickpocket_end(caster, target, obj);
	return 0;
}

/* u6_selftest_get(rel_x, rel_y[, px, py]): the Get command on the square (rel_x, rel_y) from the player, through the
 * same Event steps as a cursor pick: GET_MODE -> select_target -> get(). px, py: the press pixel in the map window
 * (ds:B6A3/B6A5, as MapWindow's press notes it - plan 109i-30: the turn and its 0x18F86). Registered only with
 * U6_SELFTEST. */
/* plan 109i-42 §246 self-test only: Use with the map square (dx, dy) from the player picked as a key press would, through
   Event::select_target (Use's first prompt: select_direction for a neighbour) */
static int nscript_u6_selftest_use_at(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	MapCoord p = Game::get_game()->get_player()->get_actor()->get_location();
	sint16 rx = (sint16)luaL_checkinteger(L, 1), ry = (sint16)luaL_checkinteger(L, 2);
	event->newAction(USE_MODE);
	if(event->get_mode() == INPUT_MODE)
		event->select_target((uint16)(p.x + rx), (uint16)(p.y + ry), p.z);
	for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
		event->endAction();
	return 0;
}

static int nscript_u6_selftest_get(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	MapCoord p = Game::get_game()->get_player()->get_actor()->get_location();
	sint16 rx = (sint16)luaL_checkinteger(L, 1), ry = (sint16)luaL_checkinteger(L, 2);

	event->newAction(GET_MODE);
	if(event->get_mode() == INPUT_MODE && lua_gettop(L) >= 4)
		event->u6_note_cursor((sint16)luaL_checkinteger(L, 3), (sint16)luaL_checkinteger(L, 4));
	if(event->get_mode() == INPUT_MODE)
		event->select_target((uint16)(p.x + rx), (uint16)(p.y + ry), p.z);
	for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
		event->endAction();
	return 0;
}

/* u6_selftest_drop(obj, rel_x, rel_y, qty_text, escape): the Drop command for an inventory object through the
 * Event steps (DROP_MODE -> select_view_obj -> the quantity answer when asked -> select_target relative to the
 * holder). The flight is skipped (u6_drop_instant): the load hook runs without the game loop. Returns whether
 * the quantity was asked. Registered only with U6_SELFTEST (plan 28 16). */
static int nscript_u6_selftest_drop(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	Obj *src = nscript_get_obj_from_args(L, 1);
	sint16 rx = (sint16)luaL_checkinteger(L, 2), ry = (sint16)luaL_checkinteger(L, 3);
	std::string text = lua_isstring(L, 4) ? lua_tostring(L, 4) : "";
	bool escape = lua_toboolean(L, 5);
	bool animated = lua_toboolean(L, 6); // keep the flight: the game loop finishes it after the hook
	bool asked = false;
	Actor *holder = src->get_actor_holding_obj();
	MapCoord p = holder ? holder->get_location() : Game::get_game()->get_player()->get_actor()->get_location();

	event->u6_drop_instant = !animated;
	event->newAction(DROP_MODE);
	if(event->get_mode() == INPUT_MODE)
		event->select_view_obj(src, holder);
	if(event->get_mode() == INPUT_MODE && event->u6_drop_waiting_quantity())
	{
		asked = true;
		Game::get_game()->get_scroll()->set_input_mode(false);
		event->endAction();
		event->u6_drop_quantity(text, escape);
	}
	if(event->get_mode() == INPUT_MODE)
		event->select_target((uint16)(p.x + rx), (uint16)(p.y + ry), p.z);
	for(int k = 0; k < 4 && event->get_mode() != MOVE_MODE; k++)
		event->endAction();
	event->u6_drop_instant = false;
	lua_pushboolean(L, asked);
	return 1;
}

/***
Make the given actor the player controlled actor.
@function player_set_actor
@tparam Actor actor
@within player
 */
static int nscript_player_set_actor(lua_State *L)
{
	Player *player = Game::get_game()->get_player();
	Actor *actor = nscript_get_actor_from_args(L, 1);

	if(actor && actor != player->get_actor())
		player->update_player(actor, lua_toboolean(L, 2) != 0); // (true: the worktypes stay, 0x13AE6)

	return 0;
}

/***
Check if the player is currently in solo mode
@function player_is_in_solo_mode
@treturn bool true if the player is in solo mode otherwise false
@within player
 */
static int nscript_player_is_in_solo_mode(lua_State *L)
{
  Player *player = Game::get_game()->get_player();
  lua_pushboolean(L, !player->in_party_mode());

  return 1;
}

/***
Returns the number of members in the party
@function party_get_size
@treturn int number of party members
@within party
 */
static int nscript_party_get_size(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	lua_pushinteger(L, party->get_party_size());
	return 1;
}

/***
Get the Actor object for a given party member
@function party_get_member
@int member_num index of party member to retrieve
@treturn Actor|nil returns nil if actor cannot be found for given index
@within party
 */
static int nscript_party_get_member(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	uint8 member_num = (uint8)lua_tointeger(L, 1);

	Actor *actor = party->get_actor(member_num);

	if(actor == NULL)
		return 0;

	nscript_new_actor_var(L, actor->get_actor_num());
	return 1;
}

/***
Get the current party leader and update player
@function party_update_leader
@within party
 */
static int nscript_party_update_leader(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	Player *player = Game::get_game()->get_player();

  Actor *leader = party->get_leader_actor();

  if(leader)
  {
    player->update_player(leader);
  }

	return 0;
}

/***
Resurrect dead party members
@function party_resurrect_dead_members
@within party
 */
static int nscript_party_resurrect_dead_members(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	party->resurrect_dead_members();

	return 0;
}

/***
Exit party members from vehicle
@function party_exit_vehicle
@tparam MapCoord|x,y,z location map location to move party to once they exit the vehicle
@within party
 */
static int nscript_party_exit_vehicle(lua_State *L)
{
	Party *party = Game::get_game()->get_party();

	uint16 x, y;
	uint8 z;

	if(nscript_get_location_from_args(L, &x, &y, &z) == false)
		return 0;

	party->exit_vehicle(x, y, z);

	return 0;
}

/***
Dismount all party members from their horses (U6)
@function party_dismount_from_horses
@bool[opt] no_step_effects true: the new horses get no movement flag 8 change / 0x12F9B (ds:06E6 = 0, plan 109i-19)
@within party
 */
static int nscript_party_dismount_from_horses(lua_State *L)
{
	Party *party = Game::get_game()->get_party();
	if(lua_toboolean(L,1))
	{
		U6StepDamageOff no_step_damage; // [U6 orig] the resurrection's gathering 0x183DB can run with ds:06E6 = 0
		lua_pushboolean(L,party->dismount_from_horses());
		return 1;
	}
	lua_pushboolean(L,party->dismount_from_horses());
	return 1;
}

/***
Toggle party vehicle mode
@function party_set_in_vehicle
@bool value
@within party
 */
static int nscript_party_set_in_vehicle(lua_State *L)
{
   Party *party = Game::get_game()->get_party();
   party->set_in_vehicle((bool) lua_toboolean(L, 1));
   return 0;
}

/***
Is the party aboard a vehicle (U6: the original's ds:2C54 == ds:8E50, Player::u6_aboard; plan 109i-42 §218)
@function party_is_in_vehicle
@treturn bool
@within party
 */
static int nscript_party_is_in_vehicle(lua_State *L)
{
   lua_pushboolean(L, Game::get_game()->get_party()->is_in_vehicle());
   return 1;
}

/***
Show all party members on the map.
@function party_show_all
@within party
 */
static int nscript_party_show_all(lua_State *L)
{
  Party *party = Game::get_game()->get_party();
  party->show();
  return 0;
}

/***
Hide all party members on the map.
@function party_hide_all
@within party
 */
static int nscript_party_hide_all(lua_State *L)
{
  Party *party = Game::get_game()->get_party();
  party->hide();
  return 0;
}

/***
Get an object from the map
@function map_get_obj
@tparam MapCoord|x,y,z location
@param[opt] obj_n object number
@bool[opt=false] inc_multi_tile_objs Should this search also include surrounding multi-tile objects that cover this location?
@treturn Obj|nil
@within map
 */
static int nscript_map_get_obj(lua_State *L)
{
   ObjManager *obj_manager = Game::get_game()->get_obj_manager();
   Obj *obj;

   uint16 x, y;
   uint8 z;

   if(nscript_get_location_from_args(L, &x, &y, &z) == false)
      return 0;

   int top = lua_gettop(L);
   bool loc_is_table = lua_istable(L, 1);
   int stack_offset = loc_is_table ? 2 : 4;

   if((loc_is_table && top > 1) || top > 3)
   {
	   uint16 obj_n = lua_tointeger(L, stack_offset);
	   bool include_multi_tile_objs = false;
	   if(lua_gettop(L) > stack_offset)
	   {
	     include_multi_tile_objs = lua_toboolean(L, stack_offset + 1);
	   }
	   if(include_multi_tile_objs)
	   {
	     obj = obj_manager->get_obj_of_type_from_location_inc_multi_tile(obj_n, x, y, z);
	   }
	   else
	   {
	     obj = obj_manager->get_obj_of_type_from_location(obj_n, x, y, z);
	   }
   }
   else
   {
	   obj = obj_manager->get_obj(x, y, z);
   }

   if(obj)
   {
	  nscript_new_obj_var(L, obj);
      return 1;
   }

   return 0;
}

/***
Remove an object from the map.

Once removed from the map the object has no engine location and will be cleaned up in the next GC
@function map_remove_obj
@tparam MapCoord|x,y,z location
@param[opt] obj_n object number
@treturn boolean success/failure
@within map
 */
static int nscript_map_remove_obj(lua_State *L)
{
   ObjManager *obj_manager = Game::get_game()->get_obj_manager();

   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   Obj *obj;

   obj = *s_obj;

   if(obj_manager->remove_obj_from_map(obj))
      lua_pushboolean(L, true);
   else
      lua_pushboolean(L, false);

   return 1;
}

/***
Can you put an actor at a given map location
@function map_can_put
@tparam MapCoord|x,y,z location
@treturn boolean true if actor an be placed at location otherwise false
@within map
 */
static int nscript_map_can_put_actor(lua_State *L)
{
   ActorManager *actor_manager = Game::get_game()->get_actor_manager();
   uint16 x, y;
   uint8 z;

   if(nscript_get_location_from_args(L, &x, &y, &z) == false)
	  return 0;

   lua_pushboolean(L, actor_manager->can_put_actor(MapCoord(x,y,z)));

   return 1;
}

/***
Can you put an object at a given map location
@function map_can_put_obj
@tparam MapCoord|x,y,z location
@treturn bool true if an object an be placed at location otherwise false
@within map
 */
static int nscript_map_can_put_obj(lua_State *L)
{
   Map *map = Game::get_game()->get_game_map();
   uint16 x, y;
   uint8 z;

   if(nscript_get_location_from_args(L, &x, &y, &z, 1) == false)
	  return 0;

   lua_pushboolean(L, map->can_put_obj(x,y,z));

   return 1;
}

/***
Toggle automatic cleaning of out of area temporary actors.
@function map_enable_temp_actor_cleaning
@tparam bool value
@within map
 */
static int nscript_map_enable_temp_actor_cleaning(lua_State *L)
{
   ActorManager *actorManager = Game::get_game()->get_actor_manager();
   actorManager->enable_temp_actor_cleaning((bool)lua_toboolean(L, 1));
   return 0;
}

/***
Check map location for water
@function map_is_water
@tparam MapCoord|x,y,z location
@treturn bool true if the map at location is a water tile otherwise false
@within map
 */
static int nscript_map_is_water(lua_State *L)
{
	Map *map = Game::get_game()->get_game_map();

  uint16 x, y;
  uint8 z;
  if(nscript_get_location_from_args(L, &x, &y, &z, 1) == false)
   return 0;

	bool ignore_objects = !lua_istable(L, 1) && lua_gettop(L) >= 4 && lua_toboolean(L, 4); // (the terrain only, plan 110c-2's test)
	lua_pushboolean(L, map->is_water(x, y, z, ignore_objects));

	return 1;
}

/***
Checks if the map location is currently on screen
@function map_is_on_screen
@tparam MapCoord|x,y,z location
@treturn bool true if the map location is currently on screen otherwise false
@within map
 */
static int nscript_map_is_on_screen(lua_State *L)
{
	MapWindow *map_window = Game::get_game()->get_map_window();

  uint16 x, y;
  uint8 z;
  if(nscript_get_location_from_args(L, &x, &y, &z, 1) == false)
   return 0;

	lua_pushboolean(L, map_window->is_on_screen(x, y, z));

	return 1;
}

/***
Get the impedance of a map location
@function map_get_impedence
@int x
@int y
@int z
@bool[opt=true] ignore_objects Ignore objects while calculating impedance
@treturn int impedance
@fixme Rename this function to map_get_impedance()
@within map
 */
static int nscript_map_get_impedence(lua_State *L)
{
	Map *map = Game::get_game()->get_game_map();

  uint16 x, y;
  uint8 z;
  if(nscript_get_location_from_args(L, &x, &y, &z, 1) == false)
   return 0;

	bool ignore_objects = true;

	if(lua_gettop(L) >= 4)
		ignore_objects = (bool) lua_toboolean(L, 4);

	lua_pushinteger(L, map->get_impedance(x, y, z, ignore_objects));

	return 1;
}

/***
get the map tile number for a given map location
@function map_get_tile_num
@tparam MapCoord|x,y,z location
@bool[opt=false] get_original_tile_num return the original tile_num.
@treturn int|nil
@within map
 */
static int nscript_map_get_tile_num(lua_State *L)
{
  bool original_tile = false;
  Map *map = Game::get_game()->get_game_map();

  uint16 x, y;
  uint8 z;
  if(nscript_get_location_from_args(L, &x, &y, &z, 1) == false)
   return 0;

   if(lua_istable(L, 1)) {
      if(lua_gettop(L) >= 2)
         original_tile = (bool) lua_toboolean(L, 2);
   } else {
      if (lua_gettop(L) >= 4)
         original_tile = (bool) lua_toboolean(L, 4);
   }

  Tile *t = map->get_tile(x, y, z, original_tile);
  if(t != NULL)
  {
    lua_pushinteger(L, t->tile_num);
    return 1;
  }

  return 0;
}

/***
get the tile number for given location if the map tile can do damage.
If the base map tile does not do damage then objects at the map location
are also searched and the tile number of the first object that can damage the player
is returned.
@function map_get_dmg_tile_num
@int x
@int y
@int z
@treturn int|nil tile number of the damaging tile or nil if no damaging tiles are found at the location
@within map
 */
static int nscript_map_get_dmg_tile_num(lua_State *L)
{
	Map *map = Game::get_game()->get_game_map();

  uint16 x, y;
  uint8 z;
  if(nscript_get_location_from_args(L, &x, &y, &z, 1) == false)
   return 0;

	Tile *t = map->get_dmg_tile(x, y, z);
	if(t != NULL)
	{
		lua_pushinteger(L, t->tile_num);
		return 1;
	}

	return 0;
}

/***
Returns true if a line between points x,y and x1, y1 does not cross any missile boundary tiles
@function map_can_reach_point
@int x
@int y
@int x1
@int y1
@int z
@treturn bool
@within map
 */
static int nscript_map_line_test(lua_State *L)
{
	Map *map = Game::get_game()->get_game_map();
	LineTestResult result;
	bool ret = false;

	uint16 x = (uint16) luaL_checkinteger(L, 1);
	uint16 y = (uint16) luaL_checkinteger(L, 2);

	uint16 x1 = (uint16) luaL_checkinteger(L, 3);
	uint16 y1 = (uint16) luaL_checkinteger(L, 4);
	uint8 level = (uint8) luaL_checkinteger(L, 5);

	//FIXME world wrapping for MD
	if(map->lineTest(x, y, x1, y1, level, LT_HitMissileBoundary, result) == false)
		ret = true;

	lua_pushboolean(L, (int)ret);
	return 1;
}

/***
Returns the first point on a line between x,y and x1, y1 where a missile boundary tile is crossed
If no boundary tiles are crossed on the line then x1, y1 are returned
@function map_line_hit_check
@int x
@int y
@int x1
@int y1
@int z
@treturn int,int an x,y coord
@within map
 */
static int nscript_map_line_hit_check(lua_State *L)
{
	Map *map = Game::get_game()->get_game_map();
	LineTestResult result;

	uint16 x = (uint16) luaL_checkinteger(L, 1);
	uint16 y = (uint16) luaL_checkinteger(L, 2);

	uint16 x1 = (uint16) luaL_checkinteger(L, 3);
	uint16 y1 = (uint16) luaL_checkinteger(L, 4);
	uint8 level = (uint8) luaL_checkinteger(L, 5);

  //FIXME world wrapping for MD
	if(map->lineTest(x, y, x1, y1, level, LT_HitMissileBoundary, result))
	{
		lua_pushinteger(L, result.hit_x);
		lua_pushinteger(L, result.hit_y);
	}
	else
	{
		lua_pushinteger(L, x1);
		lua_pushinteger(L, y1);
	}

	return 2;
}

/***
[U6 orig] los_range_check 0x2BB2F -> projectile_engine 0x37CBD (flags=0): true when the original 16x-pixel
Bresenham path from x,y reaches x1,y1 within `range` (ds:196C table) without being stopped by a missile
boundary (adjacent windows excepted). Unlike map_can_reach_point the start tile is not tested and a target
that is itself a boundary still counts as reached. See Map::u6_los_range_check.
@function map_los_range_check
@int x
@int y
@int x1
@int y1
@int z
@int range
@treturn bool reached
@treturn int stop x (the target's when reached)
@treturn int stop y
@within map
 */
static int nscript_map_los_range_check(lua_State *L)
{
	Map *map = Game::get_game()->get_game_map();

	uint16 x = (uint16) luaL_checkinteger(L, 1);
	uint16 y = (uint16) luaL_checkinteger(L, 2);
	uint16 x1 = (uint16) luaL_checkinteger(L, 3);
	uint16 y1 = (uint16) luaL_checkinteger(L, 4);
	uint8 level = (uint8) luaL_checkinteger(L, 5);
	uint8 range = (uint8) luaL_checkinteger(L, 6);
	// plan 109 §513 E2c: the caller's projectile tile (optional; absent = a drawn path whose rect is not modelled)
	uint16 tile = lua_gettop(L) < 7 ? U6_LOS_TILE_UNKNOWN : (uint16) luaL_checkinteger(L, 7);
	// plan 109 §513 F11: 37CBD's flags (optional; 1 = the boomerang's return: tests from the end, reversed sound)
	uint16 flags = lua_gettop(L) < 8 ? 0 : (uint16) luaL_checkinteger(L, 8);

	// plan 109i-42 §167: also the stop square, written back by the original 0x37CBD into the target coordinates
	uint16 sx = x1, sy = y1;
	lua_pushboolean(L, (int)map->u6_los_range_check(x, y, x1, y1, level, range, &sx, &sy, tile, flags));
	lua_pushinteger(L, sx);
	lua_pushinteger(L, sy);
	return 3;
}

/***
export map to Tiled TMX files. This creates 1 TMX file per map level. They are saved into the currently active save game directory.
@function map_export_tmx_files
@treturn bool returns true if the tmx files were created successfully. false on error
 */
static int nscript_map_export_tmx_files(lua_State *L)
{
  Game *game = Game::get_game();
  TMXMap *tmxMap = new TMXMap(game->get_tile_manager(), game->get_game_map(), game->get_obj_manager());
  lua_pushboolean(L, tmxMap->exportTmxMapFiles(game->get_save_manager()->get_savegame_directory(), game->get_game_type()));

  delete tmxMap;
  return 1;
}

/***
export tileset to a bmp file 'data/images/tiles/nn/custom_tiles.bmp' in the current savegame directory.
@function tileset_export
@bool[opt=false] overWriteFile specifies if the output file should be overwritten if it already exists.
@treturn bool returns true if the was written to disk. false otherwise
 */
static int nscript_tileset_export(lua_State *L)
{
   Game *game = Game::get_game();
   bool overwriteFile = false;

  if(lua_gettop(L) >= 1) {
    overwriteFile = (bool)lua_toboolean(L, 1);
  }

   std::string path;
   build_path(game->get_save_manager()->get_savegame_directory(), "data", path);
   build_path(path, "images", path);
   build_path(path, "tiles", path);
   build_path(path, get_game_tag(game->get_game_type()), path);

   if(!directory_exists(path.c_str())) {
     mkdir_recursive(path.c_str(), 0700);
   }

  build_path(path, "custom_tiles.bmp", path);

  if(!overwriteFile && file_exists(path.c_str())) {
    lua_pushboolean(L, false);
  } else {
    game->get_tile_manager()->exportTilesetToBmpFile(path, false);
    lua_pushboolean(L, true);
  }

   return 1;
}

/***
get a tile flag for a given tile number
@function tile_get_flag
@int tile_number
@int flag_set either 1, 2 or 3
@int bit_number bit number of flag from flag_set 0..7
@treturn bool|nil return flag or nil on error
 */
static int nscript_tile_get_flag(lua_State *L)
{
	uint16 tile_num = (uint16) luaL_checkinteger(L, 1);
	uint8 flag_set = (uint8) luaL_checkinteger(L, 2);
	uint8 bit = (uint8) luaL_checkinteger(L, 3);

	Tile *tile = Game::get_game()->get_tile_manager()->get_original_tile(tile_num);

	if(tile == NULL || flag_set < 1 || flag_set > 3 || bit > 7)
		return 0;

	uint8 bit_flags = 0;

	if(flag_set == 1)
	{
		bit_flags = tile->flags1;
	}
	else if(flag_set == 2)
	{
		bit_flags = tile->flags2;
	}
	else if(flag_set == 3)
	{
		bit_flags = tile->flags3;
	}

	lua_pushboolean(L, (bool)(bit_flags & (1 << bit)));
	return 1;
}

/***
get the description for a given tile number
@function tile_get_description
@int tile_number
@treturn string the descriptive string for the given tile number.
 */
static int nscript_tile_get_description(lua_State *L)
{
  uint16 tile_num = (uint16) luaL_checkinteger(L, 1);
  lua_pushstring(L, Game::get_game()->get_tile_manager()->lookAtTile(tile_num, 1, false));
  return 1;
}

/***
get the number of tile animations
@function anim_get_number_of_entries
@treturn int number of animations
*/
static int nscript_anim_get_number_of_entries(lua_State *L)
{
  lua_pushinteger(L, Game::get_game()->get_tile_manager()->get_number_of_animations());
  return 1;
}

/***
get the tile number for a given animation number
@function anim_get_tile
@int anim_index index of animation
@treturn int tile number
*/
static int nscript_anim_get_tile(lua_State *L)
{
  uint16 anim_index = (uint16) luaL_checkinteger(L, 1);

  lua_pushinteger(L, Game::get_game()->get_tile_manager()->get_anim_tile(anim_index));
  return 1;
}

/***
set the starting animation frame for a given animation number
@function anim_set_first_frame
@int anim_index index of animation loop to change
@int anim_start_tile the tile number of the start animation
*/
static int nscript_anim_set_first_frame(lua_State *L)
{
  uint16 anim_index = (uint16) luaL_checkinteger(L, 1);
  uint16 anim_start_tile = (uint16) luaL_checkinteger(L, 2);

  Game::get_game()->get_tile_manager()->set_anim_first_frame(anim_index, anim_start_tile);
  return 0;
}

/***
get the starting animation frame for a given animation number
@function anim_get_first_frame
@int anim_index index of animation
@treturn int tile number of first animation frame
*/
static int nscript_anim_get_first_frame(lua_State *L)
{
  uint16 anim_index = (uint16) luaL_checkinteger(L, 1);

  lua_pushinteger(L, Game::get_game()->get_tile_manager()->get_anim_first_frame(anim_index));
  return 1;
}

/***
start playing animation
@function anim_play
@int anim_index index of animation to play
*/
static int nscript_anim_play(lua_State *L)
{
   uint8 anim_index = (uint8) luaL_checkinteger(L, 1);
   Game::get_game()->get_tile_manager()->anim_play_repeated(anim_index);
   return 0;
}

/***
stop playing animation
@function anim_stop
@int anim_index index of animation
*/
static int nscript_anim_stop(lua_State *L)
{
   uint8 anim_index = (uint8) luaL_checkinteger(L, 1);
   Game::get_game()->get_tile_manager()->anim_stop_playing(anim_index);
   return 0;
}

/***
start earthquake effect. This shakes the mapwindow and makes a sound.
@function quake_start
@int magnitude quake strength
@int duration duration of effect in milliseconds
@treturn bool always returns true
@within effects
 */
static int nscript_quake_start(lua_State *L)
{
   Player *player = Game::get_game()->get_player();

   uint8 magnitude = (uint8)luaL_checkinteger(L, 1);
   uint32 duration = (uint32)luaL_checkinteger(L, 2);

   new QuakeEffect(magnitude, duration, player->get_actor());

   lua_pushboolean(L, true);
   return 1;
}

static int nscript_new_hit_entities_tbl_var(lua_State *L, ProjectileEffect *effect)
{
	   vector<MapEntity> *hit_items = effect->get_hit_entities();

	   lua_newtable(L);

	   for(uint16 i=0;i<hit_items->size();i++)
	   {
	      lua_pushinteger(L, i);

	      MapEntity m = (*hit_items)[i];
	      if(m.entity_type == ENT_OBJ)
	    	  nscript_obj_new(L, m.obj);
	      else if(m.entity_type == ENT_ACTOR)
	      {
	    	  nscript_new_actor_var(L, m.actor->get_actor_num());
	      }

	      lua_settable(L, -3);
	   }

	   return 1;
}

/***
Create an explosion at x,y on the current level. This function returns an iterator function
to iterate through a list of Actors and Objects that were hit by the explosion.
@function explosion_start
@int tile_number
@int x
@int y
@treturn table A table containing the hit Actor and Obj objects.
@usage
    local hit_items = explosion_start(0x17e, actor.x, actor.y)

    for k,v in pairs(hit_items) do
      if v.luatype == "actor" then
        actor_hit(v, random(1, 0x14))
      end
    end
@within effects
 */
static int nscript_u6_explosion_next(lua_State *L)
{
   unsigned gen=(unsigned)lua_tointeger(L,lua_upvalueindex(1));
   int slot=(int)lua_tointeger(L,lua_upvalueindex(2)),actor=-1;uint16 word=0;
   if(!U6ObjListBridge::get()->explosion_target(gen,slot,actor,&word) || actor<0) return 0;
   lua_pushinteger(L,slot+1);lua_replace(L,lua_upvalueindex(2));
   lua_pushinteger(L,slot);nscript_new_actor_var(L,(uint8)actor);lua_pushinteger(L,word);
   lua_pushboolean(L,U6ObjList::Mem::stack_class(word&0x3FF)==0);return 4;
}

static int nscript_u6_explosion_pairs(lua_State *L)
{
   lua_pushvalue(L,lua_upvalueindex(1));lua_pushinteger(L,0);
   lua_pushcclosure(L,nscript_u6_explosion_next,2);return 1;
}

static int nscript_explosion_start(lua_State *L)
{
   uint16 tile_num = (uint16)luaL_checkinteger(L, 1);
   uint16 x = (uint16)luaL_checkinteger(L, 2);
   uint16 y = (uint16)luaL_checkinteger(L, 3);

   U6ObjListBridge *b=U6ObjListBridge::get();
   bool checked=lua_toboolean(L,4) && Game::get_game()->get_game_type()==NUVIE_GAME_U6;
   b->code_run(U6RefCode::H_BLAST); // plan 113s S3: 0x38962
   bool active=b->active();unsigned gen=b->generation();
   U6ExplosionFootprint::State plan;vector<MapCoord> ends;
   uint8 z=0;Game::get_game()->get_map_window()->get_level(&z);
   if(checked && active) {
       if(!b->explosion_footprint(gen,x,y,z,plan)) { lua_newtable(L);lua_pushboolean(L,false);return 2; }
       // (plan 112j: 0x38962's words can lie past the map's edge, 0xFFFF for -1 - the drawn rays end on it, or on the start's
       // own column / row when that is past a dungeon's edge)
       const int last=z==0?0x3FF:0xFF,mx=x>last?x:last,my=y>last?y:last;
       for(int i=0;i<16;++i) {
           const int ex=(sint16)plan.x[i],ey=(sint16)plan.y[i];
           ends.push_back(MapCoord(ex<0?0:ex>mx?mx:ex,ey<0?0:ey>my?my:ey,z));
       }
   }
   if(checked && active && b->flight_ready())   // [U6 orig] plan 128: the pictures come with the flight's effects
   {
       U6ExplosionFootprint::State current;
       const bool good=b->explosion_footprint(gen,x,y,z,current,&plan,"explosion",tile_num);
       lua_newtable(L);
       if(good) { lua_newtable(L);lua_pushinteger(L,gen);lua_pushcclosure(L,nscript_u6_explosion_pairs,1);lua_setfield(L,-2,"__pairs");lua_setmetatable(L,-2); }
       lua_pushboolean(L,good);return 2;
   }
   MapCoord start=checked && active?MapCoord(x,y,z):MapCoord(x,y);
   ExpEffect *effect = new ExpEffect(tile_num, start,checked,ends.empty()?NULL:&ends);
   AsyncEffect *e = new AsyncEffect(effect);
   if(!checked) { e->run();return nscript_new_hit_entities_tbl_var(L,effect); }
   effect->retain();
   bool good=e->run_checked(*effect);
   if(good && active) {
       U6ExplosionFootprint::State current;
       good=b->explosion_footprint(gen,x,y,z,current,&plan,"explosion",tile_num);   // §513 F4: its flight's effects
   }
   if(!good) { lua_newtable(L);lua_pushboolean(L,false);effect->release();return 2; }
   if(active) {
       lua_newtable(L);lua_newtable(L);lua_pushinteger(L,gen);
       lua_pushcclosure(L,nscript_u6_explosion_pairs,1);lua_setfield(L,-2,"__pairs");lua_setmetatable(L,-2);
   } else nscript_new_hit_entities_tbl_var(L,effect);
   effect->release();lua_pushboolean(L,true);return 2;
}

/***
Creates a single tile projectile effect. This travels in a straight line from (startx,starty) to (targetx,targety)
the tile can leave a trail and rotate whilst moving.
@function projectile_anim
@int startx
@int starty
@int targetx
@int targety
@int speed how far the tile travels each update. The tile will move speed * 2 pixels along the line each iteration
@bool trail if true a copy of the tile will be left at intervals along the line
@int initial_tile_rotation in degrees
@int[opt=0] rotation_amount in degrees
@int[opt=0] src_tile_y_offset use by U6 projectile tiles which need to be centred vertically before rotation. eg arrows.
@treturn bool Always returns true
@within effects
 */
static int nscript_projectile_anim(lua_State *L)
{
uint16 tile_num = (uint16)luaL_checkinteger(L, 1);
   uint16 startx = (uint16)luaL_checkinteger(L, 2);
   uint16 starty = (uint16)luaL_checkinteger(L, 3);
   uint16 targetx = (uint16)luaL_checkinteger(L, 4);
   uint16 targety = (uint16)luaL_checkinteger(L, 5);
   uint16 speed = (uint16)luaL_checkinteger(L, 6);
   bool trail = (bool)lua_toboolean(L, 7);
   uint8 initial_tile_rotation = (uint8)luaL_checkinteger(L, 8);
   uint16 rotation_amount = 0;
   uint8 src_tile_y_offset = 0;

   if(lua_gettop(L) >= 9)
	   rotation_amount = (uint16)luaL_checkinteger(L, 9);

   if(lua_gettop(L) >= 10)
	   src_tile_y_offset = (uint8)luaL_checkinteger(L, 10);

   ProjectileEffect *projectile_effect = new ProjectileEffect(tile_num, MapCoord(startx,starty), MapCoord(targetx,targety), speed, trail, initial_tile_rotation, rotation_amount, src_tile_y_offset);
   AsyncEffect *e = new AsyncEffect(projectile_effect);
   e->run();

   lua_pushboolean(L, true);
   return 1;
}

/***
Create multiple projectile effects emanating from (startx,starty) going to multiple target locations
@function projectile_anim_multi
@int tile_number
@int startx
@int starty
@tparam {MapCoord,...} targets
@int speed
@int trail
@int initial_tile_rotation
@treturn table|bool A table containing the hit Actor and Obj objects. Or false if argument 4 isn't a table
@within effects
 */
static int nscript_projectile_anim_multi(lua_State *L)
{
   uint16 tile_num = (uint16)luaL_checkinteger(L, 1);
   uint16 startx = (uint16)luaL_checkinteger(L, 2);
   uint16 starty = (uint16)luaL_checkinteger(L, 3);

   if(!lua_istable(L, 4))
   {
	   lua_pushboolean(L, false);
	   return 1;
   }

   lua_pushvalue(L, 4); //push table containing targets to top of stack

   uint16 x = 0;
   uint16 y = 0;
   uint8 z = 0;

   vector<MapCoord> t;

   for(int i=1;;i++)
   {
	   lua_pushinteger(L, i);
	   lua_gettable(L, -2);

	   if(!lua_istable(L, -1)) //we've hit the end of our targets
	   {
		   printf("end = %d",i);
		   lua_pop(L, 1);
		   break;
	   }
	   //get target fields here.

	   get_tbl_field_uint16(L, "x", &x);
	   get_tbl_field_uint16(L, "y", &y);
	   get_tbl_field_uint8(L, "z", &z);

	   t.push_back(MapCoord(x,y,z));

	   lua_pop(L, 1);
   }

   uint16 speed = (uint16)luaL_checkinteger(L, 5);
   bool trail = (bool)luaL_checkinteger(L, 6);
   uint8 initial_tile_rotation = (uint8)luaL_checkinteger(L, 7);

   ProjectileEffect *effect = new ProjectileEffect(tile_num, MapCoord(startx,starty), t, speed, trail, initial_tile_rotation);
   AsyncEffect *e = new AsyncEffect(effect);
   e->run();

   return nscript_new_hit_entities_tbl_var(L, effect);
}

/***
Hit effect. Displays the hit/damage tile over the map at a given location for a short period of time. The hit sfx is also played.
@function hit_anim
@int x
@int y
@treturn bool Always returns true
@within effects
 */
static int nscript_hit_anim(lua_State *L)
{
   uint16 targetx = (uint16)luaL_checkinteger(L, 1);
   uint16 targety = (uint16)luaL_checkinteger(L, 2);


   AsyncEffect *e = new AsyncEffect(new HitEffect(MapCoord(targetx,targety)));
   e->run();

   lua_pushboolean(L, true);
   return 1;
}


/***
Call the C++ usecode look function for a given Obj
@function usecode_look
@tparam Obj object object to look at
@treturn bool returns true if the Obj has a C++ usecode look function
@within Object
 */
//FIXME need to move this into lua script.
static int nscript_usecode_look(lua_State *L)
{
   Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
   Obj *obj;
   
   obj = *s_obj;
   
   UseCode *usecode = Game::get_game()->get_usecode();
   Player *player = Game::get_game()->get_player();
   
   lua_pushboolean(L, (int)usecode->look_obj(obj, player->get_actor()));
   return 1;
}

/***
execute the pixelated map window fade out effect
@function fade_out
@within effects
 */
static int nscript_fade_out(lua_State *L)
{
	FadeEffect *f = new FadeEffect(FADE_PIXELATED, FADE_OUT);
	// [U6 orig] plan 109i-42 §81: the Avatar's death, the arrest and Help have no such fade - its pixels use the output RNG
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6) f->u6_output_pixels();
	AsyncEffect *e = new AsyncEffect(f);
	e->run();

	return 0;
}

/***
execute the pixelated map window fade in effect
@function fade_in
@within effects
 */
static int nscript_fade_in(lua_State *L)
{
	FadeEffect *f = new FadeEffect(FADE_PIXELATED, FADE_IN);
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6) f->u6_output_pixels();   // plan 109i-42 §81 (as fade_out)
	AsyncEffect *e = new AsyncEffect(f);
	e->run();

	return 0;
}

/***
pixel fade from one tile to another. If to_tile is not supplied the fade to blank
@function fade_tile
@tparam MapCoord|x,y,z location location for the effect to take place
@int from_tile tile number of the tile to fade from
@int[opt] to_tile tile number of the tile to fade to
@within effects
 */
static int nscript_fade_tile(lua_State *L)
{
	MapCoord loc;
	Tile *tile_from =  NULL;
	Tile *tile_to =  NULL;
	TileManager *tm = Game::get_game()->get_tile_manager();

	if(nscript_get_location_from_args(L, &loc.x, &loc.y, &loc.z) == false)
		return 0;

	if(lua_isnumber(L, 4))
		tile_from = tm->get_tile((uint16)luaL_checkinteger(L, 4));

	if(lua_gettop(L) > 4)
		tile_to = tm->get_tile((uint16)luaL_checkinteger(L, 5));


	AsyncEffect *e = new AsyncEffect(new TileFadeEffect(loc, tile_from, tile_to, FADE_PIXELATED, 10));
//	AsyncEffect *e = new AsyncEffect(new TileFadeEffect(loc, tile_from, 0, 4, false, 20));
	e->run();


	return 0;
}

/***
black fade effect on a given object
@function fade_obj
@tparam Obj obj object to fade
@int fade_color the colour (palette index) to fade the black pixels to.
@int fade_speed
@within effects
 */
static int nscript_black_fade_obj(lua_State *L)
{
	   Obj *obj = nscript_get_obj_from_args(L, 1);
	   uint8 fade_color = (uint8)lua_tointeger(L, 2);
	   uint16 fade_speed = (uint8)lua_tointeger(L, 3);

	   if(obj != NULL)
	   {
		   AsyncEffect *e = new AsyncEffect(new TileBlackFadeEffect(obj, fade_color, fade_speed));
		   e->run();
	   }

	   return 0;
}

/***
xor effect. XOR the colours on the mapwindow
@function xor_effect
@int duration in milliseconds
@within effects
 */
static int nscript_xor_effect(lua_State *L)
{
	uint16 duration = (uint16)luaL_checkinteger(L, 1);

	AsyncEffect *e = new AsyncEffect(new XorEffect(duration));
	e->run();

	return 0;
}

/***
xray effect. Disable map blacking. (see through walls)
@function xray_effect
@int duration in milliseconds
@within effects
 */
static int nscript_xray_effect(lua_State *L)
{
	uint16 duration = (uint16)luaL_checkinteger(L, 1);

	AsyncEffect *e = new AsyncEffect(new XRayEffect(duration));
	e->run();

	return 0;
}
/***
peer effect.
Display an overview of the current area in the MapWindow. Any new actions
cancel the effect and return to the script.
(area is 48x48 tiles around the player, regardless of MapWindow size)
@function peer_effect
@within effects
 */
static int nscript_peer_effect(lua_State *L)
{
	uint16 x, y;
	 uint8 z;

	 Game::get_game()->get_player()->get_location(&x,&y,&z);

	AsyncEffect *e = new AsyncEffect(new PeerEffect((x-x%8)-18,(y-y%8)-18,z, NULL, Game::get_game()->get_game_type() == NUVIE_GAME_U6));
		e->run(EFFECT_PROCESS_GUI_INPUT);
		// [U6 orig] plan 109 §513 2b-3: the spell's 0x3282F(0) (0x257D8) - no gem, then 04C0 0x92 -> 0x1DF45
		Game::get_game()->get_view_manager()->u6_redraw_1df45();

		return 0;
}

/***
wing strike effect. A dragon flies across the screen. (U6)
@function wing_strike_effect
@within effects
 */
static int nscript_wing_strike_effect(lua_State *L)
{
	Actor *actor = nscript_get_actor_from_args(L, 1);

	if(actor != NULL)
	{
		WingStrikeEffect *effect=new WingStrikeEffect(actor);
		AsyncEffect *e = new AsyncEffect(effect);
        lua_pushboolean(L,e->run_checked(*effect));return 1;
	}

	return 0;
}

/***
hail storm effect (U6). Hail stones rain down on the mapwindow.
@function hail_storm_effect
@tparam MapCoord|x,y,z location
@within effects
 */
static int nscript_hail_storm_effect(lua_State *L)
{
	MapCoord loc;
	if(nscript_get_location_from_args(L, &loc.x, &loc.y, &loc.z) == false)
		return 0;


	HailStormEffect *effect=new HailStormEffect(loc);
	AsyncEffect *e = new AsyncEffect(effect);
    lua_pushboolean(L,e->run_checked(*effect));return 1;


	return 0;
}

/***
wizard's eye effect (U6).
@function wizard_eye_effect
@tparam MapCoord|x,y,z start_location
@within effects
 */
static int nscript_wizard_eye_effect(lua_State *L)
{
	MapCoord loc;
	uint16 duration = (uint16)luaL_checkinteger(L, 1);

	if(nscript_get_location_from_args(L, &loc.x, &loc.y, &loc.z, 2) == false)
		return 0;

	AsyncEffect *e = new AsyncEffect(new WizardEyeEffect(loc, duration));
	e->run(EFFECT_PROCESS_GUI_INPUT);
	WizardEyeEffect::u6_panel_after();

	return 0;
}

/***
play the game end sequence then quit.
The file ending.lua is used from the relevant game's script directory.
@function play_end_sequence
 */
static int nscript_play_end_sequence(lua_State *L)
{
  get_cutscene()->moveToFront();

  Script::get_script()->play_cutscene("/ending.lua");

  Game::get_game()->quit();

  return 0;
}

/***
play a sound effect
@function play_sfx
@int sfx_id the sound effect index number.
@bool[opt=false] async_playback if true then the sfx is played back asynchronously.
 */
static int nscript_play_sfx(lua_State *L)
{
	bool play_mode = SFX_PLAY_SYNC;
	uint16 sfx_id = (uint16)luaL_checkinteger(L, 1);
	if(lua_gettop(L) > 1)
	{
		if(lua_toboolean(L, 2) == true)
			play_mode = SFX_PLAY_ASYNC;
	}

	// plan 109i-23: a third argument true asks for the checked wait (U6, async): false = the wait was refused and the
	// caller stops; otherwise (no output too) true
	if(play_mode == SFX_PLAY_ASYNC && lua_gettop(L) > 2 && lua_toboolean(L, 3) && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	{
		lua_pushboolean(L, Script::get_script()->get_sound_manager()->playSfxChecked(sfx_id) != 0);
		return 1;
	}
	Script::get_script()->get_sound_manager()->playSfx(sfx_id, play_mode);

	lua_pushboolean(L, true);
	return 1;
}

int nscript_u6llist_iter(lua_State *L)
{
   U6Link **s_link = (U6Link **)luaL_checkudata(L, 1, "nuvie.U6Link");
   U6Link *link = *s_link;

   if(link == NULL || link->data == NULL)
      return 0;

   Obj *obj = (Obj *)link->data;
   nscript_obj_new(L, obj);

   retainU6Link(link->next);
   *s_link = link->next;

   releaseU6Link(link); // release old link object.

   return 1;
}

int nscript_u6llist_iter_recursive(lua_State *L)
{
   std::stack<U6Link *> **s_stack = (std::stack<U6Link *> **)luaL_checkudata(L, 1, "nuvie.U6LinkRecursive");
   std::stack<U6Link *> *s = *s_stack;

   if(s->empty() || s->top() == NULL)
      return 0;

   U6Link *link = s->top();

   Obj *obj = (Obj *)link->data;
   nscript_obj_new(L, obj);

   s->pop();
   if(link->next != NULL)
   {
	   s->push(link->next);
	   retainU6Link(link->next);
   }

   if(obj->container && obj->container->count() > 0)
   {
	   s->push(obj->container->start());
	   retainU6Link(obj->container->start());
   }

   releaseU6Link(link); // release old link object.

   return 1;
}

int nscript_party_iter(lua_State *L)
{
   uint16 party_index = (uint16)lua_tointeger(L, lua_upvalueindex(1));
   
   if(party_index == Game::get_game()->get_party()->get_party_size())
      return 0;
   
   uint8 actor_num = Game::get_game()->get_party()->get_actor_num(party_index);
   
   lua_pushinteger(L, party_index + 1);
   lua_replace(L, lua_upvalueindex(1));
   
   nscript_new_actor_var(L, actor_num);
   
   return 1;
}

/***
Iterate through party members.
@function party_members
@usage
  local actor
  for actor in party_members() do
    actor.poisoned = false
  end
@within party
 */
static int nscript_party(lua_State *L)
{
   lua_pushinteger(L, 0);
   lua_pushcclosure(L, &nscript_party_iter, 1);
   return 1;
}

int nscript_find_obj_iter(lua_State *L)
{
	Obj *cur_obj = NULL;

	if(!lua_isnil(L, lua_upvalueindex(1)))
		cur_obj = nscript_get_obj_from_args(L, lua_upvalueindex(1));
	uint8 level = (uint8)lua_tointeger(L, lua_upvalueindex(2));
	bool match_frame_n = (bool)lua_toboolean(L, lua_upvalueindex(3));
	bool match_quality = (bool)lua_toboolean(L, lua_upvalueindex(4));

	if(cur_obj == NULL)
		return 0;

	ObjManager *obj_manager = Game::get_game()->get_obj_manager();
	Obj *next_obj = obj_manager->find_next_obj(level, cur_obj, match_frame_n, match_quality);

	if(next_obj == NULL)
	{
		lua_pushnil(L);
	}
	else
	{
		nscript_new_obj_var(L, next_obj);
	}
	lua_replace(L, lua_upvalueindex(1));

	lua_pushinteger(L, level);
	lua_replace(L, lua_upvalueindex(2));

	lua_pushboolean(L, match_frame_n);
	lua_replace(L, lua_upvalueindex(3));

	lua_pushboolean(L, match_quality);
	lua_replace(L, lua_upvalueindex(4));

	nscript_new_obj_var(L, cur_obj);

	return 1;
}

Obj *nscript_get_next_obj_from_area(U6Link **link, uint16 x, uint16 y, uint8 z, uint16 w, uint16 h, uint16 *xOffset, uint16 *yOffset)
{
  if(*link != NULL) {
    Obj *obj = (Obj *) (*link)->data;
    *link = (*link)->next;
    return obj;
  }

  ObjManager *obj_manager = Game::get_game()->get_obj_manager();
  while(*yOffset < h) {
    U6LList *list = obj_manager->get_obj_list(x + *xOffset, y + *yOffset, z);

    (*xOffset)++;
    if (*xOffset == w) {
      (*yOffset)++;
      *xOffset = 0;
    }

    if(list) {
      *link = list->start();
      if(*link) {
         Obj *obj = (Obj *) (*link)->data;
         *link = (*link)->next;
         return obj;
      }
    }
  }

  return NULL;
}

int nscript_find_obj_from_area_iter(lua_State *L)
{
   Obj *cur_obj = NULL;

  U6Link **s_link = (U6Link **)luaL_checkudata(L, lua_upvalueindex(1), "nuvie.U6Link");

  uint16 x = (uint16)lua_tointeger(L, lua_upvalueindex(2));
  uint16 y = (uint16)lua_tointeger(L, lua_upvalueindex(3));
  uint8 z = (uint8)lua_tointeger(L, lua_upvalueindex(4));
  uint16 width = (uint16)lua_tointeger(L, lua_upvalueindex(5));
  uint16 height = (uint16)lua_tointeger(L, lua_upvalueindex(6));
  uint16 xOffset = (uint16)lua_tointeger(L, lua_upvalueindex(7));
  uint16 yOffset = (uint16)lua_tointeger(L, lua_upvalueindex(8));

  releaseU6Link(*s_link); // release old link object.

  cur_obj = nscript_get_next_obj_from_area(s_link, x, y, z, width, height, &xOffset, &yOffset);

  retainU6Link(*s_link);

   if(cur_obj == NULL)
      return 0;

   lua_pushinteger(L, xOffset);
   lua_replace(L, lua_upvalueindex(7));

   lua_pushinteger(L, yOffset);
   lua_replace(L, lua_upvalueindex(8));

   nscript_new_obj_var(L, cur_obj);

   return 1;
}
/***
Iterate through all objects of a specific type on a given map level.
@function find_obj
@int z map level to search
@int obj_n object number to search for
@int[opt] frame_n filter search based on specific frame number
@int[opt] quality filter search based on specific quality value
@usage
  local loc = player_get_location()
  for obj in find_obj(loc.z, 223, 1) do
    if obj ~= nil then
      explode_obj(obj)
    end
  end
@within Object
 */
static int nscript_find_obj(lua_State *L)
{
	uint8 level = (uint8)luaL_checkinteger(L, 1);
	uint16 obj_n = (uint16)luaL_checkinteger(L, 2);
	uint16 frame_n = 0;
	bool match_frame_n = OBJ_NOMATCH_FRAME_N;
	uint16 quality = 0;
	bool match_quality = OBJ_NOMATCH_QUALITY;

	if(lua_gettop(L) >= 3 && !lua_isnil(L, 3))
	{
		frame_n = (uint16)luaL_checkinteger(L, 3);
		match_frame_n = OBJ_MATCH_FRAME_N;
	}

	if(lua_gettop(L) >= 4 && !lua_isnil(L, 4))
	{
		quality = (uint16)luaL_checkinteger(L, 4);
		match_quality = OBJ_MATCH_QUALITY;
	}

	ObjManager *obj_manager = Game::get_game()->get_obj_manager();
	Obj *obj = obj_manager->find_obj(level, obj_n, quality, match_quality, frame_n, match_frame_n);
	if(obj != NULL)
	{
		nscript_new_obj_var(L, obj);
	}
	else
	{
		lua_pushnil(L);
	}

	lua_pushinteger(L, level);
	lua_pushboolean(L, match_frame_n);
	lua_pushboolean(L, match_quality);

	lua_pushcclosure(L, &nscript_find_obj_iter, 4);

	return 1;
}

/***
Iterate through all objects within a given area.
@function find_obj_from_area
@tparam MapCoord|x,y,z location location for the effect to take place
@int width width of area to search
@int height height of area to search
@within Object
 */
static int nscript_find_obj_from_area(lua_State *L)
{
   MapCoord loc;
   int stackOffset = 4;
   if(nscript_get_location_from_args(L, &loc.x, &loc.y, &loc.z) == false)
      return 0;
   if(lua_istable(L, 1))
   {
      stackOffset = 2;
   }

   uint16 width = (uint16)luaL_checkinteger(L, stackOffset++);
   uint16 height = (uint16)luaL_checkinteger(L, stackOffset);

   U6Link **p_link = (U6Link **)lua_newuserdata(L, sizeof(U6Link *));
   *p_link = NULL;

   luaL_getmetatable(L, "nuvie.U6Link");
   lua_setmetatable(L, -2);

   lua_pushinteger(L, loc.x);
   lua_pushinteger(L, loc.y);
   lua_pushinteger(L, loc.z);
   lua_pushinteger(L, width);
   lua_pushinteger(L, height);
   lua_pushinteger(L, 0); //cur x offset
   lua_pushinteger(L, 0); //cur y offset

   lua_pushcclosure(L, &nscript_find_obj_from_area_iter, 8);

   return 1;
}

/***
Set specific game timer counter (U6).
These counters are decremented each turn and are used for things like torch duration, eclipse etc.
@function timer_set
@int timer_idx
@int value
@within time
 */
static int nscript_timer_set(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	uint8 timer_num = (uint8)luaL_checkinteger(L, 1);
	uint8 value = (uint8)luaL_checkinteger(L, 2);

	if(timer_num == GAMECLOCK_TIMER_U6_TIME_STOP && value < clock->get_timer(timer_num))
		U6DrvBlock::put(U6DrvBlock::STOPPED, value == 0); // [U6 orig] plan 115a: 0x13320 / 0x13330
	clock->set_timer(timer_num, value);

	return 0;
}

/***
Get specific game timer counter (U6).
These counters are decremented each turn and are used for things like torch duration, eclipse etc.
@function timer_get
@int timer_idx
@treturn integer value of the timer
@within time
 */
static int nscript_timer_get(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	uint8 timer_num = (uint8)luaL_checkinteger(L, 1);

	lua_pushinteger(L, clock->get_timer(timer_num));

	return 1;
}

/***
Set all timer counters with a given value
@function timer_update_all
@int value
@within time
 */
static int nscript_timer_update_all(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	uint8 value = (uint8)luaL_checkinteger(L, 1);

	clock->update_timers(value);

	return 0;
}

/***
Get the current year
@function clock_get_year
@treturn integer
@within time
 */
static int nscript_u6_explosion_chain(lua_State *L)
{
    unsigned gen=(unsigned)luaL_checkinteger(L,1);
    uint16 x=(uint16)luaL_checkinteger(L,2),y=(uint16)luaL_checkinteger(L,3);
    uint8 z=(uint8)luaL_checkinteger(L,4);
    lua_pushboolean(L,U6ObjListBridge::get()->explosion_chain(gen,x,y,z));return 1;
}

// [U6 orig] 0x2F3C2 (plan 109i-42 §138): u6_vine_trail(vine, x, y, z, frame) - the trail at the square the vine left
static int nscript_u6_vine_trail(lua_State *L)
{
    Actor *vine=nscript_get_actor_from_args(L,1);
    if(vine==NULL) return 0;
    uint16 x=(uint16)luaL_checkinteger(L,2),y=(uint16)luaL_checkinteger(L,3);
    uint8 z=(uint8)luaL_checkinteger(L,4),frame=(uint8)luaL_checkinteger(L,5);
    U6ObjListBridge::get()->vine_trail(vine,x,y,z,frame);
    return 0;
}

// [U6 orig] 0x15747 -> 0x2B8E1 (plan 109i-42 §184): u6_spell_target(x, y, z, kind) -> the record a spell's Enter key picks (an
// Actor, an Obj or nil) and true; nil and false without the shadow model / view image or outside the 11x11 cursor area
// (the caller keeps nuvie's lookup). kind -1: an object spell (0x223BC's [bp+8]).
// [U6 orig] plan 109i-42 §185: u6_magic_select_loc() -> x, y, z of the map square the Obj being resumed was picked on (Event's
// select_target while a spell waits for an object), once; nothing for an inventory / panel pick or an actor chosen by number
static int nscript_u6_magic_select_loc(lua_State *L)
{
    MapCoord c;
    Magic *magic=Game::get_game()->get_magic();
    if(!magic || !magic->u6_select_take(c)) return 0;
    lua_pushinteger(L,c.x);lua_pushinteger(L,c.y);lua_pushinteger(L,c.z);
    return 3;
}

static int nscript_u6_spell_target(lua_State *L)
{
    int x=(int)luaL_checkinteger(L,1),y=(int)luaL_checkinteger(L,2),z=(int)luaL_checkinteger(L,3),kind=(int)luaL_checkinteger(L,4);
    U6ObjListBridge *b=U6ObjListBridge::get();
    bool ok=false;
    Magic *magic=Game::get_game()->get_magic();
    const int given=magic ? magic->u6_get_select_rec() : -2; // (PB-4b-5c-5c: B6B3 as it is; -1: no record)
    int r=given!=-2 ? given : b->spell_target(x,y,z,kind,ok);
    if(given!=-2) ok=true;
    if(!ok) { lua_pushnil(L);lua_pushboolean(L,false);return 2; }
    Obj *o=r>=0x100 ? b->record_obj(r) : NULL;
    if(r<0) lua_pushnil(L);
    else if(r<0x100) { if(!nscript_new_actor_var(L,(uint16)r)) lua_pushnil(L); }
    else if(o) nscript_obj_new(L,o);
    else lua_pushnil(L);
    lua_pushboolean(L,true);
    return 2;
}

/***
[U6 orig] plan 112a: the first record of a square for the area spells 0x23AD5; with reveal also Reveal's work on it
@function u6_area_first
@int x
@int y
@bool[opt] reveal
@treturn Actor|Obj|nil the record
@treturn bool false: not modelled (no shadow list, or it stopped)
 */
static int nscript_u6_area_first(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	int r = b->area_first((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2));
	if(r >= 0 && lua_toboolean(L, 3))
		r = b->area_reveal(r);
	Obj *o = r >= 0x100 ? b->record_obj(r) : NULL;
	if(r >= 0 && r < 0x100) { if(!nscript_new_actor_var(L, (uint16)r)) lua_pushnil(L); }
	else if(o) nscript_obj_new(L, o);
	else lua_pushnil(L);
	lua_pushboolean(L, r != -2);
	return 2;
}

/* plan 112b: u6_spell_can_place(mover, x, y) - 0x25D7F with the actor as mover (without the shadow list nuvie's check_move,
 * danger not avoided): true / false; u6_spell_move(actor, x, y) - 0x1B26F to that square of the actor's level;
 * u6_spell_unmake(actor) - 0x1AC65, its things on its square. The caller watches u6_effects_call_guard for a stop. */
static int nscript_u6_spell_can_place(lua_State *L)
{
	Actor *a = nscript_get_actor_from_args(L, 1);
	uint16 x = (uint16)luaL_checkinteger(L, 2), y = (uint16)luaL_checkinteger(L, 3);
	if(!a) return 0;
	U6ObjListBridge *b = U6ObjListBridge::get();
	lua_pushboolean(L, b->active() ? b->spell_can_place(a, x, y) == 1 : a->check_move(x, y, a->get_z(), ACTOR_IGNORE_DANGER | ACTOR_IGNORE_PARTY_MEMBERS));
	return 1;
}

static int nscript_u6_spell_move(lua_State *L)
{
	Actor *a = nscript_get_actor_from_args(L, 1);
	if(!a) return 0;
	lua_pushboolean(L, a->move((uint16)luaL_checkinteger(L, 2), (uint16)luaL_checkinteger(L, 3), a->get_z(), ACTOR_FORCE_MOVE));
	return 1;
}

static int nscript_u6_spell_unmake(lua_State *L)
{
	Actor *a = nscript_get_actor_from_args(L, 1);
	if(a) U6ObjListBridge::get()->spell_unmake(a);
	return 0;
}

/* plan 112r: a monster made of an object record (U6ObjListBridge::omon_*): u6_omon(op, record, ...): last -> its record or nothing; next ->
 * is the next one such; can / move (record, x, y), unmake (record), own (record, alignment, worktype), int (record) -> 0x2B458's value,
 * thing (parent, type, frame, qty word, flags) -> record, -1; rec (obj) -> its record; animate (target record, record, alignment); slime (actor, x, y) */
static int nscript_u6_omon(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	const char *op = luaL_checkstring(L, 1);
	if(!strcmp(op, "last")) { if(!b->active() || b->omon_last < 0) return 0; lua_pushinteger(L, b->omon_last); return 1; }
	if(!strcmp(op, "next")) { lua_pushboolean(L, b->active() && b->actor_alloc_allowed() && b->free_head_object()); return 1; }
	if(!strcmp(op, "rec")) { Obj **p = (Obj **)luaL_checkudata(L, 2, "nuvie.Obj"); lua_pushinteger(L, b->active() ? b->obj_record(*p) : -1); return 1; }
	if(!strcmp(op, "slime")) { Actor *a = nscript_get_actor_from_args(L, 2); lua_pushboolean(L, b->omon_slime(a, luaL_checkinteger(L, 3), luaL_checkinteger(L, 4))); return 1; }
	const int r = luaL_checkinteger(L, 2);
	if(!strcmp(op, "can")) lua_pushboolean(L, b->omon_can(r, luaL_checkinteger(L, 3), luaL_checkinteger(L, 4)) == 1);
	else if(!strcmp(op, "move")) lua_pushboolean(L, b->omon_move(r, luaL_checkinteger(L, 3), luaL_checkinteger(L, 4)));
	else if(!strcmp(op, "unmake")) lua_pushboolean(L, b->omon_unmake(r));
	else if(!strcmp(op, "own")) lua_pushboolean(L, b->omon_own(r, (luaL_checkinteger(L, 3) - 1) << 5, luaL_checkinteger(L, 4)));
	else if(!strcmp(op, "animate")) lua_pushboolean(L, b->omon_animate(r, luaL_checkinteger(L, 3), (luaL_checkinteger(L, 4) - 1) << 5) == 1);
	else if(!strcmp(op, "thing")) lua_pushinteger(L, b->omon_thing(r, luaL_checkinteger(L, 3), luaL_checkinteger(L, 4), luaL_checkinteger(L, 5), luaL_checkinteger(L, 6)));
	else if(!strcmp(op, "int"))
	{
		int v = b->ds_get(0x3433 + r);
		if(b->active() && (b->model().flags[r] & 0x40)) { v -= 3; if(v < 1) v = 1; }
		lua_pushinteger(L, v);
	}
	else return 0;
	return 1;
}

// plan 112b: u6_spell_stop(what) - a named stop of the shadow list
static int nscript_u6_spell_stop(lua_State *L)
{
	U6ObjListBridge::get()->hook_unsupported(luaL_checkstring(L, 1));
	return 0;
}

// plan 112a: u6_status_sync(actor) - the model's status byte after a Lua write of the alignment
static int nscript_u6_status_sync(lua_State *L)
{
	U6ObjListBridge::get()->status_sync(nscript_get_actor_from_args(L, 1));
	return 0;
}

// [U6 orig] plan 109i-42 §194: u6_attack_forget(actor) - 0x2C39C-0x2C3A3, the lethal branch of the hit 0x2C2E5: ds:04A7 ==
// the actor -> -1 (other deaths, e.g. Armageddon's Actor.kill, leave it)
static int nscript_u6_attack_forget(lua_State *L)
{
	Actor *actor = nscript_get_actor_from_args(L);
	Player *player = Game::get_game()->get_player();
	if(actor && player && player->u6_attack_record == actor->get_actor_num())
		player->u6_attack_record = -1;
	return 0;
}

// [U6 orig] 0x2B8E1 (plan 109i-42 §139): u6_combat_obj_at(x, y, attacker) -> the record an attack picks on the square
// (an Actor, an Obj or nil) and false; without the shadow model (or after its stop) nuvie's own lookup - the actor
// standing there or owning a body object there (map_get_actor) - and true (compatibility)
// With a 4th argument true (plan 109i-42 §141) the record goes through 0x2D04C first: a body record's owner.
/* [U6 orig] plan 109 §513 W6-1b-6a-2d-2: a latched Attack whose stale B6B3 is not the hit square's record - 0x2D13D:71 takes
 * EC9E = B6B3 as it is; the hit and the damage go to 0x2D04C(EC9E) (2D13D.c 94-188). Returns its owner (actor / object) and
 * the raw record (as u6_combat_obj_at's first and third values), or nothing. */
static int nscript_u6_latched_target(lua_State *L)
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    const int raw=b->latched_ec9e;
    if(raw<0 || !b->active()) return 0;
    bool ok=false;
    int r=b->combat_resolve(raw,ok,false);   // (the word only: the record need not be on the attacked square)
    if(!ok || r<0) return 0;
    Obj *o=r>=0x100 ? b->record_obj(r) : NULL;
    if(r<0x100) { if(!nscript_new_actor_var(L,(uint16)r)) return 0; }
    else if(o) nscript_obj_new(L,o);
    else return 0;
    Obj *ro=raw>=0x100 ? b->record_obj(raw) : NULL;
    if(raw<0x100) { if(!nscript_new_actor_var(L,(uint16)raw)) lua_pushnil(L); }
    else if(ro) nscript_obj_new(L,ro);
    else lua_pushnil(L);
    return 2;
}

static int nscript_u6_combat_obj_at(lua_State *L)
{
    uint16 x=(uint16)luaL_checkinteger(L,1),y=(uint16)luaL_checkinteger(L,2);
    Actor *attacker=nscript_get_actor_from_args(L,3);
    if(attacker==NULL) return 0;
    const bool resolve=lua_toboolean(L,4)!=0;   // plan 109i-42 §141: then 0x2D04C, the record's owner
    U6ObjListBridge *b=U6ObjListBridge::get();
    bool ok=false;
    int r=b->combat_obj_at(x,y,attacker,ok);
    const int raw=r;                            // §145: the raw record (ds:EC9E) before 0x2D04C
    if(ok && resolve)
        r=b->combat_resolve(r,ok);
    if(ok)
    {
        Obj *o=r>=0x100 ? b->record_obj(r) : NULL;
        if(r<0) lua_pushnil(L);
        else if(r<0x100) { if(!nscript_new_actor_var(L,(uint16)r)) lua_pushnil(L); }
        else if(o) nscript_obj_new(L,o);
        else lua_pushnil(L);
        lua_pushboolean(L,false);
        if(!resolve) return 2;
        Obj *ro=raw>=0x100 ? b->record_obj(raw) : NULL;   // §145: the third value, the raw record
        if(raw<0) lua_pushnil(L);
        else if(raw<0x100) { if(!nscript_new_actor_var(L,(uint16)raw)) lua_pushnil(L); }
        else if(ro) nscript_obj_new(L,ro);
        else lua_pushnil(L);
        return 3;
    }
    Actor *a=Game::get_game()->get_actor_manager()->get_actor(x,y,attacker->get_z(),true,NULL);
    if(!a || !nscript_new_actor_var(L,a->get_actor_num())) lua_pushnil(L);
    lua_pushboolean(L,true);
    return 2;
}

// [U6 orig] 0x2BB89 -> 0x37CBD (plan 109i-42 §142 / §143b / §144): u6_attack_flight(attacker, x, y, range[, n]) -> path 0's end
// x, end y, reached, the end square's record's owner when not reached (an Actor, an Obj or nil), false, ds:EBFE, ds:EC00 (path
// 0's last square passed), the raw end square record when not reached (§145: ds:EC9E), then the other paths' ends (n - 1 pairs; n = the triple crossbow's bolts, at most 3); without the shadow model (or after its stop) x, y, true,
// nil and true (compatibility: the caller keeps nuvie's line check). Arg 6: the weapon (an Actor = its number, an Obj = its
// record or -1 unbound; anything else - a test fixture's Lua table - -2: no tile, UNKNOWN - plan 109 §513 F2: 0x2BB89's tile rule)
/* plan 109 §513 F5: u6_web_flight(caster, x, y) -> handled, reached. handled false: no shadow model (the caller keeps its
 * nine map_los_range_check); nil: refused (a named stop). The pending flight's effects: u6_flight_effects("web"). */
static int nscript_u6_web_flight(lua_State *L)
{
    Actor *caster=nscript_get_actor_from_args(L,1);
    uint16 x=(uint16)luaL_checkinteger(L,2),y=(uint16)luaL_checkinteger(L,3);
    bool reached=false;
    const int r=U6ObjListBridge::get()->web_flight(caster,x,y,reached);
    if(r<0) return 0;
    lua_pushboolean(L,r>0);lua_pushboolean(L,reached);return 2;
}

/* plan 109 §513 F7: u6_wind_flight(caster, x, y, tile) -> handled, list, ends. nil: refused (a named stop); false: no shadow
 * model (the caller keeps nuvie's own hits); true: the committed EC1E list (the checked explosion's generation __pairs:
 * slot, actor, numeric word) and the five rays' ends {x, y, z} */
static int nscript_u6_wind_flight(lua_State *L)
{
    Actor *caster=nscript_get_actor_from_args(L,1);
    uint16 x=(uint16)luaL_checkinteger(L,2),y=(uint16)luaL_checkinteger(L,3),tile=(uint16)luaL_checkinteger(L,4);
    U6ObjListBridge *b=U6ObjListBridge::get();
    const unsigned gen=b->generation();
    uint16 ex[5],ey[5];
    const int r=b->wind_flight(caster,x,y,tile,ex,ey);
    if(r<0) return 0;
    if(r==0) { lua_pushboolean(L,false);return 1; }
    lua_pushboolean(L,true);
    lua_newtable(L);lua_newtable(L);lua_pushinteger(L,gen);
    lua_pushcclosure(L,nscript_u6_explosion_pairs,1);lua_setfield(L,-2,"__pairs");lua_setmetatable(L,-2);
    lua_newtable(L);
    for(int i=0;i<5;++i) {
        lua_newtable(L);
        lua_pushinteger(L,ex[i]);lua_setfield(L,-2,"x");lua_pushinteger(L,ey[i]);lua_setfield(L,-2,"y");
        lua_pushinteger(L,caster->get_z());lua_setfield(L,-2,"z");
        lua_rawseti(L,-2,i+1);
    }
    return 3;
}

/* plan 109 §513 F-fade-a: u6_fade(mode, actor | obj) -> 0x37940(mode, record). nil: refused; false: no shadow model or (F-fade-b)
 * an object the model does not list (the caller keeps nuvie's own fade); true: done */
static int nscript_u6_fade(lua_State *L)
{
    uint16 mode=(uint16)luaL_checkinteger(L,1);
    if(Game::get_game()->get_game_type()!=NUVIE_GAME_U6) { lua_pushboolean(L,false); return 1; }
    U6ObjListBridge *b=U6ObjListBridge::get();
    int rec=-1;
    if(lua_isuserdata(L,2) && luaL_testudata(L,2,"nuvie.Obj")!=NULL) {
        Obj *o=nscript_get_obj_from_args(L,2);
        if(o==NULL) { lua_pushboolean(L,false); return 1; }
        if(!b->active()) { lua_pushboolean(L,false); return 1; }
        rec=b->obj_record(o);
        if(rec<0 || b->record_obj(rec)!=o) {   // F-fade-b: unlisted (e.g. a written-out block's object) - a named boundary
            if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST fade: no record for obj %u\n",(unsigned)o->obj_n);
            lua_pushboolean(L,false); return 1;
        }
    } else {
        Actor *a=nscript_get_actor_from_args(L,2);
        if(a==NULL) { lua_pushboolean(L,false); return 1; }
        rec=a->get_actor_num();
    }
    const int r=b->fade(mode,rec);
    if(r<0) return 0;
    lua_pushboolean(L,r>0);
    return 1;
}

static int nscript_u6_attack_flight(lua_State *L)
{
    Actor *attacker=nscript_get_actor_from_args(L,1);
    uint16 x=(uint16)luaL_checkinteger(L,2),y=(uint16)luaL_checkinteger(L,3);
    int range=(int)luaL_checkinteger(L,4);
    int n=(int)luaL_optinteger(L,5,1);
    if(attacker==NULL) return 0;
    U6ObjListBridge *b=U6ObjListBridge::get();
    int weapon_rec=-2;
    if(uint16 *wn=(uint16 *)luaL_testudata(L,6,"nuvie.Actor")) weapon_rec=*wn;
    else if(Obj **wo=(Obj **)luaL_testudata(L,6,"nuvie.Obj")) weapon_rec=(*wo && b->active()) ? b->obj_record(*wo) : -1;
    uint16 ex[3],ey[3],lx=0,ly=0;bool reached=true,ok=false;int raw=-1;
    int r=b->attack_flight(attacker,x,y,range,n,weapon_rec,ex,ey,reached,ok,lx,ly,raw);
    if(!ok) {
        lua_pushinteger(L,x);lua_pushinteger(L,y);lua_pushboolean(L,true);lua_pushnil(L);lua_pushboolean(L,true);
        return 5;
    }
    lua_pushinteger(L,ex[0]);lua_pushinteger(L,ey[0]);lua_pushboolean(L,reached);
    Obj *o=r>=0x100 ? b->record_obj(r) : NULL;
    if(r<0) lua_pushnil(L);
    else if(r<0x100) { if(!nscript_new_actor_var(L,(uint16)r)) lua_pushnil(L); }
    else if(o) nscript_obj_new(L,o);
    else lua_pushnil(L);
    lua_pushboolean(L,false);
    lua_pushinteger(L,lx);lua_pushinteger(L,ly);   // ds:EBFE / EC00 committed by attack_flight
    Obj *ro=raw>=0x100 ? b->record_obj(raw) : NULL; // §145: the raw end square record (ds:EC9E) when not reached
    if(raw<0) lua_pushnil(L);
    else if(raw<0x100) { if(!nscript_new_actor_var(L,(uint16)raw)) lua_pushnil(L); }
    else if(ro) nscript_obj_new(L,ro);
    else lua_pushnil(L);
    for(int i=1;i<n;++i) { lua_pushinteger(L,ex[i]);lua_pushinteger(L,ey[i]); }
    return 8+2*(n-1);
}

static int nscript_u6_explosion_source(lua_State *L)
{
    unsigned gen=(unsigned)luaL_checkinteger(L,1);
    Obj *source=nscript_get_obj_from_args(L,2);uint16 x=0,y=0;uint8 z=0;
    bool good=U6ObjListBridge::get()->explosion_source(gen,source,x,y,z);
    lua_pushboolean(L,good);lua_pushinteger(L,x);lua_pushinteger(L,y);lua_pushinteger(L,z);return 4;
}

static int nscript_u6_keg(lua_State *L)
{
    const char *op=luaL_checkstring(L,1);unsigned gen=(unsigned)luaL_checkinteger(L,2);
    U6ObjListBridge *b=U6ObjListBridge::get();
    if(!strcmp(op,"record")) {
        int r=-1;bool held=false;bool good=b->keg_record(gen,nscript_get_obj_from_args(L,3),r,held);
        lua_pushboolean(L,good);lua_pushinteger(L,r);lua_pushboolean(L,held);return 3;
    }
    if(!strcmp(op,"object")) {
        Obj *source=NULL;bool good=b->keg_object(gen,luaL_checkinteger(L,3),source,true);
        lua_pushboolean(L,good);if(good) nscript_new_obj_var(L,source);else lua_pushnil(L);return 2;
    }
    if(!strcmp(op,"redraw")) { lua_pushboolean(L,b->keg_redraw(gen));return 1; }
    return luaL_error(L,"unknown U6 keg reservation operation");
}

static int nscript_u6_explosion_finish(lua_State *L)
{
    lua_pushboolean(L,U6ObjListBridge::get()->explosion_finish((unsigned)luaL_checkinteger(L,1)));return 1;
}

static int nscript_u6_volcano(lua_State *L)
{
    const char *op=luaL_checkstring(L,1);
    unsigned gen=(unsigned)luaL_checkinteger(L,2);
    U6ObjListBridge *b=U6ObjListBridge::get();
    bool ok=false;
    if(!strcmp(op,"turn")) ok=b->volcano_turn(gen);
    else if(!strcmp(op,"update")) ok=b->volcano_update(gen);
    else return luaL_error(L,"unknown U6 volcano operation");
    lua_pushboolean(L,ok);return 1;
}

static int nscript_u6_ambient(lua_State *L)
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    const char *op=luaL_checkstring(L,1);
    bool active=Game::get_game()->get_game_type()==NUVIE_GAME_U6 && b->active();
    if(!strcmp(op,"turn")) { if(active) b->ambient_turn(); }
    else if(!strcmp(op,"bell")) { if(active) b->ambient_bell(); }
    else if(strcmp(op,"active")) return luaL_error(L,"unknown U6 ambient operation");
    lua_pushboolean(L,active); return 1;
}

static int nscript_u6_effects_call_current(lua_State *L)
{
    unsigned gen=(unsigned)luaL_checkinteger(L,1);bool active=lua_toboolean(L,2);
    U6ObjListBridge *b=U6ObjListBridge::get();
    bool ok=!b->effects_frame_refused() && b->generation()==gen && (!active || b->active());
    if(!ok) b->effects_note_refused();
    lua_pushboolean(L,ok);return 1;
}

static int nscript_u6_effects_call_state(lua_State *L)
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    lua_pushinteger(L,b->generation());lua_pushboolean(L,b->active());
    lua_pushboolean(L,b->effects_frame_refused());return 3;
}

/* [U6 orig] plan 109i-29b: the turn's light level (0x13959..0x13A0E) with the lit torch the actor loop kept; false
 * when the full frame its change runs was refused (the turn stops there) */
static int nscript_u6_view_light_turn(lua_State *L)
{
	bool ok = Game::get_game()->get_game_type() != NUVIE_GAME_U6 || U6ObjListBridge::get()->view_light_turn(lua_toboolean(L, 1));
	lua_pushboolean(L, ok);
	return 1;
}

static int nscript_u6_effects_flush(lua_State *L)
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    if(Game::get_game()->get_game_type()!=NUVIE_GAME_U6 || !b->active()) { lua_pushboolean(L,true); return 1; }
    U6ObjListBridge::EffectsResult result=b->effect_flush_hatch();   // plan 131 U5: inside a hatch, at once
    if(result==U6ObjListBridge::EFFECTS_NOT_READY) result=b->effect_dispatch(true,true);
    // plan 109i-12: a tile effect (0x12CCD) inside a still open command / transaction (mounting, leaving a vehicle,
    // a hatch) leaves the pending flush to the next one as before, instead of stopping (residual order difference)
    if(result==U6ObjListBridge::EFFECTS_NOT_READY && lua_toboolean(L,1)) { lua_pushboolean(L,true); return 1; }
    if(result==U6ObjListBridge::EFFECTS_NOT_READY) {
        b->hook_unsupported("explicit pending effects inside an open command/transaction"); b->effects_note_refused();
    }
    lua_pushboolean(L,result==U6ObjListBridge::EFFECTS_DONE); return 1;
}

/* u6_standing_hazard(actor) (plan 109i-14): [U6 orig] 0x13305's 0x12F9B through the shadow list's selector; nil without
 * the shadow (Lua's actor_map_dmg then), false refused, true done. */
static int nscript_u6_standing_hazard(lua_State *L)
{
    Actor *actor=nscript_get_actor_from_args(L,1);
    if(Game::get_game()->get_game_type()!=NUVIE_GAME_U6 || actor==NULL) { lua_pushnil(L); return 1; }
    int r=U6ObjListBridge::get()->standing_hazard(actor);
    if(r<0) lua_pushnil(L); else lua_pushboolean(L,r==1);
    return 1;
}

static int nscript_clock_get_year(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	if(clock == NULL)
		return 0;

	lua_pushinteger(L, clock->get_year());

	return 1;
}

/***
Get the current month
@function clock_get_month
@treturn integer
@within time
 */
static int nscript_clock_get_month(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	if(clock == NULL)
		return 0;

	lua_pushinteger(L, clock->get_month());

	return 1;
}

/***
Get the current day
@function clock_get_day
@treturn integer
@within time
 */
static int nscript_clock_get_day(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	if(clock == NULL)
		return 0;

	lua_pushinteger(L, clock->get_day());

	return 1;
}

/***
Get the clock minute value
@function clock_get_minute
@treturn integer
@within time
 */
static int nscript_clock_get_minute(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	lua_pushinteger(L, clock->get_minute());

	return 1;
}

/***
Get the clock hour value
@function clock_get_hour
@treturn integer the hour in 24 hour format
@within time
 */
static int nscript_clock_get_hour(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	lua_pushinteger(L, clock->get_hour());

	return 1;
}

/***
Increase the game clock by a number of minutes
@function clock_inc
@int minutes the number of minutes to increment the clock by
@within time
 */
static int nscript_clock_inc(lua_State *L)
{
	GameClock *clock = Game::get_game()->get_clock();

	uint16 minutes = (uint16)luaL_checkinteger(L, 1);

	clock->inc_minute(minutes);

	return 0;
}

/***
Set the current wind direction (U6).
@function wind_set_dir
@int direction new wind direction
 */
static int nscript_wind_set(lua_State *L)
{
	Weather *weather = Game::get_game()->get_weather();
	uint8 wind_dir = (uint8)luaL_checkinteger(L, 1);

	// [U6 orig] plan 109i-42 §32: Wind Change 0x2545C..0x2545F copies ds:B6D9 into ds:2C53 with no level rule (the next
	// 0x13305's 0x132A6 calms it below the surface)
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		weather->u6_set_wind_raw(wind_dir);
	else
		weather->set_wind_dir(wind_dir);

	return 0;
}

/***
Set the reference square of the next direction prompt's map presses (U6, plan 49): [U6 orig] Telekinesis
0x24006-0x24022 puts ds:04CA/04CB on the object. Cleared when the prompt ends.
@function direction_set_reference
@int x
@int y
 */
static int nscript_direction_set_reference(lua_State *L)
{
	Event *event = Game::get_game()->get_event();
	event->u6_dir_ref_x = (sint16)luaL_checkinteger(L, 1);
	event->u6_dir_ref_y = (sint16)luaL_checkinteger(L, 2);
	event->u6_dir_ref_set = true;
	return 0;
}

/***
The last direction input (U6, plan 49): [U6 orig] ds:B6D9, set by direction keys and map presses as they are read,
in nuvie's direction numbering.
@function direction_last_input
@treturn integer
 */
static int nscript_direction_last_input(lua_State *L)
{
	lua_pushinteger(L, get_nuvie_dir_code((uint8)Game::get_game()->get_event()->u6_b6d9));
	return 1;
}

/***
Get the current wind direction (U6).
@function wind_get_dir
@treturn integer
 */
static int nscript_wind_get(lua_State *L)
{
	Weather *weather = Game::get_game()->get_weather();
	lua_pushinteger(L, weather->get_wind_dir());
	return 1;
}

/***
Get input from the keyboard
@function input_select
@string allowed_characters set to nil if all characters are permitted
@bool can_escape can the player use escape to skip input
@treturn string characters input by the player
@within io
 */
static int nscript_input_select(lua_State *L)
{
	const char *allowed_chars = NULL;

	if(!lua_isnil(L, 1))
		allowed_chars = luaL_checkstring(L, 1);

	bool can_escape = lua_toboolean(L, 2);

	TextInputEffect *inputEffect = new TextInputEffect(allowed_chars, can_escape);
	AsyncEffect *e = new AsyncEffect(inputEffect);
	e->run(EFFECT_PROCESS_GUI_INPUT);

	std::string input = inputEffect->get_input();

	lua_pushstring(L, input.c_str());

	return 1;
}

/***
Get an integer number as input from the player.
The characters input by the player are converted into an integer using the
C function strtol()
@function input_select_integer
@string allowed_characters set to nil if all characters are permitted
@bool can_escape can the player use escape to skip input
@treturn integer number input by the player
@within io
 */
static int nscript_input_select_integer(lua_State *L)
{
	const char *allowed_chars = NULL;

	if(!lua_isnil(L, 1))
		allowed_chars = luaL_checkstring(L, 1);

	bool can_escape = lua_toboolean(L, 2);

	TextInputEffect *inputEffect = new TextInputEffect(allowed_chars, can_escape);
	AsyncEffect *e = new AsyncEffect(inputEffect);
	e->run(EFFECT_PROCESS_GUI_INPUT);

	std::string input = inputEffect->get_input();

	int num = (int)strtol(input.c_str(), (char **)NULL, 10);
	lua_pushinteger(L, num);

	return 1;
}

/***
Iterate through objects at a given map location
@function objs_at_loc
@tparam MapCoord|x,y,z location
@within Object
 */
static int nscript_objs_at_loc(lua_State *L)
{
   U6Link *link = NULL;
   ObjManager *obj_manager = Game::get_game()->get_obj_manager();
   
   uint16 x, y;
   uint8 z;
   
   if(nscript_get_location_from_args(L, &x, &y, &z) == false)
      return 0;

   if(x >= 0 &&  x < 1024 && y >= 0 && y < 1024 && z >= 0 && z <= 5)
   {
      U6LList *obj_list = obj_manager->get_obj_list(x, y, z);
      if(obj_list != NULL)
         link = obj_list->start();
   }
   else
   {
      DEBUG(0, LEVEL_ERROR, "objs_at_loc() Invalid coordinates (%d, %d, %d)\n", x, y, z);
   }

   lua_pushcfunction(L, nscript_u6llist_iter);
   
   U6Link **p_link = (U6Link **)lua_newuserdata(L, sizeof(U6Link *));
   *p_link = link;

   if(link)
      retainU6Link(link);

   luaL_getmetatable(L, "nuvie.U6Link");
   lua_setmetatable(L, -2);
   
   return 2;
}

/***
Find a volcano object near the player. This function searches an area +/- 5 tiles around the location specified.
The search starts top left and finishes bottom right. The first volcano/fumarole object found is returned.
@function find_volcano_near_player
@tparam MapCoord|x,y,z location centre of the search area
@treturn Obj|nil first volcano/fumarole object found or nil if none found.
@within Object
 */
static int nscript_find_volcano_obj_near_player(lua_State *L)
{
  uint16 x, y;
  uint8 z;
  const uint8 range = 5;
  ObjManager *obj_manager = Game::get_game()->get_obj_manager();

  Game::get_game()->get_player()->get_location(&x, &y, &z);

  for(uint16 i=y-range;i<y+range;i++)
  {
    for(uint16 j=x-range;j<x+range;j++)
    {
      U6LList *obj_list = obj_manager->get_obj_list(j, i, z);
      if(obj_list)
      {
        for(U6Link *link=obj_list->start();link;link=link->next)
        {
          Obj *o = (Obj *)link->data;
          if(o->obj_n == OBJ_U6_VOLCANO || o->obj_n == OBJ_U6_FUMAROLE)
          {
            nscript_new_obj_var(L, o);
            return 1;
          }
        }
      }
    }
  }
  return 0;
}

/***
Iterate through objects in a container.
@function container_objs
@tparam Obj container container object to search.
@bool[opt=false] is_recursive should we search containers inside the container?
@usage
  local child
  for child in container_objs(obj) do  -- look through container for effect object.
    if child.obj_n == 337 then --effect
      found = true
      print("\nIt's trapped.\n");
      break
    end
  end
@within Object
 */
static int nscript_container(lua_State *L)
{
	bool is_recursive = false;
	Obj **s_obj = (Obj **)luaL_checkudata(L, 1, "nuvie.Obj");
	Obj *obj;

	obj = *s_obj;

	U6LList *obj_list = obj->container;

    if(lua_gettop(L) >= 2)
    	is_recursive = lua_toboolean(L, 2);

    return nscript_init_u6link_iter(L, obj_list, is_recursive);
}

int nscript_init_u6link_iter(lua_State *L, U6LList *list, bool is_recursive)
{
	U6Link *link = NULL;

    if(list != NULL)
       link = list->start();

    retainU6Link(link);

    if(is_recursive)
    {
    	lua_pushcfunction(L, nscript_u6llist_iter_recursive);

    	std::stack<U6Link *> **p_stack = (std::stack<U6Link *> **)lua_newuserdata(L, sizeof(std::stack<U6Link *> *));
		*p_stack = new std::stack<U6Link *>();
		(*p_stack)->push(link);

		luaL_getmetatable(L, "nuvie.U6LinkRecursive");
    }
    else
    {
    	lua_pushcfunction(L, nscript_u6llist_iter);

		U6Link **p_link = (U6Link **)lua_newuserdata(L, sizeof(U6Link *));
		*p_link = link;

		luaL_getmetatable(L, "nuvie.U6Link");
    }

	lua_setmetatable(L, -2);

	return 2;
}

/***
Is the god mode cheat currently active?
@function is_god_mode_enabled
@treturn bool
 */
static int nscript_is_god_mode_enabled(lua_State *L)
{
	bool god_mode = Game::get_game()->is_god_mode_enabled();
	lua_pushboolean(L, god_mode);
	return 1;
}

/***
Set armageddon flag
@function set_armageddon
@bool new_value
 */
static int nscript_set_armageddon(lua_State *L)
{
	Game::get_game()->set_armageddon((bool)lua_toboolean(L, 1));
	return 0;
}

/***
Toggle mouse cursor visibility.
@function mouse_cursor_visible
@bool visible
@within io
 */
static int nscript_mouse_cursor_show(lua_State *L)
{
	bool show_cursor = lua_toboolean(L, 1);
	Cursor *cursor = Game::get_game()->get_cursor();
	if(cursor)
	{
		if(show_cursor)
		{
			cursor->show();
		}
		else
		{
			cursor->hide();
		}
	}
	return 0;
}

/***
Select which mouse cursor pointer to use.
@function mouse_cursor_set_pointer
@int pointer_index
@within io
 */
static int nscript_mouse_cursor_set_pointer(lua_State *L)
{
	uint8 new_pointer = lua_tointeger(L, 1);
	Cursor *cursor = Game::get_game()->get_cursor();
	if(cursor)
	{
		cursor->set_pointer(new_pointer);
	}

	return 0;
}

/***
Pause the script. Tile animation will continue while the script is paused.
@function script_wait
@int duration in milliseconds
@within io
 */
static int nscript_wait(lua_State *L)
{
  uint32 duration = (uint32)luaL_checkinteger(L, 1);

  Game::get_game()->get_map_window()->updateAmbience();
  Game::get_game()->get_view_manager()->update();

  AsyncEffect *e = new AsyncEffect(new TimedEffect(duration));
  e->run(EFFECT_PROCESS_GUI_INPUT);


  return 0;
}

/***
Centre the mapwindow at a given location.
@function mapwindow_center_at_location
@int x
@int y
@int z
@within mapwindow
 */
static int nscript_mapwindow_center_at_loc(lua_State *L)
{
  MapWindow *map_window = Game::get_game()->get_map_window();

  uint16 x = (uint16) luaL_checkinteger(L, 1);
  uint16 y = (uint16) luaL_checkinteger(L, 2);
  uint8 z = (uint8) luaL_checkinteger(L, 3);

  map_window->centerMap(x, y, z);

  return 0;
}

/***
[U6 orig] plan 109i-33: a party member's lit torch after a nonzero roll in 0x13305 (0x13427..0x1346C) - more fuel than
the turns (signed word) keeps it lit and burns them off the count byte; else "A torch burned out.\n" (0x3D513) and
0x1AC65 deletes it (the shadow's 1AC65 port; without the shadow nuvie removes it without its unready usecode).
@function u6_torch_burn
@tparam Obj obj
@int turns
@treturn bool true: still lit, false: burned out, nil: the shadow refused (end the turn)
@within Object
 */
static int nscript_u6_torch_burn(lua_State *L)
{
	Game *game = Game::get_game();
	Obj *o = nscript_get_obj_from_args(L, 1);
	int turns = (int)luaL_checkinteger(L, 2);
	if(o == NULL)
		return 0;
	bool burn = (o->qty & 0xFF) <= (int)(sint16)(uint16)turns;
	if(burn)
		game->get_scroll()->display_string("A torch burned out.\n");
	int r = U6ObjListBridge::get()->torch_burn(o, turns);
	if(r == -2)
		return 0;
	if(r == -1)
	{
		if(!burn)
			o->qty = (o->qty & 0xFF00) | (((o->qty & 0xFF) - turns) & 0xFF);
		else
		{
			Actor *h = o->get_actor_holding_obj();
			game->get_view_manager()->u6_033a_if_shown(h); // [U6 orig] plan 109 §513 2b-1: 0x1AC65's 033A (the shown inventory)
			if(h) h->inventory_remove_obj(o, false);
			else game->get_obj_manager()->unlink_from_engine(o, false);
			delete_obj(o);
		}
	}
	if(burn)
		game->get_map_window()->updateBlacking();
	lua_pushboolean(L, !burn);
	return 1;
}

/***
[U6 orig] plan 109i-32: one view step of the telescope 0x35127 - ds:05E8 = special, the centre ds:2C56/2C58 = x, y
(on) or the selected actor again (not on), 2A48 = 1 before the 0x1CB82 (exch 1) or before the 0x12C6C (exch 2), then
0x1CB82, 0x1838C's list part on the centre (ObjManager::u6_update - also without the shadow), 17B0 = 1 (0x18361)
and 0x12C6C. False: the shadow refused a pass or stopped in this step.
@function u6_view_step
@int x
@int y
@int z
@int special
@int exch
@bool on
@treturn bool
@within mapwindow
 */
static int nscript_u6_view_step(lua_State *L)
{
	Game *game = Game::get_game();
	uint16 x = (uint16)luaL_checkinteger(L, 1), y = (uint16)luaL_checkinteger(L, 2);
	uint8 z = (uint8)luaL_checkinteger(L, 3);
	uint16 special = (uint16)luaL_checkinteger(L, 4);
	int exch = (int)luaL_checkinteger(L, 5);
	bool on = lua_toboolean(L, 6);
	U6ObjListBridge *b = U6ObjListBridge::get();
	game->get_map_window()->u6_centre_override(on, x, y);
	// plan 123: the telescope runs from its direction to its end without a wait - no idle pass in the frames nuvie shows between its steps
	const bool ran = b->view_owner;
	b->view_owner = special != 0;
	const bool ok = b->view_pass(x, y, z, special, exch);
	if(!ok && (ran || b->view_owner))
	{
		b->view_owner = false; // plan 124: the view ends here - no key waits for a read that may not come
		game->get_event()->u6_kept_drop();
	}
	if(getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr, "U6OBJLIST view step %d,%d,%d special %d exch %d centre %s: %s\n", x, y, z, special, exch,
		        on ? "set" : "actor", ok ? "ok" : "refused");
	lua_pushboolean(L, ok);
	return 1;
}

/***
[U6 orig] plan 109i-32: the telescope's "nowhere." - the centre goes back to the selected actor (the original
keeps the telescope's centre until the next writer of ds:2C56; not ported) without a pass.
@function u6_view_centre_clear
@within mapwindow
 */
static int nscript_u6_view_centre_clear(lua_State *L)
{
	Game::get_game()->get_map_window()->u6_centre_override(false);
	U6ObjListBridge::get()->view_special_set(0);
	return 0;
}

/***
[U6 orig] plan 109i-39: a number the original prints (printf %d %u %o %x, '#') sets ds:049D to (value != 1); call it
where the U6 scripts print such a number, so that later names choose their '/' '\\' sections from it
@function u6_text_number
@int n
@within mapwindow
 */
static int nscript_u6_text_number(lua_State *L)
{
	MsgScroll::u6_number((int)luaL_checkinteger(L, 1));
	return 0;
}

/***
[U6 orig] plan 109i-39: Look's 0x30527 / 0x3056C - the count ("%d ", which sets ds:049D) or article and the name as
ds:049D then chooses it; returns the text and 0x2FED1's value (the count, 1 for an article)
@function u6_look_count
@tparam Obj obj
@treturn string,int
@within Object
 */
static int nscript_u6_look_count(lua_State *L)
{
	Obj *o = nscript_get_obj_from_args(L, 1);
	if(o == NULL) return 0;
	int n = 1;
	Obj *first = Game::get_game()->get_event()->u6_look_first; // (plan 124: the count / article of the thing picked, the name of the one it moved to)
	std::string t = static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_count_name(first ? first : o, &n, first ? o : NULL);
	lua_pushstring(L, t.c_str());
	lua_pushinteger(L, n);
	return 2;
}

/***
[U6 orig] plan 109i-39b: a thing's name printed alone (0x1D15C + "%s"): its '/' sections follow ds:049D
@function u6_obj_name
@tparam Obj obj
@treturn string
@within Object
 */
static int nscript_u6_obj_name(lua_State *L)
{
	Obj *o = nscript_get_obj_from_args(L, 1);
	if(o == NULL) return 0;
	lua_pushstring(L, static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_name(o).c_str());
	return 1;
}

/***
[U6 orig] plan 124: Look 0x302F7 after the armour (U6UseCode::u6_look_rest)
@function u6_look_rest
@tparam Obj obj
@treturn int 1 a text was read, 2 the line is ended and the search follows, 0 nothing printed
@within Object
 */
static int nscript_u6_look_rest(lua_State *L)
{
	Obj *o = nscript_get_obj_from_args(L, 1);
	if(o == NULL) return 0;
	lua_pushinteger(L, static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_look_rest(o));
	return 1;
}

/***
[U6 orig] plan 109i-39: Look's weight 0x1D8B1 + 0x1D957 (own + contents, word sums) as a signed word
@function u6_look_weight
@tparam Obj obj
@treturn int
@within Object
 */
static int nscript_u6_look_weight(lua_State *L)
{
	Obj *o = nscript_get_obj_from_args(L, 1);
	if(o == NULL) return 0;
	U6ObjListBridge::get()->cut_ring_walk(o, "look", "0x1D957");
	lua_pushinteger(L, (sint16)(uint16)Game::get_game()->get_obj_manager()->u6_obj_weight_int(o, true));
	return 1;
}

/***
[U6 orig] plan 109i-35: the centre ds:2C56/2C58 (the selected actor, the telescope's view or the Wizard Eye's)
@function u6_view_centre
@treturn int x, y, z (original full word layer)
@within mapwindow
 */
/* u6_view_centre_state(): whether the original centre holds an explicit value, then the centre (plan 109i-41a: the
 * telescope saves it on entry, 0x35134/0x3513A, and puts it back after a direction, 0x35228/0x3522E) */
static int nscript_u6_view_centre_state(lua_State *L)
{
	MapWindow *mw = Game::get_game()->get_map_window();
	uint16 x, y;
	mw->u6_effect_centre(x, y);
	lua_pushboolean(L, mw->u6_centre_on);
	lua_pushinteger(L, x); lua_pushinteger(L, y);
	return 3;
}

static int nscript_u6_view_centre(lua_State *L)
{
	uint16 x, y;
	Game *g=Game::get_game();
	g->get_map_window()->u6_effect_centre(x, y);
	U6ObjListBridge *b=U6ObjListBridge::get();
	uint16 z=b->active() ? (uint16)b->model().level : g->get_player()->get_actor()->get_z();
	lua_pushinteger(L, x); lua_pushinteger(L, y);
	lua_pushinteger(L,z);return 3;
}

/***
[U6 orig] plan 109i-42 §218: 0x2AB7A's candidate test 0x2AC84 - the actor's record is on the map (flags & 0x18 == 0)
@function u6_actor_on_map
@tparam Actor actor
@treturn bool
 */
static int nscript_u6_actor_on_map(lua_State *L)
{
	Actor *actor = nscript_get_actor_from_args(L, 1);
	lua_pushboolean(L, U6ObjListBridge::get()->actor_on_map(actor));
	return 1;
}

/***
[U6 orig] plan 109i-42 §219a: the X/Y the original's worktypes read from ds:6828 - the model's location bytes for a record
inside another (the roster aboard / in the selector alias), else the native square
@function u6_actor_record_xy
@tparam Actor actor
@treturn int x
@treturn int y
 */
static int nscript_u6_actor_record_xy(lua_State *L)
{
	Actor *actor = nscript_get_actor_from_args(L, 1);
	int x, y;
	U6ObjListBridge::get()->actor_record_xy(actor, x, y);
	lua_pushinteger(L, x); lua_pushinteger(L, y);
	return 2;
}

/***
[U6 orig] plan 113r: X, Y and level of ds:6828[n] as they are, a dead or deleted actor's too (without the shadow list: nuvie's own,
a dead one's level 0xF)
@function u6_actor_record_xyz
@tparam Actor actor
@treturn int, int, int
 */
static int nscript_u6_actor_record_xyz(lua_State *L)
{
	Actor *actor = nscript_get_actor_from_args(L, 1);
	if(!actor) return 0;
	U6ObjListBridge *b = U6ObjListBridge::get();
	const int n = actor->get_actor_num();
	const bool live = b->active();
	lua_pushinteger(L, live ? b->model().X(n) : actor->get_x());
	lua_pushinteger(L, live ? b->model().Y(n) : actor->get_y());
	lua_pushinteger(L, live ? b->model().Z(n) : actor->is_alive() ? actor->get_z() : 0xF);
	return 3;
}

/***
[U6 orig] plan 109i-42 §219f: 0x19FFD(y, x, 0) - the actor whose record is on the square (records, not native squares)
@function u6_actor_at_record
@int x
@int y
@treturn Actor|nil
 */
static int nscript_u6_actor_at_record(lua_State *L)
{
	int i = U6ObjListBridge::get()->actor_at_record((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2));
	if(i < 0)
		return 0;
	nscript_new_actor_var(L, (uint16)i);
	return 1;
}

/***
plan 109i-42 §218 (user decision 2026-11-13): the selector alias's soft-lock - 0x2AB7A never finds a WT-2 actor on the map
and refills / advances turns forever; the loop stays in actor_update_all and, at each refill while no WT-2 actor is on the
map, takes only the window's quit request: SDL_QUIT (pumped, removed, nothing else touched) -> Game::quit(), true.
Test only (U6_SELFTEST and U6_SELFTEST_SOFTLOCK_QUIT=N, N >= 1): the N-th poll pushes an SDL_QUIT first.
@function u6_softlock_quit
@treturn bool true when the game is to quit
 */
static int nscript_u6_softlock_quit(lua_State *L)
{
	static int polls = 0;
	Game *g = Game::get_game();
	polls++;
	const char *st = getenv("U6_SELFTEST"), *qn = getenv("U6_SELFTEST_SOFTLOCK_QUIT");
	if(st && qn)
	{
		int n = atoi(qn);
		GameClock *c = g->get_clock();
		fprintf(stderr, "U6 softlock poll %d day %u minute %u\n", polls, (unsigned)c->get_day(), (unsigned)(c->get_hour() * 60 + c->get_minute()));
		if(n >= 1 && polls == n)
		{
			SDL_Event quit;
			memset(&quit, 0, sizeof(quit));
			quit.type = SDL_QUIT;
			if(SDL_PushEvent(&quit) != 1)
				fprintf(stderr, "U6 softlock test quit not pushed: %s\n", SDL_GetError());
		}
	}
	SDL_PumpEvents();
	SDL_Event ev;
	if(SDL_PeepEvents(&ev, 1, SDL_GETEVENT, SDL_QUIT, SDL_QUIT) > 0)
	{
		if(st)
			fprintf(stderr, "U6 softlock quit at poll %d\n", polls);
		g->quit();
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushboolean(L, false);
	return 1;
}

/***
[U6 orig] the cache origin ds:BBC8/BBCA and level of the last 0x18146 (plan 109i-32: the moongates 0x131CA test
against it); nil before the first refresh.
@function u6_cache_origin
@treturn int x, y, z
@within mapwindow
 */
/***
[U6 orig] plan 109i-40d2f: the shadow model's free object records (ds:obj free count), or nil without the shadow list -
a creation whose result the original does not look at (0x1326C's moongate) makes nothing when it is 0.
@function u6_obj_pool_free
@treturn int|nil
@within objects
 */
/***
[U6 orig] plan 109i-40d2e: the object records 0x3600E's equipment can still get - max(0, the model's free records - the
body records 0x363E9 makes first: 0x19B 4, 0x176 8, >= 0x1AA 1), or nil without the shadow list
@function u6_construct_budget
@tparam Actor actor
@treturn int|nil
@within objects
 */
static int nscript_u6_construct_budget(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	Actor *a = nscript_get_actor_from_args(L, 1);
	if(!b->active() || !a)
		return 0;
	uint16 t = a->get_obj_n();
	int bodies = t == 0x19B ? 4 : t == 0x176 ? 8 : t >= 0x1AA ? 1 : 0;
	int free = b->model().obj_free_n - bodies;
	lua_pushinteger(L, free > 0 ? free : 0);
	return 1;
}

/***
[U6 orig] plan 109i-40d2e: flags[-1] |= v through a failed creation (0x3605A) - ds:A0AA, actor 0xFF's status byte, in the
shadow model and in nuvie
@function u6_alias_a0aa_or
@int v
@within objects
 */
static int nscript_u6_alias_a0aa_or(lua_State *L)
{
	uint8 v = (uint8)luaL_checkinteger(L, 1);
	U6ObjListBridge *b = U6ObjListBridge::get();
	Actor *a255 = Game::get_game()->get_actor_manager()->get_actor(0xFF);
	if(b->active())
		b->alias_a0aa_or(v);
	if(a255)
		a255->u6_set_status_byte(a255->u6_status_byte() | v);
	return 0;
}

/***
[U6 orig] plan 109i-42-2b-3: 0x13305's moon check after the clock moved (the blue gate's moon state ds:2CC6..2CC9, only
when the hour differs from the cache ds:0369); returns the four moon bytes
@function u6_moon_update
@treturn int,int,int,int
@within clock
 */
static int nscript_u6_moon_update(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	{
		GameClock *clock = Game::get_game()->get_clock();
		// [U6 orig] the changed hour's 0x13943 0x39255: in the views 0x91 / 0x9E it ends with 0x132A6(1) (plan 109i-42 §31)
		if(b->moon_update(clock->get_day(), clock->get_hour()) && Weather::u6_party_view_shown())
			Game::get_game()->get_weather()->u6_wind_turn(1);
	}
	for(int i = 0; i < 4; i++)
		lua_pushinteger(L, b->moon[i]);
	return 4;
}

/***
[U6 orig] plan 113n: the end of a hit 0x2C2E5 - the actor's hit points printed on the party list
@function u6_panel_hit
@int actor_num
@within Actor
 */
static int nscript_u6_panel_hit(lua_State *L)
{
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		U6ObjListBridge::get()->panel_hit((int)luaL_checkinteger(L, 1));
	return 0;
}

/***
[U6 orig] plan 109i-42-2b-3: Gate Travel's 0x1887A(i) with the shadow list (combat off, the moonstone i or the centre,
the teleport 0x18668(1)); false when not done
@function u6_gate_travel
@int i moonstone 0..7
@treturn boolean
@within party
 */
/***
[U6 orig] plan 109i-42 §31: 0x13305's 0x13950 0x132A6(0) - the wind's chance to change (U6 has no wind timer)
@function u6_wind_turn
@within weather
 */
static int nscript_u6_wind_turn(lua_State *L)
{
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		Game::get_game()->get_weather()->u6_wind_turn(0);
	return 0;
}

static int nscript_u6_gate_travel(lua_State *L)
{
	lua_pushboolean(L, U6ObjListBridge::get()->gate_travel((int)luaL_checkinteger(L, 1)));
	return 1;
}

static int nscript_u6_obj_pool_free(lua_State *L)
{
	U6ObjListBridge *b = U6ObjListBridge::get();
	if(!b->active())
		return 0;
	lua_pushinteger(L, b->model().obj_free_n);
	return 1;
}

static int nscript_u6_cache_origin(lua_State *L)
{
	sint16 x, y, z;
	Game::get_game()->get_obj_manager()->u6_cache_origin(x, y, z);
	if(x < 0)
		return 0;
	lua_pushinteger(L, x); lua_pushinteger(L, y); lua_pushinteger(L, (uint16)z);
	return 3;
}

/***
Get the current location that the mapwindow is displaying. This is the top left corner
of the mapwindow.
@function mapwindow_get_location
@treturn MapCoord
@within mapwindow
 */
static int nscript_mapwindow_get_loc(lua_State *L)
{
  MapWindow *map_window = Game::get_game()->get_map_window();

  uint16 x = map_window->get_cur_x();
  uint16 y = map_window->get_cur_y();
  uint8 z;
  map_window->get_level(&z);

  lua_newtable(L);
  lua_pushstring(L, "x");
  lua_pushinteger(L, x);
  lua_settable(L, -3);

  lua_pushstring(L, "y");
  lua_pushinteger(L, y);
  lua_settable(L, -3);

  lua_pushstring(L, "z");
  lua_pushinteger(L, z);
  lua_settable(L, -3);

  return 1;
}

/***
Set the current location that the mapwindow is displaying. This is the top left corner
@function mapwindow_set_location
@int x
@int y
@int z
@within mapwindow
 */
static int nscript_mapwindow_set_loc(lua_State *L)
{
  MapWindow *map_window = Game::get_game()->get_map_window();

  uint16 x = (uint16) luaL_checkinteger(L, 1);
  uint16 y = (uint16) luaL_checkinteger(L, 2);
  uint8 z = (uint8) luaL_checkinteger(L, 3);

  map_window->moveMap(x, y, z);

  map_window->set_enable_blacking(false);

  return 0;
}

/***
Toggle mapwindow 'blacking'. Blacking hides tiles that are not visible to the player because they are obscured
by a wall.
@function mapwindow_set_enable_blacking
@bool enable_blacking
@within mapwindow
 */
static int nscript_mapwindow_set_enable_blacking(lua_State *L)
{
  MapWindow *map_window = Game::get_game()->get_map_window();

  bool enable_blacking = lua_toboolean(L, 1);

  map_window->set_enable_blacking(enable_blacking);

  return 0;
}

/***
Loads text from a given LZC file.
@function load_text_from_lzc
@string filename the lzc file to extract the text from
@int index offset in the lzc file to load the text from
@treturn string the extracted text
 */
static int nscript_load_text_from_lzc(lua_State *L)
{
   unsigned char *buf = NULL;
   std::string filename(lua_tostring(L, 1));
   U6Lib_n lib_n;

   std::string path;

   config_get_path(Game::get_game()->get_config(), filename, path);

   if(!lib_n.open(path, 4, NUVIE_GAME_MD))
   {
      return 0;
   }
   int idx = lua_tointeger(L, 2);
   if(idx >= lib_n.get_num_items())
   {
      return 0;
   }

   buf = lib_n.get_item(idx, NULL);
   if(!buf)
   {
      return 0;
   }

   int len = lib_n.get_item_size(idx);
   lib_n.close();

   if(len < 1 || buf[len-1] != 0)
   {
      free(buf);
      return 0;
   }

   if( len >= 2 && buf[len-2] == 0xff)
   {
      buf[len-2] = 0x0;
   }

   lua_pushstring(L, (const char *)buf);
   free(buf);

   return 1;
}

/***
Display string in scroll gump if in new style. Otherwise display on regular message scroll.
@function display_text_in_scroll_gump
@string text the text to display in the scroll
@within UI
 */
static int nscript_display_text_in_scroll_gump(lua_State *L)
{
   const char *text = lua_tostring(L, 1);
   if(text) {
      if (Game::get_game()->is_new_style())
         Game::get_game()->get_view_manager()->open_scroll_gump(text, strlen(text));
      else
         Game::get_game()->get_scroll()->message(text);
   }
   return 0;
}

/***
Lock the inventory view to a specific Actor.
@function lock_inventory_view
@tparam Actor actor
@within UI
 */
static int nscript_lock_inventory_view(lua_State *L)
{
   Actor *actor = nscript_get_actor_from_args(L, 1);
   Game::get_game()->get_view_manager()->get_inventory_view()->set_actor(actor, true);
   Game::get_game()->get_view_manager()->get_inventory_view()->lock_to_actor(true);
   Game::get_game()->get_view_manager()->set_inventory_mode();
   return 0;
}

/***
Unlock the inventory view
@function unlock_inventory_view
@within UI
 */
static int nscript_unlock_inventory_view(lua_State *L)
{
   Game::get_game()->get_view_manager()->get_inventory_view()->lock_to_actor(false);
   Game::get_game()->get_view_manager()->get_inventory_view()->set_party_member(0);
   Game::get_game()->get_view_manager()->set_inventory_mode();
   return 0;
}
