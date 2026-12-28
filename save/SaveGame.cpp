/*
 *  SaveGame.cpp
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

#include <list>
#include <cassert>

#include "SDL.h"

#include "nuvieDefs.h"
#include "U6misc.h"
#include "NuvieIO.h"
#include "NuvieIOFile.h"
#include "U6Lzw.h"
#include "GUI.h"
#include "Console.h"
#include "SaveGame.h"
#include "SaveManager.h"
#include "U6ObjListBridge.h"
#include "Configuration.h"
#include "Game.h"
#include "ObjManager.h"
#include "Objlist.h"
#include "ActorManager.h"
#include "EggManager.h"
#include "Actor.h"
#include "ViewManager.h"
#include "MapWindow.h"
#include "MsgScroll.h"
#include "Party.h"
#include "Player.h"
#include "Portrait.h"
#include "GameClock.h"
#include "CommandBar.h"
#include "Weather.h"
#include "Script.h"
#include "Event.h"
#include "SoundManager.h"

#ifdef WIN32
  #define OBJLIST_FILENAME "savegame\\objlist"
  #define OBJBLK_FILENAME  "savegame\\objblkxx"
#else
  #define OBJLIST_FILENAME "savegame/objlist"
  #define OBJBLK_FILENAME  "savegame/objblkxx"
#endif

SaveGame::SaveGame(Configuration *cfg)
{
 config = cfg;
 init(NULL); //we don't need ObjManager here as there will be nothing to clean at this stage. :-)
}

SaveGame::~SaveGame()
{
 objlist.close();
 clean_up();
}

void SaveGame::init(ObjManager *obj_manager)
{
 header.save_description.assign("");

 if(objlist.get_size() > 0)
   objlist.close();

 if(obj_manager)
   obj_manager->clean();

 return;
}


bool SaveGame::load_new()
{
 std::string filename;
 U6Lzw lzw;
 NuvieIOBuffer buf;
 unsigned char *data;
 uint32 decomp_size;
 ObjManager *obj_manager;
 uint8 i;
 uint32 pos;

 obj_manager = Game::get_game()->get_obj_manager();

 init(obj_manager);
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bridge->begin_original_load(); // [U6 orig] the start save: the original list model follows this game (plan 28 2a-3a)

 // load surface chunks

 config_get_path(config,"lzobjblk",filename);
 data = lzw.decompress_file(filename, decomp_size);

 buf.open(data, decomp_size, NUVIE_BUF_NOCOPY);

 for(i=0;i<64;i++)
   {
    bridge->set_block(i);
    obj_manager->load_super_chunk(&buf, 0, i);
   }

 buf.close();
 free(data);

 // load dungeon chunks

 config_get_path(config,"lzdngblk",filename);
 data = lzw.decompress_file(filename,decomp_size);

 buf.open(data, decomp_size, NUVIE_BUF_NOCOPY);

 for(i=0;i<5;i++)
   {
    bridge->set_block(0x40 + i); // dungeon level i+1 (the level argument here is not what places the objects)
    obj_manager->load_super_chunk(&buf, i, 0);
   }
 bridge->set_block(-1);

 pos = buf.position();
 buf.close();

 // load objlist

 objlist.open(&data[pos], decomp_size - pos, NUVIE_BUF_COPY);

 update_objlist_for_new_game();

 bool loaded = load_objlist();
 if(!loaded) { free(data); return false; }

 Actor *player = Game::get_game()->get_player()->get_actor();
 // [U6 orig] a new game is the start save loaded by 0x14A6A: one egg pass from the cache refresh (done by
 // [U6 orig] load_objlist's obj_manager->update), no extra teleport pass
 if(Game::get_game()->get_game_type() != NUVIE_GAME_U6)
   Game::get_game()->get_egg_manager()->spawn_eggs(player->get_x(), player->get_y(), player->get_z(), true);

 free(data);

 return true;
}

bool SaveGame::load_original()
{
 std::string path, objlist_filename, objblk_filename;
 unsigned char *data;
 //char *filename;
 char x,y;
 uint16 len;
 uint8 i;
 NuvieIOFileRead *objblk_file;
 NuvieIOFileRead objlist_file;
 ObjManager *obj_manager;

 objblk_file = new NuvieIOFileRead();

 obj_manager = Game::get_game()->get_obj_manager();

 init(obj_manager);
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bridge->begin_original_load(); // [U6 orig] an original savegame: the original list model follows this game

 objblk_filename = OBJBLK_FILENAME;
 len = objblk_filename.length();

 i = 0;

 for(y = 'a';y < 'i'; y++)
  {
   for(x = 'a';x < 'i'; x++)
    {
     objblk_filename[len-1] = y;
     objblk_filename[len-2] = x;
     ConsoleAddInfo("Loading file: %s", objblk_filename.c_str());
	 config_get_path(config, objblk_filename, path);
     if(objblk_file->open(path) == false)
       {
        delete objblk_file;
        return false;
       }

     bridge->set_block(i);
     if(obj_manager->load_super_chunk((NuvieIO *)objblk_file,0,i) == false)
       {
        delete objblk_file;
        return false;
       }
     i++;
     objblk_file->close();
    }
  }

 objblk_filename[len-1] = 'i';

 for(i=0,x = 'a';x < 'f';x++,i++) //Load dungeons
  {
   objblk_filename[len-2] = x;
   config_get_path(config, objblk_filename, path);
   objblk_file->open(path);

   bridge->set_block(0x40 + i);
   if(obj_manager->load_super_chunk((NuvieIO *)objblk_file, i, 0) == false)
     {
      delete objblk_file;
      return false;
     }

   objblk_file->close();
  }
 bridge->set_block(-1);

 delete objblk_file;

 //print_egg_list();
 config_get_path(config, OBJLIST_FILENAME, objlist_filename);
 if(objlist_file.open(objlist_filename)==false)
   return false;

 data = objlist_file.readAll();

 objlist.open(data, objlist_file.get_size(), NUVIE_BUF_COPY);
 free(data);

 return load_objlist();
}


bool SaveGame::load_objlist()
{
 Game *game;
 GameClock *clock;
 ActorManager *actor_manager;
 ObjManager *obj_manager;
 ViewManager *view_manager;
 MapWindow *map_window;
 MsgScroll *scroll;
 CommandBar *command_bar;
 Player *player;
 Party *party;
 Portrait *portrait;
 Weather *weather;
 uint16 px, py;
 uint8 pz;

 game = Game::get_game();

 clock = game->get_clock();
 actor_manager = game->get_actor_manager();
 obj_manager = game->get_obj_manager();
 scroll = game->get_scroll();
 map_window = game->get_map_window();
 command_bar = game->get_command_bar();

 player = game->get_player();
 party = game->get_party();
 portrait = game->get_portrait();
 view_manager = game->get_view_manager();
 weather = game->get_weather();

 U6ObjListBridge *bridge = U6ObjListBridge::get();
 const bool original = game->get_game_type() == NUVIE_GAME_U6 && bridge->loading_original();
 MapCoord loaded_location(0, 0, 0);
 if(original)
   {
    uint8 selected = 0; bool aboard = false;
    if(!bridge->original_load_actor(&objlist, selected, aboard))
      {
       DEBUG(0, LEVEL_ERROR, "Original load: unsupported saved party/solo selector\n");
       return false;
      }
    uint32 saved = objlist.position();
    objlist.seek(0x100 + 3 * selected);
    uint32 packed = objlist.read1(); packed |= (uint32)objlist.read1() << 8; packed |= (uint32)objlist.read1() << 16;
    loaded_location = MapCoord(packed & 0x3FF, (packed >> 10) & 0x3FF, (packed >> 20) & 0xF);
    objlist.seek(saved);
   }
 
 if(game->get_game_type() == NUVIE_GAME_U6)
   bridge->ref_load_begin(); // plan 112s
 if(game->get_game_type() == NUVIE_GAME_U6)
   bridge->sched_load(&objlist); // [U6 orig] plan 109 schedule S1: 9491 / 8C42 / 2CAA.. before any callback or nested load

 game->get_event()->u6_rest_guard_cancel();
 if(game->get_sound_manager()) game->get_sound_manager()->u6_speaker_stop();
 portrait->load(&objlist); //load avatar portrait number.

 clock->load(&objlist);
 game->set_ethereal(false); // needs to go before actor_manager->load(&objlist);
 actor_manager->load(&objlist);

 party->load(&objlist);
 if(!player->load(&objlist)) return false;
 if(game->get_game_type() == NUVIE_GAME_U6)
   map_window->u6_centre_override(original, loaded_location.x, loaded_location.y); // 14DCA: raw selected, before native dead-proxy hiding
 {
   // [U6 orig] original-format loads: the list model is built here, before load_game and the 0x1838C update
   MapCoord leader = original ? loaded_location : player->get_actor()->get_location();
   U6ObjListBridge::get()->init_model(&objlist, leader.x, leader.y, leader.z);
 }
 
 weather->load(&objlist);
 
 command_bar->set_combat_mode(party->is_in_combat_mode()); // update CommandBar
 command_bar->load(&objlist);

  view_manager->reload();

  unsigned generation = bridge->generation();
  if(game->get_save_manager())   // [U6 orig] ds2CC4 residual b: an original-image start load keeps the saved party state
    game->get_save_manager()->u6_set_load_keeps_party(original && game->get_save_manager()->u6_load_is_startup());
  if(!game->get_script()->call_load_game(&objlist)) return false;
  if(bridge->generation() != generation) return true; // a nested load owns the new model and its suffix
  if(original && !bridge->active()) return true; // native image loaded; stop this suffix without starting another game
  game->get_event()->set_control_cheat(false);

 if(original)
   {
    int cx, cy; bridge->centre_model(cx, cy);
    uint16 z = (uint16)bridge->model().level;
    obj_manager->u6_update(cx, cy, z, false); // fresh original globals, including a native hidden selected actor
    if(bridge->generation() != generation) return true;
    if(!bridge->active()) return true;
    // [U6 orig] plan 109i-42 §223: U6Actor::init_ship bound whatever lies fore and aft of a loaded ship actor; the
    // original's hulls are 0x1A62D's geometric pick around record 0 (the cache 0x18146 is built now)
    if(!bridge->vehicle_ship_parts("load")) return true;
    bridge->body_sync_loaded();   // plan 112k
    bridge->centre_model(cx, cy); z = (uint16)bridge->model().level;
    bridge->fn_project("load"); // [U6 orig] plan 109i-42 §258: the walk's view after the load's 0x1838C update (§257's transient gone)
    if(!bridge->active()) return true;
    game->get_event()->u6_rest_song = false; game->get_event()->u6_talk_cmd = false; // §274: no command's 09A8 survives a load
    {
      // [U6 orig] plan 109i-42 §277: 0x2AE9A (0x14A3E in the restore, 0x11F5C at the start) - every DEX 0 becomes 1, actor
      // 0's worktype byte >= 0x80 becomes 0 (its 2CC3 / EBF3 step and the 0x2A4B6 call are recorded, not ported yet)
      ActorManager *amg = game->get_actor_manager();
      for(int a = 0; a < 0x100; a++)
        if(amg->get_actor((uint8)a) && amg->get_actor((uint8)a)->get_dexterity() == 0)
          amg->get_actor((uint8)a)->set_dexterity(1);
      if(amg->get_actor(0) && amg->get_actor(0)->get_worktype() >= 0x80)
        amg->get_actor(0)->u6_set_worktype_byte(0);
    }
    if(!game->get_save_manager() || !game->get_save_manager()->u6_load_is_startup())
      bridge->music_select(); // [U6 orig] plan 109i-42 §272: 0x149D7's 09A8, before its 0x13305(0)
    if(!map_window->u6_center_word(cx, cy, z)) return false;
    Actor *selected = player->get_actor();
    if(selected && selected->get_x() == cx && selected->get_y() == cy && selected->get_z() == z)
      map_window->u6_centre_override(false);
   }
 else
   {
    player->get_location(&px, &py, &pz);
    obj_manager->update(px, py, pz); // spawn eggs.
    map_window->centerMapOnActor(player->get_actor());
   }

 if(game->get_game_type() == NUVIE_GAME_U6)
   {
    bridge->view_load(); // [U6 orig] 0x14ED7 0x18F86 (plan 109i-29c)
    bridge->load_turn(); // [U6 orig] plan 114a-4: 0x13305(0)
    if(bridge->generation() != generation) return true;
    if(original && game->get_save_manager() && game->get_save_manager()->u6_load_is_startup())
      bridge->music_select(); // [U6 orig] 0x1190E: 09A8 comes after 0x13305(0)
   }

 if(!u6_quiet)
   scroll->display_string("\nGame Loaded\n\n");

 scroll->init((char *)player->get_name());

 if(!u6_quiet)
   scroll->display_prompt();

 if(game->get_game_type()==NUVIE_GAME_U6)
   {
   U6ObjListBridge::get()->code_loaded(); // plan 113s S3c-3a: 0x149D7 has returned
   return game->get_script()->call_selftest_after_load();
   }
 return true;
}

SaveHeader *SaveGame::load_info(NuvieIOFileRead *loadfile)
{
 uint32 rmask, gmask, bmask;
 unsigned char save_desc[MAX_SAVE_DESC_LENGTH+1];
 unsigned char player_name[14];

 #if SDL_BYTEORDER == SDL_BIG_ENDIAN
    rmask = 0x00ff0000;
    gmask = 0x0000ff00;
    bmask = 0x000000ff;
 #else
    rmask = 0x000000ff;
    gmask = 0x0000ff00;
    bmask = 0x00ff0000;
 #endif

 clean_up();

 loadfile->seek(15); //skip version, textual id string and game tag

 header.num_saves = loadfile->read2();

 loadfile->readToBuf(save_desc, MAX_SAVE_DESC_LENGTH);
 save_desc[MAX_SAVE_DESC_LENGTH] = '\0';
 header.save_description.assign((const char *)save_desc);

 loadfile->readToBuf(player_name, 14);
 header.player_name.assign((const char *)player_name);

 header.player_gender = loadfile->read1();

 header.level = loadfile->read1();
 header.str = loadfile->read1();
 header.dex = loadfile->read1();
 header.intelligence = loadfile->read1();
 header.exp = loadfile->read2();

 //should we load the thumbnail here!?

 header.thumbnail_data = new unsigned char[MAPWINDOW_THUMBNAIL_SIZE * MAPWINDOW_THUMBNAIL_SIZE * 3];

 loadfile->readToBuf(header.thumbnail_data, MAPWINDOW_THUMBNAIL_SIZE * MAPWINDOW_THUMBNAIL_SIZE * 3); //seek past thumbnail data.

 header.thumbnail = SDL_CreateRGBSurfaceFrom(header.thumbnail_data, MAPWINDOW_THUMBNAIL_SIZE, MAPWINDOW_THUMBNAIL_SIZE, 24, MAPWINDOW_THUMBNAIL_SIZE * 3, rmask, gmask, bmask, 0);

 return &header;
}

bool SaveGame::check_version(NuvieIOFileRead *loadfile)
{
 uint16 version;
 
 loadfile->seekStart();
 
 version = loadfile->read2();
 // [U6 orig] plan 109 schedule S6f (plan 96 §3 user decision 3): a nuvie save from before the original schedule machine
 // (3, 4) is refused - the start then falls back to the original savegame / a new game (SaveManager); the self-tests'
 // fixtures (U6_SELFTEST) still load them
 if(version != NUVIE_SAVE_VERSION && !((version == NUVIE_SAVE_VERSION_OLD || version == NUVIE_SAVE_VERSION_V4) && getenv("U6_SELFTEST")))
  {
   DEBUG(0,LEVEL_ERROR,"Incompatible savegame version. Savegame version '%d', current system version '%d'\n", version, NUVIE_SAVE_VERSION);
   return false;
  }

 return true;
}

bool SaveGame::load(const char *filename)
{
 uint8 i;
 uint32 objlist_size;
 uint32 bytes_read;
 NuvieIOFileRead *loadfile;
 unsigned char *data;
 int game_type;
 //char game_tag[3];
 ObjManager *obj_manager = Game::get_game()->get_obj_manager();

 config->value("config/GameType",game_type);

 loadfile = new NuvieIOFileRead();

 if(loadfile->open(filename) == false)
  {
   delete loadfile;
   return false;
  }

 ConsoleAddInfo("Loading Game: %s", filename);
 DEBUG(0,LEVEL_NOTIFICATION,"Loading Game: %s\n", filename);

 if(!check_version(loadfile))
  {
   DEBUG(0,LEVEL_NOTIFICATION,"version incorrect\n");
   delete loadfile;
   return false;
  }
 U6ObjListBridge::get()->reset(); // a nuvie save: no original list history (plan 28 2a-3a); after the check (codex: a
                                  // refused load kept the running game's shadow)

 loadfile->seekStart();
 uint16 version = loadfile->read2();
 load_info(loadfile); //load header info (no game state yet)
 const bool flagged = version == NUVIE_SAVE_VERSION || version == NUVIE_SAVE_VERSION_V4;   // 4 and 5: the image flag
 struct OldSave { ActorManager *a; OldSave(bool v) : a(Game::get_game()->get_actor_manager()) { a->u6_old_save = v; } ~OldSave() { a->u6_old_save = false; } } old_save(version != NUVIE_SAVE_VERSION);
 uint8 image_flag = flagged ? loadfile->read1() : 0;
 if(image_flag == 1)
   return load_images(loadfile);

 init(obj_manager); // needs to come after checking for failure

 load_info(loadfile); //load header info (init cleared the description)
 if(flagged)
   loadfile->read1(); // the image flag (0)

 // load actor inventories
 obj_manager->load_super_chunk((NuvieIO *)loadfile, 0, 0);

 // load eggs
 obj_manager->load_super_chunk((NuvieIO *)loadfile, 0, 0);

 // load surface objects
 for(i=0;i<64;i++)
   {
    ConsoleAddInfo("Loading super chunk %d of 64", i+1);
    obj_manager->load_super_chunk((NuvieIO *)loadfile, 0, i);
   }

 // load dungeon objects
 for(i=0;i<5;i++)
   {
    obj_manager->load_super_chunk((NuvieIO *)loadfile, i+1, 0);
   }

 objlist_size = loadfile->get_size() - loadfile->position();

 data = loadfile->readBuf(objlist_size, &bytes_read);

 objlist.open(data, objlist_size, NUVIE_BUF_COPY);

 free(data);
 loadfile->close();
 delete loadfile;

 return load_objlist();
}

/* [U6 orig] plan 104: a save written with the shadow list active holds the original's objblk files (64 surface blocks,
 * 5 dungeon levels: a record count and 8-byte records each) and the objlist: loaded like an original savegame
 * (load_original), so that the shadow list is built again in the original's order. Checked before anything changes. */
bool SaveGame::load_images(NuvieIOFileRead *loadfile)
{
 uint32 size = loadfile->get_size() - loadfile->position(), bytes_read;
 unsigned char *data = loadfile->readBuf(size, &bytes_read);
 loadfile->close();
 delete loadfile;
 if(data == NULL || bytes_read != size)
   { free(data); return false; }
 uint32 pos = 0, start[0x45], len[0x45];
 for(int blk = 0; blk < 0x45; blk++)
   {
    if(pos + 2 > size) { free(data); return false; }
    uint32 n = data[pos] | (data[pos + 1] << 8);
    if(pos + 2 + 8 * n > size) { free(data); return false; }
    start[blk] = pos; len[blk] = 2 + 8 * n;
    pos += len[blk];
   }
 if(size - pos < 0x1C73) // the objlist's 25 blocks (0x14EDF)
   { free(data); return false; }
 ObjManager *obj_manager = Game::get_game()->get_obj_manager();
 init(obj_manager);
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bridge->begin_original_load();
 bool ok = true;
 for(int blk = 0; blk < 0x45 && ok; blk++)
   {
    NuvieIOBuffer buf;
    buf.open(data + start[blk], len[blk], NUVIE_BUF_COPY);
    bridge->set_block(blk);
    // the same calls as load_original (surface chunk blk, dungeon level index blk - 0x40)
    ok = blk < 0x40 ? obj_manager->load_super_chunk(&buf, 0, blk) : obj_manager->load_super_chunk(&buf, blk - 0x40, 0);
   }
 bridge->set_block(-1);
 if(ok)
   {
    objlist.open(data + pos, size - pos, NUVIE_BUF_COPY);
    ok = load_objlist();
   }
 free(data);
 return ok;
}

/* plan 109 S7e S3: the objlist part of the slot's previous .sav (an original image, marker 1: after the 0x45 block
 * images) - the original's OBJLIST is still the previous save's when its save stops in the re-read */
static bool u6_slot_objlist(const char *filename, std::vector<unsigned char> &out, bool any = false)   // any: without images too
{
 NuvieIOFileRead old;
 if(!old.open(filename)) return false;
 uint32 size = old.get_size();
 std::vector<unsigned char> d(size);
 if(size == 0) { old.close(); return false; }
 old.readToBuf(&d[0], size);
 old.close();
 size_t pos = 2 + 11 + 2 + 2 + MAX_SAVE_DESC_LENGTH + 14 + 1 + 4 + 2 + MAPWINDOW_THUMBNAIL_SIZE * MAPWINDOW_THUMBNAIL_SIZE * 3;
 if(pos >= size || (d[pos] != 1 && !any)) return false;
 const int blocks = d[pos] == 1 ? 0x45 : 0x47;   // without images: the inventories and the eggs come first
 pos++;
 for(int blk = 0; blk < blocks; blk++)
   {
    if(pos + 2 > size) return false;
    size_t n = d[pos] | (d[pos + 1] << 8);
    pos += 2 + 8 * n;
    if(pos > size) return false;
   }
 out.assign(d.begin() + pos, d.end());
 return !out.empty();
}

/* [U6 orig] plan 112w: the portrait byte ds:2CCB (OBJLIST 0x1C72: 0 = no character) of a nuvie save, -1 when load()
 * refuses the file (no save, another version) */
int SaveGame::u6_slot_portrait(const char *filename)
{
 NuvieIOFileRead f;
 if(!f.open(filename)) return -1;
 uint16 version = f.get_size() >= 2 ? f.read2() : 0;
 f.close();
 if(version != NUVIE_SAVE_VERSION && !(version == NUVIE_SAVE_VERSION_V4 && getenv("U6_SELFTEST"))) return -1;
 std::vector<unsigned char> o;
 if(!u6_slot_objlist(filename, o, true) || o.size() < 0x1C73) return -1;
 return o[0x1C72];
}

/* the first save of a new character, or of a game started on the install program's savegame (plan 112w): from now on the
 * saves are what a start loads. Called once the file is written - a save that fails leaves the start as it was */
void SaveGame::start_flags_clear()
{
 bool newgame, fresh;
 std::string key = config_get_game_key(config) + "/new_savegame";
 config->value("config/newgame", newgame, false);
 config->value(key, fresh, false);
 if(newgame) config->set("config/newgame", false);
 if(fresh) config->set(key, false);
 if(newgame || fresh) config->write();
}

bool SaveGame::save(const char *filename, std::string *save_description)
{
 uint8 i;
 NuvieIOFileWrite *savefile;
 int game_type;
 char game_tag[3];
 unsigned char player_name[14];
 unsigned char save_desc[MAX_SAVE_DESC_LENGTH+1];
 ObjManager *obj_manager = Game::get_game()->get_obj_manager();
 Player *player = Game::get_game()->get_player();
 Actor *avatar = Game::get_game()->get_actor_manager()->get_actor(1); // get the avatar actor.

 config->value("config/GameType",game_type);
 player->u6_past_stop("a save");
 // [U6 orig] plan 114a: a table pointer of 0x14EDF's is altered - its 0x100 bytes are those of the moment after the re-read. A byte
 // nuvie does not know: nothing is written (the original saves on)
 U6ObjListBridge::SaveTabsKept tabs_kept(U6ObjListBridge::get()); // (this save's only: none before, none after)
 if(game_type == NUVIE_GAME_U6 && U6ObjListBridge::get()->active() && Actor::u6_tab_alt)
   {
    U6ObjListBridge *tb = U6ObjListBridge::get();
    const int probe = tb->save_probe_run();
    if(tb->active() && (!tb->save_tab_why.empty() || (!tb->save_tab_ok && probe != 2 && probe != 4)))   // (2, 4: the original hangs before OBJLIST)
      {
       if(getenv("U6_OBJLIST_TRACE"))
         fprintf(stderr, "U6OBJLIST save refused: %s\n", tb->save_tab_why.empty() ? "altered table pointers, the re-read is not determined" : tb->save_tab_why.c_str());
       return false;
      }
    tabs_kept.keep();                                    // (the thumbnail draws a frame, the original does not)
   }
 // [U6 orig] plan 109 §410 (user decision 2026-11-22): a free-L save whose re-read takes "record -1" and finishes -
 // 0x14EDF writes the worktype bytes through the far pointer whose segment that record's word overwrote. In the reference
 // environment (dosbox-x, load segment 0x0824) those are program bytes: with them the save is the original's
 bool f4e_fin = false;
 unsigned char f4e_wt[0x100];
 if(game_type == NUVIE_GAME_U6 && U6ObjListBridge::get()->free_link_live())
   {
    U6ObjListBridge *eb = U6ObjListBridge::get();
    eb->save_probe_run();
    if(eb->f4e_ready)
      {
       std::string why;
       f4e_fin = eb->f4e_worktype_bytes(f4e_wt, why);
       if(getenv("U6_OBJLIST_TRACE"))
         fprintf(stderr, "U6OBJLIST save through the overwritten worktype pointer (F4e): %04X:0008 - %s\n", eb->f4e_w & 0xFFFF,
                 f4e_fin ? "the bytes of the reference environment" : why.c_str());
      }
   }
 if(!f4e_fin && game_type == NUVIE_GAME_U6 && U6ObjListBridge::get()->f4a_active)
   {
    // plan 109 F4a-1b: the write-out (1BD48 from nxt[0x100]) leaves the cut records out - a save the original finishes
    // is not translated yet. [U6 orig] plan 109 §390: one that ends in the original's hang is - the order is F3's
    // (0x14EDF: the aboard roster's 0x1B26F, 0x1C88A's write-out and rename, its re-read, only then OBJLIST): a writer
    // hang leaves .tmp files only, a re-read hang the new OBJBLK files with the previous OBJLIST. The trial decides; a
    // reader that met an outside parent (other memory read) is not a hang
    U6ObjListBridge *fb = U6ObjListBridge::get();
    const int probe = fb->save_probe_run();
    // (plan 109 §403: not when the trial met unmodelled memory first - the free chain's end)
    const bool ends_hung = !fb->save_probe_undef && (probe == 2 || (probe == 4 && !fb->save_probe_oob && !fb->save_s3_images().empty()));
    if(getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST save with records cut out (free L F4a): trial %d outside parent %d undefined %d site %s - %s\n", probe, (int)fb->save_probe_oob, (int)fb->save_probe_undef,
              fb->save_probe_site ? fb->save_probe_site : "?", ends_hung ? "the original's hang follows" : probe == 0 && fb->save_files_fixed() ? "the original finishes it" : "refused");
    if(!ends_hung && !(probe == 0 && fb->save_files_fixed()))   // plan 112h: 1BD48 leaves the cut things out of the files for good
      {
       if(getenv("U6_OBJLIST_TRACE"))
         fprintf(stderr, "U6OBJLIST save refused: records cut out of the main list (free L F4a)\n");
       return false;
      }
    if(probe == 2) fb->u6_hang("save");                 // plan 112n: 0x1BB34, before any rename
   }
 bool fl_plain = false;
 if(!f4e_fin && game_type == NUVIE_GAME_U6 && U6ObjListBridge::get()->free_link_live())
   {
    // [U6 orig] plan 109 free L F3: 1C88A writes the window out, renames every .tmp to OBJBLK and only then re-reads
    // (1C88A:8-41); the re-read past the junction stops the game (0x1C098's merge / 0x1BFE7 on its cycle / 0x1BE84) before
    // 14EDF writes OBJLIST - the slot gets the trial's block images with its previous objlist, then the hang (as S7e S3)
    const int probe = U6ObjListBridge::get()->save_probe_run();
    // [U6 orig] plan 112g / 112h: L deleted since (0x1AE6A) or a thing's record again, the re-read finishes - the files are whole
    fl_plain = probe == 0 && U6ObjListBridge::get()->save_files_fixed();
    if(probe == 2)
      U6ObjListBridge::get()->u6_hang("save");
    if(probe == 4 && !U6ObjListBridge::get()->save_s3_images().empty())
     {
      std::vector<unsigned char> prev;
      if(!u6_slot_objlist(filename, prev) && objlist.get_size() > 0)
        prev.assign(objlist.get_raw_data(), objlist.get_raw_data() + objlist.get_size());   // the objlist last loaded / saved
      if(!prev.empty())
        {
         s3_prev_objlist.swap(prev);
         s3_mixed = true;
        }
     }
   }
 if(!f4e_fin && game_type == NUVIE_GAME_U6 && !s3_mixed && !fl_plain && U6ObjListBridge::get()->free_link_live())
   {
    // [U6 orig] plan 109 free L: a re-read the original finishes (or one not determined) is not translated yet -
    // nothing is written (nuvie's own format would lose L as record 0's type-0 item)
    DEBUG(0, LEVEL_WARNING, "SaveGame: not saved - the free chain runs through record 0's inventory (plan 109 free L)\n");
    if(getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST save refused: the free chain runs through record 0's inventory (free L)\n");
    return false;
   }
 if(!f4e_fin && game_type == NUVIE_GAME_U6 && U6ObjListBridge::get()->fn_save_blocked())
   {
    // [U6 orig] plan 109i-42 §276: the original writes on - its 0x1BA62 search either hangs (nothing of this save on disk:
    // the earlier blocks' .tmp files only; OBJBLK and OBJLIST unchanged) or finds an ordinal (stage 3, still refused)
    const int probe = U6ObjListBridge::get()->save_probe_run();
    if(probe == 2)
      U6ObjListBridge::get()->u6_hang("save");
    // [U6 orig] plan 109 S7e S3 (user decision 2026-11-17): the re-read's parent cycle - 0x1BE84 never returns after
    // 1C88A put the new OBJBLK files in place while OBJLIST is still the previous save's (14EDF writes it after): the
    // slot gets those block images with its previous objlist, then the game stops as the original
    if(probe == 4 && !U6ObjListBridge::get()->save_s3_images().empty())
     {
      std::vector<unsigned char> prev;
      if(!u6_slot_objlist(filename, prev) && objlist.get_size() > 0)
        prev.assign(objlist.get_raw_data(), objlist.get_raw_data() + objlist.get_size());   // the objlist last loaded / saved
      if(!prev.empty())
        {
         s3_prev_objlist.swap(prev);
         s3_mixed = true;
        }
     }
    // [U6 orig] plan 109 S7e 3c: an ordinal found and the re-read fully determined - the original finishes the save
    if(probe != 0 && !s3_mixed)
     {
      // [U6 orig] plan 109i-42 §259: hidden records (S7e) - see U6ObjListBridge::fn_save_blocked; nothing is written
      // (plan 109 S7e 3c: 4 = the re-read's parent cycle - the original hangs after writing OBJBLK; the mixed .sav is next)
      DEBUG(0, LEVEL_WARNING, "SaveGame: not saved - records hidden from their parent's walk (S7e; the original's 0x1BA62 search, stage 2)\n");
      if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST save refused: records hidden from their parent's walk (S7e stage 2%s)\n", probe == 4 ? "; re-read parent cycle" : "");
      return false;
     }
    if(getenv("U6_OBJLIST_TRACE") && probe == 0)
      fprintf(stderr, "U6OBJLIST save: S7e ordinal save, the re-read determined (stage 3c)\n");
   }
 // plan 109 schedule S6f: a refused older nuvie save in the target slot is kept aside, not overwritten (codex)
 {
   NuvieIOFileRead old;
   if(old.open(filename))
   {
     uint16 v = old.get_size() >= 2 ? old.read2() : 0;
     old.close();
     if(v == NUVIE_SAVE_VERSION_OLD || v == NUVIE_SAVE_VERSION_V4)
     {
       std::string keep = std::string(filename) + (v == NUVIE_SAVE_VERSION_V4 ? ".v4" : ".v3");
       if(rename(filename, keep.c_str()) != 0) { DEBUG(0,LEVEL_ERROR,"cannot keep the older save %s\n", filename); return false; }
     }
   }
 }
 savefile = new NuvieIOFileWrite();

 if(savefile->open(filename) == false)
   {
    delete savefile;
    return false;
   }

 savefile->write2(NUVIE_SAVE_VERSION);
 savefile->writeBuf((const unsigned char *)"Nuvie Save", 11);


 switch(game_type)
   {
    case NUVIE_GAME_U6 : strcpy(game_tag, "U6");
                         break;

    case NUVIE_GAME_MD : strcpy(game_tag, "MD");
                         break;

    case NUVIE_GAME_SE : strcpy(game_tag, "SE");
                         break;
   }

 savefile->writeBuf((const unsigned char *)game_tag, 2);

 header.num_saves++;
 savefile->write2(header.num_saves);

 memset(save_desc, 0, MAX_SAVE_DESC_LENGTH);
 strncpy((char *)save_desc, save_description->c_str(), MAX_SAVE_DESC_LENGTH);
 save_desc[MAX_SAVE_DESC_LENGTH] = '\0';
 savefile->writeBuf(save_desc, MAX_SAVE_DESC_LENGTH);
 
 memset(player_name, 0, 14);
 strcpy((char *)player_name, (const char *)player->get_name());
 savefile->writeBuf((const unsigned char *)player_name, 14);

 savefile->write1(player->get_gender());

 { U6ObjListBridge::SaveTabs tabs(U6ObjListBridge::get()); savefile->write1(avatar->get_level()); } // (plan 114a: as OBJLIST's)
 savefile->write1(avatar->get_strength());
 savefile->write1(avatar->get_dexterity());
 savefile->write1(avatar->get_intelligence());
 savefile->write2(avatar->get_exp());

 save_thumbnail(savefile);

 // [U6 orig] plan 104: with the shadow list active the save is the original's (0x14EDF): the list written out and
 // read again on the model, the objblk images and the objlist with the model's actor records; then the update 0x1838C
 if(s3_mixed)
   {
    // plan 109 S7e S3: the mixed save - the new block images, the slot's previous objlist; then the original's hang
    s3_mixed = false;
    savefile->write1(1);
    const std::vector<std::vector<uint8> > &s3 = U6ObjListBridge::get()->save_s3_images();
    for(size_t blk = 0; blk < s3.size(); blk++)
      savefile->writeBuf(&s3[blk][0], s3[blk].size());
    savefile->writeBuf(&s3_prev_objlist[0], s3_prev_objlist.size());
    savefile->close();
    delete savefile;
    start_flags_clear();
    if(getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST save: S7e mixed save written (new blocks, the previous objlist %u bytes); %s %s\n", (unsigned)s3_prev_objlist.size(),
              strcmp(U6ObjListBridge::get()->save_probe_site, "0x1BE84") ? "the re-read stops at" : "the re-read's parent cycle at", U6ObjListBridge::get()->save_probe_site);
    U6ObjListBridge::get()->u6_hang("save", U6ObjListBridge::get()->save_probe_site);   // plan 109 F4-2 (codex): the stopping routine
    return false;
   }
 if(f4e_fin)
   {
    // plan 109 §410: the trial's block images; OBJLIST as 0x14EDF writes it after that re-read - the actor records
    // 0x000-0x8FF from the trial's model (the re-read overwrote live ones), the worktype bytes 0x11F1-0x12F0 from the
    // overwritten pointer; the rest as any save. Then the re-read on the live model, as after any save (plan 112s)
    U6ObjListBridge *eb = U6ObjListBridge::get();
    const int w_first = eb->f4e_w & 0xFFFF;
    eb->save_probe_run();                                // (the images of this moment)
    // (plan 109 §428 / codex: the bytes come from this second trial - the same pointer, then computed again)
    if(eb->f4e_ready && (eb->f4e_w & 0xFFFF) == w_first)
      { std::string why2; if(!eb->f4e_worktype_bytes(f4e_wt, why2)) eb->f4e_ready = false; }
    if(!eb->f4e_ready || eb->f4e_area.size() != 0x900 || (eb->f4e_w & 0xFFFF) != w_first)
      {
       savefile->close(); delete savefile;
       if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST save refused: the F4e trial changed between its two runs\n");
       return false;
      }
    savefile->write1(1);
    for(size_t blk = 0; blk < eb->f4e_images.size(); blk++)
      savefile->writeBuf(&eb->f4e_images[blk][0], eb->f4e_images[blk].size());
    { U6ObjListBridge::SaveTabs tabs(eb); save_objlist(); } // plan 114a
    if(objlist.get_size() >= 0x1C73)
      {
       unsigned char *raw = objlist.get_raw_data();
       unsigned char wt_real[0x100];                    // plan 109 §433: the real worktype table (nuvie's, before the overlay)
       memcpy(wt_real, raw + 0x11F1, 0x100);
       eb->f4e_heap_ok = false;
       memcpy(raw, &eb->f4e_area[0], 0x900);
       memcpy(raw + 0x11F1, f4e_wt, 0x100);
       Party *party = Game::get_game()->get_party();
       if(player->u6_aboard())
         raw[0x1BFB] = party->get_party_size() & 0xFF;
       else
         { sint8 k = player->u6_selected_slot(); raw[0x1BFB] = k >= 0 ? k : 0; }
       for(int i = 0; i < 4; i++)
         raw[0x1C6D + i] = eb->moon[i];
       if(eb->f4e_wt_late)
         {
          // plan 109 §428: the pointer reaches data-segment variables 0x14EDF copies into OBJLIST - their bytes from this
          // OBJLIST (after the fixups above; the worktype block 0x11F1 is not one of them)
          eb->f4e_ds_from_objlist(raw, objlist.get_size());
          eb->f4e_heap_from_objlist(raw, objlist.get_size(), wt_real);   // plan 109 §433
          std::string why3;
          if(!eb->f4e_worktype_bytes(f4e_wt, why3) || eb->f4e_wt_late)
            {
             savefile->close(); delete savefile;
             if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST save refused: the F4e bytes from OBJLIST were not filled (%s)\n", why3.c_str());
             return false;
            }
          memcpy(raw + 0x11F1, f4e_wt, 0x100);
         }
      }
    const bool cut = U6ObjListBridge::get()->save_cut(objlist.get_raw_data(), objlist.get_size()); // plan 114a-3
    savefile->writeBuf(objlist.get_raw_data(), objlist.get_size());
    savefile->close();
    delete savefile;
    if(cut)
      U6ObjListBridge::get()->save_dies();
    start_flags_clear();
    if(getenv("U6_OBJLIST_TRACE"))
      fprintf(stderr, "U6OBJLIST save: F4e save written (the trial's blocks, its actor records, the worktype bytes at %04X:0008)\n", eb->f4e_w & 0xFFFF);
    { std::vector<std::vector<uint8> > im2; std::vector<uint8> ar2; eb->save_prepare(im2, ar2); }   // (the live model's write-out and re-read)
    obj_manager->u6_save_window_reset();
    MapCoord fl = player->get_actor()->get_location();
    Game::get_game()->get_map_window()->u6_effect_centre(fl.x, fl.y); // [U6 orig] 0x151D8 (as below)
    if(eb->active()) obj_manager->u6_update(fl.x, fl.y, (uint16)eb->model().level, false);
    eb->fn_project("save");
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
      Game::get_game()->get_view_manager()->u6_set_033a(); // [U6 orig] plan 109 §513 2b-4a: the save 0x14EDF ends 033A++ (0x15207)
    return true;
   }
 std::vector<std::vector<uint8> > images;
 std::vector<uint8> actor_area;
 bool image = game_type == NUVIE_GAME_U6 && U6ObjListBridge::get()->save_prepare(images, actor_area);
 savefile->write1(image ? 1 : 0);
 if(image)
   {
    for(size_t blk = 0; blk < images.size(); blk++)
      savefile->writeBuf(&images[blk][0], images[blk].size());
    { U6ObjListBridge::SaveTabs tabs(U6ObjListBridge::get()); save_objlist(); } // plan 114a
    if(objlist.get_size() >= 0x900)
      memcpy(objlist.get_raw_data(), &actor_area[0], 0x900);   // objlist 0x000-0x8FF: the actor records (0x14F5B-)
    if(objlist.get_size() >= 0x1C73)
      {
       // [U6 orig] plan 107b: ds:2C54 (objlist 0x1BFB) - aboard the party count (ds:8E50) with roster[count] = 0 (the
       // vehicle's slot, 0x2722E), else the selected member. Plan 109i-42 §215: 0x14EDF writes the 16 roster bytes as
       // they are - roster[count] is 0 only when record 0 carries the vehicle (boarding wrote it); in the selector
       // alias it is the selected member (nuvie's player actor, roster[2C54])
       unsigned char *raw = objlist.get_raw_data();
       Party *party = Game::get_game()->get_party();
       int n = party->get_party_size();
       if(player->u6_aboard())
         {
          raw[0x1BFB] = n & 0xFF;
          // plan 109 S15a: roster[count] is Party's raw byte (Party::save wrote all 16): boarding's 0, the alias's T
         }
       else
         {
          sint8 k = player->u6_selected_slot();                 // plan 109 §379: 2C54 as a slot number
          raw[0x1BFB] = k >= 0 ? k : 0;
         }
       // [U6 orig] plan 109i-42-2b-3: the moon state ds:2CC6..2CC9 is part of the saved block 2C4A..2CCB
       for(int i = 0; i < 4; i++)
         raw[0x1C6D + i] = U6ObjListBridge::get()->moon[i];
      }
    const bool cut = U6ObjListBridge::get()->save_cut(objlist.get_raw_data(), objlist.get_size()); // plan 114a-3
    savefile->writeBuf(objlist.get_raw_data(), objlist.get_size());
    savefile->close();
    delete savefile;
    if(cut)
      U6ObjListBridge::get()->save_dies();
    start_flags_clear();
    obj_manager->u6_save_window_reset();
    MapCoord l = player->get_actor()->get_location();
    Game::get_game()->get_map_window()->u6_effect_centre(l.x, l.y); // [U6 orig] 0x151D8 -> 0x1838C on the centre (plan 109i-41a-2)
    // [U6 orig] 151D8 reads global 2C5A, including word FFFF (the actor's layer holds only its low four bits).
    if(U6ObjListBridge::get()->active())
      obj_manager->u6_update(l.x, l.y, (uint16)U6ObjListBridge::get()->model().level, false);
    else
      obj_manager->update(l.x, l.y, l.z);
    // [U6 orig] plan 109 S7e 3b: the save's re-read gave the children with an odd ordinal their parent word - parked
    // objects follow the model's walk again (as after a load)
    U6ObjListBridge::get()->fn_project("save");
    Game::get_game()->get_view_manager()->u6_set_033a(); // [U6 orig] plan 109 §513 2b-4a: 0x15207
    return true;
   }

 obj_manager->save_inventories(savefile);

 obj_manager->save_eggs(savefile);

 // save surface objects
 for(i=0;i<64;i++)
   obj_manager->save_super_chunk(savefile, 0, i);

 // save dungeon objects
 for(i=0;i<5;i++)
   obj_manager->save_super_chunk(savefile, i+1, 0);

 save_objlist();
 // plan 131 U11: a vehicle the party was raised from keeps its worktype 2, which in this format would mean "aboard" (Party::load)
 if(game_type == NUVIE_GAME_U6 && objlist.get_size() > 0x11F1 && objlist.get_raw_data()[0x11F1] == ACTOR_WT_PLAYER
    && !Game::get_game()->get_party()->is_in_vehicle())
   objlist.get_raw_data()[0x11F1] = 0;

 savefile->writeBuf(objlist.get_raw_data(), objlist.get_size());

 savefile->close();

 delete savefile;
 start_flags_clear();

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   Game::get_game()->get_view_manager()->u6_set_033a(); // [U6 orig] plan 109 §513 2b-4a: 0x15207
 return true;
}

bool SaveGame::save_objlist()
{
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   U6ObjListBridge::get()->code_run(U6RefCode::H_SAVE | U6RefCode::H_WINDOW); // plan 112t: 0x14EDF, 0x1C88A > 0x1C636
 Game *game;
 GameClock *clock;
 ActorManager *actor_manager;
 Player *player;
 Party *party;
 MsgScroll *scroll;
 Weather *weather;
 
 game = Game::get_game();

 clock = game->get_clock();
 actor_manager = game->get_actor_manager();

 player = game->get_player();
 party = game->get_party();
 scroll = game->get_scroll();
 weather = game->get_weather();

 clock->save(&objlist);
 actor_manager->save(&objlist);

 player->save(&objlist);
 party->save(&objlist);
 
 weather->save(&objlist);
 game->get_command_bar()->save(&objlist);
 
 game->get_script()->call_save_game(&objlist);
 {
   uint8 l;
   if(game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->view_light_byte(l))
   {
     objlist.seek(0x1BFC);                 // [U6 orig] ds:2C55 in the OBJLIST tail block (plan 109i-29c)
     objlist.write1(l);
   }
   if(game->get_game_type() == NUVIE_GAME_U6)
   {
     // [U6 orig] plan 109i-41a: 0x151BF writes ds:2C4A..2CCB - the centre ds:2C56/2C58 lands at 0x1BFD / 0x1BFF
     U6ObjListBridge::get()->write_save_centre(&objlist); // full word 2C5A, distinct from an actor's packed level
     U6ObjListBridge::get()->sched_save(&objlist);        // plan 109 schedule S1: 14EDF writes 9491 / 8C42 / 2CAA..
   }
 }

 if(!u6_quiet)
 {
   scroll->display_string("\nGame Saved\n\n");
   scroll->display_prompt();
 }

 return true;
}

bool SaveGame::save_thumbnail(NuvieIOFileWrite *savefile)
{
 unsigned char *thumbnail;

 MapWindow *map_window = Game::get_game()->get_map_window();

 thumbnail = map_window->make_thumbnail();

 if(thumbnail == NULL) // (no map drawn yet, e.g. a save made while loading: plan 104 self-test) - an empty picture
   {
    std::vector<unsigned char> blank(MAPWINDOW_THUMBNAIL_SIZE * MAPWINDOW_THUMBNAIL_SIZE * 3, 0);
    savefile->writeBuf(&blank[0], blank.size());
    return true;
   }
 savefile->writeBuf(thumbnail, MAPWINDOW_THUMBNAIL_SIZE * MAPWINDOW_THUMBNAIL_SIZE * 3);
 map_window->free_thumbnail();

 return true;
}

void SaveGame::clean_up()
{
 //clean up old header if required
 if(header.thumbnail)
   {
    SDL_FreeSurface(header.thumbnail);
    delete[] header.thumbnail_data;

    header.thumbnail = NULL;
    header.thumbnail_data = NULL;
   }

 return;
}

void SaveGame::update_objlist_for_new_game()
{
  nuvie_game_t type = Game::get_game()->get_game_type();
  if(type == NUVIE_GAME_SE)
  {
    update_objlist_for_new_game_se();
  }
  else if(type == NUVIE_GAME_MD)
  {
    update_objlist_for_new_game_md();
  }
  else
  {
    update_objlist_for_new_game_u6();
  }

}

void SaveGame::update_objlist_for_new_game_u6()
{
	std::string name = "";

	config->value("config/newgamedata/name", name, "Avatar");
	objlist.seek(0xf00);
	int len = name.length();
	if(len > 13)
		len = 13;

	objlist.writeBuf((unsigned char *)name.c_str(), len+1);

	objlist.seek(0x1c71); //gender

	int gender;
	config->value("config/newgamedata/gender", gender, 0);

	objlist.write1(gender==1 ? 0 : 1);

	int portrait;
	config->value("config/newgamedata/portrait", portrait, 0);

	objlist.write1((uint8)(gender*6 + portrait)+1);

	int stat;
	config->value("config/newgamedata/str", stat, 0xf);
	objlist.seek(0x901);
	objlist.write1(stat);

	config->value("config/newgamedata/dex", stat, 0xf);
	objlist.seek(0xa01);
	objlist.write1(stat);

	config->value("config/newgamedata/int", stat, 0xf);
	objlist.seek(0xb01);
	objlist.write1(stat);

	// [U6 orig] 0x140FA-0x1413B: the experience word's two bytes, hp and level; the creation has 0x172, 0x5A and 3
	// (0x16620-0x1662C), a transferred character its own (intro.lua). Without the keys as before. Plan 112v.
	int value;
	config->value("config/newgamedata/exp", value, 0x172);
	objlist.seek(0xc02);
	objlist.write2((uint16)value); //experience

	config->value("config/newgamedata/hp", value, -1);
	if(value >= 0)
	{
		objlist.seek(0xe01);
		objlist.write1((uint8)value);
	}

	objlist.seek(0x13f2);
	objlist.write1(stat*2); //magic

	config->value("config/newgamedata/level", value, 3);
	objlist.seek(0xff2);
	objlist.write1((uint8)value); //level

	// [U6 orig] 0x140D3-0x140D9: karma [692], 75 plus 3 for each pour of bottle 7 (intro.lua). Without the key the
	// start objlist's 75 stays. Plan 81.
	int karma;
	config->value("config/newgamedata/karma", karma, -1);
	if(karma >= 0)
	{
		objlist.seek(OBJLIST_OFFSET_U6_KARMA);
		objlist.write1((uint8)karma);
	}
}

void SaveGame::update_objlist_for_new_game_se()
{
  std::string name = "";

  config->value("config/newgamedata/name", name, "Avatar");
  objlist.seek(0xf00);
  int len = name.length();
  if(len > 13)
    len = 13;

  objlist.writeBuf((unsigned char *)name.c_str(), len+1);

  int str,dex,intelligence;
  config->value("config/newgamedata/str", str, 0xf);
  objlist.seek(0x901);
  objlist.write1(str);

  config->value("config/newgamedata/dex", dex, 0xf);
  objlist.seek(0xa01);
  objlist.write1(dex);

  config->value("config/newgamedata/int", intelligence, 0xf);
  objlist.seek(0xb01);
  objlist.write1(intelligence);

  objlist.seek(0xe01);
  objlist.write1(str*2+intelligence); //hp

  objlist.seek(0x14f2);
  objlist.write1(dex); //movement points
}

void SaveGame::update_objlist_for_new_game_md()
{
  std::string name = "";

  int gender;
  config->value("config/newgamedata/gender", gender, 0);

  config->value("config/newgamedata/name", name, "Avatar");
  objlist.seek(0xf00);
  int len = name.length();
  if(len > 13)
    len = 13;

  objlist.writeBuf((unsigned char *)name.c_str(), len+1);

  int str,dex,intelligence;
  config->value("config/newgamedata/str", str, 0xf);
  objlist.seek(0x901);
  objlist.write1(str);

  config->value("config/newgamedata/dex", dex, 0xf);
  objlist.seek(0xa01);
  objlist.write1(dex);

  config->value("config/newgamedata/int", intelligence, 0xf);
  objlist.seek(0xb01);
  objlist.write1(intelligence);

  objlist.seek(0xc02);
  objlist.write2(600); //experience

  objlist.seek(0xe01);
  objlist.write1(str*2+(4*24)); //hp = strength * 2 + level * 24

  objlist.seek(0xff2);
  objlist.write1(4); //level

  //FIXME movement points where are they?
  objlist.seek(0x14f2);
  objlist.write1(dex); //movement points

  objlist.seek(0x15f2);
  objlist.write1(20); //movement points

  objlist.seek(OBJLIST_OFFSET_MD_GENDER);
  objlist.write1(gender);

  //read in avatar's obj_n + frame_n data
  objlist.seek(0x403);
  uint8 b2 = objlist.read1();
  uint16 obj_n = gender == 0 ? 343 : 344;
  uint8 frame_n = (b2 & 0xfc) >> 2;

  //write out adjusted avatar gender obj_n + frame_n
  objlist.seek(0x402);
  objlist.write1(obj_n & 0xff);
  b2 = obj_n >> 8;
  b2 += frame_n << 2;
  objlist.write1(b2);

  //also write to the old obj_n + frame_n data.
  objlist.seek(0x16f3);
  objlist.write1(obj_n & 0xff);
  b2 = obj_n >> 8;
  b2 += frame_n << 2;
  objlist.write1(b2);
}
