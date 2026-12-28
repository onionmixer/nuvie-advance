/*
 *  MapWindow.cpp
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
#include <cassert>
#include <new>
#include <algorithm>
#include "nuvieDefs.h"

#include "Configuration.h"
#include "U6misc.h"
#include "U6LList.h"
#include "Actor.h"
#include "ActorManager.h"
#include "ViewManager.h"
#include "MapWindow.h"
#include "Cursor.h"
#include "Event.h"
#include "MsgScroll.h"
#include "MsgScrollNewUI.h"
#include "Effect.h" /* for initial fade-in */

#include "SoundManager.h"

#include "GUI.h"
#include "U6ObjListBridge.h"
#include "GameClock.h"
#include "GamePalette.h"
#include "Party.h"
#include "Weather.h"
#include "Script.h"
#include "U6objects.h"
#include "CommandBar.h"
#include "ActorView.h"
#include "InventoryView.h"
#include "Background.h"
#include "U6DrvBlock.h"
#include "Keys.h"

#define USE_BUTTON 1 /* FIXME: put this in a common location */
#define WALK_BUTTON 3
#define ACTION_BUTTON 3
#define DRAG_BUTTON 1

#define TMP_MAP_BORDER 3

#define WRAP_VIEWP(p,p1,s) ((p1-p) < 0 ? (p1-p) + s : p1-p)

// This should make the mouse-cursor hovering identical to that in U6.
static const uint8 movement_array[9 * 9] =
{
    9, 9, 2, 2, 2, 2, 2, 3, 3,
    9, 9, 9, 2, 2, 2, 3, 3, 3,
    8, 9, 9, 2, 2, 2, 3, 3, 4,
    8, 8, 8, 9, 2, 3, 4, 4, 4,
    8, 8, 8, 8, 1, 4, 4, 4, 4,
    8, 8, 8, 7, 6, 5, 4, 4, 4,
    8, 7, 7, 6, 6, 6, 5, 5, 4,
    7, 7, 7, 6, 6, 6, 5, 5, 5,
    7, 7, 6, 6, 6, 6, 6, 5, 5
};

static const Tile grid_tile = {
		0,
		false,
		false,
		false,
		false,
		false,
		true,
		false,
		false,
		0,
		//uint8 qty;
		//uint8 flags;

		0,
		0,
		0,

		{
				54,255,255,255,58,255,255,255,58,255,255,255,58,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				58,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				58,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				58,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
				255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255

		}
};

MapWindow::MapWindow(Configuration *cfg, Map *m): GUI_Widget(NULL, 0, 0, 0, 0)
{

 config = cfg;
 config->value("config/GameType",game_type);

 uint16 x_off = Game::get_game()->get_game_x_offset();
 uint16 y_off = Game::get_game()->get_game_y_offset();

 GUI_Widget::Init(NULL, x_off, y_off, 0, 0);

 map = m;

 screen = NULL;
 //surface = NULL;
 anim_manager = NULL;
 u6_fade_on = false; u6_fade_x = u6_fade_y = u6_fade_tile = 0; u6_fade_colour = 0;   // §513 F-fade-a

 cur_x = 0; mousecenter_x = 0;
 cur_y = 0; mousecenter_y = 0;
 cur_x_add = cur_y_add = 0;
 vel_x = vel_y = 0;
 last_boundary_fill_x = last_boundary_fill_y = 0;

 cursor_x = 0;
 cursor_y = 0;
 show_cursor = false;
 memset(u6_cursor_gone, 0, sizeof(u6_cursor_gone));
 memset(u6_dry_view, 0, sizeof(u6_dry_view));
 u6_parts = 0;
 show_use_cursor = false;
 show_grid = false;
 x_ray_view = X_RAY_OFF;
 freeze_blacking_location = false;
 enable_blacking = true;

 plain_picture = false;
 new_thumbnail = false;
 thumbnail = NULL;
 overlay = NULL;
 overlay_generation = 0;
 overlay_opaque = false;
 overlay_level = MAP_OVERLAY_DEFAULT;

 cur_level = 0;
 map_width = map->get_width(cur_level);

 tmp_map_buf = NULL;

 selected_obj = NULL;
 look_obj = NULL;
 look_actor = NULL;
 walking = false;
 u6_walk_sample_new = u6_walk_new = false;
 looking = false;
 config->value(config_get_game_key(config) + "/map_tile_lighting",using_map_tile_lighting, game_type == NUVIE_GAME_MD ? false : true);
 config->value("config/input/enable_doubleclick",enable_doubleclick,true);
 config->value("config/input/look_on_left_click",look_on_left_click,true);
 set_use_left_clicks();
 config->value("config/input/walk_with_left_button", walk_with_left_button, true);
 set_walk_button_mask();
 config->value("config/cheats/min_brightness", min_brightness, 0);
 original_obj_loc = MapCoord(0,0,0);

 roof_mode = Game::get_game()->is_roof_mode();
 roof_tiles = NULL;

 draw_brit_lens_anim = false;
 draw_garg_lens_anim = false;

 window_updated = true;
 roof_display = ROOF_DISPLAY_NORMAL;

 lighting_update_required = true;

 set_interface();
}

MapWindow::~MapWindow()
{
 set_overlay(NULL); // free
 free(tmp_map_buf);
 delete anim_manager;
 if(roof_tiles)
 {
	 SDL_FreeSurface(roof_tiles);
 }
}

bool MapWindow::init(TileManager *tm, ObjManager *om, ActorManager *am)
{
// int game_type; Why is this local, and retrieved again here? --SB-X

 game = Game::get_game();

 tile_manager = tm;
 obj_manager = om;
 actor_manager = am;
 uint16 map_w = 11, map_h = 11;
 border_width = game->get_background()->get_border_width();
 if(!game->is_orig_style())
 {
	 uint16 game_width = game->get_game_width();
	 uint16 game_height = game->get_game_height();

	 if(game->is_original_plus_cutoff_map()) {
		 map_center_xoff = 0;
		 game_width -= border_width; // don't go over border
	 } else if(game->is_original_plus_full_map()) {
		 map_center_xoff = (border_width/16)%16;
	 } else { // new style
		 map_center_xoff = 0;
	 }
	 map_w = game_width/16;
	 map_h = game_height/16;
	 if(game_width%16 != 0 || map_w%2 == 0) { // not just the right size
		 map_w += 1;
		 if(map_w%2 == 0) // need odd number of tiles to center properly
			 map_w += 1;
	 }
	 if(game_height%16 != 0 || map_h%2 == 0) { // not just the right size
		 map_h += 1;
		 if(map_h%2 == 0) // need odd number of tiles to center properly
			 map_h += 1;
	 }
	 offset_x -= (map_w*16 - game_width)/2;
	 offset_y -= (map_h*16 - game_height)/2;
 }
 else
	 map_center_xoff = 0;
 anim_manager = new AnimManager(offset_x, offset_y);

 cursor_tile = tile_manager->get_cursor_tile();
 use_tile = tile_manager->get_use_tile();

 area.x = offset_x;
 area.y = offset_y;

 set_windowSize(map_w,map_h);

 // hide the window until game is fully loaded and does fade-in
 get_overlay(); // this allocates `overlay`
 overlay_level = MAP_OVERLAY_ONTOP;
 assert(SDL_FillRect(overlay, NULL, game->get_palette()->get_bg_color()) == 0);

 wizard_eye_info.eye_tile = tile_manager->get_tile(TILE_U6_WIZARD_EYE);
 wizard_eye_info.moves_left = 0;
 wizard_eye_info.caller = NULL;
 u6_eye_end_pending = false;
 u6_eye_shown = false; u6_eye_steps = 0; u6_eye_shown_step = -1; // (plan 109 §513 R2b-2b3b-1f, test only)

 if(roof_mode)
	 loadRoofTiles();

 return true;
}

void MapWindow::set_use_left_clicks()
{
	if(enable_doubleclick || look_on_left_click)
		set_accept_mouseclick(true, USE_BUTTON); // allow left clicks
	else
		set_accept_mouseclick(false, USE_BUTTON); // disallow left clicks
}

bool MapWindow::set_windowSize(uint16 width, uint16 height)
{
 win_width = width;
 win_height = height;
 area.w = win_width * 16;
 area.h = win_height * 16;

 // We make the temp map +1 bigger on the top and left edges
 // and +2 bigger on the bottom and right edges

 // The +1 is for the boundary fill function

 // The additional +1 on the right/bottom edges is needed
 // to hide objects on boundarys when wall is in darkness

 tmp_map_width = win_width + (TMP_MAP_BORDER * 2);// + 1;
 tmp_map_height = win_height + (TMP_MAP_BORDER * 2);// + 1;

 tmp_map_buf = (uint16 *)nuvie_realloc(tmp_map_buf, tmp_map_width * tmp_map_height * sizeof(uint16));
 if(tmp_map_buf == NULL)
   return false;

// if(surface != NULL)
//   delete surface;
// surface = new Surface;

// if(surface->init(win_width*16,win_height*16) == false)
//   return false;
if(game->is_orig_style())
{
 clip_rect.x = area.x+8;
 clip_rect.w = (win_width - 1) * 16;
 clip_rect.h = (win_height - 1) * 16;

 if(game_type == NUVIE_GAME_U6)
   clip_rect.y = area.y+8;
 else
   {
    clip_rect.y = area.y+16;
    clip_rect.h -= 16;
   }
}
else
{
	 clip_rect.x = game->get_game_x_offset();
	 clip_rect.y = game->get_game_y_offset();
	if(game->is_original_plus_cutoff_map())
		 clip_rect.w = game->get_game_width() - border_width - 1;
	else
		 clip_rect.w = game->get_game_width();
	 clip_rect.h = game->get_game_height();
}
 anim_manager->set_area(clip_rect);

 reset_mousecenter();

 updateBlacking();

 return true;
}

void MapWindow::set_walk_button_mask()
{
	if(walk_with_left_button)
		walk_button_mask = (SDL_BUTTON(USE_BUTTON) | SDL_BUTTON(WALK_BUTTON));
	else
		walk_button_mask = SDL_BUTTON(WALK_BUTTON);
}

void MapWindow::set_show_cursor(bool state)
{
 ActorView *actor_view = game->get_view_manager()->get_actor_view();
 InventoryView *inventory_view = game->get_view_manager()->get_inventory_view();
 if(actor_view)
	actor_view->set_show_cursor(false);
 if(inventory_view)
	inventory_view->set_show_cursor(false);

 show_cursor = state;
 u6_cursor_whole();
}

void MapWindow::set_show_use_cursor(bool state)
{
 ActorView *actor_view = game->get_view_manager()->get_actor_view();
 InventoryView *inventory_view = game->get_view_manager()->get_inventory_view();
 if(actor_view)
	actor_view->set_show_cursor(false);
 if(inventory_view)
	inventory_view->set_show_cursor(false);
 show_use_cursor = state;
}

void MapWindow::set_show_grid(bool state)
{
	show_grid = state;
}

/**
 * cheat_off is needed to turn the X-ray cheat off (set to X_RAY_OFF)
 * Convoluted logic is so we don't slow down boundaryFill with an extra check
 */
void MapWindow::set_x_ray_view(X_RayType state, bool cheat_off)
{
    if(x_ray_view == X_RAY_CHEAT_ON)
    {
        if(state == X_RAY_ON) // X_RAY_CHEAT_ON takes precedence to preserve X-ray cheat
            return;
        else if(state == X_RAY_OFF)
        {
            if(!cheat_off) // not turning X-ray cheat off
            {
                if(game->are_cheats_enabled()) // don't turn off when cheats are enabled
                    return;
                else  // need to preserve X-ray cheat setting when cheats are off
                    state = X_RAY_CHEAT_OFF;
            }
        }
    }
    else if(x_ray_view == X_RAY_CHEAT_OFF)
    {
        if(state == X_RAY_OFF) // X_RAY_CHEAT_OFF takes precedence to preserve X-ray cheat
            return;
        else if(state == X_RAY_ON) // need to preserve X-ray cheat setting when cheats are off
            state = X_RAY_CHEAT_ON;
    }
    x_ray_view = state;
    updateBlacking();
}

void MapWindow::set_freeze_blacking_location(bool state)
{
    freeze_blacking_location = state;
}

void MapWindow::set_enable_blacking(bool state)
{
	enable_blacking = state;
	updateBlacking();
}

void MapWindow::u6_walk_start()
{
	u6_walk_sample_new = u6_walk_new = true;
	game->get_event()->u6_b64f_80 = game->get_event()->u6_press_80; // [U6 orig] 0x16438: B64F, 0x80 if the fresh press was one (PB-4b-5c-5b-2a)
}

/* One mouse walking sample (plan 47): Event::u6_walk_sample with this press's new-press state. */
int MapWindow::u6_walk_update(int mx, int my, sint8 delay_override)
{
	int r = game->get_event()->u6_walk_sample((uint32)mx, (uint32)my, u6_walk_sample_new, u6_walk_new, delay_override);
	u6_walk_sample_new = false;
	return r;
}

/* [U6 orig] Wizard Eye 0x24A61: a direction input sets ds:B6D9 (map press 0x15E27, keys 0x164F1-0x16552), and
 * ds:17AE is cleared before every input read (0x24B15), so it is clear when the eye ends (plan 47). */
void MapWindow::u6_wizard_eye_input(sint8 d)
{
	if(game_type != NUVIE_GAME_U6 || !game->is_orig_style())
		return;
	if(d >= 0)
		game->get_event()->u6_b6d9 = d;
	game->get_player()->set_u6_walk_blocked(false);
}

void MapWindow::set_walking(bool state)
{
	if(state && game->get_view_manager()->gumps_are_active()) //we don't allow walking while gumps are active.
		return;

	walking = state;
}

void MapWindow::moveLevel(uint16 new_level)
{
 cur_level = new_level;

 updateBlacking();
}

void MapWindow::moveMap(sint16 new_x, sint16 new_y, uint16 new_level, uint8 new_x_add, uint8 new_y_add)
{

  map_width = map->get_width(new_level);

 if(new_x < 0)
 {
   new_x = map_width + new_x;
 }
 else
 {
   new_x %= map_width;
 }

 //printf("cur_x = %d\n",new_x);
 cur_x = new_x;
 cur_y = new_y;
 cur_level = new_level;
 cur_x_add = new_x_add;
 cur_y_add = new_y_add;
 updateBlacking();

}

void MapWindow::moveMapRelative(sint16 rel_x, sint16 rel_y)
{
 moveMap(cur_x + rel_x, cur_y + rel_y, cur_level);
}

/* Move map by relative pixel amount.
 */
void MapWindow::shiftMapRelative(sint16 rel_x, sint16 rel_y)
{
    uint8 tile_pitch = 16;
    uint32 total_px = (cur_x * tile_pitch) + cur_x_add,
           total_py = (cur_y * tile_pitch) + cur_y_add;
    total_px += rel_x;
    total_py += rel_y;
    moveMap(total_px / tile_pitch, total_py / tile_pitch, cur_level,
            total_px % tile_pitch, total_py % tile_pitch);
}

/* Center MapWindow on a location.
 */
void MapWindow::centerMap(uint16 x, uint16 y, uint16 z)
{
     moveMap(x - ((win_width - 1 - map_center_xoff) / 2) , y - ((win_height - 1) / 2), z);
}

bool MapWindow::u6_center_word(uint16 x, uint16 y, uint16 z)
{
    // [U6 orig] plan 109i-42 §98: keep the whole 2C5A word, independently of the actor's packed layer.
    if(game_type != NUVIE_GAME_U6 || !map->u6_word_map(z)) return false;
    centerMap(x,y,z);
    return true;
}

bool MapWindow::u6_selftest_word_view(uint16 z, std::vector<uint16> &tiles, uint16 &x, uint16 &y, uint16 &width, uint16 &height, WordViewBlack *black_out)
{
    if(!getenv("U6_SELFTEST")) return false;
    sint16 ox=cur_x, oy=cur_y; uint16 oz=cur_level;
    uint16 boundary_x=last_boundary_fill_x, boundary_y=last_boundary_fill_y;
    uint8 px=cur_x_add, py=cur_y_add; bool black=enable_blacking;
    uint16 cx,cy; u6_effect_centre(cx,cy);
    enable_blacking=true;
    if(!u6_center_word(cx,cy,z)) { enable_blacking=black; return false; }
    Display(true); // original blacking/boundary-fill and draw path first
    if(black_out)
    {
        black_out->tiles.assign(tmp_map_buf,tmp_map_buf+tmp_map_width*tmp_map_height);
        black_out->x=last_boundary_fill_x; black_out->y=last_boundary_fill_y; black_out->xray=x_ray_view>X_RAY_OFF;
    }
    enable_blacking=false;
    generateTmpMap(); Display(true);
    x=(cur_x-TMP_MAP_BORDER)&(map_width-1); y=(cur_y-TMP_MAP_BORDER)&(map_width-1);
    width=tmp_map_width; height=tmp_map_height;
    tiles.assign(tmp_map_buf,tmp_map_buf+width*height);
    enable_blacking=black;
    last_boundary_fill_x=boundary_x; last_boundary_fill_y=boundary_y;
    moveMap(ox,oy,oz,px,py); Display(true);
    return true;
}

void MapWindow::centerMapOnActor(Actor *actor)
{
 uint16 x;
 uint16 y;
 uint8 z;

 actor->get_location(&x,&y,&z);

 centerMap(x, y, z);

 return;
}

void MapWindow::centerCursor()
{

 cursor_x = (win_width - 1 - map_center_xoff) / 2;
 cursor_y = (win_height - 1) / 2;

 return;
}

void MapWindow::u6_cursor_cell(int &cx, int &cy)
{
 cx = 5 + (int)cursor_x - (win_width - 1 - map_center_xoff) / 2;
 cy = 5 + (int)cursor_y - (win_height - 1) / 2;
}

void MapWindow::moveCursor(sint16 new_x, sint16 new_y)
{
 if(new_x < 0 || new_x >= win_width)
   return;

 if(new_y < 0 || new_y >= win_height)
   return;

 cursor_x = new_x;
 cursor_y = new_y;

 return;
}

void MapWindow::moveCursorRelative(sint16 rel_x, sint16 rel_y)
{
 moveCursor(cursor_x + rel_x, cursor_y + rel_y);
}

bool MapWindow::is_on_screen(uint16 x, uint16 y, uint8 z)
{
	if(z == cur_level && WRAP_VIEWP(cur_x,x,map_width) < win_width && y >= cur_y && y < cur_y + win_height) {
		if(tile_is_black(x, y) == false)
		{
			return true;
		}
	}

	return false;
}

/**
 * Can we display an object at this location on the tmp map buffer.
 *
 * @param x coord on the tmp buf
 * @param y coord on the tmp buf
 * @param obj object to display
 * @return
 */
bool MapWindow::can_display_obj(uint16 x, uint16 y, Obj *obj)
{
  uint16 tile_num = tmp_map_buf[y*tmp_map_width+x];
  if(tile_num == 0) //don't draw object if area is in darkness.
    return false;
  else
  {
    if(x >= tmp_map_width - 1 || y >= tmp_map_height - 1)
      return false;

    // We don't show objects on walls if the area to the right or bottom of the wall is in darkness
    if(tmp_map_buf[y*tmp_map_width+(x+1)] == 0 || tmp_map_buf[(y+1)*tmp_map_width+x] == 0)
    {
      Tile *tile = tile_manager->get_tile(tile_num);
      if(((tile->flags1 & TILEFLAG_WALL) || (game_type == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_BARS)))
        return false;
    }
  }

  return true;
}

bool MapWindow::tile_is_black(uint16 x, uint16 y, Obj *obj)
{
 if(game->using_hackmove())
    return false;
 if(!MapCoord(x,y,cur_level).is_visible()) // tmpBufTileIsBlack will crash if called (doesn't happen in gdb)
    return true;
 uint16 wrapped_x = WRAP_VIEWP(cur_x,x,map_width);
 if(tmpBufTileIsBlack(wrapped_x + TMP_MAP_BORDER,y - cur_y + TMP_MAP_BORDER))
    return true;
 else if(obj)
 {
    Tile *tile = tile_manager->get_original_tile(obj_manager->get_obj_tile_num(obj->obj_n)+obj->frame_n);
    if(!tile || (tmpBufTileIsBlack(wrapped_x + TMP_MAP_BORDER + 1, y - cur_y + TMP_MAP_BORDER)  && !(tile->flags1 & TILEFLAG_WALL))
       || (tmpBufTileIsBlack(wrapped_x + TMP_MAP_BORDER, y - cur_y + TMP_MAP_BORDER + 1) && !(tile->flags1 & TILEFLAG_WALL)))
        return true;
 }

 return false;
}

const char *MapWindow::look(uint16 x, uint16 y, bool show_prefix)
{
 Actor *actor;

 if(tmp_map_buf[(y+TMP_MAP_BORDER) * tmp_map_width + (x+TMP_MAP_BORDER)] == 0) //black area
   return "darkness."; // nothing to see here. ;)

 uint16 wrapped_x = WRAPPED_COORD(cur_x + x,cur_level);
 actor = actor_manager->get_actor(wrapped_x, cur_y + y, cur_level);
 if(actor != NULL && actor->is_visible())
   return actor_manager->look_actor(actor, show_prefix);

 return map->look(wrapped_x, cur_y + y, cur_level);
}


Obj *MapWindow::get_objAtCursor(bool for_use /* = false */)
{
    MapCoord coord = get_cursorCoord();
    return get_objAtCoord(coord, OBJ_SEARCH_TOP, OBJ_EXCLUDE_IGNORED, for_use);
}

Obj *MapWindow::get_objAtCoord(MapCoord coord, bool top_obj, bool include_ignored_objects, bool for_use /* = false */)
{
    if (game_type == NUVIE_GAME_U6 ? game->get_event()->u6_pick_is_black(coord.x, coord.y, NULL) : tile_is_black(coord.x, coord.y)) // (plan 129)
        return NULL; // nothing to see here. ;)

    Obj *obj = obj_manager->get_obj(coord.x, coord.y, coord.z, top_obj, include_ignored_objects);
    // Savage Empire Create Object from Tile
    if (for_use && game_type == NUVIE_GAME_SE && obj == NULL)
    {
        Script *script = game->get_script();
        uint16 map_win_x = WRAP_VIEWP(cur_x, coord.x, map_width);
        uint16 map_win_y = coord.y - cur_y;
        // Check that x,y is in tmp_map_buf
        if (is_on_screen(coord.x, coord.y, coord.z)) {
            uint16 tile_n = tmp_map_buf[(map_win_y+TMP_MAP_BORDER) * tmp_map_width + (map_win_x+TMP_MAP_BORDER)];
            uint16 obj_n = script->call_get_tile_to_object_mapping(tile_n);
            if (obj_n != 0) {
                obj = obj_manager->get_tile_obj(obj_n);
                obj->x = coord.x;
                obj->y = coord.y;
                obj->z = coord.z;
            }
        }
    }
    return obj;
}

Actor *MapWindow::get_actorAtCursor()
{
 //Actor *actor;

 const MapCoord c = get_cursorCoord(); // [U6 orig] plan 129: the original's own view decides (0x15747), also for a man inside a wall (Sherry): u6_pick_is_black
 if(game_type == NUVIE_GAME_U6 ? game->get_event()->u6_pick_is_black(c.x, c.y, NULL)
    : tmp_map_buf[(cursor_y+TMP_MAP_BORDER) * tmp_map_width + (cursor_x+TMP_MAP_BORDER)] == 0) //black area
   return NULL; // nothing to see here. ;)

 return actor_manager->get_actor(WRAPPED_COORD(cur_x + cursor_x,cur_level), cur_y + cursor_y, cur_level);
}

MapCoord MapWindow::get_cursorCoord()
{
 return( MapCoord( WRAPPED_COORD(cur_x+cursor_x,cur_level), cur_y+cursor_y, cur_level) );
}

void MapWindow::get_level(uint8 *level)
{
 *level = cur_level;
}

void MapWindow::get_pos(uint16 *x, uint16 *y, uint8 *px, uint8 *py)
{
 *x = cur_x;
 *y = cur_y;
 if(px)
   *px = cur_x_add;
 if(py)
   *py = cur_y_add;
}

void MapWindow::u6_effect_centre(uint16 &x, uint16 &y)
{
    // [U6 orig] plan 109i-41a: Wizard Eye writes the centre while it runs and puts the old one back at its end (0x24AAA,
    // 0x24B31, 0x24B9E - also after ESC): its viewport's centre first, the stored value is untouched meanwhile
    if(is_wizard_eye_mode())
    {
        int ex = cur_x + win_width / 2;
        if(game->is_original_plus_full_map()) ex -= (map_center_xoff + 1) / 2;
        x = WRAPPED_COORD(ex, cur_level);
        y = WRAPPED_COORD(cur_y + win_height / 2, cur_level);
        return;
    }
    if(u6_centre_on)
        { x = u6_centre_x; y = u6_centre_y; return; }
    Actor *p = game->get_player()->get_actor();
    x = p->get_x(); y = p->get_y();
}

void MapWindow::u6_centre_override(bool on, uint16 x, uint16 y)
{
    u6_centre_on = on; u6_centre_x = x; u6_centre_y = y;
    U6ObjListBridge::get()->sync_centre();
}

void MapWindow::get_windowSize(uint16 *width, uint16 *height)
{
	*width = win_width;
	*height = win_height;
}

/* Returns true if the location at the coordinates is visible on the map window.
 */
bool MapWindow::in_window(uint16 x, uint16 y, uint8 z)
{
    return( (z == cur_level && WRAP_VIEWP(cur_x, x, map_width) < win_width
             && y >= cur_y && y <= (cur_y + win_height)) );
}


/* Update player position if walking to mouse cursor. Update map position.
 */
void MapWindow::update()
{
    GameClock *clock = game->get_clock();
    Event *event = game->get_event();
    static bool game_started = false; // set to true on the first update()
    static uint32 last_update_time = clock->get_ticks();
    uint32 update_time = clock->get_ticks();

    // do fade-in on the first update (game has loaded now)
    if(game_started == false)
    {
//        new FadeEffect(FADE_PIXELATED_ONTOP, FADE_IN, 0x31);
        new GameFadeInEffect(game->get_palette()->get_bg_color());
        game_started = true;
    }

    anim_manager->update(); // update animations

    if(vel_x || vel_y) // this slides the map
    {
        if((update_time - last_update_time) >= 100) // only move every 10th sec
        {
            sint32 sx = vel_x / 10, sy = vel_y / 10;
            if(vel_x && !sx) // move even if vel_x/vel_y was < 10
                sx = (vel_x < 0) ? -1 : 1;
            if(vel_y && !sy)
                sy = (vel_y < 0) ? -1 : 1;

            shiftMapRelative(sx, sy);
            last_update_time = update_time;
        }
    }

    const bool u6_button = event->u6_held_override >= 0 ? event->u6_held_override != 0 // (test only)
                                                        : (SDL_GetMouseState(NULL, NULL) & walk_button_mask) != 0;
    if(is_wizard_eye_mode() && event->u6_cursor_active()) // [U6 orig] plan 109 §513 PB-4b-5c-5b-16
    {
        walking = false;
        const sint8 d = (u6_eye_end_pending || game->user_paused()) ? -1 : event->u6_eye_poll();
        if(d >= 0)
            u6_eye_go(d);
    }
    if(!walking && event->u6_walk_resume() && u6_button) // [U6 orig] plan 109 §513 PB-4b-5c-5b-2b
    {
        set_walking(true);
        u6_walk_sample_new = u6_walk_new = false; // (04BC 0)
    }

    if(walking)
    {

        if(u6_button)
        {
        	if(game->user_paused())
        		return;

            int mx, my; // bit-AND buttons with mouse state to test
            screen->get_mouse_location(&mx, &my);

        	if(is_wizard_eye_mode() && u6_eye_end_pending)
        		; // [U6 orig] plan 109 §513 W4: no move after the end test
        	else if(is_wizard_eye_mode())
        	{
//        		int wx, wy;
//        		mouseToWorldCoords(mx, my, wx, wy);
        		sint16 rx, ry;
        		uint8 mptr = 1;
        	    get_movement_direction((uint16)mx, (uint16)my, rx, ry, &mptr);
        	    if(game_type == NUVIE_GAME_U6 && game->is_orig_style())
        	        u6_wizard_eye_input((sint8)mptr - 2);
        	    moveMapRelative((rx == 0) ? 0 : rx < 0 ? -1 : 1,
        	                         (ry == 0) ? 0 : ry < 0 ? -1 : 1);
        	    u6_eye_moved();
        	}
        	else if(game_type == NUVIE_GAME_U6 && game->is_orig_style())
        		u6_walk_update(mx, my); // [U6 orig] the map press samples of 0x15DC6 (plan 47)
        	else
        	{
        		//DEBUG(0, LEVEL_DEBUGGING, "MOUSE WALKING...\n");
        		event->walk_to_mouse_cursor((uint32)mx,
        									(uint32)my);
        	}
        }
        else
            walking = false;
    }
#ifdef HAVE_JOYSTICK_SUPPORT // repeat axis or hat when walking or wizard_eye_mode
	KeyBinder *keybinder = game->get_keybinder();
	if(keybinder->get_joystick() && keybinder->is_joy_repeat_enabled() && (event->get_mode() == MOVE_MODE || event->u6_idle_party() || is_wizard_eye_mode())
	   && keybinder->get_next_joy_repeat_time() < clock->get_ticks())
// !game->user_paused(), !game->get_view_manager()->gumps_are_active() - I don't think these are needed but may need them later
	{
		SDL_Keycode key;
		if(keybinder->is_hat_repeating())
			key = keybinder->get_key_from_joy_hat_button(SDL_JoystickGetHat(keybinder->get_joystick(), 0));
		else
			key = keybinder->get_key_from_joy_walk_axes();
		if(key != SDLK_UNKNOWN)
		{
			SDL_Event sdl_event;
			sdl_event.type = SDL_KEYDOWN;
			sdl_event.key.keysym.sym = key;
			sdl_event.key.keysym.mod = KMOD_NONE;
			sdl_event.key.repeat = 1; // plan 126: (the stick held: paced)
			if(GUI::get_gui()->HandleEvent(&sdl_event) == GUI_PASS)
				event->handleEvent(&sdl_event);
		}
	}
#endif
}

// moved from updateBlacking() so you don't have to update all blacking (SB-X)
void MapWindow::updateAmbience()
{
  lighting_update_required = true;
}

// moved from updateBlacking() so you don't have to update all blacking (SB-X)
void MapWindow::createLightOverlay()
{
     //Dusk starts at 19:00
     //It's completely dark by 20:00
     //Dawn starts at 5:00
     //It's completely bright by 6:00
     //Dusk and dawn operate by changing the ambient light, not by changing the radius of the avatar's light globe

    if(!screen)
        return;
    bool dawn_or_dusk = false;
    uint8 cur_min_brightness;
    if(game->are_cheats_enabled())
        cur_min_brightness = min_brightness;
    else
        cur_min_brightness = 0;

     GameClock *clock = game->get_clock();
	 Weather *weather = game->get_weather();
	
     int h = clock->get_hour();
	 int a;
     if(x_ray_view >= X_RAY_ON)
         a = 255;
     else if(in_dungeon_level())
	     a = cur_min_brightness;
     else if( weather->is_eclipse() ) //solar eclipse
         a = cur_min_brightness;
     else if( h == 19 ) //Dusk -- Smooth transition between 255 and min_brightness during first 59 minutes
     {
         if(screen->get_lighting_style() == LIGHTING_STYLE_SMOOTH)
         {
             dawn_or_dusk = true;
             a = 255 - (uint8)( ( 255.0f - cur_min_brightness ) * (float)clock->get_minute() / 59.0f );
         }
         else
         {
             a = 20*(6 - clock->get_minute()/10);
             if(a < cur_min_brightness)
                 a = cur_min_brightness;
         }
     }
     else if( h == 5 ) //Dawn -- Smooth transition between min_brightness and 255 during first 59 minutes
     {
         if(screen->get_lighting_style() == LIGHTING_STYLE_SMOOTH)
         {
             dawn_or_dusk = true;
             a = cur_min_brightness + ( 255.0f - cur_min_brightness ) * (float)clock->get_minute() / 59.0f;
         }
         else
         {
             a = 20*(1 +  clock->get_minute()/10);
             if(a < cur_min_brightness)
                 a = cur_min_brightness;
         }
     }
     else if( h > 5 && h < 19 ) //Day
         a = 255;
     else //Night
         a = cur_min_brightness;
 
     if(a > 255)
         a = 255;
     bool party_light_source;
         // smooth seems to need an enormous range in order to have smooth transitions
     if(a < (screen->get_lighting_style() == LIGHTING_STYLE_SMOOTH ? 248 : 81) &&
        (game->get_party()->has_light_source() || clock->get_timer(GAMECLOCK_TIMER_U6_LIGHT) != 0)) //FIXME U6 specific
     {
         party_light_source = true;
         if(screen->get_lighting_style() == LIGHTING_STYLE_SMOOTH)
         {
            if(!dawn_or_dusk) // preserve a when dusk or dawn so we have the correct opacity
                a = cur_min_brightness;
         }
         else
             a = 80;
     }
     else
         party_light_source = false;
	 screen->set_ambient( a );

     //Clear the opacity map
     screen->clearalphamap8( 0, 0, win_width, win_height, screen->get_ambient(), party_light_source );

     updateLighting();

     // [U6 orig] plan 117: 0x18F86's light - each source floods from its square, stopped by walls, if the sight reaches it; the strongest
     // of a square's sources counts; a carried torch is the level of the Avatar's light alone. nuvie's globes add up and pass walls
     uint8 light[121]; uint16 cx, cy;
     u6_model_light = false;
     if(game_type == NUVIE_GAME_U6 && a < 255 && cur_min_brightness == 0 && using_map_tile_lighting && game->is_orig_style()
        && screen->get_lighting_style() == LIGHTING_STYLE_ORIGINAL && win_width == 11 && win_height == 11
        && (enable_blacking || U6ObjListBridge::get()->view_is_special())) // (not in the roof editor, which shows every square)
     {
         u6_effect_centre(cx, cy);
         if(WRAPPED_COORD(cur_x + 5, cur_level) == cx && WRAPPED_COORD(cur_y + 5, cur_level) == cy
            && U6ObjListBridge::get()->active() && U6ObjListBridge::get()->model().level == cur_level && U6ObjListBridge::get()->view_light_now(light))
         {
             u6_model_light = true;
             for(int i = 0; i < 121; i++)
                 screen->u6_set_light(i % 11, i / 11, light[i]);
         }
     }

     lighting_update_required = false;
}

void MapWindow::updateLighting()
{
  uint16 x, y;
  if(using_map_tile_lighting)
  {
    uint16 *ptr = tmp_map_buf;
    for(y=0;y<tmp_map_height;y++)
    {
      for(x=0;x<tmp_map_width;x++)
      {
        if(tmp_map_buf[x+y*tmp_map_width] != 0)
        {
          Tile *tile = tile_manager->get_tile(*ptr);
          if(GET_TILE_LIGHT_LEVEL(tile) > 0)
            screen->drawalphamap8globe(x-TMP_MAP_BORDER, y-TMP_MAP_BORDER, GET_TILE_LIGHT_LEVEL(tile));

          U6LList *obj_list =obj_manager->get_obj_list(cur_x-TMP_MAP_BORDER + x,cur_y - TMP_MAP_BORDER + y,cur_level); //FIXME wrapped coords.
          if(obj_list)
          {
            for(U6Link *link=obj_list->start();link != NULL;link=link->next)
            {
              Obj *obj = (Obj *)link->data;
              if(U6ObjListBridge::get()->f4a_hidden(obj))   // [U6 orig] plan 109 F4a-1e: 18F86's walk lights no cut record it misses
                continue;
              tile = tile_manager->get_tile(obj_manager->get_obj_tile_num(obj)+obj->frame_n); //FIXME do we need to check the light for each tile in a multi-tile object.
              if(GET_TILE_LIGHT_LEVEL(tile) > 0 && can_display_obj(x, y, obj))
                screen->drawalphamap8globe( x-TMP_MAP_BORDER, y-TMP_MAP_BORDER, GET_TILE_LIGHT_LEVEL(tile) );
            }
          }
        }
        ptr++;
      }
    }

    for (std::vector<TileInfo>::iterator ti = m_ViewableMapTiles.begin();
         ti != m_ViewableMapTiles.end(); ti++) {
      if (GET_TILE_LIGHT_LEVEL((*ti).t) > 0)
        screen->drawalphamap8globe((*ti).x, (*ti).y, GET_TILE_LIGHT_LEVEL((*ti).t));
    }
  }

  /* draw light coming from the actor
     Wisps can change the light level depending on their current tile so we can't use actor->light for an actor's innate lighting.
  */
  Actor *actor;

  for(uint16 i=0;i < 256;i++)
    {
     actor = actor_manager->get_actor(i);

     if(actor->z == cur_level)
       {
        if(actor->x >= cur_x - TMP_MAP_BORDER && actor->x < cur_x + win_width + TMP_MAP_BORDER)
          {
           if(actor->y >= cur_y - TMP_MAP_BORDER && actor->y < cur_y + win_height + TMP_MAP_BORDER)
             {
              if(tmp_map_buf[(actor->y - cur_y + TMP_MAP_BORDER) * tmp_map_width + (actor->x - cur_x + TMP_MAP_BORDER)] != 0)
                {
                 uint8 light = actor->get_light_level();
                 if(light > 0 && !U6ObjListBridge::get()->arma_ghost(i)) // [U6 orig] plan 112e: no light from a record off the map chain
                 {
                   screen->drawalphamap8globe(actor->x - cur_x, actor->y - cur_y, light);
                 }
                }
             }
          }
       }
    }
}

void MapWindow::updateBlacking()
{
 generateTmpMap();

 updateAmbience();

 m_ViewableObjects.clear();
/// m_ViewableObjTiles.clear();

 draw_brit_lens_anim = false;
 draw_garg_lens_anim = false;

 window_updated = true;
}

void MapWindow::Display(bool full_redraw)
{
 uint16 i,j;
 uint16 *map_ptr;
// uint16 map_width;
 Tile *tile;
 if(game_type == NUVIE_GAME_U6)
   U6ObjListBridge::get()->code_picture(u6_screen_n); // plan 113s S3c-2c: 0x1297E's tiles
 //unsigned char *ptr;

 // [U6 orig] plan 109 §513 R2b-2b3b-1c: with ds:ECC4 lo = 0 left behind (R2b-2b3b-1a) 0x1297E's compose calls 0x128E1 for a cell
 // object tile 0x2BA (the clock, 1297E.c 36-37) whose entry-9 plot never returns (r2b2/b23/Q5) - before anything of this frame
 // is drawn: the back buffer is never blitted, the screen keeps its last frame
 if(game_type == NUVIE_GAME_U6 && game->is_orig_style() && game->get_view_manager() && game->get_view_manager()->u6_text_pair_frozen())
   {
    uint16 cx, cy;
    if(u6_latent_clock(cx, cy))
      game->get_view_manager()->u6_latent_map_hang(cx, cy, cur_level);
    // R2b-2b3b-1c2: then (1297E.c 43-60, IDA 12a54) ds:2C69 != 0 - nuvie's storm timer (OBJLIST 0x1C10) - sets [ECC4]+0xC / +0xF
    // and plots 100 dots through entry 9: in the RLE blitter (45AA:3154) that never returns (r2b2/b24 R1; R0 / R2: no hang
    // without the latent state / without the flag); nothing reaches the screen
    else if(game->get_clock()->get_timer(GAMECLOCK_TIMER_U6_STORM) != 0)
      game->get_view_manager()->u6_latent_map_rain(cur_level);
   }

 if(u6_model_light && !U6ObjListBridge::get()->active())
   lighting_update_required = true; // plan 117: the model has stopped, nuvie's own light from now on

 if(lighting_update_required)
 {
   if(U6ObjListBridge::get()->f4a_active)   // [U6 orig] plan 113s S3c-8: this frame's walk, not the last one's (drawObjs)
     U6ObjListBridge::get()->f4a_frame(cur_x < 0 ? 0 : cur_x, cur_y < 0 ? 0 : cur_y, cur_x + win_width, cur_y + win_height, cur_level);
   createLightOverlay();
 }

 //map_ptr = map->get_map_data(cur_level);
// map_width = map->get_width(cur_level);

 //map_ptr += cur_y * map_width + cur_x;
  map_ptr = tmp_map_buf;
  map_ptr += (TMP_MAP_BORDER * tmp_map_width + TMP_MAP_BORDER);// * sizeof(uint16); //remember our tmp map is TMP_MAP_BORDER bigger all around.

  for(i=0;i<win_height;i++)
  {
   for(j=0;j<win_width;j++)
     {
      sint16 draw_x = area.x + (j*16), draw_y = area.y + (i*16);
      //draw_x -= (cur_x_add <= draw_x) ? cur_x_add : draw_x;
      //draw_y -= (cur_y_add <= draw_y) ? cur_y_add : draw_y;
      draw_x -= cur_x_add;
      draw_y -= cur_y_add;
      if(map_ptr[j] == 0)
        screen->clear(draw_x,draw_y,16,16,&clip_rect); //blackout tile.
      else
        {
         if(map_ptr[j] >= 16 && map_ptr[j] < 48) //lay down the base tile for shoreline tiles
           {
            tile = tile_manager->get_anim_base_tile(map_ptr[j]);
            screen->blit(draw_x,draw_y,(unsigned char *)tile->data,8,16,16,16,tile->transparent,&clip_rect);
           }

         tile = tile_manager->get_tile(map_ptr[j]);
         screen->blit(draw_x,draw_y,(unsigned char *)tile->data,8,16,16,16,tile->transparent,&clip_rect);

        }

     }
   //map_ptr += map_width;
   map_ptr += tmp_map_width ;//* sizeof(uint16);
  }

 // plan 127: the squares a flight went over stay redrawn until the next picture samples its rain (u6_hit_rain_screen), its tile is where it is now
 const int view[7] = { cur_x, cur_y, cur_level, win_width, win_height, cur_x_add, cur_y_add };
 if((!u6_normal_rain_owned && u6_hit_rain_frames.empty()) || memcmp(view, u6_dry_view, sizeof(view)) != 0)
   u6_dry.clear();
 memcpy(u6_dry_view, view, sizeof(view));
 for(size_t k = 0; k < u6_dry.size(); k++)
   u6_dry[k] &= 1;
 drawObjs();

 //drawAnims();

 if(roof_mode && roof_display != ROOF_DISPLAY_OFF)
 {
	 drawRoofs();
 }

 // [U6 orig] plan 126 3-B: 0x1297E draws the cells with their light, then the rain, then the cursor - both over the dark
 const bool over_light = u6_over_light();
 if(!over_light)
   drawRainIfAny();

 if(show_grid)
 {
	drawGrid();
 }

 if(!over_light)
   drawCursors(clip_rect);

// screen->fill(0,8,8,win_height*16-16,win_height*16-16);

 screen->blitalphamap8(area.x, area.y, &clip_rect);

 if(game->get_clock()->get_timer(GAMECLOCK_TIMER_U6_INFRAVISION) != 0)
   drawActors();

 if(over_light)
  {
   anim_manager->display_front();
   drawRainIfAny();
   drawCursors(clip_rect);
  }

 if(overlay && overlay_level == MAP_OVERLAY_DEFAULT)
   screen->blit(area.x, area.y, (unsigned char *)(overlay->pixels), overlay->format->BitsPerPixel, overlay->w, overlay->h, overlay->pitch, !overlay_opaque, &clip_rect);

 drawAnims(true);

 if(new_thumbnail)
   create_thumbnail();

 if(is_wizard_eye_mode()) {
	 uint16 we_x = mousecenter_x*16 + area.x;
	 if(game->is_original_plus_full_map())
		 we_x -= ((map_center_xoff + 1)/2)*16;
	if(!U6ObjListBridge::get()->eye_live()) // (plan 123: its thing on the map is drawn with the others)
	screen->blit(we_x,mousecenter_y*16+area.y,(unsigned char *)wizard_eye_info.eye_tile->data,8,16,16,16,true,&clip_rect);
	if(show_cursor && game->get_event()->u6_cursor_active()) // [U6 orig] plan 109 §513 PB-4b-5c-5b-19: 0x12AD9 after the objects, the eye's too
		screen->blit(area.x+cursor_x*16,area.y+cursor_y*16,(unsigned char *)cursor_tile->data,8,16,16,16,true,&clip_rect);
 }

 if(game->is_orig_style())
	 drawBorder();
 for(size_t k = 0; k < u6_hands_late.size(); k++) // plan 116
	 screen->fill(0, u6_hands_late[k].first, u6_hands_late[k].second, 1, 1);
 u6_hands_late.clear();

 if(overlay && overlay_level == MAP_OVERLAY_ONTOP)
   screen->blit(area.x, area.y, (unsigned char *)(overlay->pixels), overlay->format->BitsPerPixel, overlay->w, overlay->h, overlay->pitch, true, &clip_rect);

// ptr = (unsigned char *)screen->get_pixels();
// ptr += 8 * screen->get_pitch() + 8;

// screen->blit(8,8,ptr,8,(win_width-1) * 16,(win_height-1) * 16, win_width * 16, false);

 if(game->is_orig_style())
	 screen->update(area.x+8,area.y+8,win_width*16-16,win_height*16-16);
 else if(game->is_original_plus_cutoff_map())
	 screen->update(Game::get_game()->get_game_x_offset(), Game::get_game()->get_game_y_offset(), game->get_game_width() - border_width - 1, game->get_game_height());
 else
	 screen->update(Game::get_game()->get_game_x_offset(), Game::get_game()->get_game_y_offset(), game->get_game_width(), game->get_game_height());

 if(window_updated)
  {
   window_updated = false;
   game->get_sound_manager()->update_map_sfx();
  }

 if(is_wizard_eye_mode()) // plan 109 §513 R2b-2b3b-1f (test only): a frame of the eye composed and shown - the feeder may send the next key
  {
   u6_eye_shown = true;
   if(u6_eye_shown_step != u6_eye_steps && getenv("U6_SCROLL_TRACE"))
     { uint16 ex, ey; u6_effect_centre(ex, ey); fprintf(stderr, "U6EYE shown step %d centre (%d,%d,%d)\n", u6_eye_steps, ex, ey, cur_level); }
   u6_eye_shown_step = u6_eye_steps;
  }
}

void MapWindow::drawActors()
{
 uint16 i;
 Actor *actor;

 for(i=0;i < 256;i++)
   {
    actor = actor_manager->get_actor(i);
    if(U6ObjListBridge::get()->f4a_hidden_actor(i))   // [U6 orig] plan 109 F4a-1e: 1CB82's walk does not reach it
      { U6ObjListBridge::get()->f4a_skipped_actor(i); continue; }

    if(actor->z == cur_level)
      {
       uint8 x = WRAP_VIEWP(cur_x,actor->x,map_width);
       if(x < win_width)//actor->x >= cur_x && actor->x < cur_x + win_width)
         {
          if(actor->y >= cur_y && actor->y < cur_y + win_height)
            {
             if(tmp_map_buf[(actor->y - cur_y + TMP_MAP_BORDER) * tmp_map_width + (x + TMP_MAP_BORDER)] != 0)
               {
                drawActor(actor);
               }
            }
         }
      }
   }
}

//FIX need a function for multi-tile actors.
// phase: 0 the ordinary tiles, 1 the foreground tiles, -1 both
inline void MapWindow::drawActor(Actor *actor, int phase)
{
    if(actor->is_visible()/* && actor->obj_n != 0*/ && !U6ObjListBridge::get()->arma_ghost(actor->get_actor_num()) // (plan 112e: off the map chain 1CB82 walks)
       && (!(actor->obj_flags&OBJ_STATUS_INVISIBLE) || actor->is_in_party() || actor == actor_manager->get_player())
       && actor->get_corpser_flag() == false)
    {
        Tile *tile = tile_manager->get_tile(actor->get_tile_num()+actor->frame_n);
        Tile *rtile = 0;

        if(actor->obj_flags&OBJ_STATUS_INVISIBLE)
        {
            // [U6 orig] plan 128: 0x1CB82 - the outline alone, in the colour of a curse, else of a protection, else its own
            const uint8 outline = game_type != NUVIE_GAME_U6 ? 0x0B : actor->is_cursed() ? 0x09 : (actor->status_flags&ACTOR_STATUS_PROTECTED) ? 0x0C : 0x0B;
            rtile = new Tile(*tile);
            for(int x = 0; x < 256; x++)
                if(rtile->data[x] != 0x00)
                    rtile->data[x] = 0xFF;
                else
                    rtile->data[x] = outline;
        }
        else if((actor->status_flags&ACTOR_STATUS_PROTECTED) && !(actor->is_cursed() && game_type == NUVIE_GAME_U6)) // actually this doesn't appear when using a protection ring
        {
            rtile = new Tile(*tile);
            for(int x = 0; x < 256; x++)
                if(rtile->data[x] == 0x00)
                    rtile->data[x] = 0x0C;
        }
        else if(actor->is_cursed())
        {
            rtile = new Tile(*tile);
            for(int x = 0; x < 256; x++)
                if(rtile->data[x] == 0x00)
                    rtile->data[x] = 0x9;
        }
        uint16 wrapped_x = WRAP_VIEWP(cur_x,actor->x,map_width);
        if(rtile != 0)
        {
            if(phase != 1) drawNewTile(rtile, wrapped_x,actor->y-cur_y, false);
            if(phase != 0) drawNewTile(rtile, wrapped_x,actor->y-cur_y, true);
            delete rtile;
        }
        else
        {
            if(phase != 1) drawTile(tile, wrapped_x,actor->y-cur_y, false);
            if(phase != 0) drawTile(tile, wrapped_x,actor->y-cur_y, true);
            if(phase == -1 && game->get_clock()->get_timer(GAMECLOCK_TIMER_U6_INFRAVISION) != 0)
            {
                std::list<Obj *> *surrounding_objs = actor->get_surrounding_obj_list();

                if(surrounding_objs)
                {
                    std::list<Obj *>::iterator obj_iter;
                    for(obj_iter = surrounding_objs->begin(); obj_iter != surrounding_objs->end(); obj_iter++)
                    {
                        Obj *obj = *obj_iter;
                        Tile *t = tile_manager->get_original_tile(obj_manager->get_obj_tile_num(obj->obj_n)+obj->frame_n);
                        uint16 wrapped_obj_x = WRAP_VIEWP(cur_x,obj->x,map_width);
                        drawTile(t,wrapped_obj_x, obj->y - cur_y, false);
                        drawTile(t,wrapped_obj_x, obj->y - cur_y, true); // doesn't seem needed but will do it anyway (for now)
                    }
                }
            }
        }
    }
}

/* [U6 orig] plan 126 G21: 0x1CB82 walks the map list (rows, columns, the records of a square: the newest first) and puts each thing's tiles
 * at the head of their cells, so the one walked first is on top, somebody or something. Foreground tiles come after all others: in the
 * thing's own cell the first walked on top again, the other parts of a double size thing at the end, the last walked on top.
 * Who is in the window, by cell, as drawActors has them (and the column and the row beyond it: a double size thing's other parts). */
void MapWindow::u6_cells_begin()
{
 u6_cells.clear();
 for(int i = 0; i < 256; i++)
   {
    Actor *actor = actor_manager->get_actor(i);
    if(U6ObjListBridge::get()->f4a_hidden_actor(i))
      { U6ObjListBridge::get()->f4a_skipped_actor(i); continue; }
    if(actor->z != cur_level || actor->y < cur_y || actor->y > cur_y + win_height)
      continue;
    const uint16 col = WRAP_VIEWP(cur_x, actor->x, map_width), row = actor->y - cur_y;
    if(col > win_width || tmp_map_buf[(row + TMP_MAP_BORDER) * tmp_map_width + (col + TMP_MAP_BORDER)] == 0)
      continue;
    U6Cell &cell = u6_cells[row * (win_width + 1) + col];
    if(cell.actors.empty())
      cell.walk = U6ObjListBridge::get()->square_walk(actor->x, actor->y, actor->z);
    const int at = std::find(cell.walk.begin(), cell.walk.end(), i) - cell.walk.begin();
    cell.actors.push_back(std::make_pair(at == (int)cell.walk.size() ? -1 : at, actor)); // (-1: over all, as in the other styles)
   }
 for(std::map<int, U6Cell>::iterator i = u6_cells.begin(); i != u6_cells.end(); ++i)
   std::stable_sort(i->second.actors.begin(), i->second.actors.end(),
                    [](const std::pair<int, Actor *> &a, const std::pair<int, Actor *> &b) { return b.first < a.first; });
}

void MapWindow::u6_draw_cells(bool toptile, int parts)
{
 const bool up = parts == 2; // in the walk's order
 const int cells = (win_width + 1) * (win_height + 1);
 std::vector<std::pair<Obj *, Actor *> > things;
 u6_parts = parts;
 for(int n = 0; n < cells; n++)
   {
    const int k = up ? n : cells - 1 - n, x = cur_x + k % (win_width + 1), y = cur_y + k / (win_width + 1);
    U6LList *obj_list = x >= 0 && y >= 0 ? obj_manager->get_obj_list(x, y, cur_level) : NULL;
    std::map<int, U6Cell>::iterator cell = u6_cells.find(k);
    things.clear();
    size_t next = 0;
    for(U6Link *link = obj_list ? obj_list->start() : NULL; link != NULL; link = link->next)
      {
       Obj *obj = (Obj *)link->data;
       if(cell != u6_cells.end())
         {
          const std::vector<int> &walk = cell->second.walk;
          const int r = U6ObjListBridge::get()->obj_record(obj), at = r < 0 ? -1 : std::find(walk.begin(), walk.end(), r) - walk.begin();
          for(; at >= 0 && at < (int)walk.size() && next < cell->second.actors.size() && cell->second.actors[next].first > at; next++)
            things.push_back(std::make_pair((Obj *)NULL, cell->second.actors[next].second));
         }
       things.push_back(std::make_pair(obj, (Actor *)NULL));
      }
    if(cell != u6_cells.end())
      for(; next < cell->second.actors.size(); next++)
        things.push_back(std::make_pair((Obj *)NULL, cell->second.actors[next].second));
    for(size_t i = 0; i < things.size(); i++)
      {
       const std::pair<Obj *, Actor *> &t = things[up ? things.size() - 1 - i : i];
       if(t.first) drawObj(t.first, false, toptile);
       else drawActor(t.second, toptile ? 1 : 0);
      }
   }
 u6_parts = 0;
}

void MapWindow::drawObjs()
{
 u6_clock_tile = game_type == NUVIE_GAME_U6 ? obj_manager->get_obj_tile_num(OBJ_U6_CLOCK) : 0xFFFF; // plan 116
 //FIX we need to make this more efficent.
 if(U6ObjListBridge::get()->f4a_active)   // [U6 orig] plan 109 F4a-1b: the cut records the original's frame skips
   U6ObjListBridge::get()->f4a_frame(cur_x < 0 ? 0 : cur_x, cur_y < 0 ? 0 : cur_y, cur_x + win_width, cur_y + win_height, cur_level);

 drawObjSuperBlock(true,false); //draw force lower objects
 const bool cells = u6_over_light();
 if(cells)
   {
    u6_cells_begin();
    u6_draw_cells(false, 0);
   }
 else
   {
    drawObjSuperBlock(false,false); //draw lower objects

    drawActors();
   }

 if(u6_fade_on && in_window(u6_fade_x, u6_fade_y, cur_level))   // [U6 orig] §513 F-fade-a: 0x37940's word (output only)
 {
   Tile rtile(*tile_manager->get_tile(u6_fade_tile));
   for(int i = 0; i < 256; i++)
     if(rtile.data[i] == 0x00) rtile.data[i] = u6_fade_colour;   // as drawActor's 0x1000 / 0x1800 looks
   uint16 wx = WRAP_VIEWP(cur_x, u6_fade_x, map_width);
   drawNewTile(&rtile, wx, u6_fade_y - cur_y, false);
   drawNewTile(&rtile, wx, u6_fade_y - cur_y, true);
 }

 drawAnims(false);

 if(cells)
   {
    u6_draw_cells(true, 1);
    u6_draw_cells(true, 2);
    u6_cells.clear();
   }
 else
    drawObjSuperBlock(false,true); //draw top objects

 drawLensAnim();
 return;
}

inline void MapWindow::drawLensAnim()
{
	if(draw_brit_lens_anim)
	{
		if(cur_x < 0x399)
			drawTile(tile_manager->get_tile(TILE_U6_BRITANNIAN_LENS_ANIM_2),0x398 - cur_x, 0x353 - cur_y, true);
		if(cur_x + win_width > 0x39a)
			drawTile(tile_manager->get_tile(TILE_U6_BRITANNIAN_LENS_ANIM_1),0x39a - cur_x, 0x353 - cur_y, true);
	}

	if(draw_garg_lens_anim)
	{
		if(cur_x < 0x39d)
			drawTile(tile_manager->get_tile(TILE_U6_GARGOYLE_LENS_ANIM_2),0x39c - cur_x, 0x353 - cur_y, true);
		if(cur_x + win_width > 0x39e)
			drawTile(tile_manager->get_tile(TILE_U6_GARGOYLE_LENS_ANIM_1),0x39e - cur_x, 0x353 - cur_y, true);
	}
}

void MapWindow::drawObjSuperBlock(bool draw_lowertiles, bool toptile)
{
 U6Link *link;
 U6LList *obj_list;
 Obj *obj;
 sint16 x,y;
 uint16 stop_x, stop_y;

 if(cur_x < 0)
   stop_x = 0;
 else
   stop_x = cur_x;

 if(cur_y < 0)
   stop_y = 0;
 else
   stop_y = cur_y;

    for(y=cur_y+win_height; y >= stop_y; y--)
      {
       for(x=cur_x+win_width;x >= stop_x; x--)
         {
          obj_list =obj_manager->get_obj_list(x,y,cur_level);
          if(obj_list)
           {
            for(link=obj_list->start();link != NULL;link=link->next)
              {
               obj = (Obj *)link->data;
               drawObj(obj, draw_lowertiles, toptile);
              }
           }
         }
      }

}

inline void MapWindow::drawObj(Obj *obj, bool draw_lowertiles, bool toptile)
{
 sint16 x,y;
 Tile *tile;

 if(U6ObjListBridge::get()->f4a_hidden(obj))
   { U6ObjListBridge::get()->f4a_skipped(obj); return; }

 y = obj->y - cur_y;
 x = WRAP_VIEWP(cur_x, obj->x, map_width);

 if(x < 0 || y < 0)
   return;

 if(window_updated && u6_parts != 2)
 {
   m_ViewableObjects.push_back(obj);

   if(game_type == NUVIE_GAME_U6 && cur_level == 0 && obj->y == 0x353 && tmp_map_buf[(y+TMP_MAP_BORDER)*tmp_map_width+(x+TMP_MAP_BORDER)] != 0)
   {
	   if(obj->obj_n == 394 && obj->x == 0x399)
	   {
		   draw_brit_lens_anim = true;
	   }
	   else if(obj->obj_n == 396 && obj->x == 0x39d)
	   {
		   draw_garg_lens_anim = true;
	   }
   }
 }

 //don't show invisible objects. 
 if(obj->status & OBJ_STATUS_INVISIBLE)
    return;

 tile = tile_manager->get_original_tile(obj_manager->get_obj_tile_num(obj)+obj->frame_n);

 if(draw_lowertiles == false && (tile->flags3 & 0x4) && toptile == false) //don't display force lower tiles.
   return;

 if(draw_lowertiles == true && !(tile->flags3 & 0x4))
   return;

 if(tmp_map_buf[(y+TMP_MAP_BORDER)*tmp_map_width+(x+TMP_MAP_BORDER)] == 0) //don't draw object if area is in darkness.
    return;
 else
    {
     // We don't show objects on walls if the area to the right or bottom of the wall is in darkness
     if(tmp_map_buf[(y+TMP_MAP_BORDER)*tmp_map_width+(x+TMP_MAP_BORDER+1)] == 0 || tmp_map_buf[(y+TMP_MAP_BORDER+1)*tmp_map_width+(x+TMP_MAP_BORDER)] == 0)
     {
      if((!(tile->flags1 & TILEFLAG_WALL) || (game_type == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_BARS)))
        return;
     }
    }

  drawTile(tile, x, obj->y - cur_y, toptile);

}

/* The pixeldata in the passed Tile pointer will be used if use_tile_data is
 * true, otherwise the current tile is derived from tile_num. This can't be
 * used with animated tiles. It only applies to the base tile in multi-tiles.
 */
inline void MapWindow::drawTile(Tile *tile, uint16 x, uint16 y, bool toptile,
                                bool use_tile_data)
{
 bool dbl_width, dbl_height;
 uint16 tile_num;

 tile_num = tile->tile_num;

  //don't show special marker tiles in MD unless "show eggs" is turned on.
  if(game_type == NUVIE_GAME_MD
      && tile_num > 2040 && tile_num < 2048
      && !obj_manager->is_showing_eggs())
    return;

/* shouldn't be needed for in_town check
 if(window_updated)
   {
    TileInfo ti;
    ti.t=tile;
    ti.x=x;
    ti.y=y;
    m_ViewableObjTiles.push_back(ti);
   }
*/
 dbl_width = tile->dbl_width;
 dbl_height = tile->dbl_height;

 if(x < win_width && y < win_height && u6_parts != 2)
   drawTopTile(use_tile_data?tile:tile_manager->get_tile(tile_num),x,y,toptile);
 if(u6_parts == 1)
   return;

 if(dbl_width)
   {
    tile_num--;
    if(x > 0 && y < win_height)
      {
       tile = tile_manager->get_tile(tile_num);
       drawTopTile(tile,x-1,y,toptile);
      }
   }

 if(dbl_height)
   {
    tile_num--;
    if(y > 0 && x < win_width)
      {
       tile = tile_manager->get_tile(tile_num);
       drawTopTile(tile,x,y-1,toptile);
      }
   }

 if(x > 0 && dbl_width && y > 0 && dbl_height)
   {
    tile_num--;
    tile = tile_manager->get_tile(tile_num);
    drawTopTile(tile,x-1,y-1,toptile);
   }

}

inline void MapWindow::drawNewTile(Tile *tile, uint16 x, uint16 y, bool toptile)
{
    drawTile(tile, x,y, toptile, true);
}

inline void MapWindow::drawTopTile(Tile *tile, uint16 x, uint16 y, bool toptile)
{



// if(tile->boundary)
//  {
//    screen->blit(cursor_tile->data,8,x*16,y*16,16,16,false);
//   }
// FIXME: Don't use pixel offset (x_add,y_add) here, pass it via params?
 if(toptile)
    {
     if(tile->toptile)
       {
        screen->blit(area.x+(x*16)-cur_x_add,area.y+(y*16)-cur_y_add,tile->data,8,16,16,16,tile->transparent,&clip_rect);
        if(!u6_dry.empty())
          for(int i = 0; i < 256; i++)
            {
             const int px = x * 16 - cur_x_add + i % 16, py = y * 16 - cur_y_add + i / 16;
             if(px >= 0 && py >= 0 && px < win_width * 16 && py < win_height * 16 && (!tile->transparent || tile->data[i] != 0xff) && (u6_dry[py * win_width * 16 + px] & 1))
               u6_dry[py * win_width * 16 + px] = 3;
            }
        if(tile->tile_num == u6_clock_tile) u6_clock_hands(x, y);
       }
    }
 else
    {
     if(!tile->toptile)
       {
        screen->blit(area.x+(x*16)-cur_x_add,area.y+(y*16)-cur_y_add,tile->data,8,16,16,16,tile->transparent,&clip_rect);
        if(tile->tile_num == u6_clock_tile) u6_clock_hands(x, y);
       }
    }
}

/* [U6 orig] plan 116: 0x128E1 (called by 0x1297E, 0x12A2D, right after a tile basetile[0x9F] = 0x2BA, a clock's upper half): three points
 * of the colour 0 (ds:2A58) - the centre (x + 4, y + 14), the hour hand one point from it in the direction ds:034B[hour % 12], the
 * minute hand in minute * 2 / 15 (0..7: clockwise from the top, ds:01A2 / 01AA). With the picture driver's pointer moved (plan 115a)
 * they go to the screen and the window covers them, but for 0x1297E(0), which does not copy it; the strip below it (a clock on the last
 * row) keeps them until a turn's end */
void MapWindow::u6_clock_hands(uint16 x, uint16 y)
{
 static const unsigned char black = 0;
 int hx[3], hy[3];
 U6BackBuffer::clock_hands(game->get_clock()->get_hour(), game->get_clock()->get_minute(), hx, hy);
 const bool moved = U6DrvBlock::on();
 int col = x, row = y;
 // plan 116a: a cell without light (its floor word is 0x1BC) does not list its clock; the points on the screen are at the cell's own place
 if(moved && U6ObjListBridge::get()->view_listed(WRAPPED_COORD(cur_x + x, cur_level), WRAPPED_COORD(cur_y + y, cur_level), u6_clock_tile, col, row) == 0)
   return;
 for(int i = 0; i < 3; i++)
   {
    if(!moved)
      screen->blit(area.x+(x*16)-cur_x_add+hx[i],area.y+(y*16)-cur_y_add+hy[i],(unsigned char *)&black,8,1,1,1,false,&clip_rect);
    else if(u6_screen_n == 0)
      u6_hands_late.push_back(std::make_pair(area.x+(x*16)-cur_x_add+hx[i], area.y+(y*16)-cur_y_add+hy[i])); // (over the border)
    if(moved && row == 10 && col >= 1 && col <= 9)
      U6DrvBlock::dot(col*16+hx[i], row*16+hy[i], 0);
   }
}

void MapWindow::drawBorder()
{
 Tile *tile;
 Tile *tile1;
 uint16 i;

 if(game_type != NUVIE_GAME_U6)
   return;
 uint16 orig_win_w = 11;
 uint16 orig_win_h = 11;
 uint16 x_off = Game::get_game()->get_game_x_offset();
 uint16 y_off = Game::get_game()->get_game_y_offset();

 tile = tile_manager->get_tile(432);
 screen->blit(x_off,y_off,tile->data,8,16,16,16,true,&clip_rect); // upper left corner

 tile = tile_manager->get_tile(434);
 screen->blit(x_off+(orig_win_w-1)*16,y_off,tile->data,8,16,16,16,true); // upper right corner (got rid of &clip_rect for original+)

 tile = tile_manager->get_tile(435);
 screen->blit(x_off,y_off+(orig_win_h-1)*16,tile->data,8,16,16,16,true,&clip_rect); // lower left corner

 tile = tile_manager->get_tile(437);
 if(game->is_orig_style() && U6ObjListBridge::get()->bb_corner() == 1) // plan 113s S3c-2: an altered instruction
   screen->blit(x_off+1,y_off+1,tile->data,8,16,16,16,true,&clip_rect);
 else
 screen->blit(x_off+(orig_win_w-1)*16,y_off+(orig_win_h-1)*16,tile->data,8,16,16,16,true); // lower right corner (got rid of &clip_rect for original+)

 tile = tile_manager->get_tile(433);
 tile1 = tile_manager->get_tile(436);

 for(i=1;i < orig_win_w-1;i++)
   {
    screen->blit(x_off+i*16,y_off,tile->data,8,16,16,16,true,&clip_rect); // top row
    screen->blit(x_off+i*16,y_off+(orig_win_h-1)*16,tile1->data,8,16,16,16,true,&clip_rect); // bottom row
   }

 tile = tile_manager->get_tile(438);
 tile1 = tile_manager->get_tile(439);

  for(i=1;i < orig_win_h-1;i++)
   {
    screen->blit(x_off,y_off+i*16,tile->data,8,16,16,16,true,&clip_rect); // left column
    screen->blit(x_off+(orig_win_w-1)*16,y_off+i*16,tile1->data,8,16,16,16,true); // right column (got rid of &clip_rect for original+)
   }
}

//FIXME this won't work for wrapped maps like MD.
void MapWindow::drawRoofs()
{
	if(cur_y < 1 || cur_y > 760) // FIXME We need to handle this properly
		return;
	if(roof_display == ROOF_DISPLAY_NORMAL && map->has_roof(WRAPPED_COORD(cur_x + (win_width - 1 - map_center_xoff) / 2,cur_level), cur_y + (win_height - 1) / 2, cur_level)) //Don't draw roof tiles if player is underneath.
		return;
	if(x_ray_view >= X_RAY_ON)
		return;

	bool orig_style = game->is_orig_style();

	uint16 *roof_map_ptr = map->get_roof_data(cur_level);

    SDL_Rect src, dst;
    src.w = 16;
    src.h = 16;
    dst.w = 16;
    dst.h = 16;
	if(roof_map_ptr)
	{
		roof_map_ptr += cur_y * 1024 + cur_x;
	for(uint16 i=0;i<win_height;i++)
	  {
	   for(uint16 j=0;j<win_width;j++)
	     {
		   if(roof_map_ptr[j] != 0)
		   {
	      dst.x = area.x + (j*16);
	      dst.y = area.y + (i*16);
	      dst.x -= cur_x_add;
	      dst.y -= cur_y_add;

	       src.x = (roof_map_ptr[j] % MAPWINDOW_ROOFTILES_IMG_W) * 16;
	       src.y = (roof_map_ptr[j] / MAPWINDOW_ROOFTILES_IMG_W) * 16;

	       if(orig_style)
	       {
	    	   src.w = 16;
	    	   src.h = 16;
	    	   dst.w = 16;
	    	   dst.h = 16;

	    	   if(i==0)
	    	   {
	    		   src.y += 8;
	    		   src.h = 8;
	    		   dst.y += 8;
	    		   dst.h = 8;
	    	   }
	    	   else if(i == win_height-1)
	    	   {
	    		   src.h = 8;
	    		   dst.h = 8;
	    	   }

	    	   if(j==0)
	    	   {
	    		   src.x += 8;
	    		   src.w = 8;
	    		   dst.x += 8;
	    		   dst.w = 8;
	    	   } else if(j == win_width-1)
	    	   {
	    		   src.w = 8;
	    		   dst.w = 8;
	    	   }
	    	   SDL_BlitSurface(roof_tiles, &src, surface, &dst);
	       }
			else {
				unsigned char *ptr = (unsigned char *)roof_tiles->pixels;
				ptr += src.x + src.y*80;
				screen->blit(dst.x, dst.y, ptr, 8, 16, 16, 80, true, &clip_rect);
			}
		   }
	     }
	   roof_map_ptr += 1024;
	  }
	}
}

void MapWindow::u6_hit_display_begin()
{
	u6_hit_rain_frames.push_back(U6HitRainFrame());
}

void MapWindow::u6_hit_display_end()
{
	u6_hit_rain_frames.pop_back();
}

void MapWindow::u6_hit_rain_screen(bool next_screen, int n)
{
	if(game_type == NUVIE_GAME_U6) U6ObjListBridge::get()->code_picture(n); // plan 113s S3c-1: 0x1297E's tiles before its rain
	if(n != 0 && game_type == NUVIE_GAME_U6 && game->get_event() && game->get_event()->u6_focus2_frame())
		{ U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_FOCUS); } // plan 113s S3c-3a: 0x12ACF
	U6HitRainFrame &frame = u6_hit_rain_frames.empty() ? u6_normal_rain : u6_hit_rain_frames.back();
	if(u6_hit_rain_frames.empty()) u6_normal_rain_owned=true;
	if(next_screen) frame = U6HitRainFrame();
	if(frame.sampled) return;
	if(game->is_orig_style() && U6DrvBlock::on())            // [U6 orig] plan 115a: 0x128E1 for a clock in view, then the rain's own bytes
	{
		uint16 cx, cy;
		if(u6_latent_clock(cx, cy)) U6DrvBlock::flag(U6DrvBlock::BACK);
	}
	u6_dry.clear(); // plan 127
	frame.sampled = true; // dry at this screen boundary stays dry for this display scope
	if(game->get_clock()->get_timer(GAMECLOCK_TIMER_U6_STORM) == 0) return;
	if(game_type == NUVIE_GAME_U6) { U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_STORM); } // plan 113s S3c-1: 0x12A5B
	U6DrvBlock::flag(U6DrvBlock::XOR); U6DrvBlock::flag(U6DrvBlock::BACK); // plan 115a
	frame.points.reserve(100);
	for(int i=0; i<100; ++i)
	{
		U6HitRainPoint p;
		random_rain_point(p.x,p.y);
		frame.points.push_back(p);
	}
}

// [U6 orig] 1297E: each explicit screen samples rain; 12C28-43 consumes the pending buffer exchange at screen(1).
// Nuvie's display supplies its native renderer; DOS driver pixel/timing fidelity is a separate boundary.
void MapWindow::u6_fade_overlay(bool on, uint16 x, uint16 y, uint16 tile, uint8 colour)
{
	u6_fade_on = on; u6_fade_x = x; u6_fade_y = y; u6_fade_tile = tile; u6_fade_colour = colour;
}

/* [U6 orig] plan 109 §513 R2b-2b3b-1c: does 0x1297E's compose reach 0x128E1 - a list word whose tile is basetile[0x9F] (0x2BA; in
 * play the upper part of a frame-1 clock, 0x2BB double height). The lists as 0x1CB82 builds them: each record of the window
 * iterator (rows / cols 0..11 around the centre) not invisible -> 0x1CAAA's parts (flags2 0x80 / 0x40: t-1 west / north, t-2 /
 * t-3) -> 0x1C93C keeps a part of a seen cell (the cell tile not 0xFF) whose flags1 lacks 0x20 -> the wall pass (05E8 == 0: a
 * cell tile with flags1 & 4 and an unseen east or south neighbour gives its list back) -> 0x1297E: rows, then columns. Seen =
 * the boundary fill's visited squares (94B5 & 0x80; all without blacking; a square off the map as nuvie's view). Not modelled (named, plan_r2 1c amendment A): a seen
 * but unlit cell (ACAB 0: tile 0x1BC, no objects), a 0x20 object replacing the cell tile, basetile[0x14F], the infravision
 * exception, the 255-entry free chain, the special views (05E8) */
bool MapWindow::u6_latent_clock(uint16 &cx, uint16 &cy)
{
 uint16 ox, oy;
 u6_effect_centre(ox, oy);
 const int bx = (int)ox - 5, by = (int)oy - 5;
 const uint16 clock = obj_manager->get_obj_tile_num(OBJ_U6_CLOCK);
 if(U6ObjListBridge::get()->view_current())   // plan 116a: the list itself (a clock in the dark is not on it)
   {
    int col, row;
    if(!U6ObjListBridge::get()->view_find(clock, col, row)) return false;
    cx = (uint16)(bx + col); cy = (uint16)(by + row);
    return true;
   }
 auto tmp_pos = [&](int row, int col, int &pos) -> bool {
   const int tx = WRAP_VIEWP(cur_x, (uint16)WRAPPED_COORD(bx + col, cur_level), map_width) + TMP_MAP_BORDER;
   const int ty = by + row - cur_y + TMP_MAP_BORDER;
   if(tx < 0 || ty < 0 || tx >= tmp_map_width || ty >= tmp_map_height) return false;
   pos = ty * tmp_map_width + tx; return true;
 };
 auto seen = [&](int row, int col) -> bool {
   int pos; if(!tmp_pos(row, col, pos)) return false;
   return !enable_blacking || (pos < (int)tmp_map_visited.size() && tmp_map_visited[pos]);
 };
 auto cell_tile = [&](int row, int col) -> uint16 {
   int pos; return (seen(row, col) && tmp_pos(row, col, pos)) ? tmp_map_buf[pos] : 0xFF;
 };
 bool mark[11][11] = {{false}};
 for(int row = 0; row <= 11; row++)
   for(int col = 0; col <= 11; col++)
     {
      const int mask = cur_level ? 255 : 1023;   // 0x19E9E / 0x19DCD: the range clamped at 0, no wrap on either axis
      if(bx + col < 0 || by + row < 0 || bx + col > mask || by + row > mask) continue;
      U6LList *list = obj_manager->get_obj_list((uint16)(bx + col), (uint16)(by + row), cur_level);
      for(U6Link *link = list ? list->start() : NULL; link != NULL; link = link->next)
        {
         Obj *obj = (Obj *)link->data;
         if(obj->status & OBJ_STATUS_INVISIBLE)
           continue;
         const uint16 t = obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n;
         const uint8 f2 = tile_manager->get_original_tile(t)->flags2;
         int part[4][3]; int n = 0;   // 0x1CAAA: (row, col, tile)
         if(row < 11 && col < 11) { part[n][0] = row; part[n][1] = col; part[n][2] = t; n++; }
         if(!(f2 & 0x80))
           { if(col < 11 && row != 0 && (f2 & 0x40)) { part[n][0] = row - 1; part[n][1] = col; part[n][2] = t - 1; n++; } }
         else
           {
            if(col != 0 && row < 11) { part[n][0] = row; part[n][1] = col - 1; part[n][2] = t - 1; n++; }
            if(f2 & 0x40)
              {
               if(col < 11 && row != 0) { part[n][0] = row - 1; part[n][1] = col; part[n][2] = t - 2; n++; }
               if(col != 0 && row != 0) { part[n][0] = row - 1; part[n][1] = col - 1; part[n][2] = t - 3; n++; }
              }
           }
         for(int k = 0; k < n; k++)   // 0x1C93C: a seen cell, no 0x20 replacement
           if((part[k][2] & 0x7FF) == clock && cell_tile(part[k][0], part[k][1]) != 0xFF
              && !(tile_manager->get_original_tile(part[k][2])->flags1 & 0x20))
             mark[part[k][0]][part[k][1]] = true;
        }
     }
 for(int row = 0; row < 11; row++)
   for(int col = 0; col < 11; col++)
     {
      if(!mark[row][col])
        continue;
      if((tile_manager->get_original_tile(cell_tile(row, col))->flags1 & 0x4) && (!seen(row, col + 1) || !seen(row + 1, col)))
        continue;   // 0x1CB82's wall pass
      cx = (uint16)(bx + col); cy = (uint16)(by + row);
      return true;
     }
 return false;
}

bool MapWindow::u6_effect_screen(int n)
{
	U6ObjListBridge *bridge = U6ObjListBridge::get();
	unsigned generation = bridge->generation();
	bool active = bridge->active();
	u6_screens++;
	u6_hit_rain_screen(true, n);
	if(n != 0 && bridge->effect_exchange() != 0) bridge->code_use(U6ObjListBridge::CodeFate::EXCHANGE); // plan 113s S3c-2c: 0x12C2F
	bool exchange = n != 0 && bridge->effect_exchange() != 0;
	game->get_gui()->force_full_redraw();
	u6_screen_n = n;
	game->get_gui()->Display();
	u6_screen_n = 1;
	if(!u6_flight_seen.empty()) { u6_flight_drawn = true; u6_flight_take(u6_flight_back); }
	if(generation != bridge->generation() || (active && !bridge->active())) return false;
	bridge->bb_capture(n != 0);   // [U6 orig] plan 109 S6e-2: what 0x1297E drew into the back buffer (9E39 [0, 0x7900))
	// [U6 orig] plan 119: the frame has the mouse pointer (0x3B08C / 0x3B0B3 at 12C0E / 12C13); only the frame - what reads the screen next has not
	Cursor *pointer = u6_flight_seen.empty() ? game->get_cursor() : NULL;
	if(pointer) pointer->display();
	if(u6_flight_seen.empty()) game->get_screen()->update(); // (plan 128: a flight's 0x1297E(0) draws its buffer alone)
	if(pointer) pointer->clear();
	if(exchange) bridge->effect_exchange(0);
	if(getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr,"U6OBJLIST effect screen: n %d exchange %d pending %d\n",n,exchange,bridge->effect_exchange());
	return true;
}

/* [U6 orig] plan 128: 0x37CBD's pictures (U6FlightPicture.h). The screen keeps what it had while 0x1297E(0) draws the buffer; then only
 * the rectangle of each picture changes. Classic style with every index known, else false / nothing (the old animation then). */
bool MapWindow::u6_flight_take(std::vector<uint8> &buf)
{
	const uint16 x0 = game->get_game_x_offset(), y0 = game->get_game_y_offset();
	buf.assign(U6FlightPicture::SIZE, 0);
	for(int y = 8; y <= 0xA7; y++) // (no picture reaches further: 0x37A0F)
		for(int x = 8; x <= 0xA7; x++)
		{
			const int c = screen->u6_index_at(x0 + x, y0 + y);
			if(c < 0) { buf.clear(); return false; }
			buf[y * U6FlightPicture::W + x] = (uint8)c;
		}
	return true;
}

bool MapWindow::u6_flight_begin()
{
	u6_flight_drawn = false; u6_flight_back.clear();
	return game->is_orig_style() && u6_flight_take(u6_flight_seen);
}

bool MapWindow::u6_flight_buffer(std::vector<uint8> &buf, bool good)
{
	u6_flight_screen.swap(u6_flight_seen); u6_flight_seen.clear();
	if(u6_flight_screen.empty()) return false;
	const bool ok = good && u6_flight_drawn;
	if(ok) { buf = u6_flight_back.empty() ? u6_flight_screen : u6_flight_back; u6_flight_blit(); } // (the view's lists give the squares anyway)
	else game->get_screen()->update(); // the frame held back
	u6_flight_back.clear();
	return ok;
}

void MapWindow::u6_flight_blit()
{
	screen->blit(game->get_game_x_offset() + 8, game->get_game_y_offset() + 8, &u6_flight_screen[8 * U6FlightPicture::W + 8], 8, 160, 160, U6FlightPicture::W, false);
}

void MapWindow::u6_flight_show(const uint8 *buf, const int r[4])
{
	if(u6_flight_screen.empty()) return;
	for(int y = r[2]; y <= r[3]; y++)
		memcpy(&u6_flight_screen[y * U6FlightPicture::W + r[0]], buf + y * U6FlightPicture::W + r[0], r[1] - r[0] + 1);
	u6_flight_blit();
	screen->update();
}

void MapWindow::u6_effect_frame_begin()
{
	U6ObjListBridge::get()->effects_frame_begin();
	if(!U6ObjListBridge::get()->active() && !U6ObjListBridge::get()->effect_busy())
	{ u6_normal_rain_owned=false; u6_normal_rain=U6HitRainFrame(); }
}

void MapWindow::u6_quake_snapshot(std::vector<unsigned char> &pixels, SDL_Rect &rect)
{
	rect=area;
	if(rect.w<=16 || rect.h<=16) return;
	rect.x+=8; rect.y+=8; rect.w-=16; rect.h-=16;
	Screen *s=game->get_screen();
	if(rect.x<1 || rect.y<1 || rect.x+rect.w>=s->get_width() || rect.y+rect.h>=s->get_height()) return;
	try { pixels.resize((size_t)rect.w*rect.h*4); } catch(const std::bad_alloc &) { return; }
	s->copy_area(&rect,&pixels[0]);
}

void MapWindow::u6_quake_offset(const std::vector<unsigned char> &pixels, SDL_Rect rect, uint16 x, uint16 y)
{
	if(pixels.empty()) return; // output-only allocation/geometry failure
	Screen *s=game->get_screen();
	int dx=(int)x-16,dy=(int)y-16;
	if(rect.x+dx<0 || rect.y+dy<0 || rect.x+dx+rect.w>s->get_width() || rect.y+dy+rect.h>s->get_height()) return;
	rect.x+=dx; rect.y+=dy;
	s->restore_area(const_cast<unsigned char *>(&pixels[0]),&rect,NULL,NULL,false);
	s->update(); // no GUI callbacks, native map movement, rain sample or timer RNG
}

void MapWindow::random_rain_point(uint16 &x, uint16 &y)
{
	if(game->get_game_type() == NUVIE_GAME_U6 && game->is_orig_style()) {
		x = area.x + 8 + NUVIE_RAND()%160; // rand(8..0xA7) inclusive
		y = area.y + 8 + NUVIE_RAND()%160;
	} else if(game->is_orig_style()) {
		x = area.x + NUVIE_RAND()%((win_width-1)*16-2) + 8;
		y = area.y + NUVIE_RAND()%((win_height-1)*16-2) + 8;
	} else {
		if(game->is_original_plus_cutoff_map())
			x = game->get_game_x_offset() + NUVIE_RAND()%(game->get_game_width() - border_width - 2);
		else
			x = game->get_game_x_offset() + NUVIE_RAND()%(game->get_game_width() - 2);
		y = game->get_game_y_offset() + NUVIE_RAND()%(game->get_game_height() - 2);
	}
}

bool MapWindow::u6_rain_points(std::vector<std::pair<int,int> > &out) const
{
	const U6HitRainFrame *frame = !u6_hit_rain_frames.empty() ? &u6_hit_rain_frames.back() : &u6_normal_rain;
	if(!frame->sampled) return false;
	for(size_t i = 0; i < frame->points.size(); i++)
		out.push_back(std::make_pair((int)frame->points[i].x - game->get_game_x_offset(), (int)frame->points[i].y - game->get_game_y_offset()));
	return true;
}

void MapWindow::drawRainIfAny()
{
	if(!u6_hit_rain_frames.empty() || u6_normal_rain_owned || game->get_clock()->get_timer(GAMECLOCK_TIMER_U6_STORM) != 0) //FIXME u6 specific.
		drawRain();
}

bool MapWindow::u6_over_light()
{
	return game->get_game_type() == NUVIE_GAME_U6 && game->is_orig_style();
}

/* [U6 orig] plan 126 3-B: 0x37CBD copies the square around its missile from a picture without the cursor (0x1297E(0)): the
 * cursor's pixels in it are gone from the screen until the flight's end (0x12C6C). x..y1: one square around all its missiles, on
 * the map window. */
/* [U6 orig] plan 127: 0x37CBD puts the flying tile on a picture that has its rain already, then 0x37BBB draws the foreground tiles and the
 * black cells of the square again: none of these pixels keeps a drop. x, y in the window; the square of a tile, then drawTopTile's marks */
void MapWindow::u6_flight_dry(const unsigned char *data, int x, int y)
{
	const int w = win_width * 16, h = win_height * 16;
	if(!u6_over_light())
		return;
	u6_dry.resize(w * h, 0);
	for(int r = 0; r < 16; r++) for(int c = 0; c < 16; c++)
		if(x + c >= 0 && x + c < w && y + r >= 0 && y + r < h)
			u6_dry[(y + r) * w + x + c] |= data[r * 16 + c] != 0xff ? 3 : 1;
}

void MapWindow::u6_flight_rect(int x, int y, int x1, int y1)
{
	const int w = win_width * 16, h = win_height * 16;
	if(!u6_over_light())
		return;
	u6_dry.resize(w * h, 0);
	for(int r = std::max(y, 0); r < std::min(y1, h); r++) for(int c = std::max(x, 0); c < std::min(x1, w); c++)
		u6_dry[r * w + c] |= 1;
}

void MapWindow::u6_flight_over(int x, int y, int x1, int y1)
{
	if(!show_cursor || !u6_over_light())
		return;
	for(int r = 0; r < 16; r++) for(int c = 0; c < 16; c++)
	{
		const int px = cursor_x * 16 + c, py = cursor_y * 16 + r;
		if(px >= x && px <= x1 && py >= y && py <= y1)
			u6_cursor_gone[r] |= 1 << c;
	}
}

void MapWindow::drawCursors(SDL_Rect &clip_rect)
{
 if(show_cursor)
  {
   unsigned char left[256];
   for(int i = 0; i < 256; i++)
     left[i] = (u6_cursor_gone[i / 16] >> (i % 16)) & 1 ? 0xff : cursor_tile->data[i];
   screen->blit(area.x+cursor_x*16,area.y+cursor_y*16,left,8,16,16,16,true,&clip_rect);
  }

 if(u6_cross && !show_cursor && !show_use_cursor && u6_screen_n != 0)
   screen->blit(area.x+((win_width-1-map_center_xoff)/2+u6_cross_cx-5)*16,area.y+((win_height-1)/2+u6_cross_cy-5)*16,(unsigned char *)cursor_tile->data,8,16,16,16,true,&clip_rect);

 if(show_use_cursor)
  {
   screen->blit(area.x+cursor_x*16,area.y+cursor_y*16,(unsigned char *)use_tile->data,8,16,16,16,true,&clip_rect);
  }
}

void MapWindow::drawRain()
{
	// [U6 orig] 0x1297E:46-57: while it rains, 100 pixels per frame at rand(8..0xA7) on both axes (the visible
	// [U6 orig] 160x160 view), drawn with driver fn 9 in XOR mode with colour 8 (U6MCGA.DRV 0x2A82; the
	// [U6 orig] caller sets the driver's XOR flag data+0xC and back-buffer flag data+0xF). The other UI styles
	// [U6 orig] keep the same density of one pixel per 256.
	int c;
	const U6HitRainFrame *frame = !u6_hit_rain_frames.empty() ? &u6_hit_rain_frames.back()
	    : (u6_normal_rain_owned || U6ObjListBridge::get()->effects_owns_idle() ? &u6_normal_rain : NULL);
	if(frame)
	{
		if(!frame->sampled) return; // a render before the original screen callback consumes no rain RNG
		c = frame->points.size();
	}
	else if(game->get_game_type() == NUVIE_GAME_U6 && game->is_orig_style())
	{
		U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_STORM); // plan 113s S3c-1: 0x12A5B
		c = 100;
		U6DrvBlock::flag(U6DrvBlock::XOR); U6DrvBlock::flag(U6DrvBlock::BACK); // plan 115a
	}
	else if(game->is_orig_style())
		c = win_width * win_height;
	else if(game->is_original_plus_cutoff_map())
		c = ((game->get_game_width() - border_width) * game->get_game_height())/256;
	else
		c = (game->get_game_width() * game->get_game_height())/256;
	for(int i=0;i<c;i++)
	{
		uint16 x;
		uint16 y;
		if(frame) { x = frame->points[i].x; y = frame->points[i].y; }
		else random_rain_point(x,y);
		if(U6DrvBlock::on()) continue; // [U6 orig] plan 115a: plotted on the screen, under the map's copy

		if(game->get_game_type() == NUVIE_GAME_U6)
		{
			const int wx = x - area.x, wy = y - area.y;
			if(!u6_dry.empty() && wx >= 0 && wy >= 0 && wx < win_width * 16 && wy < win_height * 16)
			{
				const uint8 dry = u6_dry[wy * win_width * 16 + wx];
				if((dry & 2) || ((dry & 1) && tile_is_black(cur_x + wx / 16, cur_y + wy / 16)))
					continue; // plan 127
			}
			screen->xor_pixel_index(8, x, y); // [U6 orig] black -> 8 (dark grey), other colours shift by 8
			continue;
		}
		screen->put_pixel(118, x, y);
		screen->put_pixel(118, x+1, y+1);
		screen->put_pixel(0, x+2, y+2);
	}
}

void MapWindow::AddMapTileToVisibleList(uint16 tile_num, uint16 x, uint16 y)
{
  if(x >= TMP_MAP_BORDER &&
      y >= TMP_MAP_BORDER &&
      x < tmp_map_width - TMP_MAP_BORDER &&
      y < tmp_map_height - TMP_MAP_BORDER) {
    TileInfo ti;
    ti.t = tile_manager->get_tile(tile_num);
    ti.x = (uint16)(x - TMP_MAP_BORDER);
    ti.y = (uint16)(y - TMP_MAP_BORDER);
    m_ViewableMapTiles.push_back(ti);
  }
}

void MapWindow::drawGrid()
{
	for(uint16 i=0;i<win_height;i++)
	  {
	   for(uint16 j=0;j<win_width;j++)
	     {
		   screen->blit(area.x + (j*16) - cur_x_add, area.y + (i*16) - cur_y_add, (unsigned char *)grid_tile.data, 8, 16, 16, 16, true);
	     }
	  }
}

void MapWindow::generateTmpMap()
{
 const unsigned char *map_ptr;
 uint16 pitch;
 uint16 x, y;
 Tile *tile;

 m_ViewableMapTiles.clear();

 map_ptr = game_type == NUVIE_GAME_U6 && (cur_level == 0xF || cur_level == 0xFFFF)
     ? map->u6_word_map(cur_level) : map->get_map_data(cur_level);
 pitch = map->get_width(cur_level);
 if(!map_ptr)
 {
   memset(tmp_map_buf, 0, tmp_map_width * tmp_map_height * sizeof(uint16));
   roof_display = ROOF_DISPLAY_NORMAL;
   return;
 }

  if (enable_blacking == false) {
    uint16 *ptr = tmp_map_buf;
    for (y = 0; y < tmp_map_height; y++) {
      for (x = 0; x < tmp_map_width; x++) {
        uint16 x1 = cur_x + x - TMP_MAP_BORDER;
        uint16 y1 = cur_y + y - TMP_MAP_BORDER;
        WRAP_COORD(x1, cur_level);
        WRAP_COORD(y1, cur_level);
        *ptr = map_ptr[y1 * pitch + x1];
        AddMapTileToVisibleList(*ptr, x, y);

        ptr++;
      }
    }
    return;
  }

 roof_display = ROOF_DISPLAY_NORMAL;

 memset(tmp_map_buf, 0, tmp_map_width * tmp_map_height * sizeof(uint16));
 tmp_map_visited.assign(size_t(tmp_map_width) * tmp_map_height, 0);

 if(freeze_blacking_location == false)
  {
   x = cur_x + ((win_width - 1 - map_center_xoff) / 2);
   y = cur_y + ((win_height - 1) / 2);
  }
 else // SB-X
  {
   x = last_boundary_fill_x;
   y = last_boundary_fill_y;
  }
 
 WRAP_COORD(x,cur_level);
 WRAP_COORD(y,cur_level);
 
 //This is for U6. Sherry needs to pass through walls
 //We shift the boundary fill start location off the wall tile so it flood
 //fills correctly. We move east for vertical wall tiles and south for
 //horizontal wall tiles. 
 if(game_type == NUVIE_GAME_U6 && obj_manager->is_boundary(x,y,cur_level))
  {
   tile = obj_manager->get_obj_tile(x, y, cur_level, false);
   if(tile && (tile->flags1 & TILEFLAG_WALL_MASK) == (TILEFLAG_WALL_NORTH | TILEFLAG_WALL_SOUTH))
     x = WRAPPED_COORD(x + 1, cur_level);
   else
     y = WRAPPED_COORD(y + 1, cur_level);
  }
 last_boundary_fill_x = x; last_boundary_fill_y = y;
 boundaryFill(map_ptr, pitch, x, y);

 reshapeBoundary();

 if(roof_mode && floorTilesVisible())
	roof_display = ROOF_DISPLAY_OFF; // hide roof if a building's floor is showing.
}

void MapWindow::boundaryFill(const unsigned char *map_ptr, uint16 pitch, uint16 x, uint16 y)
{
 unsigned char current;
 uint16 *ptr;
 uint16 pos;
 uint16 tmp_x, tmp_y;
 uint16 p_cur_x, p_cur_y; //wrapped cur_x - 1 and wrapped cur_y - 1
 
 p_cur_x = WRAPPED_COORD(cur_x - TMP_MAP_BORDER,cur_level);
 p_cur_y = WRAPPED_COORD(cur_y - TMP_MAP_BORDER,cur_level);
	
 if(x == WRAPPED_COORD(p_cur_x - 1, cur_level) || x == WRAPPED_COORD(p_cur_x + tmp_map_width, cur_level))
   return;

 if(y == WRAPPED_COORD(p_cur_y - 1, cur_level) || y == WRAPPED_COORD(p_cur_y + tmp_map_height, cur_level))
   return;
 
 if(p_cur_y > y)
	 tmp_y = pitch - p_cur_y + y;
 else
	 tmp_y = y - p_cur_y;
 
 pos = tmp_y * tmp_map_width;

  if (p_cur_x > x)
    tmp_x = pitch - p_cur_x + x;
  else
    tmp_x = x - p_cur_x;

  pos += tmp_x;

 ptr = &tmp_map_buf[pos];

 if(tmp_map_visited[pos])
   return;
 tmp_map_visited[pos] = 1;

 current = map_ptr[y * pitch + x];

 *ptr = (uint16)current;

  AddMapTileToVisibleList(current, tmp_x, tmp_y);

 // Use the same projected atlas throughout this flood fill. A fresh atlas at
 // every node would be costly and get_map_data(F) intentionally stays guarded.
 bool boundary = x_ray_view <= X_RAY_OFF && (game_type == NUVIE_GAME_U6 && (cur_level == 0xF || cur_level == 0xFFFF)
     ? map->is_boundary_tile(current,x,y,cur_level) : map->is_boundary(x,y,cur_level));
 if(boundary) //hit the boundary wall tiles
  {
   if(boundaryLookThroughWindow(*ptr, x, y) == false)
      return;
   else
	   roof_display = ROOF_DISPLAY_OFF; //hide roof tiles if player is looking through window.
  }


 uint16 xp1,xm1;
 uint16 yp1,ym1;
 
 xp1 = WRAPPED_COORD(x+1,cur_level);
 xm1 = WRAPPED_COORD(x-1,cur_level);

 yp1 = WRAPPED_COORD(y+1,cur_level);
 ym1 = WRAPPED_COORD(y-1,cur_level);
 
 boundaryFill(map_ptr, pitch, xp1,   y);
 boundaryFill(map_ptr, pitch,   x, yp1);
 boundaryFill(map_ptr, pitch, xp1, yp1);
 boundaryFill(map_ptr, pitch, xm1, ym1);
 boundaryFill(map_ptr, pitch, xm1,   y);
 boundaryFill(map_ptr, pitch,   x, ym1);
 boundaryFill(map_ptr, pitch, xp1, ym1);
 boundaryFill(map_ptr, pitch, xm1, yp1);


 return;
}

bool MapWindow::floorTilesVisible()
{
	Actor *actor;
	 uint16 a_x, a_y;
	 uint8 a_z;
	actor = actor_manager->get_player();
	if(!actor)
		return false;
	 actor->get_location(&a_x,&a_y,&a_z);
	 uint16 cX = WRAPPED_COORD(a_x-1, cur_level), eX = WRAPPED_COORD(a_x+2, cur_level);
	 uint16 cY = WRAPPED_COORD(a_y-1, cur_level), eY = WRAPPED_COORD(a_y+2, cur_level);

	 for(;cY != eY;)
	 {
		 for(;cX != eX;)
		 {
			 if(map->has_roof(cX,cY,cur_level) && !map->is_boundary(cX,cY,cur_level))
			 {
				 Tile *t = obj_manager->get_obj_tile(cX,cY, cur_level, false);
				 if(t && (t->flags1&TILEFLAG_WALL))
					 return true;
			 }
			 cX = WRAPPED_COORD(cX+1, cur_level);
		 }
		 cX = WRAPPED_COORD(a_x-1, cur_level);
		 cY = WRAPPED_COORD(cY+1, cur_level);
	 }

 return false;
}

bool MapWindow::boundaryLookThroughWindow(uint16 tile_num, uint16 x, uint16 y)
{
 Tile *tile;
 Actor *actor;
 uint16 a_x, a_y;
 uint8 a_z;
 Obj  *obj;

 tile = tile_manager->get_tile(tile_num);
 if(!(tile->flags2 & TILEFLAG_WINDOW))
   {
    obj = obj_manager->get_objBasedAt(x,y,cur_level,true);
    if(obj) //check for a windowed object.
      {
       tile = tile_manager->get_tile(obj_manager->get_obj_tile_num(obj->obj_n)+obj->frame_n);
       if(!(tile->flags2 & TILEFLAG_WINDOW))
          return false;
      }
    else
       return false;
   }

 actor = actor_manager->get_player();
 actor->get_location(&a_x,&a_y,&a_z);

 if(a_x == x)
   {
    if(a_y == WRAPPED_COORD(y - 1,cur_level) || a_y == WRAPPED_COORD(y + 1,cur_level))
      return true;
   }

 if(a_y == y)
   {
    if(a_x == WRAPPED_COORD(x - 1,cur_level) || a_x == WRAPPED_COORD(x + 1,cur_level))
       return true;
   }

 return false;
}

//reshape walls based on new blacked out areas.

void MapWindow::reshapeBoundary()
{
 uint16 x,y;
 uint8 flag, original_flag;
 Tile *tile;

 for(y=1;y < tmp_map_height-1;y++)
   {
    for(x=1;x < tmp_map_width-1;x++)
      {
       if(tmpBufTileIsBoundary(x,y))
         {
          tile = tile_manager->get_tile(tmp_map_buf[y*tmp_map_width + x]);

          if((tile->tile_num >= 140 && tile->tile_num <= 187)) //main U6 wall tiles FIX for WOU games
            {
             flag = 0;
             original_flag = tile->flags1 & TILEFLAG_WALL_MASK;
            }
          else
            continue;

          //generate the required wall flags
          if(tmpBufTileIsWall(x, y-1, NUVIE_DIR_N))
            flag |= TILEFLAG_WALL_NORTH;
          if(tmpBufTileIsWall(x+1, y, NUVIE_DIR_E))
            flag |= TILEFLAG_WALL_EAST;
          if(tmpBufTileIsWall(x, y+1, NUVIE_DIR_S))
            flag |= TILEFLAG_WALL_SOUTH;
          if(tmpBufTileIsWall(x-1, y, NUVIE_DIR_W))
            flag |= TILEFLAG_WALL_WEST;

          //we want to keep existing tile if it is pointing to non-wall tiles which are not blacked
          //this is used to support cookfire walls which aren't considered walls in tileflags.
          
          if(tmpBufTileIsBlack(x,y-1) == false && (original_flag & TILEFLAG_WALL_NORTH))
            flag |= TILEFLAG_WALL_NORTH;
          if(tmpBufTileIsBlack(x+1,y) == false && (original_flag & TILEFLAG_WALL_EAST))
            flag |= TILEFLAG_WALL_EAST;
          if(tmpBufTileIsBlack(x,y+1) == false && (original_flag & TILEFLAG_WALL_SOUTH))
            flag |= TILEFLAG_WALL_SOUTH;
          if(tmpBufTileIsBlack(x-1,y) == false && (original_flag & TILEFLAG_WALL_WEST))
            flag |= TILEFLAG_WALL_WEST;

          if(flag == 0) //isolated border tiles
            continue;

          if(flag == 48) // 0011 top right corner
            {
             if(tmpBufTileIsBlack(x,y-1) && tmpBufTileIsBlack(x+1,y)) //replace with blacked corner tile
               {
                //Oh dear! this is evil. FIX
                tmp_map_buf[y*tmp_map_width + x] = 266 + 2 * (((tile->tile_num - tile->tile_num % 16) - 140) / 16);
                continue;
               }
            }

          if(flag == 192) // 1100 bottom left corner
            {
             if(tmpBufTileIsBlack(x,y+1) && tmpBufTileIsBlack(x-1,y)) //replace with blacked corner tile
               {
                //Oh dear! this is evil. FIX
                tmp_map_buf[y*tmp_map_width + x] = 266 + 1 + 2 * (((tile->tile_num - tile->tile_num % 16) - 140) / 16);
                continue;
               }
            }

          if((tile->flags1 & TILEFLAG_WALL_MASK) == flag) // complete match no work needed
            continue;

          // Look for a suitable tile to transform into

        // ERIC 05/03/05 flag |= TILEFLAG_WALL_NORTH | TILEFLAG_WALL_WEST;

          if(((tile->flags1) & TILEFLAG_WALL_MASK) > flag && flag != 144) // 1001 _| corner
            {
             //flag |= TILEFLAG_WALL_NORTH | TILEFLAG_WALL_WEST;
             for(;((tile->flags1 ) & TILEFLAG_WALL_MASK) != flag && (tile->flags1 & TILEFLAG_WALL_MASK);)
               tile = tile_manager->get_tile(tile->tile_num - 1);
            }
          else
            {
             //flag |= TILEFLAG_WALL_NORTH | TILEFLAG_WALL_WEST;
             for(;((tile->flags1 ) & TILEFLAG_WALL_MASK) != flag && (tile->flags1 & TILEFLAG_WALL_MASK);)
               tile = tile_manager->get_tile(tile->tile_num + 1);
            }

          if((tile->flags1 & TILEFLAG_WALL_MASK) == flag)
             tmp_map_buf[y*tmp_map_width + x] = tile->tile_num;
         }
      }
   }
}

inline bool MapWindow::tmpBufTileIsBlack(uint16 x, uint16 y)
{
 if(tmp_map_buf[y*tmp_map_width + x] == 0)
   return true;

 return false;
}

bool MapWindow::tmpBufTileIsBoundary(uint16 x, uint16 y)
{
 uint16 tile_num;
 Tile *tile;

 tile_num = tmp_map_buf[y*tmp_map_width + x];

 if(tile_num == 0)
   return false;

 tile = tile_manager->get_tile(tile_num);

 if(tile->boundary)
   return true;

 if(obj_manager->is_boundary(WRAPPED_COORD(cur_x-TMP_MAP_BORDER+x, cur_level), WRAPPED_COORD(cur_y-TMP_MAP_BORDER+y, cur_level), cur_level))
   return true;

 return false;
}

bool MapWindow::tmpBufTileIsWall(uint16 x, uint16 y, uint8 direction)
{
 uint16 tile_num;
 Tile *tile;
 uint8 mask = 0;
  
 tile_num = tmp_map_buf[y*tmp_map_width + x];

 if(tile_num == 0)
   return false;

 switch(direction)
 {
  case NUVIE_DIR_N : mask = TILEFLAG_WALL_SOUTH; break;
  case NUVIE_DIR_S : mask = TILEFLAG_WALL_NORTH; break;
  case NUVIE_DIR_E : mask = TILEFLAG_WALL_WEST; break;
  case NUVIE_DIR_W : mask = TILEFLAG_WALL_EAST; break;
 }

 tile = tile_manager->get_tile(tile_num);

 if(tile->flags1 & TILEFLAG_WALL)
   {
    if(tile->flags1 & mask)
      return true;
   }
   
// if(obj_manager->is_boundary(cur_x-1+x, cur_y-1+y, cur_level))
//  return true;

 tile = obj_manager->get_obj_tile(WRAPPED_COORD(cur_x-TMP_MAP_BORDER+x, cur_level), WRAPPED_COORD(cur_y-TMP_MAP_BORDER+y, cur_level), cur_level, false);
 if(tile != NULL)
   {
    if(tile->flags2 & TILEFLAG_BOUNDARY)
     {
      if(tile->flags1 & mask)
        return true;
     }
   }

 return false;
}

/* Returns MSG_SUCCESS if the obj can be dropped or moved by the actor at world coordinates x,y or an error msg.
 * There must be a direct path between the actor to the obj and also between the obj and destination.
 * Objs that can't be picked up will be blocked actors and unpassable areas. (z is always cur_level)
 */
CanDropOrMoveMsg MapWindow::can_drop_or_move_obj(uint16 x, uint16 y, Actor *actor, Obj *obj)
{
    bool in_inventory = obj->is_in_inventory();
    if(!in_inventory && obj->x == x && obj->y == y)
        return MSG_NOT_POSSIBLE;
    if(game->using_hackmove())
        return MSG_SUCCESS;

    if(tile_is_black(x, y, obj))
    {
            if(tile_is_black(x, y))
                return MSG_NOT_POSSIBLE;
            else
                return MSG_BLOCKED;
    }
    MapCoord actor_loc = actor->get_location();
    if(actor_manager->get_actor(x, y, actor_loc.z))
        return MSG_NOT_POSSIBLE;

    Obj *dest_obj = NULL;
    if(game_type == NUVIE_GAME_U6)
    {
      dest_obj = obj_manager->get_obj(x, y, actor_loc.z); //FIXME this might not be right. We might want to exclude obj.
    }
    else
    {
      dest_obj = obj_manager->get_obj(x, y, actor_loc.z, OBJ_SEARCH_TOP, OBJ_EXCLUDE_IGNORED, obj);
    }

    bool can_go_in_water = (game_type == NUVIE_GAME_U6
                            && (obj->obj_n == OBJ_U6_SKIFF || obj->obj_n == OBJ_U6_RAFT));
    if(can_go_in_water && dest_obj) // it is drawn underneath so only allow on hackmove
        return MSG_NOT_POSSIBLE;

    LineTestResult lt;
    MapCoord target_loc(x,y, actor_loc.z);
    MapCoord obj_loc(obj->x,obj->y, actor_loc.z);

    if(in_inventory && !obj->get_actor_holding_obj()->is_onscreen()
       && obj->get_actor_holding_obj()->get_location().distance(target_loc) > 5)
        return MSG_OUT_OF_RANGE;

    if(get_interface() == INTERFACE_IGNORE_BLOCK && map->can_put_obj(x, y, cur_level))
       return MSG_SUCCESS;

    if(actor_loc.distance(target_loc) > 5 && get_interface() == INTERFACE_NORMAL)
        return MSG_OUT_OF_RANGE;

    uint8 lt_flags;
    lt_flags = (game_type == NUVIE_GAME_U6) ? LT_HitMissileBoundary : 0; //FIXME this probably isn't quite right for MD/SE
    if(map->lineTest(actor_loc.x, actor_loc.y, x, y, actor_loc.z, lt_flags, lt, 0, obj))
    {
        MapCoord hit_loc = MapCoord(lt.hit_x, lt.hit_y, lt.hit_level);
        if(obj_loc.distance(target_loc) != 1 || hit_loc.distance(target_loc) != 1)
        {
            if(lt.hitObj && target_loc == hit_loc)
            {
                if(obj_manager->can_store_obj(lt.hitObj, obj)) //if we are moving onto a container.
                    return MSG_SUCCESS;
            }
            return MSG_BLOCKED;
        }
        // trying to push object one tile away from actor
        if(map->lineTest(obj->x, obj->y, x, y, actor_loc.z, lt_flags, lt, 0, obj))
        {
            if(lt.hitObj)
            {
                if(obj_manager->can_store_obj(lt.hitObj, obj)) //if we are moving onto a container.
                    return MSG_SUCCESS;
/*                else // I don't think these are needed
                {
                    // We can place an object on a bench or table. Or on any other object if
                    // the object is passable and not on a boundary.

                    Tile *obj_tile = obj_manager->get_obj_tile(lt.hitObj->obj_n, lt.hitObj->frame_n);
                    if(!obj_tile) // shouldn't happen
                        return MSG_NO_TILE;
                    if((obj_tile->flags3 & TILEFLAG_CAN_PLACE_ONTOP)
                       || (obj_tile->passable && !map->is_boundary(lt.hit_x, lt.hit_y, lt.hit_level)) )
                        return MSG_SUCCESS;
                }*/
            }
            return MSG_BLOCKED;
        }
    }
    Tile *tile;
    if(dest_obj)
        tile = obj_manager->get_obj_tile(dest_obj->obj_n, dest_obj->frame_n);
    else
        tile = map->get_tile(x, y, actor_loc.z);

    if(!tile) // shouldn't happen
        return MSG_NO_TILE;

    if((can_go_in_water || !map->is_water(x, y, actor_loc.z))
       && ((tile->flags3 & TILEFLAG_CAN_PLACE_ONTOP)
       || (tile->passable && !map->is_boundary(x, y, actor_loc.z))))
        return MSG_SUCCESS;

    return MSG_NOT_POSSIBLE;
}

void MapWindow::display_can_drop_or_move_msg(CanDropOrMoveMsg msg, string msg_text)
{
	if(msg == MSG_NOT_POSSIBLE)
		msg_text += "Not possible\n";
	else if(msg == MSG_BLOCKED)
		msg_text += "Blocked\n";
	else if(msg == MSG_OUT_OF_RANGE)
		msg_text += "Out of range\n";
/*	else if(msg == MSG_NO_TILE) // shouldn't be needed now that blacked out areas are checked first
		msg_text += "ERROR: No tile. Report me\n";*/
	game->get_scroll()->display_string(msg_text);
}

bool MapWindow::can_get_obj(Actor *actor, Obj *obj)
{
	if(!obj)
		return false;
	if(get_interface() == INTERFACE_IGNORE_BLOCK)
		return true;
	if(obj->is_in_inventory())
		return false;
	if(obj->is_in_container())
		obj = obj->get_container_obj(true);

	if(actor->get_z() != obj->z)
		return false;

    LineTestResult lt;
    if(map->lineTest(actor->get_x(), actor->get_y(), obj->x, obj->y, obj->z, LT_HitUnpassable, lt, 0, obj))
    {
        // Skip Check for SE Tile Objects - We are actually using the blocking item/tree
        Script *script = game->get_script();
        if (game_type != NUVIE_GAME_SE || !script->call_is_tile_object(obj->obj_n))
        {
            return false;
        }
    }

	if(game_type == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_SECRET_DOOR)
		return true;
	return !blocked_by_wall(actor, obj);
}

/*
 * Check to make sure the obj isn't on the other side of a wall or trying to push through it.
 * The original engine didn't bother to check.
 */
bool MapWindow::blocked_by_wall(Actor *actor, Obj *obj)
{
	if(game_type == NUVIE_GAME_U6 && obj->x == 282 && obj->y == 438 && cur_level == 0) // HACK for buggy location
		return false;
	Tile *tile = map->get_tile(obj->x, obj->y, cur_level);
	if(!tile) return true; // a displayed word layer need not have native object-interaction support
	if(((tile->flags1 & TILEFLAG_WALL) && !game->get_usecode()->is_door(obj))
       && (((tile->flags1 & TILEFLAG_WALL_MASK) == 208 && actor->get_y() < obj->y) // can't get items that are south
	   || ((tile->flags1 & TILEFLAG_WALL_MASK) == 176 && actor->get_x() < obj->x) // can't get items that are east
	   || ((tile->flags1 & TILEFLAG_WALL_MASK) == 240 // northwest corner - used in SE (not sure if used in other games)
	       && (actor->get_y() < obj->y || actor->get_x() < obj->x))))
		return true;

	return false;
}

bool MapWindow::drag_accept_drop(int x, int y, int message, void *data)
{
 DEBUG(0,LEVEL_DEBUGGING,"MapWindow::drag_accept_drop()\n");
 uint16 map_width;

 x -= area.x;
 y -= area.y;

 x /= 16;
 y /= 16;

 GUI::get_gui()->force_full_redraw();

 if(message == GUI_DRAG_OBJ)
   {
    map_width = map->get_width(cur_level);
    x = (cur_x + x) % map_width;
    y = (cur_y + y) % map_width;

    Obj *obj = (Obj *)data;
    Actor *p = actor_manager->get_player();
    Actor *target_actor = map->get_actor(x, y, cur_level);
    // [U6 orig] an object held by a party member dropped on an actor: Move to that actor (Event::u6_drag_actor,
    // plan 28 22), before nuvie's checks here run anything (can_move_obj_between_actors may call actor_get_obj);
    // aboard a vehicle the Move itself refuses ("Move-Not while aboard ship!", 0x141F7)
    // ... and on a square without an actor: the Drop command with that square (Event::u6_drag_map, plan 28 23)
    {
        U6DragResult u6drag = target_actor ? game->get_event()->u6_drag_target_check(obj, target_actor) // plan 34
                                           : game->get_event()->u6_drag_map_check(obj);
        if(u6drag == U6DRAG_REFUSED)
            return false;
        if(u6drag == U6DRAG_DONE)
            return true;
        // [U6 orig] a map object on a square without an actor: the Move command (Event::u6_drag_map_obj, plan 33)
        if(!target_actor)
        {
            u6drag = game->get_event()->u6_drag_map_obj_check(obj);
            if(u6drag == U6DRAG_REFUSED)
                return false;
            if(u6drag == U6DRAG_DONE)
                return true;
        }
    }
    if(game->get_player()->is_in_vehicle() && !game->using_hackmove())
    {
        game->get_event()->display_not_aboard_vehicle();
        return false;
    }

    if(obj->is_in_inventory() == false) //obj on map.
    {
    	if(can_get_obj(p, obj))  //make sure there is a clear line from player to object
    	{
    		if(target_actor)
    		{
    			game->get_event()->display_move_text(target_actor, obj);

    			if(target_actor == p || (target_actor->is_in_party()))
    			{
					if(obj_manager->obj_is_damaging(obj, p))
					{
						game->get_player()->subtract_movement_points(3);
						return false;
					}
    				if((!game->get_usecode()->has_getcode(obj) || game->get_usecode()->get_obj(obj, target_actor))
    				   && game->get_event()->can_move_obj_between_actors(obj, p, target_actor))
    					return true;
    				else
    				{
    					game->get_scroll()->message("\n\n");
    					return false;
    				}
    			}
				else
				{
					game->get_scroll()->display_string("\n\nOnly within the party!");
					game->get_scroll()->message("\n\n");
					return false;
				}
    		}
    		else
    			return true;
    	}
    }
    else
    {
		if(game->get_usecode()->cannot_unready(obj))
		{
			game->get_event()->unready(obj);
			return false;
		}
		if(target_actor)
		{
			Actor *owner = obj->get_actor_holding_obj();
			game->get_event()->display_move_text(target_actor, obj);

			if(game->get_event()->can_move_obj_between_actors(obj, owner, target_actor) == false)
			{
				game->get_scroll()->message("\n\n");
				return false;
			}
			else
				return true;
		}
		else
			return true; //throw on ground
    }
	game->get_scroll()->display_string("Move-");
	game->get_scroll()->display_string(obj_manager->look_obj(obj)); // getting obj name
	game->get_scroll()->display_string("\nto ");
	game->get_scroll()->display_string(get_direction_name(x - obj->x ,  y - obj->y));
	game->get_scroll()->message(".\n\nCan't reach it\n\n");
  }

 return false;
}

void MapWindow::drag_perform_drop(int x, int y, int message, void *data)
{
    DEBUG(0,LEVEL_DEBUGGING,"MapWindow::drag_perform_drop()\n");
    Event *event = game->get_event();
    uint16 map_width = map->get_width(cur_level);

    x -= area.x;
    y -= area.y;
    event->u6_note_cursor((sint16)x, (sint16)y); // [U6 orig] the drop press: ds:B6A3/B6A5 (plan 102b)

    if(message == GUI_DRAG_OBJ)
    {
        // the drop pixel inside its square, as the square below is taken (plan 37: the Move's press direction)
        uint8 sub_x = (uint8)(((x % 16) + 16) % 16), sub_y = (uint8)(((y % 16) + 16) % 16);
        x = (cur_x + x / 16) % map_width;
        y = (cur_y + y / 16) % map_width;
        Obj *obj = (Obj *)data;

        Actor *u6a = map->get_actor(x, y, cur_level);
        if(u6a && event->u6_drag_actor(obj, u6a) != U6DRAG_LEGACY)
            return;
        if(!u6a && event->u6_drag_map(obj, x, y, cur_level) != U6DRAG_LEGACY)
            return;
        if(!u6a && event->u6_drag_map_obj(obj, x, y, cur_level, sub_x, sub_y) != U6DRAG_LEGACY)
            return;
        if(obj->obj_n == OBJ_U6_LOCK_PICK && game_type == NUVIE_GAME_U6)
        	game->get_usecode()->search_container(obj, false);
        Actor *a = map->get_actor(x, y, cur_level);
        if(a && (a->is_in_party() || a == actor_manager->get_player()))
        {
         	if(a == actor_manager->get_player()) // get
        		game->get_player()->subtract_movement_points(3);
        	else // get plus move
        		game->get_player()->subtract_movement_points(8);
        	obj_manager->moveto_inventory(obj, a);
        	game->get_scroll()->message("\n\n");
        }
        else
        {
            if(!obj->is_in_inventory() && !obj->is_in_container()) // !need is_in_container to exclude container gumps
            {
                move_on_drop(obj); // no longer determines whether to drop or move but can call usecode
                event->newAction(PUSH_MODE);
                if(event->get_mode() != INPUT_MODE) // refused (U6 aboard a vehicle, 0x141F7)
                    return;
                event->select_obj(obj);
                event->u6_dir_rec_changed = Event::NO_DIR_REC; // (plan 114c: a drag has no "To" read)
                event->pushTo(x-obj->x, y-obj->y, PUSH_FROM_OBJECT);
                event->endAction();
                return;
            }
            CanDropOrMoveMsg can_drop; // so we can skip quantity prompt
            if((can_drop = can_drop_or_move_obj(x, y, actor_manager->get_player(), obj)) != MSG_SUCCESS) {
                game->get_scroll()->display_string("Drop-");
                game->get_scroll()->display_string(obj_manager->look_obj(obj));
                game->get_scroll()->display_string("\n\nlocation:\n\n");
                display_can_drop_or_move_msg(can_drop, "");
                game->get_scroll()->message("\n");
                return;
            }
        	// drop on ground or into a container
        	event->newAction(DROP_MODE);
        	if(event->get_mode() != INPUT_MODE) // refused (U6 aboard a vehicle, 0x141F7)
        		return;
        	event->set_u6_drop_command(false); // a drag, not the Drop command (Event::u6_drop_select)
        	event->select_obj(obj);
        	if(obj->qty <= 1 || !obj_manager->is_stackable(obj))
        		event->select_target(x, y);
        	else
        		event->set_drop_target(x, y); // pre-select target
        }
    }

}
// performs some usecode but used to decide whether to move or drop too
bool MapWindow::move_on_drop(Obj *obj)
{
	bool move = (get_interface() == INTERFACE_NORMAL);
/*	if(drop_with_move && move)
		return true;

	if(obj_manager->obj_is_damaging(obj))
		return move;
*/
	if(game->get_usecode()->has_getcode(obj) && obj->is_in_inventory() == false)
	{
		if(game_type == NUVIE_GAME_U6)
		{
			switch(obj->obj_n)
			{
				case OBJ_U6_CHEST:
				case OBJ_U6_LOCK_PICK:
				case OBJ_U6_MOONSTONE:
				  game->get_usecode()->get_obj(obj, actor_manager->get_player());
				  return false;
				case OBJ_U6_SKIFF:
					return false;
				case OBJ_U6_TORCH:
				  if(obj->frame_n == 0)
				    return false;
				  break;
				default : break;
			}
		}

		return move;
	}

	return false;
}

void MapWindow::set_interface()
{
	std::string interface_str;
	config->value("config/input/interface", interface_str, "normal");
	if(interface_str == "ignore_block" ||  Game::get_game()->using_hackmove()) // game variable is not initialized
		interface = INTERFACE_IGNORE_BLOCK;
	else if(interface_str == "fullscreen")
		interface = INTERFACE_FULLSCREEN;
	else
		interface = INTERFACE_NORMAL;
}

InterfaceType MapWindow::get_interface()
{
	// check is easily exploited but would be annoying if checking for nearby enemies
	if(interface == INTERFACE_FULLSCREEN && game->get_party()->is_in_combat_mode())
		return INTERFACE_NORMAL;
	return interface;
}

bool MapWindow::is_interface_fullscreen_in_combat()
{
	if(interface == INTERFACE_FULLSCREEN && game->get_party()->is_in_combat_mode())
		return true;
	return false;
}

GUI_status MapWindow::Idle(void)
{
    return(GUI_Widget::Idle());
}


// single-click (press and release button)
GUI_status MapWindow::MouseClick(int x, int y, int button)
{
    if(button == USE_BUTTON && look_on_left_click)
    {
        wait_for_mouseclick(button); // see MouseDelayed
    }
    return(MouseUp(x, y, button)); // do MouseUp so selected_obj is cleared
}

// the man and the thing a Look at x, y means
void MapWindow::look_pick(uint16 x, uint16 y, uint8 z)
{
    Event *event = game->get_event();
    look_actor = event->u6_pick_man(x, y, z, actor_manager->get_actor(x, y, z));
    look_obj = obj_manager->get_obj(x, y, z);
    if(game->get_game_type() == NUVIE_GAME_U6)
        look_obj = event->u6_pick_ignored(x, y, z, look_obj);
    if(Obj *part = look_actor ? event->u6_look_part(x, y, z) : NULL) // plan 129
    {
        look_actor = NULL;
        look_obj = part;
    }
}

// is o (its address only: it may be gone) still a thing get_obj(x, y, z) can find - on the square, or a wide one's just right / below
bool MapWindow::look_obj_there(Obj *o, uint16 x, uint16 y, uint8 z)
{
    for(int i = 0; i < 4; i++)
    {
        U6LList *l = obj_manager->get_obj_list(WRAPPED_COORD(x + (i & 1), z), WRAPPED_COORD(y + (i >> 1), z), z);
        for(U6Link *k = l ? l->start() : NULL; k != NULL; k = k->next)
            if(k->data == o)
                return true;
    }
    return false;
}

// single-click; waited for double-click
GUI_status MapWindow::MouseDelayed(int x, int y, int button)
{
    Event *event = game->get_event();
    if(!looking || game->user_paused() || event->cursor_mode
       || (event->get_mode() != MOVE_MODE && event->get_mode() != EQUIP_MODE))
    {
        look_obj = NULL; look_actor = NULL;
        return(GUI_PASS);
    }
    game->get_scroll()->display_string("Look-");
    event->set_mode(LOOK_MODE);
    {
        Event::U6PressPixel press(event); // (4b-3q1: another press may have come since; its pixel stays)
        press.take(u6_gesture_px, u6_gesture_py);
        event->u6_face_cursor(); // [U6 orig] 0x302F7's turn, by the press pixel (plan 102b)
    }
    const MapCoord &at = game->get_game_type() == NUVIE_GAME_U6 ? u6_look_loc : original_obj_loc;
    if(look_obj && !look_obj_there(look_obj, u6_look_loc.x, u6_look_loc.y, u6_look_loc.z)) // plan 131 U6: a turn came between (a key) and took it away
        look_pick(u6_look_loc.x, u6_look_loc.y, u6_look_loc.z);
    event->lookAtCursor(true, at.x, at.y, at.z, look_obj, look_actor);
    look_obj = NULL; look_actor = NULL;

    return(MouseUp(x, y, button)); // do MouseUp so selected_obj is cleared
}

// MouseDown; waited for MouseUp
GUI_status MapWindow::MouseHeld(int x, int y, int button)
{
    looking = false;
    Event *event = game->get_event();
    if(walk_with_left_button && event->u6_cursor_active() && !event->u6_press_80)
    {
        // [U6 orig] plan 109 §513 PB-4b-5c-5b-7: the centre's press was 0x8F (0x15DFC) - Pass, and no walk when moved off it
        u6_gesture = u6_idle_press = false;
        if(u6_held_pass && (event->get_mode() == MOVE_MODE || event->get_mode() == EQUIP_MODE))
            event->u6_press_pass();
    }
    else if(walk_with_left_button)
    {
        set_walking(true);
        if(walking)
            u6_walk_start(); // plan 47
    }
    return(GUI_PASS);
}

// double-click
GUI_status MapWindow::MouseDouble(int x, int y, int button)
{
    Event *event = game->get_event();

    // only USE if not doing anything in event
    if(enable_doubleclick && (event->get_mode() == MOVE_MODE || event->u6_idle_party()) && !is_wizard_eye_mode())
    {
        int wx, wy;
        mouseToWorldCoords(x, y, wx, wy);
        event->u6_note_cursor(u6_gesture_px, u6_gesture_py); // (4b-3q1: the press, as MouseDelayed)
        event->multiuse((uint16)wx, (uint16)wy);
    }
    looking = false;
    return(MouseUp(x, y, button)); // do MouseUp so selected_obj is cleared
}

GUI_status MapWindow::MouseWheel(sint32 x, sint32 y)
{
    Game *game = Game::get_game();

    if(game->is_new_style())
    {
        if (y > 0)
            game->get_scroll()->move_scroll_up();
        if (y < 0)
            game->get_scroll()->move_scroll_down();
    }
    else
    {
        if (y > 0)
            game->get_scroll()->page_up();
        if (y < 0)
            game->get_scroll()->page_down();
    }
    return GUI_YUM;
}

GUI_status MapWindow::MouseDown (int x, int y, int button)
{
	//DEBUG(0,LEVEL_DEBUGGING,"MapWindow::MouseDown, button = %i\n", button);
	Event *event = game->get_event();
	Actor *player = actor_manager->get_player();
	Obj	*obj = get_objAtMousePos (x, y);

	// [U6 orig] plan 109 §513 PB-4b-5c-5b-7: the window's 8-pixel border is not the map's region (ds:052B)
	const bool u6_border = event->u6_cursor_active() && (x < area.x + 8 || x >= area.x + 0xA8 || y < area.y + 8 || y >= area.y + 0xA8);

	// [U6 orig] 0x163FE: no double click. Keep nuvie's for idle presses only.
	if(button == USE_BUTTON && event->u6_cursor_active())
	{
		u6_idle_press = (event->get_mode() == MOVE_MODE || event->get_mode() == EQUIP_MODE) && !u6_border;
		u6_held_pass = u6_idle_press && event->u6_mouse_fresh && !event->u6_press_80;
		u6_gesture = u6_idle_press;
		u6_gesture_px = (sint16)(x - area.x); u6_gesture_py = (sint16)(y - area.y);
		if(!u6_idle_press)
		{
			set_mouseup(0, button);
			wait_for_mousedown(0);
			wait_for_mouseclick(0);
		}
	}

	// [U6 orig] every new map press copies the mouse pixel to ds:B6A3/B6A5 (0x16399; plan 102b)
	if(x >= area.x && x < area.x + area.w && y >= area.y && y < area.y + area.h)
		event->u6_note_cursor((sint16)(x - area.x), (sint16)(y - area.y));

	if(is_wizard_eye_mode())
	{
		if(!event->u6_cursor_active()) // (Event::u6_eye_mouse has the presses else)
			set_walking(true);
		return GUI_YUM;
	}
	if(event->is_looking_at_spellbook())
	{
		event->cancelAction();
		return GUI_YUM;
	}

	if(game->is_original_plus() && y <= Game::get_game()->get_game_y_offset() + 200
	   && x >= Game::get_game()->get_game_x_offset() + game->get_game_width() - border_width) {
		looking = false;
		return GUI_PASS;
	}
	if(u6_border && (event->get_mode() == MOVE_MODE || event->get_mode() == EQUIP_MODE))
		return GUI_PASS; // (Event::u6_loop_mouse takes the command loop's; here during an effect, a second button)
	if(event->get_mode() == MOVE_MODE || event->get_mode() == EQUIP_MODE)
	{
		int wx, wy;
		mouseToWorldCoords(x, y, wx, wy);

		if(button == WALK_BUTTON && game->get_command_bar()->get_selected_action() != -1)
		{
			if(game->get_command_bar()->try_selected_action_a9() == false) // start new action
				return GUI_PASS; // false if new event doesn't need target
		}
		else if(wx == player->x && wy == player->y // PASS if Avatar is hit
		        && (button == WALK_BUTTON || !enable_doubleclick))
		{
			if(event->u6_cursor_active() || event->u6_idle_party())
				event->u6_press_pass(); // [U6 orig] centre press 0x15DFC passes and clears focus (0x143C6)
			else
				event->cancelAction();
			return GUI_PASS;
		}
		else if(button == WALK_BUTTON
		        || (!enable_doubleclick && button == USE_BUTTON
		            && !game->is_dragging_enabled() && !look_on_left_click))
		{
				set_walking(true);
				if(walking)
					u6_walk_start(); // [U6 orig] a new press always takes one step (plan 47)
		}
		else if(button == USE_BUTTON) // you can also walk by holding the USE button
		{
			if(look_on_left_click && !event->cursor_mode) // need to preserve location because of click delay
			{
				looking = true;
				original_obj_loc = u6_look_loc = MapCoord(wx,wy ,cur_level);
				look_pick(wx, wy, cur_level);
				moveCursor(WRAP_VIEWP(cur_x,wx,map_width), wy - cur_y);
			}
				wait_for_mousedown(button);
		}
	}

	if(event->get_mode() == INPUT_MODE || event->get_mode() == ATTACK_MODE) // finish whatever action is being done, with mouse coordinates
	{
		if(button != USE_BUTTON && button != WALK_BUTTON)
			return GUI_PASS;
		looking = false;
		select_target(x,y);
		return  GUI_PASS;
	}
	else if(event->get_mode() != MOVE_MODE && event->get_mode() != EQUIP_MODE)
	{
		return GUI_PASS;
	}

	if (!obj || button != DRAG_BUTTON)
		return	GUI_PASS;

	original_obj_loc = MapCoord(obj->x, obj->y, obj->z);
	int distance = player->get_location().distance(original_obj_loc);
	float weight = obj_manager->get_obj_weight (obj, OBJ_WEIGHT_EXCLUDE_CONTAINER_ITEMS);

	if ((weight == 0 || player->get_actor_num() == 0
	    || tile_is_black(obj->x, obj->y, obj)) && !game->using_hackmove())
		return	GUI_PASS;

	// checking interface directly to allow dragging in INTERFACE_FULLSCREEN when in combat
	if(distance > 1 && interface == INTERFACE_NORMAL)
		return	GUI_PASS;

	if(button == DRAG_BUTTON && game->is_dragging_enabled())
		selected_obj = obj;

	return	GUI_PASS;
}

GUI_status MapWindow::MouseUp(int x, int y, int button)
{
	if(button == USE_BUTTON && game->get_event()->u6_cursor_active())
	{
		if(!u6_idle_press)
			set_mouseup(0, button); // the widget stamps even an unmatched release
		u6_idle_press = false;
	}

	// cancel dragging and movement no matter what button is released
	if(selected_obj)
	{
		selected_obj = NULL;
	}
	walking = false;
	dragging = false;

	return	GUI_PASS;
}

GUI_status	MapWindow::MouseMotion (int x, int y, Uint8 state)
{
//	Event *event = game->get_event();
	Tile	*tile;

	update_mouse_cursor((uint32)x, (uint32)y);

	//	DEBUG(0,LEVEL_DEBUGGING,"MapWindow::MouseMotion\n");

//	if(selected_obj) // We don't want to walk if we are selecting an object to move.
//		walking = false;
	if(walking) // No, we don't want to select an object to move if we are walking.
	{
		selected_obj = NULL;
		dragging = false;
	}

	if (selected_obj && !dragging)
	{
		int wx, wy;
		// ensure that the player can reach the selected object before
		// letting them drag it
		//mouseToWorldCoords(x, y, wx, wy);
                wx = selected_obj->x; wy = selected_obj->y;
		LineTestResult result;
		Actor* player = actor_manager->get_player();

		if (map->lineTest(player->x, player->y, wx, wy, cur_level, LT_HitUnpassable, result)
            && !(result.hitObj && result.hitObj->x == wx && result.hitObj->y == wy)
            && get_interface() == INTERFACE_NORMAL)
			// something was in the way, so don't allow a drag
			return GUI_PASS;
		dragging = true;
		set_mousedown(0, DRAG_BUTTON); // cancel MouseHeld
		game->set_mouse_pointer(0); // arrow
		tile = tile_manager->get_tile(obj_manager->get_obj_tile_num(selected_obj->obj_n)+selected_obj->frame_n);
		bool out_of_range;
		if(is_interface_fullscreen_in_combat() && player->get_location().distance(original_obj_loc) > 1)
			out_of_range = true;
		else
			out_of_range = false;
		return gui_drag_manager->start_drag(this, GUI_DRAG_OBJ, selected_obj, tile->data, 16, 16, 8, out_of_range);
	}

	return	GUI_PASS;
}

void	MapWindow::drag_drop_success (int x, int y, int message, void *data)
{
	//DEBUG(0,LEVEL_DEBUGGING,"MapWindow::drag_drop_success\n");
	dragging = false;

// handled by drop target
//	if (selected_obj)
//		obj_manager->remove_obj (selected_obj);

	selected_obj = NULL;
	Redraw();
}

void	MapWindow::drag_drop_failed (int x, int y, int message, void *data)
{
	DEBUG(0,LEVEL_DEBUGGING,"MapWindow::drag_drop_failed\n");
	dragging = false;
	selected_obj = NULL;
}

// this does nothing
GUI_status MapWindow::KeyDown(SDL_Keysym key)
{
	if(is_wizard_eye_mode())
	{
		if(game->get_event()->u6_cursor_active())
		{
			game->get_event()->u6_eye_key(key);
			return GUI_YUM;
		}
		if(u6_eye_end_pending) // [U6 orig] plan 109 §513 W4: no key read after the end test
			return GUI_YUM;
		KeyBinder *keybinder = Game::get_game()->get_keybinder();
		ActionType a = keybinder->get_ActionType(key);
		switch(keybinder->GetActionKeyType(a))
		{
			case WEST_KEY: u6_wizard_eye_input(6); moveMapRelative(-1,0); break;
			case EAST_KEY: u6_wizard_eye_input(2); moveMapRelative(1,0); break;
			case SOUTH_KEY: u6_wizard_eye_input(4); moveMapRelative(0,1); break;
			case NORTH_KEY: u6_wizard_eye_input(0); moveMapRelative(0,-1); break;
			case NORTH_EAST_KEY: u6_wizard_eye_input(1); moveMapRelative(1,-1); break;
			case SOUTH_EAST_KEY: u6_wizard_eye_input(3); moveMapRelative(1,1); break;
			case NORTH_WEST_KEY: u6_wizard_eye_input(7); moveMapRelative(-1,-1); break;
			case SOUTH_WEST_KEY: u6_wizard_eye_input(5); moveMapRelative(-1,1); break;
			case CANCEL_ACTION_KEY: wizard_eye_stop(); break;
			default: keybinder->handle_always_available_keys(a); return GUI_YUM;
		}
		if(keybinder->GetActionKeyType(a) <= SOUTH_WEST_KEY)
			u6_eye_moved();
		return GUI_YUM;
	}
    return GUI_PASS;
}

Obj *MapWindow::get_objAtMousePos (int mx, int my)
{
	int wx, wy;
	mouseToWorldCoords (mx, my, wx, wy);

    return	obj_manager->get_obj (wx, wy, cur_level);
}


Actor *MapWindow::get_actorAtMousePos(int mx, int my)
{
	int wx, wy;
	mouseToWorldCoords (mx, my, wx, wy);

    return	actor_manager->get_actor (wx, wy, cur_level);
}

void MapWindow::teleport_to_cursor()
{
	int mx, my, wx, wy;
	screen->get_mouse_location(&mx, &my);

	mouseToWorldCoords(mx, my, wx, wy);
	// [U6 orig] plan 109i-42-2b-3: nuvie's own cheat - the original's only teleport is 0x18668, so U6 takes it as the
	// coordinate cheat does (mode 0, the shadow list's order)
	if(game->get_game_type() == NUVIE_GAME_U6)
		game->get_player()->u6_teleport(wx, wy, cur_level);
	else
		game->get_player()->move(wx, wy, cur_level, true);
}

void MapWindow::select_target(int x, int y)
{
	int wx, wy;
	mouseToWorldCoords(x, y, wx, wy);
	// the press pixel inside its square, taken as mouseToWorldCoords takes the square (plan 38: the Move's "To ")
	sint8 sub_x = (sint8)(((x - area.x) % 16 + 16) % 16), sub_y = (sint8)(((y - area.y) % 16 + 16) % 16);
	game->get_event()->u6_note_prompt_cell(); // (PB-4b-5c-5b-18: before the cursor goes to the press)
	if(!show_cursor || !game->get_event()->u6_dir_read()) // [U6 orig] 0x15DC6: a direction press writes no 0493 / 0494 (PB-4b-5c-5b-6)
		moveCursor(WRAP_VIEWP(cur_x,wx,map_width), wy - cur_y);
	game->get_event()->u6_note_cursor((sint16)(x - area.x), (sint16)(y - area.y)); // [U6 orig] ds:B6A3/B6A5 (plan 102b)
	game->get_event()->select_target(uint16(wx), uint16(wy), cur_level, sub_x, sub_y);
}

void MapWindow::mouseToWorldCoords (int mx, int my, int &wx, int &wy)
{
	int x = mx - area.x;
	int y = my - area.y;

    int	map_width = map->get_width(cur_level);

    wx = (cur_x + x / 16) % map_width;
    wy = (cur_y + y / 16) % map_width;
}

void MapWindow::drag_draw(int x, int y, int message, void* data)
{
	Tile* tile;

	if (!selected_obj)
		return;

	tile = tile_manager->get_tile(obj_manager->get_obj_tile_num (selected_obj) + selected_obj->frame_n);

	int	nx = x - 8;
	int	ny = y - 8;

	if (nx + 16 >= screen->get_width())
		nx = screen->get_width()-17;
	else if (nx < 0)
		nx = 0;

	if (ny + 16 >= screen->get_height())
		ny = screen->get_height()-17;
	else if (ny < 0)
		ny = 0;

	screen->blit(nx, ny, tile->data, 8, 16, 16, 16, true);
	screen->update(nx, ny, 16, 16);
}


/* Display MapWindow animations. */
void MapWindow::drawAnims(bool top_anims)
{
    if(!screen) // screen should be set early on
        return;
    else if(!anim_manager->get_surface()) // screen must be assigned to AnimManager
        anim_manager->set_surface(screen);
    anim_manager->display(top_anims);
}


/* Set mouse pointer to a movement-arrow for walking, or a crosshair. */
void MapWindow::update_mouse_cursor(uint32 mx, uint32 my)
{
    sint16 ptr = mouse_pointer_at(mx, my);
    if(ptr >= 0)
        game->set_mouse_pointer((uint8)ptr);
}

/* The pointer update_mouse_cursor sets at mx,my (-1: no change in this mode). */
sint16 MapWindow::mouse_pointer_at(uint32 mx, uint32 my)
{
    Event *event = game->get_event();
    int wx = 0, wy = 0;
    sint16 rel_x, rel_y;
    uint8 mptr; // mouse-pointer is set here in get_movement_direction()

    if(event->get_mode() != MOVE_MODE && event->get_mode() != INPUT_MODE && !event->u6_idle_party())
        return -1;

    // MousePos->WorldCoord->Direction&MousePointer
    if(game->is_orig_style())
        mouseToWorldCoords((int)mx, (int)my, wx, wy);
    get_movement_direction((uint16)mx, (uint16)my, rel_x, rel_y, &mptr);
    bool map_edge;
    if(game_type == NUVIE_GAME_U6 && game->is_orig_style())
    {
        // [U6 orig] 0x1483B: a direction pointer only inside the map pixels [8, 0xA8) (0x14846-0x14862), the
        // squares there being x >> 4 with the leader's at 80..95 (0x15694) - not whole squares of the window edge
        int lx = (int)mx - area.x, ly = (int)my - area.y;
        map_edge = lx < 8 || lx >= 0xA8 || ly < 8 || ly >= 0xA8;
    }
    else
        map_edge = game->is_orig_style() && (wx == cur_x || wy == cur_y || wx == WRAP_VIEWP(cur_x,win_width-1,map_width) || wy == (cur_y+win_height-1));
    if(event->get_mode() == INPUT_MODE && mousecenter_x == (win_width/2) && mousecenter_y == (win_height/2)
       && !event->u6_press_dir_input // [U6 orig] 0x1483B: a direction prompt (ds:04BE = 0) shows arrows (plan 49)
       && !event->dont_show_target_cursor())
        return 1; // crosshairs
    else if(dragging || map_edge
            || (game->is_original_plus() && (my <= (uint32)Game::get_game()->get_game_y_offset() + 200 || game->is_original_plus_cutoff_map())
                && mx >= (uint32)Game::get_game()->get_game_x_offset() + game->get_game_width() - border_width))
        return 0; // arrow
    return mptr; // 1=crosshairs, 2to9=arrows
}

/* Get relative movement direction from the MouseCenter coordinates to the
 * mouse coordinates mx,my, for walking with the mouse, etc. The mouse-pointer
 * number that should be used for that direction will be set to mptr.
 */
void MapWindow::get_movement_direction(uint16 mx, uint16 my, sint16 &rel_x, sint16 &rel_y, uint8 *mptr)
{
    if(game_type == NUVIE_GAME_U6 && game->is_orig_style())
    {
        // [U6 orig] 0x146A9 of the mouse pixel against the reference (plan 40): 0x58,0x58 = the leader's square
        // centre for walking (a map press with ds:04BE = 0, 0x15DC6 -> 0x15694 -> input 0x80) and for the pointer
        // (0x1483B: d + 2, none 1); the Move's "To " moves it to the object (mousecenter here). The table below gave
        // the same at the square centres only.
        sint8 d = Event::u6_press_dir((sint16)((int)mx - area.x - (mousecenter_x * 16 + 8)),
                                      (sint16)((int)my - area.y - (mousecenter_y * 16 + 8)));
        Event::u6_dir_step(d, rel_x, rel_y);
        if(mptr)
            *mptr = (d < 0) ? 1 : (uint8)(d + 2);
        return;
    }
    uint16 cent_x = mousecenter_x,
           cent_y = mousecenter_y;
    if(game->is_original_plus_full_map() && game->get_event()->get_mode() != INPUT_MODE)
        cent_x -= (map_center_xoff + 1)/2; // player is off center

    mx = (mx - area.x)/16;
    my = (my - area.y)/16;
    uint16 dist_x = abs(mx - cent_x), dist_y = abs(my - cent_y);

    rel_x = rel_y = 0;
    if(dist_x <= 4 && dist_y <= 4)
    {   // use mapwindow coords (4,4 is center of mapwindow)
        uint8 cursor_num = movement_array[(9 * (4 + (my - cent_y))) + (4 + (mx - cent_x))];
        if(mptr) // set mouse-pointer number
            *mptr = cursor_num;
        if(cursor_num == 1) // nowhere
            return;
        if(cursor_num == 2) // up
            rel_y = -1;
        else if(cursor_num == 6) // down
            rel_y = 1;
        else if(cursor_num == 8) // left
            rel_x = -1;
        else if(cursor_num == 4) // right
            rel_x = 1;
        else if(cursor_num == 3) // up-right
        {
            rel_x = 1; rel_y = -1;
        }
        else if(cursor_num == 5) // down-right
        {
            rel_x = 1; rel_y = 1;
        }
        else if(cursor_num == 7) // down-left
        {
            rel_x = -1; rel_y = 1;
        }
        else if(cursor_num == 9) // up-left
        {
            rel_x = -1; rel_y = -1;
        }
    }
    else // mapwindow is larger than the array; use 4 squares around center array
    {
        if(dist_x <= 4 && my < cent_y) // up
        {
            rel_y = -1;
            if(mptr) *mptr = 2;
        }
        else if(dist_x <= 4 && my > cent_y) // down
        {
            rel_y = 1;
            if(mptr) *mptr = 6;
        }
        else if(mx < cent_x && dist_y <= 4) // left
        {
            rel_x = -1;
            if(mptr) *mptr = 8;
        }
        else if(mx > cent_x && dist_y <= 4) // right
        {
            rel_x = 1;
            if(mptr) *mptr = 4;
        }
        else if(mx > cent_x && my < cent_y) // up-right
        {
            rel_x = 1; rel_y = -1;
            if(mptr) *mptr = 3;
        }
        else if(mx > cent_x && my > cent_y) // down-right
        {
            rel_x = 1; rel_y = 1;
            if(mptr) *mptr = 5;
        }
        else if(mx < cent_x && my > cent_y) // down-left
        {
            rel_x = -1; rel_y = 1;
            if(mptr) *mptr = 7;
        }
        else if(mx < cent_x && my < cent_y) // up-left
        {
            rel_x = -1; rel_y = -1;
            if(mptr) *mptr = 9;
        }
    }
}


/* Revert mouse cursor to normal arrow. Stop walking. */
GUI_status MapWindow::MouseLeave(Uint8 state)
{
    if(game_type == NUVIE_GAME_MD) // magnifying glass - pointer 0 should be used too for some areas
        game->set_mouse_pointer(1);
    else
        game->set_mouse_pointer(0);
    walking = false;
    dragging = false;
    // NOTE: Don't clear selected_obj here! It's used to remove the object after
    // dragging.
    return(GUI_PASS);
}

unsigned char *MapWindow::make_thumbnail()
{
 if(thumbnail)
   return NULL;

 new_thumbnail = true;

 plain_picture = true;
 GUI::get_gui()->Display(); // this calls MapWindow::display() which in turn calls create_thumbnail(). :-)
 plain_picture = false;

 return thumbnail;
}

void MapWindow::create_thumbnail()
{
 SDL_Rect src_rect;

 src_rect.w = MAPWINDOW_THUMBNAIL_SIZE * MAPWINDOW_THUMBNAIL_SCALE;
 src_rect.h = src_rect.w;

 src_rect.x = area.x + win_width * 8 - (src_rect.w/2);  // area.x + (win_width * 16) / 2 - 120 / 2
 src_rect.y = area.y + win_height * 8 - (src_rect.h/2); // area.y + (win_height * 16) / 2 - 120 / 2

 thumbnail = screen->copy_area(&src_rect, MAPWINDOW_THUMBNAIL_SCALE); //scale down x3

 new_thumbnail = false;
}

void MapWindow::free_thumbnail()
{
 if(thumbnail)
   {
    delete[] thumbnail;
    thumbnail = NULL;
   }

 return;
}


/* Returns a new 8bit copy of the mapwindow as displayed. Caller must free it. */
/* [U6 orig] plan 126 3-B: an 8-bit copy of the map window just taken gets the palette index every pixel was drawn with - several
 * indices have the same colour, and 0x21145 inverts the index */
void MapWindow::u6_capture_indices(SDL_Surface *s)
{
 for(int y = 0; y < s->h; y++) for(int x = 0; x < s->w; x++)
 {
   const int i = screen->u6_index_at(area.x + x, area.y + y);
   if(i >= 0) ((uint8 *)s->pixels)[y * s->w + x] = (uint8)i;
 }
}

SDL_Surface *MapWindow::get_sdl_surface()
{
 return(get_sdl_surface(0, 0, area.w, area.h));
}

SDL_Surface *MapWindow::get_sdl_surface(uint16 x, uint16 y, uint16 w, uint16 h)
{
 SDL_Surface *new_surface = NULL;
 unsigned char *screen_area;
 SDL_Rect copy_area = { (Sint16)(area.x + x), (Sint16)(area.y + y), w, h };

 plain_picture = true;
 GUI::get_gui()->Display();
 plain_picture = false;
 screen_area = screen->copy_area(&copy_area);

 new_surface = screen->create_sdl_surface_8(screen_area, copy_area.w, copy_area.h);
// new_surface = screen->create_sdl_surface_from(screen_area, screen->get_bpp(),
//                                               copy_area.w, copy_area.h,
//                                               copy_area.w);
 free(screen_area);
 return(new_surface);
}

/* Returns the overlay surface. A new 8bit overlay is created if necessary. */
SDL_Surface *MapWindow::get_overlay()
{
    if(!overlay)
        overlay = SDL_CreateRGBSurface(SDL_SWSURFACE, area.w, area.h,
                                       8, 0, 0, 0, 0);
    if(overlay)
        ++overlay_generation; // an existing surface may have been acquired by another effect
    return(overlay);
}

/* Set the overlay surface. The current overlay is deleted if necessary. */
void MapWindow::set_overlay(SDL_Surface *surfpt)
{
    ++overlay_generation; // same-pointer and NULL calls also supersede the previous acquisition
    if(overlay && (overlay != surfpt))
        SDL_FreeSurface(overlay);
    overlay = surfpt;
    overlay_opaque = false; // (whoever wants it says so after)
}

/* Returns true if town tiles are within 5 tiles of the player */ 
bool MapWindow::in_town()
{
    MapCoord player_loc = actor_manager->get_player()->get_location();

    for(std::vector<TileInfo>::iterator ti = m_ViewableMapTiles.begin();
        ti != m_ViewableMapTiles.end(); ti++)
        if(MapCoord((*ti).x+cur_x, (*ti).y+cur_y, cur_level).distance(player_loc) <= 5 && // make sure tile is close enough
           ((*ti).t->flags1&TILEFLAG_WALL) && ((*ti).t->flags1&TILEFLAG_WALL_MASK)) //only wall tiles with wall direction bits set.
        {
            return true;
        }
    return false;
}

/* [U6 orig] plan 109 §513 W4: 0x24A61's end test (24B64-24B8A) - si = 0x18C09(z, y, x), the raw map byte of the centre (the
 * 40x40 cache ds:8E51 holds the chunk bytes, 0x18146), si >= 0xFC ends the eye */
bool MapWindow::u6_eye_terrain_blocked()
{
	uint16 x, y;
	u6_effect_centre(x, y);
	const unsigned char *data = map->get_map_data(cur_level);
	return data && data[(uint32)y * map->get_width(cur_level) + x] > 0xFB;
}

void MapWindow::wizard_eye_start(MapCoord location, uint16 duration, CallBack *caller)
{
	wizard_eye_info.moves_left = duration;
	// [U6 orig] plan 109 §513 W4: [bp-0xC] = 0x28 (24A69), dec after each move (24B61), end when < 0 (24B79 jl): 41 moves
	if(game_type == NUVIE_GAME_U6)
		wizard_eye_info.moves_left = duration + 1;
	u6_eye_end_pending = false;
	wizard_eye_info.caller = caller;
	u6_eye_shown = false; u6_eye_steps = 0; u6_eye_shown_step = -1; // plan 109 §513 R2b-2b3b-1f (test only): no frame of this eye yet

	wizard_eye_info.prev_x = cur_x;
	wizard_eye_info.prev_y = cur_y;

	set_x_ray_view(X_RAY_ON);
	sint16 map_x = location.x-(win_width/2);
	if(game->is_original_plus_full_map())
		 map_x += ((map_center_xoff + 1)/2);
	moveMap(map_x, location.y-(win_height/2) , cur_level); // FIXME - map should already be centered on the caster so why are we doing this?
	const bool shown = u6_eye_pass(0); // [U6 orig] plan 123: 0x24AEA..0x24B08
	grab_focus();
	// [U6 orig] plan 109 §513 W4: the start square is tested after its frame (24B0D jmp 24B64) - a blocked one ends the eye there
	if(game_type == NUVIE_GAME_U6 && u6_eye_terrain_blocked())
		{ u6_eye_end_pending = true; u6_eye_shown = shown; } // (plan 123: shown by the pass already - the end before the next idle pass)
	if(game->get_event()->u6_cursor_active())
	{
		// [U6 orig] plan 109 §513 PB-4b-5c-5b-16: 17AE 1 (24A95), 0 before each read (24B15) - none when the start square ends the eye
		game->get_player()->set_u6_walk_blocked(u6_eye_end_pending);
		game->get_event()->u6_eye_begin(!u6_eye_end_pending); // (PB-4b-5c-5b-19)
		// a press from before the eye: no walk, no late click or hold of it here (B64F stays: u6_eye_poll)
		walking = looking = false;
		u6_idle_press = u6_gesture = u6_held_pass = false; // (its release: no first click of a double click)
		if(!dragging)
			selected_obj = NULL;
		set_mouseup(0, USE_BUTTON);
		wait_for_mousedown(0);
		wait_for_mouseclick(0);
	}
}

/* plan 109 §513 (test only): the op eye-keys' next word, one per shown frame: a key, "w" (nothing), or d / u / m + the button, x, y
 * (a press, a release, a motion with that button held) at the 320 x 200 pixel; k + a key code, its modifiers; a + a raw code (as Alt + digits);
 * the state before it is traced; + before a word: in the same frame as the last */
void MapWindow::u6_eye_feed_next()
{
	const std::string w = u6_eye_feed.front();
	u6_eye_feed.erase(u6_eye_feed.begin());
	u6_eye_shown = false;
	Event *event = game->get_event();
	uint16 ex, ey;
	u6_effect_centre(ex, ey);
	ViewManager *vm = game->get_view_manager();
	View *v = vm->u6_logical_view();
	if(getenv("U6_SCROLL_TRACE"))
		fprintf(stderr, "U6EYE feed %s: step %d left %d centre (%d,%d,%d) b6d9 %d pix %d,%d icon %d view %d member %d\n", w.c_str(), u6_eye_steps, (int)wizard_eye_info.moves_left, ex, ey,
		        cur_level, (int)event->u6_b6d9, (int)event->u6_cursor_px, (int)event->u6_cursor_py, (int)game->get_command_bar()->get_selected_action(),
		        v == (View *)vm->get_inventory_view() ? 0 : v == (View *)vm->get_party_view() ? 1 : v == (View *)vm->get_actor_view() ? 2 : 3, v ? (int)v->get_party_member_num() : -1);
	if(getenv("U6_SCROLL_TRACE")) // (PB-4b-5c-5b-19)
	{
		int cx, cy, c, r;
		u6_cursor_cell(cx, cy);
		vm->get_inventory_view()->u6_cursor_0499(c, r);
		fprintf(stderr, "U6EYE cur %s: focus %d map %d cell %d,%d 0497 %d panel %d at %d,%d pick %d,%d,%d\n", w.c_str(), (int)event->u6_eye_focus, show_cursor ? 1 : 0, cx, cy,
		        event->u6_0497_get() ? 1 : 0, vm->get_inventory_view()->get_show_cursor() ? 1 : vm->get_actor_view()->get_show_cursor() ? 2 : 0, c, r,
		        (int)(sint16)event->u6_pick_rec, (int)(sint16)event->u6_pick_x, (int)(sint16)event->u6_pick_y);
	}
	u6_eye_feed_word(w);
	for(; !u6_eye_feed.empty() && u6_eye_feed.front()[0] == '+'; u6_eye_feed.erase(u6_eye_feed.begin()))
		u6_eye_feed_word(u6_eye_feed.front().substr(1));
}

void MapWindow::u6_eye_feed_word(const std::string &w)
{
	Event *event = game->get_event();
	SDL_Event k;
	memset(&k, 0, sizeof(k));
	int b, x, y;
	char c;
	if(sscanf(w.c_str(), "%c%d,%d,%d", &c, &b, &x, &y) == 4)
	{
		sint32 wx, wy;
		screen->selftest_warp_mouse(x + (sint32)game->get_game_x_offset(), y + (sint32)game->get_game_y_offset(), &wx, &wy);
		event->u6_held_override = c != 'u' && b != 0;
		if(c == 'm')
		{
			k.type = SDL_MOUSEMOTION; k.motion.state = b ? SDL_BUTTON(b) : 0; k.motion.x = wx; k.motion.y = wy;
		}
		else
		{
			k.type = c == 'd' ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP; k.button.button = (Uint8)b; k.button.clicks = 1;
			k.button.state = c == 'd' ? SDL_PRESSED : SDL_RELEASED; k.button.x = wx; k.button.y = wy;
		}
		SDL_PushEvent(&k);
		return;
	}
	if(w[0] == 'a' && w.size() > 1)
	{
		event->u6_raw_char((uint16)atoi(w.c_str() + 1), w.c_str() + 1);
		return;
	}
	int sym = 0, mod = 0;
	if(sscanf(w.c_str(), "k%d,%d", &sym, &mod) >= 1)
		k.key.keysym.mod = (Uint16)mod;
	const SDL_Keycode s = sym ? sym : w == "right" ? SDLK_RIGHT : w == "left" ? SDLK_LEFT : w == "up" ? SDLK_UP : w == "down" ? SDLK_DOWN : w == "escape" ? SDLK_ESCAPE : 0;
	if(!s)
		return;
	k.type = SDL_KEYDOWN; k.key.state = SDL_PRESSED; k.key.keysym.sym = s; k.key.keysym.scancode = SDL_GetScancodeFromKey(s);
	SDL_PushEvent(&k);
	k.type = SDL_KEYUP; k.key.state = SDL_RELEASED;
	SDL_PushEvent(&k);
}

/* [U6 orig] plan 123: 0x24A61 - 0 the start (the eye's thing 0x34 made, then the pass with 2A48 = 1), 1 after a move (the thing moved, the
 * pass), 2 the end (the centre is back already, the thing deleted before that) */
bool MapWindow::u6_eye_pass(int what)
{
	if(game_type != NUVIE_GAME_U6)
		return false;
	U6ObjListBridge *b = U6ObjListBridge::get();
	uint16 ex, ey;
	u6_effect_centre(ex, ey);
	if(what == 0)
		b->eye_make(ex, ey, cur_level);
	else if(what == 1)
		b->eye_move(ex, ey);
	const bool ok = b->view_pass(ex, ey, cur_level, what == 2 ? 0 : 1, what == 0 ? 1 : what == 1 ? 0 : 2);
	if(getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr, "U6OBJLIST eye pass %d at %d,%d,%d: %s\n", what, ex, ey, cur_level, ok ? "ok" : "refused");
	return ok && b->active(); // (its frame composed and shown)
}

void MapWindow::u6_eye_go(sint8 d)
{
	sint16 rx, ry;
	Event::u6_dir_step(d, rx, ry);
	u6_wizard_eye_input(d);
	moveMapRelative(rx, ry);
	u6_eye_moved();
}

void MapWindow::u6_eye_moved() // (a move made: its trace, the count and the end test)
{
	u6_eye_steps++; // plan 109 §513 R2b-2b3b-1f (test only)
	if(getenv("U6_SCROLL_TRACE"))
	{ uint16 ex, ey; u6_effect_centre(ex, ey); fprintf(stderr, "U6EYE step %d centre (%d,%d,%d)\n", u6_eye_steps, ex, ey, cur_level); }
	wizard_eye_update(u6_eye_pass(1));
}

void MapWindow::wizard_eye_stop()
{
	if(wizard_eye_info.moves_left > 0)
		wizard_eye_end(); // (zeroes moves_left after the trace reads the eye's centre)
}

void MapWindow::wizard_eye_update(bool shown)
{
	if(wizard_eye_info.moves_left > 0)
		wizard_eye_info.moves_left--;

	// [U6 orig] plan 109 §513 W4: after a move the original composes its frame (0x1B26F, 0x1838C, 0x12C6C) and then tests:
	// the count gone below 0 (the 41st move) or the centre's terrain >= 0xFC ends the eye without a key (24B79-24B8D) - nuvie
	// shows that frame (MapWindow::Display, where the per-frame checks run) and ends in Game::update_once
	if(game_type == NUVIE_GAME_U6 && (wizard_eye_info.moves_left == 0 || u6_eye_terrain_blocked()))
	{
		wizard_eye_info.moves_left = 1; // (still the eye's mode for that frame)
		u6_eye_end_pending = true; u6_eye_shown = shown;
		return;
	}
	if(wizard_eye_info.moves_left == 0)
		wizard_eye_end();
}

void MapWindow::wizard_eye_end()
{
	{
		// (a pending end: moves_left was set to 1 for the shown frame)
		if(getenv("U6_SCROLL_TRACE")) // plan 109 §513 W4 (test only)
			{ uint16 ex, ey; u6_effect_centre(ex, ey); fprintf(stderr, "U6EYE end step %d centre (%d,%d,%d)\n", u6_eye_steps, ex, ey, cur_level); }
		if(game_type == NUVIE_GAME_U6)
			U6ObjListBridge::get()->eye_unmake(); // [U6 orig] plan 123: 0x24B90, the centre still the eye's
		wizard_eye_info.moves_left = 0;
		u6_eye_end_pending = false;
		set_x_ray_view(X_RAY_OFF);
		moveMap(wizard_eye_info.prev_x, wizard_eye_info.prev_y, cur_level);
		u6_eye_pass(2);
		if(game->get_event()->u6_cursor_active())
			game->get_event()->u6_eye_end(); // (PB-4b-5c-5b-19)
		wizard_eye_info.caller->callback(EFFECT_CB_COMPLETE, (CallBack *)this, NULL);
		release_focus();
	}
}

void MapWindow::set_roof_mode(bool roofs)
{
	roof_mode = roofs;
	if(roof_mode) {
		if(roof_tiles)
			return;
		else
			loadRoofTiles();
	} else {
		if(roof_tiles) {
			SDL_FreeSurface(roof_tiles);
			roof_tiles = NULL;
		}
	}
}

void MapWindow::loadRoofTiles()
{
  std::string imagefile = map->getRoofTilesetFilename();
	roof_tiles = SDL_LoadBMP(imagefile.c_str());
	if(roof_tiles && game->is_orig_style())
	{
		SDL_SetColorKey(roof_tiles, SDL_TRUE, SDL_MapRGB(roof_tiles->format, 0, 0x70, 0xfc));
	}
}

bool MapWindow::in_dungeon_level() {
  if (game_type == NUVIE_GAME_MD) {
    return (cur_level == 1 || cur_level > 3); //FIXME this should probably be moved into script.
  }
  return(cur_level != 0 && cur_level != 5);
}
