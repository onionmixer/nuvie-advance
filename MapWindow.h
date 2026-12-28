#ifndef __MapWindow_h__
#define __MapWindow_h__

/*
 *  MapWindow.h
 *  Nuvie
 *
 *  Created by Eric Fry on Fri Mar 21 2003.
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
#include <map>
#include <stdint.h>
#include "SDL.h"

#include "nuvieDefs.h"
#include "ObjManager.h"
#include "GUI_widget.h"
#include "Map.h"

class Configuration;
class TileManager;
class ActorManager;
class Actor;
class AnimManager;
class Map;
class MapCoord;
class Screen;
class CallBack;
class Game;

#define MAPWINDOW_THUMBNAIL_SIZE 52
#define MAPWINDOW_THUMBNAIL_SCALE 3

#define MAP_OVERLAY_DEFAULT 0 /* just below border */
#define MAP_OVERLAY_ONTOP   1 /* cover border */

#define MAPWINDOW_ROOFTILES_IMG_W 5
#define MAPWINDOW_ROOFTILES_IMG_H 204

typedef struct {
	Tile *t;
	uint16 x,y;
} TileInfo;

typedef struct {
	Tile *eye_tile;
	uint16 prev_x, prev_y;
	uint16 moves_left;
	CallBack *caller;
} WizardEye;

enum RoofDisplayType {ROOF_DISPLAY_OFF, ROOF_DISPLAY_NORMAL, ROOF_DISPLAY_FORCE_ON };
enum InterfaceType { INTERFACE_NORMAL, INTERFACE_FULLSCREEN, INTERFACE_IGNORE_BLOCK };
enum X_RayType { X_RAY_CHEAT_OFF = -1,  X_RAY_OFF = 0, X_RAY_ON = 1, X_RAY_CHEAT_ON = 2};
enum CanDropOrMoveMsg { MSG_NOT_POSSIBLE, MSG_SUCCESS, MSG_BLOCKED, MSG_OUT_OF_RANGE, MSG_NO_TILE};

class MapWindow: public GUI_Widget
{
 friend class AnimManager;
 friend class ConverseGumpWOU;
 Game *game;
 Configuration *config;
 int game_type;
 bool enable_doubleclick;
 bool walk_with_left_button;
 uint8 walk_button_mask;
 X_RayType x_ray_view;
 InterfaceType interface;

 bool custom_actor_tiles;

 Map *map;

 uint16 *tmp_map_buf; // tempory buffer for flood fill, hide rooms.
 uint16 tmp_map_width, tmp_map_height;
 std::vector<uint8> tmp_map_visited; // tile zero is valid terrain, not a flood-fill visitation marker
 SDL_Surface *overlay; // used for visual effects
 uint64_t overlay_generation; // successful acquisitions and explicit replacement/reacquisition
 uint8 overlay_level; // where the overlay surface is placed
 bool overlay_opaque; // draw every overlay pixel (index 255 too)
 int min_brightness;

 TileManager *tile_manager;
 ObjManager *obj_manager;
 ActorManager *actor_manager;
 AnimManager *anim_manager;

 sint16 cur_x, cur_y;
 uint16 cursor_x, cursor_y, map_center_xoff;
 sint16 mousecenter_x, mousecenter_y; // location mousecursor rotates around, relative to cur_x&cur_y
 uint16 last_boundary_fill_x, last_boundary_fill_y; // start of boundary-fill in previous blacking update
 Tile *cursor_tile;
 Tile *use_tile;

 bool show_cursor;
 struct U6Cell { std::vector<std::pair<int, Actor *> > actors; std::vector<int> walk; }; // plan 126 G21
 std::map<int, U6Cell> u6_cells;
 int u6_parts; // drawTile: 0 every part, 1 the thing's own cell, 2 the others of a double size tile
 int u6_dry_view[7]; // (the view u6_dry is of)
 std::vector<uint8> u6_dry; // plan 127: this frame's window pixels, 1 in a flight's square, 2 no rain (a flying tile, a foreground tile over it)
 uint16 u6_cursor_gone[16]; // [U6 orig] plan 126 3-B: the cursor's pixels under a flight's drawn rectangles (0x37CBD), until its end
 bool show_use_cursor;
 bool show_grid;

 unsigned char *thumbnail;
 bool new_thumbnail;

 uint16 win_width, win_height, border_width;
 uint16 cur_level;
 uint16 map_width;

 uint8 cur_x_add, cur_y_add; // pixel offset from cur_x,cur_y (set by shiftMapRelative)
 sint32 vel_x, vel_y; // velocity of automatic map movement (pixels per second)

 SDL_Rect clip_rect;

 Obj* selected_obj;
 Actor *look_actor;
 Obj* look_obj;
 void look_pick(uint16 x, uint16 y, uint8 z);
 bool look_obj_there(Obj *o, uint16 x, uint16 y, uint8 z);
 bool hackmove;
 bool walking;
 bool u6_walk_sample_new, u6_walk_new; // plan 47: the first sample of a walking press / its first step not yet tried
 bool look_on_left_click;
 bool u6_idle_press = false;
 bool u6_gesture = false; // plan 109 §513 4b-3q1: an idle left press on the map (nuvie's click / double click / drag) and its pixel
 sint16 u6_gesture_px = 0x58, u6_gesture_py = 0x58;
 bool looking; // used to stop look_on_left_click from triggering during mouseup from left button walking, failed drag, or input mode

 bool window_updated;
 bool freeze_blacking_location;
 bool enable_blacking;

 bool roof_mode;
 RoofDisplayType roof_display;

 SDL_Surface *roof_tiles;

 WizardEye wizard_eye_info;

 bool draw_brit_lens_anim;
 bool draw_garg_lens_anim;
// std::vector<TileInfo> m_ViewableObjTiles; // shouldn't need this for in_town checks
 std::vector<TileInfo> m_ViewableMapTiles;

 struct U6HitRainPoint { uint16 x, y; };
 struct U6HitRainFrame {
  bool sampled;
  std::vector<U6HitRainPoint> points;
  U6HitRainFrame() : sampled(false) {}
 };
 std::vector<U6HitRainFrame> u6_hit_rain_frames;
 bool u6_fade_on; uint16 u6_fade_x, u6_fade_y, u6_fade_tile; uint8 u6_fade_colour;   // §513 F-fade-a
 U6HitRainFrame u6_normal_rain;
 bool u6_normal_rain_owned=false;
 void random_rain_point(uint16 &x, uint16 &y);

 bool lighting_update_required;

 public:

 MapWindow(Configuration *cfg, Map *m);
 ~MapWindow();

 bool init(TileManager *tm, ObjManager *om, ActorManager *am);

 sint16 get_cur_x() { return cur_x; }
 sint16 get_cur_y() { return cur_y; }
 void u6_fade_overlay(bool on, uint16 x, uint16 y, uint16 tile, uint8 colour); // §513 F-fade-a: 0x37940's one frame
 void u6_effect_centre(uint16 &x, uint16 &y); // original selected centre, or the WizardEye viewport's centre
 // [U6 orig] plan 109i-32: the telescope (0x35127) moves ds:2C56/2C58 away from the selected actor for its view steps
 // [U6 orig] plan 109i-41a: the original centre ds:2C56/2C58 - on: an explicit value (the telescope's square after
 // "nowhere.", a walk's destination before the relocation, a vehicle's square); off: the selected actor's square, which
 // most of the original's writers store. Every change also sets the shadow model's ctr_x/ctr_y.
 void u6_centre_override(bool on, uint16 x = 0, uint16 y = 0);
 bool u6_centre_on = false;
 uint16 u6_centre_x = 0, u6_centre_y = 0;
 void u6_hit_display_begin();
 void u6_hit_display_end();
 void u6_hit_rain_screen(bool next_screen = false, int n = 1); // fresh per original screen, native redraws reuse that sample
 bool u6_rain_points(std::vector<std::pair<int,int> > &out) const; // plan 113l: the drawn frame's rain (320x200 pixels); false: not sampled yet
 int u6_cursor_drawn(int &cell_x, int &cell_y) const { cell_x = cursor_x; cell_y = cursor_y; return show_use_cursor ? 0x16C : show_cursor ? 0x16D : 0; } // plan 113l
 int u6_screen_n = 1; // plan 113s S3c-2c: 0x1297E's argument in the frame being drawn
 unsigned u6_screens = 0; // plan 129: how many u6_effect_screen has made
 bool u6_effect_screen(int n); // original 1297E screen boundary, including 2A48 consumption
 uint16 u6_clock_tile = 0xFFFF; void u6_clock_hands(uint16 x, uint16 y); // plan 116: 0x128E1
 std::vector<std::pair<int, int> > u6_hands_late;
 bool u6_latent_clock(uint16 &x, uint16 &y); // plan 109 §513 R2b-2b3b-1c: a frame-0 clock (tile basetile[0x9F] = 0x2BA) in the composed view
 void u6_effect_frame_begin(); // inactive compatibility starts a new native frame
 void u6_quake_snapshot(std::vector<unsigned char> &pixels, SDL_Rect &rect);
 void u6_quake_offset(const std::vector<unsigned char> &pixels, SDL_Rect rect, uint16 x, uint16 y);
 bool set_windowSize(uint16 width, uint16 height);
 bool u6_over_light(); // [U6 orig] plan 126 3-B: rain and cursor over the light (0x1297E)
 void u6_flight_over(int x, int y, int x1, int y1);
 void u6_flight_rect(int x, int y, int x1, int y1); // plan 127: one rectangle around all the tiles of a flight (ds:ECBC-ECC2)
 void u6_flight_dry(const unsigned char *data, int x, int y); // [U6 orig] plan 127: the pixels 0x37CBD / 0x37BBB draw over the rain
 bool plain_picture; // plan 139: the map is being drawn to be copied: without nuvie's own notices
 std::vector<uint8> u6_flight_seen, u6_flight_screen, u6_flight_back; // plan 128: the screen before a flight, as it is now, 0x1297E(0)'s buffer
 bool u6_flight_drawn = false;
 bool u6_flight_take(std::vector<uint8> &buf);
 void u6_flight_blit();
 bool u6_flight_ready() { std::vector<uint8> b; return game->is_orig_style() && u6_flight_take(b); }
 bool u6_flight_begin();
 bool u6_flight_buffer(std::vector<uint8> &buf, bool good);
 void u6_flight_show(const uint8 *buf, const int r[4]);
 // [U6 orig] plan 128: ds:0492 left at 1 with no read going on - 0x1297E(1) draws the cross at ds:0494 / 0493 (no cursor of nuvie's, nobody moves it):
 // a read ended by a press or a direction key (0x16A3A clears it for Enter, 0x16D31 for a digit), until the command's end or its next read;
 // a Cast whose spell was typed or chosen in the list (0x15FC3, 0x16F8A)
 bool u6_cross = false; int u6_cross_cx = 5, u6_cross_cy = 5;
 void u6_cursor_whole() { for(int i = 0; i < 16; i++) u6_cursor_gone[i] = 0; }
 void u6_capture_indices(SDL_Surface *s);
 void set_show_cursor(bool state);
 void set_show_use_cursor(bool state);
 void set_show_grid(bool state);
 bool is_grid_showing() { return show_grid; }
 void set_velocity(sint16 vx, sint16 vy) { vel_x = vx; vel_y = vy; }
 void set_overlay(SDL_Surface *surfpt);
 void set_overlay_level(int level = MAP_OVERLAY_DEFAULT) { overlay_level = level; }
 void set_overlay_opaque(bool val) { overlay_opaque = val; }
 void set_x_ray_view(X_RayType state, bool cheat_off = false);
 X_RayType get_x_ray_view() { return x_ray_view; }
 void set_freeze_blacking_location(bool state);
 void set_enable_blacking(bool state);
 void set_roof_mode(bool roofs);
 void set_roof_display_mode(enum RoofDisplayType mode) { roof_display = mode; }
 void set_walking(bool state);
 bool u6_held_pass = false; // PB-4b-5c-5b-7: the left press waiting for MouseHeld was a fresh 0x8F (the centre)
 bool u6_left_gesture(bool held_idle) { if(!held_idle) u6_gesture = false; return u6_gesture && !walking; }
 void u6_walk_start(); // a new walking press (plan 47)
 bool u6_walk_first() const { return walking && u6_walk_new; } // the press's first step not tried yet
 bool u6_walking() const { return walking; }
 int u6_walk_update(int mx, int my, sint8 delay_override = -1);
 void u6_wizard_eye_input(sint8 d);
 bool u6_wizard_eye_active() { return is_wizard_eye_mode(); } // plan 109i-42-1
 void u6_wizard_eye_finish() { wizard_eye_stop(); } // plan 109 §513 W4: the pending end (Game::update_once)
 void u6_eye_moved();
 bool u6_eye_pass(int what); // plan 123
 void u6_eye_go(sint8 d); // one move in direction d (0 N .. 7 NW)
 void u6_eye_feed_next(); // (test only)
 void u6_eye_feed_word(const std::string &w);
 std::vector<std::string> u6_eye_feed; // plan 109 §513 R2b-2b3b-1f (test only): keys fed to the eye one per shown frame (Game::update_once)
 bool u6_eye_shown; int u6_eye_steps, u6_eye_shown_step; // (a frame displayed since the last fed key / the pending end; test only: the eye's moves)
 bool u6_eye_end_pending; // [U6 orig] plan 109 §513 W4: the eye's end after the frame of its last move (24B64-24B8D)
 bool u6_eye_terrain_blocked();
 void set_walk_button_mask();
 bool will_walk_with_left_button() { return walk_with_left_button; }
 void set_walk_with_left_button(bool val) { walk_with_left_button = val; set_walk_button_mask(); }
 void set_looking(bool state) { looking = state; }
 int get_min_brightness() { return min_brightness; }
 void set_min_brightness(int brightness) { min_brightness = brightness; }

 void moveLevel(uint16 new_level);
 void moveMap(sint16 new_x, sint16 new_y, uint16 new_level, uint8 new_x_add = 0, uint8 new_y_add = 0);
 void moveMapRelative(sint16 rel_x, sint16 rel_y);
 void shiftMapRelative(sint16 rel_x, sint16 rel_y);
 void set_mousecenter(sint16 new_x, sint16 new_y) { mousecenter_x = new_x; mousecenter_y = new_y; }
 void reset_mousecenter() { mousecenter_x = win_width / 2; mousecenter_y = win_height / 2; }
 sint16 get_mousecenter_x() { return mousecenter_x; }
 sint16 get_mousecenter_y() { return mousecenter_y; }
 uint16 get_win_area() { return win_width*win_height; }
 void centerMapOnActor(Actor *actor);
 void centerMap(uint16 x, uint16 y, uint16 z);
 void centerCursor();
 void u6_cursor_cell(int &cx, int &cy); // the map cursor's cell as ds:0493 / 0494 (the view's centre 5, 5)

 void moveCursor(sint16 new_x, sint16 new_y);
 void moveCursorRelative(sint16 rel_x, sint16 rel_y);

 bool is_doubleclick_enabled() { return enable_doubleclick; }
 void set_enable_doubleclick(bool val) { enable_doubleclick = val; }
 void set_look_on_left_click(bool val) { look_on_left_click = val; }
 void set_use_left_clicks();
 bool will_look_on_left_click() { return look_on_left_click; }
 bool is_on_screen(uint16 x, uint16 y, uint8 z);
 bool tile_is_black(uint16 x, uint16 y, Obj *obj = NULL); // subtracts cur_x and cur_y
 const char *look(uint16 x, uint16 y, bool show_prefix = true);
 const char *lookAtCursor(bool show_prefix = true) { return(look(cursor_x, cursor_y, show_prefix)); }
 Obj *get_objAtCursor(bool for_use = false);
 Obj *get_objAtCoord(MapCoord coord, bool top_obj, bool include_ignored_objects, bool for_use = false);
 Actor *get_actorAtCursor();
 MapCoord get_cursorCoord();
 bool selftest_show_cursor() const { return show_cursor; } // plan 109i-42 §220a (test only)
 bool get_show_cursor() const { return show_cursor; }
 bool get_show_use_cursor() const { return show_use_cursor; }
 Obj *get_objAtMousePos(int x, int y);
 Actor *get_actorAtMousePos(int x, int y);
 void teleport_to_cursor();
 void select_target(int x, int y);
 void mouseToWorldCoords (int mx, int my, int &wx, int &wy);
 void get_movement_direction(uint16 mx, uint16 my, sint16 &rel_x, sint16 &rel_y, uint8 *mptr = NULL);

 TileManager *get_tile_manager() { return tile_manager; }
 AnimManager *get_anim_manager() { return anim_manager; }
 SDL_Rect *get_clip_rect()       { return &clip_rect; }
 SDL_Surface *get_overlay();
 SDL_Surface *peek_overlay() const { return overlay; } // no allocation or acquisition
 uint64_t get_overlay_generation() const { return overlay_generation; }

 void get_level(uint8 *level);
 void get_word_level(uint16 *level) const { *level = cur_level; }
 bool u6_center_word(uint16 x, uint16 y, uint16 z); // checked viewport entry; no state change on missing terrain
 struct WordViewBlack { std::vector<uint16> tiles; uint16 x=0, y=0; bool xray=false; };
 bool u6_selftest_word_view(uint16 z, std::vector<uint16> &tiles, uint16 &x, uint16 &y, uint16 &width, uint16 &height, WordViewBlack *black=NULL);
 void get_pos(uint16 *x, uint16 *y, uint8 *px = NULL, uint8 *py = NULL);
 void get_velocity(sint16 *vx, sint16 *vy) { *vx = vel_x; *vy = vel_y; }
 void get_windowSize(uint16 *width, uint16 *height);

 bool in_window(uint16 x, uint16 y, uint8 z);
 bool in_dungeon_level();
 bool in_town();
 // can put object at world location x,y?
 CanDropOrMoveMsg can_drop_or_move_obj(uint16 x, uint16 y, Actor *actor, Obj *obj);
 void display_can_drop_or_move_msg(CanDropOrMoveMsg msg, std::string msg_text = "");
 bool can_get_obj(Actor *actor, Obj *obj);
 bool blocked_by_wall(Actor *actor, Obj *obj);
 void display_move_text(Actor *target_actor, Obj *obj);
 MapCoord original_obj_loc;
 MapCoord u6_look_loc; // plan 128: the pressed square of a held left click (original_obj_loc may become the thing's own)

 void updateBlacking();
 void updateAmbience();
 void update();
 void Display(bool full_redraw);

 virtual GUI_status	MouseDown (int x, int y, int button);
 virtual GUI_status	MouseUp (int x, int y, int button);
 virtual GUI_status	MouseMotion (int x, int y, Uint8 state);
 GUI_status MouseDouble(int x, int y, int button);
 GUI_status MouseClick(int x, int y, int button);
 GUI_status Idle(void);
 GUI_status MouseLeave(Uint8 state);
 GUI_status MouseDelayed(int x, int y, int button);
 GUI_status MouseHeld(int x, int y, int button);
 GUI_status KeyDown(SDL_Keysym key);
 GUI_status MouseWheel(sint32 x, sint32 y);

 void drag_drop_success (int x, int y, int message, void *data);
 void drag_drop_failed (int x, int y, int message, void *data);

 bool drag_accept_drop(int x, int y, int message, void *data);
 void drag_perform_drop(int x, int y, int message, void *data);
 bool move_on_drop(Obj *obj);
 void set_interface();
 InterfaceType get_interface();
 bool is_interface_fullscreen_in_combat();

 void drag_draw(int x, int y, int message, void* data);

 void update_mouse_cursor(uint32 mx, uint32 my);
 sint16 mouse_pointer_at(uint32 mx, uint32 my); // the pointer update_mouse_cursor sets, -1: none (plan 40)

 unsigned char *make_thumbnail();
 void free_thumbnail();
 bool is_plain_picture() const { return plain_picture || !u6_flight_seen.empty(); }
 SDL_Surface *get_sdl_surface();
 SDL_Surface *get_sdl_surface(uint16 x, uint16 y, uint16 w, uint16 h);
 SDL_Surface *get_roof_tiles() { return roof_tiles; }

 std::vector<Obj *> m_ViewableObjects; //^^ dodgy public buffer

 void wizard_eye_start(MapCoord location, uint16 duration, CallBack *caller);

 bool using_map_tile_lighting;
 bool u6_model_light = false; // plan 117: the overlay is the model's light

protected:
 void create_thumbnail();

 void drawActors();
 void drawAnims(bool top_anims);
 void drawObjs();
 void drawObjSuperBlock(bool draw_lowertiles, bool toptile);
 void u6_cells_begin();
 void u6_draw_cells(bool toptile, int parts);
 inline void drawObj(Obj *obj, bool draw_lowertiles, bool toptile);
 inline void drawTile(Tile *tile, uint16 x, uint16 y, bool toptile, bool use_tile_data=false);
 inline void drawNewTile(Tile *tile, uint16 x, uint16 y, bool toptile);
 void drawBorder();
 inline void drawTopTile(Tile *tile, uint16 x, uint16 y, bool toptile);
 inline void drawActor(Actor *actor, int phase = -1);
 void drawRoofs();
 void drawGrid();
 void drawRain();
 void drawRainIfAny();
 void drawCursors(SDL_Rect &clip_rect);
 inline void drawLensAnim();

 void updateLighting();
 void generateTmpMap();
 void boundaryFill(const unsigned char *map_ptr, uint16 pitch, uint16 x, uint16 y);
 bool floorTilesVisible();
 bool boundaryLookThroughWindow(uint16 tile_num, uint16 x, uint16 y);

 void reshapeBoundary();
 inline bool tmpBufTileIsBlack(uint16 x, uint16 y);
 bool tmpBufTileIsBoundary(uint16 x, uint16 y);
 bool tmpBufTileIsWall(uint16 x, uint16 y, uint8 direction);

 void wizard_eye_stop();
 void wizard_eye_update(bool shown);
 void wizard_eye_end();
 bool is_wizard_eye_mode() { if(wizard_eye_info.moves_left != 0) return true; else return false; }

 void loadRoofTiles();

private:
 void createLightOverlay();

  void AddMapTileToVisibleList(uint16 tile_num, uint16 x, uint16 y);
  bool can_display_obj(uint16 x, uint16 y, Obj *obj);
};

#endif /* __MapWindow_h__ */
