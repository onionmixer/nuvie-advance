#ifndef __EggManager_h__
#define __EggManager_h__

/*
 *  EggManager.h
 *  Nuvie
 *
 *  Created by Eric Fry on Sun Dec 07 2003.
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

#include <string>
#include <list>
#include <map>
#include <stdint.h>

#include "ObjManager.h"

struct Egg
{
 bool seen_egg;
 Obj *obj;
 Egg() { seen_egg = false; obj = NULL; };
};

class Configuration;
class ActorManager;
class Actor;
class Map;

class EggManager
{
 Configuration *config;
 Map *map;
 ActorManager *actor_manager;
 ObjManager *obj_manager;
 nuvie_game_t gametype; // what game is being played?
 
 std::list<Egg *> egg_list;
 uint64_t next_token;
 std::map<Obj *, uint64_t> egg_tokens;
 struct Watch { uint64_t token; unsigned users; };
 std::map<Obj *, Watch> object_tokens;

 public:

 EggManager(Configuration *cfg, nuvie_game_t type, Map *m);
 ~EggManager();

 void set_actor_manager(ActorManager *am) { actor_manager = am; }
 void set_obj_manager(ObjManager *om) { obj_manager = om; }

 void clean(bool keep_obj=true);

 void add_egg(Obj *egg);
 void ensure_egg(Obj *egg); // raw sleep spill: loaded inventory eggs may already be registered
 void remove_egg(Obj *egg, bool keep_egg=true);
 uint64_t egg_token(Obj *obj) const;
 uint64_t watch_object(Obj *obj);
 bool object_alive(Obj *obj, uint64_t token) const;
 void unwatch_object(Obj *obj, uint64_t token);
 void forget_object(Obj *obj); // logical deletion, before a script reference can defer physical free
 void set_egg_visibility(bool show_eggs);
 bool spawn_egg(Obj *egg, uint8 hatch_probability);
 void spawn_eggs(uint16 x, uint16 y, uint8 z, bool teleport = false);
 bool u6_hatch(Obj *egg, bool teleport, int rec = -1); // [U6 orig] 0x366B0 (U6EggHatch.h)
 int u6_silver_horn(); // [U6 orig] 0x3525F, U6SilverHorn::Result
 void u6_spawn_eggs(uint16 x, uint16 y, uint16 z, bool teleport); // [U6 orig] 0x36D4E (+ egg part of 0x1AE6A)
 std::list<Egg *> *get_egg_list() { return &egg_list; };
 bool is_spawning_actors(){ return !not_spawning_actors; }
 void set_spawning_actors(bool spawning) { not_spawning_actors = !spawning; }

 protected:
 
 uint8 get_worktype(Obj *embryo);
 bool not_spawning_actors;
};

#endif /* __EggManager_h__ */
