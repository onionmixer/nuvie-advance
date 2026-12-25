/*
 *  EggManager.cpp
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

#include <list>
#include <cassert>
#include "nuvieDefs.h"
#include "Configuration.h"

#include "Actor.h"
#include "TileManager.h"
#include "ActorManager.h"
#include "U6misc.h"
#include "U6LList.h"
#include "EggManager.h"
#include "NuvieIOFile.h"
#include "GameClock.h"
#include "Game.h"
#include "Party.h"
#include "U6WorkTypes.h"
#include "U6objects.h" //needed for silver serpent exception
#include "Script.h" // [U6 orig] egg hatch warning hook
#include "Player.h"
#include "MapWindow.h"
#include "U6Actor.h"
#include "U6EggHatch.h"
#include "U6ObjListBridge.h"
#include "U6SilverHorn.h"
#include <algorithm>
#include <vector>

namespace {
struct EggObjectWatch
{
 EggManager *eggs; Obj *obj; uint64_t token;
 EggObjectWatch(EggManager *e, Obj *o) : eggs(e), obj(o), token(e->watch_object(o)) {}
 ~EggObjectWatch() { eggs->unwatch_object(obj,token); }
 bool alive() const { return eggs->object_alive(obj,token); }
};
}

/* ALWAYS means the time is unset, is unknown, or day and night are both set */
typedef enum
{
    EGG_HATCH_ALWAYS, EGG_HATCH_DAY, EGG_HATCH_NIGHT
} egg_hatch_time;
#define EGG_DAY_HOUR   06 /* first hour of the day */
#define EGG_NIGHT_HOUR 19 /* first hour of night */
#define EGG_HATCH_TIME(EQ) (EQ < 10) ? EGG_HATCH_ALWAYS \
                            : (EQ < 20) ? EGG_HATCH_DAY \
                            : (EQ < 30) ? EGG_HATCH_NIGHT : EGG_HATCH_ALWAYS;


EggManager::EggManager(Configuration *cfg, nuvie_game_t type, Map *m)
{
 config = cfg;
 gametype = type;
 map = m;
 actor_manager = NULL;
 obj_manager = NULL;
 not_spawning_actors = false;
 next_token = 0;
}

EggManager::~EggManager()
{

}

void EggManager::clean(bool keep_obj)
{
 egg_tokens.clear(); object_tokens.clear(); // the process serial is never reused after a load
 Egg *egg;
 std::list<Egg *>::iterator egg_iter;

 for(egg_iter = egg_list.begin(); egg_iter != egg_list.end();)
   {
    egg = *egg_iter;

   // eggs are always on the map now.
   // if(keep_obj == false)
   //   delete_obj(egg->obj);

    delete *egg_iter;
    egg_iter = egg_list.erase(egg_iter);
   }

}

void EggManager::add_egg(Obj *egg_obj)
{
 Egg *egg;

 if(egg_obj == NULL)
  return;
 if(egg_tokens.find(egg_obj) != egg_tokens.end()) return;

 egg = new Egg();
 egg->obj = egg_obj;

 egg_list.push_back(egg);
 egg_tokens[egg_obj] = ++next_token;

 return;
}


void EggManager::ensure_egg(Obj *egg_obj)
{
 if(!egg_obj) return;
 for(std::list<Egg *>::iterator i=egg_list.begin();i!=egg_list.end();++i)
   if((*i)->obj==egg_obj) return;
 add_egg(egg_obj);
}

void EggManager::remove_egg(Obj *egg_obj, bool keep_obj)
{
 egg_tokens.erase(egg_obj);
 std::list<Egg *>::iterator egg_iter;

 for(egg_iter = egg_list.begin(); egg_iter != egg_list.end();)
   {
    if((*egg_iter)->obj == egg_obj)
       {
        //if(keep_obj == false) eggs always on map now.

        //obj_manager->unlink_from_engine((*egg_iter)->obj);
        //delete_obj((*egg_iter)->obj);

        delete *egg_iter;
        egg_iter = egg_list.erase(egg_iter);
       }
    else ++egg_iter;
   }

 return;
}

uint64_t EggManager::egg_token(Obj *obj) const
{
 std::map<Obj *,uint64_t>::const_iterator it = egg_tokens.find(obj);
 return it == egg_tokens.end() ? 0 : it->second;
}

uint64_t EggManager::watch_object(Obj *obj)
{
 if(!obj) return 0;
 std::map<Obj *,Watch>::iterator it = object_tokens.find(obj);
 if(it == object_tokens.end())
   { Watch w = { ++next_token, 1 }; object_tokens[obj] = w; return w.token; }
 ++it->second.users;
 return it->second.token;
}

bool EggManager::object_alive(Obj *obj, uint64_t token) const
{
 std::map<Obj *,Watch>::const_iterator it = object_tokens.find(obj);
 return token && it != object_tokens.end() && it->second.token == token;
}

void EggManager::unwatch_object(Obj *obj, uint64_t token)
{
 std::map<Obj *,Watch>::iterator it = object_tokens.find(obj);
 if(it != object_tokens.end() && it->second.token == token && --it->second.users == 0) object_tokens.erase(it);
}

void EggManager::forget_object(Obj *obj)
{
 remove_egg(obj); // independent of current obj_n, including a retyped egg
 object_tokens.erase(obj);
}

void EggManager::set_egg_visibility(bool show_eggs)
{
 std::list<Egg *>::iterator egg_iter;

 for(egg_iter = egg_list.begin(); egg_iter != egg_list.end(); egg_iter++)
    (*egg_iter)->obj->set_invisible(!show_eggs);
}

namespace {
/* The engine side of U6EggHatch::Host: record numbers are actor ids (< 0x100) for monsters and 0x100 + n for the
 * objects this hatch created. */
struct NuvieEggHost : public U6EggHatch::Host
{
    ActorManager *am; ObjManager *om; bool no_actors;
    U6ObjListBridge *bridge; U6ObjListBridge::CallOwner owner; bool active;
    std::vector<Obj *> objs;
    std::map<int, int> omon;                            // plan 112r: id -> the object record a monster was made of
    bool seg_taken = false, seg_actor = true;
    int egg_rec = -1; std::vector<int> embryos;          // the egg's record and its embryos' (0x19D00 / 0x19D59)
    struct Pos { int x, y, z; }; std::map<int, Pos> gone; // [U6 orig] 0x1AC65 leaves the square of what it deletes: 0x366B0 goes on with it
    int walk = -1, cur = -1;                              // ds:06FB: the record after the embryo given out last; that embryo's record
    /* [U6 orig] plan 112r: with a free chain that hands out records in use the egg and its embryos can be written over while it
     * hatches: 0x366B0 reads them from the records each time, and 0x19D00 / 0x19D59 keep the next record when they give one out */
    bool live() const { return egg_rec >= 0 && !embryos.empty() && bridge->active() && bridge->model().free_link >= 0; }
    bool embryo(size_t e, const U6EggHatch::Egg &egg, U6EggHatch::Embryo &em)
    {
        if(!live()) return U6EggHatch::Host::embryo(e, egg, em);
        U6ObjList::Mem &mm = bridge->model();
        if(e > (size_t)U6ObjList::N) { bridge->u6_hang("egg", "0x19D59"); return false; }   // the embryos have become a list cycle
        cur = e == 0 ? embryos[0] : mm.child_from(egg_rec, walk);
        if(cur < 0) return false;
        walk = mm.nxt[cur];
        em.type = mm.objw[cur] & 0x3FF; em.flag40 = (mm.flags[cur] & 0x40) != 0;
        em.qty = mm.qty[cur] & 0xFF; em.quality = (mm.qty[cur] >> 8) & 0xFF;
        return true;
    }
    void now(U6EggHatch::Egg &egg, U6EggHatch::Embryo &em)
    {
        if(!live() || cur < 0) return;
        U6ObjList::Mem &mm = bridge->model();
        em.qty = mm.qty[cur] & 0xFF; em.quality = (mm.qty[cur] >> 8) & 0xFF;
        egg.x = mm.X(egg_rec); egg.y = mm.Y(egg_rec); egg.flags = mm.flags[egg_rec];
        egg.qty = mm.qty[egg_rec] & 0xFF; egg.quality = (mm.qty[egg_rec] >> 8) & 0xFF;
    }
    int om_rec(int id) const { std::map<int, int>::const_iterator i = omon.find(id); return i == omon.end() ? -1 : i->second; }
    int record(int id) { return om_rec(id) >= 0 ? om_rec(id) : id; }
    NuvieEggHost(ActorManager *a, ObjManager *o, bool na) : am(a), om(o), no_actors(na),
        bridge(U6ObjListBridge::get()), owner(bridge), active(bridge->active()), iterator_lost_id(-1) {}
    void require_current() { if(!owner.same() || (active && !bridge->active())) throw U6ObjListBridge::CallCancelled(owner); }
    Obj *O(int id) { if(om_rec(id) >= 0) return bridge->record_obj(om_rec(id)); return (id >= 0x100 && (size_t)(id - 0x100) < objs.size()) ? objs[id - 0x100] : NULL; }
    Actor *A(int id) { return (id >= 0 && id < 0x100) ? am->get_actor((uint8)id) : NULL; }
    int rnd(int a, int b) { int lo = std::min(a, b), hi = std::max(a, b); return lo + (int)(U6ObjListBridge::code_rand() % (hi - lo + 1)); }
    int create_object(int z, int y, int x, int q, int f, int w)
    {
        int m = (z == 0) ? 0x3FF : 0xFF;
        Obj *o = new Obj();
        o->obj_n = w & 0x3FF; o->frame_n = (w >> 10) & 0x3F;
        o->x = x & m; o->y = y & m; o->z = z;
        o->qty = q & 0xFF; o->quality = (q >> 8) & 0xFF;     // the original quantity word
        o->status = (f | 0x20) & 0xFF;                         // 0x1A867 adds 0x20 (temporary)
        om->add_obj(o, OBJ_ADD_TOP);                           // inserted before the square's other records
        if(o->obj_n == OBJ_U6_SILVER_SERPENT && seg_actor && A(q & 0xFF) && !gone.count(q & 0xFF)) // a body segment: qty = actor, quality = segment number
            A(q & 0xFF)->add_surrounding_obj(o);
        objs.push_back(o);
        U6ObjListBridge::get()->mirror_create_on_map(o, z, y, x, q, f, w);
        // [U6 orig] plan 112q: a segment made of an actor's record: 0x366B0 goes on with that number (366B0:118-137); 0x1A17E looks at
        // records above 0xFF only, so the serpent ends before it
        if(o->obj_n == OBJ_U6_SILVER_SERPENT && active && bridge->active() && bridge->f4c_consumed == o && bridge->obj_record(o) < 0)
            { seg_taken = true; return bridge->f4c_actor; }
        return 0x100 + (int)objs.size() - 1;
    }
    int create_monster(int z, int y, int x, int tf)
    {
        if(no_actors) return -1;
        uint16 t = tf & 0x7FFF;
        Actor *a = NULL;
        struct Pending {
            ActorManager *am; unsigned long long world; sint16 previous;
            Pending(ActorManager *a) : am(a), world(a->u6_native_generation), previous(a->u6_pending_serpent_qty) {}
            ~Pending() { if(am->u6_native_generation==world) am->u6_pending_serpent_qty=previous; }
        } pending(am);
        if(t == OBJ_U6_SILVER_SERPENT) am->u6_pending_serpent_qty = -2;   // segments come later (after placement)
        bool cancelled = false;
        bool ok = am->create_temp_actor(t, (tf & 0x8000) ? OBJ_STATUS_MUTANT : NO_OBJ_STATUS, x, y, z,
                                        ACTOR_ALIGNMENT_DEFAULT, 8, &a, true, &cancelled);
        require_current(); // Lua has returned; cancel the borrowed pure core before reading its old Actor.
        if(cancelled) throw U6ObjListBridge::CallCancelled(owner);
        seg_actor = true;
        if(!ok && bridge->omon_last >= 0)                      // plan 112r: made of an object record
        {
            objs.push_back(NULL); seg_actor = false;
            const int id = 0x100 + (int)objs.size() - 1;
            omon[id] = bridge->omon_last;
            return id;
        }
        if(ok && a) gone.erase(a->get_actor_num());            // (the number of one this hatch deleted, given out again)
        return (ok && a) ? a->get_actor_num() : -1;
    }
    bool has_children(int id)
    {
        if(A(id)) { U6LList *inv = A(id)->get_inventory_list(); return inv && inv->start(); }
        Obj *o = O(id); return o && o->container && o->container->start();
    }
    void destroy(int id)
    {
        Pos p; position(id, p.x, p.y, p.z); gone[id] = p;
        if(om_rec(id) >= 0) { bridge->omon_unmake(om_rec(id)); require_current(); return; }
        U6ObjListBridge::get()->mirror_delete(A(id) ? id : -1, A(id) ? NULL : O(id));
        Actor *a = A(id);
        if(a)
        {
            // 0x1AC65: the children are spilled first - each one in turn to the front of the actor's square
            U6LList *inv = a->get_inventory_list();
            while(inv && inv->start())
            {
                Obj *c = (Obj *)inv->start()->data;
                if(!a->inventory_remove_obj(c, false)) break;
                c->x = a->get_x(); c->y = a->get_y(); c->z = a->get_z();
                om->add_obj(c, OBJ_ADD_TOP);
            }
            am->clear_actor(a);
            return;
        }
        Obj *o = O(id);
        if(o) { om->remove_obj_from_map(o); delete_obj(o); objs[id - 0x100] = NULL; }
    }
    void position(int id, int &x, int &y, int &z)
    {
        const std::map<int, Pos>::const_iterator g = gone.find(id);
        if(g != gone.end()) { x = g->second.x; y = g->second.y; z = g->second.z; return; }
        if(A(id)) { x = A(id)->get_x(); y = A(id)->get_y(); z = A(id)->get_z(); return; }
        Obj *o = O(id); x = o ? o->x : 0; y = o ? o->y : 0; z = o ? o->z : 0;
    }
    bool can_move_to(int y, int x, int id)
    {
        int px, py, pz; position(id, px, py, pz);
        if(om_rec(id) >= 0) { const int ok = bridge->omon_can(om_rec(id), x, y); require_current(); return ok == 1; }
        if(!A(id) && !O(id)) return false;
        // [U6 orig] ds:17B4 (avoid danger) is 0 here: only the walks 0x29046 / 0x291E0 set it, and both clear it before
        // they return (plan 109i-42 §114-j; also 0 in the original memory image) - the placement does not avoid danger
        return U6Actor::u6_can_place(A(id), O(id), (uint16)x, (uint16)y, (uint8)pz, false);
    }
    int iterator_lost_id; // plan 109i-42 §114-j: the last relocation's 0x12F9B rewrote the embryo iterator
    void relocate(int z, int y, int x, int id)
    {
        int m = (z == 0) ? 0x3FF : 0xFF;
        iterator_lost_id = -1;
        if(om_rec(id) >= 0) { bridge->omon_move(om_rec(id), x, y); require_current(); return; }
        Actor *a = A(id);
        if(a)
        {
            if(a->get_obj_n() == OBJ_U6_SILVER_SERPENT)       // 0x1B26F: a serpent head moves one orthogonal step only
            {
                static const sint8 dx8[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, dy8[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
                int dx = a->get_x() - x, dy = a->get_y() - y, f = a->get_frame_n() & 7;
                if(!((dx == 0 || dy == 0) && (dx != 0 || dy != 0) && abs(dx) < 2 && abs(dy) < 2 && (dx8[f] != dx || dy8[f] != dy)))
                    return;
            }
            // decided on the destination before nuvie's move and its hazard Lua (12CCD looks for the boots first)
            bool swamp = bridge->egg_place_swamp(id, z, y & m, x & m);
            require_current(); // its unsupported case stops the shadow before anything moves
            bool moved = a->move((uint16)(x & m), (uint16)(y & m), (uint8)z, ACTOR_FORCE_MOVE);
            require_current(); // plan 109i-42 §114-h: the move's map damage / hazard Lua has returned
            if(swamp && moved && a->get_x() == (x & m) && a->get_y() == (y & m) && a->get_z() == z)
                iterator_lost_id = id;
            return;
        }
        Obj *o = O(id);
        if(o) { om->move(o, (uint16)(x & m), (uint16)(y & m), (uint8)z); U6ObjListBridge::get()->mirror_relocate_obj(o); }
    }
    int objw(int id)
    {
        if(gone.count(id)) return 0;                           // (0x1AC65 cleared it)
        if(A(id)) return (A(id)->get_obj_n() & 0x3FF) | (A(id)->get_frame_n() << 10);
        Obj *o = O(id); return o ? ((o->obj_n & 0x3FF) | (o->frame_n << 10)) : 0;
    }
    void set_objw(int id, int w)
    {
        if(om_rec(id) >= 0) { bridge->omon_word(om_rec(id), w); return; }
        U6ObjListBridge::get()->mirror_objw(A(id) ? id : -1, A(id) ? NULL : O(id), w);
        if(A(id)) { if(!gone.count(id)) A(id)->set_frame_n((uint16)((w >> 10) & 0x3F)); return; }
        Obj *o = O(id); if(o) o->frame_n = (w >> 10) & 0x3F;
    }
    void clear_temporary(int id)
    {
        if(A(id)) { U6ObjListBridge::get()->mirror_clear_temporary_actor(A(id)); return; }   // plan 112q
        Obj *o = O(id);
        if(o && o->is_temporary()) { o->set_temporary(false); om->temp_obj_list_remove(o); }
        if(o) U6ObjListBridge::get()->mirror_clear_temporary(o);
    }
    void set_quality(int id, int q)
    {
        if(om_rec(id) >= 0) { uint16_t &w = bridge->model().qty[om_rec(id)]; w = (w & 0xFF) | ((q & 0xFF) << 8); if(O(id)) O(id)->quality = q & 0xFF; return; }
        U6ObjListBridge::get()->mirror_quality(A(id) ? id : -1, A(id) ? NULL : O(id), q); Obj *o = O(id); if(o) o->quality = q & 0xFF;
    }
    int alignment_bits(int id)
    {
        if(om_rec(id) >= 0) return bridge->ds_get(0x9FAB + om_rec(id)) & 0x60;
        Actor *a = A(id);
        if(!a || a->get_alignment() == ACTOR_ALIGNMENT_DEFAULT) return 0;
        return ((a->get_alignment() - 1) & 3) << 5;
    }
    void set_alignment_bits(int id, int bits) { if(om_rec(id) >= 0) { bridge->omon_own(om_rec(id), bits, -1); require_current(); return; } U6ObjListBridge::get()->mirror_alignment(id, bits); if(A(id)) A(id)->set_alignment((uint8)(((bits & 0x60) >> 5) + 1)); }
    // [U6 orig] 0x366B0 (0x36BB5 / 0x36BFC): the worktype ds:3544 and the combat mode ds:9E35 get the same byte, raw -
    // also for a monster the hatch has just deleted (place() failed; the save writes the freed slot's bytes). Plan 109
    // S8a: nuvie's U6Actor::set_worktype restored the freed slot's obj_n (plan 101) and wrote no combat mode.
    void set_worktype(int id, int wt) { if(om_rec(id) >= 0) { bridge->omon_vine(om_rec(id), -1, wt); require_current(); return; } Actor *a = A(id); if(a) { a->u6_set_worktype_byte((uint8)wt); a->u6_set_combat_mode_byte((uint8)wt); } }
    // [U6 orig] 0x36C10-0x36C2F: only the movement flags' low 3 bits (plan 102a; nuvie's set_direction also turned the
    // frame and the body) - nuvie's direction follows for the Lua that keeps its walking state there
    void set_direction_bits(int id, int d)
    {
        if(om_rec(id) >= 0) { bridge->omon_vine(om_rec(id), d & 7, -1); require_current(); return; }   // (a vine: 0x366B0 asks for a number below 0x100 at the hatched ones only)
        Actor *a = A(id);
        if(!a) return;
        a->set_u6_move_dir((sint8)(d & 7));
        static_cast<U6Actor *>(a)->u6_set_dir_state((uint8)((d & 7) / 2));
    }
    bool placement_iterator_lost(int id) { bool lost = iterator_lost_id == id; iterator_lost_id = -1; return lost; }
    void double_stats(int id)
    {
        Actor *a = A(id);
        if(!a) return;
        a->set_strength((uint8)(a->get_strength() << 1)); a->set_dexterity((uint8)(a->get_dexterity() << 1));
        a->set_intelligence((uint8)(a->get_intelligence() << 1));
    }
};
}

/* [U6 orig] 0x3525F: keep the temporary placement object separate from the serpent body creation host. */
int EggManager::u6_silver_horn()
{
 Game *game = Game::get_game();
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 struct HornHost : U6SilverHorn::Host
 {
    EggManager *eggs; ActorManager *am; ObjManager *om; U6ObjListBridge *bridge;
    U6ObjListBridge::CallOwner owner;
    bool active, transaction, probe_done;
    struct Owned { Obj *obj; uint64_t token; int rec; bool taken; };   // rec: plan 112r: made of this actor's record; taken: of a record in use
    std::vector<Owned> objs;
    HornHost(EggManager *e, ActorManager *a, ObjManager *o, U6ObjListBridge *b)
        : eggs(e), am(a), om(o), bridge(b), owner(b), active(b->active()), transaction(false), probe_done(false) {}
    ~HornHost()
    {
        finish();
        for(size_t i=0;i<objs.size();++i) eggs->unwatch_object(objs[i].obj,objs[i].token);
    }
    void finish() { if(transaction) { transaction = false; if(owner.same()) bridge->horn_end(); } }
    bool ok() { return owner.same() && (!active || bridge->active()) && (probe_done || objs.empty() || objs[0].rec >= 0 || object(0x100)); }
    bool prepare()
    {
        if(active)
        {
            MapCoord c = Game::get_game()->get_player()->get_actor()->get_location();
            transaction = bridge->horn_prepare(c.x,c.y,c.z); return transaction;
        }
        return true;
    }
    Obj *object(int id)
    {
        if(!owner.same() || id<0x100 || (size_t)(id-0x100)>=objs.size()) return NULL;
        const Owned &o=objs[id-0x100];
        return eggs->object_alive(o.obj,o.token) ? o.obj : NULL;
    }
    int keep(Obj *o, bool taken = false)
    {
        // [U6 orig] plan 112r: a map creation can take an actor's record: the command goes on with that number (nuvie's object is consumed)
        const int rec = active && bridge->active() && bridge->obj_record(o) < 0 && bridge->f4c_consumed == o ? bridge->f4c_actor : -1;
        Owned entry={o,eggs->watch_object(o),rec,taken}; objs.push_back(entry); return 0x100+(int)objs.size()-1;
    }
    int rec(int id) const { return id >= 0x100 && (size_t)(id-0x100) < objs.size() ? objs[id-0x100].rec : -1; }
    int actor_word(int a)
    {
        if(active) return bridge->model().objw[a]; // includes dead original words which nuvie hides
        Actor *actor = am->get_actor((uint8)a);
        return actor->get_obj_n()|(actor->get_frame_n()<<10);
    }
    int random(int a, int b) { int lo = std::min(a,b), hi = std::max(a,b); return lo+(int)(U6ObjListBridge::code_rand()%(hi-lo+1)); }
    int create_map(int q, int type, const uint8_t p[3])
    {
        Obj *o = new Obj(); o->obj_n = type; o->frame_n = 0;
        int x = p[0]|((p[1]&3)<<8), y = ((p[1]|(p[2]<<8))>>2)&0x3FF, z = p[2]>>4;
        int mask = z == 0 ? 0x3FF : 0xFF;
        o->x = x&mask; o->y = y&mask; o->z = z;
        o->qty = q&0xFF; o->quality = (q>>8)&0xFF; o->status = OBJ_STATUS_TEMPORARY;
        om->add_obj(o,OBJ_ADD_TOP);
        if(type == OBJ_U6_EGG) eggs->add_egg(o);
        const bool taken = active && bridge->active() && bridge->model().free_link >= 0 && bridge->model().alloc_kind(bridge->model().obj_free,NULL) != 0;
        bridge->mirror_create_on_map(o,z,y,x,q,0,type);
        return keep(o,taken); // never attach the probe to actor1's surrounding objects
    }
    int create_in(int parent, int q, int flags, int type)
    {
        const int pr = rec(parent);
        Obj *container = pr >= 0 ? NULL : object(parent);
        if(!container && pr < 0) return -1;
        Obj *o = new Obj(); o->obj_n = type; o->frame_n = 0;
        o->qty = q&0xFF; o->quality = (q>>8)&0xFF; o->status = flags|OBJ_STATUS_TEMPORARY;
        if(pr >= 0) { am->get_actor((uint8)pr)->inventory_add_object_nostack(o); o->set_ok_to_take(false); o->set_temporary(true); }
        else om->moveto_container(o,container,false);
        bridge->mirror_create_in(o,container,q,flags,type,pr);
        return keep(o);
    }
    bool can_move(int y, int x, int id)
    {
        Obj *o = object(id);
        if(active) return bridge->horn_can_move(o,x,y,rec(id));
        // [U6 orig] 0x3525F: can_move_to with ds:17B4 = 0 (only the walks 0x29046 / 0x291E0 set it; plan 109i-42 §114-k)
        return o && U6Actor::u6_can_place(NULL,o,(uint16)x,(uint16)y,o->z,false);
    }
    void hatch(int id)
    {
        if(rec(id) >= 0) { if(ok()) eggs->u6_hatch(NULL,false,rec(id)); return; }   // plan 112r
        Obj *egg = object(id);
        if(ok() && egg)
        {
            bool ran=eggs->u6_hatch(egg,false);
            // The original only increments generated after hatch. A deleted egg
            // still counts; native visibility must not touch its old allocation.
            if(ok() && ran && object(id)==egg && eggs->egg_token(egg) && egg->obj_n==OBJ_U6_EGG)
                egg->set_invisible(Game::get_game()->are_cheats_enabled() ? !om->is_showing_eggs() : true);
        }
        // Armageddon returns before the original flags|=0x42, so its new egg stays at flags0x20.
    }
    void destroy(int id)
    {
        if(id==0x100) probe_done=true;
        if(rec(id) >= 0) { if(owner.same()) bridge->made_gone(rec(id)); return; }   // plan 112r
        Obj *o = object(id);
        // reset can retire the model without disposing of the native world.
        // Only this scope's still-live probe can be reclaimed there; a reader's
        // native clean invalidates its physical watch before any address reuse.
        if(!o && id==0x100 && !bridge->active() && !objs.empty()
           && eggs->object_alive(objs[0].obj,objs[0].token)) o=objs[0].obj;
        if(!o) return;
        if(owner.same()) { if(objs[id-0x100].taken) bridge->made_gone(bridge->obj_record(o)); else bridge->mirror_delete(-1,o); }
        om->unlink_from_engine(o,false); delete_obj(o); objs[id-0x100].obj = NULL;
    }
    void message(int) {} // the Use handler prints the original message after this connection has verified
 } host(this,actor_manager,obj_manager,bridge);
 if(host.active) bridge->sync_payload();
 MapCoord centre = game->get_player()->get_actor()->get_location();
 int result = U6SilverHorn::use(host,centre.x,centre.y,centre.z);
 host.finish();
 if(!host.ok()) return U6SilverHorn::ABORTED;
 if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST horn: result %d\n",result);
 return result;
}

/* [U6 orig] egg_spawn 0x366B0 through U6EggHatch (checked against the original machine code: Unicorn replay,
 * tools/compare/u6_egghatch_check.py). nuvie's eggs keep the original bytes: an egg is stackable (0x1B687), so
 * the loader merged quality into qty - the probability is the low byte. Embryos are in the container in load order
 * (plan 109 §513 R2b-2c-5 S1a: Obj::add_loaded); the original walks them in list (= load) order. */
// rec (plan 112r): the egg is actor record rec (0x366B0 asks for no kind of number); egg_obj NULL then
bool EggManager::u6_hatch(Obj *egg_obj, bool teleport, int rec)
{
 Game *game = Game::get_game();
 if(rec < 0 && !egg_token(egg_obj)) return false; // test registration before dereferencing a borrowed pointer
 EggObjectWatch watch(this,egg_obj);
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 U6ObjListBridge::CallOwner owner(bridge);
 U6ObjListBridge::CodeScope code(bridge, U6RefCode::H_HATCH); // plan 113s S3: 0x366B0
 if(!code.ok) return false;
 const bool was_active = bridge->active();
 U6EggHatch::Egg egg;
 std::vector<int> embryo_recs;
 if(rec >= 0)
 {
   if(!was_active) return false;
   U6ObjList::Mem &mm = bridge->model();
   egg.x = mm.X(rec); egg.y = mm.Y(rec); egg.z = mm.Z(rec); egg.qty = mm.qty[rec] & 0xFF; egg.quality = (mm.qty[rec] >> 8) & 0xFF; egg.flags = mm.flags[rec];
   for(int c2 = mm.first_child(rec); c2 >= 0; c2 = mm.next_child(rec, c2))
   {
     U6EggHatch::Embryo em = { mm.objw[c2] & 0x3FF, mm.qty[c2] & 0xFF, (mm.qty[c2] >> 8) & 0xFF, (mm.flags[c2] & 0x40) != 0 };
     egg.embryos.push_back(em); embryo_recs.push_back(c2);
   }
 }
 else
 {
 egg.x = egg_obj->x; egg.y = egg_obj->y; egg.z = egg_obj->z;
 egg.qty = egg_obj->qty & 0xFF; egg.quality = egg_obj->quality; egg.flags = egg_obj->status;
 }
 if(rec < 0 && egg_obj->container)
   for(U6Link *link = egg_obj->container->start(); link != NULL; link = link->next)
   {
     Obj *e = (Obj *)link->data;
     U6EggHatch::Embryo em = { e->obj_n, obj_manager->is_stackable(e) ? (e->qty & 0xFF) : e->qty, e->quality, (e->status & 0x40) != 0 };
     egg.embryos.push_back(em);
   }
 U6EggHatch::Context c;
 c.hour = game->get_clock()->get_hour();
 c.armageddon = game->is_armageddon();
 c.teleport = teleport;
 // [U6 orig] 0x2B379..0x2B397: the box kept clear is around the centre ds:2C56/2C58 (the telescope's view while it
 // looks, plan 109i-32), not the leader record
 uint16 cx, cy;
 game->get_map_window()->u6_effect_centre(cx, cy);
 c.leader_x = cx; c.leader_y = cy;
 c.gargoyle_rule = false; // a gargoyle in the party, or actor 1 carrying the amulet of submission (0x4C)
 Party *party = game->get_party();
 for(uint8 m = 0; m < party->get_party_size() && !c.gargoyle_rule; m++)
 {
   Actor *pa = party->get_actor(m);
   // [U6 orig] plan 109 §389 (F4c-1 A): 366B0.c:37-41 reads the roster records' words - a contained object's word for a
   // member whose record a block read took
   int pt = pa ? pa->get_obj_n() : 0;
   { int aw, af; bool ab, ac; if(pa && bridge->f4c_a_info(pa, &aw, &af, &ab, &ac)) pt = aw; }
   if(pa && (pt == OBJ_U6_GARGOYLE || pt == OBJ_U6_WINGED_GARGOYLE)) { c.gargoyle_rule = true; break; }
   U6LList *inv = actor_manager->get_actor(1)->get_inventory_list();
   for(U6Link *l = inv ? inv->start() : NULL; l != NULL; l = l->next)
     if(((Obj *)l->data)->obj_n == OBJ_U6_AMULET_OF_SUBMISSION) c.gargoyle_rule = true;
 }
 NuvieEggHost host(actor_manager, obj_manager, not_spawning_actors && game->are_cheats_enabled());
 bool evil = false;
 if(rec < 0 && bridge->active())
 {
   // [U6 orig] 0x366B0 walks the egg's direct children in list order (0x19D00 / 0x19D59): with the shadow list the
   // embryos are taken in the model's order, each record bound to one of the egg's objects with the same type,
   // count byte, quality and flag 0x40 (plan 105); anything else stops the shadow and nuvie's order stays
   int er = bridge->obj_record(egg_obj);
   if(er < 0) bridge->stop("egg without a record");
   else
   {
     U6ObjList::Mem &mm = bridge->model();
     std::vector<U6EggHatch::Embryo> ordered;
     const char *why = NULL;
     for(int c2 = mm.first_child(er); c2 >= 0 && !why; c2 = mm.next_child(er, c2))
     {
       Obj *e = bridge->record_obj(c2);
       // [U6 orig] plan 109 §389 (F4c-1 A): an embryo record below 0x100 - a party member's record a block read made this
       // item: 0x366B0 reads its word, flags and quantity as any embryo's and writes nothing to it; nuvie's object is
       // the block's one, kept in the egg unbound
       if(!e && c2 >= 1 && c2 < 0x100 && bridge->f4c_contained.count(c2) && bridge->f4c_a_valid(c2))
         e = bridge->f4c_contained[c2];
       if(!e || e->get_container_obj() != egg_obj) { why = "egg: an embryo record is not one of the egg's objects"; break; }
       U6EggHatch::Embryo em = { e->obj_n, obj_manager->is_stackable(e) ? (e->qty & 0xFF) : e->qty, e->quality, (e->status & 0x40) != 0 };
       if((mm.objw[c2] & 0x3FF) != em.type || (mm.qty[c2] & 0xFF) != (em.qty & 0xFF) || ((mm.qty[c2] >> 8) & 0xFF) != em.quality
          || ((mm.flags[c2] & 0x40) != 0) != em.flag40)
         { why = "egg: an embryo differs from its record"; break; }
       ordered.push_back(em); embryo_recs.push_back(c2);
     }
     if(!why && ordered.size() != egg.embryos.size())
       why = "egg: the egg holds other objects than its records";
     if(why) bridge->stop(why);
     else egg.embryos = ordered;
   }
 }
 host.egg_rec = rec >= 0 ? rec : bridge->active() ? bridge->obj_record(egg_obj) : -1; host.embryos = embryo_recs;
 bridge->txn_begin(U6OL_EGG);
 if(!owner.same() || (was_active && !bridge->active()) || (rec < 0 && !watch.alive()))
   { if(owner.same()) bridge->txn_end(); return false; }
 bool ran;
 try { ran = U6EggHatch::hatch(host, c, egg, evil); }
 catch(const U6ObjListBridge::CallCancelled &)
   { if(owner.same()) bridge->txn_end(); return false; } // never unwind through a Lua C leaf
 if(host.seg_taken && owner.same() && bridge->active()) bridge->serpents_trim(); // plan 112q
 if(owner.same()) bridge->txn_end();
 if(!owner.same() || (was_active && !bridge->active()) || (rec < 0 && !watch.alive())) return ran;
 if(rec >= 0)
 {
   if(ran)
   {
     bridge->mirror_egg_hatched(rec);
     game->get_script()->call_egg_hatched(egg.x, egg.y, egg.z, evil);
   }
   return ran;
 }
 if(ran && egg_token(egg_obj) && egg_obj->obj_n == OBJ_U6_EGG)
 {
   bridge->mirror_egg_hatched(egg_obj);
   egg_obj->status |= OBJ_STATUS_EGG_ACTIVE; // the original also sets 0x02; nuvie keeps the egg's visibility for the cheat
   game->get_script()->call_egg_hatched(egg_obj->x, egg_obj->y, egg_obj->z, evil); // [U6 orig] 0x366B0:196 warning
 }
 return ran;
}

/* [U6 orig] egg selection 0x36D4E, run from the cache refresh 0x18146 when the cache origin (x-16 & ~7, y-16 & ~7)
 * or the level changes, and again with the teleport flag ds:28A0 after a teleport (0x18668) - ObjManager::u6_update.
 * The refresh's cleanup 0x1AE6A (ObjManager::u6_cleanup) has already cleared the 'active' bit of permanent eggs
 * outside. The active model uses the actual shared numeric area cursor; native compatibility keeps a registered
 * snapshot, rechecking eligibility and registration before every access after Lua. */
void EggManager::u6_spawn_eggs(uint16 x, uint16 y, uint16 z, bool teleport)
{
 U6ObjListBridge *bridge = U6ObjListBridge::get();
 U6ObjListBridge::CallOwner owner(bridge);
 const bool was_active = bridge->active();
 auto current = [&]() { return owner.same() && (!was_active || bridge->active()); };
 int ox = (x - 0x10) & 0x3F8, oy = (y - 0x10) & 0x3F8;
 if(Game::get_game()->is_armageddon()) return;
 if(was_active)
 {
   U6ObjList::Mem &m = bridge->model();
   for(int r = m.area_first(oy+0x27,ox+0x27,oy,ox); r >= 0; r = m.area_next())
   {
     if((m.objw[r]&0x3FF) != OBJ_U6_EGG || m.Z(r) != m.level) continue;
     if(!teleport && abs(m.X(r)-m.ctr_x) <= 8 && abs(m.Y(r)-m.ctr_y) <= 8 && !(m.flags[r]&0x20)) continue;
     if(r < 0x100 && bridge->f4c_actors.count(r)) { u6_hatch(NULL,teleport,r); if(!current()) return; continue; }   // plan 112r
     Obj *o = bridge->record_obj(r);
     if(!o || !egg_token(o) || bridge->obj_record(o) != r)
       { bridge->stop("egg selection: record has no live native egg binding"); return; }
     // A live registration proves memory liveness; validate the original payload before using it.
     if(o->obj_n != OBJ_U6_EGG || !o->is_on_map() || !obj_manager->u6_resident(o)
        || o->x != m.X(r) || o->y != m.Y(r) || o->z != m.Z(r)
        || (o->obj_n|(o->frame_n<<10)) != m.objw[r] || (o->qty&0xFF) != (m.qty[r]&0xFF)
        || o->quality != ((m.qty[r]>>8)&0xFF) || ((o->status^m.flags[r])&0x60))
       { bridge->stop("egg selection: native egg differs from current record"); return; }
     u6_hatch(o,teleport);
     if(!current()) return;
     // Do not restore/snapshot this cursor: a deletion, reuse or nested area search is visible to 19DCD.
   }
   return;
 }
 struct Entry { Obj *obj; uint64_t token; uint16 x,y; };
 std::vector<Entry> eggs;
 for(std::list<Egg *>::iterator e = egg_list.begin(); e != egg_list.end(); e++)
 {
   Obj *o = (*e)->obj;
   bool inside = o->z == z && o->x >= ox && o->x <= ox + 0x27 && o->y >= oy && o->y <= oy + 0x27;
   // [U6 orig] plan 109i-40a: 0x36D4E finds the eggs with the list's box search 0x19E9E (BBC8/BBCA .. +0x27), so an
   // egg of a block written out (outside the window - the cache box can reach past the window's edge) is not there
   if(inside && o->obj_n == OBJ_U6_EGG && o->is_on_map() && obj_manager->u6_resident(o))
     { Entry entry = { o,egg_token(o),o->x,o->y }; eggs.push_back(entry); }
 }
 std::stable_sort(eggs.begin(), eggs.end(), [](const Entry &a, const Entry &b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
 for(size_t i = 0; i < eggs.size(); i++)
 {
   Obj *o = eggs[i].obj;
   if(!eggs[i].token || egg_token(o) != eggs[i].token) continue;
   if(o->obj_n != OBJ_U6_EGG || !o->is_on_map() || !obj_manager->u6_resident(o)
      || o->z != z || o->x < ox || o->x > ox+0x27 || o->y < oy || o->y > oy+0x27) continue;
   if(teleport || abs((int)o->x - (int)x) > 8 || abs((int)o->y - (int)y) > 8 || (o->status & OBJ_STATUS_TEMPORARY))
     u6_hatch(o, teleport);
   // egg_hatched is Lua: a new load owns a different list, even if its allocations reuse these addresses.
   if(!current()) return;
 }
}

void EggManager::spawn_eggs(uint16 x, uint16 y, uint8 z, bool teleport)
{
 std::list<Egg *>::iterator egg;
 sint16 dist_x, dist_y;
 uint8 hatch_probability;

 if(gametype == NUVIE_GAME_U6)
 {
   u6_spawn_eggs(x, y, z, teleport);
   return;
 }

 for(egg = egg_list.begin(); egg != egg_list.end();)
   {
    uint8 quality = (*egg)->obj->quality;
    dist_x = abs((sint16)(*egg)->obj->x - x);
    dist_y = abs((sint16)(*egg)->obj->y - y);

    //Deactivate eggs that are more than 20 tiles from player.
    if(((*egg)->obj->status & OBJ_STATUS_EGG_ACTIVE) && ( (*egg)->obj->z != z || (dist_x >= 20 || dist_y >= 20) ) )
    {
    	(*egg)->obj->status &= (0xff ^ OBJ_STATUS_EGG_ACTIVE);
    	DEBUG(0,LEVEL_DEBUGGING, "Reactivate egg at (%x,%x,%d)\n", (*egg)->obj->x, (*egg)->obj->y, (*egg)->obj->z);
    }

    if(dist_x < 20 && dist_y < 20 && (*egg)->obj->z == z
       && (dist_x > 8 || dist_y > 8 || !Game::get_game()->is_orig_style() || teleport))
      {

       if(((*egg)->obj->status & OBJ_STATUS_EGG_ACTIVE) == 0)
         {
          (*egg)->obj->status |= OBJ_STATUS_EGG_ACTIVE;

          hatch_probability = U6ObjListBridge::code_rand()%100;
          DEBUG(0,LEVEL_DEBUGGING,"Checking Egg (%x,%x,%x). Rand: %d Probability: %d%%",(*egg)->obj->x, (*egg)->obj->y, (*egg)->obj->z,hatch_probability,(*egg)->obj->qty);

          DEBUG(1,LEVEL_DEBUGGING," Align: %s", get_actor_alignment_str(quality % 10));

          if(quality < 10)      DEBUG(1,LEVEL_DEBUGGING," (always)");    // 0-9
          else if(quality < 20) DEBUG(1,LEVEL_DEBUGGING," (day)");       // 10-19
          else if(quality < 30) DEBUG(1,LEVEL_DEBUGGING," (night)");     // 20-29
          else if(quality < 40) DEBUG(1,LEVEL_DEBUGGING," (day+night)"); // 30-39
          DEBUG(1,LEVEL_DEBUGGING,"\n");
          spawn_egg((*egg)->obj, hatch_probability);
         }
      }

    egg++;
   }

 return;
}


bool EggManager::spawn_egg(Obj *egg, uint8 hatch_probability)
{
 U6Link *link;
 uint16 i;
 Obj *obj, *spawned_obj;
 uint16 qty;
 uint8 hour = Game::get_game()->get_clock()->get_hour();
 uint8 alignment = egg->quality % 10;
 bool evil_spawned = false; // [U6 orig] egg_spawn 0x366B0 bVar6: an EVIL/CHAOTIC actor hatched from a non-temporary egg
 
    // check time that the egg will hach
    egg_hatch_time period = EGG_HATCH_TIME(egg->quality);
    if( period==EGG_HATCH_ALWAYS
        || (period==EGG_HATCH_DAY && hour>=EGG_DAY_HOUR && hour<EGG_NIGHT_HOUR)
        || (period==EGG_HATCH_NIGHT && !(hour>=EGG_DAY_HOUR && hour<EGG_NIGHT_HOUR)) )
    {
      if(egg->container == NULL)
      {
        DEBUG(1,LEVEL_WARNING," egg at (%x,%x,%x) does not contain any embryos!", egg->x, egg->y, egg->z);
      }
          // check random probability that the egg will hatch
          if((egg->qty == 100 || hatch_probability <= egg->qty) && egg->container)  // Hatch the egg.
            {
             assert(egg->container);
             for(link = egg->container->start(); link != NULL; link = link->next)
               {
                obj = (Obj *)link->data;
                qty = obj->qty;

                if(gametype == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_SILVER_SERPENT) //U6 silver serpents only hatch once per egg.
                  qty = 1;

                for(i = 0; i < qty; i++)
                 {
				  if((gametype == NUVIE_GAME_U6 && (obj->obj_n >= OBJ_U6_GIANT_RAT || obj->obj_n == OBJ_U6_CHEST))
						  || obj->quality != 0) /* spawn temp actor we know it's an actor if it has a non-zero worktype. */
				  {
					if((not_spawning_actors && Game::get_game()->are_cheats_enabled())
					   || Game::get_game()->is_armageddon())
						break;
				  	// group new actors randomly if egg space already occupied
				  	Actor *prev_actor = actor_manager->get_actor(egg->x, egg->y, egg->z);
				  	Actor *new_actor = NULL;
				  	MapCoord actor_loc = MapCoord(egg->x, egg->y, egg->z);
				  	if(prev_actor)
				  	{
				  		if(prev_actor->get_obj_n() != obj->obj_n
				  				|| !actor_manager->toss_actor_get_location(egg->x, egg->y, egg->z, 3, 2, &actor_loc)
				  				|| !actor_manager->toss_actor_get_location(egg->x, egg->y, egg->z, 2, 3, &actor_loc))
				  									actor_manager->toss_actor_get_location(egg->x, egg->y, egg->z, 4, 4, &actor_loc);
				  	}
				  	uint8 worktype = get_worktype(obj);
				  	// [U6 orig] egg_spawn 0x366B0: a silver serpent hatches with embryo_qty + 1 body segments (U6Actor::init_new_silver_serpent)
				  	if(gametype == NUVIE_GAME_U6 && obj->obj_n == OBJ_U6_SILVER_SERPENT)
				  		actor_manager->u6_pending_serpent_qty = (sint16)obj->qty;
				  	bool created = actor_manager->create_temp_actor(obj->obj_n,obj->status,actor_loc.x,actor_loc.y,actor_loc.z,alignment,worktype,&new_actor);
				  	actor_manager->u6_pending_serpent_qty = -1;
				  	if(created && new_actor && !(egg->status & OBJ_STATUS_TEMPORARY)
				  	   && (new_actor->get_alignment() == ACTOR_ALIGNMENT_EVIL || new_actor->get_alignment() == ACTOR_ALIGNMENT_CHAOTIC))
				  		evil_spawned = true;
				  	if(created && prev_actor)
					{
				  		/*
						// try to group actors of the same type first (FIXME: maybe this should use alignment/quality)
						if(prev_actor->get_obj_n() != new_actor->get_obj_n() || !actor_manager->toss_actor(new_actor, 3, 2) || !actor_manager->toss_actor(new_actor, 2, 3))
							actor_manager->toss_actor(new_actor, 4, 4);
						*/
						hatch_probability = U6ObjListBridge::code_rand()%100;
						if(hatch_probability > egg->qty)
							break; // chance to stop spawning actors
					}
				  }
				  else
					{ /* spawn temp object */
					 spawned_obj = new Obj();
					 spawned_obj->obj_n = obj->obj_n;
					 //spawned_obj->x = egg->x+i; // line objects up in a row
					 spawned_obj->x = egg->x; // regeants all grow at the same location
					 spawned_obj->y = egg->y;
					 spawned_obj->z = egg->z;
					 spawned_obj->qty = 1; // (it already spawns qty objects with the loop)
					 spawned_obj->status |= OBJ_STATUS_TEMPORARY | OBJ_STATUS_OK_TO_TAKE;

					 obj_manager->add_obj(spawned_obj, true); // addOnTop
					}
                 }
               }
             if(gametype == NUVIE_GAME_U6)
               Game::get_game()->get_script()->call_egg_hatched(egg->x, egg->y, egg->z, evil_spawned); // [U6 orig] 0x366B0:196
             return true;
            }
    }
 return false;
}

uint8 EggManager::get_worktype(Obj *embryo)
{
	if(gametype == NUVIE_GAME_U6
			&& (embryo->obj_n == OBJ_U6_WINGED_GARGOYLE || embryo->obj_n == OBJ_U6_GARGOYLE)
			&& (Game::get_game()->get_party()->has_obj(OBJ_U6_AMULET_OF_SUBMISSION, 0, false)
			    || Game::get_game()->get_party()->contains_actor(164))) // Beh lem
	{
		return WORKTYPE_U6_ANIMAL_WANDER;
	}

	return embryo->quality;
}
