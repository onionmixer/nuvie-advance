/*
 *  player.cpp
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

#include "Configuration.h"
#include "U6misc.h"
#include "NuvieIO.h"
#include "ActorManager.h"
#include "Actor.h"
#include "ObjManager.h"
#include "MapWindow.h"
#include "GameClock.h"
#include "MsgScroll.h"
#include "TileManager.h"
#include "Party.h"
#include "Objlist.h"
#include "U6objects.h"
#include "U6WorkTypes.h"
#include "SoundManager.h"
#include "Weather.h"
#include "Script.h"
#include "Event.h"
#include "U6UseCode.h"
#include "Player.h"
#include "U6Actor.h"
#include "U6ObjListBridge.h"

#define PLAYER_BASE_MOVEMENT_COST 5

Player::Player(Configuration *cfg)
{
 config = cfg;
 config->value("config/GameType",game_type);

 clock = NULL;
 party = NULL;
 actor = NULL;
 actor_manager = NULL;
 obj_manager = NULL;
 map_window = NULL;
 u6_attack_record = -1; // [U6 orig] ds:04A7's initial FFFF (file 0x31117)
 u6_attack_key = false;
 karma = 0;
 gender = 0;
 u6_walk_blocked = false;
 u6_step_updated = false;
 questf = 0;
 gargishf = 0;
 alcohol = 0;
 current_weapon = 0;
 party_mode = false;
 mapwindow_centered = false;
}

bool Player::init(ObjManager *om, ActorManager *am, MapWindow *mw, GameClock *c, Party *p)
{

 clock = c;
 actor_manager = am;
 obj_manager = om;
 map_window = mw;
 party = p;
 
 current_weapon = -1;
 
 init();

 return true;
}

void Player::init()
{
 u6_alias = false; // plan 109 S15b-2a
 u6_past = 0; // plan 112f R4c
 u6_cast_win = false; // plan 113o O4: a load inside the attack spell - its end puts no old 2C54 into this game
 actor = NULL;

 party_mode = true;
 mapwindow_centered = true;
}

bool Player::load(NuvieIO *objlist)
{
 u6_alias = false; // plan 109 S15b-2a (the loaded alias is the vehicle flag, §208)
 uint8 solo_member_num = OBJLIST_PARTY_MODE;

 init();

// We can get the name from the player actor. --SB-X
/* objlist->seek(0xf00);

 objlist->readToBuf((unsigned char *)name,14); // read in Player name.*/

 if(game_type == NUVIE_GAME_U6)
   {
    objlist->seek(OBJLIST_OFFSET_U6_QUEST_FLAG); // U6 Quest Flag
    questf = objlist->read1();

    objlist->seek(OBJLIST_OFFSET_U6_KARMA); // Player Karma.
    karma = objlist->read1();

    objlist->seek(OBJLIST_OFFSET_U6_ALCOHOL); // Alcohol consumed
    alcohol = objlist->read1();

    objlist->seek(OBJLIST_OFFSET_U6_GARGISH_LANG); // U6 Gargish Flag
    gargishf = objlist->read2();

    objlist->seek(OBJLIST_OFFSET_U6_SOLO_MODE); //Party Mode = 0xff other wise it is solo mode party member number starting from 0.
    solo_member_num = objlist->read1();
    
    objlist->seek(OBJLIST_OFFSET_U6_GENDER); // Player Gender.
    gender = objlist->read1();
   }

 if(game_type == NUVIE_GAME_MD)
   {
    objlist->seek(OBJLIST_OFFSET_MD_GENDER); // Player Gender.
    gender = objlist->read1();
   }

 if(game_type == NUVIE_GAME_U6 && U6ObjListBridge::get()->loading_original())
   {
    uint8 selected = 0; bool aboard = false;
    if(!U6ObjListBridge::get()->original_load_actor(objlist, selected, aboard)) return false;
    // 14DAF restores selected 2C54 independently of WT and signed solo-mode 2CC3. This is a load, not
    // a command to switch modes: preserve both actors' saved WTs and accept immobile/charmed selections.
    u6_solo_mode = solo_member_num;
    party_mode = (sint8)solo_member_num < 0;
    set_actor(actor_manager->get_actor(selected), true);
    {   // plan 109 §379: 0x14DAF's 2C54 is the saved slot byte (file 0x1BFB) itself
     uint32 pos = objlist->position();
     objlist->seek(0x1BFB); int sl = objlist->read1(); objlist->seek(pos);
     if(sl < (int)party->get_party_size() && party->get_actor((uint8)sl) == actor) u6_sel_slot = (sint8)sl;
    }
   }
 else if(solo_member_num == OBJLIST_PARTY_MODE)
   {
    party_mode = true;
    set_party_mode(find_actor());
   }
 else
    set_solo_mode(party->get_actor(solo_member_num), false, solo_member_num);

 return true;
}

bool Player::save(NuvieIO *objlist)
{
 if(game_type == NUVIE_GAME_U6)
   {
    objlist->seek(OBJLIST_OFFSET_U6_QUEST_FLAG); // U6 Quest Flag
    objlist->write1(questf);

    objlist->seek(OBJLIST_OFFSET_U6_KARMA); // Player Karma.
    objlist->write1(karma);

    objlist->seek(OBJLIST_OFFSET_U6_ALCOHOL); // Alcohol consumed
    objlist->write1(alcohol);

    objlist->seek(OBJLIST_OFFSET_U6_GARGISH_LANG); // U6 Gargish Flag
    objlist->write2(gargishf);

    objlist->seek(OBJLIST_OFFSET_U6_SOLO_MODE); // solo member num.
    if(U6ObjListBridge::get()->active())
      objlist->write1(u6_solo_mode);
    else if(party_mode)
      objlist->write1(OBJLIST_PARTY_MODE); // 0xff
    else
      objlist->write1(u6_selected_slot()); //write the party member number of the solo actor
    
    objlist->seek(OBJLIST_OFFSET_U6_GENDER); // Player Gender.
    objlist->write1(gender);
   }

 if(game_type == NUVIE_GAME_MD)
   {
    objlist->seek(OBJLIST_OFFSET_MD_GENDER); // Player Gender.
    objlist->write1(gender);
   }

 return true;
}

Actor *Player::find_actor()
{

    for(uint32 p=0; p < ACTORMANAGER_MAX_ACTORS; p++)
    {
        Actor *actor = actor_manager->get_actor(p);
        if(actor->get_worktype() == 0x02 && actor->is_immobile() == false) // WT_U6_PLAYER
            return(actor);
    }

    sint8 party_leader = party->get_leader();

    if(party_leader != -1)
    	return party->get_actor(party_leader);

    return(actor_manager->get_avatar());
}


// keep MapWindow focused on Player actor, or remove focus
void Player::set_mapwindow_centered(bool state, bool refresh)
{
 uint16 x,y;
 uint8 z;

 mapwindow_centered = state;
 if(mapwindow_centered == false || !refresh)
    return;
 map_window->centerMapOnActor(actor); // center immediately

 get_location(&x,&y,&z);
 actor_manager->updateActors(x,y,z);
 obj_manager->update(x,y,z); // spawn eggs when teleporting. eg red moongate.
}

sint8 Player::u6_selected_slot()
{
    if(u6_sel_slot >= 0 && u6_sel_slot < (sint8)party->get_party_size() && party->get_actor((uint8)u6_sel_slot) == actor)
        return u6_sel_slot;
    return party->get_member_num(actor);
}

void Player::set_actor(Actor *new_actor, bool preserve_worktype)
{
    MsgScroll *scroll = Game::get_game()->get_scroll();
    if(new_actor == NULL)
    {
      return;
    }
    if(game_type == NUVIE_GAME_U6 && new_actor->get_actor_num() == 0 && U6ObjListBridge::get()->active() && U6ObjListBridge::get()->ghost0)
    {   // plan 109 §458: the turn loop (or a command) would select record 0 - the vehicle the party left, its worktype 2
      U6ObjListBridge::get()->vehicle_untranslated("selecting record 0 left on the map as the vehicle the party left (plan 107d)");
      return;
    }
    if(new_actor == actor && u6_past_count())
        return;                                          // [U6 orig] plan 112f R4c: 0x2AE55 - roster[2C54] is that record already
    u6_past = 0;
    u6_sel_slot = -1; // plan 109 §379: a selection by actor is the first slot holding it
    u6_alias = false; // plan 109 S15b-2a: a selection write (0x13AE6 and its kin) ends the runtime alias
    
    if(actor != NULL && !preserve_worktype)
    {
      if(party->contains_actor(actor))
        actor->set_worktype(0x01); //WT_U6_IN_PARTY
      // [U6 orig] plan 131 U11: 0x13AE6 writes no worktype - the vehicle the party is raised from keeps 0x2722E's 2 (leaving
      // one, 0x274B5, writes the 0 itself)
      else if(!(game_type == NUVIE_GAME_U6 && actor->get_actor_num() == 0 && party->is_in_vehicle() && U6ObjListBridge::get()->active()))
        actor->set_worktype(0x00); //no worktype
    }
    bool same_actor = (actor == new_actor);
    // [U6 orig] plan 109i-41a: selecting another member (0x13B10) or a boarding sets the centre to the new selected
    // actor's square; 'Break off combat' (0x141A7) and leaving a vehicle (0x274B5) write no centre - there the
    // centre keeps its value (taken before the selected actor changes, as "the selected actor's square" would move)
    bool u6c = !same_actor && game_type == NUVIE_GAME_U6 && map_window;
    uint16 kx = 0, ky = 0;
    bool keep_value = u6c && u6_keep_centre && !map_window->u6_centre_on;
    if(keep_value)
        map_window->u6_effect_centre(kx, ky);
    if(!same_actor && Game::get_game()->get_game_type()==NUVIE_GAME_U6) U6ObjListBridge::get()->effect_enabled(1);
    actor = new_actor;
    if(u6c)
    {
        if(!u6_keep_centre)
            map_window->u6_centre_override(false);   // after the new actor: the model's ctr_x/ctr_y follow it
        else if(keep_value)
            map_window->u6_centre_override(true, kx, ky);
    }

    if(!preserve_worktype) actor->set_worktype(0x02); // WT_U6_PLAYER
    actor->delete_pathfinder();
    
    current_weapon = ACTOR_NO_READIABLE_LOCATION;
    u6_weapons.clear();
    map_window->centerCursor();
    if(same_actor)
        return;
    actor_manager->set_player(actor);
    std::string prompt = get_name();

    if(game_type==NUVIE_GAME_U6)
    {
      prompt += ":\n";
    }

    prompt += ">";

    scroll->set_prompt((char *)prompt.c_str());
}

/* [U6 orig] ds:2C54 == ds:8E50 (plan 109i-42 §209 / §210, docs/original-bugs/party-selector-alias.md). Boarding sets both
 * (0x27463-0x27474: selected = count, roster[count] = 0) and nuvie sets the party flag with actor 0 selected. The flag is
 * the test, not "the player is actor 0": the selector alias load (§208: selected == count with a party member in
 * roster[count]) sets the flag with that member selected, and an orange potion drunk aboard leaves nuvie's party
 * leader selected (U6UseCode use_potion) while the original's selection stays (0x32EC2 writes no 2C54). The live
 * alias (0x2D13D's restore while the party walks) is not made yet; it extends this function. */
/* [U6 orig] plan 109 S15b: roster[2C54] - inside the attack spell window the selector is the window's byte (0x10: the
 * caster in ds:3543; below: the raw roster bytes, ds:3542 after a first death) */
int Player::u6_selected_num()
{
    if(u6_cast_win)
    {
        if(u6_cast_sel == 16 || (u6_cast_sel > 16 && !U6ObjListBridge::get()->active())) return u6_cast_caster;
        if(u6_cast_sel > 16) return U6ObjListBridge::get()->ds_get(0x3533 + u6_cast_sel);   // plan 113o O4: a member past the 17th (0x2A8DA)
        return u6_cast_sel >= 0 ? party->u6_raw_roster()[u6_cast_sel] : -1;
    }
    return actor ? actor->get_actor_num() : -1;
}

/* [U6 orig] plan 109 S15b / S15e: 2C54 = S written back (the attack spell window 0x2D58A) or left as it was (LEAVE
 * 0x1F048) after the roster shrank: S below the count selects the member now in slot S raw; S == the count with the
 * party on the map is the runtime alias (T = raw roster[S], the centre kept until T's first step attempt 0x278AA);
 * past the count nuvie's selection stays (0x2AB7A reselects at the next WT-2 turn; recorded) */
void Player::u6_restore_selector(int S, const char *why)
{
    Game *g = Game::get_game();
    int n = party->get_party_size();
    if(S < 0)
        return;
    if(S < n)
    {
        Actor *a = party->get_actor(S);
        if(a && a != actor) u6_select_raw(a);
        if(a) u6_sel_slot = (sint8)S; // plan 109 §379: 2C54 = S itself (a member twice in the roster)
    }
    else if(S == n && !party->is_in_vehicle())
    {
        uint16 cx, cy;
        MapWindow *mw = g->get_map_window();
        mw->u6_effect_centre(cx, cy);
        mw->u6_centre_override(true, cx, cy);
        Actor *t = g->get_actor_manager()->get_actor(party->u6_raw_roster()[S]);
        // [U6 orig] plan 109 S15b-2d-2: T = record 0 - nuvie's actor 0 is the model's record 0 (a leave / load emptied it)
        if(t && t->get_actor_num() == 0 && U6ObjListBridge::get()->active() && !U6ObjListBridge::get()->alias_record0_project(t))
            t = NULL;
        if(t) u6_set_alias(t);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST %s: the runtime alias (2C54 %d == count, T %d)\n", why, S, party->u6_raw_roster()[S]);
    }
    else if(!u6_aboard() && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST %s: 2C54 %d > count %d left as nuvie's selection (0x2AB7A reselects; recorded)\n", why, S, n);
}

bool Player::u6_death_selected(Actor *victim)
{
    if(!u6_cast_win && u6_alias)
        return false; // [U6 orig] plan 109 S15b-2b: 2C54 == 8E50 equals no slot (0x2C4D4); the post-compaction test ends it
    if(!u6_cast_win)
    {   // plan 109 §379: 0x2C4D4 compares 2C54 with the slot the death removes (the victim's first)
        sint8 kv = party->get_member_num(victim);
        return kv >= 0 && kv == u6_selected_slot();
    }
    sint8 k = party->get_member_num(victim);
    return k >= 0 && k == u6_cast_sel;
}

bool Player::u6_aboard()
{
    return (party->is_in_vehicle() && !u6_past_count()) || u6_alias; // plan 109 S15b-2a: the on-map runtime alias too
}

bool Player::u6_past_count()
{
    return u6_past > 0 && game_type == NUVIE_GAME_U6 && party->is_in_vehicle() && U6ObjListBridge::get()->active();
}

void Player::u6_past_stop(const char *what)
{
    if(!u6_past_count())
        return;
    U6ObjListBridge::get()->vehicle_untranslated((std::string(what) + " with 2C54 past the count on the ship (plan 112f R4c)").c_str());
    u6_past = 0;                                         // (nuvie's own way: aboard)
}

Actor *Player::get_actor()
{
 return actor;
}

void Player::get_location(uint16 *ret_x, uint16 *ret_y, uint8 *ret_level)
{
 actor->get_location(ret_x,ret_y,ret_level);
}

uint8 Player::get_location_level()
{
 // [U6 orig] plan 109 S15b-2d: ds:2C5A - in the alias with T = record 0, record 0 is parked on 0xE (0x274B5) while the
 // level stays the party's (the sky ribbon 0x1F4xx and the wind 0x132A6 read 2C5A)
 if(game_type == NUVIE_GAME_U6 && u6_alias && actor->id_n == 0 && U6ObjListBridge::get()->active())
   return (uint8)U6ObjListBridge::get()->model().level;
 // [U6 orig] plan 109 §496: a teleport parks the selected record on level 0xF (0x183B2) while ds:2C5A is already the
 // destination's level (0x18693) - the readers (the wind 0x132A6, the sky ribbon, 0x33271) read 2C5A, nuvie's view level
 if(game_type == NUVIE_GAME_U6 && actor->z == 0xF)
   {
    uint16 level;
    map_window->get_word_level(&level);
    return (uint8)level;
   }
 return actor->z;
}

const char *Player::get_name()
{
 // [U6 orig] plan 114a: the prompt (0x13C64, 0x1595D) and the status view (0x1D4DA, 0x1E2B5) print ds:3236 + 14 * slot itself: no 0x1D15C
 const int ran = U6ObjListBridge::ds_ran;
 const char *n = actor->get_actor_num() == ACTOR_VEHICLE_ID_N ? actor_manager->get_avatar()->get_name() : actor->get_name(true);
 U6ObjListBridge::ds_ran = ran;
 return n;
}


/* Add to Player karma. Handle appropriately the karma min/max limits. */
void Player::add_karma(uint8 val)
{
    karma = ((karma + val) <= 99) ? karma + val : 99;
}

/* Subtract from Player karma. Handle appropriately the karma min/max limits. */
void Player::subtract_karma(uint8 val)
{
    karma = ((karma - val) >= 0) ? karma - val : 0;
}

void Player::subtract_movement_points(uint8 points)
{
	Game::get_game()->get_script()->call_actor_subtract_movement_points(get_actor(), points);
}

const char *Player::get_gender_title()
{
  switch(game_type)
  {
  case NUVIE_GAME_U6 :
    if(gender == 0)
      return "milord";
    else
      return "milady";
  case NUVIE_GAME_MD :
    if(gender == 0)
      return "Sir";
    else
      return "Madam";
  default :
    break;
  }

  return "Sir"; //FIXME is this needed for SE?
}

bool Player::check_moveRelative(sint16 rel_x, sint16 rel_y, sint8 u6_dir)
{
	if(!actor->moveRelative(rel_x, rel_y, ACTOR_IGNORE_DANGER)) { /**MOVE**/
		ActorError *ret = actor->get_error();
		if(ret->err == ACTOR_BLOCKED_BY_ACTOR
		   && ret->blocking_actor && party->contains_actor(ret->blocking_actor) && ret->blocking_actor->is_immobile() == false)
		{
			// [U6 orig] player_move 0x2787E: a living party member on the destination square is moved to the
			// [U6 orig] player's square and turned to face the opposite direction; its movement points are
			// [U6 orig] not touched (nuvie's push zeroes them, so restore). No swap at all when the player or
			// [U6 orig] the blocking member is a mouse (obj 0x162). A member in combat worktype 3 (front) first
			// [U6 orig] tries step_toward(2*dest - player) (0x29317); if that moves it, there is no swap and the
			// [U6 orig] player walks into the freed square.
			Actor *member = ret->blocking_actor;
			bool swap = true;
			if(game_type == NUVIE_GAME_U6)
			{
				if(actor->get_obj_n() == OBJ_U6_MOUSE || member->get_obj_n() == OBJ_U6_MOUSE)
					swap = false;
				else if(member->get_worktype() == WORKTYPE_U6_COMBAT_FRONT)
				{
					MapCoord dest = member->get_location();
					MapCoord from = actor->get_location();
					Script::get_script()->call_actor_move_towards_loc(member, 2*dest.x - from.x, 2*dest.y - from.y);
					if(member->get_location() != dest)
						swap = false;
				}
			}
			if(swap && game_type == NUVIE_GAME_U6)
			{
				// [U6 orig] 0x27BE1-0x27BFC: the member is relocated to the player's square, then ds:17A3 = 1 and the
				// [U6 orig] facing 0x263D4 to (dir + 4) & 7 with the step direction before any slide (plan 102a; nuvie's
				// [U6 orig] push turned it first, towards the square).
				member->move(actor->x, actor->y, actor->z, ACTOR_FORCE_MOVE);
				if(u6_dir >= 0)
					static_cast<U6Actor *>(member)->u6_face((u6_dir + 4) & 7, true);
			}
			else if(swap)
				member->push(actor, ACTOR_PUSH_HERE);
		}
		if(!actor->moveRelative(rel_x, rel_y, ACTOR_IGNORE_DANGER)) /**MOVE**/
			return false;
	}
	return true;
}

/* [U6 orig] plan 109i-42 §39: 0x2787E after its passability test - a living party member on the destination steps
 * aside first (0x27B0A..0x27C11: worktype 3 steps ahead, else to the player's square, facing the other way), then
 * 0x1838C on the destination centre (0x27CDB), then the relocation 0x1B26F (0x27CEB), which tests neither
 * passability nor occupancy again: an actor the update put on the square (an egg) does not stop it.
 * [U6 orig] plan 109i-42 §42: no step-aside at all for a mouse mover (0x27B22); else the first member in party order
 * (0x27B32..0x27C0C: not the selected one, not dead 0x27B4A, not a mouse 0x27B5F) on the destination - a mouse, or
 * whoever is still there, ends up on the same square as the mover. */
bool Player::u6_step_commit(sint16 rel_x, sint16 rel_y, sint8 u6_dir, uint16 dx, uint16 dy, uint8 dz)
{
	U6ObjListBridge *bridge = U6ObjListBridge::get();
	const bool active = bridge->active();
	const unsigned generation = bridge->generation();
	auto intact = [&]() { return !active || (bridge->active() && bridge->generation() == generation); };
	uint16 level = bridge->active() ? uint16(bridge->model().level) : bridge->movement_level(actor, dz);
	Actor *member = NULL;
	if(actor->get_obj_n() != OBJ_U6_MOUSE)
	{
		// [U6 orig] 0x2787E:102-121 compares roster[i]'s record position bytes (6828 X / Y, 682A >> 4 == 2C5A) for
		// i != 2C54: aboard (2C54 == 8E50) no slot is left out and the members' records lie inside record 0 (their bytes
		// hold the parent word), so none steps aside - nuvie's hidden members keep the squares they had (plan 109: the
		// drunk check's stop, 1 in 4)
		const int sel = (active && u6_aboard()) ? -1 : party->get_member_num(actor);
		for(uint8 i = 0; i < party->get_party_size() && member == NULL; i++)
		{
			Actor *a = party->get_actor(i);
			if(!a || a->get_obj_n() == OBJ_U6_MOUSE || !a->is_alive())
				continue;
			if(active)
			{
				const int r = a->get_actor_num();
				const U6ObjList::Mem &mm = bridge->model();
				if(i != sel && a != actor && mm.X(r) == dx && mm.Y(r) == dy && mm.Z(r) == level)
					member = a;
			}
			else if(a != actor && a->get_x() == dx && a->get_y() == dy && a->get_z() == level)
				member = a;
		}
	}
	if(member)
	{
		bool swap = true;
		if(member->get_worktype() == WORKTYPE_U6_COMBAT_FRONT)
		{
			MapCoord dest = member->get_location();
			MapCoord from = actor->get_location();
			Script::get_script()->call_actor_move_towards_loc(member, 2*dest.x - from.x, 2*dest.y - from.y);
			if(!intact()) return false;
			if(member->get_location() != dest)
				swap = false;
		}
		if(swap)
		{
			// [U6 orig] plan 109 S15b-2 #12c: the alias's record 0 (parked on 0xE) swaps the member onto its old X/Y on 2C5A
			const bool alias_t0 = u6_alias && actor->id_n == 0 && active;
			member->move(actor->x, actor->y, alias_t0 ? (uint8)level : actor->z, ACTOR_FORCE_MOVE);
			if(!intact()) return false;
			if(u6_dir >= 0)
				static_cast<U6Actor *>(member)->u6_face((u6_dir + 4) & 7, true);
			if(!intact()) return false;
		}
	}
	if(bridge->active())
	{
		if(!bridge->player_step_cost(u6_dir)) return false;
		if(!intact()) return false;
		bridge->selftest_player_phase("cost");
		level = uint16(bridge->model().level); // fresh global after the step-aside/cost callbacks
	}
	map_window->u6_centre_override(true, dx, dy); // 27CCF: only after cost
	bridge->selftest_player_phase("update-before");
	actor_manager->updateActors(dx, dy, level);
	if(!intact()) return false;
	// [U6 orig] plan 109 F4c-1 A: a vehicle step - the update's write-out takes the step's last 0x25D7F's residue (dosbox
	// s347; the last query is the destination, a slide's axis square or a diagonal's corner, 2787E:51-91): a skiff, a raft
	// or a balloon (0x0F54(5) only, 2787E:138) and a ship in a wind (ds:2C53 >= 0: 0x0F54 with its table) - a becalmed ship runs
	// 0x28F67 on its own square instead (2787E:125-143), the on-foot step's cost: §290's residue (0xFF / the cleanup's)
	bool calm_ship = false;
	if(bridge->active() && (u6_aboard() || u6_past_count()) && actor->id_n == 0 && level == 0 && u6_lq_x >= 0) // (the record's type decides)
	{
		const int vt = bridge->model().objw[0] & 0x3FF;
		const bool wind = Game::get_game()->get_weather()->get_wind_dir() != NUVIE_DIR_NONE;
		// (a balloon: one 0x1A7 record, 0x34053:25; its direction the wind's, 2787E:25-44, cost 0x0F54(5))
		if(vt == OBJ_U6_SKIFF || vt == OBJ_U6_RAFT || vt == OBJ_U6_INFLATED_BALLOON || (vt == OBJ_U6_SHIP && wind))
			{ bridge->veh_step_x = dx; bridge->veh_step_y = dy; bridge->veh_q_x = u6_lq_x; bridge->veh_q_y = u6_lq_y; }
		else if(vt == OBJ_U6_SHIP)
			{ calm_ship = true; bridge->walk_scope++; }
	}
	obj_manager->u6_update(dx, dy, level, false); // 27CDB uses global 2C5A, independently of the packed actor layer
	bridge->veh_step_x = bridge->veh_step_y = bridge->veh_q_x = bridge->veh_q_y = -1;
	if(calm_ship) bridge->walk_scope--;
	bridge->selftest_player_phase("update-after");
	if(!intact()) return false;
	u6_step_updated = true;
	if(bridge->active())
	{
		bridge->selftest_player_phase("relocate-before");
		bool moved=actor->move(dx, dy, uint8(bridge->model().level & 15),
		                      (ActorMoveFlags)(ACTOR_U6_RELOCATE | ACTOR_IGNORE_DANGER | ACTOR_IGNORE_OTHERS));
		bridge->selftest_player_phase("relocate-after");
		return moved;
	}
	return actor->moveRelative(rel_x, rel_y, (ActorMoveFlags)(ACTOR_IGNORE_DANGER | ACTOR_IGNORE_OTHERS)); /**MOVE**/
}

// walk to adjacent square
void Player::moveRelative(sint16 rel_x, sint16 rel_y, bool mouse_movement)
{
 U6ObjListBridge::ds_ran |= U6ObjListBridge::RAN_STEP; // plan 114a
 U6ObjListBridge::CodeScope code(U6ObjListBridge::get(), U6RefCode::H_STEP); // plan 113s S3: 0x2787E
 // [U6 orig] §290: 0x2787E's on-foot step - its window change writes out with 0x199FF's residue (U6ObjList.h window)
 struct WalkScope { bool on; WalkScope(bool o) : on(o) { if(on) U6ObjListBridge::get()->walk_scope++; } ~WalkScope() { if(on) U6ObjListBridge::get()->walk_scope--; } };
 WalkScope walk_scope(game_type == NUVIE_GAME_U6 && !Game::get_game()->get_party()->is_in_vehicle());
 u6_lq_x = u6_lq_y = -1; // plan 109 F4c-1 A: set by this step's 0x25D7F checks only
	const uint8 raft_movement_tbl[] = {
			NUVIE_DIR_N, NUVIE_DIR_NE, NUVIE_DIR_N, NUVIE_DIR_NW, NUVIE_DIR_N, NUVIE_DIR_NE, NUVIE_DIR_NW, NUVIE_DIR_N,
			NUVIE_DIR_NE, NUVIE_DIR_NE, NUVIE_DIR_E, NUVIE_DIR_N, NUVIE_DIR_NE, NUVIE_DIR_E, NUVIE_DIR_NE, NUVIE_DIR_N,
			NUVIE_DIR_NE, NUVIE_DIR_E, NUVIE_DIR_SE, NUVIE_DIR_E, NUVIE_DIR_E, NUVIE_DIR_E, NUVIE_DIR_SE, NUVIE_DIR_NE,
			NUVIE_DIR_E, NUVIE_DIR_SE, NUVIE_DIR_SE, NUVIE_DIR_S, NUVIE_DIR_E, NUVIE_DIR_SE, NUVIE_DIR_S, NUVIE_DIR_SE,
			NUVIE_DIR_S, NUVIE_DIR_SE, NUVIE_DIR_S, NUVIE_DIR_SW, NUVIE_DIR_SE, NUVIE_DIR_S, NUVIE_DIR_S, NUVIE_DIR_SW,
			NUVIE_DIR_W, NUVIE_DIR_S, NUVIE_DIR_SW, NUVIE_DIR_SW, NUVIE_DIR_SW, NUVIE_DIR_S, NUVIE_DIR_SW, NUVIE_DIR_W,
			NUVIE_DIR_NW, NUVIE_DIR_W, NUVIE_DIR_SW, NUVIE_DIR_W, NUVIE_DIR_NW, NUVIE_DIR_SW, NUVIE_DIR_W, NUVIE_DIR_W,
			NUVIE_DIR_NW, NUVIE_DIR_N, NUVIE_DIR_W, NUVIE_DIR_NW, NUVIE_DIR_N, NUVIE_DIR_NW, NUVIE_DIR_W, NUVIE_DIR_NW
	};
	const uint8 ship_cost[8] = {0xA, 5, 3, 4, 5, 4, 3, 5};
	const uint8 skiff_cost[8] = {3, 4, 5, 7, 0xA, 7, 5, 4};

    MovementStatus movementStatus = CAN_MOVE;
	bool can_change_rel_dir = true;
	sint8 u6_step_dir = -1;
	bool u6_relocation_attempted = false;
	bool u6_original_cost = false;
	unsigned u6_step_generation = 0;
	auto u6_step_intact = [&]() { return !u6_original_cost || (U6ObjListBridge::get()->active()
		&& U6ObjListBridge::get()->generation() == u6_step_generation); };
	if(game_type == NUVIE_GAME_U6)
	{
		u6_walk_blocked = false; // [U6 orig] 0x278C4: ds:17AE is cleared first (plan 47)
		u6_step_updated = false;
		// [U6 orig] plan 109i-41a: 0x278AA/0x278C1 - every step attempt first sets the centre to the selected actor
		map_window->u6_centre_override(false);
		U6ObjListBridge::get()->selftest_player_phase("begin");
	}
	uint8 wind_dir = Game::get_game()->get_weather()->get_wind_dir();
    uint16 x, y;
    uint8 z;
    actor->get_location(&x, &y, &z);
	// [U6 orig] plan 109 S15b-2d-2: the alias's record 0 steps on the level 2C5A (0x2787E), not its own (parked 0xE)
	const bool u6_alias_t0 = game_type == NUVIE_GAME_U6 && u6_alias && actor->id_n == 0 && U6ObjListBridge::get()->active();
	if(u6_alias_t0)
		z = (uint8)U6ObjListBridge::get()->model().level;
	uint16 movement_level = game_type == NUVIE_GAME_U6 ? U6ObjListBridge::get()->movement_level(actor, z) : z;

	if(game_type == NUVIE_GAME_U6)
	{
		// [U6 orig] player_move 0x2787E:21-24 (0x278CA): alcohol (ds:2C70 = OBJLIST 0x1C17) > 3 and rand(0,1) != 0 ->
		// [U6 orig] "Hic!\n" (ds:1951) and the step goes in a random one of the 8 directions (rand(0,7)); never a
		// [U6 orig] standstill. Before the type tests (plan 109 S4b(d2)): every vehicle too - the raft then reads this
		// [U6 orig] direction (local_4), the balloon overwrites it with the wind. nuvie used 75% and rand%3-1 per axis.
		if(alcohol > 3 && U6ObjListBridge::code_rand()%2 != 0)
		{
			get_relative_dir(get_nuvie_dir_code(U6ObjListBridge::code_rand()%8), &rel_x, &rel_y); // stumble and change direction
			can_change_rel_dir = false;
			Game::get_game()->get_scroll()->display_string("Hic!\n");
		}
		if(actor->id_n == 0) // vehicle actor
    	{
    		if(actor->obj_n == OBJ_U6_INFLATED_BALLOON &&
    		   (!Game::get_game()->has_free_balloon_movement() || !party->has_obj(OBJ_U6_FAN, 0, false)))
    		{
    			can_change_rel_dir = false;
    			uint8 dir = get_reverse_direction(Game::get_game()->get_weather()->get_wind_dir());
    			if(dir == NUVIE_DIR_NONE)
    			{
    				Game::get_game()->get_scroll()->display_string("Thou canst not move without wind!\n");
    				Game::get_game()->get_scroll()->command_prompt();
    				actor->set_moves_left(0);
    				rel_x = 0;
    				rel_y = 0;
    			}
    			else
    			{
    				get_relative_dir(dir, &rel_x, &rel_y);
    			}
    		}
    		else if(actor->obj_n == OBJ_U6_RAFT)
    		{
    			// [U6 orig] player_move 0x2787E: on a raft the direction starts as the player's input; if the map
    			// [U6 orig] tile under the raft is a current tile (8..15) it becomes tile-8; with no wind that is
    			// [U6 orig] the move, otherwise ds:181A[cur*8 + (wind^4)] - on ANY tile, not only deep water
    			// [U6 orig] (nuvie used to let the player steer freely on shore tiles and defaulted to N on
    			// [U6 orig] deep water without a current). raft_movement_tbl equals ds:181A with the wind column
    			// [U6 orig] in nuvie direction codes (64/64 checked in Python).
    			sint8 in_dir = get_original_dir_code(get_direction_code(rel_x, rel_y));
    			uint8 dir = (in_dir < 0) ? 0 : (uint8)in_dir;
    			can_change_rel_dir = false;
				U6ObjListBridge *bridge = U6ObjListBridge::get();
				int tile = bridge->active() ? bridge->terrain_tile(bridge->model(), bridge->model().level,
				                 bridge->model().ctr_y, bridge->model().ctr_x)
				              : Game::get_game()->get_game_map()->get_tile(x, y, z, true)->tile_num;
				if(tile >= 8 && tile < 16)
				{
					dir = tile - 8;
				}
				if(wind_dir != NUVIE_DIR_NONE)
				{
					dir = raft_movement_tbl[dir*8 + get_reverse_direction(wind_dir)];
				}
				else
				{
					dir = get_nuvie_dir_code(dir);
				}

				get_relative_dir(dir, &rel_x, &rel_y);
    		}
    	}

		// Destination is tested before the diagonal sides below (279D1..27ABC).
	}
    else if(game_type == NUVIE_GAME_MD)
    {
      if(Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_MD_BLUE_BERRY) != 0 && U6ObjListBridge::code_rand()%2 == 0)
      {
        rel_x = U6ObjListBridge::code_rand()%3 - 1; // stumble and change direction
        rel_y = U6ObjListBridge::code_rand()%3 - 1;
        can_change_rel_dir = false;
        Game::get_game()->get_scroll()->display_string("you are dizzy!\n"); //FIXME need i18n support here.
      }
    }

    if(actor->is_immobile() && actor->id_n != 0)
    {
        movementStatus = BLOCKED;
        u6_walk_blocked = false; // not a passability failure (0x2787E has no such test)
    }

    if(movementStatus != BLOCKED && game_type != NUVIE_GAME_U6)
    {
      movementStatus = Game::get_game()->get_script()->call_player_before_move_action(&rel_x, &rel_y);
    }

    if(movementStatus != BLOCKED)
    {
      if(movementStatus == FORCE_MOVE) {
        actor->moveRelative(rel_x, rel_y, ACTOR_FORCE_MOVE);
      } else if(game_type == NUVIE_GAME_U6 && (rel_x != 0 || rel_y != 0)) {
        // [U6 orig] 0x279CB-0x27A7F: the passability test (0x25D7F; here check_move, party members passable as the
        // swap follows) sets ds:17AE; with a left or right mouse button held (ds:04BA, also for keys) a blocked
        // diagonal tries the axis farther from the walk target ds:04C6/04C8 first - x only if strictly farther -
        // then the other, on the step after any wind, current or stumble. The relocation (with a party swap) runs
        // once on the final step; its failure leaves ds:17AE as it is (0x27CEB). Plan 47.
        // [U6 orig] 0x279AA: the direction is kept in di from here on - a slide changes the destination only (plan 102a)
        u6_step_dir = get_original_dir_code(get_direction_code(rel_x, rel_y));
        ActorMoveFlags pass_flags = ACTOR_IGNORE_DANGER | ACTOR_IGNORE_PARTY_MEMBERS;
        uint16 target_x = (x + rel_x) & 0x3FF, target_y = (y + rel_y) & 0x3FF;
        u6_lq_x = target_x; u6_lq_y = target_y;   // plan 109 F4c-1 A: each 0x25D7F's square, in the original order
        bool passable = actor->check_move(target_x, target_y, z, pass_flags);
        if(!passable)
        {
          Event *ev = Game::get_game()->get_event();
          u6_walk_blocked = true; // 0x279DB
          if(rel_x != 0 && rel_y != 0 && ev->u6_buttons_held())
          {
            int dx = abs((sint16)(ev->u6_tx - (sint16)x)), dy = abs((sint16)(ev->u6_ty - (sint16)y));
            bool x_first = dx > dy; // 0x27A19
            for(int k = 0; k < 2 && !passable; k++)
            {
              bool try_x = ((k == 0) == x_first);
              if(try_x) { u6_lq_x = target_x; u6_lq_y = y; } else { u6_lq_x = x; u6_lq_y = target_y; }
              if(try_x ? actor->check_move(target_x, y, z, pass_flags) : actor->check_move(x, target_y, z, pass_flags))
              {
                if(try_x)
                  rel_y = 0;
                else
                  rel_x = 0;
                passable = true;
                u6_walk_blocked = false; // 0x27A2D / 0x27A61
              }
            }
          }
        }
        else if(rel_x && rel_y)
        {
          // 0x27A81..0x27AC3 (2787E:86-91): the corner (current y, destination x), then - only if it fails - (destination
          // y, current x); both failing: no slide after a blocked corner
          u6_lq_x = target_x; u6_lq_y = y;
          if(!actor->check_move(target_x, y, z, pass_flags))
          {
            u6_lq_x = x; u6_lq_y = target_y;
            if(!actor->check_move(x, target_y, z, pass_flags))
            {
              passable = false;
              u6_walk_blocked = true; // 27A81..27AC3: no slide after a blocked corner
            }
          }
        }
        bool moved = false;
        if(passable)
        {
          // [U6 orig] plan 109i-41a: 0x27CD2/0x27CD8 - the centre = the destination (& 0x3FF on every level, 0x279B6)
          // before the relocation 0x27CEB; 0x27D28/0x27D3F put the actor's square back when the relocation fails
          uint16 dx = (x + rel_x) & 0x3FF, dy = (y + rel_y) & 0x3FF;
          u6_original_cost = U6ObjListBridge::get()->active();
          u6_relocation_attempted = u6_original_cost;
          u6_step_generation = U6ObjListBridge::get()->generation();
          moved = u6_step_commit(rel_x, rel_y, u6_step_dir, dx, dy, z);
          if(!u6_step_intact()) return; // active refusal never falls back
          if(moved && u6_alias_t0) U6ObjListBridge::get()->alias_record0_visibility(actor); // plan 109 S15b-2d-3
          if(!moved || (!u6_original_cost && actor->get_x() == dx && actor->get_y() == dy))
            map_window->u6_centre_override(false); // the selected actor's square (on success it is the destination)
          if(!moved)
          {
            // [U6 orig] 0x27D18..0x27D42: a refused relocation puts the centre back and runs 0x1838C again there
            MapCoord l = actor->get_location();
            uint16 lz = U6ObjListBridge::get()->active() ? uint16(U6ObjListBridge::get()->model().level)
                                                       : U6ObjListBridge::get()->movement_level(actor, l.z);
            U6ObjListBridge::get()->selftest_player_phase("restore-before");
            actor_manager->updateActors(l.x, l.y, lz);
            if(!u6_step_intact()) return;
            obj_manager->u6_update(l.x, l.y, lz, false);
            U6ObjListBridge::get()->selftest_player_phase("restore-after");
            if(!u6_step_intact()) return;
            if(u6_original_cost) Game::get_game()->get_scroll()->display_string("Object mismatch\n");
          }
        }
        if(!passable || !moved)
        {
          movementStatus = BLOCKED;
          // [U6 orig] plan 126 G12: 0x2787E's blocked step (0x27AC9) opens no door - the sound alone
          if(!passable || !u6_original_cost) {
            Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_BLOCKED);
            // [U6 orig] plan 126 G15: 0x27AC9-0x27D64 - a blocked vehicle keeps its points (compatibility mode: upstream's rule)
            if(actor->id_n == 0 && !u6_alias_t0 && !U6ObjListBridge::get()->active()) //vehicle actor (plan 109 S15b-2d-2: not the alias's record 0)
              actor->set_moves_left(0); //zero movement points here so U6 can change wind direction by advancing game time.
          }
        }
      } else if(!check_moveRelative(rel_x, rel_y)) {
          movementStatus = BLOCKED;
				if(mouse_movement && rel_x != 0 && rel_y != 0 && can_change_rel_dir) {
					if(check_moveRelative(rel_x, 0)) { // try x movement only
						rel_y = 0;
                      movementStatus = CAN_MOVE;
					} else if(check_moveRelative(0, rel_y)) { // try y movement only
						rel_x = 0;
                      movementStatus = CAN_MOVE;
					}
				}
				// Try opening a door (not in U6: plan 126 G12)
				if (movementStatus == BLOCKED && game_type != NUVIE_GAME_U6) {
					if (obj_manager->is_door(x + rel_x, y + rel_y, z))
						try_open_door(x + rel_x, y + rel_y, z);
				}
				if(movementStatus == BLOCKED) {
					Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_BLOCKED);
					if(actor->id_n == 0) //vehicle actor.
						actor->set_moves_left(0); //zero movement points here so U6 can change wind direction by advancing game time.
				}
		}
    }
	// [U6 orig] 0x2787E turns a walking actor only after its relocation, never when blocked (plan 102a; below) - the
	// vehicle actor too (0x27D0D, plan 107)
	if(game_type != NUVIE_GAME_U6)
		actor->set_direction(rel_x, rel_y);

    // post-move
    if(movementStatus != BLOCKED || u6_relocation_attempted)
    {
		// [U6 orig] player_move 0x2787E:159-161: the step direction (after a stumble, current or wind, but before any
		// [U6 orig] slide: 0x279AA keeps it in di) goes into the movement flags bits 0-2, then ds:17A3 = 1 and the facing
		// [U6 orig] 0x263D4 (0x27CFD-0x27D0D), before the formation runs - for the vehicle actor too (plan 107: the ship's
		// [U6 orig] parts in front and behind move with its turn)
		if(game_type == NUVIE_GAME_U6 && movementStatus != BLOCKED)
		{
			sint8 d = (u6_step_dir >= 0) ? u6_step_dir : get_original_dir_code(get_direction_code(rel_x, rel_y));
			U6ObjListBridge::get()->selftest_player_phase("facing-before");
			actor->set_u6_move_dir(d);
			static_cast<U6Actor *>(actor)->u6_face(d, true, u6_original_cost);
			U6ObjListBridge::get()->selftest_player_phase("facing-after");
			if(!u6_step_intact()) return;
		}
		U6ObjListBridge::get()->selftest_player_phase("formation-before");
		// [U6 orig] 0x2787E always ends with party_formation 0x26F03 anchored on the actor that stepped (roster[2C54]),
		// in party and solo mode alike (only WT 1 members take part); not aboard (0x26F03: 2C54 != 8E50)
		// plan 109 S15b-2a: the runtime alias too (0x26F0B returns at 2C54 == 8E50)
		bool u6_form = game_type == NUVIE_GAME_U6 && actor->id_n != 0 && !u6_aboard() && party->contains_actor(actor);
		if(u6_form || (game_type != NUVIE_GAME_U6 && party_mode && party->is_leader(actor))) // lead party
		{
			party->follow(rel_x, rel_y, u6_form ? actor : NULL);
			if(!u6_step_intact()) return;
		}
		else if(actor->id_n == 0 && game_type != NUVIE_GAME_MD && (game_type != NUVIE_GAME_U6 || party->is_in_vehicle())) // using vehicle; drag party along (S15b-2a: not the alias's record 0)
		{
			MapCoord new_xyz = actor->get_location();
			const bool f4c = U6ObjListBridge::get()->active() && (!U6ObjListBridge::get()->f4c_actors.empty() || !U6ObjListBridge::get()->f4c_contained.empty());
			if(game_type == NUVIE_GAME_U6 && f4c)
			{
				// [U6 orig] plan 109 F4c-2b: the members aboard live inside record 0 (no squares of their own); the one
				// whose record a create took is a map record now and stays where it is
				U6StepDamageOff no_step_damage;
				for(int m = 0; m < party->get_party_size(); m++)
				{
					Actor *pa = party->get_actor(m);
					if(pa && !U6ObjListBridge::get()->f4c_is(pa->get_actor_num())) pa->move(new_xyz.x, new_xyz.y, new_xyz.z, ACTOR_FORCE_MOVE);
				}
			}
			else
				party->move(new_xyz.x, new_xyz.y, new_xyz.z);
			if(!u6_step_intact()) return;
		}

		U6ObjListBridge::get()->selftest_player_phase("formation-after");
		if(u6_original_cost)
			; // 27C11..27CCF already charged before the destination update, including refused relocation
		else if(game_type == NUVIE_GAME_U6 && (actor->obj_n == OBJ_U6_INFLATED_BALLOON || actor->obj_n == OBJ_U6_RAFT))
		{
			actor->set_moves_left(actor->get_moves_left() - PLAYER_BASE_MOVEMENT_COST);
		}
		else if(game_type == NUVIE_GAME_U6 && actor->obj_n == OBJ_U6_SHIP && wind_dir != WEATHER_WIND_CALM)
		{
			uint8 nuvie_dir = get_direction_code(rel_x, rel_y);
			if(nuvie_dir != NUVIE_DIR_NONE)
			{
				sint8 dir = get_original_dir_code(nuvie_dir);

				// [U6 orig] player_move 0x2787E: cost = ds:180A[(dir - wind) & 7] with both values in the
				// [U6 orig] original direction code (0 N .. 7 NW). wind_dir here is a nuvie code, so convert it;
				// [U6 orig] the table is symmetric, so abs() equals the original & 7 (64/64 checked in Python).
				actor->set_moves_left(actor->get_moves_left() - ship_cost[abs(dir-get_original_dir_code(wind_dir))]);
				//DEBUG(0, LEVEL_DEBUGGING, "Ship movement cost = %d\n", ship_cost[abs(dir-wind_dir)]);
			}
		}
		else if(game_type == NUVIE_GAME_U6 && actor->obj_n == OBJ_U6_SKIFF)
		{
			uint8 nuvie_dir = get_direction_code(rel_x, rel_y);
			if(nuvie_dir != NUVIE_DIR_NONE)
			{
				sint8 dir = get_original_dir_code(nuvie_dir);
				sint8 water_dir = dir;
				Tile *t = Game::get_game()->get_game_map()->get_tile(x, y, z, true);
				if(t->tile_num >= 8 && t->tile_num < 16)
				{
					dir = t->tile_num - 8;
				}
				actor->set_moves_left(actor->get_moves_left() - skiff_cost[abs(dir-water_dir)]);
				//DEBUG(0, LEVEL_DEBUGGING, "Skiff movement cost = %d\n", skiff_cost[abs(dir-water_dir)]);
			}
		}
		else
		{
			actor->set_moves_left(actor->get_moves_left() - (PLAYER_BASE_MOVEMENT_COST+Game::get_game()->get_game_map()->get_impedance(x, y, movement_level)));
			if(rel_x != 0 && rel_y != 0) // diagonal move, double cost
				actor->set_moves_left(actor->get_moves_left() - PLAYER_BASE_MOVEMENT_COST);
		}
    }

    if(game_type != NUVIE_GAME_U6)
    {
      Game::get_game()->get_script()->call_player_post_move_action(movementStatus != BLOCKED);
      actor->get_location(&x, &y, &z); //update location in case we have moved.
    }

    // [U6 orig] plan 109i-42 §37: 0x27CDB 0x1838C runs on the destination centre (0x27CCF..0x27CD8) before 0x275BD - here
    // with the actor's new square (it was the square before the step) and before the special-square handling below,
    // also when that moves the party; plan 109i-42 §39: a passable step ran it already in u6_step_commit, before the
    // relocation 0x27CEB as the original does - here only the steps that did not (u6_step_updated false)
    // [U6 orig] plan 109i-36: a step failing the passability test (ds:17AE) returns from 0x2787E (0x27AC9..0x27D64)
    // before its 0x1838C - no window / cache refresh, no 17B0
    if(game_type == NUVIE_GAME_U6 && !u6_walk_blocked && !u6_step_updated)
    {
      actor->get_location(&x, &y, &z);
      uint16 lz = U6ObjListBridge::get()->movement_level(actor, z);
      actor_manager->updateActors(x, y, lz);
      obj_manager->u6_update(x, y, lz, false); // remove temporary objs, hatch eggs
    }

    // [U6 orig] plan 109i-42-2b-2: 0x27D61 0x275BD after the step's formation (and here its movement cost) - a red gate or
    // a cave / hole on the centre square with the shadow list
    if(game_type == NUVIE_GAME_U6 && (movementStatus != BLOCKED || u6_relocation_attempted) && actor->id_n != 0)
    {
      U6ObjListBridge::get()->selftest_player_phase("handler-before");
      static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_step_handler(actor);
      U6ObjListBridge::get()->selftest_player_phase("handler-after");
      if(!u6_step_intact()) return;
    }

    if(u6_original_cost)
    {
      // 27D0D..27D61 never recentres after facing's possible head relocation.
      uint16 cx, cy;
      map_window->u6_effect_centre(cx, cy);
      if(cx == actor->get_x() && cy == actor->get_y()) map_window->u6_centre_override(false);
    }

    // update world around player
    if(game_type != NUVIE_GAME_U6)
    {
      actor_manager->updateActors(x, y, z);
      obj_manager->update(x, y, z); // remove temporary objs, hatch eggs
    }
    clock->inc_move_counter(); // doesn't update time
    actor_manager->startActors(); // end player turn
    if(game_type == NUVIE_GAME_U6) U6ObjListBridge::get()->selftest_player_phase("end");
}

void Player::try_open_door(uint16 x, uint16 y, uint8 z)
{
	UseCode *usecode = Game::get_game()->get_usecode();
	Obj *obj = obj_manager->get_obj(x, y, z);
	if (!usecode->is_door(obj))
		return;
	usecode->use_obj(obj, get_actor());
	subtract_movement_points(MOVE_COST_USE);
	map_window->updateBlacking();
}

// teleport-type move
void Player::move(sint16 new_x, sint16 new_y, uint8 new_level, bool teleport)
{
 // [U6 orig] plan 109i-41a: a teleport (0x18693) writes the centre (its destination - the selected actor's new square);
 // leaving a vehicle (0x274B5) writes none - the centre keeps its value though the selected actor moves
 if(game_type == NUVIE_GAME_U6 && !u6_keep_centre)
   map_window->u6_centre_override(false);
 else if(game_type == NUVIE_GAME_U6 && !map_window->u6_centre_on)
   {
    uint16 kx, ky;
    map_window->u6_effect_centre(kx, ky);
    map_window->u6_centre_override(true, kx, ky);
   }
   // [U6 orig] plan 107d: a teleport while aboard (arrest 0x298D0, Help / death 0x1890C, Gate Travel 0x1887A, cheats):
   // the original's 0x18668 takes the roster out of record 0 and leaves the vehicle record on the map (recorded, not
   // followed); nuvie moves the vehicle actor instead
   if(game_type == NUVIE_GAME_U6 && party->is_in_vehicle())
     U6ObjListBridge::get()->vehicle_untranslated("a teleport while aboard (0x18668 aboard; plan 107d)");
   // plan 109 §496: without the shadow list (after a stop, until the next load) nuvie's own teleport / leave follows the
   // original's order; with it the translated 0x18668 (teleport_wrapper) ran, or this is the shadow-on leave's projection
   // (codex change review: an NPC selected by the control cheat too - 0x185BE moves the roster, 0x13B62 selects slot 0)
   if(game_type == NUVIE_GAME_U6 && !U6ObjListBridge::get()->active() && !party->is_in_vehicle()
      && party->get_party_size() > 0)
     {
      u6_move_unshadowed(new_x, new_y, new_level, teleport);
      return;
     }
   bool placed;
   {
    U6StepDamageOff no_step_damage; // [U6 orig] 0x185BE places the roster with ds:06E6 = 0 (plan 109i-16)
    placed = actor->move(new_x, new_y, new_level, ACTOR_FORCE_MOVE);
   }
   // [U6 orig] plan 109 §495: 0x18668 / 0x185BE do not test the selected record's 0x1B26F (185BE:11) - the roster's
   // relocation, the formation and the update go on; the selected record stays, and 0x13AE6(0) leaves the centre on the
   // destination the teleport wrote when slot 0 was selected (13AE6.c:6). Solo mode stays nuvie's (only that actor moves)
   if(!placed && game_type == NUVIE_GAME_U6 && party->get_member_num(actor) == 0)   // slot 0 (is_leader: the first able one)
   {
    map_window->u6_centre_override(true, new_x, new_y);
    map_window->centerMap(new_x, new_y, new_level);
    placed = true;
   }
   if(placed)
   {
    //map_window->centerMapOnActor(actor);
    if(party->is_leader(actor)) // lead party
      {
       if(actor_manager->get_avatar()->get_hp() == 0) // need to end turn if Avatar died
       {
           actor_manager->startActors();
           return;
       }
       party->move(new_x, new_y, new_level); // center everyone first
       if(game_type == NUVIE_GAME_U6)
         party->u6_formation_after_teleport(); // [U6 orig] 0x185BE: formation x5 (teleport mode), mpts = dex
       else
         party->follow(0, 0); // then try to move them to correct positions
      }
    actor_manager->updateActors(new_x, new_y, new_level);
    if(teleport && new_level != 0 && new_level != 5)
        Game::get_game()->get_weather()->set_wind_dir(NUVIE_DIR_NONE);
    obj_manager->update(new_x, new_y, new_level, teleport); // remove temporary objs, hatch eggs
    // it's still the player's turn
   }
}

/* [U6 orig] plan 109 §496: the part of 0x18668 (18668.c) after its 0x183B2 - the callers parked the roster (u6_teleport's
 * own 0x183B2(0), TimedPartyMove's walk 0x183B2(1)) - and 0x185BE (185BE.c), for nuvie's own world without the shadow
 * list: the centre = the destination (0x18693..0x1869F), 0x1838C there and the 28A0 = 1 egg pass (0x186A3..0x186B1: the
 * update with the party parked), 0x18F86 (nuvie draws its view itself), 0x39255 (in the views 0x91 / 0x9E its 0x132A6(1):
 * levels 1..4 calm), 0x13305(0); then 0x185BE: every member to the destination with ds:06E6 = 0 (185BE:11 - untested,
 * solo mode too), 0x13B62 (slot 0 selected, the worktypes; 0x13AE6(0)'s 0x1838C when the selection changes), five
 * 0x26F03(1, roster[0]) and mpts = DEX. A leave (teleport false: 0x274B5 -> 0x185BE(2)) has no 0x18668 part. The original
 * has no test for a dead Avatar (nuvie's old early return). */
void Player::u6_move_unshadowed(sint16 new_x, sint16 new_y, uint8 new_level, bool teleport)
{
 Game *game = Game::get_game();
 if(teleport)
   {
    uint16 ocx, ocy;
    map_window->u6_effect_centre(ocx, ocy);
    u6_park_party(ocx, ocy);                      // (a member the caller did not park: on the old centre, as 0x183B2's)
    map_window->u6_centre_override(true, new_x, new_y);
    map_window->centerMap(new_x, new_y, new_level);
    actor_manager->updateActors(new_x, new_y, new_level);
    obj_manager->update(new_x, new_y, new_level, true);
    if(Weather::u6_party_view_shown() && new_level > 0 && new_level < 5)
      game->get_weather()->u6_set_calm();       // 0x186BC 0x39255 -> 0x132A6(1)
    // 0x186C4 0x13305(0) - with the party parked (no standing hazard); the original has no failure here, so a nuvie
    // refusal does not strand the parked party: 0x185BE follows regardless
    if(!game->get_script()->call_advance_time(0) && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST unshadowed teleport: 0x13305(0) refused - the roster is placed anyway\n");
   }
 u6_roster_to(new_x, new_y, new_level);
 if(!teleport)
   {
    actor_manager->updateActors(new_x, new_y, new_level);   // nuvie's own after a leave (as before)
    obj_manager->update(new_x, new_y, new_level, false);
   }
}

/* [U6 orig] plan 109 §497: 0x185BE (185BE.c) for nuvie's world without the shadow list: every member to the destination
 * with ds:06E6 = 0 (untested), 0x13B62 (slot 0, the worktypes; 0x13AE6(0)'s 0x1838C when the selection changes), five
 * 0x26F03(1, roster[0]) and mpts = DEX */
void Player::u6_roster_to(uint16 new_x, uint16 new_y, uint8 new_level)
{
 sint8 sel0 = u6_selected_slot();
 {
  U6StepDamageOff no_step_damage;               // 0x185BE's roster loop with ds:06E6 = 0
  party->move(new_x, new_y, new_level);
 }
 for(int i = 0; i < party->get_party_size(); i++)   // on the map now - a dead member's actor stays hidden (its corpse
   if(party->get_actor(i)->is_alive())            // is the object; codex change review)
     party->get_actor(i)->show();
 party->u6_party_mode();                         // 0x13B62
 if(sel0 != 0 && party->get_party_size() > 0)
   {
    // 0x13AE6(0) selected slot 0 again: the centre = roster[0]'s record, 0x1838C there
    Actor *a0 = party->get_actor(0);
    actor_manager->updateActors(a0->get_x(), a0->get_y(), a0->get_z());
    obj_manager->update(a0->get_x(), a0->get_y(), a0->get_z(), false);
   }
 if(party->get_party_size() > 0)
   party->u6_formation_after_teleport(party->get_actor(0));
}

/* [U6 orig] plan 109 §497: the level change 0x186DE (186DE.c) after its 0x183B2(2) (the ladder / cave code and the timed
 * walk did the combat reset, the centre on the entrance, the dismount, the old centre's 0x1838C, the walk and the
 * parking): the converted destination is the centre, 0x1838C there (no red gate, no 28A0 egg pass), 0x18F86 (nuvie
 * draws itself), with the strip (refresh) 0x39255 (its 0x132A6(1): levels 1..4 calm in the views 0x91 / 0x9E) and
 * 0x13305(0), then 0x185BE(2). (0x36E2:09A8's music is nuvie's own) */
void Player::u6_level_change_unshadowed(uint16 x, uint16 y, uint8 z, bool refresh)
{
 Game *game = Game::get_game();
 uint16 ocx, ocy;
 map_window->u6_effect_centre(ocx, ocy);
 u6_park_party(ocx, ocy);                         // (any member the walk did not park)
 map_window->u6_centre_override(true, x, y);
 map_window->centerMap(x, y, z);
 actor_manager->updateActors(x, y, z);
 obj_manager->update(x, y, z, false);
 if(refresh)
   {
    if(Weather::u6_party_view_shown() && z > 0 && z < 5)
      game->get_weather()->u6_set_calm();
    if(!game->get_script()->call_advance_time(0) && getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST unshadowed level change: 0x13305(0) refused - the roster is placed anyway\n");
   }
 u6_roster_to(x, y, z);
}

/* [U6 orig] plan 109 §496: 0x183B2's last loop (183B2.c:77-82, ds:06E6 = 0): every member not already on level 0xF to
 * (x, y, 0xF) - nuvie places the actor there hidden (no step of its own), as the shadow-on teleport parks nuvie's actors */
void Player::u6_park_party(uint16 x, uint16 y)
{
 for(int i = 0; i < party->get_party_size(); i++)
   {
    Actor *a = party->get_actor(i);
    if(!a || a->get_z() == 0xF || !a->is_alive())  // (a dead member: nuvie's death result stands, as the bridge's parking)
      continue;
    a->u6_place(x, y, 0xF);
    a->hide();
   }
}

/* [U6 orig] plan 109i-42-1: the teleport 0x18668 in mode 0 (arrest, Help / death, the coordinate cheat): with the shadow
 * list in the original's order (U6ObjListBridge::teleport_wrapper0, step 6 included - plan 109i-42-2a), else nuvie's own
 * teleport. */
void Player::u6_teleport(sint16 new_x, sint16 new_y, uint8 new_level)
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 if(game_type == NUVIE_GAME_U6 && bridge->active() && !party->is_in_vehicle())
 {
   unsigned generation = bridge->generation();
   bool done = bridge->teleport_wrapper0(new_x, new_y, new_level);
   if(generation != bridge->generation() || !bridge->active()) return;
   if(done || bridge->tele_started)
     return; // done, or stopped part way (its applied prefix is not done again by nuvie's own teleport)
 }
 // [U6 orig] plan 109 §496: without the shadow list, 0x18668(0)'s 0x183B2(0) first - the riders get off (0x34C80), 0x1838C
 // on the old centre, the roster parked on (old centre, 0xF); then the red gate 0x54 on the old centre deleted
 // (0x18677..0x1868B: 0x19C67, 0x1AC65)
 if(game_type == NUVIE_GAME_U6 && !bridge->active() && !party->is_in_vehicle() && party->get_party_size() > 0)
 {
   static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_party_dismount();
   uint16 ocx, ocy, ocz;
   map_window->u6_effect_centre(ocx, ocy);
   map_window->get_word_level(&ocz);
   actor_manager->updateActors(ocx, ocy, ocz);
   obj_manager->update(ocx, ocy, ocz, false);
   u6_park_party(ocx, ocy);
   Obj *gate = obj_manager->get_obj_of_type_from_location(OBJ_U6_RED_GATE, ocx, ocy, ocz);
   if(gate)
     obj_manager->u6_delete_obj_spill(gate);
 }
 move(new_x, new_y, new_level, true);
}

void Player::moveLeft()
{
 moveRelative(-1,0);
}

void Player::moveRight()
{
 moveRelative(1,0);
}

void Player::moveUp()
{
 moveRelative(0,-1);
}

void Player::moveDown()
{
 moveRelative(0,1);
}

void Player::pass()
{
    Game::get_game()->get_script()->call_player_pass();
// uint16 x = actor->x, y = actor->y;
// uint8 z = actor->z;

 // [U6 orig] plan 126: 0x14395 - the points 0 first (0x143B3), then the wind's step of a raft / balloon
 if(game_type == NUVIE_GAME_U6)
   actor->set_moves_left(0);

 // Move balloon / raft if required.
 if(game_type == NUVIE_GAME_U6 && (actor->obj_n == OBJ_U6_INFLATED_BALLOON || actor->obj_n == OBJ_U6_RAFT))
 {
   if(Game::get_game()->get_weather()->get_wind_dir() != NUVIE_DIR_NONE)
   {
	 sint16 wx = 0, wy = 0;
	 get_relative_dir(Game::get_game()->get_weather()->get_wind_dir(), &wx, &wy); // [U6 orig] 0x14411: 0x2787E(ds:2C53)
	 moveRelative(wx, wy);
	 //return;
   }
 }

 if(game_type != NUVIE_GAME_U6 && actor->get_moves_left() > 0)
   actor->set_moves_left(0); // Pass and use up moves

 // update world around player
 if(game_type == NUVIE_GAME_U6)
 {
   // [U6 orig] plan 126: 0x1442D 0x26F03(1, roster[2C54]) - the party closes in, in every mode; not aboard (0x26F0B)
   if(actor->id_n != 0 && !u6_aboard() && party->contains_actor(actor))
     party->follow(0, 0, actor, true);
 }
 else if(party_mode && party->is_leader(actor)) // lead party
   party->follow(0, 0);
// actor_manager->updateActors(x, y, z); // not needed because position is unchanged
 clock->inc_move_counter_by_a_minute(); // doesn't update time
 actor_manager->startActors(); // end player turn
 //actor_manager->moveActors();
 Game::get_game()->time_changed();
}



/* Enter party mode, with everyone following actor. (must be in the party)
 */
bool Player::set_party_mode(Actor *new_actor, bool preserve_worktype)
{
    if(party->contains_actor(new_actor) || party->is_in_vehicle())
    {
        party_mode = true;
        u6_solo_mode = OBJLIST_PARTY_MODE;
        set_actor(new_actor, preserve_worktype);
        return(true);
    }
    return(false);
}


/* Enter solo mode as actor. (must be in the party)
 */
bool Player::set_solo_mode(Actor *new_actor, bool preserve_worktype, int u6_slot)
{
    if(party->contains_actor(new_actor))
    {
        if(new_actor->is_charmed())
        {
            Game::get_game()->get_scroll()->display_fmt_string("%s fails to respond.\n\n", new_actor->get_name());
            return false;
        }
        party_mode = false;
        // [U6 orig] plan 109 §379: 0x13AE6(k) / the solo key write the slot number k itself (2C54 = 2CC3 = k)
        const bool slot_ok = u6_slot >= 0 && u6_slot < (int)party->get_party_size() && party->get_actor((uint8)u6_slot) == new_actor;
        u6_solo_mode = slot_ok ? (uint8)u6_slot : party->get_member_num(new_actor);
        set_actor(new_actor, preserve_worktype);
        if(slot_ok) u6_sel_slot = (sint8)u6_slot;
        return(true);
    }
    return(false);
}


/* Returns the delay in continuous movement for the actor type we control.
 */
uint32 Player::get_walk_delay()
{
    if(game_type != NUVIE_GAME_U6)
        return(125); // normal movement about 8 spaces per second

    if(actor->obj_n == OBJ_U6_BALLOON_BASKET)
        return(10); // 10x normal (wow!)
    else if(actor->obj_n == OBJ_U6_SHIP)
        return(20); // 5x normal
    else if(actor->obj_n == OBJ_U6_SKIFF)
        return(50); // 2x normal
    else if(actor->obj_n == OBJ_U6_RAFT)
        return(100); // normal
    else if(actor->obj_n == OBJ_U6_HORSE_WITH_RIDER && party->is_everyone_horsed())
        return(50); // 2x normal
    else
        return(125); // normal movement about 8 spaces per second
}


/* Returns true if it's time for the player to take another step.
 * (call during continuous movement)
 * now: [U6 orig] plan 126: a key just pressed - 0x1411E steps for every arrow the loop reads, no interval; a new one starts
 */
bool Player::check_walk_delay(bool now)
{
    static uint32 walk_delay = 0, // start with no delay
                  last_time = clock->get_ticks();
    uint32 this_time = clock->get_ticks();
    uint32 time_passed = this_time - last_time;

    // subtract time_passed until delay is 0
    if(sint32(walk_delay - time_passed) < 0)
        walk_delay = 0;
    else
        walk_delay -= time_passed;
    last_time = this_time; // set each call to get time_passed
    if(walk_delay == 0 || now)
    {
        walk_delay = get_walk_delay(); // reset
        return(true);
    }
    return(false); // not time yet
}

bool Player::weapon_can_hit(uint16 x, uint16 y)
{   
 if(game_type == NUVIE_GAME_U6)
   return actor->weapon_can_hit(u6_combat_type(), x, y);
 return actor->weapon_can_hit(actor->get_weapon(current_weapon), x, y);
}

/* plan 109i-42 §194: the cursor on the world square (wx, wy) - moveCursor takes the map window's own cell; a square the
 * window does not show leaves the cursor where it was */
bool Player::u6_cursor_world(uint16 wx, uint16 wy)
{
 uint16 x, y;
 uint8 z;
 map_window->get_pos(&x, &y, &z);
 uint16 pitch = (z == 0) ? 1024 : 256;
 map_window->moveCursor((sint16)((wx - x) & (pitch - 1)), (sint16)((wy - y) & (pitch - 1)));
 MapCoord c = map_window->get_cursorCoord();
 return c.x == wx && c.y == wy;
}

/* [U6 orig] plan 109i-42 §194: 0x2DB39-0x2DB5C / 0x2D865:67-72 - 0x2DBDE(5, 5, cursor) is ds:196C[|dx| * 8 + |dy|] (9 from
 * 8 on) of the cursor cell against the centre cell; beyond the weapon's range 0x2BA04 the cursor goes back to 5, 5 */
void Player::u6_attack_recentre(uint16 range)
{
 uint16 cx, cy;
 map_window->u6_effect_centre(cx, cy);
 MapCoord c = map_window->get_cursorCoord();
 uint16 pitch = (c.z == 0) ? 1024 : 256;
 sint16 dx = (sint16)((c.x - cx) & (pitch - 1)), dy = (sint16)((c.y - cy) & (pitch - 1));
 if(dx >= pitch / 2) dx -= pitch;
 if(dy >= pitch / 2) dy -= pitch;
 if(Game::get_game()->get_script()->call_get_combat_range(abs(dx), abs(dy)) > range)
   u6_cursor_world(cx, cy);
}

/* plan 109i-42 §154: the list entry while it is still one of the actor's readied direct objects - found by pointer in
 * the actor's list before it is touched (a thrown / spent one may be gone) */
/* [U6 orig] plan 109 §513 2b D2b-2a: a changed word r' < 0x100 - 0x2D865 / 0x2D13D attack with the actor record: name 0x1D15C,
 * range 0x2BA04 and damage 0x2C0D4 by its type word (creature damage for r' < 0x100), hit 0x2C8BF (not the attacker: the type
 * list). Taken when nuvie's Actor r' carries the model's type word and that type takes no record-writing branch (range 1,
 * not 0x30 - D2b-2b-2a; the ship 0x19C has range 5); else NULL - a non-creature model word nuvie holds differently goes to
 * u6_weapon_free_at (a phantom of the model's word), the rest to the stop */
Actor *Player::u6_weapon_actor_at(int i)
{
 U6ObjListBridge *br = U6ObjListBridge::get();
 if(!br->active() || i < 0 || i >= 8 || i >= (int)u6_weapons.size() || u6_ec0e[i] == u6_ec0e_built[i] || u6_ec0e[i] >= 0x100)
   return NULL;
 const int r = u6_ec0e[i];
 Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
 const int t = br->model().objw[r] & 0x3FF;
 // (D2b-2b-2a: any type the attack only reads - range 1 (0x2BA04; every creature but the ship 0x19C, python) and not the glass
 // sword 0x30 - non-creature actor records too: empty slots (type 0), F4c's object words; the creature test is 35F5:004B's)
 if(!a || a->get_obj_n() != t || t == 0x30 || Game::get_game()->get_script()->call_get_weapon_range(t) != 1)
   return NULL;
 return a;
}

/* [U6 orig] plan 109 §513 2b D2b-2b-1 / 2a: a changed word read through the model's words - r' >= 0x100 a free record (no nuvie Obj; on the free chain, the
 * allocator's kind 0) - 0x1AC65 cleared its word (0x1ADBF), or a load left a stale one (0x1CFDD). 0x2D865 / 0x2D13D read its type
 * word and qty word only when the type takes no record-writing branch: range 0x2BA04 == 1 (every missile / thrown / wand type is
 * in the range table 1AD5, python) and not the glass sword 0x30 (0x194C:17A5). Others keep the D2a stop (D2b-2b-2).
 * D2b-2b-2c: a live record nuvie holds no Obj for in normal play - the representation-C corpse of a member who died aboard
 * (f4c_a_dies, held off the map until a resurrection) - is read the same way; its held body Obj is not touched */
bool Player::u6_weapon_free_at(int i, uint16 *type, uint8 *frame, uint16 *qtyw, Actor **who)
{
 U6ObjListBridge *br = U6ObjListBridge::get();
 if(who) *who = NULL;
 if(!br->active() || i < 0 || i >= 8 || i >= (int)u6_weapons.size() || u6_ec0e[i] == u6_ec0e_built[i])
   return false;
 const int r = u6_ec0e[i];
 const U6ObjList::Mem &mm = br->model();
 if(r >= U6ObjList::N)
   return false;
 const uint16 t = mm.objw[r] & 0x3FF;
 if(t == 0x30 || Game::get_game()->get_script()->call_get_weapon_range(t) != 1)
   return false;
 if(r < 0x100)
   {
    // [U6 orig] plan 109 §513 D2b-2b-2a: an actor record nuvie holds with another word (record 0 at 0,0,0 after the load: nuvie
    // 0, the original's 0x1A0 - ActorManager.cpp 417-426) - the model's word, when it is no creature type (a creature's damage
    // 0x2C0D4 / hit 0x2C8BF would need the Actor: the stop); the Actor itself when the words agree (u6_weapon_actor_at)
    Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
    if(!a || a->get_obj_n() == t || Game::get_game()->get_script()->u6_creature_type(t))
      return false;
    if(who) *who = a;
   }
 else if(br->record_obj(r) || !(br->record_free(r) || br->held_corpse(r)))   // (D2b-2b-2c: the held aboard-death corpse too)
   return false;
 *type = t;
 *frame = (uint8)(mm.objw[r] >> 10);
 *qtyw = mm.qty[r];
 return true;
}

Obj *Player::u6_free_phantom(int i)
{
 uint16 t, q; uint8 f;
 if(!u6_weapon_free_at(i, &t, &f, &q))
   return NULL;
 Obj *o = new Obj();                   // (engine location NONE: script-owned once pushed - nscript_obj_gc deletes it)
 o->obj_n = t;
 o->frame_n = f;
 o->qty = q & 0xFF;                    // ds:4EE4 qty, 4EE5 quality
 o->quality = q >> 8;
 return o;
}

std::string Player::u6_free_name(int i)
{
 uint16 t, q; uint8 f;
 Actor *who;
 if(!u6_weapon_free_at(i, &t, &f, &q, &who))
   return std::string();
 if(who)                               // 0x1D15C's actor rules with the model's current word (D2b-2b-2a)
   return static_cast<U6Actor *>(who)->u6_name(U6ObjListBridge::get()->model().objw[u6_ec0e[i]]);
 const char *s = Game::get_game()->get_tile_manager()->u6_look_text(obj_manager->get_obj_tile_num(t) + f, MsgScroll::u6_plural);
 return s ? std::string(s) : std::string();
}

/* plan 109 §513 2b D2a..D2b-2b-2a: the stop that remains for a changed word the attack cannot take - any record whose model type
 * takes a record-writing branch (range > 1, the glass sword 0x30), an actor record whose nuvie type differs from the model's on a
 * creature type, a live object record nuvie has no Obj for - and for the first-range read 0x2DB2D (no write can come before it).
 * D2b-2b-2b (census and model reading): a record-writing type sits in an actor record only as the ship in record 0 aboard, where
 * the list is empty (0x2D865 then reads no EC0E word); free records keep no stale word but in S7e's writer hang; a live record
 * without an Obj comes from the S4 free-L / F4c chains, the vehicle commands (bound before they end) - and the held
 * representation-C corpse of a member who died aboard (f4c_a_dies via aboard_member, held until a resurrection): normal play,
 * read through its model words since D2b-2b-2c (u6_weapon_free_at) */
bool Player::u6_ec0e_changed(int i)
{
 U6ObjListBridge *br = U6ObjListBridge::get();
 if(i < 0 || i >= 8 || !br->active() || u6_ec0e[i] == u6_ec0e_built[i])
   return false;
 char m[160];
 snprintf(m, sizeof(m), "Attack: EC0E[%d] changed from record %d to record %d by an out-of-range byte write (not ported: D2b-2b-2)",
          i, (int)u6_ec0e_built[i], (int)u6_ec0e[i]);
 br->stop(m);
 return true;
}

Obj *Player::u6_weapon_at(int i)
{
 if(i < 0 || i >= (int)u6_weapons.size())
   return NULL;
 // [U6 orig] plan 109 §513 2b D2b-1: 0x2D865 reads EC0E[1A27] (0x2D88E / 0x2DA30 / 0x2DA67) as the weapon record whatever it is
 // now - a changed word naming an object record nuvie holds gives that object (held or not, readied or not: no test); an actor
 // record the attack can take is u6_weapon_actor_at's (D2b-2a), a record read through its model words (a free object record,
 // D2b-2b-1; an actor record nuvie holds with another, non-creature word, D2b-2b-2a; a held aboard-death corpse, D2b-2b-2c)
 // u6_weapon_free_at's - NULL here; the rest
 // stops the model (u6_ec0e_changed, D2b-2b-2)
 U6ObjListBridge *br = U6ObjListBridge::get();
 if(br->active() && i < 8 && u6_ec0e[i] != u6_ec0e_built[i])
   {
    Obj *o = u6_ec0e[i] >= 0x100 ? br->record_obj(u6_ec0e[i]) : NULL;
    if(o)
      return o;
    if(u6_weapon_actor_at(i))
      return NULL;                     // (D2b-2a: an actor record - the callers take u6_weapon_actor_at)
    uint16 ft, fq; uint8 ff;
    if(u6_weapon_free_at(i, &ft, &ff, &fq))
      return NULL;                     // (D2b-2b-1: a free record - the callers take u6_weapon_free_at)
    u6_ec0e_changed(i);
   }
 U6LList *inv = actor->get_inventory_list();
 for(U6Link *k = inv ? inv->start() : NULL; k != NULL; k = k->next)
   if(k->data == u6_weapons[i])
     return ((Obj *)k->data)->is_readied() ? (Obj *)k->data : NULL;
 return NULL;
}

const CombatType *Player::u6_combat_type()
{
 if(current_weapon < 0)
   return actor->get_weapon(ACTOR_NO_READIABLE_LOCATION);   // bare hands / the ship's cannons
 Obj *o = u6_weapon_at(current_weapon);
 Actor *wa = o ? NULL : u6_weapon_actor_at(current_weapon);   // plan 109 §513 D2b-2a: by its type alone
 uint16 ft = 0, fq; uint8 ff;
 const bool fr = !o && !wa && u6_weapon_free_at(current_weapon, &ft, &ff, &fq); // D2b-2b-1
 if(!o && !wa && !fr)
   return NULL;
 const uint16 type = o ? o->obj_n : wa ? wa->get_obj_n() : ft;
 const CombatType *t = o ? actor->get_object_combat_type(type) : NULL;
 if(t)
   return t;
 // [U6 orig] a ds:1B0B weapon nuvie has no CombatType for (scythe 100, pitchfork 101, pick 103, shovel 104, hoe 105,
 // decorative sword 141): the range tests use the type alone (Lua get_weapon_range); damage is Lua's weapon_dmg_tbl
 memset(&u6_tool_type, 0, sizeof(u6_tool_type));
 u6_tool_type.obj_n = type;
 return &u6_tool_type;
}

uint16 Player::u6_first_attack_range()
{
 // [U6 orig] 0x2DB0F-0x2DB5C: the first listed weapon, or the controlled actor for an empty list.
 u6_ec0e_changed(0); // 0x2DB2D reads EC0E[0].
 Obj *w = u6_weapons.empty() ? NULL : u6_weapons[0];
 return Game::get_game()->get_script()->call_get_weapon_range(w ? w->obj_n : actor->get_obj_n());
}

void Player::attack_select_init(bool use_attack_text, bool u6_shared_cursor)
{
 current_weapon = ACTOR_NO_READIABLE_LOCATION;
 if(game_type == NUVIE_GAME_U6)
   {
   U6ObjListBridge *br = U6ObjListBridge::get();
   br->player_attack_weapons(actor, u6_weapons);   // [U6 orig] 0x2D7B5, once per command
   // [U6 orig] plan 109 §513 2b D2a: 0x2D7F5 - EC0E[0..count) = the listed weapons' record words (no record: the word left unchanged)
   for(int i = 0; i < 8; i++)
     {
      const int r = i < (int)u6_weapons.size() ? br->obj_record(u6_weapons[i]) : -1;
      if(r >= 0) u6_ec0e[i] = (uint16)r;
      u6_ec0e_built[i] = u6_ec0e[i];
     }
   }
 
 if(attack_select_next_weapon(false, use_attack_text) == false)
   attack_select_weapon_at_location(ACTOR_NO_READIABLE_LOCATION, false, use_attack_text); // attack with hands.
 
 map_window->centerCursor();

 U6ObjListBridge *bridge = U6ObjListBridge::get();
 if(game_type == NUVIE_GAME_U6 && u6_attack_key && bridge->active())
 {
   // [U6 orig] plan 109i-42 §194: the keyboard's A (0x13CFE-0x13D72) - the cursor cell 5, 5; ds:04A7 >= 0: its record's X
   // and Y low bytes against the centre's (2C56 / 2C58) + 5, bytes, kept when both are 0..10 (signed). No level, life or
   // visibility test; the record's fields are read whatever it is now (moved, dead, reused, inside something)
   uint16 cx, cy;
   map_window->u6_effect_centre(cx, cy);
   u6_cursor_world(cx, cy);
   int r = u6_attack_record;
   if(r >= 0 && r < U6ObjList::N)
   {
     const U6ObjList::Mem &m = bridge->model();
     sint8 col = (sint8)(uint8)((m.X(r) & 0xFF) - (cx & 0xFF) + 5);
     sint8 row = (sint8)(uint8)((m.Y(r) & 0xFF) - (cy & 0xFF) + 5);
     if(col >= 0 && col <= 10 && row >= 0 && row <= 10)
       u6_cursor_world(WRAPPED_COORD(cx - 5 + col, actor->get_z()), WRAPPED_COORD(cy - 5 + row, actor->get_z()));
   }
   if(!u6_shared_cursor)
     u6_attack_recentre(u6_first_attack_range());
   return;
 }
 if(u6_shared_cursor)
   return; // [U6 orig] 0x1416A: Event places and clamps the retained cell for the icon.

 CombatTarget target = party->get_combat_target(actor->id_n == 0 ? 0 : party->get_member_num(actor));
 Actor *target_actor = NULL;

 switch(target.type)
 {
 case TARGET_ACTOR :
	 target_actor = actor_manager->get_actor(target.actor_num);
	 uint16 target_x, target_y;
	 uint16 x, y;
	 uint8 z;
	 map_window->get_pos(&x, &y, &z);
	 target_x = x;
	 target_y = y;
	 if(target_actor && target_actor->is_onscreen() && target_actor->is_alive() && target_actor->is_visible()
	    && actor->weapon_can_hit(game_type == NUVIE_GAME_U6 ? u6_combat_type() : actor->get_weapon(current_weapon), target_actor, &target_x, &target_y))
	 {
		 map_window->moveCursor(target_x-x,target_y-y);
	 }
	 else
	 {
		 party->clear_combat_target(actor->id_n == 0 ? 0 : party->get_member_num(actor));
	 }
	 break;

 case TARGET_LOCATION :
	 if(target.loc.z == actor->get_z() && weapon_can_hit(target.loc.x, target.loc.y))
	 {
		 uint16 x, y;
		 uint8 z;
		 map_window->get_pos(&x, &y, &z);
		 map_window->moveCursor(target.loc.x-x,target.loc.y-y);
	 }
	 else
	 {
		 party->clear_combat_target(actor->id_n == 0 ? 0 : party->get_member_num(actor));
	 }
	 break;

 default : break;
 }

 return;
}

bool Player::attack_select_next_weapon(bool add_newline, bool use_attack_text)
{
 sint8 i;

 if(game_type == NUVIE_GAME_U6)
 {
   // [U6 orig] plan 109i-42 §154: 0x2DA1A's next index into the list - chain order, slotless ones too, no damage test
   for(i = current_weapon + 1; i < (sint8)u6_weapons.size(); i++)
   {
     Obj *o = u6_weapon_at(i);
     Actor *wa = o ? NULL : u6_weapon_actor_at(i);   // plan 109 §513 D2b-2a: an actor record (0x1D15C names it)
     uint16 ft, fq; uint8 ff;
     const bool fr = !o && !wa && u6_weapon_free_at(i, &ft, &ff, &fq); // D2b-2b-1: a free record
     if(!o && !wa && !fr)
       return false;                           // gone in this command: the list ends here (the original keeps the record)
     current_weapon = i;
     if(use_attack_text == false)
       return true;
     MsgScroll *scroll = Game::get_game()->get_scroll();
     if(add_newline)
       scroll->display_string("\n");
     scroll->display_fmt_string("Attack with %s-", o ? static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_name(o).c_str()
                                                     : wa ? static_cast<U6Actor *>(wa)->u6_name().c_str() : u6_free_name(i).c_str());
     return true;
   }
   return false;
 }

 for(i=current_weapon + 1; i < ACTOR_MAX_READIED_OBJECTS;i++)
   {
    if(attack_select_weapon_at_location(i, add_newline, use_attack_text) == true)
      return true;
   }

 return false;
}

bool Player::attack_select_weapon_at_location(sint8 location, bool add_newline, bool use_attack_text)
{
 const CombatType *weapon;
 MsgScroll *scroll = Game::get_game()->get_scroll();
 
 if(location == ACTOR_NO_READIABLE_LOCATION)
   {
    current_weapon = location;
    if(use_attack_text == false)
        return true;
    if(add_newline)
        scroll->display_string("\n");
    if(game_type == NUVIE_GAME_U6 && actor->obj_n == OBJ_U6_SHIP)
    	scroll->display_string("Attack with ship cannons-");
    else
    	scroll->display_string("Attack with bare hands-");

    return true;
   }

 weapon = actor->get_weapon(location);
    
 if(weapon && weapon->attack > 0)
   {
    current_weapon = location;
    if(use_attack_text == false)
        return true;
    if(add_newline)
        scroll->display_string("\n");
    Obj *wobj = game_type == NUVIE_GAME_U6 ? actor->inventory_get_readied_object((uint8)location) : NULL;
    if(wobj) // [U6 orig] 0x2D84C / 0x2DA6B: the weapon record's name alone, ds:049D (plan 109i-39b)
      scroll->display_fmt_string("Attack with %s-", static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_name(wobj).c_str());
    else
      scroll->display_fmt_string("Attack with %s-", obj_manager->get_obj_name(weapon->obj_n));
    return true;
   }

 return false;
}

void Player::attack(MapCoord target, Actor *target_actor)
{
 MsgScroll *scroll = Game::get_game()->get_scroll();
 
 if(weapon_can_hit(target.x,target.y))
 {
   if(!target_actor)
       target_actor = actor_manager->get_actor(target.x,target.y,actor->get_z());

   if(game_type == NUVIE_GAME_U6)
   {
     Obj *w = current_weapon >= 0 ? u6_weapon_at(current_weapon) : NULL;
     Actor *wa = (current_weapon >= 0 && !w) ? u6_weapon_actor_at(current_weapon) : NULL;
     if(current_weapon < 0 || w)
       actor->attack_with(w, target, target_actor);   // §154: the list's object (NULL: bare hands / the ship)
     else if(wa)
       actor->attack_with(NULL, target, target_actor, wa); // plan 109 §513 D2b-2a: an actor record as the weapon
     else if(Obj *ph = u6_free_phantom(current_weapon))
       actor->attack_with(ph, target, target_actor);       // plan 109 §513 D2b-2b-1: a free record's words (script-owned)
   }
   else
     actor->attack(current_weapon, target, target_actor);

   if(target_actor)
   {
	   party->set_combat_target(actor->id_n == 0 ? 0 : party->get_member_num(actor), target_actor);
   }
   else
   {
	   Obj *target_obj = obj_manager->get_obj(target.x,target.y,actor->get_z());
	   if(target_obj)
	   {
		   party->set_combat_target(actor->id_n == 0 ? 0 : party->get_member_num(actor), MapCoord(target_obj));
	   }
   }
 }
 else
 {
   scroll->display_string(game_type == NUVIE_GAME_U6 ? "Out of range!\n" : "\nOut of range!\n"); // U6: Event::attack gave the "\n" (§149)
   if(game_type == NUVIE_GAME_U6)
   {
     // [U6 orig] plan 109i-42 §194: 0x2DA08 ds:04A7 = -1, 0x2DA0E-0x2DA15 sound 0xC (SFX_FAILURE)
     u6_attack_record = -1;
     Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_FAILURE);
   }
 }

 //actor_manager->startActors(); // end player turn
 return;
}

// Switch to controlling another actor
void Player::update_player(Actor *next_player, bool preserve_worktype)
{
    MsgScroll *scroll = Game::get_game()->get_scroll();
    bool same_actor = (next_player == get_actor());
    set_actor(next_player, preserve_worktype); // redirects to ActorManager::set_player()
    set_mapwindow_centered(true);

    if(!scroll->can_display_prompt() && same_actor)
        return;
    if(game_type == NUVIE_GAME_U6 && scroll->is_talking())
        return; // [U6 orig] plan 125: 0x13AE6 only sets ds:033B - a talk goes on (the inn's night, 0x1890C), its end brings the prompt
    scroll->command_prompt();
}

/* Rest and repair ship. */
void Player::repairShip()
{
    MsgScroll *scroll = Game::get_game()->get_scroll();
    Actor *ship = get_actor();

    if(ship->get_obj_n() != OBJ_U6_SHIP)
        return;
    // ship actor's health is hull strength
    if(ship->get_hp()+5 > 100) ship->set_hp(100);
    else                       ship->set_hp(ship->get_hp()+5);

    scroll->display_fmt_string("Hull Strength: %d%%\n", ship->get_hp());

    if(!Game::get_game()->get_script()->call_advance_time(5)) return;
    Game::get_game()->time_changed();
}
