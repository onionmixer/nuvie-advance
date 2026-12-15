/*
 *  View.cpp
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

#include "nuvieDefs.h"
#include "U6misc.h"
#include "Party.h"
#include "GamePalette.h"
#include "ViewManager.h"
#include "View.h"
#include "Actor.h"
#include "Game.h"
#include "Player.h"

#include "GUI_widget.h"
#include "GUI_button.h"

View::View(Configuration *cfg) : GUI_Widget(NULL, 0, 0, 0, 0)
{
 config = cfg; new_ui_mode = false;
 left_button = NULL; font = NULL; tile_manager = NULL;
 right_button = NULL; obj_manager = NULL; party = NULL;
 party_button = NULL; inventory_button = NULL; actor_button = NULL;
 bg_color = 0;
 cur_party_member = 0;
}

View::~View()
{
}

bool View::init(uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om)
{
 if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
   GUI_Widget::Init(NULL, x, y, 136, 96);
 else if(Game::get_game()->get_game_type()==NUVIE_GAME_SE)
   GUI_Widget::Init(NULL, x+7, y-2, 132, 113);
 else
   GUI_Widget::Init(NULL, x+8, y-4, 128, 118);
 Hide();
 font = f;
 party = p;
 tile_manager = tm;
 obj_manager = om;
 
 set_party_member(0);

 bg_color = Game::get_game()->get_palette()->get_bg_color();


 new_ui_mode = Game::get_game()->is_new_style();


 return true;
}

bool View::set_party_member(uint8 party_member)
{
 uint16 size = party->get_party_size();
 // [U6 orig] plan 109 §513 W6-1b-2b-1: a member set here is a new 04B3 - the out-of-roster word ends (the copies between
 // views / the restores run inside a ViewManager::U6OobCarry)
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   {
    ViewManager *vm = Game::get_game()->get_view_manager();
    if(vm && vm->u6_oob >= 0 && vm->u6_oob_carry == 0)
      vm->u6_oob_clear("set_party_member");
   }
 // [U6 orig] plan 109i-42 §219r: the panel refresh 0x13A67 (ds:033A dirty) sets ds:04B3 to the solo slot (ds:2CC3 >= 0),
 // so in solo mode the status / inventory panel shows the solo member after any browse (the arrows, a member pick)
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   {
    sint8 solo = Game::get_game()->get_player()->u6_solo_member();
    if(solo >= 0 && solo < (sint8)size && !u6_solo_clamp_off)
      party_member = (uint8)solo;
   }
 
 if(party_member < size)
   {
    cur_party_member = party_member;
    
    if(left_button && right_button)
      {
       if(party_member == 0)
         left_button->Hide();
        else
         left_button->Show();

       if(party_member == size - 1)
         right_button->Hide();
       else
         right_button->Show();
      }

    Redraw();
    return true;
   }

 return false;
}

int View::u6_button_shown(int k)
{
 GUI_Button *b = k ? right_button : left_button;
 return b ? (b->Status() == WIDGET_VISIBLE ? 1 : 0) : -1;
}

bool View::next_party_member()
{
	// [U6 orig] plan 109 §513 W6-1b-2b-1: 0x17178 (signed 04B3 < 8E50 - 1) - nothing past the roster
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->get_view_manager()
	   && Game::get_game()->get_view_manager()->u6_oob >= 0)
		return false;
	if((cur_party_member + 1) < party->get_party_size())
	{
		// [U6 orig] plan 109 §513 2b-2: 0x17178 sets 033A within its bounds, whatever the solo clamp makes of it
		if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
			Game::get_game()->get_view_manager()->u6_set_033a();
		return set_party_member(cur_party_member + 1);
	}

	return false;
}

bool View::prev_party_member()
{
 // [U6 orig] plan 109 §513 W6-1b-2b-1: 0x1715C - 04B3 > 0 past the roster: 04B3 - 1, 033A (0x1716A; B6B3 = -1 is the
 // raw code's own, Event::u6_raw_member); back inside the roster it is that member
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->get_view_manager()
    && Game::get_game()->get_view_manager()->u6_oob >= 0)
   return Game::get_game()->get_view_manager()->u6_oob_step(this);
 if(cur_party_member != 0)
   {
    // [U6 orig] plan 109 §513 2b-2: 0x1715C sets 033A within its bounds
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
      Game::get_game()->get_view_manager()->u6_set_033a();
    return set_party_member(cur_party_member - 1);
   }

 return false;
}

void View::fill_md_background(uint8 color, SDL_Rect area)
{
	Screen *screen = Game::get_game()->get_screen();
	screen->fill(color, area.x +1, area.y + 9, 1, 1); // left pillar
	screen->fill(color, area.x +2, area.y + 6, 1, 4); // left pillar
	screen->fill(color, area.x +3, area.y + 3, 1, 11); // left pillar
	screen->fill(color, area.x + area.w -2, area.y + 9, 1, 1); // right pillar
	screen->fill(color, area.x + area.w -3, area.y + 6, 1, 4); // right pillar
	screen->fill(color, area.x + area.w -4, area.y + 3, 1, 11); // right pillar
	screen->fill(color, area.x + 4, area.y, area.w-8, 15); // top center
	screen->fill(color, area.x, area.y +14, area.w, area.h -14); // bottom
  //screen->fill(15, area.x, area.y, area.w, area.h); // bottom

}

/* [U6 orig] plan 109 §380 / §381: the combat mode button 0x159A4-0x15A29 for the member of roster slot `slot` (ds:04B3) -
 * the combat mode ds:9E35 + 1 (9 -> 2); in combat (ds:2CC2) the worktype gets it only when the slot is not the selected
 * one (2C54 != 04B3, slot numbers; aboard 2C54 is the count) and the member is not charmed (A0AB & 4) - plain byte
 * writes. nuvie wrote the worktype always (the controlled member's WT 2 too), through set_worktype. The new-style
 * gump (nuvie's own panel) passes the first slot holding its actor. */
void View::u6_combat_button(Actor *actor, int slot)
{
	Player *pl = Game::get_game()->get_player();
	Party *pty = Game::get_game()->get_party();
	uint8 mode = actor->get_combat_mode() + 1;
	if(mode > ACTOR_WT_ASSAULT)
		mode = ACTOR_WT_PLAYER;
	actor->u6_set_combat_mode_byte(mode);
	int sel = pl->u6_aboard() ? (int)pty->get_party_size() : (int)pl->u6_selected_slot();
	if(pty->is_in_combat_mode() && sel != slot && !actor->is_charmed())
		actor->u6_set_worktype_byte(mode);
}

void View::set_combat_mode(Actor *actor)
{
	uint8 combat_mode = actor->get_combat_mode();
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	{
		combat_mode++;
		if(combat_mode > ACTOR_WT_ASSAULT)
			combat_mode = ACTOR_WT_PLAYER;
	}
	else
	{
		if(combat_mode == ACTOR_WT_PLAYER)
			combat_mode = ACTOR_WT_RANGED;
		else if(combat_mode == ACTOR_WT_RANGED)
			combat_mode = ACTOR_WT_RETREAT;
		else if(combat_mode == ACTOR_WT_RETREAT)
			combat_mode = ACTOR_WT_ASSAULT;
		else if(combat_mode == ACTOR_WT_ASSAULT)
			combat_mode = ACTOR_WT_PLAYER;
	}
	actor->set_combat_mode(combat_mode);
}

uint8 View::get_combat_mode_index(Actor *actor)
{
	uint8 combat_mode = actor->get_combat_mode();
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		return (combat_mode - 2);
	else
	{
		uint8 combat_mode_index = 0;
		if(combat_mode == ACTOR_WT_PLAYER)
			combat_mode_index = 0;
		else if(combat_mode == ACTOR_WT_RANGED)
			combat_mode_index = 1;
		else if(combat_mode == ACTOR_WT_RETREAT)
			combat_mode_index = 2;
		else if(combat_mode == ACTOR_WT_ASSAULT)
			combat_mode_index = 3;

		return combat_mode_index;
	}
}

GUI_status View::callback(uint16 msg, GUI_CallBack *caller, void *data)
{
 ViewManager *view_manager;

 if(caller == (GUI_CallBack *)left_button)
   {
    prev_party_member();
    return GUI_YUM;
   }

 if(caller == (GUI_CallBack *)right_button)
   {
    next_party_member();
    return GUI_YUM;
   }

 if(caller == (GUI_CallBack *)actor_button)
   {
    view_manager = (ViewManager *)data;
    view_manager->set_actor_mode(true);
    return GUI_YUM;
   }

 if(caller == (GUI_CallBack *)party_button)
   {
    view_manager = (ViewManager *)data;
    view_manager->set_party_mode();
    return GUI_YUM;
   }

 if(caller == (GUI_CallBack *)inventory_button)
   {
    view_manager = (ViewManager *)data;
    view_manager->set_inventory_mode();
    return GUI_YUM;
   }

 return GUI_PASS;
}

GUI_Button *View::loadButton(std::string dir, std::string name, uint16 x, uint16 y)
{
	GUI_Button *button;
	std::string imagefile;
		std::string path;

		SDL_Surface *image, *image1;
		build_path(dir, name + "_btn_up.bmp", imagefile);
			image = SDL_LoadBMP(imagefile.c_str());
			build_path(dir, name + "_btn_down.bmp", imagefile);
			image1 = SDL_LoadBMP(imagefile.c_str());

			button = new GUI_Button(NULL, x, y, image, image1, this);
			this->AddWidget(button);
	return button;
}
