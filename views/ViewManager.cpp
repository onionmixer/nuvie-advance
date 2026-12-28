/*
 *  ViewManager.cpp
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
#include <math.h>
#include <algorithm>
#include <cassert>
#include "nuvieDefs.h"
#include "Configuration.h"
#include "U6misc.h"

#include "GUI.h"

#include "ViewManager.h"
#include "LangCatalog.h"
#include "LangEngine.h"
#include "LangText.h"

#include "Actor.h"

#include "ActorView.h"
#include "PortraitView.h"
#include "InventoryView.h"
#include "InventoryWidget.h"
#include "DollViewGump.h"
#include "ContainerViewGump.h"
#include "PortraitViewGump.h"
#include "SignViewGump.h"
#include "ScrollViewGump.h"
#include "PartyView.h"
#include "SpellView.h"
#include "Magic.h"
#include "SpellViewGump.h"
#include "SunMoonRibbon.h"
#include "MapWindow.h"
#include "MapEditorView.h"
#include "MsgScroll.h"
#include "Party.h"
#include "Event.h"
#include "Script.h"
#include "Portrait.h"
#include "UseCode.h"
#include "NuvieBmpFile.h"
#include "MDSkyStripWidget.h"
#include "DollWidget.h"
#include "FontManager.h"
#include "GamePalette.h"
#include "Font.h"
#include "U6DrvBlock.h"
#include "U6ObjListBridge.h"
#include "ActorManager.h"

ViewManager::ViewManager(Configuration *cfg)
{
 lang_clear();
 config = cfg;
 config->value("config/GameType",game_type);
 current_view = NULL; gui = NULL; font = NULL;
 u6_prompt_serial=0;u6_view_version=0; u6_033a=0; u6_e70d=0; u6_e6f6=0; u6_e6f4=0; u6_e6f7=0;
 for(int k = 0; k < 8; k++) u6_slot[k] = 0;
 for(int k = 0; k < 9; k++) u6_e6f9[k] = 0;
 for(int k = 0; k < 7; k++) u6_e6f9_hi[k] = 0;
 for(int k = 0; k < 12; k++) u6_e70f[k] = 0;
 u6_e70f_ok = false; u6_slot_ok = false; u6_e70f_root = -1; u6_e70f_skip = 0; // (PB-4b-4b-2: nothing captured / filled yet)
 u6_e7a1 = 0; u6_e727 = 0; for(int k = 0; k < 4; k++) u6_e7a3[k] = 0; // (BSS: process lifetime, not saved, not reset by Restore)
 memset(u6_svar, 0, sizeof(u6_svar)); // plan 109 §513 2b C3a-2: $0..$9 (BSS, the same lifetime)
 u6_ebb4 = 0; // plan 109 §513 2b C3b: the Seance flag (BSS)
 u6_e79c = 0; memset(u6_e732, 0, sizeof(u6_e732)); u6_b773 = false; // plan 109 §513 2b C3c: ds:E79C / E732 / B773 (BSS)
 u6_e79d = 0; u6_e79f = 0; // plan 109 §513 2b C3b-2: ds:E79D / E79F (BSS, not in the save)
 u6_e70f_view = NULL;
 u6_e70b = 0; u6_ecc4_latent = false; u6_look_flag = false; u6_window = 0xB6D0; u6_ptext_input = false; u6_ptext_phase = 0; u6_ptext_wait = 0;
 tile_manager = NULL; obj_manager = NULL; party = NULL;
 portrait = NULL; actor_view = NULL; inventory_view = NULL;
 portrait_view = NULL; party_view = NULL; spell_view = NULL;
 doll_next_party_member = 0;
 ribbon = NULL;
 mdSkyWidget = NULL;
}

ViewManager::~ViewManager()
{
 // only delete the views that are not currently active
 if (current_view != actor_view)     delete actor_view;
 if (current_view != inventory_view) delete inventory_view;
 if (current_view != party_view)     delete party_view;
 if (current_view != portrait_view)  delete portrait_view;
 if (current_view != spell_view)  delete spell_view;

}

bool ViewManager::init(GUI *g, Font *f, Party *p, Player *player, TileManager *tm, ObjManager *om, Portrait *por)
{
 gui = g;
 font = f;
 party = p;
 tile_manager = tm;
 obj_manager = om;
 portrait = por;

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   gui->get_screen()->u6_plane_start(); // [U6 orig] plan 113q: the palette index of every pixel (a table pointer can read the screen)

 uint16 x_off = Game::get_game()->get_game_x_offset();
 uint16 y_off = Game::get_game()->get_game_y_offset();
 if(Game::get_game()->is_original_plus())
	 x_off += Game::get_game()->get_game_width() - 320;

 u6_panel_x = 176+x_off; u6_panel_y = 8+y_off;
 inventory_view = new InventoryView(config);
 inventory_view->init(gui->get_screen(), this, 176+x_off,8+y_off, font, party, tile_manager, obj_manager);

 portrait_view = new PortraitView(config);
 portrait_view->init(176+x_off,8+y_off, font, party, player, tile_manager, obj_manager, portrait);

 if(!Game::get_game()->is_new_style())
 {
	 //inventory_view = new InventoryView(config);
	 //inventory_view->init(gui->get_screen(), this, 176+x_off,8+y_off, font, party, tile_manager, obj_manager);
	 actor_view = new ActorView(config);
	 actor_view->init(gui->get_screen(), this, 176+x_off,8+y_off, font, party, tile_manager, obj_manager, portrait);

	 party_view = new PartyView(config);
	 if(game_type==NUVIE_GAME_U6)
	 {
	   party_view->init(this,168+x_off,6+y_off, font, party, player, tile_manager, obj_manager);
	   spell_view = new SpellView(config);
	 }
	 else
	 {
	   party_view->init(this,176+x_off,6+y_off, font, party, player, tile_manager, obj_manager);
	 }
	 if(game_type == NUVIE_GAME_MD)
	 {
		 if(Game::get_game()->is_new_style() == false)
		 {
		   mdSkyWidget = new MDSkyStripWidget(config, Game::get_game()->get_clock(), player);
		   mdSkyWidget->init(32 + x_off, 2 + y_off);
		   gui->AddWidget(mdSkyWidget);
		   if(Game::get_game()->is_original_plus())
		     mdSkyWidget->Hide();
		 }
	 }
 }
 else
 {
	 //inventory_view = new InventoryViewGump(config);
	 //inventory_view->init(gui->get_screen(), this, 176+x_off,8+y_off, font, party, tile_manager, obj_manager);
	 if(game_type==NUVIE_GAME_U6)
	 {
	   spell_view = new SpellViewGump(config);
	   ribbon = new SunMoonRibbon(player, Game::get_game()->get_weather(), tile_manager);
	   ribbon->init(gui->get_screen());
	   gui->AddWidget(ribbon);
	   ribbon->Hide(); //will be shown on first call to update()
	 }
 }

 uint16 spell_x_offset = 168+x_off;
 if(Game::get_game()->is_new_style())
 {
	spell_x_offset = Game::get_game()->get_game_width() - SPELLVIEWGUMP_WIDTH + x_off;
 }

 if(spell_view)
 {
   spell_view->init(gui->get_screen(), this, spell_x_offset, 6+y_off, font, party, tile_manager, obj_manager);
 }
 //set_current_view((View *)party_view);

 return true;
}

void ViewManager::reload()
{
 Event *event = Game::get_game()->get_event();
 const bool look = event->is_looking_at_spellbook() && event->u6_cursor_active();
 if(look)
   event->u6_look_list_focus(0);
 u6_set_033a(); // [U6 orig] plan 113n: 0x149D7 04C0 = 0x91, 033A = 1 - the party list is drawn anew
 u6_window = 0xB6D0; u6_ptext.clear_cells(); // plan 109 §513 C3-1b: a load starts with the message window (recorded)
 ++u6_view_version;u6_prompt_owners.clear();
 if(!Game::get_game()->is_new_style())
   actor_view->set_party_member(0);
 inventory_view->lock_to_actor(false);
 inventory_view->set_party_member(0);

 set_party_mode();
 if(look)
   {
    event->u6_spellbook_look_end(); // Discard the saved panel after selecting the loaded game's panel.
    event->set_looking_at_spellbook(false);
    if(event->get_mode() == LOOK_MODE)
      event->endAction(false);
   }
 update();
 if(inventory_view && inventory_view->get_inventory_widget())
   inventory_view->get_inventory_widget()->u6_cache_shown(); // plan 109 §513 C1a: a load - the next 0x1E2B5's count
}

bool ViewManager::set_current_view(View *view)
{
 const unsigned long long previous_version = u6_view_version++;
 uint8 cur_party_member;

 //actor_view->set_party_member(cur_party_member);
 if(view == NULL ) // || game_type != NUVIE_GAME_U6) //HACK! remove this when views support MD and SE
   return false;
 // [U6 orig] plan 109 §513 W6-1b-1b-ii: 04B3 is one word - with 04C0 apart from the shown panel it is 04C0's view's member
 View *member_src = u6_logical ? u6_logical : current_view;
 u6_logical = NULL; // plan 109 §513 W6-1b-1b-i: the shown view is 04C0 again

 if(current_view == view) // nothing to do if view is already the current_view.
   {
    if(view == member_src && (view == inventory_view || view == actor_view || view == party_view))
      {
       Event *event = Game::get_game()->get_event();
       if(event->u6_look_panel_version && event->u6_look_panel_version == previous_version)
         event->u6_look_panel_version = u6_view_version;
      }
    return false;
   }

 if(current_view != NULL)
   {
    gui->removeWidget((GUI_Widget *)current_view);//remove current widget from gui

    cur_party_member = member_src->get_party_member_num();
    { U6OobCarry carry(this); view->set_party_member(cur_party_member); } // (plan 109 §513 W6-1b-2b-1: a copy of 04B3 - the out-of-roster word kept)
   }

 if(actor_view && game_type == NUVIE_GAME_U6)
   actor_view->u6_set_overdraw(false); // plan 109 §513 C3-2: another panel (or the stats panel drawn anew by 0x1D4DA)
 if(spell_view && game_type == NUVIE_GAME_U6)
   spell_view->u6_set_overdraw(0); // (W6-1a-2b-4a: another panel, or the list opened - 0x21671 clears the panel)
 if(portrait_view && game_type == NUVIE_GAME_U6)
   portrait_view->u6_set_overdraw(false); // (W2)
 if(game_type == NUVIE_GAME_U6 && view != current_view)
   { u6_ptext.clear_cells(); u6_spell_over_off(); U6ObjListBridge::get()->panel_drawn(false); } // (C3-1b: another panel drawn; W6-1a-2b-4c; plan 113n)
 current_view = view;
 view->Show();
 gui->AddWidget((GUI_Widget *)view);
 if (view == (View *)inventory_view) // [U6 orig] plan 109i-42 §220m: the inventory panel drawn (0x1E2B5 sets ds:E709)
   Game::get_game()->get_event()->u6_note_inventory_root();
 if (game_type == NUVIE_GAME_U6 && view == (View *)inventory_view) // plan 109 §513 C2b-1: the doll drawn below is a 0x1DB44 draw
   {
    u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x1E2B5 -> 0x1E272 clears the cells before 0x1DF45's doll
    u6_doll_snapshot(inventory_view->get_doll_widget(), u6_two_hand_flag());
    inventory_view->get_inventory_widget()->u6_drop_drawn(); // (plan 114c)
   }
 U6DrvBlock::panel_due(true, true); // plan 115a: another panel, not the last one drawn again
 view->Redraw();
 gui->Display();
 u6_status_number(false); // [U6 orig] 0x171C3 sets ds:033A: 0x13A67 prints the new panel (plan 109i-39b2)
 if (game_type == NUVIE_GAME_U6 && view == (View *)inventory_view)
   u6_e70f_capture(); // (2b: 0x1DF45's grid - the cells)
 u6_set_033a(); // [U6 orig] plan 109 §513 2b-2: that 033A - 0x13A67 at the next command checkpoint (0x1E2B5: page 0, the member's list)

  if(actor_view)
  {
    if(view != actor_view)
    {
      actor_view->set_show_cursor(false);
      actor_view->release_focus();
    } 
  }

  if(inventory_view)
  {
    // PB-4b-5c-3b-2b-3a: nuvie's own view change also drops a focus retained on the party panel.
    Event *event = Game::get_game()->get_event();
    if(game_type == NUVIE_GAME_U6 && event && (view != inventory_view || event->u6_spell_dir_retained))
      event->u6_sdir_inv_left(true);
    if(view != inventory_view)
    {
      inventory_view->set_show_cursor(false);
      inventory_view->release_focus();
    } 
  }

 return true;
}

void ViewManager::close_current_view()
{
	if(current_view == NULL)
		return;

	gui->removeWidget((GUI_Widget *)current_view);//remove current widget from gui
	current_view = NULL;
}

void ViewManager::update()
{
 if(current_view)
   current_view->Redraw();

 if(ribbon && ribbon->Status() == WIDGET_HIDDEN)
 {
	 ribbon->Show();
 }

 if(mdSkyWidget)
 {
   mdSkyWidget->Redraw();
 }

 return;
}

// We only change to portrait mode if the actor has a portrait.
void ViewManager::set_portrait_mode(Actor *actor, const char *name)
{
 // [U6 orig] plan 109 §513 C2a-3c: 0x2F969's start (2F969.c 18-75), with a portrait or not: E70B = 0; a party member
 // sets 04B3 to its roster slot (the panel's member), anyone else is E70D during the fill; the 8 slots cleared and filled
 // from its readied records but 0x150 / 0x151 by 0x1DA30's rules (class 8: E6EE = 1, E70B or E6F9[slot] = 1; a
 // not-readiable class writes E6E4[-1] = E6E2) - the cache stays this actor's afterwards
 bool u6_member = false;
 if(game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style() && actor)
   {
    u6_member = u6_look_fill(actor);
    // plan 109 §513 C2b-1: 0x2F969's own 0x1DB44 (0x2FB95 / 0x2FBB7) before its end clears E70D / E70B
    u6_doll_snapshot(portrait_view->get_doll_widget(), u6_look_flag);
   }
 // [U6 orig] plan 109 §513 2c-1: the Look / talk panel 0x2F969 ends with E70D = 0 (0x2FC94), its portrait or not
 if(game_type == NUVIE_GAME_U6)
   { u6_e70d = 0; u6_e70b = 0; u6_window = 0xB6D0; } // (2F969.c 133: E70B = 0 too; C3-1b: 0x2FC83 selects 0xB6D0, always)
 View *u6_prev = u6_logical_view(); // [U6 orig] plan 109 §513 W6-1b-1b-i: 0x2F969's uVar4 = 04C0 (2F969.c 23)
 if(portrait_view->set_portrait(actor, name) == true)
  {
   if(game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
     {
      u6_ptext_seed_look(name); // plan 109 §513 C3-1b stage 3b: 0x2F969 drew its panel and the name in 0xB6BE
      u6_set_033a();              // [U6 orig] W6-1b-1b-i: its panel drawn, 033A + 1 before the wait (2F969.c 81-107)
      u6_look_prev = u6_prev;
      portrait_view->u6_clear_overlays(); // (a new panel)
     }
   portrait_view->u6_set_solo_clamp_off(u6_member); // (the written 04B3 is carried as it is)
   set_current_view((View *)portrait_view);
   portrait_view->u6_set_solo_clamp_off(false);
   // [U6 orig] W6-1b-1b-ii: 04C0 = 0x9E now (set_current_view cleared the logical view even when the panel was already
   // shown - a finished Look's), and 04B3 (the fill wrote it into 04C0's view) goes with it
   if(game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style() && u6_prev && u6_prev != (View *)portrait_view)
     {
      portrait_view->u6_set_solo_clamp_off(true);
      { U6OobCarry carry(this); portrait_view->set_party_member(u6_prev->get_party_member_num()); } // (plan 109 §513 W6-1b-2b-1: a copy of 04B3 - the out-of-roster word kept)
      portrait_view->u6_set_solo_clamp_off(false);
     }
  }
}

void ViewManager::set_inventory_mode()
{
 set_current_view((View *)inventory_view);
 Event *event = Game::get_game()->get_event();
 if(event->get_mode() == EQUIP_MODE || event->get_mode() == INPUT_MODE
    || event->get_mode() == ATTACK_MODE)
	inventory_view->set_show_cursor(true);
}

void ViewManager::set_party_mode()
{
 Event *event = Game::get_game()->get_event();
 if(event->get_mode() == EQUIP_MODE)
	 event->cancelAction();
 else if(event->get_mode() == INPUT_MODE || event->get_mode() == ATTACK_MODE)
	 event->moveCursorToMapWindow();

 if(!Game::get_game()->is_new_style())
	 set_current_view((View *)party_view);
 return;
}

void ViewManager::set_actor_mode(bool u6_shared_cell)
{
 set_current_view((View *)actor_view);
 Event *event = Game::get_game()->get_event();
 if(u6_shared_cell && event->u6_idle_stats_cursor())
   return;
 if(event->get_mode() == EQUIP_MODE || event->get_mode() == INPUT_MODE
    || event->get_mode() == ATTACK_MODE)
 {
	actor_view->set_show_cursor(true);
	actor_view->moveCursorToButton(2);
 }
}

void ViewManager::set_spell_mode(Actor *caster, Obj *spell_container, bool eventMode, Obj *second_container)
{
 if(spell_view != NULL)
 {
   spell_view->set_spell_caster(caster, spell_container, eventMode, second_container);
   set_current_view((View *)spell_view);
 }
 return;
}

void ViewManager::close_spell_mode()
{
  if(spell_view)
  {
	  //FIXME this should set previous view. Don't default to inventory view.
	  spell_view->release_focus();
	  // [U6 orig] plan 109 §513 W6-1a-2a: the Cast's list ends with 04C0 = EBAB, 033A + 1, 0x13A67 (259E6.c 82-84)
	  if(game_type == NUVIE_GAME_U6)
		  { Game::get_game()->get_event()->u6_cast_foreign = false; Game::get_game()->get_event()->u6_cast_focus_close(true); } // (W6-1a-2b-1 / 2b-3a: the list is gone; PB-4b-5b: 0492 kept for the dispatch)
	  if(!Game::get_game()->is_new_style() && game_type == NUVIE_GAME_U6 && u6_cast_list)
	  {
		  u6_cast_list = false;
		  u6_restore_ebab();
	  }
	  // [U6 orig] plan 109 §513 PB-4b-5c-5d-3d: Enchant's list (0x2497A) is restored by the Cast's end only (0x25CDB: Magic::u6_cast_end)
	  else if(game_type == NUVIE_GAME_U6 && u6_cast_ebab && current_view == (View *)spell_view && spell_view->u6_event_read()
	          && Game::get_game()->get_event()->u6_cursor_active())
		  spell_view->u6_set_kept(true);
	  else if(!Game::get_game()->is_new_style())
		  set_inventory_mode();
	  else
		  close_current_view();
  }
}

/* [U6 orig] plan 109 §513 W6-1a-2a: 04C0 = EBAB, 033A + 1, 0x13A67 at once (259E6.c 82-84 / 108-112): the view before the
 * Cast, 04B3 carried by set_current_view (the logical / shown view's member at that time). A Look panel or the list itself
 * as EBAB cannot occur (0x2F969 restores 04C0) - the inventory then (recorded). */
void ViewManager::u6_restore_ebab()
{
 View *v = u6_cast_ebab;
 if(v == NULL || v == (View *)spell_view || v == (View *)portrait_view)
   {
    u6_ebab_later = false;
    set_inventory_mode();
    return;
   }
 if(v == (View *)inventory_view)
   set_inventory_mode();
 else
   set_current_view(v);
 u6_set_033a();
 if(u6_ebab_later)
   u6_ebab_later = false;
 else
   u6_panel_refresh();
}

void ViewManager::open_doll_view(Actor *actor, unsigned long long owner)
{
	Screen *screen = Game::get_game()->get_screen();

	if(Game::get_game()->is_new_style())
	{
		if(actor == NULL)
		{
			actor = doll_view_get_next_party_member();
		}
		DollViewGump *doll = get_doll_view(actor);
		if(doll == NULL)
		{
			uint16 x_off = Game::get_game()->get_game_x_offset();
			uint16 y_off = Game::get_game()->get_game_y_offset();
			uint8 num_doll_gumps = doll_gumps.size();
			doll = new DollViewGump(config);
			uint16 x = 12 * num_doll_gumps;
			uint16 y = 12 * num_doll_gumps;

			if(y + DOLLVIEWGUMP_HEIGHT > screen->get_height())
				y = screen->get_height() - DOLLVIEWGUMP_HEIGHT;

			doll->init(Game::get_game()->get_screen(), this, x + x_off, y + y_off, actor, font, party, tile_manager, obj_manager);

			add_view((View *)doll);
			add_gump(doll);
			doll_gumps.push_back(doll);
			if(owner) u6_prompt_owners[doll]=owner;
		}
		else
		{
			if(!owner || u6_prompt_owners[doll]!=owner) u6_prompt_owners.erase(doll);
			move_gump_to_top(doll);
		}
	}
}

Actor *ViewManager::doll_view_get_next_party_member()
{
	if(doll_gumps.empty())
	{
		doll_next_party_member = 0; //reset to first party member when there are no doll gumps on screen.
	}
	Actor *a = party->get_actor(doll_next_party_member);
	doll_next_party_member = (doll_next_party_member + 1) % party->get_party_size();

	return a;
}

DollViewGump *ViewManager::get_doll_view(Actor *actor)
{
	std::list<DraggableView *>::iterator iter;
	for(iter=doll_gumps.begin(); iter != doll_gumps.end();iter++)
	{
		DollViewGump *view = (DollViewGump *)*iter;
		if(view->get_actor() == actor)
		{
			return view;
		}
	}

	return NULL;
}

ContainerViewGump *ViewManager::get_container_view(Actor *actor, Obj *obj)
{
	std::list<DraggableView *>::iterator iter;
	for(iter=container_gumps.begin(); iter != container_gumps.end();iter++)
	{
		ContainerViewGump *view = (ContainerViewGump *)*iter;
		if(actor)
		{
			if(view->is_actor_container() && view->get_actor() == actor)
			{
				return view;
			}
		}
		else if(obj)
		{
			if(!view->is_actor_container() && view->get_container_obj() == obj)
			{
				return view;
			}
		}
	}

	return NULL;
}

void ViewManager::open_container_view(Actor *actor, Obj *obj, unsigned long long owner)
{
	ContainerViewGump *view = get_container_view(actor, obj);

	if(view == NULL)
	{
		uint16 x_off = Game::get_game()->get_game_x_offset();
		uint16 y_off = Game::get_game()->get_game_y_offset();
		uint16 container_x, container_y;
		if(!Game::get_game()->is_new_style()) {
			container_x = x_off;
			container_y = y_off;
		} else {
			container_x = Game::get_game()->get_game_width() - 120 + x_off;
			container_y = 20 + y_off;
		}

		view = new ContainerViewGump(config);
		view->init(Game::get_game()->get_screen(), this, container_x, container_y, font, party, tile_manager, obj_manager, obj);
		if(actor)
			view->set_actor(actor);
		else
			view->set_container_obj(obj);

		container_gumps.push_back(view);
		add_gump(view);
		add_view((View *)view);
		if(owner) u6_prompt_owners[view]=owner;
	}
	else
	{
		if(!owner || u6_prompt_owners[view]!=owner) u6_prompt_owners.erase(view);
		move_gump_to_top(view);
	}
}

void ViewManager::close_container_view(Actor *actor)
{
	ContainerViewGump *view = get_container_view(actor, NULL);

	if(view)
	{
		close_gump(view);
	}
}

/* plan 112o: the window on a container whose object goes (its record was handed out again) */
void ViewManager::u6_close_container_of(Obj *obj)
{
	ContainerViewGump *view = obj ? get_container_view(NULL, obj) : NULL;

	if(view)
		close_gump(view);
}

void ViewManager::open_mapeditor_view()
{
	if(Game::get_game()->is_new_style() && Game::get_game()->is_roof_mode())
	{
		uint16 x_off = Game::get_game()->get_game_x_offset();
		uint16 y_off = Game::get_game()->get_game_y_offset();
		x_off += Game::get_game()->get_game_width() - 90;
		MapEditorView *view = new MapEditorView(config);
		view->init(Game::get_game()->get_screen(), this, x_off , y_off, font, party, tile_manager, obj_manager);
		add_view((View *)view);
		view->grab_focus();
	}
}

void ViewManager::open_portrait_gump(Actor *a)
{
	if(Game::get_game()->is_new_style())
	{
		uint16 x_off = Game::get_game()->get_game_x_offset();
		uint16 y_off = Game::get_game()->get_game_y_offset();
		PortraitViewGump *view = new PortraitViewGump(config);
		view->init(Game::get_game()->get_screen(), this, 62 + x_off, y_off, font, party, tile_manager, obj_manager, portrait, a);
		add_view((View *)view);
		add_gump(view);
		view->grab_focus();
	}
}

void ViewManager::open_sign_gump(const char *sign_text, uint16 length)
{
	if(Game::get_game()->is_using_text_gumps()) // check should be useless
	{
		SignViewGump *view = new SignViewGump(config);
		view->init(Game::get_game()->get_screen(), this, font, party, tile_manager, obj_manager, sign_text, length);
		add_view((View *)view);
		add_gump(view);
		view->grab_focus();
	}
}

void ViewManager::open_scroll_gump(const char *text, uint16 length, const std::string *lang_text)
{
  if(Game::get_game()->is_using_text_gumps()) // check should be useless
  {
    ScrollViewGump *view = new ScrollViewGump(config);
    view->init(Game::get_game()->get_screen(), this, font, party, tile_manager, obj_manager, string(text,length), lang_text);
    add_view((View *)view);
    add_gump(view);
    view->grab_focus();
  }
}

void ViewManager::add_view(View *view)
{
	view->Show();
	gui->AddWidget((GUI_Widget *)view);
	if(Game::get_game()->is_new_style())
	{
		Game::get_game()->get_scroll()->moveToFront();
	}
	view->Redraw();
	gui->Display();
}

void ViewManager::add_gump(DraggableView *gump)
{
	gumps.push_back(gump);
	Game::get_game()->get_map_window()->set_walking(false);
	if(ribbon)
	{
	  ribbon->extend();
	}
}

void ViewManager::close_gump(DraggableView *gump)
{
	u6_prompt_owners.erase(gump);
	gumps.remove(gump);
	container_gumps.remove(gump);
	doll_gumps.remove(gump);

	gump->close_view();
	gump->Delete();
	//gui->removeWidget((GUI_Widget *)gump);

	if(gumps.empty() && ribbon != NULL)
	{
	  ribbon->retract();
	}
}

void ViewManager::open_u6_prompt_views(Actor *actor, unsigned long long owner)
{
    assert(owner);
    open_container_view(actor,NULL,owner);open_doll_view(actor,owner);
}

void ViewManager::finish_u6_prompt_views(unsigned long long owner, bool close)
{
    if(!owner) return;
    for(;;)
    {
        std::map<DraggableView *,unsigned long long>::iterator found=u6_prompt_owners.end();
        for(std::map<DraggableView *,unsigned long long>::iterator i=u6_prompt_owners.begin();i!=u6_prompt_owners.end();++i)
            if(i->second==owner) { found=i;break; }
        if(found==u6_prompt_owners.end()) break;
        DraggableView *view=found->first;u6_prompt_owners.erase(found);
        // A closed/replaced view has already lost its owner; never dereference a saved stale pointer.
        if(close && std::find(gumps.begin(),gumps.end(),view)!=gumps.end()) close_gump(view);
    }
}

void ViewManager::close_all_gumps()
{
	std::list<DraggableView *>::iterator iter;
	for(iter=gumps.begin(); iter != gumps.end();)
	{
		DraggableView *gump = *iter;
		iter++;

		close_gump(gump);
	}
	//TODO make sure all gump objects have been deleted by GUI.
}

void ViewManager::move_gump_to_top(DraggableView *gump)
{
	gump->moveToFront();
	Game::get_game()->get_scroll()->moveToFront();
}

// callbacks for switching views

GUI_status partyViewButtonCallback(void *data)
{
 ViewManager *view_manager;

 view_manager = (ViewManager *)data;

 view_manager->set_party_mode();

 return GUI_YUM;
}

GUI_status actorViewButtonCallback(void *data)
{
 ViewManager *view_manager;

 view_manager = (ViewManager *)data;

 view_manager->set_actor_mode(true); // [U6 orig] 0x1585F -> 0x1713C keeps the party focus

 return GUI_YUM;
}

GUI_status inventoryViewButtonCallback(void *data)
{
 ViewManager *view_manager;

 view_manager = (ViewManager *)data;

 view_manager->set_inventory_mode();

 return GUI_YUM;
}

void ViewManager::double_click_obj(Obj *obj, const MapCoord *use_square)
{
    Event *event = Game::get_game()->get_event();
    if(Game::get_game()->get_usecode()->is_readable(obj)) // look at a scroll or book
    {
        event->set_mode(LOOK_MODE);
        event->u6_look_and_end(obj);
    }
    else if(event->newAction(USE_MODE))
        event->select_obj(obj,NULL,use_square);
}

unsigned int ViewManager::get_display_weight(float weight)
{
	if(weight > 1)
		return static_cast<unsigned int>(roundf(weight));
	else if(weight > 0)
		return 1;
	else // weight == 0 (or somehow negative)
		return 0;
}

/* [U6 orig] 0x1DF06: the shown weight of a signed word in tenths - q = w / 10, rem = w % 10 (CWD/IDIV, toward zero);
 * q != 0: q + (rem >= 5), else rem != 0 (so 1..9 and -1..-9 show 1). */
int ViewManager::u6_weight_display(uint16 w)
{
	int v = (sint16)w;
	int q = v / 10, rem = v % 10;
	if(q != 0)
		return q + (rem >= 5 ? 1 : 0);
	return rem != 0 ? 1 : 0;
}

/* [U6 orig] 0x1E1FA / 0x1E245 (plan 109i10c weight-display): fmt(E6F4) and fmt(E6F7 + E6F4) of the actor shown, summed
 * afresh here (the original draws its cache, which 0x1E272 refreshes - see the plan for the stale paths not ported). */
bool ViewManager::u6_weights(Actor *actor, int *equip, int *total, bool panel)
{
	if(Game::get_game()->get_game_type() != NUVIE_GAME_U6 || actor == NULL)
		return false;
	uint16 e6f4, e6f7;
	actor->u6_inventory_sums(&e6f4, &e6f7);
	if(panel && u6_cache_classic()) // [U6 orig] plan 109 §513 C1b: the classic panel's 1DF45 draws the cache (gumps keep their actor's)
	  { e6f4 = u6_e6f4; e6f7 = u6_e6f7; }
	*equip = u6_weight_display(e6f4);
	*total = u6_weight_display((uint16)(e6f7 + e6f4));
	return true;
}

/* [U6 orig] ds:08BE "E:" / ds:08C1 "I:" (drawn by 0x1E2B5) and ds:08B6 "%d%/%ds" with STR and STR * 2 (a word) */
bool ViewManager::u6_weight_strings(Actor *actor, char *e, char *i, size_t n, bool panel)
{
	int equip, total;
	if(!u6_weights(actor, &equip, &total, panel))
		return false;
	uint8 strength = actor->get_strength();
	snprintf(e, n, "E:%d/%ds", equip, strength);
	snprintf(i, n, "I:%d/%ds", total, strength * 2);
	return true;
}

// beginning of custom doll functions shared between DollWidget and DollViewGump
std::string ViewManager::getDollDataDirString()
{
  if(!DollDataDirString.empty())
    return DollDataDirString;
  DollDataDirString = GUI::get_gui()->get_data_dir();
  std::string path;
  build_path(DollDataDirString, "images", path);
  DollDataDirString = path;
  build_path(DollDataDirString, "gumps", path);
  DollDataDirString = path;
  build_path(DollDataDirString, "doll", path);
  DollDataDirString = path;

  return DollDataDirString;
}

SDL_Surface *ViewManager::loadAvatarDollImage(SDL_Surface *avatar_doll, bool orig) {
	char filename[17]; //avatar_nn_nn.bmp\0
	std::string imagefile;
	uint8 portrait_num = Game::get_game()->get_portrait()->get_avatar_portrait_num();

	sprintf(filename, "avatar_%s_%02d.bmp", get_game_tag(Game::get_game()->get_game_type()), portrait_num);
	if(orig) {
		build_path(getDollDataDirString(), "orig_style", imagefile);
		build_path(imagefile, filename, imagefile);
	} else {
		build_path(getDollDataDirString(), filename, imagefile);
	}
	if(avatar_doll != NULL)
		SDL_FreeSurface(avatar_doll);
	NuvieBmpFile bmp;
	avatar_doll = bmp.getSdlSurface32(imagefile);
	if(avatar_doll == NULL)
		avatar_doll = loadGenericDollImage(orig);
	return avatar_doll;
}

SDL_Surface *ViewManager::loadCustomActorDollImage(SDL_Surface *actor_doll, uint8 actor_num, bool orig) {
  char filename[17]; //actor_nn_nnn.bmp\0
  std::string imagefile;

  if(actor_doll != NULL)
    SDL_FreeSurface(actor_doll);

  sprintf(filename, "actor_%s_%03d.bmp", get_game_tag(Game::get_game()->get_game_type()), actor_num);
  if(orig) {
    build_path(getDollDataDirString(), "orig_style", imagefile);
    build_path(imagefile, filename, imagefile);
  } else {
    build_path(getDollDataDirString(), filename, imagefile);
  }
  NuvieBmpFile bmp;
  actor_doll = bmp.getSdlSurface32(imagefile);

  if(actor_doll == NULL)
    actor_doll = loadGenericDollImage(orig);
  return actor_doll;
}

SDL_Surface *ViewManager::loadGenericDollImage(bool orig) {
  char filename[14]; //avatar_nn.bmp\0
  std::string imagefile;

  sprintf(filename, "actor_%s.bmp", get_game_tag(Game::get_game()->get_game_type()));
  if(orig) {
    build_path(getDollDataDirString(), "orig_style", imagefile);
    build_path(imagefile, filename, imagefile);
  } else {
    build_path(getDollDataDirString(), filename, imagefile);
  }
  NuvieBmpFile bmp;
  return bmp.getSdlSurface32(imagefile);
}

/* [U6 orig] plan 109i-39b2: the last number the status panel prints sets ds:049D - 0x13A67 (on ds:033A, by ds:04C0):
 * the party list 0x1D25C ("%3d" hit points of each shown member: the last shown), a member's stats 0x1D4DA (its last
 * "%d%/%d" ends with the experience) and the inventory 0x1DF45 ("%d%/%ds" weights ending with STR x 2). The commands'
 * 0x1E272 redraws the inventory 0x1DF45, which leaves the party list alone (04C0 0x91). Called on the original's
 * reprint events, not per frame. */
/* [U6 orig] plan 109 §513 2b-1: the status view the 033A writers test - ds:04C0 by the panel (0x92 inventory, 0x91 the
 * party list, 0x90 a member's stats, else none of them) and ds:04B3 its member - into the model */
void ViewManager::u6_view_state_sync()
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style())
   return;
 int c0 = 0;
 View *lv = u6_logical_view(); // plan 109 §513 W6-1b-1b-i: 04C0 apart from the shown panel
 if(lv != NULL && lv == (View *)inventory_view) c0 = 0x92;
 else if(lv != NULL && lv == (View *)party_view) c0 = 0x91;
 else if(lv != NULL && lv == (View *)actor_view) c0 = 0x90;
 U6ObjListBridge::get()->view_state_sync(lv ? (int)lv->get_party_member_num() : 0, c0);
}

/* [U6 orig] the 033A writers' own test (0x1AC65 / 0x1B8B8 ...: 04C0 == 0x92 and the record in roster[04B3]'s tree) for a
 * change nuvie makes without the model (the shadow stopped) */
/* [U6 orig] plan 109 §513 C1a: 0x1DA30 / 0x1D998's E6F6 = the root's direct records not readied (0x18), a byte */
bool ViewManager::u6_cache_classic() const
{
 return game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style();
}

/* [U6 orig] plan 109 §513 C1b: 1D998 / 1DA30 - E6F6 = E6F7 = 0, E6F4 = 0 only for an actor root; a readied direct
 * record adds its weight byte to E6F4, any other 0x1D8B1 + 0x1D957 to E6F7 (word sums) - a bag root keeps E6F4 */
void ViewManager::u6_cache_count(Actor *a, Obj *c)
{
 if(!u6_cache_classic())
   return;
 { U6ObjListBridge *b = U6ObjListBridge::get(); b->ring_walk(c ? b->obj_record(c) : a ? (int)a->get_actor_num() : -1); } // [U6 orig] plan 112o
 u6_e6f6 = InventoryWidget::u6_count_listed(a, c);
 if(c)
   {
    u6_e6f7 = 0;
    if(c->container)
      for(U6Link *link = c->container->start(); link != NULL; link = link->next)
        {
         Obj *o = (Obj *)link->data;
         if(U6ObjListBridge::get()->inventory_weight_readied(o))
           u6_e6f4 = (uint16)(u6_e6f4 + obj_manager->get_obj_weight_unscaled(o->obj_n));
         else
           u6_e6f7 = (uint16)(u6_e6f7 + obj_manager->u6_obj_weight_int(o, true));
        }
   }
 else if(a)
   a->u6_inventory_sums(&u6_e6f4, &u6_e6f7);
}

bool ViewManager::u6_slots_live() const
{
 return u6_cache_classic() && U6ObjListBridge::get()->active();
}

/* [U6 orig] plan 109 §513 C2a: 1DA30.c 16-58 - the root's roster slot (8 when it is not in the roster: E6F9[8] = ds:E701);
 * its readied direct records in chain order fill E6E4 by U6ObjList::rebuild_slots' rules: a two-handed one (class 8) takes
 * slot 2, marks slot 5 with 1 and sets E6F9[slot] (E70D == 0) or E70B; class 2 over a taken slot 2 goes to 5, class 5
 * over a taken slot 5 to 2, a ring (9) to 3 or 6. 0x1E272 clears the slots first for an actor root only (clear). A
 * not-readiable class (0xFFFF) writes E6E4[-1] = ds:E6E2, the actor free count (C2a-3b) */
void ViewManager::u6_cache_fill(Actor *a, Obj *c, bool clear)
{
 const bool cleared = clear && a && !c, was = u6_slot_ok;
 u6_slot_ok = false; // (PB-4b-4b-2: known again only when the fill below runs whole - from a clear, or over known slots)
 if(!u6_slots_live())
   return;
 U6ObjListBridge *b = U6ObjListBridge::get();
 if(cleared)
   for(int k = 0; k < 8; k++) u6_slot[k] = 0;
 int roster = 8;
 if(a && !c)
   {
    const uint8 *ro = party->u6_raw_roster();
    for(int k = 0; k < 8; k++) if(ro[k] == a->get_actor_num()) { roster = k; break; }
   }
 // the model's chain order (= nuvie's container lists since plan 109 §513 R2b-2c-5 S1a; the model also holds records nuvie lacks)
 int root = c ? b->obj_record(c) : (a ? (int)a->get_actor_num() : -1);
 std::vector<std::pair<int, int> > kids;
 if(!b->slot_fill_children(root, kids))
   return;
 u6_slot_ok = cleared || was; // (the loop below writes every slot it finds; without the clear the others stay as they were)
 for(size_t i = 0; i < kids.size(); i++)
   {
    int rec = kids[i].first, word = kids[i].second;
    int s = U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(word & 0x3FF) + (word >> 10));
    if(s == 8)
      {
       s = 2;
       u6_slot[5] = 1;
       if(u6_e70d == 0) u6_e6f9[roster] = 1;
       else u6_e70b = 1;
      }
    else if(s == 2 && u6_slot[2] != 0) s = 5;
    else if(s == 5 && u6_slot[5] != 0) s = 2;
    else if(s == 9) s = u6_slot[3] == 0 ? 3 : 6;
    if(s >= 0 && s < 8)
      u6_slot[s] = rec;
    else if(s == 0xFFFF)
      b->e6e2_write(rec); // [U6 orig] plan 109 §513 C2a-3b: E6E4[0xFFFF] = E6E4[-1] = ds:E6E2 (e.g. a monster's readied charge 0x150)
   }
}

/* [U6 orig] plan 109 §513 W6-1b-2b-2b: Ready / Unready's class-8 byte ds:E6F9 + 04B3 (1E69B.c 41, 1E988.c 25) for 04B3 = N past
 * the roster: 0..8 the slots; 9..0xF ds:E702..E708 (read by 0x16343 / 0x1DC98 / 0x1DE69 through 04B3); 0x10 / 0x11 E709's low /
 * high byte; 0x12 / 0x13 E70B's; 0x14 / 0x15 E70D's; 0x16..0x2D E70F's cells (0x1E272 clears them before any reader); past them
 * ds:E727..: C3a models E727 (N 0x2E), E7A1 (0xA8 / 0xA9, the conversation's script base) and E7A3..E7A6 (0xAA..0xAD), C3a-2
 * the string variables $0..$9 ds:E7AD..EB94 (0xB4..0x49B), C3b the Seance flag ds:EBB4 (0x4BB), C3b-2 ds:E79D / E79F (0xA4..0xA7),
 * C3c the input line ds:E732..E763 (0x39..0x6A) and ds:E79C (0xA3), EBB2 E5 the spell result ds:EBB2 (0x4B9, the Lua global)
 * - the bytes whose value is known; the rest are the conversations' live
 * values (named stops). Modelled states keep E70B's / E70D's high byte 0
 * (E70B a flag, E70D an actor number): a 1 written
 * there is not modelled */
/* [U6 orig] plan 109 §513 2b C3c: ds:E732..E763 - 0x1737A(0x32, E732) writes the typed keys and a NUL after them (0x173C0; a
 * 50-key line puts it at ds:E764, outside the model); a key read writes the key and a NUL (0x20EC5 / 0x20F43 / 0x20FED). The bytes
 * past the NUL stay. */
bool ViewManager::u6_e732_str(std::string &out) const
{
 const void *z = memchr(u6_e732, 0, sizeof(u6_e732));
 if(!z) return false;
 out.assign((const char *)u6_e732, (const uint8 *)z - u6_e732);
 return true;
}

void ViewManager::u6_e732_line(const std::string &s)
{
 const size_t n = s.length() < sizeof(u6_e732) ? s.length() : sizeof(u6_e732);
 memcpy(u6_e732, s.data(), n);
 if(n < sizeof(u6_e732)) u6_e732[n] = 0; // (n == 50: the NUL is ds:E764's - not modelled)
}

/* [U6 orig] plan 109 §513 2b C3c: 0x1737A edits E732 in place - each key stored at its position (0x17411), Backspace only moves
 * back (0x173EF), Enter writes the NUL at the position (0x173C0; 50: ds:E764, not modelled), ESC zeroes only the first byte
 * (0x173CE). img / set: the keys stored at each position during the read (MsgScroll's edit image). */
void ViewManager::u6_e732_edit(const uint8 *img, const bool *set, size_t len, bool escaped)
{
 for(size_t p = 0; p < sizeof(u6_e732); p++)
   if(set[p]) u6_e732[p] = img[p];
 if(escaped) u6_e732[0] = 0;
 else if(len < sizeof(u6_e732)) u6_e732[len] = 0;
}

void ViewManager::u6_e732_key(uint8 k)
{
 u6_e732[0] = k;
 u6_e732[1] = 0;
}

/* [U6 orig] plan 109 §513 2b D1: N 0x4F0 / 0x4F1 EBE9, 0x4FC / 0x4FD EBF5, 0x4FE / 0x4FF EBF7 (low / high byte; python: E6F9 + N) - the
 * Lua word globals (Script::u6_n_word_byte; EBF7's none is -1) */
static bool u6_n_word(int n, const char **name, bool *hi, int *nil_word)
{
 if(n == 0x4F0 || n == 0x4F1) { *name = "wt_rear_max_party"; *hi = n == 0x4F1; *nil_word = 0; return true; }
 if(n == 0x4FC || n == 0x4FD) { *name = "wt_rear_min_party"; *hi = n == 0x4FD; *nil_word = 0; return true; }
 if(n == 0x4FE || n == 0x4FF) { *name = "wt_front_target_actor"; *hi = n == 0x4FF; *nil_word = 0xFFFF; return true; }
 return false;
}

int ViewManager::u6_n_word_read(int n) const
{
 if(n >= 0x515 && n <= 0x524) // plan 109 §513 2b D2a: ds:EC0E[(n - 0x515) / 2], low byte at an even offset from EC0E
   return Game::get_game()->get_player()->u6_ec0e_byte((n - 0x515) / 2, ((n - 0x515) & 1) != 0, -1);
 if(n >= 0x5A9 && n <= 0x5BA) // plan 109 §513 E1: the ambient-sound list ECA2[4] / ECAA / ECAC[4]
   return U6ObjListBridge::get()->ambient_list_byte(n - 0x5A9, -1);
 const char *name; bool hi; int nil_word;
 if(!u6_n_word(n, &name, &hi, &nil_word)) return -1;
 return Game::get_game()->get_script()->u6_n_word_byte(name, hi, -1, nil_word);
}

int ViewManager::u6_ebb2_byte() const
{
 return Game::get_game()->get_script()->u6_spell_result();
}

bool ViewManager::u6_e6f9_n_modelled(int n, uint8 v) const
{
 if(n == 0x2E || (n >= 0x39 && n <= 0x6A) || (n >= 0xA3 && n <= 0xAD) || (n >= 0xB4 && n <= 0x49B) || n == 0x4BB || n == 0x4B9 || (n >= 0x4F0 && n <= 0x4FF && u6_n_word_read(n) >= 0) || (n >= 0x515 && n <= 0x524) || (n >= 0x5A9 && n <= 0x5BA)
    || n == 0x5A7 || n == 0x5A8 || n == 0x5BB || n == 0x5BC || n == 0x5BF || n == 0x5C0 || (n >= 0x5C3 && n <= 0x5CA)
    || (n >= 0x5CF && n <= 0x650) || (n >= 0x657 && n <= 0x700)
    || ((n == 0x5CC || n == 0x653 || n == 0x654) && v == 0)) // plan 109 §513 R2a: ECC5 / ED4C already 0 (fixed after startup); R1 driver / runtime words (ECB6 / ECBA / ECC4 / ECC6 / ED4A.. / heap refused); E1 ambient list; 2b D2a EC0E; C3a: E727, E7A1, E7A3..E7A6; C3a-2 $0..$9; C3b EBB4; C3b-2 E79D / E79F; E5 EBB2
   return true;                                // (other N >= 0x2E: the conversations' live values are not modelled - named stops)
 if(n < 0 || n >= 0x2E) return false;
 if(n == 0x13 || n == 0x15) return v == 0;
 return true;
}

int ViewManager::u6_e6f9_n_e709(int n, uint8 v) const
{
 const int e709 = Game::get_game()->get_event()->u6_inv_root;
 if(n == 0x10) return (e709 & 0xFF00) | v;
 if(n == 0x11) return (e709 & 0x00FF) | (v << 8);
 return e709;
}

void ViewManager::u6_e6f9_n_write(int n, uint8 v)
{
 if(n < 0) return;
 if(n <= 8) u6_e6f9[n] = v;
 else if(n < 0x10) u6_e6f9_hi[n - 9] = v;
 else if(n == 0x10 || n == 0x11) Game::get_game()->get_event()->u6_inv_root = u6_e6f9_n_e709(n, v);
 else if(n == 0x12) u6_e70b = v;
 else if(n == 0x14) u6_e70d = (u6_e70d & 0xFF00) | v;
 else if(n == 0x15 && v == 0) u6_e70d &= 0xFF;
 else if(n >= 0x16 && n <= 0x2D) // plan 109 §513 2b: E70F's cell (n - 0x16) >> 1, its low / high byte (0x1E272 clears them next)
   {
    uint16 &cell = u6_e70f[(n - 0x16) >> 1];
    cell = ((n - 0x16) & 1) ? (uint16)((cell & 0x00FF) | (v << 8)) : (uint16)((cell & 0xFF00) | v);
   }
 else if(n == 0x2E) u6_e727 = v;   // plan 109 §513 2b C3a: ds:E727, no dedicated reader or writer
 else if(n == 0xA8) u6_e7a1 = (uint16)((u6_e7a1 & 0xFF00) | v);          // [U6 orig] ds:E7A1's low byte: every later conversation's
 else if(n == 0xA9) u6_e7a1 = (uint16)((u6_e7a1 & 0x00FF) | (v << 8));   // jump / data location moves back by E7A1 (ConverseInterpret::u6_loc)
 else if(n >= 0xAA && n <= 0xAD) u6_e7a3[n - 0xAA] = v;                 // ds:E7A3..E7A6, no reference
 else if(n >= 0xB4 && n <= 0x49B) u6_svar[n - 0xB4] = v;               // plan 109 §513 2b C3a-2: a byte of $0..$9 (ds:E7AD + n - 0xB4)
 else if(n == 0x4BB) u6_ebb4 = v;                                        // plan 109 §513 2b C3b: the Seance flag (every later talk's opening)
 else if(n == 0x4B9) Game::get_game()->get_script()->u6_set_spell_result(v); // plan 109 §513 2b EBB2 E5: ds:EBB2, the spell result
 else if(n >= 0x4F0 && n <= 0x4FF)                                       // plan 109 §513 2b D1: EBE9 / EBF5 / EBF7's byte
   { const char *name; bool hi; int nw; if(u6_n_word(n, &name, &hi, &nw)) Game::get_game()->get_script()->u6_n_word_byte(name, hi, v, nw); }
 else if(n >= 0x515 && n <= 0x524)                                       // plan 109 §513 2b D2a: EC0E's byte
   Game::get_game()->get_player()->u6_ec0e_byte((n - 0x515) / 2, ((n - 0x515) & 1) != 0, v);
 else if(n >= 0x5A9 && n <= 0x5BA)                                       // plan 109 §513 E1: a byte of the ambient-sound list
   U6ObjListBridge::get()->ambient_list_byte(n - 0x5A9, v);
 else if(n >= 0x5A7 && n <= 0x700)                                       // plan 109 §513 R1: the driver / runtime words (gate)
   U6ObjListBridge::get()->ambient_past_byte(n, v);
 else if(n >= 0x39 && n <= 0x6A) u6_e732[n - 0x39] = v;                 // plan 109 §513 2b C3c: a byte of the input line E732..E763
 else if(n == 0xA3) u6_e79c = v;                                         // plan 109 §513 2b C3c: E79C (the next talk's pre-input 0xEF)
 else if(n == 0xA4) u6_e79d = (uint16)((u6_e79d & 0xFF00) | v);          // plan 109 §513 2b C3b-2: ds:E79D's low / high byte - the offset
 else if(n == 0xA5) u6_e79d = (uint16)((u6_e79d & 0x00FF) | (v << 8));   // a later "look" reruns from (until a talk with EBB4 0 rewrites it)
 else if(n == 0xA6) u6_e79f = (uint16)((u6_e79f & 0xFF00) | v);          // ds:E79F (no reader)
 else if(n == 0xA7) u6_e79f = (uint16)((u6_e79f & 0x00FF) | (v << 8));
 // (0x13 / 0x15 with 1, other N >= 0x2E: refused by the caller's gate)
}

void ViewManager::u6_cache_set_flag_member()
{
 if(game_type == NUVIE_GAME_U6 && u6_oob >= 0)
   { u6_e6f9_n_write(u6_oob, 1); return; } // plan 109 §513 W6-1b-2b-1 / 2b-2b: the byte ds:E6F9 + 04B3 with 04B3 past the roster
 if(inventory_view)
   {
    uint8 k = inventory_view->get_party_member_num();
    u6_e6f9[k < 8 ? k : 8] = 1;
   }
}

void ViewManager::u6_cache_clear_record(int rec, bool two_handed, int flag_slot, bool oob_byte, int oob_n)
{
 if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST cache clear record %d\n", rec); // (§513 F-fade-c2 order check)
 if(!u6_slots_live())
   {
    u6_slot_ok = false; // (PB-4b-4b-2: a clear the slots missed)
    return;
   }
 int k = -1;
 for(int i = 0; i < 8 && k < 0; i++)
   if(u6_slot[i] == rec) k = i;   // [U6 orig] 0x1E644 (1E644.c): the first equal entry, else -1
 if(k >= 0)
   u6_slot[k] = 0;
 else
   U6ObjListBridge::get()->e6e2_write(0); // E6E4[-1] = 0: the actor free count
 if(two_handed)
   {
    if(oob_byte && game_type == NUVIE_GAME_U6 && oob_n >= 0)
      u6_e6f9_n_write(oob_n, 0);  // plan 109 §513 R2b-2c-2: Move's iVar11 kept before its pick (3151B.c 214), whatever 04B3 is now
    else if(oob_byte && game_type == NUVIE_GAME_U6 && u6_oob >= 0)
      u6_e6f9_n_write(u6_oob, 0); // plan 109 §513 W6-1b-2b-2b: Unready's byte ds:E6F9 + 04B3 with 04B3 past the roster (gated by
                                  // Event::u6_oob_gate; C3a: Move / Drop too, gated at their call)
    else
    u6_e6f9[(flag_slot >= 0 && flag_slot < 8) ? flag_slot : 8] = 0;
    u6_slot[5] = 0; // E6EE = 0
   }
}

// plan 113s: the byte ds:E6F9 + n (u6_two_hand_flag's list), -1: not modelled
int ViewManager::u6_e6f9_n_read(int n) const
{
 if(n < 0) return -1;
 if(n <= 8) return u6_e6f9[n];
 if(n < 0x10) return u6_e6f9_hi[n - 9];
 const int e709 = Game::get_game()->get_event()->u6_inv_root;
 if(n == 0x10 || n == 0x11) return (e709 >> (8 * (n - 0x10))) & 0xFF;
 if(n == 0x12) return u6_e70b;
 if(n == 0x13) return 0;
 if(n == 0x14 || n == 0x15) return (u6_e70d >> (8 * (n - 0x14))) & 0xFF;
 if(n <= 0x2D) return u6_e70f_ok ? (u6_e70f[(n - 0x16) >> 1] >> (((n - 0x16) & 1) ? 8 : 0)) & 0xFF : -1;
 if(n == 0x2E) return u6_e727;
 if(n >= 0x39 && n <= 0x6A) return u6_e732[n - 0x39];
 if(n == 0xA3) return u6_e79c;
 if(n == 0xA4 || n == 0xA5) return (u6_e79d >> (8 * (n - 0xA4))) & 0xFF;
 if(n == 0xA6 || n == 0xA7) return (u6_e79f >> (8 * (n - 0xA6))) & 0xFF;
 if(n == 0xA8 || n == 0xA9) return (u6_e7a1 >> (8 * (n - 0xA8))) & 0xFF;
 if(n >= 0xAA && n <= 0xAD) return u6_e7a3[n - 0xAA];
 if(n >= 0xB4 && n <= 0x49B) return u6_svar[n - 0xB4];
 if(n == 0x4B9) return u6_ebb2_byte() & 0xFF;
 if(n == 0x4BB) return u6_ebb4;
 return u6_n_word_read(n);
}

bool ViewManager::u6_two_hand_flag() const
{
 if(u6_e70d != 0)
   return u6_e70b != 0;
 if(u6_oob >= 0 && game_type == NUVIE_GAME_U6)
   {
    // [U6 orig] plan 109 §513 W6-1b-2b-1: E6F9[04B3] (16125.c 85, 1DB44 case 5) is the byte ds:E6F9 + N - the slots 0..8, then
    // (0x1E2B5 zeroed it) 9..15, the E709 / E70B / E70D words, 0x16..0x2D E70F's cells; past them ds:E727.. - C3a models E727
    // (0x2E), E7A1 (0xA8 / 0xA9), E7A3..E7A6 (0xAA..0xAD), C3a-2 $0..$9 (0xB4..0x49B), C3b EBB4 (0x4BB), C3b-2 E79D / E79F
    // (0xA4..0xA7), C3c E732 (0x39..0x6A) / E79C (0xA3) and E5 EBB2 (0x4B9), the rest is not modelled (traced, 0)
    const int n = u6_oob;
    if(n <= 8) return u6_e6f9[n] != 0;
    if(n < 0x10) return u6_e6f9_hi[n - 9] != 0; // plan 109 §513 W6-1b-2b-2b: ds:E702..E708
    const int e709 = Game::get_game()->get_event()->u6_inv_root;
    if(n == 0x10) return (e709 & 0xFF) != 0;
    if(n == 0x11) return ((e709 >> 8) & 0xFF) != 0;
    if(n == 0x12) return u6_e70b != 0;
    if(n == 0x13) return false;
    if(n == 0x14 || n == 0x15) return false; // (E70D 0 here)
    if(n <= 0x2D) // plan 109 §513 2b: E70F's cells - the grid 0x1DF45 drew last (0x1E272 cleared them before its own doll)
      return ((u6_e70f[(n - 0x16) >> 1] >> (((n - 0x16) & 1) ? 8 : 0)) & 0xFF) != 0;
    if(n == 0x2E) return u6_e727 != 0;                                   // plan 109 §513 2b C3a: the bytes C3a models
    if(n == 0xA8) return (u6_e7a1 & 0xFF) != 0;
    if(n == 0xA9) return (u6_e7a1 >> 8) != 0;
    if(n >= 0xAA && n <= 0xAD) return u6_e7a3[n - 0xAA] != 0;
    if(n >= 0xB4 && n <= 0x49B) return u6_svar[n - 0xB4] != 0;          // plan 109 §513 2b C3a-2: $0..$9's bytes
    if(n == 0x4BB) return u6_ebb4 != 0;                                  // plan 109 §513 2b C3b: EBB4
    if(n == 0x4B9) return u6_ebb2_byte() != 0;                         // plan 109 §513 2b EBB2 E5: EBB2
    if(u6_n_word_read(n) >= 0) return u6_n_word_read(n) != 0;           // plan 109 §513 2b D1: EBE9 / EBF5 / EBF7
    if(n >= 0x39 && n <= 0x6A) return u6_e732[n - 0x39] != 0;           // plan 109 §513 2b C3c: E732 / E79C
    if(n == 0xA3) return u6_e79c != 0;
    if(n == 0xA4) return (u6_e79d & 0xFF) != 0;                          // plan 109 §513 2b C3b-2: E79D / E79F
    if(n == 0xA5) return (u6_e79d >> 8) != 0;
    if(n == 0xA6) return (u6_e79f & 0xFF) != 0;
    if(n == 0xA7) return (u6_e79f >> 8) != 0;
    if(getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB flag byte ds:%04X not modelled (0 taken)\n", (unsigned)((0xE6F9 + n) & 0xFFFF)); // (test only)
    return false;
   }
 uint8 k = inventory_view ? inventory_view->get_party_member_num() : 8;
 return u6_e6f9[k < 8 ? k : 8] != 0;
}

/* [U6 orig] plan 109 §513 2b: 0x1E272 (1E272.c) clears the 12 cells E70F..E726 (0x1E27E) before its 0x1DA30 / 0x1DF45 - the
 * doll 0x1DB44 that 0x1DF45 draws first (0x1DFB3) reads E6F9 + 04B3 = a cell byte as 0 for 04B3 = N 0x16..0x2D */
void ViewManager::u6_e70f_clear()
{
 for(int k = 0; k < 12; k++)
   u6_e70f[k] = 0;
 u6_e70f_ok = false; // (PB-4b-4b-2: nuvie's capture - the original 0x1DF45's grid loop - comes later or not at all)
}

int ViewManager::u6_cache_cell(int k) const
{
 if(!u6_e70f_ok || k < 0 || k >= 12 || !U6ObjListBridge::get()->active())
   return -1;
 InventoryWidget *w = inventory_view ? inventory_view->get_inventory_widget() : NULL;
 if(!w || u6_e70f_root != Game::get_game()->get_event()->u6_inv_root || u6_e70f_skip != (int)w->u6_row_offset() * 4)
   return -1; // (E709 / 07CE moved since the capture without a new one: the cells nuvie has are not the shown grid's)
 return u6_e70f[k];
}

/* [U6 orig] plan 109 §513 2b: 0x1DF45's grid after its doll (capstone 0x1DFB6-0x1E138): di = 0x19D00(E709); the skip loop
 * 0x1DFE3-0x1E00E counts the listed records ((A0AB[di] & 0x18) == 0x10 or 8) up to 07CE with 0x19D59 - no di < 0 test there;
 * the grid loop 0x1E0A9-0x1E0FD writes each listed record to E70F[si++] until di < 0 or si == 12; 0x1E101-0x1E138 zero the
 * rest. Walked on the model (first_child / next_child = 0x19D00 / 0x19D59), not nuvie's list (before plan 109 §513 R2b-2c-5 S1a
 * a loaded container's children were reversed there; the model also holds records nuvie lacks). 0x1DF45 skips everything on the party list (04C0 0x91 && EBB5 == 0): the cells stay */
void ViewManager::u6_e70f_capture()
{
 if(inventory_view && inventory_view->get_inventory_widget())
   inventory_view->get_inventory_widget()->u6_drop_drawn(); // plan 114c: 0x1DF45 draws the list as it is now
 U6ObjListBridge::ds_ran |= U6ObjListBridge::RAN_GRID; // plan 114a
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style())
   return;
 if((u6_e70f_view ? u6_e70f_view : u6_logical_view()) == (View *)party_view && !(inventory_view && inventory_view->is_picking_pocket()))
   return; // (the talk 0xBE: 04C0's view kept - u6_e70f_view)
 U6ObjListBridge *b = U6ObjListBridge::get();
 const int root = Game::get_game()->get_event()->u6_inv_root;
 InventoryWidget *w = inventory_view ? inventory_view->get_inventory_widget() : NULL;
 if(!b || !b->active() || root < 0 || root >= U6ObjList::N || !w)
   {
    if(getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6E70F capture stop: root %d shadow %d (cells kept)\n", root, b && b->active() ? 1 : 0); // (test only)
    u6_e70f_ok = false; // (PB-4b-4b-2: the cells are not this root's)
    return;
   }
 U6ObjList::Mem &m = b->model();
 const int skip = (int)w->u6_row_offset() * 4; // ds:07CE (after the correction)
 int di = m.first_child(root), si = 0;
 while(skip > si)
   {
    if(di < 0)
      {
       // the walk ended inside the skip: the original reads A0AA and calls 0x19D59 past the end (not modelled) - its grid
       // loop then exits at di < 0 and zeroes the cells
       if(getenv("U6_SCROLL_TRACE"))
         fprintf(stderr, "U6E70F capture stop: the list ended inside 07CE %d after %d (0x19D59 past the end not modelled, cells 0)\n", skip, si); // (test only)
       u6_e70f_clear();
       u6_e70f_ok = false; // (PB-4b-4b-2: the original's cells past 0x19D59 unknown)
       return;
      }
    const int st = m.flags[di] & 0x18;
    if(st == 0x10 || st == 8)
      si++;
    di = m.next_child(root, di);
   }
 for(si = 0; di >= 0 && si < 12; di = m.next_child(root, di))
   {
    const int st = m.flags[di] & 0x18;
    if(st == 0x10 || st == 8)
      u6_e70f[si++] = (uint16)di;
   }
 for(; si < 12; si++)
   u6_e70f[si] = 0;
 u6_e70f_ok = true; u6_e70f_root = root; u6_e70f_skip = skip;
 if(getenv("U6_SCROLL_TRACE"))
   fprintf(stderr, "U6E70F capture root %d 07CE %d cells %d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", root, skip, u6_e70f[0], u6_e70f[1], u6_e70f[2],
           u6_e70f[3], u6_e70f[4], u6_e70f[5], u6_e70f[6], u6_e70f[7], u6_e70f[8], u6_e70f[9], u6_e70f[10], u6_e70f[11]); // (test only)
}

/* [U6 orig] plan 109 §513 2b: a 0x1E272 nuvie draws nothing for (the cache-only sites): 0x1E27E clears the cells, then its
 * 0x1DF45 - unless it skips on the party list - corrects 07CE once (0x1DFC3, with the E6F6 its 0x1DA30 just counted) before
 * the grid loop writes them */
void ViewManager::u6_e70f_1e272()
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style())
   return;
 u6_e70f_clear();
 if((u6_e70f_view ? u6_e70f_view : u6_logical_view()) == (View *)party_view && !(inventory_view && inventory_view->is_picking_pocket()))
   return; // (the talk 0xBE: 04C0's view kept - u6_e70f_view)
 if(inventory_view && inventory_view->get_inventory_widget())
   inventory_view->get_inventory_widget()->u6_1df45_correct();
 u6_e70f_capture();
}

/* [U6 orig] plan 109 §513 2b: Drop / Ready / Unready's 0x1E272 runs 0x1DF45 over whatever panel 04C0 shows (party skip
 * aside); u6_status_number(true) corrects 07CE only on the inventory - elsewhere the correction and the cells here */
void ViewManager::u6_e70f_after_status()
{
 if(current_view == (View *)inventory_view)
   u6_e70f_capture();
 else
   u6_e70f_1e272();
}

void ViewManager::u6_doll_snapshot(DollWidget *dw, bool flag)
{
 if(!dw)
   return;
 if(!u6_slots_live())
   { dw->u6_snap_reset(); return; }
 U6ObjListBridge *b = U6ObjListBridge::get();
 int rec[8]; uint16 word[8];
 for(int k = 0; k < 8; k++) { rec[k] = u6_slot[k]; word[k] = rec[k] ? (uint16)b->record_word(rec[k]) : 0; }
 dw->u6_snap_set(rec, word, flag);
}

/* [U6 orig] plan 109 §513 C2b-2: 0x15747 (04C0 0x92) -> 0x1E55E (1E55E.c 15-36): the doll slot under the pointer gives
 * B6B3 = E6E4[slot], 0 / 1 -> -1 - the cache, not the actor's objects; the keyboard Enter / the mouse act on that record */
static const int orig_slot[8] = {0, 1, 4, 2, 5, 3, 6, 7}; // nuvie's location -> 0x1E55E's slot

int ViewManager::u6_doll_cut(uint8 location)
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style() || !u6_slots_live() || location >= 8)
   return -1;
 int rec = u6_slot[orig_slot[location]];
 return U6ObjListBridge::get()->record_cut(rec) ? rec : -1;
}

Obj *ViewManager::u6_doll_pick(Actor *a, uint8 location)
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style() || !u6_slots_live() || location >= 8)
   return a ? a->inventory_get_readied_object(location) : NULL;
 int rec = u6_slot[orig_slot[location]];
 if(rec == 0 || rec == 1)
   return NULL;
 if(U6ObjListBridge::get()->record_cut(rec)) // plan 112j: a number without an object - Event::u6_doll_cut_pick
   return NULL;
 return U6ObjListBridge::get()->record_obj(rec);
}

void ViewManager::selftest_set_two_hand_flag(uint8 v)
{
 uint8 k = inventory_view ? inventory_view->get_party_member_num() : 8;
 u6_e6f9[k < 8 ? k : 8] = v;
}

bool ViewManager::u6_look_fill(Actor *actor)
{
 u6_e70b = 0;
 u6_look_flag = false;
 int slot = -1;
 bool wrote = false;
 if(actor->is_in_party())
   {
    const uint8 *ro = party->u6_raw_roster();
    for(int k = 0; k < 16 && slot < 0; k++) if(ro[k] == actor->get_actor_num()) slot = k;
    View *v = u6_logical_view(); // (W6-1b-1b-ii: 04B3 lives in 04C0's view)
    if(slot >= 0 && slot < 8 && v)
      {
       // 04B3 = local_12 directly (only the next 0x13A67 puts the solo slot there: 13A67.c 9-11)
       v->u6_set_solo_clamp_off(true);
       v->set_party_member((uint8)slot);
       v->u6_set_solo_clamp_off(false);
       wrote = true;
      }
   }
 u6_slot_ok = false; // (PB-4b-4b-2)
 if(!u6_slots_live())
   return wrote;
 for(int k = 0; k < 8; k++) u6_slot[k] = 0;
 U6ObjListBridge *b = U6ObjListBridge::get();
 std::vector<std::pair<int, int> > kids;
 if(!b->slot_fill_children(actor->get_actor_num(), kids))
   return wrote;
 u6_slot_ok = true;
 for(size_t i = 0; i < kids.size(); i++)
   {
    int rec = kids[i].first, word = kids[i].second, t = word & 0x3FF;
    if(t == 0x151 || t == 0x150)
      continue;
    int s = U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(t) + (word >> 10));
    if(s == 8)
      {
       s = 2;
       u6_slot[5] = 1;
       if(!actor->is_in_party()) u6_e70b = 1;
       else u6_e6f9[(slot >= 0 && slot < 8) ? slot : 8] = 1;
      }
    else if(s == 2 && u6_slot[2] != 0) s = 5;
    else if(s == 5 && u6_slot[5] != 0) s = 2;
    else if(s == 9) s = u6_slot[3] == 0 ? 3 : 6;
    if(s >= 0 && s < 8)
      u6_slot[s] = rec;
    else if(s == 0xFFFF)
      b->e6e2_write(rec);
   }
 u6_look_flag = actor->is_in_party() ? (u6_e6f9[(slot >= 0 && slot < 8) ? slot : 8] != 0) : (u6_e70b != 0);
 return wrote;
}

/* [U6 orig] plan 109 §513 W6-1b-2b-1: 04B3 back inside the roster (or the state dropped) */
void ViewManager::u6_oob_clear(const char *why)
{
 if(u6_oob < 0)
   return;
 if(getenv("U6_SCROLL_TRACE"))
   fprintf(stderr, "U6OOB clear %d (%s)\n", u6_oob, why); // (test only)
 u6_oob = -1;
}

bool ViewManager::u6_oob_step(View *v)
{
 if(u6_oob <= 0 || !v)
   return false;
 const int n = u6_oob - 1;
 u6_set_033a();
 if(n < (int)party->get_party_size())
   return v->set_party_member((uint8)n); // (not carried: the out-of-roster word ends)
 u6_oob = (sint16)n;
 v->Redraw();
 return true;
}

/* [U6 orig] plan 109 §513 W6-1b-2b analysis 2 (capstone scans, objlist_layout.csv): the names ds:3236 (14 x 16), DEX ds:3316 and
 * INT ds:3433 (one byte per actor; DEX 0 made 1 at the load, 0x2AE9A - nuvie's dex too), the roster ds:3533 (16), roster[0x10]
 * ds:3543 (0x2D13D's attack-spell caster, never cleared - Player::u6_cast_caster), the worktype far pointer ds:3544 (offset
 * 0x0008, segment 0x54A9 in the reference environment; overwritten by an F4e save: unknown), the record words ds:3548
 * (0xC00 records, the bridge's model); W6-1b-2b-2a: the mouse struct ds:3416..341D and its found byte 342E. Everything else
 * (ds:341E..342D, 342F.., the other variables) is not modelled: false */
/* [U6 orig] plan 109 §513 W6-1b-2b-2a: FUN_3af3_009f's values - x = CX >> 1 (0..319 in mode 13h), y = DX (0..199); nuvie's
 * screen coordinates less the game offset, clamped into that range */
void ViewManager::u6_mouse_begin()
{
 if(u6_mouse_seen)
   return;
 sint32 mx = 0, my = 0; Uint32 st = SDL_GetMouseState(NULL, NULL);
 Game::get_game()->get_screen()->get_mouse_location(&mx, &my);
 u6_mouse_note((uint8)(((st & SDL_BUTTON_LMASK) ? 1 : 0) | ((st & SDL_BUTTON_RMASK) ? 2 : 0)), mx, my);
}

void ViewManager::u6_mouse_note(uint8 btn, sint32 sx, sint32 sy)
{
 Game *g = Game::get_game();
 sint32 x = sx - (sint32)g->get_game_x_offset(), y = sy - (sint32)g->get_game_y_offset();
 u6_mouse_x = (sint16)(x < 0 ? 0 : x > 319 ? 319 : x);
 u6_mouse_y = (sint16)(y < 0 ? 0 : y > 199 ? 199 : y);
 u6_mouse_btn = btn & 3;
 u6_mouse_seen = true;
}

bool ViewManager::u6_ds_byte(uint16 off, uint8 &v) const
{
 ActorManager *am = Game::get_game()->get_actor_manager();
 if(off >= 0x3416 && off < 0x341E)
   {
    // [U6 orig] plan 109 §513 W6-1b-2b-2a: the mouse struct (3AF30.c / 3AFCF.c): 3416 left (0 / 1), 3417 right (0 / 2), 3418 x,
    // 341A y (words), 341C / 341D written by no code (capstone sweep: 0 references) - BSS 0
    if(!u6_mouse_seen)
      const_cast<ViewManager *>(this)->u6_mouse_begin(); // (no loop frame ran yet)
    switch(off - 0x3416)
      {
       case 0: v = u6_mouse_btn & 1; break;
       case 1: v = u6_mouse_btn & 2; break;
       case 2: v = (uint8)u6_mouse_x; break;
       case 3: v = (uint8)((uint16)u6_mouse_x >> 8); break;
       case 4: v = (uint8)u6_mouse_y; break;
       case 5: v = (uint8)((uint16)u6_mouse_y >> 8); break;
       default: v = 0; break;
      }
    return true;
   }
 if(off == 0x342E) { v = 1; return true; } // (+0x18: the mouse found - nuvie always has one; the original may not)
 if(off >= 0x3236 && off < 0x3316) { v = (uint8)party->u6_raw_names()[off - 0x3236]; return true; }
 if(off >= 0x3316 && off < 0x3416) { Actor *a = am ? am->get_actor((uint8)(off - 0x3316)) : NULL; if(!a) return false; v = a->get_dexterity(); return true; }
 if(off >= 0x3433 && off < 0x3533) { Actor *a = am ? am->get_actor((uint8)(off - 0x3433)) : NULL; if(!a) return false; v = a->get_intelligence(); return true; }
 if(off >= 0x3533 && off < 0x3543) { v = party->u6_raw_roster()[off - 0x3533]; return true; }
 if(off == 0x3543) { v = (uint8)Game::get_game()->get_player()->u6_cast_caster; return true; }
 U6ObjListBridge *b = U6ObjListBridge::get();
 if(off >= 0x3544 && off < 0x3548)
   {
    static const uint8 ptr[4] = { 0x08, 0x00, 0xA9, 0x54 };
    v = b && b->active() ? (uint8)b->ds_get(off) : ptr[off - 0x3544];   // (plan 112s: overwritten by a monster's strength or record -1)
    return true;
   }
 if(off >= 0x3548 && off < 0x4D48)
   {
    if(!b || !b->active()) return false;
    int w = b->record_word((off - 0x3548) >> 1);
    v = (uint8)(((off - 0x3548) & 1) ? (w >> 8) : w);
    return true;
   }
 return false;
}

bool ViewManager::u6_oob_panel(int n, Actor *&a, std::string &name, std::string &why) const
{
 a = NULL; name.clear(); why.clear();
 uint8 r;
 if(!u6_ds_byte((uint16)(0x3533 + n), r)) { why = "roster byte ds:3533 + N not modelled"; return false; }
 a = Game::get_game()->get_actor_manager()->get_actor(r);
 if(!a) { why = "no actor"; return false; }
 uint16 off = (uint16)(0x3236 + 0xE * n);
 for(int k = 0; k < 0x10000; k++, off++)
   {
    uint8 c;
    if(!u6_ds_byte(off, c)) { char b[64]; snprintf(b, sizeof(b), "name byte ds:%04X not modelled", off); why = b; return false; }
    if(c == 0) return true;
    name += (char)c;
   }
 why = "name without NUL";
 return false;
}

void ViewManager::u6_cache_fill_shown()
{
 if(inventory_view && inventory_view->get_inventory_widget())
   u6_cache_fill(inventory_view->get_inventory_widget()->get_actor(), (Obj *)inventory_view->get_inventory_widget()->get_container(), true);
}

void ViewManager::u6_cache_fill_member()
{
 if(party && inventory_view)
   u6_cache_fill(party->get_actor(inventory_view->get_party_member_num()), NULL, true);
}

void ViewManager::u6_cache_count_member()
{
 if(party && inventory_view)
   u6_cache_count(party->get_actor(inventory_view->get_party_member_num()));
}

void ViewManager::u6_cache_count_shown()
{
 if(inventory_view && inventory_view->get_inventory_widget())
   inventory_view->get_inventory_widget()->u6_cache_shown();
}

void ViewManager::u6_cache_count_selected()
{
 Player *p = Game::get_game()->get_player();
 if(p && p->get_actor())
   u6_cache_count(p->get_actor());
}

void ViewManager::u6_033a_if_shown(Actor *holder)
{
 // plan 109 §513 3e: roster[04B3] - the inventory view's member, not the widget's actor (E70D's while it is shown)
 if(game_type == NUVIE_GAME_U6 && holder && current_view != NULL && current_view == (View *)inventory_view
    && party && party->get_actor(inventory_view->get_party_member_num()) == holder)
   u6_set_033a();
}

/* [U6 orig] plan 122: 0x330AC (a potion's end) - 033A + 1 when ds:04C0 is the party list 0x91 or a member's stats 0x90 */
void ViewManager::u6_033a_if_status()
{
 View *const v = u6_logical_view();
 if(v != NULL && (v == (View *)party_view || v == (View *)actor_view))
   u6_set_033a();
}

/* [U6 orig] plan 109 §513 2b-1: 0x13A67 at the command loop's top (13C64.c:13-14): with ds:033A set the panel of ds:04C0
 * is drawn again - the inventory by 0x1E2B5 (1E2B5.c: 07CE = 0, E709 = roster[04B3] as E70D is 0 outside 0x2F969, then
 * 0x1E272 -> 0x1DF45 -> 0x1DB44: the doll trace goes), the party list 0x1D25C, the stats 0x1D4DA - and 033A = 0 */
void ViewManager::u6_panel_refresh()
{
 if(!u6_033a)
   return;
 // plan 113s S3c-1: 0x13A6E; ds:04C0 none of 0x90 / 0x91 / 0x92 / 0x9E: the jump at 0x13A88 is never taken
 View *const u6_v = u6_logical ? u6_logical : current_view;
 const bool u6_drawn = u6_v != NULL && (u6_v == (View *)inventory_view || u6_v == (View *)party_view || u6_v == (View *)actor_view
                                        || u6_v == (View *)portrait_view);
 U6ObjListBridge::CodeScope u6_code(U6ObjListBridge::get(), game_type == NUVIE_GAME_U6 ? U6RefCode::H_PANEL : 0, u6_drawn ? -1 : 0x0BCC9);
 struct U6Take { ~U6Take() { U6ObjListBridge::get()->panel_take(); } } u6_take; // plan 113q: the panel as drawn here (with the cursor's pixel)
 // [U6 orig] 0x13ADB: 0x16125(1) after the panel's draw - the cursor's pixel with 0492 2 (4b-3q3)
 struct U6Pixel { ~U6Pixel() { Event *e = Game::get_game()->get_event(); if(e->u6_focus2()) e->u6_panel_pixel(); } } u6_pixel;
 // plan 115a: the original ran this right after the 033A + 1 (u6_set_033a), not before this command
 struct U6Again { View *v; bool was; ~U6Again() { if(v && !was && v->needs_redraw()) U6DrvBlock::panel_again(); } } u6_again = { u6_v, u6_v && u6_v->needs_redraw() };
 // [U6 orig] plan 109 §513 W6-1b-2b-1: 0x13A67 (033A) 04B3 = 2CC3 >= 0 (13A67.c 9-12); plan 129: a member's removal lowers 2CC3 and leaves
 // 04B3 (Party::u6_refit_view) - put right here; no test against 8E50
 if(game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   {
    const sint8 solo = Game::get_game()->get_player()->u6_solo_member();
    View *lv = u6_logical ? u6_logical : current_view;
    if(solo >= 0 && solo < (sint8)party->get_party_size())
      {
       const bool other = u6_oob >= 0 || (lv && lv->get_party_member_num() != (uint8)solo);
       u6_oob_clear("solo at the refresh");
       if(lv && other) lv->set_party_member((uint8)solo);
      }
    else if(solo >= 0 && u6_oob != solo)
      {
       Actor *a; std::string name, why;
       if(u6_oob_panel(solo, a, name, why)) u6_oob = solo;
      }
   }
 if(u6_logical) // [U6 orig] plan 109 §513 W6-1b-1b-i: 0x13A67 draws 04C0's panel over the one 0x2F969 left
   set_current_view(u6_logical);
 u6_033a = 0;
 u6_window = 0xB6D0;
 u6_ptext.clear_cells(); // (C3-1b: the panel repainted whole)
 u6_spell_over_off(); // (W6-1a-2b-4c)
 if(current_view != NULL && current_view == (View *)actor_view)
   u6_ptext_seed_stats();  // (C3-1b stage 3b: 0x13A67 -> 0x1D4DA)
 else if(current_view != NULL && current_view == (View *)party_view)
   u6_ptext_seed_party();  // (0x13A67 -> 0x1D25C) // [U6 orig] plan 109 §513 C3-1b: 0x13A67's panel draws 0x1E2B5 / 0x1D4DA / 0x1D25C / 0x2F969 end with 0xB6D0
 if(game_type == NUVIE_GAME_U6)
   U6ObjListBridge::get()->panel_drawn(current_view != NULL && current_view == (View *)party_view); // plan 113n
 if(actor_view && current_view == (View *)actor_view)
   actor_view->u6_set_overdraw(false); // [U6 orig] plan 109 §513 C3-2: 0x13A67 -> 0x1D4DA redraws the stats panel
 if(actor_view && current_view == (View *)actor_view)
   actor_view->u6_oob_r184 = false; // (W6-1b-2b-1: 0x1D4DA draws no 0x184 past the roster)
 if(current_view != NULL && current_view == (View *)inventory_view && inventory_view->get_inventory_widget())
   {
    const bool latent0 = u6_ecc4_latent; // (R2b-2b3b-1b-1: the state before this refresh - u6_show_1e2b5_root may set it)
    u6_show_1e2b5_root(); // plan 109 §513 2c-1: E70D's actor when set
    inventory_view->get_inventory_widget()->set_container(NULL); // the page 0, the root's own list (ds:E709)
    if(latent0 && u6_e70d == 0 && !(u6_oob < 0 && inventory_view->u6_showing_member()) && getenv("U6_SCROLL_TRACE"))
      fprintf(stderr, "U6OOB latent inventory e70d %d oob %d member %d: not modelled (stop)\n", u6_e70d, u6_oob,
              inventory_view->u6_showing_member() ? 1 : 0); // (test only: roster[04B3] out of the roster - not modelled)
    if(latent0 && u6_e70d != 0)
      {
       // [U6 orig] plan 109 §513 R2b-2b3b-1e-a: the E70D route (1E2B5.c 16-40: E70D's actor, no name, no icons) - 0x1DF45 hangs at its
       // first glyph cell as Pickpocket's 0x1E2B5 (r2b2/b26 K1); none (K1's refresh at the cast: root 20): returns as usual
       bool stack = false;
       Actor *root = inventory_view->get_inventory_widget()->get_actor();
       const int k = InventoryWidget::u6_first_glyph_cell(root, &stack);
       if(k >= 0)
         {
          u6_refresh_hang(0, u6_e70d, k, stack, 8);
          return;
         }
      }
    if(latent0 && u6_e70d == 0 && u6_oob < 0 && inventory_view->u6_showing_member())
      {
       // [U6 orig] plan 109 §513 R2b-2b3b-1b-1: with ds:ECC4 lo = 0 left behind (R2b-2b3b-1a) 0x1E2B5 draws the page as usual until
       // 0x1DF45's first plot through entry 9 (45AA:3154: the RLE loop 317D..318F) - the first key letter / quantity digit on page 0
       // (r2b2/b8: F4 = Iolo, cell 3 gold 15; the frame = the name, the doll, the command icons, "E:" / "I:", cells 0..2)
       bool stack = false;
       Actor *root = inventory_view->get_inventory_widget()->get_actor();
       const int k = InventoryWidget::u6_first_glyph_cell(root, &stack);
       if(k >= 0)
         {
          u6_refresh_hang(0, root ? root->get_actor_num() : 0, k, stack, 1);
          return;
         }
      }
    u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 13A67 -> 0x1E2B5 -> 0x1E272 (the cells before 0x1DF45's doll)
    u6_status_number(false);
    u6_e70f_capture(); // (0x1DF45's grid)
    return;
   }
 u6_status_number(false);
}

/* [U6 orig] plan 109 §513 2b-3: the twelve direct 0x1DF45 calls (keys / chests 0x3224C / 0x3241E, torch 0x32661, gem
 * 0x3282F, moonstone 0x32AB5, beehive 0x32E63, keg 0x331E9, fishing 0x343D6, drink 0x344FF, wish 0x3452B, food
 * 0x355D3, rest 0x3A1DD): the grid and the doll drawn with the status number and the one-row correction - as a
 * command's 0x1E272. 0x1DF45 skips all on the party list (0x91 && EBB5 == 0); over the stats panel (0x90) the original
 * draws the grid anyway (not modelled, recorded) */
/* [U6 orig] plan 109 §513 2b-4b: Resurrect 0x22D2D-0x22D45 / Enchant 0x24827-0x24833 - 04C0 = 0x92 and 0x1E2B5 of the
 * selected member (2C54) before the pick, not at the next 0x13A67: the inventory on that member, the first page, its own
 * list, the doll drawn whole (the cursor trace gone) and the status number */
/* [U6 orig] plan 109 §513 2c-1: 0x1E2B5's E709 = E70D when it is set (1E2B5.c: no name / arrows then), else the member -
 * nuvie's inventory view shows that actor (InventoryView::u6_show_e70d) or goes back to its member */
void ViewManager::u6_set_e70d(Actor *a)
{
 if(game_type == NUVIE_GAME_U6)
   u6_e70d = a ? (int)a->get_actor_num() : 0;
}

Actor *ViewManager::u6_e70d_actor() const
{
 return u6_e70d && Game::get_game()->get_actor_manager() ? Game::get_game()->get_actor_manager()->get_actor((uint8)u6_e70d) : NULL;
}

/* [U6 orig] plan 109 §513 2c-1 stage 2: the panel's top icon with E709 < 0x100 (an actor - also E70D's) 0x171AF ->
 * 0x171B7: 04C0 = 0x91, 04B3 = 0, 033A = 1 (nuvie kept the member: recorded in 2b-2, now as the original) */
void ViewManager::u6_top_to_party()
{
 Event *event = Game::get_game()->get_event();
 // [U6 orig] 0x171AF -> 0x171B7 skips 0x17134's focus clear at an actor root.
 if(event->game_type_u6() && event->get_mode() == EQUIP_MODE && !event->cursor_mode
    && event->get_input()->select_from_inventory && current_view == inventory_view
    && u6_logical_view() == inventory_view && event->u6_inv_root >= 0 && event->u6_inv_root < 0x100)
   set_current_view(party_view);
 else
   set_party_mode();
 if(game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style() && party_view)
   party_view->set_party_member(0);
}

/* [U6 orig] plan 109 §513 W6-1b-1b-i / 2a': 0x13A67 inside the Look wait draws 04C0's panel over the Look panel - the panel's
 * state as u6_panel_refresh / set_current_view prepare it, the Look panel staying the shown widget (its lock / wait kept):
 * 0x1D25C the party list's text; 0x1D4DA the stats' text, no old overdraw; 0x1E2B5 E70D first, page 0, the root (E709) and
 * the doll's 0x1DB44 snapshot; then 033A = 0 */
void ViewManager::u6_over_prepare(View *v)
{
 if(!v)
   return;
 if(!v->u6_placed()) // (never shown yet: placed once, as AddWidget does)
   { gui->AddWidget((GUI_Widget *)v); gui->removeWidget((GUI_Widget *)v); }
 u6_033a = 0;
 u6_window = 0xB6D0;
 u6_ptext.clear_cells();
 U6ObjListBridge::get()->panel_drawn(v == (View *)party_view); // plan 113n
 if(v == (View *)party_view)
   u6_ptext_seed_party();
 else if(v == (View *)actor_view)
   { actor_view->u6_set_overdraw(false); u6_ptext_seed_stats(); }
 else if(v == (View *)inventory_view)
   {
    u6_show_1e2b5_root();
    if(inventory_view->get_inventory_widget())
      inventory_view->get_inventory_widget()->set_container(NULL);
    Game::get_game()->get_event()->u6_note_inventory_root(true);
    u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x1E2B5 -> 0x1E272, then 0x1DF45's doll and grid
    u6_doll_snapshot(inventory_view->get_doll_widget(), u6_two_hand_flag());
    u6_e70f_capture();
   }
}

bool ViewManager::u6_party_panel_shown()
{
 return party_view && u6_logical_view() == (View *)party_view && !u6_spell_over
        && (current_view == (View *)party_view
            || (portrait_view && current_view == (View *)portrait_view && portrait_view->u6_over_view == (View *)party_view && !portrait_view->u6_overdraw));
}

void ViewManager::u6_show_1e2b5_root()
{
 if(!inventory_view)
   return;
 u6_window = 0xB6D0; // [U6 orig] plan 109 §513 C3-1b: 0x1E2B5 0x1E44A
 if(game_type == NUVIE_GAME_U6 && u6_oob >= 0 && !Game::get_game()->is_new_style() && party && inventory_view->get_inventory_widget()
    && !(inventory_view->is_picking_pocket() && u6_e70d != 0) && !inventory_view->selftest_locked() && !Game::get_game()->get_event()->using_control_cheat())
   { // (plan 109 §513 PB-3: a pickpocket display left after the end - E70D 0 - is redrawn as 04B3's like any)
    // [U6 orig] plan 109 §513 W6-1b-2b-1: 0x1E2B5 with 04B3 = N past the roster (1E2B5.c 16-53): E70D 0 -> the name at
    // ds:3236 + 0xE N and E709 = ds:3533 + N, else E709 = E70D; then the byte ds:E6F9 + N = 0; then 0x1E272(E709) (the root
    // after that write) and 0x1D40C (the combat line of ds:3533 + N, read again)
    const int n = u6_oob;
    const int e70d0 = u6_e70d;
    Actor *a = NULL; std::string nm, why;
    int e709 = e70d0;
    bool ok = true;
    if(e70d0 == 0)
      {
       ok = u6_oob_panel(n, a, nm, why);
       if(ok) e709 = a->get_actor_num();
      }
    if(!ok)
      {
       // a named stop (plan v2 (3)): no effect - no E6F9 write, the panel left as it is
       if(getenv("U6_SCROLL_TRACE"))
         fprintf(stderr, "U6OOB inventory %d stop: %s\n", n, why.c_str()); // (test only)
       return;
      }
    else
      {
       if(e70d0 != 0 && n == 0x5CB)
         {
          if(U6DrvBlock::on()) { U6ObjListBridge::get()->drv_stop("the moved block pointer's low byte is cleared (not followed)"); return; } // plan 115a
          // [U6 orig] plan 109 §513 R2b-2b3a: the store 0x1E435 writes ECC4 lo := 0 - the driver's parameter block pointer
          // 45AA:0052 -> 45AA:0000 (its jump table); 0x1DF45 then draws as usual until the first plot through entry 9 (its rel16 now
          // the colours 48 / 31: 45AA:3154, an endless loop - r2b2/b3/ecc4q). Without such a plot on the page the refresh ends
          // as usual (r2b2/b2: the screen as the original's up to the input wait); the state left behind is R2b-2b3b's (traced below)
          bool stack = false;
          const int k = InventoryWidget::u6_first_glyph_cell(Game::get_game()->get_actor_manager()->get_actor((uint8)e70d0), &stack);
          if(k >= 0)
            {
             u6_refresh_hang(n, e70d0, k, stack);
             return;
            }
          // R2b-2b3b-1a: no such plot - the refresh ends as usual; from now on 148C6 / 17494 write the window colours into 45AA:000A /
          // 000B (entry 9's rel16) and the char draw keeps the pair left in 45AA:005C / 005D (B6BE's 0x48 / 0x31): low-HP / poisoned
          // digits come out in 0x48 (r2b2/b6: 25 pixels 0C -> 48 in the stats and party views). ECC4 is set only at start-up (0x3789A)
          u6_ecc4_latent = true;
         }
       if(e70d0 != 0 && (n == 0x5C1 || n == 0x5C2))
         {
          // [U6 orig] plan 109 §513 R2b-2b: the store 0x1E435 writes ECBA / ECBB := 0 - the far pointer ECB8:ECBA to the driver
          // (45AA -> 4500 / 00AA); the next call through it, 0x1DF45's 17494 flush of the buffered "I:" (0x148C6, IDA 0x1491E),
          // faults for good (r2b2/b1: the frame at the store stays). E70D 0 does not get here for these N (the name at
          // ds:82C4 / 82D2 not modelled: Event::u6_raw_view refuses)
          u6_refresh_hang(n, e70d0);
          return;
         }
       const char *w = "none";
       if(n <= 8) { u6_e6f9[n] = 0; w = "E6F9 slot"; }
       else if(n < 0x10) { u6_e6f9_hi[n - 9] = 0; w = "E702..E708 byte"; } // (2b-2b: read through 04B3 by 0x16343 / 0x1DC98 / 0x1DE69)
       else if(n == 0x10) { e709 &= 0xFF00; w = "E709 low"; }
       else if(n == 0x11) { e709 &= 0x00FF; w = "E709 high"; }
       else if(n == 0x12) { u6_e70b = 0; w = "E70B low"; }
       else if(n == 0x13) w = "E70B high (0)";
       else if(n == 0x14) { u6_e70d &= 0xFF00; w = "E70D low"; }
       else if(n == 0x15) { u6_e70d &= 0x00FF; w = "E70D high"; }
       else if(n <= 0x2D) { u6_e6f9_n_write(n, 0); w = "E70F cells (0x1E272 clears them)"; }
       else if(n == 0x5CB && e70d0 != 0) w = "ECC4 low (latent: text pair 0x48 / 0x31 frozen)"; // R2b-2b3b-1a (set above)
       else if(u6_e6f9_n_modelled(n, 0)) // plan 109 §513 2b C3a: E727 / E7A1 (the conversation's script base) / E7A3..E7A6 - modelled bytes
         {
          u6_e6f9_n_write(n, 0);
          w = n == 0x2E ? "E727" : n <= 0x6A ? "E732..E763 byte" : n == 0xA3 ? "E79C" : n == 0xA4 ? "E79D low" : n == 0xA5 ? "E79D high" : n == 0xA6 ? "E79F low" : n == 0xA7 ? "E79F high" : n == 0xA8 ? "E7A1 low" : n == 0xA9 ? "E7A1 high" : n <= 0xAD ? "E7A3..E7A6 byte" : n == 0x4BB ? "EBB4" : n == 0x4B9 ? "EBB2" : (n >= 0x4F0 && n <= 0x4FF) ? "EBE9 / EBF5 / EBF7 byte" : (n >= 0x515 && n <= 0x524) ? "EC0E byte" : (n >= 0x5A9 && n <= 0x5BA) ? "ECA2..ECB3 ambient list byte" : "$0..$9 byte";
         }
       else w = NULL;
       uint8 r;
       Actor *combat = u6_ds_byte((uint16)(0x3533 + n), r) ? Game::get_game()->get_actor_manager()->get_actor(r) : NULL;
       Actor *root = Game::get_game()->get_actor_manager()->get_actor((uint8)e709); // (actor numbers: e709 < 0x100)
       if(getenv("U6_SCROLL_TRACE"))
         {
          if(w) fprintf(stderr, "U6OOB inventory %d e70d %d write %s root %d combat %d\n", n, e70d0, w, e709, combat ? combat->get_actor_num() : -1); // (test only)
          else fprintf(stderr, "U6OOB inventory %d e70d %d write ds:%04X not modelled (stop) root %d combat %d\n", n, e70d0,
                       (unsigned)((0xE6F9 + n) & 0xFFFF), e709, combat ? combat->get_actor_num() : -1); // (test only)
         }
       u6_ptext.clear_cells();
       inventory_view->u6_show_oob(root, e70d0 == 0, nm, combat);
       Game::get_game()->get_event()->u6_inv_root = e709;
       u6_cache_count_shown();
       return;
      }
   }
 // [U6 orig] plan 109 §513 C2a-3c: IDA 0x1E431-0x1E435 - E6F9[04B3] = 0 before 0x1E272 (E70D or not)
 if(game_type == NUVIE_GAME_U6)
   { uint8 k = inventory_view->get_party_member_num(); u6_e6f9[k < 8 ? k : 8] = 0; }
 if(game_type == NUVIE_GAME_U6)
   u6_ptext_seed_full(); // plan 109 §513 C3-1b: the whole panel repainted, 0xB6BE's cursor after the combat mode
 Actor *e = u6_e70d_actor();
 if(e)
   inventory_view->u6_show_e70d(e);
 else if(inventory_view->u6_e70d_shown()
         || (game_type == NUVIE_GAME_U6 && !Game::get_game()->is_new_style() && inventory_view->is_picking_pocket())) // (plan 109 §513 PB-3: Pickpocket's display left after its end - E70D 0 here)
   { U6OobCarry carry(this); inventory_view->set_party_member(inventory_view->get_party_member_num()); } // (plan 109 §513 W6-1b-2b-1: a copy of 04B3 - the out-of-roster word kept)
 else if(game_type == NUVIE_GAME_U6 && party && inventory_view->get_inventory_widget() && !inventory_view->is_picking_pocket()
         && !inventory_view->selftest_locked() && inventory_view->u6_showing_member()
         && !Game::get_game()->get_event()->using_control_cheat()) // (nuvie's own outside-actor displays kept)
   {
    // [U6 orig] plan 109 §513 W6-1b-3a: E709 = roster[04B3] - a raw root (0x171E4) gives way to the member's own
    Actor *ma = party->get_actor(inventory_view->get_party_member_num());
    if(ma && inventory_view->get_inventory_widget()->get_actor() != ma)
      inventory_view->get_inventory_widget()->set_actor(ma);
   }
 u6_cache_count_shown(); // [U6 orig] plan 109 §513 C1a: 0x1E43F 0x1E272(E709) - 0x1E2B5 always counts the drawn root
}

/* [U6 orig] plan 109 §513 2c-2: the talk opcode 0xBE - E70D = E70B = 0; the argument 1: the selected member (2C54); else
 * the conversation's NPC: a party member's slot, or E70D = the NPC; then 0x1E2B5 at once */
void ViewManager::u6_talk_inventory(Actor *npc, int arg)
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style())
   return;
 u6_e70d = 0;
 u6_e70b = 0; // [U6 orig] plan 109 §513 PB-3: 0x20841 E70B = 0 too (the two-hand flag / Look read it)
 int slot = -1;
 if(arg == 1)
   slot = Game::get_game()->get_player()->u6_selected_slot();   // 04B3 = 2C54
 else if(npc)
   {
    if(party->contains_actor(npc))
      slot = party->get_member_num(npc);                        // 04B3 = its slot
    else
      u6_set_e70d(npc);                                         // E70D = the NPC (04B3 kept)
   }
 // [U6 orig] plan 109 §513 W6-1b-1b-ii: 0xBE writes 04B3 (or E70D) and calls 0x1E2B5 - 04C0 kept (IDA 0x20834-0x20886):
 // the inventory drawn, 04C0's view (in a talk the one before it) stays the logical one, with 04B3 as now
 View *keep = u6_logical_view();
 u6_e70f_view = keep; // (plan 109 §513 2b: 0x1DF45's party skip reads 04C0 = keep)
 u6_draw_1e2b5(slot);
 u6_e70f_view = NULL;
 if(keep && keep != (View *)inventory_view)
   {
    keep->u6_set_solo_clamp_off(true);
    { U6OobCarry carry(this); keep->set_party_member(inventory_view->get_party_member_num()); } // (04B3: the slot, or kept for E70D; W6-1b-2b-1 carry)
    keep->u6_set_solo_clamp_off(false);
    u6_set_logical(keep);
   }
}

/* [U6 orig] plan 109 §513 PB-3: Pickpocket's end (capstone 0x2454D-0x24568). Every exit after the target (the cancel, a bad record,
 * the 0x1E8B6 guard, the zero guard) clears the low bytes of E70D and E70B (0x2455E / 0x24563) - nothing keeps the victim after
 * the spell (2c-1's "kept" rested on a byte scan that missed C6 06). The zero guard only (the take and "Can't carry!"):
 * 04B3 = 2C54, 07CE = 0, 033A++ (0x2454D-0x2455A) - set on 04C0's (the logical) view so set_current_view carries it; the
 * next 0x1E2B5 (Cast's end 0x259E6) draws it. Otherwise 04B3 is kept and the pickpocket display left until that refresh
 * (u6_show_1e2b5_root turns it into the member) */
void ViewManager::u6_pickpocket_end(bool zero_guard)
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style() || !inventory_view)
   return;
 u6_e70d = 0; // (cleared first: nuvie draws the member at once, the original at 0x13A67 after these stores)
 u6_e70b = 0;
 if(zero_guard)
   {
    const sint8 slot = Game::get_game()->get_player()->u6_selected_slot();
    View *lv = u6_logical_view();
    if(slot < 0 || lv == NULL)
      {
       if(getenv("U6_SCROLL_TRACE"))
         fprintf(stderr, "U6OOB pickpocket end: 2C54 past the roster (aboard) - 04B3 kept, not modelled\n"); // (test only)
      }
    else
      {
       if(inventory_view->get_inventory_widget())
         inventory_view->get_inventory_widget()->u6_set_row(0); // 07CE = 0 (before the member's grid capture)
       lv->set_party_member((uint8)slot);
       if(lv != (View *)inventory_view && Game::get_game()->get_party()->get_actor((uint8)slot))
         inventory_view->set_party_member((uint8)slot); // (the hidden inventory: the same word)
      }
    if(slot < 0 && inventory_view->get_inventory_widget())
      inventory_view->get_inventory_widget()->u6_set_row(0); // 07CE = 0
    u6_set_033a();
   }
}

void ViewManager::u6_draw_1e2b5(int slot)
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style() || !inventory_view)
   return;
 // [U6 orig] plan 109 §513 2c-2 correction: 0x1E2B5 (retf 2) never reads its argument - it draws roster[04B3] (or E70D):
 // Resurrect / Enchant (slot -1) keep 04B3 (the panel's member; set_current_view carries it); the talk opcode sets 04B3
 // first (slot) - as 1E2B5 itself has no solo clamp (only 0x13A67), set_actor's unclamped member switch
 set_inventory_mode();
 if(slot >= 0 && party && party->get_actor((uint8)slot))
   inventory_view->set_actor(party->get_actor((uint8)slot), false);
 const bool latent0 = u6_ecc4_latent; // (R2b-2b3b-1b-3l: the state before this draw)
 u6_show_1e2b5_root(); // plan 109 §513 2c-1: E70D first
 if(getenv("U6_SCROLL_TRACE")) // plan 109 §513 RE1 (test only): this draw's site, before the latent check
   fprintf(stderr, "U6OOB 1e2b5 draw latent0 %d e70d %d oob %d member %d\n", latent0 ? 1 : 0, u6_e70d, u6_oob, inventory_view->get_party_member_num());
 if(inventory_view->get_inventory_widget())
   inventory_view->get_inventory_widget()->set_container(NULL);
 // [U6 orig] plan 109 §513 R2b-2b3b-1b-3l: in the latent state (ECC4 lo 0) this 0x1E2B5 (the talk's 0xBE, Resurrect / Enchant) draws
 // as 0x13A67's refresh until 0x1DF45's first glyph plot (r2b2/b22/P1: Iolo's 0xBE, cell 3) - not when 0x1DF45 skips (04C0 0x91,
 // EBB5 0: 1DF45.c 13; in a talk 04C0 is u6_e70f_view); the member route only (as R2b-2b3b-1b-1)
 if(latent0 && u6_e70d == 0 && u6_oob < 0 && inventory_view->u6_showing_member() && inventory_view->get_inventory_widget()
    && !((u6_e70f_view ? u6_e70f_view : u6_logical_view()) == (View *)party_view && !inventory_view->is_picking_pocket()))
   {
    bool stack = false;
    Actor *root = inventory_view->get_inventory_widget()->get_actor();
    const int k = InventoryWidget::u6_first_glyph_cell(root, &stack);
    if(k >= 0)
      {
       u6_refresh_hang(0, root ? root->get_actor_num() : 0, k, stack, 1);
       return;
      }
   }
 u6_e70f_clear(); // [U6 orig] plan 109 §513 2b: 0x1E2B5 -> 0x1E272 (the cells before 0x1DF45's doll)
 u6_status_number(false);
 u6_e70f_capture(); // (0x1DF45's grid)
}

void ViewManager::u6_redraw_1df45(const char *what)
{
 if(game_type == NUVIE_GAME_U6 && current_view != NULL && current_view == (View *)inventory_view)
   {
    if(u6_latent_1df45_hang(true, what))
      return; // [U6 orig] plan 109 §513 R2b-2b3b-1b-3i: a bare 0x1DF45 in the latent state hangs at the first glyph cell (the correction on the stale E6F6)
    u6_status_number(true);
    u6_e70f_capture(); // [U6 orig] plan 109 §513 2b: a bare 0x1DF45 - its doll read the old cells, its grid writes them
   }
}

/* [U6 orig] plan 109 §513 C3-1b: 0x1753A (1753A.c) for the window 0xB6BE - [8] 0x01 (word wrap) only: no centring (0x02), no
 * "more" (0x10), no scroll (0x20) - the bottom row is written over. The line buffer's index is the column; a full line
 * (057A == width 17) breaks at the last space at or before 057A, or after a '-' (1753A.c 49-58), the rest carried to the
 * next row; LF (and 0) ends the line, a negative value flushes it without a new line (057A = 057B = [4]). */
void ViewManager::U6PanelText::put(int c)
{
 if(c == 0) c = 10;
 const int w = 17, h = 12;
 if(len057a == w || c == 10 || c < 0)
   {
    int local8 = len057a;
    if(len057a == w && c >= 0)
      {
       buf[len057a < 40 ? len057a : 39] = (uint8)(c == 10 ? 0x20 : c);
       bgarg[len057a < 40 ? len057a : 39] = garg_mode; bcol[len057a < 40 ? len057a : 39] = fg;
       while(buf[local8] != ' ' && !(local8 > 0 && buf[local8 - 1] == '-') && start057b < local8)
         local8--;
       if(local8 == 0)
         local8 = len057a;
      }
    draw_buf(start057b, local8);
    if(start057b < local8)
      col = local8;
    if(len057a != w || c < 0)
      {
       if(c >= 0)
         {
          start057b = 0; len057a = 0;
          if(c != 10) { buf[0] = (uint8)c; bgarg[0] = garg_mode; bcol[0] = fg; len057a = 1; }
         }
      }
    else
      {
       int u = local8;
       if(buf[local8] == ' ') { u = local8 + 1; local8 = u; }
       for(; u <= len057a; u++) { buf[u - local8] = buf[u]; bgarg[u - local8] = bgarg[u]; bcol[u - local8] = bcol[u]; }
       start057b = 0;
       len057a = u - local8;
       if(c == 0x20) word057c = false;
      }
    if(c < 0)
      { len057a = col; start057b = len057a; }
    else
      {
       col = 0;
       if(row < h - 1) row++;
      }
    if(c != 0x20)
      word057c = true; // (1753A.c 144-146: after the whole chain - a flush / LF / wrap too)
    return;
   }
 if(!(c == 0x20 && !word057c) && len057a < 39)
   {
    buf[len057a] = (uint8)c; bgarg[len057a] = garg_mode; bcol[len057a] = fg;
    len057a++;
   }
 if(c != 0x20)
   word057c = true;
}

void ViewManager::u6_ptext_seed_full()
{
 // [U6 orig] 0x1E2B5 (1E2B5.c 18-52): the name, E: / I:, 0x1E272 -> 0x1DF45, then 0x1D40C prints the combat mode at row 0xB,
 // column (8 - L) / 2 + 10 (1D40C.c 21-23; the names ds:07CF..: COMMAND FRONT REAR FLANK BERSERK RETREAT ASSAULT)
 static const char *mode_name[7] = { "COMMAND", "FRONT", "REAR", "FLANK", "BERSERK", "RETREAT", "ASSAULT" };
 u6_ptext.clear_cells();
 Actor *a = inventory_view ? party->get_actor(inventory_view->get_party_member_num()) : NULL;
 int L = 7;
 if(a)
   {
    uint8 k = inventory_view->get_combat_mode_index(a);
    L = (int)strlen(mode_name[k < 7 ? k : 0]);
   }
 u6_ptext.cursor(0xB, (8 - L) / 2 + 10);
 const char *m = mode_name[(a && inventory_view->get_combat_mode_index(a) < 7) ? inventory_view->get_combat_mode_index(a) : 0];
 for(const char *p = m; *p; p++) u6_ptext.put((uint8)*p);
 u6_ptext.put(-1);         // the window restored (0x17494 flushes)
 u6_ptext.clear_cells();   // (those cells are the panel's own drawing)
}

void ViewManager::u6_ptext_seed_1df45()
{
 // [U6 orig] 0x1DF45 (1DF45.c 13-95) repaints its footprint; its last print is the I: number at (9, 0xB)
 static const int rect[13][4] = { {248,16,64,64}, {176,24,16,16}, {224,24,16,16}, {176,40,16,16}, {224,40,16,16},
   {176,56,16,16}, {224,56,16,16}, {200,16,16,16}, {200,64,16,16}, {240,32,8,8}, {240,72,8,8}, {192,80,48,8}, {264,80,48,8} };
 for(int k = 0; k < 13; k++)
   for(int y = rect[k][1]; y < rect[k][1] + rect[k][3]; y += 8)
     for(int x = rect[k][0]; x < rect[k][0] + rect[k][2]; x += 8)
       { int r = (y - 8) / 8, c = (x - 176) / 8; if(r >= 0 && r < 12 && c >= 0 && c < 18) u6_ptext.ch[r][c] = u6_ptext_under.ch[r][c] = 0; }
 InventoryWidget *w = inventory_view ? inventory_view->get_inventory_widget() : NULL;
 char e[16], i[16];
 uint8 keep[12][18]; bool keepg[12][18]; uint16 keepl[12][18];
 for(int r = 0; r < 12; r++) for(int c = 0; c < 18; c++) { keep[r][c] = u6_ptext.ch[r][c]; keepg[r][c] = u6_ptext.garg[r][c]; keepl[r][c] = u6_ptext.look[r][c]; }
 u6_ptext.cursor(9, 0xB);
 if(w && w->get_actor() && u6_weight_strings(w->get_actor(), e, i, sizeof(e), true))
   for(const char *p = i + 2; *p; p++) u6_ptext.put((uint8)*p); // the I: number, as 0x17C83 prints it (a 7-digit one wraps)
 u6_ptext.put(-1);
 for(int r = 0; r < 12; r++) for(int c = 0; c < 18; c++) { u6_ptext.ch[r][c] = keep[r][c]; u6_ptext.garg[r][c] = keepg[r][c]; u6_ptext.look[r][c] = keepl[r][c]; } // (its own drawing)
}

void ViewManager::u6_ptext_replay(int r, int c, const std::string &s)
{
 // the panel's own print: the cells it writes are its opaque cells (no overlay there any more), the others keep theirs.
 // A pending diverted line is flushed first (0x17494 / 0x174CF flush into the current window before the panel prints)
 u6_ptext.put(-1);
 uint8 keep[12][18]; bool keepg[12][18]; uint16 keepl[12][18];
 for(int y = 0; y < 12; y++) for(int x = 0; x < 18; x++) { keep[y][x] = u6_ptext.ch[y][x]; keepg[y][x] = u6_ptext.garg[y][x]; keepl[y][x] = u6_ptext.look[y][x]; u6_ptext.ch[y][x] = 0; }
 u6_ptext.cursor(r, c);
 for(size_t k = 0; k < s.size(); k++) u6_ptext.put((uint8)s[k]);
 u6_ptext.put(-1);
 for(int y = 0; y < 12; y++) for(int x = 0; x < 18; x++)
   {
    const bool written = u6_ptext.ch[y][x] != 0;
    if(written) u6_ptext_under.ch[y][x] = 0;
    u6_ptext.ch[y][x] = written ? 0 : keep[y][x]; u6_ptext.garg[y][x] = written ? false : keepg[y][x]; u6_ptext.look[y][x] = keepl[y][x];
   }
}

/* [U6 orig] plan 109 §513 C3-1b stage 3c: the line input 0x1737A flushes once (0x1753A(-1)), then echoes each char with
 * 0x15592 (15592.c): drawn at the window's cursor, the column advanced (at the width: column 0, the next row unless the
 * bottom - no scroll for 0xB6BE); 8 (the backspace 0x10E, and ESC once per char) steps back (to the previous row's end at
 * column 0) and draws a space. The line buffer (057A / 057B) is not touched: the next text starts where the input did. */
void ViewManager::u6_ptext_echo(int c)
{
 if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6PANELECHO %d\n", c); // (test only)
 const int w = 17, h = 12;
 U6PanelText &t = u6_ptext;
 if(c == 8)
   {
    if(t.col == 0)
      { if(t.row != 0) { t.row--; t.col = w - 1; } }
    else
      t.col--;
    t.ch[t.row][t.col] = 0x20; t.garg[t.row][t.col] = false; t.look[t.row][t.col] = U6DrvBlock::printed(0x48);
    return;
   }
 t.ch[t.row][t.col] = (uint8)c; t.garg[t.row][t.col] = false; t.look[t.row][t.col] = U6DrvBlock::printed(0x48);
 t.col++;
 if(t.col >= w)
   {
    t.col = 0;
    if(t.row < h - 1) t.row++;
   }
}

/* [U6 orig] plan 109 §513 C3-1b stage 3d: 0x154AE (154AE.c) - before reading a key: the cursor at or past the width is moved
 * on by 0x1753A(0) (26-28); while no key, the glyph (B64E & 3) + 04D4 (5) at the cursor cell; after a key, a space there */
void ViewManager::u6_ptext_poll()
{
 if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6PANELPOLL\n"); // (test only)
 if(u6_ptext.col >= 17)
   u6_ptext.put(0);
}

void ViewManager::u6_ptext_key()
{
 if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6PANELKEY\n"); // (test only)
 if(u6_ptext.col < 18) { u6_ptext.ch[u6_ptext.row][u6_ptext.col] = 0x20; u6_ptext.garg[u6_ptext.row][u6_ptext.col] = false; u6_ptext.look[u6_ptext.row][u6_ptext.col] = U6DrvBlock::printed(0x48); }
}

/* [U6 orig] plan 109 §513 4b-3o3: 0x17099 -> 0x16399 flushes the line (16399.c 19-21), then each 0x154AE (154AE.c 26-59): the
 * cursor at / past the width -> 0x1753A(0); a space in the cursor cell, whatever the key - it stays when the read ends */
void ViewManager::u6_ptext_wait_cell()
{
 if(!u6_ptext_diverting())
   return;
 u6_ptext.put(-1);
 if(u6_ptext.col >= 17)
   u6_ptext.put(0);
 u6_ptext.ch[u6_ptext.row][u6_ptext.col] = 0x20; u6_ptext.garg[u6_ptext.row][u6_ptext.col] = false; u6_ptext.look[u6_ptext.row][u6_ptext.col] = U6DrvBlock::printed(0x48);
}

void ViewManager::u6_ptext_mode_fill()
{
 for(int c = 10; c <= 16; c++)
   u6_ptext.ch[11][c] = u6_ptext_under.ch[11][c] = u6_spell_text.ch[11][c] = 0; // (over the spell page too: the panel's own line shows)
}

void ViewManager::u6_ptext_combat(Actor *a)
{
 // [U6 orig] 0x1D40C (1D40C.c): the fill (0x67, 0x137, 0x60, 0x100) - row 11, columns 10..16 - then the mode at
 // (0xB, (8 - L) / 2 + 10) in 0xB6BE, the caller's window restored
 static const char *mode_name[7] = { "COMMAND", "FRONT", "REAR", "FLANK", "BERSERK", "RETREAT", "ASSAULT" };
 u6_ptext_mode_fill();
 uint8 k = (a && inventory_view) ? inventory_view->get_combat_mode_index(a) : 0;
 const char *m = mode_name[k < 7 ? k : 0];
 int L = (int)strlen(m);
 u6_ptext_replay(0xB, (8 - L) / 2 + 10, m);
 if(Game::get_game()->get_event())
   Game::get_game()->get_event()->u6_cast_read_poll(); // (4b-3o3: in a read, its next 0x154AE)
}

void ViewManager::u6_ptext_hp(Actor *a)
{
 // [U6 orig] 0x2C2E5 (2C2E5.c 195-226): with the party list shown (04C0 0x91) and the member among its five rows, 0xB6BE,
 // "%3d\n" (ds:1BCD) at ((k - top) * 2 + 2, 0xE), then 0xB6D0
 if(!a || !party || !party_view || current_view != (View *)party_view)
   return;
 int top = party_view->u6_row_offset(), n = party->get_party_size(), k = -1;
 for(int i = 0; i < n; i++) if(party->get_actor((uint8)i) == a) k = i;
 if(k < top || k >= top + 5)
   return;
 char s[16]; snprintf(s, sizeof(s), "%3d\n", (int)a->get_hp());
 u6_ptext_replay((k - top) * 2 + 2, 0xE, s);
 u6_window = 0xB6D0;
}

/* [U6 orig] plan 109 §513 W1: the weight line through 0xB6BE's engine - 0x1E2B5 "E:" (ds:08BE) at (9, 0), "I:" (ds:08C1) at
 * (9, 9) (1E2B5.c 22-25); 0x1DF45 six spaces (ds:08AF) at (9, 2), the number "%d%/%ds" (ds:08B6) at (9, 2), six spaces and
 * the second number at (9, 0xB), then the window's flush (1DF45.c 82-94). Opaque cells: a long E: number runs over "I:",
 * an I: number of 7 or more wraps whole to row 10, column 0. */
void ViewManager::u6_weight_cells(Actor *a, bool labels, U6PanelText &t)
{
 t = U6PanelText();
 char e[16], i[16];
 if(!a || !u6_weight_strings(a, e, i, sizeof(e), true))
   return;
 if(labels)
   {
    t.cursor(9, 0); t.put('E'); t.put(':');
    t.cursor(9, 9); t.put('I'); t.put(':');
   }
 t.cursor(9, 2); for(int k = 0; k < 6; k++) t.put(' ');
 t.cursor(9, 2); for(const char *p = e + 2; *p; p++) t.put((uint8)*p);
 t.cursor(9, 0xB); for(int k = 0; k < 6; k++) t.put(' ');
 t.cursor(9, 0xB); for(const char *p = i + 2; *p; p++) t.put((uint8)*p);
 t.put(-1);
}

void ViewManager::u6_refresh_hang(int n, int e70d, int k, bool stack, int latent)
{
 Game *g = Game::get_game();
 Screen *s = g->get_screen();
 MsgScroll *scroll = g->get_scroll();
 if(scroll) // (the original's prompt without the ankh: the input wait never comes)
   { scroll->set_show_cursor(false); scroll->Display(true); }
 inventory_view->set_show_cursor(false);
 if(k < 0)
   inventory_view->u6_draw_hang_frame(); // (no gui->Display: the map / other widgets are left as last drawn, as in the original)
 else if(latent == 4 || latent == 5 || latent == 6)
   {
    // R2b-2b3b-1c: the map compose hangs - the panel as the latent refresh left it (drawn now: nuvie paints views after the map),
    // the map area as last displayed
    if(current_view) current_view->Display(true);
   }
 else if(latent == 3)
   {
    // R2b-2b3b-1b-2b: the cursor leaving doll slot k (nuvie location) - only that slot is redrawn (0x19B); the rest as last drawn
    if(inventory_view->get_doll_widget()) inventory_view->get_doll_widget()->u6_draw_latent_slot((uint8)k);
   }
 else if(latent == 2)
   {
    // R2b-2b3b-1b-3a: a grid scroll - 0x1DF45 alone on the shown page (07CE kept), a fresh doll snapshot (0x1DB44)
    DollWidget *dw = inventory_view->get_doll_widget();
    InventoryWidget *iw = inventory_view->get_inventory_widget();
    if(dw) dw->u6_trace_clear();
    if(iw) iw->u6_grid_trace_clear();
    if(dw) u6_doll_snapshot(dw, u6_two_hand_flag());
    inventory_view->u6_draw_scroll_hang_frame(k, stack);
   }
 else if(latent && latent != 7 && latent != 8)
   {
    // R2b-2b3b-1b-1: a refresh (E70D 0) of the shown root after the latent state - page 0, a fresh doll snapshot (0x1DF45's 0x1DB44)
    DollWidget *dw = inventory_view->get_doll_widget();
    InventoryWidget *iw = inventory_view->get_inventory_widget();
    if(dw) dw->u6_trace_clear();
    if(iw) { iw->set_container(NULL); iw->u6_set_row(0); iw->u6_grid_trace_clear(); }
    if(dw) u6_doll_snapshot(dw, u6_two_hand_flag());
    inventory_view->u6_draw_latent_hang_frame(k, stack);
   }
 else
   {
    // R2b-2b3a: 0x1DF45 draws E709 = E70D's actor, page 0 (07CE = 0), the doll's slots from a fresh snapshot (no cursor traces);
    // R2b-2b3b-1e (latent 7): Pickpocket's 0x1E2B5 with E70D = the victim - the same frame (1E2B5.c 16-40: no name, no icons);
    // latent 8: 0x13A67's refresh on the E70D route (1e-a)
    Actor *root = g->get_actor_manager()->get_actor((uint8)e70d);
    DollWidget *dw = inventory_view->get_doll_widget();
    InventoryWidget *iw = inventory_view->get_inventory_widget();
    if(dw) { dw->set_actor(root); dw->u6_trace_clear(); }
    if(iw) { iw->set_actor(root); iw->set_container(NULL); iw->u6_set_row(0); iw->u6_grid_trace_clear(); }
    if(dw) u6_doll_snapshot(dw, u6_two_hand_flag());
    inventory_view->u6_draw_ecc4_hang_frame(k, stack);
   }
 const SDL_Rect pa = u6_panel_area();
 const int ox = pa.x - 176, oy = pa.y - 8; // (the panel's offset, as u6_draw_hang_frame)
 s->update(0xA8 + ox, 6 + oy, 0x138 - 0xA8 + 1, 0x67 - 6 + 1);
 int mox = 0, moy = 0;
 if(latent == 6) // R2b-2b3b-1d: 0x39866's entry 0x12 (0xA7, 0xA7, 8, 8) in colour 0, straight to the screen (b25 P1: x / y 8..167)
   {
    const SDL_Rect mr = g->get_map_window()->GetRect();
    mox = mr.x; moy = mr.y;
    s->fill(0, 8 + mox, 8 + moy, 160, 160);
    s->update(8 + mox, 8 + moy, 160, 160);
   }
 if(scroll)
   { const SDL_Rect r = scroll->GetRect(); s->update(r.x, r.y, r.w, r.h); }
 s->preformUpdate();
 if(getenv("U6_SCROLL_TRACE"))
   {
    if(k < 0) fprintf(stderr, "U6OOB inventory %d e70d %d: hang 0x1491E (frame, cursors off)\n", n, e70d); // (test only)
    else if(latent == 6) fprintf(stderr, "U6OOB latent peer: hang 0x397A4 (map box 8..167 colour 0, frame, cursors off)\n"); // (test only)
    else if(latent == 5) fprintf(stderr, "U6OOB latent map rain: hang 0x1297E (frame, cursors off)\n"); // (test only)
    else if(latent == 4) fprintf(stderr, "U6OOB latent map clock (%d,%d,%d): hang 0x128E1 (frame, cursors off)\n", k & 0x3FF, (k >> 10) & 0x3FF, e70d); // (test only)
    else if(latent == 3) fprintf(stderr, "U6OOB latent inventory cursor root %d: hang 0x15294 doll slot %d (frame, cursors off)\n", e70d, k); // (test only)
    else if(latent == 2) fprintf(stderr, "U6OOB latent inventory %s root %d row %d: hang 0x15294 cell %d (frame, cursors off)\n", u6_latent_what, e70d,
                                 (int)inventory_view->get_inventory_widget()->u6_row_offset(), k); // (test only)
    else if(latent == 8) fprintf(stderr, "U6OOB latent inventory e70d root %d: hang 0x15294 cell %d (frame, cursors off)\n", e70d, k); // (test only)
    else if(latent == 7) fprintf(stderr, "U6OOB latent pickpocket root %d: hang 0x15294 cell %d (frame, cursors off)\n", e70d, k); // (test only)
    else if(latent) fprintf(stderr, "U6OOB latent inventory root %d: hang 0x15294 cell %d (frame, cursors off)\n", e70d, k); // (test only)
    else fprintf(stderr, "U6OOB inventory %d e70d %d: hang 0x15294 cell %d (frame, cursors off)\n", n, e70d, k); // (test only)
   }
 if(getenv("U6_HANG_PIXELS")) // (test only): the fill rectangle's raw pixels and the palette
   {
    fprintf(stderr, "U6HANGPIX 168 6 145 98 ");
    for(int y = 6; y <= 0x67; y++) for(int x = 0xA8; x <= 0x138; x++) fprintf(stderr, "%x,", (unsigned)s->selftest_raw(x + ox, y + oy));
    if(latent == 6)
      {
       fprintf(stderr, "\nU6HANGMAP 8 8 160 160 ");
       for(int y = 8; y < 168; y++) for(int x = 8; x < 168; x++) fprintf(stderr, "%x,", (unsigned)s->selftest_raw(x + mox, y + moy));
      }
    fprintf(stderr, "\nU6HANGPAL ");
    for(int i = 0; i < 256; i++) fprintf(stderr, "%x,", (unsigned)s->selftest_colour((uint8)i));
    fprintf(stderr, "\n");
   }
 U6ObjListBridge::get()->u6_hang(latent == 6 ? "peer" : (latent == 4 || latent == 5) ? "map" : "inventory", latent == 6 ? "0x397A4" : latent == 5 ? "0x1297E" : latent == 4 ? "0x128E1" : k < 0 ? "0x1491E" : "0x15294");
}

/* [U6 orig] plan 109 §513 R2b-2b3b-1b-3a: 0x16399's 0x96 / 0x95 (the cursor leaving the grid below / above) -> 0x1E45A / 0x1E48E
 * move 07CE by a row and call 0x1DF45 alone - with ds:ECC4 lo = 0 left behind (R2b-2b3b-1a) its first plot through entry 9 loops
 * (45AA:3154) at the window's first glyph cell (a key letter / quantity digit). Called after the row change (and 0x1DF45's one-row
 * correction), before the redraw; true: hung */
/* [U6 orig] plan 109 §513 N12 (N1): the panel draws 0x1D25C (party list), 0x1D4DA (stats), 0x1E2B5 (inventory) fill (0xA8,6)-(0x138,0x67)
 * and 0x2F969 (Look panel, when it clears) / 0x21671 (spell book) (0xA8,6)-(0x137,0x67) with word_402A4's colour (0x31) before drawing
 * (IDA 0x1D293 / 0x1D511 / 0x1E2E9 / 0x2FB3F / 0x2169D): the margins around nuvie's 136 x 96 panel (x 168..175, rows 6..7, x 312) lose
 * paper.bmp's frame shading and nothing in play repaints it (Background::Display keeps the residue). U6 original style only */
void ViewManager::u6_fill_panel_margin(uint16 x1)
{
 Game *g = Game::get_game();
 if(game_type != NUVIE_GAME_U6 || !g->is_orig_style())
   return;
 Screen *s = g->get_screen();
 lang_clear();
 if(!U6DrvBlock::replay) U6DrvBlock::erase(0xA8, 6, x1, 0x67); // plan 115a (nuvie draws a panel again where the original does not)
 const int x = 0xA8 + g->get_game_x_offset(), y = 6 + g->get_game_y_offset(), w = x1 - 0xA8 + 1, h = 0x67 - 6 + 1;
 s->fill(g->get_palette()->get_bg_color(), x, y, w, h);
 s->update(x, y, w, h);
}

/* [U6 orig] plan 109 §513 R2b-2b3b-1e: Pickpocket 0x24235 after the flight - EBB5 = 1, E70D lo := the victim (any victim, a party
 * member too: 24235.c 48-53), 0x1E2B5: in the latent state its 0x1DF45 hangs at the victim's first glyph cell before the text 0x1608
 * ("Which object:") - r2b2/b26 K1 (Iolo, cell 3). No glyph: returns, the normal path goes on */
void ViewManager::u6_latent_pickpocket(Actor *victim)
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style() || !inventory_view || !victim || !u6_ecc4_latent)
   return;
 bool stack = false;
 const int k = InventoryWidget::u6_first_glyph_cell(victim, &stack);
 if(k < 0)
   return;
 set_inventory_mode();
 u6_set_e70d(victim);
 u6_refresh_hang(0, victim->get_actor_num(), k, stack, 7);
}

void ViewManager::u6_latent_peer_hang()
{
 u6_refresh_hang(0, 0, 0, false, 6);
}

void ViewManager::u6_latent_map_rain(uint8 z)
{
 u6_refresh_hang(0, z, 0, false, 5);
}

void ViewManager::u6_latent_map_hang(uint16 x, uint16 y, uint8 z)
{
 u6_refresh_hang(0, z, (int)(x | ((uint32)y << 10)), false, 4);
}

bool ViewManager::u6_latent_doll_hang(uint8 location, Obj *obj)
{
 if(!u6_ecc4_latent || !inventory_view || current_view != inventory_view || !obj || location >= 8)
   return false;
 if(!InventoryWidget::u6_obj_glyph(obj, u6_window, NULL))
   return false;
 Actor *root = inventory_view->get_inventory_widget() ? inventory_view->get_inventory_widget()->get_actor() : NULL;
 u6_refresh_hang(0, root ? root->get_actor_num() : 0, location, true, 3);
 return true;
}

bool ViewManager::u6_latent_1df45_hang(bool correct, const char *what)
{
 if(!u6_ecc4_latent || !inventory_view || current_view != inventory_view)
   return false;
 InventoryWidget *iw = inventory_view->get_inventory_widget();
 if(!iw)
   return false;
 // R2b-2b3b-1b-3b: 0x1E272(A) -> 0x1DA30(A) recounts E6F6 / the caches from A but writes no E709: 0x1DF45 draws the shown list (E709)
 // from 07CE after its one-row correction on that E6F6 (1DF45.c:24) - computed here, written only when it hangs (the normal path
 // corrects it itself: u6_status_number / u6_1df45_correct)
 int row = (int)iw->u6_row_offset();
 if(correct && row * 4 > 3 && (int)iw->u6_shown_count() <= row * 4 + 8)
   row--;
 bool stack = false;
 const int k = iw->u6_first_glyph_cell_shown(&stack, row);
 if(k < 0)
   return false;
 if(row != (int)iw->u6_row_offset())
   iw->u6_set_row(row);
 Actor *root = iw->get_actor();
 u6_latent_what = what;
 u6_refresh_hang(0, root ? root->get_actor_num() : 0, k, stack, 2);
 return true;
}

// [U6 orig] plan 113q: the panel text window B6BE's place (0xB0, 8) - the inventory view's, whose own rectangle is 0, 0 until it was
// shown once (the stats opened first drew their text over the map at 48, 0)
SDL_Rect ViewManager::u6_panel_area()
{
 SDL_Rect r = inventory_view->GetRect();
 if(!inventory_view->u6_placed())
   { r.x = u6_panel_x; r.y = u6_panel_y; }
 return r;
}

void ViewManager::u6_draw_cells(const U6PanelText &t, int row0, int row1, uint8 bg)
{
 Screen *s = Game::get_game()->get_screen();
 if(!s || !font || !inventory_view)
   return;
 const SDL_Rect a = u6_panel_area();
 for(int r = row0; r <= row1 && r < 12; r++)
   for(int c = 0; c < 18; c++)
     if(t.ch[r][c])
       {
        uint16 x = a.x + c * 8, y = a.y + r * 8;
        s->fill(bg, x, y, 8, 8);
        U6DrvBlock::Replay as_printed(&U6DrvBlock::look(t.look[r][c])); // plan 115a
        font->drawChar(s, t.ch[r][c], x, y, t.cc[r][c]);
        lang_ch[r][c] = 0;
       }
 for(int r = row0; r <= row1 && r < 12; r++)
   lang_row(t, r, false);
}

std::string ViewManager::lang_panel_text(const std::string &english, bool name)
{
 Game *g = Game::get_game();
 LangCatalog *catalog = game_type == NUVIE_GAME_U6 ? g->get_lang_catalog() : NULL;
 if(!catalog || english.empty())
   return english;
 LangEngine *engine = g->lang_engine();
 if(!name)
   return engine ? engine->word(english) : english;
 if(engine)
   return engine->name(english);
 const char *player = party->get_actor_name(0);
 return (player && english == player) || !catalog->has_value(english) ? english : catalog->value(english);
}

std::string ViewManager::lang_spell(const std::string &english)
{
 LangEngine *engine = game_type == NUVIE_GAME_U6 && !U6DrvBlock::on() ? Game::get_game()->lang_engine() : NULL;
 return engine ? engine->spell(english) : english;
}

bool ViewManager::lang_draw(const std::string &english, bool name, int row, int col, int field, int width, int most)
{
 return lang_draw_text(english, lang_panel_text(english, name), row, col, field, width, most);
}

bool ViewManager::lang_draw_text(const std::string &english, std::string text, int row, int col, int field, int width, int most)
{
 Screen *s = Game::get_game()->get_screen();
 if(!s || !font || row < 0 || row > 11 || col < 0 || U6DrvBlock::on() || text == english)
   return false;
 text = LangText::valid(text);
 text.erase(LangText::offset(text, most));
 const int n = (int)LangText::cells(text), at = field < 0 ? col : field + (width - n) / 2;
 const SDL_Rect a = u6_panel_area();
 const uint8 bg = Game::get_game()->get_palette()->get_bg_color();
 for(int c = std::min(col, at); c < std::max(col + (int)english.size(), at + n) && c < 18; c++)
   {
    const int k = c - col;
    lang_ch[row][c] = k >= 0 && k < (int)english.size() ? (uint8)english[k] : 0x20;
    s->fill(bg, a.x + c * 8, a.y + row * 8, 8, 8);
   }
 font->drawUtf8(s, text, a.x + at * 8, a.y + row * 8, 0x48);
 return true;
}

/* A row of cells just drawn: the name of a panel (rows 0 and 10, in the middle), the way of fighting (row 11), the labels of the status
 * view and of the weights - each only where the original prints it. window: the cells of the text window 0xB6BE, of which only the way of
 * fighting is the panel's own. */
void ViewManager::lang_row(const U6PanelText &t, int r, bool window)
{
 int c0 = 0, c1 = 17;
 while(c0 < 18 && (t.ch[r][c0] == 0 || t.ch[r][c0] == ' ')) c0++;
 while(c1 > c0 && (t.ch[r][c1] == 0 || t.ch[r][c1] == ' ')) c1--;
 if(c0 > 17 || !Game::get_game()->get_lang_catalog())
   return;
 std::string row;
 for(int c = c0; c <= c1; c++)
   {
    if(t.garg[r][c] || t.cc[r][c] != 0x48)
      return;
    row += t.ch[r][c] ? (char)t.ch[r][c] : ' ';
   }
 const int len = (int)row.size();
 if(r == 11)
   {
    if(len <= 7 && c0 == (8 - len) / 2 + 10)
      lang_draw(row, false, r, c0, 10, 8, 7);
    return;
   }
 if(window)
   return;
 if((r == 0 || r == 10) && c0 == (0x11 - len) >> 1)
   lang_draw(row, true, r, c0, 0, 0x11, 0x11);
 else if(c0 == 10 && (r == 6 || r == 8 || r == 10))
   lang_draw(row, false, r, c0, -1, 0, 7);
 else if(c0 == 10 && r >= 2 && r <= 4)
   lang_draw(row.substr(0, 4), false, r, c0, -1, 0, 4);
 else if(r == 9)
   for(int c = 0; c <= 9; c += 9)
     if(t.ch[r][c + 1] == ':')
       lang_draw(std::string(1, (char)t.ch[r][c]) + ":", false, r, c, -1, 0, 2);
}

/* [U6 orig] plan 109 §513 W4: 0x1D4DA (1D4DA.c 18-67) prints the stats panel through 0xB6BE - the name "%s\n" at
 * (0, (0x11 - len) >> 1), "STR:%d\n" / "DEX:%d\n" / "INT:%d\n" at (2..4, 10), "Magic" (6, 10), "%2d%/%d" (7, 10),
 * "Health" (8, 10), the HP "%3d" in [6] = ds:2A4C 0x0A (poisoned) / ds:2A4A 0x0C (below 10) then "%/%d" in 0x48 at (9, 10),
 * "Lev%/Exp" (10, 10), "%d%/%d" (11, 10) - then B6B5's icons, and the B6D0 selection flushes the last line over them.
 * before: the cells drawn before the icons; after: the last line's (drawn after them). */
void ViewManager::u6_stats_cells(Actor *a, const char *name, U6PanelText &before, U6PanelText &after)
{
 before = U6PanelText(); after = U6PanelText();
 if(!a)
   return;
 U6PanelText &t = before;
 char b[32];
 std::string nm = name ? name : "";
 // [U6 orig] plan 109 §513 W6-1b-2b-1: `0x11U - len >> 1` in 16 bits, then 0x174CF clamps the column to B6BE's width byte 17
 // (1D4DA.c 19; 174CF.c 7-18; 0x26 - 0x16 + 1) - a name past the roster can be longer than 17
 int ncol = (int)(((0x11 - (unsigned)nm.size()) & 0xFFFF) >> 1);
 if(ncol > 17) ncol = 17;
 t.cursor(0, ncol); for(size_t k = 0; k < nm.size(); k++) t.put((uint8)nm[k]); t.put('\n');
 // [U6 orig] 0x1D590 / 0x1D5B1 / 0x1D5D2: the raw bytes ds:8C4A / 3316 / 3433, not 0x2B3D7 / 0x2B401 / 0x2B448 (curse, sleep)
 snprintf(b, sizeof(b), "STR:%d\n", a->get_strength()); t.cursor(2, 10); for(char *p = b; *p; p++) t.put((uint8)*p);
 snprintf(b, sizeof(b), "DEX:%d\n", a->get_dexterity()); t.cursor(3, 10); for(char *p = b; *p; p++) t.put((uint8)*p);
 snprintf(b, sizeof(b), "INT:%d\n", a->get_intelligence()); t.cursor(4, 10); for(char *p = b; *p; p++) t.put((uint8)*p);
 t.cursor(6, 10); for(const char *p = "Magic"; *p; p++) t.put((uint8)*p);
 snprintf(b, sizeof(b), "%2d/%d", a->get_magic(), a->get_maxmagic()); t.cursor(7, 10); for(char *p = b; *p; p++) t.put((uint8)*p);
 t.cursor(8, 10); for(const char *p = "Health"; *p; p++) t.put((uint8)*p);
 t.cursor(9, 10);
 t.fg = u6_text_pair_frozen() ? 0x48 : (a->is_poisoned() ? 0x0A : (a->get_hp() < 10 ? 0x0C : 0x48)); // (R2b-2b3b-1a: the frozen pair)
 snprintf(b, sizeof(b), "%3d", a->get_hp()); for(char *p = b; *p; p++) t.put((uint8)*p);
 t.fg = 0x48;
 snprintf(b, sizeof(b), "/%d", a->get_maxhp()); for(char *p = b; *p; p++) t.put((uint8)*p);
 t.cursor(10, 10); for(const char *p = "Lev/Exp"; *p; p++) t.put((uint8)*p);
 t.cursor(0xB, 10);                         // the last line: buffered until the B6D0 selection (after the icons)
 after = t;
 after.clear_cells();
 snprintf(b, sizeof(b), "%d/%d", a->get_level(), a->get_exp()); for(char *p = b; *p; p++) after.put((uint8)*p);
 after.put(-1);
 // "before" keeps the cells flushed up to the last cursor set; a wrapped part of the last line was flushed by put too
 // (it is in "after")
}

void ViewManager::u6_ptext_seed_stats()
{
 // [U6 orig] 0x1D4DA (1D4DA.c 51-54): "%d%/%d" of the level and the experience at (0xB, 10) - nuvie's ActorView prints the
 // same pair (ActorView.cpp "%d/%d"); the panel repainted whole
 u6_ptext.clear_cells();
 Actor *a = actor_view ? party->get_actor(actor_view->get_party_member_num()) : NULL;
 if(u6_oob >= 0) // plan 109 §513 W6-1b-2b-1: 04B3 past the roster - A = ds:3533 + N (the panel drew it; else the member)
   { Actor *o; std::string nm, why; if(u6_oob_panel(u6_oob, o, nm, why)) a = o; }
 char s[24] = "";
 if(a) snprintf(s, sizeof(s), "%d/%d", a->get_level(), a->get_exp());
 u6_ptext_replay(0xB, 10, s);
}

void ViewManager::u6_ptext_seed_party()
{
 // [U6 orig] 0x1D25C (IDA 0x1D306-0x1D3F0): per listed member k, "%3d\n" (ds:0862) at ((k - top) * 2 + 2, 0xE) and the name
 // "%s\n" (ds:0867) at ((k - top) * 2 + 3, 3) - the last listed name's LF leaves the cursor on the next row (the bottom kept)
 u6_ptext.clear_cells();
 if(!party_view || !party)
   return;
 int top = party_view->u6_row_offset(), n = party->get_party_size();
 int last = (top + 5 < n ? top + 5 : n) - 1;
 if(last < top)
   return;
 const char *nm = party->get_actor_name((uint8)last);
 u6_ptext_replay((last - top) * 2 + 3, 3, std::string(nm ? nm : "") + "\n");
}

void ViewManager::u6_ptext_seed_look(const char *name)
{
 // [U6 orig] 0x2F969 (2F969.c 110-122): 0xB6BE selected, the name "%s\n" (ds:1D6D) at (10, (0x11 - len) >> 1)
 u6_ptext.clear_cells();
 std::string s = name ? name : "";
 u6_ptext_replay(10, (int)((0x11 - (unsigned)s.size()) >> 1), s + "\n");
}

void ViewManager::u6_ptext_feed(const std::string &s, bool literal)
{
 // nuvie's MsgScroll markers as the scroll would show them: LF, '`' (the next letter capital), '<' / '>' (the runic font);
 // nuvie's strings carry none of the original's 0x17A13 markers (recorded)
 for(size_t k = 0; k < s.size(); k++)
   {
    int c = (uint8)s[k];
    if(c == '\t') continue;
    if(!literal) U6ObjListBridge::get()->code_text(c);                // S3c-4b
    if(c == '`') { u6_ptext.cap_next = true; continue; }
    // plan 113s S3c-4: 0x17AB6 / 0x17A62 altered
    U6ObjListBridge *b = U6ObjListBridge::get();
    if(c == '<') { if(b->code_lt_kept()) b->code_rune(); else u6_ptext.garg_mode = true; continue; }
    if(c == '>' && !literal && !b->code_gt_letter()) { u6_ptext.garg_mode = false; continue; }
    if(u6_ptext.cap_next && c >= 'a' && c <= 'z') { c -= 0x20; u6_ptext.cap_next = false; }
    else if(u6_ptext.cap_next && c != ' ') u6_ptext.cap_next = false;
    u6_ptext.put(c);
   }
}

/* [U6 orig] plan 109 §513 W6-1a-2b-4c: 0x21833 (21833.c 34-120) drawn while 04C0 is another panel - B6BE row k = 1..EBAA:
 * the name "%s" (ds:149D, 0xC24) at column 1, the count (0x210C:0639) at 0xE, 0x1A at 0 for EBB3; the tiles at (0xC0 /
 * 0xD0, 0x58): 0x19B, or 0x19C / 0x19D with EBAE / EBAF set; the circle "1ST".."8TH" (0xDC4) at (10, 0xB), "level"
 * (ds:14A0) at (0xB, 10). The old cells wholly inside the clearing (rows 1..8, columns 0..15) are gone; row 0 is cut by
 * the clearing as it is drawn (u6_ptext_draw); the page's own cells replace the last page's */
void ViewManager::u6_spell_page_over(SpellView *sv, Actor *who)
{
 if(!sv || game_type != NUVIE_GAME_U6)
   return;
 // [U6 orig] 4b-3o3: the read flushed the line before this key (16399.c 19-21); what 0xB6BE shows now lies under the page, with what an
 // earlier page left there. The page's last print is "level" at (0xB, 10): the cursor stays at (0xB, 0xF), then 0x17494(0xB6D0) always
 u6_ptext.put(-1);
 for(int r = 0; r < 12; r++)
   for(int c = 0; c < 18; c++)
     if(u6_ptext.ch[r][c])
       { u6_ptext_under.ch[r][c] = u6_ptext.ch[r][c]; u6_ptext_under.garg[r][c] = u6_ptext.garg[r][c]; u6_ptext_under.look[r][c] = u6_ptext.look[r][c]; }
 u6_ptext.clear_cells();
 u6_ptext.cursor(0xB, 0xF);
 u6_window = 0xB6D0;
 for(int r = 1; r <= 8; r++)
   for(int c = 0; c <= 15; c++)
     { u6_ptext_under.ch[r][c] = 0; u6_ptext_under.garg[r][c] = false; }
 u6_spell_text.clear_cells();
 Magic *mg = Game::get_game()->get_magic();
 const uint8 ebb3 = sv->u6_page_ebb3();
 const int rows = sv->u6_page_rows();
 for(int k = 0; k < rows && k < 8; k++)
   {
    const uint8 q = sv->u6_cell_spell(k);
    Spell *sp = mg ? mg->get_spell(q) : NULL;
    const std::string name = sp ? U6ObjListBridge::get()->spell_text(q, sp->name) : "";
    for(int i = 0; name[i] && 1 + i < 18; i++)
      u6_spell_text.ch[k + 1][1 + i] = (uint8)name[i];
    u6_spell_named[k + 1] = sp && name == sp->name;
    char num[12];
    snprintf(num, sizeof(num), "%d", (int)sv->u6_shown_count(q, who));
    for(int i = 0; num[i] && 0xE + i < 18; i++)
      u6_spell_text.ch[k + 1][0xE + i] = (uint8)num[i];
    if(ebb3 == q)
      u6_spell_text.ch[k + 1][0] = 0x1A;
   }
 static const char *circles[8] = { "1ST", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "8TH" };
 const int pc = sv->u6_page_circle_n();
 if(pc >= 0 && pc < 8)
   for(int i = 0; circles[pc][i]; i++)
     u6_spell_text.ch[10][0xB + i] = (uint8)circles[pc][i];
 const char *lv = "level";
 for(int i = 0; lv[i]; i++)
   u6_spell_text.ch[0xB][10 + i] = (uint8)lv[i];
 for(int r = 0; r < 12; r++) for(int c = 0; c < 18; c++) if(u6_spell_text.ch[r][c]) u6_spell_text.look[r][c] = U6DrvBlock::printed(0x48); // plan 115a
 u6_spell_tiles[0] = sv->u6_page_tgt(1) == 0xFF ? 0x19B : 0x19C;
 u6_spell_tiles[1] = sv->u6_page_tgt(2) == 0xFF ? 0x19B : 0x19D;
 u6_spell_over = true;
 u6_spell_under_1df45 = false;
 u6_spell_cursor_low = false; // (the tracked read sets it: Event::u6_raw_panel)
 u6_spell_cells = 0;
}

// [U6 orig] ds:054B / 0559, 0x110 / 0x10, 0xB0 + 16 * 0499 / 0x58: the square of 0x16125's cell i (049A * 7 + 0499; 21 + 0499; 26 the icon)
static void u6_cursor_square(int i, int &x, int &y)
{
 static const uint8 cx[7] = { 0xB0, 0xC8, 0xE0, 0xF8, 0x08, 0x18, 0x28 }; // (+ 0x100 from column 4)
 static const uint8 cy[21] = { 0x18, 0x10, 0x18, 0x20, 0x20, 0x20, 0x20, 0x28, 0x28, 0x28, 0x30, 0x30, 0x30, 0x30, 0x38, 0x40, 0x38, 0x40, 0x40, 0x40, 0x40 };
 x = i == 26 ? 0x110 : i >= 21 ? 0xB0 + 16 * (i - 21) : cx[i % 7] + (i % 7 > 3 ? 0x100 : 0);
 y = i == 26 ? 0x10 : i >= 21 ? 0x58 : cy[i];
}

// 0x16125(0) at 0499 c / 049A r: the square redrawn opaque - 0xB6BE's cells in it are gone, and it lies over the spell page
void ViewManager::u6_page_cell(int c, int r)
{
 const int i = r < 0 ? 26 : r == 3 ? 21 + c : r * 7 + c;
 int x, y;
 if(i < 0 || i > 26)
   return;
 u6_cursor_square(i, x, y);
 for(int k = 0; k < 4; k++)
   {
    const int tr = (y - 8) / 8 + k / 2, tc = (x - 0xB0) / 8 + k % 2;
    if(tr >= 0 && tr < 12 && tc >= 0 && tc < 18)
      u6_ptext.ch[tr][tc] = u6_ptext_under.ch[tr][tc] = 0;
   }
 if(u6_spell_over)
   u6_spell_cells |= 1u << i;
}

void ViewManager::u6_ptext_draw(const uint8 *low_cursor, uint16 px, uint16 py)
{
 // [U6 orig] the driver's 8 x 8 cells: background [7] 0x31, glyph [6] 0x48 (148C6.c 13), the U6.CH glyphs
 Screen *s = Game::get_game()->get_screen();
 FontManager *fm = Game::get_game()->get_font_manager();
 Font *f = font, *g = fm ? fm->get_font(NUVIE_FONT_GARG) : NULL;
 if(!s || !f || !inventory_view)
   return;
 if(u6_ptext_diverting() && Game::get_game()->get_event() && Game::get_game()->get_event()->u6_cast_reading())
   u6_ptext_wait_cell(); // (4b-3o3: before the cells - the flush prints a pending "Direction-")
 const SDL_Rect a = u6_panel_area();
 bool drawn = false;
 // [U6 orig] plan 109 §513 4b-3o2: the cells 0x16125(0) redrew after the page (ds:054B / 0559, 0x110 / 0x10, 0xB0 + 16 * 0499 / 0x58) - as the
 // panel just drawn under the page shows them, put back over it
 std::vector<std::pair<SDL_Rect, std::vector<unsigned char> > > over;
 uint8 panel_ch[12][18];
 memcpy(panel_ch, lang_ch, sizeof(panel_ch));
 for(int i = 0; u6_spell_over && i <= 26; i++)
   {
    if(!(u6_spell_cells & (1u << i)))
      continue;
    int x, y;
    u6_cursor_square(i, x, y);
    SDL_Rect rc = { (Sint16)(a.x + x - 0xB0), (Sint16)(a.y + y - 0x08), 16, 16 };
    over.push_back(std::make_pair(rc, std::vector<unsigned char>(16 * 16 * 4)));
    s->copy_area(&over.back().first, &over.back().second[0]);
   }
 auto cells = [&](const U6PanelText &t)
   {
    for(int r = 0; r < 12; r++)
      for(int c = 0; c < 18; c++)
        if(t.ch[r][c])
          {
           uint16 x = a.x + c * 8, y = a.y + r * 8;
           s->fill(Game::get_game()->get_palette()->get_bg_color(), x, y, 8, 8); // (0x31; 0x0F dithered)
           Font *use = (t.garg[r][c] && g) ? g : f;
           U6DrvBlock::Replay as_printed(&U6DrvBlock::look(t.look[r][c])); // plan 115a
           use->drawChar(s, t.ch[r][c], x, y, t.cc[r][c]);
           lang_ch[r][c] = 0;
           drawn = true;
          }
    lang_row(t, 11, true);
   };
 if(u6_spell_over)
   cells(u6_ptext_under); // (4b-3o3: printed before the page)
 if(u6_spell_over) // (W6-1a-2b-4c: 0x21833 over this panel - after the old cells: its clearing cuts them)
   {
    const uint8 bg = Game::get_game()->get_palette()->get_bg_color();
    if(low_cursor)
      s->blit(px, py, (unsigned char *)low_cursor, 8, 16, 16, 16, true);
    s->fill(bg, a.x, a.y + (0x0E - 0x08), 0x12F - 0xB0 + 1, 0x4F - 0x0E + 1);
    for(int r = 1; r < 9; r++)
      memset(lang_ch[r], 0, 16);
    for(int t = 0; t < 2 && tile_manager; t++)
      {
       Tile *tl = tile_manager->get_tile(u6_spell_tiles[t]);
       if(tl)
         s->blit(a.x + (0xC0 + 0x10 * t - 0xB0), a.y + (0x58 - 0x08), tl->data, 8, 16, 16, 16, true);
      }
    for(int r = 0; r < 12; r++)
      for(int c = 0; c < 18; c++)
        if(u6_spell_text.ch[r][c])
          {
           uint16 x = a.x + c * 8, y = a.y + r * 8;
           s->fill(bg, x, y, 8, 8);
           U6DrvBlock::Replay as_printed(&U6DrvBlock::look(u6_spell_text.look[r][c])); // plan 115a
           f->drawChar(s, u6_spell_text.ch[r][c], x, y, 0x48);
           lang_ch[r][c] = 0;
          }
    for(int r = 1; r < 12; r++) // plan 137: the names (columns 1..), the circle, "level"
      {
       const int c0 = r < 9 ? 1 : r == 10 ? 0xB : 10, c1 = r < 9 ? 0xE : 18;
       std::string cells;
       for(int c = c0; c < c1 && u6_spell_text.ch[r][c]; c++)
         cells += (char)u6_spell_text.ch[r][c];
       if(!cells.empty() && (r > 8 || u6_spell_named[r]))
         lang_draw_text(cells, r < 9 ? lang_spell(cells) : lang_panel_text(cells, false), r, c0, -1, 0, r < 9 ? 12 : 18 - c0);
      }
    if(u6_spell_under_1df45 && inventory_view->u6_placed())
      {
       for(int r = 1; r < 9; r++) // (plan 137: the names' cells it draws over: the grid, the arrows, the doll's squares)
         memset(&lang_ch[r][9], 0, 9);
       lang_ch[3][8] = lang_ch[8][8] = 0;
       for(int i = 0; i < 21; i++)
         {
          int x, y;
          u6_cursor_square(i, x, y);
          for(int k = 0; k < 4 && i % 7 < 3 && i != 8; k++) // (8: the figure itself, not drawn again)
            lang_ch[(y - 8) / 8 + k / 2][(x - 0xB0) / 8 + k % 2] = 0;
         }
       inventory_view->u6_draw_1df45_parts(); // (the later 0x1DF45 over the page, as the original's order)
      }
    for(size_t i = 0; i < over.size(); i++) // (also after 0x1DF45's parts: the copied cells are the panel's after it)
      {
       s->restore_area(&over[i].second[0], &over[i].first, NULL, NULL, false);
       const int r0 = (over[i].first.y - a.y) / 8, c0 = (over[i].first.x - a.x) / 8;
       for(int r = r0; r < r0 + 2; r++)
         for(int c = c0; c < c0 + 2; c++)
           if(r >= 0 && r < 12 && c >= 0 && c < 18)
             lang_ch[r][c] = panel_ch[r][c];
      }
    drawn = true;
   }
 cells(u6_ptext); // (4b-3o3: printed after the page)
 if(drawn)
   s->update(a.x, a.y, 18 * 8, 12 * 8); // (after the panel's own update: the scaled surface gets these cells too)
}

// [U6 orig] 0x154AE's waiting glyph: each iteration draws it again, so it lies over the cursor tile 0x16D as well
void ViewManager::u6_ptext_glyph()
{
 Screen *s = Game::get_game()->get_screen();
 Font *f = font;
 Event *ev = Game::get_game()->get_event();
 if(!s || !f || !inventory_view || !u6_ptext_diverting())
   return;
 if(((ev && ev->u6_cast_reading()) || u6_ptext_input) && u6_ptext.col < 18)
   {
    const SDL_Rect a = u6_panel_area();
    u6_ptext_phase = (u6_ptext_phase + 1) & 3; // (plan 126: one a pass)
    uint16 x = a.x + u6_ptext.col * 8, y = a.y + u6_ptext.row * 8;
    s->fill(Game::get_game()->get_palette()->get_bg_color(), x, y, 8, 8);
    f->drawChar(s, (uint8)(5 + (u6_ptext_phase & 3)), x, y, 0x48);
    s->update(x, y, 8, 8);
   }
}

/* [U6 orig] plan 109 §513 C3-2: an ungated 0x1DF45 (the beehive 0x32E63 0x32EBA, the balloon's exit 0x34919 -> 0x1E272(E709),
 * 34919.c 33-36): on the inventory it is the usual redraw; on the party list (0x91, EBB5 0) skipped; elsewhere its side
 * effects (the cursor traces gone, the doll's snapshot, the one-row correction) and its parts drawn over the stats panel
 * until the next 0x1D4DA. (The Look panel 0x9E: not modelled, recorded.) */
void ViewManager::u6_redraw_1df45_ungated()
{
 u6_redraw_1df45_ungated_draw();
 u6_e70f_capture(); // [U6 orig] plan 109 §513 2b: 0x1DF45's grid writes the cells (none on the party list)
}

void ViewManager::u6_redraw_1df45_ungated_draw()
{
 if(game_type != NUVIE_GAME_U6 || Game::get_game()->is_new_style() || current_view == NULL)
   return;
 if(u6_spell_over && current_view != (View *)party_view) // [U6 orig] W6-1a-2b-4c: 0x1DF45 draws over the page drawn before it
   u6_spell_under_1df45 = true;
 if(current_view != (View *)party_view) U6DrvBlock::panel_due(false, true); // plan 115a: its parts are printed
 if(spell_view && inventory_view && current_view == (View *)spell_view)
   {
    // [U6 orig] plan 109 §513 W6-1a-2b-4a: over the Cast list (04C0 0xA1) as over the stats panel
    if(!inventory_view->u6_placed()) // (never shown yet: placed once, as AddWidget does - its parts need the screen)
      { gui->AddWidget((GUI_Widget *)inventory_view); gui->removeWidget((GUI_Widget *)inventory_view); }
    if(inventory_view->get_doll_widget())
      { inventory_view->get_doll_widget()->u6_trace_clear(); u6_doll_snapshot(inventory_view->get_doll_widget(), u6_two_hand_flag()); }
    if(inventory_view->get_inventory_widget())
      { inventory_view->get_inventory_widget()->u6_grid_trace_clear(); inventory_view->get_inventory_widget()->u6_1df45_correct(); }
    u6_ptext_seed_1df45();
    spell_view->u6_set_overdraw(1);
    return;
   }
 if(current_view == (View *)inventory_view)
   { u6_status_number(true); return; }
 if(current_view == (View *)party_view && !inventory_view->is_picking_pocket())
   return;
 if(inventory_view && portrait_view && current_view == (View *)portrait_view)
   {
    // [U6 orig] plan 109 §513 W2: over the Look panel (04C0 0x9E) as over the stats panel
    if(inventory_view->get_doll_widget())
      { inventory_view->get_doll_widget()->u6_trace_clear(); u6_doll_snapshot(inventory_view->get_doll_widget(), u6_two_hand_flag()); }
    if(inventory_view->get_inventory_widget())
      { inventory_view->get_inventory_widget()->u6_grid_trace_clear(); inventory_view->get_inventory_widget()->u6_1df45_correct(); }
    u6_ptext_seed_1df45();
    portrait_view->u6_set_overdraw(true);
    return;
   }
 if(current_view == (View *)actor_view && inventory_view)
   {
    if(inventory_view->get_doll_widget())
      {
       inventory_view->get_doll_widget()->u6_trace_clear();
       u6_doll_snapshot(inventory_view->get_doll_widget(), u6_two_hand_flag());
      }
    if(inventory_view->get_inventory_widget())
      {
       inventory_view->get_inventory_widget()->u6_grid_trace_clear();
       inventory_view->get_inventory_widget()->u6_1df45_correct();
      }
    u6_ptext_seed_1df45(); // (C3-1b: its prints go to 0xB6BE too)
    actor_view->u6_set_overdraw(true);
   }
}

/* plan 113s S3c-2c: the tiles that the panel's redraw gives to the driver's 0x42 - 0x1DB44's slots, 0x1DF45's cells, 0x1D25C's party
 * (the constant ones are all of the other kinds) */
void ViewManager::u6_panel_raw(bool command)
{
 U6ObjListBridge *b = U6ObjListBridge::get();
 if(!b->active() || current_view == NULL)
   return;
 if(current_view == (View *)party_view)
   {
    for(uint16 i = party_view->u6_row_offset(); !command && i < party_view->u6_row_offset() + 5 && i < party->get_party_size(); i++)
      if(b->code_raw(party->get_actor((uint8)i)->get_downward_facing_tile_num()))
        return;
    return;
   }
 // (a command's 0x1E272 draws the inventory over the spell list too: 0xA7 / 0xA8 there)
 const bool inv = current_view == (View *)inventory_view || (command && spell_view && current_view == (View *)spell_view);
 InventoryWidget *w = inv ? inventory_view->get_inventory_widget() : NULL;
 DollWidget *d = inv ? inventory_view->get_doll_widget() : current_view == (View *)portrait_view ? portrait_view->get_doll_widget() : NULL;
 if(d && (inv || d->Status() == WIDGET_VISIBLE))
   d->u6_raw_slots(w ? w->get_actor() : NULL);
 if(w)
   w->u6_raw_cells();
}

void ViewManager::u6_status_number(bool command, bool doll)
{
 // [U6 orig] plan 109 §513: these reprints are the original's panel redraws (0x1E272 / 0x1DF45 / 0x13A67 -> 0x2F969), which
 // redraw the doll 0x1DB44 - the slots the cursor left drawn as grid cells are plain again (DollWidget trace)
 if(game_type == NUVIE_GAME_U6 && doll && inventory_view && inventory_view->get_doll_widget())
   {
    inventory_view->get_doll_widget()->u6_trace_clear();
    u6_doll_snapshot(inventory_view->get_doll_widget(), u6_two_hand_flag()); // plan 109 §513 C2b-1: 0x1DF45's 0x1DB44
    if(inventory_view->get_inventory_widget())
      inventory_view->get_inventory_widget()->u6_grid_trace_clear(); // plan 109 §513 C3: 0x1DF45 redraws the grid (0xB6BE)
   }
 if(game_type != NUVIE_GAME_U6 || current_view == NULL)
   return;
 u6_view_state_sync(); // plan 109 §513 2b-1: these are the panel / member changes (after current_view is set)
 // [U6 orig] plan 109 §513 2b-1: a command's 0x1E272 runs 0x1DF45 - its one-row correction (1DF45.c:24) once; 0x1DF45
 // skips all with 04C0 0x91 && EBB5 == 0 (the party list), nuvie's other panels are not drawn over (recorded)
 if(command) U6DrvBlock::panel_due(current_view == (View *)inventory_view, true); // plan 115a
 if(command && current_view == (View *)inventory_view && inventory_view->get_inventory_widget())
   {
    inventory_view->get_inventory_widget()->u6_1df45_correct();
    u6_ptext_seed_1df45(); // plan 109 §513 C3-1b: 0x1DF45's footprint and its 0xB6BE cursor
   }
 if(doll && inventory_view)
   u6_panel_raw(command); // plan 113s S3c-2c (after that correction)
 if(current_view == (View *)party_view)
   {
    if(command)
      return;
    uint16 n = party->get_party_size(), end = party_view->u6_row_offset() + 5;
    if(end > n) end = n;
    if(end == 0) return;
    Actor *a = party->get_actor((uint8)(end - 1));
    if(a) MsgScroll::u6_number(a->get_hp());
    return;
   }
 Actor *a = NULL;
 if(current_view == (View *)inventory_view)
   a = inventory_view->get_inventory_widget() ? inventory_view->get_inventory_widget()->get_actor() : NULL;
 else if(current_view == (View *)actor_view)
   a = party->get_actor(actor_view->get_party_member_num());
 else
   return;
 if(a == NULL)
   return;
 if(current_view == (View *)actor_view && !command)
   MsgScroll::u6_number((int)a->get_exp());
 else
   MsgScroll::u6_number(a->get_strength() * 2);
}
