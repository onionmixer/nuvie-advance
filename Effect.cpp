#include <cstring>
#include "nuvieDefs.h"
#include "Game.h"

#include "Actor.h"
#include "Map.h"
#include "Party.h"
#include "Script.h"
#include "AnimManager.h"
#include "MapWindow.h"
#include "TileManager.h"
#include "GameClock.h"
#include "EffectManager.h"
#include "ViewManager.h"
#include "UseCode.h"
#include "MsgScroll.h"
#include "ActorManager.h"
#include "SoundManager.h"
#include "U6objects.h"
#include "Effect.h"
#include "Event.h"
#include "U6PeerView.h"
#include "U6Swirl.h"
#include "MsgScroll.h"
#include "Player.h"
#include "U6ObjListBridge.h"
#include "U6DrvBlock.h"
#include "U6UseCode.h"

#include <cassert>

#define MESG_ANIM_HIT_WORLD  ANIM_CB_HIT_WORLD
#define MESG_ANIM_HIT        ANIM_CB_HIT
#define MESG_ANIM_DONE       ANIM_CB_DONE
#define MESG_EFFECT_COMPLETE EFFECT_CB_COMPLETE
//#define MESG_INPUT_READY     EVENT_CB_INPUT_READY
#define MESG_INPUT_READY     MSGSCROLL_CB_TEXT_READY

#define TRANSPARENT_COLOR 0xFF /* transparent pixel color */

#define EXP_EFFECT_TILE_NUM 382

QuakeEffect *QuakeEffect::current_quake = NULL;
FadeEffect *FadeEffect::current_fade = NULL;


/* Add self to effect list (for future deletion).
 */
Effect::Effect() : defunct(false), wait_cancelled(false)
{
	retain_count = 0;
    game = Game::get_game();
    effect_manager = game->get_effect_manager();
    effect_manager->add_effect(this);
}


Effect::~Effect()
{
    // FIXME: should we remove self from Callbacks' default targets?
}


// Native U6 effect resources have separate owners; other games keep their existing pause API.
void Effect::pause_user()
{
    if(game->get_game_type()==NUVIE_GAME_U6) game->u6_effect_user_pause(this,true);
    else game->pause_user();
}
void Effect::unpause_user()
{
    if(game->get_game_type()==NUVIE_GAME_U6) game->u6_effect_user_pause(this,false);
    else game->unpause_user();
}
void Effect::pause_anims()
{
    if(game->get_game_type()==NUVIE_GAME_U6) game->u6_effect_pause(this,PAUSE_ANIMS,true);
    else game->pause_anims();
}
void Effect::unpause_anims()
{
    if(game->get_game_type()==NUVIE_GAME_U6) game->u6_effect_pause(this,PAUSE_ANIMS,false);
    else game->unpause_anims();
}
void Effect::pause_world()
{
    if(game->get_game_type()==NUVIE_GAME_U6) game->u6_effect_pause(this,PAUSE_WORLD,true);
    else game->pause_world();
}
void Effect::unpause_world()
{
    if(game->get_game_type()==NUVIE_GAME_U6) game->u6_effect_pause(this,PAUSE_WORLD,false);
    else game->unpause_world();
}
void Effect::release_pauses()
{
    if(game->get_game_type()==NUVIE_GAME_U6) game->u6_effect_release(this);
    else game->unpause_all();
}

/* Start managing new animation. (AnimMgr will do that actually, but we point to
 * it and can stop it when necessary)
 */
void Effect::add_anim(NuvieAnim *anim)
{
    anim->set_target(this); // add self as callback target for anim
    game->get_map_window()->get_anim_manager()->new_anim(anim);
}


/* Fire from a cannon in direction: 0=north, 1=east, 2=south, 3=west,
 *                                 -1=use cannon frame
 */
CannonballEffect::CannonballEffect(Obj *src_obj, sint8 direction, const MapCoord *planned_target)
                                   : anim(NULL), target_loc(), u6_guarded(false), u6_active(false), u6_generation(0),
                                     u6_plan(false), u6_state(0), u6_reached(false), u6_last_x(0), u6_last_y(0),
                                     u6_exp_x(0), u6_exp_y(0), u6_dx(0), u6_dy(0), u6_z(0)
{
    u6_guarded=game->get_game_type()==NUVIE_GAME_U6;
    if(u6_guarded)
    {
        U6ObjListBridge *b=U6ObjListBridge::get();
        u6_generation=b->generation();u6_active=b->active();
        if(!u6_call_valid()) { refuse(); return; }
    }
    usecode = game->get_usecode();
    obj = src_obj;
    MapCoord obj_loc(obj->x, obj->y, obj->z);
    target_loc = obj_loc;

    // [U6 orig] 0x330C5: the active bridge supplies a first-record aim clipped by range 5.
    // Default/explicit-direction instances keep their previous compatibility trajectory.
    if(u6_guarded && direction==-1 && planned_target)
    {
        target_loc=*planned_target;
        const U6ObjListBridge::CannonPlan &p=U6ObjListBridge::get()->cannon_plan;
        if(u6_active && p.valid)
        {
            u6_plan=true; u6_reached=p.reached; u6_last_x=p.last_x; u6_last_y=p.last_y;
            u6_dx=p.dx; u6_dy=p.dy; u6_z=p.z;
            U6ObjListBridge::get()->cannon_plan.valid=false;
        }
        start_anim();
        return;
    }
    if(direction == -1)
        direction = obj->frame_n;

    uint8 target_dist = 5; // distance that cannonball will fly
    if(direction == NUVIE_DIR_N)
        target_loc.y -= target_dist;
    else if(direction == NUVIE_DIR_E)
        target_loc.x += target_dist;
    else if(direction == NUVIE_DIR_S)
        target_loc.y += target_dist;
    else if(direction == NUVIE_DIR_W)
        target_loc.x -= target_dist;

    start_anim();
}

CannonballEffect::~CannonballEffect()
{
    if(u6_guarded)
    {
        game->get_map_window()->get_anim_manager()->cancel_for(this);
        release_pauses();
    }
}

bool CannonballEffect::u6_call_valid() const
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    return !b->effects_frame_refused() && u6_generation==b->generation()
        && (!u6_active || b->active());
}

void CannonballEffect::cancel_wait()
{
    if(!u6_guarded || is_defunct()) return;
    game->get_map_window()->get_anim_manager()->cancel_for(this);
    anim=NULL;
    release_pauses();
    mark_wait_cancelled();
}

void CannonballEffect::refuse()
{
    U6ObjListBridge::get()->effects_note_refused();
    cancel_wait();
}


/* Pause world & start animation. */
void CannonballEffect::start_anim()
{
    MapCoord obj_loc(obj->x, obj->y, obj->z);

    this->pause_world();
    this->pause_anims();
    this->pause_user();

    // [U6 orig] plan 109i-38: the active shot's flight is display only (0x2BB2F decided where it ends); the hit flags
    // stay so that every way the toss stops (an actor on a blocked square stops it whatever the flags) sends a message
    anim = new TossAnim(game->get_tile_manager()->get_tile(399),
                        obj_loc, target_loc, CANNON_SPEED, TOSS_TO_BLOCKING|TOSS_TO_ACTOR|TOSS_TO_OBJECT);
    add_anim(anim);
}

/* [U6 orig] plan 109i-38: 0x3319E..0x331E6 - the first record of the final tile (ds:EBFE/EC00), if its type is stack
 * class 0, takes 0x2C2E5(random(1, 60)): an actor through actor_hit (no message), an object through the 0x2C2E5
 * object branch (a trail 0x16E: its vine branch, plan 109i-42 §138); then the Use completes. */
void CannonballEffect::u6_finish(uint16 x, uint16 y)
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    int r=b->cannon_target(u6_generation,x,y,u6_z);
    if(r==-2) { refuse(); return; }
    if(getenv("U6_SELFTEST")) fprintf(stderr,"SELFTEST CANNON final=%u,%u,%u record=%d exploded=%d\n",x,y,u6_z,r,u6_reached?0:1);
    if(r>=0)
    {
        int n=U6ObjListBridge::cannon_random();
        bool good=false;
        if(getenv("U6_SELFTEST")) fprintf(stderr,"SELFTEST CANNON hit record=%d damage=%d\n",r,n);
        if(r<0x100)
            good=Game::get_game()->get_script()->call_actor_hit(game->get_actor_manager()->get_actor((uint8)r),(uint8)n,false);
        else
        {
            Obj *o=b->record_obj(r);
            if(o)
                good=static_cast<U6UseCode *>(game->get_usecode())->u6_object_damage(o,n); // a trail: the vine branch (§138)
        }
        if(is_defunct()) return;
        if(!good || !u6_call_valid()) { refuse(); return; }
    }
    this->release_pauses();
    if(getenv("U6_SELFTEST")) fprintf(stderr,"SELFTEST CANNON normal-complete\n");
    usecode->message_obj(obj, MESG_EFFECT_COMPLETE, this);
    delete_self();
}


/* Handle messages from animation. Hit actors & walls. */
uint16 CannonballEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    if(u6_guarded)
    {
        if(is_defunct() || caller!=anim) return 0;
        if(!u6_call_valid()) { refuse(); return 0; }
    }
    if(u6_plan)
    {
        if(msg!=MESG_ANIM_DONE && msg!=MESG_ANIM_HIT && msg!=MESG_ANIM_HIT_WORLD) return 0;
        if(u6_state==0)
        {
            if(msg!=MESG_ANIM_DONE) anim->stop();
            anim=NULL;
            if(u6_reached) { u6_finish(u6_last_x,u6_last_y); return 0; }
            // [U6 orig] 0x3317B..0x33199: the last passed tile + the step, then 0x38962 there
            u6_exp_x=(uint16)(u6_last_x+u6_dx); u6_exp_y=(uint16)(u6_last_y+u6_dy);
            U6ObjListBridge *b=U6ObjListBridge::get();
            if(!b->explosion_footprint(u6_generation,u6_exp_x,u6_exp_y,u6_z,u6_exp_plan)) { refuse(); return 0; }
            vector<MapCoord> t;
            for(int i=0;i<16;i++) t.push_back(MapCoord(u6_exp_plan.x[i],u6_exp_plan.y[i],u6_z));
            MapCoord c(u6_exp_x,u6_exp_y,u6_z);
            ProjectileAnim *rays=new ProjectileAnim(EXP_EFFECT_TILE_NUM,&c,t,3,true); // EXP_EFFECT_SPEED
            if(b->flight_ready()) rays->u6_hide();
            anim=rays;
            add_anim(anim);
            u6_state=1;
            return 0;
        }
        if(msg!=MESG_ANIM_DONE) return 0;                  // the explosion's display hits are not 0x38962's list
        anim=NULL;
        U6ExplosionFootprint::State cur;
        // [U6 orig] plan 109 §513 F4: 0x33199's 38962(0x189, ..): its flight's effects (nuvie's visual tile is 382)
        if(!U6ObjListBridge::get()->explosion_footprint(u6_generation,u6_exp_x,u6_exp_y,u6_z,cur,&u6_exp_plan,"cannon explosion",0x189))
            { refuse(); return 0; }
        u6_finish(cur.last_x,cur.last_y);                  // 0x38962 left ds:EBFE/EC00 at ray 0's last passed tile
        return 0;
    }
    bool stop_effect = false;
    Actor *hit_actor = NULL;

    switch(msg)
    {
        case MESG_ANIM_HIT_WORLD:
        {
            MapCoord *hit_loc = static_cast<MapCoord *>(msg_data);
            Tile *obj_tile = game->get_obj_manager()->get_obj_tile(hit_loc->x, hit_loc->y, hit_loc->z);
            Tile *tile = game->get_game_map()->get_tile(hit_loc->x,hit_loc->y,
                                                        hit_loc->z);

            if((tile->flags2 & TILEFLAG_MISSILE_BOUNDARY)
               || (obj_tile && (obj_tile->flags2 & TILEFLAG_MISSILE_BOUNDARY)))
            {
                //new ExplosiveEffect(hit_loc->x, hit_loc->y, 2);
            	new ExpEffect(EXP_EFFECT_TILE_NUM, MapCoord(hit_loc->x, hit_loc->y, hit_loc->z));
                stop_effect = true;
            }
            break;
        }
        case MESG_ANIM_HIT:
        {
            MapEntity *hit_ent = static_cast<MapEntity *>(msg_data);
            if(hit_ent->entity_type == ENT_ACTOR)
            {
                //hit_ent->actor->hit(32);
            	hit_actor = hit_ent->actor;
                stop_effect = true;
            }
            if(hit_ent->entity_type == ENT_OBJ)
            {
                DEBUG(0,LEVEL_DEBUGGING,"hit object %d at %x,%x,%x\n", hit_ent->obj->obj_n, hit_ent->obj->x, hit_ent->obj->y, hit_ent->obj->z);
                // FIX: U6 specific
                // FIX: hit any part of ship, and reduce qty of center
                if(hit_ent->obj->obj_n == 412)
                {
                    uint8 f = hit_ent->obj->frame_n;
                    if(f == 9 || f == 15 || f == 11 || f == 13) // directions
                    {
                        if(hit_ent->obj->qty < 20) hit_ent->obj->qty = 0;
                        else                      hit_ent->obj->qty -= 20;
                        if(hit_ent->obj->qty == 0)
                            game->get_scroll()->display_string("Ship broke!\n");
                        stop_effect = true;
                    }
                }
            }
            break;
        }
        case MESG_ANIM_DONE:
            //new ExplosiveEffect(target_loc.x, target_loc.y, 3);
        	new ExpEffect(EXP_EFFECT_TILE_NUM, MapCoord(target_loc.x, target_loc.y, target_loc.z));
            stop_effect = true;
            break;
    }

    if(stop_effect)
    {
        if(hit_actor)
        {
        	anim->pause(); //pause to avoid recursive problems when animations are called from actor_hit() lua script.
            bool good=Game::get_game()->get_script()->call_actor_hit(hit_actor, 32, true);
            // [U6 orig] 0x330C5 returns after damage; a refused nested hit cannot complete Use.
            // The existing native trajectory/damage values are a separate compatibility gap.
            if(u6_guarded)
            {
                if(is_defunct()) return 0;
                if(!good || !u6_call_valid()) { refuse(); return 0; }
            }
        }
        if(msg != MESG_ANIM_DONE) // this msg means anim stopped itself
            anim->stop();
        this->release_pauses();
        if(u6_guarded && getenv("U6_SELFTEST")) fprintf(stderr,"SELFTEST CANNON normal-complete\n");
        usecode->message_obj(obj, MESG_EFFECT_COMPLETE, this);
        delete_self();
    }
    return(0);
}

#define EXP_EFFECT_SPEED 3


ExpEffect::ExpEffect(uint16 tileNum, MapCoord location,bool checked,const vector<MapCoord> *planned)
    : anim(NULL),u6_checked(checked && game->get_game_type()==NUVIE_GAME_U6),u6_active(false),u6_generation(0)
{
	start_loc = location;
    finished_tiles = 0;
    exp_tile_num = tileNum;
    usecode = NULL;
    obj = NULL;

    if(u6_checked) {
        U6ObjListBridge *b=U6ObjListBridge::get();u6_generation=b->generation();u6_active=b->active();
        if(!u6_call_valid()) { refuse();return; }
    }
    if(planned) targets=*planned;
    start_anim();
}

ExpEffect::~ExpEffect()
{
    if(u6_checked) { game->get_map_window()->get_anim_manager()->cancel_for(this);release_pauses(); }
}

bool ExpEffect::u6_call_valid() const
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    return !b->effects_frame_refused() && b->generation()==u6_generation && (!u6_active || b->active());
}

void ExpEffect::cancel_wait()
{
    if(!u6_checked || is_defunct()) return;
    game->get_map_window()->get_anim_manager()->cancel_for(this);anim=NULL;
    release_pauses();mark_wait_cancelled();
}

void ExpEffect::refuse() { U6ObjListBridge::get()->effects_note_refused();cancel_wait(); }

uint16 ExpEffect::callback(uint16 msg,CallBack *caller,void *data)
{
    if(!u6_checked) return ProjectileEffect::callback(msg,caller,data);
    if(is_defunct()) return 0;
    if(!u6_call_valid()) { refuse();return 0; }
    if(caller!=anim) return 0;
    // Active checked calls use numeric 38962 queries; never dereference stale native hit payloads.
    if(u6_active) {
        if(msg==MESG_ANIM_DONE) { anim=NULL;release_pauses();delete_self(); }
        return 0;
    }
    return ProjectileEffect::callback(msg,caller,data); // initially inactive: preserve native hit table
}

/* Pause world & start animation. */
void ExpEffect::start_anim()
{
    this->pause_world();
    this->pause_anims();
    this->pause_user();

    if(targets.empty()) {
    targets.resize(16);

    targets[0] = MapCoord(start_loc.x+2,start_loc.y-1,start_loc.z);
    targets[1] = MapCoord(start_loc.x+1,start_loc.y+2,start_loc.z);
    targets[2] = MapCoord(start_loc.x,start_loc.y-2,start_loc.z);

    targets[3] = MapCoord(start_loc.x+1,start_loc.y-1,start_loc.z);
    targets[4] = MapCoord(start_loc.x-1,start_loc.y+2,start_loc.z);
    targets[5] = MapCoord(start_loc.x-1,start_loc.y-1,start_loc.z);

    targets[6] = MapCoord(start_loc.x-2,start_loc.y,start_loc.z);
    targets[7] = MapCoord(start_loc.x-1,start_loc.y+1,start_loc.z);
    targets[8] = MapCoord(start_loc.x,start_loc.y+2,start_loc.z);

    targets[9] = MapCoord(start_loc.x-1,start_loc.y-2,start_loc.z);
    targets[10] = MapCoord(start_loc.x-2,start_loc.y-1,start_loc.z);
    targets[11] = MapCoord(start_loc.x-2,start_loc.y+1,start_loc.z);

    targets[12] = MapCoord(start_loc.x+2,start_loc.y+1,start_loc.z);
    targets[13] = MapCoord(start_loc.x+2,start_loc.y,start_loc.z);
    targets[14] = MapCoord(start_loc.x+1,start_loc.y+1,start_loc.z);
    targets[15] = MapCoord(start_loc.x+1,start_loc.y-2,start_loc.z);
    }

    anim = new ProjectileAnim(exp_tile_num, &start_loc, targets, EXP_EFFECT_SPEED, true);
    add_anim(anim);

}

ProjectileEffect::ProjectileEffect(uint16 tileNum, MapCoord start, MapCoord target, uint8 speed, bool trailFlag, uint16 initialTileRotation, uint16 rotationAmount, uint8 src_y_offset)
{
	vector<MapCoord> t;
	t.push_back(target);

	init(tileNum, start, t, speed, trailFlag, initialTileRotation, rotationAmount, src_y_offset);
}

ProjectileEffect::ProjectileEffect(uint16 tileNum, MapCoord start, vector<MapCoord> t, uint8 speed, bool trailFlag, uint16 initialTileRotation)
{
	init(tileNum, start, t, speed, trailFlag, initialTileRotation, 0, 0);
}

void ProjectileEffect::init(uint16 tileNum, MapCoord start, vector<MapCoord> t, uint8 speed, bool trailFlag, uint16 initialTileRotation, uint16 rotationAmount, uint8 src_y_offset)
{
    finished_tiles = 0;

	tile_num = tileNum;
	start_loc = start;
	anim_speed = speed;
	trail = trailFlag;
	initial_tile_rotation = initialTileRotation;
	rotation_amount = rotationAmount;

	src_tile_y_offset = src_y_offset;
    targets = t;

	start_anim();
}

/* Pause world & start animation. */
void ProjectileEffect::start_anim()
{
    this->pause_world();
    //this->pause_anims();
    this->pause_user();

    add_anim(new ProjectileAnim(tile_num, &start_loc, targets, anim_speed, trail, initial_tile_rotation, rotation_amount, src_tile_y_offset));

}
/* Handle messages from animation. Hit actors & walls. */
uint16 ProjectileEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    bool stop_effect = false;
    switch(msg)
    {
        case MESG_ANIM_HIT_WORLD:
        {
            MapCoord *hit_loc = static_cast<MapCoord *>(msg_data);
            Tile *tile = game->get_game_map()->get_tile(hit_loc->x,hit_loc->y,
                                                        hit_loc->z);
            if(tile->flags1 & TILEFLAG_WALL)
            {
                //new ExplosiveEffect(hit_loc->x, hit_loc->y, 2);
                stop_effect = true;
            }
            break;
        }
        case MESG_ANIM_HIT:
        {
            MapEntity *hit_ent = static_cast<MapEntity *>(msg_data);
            hit_entities.push_back(*hit_ent);
            break;
        }
        case MESG_ANIM_DONE:
            //new ExplosiveEffect(target_loc.x, target_loc.y, 3);
            stop_effect = true;
            break;
    }

    if(stop_effect)
    {
    	//finished_tiles++;

        if(msg != MESG_ANIM_DONE) // this msg means anim stopped itself
            ((NuvieAnim *)caller)->stop();
        //if(finished_tiles == 16)
       // {
			this->unpause_world();
			this->unpause_user();
			this->unpause_anims();
			//usecode->message_obj(obj, MESG_EFFECT_COMPLETE, this);
			delete_self();
       // }
    }
    return(0);
}


/*** TimedEffect ***/
void TimedEffect::start_timer(uint32 delay)
{
    if(!timer)
        timer = new TimedCallback(this, NULL, delay, true);
}


void TimedEffect::stop_timer()
{
    if(timer)
    {
        timer->clear_target();
        timer = NULL;
    }
}


/*** QuakeEffect ***/
/* Shake the visible play area around for `duration' milliseconds. Magnitude
 * determines the speed of movement. An actor may be selected to keep the
 * MapWindow centered on after the Quake.
 */
QuakeEffect::QuakeEffect(uint8 magnitude, uint32 duration, Actor *keep_on)
{
    U6ObjListBridge::get()->code_run(U6RefCode::H_QUAKE); // plan 113s S3: 0x3914D
    // single use only, so MapWindow doesn't keep moving away from center
    // ...and do nothing if magnitude isn't usable
    if(current_quake || magnitude == 0)
    {
        delete_self();
        return;
    }
    current_quake = this; // cleared in timer function

    map_window = game->get_map_window();
    stop_time = game->get_clock()->get_ticks() + duration;
    strength = magnitude;

    // get random direction (always move left-right more than up-down)
    init_directions();

    map_window->get_pos(&orig.x, &orig.y);
    map_window->get_level(&orig.z);
    orig_actor = keep_on;
    map_window->set_freeze_blacking_location(true);

    start_timer(strength * 5);
}


QuakeEffect::~QuakeEffect()
{
}


/* On TIMED: Move map.
 */
uint16 QuakeEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
  //  uint8 twice_strength = strength * 2;
    if(msg != MESG_TIMED)
        return(0);
    if(game->get_clock()->get_ticks() >= stop_time)
    {
        stop_quake();
        return(0);
    }
    recenter_map();
    map_window->shiftMapRelative(sx, sy);

    // move in opposite direction on next call
    if(sx == -(4*strength) || sx == (4*strength))
        sx = (sx == -(4*strength)) ? (2*strength) : -(2*strength);
    else if(sx == -(2*strength) || sx == (2*strength))
        sx = 0;

    if(sy == -(2*strength) || sy == (2*strength))
        sy = 0;

    if(sx == 0 && sy == 0)
        init_directions();
    return(0);
}


/* Finish effect. Move map back to initial position.
 */
void QuakeEffect::stop_quake()
{
    current_quake = NULL;
    map_window->set_freeze_blacking_location(false);
    recenter_map();
    delete_self();
}


/* Set sx,sy to a random direction. (always move left-right more than up-down)
 */
void QuakeEffect::init_directions()
{
    uint8 dir = NUVIE_RAND() % 8;
    sx = 0; sy = 0;

    switch(dir)
    {
     case NUVIE_DIR_N : sy = -(strength*2); break;
     case NUVIE_DIR_NE : sx = (strength*4); sy = -(strength*2); break;
     case NUVIE_DIR_E : sx = (strength*4); break;
     case NUVIE_DIR_SE : sx = (strength*4); sy = (strength*2); break;
     case NUVIE_DIR_S : sy = (strength*2); break;
     case NUVIE_DIR_SW : sx = -(strength*4); sy = (strength*2); break;
     case NUVIE_DIR_W : sx = -(strength*4); break;
     case NUVIE_DIR_NW : sx = -(strength*4); sy = -(strength*2); break;
    }
}


/* Center map on original actor or move to original location.
 */
void QuakeEffect::recenter_map()
{
    if(orig_actor)
        map_window->centerMapOnActor(orig_actor);
    else
        map_window->moveMap(orig.x, orig.y, orig.z);
}


/*** HitEffect ***/
/* Hit target actor. FIXME: implement duration and hitting a location
 */
HitEffect::HitEffect(Actor *target, uint32 duration)
{
    this->pause_user();
    user_pause_owned=true;
    add_anim(new HitAnim(target));
    Game::get_game()->get_sound_manager()->playSfxMeanwhile(NUVIE_SFX_HIT); //FIXME use NUVIE_SFX_SAMPLE defines here.
}

HitEffect::HitEffect(MapCoord location)
{
    this->pause_user();
    user_pause_owned=true;
    add_anim(new HitAnim(&location));
    Game::get_game()->get_sound_manager()->playSfxMeanwhile(NUVIE_SFX_HIT); //FIXME use NUVIE_SFX_SAMPLE defines here.
}

/* On ANIM_DONE: end
 */
uint16 HitEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    if(msg == MESG_ANIM_DONE)
    {
        release_user_pause();
        delete_self();
    }
    return(0);
}

void HitEffect::release_user_pause()
{
    if(user_pause_owned) { user_pause_owned=false; this->unpause_user(); }
}

void HitEffect::cancel_wait()
{
    game->get_map_window()->get_anim_manager()->cancel_for(this);
    release_user_pause();
    mark_wait_cancelled();
}

TextEffect::TextEffect(std::string text) // default somewhat centered on player for cheat messages
{
	MapWindow *map_window = game->get_map_window();
	if(!map_window || map_window->Status() != WIDGET_VISIBLE) // scripted sequence like intro and intro menu
		return;
	MapCoord loc = game->get_player()->get_actor()->get_location();
	loc.x = (loc.x- map_window->get_cur_x() -2)*16;
	loc.y = (loc.y- map_window->get_cur_y() -1)*16;

	const std::string shown = game->lang_menu(text); // plan 136
	add_anim(new TextAnim(shown, loc, 1500, shown != text));
}

/*** TextEffect ***/
/* Print Text to MapWindow for duration
 */
TextEffect::TextEffect(std::string text, MapCoord location)
{
    add_anim(new TextAnim(text, location, 1500));
}

/* On ANIM_DONE: end
 */
uint16 TextEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    if(msg == MESG_ANIM_DONE)
    {
        delete_self();
    }
    return(0);
}

/*** ExplosiveEffect ***/
ExplosiveEffect::ExplosiveEffect(uint16 x, uint16 y, uint32 size, uint16 dmg)
                                 : start_at()
{
    start_at.x = x; start_at.y = y;
    radius = size;
    hit_damage = dmg;

    start_anim();
}


/* Pause world & start animation.
 */
void ExplosiveEffect::start_anim()
{
    this->pause_world();
    this->pause_user();
    add_anim(new ExplosiveAnim(&start_at, radius));
    if(game->get_game_type() == NUVIE_GAME_U6)
        u6_blast_objects();
}

/* [U6 orig] FUN_2f69_3be1 (0x33271), run by the powder keg (0x333BB), the cannon (0x330C5) and the
 * area spells 0x41/0x74 (0x2362A) right after the explosion footprint: for every square of the box
 * x-2..x+2, y-2..y+1 around the centre: a powder keg (223) there is lit (frame 1) and exploded in turn
 * (chain reaction, no line of sight involved); then the first door object found in the order
 * 300 steel, 297 oaken, 298 windowed, 299 cedar whose frame is not magically locked (frame & 0xC != 0xC)
 * is removed with "\nThe door is blown up!\n" (ds:231D). Objects are otherwise untouched, so flames
 * hitting other objects do nothing (ExplosiveEffect::hit_object stays a no-op). */
void ExplosiveEffect::u6_blast_objects()
{
    ObjManager *obj_manager = game->get_obj_manager();
    const uint16 doors[4] = {OBJ_U6_STEEL_DOOR, OBJ_U6_OAKEN_DOOR, OBJ_U6_WINDOWED_DOOR, OBJ_U6_CEDAR_DOOR};
    uint8 z = game->get_player()->get_location_level();
    for(sint16 dx = -2; dx <= 2; dx++)
        for(sint16 dy = -2; dy <= 1; dy++)
        {
            uint16 x = WRAPPED_COORD(start_at.x + dx, z), y = WRAPPED_COORD(start_at.y + dy, z);
            Obj *keg = obj_manager->get_obj_of_type_from_location(OBJ_U6_POWDER_KEG, x, y, z);
            if(keg)
            {
                obj_manager->remove_obj_from_map(keg);
                delete_obj(keg);
                new UseCodeExplosiveEffect(NULL, x, y, 2, hit_damage, NULL);
            }
            for(uint8 d = 0; d < 4; d++)
            {
                Obj *door = obj_manager->get_obj_of_type_from_location(doors[d], x, y, z);
                if(door && (door->frame_n & 0xC) != 0xC)
                {
                    obj_manager->remove_obj_from_map(door);
                    delete_obj(door);
                    game->get_scroll()->display_string("\nThe door is blown up!\n");
                    break;
                }
            }
        }
}


/* Handle messages from animation. Hit actors & objects.
 */
uint16 ExplosiveEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    bool stop_effect = false;
    switch(msg)
    {
        case MESG_ANIM_HIT:
        {
            MapEntity *hit_ent = static_cast<MapEntity *>(msg_data);
            if(hit_ent->entity_type == ENT_ACTOR)
            {
                if(hit_damage != 0) // hit actor if effect causes damage
                    hit_ent->actor->hit(hit_damage);
            }
            else if(hit_ent->entity_type == ENT_OBJ)
            {
                DEBUG(0,LEVEL_DEBUGGING,"Explosion hit object %d (%x,%x)\n", hit_ent->obj->obj_n, hit_ent->obj->x, hit_ent->obj->y);
                stop_effect = hit_object(hit_ent->obj);
            }
            break;
        }
        case MESG_ANIM_DONE:
            stop_effect = true;
            break;
    }

    if(stop_effect)
    {
        if(msg != MESG_ANIM_DONE)
            anim->stop();
        this->unpause_world();
        this->unpause_user();
        delete_self();
    }
    return(0);
}


/* UseCodeExplosiveEffect: before deleting send message to source object
 */
void UseCodeExplosiveEffect::delete_self()
{
    if(obj)
        game->get_usecode()->message_obj(obj, MESG_EFFECT_COMPLETE, this);
    Effect::delete_self();
}


/* The explosion hit an object.
 * Returns true if the effect should end, false to continue.
 */
bool UseCodeExplosiveEffect::hit_object(Obj *hit_obj)
{
    // ignite & destroy powder kegs (U6)
    // [U6 orig] the original chains kegs from the fixed box in ExplosiveEffect::u6_blast_objects, not from
    // [U6 orig] the flames; keep this path for the other games only.
    if(hit_obj->obj_n == 223 && hit_obj != original_obj && game->get_game_type() != NUVIE_GAME_U6)
    {
        // FIXME: this doesn't belong here (U6/obj specific)
        uint16 x = hit_obj->x, y = hit_obj->y;
        game->get_obj_manager()->remove_obj_from_map(hit_obj);
        delete_obj(hit_obj);
        if(obj) // pass our source obj on to next effect as original_obj
            new UseCodeExplosiveEffect(NULL, x, y, 2, hit_damage, obj);
        else // pass original_obj on to next effect
            new UseCodeExplosiveEffect(NULL, x, y, 2, hit_damage, original_obj);
    }
    return(false);
}


/*** ThrowObjectEffect ***/
ThrowObjectEffect::ThrowObjectEffect()
{
    obj_manager = game->get_obj_manager();

    anim = NULL;
    throw_obj = NULL;
    throw_tile = 0;
    throw_speed = 0;
    degrees = 0;
    stop_flags = 0;
}


void ThrowObjectEffect::start_anim()
{
    this->pause_anims();
    this->pause_world();
    this->pause_user();

    assert(throw_tile || throw_obj); // make sure it was properly initialized
    assert(throw_speed != 0);

    if(throw_obj)
        anim = new TossAnim(throw_obj, degrees, start_at, stop_at, throw_speed, stop_flags);
    else
        anim = new TossAnim(throw_tile, start_at, stop_at, throw_speed, stop_flags);
    add_anim(anim);
}


/* Object has stopped. */
void ThrowObjectEffect::hit_target()
{
    if(anim)
        anim->stop();
    this->release_pauses();
    delete_self();
}


/* The animation will travel from original object location to drop location if
 * NULL actor is specified.
 */
DropEffect::DropEffect(Obj *obj, uint16 qty, Actor *actor, MapCoord *drop_loc)
{
    drop_from_actor = actor;
    start_at = drop_from_actor ? drop_from_actor->get_location() : MapCoord(obj->x, obj->y, obj->z);
    stop_at = *drop_loc;
    degrees = 90;

    get_obj(obj, qty); // remove from actor, set throw_obj

    if(start_at != stop_at)
    {
        throw_speed = 192; // animation speed
        start_anim();
    }
    else
        hit_target(); // done already? why bother calling DropEffect? :p
}


/* Take `qty' objects of a stack if necessary, and remove from the actor's
 * inventory. Set `throw_obj'.
 */
void DropEffect::get_obj(Obj *obj, uint16 qty)
{
    throw_obj = obj_manager->get_obj_from_stack(obj, qty);
    if(drop_from_actor)
        drop_from_actor->inventory_remove_obj(throw_obj);
}


/* On ANIM_HIT_WORLD: end at hit location
 * On ANIM_DONE: end
 */
uint16 DropEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    // if throw_obj is NULL, object already hit target
    if(!throw_obj || (msg != MESG_ANIM_DONE && msg != MESG_ANIM_HIT_WORLD))
        return(0);

    if(msg == MESG_ANIM_HIT_WORLD && stop_at == *(MapCoord *)msg_data
       && anim)
        anim->stop();

    hit_target();
    return(0);
}


/* Add object to map. (call before completing effect) */
void DropEffect::hit_target()
{
    throw_obj->x = stop_at.x;
    throw_obj->y = stop_at.y;
    throw_obj->z = stop_at.z;

    //FIXME drop logic should probably be in lua script.
    if(drop_from_actor && obj_manager->is_breakable(throw_obj) && start_at.distance(stop_at) > 1)
    {
    	nuvie_game_t game_type = game->get_game_type();
    	if(game_type == NUVIE_GAME_U6 && throw_obj->obj_n == OBJ_U6_DRAGON_EGG)
    	{
    		throw_obj->frame_n = 1; //brake egg.
    		obj_manager->add_obj(throw_obj, OBJ_ADD_TOP);
    	}
    	else if(game_type == NUVIE_GAME_U6 && throw_obj->obj_n == OBJ_U6_MIRROR)
    	{
    		throw_obj->frame_n = 2; //break mirror.
    		obj_manager->add_obj(throw_obj, OBJ_ADD_TOP);
    	}
    	else
    	{	// remove items from container if there is one
    		if(game->get_usecode()->is_container(throw_obj))
    		{
    			U6Link *link = throw_obj->container->start();
    			for(;link != NULL; link = throw_obj->container->start())
    			{
    				Obj *obj = (Obj *)link->data;
    				obj_manager->moveto_map(obj, stop_at);
    			}
    		}
    		obj_manager->unlink_from_engine(throw_obj);
    		delete_obj(throw_obj);
    	}

        Game::get_game()->get_scroll()->display_string("\nIt broke!\n");
        Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_BROKEN_GLASS);
    }
    else
    {
        Obj *dest_obj = obj_manager->get_obj(stop_at.x, stop_at.y, stop_at.z);
        if(obj_manager->can_store_obj(dest_obj, throw_obj))
            obj_manager->moveto_container(throw_obj, dest_obj);
        else
            obj_manager->add_obj(throw_obj, OBJ_ADD_TOP);
    }
    throw_obj = NULL; // set as dropped

    // not appropriate to do "Event::endAction(true)" from here to display
    // prompt, as we MUST unpause_user() in ThrowObjectEffect::hit_target, and
    // that would be redundant and may not unpause everything if wait mode was
    // already cancelled... so just prompt
    game->get_scroll()->command_prompt();
 
    game->get_map_window()->updateBlacking();
    ThrowObjectEffect::hit_target(); // calls delete_self()
}


/*** U6DropEffect ***/
U6DropEffect::U6DropEffect(Tile *tile, MapCoord from, MapCoord to)
{
    landed = false;
    start_at = from;
    stop_at = to;
    throw_tile = tile;
    throw_speed = 192; // as DropEffect
    if(start_at != stop_at && throw_tile)
        start_anim();
    else
        hit_target();
}

uint16 U6DropEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    if(landed || (msg != MESG_ANIM_DONE && msg != MESG_ANIM_HIT_WORLD))
        return(0);
    if(msg == MESG_ANIM_HIT_WORLD && stop_at == *(MapCoord *)msg_data && anim)
        anim->stop();
    if(msg == MESG_ANIM_HIT_WORLD && !(stop_at == *(MapCoord *)msg_data))
        return(0);
    hit_target();
    return(0);
}

void U6DropEffect::hit_target()
{
    if(landed)
        return;
    landed = true;
    game->get_event()->u6_drop_land();
    game->get_scroll()->command_prompt();
    game->get_map_window()->updateBlacking();
    Game *g = game;
    ThrowObjectEffect::hit_target(); // unpauses, delete_self()
    if(getenv("U6_SELFTEST")) // tools/compare/u6_drop_selftest.lua: the pauses of the flight are released
        fprintf(stderr, "SELFTEST drop effect done user_paused %d\n", (int)g->user_paused());
}


/*** MissileEffect ***/
MissileEffect::MissileEffect(uint16 tile_num, uint16 obj_n, const MapCoord &source,
                             const MapCoord &target, uint8 dmg,
                             uint8 intercept, uint16 speed)
{
    actor_manager = game->get_actor_manager();
    hit_actor = 0;
    hit_obj = 0;

    init(tile_num, obj_n, source, target, dmg, intercept, speed);
}

/* Start effect. If target is unset then the actor is the target. */
void MissileEffect::init(uint16 tile_num, uint16 obj_n,
                         const MapCoord &source, const MapCoord &target,
                         uint32 dmg, uint8 intercept, uint32 speed)
{
    assert(tile_num || obj_n); // at least obj_n must be set
                               // (although it might work if throw_obj is already set)
    assert(speed != 0);
    assert(intercept != 0); // must hit target

    if(obj_n != 0)
        throw_obj = new_obj(obj_n, 0, 0,0,0);
    if(tile_num != 0)
        throw_tile = game->get_tile_manager()->get_tile(tile_num);
    else if(throw_obj != 0)
        throw_tile = obj_manager->get_obj_tile(throw_obj->obj_n,0);
    throw_speed = speed;
    hit_damage = dmg;

    start_at = source;
    stop_at = target;
    stop_flags = intercept;
    assert(stop_at != start_at); // Hmm, can't attack self with boomerang then
//    if (stop_at != start_at) {
//      start_at.x=WRAPPED_COORD(start_at.x+1,start_at.z);
//      start_at.y=WRAPPED_COORD(start_at.y-1,start_at.z);
//    }

    // set tile rotation here based on obj_num
    if(throw_obj != 0)
    {
        if(throw_obj->obj_n == OBJ_U6_SPEAR)
            degrees = 315;
        if(throw_obj->obj_n == OBJ_U6_THROWING_AXE)
            degrees = 0;
        if(throw_obj->obj_n == OBJ_U6_DAGGER)
            degrees = 315;
        if(throw_obj->obj_n == OBJ_U6_ARROW)
            degrees = 270;
        if(throw_obj->obj_n == OBJ_U6_BOLT)
            degrees = 270;
    }
    start_anim();
}

/* On HIT: hit Actor or Obj and end
 * On HIT_WORLD: end at hit location, hit Actor or Obj, else place obj
 * On DONE: end
 */
uint16 MissileEffect::callback(uint16 msg, CallBack *caller, void *msg_data)
{
    if(msg != MESG_ANIM_DONE && msg != MESG_ANIM_HIT_WORLD && msg != MESG_ANIM_HIT)
        return 0;

    if(msg == MESG_ANIM_DONE)
    {
        // will always hit anything at the target
        // FIXME: only hit breakable objects like doors
//        hit_obj = obj_manager->get_obj(stop_at.x,stop_at.y,stop_at.z);
        hit_actor = actor_manager->get_actor(stop_at.x,stop_at.y,stop_at.z);
        hit_target();
    }    
    else if(msg == MESG_ANIM_HIT && ((MapEntity *)msg_data)->entity_type == ENT_ACTOR)
    {
        if(hit_damage != 0)
            hit_actor = ((MapEntity*)msg_data)->actor;
        hit_target();
    }
    else if(msg == MESG_ANIM_HIT && ((MapEntity *)msg_data)->entity_type == ENT_OBJ)
    {
        // FIXME: only hit breakable objects like doors
/*        if(hit_damage != 0)
            hit_obj = ((MapEntity*)msg_data)->obj;
        hit_target();*/
    }
    // MESG_ANIM_HIT_WORLD
    hit_blocking();
    return 0;
}

/* Hit target or add object to map. (call before completing effect) */
void MissileEffect::hit_target()
{
    if(hit_actor)
    {
        hit_actor->hit(hit_damage, ACTOR_FORCE_HIT);
        delete_obj(throw_obj); throw_obj = 0; // don't drop
    }
    else if(hit_obj)
    {
        if(hit_obj->qty < hit_damage)
            hit_obj->qty = 0;
        else hit_obj->qty -= hit_damage;
        delete_obj(throw_obj); throw_obj = 0; // don't drop
    }
    if(throw_obj != 0)
    {
        throw_obj->x = stop_at.x; throw_obj->y = stop_at.y;
        throw_obj->z = stop_at.z;
        throw_obj->status |= OBJ_STATUS_OK_TO_TAKE | OBJ_STATUS_TEMPORARY;
        if(obj_manager->is_stackable(throw_obj))
            throw_obj->qty = 1; // stackable objects must have a quantity
        obj_manager->add_obj(throw_obj, OBJ_ADD_TOP);
        throw_obj = 0;
    }

    ThrowObjectEffect::hit_target(); // calls delete_self()
}

void MissileEffect::hit_blocking()
{
    delete_obj(throw_obj);
    ThrowObjectEffect::hit_target();
}


/*** SleepEffect ***/
// The queue owns this timer. Its destructor invalidates only the owner's live pointer.
class U6SleepAdvance : public TimedAdvance
{
    SleepEffect *owner;
public:
    U6SleepAdvance(SleepEffect *o,std::string until,uint16 rate) : TimedAdvance(until,rate),owner(o) {}
    U6SleepAdvance(SleepEffect *o,uint8 hours,uint16 rate) : TimedAdvance(hours,rate),owner(o) {}
    ~U6SleepAdvance() { if(owner) owner->forget_timer(this); }
    void detach_owner() { owner=NULL; clear_target(); stop_timer(); }
};

/* [U6 orig] plan 129: the screens that dissolve (0x18F86 with 2A48, a gate, the night) are the graphics driver's, in its own order: no
   game random number is used (as plan 109i-42 #81's fades) */
static FadeEffect *u6_output_fade(FadeEffect *f)
{
    if(Game::get_game()->get_game_type()==NUVIE_GAME_U6) f->u6_output_pixels();
    return f;
}

/* The TimedAdvance is started after the fade-out completes. */
SleepEffect::SleepEffect(std::string until)
                         : timer(NULL),
                           phase(FADE_OUT_PENDING),watched_fade(NULL),
                           stop_hour(0),
                           stop_minute(0),
                           stop_time("")
{
    stop_time = until;
    this->pause_user();
    watched_fade=u6_output_fade(new FadeEffect(FADE_PIXELATED, FADE_OUT));
    effect_manager->watch_effect(this,watched_fade,game->get_game_type()==NUVIE_GAME_U6);
}


SleepEffect::SleepEffect(uint8 to_hour)
                       : timer(NULL),
                         phase(FADE_OUT_PENDING),watched_fade(NULL),
                         stop_hour(to_hour),
                         stop_minute(0),
                         stop_time("")
{
    this->pause_user();
    watched_fade=u6_output_fade(new FadeEffect(FADE_PIXELATED, FADE_OUT));
    effect_manager->watch_effect(this,watched_fade,game->get_game_type()==NUVIE_GAME_U6);
}


SleepEffect::~SleepEffect()
{
    if(game->get_game_type()==NUVIE_GAME_U6)
    {
        detach_timer();
        effect_manager->unwatch_effect(this);
        this->release_pauses();
    }
}

void SleepEffect::forget_timer(TimedAdvance *done)
{
    if(timer==done) timer=NULL;
}

void SleepEffect::detach_timer()
{
    if(timer)
    {
        static_cast<U6SleepAdvance *>(timer)->detach_owner();
        timer=NULL;
    }
}

void SleepEffect::abort_sleep()
{
    phase=CANCELLED;
    detach_timer();
    effect_manager->unwatch_effect(this);
    watched_fade=NULL;
    this->release_pauses();
    mark_wait_cancelled();
}

/* As with TimedEffect, make sure the timer doesn't try to use callback again.
 */
void SleepEffect::delete_self()
{
    if(game->get_game_type()==NUVIE_GAME_U6) detach_timer();
    Effect::delete_self();
}


/* Resume normal play when requested time has been reached.
 */
//FIXME: need to handle TimedAdvance() errors and fade-in
uint16 SleepEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    const bool u6=game->get_game_type()==NUVIE_GAME_U6;
    if(u6)
    {
        if(is_defunct()) return 0;
        if(msg==EFFECT_CB_CANCELLED)
        {
            if(watched_fade && data==watched_fade) abort_sleep();
            return 0;
        }
        if(msg==MESG_EFFECT_COMPLETE)
        {
            if(data!=watched_fade || !watched_fade
               || (phase!=FADE_OUT_PENDING && phase!=FADE_IN_PENDING)) return 0;
            watched_fade=NULL;
            phase=phase==FADE_OUT_PENDING ? ADVANCING : FINISHED;
        }
        else if(msg!=MESG_TIMED || phase!=ADVANCING || caller!=timer) return 0;
    }
    uint8 hour = Game::get_game()->get_clock()->get_hour();
    uint8 minute = Game::get_game()->get_clock()->get_minute();

    // waited for FadeEffect
    if(msg == MESG_EFFECT_COMPLETE)
    {
        if(u6 ? phase==ADVANCING : timer==NULL) // starting
        {
            if(stop_time != "") // advance to start time
            {
                timer = u6 ? new U6SleepAdvance(this,stop_time,360) : new TimedAdvance(stop_time,360);
                timer->set_target(this);
                timer->get_time_from_string(stop_hour, stop_minute, stop_time);
                // stop_hour & stop_minute are checked each hour
            }
            else // advance a number of hours
            {
                uint16 advance_h = (hour == stop_hour) ? 24
                                 : (hour < stop_hour) ? (stop_hour-hour)
                                 : (24-(hour-stop_hour));
                timer = u6 ? new U6SleepAdvance(this,advance_h,360) : new TimedAdvance(advance_h,360);
                timer->set_target(this);
                stop_minute = minute;
            }
        }
        else // stopping
        {
        	Party *party = game->get_party();
            for(int s=0; s<party->get_party_size(); s++)
            {
            	Actor *actor = party->get_actor(s);

            	//heal actors.
            	uint8 hp_diff = actor->get_maxhp() - actor->get_hp();
            	if(hp_diff > 0)
            	{
            		if(hp_diff == 1)
            			hp_diff = 2;
            		actor->set_hp(actor->get_hp() + NUVIE_RAND()%(hp_diff/2) + hp_diff/2);
            	}
            }
            this->unpause_user();
            delete_self();
        }
        return(0);
    }
    // assume msg == MESG_TIMED; will stop after effect completes
    if(hour == stop_hour && minute >= stop_minute)
    {
        if(u6) phase=FADE_IN_PENDING;
        watched_fade=u6_output_fade(new FadeEffect(FADE_PIXELATED, FADE_IN));
        effect_manager->watch_effect(this,watched_fade,u6);
    }

    return(0);
}


/*** FadeEffect ***/
FadeEffect::FadeEffect(FadeType fade, FadeDirection dir, uint32 color, uint32 speed)
{
    speed = speed ? speed : game->get_map_window()->get_win_area()*2116; // was 256000
    init(fade, dir, color, NULL, 0, 0, speed);
}

/* Takes an image to fade from/to. */
FadeEffect::FadeEffect(FadeType fade, FadeDirection dir, SDL_Surface *capture, uint32 speed)
{
    speed = speed ? speed : game->get_map_window()->get_win_area()*1620; // was 196000
    init(fade, dir, 0, capture, 0, 0, speed); // color=black
}

/* Localizes effect to specific coordinates. The size of the effect is determined
 * by the size of the image. */
FadeEffect::FadeEffect(FadeType fade, FadeDirection dir, SDL_Surface *capture, uint16 x, uint16 y, uint32 speed)
{
    speed = speed ? speed : 1024;
    init(fade, dir, 0, capture, x, y, speed); // color=black
}


void FadeEffect::init(FadeType fade, FadeDirection dir, uint32 color, SDL_Surface *capture, uint16 x, uint16 y, uint32 speed)
{
    // Even a duplicate fade must have safe state before the early completion path.
    map_window = NULL; screen = NULL; viewport = NULL; overlay = NULL;
    overlay_generation = 0; overlay_created = false;
    fade_type = fade; fade_dir = dir; fade_speed = speed;
    pixelated_color = color;
    fade_from = NULL;
    fade_x = x; fade_y = y;
    evtime = prev_evtime = 0;
    pixel_count = colored_total = 0;
    fade_iterations = 0;
    if(current_fade)
    {
        delete_self();
        return;
    }
    current_fade = this; // cleared in dtor

    screen = game->get_screen();
    map_window = game->get_map_window();
    viewport = new SDL_Rect(map_window->GetRect());

    if(capture)
    {
        fade_from = SDL_CreateRGBSurface(SDL_SWSURFACE, capture->w, capture->h,
                                         capture->format->BitsPerPixel, 0, 0, 0, 0);
        for(uint32 p = 0, pixels = (capture->w*capture->h); p < pixels; p++)
            ((uint8*)fade_from->pixels)[p] = ((uint8*)capture->pixels)[p];
    }

    if(fade_type == FADE_PIXELATED || fade_type == FADE_PIXELATED_ONTOP)
    {
        init_pixelated_fade();
    }
    else
        init_circle_fade();
}


FadeEffect::~FadeEffect()
{
  //moved to delete_self
}

void FadeEffect::delete_self()
{
    if(current_fade == this) // these weren't init. if FadeEffect didn't start
    {
        delete viewport;
        if(fade_dir == FADE_IN) // overlay should be empty now, so just delete it
            map_window->set_overlay(NULL);
        if(fade_from)
            SDL_FreeSurface(fade_from);

        current_fade = NULL;
    }

	TimedEffect::delete_self();
}

/* Start effect. */
void FadeEffect::init_pixelated_fade()
{
    int fillret = -1; // check error
    overlay_created = map_window->peek_overlay() == NULL;
    overlay = map_window->get_overlay();
    overlay_created = overlay_created && overlay != NULL;
    overlay_generation = map_window->get_overlay_generation();
    if(overlay != NULL)
    {
        pixel_count = fade_from ? (fade_from->w) * (fade_from->h)
                                : (overlay->w-fade_x) * (overlay->h-fade_y);
        // clear overlay to fill color or transparent
        if(fade_dir == FADE_OUT)
        {
            if(fade_from) // fade from captured surface to transparent
            {
                // put surface on transparent background (not checked)
                fillret = SDL_FillRect(overlay, NULL, uint32(TRANSPARENT_COLOR));
                SDL_Rect overlay_rect = { (Sint16)fade_x, (Sint16)fade_y, 0, 0 };
                fillret = SDL_BlitSurface(fade_from, NULL,
                                          overlay, &overlay_rect);
            }
            else // fade from transparent to color
                fillret = SDL_FillRect(overlay, NULL, uint32(TRANSPARENT_COLOR));
        }
        else
        {
            if(fade_from) // fade from transparent to captured surface
                fillret = SDL_FillRect(overlay, NULL, uint32(TRANSPARENT_COLOR));
            else // fade from color to transparent
                fillret = SDL_FillRect(overlay, NULL, uint32(pixelated_color));
        }
    }
    if(fillret == -1)
    {
        DEBUG(0,LEVEL_DEBUGGING,"FadeEffect: error creating overlay surface\n");
        delete_self();
        return;
    }

    // if FADE_PIXELATED_ONTOP is set, place the effect layer above the map border
    map_window->set_overlay_level((fade_type == FADE_PIXELATED)
                                  ? MAP_OVERLAY_DEFAULT : MAP_OVERLAY_ONTOP);
    colored_total = 0;
    start_timer(1); // fire timer continuously
}


/* Start effect.
 */
void FadeEffect::init_circle_fade()
{
    delete_self(); // FIXME
}


/* Called by the timer as frequently as possible. Do the appropriate
 * fade method and stop when the effect is complete.
 */
uint16 FadeEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    bool fade_complete = false;

    // warning: msg is assumed to be CB_TIMED and data is set
    evtime = *(uint32 *)(data);

    // do effect
    if(fade_type == FADE_PIXELATED || fade_type == FADE_PIXELATED_ONTOP)
        fade_complete = (fade_dir == FADE_OUT) ? pixelated_fade_out() : pixelated_fade_in();
    else /* CIRCLE */
        fade_complete = (fade_dir == FADE_OUT) ? circle_fade_out() : circle_fade_in();

    // done
    if(fade_complete == true)
    {
        delete_self();
        return(1);
    }
    return(0);
}


/* Scan the overlay, starting at pixel rnum, for a transparent pixel if fading
 * out, and a colored pixel if fading in.
 * Returns true if a free pixel was found and set as rnum.
 */
// FIXME: this probably doesn't work because it only handles 8bpp
inline bool FadeEffect::find_free_pixel(uint32 &rnum, uint32 pixel_count)
{
    uint8 scan_color = (fade_dir == FADE_OUT) ? TRANSPARENT_COLOR
                                              : pixelated_color;
    uint8 *pixels = (uint8 *)(overlay->pixels);

    for(uint32 p = rnum; p < pixel_count; p++) // check all pixels after rnum
        if(pixels[p] == scan_color)
        {
            rnum = p;
            return(true);
        }
    for(uint32 q = 0; q < rnum; q++) // check all pixels before rnum
        if(pixels[q] == scan_color)
        {
            rnum = q;
            return(true);
        }
    return(false);
}


/* Returns the next pixel to check/colorize. */
#if 0
#warning this crashes if x,y is near boundary
#warning make sure center_thresh doesnt go over boundary
inline uint32 FadeEffect::get_random_pixel(uint16 center_thresh)
{
    if(center_x == -1 || center_y == -1)
        return(NUVIE_RAND()%pixel_count);

    uint16 x = center_x, y = center_y;
    if(center_thresh == 0)
        center_thresh = overlay->w / 2;
    x += (NUVIE_RAND()%(center_thresh * 2)) - center_thresh,
    y += (NUVIE_RAND()%(center_thresh * 2)) - center_thresh;
    return((y * overlay->w) + x);
}
#endif

/* Randomly add pixels of the appropriate color to the overlay. If the color
 * is -1, it will be taken from the "fade_from" surface.
 * Returns true when the overlay is completely colored.
 */
uint32 FadeEffect::pixel_random()
{
    ++pixel_random_calls;
    return u6_startup_pixel_random ? output_random.next(NUVIE_RAND_MAX) : NUVIE_RAND();
}

bool FadeEffect::pixelated_fade_core(uint32 pixels_to_check, sint16 fade_to)
{
    uint8 *pixels = (uint8 *)(overlay->pixels);
    uint8 *from_pixels = fade_from ? (uint8 *)(fade_from->pixels) : NULL;
    uint32 p = 0; // scan counter
    uint32 rnum = 0; // pixel index
    uint32 colored = 0; // number of pixels that get colored
    uint16 fade_width = fade_from ? fade_from->w : overlay->w-fade_x;
    uint16 fade_height = fade_from ? fade_from->h : overlay->h-fade_y;
    uint8 color = fade_to;

    if(fade_to == -1 && fade_from == NULL)
    {
      return false;
    }

    while(p < pixels_to_check)
    {
        uint16 x = uint16(float(pixel_random())*(fade_width-1)/NUVIE_RAND_MAX) + fade_x,
               y = uint16(float(pixel_random())*(fade_height-1)/NUVIE_RAND_MAX) + fade_y;
        if(x >= overlay->w) x = overlay->w-1; // prevent overflow if fade_from is too big
        if(y >= overlay->h) y = overlay->h-1;
        rnum = y*overlay->w + x;
//ERIC        rnum = y*overlay->pitch + x;
				
        if(fade_to == -1) // get color from "fade_from"
        {
            x -= fade_x; y -= fade_y;
            color = from_pixels[y*fade_from->w + x];
        }
        if(pixels[rnum] != color)
        {
            pixels[rnum] = color;
            ++colored, ++colored_total; // another pixel was set
        }
        ++p;
    }
    // all but two lines colored
    if(colored_total >= (pixel_count - fade_width*2) || fade_iterations > FADE_EFFECT_MAX_ITERATIONS) // fill the rest
    {
        if(fade_to >= 0)
            SDL_FillRect(overlay, NULL, (uint32)fade_to);
        else // Note: assert(fade_from) if(fade_to < 0)
        {
            SDL_Rect fade_from_rect = { 0, 0, (Uint16)fade_from->w, (Uint16)fade_from->h };
            SDL_Rect overlay_rect = { (Sint16)fade_x, (Sint16)fade_y, (Uint16)fade_from->w, (Uint16)fade_from->h };
            SDL_BlitSurface(fade_from, &fade_from_rect, overlay, &overlay_rect);
        }
        return(true);
    }
    else return(false);
}


/* Color some of the mapwindow.
 * Returns true when all pixels have been filled, and nothing is visible.
 */
bool FadeEffect::pixelated_fade_out()
{
    if(fade_from)
        return(pixelated_fade_core(pixels_to_check(), TRANSPARENT_COLOR));
    return(pixelated_fade_core(pixels_to_check(), pixelated_color));
}


/* Clear some of the mapwindow.
 * Returns true when all colored pixels have been removed, and the MapWindow
 * is visible.
 */
bool FadeEffect::pixelated_fade_in()
{
    if(fade_from)
        return(pixelated_fade_core(pixels_to_check(), -1));
    return(pixelated_fade_core(pixels_to_check(), TRANSPARENT_COLOR));
}


/* Returns the number of pixels that should be checked/colored (based on speed)
 * since the previous call.
 */
uint32 FadeEffect::pixels_to_check()
{
    uint32 time_passed = (prev_evtime == 0) ? 0 : evtime - prev_evtime;
    uint32 fraction = 1000 / (time_passed > 0 ? time_passed : 1); // % of second passed, in milliseconds
    uint32 pixels_per_fraction = fade_speed / (fraction > 0 ? fraction : 1);
    prev_evtime = evtime;
    fade_iterations++;
    return(pixels_per_fraction);
}


/* Reduce the MapWindow's ambient light level, according to the set speed.
 * Returns true when nothing is visible.
 */
bool FadeEffect::circle_fade_out()
{
// FIXME
    return(false);
}


/* Add to the MapWindow's ambient light level, according to the set speed.
 * Returns true when the light level has returned to normal.
 */
bool FadeEffect::circle_fade_in()
{
// FIXME
    return(false);
}


/* Pause game and do FadeEffect.
 */
GameFadeInEffect::GameFadeInEffect(uint32 color)
                              : FadeEffect(FADE_PIXELATED_ONTOP, FADE_IN, color)
{
    // [U6 orig] 14A6A/149D7: keep this native output off the shared gameplay RNG stream.
    if(game->get_game_type()==NUVIE_GAME_U6) u6_startup_pixel_random=true;
    this->pause_user();
}


GameFadeInEffect::~GameFadeInEffect()
{
}


/* Identical to FadeEffect, but unpause game when finished.
 */
uint16 GameFadeInEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    // done
    if(FadeEffect::callback(msg, caller, data) != 0)
        this->unpause_user();
    return(0);
}


FadeObjectEffect::FadeObjectEffect(Obj *obj, FadeDirection dir)
{
    obj_manager = game->get_obj_manager();
    fade_obj = obj;
    fade_dir = dir;
    watched_fade = NULL;

    SDL_Surface *capture = game->get_map_window()->get_sdl_surface();
    if(fade_dir == FADE_IN) // fading IN to object, so fade OUT from capture
    {
        watched_fade = u6_output_fade(new FadeEffect(FADE_PIXELATED, FADE_OUT, capture));
        effect_manager->watch_effect(this, watched_fade, game->get_game_type()==NUVIE_GAME_U6);
        obj_manager->add_obj(fade_obj, OBJ_ADD_TOP);
        game->get_map_window()->updateBlacking(); // object is likely a moongate
    }
    else if(fade_dir == FADE_OUT)
    {
        watched_fade = u6_output_fade(new FadeEffect(FADE_PIXELATED, FADE_OUT, capture, 0, 0, game->get_map_window()->get_win_area()*1058)); //was 128000
        effect_manager->watch_effect(this, watched_fade, game->get_game_type()==NUVIE_GAME_U6);
//        obj_manager->remove_obj(fade_obj);
        game->get_map_window()->updateBlacking();
    }
    SDL_FreeSurface(capture);

    this->pause_user();
}

FadeObjectEffect::~FadeObjectEffect()
{
    if(game->get_game_type()==NUVIE_GAME_U6) effect_manager->unwatch_effect(this);
    this->unpause_user();
}

/* Assume FadeEffect is complete. */
uint16 FadeObjectEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(game->get_game_type()==NUVIE_GAME_U6)
    {
        if(defunct || !watched_fade || data!=watched_fade
           || (msg!=EFFECT_CB_COMPLETE && msg!=EFFECT_CB_CANCELLED)) return 0;
        watched_fade = NULL;
        if(msg==EFFECT_CB_CANCELLED)
        {
            effect_manager->unwatch_effect(this);
            this->release_pauses();
            mark_wait_cancelled();
            return 0;
        }
    }
    delete_self();
    return(0);
}


/* These types of local/vanish effects are slightly longer than a normal Fade.
 * FIXME: FadeEffect should take local effect area, or change speed to time.
 */
VanishEffect::VanishEffect(bool pause_user)
                         : input_blocked(pause_user)
{
    SDL_Surface *capture = game->get_map_window()->get_sdl_surface();
    watched_fade = u6_output_fade(new FadeEffect(FADE_PIXELATED, FADE_OUT, capture));
    effect_manager->watch_effect(this, watched_fade, game->get_game_type()==NUVIE_GAME_U6);
    SDL_FreeSurface(capture);

    if(input_blocked == VANISH_WAIT)
        this->pause_user();
    this->pause_anims();
}

VanishEffect::~VanishEffect()
{
    if(game->get_game_type()==NUVIE_GAME_U6) effect_manager->unwatch_effect(this);
    this->unpause_anims();
    if(input_blocked == VANISH_WAIT)
        this->unpause_user();
}

/* Assume FadeEffect is complete. */
uint16 VanishEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(game->get_game_type()==NUVIE_GAME_U6)
    {
        if(defunct || !watched_fade || data!=watched_fade
           || (msg!=EFFECT_CB_COMPLETE && msg!=EFFECT_CB_CANCELLED)) return 0;
        watched_fade = NULL;
        if(msg==EFFECT_CB_CANCELLED)
        {
            effect_manager->unwatch_effect(this);
            this->release_pauses();
            mark_wait_cancelled();
            return 0;
        }
    }
    delete_self();
    return(0);
}


/* TileFadeEffect */
TileFadeEffect::TileFadeEffect(MapCoord loc, Tile *from, Tile *to, FadeType type, uint16 speed)
{
	anim = NULL;
	to_tile = NULL;
	anim_tile = NULL;
	actor = NULL;
	color_from = color_to = 0;
	inc_reverse = false;
	spd = 0;
	add_anim(new TileFadeAnim(&loc, from, to, speed));
	num_anim_running = 1;
}

//Fade out actor.
TileFadeEffect::TileFadeEffect(Actor *a, uint16 speed)
{
	inc_reverse = false;
	anim = NULL;
	to_tile = NULL;
	anim_tile = NULL;
	actor = a;
	color_from = color_to = 0;
	spd = speed;
	num_anim_running = 0;
	add_actor_anim();
	actor->hide();
}

TileFadeEffect::~TileFadeEffect()
{

}

void TileFadeEffect::add_actor_anim()
{
	MapCoord loc = actor->get_location();
	Tile *from = actor->get_tile();
	add_tile_anim(loc, from);

	std::list<Obj *> *surrounding_objs = actor->get_surrounding_obj_list();

	if(surrounding_objs)
	{
		std::list<Obj *>::iterator obj_iter;
		for(obj_iter = surrounding_objs->begin(); obj_iter != surrounding_objs->end(); obj_iter++)
		{
			add_obj_anim(*obj_iter);
		}
	}
}

void TileFadeEffect::add_obj_anim(Obj *obj)
{
	ObjManager *obj_manager = Game::get_game()->get_obj_manager();
	MapCoord loc(obj->x, obj->y, obj->z);
	add_tile_anim(loc, obj_manager->get_obj_tile(obj->obj_n, obj->frame_n));
}

void TileFadeEffect::add_fade_anim(MapCoord loc, Tile *tile)
{
	add_anim(new TileFadeAnim(&loc, tile, NULL, spd));
	num_anim_running++;
}

void TileFadeEffect::add_tile_anim(MapCoord loc, Tile *tile)
{
	TileManager *tile_manager = Game::get_game()->get_tile_manager();
	uint16 tile_num = tile->tile_num;

	add_fade_anim(loc, tile);

	if(tile->dbl_width)
	{
		tile_num--;
		loc.x -= 1;
		add_fade_anim(loc, tile_manager->get_tile(tile_num));
		loc.x += 1;
	}

	if(tile->dbl_height)
	{
		tile_num--;
		loc.y -= 1;
		add_fade_anim(loc, tile_manager->get_tile(tile_num));
		loc.y += 1;
	}

	if(tile->dbl_width && tile->dbl_height)
	{
		tile_num--;
		loc.x -= 1;
		loc.y -= 1;
		add_fade_anim(loc, tile_manager->get_tile(tile_num));
		loc.x += 1;
		loc.y += 1;
	}
}

uint16 TileFadeEffect::callback(uint16 msg, CallBack *caller, void *data)
{
	if(msg == MESG_ANIM_DONE)
	{
		num_anim_running--;
	}

	if(num_anim_running == 0)
	{
		if(inc_reverse)
		{
			inc_reverse = false;
			add_actor_anim();
			return 0;
		}

		// [U6 orig] plan 109 §448: a slime split off a contained member record is never drawn (its contained bit) - the
		// fade leaves it hidden
		if(actor && !(U6ObjListBridge::get()->active() && U6ObjListBridge::get()->f4c_slime.count(actor->get_actor_num())))
			actor->show();

		delete_self();
	}

	return 0;
}


TileBlackFadeEffect::TileBlackFadeEffect(Actor *a, uint8 fade_color, uint16 speed)
{
	if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST native fade actor %u\n", (unsigned)a->get_actor_num()); // §513 F-fade
	init(fade_color, speed);
	actor = a;
	actor->hide();
	add_actor_anim();
}

TileBlackFadeEffect::TileBlackFadeEffect(Obj *o, uint8 fade_color, uint16 speed)
{
	if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST native fade obj %u\n", (unsigned)o->obj_n); // §513 F-fade
	init(fade_color, speed);
	obj = o;
	obj->set_invisible(true);
	add_obj_anim(obj);
}

void TileBlackFadeEffect::init(uint8 fade_color, uint16 speed)
{
	fade_speed = speed;
	color = fade_color;
	actor = NULL;
	obj = NULL;
	reverse = false;

	num_anim_running = 0;
}
TileBlackFadeEffect::~TileBlackFadeEffect()
{

}

void TileBlackFadeEffect::add_actor_anim()
{
	MapCoord loc = actor->get_location();
	Tile *from = actor->get_tile();
	add_tile_anim(loc, from);

	std::list<Obj *> *surrounding_objs = actor->get_surrounding_obj_list();

	if(surrounding_objs)
	{
		std::list<Obj *>::iterator obj_iter;
		for(obj_iter = surrounding_objs->begin(); obj_iter != surrounding_objs->end(); obj_iter++)
		{
			add_obj_anim(*obj_iter);
		}
	}
}

void TileBlackFadeEffect::add_obj_anim(Obj *o)
{
	MapCoord loc(o);
	Tile *from = Game::get_game()->get_obj_manager()->get_obj_tile(o->obj_n, o->frame_n);
	add_tile_anim(loc, from);
}

void TileBlackFadeEffect::add_tile_anim(MapCoord loc, Tile *tile)
{
	TileManager *tile_manager = Game::get_game()->get_tile_manager();
	uint16 tile_num = tile->tile_num;

	add_anim(new TileFadeAnim(&loc, tile, 0, color, reverse, fade_speed));
	num_anim_running++;

	if(tile->dbl_width)
	{
		tile_num--;
		loc.x -= 1;
		add_anim(new TileFadeAnim(&loc, tile_manager->get_tile(tile_num), 0, color, reverse, fade_speed));
		num_anim_running++;
		loc.x += 1;
	}

	if(tile->dbl_height)
	{
		tile_num--;
		loc.y -= 1;
		add_anim(new TileFadeAnim(&loc, tile_manager->get_tile(tile_num), 0, color, reverse, fade_speed));
		num_anim_running++;
		loc.y += 1;
	}

	if(tile->dbl_width && tile->dbl_height)
	{
		tile_num--;
		loc.x -= 1;
		loc.y -= 1;
		add_anim(new TileFadeAnim(&loc, tile_manager->get_tile(tile_num), 0, color, reverse, fade_speed));
		num_anim_running++;
		loc.x += 1;
		loc.y += 1;
	}
}

uint16 TileBlackFadeEffect::callback(uint16 msg, CallBack *caller, void *data)
{
	if(msg == MESG_ANIM_DONE)
	{
		num_anim_running--;
	}

	if(num_anim_running == 0)
	{
		if(reverse == false)
		{
			reverse = true;
			if(actor)
				add_actor_anim();
			else
				add_obj_anim(obj);

			return 0;
		}

		if(actor)
			actor->show();
		else
			obj->set_invisible(false);

		delete_self();
	}

	return 0;
}

XorEffect::XorEffect(uint32 eff_ms, bool checked)
                                       : map_window(game->get_map_window()),
                                         length(eff_ms), capture(NULL),
                                         u6_checked(checked && game->get_game_type()==NUVIE_GAME_U6),
                                         capture_installed(false), capture_generation(0),
                                         u6_generation(0), u6_active(false)
{
    if(u6_checked)
    {
        u6_generation=U6ObjListBridge::get()->generation();
        u6_active=U6ObjListBridge::get()->active();
    }
    this->pause_user();
    this->pause_anims();

    init_effect();
}

XorEffect::~XorEffect()
{
    if(u6_checked)
    {
        stop_timer();
        release_capture();
        this->release_pauses();
    }
}

bool XorEffect::u6_call_valid() const
{
    U6ObjListBridge *b=U6ObjListBridge::get();
    return !b->effects_frame_refused() && u6_generation==b->generation()
           && (!u6_active || b->active());
}

bool XorEffect::u6_capture_owned() const
{
    return capture_installed && capture && map_window->peek_overlay()==capture
           && map_window->get_overlay_generation()==capture_generation;
}

void XorEffect::release_capture()
{
    if(u6_capture_owned()) map_window->set_overlay(NULL);
    capture=NULL;
    capture_installed=false;
}

void XorEffect::cancel_wait()
{
    if(defunct) return;
    stop_timer();
    release_capture();
    this->release_pauses();
    mark_wait_cancelled();
}

void XorEffect::refuse()
{
    U6ObjListBridge::get()->effects_note_refused();
    cancel_wait();
}

void XorEffect::init_effect()
{
    // Existing overlays can have unguarded Fade/Peer/Swirl/potion aliases.
    // Only an explicit checked caller may refuse this unsupported overlap.
    if(u6_checked && (!u6_call_valid() || map_window->peek_overlay()))
    {
        refuse();
        return;
    }
    uint64_t before=map_window->get_overlay_generation();
    map_window->u6_screen_n=0; // [U6 orig] plan 128: 0x21145's 0x1297E(0) has no cross
    capture = map_window->get_sdl_surface();
    map_window->u6_screen_n=1;
    if(u6_checked && (!capture || !u6_call_valid() || map_window->peek_overlay()
                      || before!=map_window->get_overlay_generation()))
    {
        if(capture) SDL_FreeSurface(capture); // not installed: still our own allocation
        capture=NULL;
        refuse();
        return;
    }
    if(capture && game->get_game_type()==NUVIE_GAME_U6)
        map_window->u6_capture_indices(capture);
    map_window->set_overlay_level(MAP_OVERLAY_DEFAULT);
    map_window->set_overlay(capture);
    map_window->set_overlay_opaque(game->get_game_type()==NUVIE_GAME_U6); // (0xF2 inverted is 0xFF, not a hole)
    capture_installed=true;
    capture_generation=map_window->get_overlay_generation();

    if(U6DrvBlock::on() && game->get_game_type()==NUVIE_GAME_U6)
    {   // [U6 orig] plan 115a: 0x21145's square 8..168 is drawn on the screen, plain; the map's copy covers all but its last lines
        U6DrvBlock::flag(U6DrvBlock::BACK); U6DrvBlock::flag(U6DrvBlock::XOR);
        for(int i = 8; i <= 168; i++) { U6DrvBlock::dot(168, i, 0xd); U6DrvBlock::dot(i, 168, 0xd); }
    }
    else
    xor_capture(0xd); // changes black to pink
    if(!defunct) start_timer(length);
}

/* Timer finished. Cleanup. */
uint16 XorEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(u6_checked && defunct) return 0;
    if(msg == MESG_TIMED)
    {
        if(u6_checked && (!u6_call_valid() || !u6_capture_owned()))
        {
            refuse();
            return 0;
        }
        stop_timer();
        U6ObjListBridge::selftest_shot("xor");
        this->unpause_anims();
        this->unpause_user();
        if(u6_checked) release_capture();
        else map_window->set_overlay(NULL);
        delete_self();
    }
    return 0;
}

/* Do binary-xor on each pixel of the mapwindow image.*/
void XorEffect::xor_capture(uint8 mod)
{
    if(u6_checked)
    {
        if(defunct) return;
        if(!u6_call_valid() || !u6_capture_owned()) { refuse(); return; }
    }
    uint8 *pixels = (uint8 *)(capture->pixels);
    for(int p = 0; p < (capture->w*capture->h); p++)
        pixels[p] ^= mod;
}


/*** U6XRay ***/
U6XRay::~U6XRay()
{
    if(on)
        U6ObjListBridge::get()->xray_owner = false;
}

void U6XRay::begin()
{
    // [U6 orig] 0x241F5 / 0x241FB: ds:05E8 = 1, then 0x18F86 (plan 109i-31)
    U6ObjListBridge *b = U6ObjListBridge::get();
    MapWindow *map_window = Game::get_game()->get_map_window();
    b->view_special_set(1);
    if(!b->effect_render(true) && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST x-ray: the 0x18F86 with 05E8 = 1 was not run\n");
    map_window->set_x_ray_view(X_RAY_ON);
    map_window->updateBlacking();
    on = b->xray_owner = true;
    calls = 0;
    last = SDL_GetTicks();
}

bool U6XRay::step()
{
    // [U6 orig] 0x24200-0x2420D: 0x12C6C, 100 times (without the shadow list: by the clock)
    // (xray_owner cleared: the model was reset meanwhile, a new one is not this X-ray's)
    U6ObjListBridge *b = U6ObjListBridge::get();
    if((!b->xray_owner || b->effect_dispatch(false, true) != U6ObjListBridge::EFFECTS_DONE) && SDL_GetTicks() - last < 55)
        return false;
    last = SDL_GetTicks();
    return ++calls >= 100;
}

void U6XRay::end()
{
    // [U6 orig] 0x2420F..0x2421A: ds:05E8 = 0, 0x18F86, 0x12C6C, then "Done" and (0x330A7) the potion's deletion
    U6ObjListBridge *b = U6ObjListBridge::get();
    MapWindow *map_window = Game::get_game()->get_map_window();
    on = b->xray_owner = false;
    b->view_special_set(0);
    map_window->set_x_ray_view(X_RAY_OFF); // (before the last 0x12C6C draws)
    map_window->updateBlacking();
    if(b->effect_render(true))
        b->effect_dispatch(false, true);
    else if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST x-ray: the 0x18F86 with 05E8 = 0 was not run\n");
}


XRayEffect::XRayEffect(uint32 eff_ms)
{
	xray_length = eff_ms;
	init_effect();
}

void XRayEffect::init_effect()
{
	u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
	if(u6)
	{
		xray.begin();
		start_timer(1);
		return;
	}
	Game::get_game()->get_map_window()->set_x_ray_view(X_RAY_ON);
	start_timer(xray_length);
}

uint16 XRayEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(msg == MESG_TIMED)
    {
        if(u6 && !xray.step())
            return 0;
        stop_timer();
        if(u6)
            xray.end();
        else
            Game::get_game()->get_map_window()->set_x_ray_view(X_RAY_OFF);
        delete_self();
    }

    return 0;
}

U6SwirlEffect::U6SwirlEffect(Obj *callback_obj, SDL_Surface *captured) : map_window(game->get_map_window()), cube(callback_obj),
                                                   live(NULL), back(NULL), swirl(NULL), state(0)
{
    this->pause_user();
    this->pause_world();
    live = captured; // caller captured before deletion; effect starts only after the deletion succeeded
    map_window->set_overlay_level(MAP_OVERLAY_DEFAULT);
    map_window->set_overlay(live);
    map_window->set_overlay_opaque(true);
    start_timer(60);
}

U6SwirlEffect::~U6SwirlEffect()
{
    delete (U6Swirl::State *)swirl;
    if(back)
        SDL_FreeSurface(back);
}

uint16 U6SwirlEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(msg == MESG_TIMED && state == 0)
    {
        stop_timer();
        if(back == NULL)
        {
            // [U6 orig] 0x3945E redraws only the back buffer (FUN_11fb_09ce(0)) after the Codex was deleted.
            // Keep a copy of the pre-deletion screen, drop the overlay so the map is redrawn without the
            // Codex, capture that as the back buffer, then show the kept screen again.
            // These surfaces carry palette indices, without an SDL colour palette. A colour conversion
            // fails on the empty palette and would also change the indices used by the original swirl.
            SDL_Surface *kept = SDL_CreateRGBSurface(SDL_SWSURFACE, live->w, live->h, 8, 0, 0, 0, 0);
            if(!kept)
            {
                map_window->set_overlay_opaque(false);
                map_window->set_overlay(NULL);
                live = NULL;
                this->unpause_user();
                this->unpause_world();
                delete_self();
                return 0;
            }
            for(int y = 0; y < live->h; ++y)
                memcpy((uint8 *)kept->pixels + y * kept->pitch,
                       (const uint8 *)live->pixels + y * live->pitch, live->w);
            map_window->set_overlay(NULL); // frees the old live surface
            back = map_window->get_sdl_surface();
            live = kept;
            map_window->set_overlay(live);
            map_window->set_overlay_opaque(true);
            if(!back || back->pitch != live->pitch || back->w != live->w || back->h != live->h
               || live->w < 176 || live->h < 176)
            {
                map_window->set_overlay_opaque(false);
                map_window->set_overlay(NULL);
                live = NULL;
                this->unpause_user();
                this->unpause_world();
                delete_self();
                return 0;
            }
        }
        if(swirl == NULL)
        {
            int ox = ((live->w - 176) / 2) & ~1, oy = (live->h - 176) / 2;
            if(ox < 0) ox = 0;
            if(oy < 0) oy = 0;
            swirl = new U6Swirl::State((uint8 *)live->pixels + oy * live->pitch + ox,
                                       (const uint8 *)back->pixels + oy * back->pitch + ox, live->pitch);
        }
        if(((U6Swirl::State *)swirl)->step())
            start_timer(60);
        else
        {
            U6ObjListBridge::get()->code_use(U6ObjListBridge::CodeFate::EXCHANGE); // plan 113s S3c-2c: 0x39497
            // [U6 orig] 0x3563C:33-34: full redraw, "\nThe Codex has vanished!\n" (ds:2825), wait for a key
            map_window->set_overlay_opaque(false);
            map_window->set_overlay(NULL);
            live = NULL;
            state = 1;
            MsgScroll *scroll = game->get_scroll();
            scroll->display_string("\nThe Codex has vanished!\n");
            this->unpause_user();
            scroll->set_input_mode(true, NULL, true);
            scroll->u6_set_key_wait(); // [U6 orig] plan 109 §513 W6-1b-0: 0x35738 reads one key (0x17099)
            scroll->request_input(this, 0);
        }
    }
    else if(msg == MESG_INPUT_READY && state == 1)
    {
        this->unpause_world();
        if(cube)
            game->get_usecode()->message_obj(cube, MESG_EFFECT_COMPLETE, this);
        delete_self();
    }
    return 0;
}

PauseEffect::PauseEffect()
{
    this->pause_world();
    // FIXME: need a way to detect any keyboard/mouse input
    const bool u6_any = game->get_game_type() == NUVIE_GAME_U6 && game->is_orig_style();
    game->get_scroll()->set_input_mode(true, u6_any ? NULL : "\n", true);
    if(u6_any)
        game->get_scroll()->u6_set_key_wait(); // [U6 orig] plan 123: 0x39C16 reads one key (0x17099), whatever it is
    game->get_scroll()->request_input(this, 0);
}

/* The effect ends when this is called. (if input is correct) */
uint16 PauseEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(msg == MESG_INPUT_READY)
    {
        this->unpause_world();
        delete_self();
    }
    return 0;
}

WizardEyeEffect::WizardEyeEffect(MapCoord location, uint16 duration)
{
	game->get_map_window()->wizard_eye_start(location, duration, this);
}

void WizardEyeEffect::u6_panel_after()
{
	// [U6 orig] plan 109 §513 C1a: 24A61.c 47-48 - the eye's end: 0x1E272(roster[04B3]) when 04C0 is 0x92
	ViewManager *vm = Game::get_game()->get_view_manager();
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && vm && vm->get_current_view() == (View *)vm->get_inventory_view())
		{ vm->u6_cache_count_member(); vm->u6_cache_fill_member(); vm->u6_e70f_1e272(); } // (C2a: 0x1E272 fills the slots; 2b: 07CE corrected, the cells - no redraw, recorded)
}

uint16 WizardEyeEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(msg == MESG_EFFECT_COMPLETE)
    {
        delete_self();
    }

    return 0;
}

TextInputEffect::TextInputEffect(const char *allowed_chars, bool can_escape)
{
    this->pause_world();
    // FIXME: need a way to detect any keyboard/mouse input
	game->get_gui()->unblock();
    game->get_scroll()->set_input_mode(true, allowed_chars, can_escape);
    game->get_scroll()->request_input(this, 0);
}

/* The effect ends when this is called. (if input is correct) */
uint16 TextInputEffect::callback(uint16 msg, CallBack *caller, void *data)
{
    if(msg == MESG_INPUT_READY)
    {
    	input = *(std::string*)data;
    	if(game->get_game_type() == NUVIE_GAME_U6 && game->get_scroll()->was_input_escaped())
    		input.clear(); // [U6 orig] plan 123: 0x173CE - ESC leaves an empty line
        this->unpause_world();
        delete_self();
    }
    return 0;
}


PeerEffect::PeerEffect(uint16 x, uint16 y, uint8 z, Obj *callback_obj, bool no_prompt)
                     : map_window(game->get_map_window()), overlay(0),
                       gem(callback_obj), area(x, y, z), tile_trans(0),
                       map_pitch(0), quiet(no_prompt)
{
    uint8 lvl=0;
    map_window->get_level(&lvl);
    map_pitch = (lvl==0) ? 1024 : 256;
    game->get_event()->u6_peer_read = quiet;

    init_effect();
}

void PeerEffect::init_effect()
{
    // [U6 orig] plan 109 §513 R2b-2b3b-1d: 0x39866 (Alt-213 0x144F9, the gem / Peer spell 0x3282F) fills the map box through entry
    // 0x12, then 0x397A4's first plot goes through entry 9 - in the latent state (ds:ECC4 lo = 0) that never returns (r2b2/b25 P1)
    if(game->get_game_type() == NUVIE_GAME_U6 && game->is_orig_style() && game->get_view_manager()
       && game->get_view_manager()->u6_text_pair_frozen())
        game->get_view_manager()->u6_latent_peer_hang();
    overlay = map_window->get_sdl_surface();
    map_window->set_overlay_level(MAP_OVERLAY_DEFAULT);
    map_window->set_overlay(overlay);
    assert(overlay->w%PEER_TILEW == 0); // overlay must be a multiple of tile size
    if(game->get_game_type() == NUVIE_GAME_U6 && U6DrvBlock::on())
    {   // [U6 orig] plan 115a: the view is plotted on the screen and the back buffer, the map as it was, copied over it
        U6ObjListBridge::get()->code_run(U6RefCode::H_PEER);
        U6DrvBlock::flag(U6DrvBlock::BACK);
        return;
    }
    SDL_FillRect(overlay, NULL, 0);
    
    if(game->get_game_type() == NUVIE_GAME_U6)
        u6_peer();
    else
        peer();
}

namespace {
/* Adapter: map tile flags2 of a 40x40 cache cell for U6PeerView::fill. */
struct PeerMapFlags2 : public U6PeerView::Flags2Source
{
    Map *map; uint16 ox, oy; uint8 z;
    uint8_t flags2_at(int col, int row)
    {
        return map->get_tile(WRAPPED_COORD(ox + col, z), WRAPPED_COORD(oy + row, z), z, true)->flags2;
    }
};
}

/* [U6 orig] draw_block 0x397A4 colour class (U6PeerView::colour_class) mapped onto peer_tilemap. */
uint8 PeerEffect::u6_peer_class(uint8 flags1)
{
    return peer_tilemap[U6PeerView::colour_class(flags1)];
}

/* [U6 orig] peer_view 0x39866 (FUN_3789_1fd6), shared by the Peer spell (0x25495 case 39) and the gem:
 *  - area = the 40x40 terrain cache whose origin is ((leader - 16) & 0x3F8) on both axes (0x18146:16-19),
 *    so the leader sits in column/row 16..23;
 *  - on the surface (z 0) every square is drawn, with the original's asymmetric edge trimming when the
 *    cache origin is 0x3E0/0x3F0 (columns) or >= 0x3E0 (rows); z 5 draws everything; in dungeons
 *    (z 1..4) only squares reached by the sight fill are drawn, the rest stay black;
 *  - terrain squares use the tileflag1 colour class with the odd checkerboard parity; objects on a
 *    visible square are drawn with their own tile's class unless passable (0x397A4:37), multi-tile
 *    objects (tileflag2 0x80 wide -> left piece tile-1, 0x40 tall -> upper piece tile-1, both ->
 *    left tile-1, upper tile-2, upper-left tile-3; the visibility test is made for the base square only);
 *    actors are white markers with the even parity, actor 0 only while its in-party bit is set.
 *  Last of all the leader's square is filled white 4x4 (driver fn 6 colour 15 + fn 0x12 filled rectangle,
 *  0x39866:104), unconditionally - this also covers actor 0 (a boarded vehicle) without its in-party bit. */
void PeerEffect::u6_peer()
{
    U6ObjListBridge::get()->code_run(U6RefCode::H_PEER); // plan 112t
    Map *map = game->get_game_map();
    ObjManager *obj_manager = game->get_obj_manager();
    TileManager *tile_manager = map_window->get_tile_manager();
    MapCoord player_loc = game->get_player()->get_actor()->get_location();
    uint8 z = player_loc.z;
    uint16 ox = (uint16)(player_loc.x - 16) & 0x3F8, oy = (uint16)(player_loc.y - 16) & 0x3F8;
    area.x = WRAPPED_COORD(ox, z); area.y = WRAPPED_COORD(oy, z); area.z = z;
    int cx = (int)((uint16)(player_loc.x - area.x) & 0x3FF), cy = (int)((uint16)(player_loc.y - area.y) & 0x3FF);

    uint8 vis[40*40];
    memset(vis, 0, sizeof(vis));
    int col0 = 0, col1 = 40, row0 = 0, row1 = 40;
    bool dungeon = (z >= 1 && z <= 4);
    if(dungeon)
    {
        PeerMapFlags2 src; src.map = map; src.ox = area.x; src.oy = area.y; src.z = z;
        U6PeerView::fill(src, vis, cx, cy); // 0x18DB1 mode 2 (verified against the Python model, tools/compare/u6_peer_check.py)
    }
    else if(z == 0)
        U6PeerView::surface_ranges(ox, oy, col0, col1, row0, row1); // 0x39866:40-55

    uint16 maxw = overlay->w / PEER_TILEW, maxh = overlay->h / PEER_TILEW;
    for(int row = row0; row < row1 && row < (int)maxh; row++)
        for(int col = col0; col < col1 && col < (int)maxw; col++)
        {
            uint16 wx = WRAPPED_COORD(area.x + col, z), wy = WRAPPED_COORD(area.y + row, z);
            uint8 c = 0;
            if(!dungeon || (vis[row*40+col] & 0x80))
                c = u6_peer_class(map->get_tile(wx, wy, z, true)->flags1);
            blit_tile(col*PEER_TILEW, row*PEER_TILEW, c);
        }

    for(int row = 0; row < 40 && row < (int)maxh; row++)
        for(int col = 0; col < 40 && col < (int)maxw; col++)
        {
            if(dungeon && !(vis[row*40+col] & 0x80))
                continue;
            uint16 wx = WRAPPED_COORD(area.x + col, z), wy = WRAPPED_COORD(area.y + row, z);
            U6LList *objs = obj_manager->get_obj_list(wx, wy, z);
            if(objs)
            {
                for(U6Link *link = objs->start(); link != NULL; link = link->next)
                {
                    Obj *obj = (Obj *)link->data;
                    uint16 tn = obj_manager->get_obj_tile_num(obj->obj_n) + obj->frame_n;
                    Tile *t = tile_manager->get_tile(tn);
                    if(!(t->flags1 & (TILEFLAG_DAMAGING | TILEFLAG_BLOCKING)))
                        continue; // passable object tiles are not drawn (0x397A4:37)
                    blit_tile(col*PEER_TILEW, row*PEER_TILEW, u6_peer_class(t->flags1));
                    bool wide = (t->flags2 & TILEFLAG_DOUBLE_WIDTH) && col != 0;
                    bool tall = (t->flags2 & TILEFLAG_DOUBLE_HEIGHT) && row != 0;
                    if(wide)
                    {
                        blit_tile((col-1)*PEER_TILEW, row*PEER_TILEW, u6_peer_class(tile_manager->get_tile(tn-1)->flags1));
                        if(tall)
                        {
                            blit_tile(col*PEER_TILEW, (row-1)*PEER_TILEW, u6_peer_class(tile_manager->get_tile(tn-2)->flags1));
                            blit_tile((col-1)*PEER_TILEW, (row-1)*PEER_TILEW, u6_peer_class(tile_manager->get_tile(tn-3)->flags1));
                        }
                    }
                    else if(tall)
                        blit_tile(col*PEER_TILEW, (row-1)*PEER_TILEW, u6_peer_class(tile_manager->get_tile(tn-1)->flags1));
                }
            }
            Actor *actor = game->get_actor_manager()->get_actor(wx, wy, z, false);
            if(actor && (actor->get_actor_num() != 0 || actor->is_in_party()))
                blit_actor(actor);
        }

    // [U6 orig] 0x39866:104: the leader's square, solid white, drawn after everything else
    if(cx < (int)maxw && cy < (int)maxh)
    {
        tile_trans = 1;
        blit_tile(cx*PEER_TILEW, cy*PEER_TILEW, 0x0F);
        tile_trans = 0;
        blit_tile(cx*PEER_TILEW, cy*PEER_TILEW, 0x0F);
    }
}

PeerEffect::~PeerEffect()
{
    if(quiet) game->get_event()->u6_peer_read = false;
}

void PeerEffect::delete_self()
{
    if(quiet)
    {
        game->get_event()->u6_peer_read = false;
        game->get_event()->u6_peer_end();
        map_window->set_show_cursor(false);
    }
    map_window->set_overlay(NULL);
    // [U6 orig] plan 123: 0x39C20 - 0x18F86 after the key, before the caller goes on
    if(game->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active() && !U6ObjListBridge::get()->effect_render(true)
       && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST peer: the 0x18F86 at the end was not run\n");
    if(gem)
        game->get_usecode()->message_obj(gem, MESG_EFFECT_COMPLETE, this);
    else if(!quiet) // FIXME: I don't want prompt display here, so it's also in UseCode,
         // but it has to be here if no object was set. (until we have another
         // way to tell caller effect is complete, and return to player)
    {
        game->get_scroll()->command_prompt();
    }
    Effect::delete_self();
}

void PeerEffect::peer()
{
    uint16 w = overlay->w, h = overlay->h;
    // effect is limited to 48x48 area
    if(overlay->w > 48*PEER_TILEW) w = 48*PEER_TILEW;
    if(overlay->h > 48*PEER_TILEW) h = 48*PEER_TILEW;

    MapCoord player_loc = game->get_player()->get_actor()->get_location();
    uint16 cx = player_loc.x-area.x; // rough center of area
    uint16 cy = player_loc.y-area.y;
    area.x%=map_pitch; // we have to wrap here because we use a map buffer
    area.y%=map_pitch;
    uint8 *mapbuffer = new uint8[48*48]; // array of tile types/colors
    memset(mapbuffer, 0x00, sizeof(uint8)*48*48); // fill with black
    fill_buffer(mapbuffer, cx, cy);

    for(int x = 0; x < w; x += PEER_TILEW)
        for(int y = 0; y < h; y += PEER_TILEW)
        {
            uint16 wx = area.x+x/PEER_TILEW, wy = area.y+y/PEER_TILEW;
            uint8 tile_type = mapbuffer[(wy-area.y)*48 + (wx-area.x)];
            blit_tile(x,y, tile_type);
            if(tile_type != 0x00)
            {
                Actor *actor = game->get_actor_manager()->get_actor(wx,wy,area.z);
                if(actor)
                    blit_actor(actor);
            }
        }

    delete [] mapbuffer;
}

void PeerEffect::fill_buffer(uint8 *mapbuffer, uint16 x, uint16 y)
{
    uint16 wx = area.x+x, wy = area.y+y;
    uint8 *tile = &mapbuffer[y*48 + x];

    if(*tile != 0x00)
        return; // already filled

    wx %= map_pitch; // we have to wrap here because we use a map buffer
    wy %= map_pitch;
    *tile = get_tilemap_type(wx, wy, area.z);

    // stop at unpassable tiles
    // [U6 orig] not used for U6 any more (u6_peer): the original has no flood fill on the surface and a sight-boundary fill in dungeons.
    if(*tile != peer_tilemap[2]
       || game->get_game_map()->get_tile(wx, wy, area.z, true)->passable)
    {
        if(y > 0)
        {
            if(x > 0) fill_buffer(mapbuffer,x-1,y-1); // +-+-+
            if(y > 0) fill_buffer(mapbuffer,x,  y-1); // |\|/|
            if(x+1 < 48) fill_buffer(mapbuffer,x+1,y-1);
        }

        if(x > 0)     fill_buffer(mapbuffer,x-1,y);   // +-+-+
        if(x+1 < 48)  fill_buffer(mapbuffer,x+1,y);

        if(y+1 < 48)
        {
            if(x > 0) fill_buffer(mapbuffer,x-1,y+1); // |/|\|
                      fill_buffer(mapbuffer,x,  y+1); // +-+-+
            if(x+1 < 48) fill_buffer(mapbuffer,x+1,y+1);
        }
    }
}

inline void PeerEffect::blit_tile(uint16 x, uint16 y, uint8 c)
{
    uint8 *pixels = (uint8*)overlay->pixels;
    for(int j=0;j<PEER_TILEW && j<overlay->h;j++)
        for(int i=0;i<PEER_TILEW && i<overlay->w;i++)
        {
            if(peer_tile[i*PEER_TILEW+j] != tile_trans)
                pixels[overlay->w*(y+j)+(x+i)] = c;
        }
}

inline void PeerEffect::blit_actor(Actor *actor)
{
    tile_trans = 1;
    blit_tile((actor->get_location().x-area.x)*PEER_TILEW,
              (actor->get_location().y-area.y)*PEER_TILEW, 0x0F);
    tile_trans = 0;
    if(game->get_player()->get_actor() == actor)
        blit_tile((actor->get_location().x-area.x)*PEER_TILEW,
                  (actor->get_location().y-area.y)*PEER_TILEW, 0x0F);
}

inline uint8 PeerEffect::get_tilemap_type(uint16 wx, uint16 wy, uint8 wz)
{
    Map *map = game->get_game_map();
    // ignore objects (bridges and docks), and show coasts as land
    if(map->is_water(wx, wy, wz, true) && !map->get_tile(wx, wy, wz, true)->passable)
        return peer_tilemap[1];
    if(!map->is_passable(wx, wy, wz))
        return peer_tilemap[2];
    if(map->is_damaging(wx, wy, wz))
        return peer_tilemap[3];
    return peer_tilemap[0]; // ground/passable
}

WingStrikeEffect::WingStrikeEffect(Actor *target_actor)
{
	actor = target_actor;

	add_anim(new WingAnim(actor->get_location()));
}

uint16 WingStrikeEffect::callback(uint16 msg, CallBack *caller, void *data)
{
	switch(msg)
	{
		case MESG_ANIM_HIT :
			DEBUG(0,LEVEL_DEBUGGING,"hit target!\n");
			// [U6 orig] 0x252A7-0x252CC (plan 109i-42 §161): rand(1, 0x14), the hit, the EXP to the selected actor and the
			// wound text, in Lua u6_wing_strike_hit
			if(!(game->get_game_type()==NUVIE_GAME_U6 ? Game::get_game()->get_script()->call_wing_strike_hit(actor)
                                                     : Game::get_game()->get_script()->call_actor_hit(actor, (NUVIE_RAND()%20)+1))
               && game->get_game_type()==NUVIE_GAME_U6)
            { U6ObjListBridge::get()->effects_note_refused(); cancel_wait(); }
			break;
		case MESG_ANIM_DONE :
			delete_self();
			break;
	}
	return 0;
}

HailStormEffect::HailStormEffect(MapCoord target)
{
	add_anim(new HailstormAnim(target));
}

void WingStrikeEffect::cancel_wait()
{
    game->get_map_window()->get_anim_manager()->cancel_for(this);
    mark_wait_cancelled();
}

void HailStormEffect::cancel_wait()
{
    game->get_map_window()->get_anim_manager()->cancel_for(this);
    mark_wait_cancelled();
}

uint16 HailStormEffect::callback(uint16 msg, CallBack *caller, void *data)
{
	switch(msg)
	{
		case MESG_ANIM_HIT :
			DEBUG(0,LEVEL_DEBUGGING,"hit target!\n");
			// [U6 orig] plan 109 §513 F8a: with the shadow model 0x38C40 sets ds:1968 = 0 before 0x2C2E5(a, 1): no hit flash
			if(!Game::get_game()->get_script()->call_actor_hit((Actor *)data, 1, false, game->get_game_type()==NUVIE_GAME_U6 && U6ObjListBridge::get()->active())
               && game->get_game_type()==NUVIE_GAME_U6)
            { U6ObjListBridge::get()->effects_note_refused(); cancel_wait(); }
			break;
		case MESG_ANIM_DONE :
			delete_self();
			break;
	}
	return 0;
}

/*** AsyncEffect ***/
AsyncEffect::AsyncEffect(Effect *e)
{
	effect_complete = false;
	effect = e;
	effect->retain();
    effect_manager->watch_effect(this, effect);
}

AsyncEffect::~AsyncEffect()
{
	effect_manager->unwatch_effect(this);
    // Shutdown may have deleted the retained child earlier in the manager's list.
	if(!effect_manager->is_shutting_down()) effect->release();
}

// [U6 orig] Keep a refused/replaced call from reaching the post-display write phase.
// Cancellation is deliberately restricted to the concrete owner's checked interface.
bool AsyncEffect::run_checked(U6CheckedWait &cancel, bool process_gui_input)
{
    assert(dynamic_cast<Effect *>(&cancel)==effect);
    U6ObjListBridge *b=U6ObjListBridge::get();
    const bool u6=game->get_game_type()==NUVIE_GAME_U6;
    const bool active=b->active(); const unsigned gen=b->generation();
    if(u6) b->effect_begin(); // the checked wait owns this explicit pump, including generation fences
    if(!process_gui_input) this->pause_user();
    bool good=true;
    for(;;)
    {
        // Check before completion as a callback can complete and refuse in the same update.
        if(u6 && (effect->is_wait_cancelled() || b->effects_frame_refused() || gen!=b->generation() || (active && !b->active())))
        {
            b->effects_note_refused();
            effect_manager->unwatch_effect(this,effect);
            cancel.cancel_wait(); good=false; break;
        }
        if(effect_complete) break;
        game->update_once(process_gui_input);
        if(u6 && (effect->is_wait_cancelled() || b->effects_frame_refused() || gen!=b->generation() || (active && !b->active()))) continue;
        if(!effect_complete) game->update_once_display();
    }
    if(!process_gui_input) this->unpause_user();
    if(u6) b->effect_end();
    delete_self();
    return good;
}

/* The effect is marked as defunct after run finishes and will be removed from the system.*/
void AsyncEffect::run(bool process_gui_input)
{
	if(!process_gui_input)
		this->pause_user();
	for(;effect_complete == false;)
	{
		//spin world
		Game::get_game()->update_once(process_gui_input);
		if(!effect_complete)
			Game::get_game()->update_once_display();
	}
	if(!process_gui_input)
		this->unpause_user();
	delete_self();
}

uint16 AsyncEffect::callback(uint16 msg, CallBack *caller, void *data)
{

    // effect complete
    if(msg == MESG_EFFECT_COMPLETE)
    {
    	effect_complete = true;
    }

    return 0;
}
