/*
 *  Weather.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Fri Aug 04 2006.
 *  Copyright (c) 2006. All rights reserved.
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

#include <list>
#include <cassert>
#include <cmath>
#include "nuvieDefs.h"
#include "Configuration.h"
#include "CallBack.h"

#include "NuvieIO.h"
#include "U6misc.h"
#include "U6LList.h"
#include "Weather.h"
#include "U6ObjListBridge.h"
#include "Game.h"
#include "GameClock.h"
#include "Objlist.h"
#include "TimedEvent.h"
#include "ViewManager.h"
#include "MapWindow.h"
#include "Map.h"
#include "Script.h"
#include "Player.h"
#include "Actor.h"
#include "PartyView.h"

//the longest we will go before having a change in wind direction
#define WEATHER_MAX_WIND 30 

Weather::Weather(Configuration *cfg, GameClock *c, nuvie_game_t type)
{
	config = cfg;
	clock = c;
	gametype = type;
 
	wind_dir = NUVIE_DIR_NONE;
	wind_timer = NULL;
	string s;
	config->value(config_get_game_key(config) + "/displayed_wind_dir", s, "from");
	if(s == "to")
		display_from_wind_dir = false;
	else
		display_from_wind_dir = true;
}

Weather::~Weather()
{

}
 
bool Weather::load(NuvieIO *objlist)
{
	clear_wind();
    
	if(gametype == NUVIE_GAME_U6)
	{
		wind_dir = load_wind(objlist);
		set_wind_change_callback(); //set a timer to change the wind direction in the future.
		send_wind_change_notification_callback();
	}

	return true;
}

MapCoord Weather::get_moonstone(uint8 moonstone) 
{
  if (moonstone<8) // FIXME: hardcoded constant
    return Game::get_game()->get_script()->call_moonstone_get_loc(moonstone+1);

  DEBUG(0,LEVEL_ERROR,"get_moonstone(%d): Moonstone out of range\n",moonstone);
  return MapCoord(0,0,0);
}
bool Weather::set_moonstone(uint8 moonstone,MapCoord where) 
{
  if (moonstone<8) // FIXME: hardcoded constant
  {
    Game::get_game()->get_script()->call_moonstone_set_loc(moonstone+1,where); //phase starts at 1 in script.
    return true;
  }
  DEBUG(0,LEVEL_ERROR,"set_moonstone(%d): Moonstone out of range\n",moonstone);
  return false;
}

void Weather::update_moongates()
{
	U6ObjListBridge *bridge = U6ObjListBridge::get();
	const unsigned generation = bridge->generation();
	const bool was_active = bridge->active();
	bridge->txn_begin(U6OL_MOONGATE); // [U6 orig] 0x131CA: gates created/deleted are mirrored in the shadow list model
	if(bridge->generation() != generation || (was_active && !bridge->active()))
	{
		if(bridge->generation() == generation) bridge->txn_end();
		return;
	}
	Game::get_game()->get_script()->call_update_moongates(is_moon_visible());
	if(bridge->generation() == generation) bridge->txn_end(); // same-model stop still closes its scope; a new load owns its transactions
}

uint8 Weather::load_wind(NuvieIO *objlist)
{
	const uint8 wind_tbl[8] = {
		NUVIE_DIR_N,
		NUVIE_DIR_NE,
		NUVIE_DIR_E,
		NUVIE_DIR_SE,
		NUVIE_DIR_S,
		NUVIE_DIR_SW,
		NUVIE_DIR_W,
		NUVIE_DIR_NW };
     
	uint8 objlist_wind;
    
	objlist->seek(OBJLIST_OFFSET_U6_WIND_DIR);
	objlist_wind = objlist->read1();
    
	if(objlist_wind > 7) //objlist 0xff = Calm 'C'
		return NUVIE_DIR_NONE;

	return wind_tbl[objlist_wind];
}

void Weather::clear_wind()
{
	if(wind_timer) {
		wind_timer->stop_timer();
		wind_timer = NULL;
	}

	
	wind_dir = NUVIE_DIR_NONE;
	
	return;
}

bool Weather::save(NuvieIO *objlist)
{
	if(gametype == NUVIE_GAME_U6)
	{
		save_wind(objlist);
	}
	
    return true;
}

bool Weather::save_wind(NuvieIO *objlist)
{
	// [U6 orig] plan 109i-42 §31: indexed by NUVIE_DIR_* (N, E, S, W, ...) - the table had E and S swapped
	const uint8 wind_tbl[] = {
		OBJLIST_U6_WIND_DIR_N,
		OBJLIST_U6_WIND_DIR_E,
		OBJLIST_U6_WIND_DIR_S,
		OBJLIST_U6_WIND_DIR_W,
		OBJLIST_U6_WIND_DIR_NE,
		OBJLIST_U6_WIND_DIR_SE,
		OBJLIST_U6_WIND_DIR_SW,
		OBJLIST_U6_WIND_DIR_NW,
		OBJLIST_U6_WIND_DIR_C };
        
	objlist->seek(OBJLIST_OFFSET_U6_WIND_DIR);
	objlist->write1(wind_tbl[wind_dir]);
    
	return true;
}

bool Weather::is_eclipse()
{
	if(gametype != NUVIE_GAME_U6 || clock->get_timer(GAMECLOCK_TIMER_U6_ECLIPSE) == 0)
		return false;

	return true;
}

bool Weather::is_moon_visible()
{
	//FIXME this is duplicated logic. Maybe we should look at how the original works out moon locations

	uint8 day = clock->get_day();
	uint8 hour = clock->get_hour();
    uint8 phase = 0;
    // trammel (starts 1 hour ahead of sun)
    phase = uint8(nearbyint((day-1)/TRAMMEL_PHASE)) % 8;
    uint8 posA = ((hour + 1) + 3*phase) % 24; // advance 3 positions each phase-change
    if(posA >= 5 && posA <= 19)
    	return true;

    // felucca (starts 1 hour behind sun)
    // ...my FELUCCA_PHASE may be wrong but this method works with it...
    sint8 phaseb = (day-1) % uint8(nearbyint(FELUCCA_PHASE*8)) - 1;
    phase = (phaseb >= 0) ? phaseb : 0;
    uint8 posB = ((hour - 1) + 3*phase) % 24; // advance 3 positions per phase-change

    if(posB >= 5 && posB <= 19)
        return true;

	return false;
}

string Weather::get_wind_dir_str()
{
	string s;
	if(display_from_wind_dir) {
		const char from_names[9][3] = {"N","E","S","W","NE","SE","SW","NW","C"};
		s = from_names[wind_dir];
	} else {
		const char to_names[9][3] = {"S","W","N","E","SW","NW","NE","SE","C"};
		s = to_names[wind_dir];
	}

	return s;
}

void Weather::change_wind_dir()
{
	uint8 new_wind_dir;

	new_wind_dir = U6ObjListBridge::code_rand() % 9;

  set_wind_dir(new_wind_dir);
	return;
}

void Weather::u6_set_calm()
{
	if(wind_dir == NUVIE_DIR_NONE)
		return;
	wind_dir = NUVIE_DIR_NONE;
	send_wind_change_notification_callback();
}

/* [U6 orig] plan 109i-42 §31: 0x132A6(force) - on the centre level 1..4 (signed) a blowing wind (ds:2C53 >= 0, a signed
 * byte) becomes calm (0xFF) and force = 1; without force rand(0, 0x3F) is drawn, and when it is 0 on level 0 or 5 the
 * wind becomes rand(0, 8) - 1 (-1 calm, 0..7 N NE E SE S SW W NW). */
void Weather::u6_wind_turn(int force)
{
	static const sint8 to_orig[9] = { 0, 2, 4, 6, 1, 3, 5, 7, -1 };   // NUVIE_DIR_N, E, S, W, NE, SE, SW, NW, NONE
	static const uint8 from_orig[8] = { NUVIE_DIR_N, NUVIE_DIR_NE, NUVIE_DIR_E, NUVIE_DIR_SE,
	                                    NUVIE_DIR_S, NUVIE_DIR_SW, NUVIE_DIR_W, NUVIE_DIR_NW };
	sint16 z = Game::get_game()->get_player()->get_location_level();   // ds:2C5A (plan 109: the parked alias record 0 too)
	sint8 w = wind_dir < 9 ? to_orig[wind_dir] : -1, old = w;
	if(z > 0 && z < 5 && w >= 0)
	{
		w = -1;
		force = 1;
	}
	if(force == 0)
	{
		int gate = U6ObjListBridge::code_rand() % 64;                     // 0x3B8F9: lo + rand % (hi - lo + 1)
		if(gate == 0 && (z == 0 || z == 5))
			w = (sint8)(U6ObjListBridge::code_rand() % 9) - 1;
	}
	if(w != old)
	{
		wind_dir = w < 0 ? NUVIE_DIR_NONE : from_orig[w];
		send_wind_change_notification_callback();
	}
}

void Weather::u6_set_wind_raw(uint8 dir)
{
	if(dir >= 9 || dir == wind_dir)
		return;
	wind_dir = dir;
	send_wind_change_notification_callback();
}

bool Weather::u6_party_view_shown()
{
	ViewManager *vm = Game::get_game()->get_view_manager();
	return vm && vm->get_current_view() == (View *)vm->get_party_view();
}

bool Weather::set_wind_dir(uint8 new_wind_dir)
{
	uint8 old_wind_dir = wind_dir;
	
	if(new_wind_dir >= 9)
		return false;

	clear_wind();
	if(Game::get_game()->get_map_window()->in_dungeon_level())
		wind_dir = NUVIE_DIR_NONE;
	else
		wind_dir = new_wind_dir;

	if(wind_dir != old_wind_dir)
		send_wind_change_notification_callback();

	set_wind_change_callback();

	return true;
}

inline void Weather::set_wind_change_callback()
{
	// [U6 orig] plan 109i-42 §31: U6's wind changes only in 0x132A6 (each 0x13305 call), never on a timer
	if(gametype == NUVIE_GAME_U6)
		return;
	uint16 length = (U6ObjListBridge::code_rand() % WEATHER_MAX_WIND) + 1;
	uint8 *cb_msgid = new uint8;
	*cb_msgid = WEATHER_CB_CHANGE_WIND_DIR;
	wind_timer = new GameTimedCallback((CallBack *)this, cb_msgid, length);
	DEBUG(0,LEVEL_DEBUGGING,"Adding wind change timer. Length = %d\n",length);
}

inline void Weather::send_wind_change_notification_callback()
{
	std::list<CallBack *>::iterator cb_iter;
	for(cb_iter = wind_change_notification_list.begin(); cb_iter != wind_change_notification_list.end(); cb_iter++)
		(*cb_iter)->callback(WEATHER_CB_CHANGE_WIND_DIR, (CallBack *)this, NULL);
}

bool Weather::add_wind_change_notification_callback(CallBack *caller)
{
	wind_change_notification_list.push_back(caller);
    
	return true;
}


uint16 Weather::callback(uint16 msg, CallBack *caller, void *data)
{
	uint8 *cb_msgid = (uint8 *)callback_user_data;
 
	switch(*cb_msgid)
	{
		case WEATHER_CB_CHANGE_WIND_DIR : wind_timer = NULL; change_wind_dir(); break;
		default : DEBUG(0,LEVEL_ERROR,"Weather: Unknown callback!\n"); break;
	}
    
	delete cb_msgid;
    
	return 1;
}

