/*
 *  SaveManager.cpp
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

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include "nuvieDefs.h"
#include "Configuration.h"

#include "Actor.h"
#include "ActorManager.h"
#include "U6misc.h"
#include "U6LList.h"
#include "SaveManager.h"
#include "NuvieIOFile.h"
#include "NuvieFileList.h"

#include "GUI.h"
//#include "Game.h"
#include "Event.h"
#include "Console.h"
#include "SaveDialog.h"
#include "SaveSlot.h"
#include "SaveGame.h"
#include "MsgScroll.h"
#include "Utils.h"
//#include <direct.h>

#ifdef HAVE_JOYSTICK_SUPPORT
#include "Keys.h"
#endif

#if defined __linux__ || MACOSX
#include <sys/stat.h>
#endif

SaveManager::SaveManager(Configuration *cfg)
{
 u6_startup = false; u6_keep = false;
 config = cfg;
 dialog = NULL;
 actor_manager = NULL;
 obj_manager = NULL;
 savegame = NULL;
 game_type = 0;
}

// setup the savedir variable.
// throws if the directory is not found or inaccessable
bool SaveManager::init()
{
 std::string savedir_key;

 config->value("config/GameType",game_type);

 search_prefix.assign("nuvie");
 search_prefix.append(get_game_tag(game_type));

 savegame = new SaveGame(config);

 savedir_key = config_get_game_key(config);

 savedir_key.append("/savedir");

 config->value(savedir_key, savedir);

 if(savedir.size() == 0)
   {
#ifdef WIN32
    DEBUG(0,LEVEL_WARNING,"savedir config variable not found. Using current directory for saves!\n");
    savedir.assign("");
#elif defined(__linux__)
    DEBUG(0,LEVEL_WARNING,"savedir config variable not found. Using ~/.nuvie for saves.\n");
    savedir = getenv("HOME") ? getenv("HOME") : ".";
    savedir += "/.nuvie";
    if(directory_exists(savedir.c_str()) == false && !savedir.empty()) {
      // try to create the save dir if it doesn't exist
      DEBUG(0,LEVEL_NOTIFICATION,"creating directory ~/.nuvie\n");
      mkdir(savedir.c_str(), 0700);
    }
#else
    DEBUG(0,LEVEL_WARNING,"savedir config variable not found. Using current directory for saves!\n");
    savedir.assign(".");
#endif
   }

/*
   if(directory_exists(savedir.c_str()) == false && !savedir.empty())
	   // try to create the save dir if it doesn't exist
	   mkdir(savedir.c_str());
*/

   if(directory_exists(savedir.c_str()) == false)
   {
      //DEBUG(0,LEVEL_NOTIFICATION,"creating directory %s\n", savedir.c_str());
	   ConsoleAddInfo("Creating savegame directory: \"%s\"", savedir.c_str());
      if(mkdir_recursive(savedir.c_str(), 0700) != 0)
      {
         DEBUG(0,LEVEL_ERROR,"savedir '%s' either not found or not accessible!\n", savedir.c_str());
         ConsoleAddError("Setting Save Directory!");
         return false;
      }
   }

   ConsoleAddInfo("Save dir: \"%s\"", savedir.c_str());

 return true;
}

SaveManager::~SaveManager()
{
 delete savegame;
}

bool SaveManager::load_save()
{
	// [U6 orig] the start load (plan 109i-42 ds2CC4 residual b); a nested load inside it is a restore (selftest_load)
	struct Startup { bool &f, prev; Startup(bool &v) : f(v), prev(v) { f = true; } ~Startup() { f = prev; } } startup(u6_startup);
	return load_save_startup();
}

bool SaveManager::load_save_startup()
{
	bool newsave = false;

	config->value("config/newgame", newsave, false);

	if(newsave)
	{
		return savegame->load_new();
	}

	// [U6 orig] plan 112w: the install program has made a new savegame (--new-savegame) and there is no character yet
	config->value(config_get_game_key(config) + "/new_savegame", newsave, false);
	if(newsave)
		return savegame->load_new();

	return load_latest_save();
}

/* [U6 orig] plan 112w: the portrait byte ds:2CCB (OBJLIST 0x1C72, the portrait + 1; 0 = no character yet) of "the
 * savegame" - the original has one, here it is what load_save_startup loads: a new character not saved yet, the install
 * program's new savegame (config/ultima6/new_savegame), the latest save, savegame/OBJLIST, else the install files' */
int SaveManager::u6_current_portrait()
{
	bool flag;
	config->value("config/newgame", flag, false);
	if(flag)
	{
		int gender, portrait;
		config->value("config/newgamedata/gender", gender, 0);
		config->value("config/newgamedata/portrait", portrait, 0);
		return (uint8)(gender * 6 + portrait + 1);
	}
	config->value(config_get_game_key(config) + "/new_savegame", flag, false);
	if(flag)
		return 0;

	NuvieFileList filelist;
	if(filelist.open(savedir.c_str(), search_prefix.c_str(), NUVIE_SORT_TIME_DESC))
	{
		std::string *filename = filelist.get_latest(), fullpath;
		filelist.close();
		if(filename)
		{
			build_path(savedir, *filename, fullpath);
			int p = SaveGame::u6_slot_portrait(fullpath.c_str());
			if(p >= 0)
				return p;
		}
	}

	std::string path;
	NuvieIOFileRead objlist;
	int p = 0;
	config_get_path(config, "savegame/objlist", path);
	if(objlist.open(path) && objlist.get_size() > 0x1C72)
	{
		objlist.seek(0x1C72);
		p = objlist.read1();
	}
	objlist.close();
	return p;
}

bool SaveManager::u6_game_in_progress(Configuration *cfg)
{
	SaveManager m(cfg);
	m.init();
	return m.u6_current_portrait() != 0;
}

bool SaveManager::load_latest_save()
{
 NuvieFileList filelist;
 std::string *filename;
 std::string fullpath;

 if(filelist.open(savedir.c_str(), search_prefix.c_str(), NUVIE_SORT_TIME_DESC) == false)
 {
   ConsoleAddError("Opening " + savedir);
   return false;
 }
 filename = filelist.get_latest();

 filelist.close();

 if(filename != NULL)
   build_path(savedir, filename->c_str(), fullpath);

 if(!filename || savegame->load(fullpath.c_str()) == false) //try to load the latest save
   {
    if(savegame->load_original() == false)          // fall back to savegame/ if no nuvie savegames exist.
      {
       return savegame->load_new();                 // if all else fails try to load a new game.
      }
   }

 return true;
}

bool SaveManager::quick_save(int save_num, bool load)
{
	if(save_num < 0 || save_num > 999)
		return false;
	Event *event = Game::get_game()->get_event();

	if(event->get_mode() == EQUIP_MODE)
		event->set_mode(MOVE_MODE);
	if(event->get_mode() != MOVE_MODE || Game::get_game()->user_paused())
		return false;

	char buf[6];
	std::string text;
	MsgScroll *scroll = Game::get_game()->get_scroll();
	if(load) {
		text = "loading quick save ";
		event->close_gumps();
	} else {
		if(Game::get_game()->is_armageddon()) {
			scroll->message("Can't save. You killed everyone!\n\n");
			return false;
		} else if(event->using_control_cheat()) {
			scroll->message(" Can't save while using control cheat\n\n");
			return false;
		}
		text = "saving quick save ";
	}
	snprintf(buf, 6, "%03d\n", save_num);
	text.append(buf);
	scroll->display_string(text);

	char end_buf[8]; // 000.sav\0
	snprintf(end_buf, 8, "%03d.sav", save_num);
	std::string save_name = "nuvie";

	save_name.append(get_game_tag(game_type));
	save_name.append("qs");
	save_name.append(end_buf);

	std::string fullpath;
	build_path(savedir, save_name.c_str(), fullpath);
	const char *fullpath_char = fullpath.c_str();

	if(load) {
		if(fileExists(fullpath_char)) {
			if(savegame->load(fullpath_char)) {
				return true;
			} else {
				scroll->message("\nfailed!\n\n");
				return false;
			}
		} else {
			scroll->display_string(save_name);
			scroll->message(" not found!\n\n");
			return false;
		}
	}

	return savegame->save(fullpath_char, &save_name); // always true
}

/* plan 104 self-test only (Lua u6_test_save, env U6_SELFTEST): the quick save file nuvie<tag>qs<nnn>.sav, written
 * without quick_save's mode checks (the self-test runs inside load_game) */
bool SaveManager::selftest_save(int save_num)
{
	return quiet_save(save_num);
}

/* [U6 orig] plan 109 §513 W6-1a: the save command 0xAA's Y (0x14350 -> 0x14EDF) writes the save with no text - here the
 * quick save file nuvie<tag>qs<nnn>.sav, without quick_save's "saving quick save" line */
bool SaveManager::quiet_save(int save_num)
{
	if(save_num < 0 || save_num > 999)
		return false;
	char end_buf[8];
	snprintf(end_buf, 8, "%03d.sav", save_num);
	std::string save_name = "nuvie";
	save_name.append(get_game_tag(game_type));
	save_name.append("qs");
	save_name.append(end_buf);
	std::string fullpath;
	build_path(savedir, save_name.c_str(), fullpath);
	savegame->u6_quiet = true;
	const bool ok = savegame->save(fullpath.c_str(), &save_name);
	savegame->u6_quiet = false;
	return ok;
}

/* [U6 orig] plan 113a: 0x14358's Y -> 0x149D7 -> u6_load_savegame, which prints nothing */
bool SaveManager::u6_restore()
{
	savegame->u6_quiet = true;
	const bool ok = load_latest_save();
	savegame->u6_quiet = false;
	return ok;
}

bool SaveManager::selftest_load(int save_num)
{
	struct Restore { bool &f, prev; Restore(bool &v) : f(v), prev(v) { f = false; } ~Restore() { f = prev; } } restore(u6_startup);
	if(save_num < 0 || save_num > 999) return false;
	char end_buf[8]; snprintf(end_buf,8,"%03d.sav",save_num);
	std::string save_name="nuvie";
	save_name.append(get_game_tag(game_type)); save_name.append("qs"); save_name.append(end_buf);
	std::string fullpath; build_path(savedir,save_name.c_str(),fullpath);
	return savegame->load(fullpath.c_str());
}

void SaveManager::create_dialog()
{
 GUI *gui = GUI::get_gui();

 if(dialog == NULL)
   {
    dialog = new SaveDialog((GUI_CallBack *)this);
    dialog->init(savedir.c_str(), search_prefix.c_str());
    dialog->grab_focus();
    gui->AddWidget(dialog);
    gui->lock_input(dialog);
   }

 return;
}

bool SaveManager::load(SaveSlot *save_slot)
{
 std::string save_filename;

 if(save_slot->get_filename()->size() == 0)
 {
   if(!save_slot->is_new_save() && savegame->load_original())
     return true;
   else
     return savegame->load_new();
 }

 build_path(savedir, save_slot->get_filename()->c_str(), save_filename);

 return savegame->load(save_filename.c_str());
}

bool SaveManager::save(SaveSlot *save_slot)
{
 std::string save_filename;
 std::string save_fullpath;
 std::string save_desc;



 save_filename.assign(save_slot->get_filename()->c_str());

 if(save_filename.size() == 0)
   save_filename = get_new_savefilename();

 build_path(savedir, save_filename, save_fullpath);

 save_desc = save_slot->get_save_description();
 return savegame->save(save_fullpath.c_str(), &save_desc);
}

std::string SaveManager::get_new_savefilename()
{
 uint32 max_count;
 uint32 count;
 std::string *filename;
 std::string new_filename;
 std::string search_prefix;
 std::string num_str;
 char end_buf[8]; // 000.sav\0
 NuvieFileList filelist;

 max_count = 0;

 search_prefix = "nuvie";
 search_prefix.append(get_game_tag(game_type));

 new_filename = search_prefix;

 filelist.open(savedir.c_str(), search_prefix.c_str(), NUVIE_SORT_TIME_DESC);

 for(;(filename = filelist.next());)
   {
    // search for highest save number here.
    num_str = filename->substr(7,3); //extract the number.
    count = atoi(num_str.c_str());
    if(count > max_count)
      max_count = count;
   }

 filelist.close();

 max_count++;

 snprintf(end_buf, 8, "%03d.sav",max_count);

 new_filename.append(end_buf);

 return new_filename;
}

GUI_status SaveManager::callback(uint16 msg, GUI_CallBack *caller, void *data)
{
 SaveSlot *save_slot;

 if(caller == dialog)
  {
   GUI_Dialog *gamemenu_dialog = Game::get_game()->get_event()->get_gamemenu_dialog();
   switch(msg)
     {
       case SAVEDIALOG_CB_DELETE : dialog = NULL; break;

       case SAVEDIALOG_CB_LOAD : save_slot = (SaveSlot *)data;
                                 if(load(save_slot) == false)
                                    return GUI_PASS;
        #ifdef HAVE_JOYSTICK_SUPPORT
                                 Game::get_game()->get_keybinder()->set_enable_joy_repeat(true);
        #endif
                                 if(gamemenu_dialog != NULL)
                                    gamemenu_dialog->callback(0, (GUI_CallBack *)gamemenu_dialog, (void *)gamemenu_dialog);
                                    //callback_object->callback(GameplayDialog_CB_DELETE, this, this);
                                 break;

       case SAVEDIALOG_CB_SAVE : save_slot = (SaveSlot *)data;
                                 if(save(save_slot) == false)
                                    return GUI_PASS;
                                 if(gamemenu_dialog != NULL)
                                    GUI::get_gui()->lock_input(gamemenu_dialog);
                                 break;
       default : break;
     }
  }

 return GUI_YUM;
}
