/*
 *  InventoryView.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Tue May 13 2003.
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
#include "nuvieDefs.h"

#include "Screen.h"
#include "U6LList.h"
#include "GUI_button.h"
#include "DollWidget.h"
#include "InventoryWidget.h"
#include "InventoryView.h"
#include "U6ObjListBridge.h"
#include "Party.h"
#include "Font.h"
#include "Actor.h"
#include "Event.h"
#include "MsgScroll.h"
#include "MapWindow.h"
#include "UseCode.h"
#include "ViewManager.h"
#include "Keys.h"
#include "ActorManager.h"

static const char combat_mode_tbl[][8] = {"COMMAND", " FRONT", "  REAR", " FLANK", "BERSERK", "RETREAT", "ASSAULT"};
static const char combat_mode_tbl_se[][6] = {"CMND", "RANGE", "FLEE", "CLOSE"};
static const char combat_mode_tbl_md[][6] = {"CMND", "RANGE", "FLEE", "ATTK"};
#define MD Game::get_game()->get_game_type()==NUVIE_GAME_MD

InventoryView::InventoryView(Configuration *cfg) : View(cfg),
   doll_widget(NULL), inventory_widget(NULL), combat_button(NULL)
{
 cursor_pos.area = INVAREA_LIST;
 u6_e70d_view = false;
 cursor_pos.x = cursor_pos.y = 0;
 cursor_pos.px = cursor_pos.py = 0;
 cursor_tile = NULL;
 show_cursor = false;
 is_party_member = false;
 picking_pocket = false;
 outside_actor = NULL;
 lock_actor = false;
 u6_content_version=0;
}

InventoryView::~InventoryView()
{
}

bool InventoryView::set_party_member(uint8 party_member)
{
 ++u6_content_version;
 if(lock_actor || party_member >= party->get_party_size())
 {
   return false;
 }

 ViewManager *u6vm = Game::get_game()->get_view_manager();
 if(u6_oob_view && u6vm && u6vm->u6_oob_carry > 0 && u6vm->u6_oob >= 0)
   { // plan 109 §513 W6-1b-2b-1: a copy of 04B3 (e.g. the doll style reset) - the out-of-roster panel stays as drawn
    View::set_party_member(party_member);
    Actor *root = outside_actor; bool icons = u6_oob_icons; std::string nm = u6_oob_name; Actor *cb = u6_oob_combat;
    u6_show_oob(root, icons, nm, cb);
    return true;
   }
 picking_pocket = false;
 u6_e70d_view = false;
 u6_oob_view = false;

 if(View::set_party_member(party_member)
    && !Game::get_game()->get_event()->using_control_cheat())
  {
   is_party_member = true;
   if(doll_widget)
     doll_widget->set_actor(party->get_actor(cur_party_member));
   if(inventory_widget)
     inventory_widget->set_actor(party->get_actor(cur_party_member));

   show_buttons();
   if(Game::get_game()->get_view_manager()->get_current_view() == this)
     {
      Game::get_game()->get_view_manager()->u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x1716A -> 13A67 0x92 -> 0x1E2B5 -> 0x1E272
      Game::get_game()->get_view_manager()->u6_status_number(false); // [U6 orig] 0x1716A: a shown member change (plan 109i-39b2)
     }
   Game::get_game()->get_event()->u6_note_inventory_root(); // §220m: only while shown (ds:E709)
   if(Game::get_game()->get_view_manager()->get_current_view() == this)
     Game::get_game()->get_view_manager()->u6_e70f_capture(); // (its 0x1DF45's grid, E709 the new member)

   if(combat_button)
   {
     if(cur_party_member == 0) // §219r: the slot shown (the solo clamp)
       combat_button->Hide();
     else
       combat_button->Show();
   }
   
   return true;
  }
 is_party_member = false;
 hide_buttons();

 if(actor_button) actor_button->Show();

 return false;
}

/* [U6 orig] plan 109 §513 2c-1: 0x1E2B5 with E70D set - E709 = E70D whatever that actor is now (a party member too):
 * its grid and doll, no name and no member arrows; 04B3 (the member slot) is not changed */
void InventoryView::u6_show_e70d(Actor *a)
{
 // (the status / actor button hidden too: 0x1E2B5 draws none of the member icons with E70D set)
 ++u6_content_version;
 if(lock_actor || a == NULL)
   return;
 picking_pocket = false;
 is_party_member = false;
 outside_actor = a;
 if(doll_widget)
   doll_widget->set_actor(a);
 if(inventory_widget)
   inventory_widget->set_actor(a);
 Game::get_game()->get_event()->u6_note_inventory_root();
 hide_buttons();
 if(actor_button) actor_button->Hide();
 u6_e70d_view = true;
 u6_oob_view = false;
}

/* [U6 orig] plan 109 §513 W6-1b-2b-1: 0x1E2B5 with 04B3 = N past the roster (1E2B5.c 16-53): with E70D 0 (before the write) the
 * name at ds:3236 + 0xE N and the icons 0x183 (04B3 > 0), 0x180, 0x181, 0x187 (04B3 != 0) - 0x184 (04B3 < 8E50 - 1) never;
 * the root = E709 after the E6F9 + N write (an actor: roster bytes and E70D are actor numbers); 0x1D40C's combat line of A */
/* [U6 orig] plan 109 §513 R2b-2b: 0x1E2B5 with E70D set, up to its store 0x1E435 (IDA 0x1E2E3-0x1E301, 1E2B5.c 14-30): the fill
 * entry 0x12 (x 0xA8..0x138, y 6..0x67, inclusive - the driver 45AA:2ADF), 0x3973F's figure 0x170..0x173 at (0xC0, 0x20), "E:" at
 * (9, 0) and "I:" at (9, 9) through 0x1753A - "I:" still in its word buffer (no flush before the hang: measured, r2b2/b1).
 * Drawn on the screen surface over the last frame; nothing else of the panel (no name / icons / slots / grid / weights) */
void InventoryView::u6_draw_hang_frame()
{
 ViewManager *vm = Game::get_game()->get_view_manager();
 const int ox = area.x - 176, oy = area.y - 8; // (the panel's own offset: game offsets + original-plus, ViewManager.cpp:112-118)
 screen->fill(bg_color, 0xA8 + ox, 6 + oy, 0x138 - 0xA8 + 1, 0x67 - 6 + 1);
 if(doll_widget)
   doll_widget->u6_draw_figure();
 ViewManager::U6PanelText t;
 t.cursor(9, 0); t.put('E'); t.put(':');
 t.cursor(9, 9); t.put('I'); t.put(':'); // (buffered: not in the cells)
 vm->u6_draw_cells(t, 9, 9, bg_color);
}

/* [U6 orig] plan 109 §513 R2b-2b3a: 0x1E2B5 with E70D set and its store ECC4 lo := 0 (the block pointer -> the jump table), then
 * 0x1DF45 drawn as usual - its 17494 flushes "I:" (entry 0x1E reads the block at cs:0052 directly), the grid fill, 0x1DB44's slots,
 * E709's icon, the cells - until the first plot through entry 9 (now 45AA:3154: the RLE loop 317D..318F, r2b2/b3/ecc4q) at cell k */
void InventoryView::u6_draw_ecc4_hang_frame(int k, bool stack)
{
 ViewManager *vm = Game::get_game()->get_view_manager();
 const int ox = area.x - 176, oy = area.y - 8;
 screen->fill(bg_color, 0xA8 + ox, 6 + oy, 0x138 - 0xA8 + 1, 0x67 - 6 + 1);
 if(doll_widget)
   doll_widget->u6_draw_figure();
 ViewManager::U6PanelText t;
 t.cursor(9, 0); t.put('E'); t.put(':');
 t.cursor(9, 9); t.put('I'); t.put(':');
 t.put(-1); // (0x1DF45's 17494 flush)
 vm->u6_draw_cells(t, 9, 9, bg_color);
 screen->fill(bg_color, area.x + (0xF8 - 0xB0), area.y + (0x10 - 0x08), 0x137 - 0xF8 + 1, 0x4F - 0x10 + 1);
 if(doll_widget)
   doll_widget->u6_draw_slots();
 if(inventory_widget)
   inventory_widget->u6_draw_1df45_hang(k, stack);
}

/* [U6 orig] plan 109 §513 R2b-2b3b-1b-1: 0x1E2B5 (E70D 0) after the latent state - the fill, the name, the figure, "E:" / "I:" (buffered),
 * the command icons (1E2B5.c 20-36), then 0x1E272 -> 0x1DF45: the flush, the grid fill, 0x1DB44's slots, E709's icon, cells 0..k-1 and
 * cell k's 0x19B (a stack class) - its first plot hangs (r2b2/b8/ecc4/VGA_FAIL). No arrows / weights / combat mode (drawn after) */
void InventoryView::u6_draw_latent_hang_frame(int k, bool stack)
{
 ViewManager *vm = Game::get_game()->get_view_manager();
 const int ox = area.x - 176, oy = area.y - 8;
 screen->fill(bg_color, 0xA8 + ox, 6 + oy, 0x138 - 0xA8 + 1, 0x67 - 6 + 1);
 ViewManager::U6PanelText t;
 if(is_party_member && party)
   {
    // 1E2B5.c 17-19: "%s\n" at (0, (0x11 - len) >> 1) through 0xB6BE (display_name centres by pixels: 4 further right for "Iolo")
    const char *nm = party->get_actor_name(cur_party_member);
    const size_t len = nm ? strlen(nm) : 0;
    int ncol = (int)(((0x11 - (unsigned)len) & 0xFFFF) >> 1);
    if(ncol > 17) ncol = 17;
    t.cursor(0, ncol); for(size_t i = 0; i < len; i++) t.put((uint8)nm[i]); t.put('\n');
   }
 if(doll_widget)
   doll_widget->Display(true); // (the figure and the slots: 0x1DB44 draws the slots over it - the same pixels)
 GUI_Button *b[5] = { left_button, party_button, actor_button, right_button, combat_button };
 for(int i = 0; i < 5; i++)
   if(b[i] && b[i]->Status() == WIDGET_VISIBLE)
     b[i]->Display(true);
 t.cursor(9, 0); t.put('E'); t.put(':');
 t.cursor(9, 9); t.put('I'); t.put(':');
 t.put(-1); // (0x1DF45's 17494 flush)
 vm->u6_draw_cells(t, 0, 9, bg_color);
 screen->fill(bg_color, area.x + (0xF8 - 0xB0), area.y + (0x10 - 0x08), 0x137 - 0xF8 + 1, 0x4F - 0x10 + 1);
 if(inventory_widget)
   inventory_widget->u6_draw_1df45_hang(k, stack);
}

/* [U6 orig] plan 109 §513 R2b-2b3b-1b-3a: 0x1E45A / 0x1E48E -> 0x1DF45 alone: the grid fill (0xF8,0x10)-(0x137,0x4F), 0x1DB44's slots,
 * E709's icon, the window's cells 0..k-1 and cell k's 0x19B (a stack class) - the rest (name, figure, icons, "E:" / "I:" and numbers,
 * arrows) stays as the last page drew it (1DF45.c 13-60; arrows only after the cells) */
void InventoryView::u6_draw_scroll_hang_frame(int k, bool stack)
{
 screen->fill(bg_color, area.x + (0xF8 - 0xB0), area.y + (0x10 - 0x08), 0x137 - 0xF8 + 1, 0x4F - 0x10 + 1);
 if(doll_widget)
   doll_widget->u6_draw_slots();
 if(inventory_widget)
   inventory_widget->u6_draw_1df45_hang(k, stack);
}

void InventoryView::u6_show_oob(Actor *root, bool icons, const std::string &name, Actor *combat)
{
 ++u6_content_version;
 if(lock_actor || root == NULL)
   return;
 picking_pocket = false;
 is_party_member = false;
 outside_actor = root;
 if(doll_widget)
   doll_widget->set_actor(root);
 if(inventory_widget)
   inventory_widget->set_actor(root);
 Game::get_game()->get_event()->u6_note_inventory_root();
 hide_buttons();
 if(icons)
   {
    if(left_button) left_button->Show();
    if(party_button) party_button->Show();
    if(actor_button) actor_button->Show();
    if(combat_button) combat_button->Show();
   }
 else if(actor_button)
   actor_button->Hide();
 u6_e70d_view = false;
 u6_oob_view = true;
 u6_oob_icons = icons;
 u6_oob_name = name;
 u6_oob_combat = combat;
 Redraw();
}

bool InventoryView::set_actor(Actor *actor, bool pickpocket, bool u6_as_outsider)
{
  ++u6_content_version;
  if(lock_actor)
    return false;

   // [U6 orig] plan 109 §513 P1: 0x24235 sets E70D to any target, a party member too (24235.c 48-53) - its 0x1E2B5 draws that
   // actor's inventory as E70D's (no name / icons, 04B3 kept), EBB5 1 during the pick: the outsider route below
   if(party->contains_actor(actor) && !u6_as_outsider)
   {
     // [U6 orig] plan 109i-42 §219r: a target's inventory (e.g. Pickpocket 0x24235) is drawn for that actor directly,
     // not through the solo panel clamp of 0x13A67
     u6_solo_clamp_off = true;
     set_party_member(party->get_member_num(actor));
     u6_solo_clamp_off = false;
     return true;
   }
   picking_pocket = pickpocket;
   is_party_member = false;
   outside_actor = actor;
   u6_e70d_view = false;
   u6_oob_view = false;
   if(doll_widget)
     doll_widget->set_actor(actor);
   if(inventory_widget)
     inventory_widget->set_actor(actor);
   Game::get_game()->get_event()->u6_note_inventory_root(); // §220m: only while shown (ds:E709 = E70D's actor)

   if(picking_pocket)
   {
    if(actor_button) actor_button->Hide();
   }
   hide_buttons();

   return true;
}

bool InventoryView::init(Screen *tmp_screen, void *view_manager, uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om)
{
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	View::init(x,y,f,p,tm,om);
 else
	View::init(x,y-2,f,p,tm,om);

 doll_widget = new DollWidget(config, this);
 doll_widget->init(party->get_actor(cur_party_member), 0, 8, tile_manager, obj_manager, true);

 AddWidget(doll_widget);

 inventory_widget = new InventoryWidget(config, this);
 inventory_widget->init(party->get_actor(cur_party_member), 64, 8, tile_manager, obj_manager, font);

 AddWidget(inventory_widget);

 add_command_icons(tmp_screen, view_manager);

 cursor_tile = tile_manager->get_cursor_tile();


 return true;
}


void InventoryView::PlaceOnScreen(Screen *s, GUI_DragManager *dm, int x, int y)
{
 GUI_Widget::PlaceOnScreen(s,dm,x,y);
 update_cursor(); // initial position; uses area
}


void InventoryView::Display(bool full_redraw)
{
	U6DrvBlock::Panel as_printed(update_display); // plan 115a
	full_redraw = true;
 if(full_redraw || update_display)
   {
    Game::get_game()->get_view_manager()->u6_fill_panel_margin(0x138); // [U6 orig] plan 109 §513 N12: 0x1E2B5's fill (1E2B5.c 14)
    if(MD)
        fill_md_background(lock_actor ? 7 : bg_color, area);
    else
        screen->fill(bg_color, area.x, area.y, area.w, area.h);

    if(is_party_member)
        display_combat_mode();
    else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style()
            && (u6_e70d_view || (picking_pocket && Game::get_game()->get_view_manager()->u6_e70d_actor() == outside_actor)))
        display_combat_mode(); // [U6 orig] plan 109 §513 P1: 0x1E2B5 always ends with 0x1D40C - roster[04B3]'s mode, E70D or not (1D40C.c 17-24)
    if(u6_oob_view)
        u6_display_oob_text();
    else
        display_name();
    display_inventory_weights();
   }

 bool low = false;
 DisplayChildren(full_redraw);
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   {
    // plan 109 §513 W1: the weight line as 0xB6BE's cells, after the command icons (0x1E2B5 draws them first, 1E2B5.c 28)
    ViewManager *vm = Game::get_game()->get_view_manager();
    ViewManager::U6PanelText w;
    vm->u6_weight_cells(inventory_widget ? inventory_widget->get_actor() : NULL, true, w);
    vm->u6_draw_cells(w, 9, 10, bg_color);
    low = show_cursor && cursor_tile != NULL && vm->u6_page_cursor_low(); // (4b-3o2: the spell page was drawn after the cursor)
    vm->u6_ptext_draw(low ? cursor_tile->data : NULL, cursor_pos.px, cursor_pos.py); // plan 109 §513 C3-1b: the text 0xB6BE kept on the panel
   }

 if(full_redraw || update_display)
   {
    update_display = false;
    screen->update(area.x, area.y, area.w, area.h);
   }

 if(show_cursor && cursor_tile != NULL && !low)
   {
    screen->blit(cursor_pos.px, cursor_pos.py, (unsigned char *)cursor_tile->data,
                 8, 16, 16, 16, true, NULL);
    screen->update(cursor_pos.px, cursor_pos.py, 16, 16);
   }
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   Game::get_game()->get_view_manager()->u6_ptext_glyph(); // (4b-3o3: 0x154AE's glyph over the cursor)

 return;
}

/* [U6 orig] plan 109 §513 W6-1b-2b-1: 0x16125(0) erasing the cursor on the command row redraws that cell's icon by 04B3
 * (16125.c: 0x183 / 0x187 if 04B3 != 0, 0x184 if 04B3 != 8E50 - 1, 0x180 / 0x181) - past the roster all five, so the
 * right arrow 0x1E2B5 left out appears once the cursor has been on it */
Actor *InventoryView::u6_oob_root()
{
 return u6_oob_view && inventory_widget ? inventory_widget->get_actor() : NULL;
}

void InventoryView::u6_oob_restore_icon(bool need_shown)
{
 if(!u6_oob_view || cursor_pos.area != INVAREA_COMMAND || (need_shown && !get_show_cursor()))
   return;
 GUI_Button *b[5] = { left_button, party_button, actor_button, right_button, combat_button };
 if(cursor_pos.x < 5 && b[cursor_pos.x])
   b[cursor_pos.x]->Show();
}

/* [U6 orig] plan 109 §513 W6-1b-2b-1: the name "%s\n" at (0, (0x11 - len) >> 1 in 16 bits, 0x174CF's clamp to 17) through 0xB6BE
 * (1E2B5.c 16-20, E70D 0 only) and 0x1D40C's combat mode of A at (0xB, (8 - L) / 2 + 10) (1D40C.c 18-24) - a mode outside the
 * table's seven names reads other words in the original: not drawn (traced) */
void InventoryView::u6_display_oob_text()
{
 ViewManager *vm = Game::get_game()->get_view_manager();
 ViewManager::U6PanelText t;
 if(u6_oob_icons)
   {
    int col = (int)(((0x11 - (unsigned)u6_oob_name.size()) & 0xFFFF) >> 1);
    if(col > 17) col = 17;
    t.cursor(0, col);
    for(size_t k = 0; k < u6_oob_name.size(); k++) t.put((uint8)u6_oob_name[k]);
    t.put('\n');
   }
 if(u6_oob_combat)
   {
    static const char *mode_name[7] = { "COMMAND", "FRONT", "REAR", "FLANK", "BERSERK", "RETREAT", "ASSAULT" };
    uint8 k = get_combat_mode_index(u6_oob_combat);
    if(k < 7)
      {
       t.cursor(0xB, (8 - (int)strlen(mode_name[k])) / 2 + 10);
       for(const char *p = mode_name[k]; *p; p++) t.put((uint8)*p);
       t.put(-1);
      }
    else if(getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB combat mode index %d of actor %d outside the table (stop)\n", k, u6_oob_combat->get_actor_num()); // (test only)
   }
 t.put(-1);
 vm->u6_draw_cells(t, 0, 11, bg_color);
}

void InventoryView::display_name()
{
 char *name;
 int y_off = 0;
 if(Game::get_game()->get_game_type()==NUVIE_GAME_SE)
  y_off = 1;
 // [U6 orig] plan 109 §513 2c-1: 0x1E2B5 draws no name while E70D is set (Pickpocket's target)
 if(!is_party_member && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style()
    && (u6_e70d_view || Game::get_game()->get_view_manager()->u6_e70d_actor() == outside_actor))
  return;
 if(is_party_member)
  name = party->get_actor_name(cur_party_member);
 else if(picking_pocket)
  name = (char *) outside_actor->get_name();
 else
  name = (char *) Game::get_game()->get_player()->get_actor()->get_name(true);
 if(name == NULL)
  return;

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->is_orig_style())
   { // [U6 orig] plan 109 §513 N12 (N2): 0x1E2B5's "%s\n" at column (0x11 - len) >> 1 of 0xB6BE (1E2B5.c 17-19) - 4 px left of the pixel centre for an even length
    int ncol = (int)(((0x11 - (unsigned)strlen(name)) & 0xFFFF) >> 1);
    if(ncol > 17) ncol = 17;
    if(Game::get_game()->get_view_manager()->lang_draw(name, true, 0, ncol, 0, 0x11, 0x11)) // plan 136
      return;
    font->drawString(screen, name, area.x + ncol * 8, area.y + y_off);
    return;
   }
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style() // plan 136
    && Game::get_game()->get_view_manager()->lang_draw(name, true, 0, (0x11 - (int)std::min(strlen(name), (size_t)0x11)) / 2, 0, 0x11, 0x11))
  return;
 font->drawString(screen, name, area.x + ((136) - strlen(name) * 8) / 2, area.y + y_off);

 return;
}

void InventoryView::add_command_icons(Screen *tmp_screen, void *view_manager)
{
 Tile *tile;
 int y = 96;
 if(MD)
    y = 100;
 else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	y = 80;
 SDL_Surface *button_image;
 SDL_Surface *button_image2;
 //FIX need to handle clicked button image, check image free on destruct.

 tile = tile_manager->get_tile(MD?282:387); //left arrow icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 left_button = new GUI_Button(this, 0, y, button_image, button_image2, this);
 this->AddWidget(left_button);

 tile = tile_manager->get_tile(MD?279:384); //party view icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 party_button = new GUI_Button(view_manager, 16, y, button_image, button_image2, this);
 this->AddWidget(party_button);

 tile = tile_manager->get_tile(MD?280:385); //actor view icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 actor_button = new GUI_Button(view_manager, 2*16, y, button_image, button_image2, this);
 this->AddWidget(actor_button);

 tile = tile_manager->get_tile(MD?283:388); //right arrow icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 right_button = new GUI_Button(this, 3*16, y, button_image, button_image2, this);
 this->AddWidget(right_button);

 if(MD)
	tile = tile_manager->get_tile(285); //combat icon
 else if(Game::get_game()->get_game_type() == NUVIE_GAME_SE)
	tile = tile_manager->get_tile(365); //combat icon
 else
	tile = tile_manager->get_tile(391); //combat icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 combat_button = new GUI_Button(this, 4*16, y, button_image, button_image2, this); //FIX combat
 this->AddWidget(combat_button);

}

/* [U6 orig] plan 109 §513 C3-2: 0x1DF45 (1DF45.c 13-95) - the fill (*0x12)(0x4F, 0x137, 0x10, 0xF8): x 0xF8..0x137, y 0x10..0x4F;
 * the doll's eight slots 0x1DB44(0, 0) (no figure); E709's icon over 0x19B (0x15497 at 0x110, 0x10); the twelve cells; the
 * arrows (window 0xB6BE cells (3, 8) / (8, 8): 0x18 / 0x19 or a space); the weights - six spaces (ds:08AF) then only the
 * numbers (ds:08B6 "%d%/%ds") at cells (9, 2) / (9, 0xB); the "E:" / "I:" labels are 0x1E2B5's */
void InventoryView::u6_draw_1df45_parts()
{
 if(!inventory_widget || !doll_widget)
   return;
 U6DrvBlock::Panel as_printed(false, 1); // plan 115a
 screen->fill(bg_color, area.x + (0xF8 - 0xB0), area.y + (0x10 - 0x08), 0x137 - 0xF8 + 1, 0x4F - 0x10 + 1); // (the panel's origin 0xB0, 8)
 doll_widget->u6_draw_slots();
 inventory_widget->u6_draw_1df45_parts(bg_color);
 {
  // plan 109 §513 W1: 0x1DF45 prints only the numbers (the six spaces first) - through 0xB6BE's cells
  ViewManager::U6PanelText w;
  Game::get_game()->get_view_manager()->u6_weight_cells(inventory_widget->get_actor(), false, w);
  Game::get_game()->get_view_manager()->u6_draw_cells(w, 9, 10, bg_color);
 }
 screen->update(area.x, area.y, area.w, area.h);
}

void InventoryView::display_inventory_weights()
{
 uint8 strength;
 unsigned int inv_weight;
 unsigned int equip_weight;
 Actor *actor;
 if(is_party_member)
	actor = party->get_actor(cur_party_member);
 else if(picking_pocket || u6_e70d_view || u6_oob_view) // plan 109 §513 2c-1: E70D's actor's weights (W6-1b-2b-1: the root's)
	actor = outside_actor;
 else
	actor = Game::get_game()->get_player()->get_actor();
 char string[16]; //  "E:xx/xxs" ([U6 orig] up to "I:-3276/510s")

 strength = actor->get_strength();

 ViewManager *vm = Game::get_game()->get_view_manager();
 char u6_i[16];
 bool u6 = vm->u6_weight_strings(actor, string, u6_i, sizeof(string), true); // [U6 orig] 0x1E1FA / 0x1E245
 if(u6 && !Game::get_game()->is_new_style())
   return; // (plan 109 §513 W1: classic U6 draws them as 0xB6BE's cells after the children - Display)
 inv_weight = equip_weight = 0;
 if(!u6)
   {
    inv_weight = vm->get_display_weight(actor->get_inventory_weight());
    equip_weight = vm->get_display_weight(actor->get_inventory_equip_weight());
    snprintf(string,9,"E:%u/%us", equip_weight,strength);
   }
 font->drawString(screen, string, area.x, area.y+72);

 if(u6)
   snprintf(string, sizeof(string), "%s", u6_i);
 else
   snprintf(string,9,"I:%u/%us", inv_weight,strength*2);
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	font->drawString(screen, string, area.x+4*16+8, area.y+72);
 else
	font->drawString(screen, string, area.x, area.y+80);
}

void InventoryView::display_combat_mode()
{
 Actor *actor = party->get_actor(cur_party_member);

 uint8 index = get_combat_mode_index(actor);
 if(Game::get_game()->get_game_type() != NUVIE_GAME_U6)
 {
	int y_off = 96;
	if(MD)
		y_off = 100;
	Tile *tile;

// Avatar combat text background (where command button is for other party members)
	if(actor->get_actor_num() == 1 || actor->get_actor_num() == 0)
	{
		if(MD)
			tile = tile_manager->get_tile(284);
		else
			tile = tile_manager->get_tile(364);
		screen->blit(area.x+4*16, area.y + y_off, tile->data,8,16,16,16,true);
	}
	if(MD) // combat text background
		tile = tile_manager->get_tile(286);
	else // SE
		tile = tile_manager->get_tile(366);
	screen->blit(area.x+5*16, area.y + y_off, tile->data,8,16,16,16,true);
	screen->blit(area.x+6*16, area.y + y_off, tile->data,8,16,16,16,true); // reuse

	if(MD) // last combat text background
		tile = tile_manager->get_tile(287);
	else
		tile = tile_manager->get_tile(368);
	screen->blit(area.x+7*16, area.y + y_off, tile->data,8,16,16,16,true);

	if(MD)
		font->drawString(screen, combat_mode_tbl_md[index], area.x+5*16, area.y+101);
	else 
		font->drawString(screen, combat_mode_tbl_se[index], area.x+5*16, area.y+98);
 }
 else
   {
	if(index < 7)
	  {
		const char *mode = combat_mode_tbl[index];
		uint16 mode_x = area.x+5*16;
		if(Game::get_game()->get_game_type() == NUVIE_GAME_U6) // plan 115a: 0x1D40C puts the cursor there and prints the letters only
			for( ; *mode == ' '; mode++) mode_x += 8;
		if(Game::get_game()->is_new_style() || !Game::get_game()->get_view_manager()->lang_draw(mode, false, 11, (mode_x - area.x) / 8, 10, 8, 7)) // plan 136
			font->drawString(screen, mode, mode_x, area.y+88);
	  }
	else
	  {                                                     // plan 112s: a mode read through an altered pointer
		ViewManager::U6PanelText t;
		const std::string s = U6ObjListBridge::get()->mode_text(index);
		const int col = (8 - (int)s.size()) / 2 + 10;
		t.cursor(0xB, col < 0 ? 0 : col);
		for(size_t k = 0; k < s.size(); k++) t.put((uint8)s[k]);
		t.put(-1);
		Game::get_game()->get_view_manager()->u6_draw_cells(t, 0, 11, bg_color);
	  }
   }
}

/* Move the cursor around, ready or unready objects, select objects, switch
 * to container view, use command icons.
 */
GUI_status InventoryView::KeyDown(SDL_Keysym key)
{
    if(!show_cursor) // FIXME: don't rely on show_cursor to get/pass focus
        return(GUI_PASS);
    Event *u6ev = Game::get_game()->get_event();
    if(u6ev->u6_cast_extended_key(key))
        return GUI_YUM;
    KeyBinder *keybinder = Game::get_game()->get_keybinder();
    ActionType a = keybinder->get_ActionType(key);
    // [U6 orig] plan 109 S14a: 0x16399's inventory direction keys (302 / 307 / 331) erase the cursor - 0x16125(0) writes
    // B6B3 from the cell being left - before an accepted move; a scroll (0x95 / 0x96) erases nothing. The departure
    // cell's values are taken first and written once the cursor really moved (a diagonal is one move)
    // [U6 orig] plan 109 §513 W6-1a-2b-3b-1: the inventory cursor inside the Cast list (0492 = 2): its Enter and TAB are
    // 0x16399's there (Event); the directions move it as below
    if(u6ev->u6_cast_focus == 2 && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style()
       && !(u6ev->u6_ench_switched() && key.sym == SDLK_TAB && (key.mod & KMOD_SHIFT)))   // (PB-4b-5c-5d-4c-2: Shift+TAB is Event's)
    {
        const ActionKeyType kt = keybinder->GetActionKeyType(a);
        if(kt == DO_ACTION_KEY) { u6ev->u6_cast_inv_enter(); return GUI_YUM; }
        if(kt == TOGGLE_CURSOR_KEY) { u6ev->u6_cast_inv_tab(); return GUI_YUM; }
    }
    // [U6 orig] plan 109 §513 W6-1b-6a-2c-3b-2: the inventory cursor in a latched map Move's direction read (0492 = 2):
    // Enter / TAB / space / ESC are 0x16399's there (Event), the directions move it as below, another key ends the read
    if(u6ev->u6_mdir == 2 && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
    {
        const ActionKeyType kt = keybinder->GetActionKeyType(a);
        if(kt == DO_ACTION_KEY || (key.sym == SDLK_m && !(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))) // ('M': 16399.c 108-115)
          { u6ev->u6_mdir_inv_enter(); return GUI_YUM; }
        if(kt == TOGGLE_CURSOR_KEY) { u6ev->u6_mdir_inv_tab(); return GUI_YUM; }
        const bool dirk = kt == NORTH_KEY || kt == NORTH_EAST_KEY || kt == EAST_KEY || kt == SOUTH_EAST_KEY || kt == SOUTH_KEY
                          || kt == SOUTH_WEST_KEY || kt == WEST_KEY || kt == NORTH_WEST_KEY;
        if(!dirk) { if(u6ev->u6_mdir_inv_key(key)) return GUI_YUM; return GUI_PASS; }
    }
    // [U6 orig] plan 109 §513 PB-4b-5c-3b-2a: the inventory cursor in a spell's direction read (0492 = 2): the eight directions
    // (the arrows, Home / PgUp / End / PgDn, the keypad whatever NumLock - 39C2C.c 39-46) move it (16399.c 292-342, B6D9 as
    // 0x164F1); the other keys are 0x16399's there (Event::u6_sdir_inv_key)
    if(u6ev->u6_spell_dir_inv && !u6ev->u6_sdir_inv_active())
        { u6ev->u6_sdir_inv_left(false); return GUI_PASS; } // (the read gone: the cursor and the focus with it)
    if(u6ev->u6_spell_dir_inv && Game::get_game()->get_view_manager()->gumps_are_active())
        return GUI_PASS; // (nuvie's gumps first, as Event's branches)
    if(u6ev->u6_spell_dir_inv)
    {
        static const struct { SDL_Keycode k; sint8 d; } sdk[] = {
            {SDLK_UP, 0}, {SDLK_PAGEUP, 1}, {SDLK_RIGHT, 2}, {SDLK_PAGEDOWN, 3}, {SDLK_DOWN, 4}, {SDLK_END, 5}, {SDLK_LEFT, 6}, {SDLK_HOME, 7},
            {SDLK_KP_8, 0}, {SDLK_KP_9, 1}, {SDLK_KP_6, 2}, {SDLK_KP_3, 3}, {SDLK_KP_2, 4}, {SDLK_KP_1, 5}, {SDLK_KP_4, 6}, {SDLK_KP_7, 7} };
        static const sint8 sdx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, sdy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
        if(!(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
            for(size_t i = 0; i < sizeof(sdk) / sizeof(sdk[0]); i++)
                if(key.sym == sdk[i].k)
                {
                    if(Game::get_game()->user_paused()) return GUI_YUM;
                    u6ev->u6_b6d9 = sdk[i].d;
                    u6_cursor_move(sdx[sdk[i].d], sdy[sdk[i].d]);
                    return GUI_YUM;
                }
        if(u6ev->u6_sdir_inv_key(key)) return GUI_YUM;
        return GUI_PASS;
    }
    int u6_area0, u6_x0, u6_y0, u6_rec = 0, u6_px = 0, u6_py = 0;
    u6_cursor_cell(u6_area0, u6_x0, u6_y0);
    bool u6_dir = false, u6_have = u6ev->u6_panel_cursor_values(u6_rec, u6_px, u6_py);
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
    {   // [U6 orig] plan 109 S14c: the original's graph, one move per key (a diagonal too); B6D9 set as 0x164F1 does
        static const sint8 kdx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, kdy[8] = {-1, -1, 0, 1, 1, 1, 0, -1}; // ds:1A2 / ds:1AA
        int d = -1;
        switch(keybinder->GetActionKeyType(a))
        {
            case NORTH_KEY: d = 0; break; case NORTH_EAST_KEY: d = 1; break; case EAST_KEY: d = 2; break; case SOUTH_EAST_KEY: d = 3; break;
            case SOUTH_KEY: d = 4; break; case SOUTH_WEST_KEY: d = 5; break; case WEST_KEY: d = 6; break; case NORTH_WEST_KEY: d = 7; break;
            default: break;
        }
        if(d >= 0)
        {
            u6ev->u6_b6d9 = d;
            u6_cursor_move(kdx[d], kdy[d]);
            return GUI_YUM;
        }
    }

    switch(keybinder->GetActionKeyType(a))
    {
		//	keypad arrow keys (moveCursorRelative doesn't accept diagonals)
        case SOUTH_WEST_KEY:
            u6_dir = true;
            moveCursorRelative(0, 1); moveCursorRelative(-1, 0);
            break;
        case SOUTH_EAST_KEY:
            u6_dir = true;
            moveCursorRelative(0, 1); moveCursorRelative(1, 0);
            break;
        case NORTH_WEST_KEY:
            u6_dir = true;
            moveCursorRelative(0, -1); moveCursorRelative(-1, 0);
            break;
        case NORTH_EAST_KEY:
            u6_dir = true;
            moveCursorRelative(0, -1); moveCursorRelative(1, 0);
            break;
        case NORTH_KEY:
            u6_dir = true;
            moveCursorRelative(0, -1);
            break;
        case SOUTH_KEY:
            u6_dir = true;
            moveCursorRelative(0, 1);
            break;
        case WEST_KEY:
            u6_dir = true;
            moveCursorRelative(-1, 0);
            break;
        case EAST_KEY:
            u6_dir = true;
            moveCursorRelative(1, 0);
            break;
        case DO_ACTION_KEY:
        {
            // [U6 orig] plan 109 §513 4b-3q3: 0x16A7A 0x16125(2); an idle Enter on a readied object (0xA8) ends in 0x17200's
            // 0x16125(1) - a grid cell's two pixels are the same
            const bool unready = u6ev->get_mode() == EQUIP_MODE && cursor_pos.area == INVAREA_DOLL
                                 && (get_objAtCursor() || Game::get_game()->get_view_manager()->u6_doll_cut(cursor_pos.x) >= 0);
            u6ev->u6_panel_pixel(true);
            select_objAtCursor();
            if(unready) u6ev->u6_panel_pixel();
            break;
        }
        case TOGGLE_CURSOR_KEY :
        	// [U6 orig] plan 109 §513 2c-1 stage 2: 0x16399's TAB ignores E70D - allowed in its view too (not while picking a pocket)
        	// [U6 orig] plan 109 §513 PB-4b-3a: Pickpocket's read too (16399.c 231-233: 0x16125(0), 0492 = 1 - Event::u6_pp_key)
        	if (is_party_member || u6_e70d_view || u6_oob_view || u6ev->u6_pp_read())
        	{
        		if(u6_have) u6ev->u6_panel_cursor_commit(u6_rec, u6_px, u6_py); // [U6 orig] S14a: 16399:232 TAB (0492 2 -> 1)
        		else u6ev->u6_pp_unknown(); // (PB-4b-1)
        		u6_oob_restore_icon(); // (W6-1b-2b-1: 0x16125(0)'s command icon)
        		set_show_cursor(false);
        		return GUI_PASS;
        	}
        	break;
        default:
//            set_show_cursor(false); // newAction() can move cursor here
            return GUI_PASS;
    }
    if(u6_dir && u6_have)
    {
        int area1, x1, y1;
        u6_cursor_cell(area1, x1, y1);
        if(area1 != u6_area0 || x1 != u6_x0 || y1 != u6_y0)
            u6ev->u6_panel_cursor_commit(u6_rec, u6_px, u6_py);
    }
    return(GUI_YUM);
}


/* Put cursor over one of the readied-item slots. */
void InventoryView::moveCursorToSlot(uint8 slot_num)
{
    cursor_pos.area = INVAREA_DOLL;
    cursor_pos.x = slot_num;
}

/* Put cursor over one of the visible inventory slots. (column inv_x, row inv_y) */
void InventoryView::moveCursorToInventory(uint8 inv_x, uint8 inv_y)
{
    cursor_pos.area = INVAREA_LIST;
    cursor_pos.x = inv_x;
    cursor_pos.y = inv_y;
}

/* Put cursor over one of the command icons. */
void InventoryView::moveCursorToButton(uint8 button_num)
{
    cursor_pos.area = INVAREA_COMMAND;
    cursor_pos.x = button_num;
}

/* Put cursor over the container or actor icon above the inventory widget. */
void InventoryView::moveCursorToTop()
{
    cursor_pos.area = INVAREA_TOP;
    u6_top_col = -1; // S14c: nuvie's own entry - the column is cursor_pos.x + 3
}

/* [U6 orig] plan 109 S14c: 0x16399:292-340 - the inventory focus' direction keys on the original's cells: 0499 0..6
 * (0-2 the doll's columns, 3-6 the grid's), 049A 0..2; 049A -1 the owner icon (0499 kept), 3 the command row (0499
 * 0..4). In range: 0x16125(0), the doll's centre (1,1) jumps one more step, 0x16125(1). Out of range, from a grid column
 * or below the rows: above with no scroll - the owner icon (not while picking a pocket, ds:EBB5); above scrolled -
 * key 0x95 (0x1E48E, 0499 = x, no erase); below, south, more than 12 left - key 0x96 (0x1E45A); else below - the
 * command row with 0499 clamped 0..4 (not while picking a pocket); anything else is ignored. Each erase writes B6B3
 * (S14a's 0x15747 values of the cell left), the owner icon / command row ones too when the cell stays. */
static const int u6_doll_cell_loc[3][3] = { {1, 0, 2}, {3, -1, 4}, {5, 7, 6} }; // [049A][0499] -> nuvie location
/* [U6 orig] the cursor's cell as the original's ds:0499 / 049A (shared with the stats cursor: plan 109 §513 W6-1a-2b-3b-2) */
void InventoryView::u6_cursor_0499(int &c, int &r) const
{
    if(cursor_pos.area == INVAREA_LIST) { c = cursor_pos.x + 3; r = cursor_pos.y; }
    else if(cursor_pos.area == INVAREA_TOP) { c = u6_top_col >= 0 ? u6_top_col : cursor_pos.x + 3; r = -1; }
    else if(cursor_pos.area == INVAREA_COMMAND) { c = cursor_pos.x; r = 3; }
    else { c = 1; r = 0;
        for(int rr = 0; rr < 3; rr++) for(int cc = 0; cc < 3; cc++) if(u6_doll_cell_loc[rr][cc] == cursor_pos.x) { c = cc; r = rr; } }
}

/* W6-1a-2b-3b-2: the cursor put on the original's 0499 / 049A (no erase) */
void InventoryView::u6_cursor_set_0499(int c, int r)
{
    if(r == -1) { cursor_pos.area = INVAREA_TOP; u6_top_col = c; if(c >= 3) cursor_pos.x = c - 3; }
    else if(r == 3) { cursor_pos.area = INVAREA_COMMAND; cursor_pos.x = c < 0 ? 0 : (c > 4 ? 4 : c); }
    else if(c >= 3) { cursor_pos.area = INVAREA_LIST; cursor_pos.x = c - 3; cursor_pos.y = r; }
    else if(r >= 0 && r <= 2 && c >= 0 && u6_doll_cell_loc[r][c] >= 0) { cursor_pos.area = INVAREA_DOLL; cursor_pos.x = u6_doll_cell_loc[r][c]; }
    if(!update_display) U6DrvBlock::panel_again(); // plan 115a: the cursor only
    update_display = true;
    update_cursor();
}

// [U6 orig] 0x16BA0-0x16CA2: decide the step before any erase, even on the same cell.
InventoryView::U6CursorStep InventoryView::u6_cursor_step(int &x, int &y, int dx, int dy) const
{
    const int c = x;
    x += dx;
    y += dy;
    if(x >= 0 && x <= 6 && y >= 0 && y <= 2) {
        if(x == 1 && y == 1) { x += dx; y += dy; }
        return U6_MOVE;
    }
    if((x <= 2 || x >= 7) && y <= 2)
        return U6_IGNORE;

    const int skipped = inventory_widget->u6_row_offset() * 4; // ds:07CE
    if(y > 2 && dx == 0 && dy > 0 && (int)inventory_widget->u6_shown_count() - skipped > 12)
        return U6_PAGE_DOWN; // 0x16C00: B6D9 == 4
    if(y < 0 && skipped)
        return U6_PAGE_UP;
    if(picking_pocket)
        return U6_IGNORE;
    if(y < 0) {
        x = c; // 0x16C48: keep 0499, even a doll column
        y = -1;
    } else {
        x = x < 0 ? 0 : x > 4 ? 4 : x;
        y = 3;
    }
    return U6_MOVE;
}

void InventoryView::u6_cursor_move(sint8 dx, sint8 dy)
{
    Event *ev = Game::get_game()->get_event();
    int x, r; // the original's 0499 / 049A
    u6_cursor_0499(x, r);
    int y = r;
    int rec = 0, px = 0, py = 0;
    bool have = ev->u6_panel_cursor_values(rec, px, py); // the cell being left
    const U6CursorStep step = u6_cursor_step(x, y, dx, dy);
    if(step == U6_PAGE_UP) { // 0x95: 0x1E48E
        if(inventory_widget->up_arrow()) update_display = true;
        if(r >= 0 && r <= 2 && x >= 3) { cursor_pos.area = INVAREA_LIST; cursor_pos.x = x - 3; }
        else if(r == -1) { u6_top_col = x; if(x >= 3) cursor_pos.x = x - 3; }
        update_cursor();
        ev->u6_panel_pixel(); // 0x17200: 0x16125(1)
        return;
    }
    if(step == U6_PAGE_DOWN) { // 0x96: 0x1E45A
        if(inventory_widget->down_arrow()) update_display = true;
        if(r == 3) cursor_pos.x = x < 0 ? 0 : x > 4 ? 4 : x;
        else if(x >= 3) { cursor_pos.area = INVAREA_LIST; cursor_pos.x = x - 3; }
        update_cursor();
        ev->u6_panel_pixel();
        return;
    }
    if(step == U6_IGNORE)
        return;
    if(have) ev->u6_panel_cursor_commit(rec, px, py); // 0x16125(0)
    else ev->u6_pp_unknown(); // (plan 109 §513 PB-4b-1: B6B3 not modelled - Pickpocket's read result not used)
    u6_oob_restore_icon();
    u6_cursor_set_0499(x, y); // 0x16125(1)
    ev->u6_panel_pixel();
}

/* Put cursor over the next slot or icon in relative direction new_x, new_y. */
void InventoryView::moveCursorRelative(sint8 new_x, sint8 new_y)
{
    uint32 x = cursor_pos.x, y = cursor_pos.y;
    if(cursor_pos.area == INVAREA_LIST)
    {
        if(x == 0 && new_x < 0)
        {
            if(y == 0)
                moveCursorToSlot(2);
            else if(y == 1)
                moveCursorToSlot(4);
            else if(y == 2)
                moveCursorToSlot(6);
            else if(y == 3)
            {
              if(!picking_pocket)
                moveCursorToButton(3);
            }
        }
        else if(y == 0 && new_y < 0)
        {
            if(inventory_widget->up_arrow()) // scroll up
                update_display = true;
            else
                moveCursorToTop(); // move to container icon
        }
        else if(y == (uint8)(inventory_widget->get_num_rows() - 1) && new_y > 0)
        {
            if(inventory_widget->down_arrow()) // scroll down
                update_display = true;
            else if(!picking_pocket)
                moveCursorToButton((x == 0) ? 3 : 4); // move to command icon
        }
        else if((x + new_x) <= 3)
            moveCursorToInventory(x + new_x, y + new_y);
    }
    else if(cursor_pos.area == INVAREA_DOLL)
    {
        // moves from these readied items can jump to inventory list
        if(new_x > 0 && x == 2)
            moveCursorToInventory(0, 0);
        else if(new_x > 0 && x == 4)
            moveCursorToInventory(0, 1);
        else if(new_x > 0 && x == 6)
            moveCursorToInventory(0, 2);
        // moves from these readied items can jump to command icons
        else if(new_y > 0 && x == 5 && !picking_pocket)
            moveCursorToButton(0);
        else if(new_y > 0 && x == 6 && !picking_pocket)
            moveCursorToButton(2);
        else if(new_y > 0 && x == 7 && !picking_pocket)
            moveCursorToButton(1);
        // the rest move between readied items
        else if(x == 0)
            moveCursorToSlot((new_x < 0) ? 1
                             : (new_x > 0) ? 2
                             : (new_y > 0) ? 7 : 0);
        else if(x == 7)
            moveCursorToSlot((new_x < 0) ? 5
                             : (new_x > 0) ? 6
                             : (new_y < 0) ? 0 : 7);
        else if(x == 1)
            moveCursorToSlot((new_x > 0) ? 0
                             : (new_y > 0) ? 3 : 1);
        else if(x == 3)
            moveCursorToSlot((new_x > 0) ? 4
                             : (new_y < 0) ? 1
                             : (new_y > 0) ? 5 : 3);
        else if(x == 5)
            moveCursorToSlot((new_x > 0) ? 7
                             : (new_y < 0) ? 3 : 5);
        else if(x == 2)
            moveCursorToSlot((new_x < 0) ? 0
                             : (new_y > 0) ? 4 : 2);
        else if(x == 4)
            moveCursorToSlot((new_x < 0) ? 3
                             : (new_y < 0) ? 2
                             : (new_y > 0) ? 6 : 4);
        else if(x == 6)
            moveCursorToSlot((new_x < 0) ? 7
                             : (new_y < 0) ? 4 : 6);
    }
    else if(cursor_pos.area == INVAREA_COMMAND)
    {
        if(new_y < 0)
        {
            if(x == 0)
                moveCursorToSlot(5);
            else if(x == 1)
                moveCursorToSlot(7);
            else if(x == 2)
                moveCursorToSlot(6);
            else if(x == 3)
                moveCursorToInventory(0, inventory_widget->get_num_rows()-1);
            else if(x == 4)
                moveCursorToInventory(1, inventory_widget->get_num_rows()-1);
        }
        else if(((sint16)x + new_x) >= 0 && (x + new_x) <= 4)
            moveCursorToButton(x + new_x);
        if(!update_display) U6DrvBlock::panel_again(); // plan 115a: the cursor only
        update_display = true;
    }
    else if(cursor_pos.area == INVAREA_TOP)
        if(new_y > 0)
        {
            moveCursorToInventory(cursor_pos.x, 0);
            if(!update_display) U6DrvBlock::panel_again(); // plan 115a: the cursor only
            update_display = true;
        }
    update_cursor();
}


/* Update on-screen location (px,py) of cursor.
 */
void InventoryView::update_cursor()
{
    SDL_Rect *ready_loc;
    nuvie_game_t gametype = Game::get_game()->get_game_type();
    switch(cursor_pos.area)
    {
        case INVAREA_LIST:
          if(gametype == NUVIE_GAME_U6)
          {
            cursor_pos.px = area.x + (4 * 16 + 8) + cursor_pos.x * 16;
          }
          else
          {
            cursor_pos.px = inventory_widget->area.x + cursor_pos.x * 16;
          }
            cursor_pos.py = area.y + 16 + 8 + cursor_pos.y * 16;
            break;
        case INVAREA_TOP:
            cursor_pos.px = inventory_widget->area.x + (gametype == NUVIE_GAME_U6 ? 32 : (inventory_widget->area.w-16)/2);
            cursor_pos.py = inventory_widget->area.y;
            break;
        case INVAREA_DOLL:
            ready_loc = doll_widget->get_item_hit_rect(cursor_pos.x);
            cursor_pos.px = ready_loc->x + doll_widget->area.x;
            cursor_pos.py = ready_loc->y + doll_widget->area.y;
            break;
        case INVAREA_COMMAND:
            cursor_pos.px = ((cursor_pos.x + 1) * 16) - 16;
            cursor_pos.py = left_button->area.y; //80;
            cursor_pos.px += area.x;
            //cursor_pos.py += area.y;
            break;
    }
}

void InventoryView::set_show_cursor(bool state)
{
    
    show_cursor = state;
    if(!update_display) U6DrvBlock::panel_again(); // plan 115a: the cursor only
    update_display = true;
    ViewManager *vm = Game::get_game()->get_view_manager();
    if(state == true && vm->get_current_view() != this) // second comparison prevents endless loop
        vm->set_inventory_mode();
    
}

void InventoryView::hide_buttons()
{
	if(left_button) left_button->Hide();
	if(right_button) right_button->Hide();
//	if(actor_button) actor_button->Hide();
	if(party_button) party_button->Hide();
	if(combat_button) combat_button->Hide();
}

void InventoryView::show_buttons()
{
//	if(left_button) left_button->Show(); //   these two shouldn't be needed
//	if(right_button) right_button->Show(); // and cause problems
	if(actor_button) actor_button->Show();
	if(party_button) party_button->Show();
	if(combat_button) combat_button->Show();
}

/* Returns pointer to object at cursor position, or NULL.
 */
Obj *InventoryView::get_objAtCursor()
{
   // emulate mouse; use center of cursor
    uint32 hit_x = cursor_pos.px + 8 - inventory_widget->area.x,
           hit_y = cursor_pos.py + 8 - inventory_widget->area.y;
    if(cursor_pos.area == INVAREA_LIST)
        return(inventory_widget->get_obj_at_location(hit_x, hit_y));
    else if(cursor_pos.area == INVAREA_DOLL) // plan 109 §513 C2b-2: 0x1E55E - the slot cache
        return(Game::get_game()->get_view_manager()->u6_doll_pick(inventory_widget->get_actor(), cursor_pos.x));

    return(NULL);
}


/* Do an action with the object under the cursor, or call the function for a
   selected button. This is called when pressing ENTER. */
void InventoryView::select_objAtCursor()
{
    Event *event = Game::get_game()->get_event();
    ViewManager *view_manager = Game::get_game()->get_view_manager();
    Obj *obj = get_objAtCursor();

    // [U6 orig] plan 109 §513 PB-4b-2b-2: Pickpocket's read on the victim's command row - 0x1595D's icon codes (Event)
    if(cursor_pos.area == INVAREA_COMMAND && event->u6_pp_read() && show_cursor && view_manager->get_current_view() == this)
    {
        event->u6_pp_row_enter(cursor_pos.x);
        return;
    }

	if(cursor_pos.area == INVAREA_TOP && event->can_target_icon())
	{
		MapCoord square(0,0xFFFF); // [U6 orig] 0x15747: top container icon
		if(inventory_widget->is_showing_container() && event->get_last_mode() != PUSH_MODE)
			select_obj((Obj *)inventory_widget->get_container(), &square);
		else if(inventory_widget->is_showing_container()
		        &&  inventory_widget->get_container()->get_engine_loc() == OBJ_LOC_CONT)
			select_obj((Obj *)inventory_widget->get_container()->parent, &square);
		else
			event->select_actor(inventory_widget->get_actor(), true);
		return;
	}

    if(is_party_member || u6_e70d_view || u6_oob_view) // [U6 orig] plan 109 §513 2c-1 stage 2: 0x17099's panel keys ignore E70D (W6-1b-2b-1: and 04B3 past the roster)
    {
    	// special areas
    	if(cursor_pos.area == INVAREA_COMMAND)
    	{
    		if(cursor_pos.x == 0) // left
    			View::callback(BUTTON_CB, left_button, view_manager);
    		if(cursor_pos.x == 1) // party
    			View::callback(BUTTON_CB, party_button, view_manager);
    		if(cursor_pos.x == 2) // status
    			View::callback(BUTTON_CB, actor_button, view_manager);
    		if(cursor_pos.x == 3) // right
    			View::callback(BUTTON_CB, right_button, view_manager);
    		if(cursor_pos.x == 4) // strategy
    			callback(BUTTON_CB, combat_button, view_manager);
    		return;
    	}
    	else if(cursor_pos.area == INVAREA_TOP)
    	{
    		if(inventory_widget->is_showing_container())
    			inventory_widget->u6_leave_container(); // [U6 orig] plan 109 §513 2b-2: 0x171D9
    		else
    			Game::get_game()->get_view_manager()->u6_top_to_party(); // [U6 orig] 0x171B7: the party list, 04B3 = 0

    		return;
    	}
    }

    if(cursor_pos.area == INVAREA_DOLL && view_manager->u6_doll_cut(cursor_pos.x) >= 0)
    {
        if(event->get_mode() == ATTACK_MODE)             // (as select_obj)
        {
            set_show_cursor(false);
            event->cancelAction();
        }
        else
            event->u6_doll_cut_pick(view_manager->u6_doll_cut(cursor_pos.x));
        return;
    }
    if(cursor_pos.area == INVAREA_DOLL || cursor_pos.area == INVAREA_LIST)
    {
        // [U6 orig] 0x15747/0x1E4B7: visible slot, not the scroll-adjusted object index.
        MapCoord square(cursor_pos.y * 4 + cursor_pos.x + 1,0xFFFF);
        if(!obj && Game::get_game()->get_event()->u6_empty_inventory_pick())
            return; // [U6 orig] §220n: the keyboard Enter on an empty slot (0x16A62 -> 0x15747: B6B3 -1)
        select_obj(obj, cursor_pos.area == INVAREA_LIST ? &square : NULL);
    }
}


/* Ready an object or pass it to Event. Pass NULL if an empty space is selected.
 * Returns true if the object was "used". The caller is free to handle the
 * object if false is returned.
 */
bool InventoryView::select_obj(Obj *obj, const MapCoord *use_square)
{
    Event *event = Game::get_game()->get_event();
    switch(event->get_mode())
    {
        case MOVE_MODE:
        case EQUIP_MODE:
        {
            if(!obj)
                break;
            UseCode *usecode = Game::get_game()->get_usecode();
            bool u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
            bool locked_chest = usecode->is_chest(obj) && (u6 ? (obj->frame_n & 2) != 0 : obj->frame_n > 1);
            if(u6 && locked_chest)
            {
                // [U6 orig] 0x1595D: keyboard selection shares the window's locked-chest branch.
                Game::get_game()->get_scroll()->display_string("It's locked.\n\n");
                Game::get_game()->get_scroll()->display_prompt();
                return true;
            }
            if(usecode->is_container(obj) && !locked_chest)
            {
                // [U6 orig] plan 109 §513 2b-2: 0x1595D sets the trap off (1595D.c:36-42) before it returns 0xA0, which
                // 0x17099 turns into the entry 0x171DE -> 0x171E4 (0x1E272)
                if(u6 && usecode->is_chest(obj) && obj->frame_n == 1)
                {
                    if(usecode->window_open_trap(obj, inventory_widget->get_actor()) && !Game::get_game()->is_new_style())
                    {
                        // [U6 orig] 0x15BF4 -> 0x31F33, then ds:05B6 "\n%s:\n%>" at 0x15C08-0x15C0C.
                        Game::get_game()->get_scroll()->display_string("\n");
                        Game::get_game()->get_scroll()->display_prompt();
                    }
                }
                inventory_widget->u6_enter_container(obj);
            }
            else
            {
                if(obj->is_readied())
                    return event->unready(obj);
                else
                    return event->ready(obj, inventory_widget->get_actor());
            }
            break;
        }
        case ATTACK_MODE:
            set_show_cursor(false);
            event->cancelAction();
            return false;
        default:
            event->select_view_obj(obj, inventory_widget->get_actor(), use_square);
            return true;
    }
    return false;
}

GUI_status InventoryView::MouseDown(int x, int y, int button) {
    return GUI_PASS;
}

GUI_status InventoryView::MouseWheel(sint32 x, sint32 y) {

    if (!is_party_member)
        return GUI_PASS;

    int xpos, ypos;
    screen->get_mouse_location(&xpos, &ypos);

    xpos -= area.x;
    ypos -= area.y;
#if SDL_VERSION_ATLEAST(2, 0, 0)
	bool wheel_range = (xpos >= 0 && ypos < area.y + area.h - 6);
#else
    bool wheel_range = (xpos < 64 || ypos > 78);
#endif
    if (y > 0 && wheel_range) {
        View::callback(BUTTON_CB, left_button, Game::get_game()->get_view_manager());
        return GUI_YUM;
    } else if (y < 0 && wheel_range) {
        View::callback(BUTTON_CB, right_button, Game::get_game()->get_view_manager());
        return GUI_YUM;
    }
    return GUI_PASS; // goes to MsgScroll
}

/* Messages from child widgets, Inventory & Doll.
 **INVSELECT is called when an object is selected with MouseDown.*
 **BUTTON is called when one of the command buttons is selected.*
 * Returns GUI_PASS if the data was not used.
 */
GUI_status InventoryView::callback(uint16 msg, GUI_CallBack *caller, void *data)
{
    if(msg != INVSELECT_CB) // hit one of the command buttons
    {
        if(caller == combat_button)
        {
            if(u6_oob_view)
            {
                u6_oob_combat_icon();
                return GUI_YUM;
            }
            if(cur_party_member != 0) // You can't change combat modes for the avatar.
            {
                Actor *actor = party->get_actor(cur_party_member);
                if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                  {
                    u6_combat_button(actor, cur_party_member);   // plan 109 §380: 0x159A4-0x15A29
                    if(!Game::get_game()->is_new_style())
                      Game::get_game()->get_view_manager()->u6_ptext_combat(actor); // plan 109 §513 C3-1b stage 3d: its 0x1D40C
                  }
                else
                    set_combat_mode(actor);
                update_display = true;
            }

            return GUI_YUM;
        }
        else
            return View::callback(msg, caller, data);
    }

    // selecting an object from InventoryWidget only works while getting input
    Event *event = Game::get_game()->get_event();
    if(event->get_mode() == INPUT_MODE)
    {
        if(select_obj((Obj *)data))
            return GUI_YUM;
    }
    return GUI_PASS;
}

/* [U6 orig] plan 109 §513 2b (the combat icon): 0x159A4-0x15A31 with 04B3 = N past the roster. 0x1595D takes it with 098B 0,
 * 04B3 != 0 and the rectangle x 0xF0..0xFF, y 0x58..0x67 (no 04C0 / E70D test; the key '`' / '~' on 0x92 too). A = the byte
 * ds:3533 + N, read at the press (u6_ds_byte: the byte may have changed since the 0x1E2B5 entry); 9E35[A] = byte + 1, exactly
 * 9 -> 2 (0xFF -> 0, 9 -> 10: not the member rule > 8 -> 2); combat (ds:2CC2), word 04B3 != byte 2C54 (aboard: the count) and
 * A0AB[A] & 4 == 0 -> 3544[A] (worktype) = it, a plain byte. Then 0x1D40C: the fill (0x67, 0x137, 0x60, 0x100), the name of
 * word ds:07CF + 2 (mode - 2) at row 0xB - a mode outside 2..8 reads another DS word as the string (a named stop after the
 * fill). An unmodelled roster byte: a named stop (no effect). */
void InventoryView::u6_oob_combat_icon()
{
 ViewManager *vm = Game::get_game()->get_view_manager();
 const int n = vm->u6_oob;
 uint8 r = 0;
 Actor *a = (n >= 0 && vm->u6_ds_byte((uint16)(0x3533 + n), r)) ? Game::get_game()->get_actor_manager()->get_actor(r) : NULL;
 if(!a)
   {
    if(getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB combat icon %d: roster byte ds:%04X not modelled (stop)\n", n, (unsigned)((0x3533 + n) & 0xFFFF)); // (test only)
    return;
   }
 uint8 m = (uint8)(a->get_combat_mode() + 1);
 if(m == 9)
   m = 2;
 a->u6_set_combat_mode_byte(m);
 Player *pl = Game::get_game()->get_player();
 const int sel = pl->u6_aboard() ? (int)party->get_party_size() : (int)pl->u6_selected_slot();
 const bool wt = party->is_in_combat_mode() && sel != n && !a->is_charmed();
 if(wt)
   a->u6_set_worktype_byte(m);
 u6_oob_combat = a; // (the panel's combat line is A's from now on)
 if(m >= 2 && m <= 8)
   vm->u6_ptext_combat(a);
 else
   {
    vm->u6_ptext_mode_fill(); // (the fill; the print is the stop)
    if(getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB combat icon %d: 0x1D40C mode %d outside the table - the name pointer ds:%04X (stop)\n", n, (int)m,
              (unsigned)((0x7CF + 2 * ((int)m - 2)) & 0xFFFF)); // (test only)
   }
 if(getenv("U6_SCROLL_TRACE"))
   fprintf(stderr, "U6OOB combat icon %d: actor %d mode %d worktype %s\n", n, (int)a->get_actor_num(), (int)m, wt ? "written" : "kept"); // (test only)
 update_display = true;
}

void InventoryView::simulate_CB_callback()
{
	callback(BUTTON_CB, combat_button, Game::get_game()->get_view_manager());
}
