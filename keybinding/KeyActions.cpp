/*
 *  Copyright (C) 2012 The Nuvie Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

#include "KeyActions.h"
#include "Keys.h"
#include "Event.h"
#include "Game.h"
#include "Party.h"
#include "Player.h"
#include "ViewManager.h"
#include "MsgScroll.h"
#include "SaveManager.h"
#include "InventoryView.h"
#include "PortraitView.h"
#include "PartyView.h"
#include "Converse.h"
#include "U6ObjListBridge.h"
#include "CommandBar.h"
#include "ActorView.h"
#include "MapWindow.h"
#include "Effect.h"
#include "EggManager.h"
#include "Screen.h"
#include "GUI.h"
#include "SoundManager.h"
#include "Background.h"
#include "Configuration.h"
#include "U6misc.h"

#define GAME Game::get_game()
#define EVENT Game::get_game()->get_event()
#define PARTY Game::get_game()->get_party()
#define PLAYER Game::get_game()->get_player()
#define VIEW_MANAGER Game::get_game()->get_view_manager()
#define INVENTORY_VIEW Game::get_game()->get_view_manager()->get_inventory_view()
#define ACTOR_VIEW Game::get_game()->get_view_manager()->get_actor_view()
#define MAP_WINDOW Game::get_game()->get_map_window()

void ActionWalkWest(int const *params)
{
	EVENT->move(-1,0);
}

void ActionWalkEast(int const *params)
{
	EVENT->move(1,0);
}

void ActionWalkNorth(int const *params)
{
	EVENT->move(0,-1);
}

void ActionWalkSouth(int const *params)
{
	EVENT->move(0,1);
}

void ActionWalkNorthEast(int const *params)
{
	EVENT->move(1,-1);
}

void ActionWalkSouthEast(int const *params)
{
	EVENT->move(1,1);
}

void ActionWalkNorthWest(int const *params)
{
	EVENT->move(-1,-1);
}

void ActionWalkSouthWest(int const *params)
{
	EVENT->move(-1,1);
}

void ActionCast(int const *params)
{
	if(GAME->get_game_type() != NUVIE_GAME_U6)
	{
		GAME->get_keybinder()->handle_wrong_key_pressed();
		return;
	}
	else
	{
		EVENT->u6_key_cmd = true; // plan 109 S14a
		EVENT->newAction(CAST_MODE); // [U6 orig] the aboard refusal is in Event::newAction (0x141F7, plan 30)
		EVENT->u6_key_cmd = false;
	}
}

void ActionLook(int const *params)
{
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(LOOK_MODE);
	EVENT->u6_key_cmd = false;
}

void ActionTalk(int const *params)
{
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(TALK_MODE);
	EVENT->u6_key_cmd = false;
}

void ActionUse(int const *params)
{
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(USE_MODE);
	EVENT->u6_key_cmd = false;
}

void ActionGet(int const *params)
{
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(GET_MODE);
	EVENT->u6_key_cmd = false;
}

void ActionMove(int const *params)
{
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(PUSH_MODE);
	EVENT->u6_key_cmd = false;
}

void ActionDrop(int const *params)
{
	EVENT->set_drop_from_key(true);
	EVENT->set_u6_drop_key_panel(true);  // [U6 orig] plan 109i-42 §219x: only the key (0x13D9E), not the icon (0x141E1 directly)
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(DROP_MODE);
	EVENT->u6_key_cmd = false;
	EVENT->set_u6_drop_key_panel(false);
}

void ActionToggleCombat(int const *params)
{
	EVENT->newAction(COMBAT_MODE);
}

void ActionAttack(int const *params)
{
	// [U6 orig] plan 109i-42 §194: only the keyboard's A starts the cursor from ds:04A7 (0x13CE9); the icon's 0x81 does not
	Player *player = Game::get_game()->get_player();
	player->u6_attack_key = true;
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(ATTACK_MODE);
	EVENT->u6_key_cmd = false;
	player->u6_attack_key = false;
}

void ActionRest(int const *params)
{
	EVENT->u6_key_cmd = true; // plan 109 S14a
	EVENT->newAction(REST_MODE);
	EVENT->u6_key_cmd = false;
}

void ActionMultiUse(int const *params)
{
	if(EVENT->get_mode() == ATTACK_MODE)
		EVENT->doAction();
	else
		EVENT->newAction(MULTIUSE_MODE);
}

static const sint8 SE_command_tbl[] = {6, -1, 4, 5, 1, 2, 0, 3, 7, 8}; // convert U6 indexes
static const sint8 MD_command_tbl[] = {0, -1, 1, 2, 3, 4, 5, 6, -1, 7};

void ActionSelectCommandBar(int const *params)
{
	CommandBar *cb = GAME->get_command_bar();
	if(params[0] < 0 || params[0] > 9) // deactivate
		cb->select_action(-1);
	else if(GAME->get_game_type() == NUVIE_GAME_U6)
		cb->select_action(params[0]);
	else if(GAME->get_game_type() == NUVIE_GAME_SE)
		cb->select_action(SE_command_tbl[params[0]]);
	else // MD
		cb->select_action(MD_command_tbl[params[0]]);
}

void ActionSelectNewCommandBar(int const *params)
{
	CommandBar *cb = GAME->get_new_command_bar();
	if(!cb)
		return;

	cb->grab_focus();
	cb->Show();
#ifdef HAVE_JOYSTICK_SUPPORT
	GAME->get_keybinder()->set_enable_joy_repeat(false);
#endif
}

void ActionDollGump(int const *params)
{
	if(EVENT->is_looking_at_spellbook())
	{
		EVENT->cancelAction();
		return;
	}
	if(params[0] > 0)
	{
		Actor *party_member = PARTY->get_actor(params[0] -1);
		if(party_member)
			VIEW_MANAGER->open_doll_view(party_member);
	}
	else
		VIEW_MANAGER->open_doll_view(NULL);
}

void ActionShowStats(int const *params)
{
	if(EVENT->using_control_cheat())
		return;
	Actor *party_member = PARTY->get_actor(params[0] -1);
	if(party_member == NULL)
		return;
	if(!GAME->is_new_style())
	{
		ACTOR_VIEW->set_party_member(params[0] -1);
		VIEW_MANAGER->set_actor_mode();
	}
	else
		VIEW_MANAGER->open_portrait_gump(party_member);
}

/* [U6 orig] plan 129: 0x16399:384-435 takes the panel's keys by ds:04C0's page (ds:098B 0, no conversation) - one with nothing to do there is
 * returned as it is, a key that is no command: "what?" at the loop, the waiting command's own otherwise, as every unbound key */
static void u6_wrong_panel_key()
{
	if(GAME->get_game_type() == NUVIE_GAME_U6 && !GAME->is_new_style() && !GAME->get_converse()->running())
		GAME->get_keybinder()->handle_wrong_key_pressed();
}

static bool u6_party_page() // (04C0 = 0x91)
{
	return GAME->get_game_type() == NUVIE_GAME_U6 && !GAME->is_new_style() && !GAME->get_converse()->running()
	       && VIEW_MANAGER->u6_logical_view() == (View *)VIEW_MANAGER->get_party_view();
}

// + / - on the party list (416-425): 0x94 with 07CC < 8E50 - 5 / 0x93 with 07CC != 0 scroll it, else no key of the page's
static bool u6_party_page_scroll(int step)
{
	if(!u6_party_page())
		return false;
	const int row = VIEW_MANAGER->get_party_view()->u6_row_offset();
	if(step > 0 ? row < (int)PARTY->get_party_size() - 5 : row != 0)
		EVENT->u6_raw_panel(step > 0 ? 0x94 : 0x93);
	else
		u6_wrong_panel_key();
	return true;
}

void ActionInventory(int const *params)
{
	if(EVENT->is_looking_at_spellbook())
	{
		EVENT->cancelAction();
		return;
	}
	if(EVENT->using_control_cheat() || params[0] == 0)
		return;
	if(PARTY->get_party_size() >= params[0])
	{
		// [U6 orig] plan 109i-42 §249 (S14 step 6): 0x16399 (384-433) - in the inventory (0x92), actor (0x90) and party
		// (0x91) panels, ds:098B 0 (no conversation, 20AD3:85 / 223), the F-key 0x13B + i (i < the party count) writes
		// B6B3 = i, a roster index (a cancelled Attack's 04A7 then reads it as a record: an original bug)
		if(GAME->get_game_type() == NUVIE_GAME_U6 && !GAME->is_new_style() && !GAME->get_converse()->running())
		{
			View *cur = VIEW_MANAGER->get_current_view();
			if(cur && (cur == (View *)VIEW_MANAGER->get_inventory_view() || cur == (View *)VIEW_MANAGER->get_party_view()
			           || cur == (View *)VIEW_MANAGER->get_actor_view()))
				EVENT->u6_pick_rec = params[0] - 1;
		}
		// [U6 orig] 0x16EDA: a member key on idle stats returns 0x90 at any focus.
		if(params[0] > 0 && EVENT->u6_idle_stats())
		{
			EVENT->u6_raw_panel(0x90);
			return;
		}
		if(!GAME->is_new_style())
		{
			VIEW_MANAGER->set_inventory_mode();
			INVENTORY_VIEW->set_party_member(params[0] -1);
			if(GAME->get_game_type() == NUVIE_GAME_U6)
				VIEW_MANAGER->u6_set_033a(); // [U6 orig] plan 109 §513 2b-2: 0x17154 -> 0x171C3, always (the same member too)
		}
		else
		{
			VIEW_MANAGER->open_container_view(PARTY->get_actor(params[0] -1));
		}
	}
	else
		u6_wrong_panel_key(); // (0x13B + i, i >= 8E50)
}

void ActionPartyView(int const *params)
{
	if(EVENT->using_control_cheat())
		return;
	if(u6_party_page())
		u6_wrong_panel_key();
	else
		VIEW_MANAGER->set_party_mode();
}

/* [U6 orig] plan 109i-42 §255 (S14 step 7): the keyboard 0x16399 reads '*' and +/- in the inventory (0x92) and actor (0x90)
 * panels only, with ds:098B 0 (no conversation, 20AD3:85) - whether the current view is one of those for a U6 classic game */
static bool u6_b6b3_panel_key()
{
	if(GAME->get_game_type() != NUVIE_GAME_U6 || GAME->is_new_style() || GAME->get_converse()->running())
		return false;
	View *cur = VIEW_MANAGER->get_current_view();
	return cur && (cur == (View *)VIEW_MANAGER->get_inventory_view() || cur == (View *)VIEW_MANAGER->get_actor_view());
}

/* [U6 orig] plan 131 U13: 0x17178 / 0x1715C with ds:04B3 past the roster (someone has just died, Armageddon): '+' nothing, '-' one down
 * (not from the party list: u6_party_page_scroll has had its say) - true: done */
static bool u6_oob_member(int d)
{
	if(VIEW_MANAGER->u6_oob < 0 || !u6_b6b3_panel_key() || INVENTORY_VIEW->is_picking_pocket())
		return false;
	View *v = VIEW_MANAGER->u6_logical_view();
	if(v != (View *)INVENTORY_VIEW && v != (View *)ACTOR_VIEW)
		return false;
	if(d < 0 && VIEW_MANAGER->u6_oob > 0)
	{
		EVENT->u6_pick_rec = -1;
		VIEW_MANAGER->u6_oob_step(v);
	}
	return true;
}

void ActionNextPartyMember(int const *params)
{
	if(EVENT->using_control_cheat())
		return;
	if(u6_party_page_scroll(1) || u6_oob_member(1))
		return;
	if(!GAME->is_new_style())
	{
		if(VIEW_MANAGER->get_current_view() == ACTOR_VIEW)
		{
			uint8 party_num = ACTOR_VIEW->get_party_member_num();
			if(PARTY->get_party_size() >= party_num+2)
			{
				// [U6 orig] §255: 0x99 -> 0x17178: 04B3 < 8E50 - 1 -> 04B3 + 1, 033A = 1, B6B3 = FFFF (0x1716F); at the end nothing
				if(u6_b6b3_panel_key())
					EVENT->u6_pick_rec = -1;
				VIEW_MANAGER->u6_set_033a(); // [U6 orig] plan 109 §513 2b-2: 0x17178's 033A
				ACTOR_VIEW->set_party_member(party_num+1);
			}
		}
		else if(!INVENTORY_VIEW->is_picking_pocket())
		{
			uint8 party_num = INVENTORY_VIEW->get_party_member_num();
			if(PARTY->get_party_size() >= party_num+2 && u6_b6b3_panel_key())
				EVENT->u6_pick_rec = -1; // [U6 orig] §255: as above (the bounds test, whatever nuvie's member change does)
			if(PARTY->get_party_size() >= party_num+2)
				VIEW_MANAGER->u6_set_033a(); // [U6 orig] plan 109 §513 2b-2: 0x17178's 033A
			if(PARTY->get_party_size() >= party_num+2
			   && INVENTORY_VIEW->set_party_member(party_num+1))
				VIEW_MANAGER->set_inventory_mode();
		}
	}
}

void ActionPreviousPartyMember(int const *params)
{
	if(EVENT->using_control_cheat())
		return;
	if(u6_party_page_scroll(-1) || u6_oob_member(-1))
		return;
	if(!GAME->is_new_style())
	{
		if(VIEW_MANAGER->get_current_view() == ACTOR_VIEW)
		{
			uint8 party_num = ACTOR_VIEW->get_party_member_num();
			if(party_num >= 1)
			{
				// [U6 orig] §255: 0x9A -> 0x1715C: 04B3 > 0 -> 04B3 - 1, 033A = 1, B6B3 = FFFF (0x1716F); at 0 nothing
				if(u6_b6b3_panel_key())
					EVENT->u6_pick_rec = -1;
				VIEW_MANAGER->u6_set_033a(); // [U6 orig] plan 109 §513 2b-2: 0x1715C's 033A
				ACTOR_VIEW->set_party_member(party_num-1);
			}
		}
		else if(!INVENTORY_VIEW->is_picking_pocket())
		{
			uint8 party_num = INVENTORY_VIEW->get_party_member_num();
			if(party_num >= 1 && u6_b6b3_panel_key())
				EVENT->u6_pick_rec = -1; // [U6 orig] §255: as above
			if(party_num >= 1)
				VIEW_MANAGER->u6_set_033a(); // [U6 orig] plan 109 §513 2b-2: 0x1715C's 033A
			if(party_num >= 1 && INVENTORY_VIEW->set_party_member(party_num-1))
				VIEW_MANAGER->set_inventory_mode();
		}
	}
}

void ActionHome(int const *params)
{
	if(EVENT->using_control_cheat())
		return;
	if(!GAME->is_new_style())
	{
		if(VIEW_MANAGER->get_current_view() == ACTOR_VIEW)
			ACTOR_VIEW->set_party_member(0);
		else if(!INVENTORY_VIEW->is_picking_pocket() && INVENTORY_VIEW->set_party_member(0))
			VIEW_MANAGER->set_inventory_mode();
	}
}

void ActionEnd(int const *params)
{
	if(EVENT->using_control_cheat())
		return;
	if(!GAME->is_new_style())
	{
		uint8 mem_num = PARTY->get_party_size() - 1;
		if(VIEW_MANAGER->get_current_view() == ACTOR_VIEW)
			ACTOR_VIEW->set_party_member(mem_num);
		else if(!INVENTORY_VIEW->is_picking_pocket())
		{
			if(VIEW_MANAGER->get_current_view() != INVENTORY_VIEW)
				VIEW_MANAGER->set_inventory_mode();
			if(INVENTORY_VIEW->set_party_member(mem_num))
				VIEW_MANAGER->set_inventory_mode();
		}
	}
}

void ActionToggleView(int const *params)
{
	if(!GAME->is_new_style())
	{
		// [U6 orig] plan 109i-42 §255: '*' (0x16399:384-402) in the actor (0x90) or inventory (0x92) panel - the steal's
		// panel 0x92 (24235:58) too - writes B6B3 = FFFF (nuvie does not switch a pickpocket's view: recorded)
		if(u6_b6b3_panel_key())
			EVENT->u6_pick_rec = -1;
		if(VIEW_MANAGER->get_current_view() == ACTOR_VIEW)
			ACTOR_VIEW->open_inventory();
		else if(VIEW_MANAGER->get_current_view() == INVENTORY_VIEW && !INVENTORY_VIEW->is_picking_pocket())
			VIEW_MANAGER->set_actor_mode(true);
		else if(u6_party_page())
			u6_wrong_panel_key(); // ('*' is no key of the party list's)
	}
}

void ActionSoloMode(int const *params)
{
	if(params[0] == 0)
	{
		if(PLAYER->in_party_mode())
			EVENT->solo_mode(0);
		else
		{
			uint8 party_size = PARTY->get_party_size() - 1;
			sint8 new_mem_num = PARTY->get_member_num(PLAYER->get_actor()) + 1;
			if(new_mem_num > party_size)
			{
				if(!EVENT->party_mode())
					EVENT->solo_mode(0); // failed so start over again
			}
			else
				EVENT->solo_mode((uint32)new_mem_num);
		}
		return;
	}
	if(EVENT->get_mode() == INPUT_MODE)
		EVENT->select_party_member(params[0] -1);
	// [U6 orig] U6: the solo key 0x13C64 tests unfit, then aboard (0x13F8F), then combat - all in Event::solo_mode
	// (plan 109i-42 §210)
	else if(PLAYER->is_in_vehicle() && GAME->get_game_type() != NUVIE_GAME_U6)
		EVENT->display_not_aboard_vehicle();
	else
		EVENT->solo_mode(params[0] - 1);
}

void ActionPartyMode(int const *params)
{
	// [U6 orig] plan 109 S14d: '0' reaches the key loop's party command (0x13E5D-0x13E84) with the idle map cursor or
	// the inventory focus too (0x16399:357 takes only 0x31.. with 0492 1)
	if(EVENT->get_mode() == MOVE_MODE || (GAME->get_game_type() == NUVIE_GAME_U6 && !GAME->is_new_style() && EVENT->get_mode() == EQUIP_MODE))
		EVENT->party_mode();
	else
		EVENT->cancelAction();
}

void ActionSaveDialog(int const *params)
{
	EVENT->saveDialog();
}

void ActionLoadLatestSave(int const *params)
{
	// [U6 orig] plan 109 §513 PB-4b-5c-5b-15: Ctrl-R is a command of the command loop only (0x140B6, 0x14358); a command's read returns
	// it and the command ends. (A load there would leave the command its deleted objects.)
	if(GAME->get_game_type() == NUVIE_GAME_U6)
	{
		const EventMode mode = EVENT->get_mode(); // (EQUIP_MODE: an idle focus, ended first, as saveDialog)
		if(mode != MOVE_MODE)
			EVENT->cancelAction();
		if((mode != MOVE_MODE && mode != EQUIP_MODE) || EVENT->get_mode() != MOVE_MODE)
			return;
	}
	EVENT->close_gumps();
	SaveManager *save_manager = GAME->get_save_manager();
	GAME->get_scroll()->display_string("Load game!\n");
	save_manager->load_latest_save();
}

void ActionQuickSave(int const *params)
{
	GAME->get_save_manager()->quick_save(params[0], QUICK_SAVE);
}

void ActionQuickLoad(int const *params)
{
	GAME->get_save_manager()->quick_save(params[0], QUICK_LOAD);
}

void ActionQuitDialog(int const *params)
{
	if(!EVENT) // intro or used view ending command line
		{} // FIXME need way to quit
	else
		EVENT->quitDialog();
}

void ActionQuitNODialog(int const *params)
{
	GAME->quit();
}

void ActionGameMenuDialog(int const *params)
{
	EVENT->gameMenuDialog();
}

void ActionToggleFullscreen(int const *params)
{
	if(!GAME->get_screen()->toggle_fullscreen())
		new TextEffect("Couldn't toggle fullscreen");
	else
		GAME->get_gui()->force_full_redraw();
}

void ActionToggleCursor(int const *params)
{
	if(EVENT->u6_hidden_attack_key(true))
		return;
	if(!GAME->is_new_style())
	{
		// [U6 orig] plan 109i-42 §220a: with no command and no cursor (MOVE_MODE; ds:0492 == 0, 0x16D89) TAB goes to the
		// inventory only when it is shown (04C0 == 0x92); else to the map cursor (0492 = 1). Keyed on the mode: a
		// cancelled inventory focus leaves select_from_inventory set (endAction)
		if(GAME->get_game_type() == NUVIE_GAME_U6 && EVENT->get_mode() == MOVE_MODE
		   && VIEW_MANAGER->get_current_view() != INVENTORY_VIEW)
		{
			EVENT->u6_idle_map_cursor();
			return;
		}
		if(GAME->get_game_type() == NUVIE_GAME_U6 && EVENT->get_mode() == MOVE_MODE)
		{
			EVENT->get_input()->select_from_inventory = false; // a stale flag from a cancelled inventory focus
			EVENT->moveCursorToInventory();
			if(EVENT->u6_focus2()) EVENT->u6_panel_pixel(); // 0x16DB0: 0x16125(1)
			// [U6 orig] 0x16DA6-0x16DD6: only TAB from focus 0 seeds 5,5 / range 7 / 0497 = 1,
			// after opening the inventory focus. newAction(EQUIP_MODE) drops the old cell.
			PortraitView *portrait = VIEW_MANAGER->get_portrait_view();
			if(EVENT->get_mode() == EQUIP_MODE && !VIEW_MANAGER->gumps_are_active()
			   && !(portrait && portrait->get_waiting()) && VIEW_MANAGER->u6_logical_view() == INVENTORY_VIEW
			   && GAME->get_gui()->get_focused_widget() == INVENTORY_VIEW)
				EVENT->u6_seed_cell();
			return;
		}
		if(EVENT->get_input()->select_from_inventory == false)
		{
			// [U6 orig] plan 109i-42 §219y: TAB from the map focus (0x16979, ds:0492 1 -> 2) shows the inventory panel,
			// when it is not already shown (04C0 != 0x92), on party slot 0 aboard (2C54 == 8E50) or the selected
			// member (04B3 = 2C54), then the refresh 0x13A67 (the solo clamp, View::set_party_member). An inventory
			// panel already shown keeps its member. nuvie's set_show_cursor kept the previous view's member.
			bool u6 = GAME->get_game_type() == NUVIE_GAME_U6;
			bool was_inventory = VIEW_MANAGER->get_current_view() == INVENTORY_VIEW;
			EVENT->moveCursorToInventory();
			if(u6 && !was_inventory && EVENT->get_input()->select_from_inventory
			   && !EVENT->using_control_cheat() && VIEW_MANAGER->get_current_view() == INVENTORY_VIEW)
			{
				sint8 slot = PLAYER->u6_aboard() ? 0 : PLAYER->u6_selected_slot();
				if(slot >= 0)
					INVENTORY_VIEW->set_party_member((uint8)slot);
			}
			if(EVENT->u6_focus2()) EVENT->u6_panel_pixel(); // [U6 orig] 0x169C1: 0x16125(1)
		}
		else // cursor is on inventory
			EVENT->moveCursorToMapWindow(true);
	}
	else
	{
		Actor *actor;
		if(PLAYER->is_in_vehicle())
			actor = PARTY->get_actor(0);
		else
			actor = PLAYER->get_actor();
		VIEW_MANAGER->open_container_view(actor);
	}
}

void ActionToggleCombatStrategy(int const *params)
{
	if(!GAME->is_new_style() && VIEW_MANAGER->get_current_view() == INVENTORY_VIEW)
		INVENTORY_VIEW->simulate_CB_callback();
}

void ActionToggleFps(int const *params)
{
	if(EVENT)
		EVENT->toggleFpsDisplay();
}

void ActionToggleAudio(int const *params)
{
	bool audio = !GAME->get_sound_manager()->get_audio_setting();
	GAME->get_sound_manager()->set_audio_enabled(audio);
	new TextEffect(audio ? "Audio enabled" : "Audio disabled");
}

void ActionToggleMusic(int const *params)
{
	bool music = !GAME->get_sound_manager()->is_music_enabled();
	GAME->get_sound_manager()->set_music_enabled(music);
	new TextEffect(music ? "Music enabled" : "Music disabled");
}

void ActionToggleSFX(int const *params)
{
	bool sfx = !GAME->get_sound_manager()->is_sfx_enabled();
	GAME->get_sound_manager()->set_sfx_enabled(sfx);
	new TextEffect(sfx ? "Sfx enabled" : "Sfx disabled");
}

/* [U6 orig] game.exe's command loop 0x13C64, second key table 0x140B6 (plan 88). Both keys are commands of the
 * prompt and end at 0x145DD, which prints the prompt "\n%s:\n%>"; elsewhere they are a wrong key. */
static bool u6_at_command_prompt()
{
	if(EVENT == NULL)
		return false;
	if(EVENT->get_mode() != MOVE_MODE && !EVENT->u6_idle_party()
	   && !(EVENT->get_mode() == EQUIP_MODE && !GAME->is_new_style())) // (plan 113a: an idle focus returns them: 0x16399 -> 0x13C64)
	{
		GAME->get_keybinder()->handle_wrong_key_pressed();
		return false;
	}
	return true;
}

/* [U6 orig] Ctrl-Z 0x14435-0x14476: all sound ([2C72], music and sound effects) off, the song stopped (0x3773A(0)),
 * "Sound off"; or on, a song for the place started (0x377C8), "Sound on". */
void ActionU6SoundToggle(int const *params)
{
	if(!u6_at_command_prompt())
		return;
	SoundManager *sm = GAME->get_sound_manager();
	bool audio = !sm->get_audio_setting();
	// [U6 orig] plan 109i-42 §274: off -> 091A(0) first (0x1443F); on -> 2C72 = 1, then 09A8 (0x14462)
	if(!audio && U6ObjListBridge::get()->active())
		U6ObjListBridge::get()->song_request(0);
	sm->set_audio_enabled(audio);
	if(audio && U6ObjListBridge::get()->active())
		U6ObjListBridge::get()->music_select();
	MsgScroll *scroll = GAME->get_scroll();
	scroll->display_string(audio ? "Sound on\n" : "Sound off\n");
	scroll->command_prompt();
}

/* [U6 orig] Ctrl-V 0x144BC-0x144CB: "Version 4.5". */
void ActionU6Version(int const *params)
{
	if(!u6_at_command_prompt())
		return;
	MsgScroll *scroll = GAME->get_scroll();
	scroll->display_string("Version 4.5\n");
	scroll->command_prompt();
}

/* [U6 orig] plan 113a: Ctrl-E / Ctrl-Q / Alt-X 0x1412A, Ctrl-S 0x1430E, Ctrl-R 0x14358 - Y / N in the message window. */
void ActionU6Exit(int const *params)
{
	if(u6_at_command_prompt())
		EVENT->u6_key_question(0x05);
}

void ActionU6Save(int const *params)
{
	if(!u6_at_command_prompt())
		return;
	if(EVENT->using_control_cheat()) // (nuvie's cheat: as its quick save)
	{
		GAME->get_scroll()->message(" Can't save while using control cheat\n\n");
		return;
	}
	EVENT->u6_raw_code(0xAA); // 0x13CBD: 0x13 -> 0xAA
}

void ActionU6Restore(int const *params)
{
	if(u6_at_command_prompt())
		EVENT->u6_key_question(0x12);
}

/* [U6 orig] Ctrl-H 0x14479-0x144B1: ds:04A1 (1 at the start, not saved) turned; "Help on!" / "Help off!". Its one reader is
 * 0x17C42: the colour of a word after '@' as it is printed. */
void ActionU6Help(int const *params)
{
	if(!u6_at_command_prompt())
		return;
	MsgScroll *scroll = GAME->get_scroll();
	const bool on = !scroll->get_keyword_highlight();
	scroll->set_keyword_highlight(on);
	scroll->display_string(on ? "Help on!\n" : "Help off!\n");
	scroll->command_prompt();
}

/* [U6 orig] Alt-P 0x144B4 -> 0x11426: the VGA palette written again, no text; the loop's prompt. */
void ActionU6Palette(int const *params)
{
	if(!u6_at_command_prompt())
		return;
	GAME->get_gui()->force_full_redraw();
	GAME->get_scroll()->command_prompt();
}

void ActionToggleOriginalStyleCommandBar(int const *params)
{
	if(Game::get_game()->is_orig_style())
		return;
	CommandBar *cb = GAME->get_command_bar();
	Configuration *config = GAME->get_config();
	bool hide = cb->Status() == WIDGET_VISIBLE;
	if(hide) {
		cb->Hide();
		GAME->get_screen()->clear(cb->X(), cb->Y(), cb->W(), cb->H(), NULL); // can be over null background so need to not leave corruption
		GAME->get_screen()->update(cb->X(), cb->Y(), cb->W(), cb->H());
	} else {
		cb->Show();
	}
	config->set(config_get_game_key(config) + "/show_orig_style_cb", !hide);
	config->write();
}

void ActionDoAction(int const *params)
{
	if(!EVENT->u6_hidden_attack_key(false))
		EVENT->doAction();
}

void ActionCancelAction(int const *params)
{
	EVENT->cancelAction();
}

void ActionMsgScrollUP(int const *params)
{
	if(!GAME->is_new_style())
		GAME->get_scroll()->page_up();
	else
		GAME->get_scroll()->move_scroll_up();
}

void ActionMsgScrollDown(int const *params)
{
	if(!GAME->is_new_style())
		GAME->get_scroll()->page_down();
	else
		GAME->get_scroll()->move_scroll_down();
}

void ActionShowKeys(int const *params)
{
	GAME->get_keybinder()->ShowKeys();
}

void ActionDecreaseDebug(int const *params)
{
	DEBUG(0,LEVEL_EMERGENCY,"!!decrease!!\n");
}
void ActionIncreaseDebug(int const *params)
{
	DEBUG(0,LEVEL_EMERGENCY,"!!increase!!\n");
}

void ActionCloseGumps(int const *params)
{
	EVENT->close_gumps();
}

void ActionUseItem(int const *params)
{
	if(EVENT->get_mode() != MOVE_MODE && EVENT->get_mode() !=EQUIP_MODE)
		return;
	uint16 obj_n = params[0] > 0 ? params[0] : 0;
#if 0 // need to increase c_maxparams to 5 to use this many parameters
	uint8 qual = params[1] > 0 ? params[1] : 0;
	bool match_qual = params[2] == 1 ? true: false;
	uint8 frame_n = params[3] > 0 ? params[3] : 0;
	bool match_frame_n = params[4] == 1 ? true: false;
#else
	uint8 qual = 0;
	bool match_qual = false;
	uint8 frame_n = 0;
	bool match_frame_n = false;
#endif

	// try player first
	Obj *obj = PLAYER->get_actor()->inventory_get_object(obj_n, qual, match_qual, frame_n, match_frame_n);
	if(!obj && !EVENT->using_control_cheat())
		obj =  PARTY->get_obj(obj_n, qual, match_qual, frame_n, match_frame_n);
	if(obj)
	{
		GAME->get_scroll()->display_string("Use-", MSGSCROLL_NO_MAP_DISPLAY);
		EVENT->set_mode(USE_MODE);
		EVENT->use(obj);
	}
	// printf("ActionUseItem obj_n = %d, qual = %d, match_qual = %s, frame_n = %d, match_frame_n = %s\n", obj_n, qual, match_qual ? "true": "false", frame_n, match_frame_n ? "true": "false");
}

void ActionShowEggs(int const *params)
{
	bool show_eggs = !GAME->get_obj_manager()->is_showing_eggs();
	GAME->get_obj_manager()->set_show_eggs(show_eggs);
	GAME->get_egg_manager()->set_egg_visibility(show_eggs);
	new TextEffect(show_eggs ? "Showing eggs" : "Eggs invisible");
}

void ActionToggleHackmove(int const *params)
{
	bool hackmove = !GAME->using_hackmove();
	GAME->set_hackmove(hackmove);
	new TextEffect(hackmove ? "Hack move enabled" : "Hack move disabled");
}

void ActionToggleEggSpawn(int const *params)
{
	EggManager *egg_manager= GAME->get_obj_manager()->get_egg_manager();
	bool spawning = !egg_manager->is_spawning_actors();
	egg_manager->set_spawning_actors(spawning);
	new TextEffect(spawning ? "Will spawn actors" : "Won't spawn actors");
}

void ActionToggleUnlimitedCasting(int const *params)
{
	bool unlimited = !GAME->has_unlimited_casting();
	GAME->set_unlimited_casting(unlimited);
	new TextEffect(unlimited ? "Unlimited casting" : "Normal casting");
}

void ActionToggleNoDarkness(int const *params)
{
	bool no_darkness = GAME->get_screen()->toggle_darkness_cheat();
	new TextEffect(no_darkness ? "No more darkness" : "Normal lighting");
}

void ActionTogglePickpocket(int const *params)
{
	bool pickpocket = (EVENT->using_pickpocket_cheat = !EVENT->using_pickpocket_cheat);
	new TextEffect(pickpocket ? "Pickpocket mode" : "Pickpocket disabled");
}

void ActionToggleGodMode(int const *params)
{
	bool god_mode = GAME->toggle_god_mode();
	new TextEffect(god_mode ? "God mode enabled" : "God mode disabled");
}

void ActionToggleEthereal(int const *params)
{
	bool ethereal = !GAME->is_ethereal();
	GAME->set_ethereal(ethereal);
	PARTY->set_ethereal(ethereal);
	new TextEffect(ethereal ? "Ethereal movement" : "Normal movement");
}

void ActionToggleX_Ray(int const *params)
{
	bool x_ray = MAP_WINDOW->get_x_ray_view() <= X_RAY_OFF;
	MAP_WINDOW->set_x_ray_view(x_ray ? X_RAY_CHEAT_ON: X_RAY_OFF, true);
	new TextEffect(x_ray ? "X-ray mode" : "X-ray mode off");
}

void ActionHealParty(int const *params)
{
	PARTY->heal();
	PARTY->cure();
	new TextEffect("Party healed");
}

void ActionTeleportToCursor(int const *params)
{
	MAP_WINDOW->teleport_to_cursor();
}

void ActionToggleCheats(int const *params)
{
	bool cheats = !GAME->are_cheats_enabled();
	GAME->set_cheats_enabled(cheats);
	new TextEffect(cheats ? "Cheats enabled" : "Cheats disabled");

	if(GAME->is_ethereal()) // doesn't change the bool's value
		PARTY->set_ethereal(cheats);
	if(GAME->get_obj_manager()->is_showing_eggs())
		GAME->get_egg_manager()->set_egg_visibility(cheats);

	X_RayType xray = MAP_WINDOW->get_x_ray_view();
	if(xray == X_RAY_CHEAT_OFF)
		MAP_WINDOW->set_x_ray_view(X_RAY_CHEAT_ON);
	else if(xray == X_RAY_CHEAT_ON)
		MAP_WINDOW->set_x_ray_view(X_RAY_CHEAT_OFF);
}

void ActionDoNothing(int const *params)
{
}
