#ifndef __TimedEvent_h__
#define __TimedEvent_h__

#include <list>
#include <string>
#include <cstdio>
#include "CallBack.h"
#include "ObjManager.h"

class Actor;
class CallBack;
class Event;
class GameClock;
class MapCoord;
class MapWindow;
class MsgScroll;
class Party;
class TimedCallbackTarget;
class TimedEvent;

/* A queue for our events.
 */
class TimeQueue
{
    std::list<TimedEvent *> tq;
public:
    TimeQueue() : tq() { }
    ~TimeQueue() { clear(); }

    bool empty() { return(tq.empty()); }
    void clear() { while(!empty()) pop_timer(); }

    void add_timer(TimedEvent *tevent);
    void remove_timer(TimedEvent *tevent);
    TimedEvent *pop_timer();
    bool delete_timer(TimedEvent *tevent);

    bool call_timer(uint32 now); // activate
    void call_timers(uint32 now); // activate all
};


#define TIMER_IMMEDIATE true
#define TIMER_DELAYED false
#define TIMER_REALTIME true
#define TIMER_GAMETIME false

/* Event activated by a timer. Add to one of the Event time-queues to start.
 * (THERE IS ONLY ONE SET)  The timed() method is called on activation,
 * and the timer may be automatically deleted or repeated.
 */
class TimedEvent
{
friend class TimeQueue;
friend class Event;
protected:
    TimeQueue *tq; // the TimeQueue; so we can add ourself
    uint32 delay, time; // timer delay, and next absolute time to activate
    sint8 repeat_count; // repeat how many times? (-1=infinite;0=stop)
    bool ignore_pause; // activates even if game is paused
    bool real_time; // time and delay is in milliseconds (false=game ticks/turns)
    bool tq_can_delete; // can TimeQueue delete this TimedEvent when done?
    bool defunct; // deleted; don't activate (use to stop timers from outside)

public:
    TimedEvent(uint32 reltime, bool immediate = TIMER_DELAYED, bool realtime = TIMER_REALTIME);
    virtual ~TimedEvent() { }
    virtual void timed(uint32 evtime) { DEBUG(0,LEVEL_ERROR,"TimedEvent: undefined timer method\n"); }

protected:
    // stop repeating, remove from tq if it won't delete it
    // NOTE: potential for bug here, this doesn't prevent it from being called once more
    void stop() { repeat_count = 0; if(!tq_can_delete) dequeue(); }
    // repeat once (or for requested count)
    void repeat(uint32 count = 1) { repeat_count = count; }

public:
    void queue(); // set tq, add to tq
    void dequeue(); // remove from tq, clear tq

    void set_time(); // set `time' from `delay'
    void stop_timer() { stop(); defunct = true; }
};


/* Print to stdout. (timer test)
 */
class TimedMessage : public TimedEvent
{
    std::string msg;
public:
    TimedMessage(uint32 reltime, const char *m, bool repeat = false)
    : TimedEvent(reltime), msg(m) { repeat_count = repeat ? -1 : 0; }
    void timed(uint32 evtime)
    {
        DEBUG(0,LEVEL_NOTIFICATION,"Activate! evtime=%d msg=\"%s\"\n", evtime, msg.c_str());
    }
};


/* Move the party to/from a dungeon or ladder or moongate. Characters off-screen
 * will teleport.
 */
class TimedPartyMove : public TimedEvent, public CallBack
{
protected:
    MapWindow *map_window;
    Party *party; // the party
    MapCoord *dest; // destination, where all actors walk to and disappear
    MapCoord *target; // where they reappear at the new plane
    uint32 moves_left; // walk timeout
    Obj *moongate; // if using a moongate
    uint8 wait_for_effect; // waiting for a visual effect to complete if not 0
    Actor *actor_to_hide; // this actor has reached exit and should be hidden
    bool falling_in;
    bool u6_post_user_pause; // only the user pause reacquired after stop_walking
    bool u6_initial_walk_pause; // Party entry owns its initial world/user request
public:
    bool u6_level_change;       // plan 109 §497: a ladder / cave walk is 0x186DE (else a gate / Gate Travel: 0x18668(1))
protected:
    bool u6_orig_done;          // plan 109 §496-497: without the shadow list the original's 0x185BE placed and formed the party

public:
    TimedPartyMove(MapCoord *d, MapCoord *t, uint32 step_delay = 500);
    TimedPartyMove(MapCoord *d, MapCoord *t, Obj *use_obj, uint32 step_delay = 500);
    TimedPartyMove(uint32 step_delay = 500);
    ~TimedPartyMove();
    void init(MapCoord *d, MapCoord *t, Obj *use_obj);
    void acquire_walk_pause(); // Party entry only; direct timers/RestGather do not acquire
    void timed(uint32 evtime);

    uint16 callback(uint16 msg, CallBack *caller, void *data = NULL);

protected:
    bool move_party();
    bool fall_in();
    void hide_actor(Actor *person);
    void change_location();
};


/* Move the party into a vehicle and start it when everyone is there.
 */
class TimedPartyMoveToVehicle : public TimedPartyMove
{
    Obj *ship_obj; // vehicle center
public:
    TimedPartyMoveToVehicle(MapCoord *d, Obj *obj, uint32 step_delay = 125);
    void timed(uint32 evtime);
};


#if 0
class TimedRTC : public TimedEvent
{
public:
    TimedRTC() : TimedEvent(1000) { repeat_count = -1; }
    void timed(uint32 evtime)
    {
//        Game::get_game()->get_player()->pass();
    }
};
#endif


//FIXME: It isnt container search. Its a msgscroll effect to print one line at a time.
/* Dump one item at a time out of a container, and print it's name to MsgScroll.
 */
class TimedContainerSearch : public TimedEvent
{
    MsgScroll *scroll;
    UseCode *uc;
    ObjManager *om;
    Obj *container_obj;
    Obj *prev_obj; // removed from container
public:
    TimedContainerSearch(Obj *obj);
    void timed(uint32 evtime);
};


/* Send timer message to callback target after `wait_time' is up, passing it
 * some target-defined data.
 *  new TimedCallback(PowderKeg, (void *)my_powderkeg_data, time_to_explode);
 */
class TimedCallback : public TimedEvent, public CallBack
{
public:
    TimedCallback(CallBack *t, void *d, uint32 wait_time,
                  bool repeat = false);
    virtual ~TimedCallback() {  }
    virtual void timed(uint32 evtime);
    void clear_target() { set_target(NULL); }
};


class GameTimedCallback : public TimedCallback
{
public:
    GameTimedCallback(CallBack *t, void *d, uint32 wait_time, bool repeat = false);
    ~GameTimedCallback() {  }
};


/* Advance gameclock up to 24hours from start time. The callback is used every
 * hour from the start time, up to and including the stop time.
 */
class TimedAdvance : public TimedCallback
{
    GameClock *clock;
    uint16 advance; // minutes requested
    uint8 minutes_this_hour;
protected:
    uint16 minutes; // minutes advanced
    uint16 rate; // rate is minutes-per-second
    uint32 prev_evtime; // last time the timer was called

public:
    TimedAdvance(uint8 hours, uint16 r = 60);
    TimedAdvance(std::string timestring, uint16 r = 60); // "HH:MM"
    virtual ~TimedAdvance() { }

    void init(uint16 min, uint16 r); // start time advance

    virtual void timed(uint32 evtime);
    bool time_passed(); // returns true if stop time has passed
protected:
    // plan 109i-42 §114-e: called after every clock minute (an hour's U6 weather can run Lua); false ends this call
    virtual bool advance_owned() { return true; }
    void set_minutes_advanced(uint16 m) { minutes = m < advance ? m : advance; }
public:
    void get_time_from_string(uint8 &hour, uint8 &minute, std::string timestring);
};


/* Camping in the wilderness. Move everyone into a circle and place a campfire
 * in the center.
 */
class TimedRestGather : public TimedPartyMove
{
public:
    TimedRestGather(uint16 x, uint16 y, bool follow_before = true);
    ~TimedRestGather();

    void timed(uint32 evtime);

protected:
    bool move_party();
    void check_campfire();
    bool u6_shadow;     // [U6 orig] plan 109i-43-1: the original's passes on the shadow list (0x3A48B..0x3A4F5)
    unsigned u6_generation;
    bool u6_user_pause, u6_follow_before, u6_finished;
    uint8 u6_rounds;    // ds:[bp-0x10]: at most 20 passes
    uint8 u6_z;
    int u6_cx, u6_cy;   // ds:2C56 / 2C58 the passes read (plan 109i-42 §75)
};

/* Camping in the wilderness. Do a TimedAdvance until the requested time. The
 * camp can be broken by nearby foes.
 */
class TimedRest : public TimedAdvance
{
    Party *party;
    MsgScroll *scroll;
    Actor *lookout;
    bool sleeping; // false: mealtime, true: sleeping
    uint8 print_message; // which message is to be printed next
    Obj *campfire;
    uint8 number_that_had_food;
    uint8 rest_hours;          // [U6 orig] requested hours (heal only when > 3)
    uint8 ambushed;            // [U6 orig] cmd_rest local_6: 0 none, 1 guard heard something, 2 ambushed with no guard
    sint16 first_without_food; // [U6 orig] cmd_rest local_10: roster index of the first member without food, -1 = all fed
    bool u6_shadow;            // [U6 orig] plan 109i-43-2: the meal on the shadow list (0x3A4F7..0x3A620)
    uint16 u6_si;              // cmd_rest si: the meal loop's tick / the 10-minute step
    sint16 u6_heal_limit = 0;  // cmd_rest [bp-0Eh] after the meal: the first without food, or the count then (plan 113o O3)
    uint8 u6_guard_wt;         // cmd_rest [bp-8]: the guard's worktype before 0xC
    void u6_meal(uint32 evtime);
    void u6_sleep();           // plan 109i-43-3: 0x3A630..0x3A6EE
    void u6_step(uint32 evtime); // plan 109i-43-3: one step of 0x3A6F7..0x3A77E
    void u6_end();             // plan 109i-43-4: 0x3A781..0x3A8AE
    // plan 109i-42 §114-e: the rest's lifetime. A callback (Lua, an AsyncEffect pump, an update's egg/weather) can load
    // another native world, reset or stop the shadow list, or start another rest. The timer owns its native world
    // (ActorManager::u6_native_generation) and Event's rest-timer slot; the shadow path also needs its bridge model.
    unsigned long long u6_world;
    unsigned u6_epoch; const void *u6_root; // the bridge model (U6ObjListBridge::CallOwner) at construction
    bool u6_retired;           // ownership lost: the destructor returns only this timer's input and watch
    bool u6_lease;             // u6_effect_user_pause(this) - the shadow rest's input lease
    bool u6_legacy_pause;      // the legacy pause_user() this rest inherited (legacy entry), released once
    uint64_t u6_campfire_token; // EggManager physical watch of the temporary campfire
    bool u6_slept, u6_synced;  // the shadow sleep began / the legacy fallback took over its elapsed time
    uint16 u6_sleep_clock;     // hour * 60 + minute when the shadow sleep began
    bool u6_owned();
    bool u6_shadow_ok();       // owned, the same bridge model, and the shadow list still active
    bool u6_lost();            // !u6_owned(): retire (stop, no further world access)
    bool u6_campfire_alive();
    void u6_release_input();
    bool advance_owned() { return !u6_lost(); }
public:
    TimedRest(uint8 hours, Actor *lookout, Obj *campfire_obj);
    ~TimedRest();

    void timed(uint32 evtime);
    void eat(Actor *actor, uint8 member_num);
    void bard_play(bool header = true);
    void sleep();
};

#endif /* __TimedEvent_h__ */
