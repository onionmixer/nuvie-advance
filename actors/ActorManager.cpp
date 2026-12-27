/*
 *  ActorManager.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Thu Mar 20 2003.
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
#include <cassert>
#include <sstream>
#include <cstdlib>
#include <algorithm>
#include "nuvieDefs.h"
#include "U6misc.h"
#include "Configuration.h"
#include "NuvieFileList.h"
#include "Objlist.h"

#include "Actor.h"
#include "U6Actor.h"
#include "SEActor.h"
#include "MDActor.h"
#include "U6WorkTypes.h"
#include "TileManager.h"
#include "U6LList.h"
#include "ActorManager.h"
#include "Event.h"
#include "NuvieIOFile.h"
#include "GameClock.h"
#include "Game.h"
#include "U6ObjListBridge.h"
#include "Party.h"
#include "Portrait.h"
#include "Script.h"
#include "U6objects.h"
#include "MapWindow.h"
#include "ViewManager.h"
#include "SaveManager.h"

#define ACTOR_TEMP_INIT 255
#define SCHEDULE_SIZE 5

void config_get_path(Configuration *config, std::string filename, std::string &path);

ActorManager::ActorManager(Configuration *cfg, Map *m, TileManager *tm, ObjManager *om, GameClock *c)
{
 uint16 i;

 config = cfg;
 map = m;
 tile_manager = tm;
 u6_alloc_ungated = false;
 obj_manager = om;
 clock = c;

 for(i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
   actors[i] = NULL;
 temp_actor_offset = 224;
 u6_pending_serpent_qty = -1;
 init();
}

ActorManager::~ActorManager()
{
 clean();
}

void ActorManager::init()
{
 ++u6_native_generation;
 u6_pending_serpent_qty = -1; // borrowed constructor state never carries into a newly loaded native world
 player_actor = 1;

 last_obj_blk_x = cur_x = 0;
 last_obj_blk_y = cur_y = 0;
 last_obj_blk_z = cur_z = OBJ_TEMP_INIT;
 cmp_actor_loc = 0;

 update = true;
 wait_for_player = true;
 combat_movement = false;
 should_clean_temp_actors = true;
 u6_old_save = false;

 return;
}

void ActorManager::clean()
{
 uint16 i;

 //delete all actors
 for(i = 0;i < ACTORMANAGER_MAX_ACTORS;i++)
  {
   if(actors[i])
     {
      delete actors[i];
      actors[i] = NULL;
     }
  }

 init();

 return;
}

bool ActorManager::load(NuvieIO *objlist)
{
 uint16 i;
 uint8 b1, b2, b3;
 int game_type;

 clean();

 config->value("config/GameType",game_type);

 // [U6 orig] file 0x100 -> ds:6828 (0x44078), 3B x 256: x=b1|(b2&3)<<8, y=b2>>2|(b3&0xF)<<6, z=b3>>4. Same packing as objiter_pos_key ds:06F8.
 objlist->seek(0x100); // Start of Actor position info
 // [U6 orig] temporary actors are records 0xE0..0xFF (free chain from 0xE0, 0x1CFDD); nuvie used 203 for U6.
 // Saves made by that nuvie may hold temporary actors in 203..223: those are marked temporary below.
 temp_actor_offset = 224;

 for(i=0; i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    switch(game_type)
     {
      case NUVIE_GAME_U6 : actors[i] = new U6Actor(map,obj_manager,clock); break;
      case NUVIE_GAME_MD : actors[i] = new MDActor(map,obj_manager,clock); break;
      case NUVIE_GAME_SE : actors[i] = new SEActor(map,obj_manager,clock); break;
     }

    b1 = objlist->read1();
    b2 = objlist->read1();
    b3 = objlist->read1();

    actors[i]->x = b1;
    actors[i]->x += (b2 & 0x3) << 8;

    actors[i]->y = (b2 & 0xfc) >> 2;
    actors[i]->y += (b3 & 0xf) << 6;

    actors[i]->z = (b3 & 0xf0) >> 4;
    actors[i]->id_n = (uint8)i;

    actors[i]->temp_actor = is_temp_actor(actors[i]->id_n);
   }

// objlist.seek(0x15f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    b1 = objlist->read1();
    b2 = objlist->read1();
    actors[i]->obj_n = b1;
    actors[i]->obj_n += (b2 & 0x3) << 8;

    actors[i]->frame_n = (b2 & 0xfc) >> 2;
    actors[i]->direction = actors[i]->frame_n / 4;
    if(actors[i]->obj_n == 0 && game_type != NUVIE_GAME_U6) // U6 free records retain their original XYZ payload.
    {
    	actors[i]->x = 0;
    	actors[i]->y = 0;
    	actors[i]->z = 0;
    }
   }

 if(game_type == NUVIE_GAME_U6)
 {
   for(i = 203; i < 224; i++) // temporary actors of saves made with the old numbering (the original never uses 203..223)
     if(actors[i]->obj_n != 0)
       actors[i]->temp_actor = true;
   // [U6 orig] 0x1D03D: the free chain 0xE0 -> 0xFF in order, occupied records taken out
   u6_temp_free.clear();
   for(i = 0xE0; i < ACTORMANAGER_MAX_ACTORS; i++)
     if(actors[i]->obj_n == 0)
       u6_temp_free.push_back((uint8)i);
 }

 // Object flags.

 // [U6 orig] file 0x000 -> ds:A0AB (0x478FB) obj_flags; original skips objects with (flags & 0x18) in map_objects_next_at (in container/inventory).
 objlist->seek(0x000);

 for(i=0; i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->obj_flags = objlist->read1();
   }

 if(game_type == NUVIE_GAME_U6 && u6_old_save)
   for(i = 203; i < ACTORMANAGER_MAX_ACTORS; i++) // old nuvie created temporary actors with record flags 0 (original: 0x21)
     if(actors[i]->obj_n != 0 && actors[i]->temp_actor)
       actors[i]->obj_flags |= 0x20;
 
 // Actor status flags.
 
 // [U6 orig] file 0x800 -> ds:9FAB (0x477FB) status_flags
 objlist->seek(0x800);
 
 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->status_flags = objlist->read1();
    actors[i]->alignment = ((actors[i]->status_flags & ACTOR_STATUS_ALIGNMENT_MASK) >> 5) + 1;
   }

 //old obj_n & frame_n values
 
 // [U6 orig] U6: file 0x15F1 -> heap buffer via far ptr ds:8C30 (0x46480), 2B x 256: base obj_n(10)|old frame(6)
 objlist->seek(game_type == NUVIE_GAME_U6 ? 0x15f1 : 0x16f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    b1 = objlist->read1();
    b2 = objlist->read1();
    if(game_type == NUVIE_GAME_U6)
      actors[i]->u6_saved_word = b1 | (b2 << 8); // before the base fallback and U6Actor::init's normalisation
    actors[i]->base_obj_n = b1;
    actors[i]->base_obj_n += (b2 & 0x3) << 8;

    actors[i]->old_frame_n = (b2 & 0xfc) >> 2;

    if(actors[i]->obj_n == 0)
     {
      //actors[i]->obj_n = actors[i]->base_obj_n;
      //actors[i]->frame_n = actors[i]->old_frame_n;
      actors[i]->hide();
     }

    if(actors[i]->base_obj_n == 0)
     {
      actors[i]->base_obj_n = actors[i]->obj_n;
      actors[i]->old_frame_n = actors[i]->frame_n;
     }
   }
 // Strength

 // [U6 orig] file 0x900 -> ds:8C4A (0x4649A) STR
 objlist->seek(0x900);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->strength = objlist->read1();
   }

 // Dexterity

 // [U6 orig] file 0xA00 -> ds:3316 (0x40B66) DEX
 objlist->seek(0xa00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->dex = objlist->read1();
   }

 // Intelligence

 // [U6 orig] file 0xB00 -> ds:3433 (0x40C83) INT
 objlist->seek(0xb00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->intelligence = objlist->read1();
   }

  // Experience

 // [U6 orig] file 0xC00 -> ds:9BF5 (0x47445) EXP, 2B x 256
 objlist->seek(0xc00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->exp = objlist->read2();
   }

 // Health

 // [U6 orig] file 0xE00 -> ds:66E4 (0x43F34) HP
 objlist->seek(0xe00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->hp = objlist->read1();
   }

 // Experience Level

 // [U6 orig] file 0xFF1 -> heap via far ptr ds:8E4C (0x4669C) level
 objlist->seek(0xff1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->level = objlist->read1();
   }


 // Combat mode

 // [U6 orig] U6: file 0x12F1 -> heap via far ptr ds:9E35 (0x47685) combat mode
 objlist->seek(0x12f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
     switch(game_type)
     {
      case NUVIE_GAME_U6 : actors[i]->combat_mode = objlist->read1(); break;

      case NUVIE_GAME_MD : // FIXME not sure what this is supposed to be
      case NUVIE_GAME_SE : actors[i]->magic = objlist->read1(); break;
     }
   }

 // Magic Points

 // [U6 orig] U6: file 0x13F1 -> ds:9AF5 (0x47345) MP
 objlist->seek(0x13f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
      switch(game_type)
      {
      case NUVIE_GAME_U6 : actors[i]->magic = objlist->read1(); break;

      case NUVIE_GAME_MD :
      case NUVIE_GAME_SE : actors[i]->combat_mode = objlist->read1(); break;
      }
   }

 if(game_type == NUVIE_GAME_U6)
 {
   objlist->seek(OBJLIST_OFFSET_U6_TALK_FLAGS); // Start of Talk flags
 }
 else
 {
   objlist->seek(OBJLIST_OFFSET_MD_TALK_FLAGS); //MD talk flags location. FIXME: check SE
 }

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->talk_flags = objlist->read1();
   }

 if(game_type == NUVIE_GAME_U6)
   {
    // [U6 orig] u6_load_savegame reads objlist 0x18F1 (1B x 256) into the combat-target/path-slot buffer (ds:342F).
    objlist->seek(OBJLIST_OFFSET_U6_COMBAT_TARGET);
    for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
      actors[i]->combat_target = objlist->read1();
   }
 else
   {
    for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
      actors[i]->combat_target = (uint8)i;
   }

 objlist->seek(game_type == NUVIE_GAME_MD ? OBJLIST_OFFSET_MD_MOVEMENT_FLAGS : OBJLIST_OFFSET_U6_MOVEMENT_FLAGS);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++) //movement flags.
   {
    actors[i]->movement_flags = objlist->read1();
   }

 loadActorSchedules();

 const sint16 serpent_qty = u6_pending_serpent_qty;
 if(game_type == NUVIE_GAME_U6)
   u6_pending_serpent_qty = -3; // [U6 orig] plan 112j: the load makes no segments
 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->inventory_parse_readied_objects();

    actors[i]->init(); //let the actor object do some init
   }
 u6_pending_serpent_qty = serpent_qty;

 // Moves

 objlist->seek(game_type == NUVIE_GAME_MD ? OBJLIST_OFFSET_MD_MOVEMENT_POINTS : OBJLIST_OFFSET_U6_MOVEMENT_POINTS);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->moves = objlist->read1();
   }

 // Current Worktype

 // [U6 orig] file 0x11F1 -> heap via far ptr ds:3544 (0x40D94) current worktype. NOTE original also loads file 0x10F1 (schedule-entry index, far ptr ds:9491) and 0x600 (qty/quality word, ds:4EE4), which nuvie does not read here.
 objlist->seek(0x11f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    uint8 wt = objlist->read1();
    if(game_type == NUVIE_GAME_U6)
      static_cast<U6Actor *>(actors[i])->u6_load_worktype(wt);
    else
      actors[i]->set_worktype(wt, true);
   }

 //cleanup party actor if not currently set as the player.

 uint8 loaded_actor = 0; bool loaded_aboard = false;
 bool original_selection = game_type == NUVIE_GAME_U6 &&
   U6ObjListBridge::get()->original_load_actor(objlist, loaded_actor, loaded_aboard);
 // [U6 orig] plan 109 §462: record 0 with a skiff / raft word while the party is not aboard (the raise aboard, §458) is
 // left on the map by the original's load - kept (not cleared)
 const uint16 v0 = actors[ACTOR_VEHICLE_ID_N]->get_obj_n();
 // plan 109 §499 (codex): any word the raise left on the map (a free-L chain's creature word too) - not the start save's
 // record 0 at 0,0,0, not the left vehicle's gold 0x58 on level 0xE (0x274B5), not a word-0 record
 Actor *g0 = actors[ACTOR_VEHICLE_ID_N];
 const bool ghost_vehicle = original_selection && !loaded_aboard && v0 != 0 && v0 != OBJ_U6_GOLD && g0->get_z() <= 5
                            && !(g0->get_x() == 0 && g0->get_y() == 0 && g0->get_z() == 0); // (§470: a ship too)
 if(!ghost_vehicle && (original_selection ? !loaded_aboard : actors[ACTOR_VEHICLE_ID_N]->get_worktype() != ACTOR_WT_PLAYER))
 {
	 Actor *a = actors[ACTOR_VEHICLE_ID_N];
	 a->set_obj_n(0);
	 a->x=0;
	 a->y=0;
	 a->z=0;
	 //a->status_flags = ACTOR_STATUS_DEAD;
	 //a->hide();
 }

 // [U6 orig] plan 104: a dead actor's record waits on level 0xF (0x1AFFA moves it there; the original saves it so);
 // nuvie keeps such an actor hidden at 0,0,0 (plan 100, U6Actor::u6_dies)
 if(game_type == NUVIE_GAME_U6)
   for(i = 1; i < ACTORMANAGER_MAX_ACTORS; i++)
     if(actors[i]->z == 0xF && !actors[i]->is_alive())
       {
        actors[i]->x = 0; actors[i]->y = 0; actors[i]->z = 0;
        actors[i]->hide();
       }

 updateSchedules();
 loadCustomTiles(game_type);

 return true;
}

bool ActorManager::save(NuvieIO *objlist)
{
 uint16 i;
 uint8 b;
 int game_type;

 config->value("config/GameType",game_type);

 objlist->seek(0x100); // Start of Actor position info

 for(i=0; i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->x & 0xff);

    b = actors[i]->x >> 8;
    b += actors[i]->y << 2;
    objlist->write1(b);

    b = actors[i]->y >> 6;
    b += actors[i]->z << 4;
    objlist->write1(b);
   }

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->obj_n & 0xff);
    b = actors[i]->obj_n >> 8;
    b += actors[i]->frame_n << 2;
    objlist->write1(b);
   }

 //old obj_n & frame_n values

 objlist->seek(game_type == NUVIE_GAME_U6 ? 0x15f1 : 0x16f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    if(game_type == NUVIE_GAME_U6)
     {
      objlist->write1(actors[i]->u6_saved_word & 0xff);
      objlist->write1(actors[i]->u6_saved_word >> 8);
     }
    else
     {
      objlist->write1(actors[i]->base_obj_n & 0xff);
      b = actors[i]->base_obj_n >> 8;
      b += actors[i]->old_frame_n << 2;
      objlist->write1(b);
     }
   }

 // Strength

 // [U6 orig] file 0x900 -> ds:8C4A (0x4649A) STR
 objlist->seek(0x900);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->strength);
   }

 // Dexterity

 // [U6 orig] file 0xA00 -> ds:3316 (0x40B66) DEX
 objlist->seek(0xa00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->dex);
   }

 // Intelligence

 // [U6 orig] file 0xB00 -> ds:3433 (0x40C83) INT
 objlist->seek(0xb00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->intelligence);
   }

  // Experience

 // [U6 orig] file 0xC00 -> ds:9BF5 (0x47445) EXP, 2B x 256
 objlist->seek(0xc00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write2(actors[i]->exp);
   }

 // Health

 // [U6 orig] file 0xE00 -> ds:66E4 (0x43F34) HP
 objlist->seek(0xe00);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->hp);
   }

 // Experience Level

 // [U6 orig] file 0xFF1 -> heap via far ptr ds:8E4C (0x4669C) level
 objlist->seek(0xff1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->get_level()); // (14EDF writes 0x100 bytes at the pointer: plan 112s)
   }


 // Combat mode

 // [U6 orig] U6: file 0x12F1 -> heap via far ptr ds:9E35 (0x47685) combat mode
 objlist->seek(0x12f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
     switch(game_type)
     {
      case NUVIE_GAME_U6 : objlist->write1(actors[i]->get_combat_mode()); break;

      case NUVIE_GAME_MD : // FIXME not sure what this is supposed to be
      case NUVIE_GAME_SE : objlist->write1(actors[i]->magic); break;
     }
   }

 // Magic Points

 // [U6 orig] U6: file 0x13F1 -> ds:9AF5 (0x47345) MP
 objlist->seek(0x13f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
     switch(game_type)
     {
      case NUVIE_GAME_U6 : objlist->write1(actors[i]->magic); break;

      case NUVIE_GAME_MD :
      case NUVIE_GAME_SE : objlist->write1(actors[i]->combat_mode); break;
     }
   }

 // Moves

 objlist->seek(0x14f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->moves);
   }

 objlist->seek(0); // Start of Obj flags

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->obj_flags);
   }

 objlist->seek(0x800); // Start of Status flags
 
 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
	actors[i]->status_flags &= 0x9f;
    actors[i]->status_flags |= (actors[i]->alignment-1)<<5;
    objlist->write1(actors[i]->status_flags);
   }

 if(game_type == NUVIE_GAME_U6)
 {
   objlist->seek(0x17f1); // Start of Talk flags
 }
 else
 {
   objlist->seek(0x18f1); //MD talk flags location. FIXME: check SE
 }

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->talk_flags);
   }

 if(game_type == NUVIE_GAME_U6)
   {
    objlist->seek(OBJLIST_OFFSET_U6_COMBAT_TARGET); // [U6 orig] u6_save_savegame writes the same 256 bytes back
    for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
      objlist->write1(actors[i]->get_combat_target());
   }

 objlist->seek(0x19f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++) //movement flags.
   {
	objlist->write1(actors[i]->movement_flags);
   }
/*
 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    actors[i]->inventory_parse_readied_objects();

    actors[i]->init(); //let the actor object do some init
   }
*/
 // Current Worktype

 // [U6 orig] file 0x11F1 -> heap via far ptr ds:3544 (0x40D94) current worktype. NOTE original also loads file 0x10F1 (schedule-entry index, far ptr ds:9491) and 0x600 (qty/quality word, ds:4EE4), which nuvie does not read here.
 objlist->seek(0x11f1);

 for(i=0;i < ACTORMANAGER_MAX_ACTORS; i++)
   {
    objlist->write1(actors[i]->get_worktype());
   }

 return true;
}

ActorList *ActorManager::get_actor_list()
{
    ActorList *_actors = new ActorList(ACTORMANAGER_MAX_ACTORS);
    for(uint16 i=0;i<ACTORMANAGER_MAX_ACTORS;i++)
        (*_actors)[i] = actors[i];
    return _actors;
}

Actor *ActorManager::get_actor(uint8 actor_num)
{
 return actors[actor_num];
}

Actor *ActorManager::get_actor(uint16 x, uint16 y, uint16 z, bool inc_surrounding_objs, Actor *excluded_actor)
{
 if(z > 0xFF) return NULL; // no packed actor layer can equal this world word (§98)
 uint16 i;

 // [U6 orig] plan 112d: Armageddon's deleted records keep their position but are off the map chain (nothing finds them)
 const bool skip_deleted = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && (Game::get_game()->is_armageddon() || U6ObjListBridge::get()->ghosts());
 for(i=0;i<ACTORMANAGER_MAX_ACTORS;i++)
  {
   if(actors[i]->x == x && actors[i]->y == y && actors[i]->z == z && actors[i] != excluded_actor
      && !(skip_deleted && (actors[i]->obj_n == 0 || U6ObjListBridge::get()->arma_ghost(i))) // (plan 112e: nor with their word back)
      && !U6ObjListBridge::get()->never_linked(i)) // [U6 orig] plan 112m: 0x1D03D linked no record whose word was 0
   {
     // [U6 orig] plan 129: 0x27463 - aboard, the members' records lie at 0,0 on level 0xF: nobody stands where they went aboard
     Party *party = i != 0 && Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? Game::get_game()->get_party() : NULL;
     if(party && party->is_in_vehicle() && !actors[i]->is_visible() && party->contains_actor(actors[i]))
       continue;
     return actors[i];
   }
  }

 if(inc_surrounding_objs)
 {
  Obj *obj = obj_manager->get_obj(x, y, z);
  if(obj && obj->is_actor_obj())
  {
	  if(obj->obj_n == OBJ_U6_SILVER_SERPENT && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
		  return actors[obj->qty];

	 return actors[obj->quality];
  }
  // [U6 orig] plan 112j: 0x19613 - a segment (>= 0x100) no serpent moves any more is still the head in its 4EE4 byte
  if(obj && obj->obj_n == OBJ_U6_SILVER_SERPENT && Game::get_game()->get_game_type() == NUVIE_GAME_U6
     && obj_manager->u6_resident(obj) // (plan 112k: not one in a written-out block)
     && actors[obj->qty & 0xFF]->obj_n == OBJ_U6_SILVER_SERPENT)
	 return actors[obj->qty & 0xFF];

  return get_multi_tile_actor(x, y, z);
 }

 return NULL;
}

Actor *ActorManager::get_multi_tile_actor(uint16 x, uint16 y, uint8 z)
{
	Actor *actor = get_actor(x+1,y+1,z,false); //search for 2x2 tile actor.
	if(actor)
	{
		Tile *tile = actor->get_tile();
		if(tile->dbl_width && tile->dbl_height)
			return actor;
	}

	actor = get_actor(x,y+1,z,false); //search for 1x2 tile actor.
	if(actor)
	{
		Tile *tile = actor->get_tile();
		if(tile->dbl_height)
			return actor;
	}

	actor = get_actor(x+1,y,z,false); //search for 1x2 tile actor.
	if(actor)
	{
		Tile *tile = actor->get_tile();
		if(tile->dbl_width)
			return actor;
	}


	return NULL;
}

Actor *ActorManager::get_avatar()
{
	return get_actor(ACTOR_AVATAR_ID_N);
}

Actor *ActorManager::get_player()
{
 return actors[player_actor]; //FIX here for dead party leader etc.
}

void ActorManager::set_player(Actor *a)
{
 player_actor = a->id_n;
}

/* Returns an actor's "look-string," a general description of their occupation
 * or appearance. (the tile description)
 */
const char *ActorManager::look_actor(Actor *a, bool show_prefix)
{
    uint16 tile_num = obj_manager->get_obj_tile_num(a->base_obj_n);
    if(tile_num == 0)
      {
       uint8 actor_num = a->id_n;
       if(actor_num == 191) // U6: Statue of Exodus
         return tile_manager->lookAtTile(obj_manager->get_obj_tile_num(399), 0, show_prefix);
       else if(actor_num == 189) // Statue of Mondain
         return tile_manager->lookAtTile(obj_manager->get_obj_tile_num(397), 0, show_prefix);
       else if(actor_num == 190) // Statue of Minax
         return tile_manager->lookAtTile(obj_manager->get_obj_tile_num(398), 0, show_prefix);
       else if(a->id_n >= 192 && a->id_n <= 200) // shrines
         return tile_manager->lookAtTile(obj_manager->get_obj_tile_num(393), 0, show_prefix);

       return tile_manager->lookAtTile(obj_manager->get_obj_tile_num(a->obj_n), 0, show_prefix);
      }
    return tile_manager->lookAtTile(tile_num,0,show_prefix);
}

// Update area, and spawn or remove actors.
void ActorManager::updateActors(uint16 x, uint16 y, uint16 z)
{
// uint8 cur_hour;
// uint16 i;

// if(!update)
//  return;
//DEBUG(0,LEVEL_DEBUGGING,"updateActors()\n");

 cur_x = x; cur_y = y; cur_z = z;

 uint16 cur_blk_x = x >> 3; // x / 8;
 uint16 cur_blk_y = y >> 3; // y / 8;

 update_temp_actors(x,y,z); // Remove out of range temp actors

 last_obj_blk_x = cur_blk_x; // moved from update_temp_actors() (SB-X)
 last_obj_blk_y = cur_blk_y;
 last_obj_blk_z = z;

 return;
}

// After player/party moves, continue moving actors.
void ActorManager::startActors()
{
//DEBUG(0,LEVEL_DEBUGGING,"startActors()\n");

    wait_for_player = false;
    //ERIC Game::get_game()->pause_user();
}

/* plan 109 S6f-3: after the original list model stopped while the original schedule machine was live */
void ActorManager::u6_schedule_refresh_pos()
{
    uint8 h = clock->get_hour();
    for(int i=0;i<ACTORMANAGER_MAX_ACTORS;i++)
        if(actors[i]) actors[i]->u6_schedule_refresh_pos(h);
}

void ActorManager::u6_schedule_takeover()
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    if(!b->sched_fallback || b->sched_live_now())
        return;
    b->sched_fallback = false; // before any callback (reentry)
    uint8 h = clock->get_hour();
    Actor *player_actor = Game::get_game()->get_player()->get_actor();
    bool cheat = Game::get_game()->get_event()->using_control_cheat();
    for(int i=0;i<ACTORMANAGER_MAX_ACTORS;i++)
    {
        Actor *a = actors[i];
        if(a && a->obj_n == 0 && Game::get_game()->is_armageddon())
            continue; // plan 112d: a deleted record (0x2AED5 skips word 0)
        if(!a || a->is_in_party() || !a->is_alive() || is_temp_actor(a) || (i >= 188 && i <= 200) || (cheat && a == player_actor))
            continue;
        a->u6_schedule_takeover(h);
    }
}

void ActorManager::updateSchedules(bool teleport)
{
    uint8 cur_hour = clock->get_hour();
    u6_schedule_takeover(); // plan 109 S6f-3 (also the rest's hourly advance_time)

    for(int i=0;i<ACTORMANAGER_MAX_ACTORS;i++)
    	if(!actors[i]->is_in_party()) // don't do scheduled activities while partying
    	{
    		// [U6 orig] plan 109 schedule S6a / S6f-2: with the original machine live (0x2AED5 at GameClock::inc_hour)
    		// nuvie's own schedule step is not run, nor its torch policy (handle_lightsource): the original has no NPC torch
    		// lighting by hour / level / eclipse (0x13305 burns lit torches of party members only; Use 0x32661 and the
    		// light spells 0x21E8F change torches)
    		if(!(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->sched_live_now()))
    			actors[i]->updateSchedule(cur_hour, teleport);
    	}
}

void ActorManager::twitchActors()
{
 uint16 i;

 // while Actors are part of the world, their twitching is considered animation
 if(Game::get_game()->anims_paused())
  return;
 if(Game::get_game()->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->effects_owns_idle()) return;

 // [U6 orig] 0x12023: the active bridge owns both tile and actor animation at the persistent idle counter.
 // Use the shared ds:2C56/2C58 centre, including Wizard Eye's viewport centre (109i-7).
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
 {
  Actor *p=Game::get_game()->get_player()->get_actor();
  if(p)
  {
   uint16 cx,cy;
   Game::get_game()->get_map_window()->u6_effect_centre(cx,cy);
   if(U6ObjListBridge::get()->idle_step(cx,cy)) return;
  }
 }

 for(i=0;i<ACTORMANAGER_MAX_ACTORS;i++)
  actors[i]->twitch();

}

// Update actors. StopActors() if no one can move.
void ActorManager::moveActors()
{
    if(!update || wait_for_player)
    {
        return;// nothing to do
    }

   Game::get_game()->pause_user();
   bool updated=Game::get_game()->get_script()->call_actor_update_all();
   if(Game::get_game()->get_game_type()==NUVIE_GAME_U6 && !updated)
   {
       Game::get_game()->unpause_user();
       wait_for_player = true;
       U6ObjListBridge::get()->effects_note_refused();
       return;
   }
   Game::get_game()->get_map_window()->updateAmbience();
   Game::get_game()->get_view_manager()->update();
   //updateTime();
   Game::get_game()->unpause_user();
   wait_for_player = true;

   return;
}

bool ActorManager::loadActorSchedules()
{
 std::string filename;
 NuvieIOFileRead schedule;
 uint16 i;
 uint16 total_schedules;
 uint16 num_schedules[ACTORMANAGER_MAX_ACTORS]; // an array to hold the number of schedule entries for each Actor.
 uint32 bytes_read;
 unsigned char *sched_data;
 uint16 *sched_offsets;
 unsigned char *s_ptr;

 config_get_path(config,"schedule",filename);
 if(schedule.open(filename) == false)
   return false;

 sched_offsets = (uint16 *)malloc(ACTORMANAGER_MAX_ACTORS*sizeof(uint16));

 for (i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
  sched_offsets[i] = schedule.read2();

 total_schedules = schedule.read2();

 for (i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
 {
    //if (sched_offsets[i] == 0)
    //    num_schedules[i] = 0;
    //else
    if (sched_offsets[i] > (total_schedules-1))
        num_schedules[i] = 0;
    else
    // sched_offsets[i] is valid
    {
        if (i == ACTORMANAGER_MAX_ACTORS - 1)
            num_schedules[i] = total_schedules - sched_offsets[i];
        else if (sched_offsets[i+1] > (total_schedules-1))
            num_schedules[i] = total_schedules - sched_offsets[i];
        else
            // sched_offsets[i+1] is valid
            num_schedules[i] = sched_offsets[i+1] - sched_offsets[i];
    }
 }

 sched_data = schedule.readBuf(total_schedules * SCHEDULE_SIZE, &bytes_read);

 if(!sched_data || bytes_read != (uint32)(total_schedules * SCHEDULE_SIZE))
   {
	if(sched_data)
		free(sched_data);
	 free(sched_offsets);
    DEBUG(0,LEVEL_ERROR,"Failed to read schedules!\n");
    return false;
   }

 for(i=0;i<ACTORMANAGER_MAX_ACTORS;i++)
  {
   s_ptr = sched_data + (sched_offsets[i] * SCHEDULE_SIZE);
   actors[i]->loadSchedule(s_ptr,num_schedules[i]);
  }

 free(sched_data);
 free(sched_offsets);

 return true;
}

void ActorManager::clear_actor(Actor *actor)
{
 if(is_temp_actor(actor))
   clean_temp_actor(actor);
 else
   actor->clear();

 return;
}

bool ActorManager::resurrect_actor(Obj *actor_obj, MapCoord new_position)
{
 Actor *actor;
 
 if(!is_temp_actor(actor_obj->quality))
  {
   actor = get_actor(actor_obj->quality);
   actor->resurrect(new_position, actor_obj);
  }

 return true;
}

bool ActorManager::is_temp_actor(Actor *actor)
{
 if(actor)
  return is_temp_actor(actor->id_n);

 return false;
}

bool ActorManager::u6_reused_fixed(uint8 id_n)
{
 if(Game::get_game()->get_game_type() != NUVIE_GAME_U6 || !actors[id_n])
   return false;
 // plan 114a: an altered record with A0AB 0x20 on the main list - 0x1AE6A asks for that bit, not for the number
 if(id_n < 0xE0 && U6ObjListBridge::get()->active() && (actors[id_n]->obj_flags & 0x38) == 0x20)
   return true;
 return Game::get_game()->is_armageddon() && actors[id_n]->temp_actor;
}

bool ActorManager::is_temp_actor(uint8 id_n)
{
 if(id_n >= temp_actor_offset)
  return true;
 // [U6 orig] plan 112d: after Armageddon 0x1AA00 hands out the fixed records too (A0AB 0x20 as any new actor's)
 if(id_n < 0xE0 && u6_reused_fixed(id_n))
  return true;
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && id_n >= 203 && actors[id_n] && actors[id_n]->temp_actor) // old-numbering saves
  return true;

 return false;
}

bool ActorManager::create_temp_actor(uint16 obj_n, uint8 obj_status, uint16 x, uint16 y, uint8 z, uint8 alignment, uint8 worktype, Actor **new_actor, bool from_egg, bool *cancelled)
{
 if(new_actor) *new_actor = NULL;
 if(cancelled) *cancelled = false;
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 const bool u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6, was_active = bridge->active();
 U6ObjListBridge::CallOwner owner(bridge);
 auto current = [&]() { return !u6 || (owner.same() && (!was_active || bridge->active())); };
 auto cancel = [&]() { if(cancelled) *cancelled = true; return false; };
 struct Construction {
   U6ObjListBridge *bridge; U6ObjListBridge::CallOwner owner; unsigned long long token;
   Construction(U6ObjListBridge *b) : bridge(b), owner(b), token(0) {}
   ~Construction() { bridge->construct_abort(owner,token); }
 } construction(bridge);
 Actor *actor;
 bridge->omon_last = -1;
 if(u6 && was_active && !u6_alloc_ungated && bridge->actor_alloc_allowed() && bridge->free_head_object())
   { // plan 112r S3: the record is an object's - no actor is made (the caller goes on with bridge->omon_last)
    bridge->omon_make(obj_n, (obj_status & OBJ_STATUS_MUTANT) != 0, x, y, z);
    if(!current()) return cancel();
    return false;
   }
 actor = find_free_temp_actor();
   

 if(actor)
  {
   const uint8 id = actor->get_actor_num();
   unsigned long long lifetime = bridge->actor_lifetime(id);
   auto valid = [&]() {
     if(!current()) return false; // do not read the old Actor after a reader
     if(u6 && (get_actor(id) != actor || bridge->actor_lifetime(id) != lifetime))
       { if(bridge->active()) bridge->stop("temporary actor slot reused during construction"); return false; }
     return true;
   };
   // plan 112d: a fixed record Armageddon freed: what its number still holds in a block file not read stays (0x1BFE7 links it
   // to whoever has the number then)
   if(u6 && id < 0xE0 && Game::get_game()->is_armageddon())
   {
     U6LList *held = actor->get_inventory_list();
     for(U6Link *k = held ? held->start() : NULL; k; )
     {
       Obj *o = (Obj *)k->data;
       k = k->next;
       if(bridge->block_filed(o)) continue;
       actor->inventory_remove_obj(o, false);
       delete_obj(o);
     }
   }
   else
   actor->inventory_del_all_objs(!u6); //We need to do this because the original game doesn't unset inventory flag when temp actors die.
   // [U6 orig] the constructor 0x363E9 / 0x1AA00 rewrites the free record's flags / position / word and never runs an
   // unready handler or the 0x37940 fade on what the reused record still had - so no unready usecode here (plan 109i-42
   // §114-g: a readied storm cloak's AsyncEffect would pump the game while this loop holds the next inventory link)
   if(!valid()) return cancel();
     
   actor->base_obj_n = obj_n;
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
     actor->u6_saved_word = obj_n; // 0x1AAA1-0x1AAAE: full constructor input, before 0x363E9 sets the initial frame
   actor->obj_n = obj_n;
   actor->frame_n = 0;
   // [U6 orig] 0x363E9 (plan 102a): the winged gargoyle 0x16A and the cyclops 0x1A8 start with frame 19, two-tile
   // creatures (>= 0x1AA) with 6 (west; init puts the body east of the head with frame 14, or 2 for 0x8000 = mutant),
   // the rest with 0 (the dragon's and the hydra's parts as init_dragon / init_hydra). No facing call.
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
     actor->frame_n = (obj_n == 0x16A || obj_n == 0x1A8) ? 19 : (obj_n >= 0x1AA ? 6 : 0);

   actor->x = x;
   actor->y = y;
   actor->z = z;
   
   actor->temp_actor = true;

   // [U6 orig] 0x1AA00 writes the record flags 0x21 (0x20 = temporary: the cleanup 0x1AE6A tests it)
   actor->obj_flags = (Game::get_game()->get_game_type() == NUVIE_GAME_U6) ? 0x21 : 0;
   actor->status_flags = 0;
   if(Game::get_game()->get_game_type() != NUVIE_GAME_U6)
   {
     actor->talk_flags = 0;
     actor->movement_flags = 0;
     actor->set_combat_target(actor->id_n); // no combat target (self)
   } // U6 1AA00/363E9 keeps these three bytes of the reused actor slot.
   actor->alignment = ACTOR_ALIGNMENT_NEUTRAL;

   construction.token = bridge->construct_begin(actor, from_egg); // [U6 orig] 0x363E9
   if(!current()) return cancel();
   lifetime = bridge->actor_lifetime(id);
   actor->init(obj_status);
   if(!valid()) return cancel();

   bool initialized = Game::get_game()->get_script()->call_actor_init(actor, alignment, from_egg);
   if(!valid()) return cancel();
   if(u6 && !initialized)
     { if(bridge->active()) bridge->stop("actor_init failed during construction"); return cancel(); }

   // spawn double-tiled actors, like cows, facing west (SB-X); U6: the frame above already does (0x363E9)
   if(actor->get_tile_type() == ACTOR_DT && Game::get_game()->get_game_type() != NUVIE_GAME_U6)
    actor->set_direction(-1, 0);
   //if(worktype != 0)
    actor->set_worktype(worktype);
   actor->show();
   bridge->construct_end(actor,construction.token);
   if(!valid()) return cancel();

   { U6ObjListBridge::QuietNames quiet; DEBUG(0,LEVEL_INFORMATIONAL,"Adding Temp Actor #%d: %s (%x,%x,%x).\n", actor->id_n,tile_manager->lookAtTile(obj_manager->get_obj_tile_num(actor->obj_n)+actor->frame_n,0,false),actor->x,actor->y,actor->z); } // (plan 114a: no name of the original's)

   actor->handle_lightsource(clock->get_hour());
   if(!valid()) return cancel();
   if(new_actor)
    *new_actor = actor;
   return true;
  }
 else
  DEBUG(0,LEVEL_NOTIFICATION,"***All Temp Actor Slots Full***\n");

 if(new_actor)
  *new_actor = NULL;
 return false;
}

/* [U6 orig] plan 112e: 0x1AC65 on a record that is on the actor free chain already (its word came back after Armageddon):
 * no predecessor, so the word goes and the chain, the position, the worktype stay */
bool ActorManager::u6_ghost_cleared(Actor *a)
{
 if(std::find(u6_temp_free.begin(), u6_temp_free.end(), a->id_n) == u6_temp_free.end()) return false;
 U6ObjListBridge::get()->note_actor_lifetime(a->id_n);
 a->obj_n = 0; a->frame_n = 0;
 a->hide();
 return true;
}

/* [U6 orig] plan 112q: 0x1AC65 on a record that was a thing (freed: it is the free chain's head now), or 0x1AA00 about to use one that
 * is in use: no type, not drawn; everything else as it was */
void ActorManager::u6_record_gone(Actor *a, bool freed)
{
 U6ObjListBridge::get()->hook_actor_free();
 U6ObjListBridge::get()->note_actor_lifetime(a->id_n);
 if(freed) { u6_temp_free.remove(a->id_n); u6_temp_free.push_front(a->id_n); }
 a->obj_n = 0; a->frame_n = 0;
 a->hide();
}

int ActorManager::u6_next_free_actor() const
{
 const int head = U6ObjListBridge::get()->actor_head(); // plan 112q: past the junction the model's chain decides
 if(head >= 0) return head;
 for(std::list<uint8>::const_iterator i = u6_temp_free.begin(); i != u6_temp_free.end(); ++i)
   if(actors[*i]->obj_n == 0 || U6ObjListBridge::get()->arma_ghost(*i)) return *i;
 return -1;
}

bool ActorManager::u6_discard_dismount_horse(Actor *a)
{
 if(!a || (a->id_n < 0xE0 && U6ObjListBridge::get()->dismount_slot() != a->id_n) || a->obj_n != OBJ_U6_HORSE || a->get_surrounding_obj_list()
    || (a->get_inventory_list() && a->get_inventory_list()->start())) return false;
 for(int i=0; i<ACTOR_MAX_READIED_OBJECTS; ++i)
   if(a->inventory_get_readied_object(i)) return false;
 U6ObjListBridge::get()->hook_actor_free();
 U6ObjListBridge::get()->note_actor_lifetime(a->id_n);
 u6_temp_free.remove(a->id_n);
 u6_temp_free.push_front(a->id_n);
 a->obj_n = 0;
 a->frame_n = 0;
 a->hide(); // 0x1AC65 leaves WT/MPTS/status/HP/position/statistics/raw saved word intact
 return true;
}

// [U6 orig] 1AC65: unlike clear_actor, freeing a record does not reset its WT/HP/MPTS/status/XYZ/raw payload.
// The caller has verified the original free-chain transition and detached/deleted exactly the selected bodies.
// filed (plan 112d): what it still holds is in a block file the original has not read - it stays held by the number.
bool ActorManager::u6_release_look_actor(Actor *a, bool filed)
{
 if(!a || Game::get_game()->get_game_type() != NUVIE_GAME_U6 || a->get_surrounding_obj_list()
    || (!filed && a->get_inventory_list() && a->get_inventory_list()->start())
    || std::find(u6_temp_free.begin(), u6_temp_free.end(), a->id_n) != u6_temp_free.end()) return false;
 for(int i=0; i<ACTOR_MAX_READIED_OBJECTS; ++i)
   if(!filed && a->inventory_get_readied_object(i)) return false;
 U6ObjListBridge::get()->hook_actor_free();
 U6ObjListBridge::get()->note_actor_lifetime(a->id_n);
 u6_temp_free.push_front(a->id_n); // original deletion can free a fixed actor or record 0 too
 a->obj_n = 0; a->frame_n = 0;
 a->hide();
 return true;
}

inline Actor *ActorManager::find_free_temp_actor()
{
 uint16 i;

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
 {
   // [U6 orig] plan 109 §513 C2a-3a: 0x1AA00 (1AA00.c 21-24) constructs nothing while ds:E6E2 - the actor free count, which
   // the slot cache's E6E4[-1] writes can change - is 0 or the free head is -1; the model's count decides (the dismount's
   // horse is the model's already: u6_alloc_ungated)
   if(!u6_alloc_ungated && !U6ObjListBridge::get()->actor_alloc_allowed())
     return NULL;
   if(!u6_alloc_ungated && U6ObjListBridge::get()->free_head_object())
     { // plan 112f R3b: (no native number is used up either)
     U6ObjListBridge::get()->stop("the actor free chain's head is an object record (0x1AA00 would use it as an actor: not translated)");
     return NULL;
     }
   // [U6 orig] 0x1AA00 takes the head of the free chain (plan 112q: past the junction whatever record that is)
   const int slot = u6_alloc_ungated ? U6ObjListBridge::get()->dismount_slot() : -1; // plan 112r: the dismount's horse, in the model already
   const int head = u6_alloc_ungated ? slot : U6ObjListBridge::get()->actor_head();
   if(head >= 0)
   {
     if(slot >= 0 ? !U6ObjListBridge::get()->head_release(head) : !U6ObjListBridge::get()->actor_head_taken(head)) return NULL;
     u6_temp_free.remove((uint8)head);
     return actors[head];
   }
   while(!u6_temp_free.empty())
   {
     uint8 id = u6_temp_free.front();
     const bool ghost = U6ObjListBridge::get()->arma_ghost(id); // plan 112e: 0x1AA00 reads no word
     U6ObjListBridge::get()->ghost_taken(id); // plan 112f R3a: what it holds stays behind in the chain
     u6_temp_free.pop_front();
     if(actors[id]->obj_n == 0 || ghost)
       return actors[id];
   }
   return NULL;
 }

 for(i = temp_actor_offset;i<ACTORMANAGER_MAX_ACTORS;i++)
  {
   if(actors[i]->obj_n == 0)
     return actors[i];
  }

 return NULL;
}

/* [U6 orig] 0x1AC65 on a temporary actor: its children are spilled first - each in turn to the front of the
 * actor's square, keeping their flags except the location bits (0x1B26F) - then the record is freed. */
void ActorManager::u6_delete_temp_actor(Actor *a)
{
 U6ObjListBridge::get()->body_sync(a); // plan 112k
 U6ObjListBridge::get()->note_engine_delete_actor(a->get_actor_num());
 U6LList *inv = a->get_inventory_list();
 const bool arma = Game::get_game()->is_armageddon();
 for(U6Link *k = inv ? inv->start() : NULL; k; )
   {
    Obj *c = (Obj *)k->data;
    k = k->next;
    if(arma && U6ObjListBridge::get()->block_filed(c))
      continue;                                          // plan 112d: in a block file not read, 0x1AC65 does not see it
    if(!a->inventory_remove_obj(c, false))
      break;
    if(U6ObjListBridge::get()->void_level(a->get_actor_num()))
      { U6ObjListBridge::get()->void_spill(c); continue; } // plan 112f R2: spilled on level 0xF
    c->x = a->get_x(); c->y = a->get_y(); c->z = a->get_z();
    c->status &= OBJ_STATUS_MASK_SET;
    obj_manager->add_obj(c, OBJ_ADD_TOP);
   }
 if(U6ObjListBridge::get()->ghosts() && u6_ghost_cleared(a)) return; // plan 112e E4: on the free chain already
 clear_actor(a);
}

/* [U6 orig] 0x1AE6A phase 1: temporary actor records 0xE0..0xFF outside the box cx-20 <= x < cx+20,
 * cy-20 <= y < cy+20 (centre already masked by the caller) or on another level are deleted, in record order.
 * The original has no party test; nuvie keeps one as a guard (a temporary actor is never in the party there). */
void ActorManager::u6_cleanup(uint16 z, uint16 cx, uint16 cy)
{
 // (plan 112d: after Armageddon a reused fixed record is found by the chain walk 0x1AF1B, after 0xE0..0xFF)
 // - in the chain's order (y, then x)
 bool all = Game::get_game()->is_armageddon();
 for(uint16 k = 1; k < 0xE0 && !all; k++)
   all = actors[k]->obj_n != 0 && u6_reused_fixed(k); // plan 114a
 std::vector<uint16> order;
 for(uint16 k = all ? 0xE0 : 203; k < ACTORMANAGER_MAX_ACTORS; k++)
   order.push_back(k);
 if(all)
   {
    for(uint16 k = 0; k < 0xE0; k++)
      order.push_back(k);
    std::stable_sort(order.begin() + 0x20, order.end(), [this](uint16 p, uint16 q)
      { return actors[p]->y != actors[q]->y ? actors[p]->y < actors[q]->y : actors[p]->x < actors[q]->x; });
   }
 for(size_t k = 0; k < order.size(); k++)
   {
    const uint16 i = order[k];
    Actor *a = actors[i];
    if(U6ObjListBridge::get()->active() && U6ObjListBridge::get()->f4c_contained.count(i))
      { U6ObjListBridge::get()->a_cleanup(i, z, cy, cx); continue; } // plan 112q
    if(a->obj_n == 0 || !is_temp_actor(a) || !(a->obj_flags & 0x20) || a->is_in_party())
      continue;
    if(i < 0xE0 && U6ObjListBridge::get()->arma_ghost(i))
      continue; // plan 112e: not on the chain 0x1AF1B walks
    int ax = a->get_x(), ay = a->get_y();
    if(ax < cx - 0x14 || cx + 0x14 <= ax || ay < cy - 0x14 || cy + 0x14 <= ay || a->get_z() != z
       || U6ObjListBridge::get()->void_level(i)) // (plan 112f: at 0,0,0 in nuvie)
      u6_delete_temp_actor(a);
   }
}

//FIX? should this be in Player??
// NO!
void ActorManager::update_temp_actors(uint16 x, uint16 y, uint8 z)
{
 uint16 cur_blk_x, cur_blk_y;

 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   return; // [U6 orig] ObjManager::u6_update runs the original cleanup 0x1AE6A

 // We're changing levels so clean out all temp actors on the current level.
 if(last_obj_blk_z != z)
   {
    if(last_obj_blk_z != ACTOR_TEMP_INIT) //don't clean actors on startup.
    {
      clean_temp_actors_from_level(last_obj_blk_z);
      return;
    }
//    last_obj_blk_z = z;
   }

 cur_blk_x = x >> 3; // x / 8;
 cur_blk_y = y >> 3; // y / 8;

 if(cur_blk_x != last_obj_blk_x || cur_blk_y != last_obj_blk_y)
   {
//    last_obj_blk_x = cur_blk_x;
//    last_obj_blk_y = cur_blk_y;

    clean_temp_actors_from_area(x,y);
   }

 return;
}

void ActorManager::clean_temp_actors_from_level(uint8 level)
{
 uint16 i;

 for(i=temp_actor_offset;i<ACTORMANAGER_MAX_ACTORS;i++)
   {
    if((actors[i]->is_visible() || actors[i]->x != 0 || actors[i]->y != 0 || actors[i]->z != 0)
       && actors[i]->is_in_party() == false && actors[i]->z == level)
      clean_temp_actor(actors[i]);
   }

 return;
}

void ActorManager::clean_temp_actors_from_area(uint16 x, uint16 y)
{
 uint16 i;
 uint16 dist_x, dist_y;

 if(!should_clean_temp_actors)
   return;

 for(i=temp_actor_offset;i<ACTORMANAGER_MAX_ACTORS;i++)
   {
    if((actors[i]->is_visible() || actors[i]->x != 0 || actors[i]->y != 0 || actors[i]->z != 0)
       && actors[i]->is_in_party() == false)
      {
       dist_x = abs((sint16)actors[i]->x - x);
       dist_y = abs((sint16)actors[i]->y - y);

       if(dist_x > 19 || dist_y > 19)
         {
          clean_temp_actor(actors[i]);
         }
      }
   }

 return;
}

inline void ActorManager::clean_temp_actor(Actor *actor)
{
 U6ObjListBridge::get()->hook_actor_free();
 // [U6 orig] 0x1AC65: a freed actor record goes to the head of the free chain
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && (actor->id_n >= 0xE0 || u6_reused_fixed(actor->id_n)) && actor->obj_n != 0)
   {
    u6_temp_free.remove(actor->id_n);
    u6_temp_free.push_front(actor->id_n);
   }
 { U6ObjListBridge::QuietNames quiet; DEBUG(0,LEVEL_INFORMATIONAL,"Removing Temp Actor #%d: %s (%x,%x,%x).\n", actor->id_n,tile_manager->lookAtTile(obj_manager->get_obj_tile_num(actor->obj_n)+actor->frame_n,0,false),actor->x,actor->y,actor->z); } // (plan 114a: no name of the original's)
 actor->obj_n = 0;
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
   actor->frame_n = 0; // plan 129: the whole word goes - 0x2A4B6 counts a record by it, at the square it keeps
 // [U6 orig] plan 112f R1: 0x1AC65 clears the word only; after Armageddon a fixed number's worktype and square are read again:
 // 0x2AED5 / 0x2A3BA bring a record waiting for its schedule (0x81) back with its saved word, where it was deleted
 const bool keep = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && actor->id_n < 0xE0 && u6_reused_fixed(actor->id_n);
 const uint16 kx = actor->x, ky = actor->y;
 const uint8 kz = actor->z, kwt = actor->get_worktype();
 actor->clear();                                         // (its body objects go)
 if(keep)
   {
    actor->x = kx; actor->y = ky; actor->z = kz;
    actor->u6_set_worktype_byte(kwt);
   }

 return;
}

bool ActorManager::clone_actor(Actor *actor, Actor **new_actor, MapCoord new_location)
{
	if(actor == NULL)
		return false;
	U6ObjListBridge::get()->code_run(U6RefCode::H_SPLIT); // plan 113s S3: 0x2C14F

	if(create_temp_actor(actor->obj_n, NO_OBJ_STATUS, new_location.x, new_location.y, new_location.z, actor->alignment, actor->get_worktype(), new_actor) == false)
		return false;

	(*new_actor)->strength = actor->strength;
	(*new_actor)->dex = actor->dex;
	(*new_actor)->intelligence = actor->intelligence;

	(*new_actor)->magic = actor->magic;
	(*new_actor)->exp = actor->exp;
	(*new_actor)->hp = actor->hp;
	(*new_actor)->set_combat_target(actor->get_combat_target()); // [U6 orig] actor_copy_record 0x2C14F copies the byte literally

	return true;
}

/* Move an actor to a random location within range.
 * Returns true when tossed.
 */
bool ActorManager::toss_actor(Actor *actor, uint16 xrange, uint16 yrange)
{
    // maximum number of tries
    const uint32 toss_max = MAX(xrange, yrange) * MIN(xrange, yrange) * 2;
    uint32 t = 0;
    LineTestResult lt;
    if(xrange > 0) --xrange; // range includes the starting location
    if(yrange > 0) --yrange;
    while(t++ < toss_max) // TRY RANDOM LOCATION
    {
        sint16 x = (actor->x-xrange) + (NUVIE_RAND() % ((actor->x+xrange) - (actor->x-xrange) + 1)),
               y = (actor->y-yrange) + (NUVIE_RAND() % ((actor->y+yrange) - (actor->y-yrange) + 1));
        if(!map->lineTest(actor->x, actor->y, x, y, actor->z, LT_HitUnpassable, lt))
            if(!get_actor(x, y, actor->z))
                return(actor->move(x, y, actor->z));
    }
    // TRY ANY LOCATION
    for(int y = actor->y-yrange; y < actor->y+yrange; y++)
        for(int x = actor->x-xrange; x < actor->x+xrange; x++)
            if(!map->lineTest(actor->x, actor->y, x, y, actor->z, LT_HitUnpassable, lt))
                if(!get_actor(x, y, actor->z))
                    return(actor->move(x, y, actor->z));
    return(false);
}

/* Find a location to put actor within range.
 * Returns true when tossed.
 */
bool ActorManager::toss_actor_get_location(uint16 start_x, uint16 start_y, uint8 start_z, uint16 xrange, uint16 yrange, MapCoord *location)
{
    // maximum number of tries
    const uint32 toss_max = MAX(xrange, yrange) * MIN(xrange, yrange) * 2;
    uint32 t = 0;
    LineTestResult lt;
    if(xrange > 0) --xrange; // range includes the starting location
    if(yrange > 0) --yrange;
    while(t++ < toss_max) // TRY RANDOM LOCATION
    {
        sint16 x = (start_x-xrange) + (NUVIE_RAND() % ((start_x+xrange) - (start_x-xrange) + 1)),
               y = (start_y-yrange) + (NUVIE_RAND() % ((start_y+yrange) - (start_y-yrange) + 1));
        if(!map->lineTest(start_x, start_y, x, y, start_z, LT_HitUnpassable, lt))
        {
        	if(!get_actor(x, y, start_z))
        	{
        		location->x = x;
        		location->y = y;
        		location->z = start_z;
        		return can_put_actor(*location);
        	}

        }
    }
    // TRY ANY LOCATION
    for(int y = start_y-yrange; y < start_y+yrange; y++)
        for(int x = start_x-xrange; x < start_x+xrange; x++)
            if(!map->lineTest(start_x, start_y, x, y, start_z, LT_HitUnpassable, lt))
            {
            	if(!get_actor(x, y, start_z))
            	{
            		location->x = x;
            		location->y = y;
            		location->z = start_z;
            		return can_put_actor(*location);
            	}
            }

    return(false);
}


/* Returns the actor whose inventory contains an object. */
Actor *ActorManager::get_actor_holding_obj(Obj *obj)
{
  assert(obj->is_in_inventory());
    
  while(obj->is_in_container())
    obj = obj->get_container_obj();
  return (Actor *)obj->parent;
}

// Remove list actors who fall out of a certain range from a location.
ActorList *ActorManager::filter_distance(ActorList *list, uint16 x, uint16 y, uint8 z, uint16 dist)
{
    ActorIterator i=list->begin();
    while(i != list->end())
    {
        Actor *actor = *i;
        MapCoord loc(x, y, z);
        MapCoord actor_loc(actor->x, actor->y, actor->z);
        if(loc.distance(actor_loc) > dist || loc.z != actor_loc.z)
            i = list->erase(i);
        else ++i;
    }
    return list;
}

// Remove actors who don't need to move in this turn. That includes anyone not
// in a certain range of xyz, and actors that are already out of moves.
inline ActorList *ActorManager::filter_active_actors(ActorList *list, uint16 x, uint16 y, uint8 z)
{
    const uint8 dist = 24;
    ActorIterator i=list->begin();
    while(i != list->end())
    {
        Actor *actor = *i;
        MapCoord loc(x, y, z);
        MapCoord actor_loc(actor->x, actor->y, actor->z);
        if(!actor->is_in_party())
        {
            if((loc.distance(actor_loc) > dist || loc.z != actor_loc.z)
               && actor->get_worktype() != WORKTYPE_U6_WALK_TO_LOCATION)
                actor->set_moves_left(0);
            if(actor->is_sleeping() || actor->is_immobile() || !actor->is_alive())
                actor->set_moves_left(0);
        }
        if((actor->is_in_party() == true && combat_movement == false) || actor->moves <= 0)
            i = list->erase(i);
        else ++i;
    }
    return list;
}

// Sort list by distance to a location. Remove actors on different planes.
ActorList *ActorManager::sort_nearest(ActorList *list, uint16 x, uint16 y, uint8 z)
{
    struct Actor::cmp_distance_to_loc cmp_func; // comparison function object
    MapCoord loc(x, y, z);
    cmp_func(loc); // set location in function object
    sort(list->begin(), list->end(), cmp_func);

    ActorIterator a = list->begin();
    while(a != list->end())
        if((*a)->z != z)
            a = list->erase(a); // only return actors on the same map
        else ++a;
    return list;
}

void ActorManager::print_actor(Actor *actor)
{
    actor->print();
}

/* [U6 orig] FUN_39c8_0160 (ours 0x39DE0), used by cmd_rest 0x3A1DD before "-Not while foes are near!".
 * For i in 0..255: obj_n != 0 && (status & 0x60) in {0x20 EVIL, 0x60 CHAOTIC} && z == leader z &&
 * ((x - ((leader_x - 0x10) & 0x3f8)) & mask) < 0x27 && same for y, mask = z ? 0xff : 0x3ff.
 * The original does not test alive, invisible or in-party. */
bool ActorManager::u6_rest_foes_near(MapCoord leader)
{
 uint16 mask = (leader.z == 0) ? 0x3ff : 0xff;
 uint16 ox = (uint16)(leader.x - 0x10) & 0x3f8;
 uint16 oy = (uint16)(leader.y - 0x10) & 0x3f8;

 for(uint16 i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
  {
   Actor *a = actors[i];
   if(a->get_obj_n() == 0)
     continue;
   uint8 align = a->get_alignment();
   if(align != ACTOR_ALIGNMENT_EVIL && align != ACTOR_ALIGNMENT_CHAOTIC)
     continue;
   if(a->get_z() != leader.z)
     continue;
   if((uint16)((uint16)(a->get_x() - ox) & mask) < 0x27 && (uint16)((uint16)(a->get_y() - oy) & mask) < 0x27)
     return true;
  }
 return false;
}

/* [U6 orig] FUN_39c8_0226 (ours 0x39EA6), used by cmd_rest 0x3A1DD before "-Not while others are near!":
 * for i in 0..255: obj_n != 0 && !(status & 0x80 in party) && |x - leader_x| < 6 && |y - leader_y| < 6
 * && z == leader z && obj_n != 430 (horse). Raw differences (no map wrap), no alive test. */
bool ActorManager::u6_rest_others_near(MapCoord leader)
{
 for(uint16 i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
  {
   Actor *a = actors[i];
   if(a->get_obj_n() == 0 || a->is_in_party() || a->get_obj_n() == OBJ_U6_HORSE)
     continue;
   if(a->get_z() != leader.z)
     continue;
   if(abs((sint32)a->get_x() - (sint32)leader.x) < 6 && abs((sint32)a->get_y() - (sint32)leader.y) < 6)
     return true;
  }
 return false;
}

bool ActorManager::can_put_actor(MapCoord location)
{
	if(!map->is_passable(location.x, location.y, location.z))
		return false;

	if(get_actor(location.x, location.y, location.z) != NULL)
		return false;

	return true;
}

// Remove actors with a certain alignment from the list. Returns the same list.
ActorList *ActorManager::filter_alignment(ActorList *list, uint8 align)
{
    ActorIterator i=list->begin();
    while(i != list->end())
    {
        Actor *actor = *i;
        if(actor->alignment == align)
            i = list->erase(i);
        else ++i;
    }
    return list;
}

// Remove actors in the party. Returns the original list pointer.
ActorList *ActorManager::filter_party(ActorList *list)
{
    ActorIterator i=list->begin();
    while(i != list->end())
    {
        Actor *actor = *i;
        if(actor->is_in_party() == true || actor->id_n == 0) // also remove vehicle
            i = list->erase(i);
        else ++i;
    }
    return list;
}

void ActorManager::set_combat_movement(bool c)
{
    combat_movement = c;
}

bool ActorManager::loadCustomTiles(nuvie_game_t game_type)
{
  if(obj_manager->use_custom_actor_tiles() == false)
  {
    return false;
  }

  std::string datadir = "images";
  std::string path;

  build_path(datadir, "tiles", path);
  datadir = path;
  build_path(datadir, get_game_tag(game_type), path);
  datadir = path;

  tile_manager->freeCustomTiles(); //FIXME this might need to change if we start using custom tiles outside of ActorManager. eg custom map/object tilesets

  loadCustomBaseTiles(datadir);
  loadAvatarTiles(datadir);
  loadNPCTiles(datadir);

  return true;
}

void ActorManager::loadCustomBaseTiles(std::string datadir)
{
  std::string imagefile;
  build_path(datadir, "custom_tiles.bmp", imagefile);

  //attempt to load custom base tiles if the file exists.
  tile_manager->loadCustomTiles(Game::get_game()->get_data_file_path(imagefile),true,true,0);
}

void ActorManager::loadAvatarTiles(std::string datadir)
{
  std::string imagefile;

  uint8 avatar_portrait = Game::get_game()->get_portrait()->get_avatar_portrait_num();

  std::set<std::string> files = getCustomTileFilenames(datadir, "avatar_");

  for(std::set<std::string>::iterator iter = files.begin(); iter != files.end(); iter++)
  {
    std::string filename = *iter;
    if(filename.length() != 19) // avatar_nnn_nnnn.bmp
    {
      continue;
    }
    std::string num_str = filename.substr(7,3);
    uint8 portrait_num = (uint8)strtol(num_str.c_str(), NULL, 10);

    if(portrait_num == avatar_portrait)
    {
      num_str = filename.substr(11,4);
      uint16 obj_n = (uint16)strtol(num_str.c_str(), NULL, 10);

      std::string path;
      build_path(datadir, filename, path);
      imagefile = Game::get_game()->get_data_file_path(path);
      Tile *start_tile = tile_manager->loadCustomTiles(imagefile,false,true,actors[1]->get_tile_num());
      if(start_tile)
      {
        actors[1]->set_custom_tile_num(obj_n, start_tile->tile_num);
      }
    }
  }
  return;
}

void ActorManager::loadNPCTiles(std::string datadir)
{
  std::string imagefile;

  std::set<std::string> files = getCustomTileFilenames(datadir, "actor_");

  for(std::set<std::string>::iterator iter = files.begin(); iter != files.end(); iter++)
  {
    std::string filename = *iter;
    if(filename.length() != 18) // actor_nnn_nnnn.bmp
    {
      continue;
    }
    std::string num_str = filename.substr(6,3);
    uint8 actor_num = (uint8)strtol(num_str.c_str(), NULL, 10);

    num_str = filename.substr(10,4);
    uint16 obj_n = (uint16)strtol(num_str.c_str(), NULL, 10);

    std::string path;
    build_path(datadir, filename, path);
    imagefile = Game::get_game()->get_data_file_path(path);
    Tile *start_tile = tile_manager->loadCustomTiles(imagefile,false,true,actors[actor_num]->get_tile_num());
    if(start_tile)
    {
      actors[actor_num]->set_custom_tile_num(obj_n, start_tile->tile_num);
    }
  }
  return;
}

std::set<std::string> ActorManager::getCustomTileFilenames(std::string datadir, std::string filenamePrefix) {
  NuvieFileList filelistDataDir;
  NuvieFileList filelistSaveGameDir;
  std::string path;

  build_path(GUI::get_gui()->get_data_dir(), datadir, path);
  filelistDataDir.open(path.c_str(), filenamePrefix.c_str(), NUVIE_SORT_NAME_ASC);

  build_path(Game::get_game()->get_save_manager()->get_savegame_directory(), "data", path);
  build_path(path, datadir, path);
  filelistSaveGameDir.open(path.c_str(), filenamePrefix.c_str(), NUVIE_SORT_NAME_ASC);

  std::set<std::string> files = filelistSaveGameDir.get_filenames();
  std::set<std::string> dataFiles = filelistDataDir.get_filenames();
  files.insert(dataFiles.begin(), dataFiles.end());
  return files;
}

