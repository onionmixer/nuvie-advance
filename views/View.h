#ifndef __View_h__
#define __View_h__

/*
 *  View.h
 *  Nuvie
 *
 *  Created by Eric Fry on Fri May 16 2003.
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

GUI_status viewLeftButtonCallback(void *data);
GUI_status viewRightButtonCallback(void *data);

class Configuration;
class TileManager;
class Screen;
class Font;
class ObjManager;
class Party;
class GUI_Button;
class Actor;

class View: public GUI_Widget
{
 protected:
 Configuration *config;

 GUI_Button *left_button, *right_button, *actor_button, *party_button, *inventory_button;

 Font *font;
 TileManager *tile_manager;
 ObjManager *obj_manager;
 Party *party;

 uint8 cur_party_member;
 bool u6_solo_clamp_off = false; // [U6 orig] §219r: an explicit actor's display (InventoryView::set_actor) is not the panel refresh
 uint8 bg_color;
 bool new_ui_mode;

 public:
 void u6_set_solo_clamp_off(bool v) { u6_solo_clamp_off = v; } // plan 109 §513 C2a-3c: 0x2F969 writes 04B3 as it is

 View(Configuration *cfg);
 virtual ~View();

 virtual bool init(uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om);

 virtual bool set_party_member(uint8 party_member);
 uint8 get_party_member_num() { return cur_party_member; }
 bool next_party_member();
 bool prev_party_member();
 void fill_md_background(uint8 color, SDL_Rect area);
 void set_combat_mode(Actor *actor);
 void u6_combat_button(Actor *actor, int slot); // [U6 orig] 0x159A4-0x15A29 (plan 109 §380)
 uint8 get_combat_mode_index(Actor *actor);
 int u6_button_shown(int k); // plan 109 §513 W6-1b-2b-1 (test only): the left (0) / right (1) arrow icon shown

 virtual void close_view() {}

 protected:

 GUI_status callback(uint16 msg, GUI_CallBack *caller, void *data);
 GUI_Button *loadButton(std::string dir, std::string name, uint16 x, uint16 y);
};

#endif /* __View_h__ */

