#ifndef __Weather_h__
#define __Weather_h__

/*
 *  Weather.h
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

#include "nuvieDefs.h"
#include "CallBack.h"
#include "Map.h"

class Configuration;
class NuvieIO;
class CallBack;
class GameClock;
class GameTimedCallback;

using std::list;
using std::string;

//our callbacks

#define WEATHER_CB_CHANGE_WIND_DIR 1
#define WEATHER_CB_END_ECLIPSE     2
#define WEATHER_WIND_CALM 8

class Weather: public CallBack
{
	Configuration *config;
	GameClock *clock;
	nuvie_game_t gametype; // what game is being played?
 
	uint8 wind_dir;
	std::list<CallBack *>wind_change_notification_list;
 
	GameTimedCallback *wind_timer;
 
	public:

	Weather(Configuration *cfg, GameClock *c, nuvie_game_t type);
	~Weather();

	bool load(NuvieIO *objlist);
	bool save(NuvieIO *objlist);
 
	std::string get_wind_dir_str();
	uint8 get_wind_dir() { return wind_dir; }
	bool is_displaying_from_wind_dir() { return display_from_wind_dir; }
	bool set_wind_dir(uint8 new_wind_dir);
	void u6_set_calm(); // [U6 orig] 0x132A6(1)'s reset: ds:2C53 = 0xFF, no random number, no new timer (plan 109i-42-2a)
	void u6_wind_turn(int force); // [U6 orig] 0x132A6(force) on the centre level (plan 109i-42 §31)
	void u6_set_wind_raw(uint8 dir); // [U6 orig] a direct write of ds:2C53 (the fan 0x35766), no level rule, no timer
	static bool u6_party_view_shown(); // [U6 orig] ds:04C0 0x91 (the party list) / 0x9E (a portrait's key wait)
	bool add_wind_change_notification_callback(CallBack *caller);
	bool set_moonstone(uint8 moonstone,MapCoord where);
	MapCoord get_moonstone(uint8 moonstone);
	void update_moongates();
  
	bool is_eclipse();
	bool is_moon_visible();

	uint16 callback(uint16 msg, CallBack *caller, void *data = NULL);
 
	protected:
 
	uint8 load_wind(NuvieIO *objlist);
	bool save_wind(NuvieIO *objlist);
	void change_wind_dir();
	inline void set_wind_change_callback();
	inline void send_wind_change_notification_callback();
	void clear_wind();
	bool display_from_wind_dir;
};

#endif /* __Weather_h__ */
