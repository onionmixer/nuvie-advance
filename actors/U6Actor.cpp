/*
 *  U6Actor.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Sun Jul 27 2003.
 *  Copyright (c) Nuvie Team 2003. All rights reserved.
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
#include <cstdlib>

#include "nuvieDefs.h"
#include "U6misc.h"
#include "U6LList.h"

#include "Game.h"
#include "U6UseCode.h"
#include "SchedPathFinder.h"
#include "U6AStarPath.h"
#include "MsgScroll.h"
#include "U6Actor.h"
#include "Event.h"
#include "GUI.h"
#include "EggManager.h"
#include <algorithm>
#include <set>
#include "U6ObjListBridge.h"
#include "U6ObjList.h"

#include "Party.h"
#include "ActorManager.h"
#include "ViewManager.h"
#include "SoundManager.h"
#include "Converse.h"
#include "Script.h"
#include "Effect.h"
#include "CombatPathFinder.h"

#include "U6ActorTypes.h"
#include "U6WorkTypes.h"
#include "Weather.h"
#include "U6CanMoveTo.h"
#include "U6Death.h"
#include "U6Sleep.h"
#include "U6Hit.h"
#include "U6Facing.h"
#include "TileManager.h"

U6Actor::U6Actor(Map *m, ObjManager *om, GameClock *c): Actor(m,om,c), actor_type(NULL),
 base_actor_type(NULL)
{
 walk_frame_inc = 1;
 current_movetype = MOVETYPE_U6_NONE;
 u6_move_reason = 0;
 u6_serpent_framed = false;
 u6_door_step = false; u6_door_old_x = 0; u6_door_old_y = 0;
}

U6Actor::~U6Actor()
{
}

// a person's frame with & 3 == 3: seated (only made on a chair / throne); neither the original's idle pass 0x12023 nor nuvie's
// twitching changes it
static bool u6_person_type(uint16 t) { return (t >= 0x178 && t <= 0x183) || t == 0x199 || t == 0x19A; }
static bool u6_seated_frame(uint16 t, int f) { return u6_person_type(t) && (f & 3) == 3; }

bool U6Actor::init(uint8 obj_status)
{
 Actor::init();
 base_actor_type = get_actor_type(base_obj_n);
 if(base_actor_type->base_obj_n != base_obj_n)
 {
	 base_obj_n = base_actor_type->base_obj_n;
 }

 set_actor_obj_n(obj_n); //set actor_type

 current_movetype = actor_type->movetype;
 
 body_armor_class = base_actor_type->body_armor_class;
      
 if(actor_type->tile_type == ACTOR_QT && frame_n == 0) //set the two quad tile actors to correct frame number.
   frame_n = 3;

 discover_direction();
 u6_walk_frame_from_frame(); // plan 102a: the walk phase the frame shows (a reused temporary slot kept the old one)

 if(has_surrounding_objs())
   clear_surrounding_objs_list(); //clean up the old list if required.

 // [U6 orig] plan 109 S4b(d1): record 0 (the vehicle actor) is its word alone - the load 0x14A6A and the boarding
 // 0x2722E make no parts for it; only a ship has its hull records (init_ship binds them). A castle object's word
 // taken by the reused-record chain (section 225, e.g. a cow) gets no body from nuvie (0x1B26F's geometric pick of
 // existing parts, 0x1A62D, is not ported: recorded)
 bool u6_vehicle_word_alone = id_n == 0 && obj_n != OBJ_U6_SHIP;
 if(!u6_vehicle_word_alone && is_alive() && x != 0 && y != 0) //only try to init multi-tile actors if they are alive.
 {
  switch(obj_n) //gather surrounding objects from map if required
  {
   case OBJ_U6_SHIP : init_ship(); break;

   case OBJ_U6_HYDRA : init_hydra(); break;

   case OBJ_U6_DRAGON : init_dragon(); break;

   case OBJ_U6_SILVER_SERPENT : init_silver_serpent(); break;

   case OBJ_U6_GIANT_SCORPION :
   case OBJ_U6_GIANT_ANT :
   case OBJ_U6_COW :
   case OBJ_U6_ALLIGATOR :
   case OBJ_U6_HORSE :
   case OBJ_U6_HORSE_WITH_RIDER : init_splitactor(obj_status); break;


   default : break;
  }
 }

 // [U6 orig] plan 112n: the load 0x149D7 changes no frame - the people on chairs stand there until the first command's 0x2A3BA
 // seats them (a save made later has the seated frames); the schedule machine does that, not this load
 if(U6ObjListBridge::get()->loading_original() && U6ObjListBridge::get()->sched_live_now())
   {
    if(u6_seated_frame(obj_n, frame_n)) can_move = false;
   }
 else if(actor_type->can_sit) // For some reason U6 starts with actors standing on their chairs.
   {                     // We need to sit them down.
    Obj *obj = obj_manager->get_obj(x,y,z);
    sit_on_chair(obj); // attempt to sit on obj.
   }

 inventory_make_all_objs_ok_to_take();

 return true;
}

bool U6Actor::init_ship()
{
 Obj *obj;
 uint16 obj1_x, obj1_y, obj2_x, obj2_y;

 obj1_x = x;
 obj1_y = y;
 obj2_x = x;
 obj2_y = y;

 switch(direction)
  {
   case NUVIE_DIR_N : obj1_y = y+1;
                      obj2_y = y-1;
                      break;
   case NUVIE_DIR_E : obj1_x = x+1;
                      obj2_x = x-1;
                      break;
   case NUVIE_DIR_S : obj1_y = y-1;
                      obj2_y = y+1;
                      break;
   case NUVIE_DIR_W : obj1_x = x-1;
                      obj2_x = x+1;
                      break;
  }

 // [U6 orig] plan 112j: 0x1A62D looks at each side on its own and by type - one part can be missing (cut before the save)
 obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_SHIP,obj1_x,obj1_y,z);
 if(obj != NULL)
   add_surrounding_obj(obj);

 obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_SHIP,obj2_x,obj2_y,z);
 if(obj != NULL)
   add_surrounding_obj(obj);

 return has_surrounding_objs();
}

bool U6Actor::init_splitactor(uint8 obj_status)
{
 uint16 obj_x, obj_y;

 obj_x = x;
 obj_y = y;

 switch(direction)
  {
   case NUVIE_DIR_N : obj_y = WRAPPED_COORD(y+1,z);
                      break;
   case NUVIE_DIR_E : obj_x = WRAPPED_COORD(x-1,z);
                      break;
   case NUVIE_DIR_S : obj_y = WRAPPED_COORD(y-1,z);
                      break;
   case NUVIE_DIR_W : obj_x = WRAPPED_COORD(x+1,z);
                      break;
  }

 // init back object
 if(obj_status & OBJ_STATUS_MUTANT)
 {
	 init_surrounding_obj(obj_x, obj_y, z, obj_n, (get_reverse_direction(direction) * actor_type->tiles_per_direction + actor_type->tiles_per_frame - 1));
 }
 else
 {
	 init_surrounding_obj(obj_x, obj_y, z, obj_n, frame_n + 8);
 }

 return true;
}

bool U6Actor::init_dragon()
{
 uint16 head_x, head_y, tail_x, tail_y;
 uint16 wing1_x, wing1_y, wing2_x, wing2_y;

 head_x = tail_x = x;
 wing1_x = wing2_x = x;
 head_y = tail_y = y;
 wing1_y = wing2_y = y;

 switch(direction)
  {
   case NUVIE_DIR_N : head_y = y-1;
                      tail_y = y+1;
                      wing1_x = x-1;
                      wing2_x = x+1;
                      break;
   case NUVIE_DIR_E : head_x = x+1;
                      tail_x = x-1;
                      wing1_y = y-1;
                      wing2_y = y+1;
                      break;
   case NUVIE_DIR_S : head_y = y+1;
                      tail_y = y-1;
                      wing1_x = x+1;
                      wing2_x = x-1;
                      break;
   case NUVIE_DIR_W : head_x = x-1;
                      tail_x = x+1;
                      wing1_y = y+1;
                      wing2_y = y-1;
                      break;
  }

 init_surrounding_obj(head_x, head_y, z, obj_n, frame_n + 8);
 init_surrounding_obj(tail_x, tail_y, z, obj_n, frame_n + 16);
 init_surrounding_obj(wing1_x, wing1_y, z, obj_n, frame_n + 24);
 init_surrounding_obj(wing2_x, wing2_y, z, obj_n, frame_n + 32);

 return true;
}

bool U6Actor::init_hydra()
{
 // For some reason a Hydra has a different object number for its tenticles. :-(

 init_surrounding_obj(x,   y-1, z, OBJ_U6_HYDRA_BODY, 0);
 init_surrounding_obj(x+1, y-1, z, OBJ_U6_HYDRA_BODY, 4);
 init_surrounding_obj(x+1, y, z, OBJ_U6_HYDRA_BODY, 8);
 init_surrounding_obj(x+1, y+1, z, OBJ_U6_HYDRA_BODY, 12);
 init_surrounding_obj(x,   y+1, z, OBJ_U6_HYDRA_BODY, 16);
 init_surrounding_obj(x-1, y+1, z, OBJ_U6_HYDRA_BODY, 20);
 init_surrounding_obj(x-1, y, z, OBJ_U6_HYDRA_BODY, 24);
 init_surrounding_obj(x-1, y-1, z, OBJ_U6_HYDRA_BODY, 28);

 return true;
}

bool U6Actor::init_silver_serpent()
{
 uint16 sx, sy, sz;
 Obj *obj;
 uint8 tmp_frame_n=0;
 
 sx = x;
 sy = y;
 sz = z;
 
 switch(direction)
 {
   case NUVIE_DIR_N : sy++;
                      tmp_frame_n = 1;
                      break;
   case NUVIE_DIR_E : sx--;
                      tmp_frame_n = 3;
                      break;
   case NUVIE_DIR_S : sy--;
                      tmp_frame_n = 5;
                      break;
   case NUVIE_DIR_W : sx++;
                      tmp_frame_n = 7;
                      break;
 }

 // [U6 orig] plan 112r: a hatched head looks for no segments (0x366B0 makes its own; an old serpent's of the same number can lie there)
 if(Game::get_game()->get_actor_manager()->u6_pending_serpent_qty == -2) obj = NULL;
 else
 obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_SILVER_SERPENT, 1, id_n, sx, sy, sz);

 if(obj != NULL) //old snake
  gather_snake_objs_from_map(obj, x, y, z);
 else //new snake
  { // [U6 orig] layout/length come from the embryo qty when hatching (ActorManager::u6_pending_serpent_qty)
   init_new_silver_serpent(Game::get_game()->get_actor_manager()->u6_pending_serpent_qty);
  }
 
 return true;
}

/* [U6 orig] egg_spawn 0x366B0:106-135. When the hatched actor is a silver serpent (0x19D) the head gets
 * frame 0 and quality 0, then body segments i = 0 .. embryo_qty (one more than the embryo's qty byte;
 * save data has qty 4..8) are created at head + (x_off[i&3], y_off[i&3]) with
 *   x_off ds:28B1 = {0,-1,-1,0}, y_off ds:28B5 = {1,1,0,0},
 *   frame = (i == qty ? tail[i&3] : body[i&3]), body ds:28A9 = {13,10,11,12}, tail ds:28AD = {1,3,5,7},
 * quality = segment number (1..), qty = head actor number. The offsets are relative to the head (not
 * accumulated), so the snake hatches coiled over four tiles. If a segment cannot be created the previous
 * one becomes the tail (tail[(i-1)&3]); nuvie's init_surrounding_obj always succeeds.
 * Without an embryo quantity (embryo_qty < 0: created outside egg hatching) nuvie's old random layout is kept. */
void U6Actor::init_new_silver_serpent(sint16 embryo_qty)
{
 uint16 nx, ny;
 Obj *obj;

 if(embryo_qty == -3) // [U6 orig] plan 112j: a load (0x14A6A) makes no segments - a head whose number 1 is not on the map goes alone
   return;
 if(embryo_qty == -2) // [U6 orig] hatching (U6EggHatch, 0x366B0): the head only; the egg code adds the segments after placement
  {
   frame_n = 0;
   set_direction(NUVIE_DIR_N);
   return;
  }
 if(embryo_qty >= 0)
  {
   static const sint8 x_off[4] = {0, -1, -1, 0};
   static const sint8 y_off[4] = {1, 1, 0, 0};
   static const uint8 body_frame[4] = {13, 10, 11, 12};
   static const uint8 tail_frame[4] = {1, 3, 5, 7};

   frame_n = 0;
   set_direction(NUVIE_DIR_N);
   for(uint16 i = 0; i <= (uint16)embryo_qty; i++)
    {
     nx = x + x_off[i & 3];
     ny = y + y_off[i & 3];
     init_surrounding_obj(nx, ny, z, OBJ_U6_SILVER_SERPENT, (i == (uint16)embryo_qty ? tail_frame[i & 3] : body_frame[i & 3]));
     obj = (Obj *)surrounding_objects.back();
     obj->quality = i + 1; //body segment number
     obj->qty = id_n; //actor id number
    }
   return;
  }

 const struct 
  {
   uint8 body_frame_n;
   uint8 tail_frame_n;
   sint8 x_offset;
   sint8 y_offset;
  } movetbl[4] = { {10,1,0,1}, {13,7,1,0}, {12,5,0,-1}, {11,3,-1,0} };

 uint8 i,j;
 uint8 length = 4 + U6ObjListBridge::code_rand() % 5; // nuvie layout for serpents not hatched from an egg

 nx = x;
 ny = y;

 set_direction(NUVIE_DIR_N); //make sure we are facing north.

 for(i=0,j=0;i<length;i++)
 {
   nx += movetbl[j].x_offset;
   ny += movetbl[j].y_offset;

   init_surrounding_obj(nx, ny, z, OBJ_U6_SILVER_SERPENT, (i == length - 1 ? movetbl[j].tail_frame_n : movetbl[j].body_frame_n));

   obj = (Obj *)surrounding_objects.back();
   obj->quality = i + 1; //body segment number
   obj->qty = id_n; //actor id number

   j = (j + 1) % 4;
 }

 return;
}

void U6Actor::gather_snake_objs_from_map(Obj *start_obj, uint16 ax, uint16 ay, uint16 az)
{
 Obj *obj;
 uint16 px, py, pz;
 uint16 nx, ny, nz;
 uint8 seg_num;
 
 px = ax;
 py = ay;
 pz = az;
 
 obj = start_obj;
 add_surrounding_obj(obj);

 for(seg_num = 2;obj && obj->frame_n >= 8;seg_num++)
  {

   nx = obj->x;
   ny = obj->y;
   nz = obj->z;
   //work out the location of the next obj based on the current frame_n and relative movement.
   switch(obj->frame_n)
    {
     //up down
     case  8 : if(ny - 1 == py)
                 ny++;
              else
                 ny--;
               break;
     //left right
     case  9 : if(nx - 1 == px)
                 nx++;
               else
                 nx--;
               break;
     //up right
     case 10 : if(ny - 1 == py)
                 nx++;
               else
                 ny--;
               break;
     //down right
     case 11 : if(ny + 1 == py)
                 nx++;
               else
                 ny++;
               break;
     //left down
     case 12 : if(nx - 1 == px)
                 ny++;
               else
                 nx--;
               break;
     //left up
     case 13 : if(nx - 1 == px)
                 ny--;
               else
                 nx--;
               break;
    }
    
    px = obj->x;
    py = obj->y;
    pz = obj->z;

    obj = obj_manager->get_obj_of_type_from_location(OBJ_U6_SILVER_SERPENT, seg_num, id_n, nx, ny, nz);

    if(obj)
    	add_surrounding_obj(obj);
  }
     
}

uint16 U6Actor::get_downward_facing_tile_num()
{
 uint8 shift = 0;

 if(base_actor_type->frames_per_direction > 1) //we want the second frame for most actor types.
   shift = 1;

 return get_tile_num(base_actor_type->base_obj_n) + base_actor_type->tile_start_offset + (NUVIE_DIR_S * base_actor_type->tiles_per_direction + base_actor_type->tiles_per_frame - 1) + shift;
}

bool U6Actor::updateSchedule(uint8 hour, bool teleport)
{
 bool ret;
 handle_lightsource(hour);

 if((ret = Actor::updateSchedule(hour, teleport)) == true) //walk to next schedule location if required.
   {
    if(sched[sched_pos] != NULL && (sched[sched_pos]->x != x || sched[sched_pos]->y != y || sched[sched_pos]->z != z
                                    || get_worktype() == WORKTYPE_U6_SLEEP)) // needed to go underneath bed if teleporting
    {
       set_worktype(WORKTYPE_U6_WALK_TO_LOCATION);
       MapCoord loc(sched[sched_pos]->x, sched[sched_pos]->y, sched[sched_pos]->z);
       pathfind_to(loc);
    }
   }

 return ret;
}

// workout our direction based on actor_type and frame_n
inline void U6Actor::discover_direction()
{
 if(actor_type->frames_per_direction != 0)
   direction = (frame_n - actor_type->tile_start_offset ) / actor_type->tiles_per_direction;
 else
   direction = NUVIE_DIR_S;
}

void U6Actor::change_base_obj_n(uint16 val)
{
	Actor::change_base_obj_n(val);
	clear_surrounding_objs_list(REMOVE_SURROUNDING_OBJS);
	init();
}

void U6Actor::u6_word_alone(uint16 type)
{
 unlink_surrounding_objects(false);
 base_obj_n = type;
 frame_n = 0;
 base_actor_type = get_actor_type(type);
 set_actor_obj_n(type);
 current_movetype = actor_type->movetype;
 body_armor_class = base_actor_type->body_armor_class;
 u6_walk_frame_from_frame();
}

void U6Actor::set_direction(uint8 d)
{
 if(is_alive() == false || is_immobile())
   return;

 uint8 frames_per_dir = (actor_type->frames_per_direction != 0)
                         ? actor_type->frames_per_direction : 4;
 if(d >= 4)
   return;
 U6ObjListBridge::get()->body_sync(this); // plan 112k

 if(walk_frame == 0)
   walk_frame_inc = 1; // loop forward
 else if(walk_frame == (frames_per_dir - 1))
   walk_frame_inc = -1; // loop backward
 walk_frame = (walk_frame + walk_frame_inc)%frames_per_dir;

 if(has_surrounding_objs())
   {
    if(direction != d)
      set_direction_of_surrounding_objs(d);
    else
     {
      if(can_move && actor_type->twitch_rand) //only twitch actors with a non zero twitch_rand.
        twitch_surrounding_objs();
     }
   }

 direction = d;

 //only change direction frame if the actor can twitch ie isn't sitting or in bed etc.
 if(can_move && obj_n != OBJ_U6_SLIME)
   frame_n = actor_type->tile_start_offset + (direction * actor_type->tiles_per_direction +
             (walk_frame * actor_type->tiles_per_frame ) + actor_type->tiles_per_frame - 1);

 // tangle vines' north and east frames are in the wrong direction
 // FIXME: see if the ActorType values can be changed to fix this
 if(obj_n == OBJ_U6_TANGLE_VINE)
    if(direction == NUVIE_DIR_N || direction == NUVIE_DIR_E)
        frame_n += 3;
}

/* [U6 orig] the direction group of 0x263D4 (U6Facing::Facing::face) for a type: the direction (0 N .. 3 W) a frame shows,
 * -1 when the original facing has no branch for the type (it leaves the frame alone) - plan 102a */
static int u6_face_direction(uint16 t, int f)
{
 if((t >= 0x178 && t <= 0x183) || t == 0x199 || t == 0x19A)
   return f >> 2;                                      // people: 4 frames a direction
 if(t == 0x16A)
   return f / 12;
 if(t == 0x16B)
   return f / 3;
 if(t == 0x15C || t == 0x15D || t == 0x15E || t == 0x156 || t == 0x166 || t == 0x169 || t >= 0x1AA ||
    t == 0x15F || t == 0x15A || (t >= 0x16F && t <= 0x174) || t == 0x188)
   return f >> 1;                                      // 2 frames a direction
 if(t == 0x162 || t == 0x167 || t == 0x19E || t == 0x184)
   return f;                                           // 1 frame a direction
 if(t == 0x1A8)
   return f >> 3;
 if(t == 0x19B || t == 0x19C)
   return (f & 6) >> 1;                                // the dragon's head frame dir & 6, the ship's (f & 6) >> 1
 return -1;                                            // (the bird 0x164 takes a random frame)
}

// nuvie's walk_frame from frame_n (the inverse of set_direction's frame formula, limited to the walk frames)
void U6Actor::u6_walk_frame_from_frame()
{
 if(actor_type == NULL || actor_type->frames_per_direction == 0 || actor_type->tiles_per_direction == 0
    || actor_type->tiles_per_frame == 0 || frame_n < actor_type->tile_start_offset)
   return;
 uint8 w = ((frame_n - actor_type->tile_start_offset) % actor_type->tiles_per_direction) / actor_type->tiles_per_frame;
 walk_frame = (w < actor_type->frames_per_direction) ? w : actor_type->frames_per_direction - 1;
}

/* [U6 orig] 0x263D4 after a step (plan 102a). With the shadow active the original facing runs on the model
 * (U6ObjListBridge::actor_face): this actor's frame and movement flags (walk phase bit 7) and its own body objects
 * take the model's values; nuvie's direction / walk_frame follow from the frame (a type without an original branch
 * keeps its frame, only nuvie's direction is resolved for the Lua that reads it); a seated frame (people, & 3 == 3,
 * only made on a chair / throne) stops the idle animation as sit_on_chair does. Without the shadow: the old rule where
 * the original changes something. */
void U6Actor::u6_face(sint8 dir8, bool stepped, bool player_commit, bool any_dir)
{
 static const sint8 dx8[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, dy8[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };   // ds:1A2 / ds:1AA
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 // [U6 orig] plan 113o O3: the rest's 9th slot on gives 0x263D4 a byte of text as the direction - it computes with it
 const bool odd_dir = dir8 < 0 || dir8 > 7;
 if(odd_dir && (!any_dir || !bridge->active()))
   return;
 int f = 0, mf = 0, shake = 0;
 bool was_active = bridge->active(); // U6Actor::move left the cyclops' shake to the facing
 unsigned generation = bridge->generation();
 if(bridge->actor_face(this, dir8, stepped, &f, &mf, &shake, player_commit) == 0)
 {
   if(was_active || odd_dir) return; // an active refusal/reset cannot run the legacy facing on a changed actor
   // the old rule only where the original facing changes something (plan 102b): a type without an original branch
   // keeps its frame (nuvie's direction is resolved for the Lua), two-tile creatures and the ship turn only after a step
   if(u6_face_direction(obj_n, frame_n) < 0 && obj_n != 0x164)
     direction = (uint8)U6Facing::Facing::resolve(direction, dir8);
   else if(stepped || (obj_n < 0x1AA && obj_n != 0x19C))
     Actor::set_direction(dx8[dir8], dy8[dir8]);
   return;
 }
 if(generation != bridge->generation() || (was_active && !bridge->active())) return;
 movement_flags = (uint8)mf;
 int d = u6_take_frame(f);
 if(d >= 0 && d < 4)
 {
   if(u6_seated_frame(obj_n, f))
     can_move = false;
 }
 else if(d < 0)
   direction = (uint8)U6Facing::Facing::resolve(direction, dir8) & 3;
 bridge->actor_face_check(this);
 // [U6 orig] the cyclops asks for a shake in 0x263D4 (ds:033C = random(4, 2) inside the map window); 0x12C6C shakes
 // later (0x3914D). nuvie shakes at once with its own effect (plan 102c; length and pattern approximate).
 if(shake)
   bridge->effect_quake_request(shake);
}

/* [U6 orig] an actor word's frame as the original model has it (the facing 0x263D4, the idle animation 0x12023):
 * frame_n, and nuvie's direction / walk_frame where the type's frames have a direction (returns it, -1 none); a wisp
 * relights the map (plan 102c) */
int U6Actor::u6_take_frame(int f)
{
 frame_n = f;
 int d = u6_face_direction(obj_n, f);
 if(d >= 0 && d < 4)
 {
   direction = d;
   u6_walk_frame_from_frame();
 }
 if(u6_person_type(obj_n)) can_move = !u6_seated_frame(obj_n, f);   // plan 112n: seated by the schedule pass, or up again
 if(obj_n == OBJ_U6_WISP)
   Game::get_game()->get_map_window()->updateAmbience();
 return d;
}

// the cyclops' shake as nuvie made it on a step near the player
void U6Actor::u6_cyclops_shake()
{
 Player *player = Game::get_game()->get_player();
 if(is_nearby(player->get_actor()))
 {
   Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_EARTH_QUAKE);
   new QuakeEffect(1, 200, player->get_actor());
 }
}

/* [U6 orig] a silver serpent's counted step (Lua actor_move, plan 102d): the facing 0x263D4 has no serpent branch -
 * the relocation's 0x1A17E set the frames, which the shadow bridge has put on nuvie (u6_serpent_framed); a refused
 * step changes nothing. Without the shadow (or when it stopped in this step) the old turn. nuvie's direction is kept
 * for the scripts. */
void U6Actor::u6_serpent_turned(uint8 d, bool moved)
{
 bool framed = u6_serpent_framed;
 u6_serpent_framed = false;
 if(d >= 4)
   return;
 if(!moved || framed)
   direction = d;
 else
   set_direction(d);
}

void U6Actor::u6_set_type_keep_frame(uint16 t)
{
 obj_n = t;
 actor_type = get_actor_type(t);
}

void U6Actor::u6_dismount_word(uint16 word)
{
 u6_set_type_keep_frame(word & 0x3FF);
 base_obj_n = word & 0x3FF;
 base_actor_type = actor_type;
 current_movetype = actor_type->movetype;
 body_armor_class = base_actor_type->body_armor_class;
 u6_take_frame(word >> 10);
 discover_direction();
}

/* [U6 orig] 0x1D15C (plan 109i-42 §156 / §157): the name of an actor record in combat and command text. Status 0x80:
 * the roster name of the member that is this record (0x1D1AD-0x1D1D6 search ds:3533 up to ds:8E50; dead members included),
 * else - not found - the current word's look text. Otherwise the look text of the saved word ds:8C30 when it sleeps
 * or is dead (status & 0x14; its frame by sar, 0x1D219) or of the current word ds:3548 (frame by shr, 0x1D198 /
 * 0x1D246). No article and no capitalisation; the original prints the raw look text and its printer chooses the
 * plural sections by ds:049D (0x17BC0 / 0x17BD6; MsgScroll::u6_plural). Never the conversation name (0x1EDC6 is only called by the
 * conversation and its portrait display 0x2F969). */
std::string U6Actor::u6_name()
{
	return u6_name((obj_n & 0x3FF) | ((frame_n & 0x3F) << 10));
}

std::string U6Actor::u6_name(uint16 cur_word)
{
	Game *g = Game::get_game();
	uint8 st = u6_status_byte();
	uint16 w = cur_word;
	sint16 frame = (sint16)(w >> 10);
	if(st & 0x80)
	{
		Party *party = g->get_party();
		sint8 member = party->get_member_num(this);
		if(member >= 0)
			return party->get_actor_name((uint8)member);
	}
	else if(st & 0x14)
	{
		w = u6_saved_word;
		frame = ((sint16)w) >> 10;
	}
	uint16 tile = g->get_obj_manager()->get_obj_tile_num(w & 0x3FF) + frame;
	return g->get_tile_manager()->u6_look_text(tile, MsgScroll::u6_plural);
}

void U6Actor::u6_restore_base_obj()
{
 // [U6 orig] plan 109 §392: objw[r] = ds:8C30[r] - the block object's word for a member whose record is a contained object
 if(U6ObjListBridge::get()->f4c_a_word_write(this, u6_saved_word) != 0) return;
 u6_set_type_keep_frame(u6_saved_word & 0x3FF);
 u6_take_frame(u6_saved_word >> 10);
 U6ObjListBridge::get()->actor_word_written(this);
}

namespace {
struct HitDisplayScope
{
 U6ObjListBridge *bridge;
 MapWindow *map;
 HitDisplayScope(U6ObjListBridge *b, MapWindow *m) : bridge(b), map(m)
 { bridge->effect_begin(); map->u6_hit_display_begin(); }
 ~HitDisplayScope() { map->u6_hit_display_end(); bridge->effect_end(); }
};

struct HitDisplay : U6Hit::Callbacks
{
 uint16 x, y;
    bool failed;
    unsigned gen;
    HitDisplay(uint16 px, uint16 py) : x(px), y(py), failed(false), gen(U6ObjListBridge::get()->generation()) {}
 // HitEffect provides the native rendering/sound for this entire display phase.
 // Its timing and pixels are not a translation of the DOS renderer's separate calls.
 // (plan 113l: the view tables and what is on the screen are the original's, a worktype can be one of its pixels)
 void render() { if(!failed && gen == U6ObjListBridge::get()->generation()) U6ObjListBridge::get()->view_pass(); }
 void tile(int mode, int row, int col, int t) { U6ObjListBridge::get()->view_tile(mode, row, col, t); }
 void screen(int n) { Game::get_game()->get_map_window()->u6_hit_rain_screen(false, n); U6ObjListBridge::get()->flash_screen(); }
 void wait(int, int)
 {
  if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST hit flash: at %u,%u\n",x,y);
  HitEffect *hit=new HitEffect(MapCoord(x,y));
  AsyncEffect *e=new AsyncEffect(hit); failed=!e->run_checked(*hit);
 }
};

void hit_read(U6Hit::State &s, Actor *a)
{
 s.word = (a->get_obj_n() & 0x3FF) | ((a->get_frame_n() & 0x3F) << 10);
 s.saved = a->get_u6_saved_word(); s.status = a->u6_status_byte(); s.mf = a->get_movement_flags();
}

void hit_trace(const U6Hit::State &s, const char *phase)
{
 if(getenv("U6_OBJLIST_TRACE"))
  fprintf(stderr,"U6OBJLIST hit: actor %d phase %s word %04x saved %04x status %02x mf %02x show %u pending %u at %d,%d centre %d,%d model %d\n",
   s.actor,phase,s.word,s.saved,s.status,s.mf,s.show,s.pending,s.x,s.y,s.cx,s.cy,
   U6ObjListBridge::get()->active() ? U6ObjListBridge::get()->model().objw[s.actor] : -1);
}
}

/* [U6 orig] plan 125: 0x2C20F for a thing's record (>= 0x100) at x, y - its display alone (no movement flags; the status byte's alias is
 * the caller's to refuse). False: refused / the model was replaced meanwhile */
bool U6Actor::u6_flash(int x, int y)
{
 Game *g = Game::get_game();
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 const bool active = bridge->active(); const unsigned generation = bridge->generation();
 U6Hit::State s; s.actor = 0x100; s.x = x; s.y = y;
 uint16 cx, cy; g->get_map_window()->u6_effect_centre(cx, cy); s.cx = cx; s.cy = cy;
 HitDisplayScope scope(bridge, g->get_map_window());
 HitDisplay cb(x, y); U6Hit::display(s, cb);
 if(cb.failed || bridge->effects_frame_refused() || generation != bridge->generation() || (active && !bridge->active()))
  return false;
 if(s.pending) bridge->effect_pending(1);
 return true;
}

bool U6Actor::u6_hit(bool show)
{
 Game *g = Game::get_game();
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 bool active = bridge->active(); unsigned generation = bridge->generation();
 // [U6 orig] plan 109 §383: 0x2C20F reads the record's X / Y (ds:6828) - for a member whose record is a contained
 // object (F4c-1 A) the raw bytes, not the hidden actor's square
 int hx = x, hy = y;
 { int aw, af; bool ab, ac; if(bridge->f4c_a_info(this, &aw, &af, &ab, &ac) || bridge->aboard_member(id_n)) bridge->actor_record_xy(this, hx, hy); }   // (plan 109 §459: aboard too)
 // [U6 orig] plan 113b: a dead actor's record is on level 0xF, its X / Y masked there - 0x2C20F tests only X / Y
 const bool dead = !is_alive();
 if(dead && active) { hx = bridge->model().X(id_n); hy = bridge->model().Y(id_n); }
 U6Hit::State s; s.actor = id_n; s.x = hx; s.y = hy; s.show = show ? 1 : 0;
 uint16 cx,cy; g->get_map_window()->u6_effect_centre(cx,cy); s.cx = cx; s.cy = cy;
 if(dead && !active) s.x = cx + 0x40; // (no record: the place is not known, nothing is drawn)
 s.pending = bridge->effect_pending(); hit_read(s,this);
 HitDisplayScope scope(bridge,g->get_map_window());
 hit_trace(s,"display");
 HitDisplay cb(hx,hy); U6Hit::display(s,cb);
 if(cb.failed || bridge->effects_frame_refused() || generation != bridge->generation() || (active && !bridge->active()))
  return false; // a replaced/refused model must not be changed through this old call
 Actor *a = g->get_actor_manager()->get_actor((uint8)s.actor); // numeric slot, including reuse/zero/dead
 if(!a) return false;
 hit_read(s,a); hit_trace(s,"after-display");
 U6Hit::finish(s);
 // [U6 orig] plan 109 §392: the wake's word (ds:8C30) goes to the record - the block object's for an F4c-1 A member
 int aw = s.wrote_word ? bridge->f4c_a_word_write(a, s.word) : 0;
 if(aw < 0) return false;
 a->u6_set_status_byte(s.status);
 U6Actor *u = static_cast<U6Actor *>(a);
 u->u6_set_move_flags(s.mf);
 if(s.wrote_word && !aw) { u->u6_set_type_keep_frame(s.word & 0x3FF); u->u6_take_frame(s.word >> 10); }
 bridge->actor_hit_result(a,s.wrote_word && !aw,s.pending);
 hit_trace(s,"done");
 return true;
}

namespace {
// [U6 orig] Native compatibility domain for 1AC65: unique owned bodies and direct inventory roots. Original
// same-square insertion/allocation history is available only in the active list model. Do not delete a loaded,
// unowned large body by guessing, or delete another actor's/shared body. No Unready Use runs during a raw spill.
bool sleep_native_delete(Actor *a)
{
 Game *g=Game::get_game(); ObjManager *om=g->get_obj_manager();
 std::list<Obj *> *parts=a->get_surrounding_obj_list();
 std::vector<Obj *> body; if(parts) body.assign(parts->begin(),parts->end());
 std::set<Obj *> seen;
 int t=a->get_obj_n();
 bool large=t==0x176 || t==0x19B || t==0x19D || t>=0x1AA;
 if(large && body.empty()) return false;
 for(size_t i=0;i<body.size();++i)
 {
    Obj *o=body[i];
    if(!o || !seen.insert(o).second || !o->is_on_map() || (o->container && o->container->start())) return false;
    for(int j=0;j<0x100;++j)
    {
       Actor *other=g->get_actor_manager()->get_actor((uint8)j);
       std::list<Obj *> *p=other!=a?other->get_surrounding_obj_list():NULL;
       if(p && std::find(p->begin(),p->end(),o)!=p->end()) return false;
    }
 }
 U6LList *inv=a->get_inventory_list();
 for(U6Link *k=inv?inv->start():NULL;k;k=k->next)
 {
    Obj *o=(Obj *)k->data;
    if(!o || o->obj_n==0x4C || !seen.insert(o).second || o->get_actor_holding_obj()!=a || o->is_in_container()) return false;
 }
 for(int j=0;j<ACTOR_MAX_READIED_OBJECTS;++j)
    if(a->inventory_get_readied_object(j) && !seen.count(a->inventory_get_readied_object(j))) return false;
 a->unlink_surrounding_objects(false);
 for(size_t i=0;i<body.size();++i) { om->unlink_from_engine(body[i],false); delete_obj(body[i]); }
 while(inv && inv->start())
 {
    Obj *o=(Obj *)inv->start()->data;
    om->unlink_from_engine(o,false);
    if(inv->start() && inv->start()->data==o) return false;
    o->x=a->get_x(); o->y=a->get_y(); o->z=a->get_z(); om->add_obj(o,OBJ_ADD_TOP);
    if(o->obj_n==OBJ_U6_EGG) g->get_egg_manager()->ensure_egg(o);
    if(o->obj_n==0x165) o->frame_n=0;
    if(o->obj_n==0x177) U6Actor::u6_slime_frames();
 }
 if(!g->get_actor_manager()->u6_release_look_actor(a)) return false;
 if(t==0x177) U6Actor::u6_slime_frames();
 return true;
}

bool sleep_native_look(Actor *a, bool dismounted, int dead)
{
 Game *g=Game::get_game(); ActorManager *am=g->get_actor_manager(); ObjManager *om=g->get_obj_manager();
 U6ObjListBridge *bridge=U6ObjListBridge::get(); unsigned gen=bridge->generation();
 int id=a->get_actor_num(),t=a->get_obj_n(),index=U6CanMoveTo::type_index(t);
 int flags=U6CanMoveTo::type_flags(index),word=U6Death::death_word(t);
 if(U6Sleep::saves_word(t,dismounted)) a->u6_set_saved_word(t | (a->get_frame_n()<<10));
 if(word>=0 && !(flags&0x1000))
 {
    if(t==0x1AE)
    {
       std::list<Obj *> *parts=a->get_surrounding_obj_list();
       if(!dead) return true;
       if(!parts || parts->size()!=1) return false;
       Obj *o=parts->front();
       if(!o || o->obj_n!=0x1AE || !o->is_on_map() || (o->container && o->container->start())) return false;
       for(int j=0;j<0x100;++j)
       {
          Actor *other=am->get_actor((uint8)j);
          std::list<Obj *> *p=other!=a?other->get_surrounding_obj_list():NULL;
          if(p && std::find(p->begin(),p->end(),o)!=p->end()) return false;
       }
       a->unlink_surrounding_objects(false); om->unlink_from_engine(o,false); delete_obj(o);
    }
    static_cast<U6Actor *>(a)->u6_set_type_keep_frame(word&0x3FF);
    static_cast<U6Actor *>(a)->u6_take_frame(word>>10);
 }
 else if(dead)
 {
    if(index==0x15)
    {
       Actor *made=NULL;
       int slot=am->u6_next_free_actor(); Actor *free=slot>=0?am->get_actor((uint8)slot):NULL;
       if(free)
       {
          if(free->get_surrounding_obj_list() || (free->get_inventory_list() && free->get_inventory_list()->start())) return false;
          for(int k=0;k<ACTOR_MAX_READIED_OBJECTS;++k) if(free->inventory_get_readied_object(k)) return false;
       }
       am->create_temp_actor(0x157,0,a->get_x(),a->get_y(),g->get_player()->get_actor()->get_z(),ACTOR_ALIGNMENT_NEUTRAL,8,&made);
       if(gen!=bridge->generation()) return false;
       a=am->get_actor((uint8)id);
    }
    if(index>=0 && (flags&0x1800))
    {
       if(!sleep_native_delete(a)) return false;
       uint16 cx,cy; g->get_map_window()->u6_effect_centre(cx,cy);
       if((flags&0x1000) && U6Combat::abs16(a->get_x()-cx)<=5 && U6Combat::abs16(a->get_y()-cy)<=5)
       {
          g->get_map_window()->u6_effect_screen(1);
          if(gen!=bridge->generation()) return false;
          g->get_gui()->force_full_redraw(); bridge->effect_exchange(1);
          g->get_map_window()->u6_effect_screen(1);
          if(gen!=bridge->generation()) return false;
          a=am->get_actor((uint8)id);
       }
    }
    if(t==0x177) U6Actor::u6_slime_frames();
    // Dragon's second deletion has no new native owner/free transition; its original list/cache effects are active-only.
 }
 if(dead && ((index>=0 && (flags&0x2000)) || t==0x187 || t==0x188))
 {
    Obj *blood=new_obj(0x152,0,a->get_x(),a->get_y(),g->get_player()->get_actor()->get_z());
    blood->status|=OBJ_STATUS_TEMPORARY; blood->qty=0;
    om->add_obj(blood,OBJ_ADD_TOP); // allocation precedes random(2,0)
    blood->frame_n=U6ObjListBridge::code_rand()%3;
 }
 return true;
}
}

// [U6 orig] 0x2B5A4's look for a living actor
static bool u6_living_look(U6ObjListBridge *bridge, Actor *current, bool active, bool dismounted)
{
 if(active) bridge->sync_payload(); // script/native frame writes need not have mirrored the actor word yet
 uint16 word=active?bridge->model().objw[current->get_actor_num()]:(current->get_obj_n() | (current->get_frame_n()<<10));
 U6Sleep::Result r=U6Sleep::appearance(word,current->get_u6_saved_word(),dismounted);
 if(r.wrote_saved) current->u6_set_saved_word(r.saved);
 int aw = r.wrote_word ? bridge->f4c_a_word_write(current, r.word) : 0;
 if(aw < 0) return false;
 if(r.wrote_word && !aw)
 {
    static_cast<U6Actor *>(current)->u6_set_type_keep_frame(r.word&0x3FF);
    static_cast<U6Actor *>(current)->u6_take_frame(r.word>>10);
 }
 bridge->actor_hit_result(current,r.wrote_word && !aw,r.pending);
 return true;
}

/* [U6 orig] plan 112m: 0x27FE6's 0x2B5A4 (wt 0x91 without a bed; the sleep bit is set already) for a member that left the
 * party mounted: 0x34C80, then the sleeping look */
bool U6Actor::u6_rider_lies_down()
{
 Game *g=Game::get_game(); U6ObjListBridge *bridge=U6ObjListBridge::get();
 unsigned gen=bridge->generation(); int a=id_n;
 if(!bridge->active() || obj_n!=0x1AF || (u6_status_byte()&0x10)) return false;
 HitDisplayScope scope(bridge,g->get_map_window());
 if(!static_cast<U6UseCode *>(g->get_usecode())->u6_dismount(this)) return false;
 if(gen!=bridge->generation() || !bridge->active()) return false;
 return u6_living_look(bridge,g->get_actor_manager()->get_actor((uint8)a),true,true);
}

bool U6Actor::u6_sleep()
{
 Game *g=Game::get_game(); U6ObjListBridge *bridge=U6ObjListBridge::get();
 bool active=bridge->active(); unsigned gen=bridge->generation(); int a=id_n;
 // [U6 orig] plan 109 §392: 0x2B5A4 reads the record's word - the block object's for an F4c-1 A member (the hidden
 // actor's type is not looked at): the mounted type's dismount and the dead look are not translated there
 const bool amode = active && bridge->f4c_contained.count(a) != 0;
 if(amode)
 {
    if((bridge->model().objw[a] & 0x3FF) == 0x1AF && (u6_status_byte() & 0x10)) { bridge->f4c_a_stop("the dead look of a record of the mounted type (0x34C80)"); return false; }
    if(u6_status_byte() & 0x10) { bridge->f4c_a_stop("the dead look (0x2B5A4)"); return false; }
 }
 // [U6 orig] 21BD9 / 12F88 are real prefixes: a later support refusal does not roll asleep back.
 u6_set_status_byte(u6_status_byte()|4);
 bridge->actor_hit_result(this,false,bridge->effect_pending());
 int dead=u6_status_byte()&0x10;
 bool dismounted=false;
 HitDisplayScope scope(bridge,g->get_map_window());
 if(obj_n==0x1AF && !amode)
 {
    if(!static_cast<U6UseCode *>(g->get_usecode())->u6_dismount(this)) return false;
    dismounted=true;
 }
 else if(amode && (bridge->model().objw[a] & 0x3FF) == 0x1AF)
 {
    // [U6 orig] plan 109 §450: 0x2B5A4 -> 0x34C80 on the record (a contained object's word 0x1AF): the record's word, the
    // rear search behind its raw square, the horse made around it - the nuvie side as U6UseCode::u6_dismount's
    uint16 hx = 0, hy = 0; bool room = false, rear_missing = false;
    if(!bridge->f4c_a_dismount(this, &hx, &hy, &room, &rear_missing)) return false;
    if(rear_missing) g->get_scroll()->display_string("\nRear horse???\n");
    if(bridge->dismount_omon())                          // plan 112r: as U6UseCode::u6_dismount
    {
       if(!bridge->omon_dismount(this,&room)) return false;
       if(!room) { g->get_scroll()->display_string("\nNo room!\n"); if(!bridge->omon_unmake(bridge->omon_last)) return false; }
       if(!bridge->horse_dismount_end(this,NULL)) return false;
    }
    else if(bridge->dismount_no_slot())                  // plan 112n: as U6UseCode::u6_dismount
    {
       if(!room) g->get_scroll()->display_string("\nNo room!\n");
       if(!bridge->horse_dismount_end(this,NULL)) return false;
    }
    else {
    Actor *horse = NULL;
    g->get_actor_manager()->u6_alloc_ungated = true; // plan 109 §513 C2a-3a: the model allocated this horse already
    bool made = g->get_actor_manager()->create_temp_actor(OBJ_U6_HORSE, NO_OBJ_STATUS, room ? hx : 0, room ? hy : 0,
                    (uint8)bridge->model().level, ACTOR_ALIGNMENT_DEFAULT, 8, &horse);
    g->get_actor_manager()->u6_alloc_ungated = false;
    if(gen!=bridge->generation() || !bridge->active()) { bridge->horse_dismount_end(this,horse); return false; }
    if(!made || !horse) { bridge->hook_unsupported("dismount: no actual free actor for the constructed horse"); bridge->horse_dismount_end(this,horse); return false; }
    if(!room)
    {
       g->get_scroll()->display_string("\nNo room!\n");
       if(!g->get_actor_manager()->u6_discard_dismount_horse(horse))
         { bridge->hook_unsupported("dismount: transient horse still owns records"); bridge->horse_dismount_end(this,horse); return false; }
    }
    if(!bridge->horse_dismount_end(this,horse)) return false;
    if(room && gen==bridge->generation() && bridge->active() && !bridge->dismount_hazard(horse)) return false;
    }
    if(gen==bridge->generation() && bridge->active() && !bridge->spell_effects(3,"dismount")) return false; // 0x34E0C (plan 121)
    dismounted=true;
 }
 if(gen!=bridge->generation() || (active && !bridge->active())) return false;
 Actor *current=g->get_actor_manager()->get_actor((uint8)a);
 if(!dead) return u6_living_look(bridge,current,active,dismounted);
 if(active) return bridge->actor_sleep_look(current,dismounted,dead);
 return sleep_native_look(current,dismounted,dead);
}

/* [U6 orig] 0x3A0E7 without its text (plan 109i-43-4; plan 125: the camp and the inn): d = maximum - points, 1 -> 2; points += rand(0..d/2)
 * + d/2 up to the maximum, 16-bit words (more points than the maximum: 0x3B8F9 divides without a sign); then always the magic by
 * the record's word as it is now. The caller has called sync_payload */
bool U6Actor::u6_rest_heal()
{
    U6ObjListBridge *b = U6ObjListBridge::get();
    const int max_hp = get_maxhp();
    int d = max_hp - get_hp();
    if(d != 0)
    {
        if(d == 1)
            d = 2;
        const int half = d / 2;
        const int r = U6ObjListBridge::code_rand(), n = (uint16)(half + 1), drawn = n ? r % n : 0;
        if(getenv("U6_SELFTEST")) fprintf(stderr, "SELFTEST RHEAL %d %d %d\n", half < 0 ? half : 0, half < 0 ? 0 : half, drawn);
        const sint16 sum = (sint16)(uint16)(get_hp() + drawn + half);
        set_hp((uint8)(max_hp > sum ? sum : max_hp));
    }
    // 0x2B549: by the word as it is now (a roster pulled past the 21st slot writes over words) - not nuvie's base type
    const int wa = 0x3548 + 2 * get_actor_num();
    const uint16 t = b->active() ? (b->ds_get(wa) | b->ds_get(wa + 1) << 8) & 0x3FF : get_base_obj_n(); const uint8 intl = get_intelligence();
    set_magic((uint8)(t == 0x19A ? intl * 2 : t == 0x17A ? intl : t == 0x179 || t == 0x182 ? intl / 2 : 0));
    return d != 0;
}

/* [U6 orig] plan 109i-43-3: 0x3A690 0x2B5A4 for a non-guard - the sleeping look (U6Sleep::appearance, 17B0 = 1), a captured
 * dead member through the death look; the rest sets no asleep status and dismounted nobody (Party::can_rest) */
bool U6Actor::u6_rest_look()
{
 U6ObjListBridge *bridge=U6ObjListBridge::get();
 if(!bridge->active()) return false;
 int dead=u6_status_byte()&0x10;
 if(dead) return bridge->actor_sleep_look(this,false,dead);
 if(obj_n==0x1AF) return u6_rider_lies_down();   // (plan 113o O3: a rider a roster byte names)
 bridge->sync_payload();
 U6Sleep::Result r=U6Sleep::appearance(bridge->model().objw[id_n],get_u6_saved_word(),false);
 if(r.wrote_saved) u6_set_saved_word(r.saved);
 if(r.wrote_word)
 {
    u6_set_type_keep_frame(r.word&0x3FF);
    u6_take_frame(r.word>>10);
 }
 bridge->actor_hit_result(this,r.wrote_word,r.pending);
 return bridge->active();
}

void U6Actor::face_location(uint16 lx, uint16 ly)
{
 if(obj_n != OBJ_U6_SILVER_SERPENT //snakes cannot turn on the spot.
    && obj_n != OBJ_U6_TANGLE_VINE && obj_n != OBJ_U6_TANGLE_VINE_POD)
   Actor::face_location(lx, ly);

 return;
}

void U6Actor::clear()
{
 U6ObjListBridge::get()->note_actor_lifetime(id_n);
 if(has_surrounding_objs())
  {
   remove_surrounding_objs_from_map();
   clear_surrounding_objs_list(REMOVE_SURROUNDING_OBJS);
  }

 Actor::clear();

 return;
}



/* [U6 orig] the shadow list model (plan 28 2a-3a) relocates the actor's record (0x1B26F with its body helpers)
 * after every successful move; lifting and re-adding the own body objects inside the move is expected */
bool U6Actor::move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags)
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 unsigned generation = bridge->generation();
 bool active = bridge->active();
 MapCoord old_pos = get_location();
 Player *player = Game::get_game()->get_player();
 bridge->body_sync(this); // plan 112k: a part in a written-out block stays where it is
 u6_serpent_framed = false; // set again by the bridge when it puts 0x1A17E's frames on this step (plan 102d)
 u6_door_step = false;
 bridge->txn_begin(U6OL_MOVE, this);
 bool ret = u6_move_inner(new_x, new_y, new_z, flags);
 if(generation != bridge->generation()) return ret; // reset already discarded this generation's transaction
 bridge->txn_end();
 if(active && !bridge->active()) return ret;
 if(ret)
   {
    bool shadowed = bridge->active();
    bridge->actor_moved(this, u6_door_step, (flags & ACTOR_U6_RELOCATE) != 0);
    if(generation != bridge->generation() || (active && !bridge->active())) return ret;
    // Preserve 109b's pending door/facing order; a refused active relocation never falls through to native doors.
    if(u6_door_step && shadowed && !bridge->door_stepped())
      {
       u6_door_helper(u6_door_old_x, u6_door_old_y, new_z, true);
       u6_door_helper(new_x, new_y, new_z, false);
      }
    // [U6 orig] 1B578: body/record relocation is complete before MF/tile damage.
    // Hit/death may change the numeric slot/type/bodies, so no old move/body transaction remains open here.
    // [U6 orig] plan 109i-13: after the model's ordinary relocation of this actor, 0x12F9B as the original picks the
    // hazard (vehicle types, flying, MF8, level, cache window, terrain first, the first damaging record other than
    // this actor - shown before 0x12CCD); other moves (no shadow, aboard / mount / leave exceptions) keep Lua's
    if(bridge->step_damage_suppressed())
      ;                                                  // [U6 orig] ds:06E6 = 0: no 0x12F9B (plan 109i-15)
    else if(bridge->active() && bridge->moved_step_actor() == (int)id_n)
      {
       if(flags & ACTOR_U6_RELOCATE) bridge->selftest_player_phase("hazard-before");
       if(!bridge->step_hazard(this, (flags & ACTOR_U6_RELOCATE) != 0))
       {
        if((flags & ACTOR_U6_RELOCATE) && generation == bridge->generation() && bridge->active())
          bridge->hook_unsupported("Player step damage refused");
        return ret;
       }
       if(flags & ACTOR_U6_RELOCATE) bridge->selftest_player_phase("hazard-after");
      }
    else if(!Game::get_game()->get_script()->call_actor_map_dmg(this, get_location())) return ret;
    if(generation != bridge->generation() || (active && !bridge->active())) return ret;
   }
   // temp. fix; this too should be done with UseCode (and don't move the mirror)
   // (plan 109 §490, codex: a cut record's refused relocation - 0x1B392-0x1B399 return before any write - changes no mirror)
   if(!(active && (flags & ACTOR_U6_RELOCATE)) && old_pos.y > 0 && new_y > 0
      && !(relocation_refused && active && bridge->cut_no_pred(this)))
   {
     Obj *old_mirror = obj_manager->get_obj_of_type_from_location(OBJ_U6_MIRROR,old_pos.x,old_pos.y-1,old_pos.z);
     Obj *mirror = obj_manager->get_obj_of_type_from_location(OBJ_U6_MIRROR,new_x,new_y-1,new_z);
     if(old_mirror && old_mirror->frame_n != 2) old_mirror->frame_n = 0;
     if(mirror && mirror->frame_n != 2)     mirror->frame_n = 1;
   }

   // Cyclops: shake ground if player is near. [U6 orig] with the shadow list the shake comes from the facing
   // (0x263D4's ds:033C, U6Actor::u6_face; plan 102c)
   if(actor_type->base_obj_n == OBJ_U6_CYCLOPS && is_nearby(player->get_actor()) && !U6ObjListBridge::get()->active())
   {
     Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_EARTH_QUAKE);
     new QuakeEffect(1, 200, player->get_actor());
   }

 return ret;
}

bool U6Actor::u6_move_inner(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags)
{
 bool player_relocate = U6ObjListBridge::get()->active() && (flags & ACTOR_U6_RELOCATE);
 assert(new_z < 6 || U6ObjListBridge::get()->movement_level(this, new_z) == 0xFFFF
        || (player_relocate && new_z == (U6ObjListBridge::get()->model().level & 15)));

// bool force_move = flags & ACTOR_FORCE_MOVE;
 bool ret;
 sint16 rel_x, rel_y;
 //MsgScroll *scroll = Game::get_game()->get_scroll();
 Player *player = Game::get_game()->get_player();
 //Party *party = player->get_party();
 MapCoord old_pos = get_location();

 relocation_refused = false;
 // 1B29C refuses the amulet before any map/body mutation. Player already ran
 // 25D7F; this scope must not run it again or invoke a native passcode.
 if(player_relocate && obj_n == OBJ_U6_AMULET_OF_SUBMISSION)
 {
   relocation_refused = true;
   return false;
 }
 // [U6 orig] plan 109 §493: the player's step 0x2787E tests its 0x1B26F (2787E.c:151-156): a record without a list
 // predecessor (record 0 aboard after the free-L cache rebuild) returns -1 before any write - the centre goes back, the
 // view is refreshed and "Object mismatch" (ds:1957) is printed (Player::moveRelative's refused-relocation branch)
 if(player_relocate && U6ObjListBridge::get()->record_no_pred((int)id_n))
 {
   if(getenv("U6_OBJLIST_TRACE"))
     fprintf(stderr, "U6OBJLIST player relocation of record %d refused: no list predecessor (0x1B26F -1)\n", id_n);
   relocation_refused = true;
   return false;
 }
 // [U6 orig] plan 109 §409: a map actor record cut out of the main list (free L F4a) that the predecessor search 0x1AB25
 // cannot reach - 0x1B26F returns -1 with nothing written (0x1B392-0x1B399). The AI step wrappers 0x29046 / 0x291E0 do not
 // test that (0x290F6 / 0x292D9: the next instruction loads ds:4D4C): the record stays, the step counts - direction
 // bits, facing 0x263D4, movement points (Lua actor_move, as for a refused serpent). After can_move_to as there. One
 // square, no body parts; plan 109 §454: the wrapper's 0x27D71(1) / (0) both act on the old square (the door opened is
 // closed again; 0x116 / 0x118 run twice) - the bridge's door_apply (0x291E0's orthogonal probe stays nuvie's own)
 // [U6 orig] plan 109 §490: a forced relocation (the Move command 0x3151B's 0x1B26F at 3151B.c:105, a script's
 // Actor.move, a gathering's force) of such a record fails the same way and is not tested by its callers - the record
 // stays, no step side effects (a relocation, not a step). A body that is not all cut too: the typed stop
 if(!player_relocate && (flags & ACTOR_FORCE_MOVE) && U6ObjListBridge::get()->cut_no_pred(this))
 {
   if(has_surrounding_objs() && !U6ObjListBridge::get()->cut_body_all_cut(this))
   {
     U6ObjListBridge::get()->cut_step_stop(this, new_x, new_y, new_z);
     return false;
   }
   if(getenv("U6_OBJLIST_TRACE"))
     fprintf(stderr, "U6OBJLIST free L: cut actor record %d has no list predecessor - its forced relocation to %d,%d,%d fails in 0x1B26F, it stays at %d,%d\n", id_n, new_x, new_y, new_z, x, y);
   relocation_refused = true;
   return false;
 }
 if(!player_relocate && !(flags & ACTOR_FORCE_MOVE) && U6ObjListBridge::get()->cut_no_pred(this)
    && check_move(new_x, new_y, new_z, flags & ACTOR_IGNORE_DANGER))
 {
   const bool one_square = new_z == z && abs((sint16)new_x - (sint16)x) <= 1 && abs((sint16)new_y - (sint16)y) <= 1;
   bool plain = !has_surrounding_objs() && obj_n < 0x1AA && obj_n != 0x19B && obj_n != 0x19C && obj_n != OBJ_U6_SILVER_SERPENT && one_square;
   // [U6 orig] plan 109 §489: a two-tile creature whose rear records are cut and unreachable too - 0x1B26F fails for the
   // head (the record stays), the step counts; the facing 0x263D4 then runs on the model (actor_face): when 0x19613 finds
   // no other half its self move fails before any write too (0x1B392-0x1B399, codex)
   if(!plain && one_square && U6ObjListBridge::get()->cut_body_all_cut(this))
     plain = true;
   if(!plain)
   {
     U6ObjListBridge::get()->cut_step_stop(this, new_x, new_y, new_z);
     return false;
   }
   if(!U6ObjListBridge::get()->cut_step_doors(this))
     return false;
   if(getenv("U6_OBJLIST_TRACE"))
     fprintf(stderr, "U6OBJLIST free L: cut actor record %d has no list predecessor - its step to %d,%d fails in 0x1B26F, the record stays at %d,%d (the step counts)\n", id_n, new_x, new_y, x, y);
   relocation_refused = true;
   set_error(ACTOR_BLOCKED_BY_OBJECT);
   return false;
 }
 bool u6_bodies_left = false;
 if(obj_n == OBJ_U6_SILVER_SERPENT && !(flags & ACTOR_FORCE_MOVE))
 {
   // [U6 orig] can_move_to sees the serpent's own body (its first segment has quality head+1 and blocks),
   // [U6 orig] so test before the body is lifted off the map; the actors are checked later as usual.
   if(!player_relocate && !check_move(new_x, new_y, new_z, (flags & ACTOR_IGNORE_DANGER) | ACTOR_IGNORE_OTHERS))
   {
     set_error(ACTOR_BLOCKED_BY_OBJECT);
     return false;
   }
   // [U6 orig] relocation 0x1B26F:20-31 refuses a serpent unless the step is one square orthogonally and
   // [U6 orig] (old - new) is not the head frame's direction vector (ds:1A2/1AA, i.e. not straight backwards).
   // [U6 orig] The AI step wrapper 0x29046 ignores the refusal and counts the attempt (Lua actor_move).
   sint16 dx = (sint16)x - (sint16)new_x, dy = (sint16)y - (sint16)new_y;
   static const sint8 vx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, vy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
   bool ok = (dx == 0 || dy == 0) && (dx != 0 || dy != 0) && abs(dx) <= 1 && abs(dy) <= 1
             && !(frame_n < 8 && dx == vx[frame_n] && dy == vy[frame_n]); // head frames are 0/2/4/6
   if(!ok)
   {
     // [U6 orig] 0x29046 finishes can_move_to (actors included) before the relocation: an actor on the square
     // [U6 orig] blocks the step, which is then not counted (plan 102d)
     if(!player_relocate && !check_move(new_x, new_y, new_z, flags & ACTOR_IGNORE_DANGER))
     {
       set_error(ACTOR_BLOCKED_BY_ACTOR);
       return false;
     }
     relocation_refused = true;
     set_error(ACTOR_BLOCKED_BY_OBJECT);
     return false;
   }
 }

 // [U6 orig] plan 109i-42 §70: the step's 0x1A62D carries the first back of the head's type behind it - a back nobody
 // rides can be that one (a conversation horse for a rider): this rider takes it before its back object moves
 if(obj_n == OBJ_U6_HORSE_WITH_RIDER)
   U6ObjListBridge::get()->rear_step(this, new_z);

 if(has_surrounding_objs())
   remove_surrounding_objs_from_map();

 rel_x = new_x - x;
 rel_y = new_y - y;

 // [U6 orig] doors are not opened by bumping into them: can_move_to lets door-handling types (flag 0x4000,
 // [U6 orig] not in the party) through closed doors and u6_door_helper opens/closes them around the step.
 flags &= ~ACTOR_OPEN_DOORS;
 ret = Actor::move(new_x,new_y,new_z,flags);

 if(ret == false && u6_move_reason == U6CanMoveTo::R_QUEST && player->get_actor() == this)
 {
   // [U6 orig] 0x25F42: the barrier message (3D32:0382) when the player is turned back
   Obj *barrier = obj_manager->get_obj_of_type_from_location(OBJ_U6_QUEST_GATE, new_x, new_y, new_z);
   if(barrier && usecode)
     usecode->pass_obj(barrier, this, new_x, new_y);
 }

 if(ret == true)
 {
   if(!player_relocate && !(flags & ACTOR_FORCE_MOVE) && old_pos.z == new_z && abs(rel_x) <= 1 && abs(rel_y) <= 1)
   {
     u6_door_step = true;
     u6_door_old_x = old_pos.x; u6_door_old_y = old_pos.y;
     if(!U6ObjListBridge::get()->active())          // [U6 orig] with the shadow list: the bridge's 0x27D71 (plan 109b)
       {
        u6_door_helper(old_pos.x, old_pos.y, old_pos.z, true);
        u6_door_helper(new_x, new_y, new_z, false);
       }
   }
   // [U6 orig] 0x1A62D / 0x1A17E look for the body records on the head's NEW level at the old coordinates
   // [U6 orig] (checked in Unicorn: a cow and a dragon moved to level 1 leave every body record on level 0), so a
   // level change leaves the body behind, no longer moved with the head
   if(has_surrounding_objs() && old_pos.z != new_z)
     u6_bodies_left = true;
   else if(has_surrounding_objs())
     move_surrounding_objs_relative(rel_x, rel_y);
   
   Obj *obj = obj_manager->get_obj(new_x,new_y,new_z,false); // Ouch, we get obj in Actor::move() too :(
   if(obj && !player_relocate)
   {
     if(actor_type->can_sit)
       sit_on_chair(obj); // make the Actor sit if they are on top of a chair.
   }

   // [U6 orig] 0x1B589: movement flag 8 off - not with ds:06E6 = 0 (a schedule teleport, plan 109i-15)
   if(!U6ObjListBridge::get()->step_damage_suppressed())
     set_hit_flag(false);
  }



 if(has_surrounding_objs()) //add our surrounding objects back onto the map.
   add_surrounding_objs_to_map();
 if(u6_bodies_left)
   {
    unlink_surrounding_objects(false); // they stay where they were, as ordinary map objects
    u6_bodies_left = false;
   }

 return ret;
}

namespace {
// tile flag access for U6CanMoveTo (original tile numbers, flags as loaded from tileflag)
struct NuvieU6Tiles : public U6CanMoveTo::Tiles
{
    TileManager *tm; ObjManager *om;
    NuvieU6Tiles() : tm(Game::get_game()->get_tile_manager()), om(Game::get_game()->get_obj_manager()) {}
    uint8_t flags1(uint16_t t) { return tm->get_original_tile(t)->flags1; }
    uint8_t flags2(uint16_t t) { return tm->get_original_tile(t)->flags2; }
    uint8_t flags3(uint16_t t) { return tm->get_original_tile(t)->flags3; }
    uint16_t obj_tile(uint16_t obj_n, uint8_t frame_n) { return om->get_obj_tile_num(obj_n) + frame_n; }
};

U6CanMoveTo::Mover u6_mover_record(Actor *a)
{
    // nuvie keeps no quality byte for actor records; 0 (it only matters for silver serpent segments,
    // and a serpent's own segments are off the map while it moves - U6Actor::move)
    U6CanMoveTo::Mover m = { a->get_actor_num(), a->get_obj_n(), (uint8_t)a->get_frame_n(),
                             (int16_t)a->get_x(), (int16_t)a->get_y(), a->get_status_flags(), 0 };
    return m;
}

/* [U6 orig] plan 109i-42 §42: 0x25DD5..0x25DE2 - the party member that blocks a party mover (0x261DD) is the selected
 * actor roster[ds:2C54] (nuvie's player actor; actor 0 in a vehicle), not the first mobile member */
int u6_leader_record()
{
    Player *player = Game::get_game()->get_player();
    Actor *selected = player ? player->get_actor() : NULL;
    return selected ? selected->get_actor_num() : -1;
}
}

namespace {
/* destination, map tile, leader, quest flag and the records on the four anchors (see check_move) */
bool u6_fill_query(U6CanMoveTo::Query &q, uint16 new_x, uint16 new_y, uint16 new_z, Actor *self, Obj *self_obj, bool others)
{
 Game *game = Game::get_game();
 ObjManager *om = game->get_obj_manager();
 q.x = (int16_t)new_x; q.y = (int16_t)new_y;
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 if(bridge->active()) q.map_tile = bridge->terrain_tile(bridge->model(), new_z, new_y, new_x);
 else
 {
   Tile *terrain = game->get_game_map()->get_tile(new_x, new_y, new_z, true);
   if(!terrain) return false;
   q.map_tile = terrain->tile_num;
 }
 // 19C1A packs the word layer in its iterator key; terrain keeps the entire word.
 uint16 record_z = new_z == 0xFFFF ? 0xF : new_z;
 q.leader = u6_leader_record();
 q.quest = game->get_player()->get_quest_flag() != 0;
 const sint8 ax[4] = {0, 1, 0, 1}, ay[4] = {0, 0, 1, 1};
 for(uint8 a = 0; a < 4; a++)
 {
   uint16 x2 = WRAPPED_COORD(new_x + ax[a], new_z), y2 = WRAPPED_COORD(new_y + ay[a], new_z);
   if(others)
   {
     // every actor record on that square; hidden ones (dead, aboard a vehicle) are not on the
     // original map list (status 0x18 / moved off), so skip them
     ActorManager *am = game->get_actor_manager();
     for(uint16 i = 0; i < ACTORMANAGER_MAX_ACTORS; i++)
     {
       Actor *other = am->get_actor((uint8)i);
       if(other == NULL || other == self || !other->is_visible() || other->get_obj_n() == 0)
         continue;
       if(other->get_x() != x2 || other->get_y() != y2 || other->get_z() != record_z)
         continue;
       U6CanMoveTo::Item it = { other->get_actor_num(), other->get_obj_n(), (uint8_t)other->get_frame_n(), a,
                                other->get_status_flags(), other->get_movement_flags(), 0 };
       q.items.push_back(it);
     }
   }
   U6LList *list = om->get_obj_list(x2, y2, record_z);
   if(list)
     for(U6Link *link = list->end(); link != NULL; link = link->prev)
     {
       Obj *o = (Obj *)link->data;
       if(o == self_obj)
         continue;
       U6CanMoveTo::Item it = { 0x100, o->obj_n, o->frame_n, a, 0, 0, o->quality };
       q.items.push_back(it);
     }
 }
 return true;
}
}

/* [U6 orig] can_move_to 0x25D7F with any record as the mover, for the egg placement 0x2B2CC (U6EggHatch):
 * a hatched actor, or a hatched object (o, record >= 0x100: default type flags 0x6000). The original reads
 * the global 3F004 (avoid danger) left by whatever moved last. The default keeps "avoid" (plan 28 §10.7) for the other
 * callers; the egg placement passes the original's 0 - only the walks 0x29046 / 0x291E0 set 3F004 and both clear it
 * before they return (plan 109i-42 §114-j). swap_ok (plan 128): ds:17B2, 1 but while a walk runs - the Move command's: a member
 * goes over another one who is awake and not the leader. A thing's status byte is the one at ds:9FAB + its record. */
bool U6Actor::u6_can_place(Actor *a, Obj *o, uint16 x, uint16 y, uint8 z, bool avoid_danger, bool swap_ok)
{
 NuvieU6Tiles tiles;
 U6CanMoveTo::Query q;
 if(a)
   q.mover = u6_mover_record(a);
 else
 {
   // [U6 orig] 0x25F21 skips only the mover's own record (cmp si,[bp+0xA]); u6_fill_query leaves o out by pointer
   // and gives every map object idx 0x100, so the mover needs an idx no item has (any >= 0x100 keeps the
   // m.idx < 0x100 door rule false). With 0x100 here every map object was skipped and none blocked a pushed or
   // dropped object (plan 28 21.7 row 11).
   U6CanMoveTo::Mover m = { 0x7FFF, o->obj_n, o->frame_n, (int16_t)o->x, (int16_t)o->y, 0, o->quality };
   U6ObjListBridge *b = U6ObjListBridge::get();
   const int r = swap_ok && b->active() ? b->obj_record(o) : -1;
   if(r >= 0x100)
     m.status = b->ds_get(0x9FAB + r);
   q.mover = m;
 }
 q.avoid_danger = avoid_danger;
 q.swap_ok = swap_ok;
 if(!u6_fill_query(q, x, y, z, a, o, true)) return false;
 return U6CanMoveTo::can_move_to(tiles, q).result != 0;
}

/* [U6 orig] can_move_to 0x25D7F for the resurrection's square search 0x22B80 (plan 103c): the mover, the leader and the
 * records come from the shadow model (an actor raised earlier in the same routine is not alive in nuvie yet); the map
 * tile of ds:2C5A's level, avoid / swap as u6_can_place (the original leaves the globals of the last mover) unless
 * the caller gives ds:17B4 / ds:17B2 (plan 107c). */
bool U6Actor::u6_can_move_items(const U6CanMoveTo::Mover &mover, int leader, uint16 x, uint16 y, uint16 z,
                                const std::vector<U6CanMoveTo::Item> &items, bool avoid_danger, bool swap_ok, bool *danger, int terrain, bool *walked)
{
 NuvieU6Tiles tiles;
 U6CanMoveTo::Query q;
 Game *game = Game::get_game();
 q.mover = mover;
 q.x = (int16_t)x; q.y = (int16_t)y;
 if(terrain >= 0) q.map_tile = uint16(terrain);
 else
 {
   Tile *tile = game->get_game_map()->get_tile(x, y, z, true);
   if(!tile) { if(danger) *danger=false; return false; }
   q.map_tile = tile->tile_num;
 }
 q.leader = leader;
 q.quest = game->get_player()->get_quest_flag() != 0;
 q.avoid_danger = avoid_danger;                       // ds:17B4 (plan 107c: the gathering sets it)
 q.swap_ok = swap_ok;                                 // ds:17B2
 q.items = items;
 U6CanMoveTo::Result res = U6CanMoveTo::can_move_to(tiles, q);
 if(danger)
   *danger = res.danger;                              // ds:17A9 (plan 107c-2: the formation's danger test)
 if(walked)
    *walked = res.reason == U6CanMoveTo::R_END;         // (plan 112q: no record on the way ended it)
 return res.result != 0;
}

/* [U6 orig] plan 126: 0x28F67 - 5 and the impedance (tile flags >> 4, unless the tile blocks) of the terrain and of every record
 * over the actor's square, his own and the wide ones of the squares beside it included */
int U6Actor::u6_walk_cost()
{
 NuvieU6Tiles tiles;
 U6CanMoveTo::Query q;
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 uint16 level = bridge->movement_level(this, z);
 if(!u6_fill_query(q, x, y, level, NULL, NULL, true)) return 5;
 if(bridge->active())
   {
    std::vector<U6CanMoveTo::Item> items;
    if(bridge->model_items(items, x, y, level, true)) q.items = items;
   }
 uint8_t f = tiles.flags1(q.map_tile);
 int cost = 5 + ((f & 2) ? 0 : f >> 4);
 for(size_t i = 0; i < q.items.size(); i++)
   {
    f = tiles.flags1(tiles.obj_tile(q.items[i].obj_n, q.items[i].frame_n));
    if(!(f & 2)) cost += f >> 4;
   }
 return cost;
}

/* [U6 orig] can_move_to 0x25D7F (pathfinder/U6CanMoveTo.h, docs/plan/26): the map tile, then every record
 * on the destination in the original list order - actors first (approximation: the original puts the
 * record moved last first, and an actor standing there has usually just moved), then the objects from
 * the end of nuvie's list (= moved last first, then load order), then double-width/-height/2x2 objects
 * anchored east, south and south-east. Type flags come from the original table (flying, water,
 * ethereal, door handling), not from nuvie's movetype. avoid_danger = !IGNORE_DANGER (global 3F004),
 * swap_ok = IGNORE_PARTY_MEMBERS (global 3F002), IGNORE_OTHERS leaves the actors out (nuvie checks them
 * afterwards with can_be_passed). */
bool U6Actor::check_move(uint16 new_x, uint16 new_y, uint8 new_z, ActorMoveFlags flags)
{
 u6_move_reason = U6CanMoveTo::R_END;
 // [U6 orig] no type is refused outright: the tangle vine pod (0x16D, flags 0x0031) walks like anyone else when
 // [U6 orig] its egg gave it a moving worktype. The silver serpent's step limits are not part of this test
 // [U6 orig] either - they belong to the relocation routine (U6Actor::move, 0x1B26F).

 NuvieU6Tiles tiles;
 U6CanMoveTo::Query q;
 q.mover = u6_mover_record(this);
 q.avoid_danger = !(flags & ACTOR_IGNORE_DANGER);
 q.swap_ok = (flags & ACTOR_IGNORE_PARTY_MEMBERS) != 0;
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 uint16 level = bridge->movement_level(this, new_z);
 if(!u6_fill_query(q, new_x, new_y, level, this, NULL, !(flags & ACTOR_IGNORE_OTHERS))) return false;
 U6CanMoveTo::Result r = U6CanMoveTo::can_move_to(tiles, q);
 u6_move_reason = r.reason;
 // [U6 orig] shadow list model (plan 28 2a-3b, observe-only): the same test with the records in the original
 // list order (own body records included, as in the original), counted when the answer differs
 if(bridge->active())
   {
    U6CanMoveTo::Query q2 = q;
    q2.items.clear();
    if(bridge->model_items(q2.items, new_x, new_y, level, !(flags & ACTOR_IGNORE_OTHERS)))
      {
       U6CanMoveTo::Result r2 = U6CanMoveTo::can_move_to(tiles, q2);
       bridge->note_query(r.result != 0, r2.result != 0, new_x, new_y, level, id_n);
       if((r.result != 0) != (r2.result != 0) && bridge->query_diffs <= 6 && getenv("U6_OBJLIST_TRACE"))
         {
          fprintf(stderr, "U6OBJLIST   mover %x frame %d flags %x | nuvie reason %d item %d:", obj_n, frame_n, (int)flags, r.reason, r.item);
          for(size_t i = 0; i < q.items.size(); i++) fprintf(stderr, " [%d a%d %x f%d]", q.items[i].idx, q.items[i].anchor, q.items[i].obj_n, q.items[i].frame_n);
          fprintf(stderr, "\nU6OBJLIST   model reason %d item %d:", r2.reason, r2.item);
          for(size_t i = 0; i < q2.items.size(); i++) fprintf(stderr, " [%d a%d %x f%d]", q2.items[i].idx, q2.items[i].anchor, q2.items[i].obj_n, q2.items[i].frame_n);
          fprintf(stderr, "\n");
         }
      }
   }
 return r.result != 0;
}


/* [U6 orig] plan 131 U9: 0x25D7F with every record on the square and on the three whose records reach over it, the men included:
 * a wide man (a winged gargoyle, 0x16A) keeps others off his second square too. In the original list order, whose first
 * way through ends the test; nuvie's own order when the model does not tell, or while the mover's body things are lifted off
 * the map (U6Actor::move). leader: another one than the selected member (the formation's anchor). */
bool U6Actor::u6_can_step(uint16 new_x, uint16 new_y, uint16 new_z, ActorMoveFlags flags, int leader)
{
 bool model = false;
 flags &= ACTOR_IGNORE_DANGER | ACTOR_IGNORE_PARTY_MEMBERS;
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 const uint8 reason = u6_move_reason;
 NuvieU6Tiles tiles;
 U6CanMoveTo::Query q;
 q.mover = u6_mover_record(this);
 q.avoid_danger = !(flags & ACTOR_IGNORE_DANGER);
 q.swap_ok = (flags & ACTOR_IGNORE_PARTY_MEMBERS) != 0;
 uint16 level = bridge->movement_level(this, new_z);
 if(!u6_fill_query(q, new_x, new_y, level, this, NULL, true)) return false;
 if(leader != -2) q.leader = leader;
 if(bridge->active() && !has_surrounding_objs())
   {
    std::vector<U6CanMoveTo::Item> items;
    if(bridge->model_items(items, new_x, new_y, level, true)) { q.items.swap(items); model = true; }
   }
 bool ok = U6CanMoveTo::can_move_to(tiles, q).result != 0;
 if(ok && !model)                                      // (nuvie's own list leaves the hidden out, the invisible with them)
   {
    Actor *other = map->get_actor(new_x, new_y, new_z, false);
    if(other && other != this && !other->is_visible() && !other->is_in_party() && !other->can_be_passed(this)) ok = false;
   }
 u6_move_reason = reason;                              // (the quest barrier's message is the first test's: U6Actor::move)
 return ok;
}


// attempt to sit if obj is a chair.

bool U6Actor::sit_on_chair(Obj *obj)
{
   if(actor_type->can_sit && obj)
     {
         if(obj->obj_n == OBJ_U6_CHAIR)  // make the actor sit on a chair.
           {
            if(obj_n == OBJ_U6_MUSICIAN_PLAYING)
                frame_n = (obj->frame_n * 2);
            else
                frame_n = (obj->frame_n * 4) + 3;
            direction = obj->frame_n;
            can_move = false;
            return true;
           }
     
         //make actor sit on LB's throne.
         if(obj->obj_n == OBJ_U6_THRONE  && obj->x != x) //throne is a double width obj. We only sit on the left tile.
           {
            frame_n = 8 + 3; //sitting facing south.
            direction = NUVIE_DIR_S;
            can_move = false;
            return true;
           }
     }

 return false;
}

/* [U6 orig] 0x1D766 (plan 28 24): the slot class comes from the object's tile, basetile[type] + frame; the hands
 * (classes 2 and 5) are filled first-free by add_readied_object, class 8 (two-handed) uses both. The table
 * readiable_objects (U6ActorTypes.h, now unused; combat values come from u6combat_objects) differed in six types
 * (0x1A belt: neck; 0x73, 0x74, 0x8D: a hand; 0xCB, 0xCC: none). Used by every readying path (Ready, loading, Lua,
 * the doll). */
uint8 U6Actor::get_object_readiable_location(Obj *obj)
{
 switch(U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n))
   {
    case 0 : return ACTOR_HEAD;
    case 1 : return ACTOR_NECK;
    case 2 :
    case 5 : return ACTOR_ARM;
    case 4 : return ACTOR_BODY;
    case 7 : return ACTOR_FOOT;
    case 8 : return ACTOR_ARM_2; // two-handed
    case 9 : return ACTOR_HAND;
    default : return ACTOR_NOT_READIABLE;
   }
}

/* [U6 orig] plan 109i-42 §153: 0x1E272 -> 0x1DA30 for this actor - the readied direct inventory objects in list (chain)
 * order fill the slots by U6ObjList::rebuild_slots; the cache index maps to nuvie's location (0 HEAD, 1 NECK, 2 ARM,
 * 3 HAND, 4 BODY, 5 ARM_2, 6 HAND_2, 7 FOOT). A two-handed object (class 8), or slot 5 marked with 1 under another, is
 * ARM double_handed. Objects without a slot stay readied (OBJ_LOC_READIED). No readycode runs (the original only
 * redraws); readied_armor_class follows the slots. */
void U6Actor::rebuild_readied_slots()
{
 static const uint8 loc[8] = { ACTOR_HEAD, ACTOR_NECK, ACTOR_ARM, ACTOR_HAND, ACTOR_BODY, ACTOR_ARM_2, ACTOR_HAND_2, ACTOR_FOOT };
 std::vector<std::pair<int, int> > items;
 std::vector<Obj *> objs;
 U6LList *inv = obj_manager->actor_has_inventory(id_n) ? get_inventory_list() : NULL;
 for(U6Link *link = inv ? inv->start() : NULL; link != NULL; link = link->next)
   {
    Obj *o = (Obj *)link->data;
    if(!o->is_readied())
      continue;
    items.push_back(std::make_pair((int)objs.size() + 2, (int)(obj_manager->get_obj_tile_num(o->obj_n) + o->frame_n)));
    objs.push_back(o);
   }
 int cache[8];
 U6ObjList::rebuild_slots(items, cache);
 for(int k = 0; k < ACTOR_MAX_READIED_OBJECTS; k++)
   {
    delete readied_objects[k];
    readied_objects[k] = NULL;
   }
 readied_armor_class = 0;
 for(int s = 0; s < 8; s++)
   {
    if(cache[s] < 2)
      continue;
    Obj *o = objs[cache[s] - 2];
    ReadiedObj *r = new ReadiedObj;
    r->obj = o;
    r->combat_type = get_object_combat_type(o->obj_n);
    r->double_handed = U6ObjList::slot_of_tile(obj_manager->get_obj_tile_num(o->obj_n) + o->frame_n) == 8;
    readied_objects[loc[s]] = r;
    if(r->combat_type)
      readied_armor_class += r->combat_type->defence;
   }
 if(cache[5] == 1 && readied_objects[ACTOR_ARM])
   readied_objects[ACTOR_ARM]->double_handed = true;     // the other hand marked as taken (E6EE = 1)
 if(getenv("U6_OBJLIST_TRACE"))
   {
    fprintf(stderr, "U6OBJLIST readied slots rebuilt: actor %d", id_n);
    for(int k = 0; k < 8; k++)
      fprintf(stderr, " %d", cache[k] >= 2 ? (int)U6ObjListBridge::get()->obj_record(objs[cache[k] - 2]) : cache[k] - 1);
    fprintf(stderr, "\n");
   }
}

// [U6 orig] 1AC65/1B59D give readied children state18. Check the native slot representation without changing it.
bool U6Actor::u6_can_ready_spill(Obj *source, const std::vector<Obj *> &children)
{
 if(has_slotless_readied())
   return false;                                         // plan 109i-42 §153: a hidden one would take the freed slot
 Obj *slots[ACTOR_MAX_READIED_OBJECTS];
 int removed=-1, count=0;
 for(int i=0;i<ACTOR_MAX_READIED_OBJECTS;++i)
 {
  slots[i]=inventory_get_readied_object(i);
  if(slots[i] && slots[i]==source) { removed=i; ++count; }
 }
 if(count!=1) return false;
 bool two_handed=is_double_handed_obj_readied();
 slots[removed]=NULL;
 if(removed==ACTOR_ARM)
 {
  slots[ACTOR_ARM]=slots[ACTOR_ARM_2]; slots[ACTOR_ARM_2]=NULL; two_handed=false;
 }
 else if(removed==ACTOR_HAND)
 {
  slots[ACTOR_HAND]=slots[ACTOR_HAND_2]; slots[ACTOR_HAND_2]=NULL;
 }
 std::set<Obj *> seen;
 for(size_t i=0;i<children.size();++i)
 {
  Obj *o=children[i];
  if(!o || o==source || !seen.insert(o).second) return false;
  uint8 location=get_object_readiable_location(o);
  bool double_handed=false;
  switch(location)
  {
   case ACTOR_ARM:
    if(slots[ACTOR_ARM]) { if(two_handed) return false; location=ACTOR_ARM_2; }
    break;
   case ACTOR_ARM_2:
    if(slots[ACTOR_ARM] || slots[ACTOR_ARM_2]) return false;
    location=ACTOR_ARM; double_handed=true;
    break;
   case ACTOR_HAND:
    if(slots[ACTOR_HAND]) location=ACTOR_HAND_2;
    break;
  }
  if(location>=ACTOR_MAX_READIED_OBJECTS || slots[location]) return false;
  slots[location]=o;
  if(location==ACTOR_ARM) two_handed=double_handed;
 }
 return true;
}

const CombatType *U6Actor::get_object_combat_type(uint16 obj_n)
{
 uint16 i;

 for(i=0;u6combat_objects[i].obj_n != OBJ_U6_NOTHING;i++)
   {
    if(obj_n == u6combat_objects[i].obj_n)
      return &u6combat_objects[i];
   }

 return NULL;
}

const CombatType *U6Actor::get_hand_combat_type()
{
	if(obj_n == OBJ_U6_SHIP)
		return &u6combat_ship_cannon;

	return &u6combat_hand;
}

bool U6Actor::weapon_can_hit(const CombatType *weapon, Actor *target, uint16 *hit_x, uint16 *hit_y)
{
	if(Actor::weapon_can_hit(weapon, target->get_x(), target->get_y()))
	{
		*hit_x = target->get_x();
		*hit_y = target->get_y();
		return true;
	}

	std::list<Obj *> *surrounding_objs = target->get_surrounding_obj_list();

	if(surrounding_objs)
	{
		std::list<Obj *>::iterator obj_iter;
		for(obj_iter = surrounding_objs->begin(); obj_iter != surrounding_objs->end(); obj_iter++)
		{
			Obj *obj = *obj_iter;
			if(Actor::weapon_can_hit(weapon, obj->x, obj->y))
			{
				*hit_x = obj->x;
				*hit_y = obj->y;
				return true;
			}
		}
	}

	uint16 target_x = target->get_x();
	uint16 target_y = target->get_y();

	Tile *tile = target->get_tile();
	if(tile->dbl_width && tile->dbl_height)
	{
		if(Actor::weapon_can_hit(weapon, target_x-1, target_y-1))
		{
			*hit_x = target_x-1;
			*hit_y = target_y-1;
			return true;
		}
	}
	if(tile->dbl_width)
	{
		if(Actor::weapon_can_hit(weapon, target_x-1, target_y))
		{
			*hit_x = target_x-1;
			*hit_y = target_y;
			return true;
		}
	}
	if(tile->dbl_height)
	{
		if(Actor::weapon_can_hit(weapon, target_x, target_y-1))
		{
			*hit_x = target_x;
			*hit_y = target_y-1;
			return true;
		}
	}

	return false;
}

void U6Actor::twitch()
{

 if(can_twitch() == false)
   return;

 if(U6ObjListBridge::code_rand()%actor_type->twitch_rand == 1)
   do_twitch();

 return;
}

void U6Actor::do_twitch()
{
   if(actor_type->frames_per_direction == 0)
     walk_frame = (walk_frame + 1) % 4;
   else
     walk_frame = U6ObjListBridge::code_rand()%actor_type->frames_per_direction;

   U6ObjListBridge::get()->body_sync(this); // plan 112k: 0x12023 finds the parts in the list only
   if(has_surrounding_objs())
    {
	 switch(obj_n)
	   {
		case OBJ_U6_HYDRA : twitch_surrounding_hydra_objs(); break;
		case OBJ_U6_DRAGON :
		default : twitch_surrounding_objs(); break;
	   }
	}

   frame_n = actor_type->tile_start_offset + (direction * actor_type->tiles_per_direction + (walk_frame * actor_type->tiles_per_frame)  + actor_type->tiles_per_frame - 1);
   if(obj_n == OBJ_U6_WISP)
   {
     Game::get_game()->get_map_window()->updateAmbience();
   }
}

void U6Actor::set_paralyzed(bool paralyzed)
{
	if(paralyzed)
	{
		status_flags |= ACTOR_STATUS_PARALYZED;
	}
	else
	{
		status_flags &= (0xff ^ ACTOR_STATUS_PARALYZED);
	}
}

void U6Actor::set_protected(bool val)
{
	if(val)
	{
		status_flags |= ACTOR_STATUS_PROTECTED;
	}
	else
	{
		status_flags &= (0xff ^ ACTOR_STATUS_PROTECTED);
	}
}

void U6Actor::set_charmed(bool val)
{
	if(val)
	{
		obj_flags |= OBJ_STATUS_CHARMED;
	}
	else
	{
		obj_flags &= (0xff ^ OBJ_STATUS_CHARMED);
	}
}

void U6Actor::set_corpser_flag(bool val)
{
	if(val)
	{
		movement_flags |= ACTOR_MOVEMENT_FLAGS_CORPSER;
	}
	else
	{
		movement_flags &= (0xff ^ ACTOR_MOVEMENT_FLAGS_CORPSER);
	}
}

void U6Actor::set_cursed(bool val)
{
	if(val)
	{
		obj_flags |= OBJ_STATUS_CURSED;
	}
	else
	{
		obj_flags &= (0xff ^ OBJ_STATUS_CURSED);
	}
}

void U6Actor::set_asleep(bool val)
{
	if(val)
	{
		status_flags |= ACTOR_STATUS_ASLEEP;
		if(actor_type->dead_obj_n != OBJ_U6_NOTHING && actor_type->can_laydown)
		{
			obj_n = actor_type->dead_obj_n;
			frame_n = actor_type->dead_frame_n;
		}
	}
	else
	{
		status_flags &= (0xff ^ ACTOR_STATUS_ASLEEP);
		if(obj_n == base_actor_type->dead_obj_n || obj_n ==  OBJ_U6_PERSON_SLEEPING)
		{
			if(get_worktype() == WORKTYPE_U6_SLEEP)
				can_move = true;
			actor_type = base_actor_type;
			obj_n = base_actor_type->base_obj_n;
			frame_n = 0;
		}
	}
}

// 14CA1-14CA5 reads the WT buffer; loading it does not restore a base word or rerun sleep/facing/arrival policy.
void U6Actor::u6_load_worktype(uint8 new_worktype)
{
 Actor::set_worktype(new_worktype, true);
 // Nuvie's legacy WT86 still needs a pathfinder, without setup_walk_to_location's at-goal WT change.
 // [U6 orig] plan 109 schedule S6a: not with the original machine live (0x86 has no handler there)
 if(new_worktype == WORKTYPE_U6_WALK_TO_LOCATION && !U6ObjListBridge::get()->sched_live_now() && sched && sched_pos < num_schedules && sched[sched_pos]
    && (x != sched[sched_pos]->x || y != sched[sched_pos]->y || z != sched[sched_pos]->z))
 {
    work_location = MapCoord(sched[sched_pos]->x, sched[sched_pos]->y, sched[sched_pos]->z);
    pathfind_to(work_location); // includes update_location before the first reached_goal check
 }
}

void U6Actor::set_worktype(uint8 new_worktype, bool init)
{
 // [U6 orig] plan 112s: through an altered pointer only the byte is written
 if(u6_tab_moved(U6_TAB_WT))
 {
   u6_set_worktype_byte(new_worktype);
   return;
 }
 if(new_worktype == worktype)
   return;
 // plan 109 F4c-2b: nuvie's worktype change can restore the old body word (1743) - not for a record a create took.
 // [U6 orig] plan 109 §468: the original's worktype write (0x13B62, 0x2B1AC, 0x185BE) is one byte of ds:3544[r] - a member
 // whose record is a map object (representation B) keeps its object form: the plain byte, no setter side effects
 if(U6ObjListBridge::get()->active() && U6ObjListBridge::get()->f4c_is((int)id_n))
 {
   u6_set_worktype_byte(new_worktype);
   return;
 }

 // [U6 orig] plan 112f R4a: the deleted vehicle's record 0 (word 0): one byte - no base word comes back
 if(id_n == 0 && obj_n == 0 && U6ObjListBridge::get()->active())
 {
   u6_set_worktype_byte(new_worktype);
   return;
 }

 if(worktype == WORKTYPE_U6_SLEEP || worktype == WORKTYPE_U6_PLAY_LUTE)
   {
    frame_n = old_frame_n;
   }

 //reset to base obj_n
 if((!is_in_party() || worktype > 0xe) && base_actor_type->base_obj_n != OBJ_U6_NOTHING) //don't revert for party worktypes as they might be riding a horse.
   set_actor_obj_n(base_actor_type->base_obj_n);

 if(worktype == WORKTYPE_U6_SLEEP && (status_flags & ACTOR_STATUS_ASLEEP)) //FIXME do we still need this??
	 status_flags ^= ACTOR_STATUS_ASLEEP;

 Actor::set_worktype(new_worktype);

 if(worktype == WORKTYPE_U6_WALK_TO_LOCATION)
 {
	 setup_walk_to_location();
 }

 //FIX from here.

 switch(worktype)
  {
   case WORKTYPE_U6_FACE_NORTH : set_direction(NUVIE_DIR_N); break;
   case WORKTYPE_U6_FACE_EAST  : set_direction(NUVIE_DIR_E); break;
   case WORKTYPE_U6_FACE_SOUTH : set_direction(NUVIE_DIR_S); break;
   case WORKTYPE_U6_FACE_WEST  : set_direction(NUVIE_DIR_W); break;

   case WORKTYPE_U6_SLEEP : wt_sleep(init); break;
   case WORKTYPE_U6_PLAY_LUTE : wt_play_lute(); break;
  }
}


void U6Actor::pathfind_to(MapCoord &d)
{
    if(pathfinder)
    {
        pathfinder->set_actor(this);
        pathfinder->set_goal(d);
    }
    else
        set_pathfinder(new SchedPathFinder(this, d, new U6AStarPath));

    pathfinder->update_location();
}

void U6Actor::setup_walk_to_location()
{
    if(sched[sched_pos] != NULL)
    {
        if(x == sched[sched_pos]->x && y == sched[sched_pos]->y
                                    && z == sched[sched_pos]->z)
        {
            set_worktype(sched[sched_pos]->worktype);
            delete_pathfinder();
            return;
        }
        if(!pathfinder)
        {
            work_location.x = sched[sched_pos]->x;
            work_location.y = sched[sched_pos]->y;
            work_location.z = sched[sched_pos]->z;
//            if(!work_location.is_visible() || !get_location().is_visible())
//                set_pathfinder(new OffScreenPathFinder(this, work_location, new U6AStarPath));
//            else
                set_pathfinder(new SchedPathFinder(this, work_location, new U6AStarPath));
        }
    }
}



// wander around but don't cross boundaries or fences. Used for cows and horses.
// now that hazards are working properly, this isn't needed --SB-X
/*void U6Actor::wt_farm_animal_wander()
{
 uint8 new_direction;
 sint8 rel_x = 0, rel_y = 0;

 if(U6ObjListBridge::code_rand()%8 == 1)
   {
    new_direction = U6ObjListBridge::code_rand()%4;

    switch(new_direction)
      {
       case NUVIE_DIR_N : rel_y = -1; break;
       case NUVIE_DIR_E : rel_x = 1; break;
       case NUVIE_DIR_S : rel_y = 1; break;
       case NUVIE_DIR_W : rel_x = -1; break;
      }

    if(obj_manager->get_obj_of_type_from_location(OBJ_U6_FENCE,x + rel_x, y + rel_y, z) == NULL)
        {
         if(moveRelative(rel_x,rel_y))
            set_direction(new_direction);
        }

   }
 else set_moves_left(moves - 5);

 return;
}*/

void U6Actor::wt_sleep(bool init)
{
 if(init && !is_sleeping())
    return;
 Obj *obj = obj_manager->get_obj(x,y,z);

 can_move = false;
 status_flags |= ACTOR_STATUS_ASLEEP;
 if(obj)
   {
    if(obj->obj_n == OBJ_U6_BED)
      {
       if(obj->frame_n == 1 || obj->frame_n == 5) //horizontal bed
         {
          old_frame_n = frame_n;
          obj_n = OBJ_U6_PERSON_SLEEPING;
          frame_n = 0;
         }
       if(obj->frame_n == 7 || obj->frame_n == 10) //vertical bed
         {
          old_frame_n = frame_n;
          obj_n = OBJ_U6_PERSON_SLEEPING;
          frame_n = 1;
         }
       return;
      }
   }

 // lay down on the ground using the dead body frame
 if(actor_type->can_laydown)
   {
    old_frame_n = frame_n;
    obj_n = actor_type->dead_obj_n;
    frame_n = actor_type->dead_frame_n;
   }

}

void U6Actor::wt_play_lute()
{
 set_actor_obj_n(OBJ_U6_MUSICIAN_PLAYING);

 frame_n = direction * actor_type->tiles_per_direction;
 Obj *obj = obj_manager->get_obj(x,y,z);
 sit_on_chair(obj); // attempt to sit on obj.

 return;
}

void U6Actor::set_actor_obj_n(uint16 new_obj_n)
{
 old_frame_n = frame_n;

 obj_n = new_obj_n;
 actor_type = get_actor_type(new_obj_n);

 return;
}

inline const U6ActorType *U6Actor::get_actor_type(uint16 new_obj_n)
{
 const U6ActorType *type;

 for(type = u6ActorTypes; type->base_obj_n != OBJ_U6_NOTHING; type++)
  {
   if(type->base_obj_n == new_obj_n)
     break;
  }

 return type;
}

inline bool U6Actor::has_surrounding_objs()
{
 if(actor_type->tile_type == ACTOR_DT || actor_type->tile_type == ACTOR_MT)
   return true;

 return false;
}

inline void U6Actor::remove_surrounding_objs_from_map()
{
 std::list<Obj *>::iterator obj;

 for(obj = surrounding_objects.begin(); obj != surrounding_objects.end(); obj++)
    obj_manager->remove_obj_from_map((*obj));

 return;
}

inline void U6Actor::add_surrounding_objs_to_map()
{
 std::list<Obj *>::reverse_iterator obj;

 for(obj = surrounding_objects.rbegin(); obj != surrounding_objects.rend(); obj++)
    obj_manager->add_obj((*obj),OBJ_ADD_TOP);

 return;
}

inline void U6Actor::move_surrounding_objs_relative(sint16 rel_x, sint16 rel_y)
{
 std::list<Obj *>::iterator obj_iter;
 Obj *obj;

 if(obj_n == OBJ_U6_SILVER_SERPENT)
  {
   move_silver_serpent_objs_relative(rel_x, rel_y);
  }
 else
  { 
   for(obj_iter = surrounding_objects.begin(); obj_iter != surrounding_objects.end(); obj_iter++)
    {
		  obj = *obj_iter;
      obj->x = WRAPPED_COORD(obj->x + rel_x,z);
      obj->y = WRAPPED_COORD(obj->y + rel_y,z);
    }
  }

 return;
}

inline void U6Actor::move_silver_serpent_objs_relative(sint16 rel_x, sint16 rel_y)
{
 std::list<Obj *>::iterator obj;
 uint8 old_frame_n;
 uint8 tmp_frame_n;
 uint16 old_x, old_y;
 uint16 tmp_x, tmp_y;
 sint8 new_pos;
 sint8 old_pos;

 const uint8 new_frame_n_tbl[5][5] = 
 {{ 8,10, 0,13, 0},
  {12, 9, 0, 0,13},
  { 0, 0, 0, 0, 0},
  {11, 0, 0, 9,10},
  { 0,11, 0,12, 8}};
 
  const uint8 new_tail_frame_n_tbl[8][6] =
 {{0,0,0,0,0,0},
  {1,0,0,3,7,0},
  {0,0,0,0,0,0},
  {0,3,0,0,5,1},
  {0,0,0,0,0,0},
  {5,0,3,0,0,7},
  {0,0,0,0,0,0},
  {0,7,1,5,0,0}};

 if(surrounding_objects.empty())
   return;

 obj = surrounding_objects.begin();

 new_pos = 2 + rel_x + (rel_y * 2);

 old_x = (*obj)->x;
 old_y = (*obj)->y;

 (*obj)->x = x - rel_x; // old actor x
 (*obj)->y = y - rel_y; // old actor y
 
 old_pos = 2 + ((*obj)->x - old_x) + (((*obj)->y - old_y) * 2);
 
 old_frame_n = (*obj)->frame_n;
 (*obj)->frame_n = new_frame_n_tbl[new_pos][old_pos];
 obj++; 
 for(;obj != surrounding_objects.end(); obj++)
  {
    tmp_x = (*obj)->x;
    tmp_y = (*obj)->y;
    tmp_frame_n = (*obj)->frame_n;

    (*obj)->x = old_x;
    (*obj)->y = old_y;

    if(tmp_frame_n < 8) //tail, work out new tail direction
      (*obj)->frame_n = new_tail_frame_n_tbl[tmp_frame_n][old_frame_n-8];
    else
      (*obj)->frame_n = old_frame_n;

    old_x = tmp_x;
    old_y = tmp_y;
    old_frame_n = tmp_frame_n;
  }

 return;
}


inline void U6Actor::set_direction_of_surrounding_objs(uint8 new_direction)
{
 remove_surrounding_objs_from_map();

 switch(obj_n)
   {
    case OBJ_U6_SHIP : set_direction_of_surrounding_ship_objs(new_direction); break;

    case OBJ_U6_GIANT_SCORPION :
    case OBJ_U6_GIANT_ANT :
    case OBJ_U6_COW :
    case OBJ_U6_ALLIGATOR :
    case OBJ_U6_HORSE :
    case OBJ_U6_HORSE_WITH_RIDER : set_direction_of_surrounding_splitactor_objs(new_direction); break;

	case OBJ_U6_DRAGON : set_direction_of_surrounding_dragon_objs(new_direction); break;
   }

 add_surrounding_objs_to_map();

 return;
}

inline void U6Actor::set_direction_of_surrounding_ship_objs(uint8 new_direction)
{
 // [U6 orig] plan 109i-42 §234: 0x263D4's ship branch (138-187) looks for the fore part (frame < 8) and the aft part
 // (frame > 15) separately - the hulls are 0x1A62D's geometric picks (§223), one of them alone too: each part keeps its
 // own side by its frame (frames 8-15 are no part)
 uint16 pitch = map->get_width(z);
 std::list<Obj *>::iterator obj;

 for(obj = surrounding_objects.begin(); obj != surrounding_objects.end(); obj++)
  {
   bool fore = (*obj)->frame_n < 8;
   if(!fore && (*obj)->frame_n < 16)
     continue;
   (*obj)->x = x;
   (*obj)->y = y;
   if(fore)
     {
      (*obj)->frame_n =  new_direction * actor_type->tiles_per_direction + actor_type->tiles_per_frame - 1;
      switch(new_direction)
       {
        case NUVIE_DIR_N : (*obj)->y = (y == 0) ? pitch - 1 : y - 1; break;
        case NUVIE_DIR_E : (*obj)->x = (x == pitch - 1) ? 0 : x + 1; break;
        case NUVIE_DIR_S : (*obj)->y = (y == pitch - 1) ? 0 : y + 1; break;
        case NUVIE_DIR_W : (*obj)->x = (x == 0) ? pitch - 1 : x - 1; break;
       }
     }
   else
     {
      (*obj)->frame_n =  16 + (new_direction * actor_type->tiles_per_direction + actor_type->tiles_per_frame - 1);
      switch(new_direction)
       {
        case NUVIE_DIR_N : (*obj)->y = (y == pitch - 1) ? 0 : y + 1; break;
        case NUVIE_DIR_E : (*obj)->x = (x == 0) ? pitch - 1 : x - 1; break;
        case NUVIE_DIR_S : (*obj)->y = (y == 0) ? pitch - 1 : y - 1; break;
        case NUVIE_DIR_W : (*obj)->x = (x == pitch - 1) ? 0 : x + 1; break;
       }
     }
  }
}

inline void U6Actor::set_direction_of_surrounding_splitactor_objs(uint8 new_direction)
{
 Obj *obj;
 uint16 pitch = map->get_width(z);

 if(surrounding_objects.empty())
   return;

 obj = surrounding_objects.back();

 if(obj->frame_n < 8)
	 obj->frame_n = (get_reverse_direction(new_direction) * actor_type->tiles_per_direction + actor_type->tiles_per_frame - 1); //mutant actor
 else
	 obj->frame_n =  8 + (new_direction * actor_type->tiles_per_direction + actor_type->tiles_per_frame - 1);

 obj->x = x;
 obj->y = y;

 switch(new_direction)
  {
   case NUVIE_DIR_N : if(y == pitch - 1)
                        obj->y = 0;
                      else
                        obj->y = y + 1;
                      break;

   case NUVIE_DIR_E : if(x == 0)
                        obj->x = pitch - 1;
                      else
                        obj->x = x - 1;
                      break;

   case NUVIE_DIR_S : if(y == 0)
                        obj->y = pitch - 1;
                      else
                        obj->y = y - 1;
                      break;

   case NUVIE_DIR_W : if(x == pitch - 1)
                        obj->x = 0;
                      else
                        obj->x = x + 1;
                      break;
  }

}

inline void U6Actor::set_direction_of_surrounding_dragon_objs(uint8 new_direction)
{
 std::list<Obj *>::iterator obj;
 uint8 frame_offset =  (new_direction * actor_type->tiles_per_direction + actor_type->tiles_per_frame - 1);
 Obj *head, *tail, *wing1, *wing2;

 // [U6 orig] plan 112i: 0x1A5B1 finds each part by its frame group; a part cut out of the list is passed over
 Obj none, *part[4] = {&none, &none, &none, &none};
 for(obj = surrounding_objects.begin(); obj != surrounding_objects.end(); obj++)
   {
    uint8 k = (*obj)->frame_n / 8;
    if(k >= 1 && k <= 4)
      part[k - 1] = *obj;
   }
 for(uint8 k = 0; k < 4; k++)
   {
    part[k]->frame_n = 8 * (k + 1) + frame_offset;
    part[k]->x = x;
    part[k]->y = y;
   }
 head = part[0]; tail = part[1]; wing1 = part[2]; wing2 = part[3];

 switch(new_direction)
  {
   case NUVIE_DIR_N : head->y = y - 1;
                      tail->y = y + 1;
					  wing1->x = x - 1;
					  wing2->x = x + 1;
					  break;

   case NUVIE_DIR_E : head->x = x + 1;
                      tail->x = x - 1;
					  wing1->y = y - 1;
					  wing2->y = y + 1;
					  break;

   case NUVIE_DIR_S : head->y = y + 1;
                      tail->y = y - 1;
					  wing1->x = x + 1;
					  wing2->x = x - 1;
					  break;

   case NUVIE_DIR_W : head->x = x - 1;
                      tail->x = x + 1;
					  wing1->y = y + 1;
					  wing2->y = y - 1;
					  break;
  }

}

inline void U6Actor::twitch_surrounding_objs()
{
 std::list<Obj *>::iterator obj;

 for(obj = surrounding_objects.begin(); obj != surrounding_objects.end(); obj++)
   {
    twitch_obj(*obj);
   }

}

inline void U6Actor::twitch_surrounding_dragon_objs()
{
}

inline void U6Actor::twitch_surrounding_hydra_objs()
{
 std::list<Obj *>::iterator obj;

 // [U6 orig] plan 112i: 0x12023 draws a random number for each segment it finds; the group is the segment's own frame's
 for(obj = surrounding_objects.begin(); obj != surrounding_objects.end(); obj++)
   {
    const uint8 i = (*obj)->frame_n & ~3;
    if(U6ObjListBridge::code_rand() % 4 == 0)
	   (*obj)->frame_n = i + (((*obj)->frame_n - i + 1) % 4);
   }
}

inline void U6Actor::twitch_obj(Obj *obj)
{
 if(actor_type->frames_per_direction == 0)
   {
    DEBUG(0,LEVEL_WARNING,"FIXME: %s frames_per_direction == 0\n",get_name());
    obj->frame_n = (obj->frame_n / (1 * 4) * (1 * 4)) + direction * actor_type->tiles_per_direction +
                       walk_frame * actor_type->tiles_per_frame;
    return;
   }

 switch(obj->obj_n)
    {
     case OBJ_U6_GIANT_SCORPION :
     case OBJ_U6_GIANT_ANT :
     case OBJ_U6_COW :
     case OBJ_U6_ALLIGATOR :
     case OBJ_U6_HORSE :
    	 if(obj->frame_n < 8) //mutant actor with two heads
    	 {
    		 obj->frame_n = get_reverse_direction(direction) * actor_type->tiles_per_direction +
    				 walk_frame * actor_type->tiles_per_frame;
    		 return;
    	 }
    	 break;
     default : break;
    }


	 obj->frame_n = (obj->frame_n / (actor_type->frames_per_direction * 4) * (actor_type->frames_per_direction * 4)) + direction * actor_type->tiles_per_direction +
                       walk_frame * actor_type->tiles_per_frame;
}

inline void U6Actor::clear_surrounding_objs_list(bool delete_objs)
{
 std::list<Obj *>::iterator obj;

 if(surrounding_objects.empty())
   return;

 if(delete_objs == false)
  {
   surrounding_objects.resize(0);
   return;
  }

 obj = surrounding_objects.begin();

 for(;!surrounding_objects.empty();)
  {
   obj_manager->remove_obj_from_map(*obj);
   delete_obj(*obj);
   obj = surrounding_objects.erase(obj);
  }

 return;
}

inline void U6Actor::init_surrounding_obj(uint16 x, uint16 y, uint8 z, uint16 actor_obj_n, uint16 obj_frame_n)
{
 Obj *obj;

 obj = obj_manager->get_obj_of_type_from_location(actor_obj_n, id_n, -1, x, y, z);
 if(obj == NULL)
	 obj = obj_manager->get_obj_of_type_from_location(actor_obj_n, 0, -1, x, y, z);

 // [U6 orig] plan 112k: a load (0x14A6A) makes no part; 0x1A62D knows one by its square and type (its frame too: the
 // bridge puts the list right once the records are bound, body_sync)
 if(obj == NULL && Game::get_game()->get_actor_manager()->u6_pending_serpent_qty == -3)
  {
   obj = obj_manager->get_obj_of_type_from_location(actor_obj_n, x, y, z);
   if(obj == NULL || obj->is_actor_obj())
     return;
  }
 if(obj == NULL)
  {
   obj = new Obj();
   obj->x = x;
   obj->y = y;
   obj->z = z;
   obj->obj_n = actor_obj_n;
   obj->frame_n = obj_frame_n;
   obj_manager->add_obj(obj);
  }

 obj->quality = id_n;
 add_surrounding_obj(obj);

 return;
}


void U6Actor::die(bool create_body)
{
 // [U6 orig] plan 109 §447: a slime split off a contained member record carries the member's status byte (0x2C14F),
 // its 0x80 read by nuvie as a party member (in_vehicle, the old death path): its death is not translated
 if(U6ObjListBridge::get()->active() && U6ObjListBridge::get()->f4c_slime.count(id_n))
   U6ObjListBridge::get()->stop("free L: the death of a slime split off a contained member record (its status 0x80 is nuvie's party bit: not translated)");
 U6ObjListBridge::get()->hook_unsupported("death");
 Game *game = Game::get_game();
 Party *party = game->get_party();
 Player *player = game->get_player();
 MapCoord actor_loc = get_location();
 
 if(party->get_member_num(this) == 0) //avatar
	 return; //The avatar can't die. They just get teleported back to LB's castle.

 if(has_surrounding_objs())
   clear_surrounding_objs_list(true);


    set_dead_flag(true); // needed sooner for unready usecode of torches
	if(game->is_armageddon())
		inventory_drop_all();
	else if(base_actor_type->dead_obj_n != OBJ_U6_NOTHING)
    {
    	if(create_body)
    	{
			Obj *dead_body = new Obj;
			dead_body->obj_n = base_actor_type->dead_obj_n;
			if(base_actor_type->dead_frame_n == 255) // dog, cat, mouse, deer, wolf, drake, mongbat
				dead_body->frame_n = frame_n; // same frame the actor died
			else if(base_actor_type->dead_obj_n == OBJ_U6_BLOOD)
				dead_body->frame_n = U6ObjListBridge::code_rand()%3;
			else
				dead_body->frame_n = base_actor_type->dead_frame_n;
			dead_body->x = actor_loc.x; dead_body->y = actor_loc.y; dead_body->z = actor_loc.z;
			dead_body->quality = id_n;
			dead_body->status = OBJ_STATUS_OK_TO_TAKE;
			if(temp_actor)
				dead_body->status |= OBJ_STATUS_TEMPORARY;

			if(base_actor_type->dead_obj_n == OBJ_U6_BLOOD)
				inventory_drop_all();
			else // move my inventory into the dead body container
				all_items_to_container(dead_body, false);
			obj_manager->add_obj(dead_body, true);
    	}
    }
	else if(create_body)
		inventory_drop_all();

	Actor::die();

	if(is_in_party())
	{
		// [U6 orig] plan 109 S14b-4: 0x13B62's 0x16125(0) runs before the roster's compression (2C2E5:167-171), on the
		// panel as last drawn - erased before nuvie's remove_actor retargets the inventory view
		bool sel = player->u6_death_selected(this); // plan 109 S15b: the attack spell window's selector
		if(sel) game->get_event()->u6_erase_any();
		party->remove_actor(this, true);
		if(sel)
			party->u6_party_mode(false); // [U6 orig] 0x2C4DD: 0x13B62 (plan 109i-41a-1b-2)
	}

    if(party->get_member_num(this) != 0)
        move(0,0,0,ACTOR_FORCE_MOVE); // FIXME: move to another plane, same coords
}

// frozen by worktype or status
bool U6Actor::is_immobile()
{
    const uint8 wt = get_worktype();
    return(((wt == WORKTYPE_U6_MOTIONLESS
           || wt == WORKTYPE_U6_IMMOBILE) && !is_in_party())
           || get_corpser_flag() == true
           || is_sleeping() == true
           || is_paralyzed() == true
           /*|| can_move == false*/); // can_move really means can_twitch/animate
}

bool U6Actor::can_twitch()
{
	return((can_move == true || obj_n == OBJ_U6_MUSICIAN_PLAYING)
			   && visible_flag == true
			   && actor_type->twitch_rand != 0
			   && get_corpser_flag() == false
	           && is_sleeping() == false
	           && is_paralyzed() == false);
}

/* `this` stands on the square `other` wants to enter. [U6 orig] can_move_to 0x25D7F's per-record test for
 * this one actor (U6CanMoveTo::actor_blocks): an actor blocks unless it is a bird, mouse, insects,
 * rabbit or corpser of another type than the mover (0x2625D), or the flying/ethereal rules let the mover
 * through; the vehicle actor 0 is not an obstacle by itself. Party swaps are handled by the callers
 * (Player::check_moveRelative, the formation), so the swap flag is off here (step_toward 0x29317 also
 * runs with it off). */
bool U6Actor::can_be_passed(Actor *other)
{
    NuvieU6Tiles tiles;
    U6CanMoveTo::Item standing = { id_n, obj_n, (uint8_t)frame_n, 0, status_flags, movement_flags, 0 };
    return !U6CanMoveTo::actor_blocks(tiles, u6_mover_record(other), standing, u6_leader_record(), false,
                                      (int16_t)x, (int16_t)y);
}

bool U6Actor::u6_door_type()
{
    int ti = U6CanMoveTo::type_index(obj_n);
    return ti >= 0 && (U6CanMoveTo::type_flags(ti) & 0x4000);
}

/* [U6 orig] FUN_25d7_2001 (0x27D71), called by the AI step wrappers 0x29046/0x291E0 around a successful
 * step: for a door-handling type (flag 0x4000) that is not in the party, the first door 0x129-0x12C in the
 * square's list gets frame = mode*4 + (frame & 3) (mode 1 closes it on the square being left, mode 0 opens
 * it on the square entered); passthroughs 0x116/0x118 met before that are used silently (0x35482). */
void U6Actor::u6_door_helper(uint16 dx, uint16 dy, uint8 dz, bool closing)
{
    if(!u6_door_type() || is_in_party())
        return;
    U6LList *list = obj_manager->get_obj_list(dx, dy, dz);
    if(list == NULL)
        return;
    for(U6Link *link = list->end(); link != NULL; )
    {
        Obj *o = (Obj *)link->data;
        link = link->prev; // a passthrough moves to another square when used
        if(o->obj_n >= OBJ_U6_OAKEN_DOOR && o->obj_n <= OBJ_U6_STEEL_DOOR)
        {
            o->frame_n = (closing ? 4 : 0) + (o->frame_n & 3);
            return;
        }
        if(o->obj_n == OBJ_U6_V_PASSTHROUGH || o->obj_n == OBJ_U6_H_PASSTHROUGH)
            usecode->use_obj(o, this); // silent for anyone but the player
    }
}

void U6Actor::print()
{
    Actor::print();
// might print U6Actor members here
}

/* Returns name of NPC worktype/activity (game specific) or NULL. */
const char *U6Actor::get_worktype_string(uint32 wt)
{
    const char *wt_string = NULL;
    if(wt == WORKTYPE_U6_MOTIONLESS) wt_string = "Motionless";
    else if(wt == WORKTYPE_U6_PLAYER) wt_string = "Player";
    else if(wt == WORKTYPE_U6_IN_PARTY) wt_string = "In Party";
    else if(wt == WORKTYPE_U6_ANIMAL_WANDER) wt_string = "Graze (animal wander)";
    else if(wt == WORKTYPE_U6_WALK_TO_LOCATION) wt_string = "Walk to Schedule";
    else if(wt == WORKTYPE_U6_FACE_NORTH) wt_string = "Stand (North)";
    else if(wt == WORKTYPE_U6_FACE_SOUTH) wt_string = "Stand (South)";
    else if(wt == WORKTYPE_U6_FACE_EAST) wt_string = "Stand (East)";
    else if(wt == WORKTYPE_U6_FACE_WEST) wt_string = "Stand (West)";
    else if(wt == WORKTYPE_U6_WALK_NORTH_SOUTH) wt_string = "Guard North/South";
    else if(wt == WORKTYPE_U6_WALK_EAST_WEST) wt_string = "Guard East/West";
    else if(wt == WORKTYPE_U6_WANDER_AROUND) wt_string = "Wander";
    else if(wt == WORKTYPE_U6_WORK) wt_string = "Loiter (work)";
    else if(wt == WORKTYPE_U6_SLEEP) wt_string = "Sleep";
    else if(wt == WORKTYPE_U6_PLAY_LUTE) wt_string = "Play";
    else if(wt == WORKTYPE_U6_BEG) wt_string = "Converse";
    else if(wt == WORKTYPE_U6_COMBAT_FRONT) wt_string = "Combat Front";
    else if(wt == 0x04) wt_string = "Combat Rear";
    else if(wt == 0x05) wt_string = "Combat Flank";
    else if(wt == 0x06) wt_string = "Combat Berserk";
    else if(wt == 0x07) wt_string = "Combat Retreat";
    else if(wt == 0x08) wt_string = "Combat Assault/Wild";
    else if(wt == 0x09) wt_string = "Shy";
    else if(wt == 0x0a) wt_string = "Like";
    else if(wt == 0x0b) wt_string = "Unfriendly";
    else if(wt == 0x0d) wt_string = "Tangle";
    else if(wt == 0x0e) wt_string = "Immobile";
    else if(wt == 0x92) wt_string = "Sit";
    else if(wt == 0x93) wt_string = "Eat";
    else if(wt == 0x94) wt_string = "Farm";
    else if(wt == 0x98) wt_string = "Ring Bell";
    else if(wt == 0x99) wt_string = "Brawl";
    else if(wt == 0x9a) wt_string = "Mousing";
    else if(wt == 0x9b) wt_string = "Attack Party";
    return(wt_string);
}

/* Return the first food or drink object in inventory. */
Obj *U6Actor::inventory_get_food(Obj *container)
{
    U6UseCode *uc = (U6UseCode*)Game::get_game()->get_usecode();
    U6LList *inv=container?container->container:get_inventory_list();
    U6Link *link=0;
    Obj *obj=0;
    for(link=inv->start(); link!=NULL; link=link->next)
    {
        obj = (Obj*)link->data;
        if(uc->is_food(obj))
            return obj;
        if(obj->container) // search within container
        {
            if( (obj = inventory_get_food(obj)) )
                return obj;
        }
    }
    return 0;
}

void U6Actor::inventory_make_all_objs_ok_to_take()
{
 U6LList *inventory;
 U6Link *link;
 Obj *obj;

 inventory = get_inventory_list();

 if(!inventory)
   return;

 for(link=inventory->start(); link != NULL;)
   {
    obj = (Obj *)link->data;
    link = link->next;

    obj->set_ok_to_take(true, true);
   }

 return;
}
/* Set worktype to normal non-combat activity. */
void U6Actor::revert_worktype()
{
    Party *party = Game::get_game()->get_party();
    if(is_in_party())
        set_worktype(WORKTYPE_U6_IN_PARTY);
    if(party->get_leader_actor() == this)
        set_worktype(WORKTYPE_U6_PLAYER);
}

/* Maximum magic points is derived from Intelligence and base_obj_n. */
uint8 U6Actor::get_maxmagic()
{
	return Game::get_game()->get_script()->actor_get_max_magic_points(this);
}

bool U6Actor::will_not_talk()
{
	const uint8 wt = get_worktype();
	if(wt == WORKTYPE_U6_COMBAT_RETREAT || wt == 0x12 // guard arrest player
	   || Game::get_game()->is_armageddon()
	   || wt == WORKTYPE_U6_ATTACK_PARTY || wt == 0x13) // repel undead and retreat
		return true;
	return false;
}

void U6Actor::handle_lightsource(uint8 hour)
{
	Obj *torch = inventory_get_readied_object(ACTOR_ARM);
	if(torch && torch->obj_n != OBJ_U6_TORCH)
		torch = NULL;
	Obj *torch2 = inventory_get_readied_object(ACTOR_ARM_2);
	if(torch2 && torch2->obj_n != OBJ_U6_TORCH)
		torch2 = NULL;
	if(torch || torch2)
	{
		U6UseCode *usecode = (U6UseCode*)Game::get_game()->get_usecode();
		if((hour < 6 || hour > 18 || (z != 0 && z != 5)
		   || Game::get_game()->get_weather()->is_eclipse()))
		{
			if(torch && torch->frame_n == 0)
			{
				if(torch->qty != 1)
					torch->qty = 1;
				usecode->torch(torch, USE_EVENT_USE);
			}
			if(torch2 && torch2->frame_n == 0)
			{
				if(torch2->qty != 1)
					torch2->qty = 1;
				usecode->torch(torch2, USE_EVENT_USE);
			}
		}
		else
		{
			if(torch && torch->frame_n == 1)
				usecode->torch(torch, USE_EVENT_USE);
			if(torch2 && torch2->frame_n == 1)
				usecode->torch(torch2, USE_EVENT_USE);
		}
	}
}

uint8 U6Actor::get_hp_text_color()
{
  uint8 hp_text_color = 0x48; //standard text color)

 if(is_poisoned()) //actor is poisoned, display their hp in green
  hp_text_color = 0xa;
 else if(get_hp() < 10) //actor is critical, display their hp in red.
  hp_text_color = 0x0c;
 // [U6 orig] plan 109 §513 R2b-2b3b-1a: after the refresh left ds:ECC4 lo = 0 the char draw keeps 0x48 / 0x31 (r2b2/b6)
 ViewManager *vm = Game::get_game()->get_view_manager();
 if(vm && vm->u6_text_pair_frozen())
  hp_text_color = 0x48;

  return hp_text_color;
}

// ---- plan 99: what one attack spends ------------------------------------------------------------------------
/* [U6 orig] ranged_projectile 0x2BB89's weapon jump table (0x2BD86-0x2C0D1, pathfinder/U6Combat.h), run after the
 * projectile and before the damage. While the shadow list is active its model decides (the original's record order)
 * and the bridge makes the same changes to nuvie's objects; otherwise the same rules run on nuvie's inventory list
 * order, which can pick another record of the same type and cannot tell state 0x08 from 0x10. The end square is
 * nuvie's impact square (the original's projectile engine is not ported: reverse/notes/projectile.md); its raw target
 * ds:EC9E is approximated by a visible actor whose own square it is (0x2B8E1's other conditions are not modelled). */
static int u6_spend_class(Obj *o) { return U6ObjList::Mem::stack_class(o->obj_n | (o->frame_n << 10)); }
static int u6_spend_units(Obj *o) { int c = u6_spend_class(o); return c == 4 ? o->qty : c == 2 ? (o->qty & 0xFF) : 1; }

static void u6_spend_delete(Obj *o)
{
    Game::get_game()->get_obj_manager()->unlink_from_engine(o);
    delete_obj(o);
}

static void u6_spend_collect(U6LList *l, uint16 t, std::vector<Obj *> &out)
{
    for(U6Link *k = l ? l->start() : NULL; k; k = k->next)
    {
        Obj *o = (Obj *)k->data;
        if(o->obj_n == t)
            out.push_back(o);
        if(o->container)
            u6_spend_collect(o->container, t, out);
    }
}

// 0x1B8B8(need, t, A) with quality 0 (any): the whole inventory, first match first; a used-up record goes and the
// rest comes from the next one; class 2 counts in the low byte
static void u6_spend_subtract(Actor *a, uint16 t, int need)
{
    std::vector<Obj *> objs;
    u6_spend_collect(a->get_inventory_list(), t, objs);
    for(size_t i = 0; i < objs.size(); i++)
    {
        Obj *o = objs[i];
        int u = u6_spend_units(o);
        if(need < u)
        {
            int c = u6_spend_class(o);
            if(c == 4) o->qty = (o->qty - need) & 0xFFFF;
            else if(c == 2) o->qty = (o->qty & 0xFF00) | (((o->qty & 0xFF) - need) & 0xFF);
            return;
        }
        need -= u;
        u6_spend_delete(o);
    }
}

static int u6_terrain_flags1(uint8 z, uint16 y, uint16 x, int *tile)
{
    *tile = u6_terrain_tile(z, y, x);
    Tile *tl = Game::get_game()->get_tile_manager()->get_original_tile(*tile);
    return tl ? tl->flags1 : 0;
}

bool u6_attack_spend(Actor *attacker, Obj *weapon, uint16 x, uint16 y, int rnd, Actor **sleep_target, bool *vanished, int lx, int ly, int ec9e_given)
{
    *sleep_target = NULL;
    *vanished = false;
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    ObjManager *om = game->get_obj_manager();
    uint8 z = attacker->get_z();
    Actor *end = am->get_actor(x, y, z, false);
    int ec9e = (end && !end->is_invisible()) ? end->get_actor_num() : -1;
    // [U6 orig] plan 109i-42 §145: after a scatter (0x2D5EA) or a blocked flight (0x37CBD:300) ds:EC9E is that square's raw
    // 0x2B8E1 record; the caller passes it (an actor below 0x100, an object record, -1). Otherwise the guess above
    if(ec9e_given != U6_EC9E_NONE)
        ec9e = ec9e_given;
    int st = -1;
    if(U6ObjListBridge::get()->attack_spend(attacker, weapon, x, y, ec9e, rnd, &st, vanished, lx, ly))   // lx / ly: the model only (§144)
    {
        if(st >= 0)
            *sleep_target = am->get_actor((uint8)st);
        return true;
    }
    uint16 t = weapon->obj_n;
    U6LList *inv = attacker->get_inventory_list();
    if(t == 0x29 || t == 0x2A || t == 0x32 || t == 0x36)                 // 0x2BDCF: the first direct arrow / bolt record
    {
        uint16 ammo = (t == 0x29 || t == 0x36) ? 0x37 : 0x38;
        int n = t == 0x32 ? 3 : 1;
        for(U6Link *k = inv ? inv->start() : NULL; k; k = k->next)
        {
            Obj *o = (Obj *)k->data;
            if(o->obj_n != ammo)
                continue;
            int lo = o->qty & 0xFF;
            if(lo > n) o->qty = (o->qty & 0xFF00) | (lo - n);
            else u6_spend_delete(o);                                     // count byte <= n: the whole record
            break;
        }
    }
    else if(t >= 0x24 && t <= 0x26)                                      // 0x2BE51: spear, throwing axe, dagger
    {
        int dx = abs((sint16)(x - attacker->get_x())), dy = abs((sint16)(y - attacker->get_y()));
        if(dx > 1 || dy > 1)
        {
            Obj *r = NULL;
            for(U6Link *k = inv ? inv->start() : NULL; k && !r; k = k->next)
                if(((Obj *)k->data)->obj_n == t && !((Obj *)k->data)->is_readied())
                    r = (Obj *)k->data;
            if(!r)
                r = weapon;
            if(ec9e >= 0)
                u6_spend_delete(r);                                      // it reached an actor: gone
            else
            {
                int tile, f = u6_terrain_flags1(z, y, x, &tile);
                bool sink = ((f & 1) && (f & 2)) || (tile >= 0xFC && tile <= 0xFF);
                if(sink && !om->get_obj(x, y, z) && !am->get_actor(x, y, z))
                    u6_spend_delete(r);
                else
                {
                    om->moveto_map(r, MapCoord(x, y, z));
                    r->status |= OBJ_STATUS_OK_TO_TAKE;
                }
            }
        }
    }
    else if(t == 0x53)                                                   // 0x2BF9B: oil
    {
        u6_spend_subtract(attacker, 0x53, 1);
        int tile, f = u6_terrain_flags1(z, y, x, &tile);
        if(!(f & 1))
        {
            Obj *n = new_obj(0x13D, 0, x, y, z);                         // fire field, 0x1A867(z, y, x, 0, 0x20, 0x13D)
            n->qty = 0; n->quality = 0;
            n->status |= OBJ_STATUS_TEMPORARY;
            om->add_obj(n, true);
        }
    }
    else if(t == 0x5B)                                                   // 0x2C04C: spent with or without a target
    {
        u6_spend_subtract(attacker, 0x5B, 1);
        if(ec9e >= 0)
            *sleep_target = end;
    }
    else if(t == 0x4F || t == 0x50)                                      // 0x2C075: 0x3B8F9(100, 1) == 37
    {
        if(rnd == 37)
        {
            u6_spend_delete(weapon);
            *vanished = true;
        }
    }
    return true;
}

/* [U6 orig] 0x2D753: the glass sword is deleted (0x1AC65) after its hit */
void u6_attack_destroy(Actor *attacker, Obj *weapon)
{
    if(!U6ObjListBridge::get()->attack_destroy(attacker, weapon))
        u6_spend_delete(weapon);
}

/* [U6 orig] 0x2D19A-0x2D1DB: a bow / crossbow attacks only with a direct arrow / bolt record (not one in a bag) */
bool u6_attack_has_ammo(Actor *attacker, uint16 type)
{
    int r = U6ObjListBridge::get()->attack_has_ammo(attacker, type);
    if(r >= 0)
        return r != 0;
    U6LList *inv = attacker->get_inventory_list();
    for(U6Link *k = inv ? inv->start() : NULL; k; k = k->next)
        if(((Obj *)k->data)->obj_n == type)
            return true;
    return false;
}

// ---- plan 100: an actor's death ---------------------------------------------------------------------------------
/* [U6 orig] 0x2C2E5's death branch for the list: 0x2B5A4 (U6Death::death_look) then 0x1AFFA (U6Death::corpse).
 * The Avatar too (plan 103c): roster slot 0 stays in the party (0x2C4AC-0x2C4B5) and is hidden where it died rather
 * than at 0,0,0, so that the leader's square stays sane until the resurrection 0x1890C.
 * Bodies (plan 105): the dragon 0x19B, the hydra 0x176, large bodies >= 0x1AA and the silver serpent 0x19D are deleted with
 * their body records; the shadow bridge checks those against the actor's own body objects, which U6Actor::clear deletes.
 * The gazer (plan 106): Lua's actor_dead makes its insect (Actor.new, the bridge's 0x363E9) before this, as 0x2B5A4 does
 * before deleting it. The slime (plan 106): the frames of the slimes around (0x1A081) come from the model, or from
 * u6_slime_frames without the shadow.
 * Not translated yet (false, without a translated prefix the Lua caller keeps nuvie's old path): vehicle actor 0, a
 * rider whose restored type is still 0x1AF, the horse
 * 0x1AE, the ship 0x19C; a fixed actor (< 0xE0) of a deleted type (the original puts its record on the actor free chain);
 * an amulet 0x4C in a deleted actor's things (the original never returns). While the shadow list is active its model
 * decides; otherwise the same rules run on nuvie's objects (the corpse's things in nuvie's inventory order; the former
 * first record of the square is not re-put). A dead actor with a corpse keeps its slot, hidden at 0,0,0 (the original's
 * level 0xF), until the next cleanup frees a temporary one (0x1AE6A); a deleted one is freed now. */
/* [U6 orig] 0x1A081 on nuvie's actors (plan 106; the model's U6ObjList::Mem::slime): every live temporary slime 0x177
 * (0xE0-0xFF, on any level) takes the frame N 1 | E 2 | S 4 | W 8 of the squares (not wrapped) holding a live temporary
 * slime on the current level */
void U6Actor::u6_slime_frames()
{
    ActorManager *am = Game::get_game()->get_actor_manager();
    uint8 level = Game::get_game()->get_player()->get_actor()->get_z();
    static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };   // ds:01A2 / ds:01AA 0, 2, 4, 6
    for(int i = 0xE0; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(!a || a->get_obj_n() != 0x177 || !a->is_alive())
            continue;
        int bits = 0;
        for(int d = 0; d < 4; d++)
        {
            int x3 = a->get_x() + dx[d], y4 = a->get_y() + dy[d];
            for(int j = 0xE0; j < 0x100; j++)
            {
                Actor *b = am->get_actor((uint8)j);
                if(b && b->get_obj_n() == 0x177 && b->is_alive() && b->get_x() == x3 && b->get_y() == y4 && b->get_z() == level)
                    { bits |= 1 << d; break; }
            }
        }
        a->set_frame_n(bits);
    }
}

/* [U6 orig] plan 108b: the body objects of a dead actor that stays as a corpse (a horse's rear) */
void U6Actor::u6_drop_bodies()
{
    clear_surrounding_objs_list(true);
}

bool U6Actor::u6_dies(bool *refused, bool *keep_wt)
{
    U6ObjListBridge::get()->note_actor_lifetime(id_n);
    if(refused) *refused = false;
    if(keep_wt) *keep_wt = false;
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    bool active = bridge->active(); unsigned generation = bridge->generation();
    uint16 t = obj_n;
    const bool split_slime = active && bridge->f4c_slime.count(id_n);   // plan 109 §448 (actor_dies erases it)
    // (plan 109 §459: a member aboard - its record in record 0's inventory - dies by the same translation)
    if(active && (bridge->f4c_contained.count(id_n) || bridge->aboard_member(id_n)))
    {
        // [U6 orig] plan 109 §399 (stage 2-4): the death of a member whose record is a contained object (F4c-1 A) -
        // 0x2C2E5's branch reads the record's word (the block object's), not the hidden actor's type: the trial on a copy
        // decides (anything but the defined shape is its typed stop), then the record's death is made (f4c_a_dies) and
        // the member dies as any other: dead, hidden at the original's level 0xF, out of the roster (2C2E5:159-183;
        // slot 0 keeps its place there and is not translated here)
        Game *game = Game::get_game();
        Party *party = game->get_party();
        Player *player = game->get_player();
        if(refused) *refused = true;
        if(!is_in_party() || party->get_member_num(this) < 0)
            { bridge->f4c_a_stop("a lethal hit on a non-member"); return false; }
        // [U6 orig] plan 109 §451: roster[0] (ds:3533 == r) - 0x2C2E5:159 removes no slot (nor its selection erase), the
        // corpse and the move to level 0xF as any member's; the Avatar's raise follows (0x2A8DA -> 0x2A86A -> 0x1890C)
        const bool a_slot0 = party->get_member_num(this) == 0;
        bool defined = false;
        const char *dcls = bridge->f4c_a_death_class(this, &defined);
        if(!defined)
            { bridge->f4c_a_death_trial(this); return false; }
        // (plan 109 §451: the Avatar's record freed by its dead look - no corpse, record 1 on the free chain: the raise
        // 0x1890C then finds no corpse and the free chain holds the Avatar - not translated)
        if(a_slot0 && dcls && !strncmp(dcls, "defined: no corpse", 18))
            { bridge->f4c_a_stop("a lethal hit on roster slot 0 whose dead look frees the record (no corpse)"); return false; }
        const int w0 = bridge->model().objw[id_n];
        if(U6Sleep::saves_word(w0 & 0x3FF, false))
            u6_saved_word = (uint16)w0;                   // 0x2B5F9-0x2B60B on the record's word
        set_dead_flag(true);
        hp = 0;
        if(!bridge->f4c_a_dies(this) || generation != bridge->generation() || !bridge->active())
            return false;
        if(!a_slot0) { x = 0; y = 0; z = 0; }             // the original's level 0xF (not through U6Actor::move; slot 0 as u6_dies' own)
        hide();
        if(!a_slot0)
        {
            bool sel = player->u6_death_selected(this);
            if(sel) game->get_event()->u6_erase_any();
            party->remove_actor(this, true);
            if(sel)
                party->u6_party_mode(false);              // [U6 orig] 0x2C4DD: 0x13B62
        }
        if(!bridge->f4c_a_release(this) || generation != bridge->generation() || !bridge->active())   // plan 109 §447
            { if(refused) *refused = true; return false; }
        bridge->f4c_verify();
        if(refused) *refused = !bridge->active();
        return bridge->active();
    }
    // [U6 orig] 2C411 sets dead before 2B5A4 captures it and dismounts at 2B5CD.
    bool dismounted = false;
    if(t == OBJ_U6_HORSE_WITH_RIDER)
    {
        Game *g = Game::get_game();
        set_dead_flag(true); hp = 0;
        if(!static_cast<U6UseCode *>(g->get_usecode())->u6_dismount(this))
        {
            if(refused) *refused = true;
            return false;
        }
        if(generation != bridge->generation() || (active && !bridge->active()))
        {
            if(refused) *refused = true;
            return false;
        }
        dismounted = true;
        t = obj_n;
    }
    int ti = U6CanMoveTo::type_index(t);
    uint16 f = U6CanMoveTo::type_flags(ti);
    if(id_n == 0 || t == 0x1AF || t == 0x19C)
    {
        if(refused) *refused = dismounted;
        return false;
    }
    int dw = U6Death::death_word(t);
    bool deleted = !(dw >= 0 && !(f & 0x1000)) && ti >= 0 && (f & 0x1800);
    U6LList *inv = get_inventory_list();
    if(deleted)
    {
        if(id_n < 0xE0 && !Game::get_game()->get_actor_manager()->u6_reused_fixed(id_n) && !bridge->arma_ghost(id_n))
        {
            if(refused) *refused = dismounted;
            return false;
        }
        for(U6Link *k = inv ? inv->start() : NULL; k; k = k->next)
            if(((Obj *)k->data)->obj_n == 0x4C)
            {
                if(refused) *refused = dismounted;
                return false;
            }
    }
    Game *game = Game::get_game();
    Party *party = game->get_party();
    Player *player = game->get_player();
    MapCoord loc = get_location();
    bool slot0 = is_in_party() && party->get_member_num(this) == 0;
    // [U6 orig] 0x2B5F9-0x2B60B: only these appearances save the current full word. The rider branch skips it.
    if(U6Sleep::saves_word(t, dismounted))
        u6_saved_word = (obj_n & 0x3FF) | ((frame_n & 0x3F) << 10);
    set_dead_flag(true);                                  // before the things move (the torch's unready usecode)
    hp = 0;
    bool translated = bridge->actor_dies(this, dismounted);
    if(generation != bridge->generation())
    {
        if(refused) *refused = true;
        return false;
    }
    // [U6 orig] plan 109i-42 §75: the selected member's death in a gathering ran 0x13B62, whose loop gave it WT 1 (0x13BD1)
    bool kept = bridge->take_death_keep_wt(id_n);
    if(keep_wt) *keep_wt = kept;
    if(generation != bridge->generation() || (active && (!translated || !bridge->active())))
    {
        party->u6_pulled = -1;                            // plan 113l: refused after the pull - no removal follows
        if(refused) *refused = true;
        return false;
    }
    if(!translated)
    {
        if(t == OBJ_U6_HORSE)
            u6_drop_bodies();                             // [U6 orig] 0x1AC65(0x19613(a)) (plan 108b)
        // the rules on nuvie's objects (no shadow, or the model could not decide - nothing was changed then)
        bool blood = (ti >= 0 && (f & 0x2000)) || t == 0x187 || t == 0x188;
        if(blood)
        {
            Obj *bl = new_obj(0x152, U6ObjListBridge::code_rand() % 3, loc.x, loc.y, loc.z);
            bl->status |= OBJ_STATUS_TEMPORARY;
            obj_manager->add_obj(bl, true);
        }
        if(deleted)
        {
            while(inv && inv->start())                    // 0x1AC65: the things spilled on the square
            {
                Obj *c = (Obj *)inv->start()->data;
                obj_manager->moveto_map(c, loc);
            }
        }
        else
        {
            int w = dw >= 0 ? dw : (t | (frame_n << 10));
            Obj *body = new_obj(w & 0x3FF, (w >> 10) & 0x3F, loc.x, loc.y, loc.z);
            body->quality = id_n;
            body->status |= OBJ_STATUS_OK_TO_TAKE;
            if(id_n >= 0xE0)
                body->status |= OBJ_STATUS_TEMPORARY;
            obj_manager->add_obj(body, true);
            while(inv && inv->start())                    // 0x1B59D(8): each thing with its contents, flag 1
            {
                Obj *c = (Obj *)inv->start()->data;
                obj_manager->moveto_container(c, body, false);
                c->status |= OBJ_STATUS_OK_TO_TAKE;
            }
        }
        if(deleted)
            Game::get_game()->get_actor_manager()->clear_actor(this);
        if(t == 0x177)
            u6_slime_frames();                            // 0x1AC65's and 0x2B5A4's 0x1A081
    }
    if(!deleted)
    {
        if(!slot0 && !bridge->arma_ghost(id_n) && !bridge->death_stays(id_n))           // (plan 112e: 0x1AFFA's last 0x1B26F fails off the map chain - it stays)
        {
            x = 0; y = 0; z = 0;                          // the original's level 0xF (not through U6Actor::move)
        }
        hide();
    }
    // [U6 orig] plan 109 §448: a split slime's status 0x80 (the member's, 0x2C14F) - 0x2C2E5's roster search finds no
    // slot for it; nuvie's removal would still clear the control cheat (Party::remove_actor)
    if(split_slime && is_in_party() && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST death: split slime %d - status 0x80, no roster removal (the original finds no slot)\n", id_n);
    if(is_in_party() && !slot0 && !split_slime)
    {
        bool sel = party->u6_pulled != id_n && player->u6_death_selected(this); // plan 109 S14b-4 / S15b: 0x13B62's erase before the compression (2C2E5:167-171)
        if(sel) game->get_event()->u6_erase_any();
        party->remove_actor(this, true);
        if(sel)
            party->u6_party_mode(false);   // [U6 orig] 0x2C4DD: 0x13B62 (before the roster's compression there; plan 109i-41a-1b-2)
    }
    return true;
}
