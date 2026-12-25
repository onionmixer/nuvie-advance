#ifndef __DollWidget_h__
#define __DollWidget_h__

/*
 *  DollWidget.h
 *  Nuvie
 *
 *  Created by Eric Fry on Mon Sep 01 2003.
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

#include "GUI_widget.h"
#include "TileManager.h"
#include "ObjManager.h"
#include "InventoryMessage.h"

class Configuration;
class Actor;
class U6Shape;

class DollWidget : public GUI_Widget {

 Configuration *config;
 TileManager *tile_manager;
 ObjManager *obj_manager;

 Actor *actor;
 bool use_new_dolls, old_use_new_dolls;

 Obj *selected_obj, *unready_obj;

 uint8 bg_color;
 bool is_in_portrait_view;
 bool need_to_free_tiles;
 Tile *empty_tile, *blocked_tile;

 U6Shape *md_doll_shp;
 SDL_Surface *actor_doll, *doll_bg;

 public:
 void u6_raw_slots(Actor *a) const; // plan 113s S3c-2c: 0x1DB44's eight slots
 DollWidget(Configuration *cfg, GUI_CallBack *callback = NULL);
 ~DollWidget();

 bool init(Actor *a, uint16 x, uint16 y, TileManager *tm, ObjManager *om, bool in_portrat_view = false);
 void free_doll_shapes();
 void setColorKey(SDL_Surface *image);
 void set_actor(Actor *a);
 void Display(bool full_redraw);

 virtual GUI_status MouseDown(int x, int y, int button);
 virtual GUI_status MouseUp(int x,int y,int button);
 virtual GUI_status MouseMotion(int x,int y,Uint8 state);
 GUI_status MouseDouble(int x, int y, int button);
 GUI_status MouseClick(int x, int y, int button);
 GUI_status MouseDelayed(int x, int y, int button);

 void drag_drop_success(int x, int y, int message, void *data);
 void drag_drop_failed(int x, int y, int message, void *data);

 bool drag_accept_drop(int x, int y, int message, void *data);
 void drag_perform_drop(int x, int y, int message, void *data);

 void drag_draw(int x, int y, int message, void* data);

 SDL_Rect *get_item_hit_rect(uint8 location);

 protected:

 GUI_CallBack *callback_object; // object-selected callback

 void display_doll();
 void display_old_doll();
 void display_new_doll();
 void display_readied_object(uint8 location, uint16 x, uint16 y, Actor *actor, Tile *empty_tile);
 Obj *u6_trace[8];   // plan 109 §513: the slots 0x16125(0) left drawn as a grid cell (0x15371), until a full doll redraw
public:
 uint16 u6_trace_win[8];  // plan 109 §513 C3-1b: the window ds:04DF at that restore (the glyph -2)
 uint16 u6_trace_tile[8]; // plan 109 §513 C2a-3c-2: an empty slot 0x16125(0) left drawn as 0x185 / 0x19A (16125.c 83-93), until a full redraw
 void u6_trace_mark(uint8 location, Obj *obj, uint16 win = 0xB6D0) { if(location < 8) { u6_trace[location] = obj; u6_trace_tile[location] = 0; u6_trace_win[location] = win; } }
 void u6_trace_tile_mark(uint8 location, uint16 tile) { if(location < 8) { u6_trace[location] = NULL; u6_trace_tile[location] = tile; } }
 bool u6_snap_ok;          // plan 109 §513 C2b-1: the cache 0x1DB44 last drew (E6E4[0..7], their words, the slot-5 flag)
 int u6_snap_rec[8]; uint16 u6_snap_word[8]; bool u6_snap_flag;
 void u6_snap_set(const int *rec, const uint16 *word, bool flag) { for(int i = 0; i < 8; i++) { u6_snap_rec[i] = rec[i]; u6_snap_word[i] = word[i]; } u6_snap_flag = flag; u6_snap_ok = true; }
 void u6_snap_reset() { u6_snap_ok = false; }
 bool u6_snap_draw(uint8 location, uint16 x, uint16 y); // true: drawn from the snapshot
 void u6_draw_slots(); // plan 109 §513 C3-2: 0x1DB44's eight slots without the figure
 void u6_draw_latent_slot(uint8 location); // plan 109 §513 R2b-2b3b-1b-2b: 0x15371's 0x19B over the slot (the hang's frame)
 void u6_draw_figure() { if(actor) display_old_doll(); } // plan 109 §513 R2b-2b: 0x3973F's figure 0x170..0x173 only
 int selftest_press(uint8 location); // plan 109 §513 C2b-2 (test only): a left press on the slot; the latched object's type or -1 (then unlatched)
 void u6_trace_clear() { for(int i = 0; i < 8; i++) { u6_trace[i] = NULL; u6_trace_tile[i] = 0; } }
 void u6_trace_forget(Obj *obj) { for(int i = 0; i < 8; i++) if(u6_trace[i] == obj) u6_trace[i] = NULL; } // delete_obj
 Obj *u6_trace_at(uint8 location) { return location < 8 ? u6_trace[location] : NULL; }
 void selftest_slot_xy(uint8 location, uint16 &x, uint16 &y)   // plan 109 §513 (test only): display_doll's slot squares
 {
  static const uint8 ox[8] = {24, 0, 48, 0, 48, 0, 48, 24}, oy[8] = {0, 8, 8, 24, 24, 40, 40, 48};
  x = area.x + ox[location & 7]; y = area.y + oy[location & 7];
 }

 private:

 void load_md_doll_shp();
};

#endif /* __DollWidget_h__ */

