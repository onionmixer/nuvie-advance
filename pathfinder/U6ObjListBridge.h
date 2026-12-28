#ifndef __U6ObjListBridge_h__
#define __U6ObjListBridge_h__
/* [U6 orig] Shadow bridge (plan 28 2a-3a): keeps the original object-list model (U6ObjList.h) in step with the
 * engine after an original-format load, without changing the game. nuvie stays the authority; the bridge replays
 * what nuvie did as the original list operations and stops ("compatibility") at the first thing it cannot follow.
 * Step 1: capture at load and model initialisation in the order of 0x14A6A. */
#include <map>
#include <set>
#include <string>
#include <vector>
#include <algorithm>
#include "nuvieDefs.h"
#include "U6BackBuffer.h"
#include "U6PartyPanel.h"
#include "U6ObjList.h"
#include "U6CanMoveTo.h"
#include "U6Combat.h"
#include "U6Death.h"
#include "U6Resurrect.h"
#include "U6Switch.h"
#include "U6Search.h"
#include "U6Vehicle.h"
#include "U6Horse.h"
#include "U6Render.h"
#include "U6View.h"
#include "U6Ambient.h"
#include "U6RefCode.h"
#include "U6Effects.h"
#include "U6FlightPicture.h"
#include "U6ExplosionFootprint.h"

class Obj;
class NuvieIO;
namespace U6Schedule { struct State; }
class Actor;
class U6LList;

enum U6ObjListTxn { U6OL_NONE = 0, U6OL_MOVE, U6OL_CONSTRUCT, U6OL_EGG, U6OL_MOONGATE, U6OL_CLEANUP, U6OL_COMMAND, U6OL_FACE, U6OL_VEHICLE, U6OL_HORSE, U6OL_HORN, U6OL_REST };
enum U6ObjListGet { U6OL_GET_STACK, U6OL_GET_TORCH, U6OL_GET_OBJ };
enum U6ObjListDrop { U6OL_DROP_BREAK_STACK, U6OL_DROP_BREAK_FRAME, U6OL_DROP_BREAK_DELETE, U6OL_DROP_CONT_STACK,
                     U6OL_DROP_CONT_OBJ, U6OL_DROP_MAP_STACK, U6OL_DROP_MAP_OBJ };
enum U6ObjListMove { U6OL_MOVE_MAP_INSERT, U6OL_MOVE_MAP_RELOCATE, U6OL_MOVE_MAP_NONE,
                     U6OL_MOVE_ACTOR_STACK, U6OL_MOVE_ACTOR_OBJ, U6OL_MOVE_CONT_STACK, U6OL_MOVE_CONT_OBJ };

class U6ObjListBridge : public U6ObjList::BlockSource
{
public:
    bool block_filed(Obj *o);         // plan 112d: o waits in a block file (no record now)
    static U6ObjListBridge *get();

    void reset();                                   // any load starts: no model
    bool sched_fallback = false;                    // plan 109 S6f-3: stopped while the original machine was live
    void begin_original_load();                     // load_new / load_original: capture the objblk records
    bool loading_original() const { return capture_on; }
    bool original_load_actor(NuvieIO *objlist, uint8 &id, bool &aboard) const; // saved selector, no native WT scan
    void set_block(int blk) { cur_blk = blk; }      // the caller names the block of the next load_super_chunk
    bool capturing() const { return capture_on && cur_blk >= 0; }
    void capture(Obj *obj, const uint8 raw[8]);
    void init_model(NuvieIO *objlist, uint16 lx, uint16 ly, uint8 lz); // after the actors/party/player are loaded

    bool active() const { return shadow; }
    // A callback can replace every table/binding while a pure core still borrows Mem.
    // Cancellation is caught inside native entry points, never through the Lua C ABI.
    struct CallOwner {
        U6ObjListBridge *bridge; U6ObjList::Mem *root; unsigned epoch;
        explicit CallOwner(U6ObjListBridge *b) : bridge(b), root(b->m), epoch(b->model_generation) {}
        bool same() const { return epoch == bridge->model_generation && root == bridge->m; }
        bool current() const { return same() && bridge->active(); }
        void require() const;
    };
    struct CallCancelled { CallOwner owner; explicit CallCancelled(const CallOwner &o) : owner(o) {} };
    int terrain_tile(U6ObjList::Mem &s, int z, int y, int x); // 18C09 on the explicit live/trial model
    int terrain_projection_tile(uint16 z, uint16 y, uint16 x) const; // readonly 18C09 from current process state
    bool terrain_projection(uint16 z, std::vector<uint8> &out) const; // stable caller-owned 256-square atlas
    uint16 movement_level(Actor *actor, uint8 packed_z) const; // global word for the selected FFFF/F Avatar's movement
    bool player_step_cost(int dir); // active-only 27C11..27CCF; caller re-reads the selected actor after step-aside
    bool selftest_player_snapshot(std::vector<uint8> &out) const; // U6_SELFTEST only; sparse DS + qty + far MF/WT, read-only
    bool selftest_sequence_clean() const {
        return !seq_upd && !copy_mem && copy_ov.empty() && !gather_made && !gd_fn && !gd_pre && !gd_ctx
            && !tele_parking && !gather_avatar && (!m || (!m->move_flags && !m->tile_damage && !m->tile_damage_ctx && !m->dat06e6));
    }
    void selftest_player_phase(const char *phase); // opt-in trace/snapshot and one-shot stop/reset injection
    // 0x1838C (ObjManager::u6_update): nuvie's cleanup reports what it deleted, then the model runs its window and
    // cache refresh and must have deleted the same temporary actors / map objects (bodies go with their actor)
    void note_engine_delete_actor(int id) { if(shadow) engine_del_actors.push_back(id); }
    void note_engine_delete_obj(Obj *o) { if(shadow) engine_del_objs.push_back(o); }
    void leader_update(uint16 x, uint16 y, uint16 z);
    void sync_payload();
    void sync_centre();   // [U6 orig] plan 109i-41a: the model's ctr_x/ctr_y (ds:2C56/2C58) = MapWindow::u6_effect_centre
    void centre_model(int &x, int &y) const { x = m ? m->ctr_x : -1; y = m ? m->ctr_y : -1; }
    void write_save_centre(NuvieIO *out); // OBJLIST 1BFD..1C02: global centre including the full word level
    // [U6 orig] plan 109 schedule S1: the original schedule machine's saved state, owned here independently of the
    // shadow model - far 9491 (entry index, OBJLIST 0x10F1), far 8C42 (path commands, 0x1AF1), ds:2CAA..2CC1 (the
    // 8 path slots' actor / command / step, 0x1C51); 14A6A / 14EDF move 0x100 / 0x100 and (in 2C4A..2CCB) 24 bytes
    struct TileFlags { const uint8 *f1, *f2, *f3; };      // plan 112s: the three flag tables as the program reads them now
    struct SchedStore { uint8 index[0x100], path[0x100], slots[24]; uint8 wt_file[0x100]; bool loaded; }; // wt_file: OBJLIST 0x11F1 as loaded (S2 tests)
    SchedStore sched_store = SchedStore();
    void sched_load(NuvieIO *objlist);
    void sched_save(NuvieIO *objlist);
    // plan 109 schedule S2a: the port's 0x2AED5 on copies (nothing of the game changes) - false + why when refused
    bool sched_dry_hourly(int hour, int day, bool file_wt, std::string &out, int mut_a = -1, int mut_ow = 0, int what = 1); // what: 1 hourly, 0 pass, 2 both, 3 both + 4 rounds of steps
    // S6f: the original schedule machine is live by default; U6_SCHED_LIVE=0 keeps nuvie's own (comparison / diagnosis)
    static bool sched_live_on() { const char *e = getenv("U6_SCHED_LIVE"); return !e || strcmp(e, "0") != 0; }
    bool sched_live_now() { return sched_live_on() && (active() || loading_original()); }   // S6f: the machine owns the NPCs now
    bool sched_hourly_live();                                  // S6a: 0x2AED5 at each hour (GameClock::inc_hour)
    int sched_pass_loop = 0, sched_pass_a = 0; bool sched_pass_noplan = true, hd_rearless = false;   // plan 112m: where 0x2A3BA goes on after a rider's 0x34C80; a dismount without a back
    bool sched_pass_live();                                    // S6b: 0x2A3BA
    bool sched_live_run(int what, int act = -1, int fill = 0xA5, std::vector<uint8_t> *probe_ws = 0);
    bool sched_entry(int a, int &x, int &y, int &z, int &w);   // S6c-2: the current entry (9491 + B421) as the original reads it
    bool sched_lie_trial(U6ObjList::Mem &t, U6Schedule::State &st, int a);   // S6b-2: 0x2B5A4 on the run's copy
    int walk_scope = 0;                                        // §290: inside an on-foot Player::moveRelative (0x2787E)
    int veh_step_x = -1, veh_step_y = -1;                      // plan 109 F4c-1 A: a skiff step's destination (the update's)
    int veh_q_x = -1, veh_q_y = -1;                            //   and its last 0x25D7F's square
    int sched_f17a1 = 0;                                       // S6d-2: ds:17A1 for the next live schedule run
    uint8 planner_ws[0x1280]; uint8 planner_known[0x1280] = {0};   // S6e-2: the live planner's writes since the last 0x1297E
    std::vector<uint8> bb_drawn, bb_drawn_known; unsigned bb_drawn_gen = ~0u;   // S6e-2: what 0x1297E last drew
    void bb_capture(bool shown);                                         // S6e-2: MapWindow::u6_effect_screen
    bool bb_render_now(std::vector<uint8> &buf, std::vector<uint8> &known);
    void bb_fill_rest(U6ObjList::Mem &x);
    bool sched_outside_live(int a);                            // S6c: 0x2AB7A's out-of-window branch
    bool sched_adopt_live(int a);                              // S6c: 0x27FE6 for an in-window wt 0x80
    bool sched_dispatch_live(int a);                           // S6c: 0x29BDA for wt 0x81, 0x83..0x86
    struct SchedProc { uint8 g[0x13]; uint16 tele_budget, search_count; };   // ds:EBC4..EBD6, 17A5, 17A7 (process globals, BSS 0)
    SchedProc sched_proc = SchedProc();
    void sync_payload_public() { sync_payload(); }             // S6a tests
    int actor_word(Actor *a);                                  // S6a tests: u6_objw_actor
    std::vector<uint8> sched_ds1a2_test;                   // S2c (test only): ds:01A2-02A9
    int selftest_flight_audio = -1;                        // §513 F1 test: -1 SoundManager's audio flag, 0 / 1 forced (flight sound)
    uint8 pal_count = 0;                                   // S6-0: ds:01D2 (exe 0; a process global, loads keep it)
    void palette_tick();                                   // S6-0: 0x114D0's count
    void sched_ds1a2(uint8 out[0x108]);                    // S6-0: ds:01A2-02A9 now
    void actor_word_written(Actor *a); // explicit original word write, including record 0 / a restored zero word
    void actor_hit_result(Actor *a, bool wrote_word, int pending);
    void dead_rolled(Actor *a, uint8 cleared);       // plan 113b: the time step's status rolls on a dead actor, into its record
    void status_sync(Actor *a);       // plan 109i-42 §45: nuvie's status byte into the model (a conversation JOIN / LEAVE)
    uint8 model_status(Actor *a) const;     // plan 131: the byte for the model (record 0 keeps its party bit)
    uint8 live_status(Actor *a) const;      // and the model's byte for nuvie's actor (actor 0 keeps its own)
    Obj *horse_converse_old_back() const { return hc_old_back; }   // plan 109i-42 §60: the buyer's back that 0x34AC1 leaves behind
    bool horse_converse_old_back_temp() const { return hc_old_back && hc_old_rec >= 0 && (m->flags[hc_old_rec] & 0x20); } // plan 109i-42 §62
    std::set<int> orphan_backs;           // plan 109i-42 §62: records of backs nobody rides (deleted as objects)
    void rear_release(Actor *rider); bool rear_follow(Actor *rider);   // plan 112m
    void rear_adopt(Actor *rider, int sel); int rear_body_pick(int a, int z); int rear_other_part(int a);   // plan 109i-42 §70
    int rear_other_part_in(U6ObjList::Mem &mm, int a);  // plan 109i-42 §135: 0x19613 on any model (a run's copy)
    bool selftest_rear_owner_guard(int a, int kind); // U6_SELFTEST only; restores all injected ownership
    void rear_load_fixup(); void rear_step(Actor *rider, uint8 new_z);
    bool gather_hazard(int r, uint8_t *mf, uint8_t *mf_out, void (*td_out)(void *, int), void *tc_out, int k_out, const int *roster, int n, bool aboard = false,
                       bool corpser = false); // plan 109i-42 §59; §126: corpser - the escape roll / hit (Lua) instead of 0x12F9B
    struct HzHome { uint16 x, y; uint8 z; bool vis; unsigned epoch, lifetime; bool dead, moved; };   // (dead: plan 113m M5, where nuvie's death left it; moved: gather_hazard has put that one on the run's square)
    std::map<int, HzHome> hz_home;
    // plan 109i-42 §133: a rider's back (and its head's type / frame) as nuvie had it before gather_hazard put it on the run's square
    struct HzBack { int rec; uint16 x, y; uint8 z, frame; uint16 head_n; uint8 head_frame; int actor; unsigned epoch, lifetime; };
    std::map<Obj *, HzBack> hz_back;
    // plan 109 §511: a rider's back owned before a live run re-owned it by the model's geometry (hz_restore puts it back)
    struct HzOwner { Obj *back; unsigned epoch, lifetime; };
    std::map<int, HzOwner> hz_owner;
    void hz_restore();                    // plan 109i-42 §61: back to hz_home after a stop
    void (*gd_fn)(void *, int) = NULL; void *gd_ctx = NULL;   // plan 109i-42 §68: a gathering run's roster compaction on a death
    // plan 109i-42 §75: true when the death in the run is the selected member's (0x2C4DD's 0x13B62 inside it) - the death
    // look is put on nuvie's objects before gd_fn, whose 0x1838C needs every list event bound
    bool (*gd_pre)(void *, int) = NULL;
    int death_keep_wt = -1;               // plan 109i-42 §75: the actor whose WT 0x13B62 wrote inside its death (Lua keeps it)
    // plan 109i-42 §84: the selected Avatar's death in a ground down-ladder walk - use_ladder allows it (tele_ladder_avatar),
    // GatherRun::death marks it (gather_avatar) and Lua's actor_hit runs 0x2A86A / 0x1890C right there (u6_gather_avatar_death)
    bool tele_ladder_avatar = false;
    int gather_avatar = 0;
    // [U6 orig] plan 109i-42 §224: the selected Avatar died in the live walk of an aboard switch (skiff -> ship): the
    // original's party is on foot since 0x274B5(1) - nuvie leaves the old vehicle for good after that hit
    bool aboard_promote = false;
    Obj *promoted_vehicle = NULL;                       // the old skiff / raft object made then (not on the map)
    void aboard_promote_leave();
    bool take_aboard_promote(Obj **old_vehicle) { bool k = aboard_promote; aboard_promote = false; *old_vehicle = promoted_vehicle; promoted_vehicle = NULL; return k; }
    // plan 109i-42 §116: ds:17B2 (party swap) as the outer run's walk has it while a hazard inside it runs (a step's death
    // with 0 - 0x29317 / 0x291E0 put 1 back only before they return); 1 otherwise (its initial data, every walk's end).
    // A run set up inside (the resurrection's 0x185BE / 0x26F03, which read it and do not write it) starts from it
    int d17b2 = 1;
    bool take_gather_avatar() { bool k = gather_avatar != 0; gather_avatar = 0; return k; }
    // [U6 orig] plan 109i-42 §231 / §232: a hit on the selected Avatar a (actor 1) inside the caller's call raises him there
    // (0x2C2E5:186 -> 0x2A8DA -> 0x2A86A -> 0x1890C): arm before the call, then avatar_raise_taken(armed) - true when the
    // resurrection ran (Lua's actor_hit took the mark); the mark is cleared either way
    bool arm_avatar_raise(Actor *a);
    bool avatar_raise_taken(bool armed) { if(!armed) return false; bool k = gather_avatar == 0; gather_avatar = 0; return k; }
    bool take_death_keep_wt(int a) { bool k = death_keep_wt == a; death_keep_wt = -1; return k; }        // plan 109i-42 §61: party members' squares before a gathering hazard placed them
    unsigned gather_hazards = 0;          // plan 109i-42 §59: hazards run inside gatherings / formations (they commit nuvie's party)
    void status_sync_gather();        // plan 109i-42 §45: before a gathering (0x183B2): party members and living map actors
    int effect_exchange() const { return screen_exchange; }
    void effect_exchange(int n) { screen_exchange = n & 0xFFFF; } // ds:2A48, consumed by screen(1)
    int effect_pending() const { return shadow ? m->dat17b0 : inactive_pending; }
    void effect_input_idle() { if(!effect_depth) idle_enable = 1; } // 0x15541: keyboard poll returned zero
    uint16 effect_idle_counter() const { return idle_counter; }
    uint16 effect_idle_enable() const { return idle_enable; }
    void effect_idle_state(uint16 counter, uint16 enable) { idle_counter = counter; idle_enable = enable; }
    bool tiles_before_idle(); // true: active U6 or a display scope owns/froze this tile step
    bool view_load();                 // [U6 orig] the load's 0x14ED7 (plan 109i-29c)
    bool view_is_special() const { return view_special != 0; }
    void view_special_set(uint16 v) { view_special = v; } // [U6 orig] ds:05E8 (plan 109i-31)
    int view_available(uint8 a, const char *site); // [U6 orig] 0x1EE03 on the view image (plan 109i-30); -1: no view image
    bool view_light_byte(uint8 &l) const { if(view_ds.empty()) return false; l = view_light; return true; } // OBJLIST 0x1BFC
    bool party_lit_torch();           // test only (plan 109i-42 §153: readied lit torch with fuel)
    bool view_light_turn(bool torch); // [U6 orig] 0x13959..0x13A0E (plan 109i-29b); false: the full frame was refused
    void view_pass(bool full = false); void view_tile(int mode, int row, int col, int tile); void flash_screen() { if(shadow) scr_capture(); screen_exchange = 0; }   // plan 113l: 0x2C20F's calls
    bool effect_render(bool full = false, bool own = false); // 0x1CB82 (full: 0x18F86, plan 109i-29a); false: an unsupported active/binding boundary
    bool full_redraw();                   // 0x39231 (plan 109i-42 §81): the Avatar's death and the arrest
    const U6Render::State &effect_render_state() const { return render_state; }
    int ambient_list_byte(int off, int v); // plan 109 §513 E1: byte off of ds:ECA2[4] / ECAA / ECAC[4] (v < 0 reads, else writes v)
    void ambient_past_byte(int n, uint8 v); // plan 109 §513 R1: E6F9 + N into the driver / runtime words E2 reads past the list
    bool effect_busy() const { return effect_depth!=0; }
    bool ambient_ready() const { return shadow && !cmd_on && txns.empty() && (!effect_depth || effects_phase_depth); }
    bool effect_sound();
    bool run_sound();                                     // plan 131 U2
    bool run_redraw = false;                              // plan 131 U3: nuvie's own full redraw is due after a gathering's passes
    enum EffectsResult { EFFECTS_DONE, EFFECTS_NOT_READY, EFFECTS_REFUSED };
    EffectsResult effect_flush_hatch();                   // plan 131 U5
    EffectsResult effect_dispatch(bool only_pending=false, bool explicit_call=false);
    void effect_pending(uint16 value) { if(shadow) m->dat17b0=value; else inactive_pending=value; }
    uint16 effect_enabled() const { return effects_enabled; }
    void effect_enabled(uint16 value) { effects_enabled=value; }
    uint8 effect_quake() const { return effects_quake; }
    void effect_quake(uint8 value) { effects_quake=value; }
    void effect_quake_request(uint8 value) { if(value) effects_quake=value; }
    bool effects_owns_idle() const { return shadow || effect_depth || effects_frame_owned; }
    void effects_frame_begin() { if(!effect_depth) { effects_frame_owned=false; effects_frame_failed=false; } }
    bool effects_frame_refused() const { return effects_frame_failed; }
    void effects_note_refused() { effects_frame_owned=true; effects_frame_failed=true; }
    void selftest_effects_callback(int phase, int action, uint16 pending, uint16 gate, uint8 quake);
    void selftest_effects_after(int phase);
    const U6Ambient::State &ambient_state() const { return sound_state; }
    void ambient_turn();
    bool ambient_bell();
    void selftest_ambient(uint16 limit, uint16 driver, uint8 clock, uint8 bell, uint8 previous);
    void selftest_ambient_failure(int mode) { if(getenv("U6_SELFTEST")) ambient_failure=mode; }
    const std::vector<uint16> &ambient_events() const { return sound_events; }
    unsigned ambient_samples() const { return sound_samples; }
    bool ambient_complete() const { return sound_complete; }
    void selftest_render_state(uint16 selection, uint16 musician, uint8 position, uint8 song);
    bool selftest_render_binding(Obj *o, bool bound); // U6_SELFTEST only, reversible missing-binding injection
    void selftest_idle_query(std::vector<uint32> &out) const; // U6_SELFTEST only, numeric iterator state
    void selftest_idle_query_seed(int x, int y); // a real unrelated map query, to expose leaked preflight queries
    unsigned generation() const { return model_generation; }
    std::vector<int> square_walk(int x, int y, int z) const; // plan 126 G21: the records at a square, the first walked (drawn on top) first
    // A slot's Actor pointer can survive death, release and reallocation within one model generation.
    void note_actor_lifetime(int a) { if(a >= 0 && a < 0x100) ++actor_lifetimes[a]; }
    unsigned actor_lifetime(int a) const { return actor_lifetimes[a]; }
    void effect_begin() { ++effect_depth; }
    void effect_end() { if(effect_depth) --effect_depth; }
    // can_move_to items for (x, y, z) in the original list order (map_objects_first_at / next_at 0x19C1A/0x199FF):
    // false when a record cannot be matched to an engine object
    bool model_items(std::vector<U6CanMoveTo::Item> &items, uint16 x, uint16 y, uint16 z, bool others);
    int cannon_aim(Obj *source, uint16 *x, uint16 *y, uint8 *z); // -1 refused, 0 inactive, 1 range-clipped target
    // [U6 orig] plan 109i-38: 0x2BB2F's result for the last cannon_aim - reached (1), the last tile that passed
    // (ds:EBFE/EC00) and the step direction (ds:1D02/1D06 of the frame)
    struct CannonPlan { bool valid, reached; uint16 last_x, last_y; int dx, dy; uint8 z; };
    CannonPlan cannon_plan = { false, false, 0, 0, 0, 0, 0 };
    int cannon_target(unsigned gen, uint16 x, uint16 y, uint8 z); // 0x19C1A + 0x1B687 == 0: the record, -1 none, -2 refused
    struct ModelFootprintHost : U6ExplosionFootprint::Host {
        U6ObjListBridge *b; U6ObjList::Mem *m; uint8 z; int count; bool anywhere;   // (anywhere: plan 112j, no loaded block asked)
        ModelFootprintHost(U6ObjListBridge *bridge, U6ObjList::Mem *mem, uint8 level) : b(bridge), m(mem), z(level), count(0), anywhere(false) {}
        bool terrain(int x, int y, uint8 &flags) override;
        bool first(int x, int y, int &r) override;
        bool next(int &r) override;
        bool item(int r, uint16 &word, uint8 &movement, uint8 &flags) override;
    };
    static int cannon_random();                                   // 0x3B8F9(0x3C, 1): 1..60
    bool volcano_turn(unsigned generation); // 13392: request before the actor loop
    bool volcano_update(unsigned generation); // 1312A: selected record; eruption = 1A867 + 333BB (plan 109i-42 §130)
    bool explosion_source(unsigned generation,Obj *source,uint16 &x,uint16 &y,uint8 &z); // 333BB top owner, then 1AC65
    bool keg_record(unsigned generation,Obj *source,int &record,bool &held); // 331E9/21E8F current numeric reservation
    bool keg_object(unsigned generation,int record,Obj *&source,bool explode=false); // 13389 current binding; never scan
    bool explosion_off(unsigned generation,int r,uint16 &x,uint16 &y,uint8 &z); // plan 112i: 333BB on a record outside the main list
    Obj *keg_off = NULL; int keg_off_rec = -1; unsigned keg_off_gen = 0;           // its stand-in for Lua (Lua frees it)
    bool obj_cut(Obj *o) { return shadow && !m->dropped.empty() && record_cut(obj_record(o)); }   // plan 112o
    bool record_cut(int r) const { return shadow && r >= 0x100 && r < U6ObjList::N && !m->dropped.empty() && m->dropped[r]; }
    bool keg_redraw(unsigned generation); // 21FB5, redraw only
    bool explosion_finish(unsigned generation); // 3349F: redraw then dispatch
    bool explosion_chain(unsigned generation,uint16 x,uint16 y,uint8 z); // 33271, including bound map keg recursion
    // [U6 orig] 0x2F3C2 (plan 109i-42 §138): the tangle vine's trail 0x16E at the square it left, quality = the vine
    void vine_trail(Actor *vine,uint16 x,uint16 y,uint8 z,uint8 frame);
    // [U6 orig] 0x2C2E5's vine branch (plan 109i-42 §138): the trail's owner (its quality) dies in place; false: refused
    bool vine_damage(Obj *trail);
    // [U6 orig] 0x2B8E1 + 0x2B827 (plan 109i-42 §139): the record an attack by `attacker` picks on the square (leader
    // level); ok false: no shadow model or refused (stopped) - the caller keeps its compatibility lookup
    int combat_obj_at(uint16 x,uint16 y,Actor *attacker,bool &ok,bool cursor=false); // plan 109 §429: cursor = 0x15747's query
    // [U6 orig] 0x2D04C (plan 109i-42 §141): a body record's owner (hydra body, two-tile half, serpent segment) on the
    // model, else the record itself; ok false: no shadow model or refused (stopped)
    int combat_resolve(int r,bool &ok,bool bind=true);   // bind false: the model only (§255, the B6B3 mirror)
    bool record0_carries_vehicle() const { return shadow && vehicle_aboard_model(); } // plan 109i-42 §215 (the save's roster[count])
    // [U6 orig] plan 109i-42 §217: the selector alias's selected member (roster[2C54], the player actor) directly inside
    // record 0 (0x1B59D: its location word is the parent, the third byte kept); x / y / z its record's bytes as read
    bool selected_in_record0(Actor *a, int *x = NULL, int *y = NULL, int *z = NULL) const;
    // [U6 orig] plan 109i-42 §218: 0x2AB7A's candidate test 0x2AC84 - the actor's record is on the map (flags & 0x18 == 0);
    // without the shadow: not a party-flagged (status 0x80) actor other than 0 while the party is aboard
    bool actor_on_map(Actor *a) const;
    // [U6 orig] plan 109i-42 §219a: the X/Y an original reader of ds:6828 sees - a record inside another (the roster in
    // record 0 aboard / in the selector alias: 0x1B59D's parent word, X 0, Y & 0x3C0 of when it went in) gives the model's
    // bytes (true); a record on the map, or no shadow (compatibility), the native square (false)
    bool actor_record_xy(Actor *a, int &x, int &y) const;
    // [U6 orig] plan 109i-42 §219f: 0x19FFD(y, x, 0) - the first actor 1..255 with a nonzero type/frame word, not dead
    // (status 0x10), whose record X / Y / Z is (x, y, the current level); -1. Without the shadow: the native actors
    int actor_at_record(int x, int y) const;
    bool idle_for_query() const { return !cmd_on && txns.empty(); }   // plan 109i-42 §244: a read query would not stop
    // plan 109i-42 §246: Get 'G' / Use 'U' / Look 'L''s B6B3 changes on the model; ok false: the model cannot say
    int pick_transform(char cmd, int r, int b6af, int b6b1, bool aboard, bool dark, bool &ok);
    int spell_target(int x, int y, int z, int kind, bool &ok, int *dark = NULL, bool quiet = false);   // §246: quiet - no trace (the B6B3 mirror)   // §195: dark = b6df  // 109i-42 §184: the Enter key's record (0x15747 -> 0x2B8E1) for 0x223BC
    // [U6 orig] 0x2BB89 -> 0x2BB2F -> 0x37CBD (plan 109i-42 §142): a ranged attack's path on the model; the end square
    // (sx, sy), whether it is the request, and the end square's record's owner when it is not (-1: none); ok false:
    // no shadow model or refused (stopped) - the caller keeps nuvie's line check
    // §143b: n paths (the triple crossbow's bolts, at most 3); ex / ey get every path's end
    // §144: lx / ly = the committed ds:EBFE / EC00 (path 0's last square passed)
    // §145: raw = the end square's 0x2B8E1 record before 0x2D04C (ds:EC9E) when not reached, else -1
    int web_flight(Actor *caster,uint16 x,uint16 y,bool &reached);
    int wind_flight(Actor *caster,uint16 x,uint16 y,uint16 tile,uint16 *ex,uint16 *ey);   // plan 109 §513 F7: 0x38A7B
    int fade(uint16 mode,int rec);                         // plan 109 §513 F-fade-a: 0x37940
    std::string fade_square(uint16 row,uint16 col);
    // plan 109 §513 F8a: Hail Storm 0x38C40 (U6HailStorm.h driven by HailstormAnim)
    int hail_random(int a,int b);
    int hail_first(int tx,int ty);      // the first record at the landing square, -1 none, -2 stop
    int hail_next();
    bool hail_sound(uint16 v);
    bool hail_finish();
    int attack_flight(Actor *attacker,uint16 x,uint16 y,int range,int n,int weapon_rec,uint16 *ex,uint16 *ey,bool &reached,bool &ok,uint16 &lx,uint16 &ly,int &raw);
    // [U6 orig] plan 109i-42 §143b: ds:1A25 / ds:1A27, the player's Attack command - the readied weapons counted (0x2D7B5)
    // and the attempts made (0x2D865); 0x2BB89 reads them for some triple crossbow offsets. Kept across NPC attacks
    void player_attack_begin(Actor *a);
    void player_attack_weapons(Actor *a, std::vector<Obj *> &out);   // plan 109i-42 §154: 0x2D7B5's list ds:EC0E
    void player_attack_step();
    bool triple_squares(int ax,int ay,uint16 tx,uint16 ty,uint16 *xs,uint16 *ys);
    int hail_check(int r);
    void sync_qty(int t);                                       // plan 112c: the quantity words of the objects of type t
    int hazard_on(U6ObjList::Mem *s, int r, int *rec, int *tile); // plan 112c (the resurrection's trial copy)
    void res_land(int passes, int shown, int hit, int kind, int rec, int tile, int held); // plan 112d
    int spell_can_place(Actor *mover,int x,int y);              // plan 112b: 0x25D7F for the summoning spells - 1 / 0, -1 inactive / stopped
    bool spell_unmake(Actor *a);                                // plan 112b: 0x1AC65 of a creature no square was found for
    int area_first(int x,int y);
    int area_reveal(int r);
    uint16 atk_count, atk_index;
    bool explosion_footprint(unsigned generation,uint16 x,uint16 y,uint8 z,U6ExplosionFootprint::State &out,
                             const U6ExplosionFootprint::State *expected=NULL,const char *flight=NULL,uint16 tile=0);
    bool explosion_target(unsigned generation,int slot,int &actor,uint16 *word=NULL); // current numeric slot/word
    void note_query(bool compat_ok, bool model_ok, uint16 x, uint16 y, uint16 z, int mover);
    int queries, query_diffs;   // obj words (type | frame) of live actors and bound objects from nuvie, before nuvie's cleanup

    // transactions: structural changes inside one are expected (and mirrored by the code that opened it);
    // outside any, the shadow stops
    void txn_begin(U6ObjListTxn kind, Actor *a = NULL);
    void txn_end();
    // hooks from the engine's structural operations
    void hook_map_add(Obj *o);
    void hook_map_remove(Obj *o);
    void hook_inv_add(Actor *a, Obj *o, Obj *container);
    void hook_inv_remove(Actor *a, Obj *o);
    void hook_cont_add(Obj *container, Obj *o);
    void hook_cont_remove(Obj *container, Obj *o);
    void hook_destroy(Obj *o);
    void hook_unsupported(const char *what) { if(shadow) stop(std::string("not translated yet: ") + what); }
    // plan 107: an actor made from a vehicle object inside a translated boarding is expected
    void hook_init_from_obj() { if(!in_txn(U6OL_VEHICLE) && !in_txn(U6OL_HORSE)) hook_unsupported("actor made from an object (vehicle switch / skiff exit, morph, an untranslated horse path)"); }
    void hook_actor_free() { if(shadow && txns.empty()) stop("a temporary actor was freed outside a translated operation"); }
    // monster constructor (ActorManager::create_temp_actor = 0x363E9): begin after the record is taken, end after Lua
    unsigned long long construct_begin(Actor *a, bool from_egg);
    void construct_end(Actor *a, unsigned long long token);
    void construct_abort(const CallOwner &owner, unsigned long long token);
    bool selftest_construct_clean() const {
        return !con_actor && !con_token && con_items.empty() && con_map_added.empty()
            && !in_txn(U6OL_CONSTRUCT) && !in_txn(U6OL_EGG) && !in_txn(U6OL_HORN);
    }
    // actor relocation (U6Actor::move succeeded = 0x1B26F)
    void actor_moved(Actor *a, bool door_step = false, bool player_commit = false);
    // [U6 orig] plan 109b: door_step - a step nuvie's U6Actor::move gives the door helper (not forced, same level, one
    // square): 0x27D71(a, 1) on the old square before the relocation, 0x27D71(a, 0) after the facing (actor_face, or
    // the next bridge call). door_stepped(): the step's door work was taken by the bridge (else the engine's helper)
    bool door_stepped() const { return door_done; }
    // [U6 orig] plan 109 §454: a cut actor record's counted step (0x1B26F fails): 0x27D71(a, 1) on its square, 0x27D71(a, 0)
    // after the facing (door_pending) - false: stopped
    bool cut_step_doors(Actor *a);
    // egg hatching (U6EggHatch host) and moongates
    void mirror_create_on_map(Obj *o, int z, int y, int x, int q, int f, int w);
    void mirror_delete(int actor_id, Obj *o);
    void mirror_relocate_obj(Obj *o);
    void mirror_objw(int actor_id, Obj *o, int w);
    void mirror_clear_temporary(Obj *o);
    void mirror_clear_temporary_actor(Actor *a);       // plan 112q: a serpent's segment made of an actor's record
    // [U6 orig] plan 109 §513 2b EBB2 E4b-1: 0x21E8F's light change - the record's word (type | frame << 10) and A0AB bit 0x80
    void mirror_lit(Obj *o, bool lit);
    // [U6 orig] plan 109 §513 2b D1: record r's position bytes ds:6828 + 3r as 0x2E4B9 decodes them (X(r), Y(r)); false: no model
    bool record_xy(int r, int &x, int &y) const;
    // [U6 orig] plan 109 §513 2b D2b-2b-1: r on the model's object free chain (every link bounded) and the allocator's kind 0
    // (not the free-L record, not dropped, not reachable from the main list)
    bool record_free(int r) const;
    bool held_corpse(int r) const { return f4c_corpse.count(r) != 0; } // plan 109 §513 D2b-2b-2c: a held representation-C corpse (live, no nuvie Obj)
    void mirror_quality(int actor_id, Obj *o, int q);
    void mirror_alignment(int actor_id, int bits);
    void mirror_egg_hatched(Obj *egg);
    void mirror_egg_hatched(int r);                    // plan 112r: an egg that is an actor's record
    // [U6 orig] cmd_get 0x30F85 (plan 28 17): begin just before nuvie moves the object into the leader's inventory,
    // end right after it; the model replays 0x1B701 + 0x1AC65 / 0x1B59D, the payload changes and the theft marks
    void cmd_get_begin(Obj *o);
    void cmd_get_end(Obj *o, Actor *leader, U6ObjListGet kind, bool surface);
    // [U6 orig] cmd_drop 0x30B6A landing (plan 28 18): begin before nuvie changes anything, end after; result = the
    // object that now holds the dropped units (the new map copy, the part in the container, or s), first = 0x19C1A
    void cmd_drop_begin(Obj *s, Actor *owner, uint16 qty);
    void cmd_drop_end(U6ObjListDrop kind, Obj *s, Obj *result, Obj *first, int x, int y, int z);
    // [U6 orig] cmd_move 0x3151B (plan 28 19.8): begin before nuvie changes anything (before u6_take_units).
    // Map object: cmd_move_map_begin also returns the original's first record at the destination (0x19C1A) as an
    // Obj (NULL: none, or an actor); the caller judges 0x2F739 on it and reports both decisions on every branch.
    void cmd_move_map_begin(Obj *src, int x, int y, int z, Obj **first);
    void cmd_move_map_end(U6ObjListMove kind, Obj *src, Obj *dest, bool nuvie_insert, bool orig_insert, int x, int y, int z);
    // Inventory: target = the actor (actor kinds) or the selected container (container kinds); moved = nuvie moved
    // anything (false: the container would go into its own descendant)
    void cmd_move_inv_begin(Obj *src, Actor *owner);
    void cmd_move_inv_end(U6ObjListMove kind, Obj *src, Obj *part, Actor *target_actor, Obj *target_obj, uint16 qty, bool moved);
    // plan 109 §513 R2b-2c-5 PB-1a: Pickpocket's take 0x244F4-0x2451C (class 0: 0x1B59D(0x10, caster, r))
    void pickpocket_begin(Actor *caster, Actor *victim, Obj *obj);
    void pickpocket_end(Actor *caster, Actor *victim, Obj *obj);
    bool pickpocket_guard_ok(Obj *obj, Actor *victim);               // PB-2: 0x1E8B6's readied test, nuvie vs the record
    void pp_collect(int par, int t, std::vector<int> &out);           // PB-1b: type-t records under par, chain preorder
    void pickpocket_end_stack(Actor *caster, Actor *victim);         // PB-1b: gold / class 2
    std::vector<std::pair<int, Obj *> > pp_before;                    // PB-1b: the type-t records under caster / victim at begin
    // [U6 orig] Ready 0x1E69B (plan 28 24): 0x1B59D(0x18, holder, r) when nuvie readied the object
    void cmd_ready_begin(Obj *src, Actor *holder);
    void cmd_ready_end(Obj *src, bool readied);
    // [U6 orig] Unready 0x1E988 (plan 28 25): flags = (flags & 0xE7) | 0x10, no relink (0x1EA53)
    bool cmd_unready_check(Obj *src, Actor *holder);
    void cmd_unready_end(Obj *src);
    // [U6 orig] the torch branches (plan 31): Ready 0x1E7EC-0x1E82B (the stack's count byte - 1, 0x1AC65 at 0, then
    // 0x1A968(A, 1, 0x18, 0x5A)); Unready 0x1E8B6 (a lit torch: 0x1AC65) and 0x1EA1E-0x1EA51 (0x1AC65 + 0x1B701(1, 0x5A, O))
    void cmd_ready_torch_begin(Obj *src, Actor *holder);
    void cmd_ready_torch_end(Obj *src, Obj *t, bool readied);
    bool cmd_unready_torch_check(Obj *src, Actor *holder, Actor *dest = NULL); // dest: 0x1E988's uVar1 (plan 109 §513 3d-3)
    bool dat0656() const;                                                      // the model's ds:0656 (0x19EF7's readied filter)
    int unready_torch_takes(Actor *dest);
    // plan 109 §513 C2a-3a: 0x1AA00 constructs only while ds:E6E2 (the actor free count) != 0 and the free head >= 0
    bool actor_alloc_allowed() const { return !shadow || !m || (m->actor_free_n != 0 && m->actor_free >= 0); }
    void selftest_set_actor_free_n(int n) { if(m) m->actor_free_n = n; } // (test only)
    // plan 109 §513 C2a-3b: E6E4[-1] = v - ds:E6E2, the actor free count (0x1E644's miss, 0x1DA30's not-readiable class)
    void e6e2_write(int v) { if(shadow && m) { m->actor_free_n = v & 0xFFFF; m->e6e2_written = true; if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST E6E2 (actor free count) = %d by the slot cache\n", v & 0xFFFF); } }
    int selftest_actor_free_n() const { return m ? m->actor_free_n : -1; } // (test only)
    // plan 109 §513 C2a: 0x1DA30's walk - a root's children by 0x19D00 / 0x19D59 in chain order: (record, word) of the
    // readied ones (0x18); root = an actor number or a record; false without the shadow
    bool slot_fill_children(int root, std::vector<std::pair<int, int> > &out);                                      // 0x1EA2C-0x1EA33 on the model: 1 / 0, -1 without the shadow
    void cmd_unready_torch_end(Obj *src, bool lit);
    // [U6 orig] plan 99: what one attack spends (pathfinder/U6Combat.h). The model decides first (the weapon jump table
    // of 0x2BB89 / 0x1AC65 for the glass sword and the wands) and the same changes are made to nuvie's objects inside a
    // command transaction. false: no shadow, or the model cannot decide (then nothing has been changed and the caller
    // applies the rules to its own objects). ec9e = the raw target of the end square (an actor number, or -1).
    // plan 109i-42 §144: lx / ly = ds:EBFE / EC00 from the model flight (-1: the end square, as before)
    bool attack_spend(Actor *attacker, Obj *weapon, int ox, int oy, int ec9e, int rnd, int *sleep_target, bool *vanished, int lx = -1, int ly = -1);
    bool attack_destroy(Actor *attacker, Obj *weapon);
    int attack_has_ammo(Actor *attacker, uint16 type);   // 0x19FA2(-1, type, A) >= 0; -1: no shadow
    // [U6 orig] plan 100: 0x2B5A4 + 0x1AFFA for a dead actor (the death look, blood, the corpse with the actor's things,
    // the record to level 0xF or deleted); false: no shadow or not decided (nothing changed, the caller applies its rules)
    bool actor_dies(Actor *actor, bool dismounted = false);   // dismounted: 0x34C80 already made (plan 108b)
    bool actor_sleep_look(Actor *actor, bool dismounted, int captured_dead); // 2B5A4 only, no 1AFFA/HP/party policy
    // [U6 orig] plan 102a: the facing 0x263D4 (pathfinder/U6Facing.h) decided on the model. 0: not handled (nothing changed,
    // the caller keeps its old rule); 1: decided - the body objects are moved / re-framed here and *frame / *move_flags are
    // the actor's new values, which the caller sets before actor_face_check (also when the shadow stopped meanwhile)
    int actor_face(Actor *a, int dir8, bool stepped, int *frame, int *move_flags, int *shake, bool player_commit = false);   // shake: ds:033C
    void actor_face_check(Actor *a);
    // [U6 orig] plan 102c: one idle animation call 0x12023 (pathfinder/U6Idle.h) around (cx, cy) on the model; the
    // changed words / movement flags are put on nuvie's actors and their own body objects. false: no shadow (the caller
    // keeps nuvie's twitching); true also when the shadow stopped (nothing of this call applied)
    bool idle_step(int cx, int cy);
    // [U6 orig] plan 103c: the resurrection routine 0x1890C (U6Resurrect::resurrect_party) on a copy of the model with
    // nuvie's actor values; checked first, then the copy becomes the model and the changes are made on nuvie's objects
    // and actors (the castle teleport, the time skip and the party mode are left to the Lua caller). false: nothing
    // changed (no shadow, or a check stopped it: the caller keeps its old path); true also when the apply stopped
    bool res_first(int corpse);              // plan 112e E5
    bool resurrect_party(int corpse = -1, bool first_done = false, int part = 0);   // plan 112c: corpse >= 0: 0x22B02(corpse) alone (0x2075B, 0x22E40)
    bool resurrect_corpse(Obj *body);        // plan 112c: the Resurrect spell's 0x22E3B
    bool armageddon();                       // plan 112d: 0x25463's 0x1AC65 for the records 0..254 but 1 and 5
    int converse_resurrect(Actor *owner);    // plan 112c: the talk's RESURRECT 0x2071C (1 / 0 no shadow / -1 stopped)
    int converse_holder(Actor *member, int t, int q);   // plan 112c: 0x21B03 for OBJINPARTY (1 / 0 / -1 no shadow)
    int res_b6b3 = 0;                 // plan 109i-42 §247: the model resurrection's ds:B6B3 (its last corpse; 0 none)
    // the square search's can_move_to 0x25D7F on the model copy s (ds:2C5A's level); *fail when a record has no
    // engine counterpart or the square is not loaded
    int res_can_move(U6ObjList::Mem &s, int a, int x, int y, bool *fail, int leader = -1, bool swap = false);   // leader: its word's low byte (-1: objw[0x75], 0x1890C)
    // [U6 orig] plan 107c: the gathering's can_move_to 0x25D7F on a model: movement flags mf (the gathering's), ds:17B2 /
    // ds:17B4 as the walking functions left them, the leader roster[ds:2C54]; and its 0x1838C (no block may move)
    int gather_can_move(U6ObjList::Mem &s, int a, int x, int y, int f17b2, int f17b4, int leader, const uint8_t *mf, bool *fail,
                        bool *danger = NULL);
    const std::set<int> *gather_doors = NULL;            // plan 113k: records a door helper changed in this run: their words are the model's
    void door_sight(const std::vector<int> &recs);       // plan 129: 0x27D71's 0x18F86
    bool doors_project(const std::vector<int> &recs);    // their frames and squares onto nuvie's objects
    bool gather_update(U6ObjList::Mem &s, int z, int y, int x);
    int selftest_terrain_query(int z, int y, int x, bool trial); // U6_SELFTEST only: production 18C09 host
    bool selftest_terrain_trial(int z, int y, int x); // U6_SELFTEST only: production copy_update on a discarded Mem
    void copy_update(U6ObjList::Mem &s, int z, int y, int x);   // plan 109i-40b2 (see square_loaded_in)
    // [U6 orig] plan 109i-40d1: a block read cut short by the full pool (0x1C0A8) leaves the rest of the block out of the
    // original's memory: nuvie drops those objects - before its own window marks the block resident (window_truncation,
    // from ObjManager::u6_window_step) or when the model's read is bound (bind_events)
    void window_truncation(int z, int y, int x);
    void drop_suffix(int blk, size_t keep);
    int unbound_resident();                              // self-test: map objects of resident blocks without a record
    Obj *gather_obj(const U6ObjList::Mem &s, int r);
    // [U6 orig] plan 109i-40b: the live switching / skiff exit's 0x1838C (0x183EA) as nuvie's own update in the middle of
    // the model's sequence (the model has the 0x274B5 prefix, nuvie not yet): no payload sync, no binding verify
    bool seq_update(U6ObjList::Mem *x, uint8_t *mf, void (*td)(void *, int), void *tc, int k, int cx, int cy, int cz, bool reset, bool teleport = false);
    bool in_seq_update() const { return seq_upd; }
    // [U6 orig] plan 109i-40d2b: the status view the original's 0x1A968 / 0x1B701 look at for ds:033A - ds:3533 roster,
    // ds:04B3 (the viewed member) and ds:04C0 (0x92: the inventory shown); put back by view_state_end
    void view_state_begin(int slot, bool shown, int &b3, int &c0);
    void view_state_end(int b3, int c0) { m->dat04b3 = b3; m->dat04c0 = c0; }
    // [U6 orig] plan 109 §513 2b-1: the status view as the original's ds:3533 / 04B3 / 04C0 for every 033A writer of the
    // model (not only around the torch / fish), kept by ViewManager; ds:033A is taken only by 0x13A67's counterpart (a
    // trial copy of m inherits it and is discarded with it)
    void view_state_sync(int slot, int c0);
    bool peek_033a() { return shadow && m && m->dat033a; }   // plan 113s S3c-1
    int take_033a() { if(!shadow || !m) return 0; int v = m->dat033a; m->dat033a = 0; return v; }
    bool in_operation() const { return cmd_on || !txns.empty(); }
    bool pool_empty_only(const U6ObjList::Mem &t) const { return t.obj_free_n == 0 && !t.pred_fail && !t.ub_events && !t.uninit && !t.hang; }
    bool gather_damaging(U6ObjList::Mem &s, int r);      // 0x12F9B would hurt record r on its square
    // [U6 orig] plan 104: the list part of a save 0x14EDF / 0x1C88A on the model - the payload taken from nuvie's
    // objects, the window's blocks written out, the temporary blocks made the save's, the window read again - and the
    // save's images: 69 objblk files (0x40.. = dungeon levels 1-5) and the actor records (objlist 0x000-0x8FF). Tried
    // on a copy first; false: nothing changed (no shadow, or a case the original format cannot carry here - the caller
    // writes nuvie's own format). The caller then resets the engine's window and runs the update 0x1838C.
    bool save_prepare(std::vector<std::vector<uint8> > &images, std::vector<uint8> &actor_area);
    void save_images(std::vector<std::vector<uint8> > &images, std::vector<uint8> &actor_area);
    // [U6 orig] plan 105: the lever 0x33B09 (lever = true) / switch 0x33D02 decided on a copy of the model, then made on
    // the model and nuvie's objects (the used object's frame, the barriers made or deleted). -1: not handled (no shadow,
    // or a check stopped it - nothing changed), else U6Switch::NOTHING / NOISE / CANT_CLOSE for the message
    int use_switch(Obj *obj, bool lever);
    // [U6 orig] plan 105: the search 0x30031 for target at (x, y) by the selected actor, decided on a copy of the model
    // and made on the model and nuvie's objects. -1: not handled (no shadow, or a check stopped it - nothing changed);
    // 0: the original prints nothing; 1: searched - *door / *found (the objects put on the map, in order) for the text
    // plan 109i-11: the search 0x30031 child by child (A re-placed, 0x12F9B, 0x18F86 / 0x12C6C between children)
    int search_begin(Obj *target, int x, int y, bool *door); // -1 not handled, 0 nothing printed, 1 searched
    bool search_door();                                    // the secret door's frame, then 0x18F86 / 0x12C6C
    int search_step(Obj **got, bool *more);                // -1 stopped (typed), 0 no child left, 1 *got was found
    // plan 109i-13: the actor actor_moved relocated in the model on its main path (-1: none / an exception path)
    int moved_step_actor() const { return moved_step; }
    // plan 109i-15: [U6 orig] ds:06E6 = 0 around a schedule teleport's relocation (0x287AA..0x287C4): no movement flag 8
    // clearing and no 0x12F9B for that move (kept across reset: a live scope ends it, as effect_depth)
    void step_damage_begin() { ++step_damage_off; }
    void step_damage_end() { if(step_damage_off) --step_damage_off; }
    bool step_damage_suppressed() const { return step_damage_off != 0; }
    bool step_hazard(Actor *a, bool player_step = false);  // [U6 orig] 0x12F9B after that relocation (0x1B578)
    bool egg_place_swamp(int a, int z, int y, int x);      // [U6 orig] egg placement: 0x12CCD's swamp boots search (§114-j)
    int standing_hazard(Actor *a);                         // [U6 orig] 0x13305's 0x12F9B: -1 no shadow, 0 refused, 1 done
    bool horse_converse(Actor *rider, uint16 x, uint16 y, int f); // [U6 orig] the conversation's 0x34AC1(p = 0) (plan 109i-21)
    void horse_converse_end(Actor *rider);
    bool dismount_hazard(Actor *horse);                    // [U6 orig] 0x34C80's 0x1B26F of the new horse: MF8, 0x12F9B (plan 109i-19)
    // [U6 orig] plan 107: boarding 0x2722E (not aboard) and leaving 0x274B5(1) a vehicle (U6Vehicle.h), decided on a copy
    // of the model, then made on the model before nuvie changes its objects inside a VEHICLE transaction; the *_end
    // calls bind and compare. false: not handled (no shadow, or stopped). Switching vehicles and the skiff exit are
    // not translated (107b): vehicle_untranslated stops the shadow.
    bool vehicle_board(Obj *vehicle);
    // [U6 orig] plan 109i-42 §233: a ship part nuvie finds no centre for (0x2D04C kept the part) - 0x2722E's own search
    // (12-39) of the first 0x19C its direction points at; -1: none (0x2722E does nothing), -2: stopped
    int vehicle_part_centre(Obj *part);
    // plan 109i-42 §75: record 0's square after a boarding's model run (0x273CB: the centre, which a death in the
    // gathering can have moved off the vehicle)
    bool vehicle_record0(int &x, int &y, int &z) const { if(!shadow || !m) return false; x = m->X(0); y = m->Y(0); z = m->Z(0); return true; }
    void vehicle_board_end();
    bool vehicle_board_ghost();                            // plan 109 §474: 0x2722E(0) on the ghost record 0 (the model)
    void vehicle_board_ghost_end() { if(shadow) vehicle_aboard_check(); }
    int use_actor_target;                                  // plan 109 §474: the actor a Use of an actor is about (-1: none)
    int latched_ec9e = -1;                                 // plan 109 §513 W6-1b-6a-2d-2: a latched Attack's B6B3 off the hit square (0x2D13D:71 EC9E; -1: none)
    // [U6 orig] plan 109i-42 §223: a ship's hull records are found by geometry each time record 0 moves (0x1B26F ->
    // 0x1A62D); nuvie's body list follows the model's pick (record 0 re-placed on its own square on a copy)
    bool vehicle_ship_parts(const char *what = "vehicle");
    Obj *vehicle_reused() const { return veh_reused; }
    // plan 109 §512: the boarding read the vehicle's record after 0x13B62's window wrote it out - record 0 is word 0
    bool vehicle_freed() const { return veh_freed; }
    int vehicle_freed_hp() const { return veh_freed_hp; }
    bool vehicle_left_stow(Actor *v0);                     // plan 109 S4b(c): Y (the old vehicle's number reused) into record 0  // plan 109i-42 §225: record 0 takes its word (0x2722E: objw[0] = objw[r])
    std::vector<int> ship_picks_here();
    bool ship_break();                                     // plan 130: 0x2C2E5's 0x19C branch (the party's ship is beaten)
    bool ship_adopt(Actor *ship, const std::vector<int> &picks, bool place, const char *what);
    // [U6 orig] plan 107c-2: switching vehicles (0x34919 + 0x2722E aboard) and leaving a ship into its skiff
    // (0x274B5(0)) - the whole sequence on the model, then nuvie's direct handling inside the transaction; *_end binds
    // nuvie's new vehicle object (made) to the record 0x274B5 made and compares
    bool vehicle_switch(Obj *target, bool prelude, Obj **boarded = NULL); // return the original centre, not a native re-selection
    bool teleport_wrapper0(int x, int y, int z);   // [U6 orig] plan 109i-42-1: 0x18668 in mode 0
    bool sel_lent = false;                               // plan 113m M2: Player's actor is slot 0 for a hit in the formation
    void sel_unlend();
    bool run_view(const U6ObjList::Mem &x, uint8 *mf, uint16 cx, uint16 cy, bool full);   // plan 113m M3
    // [U6 orig] plan 109i-42 §124: 0x2787E's 0x26F03(0, roster[2C54]) on the model (a death inside: §68's roster compaction
    // and cursor); -1 not used (nuvie's native formation runs), 0 stopped, 1 done
    int step_formation(Actor *anchor, bool teleport = false);
    int step_formation_past(Actor *anchor, bool teleport);        // plan 113o: ... of more than 16
    bool board_raw(int n);                // plan 113o O2
    bool veh_past = false; std::set<int> veh_dead; std::vector<uint8> veh_wt; std::vector<int> veh_doors;
    bool vehicle_past_sync(); bool vehicle_past_project(); void vehicle_rec0_stats();
    void land_read(int x, int y, int z); void vehicle_folded(Obj *o);
    // plan 113o: a large body's parts in a run of more than 16 - where the model has their records; body_out: as they stood before it
    struct BodyHome { int a; unsigned epoch, lifetime; Obj *o; uint16 x, y; uint8 z, frame; };
    std::vector<BodyHome> body_out;
    bool body_project(const std::vector<Actor *> &as, bool check_only = false);
    void body_restore();
    // plan 109i-42-2b-1: mode 2 = 0x186DE; si / q (mode 2): the direction 0x186F2..0x18711 chose and the used record's
    // quality (0x187D1..0x1881A) - the conversion again from a centre a death in the walk moved (plan 109i-42 §75)
    bool teleport_wrapper(int mode, int x, int y, int z, int lx, int ly, bool refresh, int si = 0, int q = 0);
    int step_scan(int x, int y, int z, int skip, int *rec);   // plan 109i-42-2b-2: 0x275BD's choice on the centre square
    int record_quality(int r) const { return (r >= 0 && r < U6ObjList::N && m) ? (m->qty[r] >> 8) & 0xFF : 0; }
    std::vector<int> square_records(int x, int y); // plan 124: Look
    // Actor numbers are OBJLIST slots. Native loads omit their quantity words.
    uint8 actor_record_quality(uint8 slot) const { return active() ? record_quality(slot) : 0; }
    int record_x(int r) const { return m ? m->X(r) : 0; }
    int record_y(int r) const { return m ? m->Y(r) : 0; }
    bool tele_started;                             // plan 109i-42-2a: the last teleport_wrapper0 got past its checks
    bool tele_parking;                             // plan 109i-42-2a: the party waits on level 0xF (effects accept it)
    // [U6 orig] plan 109i-42-2b-3: the moon state ds:2CC6..2CC9 (saved at objlist 0x1C6D..0x1C70) and its hour cache
    // ds:0369 (process state, 0xFF at start), the blue gate's choice; gate_travel = 0x1887A
    uint8 moon[4];
    uint8 moon_hour;
    void panel_drawn(bool party_list);             // plan 113n: 0x13A67 drew the panel (false: another one, not followed)
    void panel_take(); void panel_frame();         // plan 113q: the picture of another panel (13A67 drew it / a frame ended)
    void panel_sky(int level);                     // 0x39255
    void panel_hit(int a);                         // 0x2C2E5's end: the hit points of actor a
    std::string win_bytes();
    std::string panel_state(bool pixels);          // (test only)
    bool moon_update(int day, int hour);           // true: the hour differed from the cache (0x13873's branch)
    bool gate_travel(int i);
    bool moon_load_pending;                        // the load's 0x13305(0) is still to come (no time stop)
    void load_turn();                              // plan 114a-4
    // [U6 orig] plan 109i-43-1: the rest 0x3A1DD - its campfire 0x3A475 (*campfire: nuvie's object, also when it stopped
    // after making it), one gathering pass 0x3A48B..0x3A4E6 (1 someone stepped, 0 nobody, -1 stopped) and a frame
    // 0x1CB82 + 0x12C6C
    bool rest_begin(Obj **campfire, uint16 x, uint16 y, uint8 z);
    int rest_gather_round(int &cx, int &cy, int &cz);  // cx / cy / cz: the centre after the pass (plan 109i-42 §75 / §117)
    bool rest_frame();
    // [U6 orig] plan 109i-43-2: the meal 0x3A56C..0x3A620 - 28BA = 0, a tick (033E = 1, 0x12C6C), the tune position the
    // loop tests, and 0x39D14(k) (1 a member had food, 0 nobody, -1 stopped)
    void rest_meal_begin() { render_state.position = 0; }
    bool rest_tick(bool palette = true);
    int rest_tune_position() const { return render_state.position; }
    int rest_eat(int k);
    int rest_table(int t, int i);                        // plan 113o O3: 0x3A1DD's tables ds:2CEA (0: dx) / 2CF2 (1: dy) / 2CFA (2: direction) + i, signed
    // plan 109i-43-4 / 109i-42 §117: 0x3A781..0x3A792 - the campfire's record number's word &= 0x3FF (the record 0x1A80C
    // made, whatever it holds by now: a resurrection's cleanup may have freed or reused it)
    bool rest_campfire_out();
    int rest_fire_rec = -1;
    // plan 109i-43: the rest 0x3A1DD runs its own 0x1CB82 / 0x12C6C - while it owns the game the input loop's idle
    // dispatch (0x15541) does not run
    bool rest_owner;
    bool xray_owner = false;                // plan 113c: the X-ray 0x241CC makes its own 0x12C6C calls as well
    bool view_owner = false;                // plan 123: the telescope 0x35127 too, from its direction to its end
    bool view_pass(uint16 x, uint16 y, uint8 z, uint16 special, int exch);
    // plan 123: the Wizard Eye's record (0x24A61: 0x1A80C(1, 0, 0x34), 0x1B26F after each move, 0x1AC65)
    int eye_rec = -1;
    uint16 eye_x = 0, eye_y = 0; uint8 eye_z = 0;   // where it was put last
    Obj *eye_obj = NULL;                    // (only compared with rec_obj[eye_rec])
    bool eye_live() const;
    void eye_make(uint16 x, uint16 y, uint8 z);
    void eye_move(uint16 x, uint16 y);
    void eye_unmake();
    Obj *spell_thing(int type, int frame, uint16 x, uint16 y, uint8 z, int &rec); // a spell's own thing: 0x1A80C(1, frame, type, x / y / z, 0)
    void left_thing(Obj *o, int type, uint16 x, uint16 y, uint8 z);               // the list stopped: it out of nuvie's map
    int wing_rec[2] = { -1, -1 };           // plan 125: Wing Strike's two squares
    Obj *wing_obj[2] = { NULL, NULL };      // (only compared with rec_obj)
    uint16 wing_x[2] = { 0, 0 }, wing_y = 0; uint8 wing_z = 0; int wing_dir = 0; unsigned wing_gen = 0;
    int wing(int step, int tx, int ty);
    void rest_end() { rest_owner = false; rest_fire_rec = -1; }
    bool vehicle_exit_skiff(Obj **selected = NULL); // 109g: return the original list's selected skiff to the caller
    void vehicle_sequence_end(Obj *made);
    bool vehicle_leave();
    bool vehicle_leave_end(Obj *obj, int x, int y);
    void vehicle_untranslated(const char *what) { if(shadow) stop(std::string("vehicle: not translated yet: ") + what); }
    // [U6 orig] plan 108: mounting 0x34B93 / 0x34AC1 and dismounting 0x34C80 (U6Horse.h), decided on a copy, made on the
    // model before nuvie changes its objects in a HORSE transaction; *_end binds and compares. horse_dismount gives
    // the horse's square (has_room false: "No room!", no horse); false: not handled (no shadow, or stopped).
    bool horse_mount(Actor *rider, Actor *horse);
    void horse_mount_end(Actor *rider);
    bool horse_dismount_ready(Actor *rider, Obj **rear, uint8 *level);
    bool horse_dismount(Actor *rider, Obj *rear, int word, uint16 *hx, uint16 *hy, bool *has_room, bool *rear_missing);
    bool horse_dismount_end(Actor *rider, Actor *horse);
    // [U6 orig] plan 109 §450: 0x34C80 on a representation-A record (a contained object of the mounted type 0x1AF)
    bool hd_no_slot = false;                             // plan 112n: the last dismount had no free actor record
    bool dismount_no_slot() const { return hd_no_slot; }
    // plan 112r S3: a monster made of an object record (the actor free chain's head >= 0x100)
    bool hd_omon = false;
    bool dismount_omon() const { return hd_omon; }
    bool omon_dismount(Actor *rider, bool *room);
    int omon_last = -1;                                  // the record the last ActorManager::create_temp_actor / omon_slime made, -1 none
    std::set<int> omon_dirty;
    bool omon_busy = false;
    // plan 112s: the table pointers and the reference environment's memory
    enum { TP_WT, TP_CM, TP_SI, TP_CT, TP_LV, TP_BT, TP_F1, TP_F3, TP_VW, TP_N };
    static const int tp_at[TP_N];
    struct FarPtr { uint16 off, seg; };
    std::vector<FarPtr> tp;
    std::vector<sint16> ref_low; std::map<long, uint8> ref_over;
    // plan 112t: the program's code bytes written over: address -> the byte the program has there, the functions it runs in (U6RefCode)
    typedef unsigned long long CodeGuards;                // U6RefCode::Guards (plan 113s S3c-3a: 64 bits)
    struct CodeByte { uint8 was; CodeGuards guards; };
    std::map<long, CodeByte> code_alt; CodeGuards code_active = 0; bool dos_alt = false;
    // plan 113l: the visible screen (A000:0, MCGA) where an altered table pointer leads: the last 1297E(1)'s map window, the text window
    struct ScrByte { uint8 v; unsigned lines; int ch; };
    std::map<long, ScrByte> scr_over;                     // written bytes that nothing has drawn over yet
    void view_clock();
    // plan 116a (read-only): the cell lists of the window as 0x1297E walks them. Is the model's view the one of the map's centre now?
    bool view_current() const;
    int view_listed(uint16 x, uint16 y, uint16 tile, int &col, int &row) const;   // 1: listed at the square x, y (its cell), 0: not, -1: not current
    bool view_light_now(uint8 *out);                                             // plan 117: the same as a 0x18F86 at this moment would make it
    bool view_lights(uint8 *out) const;                                           // plan 117: the 121 cells' light in that view (0: unseen or dark)
    bool view_find(uint16 tile, int &col, int &row) const;                       // the first cell that lists it (rows first)
    std::vector<uint8> scr_ds, scr_buf, scr_known; std::vector<std::pair<int,int> > scr_rain;
    unsigned scr_gen = ~0u, scr_counter = 0; int scr_cursor = 0, scr_cx = 0, scr_cy = 0; bool scr_rain_ok = true;
    void view_words(U6ObjList::Mem &trial);
    void view_payload(U6ObjList::Mem &trial, uint8 *mf); void view_inputs(U6ObjList::Mem &trial, uint8 *v, uint16 cx, uint16 cy);
    // plan 113n: the right panel as it was drawn last
    U6PartyPanel::State panel; std::vector<uint8> panel_buf; unsigned panel_gen = ~0u;
    void scr_uncover(int x, int y, int w, int h);         // these pixels are drawn: what was written there is gone
    int panel_shown(int x, int y); bool panel_look(bool list); const void *panel_view = NULL; bool panel_dirty = true, panel_drawing = false;   // plan 113q
    std::vector<short> panel_img; unsigned panel_img_gen = ~0u;
    int panel_pixel(int x, int y); bool panel_covered(int x, int y); void panel_strip(int level);
    void scr_capture(); void scr_snapshot(); bool scr_make(); int scr_peek(long lin); bool scr_poke(long lin, int v);
    bool code_write(long lin, int v);
    bool code_run(CodeGuards h, long skip = -1);           // one of these functions is entered; false: stopped (skip: this byte's instruction is passed over)
    // plan 113s S3c-1: altered bytes that end the original, and those of the code that always runs, waiting for their next use
    struct CodeFate { long lin; uint8 v; enum When { GUARD, GLYPH, RAW, WAIT, HOUR, IDLE, EXCHANGE, RUNE, CHUNK, PORT, NEVER, CLOCK, TEXT, AVERAGE, ABOARD, DELAY, RANDOM } when; const char *site, *what; };
    static const CodeFate *code_fate(long lin, int v);
    static int code_range(long lin);                     // S3c-4b: when the function around a byte runs next (a CodeFate::When), -1
    static void selftest_shot(const char *name);         // plan 126 3-B (test only, U6_SHOTS): the view's 160 x 160 pixels as they are on the screen
   static int code_rand();                              // NUVIE_RAND for a draw of 0x3B8F9
    bool code_waits(int when);                           // a byte waits for that
    bool code_hit(long from, long to, int when = CodeFate::TEXT);   // stopped at such a byte in there
    bool music_word = false;                             // drv_animate is writing 4933C / 4933D
    void code_text(int c);                               // 0x17A13 prints this character
    void code_section(const char *at);                         // ... the letters behind a '/' or a '\\'
    bool code_gt_letter() { return shadow && code_late.count(0x0FCA2); }   // 0x17A62: '>' is not in the table
    bool code_lt_kept() { return shadow && code_late.count(0x0FCF7) && code_fate(0x0FCF7, ref_peek(0x0FCF7)); }   // 0x17AB7
    std::map<long, CodeByte> code_late;                  // (guards: the CodeFate::When)
    void code_end(const CodeFate *f);
    void code_use(int when);
    void code_stop(long lin);
    bool code_altered(long lin, int v);                  // S3c-6: the same behind a guard
    static bool text_letter(int v); bool text_const(int a);
    std::string ds_text(int a, const char *text); std::string spell_text(uint8 n, const char *name);
    std::string syllable_text(int k, const char *word); bool syllables_altered(bool names);   // S3c-6: a text of the data segment as it is now
    bool code_changed(long lin, int v);                  // plan 113s S3c-2: this byte is this value now
    bool save_cut(uint8 *raw, int size);                 // plan 114a-3: 0x1515D altered: the save's file is short, then the original ends
    void save_dies();
    bool code_dies(long lin, int v); void code_wait(); void code_delay(bool on, int unit); void code_sound(int id);   // S3c-4
    void code_rune() { ds_put(0x3428, ds_get(0x3428) | 8); }   // 0x17ABA with BX = the table's place
    void music_code(); void music_check(); bool code_ints_off = false;
    // plan 113s S3c-2c: the driver's 0x42 / 0x2D draw this tile word; true: the game ended or the model stopped there
    bool code_raw(int word);
    void code_picture(int n = 1);                        // 0x1297E(n) draws the window (0: without the border)
    void code_chunk();                                   // 0x18B56 has run since the last call (a stop only between the model's steps)
    bool code_looked = false;
    int drv_bytes(int t, uint8 *pic, bool now = true);   // tile t's 256 pixels by its place and kind (the kind; now: as the animation points it)
    bool shore_mask(int i, int at); void shore_masks_take(); std::map<int, int> shore_next;   // the driver's 2C80 + 2 * i
    int code_party_limit(int n);                         // what 0x2A8DA (0x2AA87) compares ds:2C54 with: the count, or ds:8E08
    int bb_corner() { return code_changed(0x0AD99, 0x01) ? 1 : 0xA0; }
    int bb_drawn_corner = 0xA0, scr_corner = 0xA0;       // ... in the frames kept
    bool selftest_code_poke(long lin, int v) { ref_init(); return code_write(lin, v); }   // plan 113s S3 (test only)
    bool selftest_ref_poke(long lin, int v) { ref_init(); return ref_poke(lin, v); }      // plan 113s S3c-2c (test only)
    CodeGuards selftest_code_active() { return code_active; }
    // plan 113s S3: ... and left at the end of the block: nothing behind its guard is left to run (H_FACE .. H_STEP: whole functions)
    struct CodeScope
    {
        U6ObjListBridge *b; CodeGuards was, h; bool ok;
        CodeScope(U6ObjListBridge *p, CodeGuards g, long skip = -1) : b(p), was(p->code_active & g), h(g) { ok = p->code_run(g, skip); }
        ~CodeScope() { b->code_active = (b->code_active & ~h) | was; }
    };
    void code_command(CodeGuards h);                      // ... by the player's next command
    bool code_turn(int op);                              // 0: 0x2AB7A begins, 1: 0x29BDA, 2: 0x2AB7A has returned
    bool code_case(int wt);                              // 0x29BDA's case of this worktype (0x2DF2E: 8)
    void code_loaded() { if(shadow) code_active = 0; }   // the load and its suffix are over: nothing is left to run
    bool files_moved();                                  // the buffer all file reads go through is elsewhere, or DOS's own data changed
    bool ds_poke(int a, int v);
    bool roster_pull(int u, int n);                       // plan 113l
    bool roster_append(int slot, int a, const char *name);   // plan 113l L5: 0x1EF66's writes
    bool resurrect_past();                               // plan 113l L5: 0x1890C with more than 16 in the party
    bool res_quiet = false;                              // ... ds:06E6 = 0 since its first 0x22B02
    bool death_reselect(Actor *actor);                    // plan 113l
    uint8 ds3416[25] = { 0 };                             // plan 113l: ds:3416..342E, the mouse driver's block (no mouse: zeros)
    std::vector<uint8> ref_win, ref_win_known, ref_load_home; bool ref_win_on = false;
    std::vector<uint8> tile_mem, tfx[3], tfx_known[3]; std::vector<bool> bt_unknown; bool tile_alt = false; int tile_top = 0;
    void ref_init();
    long ref_lin(int p, int i) const;
    bool wt_moved() const;                                // plan 113l: ds:3544 no longer points to the worktype table
    static uint8_t *run_cell(long lin, U6ObjList::Mem &x, uint8_t *mf, uint8_t *bo, uint8_t *mpts, uint8_t *dex);   // plan 113m
    bool idle_tick();                                     // plan 113m: 0x12023's counter and tiles
    void shore_tick();
    bool idle_wrapped = false;                            // ds:0338 went round: driver 0x3F has run (U6BackBuffer::tile_memory)
    unsigned anim_counter() const { return idle_counter + (idle_wrapped ? 0x10000u : 0u); }
    std::set<int> shore_pics;                             // the shore tiles nuvie draws from the driver's bytes since a write to them
    static bool f4e_exe(std::vector<uint8_t> &im, std::vector<uint32_t> &rl);
    int tile_seen_idle = -1, tile_seen_upd = -1;
    // plan 113p: the last window change's reads and writes are still in the back buffer (no frame drawn since)
    bool win_left = false; int win_left_idle = -1; unsigned win_left_gen = 0;
    bool win_current() const { return win_left && win_left_gen == model_generation && win_left_idle == (int)idle_counter; }
    void win_sky(); void win_put(int i, uint8 v); bool link_put(int q, int hi, int v);
    bool win_written = false;            // plan 113s S3c-7: a byte written since the last block read, no frame drawn after it
    bool win_kept() const { return (tile_dyn || win_written) && win_current(); }
    std::vector<uint8> bb_drawn_sky;                     // where 0x39255 drew over the captured frame (no water cell is drawn there again)
    void ref_low_load();
    int ref_peek(long lin);
    std::vector<uint8> drv, ref_mapt; unsigned ref_mapt_at = 0; bool drv_seen = false;   // plan 112s: the display driver's memory, the map tiles'
    bool drv_load();
    bool tileindex_own(int t) const;
    int drv_peek(int off);
    int drv_poke(int off, int v);
    void drv_picture(int t);
    bool drv_animate(uint16 to, uint16 from);
    bool ref_poke(long lin, int v);
    int ptr_hold = 0;                        // plan 115b: 1 the pointers' bytes are being written, 2 a tile table's among them
    bool ptr_put(int p, int k, int v);
    void ptrs_live();
    void tile_tables_make();
    void tile_flags_make();
    void ref_win_load();
    bool tile_dyn = false;
    void tile_flags_refresh();
    void tile_restore();
    void ref_load_begin();
    void ref_load_end();
    int tab_get(int t, int i);
    // plan 114a: the five tables as 0x14EDF writes them - after the save's own re-read, through their pointers (the trial's model)
    uint8 save_tab[5][0x100]; bool save_tab_ok = false, save_tab_on = false, save_tab_m1 = false; std::string save_tab_why;
    void save_tabs(const U6ObjList::Mem &x);
    int save_ds(const U6ObjList::Mem &x, int a);
    // plan 114a-3: 14A6A in the same run - what it reads goes through the pointers in the file's order, before 1D03D makes the list
    void ref_load_model();                               // ... the bytes that fall on the records' own tables
    static bool ref_load_over(int step, long lin);       // a later read of 14A6A writes there again
    bool load_keys = false, load_leader = false;         // the next key wait ends the original; the selected character's position was written over
    void load_keys_end();
    bool save_tab_kept = false;                          // SaveGame::save has them: a later trial of the same save does not make them again
    struct SaveTabsKept { U6ObjListBridge *b; SaveTabsKept(U6ObjListBridge *q) : b(q) { clear(); } ~SaveTabsKept() { clear(); } void keep() { b->save_tab_kept = b->save_tab_ok; }
                          void clear() { b->save_tab_kept = b->save_tab_ok = false; b->save_tab_why.clear(); } };
    struct SaveTabs { U6ObjListBridge *b; bool was; SaveTabs(U6ObjListBridge *q) : b(q), was(q->save_tab_on) { q->save_tab_on = q->save_tab_ok; } ~SaveTabs() { b->save_tab_on = was; } };
    enum { RAN_NAME = 1, RAN_TALK = 2, RAN_GRID = 4, RAN_STEP = 8 };
    struct QuietNames { int ran; bool was; QuietNames() : ran(ds_ran), was(names_quiet) { names_quiet = true; } ~QuietNames() { ds_ran = ran; names_quiet = was; } };   // a debug line's name
    static bool names_quiet;
    static short ds_name[0x19];                          // ds:D7DC..D7F4: the description 0x1D0DB copied last, over the older ones; -1: not known
    static void name_read(int tile, const char *raw);
    static int ds_ran;                                   // what has run since the start: a character's name read (0x1D15C, 0x1ED50), a talk, 0x1DF45's grid, 0x2787E
    bool map_asked = false;                              // ds:17B0: a 0x18146 since the last drawn frame
    void tab_put(int t, int i, int v);
    std::string mode_text(uint8 index); int ds_image(int a);
    const U6ObjList::Mem *ds_run = NULL; void view_tables(const U6ObjList::Mem &x);
    int rec_qword(const U6ObjList::Mem &x, int q);
    int obj_qword(const U6ObjList::Mem &x, int q);
    int ds_var(int a); bool view_node_used(int n) const;  // plan 113s S2: a variable nuvie has, -1: another
    uint8 *view_live = NULL; bool tile_sight() const;     // plan 113s S3c-8: the image being computed; the tile table lies over ds:94B5
    bool link_cut = false;                                // plan 113s S3c-8: the main list runs through unused records (link_put)
    int ds_const(int a);                                  // plan 113s: a byte that nothing writes after the start, -1: another
    uint8 tile_flag(int k, uint16 t) const { return tile_alt ? tfx[k][t] : 0; }   // (a tile past the 2048)
    const uint8 *tf1p() const { return tile_alt ? &tfx[0][0] : &tf[0]; }
    const uint8 *tf2p() const { return tile_alt ? &tfx[1][0] : &tf[0x800]; }
    const uint8 *tf3p() const { return tile_alt ? &tfx[2][0] : &tf[0x1400]; }
    TileFlags tfs() const { TileFlags t = { tf1p(), tf2p(), tf3p() }; return t; }
    bool ds_put(int a, int v);
    int ds_get(int a);
    void heap_put(int a, int v);
    int heap_get(int a);
    bool omon_vine(int r, int d, int wt);
    void omon_lift(Obj *o, int q);
    bool off_maps(int r) const { return m->Z(r) > 5 || (m->Z(r) != 0 && (m->X(r) > 0xFF || m->Y(r) > 0xFF)); }
    bool omon_sync();
    int omon_record(int t, int x, int y, int z);
    int omon_make(int t, bool mutant, int x, int y, int z);
    void omon_body(int z, int y, int x, int w);
    int omon_thing(int par, int t, int f, int q, int fl);
    int omon_can(int r, int x, int y);
    bool omon_move(int r, int x, int y);
    bool omon_unmake(int r);
    bool omon_own(int r, int bits, int wt);
    bool omon_slime(Actor *b, int x, int y);
    int omon_animate(int n, int r, int bits);
    bool selftest_actor_head(int r) { if(!shadow || r < 0 || r >= U6ObjList::N) return false; for(int i = 1; i < 0x100; i++) if(i != r && (m->objw[i] || i < 0xE0) && m->actor_on_free(i) && !m->reachable(i)) m->unlinked[i] = true; /* (their record is on no chain then) */ m->actor_free = r; if(m->actor_free_n == 0) m->actor_free_n = 1; return true; }
    std::string selftest_omon_tables();
    void omon_word(int r, int w);
    static const int REF_3546 = 0x54A9;                  // [U6 orig] plan 112n: objw[-1] = the segment of the worktype table's far pointer ds:3544 (the dosbox-x reference environment, F4e)
    bool no_slot() const { return shadow && m->actor_free_n == 0; }
    int no_slot_can_move(int x, int y);                  // 0x25D7F for record -1: 1 / 0, -1 stopped
    bool f4c_a_dismount(Actor *rider, uint16 *hx, uint16 *hy, bool *has_room, bool *rear_missing);
    // [U6 orig] plan 109: a lockpick breaking in 0x3241E - its count byte 1: 0x1AC65 (its records go to its parent),
    // else the count byte - 1 (0 wraps to 255, the quality byte kept); made on the model and nuvie. -1: not handled
    // (no shadow, or stopped - nothing changed), 0: count lowered, 1: deleted
    int lockpick_break(Obj *k) { return consume(k, CONSUME_LOCKPICK); }
    // [U6 orig] plan 110a: a Use that uses a thing up - the count byte - 1 or 0x1AC65 (the records inside a held thing go
    // to its parent with its state; a thing on the map holding records is not translated). LOCKPICK: - 1 unless the
    // count byte is 1 (0 wraps to 255; 0x3241E); FOOD: - 1 when 0x1B687(type) and the count byte > 1 (0x355D3); GEM:
    // - 1 when the count byte > 1 (0x3282F); DEL: always deleted (drinks 0x344FF, potions 0x330A4). -1: not handled
    // (no shadow, or stopped - nothing changed), 0: count lowered, 1: deleted
    enum { CONSUME_LOCKPICK, CONSUME_FOOD, CONSUME_GEM, CONSUME_DEL };
    int consume(Obj *o, int rule);
    int slime_strip(Actor *a);
    int slime_first(int x, int y, int z, int *rec, bool first);   // plan 109 §510: 0x233B4's 0x19C1A at a square - 1 (rec, -1 none), -1 stopped   // plan 109 §509: 0x233B4's 0x19D00 / 0x1AC65 loop over a temporary slime's records - 1, -1
    // [U6 orig] plan 110b: the torch Use 0x32661 (U6Torch.h): the model first, nuvie's handling inside the transaction,
    // then torch_use_end(the lit torch object, or NULL) binds the split-off record and compares
    int torch_use(Obj *o, int viewed_slot, bool shown, bool arm, bool arm2);
    void torch_use_end(Obj *lit_obj);
    // [U6 orig] plan 110c-1: well / cow / churn / beehive (U6Make.h); make_use_end(the made objects in creation order)
    int make_use(int kind, Actor *a, bool heavy, Obj **found);
    void make_use_end(Obj *const *made, int n);
    // [U6 orig] plan 110d-1: 0x32AB5's two relocations, before / after nuvie moves the stone and writes its spot
    bool moonstone_bury_begin(Obj *o, Actor *a);
    void moonstone_bury_end(Obj *o, Actor *a);
    int rune_use(Obj *o, int spoken);                    // plan 110d-2: U6Rune result, -1 for engine fallback
    int vortex_use(Obj *cube, Obj **codex, bool apply);   // plan 110d-3: prepare, capture screen, then apply
    int balloon_plans(); // 110d-4: missing-material mask, 0 made, -1 inactive / refused
    int balloon_inflate(Obj *folded); // 110d-5: 0 No room (created), 1 Done, -1 inactive / refused
    int orb_gate(Obj *orb, int x, int y); // 110d-6: 0 Failed, 1 made; -1 inactive / refused before mutation
    int spell_field(int type, int x, int y, int z, Obj **made); // 109i-42 §174: 0x2386F's field - 0 Not possible, 1 made, -1 inactive / refused
    int spell_web(int cx, int cy, int z, int *count);            // 109i-42 §176: 0x246AC's nine webs - 1 done (count made), -1 inactive / refused
    int spell_reappear(int word, int x, int y, int z, Obj **made); // 109i-42 §177: 0x234B2 - 1 made, 0 refused (No effect), -1 inactive
    int spell_vanish(Obj *o);                                    // 109i-42 §177: 0x225D6's 0x1AC65 with its spill - 1 deleted, -1 inactive / stopped
    bool flight_ready(); // plan 128
    bool flight_effects(const char *what);               // §513 F1: a drawn 37CBD flight's in-flight effects (U6DirtyRect::flight)
    bool spell_effects(int mode, const char *what);      // 109i-42 §179: 0x18F86 (mode 0), + 0x12C6C (1), 2A48 = 1 first (2)
    bool spell_quake(uint16 magnitude, uint16 count);    // plan 125: Tremor's 0x3914D
    bool bell(); // [U6 orig] plan 120: 0x32A1D without its sound: the bell tile's sixteen frames, 0x12C6C
    // 109i-42 §186: 0x213E1's 0x19D00 / 0x19D59 walk of a book - the direct children's quality bytes and "is a 0x3A" in
    // chain order (the model's; nuvie's list matches it since plan 109 §513 R2b-2c-5 S1a); false: inactive, or the book / a child unbound
    bool book_children(Obj *book, std::vector<std::pair<uint8, bool> > &kids);
    int staff_first_child(Obj *staff, int *quality);            // 109i-42 §180: 0x32BC7's 0x19D00 - 1 (quality), 0 none, -1 inactive / stopped
    int staff_charge_use(Obj *staff, int rec, int spell);        // 109i-42 §180: 0x32BC7's 0x1B8B8 after the spell - 1 deleted, 0 none, -1
    int spell_trap(Obj *lockable);                               // 109i-42 §181: 0x2319A - 1 trapped (or the pool was empty), 0 already, -1
    int spell_untrap(Obj *lockable);                             // 109i-42 §181: 0x23148 - 1 deleted, 0 no trap, -1 inactive / stopped
    int spell_enchant(Obj *staff, int spell);                    // 109i-42 §182: 0x24810's 0x1B701 - 1 made, -1 inactive / stopped
    int contained_add(Obj *par, int r, int qword, int type, const char *what); // §181/§182: 0x1B701 into a container record
    int spell_map_delete(Obj *o, const char *what);              // §177/§183: 0x1AC65 of a bound map object - 1 deleted, -1 inactive / stopped
    int spell_animate(Obj *o, Actor *a, Actor *leader);          // 109i-42 §183: 0x22780 after 0x363E9 - 1 deleted, -1 inactive / stopped
    int spell_delete_obj(Obj *o, const char *what);               // plan 109 §513 E4b-2a: 0x1AC65 of a spell's object - 1 deleted, -1 inactive / stopped
    int spell_dispel_field(int x, int y, int z);                 // 109i-42 §178: 0x229AD - 1 deleted, 0 no field, -1 inactive / stopped
    int spell_replicate(int word, int x, int y, int z, Obj **made); // 109i-42 §178: one 0x227F4 try - 1 made, 0 refused (deleted), -1 inactive
    int spell_place(int word, bool take, int x, int y, int z, Obj **made, const char *what);
    int crank_find(Obj *crank, Obj **bridge); // 110d-7: first quality match; 0 absent, 1 found, -1 refused
    int drawbridge_toggle(Obj *bridge); // original result0..4, -1 refused before object-list mutation
    bool horn_prepare(int cx, int cy, int z); // 110d-8: explicit command centre, then support checks / outer operation
    bool horn_can_move(Obj *probe, int x, int y, int rec = -1);
    void horn_end();
    void made_gone(int r);                             // plan 112r
    void mirror_create_in(Obj *o, Obj *parent, int q, int flags, int word, int prec = -1); // 0x1A968, no intermediate map object
    bool object_can_move(U6ObjList::Mem &s, int r, int x, int y, int leader,
                          const uint8 *status, const uint8 *move_flags, bool *fail);
    int fish_catch(Actor *a, int slot = 0, bool shown = false);   // plan 110c-2: then make_use_end(&fish, 1); -2: the pool is empty (109i-40d2b)
    int shovel_dig(int x, int y, int z, int tile, int r1, int r2);   // plan 110c-3: U6Make::dig, then dig_end
    bool dig_no_record() const;                                       // plan 109i-40d2d: the hole's creation found the pool empty
    int make_count() const { return make_n; }
    void alias_a0aa_or(uint8_t v) { if(shadow && m) m->astat[0xFF] |= v; }   // plan 109i-40d2e: ds:A0AA through record -1                         // plan 109i-40d2f: the records the model's Make made
    void dig_end(Obj *o);
    int meat_add(Actor *a, Obj **into, int slot = 0, bool shown = false, int count = 1);   // plan 110c-4: 0x1B701(count, 0x81, A) (Create Food: 1..10, 109i-42 §175), then meat_add_end; -2: pool empty
    void meat_add_end(Obj *into, Obj *made);
    // [U6 orig] plan 106: the trap of a chest / door. trap_find is 0x19FA2(r, 0x151, 0x16) (a direct child); trap_delete
    // is 0x1AC65(0x21B03(r, 0x151, 0x16)) after the effect (the first descendant, made on the model and nuvie).
    // -1: not handled (no shadow, or stopped - nothing changed); trap_find 0 / 1 (*trap); trap_delete 0 none, 1 deleted
    int trap_find(Obj *lockable, Obj **trap);
    int trap_delete(Obj *lockable);
    // [U6 orig] 0x2C2E5: ordinary object damage; no command transaction is held across hit/trap effects.
    bool object_damage_prepare(Obj *obj, int amount, Actor *viewer);
    bool object_flash_ok(Obj *obj, int record);
    bool object_damage_alive(Obj *obj, int record);
    bool object_damage_delete(Obj *obj, bool *deleted);
    int torch_burn(Obj *o, int turns);
    bool worn_delete(Obj *o, int r, const char *what);   // plan 112u
    bool f4c_a_child_vanish(Obj *o);                     // plan 109 §443: 0x194C:17A5 of a representation-A record's child   // [U6 orig] 0x13427..0x1346C (plan 109i-33): 1 lit, 0 burned out (deleted), -1 no shadow, -2 stopped
    // plan 109 §445: the slime split of a representation-A record (0x2C2E5:103-122)
    bool f4c_a_slime_pos(Actor *a, int &x, int &y, int &head, int &head_level);
    int f4c_a_slime_can(Actor *a, int x, int y);
    bool f4c_a_slime_copy(Actor *n, Actor *r, int head_level);
    void slime_frames();
    void object_damage_end();
    int passthrough_use(Obj *obj); // [U6 orig] 0x35482: message offset, -1 inactive, -2 failed active (no fallback)
    // [U6 orig] plan 106: Use's "Not now!" (0x35A25-0x35A99) for a door 0x129-0x12C / the secret door 0x14E, from the
    // model's first record of its square. -1: not handled; 0: go on; 1: "Not now!"
    int use_blocked(Obj *obj);
    void stop(const std::string &why);
    const std::string &stop_reason() const { return reason; }

    // BlockSource: the captured records of a block (first load from the file)
    bool read_block(int blk, std::vector<U6ObjList::Rec8> &out);

    U6ObjList::Mem &model() { return *m; }
    int record_word(int r) const { return (m && r >= 0 && r < U6ObjList::N) ? m->objw[r] : 0; } // plan 109 §513 C2b-1: 3548[r]
    Obj *record_obj(int r) { return (r >= 0x100 && r < U6ObjList::N) ? rec_obj[r] : NULL; }
    int obj_record(Obj *o) { std::map<Obj *, int>::iterator it = obj_rec.find(o); return it == obj_rec.end() ? cut_rec(o) : it->second; }
    // plan 112k R7: a stand-in for a readied record outside the main list, picked on the doll by its number: made of the record's
    // bytes, in no list and not bound (rec_obj NULL); one per number, filled again at every pick
    int cut_rec(Obj *o) const { std::map<Obj *, int>::const_iterator it = cut_recs.find(o); return it != cut_recs.end() && record_cut(it->second) && !rec_obj[it->second] && m->objw[it->second] ? it->second : -1; }   // (a deleted one: none)
    bool selftest_cut_none();
    void cut_ring_walk(Obj *o, const char *where, const char *site); // plan 112l O1: 0x1D957 / 0x2F82E over the picked record's contents
    std::string selftest_cut_sweep();                 // plan 112l (test only)
    int selftest_stand_ins() const { return (int)cut_objs.size(); }
    Obj *cut_obj(int r);              // the stand-in; NULL: a named stop
    Obj *command_obj(int r);          // record_obj, or the stand-in of a cut readied record
    bool cut_delete(Obj *o);          // 0x1AC65(r)
    bool cut_into(Obj *o, int state, Actor *a, Obj *cont, bool ok_mark); // 0x1B59D(state, a / cont, r): back in the main list
    bool cut_put_in(Obj *o, Obj *cut); // 0x1B59D(8, the cut record, o's record): o leaves the main list
    void cut_mark_ok(Obj *o) { const int r = cut_rec(o); cut_ring_walk(o, "drop", "0x2F82E"); if(r >= 0) m->mark_ok(r); }   // 0x2F82E(r) (plan 112l O1: it follows the contents - round a ring for ever)
    // plan 109i-42 §115: the model's pending events bound now (a nested teleport's written-out / deleted records), and
    // whether nuvie destroyed a bound object (its binding stays until the model's own delete)
    void bind_pending() { bind_events(); }
    bool bound_destroyed(Obj *o) const { return destroyed_bound.count(o) != 0; }
    bool inventory_weight_readied(Obj *obj); // 1D998/1DA30 use original flags, including records without native slots
    bool grid_hidden(Obj *obj);       // plan 109i-42 §198: 0x1DF45 does not list a record in state 0x18 under a container

private:
    U6ExplosionFootprint::State explosion_state;
    U6FlightPicture::Left flight_left; // plan 128
    U6ObjListBridge();
    bool sleep_prepare(const U6ObjList::Mem &trial, const U6Death::State &s, int actor,
                       std::set<int> &push, std::set<Obj *> &detach, bool dead_ok = false);
    void bind_events();
    // [U6 orig] plan 109i-42 §257 (S7e step A): records that their parent's 0x19D00 -> 0x19D59 walk (the inventory /
    // container views 0x1DF45 / 0x1DA30 and most consumers) does not reach - the merge 0x1C098 leaves a container's run
    // behind another actor on a square with two or more actors (§221, §256)
    void fn_view_scan(const char *where);
    std::vector<int> fn_hidden;          // sorted records hidden from their parent's walk
    // plan 109i-42 §260 (S7e step C): parents whose nuvie-shaped subtree (the F/N walk, depth first) is not the original's
    // descendant run after them (0x1B9ED / 0x21B03 / 0x1B8B8 / 0x1D957: nxt while contained and below p) - there nuvie's
    // recursive count / find / subtract would reach other records than the original's
    std::vector<int> fn_irregular;
    bool fn_is_irregular(int p) const { return std::binary_search(fn_irregular.begin(), fn_irregular.end(), p); }
public:
    // [U6 orig] plan 109i-42 §261 (S7e step C2): for an irregular parent p (an actor number or a container record), the
    // original's descendant run as nuvie objects in chain order - from first_child(p) (0x1B9ED / 0x1B8B8) or from nxt[p]
    // (0x21B03); false: p is regular, nuvie's own lists are the original's
    bool fn_desc_run(int p, bool from_first, std::vector<Obj *> &run);
    bool fn_scope_irregular(Actor *a, U6LList *scope);   // §261: the actor's inventory or an irregular parent's list
    int fn_scope_record(Actor *a, U6LList *scope);       // §262: that scope's record (-1 none)
    // [U6 orig] plan 109i-42 §263 (S7e step C4): 0x2137E(0, t, a) - from nxt[a] while contained (no parent test), the low
    // quantity byte of every record of type t with quality byte 0, a 16-bit sum (nuvie's objects' words where bound)
    bool q_reagent(int a, int t, int &out);
    // §263: Look 0x302F7:128-136 - the book record's packed first word equal to a roster entry selects that member while
    // the list is built; -1: the selection stays
    int book_reader(Obj *book);
    // [U6 orig] plan 109i-42 §262 (S7e step C3): 0x1B8B8(qword, t, par) on a copy of the model - the records it deletes (in
    // its order) and the one it leaves with a new quantity (-1 none, then its qty word); false: anything else changed (a
    // spill, an undefined read) - the caller stops
    bool fn_subtract_trial(int qword, int t, int par, std::vector<int> &deleted, int &partial, int &partial_qty);
private:
    bool fn_orphans = false;             // fn_hidden is not empty: verify() re-scans
public:
    // [U6 orig] plan 109i-42 §258 (S7e step B): nuvie's objects follow the walk - a hidden record's object waits in a
    // private holder (never on the map, in a view or bound to a record of its own) and goes back when the walk reaches it
    // again; run at the end of an original-format load and once a frame (outside commands / transactions)
    void fn_project(const char *where);
    bool fn_is_parked(Obj *o) const;
    // plan 109i-42 §259 (S7e step D): hidden records exist - the original's save writer 0x1BA62 then searches its 64KB
    // window for a parent not written yet (§256, the diag3 image hangs); nuvie's own format would leave the parked
    // objects out. Until stage 2 a save is refused before any file is written.
    bool alias_record0_project(Actor *a0);
    void alias_record0_visibility(Actor *a0);            // plan 109 S15b-2d-3: record 0 drawn as any actor               // plan 109 S15b-2d-2: the alias with T = 0 controls record 0
    const std::vector<std::vector<uint8> > &save_s3_images() const { return s3_images; }   // plan 109 S7e S3
    bool free_link_live() const { return shadow && m && m->free_link >= 0; }   // plan 109 free L: the save is not translated yet
    bool fn_save_blocked() const { return shadow && (fn_orphans || !fn_parked.empty()) && !(getenv("U6_SELFTEST") && getenv("U6_S7E_TRIAL")); } // §268: the trial test lets the refused save run on (§276: a window dump goes through the probe)
    void fn_release(bool restore);
    void fn_park_reader_children(const char *where);   // plan 109 S7e 3d / 3e       // §258: reset (false: deleted, nuvie reloads its world) / stop (true: back home)
private:
    bool fn_park(Obj *o, int r, std::vector<Actor *> &touched);
    bool fn_unpark(Obj *o, int r, std::vector<Actor *> &touched);
    Obj *fn_holder = NULL;
    bool fn_releasing = false;
    std::vector<std::pair<Obj *, int> > fn_parked;   // object, its record
    bool cleanup_bind = false;                       // plan 113s S3c-5: bind_events of a window / cache refresh
    void ambient_config();
    void dump(const char *tag);

    U6ObjList::Mem *m;
    int screen_exchange;
    U6Render::State render_state; // process state: reset/load/stop do not reinitialise the renderer globals
    U6Ambient::State sound_state;
    bool sound_config_loaded=false;
    uint32 sound_wait_mark=0;
    std::vector<uint16> sound_events;
    unsigned sound_samples=0;
    bool sound_complete=false;
    int ambient_failure=0; // self-test output failures only, never affect logical RNG/state
    uint16 effects_enabled=1; // ds:0340; load/selection/combat-end writers, not blanket reset
    uint8 effects_quake=0; // ds:033C, last nonzero facing request; consumed before recursive quake
    unsigned effects_phase_depth=0; // private dispatcher phase authority, not permission for GUI reentry
    bool effects_frame_owned=false, effects_frame_failed=false; // retain refusal ownership through native fallback sites
    int effects_test_phase=0, effects_test_action=0;
    uint16 effects_test_pending=0, effects_test_gate=0;
    uint8 effects_test_quake=0;
    int inactive_pending; // active model is authoritative; retained when the model stops or is reset
    uint16 idle_counter, idle_enable; // ds:0338/033E survive model replacement
    bool capture_on, shadow;
    unsigned long long actor_lifetimes[0x100] = {};
    int cur_blk;
    std::string reason;
    std::vector<uint8> terrain_map, terrain_chunks; // read-only sources; each Mem owns its cursor
    std::vector<uint8> tf, bt_raw;
    // plan 109i-42 §268 (S7e 2c): the original's map back buffer from the last view pass, for the save writer's window
    U6BackBuffer::Tiles bb_tiles; bool bb_loaded = false;
    std::vector<uint8> bb_sched; bool bb_sched_loaded = false;   // §278: the `schedule` file
    std::vector<uint8> b4d50 = std::vector<uint8>(0x2800, 0), b4d50_known = std::vector<uint8>(0x2800, 1);
    bool snd_driver_bad = false;             // plan 114c: ds:ECB6 / ECB7 changed by a cast
    int song28c0 = 0;
    bool b4d50_beyond = false;               // §273: a script wrote past the buffer (the window after it is not trusted)
    static const bool b4d50_wired = true;    // §272 / §274: every 091A / 09A8 caller wired (the exit / endgame stops: the game quits)
public:
    void bb_fill(U6ObjList::Mem &x);                     // the window's [0, 0x7900) from the last frame (known where ported)
    U6BackBuffer::Tiles *bb_anim = NULL;               // plan 109 §424: the tiles of bb_anim_counter (water / shore)
    unsigned bb_anim_counter = 0; bool bb_anim_ok = false;
    const U6BackBuffer::Tiles *bb_animated();
    std::vector<uint8> bb_drawn_ds;                    // plan 109 §417: the view tables of the captured frame
    bool bb_drawn_cursor = false, bb_now_cursor = false;
    bool bb_render_ds(const uint8 *ds, std::vector<uint8> &buf, std::vector<uint8> &known, int water_counter = -1);   // §268: test entry
    bool bb_schedule(std::vector<uint8> &out);            // §278: the window's [0x7900, 0x84B8)
    bool bb_tile_memory(unsigned counter, std::vector<uint8> &mem) { return bb_load() && U6BackBuffer::tile_memory(bb_tiles, counter, mem); } // §270: test entry
    // [U6 orig] plan 109i-42 §272 (S7e 2b-3a): the shared buffer ds:4D50 (0x2800, zeroed once at start by 1190E) as the
    // original fills it - 091A(n) (3773A) loads song n there, Talk loads the script, Look a book - and ds:28C0 (the song
    // loaded). Process lifetime (not reset with the model). Until every original caller of 091A / 09A8 is wired (§272
    // list) the mirror is not put in the save writer's window (b4d50_wired).
    void song_request(int n);            // 091A(n)
    // plan 114c: Cast's 0x21827 takes 1 from ds:EBBE[B6B3]; true: the picture driver's pointer - the next draw ends the program
    bool ebbe_dec(int rec);
    void driver_dies(bool sound);
    bool rec0_to_map(int x, int y, int z);               // 0x1B26F(record 0)
    bool drop_stays(Obj *o, bool contain, int x, int y, int z); // plan 124: Drop of the amulet 0x4C - true: it stays where it is
    void rec_refused(Obj *o, int x, int y, int z);       // 0x1B26F of a thing it does not move: 033A alone
    void rec_frame(int r, int f);                        // objw[r] = its type | f << 10, whatever r is (-1: ds:3546)
    static void u6_hang(const char *where, const char *site = "0x1BB34");     // §276: never returns (the window's close ends the process)
    int save_probe_run();                // §276: 0 decided / 1 unknown / 2 hang
    bool save_probe = false, save_probe_hang = false, save_probe_undecided = false;
    bool save_probe_fail = false, save_probe_cycle = false;   // plan 109 S7e 3c
    // plan 109 §410 (user decision 2026-11-22: the reference environment): a trial that took "record -1" and finished -
    // its block images, its actor area (records 0..0xFF after the re-read) and the word that overwrote the segment of
    // the worktype table's far pointer ds:3544
    bool f4e_ready = false;
    int f4e_w = -1;
    std::vector<std::vector<uint8> > f4e_images;
    std::vector<uint8> f4e_area;
    // plan 109 §427: the data segment's object-list tables as the model holds them (ds offset -> byte, with a known mask)
    std::vector<uint8> f4e_ds, f4e_ds_known;
    static void f4e_ds_image(const U6ObjList::Mem &x, std::vector<uint8> &img, std::vector<uint8> &known);
    // plan 109 §428: the data-segment bytes 0x14EDF copies straight into OBJLIST (known = 2 until filled from this save's
    // OBJLIST); f4e_wt_late = the last f4e_worktype_bytes used such bytes
    bool f4e_wt_late = false;
    void f4e_ds_from_objlist(const unsigned char *raw, size_t n);
    // plan 109 §433: the heap blocks 0x14EDF writes through its far pointers (reference environment 0x54A98..0x55398),
    // filled from this save's OBJLIST (the worktype block from nuvie's bytes before the F4e overlay)
    std::vector<uint8> f4e_heap; bool f4e_heap_ok = false;
    // plan 109 §436: the trial's window (the heap segment 4C5E:0000 of the reference environment) after its re-read
    std::vector<uint8> f4e_win, f4e_win_known;
    static void f4e_win_image(const U6ObjList::Mem &x, std::vector<uint8> &img, std::vector<uint8> &known);
    void f4e_heap_from_objlist(const unsigned char *raw, size_t n, const unsigned char *worktype);
    bool f4e_worktype_bytes(uint8 *out, std::string &why);   // the 0x100 bytes 0x14EDF writes through that pointer
    bool f4e_worktype_raw(uint8 *out, std::string &why);
    void f4e_taken();                                        // plan 112s
    bool save_probe_f4e = false;                               // plan 109 §406: the free chain's end beyond what the trial follows
    bool save_probe_plain = false;                             // plan 112g: the trial's re-read ended and took object records only
    bool save_files_fixed() const;                             // plan 112h: the files are the original's (after a trial of 0)
    bool save_probe_undef = false;                             // plan 109 §403: the trial read / wrote unmodelled memory
    int aboard_passed = 0;                                     // plan 109 §403: cut roster records the aboard loop passed over (trial)
    bool save_probe_oob = false;                               // plan 109 §390: the trial's reader met an outside parent
    const char *save_probe_site = "0x1BB34";          // plan 109 F4-2: where the trial's re-read stops (probe 4)
    // plan 109 F4a-1b: the L create behind its place cut records out of the main list (Mem::dropped); each frame the
    // original's rectangle walk (19E9E / 19DCD from the cache heads) skips the cut map records it does not reach
    bool f4a_active = false;
    std::set<Obj *> f4a_hide;
    void f4a_frame(int x0, int y0, int x1, int y1, int z);
    bool f4a_hidden(Obj *o) const { return f4a_active && f4a_hide.count(o) != 0; }
    std::set<int> f4a_hide_actors;                    // plan 109 F4a-1e: cut map actors the frame's walk does not reach
    bool f4a_hidden_actor(int n) const { return f4a_active && f4a_hide_actors.count(n) != 0; }
    std::set<int> f4a_skip_actor_seen;
    void f4a_skipped_actor(int n) { if(f4a_skip_actor_seen.insert(n).second && getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST free L: drawActors skipped actor %d\n", n); }
    void f4a_skipped(Obj *o) { if(f4a_skip_seen.insert(o).second && getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST free L: drawObj skipped record %d\n", obj_record(o)); }
    std::set<Obj *> f4a_skip_seen;
    std::set<int> f4a_front_kids;                     // plan 112h: things of an overwritten L, outside the cycle its creation closed
    std::set<Obj *> f4a_parked;                       // plan 109 F4a-1c: parked at the cache rebuild
    Obj *f4a_holder = NULL;
    void f4a_park(const std::vector<char> *reached = NULL);
    bool f4a_ring = false;                            // plan 112h D: the cut state began with a read through the ring
    void f4a_release_cut();
    bool f4a_drop_objects(const std::vector<int> &recs); // plan 112i
    int selftest_cut(int r);                          // plan 112i (test only)
    void body_leave(Obj *o);                           // plan 112j
    void body_sync_loaded();                           // plan 112k: after a load, the bodies whose parts are all bound
    bool body_twin(int a, int b); bool twin_part(int a, Obj *o); // plan 112l O4
    void body_sync(Actor *a, bool loaded = false);                          // plan 112k: its list := the parts 0x1A62D / 0x1A17E find
    bool ghost_hull_loaded();
    bool arma_cleanup(bool refresh, int z, int y, int x);   // plan 112k: 0x1AE6A after Armageddon as the copy does it
    // plan 112k: arma_cleanup deletes as after the copy's window move, which the model makes only later - objects of the
    // blocks it reads (still in blk_objs) and of the blocks it writes out (still bound)
    std::set<Obj *> arma_in, arma_gone; bool arma_on = false;
    std::set<int> rec_noobj;                           // plan 112k: object records read from blk_noobj's entries
    void serpent_trim(Actor *a);                       // plan 112j: its list := the segments 0x1A17E finds
    void serpents_trim();
    bool cut_unready(int r, int torch, Actor *dest);   // plan 112j: 0x1E988 by number (torch 1 lit, 2 unlit)
    bool noobj_actor(int blk, int k, int r);           // plan 112r
    int test_noobj_actor = 0;                          // plan 112r (test only)
    bool test_noobj = false;                           // plan 112n (test only): the next read entry over a record that holds things comes without an object
    void hold_kid(Obj *kid);                           // plan 112n: a thing whose container's object goes, by its own record
    bool in_bind(int r, Obj *o, Obj *src, int front0, int back0);   // plan 112n: bind() for a record 0x1A968 took over
    struct InTake { U6ObjList::Mem *m; explicit InTake(U6ObjList::Mem *mm) : m(mm) { m->in_l_ok = m->del_cut_ok = true; m->del_cut_miss.clear(); m->f4d_taken = -1; } ~InTake() { m->in_l_ok = m->del_cut_ok = false; } };
    struct InL { U6ObjList::Mem *m; explicit InL(U6ObjList::Mem *mm) : m(mm) { m->in_l_ok = true; m->f4d_taken = -1; } ~InL() { m->in_l_ok = false; } };   // plan 112o
    bool in_made(const char *what, int r, Obj *o, Obj *src, int front0, int back0);
    void thing_gone(Obj *old, Obj *o, bool keep);      // plan 112p
    struct Reading { std::vector<Obj *> *objs; std::vector<std::pair<Obj *, int> > *moved; Obj *o; int r; };
    Reading *reading = NULL;                             // plan 113p: bind_events' block read, at its entry o into record r
    Obj *thing_of(int r) { return r >= 0x100 && r < U6ObjList::N ? rec_obj[r] : r >= 0 && f4c_contained.count(r) ? f4c_contained[r] : NULL; }
    // plan 112q: a thing that is an actor's record (representation A) in the commands: its number too
    int thing_rec(Obj *o)
    {
        const int r = obj_record(o);
        if(r >= 0 || !o) return r;
        for(std::map<int, Obj *>::const_iterator i = f4c_contained.begin(); i != f4c_contained.end(); ++i) if(i->second == o) return i->first;
        return -1;
    }
    void thing_unbind(Obj *o) { const int r = thing_rec(o); if(r >= 0 && r < 0x100) { f4c_contained.erase(r); f4c_a_state.erase(r); } else unbind_obj(o); }
    std::set<int> a_dead;                              // plan 112q: actor records whose thing nuvie deleted in the running operation
    std::set<int> f4c_gone;                            // plan 112q: roster members whose record 0x1AC65 freed (word 0, on the actor free chain)
    bool a_settle(int r);
    bool actor_rec_gone(int r);
    bool own_ring(int r) const;
    bool a_cleaned(int r);
    bool free_actor_rec(int r);
    bool can_move_ring = false;
    void a_cleanup(int r, int z, int y, int x);
    bool a_spill(int r, Obj *o);
    bool free_spill(const U6ObjList::Event &f, Obj *o);                    // plan 113i
    bool head_used(int r);                             // plan 112r
    bool head_release(int r);
    bool head_spliced(int r, int bk0);
    int hd_slot = -1, hd_bk0 = 0;                      // plan 112r: the dismount's horse is made of this record, which was in use
    int dismount_slot() const { return hd_slot; }
    int actor_head() const { return shadow && m && m->free_link >= 0 && m->actor_free_n != 0 && m->actor_free >= 0 && m->actor_free < 0x100 ? m->actor_free : -1; }
    bool actor_head_taken(int r);
    int own_rec = -1;                                  // the stack a command splits when the new part took the stack's own record
    void walks_trim(int p);
    void f4a_returned();
    bool record_taken(int r, Obj *o, bool front, Obj *src);
    std::string f4c_items_off(Actor *a);
    bool f4c_take_in(Obj *o, int r);
    void map_made(int r, Obj *o, Obj *src = NULL);
    bool taken_refused();                              // plan 112p
    void ring_walk(int root);
    void ring_top(Obj *o);
    bool death_stays(int a) const { return a >= 0 && death_stay == a; }
    int ring_rec = -1, death_stay = -1;                // a record made inside a bag of its own; the last cut actor whose death left it where it was
    struct KegOff { int top; bool kept; std::set<int> main; std::vector<int> sub; std::vector<char> now; const char *hang; };
    const char *keg_off_plan(int r, KegOff &p);        // plan 112j: what 1AC65 does for a keg outside the main list; NULL: translated
    void selftest_keep(int r) { if(shadow && m && r >= 0 && r < U6ObjList::N) m->flags[r] &= ~0x20; }   // plan 112j (test only)
    std::string selftest_keg_sweep();
    bool selftest_free_head(int r, int next = -2) { if(!shadow || m->free_link < 0 || r < 0 || r >= U6ObjList::N) return false; if(next >= 0) m->nxt[r] = next; m->obj_free = r; return true; }   // plan 112p
    int selftest_slime_in(int a, int p);
    bool selftest_actor_tail(int r) { if(!shadow || m->free_link < 0 || r < 1 || r >= 0x100 || m->reachable(r)) return false; m->nxt[r] = -1; return true; }   // plan 112r (test only)
    bool selftest_free_link(int n, int q)   // plan 112r (test only): the free chain's n-th record is followed by record q
    {
        if(!shadow || m->free_link < 0 || q < 0 || q >= U6ObjList::N) return false;
        if(n == 0) { m->obj_free = q; return true; }
        int f = m->obj_free; for(int k = 1; k < n && f >= 0; k++) f = m->nxt[f];
        if(f < 0) return false;
        m->nxt[f] = q; return true;
    }
    void selftest_shared(int x, int y, int z, int from, int step);   // plan 112r (test only)
    int selftest_actor_in(int a, int p);                 // plan 112o (test only)
    int record_flags(int r) const { return (m && r >= 0 && r < U6ObjList::N) ? m->flags[r] : 0; }
    int record_qty(int r) const { return (m && r >= 0 && r < U6ObjList::N) ? m->qty[r] : 0; }
    bool f4a_window_prepare(int z, int y, int x);   // plan 109 F4a-1d
    int f4c_actor = -1;                               // plan 109 F4c-2a: the party member whose record became a map object (the last)
    std::set<int> f4c_actors;                         // plan 109 F4c-1: every party member whose record became a map object
    bool f4c_old_elsewhere(Obj *old, int blk);
    bool converse_leave_drop(Actor *a);                        // plan 109 §368: 0x1F048's drop loop, before Party::remove_actor
    // plan 109 §370: the conversation's NEW (0x20574 -> 0x1B701) / DELETE (0x2056C -> 0x1B8B8) on actor a's things:
    // 1 translated (nuvie's own op skipped), 0 no shadow, -1 stopped (nuvie's own op follows in compatibility)
    int converse_items(Actor *a, bool add, int word, int qual, int quant, const char *name = NULL); // (name: for the stops' text)
    // plan 109 §513 PB-4b-5c-3b-2b-2r: Cast's 0x217AF -> 0x1B8B8(1, t, caster): one unit of reagent t - 1 done, 0 no shadow
    // (nuvie's own removal then), -1 stopped (nothing more is spent: the Cast is refused)
    int cast_reagent(Actor *caster, int t);
    int converse_give(Actor *from, Actor *to, int word, int qual);   // plan 109 §371: GIVE 0x20632 (1 / 0 / -1 as above)
    int recut_seen = 0;                                        // plan 109 F4c-1: Mem::recut already parked
    std::vector<std::pair<Obj *, int> > f4c_kids_out;   // (F4c-1: the consumed entry's children, now actor r's)
    bool f4c_is(int n) const { return f4c_actors.count(n) != 0 || f4c_contained.count(n) != 0 || f4c_gone.count(n) != 0; }
    // plan 109 F4c-1 (representation A): a member whose record a block read made a contained object - the block's object
    // stays in its container (unbound), nuvie's actor stays hidden with the party aboard
    std::map<int, Obj *> f4c_contained;
    int f4c_a_freed;                                     // plan 109 §447: the A member whose record the dead look freed (0x1AC65), -1
    bool f4c_a_release(Actor *a);                        // plan 109 §447: its nuvie actor to the free chain's head (after the roster removal)
    std::set<int> f4c_slime;                             // plan 109 §445: slimes split off a representation-A record (flags 0x08 in a map run)
    std::set<int> f4c_unlinked0;                         // plan 109 §448: dead split slimes left linked with word 0 (no predecessor)
    bool ghost0;                                         // plan 109 §458: record 0 left on the map as a vehicle the party has left (107d)
    bool freed_defer;                                    // plan 109 §467: freed member records are taken by a later update (the castle's read)
    bool arrest_aboard;
    bool ghost_hull_out;                                 // plan 109 §470: a ghost ship's hull written out in this update
    bool ghost_hull_pending;                             // plan 109 §471: a ghost ship's hull block stays written out
    bool ghost_hull_obj(Obj *o) const;                   // plan 109 §471: o is in the ghost ship's body list                                  // plan 109 §469: the teleport's 2C54 is the aboard slot (0x185BE's 0x13AE6(0) still runs)
    std::set<std::pair<int, int> > blk_noobj;            // plan 109 §462: written-out entries with no nuvie object (block, ordinal)
    // plan 109 §459: member r's record is in record 0's inventory (the party aboard: flags 0x10, parent 0)
    bool aboard_member(int r) const;
    bool f4c_aboard_kids_ok(const U6ObjList::Mem &t, int a, int c, Actor *actor) const;
    // plan 109 §388: the parent and location bits the record had when it became that contained object - the state ends
    // when the model moves it (its block written out: word 0 on the free chain; a save aboard, a leave, a vehicle
    // switch: 0x1B26F / 0x1B59D re-place it). None of those ends is translated: a typed stop as soon as it is seen
    std::map<int, int> f4c_a_state;
    // plan 109 §388: such a record written out with its block (0x1BA62: word 0, onto the free chain) - the block's
    // object goes back to the block's list; the record waits for the read that hands it out again in the same update
    std::set<int> f4c_freed;
    bool f4c_a_valid(int r) const;
    // plan 109 §383 (F4c-1 A): what 0x12CCD / 0x2B3D7 read for a member whose record is a contained object - the
    // record's word type and its type flags (0x35F9B / 2CEA:0x242; -1 -> the word before the table), a readied 0x1C
    // among the record's children (0x12DE6's 0x19FA2 / 0x19EF7 loop) and the record's flags byte & 0x40 (0x2B3D7)
    bool f4c_a_info(Actor *a, int *word, int *tflags, bool *boots, bool *cursed);
    void f4c_a_stop(const char *what);
    int f4c_a_flags(Actor *a);                       // plan 109 §393: the record's flags byte, -1 when not such a record
    bool f4c_a_flags_write(Actor *a, int clear, int set);
    int f4c_a_word_write(Actor *a, int word);
    void f4c_a_death_trial(Actor *a);
    const char *f4c_a_death_class(Actor *a, bool *defined);
    // plan 109 §409: actor a's record is a map record cut out of the main list that 0x1AB25 cannot find a predecessor for
    // (its 0x1B26F fails); cut_step_stop: the typed stop for the shapes of such a step that are not translated
    bool cut_no_pred(Actor *a);
    void ghost_taken(int r);
    // plan 112f R2 / R3a: things of the original's memory nothing in nuvie can show - on the map chain at level 0xF (a raised
    // record's lasting things after the cleanup), or linked in the actor free chain behind a number that was handed out
    Obj *void_holder = NULL;
    void void_park(Obj *o);
    bool slot_holds(Actor *a);                             // a free number's inventory that is not simply left in the chain
    void void_spill(Obj *o);
    void void_clean(int z, int cy, int cx);                // plan 113r: 0x1AE6A on the temporary things of level 0xF
    bool void_ok(int r) const;
    int void_follows(int r) const;                         // the actor number r's run follows in the chain again, -1
    void void_reattach();
    std::set<int> arma_party;                              // plan 112f R4a: the roster 0x1AC65(0) spills out of a vehicle's record 0
    int arma_sel;                                          // the selector armageddon() found aboard (2C54 = 8E50), -1
    bool void_level(int a) const { return shadow && m && a >= 0 && a < 0x100 && m->Z(a) == 0xF; }
    bool free_head_object() const { return shadow && m && m->actor_free >= 0x100; }
    bool ghosts() const { return shadow && m && m->ghost_ok; }
    bool never_linked(int r) const { return shadow && m && r > 0 && r < 0xE0 && m->unlinked[r] && !m->reachable(r); } // plan 112m: a fixed number loaded with word 0 (no square search finds it)
    bool arma_ghost(int r) const { return shadow && m && r >= 0 && r < 0x100 && m->objw[r] != 0 && m->off_chain(r); } // plan 112e
    void cut_step_stop(Actor *a = NULL, int nx = 0, int ny = 0, int nz = 0);
    bool cut_body_all_cut(Actor *a) const;                 // plan 109 §489
    bool record_no_pred(int r);                            // plan 109 §493
    void f4c_verify() { verify(); }                  // (the member's death tail: after the roster's change)
    bool f4c_a_dies(Actor *a);                       // plan 109 §398: the record's death on the live model (stage 2-3)
    long f4c_corpse_signature(int r) const;
    std::map<int, Obj *> f4c_corpse;                 // representation C: a corpse record with the contained bit in a map run
    std::map<int, long> f4c_corpse_sig;
    bool f4d_old_held(Obj *old) const;
    bool f4d_old_gone(int r, Obj *o, bool keep = false);                // plan 109 §397: a cut object record handed out to a create                // plan 109 §395: the death branch on a copy, then the typed stop it names        // plan 109 §392: 0 not such a record, 1 written, -1 stopped
    Obj *f4c_consumed = NULL;                         // the created object whose record that was (kept for the caller, unbound)
    void f4c_take_actor(Obj *o, int r, int z, int y, int x, int w);
    std::vector<std::vector<uint8> > s3_images;          // plan 109 S7e S3: the block files of a save whose re-read cycles
    void music_select(bool on_foot = false);   // 09A8 = 377C8 (on_foot: the selected member is not a vehicle, §274)
    void buf4d50_write(const uint8 *p, size_t n, bool raw_known = true);   // a load from offset 0
    void book_load(int quality);                                           // §272: 0x2FE1F's read
    void buf4d50_patch(uint32 off, uint16 w)                               // §273: a script's DB word in place
    {
        if(off + 1 < b4d50.size()) { b4d50[off] = w & 0xFF; b4d50[off + 1] = w >> 8; }
        else b4d50_beyond = true;                                          // past the buffer: other memory (not modelled)
    }
    void buf4d50_put(uint32 off, uint8 v);                                 // plan 115a: a stray byte, into what is there: a song, a talk's script
    void drv_stop(const char *why) { if(shadow) stop(why); }               // plan 115a
    void song_after();                                                     // plan 115a: what the player reads behind a song
    int song_after_of = 0, song_after_anim = 0;
    uint32 b4d50_song_end = 0; unsigned b4d50_song_loads = 0;             // plan 125: how far songs have overwritten the last script / book read, and how often
    bool b4d50_book = false;                                               // plan 115a: the text being printed is a book's
    int song_loaded() const { return song28c0; }
    const std::vector<uint8> &buf4d50() const { return b4d50; }
    bool buf4d50_known(uint32 off) const { return off < b4d50_known.size() && b4d50_known[off]; } // plan 109 §513 2b C3a
private:
    bool bb_load();
    // plan 128: 36E85's 40 x (0x3B8AA(1, 8) and its own instructions), and what a picture takes besides (runtime/work/128/fly.py)
    enum { FLIGHT_SOUND = 40 * 717, FLIGHT_DRAW = 11000 };
    void flight_pictures(const U6FlightPicture::Path &path, std::vector<uint8> &buffer, const std::vector<int32_t> &steps, const std::vector<uint32> &when, uint32 whole);
    std::vector<uint8> view_ds, view_far;   // plan 109i-29a: the view caches' DS image and the far tables (process lifetime)
    uint8 view_light = 7;                   // ds:2C55 (signed light level; 29b computes it, 29c loads / saves it)
    uint8 light_cells[121]; int light_key[6] = { -1, -1, -1, -1, -1, -1 };   // plan 117: view_light_now's last light and what it is of
    uint16 view_special = 0;                // ds:05E8 (plan 109i-31: 1 while the X-ray / telescope / Wizard Eye view; not saved)
    void view_init();
    void view_dump(const char *suffix, const std::vector<uint8> &img, const U6ObjList::Mem &mm, const uint8 *mf,
                   const char *env, int n); // U6_SELFTEST + U6_VIEW_DUMP (full) / U6_VIEW_DUMP_RENDER (0x1CB82 with 05E8 set)
    int view_dumps = 0, view_rdumps = 0;
    static int view_dump_max(int dflt);
    static uint8_t *view_seg(void *ctx, uint16_t para);
    std::vector<uint16> basetile;
    std::map<int, std::vector<U6ObjList::Rec8> > raw_blocks;   // records as loaded from the files
    std::map<int, std::vector<Obj *> > blk_objs;               // block -> Obj* by ordinal (file, or last unload)
    std::vector<Obj *> rec_obj;                                // record -> Obj* (objects only)
    std::map<Obj *, int> obj_rec;
    struct Txn { U6ObjListTxn kind; Actor *actor; };
    std::vector<Txn> txns;
    struct Item { Obj *obj; Obj *parent; uint8 status; };
    Actor *con_actor; bool con_egg; std::vector<Item> con_items; std::vector<Obj *> con_map_added;
    unsigned long long con_serial = 0, con_token = 0;
    size_t con_depth = 0;
    std::vector<int> txn_kinds() const { std::vector<int> k; for(size_t i = 0; i < txns.size(); i++) k.push_back((int)txns[i].kind); return k; }
    int txn_mover() const;
    bool in_txn(U6ObjListTxn k) const { for(size_t i = 0; i < txns.size(); i++) if(txns[i].kind == k) return true; return false; }
    bool allowed(Obj *o);
    void verify();
    static int u6_objw_actor(Actor *a);
    // one record <-> one object: drops the record's old object and the object's old record
    void bind(int r, Obj *o)
    {
        if(r < 0x100 || r >= U6ObjList::N) return;
        Obj *old = rec_obj[r];
        if(old && old != o) obj_rec.erase(old);
        std::map<Obj *, int>::iterator it = obj_rec.find(o);
        if(it != obj_rec.end() && it->second != r && rec_obj[it->second] == o) rec_obj[it->second] = NULL;
        rec_obj[r] = o;
        if(o) { obj_rec[o] = r; rec_noobj.erase(r); }
    }
    std::vector<int> engine_del_actors, model_del_actors;
    std::vector<Obj *> engine_del_objs, model_del_objs, model_del_bodies;
    std::set<Obj *> destroyed_bound;   // bound objects nuvie destroyed; the model must delete their records too
    int updates;
    unsigned effect_depth, model_generation; // display scopes survive reset; generation detects a replaced model
    // command transaction (cmd_get_*)
    bool cmd_on;
    int cmd_r, cmd_qword, cmd_type, cmd_objw, cmd_owner, cmd_qty;
    int cmd_dest = -1; // plan 109 §513 3d-3: the unlit torch's O (0x1E988's uVar1)
    int cmd_first, cmd_parent, cmd_state;                // cmd_move: 0x19C1A record / the source's parent and flags & 0x18 at begin
    bool square_loaded(int x, int y, int z);
    bool square_loaded_in(const U6ObjList::Mem &s, int x, int y, int z);
    // [U6 orig] plan 109i-40b2: the trial copy of a vehicle sequence reads / writes blocks in its gathering's update -
    // its records' objects come from its own L / U / D events (in order; an explicit NULL is not looked up again)
    bool model_broken() const { return m->pred_fail || m->ub_events || m->uninit || m->hang || m->free_collide || m->merge_hang || m->inv_hang; }
    bool model_deleted_since(size_t ev0, int r) const;
    bool gold_subtract_check(const char *what, int qword, int par, int e_rec);
    bool units_subtract_check(const char *what, int qword, int t, int par, int e_rec); // plan 109 §513 3a-1
    bool stack2_rest(const char *what, int res, int allocated, int par, Obj *o, int fr0, int bk0); // plan 109 §513 R2b-2c-5 K1b: 0x1B701's earlier new records
    std::vector<std::pair<Obj *, int> > cmd_destroyed;   // hook_destroy during the command: object, its record
    bool attack_check_payload(int a);
    void attack_apply(const std::vector<U6Combat::Act> &acts, const char *what, bool res = false, bool empty_del = false,
                      const std::set<int> *sleep_push = NULL, bool run_delete_usecode = true);
    bool object_damage_children(U6ObjList::Mem &state, int r);
    bool object_damage_plan(U6ObjList::Mem &state, int r, std::vector<U6Combat::Act> &acts);
    // plan 103c: the resurrection's actor values (inputs as given to the core, outputs after it) for the actor pass
    struct ResActors
    {
        uint8 hp0[0x100], wt0[0x100], mf0[0x100], mp0[0x100], mv0[0x100], ce0[0x100], st0[0x100];
        uint8 hp[0x100], wt[0x100], mf[0x100], mp[0x100], mv[0x100], ce[0x100];
        uint8 xp[0x200], xp0[0x200], roster[256], touched[0x100], word_written[0x100];
        int party_n0, party_n;
        bool single;                                     // plan 112c: 0x22B02 alone (not 0x1890C's party pass)
        bool tail;                                       // plan 113l: 0x1890C after its roster loop
        int offchain;                                    // plan 109 §438: the member whose own record was the corpse
    };
    std::set<int> f4c_offchain;                          // plan 109 §438: living members whose record is off the chain
    static bool f4c_corpse_same(const U6ObjList::Mem &a, const U6ObjList::Mem &b, int r);

    ResActors *res;
    std::set<Obj *> defer_del;                           // plan 105: body objects the actor's own clear() deletes
    Actor *body_drop;                                    // plan 108b: a dead actor kept as a corpse whose bodies go (a horse)
    int door_pending;                                    // plan 109b: the actor whose 0x27D71(a, 0) is still to come
    bool door_done;
    bool door_apply(int a, int flag);
    void door_flush();
    struct GatherOut { int a, objw, mf, st; };
    bool run_project(const std::vector<GatherOut> &outs, const std::vector<uint8> &wt_out, const std::vector<uint8> &mp_out, const std::set<int> &dead_run, bool past, const char *what);
    bool veh_rec0_set = false; uint8 veh_rec0_mf = 0; int veh_rec0_leader = -1; // plan 109 §510: record 0 after 0x2722E
    bool veh_freed = false; int veh_freed_hp = 0;        // plan 109 §512: see vehicle_freed()
    std::vector<GatherOut> veh_gather;                   // plan 107c: the gathering's results for the party members
    void vehicle_aboard_check();
    void vehicle_sync_status();
    bool vehicle_cargo_check(U6ObjList::Mem &before, int source, const U6Vehicle::State &out, std::string &why);
    bool vehicle_cargo_apply(const U6Vehicle::State &out);
    U6Vehicle::State veh_cargo; // metadata only; m/callback pointers are never used after the model run
    bool vehicle_sequence(U6ObjList::Mem *x, std::vector<int> &draws, bool live, int target, bool prelude, int *made, int *boarded, std::string &why);
    void res_apply_actors();
    bool save_sequence(U6ObjList::Mem &x, std::map<int, std::vector<U6ObjList::Rec8> > &raw, int lz, int ly, int lx);
    void serpent_frames(Actor *a, const std::vector<Obj *> &bodies);   // plan 102d
    std::vector<int> face_touched;                       // actor_face: the records whose word or position changed
    int face_mf;                                         // actor_face: the actor's new movement flags
    // plan 107: the vehicle transaction
    Obj *veh_obj;                                        // board: the vehicle object nuvie deletes
    Obj *veh_reused = NULL;
    int veh_left_blk = -1, veh_left_k = -1;             // plan 109 S4b(c): the switch's old vehicle record in a written-out block
    Obj *veh_left_reused = NULL;
    bool veh_left_free = false;                          // plan 109 free L: the switch linked a free L into record 0                         // plan 109 S4b(c): the castle record that reused that number                              // plan 109i-42 §225: the castle object that reused the vehicle record r
    std::vector<Obj *> veh_destroyed;                    // objects nuvie destroyed in the transaction
    bool veh_leave;                                      // leave: nuvie's moves to the record's own square are skipped
    int veh_new;                                         // leave: the vehicle object's new record
    const int *gather_made;                              // plan 107c-2: the record 0x274B5 made (read from the model)
    int torch_kind, torch_made, torch_lit;               // plan 110b: the model's 0x32661 result
    Obj *torch_src;
    int make_result, make_kind, make_n, make_found, make_made[2];   // plan 110c-1: the model's result
    int srch_r, srch_l, srch_lx, srch_ly;                // plan 109i-11: the searched record, A and A's captured square
    bool srch_raised = false;                            // plan 109i-42 §230: A (the selected Avatar) was raised by a pass's hit
    bool srch_dead = false;                              // plan 109i-42 §251: A (a selected member) died in a pass's hit
    unsigned srch_gen; bool srch_on;
    std::vector<U6Combat::Act> srch_door_acts;
    bool search_effects();                               // 0x18F86 then 0x12C6C inside an effects phase
    int search_hazard(int a, int *rec, int *tile, int word = -1); // 0x12F9B's choice for actor a: 0 none, 1 terrain, 2 record
                                                         // (word >= 0: a's word as the original has it then, plan 109i-18)
    bool hazard_apply(Actor *a, int k, int rec, int tile); // its record shown (flags &= 0xFD) and 0x12CCD
    int moved_step;
    unsigned step_damage_off;
    std::vector<int> make_kids;                          // plan 109i10c: the deleted ingredient's direct records (0x1AC65 spills them)
    int dig_res, dig_made;                               // plan 110c-3
    int made_fr = 0, made_bk = 0;    // plan 112o: in_made's marks from before a Make / food creation
    int meat_rec; bool meat_new;                         // plan 110c-4
    int upd_x, upd_y, upd_z;                             // the square of the last update (0x1838C)
    // plan 107b: aboard, the roster goes back into record 0's inventory at the end of the next update (the load's and
    // the save's 0x1838C, 0x14A6A / 0x14EDF)
    bool aboard_pending;
    bool seq_upd;                 // plan 109i-40b: inside seq_update
    struct GatherScope;
    const U6ObjList::Mem *copy_mem;   // plan 109i-40b2: the trial copy whose own block events copy_ov holds
    std::map<int, Obj *> copy_ov;
    std::vector<int> aboard_roster;
    bool aboard_out(U6ObjList::Mem &x, const std::vector<int> &roster, int z, int y, int lx, bool live, std::string &why);
    bool vehicle_aboard_model() const;
    bool word0_aboard() const;                           // plan 109 S4b(d)
    bool word0_adopt(Actor *a0, const std::vector<int> &picks);
    // plan 108: the horse transaction
    Actor *hm_rider;                                     // mount: the rider whose step to the horse is already modelled
    std::map<int, Obj *> cut_objs; std::map<Obj *, int> cut_recs;   // plan 112k R7
    void cut_forget();
    bool cut_fill(int r, void *parent, bool in_cont, std::set<int> &seen);
    int hm_word0;                                        // mount: the rider's word before 0x34AEC (its 0x12F9B type)
    int hm_body;                                         // mount: the back record; dismount: the deleted back record
    Obj *hm_old_body;                                    // mount: the horse's body object nuvie deletes
    Obj *hc_old_back; int hc_old_rec;                    // plan 109i-42 §60: a conversation horse for a rider: its old back (object, record)
    int hd_horse, hd_body;                               // dismount: the model's new horse and its body record
    bool hd_no_room;                                     // adopted constructor belongs to an already deleted transient
    bool hd_a;                                           // plan 109 §450: the dismount is a representation-A record's
    std::vector<Obj *> hm_destroyed;
    bool f4a_unpark_read(Obj *po, int r, int blk, int k);   // plan 109 §452: a read's last ordinal makes a parked object live
    void unbind_obj(Obj *o) { std::map<Obj *, int>::iterator it = obj_rec.find(o); if(it != obj_rec.end()) { if(rec_obj[it->second] == o) rec_obj[it->second] = NULL; obj_rec.erase(it); } }
};

int u6_terrain_tile(int z, int y, int x);   // [U6 orig] 0x18C09: the map's terrain tile byte

// plan 109i-15: one schedule teleport move with ds:06E6 = 0 (see step_damage_begin)
struct U6StepDamageOff
{
    U6StepDamageOff() { U6ObjListBridge::get()->step_damage_begin(); }
    ~U6StepDamageOff() { U6ObjListBridge::get()->step_damage_end(); }
};

#endif /* __U6ObjListBridge_h__ */
