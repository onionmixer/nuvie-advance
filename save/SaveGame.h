#ifndef __SaveGame_h__
#define __SaveGame_h__

/*
 *  SaveGame.h
 *  Nuvie
 *
 *  Created by Eric Fry on Sat May 22 2004.
 *  Copyright (c) 2004. All rights reserved.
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

#define NUVIE_SAVE_VERSION_MAJOR 0
#define NUVIE_SAVE_VERSION_MINOR 5  // [U6 orig] plan 104: 4 = a flag byte after the thumbnail (1: original objblk images);
                                    // plan 109 schedule S6f: 5 = the same layout, written with the original schedule machine
#define NUVIE_SAVE_VERSION_OLD   (0 * 256 + 3)
#define NUVIE_SAVE_VERSION_V4    (0 * 256 + 4)

#define NUVIE_SAVE_VERSION       NUVIE_SAVE_VERSION_MAJOR * 256 + NUVIE_SAVE_VERSION_MINOR

#define MAX_SAVE_DESC_LENGTH    52

#include <string>
#include "SDL.h"

class Configuration;
class ActorManager;
class ObjManager;
class Actor;
class Map;
class NuvieIO;
class NuvieIOFileWrite;

struct SaveHeader
{
 uint16 num_saves;
 uint32 actual_play_time; //total play time for this save game in minutes.
 uint32 game_play_time; //total play time for this save game measured in game turns.
 std::string save_description;
 std::string player_name;
 uint8 player_gender;
 uint8 str, intelligence, dex;
 uint16 level;
 uint16 exp;
 
 SDL_Surface *thumbnail;
 unsigned char *thumbnail_data;

 SaveHeader() { num_saves = 0; actual_play_time = 0; game_play_time = 0; player_gender = 0; str = 0; intelligence = 0; dex = 0; level = 0; exp = 0; thumbnail = NULL; thumbnail_data = NULL; };
};

class SaveGame
{
 bool s3_mixed = false;                         // plan 109 S7e S3: the next save is the mixed one (then the hang)
 std::vector<unsigned char> s3_prev_objlist;
 Configuration *config;

 SaveHeader header;

 NuvieIOBuffer objlist;

 public:

 SaveGame(Configuration *cfg);
 ~SaveGame();

 void init(ObjManager *obj_manager);

 bool load_new();
 bool load_original();
 SaveHeader *load_info(NuvieIOFileRead *loadfile);
 bool u6_quiet = false;                         // plan 113a: Ctrl-S / Ctrl-R's Y (0x14EDF, 0x149D7) - no "Game Saved" / "Game Loaded"
 bool load(const char *filename);

 bool check_version(NuvieIOFileRead *loadfile);

 bool save(const char *filename, std::string *save_description);


 static int u6_slot_portrait(const char *filename);   // plan 112w: a U6 save's OBJLIST 0x1C72, -1 when it is not loaded

 uint16 get_num_saves() { return header.num_saves; };

 protected:

 bool load_objlist();
 bool save_objlist();
 void start_flags_clear();
 bool save_thumbnail(NuvieIOFileWrite *savefile);
 bool load_images(NuvieIOFileRead *loadfile);

 void clean_up();

 void update_objlist_for_new_game();
 void update_objlist_for_new_game_u6();
 void update_objlist_for_new_game_se();
 void update_objlist_for_new_game_md();
};

#endif /* __SaveGame_h__ */
