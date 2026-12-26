/*
 *  ActorView.cpp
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

#include "nuvieDefs.h"

#include "GUI_button.h"

#include "Script.h"
#include "View.h"
#include "Actor.h"
#include "Party.h"
#include "Portrait.h"
#include "ActorView.h"
#include "InventoryView.h"
#include "ViewManager.h"
#include "Font.h"
#include "Player.h"
#include "Event.h"
#include "Keys.h"

extern GUI_status inventoryViewButtonCallback(void *data);
extern GUI_status partyViewButtonCallback(void *data);

#define MD Game::get_game()->get_game_type()==NUVIE_GAME_MD


ActorView::ActorView(Configuration *cfg) : View(cfg)
{
 u6_overdraw = false;
 portrait = NULL;
 portrait_data = NULL;
 in_party = false;
 cursor_pos.x = 2;
 cursor_pos.px = cursor_pos.py = 0;
 cursor_tile = NULL;
 show_cursor = false;
}

ActorView::~ActorView()
{
 if(portrait_data != NULL)
   free(portrait_data);
}

bool ActorView::init(Screen *tmp_screen, void *view_manager, uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om, Portrait *port)
{
 if(Game::get_game()->get_game_type()==NUVIE_GAME_U6)
	View::init(x,y,f,p,tm,om);
 else
	View::init(x,y-2,f,p,tm,om);

 portrait = port;

 add_command_icons(tmp_screen, view_manager);

 set_party_member(0);
 cursor_tile = tile_manager->get_cursor_tile();

 return true;
}

bool ActorView::set_party_member(uint8 party_member)
{
 in_party = false;

 if(View::set_party_member(party_member)
    && !Game::get_game()->get_event()->using_control_cheat())
 {
    in_party = true;
    if(party_button) party_button->Show();
    if(Game::get_game()->get_view_manager()->get_current_view() == this)
      Game::get_game()->get_view_manager()->u6_status_number(false); // [U6 orig] 0x1716A (plan 109i-39b2)
 }
 else
 {
    if(left_button) left_button->Hide();
    if(right_button) right_button->Hide();
    if(party_button) party_button->Hide();
 }

 if(portrait) // this might not be set yet. if called from View::init()
   {
    if(portrait_data)
      free(portrait_data);

    if(in_party)
        portrait_data = portrait->get_portrait_data(party->get_actor(cur_party_member));
    else
    {
        Player *player = Game::get_game()->get_player();
        portrait_data = portrait->get_portrait_data(player->get_actor());
    }
    if(portrait_data == NULL)
      return false;
   }

 return true;
}


/* [U6 orig] plan 109 §513 W6-1b-2b-1: 0x16125(0) with 04C0 0x90 redraws the cell's icon - cell 3 is 0x184 when 04B3 !=
 * 8E50 - 1 (16125.c 19-24), so past the roster the right arrow appears once the cursor leaves it (until 0x1D4DA's redraw) */
void ActorView::u6_oob_restore_icon(bool need_shown)
{
 if((need_shown && !show_cursor) || cursor_pos.x != 3)
   return;
 u6_oob_r184 = true;
 if(right_button) right_button->Show();
 if(!update_display) U6DrvBlock::panel_again(); // plan 115a: the cursor only
 update_display = true;
}

/* [U6 orig] plan 109 §513 W6-1b-2b-1: 0x394A9(A) - the obj_n from ds:3548 + 2A (the record word's low ten bits) */
unsigned char *ActorView::u6_oob_portrait(Actor *a, const char *&why)
{
 ViewManager *vm = Game::get_game()->get_view_manager();
 uint8 lo = 0, hi = 0;
 uint16 objn = (vm->u6_ds_byte((uint16)(0x3548 + 2 * a->get_actor_num()), lo) && vm->u6_ds_byte((uint16)(0x3549 + 2 * a->get_actor_num()), hi))
               ? (uint16)(((hi << 8) | lo) & 0x3FF) : (uint16)a->get_obj_n();
 why = "no portrait object";
 return portrait ? portrait->u6_portrait_394a9(a->get_actor_num(), objn, why) : NULL;
}

/* [U6 orig] plan 109 §513 W6-1b-2b-1: 0x1D4DA(04B3) with 04B3 past the roster (1D4DA.c 11-67): the portrait of A = ds:3533 + N
 * (0x394A9 by the number), the name at ds:3236 + 0xE N, the stats of A; the arrows 0x183 (04B3 > 0: always) and 0x184
 * (04B3 < 8E50 - 1: never), 0x180 / 0x182 fixed. false: not past the roster, or a byte not modelled (traced; the member drawn) */
bool ActorView::u6_display_oob()
{
 ViewManager *vm = Game::get_game()->get_view_manager();
 if(!vm || vm->u6_oob < 0 || Game::get_game()->get_game_type() != NUVIE_GAME_U6 || Game::get_game()->is_new_style())
   return false;
 Actor *a; std::string nm, why;
 if(!vm->u6_oob_panel(vm->u6_oob, a, nm, why))
   {
    if(getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB stats %d stop: %s\n", vm->u6_oob, why.c_str()); // (test only)
    return false;
   }
 const char *pwhy = NULL;
 unsigned char *pd = u6_oob_portrait(a, pwhy);
 if(!pd && pwhy && !strncmp(pwhy, "portrait index", 14))
   {
    if(getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB stats %d stop: %s\n", vm->u6_oob, pwhy); // (test only)
    return false;
   }
 vm->u6_fill_panel_margin(0x138); // [U6 orig] plan 109 §513 N12: 0x1D4DA's fill (1D4DA.c 16)
 screen->fill(bg_color, area.x, area.y, area.w, area.h);
 if(pd)
   {
    screen->blit(area.x,area.y+8,pd,8,portrait->get_portrait_width(),portrait->get_portrait_height(),portrait->get_portrait_width(), false);
    free(pd);
   }
 if(getenv("U6_SCROLL_TRACE"))
   fprintf(stderr, "U6OOB stats %d actor %d name %u portrait %s\n", vm->u6_oob, a->get_actor_num(), (unsigned)nm.size(), pd ? "drawn" : pwhy); // (test only)
 if(left_button) left_button->Show();
 if(right_button) { if(u6_oob_r184) right_button->Show(); else right_button->Hide(); }
 ViewManager::U6PanelText before, after;
 vm->u6_stats_cells(a, nm.c_str(), before, after);
 vm->u6_draw_cells(before, 0, 11, bg_color);
 DisplayChildren(); //draw buttons
 vm->u6_draw_cells(after, 0, 11, bg_color);
 screen->update(area.x, area.y, area.w, area.h);
 return true;
}

void ActorView::Display(bool full_redraw)
{
 U6DrvBlock::Panel as_printed(update_display); // plan 115a
 ViewManager *u6_vm = Game::get_game()->get_view_manager();
 const bool low = show_cursor && cursor_tile != NULL && u6_vm->u6_page_cursor_low(); // (4b-3o2: the spell page was drawn after the cursor)
 if(u6_vm->u6_spell_over)
   full_redraw = true; // (4b-3o2: u6_ptext_draw copies the cells from the panel under the page)

 if((full_redraw || update_display || Game::get_game()->is_original_plus_full_map()) && u6_display_oob())
   update_display = false;
 else if(portrait_data != NULL && (full_redraw || update_display || Game::get_game()->is_original_plus_full_map()))
  {
   update_display = false;
   Game::get_game()->get_view_manager()->u6_fill_panel_margin(0x138); // [U6 orig] plan 109 §513 N12: 0x1D4DA's fill (1D4DA.c 16)
   if(MD)
   {
     fill_md_background(bg_color, area);
     screen->blit(area.x+1,area.y+16,portrait_data,8,portrait->get_portrait_width(),portrait->get_portrait_height(),portrait->get_portrait_width(), true);
   }
   else
   {
     screen->fill(bg_color, area.x, area.y, area.w, area.h);
     screen->blit(area.x,area.y+8,portrait_data,8,portrait->get_portrait_width(),portrait->get_portrait_height(),portrait->get_portrait_width(), false);
   }
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
     {
      // plan 109 §513 W4: 0x1D4DA's text as 0xB6BE's cells - the last line after the icons (its flush at the B6D0 selection)
      ViewManager *vm = Game::get_game()->get_view_manager();
      Actor *a = in_party ? party->get_actor(cur_party_member) : Game::get_game()->get_player()->get_actor();
      const char *nm = in_party ? party->get_actor_name(cur_party_member) : (a ? a->get_name(true) : "");
      ViewManager::U6PanelText before, after;
      vm->u6_stats_cells(a, nm, before, after);
      vm->u6_draw_cells(before, 0, 11, bg_color);
      DisplayChildren(); //draw buttons
      vm->u6_draw_cells(after, 0, 11, bg_color);
     }
   else
     {
   display_name();
   display_actor_stats();
   DisplayChildren(); //draw buttons
     }
   screen->update(area.x, area.y, area.w, area.h);
  }

 // [U6 orig] plan 109 §513 C3-2: 0x1DF45 skips only the party list (04C0 0x91 && EBB5 0) - an ungated call (the beehive
 // 0x32E63, the balloon's exit 0x34919's 0x1E272) draws its parts over the stats panel until the next 0x1D4DA
 if(u6_overdraw && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   Game::get_game()->get_view_manager()->get_inventory_view()->u6_draw_1df45_parts();
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   u6_vm->u6_ptext_draw(low ? cursor_tile->data : NULL, cursor_pos.px, cursor_pos.py); // plan 109 §513 C3-1b: 0xB6BE's text over any panel

 if(show_cursor && cursor_tile != NULL && !low)
  {
   screen->blit(cursor_pos.px, cursor_pos.py, (unsigned char *)cursor_tile->data,
                8, 16, 16, 16, true, NULL);
   screen->update(cursor_pos.px, cursor_pos.py, 16, 16);
  }
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   Game::get_game()->get_view_manager()->u6_ptext_glyph(); // (4b-3o3: 0x154AE's glyph over the cursor)

}

void ActorView::add_command_icons(Screen *tmp_screen, void *view_manager)
{
 int x_off = 0; // U6 and MD
 int y = 80; // U6
 Tile *tile;
 SDL_Surface *button_image;
 SDL_Surface *button_image2;

 if(Game::get_game()->get_game_type()==NUVIE_GAME_SE)
 {
	x_off = 1; y = 96;
 }
 else if(MD)
	y = 100;

 //FIX need to handle clicked button image, check image free on destruct.

 tile = tile_manager->get_tile(MD?282:387); //left arrow icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 left_button = new GUI_Button(this, x_off, y, button_image, button_image2, this);
 this->AddWidget(left_button);

 tile = tile_manager->get_tile(MD?279:384); //party view icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 party_button = new GUI_Button(view_manager, 16 + x_off, y, button_image, button_image2,this);
 this->AddWidget(party_button);

 tile = tile_manager->get_tile(MD?281:386); //inventory view icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 inventory_button = new GUI_Button(view_manager, 2*16 + x_off, y, button_image, button_image2, this);
 this->AddWidget(inventory_button);

 tile = tile_manager->get_tile(MD?283:388); //right arrow icon
 button_image = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 button_image2 = tmp_screen->create_sdl_surface_from(tile->data, 8, 16, 16, 16);
 right_button = new GUI_Button(this, 3*16 + x_off, y, button_image, button_image2, this);
 this->AddWidget(right_button);

 return;
}

void ActorView::display_name()
{
 char *name;
 int y_off = 0;
 if(MD)
	y_off = 4;
 else if(Game::get_game()->get_game_type()==NUVIE_GAME_SE)
	y_off = 1;

 if(in_party)
	name = party->get_actor_name(cur_party_member);
 else
	name = (char *) Game::get_game()->get_player()->get_actor()->get_name(true);

 if(name == NULL)
  return;

 font->drawString(screen, name, area.x + ((136) - strlen(name) * 8) / 2, area.y + y_off);

 return;
}

void ActorView::display_actor_stats()
{
 Actor *actor;
 char buf[10];
 int x_off = 0;
 int y_off = 0;
 uint8 hp_text_color = 0; //standard text color

 if(in_party)
  actor = party->get_actor(cur_party_member);
 else
  actor = Game::get_game()->get_player()->get_actor();

 if (MD)
 {
	x_off = -1;
 }
 else if(Game::get_game()->get_game_type()==NUVIE_GAME_SE)
 {
	x_off = 2; y_off = - 6;
 }

 hp_text_color = actor->get_hp_text_color();

 // [U6 orig] 0x1D590 / 0x1D5B1 / 0x1D5D2: the panel prints the raw bytes, not the curse / sleep values
 const bool u6_raw_stats = Game::get_game()->get_game_type()==NUVIE_GAME_U6;
 sprintf(buf,"%d", u6_raw_stats ? actor->get_strength() : Game::get_game()->get_script()->call_actor_str_adj(actor));
 uint8 str_len = font->drawString(screen, "STR:", area.x + 5 * 16 + x_off, area.y + y_off + 16);
 font->drawString(screen, buf, area.x + 5 * 16 + x_off + str_len, area.y + y_off + 16, actor->get_str_text_color(), 0);

 sprintf(buf,"%d",u6_raw_stats ? actor->get_dexterity() : Game::get_game()->get_script()->call_actor_dex_adj(actor));
 str_len = font->drawString(screen, "DEX:", area.x + 5 * 16 + x_off, area.y + y_off + 16 + 8);
 font->drawString(screen, buf, area.x + 5 * 16 + x_off + str_len, area.y + y_off + 16 + 8, actor->get_dex_text_color(), 0);

 sprintf(buf,"INT:%d",u6_raw_stats ? actor->get_intelligence() : Game::get_game()->get_script()->call_actor_int_adj(actor));
 font->drawString(screen, buf, area.x + 5 * 16 + x_off, area.y + y_off + 16 + 2 * 8);

 if (MD || Game::get_game()->get_game_type()==NUVIE_GAME_SE)
 {
	sprintf(buf,"%3d",actor->get_hp());
	str_len = font->drawString(screen, "HP:", area.x + 5 * 16 + x_off, area.y + y_off + 16 + 3 * 8);
	font->drawString(screen, buf, strlen(buf), area.x + 5 * 16 + x_off + str_len, area.y + y_off + 16 + 3 * 8, hp_text_color, 0);

	sprintf(buf,"HM:%3d",actor->get_maxhp());
	font->drawString(screen, buf, area.x + 5 * 16 + x_off, area.y + y_off + 16 + 4 * 8);

	sprintf(buf,"Lev:%2d",actor->get_level());
	font->drawString(screen, buf, area.x + 5 * 16 + x_off, area.y + y_off + 16 + 5 * 8);

	font->drawString(screen, "Exper:", area.x + 5 * 16 + x_off, area.y + y_off + 16 + 6 * 8);
	sprintf(buf,"%6d",actor->get_exp());
	font->drawString(screen, buf, area.x + 5 * 16 + x_off, area.y + y_off + 16 + 7 * 8);
	return;
 }

 font->drawString(screen, "Magic", area.x + 5 * 16, area.y + 16 + 4 * 8);
 sprintf(buf,"%d/%d",actor->get_magic(),actor->get_maxmagic());
 font->drawString(screen, buf, area.x + 5 * 16, area.y + 16 + 5 * 8);

 font->drawString(screen, "Health", area.x + 5 * 16, area.y + 16 + 6 * 8);
 sprintf(buf,"%3d",actor->get_hp());
 font->drawString(screen, buf, strlen(buf), area.x + 5 * 16, area.y + 16 + 7 * 8, hp_text_color, 0);
 sprintf(buf,"   /%d",actor->get_maxhp());
 font->drawString(screen, buf, area.x + 5 * 16, area.y + 16 + 7 * 8);

 font->drawString(screen, "Lev/Exp", area.x + 5 * 16, area.y + 16 + 8 * 8);
 sprintf(buf,"%d/%d",actor->get_level(),actor->get_exp());
 font->drawString(screen, buf, area.x + 5 * 16, area.y + 16 + 9 * 8);

 return;
}

GUI_status ActorView::MouseWheel(sint32 x, sint32 y)
{
#if SDL_VERSION_ATLEAST(2, 0, 0)
	int xpos, ypos;
    screen->get_mouse_location(&xpos, &ypos);

    xpos -= area.x;
    ypos -= area.y;
	if(xpos < 0 || ypos > area.y + area.h - 7)
		return GUI_PASS; // goes to MsgScroll
#endif
 if(y > 0)
 {
  View::callback(BUTTON_CB, left_button, Game::get_game()->get_view_manager());
 }
 else if(y < 0)
 {
  View::callback(BUTTON_CB, right_button, Game::get_game()->get_view_manager());
 }
 return GUI_YUM;
}

GUI_status ActorView::MouseDown(int x, int y, int button)
{
	return GUI_PASS;
}

/* Move the cursor around and use command icons.
 */
GUI_status ActorView::KeyDown(SDL_Keysym key)
{
	if(!show_cursor) // FIXME: don't rely on show_cursor to get/pass focus
		return(GUI_PASS);
	KeyBinder *keybinder = Game::get_game()->get_keybinder();
	ActionType a = keybinder->get_ActionType(key);

	// [U6 orig] plan 109 S14b-4: 16399:343-353 - any direction in the actor panel erases first (B6B3 / B6AF / B6B1 -1),
	// a clamped move too
	// [U6 orig] plan 109 §513 W6-1a-2b-3b-2: the stats cursor inside the Cast list (0492 = 2): Enter / TAB are 0x16399's there
	Event *u6ev = Game::get_game()->get_event();
	// [U6 orig] PB-4b-5c-3b-2b-3b: Event::u6_spell_hidden_key handles 0x16399 here, including B6D9.
	if(u6ev->u6_spell_dir_retained || u6ev->u6_mdir == 2) // (PB-4b-5c-5b-12: Event::u6_mdir_panel_key)
		return GUI_PASS;
	if(u6ev->u6_cast_focus == 2 && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style()
       && !(u6ev->u6_ench_switched() && key.sym == SDLK_TAB && (key.mod & KMOD_SHIFT)))   // (PB-4b-5c-5d-4c-2: Shift+TAB is Event's)
	{
		const ActionKeyType kt = keybinder->GetActionKeyType(a);
		if(kt == DO_ACTION_KEY) { u6ev->u6_cast_stats_enter(); return GUI_YUM; }
		if(kt == TOGGLE_CURSOR_KEY) { u6ev->u6_cast_inv_tab(); return GUI_YUM; }
	}
	// [U6 orig] plan 109 §513 PB-4b-2b-1: the stats cursor in Pickpocket's read: Enter is 0x158F7's (Event), TAB goes to Event
	if(u6ev->u6_pp_read() && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
	{
		const ActionKeyType kt = keybinder->GetActionKeyType(a);
		if(kt == DO_ACTION_KEY) { u6ev->u6_pp_stats_enter(); return GUI_YUM; }
		if(kt == TOGGLE_CURSOR_KEY) return GUI_PASS;
	}
	int dir = -1;
	switch(keybinder->GetActionKeyType(a))
	{
		case NORTH_KEY: dir = 0; break; case NORTH_EAST_KEY: dir = 1; break;
		case EAST_KEY: dir = 2; break; case SOUTH_EAST_KEY: dir = 3; break;
		case SOUTH_KEY: dir = 4; break; case SOUTH_WEST_KEY: dir = 5; break;
		case WEST_KEY: dir = 6; break; case NORTH_WEST_KEY: dir = 7; break;
		default: break;
	}
	if(dir >= 0 && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
	{
		u6ev->u6_panel_cursor_erase();
		if(u6ev->u6_idle_stats_cursor(dir))
			return GUI_YUM;
	}
	switch(keybinder->GetActionKeyType(a))
	{
		case SOUTH_WEST_KEY:
		case NORTH_WEST_KEY:
		case WEST_KEY:
			moveCursorToButton(cursor_pos.x - 1);
			break;
		case NORTH_EAST_KEY:
		case SOUTH_EAST_KEY:
		case EAST_KEY:
			moveCursorToButton(cursor_pos.x + 1);
			break;
		case DO_ACTION_KEY:
			u6ev->u6_panel_pixel(true); // [U6 orig] 0x16A7A (4b-3q3)
			select_button();
			break;
		case NORTH_KEY: // would otherwise move invisible mapwindow cursor
		case SOUTH_KEY:
			break;
		default:
//			set_show_cursor(false); // newAction() can move cursor here
			return GUI_PASS;
	}
	return(GUI_YUM);
}

/* Put cursor over one of the command icons. */
void ActorView::moveCursorToButton(sint8 button_num)
{
	if(button_num < 0 || button_num > 3)
		return;
	cursor_pos.x = button_num;
	update_cursor();
	if(!update_display) U6DrvBlock::panel_again(); // plan 115a: the cursor only
	update_display = true;
}

/* Update on-screen location (px,py) of cursor.
 */
void ActorView::update_cursor()
{
	cursor_pos.px = ((cursor_pos.x + 1) * 16) - 16;
	cursor_pos.py = party_button->area.y;
	cursor_pos.px += area.x;
	//cursor_pos.py += area.y;
}

void ActorView::set_show_cursor(bool state)
{
	show_cursor = state;
	if(!update_display) U6DrvBlock::panel_again(); // plan 115a: the cursor only
	update_display = true;
}

void ActorView::open_inventory()
{
	Game *game = Game::get_game();
	Event *event = game->get_event();
	ViewManager *view_manager = game->get_view_manager();
	const bool keep_focus = event->u6_idle_stats() && event->u6_focus2();
	view_manager->set_inventory_mode();
	if(keep_focus)
		view_manager->get_inventory_view()->grab_focus();
}

GUI_status ActorView::callback(uint16 msg, GUI_CallBack *caller, void *data)
{
	if(caller == inventory_button)
	{
		open_inventory();
		return GUI_YUM;
	}
	return View::callback(msg, caller, data);
}

void ActorView::select_button()
{
	ViewManager *view_manager = Game::get_game()->get_view_manager();
	if(cursor_pos.x == 0) // left
		View::callback(BUTTON_CB, left_button, view_manager);
	if(cursor_pos.x == 1) // party
		View::callback(BUTTON_CB, party_button, view_manager);
	if(cursor_pos.x == 2) // inventory
		open_inventory();
	if(cursor_pos.x == 3) // right
		View::callback(BUTTON_CB, right_button, view_manager);
}
