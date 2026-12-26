/*
 *  InventoryWidget.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Mon Sep 01 2003.
 *  Copyright (c) 2003 The Nuvie Team. All rights reserved.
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
#include "nuvieDefs.h"
#include "U6LList.h"
#include "Configuration.h"

#include "GUI.h"
#include "GamePalette.h"
#include "InventoryWidget.h"
#include "Actor.h"
#include "Font.h"
#include "GameClock.h"
#include "Event.h"
#include "MsgScroll.h"
#include "TimedEvent.h"
#include "UseCode.h"
#include "MapWindow.h"
#include "Player.h"
#include "CommandBar.h"

#include "InventoryFont.h"
#include "ViewManager.h"
#include "U6ObjListBridge.h"
#include "U6InventoryCell.h"

#define USE_BUTTON 1 /* FIXME: put this in a common location */
#define ACTION_BUTTON 3
#define DRAG_BUTTON 1

static SDL_Rect arrow_rects[2] = {{0,16,8,8},{0,3*16+8,8,8}};

void InventoryWidget::selftest_mouse_down_arrow() // plan 109 §513 C1a (test only)
{
 int x = area.x + arrow_rects[1].x + arrow_rects[1].w / 2;
 int y = area.y + arrow_rects[1].y + arrow_rects[1].h / 2;
 MouseDown(x, y, 1);
 MouseUp(x, y, 1);
}

// [U6 orig] plan 109i-42 section 198: the grid 0x1DF45 lists records in state 0x10 / 8 only - nuvie skips a readied
// object and one the shadow list holds in state 0x18 inside a container (0x32661's single torch)
static inline bool grid_skip(Obj *obj) { return obj->is_readied() || U6ObjListBridge::get()->grid_hidden(obj); }

InventoryWidget::InventoryWidget(Configuration *cfg, GUI_CallBack *callback): GUI_Widget(NULL, 0, 0, 0, 0)
{
 config = cfg;
 callback_object = callback;
 selftest_qty_sink = NULL;

 container_obj = NULL; tile_manager = NULL; obj_manager = NULL;
 u6_grid_trace_clear();
 selected_obj = NULL; font = NULL; actor = NULL;
 target_obj = NULL; target_cont = NULL; target_up = false; empty_tile = NULL;
 icon_right_press = 0;
 ready_obj = NULL; // FIXME: this is unused but I might need it again -- SB-X
 row_offset = 0;
 
 config->value("config/GameType",game_type);
}

InventoryWidget::~InventoryWidget()
{

}

bool InventoryWidget::init(Actor *a, uint16 x, uint16 y, TileManager *tm, ObjManager *om, Font *f)
{
 tile_manager = tm;
 obj_manager = om;
 font = f;

 bg_color = Game::get_game()->get_palette()->get_bg_color();
 obj_font_color = 0;

 if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
 {
	icon_x = 32;
	obj_font_color = 0x48;
	objlist_offset_x = 8;
 }
 else
 {
	icon_x = 23;
	objlist_offset_x = 0;
 }
 objlist_offset_y = 16;

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
 {
	empty_tile = tile_manager->get_tile(410);
	GUI_Widget::Init(NULL, x, y, 72, 64); //72 =  4 * 16 + 8
 }
 else if(Game::get_game()->get_game_type() == NUVIE_GAME_MD) // FIXME: different depending on npc
 {
	empty_tile = tile_manager->get_tile(273);
	GUI_Widget::Init(NULL, x, y, 64, 82);
 }
 else // SE
 {
	empty_tile = tile_manager->get_tile(392);
	GUI_Widget::Init(NULL, x+2, y, 64, 82);
 }

 set_actor(a);
 set_accept_mouseclick(true, USE_BUTTON); // accept [double]clicks from button1 (even if double-click disabled we need clicks)

 return true;
}

void InventoryWidget::set_actor(Actor *a)
{
 actor = a;
 container_obj = NULL;
 u6_drop_drawn();
 u6_grid_trace_clear(); // plan 109 §513 C3: another list is a full 0x1DF45 draw
 u6_cache_shown(); // plan 109 §513 C1a: a new root - the original's next 0x1E2B5 / 0x171ED counts it before it is drawn
 Redraw();
}

/* [U6 orig] plan 109 §513 W6-1b-3a: 0x171E4 / 0x1E272(E709) - the root set in one step, so a container root keeps E6F4 and
 * the slots of the root before it (1E272.c 11-15, 1DA30.c 12-13: cleared / zeroed for an actor root only) */
void InventoryWidget::u6_set_root(Actor *a, Obj *c)
{
 actor = a;
 container_obj = c;
 u6_drop_drawn();
 u6_grid_trace_clear();
 u6_cache_shown();
 Redraw();
}

Obj *InventoryWidget::get_prev_container()
{
	if(container_obj && container_obj->get_engine_loc() == OBJ_LOC_CONT)
		return (Obj *)container_obj->parent;

	return NULL;
}

/* [U6 orig] plan 109 §513 2b-2: the panel's container keys 0x171E1 (E709 = B6B3) / 0x171D9 (E709 = the parent) end in
 * 0x171E4: 07CE = 0, 0x1E272(E709) -> 0x1DF45 -> 0x1DB44 - the grid's first page, the status number, the doll drawn
 * whole (its trace gone) */
void InventoryWidget::u6_enter_container(Obj *obj)
{
 set_container(obj);
 if(game_type == NUVIE_GAME_U6)
   {
    Game::get_game()->get_view_manager()->u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x171E4's 0x1E272 (0x171ED)
    if(Game::get_game()->get_view_manager()->u6_latent_1df45_hang(true, "open"))
      return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3g: in the latent state that 0x1DF45 hangs at the new list's first glyph cell
    Game::get_game()->get_view_manager()->u6_status_number(true);
    Game::get_game()->get_view_manager()->u6_e70f_capture();
   }
}

void InventoryWidget::u6_leave_container()
{
 set_prev_container();
 if(game_type == NUVIE_GAME_U6)
   {
    Game::get_game()->get_view_manager()->u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x171E4's 0x1E272 (0x171ED)
    if(Game::get_game()->get_view_manager()->u6_latent_1df45_hang(true, "leave"))
      return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3g: as u6_enter_container (0x171AF's parent root; not tested)
    Game::get_game()->get_view_manager()->u6_status_number(true);
    Game::get_game()->get_view_manager()->u6_e70f_capture();
   }
}

void InventoryWidget::set_prev_container()
{
  if(!container_obj)
    return;
  
  if(container_obj->get_engine_loc() == OBJ_LOC_CONT)
    set_container((Obj *)container_obj->parent);
  else
    set_container(NULL);

  return;
}

void InventoryWidget::Display(bool full_redraw)
{
 if(full_redraw || update_display)
  {
//   screen->fill(bg_color, area.x, area.y, area.w, area.h);
   display_inventory_container();
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
     display_arrows();
  }
   //screen->blit(area.x+40,area.y+16,portrait_data,8,56,64,56,false);

 //clear the screen first inventory icons, 4 x 3 tiles
// screen->fill(bg_color, area.x +objlist_offset_x, area.y + objlist_offset_y, 16 * 4, 16 * 3); // doesn't seem to be needed
 display_inventory_list();

 if(full_redraw || update_display)
  {
   update_display = false;
   screen->update(area.x, area.y, area.w, area.h);
  }
 else
  {
   screen->update(area.x+objlist_offset_x,area.y+16,area.w-objlist_offset_x,area.h-16); // update only the inventory list
  }

}

//either an Actor or an object container.
void InventoryWidget::display_inventory_container()
{
 Tile *tile;
 if(!container_obj) //display actor
   tile = tile_manager->get_tile(actor->get_downward_facing_tile_num());
 else // display container object
   tile = tile_manager->get_tile(obj_manager->get_obj_tile_num(container_obj)+container_obj->frame_n);

 if(game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   {
    // [U6 orig] plan 109 §513 C3-2: 0x1DF45 draws E709's icon with 0x15497(0x10, 0x110, 0x19B, tile) - over the opaque 0x19B
    const Tile *bg = tile_manager->get_tile(0x19B);
    screen->blit(area.x+icon_x,area.y,(unsigned char *)bg->data,8,16,16,16,true);
   }
 screen->blit(area.x+icon_x,area.y,tile->data,8,16,16,16,true);

 return;
}

void InventoryWidget::u6_draw_1df45_parts(uint8 bg)
{
 if(!actor)
   return;
 display_inventory_container();
 screen->fill(bg, area.x, area.y + 16, 8, 8);        // the arrows' cells (3, 8) / (8, 8): a space unless an arrow
 screen->fill(bg, area.x, area.y + 3 * 16 + 8, 8, 8);
 display_arrows();
 display_inventory_list();
}

/* [U6 orig] plan 109 §513 R2b-2b3a: 0x15371 reaches the plot (entry 9) through 0x15250 for a key (the letter quality + 9) or a
 * stack class 4 / 2 with digits (0x152BD: none for a signed quantity 10000..32767), and only for a set bit of the glyph word
 * (15250.c 16-20: 5 rows x 3 columns test bits 15..1). The first such cell among the page's twelve (07CE = 0: 0x1E2B5's entry), in 0x1DF45's order; stack: a stack
 * class (0x15371 drew 0x19B onto the screen at the cell first, entry 0x2D) - a key's cell has nothing on the screen yet */
int InventoryWidget::u6_first_glyph_cell(Actor *a, bool *stack)
{
 return u6_first_glyph_cell_list(a ? a->get_inventory_list() : NULL, 0, stack);
}

int InventoryWidget::u6_first_glyph_cell_shown(bool *stack, int row) const
{
 U6LList *inv = container_obj ? container_obj->container : (actor ? actor->get_inventory_list() : NULL); // (as display_inventory_list)
 return u6_first_glyph_cell_list(inv, (row < 0 ? row_offset : row) * 4, stack);
}

// plan 113s S3c-2c: 0x1DF45's cells in their order, the container's own tile (0x1E0A0) or the holder's (0x1E064) before them
void InventoryWidget::u6_raw_cells() const
{
 U6ObjListBridge *b = U6ObjListBridge::get();
 if(container_obj ? b->code_raw(obj_manager->get_obj_tile_num(container_obj) + container_obj->frame_n)
                  : actor && b->code_raw(actor->get_downward_facing_tile_num()))
   return;
 U6LList *inv = container_obj ? container_obj->container : (actor ? actor->get_inventory_list() : NULL);
 int skip = row_offset * 4, cell = 0;
 for(U6Link *link = inv ? inv->start() : NULL; link != NULL && cell < 12; link = link->next)
   {
    Obj *obj = (Obj *)link->data;
    if(grid_skip(obj))
      continue;
    if(skip > 0)
      { skip--; continue; }
    if(b->code_raw(obj_manager->get_obj_tile_num(obj) + obj->frame_n))
      return;
    cell++;
   }
}

int InventoryWidget::u6_first_glyph_cell_list(U6LList *inv, int skip, bool *stack)
{
 int cell = 0;
 for(U6Link *link = inv ? inv->start() : NULL; link != NULL && cell < 12; link = link->next)
   {
    Obj *obj = (Obj *)link->data;
    if(grid_skip(obj))
      continue;
    if(skip > 0)
      { skip--; continue; } // (the listed objects before the window, ds:07CE)
    if(u6_obj_glyph(obj, 0xB6BE, stack))
      return cell;
    cell++;
   }
 return -1;
}

/* [U6 orig] plan 109 §513 R2b-2b3b-1b-2b: whether 0x15371 over obj plots a glyph bit through entry 9 (a key's letter, a stack
 * class's digit) - in the latent state that plot never returns; stack: the stack branch (0x19B on screen first). window: the
 * text window then (the glyph -2) */
bool InventoryWidget::u6_obj_glyph(Obj *obj, uint16 window, bool *stack)
{
 bool hit = false, st = false;
 if(obj->obj_n == 64)
   hit = (U6InvCell::glyph(obj->quality + 9, window) & 0xFFFE) != 0; // (bits 15..1: 5 x 3)
 else
   {
    int c = U6ObjList::Mem::stack_class((obj->obj_n & 0x3FF) | ((obj->frame_n & 0x3F) << 10));
    if(c != 0)
      {
       st = true;
       sint16 v = (sint16)(c == 4 ? obj->qty : (obj->qty & 0xFF));
       int n = v < 10 ? 1 : v < 100 ? 2 : v < 1000 ? 3 : v < 10000 ? 4 : 0;
       for(int k = 0; k < n && !hit; k++)
         { hit = (U6InvCell::glyph(v % 10, window) & 0xFFFE) != 0; v = (sint16)(v / 10); }
      }
   }
 if(hit && stack)
   *stack = st;
 return hit;
}

void InventoryWidget::u6_draw_1df45_hang(int k, bool stack)
{
 if(!actor)
   return;
 display_inventory_container();
 u6_cell_limit = k;
 display_inventory_list();
 u6_cell_limit = -1;
 if(stack && k >= 0 && k < 12)
   {
    const Tile *bg = tile_manager->get_tile(0x19B);
    screen->blit((area.x+objlist_offset_x)+(k % 4)*16, area.y+objlist_offset_y+(k / 4)*16, (unsigned char *)bg->data,8,16,16,16,true);
   }
}

void InventoryWidget::u6_keep_drawn()
{
 u6_drawn.clear();
 const U6LList *list = container_obj ? container_obj->container : actor ? actor->get_inventory_list() : NULL;
 int skip = row_offset * 4;
 std::vector<Obj> cells;
 for(U6Link *link = list ? const_cast<U6LList *>(list)->start() : NULL; link != NULL && cells.size() < 12; link = link->next)
   {
    Obj *obj = (Obj *)link->data;
    if(grid_skip(obj) || skip-- > 0)
      continue;
    Obj copy;
    copy.obj_n = obj->obj_n; copy.frame_n = obj->frame_n; copy.qty = obj->qty; copy.quality = obj->quality;
    cells.push_back(copy);
   }
 cells.resize(12);
 u6_drawn.swap(cells);
}

void InventoryWidget::display_inventory_list()
{
 if(game_type == NUVIE_GAME_U6 && u6_drawn.size() == 12 && u6_cell_limit < 0)
   {
    for(int k = 0; k < 12; k++)
      {
       const uint16 cx = area.x + objlist_offset_x + (k % 4) * 16, cy = area.y + objlist_offset_y + (k / 4) * 16;
       if(u6_drawn[k].obj_n == 0)
         screen->blit(cx, cy, (unsigned char *)empty_tile->data, 8, 16, 16, 16, true);
       else
         u6_draw_cell(cx, cy, &u6_drawn[k], tile_manager->get_tile(obj_manager->get_obj_tile_num(&u6_drawn[k]) + u6_drawn[k].frame_n), k);
      }
    return;
   }
 const Tile *tile;
 U6LList *inventory;
 U6Link *link;
 Obj *obj = NULL;
 uint16 i,j;
 uint16 skip_num;
 int max_rows = 4;
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   max_rows = 3;

 if(container_obj)
   inventory = container_obj->container;
 else
   inventory = actor->get_inventory_list();
 if(inventory == NULL)
   link = NULL;
 else
   link = inventory->start();

 //skip row_offset rows of objects.
 skip_num = row_offset * 4;
 for(i=0;link != NULL && i < skip_num; link = link->next)
   {
    obj = (Obj *)link->data;
    if(grid_skip(obj) == false)
      i++;
   }





  for(i=0;i<max_rows;i++)
   {
    for(j=0;j<4;j++)
      {
       if(link != NULL)
         {
          obj = (Obj *)link->data;
          if(grid_skip(obj)) //skip any readied objects
            {
             for(;link != NULL && grid_skip(obj); link = link->next)
                obj = (Obj *)link->data;
            }
          else
            link = link->next;

          tile = tile_manager->get_tile(obj_manager->get_obj_tile_num(obj)+obj->frame_n);
          if(link == NULL)
            {
             if(grid_skip(obj)) //last object is readied so skip it.
                tile = empty_tile;
            }
         }
        else
          tile = empty_tile;

       //tile = tile_manager->get_tile(actor->indentory_tile());
       if(game_type == NUVIE_GAME_U6)
         {   // [U6 orig] plan 109 §513: 0x1DF45's cells - empty 0x19A, occupied 0x15371 / 0x152BD (U6InventoryCell.h)
          uint16 cx = (area.x+objlist_offset_x)+j*16, cy = area.y+objlist_offset_y+i*16;
          if(u6_cell_limit >= 0 && i * 4 + j >= u6_cell_limit)
            return; // (R2b-2b3a: the plot at cell u6_cell_limit hangs)
          if(tile == empty_tile)
            screen->blit(cx,cy,(unsigned char *)empty_tile->data,8,16,16,16,true);
          else
            u6_draw_cell(cx, cy, obj, tile, i * 4 + j);
          continue;
         }
       if(tile == empty_tile)
         screen->blit((area.x+objlist_offset_x)+j*16,area.y+objlist_offset_y+i*16,(unsigned char *)empty_tile->data,8,16,16,16,true);
       if(tile != empty_tile)
        {
         //draw qty string for stackable items
         if(obj_manager->is_qty_shown(obj))
           display_qty_string((area.x+objlist_offset_x)+j*16,area.y+objlist_offset_y+i*16,obj->qty);
       
         //draw special char for Keys.
         if(game_type == NUVIE_GAME_U6 && obj->obj_n == 64)
           display_special_char((area.x+objlist_offset_x)+j*16,area.y+objlist_offset_y+i*16,obj->quality);
        }

       screen->blit((area.x+objlist_offset_x)+j*16,area.y+objlist_offset_y+i*16,(unsigned char *)tile->data,8,16,16,16,true);
      }
   }
}

/* [U6 orig] plan 109 §513: 0x15371 for an occupied cell - 0x19B, the object's tile, then the quantity of a stack class
 * (0x1B687 on the whole word: 4 the quantity word, 2 its low byte) or a key's letter (quality + 9 at x 7); the grid's text
 * window is 0xB6BE (0x1DF45). Plan 109 §513 C3: a cell the keyboard cursor left is redrawn by 0x16125(0) with 0x15371 in
 * the current window - 0xB6D0 in play (a refused page turn, the only way to leave 0xB6BE current, cannot be keyed:
 * 1595D.c 57-63 / 16399.c 306-326 test before 0x1E45A / 0x1E48E) - kept until the next 0x1DF45 (the glyph -2 is the
 * window word ds:04DF, 15250.c 11) */
void InventoryWidget::u6_draw_cell(uint16 cx, uint16 cy, Obj *obj, const Tile *tile, int cell)
{
 const Tile *bg = tile_manager->get_tile(0x19B);
 screen->blit(cx,cy,(unsigned char *)bg->data,8,16,16,16,true);
 screen->blit(cx,cy,(unsigned char *)tile->data,8,16,16,16,true);
 uint16 window = (cell >= 0 && cell < 12 && u6_grid_trace[cell] == obj) ? u6_grid_trace_win[cell] : 0xB6BE;
 U6InvCell::draw_text(screen, cx, cy, obj, obj_font_color, window, selftest_qty_sink);
}

void U6InvCell::draw_text(Screen *s, uint16 cx, uint16 cy, Obj *obj, uint8 colour, uint16 window, std::vector<uint16> *sink)
{
 if(obj->obj_n == 64)
   {
    draw_glyph(s, cx, cy, 7, glyph(obj->quality + 9, window), colour);
    return;
   }
 int c = U6ObjList::Mem::stack_class((obj->obj_n & 0x3FF) | ((obj->frame_n & 0x3F) << 10));
 if(c == 0)
   return;
 uint16 q = c == 4 ? obj->qty : (obj->qty & 0xFF);
 if(sink)
   sink->push_back(q);
 draw_qty(s, cx, cy, q, colour, window);
}

void InventoryWidget::display_qty_string(uint16 x, uint16 y, uint16 qty)
{
 uint8 len, i, offset;
 char buf[6];

 if(selftest_qty_sink)
   selftest_qty_sink->push_back(qty);

 sprintf(buf,"%d",qty);
 len = strlen(buf);

 offset = (16 - len*4) / 2;

 for(i=0;i<len;i++)
  screen->blitbitmap(x+offset+4*i,y+11,inventory_font[buf[i]-48],3,5,obj_font_color,bg_color);

 return;
}

void InventoryWidget::display_special_char(uint16 x, uint16 y, uint8 quality)
{
 if(quality + 9 >= NUVIE_MICRO_FONT_COUNT)
   return;

 screen->blitbitmap(x+6,y+11,inventory_font[quality + 9],3,5,obj_font_color,bg_color);
}

void InventoryWidget::display_arrows()
{
 uint32 num_objects;

 if(is_showing_container())
 {
	 if(container_obj->container)
		 num_objects = container_obj->container->count();
	 else
		 num_objects = 0;
 }
 else
	 num_objects = actor->inventory_count_objects(false);
 if(game_type == NUVIE_GAME_U6)
   num_objects = u6_shown_count(); // [U6 orig] plan 109 §513: 1DF45's arrows (07CE / 07CE + 0xC < E6F6) on the listed objects

 // [U6 orig] plan 109 §513 (the row): 07CE changes only at 0x171E4 / 0x1E2B5 / 0x24235 (= 0), 0x1E45A / 0x1E48E (+-4) and 0x1DF45's one
 // -4 (IDA xrefs to ds:07CE) - never because the list is short: a row kept past a shrunk E6F6 (2b-2b-2's mixed end) stays drawn
 const bool u6_rows = Game::get_game()->get_view_manager() && Game::get_game()->get_view_manager()->u6_cache_classic();
 if(num_objects <= 12 && !u6_rows) //reset row_offset if we only have one page of objects
   row_offset = 0;

 selftest_arrows = 0; // (test only)
 if(row_offset > 0) //display top arrow
   { font->drawChar(screen, 24, area.x, area.y + 16); selftest_arrows |= 1; }
 else if(U6DrvBlock::shown()) // [U6 orig] plan 115a: 1DF45.c 71-72, a blank there (seen only in the moved driver's colours)
   font->drawChar(screen, 0x20, area.x, area.y + 16);

 if(u6_rows ? (sint32)(row_offset * 4 + 12) < (sint32)num_objects // [U6 orig] 1DF45.c 63-69: 07CE + 0xC < E6F6
            : num_objects - row_offset * 4 > 12) //display bottom arrow
   { font->drawChar(screen, 25, area.x, area.y + 3 * 16 + 8); selftest_arrows |= 2; }
 else if(U6DrvBlock::shown()) // (1DF45.c 67-68)
   font->drawChar(screen, 0x20, area.x, area.y + 3 * 16 + 8);
}

bool InventoryWidget::u6_in_grid(int x, int y) const
{
 // [U6 orig] plan 109i-42 §220n: the grid's 4 x 3 slots of 16 x 16 (not the arrow gutter, the top icon or the buttons)
 return Game::get_game()->get_game_type() == NUVIE_GAME_U6 && x >= objlist_offset_x && x < objlist_offset_x + 64
        && y >= objlist_offset_y && y < objlist_offset_y + 48;
}

void InventoryWidget::set_container(Obj *obj)
{
 container_obj = obj;
 row_offset = 0;
 u6_drop_drawn();
 u6_grid_trace_clear(); // plan 109 §513 C3: another list is a full 0x1DF45 draw
 u6_cache_shown(); // plan 109 §513 C1a: as set_actor
 Redraw();
 Game::get_game()->get_event()->u6_note_inventory_root(); // [U6 orig] §220m: 0x171D9 / 0x171E1 set ds:E709 (while shown)
}

GUI_status InventoryWidget::MouseDown(int x, int y, int button)
{
 Event *event = Game::get_game()->get_event();
 CommandBar *command_bar = Game::get_game()->get_command_bar();
 x -= area.x;
 y -= area.y;

 // [U6 orig] a right press runs the selected command (0xA9, once per press); on the top icon MouseUp runs it on
 // the release, so record that the press started there (plan 46). Only a right press changes the record.
 if(button == ACTION_BUTTON && x >= icon_x && x <= icon_x + 15 && y >= 0 && y <= 15)
 {
    uint32 id = GUI::get_gui()->get_right_dispatch_down_id();
    if(id > icon_right_press) // an older press resumed after a newer one keeps the newer record
       icon_right_press = id;
 }

 if( y < 17)
    return GUI_PASS;

 Obj *obj = get_obj_at_location(x,y);
 // [U6 orig] 0x15747: the command's X is the visible grid slot + 1, Y is FFFF.
 MapCoord use_square(((y-objlist_offset_y)/16)*4+(x-objlist_offset_x)/16+1,0xFFFF);
 
 if(button == ACTION_BUTTON && event->get_mode() == MOVE_MODE
    && command_bar->get_selected_action() > 0) // Exclude attack mode too
 {
    if(command_bar->try_selected_action_a9() == false) // start new action
        return GUI_PASS; // false if new event doesn't need target
 }
 if(button == ACTION_BUTTON && command_bar->get_selected_action() > 0
    && event->get_mode() == INPUT_MODE)
 {
    if(obj)
       event->select_obj(obj, NULL, game_type == NUVIE_GAME_U6 ? &use_square : NULL);
    else if(u6_in_grid(x, y) && event->u6_empty_inventory_pick())
       return GUI_YUM; // [U6 orig] §220n: the command's own "nothing"
    else
    {
       Game::get_game()->get_scroll()->display_string("nothing!\n");
       event->endAction(true);
       event->set_mode(MOVE_MODE);
    }
    return  GUI_PASS;
 }

 // ABOEING
 if(actor && (button == USE_BUTTON || button == ACTION_BUTTON || button == DRAG_BUTTON))
   {
    if(obj) // FIXME: duplicating code in DollWidget
      {
       if(game_type == NUVIE_GAME_U6 && event->get_mode() == INPUT_MODE && event->get_last_mode() == USE_MODE)
       {
           event->select_view_obj(obj,actor,&use_square);
           return GUI_YUM;
       }
       // send to View
       if(callback_object->callback(INVSELECT_CB, this, obj) == GUI_PASS
          && button == DRAG_BUTTON)
           selected_obj = obj; // start dragging
       return GUI_YUM;
      }
    else if(button == USE_BUTTON && event->get_mode() == INPUT_MODE && u6_in_grid(x, y)
            && event->u6_empty_inventory_pick())
      return GUI_YUM; // [U6 orig] §220n: a left press on an empty slot (0x15EE1 -> 0x15747 -> 0x8E)
   }
 return GUI_PASS;
}

/* [U6 orig] plan 109 §513 2b-1: 0x1DF45 (1DF45.c:24, IDA 0x1DFC3-0x1DFDC): 07CE >= 4 && E6F6 <= 07CE + 8 -> 07CE -= 4, once */
void InventoryWidget::u6_1df45_correct()
{
 if(row_offset * 4 > 3 && u6_shown_count() <= (uint32)(row_offset * 4 + 8))
   {
    row_offset--;
    Redraw();
   }
}

/* [U6 orig] plan 109 S14c: ds:E6F6, the objects the grid lists (0x1DA30: direct, not readied; nuvie's grid_skip).
 * plan 109 §513 C1a: in classic U6 it is the original's cache - counted only where the original runs 0x1DA30 / 0x1D998
 * (ViewManager::u6_cache_count), with that call's root, which need not be the shown one */
uint32 InventoryWidget::u6_shown_count()
{
 Game *g = Game::get_game();
 if(g->get_game_type() == NUVIE_GAME_U6 && !g->is_new_style() && g->get_view_manager())
   return g->get_view_manager()->u6_cache_e6f6();
 U6LList *inventory = container_obj ? container_obj->container : (actor ? actor->get_inventory_list() : NULL);
 uint32 n = 0;
 if(inventory)
   for(U6Link *link = inventory->start(); link != NULL; link = link->next)
     if(!grid_skip((Obj *)link->data))
       n++;
 return n;
}

uint8 InventoryWidget::u6_count_listed(Actor *a, Obj *c)
{
 U6LList *inventory = c ? c->container : (a ? a->get_inventory_list() : NULL);
 uint8 n = 0;
 if(inventory)
   for(U6Link *link = inventory->start(); link != NULL; link = link->next)
     if(!grid_skip((Obj *)link->data))
       n++; // (uint8: ds:E6F6 is a byte)
 return n;
}

void InventoryWidget::u6_cache_shown()
{
 Game *g = Game::get_game();
 if(g && g->get_view_manager())
   {
    g->get_view_manager()->u6_cache_count(actor, container_obj);
    g->get_view_manager()->u6_cache_fill(actor, container_obj, true); // plan 109 §513 C2a: 0x1E272(E709) fills the slots too
   }
}

inline uint16 InventoryWidget::get_list_position(int x, int y)
{
 uint16 list_pos;

 list_pos = ((y - objlist_offset_y) / 16) * 4 + (x - objlist_offset_x) / 16;
 list_pos += row_offset * 4;

 return list_pos;
}

Obj *InventoryWidget::get_obj_at_location(int x, int y)
{
 uint8 location;
 U6LList *inventory;
 U6Link *link;
 Obj *obj =  NULL;
 uint16 i;

 if(x >= objlist_offset_x && y >= objlist_offset_y)
   {
    location = get_list_position(x,y); //find the postion of the object we hit in the inventory

    if(container_obj)
      inventory = container_obj->container;
    else
      inventory = actor->get_inventory_list();
    if(inventory == NULL)
      link = NULL;
    else
      link = inventory->start();

    for(i=0;link != NULL && i <= location;link=link->next)
     {
      obj = (Obj *)link->data;
      if(grid_skip(obj) == false)
        i++;
     }

    if(i > location && obj && grid_skip(obj) == false) // don't return readied or non existent objects
      return obj;
   }

 return NULL;
}

GUI_status InventoryWidget::MouseWheel(sint32 x, sint32 y)
{
#if SDL_VERSION_ATLEAST(2, 0, 0)
	int xpos, ypos;
    screen->get_mouse_location(&xpos, &ypos);

    xpos -= area.x;
    ypos -= area.y;
	if(xpos < 0 || ypos > area.y + area.h - 10)
		return GUI_PASS; // goes to InventoryView
#endif
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
    {
        if (y > 0)
        {
            up_arrow();
        }
        if (y < 0)
        {
            down_arrow();
        }

        selected_obj = NULL;
    }
    return GUI_YUM;
}

// change container, ready/unready object, activate arrows
GUI_status InventoryWidget::MouseUp(int x,int y,int button)
{

 CommandBar *command_bar = Game::get_game()->get_command_bar();

 if(button == USE_BUTTON || (button == ACTION_BUTTON
    && command_bar->get_selected_action() > 0)) // Exclude attack mode too
   {
    x -= area.x;
    y -= area.y;
    if(x >= icon_x && x <= icon_x + 15 && // hit top icon either actor or container
       y >= 0 && y <= 15)
      {
		Event *event = Game::get_game()->get_event();
		Event::U6PressPixel press(event);

		if(button == ACTION_BUTTON && event->get_mode() == MOVE_MODE)
		{
			// [U6 orig] one run per right press (0x16404-0x16418): not for a release whose press started
			// elsewhere, e.g. on the inventory body or the map, where it already ran (plan 46)
			if(game_type == NUVIE_GAME_U6 && (icon_right_press == 0
			   || icon_right_press != GUI::get_gui()->get_right_release_id()))
				return GUI_PASS;
			if(game_type == NUVIE_GAME_U6) press.take(event->u6_right_px, event->u6_right_py); // [U6 orig] plan 109 §513 4b-3q1: the 0xA9's own poll, not a held move since
			if(command_bar->try_selected_action_a9() == false) // start new action
				return GUI_PASS; // false if new event doesn't need target
		}

		if(event->can_target_icon())
		{
			MapCoord square(0,0xFFFF); // [U6 orig] top container icon (0x15747)
			if(is_showing_container() && event->get_last_mode() != PUSH_MODE)
				event->select_obj((Obj *)container_obj, actor, game_type == NUVIE_GAME_U6 ? &square : NULL);
			else if(is_showing_container() && get_container()->get_engine_loc() == OBJ_LOC_CONT)
				event->select_obj((Obj *)get_container()->parent, actor, game_type == NUVIE_GAME_U6 ? &square : NULL);
			else
				event->select_actor(actor, true);
			 return GUI_YUM;
		}

			 if(is_showing_container())
				 u6_leave_container(); //return to previous container or main actor inventory (U6: 0x171D9)
			 else if(!event->using_control_cheat())
				 Game::get_game()->get_view_manager()->u6_top_to_party(); // [U6 orig] 0x171B7: the party list, 04B3 = 0

       Redraw();
      }
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	{
		if(HitRect(x,y,arrow_rects[0])) //up arrow hit rect
			up_arrow();
		else if(HitRect(x,y,arrow_rects[1]) //down arrow hit rect
		        // [U6 orig] plan 109 §513 C1a: 1595D.c 57-58 - the press becomes the key 0x96 only when E6F6 - 07CE > 12
		        && (Game::get_game()->is_new_style() || (int)u6_shown_count() - (int)row_offset * 4 > 12))
			down_arrow();
	}

    // only act now if objects can't be used with DoubleClick
    if(selected_obj && !Game::get_game()->get_map_window()->is_doubleclick_enabled())
        try_click();
    else if(selected_obj)
      {
        wait_for_mouseclick(USE_BUTTON);
        ready_obj = selected_obj;
      }
   }

 selected_obj = NULL;

 return GUI_YUM;
}

bool InventoryWidget::up_arrow()
{
 if(row_offset > 0)
  {
   row_offset--;
   if(game_type == NUVIE_GAME_U6)
     {   // [U6 orig] plan 109 §513: 0x1E48E then 0x1DF45's one-row correction (1DF45.c:24) on the listed objects E6F6
      uint32 n = u6_shown_count();
      if(row_offset * 4 > 3 && n <= (uint32)(row_offset * 4 + 8))
        row_offset--;
      if(Game::get_game()->get_view_manager()->u6_latent_scroll_hang())
        return true; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3a: 0x1E48E -> 0x1DF45 hangs at the window's first glyph cell
     }
   Redraw();
   Game::get_game()->get_view_manager()->u6_status_number(false); // [U6 orig] 0x1E48E (up): the page move redraws 0x1DF45 (plan 109i-39b2)
   if(game_type == NUVIE_GAME_U6) Game::get_game()->get_view_manager()->u6_ptext_seed_1df45(); // (C3-1b)
   if(game_type == NUVIE_GAME_U6) Game::get_game()->get_view_manager()->u6_e70f_capture(); // [U6 orig] plan 109 §513 2b: the bare 0x1DF45's grid (no 0x1E272)
   return true;
  }

 return false;
}

bool InventoryWidget::down_arrow()
{
 uint32 num_objects;
 if(container_obj)
    num_objects = container_obj->container_count_objects();
 else
    num_objects = actor->inventory_count_objects(false);

 if(game_type == NUVIE_GAME_U6)
   {
    // [U6 orig] plan 109 §513: 0x1E45A pages down while 07CE + 4 < E6F6 (the listed objects), then 0x1DF45 draws - its
    // 1DF45.c:24 puts the page one row back once when 07CE > 3 && E6F6 <= 07CE + 8 (the grid would show fewer than 9):
    // the page may end where it was, the redraw (the status number, the doll) happens all the same
    num_objects = u6_shown_count(); // E6F6: the grid's listed objects (grid_skip), not readied / hidden ones
    if((uint32)(row_offset * 4 + 4) >= num_objects)
      return false;
    row_offset++;
    if(row_offset * 4 > 3 && num_objects <= (uint32)(row_offset * 4 + 8))
      row_offset--;
    if(Game::get_game()->get_view_manager()->u6_latent_scroll_hang())
      return true; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3a: 0x1E45A -> 0x1DF45 hangs at the window's first glyph cell
    Redraw();
    Game::get_game()->get_view_manager()->u6_status_number(false); // [U6 orig] 0x1E45A (down) (plan 109i-39b2)
    Game::get_game()->get_view_manager()->u6_ptext_seed_1df45(); // (C3-1b)
    Game::get_game()->get_view_manager()->u6_e70f_capture(); // [U6 orig] plan 109 §513 2b: the bare 0x1DF45's grid (no 0x1E272)
    return true;
   }
 if(num_objects - row_offset * 4 > 12)
   {
    row_offset++;
    Redraw();
    Game::get_game()->get_view_manager()->u6_status_number(false); // [U6 orig] 0x1E45A (down) (plan 109i-39b2)
    return true;
   }

 return false;
}

GUI_status InventoryWidget::MouseMotion(int x,int y,Uint8 state)
{
 Tile *tile;

 if(selected_obj && !dragging && Game::get_game()->is_dragging_enabled())
   {
    dragging = true;
    tile = tile_manager->get_tile(obj_manager->get_obj_tile_num(selected_obj)+selected_obj->frame_n);
    return gui_drag_manager->start_drag(this, GUI_DRAG_OBJ, selected_obj, tile->data, 16, 16, 8);
   }

	return GUI_PASS;
}

void InventoryWidget::drag_drop_success(int x, int y, int message, void *data)
{
 DEBUG(0,LEVEL_DEBUGGING,"InventoryWidget::drag_drop_success()\n");
 dragging = false;

// handled by drop target
// if(container_obj)
//   container_obj->container->remove(selected_obj);
// else
//   actor->inventory_remove_obj(selected_obj);

 selected_obj = NULL;
 Redraw();
}

void InventoryWidget::drag_drop_failed(int x, int y, int message, void *data)
{
 DEBUG(0,LEVEL_DEBUGGING,"InventoryWidget::drag_drop_failed()\n");
 dragging = false;
 selected_obj = NULL;
}

bool InventoryWidget::drag_set_target_obj(int x, int y)
{
	if(x >= 32 && x < 48 && y < 16)
	{
		target_obj = NULL;
		target_cont = get_prev_container(); //returns parent container or NULL if we're back at the inventory.
		target_up = true;
	}
	else if(x >= objlist_offset_x && y >= objlist_offset_y)
	{
		target_obj = get_obj_at_location(x,y);
		target_cont = get_container();
		target_up = false;
	}
	else
	{
		return false;
	}

	return true;
}

bool InventoryWidget::drag_accept_drop(int x, int y, int message, void *data)
{
 GUI::get_gui()->force_full_redraw();
 DEBUG(0,LEVEL_DEBUGGING,"InventoryWidget::drag_accept_drop()\n");
 if(message == GUI_DRAG_OBJ)
   {
    Obj *obj = (Obj*)data;
    x -= area.x;
    y -= area.y;
    // always this drop's hit: a refused drop used to leave target_obj set for the next one (plan 28 22.7)
    {
      if(drag_set_target_obj(x, y) == false)
      {
          DEBUG(0,LEVEL_WARNING,"InventoryWidget: Didn't hit any widget object targets!\n");
          return false;
      }
    }
    // [U6 orig] an object held by a party member: the drop becomes the keyboard Move (Event::u6_drag_inv, plan 28 22)
    U6DragResult u6drag = Game::get_game()->get_event()->u6_drag_inv_check(obj, target_up ? NULL : target_obj,
                                                                          target_up ? container_obj : target_cont, actor); // a map object: Get first (plan 35)
    if(u6drag == U6DRAG_REFUSED)
    {
        target_obj = NULL;
        return false;
    }
    if(u6drag == U6DRAG_DONE)
        return true;
    Actor *src_actor = Game::get_game()->get_player()->get_actor();

    if(obj->get_actor_holding_obj() == actor)
        src_actor = actor;
    else if(!obj->is_in_inventory() && actor == Game::get_game()->get_player()->get_actor())
    {
        Game::get_game()->get_scroll()->display_string("Get-");
        Game::get_game()->get_scroll()->display_string(obj_manager->look_obj(obj, OBJ_SHOW_PREFIX));
    }
    else
        Game::get_game()->get_event()->display_move_text(actor, obj);

    if(!obj->is_in_inventory()
       && !Game::get_game()->get_map_window()->can_get_obj(actor, obj))
    {
        Game::get_game()->get_scroll()->message("\n\nblocked\n\n");
        return false;
    }
    if((Game::get_game()->get_usecode()->has_getcode(obj)
        && !Game::get_game()->get_usecode()->get_obj(obj, actor))
       || !Game::get_game()->get_event()->can_move_obj_between_actors(obj, src_actor, actor))
    {
        Game::get_game()->get_scroll()->message("\n\n");
    	return false;
    }
    else if(!obj->is_in_inventory()
            && obj_manager->obj_is_damaging(obj, Game::get_game()->get_player()->get_actor()))
    {
        Game::get_game()->get_player()->subtract_movement_points(3);
        return false;
    }
    else if(src_actor != actor || !obj->is_in_inventory())
        Game::get_game()->get_scroll()->message("\n\n");

    if(src_actor != actor) // get plus move
         Game::get_game()->get_player()->subtract_movement_points(8);
    else if(!obj->is_in_inventory()) // get
         Game::get_game()->get_player()->subtract_movement_points(3);

    UseCode *usecode = Game::get_game()->get_usecode();
    if(usecode->is_chest(obj) && obj->frame_n == 0) //open chest
        obj->frame_n = 1; //close the chest

    DEBUG(0,LEVEL_DEBUGGING,"Drop Accepted\n");
    return true;
   }

 DEBUG(0,LEVEL_DEBUGGING,"Drop Refused\n");
 return false;
}

void InventoryWidget::drag_perform_drop(int x, int y, int message, void *data)
{
 DEBUG(0,LEVEL_DEBUGGING,"InventoryWidget::drag_perform_drop()\n");
 Obj *obj;

 x -= area.x;
 y -= area.y;

 if(message == GUI_DRAG_OBJ)
   {
    DEBUG(0,LEVEL_DEBUGGING,"Drop into inventory.\n");
    obj = (Obj *)data;

	// the up icon: the shown container is container_obj (target_cont holds its parent)
	if(Game::get_game()->get_event()->u6_drag_inv(obj, actor, target_up ? NULL : target_obj,
	                                              target_up ? container_obj : target_cont, target_up) != U6DRAG_LEGACY)
	{
		Redraw();
		Game::get_game()->get_map_window()->updateBlacking();
		target_obj = NULL;
		target_up = false;
		return;
	}
	if(target_obj && obj_manager->can_store_obj(target_obj, obj))
	{
		obj_manager->moveto_container(obj, target_obj);
	}
	else if(target_cont && obj_manager->can_store_obj(target_cont, obj))
	{
		obj_manager->moveto_container(obj, target_cont);
	}
    else
    {
    	if(obj->is_readied())
    		Game::get_game()->get_event()->unready(obj);
    	else
    		obj_manager->moveto_inventory(obj, actor);
    }

    Redraw();
   }

 Game::get_game()->get_map_window()->updateBlacking();
 target_obj = NULL;

 return;
}

void InventoryWidget::drag_draw(int x, int y, int message, void* data)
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

void InventoryWidget::try_click()
{
	Event *event = Game::get_game()->get_event();
	UseCode *usecode = Game::get_game()->get_usecode();
	if(!selected_obj)
		selected_obj = ready_obj;
	if(!selected_obj)
		return;
	bool locked_chest = usecode->is_chest(selected_obj)
		&& (game_type == NUVIE_GAME_U6 ? (selected_obj->frame_n & 2) != 0 : selected_obj->frame_n > 1);
	if(event->get_mode() == ATTACK_MODE)
		event->cancelAction();
	else if(game_type == NUVIE_GAME_U6 && locked_chest)
	{
		// [U6 orig] 0x1595D / 0x15B90: refuse without readying or changing the displayed container.
		Game::get_game()->get_scroll()->display_string("It's locked.\n\n");
		Game::get_game()->get_scroll()->display_prompt();
	}
	else if(usecode->is_container(selected_obj) && !locked_chest) // open up the container.
	{
		if(game_type == NUVIE_GAME_U6)
		{
			// [U6 orig] plan 109 §513 2b-2: 0x1595D's trap first (1595D.c:36-42), then 0xA0 -> 0x171DE -> 0x171E4
			Obj *c = selected_obj;
			if(usecode->is_chest(c) && c->frame_n == 1
			   && usecode->window_open_trap(c, actor) && !Game::get_game()->is_new_style()
			   && (event->get_mode() == MOVE_MODE || event->get_mode() == EQUIP_MODE))
			{
				// A command may have started while the click was waiting for MouseDelayed.
				// [U6 orig] 0x15BF4 -> 0x31F33, then ds:05B6 "\n%s:\n%>" at 0x15C08-0x15C0C.
				Game::get_game()->get_scroll()->display_string("\n");
				Game::get_game()->get_scroll()->display_prompt();
			}
			u6_enter_container(c);
		}
		else
		{
			container_obj = selected_obj;
			if(usecode->is_chest(container_obj) && selected_obj->frame_n == 1)
				usecode->window_open_trap(container_obj, actor);   // [U6 orig] 0x1595D (plan 109)
		}
		Redraw();
	}
	else // attempt to ready selected object.
	{
		event->ready(selected_obj, actor);
		Redraw();
	}
	ready_obj = NULL;
	selected_obj = NULL;
}

/* Use object. */
GUI_status InventoryWidget::MouseDouble(int x, int y, int button)
{
    // we have to check if double-clicks are allowed here, since we use single-clicks
    if(!Game::get_game()->get_map_window()->is_doubleclick_enabled())
        return(GUI_PASS);
    Obj *obj = selected_obj;

    ready_obj = NULL;
    selected_obj = NULL;

    if(!actor)
        return(GUI_YUM);
    if(!obj)
        return(MouseUp(x, y, button)); // probably hit an arrow

    MapCoord square(((y-area.y-objlist_offset_y)/16)*4+(x-area.x-objlist_offset_x)/16+1,0xFFFF);
    Game::get_game()->get_view_manager()->double_click_obj(obj,game_type == NUVIE_GAME_U6 ? &square : NULL);
    return(GUI_PASS);
}

GUI_status InventoryWidget::MouseClick(int x, int y, int button)
{
    return(MouseUp(x, y, button));
}

// change container, ready/unready object, activate arrows
GUI_status InventoryWidget::MouseDelayed(int x, int y, int button)
{
    if(ready_obj)
        try_click();
    return GUI_PASS;
}
