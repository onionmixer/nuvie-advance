/*
 *  PortraitView.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Tue May 20 2003.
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

#include <string>

#include "nuvieDefs.h"

#include "Configuration.h"
#include "U6misc.h"
#include "U6Lib_n.h"
#include "U6Shape.h"

#include "Game.h"
#include "Actor.h"
#include "Portrait.h"
#include "Font.h"
#include "ViewManager.h"
#include "InventoryView.h"
#include "PartyView.h"
#include "Event.h"
#include "MsgScroll.h"
#include "GUI.h"
#include "DollWidget.h"
#include "PortraitView.h"
#include "SunMoonStripWidget.h"


PortraitView::PortraitView(Configuration *cfg) : View(cfg)
{
 u6_overdraw = false;
 portrait_data = NULL; portrait = NULL;
 bg_data = NULL;
 name_string = new string; show_cursor = false;
 doll_widget = NULL; waiting = false; display_doll = false;
 cur_actor_num = 0;
 gametype = get_game_type(cfg);

 //FIXME: Portraits in SE/MD are different size than in U6! 79x85 76x83
 switch(gametype)
 {
   case NUVIE_GAME_U6: portrait_width=56; portrait_height=64; break;
   case NUVIE_GAME_SE: portrait_width=79; portrait_height=85; break;
   case NUVIE_GAME_MD: portrait_width=76; portrait_height=83; break;
 }
}

PortraitView::~PortraitView()
{
 if(portrait_data != NULL)
   free(portrait_data);

 if(bg_data != NULL)
   delete bg_data;

 delete name_string;
}

bool PortraitView::init(uint16 x, uint16 y, Font *f, Party *p, Player *player, TileManager *tm, ObjManager *om, Portrait *port)
{
 View::init(x,y,f,p,tm,om);

 portrait = port;

 doll_widget = new DollWidget(config, this);
 doll_widget->init(NULL, 0, 16, tile_manager, obj_manager, true);

 AddWidget(doll_widget);
 doll_widget->Hide();
 
 if(gametype == NUVIE_GAME_U6)
 {
   SunMoonStripWidget *sun_moon_widget = new SunMoonStripWidget(player, tile_manager);
   sun_moon_widget->init(-8, -2);
   AddWidget(sun_moon_widget);
 }
 else if(gametype == NUVIE_GAME_MD)
 {
   load_background("mdscreen.lzc", 1);
 }
 else if(gametype == NUVIE_GAME_SE)
 {
   load_background("bkgrnd.lzc", 0);
 }

 return true;
}


void PortraitView::load_background(const char *f, uint8 lib_offset)
{
  U6Lib_n file;
  bg_data = new U6Shape();
  std::string path;
  config_get_path(config,f,path);
  file.open(path,4,gametype);
  unsigned char *temp_buf = file.get_item(lib_offset);
  bg_data->load(temp_buf + 8);
  free(temp_buf);
}

void PortraitView::Display(bool full_redraw)
{
 U6DrvBlock::Panel as_printed(update_display); // plan 115a

 if(Game::get_game()->is_new_style() || Game::get_game()->is_original_plus_full_map())
   screen->fill(bg_color, area.x, area.y, area.w, area.h);
 if(portrait_data != NULL/* && (full_redraw || update_display)*/)
  {
   update_display = false;
   if(gametype == NUVIE_GAME_U6)
   {
     Game::get_game()->get_view_manager()->u6_fill_panel_margin(0x137); // [U6 orig] plan 109 §513 N12: 0x2F969's fill (2F969.c 87)
     if(display_doll)
       screen->blit(area.x+72,area.y+16,portrait_data,8,portrait_width,portrait_height,portrait_width,false);
     else
       screen->blit(area.x+(area.w-portrait_width)/2,area.y+(area.h-portrait_height)/2,portrait_data,8,portrait_width,portrait_height,portrait_width,true);
     display_name(80);
   }
   else if(gametype == NUVIE_GAME_MD)
   {
     uint16 w,h;
     bg_data->get_size(&w, &h);
     screen->blit(area.x,area.y-2,bg_data->get_data(),8,w,h,w,true);

     screen->blit(area.x+(area.w-portrait_width)/2,area.y+6,portrait_data,8,portrait_width,portrait_height,portrait_width,true);
     display_name(100);
   }
   else if(gametype == NUVIE_GAME_SE)
   {
     uint16 w,h;
     bg_data->get_size(&w, &h);
     screen->blit(area.x,area.y,bg_data->get_data(),8,w,h,w,true);

     screen->blit(area.x+(area.w-portrait_width)/2+1,area.y+1,portrait_data,8,portrait_width,portrait_height,portrait_width,true);
     display_name(98);
   }
  }
  if(show_cursor && gametype == NUVIE_GAME_U6) // FIXME: should we be using scroll's drawCursor?
   {
    screen->fill(bg_color, area.x, area.y + area.h - 8, 8, 8);
    Game::get_game()->get_scroll()->drawCursor(area.x, area.y + area.h - 8);
   } 
   DisplayChildren(full_redraw);
   screen->update(area.x, area.y, area.w, area.h);
   if(gametype == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
     {
      if(u6_over_view) // plan 109 §513 W6-1b-1b-i / 2a': 0x13A67 -> 04C0's panel over the Look panel
        u6_over_view->Display(true);
      if(u6_overdraw) // plan 109 §513 W2: an ungated 0x1DF45's parts over the Look panel (and over that panel)
        Game::get_game()->get_view_manager()->get_inventory_view()->u6_draw_1df45_parts();
      Game::get_game()->get_view_manager()->u6_ptext_draw(); // plan 109 §513 C3-1b stage 3d: 0xB6BE's text over the Look panel
      Game::get_game()->get_view_manager()->u6_ptext_glyph();
     }
}

bool PortraitView::set_portrait(Actor *actor, const char *name)
{
 if(Game::get_game()->is_new_style())
   this->Show();
 cur_actor_num = actor->get_actor_num();
 int doll_x_offset = 0;

 if(portrait_data != NULL)
   free(portrait_data);

 portrait_data = portrait->get_portrait_data(actor);

 bool u6_doll = actor->has_readied_objects();
 if(gametype == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   {
    // [U6 orig] plan 109 §513 W3: 0x2F969's bVar2 - a direct readied child that is not 0x150 / 0x151 (2F969.c 43-46)
    u6_doll = false;
    U6LList *inv = actor->get_inventory_list();
    for(U6Link *l = inv ? inv->start() : NULL; l != NULL; l = l->next)
      { Obj *o = (Obj *)l->data; if(o && o->is_readied() && o->obj_n != 0x150 && o->obj_n != 0x151) u6_doll = true; }
   }
 if(gametype == NUVIE_GAME_U6 && u6_doll)
   {
    if(portrait_data == NULL)
      doll_x_offset = Game::get_game()->is_new_style() ? 34 : 32; // [U6 orig] W3: (0x28, 0xE0) / 0x1DB44(8, 0x20) - 32 (2F969.c 88-97)
      
    doll_widget->MoveRelativeToParent(doll_x_offset, 16);

    display_doll = true;
    doll_widget->Show();
    doll_widget->set_actor(actor);
   }
 else
   {
    display_doll = false;
    doll_widget->Hide();
    doll_widget->set_actor(NULL);
    
    if(portrait_data == NULL)
      return false;
   }

 if(name == NULL)
   name = actor->get_name();
 if(name == NULL)
   name_string->assign("");  // just in case
 else
   name_string->assign(name);
 
 if(screen)
   screen->fill(bg_color, area.x, area.y, area.w, area.h);
   
 Redraw();
 return true;
}

void PortraitView::display_name(uint16 y_offset)
{
 const char *name;

 name = name_string->c_str();

 if(gametype == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   {
    // [U6 orig] plan 113q: 0x2F969 prints it in 0xB6BE at (10, (0x11 - len) >> 1), a cell of 8 pixels - the centre of 17 cells put an even
    // length 4 pixels to the right
    int col = (int)(((0x11 - (unsigned)strlen(name)) & 0xFFFF) >> 1);
    if(col > 17) col = 17;
    ViewManager::U6PanelText t;
    t.cursor(10, col);
    for(const char *c = name; *c; c++) t.put((uint8)*c);
    t.put('\n');
    Game::get_game()->get_view_manager()->u6_draw_cells(t, 0, 11, bg_color);
    return;
   }

 font->drawString(screen, name, area.x + (area.w - strlen(name) * 8) / 2, area.y+y_offset);

 return;
}


/* On any input return to previous status view if waiting.
 * Returns true if event was used.
 */
GUI_status PortraitView::HandleEvent(const SDL_Event *event)
{
    // [U6 orig] plan 109 §513 W2: the Look panel's wait is 0x17099 -> 0x16399 -> 0x154AE (2F969.c 123): the raw codes 0x95 /
    // 0x96 (BIOS characters: DOS Alt + 149 / 150) page the inventory inside it and the wait goes on - the Alt key, its digits
    // and its release do not end the wait; only 149 / 150 act (Event::u6_alt_digit)
    if(waiting && gametype == NUVIE_GAME_U6 && !Game::get_game()->is_new_style()
       && (event->type == SDL_KEYDOWN || event->type == SDL_KEYUP))
    {
        SDL_Keycode k = event->key.keysym.sym;
        const bool alt = k == SDLK_LALT || k == SDLK_RALT;
        if(event->type == SDL_KEYUP)
          {
            if(alt) Game::get_game()->get_event()->clear_alt_code();
            return(alt ? GUI_YUM : GUI_PASS);
          }
        if(alt)
            return(GUI_YUM);
        if(SDL_GetModState() & KMOD_ALT)
          {
            const int r = Game::get_game()->get_event()->u6_alt_digit(k);
            // [U6 orig] W6-1b-1b-i: 0x17099's own codes are handled inside the wait (u6_look_raw); another completed
            // code ends this wait frame and is dropped (W6-1a: 0x2F969's 0x17099 returns it)
            if(r == 0 || (r > 0 && Game::get_game()->get_event()->u6_look_raw((uint16)r)))
              return(GUI_YUM);
          }
    }
    if(waiting
       && (event->type == SDL_MOUSEBUTTONDOWN || event->type == SDL_KEYDOWN))
    {
        if(gametype == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
          return u6_end_frame();
        if(Game::get_game()->is_new_style())
            this->Hide();
        else // FIXME revert to previous status view
            Game::get_game()->get_view_manager()->set_inventory_mode();
        // Game::get_game()->get_scroll()->set_input_mode(false);
        Game::get_game()->get_scroll()->message("\n");
        set_waiting(false);
        return(GUI_YUM);
    }
    return(GUI_PASS);
}


bool PortraitView::u6_party_over_shown() const
{
    return u6_over_view != NULL && u6_over_view == (View *)Game::get_game()->get_view_manager()->get_party_view();
}

/* [U6 orig] plan 109 §513 W6-1b-1b-i: a key ends one 0x2F969 wait: 0x2FC83 selects 0xB6D0, E70D = E70B = 0, 04C0 = its
 * uVar4 (2F969.c 128-134). A nested frame (0x13A67's 0x9E branch) returns into 0x13A67 - 0x16125(1), 033A = 0
 * (0x13AD7-0x13AE0) - and the outer 0x17099 reads on. The last one ends the Look: the panel stays drawn (no redraw of
 * its own; a 033A left set draws 04C0's panel at the next read's 0x13A67 - the checkpoint's u6_panel_refresh). */
GUI_status PortraitView::u6_end_frame()
{
    ViewManager *vm = Game::get_game()->get_view_manager();
    vm->u6_window = 0xB6D0;
    vm->u6_set_e70d(NULL);
    View *saved = u6_frames.empty() ? NULL : u6_frames.back();
    if(!u6_frames.empty())
        u6_frames.pop_back();
    if(saved)
      {
        View *lv = vm->u6_logical_view(); // 04B3 is one word: the restored 04C0's view shows the member as it is now
        if(lv && lv != saved)
          {
            saved->u6_set_solo_clamp_off(true);
            { ViewManager::U6OobCarry carry(vm); saved->set_party_member(lv->get_party_member_num()); } // (plan 109 §513 W6-1b-2b-1: a copy of 04B3 - the out-of-roster word kept)
            saved->u6_set_solo_clamp_off(false);
          }
        vm->u6_set_logical(saved);
      }
    if(!u6_frames.empty())
      {
        vm->u6_clear_033a();
        return(GUI_YUM);
      }
    Game::get_game()->get_event()->clear_alt_code(); // (a partial Alt code does not outlive the wait)
    Game::get_game()->get_scroll()->command_prompt(); // (plan 128: 0x142CA..0x145FD - the others' turns come after a Look at an actor too)
    set_waiting(false);
    return(GUI_YUM);
}

/* Start/stop waiting for input to continue, and (for now) steal cursor from
 * MsgScroll.
 */
void PortraitView::set_waiting(bool state)
{
    if(state == true && display_doll == false && portrait_data == NULL) // don't wait for nothing
    {
        if(Game::get_game()->is_new_style())
            this->Hide();
        return;
    }
    if(gametype == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
      {
        if(state) // [U6 orig] W6-1b-1b-i: a frame per 0x2F969 wait, with its 04C0
          u6_frames.push_back(Game::get_game()->get_view_manager()->u6_look_prev);
        else
          u6_frames.clear();
      }
    waiting = state;
    set_show_cursor(waiting);
    Game::get_game()->get_scroll()->set_show_cursor(!waiting);
    Game::get_game()->get_gui()->lock_input(waiting ? this : NULL);
}
