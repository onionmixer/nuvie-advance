#ifndef __ActorView_h__
#define __ActorView_h__

/*
 *  ActorView.h
 *  Nuvie
 *
 *  Created by Eric Fry on Fri Aug 22 2003.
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

#include "View.h"

class Configuration;
class Screen;
class Font;
class TileManager;
class ObjManager;
class Portrait;
class Party;

class ActorView : public View {

 Portrait *portrait;

 unsigned char *portrait_data;
 struct actcursor_pos_s
 {
	uint8 x;
	uint32 px, py;
 } cursor_pos;
 Tile *cursor_tile;
 bool show_cursor;

 bool u6_display_oob(); // plan 109 §513 W6-1b-2b-1
 public:
 ActorView(Configuration *cfg);
 ~ActorView();

 bool init(Screen *tmp_screen, void *view_manager, uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om, Portrait *port);

 bool set_party_member(uint8 party_member);

 void Display(bool full_redraw);
 void update() { update_display = true; }
 void set_show_cursor(bool state);
 bool get_show_cursor() const { return show_cursor; } // plan 109 S14b-4
 int u6_cursor_button() const { return cursor_pos.x; } // plan 109 §513 W6-1a-2b-3b-2: ds:0499 on the stats panel
 bool u6_overdraw; // plan 109 §513 C3-2: an ungated 0x1DF45 drew the inventory parts over the stats panel (until 0x1D4DA)
 void u6_set_overdraw(bool v) { u6_overdraw = v; update_display = true; }
 void moveCursorToButton(sint8 button_num);
 void open_inventory();

 protected:

 void add_command_icons(Screen *tmp_screen, void *view_manager);
 void display_name();
 void display_actor_stats();
 bool in_party;
 GUI_status MouseDown(int x, int y, int button);
 GUI_status KeyDown(SDL_Keysym key);
 GUI_status MouseWheel(sint32 x, sint32 y);
 GUI_status callback(uint16 msg, GUI_CallBack *caller, void *data) override;
 void update_cursor();
 void select_button();
 public:
 unsigned char *u6_oob_portrait(Actor *a, const char *&why); // plan 109 §513 W6-1b-2b-1
 bool u6_oob_r184 = false; // (0x16125(0) drew 0x184 over cell 3 - until 0x1D4DA's next redraw)
 GUI_status selftest_key(SDL_Keysym k) { return KeyDown(k); } // (test only)
 void u6_oob_restore_icon(bool need_shown = true);
};

#endif /* __ActorView_h__ */

