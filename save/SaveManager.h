#ifndef __SaveManager_h__
#define __SaveManager_h__

/*
 *  SaveManager.h
 *  Nuvie
 *
 *  Created by Eric Fry on Wed Apr 28 2004.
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

#include <string>
#include <list>

#include "GUI_CallBack.h"

#define QUICK_LOAD true
#define QUICK_SAVE false

class Configuration;


class SaveDialog;
class SaveGame;
class SaveSlot;

class SaveManager : public GUI_CallBack
{
 Configuration *config;
 ActorManager *actor_manager;
 ObjManager *obj_manager;

 int game_type;

 SaveGame *savegame;

 std::string savedir;
 std::string search_prefix; //eg. nuvieU6, nuvieMD or nuvieSE
 // gui widgets;

 SaveDialog *dialog;

 // [U6 orig] plan 109i-42 ds2CC4 residual b: the start load (main 0x1190E) runs no party-mode reset 0x2B1AC when not
 // in combat, the restore 0x149D7 does. u6_startup: the current load request is the start load (Game.cpp); u6_keep: the
 // load being finished is an original-image start load (set by SaveGame::load_objlist for its load_game)
 bool u6_startup, u6_keep;

 public:

 SaveManager(Configuration *cfg);
 virtual ~SaveManager();

 bool init();

 bool load_save();
 bool load_save_startup();
 bool load_latest_save();
 int u6_current_portrait();                    // plan 112w: ds:2CCB of the savegame a start would load
 static bool u6_game_in_progress(Configuration *cfg); // plan 112w: u.exe 0x14066's check, before there is a game

 void create_dialog();
 SaveDialog *get_dialog() { return dialog; }

 bool load(SaveSlot *save_slot);
 bool save(SaveSlot *save_slot);
 bool quick_save(int save_num, bool load);
 bool u6_restore();             // plan 113a: Ctrl-R's Y - the latest save, no text
 bool quiet_save(int save_num); // plan 109 §513 W6-1a: the quick save file written with no text
 bool selftest_save(int save_num); // plan 104 self-test (U6_SELFTEST): a quick save without the UI checks
 bool selftest_load(int save_num); // plan 109i-42 section 113: same production load path, without UI checks
 bool u6_load_is_startup() const { return u6_startup; }
 void u6_set_load_keeps_party(bool keep) { u6_keep = keep; }
 bool u6_load_keeps_party() const { return u6_keep; }

 std::string get_new_savefilename();
 std::string get_savegame_directory() { return savedir; }

 GUI_status callback(uint16 msg, GUI_CallBack *caller, void *data);

 protected:



};

#endif /* __SaveManager_h__ */
