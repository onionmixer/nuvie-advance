/*
 *  Party.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Sun Mar 23 2003.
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
#include "NuvieIO.h"
#include "Game.h"
#include "EggManager.h"
#include "Converse.h"
#include "TimedEvent.h"
#include "Configuration.h"
#include "ActorManager.h"
#include "SoundManager.h"
#include "ViewManager.h"
#include "Player.h"
#include "Map.h"
#include "TileManager.h"
#include "MapWindow.h"
#include "U6UseCode.h"
#include "CommandBar.h"
#include "PartyPathFinder.h"
#include "Party.h"
#include "U6ObjListBridge.h"
#include <set>
#include "Script.h"
#include "View.h"
#include "Objlist.h"
#include "Event.h"

Party::Party(Configuration *cfg)
{
 config = cfg;
 game = NULL;
 actor_manager = NULL;
 map = NULL;
 pathfinder = NULL;
 rest_campfire = NULL;
 rest_campfire_token = 0;

 formation = PARTY_FORM_STANDARD;
 num_in_party = 0;
 memset(u6_roster_raw, 0, sizeof(u6_roster_raw)); // plan 109 S15a
 memset(u6_names_raw, 0, sizeof(u6_names_raw)); // plan 109 S15a-2
 prev_leader_x = prev_leader_y = 0;
 defer_removing_dead_members = false;
 autowalk = false;
 in_vehicle = false;
 in_combat_mode = false;
 u6_saved_wt = 0;
 lightsources = 0;

 memset(&member, 0, sizeof member );
}

Party::~Party()
{
	if(pathfinder)
		delete pathfinder;
}

bool Party::init(Game *g, ActorManager *am)
{
 std::string formation_string;

 game = g;
 actor_manager = am;
 map = g->get_game_map();
 if(!pathfinder)
   pathfinder = new PartyPathFinder(this);

 autowalk=false;
 in_vehicle = false;

 config->value("config/general/party_formation", formation_string, "");
 if(formation_string == "row")
   formation = PARTY_FORM_ROW;
 else if(formation_string == "column")
   formation = PARTY_FORM_COLUMN;
 else if(formation_string == "delta")
   formation = PARTY_FORM_DELTA;
 else
   formation = PARTY_FORM_STANDARD;

 config->value("config/audio/combat_changes_music", combat_changes_music, true);
 config->value("config/audio/vehicles_change_music", vehicles_change_music, true);

 return true;
}

bool Party::load(NuvieIO *objlist)
{
 uint8 actor_num;
 uint16 i;

 autowalk = false;
 in_vehicle = false;

 objlist->seek(OBJLIST_OFFSET_NUM_IN_PARTY);
 num_in_party = objlist->read1();
 u6_dead_kept.clear(); u6_pulled = -1;


 objlist->seek(OBJLIST_OFFSET_PARTY_NAMES);
 objlist->readToBuf((unsigned char *)u6_names_raw, 16 * 14); // [U6 orig] plan 109 S15a-2: 0x14A6A reads the 224 bytes
 for(i=0;i<num_in_party && i<16;i++)
  {
   memcpy(member[i].name, u6_names_raw + i * 14, PARTY_NAME_MAX_LENGTH + 1); // read in Player name.
   member[i].name[PARTY_NAME_MAX_LENGTH] = '\0';
  }
 objlist->seek(OBJLIST_OFFSET_PARTY_ROSTER);
 for(i=0;i<16;i++)
   u6_roster_raw[i] = objlist->read1(); // [U6 orig] plan 109 S15a: 0x14A6A reads the whole block
 for(i=0;i<num_in_party && i>=16;i++) // plan 112t: until the model is there (u6_past_refresh)
   member[i].actor = actor_manager->get_actor(u6_roster_raw[i]);
 for(i=0;i<num_in_party && i<16;i++)
  {
   actor_num = u6_roster_raw[i];
   member[i].actor = actor_manager->get_actor(actor_num);
   // [U6 orig] an original-image load (0x14A6A) keeps the saved worktype bytes, without set_worktype's side effects
   // (plan 109i-42 ds2CC4 residual b: the start load runs no 0x2B1AC to put them back); nuvie-format loads write WT 1
   {
    // [U6 orig] plan 109 §375: 0x14A6A reads the status block (ds:9FAB) as it is - no 0x80, no alignment write for a
    // roster member (a member twice in the roster left once keeps its copy unflagged, §373); set_in_party's other
    // effects stay, the loaded byte (and the alignment it carries) comes back
    const uint8 st = member[i].actor->get_status_flags();
    member[i].actor->set_in_party(true, game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->loading_original());
    if(game->get_game_type() == NUVIE_GAME_U6)
      member[i].actor->u6_set_status_byte(st);
    // plan 109 §377: a dead actor the saved roster holds stays there (0x14A6A reads the roster as it is)
    if(game->get_game_type() == NUVIE_GAME_U6 && i != 0 && (st & ACTOR_STATUS_DEAD))
      u6_dead_kept.insert(actor_num);
   }
   //member[i].inactive = false; // false unless actor is asleep, or paralyzed (is_immobile)
  }

 objlist->seek(OBJLIST_OFFSET_U6_COMBAT_MODE); // combat mode flag. NOTE! this offset is probably U6 specifix FIXME
 in_combat_mode = (bool)objlist->read1();
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   {
    objlist->seek(OBJLIST_OFFSET_U6_SAVED_WORKTYPE); // [U6 orig] ds:2CC4 (0x14A6A); load 0x149D7 rewrites it at once (0x2B1AC / 0x2B0B8)
    u6_saved_wt = objlist->read1();
   }

 MapCoord leader_loc = get_leader_location(); // previous leader location
 prev_leader_x = leader_loc.x;
 prev_leader_y = leader_loc.y;

 reform_party();

 autowalk=false;
   
 uint8 loaded_actor = 0; bool loaded_aboard = false;
 bool original_selection = game->get_game_type() == NUVIE_GAME_U6 &&
   U6ObjListBridge::get()->original_load_actor(objlist, loaded_actor, loaded_aboard);
 if(original_selection ? loaded_aboard : actor_manager->get_actor(ACTOR_VEHICLE_ID_N)->get_worktype() == ACTOR_WT_PLAYER)
  {
   if(original_selection) u6_set_in_vehicle_raw(true); // passive load: no combat/WT rewrite
   else set_in_vehicle(true);
   hide();
  }

 for(int i=0;i<PARTY_MAX_MEMBERS;i++)
 {
	 clear_combat_target(i);
 }

 update_light_sources();
 update_music();

 return true;
}

bool Party::save(NuvieIO *objlist)
{
 uint16 i;

 objlist->seek(OBJLIST_OFFSET_NUM_IN_PARTY);
 objlist->write1(num_in_party);


 objlist->seek(OBJLIST_OFFSET_PARTY_NAMES);
 objlist->writeBuf((unsigned char *)u6_names_raw, 16 * 14); // [U6 orig] plan 109 S15a-2: 0x14EDF writes the 224 bytes

 objlist->seek(OBJLIST_OFFSET_PARTY_ROSTER);
 u6_raw_sync();
 for(i=0;i<16;i++)
   objlist->write1(u6_roster_raw[i]); // [U6 orig] plan 109 S15a: 0x14EDF writes the 16 bytes as they are

 objlist->seek(OBJLIST_OFFSET_U6_COMBAT_MODE); // combat mode flag. NOTE! this offset is probably U6 specifix FIXME
 objlist->write1((uint8)in_combat_mode);
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   {
    objlist->seek(OBJLIST_OFFSET_U6_SAVED_WORKTYPE); // [U6 orig] ds:2CC4 (0x14EDF)
    objlist->write1(u6_saved_wt);
   }

 return true;
}

bool Party::add_actor(Actor *actor)
{
 U6ObjListBridge::get()->code_run(U6RefCode::H_FILES); // plan 112t: 0x1EF66 > 0x1ED50
 Converse *converse = game->get_converse();

 if(num_in_party < PARTY_MAX_MEMBERS - 1)
   {
    // [U6 orig] plan 113l L5: past the 16th 0x1EF66's bytes one after another (roster_append): the worktype and the combat mode there
    const bool past = num_in_party >= 16 && U6ObjListBridge::get()->active();
    actor->set_in_party(true, past);
    member[num_in_party].actor = actor;
    //member[num_in_party].inactive = false;
    const char *name = converse->npc_name(actor->id_n);
    if(!name)
        name = "";
    strncpy(member[num_in_party].name, name, PARTY_NAME_MAX_LENGTH + 1);
    member[num_in_party].name[PARTY_NAME_MAX_LENGTH] = '\0'; // make sure name is terminated
    member[num_in_party].combat_position = 0;
//    member[num_in_party].leader_x = member[0].actor->get_location().x;
//    member[num_in_party].leader_y = member[0].actor->get_location().y;

    num_in_party++;
    if(past)
      {
       u6_pulling = true;
       const bool ok = U6ObjListBridge::get()->roster_append(num_in_party - 1, actor->get_actor_num(), name);
       u6_pulling = false;
       if(ok) u6_members_read();
      }
    else
    u6_roster_raw[num_in_party - 1] = actor->get_actor_num(); // [U6 orig] plan 109 S15a: 0x1EF66 ds:3532[8E50] (the old [n])
    {   // [U6 orig] plan 109 S15a-2: 0x1EF66:18-24 - the name: strcpy if shorter than 14, else strncpy 13 (byte 13 kept)
        // The U6 name lookup follows 0x1ED50: scan from script byte 2 to NUL or a high-bit byte,
        // cap at 15 bytes, and set only NPC 110's third name byte to '.'. A script miss copies an empty name.
        const int at = (num_in_party - 1) * 14;
        char *d = u6_names_raw + at;
        size_t len = strlen(name);
        if(num_in_party > 16)
          ;                                              // (roster_append)
        else if(len < 14) memcpy(d, name, len + 1);
        else { memcpy(d, name, 13); }
    }
    reform_party();
    // [U6 orig] plan 109 §513 W6-1b-2b-1: 04B3 past the roster stays the same word - a join that reaches it makes it a member
    ViewManager *vm = game->get_view_manager();
    if(vm && game->get_game_type() == NUVIE_GAME_U6 && vm->u6_oob >= 0 && vm->u6_oob < num_in_party)
      {
       const int n = vm->u6_oob;
       View *lv = vm->u6_logical_view() ? vm->u6_logical_view() : vm->get_current_view();
       vm->u6_oob_clear("a join reached it");
       if(lv) { lv->u6_set_solo_clamp_off(true); lv->set_party_member((uint8)n); lv->u6_set_solo_clamp_off(false); }
      }
    return true;
   }

 return false;
}

/* [U6 orig] plan 109 S15a-2: 0x3C20E strcpy(slot dst, slot src) - to the NUL included; the original reads on past the
 * block when there is none (nuvie stops at the block's end, logged) */
bool Party::u6_names_strcpy(int dst, int src)
{
 int d = dst * 14, s = src * 14;
 U6ObjListBridge *b = U6ObjListBridge::get();
 // plan 112t: behind the block are the DEX table and the rest of the data segment; plan 113l: a slot below 16 without a NUL runs into them too
 if(b->active() && (src >= 16 || memchr(u6_names_raw + s, 0, 16 * 14 - s) == NULL))
   {
    for(int c = 0; c < 0x1000 && b->active(); c++)
      {
       const int v = b->ds_get(0x3236 + s + c);
       if(v < 0) { b->stop("a party name is copied from a variable whose bytes are not known (not translated)"); return true; }
       b->ds_poke(0x3236 + d + c, v);
       if(v == 0) return true;
      }
    return true;
   }
 for(; s < 16 * 14 && d < 16 * 14; s++, d++)
   {
    u6_names_raw[d] = u6_names_raw[s];
    if(u6_names_raw[s] == '\0')
      return false;
   }
 DEBUG(0, LEVEL_WARNING, "Party: a party name without its NUL inside the block (slot %d)\n", src);
 return false;
}

/* [U6 orig] plan 112s: a monster made of an object record writes over ds:3533 + k: slot k is that actor from now on - its name (ds:3236)
 * stays, no status bit or worktype changes on either actor; a slot past the count is storage only */
void Party::u6_poke_roster(int k, uint8 a)
{
 if(u6_pulling) { u6_roster_raw[k] = a; return; }   // plan 113l: the members are made of the bytes after the pull
 u6_raw_sync();
 const bool sel = k < num_in_party && !game->get_player()->u6_aboard() && game->get_player()->u6_selected_slot() == k;   // (plan 113o: aboard 2C54 is the count, whatever slot names record 0)
 uint16 cx = 0, cy = 0;
 if(sel) game->get_map_window()->u6_effect_centre(cx, cy);
 u6_roster_raw[k] = a;
 if(k >= num_in_party)
   return;
 member[k].actor = actor_manager->get_actor(a);
 if(sel)
  {
   const sint8 slot = (sint8)k;
   game->get_player()->u6_select_raw(member[k].actor);
   game->get_player()->u6_sel_slot = slot;
   game->get_map_window()->u6_centre_override(true, cx, cy);   // ds:2C56 / 2C58 keep the old member's square until a selection or a step
  }
 u6_poked();
}

/* [U6 orig] plan 112t: ds:3236 + k as a plain byte */
void Party::u6_poke_name(int k, uint8 v)
{
 u6_names_raw[k] = (char)v;
 const int n = k / 14;
 if(n < num_in_party && !u6_pulling)
   {
    memcpy(member[n].name, u6_names_raw + n * 14, PARTY_NAME_MAX_LENGTH + 1);
    member[n].name[PARTY_NAME_MAX_LENGTH] = '\0';
   }
}

void Party::u6_board_raw()
{
 if(num_in_party < 16)
   {
    u6_roster_raw[num_in_party] = 0;
    memcpy(u6_names_raw + num_in_party * 14, u6_names_raw, 14);
    return;
   }
 if(!U6ObjListBridge::get()->active())
   return;
 u6_raw_sync();
 U6ObjListBridge::get()->board_raw(num_in_party); // plan 113o O2
 u6_past_refresh();
}

/* [U6 orig] plan 112t: with ds:8E50 past 16 every loop over the members reads on behind the roster: ds:3543, the worktype table's
 * pointer, then the records' words (3548..); the names behind the block: the DEX table (3316..) */
void Party::u6_past_refresh()
{
 U6ObjListBridge *b = U6ObjListBridge::get();
 if(num_in_party <= 16 || !b->active())
   return;
 for(int k = 16; k < num_in_party; k++)
   {
    const int a = b->ds_get(0x3533 + k);
    if(a < 0) { b->stop("a party member's number is read from a variable whose bytes are not known (not translated)"); return; }
    u6_roster_raw[k] = (uint8)a;
    member[k].actor = actor_manager->get_actor((uint8)a);
    for(int c = 0; c < PARTY_NAME_MAX_LENGTH + 1; c++)
      { const int v = b->ds_get(0x3236 + 14 * k + c); member[k].name[c] = v < 0 ? 0 : (char)v; }
    member[k].name[PARTY_NAME_MAX_LENGTH] = '\0';
   }
}

/* ... ds:8E50 = n (1..16; plan 112t: more, u6_past_refresh): the slots past the old count are what the roster and the name block hold */
void Party::u6_poke_count(uint8 n)
{
 u6_raw_sync();
 for(int k = num_in_party; k < n && k < 16; k++)
  {
   member[k].actor = actor_manager->get_actor(u6_roster_raw[k]);
   memcpy(member[k].name, u6_names_raw + k * 14, PARTY_NAME_MAX_LENGTH + 1);
   member[k].name[PARTY_NAME_MAX_LENGTH] = '\0';
   member[k].combat_position = 0;
   clear_combat_target(k);
  }
 for(int k = num_in_party < 16 ? 16 : num_in_party; k < n; k++)
   { member[k].combat_position = 0; clear_combat_target(k); }
 num_in_party = n;
 u6_past_refresh();
 u6_poked();
}

void Party::u6_poked()
{
 if(num_in_party <= 1)
   game->get_event()->u6_rest_guard_cancel();
 reform_party();
 update_light_sources();
 if(game->is_new_style())
   return;
 u6_refit_view();
}

// [U6 orig] plan 129: 0x2C2E5, 0x1F048 and Armageddon change 8E50 / the roster and leave ds:04B3 as it is - neither the solo slot (only
// 0x13A67 puts 2CC3 there, ViewManager::u6_panel_refresh) nor a slot below; past the roster the raw word is kept in u6_oob
void Party::u6_refit_view()
{
 ViewManager *vm = game->get_view_manager();
 View *cur = vm->get_current_view(), *lv = vm->u6_logical_view();
 const bool orig = game->get_game_type() == NUVIE_GAME_U6 && !game->is_new_style();
 if(lv == NULL)
   lv = cur;
 if(orig && lv && vm->u6_oob < 0 && lv->get_party_member_num() >= num_in_party)
   {
    Actor *a; std::string name, why;
    if(vm->u6_oob_panel(lv->get_party_member_num(), a, name, why))
      vm->u6_oob = lv->get_party_member_num();
   }
 ViewManager::U6OobCarry carry(vm); // (plan 109 §513 W6-1b-2b-1: nuvie's own refit, 04B3 past the roster kept)
 View *const v[2] = { cur, orig && lv != cur ? lv : NULL };
 for(int k = 0; k < 2; k++)
   if(v[k])
     {
      const uint8 n = v[k]->get_party_member_num();
      v[k]->u6_set_solo_clamp_off(orig);
      v[k]->set_party_member(n >= num_in_party ? num_in_party - 1 : n);
      v[k]->u6_set_solo_clamp_off(false);
     }
}

/* plan 109 S15a: the members are the authority for the first n roster bytes; a path that changed them without the
 * original's raw move is logged here (none expected) */
void Party::u6_raw_sync()
{
 u6_past_refresh();
 for(int k = 0; k < num_in_party && k < 16; k++)
   if(member[k].actor && u6_roster_raw[k] != member[k].actor->get_actor_num())
     {
      DEBUG(0, LEVEL_WARNING, "Party: raw roster[%d] %d != member %d\n", k, u6_roster_raw[k], member[k].actor->get_actor_num());
      if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST raw roster differs: slot %d raw %d member %d\n", k, u6_roster_raw[k], member[k].actor->get_actor_num());
      u6_roster_raw[k] = member[k].actor->get_actor_num();
     }
}


void Party::u6_members_read()
{
 for(int k = 0; k < num_in_party && k < 16; k++)
  {
   member[k].actor = actor_manager->get_actor(u6_roster_raw[k]);
   memcpy(member[k].name, u6_names_raw + k * 14, PARTY_NAME_MAX_LENGTH + 1);
   member[k].name[PARTY_NAME_MAX_LENGTH] = '\0';
  }
 u6_past_refresh();
}

/* [U6 orig] plan 113l: 0x2C4F1..0x2C522 (0x1F048's the same) with ds:8E50 past 16: roster[u] = roster[u + 1] and the name's strcpy, u up to
 * n - 1, run over ds:3543, the worktype table's pointer, the records' words and from the names over the DEX table, the mouse block, the
 * combat targets' pointer, INT and (n >= 56) the roster itself. The members are what the bytes say afterwards */
bool Party::u6_pull_past(int i)
{
 Player *player = game->get_player();
 u6_raw_sync();
 const int n = num_in_party;
 uint16 cx = 0, cy = 0;
 game->get_map_window()->u6_effect_centre(cx, cy);
 u6_pulling = true;
 const bool ok = U6ObjListBridge::get()->roster_pull(i, n);
 u6_pulling = false;
 for(int k = i; k + 1 < n; k++)
   member[k] = member[k + 1];
 num_in_party--;
 if(!ok)                                                 // (stopped inside the pull: the members shifted, as nuvie's own)
  {
   for(int k = 0; k < num_in_party && k < 16; k++)
     u6_roster_raw[k] = member[k].actor->get_actor_num();
   u6_removed();                                         // (nuvie goes on without the model: its views and formation)
   return false;
  }
 u6_members_read();
 if(num_in_party >= 16)                                  // roster[n] (2C54 == 8E50 reads it): the refresh stops before it
  {
   const int a = U6ObjListBridge::get()->ds_get(0x3533 + num_in_party);
   if(a >= 0) { u6_roster_raw[num_in_party] = (uint8)a; member[num_in_party].actor = actor_manager->get_actor((uint8)a); }
  }
 const sint8 sel = player->u6_selected_slot();
 if(sel >= 0 && sel < num_in_party && !player->u6_aboard() && member[sel].actor != player->get_actor())
  {   // (as u6_poke_roster: the selected slot's byte is another actor now)
   player->u6_select_raw(member[sel].actor);
   player->u6_sel_slot = sel;
   game->get_map_window()->u6_centre_override(true, cx, cy);
  }
 return U6ObjListBridge::get()->active();
}

// reselected: he was the selected one - 0x13B62 ran, 2CC3 / 2C54 are done
bool Party::u6_death_pull(Actor *actor, bool reselected)
{
 u6_raw_sync();
 for(int i = 1; i <= num_in_party; i++)                  // (0x2C4B8: slot n too)
   if((i < num_in_party ? (int)member[i].actor->id_n : U6ObjListBridge::get()->ds_get(0x3533 + i)) == actor->id_n)
    {
     Player *player = game->get_player();
     if(!reselected) player->u6_remove_party_slot(i);
     if(player->u6_cast_win && player->u6_cast_sel > i)
       player->u6_cast_sel--;
     if(!u6_pull_past(i))
       return false;
     game->get_view_manager()->u6_set_033a();             // 0x2C525
     if(contains_actor(actor))
       u6_dead_kept.insert(actor->get_actor_num());       // (plan 109 §377: one slot only)
     u6_pulled = actor->id_n;
     return true;
    }
 return false;
}

// remove actor from member array shuffle remaining actors down if required.
bool Party::remove_actor(Actor *actor, bool keep_party_flag)
{
 if(u6_pulled >= 0 && u6_pulled == actor->id_n)            // plan 113l: its bytes went before the corpse was made
  {
   u6_pulled = -1;
   Game::get_game()->get_event()->set_control_cheat(false);
   return u6_removed();
  }
 if(defer_removing_dead_members) //we don't want to remove member while inside the Party::follow() method.
	 return true;
 Game::get_game()->get_event()->set_control_cheat(false);
 uint8 i;

 for(i=0;i< num_in_party;i++)
  {
   if(member[i].actor->id_n == actor->id_n)
     {
      if(game->get_game_type() == NUVIE_GAME_U6) game->get_player()->u6_remove_party_slot(i);
      const bool past = num_in_party > 16 && U6ObjListBridge::get()->active(); // plan 113l
      if(keep_party_flag == false && !past)
      {
        for(int j = 0; j < member[i].actor->get_num_light_sources(); j++)
          subtract_light_source();
        member[i].actor->set_in_party(false);
      }
      // [U6 orig] plan 109 S15b: inside the attack spell window 0x2C4E2-0x2C4EB pulls the window's 2C54 down too
      if(game->get_game_type() == NUVIE_GAME_U6 && game->get_player()->u6_cast_win && game->get_player()->u6_cast_sel > i)
        game->get_player()->u6_cast_sel--;
      // [U6 orig] plan 109 S15a: 0x1F048:23 / 0x2C2E5:174 pull i < n down - the old tail [n] becomes the new [n]
      if(past)
        {
         if(actor->is_alive() == false && game->get_game_type() == NUVIE_GAME_U6)
           { U6ObjListBridge::get()->stop("a member's death with more than 16 in the party: the roster is pulled after the corpse was made (0x2C4F1 is before 0x1AFFA: not translated here)"); return true; }
         u6_pull_past(i);
         if(keep_party_flag == false)                       // [U6 orig] 0x1F048 writes the status and the worktype after the pull, through the pointer as it is then
          {
           for(int j = 0; j < actor->get_num_light_sources(); j++)
             subtract_light_source();
           actor->set_in_party(false);
          }
         return u6_removed();
        }
      bool names_past = false;
      u6_pulling = true;                                 // plan 113l: bytes only - the members move below
      for(int j = i; j < num_in_party && (j + 1 < 16 || U6ObjListBridge::get()->active()); j++)
        {
         if(j + 1 >= 16) // plan 112t
           {
            U6ObjListBridge *b = U6ObjListBridge::get();
            const int v = b->ds_get(0x3533 + j + 1);
            if(v < 0) { b->stop("a party member's number is read from a variable whose bytes are not known (not translated)"); break; }
            if(j < 16) u6_roster_raw[j] = (uint8)v;
            else if(!b->ds_poke(0x3533 + j, v)) break;
           }
         else
         u6_roster_raw[j] = u6_roster_raw[j + 1];
         names_past |= u6_names_strcpy(j, j + 1); // [U6 orig] plan 109 S15a-2: 0x1F048:25 / the death's 0x3C20E
        }
      u6_pulling = false;
      if(i != (num_in_party - 1))
        {
         for(;i+1<num_in_party;i++)
           member[i] = member[i+1];
        }
      num_in_party--;
      for(int k = 0; k < num_in_party && k < 16 && names_past; k++)   // plan 113l: the names are what the bytes say afterwards
        {
         memcpy(member[k].name, u6_names_raw + k * 14, PARTY_NAME_MAX_LENGTH + 1);
         member[k].name[PARTY_NAME_MAX_LENGTH] = '\0';
        }
      if(num_in_party <= 1)
        game->get_event()->u6_rest_guard_cancel();
      if(game->get_game_type() == NUVIE_GAME_U6 && actor->is_alive() == false && !game->is_new_style())
        game->get_view_manager()->u6_set_033a(); // [U6 orig] plan 109 §513 2b-4a: 0x2C2E5 0x2C525 - the dead member's removal, 033A = 1
      // [U6 orig] plan 109 §377: 0x2C4C8-0x2C52A removes this one slot and ends - another slot of the dead actor stays
      if(game->get_game_type() == NUVIE_GAME_U6 && actor->is_alive() == false && contains_actor(actor))
        u6_dead_kept.insert(actor->get_actor_num());

      return u6_removed();
     }
  }

 return false;
}

// nuvie's side of a removal: the formation offsets and the shown view
bool Party::u6_removed()
{
      reform_party();
      if(game->is_new_style())
      {
        Game::get_game()->get_event()->close_gumps();
        return true;
      }
      //FIXME this is a bit hacky we need a better way to refresh views when things change
      //maybe using callbacks.
      //If the last actor dies and was being displayed in a view then we need to set the
      //view to the new last party member.
      u6_refit_view(); // needed if a middle party member dies
      return true;
}

/* [U6 orig] plan 112d: 0x2548E - ds:8E50 = 1 after Armageddon: no slot is moved, no status bit cleared, the roster and
 * name bytes stay */
void Party::u6_roster_one()
{
  if(num_in_party <= 1)
    return;
  num_in_party = 1;
  game->get_event()->u6_rest_guard_cancel();
  reform_party();
  update_light_sources();
  if(game->is_new_style())
    {
     game->get_event()->close_gumps();
     return;
    }
  u6_refit_view();
}

bool Party::u6_dead_keeps(Actor *a)
{
  return game->get_game_type() == NUVIE_GAME_U6 && u6_dead_kept.count(a->get_actor_num()) != 0;
}

bool Party::remove_dead_actor(Actor *actor)
{
  return remove_actor(actor, PARTY_KEEP_PARTY_FLAG);
}

bool Party::resurrect_dead_members()
{
  uint16 i;
  Actor *actor;
  MapCoord new_pos = get_leader_location();
  if(Game::get_game()->get_event()->using_control_cheat())
  {
     Game::get_game()->get_event()->set_control_cheat(false);
     if(!Game::get_game()->is_new_style())
     {
       Game::get_game()->get_view_manager()->set_inventory_mode();
       Game::get_game()->get_view_manager()->get_current_view()->set_party_member(0);
     }
  }

  for(i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
  {
    actor = actor_manager->get_actor(i);
    if(actor->is_in_party() && actor->is_alive() == false)
      actor->resurrect(new_pos);
  }
  update_light_sources(); // should only be needed for control cheat but it won't hurt to recheck
  return true;
}


void Party::split_gold()
{
}

void Party::gather_gold()
{
}

uint8 Party::get_party_size()
{
 if(num_in_party > 16) u6_past_refresh();
 return num_in_party;
}

Actor *Party::get_leader_actor()
{
  sint8 leader = get_leader();
  if(leader < 0)
  {
    return NULL;
  }

  return get_actor(leader);
}

Actor *Party::get_actor(uint8 member_num)
{
 if(num_in_party <= member_num)
   return NULL;

 return member[member_num].actor;
}

char *Party::get_actor_name(uint8 member_num)
{
 if(num_in_party <= member_num)
   return NULL;

 return member[member_num].name;
}


/* Returns position of actor in party or -1.
 */
sint8 Party::get_member_num(Actor *actor)
{
    for(int i=0; i < num_in_party; i++)
    {
        if(member[i].actor->id_n == actor->id_n)
            return(i);
    }
    return(-1);
}

sint8 Party::get_member_num(uint8 a)
{
 return(get_member_num(actor_manager->get_actor(a)));
}

uint8 Party::get_actor_num(uint8 member_num)
{
 if(num_in_party <= member_num)
   return 0; // hmm how should we handle this error.

 return member[member_num].actor->id_n;
}

/* Rearrange member slot positions based on the number of members and the
 * selected formation. Used only when adding or removing actors.
 */
void Party::reform_party()
{
    uint32 n;
    sint32 x, y, max_x;
    bool even_row;
    sint8 leader = get_leader();
    if(leader < 0 || num_in_party == 1)
        return;
    member[leader].form_x = 0; member[leader].form_y = 0;
    switch(formation)
    {
        case PARTY_FORM_COLUMN: // line up behind Avatar
            x = 0; y = 1;
            for(n = leader+1; n < num_in_party; n++)
            {
                member[n].form_x = x;
                member[n].form_y = y++;
                if(y == 5)
                {
                    x += 1;
                    y = 0;
                }
            }
            break;
        case PARTY_FORM_ROW: // line up left of Avatar
            x = -1; y = 0;
            for(n = leader+1; n < num_in_party; n++)
            {
                member[n].form_x = x--;
                member[n].form_y = y;
                if(x == -5)
                {
                    y += 1;
                    x = 0;
                }
            }
            break;
        case PARTY_FORM_DELTA: // open triangle formation with Avatar at front
            x = -1; y = 1;
            for(n = leader+1; n < num_in_party; n++)
            {
                member[n].form_x = x;
                member[n].form_y = y;
                // alternate X once, then move down
                x = -x;
                if(x == 0 || x < 0)
                {
                    x -= 1;
                    ++y;
                }
                if(y == 5) // start at top of triangle
                {
                    y -= ((-x) - 1);
                    x = 0;
                }
            }
            break;
//        case PARTY_FORM_COMBAT: // positions determined by COMBAT mode
//            break;
        case PARTY_FORM_REST: // special formation used while Resting
            member[1].form_x = 0; member[1].form_y = -2;
            member[2].form_x = 1; member[2].form_y = -1;
            member[3].form_x = -1; member[3].form_y = -1;
            member[4].form_x = 1; member[4].form_y = 0;
            member[5].form_x = -1; member[5].form_y = -2;
            member[6].form_x = 1; member[6].form_y = -2;
            member[7].form_x = -1; member[7].form_y = 0;
            break;
        case PARTY_FORM_STANDARD: // U6
        default:
            // put first follower behind or behind and to the left of Avatar
            // [U6 orig] ds:17B8/17C3 index 1 is (-1,1) regardless of party size (0x26F03); nuvie put a lone
            // [U6 orig] follower straight behind. Keep that for the other games only.
            member[leader+1].form_x = (game->get_game_type() == NUVIE_GAME_U6 || num_in_party >= 3) ? -1 : 0;
            member[leader+1].form_y = 1;
            x = y = 1;
            even_row = false;
            for(n = leader+2, max_x = 1; n < num_in_party; n++)
            {
                member[n].form_x = x;
                member[n].form_y = y;
                // alternate & move X left/right by 2
                x = (x == 0) ? x - 2 : (x < 0) ? -x : -x - 2;
                if(x > max_x || (x < 0 && -x > max_x)) // reached row max.
                {
                    ++y; even_row = !even_row; // next row
                    ++max_x; // increase row max.
                    x = even_row ? 0 : -1; // next guy starts at center or left by 2
                }
            }
    }
}

/* Returns number of person leading the party (the first active member), or -1
 * if the party has no leader and can't move. */
sint8 Party::get_leader()
{
    for(int m = 0; m < num_in_party; m++)
        if(member[m].actor->is_immobile() == false && member[m].actor->is_charmed() == false)
            return m;
    return -1;
}

/* Get map location of a party member. */
MapCoord Party::get_location(uint8 m)
{
    return(member[m].actor->get_location());
}

/* Get map location of the first active party member. */
MapCoord Party::get_leader_location()
{
    sint8 m = get_leader();
    MapCoord loc;
    if(m >= 0)
        loc = member[m].actor->get_location();
    return(loc);
}

/* Returns absolute location where party member `m' SHOULD be (based on party
 * formation and leader location.
 */
MapCoord Party::get_formation_coords(uint8 m)
{
    MapCoord a = get_location(m); // my location
    MapCoord l = get_leader_location(); // leader location
    sint8 leader = get_leader();
    if(leader < 0)
        return(a);
    uint8 ldir = member[leader].actor->get_direction(); // leader direction
    // intended location
    uint16 x = (ldir == NUVIE_DIR_N) ? l.x + member[m].form_x : // X
        (ldir == NUVIE_DIR_E) ? l.x - member[m].form_y :
        (ldir == NUVIE_DIR_S) ? l.x - member[m].form_x :
        (ldir == NUVIE_DIR_W) ? l.x + member[m].form_y : a.x;
    uint16 y = (ldir == NUVIE_DIR_N) ? l.y + member[m].form_y : // Y
        (ldir == NUVIE_DIR_E) ? l.y + member[m].form_x :
        (ldir == NUVIE_DIR_S) ? l.y - member[m].form_y :
        (ldir == NUVIE_DIR_W) ? l.y - member[m].form_x : a.y;
    return(MapCoord(WRAPPED_COORD(x, a.z),
                    WRAPPED_COORD(y, a.z),
                    a.z // Z
                   ));
}


/* Update the actual locations of the party actors on the map, so that they are
 * in the proper formation. */
// teleport: [U6 orig] 0x26F03's mode - 0 after a step (0x2787E), 1 at the end of Pass (0x1442D, plan 126)
void Party::follow(sint8 rel_x, sint8 rel_y, Actor *anchor, bool teleport)
{
#if _MSC_VER >= 1300
	bool *try_again = (bool*)alloca( sizeof(bool) * get_party_max() );
#else
    bool try_again[get_party_max()]; // true if a member needs to try first pass again
#endif
    sint8 leader = anchor ? get_member_num(anchor) : get_leader();
    if(leader <= -1)
        return;

    bool u6 = game->get_game_type() == NUVIE_GAME_U6;
    // [U6 orig] not in U6: 0x2787E runs party_formation 0x26F03 in combat too (no combat test; only WT 1 members take
    // part, 26F03:50-52) and it writes no worktype - the combat worktypes come from 0x2B0B8 / 0x2B04E (plan 109i-42 ds2CC4)
    if(!u6 && is_in_combat_mode()) // just update everyone's combat mode
    {
        for(int p=0; p<get_party_size();p++)
            get_actor(p)->set_worktype(get_actor(p)->get_combat_mode());
        return;
    }

    defer_removing_dead_members = true;

    // set previous leader location first, just in case the leader changed
    prev_leader_x = WRAPPED_COORD(member[leader].actor->x - rel_x, member[leader].actor->z);
    prev_leader_y = member[leader].actor->y - rel_y;
    if(game->get_game_type() == NUVIE_GAME_U6)
    {
        // [U6 orig] party_formation 0x26F03 after a successful player step: two passes of the
        // [U6 orig] original scoring algorithm (see PartyPathFinder::u6_follow); no seek mode, no bumping,
        // [U6 orig] movement points handled inside (subtract_movement_pts(5) per pass).
        U6ObjListBridge *bridge = U6ObjListBridge::get();
        unsigned generation = bridge->generation();
        // [U6 orig] plan 109i-42 §124: with the shadow list the formation runs on the model (a death inside it as 0x26F03);
        // nuvie's native formation only when the model is not used for it
        if(!anchor || bridge->step_formation(anchor, teleport) < 0)
            pathfinder->u6_follow(teleport, true, true, anchor);
        // plan 109i-42 §120: a reset inside the formation (a hazard's Lua) may have replaced the world - no suffix on it
        if(bridge->generation() != generation)
        {
            defer_removing_dead_members = false;
            return;
        }
        for(uint32 p = anchor ? 0 : (leader+1); p < num_in_party; p++)
        {
            if(p == (uint32)leader)
                continue;
            if(member[p].actor->get_pathfinder())
                pathfinder->end_seek(p);
            // [U6 orig] no "revert to WT 1" here: 0x26F03 writes no worktype, so a charmed member keeps its own
            // (the uncharmed ones are put back by the dispatcher head 0x2B04E)
        }
    }
    else
    {
    // PASS 1: Keep actors chained together.
    for(uint32 p = (leader+1); p < num_in_party; p++)
    {
        if(member[p].actor->is_immobile()) continue;

        try_again[p] = false;
        if(!pathfinder->follow_passA(p))
            try_again[p] = true;
    }
    // PASS 2: Catch up to party.
    for(uint32 p = (leader+1); p < num_in_party; p++)
    {
        if(member[p].actor->is_immobile()) continue;

        if(try_again[p])
            pathfinder->follow_passA(p);
        pathfinder->follow_passB(p);
        if(!pathfinder->is_contiguous(p))
        {
            sint8 l = get_leader();
            if(l >= 0)
            {
              DEBUG(0,LEVEL_DEBUGGING,"%s is looking for %s.\n", get_actor_name(p), get_actor_name(l));
            }
            pathfinder->seek_leader(p); // enter/update seek mode
        }
        else if(member[p].actor->get_pathfinder())
            pathfinder->end_seek(p);

        get_actor(p)->set_moves_left(get_actor(p)->get_moves_left() - 10);
        get_actor(p)->set_worktype(0x01); // revert to normal worktype
    }
    }

    defer_removing_dead_members = false;

    //remove party members that died during follow routine.
    for(int p=get_party_size()-1; p>=0;p--)
    {
        Actor *a = get_actor(p);
        if(a->is_alive() == false && p != 0 && !u6_dead_keeps(a))   // [U6 orig] 0x2C4AC-0x2C4B5: roster slot 0 (the Avatar) stays (plan 103c)
        	remove_actor(a, PARTY_KEEP_PARTY_FLAG);
    }
}

/* One formation update for cut-scene style walks (TimedPartyMove::fall_in): teleport mode so
 * followers also close in on targets beside/behind them; no movement-point cost. */
bool Party::u6_formation_step(bool teleport)
{
    if(get_leader() < 0 || is_in_combat_mode())
        return false;
    defer_removing_dead_members = true;
    bool moved = pathfinder->u6_follow(teleport, false, false); // cut-scene walk: no corpser rolls
    defer_removing_dead_members = false;
    for(int p=get_party_size()-1; p>=0;p--)
    {
        Actor *a = get_actor(p);
        if(a->is_alive() == false && p != 0 && !u6_dead_keeps(a))   // [U6 orig] 0x2C4AC-0x2C4B5: roster slot 0 (the Avatar) stays (plan 103c)
        	remove_actor(a, PARTY_KEEP_PARTY_FLAG);
    }
    return moved;
}

/* [U6 orig] party_teleport 0x185BE (FUN_17e4_077e): after every member has been moved to the
 * destination, party_formation(1, leader) runs five times, then every member's movement points
 * are set to their dexterity (ds:3316). */
void Party::u6_formation_after_teleport(Actor *anchor)
{
    // [U6 orig] plan 109 §496: 0x185BE runs five 0x26F03(1, roster[2C54]) after 0x13B62 (slot 0 selected) - 0x26F03 has no
    // combat test (its only gate is 2C54 != 8E50, aboard) - and sets every member's mpts = DEX whatever happened. With an
    // anchor (nuvie's own teleport without the shadow list) that is followed; without one nuvie's older rule stands
    if(!anchor && get_leader() < 0)
        return;
    defer_removing_dead_members = true;
    if(anchor || !is_in_combat_mode())
        for(int i = 0; i < 5; i++)
        {
            pathfinder->u6_follow(true, false, true, anchor);
            if(pathfinder->u6_follow_refused)
                break; // plan 109i-34: a refused corpser escape hit ends the formation passes
        }
    defer_removing_dead_members = false;
    for(int p=get_party_size()-1; p>=0;p--)
    {
        Actor *a = get_actor(p);
        if(a->is_alive() == false && p != 0 && !u6_dead_keeps(a))   // [U6 orig] 0x2C4AC-0x2C4B5: roster slot 0 (the Avatar) stays (plan 103c)
        	remove_actor(a, PARTY_KEEP_PARTY_FLAG);
    }
    for(int p = 0; p < get_party_size(); p++)
        get_actor(p)->set_moves_left(get_actor(p)->get_dexterity());
}

/* [U6 orig] FUN_39c8_02c4 (0x39F44): rest needs room - all nine squares around the leader (the 3x3 box
 * including the leader's own square) must be enterable by the leader record, i.e. by vehicle actor 0
 * while aboard. Party members are ignored (can_move_to party skip, global 3F002), damaging tiles are
 * not refused by the original check (3F004 == 0). */
bool Party::u6_rest_room(MapCoord &loc)
{
	// [U6 orig] 0x39F4E..0x39F7E (plan 109i-41a-2): the mover is roster[ds:2C54] - the selected actor (actor 0 aboard),
	// x outer, y inner
	Actor *mover = game->get_player()->get_actor();
	if(mover == NULL)
		return true;
	for(sint16 dx = -1; dx <= 1; dx++)
		for(sint16 dy = -1; dy <= 1; dy++)
		{
			uint16 x = WRAPPED_COORD(loc.x + dx, loc.z), y = WRAPPED_COORD(loc.y + dy, loc.z);
			if(!mover->check_move(x, y, loc.z, ACTOR_IGNORE_DANGER | ACTOR_IGNORE_PARTY_MEMBERS))
				return false;
		}
	return true;
}

/* [U6 orig] party-mode reset 0x2B1AC (FUN_2aff_01bc), called by Help/death 0x1890C, boarding 0x2722E and
 * [U6 orig] 'Break off combat' 0x141A7 always, by ladder/hole 0x186DE, Gate Travel 0x1887A and arrest 0x298D0
 * [U6 orig] only while in combat, and by load 0x149D7 only while not in combat:
 * [U6 orig]   Shamino warning flag ds:17B6 = 0, combat flag ds:2CC2 = 0;
 * [U6 orig]   every roster member: dead (status & 0x10) -> wt 0; else not charmed (objflags & 4) -> wt = party
 * [U6 orig]   mode ? 1 : 0 and, in party mode, its 0x18F1 byte (combat_target) = its roster slot;
 * [U6 orig]   then the designated member (roster slot 0 in party mode, the solo member otherwise) -> wt 2,
 * [U6 orig]   whatever it was. The current leader slot (ds:2C54) is not touched; the original repairs the
 * [U6 orig]   leader separately (0x2A8DA). nuvie addition: the actor the player controls (when not aboard a
 * [U6 orig]   vehicle) also gets wt 2 so a conscious substitute leader keeps control. */
/* [U6 orig] 0x13B62 (plan 109i-20): roster[0] becomes the controlled actor (WT 2), every member after it that is not
 * charmed (record flags & 4, 0x13BC6) follows (WT 1), the solo slot ds:2CC3 is given up and 0x13AE6(0) selects slot 0.
 * The combat flag is left as it is (0x29BDA -> 0x2B04E puts the combat worktypes back). Not made: 0x16125's status redraw.
 * [U6 orig] plan 109i-42 ds2CC4: first the solo member (ds:2CC3, roster 0 in party mode) gets the saved worktype ds:2CC4
 * back (0x13B6B / 0x13B7F), then ds:2CC4 = roster[0]'s worktype (0x13BA7) and roster[0] WT 2. The worktypes are plain
 * byte writes as the original's (no set_worktype side effects); the selection (0x13AE6(0)) and the mode byte come after. */
/* plan 109 §470: actor 0's body list is exactly the model's hull picks for record 0 (a rejecting comparison) */
static bool u6_ship_body_is_picks(U6ObjListBridge *bridge, Actor *v)
{
	std::vector<int> picks = bridge->ship_picks_here();
	std::set<Obj *> want, now;
	for(size_t i = 0; i < picks.size(); i++)
		want.insert(bridge->record_obj(picks[i]));
	std::list<Obj *> *l = v->get_surrounding_obj_list();
	if(l) now.insert(l->begin(), l->end());
	return !want.count(NULL) && want == now && (l ? l->size() : 0) == picks.size();
}

/* [U6 orig] plan 109 §458 (107d stage 1): 0x1890C aboard - 2C54 = 0xFF, then 0x13B62 -> 0x13AE6(0) selects roster[0]:
 * the party is no longer aboard (2C54 != 8E50) while record 0 stays on the map with the vehicle's word, status and worktype
 * (the "ghost"); the roster records inside record 0 leave it with the teleport's 0x185BE. Only a skiff / raft (no hull
 * records) and a leader the raise 0x1B112 already took out of record 0 (else 0x13AE6 centres on packed coordinates) */
bool Party::u6_raise_selection()
{
	U6ObjListBridge *bridge = U6ObjListBridge::get();
	if(!in_vehicle || !bridge->active())
		return true;
	Actor *v = actor_manager->get_actor(0);
	const bool ship = v && v->get_obj_n() == OBJ_U6_SHIP;
	// [U6 orig] plan 109 §499: 0x1890C / 0x13B62 / 0x13AE6 / 0x18668(0) read no word of record 0 (1890C.c) - a free-L chain's
	// record 0 with a creature word (the sheep fixture) is raised as a skiff is: it stays on the map as the ghost. §503: its
	// body too (the cow's rear is a record of its own, which nothing here touches; the ghost keeps it)
	if(num_in_party < 1 || !v || v->get_obj_n() == 0)
		{ bridge->vehicle_untranslated("the raise aboard a record 0 without a word, or without a roster (0x1890C aboard, plan 107d)"); return false; }
	const int r0 = member[0].actor->get_actor_num();
	const bool leader_inside = (bridge->model().flags[r0] & 0x18) != 0;
	if(ship)
	{
		// [U6 orig] plan 109 §470: 0x1890C / 0x183B2 / 0x185BE do not touch the hull records (plain map objects): the ghost
		// ship keeps them where they are. nuvie's body list must already be the model's hull picks (codex: ship_adopt would
		// rebuild it). §472 / §479: the Help with a living leader - the level-0xF window writes block 26 out (the hull waits
		// unbound, §471); the castle's read of block 26 gives the members their old items again (state 0x10 / 0x18 under
		// their castle-object records: an actor's inventory, §477's walk's holder)
		if(!u6_ship_body_is_picks(bridge, v))
			{ bridge->vehicle_untranslated("the raise aboard a ship whose body list is not the model's hull picks (plan 107d)"); return false; }
	}
	int px = 0, py = 0;
	if(leader_inside)
	{
		// [U6 orig] plan 109 §467: the Help aboard with a living leader - 0x13AE6(0) takes the centre from roster[0]'s
		// record inside record 0 (packed: X the parent's bits, Y the boarding square's y & ~63, Z 0xF) and 0x1838C runs on
		// level 0xF: the current blocks written out (the roster records after record 0 with them), nothing read (the
		// object read refuses level 0xF, the map read is a silent short read - ds:01C6 = 1, §466)
		const U6ObjList::Mem &mm = bridge->model();
		if((mm.flags[r0] & 0x18) != 0x10 || (mm.parent(r0) & 0xFFFF) != 0 || mm.Z(r0) != 0xF)
			{ bridge->vehicle_untranslated("the raise aboard with roster[0] inside record 0 but not at level 0xF (after a load / save aboard, plan 107d)"); return false; }
		px = mm.X(r0); py = mm.Y(r0);
	}
	bridge->ghost0 = true;
	if(leader_inside) bridge->freed_defer = true;         // (the roster records freed by the 0xF window: the castle read takes them)
	{ U6ObjListBridge::CodeScope code(bridge, U6RefCode::H_SELECT); if(!code.ok) return false; } // plan 113s S3c-1: 0x13AF3 (2C54 is 0xFF)
	in_vehicle = false;                                   // (set_in_vehicle would show / hide; actor 0 stays as it is)
	game->get_player()->set_actor(member[0].actor, true); // 0x13AE6(0): the selection, the centre; actor 0 keeps its worktype
	if(leader_inside)
	{
		game->get_map_window()->u6_centre_override(true, (uint16)px, (uint16)py);
		game->get_obj_manager()->u6_update((uint16)px, (uint16)py, 0xF, false);   // 0x1838C on level 0xF (nuvie's cleanup and the model's)
		if(!bridge->active()) return false;
		if(getenv("U6_OBJLIST_TRACE"))
			fprintf(stderr, "U6OBJLIST vehicle: the Help aboard - 0x13AE6(0) on roster[0]'s packed bytes %d,%d,15: the level-0xF window ran\n", px, py);
	}
	if(getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr, "U6OBJLIST vehicle: the raise aboard - roster[0] %d selected, record 0 (word %x) stays on the map at %d,%d,%d\n",
		        r0, v->get_obj_n(), v->get_x(), v->get_y(), v->get_z());
	return bridge->active();
}

/* [U6 orig] plan 109 §469 (107d): the arrest aboard - 0x2994E calls 0x18668(0xE7, 0xBA, 0, 0) with 2C54 == 8E50 (no 0xFF,
 * no selection first): the jail's 0x1838C writes out the vehicle's block - the roster records inside record 0 with it -
 * and its reads take them; 0x185BE's 0x13B62 -> 0x13AE6(0) then selects roster[0] (the aboard state ends) while record 0
 * stays on the map (the ghost). nuvie: the selection made here (the teleport's own centre is the destination); a skiff /
 * raft without hull records only, else a typed stop */
bool Party::u6_arrest_aboard()
{
	U6ObjListBridge *bridge = U6ObjListBridge::get();
	if(!in_vehicle || !bridge->active())
		return true;
	Actor *v = actor_manager->get_actor(0);
	const bool ship = v && v->get_obj_n() == OBJ_U6_SHIP;
	if(num_in_party < 1 || !v || (v->get_obj_n() != OBJ_U6_SKIFF && v->get_obj_n() != OBJ_U6_RAFT && !ship)
	   || (!ship && v->get_surrounding_obj_list() && !v->get_surrounding_obj_list()->empty()))
		{ bridge->vehicle_untranslated("the arrest aboard a vehicle that is no skiff / raft / ship, or without a roster (0x2994E aboard, plan 107d)"); return false; }
	// [U6 orig] plan 109 §471: aboard a ship the jail's window writes block 26 out - the hull records and record 0's contained
	// run (the roster records; record 0 itself stays) freed; the jail's reads may take them (the bridge's ghost0 'U' branch)
	if(ship && !u6_ship_body_is_picks(bridge, v))
		{ bridge->vehicle_untranslated("the arrest aboard a ship whose body list is not the model's hull picks (plan 107d)"); return false; }
	bridge->ghost0 = true;
	bridge->arrest_aboard = true;                         // (the teleport's 2C54: the aboard slot - codex review)
	in_vehicle = false;                                   // (actor 0 stays as it is: the ghost)
	game->get_player()->set_actor(member[0].actor, true); // (nuvie's own selection before its teleport)
	if(getenv("U6_OBJLIST_TRACE"))
		fprintf(stderr, "U6OBJLIST vehicle: the arrest aboard - roster[0] %d selected, record 0 (word %x) stays on the map at %d,%d,%d\n",
		        member[0].actor->get_actor_num(), v->get_obj_n(), v->get_x(), v->get_y(), v->get_z());
	return bridge->active();
}

void Party::u6_party_mode(bool u6_erase)
{
	if(num_in_party > 16) u6_past_refresh();              // plan 113l L5: the bytes as they are now
	Player *player = game->get_player();
	// aboard, nuvie's controlled actor is the vehicle: the teleport that follows stops as untranslated (plan 107d)
	if(in_vehicle || num_in_party < 1 || !contains_actor(member[0].actor))
		return;
	sint8 solo = player->u6_solo_member();
	int slot = solo < 0 ? 0 : solo;
	if(slot < num_in_party)
		member[slot].actor->u6_set_worktype_byte(u6_saved_wt);
	u6_saved_wt = member[0].actor->get_worktype();
	member[0].actor->u6_set_worktype_byte(ACTOR_WT_PLAYER);
	for(int p = 1; p < num_in_party; p++)
		if(!member[p].actor->is_charmed())
			member[p].actor->u6_set_worktype_byte(ACTOR_WT_FOLLOW);
	const bool other = player->u6_cast_win ? player->u6_cast_sel != 0 : player->u6_selected_slot() != 0;
	{
		U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), other ? U6RefCode::H_SELECT : 0); // plan 113s S3c-1: 0x13AF3
		player->set_party_mode(member[0].actor, true);
	}
	if(player->u6_cast_win && player->u6_cast_sel != 0)   // [U6 orig] plan 113o O4: 0x13AE6(0) - 2C54 = 0, the centre roster[0]'s square
	{
		player->u6_cast_sel = 0;
		game->get_map_window()->u6_centre_override(false);
	}
	if(u6_erase) game->get_event()->u6_erase_any(); // [U6 orig] plan 109 S14b-4: 0x13B62:27 0x16125(0) (0492 kept) after 0x13AE6
}

/* [U6 orig] the solo key k (main command loop 0x13C64, 0x13FB4..0x14063; plan 109i-42 ds2CC4), after Event::solo_mode's
 * checks: the previous controlled member (the solo member ds:2CC3, in party mode the selected slot ds:2C54) gets the saved
 * worktype ds:2CC4 back, ds:2CC4 = member k's worktype, every member with WT 1 gets 0, 0x13AE6(k) selects k, then its
 * WT 2 and ds:2CC3 = k. Plain byte writes, as the original's. */
void Party::u6_solo_mode(int k)
{
	Player *player = game->get_player();
	if(in_vehicle || k < 0 || k >= num_in_party)
		return;
	sint8 solo = player->u6_solo_member();
	int prev = solo < 0 ? player->u6_selected_slot() : solo;
	if(prev >= 0 && prev < num_in_party)
		member[prev].actor->u6_set_worktype_byte(u6_saved_wt);           // 0x13FBB / 0x13FD7
	u6_saved_wt = member[k].actor->get_worktype();                      // 0x14000
	for(int p = 0; p < num_in_party; p++)                               // 0x14019..0x1402E
		if(member[p].actor->get_worktype() == ACTOR_WT_FOLLOW)
			member[p].actor->u6_set_worktype_byte(0);
	{
		U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), player->u6_selected_slot() != k ? U6RefCode::H_SELECT : 0); // plan 113s S3c-1: 0x13AF3
		player->set_solo_mode(member[k].actor, true, k);            // 0x13AE6(k); nuvie writes the mode byte here
	}
	member[k].actor->u6_set_worktype_byte(ACTOR_WT_PLAYER);
}

bool Party::u6_unfit(Actor *a)
{
	return (a->u6_status_byte() & 0x16) || (a->get_movement_flags() & 0x10) || (a->obj_flags & 4);
}

/* [U6 orig] 0x2A8F0..0x2A909: aboard, record 0's bits - before 0x2A86A too (plan 131 U14: a poisoned vehicle must not go on
 * hurting the party in 0x1890C's hours) - the actor's and the model's record. window: from u6_window_fixup, 2C54 == 8E50 */
void Party::u6_aboard_bits(bool window)
{
	Player *player = game->get_player();
	if(!window && (player->u6_cast_win || !player->u6_aboard()))
		return;
	Actor *a0 = game->get_actor_manager()->get_actor(0);           // not Party::get_actor (the roster)
	U6ObjListBridge::get()->code_use(U6ObjListBridge::CodeFate::ABOARD);   // plan 113s S3c-4b
	a0->obj_flags &= 0xBB;
	a0->u6_set_status_byte(((a0->u6_status_byte() & 0xE1) & 0x9F) | 0x40);
	a0->set_movement_flags(a0->get_movement_flags() & 0xEF);
	if(U6ObjListBridge::get()->active())
	{
		U6ObjListBridge::get()->model().flags[0] &= 0xBB;
		U6ObjListBridge::get()->model().astat[0] = U6ObjListBridge::get()->model_status(a0);
	}
}

/* [U6 orig] 0x2A8DA (plan 109i-41a-1b-2): called at the start of actor_update_all (0x2AB83), after a worktype ran
 * (0x2ADFF) and at the end of a hit whose victim is the selected actor (0x2C559). s = the selected slot (ds:2C54; the
 * vehicle, actor 0, is slot n = ds:8E50), unfit = status & 0x16 (paralysed, asleep, dead), the corpser flag
 * (movement flags & 0x10) or charmed (object flags & 4). Not made here: the Avatar's death 0x2A86A (0x2A90C), which
 * nuvie runs from actor_update_all's head (g_avatar_died). Differences kept: the control change goes through
 * Player::set_actor (its worktype writes come before the update, the original's new WT 2 after it, 0x2AB74) and the
 * update 0x1838C is Player::set_mapwindow_centered(true) (the selected actor's square and level). */
void Party::u6_control_fixup()
{
	Player *player = game->get_player();
	Actor *cur = player->get_actor();
	if(cur == NULL)
		return;
	if(player->u6_cast_win)
	{
		u6_window_fixup();
		return;
	}
	int n = num_in_party;
	// [U6 orig] plan 109i-42 §218: aboard is ds:2C54 == ds:8E50 (§210: nuvie's party flag) - also in the selector alias,
	// whose player actor is roster[n], a member inside record 0 (or whatever the image's roster[n] is)
	int s = player->u6_aboard() ? n : get_member_num(cur); // S15b-2a: the runtime alias is 2C54 == 8E50 too
	if(s < 0)
		return;                                                        // 0x2A8E4: s > n
	if(s == n)
		u6_aboard_bits();
	bool (*unfit)(Actor *) = &Party::u6_unfit;
	if(!player->in_party_mode())                                       // 0x2A917..0x2A963: solo
	{
		if(unfit(cur))
		{
			const bool moved = s != 0;
			u6_party_mode(false);                                      // 0x13B62
			if(moved && player->in_party_mode())                       // plan 129: its 0x13AE6(0) - the centre, 0x1838C, 0340 / 033B
			{
				game->get_map_window()->u6_centre_override(false);
				player->set_mapwindow_centered(true);
				if(game->is_orig_style()) game->get_scroll()->u6_prompt_due = true;
			}
			game->get_event()->u6_erase_any();                         // 0x16125(0)
		}
		if(!player->in_party_mode())
			return;                                                    // 0x2A968
		cur = player->get_actor();
		s = player->u6_aboard() ? n : get_member_num(cur);
		if(s < 0)
			return;
	}
	if(unfit(cur))                                                     // 0x2A972..0x2AA81
	{
		for(int i = 0; i < n; i++)
		{
			Actor *a = member[i].actor;
			if(unfit(a) || a->get_worktype() == 0)
				continue;
			Actor *old_t = player->u6_alias ? cur : NULL;
			player->set_actor(a);                                      // WT 1 / 2, ds:EBF3 = ds:2C54 = i, 033B
			if(old_t) old_t->u6_set_worktype_byte(1);                  // S15b-2a: 0x2A8DA gives the alias's T WT 1 (a non-member too)
			game->get_map_window()->u6_centre_override(false);         // 0x2AA52/0x2AA6D: the centre = its X/Y
			player->set_mapwindow_centered(true);                      // 0x2AA70: 0x1838C
			if(game->is_orig_style()) game->get_scroll()->u6_prompt_due = true;
			s = i;
			break;
		}
	}
	const int lim = U6ObjListBridge::get()->code_party_limit(n);       // plan 113s S3c-2: ds:8E50, or ds:8E08
	if(s >= n && s < lim && s != 0 && player->in_party_mode() && !unfit(member[0].actor))
		{ U6ObjListBridge::get()->code_stop(0x22CC9); return; }        // (aboard: the original selects roster[0] beside the vehicle)
	if(s >= n || s >= lim || s == 0 || !player->in_party_mode() || unfit(member[0].actor))
		return;                                                        // 0x2AA84..0x2AAD7
	if(in_combat_mode)                                                 // 0x2AAE1..0x2AB0E: the selection stays
		member[s].actor->set_worktype(member[s].actor->get_combat_mode());
	else                                                               // 0x2AB10..0x2AB64
	{
		player->set_actor(member[0].actor);
		game->get_map_window()->u6_centre_override(false);
		player->set_mapwindow_centered(true);
		if(game->is_orig_style()) game->get_scroll()->u6_prompt_due = true;
	}
	member[0].actor->set_worktype(ACTOR_WT_PLAYER);                    // 0x2AB69..0x2AB74
}

/* [U6 orig] plan 113o O4: 0x2A8DA inside the attack spell window (0x2D4C0-0x2D58D): 2C54 is the window's byte, roster[2C54] the caster
 * (ds:3543) or the member the pulls and 0x13B62 left there - nuvie's player actor is the member selected before the window. Every
 * write is a plain byte; closed, the window puts the old 2C54 back (Player::u6_restore_selector). */
void Party::u6_window_fixup(bool bits)
{
	Player *player = game->get_player();
	ActorManager *am = game->get_actor_manager();
	if(num_in_party > 16) u6_past_refresh();
	const int n = num_in_party;
	auto sel = [&]() -> Actor * { const int a = player->u6_selected_num(); return a < 0 ? NULL : am->get_actor((uint8)a); };
	U6ObjListBridge *b = U6ObjListBridge::get();
	const bool live = b->active();
	// plan 113r: the centre = member i's record X/Y, then 0x1838C on level lv (2C5A); lv need not be the member's own
	auto centre = [&](int i, int lv)
	{
		MapWindow *mw = game->get_map_window();
		Actor *a = member[i].actor;
		if(!b->active() || (lv <= 5 && a->get_z() == lv && b->model().Z(a->get_actor_num()) == lv))
		{
			mw->u6_centre_override(false);
			player->set_mapwindow_centered(true);
			return;
		}
		const uint16 x = (uint16)b->model().X(a->get_actor_num()), y = (uint16)b->model().Y(a->get_actor_num());
		mw->u6_centre_override(true, x, y);
		if(!mw->u6_center_word(x, y, (uint16)lv)) mw->centerMap(x, y, (uint16)lv);   // (level 0xF: the bytes the last map left, plan 109 §512)
		game->get_obj_manager()->u6_update(x, y, (uint16)lv, false);
	};
	auto pick = [&](int i)                                             // 0x2AA2D..0x2AA70 / 0x2AB10..0x2AB64: 2C5A is not written
	{
		player->u6_cast_sel = i;
		player->set_actor(member[i].actor, true);                       // EBF3 = 2C54 = i, 033B
		centre(i, b->active() ? b->model().level : member[i].actor->get_z());
		if(game->is_orig_style()) game->get_scroll()->u6_prompt_due = true;
	};
	if(player->u6_cast_sel > n)                                        // 0x2A8E4
		return;
	if(in_vehicle)
	{
		U6ObjListBridge::get()->stop("the attack spell's caster dies of it with more than 15 in the party aboard: 0x2A8DA selects a member (not translated)");
		return;
	}
	if(player->u6_cast_sel == n)
		u6_aboard_bits(true);                                          // 0x2A8F0..0x2A909
	Actor *t = sel();
	if(!t || bits)
		return;
	if(!player->in_party_mode() && u6_unfit(t))                        // 0x2A917..0x2A963
	{
		const bool moved = player->u6_cast_sel != 0;
		u6_party_mode();                                               // 0x13B62: 2C54 = 0
		if(moved)                                                      // 0x13AE6: 2C5A = his record's level too (0xF: he is dead; the picks below leave it), 0x1838C
		{
			centre(0, b->active() ? b->model().Z(member[0].actor->get_actor_num()) : member[0].actor->get_z());
			if(game->is_orig_style()) game->get_scroll()->u6_prompt_due = true;
		}
		if(live && !b->active()) return;                                // (a stop inside the redraw)
	}
	if(!player->in_party_mode() || !(t = sel()))                       // 0x2A968
		return;
	if(u6_unfit(t))                                                    // 0x2A972..0x2AA81
		for(int i = 0; i < n; i++)
			if(!u6_unfit(member[i].actor) && member[i].actor->get_worktype() != 0)
			{
				t->u6_set_worktype_byte(ACTOR_WT_FOLLOW);
				member[i].actor->u6_set_worktype_byte(ACTOR_WT_PLAYER);
				pick(i);
				break;
			}
	const int s = player->u6_cast_sel;
	const int lim = U6ObjListBridge::get()->code_party_limit(n);       // plan 113s S3c-2
	if(s >= n && s < lim && s != 0 && !u6_unfit(member[0].actor))
		{ U6ObjListBridge::get()->code_stop(0x22CC9); return; }
	if(s >= n || s >= lim || s == 0 || u6_unfit(member[0].actor) || !(t = sel()))   // 0x2AA84..0x2AAD7
		return;
	if(in_combat_mode)                                                 // 0x2AAE1..0x2AB0E: the selection stays
		t->u6_set_worktype_byte(t->get_combat_mode());
	else
	{
		t->u6_set_worktype_byte(ACTOR_WT_FOLLOW);
		pick(0);
	}
	member[0].actor->u6_set_worktype_byte(ACTOR_WT_PLAYER);            // 0x2AB69..0x2AB74
}

/* [U6 orig] plan 113o O4: 0x2D4C6 writes ds:3543 - the 17th slot of the roster - with the attack spell's caster and never puts it back */
void Party::u6_window_slot(uint8 a)
{
	u6_raw_sync();
	u6_roster_raw[16] = a;
	game->get_player()->u6_cast_caster = a;
	if(num_in_party > 16) u6_past_refresh();
}

void Party::u6_party_mode_reset()
{
	if(num_in_party > 16) u6_past_refresh();              // plan 113l L5: the bytes as they are now
	Script::get_script()->u6_rearm_hear_something_warning();

	Player *player = game->get_player();
	bool party_mode = player->in_party_mode();

	if(in_combat_mode)
	{
		// set_in_combat_mode(false) also updates the music, the command bar and combat movement, but it puts
		// every member on FOLLOW - keep the charmed ones as they are, like the original loop does.
		std::vector<uint8> charmed_wt(num_in_party, 0);
		for(int p = 0; p < num_in_party; p++)
			charmed_wt[p] = member[p].actor->get_worktype();
		set_in_combat_mode(false);
		for(int p = 0; p < num_in_party; p++)
			if(member[p].actor->is_charmed())
				member[p].actor->set_worktype(charmed_wt[p]);
	}

	// plan 113o O2c: past the 16th the roster names anyone (record 0 too) - 0x2B1AC's byte alone
	const bool bytes = num_in_party > 16 && U6ObjListBridge::get()->active();
	auto wt = [bytes](Actor *a, uint8 v) { if(bytes) a->u6_set_worktype_byte(v); else a->set_worktype(v); };
	for(int p = 0; p < num_in_party; p++)
	{
		Actor *a = member[p].actor;
		if(a->is_alive() == false)
			wt(a, 0);
		else if(a->is_charmed() == false)
		{
			wt(a, party_mode ? ACTOR_WT_FOLLOW : 0);
			if(party_mode)
				a->set_combat_target(p);
		}
	}

	// [U6 orig] 0x2B24B..0x2B284: only roster 0 (party mode) or the solo member gets WT 2 - a selected other member
	// keeps its follow worktype until the fix-up 0x2A8DA (plan 109i-41a-1b-2)
	int solo = player->u6_solo_member();
	Actor *designated = party_mode ? get_actor(0) : get_actor(solo);
	if(designated)
	{
		u6_saved_wt = designated->get_worktype();                  // [U6 orig] 0x2B272: ds:2CC4 = its worktype after the loop
		wt(designated, ACTOR_WT_PLAYER);
	}
}

// Returns true if anyone in the party has a matching object.
bool Party::has_obj(uint16 obj_n, uint8 quality, bool match_zero_qual)
{
 uint16 i;

 for(i=0;i<num_in_party;i++)
  {
   if(member[i].actor->inventory_get_object(obj_n, quality, match_zero_qual) != NULL) // we got a match
     return true;
  }

 return false;
}

// Removes the first occurence of an object in the party.
bool Party::remove_obj(uint16 obj_n, uint8 quality)
{
 uint16 i;
 Obj *obj;
 
 for(i = 0; i < num_in_party; i++)
   {
    obj = member[i].actor->inventory_get_object(obj_n, quality);
    if(obj != NULL)
       {
        if(member[i].actor->inventory_remove_obj(obj))
          {
           delete_obj(obj);
           return true;
          }
       }
   }
    
 return false;
}

// Returns the actor id of the first person in the party to have a matching object.
Actor *Party::who_has_obj(uint16 obj_n, uint8 quality, bool match_qual_zero)
{
    uint16 i;
    for(i = 0; i < num_in_party; i++)
    {
        if(member[i].actor->inventory_get_object(obj_n, quality, match_qual_zero) != NULL)
            return(member[i].actor);
    }
    return NULL;
}

Obj *Party::get_obj(uint16 obj_n, uint8 quality, bool match_qual_zero, uint8 frame_n, bool match_frame_n)
{
    Obj *obj;
    for(uint16 i = 0; i < num_in_party; i++)
    {
        obj = member[i].actor->inventory_get_object(obj_n, quality, match_qual_zero, frame_n, match_frame_n);
        if(obj)
            return obj;
    }
    return NULL;
}

/* Is EVERYONE in the party at or near the coordinates?
 */
bool Party::is_at(uint16 x, uint16 y, uint8 z, uint32 threshold)
{
    for(uint32 p = 0; p < num_in_party; p++)
    {
        MapCoord loc(x, y, z);
        if(!member[p].actor->is_nearby(loc, threshold))
            return(false);
    }
    return(true);
}

bool Party::is_at(MapCoord &xyz, uint32 threshold)
{
 return(is_at(xyz.x,xyz.y,xyz.z,threshold));
}

/* Is ANYONE in the party at or near the coordinates? */
bool Party::is_anyone_at(uint16 x, uint16 y, uint8 z, uint32 threshold)
{
    for(uint32 p = 0; p < num_in_party; p++)
    {
        MapCoord loc(x, y, z);
        if(member[p].actor->is_nearby(loc, threshold))
            return(true);
    }
    return(false);
}

bool Party::is_anyone_at(MapCoord &xyz, uint32 threshold)
{
 return(is_anyone_at(xyz.x,xyz.y,xyz.z,threshold));
}

bool Party::contains_actor(Actor *actor)
{
 if(get_member_num(actor) >= 0)
    return(true);

 return(false);
}

bool Party::contains_actor(uint8 actor_num)
{
 return(contains_actor(actor_manager->get_actor(actor_num)));
}

void Party::set_in_combat_mode(bool value)
{
  if(!value && in_combat_mode && Game::get_game()->get_game_type()==NUVIE_GAME_U6) U6ObjListBridge::get()->effect_enabled(1);
  // [U6 orig] plan 109i-42 §272: combat on 0x2B0B8 -> 091A(7) (engage); off 0x2B1AC -> 09A8 when engage is the song
  const bool was = in_combat_mode;
  in_combat_mode = value;
  actor_manager->set_combat_movement(value);
  if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active())
  {
    if(value && !was) U6ObjListBridge::get()->song_request(7);
    else if(!value && was && U6ObjListBridge::get()->song_loaded() == 7) U6ObjListBridge::get()->music_select();
  }

  if(in_combat_mode)
  {
	  for(int p=0; p<get_party_size();p++)
		  get_actor(p)->set_worktype(get_actor(p)->get_combat_mode()); //set combat worktype
  }
  else
  {
	  for(int p=0; p<get_party_size();p++)
	  		  get_actor(p)->set_worktype(ACTOR_WT_FOLLOW); //set back to follow party leader.
  }
//  if(combat_changes_music)
      update_music();
  if(game->get_command_bar() != NULL)
  {
      game->get_command_bar()->set_combat_mode(in_combat_mode);
  }
}

/* [U6 orig] the combat entry 0x2B0B8 (plan 109i-42 ds2CC4 slice 3), from the 'C' command (0x141D9) and from the start
 * load (0x11F7C) / restore (0x14A4F) when the combat flag is set: ds:2CC2 = 1; every member that is not charmed gets its
 * combat mode (ds:9E35) as worktype, every member's combat target byte (ds:342F) = its own actor number (no target);
 * the designated slot - the solo slot ds:2CC3, in party mode the first member without status & 0x16 or the corpser
 * flag (charm is not tested) - has its worktype saved in ds:2CC4 and becomes WT 2. Plain byte writes. Not made: when
 * every member is unfit the original reads roster byte n (ds:3533 + n) and writes that actor's WT; nuvie writes none.
 * The selection (ds:2C54) is not changed. Then the window / combat music (0x36E2:091A(7)): nuvie's update_music and
 * the command bar icon. */
void Party::u6_combat_entry()
{
	in_combat_mode = true;
	actor_manager->set_combat_movement(true);
	for(int p = 0; p < num_in_party; p++)
	{
		Actor *a = member[p].actor;
		if(!a->is_charmed())
			a->u6_set_worktype_byte(a->get_combat_mode());
		a->set_combat_target(a->get_actor_num());
	}
	sint8 solo = game->get_player()->u6_solo_member();
	int slot = solo;
	if(solo < 0)
		for(slot = 0; slot < num_in_party; slot++)
		{
			Actor *a = member[slot].actor;
			if(!(a->u6_status_byte() & 0x16) && !(a->get_movement_flags() & 0x10))
				break;
		}
	if(slot < num_in_party)
	{
		u6_saved_wt = member[slot].actor->get_worktype();                // 0x2B15A
		member[slot].actor->u6_set_worktype_byte(ACTOR_WT_PLAYER);
	}
	// [U6 orig] plan 109i-42 §274: 0x2B0B8 ends with 091A(7) (0x2B1A4) - 'C' and a combat load come here, not through
	// set_in_combat_mode
	if(U6ObjListBridge::get()->active())
		U6ObjListBridge::get()->song_request(7);
	update_music();
	if(game->get_command_bar() != NULL)
		game->get_command_bar()->set_combat_mode(true);
}

void Party::update_music()
{
 SoundManager *s = Game::get_game()->get_sound_manager();
 MapCoord pos;

 if(in_vehicle && vehicles_change_music)
   {
    s->musicPlayFrom("boat");
    return;
   }
 else if(in_combat_mode && combat_changes_music)
   {
    s->musicPlayFrom("combat");
    return;
   }

 pos = get_leader_location();

 switch(pos.z)
  {
   case 0 : s->musicPlayFrom("random"); break;
   case 5 : s->musicPlayFrom("gargoyle"); break;
   default : s->musicPlayFrom("dungeon"); break;
  }

 return;
}

/* [U6 orig] plan 109i-42 §34: 0x377C8 - with music on (ds:2C72) the song for the centre level: 5 -> 11 gargoyle.m,
 * 0 -> rand(0, 3) (one draw) of 8 stones.m / 1 ultima.m / 5 forest.m / 10 brit.m, else 9 dungeon.m; the selected
 * member a ship 0x19C / 0x19E -> 6 hornpipe.m, combat -> 7 engage.m; 0x3773A plays it unless it is the current one */
void Party::u6_music_377c8()
{
 static const char *files[12] = { NULL, "ultima.m", "bootup.m", "intro.m", "create.m", "forest.m", "hornpipe.m",
                                  "engage.m", "stones.m", "dungeon.m", "brit.m", "gargoyle.m" };
 static int current = 0;
 SoundManager *sm = Game::get_game()->get_sound_manager();
 // [U6 orig] plan 109i-42 §274: the bridge's 09A8 (one draw, 28C0 and the shared buffer as the original) chooses; nuvie
 // plays the song it loaded (its own `current` no longer decides)
 if(sm && U6ObjListBridge::get()->active())
   {
    const int before = U6ObjListBridge::get()->song_loaded();
    U6ObjListBridge::get()->music_select();
    const int now = U6ObjListBridge::get()->song_loaded();
    if(now > 0 && now <= 11 && now != before && sm->is_music_enabled())
      sm->musicPlay(files[now], 0);
    current = now;
    return;
   }
 if(!sm || !sm->is_music_enabled())
   return;
 Actor *sel = Game::get_game()->get_player()->get_actor();
 int z = sel ? sel->get_z() : 0, song;
 if(z == 5)
   song = 11;
 else if(z == 0)
   {
    static const int surface[4] = { 8, 1, 5, 10 };
    song = surface[U6ObjListBridge::code_rand() % 4];
   }
 else
   song = 9;
 int t = sel ? sel->get_obj_n() : 0;
 if(t == 0x19C || t == 0x19E)
   song = 6;
 if(in_combat_mode)
   song = 7;
 if(song == current)
   return;
 current = song;
 sm->musicPlay(files[song], 0);
}

void Party::heal()
{
 uint16 i;

 for(i=0;i<num_in_party;i++)
  {
   member[i].actor->heal();
  }

 return;
 
}

void Party::cure()
{
 for(uint16 i=0;i<num_in_party;i++)
 {
   member[i].actor->cure();
 } 
}

void Party::set_ethereal(bool ethereal)
{
 for(uint16 i=0;i<num_in_party;i++)
 {
   member[i].actor->set_ethereal(ethereal);
 } 
}

void Party::show()
{
 uint16 i;

 for(i=0;i<num_in_party;i++)
  {
   member[i].actor->show();
  }

 return;
}

void Party::hide()
{
 uint16 i;

 for(i=0;i<num_in_party;i++)
  {
   if(num_in_party > 16 && member[i].actor->get_actor_num() == 0 && game->get_game_type() == NUVIE_GAME_U6)
     continue; // plan 113o O2: the roster's bytes name record 0, the vehicle
   member[i].actor->hide();
  }

 return;
}

/* Move and center everyone in the party to one location.
 */
bool Party::move(uint16 dx, uint16 dy, uint8 dz)
{
    U6StepDamageOff no_step_damage; // [U6 orig] 0x185BE's roster loop runs with ds:06E6 = 0 (plan 109i-16)
    // [U6 orig] plan 109 §495: 0x185BE:11 does not test 0x1B26F - a member that does not move does not stop the others
    bool all = true;
    for(sint32 m = 0; m < num_in_party; m++)
        if(!member[m].actor->move(dx, dy, dz, ACTOR_FORCE_MOVE))
            all = false;
    return(all);
}


/* [U6 orig] plan 109 §497: 0x183B2's 0x1838C on the old centre after its dismount (183B2.c:19), without the shadow list -
 * before nuvie's timed walk (with the shadow the bridge's gathering runs it) */
void Party::u6_walk_old_centre()
{
    if(game->get_game_type() != NUVIE_GAME_U6 || in_vehicle || U6ObjListBridge::get()->active())
        return;
    uint16 cx, cy, cz;
    MapWindow *mw = game->get_map_window();
    mw->u6_effect_centre(cx, cy);
    mw->get_word_level(&cz);
    game->get_actor_manager()->updateActors(cx, cy, cz);
    game->get_obj_manager()->update(cx, cy, (uint8)cz, false);
}

/* Automatically walk (timed) to a destination, and then teleport to new
 * location (optional). Used to enter/exit dungeons.
 * (step_delay 0 = default speed)
 */
void Party::walk(MapCoord *walkto, MapCoord *teleport, uint32 step_delay, bool u6_level_change)
{
    // [U6 orig] plan 107d: aboard, the original has no stepped entrance (0x275D4 returns) and Gate Travel 0x1887A ->
    // 0x18668 takes the roster out of record 0, leaving the vehicle record on the map - recorded, not followed
    if(in_vehicle)
        U6ObjListBridge::get()->vehicle_untranslated("walking to an entrance / Gate Travel while aboard (0x18668 aboard; plan 107d)");
    // [U6 orig] plan 109 §496 (codex change review): without the shadow list the walk parks its walkers on level 0xF
    // (TimedPartyMove::hide_actor) - 0x183B2's first loop gets the riders off first (0x34C80), or a rider's back stays behind
    if(game->get_game_type() == NUVIE_GAME_U6 && !in_vehicle && !U6ObjListBridge::get()->active()
       && !static_cast<U6UseCode *>(game->get_usecode())->u6_party_dismount())
        return;
    u6_walk_old_centre();
    TimedPartyMove *walk;
    if(step_delay)
        walk = new TimedPartyMove(walkto, teleport, step_delay);
    else
        walk = new TimedPartyMove(walkto, teleport);
    walk->u6_level_change = u6_level_change;

    walk->acquire_walk_pause(); // other actors and user input remain paused until this walk releases them
    // view will snap back to player after everyone has moved
    game->get_player()->set_mapwindow_centered(false);
    autowalk = true;
}


/* Enter a moongate and teleport to a new location.
 * (step_delay 0 = default speed)
 */
void Party::walk(Obj *moongate, MapCoord *teleport, uint32 step_delay)
{
    MapCoord walkto(moongate->x, moongate->y, moongate->z);
    if(in_vehicle)
        U6ObjListBridge::get()->vehicle_untranslated("entering a moongate while aboard (the original's 0x275BD does nothing aboard; plan 107d)");
    // [U6 orig] plan 109 §496: 0x18668(1)'s 0x183B2(1) - the riders get off before the walk (see the other walk)
    if(game->get_game_type() == NUVIE_GAME_U6 && !in_vehicle && !U6ObjListBridge::get()->active()
       && !static_cast<U6UseCode *>(game->get_usecode())->u6_party_dismount())
        return;
    u6_walk_old_centre();
    TimedPartyMove *walk;
    if(step_delay)
        walk = new TimedPartyMove(&walkto, teleport, moongate, step_delay);
    else
        walk = new TimedPartyMove(&walkto, teleport, moongate);

    walk->acquire_walk_pause(); // other actors and user input remain paused until this walk releases them
    // view will snap back to player after everyone has moved
    game->get_player()->set_mapwindow_centered(false);
    autowalk = true;
}



/* Automatically walk (timed) to vehicle. (step_delay 0 = default speed)
 */
bool Party::enter_vehicle(Obj *ship_obj, uint32 step_delay)
{
    MapCoord walkto(ship_obj->x, ship_obj->y, ship_obj->z);

    if(!dismount_from_horses()) return false;

    TimedPartyMove *walk;
    if(step_delay)
        walk = new TimedPartyMoveToVehicle(&walkto, ship_obj, step_delay);
    else
        walk = new TimedPartyMoveToVehicle(&walkto, ship_obj);

    walk->acquire_walk_pause(); // other actors and user input remain paused until this walk releases them
    // view will snap back to player after everyone has moved
    game->get_player()->set_mapwindow_centered(false);
    autowalk = true;
    return true;
}

void Party::exit_vehicle(uint16 x, uint16 y, uint16 z)
{
	if(is_in_vehicle() == false)
		return;

	U6ObjListBridge::get()->vehicle_untranslated("the emergency exit (Party::exit_vehicle: 0x1890C / 0x18668 aboard leave the vehicle record on the map - recorded, plan 107d)");
	Actor *vehicle_actor = actor_manager->get_actor(0);

    show();
    vehicle_actor->unlink_surrounding_objects();
    vehicle_actor->hide();
    vehicle_actor->set_worktype(0);

    Player *player = game->get_player();

    player->set_actor(get_actor(0));
    player->move(x,y,z, false);
    vehicle_actor->obj_n = 0;//OBJ_U6_NO_VEHICLE;
    vehicle_actor->frame_n = 0;
    vehicle_actor->init();
    vehicle_actor->move(0,0,0,ACTOR_FORCE_MOVE);

    set_in_vehicle(false);
}

Obj *Party::u6_leave_vehicle_raw()
{
	Actor *v = actor_manager->get_actor(0);
	Obj *made = NULL;
	if(v && (v->get_obj_n() == OBJ_U6_SKIFF || v->get_obj_n() == OBJ_U6_RAFT))
	{
		made = v->make_obj();
		made->qty = v->get_hp();   // [U6 orig] 0x274B5: the new record's quantity byte from 66E4[0] (hull / HP)
		made->quality = 0;
	}
	if(v)
	{
		v->unlink_surrounding_objects();
		v->hide();
		v->set_worktype(0);
		v->obj_n = 0; //OBJ_U6_NO_VEHICLE
		v->frame_n = 0;
		v->init();
		v->u6_place(0, 0, 0);
	}
	in_vehicle = false;
	return made;
}

void Party::set_in_vehicle(bool value)
{
 in_vehicle = value;
 if(game && game->get_player()) { game->get_player()->u6_alias = false; game->get_player()->u6_past = 0; } // plan 109 S15b-2a: boarding / leaving rewrites 2C54
 if(vehicles_change_music)
   update_music();
 if(value)
 {
  if(in_combat_mode == true)
    set_in_combat_mode(false); // break off combat when boarding a vehicle
 }

 return;
}

/* Done automatically walking, return view to player character.
 */
void Party::stop_walking(bool force_music_change, const void *u6_pause_owner)
{
    game->get_player()->set_mapwindow_centered(true);
    if(game->get_game_type()==NUVIE_GAME_U6 && u6_pause_owner)
    {
        game->u6_effect_pause(u6_pause_owner,PAUSE_WORLD,false);
        game->u6_effect_user_pause(u6_pause_owner,false);
    }
    else
    {
        game->unpause_world(); // allow user input, unfreeze actors
        game->unpause_user();
    }
    autowalk = false;
    if(force_music_change || vehicles_change_music)
        update_music();
}

bool Party::dismount_from_horses()
{
 UseCode *usecode = Game::get_game()->get_usecode();

 for(uint32 m = 0; m < num_in_party; m++)
   {
    if(member[m].actor->obj_n == OBJ_U6_HORSE_WITH_RIDER)
      {
       if(game->get_game_type() == NUVIE_GAME_U6)
       {
         if(!static_cast<U6UseCode *>(usecode)->u6_dismount(member[m].actor)) return false;
         continue;
       }
       Obj *my_obj = member[m].actor->make_obj();
       usecode->use_obj(my_obj, member[m].actor);
       delete_obj(my_obj);
      }
   }

 return true;
}

Actor *Party::get_slowest_actor()
{
    Actor *actor = 0;
    sint8 begin = get_leader();
    if(begin >= 0)
    {
        actor = member[begin].actor;
        sint8 moves = actor->get_moves_left();
        for(uint32 m = begin+1; m < num_in_party; m++)
        {
            sint8 select_moves = member[m].actor->get_moves_left();
            if(member[m].actor->is_immobile() == false && (select_moves < moves))
            {
                moves = select_moves;
                actor = member[m].actor;
            }
        }
    }
    return actor;
}

/* Gather everyone around a campfire to Rest. */
void Party::rest_gather()
{
    Actor *player_actor = get_leader_actor();
    if(player_actor)
    {
      MapCoord player_loc = player_actor->get_location();
      if(game->get_game_type() == NUVIE_GAME_U6)
      {
        // [U6 orig] 0x3A44A/0x3A4A5 (plan 109i-41a-2): the campfire and the gathering are on the centre ds:2C56/2C58, which
        // keeps its value until the rest's end (0x3A867) - fixed here, as the gathering moves the selected actor
        MapWindow *mw = game->get_map_window();
        player_loc.z = game->get_player()->get_actor()->get_z();
        mw->u6_effect_centre(player_loc.x, player_loc.y);
        mw->u6_centre_override(true, player_loc.x, player_loc.y);
      }
      // [U6 orig] plan 109i-43-1: with the shadow list the campfire is the original's record (0x3A475)
      if(rest_campfire_token) game->get_egg_manager()->unwatch_object(rest_campfire, rest_campfire_token);
      rest_campfire_token = 0;
      rest_campfire = NULL;
      if(game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active() && !in_vehicle)
        U6ObjListBridge::get()->rest_begin(&rest_campfire, player_loc.x, player_loc.y, player_loc.z);
      if(rest_campfire == NULL)
      {
      rest_campfire = new_obj(OBJ_U6_CAMPFIRE,1, player_loc.x,player_loc.y,player_loc.z);
      rest_campfire->set_temporary();
      rest_campfire->qty = 1; //this is set so the campfire may be destroyed by being attacked.
      game->get_obj_manager()->add_obj(rest_campfire, true); // addOnTop
      }
      if(game->get_game_type() == NUVIE_GAME_U6 && rest_campfire)
        rest_campfire_token = game->get_egg_manager()->watch_object(rest_campfire);

      bool follow_before = game->get_player()->is_mapwindow_centered();
      game->get_player()->set_mapwindow_centered(false);
      bool original_gather = game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active();
      if(!original_gather) game->pause_user();
      new TimedRestGather(player_loc.x, player_loc.y, follow_before);
    }
}

/* Start Resting for the specified number of hours, optionally with a party
 * member standing guard. */
void Party::rest_sleep(uint8 hours, Actor *guard)
{
    // FIXME: change music to Stones when asking "How many hours?", change to
    // a random song when finished camping (or if cancelled)
    // plan 109i-42 §117: only a campfire still alive (a resurrection inside the gathering can have cleaned it up)
    Obj *fire = rest_campfire;
    if(rest_campfire_token)
    {
        EggManager *eggs = game->get_egg_manager();
        if(!eggs->object_alive(rest_campfire, rest_campfire_token))
            fire = NULL;
        eggs->unwatch_object(rest_campfire, rest_campfire_token);
        rest_campfire_token = 0;
    }
    new TimedRest(hours, guard, fire);
}

/* [U6 orig] plan 113o O3: 0x3A1DD's loops read ds:3533[k] each time. From the 22nd on it is a byte of the records' words, which the
 * slots before it can have written: the words go to the model, the members past the 16th are made of the bytes again */
Actor *Party::u6_slot_actor(int k)
{
 if(k < 0 || k >= num_in_party) return NULL;
 if(num_in_party > 16 && U6ObjListBridge::get()->active())
   {
    U6ObjListBridge::get()->sync_payload();
    u6_past_refresh();
   }
 return member[k].actor;
}

std::string Party::u6_slot_name(int k)
{
 U6ObjListBridge *b = U6ObjListBridge::get();
 if(!b->active())
   return k >= 0 && k < num_in_party ? member[k].name : "";
 u6_raw_sync();
 std::string s;
 for(int a = 0x3236 + 14 * k; ; a++)
   {
    const int c = b->ds_get(a);
    if(c < 0) { b->stop("a party member's name runs into a variable whose bytes are not known (not translated)"); return s; }
    if(c == 0) return s;
    s += (char)c;
   }
}

/* [U6 orig] FUN_39c8_00d3 (0x39D53), called by cmd_rest 0x3A1DD: fails ("-Only in the wilderness!") when any
 * [U6 orig] base map tile (0x18C09, objects not looked at) of the 11x11 square around the leader has tileflag1
 * [U6 orig] 0x04 (wall) together with a wall-direction bit (0xF0), or when the leader's own map tile is water
 * [U6 orig] (tileflag1 0x01) and the party is not aboard a vehicle (leader slot != member count). nuvie's
 * [U6 orig] MapWindow::in_town() only looked at the tiles currently visible on screen and had no water rule. */
bool Party::u6_rest_not_wilderness(MapCoord loc)
{
	Map *map = game->get_game_map();
	for(sint16 x = (sint16)loc.x - 5; x <= (sint16)loc.x + 5; x++)
		for(sint16 y = (sint16)loc.y - 5; y <= (sint16)loc.y + 5; y++)
		{
			Tile *t = map->get_tile((uint16)x, (uint16)y, loc.z, true); // wraps
			if(t && (t->flags1 & TILEFLAG_WALL) && (t->flags1 & TILEFLAG_WALL_MASK))
				return true;
		}
	Tile *t = map->get_tile(loc.x, loc.y, loc.z, true);
	return(t && (t->flags1 & TILEFLAG_WATER) && !is_in_vehicle());
}

bool Party::can_rest(std::string &err_str)
{
	Map *map = game->get_game_map();
	Player *player = game->get_player();
	Actor *pActor = player->get_actor();
	MapCoord loc = pActor->get_location();
	// [U6 orig] 0x39D53/0x39DE0/0x39EA6/0x39F44 read the centre ds:2C56/2C58 (plan 109i-41a-2); the level stays
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		game->get_map_window()->u6_effect_centre(loc.x, loc.y);

	ActorList *enemies = 0;
	ActorList *all_actors = 0;

	if(is_in_combat_mode())
	{
		if(Game::get_game()->get_game_type() == NUVIE_GAME_SE)
			err_str = "\nNot while in Combat mode!";
		else if(Game::get_game()->get_game_type() == NUVIE_GAME_MD)
			err_str = "- Not while in Combat!";
		else
			err_str = "-Not while in Combat!";
	}
	// [U6 orig] 0x3A222: ds:2C54 == ds:8E50 (Player::u6_aboard, plan 109i-42 §210) and roster[2C54]'s type not 0x19C
	else if((Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? player->u6_aboard() : is_in_vehicle())
			&& pActor->get_obj_n() != OBJ_U6_SHIP) // player is a vehicle
		err_str = "-Can not be repaired!";
	else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6
	        && u6_rest_not_wilderness(loc))
		err_str = "-Only in the wilderness!";
	// [U6 orig] cmd_rest 0x3A1DD uses FUN_39c8_0160 (0x39DE0): EVIL/CHAOTIC records inside an 8-aligned 39x39
	// [U6 orig] box around the leader, regardless of party/visibility (ActorManager::u6_rest_foes_near).
	// [U6 orig] find_enemies (radius 24, alignment relative to the player, party/invisible excluded) stays for
	// [U6 orig] the other games.
	else if((Game::get_game()->get_game_type() == NUVIE_GAME_U6 && actor_manager->u6_rest_foes_near(loc))
	        || (Game::get_game()->get_game_type() != NUVIE_GAME_U6 && (enemies = pActor->find_enemies())))
	{
		if(Game::get_game()->get_game_type() == NUVIE_GAME_MD)
			err_str = "\nNot while foes are near!";
		if(Game::get_game()->get_game_type() == NUVIE_GAME_SE)
			err_str = "- Not while foes are near!";
		else
			err_str = "-Not while foes are near!";
	}
	// [U6 orig] cmd_rest 0x3A1DD -> FUN_39c8_0226 (0x39EA6): any record 0..255 with obj_n != 0, not in the party,
	// [U6 orig] |dx| < 6 and |dy| < 6 (raw difference, no wrap), same z and obj_n != 430 (riderless horse). No
	// [U6 orig] vehicle bypass and no alive test. Other games keep nuvie's distance/party filters.
	else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? actor_manager->u6_rest_others_near(loc)
	        : ((all_actors = actor_manager->filter_party(actor_manager->filter_distance(actor_manager->get_actor_list(),
			loc.x,loc.y,loc.z, 5)))
			&& !all_actors->empty() && !is_in_vehicle()))
	{
		if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
			err_str = "-Not while others are near!";
		else
			err_str = "\nIt's too noisy to sleep here!";
		delete all_actors;
	}
	else if(!player->in_party_mode())
		err_str = "-Not in solo mode!";
	// [U6 orig] cmd_rest 0x3A1DD -> FUN_39c8_02c4 (0x39F44): every square of the 3x3 box around the leader
	// [U6 orig] must pass can_move_to(0x25D7F) for the CURRENT leader record - the vehicle actor when the party
	// [U6 orig] is aboard, so a ship needs open water all around; the mover itself and other party members
	// [U6 orig] do not block. Other games keep nuvie's terrain-only check (skipped in a vehicle).
	else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? !u6_rest_room(loc)
	        : (!is_in_vehicle() && !map->is_passable(loc.x-1,loc.y-1,loc.x+1,loc.y+1,loc.z)
	           && Game::get_game()->get_game_type() != NUVIE_GAME_SE))
		err_str = "-Not enough room!";
	else if(is_horsed())
		err_str = "-Dismount first!";
	else
		return true;
	delete enemies;
	return false;
}

/* [U6 orig] FUN_39c8_0309 (ours 0x39F89, 119 instructions; Ghidra's export of it is corrupt, read from IDA):
 *   type = {WOLF 351, SNAKE 358, GIANT_RAT 342, GREMLIN 353}[rand(0..3)]; n = rand(1..8); hit = 0
 *   for each of n: a = create_temp_actor(z, 0, 0, type)        (stats from the actor type table)
 *       up to 8 tries: d = rand(0..3), r = rand(0..10):
 *           d=0: x = lx-6,   y = ly+r-6 | d=1: x = lx+r-6, y = ly-7 | d=2: x = lx+7, y = ly+r-6 | d=3: x = lx+r-6, y = ly+6
 *           stop when can_move_to(y, x, a)
 *       no spot -> delete a; else obj_move_to(z, y, x, a), alignment = EVIL, worktype = 8 (ASSAULT), hit = 1
 *   return hit
 * nuvie: Actor::check_move stands in for can_move_to(actor). */
bool Party::u6_rest_ambush()
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 U6ObjListBridge::CallOwner owner(bridge);
 const bool was_active = bridge->active();
 static const uint16 types[4] = { OBJ_U6_WOLF, OBJ_U6_SNAKE, OBJ_U6_GIANT_RAT, OBJ_U6_GREMLIN };
 MapCoord loc = game->get_player()->get_actor()->get_location();
 game->get_map_window()->u6_effect_centre(loc.x, loc.y); // [U6 orig] 0x3A03B..0x3A078: around the centre (plan 109i-41a-2)
 uint16 type = types[U6ObjListBridge::code_rand() % 4];
 uint8 count = U6ObjListBridge::code_rand() % 8 + 1;
 bool hit = false;

 for(uint8 c = 0; c < count; c++)
  {
   Actor *a = NULL;
   bool cancelled = false;
   bool made = actor_manager->create_temp_actor(type, 0, 0, 0, loc.z, ACTOR_ALIGNMENT_EVIL, 8, &a, false, &cancelled);
   if(cancelled || !owner.same() || (was_active && !bridge->active())) return false;
   if(bridge->omon_last >= 0)
     { // [U6 orig] plan 112r: made of an object record - 0x39F89 goes on with it as with any
      const int r = bridge->omon_last;
      bool there = false;
      for(uint8 attempt = 0; attempt < 8 && !there; attempt++)
       {
        const uint8 d = U6ObjListBridge::code_rand() % 4;
        const sint16 k = U6ObjListBridge::code_rand() % 11;
        const sint16 sx = d == 0 ? loc.x - 6 : d == 2 ? loc.x + 7 : loc.x + k - 6;
        const sint16 sy = d == 1 ? loc.y - 7 : d == 3 ? loc.y + 6 : loc.y + k - 6;
        const int ok = bridge->omon_can(r, sx, sy);
        if(ok < 0) return false;
        if(ok) { if(!bridge->omon_move(r, sx, sy) || !bridge->omon_own(r, (ACTOR_ALIGNMENT_EVIL - 1) << 5, 8)) return false; there = hit = true; }
       }
      if(!there && !bridge->omon_unmake(r)) return false;
      continue;
     }
   if((!made || a == NULL) && bridge->no_slot() && actor_manager->u6_next_free_actor() < 0)
     {
      // [U6 orig] plan 112n: no free actor record - 0x39FF5's constructor gives -1 and 0x39F89 goes on with it: the same tries
      // with the same random numbers; on a free square 0x1B26F(-1) returns at once, ds:9FAA and the byte before the worktype
      // table are written (read by no named code) and the ambush counts as made, though nobody is there
      for(uint8 attempt = 0; attempt < 8; attempt++)
       {
        const uint8 d = U6ObjListBridge::code_rand() % 4;
        const sint16 r = U6ObjListBridge::code_rand() % 11;
        const sint16 sx = d == 0 ? loc.x - 6 : d == 2 ? loc.x + 7 : loc.x + r - 6;
        const sint16 sy = d == 1 ? loc.y - 7 : d == 3 ? loc.y + 6 : loc.y + r - 6;
        const int ok = bridge->no_slot_can_move(WRAPPED_COORD(sx, loc.z), WRAPPED_COORD(sy, loc.z));
        if(getenv("U6_SELFTEST")) fprintf(stderr, "SELFTEST NOSLOT %d %d %d,%d,%d %d\n", c, attempt, WRAPPED_COORD(sx, loc.z), WRAPPED_COORD(sy, loc.z), loc.z, ok);
        if(ok < 0) return false;
        if(ok) { hit = true; break; }
       }
      continue;
     }
   if(!made || a == NULL)
     {
      // [U6 orig] plan 109i-40e1: 0x39FF5's constructor gives -1 when no actor record is free and the ambush goes on with
      // it - its placement test reads the mover's type from objw[-1] = ds:3546, the worktype table pointer's segment
      // (0x3A086 -> 0x25D97): the shadow list stops there (user decision: far pointer aliases stop)
      if(bridge->active())
        bridge->stop(bridge->model().actor_free_n == 0
                     ? "rest ambush: no free actor - the original goes on with actor record -1 and reads its type from ds:3546, the worktype table pointer's segment (0x3A086 -> 0x25D97)"
                     : "rest ambush: nuvie found no free actor but the model's actor free chain has one");
      continue;
     }
   bool placed = false;
   uint16 x = 0, y = 0;
   for(uint8 attempt = 0; attempt < 8 && !placed; attempt++)
    {
     uint8 d = U6ObjListBridge::code_rand() % 4;
     sint16 r = U6ObjListBridge::code_rand() % 11;
     sint16 sx, sy;
     switch(d)
      {
       case 0:  sx = loc.x - 6;     sy = loc.y + r - 6; break;
       case 1:  sx = loc.x + r - 6; sy = loc.y - 7;     break;
       case 2:  sx = loc.x + 7;     sy = loc.y + r - 6; break;
       default: sx = loc.x + r - 6; sy = loc.y + 6;     break;
      }
     x = WRAPPED_COORD(sx, loc.z);
     y = WRAPPED_COORD(sy, loc.z);
     if(a->check_move(x, y, loc.z))
       placed = true;
    }
   if(!placed)
    {
     actor_manager->clear_actor(a);
     continue;
    }
   a->move(x, y, loc.z, ACTOR_FORCE_MOVE);
   a->set_alignment(ACTOR_ALIGNMENT_EVIL);
   a->set_worktype(8);
   hit = true;
  }
 return hit;
}

bool Party::is_horsed()
{
    for(int p=0; p<num_in_party; p++)
        if(member[p].actor->get_obj_n() == OBJ_U6_HORSE_WITH_RIDER)
            return true;
    return false;
}

bool Party::is_everyone_horsed()
{
	for(int p=0; p<num_in_party; p++)
	        if(member[p].actor->get_obj_n() != OBJ_U6_HORSE_WITH_RIDER)
	            return false;
	    return true;
}

Obj *Party::get_food()
{
    for(int p=0; p<num_in_party; p++)
    {
        Obj *food = member[p].actor->inventory_get_food();
        if(food)
            return food;
    }
    return 0;
}

void Party::set_combat_target(uint8 member_num, Actor *target)
{
	if(num_in_party <= member_num)
		return;

	member[member_num].target.type = TARGET_ACTOR;
	member[member_num].target.actor_num = target->get_actor_num();
}

void Party::set_combat_target(uint8 member_num, MapCoord target)
{
	if(num_in_party <= member_num)
		return;

	member[member_num].target.type = TARGET_LOCATION;
	member[member_num].target.loc = target;
}

void Party::clear_combat_target(uint8 member_num)
{
	if(member_num >= PARTY_MAX_MEMBERS)
		return;

	member[member_num].target.type = TARGET_NONE;
	member[member_num].target.loc = MapCoord();
	member[member_num].target.actor_num = 0;
}

CombatTarget Party::get_combat_target(uint8 member_num)
{
	if(num_in_party <= member_num)
	{
		CombatTarget noTarget;
		noTarget.type = TARGET_NONE;
		noTarget.loc = MapCoord();
		noTarget.actor_num = 0;
		return noTarget;
	}

	return member[member_num].target;
}

void Party::update_light_sources()
{
	lightsources = 0;
	for(int i=0;i< num_in_party;i++) {
		for (int j=0; j < member[i].actor->get_num_light_sources(); j++)
			add_light_source();
	}
	if(game->get_event()->using_control_cheat()) {
		for(int i=0; i < game->get_player()->get_actor()->get_num_light_sources(); i++)
			add_light_source();
	}
	game->get_map_window()->updateAmbience();
}

bool Party::has_light_source()
{
	if(!game->get_player()->get_actor())
		return false;
	if(lightsources > 0) { // the original engine didn't care about distance
		if(game->get_event()->using_control_cheat()) {
			if(game->get_player()->get_actor()->get_num_light_sources() > 0)
				return true;
			else
				return false; 
		}
		for(int i=0;i< num_in_party;i++) {
			if(member[i].actor->get_num_light_sources() > 0) {
				if(!game->get_map_window()->tile_is_black(member[i].actor->x, member[i].actor->y)
				   && member[i].actor->is_nearby(game->get_player()->get_actor())) // within 5 tiles of player
					return true;
			}
		}
	}
	return false;
}
