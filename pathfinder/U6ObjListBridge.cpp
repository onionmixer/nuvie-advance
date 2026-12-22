/* [U6 orig] Shadow bridge between nuvie and the original object-list model - see U6ObjListBridge.h and
 * docs/plan/28 §12.3. */
#include <cstdio>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include "nuvieDefs.h"
#include "Configuration.h"
#include "Game.h"
#include "Event.h"
#include "Obj.h"
#include "NuvieIO.h"
#include "NuvieIOFile.h"
#include "U6misc.h"
#include "Actor.h"
#include "ActorManager.h"
#include "U6objects.h"
#include "U6ObjListBridge.h"
#include "U6PlayerCost.h"
#include "U6TerrainProjection.h"
#include "U6Facing.h"
#include "U6Schedule.h"
#include "U6ScheduleDs.h"
#include "U6Idle.h"
#include "U6Actor.h"
#include "ObjManager.h"
#include "Map.h"
#include "Party.h"
#include "Player.h"
#include "GameClock.h"
#include "TileManager.h"
#include "MapWindow.h"
#include "ViewManager.h"
#include "InventoryView.h"
#include "U6Resurrect.h"
#include "U6Door.h"
#include "U6Torch.h"
#include "U6Make.h"
#include "U6Moonstone.h"
#include "U6Rune.h"
#include "U6Vortex.h"
#include "U6Balloon.h"
#include "U6Orb.h"
#include "U6Drawbridge.h"
#include "U6DirtyRect.h"
#include "U6PastDS.h"
#include "U6SilverHorn.h"
#include "U6ObjectDamage.h"
#include "U6CannonAim.h"
#include "U6Volcano.h"
#include "U6ExplosionChain.h"
#include "Script.h"
#include "Weather.h"
#include "U6UseCode.h"
#include "MsgScroll.h"
#include "GUI.h"
#include "Screen.h"
#include "U6Lzw.h"
#include "SoundManager.h"
#include "U6AmbientPcm.h"
#include "EggManager.h"
#include <algorithm>
#include "U6ExePack.h"
#include "U6RefLowMem.h"
void s7e_window_fill(U6ObjList::Mem &x, void *); // plan 109i-42 §265 (test only)
static void bridge_window_fill(U6ObjList::Mem &x, void *ctx) { if(ctx) static_cast<U6ObjListBridge *>(ctx)->bb_fill(x); } // §268
#include <list>
#include <memory>
#include <functional>

void U6ObjListBridge::CallOwner::require() const
{
    if(!current()) throw CallCancelled(*this);
}

namespace {
// Same-model stop still releases borrowed stack hooks. Replacement must never
// write the old hooks, overlays or native positions into the new generation.
struct CallCleanup {
    U6ObjListBridge::CallOwner owner;
    std::function<void()> cleanup;
    bool open;
    CallCleanup(const U6ObjListBridge::CallOwner &o, std::function<void()> f) : owner(o), cleanup(f), open(true) {}
    void restore() { if(open) { open = false; if(owner.same()) cleanup(); } }
    ~CallCleanup() { restore(); }
};
}

struct U6ObjListBridge::GatherScope {
    CallOwner owner;
    U6ObjList::Mem *x;
    uint8_t *mf;
    void (*td)(void *, int);
    void *tc;
    int k;
    const U6ObjList::Mem *copy;
    std::map<int, Obj *> overlay;
    const int *made;
    bool open;
    GatherScope(U6ObjListBridge *b, U6ObjList::Mem *mem, bool live) : owner(b), x(mem),
        mf(mem->move_flags), td(mem->tile_damage), tc(mem->tile_damage_ctx), k(mem->dat06e6),
        copy(b->copy_mem), made(b->gather_made), open(true)
    {
        overlay.swap(b->copy_ov);
        b->copy_mem = live ? NULL : mem;
    }
    void restore()
    {
        if(!open) return;
        open = false;
        if(!owner.same()) return;
        x->move_flags = mf; x->tile_damage = td; x->tile_damage_ctx = tc; x->dat06e6 = k;
        U6ObjListBridge *b = owner.bridge;
        b->copy_mem = copy; b->copy_ov.swap(overlay); b->gather_made = made;
    }
    ~GatherScope() { restore(); }
};

// The original keeps a dead actor's record at F while native death uses a hidden
// proxy at 0,0,0. Living F actors (including parked living roster members) still
// own their ordinary native payload; F alone is not a death/synchronization flag.
namespace { bool u6ol_body_type(int w); }
static bool u6ol_dead_proxy(const U6ObjList::Mem &state, int r, Actor *actor)
{
    // (plan 112e: a dead record on the actor free chain keeps its square - its death word is the model's as well)
    return !actor->is_alive() && (state.Z(r) == 0xF || (state.ghost_ok && state.objw[r] != 0 && state.actor_on_free(r)));
}

U6ObjListBridge *U6ObjListBridge::get()
{
    static U6ObjListBridge *b = NULL;
    if(b == NULL)
        b = new U6ObjListBridge();
    return b;
}

U6ObjListBridge::U6ObjListBridge() : queries(0), query_diffs(0), m(NULL), screen_exchange(1), inactive_pending(0), idle_counter(0), idle_enable(0), capture_on(false), shadow(false), cur_blk(-1), con_actor(NULL), con_egg(false), updates(0), effect_depth(0), model_generation(0), cmd_on(false), cmd_r(-1), cmd_qword(0), cmd_type(0), cmd_objw(0), cmd_owner(-1), cmd_qty(0), cmd_first(-1), cmd_parent(-1), res(NULL), body_drop(NULL), door_pending(-1), door_done(false), face_mf(0), veh_obj(NULL), hm_rider(NULL), hm_word0(-1), hm_body(-1), hm_old_body(NULL), hc_old_back(NULL), hc_old_rec(-1), hd_horse(-1), hd_body(-1), hd_no_room(false), hd_a(false), veh_leave(false), veh_new(-1), gather_made(NULL), torch_kind(-1), torch_made(-1), torch_lit(-1), torch_src(NULL), moved_step(-1), step_damage_off(0), srch_r(-1), srch_l(-1), srch_lx(0), srch_ly(0), srch_gen(0), srch_on(false), make_result(-1), make_kind(0), make_n(0), make_found(-1), dig_res(-1), dig_made(-1), meat_rec(-1), meat_new(false), upd_x(-1), upd_y(-1), upd_z(-1), aboard_pending(false), seq_upd(false), copy_mem(NULL), f4c_a_freed(-1), ghost0(false), freed_defer(false), arrest_aboard(false), ghost_hull_out(false), ghost_hull_pending(false), use_actor_target(-1), f4e_pointer_overwritten(false)
{
    rec_obj.assign(U6ObjList::N, (Obj *)NULL);
    tele_started = false; tele_parking = false;
    atk_count = 0; atk_index = 0;   // plan 109i-42 §143b: ds:1A25 / ds:1A27 at the program start
    moon[0] = moon[1] = moon[2] = moon[3] = 0; moon_hour = 0xFF; moon_load_pending = moon_load_changed = false; rest_owner = false;
}

void U6ObjListBridge::reset()
{
    if(Game::get_game() && Game::get_game()->get_event())
        Game::get_game()->get_event()->u6_tk_drop_alt(); // [U6 orig] 0x23EB2: discard this target's unfinished character
    rest_owner = false;
    if(shadow && m) inactive_pending = m->dat17b0; // only the live model is authoritative
    shadow = false; capture_on = false; cur_blk = -1; updates = 0;
    sched_fallback = false; // the load's own updateSchedules sets nuvie's schedule state
    if(m) { m->move_flags = NULL; m->tile_damage = NULL; m->tile_damage_ctx = NULL; m->dat06e6 = 0; }
    // [U6 orig] plan 109 S7e (real restore): the 9E39 buffer is physically the last drawn frame (1297E) - a load's block
    // reads (0x1C636, the reader of odd ordinals) see it; a capture of the outgoing model stays the buffer's content
    const bool bb_carry = bb_drawn_gen == model_generation && bb_drawn.size() == (size_t)U6BackBuffer::SIZE;
    ++model_generation; // do not reset effect_depth: a display's RAII scope can still be alive
    f4a_active = false; f4a_hide.clear(); f4a_skip_seen.clear(); f4a_parked.clear(); f4c_actor = -1; f4c_actors.clear(); f4c_contained.clear(); f4c_a_state.clear(); f4c_corpse.clear(); f4c_corpse_sig.clear(); f4c_freed.clear(); f4c_offchain.clear(); f4c_slime.clear(); f4c_unlinked0.clear(); f4c_a_freed = -1; ghost0 = false; blk_noobj.clear(); freed_defer = false; arrest_aboard = false; ghost_hull_out = false; ghost_hull_pending = false; recut_seen = 0; f4c_consumed = NULL; f4a_hide_actors.clear(); f4a_skip_actor_seen.clear();   // (the holder's objects go with the old world)
    if(bb_carry) bb_drawn_gen = model_generation;
    // These borrow old stack frames/tables. Depth counters belong to their still
    // live RAII scopes and deliberately retain their previous reset contract.
    seq_upd = false; copy_mem = NULL; copy_ov.clear(); gather_made = NULL;
    gd_fn = NULL; gd_pre = NULL; gd_ctx = NULL; death_keep_wt = -1;
    tele_started = false; tele_parking = false; tele_ladder_avatar = false; gather_avatar = 0; d17b2 = 1; rest_fire_rec = -1;
    hz_home.clear(); hz_back.clear(); hz_owner.clear(); res = NULL; body_drop = NULL;
    explosion_state=U6ExplosionFootprint::State();
    // ds:0338/033E/2A48 are process state, not object-list generation state.
    hm_rider = NULL; hm_word0 = -1; hm_body = -1; hm_old_body = NULL; hm_destroyed.clear(); hc_old_back = NULL; hc_old_rec = -1;
    hd_horse = -1; hd_body = -1; hd_no_room = false;
    orphan_backs.clear();
    cmd_on = false; cmd_destroyed.clear();
    aboard_pending = false; aboard_roster.clear();
    destroyed_bound.clear();
    txns.clear(); con_actor = NULL; con_token = 0; con_depth = 0; con_items.clear(); con_map_added.clear();
    reason.clear();
    engine_del_actors.clear(); engine_del_objs.clear(); model_del_actors.clear(); model_del_objs.clear();
    raw_blocks.clear(); blk_objs.clear(); obj_rec.clear();
    rec_obj.assign(U6ObjList::N, (Obj *)NULL);
    // plan 109i-42 §258: a new model - the parked objects of the old world go with it; last, with the shadow off and the
    // bindings gone (a parked bag's bound children would otherwise reach hook_destroy's stop)
    fn_release(false);
    fn_hidden.clear(); fn_irregular.clear(); fn_orphans = false;
}

void U6ObjListBridge::begin_original_load()
{
    reset();
    capture_on = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
}

bool U6ObjListBridge::original_load_actor(NuvieIO *objlist, uint8 &id, bool &aboard) const
{
    if(!capture_on || !objlist || objlist->get_size() < 0x1C73) return false;
    uint32 saved = objlist->position();
    objlist->seek(0xFF0); int count = objlist->read1();
    objlist->seek(0x1BFB); int selected = objlist->read1();
    // 14DAF uses the byte directly, including aliases beyond the roster. Native party storage supports only
    // normal roster slots and the explicit trailing actor-0 vehicle sentinel; do not silently reselect by WT.
    bool valid = count >= 1 && count <= 16 && (selected < count || (selected == count && count < 16));
    aboard = selected == count;
    if(valid)
    {
        // [U6 orig] plan 109i-42 §207 (docs/original-bugs/party-selector-alias.md): aboard is selected == count alone
        // (0x14EAD); the attack 0x2D13D can leave roster[count] a party member's number - the load still centres on it
        // (0x14DAF) and puts the roster into record 0 (0x14EB6-0x14ED5), whatever record 0 is
        objlist->seek(0xFE0 + selected); id = objlist->read1();
        objlist->seek(0x1C6A); int solo = (sint8)objlist->read1();
        if(solo >= count) valid = false; // solo mode supports actual party slots only; raw aliases are unsupported
    }
    objlist->seek(saved);
    return valid;
}

void U6ObjListBridge::stop(const std::string &why)
{
    door_pending = -1;
    if(!shadow)
        return;
    inactive_pending = m->dat17b0;
    shadow = false;
    reason = why;
    if(Game::get_game() && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && sched_live_on() && Game::get_game()->get_actor_manager())
    {   // plan 109 S6f-3: nuvie's own schedules follow; their indices now (the Lua getters read them), the worktypes at
        // the next ActorManager::u6_schedule_takeover (no callbacks here)
        sched_fallback = true;
        Game::get_game()->get_actor_manager()->u6_schedule_refresh_pos();
    }
    fn_release(true); // plan 109i-42 §258: nuvie's own game goes on - the parked objects back under their parents
    DEBUG(0, LEVEL_INFORMATIONAL, "U6ObjListBridge: compatibility mode from now on: %s\n", why.c_str());
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST stop: %s\n", why.c_str());
}

void U6ObjListBridge::capture(Obj *obj, const uint8 raw[8])
{
    U6ObjList::Rec8 r;
    memcpy(r.b, raw, 8);
    raw_blocks[cur_blk].push_back(r);
    blk_objs[cur_blk].push_back(obj);
}

bool U6ObjListBridge::read_block(int blk, std::vector<U6ObjList::Rec8> &out)
{
    std::map<int, std::vector<U6ObjList::Rec8> >::iterator it = raw_blocks.find(blk);
    if(it == raw_blocks.end())
        return false;
    out = it->second;
    return true;
}

static bool read_game_file(const char *key, std::vector<uint8> &out)
{
    std::string path;
    config_get_path(Game::get_game()->get_config(), key, path);
    NuvieIOFileRead f;
    if(!f.open(path))
        return false;
    out.resize(f.get_size());
    for(size_t i = 0; i < out.size(); i++)
        out[i] = f.read1();
    f.close();
    return true;
}

namespace {
// [U6 orig] plan 109i-42 §106: immutable file bytes, explicit model-owned CHUNKS cursor.
struct ModelTerrainSource : U6TerrainCache::Source
{
    const std::vector<uint8> &map_bytes, &chunk_bytes;
    U6ObjList::Mem &model;
    uint32 map_cursor;
    ModelTerrainSource(const std::vector<uint8> &a, const std::vector<uint8> &b, U6ObjList::Mem &s)
        : map_bytes(a), chunk_bytes(b), model(s), map_cursor(0) {}
    void begin() { map_cursor = 0; }
    static size_t read_data(const std::vector<uint8> &bytes, uint32 offset, bool seek,
        uint32 &cursor, uint8 *out, size_t count)
    {
        if(seek) cursor = offset;
        size_t got = cursor < bytes.size() ? std::min(count, bytes.size() - cursor) : 0;
        if(got) memcpy(out, &bytes[cursor], got);
        cursor += uint32(got);
        return got;
    }
    size_t read(uint32 offset, bool seek, uint8 *out, size_t count)
    { return read_data(map_bytes, offset, seek, map_cursor, out, count); }
    size_t read_chunks(uint32 offset, bool seek, uint32 &cursor, uint8 *out, size_t count)
    { assert(&cursor == &model.terrain.chunks_cursor); return read_data(chunk_bytes, offset, seek, cursor, out, count); }
    void end() {}
    void short_read() {} // original 01C6=1: ignore short reads, retaining the unread suffix
};
}

int U6ObjListBridge::terrain_tile(U6ObjList::Mem &s, int z, int y, int x)
{
    ModelTerrainSource source(terrain_map, terrain_chunks, s);
    return s.terrain.tile(source, uint16(z), uint16(y), uint16(x));
}

int U6ObjListBridge::terrain_projection_tile(uint16 z, uint16 y, uint16 x) const
{
    if(!shadow || !m) return -1;
    return U6TerrainProjection::Snapshot(m->terrain, terrain_map, terrain_chunks).tile(z, y, x);
}

bool U6ObjListBridge::terrain_projection(uint16 z, std::vector<uint8> &out) const
{
    if(!shadow || !m) return false;
    std::vector<uint8> pixels = U6TerrainProjection::Snapshot(m->terrain, terrain_map, terrain_chunks).atlas(z);
    // A renderer can hold this buffer while it queries another tile. Repeated
    // projection must update contents without invalidating established pointers.
    if(out.size() != pixels.size()) out.resize(pixels.size());
    std::copy(pixels.begin(), pixels.end(), out.begin());
    return true;
}

namespace {
struct PlayerCostHost : U6Gather::Callbacks
{
    U6ObjListBridge &bridge; U6ObjList::Mem &mem;
    PlayerCostHost(U6ObjListBridge &b, U6ObjList::Mem &s) : bridge(b), mem(s) {}
    int map_tile(int x, int y, int z) { return bridge.terrain_tile(mem,z,y,x); }
    int can_move(int, int, int) { assert(false); return 0; }
    void face(int, int) { assert(false); }
    int random(int, int) { assert(false); return 0; }
    void dismount(int) { assert(false); }
};
}

bool U6ObjListBridge::player_step_cost(int dir)
{
    if(!shadow) return false;
    if(dir < 0 || dir > 7) { stop("player cost: no held direction"); return false; }
    sync_payload();
    Game *game = Game::get_game();
    Actor *actor = game->get_player()->get_actor(); // 27C11: fresh after the step-aside callbacks
    if(!actor) { stop("player cost: no selected actor"); return false; }
    int a = actor->get_actor_num();
    status_sync(actor);
    // Actor 0 is deliberately excluded by the general sync_payload loop.
    if(a == 0) m->objw[0] = u6_objw_actor(actor);
    uint8_t mp[256] = {}; mp[a] = uint8_t(actor->get_moves_left());
    PlayerCostHost host(*this,*m);
    U6Gather::State s; s.m = m; s.tf1 = &tf[0]; s.base = &basetile[0]; s.mpts = mp; s.cb = &host;
    s.f2c63 = game->get_clock()->get_timer(7); s.f2c66 = game->get_clock()->get_timer(10);
    U6PlayerCost::charge(s,a,dir,get_original_dir_code(game->get_weather()->get_wind_dir()));
    if(s.undefined || m->uninit || m->hang || m->pred_fail)
        { stop("player cost: undefined terrain/object cost"); return false; }
    actor->u6_set_mpts(mp[a]);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST player cost actor %d dir %d centre %d,%d,%d packed %d,%d,%d points %d\n",
                a,dir,m->ctr_x,m->ctr_y,m->level,m->X(a),m->Y(a),m->Z(a),actor->get_moves_left());
    return true;
}

bool U6ObjListBridge::selftest_player_snapshot(std::vector<uint8> &out) const
{
    if(!getenv("U6_SELFTEST") || !shadow || !m) return false;
    // Sparse DS-shaped fields only: the oracle overlays documented ranges and
    // preserves the original constants and far pointers. Quantity is appended
    // separately and overlaid at DS:4EE4; MF/WT are genuine far tables.
    out.assign(0x10000 + 2*U6ObjList::N + 0x200,0);
    uint8 *p=&out[0];
    for(int r=0;r<U6ObjList::N;r++) {
        U6Layer::ww(p,0x3548+2*r,m->objw[r]); U6Layer::ww(p,0xBDDA+2*r,m->nxt[r]);
        p[0xA0AB+r]=m->flags[r]; memcpy(p+0x6828+3*r,m->pos+3*r,3);
        p[0x10000+2*r]=m->qty[r]; p[0x10001+2*r]=m->qty[r]>>8;
    }
    for(int i=0;i<1600;i++) U6Layer::ww(p,0xD8E7+2*i,m->cache[i]);
    memcpy(p+0x8E51,m->terrain.tiles,1600);
    U6Layer::ww(p,0xBBC8,m->bbc8); U6Layer::ww(p,0xBBCA,m->bbca); U6Layer::ww(p,0x5CA,m->coord_mask);
    U6Layer::ww(p,0x2C56,m->ctr_x); U6Layer::ww(p,0x2C58,m->ctr_y); U6Layer::ww(p,0x2C5A,m->level);
    U6Layer::ww(p,0x6F4,m->it_cur); U6Layer::ww(p,0x6F6,m->it_second); U6Layer::ww(p,0x658,m->dat0658);
    p[0x6F8]=m->it_key; p[0x6F9]=m->it_key>>8; p[0x6FA]=m->it_key>>16;
    U6Layer::ww(p,0x17B0,m->dat17b0);
    // actor_moved replays a structural relocation with its model callback off;
    // U6Actor::move owns the actual 1B578 suffix outside that transaction.
    U6Layer::ww(p,0x6E6,step_damage_suppressed() ? 0 : 1);
    U6Layer::ww(p,0xBDD8,m->bdd8);
    U6Layer::ww(p,0x17B2,1); U6Layer::ww(p,0x17B4,0); // Player pass_flags: party may step aside, no avoid-danger
    Game *game=Game::get_game(); Party *party=game->get_party();
    Actor *selected=game->get_player()->get_actor();
    p[0x8E50]=party->get_party_size(); p[0x2C54]=p[0x8E50];
    party->u6_raw_sync();
    for(int i=0;i<16;i++) p[0x3533+i]=party->u6_raw_roster()[i]; // plan 109 S15a: the 16 raw bytes (tail included)
    for(int i=0;i<party->get_party_size();i++) {
        Actor *a=party->get_actor(i);
        if(a==selected && !game->get_player()->u6_aboard()) p[0x2C54]=i;   // aboard: the count (plan 109i-42 §216)
    }
    p[0x2CC2]=party->is_in_combat_mode();
    p[0x2C4A]=game->get_player()->get_quest_flag();
    p[0x2C70]=game->get_player()->get_alcohol();
    p[0x4BA]=game->get_event()->u6_buttons_held();
    U6Layer::ww(p,0x4C6,game->get_event()->u6_tx); U6Layer::ww(p,0x4C8,game->get_event()->u6_ty);
    p[0x2C53]=get_original_dir_code(game->get_weather()->get_wind_dir());
    p[0x2C63]=game->get_clock()->get_timer(7); p[0x2C66]=game->get_clock()->get_timer(10);
    for(int i=0;i<256;i++) {
        Actor *a=game->get_actor_manager()->get_actor(i);
        if(!a) { p[0x9FAB+i]=m->astat[i]; continue; }
        p[0x9FAB+i]=a->u6_status_byte(); p[0x8D4A+i]=a->get_moves_left(); p[0x3316+i]=a->get_dexterity();
        p[0x10000+2*U6ObjList::N+i]=a->get_movement_flags();
        p[0x10100+2*U6ObjList::N+i]=a->get_worktype();
    }
    return true;
}

void U6ObjListBridge::selftest_player_phase(const char *phase)
{
    const char *prefix=getenv("U6_PLAYER_TRACE");
    if(!getenv("U6_SELFTEST") || !prefix) return;
    static unsigned serial=0; static bool fired=false;
    unsigned n=serial++;
    Actor *a=Game::get_game()->get_player()->get_actor();
    fprintf(stderr,"U6PLAYER %u %s actor %d at %d,%d,%d points %d active %d generation %u\n",
            n,phase,a->get_actor_num(),a->get_x(),a->get_y(),a->get_z(),a->get_moves_left(),shadow,model_generation);
    std::vector<uint8> bytes;
    if(selftest_player_snapshot(bytes)) {
        char name[1024]; snprintf(name,sizeof(name),"%s-%u-%s.bin",prefix,n,phase);
        FILE *f=fopen(name,"wb");
        if(f) { fwrite(&bytes[0],1,bytes.size(),f); fclose(f); }
    }
    const char *fault=getenv("U6_PLAYER_FAULT");
    bool boundary=!strcmp(phase,"update-after") || !strcmp(phase,"restore-after") || !strcmp(phase,"facing-hazard-after")
                  || !strcmp(phase,"formation-move-after");   // plan 109i-42 §120
    if(!fired && shadow && boundary && fault && std::string(fault)==std::string(phase)+":stop") {
        fired=true; fprintf(stderr,"U6PLAYER FAULT %s stop\n",phase); stop("selftest Player boundary stop");
    } else if(!fired && shadow && boundary && fault && std::string(fault)==std::string(phase)+":reset") {
        fired=true; fprintf(stderr,"U6PLAYER FAULT %s reset\n",phase); reset();
    }
}

/* [U6 orig] 0x14A6A after the files are read: actor records (OBJLIST raw values - nuvie normalises its own copy,
 * e.g. it clears actor 0's obj word 0x1A0), 0x1D03D insert_actors, then the first window 0x1C636 (merge + 0x1BFE7)
 * around the leader = checkpoint A. The following 0x1838C is the load's ObjManager::u6_update. */
void U6ObjListBridge::init_model(NuvieIO *objlist, uint16 lx, uint16 ly, uint8 lz)
{
    effects_enabled=1; // original 149DD load writer, not reset()/stop()
    if(!fn_hidden.empty() && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST fn view (new model): 0 hidden\n");
    fn_hidden.clear(); fn_irregular.clear(); fn_orphans = false; // plan 109i-42 §257: a new model's walk view is scanned at its block reads
    if(!capture_on)
        return;
    capture_on = false;
    cur_blk = -1;
    if(!read_game_file("tileflag", tf) || tf.size() < 0x1000 || !read_game_file("basetile", bt_raw) || bt_raw.size() < 0x800)
    {
        DEBUG(0, LEVEL_WARNING, "U6ObjListBridge: tileflag/basetile not readable, no shadow model\n");
        return;
    }
    basetile.resize(1024);
    for(int i = 0; i < 1024; i++)
        basetile[i] = bt_raw[2 * i] | bt_raw[2 * i + 1] << 8;
    if(!read_game_file("map", terrain_map) || !read_game_file("chunks", terrain_chunks))
    {
        DEBUG(0, LEVEL_WARNING, "U6ObjListBridge: MAP/CHUNKS not readable, no shadow model\n");
        return;
    }
    view_init();
    // [U6 orig] plan 109i-40d2d: ds:4EE2 is process state outside the saved tables (zero at start 0x100E2..0x100F1)
    uint16_t qneg = m ? m->qty_neg : 0;
    U6TerrainCache::State terrain_state = m ? m->terrain : U6TerrainCache::State();
    terrain_state.reset_chunks(); // 149D7 before closing the old CHUNKS handle
    terrain_state.close_chunks();
    terrain_state.invalidate();   // 14A6A, preserving MAP and both caches' bytes
    // [U6 orig] plan 109 S7e (restore): 0x1CFDD re-initialises the links and the free chain only - every object record
    // keeps its flags / location / word / quantity until a block read writes it (an early merge or the odd-ordinal
    // reader can follow a parent into a record a later block overwrites). At the first start there is no old model
    // (the process's tables start zeroed)
    std::vector<uint8_t> old_payload;
    if(m)
    {
        const size_t n = U6ObjList::N - 0x100;
        old_payload.resize(n * 8);                       // flags n, location 3n, word 2n, quantity 2n
        memcpy(&old_payload[0], m->flags + 0x100, n);
        memcpy(&old_payload[n], m->pos + 3 * 0x100, 3 * n);
        memcpy(&old_payload[4 * n], m->objw + 0x100, 2 * n);
        memcpy(&old_payload[6 * n], m->qty + 0x100, 2 * n);
    }
    delete m;
    m = new U6ObjList::Mem();
    if(!old_payload.empty())
    {
        const size_t n = U6ObjList::N - 0x100;
        memcpy(m->flags + 0x100, &old_payload[0], n);
        memcpy(m->pos + 3 * 0x100, &old_payload[n], 3 * n);
        memcpy(m->objw + 0x100, &old_payload[4 * n], 2 * n);
        memcpy(m->qty + 0x100, &old_payload[6 * n], 2 * n);
    }
    // plan 109i-42 §265 (test only): U6_S7E_WINDOW = a 64KB dump of 9E39's segment (dosbox) as every operation's window
    if(getenv("U6_SELFTEST") && getenv("U6_S7E_WINDOW"))
        m->win_fill = s7e_window_fill;
    else
        { m->win_fill = bridge_window_fill; m->win_fill_ctx = this; }   // §268: the last frame's back buffer
    m->qty_neg = qneg;
    m->terrain = terrain_state;
    m->bbc8 = terrain_state.origin_x; m->bbca = terrain_state.origin_y; m->coord_mask = terrain_state.mask;
    m->set_tables(&tf[0], &tf[0x800], &basetile[0]);
    sync_centre();   // plan 109i-41a: 0x14DCA set the centre to the selected actor before the list is built
    uint32 save_pos = objlist->position();
    uint8 raw[0x900];
    objlist->seek(0);
    for(int i = 0; i < 0x900; i++)
        raw[i] = objlist->read1();
    objlist->seek(0x1BFC);                               // [U6 orig] ds:2C55 in the 0x82-byte block from OBJLIST 0x1BF1 (plan 109i-29c)
    view_light = objlist->read1();
    view_special = 0;                                    // [U6 orig] ds:05E8 is not saved; no view is special after a load
    objlist->seek(save_pos);
    for(int i = 0; i < 0x100; i++)
    {
        m->flags[i] = raw[i];
        m->pos[3 * i] = raw[0x100 + 3 * i]; m->pos[3 * i + 1] = raw[0x101 + 3 * i]; m->pos[3 * i + 2] = raw[0x102 + 3 * i];
        m->objw[i] = raw[0x400 + 2 * i] | raw[0x401 + 2 * i] << 8;
        m->qty[i] = raw[0x600 + 2 * i] | raw[0x601 + 2 * i] << 8;
        m->astat[i] = raw[0x800 + i];
    }
    m->level = lz;
    m->insert_actors();
    m->events.clear();
    m->window(*this, lz, ly, lx);
    ModelTerrainSource terrain_source(terrain_map, terrain_chunks, *m);
    m->terrain.map.load(terrain_source, m->level, m->ctr_y, m->ctr_x); // 14E88, fresh globals before CHUNKS.open
    m->terrain.open_chunks();                     // 14E9A: the new file position is zero
    shadow = true;
    if(f4e_pointer_overwritten)
    {
        stop("load: a restore in the same game after an F4e save - 0x149D7 / 0x14A6A read the worktypes through the still overwritten pointer ds:3544 (only a fresh start has a fresh one): not translated");
        return;
    }
    {
        // [U6 orig] plan 109 §462: a save made with the ghost record 0 (the party not aboard - 2C54 != 8E50 - while record 0
        // keeps a skiff / raft word on the map, §458): the load keeps it as it is (0x14EAD puts no roster into it)
        const uint32 sp = objlist->position();
        objlist->seek(0xFF0); const int cnt = objlist->read1();
        objlist->seek(0x1BFB); const int sel = objlist->read1();
        objlist->seek(sp);
        const int t0 = m->objw[0] & 0x3FF;
        // (§470: a ship too; §499: any word but the start record at 0,0,0, the left vehicle's gold 0x58 on 0xE and word 0)
        ghost0 = sel != cnt && t0 != 0 && t0 != 0x58 && (m->flags[0] & 0x18) == 0 && m->Z(0) <= 5
                 && !(m->X(0) == 0 && m->Y(0) == 0 && m->Z(0) == 0);
        if(ghost0 && getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST load: record 0 is the vehicle the party left (word %04x at %d,%d,%d) - kept\n", m->objw[0], m->X(0), m->Y(0), m->Z(0));
    }
    bind_events();
    rear_load_fixup();
    // [U6 orig] plan 109 S7e 3d: the load's reader for odd parent ordinals (0x1C17E-0x1C1B1), and their objects (left
    // unplaced by the native loader) parked; fn_project after the load's update puts them where the model's walk has them
    for(size_t i = 0; i + 4 < m->reader_log.size() && getenv("U6_OBJLIST_TRACE"); i += 5)
        fprintf(stderr, "U6OBJLIST load reader: record %d ordinal %d at %04x -> %d (%s)\n", m->reader_log[i], m->reader_log[i + 1],
                m->reader_log[i + 2], m->reader_log[i + 3], m->reader_log[i + 4] == 0 ? "parent" : m->reader_log[i + 4] == 1 ? "unknown" : "outside the records");
    fn_park_reader_children("load");
    // [U6 orig] plan 107b: 0x14A6A ends with the roster put back into record 0 when ds:2C54 == ds:8E50 (objlist 0x1BFB /
    // 0xFF0), after the update 0x1838C (nuvie's load calls ObjManager::update next)
    aboard_pending = false; aboard_roster.clear();
    if(objlist->get_size() >= 0x1C73)
    {
        objlist->seek(0x1BFB);
        int sel = objlist->read1();
        objlist->seek(0xFF0);
        int n = objlist->read1();
        if(sel == n && n >= 1 && n <= 15)
        {
            objlist->seek(0xFE0);
            for(int i = 0; i < n; i++) aboard_roster.push_back(objlist->read1());
            aboard_pending = true;
        }
        objlist->seek(save_pos);
    }
    // [U6 orig] plan 109i-42-2b-3: the load's block ds:2C4A..2CCB holds the moon state 2CC6..2CC9 (objlist 0x1C6D..0x1C70),
    // then 0x149D7 ends with 0x13305(0): without a time stop (ds:2C6A, objlist 0x1C11) its moon check runs against the
    // hour cache ds:0369, which the load does not touch
    if(objlist->get_size() >= 0x1C73)
    {
        objlist->seek(0x1C6D);
        for(int i = 0; i < 4; i++) moon[i] = objlist->read1();
        objlist->seek(0x1C11);
        int time_stop = objlist->read1();
        objlist->seek(0x1BF4);
        int hour = objlist->read1(), day = objlist->read1();
        objlist->seek(save_pos);
        moon_load_pending = time_stop == 0;
        moon_load_changed = time_stop == 0 && moon_update(day, hour);
    }
    dump("A");
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST init leader %d,%d,%d slots %d %d %d %d records bound %d\n", lx, ly, lz,
                m->slots[0], m->slots[1], m->slots[2], m->slots[3], (int)obj_rec.size());
}

/* model events -> Obj* bindings: 'L' block merged (file ordinal k -> record), 'U' block written out (ordinal k <-
 * record; the Obj* list of the block is kept for the next load), 'D' record freed */
/* plan 109 F4c-1: an object a block read's overwrite deletes must not stand in another block's list (a written-out
 * block's saved object: clearing it would hide its loss) - a typed stop then */
static int u6_qword(Obj *o);
static int u6_objw(Obj *o);

/* [U6 orig] plan 109 §513 PB-4b-5c-3b-2b-2r: Cast's 0x217AF (217AF.c) spends one unit of each reagent by 0x1B8B8(1, t, caster): the
 * first record of type t under the caster (quality 0 asked: any), its count - 1, or 0x1AC65 for the last unit; 033A = 1 for either
 * while the caster's inventory shows (04C0 0x92, roster[04B3]). The same 0x1B8B8 as converse_items' DELETE. The caster's count /
 * quality words are nuvie's own until then (sync_payload copies the type words only; the Cast has just written its book's quality) */
int U6ObjListBridge::cast_reagent(Actor *caster, int t)
{
    if(!shadow) return 0;
    const int par = caster->get_actor_num();
    for(int r = 0x100; r < U6ObjList::N && !cmd_on && txns.empty(); r++) // (inside another operation converse_items stops)
        if(rec_obj[r] && !bound_destroyed(rec_obj[r]) && (m->flags[r] & 0x18) && m->is_desc(par, r))
            m->qty[r] = u6_qword(rec_obj[r]) & 0xFFFF;
    return converse_items(caster, false, t, 0, 1, "cast reagent");
}

/* [U6 orig] plan 109 §370: the conversation's NEW 0x20574 -> 0x1B701(qword, word, npc) and DELETE 0x2056C -> 0x1B8B8(qword,
 * word, npc), qword = (qual << 8 | quant) & 0xFFFF and the full word (0x20555-0x2058A; nothing else in the wrapper). The model
 * decides (a copy first, then live) and nuvie's objects follow its records: a new record becomes a nuvie object in npc's
 * inventory (no stacking, readied as the record is - 0x4C, the Amulet of Submission, unreadies the first neck item, 1B701:25),
 * a changed record's object gets its quantity / readied state, a deleted record's object leaves without usecode. Every record
 * is checked afterwards.
 * plan 109 §372: a deleted record's children survive - 0x1AC65 spills each (U6ObjList.h del) to the deleted record's parent
 * with its location bits (0x10 at the npc, 0x08 in a bag), the child's subtree with it - so Glen's cremation (converse.b 47:
 * DELETE a member's corpse 0x153) leaves the corpse's things in the member's inventory; nuvie's delete_obj took them along. A
 * deleted record inside another deleted one (nuvie's recursive delete) or a spill into a readied slot stays a typed stop. */
int U6ObjListBridge::converse_items(Actor *a, bool add, int word, int qual, int quant, const char *name)
{
    if(!shadow) return 0;
    const char *what = name ? name : add ? "converse NEW" : "converse DELETE";
    char b[220];
    if(cmd_on || !txns.empty()) { snprintf(b, sizeof(b), "%s: inside another operation", what); stop(b); return -1; }
    sync_payload();
    const int par = a->get_actor_num();
    const int qword = ((qual << 8) | (quant & 0xFFFF)) & 0xFFFF, t = word & 0xFFFF;
    struct Rec { int r, w, q, f; };
    auto snap = [&](const U6ObjList::Mem &mm) {
        std::vector<Rec> v; std::vector<char> lv = mm.live_set();
        for(int i = 0x100; i < U6ObjList::N; i++)
            if(lv[i] && mm.objw[i] && (mm.flags[i] & 0x18) && mm.is_desc(par, i)) { Rec e = { i, mm.objw[i], mm.qty[i], mm.flags[i] }; v.push_back(e); }
        return v;
    };
    const std::vector<Rec> before = snap(*m);
    bool nothing = false;   // 0x1B701 making no record (a count of 0): its return value is undefined, NEW ignores it (0x20585)
    {
        std::unique_ptr<U6ObjList::Mem> tc(new U6ObjList::Mem(*m));
        const int u0 = tc->uninit;
        const int rr = add ? tc->add_stack(qword, t, par) : tc->subtract(qword, t, par);
        if(add && rr < 0 && tc->uninit == u0 + 1)
        {
            const std::vector<Rec> aft = snap(*tc);
            bool same = aft.size() == before.size();
            for(size_t k = 0; same && k < aft.size(); k++)
                same = aft[k].r == before[k].r && aft[k].w == before[k].w && aft[k].q == before[k].q && aft[k].f == before[k].f;
            if(same) { nothing = true; tc->uninit = u0; }
        }
        if(tc->pred_fail || tc->ub_events || tc->uninit || tc->hang || tc->free_collide)
            { snprintf(b, sizeof(b), "%s: undefined behaviour in the model (no record / broken order)", what); stop(b); return -1; }
        if(!add)
        {   // a deleted container's children 0x1AC65 spills (they survive): each to the deleted record's parent, its location bits
            const std::vector<Rec> aft = snap(*tc);
            std::set<int> left; for(size_t k = 0; k < aft.size(); k++) left.insert(aft[k].r);
            for(size_t k = 0; k < before.size(); k++)
            {
                const int s = before[k].r;
                if(!left.count(s))
                {
                    for(size_t q = 0; q < before.size(); q++)
                        if(q != k && !left.count(before[q].r) && m->is_desc(s, before[q].r))
                            { snprintf(b, sizeof(b), "%s: a deleted record %d inside the deleted record %d (not translated)", what, before[q].r, s); stop(b); return -1; }
                    continue;
                }
                const int op = m->parent(s);
                if(tc->parent(s) == op) continue;
                if(left.count(op) || tc->parent(s) != m->parent(op) || (tc->flags[s] & 0x18) != (m->flags[op] & 0x18) || (tc->flags[s] & 0x18) == 0x18)
                    { snprintf(b, sizeof(b), "%s: the deletion moves record %d otherwise than a spill (not translated)", what, s); stop(b); return -1; }
            }
        }
    }
    for(size_t k = 0; k < before.size(); k++)
        if(!rec_obj[before[k].r])
            { snprintf(b, sizeof(b), "%s: record %d of the npc has no object (not translated)", what, before[k].r); stop(b); return -1; }
    std::map<int, int> parent0;
    for(size_t k = 0; k < before.size(); k++) parent0[before[k].r] = m->parent(before[k].r);
    auto was_parent = [&](int r) { return parent0[r]; };
    if(add) m->add_stack(qword, t, par); else m->subtract(qword, t, par);
    if(nothing) m->uninit--;                             // (the accepted undefined return value)
    if(model_broken()) { snprintf(b, sizeof(b), "%s: the live model differs from its copy", what); stop(b); return -1; }
    const std::vector<Rec> after = snap(*m);
    std::map<int, Rec> was, now;
    for(size_t k = 0; k < before.size(); k++) was[before[k].r] = before[k];
    for(size_t k = 0; k < after.size(); k++) now[after[k].r] = after[k];
    ObjManager *om = Game::get_game()->get_obj_manager();
    std::vector<int> made, changed, gone, spilled;
    txn_begin(U6OL_COMMAND);
    for(size_t k = 0; k < before.size() && shadow; k++)
    {   // the spills first (out of the container that goes): to the npc or the deleted record's bag, not stacked
        const int r = before[k].r;
        if(!now.count(r) || m->parent(r) == was_parent(r)) continue;
        Obj *o = rec_obj[r];
        const int np = m->parent(r);
        Obj *dest = np == par ? NULL : rec_obj[np];
        if(np != par && !dest) { txn_end(); snprintf(b, sizeof(b), "%s: spill record %d's new parent %d has no object", what, r, np); stop(b); return -1; }
        spilled.push_back(r);
        if(!a->inventory_remove_obj(o, false)) { txn_end(); snprintf(b, sizeof(b), "%s: nuvie could not take spill record %d out", what, r); stop(b); return -1; }
        a->inventory_add_object(o, dest, false);                 // (at the list's head, as 0x1B59D at the chain's)
        if(m->flags[r] & 1) o->status |= OBJ_STATUS_OK_TO_TAKE; else o->status &= ~OBJ_STATUS_OK_TO_TAKE;
        o->set_temporary((m->flags[r] & 0x20) != 0);
        o->status = (o->status & OBJ_STATUS_MASK_SET) | (m->flags[r] & 0x18);   // the live byte's location bits as the record's
    }
    for(size_t k = 0; k < before.size() && shadow; k++)
    {
        const int r = before[k].r;
        Obj *o = rec_obj[r];
        if(!now.count(r))
        {   // deleted: out of the inventory (or its bag) without usecode
            if(o->container && o->container->start())
                { txn_end(); snprintf(b, sizeof(b), "%s: deleted record %d's nuvie container is not empty after the spills", what, r); stop(b); return -1; }
            gone.push_back(r);
            if(o->is_readied()) a->remove_readied_object(o, false);
            a->inventory_remove_obj(o, false);
            unbind_obj(o);
            delete_obj(o);
            continue;
        }
        const Rec &n = now[r];
        if(n.w != before[k].w || n.q != before[k].q || n.f != before[k].f)
        {
            changed.push_back(r);
            if((before[k].f & 0x18) == 0x18 && (n.f & 0x18) != 0x18 && o->is_readied()) a->remove_readied_object(o, false);
            o->obj_n = n.w & 0x3FF; o->frame_n = (n.w >> 10) & 0x3F;
            o->quality = (n.q >> 8) & 0xFF;
            o->qty = om->is_stackable(o) ? (n.q & 0xFFFF) : (n.q & 0xFF);
        }
    }
    for(size_t k = 0; k < after.size() && shadow; k++)
    {
        const int r = after[k].r;
        if(was.count(r)) continue;
        if(!add) { txn_end(); snprintf(b, sizeof(b), "%s: the deletion made record %d", what, r); stop(b); return -1; }
        if(m->parent(r) != par) { txn_end(); snprintf(b, sizeof(b), "%s: a new record %d not directly under the npc (not translated)", what, r); stop(b); return -1; }
        made.push_back(r);
        Obj *o = new Obj();
        o->obj_n = after[k].w & 0x3FF; o->frame_n = (after[k].w >> 10) & 0x3F;
        o->quality = (after[k].q >> 8) & 0xFF;
        o->qty = om->is_stackable(o) ? (after[k].q & 0xFFFF) : (after[k].q & 0xFF);   // nuvie's loader (ObjManager loadObj)
        a->inventory_add_object(o, NULL, false);
        if(after[k].f & 1) o->status |= OBJ_STATUS_OK_TO_TAKE; else o->status &= ~OBJ_STATUS_OK_TO_TAKE;
        if(after[k].f & 0x20) o->set_temporary(true);
        bind(r, o);
        if((after[k].f & 0x18) == 0x18 && !a->add_readied_object(o)) { txn_end(); snprintf(b, sizeof(b), "%s: nuvie could not ready record %d", what, r); stop(b); return -1; }
    }
    txn_end();
    bind_events();
    if(!shadow) return -1;
    for(size_t k = 0; k < after.size(); k++)
    {
        const int r = after[k].r; Obj *o = rec_obj[r];
        if(!o || u6_objw(o) != after[k].w || (o->qty & 0xFF) != (after[k].q & 0xFF) || (o->obj_n != 0x58 && o->quality != ((after[k].q >> 8) & 0xFF))
           || (u6_qword(o) & 0xFFFF) != (after[k].q & 0xFFFF) || ((after[k].f & 0x18) == 0x18) != (o->is_readied() ? true : false)
           || (std::find(spilled.begin(), spilled.end(), r) != spilled.end()      // (§372: a spilled record's place and take bit)
               && ((m->parent(r) == par ? o->get_engine_loc() != OBJ_LOC_INV || o->get_actor_holding_obj() != a : o->get_container_obj() != rec_obj[m->parent(r)])
                   || ((after[k].f & 1) != 0) != ((o->status & OBJ_STATUS_OK_TO_TAKE) != 0))))
        {
            snprintf(b, sizeof(b), "%s: record %d differs after the op (model word %x qty %x flags %x; nuvie %s)", what, r, after[k].w, after[k].q, after[k].f, o ? "object differs" : "none");
            stop(b); return -1;
        }
    }
    if(getenv("U6_OBJLIST_TRACE"))
    {
        std::string sm, sc, sg, ss;
        for(size_t k = 0; k < spilled.size(); k++) { char e[16]; snprintf(e, sizeof(e), " %d", spilled[k]); ss += e; }
        for(size_t k = 0; k < made.size(); k++) { char e[16]; snprintf(e, sizeof(e), " %d", made[k]); sm += e; }
        for(size_t k = 0; k < changed.size(); k++) { char e[16]; snprintf(e, sizeof(e), " %d", changed[k]); sc += e; }
        for(size_t k = 0; k < gone.size(); k++) { char e[16]; snprintf(e, sizeof(e), " %d", gone[k]); sg += e; }
        fprintf(stderr, "U6OBJLIST %s: actor %d word %x qword %x - made%s, changed%s, deleted%s%s%s\n", what, par, t, qword, sm.c_str(), sc.c_str(), sg.c_str(),
                spilled.empty() ? "" : ", spilled", ss.c_str());
    }
    return 1;
}

/* [U6 orig] plan 109 §371: the conversation's GIVE 0x20632 (table cs:0x155C, op - 0x9C = 0x2D): r = 0x19FA2(quality, word,
 * from) - from's first direct child of that type (record word & 0x3FF == word) and quality (the quantity's high byte; a
 * negative signed quality: any; ds:0656 set: unreadied only) - then 0x1B59D(0x10, to, r): r with its contents into to's
 * inventory at the chain's head (the record moves: a whole stack, its identity kept); nothing when there is none (1B59D(-1)).
 * nuvie's own GIVE took one unit and made a new one (even from nothing). The model decides, nuvie's object follows. */
int U6ObjListBridge::converse_give(Actor *from, Actor *to, int word, int qual)
{
    if(!shadow) return 0;
    char b[220];
    if(cmd_on || !txns.empty()) { stop("converse GIVE: inside another operation"); return -1; }
    sync_payload();
    const int pf = from->get_actor_num(), pt = to->get_actor_num();
    const int q = (int16_t)(qual & 0xFFFF);
    int r = -1, moved = -1;
    {
        std::unique_ptr<U6ObjList::Mem> tc(new U6ObjList::Mem(*m));
        r = tc->find_stack(q, word & 0xFFFF, pf);
        if(r >= 0) moved = tc->into_container(0x10, pt, r);
        if(tc->pred_fail || tc->ub_events || tc->uninit || tc->hang)
            { stop("converse GIVE: undefined behaviour in the model"); return -1; }
    }
    if(r < 0 || moved < 0)
    {
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST converse GIVE: %d -> %d word %x quality %d - %s\n", pf, pt, word & 0xFFFF, q, r < 0 ? "none found" : "refused (0x1B59D)");
        return 1;                                        // the original changes nothing
    }
    Obj *o = rec_obj[r];
    if(!o || o->get_actor_holding_obj() != from || o->get_engine_loc() == OBJ_LOC_CONT)
        { snprintf(b, sizeof(b), "converse GIVE: record %d is not an object of the giver's inventory (not translated)", r); stop(b); return -1; }
    m->find_stack(q, word & 0xFFFF, pf);
    if(m->into_container(0x10, pt, r) != r || model_broken())
        { stop("converse GIVE: the live model differs from its copy"); return -1; }
    txn_begin(U6OL_COMMAND);
    if(o->is_readied()) from->remove_readied_object(o, false);
    from->inventory_remove_obj(o, false);
    to->inventory_add_object(o, NULL, false);
    if(m->flags[r] & 1) o->status |= OBJ_STATUS_OK_TO_TAKE; else o->status &= ~OBJ_STATUS_OK_TO_TAKE;
    o->set_temporary((m->flags[r] & 0x20) != 0);
    txn_end();
    bind_events();
    if(!shadow) return -1;
    if(rec_obj[r] != o || o->get_actor_holding_obj() != to || o->is_readied() || (m->flags[r] & 0x18) != 0x10 || m->parent(r) != pt
       || u6_objw(o) != m->objw[r] || (u6_qword(o) & 0xFFFF) != (m->qty[r] & 0xFFFF))
        { snprintf(b, sizeof(b), "converse GIVE: record %d differs after the move", r); stop(b); return -1; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST converse GIVE: record %d (word %x qty %x) from %d to %d\n", r, m->objw[r], m->qty[r], pf, pt);
    return 1;
}

/* [U6 orig] plan 109 §368: the conversation's LEAVE 0x1F048 (1F048.c:30-38) - after the roster pull, while npc r has a first
 * child: 0x1B26F(that child) onto r's square (the subtree moves, 0x18 cleared, at the square's chain head), 0x2F82E (the
 * take flag on it and its contained run); then 0x1B26F(r) on its own square. Done here before Party::remove_actor:
 * nuvie's objects leave the inventory without usecode in the model's order (inventory_drop_all finds none left), each on
 * top of the square's list (the model's head), with OK_TO_TAKE on it and its contents; charges too (the original moves
 * every child). Checked on a copy first; a hazard on r's square (the re-place's 0x1B578) is not translated. False: stopped. */
bool U6ObjListBridge::converse_leave_drop(Actor *a)
{
    if(!shadow) return false;
    if(cmd_on || !txns.empty()) { stop("converse LEAVE: inside another operation"); return false; }
    sync_payload();
    const int r = a->get_actor_num();
    if(r <= 0 || r >= 0x100 || (m->flags[r] & 0x18) != 0 || m->Z(r) > 5 || m->X(r) != a->get_x() || m->Y(r) != a->get_y() || m->Z(r) != a->get_z())
        { stop("converse LEAVE: the member's record is not on its square (not translated)"); return false; }
    const int z = m->Z(r), y = m->Y(r), x = m->X(r);
    std::vector<int> seq;
    {
        std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(*m));
        t->tile_damage = NULL;
        for(int c = t->first_child(r), n = 0; c >= 0 && n < U6ObjList::N; c = t->first_child(r), n++)
        {
            if(t->relocate(c, z, y, x) < 0) { stop("converse LEAVE: the drop's relocation refused in the model"); return false; }
            t->mark_ok(c); seq.push_back(c);
        }
        if(t->first_child(r) >= 0) { stop("converse LEAVE: the drop loop does not end in the model"); return false; }
    }
    // the nuvie objects of those records: the member's own inventory (top level), every one bound
    U6LList *inv = a->get_inventory_list();
    size_t top = 0;
    for(U6Link *l = inv ? inv->start() : NULL; l; l = l->next) top++;
    if(top != seq.size())
    {
        if(getenv("U6_OBJLIST_TRACE"))
        {   // (measurement)
            std::string a1, a2;
            for(size_t k = 0; k < seq.size(); k++) { char e[40]; snprintf(e, sizeof(e), " %d:%x:f%x", seq[k], m->objw[seq[k]], m->flags[seq[k]]); a1 += e; }
            for(U6Link *l = inv ? inv->start() : NULL; l; l = l->next) { Obj *o = (Obj *)l->data; char e[40]; snprintf(e, sizeof(e), " %d:%x", obj_record(o), o->obj_n); a2 += e; }
            fprintf(stderr, "U6OBJLIST converse LEAVE: model children%s; nuvie inventory%s\n", a1.c_str(), a2.c_str());
        }
        stop("converse LEAVE: the member's inventory and the model's children differ (not translated)"); return false;
    }
    std::vector<Obj *> objs;
    for(size_t k = 0; k < seq.size(); k++)
    {
        Obj *o = rec_obj[seq[k]];
        if(!o || o->get_engine_loc() == OBJ_LOC_MAP || o->get_actor_holding_obj() != a)
            { stop("converse LEAVE: a child record has no object in the member's inventory (not translated)"); return false; }
        objs.push_back(o);
    }
    int hr, ht;
    if(search_hazard(r, &hr, &ht)) { stop("converse LEAVE: a hazard on the member's square (the re-place's 0x1B578: not translated)"); return false; }
    ObjManager *om = Game::get_game()->get_obj_manager();
    txn_begin(U6OL_COMMAND);
    for(size_t k = 0; k < seq.size() && shadow; k++)
    {
        if(m->relocate(seq[k], z, y, x) < 0) { txn_end(); stop("converse LEAVE: relocation refused in the model"); return false; }
        m->mark_ok(seq[k]);
        Obj *o = objs[k];
        if(!a->inventory_remove_obj(o, false)) { txn_end(); stop("converse LEAVE: nuvie refused to take a child out"); return false; }
        o->status |= OBJ_STATUS_OK_TO_TAKE;
        std::vector<Obj *> st(1, o);                 // 0x2F82E: its contents too
        while(!st.empty())
        {
            Obj *q = st.back(); st.pop_back();
            for(U6Link *l = q->container ? q->container->start() : NULL; l; l = l->next)
                { Obj *cq = (Obj *)l->data; cq->status |= OBJ_STATUS_OK_TO_TAKE; st.push_back(cq); }
        }
        o->x = x; o->y = y; o->z = z;
        om->add_obj(o, true);                        // on top: the model's chain head (1B26F)
    }
    if(shadow && m->relocate(r, z, y, x) < 0) { txn_end(); stop("converse LEAVE: the member's re-place refused in the model"); return false; }
    txn_end();
    bind_events();
    if(!shadow) return false;
    // the result: each record bound to its object on the square with its payload; the square's object chain = nuvie's list reversed
    for(size_t k = 0; k < seq.size(); k++)
    {
        Obj *o = objs[k]; const int c = seq[k];
        if(rec_obj[c] != o || !o->is_on_map() || o->x != x || o->y != y || o->z != z || (m->flags[c] & 0x18) != 0
           || (m->objw[c] & 0x3FF) != o->obj_n || (m->objw[c] >> 10) != o->frame_n || u6_qword(o) != m->qty[c] || !(m->flags[c] & 1))
        {
            char e[200]; snprintf(e, sizeof(e), "converse LEAVE: record %d differs after the drop (model word %x qty %x flags %x; nuvie type %x frame %d)", c, m->objw[c], m->qty[c], m->flags[c], o->obj_n, o->frame_n);
            stop(e); return false;
        }
    }
    std::vector<int> chain;
    for(int o2 = m->first_at(z, y, x, &tf[0x800], &basetile[0]); o2 >= 0; o2 = m->next_at())
        if(o2 >= 0x100 && m->X(o2) == x && m->Y(o2) == y) chain.push_back(o2);   // (first_at also yields a wide neighbour's record)
    std::vector<int> list;
    U6LList *sq = om->get_obj_list(x, y, z);
    for(U6Link *l = sq ? sq->start() : NULL; l; l = l->next) { const int rr = obj_record((Obj *)l->data); if(rr >= 0x100) list.push_back(rr); }
    std::reverse(list.begin(), list.end());
    if(chain != list)
    {
        if(getenv("U6_OBJLIST_TRACE"))
        {   // (measurement)
            std::string a1, a2;
            for(size_t k = 0; k < chain.size(); k++) { char e[40]; snprintf(e, sizeof(e), " %d(%d,%d)", chain[k], m->X(chain[k]), m->Y(chain[k])); a1 += e; }
            for(size_t k = 0; k < list.size(); k++) { char e[16]; snprintf(e, sizeof(e), " %d", list[k]); a2 += e; }
            fprintf(stderr, "U6OBJLIST converse LEAVE: model chain%s; nuvie list reversed%s\n", a1.c_str(), a2.c_str());
        }
        stop("converse LEAVE: the square's object order differs from the model's chain (not translated)"); return false;
    }
    if(getenv("U6_OBJLIST_TRACE"))
    {
        std::string sl; for(size_t k = 0; k < seq.size(); k++) { char e[16]; snprintf(e, sizeof(e), " %d", seq[k]); sl += e; }
        fprintf(stderr, "U6OBJLIST converse LEAVE: actor %d dropped%s at %d,%d,%d\n", r, sl.c_str(), x, y, z);
    }
    return true;
}

bool U6ObjListBridge::f4c_old_elsewhere(Obj *old, int blk)
{
    for(std::map<int, std::vector<Obj *> >::iterator it = blk_objs.begin(); it != blk_objs.end(); it++)
        if(it->first != blk && std::find(it->second.begin(), it->second.end(), old) != it->second.end())
        {
            char bb[160];
            snprintf(bb, sizeof(bb), "free L: a block read overwrote a record whose object is in written-out block %d's list (not translated)", it->first);
            stop(bb);
            return true;
        }
    return false;
}

static bool fn_list_insert(U6LList *l, Obj *o, const std::vector<Obj *> &order);   // (below)

// [U6 orig] plan 109 §452: the read made record r (live, not cut) of this entry: nuvie's parked object po (in the free-L
// holder since f4a_park) is that entry's - its word / quantity must be the record's; on the map at its square, in the
// model's order there (nuvie's square list is the model's run reversed: the run's head on top); a contained record or a
// differing payload is a typed stop. false: stopped
bool U6ObjListBridge::f4a_unpark_read(Obj *po, int r, int blk, int k)
{
    // [U6 orig] plan 109 §476 / §477: after the death aboard (§458 / §460) the return to the vehicle's block reads a
    // member's old item (0x1BA62's parent: the member's record B relocated just before it) with flags 0x10 - an actor's
    // ordinary unreadied inventory (0x1B701:23 gives an actor parent 0x10, an object parent 8; codex). A contained entry
    // with this object's payload: the object goes to the walk's holder and fn_project places it as the walk has it (its
    // parent's inventory / container in walk order, unmerged - fn_unpark) or keeps it hidden (S7e step B)
    if((m->flags[r] & 0x18) != 0 && u6_objw(po) == m->objw[r] && u6_qword(po) == m->qty[r]
       && (rec_obj[r] == po || obj_record(po) < 0))           // (the third caller binds after this returns)
    {
        if(f4a_holder && po->get_container_obj() == f4a_holder) f4a_holder->container->remove(po);
        f4a_parked.erase(po); f4a_hide.erase(po); f4a_skip_seen.erase(po);
        if(!fn_holder) { fn_holder = new Obj(); fn_holder->make_container(); }
        fn_holder->container->add(po);
        po->set_in_container(fn_holder);
        fn_parked.push_back(std::make_pair(po, r));
        fn_orphans = true;                                   // (fn_project runs: the walk decides)
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST free L: block %d ordinal %d reads the parked object %x:%d into contained record %d (flags %02x parent %d) - to the walk's holder\n",
                    blk, k, po->obj_n, po->frame_n, r, m->flags[r], m->parent(r));
        return shadow;
    }
    if((m->flags[r] & 0x18) != 0 || u6_objw(po) != m->objw[r] || u6_qword(po) != m->qty[r])
    {
        char bb[220];
        snprintf(bb, sizeof(bb), "free L: block %d ordinal %d reads a parked object (word %04x qty %04x) into record %d (flags %02x word %04x qty %04x) that is contained or differs from it (not translated); parent %d type %x bound %d)",
                 blk, k, u6_objw(po), u6_qword(po), r, m->flags[r], m->objw[r], m->qty[r], (m->flags[r] & 0x18) ? m->parent(r) : -1,
                 (m->flags[r] & 0x18) && m->parent(r) >= 0 && m->parent(r) < U6ObjList::N ? m->objw[m->parent(r)] & 0x3FF : 0,
                 (m->flags[r] & 0x18) && m->parent(r) >= 0x100 && m->parent(r) < U6ObjList::N && rec_obj[m->parent(r)] ? 1 : 0);
        stop(bb); return false;
    }
    txn_begin(U6OL_CLEANUP);
    if(f4a_holder && po->get_container_obj() == f4a_holder) f4a_holder->container->remove(po);
    f4a_parked.erase(po); f4a_hide.erase(po); f4a_skip_seen.erase(po);
    const int px = m->X(r), py = m->Y(r), pz = m->Z(r);
    po->x = (uint16)px; po->y = (uint16)py; po->z = (uint8)pz;
    Game::get_game()->get_obj_manager()->add_obj(po, true);   // (eggs and temporaries registered there)
    U6LList *sl = (U6LList *)po->parent;
    if(sl && po->get_engine_loc() == OBJ_LOC_MAP)
    {
        std::vector<Obj *> order;
        int q = m->nxt[U6ObjList::SENTINEL], nq = 0;
        for(; q >= 0 && nq < U6ObjList::N; q = m->nxt[q], nq++)
            if(!(m->flags[q] & 0x18) && m->X(q) == px && m->Y(q) == py && m->Z(q) == pz)
                order.push_back(q == r ? po : rec_obj[q]);
        std::reverse(order.begin(), order.end());
        sl->remove(po);
        fn_list_insert(sl, po, order);
    }
    txn_end();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST free L: block %d ordinal %d reads the parked object %x:%d into live record %d - back on the map at %d,%d,%d\n",
                blk, k, po->obj_n, po->frame_n, r, px, py, pz);
    return shadow;
}

void U6ObjListBridge::bind_events()
{
    for(size_t e = 0; e < m->events.size(); e++)
    {
        const U6ObjList::Event &ev = m->events[e];
        if(getenv("U6_OBJLIST_TRACE") && ev.kind == 'L')
            fprintf(stderr, "U6OBJLIST block %d read: %d of %d records (free %d)\n", ev.blk, (int)ev.recs.size(), ev.total, ev.free0);
        if(getenv("U6_OBJLIST_TRACE") && ev.kind == 'U')
            fprintf(stderr, "U6OBJLIST block %d written out: %d records\n", ev.blk, (int)ev.recs.size());
        if(ev.kind == 'L')
        {
            for(std::set<std::pair<int, int> >::iterator ni = blk_noobj.begin(); ni != blk_noobj.end(); )
                if(ni->first == ev.blk) blk_noobj.erase(ni++); else ++ni;   // (plan 109 §462: read again)
            if(blk_objs[ev.blk].size() > ev.recs.size())
                drop_suffix(ev.blk, ev.recs.size());     // plan 109i-40d1: a path without nuvie's own window step
            std::vector<Obj *> &objs = blk_objs[ev.blk];
            std::vector<std::pair<Obj *, int> > moved;   // (F4c-1: an overwritten object's children, to the new one)
            for(size_t k = 0; k < ev.recs.size(); k++)
            {
                if(!shadow) break;                       // (a stop above: nuvie's own game goes on - nothing more to bind)
                int r = ev.recs[k];
                // (plan 109 §388: or a member record a write-out freed in this update - the read hands it out as any free one)
                const bool was_freed = r < 0x100 && f4c_freed.count(r) != 0;
                if(r < 0x100 && k < objs.size() && objs[k] && (was_freed || std::find(m->f4c_reads.begin(), m->f4c_reads.end(), r) != m->f4c_reads.end()))
                {
                    if(was_freed)
                    {
                        f4c_freed.erase(r);
                        if(getenv("U6_OBJLIST_TRACE"))
                            fprintf(stderr, "U6OBJLIST free L: block %d ordinal %d takes the freed member record %d again (flags %x word %x)\n", ev.blk, (int)k, r, m->flags[r], m->objw[r]);
                        // a contained entry again: representation A goes on (below). A map object (B): f4c_take_actor holds the
                        // member's items as cut records, which they are not here - not translated, stopped before any change
                        // plan 109 §452: with nothing to hold (the member's nuvie inventory empty, no record under r in the
                        // model - the A read left none, the write-out took the record's run) the read makes it representation
                        // B as the first read did (below); anything else stays a typed stop
                        if((m->flags[r] & 0x18) == 0)
                        {
                            Actor *ma = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
                            U6LList *il = ma ? ma->get_inventory_list() : NULL;
                            // (plan 109 §460: or things whose records went out with it - unbound now: f4c_take_actor holds
                            // them as at the first read)
                            bool bound_item = false;
                            for(U6Link *il2 = il ? il->start() : NULL; il2 && !bound_item; il2 = il2->next)
                                if(obj_record((Obj *)il2->data) >= 0) bound_item = true;
                            // [U6 orig] plan 109 §472: the records under r this read put there itself (the block object's
                            // contents, later ordinals of this read: f4c_take_actor makes them the member's inventory, as
                            // a first read does) are no leftover of an earlier state
                            bool own_kids = true;
                            for(int c = m->first_child(r); c >= 0 && own_kids; c = m->next_child(r, c))
                            {
                                size_t ci = k + 1;
                                while(ci < ev.recs.size() && ev.recs[ci] != c) ci++;
                                own_kids = ci < ev.recs.size() && ci < objs.size() && objs[ci] && objs[ci]->get_engine_loc() == OBJ_LOC_CONT
                                           && objs[ci]->get_container_obj() == objs[k];
                            }
                            // [U6 orig] plan 109 §472 / §479: a later read of this update puts entries under r (the Help
                            // aboard a ship: block 26's entries after the member's own - the member's old items, state
                            // 0x10 / 0x18, an actor's ordinary inventory; codex §477) - that read places them (§477's
                            // walk's holder)
                            bool later = !own_kids;
                            for(int c = m->first_child(r); c >= 0 && later; c = m->next_child(r, c))
                            {
                                bool in_later = false;
                                for(size_t e2 = e + 1; e2 < m->events.size() && !in_later; e2++)
                                    if(m->events[e2].kind == 'L' && std::find(m->events[e2].recs.begin(), m->events[e2].recs.end(), c) != m->events[e2].recs.end())
                                        in_later = true;
                                bool ours = false;
                                for(size_t ci = k + 1; ci < ev.recs.size() && !ours; ci++)
                                    if(ev.recs[ci] == c && ci < objs.size() && objs[ci] && objs[ci]->get_engine_loc() == OBJ_LOC_CONT && objs[ci]->get_container_obj() == objs[k])
                                        ours = true;
                                later = in_later || ours;
                            }
                            if(!ma || bound_item || (m->first_child(r) >= 0 && !own_kids && !later))
                            {
                                char bb[200];
                                snprintf(bb, sizeof(bb), "free L: block %d ordinal %d takes the freed member record %d as a map object while the member holds things (after its contained state: not translated; bound item %d, model child %d)", ev.blk, (int)k, r, (int)bound_item, m->first_child(r));
                                stop(bb); continue;
                            }
                        }
                    }
                    // [U6 orig] plan 109 F4c-1: the block read took party member r's cut actor record as this ordinal
                    // (0x1C098 writes the entry's flags / location / word / quantity) - the member becomes the object
                    if((m->flags[r] & 0x18) != 0)
                    {
                        // [U6 orig] plan 109 F4c-1 (A): the record is an item inside its parent now (flags 8): 2AB7A's
                        // containment gate skips its turns (2AB7A:57), the renderer does not draw it, the parent's content
                        // walk lists it (19D00:9); 13305 still processes it by number (its standing hazard from the
                        // record's bytes) - the block's object stays in its container, unbound; nuvie's actor stays hidden
                        { std::vector<int>::iterator fi = std::find(m->f4c_reads.begin(), m->f4c_reads.end(), r); if(fi != m->f4c_reads.end()) m->f4c_reads.erase(fi); }
                        f4c_contained[r] = objs[k];
                        f4c_a_state[r] = (m->parent(r) & 0xFFFF) | ((m->flags[r] & 0x18) << 16);
                        if(getenv("U6_OBJLIST_TRACE"))
                            fprintf(stderr, "U6OBJLIST free L: block %d ordinal %d took party member record %d as a contained object (flags %x parent %d word %x)\n",
                                    ev.blk, (int)k, r, m->flags[r], m->parent(r), m->objw[r]);
                        continue;
                    }
                    { std::vector<int>::iterator fi = std::find(m->f4c_reads.begin(), m->f4c_reads.end(), r); if(fi != m->f4c_reads.end()) m->f4c_reads.erase(fi); }
                    Obj *ob = objs[k];                       // (objs can be blk_objs[ev.blk] itself: taken before its slot is cleared)
                    if(ghost_hull_obj(ob))                   // plan 109 §471 (codex): the hull object would be consumed
                        { stop("vehicle: a read takes a party member's record with the ghost ship's hull object (not translated)"); continue; }
                    { std::vector<Obj *> &bv = blk_objs[ev.blk]; for(size_t q = 0; q < bv.size(); q++) if(bv[q] == ob) bv[q] = NULL; }
                    f4c_take_actor(ob, r, m->Z(r), m->Y(r), m->X(r), m->objw[r]);
                    if(!shadow) continue;
                    moved.insert(moved.end(), f4c_kids_out.begin(), f4c_kids_out.end());   // (checked after the read)
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST free L: block %d ordinal %d took party member record %d (word %x)\n", ev.blk, (int)k, r, m->objw[r]);
                    continue;
                }
                if(k >= objs.size() || r < 0x100)
                {
                    char bb[160];
                    snprintf(bb, sizeof(bb), "block load: record without an object (block %d ordinal %d of %d, %d objects, record %d)", ev.blk, (int)k, (int)ev.recs.size(), (int)objs.size(), r);
                    stop(bb); continue;
                }
                if(rec_obj[r] && objs[k] != rec_obj[r] && free_link_live() && !f4a_parked.count(rec_obj[r]))
                {
                    // [U6 orig] plan 109 F4c-1: the read writes a record that is still bound - L's created object, or an
                    // earlier ordinal of this read (the free chain passes L again): that object has no record any more
                    Obj *old = rec_obj[r];
                    // [U6 orig] plan 109 F4c-1: the old object's children keep r as their parent word - they are the new
                    // object's now (a later ordinal that reuses a child's record replaces that child in its turn)
                    std::vector<Obj *> kids;
                    for(U6Link *kl = old->container ? old->container->start() : NULL; kl; kl = kl->next) kids.push_back((Obj *)kl->data);
                    // (plan 109 §460, codex: the incoming object can be a parked one - another record's: a stop before any
                    // change; an unbound one is made live by the read's last ordinal into r, after the overwrite below)
                    if(objs[k] && f4a_parked.count(objs[k]) && obj_record(objs[k]) >= 0 && obj_record(objs[k]) != r)
                    {
                        char bb[200];
                        snprintf(bb, sizeof(bb), "free L: block %d ordinal %d overwrites record %d with the object parked for record %d (not translated)", ev.blk, (int)k, r, obj_record(objs[k]));
                        stop(bb); continue;
                    }
                    if(f4c_old_elsewhere(old, ev.blk)) continue;
                    if(ghost_hull_obj(old))                  // plan 109 §471 (codex): actor 0's body list would dangle
                        { stop("vehicle: a read overwrites the ghost ship's hull record (its object would be deleted: not translated)"); continue; }
                    { std::vector<Obj *> &bv = blk_objs[ev.blk]; for(size_t q = 0; q < bv.size(); q++) if(bv[q] == old) bv[q] = NULL; }
                    for(size_t q = 0; q < moved.size(); q++) if(moved[q].first == old) moved[q].first = NULL;   // (deleted below)
                    const bool in_parked = f4a_parked.count(objs[k]) != 0;
                    bind(r, objs[k]);
                    txn_begin(U6OL_CLEANUP);
                    if(!kids.empty() && !objs[k]->container) objs[k]->make_container();
                    for(size_t q = 0; q < kids.size(); q++)
                        { old->container->remove(kids[q]); objs[k]->container->add(kids[q]); kids[q]->set_in_container(objs[k]); moved.push_back(std::make_pair(kids[q], r)); }
                    if(old->obj_n == OBJ_U6_EGG) Game::get_game()->get_egg_manager()->remove_egg(old);
                    if(old->status & OBJ_STATUS_TEMPORARY) Game::get_game()->get_obj_manager()->temp_obj_list_remove(old);
                    Game::get_game()->get_obj_manager()->unlink_from_engine(old, false);
                    f4a_hide.erase(old); f4a_skip_seen.erase(old);
                    delete_obj(old);
                    txn_end();
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST free L: block %d ordinal %d overwrote bound record %d; its old object deleted\n", ev.blk, (int)k, r);
                    if(in_parked)
                    {
                        bool last = true;
                        for(size_t k2 = k + 1; k2 < ev.recs.size() && last; k2++) if(ev.recs[k2] == r) last = false;
                        if(last && (m->dropped.empty() || !m->dropped[r]))
                            f4a_unpark_read(objs[k], r, ev.blk, (int)k);
                    }
                    continue;
                }
                if(rec_obj[r] && f4a_parked.count(rec_obj[r]) && objs[k] != rec_obj[r])
                {
                    // [U6 orig] plan 109 F4a-1d: the block read took a cut object record (held since the cut) - its old
                    // object is gone in the original: the block's object first, then the held one deleted (its children
                    // stay held: they keep its number as their parent, cut)
                    Obj *old = rec_obj[r];
                    if(f4c_old_elsewhere(old, ev.blk)) continue;
                    if(ghost_hull_obj(old))                  // plan 109 §471 (codex): actor 0's body list would dangle
                        { stop("vehicle: a read overwrites the ghost ship's hull record (its object would be deleted: not translated)"); continue; }
                    { std::vector<Obj *> &bv = blk_objs[ev.blk]; for(size_t q = 0; q < bv.size(); q++) if(bv[q] == old) bv[q] = NULL; }
                    for(size_t q = 0; q < moved.size(); q++) if(moved[q].first == old) moved[q].first = NULL;   // (deleted below)
                    bind(r, objs[k]);
                    txn_begin(U6OL_CLEANUP);
                    std::vector<Obj *> kids;
                    for(U6Link *kl = old->container ? old->container->start() : NULL; kl; kl = kl->next) kids.push_back((Obj *)kl->data);
                    for(size_t q = 0; q < kids.size(); q++)
                        { old->container->remove(kids[q]); f4a_holder->container->add(kids[q]); kids[q]->set_in_container(f4a_holder); f4a_parked.insert(kids[q]); }
                    Game::get_game()->get_obj_manager()->unlink_from_engine(old, false);
                    f4a_parked.erase(old); f4a_hide.erase(old); f4a_skip_seen.erase(old);
                    delete_obj(old);
                    txn_end();
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST free L: block %d ordinal %d took cut object record %d; its old object deleted\n", ev.blk, (int)k, r);
                    {   // plan 109 §452: the incoming object can be parked too - the read's last ordinal into r makes it live
                        bool last = true;
                        for(size_t k2 = k + 1; k2 < ev.recs.size() && last; k2++) if(ev.recs[k2] == r) last = false;
                        if(last && f4a_parked.count(objs[k]) && (m->dropped.empty() || !m->dropped[r]))
                            f4a_unpark_read(objs[k], r, ev.blk, (int)k);
                    }
                    continue;
                }
                // [U6 orig] plan 109 §452: the read makes a new object of this entry; nuvie's block list still holds a cut
                // record's object parked in the free-L holder (nuvie did not reload the block) - one object for two records
                // (the cut one keeps its own in the original): not translated
                if(objs[k] && f4a_parked.count(objs[k]) && obj_record(objs[k]) >= 0 && obj_record(objs[k]) != r)
                {
                    char bb[200];
                    snprintf(bb, sizeof(bb), "free L: block %d ordinal %d reads into record %d the object parked for cut record %d (not translated)", ev.blk, (int)k, r, obj_record(objs[k]));
                    stop(bb); continue;
                }
                // [U6 orig] plan 109 §452: a parked object that lost its record (a later read took the cut record) is this
                // entry's nuvie object again when this is the read's last ordinal into r (the free chain can hand r out
                // several times: an earlier one's object is overwritten - the branches above delete it then)
                bool last_into_r = true;
                for(size_t k2 = k + 1; k2 < ev.recs.size() && last_into_r; k2++) if(ev.recs[k2] == r) last_into_r = false;
                if(objs[k] && last_into_r && f4a_parked.count(objs[k]) && obj_record(objs[k]) < 0 && (m->dropped.empty() || !m->dropped[r]))
                    if(!f4a_unpark_read(objs[k], r, ev.blk, (int)k)) continue;
                rec_obj[r] = objs[k];
                if(objs[k]) obj_rec[objs[k]] = r;
                // plan 109 S7e 3b: a parked object (S7e) keeps its parking under its new record number
                for(size_t q = 0; objs[k] && q < fn_parked.size(); q++)
                    if(fn_parked[q].first == objs[k]) fn_parked[q].second = r;
                // plan 109i-42 §70: a back record (0x1AF) whose object no rider owns is nobody's
                if(objs[k] && (m->objw[r] & 0x3FF) == 0x1AF && !objs[k]->is_actor_obj()) orphan_backs.insert(r);
            }
            // plan 109 F4c-1: a moved child still bound must be in the model what nuvie shows - its record contained
            // in the new object's; else (its record a map object or another's child, not rewritten by this read) a stop
            // (0x19D00 / 0x19D59: the parent's content walk must reach it too, else the original hides it - not translated)
            for(size_t q = 0; shadow && q < moved.size(); q++)
            {
                if(!moved[q].first) continue;            // (replaced by a later ordinal: deleted)
                const int cr = obj_record(moved[q].first), p = moved[q].second;
                bool reach = false;
                for(int c = m->first_child(p); c >= 0 && !reach; c = m->next_child(p, c)) reach = (c == cr);
                // (under an actor record only state 8 - unreadied inventory - is what nuvie holds)
                if(cr < 0 || (m->flags[cr] & 0x18) == 0 || (p < 0x100 && (m->flags[cr] & 0x18) != 8) || m->parent(cr) != p || !reach)
                {
                    char bb[200];
                    snprintf(bb, sizeof(bb), "free L: an overwritten object's child record %d is not its new object's (flags %x parent %d, new %d, reached %d: not translated)",
                             cr, cr >= 0 ? m->flags[cr] : 0, cr >= 0 ? m->parent(cr) : -1, p, (int)reach);
                    stop(bb);
                }
                else if(getenv("U6_OBJLIST_TRACE"))
                    fprintf(stderr, "U6OBJLIST free L: child record %d stays under the overwritten record %d's new owner\n", cr, p);
            }
            // plan 108: the block is resident now - its objects are bound; the list would keep pointers nuvie may free
            // later (a new object at a freed address then looks like a written-out block's object)
            blk_objs.erase(ev.blk);
        }
        else if(ev.kind == 'U')
        {
            for(std::set<std::pair<int, int> >::iterator ni = blk_noobj.begin(); ni != blk_noobj.end(); )
                if(ni->first == ev.blk) blk_noobj.erase(ni++); else ++ni;
            std::vector<Obj *> objs;
            for(size_t k = 0; k < ev.recs.size(); k++)
            {
                int r = ev.recs[k];
                Obj *o = (r >= 0 && r < U6ObjList::N) ? rec_obj[r] : NULL;
                // [U6 orig] plan 109 §388 (F4c-1 A): 0x1BD48 writes every contained record after the block's map record,
                // whatever its number - a member's record that is such an item goes out as that item (0x1BA62: word 0,
                // onto the object free chain). The block's object is the one nuvie kept in the container; the state ends
                // [U6 orig] plan 109 §460: a member's actor record written out with a run (an aboard member's record after a
                // corpse record that has record 0's bits - 0x1BD48 writes every contained record after the map record): freed
                // onto the object free chain as any - the read that takes it again goes as §388's (f4c_freed)
                // [U6 orig] plan 109 §470 (codex): the ghost record 0 written out - not translated; a ghost ship's hull record
                // written out is checked after this update's reads (a save writes the window out and reads it back)
                if(ghost0 && r == 0)
                    stop("vehicle: the ghost record 0 written out by a window update (plan 107d: not translated)");
                if(ghost0 && o && (m->objw[0] & 0x3FF) == 0x19C)
                {
                    std::list<Obj *> *hl = Game::get_game()->get_actor_manager()->get_actor(0)->get_surrounding_obj_list();
                    if(hl && std::find(hl->begin(), hl->end(), o) != hl->end())
                        ghost_hull_out = true;
                }
                if(r >= 1 && r < 0x100 && !f4c_contained.count(r) && ghost0
                   && Game::get_game()->get_party()->contains_actor(Game::get_game()->get_actor_manager()->get_actor((uint8)r)))
                {
                    // (scoped to the raise aboard, §458 / §460: in the F4c scenes the members' records written out with the
                    // switch's run are the F4c-1 cut actor records the model tracks itself - f4c_reads, §465)
                    f4c_freed.insert(r);
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST free L: block %d written out with the actor record %d (ordinal %d, flags %02x parent %d word %04x)\n", ev.blk, r, (int)k, m->flags[r], m->parent(r), m->objw[r]);
                }
                if(r >= 1 && r < 0x100 && f4c_contained.count(r))
                {
                    o = f4c_contained[r];
                    f4c_contained.erase(r); f4c_a_state.erase(r); f4c_freed.insert(r);
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST free L: block %d written out with the member record %d (its object back in the block's list, ordinal %d)\n", ev.blk, r, (int)k);
                }
                // [U6 orig] plan 109 §400 (representation C): 0x1BD48 writes the corpse record of a contained member record
                // with the map record before it, 0x1BA62 looks its parent's ordinal up backwards - not translated
                if(f4c_corpse.count(r))
                    stop("free L: the block with the corpse record of a contained member record is written out (0x1BD48 / 0x1BA62's parent ordinal: not translated)");
                // [U6 orig] plan 109 §455: a dead split slime's record left linked with word 0 (§448) - 0x1BD48 writes it as a
                // contained entry of word 0 after the map record before it (0x1BA62's parent from its position word): not translated
                bool noobj_word0 = false;
                if(f4c_unlinked0.count(r))
                {
                    noobj_word0 = true;
                    // [U6 orig] plan 109 §460: 0x1BD48 writes the linked word-0 record as an entry of word 0 (0x1BA62 keeps a
                    // parent < 0x100 as an inventory's) and frees it - nuvie has no object for it: an empty place in the
                    // block's list (its re-read is decided there)
                    f4c_unlinked0.erase(r);
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST free L: block %d written out with the linked word-0 record %d (ordinal %d, flags %02x parent %d) - no object\n", ev.blk, r, (int)k, m->flags[r], m->parent(r));
                }
                // plan 109 S7e 3e: a parked object written out waits (record -1) until its block is read again ('L')
                for(size_t q = 0; o && q < fn_parked.size(); q++)
                    if(fn_parked[q].first == o) fn_parked[q].second = -1;
                // [U6 orig] plan 109 S4b(c): the old vehicle record 0x274B5(1) made in a switch has no nuvie object yet -
                // its place in the written-out block is noted for the old skiff / raft object nuvie makes at the end
                if(!o && gather_made && r == *gather_made)
                {
                    veh_left_blk = ev.blk; veh_left_k = (int)k;
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST vehicle switch: the old vehicle record %d written out with block %d (ordinal %d)\n", r, ev.blk, (int)k);
                }
                // plan 109 §462: an entry nuvie has no object for (a linked word-0 record, a member's actor record): the save
                // keeps the model's written bytes for it
                if(!o && ((r >= 1 && r < 0x100 && f4c_freed.count(r)) || noobj_word0))
                    blk_noobj.insert(std::make_pair(ev.blk, (int)k));
                objs.push_back(o);
                if(o) obj_rec.erase(o);
                if(r >= 0 && r < U6ObjList::N) rec_obj[r] = NULL;
                orphan_backs.erase(r);
            }
            blk_objs[ev.blk] = objs;
        }
        else if(ev.kind == 'D')
        {
            int r = ev.recs[0];
            if(f4c_corpse.count(r))                      // plan 109 §400
                stop("free L: the corpse record of a contained member record is deleted (not translated)");
            if(r >= 0 && r < 0x100) model_del_actors.push_back(r);
            int t = ev.recs.size() > 1 ? ev.recs[1] : 0;
            bool body = r >= 0x100 && (t == 0x19B || t == 0x1A9 || t == 0x19D || t > 0x1A9);   // large-body parts
            if(body && orphan_backs.erase(r))
                body = false;                            // plan 109i-42 §62: a back nobody rides (an object of its own)
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST model deleted record %d type %x flags %x at %d,%d,%d%s%s\n", r, t, m->flags[r], m->X(r), m->Y(r), m->Z(r), body ? " (body)" : "", rec_obj[r] ? "" : " (no object bound)");
            if(r >= 0 && r < U6ObjList::N && rec_obj[r])
            {
                if(!body) model_del_objs.push_back(rec_obj[r]);   // (nuvie's U6Actor::clear deletes the bodies)
                else model_del_bodies.push_back(rec_obj[r]);
                destroyed_bound.erase(rec_obj[r]);
                obj_rec.erase(rec_obj[r]); rec_obj[r] = NULL;
            }
        }
    }
    // [U6 orig] plan 109 §388: a freed member record no read took again - its word is 0 now: the by-number loops (0x13305,
    // 0x2AB7A, 0x12023) pass the slot while the member stays in the roster. Not translated: a typed stop
    // (plan 109 §467: not while the Help aboard's level-0xF window waits for the castle's read - teleport_wrapper checks)
    if(shadow && !f4c_freed.empty() && !freed_defer)
    {
        char fb[160];
        snprintf(fb, sizeof(fb), "free L: the member record %d was written out with its block and stays free (word 0: not translated)", *f4c_freed.begin());
        f4c_freed.clear();
        stop(fb);
    }
    bool read = false;
    for(size_t e = 0; e < m->events.size(); e++)
        if(m->events[e].kind == 'L') read = true;
    m->events.clear();
    if((ghost_hull_out || ghost_hull_pending) && shadow)
    {
        // [U6 orig] plan 109 §470 / §471: a ghost ship's hull block written out. Its objects stay on nuvie's map unbound
        // (blk_objs) in actor 0's body list while the block is out (§471: the arrest's jail window); once every one is
        // bound again (the save's re-read, a later read) the body list must be the model's hull picks; some: not translated
        ghost_hull_out = false;
        Actor *v = Game::get_game()->get_actor_manager()->get_actor(0);
        std::list<Obj *> *hl = v ? v->get_surrounding_obj_list() : NULL;
        int bound = 0, n = 0;
        for(std::list<Obj *>::iterator k = hl ? hl->begin() : std::list<Obj *>::iterator(); hl && k != hl->end(); ++k, n++)
            if(obj_record(*k) >= 0x100) bound++;
        for(std::list<Obj *>::iterator k = hl ? hl->begin() : std::list<Obj *>::iterator(); hl && k != hl->end() && shadow; ++k)
            if(obj_record(*k) < 0 && !(*k)->is_on_map())     // (codex: consumed or moved, not waiting on its square)
                stop("vehicle: the ghost ship's written-out hull object left the map (not translated)");
        if(!shadow) {}
        else if(n > 0 && bound == 0)
        {
            if(!ghost_hull_pending && getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST vehicle: the ghost ship's hull block written out - %d part(s) wait unbound\n", n);
            ghost_hull_pending = true;
        }
        else
        {
            ghost_hull_pending = false;
            std::vector<int> picks = ship_picks_here();
            std::set<Obj *> want, now;
            for(size_t i = 0; i < picks.size(); i++) want.insert(record_obj(picks[i]));
            if(hl) now.insert(hl->begin(), hl->end());
            if(want.count(NULL) || want != now || (hl ? hl->size() : 0) != picks.size())
                stop("vehicle: a ghost ship's hull records read back not as its parts (plan 107d: not translated)");
            else if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST vehicle: the ghost ship's hull block read back - %d part(s) bound again\n", (int)picks.size());
        }
    }
    if(read)
        fn_view_scan("block read");
}

/* [U6 orig] plan 109i-42 §258 (S7e step B): the walk's view applied to nuvie's objects. A hidden record's object leaves its
 * actor's inventory (readied ones unreadied without usecode, a lit torch's light taken off: 0x13305 finds torches by the
 * same walk) or its container through the raw lists (no bridge hook, no stacking, no model change) and waits in fn_holder;
 * a parked record the walk reaches again goes back to its model parent (an actor: readied when its flags are 0x18; a
 * container: the parent record's bound object), before its next reached sibling. The actors touched rebuild their slots
 * from the list (0x1DA30). Deferred inside a command or a transaction. */
static const uint8 FN_TORCH_LIGHT = 3;   // TORCH_LIGHT_LEVEL (U6UseCode.h)

static bool fn_list_insert(U6LList *l, Obj *o, const std::vector<Obj *> &order)
{
    // before the first object that follows o in the walk and is already in the list; else at the end
    size_t i = 0;
    while(i < order.size() && order[i] != o) i++;
    for(size_t j = i + 1; j < order.size(); j++)
    {
        uint32 pos = 0;
        for(U6Link *k = l->start(); k != NULL; k = k->next, pos++)
            if(k->data == order[j])
            {
                if(!l->addAtPos(pos, o)) return false;
                // U6LList::addAtPos (U6LList.cpp:126-130) leaves the next link's prev on the old one inside the list
                for(U6Link *n = l->start(); n != NULL; n = n->next)
                    if(n->data == o) { if(n->next) n->next->prev = n; break; }
                return true;
            }
    }
    return l->add(o);
}

/* plan 109 §471: o is in the ghost ship's (actor 0's) body list */
bool U6ObjListBridge::ghost_hull_obj(Obj *o) const
{
    if(!ghost0 || !o) return false;
    std::list<Obj *> *hl = Game::get_game()->get_actor_manager()->get_actor(0)->get_surrounding_obj_list();
    return hl && std::find(hl->begin(), hl->end(), o) != hl->end();
}

bool U6ObjListBridge::fn_is_parked(Obj *o) const
{
    for(size_t i = 0; i < fn_parked.size(); i++)
        if(fn_parked[i].first == o) return true;
    return false;
}

bool U6ObjListBridge::fn_park(Obj *o, int r, std::vector<Actor *> &touched)
{
    const uint8 loc = o->get_engine_loc();
    if(loc == OBJ_LOC_INV || loc == OBJ_LOC_READIED)
    {
        Actor *a = o->get_actor_holding_obj();
        if(!a) return false;
        if(o->is_readied())
            a->remove_readied_object(o, false);
        if(!a->get_inventory_list()->remove(o)) return false;
        if(o->status & OBJ_STATUS_LIT) a->subtract_light(FN_TORCH_LIGHT);
        touched.push_back(a);
    }
    else if(loc == OBJ_LOC_CONT)
    {
        Obj *c = o->get_container_obj();
        if(!c || !c->container || !c->container->remove(o)) return false;
    }
    else
        return false;
    if(!fn_holder)
    {
        fn_holder = new Obj();
        fn_holder->make_container();
    }
    fn_holder->container->add(o);
    o->set_in_container(fn_holder);
    fn_parked.push_back(std::make_pair(o, r));
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST fn view: record %d parked (type %x)\n", r, o->obj_n);
    return true;
}

bool U6ObjListBridge::fn_unpark(Obj *o, int r, std::vector<Actor *> &touched)
{
    if(!m || !fn_holder || r < 0x100 || r >= U6ObjList::N || m->objw[r] == 0 || (m->flags[r] & 0x18) == 0)
        return false;
    const int p = m->parent(r);
    if(p < 0 || p >= U6ObjList::N || (p >= 0x100 && (!rec_obj[p] || !rec_obj[p]->container)))
        return false;                                           // checked before the walk (a parent with no object waits)
    std::vector<Obj *> order;                                   // p's walk as nuvie objects
    {
        const int saved = m->dat0656; m->dat0656 = 0; int n = 0;
        for(int c = m->first_child(p); c >= 0 && n <= U6ObjList::N; c = m->next_child(p, c), n++)
            order.push_back(c >= 0x100 ? rec_obj[c] : NULL);
        m->dat0656 = saved;
    }
    if(p >= 0 && p < 0x100)
    {
        Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)p);
        if(!a || !a->get_inventory_list()) return false;
        fn_holder->container->remove(o);
        fn_list_insert(a->get_inventory_list(), o, order);
        o->set_in_inventory();
        o->parent = (void *)a;
        if((m->flags[r] & 0x18) == 0x18) o->readied();
        if(o->status & OBJ_STATUS_LIT) a->add_light(FN_TORCH_LIGHT);
        touched.push_back(a);
    }
    else if(p >= 0x100 && p < U6ObjList::N && rec_obj[p] && rec_obj[p]->container)
    {
        fn_holder->container->remove(o);
        fn_list_insert(rec_obj[p]->container, o, order);
        o->set_in_container(rec_obj[p]);
    }
    else
        return false;                                           // the parent has no object (a freed record): it waits
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST fn view: record %d back under %d\n", r, p);
    return true;
}

/* [U6 orig] plan 109 S7e 3d / 3e: the children whose parent word the reader took from the buffer (odd ordinals) - their
 * objects (unplaced by a load, or under their old container after a window move's re-read) are parked; fn_project then
 * puts them where the model's walk has them */
void U6ObjListBridge::fn_park_reader_children(const char *where)
{
    std::vector<Actor *> touched;
    for(size_t i = 0; i + 4 < m->reader_log.size(); i += 5)
    {
        int r = m->reader_log[i];
        Obj *o = (r >= 0x100 && r < U6ObjList::N) ? rec_obj[r] : NULL;
        if(!o || fn_is_parked(o) || m->reader_log[i + 4] != 0)
            continue;
        if(o->get_engine_loc() == OBJ_LOC_CONT && o->get_container_obj() == NULL)
        {
            if(!fn_holder) { fn_holder = new Obj(); fn_holder->make_container(); }
            fn_holder->container->add(o);
            o->set_in_container(fn_holder);
            fn_parked.push_back(std::make_pair(o, r));
        }
        else if(!fn_park(o, r, touched))
            { stop("fn view: an odd ordinal's object cannot be parked"); return; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST fn view: record %d parked (an odd ordinal's object, type %x, %s)\n", r, o->obj_n, where);
    }
    m->reader_log.clear();
    for(size_t i = 0; i < touched.size(); i++) touched[i]->rebuild_readied_slots();
}

void U6ObjListBridge::fn_project(const char *where)
{
    if(!shadow || (!fn_orphans && fn_parked.empty()) || cmd_on || !txns.empty())
        return;
    fn_view_scan(where);
    if(!shadow) return;
    std::vector<Actor *> touched;
    for(size_t i = 0; i < fn_parked.size(); )                    // back first: a record the walk reaches again
    {
        Obj *o = fn_parked[i].first; const int r = fn_parked[i].second;
        if(r < 0) { i++; continue; }                     // plan 109 S7e 3e: its block is written out (waits for 'L')
        const bool hidden = std::binary_search(fn_hidden.begin(), fn_hidden.end(), r);
        if(rec_obj[r] != o) { stop("fn view: a parked object lost its record"); return; }
        if(!hidden && fn_unpark(o, r, touched)) { fn_parked.erase(fn_parked.begin() + i); continue; }
        i++;
    }
    for(size_t i = 0; i < fn_hidden.size(); i++)
    {
        const int r = fn_hidden[i]; Obj *o = rec_obj[r];
        if(!o || fn_is_parked(o)) continue;
        if(!fn_park(o, r, touched)) { stop("fn view: a hidden record's object cannot be parked"); return; }
    }
    for(size_t i = 0; i < touched.size(); i++)
    {
        bool dup = false;
        for(size_t j = 0; j < i && !dup; j++) dup = touched[j] == touched[i];
        if(!dup) touched[i]->rebuild_readied_slots();
    }
    verify();
}

void U6ObjListBridge::fn_release(bool restore)
{
    if(fn_releasing || fn_parked.empty())
        return;
    fn_releasing = true;                                         // a deletion's hook may stop() (and come back here)
    std::vector<std::pair<Obj *, int> > work;
    work.swap(fn_parked);
    std::vector<Actor *> touched;
    for(size_t i = 0; i < work.size(); i++)                      // the parking order: siblings go back in their order
    {
        Obj *o = work[i].first; const int r = work[i].second;
        if(restore && m && fn_unpark(o, r, touched))             // the model's parent, as the walk would have it
            continue;
        if(fn_holder) fn_holder->container->remove(o);
        if(r >= 0 && r < U6ObjList::N && rec_obj[r] == o) rec_obj[r] = NULL;
        obj_rec.erase(o);
        o->set_noloc();
        delete_obj(o);                                           // a reload (or a parent with no object): nuvie's world has no place for it
    }
    for(size_t i = 0; i < touched.size(); i++) touched[i]->rebuild_readied_slots();
    fn_releasing = false;
}

bool U6ObjListBridge::fn_desc_run(int p, bool from_first, std::vector<Obj *> &run)
{
    run.clear();
    if(!shadow || p < 0 || p >= U6ObjList::N || !fn_is_irregular(p))
        return false;
    int c = from_first ? m->first_child(p) : m->nxt[p];
    for(int g = 0; c >= 0 && (m->flags[c] & 0x18) != 0 && m->is_desc(p, c) && g <= U6ObjList::N; c = m->nxt[c], g++)
    {
        Obj *o = c >= 0x100 ? rec_obj[c] : NULL;
        if(!o || fn_is_parked(o))
            { stop("fn view: a record of a descendant run has no object in nuvie's lists"); run.clear(); return false; }
        run.push_back(o);
    }
    return true;
}

bool U6ObjListBridge::fn_scope_irregular(Actor *a, U6LList *scope)
{
    if(!shadow || fn_irregular.empty())
        return false;
    if(a && (scope == NULL || scope == a->get_inventory_list()) && fn_is_irregular(a->get_actor_num()))
        return true;
    for(size_t i = 0; i < fn_irregular.size(); i++)
    {
        const int p = fn_irregular[i];
        if(p >= 0x100 && rec_obj[p] && rec_obj[p]->container == scope)
            return true;
    }
    return false;
}

int U6ObjListBridge::fn_scope_record(Actor *a, U6LList *scope)
{
    if(a && (scope == NULL || scope == a->get_inventory_list()))
        return a->get_actor_num();
    for(size_t i = 0; i < fn_irregular.size(); i++)
        if(fn_irregular[i] >= 0x100 && rec_obj[fn_irregular[i]] && rec_obj[fn_irregular[i]]->container == scope)
            return fn_irregular[i];
    return -1;
}

static int u6_qword(Obj *o);
// plan 109i-42 §265 (test only): the whole window known, from the dump file
void s7e_window_fill(U6ObjList::Mem &x, void *)
{
    static std::vector<uint8_t> img;
    if(img.empty())
    {
        FILE *f = fopen(getenv("U6_S7E_WINDOW"), "rb");
        if(!f) return;
        img.resize(0x10000);
        if(fread(&img[0], 1, 0x10000, f) != 0x10000) img.clear();
        fclose(f);
    }
    for(int o = 0; o < 0x10000 && !img.empty(); o++) x.wset(o, img[o]);
}

/* [U6 orig] plan 109i-42 §268: the tables U6BackBuffer draws from - maptiles / masktype (LZW), tileindx, objtiles,
 * basetile - and the tiles it cannot give: animdata's animated tiles (12023's 0x4B aliases, dst 67E4), basetile[0xEB]
 * (the sundial, 13305) / [0xEC] (32A1D's one-shot), the water and shore tiles the driver cycles in place (8..47) */
/* §278: the 0xBB8 bytes of the schedule buffer 8C28 - 0x14A6A (0x14AAA-0x14AC2) reads 5 * ds:B621 (the index's word at
 * 0x200, sign-extended, 32-bit product 0x107F3) bytes from file offset 0x202, then the allocator's zeros (every load reads
 * the same count); false when the file is missing, the count is negative, short or would overrun 3544 */
bool U6ObjListBridge::bb_schedule(std::vector<uint8> &out)
{
    if(!bb_sched_loaded) { bb_sched_loaded = true; if(!read_game_file("schedule", bb_sched)) bb_sched.clear(); }
    if(bb_sched.size() < 0x202) return false;
    long n = 5L * (sint16)(bb_sched[0x200] | bb_sched[0x201] << 8);
    if(n < 0 || n > 0xBB8 || 0x202 + (size_t)n > bb_sched.size()) return false;
    out.assign(0xBB8, 0);
    std::copy(bb_sched.begin() + 0x202, bb_sched.begin() + 0x202 + n, out.begin());
    return true;
}

bool U6ObjListBridge::bb_load()
{
    if(bb_loaded) return bb_tiles.ok();
    bb_loaded = true;
    std::vector<uint8> mt_raw, mk_raw, ti, an, bt;
    if(!read_game_file("maptiles.vga", mt_raw) || !read_game_file("masktype.vga", mk_raw) || !read_game_file("tileindx.vga", ti)
       || !read_game_file("objtiles.vga", bb_tiles.objt) || !read_game_file("basetile", bt) || !read_game_file("animdata", an))
        return false;
    bb_tiles.animdata = an;
    std::vector<uint8> am_raw;
    if(read_game_file("animmask.vga", am_raw) && !am_raw.empty())
    {
        U6Lzw lz; uint32 n3 = 0;
        unsigned char *c3 = lz.decompress_buffer(&am_raw[0], (uint32)am_raw.size(), n3);
        if(c3) bb_tiles.animmask.assign(c3, c3 + n3);
        free(c3);
    }
    U6Lzw lzw;
    uint32 n1 = 0, n2 = 0;
    unsigned char *a = lzw.decompress_buffer(&mt_raw[0], (uint32)mt_raw.size(), n1);
    unsigned char *b = lzw.decompress_buffer(&mk_raw[0], (uint32)mk_raw.size(), n2);
    if(a) bb_tiles.mapt.assign(a, a + n1);
    if(b) bb_tiles.mt.assign(b, b + n2);
    free(a); free(b);
    bb_tiles.tidx.resize(ti.size() / 2);
    for(size_t i = 0; i < bb_tiles.tidx.size(); i++) bb_tiles.tidx[i] = (uint16)(ti[2 * i] | ti[2 * i + 1] << 8);
    bb_tiles.basetile.resize(bt.size() / 2);
    for(size_t i = 0; i < bb_tiles.basetile.size(); i++) bb_tiles.basetile[i] = (uint16)(bt[2 * i] | bt[2 * i + 1] << 8);
    for(int t = 8; t <= 47; t++) bb_tiles.unknown_tiles.insert(t);
    if(an.size() >= 66)
    {
        int cnt = an[0] | an[1] << 8;
        for(int i = 0; i < cnt && i < 32; i++) bb_tiles.unknown_tiles.insert((an[2 + 2 * i] | an[3 + 2 * i] << 8) & 0x7FF);
    }
    if(bb_tiles.basetile.size() > 0xEC) { bb_tiles.unknown_tiles.insert(bb_tiles.basetile[0xEB] & 0x7FF); bb_tiles.unknown_tiles.insert(bb_tiles.basetile[0xEC] & 0x7FF); }
    return bb_tiles.ok();
}

bool U6ObjListBridge::bb_render_ds(const uint8 *ds, std::vector<uint8> &buf, std::vector<uint8> &known, int water_counter)
{
    if(!bb_load() || !ds) return false;
    buf.assign(U6BackBuffer::SIZE, 0); known.assign(U6BackBuffer::SIZE, 0);
    // plan 109 §416 (test only so far): water_counter >= 0 draws the water / shore cells from that counter's tiles
    U6BackBuffer::Tiles wt;
    if(water_counter >= 0 && getenv("U6_BB_CELLS"))
    {   // (plan 109 §417, measurement: the mask bytes and the tile index words of the water / shore tiles and of the frames)
        std::string s1, s2;
        for(int k = 8; k <= 47; k++) { char e[24]; snprintf(e, sizeof(e), " %d:%02x@%x", k, bb_tiles.mask(k), bb_tiles.tidx[k]); s1 += e; }
        for(int k = 448; k < 512; k += 8) { char e[24]; snprintf(e, sizeof(e), " %d:%02x@%x", k, bb_tiles.mask(k), bb_tiles.tidx[k]); s2 += e; }
        fprintf(stderr, "U6OBJLIST bb tiles (mask@index):%s\nU6OBJLIST bb frames:%s; mapt bytes %u\n", s1.c_str(), s2.c_str(), (unsigned)bb_tiles.mapt.size());
    }
    if(water_counter >= 0 && U6BackBuffer::animated(bb_tiles, (unsigned)water_counter, wt))
        return U6BackBuffer::render(wt, ds, &buf[0], &known[0], false);
    return U6BackBuffer::render(bb_tiles, ds, &buf[0], &known[0], false);
}

void U6ObjListBridge::bb_fill(U6ObjList::Mem &x)
{
    if(view_ds.empty() || !bb_load())
    {
        if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST back buffer: none (view %d tiles %d)\n", (int)!view_ds.empty(), (int)bb_tiles.ok());
        return;
    }
    // [U6 orig] plan 109 S6e-2 (codex): the buffer is what 0x1297E last drew (MapWindow::u6_effect_screen -> bb_capture),
    // not a drawing of today's view tables; the live planner's writes since then lie over it. Before any capture of this
    // model: today's drawing (the load's own screen)
    std::vector<uint8> buf, known;
    const bool captured = bb_drawn_gen == model_generation && bb_drawn.size() == (size_t)U6BackBuffer::SIZE;
    if(captured)
    {
        buf = bb_drawn; known = bb_drawn_known;
        // [U6 orig] plan 109 §417: the water / shore cells follow the idle counter between frames (the capture at ds:0338 = 7
        // holds counter 6 / 7's water, not the first frame's): those cells of the captured frame are drawn again from
        // its own tables with today's counter; every other cell stays as captured
        const U6BackBuffer::Tiles *wt = bb_animated();
        if(!bb_drawn_cursor && bb_drawn_ds.size() == view_ds.size() && !bb_drawn_ds.empty() && wt)
        {
            std::vector<uint8> wb(U6BackBuffer::SIZE, 0), wk(U6BackBuffer::SIZE, 0), pk(U6BackBuffer::SIZE, 0), pb(U6BackBuffer::SIZE, 0);
            if(U6BackBuffer::render(*wt, &bb_drawn_ds[0], &wb[0], &wk[0], false) && U6BackBuffer::render(bb_tiles, &bb_drawn_ds[0], &pb[0], &pk[0], false))
                for(int i = 0; i < U6BackBuffer::SIZE; i++)
                    if(wk[i] && !pk[i]) { buf[i] = wb[i]; known[i] = 1; }     // (a cell only the water tiles made unknown)
        }
    }
    else if(!bb_render_now(buf, known)) return;
    if(getenv("U6_OBJLIST_TRACE"))
    {
        int kn = 0; for(int i = 0; i < U6BackBuffer::SIZE; i++) kn += known[i] ? 1 : 0;
        fprintf(stderr, "U6OBJLIST back buffer: %s (known %d of %d; idle counter %u%s)\n", captured ? "the captured frame" : "drawn now (no capture of this model)",
                kn, (int)U6BackBuffer::SIZE, (unsigned)idle_counter, getenv("U6_BB_UNKNOWN") ? (known[0x5FFE] ? "; 5FFE known" : "; 5FFE unknown") : "");
    }
    for(int i = 0; i < U6BackBuffer::SIZE; i++)
        if(known[i]) x.wset(i, buf[i]);
    for(int i = 0; i < 0x1280; i++)
        if(planner_known[i]) x.wset(i, planner_ws[i]);
    bb_fill_rest(x);
}

/* plan 109 S6e-2: 0x1297E's drawing of today's view tables (the cursor / mouse rule of §268 / S6-0) */
// plan 109 §424: the idle counter's tiles for the water / shore cells, kept until the counter changes (a whole Tiles copy)
const U6BackBuffer::Tiles *U6ObjListBridge::bb_animated()
{
    if(!bb_anim || bb_anim_counter != (unsigned)idle_counter)
    {
        if(!bb_anim) bb_anim = new U6BackBuffer::Tiles;
        bb_anim_counter = (unsigned)idle_counter;
        bb_anim_ok = U6BackBuffer::animated(bb_tiles, bb_anim_counter, *bb_anim);
    }
    return bb_anim_ok ? bb_anim : NULL;
}

bool U6ObjListBridge::bb_render_now(std::vector<uint8> &buf, std::vector<uint8> &known)
{
    if(view_ds.empty() || !bb_load()) return false;
    // the original draws its mouse pointer into the buffer (ds:01D0) and the keyboard cursor (ds:0492 == 1): this port
    // has neither - the whole buffer stays unknown while either is over the map
    bool cur = Game::get_game()->get_map_window()->get_show_cursor();
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    Game::get_game()->get_screen()->scale_sdl_window_coords(&mx, &my);
    // 0x1297E(1): the pointer goes into the buffer when the mouse is in (8..0xA7, 8..0xA7) of the 320x200 screen
    const bool over = mx >= 8 && mx <= 0xA7 && my >= 8 && my <= 0xA7;
    // [U6 orig] plan 109 S6-0: only with ds:01D0 != 0 (config.u6 'M'; 1297E:96) - 'K' draws no pointer at all
    ambient_config();
    if(over && sound_state.mouse) cur = true;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST back buffer: cursor %d mouse %d,%d over the view %d\n", (int)Game::get_game()->get_map_window()->get_show_cursor(), mx, my, (int)over);
    buf.assign(U6BackBuffer::SIZE, 0); known.assign(U6BackBuffer::SIZE, 0);
    bb_now_cursor = cur;
    // [U6 orig] plan 109 §417: the water / shore cells are in the buffer as the idle counter's tiles draw them (the water
    // tiles 8..15 re-pointed to their frames and drawn as those plain frames, the shore tiles 16..47 as driver 0x3F left
    // them) - a dosbox-x capture with 37 such cells is rebuilt with 0 differences at its ds:0338
    const U6BackBuffer::Tiles *wt = bb_animated();
    const bool rok = U6BackBuffer::render(wt ? *wt : bb_tiles, &view_ds[0], &buf[0], &known[0], cur);
    if(rok && getenv("U6_OBJLIST_TRACE") && getenv("U6_BB_UNKNOWN"))
    {   // plan 109 §401 (measurement): the cells this port cannot give, with their tile words (base, then the object chain)
        for(int row = 0; row < 11; row++)
            for(int col = 0; col < 11; col++)
            {
                if(known[(row * 16 + 8) * U6BackBuffer::W + col * 16 + 8]) continue;
                const uint8 *ds = &view_ds[0];
                fprintf(stderr, "U6OBJLIST back buffer unknown cell %d,%d: base %04x chain", row, col, ds[(uint16)(0xD7F5 + 2 * (row * 11 + col))] | ds[(uint16)(0xD7F6 + 2 * (row * 11 + col))] << 8);
                int k = ds[(uint16)(0xE567 + row * 11 + col)], guard = 0;
                while(k && guard++ < 16) { fprintf(stderr, " %04x", ds[(uint16)(0xD5DC + 2 * k)] | ds[(uint16)(0xD5DD + 2 * k)] << 8); k = ds[(uint16)(0xE5E0 + k)]; }
                fprintf(stderr, "\n");
            }
    }
    return rok;
}

/* plan 109 S6e-2: 0x1297E ran (u6_effect_screen) - the drawn buffer is kept, the planner's scratch is drawn over */
void U6ObjListBridge::bb_capture()
{
    if(!shadow) return;
    std::vector<uint8> buf, known;
    if(!bb_render_now(buf, known)) { bb_drawn.clear(); return; }
    bb_drawn.swap(buf); bb_drawn_known.swap(known); bb_drawn_gen = model_generation;
    bb_drawn_ds = view_ds; bb_drawn_cursor = bb_now_cursor;   // plan 109 §417: the tables that frame was drawn from
    memset(planner_known, 0, sizeof(planner_known));
}

void U6ObjListBridge::bb_fill_rest(U6ObjList::Mem &x)
{
    // [U6 orig] plan 109i-42 §269 (S7e 2b-1): [0xBBC0, 0x10000) is the driver's tile memory 581A:0 - the decompressed
    // maptiles.vga from its start (§264: equal to a dosbox capture but for the water bytes); driver 0x3F copies masked
    // spans into tiles 16..47 from 9 / 11 / 13 / 15 (drv.asm 2D2F) - tiles 8..47's data stay unknown until that is
    // reproduced; [0xBBB8, 0xBBC0) is uninitialised padding (unknown)
    // §270: the shore tiles 16..47 as driver 0x3F left them at the idle counter ds:0338 (the bridge's idle_counter:
    // the user's rule for the timing-dependent bytes - nuvie's state at that moment)
    std::vector<uint8> tm;
    const bool water_ok = U6BackBuffer::tile_memory(bb_tiles, idle_counter, tm);
    std::vector<uint8> water(bb_tiles.mapt.size(), 0);
    if(!water_ok)
        for(int t = 16; t <= 47; t++)
            for(size_t k = (size_t)bb_tiles.tidx[t] * 16; k < (size_t)bb_tiles.tidx[t] * 16 + 256 && k < water.size(); k++) water[k] = 1;
    for(int o = 0xBBC0; o < 0x10000; o++)
    {
        size_t k = (size_t)(o - 0xBBC0);
        if(k < bb_tiles.mapt.size() && !water[k]) x.wset(o, water_ok ? tm[k] : bb_tiles.mapt[k]);
    }
    // §269: the 8 bytes between 4D50's end and the driver's paragraph (FUN_10cb_04db rounds up to 581A:0) are never
    // allocated, so never zeroed - three dosbox captures hold the same leftover "111127\0" "2" there (the startup's
    // earlier use of that memory; recorded: another start path could leave other bytes)
    static const uint8 pad[8] = { 0x31, 0x31, 0x31, 0x31, 0x32, 0x37, 0x00, 0x32 };
    for(int i = 0; i < 8; i++) x.wset(0xBBB8 + i, pad[i]);
    // [U6 orig] plan 109i-42 §277 (S7e 2b-5): the per-actor arrays nuvie holds at a committed boundary (not inside a
    // command / transaction: the movement flags are borrowed there) - 9E35 combat mode, 4D4C movement flags, 8C30 the raw
    // word (2 bytes), 8E4C experience level. 3544 (worktype), 342F (combat target / path slot), 9491 and 8C42 follow
    // the original schedule machinery: known only with it live (plan 109 S6e-1: the raw worktype / target bytes, the
    // store's index / path), else unknown
    if(!cmd_on && txns.empty())
    {
        ActorManager *amg = Game::get_game()->get_actor_manager();
        const bool live = sched_live_on() && sched_store.loaded;
        for(int a = 0; a < 0x100; a++)
        {
            Actor *ac = amg->get_actor((uint8)a);
            if(!ac) continue;
            x.wset(0x85B8 + a, ac->get_combat_mode());
            x.wset(0x88B8 + a, ac->get_movement_flags());
            x.wset(0x89B8 + 2 * a, ac->get_u6_saved_word() & 0xFF);
            x.wset(0x89B9 + 2 * a, ac->get_u6_saved_word() >> 8);
            x.wset(0x8BB8 + a, ac->get_level());
            if(live)
            {
                x.wset(0x84B8 + a, ac->get_worktype());
                x.wset(0x86B8 + a, sched_store.index[a]);
                x.wset(0x87B8 + a, ac->get_combat_target());
                x.wset(0x8CB8 + a, sched_store.path[a]);
            }
        }
    }
    // [U6 orig] plan 109i-42 §278 (S7e 2b-6): [0x7900, 0x84B8) is the schedule buffer far ds:8C28 (0xBB8, zero-filled by
    // the allocator 0x10CB1; 14A6A reads 5 * B621 bytes of `schedule` from 0x202 into it on every load; its seven
    // `les bx, [8C28]` users 28007 / 28031 / 2872A / 29C44 / 2A431 / 2AF48 / 2AFB5 only read)
    {
        std::vector<uint8> sb;
        if(bb_schedule(sb))
            for(int i = 0; i < 0xBB8; i++) x.wset(0x7900 + i, sb[i]);
    }
    // [U6 orig] plan 109i-42 §275 (S7e 2b-4): [0x8DB8, 0x93B8) is the map cache ds:B7A4 (4 x 0x180 surface superchunks
    // 05D2..05D8, or a dungeon level's 0x600) - the model's U6MapLoader::State table (0x14A6A / 0x1C636's loads)
    for(int i = 0; i < 0x600; i++) x.wset(0x8DB8 + i, x.terrain.map.table[i]);
    // §272: the shared buffer [0x93B8, 0xBBB8) once its callers are all wired
    if(b4d50_wired)
        for(int i = 0; i < 0x2800; i++) if(b4d50_known[i]) x.wset(0x93B8 + i, b4d50[i]);
    if(b4d50_beyond)                                                 // §273: a script wrote past 4D50 into what follows
        for(int o = 0xBBB8; o < 0x10000; o++) x.win_known[o] = 0;
}

void U6ObjListBridge::buf4d50_write(const uint8 *p, size_t n, bool raw_known)
{
    for(size_t i = 0; i < n && i < b4d50.size(); i++) { b4d50[i] = p[i]; b4d50_known[i] = raw_known; }
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST shared buffer: %d bytes loaded\n", (int)n);
}

void U6ObjListBridge::book_load(int quality)
{
    std::vector<uint8> bk;
    if(quality <= 0 || !read_game_file("book.dat", bk)) { b4d50_known.assign(0x2800, 0); return; }   // a seek to -2: unknown
    size_t at = 2 * (size_t)(quality - 1);
    if(at + 2 > bk.size()) { b4d50_known.assign(0x2800, 0); return; }
    size_t off = bk[at] | bk[at + 1] << 8;
    if(off >= bk.size()) return;                                    // nothing read: the buffer as it was
    size_t n = bk.size() - off; if(n > 0x2800) n = 0x2800;
    buf4d50_write(&bk[off], n);
}

/* [U6 orig] 0x3773A (091A): with a sound driver (ds:01CA; nuvie: a SoundManager) and n not the loaded song: the loaded
 * one stops (28C0 = 0, even with sound off); n != 0 and sound on (ds:2C72; nuvie: audio enabled) -> the LZW song
 * ds:2955[n - 1] into 4D50 from offset 0, 28C0 = n. Only the buffer and 28C0 here: nuvie's playback is its own. */
void U6ObjListBridge::song_request(int n)
{
    static const char *names[12] = { "ultima.m", "bootup.m", "intro.m", "create.m", "forest.m", "hornpipe.m", "engage.m",
                                     "stones.m", "dungeon.m", "brit.m", "gargoyle.m", "end.m" };
    SoundManager *sm = Game::get_game()->get_sound_manager();
    if(!sm || n == song28c0) return;
    if(song28c0 != 0) song28c0 = 0;
    if(n <= 0 || n > 12 || !sm->is_audio_enabled()) return;
    std::vector<uint8> raw;
    if(!read_game_file(names[n - 1], raw) || raw.empty()) { b4d50_known.assign(0x2800, 0); return; }   // unknown from now on
    U6Lzw lz; uint32 len = 0;
    unsigned char *d = lz.decompress_buffer(&raw[0], (uint32)raw.size(), len);
    if(!d) { b4d50_known.assign(0x2800, 0); return; }
    buf4d50_write(d, len);
    free(d);
    song28c0 = n;
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST song %d (%s) loaded\n", n, names[n - 1]);
}

/* [U6 orig] 0x377C8 (09A8): with sound on - level ds:2C5A 5 -> 11, 1..4 -> 9, 0 -> one draw rand(0, 3) of 8 / 1 / 5 /
 * 10 (the user's rule: nuvie's random numbers - the original's stream is seeded at start); the selected roster
 * member a ship 0x19C / skiff 0x19E -> 6; combat (2CC2) -> 7; then 091A */
void U6ObjListBridge::music_select(bool on_foot)
{
    SoundManager *sm = Game::get_game()->get_sound_manager();
    if(!sm || !sm->is_audio_enabled()) return;
    int z = shadow && m ? (int)(int16_t)m->level : (int)Game::get_game()->get_player()->get_actor()->get_z(), song;
    if(z == 5) song = 11;
    else if(z == 0) { static const int surface[4] = { 8, 1, 5, 10 }; song = surface[NUVIE_RAND() % 4]; }
    else song = 9;
    Actor *sel = Game::get_game()->get_player()->get_actor();
    int t = sel ? sel->get_obj_n() : 0;
    if(!on_foot && (t == 0x19C || t == 0x19E)) song = 6;
    if(Game::get_game()->get_party()->is_in_combat_mode()) song = 7;
    song_request(song);
}

/* [U6 orig] plan 109i-42 §276 (S7e 2d): 0x1BB34 never ends - the game stops where it is: no further logic, input or
 * drawing; closing the window ends the process (the original can only be switched off). Selftest: traced, then exit. */
void U6ObjListBridge::u6_hang(const char *where, const char *site)
{
    fprintf(stderr, "U6OBJLIST hung (%s, %s)\n", site, where);
    fflush(stderr);
    if(getenv("U6_SELFTEST"))
        exit(0);
    for(;;)
    {
        SDL_Event e;
        while(SDL_PollEvent(&e))
            if(e.type == SDL_QUIT || (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE))
                exit(0);
        SDL_Delay(20);
    }
}

/* §276: the save's trial only - 0 the writer decided every search (an ordinal save, not enabled before stage 3),
 * 1 unknown memory met (refused), 2 a hang */
int U6ObjListBridge::save_probe_run()
{
    std::vector<std::vector<uint8> > images; std::vector<uint8> actor_area;
    save_probe = true; save_probe_hang = save_probe_undecided = false; save_probe_fail = save_probe_cycle = false; save_probe_undef = false; save_probe_f4e = false; aboard_passed = 0; f4e_ready = false;
    save_prepare(images, actor_area);
    save_probe = false;
    // plan 109 S7e 3c: 0 only for a fully determined trial (write and re-read); the re-read's parent cycle (the original
    // hangs in 0x1BE84) is 4
    // plan 109 §406: 1 too when the re-read met the free chain's end in a way the trial cannot follow (save_probe_f4e)
    return save_probe_f4e ? 1 : save_probe_hang ? 2 : save_probe_cycle ? 4 : (save_probe_undecided || save_probe_fail) ? 1 : 0;
}

bool U6ObjListBridge::q_reagent(int a, int t, int &out)
{
    out = 0;
    if(!shadow || a < 0 || a >= U6ObjList::N)
        return false;
    int sum = 0;
    for(int c = m->nxt[a], g = 0; c >= 0 && c < U6ObjList::N && (m->flags[c] & 0x18) != 0 && g <= U6ObjList::N; c = m->nxt[c], g++)
    {
        if((m->objw[c] & 0x3FF) != t)
            continue;
        int w = (c >= 0x100 && rec_obj[c]) ? u6_qword(rec_obj[c]) : (m->qty[c] & 0xFFFF);
        if(((w >> 8) & 0xFF) == 0)
            sum = (sum + (w & 0xFF)) & 0xFFFF;
    }
    out = (sint16)sum;
    return true;
}

int U6ObjListBridge::book_reader(Obj *book)
{
    int r = obj_record(book);
    if(!shadow || r < 0x100 || r >= U6ObjList::N)
        return -1;
    int w = m->w0(r) & 0xFFFF;
    const uint8 *ro = Game::get_game()->get_party()->u6_raw_roster(); // [U6 orig] 302F7.c 131: ds:3533[0..8), not the count
    for(int i = 0; i < 8; i++)
        if(ro[i] == w)
            return w;
    return -1;
}

bool U6ObjListBridge::fn_subtract_trial(int qword, int t, int par, std::vector<int> &deleted, int &partial, int &partial_qty)
{
    deleted.clear(); partial = -1; partial_qty = 0;
    if(!shadow || par < 0 || par >= U6ObjList::N)
        return false;
    U6ObjList::Mem *x = new U6ObjList::Mem(*m);
    x->reloc_log = NULL; x->move_flags = NULL; x->tile_damage = NULL; x->tile_damage_ctx = NULL;   // shared pointers off
    const size_t ev0 = x->events.size();
    const int c0 = x->uninit, h0 = x->hang, p0 = x->pred_fail, u0 = x->ub_events;
    x->subtract(qword & 0xFFFF, t, par);
    bool ok = x->uninit == c0 && x->hang == h0 && x->pred_fail == p0 && x->ub_events == u0;
    for(size_t e = ev0; ok && e < x->events.size(); e++)
    {
        const U6ObjList::Event &ev = x->events[e];
        if(ev.kind == 'D' && !ev.recs.empty()) deleted.push_back(ev.recs[0]);
        else ok = false;                                            // only deletions may happen
    }
    for(int r = 0; ok && r < U6ObjList::N; r++)
    {
        const bool del = std::find(deleted.begin(), deleted.end(), r) != deleted.end();
        if(del)
        {
            if(m->objw[r] == 0 || x->objw[r] != 0 || r < 0x100) ok = false;
            continue;
        }
        if(x->objw[r] != m->objw[r] || x->flags[r] != m->flags[r] || memcmp(&x->pos[3 * r], &m->pos[3 * r], 3) != 0)
            { ok = false; break; }                                  // a spill or another structural change
        if(x->qty[r] != m->qty[r])
        {
            if(partial >= 0) { ok = false; break; }
            partial = r; partial_qty = x->qty[r] & 0xFFFF;
        }
    }
    delete x;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST fn subtract trial: par %d type %x word %x -> %d deleted, partial %d (%x) %s\n", par, t, qword & 0xFFFF,
                (int)deleted.size(), partial, partial_qty, ok ? "ok" : "refused");
    return ok;
}

/* [U6 orig] plan 109i-42 §257 (S7e step A): every bound record in state 8 / 0x10 / 0x18 whose parent's first child 0x19D00
 * (19D00:9-12: nxt[p] contained with parent p) and next child 0x19D59 (19D59:14-22: the contained run after it, parent p;
 * ds:0656 0 here, as the inventory view 0x1DF45 walks) never reach it. Detection only: nuvie's objects stay. */
void U6ObjListBridge::fn_view_scan(const char *where)
{
    std::vector<int> hid;
    if(shadow)
    {
        const int saved = m->dat0656;
        m->dat0656 = 0;
        std::vector<char> seen(U6ObjList::N, 0), done(U6ObjList::N, 0);
        for(int r = 0; r < U6ObjList::N; r++)
        {
            if(m->objw[r] == 0 || (m->flags[r] & 0x18) == 0 || (r >= 0x100 && !rec_obj[r]))   // (stale free payload, 0x1CFDD)
                continue;
            const int p = m->parent(r);
            if(p < 0 || p >= U6ObjList::N || done[p])
                continue;
            done[p] = 1;
            int n = 0;
            for(int c = m->first_child(p); c >= 0 && n <= U6ObjList::N; c = m->next_child(p, c), n++)
                seen[c] = 1;
        }
        m->dat0656 = saved;
        for(int r = 0x100; r < U6ObjList::N; r++)
            if(rec_obj[r] && m->objw[r] != 0 && (m->flags[r] & 0x18) != 0 && !seen[r])
                hid.push_back(r);
    }
    // §260: the flattened walk against the descendant run, for every parent with a child either way
    std::vector<int> irr;
    if(shadow)
    {
        const int saved = m->dat0656;
        m->dat0656 = 0;
        std::vector<char> done(U6ObjList::N, 0);
        for(int r = 0; r < U6ObjList::N; r++)
        {
            if(m->objw[r] == 0 || (m->flags[r] & 0x18) == 0 || (r >= 0x100 && !rec_obj[r]))   // (stale free payload, 0x1CFDD)
                continue;
            const int p = m->parent(r);
            if(p < 0 || p >= U6ObjList::N || done[p] || (p >= 0x100 && !rec_obj[p]))
                continue;
            done[p] = 1;
            std::vector<int> fl, st(1, p), it;                   // depth first over the walk
            std::vector<int> cur(1, m->first_child(p));
            int guard = 0;
            while(!cur.empty() && guard++ <= U6ObjList::N)
            {
                int c = cur.back();
                if(c < 0) { cur.pop_back(); st.pop_back(); if(!cur.empty()) cur.back() = m->next_child(st.back(), cur.back()); continue; }
                fl.push_back(c);
                st.push_back(c); cur.push_back(m->first_child(c));
            }
            std::vector<int> run;
            guard = 0;
            for(int c = m->nxt[p]; c >= 0 && (m->flags[c] & 0x18) != 0 && m->is_desc(p, c) && guard++ <= U6ObjList::N; c = m->nxt[c])
                run.push_back(c);
            if(fl != run) irr.push_back(p);
        }
        m->dat0656 = saved;
    }
    if(irr != fn_irregular && getenv("U6_OBJLIST_TRACE"))
    {
        fprintf(stderr, "U6OBJLIST fn view (%s): %d irregular\n", where, (int)irr.size());
        for(size_t i = 0; i < irr.size(); i++)
            fprintf(stderr, "U6OBJLIST fn view: parent %d irregular\n", irr[i]);
    }
    fn_irregular.swap(irr);
    if(hid != fn_hidden && getenv("U6_OBJLIST_TRACE"))
    {
        fprintf(stderr, "U6OBJLIST fn view (%s): %d hidden\n", where, (int)hid.size());
        for(size_t i = 0; i < hid.size(); i++)
            fprintf(stderr, "U6OBJLIST fn view: record %d (type %x, parent %d) hidden\n", hid[i], m->objw[hid[i]] & 0x3FF, m->parent(hid[i]));
    }
    fn_hidden.swap(hid);
    fn_orphans = !fn_hidden.empty() || !fn_irregular.empty();   // §260: an irregular chain is re-scanned at verify too
}

void U6ObjListBridge::leader_update(uint16 x, uint16 y, uint16 z)
{
    door_flush();
    if(!shadow)
    {
        engine_del_actors.clear(); engine_del_objs.clear();
        return;
    }
    if(cmd_on)
        { stop("an update ran inside a command (event loop pumped during the landing)"); return; }
    model_del_actors.clear(); model_del_objs.clear(); model_del_bodies.clear();
    upd_x = x; upd_y = y; upd_z = z;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST leader update %d,%d,%d\n", x, y, z);
    m->level = z;
    bool f4a_rebuild = false;
    for(std::set<int>::const_iterator it = f4c_actors.begin(); it != f4c_actors.end(); it++)
    {
        // plan 109 F4c-2b / F4c-1: a member whose record a create or a read took stays a map record - nuvie's actor matches
        const int fa = *it;
        Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)fa);
        const int w = m->objw[fa] & 0xFFFF;
        // plan 109 §471: inside the teleport (0x185BE relocated the roster, 0x13AE6(0)'s 0x1838C - the arrest aboard)
        // nuvie's party takes the model's squares after it (teleport_wrapper's apply loop places and checks every member)
        if(arrest_aboard && tele_parking && a && Game::get_game()->get_party()->contains_actor(a))
            continue;                                    // (codex: only there - the gathering hazards set tele_parking too)
        if(!a || a->get_x() != m->X(fa) || a->get_y() != m->Y(fa) || a->get_z() != m->Z(fa)
           || a->get_obj_n() != (w & 0x3FF) || a->get_frame_n() != (w >> 10) || (m->flags[fa] & 0x18) != 0)
            { stop("free L: the party member whose record is a map object moved or changed (not translated)"); return; }
    }
    if(f4a_active && m->needs_cache_refresh(z, y, x))
    {
        // [U6 orig] plan 109 F4a-1c: 18146 rebuilds the cache heads from nxt[0x100] (1C38C:11-26) - the cut map records
        // are then reachable by no cell query, pred or area walk; a window change in the same update writes blocks out
        // (1BD48 from nxt[0x100] leaves them out) and reads (the free chain hands out the cut records): not translated
        if(!f4a_window_prepare(z, y, x))
            return;
        // 331E9 keeps an armed keg's record number (04F6) and 333BB reads it or its on-map ancestor directly
        for(int r = 0x100; r < U6ObjList::N; r++)
            if(m->dropped[r] && (m->objw[r] & 0x3FF) == OBJ_U6_POWDER_KEG && (m->objw[r] >> 10) != 0)
                { stop("free L: an armed keg among the records cut out (331E9 / 333BB by record number: not translated)"); return; }
        f4a_rebuild = true;
    }
    sync_centre();
    ModelTerrainSource terrain_source(terrain_map, terrain_chunks, *m);
    m->walk_window = walk_scope > 0;                     // §290: the write-out residue of a walk's window change
    m->walk_b3_used = -1;
    m->veh_b3 = -1;
    if(veh_step_x >= 0 && x == veh_step_x && y == veh_step_y && z == 0 && veh_q_x >= 0)
    {
        // [U6 orig] plan 109 F4c-1 A: the step's last 0x25D7F's first_at (its square veh_q), before the refresh (on a copy:
        // the step's own queries are not the model's); 25D7F:63-66 returns before it only with ds:17B4 set - never at the
        // player's step (only 0x29046 / 0x291E0 set it, and clear it on both paths)
        const int qx = veh_q_x, qy = veh_q_y;
        std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(*m));
        t->na_tile = -1;
        t->first_at(z, qy, qx, &tf[0x800], &basetile[0]);
        m->veh_b3 = t->na_tile >= 0 ? (t->na_tile & 0xFF) : (((qy - m->bbca) & 0x3FF) & 0xFF);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle step residue %02x (%s) at %d,%d (step to %d,%d)\n", m->veh_b3, t->na_tile >= 0 ? "a candidate's tile" : "y - BBCA", qx, qy, x, y);
    }
    veh_step_x = veh_step_y = veh_q_x = veh_q_y = -1;
    if(m->free_link >= 0)
    {
        // [U6 orig] plan 109 §423: with the free chain through record 0 a block read can reach the chain's end and take
        // "record -1" (§404). Followed on a copy (Mem::f4e_model) before the live update: when the read then never leaves
        // the merge (0x1C098) or the inventory pass (0x1BFE7) and nothing unmodelled came first, that is the original's
        // hang; any other course after record -1 is not translated on the live model (the typed stop)
        std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(*m));
        t->f4e_model = true; t->m1_taken = 0; t->m1_parent_reads = 0;
        // (plan 109 §424: the copy borrows none of the live model's hooks; every counter is compared as a delta; one
        //  record -1 only - a second take reads ds:BDD8 after the merge may have rewritten it)
        uint8_t pmf[0x100]; memset(pmf, 0, sizeof(pmf));
        t->move_flags = pmf; t->tile_damage = 0; t->tile_damage_ctx = 0; t->reloc_log = 0;
        const int fe = t->free_end, un = t->uninit, ru = t->reader_unknown, ro = t->reader_outside, rc = t->reader_cycle, rb = t->reader_oob,
                  pf = t->pred_fail, hg = t->hang, ub = t->ub_events, wu = t->writer_undecided, wh = t->writer_hang;
        t->window(*this, z, y, x);
        t->move_flags = NULL;
        if(t->m1_taken)
        {
            // plan 109 §500 (codex): record -1 taken several times decides a hang in 0x1C098's merge as once does - the read
            // loop writes no next link, so every take in one block reads the same ds:BDD8, and the blocks between write it where
            // the model writes bdd8 (1C098.c); record -1's payload cells (A0AA, 6825..6827, 3546, 4EE2) feed no merge comparison.
            // 0x1BFE7's hang only with one take: its owner walk would read next[-1] through a parent -1 the model leaves out
            const bool det = ((t->merge_hang && t->m1_taken >= 1) || (t->inv_hang && t->m1_taken == 1))
                             && !t->m1_parent_reads && t->free_end == fe && t->uninit == un
                             && t->reader_unknown == ru && t->reader_outside == ro && t->reader_cycle == rc && t->reader_oob == rb
                             && t->pred_fail == pf && t->hang == hg && t->ub_events == ub && t->writer_hang == wh && t->writer_undecided == wu;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST window read on a copy: record -1 taken %d times (BDD8 %d), merge_hang %d inv_hang %d, reads through a parent -1 %d, free_end %+d uninit %+d - %s\n",
                        t->m1_taken, m->bdd8, t->merge_hang, t->inv_hang, t->m1_parent_reads, t->free_end - fe, t->uninit - un, det ? "a determined hang" : "not a determined hang");
            if(getenv("U6_OBJLIST_TRACE"))   // plan 109 §501 (F4e live measurement): the DS cells the last record -1 wrote
                fprintf(stderr, "U6OBJLIST window read on a copy: record -1 payload astat[255] %02x pos[-1] %02x %02x %02x (ds:6825..6827) objw[-1] %04x (ds:3546) qty[-1] %04x (ds:4EE2)\n",
                        t->astat[0xFF], t->m1_pos[0], t->m1_pos[1], t->m1_pos[2], t->m1_objw & 0xFFFF, t->m1_qty & 0xFFFF);
            if(det)
                u6_hang("window", t->merge_hang ? "0x1C098" : "0x1BFE7");
            stop("free L: a window read takes record -1 at the free chain's end and goes on (F4e): not translated on the live model");
            return;
        }
    }
    const int fe0 = m->free_end;                         // plan 109 §411
    m->del_cut_ok = f4a_active; m->del_cut_miss.clear();   // plan 109 §493: the cleanup's deletions of cut records
    m->update(*this, terrain_source, z, y, x);
    m->del_cut_ok = false;
    if(!m->del_cut_miss.empty() && getenv("U6_OBJLIST_TRACE"))
    {
        std::string l; for(size_t q = 0; q < m->del_cut_miss.size() && l.size() < 120; q++) { char e[12]; snprintf(e, sizeof(e), " %d", m->del_cut_miss[q]); l += e; }
        fprintf(stderr, "U6OBJLIST free L: cut records deleted without a list predecessor - word 0, left linked:%s\n", l.c_str());
    }
    m->del_cut_miss.clear();
    m->walk_window = false;
    if(m->veh_b3 >= 0 && m->walk_b3_used >= 0 && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vehicle write-out residue %02x\n", m->walk_b3_used);
    m->veh_b3 = -1;
    if(f4a_rebuild && shadow) f4a_park();
    // [U6 orig] plan 109 §411: a block read that reached the free chain's end goes on with "record -1" in the original
    // (§404: the DS cells before the tables, then from ds:BDD8's word) - the live model cut the read there, so a merge
    // that then "never ends" is no determined hang; the live read is not translated (only the save's trial follows it)
    if(m->free_end != fe0)
    {
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST window read: the free chain's end reached (%d; merge_hang %d inv_hang %d, BDD8 %d)\n", m->free_end - fe0, m->merge_hang, m->inv_hang, m->bdd8);
        stop("free L: a window read reached the free chain's end (the original goes on with record -1, F4e): not translated on the live model");
        return;
    }
    if(m->merge_hang)
        u6_hang("window", "0x1C098");   // [U6 orig] plan 109 free L F4-2: the block read's merge runs round the junction for ever
                                        // (before any binding: the original never returns from 0x1C098, called by 0x1C2AF)
    if(m->inv_hang)
        u6_hang("window", "0x1BFE7");   // [U6 orig] the merge left a cycle (cmp(L, L) == -1): 0x1BFE7 walks it for ever
    if(m->walk_b3_used >= 0 && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST walk write-out residue %02x\n", m->walk_b3_used);
    if(!view_ds.empty())
    {
        // [U6 orig] 0x1814E..0x18187: every 0x18146 call, before its origin test (plan 109i-29a)
        U6Layer::ww(&view_ds[0], 0x5E4, m->terrain.offset_x);
        U6Layer::ww(&view_ds[0], 0x5E6, m->terrain.offset_y);
    }
    bind_events();
    if(shadow && m->recut != recut_seen)
    {
        // [U6 orig] plan 109 F4c-1: the reads left records outside the main list (Mem::remark_cut); 18146's rebuild after
        // the window change (1838C) leaves them unreachable as F4a-1c's cut records - their new objects leave the map too
        recut_seen = m->recut;
        if(!f4a_active || !f4a_rebuild)
            { stop("free L: a window read left records outside the main list without the F4a cut state (not translated)"); return; }
        f4a_park();
    }
    if(getenv("U6_OBJLIST_TRACE") && shadow && m->free_link >= 0)
    {   // (measurement, plan 109 free L: records nuvie binds that the model's main list does not reach)
        const std::vector<char> lv = m->live_set();
        std::string ks; int n = 0, nf = 0;
        std::vector<char> onfree(U6ObjList::N, 0);
        for(int i = m->obj_free, c = 0; i >= 0 && i < U6ObjList::N && c < m->obj_free_n; i = m->nxt[i], c++) onfree[i] = 1;
        for(int r = 0x100; r < U6ObjList::N; r++)
            if(rec_obj[r] && !lv[r] && !(m->dropped.size() && m->dropped[r]) && !f4a_parked.count(rec_obj[r]))
            {
                n++; if(onfree[r]) nf++;
                if(ks.size() < 260) { char e[40]; snprintf(e, sizeof(e), " %d:%x%s", r, rec_obj[r]->obj_n, onfree[r] ? "f" : ""); ks += e; }
            }
        if(n) fprintf(stderr, "U6OBJLIST free L: %d bound records outside the main list (%d on the free chain):%s\n", n, nf, ks.c_str());
        for(int r = 0x100; n && r < U6ObjList::N; r++)
            if(rec_obj[r] && !lv[r] && !(m->dropped.size() && m->dropped[r]) && !f4a_parked.count(rec_obj[r]))
            {   // the first one in detail: its predecessors, its chain, the L / free-head distances
                std::string pr, ch;
                for(int i = 0; i < U6ObjList::N; i++) if(m->nxt[i] == r && pr.size() < 120) { char e[40]; snprintf(e, sizeof(e), " %d(f%x lv%d)", i, m->flags[i], (int)lv[i]); pr += e; }
                for(int i = r, c = 0; i >= 0 && i < U6ObjList::N && c < 12; i = m->nxt[i], c++) { char e[24]; snprintf(e, sizeof(e), " %d%s", i, lv[i] ? "*" : ""); ch += e; }
                int dl = -1, df = -1;
                for(int i = m->free_link, c = 0; i >= 0 && i < U6ObjList::N && c < 4 * U6ObjList::N; i = m->nxt[i], c++) if(i == r) { dl = c; break; }
                for(int i = m->obj_free, c = 0; i >= 0 && i < U6ObjList::N && c < 4 * U6ObjList::N; i = m->nxt[i], c++) if(i == r) { df = c; break; }
                fprintf(stderr, "U6OBJLIST free L: record %d (flags %x at %d,%d,%d word %x): pointed to by%s; chain%s; from L %d, from the free head %d (free %d, count %d), L %d\n",
                        r, m->flags[r], m->X(r), m->Y(r), m->Z(r), m->objw[r], pr.c_str(), ch.c_str(), dl, df, m->obj_free, m->obj_free_n, m->free_link);
                break;
            }
    }
    if(updates++ == 0)
        dump("B");
    // plan 109 S7e 3e: the window move's writer searches past ordinal 0 and the re-read's parent words (traced)
    for(size_t i = 0; i < m->writer_log.size() && getenv("U6_OBJLIST_TRACE"); i++)
        if(m->writer_log[i].second > 0xBFF)
            fprintf(stderr, "U6OBJLIST window writer search: record %d -> %s %d\n", m->writer_log[i].first,
                    m->writer_log[i].second == 0x10000 ? "HANG" : m->writer_log[i].second == 0x10001 ? "UNDECIDED" : "ordinal",
                    m->writer_log[i].second < 0x10000 ? (int)(sint16)m->writer_log[i].second : 0);
    for(size_t i = 0; i + 4 < m->reader_log.size() && getenv("U6_OBJLIST_TRACE"); i += 5)
        fprintf(stderr, "U6OBJLIST window reader: record %d ordinal %d at %04x -> %d (%s)\n", m->reader_log[i], m->reader_log[i + 1],
                m->reader_log[i + 2], m->reader_log[i + 3], m->reader_log[i + 4] == 0 ? "parent" : m->reader_log[i + 4] == 1 ? "unknown" : "outside the records");
    m->writer_log.clear();
    // plan 109 F4a/F4c stage 1: the records the allocator handed out past the free-L junction (non-free kinds traced)
    for(size_t i = 0; i + 2 < m->alloc_log.size() && getenv("U6_OBJLIST_TRACE"); i += 3)
        if(m->alloc_log[i + 2] != 0)
            fprintf(stderr, "U6OBJLIST junction allocation: ordinal %d record %d (%s)\n", m->alloc_log[i], m->alloc_log[i + 1],
                    m->alloc_log[i + 2] == 1 ? "L" : m->alloc_log[i + 2] == 2 ? "a live actor record" : m->alloc_log[i + 2] == 3 ? "a live object record" : m->alloc_log[i + 2] == 5 ? "a cut record" : "the free chain's end");
    m->alloc_log.clear();
    if(m->writer_hang)
        u6_hang("window");   // [U6 orig] plan 109i-42 §276: a block written out on the walk - 0x1BB34 never ends
    if(m->ub_events || m->pred_fail || m->uninit || m->hang)
    {
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST window / cache refresh counters: ub %d pred_fail %d uninit %d hang %d (last miss record %d: flags %02x word %04x at %d,%d,%d, cut %d reachable %d)\n",
                    m->ub_events, m->pred_fail, m->uninit, m->hang, m->pred_fail_rec,
                    m->pred_fail_rec >= 0 ? m->flags[m->pred_fail_rec] : 0, m->pred_fail_rec >= 0 ? m->objw[m->pred_fail_rec] : 0,
                    m->pred_fail_rec >= 0 ? m->X(m->pred_fail_rec) : 0, m->pred_fail_rec >= 0 ? m->Y(m->pred_fail_rec) : 0, m->pred_fail_rec >= 0 ? m->Z(m->pred_fail_rec) : 0,
                    m->pred_fail_rec >= 0 && !m->dropped.empty() ? (int)m->dropped[m->pred_fail_rec] : -1, m->pred_fail_rec >= 0 ? (int)m->reachable(m->pred_fail_rec) : -1);
        if(getenv("U6_OBJLIST_TRACE") && m->pred_miss_kept >= 0)
        {
            const int kr = m->pred_miss_kept / 4, kk = m->pred_miss_kept % 4;
            fprintf(stderr, "U6OBJLIST window / cache refresh: the counted miss - %s of record %d (flags %02x word %04x at %d,%d,%d, cut %d reachable %d)\n",
                    kk == 1 ? "a deletion" : kk == 2 ? "a relocation" : "a container insertion", kr, m->flags[kr], m->objw[kr], m->X(kr), m->Y(kr), m->Z(kr),
                    !m->dropped.empty() ? (int)m->dropped[kr] : -1, (int)m->reachable(kr));
        }
        stop("model: undefined behaviour / broken order in the window or cache refresh"); return;
    }
    // compare the deletions: bodies of deleted actors are not reported by nuvie (U6Actor::clear deletes them)
    std::vector<int> ea = engine_del_actors, ma = model_del_actors;
    std::sort(ea.begin(), ea.end()); std::sort(ma.begin(), ma.end());
    std::vector<Obj *> eo = engine_del_objs, mo = model_del_objs;   // pointers only - nuvie has freed them already
    std::sort(eo.begin(), eo.end()); std::sort(mo.begin(), mo.end());
    engine_del_actors.clear(); engine_del_objs.clear();
    if(ea != ma || eo != mo)
    {
        char b[160];
        snprintf(b, sizeof(b), "cleanup differs: nuvie deleted %d actors / %d objects, the model %d / %d",
                 (int)ea.size(), (int)eo.size(), (int)ma.size(), (int)mo.size());
        stop(b);
        return;
    }
    // bodies: nuvie deletes each deleted actor's own body objects; the original's body helper (0x1A62D) takes the
    // first matching record at each body square, which can be a neighbouring same-type monster's
    if(!destroyed_bound.empty())
    {
        char b[200]; Obj *o = *destroyed_bound.begin(); int r = obj_record(o);
        snprintf(b, sizeof(b), "deleted bodies differ (%d left): record %d type %x at %d,%d,%d - the original's body helper took another record (overlapping same-type monsters?)",
                 (int)destroyed_bound.size(), r, r >= 0 ? m->objw[r] & 0x3FF : 0, r >= 0 ? m->X(r) : 0, r >= 0 ? m->Y(r) : 0, r >= 0 ? m->Z(r) : 0);
        stop(b); return;
    }
    if(!seq_upd)
    {
        // [U6 orig] plan 109 S7e 3e: a re-read in this window move gave odd ordinals their buffer parent words - the
        // objects follow the model's walk (as after a load / a save)
        if(!m->reader_log.empty())
            { fn_park_reader_children("window"); if(!shadow) return; }
        fn_project("window");
        if(!shadow) return;
        verify();   // plan 109i-40b: inside a vehicle sequence the model is ahead of nuvie (the 0x274B5 prefix)
    }
    if(getenv("U6_OBJLIST_TRACE") && (ea.size() || eo.size()))
        fprintf(stderr, "U6OBJLIST update %d,%d,%d: both deleted %d actors, %d objects\n", x, y, z, (int)ea.size(), (int)eo.size());
    if(aboard_pending && shadow)
    {
        // [U6 orig] plan 107b: 0x1B59D(0x10, 0, roster[i]) after the load's / save's 0x1838C
        aboard_pending = false;
        // [U6 orig] plan 109i-42 §226: 0x14A6A looks at no word - a record 0 parked by 0x274B5 (0x58 on level 0xE) takes
        // the roster too (the selector alias after leaving a vehicle)
        // [U6 orig] plan 109 S15b-2c: the on-map runtime alias saved (0x14EDF:47-51) - the roster goes into record 0 too,
        // and the running game becomes the loaded alias (§208's state, set last)
        Game *g15 = Game::get_game();
        const bool live_alias = !g15->get_party()->is_in_vehicle() && g15->get_player()->u6_alias;
        if(!g15->get_party()->is_in_vehicle() && !live_alias)
            { stop("aboard: the save says aboard, nuvie or record 0 does not"); return; }
        for(size_t i = 0; i < aboard_roster.size(); i++)
        {
            const int r = aboard_roster[i], pf = m->pred_fail;
            const int f0 = m->flags[r], p0 = m->parent(r), w0 = m->objw[r];
            std::vector<int> order0;                         // (plan 109 §480b: the main list's order before the splice)
            for(int q = m->nxt[U6ObjList::SENTINEL], g = 0; q >= 0 && q < U6ObjList::N && g <= U6ObjList::N; q = m->nxt[q], g++) order0.push_back(q);
            const int ic = m->into_container(0x10, 0, r);
            // (plan 109 §413, measurement: each roster record before its 0x1B59D and what the predecessor search did)
            if(getenv("U6_OBJLIST_TRACE") && (ic < 0 || m->pred_fail != pf))
                fprintf(stderr, "U6OBJLIST aboard: roster record %d (flags %02x parent word %d word %04x) into record 0: %s, predecessor %s; BDD8 %d, record 0 next %d\n",
                        r, f0, p0, w0, ic < 0 ? "refused" : "done", m->pred_fail != pf ? "not found" : "found", m->bdd8, m->nxt[0]);
            if(ic < 0)
                { stop("aboard: a roster record could not go into record 0"); return; }
            // [U6 orig] plan 109 §413: 0x14A6A does not test 0x1B59D's predecessor search (as 0x14EDF's second loop, §402):
            // the record is spliced after record 0 without leaving its old place - everything between its run and record
            // 0, record 0 included, is then outside the main list. That cut (no free-L state behind it) is not translated
            const std::vector<char> live1 = m->live_set();
            bool lost_any = false;
            for(size_t q = 0; q < order0.size() && !lost_any; q++) if(!live1[order0[q]]) lost_any = true;
            if(m->pred_fail != pf || lost_any)
            {
                // [U6 orig] plan 109 §480b: 0x14A6A does not test 0x1B59D's predecessor search - r is spliced after record 0
                // (t.next = old(0.next), 0.next = r for r's subtree tail t) without leaving its old place: the run from
                // old(t.next) through record 0 -> r -> ... -> t is outside the main list (codex plan review). The records the
                // main list no longer reaches are cut as the create's are (dropped, F4a-1b's meaning); earlier marks stay.
                // The frame's walk decides their drawing (f4a_frame, record 0 too); the cache rebuild parks cut map objects
                if(m->dropped.empty()) m->dropped.assign(U6ObjList::N, 0);
                int ncut = 0, first = -1, last = -1;
                bool overlap = false;
                {
                    std::vector<int> before;                 // the main list's order before the splice, the ones it lost
                    for(size_t q = 0; q < order0.size(); q++) if(!live1[order0[q]]) before.push_back(order0[q]);
                    for(size_t q = 0; q < before.size(); q++)
                    {
                        const int c = before[q];
                        if(m->on_free_chain(c)) overlap = true;
                        m->dropped[c] = 1; ncut++;
                        if(first < 0) first = c;
                        last = c;
                    }
                }
                // (codex: a later member's 0x1B59D can unlink a live record into the cut record 0 without a missed search -
                // its subtree leaves the main list too)
                if(ncut == 0 || !m->dropped[0] || (m->pred_fail == pf && !f4a_active))
                    { stop("aboard: unsupported cut topology (0x1B59D's missed predecessor did not cut record 0's part of the list)"); return; }
                if(overlap)
                    { stop("aboard: the load's cut overlaps a free chain (not translated)"); return; }
                m->pred_fail = pf;                           // (the original's expected miss)
                m->f4a_dropped_actors = m->f4a_dropped_objs = 0;
                for(int q = 0; q < U6ObjList::N; q++) if(m->dropped[q]) { if(q < 0x100) m->f4a_dropped_actors++; else m->f4a_dropped_objs++; }
                m->f4a_first = first; m->f4a_last = last;
                f4a_active = true;
                if(getenv("U6_OBJLIST_TRACE"))
                    fprintf(stderr, "U6OBJLIST aboard: roster record %d spliced after record 0 without leaving its place - %d records cut out of the main list (%d actor, %d object records)\n",
                            r, ncut, m->f4a_dropped_actors, m->f4a_dropped_objs);
            }
        }
        if(model_broken())
            { stop("aboard: undefined behaviour putting the roster into record 0"); return; }
        if(live_alias)
        {
            g15->get_party()->u6_set_in_vehicle_raw(true); // passive, as the §208 load (no music / combat / worktype)
            g15->get_party()->hide();
            g15->get_player()->u6_alias = false;            // Party::in_vehicle carries 2C54 == 8E50 now
        }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST aboard: %d roster records into record 0\n", (int)aboard_roster.size());
    }
}

/* [U6 orig] plan 107b: 0x14EDF's first loop when aboard - each roster record relocated from record 0's inventory onto
 * the party's square with ds:06E6 = 1 (movement flag bit 3 cleared, then 0x12F9B: a damaging terrain tile or object
 * there would hurt the member - refused). live: nuvie's movement flags take the cleared bit. */
bool U6ObjListBridge::aboard_out(U6ObjList::Mem &x, const std::vector<int> &roster, int z, int y, int lx, bool live, std::string &why)
{
    ActorManager *am = Game::get_game()->get_actor_manager();
    int tt = terrain_tile(x, z, y, lx);
    if(tt < 0 || tt >= 0x800 || (tf[tt] & 8))
        { why = "save aboard: the party's square is damaging terrain (0x12F9B)"; return false; }
    for(int r = x.first_at(z, y, lx, &tf[0x800], &basetile[0]); r >= 0; r = x.next_at())
    {
        int t = basetile[x.objw[r] & 0x3FF] + (x.objw[r] >> 10);
        if(t < 0 || t >= 0x800 || (tf[t] & 8))
            { why = "save aboard: a damaging object on the party's square (0x12F9B)"; return false; }
    }
    uint8_t mf[0x100];
    for(int i = 0; i < 0x100; i++) { Actor *a = am->get_actor((uint8)i); mf[i] = a ? a->get_movement_flags() : 0; }
    int k = x.dat06e6;
    uint8_t *mfp = x.move_flags;
    x.dat06e6 = 1; x.move_flags = mf;
    aboard_passed = 0;
    for(size_t i = 0; i < roster.size(); i++)
    {
        const int pf = x.pred_fail;
        if(x.relocate(roster[i], z, y, lx) < 0)
        {
            // [U6 orig] plan 109 §403: 0x14EDF does not test 0x1B26F's return (0x14F13-0x14F18). A roster record cut out
            // of the main list (free L F4a) has no predecessor from its parent 0 (0x1AB25): 0x1B392-0x1B399 return with
            // nothing written and the loop goes on - on the trial's copy only so far (the live save is not translated)
            if(!live && x.pred_fail == pf + 1 && !x.dropped.empty() && x.dropped[roster[i]])
                { x.pred_fail = pf; aboard_passed++; continue; }
            why = "save aboard: a roster record could not be relocated"; break;
        }
    }
    x.dat06e6 = k; x.move_flags = mfp;
    if(!why.empty())
        return false;
    if(live)
        for(size_t i = 0; i < roster.size(); i++)
        {
            Actor *a = am->get_actor((uint8)roster[i]);
            if(a) a->set_movement_flags(mf[roster[i]]);
            // [U6 orig] plan 109i-42 §215: 0x1B26F puts the member on the square; nuvie's hidden member takes it too (after a
            // boarding it is there already; in the selector alias the load left each on its own square)
            if(a) a->u6_place((uint16)x.X(roster[i]), (uint16)x.Y(roster[i]), (uint8)x.Z(roster[i]));   // the relocated record's square
        }
    return true;
}

/* U6_OBJLIST_DUMP=<prefix>: <prefix>_<tag>.bin = next[N] (int16), flags[N], pos[3N], objw[N], qty[N] (LE),
 * then actor_free, actor_free_n, obj_free, obj_free_n, bdd8, bbc8, bbca (int32) - compared by
 * tools/compare/u6_objlist_bridge_check.py with the Python model and the dosbox-x dumps. */
void U6ObjListBridge::dump(const char *tag)
{
    const char *pre = getenv("U6_OBJLIST_DUMP");
    if(!pre || !m)
        return;
    std::string name = std::string(pre) + "_" + tag + ".bin";
    FILE *f = fopen(name.c_str(), "wb");
    if(!f)
        return;
    for(int i = 0; i < U6ObjList::N; i++) { uint8 b[2] = { (uint8)(m->nxt[i] & 0xFF), (uint8)((m->nxt[i] >> 8) & 0xFF) }; fwrite(b, 1, 2, f); }
    fwrite(m->flags, 1, U6ObjList::N, f);
    fwrite(m->pos, 1, 3 * U6ObjList::N, f);
    for(int i = 0; i < U6ObjList::N; i++) { uint8 b[2] = { (uint8)(m->objw[i] & 0xFF), (uint8)(m->objw[i] >> 8) }; fwrite(b, 1, 2, f); }
    for(int i = 0; i < U6ObjList::N; i++) { uint8 b[2] = { (uint8)(m->qty[i] & 0xFF), (uint8)(m->qty[i] >> 8) }; fwrite(b, 1, 2, f); }
    sint32 g[7] = { m->actor_free, m->actor_free_n, m->obj_free, m->obj_free_n, m->bdd8, m->bbc8, m->bbca };
    for(int i = 0; i < 7; i++) { uint32 v = (uint32)g[i]; uint8 b[4] = { (uint8)v, (uint8)(v >> 8), (uint8)(v >> 16), (uint8)(v >> 24) }; fwrite(b, 1, 4, f); }
    fclose(f);
}

// ---- transactions and hooks ---------------------------------------------------------------------------------

void U6ObjListBridge::txn_begin(U6ObjListTxn kind, Actor *a)
{
    door_flush();                                        // plan 109b: a pending 0x27D71(a, 0) comes first
    Txn t; t.kind = kind; t.actor = a;
    txns.push_back(t);
}

void U6ObjListBridge::txn_end()
{
    if(!txns.empty())
        txns.pop_back();
}

// the object and the open transactions, for an "outside a translated operation" stop (plan 101 diagnostics)
static std::string u6ol_outside(const char *what, Obj *o, const std::vector<int> &kinds, int mover)
{
    char b[200];
    std::string k;
    for(size_t i = 0; i < kinds.size(); i++) { char c[8]; snprintf(c, sizeof(c), "%s%d", i ? "," : "", kinds[i]); k += c; }
    snprintf(b, sizeof(b), "%s (object type %x frame %d at %d,%d,%d; transactions [%s], mover %d)", what, o ? o->obj_n : 0,
             o ? o->frame_n : 0, o ? o->x : 0, o ? o->y : 0, o ? o->z : 0, k.c_str(), mover);
    return b;
}

/* inside an egg hatch, a construction, the moongate update or the cleanup every structural change is part of the
 * operation the transaction mirrors; inside a bare move or facing (plan 102a) only the actor's own body objects may
 * be lifted */
bool U6ObjListBridge::allowed(Obj *o)
{
    if(txns.empty())
        return false;
    for(size_t i = 0; i < txns.size(); i++)
        if(txns[i].kind != U6OL_MOVE && txns[i].kind != U6OL_FACE)
            return true;
    Actor *a = txns.back().actor;
    std::list<Obj *> *l = a ? a->get_surrounding_obj_list() : NULL;
    if(l)
        for(std::list<Obj *>::iterator it = l->begin(); it != l->end(); it++)
            if(*it == o)
                return true;
    return false;
}

void U6ObjListBridge::hook_map_add(Obj *o)
{
    if(!shadow)
        return;
    if(con_actor)
        con_map_added.push_back(o);
    if(in_txn(U6OL_REST) && o->obj_n == OBJ_U6_CAMPFIRE && obj_record(o) < 0)
    {
        // [U6 orig] plan 109i-43-1: 0x3A475 0x1A80C(q 1, frame 1, 0xFD, the centre, flags 0) = 0x1A867(z, y, x, 1, 0, 0x4FD)
        // (flags |= 0x20 there; 0x3A47F sets it again)
        mirror_create_on_map(o, o->z, o->y, o->x, 1, 0, 0x4FD);
        return;
    }
    if(in_txn(U6OL_MOONGATE) && o->obj_n == 0x55 && obj_record(o) < 0)
    {
        // [U6 orig] 0x131CA creates a missing gate with 0x1A867(z, y, x, 0, 0, 0x455)
        mirror_create_on_map(o, o->z, o->y, o->x, 0, 0, 0x455);
        return;
    }
    if(!allowed(o))
        stop(u6ol_outside("an object was put on the map outside a translated operation", o, txn_kinds(), txn_mover()));
}

void U6ObjListBridge::hook_map_remove(Obj *o)
{
    if(!shadow)
        return;
    if(in_txn(U6OL_MOONGATE) && o->obj_n == 0x55)
    {
        int r = obj_record(o);
        if(r < 0 || m->find_type(o->y, o->x, 0x55) != r)
            { stop("moongate: nuvie removed another gate record than 0x131CA would"); return; }
        if(!m->del(r))
            { stop("model: the original would hang deleting this record (0x1AC65 cannot spill a child)"); return; }
        bind_events();
        return;
    }
    if(!allowed(o))
        stop(u6ol_outside("an object was taken off the map outside a translated operation", o, txn_kinds(), txn_mover()));
}

void U6ObjListBridge::hook_inv_add(Actor *a, Obj *o, Obj *container)
{
    if(!shadow)
        return;
    if(con_actor && a == con_actor && container == NULL)
        { Item it = { o, NULL, o->status }; con_items.push_back(it); }
    if(!allowed(o))
        stop(u6ol_outside("an inventory add outside a translated operation", o, txn_kinds(), txn_mover()));
}

void U6ObjListBridge::hook_cont_add(Obj *container, Obj *o)
{
    if(!shadow)
        return;
    if(con_actor)
        for(size_t i = 0; i < con_items.size(); i++)
            if(con_items[i].obj == container)
                { Item it = { o, container, o->status }; con_items.push_back(it); break; }
    if(!allowed(o))
        stop(u6ol_outside("a container add outside a translated operation", o, txn_kinds(), txn_mover()));
}

void U6ObjListBridge::hook_inv_remove(Actor *a, Obj *o)
{
    if(shadow && !allowed(o))
        stop(u6ol_outside("an inventory remove outside a translated operation", o, txn_kinds(), txn_mover()));
}

void U6ObjListBridge::hook_cont_remove(Obj *container, Obj *o)
{
    if(shadow && !allowed(o))
        stop(u6ol_outside("a container remove outside a translated operation", o, txn_kinds(), txn_mover()));
}

void U6ObjListBridge::hook_destroy(Obj *o)
{
    if(shadow && cmd_on)
        cmd_destroyed.push_back(std::make_pair(o, obj_record(o)));
    if(shadow && in_txn(U6OL_VEHICLE))
    {
        // an object without a record (a temporary actor's leftover cleaned by nuvie's update) is nuvie's own, as
        // outside a transaction; only bound objects and the boarded vehicle count
        if(obj_record(o) >= 0 || o == veh_obj)
            veh_destroyed.push_back(o);
        if(o == veh_obj && obj_record(o) < 0)
            return;                                      // boarding: its record's deletion is already bound (plan 107)
    }
    if(shadow && in_txn(U6OL_HORSE))
    {
        if(obj_record(o) >= 0 || o == hm_old_body)
            hm_destroyed.push_back(o);
        if(o == hm_old_body && obj_record(o) < 0)
            return;                                      // dismount: its record's deletion is already bound (plan 108)
    }
    // the binding stays until the model's own delete event (the cleanup compares pointers after nuvie freed them)
    if(shadow && obj_record(o) < 0)
    {
        // [U6 orig] plan 104: an object of a written-out block is not in the original's memory: nothing can delete
        // it there. Its pointer would stay in the block's list (blk_objs) for the next load and the save.
        for(std::map<int, std::vector<Obj *> >::iterator it = blk_objs.begin(); it != blk_objs.end(); it++)
            for(size_t k = 0; k < it->second.size(); k++)
                if(it->second[k] == o)
                {
                    it->second[k] = NULL;
                    char b[160];
                    snprintf(b, sizeof(b), "an object of the written-out block %d was destroyed (type %x)", it->first, o->obj_n);
                    stop(b);
                    return;
                }
    }
    if(!shadow || obj_record(o) < 0)
        return;
    if(!allowed(o))
    {
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST destroyed outside: record %d type %x parked %d\n", obj_record(o), o->obj_n, (int)fn_is_parked(o));
        stop("a bound object was destroyed outside a translated operation"); return;
    }
    destroyed_bound.insert(o);
}

static int u6_objw(Obj *o) { return (o->obj_n & 0x3FF) | ((o->frame_n & 0x3F) << 10); }
static int u6_qword(Obj *o) { return o->obj_n == 0x58 ? (o->qty & 0xFFFF) : ((o->qty & 0xFF) | ((o->quality & 0xFF) << 8)); }

/* [U6 orig] 0x363E9: 0x1AA00 takes the head of the actor free chain - nuvie's number must be the same */
unsigned long long U6ObjListBridge::construct_begin(Actor *a, bool from_egg)
{
    note_actor_lifetime(a->get_actor_num());
    if(!shadow)
        return 0;
    if(con_actor)
        { stop("a monster constructed while constructing another (non-egg tangle vines)"); return 0; }
    uint16 t = a->get_obj_n();
    if(!from_egg && (t == 0x19D || t == 0x16D))
        { stop("silver serpent / tangle vine pod created outside egg hatching"); return 0; }
    if(!(hd_horse >= 0 && hd_no_room) && (a->get_x() == 0 || a->get_y() == 0) && (t == 0x19B || t == 0x176 || t >= 0x1AA))
        { stop("large monster created at coordinate 0 (nuvie makes no body there)"); return 0; }
    if(hd_horse >= 0)
    {
        // [U6 orig] plan 108: the dismount's 0x363E9 already made this horse in the model (0x34D79, then relocated)
        bool at = hd_no_room ? a->get_x() == 0 && a->get_y() == 0 && a->get_z() == m->level && m->objw[hd_horse] == 0
                  : m->X(hd_horse) == a->get_x() && m->Y(hd_horse) == a->get_y() && m->Z(hd_horse) == a->get_z();
        if(a->get_actor_num() != hd_horse || t != 0x1AE || !at)
            { stop("dismount: nuvie's horse is not the model's"); return 0; }
        con_actor = a; con_egg = false; con_items.clear(); con_map_added.clear();
        con_depth = txns.size(); con_token = ++con_serial;
        txn_begin(U6OL_CONSTRUCT, a);
        return con_token;
    }
    if(m->actor_free != a->get_actor_num())
    {
        char b[160];
        snprintf(b, sizeof(b), "temporary actor number differs from the original free chain (nuvie %d, model head %d, next %d, count %d)",
                 a->get_actor_num(), m->actor_free, m->actor_free >= 0 ? m->nxt[m->actor_free] : -1, m->actor_free_n);
        stop(b);
        return 0;
    }
    // plan 109 free L: 0x1AA00 takes the actor free list's head - a record of the main list there is not translated
    if(m->actor_free >= 0 && m->reachable(m->actor_free))
        { stop("model: a construction's actor record is a live record (not translated)"); return 0; }
    int r = m->create_actor(a->get_z(), a->get_y(), a->get_x(), t);
    if(r != a->get_actor_num())
        { stop("model create_actor failed"); return 0; }
    // [U6 orig] 0x363E9 writes the first frame right after 0x1AA00 (plan 102a): 19 for 0x16A / 0x1A8, 6 for >= 0x1AA, else
    // the word as passed (0). The body helper 0x1A62D finds the body by the head's tile, so an egg monster deleted in its
    // own hatch needs it before any payload sync.
    int f0 = (t == 0x16A || t == 0x1A8) ? 19 : (t >= 0x1AA ? 6 : 0);
    m->objw[r] = (t & 0x3FF) + (f0 << 10);
    if(a->get_frame_n() != f0)
        { stop("constructed monster: nuvie's first frame differs from 0x363E9"); return 0; }
    con_actor = a; con_egg = from_egg; con_items.clear(); con_map_added.clear();
    con_depth = txns.size(); con_token = ++con_serial;
    txn_begin(U6OL_CONSTRUCT, a);
    return con_token;
}

/* [U6 orig] 0x363E9 after 0x1AA00: the body records (dragon N,S,W,E / hydra direction 0..7 / split body east, temp
 * bit cleared), then 0x3600E's equipment, each 0x1A968 right after its parent - in nuvie's creation order */
void U6ObjListBridge::construct_abort(const CallOwner &owner, unsigned long long token)
{
    if(!owner.same() || !token || con_token != token) return;
    if(con_depth < txns.size() && txns[con_depth].kind == U6OL_CONSTRUCT && txns[con_depth].actor == con_actor)
        txns.erase(txns.begin()+con_depth);
    else if(shadow) stop("constructor abort lost its owned transaction");
    con_actor = NULL; con_token = 0; con_depth = 0;
    con_items.clear(); con_map_added.clear();
}

void U6ObjListBridge::construct_end(Actor *a, unsigned long long token)
{
    if(!token || con_token != token || con_actor != a)
        { if(shadow) stop("constructor finish lost its owned context"); return; }
    if(con_depth >= txns.size() || txns[con_depth].kind != U6OL_CONSTRUCT || txns[con_depth].actor != a)
        { if(shadow) stop("constructor finish lost its owned transaction"); return; }
    txns.erase(txns.begin()+con_depth);
    // Captures belong to this finish, including every unsupported early return.
    std::vector<Item> items; items.swap(con_items);
    std::vector<Obj *> map_added; map_added.swap(con_map_added);
    con_actor = NULL; con_token = 0; con_depth = 0;
    if(!shadow) return;
    uint16 t = a->get_obj_n();
    if(hd_horse >= 0 && hd_no_room)
    {
        // 34D79 still runs the constructor/statistics/raw writer before No room deletes the horse.
        // Its body has no surviving engine object; the model already retained its create/delete/free history.
        if(a->get_surrounding_obj_list() || !items.empty() || !map_added.empty())
            { stop("dismount: transient horse unexpectedly owns body/equipment/map objects"); return; }
        hd_horse = -1;
        return;
    }
    std::vector<std::pair<int, int> > off;
    static const int dx8[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, dy8[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    if(t == 0x19B) { off.push_back(std::make_pair(0, -1)); off.push_back(std::make_pair(0, 1)); off.push_back(std::make_pair(-1, 0)); off.push_back(std::make_pair(1, 0)); }
    else if(t == 0x176) { for(int d = 0; d < 8; d++) off.push_back(std::make_pair(dx8[d], dy8[d])); }
    else if(t >= 0x1AA) off.push_back(std::make_pair(1, 0));
    std::list<Obj *> *l = a->get_surrounding_obj_list();
    std::vector<Obj *> bodies;
    if(l) bodies.assign(l->begin(), l->end());
    if(bodies.size() != off.size())
        { stop("constructed monster: nuvie's body count differs from 0x363E9"); return; }
    if(hd_horse >= 0)
    {
        // plan 108: the model's body record (made at 1,0 and moved with the horse) takes nuvie's new body object
        int hb = hd_body;
        hd_horse = -1;
        bool fresh = false;
        for(size_t i = 0; i < map_added.size(); i++) if(map_added[i] == bodies[0]) fresh = true;
        if(!fresh || hb < 0 || m->X(hb) != bodies[0]->x || m->Y(hb) != bodies[0]->y || m->Z(hb) != bodies[0]->z
           || (m->objw[hb] & 0x3FF) != bodies[0]->obj_n || !items.empty())
            { stop("dismount: nuvie's new horse body is not the model's body record"); return; }
        m->objw[hb] = u6_objw(bodies[0]);
        bind(hb, bodies[0]);
        items.clear(); map_added.clear();
        return;
    }
    int mask = a->get_z() == 0 ? 0x3FF : 0xFF;
    std::vector<bool> used(bodies.size(), false);
    for(size_t k = 0; k < off.size(); k++)
    {
        int bx = (a->get_x() + off[k].first) & mask, by = (a->get_y() + off[k].second) & mask;
        int found = -1;
        for(size_t i = 0; i < bodies.size(); i++)
            if(!used[i] && bodies[i]->x == bx && bodies[i]->y == by && bodies[i]->z == a->get_z()) { found = (int)i; break; }
        if(found < 0)
            { stop("constructed monster: a body is not where 0x363E9 puts it"); return; }
        bool fresh = false;
        for(size_t i = 0; i < map_added.size(); i++) if(map_added[i] == bodies[found]) fresh = true;
        if(!fresh)
            { stop("constructed monster: nuvie reused an existing object as body (0x363E9 always creates one)"); return; }
        used[found] = true;
        const int fc0 = m->free_collide, fr0 = m->f4a_front, bk0 = m->f4a_back, ct0 = -1;
        m->f4d_taken = -1;
        m->f4c_taken = -1;                               // (plan 109 §407: per create)
        int r = m->create_on_map(a->get_z(), by, bx, 0, 1, u6_objw(bodies[found]));
        // plan 109 free L: past the junction 0x1A867 hands out L, live or cut records (U6ObjList.h create_on_map: live ones
        // count in free_collide, L / cut ones in the F4a / F4c / F4d marks) - mirror_create_on_map translates those for a
        // map create; for a body, not translated: a stop before the record is bound
        if(r >= 0 && (m->free_collide != fc0 || m->f4a_front != fr0 || m->f4a_back != bk0))
            { stop("model: a construction took L, a live or a cut record (the free chain runs through record 0 since the switch's free L: not translated)"); return; }
        (void)ct0;
        if(r >= 0 && m->f4c_taken == r)
        {
            // [U6 orig] plan 109 §420: the body's 0x1A867 took a cut ACTOR record (a party member aboard) - the part's flags,
            // square, word and quantity are written into that record (representation B, as a map create's: f4c_take_actor);
            // 0x363E9 clears its temporary bit like any part's. The monster has no such part afterwards: 0x1A62D picks
            // records >= 0x100 only, so the record is never moved as its body. A serpent segment stays f4c_take_actor's stop
            Obj *bo2 = bodies[found];
            // (plan 109 §424: f4c_take_actor's own stops, before the part is detached)
            if(bo2->obj_n == OBJ_U6_SILVER_SERPENT || !Game::get_game()->get_actor_manager()->get_actor((uint8)r))
                { stop("free L: a construction's body took an actor record for a serpent segment or without an actor (not translated)"); return; }
            l->remove(bo2);
            bo2->set_actor_obj(false);
            m->flags[r] &= 0xDF;
            f4c_take_actor(bo2, r, a->get_z(), by, bx, m->objw[r]);
            if(!shadow) return;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST construct %d: the body at %d,%d took party member record %d (the member is that part's record now; no body part for the monster)\n", a->get_actor_num(), bx, by, r);
            continue;
        }
        if(r >= 0 && m->f4d_taken == r)
        {
            // [U6 orig] plan 109 §408: the body's 0x1A867 took a cut object record - as a map create's (F4c-2d): the record's
            // old object is gone, its children stay cut (held); the body object is the record's now
            if(!f4d_old_gone(r, bodies[found]) || !shadow)
                return;
            m->flags[r] &= 0xDF;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST construct %d: body record %d type %x took a cut object record (its old object gone)\n", a->get_actor_num(), r, bodies[found]->obj_n);
            continue;
        }
        if(r < 0)
        {
            // [U6 orig] plan 109i-40e-2a: 0x1A867 found the pool empty - 0x363E9 skips that body (0x36642 / 0x365D0 /
            // 0x365F6 / 0x3661C / 0x3668C) and goes on; nuvie's body object for it goes away
            Obj *o = bodies[found];
            l->remove(o);
            o->set_actor_obj(false);
            txn_begin(U6OL_CONSTRUCT, a);
            Game::get_game()->get_obj_manager()->remove_obj_from_map(o);
            delete_obj(o);
            txn_end();
            if(!shadow) return;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST construct %d: no record for the body at %d,%d - skipped\n", a->get_actor_num(), bx, by);
            continue;
        }
        m->flags[r] &= 0xDF;
        bind(r, bodies[found]);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST construct %d: body record %d type %x\n", a->get_actor_num(), r, bodies[found]->obj_n);
    }
    for(size_t i = 0; i < items.size(); i++)
    {
        const Item &it = items[i];
        int par = it.parent ? obj_record(it.parent) : a->get_actor_num();
        if(par < 0) { stop("constructed monster: equipment container without a record"); return; }
        const int fc0 = m->free_collide;
        // plan 109 F4c-1: a cut object record next on the free chain (the classification create_in makes) - its old object
        // must be the held one (parked), checked before anything changes
        int cut = -1; Obj *old = NULL;
        if(m->obj_free_n >= 1 && m->free_link >= 0 && m->obj_free >= 0x100 && m->alloc_kind(m->obj_free, NULL) == 5)
        {
            cut = m->obj_free; old = rec_obj[cut];
            if(old && !f4a_parked.count(old))
                { stop("free L: a construction took a cut record whose object is not held (not translated)"); return; }
        }
        m->f4d_taken = -1;
        int r = m->create_in(par, u6_qword(it.obj), it.status & 0xDF, u6_objw(it.obj));
        if(r < 0) { stop("model: no free record for equipment"); return; }
        if(cut >= 0 && r == cut && m->f4d_taken == r && m->free_collide == fc0 + 1)
        {
            // [U6 orig] plan 109 F4c-1: 0x1A968 wrote the equipment into the cut record - its old object is gone, the old
            // children keep r as their parent word but stay cut (create_in's nxt[i] = nxt[par]): held, still bound (F4d)
            m->free_collide--;                          // (the accepted take: not a broken model)
            bind(r, it.obj);
            if(old)
            {
                txn_begin(U6OL_CLEANUP);
                std::vector<Obj *> kids;
                for(U6Link *k = old->container ? old->container->start() : NULL; k; k = k->next) kids.push_back((Obj *)k->data);
                for(size_t q = 0; q < kids.size(); q++)
                {
                    old->container->remove(kids[q]);
                    f4a_holder->container->add(kids[q]);
                    kids[q]->set_in_container(f4a_holder);
                    f4a_parked.insert(kids[q]);
                }
                Game::get_game()->get_obj_manager()->unlink_from_engine(old, false);
                f4a_parked.erase(old); f4a_hide.erase(old); f4a_skip_seen.erase(old);
                delete_obj(old);
                txn_end();
                if(!shadow) return;
            }
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST construct %d: item record %d type %x parent %d took a cut record (old object %s)\n",
                        a->get_actor_num(), r, it.obj->obj_n, par, old ? "deleted, its children held" : "none");
            continue;
        }
        // plan 109 free L: 0x1A968 past the junction (create_in counts L, live and cut records) - not translated
        if(m->free_collide != fc0)
            { stop("model: a construction took L, a live or a cut record (the free chain runs through record 0 since the switch's free L: not translated)"); return; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST construct %d: item record %d type %x parent %d\n", a->get_actor_num(), r, it.obj->obj_n, par);
        if(getenv("U6_OBJLIST_TRACE") && rec_obj[r] && rec_obj[r] != it.obj)
        {   // (measurement, plan 109 F4c-1: the allocation reached a record nuvie still binds)
            Obj *old = rec_obj[r]; std::string kl;
            for(U6Link *q = old->container ? old->container->start() : NULL; q && kl.size() < 120; q = q->next)
            { char e[32]; snprintf(e, sizeof(e), " %x:%d", ((Obj *)q->data)->obj_n, obj_record((Obj *)q->data)); kl += e; }
            fprintf(stderr, "U6OBJLIST construct %d: record %d was bound to type %x (loc %d at %d,%d,%d) holding:%s; model kind %d next %d first child %d\n",
                    a->get_actor_num(), r, old->obj_n, old->get_engine_loc(), old->x, old->y, old->z, kl.c_str(), m->alloc_kind(r, NULL), m->nxt[r], m->first_child(r));
        }
        bind(r, it.obj);
    }
    items.clear(); map_added.clear();
}

/* [U6 orig] 0x1B26F for a moved actor: the model moves the head and, through 0x1A62D / 0x1A17E, its body records;
 * afterwards nuvie's body objects are re-bound to the model's records (a serpent's segment records rotate: the
 * tail record becomes the first segment, sequence numbers shift by one) */
/* [U6 orig] plan 109b: 0x27D71(a, flag) on the model (U6Door.h), its door frames and passthrough moves put on nuvie's
 * objects inside a transaction */
bool U6ObjListBridge::door_apply(int a, int flag)
{
    if(!shadow)
        return false;
    // the doors' and passthroughs' words at the actor's square from nuvie (not sync_payload: actor_moved keeps the old
    // frames of body records for the body helpers until its relocation)
    {
        int z = m->pos[3 * a + 2] >> 4;
        for(int r = m->first_at(z, m->Y(a), m->X(a), &tf[0x800], &basetile[0]); r >= 0; r = m->next_at())
        {
            int t = m->objw[r] & 0x3FF;
            if(r >= 0x100 && rec_obj[r] && ((t >= 0x129 && t <= 0x12C) || t == 0x116 || t == 0x118))
                m->objw[r] = u6_objw(rec_obj[r]);
        }
    }
    U6Door::State ds;
    ds.m = m; ds.cz = m->level;
    U6Door::npc_door(ds, a, flag);
    if(ds.undefined || model_broken())
        { stop("door: undefined behaviour in the model (0x27D71)"); return false; }
    if(ds.changed.empty())
        return true;
    ObjManager *om = Game::get_game()->get_obj_manager();
    txn_begin(U6OL_COMMAND);
    for(size_t i = 0; i < ds.changed.size() && shadow; i++)
    {
        int r = ds.changed[i];
        Obj *o = rec_obj[r];
        if(!o)
            { stop("door: a changed record has no object"); break; }
        if(o->x != m->X(r) || o->y != m->Y(r) || o->z != m->Z(r))
            om->move(o, m->X(r), m->Y(r), m->Z(r));
        o->frame_n = m->objw[r] >> 10;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST door %d flag %d: record %d type %x frame %d at %d,%d\n", a, flag, r, o->obj_n, o->frame_n, o->x, o->y);
    }
    txn_end();
    bind_events();
    return shadow;
}

void U6ObjListBridge::door_flush()
{
    if(door_pending < 0)
        return;
    int a = door_pending;
    door_pending = -1;
    door_apply(a, 0);
}

/* [U6 orig] plan 109 S15b-2d-2: the on-foot alias with T = record 0 - the original moves record 0 itself (0x2787E on
 * roster[2C54]): nuvie's actor 0 takes the model's record 0 (square, level, word / frame; hidden, no map insertion -
 * after a voyage 0x274B5 parked it as 0x58 at (X & 0xFF, Y & 0xFF, 0xE); the start save's 0x1A0 at 0,0,0) */
bool U6ObjListBridge::alias_record0_project(Actor *a0)
{
    if(!shadow || !a0 || a0->get_actor_num() != 0)
        return false;
    if(m->flags[0] & 0x18)
        { stop("alias T = 0: record 0 is not on the map (not translated)"); return false; }
    a0->u6_place((uint16)m->X(0), (uint16)m->Y(0), (uint8)m->Z(0));
    a0->set_obj_n(m->objw[0] & 0x3FF);
    a0->set_frame_n(m->objw[0] >> 10);
    alias_record0_visibility(a0);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST alias T = 0: actor 0 takes record 0 (word %x at %d,%d,%d)\n", m->objw[0], m->X(0), m->Y(0), m->Z(0));
    return true;
}

/* [U6 orig] plan 109 S15b-2d-3: the renderer (0x19DCD / 0x1CB82) draws record 0 as any actor - on the current level, on
 * the map, (!(flags & 2) || status & 0x80) and not movement flag 0x10 */
void U6ObjListBridge::alias_record0_visibility(Actor *a0)
{
    if(!shadow || !a0)
        return;
    bool vis = (m->flags[0] & 0x18) == 0 && m->Z(0) == m->level && (!(m->flags[0] & 2) || (m->astat[0] & 0x80))
               && !(a0->get_movement_flags() & 0x10);
    if(vis) a0->show(); else a0->hide();
}

void U6ObjListBridge::actor_moved(Actor *a, bool door_step, bool player_commit)
{
    door_done = false;
    moved_step = -1;
    door_flush();
    if(!shadow)
        return;
    int id = a->get_actor_num();
    if(id == 0 && ghost0)
        { stop("vehicle: record 0 left on the map as the vehicle the party left moves (plan 107d: not translated)"); return; }
    if(id == 0 && f4a_active && !m->dropped.empty() && m->dropped[0] && !m->reachable(0))
        { stop("free L: record 0 cut out of the main list (the load's 0x1B59D, §480b) moves (not translated)"); return; }
    if(f4c_slime.count(id))
    {   // [U6 orig] plan 109 §445: its 0x1B26F follows the parent path (flags 0x08: the position word as a record) - not translated
        stop("free L: a slime split off a contained member record moves (its record has the contained bit in a map run: not translated)");
        return;
    }
    // [U6 orig] plan 107: aboard, the roster's records are in record 0's inventory - nuvie drags its hidden members
    // along (Party::move), the original does not move them
    if(id > 0 && id < 0x100 && (m->flags[id] & 0x18) != 0 && m->parent(id) == 0
       && Game::get_game()->get_party()->is_in_vehicle() && Game::get_game()->get_party()->contains_actor(a))
        return;
    if(id == 0 && veh_leave)
        return;                                          // leaving: the model parked record 0 on level 0xE
    if(hm_rider == a && (m->flags[id] & 0x18) == 0 && m->X(id) == a->get_x() && m->Y(id) == a->get_y() && m->Z(id) == a->get_z())
    {
        moved_step = id;                                 // mounting: 0x34AC1 already relocated the rider there; that
        return;                                          // 0x1B26F's end 0x1B578 runs 0x12F9B (plan 109i-18)
    }
    if(veh_leave && (m->flags[id] & 0x18) == 0 && m->X(id) == a->get_x() && m->Y(id) == a->get_y() && m->Z(id) == a->get_z())
        return;                                          // leaving: 0x185BE's first loop already put it there
    // [U6 orig] plan 109 S15b-2d-2: the alias's step of record 0 (0x2787E's 0x1B26F onto 2C5A, from the parked level 0xE)
    Player *pl0 = Game::get_game()->get_player();
    const bool alias_t0 = id == 0 && player_commit && pl0->u6_alias && pl0->get_actor() == a;
    // [U6 orig] plan 109 S4b(d): aboard a record 0 of any word (section 225's castle object) 0x2787E walks it as any record
    const bool word0 = id == 0 && player_commit && pl0->get_actor() == a && word0_aboard();
    if(!alias_t0 && ((id == 0 && !vehicle_aboard_model() && !word0) || a->get_obj_n() == 0))
        { stop("vehicle actor / actor without a type moved"); return; }
    // [U6 orig] plan 107d: aboard, the vehicle only steps (0x2787E); a jump outside a translated operation is a
    // teleport the original does as 0x18668 (the roster out of record 0) - a fallback to Player::move's stop
    if(id == 0 && !alias_t0 && !word0 && txns.empty() && !cmd_on)
    {
        int z = a->get_z(), mk = z == 0 ? 0x3FF : 0xFF, n = mk + 1;
        int dx = (a->get_x() - m->X(0)) & mk, dy = (a->get_y() - m->Y(0)) & mk;
        if(dx > n / 2) dx = n - dx;
        if(dy > n / 2) dy = n - dy;
        if(z != m->Z(0) || dx > 1 || dy > 1)
            { vehicle_untranslated("the vehicle actor jumped while aboard (0x18668 aboard; plan 107d)"); return; }
    }
    std::list<Obj *> *l = a->get_surrounding_obj_list();
    std::vector<Obj *> bodies;
    if(l) bodies.assign(l->begin(), l->end());
    if(player_commit)
    {
        std::set<Obj *> seen;
        std::set<int> records;
        ActorManager *am = Game::get_game()->get_actor_manager();
        for(size_t i = 0; i < bodies.size(); ++i)
        {
            Obj *o = bodies[i];
            if(!o || destroyed_bound.count(o))
                { stop("Player relocation: a body is missing or destroyed"); return; }
            int r = obj_record(o);
            if(r < 0x100 || r >= U6ObjList::N || rec_obj[r] != o || !seen.insert(o).second || !records.insert(r).second
               || !o->is_actor_obj() || !o->is_on_map() || (m->flags[r] & 0x18) || (m->objw[r] & 0x3FF) != o->obj_n)
                { stop("Player relocation: invalid or duplicate body ownership"); return; }
            for(int k = 0; k < 0x100; ++k)
            {
                Actor *other = am->get_actor((uint8)k);
                std::list<Obj *> *parts = other && other != a ? other->get_surrounding_obj_list() : NULL;
                if(parts && std::find(parts->begin(), parts->end(), o) != parts->end())
                    { stop("Player relocation: another actor owns a body"); return; }
            }
        }
    }
    m->objw[id] = u6_objw_actor(a);
    std::vector<int> recs;
    for(size_t i = 0; i < bodies.size(); i++)
    {
        int r = obj_record(bodies[i]);
        if(r < 0) { stop("a moved actor's body object has no record"); return; }
        // frames (direction) are nuvie's payload - except a silver serpent's segments: nuvie has already moved and
        // re-framed them, and 0x1A17E follows the chain by the old frames (the model's, equal to nuvie's since the
        // last step put them on nuvie; plan 102d)
        if(a->get_obj_n() != 0x19D)
            m->objw[r] = u6_objw(bodies[i]);
        recs.push_back(r);
    }
    // [U6 orig] plan 109b: 0x29046 / 0x291E0 call 0x27D71(a, 1) on the old square before the relocation
    if(door_step)
    {
        if(!door_apply(id, 1))
            return;
        door_done = true;
    }
    // [U6 orig] plan 109i-42 §223: the ship record 0's hulls are 0x1A62D's geometric picks from its old square
    const bool ship = id == 0 && (m->objw[0] & 0x3FF) == 0x19C && a->get_obj_n() == OBJ_U6_SHIP && !m->reloc_log;
    std::vector<int> slog;
    // (plan 109 §391: every mover's picks are logged - 0x1A62D takes parts by geometry, not by owner)
    if(!m->reloc_log) m->reloc_log = &slog;
    std::vector<int> *const mlog = m->reloc_log;         // (an outer caller's log: this move's entries from mlog0 on)
    const size_t mlog0 = mlog->size();
    int ret = m->relocate(id, movement_level(a, a->get_z()), a->get_y(), a->get_x());
    if(m->reloc_log == &slog) m->reloc_log = NULL;
    bind_events();
    if(ret < 0)
    {
        // (plan 109 §409: which record, for the typed stops that follow from it)
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST relocation refused: actor %d (flags %02x word %04x at %d,%d,%d; cut %d, B %d, pred_fail %d) to %d,%d,%d\n", id, m->flags[id], m->objw[id],
                    m->X(id), m->Y(id), m->Z(id), (int)(!m->dropped.empty() && m->dropped[id]), (int)f4c_actors.count(id), m->pred_fail, a->get_x(), a->get_y(), a->get_z());
        stop("the model refused a relocation nuvie made"); return;
    }
    if(m->pred_fail || m->ub_events || m->uninit || m->hang)
        { stop("model: broken order / undefined behaviour in a relocation"); return; }
    if(!ship && !word0)
    {
        // [U6 orig] plan 109 §391: an ordinary mover whose 0x1A62D moved a record that is not one of its nuvie body
        // objects (another actor's part, an orphan, or its own after record 0 took it away) - not translated
        for(size_t i = mlog0; i < mlog->size(); i++)
            if((*mlog)[i] != id && std::find(recs.begin(), recs.end(), (*mlog)[i]) == recs.end())
            {
                char sb[160];
                snprintf(sb, sizeof(sb), "actor %d's 0x1A62D moved record %d, which is not its body (not translated)", id, (*mlog)[i]);
                stop(sb); return;
            }
    }
    if(word0 && !ship)
    {
        // [U6 orig] plan 109 S4b(d) / 0x1A62D: record 0 of a split type picks the first matching part (>= 0x100, its type,
        // the link bit) around its old square and moves it by the same offset (frame kept) - no owner test; nuvie places
        // that object as the model did and takes it as actor 0's rear before the facing turns it
        std::vector<int> picks;
        for(size_t i = 0; i < slog.size(); i++)
            if(slog[i] != id) picks.push_back(slog[i]);
        if(!picks.empty())
        {
            if(!word0_adopt(a, picks))
                return;
            std::list<Obj *> *wl = a->get_surrounding_obj_list();
            bodies.clear();
            if(wl) bodies.assign(wl->begin(), wl->end());
            recs.clear();
            for(size_t i = 0; i < bodies.size(); i++) recs.push_back(obj_record(bodies[i]));
        }
    }
    if(ship)
    {
        std::vector<int> picks;
        for(size_t i = 0; i < slog.size(); i++)
            if(slog[i] >= 0x100 && (m->objw[slog[i]] & 0x3FF) == 0x19C)
                picks.push_back(slog[i]);
        if(!ship_adopt(a, picks, true, "ship move"))
            return;
        std::list<Obj *> *sl = a->get_surrounding_obj_list();
        bodies.clear();
        if(sl) bodies.assign(sl->begin(), sl->end());
        recs.clear();
        for(size_t i = 0; i < bodies.size(); i++) recs.push_back(obj_record(bodies[i]));
    }
    moved_step = id;                                     // plan 109i-13: 0x1B578's step side effects follow
    if(door_step)
        door_pending = id;                               // 0x27D71(a, 0) after the facing
    if(bodies.empty())
    {
        if(a->get_obj_n() == 0x19D)
            serpent_frames(a, bodies);
        return;
    }
    if(a->get_obj_n() == 0x19D)
    {
        int hs = m->qty[id] >> 8;
        std::vector<int> bys(bodies.size(), -1);
        for(size_t i = 0; i < recs.size(); i++)
        {
            int k = (m->qty[recs[i]] >> 8) - hs - 1;
            if(k < 0 || k >= (int)bys.size() || bys[k] >= 0) { stop("serpent: segment sequence numbers not as expected"); return; }
            bys[k] = recs[i];
        }
        for(size_t i = 0; i < bodies.size(); i++) bind(bys[i], bodies[i]);
    }
    for(size_t i = 0; i < bodies.size(); i++)
    {
        int r = obj_record(bodies[i]);
        if(m->X(r) != bodies[i]->x || m->Y(r) != bodies[i]->y || m->Z(r) != bodies[i]->z)
        {
            // another body record of the same actor may have landed there (same type / frames)
            int sw = -1;
            for(size_t j = 0; j < recs.size(); j++)
                if(m->X(recs[j]) == bodies[i]->x && m->Y(recs[j]) == bodies[i]->y && m->Z(recs[j]) == bodies[i]->z) sw = recs[j];
            // [U6 orig] plan 109 §488: a body record cut out of the main list (free L F4a) that the model left in place
            // while the head moved - its 0x1B26F failed (0x1B38A-0x1B399 return before any write; 0x1A7FB / 0x290F6 do
            // not test the result - codex) or 0x1A62D never found it; nuvie dragged the body object with the actor - it
            // goes back onto the record's square (the player branch below does the same)
            const bool cut_body = !player_commit && r >= 0x100 && r < U6ObjList::N && !m->dropped.empty() && m->dropped[r] && !m->reachable(r);
            if(sw < 0 && (player_commit || cut_body))
            {
                // 1A62D can miss a rear across the map seam. Keep that same bound object at the
                // record's actual position; do not invent a second structural relocation or rear.
                Obj *o = bodies[i];
                if(r < 0x100 || r >= U6ObjList::N || rec_obj[r] != o || !o->is_actor_obj() || !o->is_on_map()
                   || (m->flags[r] & 0x18) || (m->objw[r] & 0x3FF) != o->obj_n)
                    { stop("Player relocation: the displaced body is not a bound map body"); return; }
                unsigned gen = model_generation;
                txn_begin(U6OL_MOVE, a);
                bool placed = Game::get_game()->get_obj_manager()->move(o, m->X(r), m->Y(r), m->Z(r));
                if(gen != model_generation) return;
                txn_end();
                if(!shadow) return;
                if(!placed) { stop("Player relocation: could not place the bound body"); return; }
                continue;
            }
            if(sw < 0) { stop("a body object is not where the model moved its record"); return; }
            Obj *other = rec_obj[sw];
            bind(sw, bodies[i]);
            if(other && other != bodies[i]) bind(r, other);
        }
    }
    if(a->get_obj_n() == 0x19D)
        serpent_frames(a, bodies);
}

/* [U6 orig] 0x1A17E's frames on a silver serpent that has just moved (plan 102d): the head and every segment take
 * the model's frame (positions and bindings already match); then compared. Marks the actor for its counted-step turn
 * (U6Actor::u6_serpent_turned). */
void U6ObjListBridge::serpent_frames(Actor *a, const std::vector<Obj *> &bodies)
{
    int id = a->get_actor_num();
    for(size_t i = 0; i < bodies.size(); i++)
    {
        int r = obj_record(bodies[i]);
        if(r < 0 || (m->objw[r] & 0x3FF) != bodies[i]->obj_n)
            { stop("serpent: a segment's record is not of its type"); return; }
    }
    U6Actor *u = static_cast<U6Actor *>(a);
    u->u6_take_frame(m->objw[id] >> 10);
    for(size_t i = 0; i < bodies.size(); i++)
        bodies[i]->frame_n = m->objw[obj_record(bodies[i])] >> 10;
    if(u6_objw_actor(a) != m->objw[id])
        { stop("serpent: the head's word differs after taking the model's frame"); return; }
    for(size_t i = 0; i < bodies.size(); i++)
        if(u6_objw(bodies[i]) != m->objw[obj_record(bodies[i])])
            { stop("serpent: a segment's word differs after taking the model's frame"); return; }
    u->u6_serpent_framed = true;
}

// [U6 orig] 1D998/1DA30 classify a direct inventory record by flags18, not by the native slot representation.
bool U6ObjListBridge::inventory_weight_readied(Obj *obj)
{
    if(!obj || destroyed_bound.count(obj)) return false;
    int r = shadow ? obj_record(obj) : -1;
    if(r >= 0x100 && r < U6ObjList::N && rec_obj[r] == obj && m->objw[r])
        return (m->flags[r] & 0x18) == 0x18;
    return obj->is_readied();
}

/* [U6 orig] plan 109i-42 §198: the inventory grid 0x1DF45 (and its selection list E70F) takes records in state 0x10 / 8
 * only; 0x32661's single torch in a container is in state 0x18 under it (nuvie: contained) until 0x1BA62 writes the
 * block out (state 8 after the re-read). Looked up each time: an unloaded block's objects are unbound. */
bool U6ObjListBridge::grid_hidden(Obj *obj)
{
    if(!shadow || !obj || destroyed_bound.count(obj) || !obj->is_in_container()) return false;
    int r = obj_record(obj);
    return r >= 0x100 && r < U6ObjList::N && rec_obj[r] == obj && m->objw[r] && (m->flags[r] & 0x18) == 0x18
           && m->parent(r) >= 0x100;
}

// plan 109i-42 §198: a contained record's model state - 8, or 0x18 for 0x32661's single torch kept in its container (in
// the audited paths the only maker of state 0x18 under a parent >= 0x100); the caller compares the parent
static bool u6_contained_state(const U6ObjList::Mem &s, int r)
{
    int st = s.flags[r] & 0x18;
    return st == 8 || (st == 0x18 && (s.objw[r] & 0x3FF) == 0x5A);
}

/* every bound record must be where nuvie's object is (map position / container / actor), every live actor on the
 * map where nuvie's actor is */
void U6ObjListBridge::verify()
{
    if(!shadow)
        return;
    if(fn_orphans)
        fn_view_scan("verify"); // plan 109i-42 §257: the walk's view follows every chain change while orphans exist
    if(!destroyed_bound.empty())
        { stop("nuvie destroyed an object whose record the model keeps"); return; }
    for(std::map<int, Obj *>::const_iterator fa = f4c_contained.begin(); fa != f4c_contained.end(); ++fa)   // plan 109 §388
        if(!f4c_a_valid(fa->first))
            { stop("free L: a party member's contained record left its container (a write-out, a save aboard, a leave or a switch: not translated)"); return; }
    // plan 109 §398 (representation C): the corpse of such a member - a record with the contained bit in a map run, its
    // object held off the map: any change of its word, flags, parent word or list predecessor is not translated
    for(std::map<int, Obj *>::const_iterator fc = f4c_corpse.begin(); fc != f4c_corpse.end(); ++fc)
        if(f4c_corpse_signature(fc->first) != f4c_corpse_sig[fc->first])
            { stop("free L: the corpse record of a contained member record changed (its word, flags, parent or place in the list: not translated)"); return; }
    char b[320];
    for(int r = 0x100; r < U6ObjList::N; r++)
    {
        Obj *o = rec_obj[r];
        if(!o)
            continue;
        uint8 st = m->flags[r] & 0x18;
        switch(o->get_engine_loc())
        {
        case OBJ_LOC_MAP:
            if(st != 0 || m->X(r) != o->x || m->Y(r) != o->y || m->Z(r) != o->z)
                { snprintf(b, sizeof(b), "verify: record %d (type %x) at %d,%d,%d flags %x, nuvie object at %d,%d,%d on the map", r, m->objw[r] & 0x3FF, m->X(r), m->Y(r), m->Z(r), m->flags[r], o->x, o->y, o->z); stop(b); return; }
            break;
        case OBJ_LOC_CONT:
        {
            Obj *c = o->get_container_obj();
            if(c && f4a_holder && c == f4a_holder)
            {
                // plan 109 F4a-1c: a cut map record parked at the cache rebuild - its record stays as it was (on the map)
                if(!f4a_parked.count(o) || m->dropped.empty() || !m->dropped[r])
                    {
                        snprintf(b, sizeof(b), "verify: record %d (type %x) in the free-L holder but not a cut map record (object %x:%d, %s%s)", r, m->objw[r] & 0x3FF,
                                 o->obj_n, o->frame_n, f4a_parked.count(o) ? "parked" : "not parked", o == f4c_consumed ? ", the consumed object" : "");
                        stop(b); return;
                    }
                break;
            }
            if(c && c == fn_holder)
            {
                // plan 109i-42 §258: a parked object - hidden by the walk, or reached again and waiting for the next projection
                if(!fn_is_parked(o) || (m->flags[r] & 0x18) == 0)   // inventory (0x10 / 0x18) or contained (8) records alike
                    { snprintf(b, sizeof(b), "verify: record %d (type %x) flags %x in the walk's holder, not parked as contained", r, m->objw[r] & 0x3FF, m->flags[r]); stop(b); return; }
                break;
            }
            // plan 109 §441: a child of a representation-A record (a member's record that is a contained object) - nuvie
            // holds it in that A object (the member's record is not an object record of obj_record's map)
            int cr = c ? obj_record(c) : -1;
            if(c && cr < 0)
            {
                const int pr = m->parent(r);
                std::map<int, Obj *>::const_iterator ai = f4c_contained.find(pr);
                if(ai != f4c_contained.end() && ai->second == c) cr = pr;
                // plan 109 §459: a child of a held representation-C corpse (an aboard member's things, 0x1AFFA)
                std::map<int, Obj *>::const_iterator ci = f4c_corpse.find(pr);
                if(ci != f4c_corpse.end() && ci->second == c) cr = pr;
            }
            if(!u6_contained_state(*m, r) || !c || m->parent(r) != cr)
            {
                int p = m->parent(r);
                Obj *po = p >= 0x100 && p < U6ObjList::N ? rec_obj[p] : NULL;
                snprintf(b, sizeof(b), "verify: record %d (type %x at %d,%d,%d) flags %x parent %d (type %x, bound %s), nuvie object type %x in container type %x at %d,%d,%d (record %d)", r, m->objw[r] & 0x3FF, m->X(r), m->Y(r), m->Z(r), m->flags[r], p, p >= 0 && p < U6ObjList::N ? m->objw[p] & 0x3FF : 0, po ? (po == c ? "to this container" : "to another object") : "to nothing", o->obj_n, c ? c->obj_n : 0, c ? c->x : 0, c ? c->y : 0, c ? c->z : 0, c ? obj_record(c) : -1);
                stop(b);
                return;
            }
            break;
        }
        case OBJ_LOC_INV:
        case OBJ_LOC_READIED:
        {
            // [U6 orig] state 8 directly under an actor (0x31E2B taking a non-stack object out of a bag, the monster
            // chest 0x361B8) is that actor's inventory for weight, iteration and the inventory view (0x1DF45); only
            // 0x13305 / 0x2BB89 / 0x1BE84 / 0x1BFE7 / 0x1EA33 tell it from 0x10, and 0x1BA62 writes it out as 0x10
            // (plan 28 20). nuvie has no such state: accept it for an unreadied inventory object only.
            // A nuvie-readied object must be readied in the model (0x18): no translated command readies an object without
            // its record (plan 41). The reverse is accepted: nuvie cannot ready every record the original holds readied
            // (more weapons than slots, spell charges 0x150, a save's third readied sword) and the Avatar's death
            // unreadies through Lua (2c) - not told apart yet.
            Actor *h = o->get_actor_holding_obj();
            bool readied = o->get_engine_loc() == OBJ_LOC_READIED;
            bool st_ok = readied ? st == 0x18 : (st == 0x10 || st == 0x18 || st == 8);
            if(!st_ok || !h || m->parent(r) != h->get_actor_num())
                { snprintf(b, sizeof(b), "verify: record %d (type %x) flags %x parent %d, nuvie object held by actor %d%s", r, m->objw[r] & 0x3FF, m->flags[r], m->parent(r), h ? h->get_actor_num() : -1, readied ? " readied" : ""); stop(b); return; }
            break;
        }
        default:
            break;
        }
    }
    ActorManager *am = Game::get_game()->get_actor_manager();
    // plan 109 §446: a split slime with the contained bit is not drawn in the original (square queries skip it) - kept
    // hidden in nuvie whatever showed it (traced)
    for(std::set<int>::const_iterator si = f4c_slime.begin(); si != f4c_slime.end(); ++si)
    {
        Actor *sa = am->get_actor((uint8)*si);
        if(sa && sa->is_visible() && (m->flags[*si] & 0x18))
        {
            if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST verify: split slime %d was shown in nuvie - hidden again\n", *si);
            sa->hide();
        }
    }
    for(int i = 1; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(!a || a->get_obj_n() == 0 || m->objw[i] == 0 || (m->flags[i] & 0x18) != 0)
            continue;
        if(m->Z(i) == 0xF && !a->is_alive())
            continue;                                   // [U6 orig] 0x1AFFA: a dead actor's record waits on level 0xF (plan 100)
        if(f4c_offchain.count(i) || f4c_slime.count(i))
            continue;                                   // plan 109 §438 / §445: a living member off the chain / a split slime with the contained bit (hidden in nuvie)
        if(m->X(i) != a->get_x() || m->Y(i) != a->get_y() || m->Z(i) != a->get_z())
            { snprintf(b, sizeof(b), "verify: actor %d at %d,%d,%d in the model, %d,%d,%d in nuvie", i, m->X(i), m->Y(i), m->Z(i), a->get_x(), a->get_y(), a->get_z()); stop(b); return; }
    }
}

void U6ObjListBridge::actor_word_written(Actor *a)
{
    if(shadow && a)
        m->objw[a->get_actor_num()] = u6_objw_actor(a);
}

// [U6 orig] plan 109i-42 §45: nuvie's status byte is the authority (as in save_prepare and effect_render); the model
// learns a change the original makes elsewhere (the conversation's JOIN / LEAVE) here
void U6ObjListBridge::status_sync(Actor *a)
{
    if(shadow && a)
        m->astat[a->get_actor_num()] = a->u6_status_byte();
}

// [U6 orig] plan 109i-42 §45: the gatherings write the model's status bytes back (teleport 0x183B2, the rest's passes), so
// they start from nuvie's: the party members (any level, as vehicle_sync_status) and the living actors on the map (the
// rule of effect_render / save_prepare - level 0xF keeps the model's)
void U6ObjListBridge::status_sync_gather()
{
    if(!shadow)
        return;
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    for(int i = 1; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(a && (game->get_party()->contains_actor(a) || (a->get_obj_n() != 0 && m->objw[i] != 0 && !u6ol_dead_proxy(*m,i,a))))
            m->astat[i] = a->u6_status_byte();
    }
}

void U6ObjListBridge::actor_hit_result(Actor *a, bool wrote_word, int pending)
{
    if(!a) return;
    inactive_pending = pending & 0xFFFF;
    if(!shadow) return;
    if(wrote_word) actor_word_written(a); // an awake record 0 must keep its original unused word
    m->astat[a->get_actor_num()] = a->u6_status_byte();
    m->dat17b0 = pending;
}

void U6ObjListBridge::sync_centre()
{
    Game *g = Game::get_game();
    if(!m || !g || !g->get_map_window() || !g->get_player() || !g->get_player()->get_actor())
        return;
    uint16 cx, cy;
    g->get_map_window()->u6_effect_centre(cx, cy);
    m->ctr_x = cx; m->ctr_y = cy;
}

uint16 U6ObjListBridge::movement_level(Actor *actor, uint8 packed_z) const
{
    // 2787E reads global 2C5A throughout the step. Its record key still packs that word into four bits.
    if(!shadow || !m || (uint16)m->level != 0xFFFF || packed_z != 0xF || !actor || actor->get_z() != 0xF)
        return packed_z;
    Game *g = Game::get_game();
    int id = actor->get_actor_num();
    if(id >= 0 && id < 0x100 && g->get_player()->get_actor() == actor && g->get_party()->get_actor(0) == actor
       && g->get_actor_manager()->get_actor((uint8)id) == actor && m->Z(id) == 0xF)
        return 0xFFFF;
    return packed_z;
}

/* plan 109 schedule S1: every U6 load path fills SaveGame's OBJLIST buffer with the whole original payload (new game
 * from the default savegame, original files, nuvie saves, images) before its callbacks - read the three ranges there */
void U6ObjListBridge::sched_load(NuvieIO *ol)
{
    sched_store.loaded = false;
    if(!ol || ol->get_size() < 0x1C69) return;
    uint32 saved = ol->position();
    ol->seek(0x10F1); for(int i = 0; i < 0x100; i++) sched_store.index[i] = ol->read1();
    ol->seek(0x1AF1); for(int i = 0; i < 0x100; i++) sched_store.path[i] = ol->read1();
    ol->seek(0x1C51); for(int i = 0; i < 24; i++) sched_store.slots[i] = ol->read1();
    ol->seek(0x11F1); for(int i = 0; i < 0x100; i++) sched_store.wt_file[i] = ol->read1();
    ol->seek(saved);
    sched_store.loaded = true;
}

void U6ObjListBridge::sched_save(NuvieIO *ol)
{
    if(!ol || !sched_store.loaded || ol->get_size() < 0x1C69) return;
    uint32 saved = ol->position();
    ol->seek(0x10F1); for(int i = 0; i < 0x100; i++) ol->write1(sched_store.index[i]);
    ol->seek(0x1AF1); for(int i = 0; i < 0x100; i++) ol->write1(sched_store.path[i]);
    ol->seek(0x1C51); for(int i = 0; i < 24; i++) ol->write1(sched_store.slots[i]);
    ol->seek(saved);
}

/* plan 109 schedule S2a: the callbacks of a dry run - recorded, nothing applied (0x2AED5 reaches face only) */
struct SchedDryCb : public U6Schedule::Callbacks
{
    std::vector<std::pair<int, int> > faces; std::vector<int> lies; int relocs = 0, others = 0;
    U6ObjList::Mem *t = 0; U6Schedule::State *st = 0;     // S2b: relocations go to the copy (0x1B26F, 06E6 as the pass sets it)
    std::string rlog;
    void teleport(int) { others++; }
    void adopt(int) { others++; }
    void relocate(int a, int x, int y, int z)
    {
        relocs++;
        char b[64]; snprintf(b, sizeof(b), " %d:%d,%d,%d/%d", a, x, y, z, st ? st->no_damage : -1); rlog += b;
        if(t && st) { t->dat06e6 = st->no_damage; t->relocate(a, z & 0xFFFF, y & 0xFFFF, x & 0xFFFF); }
    }
    void face(int a, int dir) { faces.push_back(std::make_pair(a, dir)); }
    void lie_down(int a) { lies.push_back(a); }
    // S2c: the walk's step - 0x25D7F on the copy (17B2 = 1, 17B4 = the step's avoid), doors recorded, 18C09 on the copy
    U6ObjListBridge *br = 0; int leader = 0; bool fail = false; std::string dlog;
    int can_move(int a, int x, int y)
    {
        if(!br || !t || !st) { fail = true; return 0; }
        return br->gather_can_move(*t, a, x, y, 1, st->avoid, leader, t->move_flags, &fail, 0);
    }
    void door(int a, int flag) { char b[32]; snprintf(b, sizeof(b), " %d:%d", a, flag); dlog += b; }
    int map_tile(int x, int y, int z) { return br && t ? br->terrain_tile(*t, z, y, x) : 0; }
};

/* plan 109 schedule S2a: 0x2AED5 (hourly selection) of the port on copies of the moment's state. The original's far
 * tables live in the 9E39 segment's heap: 8C28 = 53EE:0000 (0x7900 above 9E39), 3544 / 9491 at +0x84B8 / +0x86B8
 * (dosbox DS capture) - an entry read past the 0xBB8 schedule buffer would read those arrays / the heap beyond; such
 * an actor is reported (not modelled here) */
bool U6ObjListBridge::sched_dry_hourly(int hour, int day, bool file_wt, std::string &out, int mut_a, int mut_ow, int what)
{
    char b[256];
    out.clear();
    if(!shadow || !m) { out = "refused: no shadow model"; return false; }
    if(!sched_store.loaded) { out = "refused: no schedule store"; return false; }
    std::vector<uint8> sb;
    if(!bb_schedule(sb) || bb_sched.size() < 0x202) { out = "refused: no schedule file"; return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(*m));
    uint8_t wt[0x100], status[0x100], mpts[0x100], index[0x100], mf[0x100], bo[0x200], p2f[0x100], path[0x100];
    for(int a = 0; a < 0x100; a++)
    {
        Actor *ac = am->get_actor((uint8)a);
        wt[a] = file_wt ? sched_store.wt_file[a] : (ac ? ac->get_worktype() : 0);
        status[a] = t->astat[a];
        mpts[a] = ac ? (uint8_t)ac->get_moves_left() : 0;
        mf[a] = ac ? ac->get_movement_flags() : 0;
        bo[2 * a] = ac ? ac->get_u6_saved_word() & 0xFF : 0; bo[2 * a + 1] = ac ? ac->get_u6_saved_word() >> 8 : 0;
        p2f[a] = ac ? ac->get_combat_target() : 0;
    }
    memcpy(index, sched_store.index, 0x100); memcpy(path, sched_store.path, 0x100);
    if(mut_a >= 0 && mut_a < 0x100) t->objw[mut_a] = mut_ow & 0xFFFF;   // test only: one word changed on the copy
    t->move_flags = mf; t->tile_damage = 0; t->tile_damage_ctx = 0; t->reloc_log = 0; t->win_fill = 0; t->win_fill_ctx = 0;
    std::vector<uint8_t> sched(0x10000, 0), ws(0x10000, 0);
    std::copy(sb.begin(), sb.end(), sched.begin());
    uint8_t ds1a2[0x108]; memset(ds1a2, 0, sizeof(ds1a2));
    if(what == 3)
    {
        // S2c (test only for now): the ds:01A2-02A9 table as the test gives it (game.exe's constants and the original's
        // 1C8..1D2); S6 builds it from game.exe's data and config.u6
        if(sched_ds1a2_test.size() != 0x108) { out = "refused: no ds:1A2 table"; return false; }
        memcpy(ds1a2, &sched_ds1a2_test[0], 0x108);
    }
    SchedDryCb cb;
    U6Schedule::State st; memset(&st, 0, sizeof(st));
    st.ol = t.get(); st.tf1 = &tf[0]; st.tf2 = &tf[0x800]; st.base = &basetile[0]; st.window = t->terrain.tiles;
    st.wt = wt; st.p2f = p2f; st.path = path; memcpy(st.slots, sched_store.slots, 24);
    st.cx = t->ctr_x; st.cy = t->ctr_y; st.cz = t->level; st.no_damage = t->dat06e6;
    st.ws = &ws[0]; st.ws_off = 0; st.status = status; st.mpts = mpts; st.index = index; st.move_flags = mf; st.base_obj = bo;
    st.b421 = &bb_sched[0]; st.sched = &sched[0]; st.sched_off = 0; st.ds1a2 = ds1a2;
    st.hour = hour & 0xFF; st.day = day & 0xFF; st.cb = &cb;
    {
        GameClock *clock = Game::get_game()->get_clock();
        st.f2c63 = clock->get_timer(7); st.f2c66 = clock->get_timer(10);   // ds:2C63 / 2C66 = timers 7 / 10 (as GatherRun)
        st.f2cc2 = Game::get_game()->get_party()->is_in_combat_mode() ? 1 : 0;   // ds:2CC2
    }
    // the entries the selection reads: [5 * B421[a], 5 * B421[a + 1]) for the eligible actors - all inside the buffer?
    int past = 0;
    for(int a = 2; a < 0xE0; a++)
    {
        int s0 = (sint16)(bb_sched[2 * a] | bb_sched[2 * a + 1] << 8), s1 = (sint16)(bb_sched[2 * a + 2] | bb_sched[2 * a + 3] << 8) - 1;
        if(s1 >= s0 && (s0 < 0 || 5 * s1 + 1 >= 0xBB8)) past++;
    }
    uint8_t wt0[0x100], ix0[0x100], st0[0x100]; uint16_t ow0[0x100];
    memcpy(wt0, wt, 0x100); memcpy(ix0, index, 0x100); memcpy(st0, status, 0x100);
    std::string mp0; for(int a = 2; a < 0xE0; a++) { snprintf(b, sizeof(b), "%02x%02x", mpts[a], mf[a]); mp0 += b; }
    for(int a = 0; a < 0x100; a++) ow0[a] = t->objw[a];
    cb.t = t.get(); cb.st = &st; cb.br = this;
    { Actor *p = Game::get_game()->get_player()->get_actor(); cb.leader = p ? p->get_actor_num() : 1; }
    U6Schedule::Walker w(st);
    if(what == 1 || what == 2 || what == 3) w.hourly_select();
    if(what == 0 || what == 2 || what == 3) w.schedule_pass();   // S2b: 0x2A3BA (teleports, path searches)
    int steps = 0;
    if(what == 3)
        for(int round = 0; round < 4; round++)       // S2c: 0x29BDA's 0x83..0x85 case (0x29E82): 0x295ED(entry y, x, a)
            for(int a = 2; a < 0xE0; a++)
            {
                if(wt[a] < 0x83 || wt[a] > 0x85) continue;
                uint8_t lb[3]; w.entry_loc(w.entry(a), lb);
                int ex = (lb[0] | (lb[1] << 8)) & 0x3FF, ey = (U6Schedule::s16(lb[1] | (lb[2] << 8)) >> 2) & 0x3FF;
                w.path_step(ey, ex, a); steps++;
            }
    std::string ix, w2, ow;
    for(int a = 2; a < 0xE0; a++)
    {
        snprintf(b, sizeof(b), "%02x", index[a]); ix += b;
        snprintf(b, sizeof(b), "%02x", wt[a]); w2 += b;
        if(t->objw[a] != ow0[a]) { snprintf(b, sizeof(b), " %d:%04x>%04x", a, ow0[a], t->objw[a]); ow += b; }
    }
    std::string fc;
    for(size_t i = 0; i < cb.faces.size(); i++) { snprintf(b, sizeof(b), " %d:%d", cb.faces[i].first, cb.faces[i].second); fc += b; }
    int dw = 0, di = 0;
    for(int a = 2; a < 0xE0; a++) { if(wt[a] != wt0[a]) dw++; if(index[a] != ix0[a]) di++; }
    snprintf(b, sizeof(b), "hour %d day %d file_wt %d uninit %d past %d changed wt %d index %d faces %d lies %d relocs %d others %d\n",
             hour, day, file_wt ? 1 : 0, st.uninit, past, dw, di, (int)cb.faces.size(), (int)cb.lies.size(), cb.relocs, cb.others);
    out = b; out += "INDEX " + ix + "\nWT " + w2 + "\nOBJW" + ow + "\nFACE" + fc + "\n";
    // the inputs (actors 2..0xDF) and the final words, whole
    std::string iw, is, io, ib, ii, fo;
    for(int a = 2; a < 0xE0; a++)
    {
        snprintf(b, sizeof(b), "%02x", wt0[a]); iw += b; snprintf(b, sizeof(b), "%02x", st0[a]); is += b;
        snprintf(b, sizeof(b), "%04x", ow0[a]); io += b; snprintf(b, sizeof(b), "%02x%02x", bo[2 * a], bo[2 * a + 1]); ib += b;
        snprintf(b, sizeof(b), "%02x", ix0[a]); ii += b; snprintf(b, sizeof(b), "%04x", t->objw[a]); fo += b;
    }
    out += "IN_WT " + iw + "\nIN_ST " + is + "\nIN_OW " + io + "\nIN_BO " + ib + "\nIN_IX " + ii + "\nFIN_OW " + fo + "\n";
    // S2b: positions, path commands, slots, planner globals, budgets, the scratch [0, 0x1280), relocations
    std::string ps, ph, sl, gg, wsx;
    for(int a = 2; a < 0xE0; a++) { snprintf(b, sizeof(b), "%02x%02x%02x", t->pos[3 * a], t->pos[3 * a + 1], t->pos[3 * a + 2]); ps += b; }
    for(int i = 0; i < 0x100; i++) { snprintf(b, sizeof(b), "%02x", path[i]); ph += b; }
    for(int i = 0; i < 24; i++) { snprintf(b, sizeof(b), "%02x", st.slots[i]); sl += b; }
    for(int i = 0; i < 0x13; i++) { snprintf(b, sizeof(b), "%02x", st.g[i]); gg += b; }
    for(int i = 0; i < 0x1280; i++) { snprintf(b, sizeof(b), "%02x", ws[i]); wsx += b; }
    snprintf(b, sizeof(b), "BUD %d %d runaway %d why %s\n", st.tele_budget, st.search_count, st.runaway, st.why ? st.why : "-");
    out += "POS " + ps + "\nPATH " + ph + "\nSLOTS " + sl + "\nG " + gg + "\n" + b + "RELOC" + cb.rlog + "\nWS " + wsx + "\n";
    std::string wn, lz, fs;
    for(int a = 2; a < 0xE0; a++) { snprintf(b, sizeof(b), "%02x", status[a]); fs += b; }
    out += "FIN_ST " + fs + "\n";
    for(int i = 0; i < 1600; i++) { snprintf(b, sizeof(b), "%02x", t->terrain.tiles[i]); wn += b; }
    for(size_t i = 0; i < cb.lies.size(); i++) { snprintf(b, sizeof(b), " %d", cb.lies[i]); lz += b; }
    snprintf(b, sizeof(b), "IN_CTR %d %d %d\n", (sint16)st.cx, (sint16)st.cy, (sint16)st.cz);
    out += "IN_WIN " + wn + "\n" + b + "LIES" + lz + "\n";
    std::string mp; for(int a = 2; a < 0xE0; a++) { snprintf(b, sizeof(b), "%02x%02x", mpts[a], mf[a]); mp += b; }
    snprintf(b, sizeof(b), "STEPS %d fail %d leader %d quest %d\n", steps, cb.fail ? 1 : 0, cb.leader,
             Game::get_game()->get_player()->get_quest_flag() != 0 ? 1 : 0);
    out += "MPMF " + mp + "\nIN_MPMF " + mp0 + "\nDOORS" + cb.dlog + "\n" + b;
    return true;
}

/* [U6 orig] plan 109 S6-0: 0x114D0 (the palette cycle) adds 1 to byte ds:01D2 (0x114F6 / 0x1165B, both video branches)
 * unless time is stopped (ds:2C6A) - the walk's blocked third try reads it through ds:1A2 + 0x30 */
void U6ObjListBridge::palette_tick()
{
    if(Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_U6_TIME_STOP) == 0)
        pal_count = (uint8)(pal_count + 1);
}

/* [U6 orig] plan 109 S6-0: ds:01A2-02A9 at this moment - game.exe's data (U6ScheduleDs.h) with 1C8..1D2 as the original
 * sets them: 1C8 video, 1CA sound driver, 1CC port (config.u6 through 0x117F6), 1CE '$', 1D0 mouse, 1D1 = 1 (0x11C62,
 * before the game loop), 1D2 the palette count */
void U6ObjListBridge::sched_ds1a2(uint8 out[0x108])
{
    ambient_config();
    memcpy(out, U6_DS_1A2, 0x108);
    const U6Ambient::State &c = sound_state;
    uint8 *p = out + (0x1C8 - 0x1A2);
    p[0] = c.video & 0xFF; p[1] = c.video >> 8; p[2] = c.driver & 0xFF; p[3] = c.driver >> 8;
    p[4] = c.port & 0xFF; p[5] = c.port >> 8; p[6] = c.dollar & 0xFF; p[7] = c.dollar >> 8;
    p[8] = c.mouse; p[9] = 1; p[10] = pal_count;
}

void U6ObjListBridge::write_save_centre(NuvieIO *out)
{
    // [U6 orig] 151BF writes DS:2C4A..2CCB; 2C56/2C58/2C5A map to OBJLIST 1BFD/1BFF/1C01.
    Game *game = Game::get_game();
    uint16 cx, cy;
    game->get_map_window()->u6_effect_centre(cx, cy);
    uint16 z = shadow && m ? (uint16)m->level : game->get_player()->get_actor()->get_z();
    out->seek(0x1BFD);
    out->write2(cx); out->write2(cy); out->write2(z);
}

void U6ObjListBridge::sync_payload()
{
    sync_centre();   // plan 109i-41a: before a command's model run (its relocations read ds:2C56/2C58, 0x1B39C)
    if(!shadow)
        return;
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int i = 1; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(f4c_contained.count(i)) continue;   // plan 109 F4c-1 (A): the record is a contained object's now (its word stays)
        if(a && a->get_obj_n() != 0 && m->objw[i] != 0 && !u6ol_dead_proxy(*m,i,a)) // retain only the dead proxy's model word
            m->objw[i] = u6_objw_actor(a);
    }
    for(int r = 0x100; r < U6ObjList::N; r++)
        if(rec_obj[r] && destroyed_bound.find(rec_obj[r]) == destroyed_bound.end())
            m->objw[r] = u6_objw(rec_obj[r]);
}

// [U6 orig] 330C5..3316F: original first-record queries, then 2BB2F's range-5 stop.
// This is an aiming port; the native Toss collision/damage/Exp suffix remains separate.
int U6ObjListBridge::cannon_aim(Obj *source, uint16 *x, uint16 *y, uint8 *z)
{
    // [U6 orig] plan 109 §513 F3: the los (37CBD flags 0, tile 0x18F) leaves the dirty rect and its pending flight (the
    // caller runs flight_effects); anything short of the commit leaves UNKNOWN
    U6DirtyRect::token().on=false;U6DirtyRect::flight().on=false;
    struct RectGuard { bool done; RectGuard() : done(false) {} ~RectGuard() { if(!done) U6DirtyRect::unknown(); } } rect_guard;
    if(effects_frame_refused()) return -1;
    if(!shadow) return 0;
    auto refuse=[&](const char *why)->int { stop(why); effects_note_refused(); return -1; };
    if(cmd_on || !txns.empty()) return refuse("cannon aim: inside another operation");
    const unsigned gen=model_generation;
    int r=obj_record(source);
    if(r<0x100 || r>=U6ObjList::N || !source || rec_obj[r]!=source
       || destroyed_bound.find(source)!=destroyed_bound.end()) return refuse("cannon aim: source binding missing");
    sync_payload();
    Game *g=Game::get_game();uint16 view_z=0;g->get_map_window()->get_word_level(&view_z);
    if(source->obj_n!=OBJ_U6_CANNON || source->frame_n>3 || !source->is_on_map()
       || (m->flags[r]&0x18) || m->objw[r]!=u6_objw(source)
       || m->X(r)!=source->x || m->Y(r)!=source->y || m->Z(r)!=source->z
       || source->z!=m->level || view_z!=m->level)
        return refuse("cannon aim: unsupported source word / position / level");
    int limit=m->level==0 ? 0x400 : 0x100;
    auto supported=[&](int cx,int cy)->bool {
        return cx>=0 && cy>=0 && cx<limit && cy<limit && square_loaded(cx,cy,m->level);
    };
    if(!supported(source->x,source->y)) return refuse("cannon aim: source outside loaded map");
    std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
    struct AimHost : U6CannonAim::Host {
        U6ObjListBridge *bridge;U6ObjList::Mem *state;const uint8 *flags;const uint16 *base;int limit;
        AimHost(U6ObjListBridge *b,U6ObjList::Mem *s,const uint8 *f,const uint16 *bt,int l)
            : bridge(b),state(s),flags(f),base(bt),limit(l) {}
        bool first(uint16 z,uint16 y,uint16 x,int &record) override {
            if(x>=limit || y>=limit || !bridge->square_loaded(x,y,z)) return false;
            record=state->first_at(z,y,x,flags,base);
            if(record<0) return true;
            if(record<0x100) {
                Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)record);
                // Actor 0 is a numeric candidate too; do not add an obj_n/alive filter.
                return a && u6_objw_actor(a)==state->objw[record] && a->get_x()==state->X(record)
                    && a->get_y()==state->Y(record) && a->get_z()==state->Z(record);
            }
            Obj *o=bridge->record_obj(record);
            // Compare the record's anchor, not the queried covered square of a multi-tile object.
            return o && bridge->obj_record(o)==record && bridge->destroyed_bound.find(o)==bridge->destroyed_bound.end()
                && o->is_on_map() && u6_objw(o)==state->objw[record] && o->x==state->X(record)
                && o->y==state->Y(record) && o->z==state->Z(record);
        }
    } host(this,trial.get(),&tf[0x800],&basetile[0],limit);
    U6CannonAim::Aim aim;
    if(!U6CannonAim::aim(host,trial->objw[r],trial->X(r),trial->Y(r),trial->level,aim)
       || trial->uninit!=m->uninit || !supported(aim.x,aim.y))
        return refuse("cannon aim: query / requested target outside supported map");
    // [U6 orig] plan 109i-38: 0x2BB2F(0x18F, 5, &y, &x, source) on the model - 37CBD flags 0, range 5 (DS196C)
    cannon_plan.valid=false;
    for(int a=-6;a<=6;++a) for(int b2=-6;b2<=6;++b2)
        if(!supported(source->x+a,source->y+b2)) return refuse("cannon aim: the path box leaves the loaded map");
    static const uint8 range_tbl[64]={0,1,2,3,4,5,6,7, 1,1,2,3,4,5,6,7, 2,2,2,3,4,5,6,7, 3,3,3,4,5,6,7,7,
                                      4,4,4,5,6,7,7,8, 5,5,5,6,7,7,8,8, 6,6,6,7,7,8,8,8, 7,7,7,7,8,8,8,8};
    U6ExplosionFootprint::Line path;
    U6ExplosionFootprint::State shared=explosion_state;
    {
        ModelFootprintHost lh(this,trial.get(),(uint8)aim.z);
        if(!U6ExplosionFootprint::line(lh,source->x,source->y,aim.x,aim.y,5,range_tbl,path,shared) || model_broken()
           || trial->uninit!=m->uninit || trial->pred_fail || trial->ub_events || trial->hang)
            return refuse("cannon aim: path query / binding / tile differs");
    }
    uint16 stop_x=path.end_x,stop_y=path.end_y,pass_x=shared.last_x,pass_y=shared.last_y;
    bool reached=path.reached;
    if(!shadow || gen!=model_generation || effects_frame_refused()) { effects_note_refused(); return -1; }
    if(!supported(stop_x,stop_y) || (stop_x==source->x && stop_y==source->y))
        return refuse("cannon aim: invalid / zero-distance clipped target");
    // No display/input callbacks in this prefix; commit the original query scratch only after validation.
    *m=*trial;
    std::copy(shared.hits,shared.hits+64,explosion_state.hits);                               // EC1E: the path's actors
    explosion_state.last_x=shared.last_x; explosion_state.last_y=shared.last_y;              // ds:EBFE/EC00
    *x=stop_x;*y=stop_y;*z=(uint8)aim.z;
    uint16 ccx=0,ccy=0;                                              // ds:2C56 / 2C58 at the call
    g->get_map_window()->u6_effect_centre(ccx,ccy);
    U6DirtyRect::drawn_path(source->x,source->y,source->x+(sint16)(uint16)(aim.x-source->x),source->y+(sint16)(uint16)(aim.y-source->y),
                            stop_x,stop_y,0x18F,ccx,ccy,path.stop_step);
    rect_guard.done=true;
    {
        int frame=(m->objw[r]>>10)&0x3F;
        cannon_plan.valid=true;cannon_plan.reached=reached;cannon_plan.last_x=pass_x;cannon_plan.last_y=pass_y;
        cannon_plan.dx=U6CannonAim::signed_byte(U6CannonAim::direction_x[frame]);
        cannon_plan.dy=U6CannonAim::signed_byte(U6CannonAim::direction_y[frame]);
        cannon_plan.z=(uint8)aim.z;
    }
    if(getenv("U6_SELFTEST")) fprintf(stderr,"SELFTEST CANNON aim source=%u,%u,%u request=%u,%u,%u clip=%u,%u,%u steps=%u reached=%d pass=%u,%u\n",
        source->x,source->y,source->z,aim.x,aim.y,aim.z,stop_x,stop_y,*z,aim.distance,reached?1:0,pass_x,pass_y);
    if(getenv("U6_SELFTEST")) {
        uint16 w4[4]={0,0,0,0};const bool known=U6DirtyRect::words(w4);
        fprintf(stderr,"SELFTEST CANNON rect state=%u words=%d,%d,%d,%d centre=%u,%u stop=%d len=%d\n",(unsigned)U6DirtyRect::state(),
                known ? (int)w4[0] : -1,known ? (int)w4[1] : -1,known ? (int)w4[2] : -1,known ? (int)w4[3] : -1,ccx,ccy,(int)path.stop_step,(int)path.length);
    }
    return 1;
}

/* [U6 orig] plan 109i-38: 0x3319E..0x331C9 - the first record at the cannon's final tile (0x19C1A, ds:2C5A) when its
 * type (no frame) is stack class 0 (0x1B687); the binding is checked as in the aim's query. */
int U6ObjListBridge::cannon_target(unsigned gen, uint16 x, uint16 y, uint8 z)
{
    if(effects_frame_refused() || !shadow || gen!=model_generation) { effects_note_refused(); return -2; }
    auto refuse=[&](const char *why)->int { stop(why); effects_note_refused(); return -2; };
    if(cmd_on || !txns.empty()) return refuse("cannon target: inside another operation");
    int limit=z==0 ? 0x400 : 0x100;
    if(x>=limit || y>=limit || !square_loaded(x,y,z) || m->level!=z) return refuse("cannon target: outside the loaded map / level");
    sync_payload();
    int r=m->first_at(z,y,x,&tf[0x800],&basetile[0]);
    if(model_broken()) return refuse("cannon target: model query");
    if(r<0) return -1;
    if(r<0x100)
    {
        Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)r);
        if(!a || u6_objw_actor(a)!=m->objw[r] || a->get_x()!=m->X(r) || a->get_y()!=m->Y(r) || a->get_z()!=m->Z(r))
            return refuse("cannon target: actor binding differs");
    }
    else
    {
        Obj *o=record_obj(r);
        if(!o || obj_record(o)!=r || destroyed_bound.count(o) || !o->is_on_map() || u6_objw(o)!=m->objw[r]
           || o->x!=m->X(r) || o->y!=m->Y(r) || o->z!=m->Z(r))
            return refuse("cannon target: object binding differs");
    }
    if(U6ObjList::Mem::stack_class(m->objw[r]&0x3FF)!=0) return -1;
    return r;
}

int U6ObjListBridge::cannon_random()
{
    return 1 + NUVIE_RAND() % 60;   // 0x3B8F9(0x3C, 1): unsigned min..max, as FaceCallbacks::random
}

bool U6ObjListBridge::model_items(std::vector<U6CanMoveTo::Item> &items, uint16 x, uint16 y, uint16 z, bool others)
{
    if(!shadow)
        return false;
    ActorManager *am = Game::get_game()->get_actor_manager();
    int mask = z == 0 ? 0x3FF : 0xFF;
    if(!square_loaded(x, y, z))
        return false;
    for(int r = m->first_at(z, y, x, &tf[0x800], &basetile[0]); r >= 0; r = m->next_at())
    {
        int ax = (m->X(r) - x) & mask, ay = (m->Y(r) - y) & mask;
        uint8_t anchor = (ax == 0 && ay == 0) ? 0 : (ax == 1 && ay == 0) ? 1 : (ax == 0 && ay == 1) ? 2 : 3;
        if(r < 0x100)
        {
            if(!others)
                continue;
            Actor *a = am->get_actor((uint8)r);
            if(!a || a->get_obj_n() == 0)
                return false;
            U6CanMoveTo::Item it = { r, a->get_obj_n(), (uint8_t)a->get_frame_n(), anchor, a->get_status_flags(), a->get_movement_flags(), 0 };
            items.push_back(it);
        }
        else
        {
            Obj *o = rec_obj[r];
            if(!o)
                return false;
            U6CanMoveTo::Item it = { r, o->obj_n, o->frame_n, anchor, 0, 0, o->quality };
            items.push_back(it);
        }
    }
    return true;
}

// the square and the three squares whose objects can cover it (0x19C1A anchors) are in loaded blocks / the level:
// elsewhere the original has no records in memory either
bool U6ObjListBridge::square_loaded(int x, int y, int z)
{
    return square_loaded_in(*m, x, y, z);
}

bool U6ObjListBridge::square_loaded_in(const U6ObjList::Mem &s, int x, int y, int z)
{
    int mask = z == 0 ? 0x3FF : 0xFF;
    for(int a = 0; a < 4; a++)
    {
        int qx = (x + (a & 1)) & mask, qy = (y + (a >> 1)) & mask;
        bool loaded;
        if(z == 0)
        {
            int blk = ((qx >> 7) & 7) + (((qy >> 7) & 7) << 3);
            loaded = s.win_level == 0 && (s.slots[0] == blk || s.slots[1] == blk || s.slots[2] == blk || s.slots[3] == blk);
        }
        else
            loaded = (uint16)s.win_level == (uint16)z;
        if(!loaded)
            return false;
    }
    return true;
}

void U6ObjListBridge::note_query(bool compat_ok, bool model_ok, uint16 x, uint16 y, uint16 z, int mover)
{
    queries++;
    if(getenv("U6_OBJLIST_TRACE") && queries % 5000 == 0)
        fprintf(stderr, "U6OBJLIST queries %d, answers that differ %d\n", queries, query_diffs);
    if(compat_ok != model_ok)
    {
        query_diffs++;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST query differs: actor %d to %d,%d,%d nuvie(plan 26) %s, original list order %s (%d of %d)\n",
                    mover, x, y, z, compat_ok ? "yes" : "no", model_ok ? "yes" : "no", query_diffs, queries);
    }
}

int U6ObjListBridge::u6_objw_actor(Actor *a) { return (a->get_obj_n() & 0x3FF) | ((a->get_frame_n() & 0x3F) << 10); }

/* [U6 orig] plan 109 F4c-2d (a helper since §397): the record r of a cut object (held since the cut) was handed out to
 * a create - its old object is gone in the original. Record r is bound to the new object o first (bind clears the old
 * binding; o == NULL: the record is left unbound), then the old object is deleted; its children (records whose parent
 * is r) stay cut in the original - they leave it for the holder, still bound (delete_obj would take them with it) */
// plan 109 §419: a cut record's object nuvie holds - parked in the holder itself, or still inside a container that is
// (a cut contained record: its container's record was cut with it; f4d_old_gone parks the kids only when the container goes)
bool U6ObjListBridge::f4d_old_held(Obj *old) const
{
    for(int n = 0; old && n < 64; n++)
    {
        if(f4a_parked.count(old)) return true;
        if(!old->is_in_container()) return false;
        old = old->get_container_obj();
    }
    return false;
}

bool U6ObjListBridge::f4d_old_gone(int r, Obj *o)
{
    Obj *old = rec_obj[r];
    // plan 109 §407: a cut MAP record's object is still on nuvie's map until a cache rebuild parks it (f4a_frame hides it
    // where the original's walk misses it) - taken by a create it is gone all the same
    // (not an actor's surrounding object: a cut body part is not translated)
    const bool old_on_map = old && !f4a_parked.count(old) && old->get_engine_loc() == OBJ_LOC_MAP && !old->is_actor_obj();
    if(old && !f4d_old_held(old) && !old_on_map)
        { stop("free L: the create took a cut object record whose object is not held (not translated)"); return false; }
    if(o) bind(r, o);
    else if(old) unbind_obj(old);
    if(old)
    {
        txn_begin(U6OL_CLEANUP);
        if(old_on_map)
        {
            if(old->obj_n == OBJ_U6_EGG) Game::get_game()->get_egg_manager()->remove_egg(old);
            if(old->status & OBJ_STATUS_TEMPORARY) Game::get_game()->get_obj_manager()->temp_obj_list_remove(old);
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST free L: cut map record %d's object (type %x at %d,%d,%d) is gone with the create\n", r, old->obj_n, old->x, old->y, old->z);
        }
        std::vector<Obj *> kids;
        for(U6Link *k = old->container ? old->container->start() : NULL; k; k = k->next) kids.push_back((Obj *)k->data);
        for(size_t q = 0; q < kids.size(); q++)
        {
            old->container->remove(kids[q]);
            f4a_holder->container->add(kids[q]);
            kids[q]->set_in_container(f4a_holder);
            f4a_parked.insert(kids[q]);
        }
        Game::get_game()->get_obj_manager()->unlink_from_engine(old, false);
        f4a_parked.erase(old); f4a_hide.erase(old); f4a_skip_seen.erase(old);
        delete_obj(old);
        txn_end();
    }
    return true;
}

void U6ObjListBridge::mirror_create_on_map(Obj *o, int z, int y, int x, int q, int f, int w)
{
    if(!shadow) return;
    const int front0 = m->f4a_front, back0 = m->f4a_back, fc0 = m->free_collide;
    m->f4d_taken = -1;
    m->f4c_taken = -1;                                   // plan 109 §407: per create (the same record can be taken again after a re-cut)
    int r = m->create_on_map(z, y, x, q, f, w);
    if(r < 0) { stop("model: no free record"); return; }
    bool live_taken = false;
    if(m->free_collide)
    {
        // [U6 orig] plan 109 §456: a live object record handed out (0x197A3 checks only the count): 0x1A867 overwrites it and
        // splices it after i4 - its old object (bound, on the map) is gone in the original, its children stay held; the
        // splice's cycle / cut as for L (below). A live actor record, a second collision or an undecided insertion point:
        // not translated
        const size_t al = m->alloc_log.size();
        const int kind = al >= 3 ? m->alloc_log[al - 1] : -1;
        Obj *old = rec_obj[r];
        if(fc0 != 0 || m->free_collide != 1 || kind != 3 || m->live_take_unclear || !old || old->get_engine_loc() != OBJ_LOC_MAP || old->is_actor_obj())
            { stop("model: a creation took a live record (the free chain runs through record 0 since the switch's free L: not translated)"); return; }
        m->free_collide--;                               // (the accepted take: not a broken model)
        if(!f4a_holder) { f4a_holder = new Obj(); f4a_holder->make_container(); }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST free L: the create took live record %d (old object type %x at %d,%d,%d) - the new word %x at %d,%d,%d\n", r, old->obj_n, old->x, old->y, old->z, w, x, y, z);
        if(!f4d_old_gone(r, o))
            return;
        live_taken = true;
    }
    if(m->f4c_taken == r)
    {
        f4c_take_actor(o, r, z, y, x, w);
        return;
    }
    if(m->f4d_taken == r)
    {
        // [U6 orig] plan 109 F4c-2d: the record of a cut object (held since the cut) is the new object now - the old
        // object is gone in the original: bound to the new one first (bind clears the old binding), then deleted
        if(!f4d_old_gone(r, o))
            return;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST free L: the create took cut object record %d (word %x at %d,%d,%d); its old object deleted\n", r, w, x, y, z);
        return;
    }
    if(!live_taken) bind(r, o);
    if(m->f4a_front != front0)
    {
        // [U6 orig] plan 109 F4a-1a: the splice closed a cycle - 0x1A867 returns; the next redraw's area walk
        // (18F86 -> 19E9E / 19DCD, which ends only at its end head or -1) never ends (Mem::area_hang)
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST free L: the create took %s %d and put it at or before its own place (record 0's child): a list cycle - the next redraw hangs\n", live_taken ? "live record" : "L", r);
    }
    else if(m->f4a_back != back0)
    {
        // [U6 orig] plan 109 F4a-1b: the records between L's old next and i4 are cut out of the main list; their own
        // chain still runs into L, so the cache heads (cell queries 19C1A, pred 1AB25 for map records) still reach them
        // until 18146 rebuilds from nxt[0x100] (1C38C:11-26); the rectangle walk of each frame reaches them only from a
        // head inside the cut (f4a_frame)
        int map_actors = 0;
        for(int i = 0; i < 0x100; i++) if(m->dropped[i] && (m->flags[i] & 0x18) == 0) map_actors++;
        char b[240];
        snprintf(b, sizeof(b), "the create took %s %d behind its own place: %d actor and %d object records cut out of the main list (%d..%d)",
                 live_taken ? "live record" : "L", r, m->f4a_dropped_actors, m->f4a_dropped_objs, m->f4a_first, m->f4a_last);
        // plan 109 F4a-1e: cut map actors keep their turns by number (2AB7A / 13305); the frame's walk decides their drawing
        f4a_active = true;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST free L: %s\n", b);
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST created record %d type %x at %d,%d,%d\n", r, w & 0x3FF, x, y, z);
}

/* [U6 orig] plan 109 F4c-2a: 0x1A867 handed out party member r's cut actor record as the new object - representation B:
 * nuvie's Actor r takes the record's position and word (status, worktype, party membership stay; 2722E / 14EDF keep the
 * roster), shows on the map (1CB82 draws a record < 0x100 with its word); the created object is consumed; the member's
 * old children (cut with it, 0x1A867 relinks r after i4) leave its nuvie inventory for the holder */
void U6ObjListBridge::f4c_take_actor(Obj *o, int r, int z, int y, int x, int w)
{
    Game *g = Game::get_game();
    ObjManager *om = g->get_obj_manager();
    Actor *a = g->get_actor_manager()->get_actor((uint8)r);
    if(!a) { stop("free L: the create took an actor record without an actor"); return; }
    if(o->obj_n == OBJ_U6_SILVER_SERPENT)
        { stop("free L: the create took an actor record for a serpent body segment (an actor's surrounding object: not translated)"); return; }
    txn_begin(U6OL_CLEANUP);
    if(o->obj_n == OBJ_U6_EGG) g->get_egg_manager()->remove_egg(o);
    if(o->status & OBJ_STATUS_TEMPORARY) om->temp_obj_list_remove(o);
    om->unlink_from_engine(o, false);
    // the caller may keep the pointer (EggManager's create_map pushes it first): the consumed object waits unbound
    if(!f4a_holder) { f4a_holder = new Obj(); f4a_holder->make_container(); }
    f4a_holder->container->add(o);
    o->set_in_container(f4a_holder);
    f4c_consumed = o;
    std::string inv;
    U6LList *il = a->get_inventory_list();
    std::vector<Obj *> items;
    for(U6Link *l = il ? il->start() : NULL; l; l = l->next) items.push_back((Obj *)l->data);
    for(size_t i = 0; i < items.size(); i++)
    {
        Obj *it = items[i];
        if(it->is_readied()) a->remove_readied_object(it, false);
        il->remove(it);
        if(!f4a_holder) { f4a_holder = new Obj(); f4a_holder->make_container(); }
        f4a_holder->container->add(it);
        it->set_in_container(f4a_holder);
        f4a_parked.insert(it);
        if(inv.size() < 120) { char e[16]; snprintf(e, sizeof(e), " %d", obj_record(it)); inv += e; }
    }
    // [U6 orig] plan 109 F4c-1: the consumed entry's children keep r as their parent word (state 8) - the original's
    // inventory of actor r is the records under r (0x19D00 / 0x19D59), so they are its unreadied inventory now
    f4c_kids_out.clear();
    std::vector<Obj *> kids;
    // (plan 109 §513 R2b-2c-5 S1a: the list is the chain order - walked from the end, each put at the inventory's head
    // (list_add_obj pos 0), so the inventory starts with them in the chain order, as before the loaded-order fix)
    for(U6Link *l = o->container ? o->container->end() : NULL; l; l = l->prev) kids.push_back((Obj *)l->data);
    for(size_t i = 0; i < kids.size(); i++)
    {
        o->container->remove(kids[i]);
        a->inventory_add_object(kids[i], NULL, false);
        f4c_kids_out.push_back(std::make_pair(kids[i], r));
    }
    txn_end();
    a->u6_place((uint16)x, (uint16)y, (uint8)z);
    static_cast<U6Actor *>(a)->u6_set_type_keep_frame((uint16)(w & 0x3FF));
    a->set_frame_n((uint16)(w >> 10));
    a->show();
    // [U6 orig] plan 109 §422: 0x1A867 wrote the new object's flags into ds:A0AB[r] - the one flags byte of that record: the
    // member's own bits (invisible 0x02, charmed 0x04, cursed 0x40 ...) are the object's now. nuvie's actor takes them, so
    // the payload syncs (effect render, save) no longer put the member's old byte back into the model
    for(int bit = 0; bit < 8; bit++)
        if(bit != 3 && bit != 4) a->set_obj_flag((uint8)bit, ((m->flags[r] >> bit) & 1) != 0);
    f4c_actor = r; f4c_actors.insert(r);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST free L: the create took party member record %d as the object (word %x at %d,%d,%d); its items held:%s\n", r, w, x, y, z, inv.c_str());
}

/* [U6 orig] plan 109 F4a-1d: a window change with records cut out - 1BD48's write-out walks from nxt[0x100] and leaves
 * them out; the reads (0x1C098) take what the free chain hands out. Preflight on a copy: a read of a cut actor record
 * (F4c-1), L, a live record or the chain's end stops; else every cut map object is parked before nuvie's own unload
 * (its cleanup would delete them while their records stay) */
bool U6ObjListBridge::f4a_window_prepare(int z, int y, int x)
{
    if(!shadow || !f4a_active)
        return true;
    std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(*m));
    const size_t e0 = t->events.size(), a0 = t->alloc_log.size();
    t->window(*this, z, y, x);
    bool blocks = false;
    for(size_t e = e0; e < t->events.size(); e++) if(t->events[e].kind == 'U' || t->events[e].kind == 'L') blocks = true;
    if(!blocks)
        return true;
    // the reads run on through the cut records into L and the live list: 0x1C098's merge (or 0x1BFE7 on the cycle it
    // left) never ends - the live update hangs there as the original (leader_update's u6_hang); nothing to translate
    const bool hangs = t->merge_hang || t->inv_hang;
    if(getenv("U6_OBJLIST_TRACE"))
    {
        fprintf(stderr, "U6OBJLIST free L: window change with records cut out - the copy's reads %s\n", hangs ? "end in the merge's hang" : "complete");
        std::string ks; int cnt[6] = {0, 0, 0, 0, 0, 0}, seq = 0;   // (plan 109 F4c-1: what the reads take, by kind)
        for(size_t i = a0; i + 2 < t->alloc_log.size(); i += 3, seq++)
        {
            const int r = t->alloc_log[i + 1], kk = t->alloc_log[i + 2];
            if(kk >= 0 && kk < 6) cnt[kk]++;
            if((kk != 0 && kk != 5) || (kk == 5 && r < 0x100))
                if(ks.size() < 300) { char e[32]; snprintf(e, sizeof(e), " #%d %d:%d", seq, r, kk); ks += e; }
        }
        fprintf(stderr, "U6OBJLIST free L: the copy's reads took free %d L %d actor %d object %d end %d cut %d;%s\n", cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5], ks.c_str());
    }
    for(size_t i = a0; !hangs && i + 2 < t->alloc_log.size(); i += 3)
    {
        const int r = t->alloc_log[i + 1], kind = t->alloc_log[i + 2];
        if(kind == 2 || kind == 3 || kind == 4)
        {
            char b[200];
            snprintf(b, sizeof(b), "free L: a window change's read takes record %d (%s: not translated)", r,
                     kind == 1 ? "L" : kind == 2 ? "a live actor" : kind == 3 ? "a live object" : kind == 4 ? "the chain's end" : "a cut actor, F4c-1");
            stop(b); return false;
        }
    }
    for(int r = 0x100; r < U6ObjList::N; r++)
        if(m->dropped[r] && (m->objw[r] & 0x3FF) == OBJ_U6_POWDER_KEG && (m->objw[r] >> 10) != 0)
            { stop("free L: an armed keg among the records cut out (331E9 / 333BB by record number: not translated)"); return false; }
    f4a_park();
    return shadow;
}

/* plan 109 F4a-1c: after 18146's rebuild nothing reaches the cut map records - their nuvie objects leave the map (kept
 * bound, eggs / temporary registrations off), held apart from S7e's parking */
void U6ObjListBridge::f4a_park()
{
    Game *g = Game::get_game();
    ObjManager *om = g->get_obj_manager();
    std::string list;
    txn_begin(U6OL_CLEANUP);
    for(int r = 0x100; r < U6ObjList::N; r++)
    {
        if(!m->dropped[r] || (m->flags[r] & 0x18) != 0 || !rec_obj[r] || f4a_parked.count(rec_obj[r]))
            continue;
        Obj *o = rec_obj[r];
        if(o->get_engine_loc() != OBJ_LOC_MAP)
            continue;
        if(o->obj_n == OBJ_U6_EGG) g->get_egg_manager()->remove_egg(o);
        if(o->status & OBJ_STATUS_TEMPORARY) om->temp_obj_list_remove(o);
        om->unlink_from_engine(o, false);
        if(!f4a_holder) { f4a_holder = new Obj(); f4a_holder->make_container(); }
        f4a_holder->container->add(o);
        o->set_in_container(f4a_holder);
        f4a_parked.insert(o);
        if(list.size() < 160) { char e[24]; snprintf(e, sizeof(e), " %d", r); list += e; }
    }
    txn_end();
    f4a_hide.clear();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST free L: the cache rebuild left the cut map records unreachable - parked:%s\n", list.c_str());
}

/* plan 109 F4a-1b: the cut map records the original's frame does not draw - on a copy (area_first sets ds:BDD8), the
 * drawn rectangle's walk from its cache head (19E9E / 19DCD); a cut light source stops (native lighting reads cells) */
void U6ObjListBridge::f4a_frame(int x0, int y0, int x1, int y1, int z)
{
    f4a_hide.clear();
    if(!shadow || !f4a_active || m->dropped.empty())
        return;
    std::unique_ptr<U6ObjList::Mem> t(new U6ObjList::Mem(*m));
    t->level = z;
    std::vector<char> shown(U6ObjList::N, 0);
    const int h0 = t->head_tent(0, y0 < 0 ? 0 : y0, x0 < 0 ? 0 : x0), h1 = t->head_tent(0, y1, x1 + 1);
    for(int r = t->area_first(y1, x1, y0, x0); r >= 0; r = t->area_next())
        shown[r] = 1;
    if(t->area_hang) { stop("free L: the frame's rectangle walk went round a cycle with records cut out (not translated)"); return; }
    TileManager *tm = Game::get_game()->get_tile_manager();
    std::string hidden;
    // [U6 orig] plan 109 F4a-1e: 1CB82 draws actor records through the same walk (1CB82:45-103) - a cut map actor the walk
    // does not reach is not drawn; a cut record its own move put back into the main list (1B26F) is drawn again
    std::vector<char> live = m->live_set();
    f4a_hide_actors.clear();
    for(int r = 0; r < 0x100; r++)                       // (plan 109 §480b, codex: record 0 can be cut - the load's 0x1B59D)
        // (plan 109 §493, codex: or an actor record the main list no longer reaches without a cut mark - record 0 aboard
        // after a relocation into the cut chain; 1CB82's rectangle walk cannot draw it either)
        if((m->dropped[r] || m->objw[r] != 0) && !live[r] && (m->flags[r] & 0x18) == 0 && !shown[r])
            { f4a_hide_actors.insert(r); if(hidden.size() < 160) { char e[24]; snprintf(e, sizeof(e), " a%d", r); hidden += e; } }
    for(int r = 0x100; r < U6ObjList::N; r++)
    {
        if(!m->dropped[r] || live[r] || (m->flags[r] & 0x18) != 0 || shown[r] || !rec_obj[r] || f4a_parked.count(rec_obj[r]))
            continue;
        Obj *o = rec_obj[r];
        // (a cut light source the walk misses gives no light either: 18F86 lights through the same walk; MapWindow's
        // lighting pass skips the hidden set)
        f4a_hide.insert(o);
        if(hidden.size() < 160) { char e[24]; snprintf(e, sizeof(e), " %d", r); hidden += e; }
    }
    (void)tm;
    static std::string last;
    if(getenv("U6_OBJLIST_TRACE") && hidden != last)
        fprintf(stderr, "U6OBJLIST free L frame %d,%d-%d,%d (heads %d..%d): %u cut map records not drawn:%s\n", x0, y0, x1, y1, h0, h1, (unsigned)(f4a_hide.size() + f4a_hide_actors.size()), hidden.c_str());
    last = hidden;
}

void U6ObjListBridge::mirror_delete(int actor_id, Obj *o)
{
    if(!shadow) return;
    int r = actor_id >= 0 ? actor_id : obj_record(o);
    if(r < 0) { stop("delete of a record the model does not know"); return; }
    if(!m->del(r)) { stop("model: the original would hang deleting this record (0x1AC65 cannot spill a child)"); return; }
    bind_events();
}

void U6ObjListBridge::mirror_relocate_obj(Obj *o)
{
    if(!shadow) return;
    int r = obj_record(o);
    if(r < 0 || m->relocate(r, o->z, o->y, o->x) < 0) { stop("object relocation not mirrored"); return; }
    bind_events();
}

void U6ObjListBridge::mirror_objw(int actor_id, Obj *o, int w)
{
    if(!shadow) return;
    int r = actor_id >= 0 ? actor_id : obj_record(o);
    if(r >= 0) m->objw[r] = w & 0xFFFF;
}

void U6ObjListBridge::mirror_lit(Obj *o, bool lit)
{
    if(!shadow) return;
    int r = obj_record(o);
    if(r < 0) return;
    m->objw[r] = u6_objw(o);
    if(lit) m->flags[r] |= 0x80; else m->flags[r] &= 0x7F;
}

void U6ObjListBridge::mirror_clear_temporary(Obj *o)
{
    if(!shadow) return;
    int r = obj_record(o);
    if(r >= 0) m->flags[r] &= 0xDF;
}

void U6ObjListBridge::mirror_quality(int actor_id, Obj *o, int q)
{
    if(!shadow) return;
    int r = actor_id >= 0 ? actor_id : obj_record(o);
    if(r >= 0) m->qty[r] = (m->qty[r] & 0xFF) | ((q & 0xFF) << 8);
}

void U6ObjListBridge::mirror_alignment(int actor_id, int bits)
{
    if(!shadow || actor_id < 0 || actor_id > 0xFF) return;
    m->astat[actor_id] = (m->astat[actor_id] & 0x9F) | (bits & 0xFF);
}

void U6ObjListBridge::mirror_egg_hatched(Obj *egg)
{
    if(!shadow) return;
    int r = obj_record(egg);
    if(r < 0) { stop("hatched egg without a record"); return; }
    m->flags[r] |= 0x42;
}

/* [U6 orig] cmd_get 0x30F85 (plan 28 17.7). */
void U6ObjListBridge::cmd_get_begin(Obj *o)
{
    cmd_on = false;
    if(!shadow)
        return;
    cmd_r = obj_record(o);
    if(cmd_r < 0)
        { stop("get: the object has no record"); return; }
    cmd_qword = m->qty[cmd_r];
    cmd_objw = m->objw[cmd_r];
    cmd_type = cmd_objw & 0x3FF;
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
}

void U6ObjListBridge::cmd_get_end(Obj *o, Actor *leader, U6ObjListGet kind, bool surface)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[200];
    int r = cmd_r, L = leader->get_actor_num(), res = r;
    if(kind == U6OL_GET_STACK)
    {
        int free_before = m->obj_free_n;
        int e_before = -1;   // the record nuvie merged into, if any
        Obj *E = NULL;
        for(size_t i = 0; i < cmd_destroyed.size(); i++)
            if(cmd_destroyed[i].first != o) { E = cmd_destroyed[i].first; e_before = cmd_destroyed[i].second; }
        if(cmd_destroyed.size() > 1 || (E && e_before < 0))
            { stop("get: nuvie destroyed more than the merged stack, or an unbound object"); return; }
        res = m->add_stack(cmd_qword, cmd_type, L);                         // 0x31219
        int allocated = free_before - m->obj_free_n;
        if(res < 0 && !m->uninit && m->stack_class(cmd_type) == 2 && (cmd_qword & 0xFF) == 0 && allocated == 0 && cmd_destroyed.empty())
        {
            // [U6 orig] plan 109 §513 R2b-2c-5 K1e-a: a zero count with no target - 0x1B701 returned -1, 0x31229 is skipped (30F85.c
            // 110-113): the source record stays on the map, bound to nuvie's untouched object
            if(!o->is_on_map() || obj_record(o) != r || (m->flags[r] & 0x18) != 0 || (m->objw[r] & 0x3FF) != o->obj_n
               || (m->objw[r] >> 10) != o->frame_n || (m->qty[r] & 0xFF) != (o->qty & 0xFF) || (m->qty[r] >> 8) != o->quality)
                { stop("get: a zero count with no target - nuvie's source is not the record left on the map"); return; }
            if(surface && !m->ok_all(r))                                    // 0x31385 / 0x3139E on the selected record
                m->mark_ok(r);
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST get: record %d type %x zero count, no target - left on the map\n", r, cmd_type);
            verify();
            return;
        }
        if(res < 0 || m->uninit)
            { stop("get: 0x1B701 failed in the model"); return; }
        // (K1b: a rest over 0x90 - more than one new record, class 2 only; a merge E has none)
        if(E ? !(allocated == 0 && res == e_before) : !(allocated == 1 || (allocated > 1 && m->stack_class(cmd_type) == 2)))
            { snprintf(b, sizeof(b), "get: stack merge differs (model record %d, %d new; nuvie merged into record %d)", res, allocated, e_before); stop(b); return; }
        unbind_obj(o);                                                      // R lives on in nuvie
        if(!m->del(r))                                                      // 0x31229
            { stop("get: the original would hang deleting the source record"); return; }
        bind_events();
        if(E)
            { unbind_obj(E); destroyed_bound.erase(E); }
        bind(res, o);
        if(allocated > 1 && !stack2_rest("get", res, allocated, L, o))
            return;
    }
    else
    {
        if(!cmd_destroyed.empty())
            { stop("get: nuvie destroyed an object while moving one"); return; }
        if(m->into_container(kind == U6OL_GET_TORCH ? 0x18 : 0x10, L, r) < 0)   // 0x3128A / 0x3129B
            { stop("get: 0x1B59D refused in the model"); return; }
        // [U6 orig] 0x312A0-0x31359, after the move: the payload changes
        int t = cmd_type, w = m->objw[r];
        if(t == 0x7A || t == 0x91) w = t;
        else if(t == 0x62 && (w >> 10) == 0) w = t | 0x400;
        else if(t == 0x1A7) w = (w & 0xFC00) | 0x1A4;
        m->objw[r] = w;
    }
    if(surface && !m->ok_all(r))                                            // 0x31385 / 0x3139E on the selected record
        m->mark_ok(r);
    // the result must be what nuvie holds
    int st = m->flags[res] & 0x18, cls = m->stack_class(cmd_type);
    int units = cls == 4 ? m->qty[res] : cls == 2 ? (m->qty[res] & 0xFF) : 1;
    int nq = cls == 4 ? o->qty : cls == 2 ? (o->qty & 0xFF) : 1;
    bool readied = o->is_readied();
    if((m->objw[res] & 0x3FF) != o->obj_n || (m->objw[res] >> 10) != o->frame_n || units != nq
       || st != (readied ? 0x18 : 0x10) || m->parent(res) != L)
        { snprintf(b, sizeof(b), "get: result differs (model record %d word %x units %d state %x parent %d; nuvie type %x frame %d qty %d readied %d)", res, m->objw[res], units, st, m->parent(res), o->obj_n, o->frame_n, nq, (int)readied); stop(b); return; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST get: record %d -> %d type %x\n", r, res, cmd_type);
    verify();
}

/* [U6 orig] cmd_drop 0x30B6A landing (plan 28 18). */
void U6ObjListBridge::cmd_drop_begin(Obj *s, Actor *owner, uint16 qty)
{
    cmd_on = false;
    if(!shadow)
        return;
    cmd_r = obj_record(s);
    if(cmd_r < 0)
        { stop("drop: the object has no record"); return; }
    cmd_objw = m->objw[cmd_r];
    cmd_type = cmd_objw & 0x3FF;
    int cls = m->stack_class(cmd_type);
    // [U6 orig] 0x30DBB / 0x30E86 / 0x30EE3: class 2 = (quality byte << 8) | quantity, otherwise the quantity
    cmd_qword = cls == 2 ? ((m->qty[cmd_r] & 0xFF00) | (qty & 0xFF)) : qty;
    if(cls == 2 && (m->qty[cmd_r] >> 8) != s->quality)
        { stop("drop: quality differs between the model and nuvie"); return; }
    cmd_owner = owner->get_actor_num();
    cmd_qty = qty;
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
}

void U6ObjListBridge::cmd_drop_end(U6ObjListDrop kind, Obj *s, Obj *result, Obj *first, int x, int y, int z)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[220];
    int r = cmd_r, O = cmd_owner, t = cmd_type, res = -1;
    bool stack = (kind == U6OL_DROP_BREAK_STACK || kind == U6OL_DROP_CONT_STACK || kind == U6OL_DROP_MAP_STACK);
    // plan 109i-42 §205 / plan 109 §513 3a-1: nuvie walks the owner's subtree as 0x1B8B8 for every stack class now
    // (units_subtract_check); E is found below
    bool gold = stack;
    // nuvie's deletions during the landing: s (all units used / broken) and, for a merge in the container, E
    bool s_gone = false; Obj *E = NULL; int e_rec = -1;
    for(size_t i = 0; i < cmd_destroyed.size() && !gold; i++)
    {
        if(cmd_destroyed[i].first == s) s_gone = true;
        else if(!E) { E = cmd_destroyed[i].first; e_rec = cmd_destroyed[i].second; }
        else { stop("drop: nuvie destroyed more objects than the landing explains"); return; }
    }
    if(E && (kind != U6OL_DROP_CONT_STACK || e_rec < 0))
        { stop("drop: nuvie destroyed an unexpected object"); return; }
    int allocated = 0;
    if(kind == U6OL_DROP_CONT_STACK)
    {
        int fr = obj_record(first);
        if(fr < 0) { stop("drop: the container has no record"); return; }
        int before = m->obj_free_n;
        res = m->add_stack(cmd_qword, t, fr);                               // 0x30EB1
        allocated = before - m->obj_free_n;
        if(res < 0 || m->uninit) { stop("drop: 0x1B701 failed in the model"); return; }
        // a merge target only when no record was allocated (a deleted source's record can be reused for the new one)
        for(size_t i = 0; gold && allocated == 0 && i < cmd_destroyed.size(); i++)
            if(cmd_destroyed[i].second == res) { E = cmd_destroyed[i].first; e_rec = res; }
        // (K1b: a rest over 0x90 - more than one new record, class 2 only; a merge E has none)
        if(E ? !(allocated == 0 && res == e_rec) : !(allocated == 1 || (allocated > 1 && m->stack_class(t) == 2)))
            { snprintf(b, sizeof(b), "drop: container merge differs (model record %d, %d new; nuvie merged into record %d)", res, allocated, e_rec); stop(b); return; }
        m->mark_ok(res);                                                    // 0x30F46
    }
    else if(kind == U6OL_DROP_MAP_STACK)
    {
        res = m->create_on_map(z, y, x, cmd_qword, 0, t);                  // 0x30F3A -> 0x1A80C -> 0x1A867, frame 0
        if(res < 0)
        {
            // [U6 orig] plan 109i-40d2a: the pool is empty - no floor record; 0x30F46 marks record -1 (ds:A0AA, the walk
            // from ds:BDD8) and 0x30F50 still takes the units from the holder. nuvie made its floor object first: it goes.
            if(!result || result == s || obj_record(result) >= 0 || !result->is_on_map() || result->x != x || result->y != y
               || result->z != z || (result->container && result->container->start()))
                { stop("drop: no free record and nuvie's floor object is not its own new one"); return; }
            std::vector<int> marked = m->mark_neg();
            ActorManager *am = Game::get_game()->get_actor_manager();
            Actor *a255 = am->get_actor(0xFF);
            a255->u6_set_status_byte(a255->u6_status_byte() | 0x01);
            for(size_t i = 0; i < marked.size(); i++)
            {
                Obj *mo = record_obj(marked[i]);
                if(mo) mo->set_ok_to_take(true);
            }
            txn_begin(U6OL_CLEANUP);
            Game::get_game()->get_obj_manager()->unlink_from_engine(result);
            delete_obj(result);
            txn_end();
            result = NULL;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST drop: no free record - record -1 marked (%d more), nuvie's floor object removed\n", (int)marked.size());
        }
        else
            m->mark_ok(res);                                                // 0x30F46
    }
    if(gold)
    {
        if(!units_subtract_check("drop", cmd_qword, t, O, e_rec))
            return;
    }
    else if(stack)
    {
        // [U6 orig] 0x30DE4 / 0x30F50: subtract from the owner's whole subtree, first match first; nuvie took the
        // units from s, so the model must change exactly r
        std::vector<int> recs; std::vector<int> old_w, old_q;
        std::vector<char> lv = m->live_set();               // (stale free payload, 0x1CFDD)
        for(int i = 0x100; i < U6ObjList::N; i++)
            if(lv[i] && m->objw[i] && (m->flags[i] & 0x18) && m->is_desc(O, i))
                { recs.push_back(i); old_w.push_back(m->objw[i]); old_q.push_back(m->qty[i]); }
        int old_units = m->units(r);
        if(result == s)
            unbind_obj(s);                                                  // the whole stack moved on; r goes
        m->subtract(cmd_qword, t, O);
        for(size_t k = 0; k < recs.size(); k++)
            if(recs[k] != r && (m->objw[recs[k]] != old_w[k] || m->qty[recs[k]] != old_q[k]))
                { snprintf(b, sizeof(b), "drop: the original takes the units from record %d, nuvie from record %d", recs[k], r); stop(b); return; }
        bool r_gone = m->objw[r] == 0;
        if(r_gone != (s_gone || result == s))
            { stop("drop: the source stack is gone on one side only"); return; }
        if(!r_gone)
        {
            int cls = m->stack_class(t), nq = cls == 4 ? s->qty : (s->qty & 0xFF);
            if(m->units(r) != nq || old_units - m->units(r) != cmd_qty)
                { snprintf(b, sizeof(b), "drop: remaining units differ (model %d, nuvie %d)", m->units(r), nq); stop(b); return; }
        }
    }
    else if(kind == U6OL_DROP_BREAK_FRAME)
    {
        m->objw[r] = t | ((t == 0x1A1 ? 1 : 2) << 10);                      // 0x30DF2 / 0x30E10
        if(m->relocate(r, z, y, x) < 0) { stop("drop: relocation refused in the model"); return; }
        m->mark_ok(r);
        res = r;
    }
    else if(kind == U6OL_DROP_BREAK_DELETE)
    {
        if(!s_gone) { stop("drop: nuvie kept the broken object"); return; }
        if(!m->del(r)) { stop("drop: the original would hang deleting the broken object"); return; }
    }
    else if(kind == U6OL_DROP_CONT_OBJ)
    {
        int fr = obj_record(first);
        if(fr < 0 || m->into_container(8, fr, r) < 0) { stop("drop: 0x1B59D refused in the model"); return; }
        m->mark_ok(r);
        res = r;
    }
    else if(kind == U6OL_DROP_MAP_OBJ)
    {
        if(m->relocate(r, z, y, x) < 0) { stop("drop: relocation refused in the model"); return; }
        m->mark_ok(r);
        res = r;
    }
    bind_events();
    if(E) { unbind_obj(E); destroyed_bound.erase(E); }
    if(res >= 0 && result)
    {
        if(stack) bind(res, result);
        if(kind == U6OL_DROP_CONT_STACK && allocated > 1 && !stack2_rest("drop", res, allocated, m->parent(res), result))
            return;
        int cls = m->stack_class(t);
        int units = cls == 4 ? m->qty[res] : cls == 2 ? (m->qty[res] & 0xFF) : 1;
        int nq = cls == 4 ? result->qty : cls == 2 ? (result->qty & 0xFF) : 1;
        int st = m->flags[res] & 0x18;
        bool where_ok = result->is_on_map() ? (st == 0 && m->X(res) == result->x && m->Y(res) == result->y && m->Z(res) == result->z)
                                            : (st == 8 && result->get_container_obj() && m->parent(res) == obj_record(result->get_container_obj()));
        if((m->objw[res] & 0x3FF) != result->obj_n || (m->objw[res] >> 10) != result->frame_n || units != nq || !where_ok)
            { snprintf(b, sizeof(b), "drop: result differs (model record %d word %x units %d flags %x; nuvie type %x frame %d qty %d)", res, m->objw[res], units, m->flags[res], result->obj_n, result->frame_n, nq); stop(b); return; }
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST drop: kind %d record %d -> %d type %x\n", (int)kind, r, res, t);
    verify();
}

/* [U6 orig] plan 109 §513 R2b-2c-5 K1b: 0x1B701 class 2 with a rest over 0x90 (n > 0x90 without a target, or an overfull target's rest:
 * n grows by lo - 0x90) makes more than one new record (1B701.c 51-60): each 0x1A968 links its record right after par (1A968.c 22), so
 * the result (the last made, res) is par's first child and the earlier full ones (q << 8 | 0x90) follow it in chain order. nuvie's
 * u6_stack2_add put the same at its list head: o, then its full copies. Binds the allocated - 1 earlier records to those copies, in
 * step; false: stopped. */
bool U6ObjListBridge::stack2_rest(const char *what, int res, int allocated, int par, Obj *o)
{
    char b[260];
    U6LList *list = NULL;
    if(o->is_in_container())
        list = o->get_container_obj() ? o->get_container_obj()->container : NULL;
    else
    {
        Actor *h = o->get_actor_holding_obj();
        list = h ? h->get_inventory_list() : NULL;
    }
    U6Link *link = list ? list->start() : NULL;
    if(!link || link->data != o || m->first_child(par) != res)
        { snprintf(b, sizeof(b), "%s: more new records - nuvie's result is not its list head or record %d not the first child of %d", what, res, par); stop(b); return false; }
    int rr = res;
    for(int k = 1; k < allocated; k++)
    {
        rr = m->next_child(par, rr);
        link = link->next;
        Obj *f = link ? (Obj *)link->data : NULL;
        if(rr < 0x100 || rec_obj[rr] || !f || obj_record(f) >= 0 || m->objw[rr] != (int)(f->obj_n | (f->frame_n << 10)) || m->qty[rr] != f->qty
           || (m->qty[rr] & 0xFF) != 0x90 || (m->qty[rr] >> 8) != f->quality || (m->flags[rr] & 0x18) != (m->flags[res] & 0x18)
           || f->is_temporary() != ((m->flags[rr] & 0x20) != 0))
        {
            snprintf(b, sizeof(b), "%s: new record %d (%d of %d new) differs from nuvie's list entry (type %x frame %d qty %x)", what, rr, k + 1, allocated,
                     f ? f->obj_n : 0, f ? f->frame_n : 0, f ? f->qty : 0);
            stop(b); return false;
        }
        bind(rr, f);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST %s: K1b new record %d (%d of %d new, qty %x) bound to nuvie's copy\n", what, rr, k + 1, allocated, m->qty[rr]);
    }
    return true;
}

/* [U6 orig] plan 109i-42 §205: nuvie's u6_subtract_gold has run; the model's 0x1B8B8 over par (qword, gold) must delete exactly the records
 * nuvie destroyed (e_rec: nuvie's merged destination E apart) and leave every other gold record's word as its object holds it. */
/* plan 109 §513 3a-1: gold_subtract_check for any stack type - the model's 0x1B8B8(qword, t, par) against nuvie's
 * Actor::u6_subtract_units: the same records gone, every other record of the type with its units as its object holds them */
bool U6ObjListBridge::units_subtract_check(const char *what, int qword, int t, int par, int e_rec)
{
    if(t == 0x58)
        return gold_subtract_check(what, qword, par, e_rec);
    char b[200];
    std::vector<int> recs;
    std::vector<char> lv = m->live_set();
    for(int i = 0x100; i < U6ObjList::N; i++)
        if(lv[i] && m->objw[i] && (m->flags[i] & 0x18) && m->is_desc(par, i))
            recs.push_back(i);
    size_t ev0 = m->events.size();
    m->subtract(qword, t, par);
    if(model_broken())
        { stop("model: broken order / undefined behaviour in 0x1B8B8"); return false; }
    for(size_t k = 0; k < recs.size(); k++)
    {
        int r = recs[k];
        if(r == e_rec)
            continue;
        bool model_gone = model_deleted_since(ev0, r), nuvie_gone = false;
        for(size_t i = 0; i < cmd_destroyed.size(); i++)
            if(cmd_destroyed[i].second == r) nuvie_gone = true;
        if(model_gone != nuvie_gone)
            { snprintf(b, sizeof(b), "%s: record %d of type %x is gone on one side only (model %d, nuvie %d)", what, r, t, (int)model_gone, (int)nuvie_gone); stop(b); return false; }
        if(model_gone || (m->objw[r] & 0x3FF) != t)
            continue;
        Obj *o = record_obj(r);
        if(!o || (o->qty & 0xFF) != (m->qty[r] & 0xFF))
            { snprintf(b, sizeof(b), "%s: record %d of type %x differs (model count %d, nuvie %d)", what, r, t, m->qty[r] & 0xFF, o ? (int)(o->qty & 0xFF) : -1); stop(b); return false; }
    }
    for(size_t i = 0; i < cmd_destroyed.size(); i++)
        if(cmd_destroyed[i].second >= 0 && cmd_destroyed[i].second != e_rec && !model_deleted_since(ev0, cmd_destroyed[i].second))
            { snprintf(b, sizeof(b), "%s: nuvie destroyed record %d the model kept", what, cmd_destroyed[i].second); stop(b); return false; }
    return true;
}

bool U6ObjListBridge::gold_subtract_check(const char *what, int qword, int par, int e_rec)
{
    char b[200];
    std::vector<int> recs;
    std::vector<char> lv = m->live_set();                   // (stale free payload, 0x1CFDD)
    for(int i = 0x100; i < U6ObjList::N; i++)
        if(lv[i] && m->objw[i] && (m->flags[i] & 0x18) && m->is_desc(par, i))
            recs.push_back(i);
    size_t ev0 = m->events.size();
    m->subtract(qword, 0x58, par);
    if(model_broken())
        { stop("model: broken order / undefined behaviour in 0x1B8B8"); return false; }
    for(size_t k = 0; k < recs.size(); k++)
    {
        int r = recs[k];
        if(r == e_rec)
            continue;
        bool model_gone = model_deleted_since(ev0, r), nuvie_gone = false;
        for(size_t i = 0; i < cmd_destroyed.size(); i++)
            if(cmd_destroyed[i].second == r) nuvie_gone = true;
        if(model_gone != nuvie_gone)
            { snprintf(b, sizeof(b), "%s: gold record %d is gone on one side only (model %d, nuvie %d)", what, r, (int)model_gone, (int)nuvie_gone); stop(b); return false; }
        if(model_gone || (m->objw[r] & 0x3FF) != 0x58)
            continue;
        Obj *o = record_obj(r);
        if(!o || o->qty != m->qty[r])
            { snprintf(b, sizeof(b), "%s: gold record %d differs (model word %x, nuvie %d)", what, r, m->qty[r], o ? (int)o->qty : -1); stop(b); return false; }
    }
    for(size_t i = 0; i < cmd_destroyed.size(); i++)
        if(cmd_destroyed[i].second >= 0 && cmd_destroyed[i].second != e_rec && !model_deleted_since(ev0, cmd_destroyed[i].second))
            { snprintf(b, sizeof(b), "%s: nuvie destroyed record %d the model kept", what, cmd_destroyed[i].second); stop(b); return false; }
    return true;
}

bool U6ObjListBridge::model_deleted_since(size_t ev0, int r) const
{
    for(size_t e = ev0; e < m->events.size(); e++)
        if(m->events[e].kind == 'D' && !m->events[e].recs.empty() && m->events[e].recs[0] == r)
            return true;
    return false;
}

/* [U6 orig] cmd_move 0x3151B, a map object (plan 28 19.8): 0x19C1A at the destination, then 0x1B59D(8, f, r) when
 * 0x2F739(r, f) and the weight < 0xFF, else 0x1B26F unless blocked or a cannon only turns. */
void U6ObjListBridge::cmd_move_map_begin(Obj *src, int x, int y, int z, Obj **first)
{
    cmd_on = false;
    *first = NULL;
    if(!shadow)
        return;
    cmd_r = obj_record(src);
    if(cmd_r < 0)
        { stop("move: the object has no record"); return; }
    if(!square_loaded(x, y, z))
        { stop("move: the destination is not in the loaded blocks"); return; }
    cmd_first = m->first_at(z, y, x, &tf[0x800], &basetile[0]);
    if(cmd_first >= 0x100)
    {
        *first = rec_obj[cmd_first];
        if(*first == NULL)
            { stop("move: the original's first record at the destination has no object"); return; }
    }
    cmd_objw = m->objw[cmd_r];
    cmd_type = cmd_objw & 0x3FF;
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
}

void U6ObjListBridge::cmd_move_map_end(U6ObjListMove kind, Obj *src, Obj *dest, bool nuvie_insert, bool orig_insert, int x, int y, int z)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[220];
    int r = cmd_r;
    if(nuvie_insert != orig_insert)
        { snprintf(b, sizeof(b), "move: nuvie %s the object into a container, the original (first record %d) %s", nuvie_insert ? "puts" : "does not put", cmd_first, orig_insert ? "does" : "does not"); stop(b); return; }
    if(nuvie_insert && obj_record(dest) != cmd_first)
        { snprintf(b, sizeof(b), "move: nuvie's container (record %d) is not the original's first record %d", obj_record(dest), cmd_first); stop(b); return; }
    if(!cmd_destroyed.empty())
        { stop("move: nuvie destroyed an object while moving one"); return; }
    if(kind == U6OL_MOVE_MAP_INSERT)
    {
        if(m->into_container(8, cmd_first, r) < 0)                          // 0x317A9
            { stop("move: 0x1B59D refused in the model, nuvie put the object in"); return; }
    }
    else if(kind == U6OL_MOVE_MAP_RELOCATE)
    {
        if(m->relocate(r, z, y, x) < 0)                                     // 0x318BD
            { stop("move: 0x1B26F refused in the model, nuvie moved the object"); return; }
    }
    bind_events();
    if(model_broken())
        { stop("model: broken order / undefined behaviour in a move"); return; }
    int st = m->flags[r] & 0x18;
    bool where_ok = src->is_on_map() ? (st == 0 && m->X(r) == src->x && m->Y(r) == src->y && m->Z(r) == src->z)
                                     : (st == 8 && src->get_container_obj() && m->parent(r) == obj_record(src->get_container_obj()));
    if((m->objw[r] & 0x3FF) != src->obj_n || !where_ok)
        { snprintf(b, sizeof(b), "move: result differs (model record %d word %x flags %x at %d,%d,%d; nuvie type %x)", r, m->objw[r], m->flags[r], m->X(r), m->Y(r), m->Z(r), src->obj_n); stop(b); return; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST move map: kind %d record %d first %d type %x\n", (int)kind, r, cmd_first, cmd_type);
    verify();
}

/* [U6 orig] plan 109 §513 R2b-2c-5 PB-1a: Pickpocket's take (24235.c 79-103). After the selection (r >= 0x100, flags & 0x18 != 0), 0x1E8B6
 * (a readied 0x4C refused, a readied lit torch burnt out), the weight, the flight and 0x1E937 (u6_unready_fx, before this): class 0 of
 * the masked type -> 0x1B59D(0x10, caster, r) - the record and its subtree right after the caster, flags (& 0xE7) | 0x10 (it refuses 0x4C
 * unless ds:065A, or the caster inside r; the result ignored); otherwise 0x1B701(qty[r], t, caster) + 0x1B8B8(qty[r] re-read, t, victim)
 * (gold / class 2: PB-1b). nuvie's take runs inside a command transaction between begin and end; what is not translated yet stops here,
 * before nuvie changes anything. */
void U6ObjListBridge::pickpocket_begin(Actor *caster, Actor *victim, Obj *obj)
{
    cmd_on = false;
    if(!shadow)
        return;
    char b[200];
    if(!txns.empty())
        { stop("pickpocket: inside another operation"); return; }
    int r = obj_record(obj), V = victim->get_actor_num();
    if(r < 0x100 || (m->flags[r] & 0x18) == 0 || !m->is_desc(V, r) || m->objw[r] != (int)(obj->obj_n | (obj->frame_n << 10)))
        { snprintf(b, sizeof(b), "pickpocket: the object is not a bound record of the victim %d (record %d)", V, r); stop(b); return; }
    int t = m->objw[r] & 0x3FF;
    if((t == 0x4C || (t == 0x5A && (m->objw[r] >> 10) == 1)) && (m->flags[r] & 0x18) == 0x18)   // (PB-2: u6_pickpocket_guard ends these)
        { snprintf(b, sizeof(b), "pickpocket: a 0x1E8B6 guard case reached the take - record %d type %x", r, t); stop(b); return; }
    const int cls = m->stack_class(t);
    pp_before.clear();
    if(cls != 0)
    {
        // plan 109 §513 PB-1b: fn_scope_irregular (nuvie's subtract) would read a merged-away target's container (S7e)
        if(!fn_irregular.empty())
            { stop("pickpocket: an irregular chain (S7e) - a stack take not translated"); return; }
        if(cls == 2 && (m->qty[r] >> 8) != obj->quality)
            { stop("pickpocket: quality differs between the model and nuvie"); return; }
        std::vector<int> recs; const int C = caster->get_actor_num();
        pp_collect(C, t, recs);
        if(V != C) pp_collect(V, t, recs);
        for(size_t k = 0; k < recs.size(); k++)
        {
            if(!rec_obj[recs[k]] || destroyed_bound.count(rec_obj[recs[k]]))
                { snprintf(b, sizeof(b), "pickpocket: record %d of type %x has no object (not translated)", recs[k], t); stop(b); return; }
            pp_before.push_back(std::make_pair(recs[k], rec_obj[recs[k]]));
        }
        cmd_qword = m->qty[r];                                               // 0x24509: the stored word
    }
    cmd_r = r;
    cmd_objw = m->objw[r];
    cmd_type = t;
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
}

void U6ObjListBridge::pickpocket_end(Actor *caster, Actor *victim, Obj *obj)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[220];
    int r = cmd_r, C = caster->get_actor_num();
    if(m->stack_class(cmd_type) != 0)
    {
        pickpocket_end_stack(caster, victim);
        return;
    }
    if(!cmd_destroyed.empty())
        { stop("pickpocket: nuvie destroyed an object while moving one"); return; }
    const int p0 = m->parent(r), f0 = m->flags[r];
    const int moved = m->into_container(0x10, C, r);                       // 0x2451C
    if(moved < 0 && (m->objw[r] & 0x3FF) == 0x4C && m->dat065a == 0)
    {
        // [U6 orig] plan 109 §513 PB-2: 0x1B59D refuses the amulet while ds:065A is clear - nothing moves, the result ignored
        Actor *h = obj->get_actor_holding_obj();
        if(obj_record(obj) != r || h != victim || m->parent(r) != p0 || m->flags[r] != f0 || obj->is_readied() != ((f0 & 0x18) == 0x18))
            { snprintf(b, sizeof(b), "pickpocket: the 0x1B59D amulet refusal differs (record %d parent %d flags %x; nuvie holder %d)", r, m->parent(r), m->flags[r], h ? h->get_actor_num() : -1); stop(b); return; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST pickpocket: record %d class 0 type 4c refused by 0x1B59D (ds:065A clear)\n", r);
        verify();
        return;
    }
    if(moved < 0)
        { snprintf(b, sizeof(b), "pickpocket: 0x1B59D refused record %d in the model, nuvie moved it", r); stop(b); return; }
    bind_events();
    if(model_broken())
        { stop("model: broken order / undefined behaviour in Pickpocket's 0x1B59D"); return; }
    Actor *h = obj->get_actor_holding_obj();
    if(h != caster || obj->is_readied() || obj->get_engine_loc() != OBJ_LOC_INV || m->parent(r) != C || (m->flags[r] & 0x18) != 0x10
       || m->objw[r] != (int)(obj->obj_n | (obj->frame_n << 10)))
        { snprintf(b, sizeof(b), "pickpocket: result differs (model record %d word %x flags %x parent %d; nuvie holder %d readied %d)", r, m->objw[r], m->flags[r], m->parent(r), h ? h->get_actor_num() : -1, (int)obj->is_readied()); stop(b); return; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST pickpocket: record %d class 0 type %x from %d to %d\n", r, cmd_type, victim->get_actor_num(), C);
    verify();
}

/* [U6 orig] plan 109 §513 PB-2: 0x1E8B6 tests the record's flags (& 0x18 == 0x18); nuvie decides on its own readied state - with the shadow
 * the two must agree (nuvie may hold a model-readied record unreadied, plan 41), else a named stop before any change (false). */
bool U6ObjListBridge::pickpocket_guard_ok(Obj *obj, Actor *victim)
{
    if(!shadow)
        return true;
    char b[200];
    const int r = obj_record(obj), V = victim->get_actor_num();
    if(r < 0x100 || !m->is_desc(V, r) || m->objw[r] != (int)(obj->obj_n | (obj->frame_n << 10)))
        { snprintf(b, sizeof(b), "pickpocket guard: the object is not a bound record of the victim %d (record %d)", V, r); stop(b); return false; }
    if(((m->flags[r] & 0x18) == 0x18) != obj->is_readied())
        { snprintf(b, sizeof(b), "pickpocket guard: record %d flags %x, nuvie readied %d", r, m->flags[r], (int)obj->is_readied()); stop(b); return false; }
    return true;
}

void U6ObjListBridge::pp_collect(int par, int t, std::vector<int> &out)
{
    for(int c = m->first_child(par); c >= 0; c = m->next_child(par, c))
    {
        if((m->objw[c] & 0x3FF) == t) out.push_back(c);
        pp_collect(c, t, out);
    }
}

static void pp_collect_obj(U6LList *l, uint16 t, std::vector<Obj *> &out)
{
    for(U6Link *link = l ? l->start() : NULL; link != NULL; link = link->next)
    {
        Obj *o = (Obj *)link->data;
        if(o->obj_n == t) out.push_back(o);
        if(o->container) pp_collect_obj(o->container, t, out);
    }
}

/* [U6 orig] plan 109 §513 R2b-2c-5 PB-1b: gold / class 2 - 0x1B701(qty[r], t, C) then 0x1B8B8(qty[r] re-read, t, V) (24235.c 101-102).
 * nuvie's steps (a merged target destroyed, its part perhaps destroyed again by the subtract) are not the model's one for one: the
 * records of type t under C and V before (pp_before) must go on both sides alike - a model-deleted record's object destroyed by nuvie, a
 * kept one's object kept unless it is the merge target (res with nothing allocated) - and afterwards the model's records (chain preorder)
 * and nuvie's objects (list preorder) of the type must pair up in word, units, quality, readied and temporary state; a record binds to
 * its own object, or (the merge target / a new record) to an unbound live object. */
void U6ObjListBridge::pickpocket_end_stack(Actor *caster, Actor *victim)
{
    char b[240];
    const int r = cmd_r, C = caster->get_actor_num(), V = victim->get_actor_num(), t = cmd_type, cls = m->stack_class(t);
    const size_t ev0 = m->events.size();
    const int u0 = m->uninit, free_before = m->obj_free_n;
    const int res = m->add_stack(cmd_qword, t, C);                          // 0x24509
    const int allocated = free_before - m->obj_free_n;
    if(m->uninit != u0 || m->pred_fail || model_broken())
        { stop("pickpocket: undefined behaviour in the model's 0x1B701"); return; }
    if(res < 0 && !(cls == 2 && (cmd_qword & 0xFF) == 0 && allocated == 0))
        { stop("pickpocket: 0x1B701 failed in the model (no free record)"); return; }
    if((m->objw[r] & 0x3FF) != t || model_deleted_since(ev0, r))
        { stop("pickpocket: the selected record is gone before 0x1B8B8"); return; }
    const int w2 = m->qty[r];                                               // 0x2451C: re-read
    m->subtract(w2, t, V);
    if(model_broken())
        { stop("model: broken order / undefined behaviour in Pickpocket's 0x1B8B8"); return; }
    for(size_t k = 0; k < pp_before.size(); k++)
    {
        const int rb = pp_before[k].first; Obj *ob = pp_before[k].second;
        bool mg = model_deleted_since(ev0, rb), ng = false;
        for(size_t i = 0; i < cmd_destroyed.size(); i++)
            if(cmd_destroyed[i].first == ob) ng = true;
        if(mg && !ng)
            { snprintf(b, sizeof(b), "pickpocket: the model deleted record %d of type %x, nuvie kept its object", rb, t); stop(b); return; }
        if(!mg && ng && !(rb == res && allocated == 0))
            { snprintf(b, sizeof(b), "pickpocket: nuvie destroyed record %d's object (type %x), the model kept the record", rb, t); stop(b); return; }
    }
    bind_events();
    int matched = 0, bound = 0;
    for(int side = 0; side < (V != C ? 2 : 1) && shadow; side++)
    {
        Actor *a = side == 0 ? caster : victim;
        std::vector<int> mr; std::vector<Obj *> no;
        pp_collect(a->get_actor_num(), t, mr);
        pp_collect_obj(a->get_inventory_list(), (uint16)t, no);
        if(mr.size() != no.size())
            { snprintf(b, sizeof(b), "pickpocket: actor %d holds %d records of type %x in the model, %d objects in nuvie", a->get_actor_num(), (int)mr.size(), t, (int)no.size()); stop(b); return; }
        for(size_t k = 0; k < mr.size(); k++)
        {
            const int rr = mr[k]; Obj *o = no[k];
            const bool units_ok = cls == 4 ? m->qty[rr] == o->qty : ((m->qty[rr] & 0xFF) == (o->qty & 0xFF) && (m->qty[rr] >> 8) == o->quality);
            if(m->objw[rr] != (int)(o->obj_n | (o->frame_n << 10)) || !units_ok || ((m->flags[rr] & 0x18) == 0x18) != o->is_readied()
               || ((m->flags[rr] & 0x20) != 0) != o->is_temporary())
                { snprintf(b, sizeof(b), "pickpocket: record %d (word %x qty %x flags %x) differs from nuvie's object (type %x frame %d qty %x quality %d readied %d)", rr, m->objw[rr], m->qty[rr], m->flags[rr], o->obj_n, o->frame_n, o->qty, o->quality, (int)o->is_readied()); stop(b); return; }
            Obj *cur = rec_obj[rr];
            bool before = false;
            for(size_t i = 0; i < pp_before.size(); i++) if(pp_before[i].first == rr) before = true;
            if(cur == o)
                ;
            else if(obj_record(o) < 0 && (cur == NULL ? !before : (rr == res && allocated == 0 && destroyed_bound.count(cur))))
            {
                if(cur) { destroyed_bound.erase(cur); unbind_obj(cur); }
                bind(rr, o); bound++;
            }
            else
                { snprintf(b, sizeof(b), "pickpocket: record %d pairs with nuvie's object bound to record %d", rr, obj_record(o)); stop(b); return; }
            matched++;
        }
    }
    if(!shadow)
        return;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST pickpocket: record %d class %d type %x word %x re-read %x from %d to %d: %d records (%d bound)\n", r, cls, t, cmd_qword, w2, V, C, matched, bound);
    verify();
}

void U6ObjListBridge::cmd_move_inv_begin(Obj *src, Actor *owner)
{
    cmd_on = false;
    if(!shadow)
        return;
    cmd_r = obj_record(src);
    if(cmd_r < 0)
        { stop("move: the object has no record"); return; }
    cmd_objw = m->objw[cmd_r];
    cmd_type = cmd_objw & 0x3FF;
    cmd_parent = m->parent(cmd_r);
    cmd_state = m->flags[cmd_r] & 0x18;
    cmd_owner = owner->get_actor_num();
    int cls = m->stack_class(cmd_type);
    if(cls == 2 && (m->qty[cmd_r] >> 8) != src->quality)
        { stop("move: quality differs between the model and nuvie"); return; }
    // a stack type with contents: the original's 0x1AC65 spills them, nuvie moves them along
    if(cls != 0 && cmd_type != 0x58 && (m->first_child(cmd_r) >= 0 || (src->container && src->container->count() > 0)))
        { stop("move: a stack object with contents"); return; }
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
}

void U6ObjListBridge::cmd_move_inv_end(U6ObjListMove kind, Obj *src, Obj *part, Actor *target_actor, Obj *target_obj, uint16 qty, bool moved)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[240];
    int r = cmd_r, t = cmd_type, cls = m->stack_class(t), res = r;
    if(m->parent(r) != cmd_parent)
        { stop("move: the source's parent changed in the model"); return; }
    // nuvie's deletions: only a merged stack E at the destination (with its record)
    // plan 109i-42 §205: gold's stack paths delete by the original's rules: checked against the model below
    // plan 109 §513 3b-2: to an actor every stack class walks the source parent's subtree as gold does (units_subtract_check)
    bool gold = (t == 0x58 && (kind == U6OL_MOVE_ACTOR_STACK || kind == U6OL_MOVE_CONT_STACK)) || kind == U6OL_MOVE_ACTOR_STACK;
    Obj *E = NULL; int e_rec = -1;
    for(size_t i = 0; i < cmd_destroyed.size() && !gold; i++)
    {
        if(cmd_destroyed[i].first == src || cmd_destroyed[i].first == part || E || cmd_destroyed[i].second < 0)
            { stop("move: nuvie destroyed an unexpected object"); return; }
        E = cmd_destroyed[i].first; e_rec = cmd_destroyed[i].second;
    }
    if(E && cls == 0)
        { stop("move: nuvie merged a non-stack object"); return; }
    bool whole = (part == src);
    // the destination record
    int dest_r;
    if(kind == U6OL_MOVE_ACTOR_STACK || kind == U6OL_MOVE_ACTOR_OBJ)
        dest_r = target_actor->get_actor_num();
    else
    {
        int tr = obj_record(target_obj);
        if(tr < 0) { stop("move: the target container has no record"); return; }
        bool out_of = (cmd_parent == tr);                                   // 0x31D2E-: target == parent(source)
        dest_r = out_of ? m->parent(tr) : tr;                               // 0x31E08 / 0x31ED5
    }
    if(kind == U6OL_MOVE_ACTOR_STACK || kind == U6OL_MOVE_CONT_STACK)
    {
        int qw;
        if(kind == U6OL_MOVE_CONT_STACK)
        {
            // [U6 orig] 0x31D88-0x31DFB / 0x31E5F-0x31ED2: delete the source if all its units go, else subtract
            // (class 2: the quantity byte), then qword with the source's quality byte
            bool all = gold ? m->qty[r] == qty : m->units(r) == qty;          // [U6 orig] 0x31DD8: gold compares the stored word
            bool nuvie_all = whole;
            if(gold)
            {
                nuvie_all = false;
                for(size_t i = 0; i < cmd_destroyed.size(); i++)
                    if(cmd_destroyed[i].first == src && cmd_destroyed[i].second == r) nuvie_all = true;
            }
            if(all != nuvie_all)
                { stop("move: the source stack is gone on one side only"); return; }
            if(all)
            {
                if(!gold) unbind_obj(src);
                size_t ev0 = m->events.size();
                if(!m->del(r) || !model_deleted_since(ev0, r))
                    { stop("move: the original would hang deleting the source stack"); return; }
                bind_events();
            }
            else if(cls == 2)
                m->qty[r] = (m->qty[r] & 0xFF00) | ((m->qty[r] - qty) & 0xFF);
            else
                m->qty[r] = (m->qty[r] - qty) & 0xFFFF;
            qw = cls == 2 ? ((m->qty[r] & 0xFF00) | (qty & 0xFF)) : qty;
        }
        else
            qw = cls == 2 ? ((m->qty[r] & 0xFF00) | (qty & 0xFF)) : qty;    // 0x31B47-0x31B6C
        int free_before = m->obj_free_n;
        res = m->add_stack(qw, t, dest_r);                                  // 0x31B77 / 0x31E10 / 0x31EDD
        int allocated = free_before - m->obj_free_n;
        if(res < 0 || model_broken())
            { stop("move: 0x1B701 failed in the model"); return; }
        // a merge target only when no record was allocated (a deleted source's record can be reused for the new one)
        for(size_t i = 0; gold && allocated == 0 && i < cmd_destroyed.size(); i++)
            if(cmd_destroyed[i].second == res) { E = cmd_destroyed[i].first; e_rec = res; }
        // (K1b: a rest over 0x90 - more than one new record, class 2 only; a merge E has none)
        if(E ? !(allocated == 0 && res == e_rec) : !(allocated == 1 || (allocated > 1 && cls == 2)))
            { snprintf(b, sizeof(b), "move: stack merge differs (model record %d, %d new; nuvie merged into record %d)", res, allocated, e_rec); stop(b); return; }
        if(gold && kind == U6OL_MOVE_ACTOR_STACK)
        {
            if(!units_subtract_check("move", qw, t, cmd_parent, e_rec))
                return;
        }
        else if(kind == U6OL_MOVE_ACTOR_STACK)
        {
            // [U6 orig] 0x31B8D: subtract from the whole subtree of the source's parent, first match first; nuvie
            // took the units from the selected stack, so the model must change exactly r
            std::vector<int> recs, old_w, old_q;
            std::vector<char> lv = m->live_set();           // (stale free payload, 0x1CFDD)
            for(int i = 0x100; i < U6ObjList::N; i++)
                if(lv[i] && m->objw[i] && (m->flags[i] & 0x18) && m->is_desc(cmd_parent, i))
                    { recs.push_back(i); old_w.push_back(m->objw[i]); old_q.push_back(m->qty[i]); }
            int old_units = m->units(r);
            if(whole)
                unbind_obj(src);
            size_t ev0 = m->events.size();
            m->subtract(qw, t, cmd_parent);
            bool r_gone = model_deleted_since(ev0, r);
            if(model_broken())
                { stop("model: broken order / undefined behaviour in 0x1B8B8"); return; }
            for(size_t k = 0; k < recs.size(); k++)
                if(recs[k] != r && (m->objw[recs[k]] != old_w[k] || m->qty[recs[k]] != old_q[k]))
                    { snprintf(b, sizeof(b), "move: the original takes the units from record %d, nuvie from record %d", recs[k], r); stop(b); return; }
            if(r_gone != whole)
                { stop("move: the source stack is gone on one side only"); return; }
            bind_events();
            if(!whole && old_units - m->units(r) != qty)
                { stop("move: the model took another number of units"); return; }
        }
        bind_events();
        if(E) { unbind_obj(E); destroyed_bound.erase(E); }
        bind(res, part);
        if(allocated > 1 && !stack2_rest("move", res, allocated, dest_r, part))
            return;
        if(!whole && !gold)
        {
            int nq = cls == 4 ? src->qty : (src->qty & 0xFF);
            if(m->units(r) != nq || (m->objw[r] & 0x3FF) != src->obj_n)
                { snprintf(b, sizeof(b), "move: remaining units differ (model %d, nuvie %d)", m->units(r), nq); stop(b); return; }
        }
    }
    else
    {
        if(E) { stop("move: nuvie merged a non-stack object"); return; }
        int state = kind == U6OL_MOVE_ACTOR_OBJ ? 0x10 : 8;                // 0x31B9D / 0x31E2B / 0x31EED
        int ret = m->into_container(state, dest_r, r);
        bind_events();
        if((ret >= 0) != moved)
            { snprintf(b, sizeof(b), "move: 0x1B59D %s in the model, nuvie %s", ret >= 0 ? "moved the record" : "refused", moved ? "moved the object" : "did not"); stop(b); return; }
        if(model_broken())
            { stop("model: broken order / undefined behaviour in a move"); return; }
    }
    // the result must be what nuvie holds
    Obj *o = part;
    int st = m->flags[res] & 0x18;
    // (a framed destination: the word (§205); class 2 by the masked type: the count byte - a framed record's 0x1B6BD units are 1, K1a)
    int units = cls == 4 ? m->qty[res] : cls == 2 ? (m->qty[res] & 0xFF) : m->units(res), nq = cls == 4 ? o->qty : cls == 2 ? (o->qty & 0xFF) : 1;
    bool where_ok;
    if(o->get_engine_loc() == OBJ_LOC_CONT)
        where_ok = st == 8 && o->get_container_obj() && m->parent(res) == obj_record(o->get_container_obj());
    else
    {
        // [U6 orig] 0x31E2B leaves a non-stack object taken out of a bag in state 8 under the actor (plan 28 20);
        // a refused move (0x1B5D4: into its own descendant) leaves the source's state as it was
        Actor *h = o->get_actor_holding_obj();
        int want = o->is_readied() ? 0x18 : !moved ? cmd_state : (kind == U6OL_MOVE_CONT_OBJ && dest_r < 0x100) ? 8 : 0x10;
        where_ok = h && m->parent(res) == h->get_actor_num() && st == want;
    }
    if((m->objw[res] & 0x3FF) != o->obj_n || (m->objw[res] >> 10) != o->frame_n || units != nq || !where_ok
       || (cls == 2 && (m->qty[res] >> 8) != o->quality))
        { snprintf(b, sizeof(b), "move: result differs (model record %d word %x qty %x flags %x parent %d; nuvie type %x frame %d qty %d quality %d)", res, m->objw[res], m->qty[res], m->flags[res], m->parent(res), o->obj_n, o->frame_n, nq, o->quality); stop(b); return; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST move inv: kind %d record %d -> %d type %x dest %d flags %x%s\n", (int)kind, r, res, t, dest_r, m->flags[res], moved ? "" : " (refused)");
    verify();
}

/* [U6 orig] Ready 0x1E69B (plan 28 24): once the slot is free, E6E4[s] = 0x1B59D(0x18, A, r) with A the first actor
 * above r (0x1E7D5-0x1E836) - r leaves a bag, or is linked again directly under the actor, in state 0x18. */
void U6ObjListBridge::cmd_ready_begin(Obj *src, Actor *holder)
{
    cmd_on = false;
    if(!shadow)
        return;
    cmd_r = obj_record(src);
    if(cmd_r < 0)
        { stop("ready: the object has no record"); return; }
    cmd_owner = holder->get_actor_num();
    cmd_type = m->objw[cmd_r] & 0x3FF;
    // the original's Ready list (0x1DF45) shows records in state 0x10 and 8 only (plan 28 25.5 row 3d)
    if((m->flags[cmd_r] & 0x18) == 0x18)
        { stop("ready: the model already has the record readied"); return; }
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
}

void U6ObjListBridge::cmd_ready_end(Obj *src, bool readied)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[200];
    int r = cmd_r;
    if(!cmd_destroyed.empty())
        { stop("ready: nuvie destroyed an object"); return; }
    if(readied)
    {
        int A = r;
        for(int k = 0; k < U6ObjList::N && A >= 0x100; k++)                // 0x1E7D9-0x1E7EA (bounded here)
            A = m->parent(A);
        if(A != cmd_owner)
            { stop("ready: the first actor above the record is not the holder"); return; }
        if(m->into_container(0x18, A, r) < 0)                               // 0x1E836
            { stop("ready: 0x1B59D refused in the model, nuvie readied the object"); return; }
        bind_events();
        if(model_broken())
            { stop("model: broken order / undefined behaviour in a ready"); return; }
        if((m->flags[r] & 0x18) != 0x18 || m->parent(r) != cmd_owner || !src->is_readied() || (m->objw[r] & 0x3FF) != src->obj_n)
            { snprintf(b, sizeof(b), "ready: result differs (model record %d flags %x parent %d; nuvie type %x readied %d)", r, m->flags[r], m->parent(r), src->obj_n, (int)src->is_readied()); stop(b); return; }
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST ready: record %d type %x holder %d flags %x%s\n", r, cmd_type, cmd_owner, m->flags[r], readied ? "" : " (no place)");
    verify();
}

/* [U6 orig] Unready 0x1E988 (plan 28 25): r comes from the doll, built from O's direct children in state 0x18
 * (0x1DA30), so the model must hold it so before; the original then only rewrites the state (0x1EA53-0x1EA5F). */
bool U6ObjListBridge::cmd_unready_check(Obj *src, Actor *holder)
{
    cmd_on = false;
    if(!shadow)
        return true;
    cmd_r = obj_record(src);
    if(cmd_r < 0)
        { stop("unready: the object has no record"); return false; }
    cmd_owner = holder->get_actor_num();
    if((m->flags[cmd_r] & 0x18) != 0x18 || m->parent(cmd_r) != cmd_owner)
        {
         char b[160];
         snprintf(b, sizeof(b), "unready: model record %d flags %x parent %d, nuvie object readied by actor %d", cmd_r, m->flags[cmd_r], m->parent(cmd_r), cmd_owner);
         stop(b);
         return false;
        }
    cmd_on = true;
    return true;
}

/* U6_STATUS_CMP: the status bits compared with the record's flags are 0xE6 - nuvie keeps the location (0x18) in
 * nuvie_status (a save writes it back, ObjManager.cpp save), and sets ok-to-take (0x01) on every inventory object
 * (U6Actor::init -> inventory_make_all_objs_ok_to_take, Actor::inventory_add_object), so that bit already differs
 * from the file after a load (plan 31 6.2). Only records this command creates are compared: nuvie's other stack
 * merges (Get, Move, Drop) do not carry the temporary bit, so an existing stack's bits may already differ. */
/* [U6 orig] Ready 0x1E69B for a torch (plan 31): A = the first actor above r (0x1E7D5-0x1E7EA); the low byte of r's
 * quantity (the count) - 1 (0x1E7FE `dec byte`), 0x1AC65(r) when it reaches 0, then E6E4[s] = 0x1A968(A, 1, 0x18, 0x5A):
 * a new frame-0 torch of quantity word 1 in state 0x18 | 0x20, linked right after A. A used-up r is at the head of the
 * free chain, so the new record takes its number. nuvie readies a copy split off the stack (or the object itself). */
void U6ObjListBridge::cmd_ready_torch_begin(Obj *src, Actor *holder)
{
    cmd_on = false;
    if(!shadow)
        return;
    cmd_r = obj_record(src);
    if(cmd_r < 0)
        { stop("ready torch: the object has no record"); return; }
    cmd_owner = holder->get_actor_num();
    if((m->flags[cmd_r] & 0x18) == 0x18)
        { stop("ready torch: the model already has the record readied"); return; }
    if((m->qty[cmd_r] & 0xFF) == 0)
        { stop("ready torch: a count of 0 (the original's dec byte wraps it to 0xFF)"); return; }
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
}

void U6ObjListBridge::cmd_ready_torch_end(Obj *src, Obj *t, bool readied)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[240];
    int r = cmd_r;
    if(!readied)
        { stop("ready torch: nuvie could not ready the torch after the slot test"); return; }
    if(!cmd_destroyed.empty())
        { stop("ready torch: nuvie destroyed an object"); return; }
    int A = r;
    for(int k = 0; k < U6ObjList::N && A >= 0x100; k++)                    // 0x1E7D9-0x1E7EA (bounded here)
        A = m->parent(A);
    if(A != cmd_owner)
        { stop("ready torch: the first actor above the record is not the holder"); return; }
    m->qty[r] = (m->qty[r] & 0xFF00) | ((m->qty[r] - 1) & 0xFF);            // 0x1E7FE
    bool gone = (m->qty[r] & 0xFF) == 0;
    if(gone != (t == src))
        { stop("ready torch: the stack is used up on one side only"); return; }
    if(gone)
    {
        unbind_obj(src);                                                    // the object lives on as the new record
        size_t ev0 = m->events.size();
        if(!m->del(r) || !model_deleted_since(ev0, r))                      // 0x1E80C
            { stop("ready torch: the original would hang deleting the used-up stack"); return; }
    }
    int n = m->create_1a968(A, 1, 0x18, 0x5A);                              // 0x1E81E
    bind_events();
    if(n < 0 || model_broken())
        { stop("ready torch: 0x1A968 failed in the model"); return; }
    bind(n, t);
    if(gone ? n != r : m->units(r) != (src->qty & 0xFF))
        { snprintf(b, sizeof(b), "ready torch: the stack differs (model record %d units %d, new record %d; nuvie qty %d)", r, gone ? 0 : m->units(r), n, gone ? 0 : (int)src->qty); stop(b); return; }
    if((m->flags[n] & 0x18) != 0x18 || m->parent(n) != cmd_owner || !t->is_readied() || t->obj_n != 0x5A || t->frame_n != 0
       || t->qty != 1 || t->quality != 0 || (t->status & 0xE6) != (m->flags[n] & 0xE6))   // see U6_STATUS_CMP
        { snprintf(b, sizeof(b), "ready torch: result differs (model record %d flags %x parent %d; nuvie readied %d frame %d qty %d quality %d status %x)", n, m->flags[n], m->parent(n), (int)t->is_readied(), t->frame_n, t->qty, t->quality, t->status); stop(b); return; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST ready torch: record %d %s -> new record %d holder %d flags %x\n", r, gone ? "used up" : "count - 1", n, cmd_owner, m->flags[n]);
    verify();
}

/* [U6 orig] Unready 0x1E988 for a torch (plan 31): r is O's readied direct child (as cmd_unready_check). A lit torch
 * is deleted by 0x1E8B6 (0x1AC65); an unlit one goes through 0x19FA2(0, 0x5A, O) - O's first direct child of type
 * 0x5A and quality 0 in chain order, r itself included - and, when that record has bit 0x10, 0x1AC65(r) +
 * 0x1B701(1, 0x5A, O) (0x1EA24-0x1EA4C). The transaction takes nuvie's remove, re-add and stack merge. */
bool U6ObjListBridge::dat0656() const { return shadow && m && m->dat0656 != 0; }

bool U6ObjListBridge::slot_fill_children(int root, std::vector<std::pair<int, int> > &out)
{
    out.clear();
    if(!shadow || !m || root < 0 || root >= U6ObjList::N)
        return false;
    for(int r = m->first_child(root); r >= 0; r = m->next_child(root, r))
        if((m->flags[r] & 0x18) == 0x18)
            out.push_back(std::make_pair(r, (int)m->objw[r]));
    return true;
}

/* plan 109 §513 3d-3: 0x1E988's torch decision on the model's chain (an irregular chain can hide a direct record that
 * nuvie's inventory list still has) - O's first direct quality-0 torch & 0x10, or flags[-1] = astat[255] & 0x10 */
int U6ObjListBridge::unready_torch_takes(Actor *dest)
{
    if(!shadow || !m || !dest)
        return -1;
    int f = m->find_stack(0, 0x5A, dest->get_actor_num());
    return (f >= 0 ? (m->flags[f] & 0x10) : (m->astat[255] & 0x10)) ? 1 : 0;
}

bool U6ObjListBridge::cmd_unready_torch_check(Obj *src, Actor *holder, Actor *dest)
{
    cmd_on = false;
    cmd_dest = dest ? dest->get_actor_num() : holder->get_actor_num();
    if(!shadow)
        return true;
    cmd_r = obj_record(src);
    if(cmd_r < 0)
        { stop("unready torch: the object has no record"); return false; }
    cmd_owner = holder->get_actor_num();
    if((m->flags[cmd_r] & 0x18) != 0x18 || m->parent(cmd_r) != cmd_owner)
        {
         char b[160];
         snprintf(b, sizeof(b), "unready torch: model record %d flags %x parent %d, nuvie object readied by actor %d", cmd_r, m->flags[cmd_r], m->parent(cmd_r), cmd_owner);
         stop(b);
         return false;
        }
    cmd_destroyed.clear();
    cmd_on = true;
    txn_begin(U6OL_COMMAND);
    return true;
}

/* src: the torch, not read when lit (nuvie has freed it) */
void U6ObjListBridge::cmd_unready_torch_end(Obj *src, bool lit)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    txn_end();
    if(!shadow)
        return;
    char b[240];
    int r = cmd_r, O = cmd_owner;
    if(lit)
    {
        if(cmd_destroyed.size() != 1 || cmd_destroyed[0].second != r)
            { stop("unready torch: nuvie did not destroy exactly the lit torch"); return; }
        size_t ev0 = m->events.size();
        if(!m->del(r) || !model_deleted_since(ev0, r))                      // 0x1E90A
            { stop("unready torch: the original would hang deleting the lit torch"); return; }
        bind_events();                                                      // drops the destroyed object's binding
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST unready torch: record %d burned out (deleted) holder %d\n", r, O);
        verify();
        return;
    }
    // [U6 orig] plan 109 §513 3d-3: O of 0x1EA2C / 0x1EA4C is roster[04B3] (cmd_dest), the deleted record stays the holder's
    int D = cmd_dest;
    int f = m->find_stack(0, 0x5A, D);                                      // 0x1EA2C
    // with no such torch 0x1EA33 reads flags[-1] = ds:A0AA, the last status byte 9FAB[255]
    bool takes = f >= 0 ? (m->flags[f] & 0x10) != 0 : (m->astat[255] & 0x10) != 0;
    if(!takes)
    {
        if(f >= 0 && D == O)
            { stop("unready torch: the first torch under the holder is in state 8 (the original only unreadies it, 0x1EA53)"); return; }
        m->flags[r] = (uint8_t)((m->flags[r] & 0xE7) | 0x10);               // 0x1EA53: unreadied where it is
        if(!cmd_destroyed.empty() || obj_record(src) != r || src->is_readied() || m->parent(r) != O)
            { snprintf(b, sizeof(b), "unready torch: in place differs (model record %d parent %d; nuvie readied %d)", r, m->parent(r), (int)src->is_readied()); stop(b); return; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST unready torch: record %d unreadied in place (holder %d, no torch under %d, A0AA %x)\n", r, O, D, m->astat[255]);
        verify();
        return;
    }
    Obj *E = NULL; int e_rec = -1;   // the stack nuvie merged into (list_add_obj keeps src, frees E)
    for(size_t i = 0; i < cmd_destroyed.size(); i++)
    {
        if(cmd_destroyed[i].first == src || cmd_destroyed[i].second < 0 || E)
            { stop("unready torch: nuvie destroyed an unexpected object"); return; }
        E = cmd_destroyed[i].first; e_rec = cmd_destroyed[i].second;
    }
    unbind_obj(src);                                                        // src lives on in nuvie
    size_t ev0 = m->events.size();
    if(!m->del(r) || !model_deleted_since(ev0, r))                          // 0x1EA3E
        { stop("unready torch: the original would hang deleting the torch"); return; }
    int free_before = m->obj_free_n;
    int res = m->add_stack(1, 0x5A, D);                                     // 0x1EA4C
    int allocated = free_before - m->obj_free_n;
    if(res < 0 || model_broken())
        { stop("unready torch: 0x1B701 failed in the model"); return; }
    // without a stack 0x1B701 takes the head of the free chain, which 0x1AC65 just made r
    if(E ? !(allocated == 0 && res == e_rec) : (allocated != 1 || res != r))
        { snprintf(b, sizeof(b), "unready torch: stack merge differs (model record %d, %d new; nuvie merged into record %d)", res, allocated, e_rec); stop(b); return; }
    bind_events();
    if(E)
        { unbind_obj(E); destroyed_bound.erase(E); }
    bind(res, src);
    if((m->flags[res] & 0x18) != 0x10 || m->parent(res) != D || src->is_readied() || m->units(res) != (src->qty & 0xFF)
       || (m->objw[res] & 0x3FF) != src->obj_n || (m->objw[res] >> 10) != src->frame_n || (m->qty[res] >> 8) != src->quality
       || (!E && (m->flags[res] & 0xE6) != (src->status & 0xE6)))   // see U6_STATUS_CMP
        { snprintf(b, sizeof(b), "unready torch: result differs (model record %d word %x qty %x flags %x parent %d; nuvie qty %d quality %d status %x)", res, m->objw[res], m->qty[res], m->flags[res], m->parent(res), src->qty, src->quality, src->status); stop(b); return; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST unready torch: record %d -> %d %s units %d holder %d to %d flags %x\n", r, res, E ? "merged" : "new", m->units(res), O, D, m->flags[res]);
    verify();
}

void U6ObjListBridge::cmd_unready_end(Obj *src)
{
    if(!cmd_on)
        return;
    cmd_on = false;
    if(!shadow)
        return;
    int r = cmd_r;
    if(obj_record(src) != r)
        { stop("unready: the object's record changed"); return; }
    if(src->is_readied())
        { stop("unready: nuvie still has the object readied"); return; }
    m->flags[r] = (m->flags[r] & 0xE7) | 0x10;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST unready: record %d type %x holder %d flags %x\n", r, m->objw[r] & 0x3FF, cmd_owner, m->flags[r]);
    verify();
}

// ---- plan 99: what one attack spends -------------------------------------------------------------------------

// Inactive native fallback. Active original 18C09 callers use terrain_tile(explicit Mem, ...).
int u6_terrain_tile(int z, int y, int x)
{
    Map *map = Game::get_game()->get_game_map();
    z &= 0xFFFF;
    if(!map)
        return 0;
    int w = z == 0 ? 1024 : 256;
    const unsigned char *d = map->u6_word_map((uint16)z);
    if(!d || w <= 0)
        return 0;
    return d[(y & (w - 1)) * w + (x & (w - 1))];
}

namespace {
struct SpendCallbacks : public U6Combat::Callbacks
{
    U6ObjList::Mem &mem;
    int rnd, sleep_target;
    bool vanished;
    SpendCallbacks(U6ObjList::Mem &s, int r) : mem(s), rnd(r), sleep_target(-1), vanished(false) {}
    int map_tile(int z, int y, int x) { return U6ObjListBridge::get()->terrain_tile(mem, z, y, x); }
    int random(int, int) { return rnd; }                 // the wand's draw, made by the Lua caller
    void sleep(int target, int) { sleep_target = target; }
    void message(int, int, int) { vanished = true; }    // "A %s has vanished!\n" (printed by the Lua caller)
    void render() {}
};
}

/* the records below the attacker must be nuvie's objects with the same type, frame and count: the decisions below
 * read them (a partial decrement elsewhere changes a count without any hook) */
bool U6ObjListBridge::attack_check_payload(int a)
{
    char b[200];
    for(int c = m->first_child(a); c >= 0 && (m->flags[c] & 0x18) != 0 && m->is_desc(a, c); c = m->nxt[c])
    {
        Obj *o = rec_obj[c];
        if(!o)
            { snprintf(b, sizeof(b), "attack: record %d (type %x) under actor %d has no object", c, m->objw[c] & 0x3FF, a); stop(b); return false; }
        int cls = U6ObjList::Mem::stack_class(m->objw[c]);
        int mu = cls == 4 ? m->qty[c] : cls == 2 ? (m->qty[c] & 0xFF) : 1;
        int nu = cls == 4 ? o->qty : cls == 2 ? (o->qty & 0xFF) : 1;
        if((m->objw[c] & 0x3FF) != o->obj_n || (m->objw[c] >> 10) != o->frame_n || mu != nu)
            { snprintf(b, sizeof(b), "attack: record %d word %x count %d, nuvie object type %x frame %d count %d", c, m->objw[c], mu, o->obj_n, o->frame_n, nu); stop(b); return false; }
    }
    return true;
}

/* the model's changes, in order, on nuvie's objects; then the bindings, the payloads and verify() */
void U6ObjListBridge::attack_apply(const std::vector<U6Combat::Act> &acts, const char *what, bool res_pass, bool empty_del,
                                 const std::set<int> *sleep_push, bool run_delete_usecode)
{
    ObjManager *om = Game::get_game()->get_obj_manager();
    const unsigned sleep_generation = model_generation;
    std::vector<Obj *> objs;
    for(size_t i = 0; i < acts.size(); i++)
        objs.push_back(acts[i].kind != U6Combat::ACT_CREATE ? record_obj(acts[i].r) : NULL);   // before any rebinding
    std::vector<std::pair<int, Obj *> > created;
    std::vector<Obj *> deleted;
    std::vector<std::pair<Actor *,Obj *> > readied_spills;
    std::vector<int> freed_actors;                       // plan 100: actor records the model deleted (freed last)
    std::set<int> sleep_freed;
    char b[220];
    b[0] = 0;
    cmd_on = true;
    cmd_destroyed.clear();
    txn_begin(U6OL_COMMAND);
    for(size_t i = 0; i < acts.size() && !b[0]; i++)
    {
        if(sleep_push && (!shadow || sleep_generation != model_generation)) break;
        const U6Combat::Act &a = acts[i];
        Obj *o = objs[i];
        if(a.r < 0x100 && a.kind != U6Combat::ACT_CREATE)
        {
            if(sleep_push)
            {
                Actor *actor = Game::get_game()->get_actor_manager()->get_actor((uint8)a.r);
                if(a.kind == U6Death::ACT_WORD)
                {
                    static_cast<U6Actor *>(actor)->u6_set_type_keep_frame(a.w & 0x3FF);
                    static_cast<U6Actor *>(actor)->u6_take_frame(a.w >> 10);
                }
                else if(a.kind == U6Combat::ACT_DEL)
                {
                    if(sleep_push->count(a.r) && sleep_freed.insert(a.r).second)
                    {
                        // plan 112d: only things without a record left (sleep_prepare let them pass: Armageddon, far actors)
                        U6LList *il = actor->get_inventory_list();
                        bool filed = il && il->start();
                        for(U6Link *k = il ? il->start() : NULL; k && filed; k = k->next)
                            if(obj_record((Obj *)k->data) >= 0) filed = false;
                        if(!Game::get_game()->get_actor_manager()->u6_release_look_actor(actor, filed))
                            snprintf(b,sizeof(b),"%s: actor %d release ownership changed",what,a.r);
                    }
                    else
                    {
                        // The dragon's second 1AC65 writes zero again but does not push another free-chain node.
                        static_cast<U6Actor *>(actor)->u6_set_type_keep_frame(0);
                        static_cast<U6Actor *>(actor)->u6_take_frame(0);
                    }
                }
                else snprintf(b,sizeof(b),"%s: unsupported actor act %d",what,a.kind);
                continue;
            }
            // [U6 orig] plan 100: actor records - the death word and the move to level 0xF stay in the model (the
            // engine keeps the dead actor hidden at 0,0,0); a deleted actor's slot is freed after its things moved
            if(a.kind == U6Combat::ACT_DEL)
            {
                // plan 109 §438: the member whose own record was the resurrection's corpse lives on (its base word follows):
                // its record is off the map chain, the actor is kept
                if(res && res->offchain == a.r)
                    continue;
                if(std::find(freed_actors.begin(), freed_actors.end(), a.r) == freed_actors.end())
                    freed_actors.push_back(a.r);             // (the dragon's record is deleted twice: freed once)
            }
            else if(a.kind != U6Death::ACT_WORD && a.kind != U6Combat::ACT_RELOC)
                snprintf(b, sizeof(b), "%s: act %d on actor record %d", what, a.kind, a.r);
            continue;
        }
        if(a.kind != U6Combat::ACT_CREATE && !o)
            for(size_t k = 0; k < created.size(); k++)      // made earlier in this list (0x1AFFA re-puts 0x2B5A4's blood)
                if(created[k].first == a.r) o = created[k].second;
        if(a.kind != U6Combat::ACT_CREATE && !o)
        {
            snprintf(b, sizeof(b), "%s: model record %d has no object", what, a.r);
            break;
        }
        switch(a.kind)
        {
        case U6Combat::ACT_QTY:
            if(U6ObjList::Mem::stack_class(o->obj_n | (o->frame_n << 10)) == 4) o->qty = a.w & 0xFFFF;
            else o->qty = (o->qty & 0xFF00) | (a.w & 0xFF);             // [U6 orig] the count byte only
            break;
        case U6Combat::ACT_DEL:
            if(empty_del && o->container && o->container->start())
                { snprintf(b,sizeof(b),"%s: contents remain before deletion",what); break; }
            deleted.push_back(o);
            if(defer_del.count(o))
                break;                                                   // a body object: U6Actor::clear deletes it (plan 105)
            // [U6 orig] 1AC65 removes readied records without invoking native READY/UNREADY effects.
            om->unlink_from_engine(o,run_delete_usecode);
            delete_obj(o);                                               // (a Lua-held object is freed by the script engine)
            break;
        case U6Combat::ACT_RELOC:
            if(sleep_push)
            {
                // 1AC65 spills records; it does not run Unready Use or merge/replace the object.
                Actor *holder = o->get_actor_holding_obj();
                Obj *parent = o->get_container_obj();
                om->unlink_from_engine(o,false);
                if(!shadow || sleep_generation != model_generation) break;
                bool retained = false;
                U6LList *list = parent ? parent->container : holder ? holder->get_inventory_list() : NULL;
                for(U6Link *k = list ? list->start() : NULL; k; k = k->next)
                    if(k->data == o) retained = true;
                if(retained) { snprintf(b,sizeof(b),"%s: spill record %d stayed with its owner",what,a.r); break; }
                o->x=a.x; o->y=a.y; o->z=a.z;
                om->add_obj(o,OBJ_ADD_TOP);
                if(!shadow || sleep_generation != model_generation) break;
                if(!o->is_on_map()) snprintf(b,sizeof(b),"%s: spill record %d did not reach map",what,a.r);
                else if(o->obj_n == OBJ_U6_EGG) Game::get_game()->get_egg_manager()->ensure_egg(o);
            }
            else om->moveto_map(o, MapCoord(a.x, a.y, a.z));             // the same object: identity and temporary bit kept
            break;
        case U6Combat::ACT_TAKE:
            o->status |= OBJ_STATUS_OK_TO_TAKE;
            break;
        case U6Combat::ACT_CREATE:
        {
            // [U6 orig] 0x1A867: the word, the quantity word (count byte / quality byte: a corpse's actor number) and
            // the flags' take / temporary bits of the record the model made
            Obj *n = new_obj(a.w & 0x3FF, (a.w >> 10) & 0x3F, a.x, a.y, a.z);
            n->qty = m->qty[a.r] & 0xFF; n->quality = (m->qty[a.r] >> 8) & 0xFF;
            // [U6 orig] 0x1B687's class 4 (gold 0x58, frame 0): the whole quantity word is the count (u6_qword's inverse) -
            // plan 109 #12b: a member 0x274B5(1) turned gold dies: its body is (id << 8) coins
            if(a.w == 0x58) { n->qty = m->qty[a.r]; n->quality = 0; }
            if(m->flags[a.r] & 0x20) n->status |= OBJ_STATUS_TEMPORARY;
            if(m->flags[a.r] & 0x01) n->status |= OBJ_STATUS_OK_TO_TAKE;
            om->add_obj(n, true);
            created.push_back(std::make_pair(a.r, n));
            break;
        }
        case U6Switch::ACT_OBJW:
            o->obj_n = a.w & 0x3FF;                                      // [U6 orig] an object's word (plan 105)
            o->frame_n = (a.w >> 10) & 0x3F;
            break;
        case U6Resurrect::ACT_GIVE:
        {
            // [U6 orig] 0x1B59D(state, actor, r) (0x1B112, plan 103c): into the actor's inventory without stacking (a merge
            // would delete a bound object), the take / temporary bits as the record keeps them, readied for state 0x18
            // (0x4C) without usecode; nuvie lights only a readied torch, so an unreadied lit one gives its light back
            Actor *ac = Game::get_game()->get_actor_manager()->get_actor((uint8)a.y);
            if(!ac) { snprintf(b, sizeof(b), "%s: actor %d does not exist", what, a.y); break; }
            ac->inventory_add_object(o, NULL, false);
            o->status &= ~(OBJ_STATUS_TEMPORARY | OBJ_STATUS_OK_TO_TAKE);
            if(m->flags[a.r] & 0x20) o->status |= OBJ_STATUS_TEMPORARY;
            if(m->flags[a.r] & 0x01) o->status |= OBJ_STATUS_OK_TO_TAKE;
            bool readied = a.w == 0x18 && ac->add_readied_object(o);
            // [U6 orig] plan 109i-42 §200: 0x1B112 gives every 0x4C child 0x18 whatever the neck holds (0x1B19D-0x1B1B5);
            // a corpse with two leaves one without a slot - readied without one (§153), the slots follow 0x1DA30 (the
            // last in the chain takes slot 1, the grid 0x1DF45 does not list the other)
            if(a.w == 0x18 && !readied && ac->keep_slotless_readied())
            {
                o->readied();
                readied = true;
                ac->rebuild_readied_slots();
            }
            if(o->is_lit() && !readied)
                ac->subtract_light(TORCH_LIGHT_LEVEL);
            break;
        }
        case U6ObjectDamage::ACT_PARENT:
        {
            int state = a.w & 0x18;
            if(state == 8)
            {
                Obj *parent = record_obj(a.y);
                if(!parent) { snprintf(b,sizeof(b),"%s: spill parent %d has no object",what,a.y); break; }
                om->moveto_container(o,parent,false);
            }
            else if((state == 0x10 || state == 0x18) && a.y >= 0 && a.y < 0x100)
            {
                Actor *holder=Game::get_game()->get_actor_manager()->get_actor((uint8)a.y);
                holder->inventory_add_object(o,NULL,false);
                if(state==0x18) readied_spills.push_back(std::make_pair(holder,o));
            }
            else { snprintf(b,sizeof(b),"%s: unsupported spill state %x",what,state); break; }
            // inventory_add_object clears temporary and sets take even with stacking disabled.
            o->set_ok_to_take((a.w & 1) != 0);
            o->set_temporary((a.w & 0x20) != 0);
            break;
        }
        case U6Death::ACT_INTO:
        {
            // [U6 orig] 0x1B59D(8, corpse, child) + flag 1 (0x1AFFA): the child moves with its own contents
            Obj *par = NULL;
            for(size_t k = 0; k < created.size(); k++)
                if(created[k].first == a.y) par = created[k].second;
            if(!par) par = record_obj(a.y);
            if(!par) { snprintf(b, sizeof(b), "%s: container record %d has no object", what, a.y); break; }
            om->moveto_container(o, par, false);
            o->status |= OBJ_STATUS_OK_TO_TAKE;
            break;
        }
        }
    }
    // A reset owns its new transactions. A refusal in this generation closes only our command prefix.
    if(sleep_push && sleep_generation != model_generation) return;
    if(sleep_push && !shadow) { txn_end(); cmd_on = false; return; }
    // [U6 orig] 1B59D front-inserts each child; ready the resulting order after ACT_DEL frees the source slot.
    if(!b[0])
        for(size_t i=readied_spills.size();i>0;--i)
            if(!readied_spills[i-1].first->add_readied_object(readied_spills[i-1].second))
                { snprintf(b,sizeof(b),"%s: readied spill slot changed",what); break; }
    if(!b[0] && body_drop)
        static_cast<U6Actor *>(body_drop)->u6_drop_bodies();
    if(!b[0])
        for(size_t i = 0; i < freed_actors.size(); i++)
        {
            Actor *fa = Game::get_game()->get_actor_manager()->get_actor((uint8)freed_actors[i]);
            if(fa && !(m->ghost_ok && Game::get_game()->get_actor_manager()->u6_ghost_cleared(fa)))
                Game::get_game()->get_actor_manager()->clear_actor(fa);   // 0x1AC65's free chain push (ActorManager::clean_temp_actor)
        }
    txn_end();
    cmd_on = false;
    if(b[0])
        { stop(b); return; }
    std::vector<Obj *> got;
    for(size_t i = 0; i < cmd_destroyed.size(); i++)
        got.push_back(cmd_destroyed[i].first);
    std::sort(got.begin(), got.end()); std::sort(deleted.begin(), deleted.end());
    if(got != deleted)
        { snprintf(b, sizeof(b), "%s: nuvie destroyed %d objects, the model deleted %d", what, (int)got.size(), (int)deleted.size()); stop(b); return; }
    bind_events();                                                       // deleted records first (one may be reused below)
    for(size_t i = 0; i < created.size(); i++)
        bind(created[i].first, created[i].second);
    for(size_t i = 0; i < acts.size(); i++)
    {
        const U6Combat::Act &a = acts[i];
        if(a.kind == U6Combat::ACT_DEL || a.r < 0x100 || m->objw[a.r] == 0)
            continue;
        Obj *o = record_obj(a.r);
        if(!o)
            { snprintf(b, sizeof(b), "%s: record %d lost its object", what, a.r); stop(b); return; }
        int cls = U6ObjList::Mem::stack_class(m->objw[a.r]);
        int mu = cls == 4 ? m->qty[a.r] : cls == 2 ? (m->qty[a.r] & 0xFF) : 1;
        int nu = cls == 4 ? o->qty : cls == 2 ? (o->qty & 0xFF) : 1;
        bool bits = (a.kind != U6Combat::ACT_TAKE || ((m->flags[a.r] & 1) != 0) == ((o->status & OBJ_STATUS_OK_TO_TAKE) != 0))
                    && (a.kind != U6Combat::ACT_CREATE || ((m->flags[a.r] & 0x20) != 0) == ((o->status & OBJ_STATUS_TEMPORARY) != 0))
                    && (a.kind != U6ObjectDamage::ACT_PARENT || ((m->flags[a.r] ^ o->status) & 0x21) == 0);
        if((m->objw[a.r] & 0x3FF) != o->obj_n || (m->objw[a.r] >> 10) != o->frame_n || mu != nu || !bits)
            { snprintf(b, sizeof(b), "%s: result differs (model record %d word %x count %d flags %x; nuvie type %x frame %d count %d status %x)", what, a.r, m->objw[a.r], mu, m->flags[a.r], o->obj_n, o->frame_n, nu, o->status); stop(b); return; }
    }
    if(getenv("U6_OBJLIST_TRACE"))
        for(size_t i = 0; i < acts.size(); i++)
            fprintf(stderr, "U6OBJLIST %s: act %d record %d\n", what, acts[i].kind, acts[i].r);
    if(res_pass)
        res_apply_actors();
    verify();
}

/* [U6 orig] 0x2BD86-0x2C0D1 (plan 99) */
bool U6ObjListBridge::attack_spend(Actor *attacker, Obj *weapon, int ox, int oy, int ec9e, int rnd, int *sleep_target, bool *vanished, int lx, int ly)
{
    *sleep_target = -1;
    *vanished = false;
    if(!shadow)
        return false;
    if(cmd_on)
        { stop("attack: inside another command"); return false; }
    int a = attacker->get_actor_num(), wr = obj_record(weapon);
    if(wr < 0)
        { stop("attack: the weapon has no record"); return false; }
    if(!attack_check_payload(a))
        return false;
    U6Combat::State s;
    SpendCallbacks cb(*m, rnd);
    s.m = m; s.z = m->level; s.cb = &cb;
    // [U6 orig] plan 109i-42 §144: the jump table's sink test, relocation and oil field use ds:EBFE / EC00 (path 0's last square
    // passed, from the model flight); without it nuvie's end square stands in for both
    U6Combat::ranged_effect(s, wr, a, oy, ox, lx >= 0 ? lx : ox, ly >= 0 ? ly : oy, ec9e);
    if(s.complex)
        { stop("attack: a record the original deletes holds others (the spill is not translated)"); return false; }
    if(model_broken())
        { stop("attack: undefined behaviour in the model"); return false; }
    *sleep_target = cb.sleep_target;
    *vanished = cb.vanished;
    attack_apply(s.acts, "attack");
    return true;
}

/* [U6 orig] 0x2D753 (the glass sword): 0x1AC65(weapon) */
bool U6ObjListBridge::attack_destroy(Actor *attacker, Obj *weapon)
{
    if(!shadow)
        return false;
    if(cmd_on)
        { stop("attack: inside another command"); return false; }
    int wr = obj_record(weapon);
    if(wr < 0)
        { stop("attack: the weapon has no record"); return false; }
    U6Combat::State s;
    s.m = m;
    U6Combat::del_listed(s, wr);
    if(s.complex)
        { stop("attack: a record the original deletes holds others (the spill is not translated)"); return false; }
    if(model_broken())
        { stop("attack: undefined behaviour in the model"); return false; }
    (void)attacker;
    attack_apply(s.acts, "attack destroy");
    return true;
}

int U6ObjListBridge::attack_has_ammo(Actor *attacker, uint16 type)
{
    if(!shadow)
        return -1;
    return U6Combat::has_ammo(*m, type, attacker->get_actor_num()) ? 1 : 0;
}

// ---- plan 100: an actor's death --------------------------------------------------------------------------------

namespace {
struct NativeRandom
{
    int random(int a, int b)                             // 0x3B8F9: unsigned min(a, b)..max(a, b)
    {
        int lo = a < b ? a : b, hi = a < b ? b : a;
        return lo + NUVIE_RAND() % (hi - lo + 1);
    }
};
struct FaceCallbacks : public U6Facing::Callbacks
{
    U6ObjList::Mem &mem;
    NativeRandom rng;
    explicit FaceCallbacks(U6ObjList::Mem &s) : mem(s) {}
    int map_tile(int x, int y, int z) { return U6ObjListBridge::get()->terrain_tile(mem, z, y, x); }
    int random(int a, int b) { return rng.random(a, b); }
};

// No callback is installed in Mem: a hit may replace its contents while face is suspended.
struct PlayerFaceAbort {};
struct PlayerFaceCallbacks : public FaceCallbacks
{
    std::function<int(U6ObjList::Mem &, int, int, int, int)> move;
    explicit PlayerFaceCallbacks(U6ObjList::Mem &s) : FaceCallbacks(s) {}
    int relocate(U6ObjList::Mem &s, int r, int z, int y, int x) { return move(s, r, z, y, x); }
};
}

namespace {
struct DeathCallbacks : public U6Death::Callbacks
{
    void dismount(int) {}                    // (the types that reach these are not translated: the caller filters)
    void spawn(int, int, int, int) {}
    void screen(int) {}
    void render() {}
    int random(int, int) { return NUVIE_RAND() % 3; }   // the blood frame 0x3B8F9(2, 0), drawn only for a new record
    void sound(int) {}
    U6Facing::Facing *face;                  // plan 108b: 0x19613 on the model (the horse's rear)
    DeathCallbacks() : face(NULL) {}
    int other_part(int a) { return face ? face->other_part(a) : a; }
};
}

/* [U6 orig] plan 109 §395 (stage 1): 0x2C2E5's death branch for a member whose record is a contained object (F4c-1 A)
 * - status |= 0x10, flags[r] &= 0xFD (the block object's byte), 0x2B5A4's dead look by the record's type (a blood
 * create on the record's raw square), 0x1AFFA (a corpse create with the record's flags | 1 - the contained bit among
 * them - and the record's 0x1B26F to level 0xF out of its parent's run). Run on a COPY of the model only: nuvie and
 * the live model are not changed; the result names the typed stop (the frontier of what is translated). */
const char *U6ObjListBridge::f4c_a_death_class(Actor *actor, bool *defined)
{
    *defined = false;
    // (plan 109 §459: or a member's record inside record 0 - the party aboard - as 0x2C2E5 runs on any record)
    if(f4c_a_flags(actor) < 0 && !aboard_member(actor ? actor->get_actor_num() : -1))
        return "the record is not a valid contained record";
    const int a = actor->get_actor_num();
    sync_payload();
    uint8 hp[0x100], wt[0x100], mf[0x100], bo[0x200];
    memset(hp, 0, sizeof(hp)); memset(wt, 0, sizeof(wt)); memset(mf, 0, sizeof(mf)); memset(bo, 0, sizeof(bo));
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    t->move_flags = mf; t->tile_damage = 0; t->tile_damage_ctx = 0; t->reloc_log = 0; t->win_fill = 0; t->win_fill_ctx = 0;
    t->astat[a] |= 0x10;                                 // 0x2C411
    t->flags[a] &= 0xFD;                                 // 0x2C490
    struct TrialCallbacks : public U6Death::Callbacks
    {
        int calls;
        void dismount(int) { calls++; } void spawn(int, int, int, int) { calls++; } void screen(int) { calls++; } void render() {} void sound(int) {}
        int random(int, int) { return 0; }               // (the blood's frame: no part of the classification; nuvie's RNG untouched)
        int other_part(int r) { calls++; return r; }
    } cb;
    cb.calls = 0;
    U6Death::State s;
    s.m = t; s.z = t->level; s.hp = hp; s.wt = wt; s.move_flags = mf; s.base_obj = bo; s.dcb = &cb;
    t->f4c_taken = -1;                                   // (plan 109 §407: per run)
    const int c0 = t->free_collide, fa = t->f4a_front, fb = t->f4a_back, ft = t->f4c_taken, fd = t->f4d_taken;
    const int w0 = t->objw[a], fl0 = t->flags[a], par0 = t->parent(a);
    const size_t al0 = t->alloc_log.size();
    U6Death::death_look(s, a, false);
    const int w1 = t->objw[a];
    const size_t n_look = s.acts.size();
    int c = s.aborted ? -1 : U6Death::corpse(s, a);
    // plan 109 §396: every create's record - a free one, or a cut object record whose old object nuvie holds (F4d)
    bool creates_ok = true;
    for(size_t q = al0; q + 2 < t->alloc_log.size(); q += 3)
    {
        const int r = t->alloc_log[q + 1], kind = t->alloc_log[q + 2];
        Obj *old = r >= 0x100 && r < U6ObjList::N ? rec_obj[r] : NULL;
        // (plan 109 §408: or a cut map record's object still on nuvie's map - f4d_old_gone takes those too since §407)
        const bool old_ok = !old || f4d_old_held(old) || (old->get_engine_loc() == OBJ_LOC_MAP && !old->is_actor_obj());
        if(!(kind == 0 && !old) && !(kind == 5 && r >= 0x100 && old_ok)) creates_ok = false;
    }
    const char *cls;
    if(s.aborted) cls = "the dead look was refused";
    else if(cb.calls) cls = "the dead look dismounts, spawns or fades (the record's type)";
    else if(t->hang || t->merge_hang || t->inv_hang) cls = "the original hangs";
    else if(t->uninit || t->ub_events) cls = "undefined memory is read";
    else if(t->free_collide != c0 || t->f4a_front != fa || t->f4a_back != fb || t->f4c_taken != ft || !creates_ok)
        cls = "a create took L, a live record or a cut record without a held object";
    else if(t->pred_fail) cls = "the record is not in its parent's run (0x1B26F finds no predecessor)";
    else if(c < 0 && (s.complex || !s.bodies.empty() || s.self_freed >= 0)) cls = "no corpse record, a spill / body deletion";
    else if(c < 0 && m->first_child(a) >= 0) cls = "no corpse record, the record had children (0x1AC65 spills them into its container)";
    else if(c < 0 && w1 == 0 && t->alloc_log.size() == al0 && t->actor_free == a && t->actor_free_n == m->actor_free_n + 1)
        cls = "defined: no corpse - the dead look freed the record (0x1AC65: word 0, out of its run, the actor free chain's head), 0x1AFFA makes nothing";
    else if(c < 0) cls = "no corpse record";
    else if(s.complex || !s.bodies.empty() || s.self_freed >= 0) cls = "a spill / body deletion";
    else if(t->first_child(a) >= 0) cls = "the record has children";
    else if(m->first_child(a) >= 0 && !(aboard_member(a) && f4c_aboard_kids_ok(*t, a, c, actor)))
        cls = "the record has children";
    else cls = "defined: the dead look's word and blood, a corpse with the contained bit in a map run, the record to level 0xF";
    if(getenv("U6_OBJLIST_TRACE") && aboard_member(a))
    {
        std::string kl; int n = 0;
        for(int k = m->first_child(a); k >= 0 && n < 40; k = m->next_child(a, k), n++)
        {
            Obj *o = rec_obj[k]; char e[96];
            snprintf(e, sizeof(e), " %d(obj %s held %d loc %d; trial parent %d flags %02x)", k, o ? "yes" : "no", o && o->get_actor_holding_obj() ? o->get_actor_holding_obj()->get_actor_num() : -1,
                     o ? (int)o->get_engine_loc() : -1, t->parent(k) & 0xFFFF, t->flags[k]);
            kl += e;
        }
        fprintf(stderr, "U6OBJLIST aboard death trial: corpse %d, trial first child of %d = %d; children:%s\n", c, a, t->first_child(a), kl.c_str());
    }
    (void)fd;
    if(getenv("U6_OBJLIST_TRACE"))
    {
        fprintf(stderr, "U6OBJLIST F4c-1 A death trial: record %d word %04x -> %04x flags %02x parent %d; look acts %d, corpse %d",
                a, w0, w1, fl0, par0, (int)n_look, c);
        if(c >= 0)
            fprintf(stderr, " (flags %02x word %04x qty %04x at %d,%d,%d parent word %d)", t->flags[c], t->objw[c], t->qty[c], t->X(c), t->Y(c), t->Z(c), t->parent(c) & 0xFFFF);
        fprintf(stderr, "; record after flags %02x at %d,%d,%d; collide %d front %d back %d taken %d/%d pred_fail %d uninit %d ub %d hang %d - %s\n",
                t->flags[a], t->X(a), t->Y(a), t->Z(a), t->free_collide - c0, t->f4a_front, t->f4a_back, t->f4c_taken, t->f4d_taken,
                t->pred_fail, t->uninit, t->ub_events, t->hang, cls);
        // plan 109 §396 (stage 2-1): each create's record with the allocator's kind (0 free, 1 L, 2 / 3 a live actor /
        // object record, 4 the chain's end, 5 a cut record) and nuvie's object on that record before the create
        // (held = parked since the cut); the list state deltas; what can reach the corpse record afterwards
        fprintf(stderr, "U6OBJLIST F4c-1 A death trial creates:");
        for(size_t q = al0; q + 2 < t->alloc_log.size() + 0 && q + 2 <= t->alloc_log.size() - 1 + 0; q += 3)
        {
            const int r = t->alloc_log[q + 1], kind = t->alloc_log[q + 2];
            Obj *old = r >= 0x100 && r < U6ObjList::N ? rec_obj[r] : NULL;
            fprintf(stderr, " record %d kind %d old %s (now flags %02x word %04x at %d,%d,%d)", r, kind,
                    !old ? "none" : f4a_parked.count(old) ? "held" : "NOT held", t->flags[r], t->objw[r], t->X(r), t->Y(r), t->Z(r));
            if(old && !f4a_parked.count(old))            // (plan 109 §414, measurement: what that object is; the live record before)
                fprintf(stderr, " [old type %x loc %d at %d,%d,%d actor-part %d; live flags %02x word %04x parent %d cut %d]", old->obj_n, (int)old->get_engine_loc(), old->x, old->y, old->z,
                        (int)old->is_actor_obj(), m->flags[r], m->objw[r], m->parent(r), (int)(!m->dropped.empty() && m->dropped[r]));
        }
        fprintf(stderr, "; front %+d back %+d dropped actors %+d objs %+d; ds:04C0 %02x 06E6 %d\n", t->f4a_front - fa, t->f4a_back - fb,
                t->f4a_dropped_actors - m->f4a_dropped_actors, t->f4a_dropped_objs - m->f4a_dropped_objs, t->dat04c0 & 0xFF, (int)t->dat06e6);
        if(c >= 0)
        {
            int P = -1;
            for(int i = 0; i < U6ObjList::N; i++) if(t->nxt[i] == c) { P = i; break; }
            const int par = t->parent(c) & 0xFFFF;
            bool child_walk = false; int nwalk = 0;
            if(par < U6ObjList::N)
                for(int k = t->first_child(par); k >= 0 && nwalk < U6ObjList::N; k = t->next_child(par, k), nwalk++)
                    if(k == c) { child_walk = true; break; }
            const int pf = t->pred_fail; const int pr = par < U6ObjList::N ? t->pred(c) : -2;
            const int tl = P >= 0 ? t->tail(P) : -1;
            fprintf(stderr, "U6OBJLIST F4c-1 A death trial corpse %d: list predecessor %d (flags %02x word %04x at %d,%d,%d; its tail %d%s), next %d (flags %02x); "
                    "parent word %d (flags %02x word %04x): 0x19D00's walk %s, 0x1AB25 from the parent %s\n",
                    c, P, P >= 0 ? t->flags[P] : 0, P >= 0 ? t->objw[P] : 0, P >= 0 ? t->X(P) : -1, P >= 0 ? t->Y(P) : -1, P >= 0 ? t->Z(P) : -1,
                    tl, tl == c ? " = the corpse: it moves with that record" : "", t->nxt[c], t->nxt[c] >= 0 ? t->flags[t->nxt[c]] : 0,
                    par, par < U6ObjList::N ? t->flags[par] : 0, par < U6ObjList::N ? t->objw[par] : 0,
                    child_walk ? "reaches it" : "does not reach it", t->pred_fail != pf ? "fails" : pr >= 0 ? "finds it" : "?");
        }
    }
    delete t;
    *defined = !strncmp(cls, "defined:", 8);
    return cls;
}

void U6ObjListBridge::f4c_a_death_trial(Actor *actor)
{
    bool defined = false;
    const char *cls = f4c_a_death_class(actor, &defined);
    if(!shadow)
        return;
    char b[200];
    snprintf(b, sizeof(b), "a lethal hit (0x2C2E5's death branch; on a copy: %s)", cls);
    f4c_a_stop(b);
}

/* [U6 orig] plan 109 §398 (stage 2-3): 0x2C2E5's death branch for an F4c-1 A member on the live model, for the shape the
 * trial calls defined (no children, every create on a free record or on a cut object record whose old object is
 * held): the dead look's word on the record, the blood on the record's raw square, the corpse - a record with the
 * contained bit (flags[r] | 1) linked in a map run: the square query 0x19C1A skips such a record (first_at: flags &
 * 0x18), so nuvie keeps its object unbound in the holder, off the map ("representation C", f4c_corpse) - and the
 * record itself out of its parent's run to level 0xF (0x1B26F): the ordinary dead member's record. The block object
 * that was the record's (f4c_contained) is gone with it. */
bool U6ObjListBridge::f4c_a_dies(Actor *actor)
{
    if(f4c_a_flags(actor) < 0 && !aboard_member(actor ? actor->get_actor_num() : -1))
        return false;
    if(cmd_on || !txns.empty() || !m->events.empty())
        { stop("free L: a contained member record's death inside another list operation"); return false; }
    const int a = actor->get_actor_num();
    // [U6 orig] 0x1B281 (in 0x1B26F) reads the roster when the status view shows an inventory; the original has
    // compressed the roster before 0x1AFFA, nuvie does after. Plan 109 §444: its only write is ds:033A = 1 (0x1B29D: the
    // status view's redraw - nuvie draws its own view), the list is not touched: no stop
    sync_payload();
    uint8 hp[0x100], wt[0x100], mf[0x100], bo[0x200];
    memset(hp, 0, sizeof(hp)); memset(wt, 0, sizeof(wt)); memset(mf, 0, sizeof(mf)); memset(bo, 0, sizeof(bo));
    struct LiveCallbacks : public U6Death::Callbacks
    {
        int frame;
        void dismount(int) {} void spawn(int, int, int, int) {} void screen(int) {} void render() {} void sound(int) {}
        int random(int, int) { return frame; }           // the blood frame 0x3B8F9(2, 0)
        int other_part(int r) { return r; }
    } cb;
    cb.frame = NUVIE_RAND() % 3;
    U6Death::State s;
    uint8_t *mf0 = m->move_flags;
    m->move_flags = mf;
    m->astat[a] |= 0x10;                                 // 0x2C411
    m->flags[a] &= 0xFD;                                 // 0x2C490
    s.m = m; s.z = m->level; s.hp = hp; s.wt = wt; s.move_flags = mf; s.base_obj = bo; s.dcb = &cb;
    const size_t al0 = m->alloc_log.size();
    std::vector<std::pair<int, Obj *> > olds;            // each create's record with nuvie's object on it before
    std::vector<int> kids;                               // plan 109 §459: an aboard member's things (into the corpse)
    if(aboard_member(a))
        for(int k = m->first_child(a), n = 0; k >= 0 && n < U6ObjList::N; k = m->next_child(a, k), n++) kids.push_back(k);
    U6Death::death_look(s, a, false);
    const int c = s.aborted ? -1 : U6Death::corpse(s, a);
    m->move_flags = mf0;
    if(!s.aborted && c < 0 && m->objw[a] == 0 && m->alloc_log.size() == al0 && !model_broken() && !s.complex && s.bodies.empty()
       && s.self_freed < 0 && m->actor_free == a)
    {
        // [U6 orig] plan 109 §447: the dead look (0x2B5A4) of a type with flag 0x1000 / 0x800 (a slime: no ds:1A29 pair)
        // deletes the record (0x1AC65): word 0, out of its run in the egg (0x1B26F finds its predecessor), the actor free
        // chain's head (ds:BDD6); then 0x2B771's 0x1A081 sets the slimes' frames; 0x1AFFA returns -1 at once (word 0): no
        // corpse. nuvie's object of the record (the block's, in the egg) is gone; the member's actor goes to nuvie's
        // free chain after the roster removal (f4c_a_release); the frames 0x1A081 wrote go to nuvie
        Obj *cobj = f4c_contained.count(a) ? f4c_contained[a] : NULL;   // (none aboard, plan 109 §459)
        f4c_contained.erase(a); f4c_a_state.erase(a);
        if(cobj)
        {
            ObjManager *om = Game::get_game()->get_obj_manager();
            txn_begin(U6OL_CLEANUP);
            om->unlink_from_engine(cobj, false);
            delete_obj(cobj);
            txn_end();
        }
        f4c_a_freed = a;
        slime_frames();
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST F4c-1 A death: record %d word %04x - freed by the dead look (actor free head %d next %d count %d), no corpse\n",
                    a, m->objw[a], m->actor_free, m->nxt[a], m->actor_free_n);
        bind_events();
        return shadow;
    }
    if(s.aborted || c < 0 || model_broken() || s.complex || !s.bodies.empty() || s.self_freed >= 0)
        { stop("free L: a contained member record's death differs from its trial"); return false; }
    Obj *cobj = f4c_contained.count(a) ? f4c_contained[a] : NULL;   // (none aboard, plan 109 §459)
    f4c_contained.erase(a); f4c_a_state.erase(a);        // (before any verify: the record is no contained record now)
    ObjManager *om = Game::get_game()->get_obj_manager();
    char tb[200]; tb[0] = 0;
    std::string made;
    // the creates' records: the allocator's log while the free chain runs through L (F4); else (plan 109 §459: an aboard
    // member's death in plain play) the death's ACT_CREATE acts (the blood 0x2B5A4, the corpse 0x1AFFA)
    std::vector<int> made_recs;
    for(size_t q = al0; q + 2 < m->alloc_log.size(); q += 3) made_recs.push_back(m->alloc_log[q + 1]);
    if(made_recs.empty())
        for(size_t q = 0; q < s.acts.size(); q++) if(s.acts[q].kind == U6Combat::ACT_CREATE) made_recs.push_back(s.acts[q].r);
    for(size_t q = 0; q < made_recs.size(); q++)
    {
        const int r = made_recs[q];
        if(r < 0x100 || r >= U6ObjList::N) { snprintf(tb, sizeof(tb), "free L: the death's create took record %d", r); break; }
        Obj *n = NULL;
        if(r != c)
        {
            // a map object (the blood): the record's word, quantity and flags, on its square
            if(m->flags[r] & 0x18) { snprintf(tb, sizeof(tb), "free L: the death's create %d is no map record", r); break; }
            n = new_obj(m->objw[r] & 0x3FF, (m->objw[r] >> 10) & 0x3F, m->X(r), m->Y(r), m->Z(r));
            n->qty = m->qty[r] & 0xFF; n->quality = (m->qty[r] >> 8) & 0xFF;
            if(m->flags[r] & 0x20) n->status |= OBJ_STATUS_TEMPORARY;
            if(m->flags[r] & 0x01) n->status |= OBJ_STATUS_OK_TO_TAKE;
        }
        if(!f4d_old_gone(r, n))                          // (binds r to n, or leaves the corpse's record unbound)
            { if(n) delete_obj(n); return false; }
        if(n)
        {
            cmd_on = true; cmd_destroyed.clear();
            txn_begin(U6OL_COMMAND);
            om->add_obj(n, true);
            txn_end();
            cmd_on = false;
            bind(r, n);
        }
        else
        {
            // representation C: the corpse - unbound, in the holder (as f4c_consumed)
            Obj *body = new_obj(m->objw[r] & 0x3FF, (m->objw[r] >> 10) & 0x3F, 0, 0, 0);
            body->qty = m->qty[r] & 0xFF; body->quality = (m->qty[r] >> 8) & 0xFF;
            if(m->flags[r] & 0x20) body->status |= OBJ_STATUS_TEMPORARY;
            if(m->flags[r] & 0x01) body->status |= OBJ_STATUS_OK_TO_TAKE;
            if(!f4a_holder) { f4a_holder = new Obj(); f4a_holder->make_container(); }
            f4a_holder->container->add(body);
            body->set_in_container(f4a_holder);
            f4c_corpse[r] = body;
            f4c_corpse_sig[r] = f4c_corpse_signature(r);
        }
        char e[48]; snprintf(e, sizeof(e), " %d(%04x %02x)", r, m->objw[r], m->flags[r]); made += e;
    }
    if(tb[0]) { stop(tb); return false; }
    if(!f4c_corpse.count(c))
        { stop("free L: a contained member record's death made no corpse record of its own"); return false; }
    if(!kids.empty())
    {
        // [U6 orig] plan 109 §459: 0x1AFFA moved the member's things into the corpse (state 8, flags |= 1): nuvie's objects
        // leave the actor's inventory (unreadied without usecode, as 0x1AC65 / 0x20DD) into the held body
        Obj *body = f4c_corpse[c];
        if(!body) { stop("free L: an aboard member's corpse has no held body for its things"); return false; }
        if(!body->container) body->make_container();
        txn_begin(U6OL_CLEANUP);
        for(size_t q = 0; q < kids.size(); q++)
        {
            Obj *o = rec_obj[kids[q]];
            if(!o || (m->parent(kids[q]) & 0xFFFF) != c) { txn_end(); stop("free L: an aboard member's thing did not go into its corpse"); return false; }
            actor->inventory_remove_obj(o, false);       // (unreadied without usecode; a lit torch's light off - codex review)
            body->container->addAtPos(body->container->count(), o);
            o->set_in_container(body);
            o->status |= OBJ_STATUS_OK_TO_TAKE;
        }
        txn_end();
        f4c_corpse_sig[c] = f4c_corpse_signature(c);
    }
    // the block object that was the record's: out of its container, gone (the record is the dead member's again)
    if(cobj)
    {
        txn_begin(U6OL_CLEANUP);
        om->unlink_from_engine(cobj, false);
        delete_obj(cobj);
        txn_end();
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST F4c-1 A death: record %d word %04x flags %02x at %d,%d,%d; made%s; corpse %d held off the map (representation C)\n",
                a, m->objw[a], m->flags[a], m->X(a), m->Y(a), m->Z(a), made.c_str(), c);
    bind_events();
    return shadow;
}

// [U6 orig] plan 109 §447: the member whose record the dead look freed - out of the roster now: its actor to nuvie's
// free chain's head as 0x1AC65 pushed the record (type 0, the rest of the record kept; u6_release_look_actor)
bool U6ObjListBridge::f4c_a_release(Actor *a)
{
    if(!shadow || !a || f4c_a_freed != a->get_actor_num()) return shadow;
    f4c_a_freed = -1;
    if(m->actor_free != a->get_actor_num() || m->objw[a->get_actor_num()] != 0)
        { stop("free L: a freed member record is no longer the actor free chain's head"); return false; }
    txn_begin(U6OL_CLEANUP);
    const bool ok = Game::get_game()->get_actor_manager()->u6_release_look_actor(a);
    txn_end();
    if(!ok)
        { stop("free L: the freed member's nuvie actor still holds things (its inventory / body: not translated)"); return false; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST F4c-1 A death: actor %d released to nuvie's free chain\n", a->get_actor_num());
    return shadow;
}

// plan 109 §398: what must stay as it is for a corpse record of representation C (else a typed stop in verify)
// plan 109 §438: a C corpse record unchanged between two states - word, flags, quantity, position, next, and the record
// that points at it (its list place)
bool U6ObjListBridge::f4c_corpse_same(const U6ObjList::Mem &a, const U6ObjList::Mem &b, int r)
{
    int pa = -1, pb = -1;
    for(int i = 0; i < U6ObjList::N; i++) { if(pa < 0 && a.nxt[i] == r) pa = i; if(pb < 0 && b.nxt[i] == r) pb = i; }
    return pa == pb && a.objw[r] == b.objw[r] && a.flags[r] == b.flags[r] && a.qty[r] == b.qty[r] && a.nxt[r] == b.nxt[r]
           && a.pos[3 * r] == b.pos[3 * r] && a.pos[3 * r + 1] == b.pos[3 * r + 1] && a.pos[3 * r + 2] == b.pos[3 * r + 2];
}

long U6ObjListBridge::f4c_corpse_signature(int r) const
{
    int P = -1;
    for(int i = 0; i < U6ObjList::N; i++) if(m->nxt[i] == r) { P = i; break; }
    return ((long)(m->objw[r] & 0xFFFF)) | ((long)(m->flags[r] & 0xFF) << 16) | ((long)(m->parent(r) & 0xFFFF) << 24) | ((long)(P & 0xFFFF) << 40);
}

/* [U6 orig] 0x2B5A4 + 0x1AFFA (plan 100): the death look and the corpse, decided on the model and made on nuvie's
 * objects. The caller (u6 actor death) has set the dead flag and filters the types that are not translated. */
bool U6ObjListBridge::actor_dies(Actor *actor, bool dismounted)
try
{
    if(!shadow)
        return false;
    if(cmd_on)
        { stop("death: inside another command"); return false; }
    int a = actor->get_actor_num();
    char b[200];
    // [U6 orig] plan 109 §448: a slime split off a contained member record (f4c_slime) keeps the contained bit 0x08 with
    // its real square in the position bytes - 0x2C2E5 / 0x2B5A4 / 0x1AC65 run on it as on any slime
    const bool split = f4c_slime.count(a) != 0;
    bool split_found = true;
    if(a <= 0 || a >= 0x100 || m->objw[a] == 0 || ((m->flags[a] & 0x18) != 0 && !split) || m->X(a) != actor->get_x()
       || m->Y(a) != actor->get_y() || m->Z(a) != actor->get_z())
        { snprintf(b, sizeof(b), "death: actor %d is not where the model has its record", a); stop(b); return false; }
    if(!attack_check_payload(a))
        return false;
    const int sx = m->X(a), sy = m->Y(a), sz = m->Z(a);
    if(split)
    {
        // [U6 orig] 0x1AC65 on a record with flags & 0x18: its children go into the container its position word names
        // (0x20DD) - not translated; its predecessor 0x1AB25 is searched from that word (parent(r)) along the next links
        if(m->first_child(a) >= 0)
            { stop("free L: a split slime dies holding things (0x1AC65 spills them into the container its position word names: not translated)"); return false; }
        int i = m->parent(a), n = 0;
        while(i >= 0 && i < U6ObjList::N && m->nxt[i] != a && n < U6ObjList::N) { i = m->nxt[i]; n++; }
        split_found = i >= 0 && i < U6ObjList::N && m->nxt[i] == a;
        // (not found: the walk ended at -1; a word >= N or a cycle reads beyond the tables - not translated)
        if(!split_found && !(i < 0 && n < U6ObjList::N && m->parent(a) < U6ObjList::N))
            { stop("free L: a split slime's death walks beyond the tables (0x1AB25 from its position word: not translated)"); return false; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST death: split slime %d at %d,%d,%d (drawn %d status %02x) - 0x1AB25 from %d %s after %d links\n", a, sx, sy, sz,
                    (int)actor->is_visible(), actor->u6_status_byte(), m->parent(a),
                    split_found ? "finds its predecessor" : "finds none (the record stays linked, word 0, not pushed)", n);
    }
    m->objw[a] = u6_objw_actor(actor);
    m->astat[a] |= 0x10;                                 // 0x2C411
    m->flags[a] &= 0xFD;                                 // 0x2C490
    int t0 = m->objw[a] & 0x3FF, pf0 = m->pred_fail;
    // [U6 orig] the slimes 0x1A081 reads (plan 106): words and the dead bit from nuvie, which owns them
    ActorManager *am = Game::get_game()->get_actor_manager();
    int slime_w0[0x20];
    for(int i = 0xE0; i < 0x100; i++)
    {
        Actor *sa = am->get_actor((uint8)i);
        bool ms = m->objw[i] != 0 && (m->objw[i] & 0x3FF) == 0x177, ns = sa && sa->get_obj_n() == 0x177;
        slime_w0[i - 0xE0] = -1;
        if(!ms && !ns)
            continue;
        if(ms != ns || (!u6ol_dead_proxy(*m,i,sa) && (m->X(i) != sa->get_x() || m->Y(i) != sa->get_y() || m->Z(i) != sa->get_z())))
            { snprintf(b, sizeof(b), "death: slime %d differs between the model and nuvie", i); stop(b); return false; }
        if(i != a)
        {
            if(!u6ol_dead_proxy(*m,i,sa)) m->objw[i] = u6_objw_actor(sa);
            m->astat[i] = sa->is_alive() ? (m->astat[i] & 0xEF) : (m->astat[i] | 0x10);
        }
        slime_w0[i - 0xE0] = m->objw[i];
    }
    U6Death::State s;
    DeathCallbacks cb;
    uint8 hp[0x100], wt[0x100], mf[0x100], bo[0x200];   // tables 0x2B5A4 / 0x1AFFA do not read for these types
    memset(hp, 0, sizeof(hp)); memset(wt, 0, sizeof(wt)); memset(mf, 0, sizeof(mf)); memset(bo, 0, sizeof(bo));
    s.m = m; s.z = m->level; s.hp = hp; s.wt = wt; s.move_flags = mf; s.base_obj = bo; s.dcb = &cb;
    // [U6 orig] plan 108b: 0x19613 for the horse's rear - the model's lists, tile flags and level only
    FaceCallbacks fcb(*m);
    uint8 fst[0x100], fmf[0x100];
    uint16_t f17a3 = 0;
    uint8_t f033c = 0;
    memset(fst, 0, sizeof(fst)); memset(fmf, 0, sizeof(fmf));
    U6Facing::State fs;
    fs.ol = m; fs.tf1 = &tf[0]; fs.tf2 = &tf[0x800]; fs.base = &basetile[0]; fs.move_flags = fmf; fs.status = fst;
    fs.f17a3 = &f17a3; fs.f033c = &f033c; fs.cz = m->level; fs.cb = &fcb; fs.uninit = 0;
    U6Facing::Facing face(fs);
    cb.face = &face;
    U6Death::death_look(s, a, dismounted);
    // [U6 orig] plan 109i-42 §75: the selected member's death inside a gathering runs 0x13B62 with its 0x1838C at
    // 0x2C4DD, before 0x1AFFA - the death look (the actor's word, the blood with its frame) goes onto nuvie's objects
    // first, so the update finds every list event bound; any other prefix (a deletion, a spill, a body) is not translated
    if(gd_pre && gd_pre(gd_ctx, a))
    {
        bool plain = !s.complex && s.bodies.empty() && s.self_freed < 0 && !s.aborted;
        for(size_t i = 0; i < s.acts.size() && plain; i++)
        {
            const U6Combat::Act &k = s.acts[i];
            plain = (k.kind == U6Death::ACT_WORD && k.r == a) || k.kind == U6Combat::ACT_CREATE || k.kind == U6Switch::ACT_OBJW;
        }
        if(!plain || model_broken())
            { stop("death: the selected member's death look in a gathering is not a word and blood (not translated)"); return false; }
        attack_apply(s.acts, "death look");
        if(!shadow)
            return false;
        s.acts.clear();
    }
    // [U6 orig] plan 109i-42 §68: inside a gathering / formation run the dead party member leaves the run's roster here,
    // between 0x2B5A4 and 0x1AFFA (0x2C4A2..0x2C525)
    if(gd_fn)
        gd_fn(gd_ctx, a);
    if(!shadow)
        return false;
    U6Death::corpse(s, a);
    // [U6 orig] the dragon (flags 0x1108) is deleted twice (0x2B6F2 and 0x2B77D): the second 0x1AC65 finds no
    // predecessor for the freed record - the original's own behaviour, accepted once here (plan 105)
    if(t0 == 0x19B && m->pred_fail == pf0 + 1)
        m->pred_fail = pf0;
    // [U6 orig] plan 109i-40e-2c: the rearless horse's record is already free - 0x1AFFA still makes a corpse with its
    // word 0x0486 when a record is free, and its 0x1B26F of the freed actor finds no predecessor (0x1B392..0x1B399)
    if(s.self_freed == a && m->pred_fail == pf0 + 1)
        m->pred_fail = pf0;
    // [U6 orig] plan 109 §448: a split slime whose 0x1AB25 (from its position word) finds no predecessor - 0x1AC65 writes
    // word 0 and leaves the record linked in its run, off the free chain (defined; checked before the death above)
    if(split && !split_found && m->pred_fail == pf0 + 1 && m->objw[a] == 0)
        m->pred_fail = pf0;
    if(s.complex)
        { stop("death: the list changes are not all translated (a spill)"); return false; }
    // [U6 orig] body records deleted with the actor (0x1A62D / 0x1A17E mode 1): exactly the actor's own body objects,
    // which nuvie's U6Actor::clear deletes when the actor is freed (plan 105)
    std::set<Obj *> model_bodies, engine_bodies;
    for(size_t i = 0; i < s.bodies.size(); i++)
    {
        Obj *o = rec_obj[s.bodies[i].first];
        if(!o) { snprintf(b, sizeof(b), "death: body record %d of actor %d has no object", s.bodies[i].first, a); stop(b); return false; }
        model_bodies.insert(o);
    }
    std::list<Obj *> *sur = actor->get_surrounding_obj_list();
    for(std::list<Obj *>::iterator it = sur ? sur->begin() : std::list<Obj *>::iterator(); sur && it != sur->end(); it++)
        engine_bodies.insert(*it);
    if(!model_bodies.empty() || (m->objw[a] == 0 && !engine_bodies.empty()))
        if(model_bodies != engine_bodies)
        {
            snprintf(b, sizeof(b), "death: the model deleted %d body records of actor %d, nuvie holds %d body objects", (int)model_bodies.size(), a, (int)engine_bodies.size());
            stop(b); return false;
        }
    if(model_broken())
        { stop("death: undefined behaviour in the model"); return false; }
    // (plan 112e: a record Armageddon freed whose word came back - 0x1AFFA makes the corpse, its last 0x1B26F fails: it stays)
    if(m->objw[a] != 0 && m->Z(a) != 0xF && s.self_freed != a && !arma_ghost(a))
        { stop("death: no free record for the corpse (the original leaves the actor where it is)"); return false; }
    defer_del = model_bodies;                            // deleted by U6Actor::clear when the actor is freed
    // [U6 orig] plan 108b: a horse stays as its corpse - its rear goes inside the apply (not by U6Actor::clear)
    body_drop = (m->objw[a] != 0 && !model_bodies.empty()) ? actor : NULL;
    attack_apply(s.acts, "death");
    defer_del.clear();
    body_drop = NULL;
    // [U6 orig] 0x1A081 (in 0x1AC65 and again in 0x2B5A4): the other slimes' frames as the model left them
    for(int i = 0xE0; i < 0x100 && shadow; i++)
    {
        if(i == a || slime_w0[i - 0xE0] < 0 || m->objw[i] == slime_w0[i - 0xE0])
            continue;
        Actor *sa = am->get_actor((uint8)i);
        if((m->objw[i] & 0x3FF) != 0x177)
            { snprintf(b, sizeof(b), "death: slime %d lost its type in the model", i); stop(b); return true; }
        sa->set_frame_n(m->objw[i] >> 10);
        if(u6_objw_actor(sa) != m->objw[i])
            { snprintf(b, sizeof(b), "death: slime %d frame not taken by nuvie", i); stop(b); return true; }
    }
    if(split && shadow && !split_found)
    {
        f4c_slime.erase(a);
        am->u6_unfree((uint8)a);                         // nuvie's clean_temp_actor pushed it; 0x1AC65 did not
        if(m->actor_free == a || m->objw[a] != 0 || am->get_actor((uint8)a)->get_obj_n() != 0)
            { stop("free L: a split slime's unpushed record differs between the model and nuvie"); return true; }
        f4c_unlinked0.insert(a);
        return true;
    }
    if(split && shadow)
    {
        f4c_slime.erase(a);
        // [U6 orig] 0x1AB95 changes nothing for a removed record with flags & 0x18: a square cache entry on the split
        // slime keeps it (a freed record, its next the free chain's) - square queries there are not translated
        const int msk = sz == 0 ? 0x3FF : 0xFF;
        const int ux = (sx - m->bbc8) & msk, uy = (sy - m->bbca) & msk;
        if(ux < 0x28 && uy < 0x28 && m->cache[uy * 0x28 + ux] == a)
            { stop("free L: the square cache keeps a freed split slime (0x1AB95 skips a contained-bit record: not translated)"); return true; }
    }
    return true;
}
catch(const CallCancelled &cancel)
{
    return false;
}

namespace {
bool sleep_free_chain(const U6ObjList::Mem &m, std::set<int> &out)
{
    for(int a=m.actor_free; a>=0; a=m.nxt[a])
        if(a>=0x100 || !out.insert(a).second) return false;
    // (plan 109 §513 C2a-3b: once the slot cache wrote E6E4[-1] = E6E2 the count is no longer the chain's length)
    return m.e6e2_written || out.size()==(size_t)m.actor_free_n;
}
}

// plan 112d: o waits in a block file the model has not read (or has written out) - no record now
bool U6ObjListBridge::block_filed(Obj *o)
{
    if(!shadow || !o || obj_record(o)>=0) return false;
    for(std::map<int, std::vector<Obj *> >::iterator b=blk_objs.begin();b!=blk_objs.end();++b)
        if(std::find(b->second.begin(),b->second.end(),o)!=b->second.end()) return true;
    return false;
}

// [U6 orig] Each 2B5A4 prefix is checked before actual mutations. Do not infer complete spill/word metadata merely
// from a successful model run: compare it to the actual object/ownership graph and the before/after record tables.
bool U6ObjListBridge::sleep_prepare(const U6ObjList::Mem &trial, const U6Death::State &s, int actor,
                                  std::set<int> &push, std::set<Obj *> &detach, bool dead_ok)
{
    std::set<int> before_free, after_free, deleted, created, relocated, assigned;
    if(!sleep_free_chain(*m,before_free) || !sleep_free_chain(trial,after_free))
        { stop("sleep: invalid actor free chain"); return false; }
    for(std::set<int>::iterator i=after_free.begin(); i!=after_free.end(); ++i)
        if(!before_free.count(*i)) push.insert(*i);
    if(s.complex) { stop("sleep: unlisted child/body spill"); return false; }
    for(size_t i=0;i<s.acts.size();++i)
    {
        const U6Combat::Act &a=s.acts[i];
        if(a.r<0 || a.r>=U6ObjList::N) { stop("sleep: invalid act record"); return false; }
        if(a.kind==U6Combat::ACT_DEL) deleted.insert(a.r);
        else if(a.kind==U6Combat::ACT_CREATE) created.insert(a.r);
        else if(a.kind==U6Combat::ACT_RELOC) relocated.insert(a.r);
        else if(a.kind==U6Death::ACT_WORD || a.kind==U6Switch::ACT_OBJW) assigned.insert(a.r);
        else { stop("sleep: unsupported prefix act"); return false; }
    }
    for(size_t e=0;e<trial.events.size();++e)
        if(trial.events[e].kind!='D' || trial.events[e].recs.empty() || !deleted.count(trial.events[e].recs[0]))
            { stop("sleep: unlisted structural event"); return false; }
    for(int r=0;r<U6ObjList::N;++r)
    {
        bool moved=memcmp(m->pos+3*r,trial.pos+3*r,3)!=0;
        bool changed=m->objw[r]!=trial.objw[r];
        if(moved && !created.count(r) && !deleted.count(r) && !relocated.count(r))
            { stop("sleep: relocation missing from prefix"); return false; }
        if(changed && trial.objw[r] && !created.count(r) && !assigned.count(r))
            { stop("sleep: word write missing from prefix"); return false; }
        if(!deleted.count(r) && !relocated.count(r) && !assigned.count(r)) continue;
        if(r<0x100)
        {
            Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)r);
            if(!a || relocated.count(r)) { stop("sleep: unsupported actor relocation"); return false; }
            // (plan 112d: a dead actor's record waits on level 0xF, nuvie keeps the actor at 0,0,0)
            if(deleted.count(r) && !(dead_ok && r==actor && m->Z(r)==0xF && !a->is_alive()) && (m->X(r)!=a->get_x() || m->Y(r)!=a->get_y() || m->Z(r)!=a->get_z()))
                { stop("sleep: deleted actor differs from numeric model slot"); return false; }
            if(deleted.count(r))
            {
                std::set<Obj *> model_children, actual_children, in_file;
                for(int c=m->nxt[r];c>=0 && (m->flags[c]&0x18) && m->is_desc(r,c);c=m->nxt[c])
                    if(m->parent(c)==r)
                    {
                        if(!rec_obj[c] || !relocated.count(c)) { stop("sleep: unlisted actor child"); return false; }
                        model_children.insert(rec_obj[c]);
                    }
                U6LList *inv=a->get_inventory_list();
                for(U6Link *k=inv?inv->start():NULL;k;k=k->next)
                {
                    Obj *held=(Obj *)k->data;
                    // plan 112d: Armageddon deletes far actors too - what such an actor holds waits in its block's file
                    // (no record now, nuvie has every block's objects): 0x1AC65 does not see it, it stays held
                    if(dead_ok && block_filed(held)) in_file.insert(held); else actual_children.insert(held);
                }
                if(model_children!=actual_children)
                {
                    std::string e = "sleep: actor inventory ownership differs"; char q[60];
                    snprintf(q, sizeof(q), " (actor %d: model %d, nuvie %d;", r, (int)model_children.size(), (int)actual_children.size()); e += q;
                    for(std::set<Obj *>::iterator k=actual_children.begin();k!=actual_children.end() && e.size()<200;++k)
                        if(!model_children.count(*k)) { snprintf(q, sizeof(q), " type %x record %d", (*k)->obj_n, obj_record(*k)); e += q; }
                    stop(e + ")"); return false;
                }
                for(int k=0;k<ACTOR_MAX_READIED_OBJECTS;++k)
                    if(a->inventory_get_readied_object(k) && !actual_children.count(a->inventory_get_readied_object(k))
                       && !in_file.count(a->inventory_get_readied_object(k)))
                        { stop("sleep: readied object outside inventory"); return false; }
            }
            continue;
        }
        Obj *o=rec_obj[r];
        if(!o || destroyed_bound.count(o) || obj_record(o)!=r || u6_objw(o)!=m->objw[r])
            { stop("sleep: selected object payload/binding differs"); return false; }
        if(deleted.count(r) && o->container && o->container->start())
            { stop("sleep: deleting a body with children is not translated"); return false; }
        int state=m->flags[r]&0x18;
        if(!state)
        {
            if(!o->is_on_map() || m->X(r)!=o->x || m->Y(r)!=o->y || m->Z(r)!=o->z)
                { stop("sleep: selected map object differs"); return false; }
        }
        else
        {
            int p=m->parent(r);
            if(p<0 || p>=U6ObjList::N) { stop("sleep: invalid child parent"); return false; }
            if(p<0x100)
            {
                Actor *holder=o->get_actor_holding_obj();
                if(!holder || holder->get_actor_num()!=p || o->is_in_container())
                    { stop("sleep: direct actor child ownership differs"); return false; }
            }
            else if(o->get_container_obj()!=rec_obj[p])
                { stop("sleep: container child ownership differs"); return false; }
        }
        // The original relocation preserves the payload bits and the entire subtree. Reject hidden/unbound children.
        if(!object_damage_children(*m,r))
            { stop("sleep: actual/model child subtree differs"); return false; }
        std::vector<int> subtree(1,r);
        while(!subtree.empty())
        {
            int c=subtree.back(); subtree.pop_back();
            Obj *child=rec_obj[c];
            if(!child || destroyed_bound.count(child) || obj_record(child)!=c || u6_objw(child)!=m->objw[c]
               || (!(dead_ok && c==r && deleted.count(r) && u6ol_body_type(m->objw[r]))   // plan 112e E6: a body made in play has nuvie's own quality (the owner)
                   && (u6_qword(child)!=m->qty[c] || ((child->status^m->flags[c])&0x21))))
                {
                    char e[200];
                    snprintf(e, sizeof(e), "sleep: child subtree payload differs (record %d of %d: word %x / %x, quantity %x / %x, flags %x / status %x)", c, r,
                             m->objw[c], child ? u6_objw(child) : -1, m->qty[c], child ? u6_qword(child) : -1, m->flags[c], child ? child->status : 0);
                    stop(e); return false;
                }
            if(c!=r && child->get_container_obj()!=rec_obj[m->parent(c)])
                { stop("sleep: child subtree parent pointer differs"); return false; }
            for(U6Link *k=child->container?child->container->start():NULL;k;k=k->next)
                subtree.push_back(obj_record((Obj *)k->data));
        }
    }
    ActorManager *am=Game::get_game()->get_actor_manager();
    for(int n=0;n<0x100;++n)
    {
        Actor *a=am->get_actor((uint8)n);
        std::list<Obj *> *parts=a?a->get_surrounding_obj_list():NULL;
        std::set<Obj *> seen;
        for(std::list<Obj *>::iterator k=parts?parts->begin():std::list<Obj *>::iterator();parts && k!=parts->end();++k)
        {
            Obj *o=*k; int r=obj_record(o);
            if(!o || !seen.insert(o).second) { stop("sleep: duplicate/null body ownership"); return false; }
            if(r>=0 && deleted.count(r))
            {
                // [U6 orig] plan 112e E6: 0x1A62D takes the first record of the type and direction on the square - with two such
                // actors on one square it is the other's; Armageddon (dead_ok) detaches it from its actual owner
                if((n!=actor && !dead_ok) || detach.count(o)) { stop("sleep: another actor owns a selected body"); return false; }
                if(n!=actor && getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST armageddon: the deletion of actor %d takes actor %d's body record %d\n", actor, n, r);
                detach.insert(o);
            }
            // plan 112d: a far actor's body in a block file not read - 0x1A62D finds no record on the map: the file keeps
            // it as an ordinary map object
            else if(deleted.count(n) && dead_ok && n==actor && block_filed(o)) detach.insert(o);
            else if(deleted.count(n) && dead_ok && n==actor) detach.insert(o);   // (E6: its own one stays, a map record)
            else if(deleted.count(n)) { stop("sleep: actor release would abandon a body"); return false; }
        }
    }
    if(push.size()!=(size_t)(trial.actor_free_n-m->actor_free_n))
        { stop("sleep: unexpected actor free-chain transition"); return false; }
    return true;
}

bool U6ObjListBridge::actor_sleep_look(Actor *actor, bool dismounted, int captured_dead)
{
    if(!shadow || !actor) return false;
    unsigned gen=model_generation;
    door_flush(); // txn_begin must not introduce a door mutation after the phase's validation.
    if(!shadow || gen!=model_generation) return false;
    if(cmd_on || !txns.empty() || !m->events.empty()) { stop("sleep: inside another list operation"); return false; }
    int a=actor->get_actor_num(), reply=0;
    U6Death::Look cursor(a,dismounted,captured_dead);
    ActorManager *am=Game::get_game()->get_actor_manager();
    for(;;)
    {
        if(!shadow || gen!=model_generation) return false;
        sync_payload();
        uint8 hp[0x100],wt[0x100],mf[0x100],bo[0x200],old_bo[0x200];
        for(int i=0;i<0x100;++i)
        {
            Actor *ac=am->get_actor((uint8)i);
            hp[i]=ac->get_hp(); wt[i]=ac->get_worktype(); mf[i]=ac->get_movement_flags();
            uint16 saved=ac->get_u6_saved_word(); bo[2*i]=saved&0xFF; bo[2*i+1]=saved>>8;
            m->astat[i]=ac->u6_status_byte();
        }
        memcpy(old_bo,bo,sizeof(bo));
        uint16 cx,cy; Game::get_game()->get_map_window()->u6_effect_centre(cx,cy);
        m->level=Game::get_game()->get_player()->get_actor()->get_z(); m->ctr_x=cx; m->ctr_y=cy;
        U6ObjList::Mem trial(*m);
        trial.move_flags=mf; trial.tile_damage=NULL; trial.tile_damage_ctx=NULL;
        U6Death::State s; s.m=&trial; s.base_obj=bo; s.hp=hp; s.wt=wt; s.move_flags=mf;
        s.z=trial.level; s.cx=cx; s.cy=cy; s.d2a48=screen_exchange;
        U6Death::Look next(cursor);
        U6Death::LookRequest q=next.next(s,reply);
        // The second dragon deletion is a defined original failed predecessor search; it does not push twice.
        if(trial.pred_fail==m->pred_fail+1 && (captured_dead&0x10) && trial.objw[a]==0
           && m->objw[a]==0 && trial.actor_free_n==m->actor_free_n) trial.pred_fail=m->pred_fail;
        if(trial.uninit!=m->uninit || trial.hang!=m->hang || trial.ub_events!=m->ub_events || trial.pred_fail!=m->pred_fail)
            { stop("sleep: undefined model prefix"); return false; }
        std::set<int> push; std::set<Obj *> detach;
        if(!sleep_prepare(trial,s,a,push,detach)) return false;
        // No external code runs between this preflight and the end of this prefix's command transaction.
        *m=trial; m->move_flags=NULL; m->tile_damage=NULL; m->tile_damage_ctx=NULL;
        actor=am->get_actor((uint8)a);
        std::list<Obj *> *parts=actor->get_surrounding_obj_list();
        for(std::set<Obj *>::iterator i=detach.begin();i!=detach.end();++i)
        {
            if(parts) parts->remove(*i);
            (*i)->set_actor_obj(false);
        }
        for(int i=0;i<0x100;++i)
            if(bo[2*i]!=old_bo[2*i] || bo[2*i+1]!=old_bo[2*i+1])
                am->get_actor((uint8)i)->u6_set_saved_word(bo[2*i] | (bo[2*i+1]<<8));
        screen_exchange=s.d2a48;
        attack_apply(s.acts,"sleep",false,true,&push);
        if(!shadow || gen!=model_generation) return false;
        cursor=next; reply=0;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr,"U6OBJLIST sleep boundary: actor %d request %d status %02x word %04x pending %d exchange %d\n",
                    a,q.kind,am->get_actor((uint8)a)->u6_status_byte(),m->objw[a],m->dat17b0,screen_exchange);
        if(q.kind==U6Death::LookRequest::DONE) return true;
        switch(q.kind)
        {
        case U6Death::LookRequest::OTHER_PART:
        {
            FaceCallbacks cb(*m); U6Facing::State fs; uint8 st[0x100],fm[0x100]; uint16_t f17a3=0; uint8_t f033c=0;
            memcpy(st,m->astat,sizeof(st)); memset(fm,0,sizeof(fm));
            fs.ol=m; fs.tf1=&tf[0]; fs.tf2=&tf[0x800]; fs.base=&basetile[0]; fs.status=st; fs.move_flags=fm;
            fs.f17a3=&f17a3; fs.f033c=&f033c; fs.cz=m->level; fs.cb=&cb; fs.uninit=0;
            U6Facing::Facing face(fs); reply=face.other_part(q.a);
            if(reply<0x100 || fs.uninit) { stop("sleep: missing horse rear allocator case not translated"); return false; }
            break;
        }
        case U6Death::LookRequest::SPAWN:
        {
            int slot=am->u6_next_free_actor();
            if(m->actor_free_n==0 || m->actor_free<0) // (C2a-3b: 1AA00 also fails on an empty chain with a written count)
            {
                // (plan 109 §513 C2a-3b: E6E2 written to 0 by the slot cache leaves native free actors: 363E9 still fails)
                if(slot>=0 && !m->e6e2_written) { stop("sleep: constructor free chain differs"); return false; }
                break; // original 363E9 returns -1; 2B5A4 continues without testing that return value
            }
            Actor *free=slot>=0?am->get_actor((uint8)slot):NULL;
            bool ready=free && slot==m->actor_free && free->get_obj_n()==0 && !free->get_surrounding_obj_list()
                       && (!free->get_inventory_list() || !free->get_inventory_list()->start());
            for(int i=0;free && i<ACTOR_MAX_READIED_OBJECTS;++i) if(free->inventory_get_readied_object(i)) ready=false;
            if(!ready) { stop("sleep: constructor slot ownership differs"); return false; }
            Actor *made=NULL;
            am->create_temp_actor(q.d,0,q.c,q.b,q.a,ACTOR_ALIGNMENT_NEUTRAL,8,&made);
            if(!shadow || gen!=model_generation) return false; // §114-h: a cancelled constructor is not an allocation failure of a new model
            if(!made && shadow) { stop("sleep: original constructor allocation unexpectedly failed"); return false; }
            break;
        }
        case U6Death::LookRequest::SCREEN: Game::get_game()->get_map_window()->u6_effect_screen(q.a); break;
        case U6Death::LookRequest::RENDER: Game::get_game()->get_gui()->force_full_redraw(); break;
        case U6Death::LookRequest::RANDOM: reply=NUVIE_RAND()%3; break;
        default: stop("sleep: unexpected dismount request after typed dismount"); return false;
        }
        if(!shadow || gen!=model_generation) return false;
    }
}

// ---- plan 103c: the resurrection routine 0x1890C -----------------------------------------------------------------

namespace {
// plan 112c / 112d: 0x1B26F's 0x12F9B on the trial copy. The first relocation (0x1B112, the corpse's top square) finds the
// actor still dead: 0x12CCD only sets its movement flag 8, which the second one (the free square) clears; the picked record
// is shown (0x13108). The second one's pick is applied by the caller after the commit
struct ResHazard
{
    U6ObjListBridge *b; U6ObjList::Mem *s;
    int shown;                         // the first pass's record (-1 none)
    int hit, kind, rec, tile;          // the second pass's actor and pick
    bool early;                        // a pick for an actor alive in 0x1B112 (a corpse of a living actor: not translated)
    int passes;
    static void run(void *ctx, int r)
    {
        ResHazard *h = (ResHazard *)ctx;
        int rec, tile;
        const int k = h->b->hazard_on(h->s, r, &rec, &tile);
        const bool dead = (h->s->astat[r] & 0x10) != 0;
        h->passes++;
        if(!k) return;
        if(k == 2) h->s->flags[rec] &= 0xFD;
        if(dead) { if(k == 2) h->shown = rec; return; }
        if(h->passes == 1 || h->hit >= 0) h->early = true;
        h->hit = r; h->kind = k; h->rec = rec; h->tile = tile;
    }
};
struct ResCanMove : public U6Resurrect::Callbacks
{
    U6ObjListBridge *b; U6ObjList::Mem *s; bool fail; int leader; bool swap;
    int can_move(int a, int x, int y) { return b->res_can_move(*s, a, x, y, &fail, leader, swap); }
};
// the castle teleport, the party mode / reset, the sounds and the time skip are done by the Lua caller afterwards; the
// clock is only counted here (15 minutes a call from the game clock's minute) so that the loop ends as nuvie's will
struct ResParty : public U6Resurrect::PartyCallbacks
{
    U6Resurrect::PartyState *ps; int minute;
    void party_mode() {}
    void party_reset() {}
    void teleport(int, int, int, int) {}
    int advance(int n)
    {
        int h = ps->hour & 0xFF;
        for(minute += n; minute >= 60; minute -= 60)
            h = (h + 1) % 24;
        return h;
    }
    void pass() {}
    void render() {}
    void sound(int, int) {}
    void f12c6c() {}
    void f377c8() {}
};
void res_tile_damage(void *ctx, int r) { ((std::vector<int> *)ctx)->push_back(r); }
}

int U6ObjListBridge::res_can_move(U6ObjList::Mem &s, int a, int x, int y, bool *fail, int leader, bool swap)
{
    int z = s.level, mask = z == 0 ? 0x3FF : 0xFF;
    x &= mask; y &= mask;                                // (how the original wraps x - r / y - r is not known)
    // [U6 orig] plan 109 §437: the search has no "not loaded" refusal - outside the object window 0x19C1A finds what the
    // list holds there (no records of unloaded blocks; linked actor records on the level) and 0x18C09 reads the terrain
    // through 0x18B37 / 0x17F17's reload (the model's loader, in the copy s that the resurrection commits or drops)
    if(!square_loaded_in(s, x, y, z) && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST resurrection search: %d,%d,%d outside the loaded window (actor %d at %d,%d,%d)\n", x, y, z, a, s.X(a), s.Y(a), s.Z(a));
    ActorManager *am = Game::get_game()->get_actor_manager();
    int terrain = terrain_tile(s, z, y, x);
    std::vector<U6CanMoveTo::Item> items;
    for(int r = s.first_at(z, y, x, &tf[0x800], &basetile[0]); r >= 0; r = s.next_at())
    {
        int ax = (s.X(r) - x) & mask, ay = (s.Y(r) - y) & mask;
        uint8_t anchor = (ax == 0 && ay == 0) ? 0 : (ax == 1 && ay == 0) ? 1 : (ax == 0 && ay == 1) ? 2 : 3;
        if(r < 0x100)
        {
            Actor *ac = am->get_actor((uint8)r);           // the model's word and status: raised earlier in this routine
            if(!ac) { *fail = true; return 0; }
            U6CanMoveTo::Item it = { r, (uint16_t)(s.objw[r] & 0x3FF), (uint8_t)(s.objw[r] >> 10), anchor, s.astat[r], ac->get_movement_flags(), 0 };
            items.push_back(it);
        }
        else
        {
            Obj *o = rec_obj[r];
            if(!o)
            {
                if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST resurrection search: record %d at %d,%d,%d (flags %02x word %04x) has no object (actor %d)\n", r, x, y, z, s.flags[r], s.objw[r], a);
                *fail = true; return 0;
            }
            U6CanMoveTo::Item it = { r, o->obj_n, o->frame_n, anchor, 0, 0, o->quality };
            items.push_back(it);
        }
    }
    U6CanMoveTo::Mover mv = { a, (uint16_t)(s.objw[a] & 0x3FF), (uint8_t)(s.objw[a] >> 10), (int16_t)s.X(a), (int16_t)s.Y(a), s.astat[a], 0 };
    // [U6 orig] 0x25DD5: the leader is ds:3533[ds:2C54] and 0x1890C has set 2C54 = 0xFF: the byte ds:3632, the low byte
    // of the actor word objw[0x75]
    // [U6 orig] ds:17B4 (avoid danger) is 0 for the resurrection's 0x22B02 and the dismount's 0x34C80: only the walks
    // 0x29046 / 0x291E0 set it and both clear it before they return (plan 109i-42 §114-k). ds:17B2 (party swap) depends
    // on the last mover; it stays 0 here - a raised party member (status 0x80) can differ from the original (limit).
    return U6Actor::u6_can_move_items(mv, leader >= 0 ? leader : (s.objw[0x75] & 0xFF), (uint16)x, (uint16)y, (uint16)z, items, false, swap, NULL, terrain) ? 1 : 0;
}

/* [U6 orig] plan 107c: can_move_to 0x25D7F for the gathering's walking - res_can_move with the gathering's movement
 * flags for the actors, ds:17B4 (avoid danger) and ds:17B2 (party overlap) as the walking functions set them */
int U6ObjListBridge::gather_can_move(U6ObjList::Mem &s, int a, int x, int y, int f17b2, int f17b4, int leader, const uint8_t *mf, bool *fail,
                                     bool *danger)
{
    if(danger) *danger = false;
    int z = s.level, mask = z == 0 ? 0x3FF : 0xFF;
    x &= mask; y &= mask;
    if(!square_loaded_in(s, x, y, z))
        { *fail = true; return 0; }
    int terrain = terrain_tile(s, z, y, x);
    std::vector<U6CanMoveTo::Item> items;
    for(int r = s.first_at(z, y, x, &tf[0x800], &basetile[0]); r >= 0; r = s.next_at())
    {
        int ax = (s.X(r) - x) & mask, ay = (s.Y(r) - y) & mask;
        uint8 anchor = (ax == 0 && ay == 0) ? 0 : (ax == 1 && ay == 0) ? 1 : (ax == 0 && ay == 1) ? 2 : 3;
        if(r < 0x100)
        {
            U6CanMoveTo::Item it = { r, (uint16_t)(s.objw[r] & 0x3FF), (uint8_t)(s.objw[r] >> 10), anchor, s.astat[r], mf[r], 0 };
            items.push_back(it);
        }
        else
        {
            Obj *o = gather_obj(s, r);
            if(!o && gather_made && r == *gather_made)
            {
                // [U6 orig] plan 107c-2: the vehicle record 0x274B5 made has no nuvie object until the end - the model's
                U6CanMoveTo::Item it = { r, (uint16_t)(s.objw[r] & 0x3FF), (uint8_t)(s.objw[r] >> 10), anchor, 0, 0, (uint8_t)(s.qty[r] >> 8) };
                items.push_back(it);
                continue;
            }
            if(!o) { *fail = true; return 0; }
            U6CanMoveTo::Item it = { r, o->obj_n, o->frame_n, anchor, 0, 0, o->quality };
            items.push_back(it);
        }
    }
    U6CanMoveTo::Mover mv = { a, (uint16_t)(s.objw[a] & 0x3FF), (uint8_t)(s.objw[a] >> 10), (int16_t)s.X(a), (int16_t)s.Y(a), s.astat[a], 0 };
    return U6Actor::u6_can_move_items(mv, leader, (uint16)x, (uint16)y, (uint16)z, items, f17b4 != 0, f17b2 != 0, danger, terrain) ? 1 : 0;
}

/* [U6 orig] plan 107c: the gathering's window update 0x1838C at the vehicle's square - the window and cell index on
 * the model; a block load or write-out here is not translated (false) */
bool U6ObjListBridge::gather_update(U6ObjList::Mem &s, int z, int y, int x)
{
    size_t e0 = s.events.size();
    ModelTerrainSource terrain_source(terrain_map, terrain_chunks, s);
    s.update(*this, terrain_source, z, y, x);
    for(size_t e = e0; e < s.events.size(); e++)
        if(s.events[e].kind == 'L' || s.events[e].kind == 'U')
            return false;
    return true;
}

/* [U6 orig] plan 109i-40b2: the trial copy's 0x1838C - the model's window / cache refresh on the copy; its block reads,
 * write-outs and deletions give the copy's records their objects for the rest of the trial (one update per run: a block
 * it reads is not resident in m either, so its objects are in blk_objs, in file ordinal order) */
int U6ObjListBridge::selftest_terrain_query(int z, int y, int x, bool trial)
{
    if(!getenv("U6_SELFTEST") || !shadow) return -1;
    if(trial)
    {
        U6ObjList::Mem copy = *m;
        return terrain_tile(copy,z,y,x);
    }
    return terrain_tile(*m,z,y,x);
}

bool U6ObjListBridge::selftest_terrain_trial(int z, int y, int x)
{
    if(!getenv("U6_SELFTEST") || !shadow) return false;
    U6ObjList::Mem trial = *m;
    trial.dat06e6 = 0; trial.move_flags = NULL;
    trial.tile_damage = NULL; trial.tile_damage_ctx = NULL;
    const U6ObjList::Mem *old_mem = copy_mem;
    std::map<int, Obj *> old_overlay;
    old_overlay.swap(copy_ov); copy_mem = &trial;
    copy_update(trial, z, y, x);
    copy_mem = old_mem; copy_ov.swap(old_overlay);
    return !trial.uninit && !trial.pred_fail && !trial.hang && trial.terrain_attached
        && trial.terrain.map.level == (z & 0xFFFF) && trial.terrain.previous_z == (z & 0xFFFF);
}

void U6ObjListBridge::copy_update(U6ObjList::Mem &s, int z, int y, int x)
{
    size_t e0 = s.events.size();
    ModelTerrainSource terrain_source(terrain_map, terrain_chunks, s);
    s.update(*this, terrain_source, z, y, x);
    for(size_t e = e0; e < s.events.size(); e++)
    {
        const U6ObjList::Event &ev = s.events[e];
        if(ev.kind == 'L')
        {
            std::map<int, std::vector<Obj *> >::iterator it = blk_objs.find(ev.blk);
            for(size_t k = 0; k < ev.recs.size(); k++)
                copy_ov[ev.recs[k]] = (it != blk_objs.end() && k < it->second.size()) ? it->second[k] : NULL;
        }
        else if(ev.kind == 'U')
            for(size_t k = 0; k < ev.recs.size(); k++)
                copy_ov[ev.recs[k]] = NULL;
        else if(ev.kind == 'D' && !ev.recs.empty())
            copy_ov[ev.recs[0]] = NULL;                  // [record, its type]
    }
    s.events.erase(s.events.begin() + e0, s.events.end());
}

/* plan 109i-42 §61: a gathering run that stops after a hazard placed nuvie's party on the model's squares (parked ones
 * hidden on level 0xF) puts each member back where it stood before (shadow off: nuvie goes on from its own state) */
void U6ObjListBridge::hz_restore()
{
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(std::map<int, HzHome>::iterator h = hz_home.begin(); h != hz_home.end(); ++h)
    {
        Actor *a = am->get_actor((uint8)h->first);
        if(h->second.epoch != model_generation || h->second.lifetime != actor_lifetime(h->first) || !a || !a->is_alive())
            continue;                                    // a dead member keeps nuvie's death result
        a->u6_place(h->second.x, h->second.y, h->second.z);
        if(h->second.vis) a->show(); else a->hide();
    }
    hz_home.clear();
    // plan 109 §511: the riders' backs owned as before a live run's geometric re-owning - all of them or none (a death after
    // the exchange may have deleted one: then nuvie keeps the run's owners, a recorded limit)
    if(!hz_owner.empty())
    {
        bool ok = true;
        std::set<Obj *> seen;
        for(std::map<int, HzOwner>::iterator w = hz_owner.begin(); w != hz_owner.end() && ok; ++w)
        {
            Actor *a = am->get_actor((uint8)w->first);
            Obj *o = w->second.back;
            int r = obj_record(o);
            std::list<Obj *> *l = a ? a->get_surrounding_obj_list() : NULL;
            if(w->second.epoch != model_generation || w->second.lifetime != actor_lifetime(w->first) || !a || !a->is_alive()
               || !l || l->size() != 1 || r < 0x100 || r >= U6ObjList::N || rec_obj[r] != o || destroyed_bound.count(o) || !o->is_on_map()
               || !seen.insert(o).second)
                ok = false;
        }
        if(ok)
        {
            for(std::map<int, HzOwner>::iterator w = hz_owner.begin(); w != hz_owner.end(); ++w)
                am->get_actor((uint8)w->first)->unlink_surrounding_objects(false);
            for(std::map<int, HzOwner>::iterator w = hz_owner.begin(); w != hz_owner.end(); ++w)
            {
                am->get_actor((uint8)w->first)->add_surrounding_obj(w->second.back);
                w->second.back->quality = (uint8)w->first;
            }
        }
        else if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST hazard restore: the riders' backs stay as the run left them (a back or a rider is gone)\n");
        hz_owner.clear();
    }
    // plan 109i-42 §133: a rider's back and head pose as nuvie had them (the model is not rolled back: a stop follows)
    ObjManager *om = Game::get_game()->get_obj_manager();
    for(std::map<Obj *, HzBack>::iterator k = hz_back.begin(); k != hz_back.end(); ++k)
    {
        Obj *o = k->first; const HzBack &h = k->second;
        Actor *a = am->get_actor((uint8)h.actor);
        if(h.epoch != model_generation || h.lifetime != actor_lifetime(h.actor) || !a || !a->is_alive() || rec_obj[h.rec] != o
           || obj_record(o) != h.rec || destroyed_bound.count(o) || !o->is_on_map())
            continue;
        std::list<Obj *> *l = a->get_surrounding_obj_list();
        if(!l || std::find(l->begin(), l->end(), o) == l->end())
            continue;
        txn_begin(U6OL_FACE, a);
        o->frame_n = h.frame;
        if(o->x != h.x || o->y != h.y || o->z != h.z)
            { om->remove_obj_from_map(o); o->x = h.x; o->y = h.y; o->z = h.z; om->add_obj(o, OBJ_ADD_TOP); }
        txn_end();
        static_cast<U6Actor *>(a)->u6_set_type_keep_frame(h.head_n);
        static_cast<U6Actor *>(a)->u6_take_frame(h.head_frame);
    }
    hz_back.clear();
}

/* [U6 orig] plan 109i-42 §59: 0x1B578 -> 0x12F9B for party member r that a gathering walk or a formation has just
 * relocated, on the live model in the middle of the run (the original's place: between the walk's / formation's random
 * draws). The model's own hooks are put back meanwhile (as seq_update), and nuvie's party first takes the model's prefix -
 * squares, words, movement flags (the relocation cleared bit 8), status, shown - so the hit's own paths (the effects'
 * sync_payload, actor_hit_result, verify) see one state. Afterwards the status (web / poison are set after
 * actor_hit_result) and the movement flags (the hit sets bit 8) go back to the model and the run's array. A death in the
 * middle of a formation is not translated (its roster, refresh and final placement assume living members). */
bool U6ObjListBridge::gather_hazard(int r, uint8_t *mf, uint8_t *mf_out, void (*td_out)(void *, int), void *tc_out, int k_out,
                                    const int *roster, int n, bool aboard, bool corpser)
{
    if(!shadow || r <= 0 || r >= 0x100)
        return false;
    // [U6 orig] plan 109 #12b: in the on-foot alias's vehicle Use the roster is on the map already (Party::in_vehicle off):
    // the same projection onto the model's squares (0x274B5(1) -> 0x185BE's relocation and formation) and the selection of
    // roster[0] (2C54 = 0, 274B5:33) for the hit, nuvie's squares and the alias's selection back afterwards
    const bool alias_on_foot = aboard && !Game::get_game()->get_party()->is_in_vehicle() && Game::get_game()->get_player()->u6_alias;
    CallOwner owner(this);
    ActorManager *am = Game::get_game()->get_actor_manager();
    Actor *victim = am->get_actor((uint8)r);
    if(!victim)
        { stop("gathering hazard: no actor for the record"); return false; }
    uint8_t *mf1 = m->move_flags; void (*td1)(void *, int) = m->tile_damage; void *tc1 = m->tile_damage_ctx; int k1 = m->dat06e6;
    m->move_flags = mf_out; m->tile_damage = td_out; m->tile_damage_ctx = tc_out; m->dat06e6 = k_out;
    // [U6 orig] plan 109i-42 §72: aboard (switching, the skiff drop) the original's roster is out of record 0 on the map
    // (0x274B5) - for the hit nuvie's party is on foot on the model's squares too (Party::in_vehicle off, raw), so a
    // death takes the translated path (Actor.u6_dies: the corpse on the square, the roster compaction); afterwards the
    // flag and the living members' own squares / visibility come back (by actor, not by slot)
    struct Saved { Actor *a; uint16 x, y; uint8 z; bool vis; int id; unsigned lifetime; };
    std::vector<Saved> saved;
    Party *party = Game::get_game()->get_party();
    bool aboard_flag = aboard && party->is_in_vehicle();
    const bool proj = aboard_flag || alias_on_foot;
    bool park0 = tele_parking;
    Player *hz_player = Game::get_game()->get_player();
    Actor *hz_sel0 = hz_player->get_actor();
    CallCleanup restore(owner, [&]() {
        tele_parking = park0;
        if(aboard_flag && aboard_promote)
            aboard_promote_leave();                      // plan 109i-42 §224: the party stays on foot (0x274B5(1)'s state)
        else if(proj)
        {
            if(aboard_flag) party->u6_set_in_vehicle_raw(true);
            if(hz_player->get_actor() != hz_sel0) hz_player->u6_select_raw(hz_sel0);
            for(size_t i = 0; i < saved.size(); i++)
                if(saved[i].lifetime == actor_lifetime(saved[i].id) && am->get_actor((uint8)saved[i].id) == saved[i].a && saved[i].a->is_alive())
                {
                    saved[i].a->u6_place(saved[i].x, saved[i].y, saved[i].z);
                    if(saved[i].vis) saved[i].a->show(); else saved[i].a->hide();
                }
        }
        m->move_flags = mf1; m->tile_damage = td1; m->tile_damage_ctx = tc1; m->dat06e6 = k1;
    });
    if(proj)
    {
        if(aboard_flag) party->u6_set_in_vehicle_raw(false);
        // [U6 orig] plan 109i-42 §224: 0x274B5(1) selected roster[0] (ds:2C54 = 0, 0x27587) - the hit's 0x2C2E5 reads it
        // (roster[ds:2C54] == the victim -> 0x2A8DA, the selected Avatar's resurrection inside the hit)
        Actor *r0 = n > 0 ? am->get_actor((uint8)roster[0]) : NULL;
        if(r0) hz_player->u6_select_raw(r0);
    }
    if(!proj && !aboard)
    {
        // [U6 orig] plan 109 §511: the original keeps no owner of a back - the hit's 0x2C2E5 / 0x2B5A4 (and 0x34C80's dismount)
        // find it by geometry on the record list as the run has left it. A formation's moves can exchange two riders' backs
        // (§150): before the hazard's Lua (it reads nuvie's body lists: the dismount, show / hide) each living rider owns the
        // back the model's 0x19613 picks now, when the picks are the riders' backs exchanged; anything else is a named stop
        struct RO { Actor *ac; int a; Obj *cur; int cur_r; int pick; };
        std::vector<RO> ro;
        for(int i = 0; i < n; i++)
        {
            int a = roster[i];
            Actor *ac = am->get_actor((uint8)a);
            if(!ac || !ac->is_alive() || (m->astat[a] & 0x10) || ac->get_obj_n() != OBJ_U6_HORSE_WITH_RIDER || (m->flags[a] & 0x18))
                continue;
            std::list<Obj *> *l = ac->get_surrounding_obj_list();
            if(!l || l->size() != 1)
                continue;                                // (the projection below stops on it)
            RO e = { ac, a, l->front(), obj_record(l->front()), rear_other_part_in(*m, a) };
            ro.push_back(e);
        }
        bool same = true;
        for(size_t i = 0; i < ro.size(); i++)
            if(ro[i].pick != ro[i].cur_r) same = false;
        if(!same)
        {
            std::set<int> curs, picks;
            for(size_t i = 0; i < ro.size(); i++) curs.insert(ro[i].cur_r);
            bool perm = true;
            for(size_t i = 0; i < ro.size() && perm; i++)
            {
                int p = ro[i].pick;
                if(!curs.count(p) || !picks.insert(p).second || p < 0x100 || p >= U6ObjList::N || !rec_obj[p] || obj_record(rec_obj[p]) != p
                   || destroyed_bound.count(rec_obj[p]) || !rec_obj[p]->is_on_map())
                    perm = false;
            }
            if(!perm)
                { stop("gathering hazard: the riders' backs by the model's geometry are not their own backs exchanged (not translated)"); return false; }
            for(size_t i = 0; i < ro.size(); i++)
            {
                if(!hz_back.count(ro[i].cur))            // the pose to restore, with its owner before the exchange
                    hz_back[ro[i].cur] = HzBack { ro[i].cur_r, ro[i].cur->x, ro[i].cur->y, ro[i].cur->z, (uint8)ro[i].cur->frame_n,
                                                  ro[i].ac->get_obj_n(), (uint8)ro[i].ac->get_frame_n(), ro[i].a, model_generation, actor_lifetime(ro[i].a) };
                if(!hz_owner.count(ro[i].a))
                    hz_owner[ro[i].a] = HzOwner { ro[i].cur, model_generation, actor_lifetime(ro[i].a) };
            }
            for(size_t i = 0; i < ro.size(); i++)
                if(ro[i].pick != ro[i].cur_r) ro[i].ac->unlink_surrounding_objects(false);
            for(size_t i = 0; i < ro.size(); i++)
                if(ro[i].pick != ro[i].cur_r)
                {
                    ro[i].ac->add_surrounding_obj(rec_obj[ro[i].pick]);
                    rec_obj[ro[i].pick]->quality = (uint8)ro[i].a;
                    if(getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr, "U6OBJLIST gathering hazard: rider %d's back is record %d (was %d)\n", ro[i].a, ro[i].pick, ro[i].cur_r);
                }
        }
    }
    for(int i = 0; i < n; i++)
    {
        int a = roster[i];
        Actor *ac = am->get_actor((uint8)a);
        if(!ac)
            continue;
        // A member the gathering has already parked (level 0xF) is parked by nuvie too, hidden, as the teleport does
        // after the gathering (hz_home keeps where it stood, for the teleport's own parking record); aboard the saved
        // squares come back after the hit instead
        if(m->astat[a] & 0x10)
            continue;                                    // dead (§68): nuvie's death result stands
        if((m->flags[a] & 0x18) && f4c_contained.count(a))
            continue;                                    // plan 109 §496 G1: a contained A record - its actor stays hidden
        if(proj)
        {
            Saved sv = { ac, ac->get_x(), ac->get_y(), ac->get_z(), ac->is_visible(), a, actor_lifetime(a) };
            saved.push_back(sv);
            ac->u6_place(m->X(a), m->Y(a), m->Z(a));
            U6Actor *u = static_cast<U6Actor *>(ac);
            u->u6_set_type_keep_frame(m->objw[a] & 0x3FF);
            u->u6_take_frame((m->objw[a] >> 10) & 0x3F);
            if(m->Z(a) == 0xF) ac->hide(); else ac->show();
        }
        else if(!aboard)
        {
            // plan 109i-42 §133: a horse rider (only a formation keeps one: the gatherings dismount first) takes its back
            // to the model's back record too, so the hazard's Lua sees nuvie and the model alike
            bool nrider = ac->get_obj_n() == OBJ_U6_HORSE_WITH_RIDER, mrider = (m->objw[a] & 0x3FF) == 0x1AF;
            Obj *bo = NULL; int rb = -1;
            if(nrider || mrider)
            {
                std::list<Obj *> *l = ac->get_surrounding_obj_list();
                if(nrider != mrider || !l || l->size() != 1)
                    { stop("gathering hazard: a rider differs between nuvie and the model, or has not one back"); return false; }
                bo = l->front(); rb = obj_record(bo);
                if(rb < 0x100 || rb >= U6ObjList::N || rec_obj[rb] != bo || destroyed_bound.count(bo) || !bo->is_on_map()
                   || (m->flags[rb] & 0x18) != 0 || (m->objw[rb] & 0x3FF) != 0x1AF)
                    { stop("gathering hazard: a rider's back is not its bound map record"); return false; }
                if(!hz_back.count(bo))
                    hz_back[bo] = HzBack { rb, bo->x, bo->y, bo->z, (uint8)bo->frame_n, ac->get_obj_n(), (uint8)ac->get_frame_n(),
                                           a, model_generation, actor_lifetime(a) };
            }
            if(hz_home.find(a) == hz_home.end())
                hz_home[a] = HzHome { ac->get_x(), ac->get_y(), ac->get_z(), ac->is_visible(), model_generation, actor_lifetime(a) };
            ac->u6_place(m->X(a), m->Y(a), m->Z(a));
            U6Actor *u = static_cast<U6Actor *>(ac);
            if(u6_objw_actor(ac) != m->objw[a])           // (plan 109 §511: a sleeper's death word kept as it is - its actor type)
            {
                u->u6_set_type_keep_frame(m->objw[a] & 0x3FF);
                u->u6_take_frame((m->objw[a] >> 10) & 0x3F);
            }
            if(bo)
            {
                ObjManager *om = Game::get_game()->get_obj_manager();
                txn_begin(U6OL_FACE, ac);
                bo->frame_n = m->objw[rb] >> 10;
                if(bo->x != m->X(rb) || bo->y != m->Y(rb) || bo->z != m->Z(rb))
                {
                    if(!om->remove_obj_from_map(bo))
                        { txn_end(); stop("gathering hazard: a rider's back to move is not on the map"); return false; }
                    bo->x = m->X(rb); bo->y = m->Y(rb); bo->z = m->Z(rb);
                    om->add_obj(bo, OBJ_ADD_TOP);
                }
                txn_end();
            }
            if(m->Z(a) == 0xF) ac->hide(); else ac->show();
        }
        ac->set_movement_flags(mf[a]);
        ac->u6_set_status_byte(m->astat[a]);
    }
    gather_hazards++;
    int rec = -1, tile = 0, k = corpser ? 0 : search_hazard(r, &rec, &tile);
    bool ok = true;
    Actor *sel = Game::get_game()->get_player()->get_actor();
    if(sel && sel->get_actor_num() < 0x100 && m->Z(sel->get_actor_num()) == 0xF)
        tele_parking = true;                             // the selected actor's record waits on level 0xF (as 0x185BE's)
    if(corpser)
    {
        // [U6 orig] plan 109i-42 §126: 0x26D19's roll / 0x2C2E5 hit (Lua actor_corpser_regurgitation, false: refused)
        ok = Game::get_game()->get_script()->call_actor_corpser_regurgitation(victim);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST formation corpser escape: actor %d result %d held %d\n", r, (int)ok, (int)victim->get_corpser_flag());
    }
    else if(k)
    {
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST gathering hazard: actor %d tile %d record %d\n", r, tile, rec);
        ok = hazard_apply(victim, k, rec, tile);
    }
    // No old saved Actor/table/flag is touched after replacement. Same-model
    // stop still restores the temporary native parking and suspended hooks.
    restore.restore();
    if(!owner.current()) return false;
    // plan 109i-42 §68: a death is the original's too (actor_dies took the member out of the run's roster before its
    // corpse); §72: aboard as well (the party was on foot for the hit)
    if((ok || corpser) && shadow)                       // §126: a refused escape hit keeps its partial effects
    {
        if(victim->is_alive())
            status_sync(victim);
        mf[r] = victim->get_movement_flags();
        if(!victim->is_alive())
            { mf[r] &= 0xF7; victim->set_movement_flags(mf[r]); }   // 0x1AFFA's relocation: 0x1B578 with 06E6 = 1
    }
    return ok && shadow;
}

Obj *U6ObjListBridge::gather_obj(const U6ObjList::Mem &s, int r)
{
    if(&s != m && &s == copy_mem)
    {
        std::map<int, Obj *>::const_iterator it = copy_ov.find(r);
        if(it != copy_ov.end())
            return it->second;
    }
    return rec_obj[r];
}

/* [U6 orig] plan 109i-40d1: 0x1C098 stops reading a block when the object pool is empty (0x1C0A8..0x1C0E3): the rest is
 * not in the original's memory and the block's next write-out (0x1BD48 / the save's 0x1C88A) leaves it out for good.
 * nuvie's own window step (ObjManager::u6_window_step, before its cleanup) asks here: the same window on a copy of the
 * model gives each read's count, and the objects past it go before nuvie marks the block resident. */
void U6ObjListBridge::window_truncation(int z, int y, int x)
{
    if(!shadow || !m)
        return;
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    size_t e0 = t->events.size();
    t->window(*this, z, y, x);
    for(size_t e = e0; e < t->events.size(); e++)
        if(t->events[e].kind == 'L')
        {
            std::map<int, std::vector<Obj *> >::iterator it = blk_objs.find(t->events[e].blk);
            if(it != blk_objs.end() && it->second.size() > t->events[e].recs.size())
                drop_suffix(t->events[e].blk, t->events[e].recs.size());
        }
    delete t;
}

/* the objects of block blk past its first keep file records: the egg / temporary registrations of every one of them
 * (delete_obj's recursion leaves its children's), then each root (its parent not among them) unlinked and deleted -
 * no cleanup report (the model never had these records) */
void U6ObjListBridge::drop_suffix(int blk, size_t keep)
{
    std::map<int, std::vector<Obj *> >::iterator it = blk_objs.find(blk);
    if(it == blk_objs.end() || it->second.size() <= keep)
        return;
    std::vector<Obj *> cut(it->second.begin() + keep, it->second.end());
    {   // plan 109 §471 (codex): a ghost ship's unbound hull object among them - actor 0's body list would dangle
        std::list<Obj *> *hl = ghost0 ? Game::get_game()->get_actor_manager()->get_actor(0)->get_surrounding_obj_list() : NULL;
        for(size_t i = 0; hl && i < cut.size(); i++)
            if(cut[i] && std::find(hl->begin(), hl->end(), cut[i]) != hl->end())
                { stop("vehicle: a short read drops the ghost ship's written-out hull object (plan 107d: not translated)"); return; }
    }
    it->second.resize(keep);                             // (hook_destroy must not find them in a written-out block)
    std::set<Obj *> s;
    for(size_t i = 0; i < cut.size(); i++) if(cut[i]) s.insert(cut[i]);
    Game *g = Game::get_game();
    ObjManager *om = g->get_obj_manager();
    std::vector<Obj *> roots;
    for(size_t i = 0; i < cut.size(); i++)
    {
        Obj *o = cut[i];
        if(!o) continue;
        Obj *c = o->get_engine_loc() == OBJ_LOC_CONT ? o->get_container_obj() : NULL;
        if(c && s.count(c))
        {
            if(o->obj_n == OBJ_U6_EGG) g->get_egg_manager()->remove_egg(o);
            if(o->status & OBJ_STATUS_TEMPORARY) om->temp_obj_list_remove(o);
        }
        else
            roots.push_back(o);
    }
    txn_begin(U6OL_CLEANUP);
    for(size_t i = 0; i < roots.size(); i++)
    {
        om->unlink_from_engine(roots[i], false);
        delete_obj(roots[i]);
    }
    txn_end();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST block %d: %d objects past record %d dropped (%d roots)\n", blk, (int)s.size(), (int)keep, (int)roots.size());
}

int U6ObjListBridge::unbound_resident()
{
    if(!shadow || !m)
        return -1;
    ObjManager *om = Game::get_game()->get_obj_manager();
    int n = 0;
    int z = m->win_level;
    int lim = z == 0 ? 1024 : 256;
    for(int y = 0; y < lim; y++)
        for(int x = 0; x < lim; x++)
        {
            if(!square_loaded(x, y, z)) continue;
            U6LList *l = om->get_obj_list(x, y, z);
            for(U6Link *k = l ? l->start() : NULL; k; k = k->next)
                if(obj_record((Obj *)k->data) < 0) n++;
        }
    return n;
}

/* [U6 orig] plan 109i-40b: switching (0x2722E aboard) and the skiff exit (0x274B5(0) -> 0x2722E(skiff)) run 0x183B2(2)'s
 * 0x1838C (0x183EA) after the 0x274B5 prefix and before the walk. On the live model nuvie's own update runs here: the
 * model has the prefix and nuvie not yet, so u6_update leaves out the payload sync and leader_update the binding
 * verify (its deletion comparison stays); the model's own movement flags / tile damage / 06E6 are back meanwhile (a
 * hatched actor's relocation must not count as the gathering's). reset: the skiff exit's 0x2B1AC (0x2732F) comes
 * right before (the switch's comes before 0x274B5(1), U6UseCode). */
bool U6ObjListBridge::seq_update(U6ObjList::Mem *x, uint8_t *mf, void (*td)(void *, int), void *tc, int k, int cx, int cy, int cz, bool reset, bool teleport)
{
    if(!shadow || x != m)
        return false;
    if(!m->events.empty())
        { stop("vehicle: the sequence's update found the prefix's list events unbound"); return false; }
    Game *game = Game::get_game();
    uint8_t *mf1 = x->move_flags; void (*td1)(void *, int) = x->tile_damage; void *tc1 = x->tile_damage_ctx; int k1 = x->dat06e6;
    CallOwner owner(this);
    bool old_seq = seq_upd;
    CallCleanup restore(owner, [&]() {
        seq_upd = old_seq;
        x->move_flags = mf1; x->tile_damage = td1; x->tile_damage_ctx = tc1; x->dat06e6 = k1;
    });
    x->move_flags = mf; x->tile_damage = td; x->tile_damage_ctx = tc; x->dat06e6 = k;
    if(reset)
        game->get_party()->u6_party_mode_reset();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vehicle sequence update %d,%d,%d\n", cx, cy, cz);
    seq_upd = true;
    MapWindow *mw = game->get_map_window();
    mw->u6_centre_override(true, (uint16)cx, (uint16)cy);
    game->get_actor_manager()->updateActors((uint16)cx, (uint16)cy, (uint16)cz);
    game->get_obj_manager()->u6_update((uint16)cx, (uint16)cy, (uint16)cz, teleport); // teleport: 0x186A6's 28A0 = 1 pass (plan 109i-42-1)
    // [U6 orig] plan 109i-41a-1b-3: 0x2737F/0x27396 wrote this centre; nothing writes it again (no selection change
    // aboard), so it stays as an explicit value - the next step attempt (0x278AA) puts the selected actor's back
    return owner.current();
}

/* [U6 orig] plan 107c: whether 0x12F9B would hurt the actor record r on its square (a damaging terrain tile or object,
 * flags1 & 8 - the rule of plan 107b's aboard_out) */
bool U6ObjListBridge::gather_damaging(U6ObjList::Mem &s, int r)
{
    int z = s.Z(r), y = s.Y(r), x = s.X(r);
    int tt = terrain_tile(s, z, y, x);
    if(tt < 0 || tt >= 0x800 || (tf[tt] & 8))
        return true;
    for(int o = s.first_at(z, y, x, &tf[0x800], &basetile[0]); o >= 0; o = s.next_at())
    {
        int t = basetile[s.objw[o] & 0x3FF] + (s.objw[o] >> 10);
        if(t < 0 || t >= 0x800 || (tf[t] & 8))
            return true;
    }
    return false;
}

/* [U6 orig] 0x1890C (plan 103c). The copy keeps the model untouched until every check has passed; the engine's
 * bridge model never runs the step side effects (06E6 = 0, no movement flag table), so they are set around the core
 * (the original usually enters with 06E6 = 1) and switched off again (the core leaves 06E6 = 1). */
/* [U6 orig] plan 112c: corpse >= 0 is 0x22B02(corpse) alone, called by the talk's RESURRECT (0x2075B) and the Resurrect spell
 * (0x22E40): 2C54 is the live selector (0x1EF66 refuses aboard), 0x25D7F's leader roster[2C54] and ds:17B2 1 (0x29317 and
 * 0x2E0FE set it back), ds:06E6 1 (0x1B26F's 0x12F9B: ResHazard, res_land) */
bool U6ObjListBridge::resurrect_party(int corpse)
{
    if(!shadow)
        return false;
    if(cmd_on || (corpse >= 0 && !txns.empty()))
        { stop("resurrection: inside another command"); return false; }
    // plan 109 §400 (representation C): the corpse of a member whose record was a contained object is a record with the
    // contained bit in a map run - what 0x22B02's walk makes of it is not translated
    // plan 109 §400 / §414 (representation C): the corpse of a member whose record was a contained object is a record with
    // the contained bit in a map run. Measured (§414): 0x1890C's search finds it; 0x1B112's 0x1B26F of the dead member's
    // record fails silently (its result is not looked at) and 0x22B02 then searches squares around the record's level-0xF
    // position, which are not loaded - the existing frontier. Not translated: the stop stays here
    // plan 109 §438: the resurrection runs; afterwards a C corpse record it touched or whose list place changed is a stop
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    Party *party = game->get_party();
    char b[220];
    sync_payload();
    ResActors *ra = new ResActors;
    memset(ra, 0, sizeof(*ra));
    uint8 bo[0x200], in[0x100], lv[0x100], dx[0x100], tm[16], hits[0x80];
    memset(bo, 0, sizeof(bo)); memset(in, 0, sizeof(in)); memset(lv, 0, sizeof(lv)); memset(dx, 0, sizeof(dx));
    memset(tm, 0, sizeof(tm)); memset(hits, 0xFF, sizeof(hits));
    U6ObjList::Mem *s = new U6ObjList::Mem(*m);
    for(int i = 0; i < 0x100; i++)
    {
        Actor *ac = am->get_actor((uint8)i);
        if(!ac)
            continue;
        ra->hp0[i] = ac->get_hp(); ra->wt0[i] = ac->get_worktype(); ra->mf0[i] = ac->get_movement_flags();
        ra->mp0[i] = ac->get_magic(); ra->mv0[i] = (uint8)ac->get_moves_left(); ra->ce0[i] = ac->get_combat_mode();
        ra->xp0[2 * i] = ac->get_exp() & 0xFF; ra->xp0[2 * i + 1] = ac->get_exp() >> 8;
        int w = ac->get_u6_saved_word(); // far ds:8C30, including a zero / noncanonical type and its original frame
        bo[2 * i] = w & 0xFF; bo[2 * i + 1] = w >> 8;
        in[i] = ac->get_intelligence(); lv[i] = ac->get_level(); dx[i] = ac->get_dexterity();
        ra->st0[i] = ac->u6_status_byte();
        s->astat[i] = ra->st0[i];                         // nuvie's status is the authority (alignment from its field)
    }
    memcpy(ra->hp, ra->hp0, 0x100); memcpy(ra->wt, ra->wt0, 0x100); memcpy(ra->mf, ra->mf0, 0x100);
    memcpy(ra->mp, ra->mp0, 0x100); memcpy(ra->mv, ra->mv0, 0x100); memcpy(ra->ce, ra->ce0, 0x100);
    memcpy(ra->xp, ra->xp0, 0x200);
    ra->party_n0 = party->get_party_size();
    ra->single = corpse >= 0;
    party->u6_raw_sync();
    for(int k = 0; k < 16; k++)
        ra->roster[k] = party->u6_raw_roster()[k]; // plan 109 S15a: the raw bytes, the tail included
    ResCanMove rc; rc.b = this; rc.s = s; rc.fail = false; rc.leader = -1; rc.swap = false;
    ResParty pc;
    DeathCallbacks dcb;
    U6Resurrect::PartyState ps;
    ps.m = s; ps.z = s->level; ps.hp = ra->hp; ps.wt = ra->wt; ps.move_flags = ra->mf; ps.base_obj = bo; ps.dcb = &dcb;
    ps.cx = s->ctr_x; ps.cy = s->ctr_y; ps.d2c54 = 0;
    ps.mp = ra->mp; ps.xp = ra->xp; ps.intel = in; ps.w9e35 = ra->ce; ps.roster = ra->roster; ps.party_n = ra->party_n0;
    ps.karma = game->get_player()->get_karma(); ps.rcb = &rc;
    ps.dex = dx; ps.mpts = ra->mv; ps.level = lv; ps.timers = tm; ps.hit_actors = hits;
    ps.b6b3 = 0; ps.d17a1 = 0; ps.d2a48 = 0; ps.hour = game->get_clock()->get_hour(); ps.pcb = &pc;
    pc.ps = &ps; pc.minute = game->get_clock()->get_minute();
    std::vector<int> tdmg;
    s->dat06e6 = 1; s->move_flags = ra->mf; s->tile_damage = res_tile_damage; s->tile_damage_ctx = &tdmg;
    ResHazard rh = { this, s, -1, -1, 0, -1, -1, false, 0 };
    if(corpse >= 0)
    {
        Player *pl = game->get_player();
        const int slot = pl->u6_selected_slot();
        ps.d2c54 = pl->u6_aboard() ? ra->party_n0 : slot >= 0 ? slot : 0xFF;
        rc.leader = pl->u6_selected_num(); rc.swap = true;
        s->tile_damage = ResHazard::run; s->tile_damage_ctx = &rh;
        ps.hold_join = true;
        U6Resurrect::revive(ps, corpse);
        if(ps.held >= 0 && rh.hit < 0) { U6Resurrect::party_add(ps, ps.held); ps.held = -1; }  // (nothing between them)
    }
    else
        U6Resurrect::resurrect_party(ps);
    s->dat06e6 = 0; s->move_flags = NULL; s->tile_damage = NULL; s->tile_damage_ctx = NULL;
    res_b6b3 = ps.b6b3;                                  // plan 109i-42 §247: 1890C:69's last corpse (0: none found)
    ra->party_n = ps.party_n;
    b[0] = 0;
    if(rh.early)
        snprintf(b, sizeof(b), "resurrection: actor %d, alive, moved onto a damaging square by 0x1B112 (not translated)", rh.hit);
    else if(rh.shown >= 0 && !(rh.shown < 0x100 ? am->get_actor((uint8)rh.shown) != NULL : rec_obj[rh.shown] != NULL))
        snprintf(b, sizeof(b), "resurrection: the damaging record %d has no object", rh.shown);
    else if(rc.fail)
        snprintf(b, sizeof(b), "resurrection: a searched square is not loaded or holds a record without an object");
    else if(ps.complex)
        snprintf(b, sizeof(b), "resurrection: the list changes are not all translated (body parts / an actor record as a corpse)");
    else if(s->pred_fail || s->ub_events || s->uninit || s->hang)
    {
        snprintf(b, sizeof(b), "resurrection: undefined behaviour in the model");
        if(getenv("U6_OBJLIST_TRACE"))
        {
            std::string al;
            for(size_t i = 0; i < ps.acts.size() && al.size() < 200; i++) { char e[24]; snprintf(e, sizeof(e), " %d:%d", ps.acts[i].kind, ps.acts[i].r); al += e; }
            fprintf(stderr, "U6OBJLIST resurrection trial: pred_fail %d (last pred of %d) ub %d uninit %d hang %d; acts%s\n", s->pred_fail, s->last_pred, s->ub_events, s->uninit, s->hang, al.c_str());
        }
    }
    // plan 109 §438 (representation C): the held corpse records must come through as they were (word / flags / quantity /
    // position / next / list place) and no act may name them
    for(std::map<int, Obj *>::const_iterator ci = f4c_corpse.begin(); ci != f4c_corpse.end() && !b[0]; ++ci)
    {
        // plan 109 §457: the raised corpse itself (ps.c_corpse) - named only by its own delete (no give out of it)
        if(ci->first == ps.c_corpse)
        {
            int dels = 0, other = 0;
            for(size_t i = 0; i < ps.acts.size(); i++)
            {
                if(ps.acts[i].r == ci->first) { if(ps.acts[i].kind == U6Combat::ACT_DEL) dels++; else other++; }
                if(ps.acts[i].kind == U6Resurrect::ACT_GIVE && ps.acts[i].y == ci->first) other++;
            }
            if(dels != 1 || other || s->objw[ci->first] != 0)
                snprintf(b, sizeof(b), "free L: the party's resurrection raises from the corpse record %d of a contained member record in a shape not translated", ci->first);
            continue;
        }
        bool named = false;
        for(size_t i = 0; i < ps.acts.size(); i++) if(ps.acts[i].r == ci->first) named = true;
        if(named || !f4c_corpse_same(*m, *s, ci->first))
            snprintf(b, sizeof(b), "free L: the party's resurrection changes the corpse record %d of a contained member record (not translated)", ci->first);
    }
    // plan 109 §438: the member whose own record was the corpse - its delete is followed by its base word (else a stop)
    ra->offchain = -1;
    if(!b[0] && ps.actor_corpse >= 0)
    {
        bool del = false, word = false;
        for(size_t i = 0; i < ps.acts.size(); i++)
            if(ps.acts[i].r == ps.actor_corpse)
            {
                if(ps.acts[i].kind == U6Combat::ACT_DEL) del = true;
                else if(ps.acts[i].kind == U6Death::ACT_WORD && del) word = true;
            }
        bool give = false;                                // (codex) any give to / of that record: not this shape
        for(size_t i = 0; i < ps.acts.size(); i++)
            if(ps.acts[i].kind == U6Resurrect::ACT_GIVE && (ps.acts[i].r == ps.actor_corpse || ps.acts[i].y == ps.actor_corpse)) give = true;
        if(give || !del || !word || !ps.actor_corpse_deleted || ps.expected_pf != 1)
            snprintf(b, sizeof(b), "resurrection: actor %d's own record as its corpse in a shape not translated", ps.actor_corpse);
        else
            ra->offchain = ps.actor_corpse;
    }
    for(size_t i = 0; i < ps.acts.size() && !b[0]; i++)
    {
        const U6Combat::Act &a = ps.acts[i];
        if(a.r < 0x100)
        {
            if(!am->get_actor((uint8)a.r))
                snprintf(b, sizeof(b), "resurrection: act %d on actor %d without an actor", a.kind, a.r);
            continue;
        }
        if(a.r == ps.c_corpse && a.kind == U6Combat::ACT_DEL && f4c_corpse.count(a.r))
            continue;                                    // plan 109 §457: the held C corpse (no bound object)
        Obj *o = rec_obj[a.r];
        if(!o)
            { snprintf(b, sizeof(b), "resurrection: act %d on record %d without an object", a.kind, a.r); break; }
        if(a.kind == U6Resurrect::ACT_GIVE)
        {
            // the child is in the corpse in both lists (the original moves only the corpse's direct children)
            int par = m->parent(a.r);
            Obj *corpse = record_obj(par);
            if(!corpse && f4c_corpse.count(par)) corpse = f4c_corpse[par];   // (plan 109 §459: a held representation-C corpse)
            if(!corpse || o->get_container_obj() != corpse || (corpse->obj_n != 0x153 && corpse->obj_n != 0x162 && corpse->obj_n != 0x154 && corpse->obj_n != 0x155)
               || corpse->quality != (a.y & 0xFF))
                snprintf(b, sizeof(b), "resurrection: record %d is not in the nuvie corpse of actor %d", a.r, a.y);
        }
    }
    for(int i = 0; i < 0x100 && !b[0]; i++)
    {
        Actor *ac = am->get_actor((uint8)i);
        if(ac && ac->get_obj_n() != 0 && !ac->is_alive() && s->objw[i] != 0 && !(s->astat[i] & 0x10) && s->Z(i) == 0xF && i != ra->offchain)
            snprintf(b, sizeof(b), "resurrection: actor %d is alive on level 0xF (no corpse to stand on)", i);
    }
    if(b[0])
    {
        delete s; delete ra;
        stop(b);
        return false;
    }
    for(size_t i = 0; i < ps.acts.size(); i++)
        if(ps.acts[i].r < 0x100)
        {
            ra->touched[ps.acts[i].r] = 1;                 // raised (relocated / new word) or deleted
            if(ps.acts[i].kind == U6Death::ACT_WORD)
                ra->word_written[ps.acts[i].r] = 1;        // an explicit raw zero restoration is not an unused slot
        }
    *m = *s;
    delete s;
    if(getenv("U6_OBJLIST_TRACE"))
        for(size_t i = 0; i < tdmg.size(); i++)
            fprintf(stderr, "U6OBJLIST resurrection: tile damage 0x12F9B for actor %d (not applied)\n", tdmg[i]);
    const int offchain = ra->offchain;
    if(offchain >= 0)
        f4c_offchain.insert(offchain);               // plan 109 §438: before attack_apply's verify (alive, its record off the chain)
    res = ra;
    // [U6 orig] plan 109 §457: the raised C corpse - the original's delete left it linked with word 0: its held body object
    // goes now (not through the act list: it has no binding), the record joins the linked word-0 records (§448 / §455)
    Obj *c_body = NULL;                                  // (deleted after the gives took its things out: plan 109 §459)
    if(ps.c_corpse >= 0 && f4c_corpse.count(ps.c_corpse))
    {
        c_body = f4c_corpse[ps.c_corpse];
        f4c_corpse.erase(ps.c_corpse); f4c_corpse_sig.erase(ps.c_corpse);
        f4c_unlinked0.insert(ps.c_corpse);
        for(size_t i = 0; i < ps.acts.size(); i++)
            if(ps.acts[i].r == ps.c_corpse && ps.acts[i].kind == U6Combat::ACT_DEL) { ps.acts.erase(ps.acts.begin() + i); break; }
    }
    attack_apply(ps.acts, "resurrection", true);
    if(c_body)
    {
        if(c_body->container && c_body->container->start())
            { stop("resurrection: the held C corpse still holds things after the raise (not translated)"); return false; }
        txn_begin(U6OL_CLEANUP);
        if(c_body->get_container_obj() && c_body->get_container_obj()->container) c_body->get_container_obj()->container->remove(c_body);
        delete_obj(c_body);
        txn_end();
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST resurrection: raised from the C corpse %d - left linked with word 0 (flags %02x), its held body deleted\n", ps.c_corpse, m->flags[ps.c_corpse]);
    }
    res = NULL;
    if(!shadow && offchain >= 0)
        f4c_offchain.erase(offchain);
    if(shadow && offchain >= 0 && getenv("U6_OBJLIST_TRACE"))
    {
        Actor *oa = am->get_actor((uint8)offchain);
        bool linked = false;                         // reachable on the map chain from the head ds:BFDA
        for(int r = m->nxt[0x100], g = 0; r >= 0 && g <= U6ObjList::N; r = m->nxt[r], g++) if(r == offchain) linked = true;
        fprintf(stderr, "U6OBJLIST resurrection: member %d alive with its record off the map chain (its own corpse, 0x1AC65 / 0x1B38A): "
                "nuvie alive %d visible %d in party %d hp %d at %d,%d,%d; model word %04x status %02x flags %02x at %d,%d,%d linked %d free head %d\n",
                offchain, oa ? (int)oa->is_alive() : -1, oa ? (int)oa->is_visible() : -1, oa ? (int)party->contains_actor(oa) : -1, oa ? oa->get_hp() : -1,
                oa ? oa->get_x() : -1, oa ? oa->get_y() : -1, oa ? oa->get_z() : -1, m->objw[offchain], m->astat[offchain], m->flags[offchain],
                m->X(offchain), m->Y(offchain), m->Z(offchain), (int)linked, m->bdd8);
    }
    delete ra;
    // [U6 orig] plan 109i-42 §247: 0x1890C:69 left B6B3 = the last corpse it found (actor ids 0..223); none: unchanged
    if(shadow && res_b6b3 != 0)
        Game::get_game()->get_event()->u6_pick_rec = res_b6b3;
    if(corpse >= 0 && shadow)
        res_land(rh.passes, rh.shown, rh.hit, rh.kind, rh.rec, rh.tile, ps.held);
    return true;
}

/* [U6 orig] plan 112d: what 0x22B02 does on the square the raised actor was put on, after the commit: the record 0x1B112's
 * 0x12F9B picked is shown (0x13108), the landing's 0x12F9B -> 0x12CCD (0x1B578; HP is 1, so any damage kills again: a new
 * corpse, the roster has no slot for it), then 0x22CFC: 0x1EF66 looks at the status bit 0x80 alone and takes a member who
 * died again as well */
void U6ObjListBridge::res_land(int passes, int shown, int hit, int kind, int rec, int tile, int held)
{
    ActorManager *am = Game::get_game()->get_actor_manager();
    if(shown >= 0)
    {
        if(shown < 0x100) am->get_actor((uint8)shown)->u6_and_obj_flags(0xFD);
        else rec_obj[shown]->set_invisible(false);
    }
    if(hit < 0)
        return;
    const unsigned gen = model_generation;
    Actor *a = am->get_actor((uint8)hit);
    if(passes > 0) a->set_hit_flag(false);               // 0x1B589
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST resurrection: actor %d raised on a damaging square, tile %d record %d\n", hit, tile, rec);
    hazard_apply(a, kind, rec, tile);
    if(gen != model_generation)
        return;
    if(!a->is_alive()) a->set_hit_flag(false);           // 0x1AFFA's relocation to level 0xF clears it again
    // (a hit that stopped the shadow: the join follows all the same, on nuvie's side)
    Party *party = Game::get_game()->get_party();
    if(held < 0 || !(a->u6_status_byte() & 0x80) || Game::get_game()->get_player()->u6_aboard() || party->get_party_size() >= 8)
        return;
    party->u6_dead_kept_erase((uint8)held);
    if(!party->add_actor(a))
        return;
    a->u6_set_worktype_byte(1); a->u6_set_combat_mode_byte(3);
    if(!a->is_alive()) party->u6_dead_kept_insert((uint8)held);
    if(shadow) { m->astat[held] = a->u6_status_byte(); verify(); }
}

/* the actor values of 0x1890C on nuvie's actors (before verify): position and visibility of a raised actor, its word,
 * the status byte, the roster's object flags, HP / magic / experience / movement points / worktype / combat mode as
 * plain writes, the party members 0x1EF66 took back, the 16 game clock timers (ds:2C5C), the light */
void U6ObjListBridge::res_apply_actors()
{
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    Party *party = game->get_party();
    ResActors *ra = res;
    for(int i = 0; i < 0x100; i++)
    {
        Actor *ac = am->get_actor((uint8)i);
        if(!ac || ((ac->get_obj_n() == 0 || m->objw[i] == 0) && !ra->word_written[i]))
            continue;
        if(m->astat[i] != ra->st0[i])
            ac->u6_set_status_byte(m->astat[i]);
        if(ra->touched[i] && m->Z(i) != 0xF && (m->flags[i] & 0x18) == 0)
        {
            if(m->X(i) != ac->get_x() || m->Y(i) != ac->get_y() || m->Z(i) != ac->get_z() || !ac->is_visible())
            {
                ac->u6_place(m->X(i), m->Y(i), m->Z(i));      // the original's 0x1B26F, no step of nuvie's
                ac->show();
            }
        }
        if((ra->word_written[i] || (ra->touched[i] && m->Z(i) != 0xF && (m->flags[i] & 0x18) == 0))
           && m->objw[i] != u6_objw_actor(ac))
        {
            U6Actor *u = static_cast<U6Actor *>(ac);
            u->u6_set_type_keep_frame(m->objw[i] & 0x3FF);
            u->u6_take_frame(m->objw[i] >> 10);
        }
        if(ra->hp[i] != ra->hp0[i]) ac->set_hp(ra->hp[i]);
        if(ra->mp[i] != ra->mp0[i]) ac->set_magic(ra->mp[i]);
        if(ra->xp[2 * i] != ra->xp0[2 * i] || ra->xp[2 * i + 1] != ra->xp0[2 * i + 1]) ac->set_exp(ra->xp[2 * i] | (ra->xp[2 * i + 1] << 8));
        if(ra->mv[i] != ra->mv0[i]) ac->set_moves_left((sint8)ra->mv[i]);
        if(ra->wt[i] != ra->wt0[i]) ac->u6_set_worktype_byte(ra->wt[i]);
        if(ra->ce[i] != ra->ce0[i]) ac->u6_set_combat_mode_byte(ra->ce[i]);
        if(ra->mf[i] != ra->mf0[i]) static_cast<U6Actor *>(ac)->u6_set_move_flags(ra->mf[i]);
    }
    for(int k = 0; k < ra->party_n && k < 16 && !ra->single; k++) // 0x18A0F: the roster's object flags A0AB &= 0xB9
    {
        Actor *ac = am->get_actor(ra->roster[k]);
        if(ac) ac->u6_and_obj_flags(0xB9);                     // invisible 0x02, charmed 0x04, cursed 0x40
    }
    for(int k = ra->party_n0; k < ra->party_n && k < 16; k++) // 0x1EF66 appended in actor order
    {
        int i = ra->roster[k];
        Actor *ac = am->get_actor((uint8)i);
        if(!ac) continue;
        party->u6_dead_kept_erase((uint8)i);
        party->add_actor(ac);                                  // (set_in_party writes the worktype and the alignment; plan 109
                                                               // §377: as the model's 0x1EF66 - a dead copy in the roster too)
        ac->u6_set_worktype_byte(ra->wt[i]);
        ac->u6_set_combat_mode_byte(ra->ce[i]);               // plan 109 S8c: the model's 0x1EF66 combat mode (set_in_party's 3)
        ac->u6_set_status_byte(m->astat[i]);
    }
    for(int k = 0; k < 16 && !ra->single; k++)                 // ds:2C5C
        game->get_clock()->set_timer(k, 0);
    party->update_light_sources();
    game->get_map_window()->updateAmbience();
}

// ---- plan 104: the shadow list through a nuvie save ------------------------------------------------------------

namespace {
// records whose quantity word nuvie uses for its own bookkeeping (body parts: segment number / actor number)
bool u6ol_body_type(int w)
{
    int t = w & 0x3FF;
    return t == 0x19B || t == 0x1A9 || t == 0x19D || t > 0x1A9;
}
}

/* [U6 orig] 0x1C88A on model x: the window's blocks written out (0x1BD48 for the four surface slots, 0x1C473 for a
 * dungeon level), every temporary block made the save's (objblkXX.tmp -> objblkXX), the window state reset
 * (ds:06E8[4] / 06F0 / 06F2 = -1) and read again (0x1C636), the cell index rebuilt (0x1C38C); the save's ds:05DA-05DE
 * = -1 (0x14EE7) is the model's prev_cache. raw = the blocks as the save's files. */
bool U6ObjListBridge::save_sequence(U6ObjList::Mem &x, std::map<int, std::vector<U6ObjList::Rec8> > &raw, int lz, int ly, int lx)
{
    x.prev_cache[0] = x.prev_cache[1] = x.prev_cache[2] = -1;
    x.reader_cycle = 0; x.reader_oob = 0; x.reader_log.clear();           // plan 109 S7e 3a: this save's re-read only
    U6ObjList::save_window(x, raw, lz, ly, lx);
    return !(x.pred_fail || x.ub_events || x.uninit || x.hang || x.reader_cycle || x.merge_hang || x.inv_hang);
}

bool U6ObjListBridge::save_prepare(std::vector<std::vector<uint8> > &images, std::vector<uint8> &actor_area)
{
    if(!shadow)
        return false;
    // (plan 109 §473: a save with the ghost ship's hull written out keeps it in that block's file - the load's
    // vehicle_ship_parts keeps nuvie's hull objects waiting unbound)
    // (plan 109 §462: with the ghost record 0 the original's 0x14EDF is an ordinary save - record 0's tables as they are)
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    const char *why = NULL;
    Actor *avatar = am->get_actor(1);
    if(cmd_on || !txns.empty())
        why = "inside an operation";
    // [U6 orig] plan 109i-42 §215: 0x14EDF never looks at record 0's type - aboard with a party member selected (the
    // selector alias, §208) is saved the original way, and (plan 109 S4b(f)) so is the party inside record 0 of any word
    // (section 225's reused castle object); only actor 0 selected with the party not inside an on-map record 0 (the on-foot
    // runtime alias with T = 0) is - plan 109 S15b-2d-1: that alias is saved the original way too (0x14EDF looks at no T;
    // the roster goes into record 0 as with T a member, S15b-2c); only actor 0 selected with neither left
    else if(game->get_player()->u6_aboard() && game->get_player()->get_actor()->get_actor_num() == 0
            && !((game->get_party()->is_in_vehicle() || game->get_player()->u6_alias) && (m->flags[0] & 0x18) == 0))
        why = "the party is aboard but record 0 carries no vehicle";
    // [U6 orig] plan 109i-42 §221: 0x14EDF writes ds:9FAB as it is - an unselected dead Avatar (the poison of the turn
    // loop's 0x13305(1), 0x2AB7A:105, and a party member's turn next returns without 0x2A8DA, 0x2AB7A:123-137) is saved
    // with its dead bit, its record on 0xF and its corpse; the load's first 0x2AB7A -> 0x2A8DA raises him (init.lua
    // g_avatar_died). A selected Avatar's death is raised at once (0x2C2E5 -> 0x2A8DA); a death aboard is nuvie's old path
    else if(!avatar)
        why = "no Avatar";
    else if(!avatar->is_alive() && (game->get_player()->get_actor() == avatar || game->get_player()->u6_aboard()))
        why = "the Avatar is dead while selected or aboard (the resurrection follows the load on nuvie's old path)";
    else if(model_broken())
        why = "the model is broken";
    if(why)
    {
        if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST save: nuvie's own format (%s)\n", why);
        return false;
    }
    MapCoord ld = game->get_player()->get_actor()->get_location();
    int lz = m->level & 0xFFFF; // [U6 orig] 2C5A is a word; MapCoord.z is only the packed actor layer (§96)
    game->get_map_window()->u6_effect_centre(ld.x, ld.y); // [U6 orig] 0x1C926..0x1C933: the reload on the centre (plan 109i-41a-2)
    char b[200];
    b[0] = 0;
    // the payload from nuvie: words of actors and bound objects (sync_payload), counts / qualities of bound objects
    // (not of body parts), actor status bytes (with nuvie's alignment field) and object flags of the living actors;
    // the object flags of the records stay the model's (eggs 0x42, temporary 0x20, take 0x01 follow the original)
    sync_payload();
    for(int r = 0x100; r < U6ObjList::N; r++)
        if(rec_obj[r] && m->objw[r] != 0 && !u6ol_body_type(m->objw[r]))
            m->qty[r] = u6_qword(rec_obj[r]) & 0xFFFF;
    for(int i = 1; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(a && a->get_obj_n() != 0 && m->objw[i] != 0 && !u6ol_dead_proxy(*m,i,a))
        {
            m->astat[i] = a->u6_status_byte();
            // plan 109 §390 (F4c-1 A): such a record's flags byte is the block object's, not the hidden member's
            if(!f4c_contained.count(i))
                m->flags[i] = (m->flags[i] & 0x18) | (a->u6_obj_flags_byte() & ~0x18);
        }
    }
    // the written-out blocks: their records in the file images, the payload from the block's objects by ordinal
    std::map<int, std::vector<U6ObjList::Rec8> > raw = raw_blocks;
    for(int blk = 0; blk < 0x45 && !b[0]; blk++)
    {
        bool loaded = m->win_level == 0 ? (m->slots[0] == blk || m->slots[1] == blk || m->slots[2] == blk || m->slots[3] == blk)
                                        : (m->win_level > 0 && blk == m->win_level + 0x3F);
        if(loaded)
            continue;
        std::vector<U6ObjList::Rec8> *recs = m->tmp_flag[blk] ? &m->tmp_files[blk] : &raw[blk];
        std::vector<Obj *> &objs = blk_objs[blk];
        if(recs->size() != objs.size())
            { snprintf(b, sizeof(b), "save: block %d has %d records and %d objects", blk, (int)recs->size(), (int)objs.size()); break; }
        for(size_t k = 0; k < recs->size(); k++)
        {
            Obj *o = objs[k];
            U6ObjList::Rec8 &rc = (*recs)[k];
            if(!o && blk_noobj.count(std::make_pair(blk, (int)k)))
                continue;                                // (plan 109 §462: the model's written bytes, as the original's file)
            if(!o)
                { snprintf(b, sizeof(b), "save: block %d record %d has no object", blk, (int)k); break; }
            int w = u6_objw(o);
            rc.b[4] = w & 0xFF; rc.b[5] = (w >> 8) & 0xFF;
            if(!u6ol_body_type(w))
            {
                int q = u6_qword(o);
                rc.b[6] = q & 0xFF; rc.b[7] = (q >> 8) & 0xFF;
            }
        }
    }
    // [U6 orig] plan 107b: aboard (ds:2C54 == ds:8E50), 0x14EDF first puts the roster on the party's square
    std::vector<int> roster;
    bool aboard = game->get_player()->u6_aboard();       // ds:2C54 == ds:8E50 (plan 109i-42 §215)
    if(aboard)
        for(int i = 0; i < game->get_party()->get_party_size(); i++)
            roster.push_back(game->get_party()->get_actor(i)->get_actor_num());
    // the save on a copy first (nothing changed if it fails), then on the live model with the bindings
    if(!b[0])
    {
        U6ObjList::Mem *t = new U6ObjList::Mem(*m);
        t->f4e_model = true;                             // plan 109 §404: the re-read takes "record -1" as the original does
        t->m1_taken = 0; t->m1_parent_reads = 0;
        std::map<int, std::vector<U6ObjList::Rec8> > raw_t = raw;
        std::string w;
        if(aboard && !aboard_out(*t, roster, lz, ld.y, ld.x, false, w))
        {
            snprintf(b, sizeof(b), "%s", w.c_str());
            // plan 109 §402: the trial did not run - not a decided save (save_probe_run answered 0 here: with records cut
            // out a roster record's 0x1B26F finds no predecessor, which the original passes over; not translated)
            save_probe_fail = true;
        }
        else
        {
            t->writer_log.clear(); t->writer_unknown_o.clear();
            const bool seq = save_sequence(*t, raw_t, lz, ld.y, ld.x);
            // plan 109i-42 §265: the writer's parent searches that went past ordinal 0 (traced) - HANG: 0x1BB34 never ends
            for(size_t i = 0; i < t->writer_log.size() && getenv("U6_OBJLIST_TRACE"); i++)
            {
                const int v = t->writer_log[i].second;
                if(v > 0xBFF)                                   // a normal search ends at an ordinal of this block
                    fprintf(stderr, "U6OBJLIST writer search: record %d -> %s %d\n", t->writer_log[i].first,
                            v == 0x10000 ? "HANG" : v == 0x10001 ? "UNDECIDED" : "ordinal", v < 0x10000 ? (int)(sint16)v : 0);
            for(size_t i = 0; i < t->writer_unknown_o.size() && getenv("U6_OBJLIST_TRACE"); i++)
                fprintf(stderr, "U6OBJLIST writer search: unknown word at %04x\n", t->writer_unknown_o[i]);
            }
            // plan 109 S7e 3a: the re-read's parent words for those ordinals (0x1C17E-0x1C1B1)
            for(size_t i = 0; i + 4 < t->reader_log.size() && getenv("U6_OBJLIST_TRACE"); i += 5)
                fprintf(stderr, "U6OBJLIST reader: record %d ordinal %d at %04x -> %d (%s)\n", t->reader_log[i], t->reader_log[i + 1],
                        t->reader_log[i + 2], t->reader_log[i + 3], t->reader_log[i + 4] == 0 ? "parent" : t->reader_log[i + 4] == 1 ? "unknown" : "outside the records");
            if(t->reader_cycle && getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST reader: 0x1BE84 met a parent cycle / outside parent (%d)\n", t->reader_cycle);
            // plan 109 F4c: the re-read's allocations past the free-L junction (non-free kinds; the record's payload after it)
            for(size_t i = 0; i + 2 < t->alloc_log.size() && getenv("U6_OBJLIST_TRACE"); i += 3)
                if(t->alloc_log[i + 2] != 0)
                {
                    const int r = t->alloc_log[i + 1];
                    fprintf(stderr, "U6OBJLIST save trial allocation: ordinal %d record %d kind %d", t->alloc_log[i], r, t->alloc_log[i + 2]);
                    if(r >= 0 && r < U6ObjList::N)
                        fprintf(stderr, " (now flags %02x word %04x)", t->flags[r] & 0xFF, t->objw[r] & 0xFFFF);
                    fprintf(stderr, "\n");
                }
            if(t->free_link >= 0 && getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST save trial: merge_hang %d free_end %d free_collide %d\n", t->merge_hang, t->free_end, t->free_collide);
            if(!seq)
                snprintf(b, sizeof(b), "save: undefined behaviour in the model's write-out / reload");
            save_probe_hang = t->writer_hang != 0;            // §276
            save_probe_undecided = t->writer_undecided != 0;
            save_probe_cycle = t->reader_cycle != 0 || t->merge_hang != 0 || t->inv_hang != 0;
            save_probe_oob = t->reader_oob != 0;         // plan 109 §390: an outside parent among the reader's counts
            // plan 109 F4-2 (codex): where the original stops - 0x1BE84's parent walk (inside the merge) first, then the
            // merge 0x1C098, then 0x1BFE7 on a cycle the merge left
            save_probe_site = t->reader_cycle ? "0x1BE84" : t->merge_hang ? "0x1C098" : t->inv_hang ? "0x1BFE7" : "0x1BB34";   // plan 109 S7e 3c (free L F4-2: the re-read's merge never ends: the same disk)
            save_probe_fail = !seq;
            // plan 109 §403: the re-read reached the free chain's end (the original writes DS words not modelled) or read
            // other unmodelled memory before any hang - such a "hang" is not a determined one
            // plan 109 §404: record -1 is modelled on this copy (m1_taken); what stays unmodelled: any other end of the free
            // chain, a read through a parent word -1 (0x1BE84 / 0x1B1EE on ds:A0AA / 6825), and a save that FINISHES after
            // record -1 (0x14EDF then writes the worktype bytes through the overwritten far pointer ds:3544)
            const bool hung = t->writer_hang || t->reader_cycle || t->merge_hang || t->inv_hang;
            save_probe_undef = t->free_end != 0 || t->uninit != 0 || t->m1_parent_reads != 0 || (t->m1_taken != 0 && !hung);
            // plan 109 §406: the free chain's end alone (not the other unmodelled reads, which the S7e gates weigh
            // themselves) - no gate may take such a trial for a hang or for a decided save
            save_probe_f4e = t->free_end != 0 || t->m1_parent_reads != 0 || (t->m1_taken != 0 && !hung);
            if(t->m1_taken && getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST save trial: record -1 taken %d times (F4e: ds:A0AA %02x, 6825 %02x %02x %02x, 3546 %04x, 4EE2 %04x; BDD8 %d), reads through a parent -1: %d, free_end %d uninit %d - %s\n",
                        t->m1_taken, t->astat[0xFF], t->m1_pos[0], t->m1_pos[1], t->m1_pos[2], t->m1_objw & 0xFFFF, t->m1_qty & 0xFFFF, t->bdd8, t->m1_parent_reads, t->free_end, t->uninit,
                        save_probe_undef ? "not determined" : "a determined hang");
            if(aboard_passed)
            {
                // plan 109 §403: the copy's result with the cut roster records passed over - a hang is the original's; a save
                // the original finishes needs the live side (the roster's way back 0x1B59D, the cut map objects): not yet
                if(getenv("U6_OBJLIST_TRACE"))
                    fprintf(stderr, "U6OBJLIST save trial: %d cut roster records passed over (0x14EDF does not test 0x1B26F); writer hang %d undecided %d, reader cycle %d merge %d inv %d unknown %d - %s\n",
                            aboard_passed, t->writer_hang, t->writer_undecided, t->reader_cycle, t->merge_hang, t->inv_hang, t->reader_unknown,
                            save_probe_undef ? "unmodelled memory first" : (t->writer_hang || t->reader_cycle || t->merge_hang || t->inv_hang) ? "the original hangs" : !seq ? "not determined" : "the original finishes this save");
                if(!t->writer_hang && !t->reader_cycle && !t->merge_hang && !t->inv_hang) save_probe_fail = true;
            }
            // plan 109 S7e S3: the re-read's parent cycle alone - the original has written the new OBJBLK files by then
            // (1C88A's rename) and never returns from 0x1BE84: the trial's block files are what its disk holds
            s3_images.clear();
            if((t->reader_cycle || t->merge_hang || t->inv_hang) && !t->writer_hang && !t->writer_undecided && !t->reader_unknown && !t->reader_outside)
            {
                s3_images.assign(0x45, std::vector<uint8>());
                for(int blk = 0; blk < 0x45; blk++)
                {
                    std::vector<U6ObjList::Rec8> &recs = raw_t[blk];
                    std::vector<uint8> &im = s3_images[blk];
                    im.push_back(recs.size() & 0xFF); im.push_back((recs.size() >> 8) & 0xFF);
                    for(size_t k = 0; k < recs.size(); k++)
                        im.insert(im.end(), recs[k].b, recs[k].b + 8);
                }
            }
            // plan 109 §410: a trial that took record -1 and finishes, with nothing else unmodelled - what the original's
            // disk holds after it: these block images, OBJLIST with the re-read's actor records and, at 0x11F1, the 0x100
            // bytes at <that word>:0008
            f4e_ready = false;
            if(seq && t->m1_taken && !hung && !t->free_end && !t->uninit && !t->m1_parent_reads && !t->writer_undecided
               && !t->reader_unknown && !t->reader_outside && !t->pred_fail && !t->ub_events)
            {
                f4e_images.assign(0x45, std::vector<uint8>());
                for(int blk = 0; blk < 0x45; blk++)
                {
                    std::vector<U6ObjList::Rec8> &recs = raw_t[blk];
                    std::vector<uint8> &im = f4e_images[blk];
                    im.push_back(recs.size() & 0xFF); im.push_back((recs.size() >> 8) & 0xFF);
                    for(size_t k = 0; k < recs.size(); k++)
                        im.insert(im.end(), recs[k].b, recs[k].b + 8);
                }
                f4e_area.assign(0x900, 0);
                for(int i = 0; i < 0x100; i++)
                {
                    f4e_area[i] = t->flags[i];
                    f4e_area[0x100 + 3 * i] = t->pos[3 * i]; f4e_area[0x101 + 3 * i] = t->pos[3 * i + 1]; f4e_area[0x102 + 3 * i] = t->pos[3 * i + 2];
                    f4e_area[0x400 + 2 * i] = t->objw[i] & 0xFF; f4e_area[0x401 + 2 * i] = t->objw[i] >> 8;
                    f4e_area[0x600 + 2 * i] = t->qty[i] & 0xFF; f4e_area[0x601 + 2 * i] = t->qty[i] >> 8;
                    f4e_area[0x800 + i] = t->astat[i];
                }
                f4e_w = t->m1_objw & 0xFFFF;
                f4e_ds_image(*t, f4e_ds, f4e_ds_known);  // plan 109 §427
                f4e_win_image(*t, f4e_win, f4e_win_known);  // plan 109 §436
                f4e_ready = true;
            }
        }
        delete t;
        if(save_probe) { save_probe = false; return false; } // §276: the trial only (the save is not done here)
    }
    if(b[0])
    {
        if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST save: nuvie's own format (%s)\n", b);
        return false;
    }
    raw_blocks = raw;
    m->events.clear();
    if(aboard)
    {
        std::string w;
        aboard_out(*m, roster, lz, ld.y, ld.x, true, w);
        aboard_roster = roster;
        aboard_pending = true;                             // back into record 0 after the save's update 0x1838C
    }
    save_sequence(*m, raw_blocks, lz, ld.y, ld.x);
    bind_events();                                         // 'U' (ordinals of the written-out blocks) then 'L'
    if(!shadow)
        return false;                                     // (a binding failed: the shadow stopped)
    std::vector<char> live_now(U6ObjList::N, 0);          // plan 109 S7e restore: free records keep stale payload (0x1CFDD)
    { std::vector<int> ch; m->chain(ch); for(size_t q = 0; q < ch.size(); q++) if(ch[q] >= 0 && ch[q] < U6ObjList::N) live_now[ch[q]] = 1; }
    for(int r = 0x100; r < U6ObjList::N; r++)
        if(live_now[r] && m->objw[r] != 0 && !rec_obj[r] && (m->flags[r] & 0x18) == 0 && m->Z(r) == lz)
        {
            // (a resident record of the reloaded window without its object)
            snprintf(b, sizeof(b), "save: record %d (type %x) at %d,%d,%d has no object after the reload", r, m->objw[r] & 0x3FF, m->X(r), m->Y(r), m->Z(r));
            stop(b);
            return false;
        }
    images.assign(0x45, std::vector<uint8>());
    for(int blk = 0; blk < 0x45; blk++)
    {
        std::vector<U6ObjList::Rec8> &recs = raw_blocks[blk];
        std::vector<uint8> &im = images[blk];
        im.push_back(recs.size() & 0xFF); im.push_back((recs.size() >> 8) & 0xFF);
        for(size_t k = 0; k < recs.size(); k++)
            im.insert(im.end(), recs[k].b, recs[k].b + 8);
    }
    actor_area.assign(0x900, 0);
    for(int i = 0; i < 0x100; i++)
    {
        actor_area[i] = m->flags[i];
        actor_area[0x100 + 3 * i] = m->pos[3 * i]; actor_area[0x101 + 3 * i] = m->pos[3 * i + 1]; actor_area[0x102 + 3 * i] = m->pos[3 * i + 2];
        actor_area[0x400 + 2 * i] = m->objw[i] & 0xFF; actor_area[0x401 + 2 * i] = m->objw[i] >> 8;
        actor_area[0x600 + 2 * i] = m->qty[i] & 0xFF; actor_area[0x601 + 2 * i] = m->qty[i] >> 8;
        actor_area[0x800 + i] = m->astat[i];
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST save: original images written (leader %d,%d,%d, slots %d %d %d %d)\n", ld.x, ld.y, lz, m->slots[0], m->slots[1], m->slots[2], m->slots[3]);
    verify();
    return shadow;
}

// ---- plan 105: the lever 0x33B09 and the switch 0x33D02 --------------------------------------------------------

int U6ObjListBridge::use_switch(Obj *obj, bool lever)
{
    if(!shadow)
        return -1;
    if(cmd_on)
        { stop("lever / switch: inside another command"); return -1; }
    int r = obj_record(obj);
    if(r < 0)
        { stop("lever / switch: the object has no record"); return -1; }
    sync_payload();
    // tried on a copy: a refused case changes nothing
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Switch::State ts;
    ts.m = t; ts.flags2 = &tf[0x800]; ts.basetile = &basetile[0];
    U6Switch::use(ts, r, lever, t->level);
    const char *why = NULL;
    char b[200];
    if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "lever / switch: undefined behaviour in the model";
    else if(ts.complex)
        why = "lever / switch: a barrier to delete holds other records";
    for(size_t i = 0; i < ts.acts.size() && !why; i++)
        if(ts.acts[i].kind != U6Combat::ACT_CREATE && !rec_obj[ts.acts[i].r])
        {
            snprintf(b, sizeof(b), "lever / switch: record %d has no object", ts.acts[i].r);
            why = b;
        }
    delete t;
    if(why)
        { stop(why); return -1; }
    U6Switch::State s;
    s.m = m; s.flags2 = &tf[0x800]; s.basetile = &basetile[0];
    int result = U6Switch::use(s, r, lever, m->level);
    attack_apply(s.acts, lever ? "lever" : "switch");
    if(s.a0aa_clear && shadow)
    {
        // [U6 orig] plan 109i-40d2c: flags[-1] &= 0xDF is actor 0xFF's status byte (its alignment's low bit)
        Actor *a255 = Game::get_game()->get_actor_manager()->get_actor(0xFF);
        a255->u6_set_status_byte(a255->u6_status_byte() & 0xDF);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST %s: the pool is empty - no barrier, actor 0xFF status %x\n", lever ? "lever" : "switch", a255->u6_status_byte());
    }
    return result;
}

// ---- plan 105: the search 0x30031 ------------------------------------------------------------------------------

/* [U6 orig] 0x30031 up to its children loop (plan 109i-11): the same entry checks as before; A = the selected roster
 * actor and its X / Y are captured (0x30041-0x30077). The secret door's frame is applied by search_door after the
 * engine printed "a secret door"; a container's children are taken one by one by search_step. */
int U6ObjListBridge::search_begin(Obj *target, int x, int y, bool *door)
{
    *door = false;
    srch_on = false;
    srch_raised = false;
    srch_dead = false;
    srch_door_acts.clear();
    if(!shadow)
        return -1;
    if(cmd_on)
        { stop("search: inside another command"); return -1; }
    int r = obj_record(target);
    if(r < 0)
        { stop("search: the object has no record"); return -1; }
    Actor *la = Game::get_game()->get_player()->get_actor();
    int l = la ? la->get_actor_num() : -1;
    // [U6 orig] plan 109i-42 §217: in the selector alias roster[2C54] is inside record 0 - 0x30041-0x30077 capture its
    // location bytes (0, Y & 0x3C0) and the distance test rejects the square: nothing is searched
    const bool contained = selected_in_record0(la);
    if(l < 0 || (!contained && (m->X(l) != la->get_x() || m->Y(l) != la->get_y() || m->Z(l) != la->get_z()))
       || m->Z(l) != m->level)
        { stop("search: the selected actor is not where the model has its record"); return -1; }
    if(tf.size() < 0x1C00)
        { stop("search: no flags3 table"); return -1; }
    sync_payload();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST search input: record %d word %x flags %x child %d selected %d at %d,%d square %u,%u\n",
                r,m->objw[r],m->flags[r],m->first_child(r),l,m->X(l),m->Y(l),x & 0xFFFF,y & 0xFFFF);
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Search::State ts;
    ts.m = t; ts.flags1 = &tf[0]; ts.flags2 = &tf[0x800]; ts.flags3 = &tf[0x1400]; ts.basetile = &basetile[0]; ts.leader = l;
    int lx, ly;
    int rr = U6Search::begin(ts, y, x, r, t->level, &lx, &ly);
    bool bad = ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang;
    delete t;
    if(bad)
        { stop("search: undefined behaviour in the model (no record under an ignored tile)"); return -1; }
    U6Search::State s;
    s.m = m; s.flags1 = &tf[0]; s.flags2 = &tf[0x800]; s.flags3 = &tf[0x1400]; s.basetile = &basetile[0]; s.leader = l;
    if(contained)
    {
        U6Search::State c;                               // a copy decides whether the hidden member would search at all
        U6ObjList::Mem *ct = new U6ObjList::Mem(*m);
        c.m = ct; c.flags1 = &tf[0]; c.flags2 = &tf[0x800]; c.flags3 = &tf[0x1400]; c.basetile = &basetile[0]; c.leader = l;
        int cr = U6Search::begin(c, y, x, r, ct->level, &lx, &ly);
        bool searched = c.searched;
        delete ct;
        if(searched || cr >= 0)
            { stop("search: the selector alias's hidden member searches next to its location bytes - its re-placement is not mirrored"); return -1; }
    }
    rr = U6Search::begin(s, y, x, r, m->level, &lx, &ly);
    *door = s.secret_door;
    srch_door_acts = s.acts;                             // the door's word (the live model has it already)
    if(rr >= 0)
    {
        srch_r = rr; srch_l = l; srch_lx = lx; srch_ly = ly; srch_gen = model_generation; srch_on = true;
    }
    return s.searched ? 1 : 0;
}

/* [U6 orig] 0x30120-0x30137: the door's frame, 0x18F86, 0x12C6C (the engine printed "a secret door" before) */
bool U6ObjListBridge::search_door()
{
    if(srch_door_acts.empty() || !shadow)
        return false;
    attack_apply(srch_door_acts, "search door");
    srch_door_acts.clear();
    return shadow && search_effects();
}

/* [U6 orig] 0x12F9B(a) (plan 109i-11): not for the vehicle types 0x1A7 / 0x19E / 0x19F / 0x19C, a known type with flag
 * 0x100 (flying), movement flag 8, another level or outside the 40-square cache window round the current centre; then
 * the damaging terrain tile (flags1 & 8) first, else the first record over a's square in the original order (0x19C1A /
 * 0x199FF) other than a whose tile damages. */
int U6ObjListBridge::search_hazard(int a, int *rec, int *tile, int word)
{
    *rec = -1; *tile = -1;
    int type = (word >= 0 ? word : m->objw[a]) & 0x3FF;
    if(type == 0x1A7 || type == 0x19E || type == 0x19F || type == 0x19C)
        return 0;
    int ti = U6CanMoveTo::type_index((uint16_t)type);
    if(ti >= 0 && (U6CanMoveTo::type_flags(ti) & 0x100))
        return 0;
    Actor *ac = Game::get_game()->get_actor_manager()->get_actor((uint8)a);
    if(!ac || ac->is_hit() || m->Z(a) != m->level)
        return 0;
    uint16 cx, cy;
    Game::get_game()->get_map_window()->u6_effect_centre(cx, cy);
    int mask = m->level == 0 ? 0x3FF : 0xFF;
    if(((m->X(a) - ((cx - 0x10) & 0x3F8)) & mask) >= 0x28 || ((m->Y(a) - ((cy - 0x10) & 0x3F8)) & mask) >= 0x28)
        return 0;
    int z = m->Z(a), y = m->Y(a), x = m->X(a);
    int tt = terrain_tile(*m, z, y, x);
    if(tt >= 0 && tt < 0x800 && (tf[tt] & 8))
        { *tile = tt; return 1; }
    for(int o = m->first_at(z, y, x, &tf[0x800], &basetile[0]); o >= 0; o = m->next_at())
    {
        if(o == a)
            continue;
        int t = basetile[m->objw[o] & 0x3FF] + (m->objw[o] >> 10);
        if(t >= 0 && t < 0x800 && (tf[t] & 8))
            { *rec = o; *tile = t; return 2; }
    }
    return 0;
}

/* [U6 orig] plan 109i-42 §114-j: the egg hatch's placement 0x2B2CC -> 0x1B26F -> 0x12F9B -> 0x12CCD, decided on the
 * destination before nuvie's move (and its Lua): 0x12F9B's gates as search_hazard (type, type flag 0x100, level, the
 * centre's 40x40 window; the relocation clears MF8), the terrain tile first (no record tile can be 2-5: basetile <= 5 only
 * for type 0 and the unused types 691..1023); 0x12CCD skips status 0x10, and its swamp case (tiles 2-5) calls
 * 0x19FA2(-1, 0x1C, a), which rewrites the embryo iterator ds:06FB/06FD when a has a first child (0x19D00's test) */
bool U6ObjListBridge::egg_place_swamp(int a, int z, int y, int x)
{
    if(!shadow || a < 0 || a >= 0x100 || z != m->level)
        return false;
    int type = m->objw[a] & 0x3FF;
    if(type == 0x1A7 || type == 0x19E || type == 0x19F || type == 0x19C)
        return false;
    int ti = U6CanMoveTo::type_index((uint16_t)type);
    if(ti >= 0 && (U6CanMoveTo::type_flags(ti) & 0x100))
        return false;
    uint16 cx, cy;
    Game::get_game()->get_map_window()->u6_effect_centre(cx, cy);
    int mask = m->level == 0 ? 0x3FF : 0xFF;
    if(((x - ((cx - 0x10) & 0x3F8)) & mask) >= 0x28 || ((y - ((cy - 0x10) & 0x3F8)) & mask) >= 0x28)
        return false;
    int tt = terrain_tile(*m, z, y, x);
    if(tt < 2 || tt > 5 || !(tf[tt] & 8) || (m->astat[a] & 0x10))
        return false;
    int c = m->first_child(a);
    if(c < 0)
        return false;                                     // 0x19FA2 returns at once, the iterator stays
    // readied swamp boots: 0x19EF7 leaves 06FB after them and 0x366B0 goes on with a's remaining children as embryos
    for(int r = c; r >= 0 && (m->flags[r] & 0x18); r = m->nxt[r])
        if((m->flags[r] & 0x18) == 0x18 && m->parent(r) == a && (m->objw[r] & 0x3FF) == 0x1C)
            { stop("egg: a placed monster wears swamp boots on swamp (the original hatches its remaining children; not translated)"); return false; }
    return true;
}

/* [U6 orig] 0x13108 / 0x12CCD (plans 109i-11 / 109i-13): the record 0x12F9B picked is shown (flags &= 0xFD - an actor's
 * object flags too, the original does not tell them apart), then the tile's effect on a. False: refused / stopped. */
bool U6ObjListBridge::hazard_apply(Actor *a, int k, int rec, int tile)
{
    if(k == 2)
    {
        if(rec < 0x100)
        {
            Actor *h = Game::get_game()->get_actor_manager()->get_actor((uint8)rec);
            if(!h)
                { stop("0x12F9B: the damaging actor record has no actor"); return false; }
            h->u6_and_obj_flags(0xFD);
        }
        else if(!rec_obj[rec])
            { stop("0x12F9B: the damaging record has no object"); return false; }
        else
            rec_obj[rec]->set_invisible(false);
        m->flags[rec] &= 0xFD;
    }
    unsigned gen = model_generation;
    if(!Game::get_game()->get_script()->call_actor_tile_dmg(a, (uint16)tile))
        return false;                                     // a refused hit (its own path decides about the shadow)
    return shadow && gen == model_generation;
}

/* [U6 orig] 0x1B578 -> 0x12F9B after an actor's ordinary relocation (plan 109i-13), for the actor actor_moved has just
 * relocated on its main path; nuvie's U6Actor::move cleared the movement flag 8 before. */
bool U6ObjListBridge::step_hazard(Actor *a, bool player_step)
{
    int id = a->get_actor_num();
    if(!shadow || moved_step != id)
        return shadow;
    moved_step = -1;
    int rec, tile;
    // [U6 orig] mounting (plan 109i-18): 0x34AC1 relocates the rider before 0x34AEC gives it the word 0x1AF - the model
    // has done the whole mount, so the type test reads the rider's word from before it
    int k = search_hazard(id, &rec, &tile, hm_rider == a && hm_word0 >= 0 ? hm_word0 : -1);
    if(!k)
        return true;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST step hazard: actor %d tile %d record %d\n", id, tile, rec);
    // [U6 orig] plan 109i-42 §231: the player's own step (0x2787E:151 0x1B26F, nuvie ACTOR_U6_RELOCATE) - a selected
    // [U6 orig] Avatar killed here is raised inside the hit (0x2C2E5:186 -> 0x2A8DA -> 0x2A86A -> 0x1890C); 0x2787E's
    // [U6 orig] facing 0x263D4 (163) and formation 0x26F03 (167) then run on him at the castle. Lua's actor_hit takes the
    // [U6 orig] mark (u6_gather_avatar_death) only in its selected-victim death branch
    const bool may_raise = player_step && arm_avatar_raise(a);
    bool ok = hazard_apply(a, k, rec, tile);
    if(avatar_raise_taken(may_raise) && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST step hazard: the Avatar raised inside the hit, now at %d,%d,%d\n", a->get_x(), a->get_y(), a->get_z());
    return ok;
}

/* plan 112c: 0x12F9B's selection for actor r on the trial copy s (its own flag 8 is clear by then: 0x1B589) */
int U6ObjListBridge::hazard_on(U6ObjList::Mem *s, int r, int *rec, int *tile)
{
    Actor *ac = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
    const bool was = ac && ac->is_hit();
    if(was) ac->set_hit_flag(false);
    U6ObjList::Mem *live = m;
    m = s;
    const int k = search_hazard(r, rec, tile);
    m = live;
    if(was) ac->set_hit_flag(true);
    return k;
}

void U6ObjListBridge::sync_qty(int t)
{
    for(int r = 0x100; r < U6ObjList::N; r++)
        if(rec_obj[r] && rec_obj[r]->obj_n == t && destroyed_bound.find(rec_obj[r]) == destroyed_bound.end())
            m->qty[r] = u6_qword(rec_obj[r]) & 0xFFFF;
}

bool U6ObjListBridge::resurrect_corpse(Obj *body)
{
    if(!shadow || !body) return false;
    if(!cmd_on && txns.empty()) sync_payload();
    const int r = shadow ? obj_record(body) : -1;
    if(!shadow) return false;
    if(r < 0) { stop("resurrection: the corpse has no record"); return false; }
    sync_qty(body->obj_n);
    return resurrect_party(r);
}

/* [U6 orig] plan 112c: 0x2071C - the first 0x153 after the owner's record in the whole chain (no held-flag test), 0x22B02 */
int U6ObjListBridge::converse_resurrect(Actor *owner)
{
    if(!shadow) return 0;
    if(cmd_on || !txns.empty()) { stop("converse RESURRECT: inside another operation"); return -1; }
    sync_payload();
    if(!shadow) return -1;
    sync_qty(0x153);
    int r = m->nxt[owner->get_actor_num()];
    for(int guard = 0; r >= 0 && (m->objw[r] & 0x3FF) != 0x153; r = m->nxt[r])
        if(++guard > U6ObjList::N) { stop("converse RESURRECT: the chain does not end"); return -1; }
    if(r < 0) { stop("converse RESURRECT: no corpse after the owner (record -1: not translated)"); return -1; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST converse RESURRECT: owner %d corpse %d quality %d\n", owner->get_actor_num(), r, (m->qty[r] >> 8) & 0xFF);
    return resurrect_party(r) ? 1 : -1;                  // (1 also when the apply stopped: the corpse is used)
}

/* [U6 orig] plan 112d: 0x25463-0x2547D - 0x1AC65 for every record 0..254 but 1 and 5: no death, the record goes (its body
 * records with it, its things onto its square, word 0, the head of the actor free chain; status, HP, worktype and position
 * bytes stay), a dead actor's on level 0xF as well; a ship 0x19C is refused by 0x1AC65 itself. A free record (word 0)
 * finds no predecessor (0x1AB25 -1) and changes nothing. False: refused before anything changed, or stopped on the way (a
 * named stop; the caller goes on the old way with those left). */
bool U6ObjListBridge::armageddon()
{
    if(!shadow) return false;
    door_flush();
    if(!shadow) return false;
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    char b[200];
    if(cmd_on || !txns.empty() || !m->events.empty()) { stop("armageddon: inside another operation"); return false; }
    // (aboard - only the staff casts there, 0x141E1 - is a bridge limit; another member selected: u6_party_one, plan 112e E2)
    if(game->get_player()->u6_aboard() || game->get_party()->is_in_vehicle())
        { stop("armageddon: aboard (not translated)"); return false; }
    if(!f4c_actors.empty() || !f4c_contained.empty() || !f4c_corpse.empty() || !f4c_slime.empty() || !f4c_unlinked0.empty() || !f4c_offchain.empty() || !m->dropped.empty())
        { stop("armageddon: free L records (not translated)"); return false; }
    sync_payload();
    if(!shadow) return false;
    for(int r = 0x100; r < U6ObjList::N; r++)
        if(rec_obj[r] && !u6ol_body_type(m->objw[r])) m->qty[r] = u6_qword(rec_obj[r]) & 0xFFFF;
    uint8 hp[0x100], wt[0x100], mf[0x100], bo[0x200];
    for(int i = 0; i < 0x100; i++)
    {
        Actor *ac = am->get_actor((uint8)i);
        hp[i] = ac->get_hp(); wt[i] = ac->get_worktype(); mf[i] = ac->get_movement_flags();
        const uint16 w = ac->get_u6_saved_word(); bo[2 * i] = w & 0xFF; bo[2 * i + 1] = w >> 8;
        m->astat[i] = ac->u6_status_byte();
    }
    uint16 cx, cy; game->get_map_window()->u6_effect_centre(cx, cy);
    m->ctr_x = cx; m->ctr_y = cy;
    InventoryView *iv = game->get_view_manager()->get_inventory_view();
    const bool shown = iv && game->get_view_manager()->get_current_view() == (View *)iv;
    const int slot = shown ? iv->get_party_member_num() : 0;
    bool redraw = false;
    // pass 0 on one copy: any refusal comes before the first change; pass 1 record by record on nuvie too
    std::unique_ptr<U6ObjList::Mem> dry(new U6ObjList::Mem(*m));
    const unsigned gen = model_generation;
    int gone = 0, amulet = 0xFF, before = 0;
    for(int pass = 0; pass < 2; pass++)
        for(int r = 0; r < 0xFF; r++)
        {
            if(r == 1 || r == 5) continue;
            U6ObjList::Mem &base = pass ? *m : *dry;
            const int w = base.objw[r], t = w & 0x3FF;
            if(w != 0 && t == 0x19C) continue;           // 0x1ACAB
            // [U6 orig] plan 112e E3: 0x1B26F refuses the amulet of submission (0x4C) - 0x1AC65's loop takes the same child for
            // ever, the records before r deleted (and r's things before the amulet on the square: nothing reads them any more)
            if(!pass && w != 0)
                for(int c = base.nxt[r], g = 0; c >= 0 && g < U6ObjList::N && amulet == 0xFF && (base.flags[c] & 0x18) && base.is_desc(r, c); c = base.nxt[c], g++)
                {   // (0x1ADAF's children, the readied ones too; one inside a bag goes with the bag)
                    if(base.parent(c) != r) continue;
                    if((base.objw[c] & 0x3FF) == 0x4C) amulet = r;
                    else before++;
                }
            if(!pass && amulet != 0xFF) break;
            if(!pass) before = 0;
            if(r == amulet)
            {
                fprintf(stderr, "U6OBJLIST armageddon: actor %d holds an amulet of submission behind %d things, %d records deleted before it, party %d\n",
                        r, before, gone, (int)game->get_party()->get_party_size());
                u6_hang("armageddon", "0x1AC65");
            }
            std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(base));
            trial->move_flags = mf; trial->tile_damage = NULL; trial->tile_damage_ctx = NULL;
            trial->dat04b3 = slot; trial->dat04c0 = shown ? 0x92 : 0; trial->dat033a = 0;
            const int pf = trial->pred_fail, kept = trial->pred_miss_kept, fn = trial->actor_free_n;
            U6Death::State s; s.m = trial.get(); s.base_obj = bo; s.hp = hp; s.wt = wt; s.move_flags = mf;
            s.z = trial->level; s.cx = cx; s.cy = cy; s.d2a48 = screen_exchange;
            U6Death::del_actor_listed(s, r);
            if(w == 0)
            {
                bool plain = trial->pred_fail == pf + 1 && trial->actor_free_n == fn && s.bodies.empty() && !s.complex;
                for(size_t i = 0; i < s.acts.size(); i++) if(s.acts[i].r != r) plain = false;
                if(!plain) { snprintf(b, sizeof(b), "armageddon: the empty record %d is not a plain free one (not translated)", r); stop(b); return false; }
                trial->pred_fail = pf; trial->pred_miss_kept = kept; trial->events = base.events;
            }
            if(trial->pred_fail != base.pred_fail || trial->uninit != base.uninit || trial->hang != base.hang || trial->ub_events != base.ub_events || s.complex)
                { snprintf(b, sizeof(b), "armageddon: the deletion of record %d is not defined / not listed (pred %d complex %d)", r, trial->pred_fail, (int)s.complex); stop(b); return false; }
            if(trial->dat033a) redraw = true;
            trial->dat04b3 = m->dat04b3; trial->dat04c0 = m->dat04c0; trial->dat033a = m->dat033a;
            if(!pass) { trial->events = m->events; *dry = *trial; continue; }
            // the things keep their record's take / temporary bits on the ground (0x1B26F: flags & 0xE7); nuvie's inventory sets
            // its own on what is held
            if(w != 0)
                for(int c = m->nxt[r], g = 0; c >= 0 && g < U6ObjList::N && (m->flags[c] & 0x18) && m->is_desc(r, c); c = m->nxt[c], g++)
                    if(rec_obj[c]) rec_obj[c]->status = (rec_obj[c]->status & ~(OBJ_STATUS_OK_TO_TAKE | OBJ_STATUS_TEMPORARY)) | (m->flags[c] & 0x21);
            std::set<int> push; std::set<Obj *> detach;
            if(w != 0 && !sleep_prepare(*trial, s, r, push, detach, true)) return false;
            // (the last reader of the copy: its hooks are not the live model's)
            trial->move_flags = m->move_flags; trial->tile_damage = m->tile_damage; trial->tile_damage_ctx = m->tile_damage_ctx;
            *m = *trial;
            if(w == 0) continue;
            for(std::set<Obj *>::iterator i = detach.begin(); i != detach.end(); ++i)
            {
                for(int n = 0; n < 0x100; n++)               // (E6: the owner may be another actor)
                    if(std::list<Obj *> *parts = am->get_actor((uint8)n)->get_surrounding_obj_list()) parts->remove(*i);
                (*i)->set_actor_obj(false);
            }
            attack_apply(s.acts, "armageddon", false, true, &push);
            if(!shadow || gen != model_generation) return false;
            gone++;
        }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST armageddon: %d records deleted, free chain %d head %d, redraw %d\n", gone, m->actor_free_n, m->actor_free, (int)redraw);
    if(redraw) game->get_view_manager()->u6_set_033a();  // 0x1AC7D-0x1AC9A
    m->ghost_ok = true;                                  // plan 112e: the schedule goes on with the deleted records
    return true;
}

int U6ObjListBridge::converse_holder(Actor *member, int t, int q)
{
    if(!shadow) return -1;
    if(!cmd_on && txns.empty()) sync_payload();
    if(!shadow) return -1;
    if(q != 0) sync_qty(t);
    return m->find_desc(member->get_actor_num(), t, q) >= 0;
}

bool U6ObjListBridge::arm_avatar_raise(Actor *a)
{
    Player *pl = Game::get_game()->get_player();
    if(!a || a->get_actor_num() != 1 || !pl || pl->get_actor() != a || !a->is_alive() || gather_avatar != 0)
        return false;
    gather_avatar = 1;
    return true;
}

/* [U6 orig] 0x34C80 (plan 109i-19): the new horse is put on its square by 0x1B26F (0x34DCE), whose end 0x1B578 clears
 * its movement flag 8 and runs 0x12F9B - unless ds:06E6 is 0 (the resurrection's gathering, 0x18668 -> 0x183DB). Run
 * after horse_dismount_end. The square passed 0x25D7F with ds:17B4 = 0 (danger not avoided, plan 109i-42 §114-k), so the
 * square itself can be damaging; inside another operation (a sleep or death dismount) such a hazard is not translated
 * (typed stop). */
bool U6ObjListBridge::dismount_hazard(Actor *horse)
{
    if(!shadow)
        return false;
    if(step_damage_suppressed())
        return true;
    bool busy = cmd_on || !txns.empty();
    if(!busy)
        sync_payload();
    horse->set_hit_flag(false);                          // 0x1B589
    int id = horse->get_actor_num(), rec, tile;
    int k = search_hazard(id, &rec, &tile);
    if(!k)
        return true;
    if(busy)
        { stop("dismount hazard: the new horse's square is damaging inside another operation (not translated)"); return false; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST dismount hazard: actor %d tile %d record %d\n", id, tile, rec);
    return hazard_apply(horse, k, rec, tile);
}

/* [U6 orig] 0x13305 (plan 109i-14): each actor slot whose word was nonzero when its turn began ends with 0x12F9B(si)
 * (then MF &= 0xF7, done by the caller). The selector reads the record as it is now - a word zeroed meanwhile, a
 * contained record's raw position bytes - as the original does. */
int U6ObjListBridge::standing_hazard(Actor *a)
{
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("standing hazard: inside another operation"); return 0; }
    sync_payload();
    int id = a->get_actor_num(), rec, tile;
    int k = search_hazard(id, &rec, &tile);
    if(!k)
        return 1;
    // [U6 orig] plan 109 F4c-1 (A): 0x12F9B searched the contained record's raw bytes as a square (search_hazard does
    // too). plan 109 §383: 0x12CCD then runs on the record - Lua's actor_tile_dmg reads the record's side through
    // f4c_a_info (u6_f4c_a) and stops where the effect is not translated (damage, sleep, a sleeper's wake)
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST standing hazard: actor %d tile %d record %d%s\n", id, tile, rec, f4c_contained.count(id) ? " (a contained record, F4c-1 A)" : "");
    return hazard_apply(a, k, rec, tile) ? 1 : 0;
}

bool U6ObjListBridge::f4c_a_valid(int r) const
{
    std::map<int, int>::const_iterator it = f4c_a_state.find(r);
    return it != f4c_a_state.end() && m->objw[r] != 0
           && ((m->parent(r) & 0xFFFF) | ((m->flags[r] & 0x18) << 16)) == it->second;
}

bool U6ObjListBridge::f4c_a_info(Actor *a, int *word, int *tflags, bool *boots, bool *cursed)
{
    if(!shadow || !m || !a)
        return false;
    const int r = a->get_actor_num();
    if(r < 1 || r >= 0x100 || !f4c_contained.count(r))
        return false;
    if(!f4c_a_valid(r))
        { stop("free L: a party member's contained record left its container (a write-out, a save aboard, a leave or a switch: not translated)"); return false; }
    *word = m->objw[r] & 0x3FF;
    *tflags = U6CanMoveTo::type_flags(U6CanMoveTo::type_index((uint16_t)*word));
    *cursed = (m->flags[r] & 0x40) != 0;
    *boots = false;
    // [U6 orig] 0x12DE6-0x12E1C: 0x19FA2(-1, 0x1C, r) and its next matches (0x19EF7) until a readied one (as
    // egg_place_swamp's walk; ds:0656 is not looked at here)
    for(int c = m->first_child(r); c >= 0 && (m->flags[c] & 0x18); c = m->nxt[c])
        if((m->flags[c] & 0x18) == 0x18 && m->parent(c) == r && (m->objw[c] & 0x3FF) == 0x1C)
            { *boots = true; break; }
    return true;
}

/* [U6 orig] plan 109 §392: a write of the record's word (ds:3548[r]) by the member's number - the sleeping look
 * (0x2B5A4), a wake (0x2C20F, 0x13705: the saved word ds:8C30[r]). For a member whose record is a contained object
 * (F4c-1 A) that word is the block object's: the model's word and that object change, the hidden actor does not. */
int U6ObjListBridge::f4c_a_word_write(Actor *a, int word)
{
    if(!shadow || !m || !a)
        return 0;
    const int r = a->get_actor_num();
    if(r < 1 || r >= 0x100 || !f4c_contained.count(r))
        return 0;
    if(!f4c_a_valid(r))
        { stop("free L: a party member's contained record left its container (a write-out, a save aboard, a leave or a switch: not translated)"); return -1; }
    word &= 0xFFFF;
    if(!word)
        { f4c_a_stop("a word write of 0 (the record's contained state ends)"); return -1; }
    Obj *o = f4c_contained[r];
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST F4c-1 A: record %d word %04x -> %04x (the block object's)\n", r, m->objw[r], word);
    m->objw[r] = word;
    o->obj_n = word & 0x3FF; o->frame_n = word >> 10;
    return 1;
}

/* [U6 orig] plan 109 §393: ds:A0AB[r] of a member whose record is a contained object (F4c-1 A) is the block object's
 * flags byte - the status timers (13305:141-192), 0x2B448 / 0x2B3D7's curse test and 0x2B04E read and clear its bits
 * 0x02 / 0x04 / 0x40; the hidden actor's own bits are not the original's */
// plan 109 §459: an aboard member's children (its things, each bound to an object nuvie's actor holds) are, on the trial
// copy t, children of the corpse c with state 8 (0x1AFFA's 0x20DD(8, corpse, child))
bool U6ObjListBridge::f4c_aboard_kids_ok(const U6ObjList::Mem &t, int a, int c, Actor *actor) const
{
    if(c < 0 || !actor) return false;
    int n = 0;
    for(int k = m->first_child(a); k >= 0 && n < U6ObjList::N; k = m->next_child(a, k), n++)
    {
        Obj *o = rec_obj[k];
        if(!o || o->get_actor_holding_obj() != actor || (o->get_engine_loc() != OBJ_LOC_INV && o->get_engine_loc() != OBJ_LOC_READIED)) return false;
        if((t.parent(k) & 0xFFFF) != c || (t.flags[k] & 0x18) != 0x08) return false;
    }
    return n > 0;
}

bool U6ObjListBridge::aboard_member(int r) const
{
    return shadow && m && r >= 1 && r < 0x100 && !f4c_contained.count(r) && Game::get_game()->get_party()->is_in_vehicle()
           && (m->flags[r] & 0x18) == 0x10 && (m->parent(r) & 0xFFFF) == 0;
}

int U6ObjListBridge::f4c_a_flags(Actor *a)
{
    if(!shadow || !m || !a)
        return -1;
    const int r = a->get_actor_num();
    if(r < 1 || r >= 0x100 || !f4c_contained.count(r))
        return -1;
    if(!f4c_a_valid(r))
        { stop("free L: a party member's contained record left its container (a write-out, a save aboard, a leave or a switch: not translated)"); return -1; }
    return m->flags[r];
}

bool U6ObjListBridge::f4c_a_flags_write(Actor *a, int clear, int set)
{
    if(f4c_a_flags(a) < 0 || ((clear | set) & ~0x46))
        return false;
    const int r = a->get_actor_num();
    Obj *o = f4c_contained[r];
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST F4c-1 A: record %d flags %02x clear %02x set %02x (the block object's)\n", r, m->flags[r], clear, set);
    m->flags[r] = (uint8)((m->flags[r] & ~clear) | set);
    o->status = (uint8)((o->status & ~clear) | set);
    return true;
}

/* [U6 orig] plan 109 §410: 0x14EDF writes the worktype table straight from the far pointer ds:3544 (0x100 bytes at
 * OBJLIST 0x11F1). After record -1 its segment word is f4e_w; its offset word is 8. Reference environment (user decision
 * 2026-11-22; measured in dosbox-x, runtime/dumps/dbx_objlist2): load segment 0x0824, so the bytes are the program's at
 * image offset 16 * f4e_w + 8 - 0x8240. Only the static code of the image is given here - GAME.EXE unpacked (U6ExePack),
 * the relocations with that load segment; not the bytes the program writes into its code at start (image 0x205-0x632 in
 * the reference dump), nor the DOS area below the PSP, the data segment or the heap. */
/* [U6 orig] plan 109 §427: the object list's tables in the data segment (ds = load segment + 0x2D85): flags ds:A0AB[N],
 * positions ds:6828[3N], words ds:3548[2N], quantities ds:4EE4[2N], next ds:BDDA[2N] (N = 0xC00), the actors' status
 * ds:9FAB[0x100]; and the cells "record -1" wrote (ds:BDD8, 6825..6827, 3546, 4EE2; ds:A0AA is status[255]). Only these
 * are known here - the other variables of the segment are not the model's. */
// plan 109 §428: [U6 orig] 0x14EDF's ds blocks after the five object-list tables: ds offset, OBJLIST offset, length
// (14EDF.c:30-49, offsets summed in Python; the far-pointer blocks are other segments)
static const struct { int ds, off, len; } f4e_objlist_ds[] = {
    { 0x8C4A, 0x0900, 0x100 }, { 0x3316, 0x0A00, 0x100 }, { 0x3433, 0x0B00, 0x100 }, { 0x9BF5, 0x0C00, 0x200 },
    { 0x66E4, 0x0E00, 0x100 }, { 0x3236, 0x0F00, 0x0E0 }, { 0x3533, 0x0FE0, 0x010 }, { 0x8E50, 0x0FF0, 0x001 },
    { 0x9AF5, 0x13F1, 0x100 }, { 0x8D4A, 0x14F1, 0x100 }, { 0xB2EB, 0x17F1, 0x100 }, { 0x2C4A, 0x1BF1, 0x082 } };

void U6ObjListBridge::f4e_ds_image(const U6ObjList::Mem &x, std::vector<uint8> &img, std::vector<uint8> &known)
{
    img.assign(0x10000, 0); known.assign(0x10000, 0);
    #define F4E_SET(o, v) do { img[(o) & 0xFFFF] = (uint8)(v); known[(o) & 0xFFFF] = 1; } while(0)
    for(int r = 0; r < U6ObjList::N; r++)
    {
        F4E_SET(0xA0AB + r, x.flags[r]);
        F4E_SET(0x6828 + 3 * r, x.pos[3 * r]); F4E_SET(0x6829 + 3 * r, x.pos[3 * r + 1]); F4E_SET(0x682A + 3 * r, x.pos[3 * r + 2]);
        F4E_SET(0x3548 + 2 * r, x.objw[r] & 0xFF); F4E_SET(0x3549 + 2 * r, (x.objw[r] >> 8) & 0xFF);
        F4E_SET(0x4EE4 + 2 * r, x.qty[r] & 0xFF); F4E_SET(0x4EE5 + 2 * r, (x.qty[r] >> 8) & 0xFF);
        F4E_SET(0xBDDA + 2 * r, x.nxt[r] & 0xFF); F4E_SET(0xBDDB + 2 * r, (x.nxt[r] >> 8) & 0xFF);
    }
    for(int a = 0; a < 0x100; a++) F4E_SET(0x9FAB + a, x.astat[a]);
    F4E_SET(0xBDD8, x.bdd8 & 0xFF); F4E_SET(0xBDD9, (x.bdd8 >> 8) & 0xFF);
    if(x.m1_taken)
    {
        F4E_SET(0x6825, x.m1_pos[0]); F4E_SET(0x6826, x.m1_pos[1]); F4E_SET(0x6827, x.m1_pos[2]);
        F4E_SET(0x3546, x.m1_objw & 0xFF); F4E_SET(0x3547, (x.m1_objw >> 8) & 0xFF);
        F4E_SET(0x4EE2, x.m1_qty & 0xFF); F4E_SET(0x4EE3, (x.m1_qty >> 8) & 0xFF);
    }
    #undef F4E_SET
    // plan 109 §427 / codex: the far pointer's offset word ds:3544 - set once by the start's allocation (0x11DF4, 0x10CF4),
    // record -1 writes only 3546 (0x1C15F); 0x0008 in the reference environment (three dumps)
    img[0x3544] = 0x08; img[0x3545] = 0x00; known[0x3544] = known[0x3545] = 1;
    // plan 109 §428: [U6 orig] 0x14EDF (14EDF.c:30-49) writes these ds blocks straight into OBJLIST; ds does not change
    // during the writes (the timer handlers write ds:2FCA / 305A, the driver its own segment; the error handler 2FCC /
    // 0332 / 0334 - none of them in a block), so their bytes are this save's OBJLIST bytes - known = 2 until filled
    for(size_t b = 0; b < sizeof(f4e_objlist_ds) / sizeof(f4e_objlist_ds[0]); b++)
        for(int k = 0; k < f4e_objlist_ds[b].len; k++)
            if(!known[f4e_objlist_ds[b].ds + k]) known[f4e_objlist_ds[b].ds + k] = 2;
}

// plan 109 §433: [U6 orig] the far-pointer blocks in the reference environment (three dumps agree): 1190E.c:187-196 allocates
// them in this order from a cursor that advances by the size (no headers between): linear start, OBJLIST offset, length
static const struct { long lin; int off, len; bool worktype; } f4e_heap_blk[] = {
    { 0x54A98, 0x11F1, 0x100, true }, { 0x54B98, 0x12F1, 0x100, false }, { 0x54C98, 0x10F1, 0x100, false },
    { 0x54D98, 0x18F1, 0x100, false }, { 0x54E98, 0x19F1, 0x100, false }, { 0x54F98, 0x15F1, 0x200, false },
    { 0x55198, 0x0FF1, 0x100, false }, { 0x55298, 0x1AF1, 0x100, false } };
// plan 109 §435: before them the first allocation ds:8C28 (3000 bytes, 53EE:0000): 0x14A6A reads SCHEDULE's rest into it -
// 5 * the count at ds:B621 (the header's last word, 0x14AAA-0x14AC2) - and its users only read it; the allocator zeroes
// every allocation (0x10D47-0x10D86), so the rest of it is 0
enum { F4E_HEAP_BEGIN = 0x53EE0, F4E_HEAP_END = 0x55398, F4E_SCHED_LEN = 3000 };

// plan 109 §436: [U6 orig] the heap segment 4C5E:0000 (ds:9E39, reference environment) is the model's window: the back
// buffer, SCHEDULE (0x7900), the per-actor arrays (0x84B8), the map cache (0x8DB8), the shared buffer (0x93B8), the
// driver's tile memory (0xBBC0) - and the write-out / re-read's records and tables over it (0x1BA62 / 0x1C098)
enum { F4E_WIN_BEGIN = 0x4C5E0, F4E_WIN_END = 0x5C5E0 };

void U6ObjListBridge::f4e_win_image(const U6ObjList::Mem &x, std::vector<uint8> &img, std::vector<uint8> &known)
{
    img.assign(0x10000, 0); known.assign(0x10000, 0);
    for(int o = 0; o < 0x10000; o++) { img[o] = x.wbyte(o); known[o] = x.win_known[o]; }
}

void U6ObjListBridge::f4e_heap_from_objlist(const unsigned char *raw, size_t n, const unsigned char *worktype)
{
    f4e_heap.assign(F4E_HEAP_END - F4E_HEAP_BEGIN, 0); f4e_heap_ok = false;
    {
        std::vector<uint8> sch;
        if(!read_game_file("schedule", sch) || sch.size() < 0x202) return;
        const int count = (int16_t)(sch[0x200] | (sch[0x201] << 8)), len = 5 * count;
        if(count < 0 || len > F4E_SCHED_LEN || sch.size() < (size_t)(0x202 + len)) return;   // past the allocation: not translated
        memcpy(&f4e_heap[0], &sch[0x202], len);
    }
    for(size_t b = 0; b < sizeof(f4e_heap_blk) / sizeof(f4e_heap_blk[0]); b++)
        for(int k = 0; k < f4e_heap_blk[b].len; k++)
        {
            const size_t o = (size_t)f4e_heap_blk[b].off + k;
            if(!f4e_heap_blk[b].worktype && o >= n) return;
            f4e_heap[f4e_heap_blk[b].lin - F4E_HEAP_BEGIN + k] = f4e_heap_blk[b].worktype ? worktype[k] : raw[o];
        }
    f4e_heap_ok = true;
}

void U6ObjListBridge::f4e_ds_from_objlist(const unsigned char *raw, size_t n)
{
    if(f4e_ds.size() != 0x10000 || f4e_ds_known.size() != 0x10000) return;
    for(size_t b = 0; b < sizeof(f4e_objlist_ds) / sizeof(f4e_objlist_ds[0]); b++)
        for(int k = 0; k < f4e_objlist_ds[b].len; k++)
        {
            const int d = f4e_objlist_ds[b].ds + k; const size_t o = (size_t)f4e_objlist_ds[b].off + k;
            if(f4e_ds_known[d] == 2 && o < n) { f4e_ds[d] = raw[o]; f4e_ds_known[d] = 1; }
        }
}

bool U6ObjListBridge::f4e_worktype_bytes(uint8 *out, std::string &why)
{
    f4e_wt_late = false;
    enum { REF_L = 0x0824, PTR_OFF = 8, CODE_BEGIN = 0, CODE_END = 0x2D850 };
    char b[240];
    const long lin = (long)(f4e_w & 0xFFFF) * 16 + PTR_OFF, io = lin - (long)REF_L * 16;
    // plan 109 §412 (stage 4a): below the PSP the reference environment has a DOS system data block (MCB 0450, owner 8,
    // 0451:0..06FF:F): all zero but three bytes of its first paragraph, the same in two dosbox-x runs
    // (runtime/dumps/dbx_objlist2, runtime/work/109i42/s410/dbx) - a range inside it, past that paragraph, is 0x100 zeros
    // plan 109 §425: all of the memory below the PSP [0, 0x8140) is the same in three dosbox-x dumps (two runs right after
    // the load, one later in the idle loop with another save position) but for the timer vector 0x20..0x23 and the BIOS tick
    // count 0x46C..0x46E. These are its spans of 0x100 or more zero bytes (Python over the dumps); a range inside one is
    // 0x100 zeros. The non-zero parts (vectors, DOS data, COMMAND, the environment, the PSP: about 4 KiB) are not given
    // plan 109 §434: the memory below the image (PSP included) as a dosbox-x arbiter captured it at the original save's
    // worktype write (0x150D3; tools/dosbox/u6_save_lowmem_dump.py): §425's zero spans are zero there too. A range is
    // that capture (U6RefLowMem.h) unless it touches what a real save may have different - the int 8 vector, the BIOS
    // data area, the SDA's DTA, the PSP's handle table and SS:SP: then a named refusal
    if(lin >= 0 && lin + 0x100 <= (long)U6RefLowMem::SIZE)
    {
        for(size_t xi = 0; xi < sizeof(U6RefLowMem::excluded) / sizeof(U6RefLowMem::excluded[0]); xi++)
            if(lin < (long)U6RefLowMem::excluded[xi].end && (long)U6RefLowMem::excluded[xi].begin < lin + 0x100)
            {
                snprintf(b, sizeof(b), "the overwritten worktype pointer %04X:0008 reaches %05lX..%05lX below the image, which a real save may have different (not translated)",
                         f4e_w & 0xFFFF, (long)U6RefLowMem::excluded[xi].begin, (long)U6RefLowMem::excluded[xi].end - 1);
                why = b; return false;
            }
        memset(out, 0, 0x100);
        for(size_t ri = 0; ri < sizeof(U6RefLowMem::runs) / sizeof(U6RefLowMem::runs[0]); ri++)
            for(uint32 k = 0; k < U6RefLowMem::runs[ri].len; k++)
            {
                const long a = (long)U6RefLowMem::runs[ri].off + k;
                if(a >= lin && a < lin + 0x100) out[a - lin] = U6RefLowMem::bytes[U6RefLowMem::runs[ri].at + k];
            }
        return true;
    }
    // plan 109 §433: inside the heap blocks 0x14EDF writes through its far pointers - this save's OBJLIST bytes (late)
    if(lin >= F4E_HEAP_BEGIN && lin + 0x100 <= F4E_HEAP_END)
    {
        if(f4e_heap_ok && f4e_heap.size() == (size_t)(F4E_HEAP_END - F4E_HEAP_BEGIN)) memcpy(out, &f4e_heap[lin - F4E_HEAP_BEGIN], 0x100);
        else { memset(out, 0, 0x100); f4e_wt_late = true; }
        return true;
    }
    // plan 109 §436: elsewhere in the heap segment of the window - the trial's window bytes, all of them known
    if(lin >= F4E_WIN_BEGIN && lin + 0x100 <= F4E_WIN_END)
    {
        if(lin < F4E_HEAP_END && F4E_HEAP_BEGIN < lin + 0x100)
        {
            snprintf(b, sizeof(b), "the overwritten worktype pointer %04X:0008 crosses into the heap blocks at %05X (not translated)", f4e_w & 0xFFFF, (unsigned)F4E_HEAP_BEGIN);
            why = b; return false;
        }
        const long o = lin - F4E_WIN_BEGIN;
        int unknown = 0;
        if(f4e_win.size() != 0x10000 || f4e_win_known.size() != 0x10000) unknown = 0x100;
        else for(int k = 0; k < 0x100; k++) if(!f4e_win_known[o + k]) unknown++;
        if(unknown)
        {
            snprintf(b, sizeof(b), "the overwritten worktype pointer %04X:0008 points into the window segment at %04lX with %d bytes the model does not know (not translated)", f4e_w & 0xFFFF, o, unknown);
            why = b; return false;
        }
        memcpy(out, &f4e_win[o], 0x100);
        return true;
    }
    // [U6 orig] plan 109 §484 (codex plan review): the game's own arena after the data segment (ds:B3F3 = 45A9:0008 in the
    // reference environment; 0x1190E's allocations - 1190E.c:133 / :154; the driver 0x25A2 splits the rest from ds:4D48 =
    // 581A:0000). Only ranges whose bytes are immutable file contents are given - the map tiles past the window (the
    // tiles above 0x43: none animated in memory - the water / shore ones 8..40 are inside the window, Python over two
    // dumps) from maptiles.vga, and the font from u6.ch (both verbatim in two dosbox-x dumps); every other allocation
    // (the drivers' writable state, the palette, the tile tables, the object-tile cache, the masks, the tile buffers) is
    // refused by name - equal bytes in a dump there are sampling luck
    enum { F4E_ARENA = 0x45A90, F4E_FONT = 0x499E0, F4E_FONT_END = 0x4A1E0, F4E_MAPTILES = 0x581A0, F4E_MAPTILES_END = 0x74C40,
           F4E_ARENA_END = 0xA0000 };
    if(lin >= F4E_WIN_END && lin + 0x100 <= F4E_MAPTILES_END)
    {
        static int mt_state = 0; static std::vector<uint8> mt;
        if(mt_state == 0)
        {
            mt_state = 2;
            std::string path; config_get_path(Game::get_game()->get_config(), "maptiles.vga", path);
            U6Lzw lzw; uint32 len = 0;
            unsigned char *d = lzw.decompress_file(path, len);
            if(d && len == (uint32)(F4E_MAPTILES_END - F4E_MAPTILES)) { mt.assign(d, d + len); mt_state = 1; }
            if(d) free(d);
        }
        if(mt_state != 1) { why = "the overwritten worktype pointer reaches the map tiles, but maptiles.vga is not the expected one (not translated)"; return false; }
        memcpy(out, &mt[lin - F4E_MAPTILES], 0x100);
        return true;
    }
    if(lin >= F4E_FONT && lin + 0x100 <= F4E_FONT_END)
    {
        static int ch_state = 0; static std::vector<uint8> ch;
        if(ch_state == 0) { ch_state = (read_game_file("u6.ch", ch) && ch.size() == (size_t)(F4E_FONT_END - F4E_FONT)) ? 1 : 2; }
        if(ch_state != 1) { why = "the overwritten worktype pointer reaches the font, but u6.ch is not the expected one (not translated)"; return false; }
        memcpy(out, &ch[lin - F4E_FONT], 0x100);
        return true;
    }
    if(lin + 0x100 > F4E_ARENA && lin < F4E_ARENA_END)
    {
        static const struct { long begin, end; const char *name; } alloc[] = {
            { 0x45A90, 0x45AA0, "the heap's own header" }, { 0x45AA0, 0x49090, "the video driver" }, { 0x49090, 0x496D5, "the music driver" },
            { 0x496D5, 0x499E0, "the palette" }, { 0x499E0, 0x4A1E0, "the font" }, { 0x4A1E0, 0x4C5E0, "the tile tables" },
            { 0x4C5E0, 0x5C5E0, "the S7e window" }, { 0x5C5E0, 0x74C40, "the map tiles" }, { 0x74C40, 0x9E440, "the object-tile cache" },
            { 0x9E440, 0x9EC40, "the animation masks" }, { 0x9EC40, 0x9FC40, "the tile buffers" }, { 0x9FC40, 0xA0000, "the arena's tail" } };
        std::string names;
        for(size_t ai = 0; ai < sizeof(alloc) / sizeof(alloc[0]); ai++)
            if(lin < alloc[ai].end && alloc[ai].begin < lin + 0x100) { if(!names.empty()) names += " / "; names += alloc[ai].name; }
        snprintf(b, sizeof(b), "the overwritten worktype pointer %04X:0008 reaches the game's arena at %05lX (%s: bytes of that moment, not translated)",
                 f4e_w & 0xFFFF, lin, names.c_str());
        why = b; return false;
    }
    // plan 109 §427: inside the program's data segment - the object list's own tables as the trial's model holds them after
    // the re-read (the moment 0x14EDF writes); a range with any other variable of the segment is not given
    {
        const long ds0 = ((long)REF_L + 0x2D85) * 16, d = lin - ds0;
        if(d >= 0 && d + 0x100 <= 0x10000 && f4e_ds.size() == 0x10000 && f4e_ds_known.size() == 0x10000)
        {
            bool all = true, late = false;
            for(int k = 0; k < 0x100 && all; k++) { all = f4e_ds_known[d + k] != 0; late = late || f4e_ds_known[d + k] == 2; }
            if(all) { memcpy(out, &f4e_ds[d], 0x100); f4e_wt_late = late; return true; }
            char db[200];
            snprintf(db, sizeof(db), "the overwritten worktype pointer %04X:0008 points into the data segment at %04lX, outside the object list's tables (other variables of that moment: not translated)", f4e_w & 0xFFFF, d);
            why = db; return false;
        }
    }

    if(io < CODE_BEGIN || io + 0x100 > CODE_END)
    {
        snprintf(b, sizeof(b), "the overwritten worktype pointer %04X:0008 (linear %05lX) is outside the program's static code in the reference environment (the DOS area, the program's own writes, its data or the heap: not translated)", f4e_w & 0xFFFF, lin);
        why = b; return false;
    }
    static int state = 0;                                // 0 not tried, 1 unpacked, 2 not usable
    static std::vector<uint8_t> image; static std::vector<uint32_t> relocs;
    if(state == 0)
    {
        std::vector<uint8> file;
        state = 2;
        if(read_game_file("game.exe", file) && file.size() == (size_t)U6ExePack::GAME_EXE_SIZE
           && U6ExePack::adler32(file) == (uint32_t)U6ExePack::GAME_EXE_ADLER32 && U6ExePack::unpack(file, image, relocs))
            state = 1;
    }
    if(state != 1)
        { why = "GAME.EXE of the game directory is missing or not the expected file (its bytes are what the original writes)"; return false; }
    if(!U6ExePack::loaded_bytes(image, relocs, REF_L, (size_t)io, 0x100, out))
        { why = "the program image does not cover the pointed range"; return false; }
    // plan 109 §426: the seven code bytes the program writes at start - the same in three dosbox-x dumps (also later, in the
    // idle loop): the data segment at image 0x205 and 0x631 (0x35A9 = load segment + 0x2D85), the load segment at 0x62F
    // (0x0824) and 0xFD at 0x62D; no other code byte differs from the file with its relocations
    static const struct { long at; uint8 v; } started[7] = { { 0x205, 0xA9 }, { 0x206, 0x35 }, { 0x62D, 0xFD }, { 0x62F, 0x24 }, { 0x630, 0x08 }, { 0x631, 0xA9 }, { 0x632, 0x35 } };
    for(int k = 0; k < 7; k++)
        if(started[k].at >= io && started[k].at < io + 0x100) out[started[k].at - io] = started[k].v;
    return true;
}

void U6ObjListBridge::f4e_done_stop()
{
    // [U6 orig] plan 109 §480a (codex): 0x1190E allocates ds:3544 once at the start; an in-game restore (0x149D7 -> 0x14A6A)
    // keeps the overwritten pointer and reads the worktypes through it - only a fresh start of the game has a fresh one
    f4e_pointer_overwritten = true;
    stop("free L: the save finished through the overwritten worktype table pointer (F4e, the reference environment); the play after it - every worktype read and write through that pointer - is not translated");
}

bool U6ObjListBridge::cut_no_pred(Actor *a)
{
    if(!shadow || !m || !a)
        return false;
    const int id = a->get_actor_num();
    if(arma_ghost(id) && (m->flags[id] & 0x18) == 0) return true;   // plan 112e: a record with a word on the actor free chain
    if(id < 1 || id >= 0x100 || m->dropped.empty() || !m->dropped[id] || (m->flags[id] & 0x18) != 0 || m->objw[id] == 0)
        return false;
    const int pf = m->pred_fail;
    const int p = m->pred(id);
    m->pred_fail = pf;
    return p < 0;
}

/* plan 109 §493: record r is on the map, the main list does not reach it and its 0x1AB25 finds no predecessor (record 0
 * the party is aboard after the cache rebuild in the free-L state included) - 0x1B26F returns -1 before any write */
bool U6ObjListBridge::record_no_pred(int r)
{
    if(!shadow || !m || r < 0 || r >= U6ObjList::N || m->objw[r] == 0 || (m->flags[r] & 0x18) != 0 || m->reachable(r))
        return false;
    const int pf = m->pred_fail;
    const int p = m->pred(r);
    m->pred_fail = pf;
    return p < 0;
}

/* plan 109 §489: a two-tile creature (>= 0x1AA, not a serpent / ship) whose every body object is bound to a record cut out
 * of the main list and unreachable from it. (codex: that does not prove 0x19613 finds no other half - the lookup can use
 * cached cut records; the facing's model run decides, its relocation misses are accepted only on the actor's own records
 * and a rear it does move goes through the facing's ownership checks) */
bool U6ObjListBridge::cut_body_all_cut(Actor *a) const
{
    if(a && arma_ghost(a->get_actor_num())) return !a->get_surrounding_obj_list() || a->get_surrounding_obj_list()->empty();   // plan 112e: Armageddon deleted its body
    if(!shadow || !m || !a || m->dropped.empty() || a->get_obj_n() < 0x1AA || a->get_obj_n() == OBJ_U6_SILVER_SERPENT)
        return false;
    std::list<Obj *> *l = a->get_surrounding_obj_list();
    if(!l || l->empty())
        return false;
    for(std::list<Obj *>::iterator it = l->begin(); it != l->end(); ++it)
    {
        std::map<Obj *, int>::const_iterator f = obj_rec.find(*it);
        const int br = f == obj_rec.end() ? -1 : f->second;
        if(br < 0x100 || br >= U6ObjList::N || !m->dropped[br] || m->reachable(br))
            return false;
    }
    return true;
}

bool U6ObjListBridge::cut_step_doors(Actor *a)
{
    if(!shadow || !a)
        return false;
    const int id = a->get_actor_num();
    door_flush();
    if(!shadow || !door_apply(id, 1))                    // 0x29046 / 0x291E0: before the relocation
        return false;
    door_pending = id;                                   // 0x27D71(a, 0) after the facing (the record is still there)
    return shadow;
}

void U6ObjListBridge::cut_step_stop(Actor *a, int nx, int ny, int nz)
{
    char b[260];
    snprintf(b, sizeof(b), "free L: a cut actor record without a list predecessor steps with a body or by more than a square (actor %d type %x at %d,%d,%d to %d,%d,%d; 0x1B26F fails, the callers go on: not translated)",
             a ? a->get_actor_num() : -1, a ? a->get_obj_n() : 0, a ? a->get_x() : 0, a ? a->get_y() : 0, a ? a->get_z() : 0, nx, ny, nz);
    stop(b);
}

void U6ObjListBridge::f4c_a_stop(const char *what)
{
    char b[200];
    snprintf(b, sizeof(b), "free L: %s on a party member whose record is a contained object (F4c-1 A: not translated)", what);
    stop(b);
}

/* [U6 orig] one pass of 0x30031's children loop (0x30215-0x30237, plan 109i-11): the first shown child of the searched
 * record to its square and A again on its captured square, each validated on a copy and applied in its own short
 * command; then - A's relocation succeeded - movement flag 8 cleared and 0x12F9B (0x1B578); then 0x18F86 / 0x12C6C,
 * and the next child is read again from the start. The engine re-placement of A is not mirrored by attack_apply, so A
 * must still stand on its captured square, alive and without a body (else a typed stop before any change) - except a
 * horse rider (plan 109i-42 §193), whose back 0x1A62D re-places on its square: that relocation is mirrored. */
int U6ObjListBridge::search_step(Obj **got, bool *more)
{
    *got = NULL; *more = false;
    if(!srch_on)
        return 0;
    if(!shadow || model_generation != srch_gen)
        { srch_on = false; return -1; }
    door_flush();
    if(!shadow || model_generation != srch_gen)
        { srch_on = false; return -1; }
    if(cmd_on || !txns.empty())
        { stop("search: inside another operation"); srch_on = false; return -1; }
    sync_payload();
    ActorManager *am = Game::get_game()->get_actor_manager();
    Actor *a = am->get_actor((uint8)srch_l);
    int type = m->objw[srch_l] & 0x3FF;
    // [U6 orig] plan 109i-42 §193: 0x30227 re-places A whatever its type; for a horse rider 0x1B26F's 0x1B52E-0x1B559
    // runs 0x1A62D, which puts its back again on its own square (at the head of that square's chain). The back must be
    // the rider's one bound map record (as §133); other bodies stay refused
    // [U6 orig] plan 109i-42 §196: the same 0x1B542 branch for a ship (0x19C, the party aboard: A = roster[count] =
    // record 0) - 0x1A62D re-places its two body records, each on its own square; the ship takes no 0x12F9B damage
    // (0x12FDB). The bodies must be the actor's bound map records of its own type (a rider one, a ship two)
    std::vector<int> rbs;
    size_t nb = 0;
    if(a && type == 0x1AF && a->get_obj_n() == OBJ_U6_HORSE_WITH_RIDER) nb = 1;
    else if(a && type == 0x19C && a->get_obj_n() == OBJ_U6_SHIP)
    {
        // [U6 orig] plan 109i-42 §223: the hulls 0x1A62D finds around record 0 (none for a ship a death in the boarding walk
        // moved off its hull) - nuvie's list must be those objects (checked below)
        // (0x30227 re-places record 0 on its own square: the hulls around it become its parts, as on a move)
        std::vector<int> sp = ship_picks_here();
        if(!ship_adopt(a, sp, false, "search"))
            { srch_on = false; return -1; }
        nb = sp.size();
    }
    if(nb)
    {
        std::list<Obj *> *l = a->get_surrounding_obj_list();
        if(l && l->size() == nb)
            for(std::list<Obj *>::iterator i = l->begin(); i != l->end(); ++i)
            {
                Obj *bo = *i;
                int b = bo ? obj_record(bo) : -1;
                if(b >= 0x100 && b < U6ObjList::N && rec_obj[b] == bo && !destroyed_bound.count(bo) && bo->is_on_map()
                   && (m->flags[b] & 0x18) == 0 && (m->objw[b] & 0x3FF) == type
                   && m->X(b) == bo->x && m->Y(b) == bo->y && m->Z(b) == bo->z
                   && std::find(rbs.begin(), rbs.end(), b) == rbs.end())
                    rbs.push_back(b);
            }
        if(rbs.size() != nb)
            rbs.clear();
    }
    // [U6 orig] plan 109i-42 §230: after the selected Avatar's resurrection inside a pass's hit 0x30031 drags A back from
    // the castle - nuvie's A and the model's record must stand together (wherever 0x1890C put them)
    const bool raised_ok = srch_raised && a && a->is_alive() && (m->flags[srch_l] & 0x18) == 0 && m->Z(srch_l) == m->level
                           && a->get_x() == m->X(srch_l) && a->get_y() == m->Y(srch_l) && a->get_z() == m->level;
    // [U6 orig] plan 109i-42 §251: a selected member killed by a pass's hit - 0x1AFFA parked its record on level 0xF (nuvie's
    // hidden 0,0,0 proxy) - is still A: 0x30031:57 / 61 puts the dead record back on its captured square
    const bool dead_ok = srch_dead && a && !a->is_alive() && (m->flags[srch_l] & 0x18) == 0
                         && (m->Z(srch_l) == 0xF ? (a->get_x() == 0 && a->get_y() == 0 && a->get_z() == 0)
                                                 : (m->Z(srch_l) == m->level && m->X(srch_l) == srch_lx && m->Y(srch_l) == srch_ly
                                                    && a->get_x() == srch_lx && a->get_y() == srch_ly && a->get_z() == m->level));
    if(dead_ok)
        ;
    else if(!a || !a->is_alive() || !a->is_visible() || (m->flags[srch_l] & 0x18) || m->Z(srch_l) != m->level
       || (!raised_ok && (m->X(srch_l) != srch_lx || m->Y(srch_l) != srch_ly || a->get_x() != srch_lx || a->get_y() != srch_ly))
       || a->get_z() != m->level || type == 0x165 || type == 0x177 || type == 0x176 || type == 0x19B
       || (type == 0x19C && nb && rbs.empty()) || type == 0x19D || (type > 0x1A9 && rbs.empty()))
        { stop("search: the searching actor moved, died or has a body (its re-placement is not mirrored)"); srch_on = false; return -1; }
    // this pass on a copy first: the same checks the whole search made
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Search::State ts;
    ts.m = t; ts.flags1 = &tf[0]; ts.flags2 = &tf[0x800]; ts.flags3 = &tf[0x1400]; ts.basetile = &basetile[0]; ts.leader = srch_l;
    bool a_moved;
    std::vector<int> tlog;
    t->reloc_log = &tlog;
    int c = U6Search::step(ts, srch_r, t->level, srch_lx, srch_ly, &a_moved);
    t->reloc_log = NULL;
    const char *why = NULL;
    if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "search: undefined behaviour in the model (a child that cannot move)";
    if(c < 0 && !why)
        { delete t; srch_on = false; return 0; }
    int p = why ? -1 : m->parent(c);
    if(!why && (c < 0x100 || !rec_obj[c] || p < 0x100 || !object_damage_children(*m,p)))
        why = "search: actual contents differ from the contiguous original subtree";
    for(int ai = 0; ai < 0x100 && !why; ++ai)
    {
        std::list<Obj *> *body = am->get_actor((uint8)ai)->get_surrounding_obj_list();
        for(std::list<Obj *>::iterator i = body ? body->begin() : std::list<Obj *>::iterator(); body && i != body->end(); ++i)
        {
            int b = obj_record(*i);
            if(b == p || (b >= 0 && m->is_desc(p,b)))
                why = "search: contents are linked to an actor body";
        }
    }
    // 0x1B26F resets 0x165 and recomputes temporary slime frames, even when the slime is on another level.
    std::vector<std::pair<int,int> > words;
    for(int w = 0; w < U6ObjList::N && !why; ++w)
        if(m->objw[w] != t->objw[w])
        {
            if(w < 0x100)
            {
                Actor *wa = am->get_actor((uint8)w);
                if(w < 0xE0 || !wa || wa->get_obj_n() != 0x177 || (t->objw[w] & 0x3FF) != 0x177)
                    why = "search: unsupported actor word change";
            }
            else if(!rec_obj[w] || (m->objw[w] & 0x3FF) != (t->objw[w] & 0x3FF))
                why = "search: unsupported object word change";
            words.push_back(std::make_pair(w,t->objw[w]));
        }
    // plan 109i-42 §193 / §196: the copy's relocations are c, then A when it moved, then (a rider / a ship) its own body
    // records on their squares, in the order 0x1A62D took them - each one of rbs once, where it was, still on the map
    size_t head = 0;
    if(!why)
    {
        std::vector<int> want(1, c);
        if(a_moved) want.push_back(srch_l);
        head = want.size();
        bool ok = tlog.size() >= head && std::equal(want.begin(), want.end(), tlog.begin())
                  && (a_moved || tlog.size() == head) && tlog.size() - head <= rbs.size();
        for(size_t i = head; ok && i < tlog.size(); ++i)
        {
            int b = tlog[i];
            ok = std::find(rbs.begin(), rbs.end(), b) != rbs.end() && std::find(tlog.begin() + head, tlog.begin() + i, b) == tlog.begin() + i
                 && t->X(b) == m->X(b) && t->Y(b) == m->Y(b) && t->Z(b) == m->Z(b) && (t->flags[b] & 0x18) == 0;
        }
        if(!ok)
            why = "search: the searching rider's re-placement moved another record than its own back (not translated)";
    }
    delete t;
    if(why)
        { stop(why); srch_on = false; return -1; }
    U6Search::State s;
    s.m = m; s.flags1 = &tf[0]; s.flags2 = &tf[0x800]; s.flags3 = &tf[0x1400]; s.basetile = &basetile[0]; s.leader = srch_l;
    std::vector<int> llog;
    m->reloc_log = &llog;
    int lc = U6Search::step(s, srch_r, m->level, srch_lx, srch_ly, &a_moved);
    m->reloc_log = NULL;
    if(lc != c || llog != tlog)
        { stop("search: the live pass differs from its copy"); srch_on = false; return -1; }
    std::string bodies;
    if(llog.size() > head)
    {
        // [U6 orig] 0x1A62D's relocations of the body records (each on its own square, now first there): nuvie's body
        // objects to the top in that order, right after A's own act (U6Search::step puts it last); attack_apply moves
        // them with moveto_map
        if(s.acts.empty() || s.acts.back().kind != U6Combat::ACT_RELOC || s.acts.back().r != srch_l)
            { stop("search: the rider's re-placement has no act"); srch_on = false; return -1; }
        for(size_t i = head; i < llog.size(); ++i)
        {
            int b = llog[i];
            U6Combat::Act bact = { U6Combat::ACT_RELOC, b, m->Z(b), m->Y(b), m->X(b), 0 };
            s.acts.push_back(bact);
            char nb2[16];
            snprintf(nb2, sizeof(nb2), "%s%d", bodies.empty() ? "" : ",", b);
            bodies += nb2;
        }
    }
    std::set<int> assigned;
    for(size_t i = 0; i < s.acts.size(); ++i)
        if(s.acts[i].kind == U6Switch::ACT_OBJW) assigned.insert(s.acts[i].r);
    for(size_t i = 0; i < words.size(); ++i)
        if(words[i].first >= 0x100 && !assigned.count(words[i].first))
        {
            U6Combat::Act w = { U6Switch::ACT_OBJW, words[i].first, 0, 0, 0, words[i].second };
            s.acts.push_back(w);
        }
    if(raised_ok && a_moved && (a->get_x() != m->X(srch_l) || a->get_y() != m->Y(srch_l)))
        a->u6_place((uint16)m->X(srch_l), (uint16)m->Y(srch_l), (uint8)m->Z(srch_l));   // 0x1B26F: A back on its captured square (before the acts' verify)
    if(dead_ok && a_moved && m->Z(srch_l) == m->level && (a->get_x() != m->X(srch_l) || a->get_y() != m->Y(srch_l) || a->get_z() != m->Z(srch_l)))
    {
        // [U6 orig] plan 109i-42 §251: the dead record on the map again (as the vine's death in place, §138) - shown, dead
        a->u6_place((uint16)m->X(srch_l), (uint16)m->Y(srch_l), (uint8)m->Z(srch_l));
        a->show();
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST search: the dead member %d back on %d,%d,%d\n", srch_l, a->get_x(), a->get_y(), a->get_z());
    }
    attack_apply(s.acts, "search");
    for(size_t i = 0; i < words.size() && shadow; ++i)
        if(words[i].first < 0x100)
        {
            Actor *wa = am->get_actor((uint8)words[i].first);
            wa->set_frame_n(words[i].second >> 10);
            if(u6_objw_actor(wa) != words[i].second)
                stop("search: slime frame not taken by nuvie");
        }
    if(!shadow || model_generation != srch_gen)
        { srch_on = false; return -1; }
    if(getenv("U6_OBJLIST_TRACE"))
    {
        // each re-placed body object now the top of its square's engine list (read after attack_apply)
        std::string tops;
        for(size_t i = head; i < llog.size(); ++i)
        {
            Obj *bo = rec_obj[llog[i]];
            U6LList *sq = bo ? Game::get_game()->get_obj_manager()->get_obj_list(bo->x, bo->y, bo->z) : NULL;
            tops += (i > head ? "," : "");
            tops += (sq && sq->end() && sq->end()->data == bo) ? "1" : "0";
        }
        fprintf(stderr,"U6OBJLIST search step: record %d to %d,%d a %d moved %d bodies [%s] tops [%s]\n", c, m->X(c), m->Y(c),
                srch_l, a_moved ? 1 : 0, bodies.c_str(), tops.c_str());
    }
    if(a_moved)
    {
        // [U6 orig] 0x1B585-0x1B58E: movement flag 8 off, then 0x12F9B
        a->set_hit_flag(false);
        int hr, tile;
        int k = search_hazard(srch_l, &hr, &tile);
        if(getenv("U6_OBJLIST_TRACE") && k)
            fprintf(stderr,"U6OBJLIST search hazard: actor %d tile %d record %d\n", srch_l, tile, hr);
        // [U6 orig] plan 109i-42 §230: 0x12F9B's hit raises the selected Avatar inside it (0x2C2E5 -> 0x2A8DA -> 0x1890C)
        const bool may_raise = srch_l == 1 && Game::get_game()->get_player()->get_actor() == a;
        if(may_raise) gather_avatar = 1;
        bool hz_ok = !k || hazard_apply(a, k, hr, tile);
        const bool took = may_raise && gather_avatar == 0;   // Lua's actor_hit took it: the death's resurrection ran
        gather_avatar = 0;
        if(!hz_ok)
            { if(shadow) stop("search: 0x12CCD tile effect refused"); srch_on = false; return -1; }
        if(shadow && srch_l != 1 && !a->is_alive())
            srch_dead = true;                            // §251: a selected member died in the hit (0x2C2E5 -> 0x2B5A4 / 0x1AFFA)
        if(took && shadow && a->is_alive())
        {
            srch_raised = true;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST search: the Avatar raised inside the hazard, now at %d,%d,%d\n", a->get_x(), a->get_y(), a->get_z());
        }
        if(!shadow || model_generation != srch_gen)
            { srch_on = false; return -1; }
    }
    if(!search_effects())
        { srch_on = false; return -1; }
    if(!shadow || model_generation != srch_gen)
        { srch_on = false; return -1; }
    *got = rec_obj[c];
    if(!*got || !m->objw[c])
        { stop("search: the found record has no object after its effects"); srch_on = false; return -1; }
    *more = U6Search::first_shown(*m, srch_r) >= 0;
    if(!*more)
        srch_on = false;
    return 1;
}

// [U6 orig] 0x1AC65 only spills the contiguous descendant chain. The engine's full container list must agree:
// parent/position verification alone cannot detect children hidden behind an interposed inventory record.
bool U6ObjListBridge::object_damage_children(U6ObjList::Mem &state, int r)
{
    std::vector<int> pending(1,r);
    std::set<int> seen;
    while(!pending.empty())
    {
        int par = pending.back(); pending.pop_back();
        if(par < 0x100 || par >= U6ObjList::N || !rec_obj[par] || !seen.insert(par).second) return false;
        std::vector<int> model, engine;
        int steps = 0;
        for(int c = state.nxt[par]; c >= 0; c = state.nxt[c])
        {
            if(c >= U6ObjList::N || ++steps > U6ObjList::N) return false;
            if(!(state.flags[c] & 0x18)) break;
            int p = c, depth = 0;
            while(p != par && (state.flags[p] & 0x18))
            {
                p = state.parent(p);
                if(p < 0 || p >= U6ObjList::N || ++depth > U6ObjList::N) return false;
            }
            if(p != par) break;
            if(state.parent(c) == par) model.push_back(c);
        }
        Obj *o = rec_obj[par];
        for(U6Link *link = o->container ? o->container->start() : NULL; link; link = link->next)
        {
            int c = obj_record((Obj *)link->data);
            if(c < 0x100 || c >= U6ObjList::N || !state.objw[c]
               || !u6_contained_state(state, c) || state.parent(c) != par) return false;
            engine.push_back(c);
        }
        std::sort(model.begin(),model.end()); std::sort(engine.begin(),engine.end());
        if(model != engine) return false;
        pending.insert(pending.end(),model.begin(),model.end());
    }
    return true;
}

// [U6 orig] 0x1AC65 result for an ordinary damaged object. Reject unrepresented effects before applying the plan.
bool U6ObjListBridge::object_damage_plan(U6ObjList::Mem &state, int r, std::vector<U6Combat::Act> &acts)
{
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int a = 0; a < 0x100; ++a)
    {
        std::list<Obj *> *parts = am->get_actor((uint8)a)->get_surrounding_obj_list();
        if(!parts) continue;
        for(std::list<Obj *>::iterator i = parts->begin(); i != parts->end(); ++i)
        {
            int body = obj_record(*i);
            if(body == r || (body >= 0 && state.is_desc(r,body))) return false;
        }
    }
    std::vector<int> before(state.objw,state.objw+U6ObjList::N);
    if(!U6ObjectDamage::erase(state,r,acts) || state.pred_fail || state.ub_events || state.uninit || state.hang) return false;
    // E.g. a slime deletion can also change its neighbours' words; that needs its own complete engine plan.
    for(int i = 0; i < U6ObjList::N; ++i)
        if(i != r && before[i] != state.objw[i]) return false;
    Actor *ready_owner=NULL;
    std::vector<Obj *> ready_children;
    for(size_t i = 0; i < acts.size(); ++i)
    {
        const U6Combat::Act &a = acts[i];
        if(a.r < 0x100 || a.r >= U6ObjList::N || !rec_obj[a.r]) return false;
        if(a.kind == U6ObjectDamage::ACT_PARENT)
        {
            int st = a.w & 0x18;
            if(st == 8)
            {
                if(a.y < 0x100 || a.y >= U6ObjList::N || !rec_obj[a.y]) return false;
            }
            else if(st==0x18)
            {
                if(a.y<=0 || a.y>=0x100) return false;
                Actor *holder=am->get_actor((uint8)a.y);
                if(!holder || !rec_obj[r]->is_readied() || rec_obj[r]->parent!=holder
                   || (ready_owner && ready_owner!=holder)) return false;
                ready_owner=holder; ready_children.push_back(rec_obj[a.r]);
            }
            else if(st != 0x10 || a.y < 0 || a.y >= 0x100) return false;
        }
    }
    if(ready_owner)
    {
        std::reverse(ready_children.begin(),ready_children.end());
        if(!static_cast<U6Actor *>(ready_owner)->u6_can_ready_spill(rec_obj[r],ready_children)) return false;
    }
    return true;
}

bool U6ObjListBridge::object_damage_prepare(Obj *obj, int amount, Actor *viewer)
{
    if(!shadow) return false;
    if(cmd_on || !txns.empty()) { stop("object damage: inside another operation"); return false; }
    sync_payload(); verify();
    if(!shadow) return false;
    int r = obj_record(obj);
    if(r < 0x100 || u6_objw(obj) != m->objw[r] || u6_qword(obj) != m->qty[r])
        { stop("object damage: target payload / binding differs"); return false; }
    // 0x2C20F reads status[r] even for objects: it aliases flags[r-0x100] and can restore an out-of-table word.
    if(m->flags[r-0x100] & 4)
        { stop("object damage: hit status alias has bit4 (unsupported)"); return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int a = 0; a < 0x100; ++a)
    {
        std::list<Obj *> *parts = am->get_actor((uint8)a)->get_surrounding_obj_list();
        if(parts && std::find(parts->begin(),parts->end(),obj) != parts->end())
            { stop("object damage: target is linked to an actor body (unsupported)"); return false; }
    }
    int type = m->objw[r] & 0x3FF, frame = m->objw[r] >> 10;
    bool breaking = U6Combat::s16(amount) >= (m->qty[r] & 0xFF)
        && !(type >= 0x129 && type <= 0x12C && frame >= 12) && !(type == 0x62 && frame == 3);
    if(!breaking) return true;
    if(!object_damage_children(*m,r))
        { stop("object damage: actual contents differ from the contiguous model chain"); return false; }
    U6ObjList::Mem *trial = new U6ObjList::Mem(*m);
    const char *why = NULL;
    if(trial->find_stack(0x16,0x151,r) >= 0)
    {
        // [U6 orig] 0x2F698 ignores the viewed roster slot when the controlled actor is vehicle record 0.
        if(!Game::get_game()->get_player()->u6_aboard() && (trial->flags[r] & 0x18)   // aboard: ds:2C54 == ds:8E50 (§214)
           && (!viewer || !Game::get_game()->get_party()->contains_actor(viewer)))
            why = "contained trap viewer not in roster";
        int tr = trial->find_desc(r,0x151,0x16); // direct trigger and descendant deletion are intentionally distinct
        if(tr < 0 || !rec_obj[tr] || trial->first_child(tr) >= 0
           || (rec_obj[tr]->container && rec_obj[tr]->container->start())) why = "trap deletion / contents unsupported";
        if(!why && !trial->del(tr)) why = "trap deletion does not terminate";
    }
    if(!why && type != 0x7B)
    {
        std::vector<U6Combat::Act> acts;
        if(!object_damage_plan(*trial,r,acts)) why = "deletion / body / spill plan unsupported";
    }
    if(!why && (trial->pred_fail || trial->ub_events || trial->uninit || trial->hang)) why = "model query unsupported";
    delete trial;
    if(why) { stop(std::string("object damage: ")+why); return false; }
    return true;
}

bool U6ObjListBridge::object_damage_alive(Obj *obj, int r)
{
    if(!shadow) return false;
    if(obj_record(obj) != r || r < 0x100 || m->objw[r] == 0)
        { stop("object damage: effects changed the target lifetime"); return false; }
    return true;
}

bool U6ObjListBridge::object_damage_delete(Obj *obj, bool *deleted)
{
    *deleted = false;
    if(!shadow) return false;
    int r = obj_record(obj);
    if(r < 0x100 || cmd_on || !txns.empty()) { stop("object damage: invalid final deletion context"); return false; }
    sync_payload();
    if(!object_damage_children(*m,r))
        { stop("object damage: effects changed actual contents / contiguous model chain"); return false; }
    U6ObjList::Mem *trial = new U6ObjList::Mem(*m);
    std::vector<U6Combat::Act> acts;
    bool supported = object_damage_plan(*trial,r,acts);
    delete trial;
    if(!supported) { stop("object damage: effects changed the final deletion plan"); return false; }
    acts.clear();
    if(!U6ObjectDamage::erase(*m,r,acts) || model_broken())
        { stop("object damage: final model deletion failed"); return false; }
    bool gone = m->objw[r] == 0;
    attack_apply(acts,"object damage",false,true,NULL,false);
    *deleted = gone;
    return shadow;
}

void U6ObjListBridge::object_damage_end()
{
    if(shadow) verify();
}

/* [U6 orig] plan 109i-33: a lit torch of a party member after a nonzero roll in 0x13305 - its fuel (the count byte
 * ds:4EE4[2r], zero-extended) against the turns (a signed word, JG at 0x13436): more fuel keeps it lit, less by the
 * turns' low byte (0x1346C, the quality byte stays); else 0x1AC65(r) deletes it (the caller has printed "A torch
 * burned out."). The model's qty is not carried by sync_payload, so both counts change here. */
// [U6 orig] plan 109 §445: the split's square comes from the A record's position bytes (X / Y of a contained record);
// the new slime takes the actor free chain's head - its level byte (far ds:8E4C) is the slot's old one (0x1AA00 does not
// write it; 0x363E9's 1 for a slime is put back)
bool U6ObjListBridge::f4c_a_slime_pos(Actor *a, int &x, int &y, int &head, int &head_level)
{
    // (plan 109 §508: a map record too - the map slime's split; its record's square is the actor's)
    if(!shadow || !a) return false;
    const int r = a->get_actor_num();
    if(!f4c_contained.count(r) && (r < 0 || r >= 0x100 || (m->flags[r] & 0x18) != 0)) return false;
    x = m->X(r); y = m->Y(r); head = m->actor_free;
    Actor *h = head >= 0 && head < 0x100 ? Game::get_game()->get_actor_manager()->get_actor((uint8)head) : NULL;
    head_level = h ? h->get_level() : -1;
    return true;
}

// [U6 orig] 0x25D7F(y, x, r) for the split's square: the member's record moves, the leader is roster[2C54] (nuvie's
// player actor; aboard 0) - 1 / 0, or -1 (stopped)
int U6ObjListBridge::f4c_a_slime_can(Actor *a, int x, int y)
{
    if(!shadow || !a) return -1;
    bool fail = false;
    const int leader = Game::get_game()->get_player()->get_actor()->get_actor_num();
    int ok = res_can_move(*m, a->get_actor_num(), x, y, &fail, leader);
    if(fail) { stop("slime split: a tried square holds a record without an object"); return -1; }
    return ok ? 1 : 0;
}

// [U6 orig] 0x1A081 (in 0x1AA00): every living slime of the slots E0..FF takes its frame from the slimes on its four
// sides (0x19FFD: slots from E0, the level ds:2C5A, not dead) - N / E / S / W = 1 / 2 / 4 / 8; the contained bit is not read
void U6ObjListBridge::slime_frames()
{
    static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };   // ds:1A2 / 1AA at 0, 2, 4, 6
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int i = 0xE0; i < 0x100; i++)
    {
        if((m->objw[i] & 0x3FF) != 0x177 || (m->astat[i] & 0x10)) continue;
        int bits = 0;
        for(int k = 0; k < 4; k++)
        {
            const int x = m->X(i) + dx[k], y = m->Y(i) + dy[k];
            for(int j = 0xE0; j < 0x100; j++)               // 0x19FFD from E0, again from the match + 1 until a slime
                if(m->objw[j] != 0 && !(m->astat[j] & 0x10) && m->X(j) == x && m->Y(j) == y && m->Z(j) == m->level
                   && (m->objw[j] & 0x3FF) == 0x177)
                    { bits |= 1 << k; break; }
        }
        m->objw[i] = (m->objw[i] & 0x3FF) + (bits << 10);
        Actor *ac = am->get_actor((uint8)i);
        if(ac && ac->get_obj_n() == 0x177) ac->set_frame_n(bits);
    }
}

// [U6 orig] 0x2C14F(n, r) in its order on the model and nuvie, then 0x1A081; the new slime's record carries r's flags
// (0x08: contained) in a map run - nuvie hides it and marks it (f4c_slime)
bool U6ObjListBridge::f4c_a_slime_copy(Actor *n, Actor *r, int head_level)
{
    if(!shadow || !n || !r) return false;
    const int a = n->get_actor_num(), b = r->get_actor_num();
    if(a < 0xE0 || a >= 0x100 || (m->objw[a] & 0x3FF) != 0x177 || m->X(a) != n->get_x() || m->Y(a) != n->get_y())
        { stop("slime split: the new slime is not the model's actor record"); return false; }
    sync_payload();
    m->flags[a] = m->flags[b];
    m->qty[a] = m->qty[b];
    m->astat[a] = m->astat[b];
    n->u6_set_status_byte(r->u6_status_byte());
    n->set_strength(r->get_strength()); n->set_dexterity(r->get_dexterity()); n->set_intelligence(r->get_intelligence());
    n->set_magic(r->get_magic()); n->set_moves_left(0); n->set_exp(r->get_exp()); n->set_hp(r->get_hp());
    n->set_worktype(r->get_worktype()); n->u6_set_combat_mode_byte(r->get_combat_mode());
    sched_store.index[a] = sched_store.index[b];
    n->set_combat_target(r->get_combat_target());
    n->set_movement_flags(r->get_movement_flags());
    // plan 109 §508 (codex): nuvie's copy of ds:A0AB (charm / curse / invisible ...) - 0x2C14F copies record b's byte: for a
    // representation-A source that is the contained object's (m->flags[b], its location bits aside), not the hidden member's
    if((m->flags[b] & 0x18) != 0) n->u6_set_obj_flags_byte((uint8)(m->flags[b] & ~0x18));
    else n->u6_set_obj_flags_byte(r->u6_obj_flags_byte());
    if(head_level >= 0) n->set_level((uint8)head_level);
    slime_frames();
    // (plan 109 §508: a map slime's split - its flags carry no contained bit - stays shown; a contained record's split is hidden)
    if((m->flags[a] & 0x18) != 0)
    {
        n->hide();
        f4c_slime.insert(a);
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST slime split: record %d -> new slime %d at %d,%d,%d flags %02x status %02x word %04x level %d\n",
                b, a, m->X(a), m->Y(a), m->Z(a), m->flags[a], m->astat[a], m->objw[a], n->get_level());
    return true;
}

// [U6 orig] plan 109 §443: a ring / cloak among a representation-A record's children vanishes (13305:127-133: 0x194C:17A5,
// as a burned-out torch) - the record and nuvie's object in the A object go together
bool U6ObjListBridge::f4c_a_child_vanish(Obj *o)
{
    if(!shadow) return false;
    if(cmd_on || !txns.empty()) { stop("vanish: inside another operation"); return false; }
    const int r = obj_record(o);
    if(r < 0x100) { stop("vanish: the object has no record"); return false; }
    const unsigned gen = model_generation;
    bool deleted = false;
    bool ok = object_damage_delete(o, &deleted);
    if(ok) object_damage_end();
    if(!ok || !deleted || !shadow || gen != model_generation)
        { if(shadow) stop("vanish: the deletion was not made"); return false; }
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST vanish: record %d deleted\n", r);
    return true;
}

int U6ObjListBridge::torch_burn(Obj *o, int turns)
{
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("torch burn: inside another operation"); return -2; }
    int r = obj_record(o);
    if(r < 0x100)
        { stop("torch burn: the torch has no record"); return -2; }
    sync_payload();
    int fuel = m->qty[r] & 0xFF;
    if(fuel != (o->qty & 0xFF))
        { char b[120]; snprintf(b, sizeof(b), "torch burn: record %d fuel %d / nuvie %d", r, fuel, o->qty & 0xFF); stop(b); return -2; }
    if(fuel > (int)(sint16)(uint16)turns)
    {
        m->qty[r] = (m->qty[r] & 0xFF00) | ((fuel - turns) & 0xFF);
        o->qty = (o->qty & 0xFF00) | ((fuel - turns) & 0xFF);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST torch burn: record %d fuel %d -> model %d nuvie %d\n", r, fuel, m->qty[r] & 0xFF, o->qty & 0xFF);
        return 1;
    }
    const unsigned gen = model_generation;
    bool deleted = false;
    bool ok = object_damage_delete(o, &deleted);
    if(ok) object_damage_end();
    if(!ok || !deleted || !shadow || gen != model_generation)
        { if(shadow) stop("torch burn: the deletion was not made"); return -2; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST torch burn: record %d fuel %d burned out, deleted\n", r, fuel);
    return 0;
}

// [U6 orig] 0x35482, player Use (109f). Run the exact iterator/relocation once on a copy, then apply that result.
int U6ObjListBridge::passthrough_use(Obj *obj)
{
    if(!shadow) return -1;
    door_flush();
    if(!shadow) return -2;
    if(cmd_on || !txns.empty()) { stop("passthrough: inside another operation"); return -2; }
    sync_payload(); verify();
    if(!shadow) return -2;
    int r = obj_record(obj);
    if(r < 0x100 || (obj->obj_n != 0x116 && obj->obj_n != 0x118) || model_broken()
       || !object_damage_children(*m,r))
        { stop("passthrough: source / actual contents / model state differs"); return -2; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int a = 0; a < 0x100; ++a)
    {
        std::list<Obj *> *parts = am->get_actor((uint8)a)->get_surrounding_obj_list();
        if(!parts) continue;
        for(std::list<Obj *>::iterator i = parts->begin(); i != parts->end(); ++i)
        {
            int body = obj_record(*i);
            if(body == r || (body >= 0 && m->is_desc(r,body)))
                { stop("passthrough: source subtree is linked to an actor body"); return -2; }
        }
    }
    struct Message : U6Door::Callbacks
    {
        int msg; Message() : msg(0) {}
        void say(int value) { msg = value; }
    } message;
    U6ObjList::Mem *trial = new U6ObjList::Mem(*m);
    U6Door::State s; s.m = trial; s.cz = m->level; s.cb = &message;
    U6Door::passthrough(s,r);
    bool moved = !s.relocations.empty() && s.relocations[0].second >= 0;
    // pred_fail is a diagnostic, not a DOS variable. A defined -1 return is ignored by 35482: frame/text continue.
    bool expected_failure = s.relocations.size() == 1 && s.relocations[0].second == -1
        && trial->pred_fail == m->pred_fail + 1;
    bool bad = trial->ub_events || trial->uninit || trial->hang
        || (trial->pred_fail != m->pred_fail && !expected_failure);
    std::vector<U6Combat::Act> acts;
    if(moved)
    {
        U6Combat::Act a = { U6Combat::ACT_RELOC,r,trial->Z(r),trial->Y(r),trial->X(r),0 }; acts.push_back(a);
    }
    if(!s.changed.empty())
    {
        U6Combat::Act a = { U6Switch::ACT_OBJW,r,0,0,0,trial->objw[r] }; acts.push_back(a);
    }
    for(int i = 0; i < U6ObjList::N && !bad; ++i)
        if(i != r && m->objw[i] != trial->objw[i]) bad = true;
    if(!bad)
    {
        trial->pred_fail = m->pred_fail; // preserve the original's defined failed-move result, not a bridge stop
        *m = *trial;
    }
    delete trial;
    if(bad) { stop("passthrough: unsupported original query / relocation result"); return -2; }
    attack_apply(acts,"passthrough");
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST passthrough: record %d q %u first %d moved %d msg %x\n",r,(unsigned)obj->quality,s.first_record,(int)moved,message.msg);
    return shadow ? message.msg : -2;
}

// ---- plan 106: the chest / door trap and Use's "Not now!" ----------------------------------------------------------

int U6ObjListBridge::trap_find(Obj *lockable, Obj **trap)
{
    *trap = NULL;
    if(!shadow)
        return -1;
    int r = obj_record(lockable);
    if(r < 0)
        { stop("trap: the chest / door has no record"); return -1; }
    int t = m->find_stack(0x16, 0x151, r);              // 0x19FA2 + 0x19EF7: a direct child
    if(t < 0)
        return 0;
    if(!rec_obj[t])
        { stop("trap: the trap record has no object"); return -1; }
    *trap = rec_obj[t];
    return 1;
}

int U6ObjListBridge::trap_delete(Obj *lockable)
{
    if(!shadow)
        return -1;
    if(cmd_on)
        { stop("trap: inside another command"); return -1; }
    int r = obj_record(lockable);
    if(r < 0)
        { stop("trap: the chest / door has no record"); return -1; }
    sync_payload();
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    int tr = t->find_desc(r, 0x151, 0x16);              // 0x21B03 + 0x1B1EE
    bool spill = tr >= 0 && (t->first_child(tr) >= 0
        || (rec_obj[tr] && rec_obj[tr]->container && rec_obj[tr]->container->start()));
    size_t e0 = t->events.size();
    t->del(tr);
    const char *why = NULL;
    if(t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "trap: undefined behaviour in the model";
    else if(spill)
        why = "trap: the trap holds other records (a spill)";
    for(size_t e = e0; e < t->events.size() && !why; e++)
        if(t->events[e].kind != 'D' || t->events[e].recs.empty() || t->events[e].recs[0] != tr)
            why = "trap: deleting the trap changes more than its record (a spill)";
    if(!why && tr >= 0 && !rec_obj[tr])
        why = "trap: the trap record has no object";
    delete t;
    if(why)
        { stop(why); return -1; }
    if(tr < 0)
        return 0;
    m->del(tr);
    std::vector<U6Combat::Act> acts;
    U6Combat::Act d = { U6Combat::ACT_DEL, tr, 0, 0, 0, 0 }; acts.push_back(d);
    attack_apply(acts, "trap",false,true);
    return 1;
}

/* [U6 orig] Trap's 0x2319A (plan 109i-42 §181), after the caller's type test (0x62 or a door 0x129-0x12C): 0x19FA2(0x16,
 * 0x151, r) - a direct trap of quality 0x16 - means "No effect"; else 0x1B701(0x1601, 0x151, r) (add_stack: 0x151 is a
 * stackable type, a new record with flags 8 | 1 | 0x20 from 0x1A968, quality 0x16, count 1). nuvie's object is made after
 * the model and put into the container without stacking, inside a command transaction (the meat_add way). The original
 * ignores 0x1B701's result: an empty pool is a success without a trap. 1 done, 0 already trapped, -1 inactive / stopped. */
int U6ObjListBridge::spell_trap(Obj *lockable)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("trap spell: inside another operation"); return -1; }
    door_flush();                                        // txn_begin would do it after the checks
    if(!shadow) return -1;
    const unsigned gen = model_generation;
    sync_payload(); verify();
    if(!shadow || gen != model_generation) return -1;
    int r = obj_record(lockable);
    if(r < 0x100 || u6_objw(lockable) != m->objw[r] || bound_destroyed(lockable))
        { stop("trap spell: the target is not a bound record of the same word"); return -1; }
    int had = m->find_stack(0x16, 0x151, r);
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST trap spell: record %d direct trap %d\n", r, had);
    if(had >= 0) return 0;
    int n = contained_add(lockable, r, 0x1601, 0x151, "trap spell");
    if(n < 0) return -1;
    if(n == 0)
    {
        if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST trap spell: record %d - the pool is empty, no trap\n", r);
        return shadow ? 1 : -1;
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST trap spell: record %d trap record %d flags %x qty %x\n", r, n, m->flags[n], m->qty[n]);
    return shadow ? 1 : -1;
}

/* [U6 orig] plan 109i-42 §181 / §182: 0x1B701(qword, type, par) for a container record par (add_stack: state 8, flags | 1, and
 * 0x20 from 0x1A968) on a trial copy, then live; nuvie's object made after the model - the quantity as nuvie's loader keeps
 * it (a stackable's whole word, else the count byte), the raw status the model's flags - and put into par without stacking
 * inside a command transaction. The record (>= 0x100), 0 when the pool was empty (the callers ignore 0x1B701's result, as
 * the original does: no record, no object), -1 stopped. */
int U6ObjListBridge::contained_add(Obj *par, int r, int qword, int type, const char *what)
{
    char b[160];
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    int n = t->add_stack(qword, type, r);
    bool empty = n < 0 && pool_empty_only(*t);
    bool bad = (n < 0 && !empty) || t->pred_fail || t->ub_events || t->uninit || t->hang;
    int tn = n;
    delete t;
    if(bad) { snprintf(b, sizeof(b), "%s: undefined behaviour in the model (0x1B701)", what); stop(b); return -1; }
    n = m->add_stack(qword, type, r);
    if(empty)
    {
        if(n >= 0 || !pool_empty_only(*m)) { snprintf(b, sizeof(b), "%s: the live model differs from its copy (pool empty)", what); stop(b); return -1; }
        bind_events();
        return shadow ? 0 : -1;
    }
    if(n != tn || n < 0x100 || rec_obj[n] || (m->objw[n] & 0x3FF) != type)
        { snprintf(b, sizeof(b), "%s: the live model differs from its copy", what); stop(b); return -1; }
    ObjManager *om = Game::get_game()->get_obj_manager();
    Obj *o = new Obj();
    o->obj_n = type; o->frame_n = (m->objw[n] >> 10) & 0x3F;
    o->quality = (m->qty[n] >> 8) & 0xFF;
    o->qty = om->is_stackable(o) ? (m->qty[n] & 0xFFFF) : (m->qty[n] & 0xFF);   // nuvie's loader (ObjManager loadObj)
    o->status = m->flags[n];                             // as a loaded contained record's raw status; the location is nuvie_status
    txn_begin(U6OL_COMMAND);
    bool put = om->moveto_container(o, par, false);
    txn_end();
    if(!shadow) return -1;
    if(!put || o->get_container_obj() != par)
        { snprintf(b, sizeof(b), "%s: nuvie did not put the object into the container", what); stop(b); return -1; }
    bind(n, o);
    bind_events();
    if(u6_objw(o) != m->objw[n] || (o->qty & 0xFF) != (m->qty[n] & 0xFF) || o->quality != ((m->qty[n] >> 8) & 0xFF)
       || (o->status & 0xE6) != (m->flags[n] & 0xE6))
        { snprintf(b, sizeof(b), "%s: the new object differs from its record", what); stop(b); return -1; }
    verify();
    return shadow ? n : -1;
}

/* [U6 orig] Enchant's 0x24810 (plan 109i-42 §182), after the caller's tests (a staff 0x4E, not exactly 10 direct records,
 * a spell chosen): 0x1B701(spell << 8 | 1, 0x150, the staff) - 0x150 is not stackable, so one record with flags 0x29, count
 * 0, quality = the spell. 1 made (or the pool was empty), -1 inactive / stopped. */
int U6ObjListBridge::spell_enchant(Obj *staff, int spell)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("enchant: inside another operation"); return -1; }
    door_flush();
    if(!shadow) return -1;
    const unsigned gen = model_generation;
    sync_payload(); verify();
    if(!shadow || gen != model_generation) return -1;
    int r = obj_record(staff);
    if(r < 0x100 || (m->objw[r] & 0x3FF) != 0x4E || u6_objw(staff) != m->objw[r] || bound_destroyed(staff))
        { stop("enchant: the staff is not a bound record of the same word"); return -1; }
    int n = contained_add(staff, r, ((spell & 0xFF) << 8) | 1, 0x150, "enchant");
    if(n < 0) return -1;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST enchant: staff %d spell %d charge record %d flags %x qty %x\n", r, spell, n,
                n ? m->flags[n] : 0, n ? m->qty[n] : 0);
    return shadow ? 1 : -1;
}

/* [U6 orig] Untrap's 0x23148 (plan 109i-42 §181), after the type test: 0x19FA2(0x16, 0x151, r) - a direct trap - else "No
 * effect"; then 0x1AC65(0x21B03(0x16, 0x151, r)) - the first trap among the descendants (trap_find / trap_delete, plan
 * 106; a trap holding records is refused there). 1 deleted, 0 no trap, -1 inactive / stopped. */
int U6ObjListBridge::spell_untrap(Obj *lockable)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("untrap spell: inside another operation"); return -1; }
    const unsigned gen = model_generation;
    sync_payload(); verify();
    if(!shadow || gen != model_generation) return -1;
    Obj *trap = NULL;
    int k = trap_find(lockable, &trap);
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST untrap spell: record %d direct trap %d\n", obj_record(lockable), k > 0 ? obj_record(trap) : -1);
    if(k <= 0) return shadow ? k : -1;
    int d = trap_delete(lockable);
    if(!shadow || gen != model_generation) return -1;
    if(d != 1) { stop("untrap spell: the trap was not deleted"); return -1; }
    return 1;
}

int U6ObjListBridge::use_blocked(Obj *obj)
{
    if(!shadow)
        return -1;
    int r = obj_record(obj);
    if(r < 0)
        { stop("Use: the door has no record"); return -1; }
    if(tf.size() < 0x1C00)
        { stop("Use: no flags3 table"); return -1; }
    sync_payload();
    int t = m->objw[r] & 0x3FF;
    bool door = t >= 0x129 && t <= 0x12C;                // 0x21B69: ds:0EDA
    if(!door && t != 0x14E)
        return 0;
    int di = m->first_at(m->level, m->Y(r), m->X(r), &tf[0x800], &basetile[0]);   // 0x19C1A(X, Y, ds:2C5A)
    if(di < 0)
        { stop("Use: no first record on the door's square (the original reads record -1)"); return -1; }
    int t4 = m->objw[di] & 0x3FF;
    if(door)
    {
        if(t4 >= 0x129 && t4 <= 0x12C)
            return 0;
        int tile = basetile[t4] + (m->objw[di] >> 10);
        if(tile < 0 || tile >= 0x800)
            { stop("Use: the first record's tile is outside the tables"); return -1; }
        return (tf[0x1400 + tile] & 0x10) ? 0 : 1;
    }
    return t4 == 0x14E ? 0 : 1;
}

// ---- plan 107: boarding and leaving a vehicle --------------------------------------------------------------------

// record 0 carries a vehicle on the map while nuvie's party is aboard
// plan 109 S4b(d): 0x1A62D's pick for record 0 of a castle object's word - one part, placed and bound as actor 0's rear
bool U6ObjListBridge::word0_adopt(Actor *a0, const std::vector<int> &picks)
{
    char b[200];
    if(picks.size() != 1)
        { snprintf(b, sizeof(b), "record 0's 0x1A62D moved %d parts (not translated)", (int)picks.size()); stop(b); return false; }
    int r = picks[0];
    Obj *o = r >= 0x100 && r < U6ObjList::N ? rec_obj[r] : NULL;
    if(!o || destroyed_bound.count(o) || !o->is_on_map() || (m->flags[r] & 0x18) || (m->objw[r] & 0x3FF) != o->obj_n)
        { snprintf(b, sizeof(b), "record 0's 0x1A62D moved record %d without a bound map object", r); stop(b); return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int k = 1; k < 0x100; k++)
    {
        std::list<Obj *> *pl = am->get_actor((uint8)k)->get_surrounding_obj_list();
        if(pl && std::find(pl->begin(), pl->end(), o) != pl->end())
        {
            // [U6 orig] plan 109 §391: 0x1A62D has no owner test - another actor's part is moved all the same ("owner" is
            // only nuvie's body list): the object leaves that actor's list. The donor's own next 0x1A62D pick is
            // checked in actor_moved (a moved part that is not the mover's body: a typed stop)
            pl->remove(o);
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST record 0's 0x1A62D took actor %d's part (record %d): out of that actor's body list\n", k, r);
        }
    }
    std::list<Obj *> *l = a0->get_surrounding_obj_list();
    if(!l || std::find(l->begin(), l->end(), o) == l->end())
        a0->add_surrounding_obj(o);
    o->frame_n = m->objw[r] >> 10;
    if(o->x != m->X(r) || o->y != m->Y(r) || o->z != m->Z(r))
    {
        unsigned gen = model_generation;
        txn_begin(U6OL_MOVE, a0);
        bool placed = Game::get_game()->get_obj_manager()->move(o, m->X(r), m->Y(r), m->Z(r));
        if(gen != model_generation) return false;
        txn_end();
        if(!shadow) return false;
        if(!placed) { stop("record 0's picked part could not be placed on its record's square"); return false; }
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST record 0 picked part %d (type %x frame %d) at %d,%d,%d\n", r, o->obj_n, o->frame_n, o->x, o->y, o->z);
    return true;
}

// plan 109 S4b(d): the party inside an on-map record 0 whose word is not a vehicle's (section 225's reused castle object)
bool U6ObjListBridge::word0_aboard() const
{
    return Game::get_game()->get_party()->is_in_vehicle() && (m->flags[0] & 0x18) == 0 && !vehicle_aboard_model();
}

bool U6ObjListBridge::vehicle_aboard_model() const
{
    int t = m->objw[0] & 0x3FF;
    return Game::get_game()->get_party()->is_in_vehicle() && (m->flags[0] & 0x18) == 0
           && (t == 0x19C || t == 0x19E || t == 0x19F || t == 0x1A7);
}

static bool u6ol_vehicle_state(U6Vehicle::State &s, U6ObjList::Mem *mem, const std::vector<uint8> &tf,
                               const std::vector<uint16> &basetile, std::string &why)
{
    Game *game = Game::get_game();
    Party *party = game->get_party();
    ActorManager *am = game->get_actor_manager();
    s.m = mem; s.flags1 = &tf[0]; s.basetile = &basetile[0]; s.z = mem->level;
    s.n = party->get_party_size();
    if(s.n < 1 || s.n > 16) { why = "vehicle: party size"; return false; }
    for(int i = 0; i < s.n; i++)
    {
        Actor *a = party->get_actor(i);
        if(!a) { why = "vehicle: a party slot without an actor"; return false; }
        s.roster[i] = a->get_actor_num();
    }
    for(int i = 0; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(!a) continue;
        s.base_w[i] = a->get_u6_saved_word();
        s.move_flags[i] = a->get_movement_flags();
    }
    s.hp0 = am->get_actor(0) ? am->get_actor(0)->get_hp() : 0;
    return true;
}

namespace {
/* [U6 orig] plan 107c: one run of the gathering 0x183B2(2) on a model (the copy draws the random numbers, the live run
 * replays them). The arrays are nuvie's actor values; the movement flags are the vehicle state's. */
// plan 109 §494 (codex follow-up): a refused 0x1B26F leaves the record where it was; one still contained (0x18) cannot be
// projected onto nuvie's actor by the apply loops (they place and show it) - not translated, a named stop. §495: nor one
// left on the parking levels 0xE / 0xF (an actor there is not a map actor in nuvie). §496 G1: a representation-A member
// (F4c-1: its record a contained object, nuvie's actor hidden) refused while still contained - 0x1B26F's 0x4C refusal
// (U6ObjList.h relocate) - stays A: the apply loops leave its actor hidden where it is (f4c_contained)
static bool gather_refused_contained(const U6Gather::State &g, const U6ObjList::Mem *x, const std::map<int, Obj *> &fa)
{
    for(size_t i = 0; i < g.refused.size(); i++)
    {
        const int r = g.refused[i];
        if(r < 0 || r >= U6ObjList::N)
            continue;
        if((x->flags[r] & 0x18) && !fa.count(r))
            return true;
        if(!(x->flags[r] & 0x18) && x->Z(r) >= 0xE)
            return true;
    }
    return false;
}

struct GatherRun : public U6Gather::Callbacks, public U6Facing::Callbacks
{
    U6ObjListBridge::CallOwner owner;
    U6ObjListBridge *b;
    U6ObjList::Mem *s;
    U6Gather::State g;
    U6Facing::State fs;
    std::vector<int> *draws;
    size_t at;
    bool replay, fail, damage, blocks;
    // plan 109i-40b: the live sequence's update is nuvie's own 0x1838C (seq_update) with the model's own movement flags,
    // tile damage and 06E6 put back meanwhile; reset: the skiff exit's 0x2B1AC (0x2732F) comes right before it
    bool native_update, reset, copy;
    uint8_t *mf_out; void (*td_out)(void *, int); void *tc_out; int k_out;
    int leader;
    uint16_t f17a3;
    uint8_t f033c;
    uint8_t mpts[0x100], dex[0x100], wt[0x100], bo[0x200];
    U6Facing::Facing *face_;
    // plan 109i-42 §59: fresh - the copy is a structural preflight with its own random numbers (rand() untouched), the live
    // run draws in place and runs 0x1B578's 0x12F9B where the original does (between the walk's / formation's draws);
    // hazard_gather: the run is a gathering walk (its next round's wake-up reads bo, refreshed after a hazard - §61)
    bool fresh, pre, hazard_gather, hazards, aboard;   // pre: the preflight copy (own random numbers, no hazards)
    bool sel_update;                                    // plan 109i-42 §75: update() is 0x13B62's 0x13AE6(0) inside a death
    bool step_form;                                     // plan 109i-42 §124: the run (trial or live) is the step's 0x26F03
    bool aborted_run;                                   // §126: a refused corpser escape hit ended it
    bool rider_party;                                   // §131: a horse rider takes part (gather_hazard moves no back)
    bool pre_hazard;                                    // §131: the trial met a hazard / corpser escape it cannot take
    bool corpser_ran;                                   // §132: a live corpser escape ran Lua (an effect, as a hazard)
    std::set<int> dead_riders;                          // §134: riders the live run's hazards killed (dismounted by 0x2B5A4)
    // §132/§133: the riders' head records - a hazard / corpser escape is taken while the victim is not a rider
    // (gather_hazard puts every rider's head and back on the run's squares first, §133)
    std::vector<int> rider_heads;
    bool riders_unchanged(int victim) const
    {
        for(size_t i = 0; i < rider_heads.size(); i++)
            if(rider_heads[i] == victim) return false;
        return true;
    }
    bool allow_avatar, avatar_path;                     // plan 109i-42 §84: the selected Avatar's death may resurrect inside
    U6Vehicle::State *vsp;                              // the vehicle state whose roster copy follows g's (plan 109i-42 §68)
    // plan 109i-42 §115: the boarding's vehicle record r, which 0x2722E reads and deletes after the walk - a resurrection
    // inside the walk must leave it the same object (keep_rec < 0: no such record)
    int keep_rec, keep_w, keep_x, keep_y, keep_z;
    bool keep_failed = false;                           // plan 109i-42 §225: r left the window and was reused (0x2722E goes on)
    bool keep_freed = false;                            // plan 109 §512: r left the window and stays free (0x2722E goes on)
    Obj *keep_obj;
    uint32_t lcg;
    std::string hz_why;
    GatherRun() : owner(U6ObjListBridge::get()), b(0), s(0), draws(0), at(0), replay(false), fail(false), damage(false), blocks(false), native_update(false), reset(false), copy(false),
                  mf_out(0), td_out(0), tc_out(0), k_out(0), leader(0), last_danger(false), f17a3(0),
                  f033c(0), face_(0), fresh(false), pre(false), hazard_gather(false), hazards(false), aboard(false), sel_update(false), step_form(false), aborted_run(false), rider_party(false), pre_hazard(false), corpser_ran(false), allow_avatar(false), avatar_path(false), vsp(0),
                  keep_rec(-1), keep_w(0), keep_x(0), keep_y(0), keep_z(0), keep_obj(0), lcg(0x10942) {}
    ~GatherRun() { delete face_; }
    void setup(U6ObjListBridge *br, U6ObjList::Mem *mem, U6Vehicle::State &vs, const std::vector<uint8> &tf,
               const std::vector<uint16> &bt, std::vector<int> *d, bool rep_)
    {
        b = br; owner = U6ObjListBridge::CallOwner(br); s = mem; draws = d; replay = rep_; vsp = &vs;
        Game *game = Game::get_game();
        ActorManager *am = game->get_actor_manager();
        GameClock *clock = game->get_clock();
        for(int i = 0; i < 0x100; i++)
        {
            Actor *a = am->get_actor((uint8)i);
            mpts[i] = a ? (uint8_t)a->get_moves_left() : 0;
            dex[i] = a ? a->get_dexterity() : 0;
            wt[i] = a ? a->get_worktype() : 0;
            bo[2 * i] = vs.base_w[i] & 0xFF; bo[2 * i + 1] = (vs.base_w[i] >> 8) & 0xFF;
        }
        g.m = mem; g.tf1 = &tf[0]; g.base = &bt[0]; g.move_flags = vs.move_flags; g.mpts = mpts; g.dex = dex; g.wt = wt;
        g.base_obj = bo; g.n = vs.n;
        for(int i = 0; i < 16; i++) g.roster[i] = vs.roster[i];
        g.f17ab = 0;                                     // [U6 orig] ds:17AB: initialised 0, never written (only 0x29322 reads it)
        g.f17b2 = br->d17b2 & 0xFFFF; g.f17b4 = 0; g.f17a3 = 0;   // ds:17B2 inherited inside a hazard (plan 109i-42 §116)
        if(g.f17b2 != 1 && getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST gathering run set up with 17B2 %d (inside a walk's hazard)\n", g.f17b2);
        g.f2cc2 = 0;                                     // [U6 orig] 0x2722E's 0x2B1AC has ended combat mode before
        g.f2c63 = clock->get_timer(7); g.f2c66 = clock->get_timer(10);   // ds:2C63 / 2C66 = timers 7 / 10
        g.cb = this;
        Actor *p = game->get_player()->get_actor();
        leader = p ? p->get_actor_num() : vs.roster[0];  // roster[ds:2C54]: the selected member
        // ds:2C54 (aboard: party count), independent signed solo slot ds:2CC3; ds:2CC4 = Party::u6_saved_wt (plan 109i-42 ds2CC4)
        g.d2c54 = vs.n;
        for(int i = 0; i < vs.n; i++) if(vs.roster[i] == leader) g.d2c54 = i;
        {   // plan 109 §379: the selected slot itself when the leader is twice in the roster
            const int sl = game->get_player()->u6_selected_slot();
            if(sl >= 0 && sl < vs.n && vs.roster[sl] == leader) g.d2c54 = sl;
        }
        if(game->get_player()->u6_aboard()) g.d2c54 = vs.n; // plan 109 S15b-2b: the runtime alias too
        // [U6 orig] plan 109 §469: the arrest aboard - nuvie selected roster[0] before its teleport, the original's 2C54 is
        // still the aboard slot: 0x185BE's 0x13B62 -> 0x13AE6(0) recentres on roster[0] and runs 0x1838C there
        if(br->arrest_aboard) g.d2c54 = vs.n;
        g.d2cc3 = (uint8)game->get_player()->u6_solo_member(); g.d2cc4 = game->get_party()->u6_saved_worktype();
        fs.ol = mem; fs.tf1 = &tf[0]; fs.tf2 = &tf[0x800]; fs.base = &bt[0]; fs.move_flags = vs.move_flags;
        fs.status = mem->astat; fs.f17a3 = &f17a3; fs.f033c = &f033c; fs.cz = mem->level; fs.cb = this; fs.uninit = 0;
        face_ = new U6Facing::Facing(fs);
        vs.g = &g;
    }
    // U6Gather::Callbacks
    bool last_danger;
    // [U6 orig] plan 109i-42 §49: 0x25D7F reads roster[ds:2C54] each time (0x25DD5) - after 0x13B62's 0x13AE6(0) slot 0
    int can_move(int a, int x, int y)
    {
        int sel = (g.d2c54 >= 0 && g.d2c54 < g.n) ? g.roster[g.d2c54] : leader;
        return b->gather_can_move(*s, a, x, y, g.f17b2, g.f17b4, sel, g.move_flags, &fail, &last_danger);
    }
    int danger() { return last_danger ? 1 : 0; }
    void face(int a, int dir)
    {
        if(step_form && !pre)
        {
            // plan 109i-42 §124: a stop / reset in the formation move's hazard ends the run here (self-test injection point)
            b->selftest_player_phase("formation-move-after");
            owner.require();
        }
        f17a3 = g.f17a3; face_->face(dir, a); g.f17a3 = f17a3; if(fs.uninit) fail = true;
    }
    void door(int a, int) { if(!(s->astat[a] & 0x80)) fail = true; }   // 0x27D71 acts for a non-party roster actor only
    int random(int a, int c)
    {
        if(fresh)
        {
            int lo = a < c ? a : c, hi = a < c ? c : a;
            if(pre)
                { lcg = lcg * 1103515245u + 12345u; return lo + (int)((lcg >> 16) % (uint32_t)(hi - lo + 1)); }
            return lo + NUVIE_RAND() % (hi - lo + 1);
        }
        if(replay)
        {
            if(at >= draws->size()) { fail = true; return a; }
            return (*draws)[at++];
        }
        int lo = a < c ? a : c, hi = a < c ? c : a;
        int r = lo + NUVIE_RAND() % (hi - lo + 1);
        draws->push_back(r);
        return r;
    }
    int map_tile(int x, int y, int z) { return b->terrain_tile(*s, z, y, x); }
    bool formation_aborted() { return aborted_run; }
    /* [U6 orig] plan 109i-42 §126: 0x26D19 for a corpser-held member of the step's 0x26F03. The trial (structural, no Lua)
     * takes the escape; the live run puts nuvie's party on the run's squares and runs Lua actor_corpser_regurgitation
     * there (gather_hazard's corpser mode, the death hooks as tile_damage: a lethal hit compacts the run's roster at once,
     * no member_done for it), then the member's movement points / WT / word / flags come back into the run */
    int corpser(int a)
    {
        if(!step_form)
            return -1;
        if(pre)
            { g.move_flags[a] &= 0xEF; return 0; }
        if(!fresh || a <= 0 || a >= 0x100)
            return -1;
        // plan 109i-42 §134: a held rider too (§133 put its back on the run's square); only its death is refused (below)
        const bool rider_victim = rider_party && !riders_unchanged(a);
        corpser_ran = true;
        owner.require();
        auto fn0 = b->gd_fn; auto pre0 = b->gd_pre; void *ctx0 = b->gd_ctx;
        int k17b2 = b->d17b2;
        b->d17b2 = g.f17b2;
        CallCleanup restore(owner, [=]() { b->gd_fn = fn0; b->gd_pre = pre0; b->gd_ctx = ctx0; b->d17b2 = k17b2; });
        b->gd_fn = GatherRun::death; b->gd_pre = GatherRun::death_pre; b->gd_ctx = this;
        bool ok = b->gather_hazard(a, g.move_flags, mf_out, td_out, tc_out, k_out, g.roster, g.n, aboard, true);
        owner.require();
        restore.restore();
        if(!hz_why.empty())
            { fail = true; return 1; }
        Actor *ac = Game::get_game()->get_actor_manager()->get_actor((uint8)a);
        if(rider_victim && ok && (!ac || !ac->is_alive()))
            dead_riders.insert(a);                       // plan 109i-42 §134: 0x2B5A4 dismounted it; by actor (record reuse)
        if(ac)
        {
            mpts[a] = (uint8_t)ac->get_moves_left();
            wt[a] = ac->get_worktype();
            uint16 w = ac->get_u6_saved_word(); bo[2 * a] = w & 0xFF; bo[2 * a + 1] = (w >> 8) & 0xFF;
        }
        if(!ok)
            { aborted_run = true; return 2; }
        if(!(g.move_flags[a] & 0x10))
            { s->dat17b0 = 1; return 0; }                // [U6 orig] 0x26DAB: ds:17B0 = 1 after the escape
        return 1;
    }
    void dismount(int) { fail = true; }                  // the engine dismounted the riders before (plan 108b)
    void update()
    {
        owner.require();
        if(sel_update)
        {
            // [U6 orig] plan 109i-42 §75: 0x13AE6(0) inside the selected member's death (0x2C4DD): nuvie's selection goes to
            // roster[0] (Party::u6_party_mode: the ds:2CC4 restore / snapshot, WT 2 for it, 1 for the others as 0x13B62's
            // loop - the dying member is still in both rosters - and the centre override released), then the update 0x1838C at
            // roster[0]'s square is nuvie's own (seq_update: the model's window and cache refresh with it); 0340 / 033B,
            // 0x16125(0) (the status pointer) and EBF3 are the engine's
            Game::get_game()->get_party()->u6_party_mode();
            // plan 109i-42 ds2CC4: the model's 0x13B62 has made its ds:2CC4 already; nuvie's must give the same
            if(Game::get_game()->get_party()->u6_saved_worktype() != (g.d2cc4 & 0xFF))
                { hz_why = "0x13B62 inside the selected member's death: nuvie's ds:2CC4 differs from the model's"; fail = true; return; }
            if(!b->seq_update(s, mf_out, td_out, tc_out, k_out, g.cx, g.cy, g.cz, false))
                fail = true;
            owner.require();
            return;
        }
        if(copy)
            { b->copy_update(*s, g.cz, g.cy, g.cx); return; }
        if(!native_update)
            { if(!b->gather_update(*s, g.cz, g.cy, g.cx)) blocks = true; return; }
        bool ok = b->seq_update(s, mf_out, td_out, tc_out, k_out, g.cx, g.cy, g.cz, reset);
        owner.require(); // false alone lets U6Gather resume the borrowed (possibly freed) Mem
        if(!ok) { fail = true; return; }
        if(reset)
        {
            // [U6 orig] 0x2B1AC wrote the worktypes the walk reads (0x2936B)
            ActorManager *am = Game::get_game()->get_actor_manager();
            for(int i = 0; i < 0x100; i++)
                { Actor *a = am->get_actor((uint8)i); if(a) wt[i] = a->get_worktype(); }
            g.d2cc4 = Game::get_game()->get_party()->u6_saved_worktype();   // and its ds:2CC4 (0x2B272)
        }
    }
    /* [U6 orig] plan 109i-42 §84: after 0x1890C returned into the walk, 0x183B2 / 0x29046 go on reading the globals the
     * resurrection rewrote - the roster and its count (0x1EF66 appends the raised, nuvie's Party), the worktypes, movement
     * points, DEX, saved words and movement flags (the array's contents: g / fs / the vehicle state share it), the centre
     * and level (0x18668's destination), 2C54 = 0 / 2CC3 = FF (0x13B62), the timers. The round, the slot index, the walk's
     * own locals, 17B2 / 17B4 and the accumulated errors stay. */
    /* [U6 orig] plan 109i-42 §115: 0x18668(0)'s 0x1838C inside the resurrection moves the window (0x1C636): an outgoing
     * block's temporary objects are cleaned (0x1AE6A), its map records go back to the free chain (0x1BD48) and the castle's
     * blocks may reuse them. 0x2722E then copies objw[r] into record 0 and deletes r (0x2735C..0x27421) - translated only
     * while r is still the vehicle (bound both ways, not destroyed by nuvie, the same word and square); otherwise the
     * boarding's tail is skipped (undefined: U6Vehicle::board returns before r) and the run stops */
    bool kept_record_same()
    {
        if(keep_rec < 0)
            return true;
        b->bind_pending();
        if(!keep_obj || b->bound_destroyed(keep_obj) || b->obj_record(keep_obj) != keep_rec || b->record_obj(keep_rec) != keep_obj)
            return false;
        return (s->flags[keep_rec] & 0x18) == 0 && s->objw[keep_rec] == keep_w && s->X(keep_rec) == keep_x
               && s->Y(keep_rec) == keep_y && s->Z(keep_rec) == keep_z;
    }
    void resync_after_resurrection()
    {
        Game *game = Game::get_game();
        ActorManager *am = game->get_actor_manager();
        Party *party = game->get_party();
        int n = party->get_party_size();
        if(n < 1 || n > 16)
            { hz_why = "after the resurrection inside the walk: a party size outside 1..16"; return; }
        for(int i = 0; i < n; i++)
            g.roster[i] = party->get_actor(i)->get_actor_num();
        for(int i = n; i < 16; i++)
            g.roster[i] = 0;
        g.n = n;
        // (the model's ds:3533 copy is not kept by the bridge - every run builds its roster from nuvie's party, as setup)
        if(vsp)
        {
            for(int i = 0; i < 16; i++) vsp->roster[i] = g.roster[i];
            vsp->n = n;
        }
        for(int i = 0; i < 0x100; i++)
        {
            Actor *a = am->get_actor((uint8)i);
            mpts[i] = a ? (uint8_t)a->get_moves_left() : 0;
            dex[i] = a ? a->get_dexterity() : 0;
            wt[i] = a ? a->get_worktype() : 0;
            uint16 w = a ? a->get_u6_saved_word() : 0;
            bo[2 * i] = w & 0xFF; bo[2 * i + 1] = (w >> 8) & 0xFF;
            if(g.move_flags) g.move_flags[i] = a ? a->get_movement_flags() : 0;
        }
        g.cx = s->ctr_x; g.cy = s->ctr_y; g.cz = s->level;
        g.d2c54 = 0; g.d2cc3 = 0xFF; g.d2cc4 = party->u6_saved_worktype();   // 0x13B62 / 0x2B1AC wrote it (ds2CC4)
        g.f2c63 = game->get_clock()->get_timer(7); g.f2c66 = game->get_clock()->get_timer(10);
        fs.cz = s->level;
        b->hz_home.clear();
    }
    /* [U6 orig] plan 109i-42 §68: 0x2C4A2..0x2C525 for a party member a hazard kills inside this run (actor_dies calls
     * this between 0x2B5A4 and 0x1AFFA): roster[0] stays; otherwise its slot di - 2CC3 (signed) one down when >= di,
     * 2C54 == di runs 0x13B62 there (plan 109i-42 §75: its 0x13AE6(0) - the centre = roster[0], 0x1838C - before the
     * compaction; actor_dies has put the death look on nuvie's objects first, death_pre), 2C54 one down
     * when > di, roster[di..] and the count shifted (the copy reaches the tail roster[n], 0x2C4F1..0x2C51F) in the run,
     * its vehicle state and the model's own roster copy, 033A = 1. A selected Avatar's death (0x2C559 0x2A8DA ->
     * 0x2A86A, the resurrection inside the run) is not translated either. */
    static void death(void *ctx, int a)
    {
        GatherRun *gr = (GatherRun *)ctx;
        gr->owner.require();
        U6Gather::State &g = gr->g;
        if(!(gr->s->astat[a] & 0x80) || g.n < 1)
            return;
        if(g.roster[0] == a)
        {
            if((g.d2c54 & 0xFF) != 0)
                return;
            // [U6 orig] plan 109i-42 §84: 0x2C559 0x2A8DA -> 0x2A90C -> 0x2A86A -> 0x1890C run inside this hit (Lua actor_hit,
            // after the corpse); translated for a down ladder's, a 0x18668(1)'s and a boarding's walk (§87 / §88 / §115) - the
            // relocation onto the centre (0x184ED..0x1850D) and the round's steps (0x29317's 0x29046 / 0x291E0, 0x18528's
            // 0x29046, §116: their tails after 0x1B26F run on the raised state, the nested runs read ds:17B2 = 0)
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST gathering Avatar death: in_walk %d in_force %d aboard %d 17B2 %d\n", (int)g.in_walk, (int)g.in_force, (int)gr->aboard, g.f17b2);
            if(gr->allow_avatar && (g.in_force || g.in_walk) && !gr->aboard)
                { gr->avatar_path = true; gr->b->gather_avatar = 1; }
            // [U6 orig] plan 109i-42 §224: the walk of an aboard switch - the original's party left the old vehicle in
            // 0x274B5(1); nuvie stays on foot after this hit (aboard_promote, gather_hazard's cleanup)
            else if(gr->allow_avatar && (g.in_force || g.in_walk) && gr->aboard && gr->replay)
                { gr->avatar_path = true; gr->b->gather_avatar = 1; gr->b->aboard_promote = true; }
            else
                gr->hz_why = "the selected Avatar died in the gathering / formation (0x2A8DA -> 0x2A86A inside it: not translated)";
            return;
        }
        int di = -1;
        for(int i = 1; i < g.n; i++)
            if(g.roster[i] == a) { di = i; break; }
        if(di < 0)
            return;
        if((int)(int8_t)(g.d2cc3 & 0xFF) >= di)
            g.d2cc3 = (g.d2cc3 - 1) & 0xFF;
        if((g.d2c54 & 0xFF) == di)
        {
            // [U6 orig] 0x2C4DD 0x13B62 (plan 109i-42 §75). An update already running (seq_upd is not nesting-safe) is not
            // translated. [U6 orig] plan 109 §512: roster[0]'s record off the run's level (parked on 0xF) puts the centre's
            // level there (0x13B41..0x13B4B) - the model's 0x13AE6(0) / 0x1838C do it as the original (level 0xF: the
            // terrain read past the map file is ignored, 01C6 = 1; no block is read)
            if(gr->b->in_seq_update())
                { gr->hz_why = "the selected member died inside an update (0x13B62's 0x1838C nested: not translated)"; return; }
            // [U6 orig] 0x2C4C6..: ds:2CC3 one down (above) comes before 0x13B62 - nuvie's own solo slot goes down only when
            // its Party::remove_actor runs after this callback, so it is taken down here first (plan 109i-42 ds2CC4)
            Player *pl = Game::get_game()->get_player();
            if(pl->u6_solo_member() >= di)
                pl->u6_remove_party_slot((uint8)di);
            gr->sel_update = true;
            U6Gather::party_mode(g);                     // WT, 2C54 = 0, the centre = roster[0], update(), 2CC3 = FF
            gr->sel_update = false;
            if(gr->fail || !gr->b->active())
                { if(gr->hz_why.empty()) gr->hz_why = "0x13B62's update inside the selected member's death was refused"; return; }
            // [U6 orig] plan 109 §512: that update wrote the vehicle's block out (0x1BD48 / 0x1BA62: word 0, the record on the
            // free chain) - 0x2722E goes on reading and deleting r (objw[0] = 0). A record reused or deleted instead: not translated
            if(gr->keep_rec >= 0 && !gr->kept_record_same())
            {
                int kr = gr->keep_rec;
                bool isfree = false;
                for(int c = gr->s->obj_free, n2 = 0; c >= 0 && c < U6ObjList::N && n2 < U6ObjList::N; c = gr->s->nxt[c], n2++)
                    if(c == kr) { isfree = true; break; }
                if(isfree && kr >= 0x100 && !gr->b->record_obj(kr) && gr->s->objw[kr] == 0)
                    gr->keep_freed = true;
                else
                    { gr->hz_why = "the selected member's death in the boarding walk: the vehicle record was reused or deleted (not translated)"; gr->g.undefined = true; return; }
            }
            gr->b->death_keep_wt = a;                    // 0x13BD1's WT 1 stays (no later write, 0x2C556..0x2C8BC)
        }
        if((g.d2c54 & 0xFF) > di)
            g.d2c54 = (g.d2c54 - 1) & 0xFF;
        int n = g.n;
        for(int k = di; k < n; k++)
            g.roster[k] = k + 1 < 16 ? g.roster[k + 1] : 0;
        g.n = n - 1;
        if(gr->vsp && gr->vsp->n == n)
        {
            for(int k = di; k < n; k++)
                gr->vsp->roster[k] = k + 1 < 16 ? gr->vsp->roster[k + 1] : 0;
            gr->vsp->n = n - 1;
        }
        for(int k = di; k < n && k < 16; k++)
            gr->s->roster[k] = k + 1 < 16 ? gr->s->roster[k + 1] : 0;
        gr->s->dat033a = 1;
    }
    // plan 109i-42 §75: actor_dies asks before death's call whether this death runs 0x13B62 (the selected member, 2C54 == di)
    static bool death_pre(void *ctx, int a)
    {
        GatherRun *gr = (GatherRun *)ctx;
        gr->owner.require();
        U6Gather::State &g = gr->g;
        if(!(gr->s->astat[a] & 0x80) || g.n < 1 || g.roster[0] == a)
            return false;
        for(int i = 1; i < g.n; i++)
            if(g.roster[i] == a)
                return (g.d2c54 & 0xFF) == i;
        return false;
    }
    // U6Facing::Callbacks (the facing's random draws go through the same record)
    static void tile_damage(void *ctx, int r)
    {
        GatherRun *gr = (GatherRun *)ctx;
        gr->owner.require();
        if(r >= 0x100 || !gr->b->gather_damaging(*gr->s, r))
            return;
        if(!gr->fresh)
            { gr->damage = true; return; }
        // plan 109i-42 §134: a rider victim too (§133 put its back on the run's square); only its death is refused (below)
        const bool rider_victim = gr->rider_party && !gr->riders_unchanged(r);
        if(gr->pre || gr->fail || !gr->hz_why.empty())
            return;                                      // the preflight cannot know the hit (§59)
        int st0 = gr->s->astat[r];
        gr->hazards = true;
        bool ts0 = gr->b->tele_started;                  // a resurrection's own teleport rewrites it (§84)
        int avatar0 = gr->b->gather_avatar;
        auto fn0 = gr->b->gd_fn; auto pre0 = gr->b->gd_pre; void *ctx0 = gr->b->gd_ctx;
        int k17b2 = gr->b->d17b2;
        gr->b->d17b2 = gr->g.f17b2;                      // plan 109i-42 §116: what a run set up inside the hazard reads
        CallCleanup restore(gr->owner, [=]() {
            gr->b->gd_fn = fn0; gr->b->gd_pre = pre0; gr->b->gd_ctx = ctx0; gr->b->d17b2 = k17b2;
            if(gr->avatar_path) { gr->b->gather_avatar = avatar0; gr->b->tele_started = ts0; }
        });
        gr->b->gd_fn = GatherRun::death; gr->b->gd_pre = GatherRun::death_pre; gr->b->gd_ctx = gr;
        bool ok = gr->b->gather_hazard(r, gr->g.move_flags, gr->mf_out, gr->td_out, gr->tc_out, gr->k_out, gr->g.roster, gr->g.n, gr->aboard);
        gr->owner.require(); // Lua has returned: unwind before touching any old run/table
        restore.restore();
        if(gr->avatar_path)
        {
            gr->avatar_path = false;
            gr->b->gather_avatar = 0;
            gr->b->tele_started = ts0;
            Actor *av = Game::get_game()->get_actor_manager()->get_actor(1);
            if(gr->hz_why.empty() && (!ok || !gr->b->active() || !av || !av->is_alive()))
                gr->hz_why = "the selected Avatar's death in the walk: the resurrection 0x1890C inside it was refused";
            if(gr->hz_why.empty())
                gr->resync_after_resurrection();
            if(gr->hz_why.empty() && !gr->kept_record_same())
            {
                // [U6 orig] plan 109i-42 §225: 0x2722E reads and deletes r whatever it is now - another record that reused it
                // goes on (the boarding takes its word); a record back in the free chain is the original's undefined 0x1AC65
                int kr = gr->keep_rec;
                bool isfree = false;
                for(int c = gr->s->obj_free, n2 = 0; c >= 0 && c < U6ObjList::N && n2 < U6ObjList::N; c = gr->s->nxt[c], n2++)
                    if(c == kr) { isfree = true; break; }
                if(isfree)
                    gr->hz_why = "the selected Avatar's resurrection in the boarding walk: the vehicle record went back to the free chain (0x2722E's 0x1AC65 on a free record: undefined)";
                else if(kr < 0x100 || !gr->b->record_obj(kr) || gr->b->record_obj(kr) == gr->keep_obj)
                    gr->hz_why = "the selected Avatar's resurrection in the boarding walk: the vehicle record left the window or was deleted / reused (0x2722E then deletes another record: not translated)";
                else
                    gr->keep_failed = true;
                if(!gr->hz_why.empty())
                    gr->g.undefined = true;
            }
        }
        if(!gr->hz_why.empty())
            { gr->fail = true; return; }
        if(!ok)
            { gr->hz_why = "a hazard in the gathering / formation (0x12F9B) was refused"; gr->fail = true; return; }
        if(rider_victim)
        {
            Actor *rv = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
            if(!rv || !rv->is_alive())
                gr->dead_riders.insert(r);                // plan 109i-42 §134: 0x2B5A4 dismounted it; by actor (record reuse)
        }
        // [U6 orig] plan 109i-42 §61: a member the hazard put to sleep gets its word back from ds:8C30 in the next round
        // (0x183B2's wake-up) - the sleep (0x2B60B, nuvie's sleep look) has written that word on the actor: the run's copy
        // follows it
        Actor *ac = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
        if(ac)
        {
            uint16 w = ac->get_u6_saved_word(); gr->bo[2 * r] = w & 0xFF; gr->bo[2 * r + 1] = (w >> 8) & 0xFF;
            gr->wt[r] = ac->get_worktype();               // a hit turns a fleeing member to assault (WT 9 -> 8)
        }
        (void)st0;
    }
};
}

// [U6 orig] 109g: the vehicle's 1AC65 must spill every actual direct child before the engine deletes it.
bool U6ObjListBridge::vehicle_cargo_check(U6ObjList::Mem &before, int source, const U6Vehicle::State &out, std::string &why)
{
    if(source < 0x100 || !record_obj(source) || !object_damage_children(before,source))
        { why = "vehicle: actual cargo differs from the contiguous original subtree"; return false; }
    std::set<int> wanted, moved;
    for(int c = before.nxt[source]; c >= 0 && (before.flags[c] & 0x18) && before.is_desc(source,c); c = before.nxt[c])
        if(before.parent(c) == source) wanted.insert(c);
    for(size_t i = 0; i < out.cargo.size(); ++i)
    {
        int r = out.cargo[i].r;
        if(r < 0x100 || !record_obj(r) || !moved.insert(r).second)
            { why = "vehicle: cargo contains an actor / missing or repeated object"; return false; }
    }
    if(wanted != moved)
        { why = "vehicle: gathering interposed a record in the cargo subtree"; return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int a = 0; a < 0x100; ++a)
    {
        std::list<Obj *> *body = am->get_actor((uint8)a)->get_surrounding_obj_list();
        for(std::list<Obj *>::iterator i = body ? body->begin() : std::list<Obj *>::iterator(); body && i != body->end(); ++i)
        {
            int r = obj_record(*i);
            if(r == source || (r >= 0 && before.is_desc(source,r)))
                { why = "vehicle: cargo subtree is linked to an actor body"; return false; }
        }
    }
    for(size_t i = 0; i < out.cargo_words.size(); ++i)
    {
        int r = out.cargo_words[i].first, w = out.cargo_words[i].second;
        if(r < 0x100)
        {
            Actor *a = am->get_actor((uint8)r);
            if(r < 0xE0 || !a || a->get_obj_n() != 0x177 || (w & 0x3FF) != 0x177)
                { why = "vehicle: cargo changes an unsupported actor word"; return false; }
        }
        else if(!record_obj(r) || (before.objw[r] & 0x3FF) != (w & 0x3FF))
            { why = "vehicle: cargo changes an unsupported object word"; return false; }
    }
    return true;
}

bool U6ObjListBridge::vehicle_cargo_apply(const U6Vehicle::State &out)
{
    ObjManager *om = Game::get_game()->get_obj_manager();
    // plan 109 S4b(a): every spill checked before any move (a contained reused record spills into its parent)
    for(size_t i = 0; i < out.cargo.size(); ++i)
    {
        const U6Combat::Act &a = out.cargo[i];
        if(!record_obj(a.r))
            { stop("vehicle: actual cargo lost its object"); return false; }
        if(a.kind == U6ObjectDamage::ACT_PARENT)
        {
            int state = a.w & 0x18;
            if(state == 0x18)
                { stop("vehicle: the reused record was readied - its children's readied spill (0x1B59D 0x18) not translated"); return false; }
            if(state == 8 ? !record_obj(a.y) : !(state == 0x10 && a.y >= 0 && a.y < 0x100))
                { stop("vehicle: the reused record's spill destination has no object"); return false; }
        }
        else if(a.kind != U6Combat::ACT_RELOC)
            { stop("vehicle: unexpected cargo act"); return false; }
    }
    for(size_t i = 0; i < out.cargo.size(); ++i)
    {
        const U6Combat::Act &a = out.cargo[i];
        Obj *o = record_obj(a.r);
        if(a.kind == U6ObjectDamage::ACT_PARENT)
        {
            // [U6 orig] 0x1AC65:29-40 / 0x1B59D: each direct child goes to the head of r's parent's children (A, B -> B, A),
            // as moveto_container / inventory_add_object without stacking (the attack_apply ACT_PARENT translation)
            if((a.w & 0x18) == 8)
                om->moveto_container(o, record_obj(a.y), false);
            else
                Game::get_game()->get_actor_manager()->get_actor((uint8)a.y)->inventory_add_object(o, NULL, false);
            o->set_ok_to_take((a.w & 1) != 0);
            o->set_temporary((a.w & 0x20) != 0);
            continue;
        }
        if(!o || !om->moveto_map(o,MapCoord(a.x,a.y,a.z)))
            { stop("vehicle: actual cargo relocation failed"); return false; }
    }
    for(size_t i = 0; i < out.cargo_words.size(); ++i)
    {
        int r = out.cargo_words[i].first, w = out.cargo_words[i].second;
        if(r < 0x100) Game::get_game()->get_actor_manager()->get_actor((uint8)r)->set_frame_n(w >> 10);
        else
        {
            Obj *o = record_obj(r);
            if(!o) { stop("vehicle: cargo word lost its object"); return false; }
            o->obj_n = w & 0x3FF; o->frame_n = w >> 10;
        }
    }
    if(veh_obj && veh_obj->container && veh_obj->container->start())
        { stop("vehicle: actual cargo remains before deletion"); return false; }
    if(getenv("U6_OBJLIST_TRACE") && (!out.cargo.empty() || !out.cargo_words.empty()))
        fprintf(stderr,"U6OBJLIST vehicle cargo: %u direct spills, %u word changes\n",(unsigned)out.cargo.size(),(unsigned)out.cargo_words.size());
    return shadow;
}

int U6ObjListBridge::vehicle_part_centre(Obj *part)
{
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("vehicle: a ship part's Use inside another operation"); return -2; }
    int r = obj_record(part);
    if(r < 0)
        { stop("vehicle: the used ship part has no record"); return -2; }
    if(tf.size() < 0x800)
        { stop("vehicle: no flags1 table"); return -2; }
    bool rok = false;
    int h = combat_resolve(r, rok);                      // [U6 orig] 0x34919:14 0x2D04C -> 0x19613
    if(!rok)
        return -2;
    if(h != r)
        { stop("vehicle: the original resolves the ship part to its head, nuvie found no centre"); return -2; }
    U6ObjList::Mem p(*m);                                // the search only reads; its iteration on a copy
    U6Vehicle::State ps;
    ps.m = &p; ps.flags1 = &tf[0]; ps.basetile = &basetile[0]; ps.z = p.level;
    int c = U6Vehicle::center(ps, r);
    if(ps.undefined)
        { stop("vehicle: the ship part's tile is past the tables"); return -2; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vehicle part %d: 0x2722E centre %d\n", r, c);
    if(c >= 0)
        { stop("vehicle: 0x2722E takes another 0x19C next to a ship part without its centre (not translated)"); return -2; }
    return -1;
}

bool U6ObjListBridge::vehicle_board(Obj *vehicle)
try
{
    CallOwner owner(this);
    veh_rec0_set = false;                                // (plan 109 §510, codex: nothing left from an earlier boarding)
    veh_obj = NULL; veh_destroyed.clear(); veh_reused = NULL;
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("vehicle: boarding inside another operation"); return false; }
    Game *game = Game::get_game();
    if(game->get_party()->is_in_vehicle())
        { vehicle_untranslated("boarding while aboard (switching vehicles)"); return false; }
    int r = obj_record(vehicle);
    if(r < 0)
        { stop("vehicle: the vehicle object has no record"); return false; }
    if(tf.size() < 0x800)
        { stop("vehicle: no flags1 table"); return false; }
    if(upd_z != vehicle->z)
        { stop("vehicle: the last update (0x1838C) was not on the vehicle's level"); return false; }
    // [U6 orig] plan 109i-40a: 0x2722E puts the centre ds:2C56/2C58 on the vehicle's centre square (0x2737F/0x27396)
    // and 0x183B2(2) runs the whole 0x1838C there (0x183EA) before its walk - window blocks, the cache refresh's
    // cleanup and egg hatching (around that centre) included. Nothing before it changes the list once the riders are
    // off (the centre search 0x19C1A/0x199FF only reads; the party-mode reset ran before the dismount, U6UseCode).
    // nuvie's own update does it here, once; the gathering's update below finds the same square (no L/U).
    {
        std::unique_ptr<U6ObjList::Mem> owned_p(new U6ObjList::Mem(*m));
        U6ObjList::Mem *p = owned_p.get();
        U6Vehicle::State ps;
        ps.m = p; ps.flags1 = &tf[0]; ps.basetile = &basetile[0]; ps.z = p->level;
        int c = U6Vehicle::center(ps, r);
        bool undef = ps.undefined;
        int cx = c >= 0 ? p->X(c) : 0, cy = c >= 0 ? p->Y(c) : 0, cz = c >= 0 ? p->Z(c) : 0;
        owned_p.reset();
        if(c != r || undef)
            { stop("vehicle: the original's ship centre is another record than nuvie's"); return false; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle board update %d,%d,%d\n", cx, cy, cz);
        MapWindow *mw = game->get_map_window();
        // [U6 orig] plan 109i-41a-1b-3: the centre was put here before the dismount (use_boat); it stays until the
        // engine's set_actor(vehicle), whose square is the same
        mw->u6_centre_override(true, (uint16)cx, (uint16)cy);   // the hatching's clear box / warning centre
        game->get_actor_manager()->updateActors((uint16)cx, (uint16)cy, (uint16)cz);
        game->get_obj_manager()->update((uint16)cx, (uint16)cy, (uint8)cz);
        owner.require();
        r = obj_record(vehicle);
        if(r < 0)
            { stop("vehicle: the vehicle object has no record after the update"); return false; }
    }
    sync_payload();
    vehicle_sync_status();
    std::string why;
    // [U6 orig] plan 107c: the gathering 0x183B2(2) with its walking (U6Gather.h) on the copy (drawing the random
    // numbers), then on the live model (replaying them); the riders were dismounted by the engine before (plan 108b)
    std::vector<int> draws;
    U6Vehicle::State ts;
    std::unique_ptr<U6ObjList::Mem> owned_t(new U6ObjList::Mem(*m));
    U6ObjList::Mem *t = owned_t.get();
    if(!u6ol_vehicle_state(ts, t, tf, basetile, why))
        { owned_t.reset(); stop(why); return false; }
    GatherRun tg;
    tg.setup(this, t, ts, tf, basetile, &draws, false);
    tg.fresh = true; tg.pre = true;                      // plan 109i-42 §59: a structural preflight with its own draws
    t->move_flags = ts.move_flags; t->tile_damage = GatherRun::tile_damage; t->tile_damage_ctx = &tg; t->dat06e6 = 1;
    int c = U6Vehicle::center(ts, r);
    int del = c >= 0 ? U6Vehicle::board(ts, r) : -1;
    if(c != r)
        why = "vehicle: the original's ship centre is another record than nuvie's";
    else if(tg.blocks)
        why = "vehicle: not translated: the gathering's window update (0x1838C) moves a block";
    else if(tg.damage)
        why = "vehicle: not translated: the gathering walks a party member over a damaging square (0x12F9B)";
    else if(tg.fail)
        why = "vehicle: not translated: the gathering met a rider, a non-party roster actor or an unloaded square";
    else if(t->hang)
        why = "vehicle: original deletion does not terminate";
    else if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || del != r)
        why = "vehicle: undefined behaviour in the model";
    if(why.empty()) vehicle_cargo_check(*m,r,ts,why);
    owned_t.reset();
    if(!why.empty())
        { stop(why); return false; }
    U6Vehicle::State s;
    u6ol_vehicle_state(s, m, tf, basetile, why);
    hz_home.clear();
    GatherRun lg;
    lg.setup(this, m, s, tf, basetile, &draws, true);
    uint8_t *mf0 = m->move_flags; void (*td0)(void *, int) = m->tile_damage; void *tc0 = m->tile_damage_ctx; int k0 = m->dat06e6;
    // plan 109i-42 §59: the live gathering draws in place and runs 0x1B578's hazards where they happen
    lg.fresh = true; lg.hazard_gather = true;
    lg.mf_out = mf0; lg.td_out = td0; lg.tc_out = tc0; lg.k_out = k0;
    // [U6 orig] plan 109i-42 §115: the selected Avatar's death in this walk raises it inside the hit (0x2C559 0x2A8DA ->
    // 0x2A86A -> 0x1890C, §78); the walk then goes on to the castle centre and 0x273CB puts record 0 there. Ships, skiffs,
    // rafts and inflated balloons (use_boat / use_balloon place actor 0 on record 0's square)
    if(vehicle->obj_n == OBJ_U6_SHIP || vehicle->obj_n == OBJ_U6_SKIFF || vehicle->obj_n == OBJ_U6_RAFT
       || vehicle->obj_n == OBJ_U6_INFLATED_BALLOON)        // §118: use_balloon places actor 0 on record 0 too
    {
        lg.allow_avatar = true;
        lg.keep_rec = r; lg.keep_obj = vehicle; lg.keep_w = m->objw[r]; lg.keep_x = m->X(r); lg.keep_y = m->Y(r); lg.keep_z = m->Z(r);
        s.want_pre = true;                               // plan 109 S4b(a): the reused record's cargo is checked on it
    }
    GatherScope scope(this, m, true);
    m->move_flags = s.move_flags; m->tile_damage = GatherRun::tile_damage; m->tile_damage_ctx = &lg; m->dat06e6 = 1;
    veh_freed = false;
    const int pf0 = m->pred_fail, ub0 = m->ub_events, un0 = m->uninit, hg0 = m->hang;
    const uint16 qty_r0 = m->qty[r];                     // (plan 109 §512: the write-out keeps it - 0x1BA62 clears the word only)
    U6Vehicle::board(s, r);
    scope.restore();
    if(!lg.hz_why.empty())
        { hz_restore(); stop("vehicle: " + lg.hz_why); return false; }
    if(lg.fail || lg.damage || lg.blocks)
        { hz_restore(); stop("vehicle: the gathering's live run met what its copy did not (a rider, a non-party roster actor, an unloaded square, a block)"); return false; }
    if(lg.keep_freed)
    {
        // [U6 orig] plan 109 §512: 0x2722E:56-60 on the written-out r - objw[0] = objw[r] = 0, 66E4[0] = r's count byte, objw[r] =
        // 0x58, 0x1AC65(r): 0x1AB25 finds no predecessor (r is on the free chain), nothing is unlinked - the one predecessor
        // miss is the original's. The vehicle object stays in its written-out block (nuvie deletes nothing)
        if(m->objw[0] != 0 || s.undefined || m->pred_fail != pf0 + 1 || m->ub_events != ub0 || m->uninit != un0 || m->hang != hg0
           || !s.cargo.empty() || !s.cargo_words.empty())
            { hz_restore(); stop("vehicle: the boarding on the vehicle's written-out record is not the original's single predecessor miss (not translated)"); return false; }
        m->pred_fail = pf0;
        veh_freed = true; veh_freed_hp = qty_r0 & 0xFF;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle board on the written-out record %d: record 0 word 0 at %d,%d,%d hp %d\n", r, m->X(0), m->Y(0), m->Z(0), veh_freed_hp);
    }
    if(lg.keep_failed)
    {
        // [U6 orig] plan 109i-42 §225: the resurrection's castle window wrote the vehicle's block out (0x1BD48) and a castle
        // record reused r: 0x2722E's objw[0] = objw[r], 66E4[0] = its count byte, then 0x1AC65(r) deletes that record. The
        // vehicle object stays where it was (its record in the written-out block). Children of r (0x1AC65's spill) or a
        // reused ship part are not translated
        // [U6 orig] plan 109 S4b(a): children of r are 0x1AC65's spill (U6Vehicle::board's cargo: RELOC onto r's square, or
        // PARENT into r's parent), checked on the model just before the erase as the plain vehicle's cargo is
        Obj *o2 = rec_obj[r];
        if(!o2 || o2 == vehicle || o2->obj_n == OBJ_U6_SHIP)
            { hz_restore(); stop("vehicle: the record the resurrection's window gave the vehicle's number is a ship part (not translated)"); return false; }
        if(o2->container && o2->container->start())
        {
            std::string cwhy;
            if(!s.pre_erase) cwhy = "vehicle: no model before the reused record's erase";
            else vehicle_cargo_check(*s.pre_erase, r, s, cwhy);
            if(!cwhy.empty())
                { hz_restore(); stop(cwhy + " (the reused record's children)"); return false; }
        }
        veh_reused = o2;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle reused record %d: object type %x frame %d qty %d %s\n", r, o2->obj_n, o2->frame_n, o2->qty,
                    o2->is_on_map() ? "on the map" : "contained");
    }
    // plan 109i-42 §75: a selected member's death moved the centre (0x13B62), so 0x273CB put record 0 off the vehicle's square -
    // nuvie places the vehicle actor there (U6UseCode::use_boat). [U6 orig] plan 109i-42 §223: a ship too - 0x2722E leaves
    // its two hull records where they were; the ship's parts are then the model's picks there (vehicle_ship_parts)
    hz_home.clear();
    veh_gather.clear();
    for(int i = 0; i < s.n; i++)
    {
        int a = s.roster[i];
        GatherOut go = { a, m->objw[a], s.move_flags[a], m->astat[a] };
        veh_gather.push_back(go);
    }
    // plan 109 §510: record 0's movement flags after 0x2C14F(0, roster[0]) (the model keeps none - nuvie's actor carries them)
    veh_rec0_set = true; veh_rec0_mf = s.move_flags[0]; veh_rec0_leader = s.roster[0];
    veh_obj = veh_freed ? NULL : veh_reused ? veh_reused : vehicle;
    // the deletion is bound now: an update inside the transaction (Player::set_actor) must not find it pending
    bind_events();
    txn_begin(U6OL_VEHICLE);
    if(!vehicle_cargo_apply(s)) { txn_end(); return false; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vehicle board: record %d type %x, %d acts\n", r, vehicle->obj_n, (int)s.acts.size());
    if(ghost0)
    {
        // [U6 orig] plan 109 §475: 0x1B26F moved the ghost record 0 to the new vehicle - no ghost any more (codex: only on a
        // successful board; Player::set_actor's ghost stop follows)
        ghost0 = false;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle: the ghost record 0 moved to the boarded vehicle (the left vehicle is gone)\n");
    }
    return true;
}
catch(const CallCancelled &cancel)
{
    if(cancel.owner.same()) hz_restore();
    return false;
}

// the status bytes 0x183B2 reads are nuvie's
void U6ObjListBridge::vehicle_sync_status()
{
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    for(int i = 1; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(a && game->get_party()->contains_actor(a)) m->astat[i] = a->u6_status_byte();
    }
}

/* [U6 orig] plan 109 §474 (107d): 0x2722E(r = 0) on the ghost record 0 (the party left it: a skiff / raft word on the map,
 * §458) - the centre on record 0's square, 0x183B2(2) (the gathering walks the party there), 0x2C14F(0, roster[0]), record
 * 0 to the centre, objw[0] = objw[0], status / worktype, objw[0] = 0x58 and 0x1AC65(0): record 0 itself deleted (word 0,
 * unlinked, the actor free chain's head), every member into it (0x20DD(0x10, 0, member)). The party is "aboard" a word-0
 * record: 0x2AB7A never finds a WT-2 record with a word again (the soft-lock, plan 109i-42 §218). A ship ghost (0x2722E's
 * fore search and hulls) or record 0 with children: not translated */
bool U6ObjListBridge::vehicle_board_ghost()
try
{
    CallOwner owner(this);
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("vehicle: the ghost record 0's Use inside another operation"); return false; }
    Game *game = Game::get_game();
    const int t0 = m->objw[0] & 0x3FF;
    if(game->get_party()->is_in_vehicle() || !ghost0)
        { stop("vehicle: the ghost record 0's Use while aboard or without the ghost"); return false; }
    // (plan 109 §502: the inflated balloon 0x1A7 too - one tile, no hulls; 0x2722E's only type branch is the ship's fore search)
    if(t0 != 0x19E && t0 != 0x19F && t0 != 0x1A7)
        { vehicle_untranslated("using the ghost record 0 that is a ship or no vehicle (0x2722E(0)'s fore search and hulls, plan 107d)"); return false; }
    // [U6 orig] plan 109 §478: record 0's children (the return after a death aboard read the members' record entries back
    // under it, §477) - 0x1AC65(0) spills them onto record 0's square; only children with no nuvie object are translated
    std::vector<int> kids0;
    for(int c = m->nxt[0]; c >= 0 && (m->flags[c] & 0x18) && m->is_desc(0, c); c = m->nxt[c])
        if(m->parent(c) == 0) kids0.push_back(c);
    bool kids_unbound = true;
    for(size_t i = 0; i < kids0.size(); i++)
        if(kids0[i] < 0x100 || rec_obj[kids0[i]]) kids_unbound = false;
    if((m->flags[0] & 0x18) != 0 || !kids_unbound)
    {
        if(getenv("U6_OBJLIST_TRACE"))
            for(int c = m->first_child(0), g = 0; c >= 0 && g < 64; c = m->next_child(0, c), g++)
            {
                Obj *co = c >= 0x100 ? rec_obj[c] : NULL;
                fprintf(stderr, "U6OBJLIST vehicle: the ghost record 0's child %d (flags %02x word %04x qty %04x) object %s type %x loc %d holder %d\n", c, m->flags[c],
                        m->objw[c], m->qty[c], co ? "bound" : "none", co ? co->obj_n : 0, co ? co->get_engine_loc() : -1,
                        co && co->get_actor_holding_obj() ? co->get_actor_holding_obj()->get_actor_num() : -1);
            }
        vehicle_untranslated("using the ghost record 0 while it is contained or holds things (0x2722E(0), plan 107d)"); return false;
    }
    if(tf.size() < 0x800)
        { stop("vehicle: no flags1 table"); return false; }
    if(upd_z != m->Z(0))
        { stop("vehicle: the last update (0x1838C) was not on the ghost record 0's level"); return false; }
    {
        // 0x2722E's 0x183B2(2) runs the whole 0x1838C at the centre (record 0's square) first - nuvie's own update here
        const int cx = m->X(0), cy = m->Y(0), cz = m->Z(0);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle ghost board update %d,%d,%d\n", cx, cy, cz);
        game->get_map_window()->u6_centre_override(true, (uint16)cx, (uint16)cy);
        game->get_actor_manager()->updateActors((uint16)cx, (uint16)cy, (uint16)cz);
        game->get_obj_manager()->update((uint16)cx, (uint16)cy, (uint8)cz);
        owner.require();
        if(!shadow) return false;
    }
    sync_payload();
    vehicle_sync_status();
    std::string why;
    std::vector<int> draws;
    U6Vehicle::State ts;
    std::unique_ptr<U6ObjList::Mem> owned_t(new U6ObjList::Mem(*m));
    U6ObjList::Mem *t = owned_t.get();
    if(!u6ol_vehicle_state(ts, t, tf, basetile, why))
        { owned_t.reset(); stop(why); return false; }
    GatherRun tg;
    tg.setup(this, t, ts, tf, basetile, &draws, false);
    tg.fresh = true; tg.pre = true;
    t->move_flags = ts.move_flags; t->tile_damage = GatherRun::tile_damage; t->tile_damage_ctx = &tg; t->dat06e6 = 1;
    ts.spill_word0 = true;
    const int sx = m->X(0), sy = m->Y(0), sz = m->Z(0);
    int del = U6Vehicle::board(ts, 0);
    if(tg.blocks)
        why = "vehicle: not translated: the ghost Use's gathering window update (0x1838C) moves a block";
    else if(tg.damage)
        why = "vehicle: not translated: the ghost Use's gathering walks a party member over a damaging square (0x12F9B)";
    else if(tg.fail)
        why = "vehicle: not translated: the ghost Use's gathering met a rider, a non-party roster actor or an unloaded square";
    else if(t->hang)
        why = "vehicle: the ghost Use's deletion does not terminate";
    else if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || del != 0)
        why = "vehicle: undefined behaviour in the model (the ghost Use)";
    else if(!ts.cargo_words.empty() || ts.cargo.size() != kids0.size())
        why = "vehicle: the ghost record 0's deletion rewrites records or spills another set (not translated)";
    else
        for(size_t i = 0; i < ts.cargo.size() && why.empty(); i++)
            if(ts.cargo[i].kind != U6Combat::ACT_RELOC || ts.cargo[i].r != kids0[i] || ts.cargo[i].x != sx || ts.cargo[i].y != sy || ts.cargo[i].z != sz)
                why = "vehicle: the ghost record 0's spill is not onto its own square in its order (not translated)";
    owned_t.reset();
    if(!why.empty())
        { stop(why); return false; }
    U6Vehicle::State s;
    u6ol_vehicle_state(s, m, tf, basetile, why);
    hz_home.clear();
    GatherRun lg;
    lg.setup(this, m, s, tf, basetile, &draws, true);
    uint8_t *mf0 = m->move_flags; void (*td0)(void *, int) = m->tile_damage; void *tc0 = m->tile_damage_ctx; int k0 = m->dat06e6;
    lg.fresh = true; lg.hazard_gather = true;
    lg.mf_out = mf0; lg.td_out = td0; lg.tc_out = tc0; lg.k_out = k0;
    GatherScope scope(this, m, true);
    m->move_flags = s.move_flags; m->tile_damage = GatherRun::tile_damage; m->tile_damage_ctx = &lg; m->dat06e6 = 1;
    s.spill_word0 = true;
    U6Vehicle::board(s, 0);
    scope.restore();
    if(!lg.hz_why.empty())
        { hz_restore(); stop("vehicle: " + lg.hz_why); return false; }
    if(lg.fail || lg.damage || lg.blocks)
        { hz_restore(); stop("vehicle: the ghost Use's live gathering met what its copy did not"); return false; }
    hz_home.clear();
    veh_gather.clear();
    for(int i = 0; i < s.n; i++)
    {
        int a = s.roster[i];
        GatherOut go = { a, m->objw[a], s.move_flags[a], m->astat[a] };
        veh_gather.push_back(go);
    }
    veh_rec0_set = false;                                // (plan 109 §510: record 0 deleted - no vehicle actor to give its bytes)
    ghost0 = false;                                      // (record 0 is the deleted vehicle now - Player::set_actor's ghost stop)
    bind_events();
    if(!shadow) return false;
    for(int i = 0; i < s.n; i++)
    {
        // [U6 orig] plan 109 §478: 0x20DD(0x10, 0, member) put a member whose record was a map object (representation B,
        // §458's castle read) into record 0 - an aboard member's record now (its word the castle object's, hidden)
        const int a = s.roster[i];
        if(f4c_actors.count(a) && (m->flags[a] & 0x18) == 0x10 && m->parent(a) == 0)
        {
            f4c_actors.erase(a);
            if(f4c_actor == a) f4c_actor = -1;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST vehicle: member %d (a map object, word %04x) now inside record 0\n", a, m->objw[a]);
        }
    }
    if(!s.cargo.empty())
    {
        // [U6 orig] plan 109 §478: the spilled children with a word become nuvie objects on record 0's square (0x1B26F puts
        // each at the square's head, in the child order: nuvie's top insertion in that order); word-0 ones stay without one
        ObjManager *om = game->get_obj_manager();
        txn_begin(U6OL_CLEANUP);
        for(size_t i = 0; i < s.cargo.size(); i++)
        {
            const int c = s.cargo[i].r;
            if(m->objw[c] == 0) continue;
            Obj *n = new_obj(m->objw[c] & 0x3FF, (m->objw[c] >> 10) & 0x3F, s.cargo[i].x, s.cargo[i].y, s.cargo[i].z);
            n->qty = m->qty[c] & 0xFF; n->quality = (m->qty[c] >> 8) & 0xFF;
            if((m->objw[c] & 0xFFFF) == 0x58) { n->qty = m->qty[c]; n->quality = 0; }
            if(m->flags[c] & 0x20) n->status |= OBJ_STATUS_TEMPORARY;
            if(m->flags[c] & 0x01) n->status |= OBJ_STATUS_OK_TO_TAKE;
            om->add_obj(n, OBJ_ADD_TOP);
            bind(c, n);
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST vehicle: the ghost record 0's child %d spilled onto %d,%d,%d as a nuvie object %x:%d (qty %d)\n",
                        c, s.cargo[i].x, s.cargo[i].y, s.cargo[i].z, n->obj_n, n->frame_n, m->qty[c]);
        }
        txn_end();
        if(!shadow) return false;
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vehicle: the ghost record 0 used - 0x2722E(0) deleted record 0 itself (word %x, flags %x), the party inside it\n",
                m->objw[0], m->flags[0]);
    return shadow;
}
catch(const CallCancelled &cancel)
{
    if(cancel.owner.same()) hz_restore();
    return false;
}

void U6ObjListBridge::vehicle_board_end()
{
    if(!in_txn(U6OL_VEHICLE))
        return;
    txn_end();
    if(!shadow)
        return;
    char b[220];
    if(veh_freed)
    {
        veh_freed = false;
        if(!veh_destroyed.empty())
            { snprintf(b, sizeof(b), "vehicle: nuvie destroyed %d objects boarding the written-out vehicle record (the original deletes none of them)", (int)veh_destroyed.size()); stop(b); return; }
        vehicle_aboard_check();
        return;
    }
    if(veh_destroyed.size() != 1 || veh_destroyed[0] != veh_obj)
        { snprintf(b, sizeof(b), "vehicle: nuvie destroyed %d objects boarding (the original deletes the vehicle record only)", (int)veh_destroyed.size()); stop(b); return; }
    vehicle_aboard_check();
}

/* [U6 orig] the state after a boarding (0x2722E): record 0 is nuvie's vehicle actor, the party in record 0's inventory,
 * the ship's parts bound; plan 107c: the gathering's results put on the party members (sleep / paralysis cleared,
 * a sleeper's base word, the facing of their walk, the movement flags) */
void U6ObjListBridge::vehicle_aboard_check()
{
    char b[220];
    Game *game = Game::get_game();
    Actor *v = game->get_actor_manager()->get_actor(0);
    if(!destroyed_bound.empty())
        { stop("vehicle: nuvie destroyed a bound object the model kept"); return; }
    if(m->objw[0] != u6_objw_actor(v) || m->X(0) != v->get_x() || m->Y(0) != v->get_y() || m->Z(0) != v->get_z() || (m->flags[0] & 0x18) != 0)
        { snprintf(b, sizeof(b), "vehicle: record 0 (word %x at %d,%d,%d) is not nuvie's vehicle actor (word %x at %d,%d,%d)", m->objw[0], m->X(0), m->Y(0), m->Z(0), u6_objw_actor(v), v->get_x(), v->get_y(), v->get_z()); stop(b); return; }
    if(veh_rec0_set)
    {
        // [U6 orig] plan 109 §510: 0x2722E:52-58 - 0x2C14F(0, roster[0]) copies the leader's object flags (A0AB), status (9FAB),
        // [U6 orig] movement flags (4D4C), schedule index (9491) and target (342F) too, then A0AB &= 0xDD and status & 0x9F |
        // [U6 orig] 0xC0: the model's record 0 (U6Vehicle.h) - nuvie's vehicle actor took the stats only. Its 0x80 stays nuvie's
        // [U6 orig] (record 0's party bit is read through the model where it matters, e.g. the target status above)
        veh_rec0_set = false;
        Actor *l = veh_rec0_leader > 0 && veh_rec0_leader < 0x100 ? game->get_actor_manager()->get_actor((uint8)veh_rec0_leader) : NULL;
        v->u6_set_obj_flags_byte((uint8)((m->flags[0] & ~0x18) | (v->u6_obj_flags_byte() & 0x18)));
        v->u6_set_status_byte((uint8)((m->astat[0] & ~0x80) | (v->u6_status_byte() & 0x80)));
        v->set_movement_flags(veh_rec0_mf);
        if(l)
        {
            sched_store.index[0] = sched_store.index[veh_rec0_leader];
            v->set_combat_target(l->get_combat_target());
        }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle record 0 from %d: flags %02x status %02x movement %02x\n", veh_rec0_leader,
                    v->u6_obj_flags_byte(), v->u6_status_byte(), v->get_movement_flags());
    }
    Party *party = game->get_party();
    for(int i = 0; i < party->get_party_size(); i++)
    {
        int a = party->get_actor(i)->get_actor_num();
        if((m->flags[a] & 0x18) != 0x10 || m->parent(a) != 0)
            { snprintf(b, sizeof(b), "vehicle: party member %d is not in record 0's inventory", a); stop(b); return; }
    }
    for(size_t i = 0; i < veh_gather.size(); i++)
    {
        const GatherOut &go = veh_gather[i];
        Actor *ac = game->get_actor_manager()->get_actor((uint8)go.a);
        if(!ac || (go.st & 0x10))
            continue;                                    // a dead Avatar (plan 109i-42 §68): nuvie's death result stands
        ac->u6_set_status_byte(go.st);
        U6Actor *u = static_cast<U6Actor *>(ac);
        u->u6_set_type_keep_frame(go.objw & 0x3FF);
        u->u6_take_frame((go.objw >> 10) & 0x3F);
        ac->set_movement_flags(go.mf);
        if(u6_objw_actor(ac) != go.objw)
            { snprintf(b, sizeof(b), "vehicle: party member %d's word %x differs from the model's %x", go.a, u6_objw_actor(ac), go.objw); stop(b); return; }
    }
    veh_gather.clear();
    std::list<Obj *> *l = v->get_surrounding_obj_list();
    for(std::list<Obj *>::iterator it = l ? l->begin() : std::list<Obj *>::iterator(); l && it != l->end(); it++)
        if(obj_record(*it) < 0)
            { stop("vehicle: a part of the ship has no record"); return; }
    veh_obj = NULL; veh_destroyed.clear();
    verify();
}

/* [U6 orig] plan 107c-2: the whole sequence on a model - switching (0x34919's prelude 0x1B59D(0x10, target, 0) for a skiff
 * boarding a ship, then 0x2722E aboard: 0x274B5(1) with 0x185BE's formation, the gathering, the boarding and the old
 * skiff / raft into record 0) or the skiff exit (0x274B5(0) and 0x2722E(the skiff)); the copy draws the random numbers.
 * Returns false (stopped) when anything is not translated. */
// plan 109 S4b(c): record r is on the model's free chain (obj_free -> nxt)
static bool u6ol_rec_free(const U6ObjList::Mem &x, int r)
{
    int i = x.obj_free;
    for(int n = 0; i >= 0 && n < U6ObjList::N; n++)
    {
        if(i == r) return true;
        i = x.nxt[i];
    }
    return false;
}

bool U6ObjListBridge::vehicle_sequence(U6ObjList::Mem *x, std::vector<int> &draws, bool live, int target, bool prelude, int *made, int *boarded, std::string &why)
{
    (void)u6ol_rec_free;
    U6Vehicle::State vs;
    if(!u6ol_vehicle_state(vs, x, tf, basetile, why))
        return false;
    Actor *v = Game::get_game()->get_actor_manager()->get_actor(0);
    // [U6 orig] plan 109i-41a-2: 0x274B5 places the old vehicle / skiff and the party at the centre ds:2C56/2C58 (0x274E6,
    // 0x2752B, 0x27579, 0x2758F); nuvie places them at actor 0 - not translated when the two differ
    Player *vsp = Game::get_game()->get_player();
    const bool alias0 = vsp->u6_alias && vsp->get_actor() == v && !Game::get_game()->get_party()->is_in_vehicle();
    // plan 109 #12b b2: the on-foot alias with T a member - 0x274B5(1) acts on T at the frozen centre
    const bool aliasT = vsp->u6_alias && vsp->get_actor() != v && !Game::get_game()->get_party()->is_in_vehicle();
    if(aliasT) vs.sel = vsp->get_actor()->get_actor_num();
    {
        uint16 cx, cy; Game::get_game()->get_map_window()->u6_effect_centre(cx, cy);
        if(!alias0 && !aliasT && (cx != v->get_x() || cy != v->get_y()))
            { why = "vehicle: the centre is not the vehicle's square (0x274B5 uses the centre)"; return false; }
        vs.cx = cx; vs.cy = cy;                          // plan 109 #12b b1: the alias's frozen centre (else the vehicle's square)
    }
    vs.hp0 = aliasT ? vsp->get_actor()->get_hp() : v->get_hp();   // 274B5:12 ds:66E4[T]
    GatherRun gr;
    gr.setup(this, x, vs, tf, basetile, &draws, live);
    uint8_t *mf0 = x->move_flags; void (*td0)(void *, int) = x->tile_damage; void *tc0 = x->tile_damage_ctx; int k0 = x->dat06e6;
    GatherScope scope(this, x, live);
    x->move_flags = vs.move_flags; x->tile_damage = GatherRun::tile_damage; x->tile_damage_ctx = &gr; x->dat06e6 = 1;
    gr.native_update = live; gr.reset = live && target < 0; gr.copy = !live;
    // plan 109i-42 §59: the formation / gathering draws and runs 0x1B578's hazards in place (nuvie's party stays aboard)
    gr.fresh = true; gr.pre = !live; gr.hazard_gather = true; gr.aboard = true;

    gr.mf_out = mf0; gr.td_out = td0; gr.tc_out = tc0; gr.k_out = k0;
    gather_made = &vs.left;
    int del = -1, c = -1;
    if(target >= 0)
    {
        if(prelude && x->into_container(0x10, target, 0) < 0)
            vs.undefined = true;
        c = U6Vehicle::center(vs, target);
        // [U6 orig] plan 109i-42 §224: as the walking boarding (§115) - the selected Avatar's death raises him inside the
        // walk; 0x2722E then deletes the target centre, which must still be that record (else S4: not translated)
        if(live && c >= 0 && !vs.undefined)
        {
            gr.allow_avatar = true;
            gr.keep_rec = c; gr.keep_obj = rec_obj[c]; gr.keep_w = x->objw[c]; gr.keep_x = x->X(c); gr.keep_y = x->Y(c); gr.keep_z = x->Z(c);
            vs.want_pre = true;                          // plan 109 S4b(c): the reused target's cargo is checked on it
        }
        del = (c >= 0 && !vs.undefined) ? U6Vehicle::board(vs, target, true) : -1;
    }
    else
    {
        int S = -1;
        U6Vehicle::leave_full(vs, 0, &S);
        c = S;
        if(S >= 0 && !vs.undefined)
            del = U6Vehicle::board(vs, S, false);
    }
    scope.restore();

    *made = vs.left; *boarded = del;
    // plan 109i-40b2: blocks moving in the gathering's update are the copy's own (copy_update) or nuvie's (seq_update)
    // [U6 orig] plan 109 S4b(c): L's block written out by the resurrection's castle window and L left on the free chain -
    // 0x2722E:65-66 0x1B59D(0x10, 0, L) then links a free record (diagnosed before the model's generic undefined state)
    if(live && vs.left_free && veh_left_blk < 0)
        why = "vehicle: the old vehicle record was free without its block's write-out noted (not translated)";
    else if(!gr.hz_why.empty())
        why = "vehicle: " + gr.hz_why;
    else if(gr.damage)
        why = "vehicle: not translated: a party member walks or forms over a damaging square (0x12F9B)";
    else if(gr.fail)
        why = "vehicle: not translated: a rider, a non-party roster actor, a corpser or an unloaded square";
    else if(x->hang)
        why = "vehicle: original deletion does not terminate";
    else if(vs.undefined || x->pred_fail || x->ub_events || x->uninit || del < 0 || del != c)
        why = "vehicle: undefined behaviour in the model (switching / skiff exit)";
    else if(live && gr.at != draws.size())
        why = "vehicle: the live run drew other random numbers than the copy";
    else if(gr.keep_failed)
    {
        // [U6 orig] plan 109 S4b(c): as the walking boarding (section 225 / S4b(a)) - the castle record X that reused the
        // target's number gives record 0 its word and count and is deleted with its spill; the target stays where it was
        Obj *o2 = rec_obj[c];
        if(!o2 || o2 == gr.keep_obj || o2->obj_n == OBJ_U6_SHIP)
            why = "vehicle: the record the resurrection's window gave the switch target's number is a ship part (not translated)";
        else if(o2->container && o2->container->start())
        {
            if(!vs.pre_erase) why = "vehicle: no model before the reused record's erase";
            else vehicle_cargo_check(*vs.pre_erase, c, vs, why);
            if(!why.empty()) why += " (the reused switch target's children)";
        }
        if(why.empty())
        {
            veh_reused = o2;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST vehicle switch reused record %d: object type %x frame %d qty %d %s\n", c, o2->obj_n, o2->frame_n, o2->qty,
                        o2->is_on_map() ? "on the map" : "contained");
        }
    }
    if(why.empty() && !live) vehicle_cargo_check(*m,del,vs,why);
    if(!why.empty())
        return false;
    if(live && vs.left_free)
    {
        // [U6 orig] plan 109 free L (user decision 2026-11-17: as the original): the free record L is record 0's first child
        veh_left_free = true;
        int L = vs.left_kept;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle switch: the old vehicle record %d stays free, linked into record 0 (first child %d flags %x parent %d word %x, next[-1] %d)\n",
                    L, x->nxt[0], x->flags[L], x->parent(L), x->objw[L], x->bdd8);
    }
    if(live)
    {
        veh_cargo.cargo = vs.cargo; veh_cargo.cargo_words = vs.cargo_words;
        veh_gather.clear();
        for(int i = 0; i < vs.n; i++)
        {
            int a = vs.roster[i];
            GatherOut go = { a, x->objw[a], vs.move_flags[a], x->astat[a] };
            veh_gather.push_back(go);
        }
        // plan 109 §510 (codex): the sequence's 0x2722E made record 0 again by 0x2C14F(0, roster[0])
        veh_rec0_set = true; veh_rec0_mf = vs.move_flags[0]; veh_rec0_leader = vs.roster[0];
    }
    return true;
}

bool U6ObjListBridge::vehicle_switch(Obj *target, bool prelude, Obj **boarded)
try
{
    veh_obj = NULL; veh_destroyed.clear(); veh_new = -1;
    veh_rec0_set = false;                                // (plan 109 §510, codex)
    veh_reused = NULL; veh_left_blk = -1; veh_left_k = -1; veh_left_reused = NULL; veh_left_free = false;   // plan 109 S4b(c)
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("vehicle: switching inside another operation"); return false; }
    Actor *v = Game::get_game()->get_actor_manager()->get_actor(0);
    // plan 109 S15b-2 #12b b1: the on-foot alias with T = record 0 (projected, §325) switches from record 0 as it is
    Player *vp = Game::get_game()->get_player();
    const bool alias0 = vp->u6_alias && vp->get_actor() == v && !Game::get_game()->get_party()->is_in_vehicle();
    const bool aliasT = vp->u6_alias && vp->get_actor() != v && !Game::get_game()->get_party()->is_in_vehicle();   // #12b b2
    if(aliasT)
    {
        // the member T (not record 0) is what 0x274B5(1) reads - its record must be nuvie's actor
        Actor *t = vp->get_actor(); const int tr = t->get_actor_num();
        if(m->objw[tr] != u6_objw_actor(t) || (m->flags[tr] & 0x18) != 0 || m->X(tr) != t->get_x() || m->Y(tr) != t->get_y() || m->Z(tr) != t->get_z())
            { stop("vehicle: the alias's member is not where the model has its record when switching"); return false; }
    }
    else if((!alias0 && !vehicle_aboard_model()) || m->objw[0] != u6_objw_actor(v) || m->X(0) != v->get_x() || m->Y(0) != v->get_y() || m->Z(0) != v->get_z())
        { stop("vehicle: record 0 is not nuvie's vehicle when switching"); return false; }
    int r = obj_record(target);
    if(r < 0)
        { stop("vehicle: the target has no record"); return false; }
    if(tf.size() < 0x800)
        { stop("vehicle: no flags1 table"); return false; }
    sync_payload();
    vehicle_sync_status();
    std::string why;
    std::vector<int> draws;
    int made, del;
    std::unique_ptr<U6ObjList::Mem> owned_t(new U6ObjList::Mem(*m));
    U6ObjList::Mem *t = owned_t.get();
    bool ok = vehicle_sequence(t, draws, false, r, prelude, &made, &del, why);
    owned_t.reset();
    if(!ok)
        { stop(why); return false; }
    Obj *original_target = record_obj(del);
    if(!vehicle_sequence(m, draws, true, r, prelude, &made, &del, why))
        { stop(why); return false; }
    veh_obj = veh_reused ? veh_reused : rec_obj[del];
    veh_new = made;
    if(veh_left_blk >= 0 && !veh_left_free)
    {
        // [U6 orig] plan 109 S4b(c): L's number went to the castle record Y - 0x2722E:65-66 pulls Y (with its subtree) into
        // record 0; the old skiff / raft stays in the written-out block
        Obj *y = made >= 0 ? rec_obj[made] : NULL;
        bool body = false;
        ActorManager *am = Game::get_game()->get_actor_manager();
        for(int a = 0; y && a < 0x100 && !body; ++a)
        {
            std::list<Obj *> *l = am->get_actor((uint8)a)->get_surrounding_obj_list();
            for(std::list<Obj *>::iterator i = l ? l->begin() : std::list<Obj *>::iterator(); l && i != l->end(); ++i)
                if(*i == y) { body = true; break; }
        }
        if(!y || y->obj_n == OBJ_U6_SHIP || body || y->is_readied() || (m->flags[made] & 0x18) != 0x10 || m->parent(made) != 0)
            { stop("vehicle: the old vehicle's number went to a record not translated here (a ship part, a body, a readied object or none)"); return false; }
        veh_left_reused = y;
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST vehicle switch: the old vehicle record %d reused by object type %x frame %d\n", made, y->obj_n, y->frame_n);
    }
    bind_events();
    txn_begin(U6OL_VEHICLE);
    if(!vehicle_cargo_apply(veh_cargo)) { txn_end(); return false; }
    if(boarded) *boarded = original_target;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vehicle switch: target record %d, old vehicle record %d, %d draws\n", del, made, (int)draws.size());
    return true;
}
catch(const CallCancelled &cancel)
{
    if(cancel.owner.same()) hz_restore();
    return false;
}

/* [U6 orig] plan 109i-42-1: the teleport 0x18668 in mode 0 (arrest 0x2994E, Help / death 0x18ACA, the coordinate cheat
 * 0x1458F), in the original's order: 0x183B2(0) - the riders get off (nuvie's dismount first, as boarding), 0x1838C on
 * the old centre, the roster to (old centre, level 0xF) except records already there (0x1856B..0x185B0, 06E6 = 0); the
 * red gate 0x54 on the old centre deleted (0x18677..0x1868B); the centre = the destination (0x18693..0x1869F); 0x1838C
 * there (0x186A3) and the 28A0 = 1 egg pass (0x186A6..0x186B1) - both nuvie's own update (seq_update), the party parked
 * meanwhile (nuvie: the same square and level 0xF, hidden); [0x18F86, 0x39255, 0x13305(0) - not here, plan 109i-42-2];
 * 0x185BE(0): the whole roster to the destination (06E6 = 0), 0x13B62 and five formations (U6Gather::formation_after),
 * tried on a copy first, then nuvie's actors take the model's results. False: not done (stopped, or the shadow is off). */
/* [U6 orig] plan 109i-42-2b-1: mode 2 is the level change 0x186DE for a used ladder (0x35DC5): 0x2B1AC in combat
 * (0x186ED), the centre = the ladder's square (0x18724/0x1873B), 0x183B2(2) - the riders, 0x1838C on the old centre, up to
 * 30 walking rounds and the parking, tried on a copy and replayed live (as vehicle_board) - then the destination (the
 * caller's conversion, 0x1876A..0x1881A) without the red gate or the 28A0 pass, 0x18F86, the strip's wind part only when
 * refresh (0x18828..0x1884C), 0x185BE(2). */
/* [U6 orig] plan 109i-42-2b-2: 0x275BD's search of the centre square (0x19C1A / 0x199FF, the selected actor's record
 * skipped): the first record that is a blue gate 0x55 or a red gate 0x54 with ds:0658 == 0, or a cave 0x146 / hole 0x134.
 * Returns 0 none, 1 blue, 2 red, 3 cave / hole (*rec its record), -1 without the shadow list. */
int U6ObjListBridge::step_scan(int x, int y, int z, int skip, int *rec)
{
    *rec = -1;
    if(!shadow)
        return -1;
    sync_payload();
    for(int r = m->first_at(z, y, x, &tf[0x800], &basetile[0]); r >= 0; r = m->next_at())
    {
        if(r == skip)
            continue;
        int t = m->objw[r] & 0x3FF;
        if(t == 0x55 && m->dat0658 == 0) { *rec = r; return 1; }
        if(t == 0x54 && m->dat0658 == 0) { *rec = r; return 2; }
        if(t == 0x146 || t == 0x134) { *rec = r; return 3; }
    }
    return 0;
}

/* [U6 orig] plan 109i-42-2b-3: 0x13305's moon check 0x13867..0x1393F after the clock has moved - only when the hour
 * differs from the cache ds:0369 (a whole day in one call is skipped): 2CC6 / 2CC8 from the table ds:036A by the day,
 * 2CC7 = (2CC6 * 3 + 18 - hour) % 24 and 2CC9 = (2CC8 * 3 + 20 - hour) % 24 (idiv, the remainder stored as a byte).
 * The cache follows the clock with or without the shadow list (0x13305 always runs it). */
bool U6ObjListBridge::moon_update(int day, int hour)
{
    static const uint8 tbl[56] = { 0,0, 7,0, 7,7, 6,6, 6,5, 5,4, 5,3, 4,2, 3,1, 3,0, 2,0, 2,7, 1,6, 1,5,
                                   0,4, 7,3, 7,2, 6,1, 6,0, 5,0, 5,7, 4,6, 3,5, 3,4, 2,3, 2,2, 1,1, 1,0 };
    if((uint8)hour == moon_hour)
        return false;
    moon_hour = (uint8)hour;
    if(day < 1 || day > 28)
        { if(shadow) stop("moon: a day outside the table ds:036A (1..28)"); return true; }
    moon[0] = tbl[2 * (day - 1)];
    moon[1] = (uint8)((3 * moon[0] + 18 - hour) % 24);
    moon[2] = tbl[2 * (day - 1) + 1];
    moon[3] = (uint8)((3 * moon[2] + 20 - hour) % 24);
    return true;
}

/* [U6 orig] plan 109i-42 §31: the rest of the load's 0x13305(0) for the wind - the changed hour's 0x39255 (the load set
 * ds:04C0 = 0x91 at 0x149E8) with 0x132A6(1), then 0x132A6(0); run after Weather has read the saved wind */
void U6ObjListBridge::load_wind_turn()
{
    if(!moon_load_pending)
        return;
    moon_load_pending = false;
    Weather *w = Game::get_game()->get_weather();
    if(moon_load_changed)
        w->u6_wind_turn(1);
    w->u6_wind_turn(0);
}

/* [U6 orig] plan 109i-42-2b-3: 0x1887A(i) - Gate Travel and the blue gate: 0x2B1AC in combat (0x18881), the moonstone
 * table ds:2C74 entry i (any of its x / y / z words non-zero) or else the centre, 0x18668(1) either way, then 0x377C8
 * (nuvie's update_music stands in). False: not done. */
bool U6ObjListBridge::gate_travel(int i)
{
    CallOwner owner(this);
    if(!shadow)
        return false;
    if(i < 0 || i > 7)
        { stop("gate travel: a moonstone index outside 0..7"); return false; }
    Game *game = Game::get_game();
    Party *party = game->get_party();
    if(party->is_in_combat_mode())
        party->u6_party_mode_reset();
    if(!shadow)
        return false;
    MapCoord d = game->get_weather()->get_moonstone((uint8)i);
    if(d.x == 0 && d.y == 0 && d.z == 0)
    {
        uint16 cx, cy;
        game->get_map_window()->u6_effect_centre(cx, cy);
        d = MapCoord(cx, cy, game->get_player()->get_actor()->get_z());
    }
    bool done = teleport_wrapper(1, d.x, d.y, d.z, -1, -1, true);
    if(!owner.current()) return false;
    if(done || tele_started)
    {
        party->u6_music_377c8();                         // 0x18902
        return true;
    }
    return false;
}

/* [U6 orig] plan 109i-43-1: the rest's campfire 0x3A440..0x3A47F on the centre (2C56 / 2C58 / 2C5A). A party of more than
 * 8 is refused before any change (0x3A497 would read past the tables ds:2CEA / 2CF2 / 2CFA); an empty pool stops (0x3A786
 * would read the word of record -1, ds:3546 - plan 109i-40 §17). */
bool U6ObjListBridge::rest_begin(Obj **campfire, uint16 x, uint16 y, uint8 z)
{
    *campfire = NULL;
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("rest: inside another list operation"); return false; }
    if(Game::get_game()->get_party()->get_party_size() > 8)
        { stop("rest: more than 8 members (0x3A497 reads past ds:2CEA / 2CF2 / 2CFA)"); return false; }
    sync_payload();
    if(m->obj_free_n < 1)
        { stop("rest: no free record for the campfire (0x3A475 -1, then 0x3A786 reads ds:3546)"); return false; }
    Obj *o = new_obj(OBJ_U6_CAMPFIRE, 1, x, y, z);
    o->set_temporary();
    o->qty = 1;
    txn_begin(U6OL_REST);
    Game::get_game()->get_obj_manager()->add_obj(o, true);
    txn_end();
    *campfire = o;
    if(!shadow)
        return false;
    if(obj_record(o) < 0)
        { stop("rest: the campfire is not bound to its record"); return false; }
    bind_events();
    verify();
    rest_owner = shadow;
    rest_fire_rec = obj_record(o);                       // iVar6 (plan 109i-42 §117)
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST rest campfire record %d word %x at %d,%d,%d\n", rest_fire_rec, m->objw[rest_fire_rec], x, y, z);
    return shadow;
}

/* [U6 orig] plan 109i-43-1: one gathering pass 0x3A493..0x3A4DF - for each roster slot i 0x29317(a, centre + ds:2CEA[i],
 * ds:2CF2[i]); when it made no step 0x263D4(a, ds:2CFA[i]) - tried on a copy (drawing the random numbers), then live
 * (replaying them); nuvie's actors take the model's squares, words, movement flags, worktypes and movement points.
 * The pass's 0x1CB82 / 0x12C6C are rest_frame. */
int U6ObjListBridge::rest_gather_round(int &cx, int &cy, int &cz)
try
{
    hz_home.clear();
    static const int ox[8] = { 0, 0, 1, -1, 1, -1, 1, -1 }, oy[8] = { -1, 1, 0, 0, -1, 1, 1, -1 };
    static const int od[8] = { 4, 0, 6, 2, 4, 0, 6, 2 };
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("rest: a gathering pass inside another list operation"); return -1; }
    Game *game = Game::get_game();
    Party *party = game->get_party();
    ActorManager *am = game->get_actor_manager();
    int n = party->get_party_size();
    if(n < 1 || n > 8)
        { stop("rest: party size outside 1..8 in the gathering"); return -1; }
    sync_payload();
    status_sync_gather();
    m->level = cz; m->ctr_x = cx; m->ctr_y = cy;
    std::vector<int> draws;
    std::string why;
    GatherOut outs[16];
    uint8_t wt_out[16], mp_out[16];
    uint8_t saved_wt_out = 0;                            // ds:2CC4 of the live run (plan 109i-42 ds2CC4)
    int any = 0, nout = 0;
    for(int pass = 0; pass < 2 && why.empty(); pass++)
    {
        bool live = pass == 1;
        std::unique_ptr<U6ObjList::Mem> trial(live ? NULL : new U6ObjList::Mem(*m));
        U6ObjList::Mem *x = live ? m : trial.get();
        U6Vehicle::State vs;
        if(!u6ol_vehicle_state(vs, x, tf, basetile, why))
            { break; }
        GatherRun gr;
        gr.setup(this, x, vs, tf, basetile, &draws, live);
        gr.g.cx = cx; gr.g.cy = cy; gr.g.cz = cz;
        gr.g.f2cc2 = 0;                                  // Party::can_rest refused combat mode (0x3A20C)
        gr.copy = !live; gr.native_update = false;
        gr.fresh = true; gr.pre = !live; gr.hazard_gather = true;   // plan 109i-42 §59: draws and 0x1B578's hazards in place
        // [U6 orig] plan 109i-42 §117: the selected Avatar's death in a pass's 0x29317 raises it inside the hit (as §116);
        // the passes and the whole rest then go on at the castle centre (2C56 / 2C58 / 2C5A read each turn)
        gr.allow_avatar = live;
        uint8_t *mf0 = x->move_flags; void (*td0)(void *, int) = x->tile_damage; void *tc0 = x->tile_damage_ctx; int k0 = x->dat06e6;
        gr.mf_out = mf0; gr.td_out = td0; gr.tc_out = tc0; gr.k_out = k0;
        // [U6 orig] plan 109i-42 §55: ds:06E6 is 1 here (only 0x183B2 / 0x185BE's parking clears it), so each walking
        // relocation ends with 0x1B578 (MF &= 0xF7, 0x12F9B) as at the other gathering sites
        GatherScope scope(this, x, live);
        x->move_flags = vs.move_flags; x->tile_damage = GatherRun::tile_damage; x->tile_damage_ctx = &gr; x->dat06e6 = 1;

        any = 0;
        // [U6 orig] 0x3A493..0x3A4DF: roster[si] and ds:8E50 read every turn, the targets 2C56 / 2C58 + slot si's tables -
        // a death in a walk compacts the run's roster (plan 109i-42 §68): the next member is passed over and the later
        // ones take the following slots' tables
        for(int i = 0; i < gr.g.n; i++)
        {
            int a = gr.g.roster[i];
            gr.g.in_walk = true;
            int w = U6Gather::walk_to(gr.g, a, gr.g.cx + ox[i], gr.g.cy + oy[i]);
            gr.g.in_walk = false;
            if(w)
                any = 1;
            else
                gr.face(a, od[i]);
        }
        scope.restore();

        if(!gr.hz_why.empty())
            why = "rest: " + gr.hz_why;
        else if(gr.damage)
            why = "rest: not translated: a party member steps on a damaging square in the gathering (0x12F9B)";
        else if(gr.fail || gr.blocks)
            why = "rest: not translated: a door, a rider or an unloaded square in the gathering";
        else if(gr.g.undefined || x->pred_fail || x->ub_events || x->uninit || x->hang)
            why = "rest: undefined behaviour in the model (the gathering)";
        else if(gather_refused_contained(gr.g, x, f4c_contained))
            why = "rest: not translated: a refused relocation (0x1B26F -1) left a party member contained";
        else if(live && gr.at != draws.size())
            why = "rest: the live gathering drew other random numbers than the trial";
        if(live && why.empty())
        {
            // [U6 orig] plan 109i-42 §75: the passes read 2C56 / 2C58 each turn - a selected member's death ran 0x13B62
            // (the centre = roster[0]'s square, its level cz: GatherRun::death refuses another) for the later passes too
            cx = gr.g.cx; cy = gr.g.cy; cz = gr.g.cz;
            nout = gr.g.n;                               // the live roster (a death took a member out, §68)
            for(int i = 0; i < nout; i++)
            {
                int r = gr.g.roster[i];
                GatherOut go = { r, x->objw[r], vs.move_flags[r], x->astat[r] };
                outs[i] = go; wt_out[i] = gr.g.wt[r]; mp_out[i] = gr.g.mpts[r];
            }
            saved_wt_out = gr.g.d2cc4 & 0xFF;
        }

    }
    if(!why.empty())
        { hz_restore(); stop(why); return -1; }
    hz_home.clear();
    bind_events();
    char b[200];
    for(int i = 0; i < nout; i++)
    {
        const GatherOut &go = outs[i];
        if(go.st & 0x10)
            continue;                                    // a dead Avatar (roster[0] stays): nuvie's death result stands
        Actor *a = am->get_actor((uint8)go.a);
        if((m->flags[go.a] & 0x18) && f4c_contained.count(go.a))
        {   // plan 109 §496 G1: a refused A member's record is still a contained object - its actor stays hidden there;
            // the worktype / mpts tables are the roster's (0x13B62, DEX)
            a->u6_set_status_byte(go.st); a->set_movement_flags(go.mf);
            a->u6_set_worktype_byte(wt_out[i]); a->set_moves_left(mp_out[i]); continue;
        }
        a->u6_place(m->X(go.a), m->Y(go.a), m->Z(go.a));
        a->u6_set_status_byte(go.st);
        U6Actor *u = static_cast<U6Actor *>(a);
        u->u6_set_type_keep_frame(go.objw & 0x3FF);
        u->u6_take_frame((go.objw >> 10) & 0x3F);
        a->set_movement_flags(go.mf);
        a->u6_set_worktype_byte(wt_out[i]);
        a->set_moves_left(mp_out[i]);
        if(u6_objw_actor(a) != go.objw)
            { snprintf(b, sizeof(b), "rest: party member %d's word %x differs from the model's %x", go.a, u6_objw_actor(a), go.objw); stop(b); return -1; }
    }
    Game::get_game()->get_party()->u6_set_saved_worktype(saved_wt_out);
    verify();
    return shadow ? any : -1;
}
catch(const CallCancelled &cancel)
{
    if(cancel.owner.same()) hz_restore();
    return -1;
}

/* [U6 orig] plan 109i-43-2: 0x39D14(k) - 0x39CB5 on roster slot k's actor, else on every slot in order: the records after
 * the actor (next[], while contained and its descendants, 0x1B1EE) up to the first whose type is in ds:2CCE (0x39C8E:
 * 0x80..0x85, 0x87, 0x5F, 0xB8, 0x60, 0x109, 0xB4, 0xD1, 0xD2), then 0x1B8B8(1, that type, the actor) - the type's first
 * record in the subtree loses one (deleted when it was the last). nuvie's objects follow the model. */
int U6ObjListBridge::rest_eat(int k)
{
    static const int food[14] = { 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x87, 0x5F, 0xB8, 0x60, 0x109, 0xB4, 0xD1, 0xD2 };
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("rest: eating inside another list operation"); return -1; }
    Party *party = Game::get_game()->get_party();
    int n = party->get_party_size();
    if(k < 0 || k >= n)
        { stop("rest: eating for a slot outside the party"); return -1; }
    sync_payload();
    int owner = -1, t = -1;
    for(int pass = -1; pass < n && owner < 0; pass++)
    {
        Actor *who = party->get_actor(pass < 0 ? k : pass);
        if(!who) { stop("rest: a party slot without an actor"); return -1; }
        int a = who->get_actor_num();
        for(int r = m->nxt[a]; r >= 0 && (m->flags[r] & 0x18) && m->is_desc(a, r); r = m->nxt[r])
        {
            int w = m->objw[r] & 0x3FF;
            for(int i = 0; i < 14 && t < 0; i++)
                if(w == food[i]) t = w;
            if(t >= 0) { owner = a; break; }
        }
    }
    if(owner < 0)
        return 0;
    std::vector<int> recs; std::vector<int> old_q; std::vector<Obj *> objs;
    for(int r = m->first_child(owner); r >= 0 && (m->flags[r] & 0x18) && m->is_desc(owner, r); r = m->nxt[r])
    {
        Obj *o = record_obj(r);
        if(!o) { stop("rest: an unbound record in the eater's things"); return -1; }
        recs.push_back(r); old_q.push_back(m->qty[r]); objs.push_back(o);
    }
    U6ObjList::Mem trial(*m);
    trial.subtract(1, t, owner);
    if(trial.pred_fail != m->pred_fail || trial.ub_events != m->ub_events || trial.uninit != m->uninit || trial.hang != m->hang)
        { stop("rest: undefined behaviour in the model (0x1B8B8)"); return -1; }
    int gone = -1, less = -1;
    for(size_t i = 0; i < recs.size(); i++)
    {
        if(trial.objw[recs[i]] == 0) { if(gone >= 0) { stop("rest: 0x1B8B8 deleted more than one record"); return -1; } gone = (int)i; }
        else if(trial.qty[recs[i]] != old_q[i]) less = (int)i;
    }
    if(gone < 0 && less < 0)
        { stop("rest: 0x1B8B8 changed nothing"); return -1; }
    if(gone >= 0 && objs[gone]->container && objs[gone]->container->start())
        { stop("rest: the eaten record holds objects"); return -1; }
    m->subtract(1, t, owner);
    if(less >= 0)
        objs[less]->qty = m->qty[recs[less]] & 0xFF;
    if(gone >= 0)
    {
        txn_begin(U6OL_CLEANUP);
        Game::get_game()->get_usecode()->destroy_obj(objs[gone], 0, false);
        txn_end();
    }
    bind_events();
    verify();
    return shadow ? 1 : -1;
}

/* [U6 orig] plan 109i-42 §180: the staff's 0x32BC7 - 0x19D00(staff), its first direct child whatever its type; the spell
 * is that child's quality byte (0x4EE5 + 2c). 1 and the quality, 0 no child ("No effect"), -1 inactive / stopped. */
bool U6ObjListBridge::book_children(Obj *book, std::vector<std::pair<uint8, bool> > &kids)
{
    kids.clear();
    if(!shadow) return false;
    int r = obj_record(book);
    if(r < 0x100 || u6_objw(book) != m->objw[r]) return false;
    for(int c = m->first_child(r); c >= 0; c = m->next_child(r, c))
    {
        Obj *o = record_obj(c);
        if(!o || bound_destroyed(o) || o->get_container_obj() != book || ((m->qty[c] >> 8) & 0xFF) != o->quality)
            { kids.clear(); return false; }
        kids.push_back(std::make_pair((uint8)((m->qty[c] >> 8) & 0xFF), (m->objw[c] & 0x3FF) == 0x3A));
    }
    if(kids.size() != (book->container ? book->container->count() : 0))   // a nuvie child the model does not hold
        { kids.clear(); return false; }
    return true;
}

int U6ObjListBridge::staff_first_child(Obj *staff, int *quality)
{
    *quality = 0;
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("staff: inside another operation"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    int r = obj_record(staff);
    if(r < 0x100 || (m->flags[r] & 0x18) != 0x18 || u6_objw(staff) != m->objw[r])
        { stop("staff: the staff is not a bound readied record of the same word"); return -1; }
    int c = m->first_child(r);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST staff first child of %d: %d quality %d\n", r, c, c >= 0 ? (m->qty[c] >> 8) & 0xFF : -1);
    if(c < 0) return 0;
    Obj *o = record_obj(c);
    if(!o || bound_destroyed(o) || ((m->qty[c] >> 8) & 0xFF) != o->quality)
        { stop("staff: the first child has no live object of the same quality"); return -1; }
    *quality = (m->qty[c] >> 8) & 0xFF;
    return 1;
}

/* [U6 orig] plan 109i-42 §180: after 0x25495 returned, 0x1B8B8(spell << 8 | 1, 0x150, staff) - the first charge 0x150 of
 * that quality under the staff (descendants, 0x1B1EE) loses one unit; 0x150 is not stackable (ds:0765), so it is deleted
 * (0x1AC65). As rest_eat: a trial copy, at most one deletion, nuvie's object destroyed after the model. The staff's
 * record is the one kept from the Use (the original keeps the index). 1 deleted, 0 nothing matched, -1 inactive / stopped. */
int U6ObjListBridge::staff_charge_use(Obj *staff, int rec, int spell)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("staff charge: inside another operation"); return -1; }
    if(rec < 0x100 || rec >= U6ObjList::N || rec_obj[rec] != staff || !m->objw[rec])
        { stop("staff charge: the staff's record changed during the spell"); return -1; }
    sync_payload();
    if(!shadow) return -1;
    std::vector<int> recs; std::vector<int> old_q; std::vector<Obj *> objs;
    for(int r = m->first_child(rec); r >= 0 && (m->flags[r] & 0x18) && m->is_desc(rec, r); r = m->nxt[r])
    {
        Obj *o = record_obj(r);
        if(!o || bound_destroyed(o)) { stop("staff charge: an unbound record under the staff"); return -1; }
        recs.push_back(r); old_q.push_back(m->qty[r]); objs.push_back(o);
    }
    const int qword = ((spell & 0xFF) << 8) | 1;
    U6ObjList::Mem trial(*m);
    trial.subtract(qword, 0x150, rec);
    if(trial.pred_fail != m->pred_fail || trial.ub_events != m->ub_events || trial.uninit != m->uninit || trial.hang != m->hang)
        { stop("staff charge: undefined behaviour in the model (0x1B8B8)"); return -1; }
    int gone = -1, less = -1;
    for(size_t i = 0; i < recs.size(); i++)
    {
        if(trial.objw[recs[i]] == 0) { if(gone >= 0) { stop("staff charge: 0x1B8B8 deleted more than one record"); return -1; } gone = (int)i; }
        else if(trial.qty[recs[i]] != old_q[i]) less = (int)i;
    }
    if(gone >= 0 && objs[gone]->container && objs[gone]->container->start())
        { stop("staff charge: the used record holds objects"); return -1; }
    m->subtract(qword, 0x150, rec);
    if(less >= 0)
        objs[less]->qty = m->qty[recs[less]] & 0xFF;
    if(gone >= 0)
    {
        txn_begin(U6OL_CLEANUP);
        Game::get_game()->get_usecode()->destroy_obj(objs[gone], 0, false);
        txn_end();
    }
    bind_events();
    verify();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST staff charge: staff %d spell %d record %d %s\n", rec, spell, gone >= 0 ? recs[gone] : -1,
                gone >= 0 ? "deleted" : (less >= 0 ? "reduced" : "no match"));
    if(!shadow) return -1;
    return gone >= 0 || less >= 0 ? 1 : 0;
}

/* [U6 orig] plan 109i-43-4: the rest's end puts the campfire's frame to 0 (word &= 0x3FF), in the model and nuvie */
bool U6ObjListBridge::rest_campfire_out()
{
    if(!shadow)
        return false;
    int r = rest_fire_rec;
    if(r < 0x100 || r >= U6ObjList::N)
        { stop("rest: no campfire record at the rest's end"); return false; }
    bind_events();
    int w0 = m->objw[r];
    m->objw[r] &= 0x3FF;
    Obj *o = record_obj(r);
    bool bound = o && !bound_destroyed(o);
    if(bound)
        o->frame_n = (m->objw[r] >> 10) & 0x3F;          // the campfire itself, or what took its record
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST rest campfire out: record %d word %x -> %x bound %d type %x\n", r, w0, m->objw[r], (int)bound, bound ? o->obj_n : 0);
    verify();
    return shadow;
}

/* [U6 orig] plan 109i-42 §124: 0x2787E 0x27CF8..0x27D12 - after the selected actor's step (its hazard and facing done by
 * nuvie) 0x26F03(0, roster[2C54]) on the model: a trial copy (its own random numbers, no hazards) decides whether the
 * model can run it (else -1, nothing changed, nuvie's native formation), then the live model draws in place and runs each
 * relocation's 0x1B578 -> 0x12F9B there (gather_hazard); a member's death compacts the run's roster at once (§68: the
 * cursor passes over the next member, roster[slot] takes the 5 points). nuvie's actors take the model's squares, words,
 * movement flags, status and movement points; the dead keep nuvie's death result (their restored points only). Not used
 * aboard, inside a command or transaction, with a rider (a corpser-held member: 0x26D19, §126), a body-part
 * type or a type other than the humans, the gargoyle 0x16B, the mouse 0x162 (§253) and a rider, or when a record is not
 * where nuvie has its actor. */
int U6ObjListBridge::step_formation(Actor *anchor)
try
{
    if(!shadow || cmd_on || !txns.empty() || !anchor)
        return -1;
    Game *game = Game::get_game();
    Party *party = game->get_party();
    ActorManager *am = game->get_actor_manager();
    if(game->get_player()->u6_aboard() || anchor != game->get_player()->get_actor() || !party->contains_actor(anchor))
        return -1; // plan 109 S15b-2b: 0x26F0B returns at 2C54 == 8E50 (the runtime alias too)
    int n = party->get_party_size();
    int a0 = anchor->get_actor_num();
    if(n < 1 || n > 16 || a0 <= 0 || a0 >= 0x100 || anchor->get_z() > 5)
        return -1;
    std::vector<int> snap;
    // plan 109i-42 §131/§135: horse riders (0x1AF) whose one back object is bound to the record 0x19613 picks, each its own
    struct Back { int a, rb; Obj *o; };
    std::vector<Back> backs;
    for(int i = 0; i < n; i++)
    {
        Actor *ac = party->get_actor(i);
        int t = ac->get_obj_n();
        std::list<Obj *> *l = ac->get_surrounding_obj_list();
        if(t == 0x1AF)
        {
            // (plan 109 §511, codex: the original's sleep dismounts a rider first - 0x2B5A4 / 0x34C80, U6Sleep.h - so an asleep
            //  rider is nuvie's own state: not taken)
            if(!l || l->size() != 1 || ac->is_sleeping())
                return -1;
            Obj *bo = l->front();
            int rb = obj_record(bo);
            // §132: show() / hide() write every body object's invisible bit - a shown rider with a visible back only
            if(rb < 0x100 || rb >= U6ObjList::N || rec_obj[rb] != bo || !bo->is_on_map() || bo->obj_n != 0x1AF
               || !ac->is_visible() || bo->is_invisible())
                return -1;
            for(size_t j = 0; j < backs.size(); j++)
                if(backs[j].rb == rb || backs[j].o == bo)
                    return -1;                           // §135: two riders with one back
            Back k = { ac->get_actor_num(), rb, bo };
            backs.push_back(k);
        }
        // [U6 orig] plan 109i-42 §253: the mouse 0x162 (Sherry joins) too - 0x26DC6's contact exception (26DC6:19, the
        // model U6Formation.h:84) and 0x263D4's one-frame-a-direction branch (263D4:188, U6Facing.h:262); nuvie's mouse
        // frame is its direction (U6Actor.cpp:547), so the model's word goes onto it unchanged
        // [U6 orig] plan 109 §511: a sleeper lies with its type's death word (0x2B5A4, U6Sleep.h; nuvie U6Actor::set_asleep /
        // wt_sleep) - 0x26F03 leaves it where it is (26F03:50, U6Formation.h): taken by its own type
        else if(l)
            return -1;
        else
        {
            int bt = ac->is_sleeping() ? ac->get_base_obj_n() : t;
            if(!((bt >= 0x178 && bt <= 0x19A) || bt == 0x16B || bt == 0x162))
                return -1;
        }
        snap.push_back(ac->get_actor_num());
    }
    sync_payload();
    status_sync_gather();
    if(!shadow)
        return 0;
    for(size_t i = 0; i < backs.size(); i++)
    {
        const Back &k = backs[i];
        if((m->flags[k.rb] & 0x18) != 0 || (m->objw[k.rb] & 0x3FF) != 0x1AF || u6_objw(k.o) != m->objw[k.rb]
           || m->X(k.rb) != k.o->x || m->Y(k.rb) != k.o->y || m->Z(k.rb) != k.o->z || rear_other_part(k.a) != k.rb)
            return -1;
    }
    const bool riders = !backs.empty();
    // records a rider run may change: the members' own and the riders' backs (the rest is refused before any change)
    std::set<int> may_change(snap.begin(), snap.end());
    for(size_t i = 0; i < backs.size(); i++)
        may_change.insert(backs[i].rb);
    auto changed_outside = [&](const U6ObjList::Mem &after, const std::vector<uint16> &w0, const std::vector<uint8> &p0) -> bool {
        for(int r = 0; r < U6ObjList::N; r++)
            if((after.objw[r] != w0[r] || memcmp(&after.pos[3 * r], &p0[3 * r], 3) != 0) && !may_change.count(r))
                return true;
        return false;
    };
    const std::vector<uint16> w_start(m->objw, m->objw + U6ObjList::N);
    const std::vector<uint8> p_start(m->pos, m->pos + 3 * U6ObjList::N);
    for(size_t i = 0; i < snap.size(); i++)
    {
        int a = snap[i];
        Actor *ac = am->get_actor((uint8)a);
        if(!ac->is_alive())
            continue;
        // plan 109 §496 G1: a representation-A member whose record word is the amulet 0x4C (its 0x1B26F is refused
        // unconditionally, U6ObjList.h relocate) takes part as the original's: 0x26F03 reads its record, the relocation is
        // refused (U6Gather reloc_untested). Another A word could relocate there - no A -> B here (codex): not admitted
        if((m->flags[a] & 0x18) != 0 && f4c_contained.count(a) && (m->objw[a] & 0x3FF) == 0x4C)
            continue;
        if(m->objw[a] == 0 || (m->flags[a] & 0x18) != 0 || m->X(a) != ac->get_x() || m->Y(a) != ac->get_y() || m->Z(a) != ac->get_z())
            return -1;
    }
    if(m->level != anchor->get_z())
        return -1;
    CallOwner owner(this);
    hz_home.clear(); hz_back.clear(); hz_owner.clear();
    std::vector<int> draws;
    std::string why;
    struct Out { int a; int x, y, z, objw, mf, st, mp; };
    std::set<int> dead_riders_live;                      // §134
    std::vector<int> swap_live;                          // §150: the live run's 0x19613 picks when they exchanged the backs
    std::vector<Out> outs;
    for(int pass = 0; pass < 2 && why.empty(); pass++)
    {
        bool live = pass == 1;
        std::unique_ptr<U6ObjList::Mem> trial(live ? NULL : new U6ObjList::Mem(*m));
        U6ObjList::Mem *x = live ? m : trial.get();
        U6Vehicle::State vs;
        if(!u6ol_vehicle_state(vs, x, tf, basetile, why))
            { if(!live) return -1; break; }
        GatherRun gr;
        gr.setup(this, x, vs, tf, basetile, &draws, live);
        gr.g.cx = anchor->get_x(); gr.g.cy = anchor->get_y(); gr.g.cz = anchor->get_z();
        gr.g.f2cc2 = party->is_in_combat_mode() ? 1 : 0;
        gr.copy = !live; gr.native_update = false;
        gr.fresh = true; gr.pre = !live; gr.hazard_gather = true; gr.step_form = true; gr.rider_party = riders;
        for(size_t i = 0; i < backs.size(); i++)
            gr.rider_heads.push_back(backs[i].a);
        uint8_t *mf0 = x->move_flags; void (*td0)(void *, int) = x->tile_damage; void *tc0 = x->tile_damage_ctx; int k0 = x->dat06e6;
        gr.mf_out = mf0; gr.td_out = td0; gr.tc_out = tc0; gr.k_out = k0;
        if(gr.leader != a0 || (gr.g.d2c54 & 0xFF) >= vs.n)
            { if(!live) return -1; why = "step formation: the selected actor is not the run's leader"; break; }
        GatherScope scope(this, x, live);
        x->move_flags = vs.move_flags; x->tile_damage = GatherRun::tile_damage; x->tile_damage_ctx = &gr;
        x->dat06e6 = step_damage_suppressed() ? 0 : 1;   // [U6 orig] 06E6: the relocations' MF bit 3 and 0x12F9B
        U6Gather::formation(gr.g, a0, 0);
        scope.restore();
        if(!gr.hz_why.empty())
            why = "step formation: " + gr.hz_why;
        else if(gr.damage)
            why = "step formation: not translated: a member forms over a damaging square (0x12F9B)";
        else if(gr.fail || gr.blocks)
            why = "step formation: not translated: an unloaded square or a facing outside the model";
        else if(gr.g.undefined || x->pred_fail || x->ub_events || x->uninit || x->hang)
            why = "step formation: undefined behaviour in the model (0x26F03)";
        else if(gather_refused_contained(gr.g, x, f4c_contained))
            why = "step formation: not translated: a refused relocation (0x1B26F -1) left a party member contained";
        if(!live && !why.empty())
            return -1;                                   // the trial decided against it: nothing was changed
        // plan 109i-42 §131/§132: with a rider, only the members' records and the moving rider's back may change. After a
        // live effect (a hazard's Lua, a corpser escape) the translated effects change other records: then every back
        // keeps its binding and map state, and every back but the moving rider's keeps its word and square
        if(riders && why.empty())
        {
            bool effects = live && (gr.hazards || gr.corpser_ran);
            bool bad = !effects && changed_outside(*x, w_start, p_start);
            // the anchor is not a member of its own formation (and is not applied below)
            if(x->objw[a0] != w_start[a0] || memcmp(&x->pos[3 * a0], &p_start[3 * a0], 3) != 0)
                bad = true;
            // §135: every living rider's 0x19613 still picks its own back. [U6 orig] plan 109i-42 §150: the original keeps
            // no owner (0x19613 / 0x1A62D find the back by geometry), so its geometry can exchange the riders' backs: an
            // effect-free run with no dead rider whose picks are a permutation of the riders' own backs is taken, and
            // nuvie's body lists follow the live run's picks afterwards (below). Anything else is refused as before
            bool any_dead = false, same = true, swapped_bad = false;
            // plan 109 §511: against the riders' backs as they own them now - a live hazard re-owns them by the model's
            // geometry before its Lua (gather_hazard), and a dead rider's went with its dismount
            std::vector<int> picks(backs.size(), -1), curr(backs.size(), -1);
            for(size_t i = 0; i < backs.size(); i++)
            {
                // (codex: a rider the run's sleep dismounted alive - 0x2B5A4 -> 0x34C80 - lost its back as a dead one did)
                bool dead = gr.dead_riders.count(backs[i].a) || (x->astat[backs[i].a] & 0x10) || (x->objw[backs[i].a] & 0x3FF) != 0x1AF;
                any_dead = any_dead || dead;
                if(dead)
                    continue;
                Actor *rd = am->get_actor((uint8)backs[i].a);
                std::list<Obj *> *l = rd ? rd->get_surrounding_obj_list() : NULL;
                curr[i] = l && l->size() == 1 ? obj_record(l->front()) : -1;
                picks[i] = rear_other_part_in(*x, backs[i].a);
                if(curr[i] < 0)
                    bad = true;
                else if(picks[i] != curr[i])
                    same = false;
            }
            (void)any_dead;
            if(!bad && !same)
            {
                bool perm = true;
                std::set<int> cs, seen;
                for(size_t i = 0; i < backs.size(); i++)
                    if(curr[i] >= 0) cs.insert(curr[i]);
                for(size_t i = 0; i < backs.size() && perm; i++)
                    if(curr[i] >= 0 && (!cs.count(picks[i]) || !seen.insert(picks[i]).second))
                        perm = false;
                if(!perm)
                    bad = swapped_bad = true;
                else if(live)
                    swap_live = picks;
            }
            for(size_t i = 0; i < backs.size() && effects && !bad; i++)
            {
                if(curr[i] < 0)
                    continue;                            // §134: a dead rider's back went with 0x2B5A4's dismount
                int rb = curr[i];
                Obj *bo = rec_obj[rb];
                bool start = false;
                for(size_t j = 0; j < backs.size(); j++)
                    if(backs[j].rb == rb && backs[j].o == bo) start = true;
                if(!bo || !start || obj_record(bo) != rb || destroyed_bound.count(bo) || (x->flags[rb] & 0x18) != 0)
                    bad = true;
            }
            if(bad)
            {
                if(!live) return -1;
                why = swapped_bad ? "step formation: the riders' backs by the model's geometry are not their own backs exchanged (not translated)"
                                  : "step formation: a record outside the riders' bodies changed (not translated)";
            }
        }
        if(riders && !live && gr.pre_hazard)
            return -1;                                   // a hazard / corpser escape with a rider: nuvie's formation
        if(live && why.empty())
            dead_riders_live = gr.dead_riders;
        if(live && why.empty())
            for(size_t i = 0; i < snap.size(); i++)
            {
                int a = snap[i];
                Out o = { a, x->X(a), x->Y(a), x->Z(a), x->objw[a], vs.move_flags[a], x->astat[a], gr.g.mpts[a] };
                outs.push_back(o);
            }
    }
    if(!why.empty())
        { hz_restore(); stop(why); return 0; }
    bind_events();
    // nuvie's actors take the model's results (the anchor is not a member of its own formation)
    char b[200];
    for(size_t i = 0; i < outs.size(); i++)
    {
        const Out &o = outs[i];
        if(o.a == a0)
            continue;
        Actor *a = am->get_actor((uint8)o.a);
        a->set_moves_left((sint8)(o.mp & 0xFF));
        if((o.st & 0x10) || !a->is_alive())
            continue;                                    // dead: nuvie's death result stands
        if((m->flags[o.a] & 0x18) && f4c_contained.count(o.a))
            { a->set_movement_flags(o.mf); a->u6_set_status_byte(o.st); continue; }   // plan 109 §496 G1: a contained A record - hidden
        a->u6_place((uint16)o.x, (uint16)o.y, (uint8)o.z);
        U6Actor *u = static_cast<U6Actor *>(a);
        if(u6_objw_actor(a) != o.objw)                   // (plan 109 §511: a sleeper's death word - its actor type kept)
        {
            u->u6_set_type_keep_frame(o.objw & 0x3FF);
            u->u6_take_frame((o.objw >> 10) & 0x3F);
        }
        a->set_movement_flags(o.mf);
        a->u6_set_status_byte(o.st);
        if(u6_objw_actor(a) != o.objw)
            { snprintf(b, sizeof(b), "step formation: party member %d's word %x differs from the model's %x", o.a, u6_objw_actor(a), o.objw); stop(b); return 0; }
    }
    // [U6 orig] plan 109i-42 §131: the moving rider's back as the run left it - 0x1B26F's body() and 0x263D4 (as actor_face).
    // plan 109 §511: each living rider's back as it owns it now (a live hazard may have re-owned it by the geometry); it
    // must be one of the riders' backs before the run
    std::vector<Obj *> cur(backs.size(), (Obj *)NULL);
    for(size_t i = 0; i < backs.size(); i++)
    {
        const Back &k = backs[i];
        if(dead_riders_live.count(k.a) || (m->objw[k.a] & 0x3FF) != 0x1AF)
            continue;                                    // §134: a dead rider's back went with its dismount (§511: a sleeper's too)
        Actor *rider = am->get_actor((uint8)k.a);
        std::list<Obj *> *l = rider->get_surrounding_obj_list();
        Obj *bo = l && l->size() == 1 ? l->front() : NULL;
        int rb = bo ? obj_record(bo) : -1;
        bool start = false;
        for(size_t j = 0; j < backs.size(); j++)
            if(backs[j].rb == rb && backs[j].o == bo) start = true;
        if(!bo || !start || rec_obj[rb] != bo || (m->flags[rb] & 0x18) != 0)
            { stop("step formation: the rider's back is not bound as before the run"); return 0; }
        cur[i] = bo;
        ObjManager *om = game->get_obj_manager();
        txn_begin(U6OL_FACE, rider);
        bo->frame_n = m->objw[rb] >> 10;
        if(bo->x != m->X(rb) || bo->y != m->Y(rb) || bo->z != m->Z(rb))
        {
            if(!om->remove_obj_from_map(bo))
                { txn_end(); stop("step formation: the rider's back to move is not on the map"); return 0; }
            bo->x = m->X(rb); bo->y = m->Y(rb); bo->z = m->Z(rb);
            om->add_obj(bo, OBJ_ADD_TOP);
        }
        txn_end();
        if(u6_objw(bo) != m->objw[rb])
            { stop("step formation: the rider's back word differs from the model's"); return 0; }
    }
    // [U6 orig] plan 109i-42 §150: the backs exchanged by the original's geometry - each rider takes the object bound to
    // the record its 0x19613 now picks (every list is unlinked first: an unlink clears the object's actor flag), and the
    // back's quality names its rider as nuvie's own bodies do (U6Actor::init_surrounding_obj; the save keeps the model's).
    // plan 109 §511: from the backs as owned now (living riders only)
    if(!swap_live.empty())
    {
        std::vector<Obj *> to(backs.size(), (Obj *)NULL);
        for(size_t i = 0; i < backs.size(); i++)
        {
            if(!cur[i])
                continue;
            int p = swap_live[i];
            for(size_t j = 0; j < backs.size(); j++)
                if(cur[j] && obj_record(cur[j]) == p) to[i] = cur[j];
            if(!to[i] || rec_obj[p] != to[i] || rear_other_part(backs[i].a) != p)
                { stop("step formation: the riders' exchanged backs are not bound as the run left them"); return 0; }
        }
        for(size_t i = 0; i < backs.size(); i++)
            if(cur[i] && to[i] != cur[i])
                am->get_actor((uint8)backs[i].a)->unlink_surrounding_objects(false);
        for(size_t i = 0; i < backs.size(); i++)
            if(cur[i] && to[i] != cur[i])
            {
                Actor *rider = am->get_actor((uint8)backs[i].a);
                rider->add_surrounding_obj(to[i]);
                to[i]->quality = (uint8)backs[i].a;
                if(getenv("U6_OBJLIST_TRACE"))
                    fprintf(stderr, "U6OBJLIST step formation: rider %d's back is record %d (was %d)\n", backs[i].a, swap_live[i], obj_record(cur[i]));
            }
    }
    hz_home.clear(); hz_back.clear(); hz_owner.clear();
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST step formation on the model: anchor %d, %d members\n", a0, (int)snap.size());
    verify();
    return shadow ? 1 : 0;
}
catch(const CallCancelled &cancel)
{
    if(cancel.owner.same()) hz_restore();
    return 0;
}

bool U6ObjListBridge::teleport_wrapper0(int dx, int dy, int dz)
{
    return teleport_wrapper(0, dx, dy, dz, -1, -1, true);
}

bool U6ObjListBridge::teleport_wrapper(int mode, int dx, int dy, int dz, int lx, int ly, bool refresh, int si, int q)
try
{
    CallOwner owner(this);
    tele_started = false;
    std::vector<std::pair<int, Obj *> > a_to_b;             // plan 109 §468: A members relocated onto the map
    if(!shadow)
        return false;
    Game *game = Game::get_game();
    Party *party = game->get_party();
    Player *player = game->get_player();
    MapWindow *mw = game->get_map_window();
    ActorManager *am = game->get_actor_manager();
    if(cmd_on || !txns.empty())
        { stop("teleport: inside another operation"); return false; }
    for(std::set<int>::const_iterator oi = f4c_offchain.begin(); oi != f4c_offchain.end(); ++oi)
        if(party->contains_actor(am->get_actor((uint8)*oi)))
        {   // [U6 orig] plan 109 §438: 0x185DC's 0x1B26F of that record fails (0x1B38A) and is not looked at - not translated
            char tb[200]; snprintf(tb, sizeof(tb), "free L: a teleport of the party with member %d's record off the map chain (not translated)", *oi);
            stop(tb); return false;
        }
    if(party->is_in_vehicle())
        { vehicle_untranslated("a teleport while aboard (0x18668 aboard; plan 107d)"); return false; }
    if(game->get_player()->u6_alias) // plan 109 S15b-2b: 0x18668's aboard path with the roster on the map is not studied
        { vehicle_untranslated("a teleport in the runtime selector alias (0x18668 aboard, the party on the map)"); return false; }
    if(mw->u6_wizard_eye_active())
        { stop("teleport: during Wizard Eye (not translated)"); return false; }
    int n = party->get_party_size();
    // [U6 orig] plan 109i-42 §49: another member selected (ds:2C54 != 0 - solo mode, or 0x2A8DA's substitute) is
    // translated: 0x185BE's 0x13B62 runs 0x13AE6(0) (U6Gather::party_mode)
    if(n < 1 || n > 16 || party->get_member_num(player->get_actor()) < 0)
        { stop("teleport: the selected actor is not a party member"); return false; }
    for(int i = 0; i < n; i++)
    {
        Actor *a = party->get_actor(i);
        std::list<Obj *> *l = a->get_surrounding_obj_list();
        if(l && !l->empty())
            { stop("teleport: a party member with body objects (not translated)"); return false; }
    }
    // 0x183B2(0)'s rider loop and its 0x1838C on the old centre
    hz_home.clear();
    tele_started = true;                                 // from here a refusal is not a fallback to nuvie's own teleport
    if(mode == 2)
    {
        if(party->is_in_combat_mode())
            party->u6_party_mode_reset();                // 0x186ED
        mw->u6_centre_override(true, (uint16)lx, (uint16)ly);   // 0x18724/0x1873B
        if(!shadow) return false;
    }
    bool dismounted = static_cast<U6UseCode *>(game->get_usecode())->u6_party_dismount();
    owner.require();
    if(!dismounted)
        { if(shadow) stop("teleport: a rider could not get off"); return false; }
    uint16 ocx, ocy;
    mw->u6_effect_centre(ocx, ocy);
    int oz = m->level & 0xFFFF; // [U6 orig] 18668 / 183B2 read global 2C5A, even when actor records pack FFFF to F
    sync_payload();
    status_sync_gather();
    if(!seq_update(m, m->move_flags, m->tile_damage, m->tile_damage_ctx, m->dat06e6, ocx, ocy, oz, false) || !shadow)
        return false;
    // the roster to (old centre, level 0xF); nuvie parks the same members there, hidden
    struct Parked { Actor *a; uint16 x, y; uint8 z; bool vis; int id; unsigned lifetime; };
    std::vector<Parked> parked;
    std::vector<GatherOut> walked;
    int fcx = ocx, fcy = ocy, fcz = oz;                  // plan 109i-42 §75 / §87: the centre after the walk (0x13B62 / 0x1890C)
    if(mode == 0)
    {
        int k06e6 = m->dat06e6;
        m->dat06e6 = 0;
        for(int i = 0; i < n; i++)
        {
            int r = party->get_actor(i)->get_actor_num();
            if(m->Z(r) == 0xF)
                continue;
            // [U6 orig] plan 109 §494: 0x183B2(0)'s parking loop (183B2.c:79) does not test 0x1B26F - a -1 (before any
            // write) leaves the record where it is and the loop goes on; only this call's predecessor miss is taken back
            const int pf = m->pred_fail;
            if(m->relocate(r, 0xF, ocy, ocx) < 0)
            {
                if(m->pred_fail != pf && m->pred_fail != pf + 1)
                    { m->dat06e6 = k06e6; stop("teleport: the roster's parking relocation failed in the model"); return false; }
                m->pred_fail = pf;
                if(getenv("U6_OBJLIST_TRACE"))
                    fprintf(stderr, "U6OBJLIST teleport: member %d's parking relocation refused (0x1B26F -1) - it stays at %d,%d,%d\n", r, m->X(r), m->Y(r), m->Z(r));
            }
        }
        m->dat06e6 = k06e6;
    }
    else
    {
        // 0x183B2(2)'s walking rounds and the parking (its 0x1838C was nuvie's own update above): a trial on a copy (drawing
        // the random numbers), then the live model (replaying them)
        std::vector<int> wdraws;
        std::string wwhy;
        for(int pass = 0; pass < 2 && wwhy.empty(); pass++)
        {
            bool live = pass == 1;
            std::unique_ptr<U6ObjList::Mem> trial(live ? NULL : new U6ObjList::Mem(*m));
            U6ObjList::Mem *x = live ? m : trial.get();
            U6Vehicle::State vs;
            if(!u6ol_vehicle_state(vs, x, tf, basetile, wwhy))
                { break; }
            GatherRun gr;
            gr.setup(this, x, vs, tf, basetile, &wdraws, live);
            gr.g.cx = ocx; gr.g.cy = ocy; gr.g.cz = oz;
            gr.copy = !live; gr.native_update = false;
            gr.fresh = true; gr.pre = !live; gr.hazard_gather = true;   // plan 109i-42 §59: hazards and draws in place
            // plan 109i-42 §84 / §88: use_ladder's down ladder, and every 0x18668(1) - the same walk; the Gate Travel after the
            // telescope's "nowhere." starts it with the selected Avatar off the centre
            gr.allow_avatar = mode == 1 || (mode == 2 && tele_ladder_avatar);
            uint8_t *mf0 = x->move_flags; void (*td0)(void *, int) = x->tile_damage; void *tc0 = x->tile_damage_ctx; int k0 = x->dat06e6;
            gr.mf_out = mf0; gr.td_out = td0; gr.tc_out = tc0; gr.k_out = k0;
            GatherScope scope(this, x, live);
            x->move_flags = vs.move_flags; x->tile_damage = GatherRun::tile_damage; x->tile_damage_ctx = &gr; x->dat06e6 = 1;

            U6Gather::gather(gr.g, mode);
            scope.restore();

            if(!gr.hz_why.empty())
                wwhy = "ladder: " + gr.hz_why;
            else if(gr.damage)
                wwhy = "ladder: not translated: a party member walks over a damaging square (0x12F9B)";
            else if(gr.fail || gr.blocks)
                wwhy = "ladder: not translated: a rider, a non-party roster actor, a corpser or an unloaded square in the gathering";
            else if(gr.g.undefined || x->pred_fail || x->ub_events || x->uninit || x->hang)
                wwhy = "ladder: undefined behaviour in the model (0x183B2(2))";
            else if(gather_refused_contained(gr.g, x, f4c_contained))
                wwhy = "ladder: not translated: a refused relocation (0x1B26F -1) left a party member contained";
            else if(live && gr.at != wdraws.size())
                wwhy = "ladder: the live gathering drew other random numbers than the trial";
            if(live && wwhy.empty())
                { fcx = gr.g.cx; fcy = gr.g.cy; fcz = gr.g.cz; }   // the run's centre (a parked record's level is 0xF)
            if(live && wwhy.empty())
                for(int i = 0; i < gr.g.n; i++)          // the live roster (a death in the walk took one out, §68)
                {
                    int r = gr.g.roster[i];
                    GatherOut go = { r, x->objw[r], vs.move_flags[r], x->astat[r] };
                    walked.push_back(go);
                }

        }
        if(!wwhy.empty())
            { hz_restore(); stop(wwhy); return false; }
    }
    // nuvie parks the same members on the model's square (level 0xF), hidden; the walk's words, status and movement flags
    // (plan 109i-42 §68: nuvie's party count now - a member that died in the walk has left it; a dead Avatar stays as
    // nuvie's death left it)
    n = party->get_party_size();
    for(int i = 0; i < n; i++)
    {
        Actor *a = party->get_actor(i);
        int r = a->get_actor_num();
        if(!a->is_alive())
            continue;
        Parked p = { a, a->get_x(), a->get_y(), a->get_z(), a->is_visible(), r, actor_lifetime(r) };
        std::map<int, HzHome>::iterator h = hz_home.find(r);   // plan 109i-42 §61: where it stood before a gathering hazard
        if(h != hz_home.end() && h->second.epoch == model_generation && h->second.lifetime == actor_lifetime(r))
            { p.x = h->second.x; p.y = h->second.y; p.z = h->second.z; p.vis = h->second.vis; }
        if((m->flags[r] & 0x18) && f4c_contained.count(r))
            { a->hide(); continue; }                     // plan 109 §496 G1: its parking was refused - still contained, A
        parked.push_back(p);
        a->u6_place(m->X(r), m->Y(r), m->Z(r));   // the model's coordinates (0x1B26F masks them for a level != 0)
        a->hide();
    }
    for(size_t i = 0; i < walked.size(); i++)
    {
        if(walked[i].st & 0x10)
            continue;
        Actor *a = am->get_actor((uint8)walked[i].a);
        a->u6_set_status_byte(walked[i].st);
        U6Actor *u = static_cast<U6Actor *>(a);
        if(!((m->flags[walked[i].a] & 0x18) && f4c_contained.count(walked[i].a)))   // plan 109 §496 G1: an A record's word is its object's
        {
            u->u6_set_type_keep_frame(walked[i].objw & 0x3FF);
            u->u6_take_frame((walked[i].objw >> 10) & 0x3F);
        }
        a->set_movement_flags(walked[i].mf);
    }
    bind_events();
    bool unpark_done = false;
    CallCleanup unpark(owner, [&]() {
        tele_parking = false;
        if(unpark_done) return;
        for(size_t i = 0; i < parked.size(); i++)
        {
            const Parked &p = parked[i];
            if(p.lifetime != actor_lifetime(p.id) || am->get_actor((uint8)p.id) != p.a || !p.a->is_alive()) continue;
            p.a->u6_place(p.x, p.y, p.z);
            if(p.vis) p.a->show(); else p.a->hide();
        }
    });
    // [U6 orig] plan 109i-42 §75: a selected member's death in the walk ran 0x13B62 - the rest reads its centre: 0x18677..
    // 0x1867F's red gate search, 0x186DE's conversion 0x18746..0x1881A (the direction and the used record's quality chosen
    // before the walk, si / q); §87: a resurrection 0x1890C in the walk (the castle) changes the level too - 0x18746 adds si
    // to the level then, and 0x18828..0x1884C's refresh reads the new level
    if(mode == 2 && (fcx != ocx || fcy != ocy || fcz != oz))
    {
        if(si != 1 && si != -1)
            { stop("teleport: the walk's centre moved but the level change's direction is unknown"); return false; }
        dz = (fcz + si) & 0xFFFF; // [U6 orig] 18746 adds a word; up after resurrection is FFFF (§99)
        if(dz > 5 && dz != 0xFFFF)
            { stop("teleport: the walk's centre moved to a level the ladder's direction leaves (not supported)"); return false; }
        refresh = dz == 0 || dz == 5 || (dz == 1 && si == 1) || (dz == 4 && si == -1);
        dx = fcx; dy = fcy;
        if(dz == 1 && si == 1)
            { dx = ((fcx >> 2) & 0xF8) + (fcx & 7); dy = ((fcy >> 2) & 0xF8) + (fcy & 7); }
        else if(dz == 0 && si == -1)
        {
            dx = ((fcx << 2) & 0x3E0) + (fcx & 7) + ((q & 1) ? 8 : 0) + ((q & 2) ? 16 : 0);
            dy = ((fcy << 2) & 0x3E0) + (fcy & 7) + ((q & 4) ? 8 : 0) + ((q & 8) ? 16 : 0);
        }
    }
    // the red gate on the centre after the walk (not 0x186DE; 0x18673..0x1868B)
    if(mode != 2)
    {
        int lv = m->level; m->level = fcz;               // 0x19C67 reads ds:2C5A after the walk (§88: the castle's level 0)
        int g = m->find_type(fcy, fcx, 0x54);
        m->level = lv;
        if(g >= 0)
        {
            Obj *o = rec_obj[g];
            if(!o || (o->container && o->container->start()) || m->first_child(g) >= 0)
                { stop("teleport: the red gate on the old centre is unbound or holds objects"); return false; }
            if(!m->del(g))
                { stop("teleport: deleting the red gate does not end in the model"); return false; }
            txn_begin(U6OL_MOONGATE);
            game->get_obj_manager()->remove_obj_from_map(o);
            delete_obj(o);
            txn_end();
            bind_events();
            if(!shadow) return false;
        }
    }
    // the centre = the destination, 0x1838C there and the 28A0 = 1 egg pass; the view follows the centre (ds:2C5A too)
    if(!game->get_game_map()->u6_word_map((uint16)dz))
        { stop("teleport: destination word layer terrain is unavailable"); return false; }
    mw->u6_centre_override(true, (uint16)dx, (uint16)dy);
    if(!mw->u6_center_word((uint16)dx, (uint16)dy, (uint16)dz))
        { stop("teleport: destination word viewport was refused"); return false; }
    tele_parking = true;   // plan 109i-42-2a: the selected actor's record waits on level 0xF until 0x185BE
    if(!seq_update(m, m->move_flags, m->tile_damage, m->tile_damage_ctx, m->dat06e6, dx, dy, dz, false, mode != 2) || !shadow)
        return false;
    if(freed_defer && shadow)
    {
        // plan 109 §467 (codex): the castle's read has run in that update - a member record still free now is §388's case
        freed_defer = false;
        if(!f4c_freed.empty())
        {
            char fb[160];
            snprintf(fb, sizeof(fb), "free L: the member record %d was written out by the level-0xF window and stays free (word 0: not translated)", *f4c_freed.begin());
            f4c_freed.clear();
            stop(fb); return false;
        }
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST teleport %s: %d,%d,%d -> %d,%d,%d, %d parked\n", mode == 0 ? "0x18668(0)" : mode == 1 ? "0x18668(1)" : "0x186DE", ocx, ocy, oz, dx, dy, dz, (int)parked.size());
    // [U6 orig] plan 109i-42-2a: 0x186B7 0x18F86 (with its 0x1CB82); 0x186BC 0x39255 - the strip only in the views ds:04C0
    // 0x91 / 0x9E, then 0x132A6(1): on levels 1..4 a wind becomes calm (ds:2C53 = 0xFF, no random number)
    bool rendered = effect_render(true);
    owner.require();
    if(!rendered)
        { if(shadow) stop("teleport: 0x18F86 refused"); return false; }
    // (plan 109i-42 §30: the model's dat04c0 holds only 0 / 0x92 - 0x91 is nuvie's party view)
    if(refresh && Weather::u6_party_view_shown() && dz > 0 && dz < 5)
        game->get_weather()->u6_set_calm();
    // 0x186C4 0x13305(0) (0x186DE: only with the strip, 0x1884E..0x18856) - the zero-minute update with the party parked.
    // (plan 109i-42 §33: the earlier "next command waits" was the self-test calling the next command without letting the
    // game loop run the standing hazard's hit display it starts)
    if(refresh)
    {
        bool ok = game->get_script()->call_advance_time(0);
        owner.require();
        if(!ok || !shadow) { if(shadow) stop("teleport: 0x13305(0) refused"); return false; }
    }
    // 0x185BE(0): a structural trial on a copy (its own random numbers), then the live model (drawing in place - plan
    // 109i-42 §59, with 0x1B578's hazards where the formation puts a member on a damaging square)
    unsigned hz0 = gather_hazards;
    int nout = 0;
    std::vector<int> draws;
    std::string why;
    GatherOut outs[16];
    uint8_t wt_out[16], mp_out[16];
    uint8_t saved_wt_out = 0;                            // ds:2CC4 of the live run (plan 109i-42 ds2CC4)
    bool slot0_refused = false;                          // plan 109 §495: slot 0's relocation refused in the live run
    int fc_out[3] = { dx, dy, dz };                      // the live model's centre after 0x13B62
    for(int pass = 0; pass < 2 && why.empty(); pass++)
    {
        bool live = pass == 1;
        std::unique_ptr<U6ObjList::Mem> trial(live ? NULL : new U6ObjList::Mem(*m));
        U6ObjList::Mem *x = live ? m : trial.get();
        U6Vehicle::State vs;
        if(!u6ol_vehicle_state(vs, x, tf, basetile, why))
            { break; }
        GatherRun gr;
        gr.setup(this, x, vs, tf, basetile, &draws, live);
        gr.g.cx = dx; gr.g.cy = dy; gr.g.cz = dz;
        gr.g.f2cc2 = party->is_in_combat_mode() ? 1 : 0;
        // plan 109i-42 §49: 0x13AE6(0)'s 0x1838C inside 0x13B62 - live nuvie's own update (as plan 109i-40b), the copy's
        gr.copy = !live; gr.native_update = live;
        gr.fresh = true; gr.pre = !live;                 // plan 109i-42 §59: the formation's hazards and draws in place
        uint8_t *mf0 = x->move_flags; void (*td0)(void *, int) = x->tile_damage; void *tc0 = x->tile_damage_ctx; int k0 = x->dat06e6;
        gr.mf_out = mf0; gr.td_out = td0; gr.tc_out = tc0; gr.k_out = k0;
        GatherScope scope(this, x, live);
        x->move_flags = vs.move_flags; x->tile_damage = GatherRun::tile_damage; x->tile_damage_ctx = &gr;

        x->dat06e6 = 0;
        if(live && getenv("U6_OBJLIST_TRACE"))   // plan 109 §498 (G2 search): each roster record just before 0x185BE's loop
            for(int i = 0; i < vs.n; i++)
            {
                const int r = vs.roster[i], pf = x->pred_fail;
                const int pr = (x->flags[r] & 0x18) ? x->parent(r) : x->pred(r);
                x->pred_fail = pf;
                fprintf(stderr, "U6OBJLIST 185BE roster %d: record %d level %d flags %02x word %04x reachable %d pred %d\n",
                        i, r, x->Z(r), x->flags[r], x->objw[r], (int)x->reachable(r), pr);
            }
        // 0x185C8..0x185E9: every roster record (ds:8E50 now - nuvie's party after a death in the walk; a dead Avatar's
        // record too, from level 0xF) to the destination
        for(int i = 0; i < vs.n; i++)
        {
            // [U6 orig] plan 109 §494 (codex): 0x185BE:11 does not test 0x1B26F either - a refused member stays
            const int pf = x->pred_fail;
            if(x->relocate(vs.roster[i], dz, dy, dx) < 0)
            {
                if(x->pred_fail == pf || x->pred_fail == pf + 1) { x->pred_fail = pf; gr.g.refused.push_back(vs.roster[i]); }
                else gr.g.undefined = true;
            }
        }
        // plan 109 §468 (codex): a representation-A member's record now on the map is no A record any more - before the
        // formation's callbacks (a hazard query reads f4c_a_info); nuvie's side follows after the update (a_to_b)
        if(live)
            for(int i = 0; i < vs.n; i++)
            {
                const int r = vs.roster[i];
                if(r >= 1 && r < 0x100 && f4c_contained.count(r) && (x->flags[r] & 0x18) == 0)
                {
                    a_to_b.push_back(std::make_pair(r, f4c_contained[r]));
                    f4c_contained.erase(r); f4c_a_state.erase(r);
                }
            }
        x->dat06e6 = 1;
        if(!gr.g.undefined)
            U6Gather::formation_after(gr.g, mode);
        scope.restore();

        if(!gr.hz_why.empty())
            why = "teleport: " + gr.hz_why;
        else if(gr.damage)
            why = "teleport: not translated: a party member forms over a damaging square (0x12F9B)";
        else if(gr.fail)
            why = "teleport: not translated: a corpser, a rider or an unloaded square in the formation";
        else if(gr.g.undefined || x->pred_fail || x->ub_events || x->uninit || x->hang)
            why = "teleport: undefined behaviour in the model (0x185BE)";
        else if(gather_refused_contained(gr.g, x, f4c_contained))
            why = "teleport: not translated: a refused relocation (0x1B26F -1) left a party member contained";
        else if(live && gr.at != draws.size())
            why = "teleport: the live formation drew other random numbers than the trial";
        if(live && why.empty())
        {
            nout = gr.g.n;                               // the live roster (a death in the formation took one out, §68)
            for(int i = 0; i < nout; i++)
            {
                int r = gr.g.roster[i];
                GatherOut go = { r, x->objw[r], vs.move_flags[r], x->astat[r] };
                outs[i] = go; wt_out[i] = gr.g.wt[r]; mp_out[i] = gr.g.mpts[r];
            }
            saved_wt_out = gr.g.d2cc4 & 0xFF;
            // [U6 orig] plan 109 §495: slot 0's 0x1B26F refused (185BE:11 untested) - its record stays; 0x13B62's 0x13AE6(0)
            // keeps the destination centre when slot 0 was selected (13AE6.c:6), else takes roster[0]'s (old) square: the
            // model's centre after U6Gather::party_mode
            slot0_refused = gr.g.n > 0 && std::find(gr.g.refused.begin(), gr.g.refused.end(), gr.g.roster[0]) != gr.g.refused.end();
            fc_out[0] = gr.g.cx; fc_out[1] = gr.g.cy; fc_out[2] = gr.g.cz;
        }

    }
    if(gather_hazards != hz0)
        unpark_done = true;                              // plan 109i-42 §59: a hazard committed nuvie's party to the model
    if(!why.empty())
        { stop(why); return false; }
    bind_events();
    // [U6 orig] plan 109 §468: 0x185BE's 0x1B26F took a representation-A member's record (a contained object since a read)
    // out of its container onto the destination square - the record is a map object now: representation B (the block
    // object consumed, its children the member's inventory, as a read's map entry - f4c_take_actor)
    for(size_t i = 0; i < a_to_b.size() && shadow; i++)
    {
        const int r = a_to_b[i].first;
        Obj *co = a_to_b[i].second;
        if(!co) { stop("teleport: a contained member record's block object is missing (not translated)"); return false; }
        f4c_take_actor(co, r, m->Z(r), m->Y(r), m->X(r), m->objw[r]);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST teleport: member %d's contained record relocated onto the map (word %04x at %d,%d,%d) - representation B\n",
                    r, m->objw[r], m->X(r), m->Y(r), m->Z(r));
    }
    if(!shadow) return false;
    // nuvie's actors take the model's results
    tele_parking = false;
    unpark_done = true;
    char b[200];
    for(int i = 0; i < nout; i++)
    {
        const GatherOut &go = outs[i];
        Actor *a = am->get_actor((uint8)go.a);
        if((m->flags[go.a] & 0x18) && f4c_contained.count(go.a))
        {   // plan 109 §496 G1: 0x185BE's 0x1B26F refused a representation-A record (0x4C) - still a contained object: no
            // square, no word of its own, its actor stays hidden; the roster's tables (status, movement flags, worktype, mpts)
            a->u6_set_status_byte(go.st); a->set_movement_flags(go.mf);
            a->u6_set_worktype_byte(wt_out[i]); a->set_moves_left(mp_out[i]);
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST teleport: member %d's contained record refused (0x1B26F -1) - it stays representation A\n", go.a);
            continue;
        }
        a->u6_place(m->X(go.a), m->Y(go.a), m->Z(go.a));
        if(go.st & 0x10)
            continue;                                    // a dead Avatar: on the model's square, otherwise nuvie's death result
        a->u6_set_status_byte(go.st);
        U6Actor *u = static_cast<U6Actor *>(a);
        u->u6_set_type_keep_frame(go.objw & 0x3FF);
        u->u6_take_frame((go.objw >> 10) & 0x3F);
        a->set_movement_flags(go.mf);
        a->u6_set_worktype_byte(wt_out[i]);
        a->set_moves_left(mp_out[i]);
        a->show();
        if(u6_objw_actor(a) != go.objw)
            { snprintf(b, sizeof(b), "teleport: party member %d's word %x differs from the model's %x", go.a, u6_objw_actor(a), go.objw); stop(b); return false; }
    }
    hz_home.clear();
    player->set_party_mode(party->get_actor(0));
    // plan 109i-42 §49: set_actor wrote the old selected actor's worktype (1) and slot 0's (2) - the model's 0x13B62 stands
    for(int i = 0; i < nout; i++)
        am->get_actor((uint8)outs[i].a)->u6_set_worktype_byte(wt_out[i]);
    party->u6_set_saved_worktype(saved_wt_out);           // [U6 orig] 0x185BE's 0x13B62 wrote ds:2CC4 (plan 109i-42 ds2CC4)
    for(std::set<int>::const_iterator it = f4c_actors.begin(); it != f4c_actors.end(); it++)
    {   // plan 109 §471 (codex): leader_update skipped them inside the arrest's teleport - nuvie's actor must match now
        const int fa = *it;
        Actor *a = am->get_actor((uint8)fa);
        const int w = m->objw[fa] & 0xFFFF;
        if(!a || a->get_x() != m->X(fa) || a->get_y() != m->Y(fa) || a->get_z() != m->Z(fa)
           || a->get_obj_n() != (w & 0x3FF) || a->get_frame_n() != (w >> 10) || (m->flags[fa] & 0x18) != 0)
            { stop("teleport: a party member whose record is a map object differs from its record after the apply (not translated)"); return false; }
    }
    if(slot0_refused)
    {
        // plan 109 §495: the selected record stayed where it was - the view on the model's centre (the destination, or
        // roster[0]'s square when 0x13AE6(0) selected again), not on the actor
        mw->u6_centre_override(true, (uint16)fc_out[0], (uint16)fc_out[1]);
        if(!mw->u6_center_word((uint16)fc_out[0], (uint16)fc_out[1], (uint16)fc_out[2]))
            { stop("teleport: final word viewport was refused"); return false; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST teleport: slot 0's relocation refused (0x1B26F -1) - the view stays on the centre %d,%d,%d\n", fc_out[0], fc_out[1], fc_out[2]);
    }
    else if(dz == 0xFFFF)
    {
        // 185BE does not select again when slot 0 was already selected: retain raw global (133,160,FFFF), not (33,60,F).
        mw->u6_centre_override(true, (uint16)dx, (uint16)dy);
        if(!mw->u6_center_word((uint16)dx, (uint16)dy, (uint16)dz))
            { stop("teleport: final word viewport was refused"); return false; }
    }
    else mw->centerMapOnActor(player->get_actor());
    arrest_aboard = false;                               // (plan 109 §469: this teleport only)
    verify();
    return shadow;
}
catch(const CallCancelled &cancel)
{
    if(cancel.owner.same()) hz_restore();
    return false;
}

bool U6ObjListBridge::vehicle_exit_skiff(Obj **selected)
try
{
    veh_obj = NULL; veh_destroyed.clear(); veh_new = -1;
    veh_left_blk = -1; veh_left_k = -1; veh_left_reused = NULL; veh_left_free = false;   // plan 109 S4b(c): only a switch uses them
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("vehicle: leaving into the skiff inside another operation"); return false; }
    Actor *v = Game::get_game()->get_actor_manager()->get_actor(0);
    if(!vehicle_aboard_model() || m->objw[0] != u6_objw_actor(v) || m->X(0) != v->get_x() || m->Y(0) != v->get_y() || m->Z(0) != v->get_z())
        { stop("vehicle: record 0 is not nuvie's vehicle when leaving into the skiff"); return false; }
    if(tf.size() < 0x800)
        { stop("vehicle: no flags1 table"); return false; }
    sync_payload();
    vehicle_sync_status();
    std::string why;
    std::vector<int> draws;
    int made, del;
    std::unique_ptr<U6ObjList::Mem> owned_t(new U6ObjList::Mem(*m));
    U6ObjList::Mem *t = owned_t.get();
    bool ok = vehicle_sequence(t, draws, false, -1, false, &made, &del, why);
    owned_t.reset();
    if(!ok)
        { stop(why); return false; }
    Obj *original_skiff = record_obj(del);
    if(!vehicle_sequence(m, draws, true, -1, false, &made, &del, why))
        { stop(why); return false; }
    veh_obj = rec_obj[del];
    veh_new = made;
    bind_events();
    txn_begin(U6OL_VEHICLE);
    if(!vehicle_cargo_apply(veh_cargo)) { txn_end(); return false; }
    if(selected) *selected = original_skiff;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vehicle skiff exit: skiff record %d, ship record %d, %d draws\n", del, made, (int)draws.size());
    return true;
}
catch(const CallCancelled &cancel)
{
    if(cancel.owner.same()) hz_restore();
    return false;
}

/* [U6 orig] plan 107c-2: after nuvie's own switch / skiff exit: its new vehicle object takes the record 0x274B5 made
 * (on the map, or in record 0's inventory for a stowed skiff / raft) */
/* [U6 orig] plan 109 S4b(c): 0x2722E:65-66 0x1B59D(0x10, 0, L) with L's number reused by Y - Y into record 0 (its flags'
 * take / temporary bits kept, the model's); false when the switch has no such record */
bool U6ObjListBridge::vehicle_left_stow(Actor *v0)
{
    if(veh_left_free)
        return true;                                     // plan 109 free L: record 0 took a free record, nuvie nothing
    if(!veh_left_reused || veh_new < 0)
        return false;
    Obj *y = veh_left_reused;
    v0->inventory_add_object(y, NULL, false);
    y->set_ok_to_take((m->flags[veh_new] & 1) != 0);
    y->set_temporary((m->flags[veh_new] & 0x20) != 0);
    return true;
}

void U6ObjListBridge::vehicle_sequence_end(Obj *made)
{
    if(!in_txn(U6OL_VEHICLE))
        return;
    txn_end();
    if(!shadow)
        return;
    char b[220];
    if(veh_destroyed.size() != 1 || veh_destroyed[0] != veh_obj)
        { snprintf(b, sizeof(b), "vehicle: nuvie destroyed %d objects (the original deletes the boarded record only)", (int)veh_destroyed.size()); stop(b); return; }
    if(veh_left_reused || veh_left_free)
    {
        // [U6 orig] plan 109 S4b(c): Y in record 0; the old vehicle object is the written-out block's record at L's ordinal
        // (plan 109 free L: no Y - the free record L is record 0's first child with no nuvie object)
        Obj *y = veh_left_reused; veh_left_reused = NULL;
        bool lfree = veh_left_free; veh_left_free = false;
        Actor *v0 = Game::get_game()->get_actor_manager()->get_actor(0);
        std::map<int, std::vector<U6ObjList::Rec8> >::const_iterator tf_it = m->tmp_files.find(veh_left_blk);
        std::map<int, std::vector<Obj *> >::iterator bo = blk_objs.find(veh_left_blk);
        if(lfree ? (veh_new < 0 || !made || rec_obj[veh_new] || m->free_link != veh_new || m->nxt[0] != veh_new || m->parent(veh_new) != 0)
                 : (veh_new < 0 || !made || rec_obj[veh_new] != y || !y->is_in_inventory() || y->get_actor_holding_obj() != v0 || m->parent(veh_new) != 0))
            { stop(lfree ? "vehicle: the free old vehicle record is not record 0's first child" : "vehicle: the record that reused the old vehicle's number is not in record 0"); return; }
        if(tf_it == m->tmp_files.end() || bo == blk_objs.end() || veh_left_k < 0 || veh_left_k >= (int)tf_it->second.size()
           || veh_left_k >= (int)bo->second.size() || bo->second[veh_left_k] != NULL)
            { stop("vehicle: the old vehicle's place in the written-out block is gone"); return; }
        const uint8_t *rb = tf_it->second[veh_left_k].b;
        int loc = rb[1] | rb[2] << 8 | rb[3] << 16, w = rb[4] | rb[5] << 8;
        if(!made->is_on_map() || made->x != (loc & 0x3FF) || made->y != ((loc >> 10) & 0x3FF) || made->z != ((loc >> 20) & 0xF)
           || u6_objw(made) != w || (made->qty & 0xFF) != rb[6])
            { snprintf(b, sizeof(b), "vehicle: the old vehicle object differs from its written-out record (word %x qty %d at %d,%d,%d)", w, rb[6], loc & 0x3FF, (loc >> 10) & 0x3FF, (loc >> 20) & 0xF); stop(b); return; }
        bo->second[veh_left_k] = made;
        veh_left_blk = -1; veh_left_k = -1;
        veh_new = -1;
        vehicle_aboard_check();
        return;
    }
    if(veh_new < 0 || !made || rec_obj[veh_new])
        { stop("vehicle: the old vehicle object and its record do not match"); return; }
    bool stowed = (m->flags[veh_new] & 0x18) != 0;
    if(stowed ? !(made->is_in_inventory() && made->get_actor_holding_obj() == Game::get_game()->get_actor_manager()->get_actor(0) && m->parent(veh_new) == 0)
              : !(made->is_on_map() && made->x == m->X(veh_new) && made->y == m->Y(veh_new) && made->z == m->Z(veh_new)))
        { stop("vehicle: the old vehicle object is not where the model put its record"); return; }
    if(m->objw[veh_new] != u6_objw(made) || (m->qty[veh_new] & 0xFF) != (made->qty & 0xFF))
        { snprintf(b, sizeof(b), "vehicle: the old vehicle (record %d word %x qty %d) differs from nuvie's object (word %x qty %d)", veh_new, m->objw[veh_new], m->qty[veh_new] & 0xFF, u6_objw(made), made->qty); stop(b); return; }
    bind(veh_new, made);
    veh_new = -1;
    vehicle_aboard_check();
}

bool U6ObjListBridge::vehicle_leave()
{
    veh_new = -1; veh_destroyed.clear(); veh_leave = false;
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("vehicle: leaving inside another operation"); return false; }
    Game *game = Game::get_game();
    Actor *v = game->get_actor_manager()->get_actor(0);
    if(!vehicle_aboard_model() || m->objw[0] != u6_objw_actor(v) || m->X(0) != v->get_x() || m->Y(0) != v->get_y() || m->Z(0) != v->get_z())
        { stop("vehicle: record 0 is not nuvie's vehicle when leaving"); return false; }
    {
        // [U6 orig] plan 109i-41a-2: 0x274B5 places the vehicle object and the party at the centre ds:2C56/2C58
        uint16 cx, cy; game->get_map_window()->u6_effect_centre(cx, cy);
        if(cx != v->get_x() || cy != v->get_y())
            { vehicle_untranslated("leaving with the centre off the vehicle's square (0x274B5 uses the centre)"); return false; }
    }
    std::string why;
    U6Vehicle::State ts;
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    if(!u6ol_vehicle_state(ts, t, tf, basetile, why))
        { delete t; stop(why); return false; }
    ts.cx = v->get_x(); ts.cy = v->get_y();
    int n = U6Vehicle::leave(ts);
    if(n < 0 || ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "vehicle: undefined behaviour in the model (leaving)";
    delete t;
    if(!why.empty())
        { stop(why); return false; }
    U6Vehicle::State s;
    u6ol_vehicle_state(s, m, tf, basetile, why);
    s.cx = v->get_x(); s.cy = v->get_y();
    veh_new = U6Vehicle::leave(s);
    bind_events();
    veh_leave = true;
    txn_begin(U6OL_VEHICLE);
    return true;
}

void U6ObjListBridge::vehicle_leave_end(Obj *obj)
{
    if(!in_txn(U6OL_VEHICLE))
        return;
    txn_end();
    veh_leave = false;
    if(!shadow)
        return;
    char b[200];
    if(!veh_destroyed.empty())
    {
        stop("vehicle: nuvie destroyed objects while leaving"); return;
    }
    int n = veh_new;
    if(n < 0 || !obj || !obj->is_on_map())
        { stop("vehicle: the left vehicle object is not on the map"); return; }
    bind(n, obj);
    m->objw[n] = u6_objw(obj);                           // a balloon is folded (0x349D2: 0x1A4) - nuvie's word
    if((m->qty[n] & 0xFF) != (obj->qty & 0xFF) || m->X(n) != obj->x || m->Y(n) != obj->y || m->Z(n) != obj->z)
        { snprintf(b, sizeof(b), "vehicle: the left vehicle (record %d qty %d at %d,%d,%d) differs from nuvie's object (qty %d at %d,%d,%d)", n, m->qty[n] & 0xFF, m->X(n), m->Y(n), m->Z(n), obj->qty, obj->x, obj->y, obj->z); stop(b); return; }
    verify();
}

// ---- plan 108: mounting and dismounting a horse -----------------------------------------------------------------

namespace {
struct HorseCan : public U6Horse::Callbacks
{
    U6ObjListBridge *b; U6ObjList::Mem *s; bool fail; int leader;
    bool can_move(int a, int x, int y) { return b->res_can_move(*s, a, x, y, &fail, leader) != 0; }
};
}

bool U6ObjListBridge::horse_mount(Actor *rider, Actor *horse)
{
    hm_rider = NULL; hm_word0 = -1; hm_body = -1; hm_old_body = NULL; hm_destroyed.clear();
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("mount: inside another operation"); return false; }
    int a = rider->get_actor_num(), h = horse->get_actor_num();
    char b[200];
    if(a <= 0 || h < 0xE0 || h > 0xFF || m->objw[a] == 0 || (m->flags[a] & 0x18) || m->X(a) != rider->get_x()
       || m->Y(a) != rider->get_y() || m->Z(a) != rider->get_z() || (m->objw[h] & 0x3FF) != 0x1AE || m->X(h) != horse->get_x()
       || m->Y(h) != horse->get_y() || m->Z(h) != horse->get_z())
        { stop("mount: the rider or the horse is not where the model has its record"); return false; }
    std::list<Obj *> *l = horse->get_surrounding_obj_list();
    if(!l || l->size() != 1 || obj_record(l->front()) < 0)
        { stop("mount: the horse's body object is not a single bound object"); return false; }
    if(m->first_child(h) >= 0)
        { stop("mount: the horse holds records (0x1AC65 would spill them; nuvie does not)"); return false; }
    sync_payload();
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Horse::State ts;
    ts.m = t; ts.z = t->level;
    U6Horse::mount(ts, a, h);
    const char *why = NULL;
    if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "mount: undefined behaviour in the model";
    else if(ts.body != obj_record(l->front()))
        { snprintf(b, sizeof(b), "mount: the record behind (%d) is not the horse's body (record %d)", ts.body, obj_record(l->front())); why = b; }
    delete t;
    if(why)
        { stop(why); return false; }
    U6Horse::State s;
    s.m = m; s.z = m->level;
    hm_word0 = m->objw[a];                               // [U6 orig] the rider's own word at 0x34AD8's 0x12F9B (plan 109i-18)
    U6Horse::mount(s, a, h);
    hm_rider = rider; hm_body = s.body; hm_old_body = l->front();
    txn_begin(U6OL_HORSE, rider);
    return true;
}

void U6ObjListBridge::horse_mount_end(Actor *rider)
{
    if(!in_txn(U6OL_HORSE))
        return;
    txn_end();
    hm_rider = NULL; hm_word0 = -1;
    if(!shadow)
        return;
    char b[200];
    bind_events();                                       // the horse's record ('D'): an actor record, freed by nuvie
    if(hm_destroyed.size() != 1 || hm_destroyed[0] != hm_old_body)
        { snprintf(b, sizeof(b), "mount: nuvie destroyed %d objects (the horse's body object expected)", (int)hm_destroyed.size()); stop(b); return; }
    destroyed_bound.erase(hm_old_body);
    unbind_obj(hm_old_body);
    std::list<Obj *> *l = rider->get_surrounding_obj_list();
    if(!l || l->size() != 1)
        { stop("mount: the rider has no single back object"); return; }
    Obj *o = l->front();
    int r = hm_body;
    if(obj_record(o) >= 0 || m->X(r) != o->x || m->Y(r) != o->y || m->Z(r) != o->z || (m->objw[r] & 0x3FF) != o->obj_n)
        { snprintf(b, sizeof(b), "mount: nuvie's back object (type %x at %d,%d,%d) is not the record behind (%d, word %x at %d,%d,%d)", o->obj_n, o->x, o->y, o->z, r, m->objw[r], m->X(r), m->Y(r), m->Z(r)); stop(b); return; }
    if((m->objw[r] >> 10) != o->frame_n)
        { snprintf(b, sizeof(b), "mount: the back keeps the horse body's frame %d in the original, nuvie made %d", m->objw[r] >> 10, o->frame_n); stop(b); return; }
    bind(r, o);
    int a = rider->get_actor_num();
    if(m->objw[a] != u6_objw_actor(rider))
        { snprintf(b, sizeof(b), "mount: the rider's word %x differs from nuvie's %x", m->objw[a], u6_objw_actor(rider)); stop(b); return; }
    hm_destroyed.clear();
    verify();
}

/* [U6 orig] plan 109i-42 §70: the original keeps no owner for a rider's back - 0x19613 / 0x1A62D take the first record of
 * the head's type with the opposite tile bit on the square the head's tile points to, 0x34D31 the first 0x1AF behind.
 * After a conversation horse for a rider that already rode (§60) a back nobody rides can be that record: nuvie's rider
 * then takes it as its back object and its own becomes nobody's (temporary as its record), before the step / facing /
 * idle / dismount moves or deletes it. Nothing to do without such a back. */
void U6ObjListBridge::rear_adopt(Actor *rider, int sel)
{
    if(!shadow || orphan_backs.empty() || !rider || sel < 0x100 || sel >= U6ObjList::N || !orphan_backs.count(sel))
        return;
    Obj *o = rec_obj[sel];
    std::list<Obj *> *l = rider->get_surrounding_obj_list();
    if(!o || !o->is_on_map() || o->is_actor_obj() || (l && l->size() > 1))
        { stop("rider's back: the model's back is not free and bound, or the rider has multiple backs"); return; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int a = 0; a < 0x100; ++a)
    {
        Actor *other = am->get_actor((uint8)a);
        std::list<Obj *> *parts = other ? other->get_surrounding_obj_list() : NULL;
        if(other != rider && parts && std::find(parts->begin(), parts->end(), o) != parts->end())
            { stop("rider's back: the selected object is still in another actor's body list"); return; }
    }
    ObjManager *om = Game::get_game()->get_obj_manager();
    int ro = -1;
    if(l && !l->empty())
    {
        Obj *own = l->front();
        ro = obj_record(own);
        if(ro < 0x100)
            { stop("rider's back: the rider's back object has no record"); return; }
        rider->unlink_surrounding_objects(false);
        orphan_backs.insert(ro);
        if((m->flags[ro] & 0x20) && !own->is_temporary())
            { own->set_temporary(); om->temp_obj_list_add(own); }
    }
    // 14A6A/1D03D/19613 include dead heads. Native init skipped their split body;
    // adopt the existing selected record without inventing or releasing an old Obj.

    orphan_backs.erase(sel);
    if(o->is_temporary())
        { o->set_temporary(false); om->temp_obj_list_remove(o); }   // a rider's back is never nuvie's temporary (§60)
    rider->add_surrounding_obj(o);
    if(getenv("U6_OBJLIST_TRACE"))
    {
        if(ro >= 0)
            fprintf(stderr, "U6OBJLIST rider's back: actor %d takes record %d, record %d is nobody's\n", rider->get_actor_num(), sel, ro);
        else
            fprintf(stderr, "U6OBJLIST rider's back: actor %d takes record %d with no previous native back\n", rider->get_actor_num(), sel);
    }
}

// Exercise ownership validation without creating/deleting Obj instances or pumping the game.
bool U6ObjListBridge::selftest_rear_owner_guard(int a, int kind)
{
    if(!getenv("U6_SELFTEST") || !shadow || a <= 0 || a >= 0x100 || kind < 0 || kind > 2) return false;
    ActorManager *am = Game::get_game()->get_actor_manager();
    Actor *rider = am->get_actor((uint8)a), *other = am->get_actor(a == 1 ? 2 : 1);
    std::list<Obj *> *parts = rider ? rider->get_surrounding_obj_list() : NULL;
    if(!other || !parts || parts->size() != 1 || rider->get_obj_n() != OBJ_U6_HORSE_WITH_RIDER) return false;
    Obj *o = parts->front();
    int sel = obj_record(o);
    if(sel < 0x100 || !o->is_actor_obj() || o->is_temporary()) return false;
    for(int i = 0; i < 0x100; ++i)
    {
        Actor *actor = am->get_actor((uint8)i);
        std::list<Obj *> *p = actor ? actor->get_surrounding_obj_list() : NULL;
        if(actor != rider && p && std::find(p->begin(), p->end(), o) != p->end()) return false;
    }
    const uint16 ow = m->objw[sel], mq = m->qty[sel];
    const uint8 fl = m->flags[sel];
    const int mx = m->X(sel), my = m->Y(sel), mz = m->Z(sel);
    const uint16 type = o->obj_n, frame = o->frame_n, quality = o->quality, qty = o->qty, x = o->x, y = o->y;
    const uint8 z = o->z, status = o->status;
    struct Restore
    {
        std::list<Obj *> *parts; std::list<Obj *> saved;
        Obj *o; Actor *foreign; ObjManager *om;
        std::set<int> &orphans; std::set<int> prior;
        Restore(std::list<Obj *> *p, Obj *obj, ObjManager *manager, std::set<int> &s)
            : parts(p), o(obj), foreign(NULL), om(manager), orphans(s), prior(s)
        { saved.swap(*parts); o->set_actor_obj(false); }
        ~Restore()
        {
            std::list<Obj *> *p = foreign ? foreign->get_surrounding_obj_list() : NULL;
            if(p) p->remove(o); // pointer nodes only, never delete the Obj
            parts->clear(); parts->swap(saved); // original nodes/order, no allocation on restore
            o->set_actor_obj(true);
            if(o->is_temporary()) { o->set_temporary(false); om->temp_obj_list_remove(o); }
            orphans.swap(prior);
        }
    };
    const std::set<int> old_orphans = orphan_backs;
    std::list<Obj *> old_other;
    std::list<Obj *> *other_parts = other->get_surrounding_obj_list();
    if(other_parts) old_other = *other_parts;
    bool checked = false;
    {
        Restore restore(parts,o,Game::get_game()->get_obj_manager(),orphan_backs);
        orphan_backs.insert(sel);
        if(kind == 1) { rider->add_surrounding_obj(o); rider->add_surrounding_obj(o); o->set_actor_obj(false); }
        if(kind == 2) { restore.foreign = other; other->add_surrounding_obj(o); o->set_actor_obj(false); }
        rear_adopt(rider,sel);
        std::list<Obj *> *now = rider->get_surrounding_obj_list();
        bool result = kind == 0 ? (shadow && now && now->size() == 1 && now->front() == o && o->is_actor_obj())
            : (!shadow && !o->is_actor_obj() && reason.find(kind == 1 ? "multiple backs" : "another actor") != std::string::npos);
        checked = result && o->obj_n == type && o->frame_n == frame && o->quality == quality && o->qty == qty
            && o->x == x && o->y == y && o->z == z && o->status == status
            && m->objw[sel] == ow && m->qty[sel] == mq && m->flags[sel] == fl
            && m->X(sel) == mx && m->Y(sel) == my && m->Z(sel) == mz;
    } // restore before inspecting results or allocating Lua values
    std::list<Obj *> *now = rider->get_surrounding_obj_list();
    other_parts = other->get_surrounding_obj_list();
    return checked && now && now->size() == 1 && now->front() == o && o->is_actor_obj()
        && !o->is_temporary() && orphan_backs == old_orphans
        && (other_parts ? *other_parts == old_other : old_other.empty());
}

/* 0x1A62D's pick for head a moving from its square (level z: the head's new level) */
int U6ObjListBridge::rear_body_pick(int a, int z)
{
    int la = m->objw[a] & 0x3FF, b1 = m->tf1(a);
    for(int d = 0; d < 8; d += 2)
    {
        if(!(b1 & m->dsb(0x75E + d)))
            continue;
        int c = m->first_at(z, m->dsc(0x1AA + d) + m->Y(a), m->dsc(0x1A2 + d) + m->X(a), m->tf2tab, m->bttab);
        while(c >= 0 && (c < 0x100 || (m->objw[c] & 0x3FF) != la || (m->tf1(c) & m->dsb(0x75E + (d ^ 4))) == 0))
            c = m->next_at();
        if(c >= 0)
            return c;
    }
    return -1;
}

/* [U6 orig] plan 109i-42 §223: 0x1A62D's pick for the ship record 0 where it stands - the model's own body() on a copy
 * (record 0 re-placed on its own square as 0x30227 does, ds:06E6 = 0: no step side effects); the hull records it moves,
 * in its order (d = 0, 2, 4, 6). ok false: the copy's relocation was refused or undefined */
std::vector<int> U6ObjListBridge::ship_picks_here()
{
    std::vector<int> picks;
    if(!shadow || !m || (m->objw[0] & 0x3FF) != 0x19C || (m->flags[0] & 0x18))
        return picks;
    std::unique_ptr<U6ObjList::Mem> c(new U6ObjList::Mem(*m));
    std::vector<int> log;
    c->reloc_log = &log; c->dat06e6 = 0; c->tile_damage = NULL; c->tile_damage_ctx = NULL;
    if(c->relocate(0, c->Z(0), c->Y(0), c->X(0)) < 0 || c->pred_fail || c->ub_events || c->uninit || c->hang)
        { picks.push_back(-1); return picks; }
    for(size_t i = 0; i < log.size(); i++)
        if(log[i] >= 0x100 && (c->objw[log[i]] & 0x3FF) == 0x19C)
            picks.push_back(log[i]);
    return picks;
}

/* [U6 orig] plan 109i-42 §223: nuvie's body list of the ship actor := the model's hull picks (0x1A62D finds them by
 * geometry; the original keeps no owner). The same objects: nuvie's list and order stay. Otherwise the list is rebuilt
 * (the fore part, frame < 8, first as U6Actor::set_direction_of_surrounding_ship_objs expects) and, place: after a
 * model move, every old part and every pick goes onto its record's square (nuvie moved its old list with the actor).
 * One pick is the original's too (plan 109i-42 §234: nuvie's ship turn places each part by its frame); more than two
 * are not translated. */
bool U6ObjListBridge::ship_adopt(Actor *ship, const std::vector<int> &picks, bool place, const char *what)
{
    char b[220];
    if(!picks.empty() && picks[0] < 0)
        { snprintf(b, sizeof(b), "%s: the ship's hull pick (0x1A62D on a copy) was refused", what); stop(b); return false; }
    if(picks.size() > 2)                                 // plan 109i-42 §234: one hull alone is 0x1A62D's too
        { snprintf(b, sizeof(b), "%s: a ship with %d hull records found by 0x1A62D (not translated)", what, (int)picks.size()); stop(b); return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    std::vector<Obj *> want;
    for(size_t i = 0; i < picks.size(); i++)
    {
        Obj *o = rec_obj[picks[i]];
        if(!o || destroyed_bound.count(o) || !o->is_on_map() || o->obj_n != OBJ_U6_SHIP || (m->flags[picks[i]] & 0x18))
            { snprintf(b, sizeof(b), "%s: hull record %d has no ship object on the map", what, picks[i]); stop(b); return false; }
        for(int k = 1; k < 0x100; k++)
        {
            Actor *other = am->get_actor((uint8)k);
            std::list<Obj *> *pl = other ? other->get_surrounding_obj_list() : NULL;
            if(pl && std::find(pl->begin(), pl->end(), o) != pl->end())
                { snprintf(b, sizeof(b), "%s: hull record %d is another actor's body", what, picks[i]); stop(b); return false; }
        }
        want.push_back(o);
    }
    std::list<Obj *> *l = ship->get_surrounding_obj_list();
    std::vector<Obj *> now;
    if(l) now.assign(l->begin(), l->end());
    if(std::set<Obj *>(now.begin(), now.end()) == std::set<Obj *>(want.begin(), want.end()) && now.size() == want.size())
        return true;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST ship parts: %d bound -> %d picked (%s)\n", (int)now.size(), (int)want.size(), what);
    if(place)
    {
        // the U6OL_MOVE transaction lets only the actor's own body objects leave / enter the map (allowed()): every
        // object placed here is in the list while it moves (old parts and picks), then the list becomes the picks
        std::vector<Obj *> all(now);
        for(size_t i = 0; i < want.size(); i++)
            if(std::find(all.begin(), all.end(), want[i]) == all.end()) all.push_back(want[i]);
        ship->unlink_surrounding_objects();
        for(size_t i = 0; i < all.size(); i++) ship->add_surrounding_obj(all[i]);
        for(size_t i = 0; i < all.size(); i++)
        {
            Obj *o = all[i];
            int r = obj_record(o);
            if(r < 0x100 || r >= U6ObjList::N || rec_obj[r] != o || (m->flags[r] & 0x18))
                { snprintf(b, sizeof(b), "%s: a ship part is not a bound map record", what); stop(b); return false; }
            if(o->x == m->X(r) && o->y == m->Y(r) && o->z == m->Z(r))
                continue;
            unsigned gen = model_generation;
            txn_begin(U6OL_MOVE, ship);
            bool placed = Game::get_game()->get_obj_manager()->move(o, m->X(r), m->Y(r), m->Z(r));
            if(gen != model_generation) return false;
            txn_end();
            if(!shadow) return false;
            if(!placed) { snprintf(b, sizeof(b), "%s: could not place a ship part on its record's square", what); stop(b); return false; }
        }
    }
    ship->unlink_surrounding_objects();
    for(int pass = 0; pass < 2; pass++)
        for(size_t i = 0; i < want.size(); i++)
            if((want[i]->frame_n < 8) == (pass == 0))
                ship->add_surrounding_obj(want[i]);
    return true;
}

/* [U6 orig] plan 109i-42 §224: 0x274B5(1)'s state on nuvie after the selected Avatar's death in an aboard switch walk:
 * the old skiff / raft an object held for the stowing (0x2722E puts local_4 into record 0 at the end), actor 0 emptied;
 * the party stays where gather_hazard put it (the model's squares), the selection as the resurrection left it */
void U6ObjListBridge::aboard_promote_leave()
{
    if(promoted_vehicle)
        return;                                          // a second hit after the first one's leave
    Obj *made = Game::get_game()->get_party()->u6_leave_vehicle_raw();
    if(!made)
        { stop("vehicle: the Avatar's death in an aboard switch from neither a skiff nor a raft (not translated)"); return; }
    promoted_vehicle = made;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST aboard switch: the party on foot after the selected Avatar's death (old vehicle %x)\n", made->obj_n);
}

/* [U6 orig] plan 109i-42 §223: after a boarding (0x2722E's 0x1B26F of record 0 onto the centre, which a death in the
 * gathering can have moved) the ship actor's parts are the model's picks there - none on another square */
bool U6ObjListBridge::vehicle_ship_parts(const char *what)
{
    if(!shadow)
        return false;
    Actor *v = Game::get_game()->get_actor_manager()->get_actor(0);
    if(!v || v->get_obj_n() != OBJ_U6_SHIP || (m->objw[0] & 0x3FF) != 0x19C || (m->flags[0] & 0x18))
        return true;
    if(ghost0 && m->Z(0) == 0)
    {
        // [U6 orig] plan 109 §473: the ghost ship's block not resident (a save made with its hull written out, §471): the
        // hull records are in that block's file - nuvie's objects init_ship bound wait unbound in the body list until a
        // read binds them (bind_events' pending check). Each must be a distinct, unbound ship object on the map that no
        // other actor owns (codex: init_ship takes whatever lies fore / aft)
        const int blk = (m->X(0) >> 7) + ((m->Y(0) >> 7) << 3);
        bool resident = false;                           // (codex: the party on another level - no surface block resident)
        for(int s = 0; s < 4 && m->level == 0; s++) if(m->slots[s] == blk) resident = true;
        if(!resident)
        {
            std::list<Obj *> *l = v->get_surrounding_obj_list();
            std::set<Obj *> seen;
            ActorManager *am = Game::get_game()->get_actor_manager();
            for(std::list<Obj *>::iterator k = l ? l->begin() : std::list<Obj *>::iterator(); l && k != l->end(); ++k)
            {
                Obj *o = *k;
                bool owned = false;
                for(int a = 1; a < 0x100 && o; a++)
                {
                    std::list<Obj *> *pl = am->get_actor((uint8)a) ? am->get_actor((uint8)a)->get_surrounding_obj_list() : NULL;
                    if(pl && std::find(pl->begin(), pl->end(), o) != pl->end()) owned = true;
                }
                if(!o || !seen.insert(o).second || obj_record(o) >= 0 || !o->is_on_map() || o->obj_n != OBJ_U6_SHIP || owned)
                    { stop("load: the ghost ship's hull (its block written out) is not two distinct unbound ship objects of its own (not translated)"); return false; }
            }
            if(!l || l->empty() || l->size() > 2)
                { stop("load: the ghost ship's hull (its block written out) has no or more than two parts (not translated)"); return false; }
            ghost_hull_pending = true;
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST vehicle: %s - the ghost ship's block %d is written out: %d hull part(s) wait unbound\n", what, blk, (int)l->size());
            return true;
        }
    }
    if(m->Z(0) != m->level)
        return true;
    return ship_adopt(v, ship_picks_here(), false, what);
}

/* 0x19613 (0x196AA..0x19748) for head a on level ds:2C5A */
int U6ObjListBridge::rear_other_part(int a)
{
    return rear_other_part_in(*m, a);
}

int U6ObjListBridge::rear_other_part_in(U6ObjList::Mem &mm, int a)
{
    U6ObjList::Mem *m = &mm;                             // the same body on the given model
    int t = m->objw[a] & 0x3FF, f = m->tf1(a) & 0xF0, x = m->X(a), y = m->Y(a), want;
    if(f == 0x80) { y--; want = 0x20; }
    else if(f == 0x40) { x++; want = 0x10; }
    else if(f == 0x20) { y++; want = 0x80; }
    else if(f == 0x10) { x--; want = 0x40; }
    else return a;
    for(int c = m->first_at(m->level, y, x, m->tf2tab, m->bttab); c >= 0; c = m->next_at())
        if((m->objw[c] & 0x3FF) == t && (m->tf1(c) & want))
            return c;
    return a;
}

/* plan 109i-42 §70: after a load nuvie's riders adopted their backs (U6Actor::init: type and quality on the square behind)
 * before the model was built - each takes the record 0x19613 picks instead when that is a back nobody rides */
void U6ObjListBridge::rear_load_fixup()
{
    if(!shadow || orphan_backs.empty())
        return;
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int a = 1; a < 0x100 && shadow; a++)
    {
        Actor *o = am->get_actor((uint8)a);
        if(o && o->get_obj_n() == OBJ_U6_HORSE_WITH_RIDER && (m->objw[a] & 0x3FF) == 0x1AF && m->Z(a) == m->level)
            rear_adopt(o, rear_other_part(a));
    }
}

/* plan 109i-42 §70: U6Actor::move, before nuvie takes the rider's back off the map to move it */
void U6ObjListBridge::rear_step(Actor *rider, uint8 new_z)
{
    if(!shadow || orphan_backs.empty() || !rider || rider->get_obj_n() != OBJ_U6_HORSE_WITH_RIDER)
        return;
    int a = rider->get_actor_num();
    if((m->objw[a] & 0x3FF) != 0x1AF || m->X(a) != rider->get_x() || m->Y(a) != rider->get_y() || m->Z(a) != rider->get_z())
        return;                                          // the step's own checks decide
    rear_adopt(rider, rear_body_pick(a, new_z));
}

/* [U6 orig] plan 109i-21: the conversation opcode 0x9C (0x208A1) - 0x34AC1(a, x, y, f, 0) on the model (copy first):
 * a to the centre square with its own word (the engine's move then runs 0x12F9B with that word, as mounting does),
 * f << 10 | 0x1AF, and a new back record behind. A rider already mounted (its back would be moved and another made),
 * a hidden / contained buyer (aboard) is not translated. */
bool U6ObjListBridge::horse_converse(Actor *rider, uint16 x, uint16 y, int f)
{
    hm_rider = NULL; hm_word0 = -1; hm_body = -1; hm_old_body = NULL; hm_destroyed.clear(); hc_old_back = NULL; hc_old_rec = -1;
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("conversation horse: inside another operation"); return false; }
    int a = rider->get_actor_num();
    if(a <= 0 || a >= 0x100 || m->objw[a] == 0 || (m->flags[a] & 0x18) || m->X(a) != rider->get_x() || m->Y(a) != rider->get_y()
       || m->Z(a) != rider->get_z() || Game::get_game()->get_party()->is_in_vehicle())
        { stop("conversation horse: the buyer is not on the map where the model has its record (aboard: not translated)"); return false; }
    // [U6 orig] plan 109i-42 §60: a buyer that already rides - 0x34AD8's 0x1B26F carries its back along with the old frame
    // (0x1B559), 0x34AEC gives the new word and 0x34B46.. makes another back: two backs, the old one nobody's. nuvie's
    // FORCE move carries the back object by the same offset; the engine then takes it off the rider (it stays on the map,
    // bound to its record) before init_from_obj makes the new one
    Obj *old_back = NULL;
    int old_rec = -1, old_f = 0;
    if((m->objw[a] & 0x3FF) == 0x1AF || rider->get_obj_n() == OBJ_U6_HORSE_WITH_RIDER)
    {
        rear_adopt(rider, rear_body_pick(a, m->level));   // plan 109i-42 §70: 0x34AD8's 0x1B26F carries this back
        if(!shadow)
            return false;
        std::list<Obj *> *l = rider->get_surrounding_obj_list();
        if((m->objw[a] & 0x3FF) != 0x1AF || rider->get_obj_n() != OBJ_U6_HORSE_WITH_RIDER || !l || l->size() != 1)
            { stop("conversation horse: a rider whose word / back object differs from the model's"); return false; }
        old_back = l->front();
        old_rec = obj_record(old_back);
        old_f = (m->objw[a] >> 10) & 6;
        if(old_rec < 0x100 || (m->objw[old_rec] & 0x3FF) != 0x1AF || m->X(old_rec) != old_back->x || m->Y(old_rec) != old_back->y
           || m->Z(old_rec) != old_back->z || (int)rider->get_z() != m->level)
            { stop("conversation horse: the rider's back is not its bound record on the centre's level"); return false; }
    }
    sync_payload();
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Horse::State ts;
    ts.m = t; ts.z = t->level;
    U6Horse::mount_converse(ts, a, f, y, x);
    bool bad = ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang;
    delete t;
    if(bad)
        { stop("conversation horse: undefined behaviour in the model (no free record for the back)"); return false; }
    U6Horse::State s;
    s.m = m; s.z = m->level;
    hm_word0 = m->objw[a];                               // the buyer's own word at 0x34AD8's 0x12F9B (plan 109i-18)
    U6Horse::mount_converse(s, a, f, y, x);
    hm_rider = rider; hm_body = s.body;
    if(old_back)
    {
        int ex = (x - m->dsc(0x1A2 + old_f)) & 0x3FF, ey = (y - m->dsc(0x1AA + old_f)) & 0x3FF;
        if(m->X(old_rec) != ex || m->Y(old_rec) != ey || m->Z(old_rec) != m->level)
            { stop("conversation horse: the model did not carry the old back behind the rider's old frame"); return false; }
        hc_old_back = old_back; hc_old_rec = old_rec;
    }
    txn_begin(U6OL_HORSE, rider);
    return true;
}

void U6ObjListBridge::horse_converse_end(Actor *rider)
{
    if(!in_txn(U6OL_HORSE))
        return;
    txn_end();
    hm_rider = NULL; hm_word0 = -1;
    if(!shadow)
        return;
    char b[220];
    bind_events();
    if(!hm_destroyed.empty())
        { stop("conversation horse: nuvie destroyed a bound object"); return; }
    std::list<Obj *> *l = rider->get_surrounding_obj_list();
    if(!l || l->size() != 1)
        { stop("conversation horse: the rider has no single back object"); return; }
    Obj *o = l->front();
    int r = hm_body;
    if(obj_record(o) >= 0 || m->X(r) != o->x || m->Y(r) != o->y || m->Z(r) != o->z || (m->objw[r] & 0x3FF) != o->obj_n
       || (m->objw[r] >> 10) != o->frame_n)
        { snprintf(b, sizeof(b), "conversation horse: nuvie's back object (type %x frame %d at %d,%d,%d, bound %d) is not the new record %d (word %x at %d,%d,%d)", o->obj_n, o->frame_n, o->x, o->y, o->z, obj_record(o) >= 0, r, m->objw[r], m->X(r), m->Y(r), m->Z(r)); stop(b); return; }
    // [U6 orig] 0x1A867 gives the record flags | 0x20 (temporary) - kept on the model only: nuvie's temporary objects are
    // cleaned up from its own list, and deleting an actor's back object there would leave the rider's list dangling; a
    // model cleanup of this back (the rider left out of the window) shows up as a deletion difference - a typed stop
    bind(r, o);
    int a = rider->get_actor_num();
    if(m->objw[a] != u6_objw_actor(rider))
        { snprintf(b, sizeof(b), "conversation horse: the rider's word %x differs from nuvie's %x", m->objw[a], u6_objw_actor(rider)); stop(b); return; }
    if(hc_old_back)
    {
        // plan 109i-42 §60: the old back - off the rider, on the map, still its record
        Obj *o = hc_old_back; int r = hc_old_rec;
        hc_old_back = NULL; hc_old_rec = -1;
        if(obj_record(o) != r || o->is_actor_obj() || o->get_engine_loc() != OBJ_LOC_MAP || m->X(r) != o->x || m->Y(r) != o->y
           || m->Z(r) != o->z || (m->objw[r] & 0x3FF) != o->obj_n || (m->objw[r] >> 10) != o->frame_n)
            { snprintf(b, sizeof(b), "conversation horse: the old back (type %x frame %d at %d,%d,%d) is not its record %d (word %x at %d,%d,%d) on the map", o->obj_n, o->frame_n, o->x, o->y, o->z, r, m->objw[r], m->X(r), m->Y(r), m->Z(r)); stop(b); return; }
        // plan 109i-42 §62: from now on an object of its own - its deletion (a temporary one goes in the cleanup, the
        // engine made it temporary when the record is) is an object's
        if(((m->flags[r] & 0x20) != 0) != o->is_temporary())
            { snprintf(b, sizeof(b), "conversation horse: the old back's temporary flag differs from record %d's flags %x", r, m->flags[r]); stop(b); return; }
        orphan_backs.insert(r);
    }
    hm_destroyed.clear();
    verify();
}

// Actual ownership must be checked even on a retry after stop(): native clear/create would otherwise delete
// the rear's children, another actor's shared rear, or the supposedly free slot's remaining inventory.
bool U6ObjListBridge::horse_dismount_ready(Actor *rider, Obj **selected_rear, uint8 *level)
{
    *selected_rear = NULL;
    if(!rider || rider->get_obj_n() != OBJ_U6_HORSE_WITH_RIDER) return false;
    static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    int d = (rider->get_frame_n() & 6) >> 1;
    int x = rider->get_x() - dx[d], y = rider->get_y() - dy[d];
    int z = shadow ? m->level : Game::get_game()->get_player()->get_actor()->get_z();
    int edge = z == 0 ? 0x3FF : 0xFF;
    if(x < 0 || y < 0 || x > edge || y > edge)
        { stop("dismount: the actual rear's square is outside this level"); return false; }
    if(shadow && rider->is_alive() && !orphan_backs.empty())
    {
        // plan 109i-42 §70: 0x34D31..0x34D5A deletes the first 0x1AF behind the old facing (no opposite-bit test)
        int c = m->first_at(z, y, x, m->tf2tab, m->bttab);
        while(c >= 0 && (m->objw[c] & 0x3FF) != 0x1AF)
            c = m->next_at();
        rear_adopt(rider, c);
        if(!shadow)
            return false;
    }
    std::list<Obj *> *l = rider->get_surrounding_obj_list();
    Obj *rear = NULL;
    if(l && l->size() == 1)
        rear = l->front();
    else if(!l && !rider->is_alive())
    {
        // A dead rider loaded from disk has no surrounding_objects (U6Actor::init). 34C80 still searches behind it.
        rear = Game::get_game()->get_obj_manager()->get_obj_of_type_from_location(OBJ_U6_HORSE_WITH_RIDER,x,y,z);
    }
    if(!rear || !rear->is_on_map() || rear->obj_n != OBJ_U6_HORSE_WITH_RIDER || rear->x != x || rear->y != y || rear->z != z)
        { stop("dismount: the actual rear is not a single on-map rider body"); return false; }
    if(rear->container && rear->container->start())
        { stop("dismount: the actual rear holds children"); return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    for(int i=0; i<0x100; ++i)
    {
        Actor *other = am->get_actor((uint8)i);
        std::list<Obj *> *parts = other && other != rider ? other->get_surrounding_obj_list() : NULL;
        if(parts && std::find(parts->begin(),parts->end(),rear) != parts->end())
            { stop("dismount: another actor also owns the rear"); return false; }
    }
    int slot = am->u6_next_free_actor();
    Actor *next = slot >= 0 ? am->get_actor((uint8)slot) : NULL;
    if(!next || (next->get_obj_n() != 0 && !arma_ghost(slot)) || next->get_surrounding_obj_list()
       || (next->get_inventory_list() && next->get_inventory_list()->start()))
        { stop("dismount: the actual free horse slot is not empty"); return false; }
    for(int i=0; i<ACTOR_MAX_READIED_OBJECTS; ++i)
        if(next->inventory_get_readied_object(i))
            { stop("dismount: the actual free horse slot still has readied objects"); return false; }
    *selected_rear = rear;
    *level = (uint8)z; // 34D75/34DCA: the current level, even when the rider is on another level
    return true;
}

bool U6ObjListBridge::horse_dismount(Actor *rider, Obj *rear, int word, uint16 *hx, uint16 *hy, bool *has_room, bool *rear_missing)
{
    hd_no_room = false; hd_a = false;
    hd_horse = -1; hd_body = -1; hm_body = -1; hm_destroyed.clear();
    *has_room = false; *rear_missing = false;
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("dismount: inside another operation"); return false; }
    int a = rider->get_actor_num();
    char b[200];
    if(a < 0 || a >= 0x100 || m->objw[a] == 0 || (m->flags[a] & 0x18) || m->X(a) != rider->get_x() || m->Y(a) != rider->get_y()
       || m->Z(a) != rider->get_z())
        { stop("dismount: the rider is not where the model has its record"); return false; }
    if(!rear || obj_record(rear) < 0)
        { stop("dismount: the rider's back is not a single bound object"); return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    Actor *sel = Game::get_game()->get_player()->get_actor();
    int leader = sel ? (m->objw[sel->get_actor_num()] & 0xFF) : 0;   // [U6 orig] 0x25DD5: roster[ds:2C54]'s word byte
    sync_payload();
    m->objw[a] = u6_objw_actor(rider);                   // the mounted word (the frame the back is found by)
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Horse::State ts;
    ts.m = t; ts.z = t->level;
    HorseCan tc; tc.b = this; tc.s = t; tc.fail = false; tc.leader = leader;
    U6Horse::dismount(ts, a, word, tc);
    const char *why = NULL;
    if(ts.undefined || tc.fail || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "dismount: undefined behaviour in the model (no free actor / record, or an unloaded square)";
    else if(ts.rear_missing || ts.body != obj_record(rear))
        { snprintf(b, sizeof(b), "dismount: the 0x1AF behind (%d) is not the selected actual rear (record %d)", ts.body, obj_record(rear)); why = b; }
    Actor *next = ts.horse >= 0 && ts.horse < 0x100 ? am->get_actor((uint8)ts.horse) : NULL;
    if(!why && (!next || am->u6_next_free_actor() != ts.horse || (next->get_obj_n() != 0 && !arma_ghost(ts.horse)) || next->get_surrounding_obj_list()
       || (next->get_inventory_list() && next->get_inventory_list()->start())))
        why = "dismount: the actual free horse slot is not empty or not the next free actor";
    for(int i=0; !why && i<ACTOR_MAX_READIED_OBJECTS; ++i)
        if(next->inventory_get_readied_object(i)) why = "dismount: the actual free horse slot still has readied objects";
    delete t;
    if(why)
        { stop(why); return false; }
    U6Horse::State s;
    s.m = m; s.z = m->level;
    HorseCan c; c.b = this; c.s = m; c.fail = false; c.leader = leader;
    U6Horse::dismount(s, a, word, c);
    hm_body = s.body;
    // the back record's deletion is bound now: the horse's new body record can be that same number
    hm_old_body = rec_obj[s.body];
    bind_events();
    *rear_missing = s.rear_missing;
    hd_no_room = s.no_room;
    hd_horse = s.horse; hd_body = s.horse_body;
    if(!s.no_room)
    {
        *hx = (uint16)s.hx; *hy = (uint16)s.hy; *has_room = true;
    }
    txn_begin(U6OL_HORSE, rider);
    return true;
}

// [U6 orig] plan 109 §450: 0x2B5A4's 0x34C80 on a representation-A record (its word 0x1AF, the block object's): the
// record's raw square (the parent word's bytes) is the rider's, its new word the member's saved word with the
// direction's frame (ds:8C30[r], ds:4D4C[r] - the member's), the 0x1AF behind that square searched and the horse made
// around it (0x363E9). Decided on a copy (U6Horse::dismount); a 0x1AF found behind is not translated
bool U6ObjListBridge::f4c_a_dismount(Actor *rider, uint16 *hx, uint16 *hy, bool *has_room, bool *rear_missing)
{
    hd_no_room = false; hd_a = false;
    hd_horse = -1; hd_body = -1; hm_body = -1; hm_old_body = NULL; hm_destroyed.clear();
    *has_room = false; *rear_missing = false;
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("free L: an A record's dismount inside another operation"); return false; }
    int a = rider->get_actor_num();
    Obj *co = f4c_contained.count(a) ? f4c_contained[a] : NULL;
    if(!co || !f4c_a_valid(a) || (m->objw[a] & 0x3FF) != 0x1AF)
        { stop("free L: an A record's dismount on a record that is not a valid contained 0x1AF"); return false; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    Actor *sel = Game::get_game()->get_player()->get_actor();
    int leader = sel ? (m->objw[sel->get_actor_num()] & 0xFF) : 0;   // [U6 orig] 0x25DD5: roster[ds:2C54]'s word byte
    sync_payload();
    const int base = rider->get_u6_saved_word() & 0x3FF;
    const int word = base | (U6Horse::frame_of(base, rider->get_movement_flags() & 7) << 10);
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Horse::State ts;
    ts.m = t; ts.z = t->level;
    HorseCan tc; tc.b = this; tc.s = t; tc.fail = false; tc.leader = leader;
    U6Horse::dismount(ts, a, word, tc);
    const char *why = NULL;
    if(ts.undefined || tc.fail || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "free L: an A record's dismount reads undefined memory (no free actor / record, or an unloaded square)";
    else if(ts.body >= 0)
        why = "free L: an A record's dismount deletes a 0x1AF behind the record's raw square (not translated)";
    Actor *next = ts.horse >= 0 && ts.horse < 0x100 ? am->get_actor((uint8)ts.horse) : NULL;
    if(!why && (!next || am->u6_next_free_actor() != ts.horse || (next->get_obj_n() != 0 && !arma_ghost(ts.horse)) || next->get_surrounding_obj_list()
       || (next->get_inventory_list() && next->get_inventory_list()->start())))
        why = "dismount: the actual free horse slot is not empty or not the next free actor";
    for(int i=0; !why && i<ACTOR_MAX_READIED_OBJECTS; ++i)
        if(next->inventory_get_readied_object(i)) why = "dismount: the actual free horse slot still has readied objects";
    delete t;
    if(why)
        { stop(why); return false; }
    U6Horse::State s;
    s.m = m; s.z = m->level;
    HorseCan c; c.b = this; c.s = m; c.fail = false; c.leader = leader;
    U6Horse::dismount(s, a, word, c);
    co->obj_n = m->objw[a] & 0x3FF; co->frame_n = (m->objw[a] >> 10) & 0x3F;   // the record's word: the block object's
    bind_events();
    *rear_missing = s.rear_missing;
    hd_no_room = s.no_room;
    hd_horse = s.horse; hd_body = s.horse_body; hd_a = true;
    if(!s.no_room)
        { *hx = (uint16)s.hx; *hy = (uint16)s.hy; *has_room = true; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST F4c-1 A dismount: record %d word %04x (raw square %d,%d), rear %s, horse %d body %d %s\n", a, m->objw[a], m->X(a), m->Y(a),
                s.rear_missing ? "missing" : "?", s.horse, s.horse_body, s.no_room ? "no room" : "placed");
    txn_begin(U6OL_HORSE, rider);
    return true;
}

bool U6ObjListBridge::horse_dismount_end(Actor *rider, Actor *horse)
{
    if(!in_txn(U6OL_HORSE))
        return false;
    txn_end();
    if(!shadow)
        return false;
    char b[200];
    if(hd_horse >= 0)                                    // the adoption in construct_begin / construct_end did not run
        { hd_horse = -1; stop("dismount: nuvie made no horse where the model put one"); return false; }
    bind_events();                                       // with no room: the horse's records
    if(!destroyed_bound.empty())
        { stop("dismount: nuvie destroyed a bound object the model kept"); return false; }
    bool back_gone = hd_a;                               // (plan 109 §450: an A record's dismount deletes no back)
    for(size_t i = 0; i < hm_destroyed.size(); i++) if(hm_destroyed[i] == hm_old_body) back_gone = true;
    if(!back_gone)
        { stop("dismount: nuvie did not delete the rider's back object"); return false; }
    hm_old_body = NULL;
    int a = rider->get_actor_num();
    if(hd_a)
    {
        // plan 109 §450: a representation-A record - its word is the block object's; nuvie's hidden actor keeps its own
        hd_a = false;
        Obj *co = f4c_contained.count(a) ? f4c_contained[a] : NULL;
        if(!co || m->objw[a] != ((co->obj_n & 0x3FF) | ((co->frame_n & 0x3F) << 10)) || !f4c_a_valid(a))
            { snprintf(b, sizeof(b), "free L: an A dismount's record word %x differs from its block object", m->objw[a]); stop(b); return false; }
    }
    else if(m->objw[a] != u6_objw_actor(rider))
        { snprintf(b, sizeof(b), "dismount: the rider's word %x differs from nuvie's %x", m->objw[a], u6_objw_actor(rider)); stop(b); return false; }
    if(horse && (hd_no_room ? horse->get_obj_n() != 0 || m->objw[horse->get_actor_num()] != 0
                  : (m->objw[horse->get_actor_num()] & 0x3FF) != 0x1AE))
        { stop("dismount: nuvie's horse differs from its live/deleted record"); return false; }
    hm_destroyed.clear();
    verify();
    hd_no_room = false;
    return shadow;
}

// ---- plans 109 / 110a: a thing used up --------------------------------------------------------------------------

int U6ObjListBridge::consume(Obj *k, int rule)
{
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("consume: inside another operation"); return -1; }
    int r = obj_record(k);
    if(r < 0)
        { stop("consume: the thing has no record"); return -1; }
    sync_payload();
    char b[200];
    int cnt = m->qty[r] & 0xFF;
    if(cnt != (k->qty & 0xFF))
        { snprintf(b, sizeof(b), "consume: record %d count %d / nuvie %d", r, cnt, k->qty & 0xFF); stop(b); return -1; }
    bool dec = rule == CONSUME_LOCKPICK ? cnt != 1
             : rule == CONSUME_FOOD ? (U6ObjList::Mem::stack_class(m->objw[r] & 0x3FF) != 0 && cnt > 1)
             : rule == CONSUME_GEM ? cnt > 1 : false;
    bool on_map = (m->flags[r] & 0x18) == 0;
    if(dec)
    {
        m->qty[r] = (m->qty[r] & 0xFF00) | ((m->qty[r] - 1) & 0xFF);   // the count byte only
        k->qty = (k->qty & 0xFF00) | ((k->qty - 1) & 0xFF);
        return 0;
    }
    // 0x1AC65(k) - its direct records first go to k's parent with k's state (into_container), on a copy first
    std::vector<int> kids;
    for(int c = m->first_child(r); c >= 0; c = m->next_child(r, c))
        kids.push_back(c);
    for(size_t i = 0; i < kids.size(); i++)
        if(!rec_obj[kids[i]])
            { stop("consume: a record inside it has no object"); return -1; }
    if(on_map && !kids.empty())
        { stop("consume: on the map with records inside (0x1AC65 relocates them to its square: not translated)"); return -1; }
    int par = m->parent(r), state = m->flags[r] & 0x18;
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    bool ok = t->del(r);
    const char *why = NULL;
    if(!ok || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "consume: undefined behaviour deleting it in the model";
    for(size_t i = 0; i < kids.size() && !why; i++)
        if(t->parent(kids[i]) != par || (t->flags[kids[i]] & 0x18) != state)
            why = "consume: a record inside it does not go to its parent";
    delete t;
    if(why)
        { stop(why); return -1; }
    Actor *holder = !on_map && par < 0x100 ? Game::get_game()->get_actor_manager()->get_actor((uint8)par) : NULL;
    Obj *pobj = !on_map && par >= 0x100 ? rec_obj[par] : NULL;
    if(!on_map && !holder && !pobj)
        { stop("consume: its parent has no object or actor"); return -1; }
    m->del(r);
    ObjManager *om = Game::get_game()->get_obj_manager();
    txn_begin(U6OL_COMMAND);
    for(size_t i = 0; i < kids.size(); i++)                // in the model's order (each to its parent)
    {
        Obj *o = rec_obj[kids[i]];
        // [U6 orig] 0x1B59D keeps the flags outside the location bits: no stacking, take / temporary bits kept
        uint8 keep = o->status & (OBJ_STATUS_OK_TO_TAKE | OBJ_STATUS_TEMPORARY);
        om->unlink_from_engine(o);
        if(holder) holder->inventory_add_object_nostack(o);
        else om->moveto_container(o, pobj, false);
        o->status = (o->status & ~(OBJ_STATUS_OK_TO_TAKE | OBJ_STATUS_TEMPORARY)) | keep;
    }
    om->unlink_from_engine(k);
    delete_obj(k);
    txn_end();
    bind_events();                                       // the thing's 'D'
    destroyed_bound.erase(k);
    verify();
    return 1;
}

/* [U6 orig] plan 109 §510: the Slime spell 0x233B4 (233B4.c:16-17) looks at a square's first record only - 0x19C1A
 * map_objects_first_at(z, y, x) on the live model, once (it resets the global iterator; the spell reads nothing more of
 * it) - and takes it when it is below 0x100: an object first hides any actor behind it. The record must be nuvie's actor
 * at that square (not a contained record, not a dead proxy); anything else is a named stop. 1 (rec: the record, -1
 * none), -1 inactive / stopped. */
int U6ObjListBridge::slime_first(int x, int y, int z, int *rec, bool first)
{
    *rec = -1;
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("slime: inside another operation"); return -1; }
    door_flush();
    sync_payload();                                      // (every square: a converted actor's word can change a later query)
    if(first) verify();                                  // (codex: once per cast)
    if(!shadow) return -1;
    if(m->level != z || !square_loaded(x, y, z) || !m->tf2tab || !m->bttab)
        { stop("slime: layer differs / the square is not loaded"); return -1; }
    const int u0 = m->uninit, p0 = m->pred_fail, e0 = m->ub_events, h0 = m->hang;
    int r = m->first_at(z, y, x, m->tf2tab, m->bttab);
    if(m->uninit != u0 || m->pred_fail != p0 || m->ub_events != e0 || m->hang != h0)
        { stop("slime: undefined behaviour in the square query (0x19C1A)"); return -1; }
    if(r >= 0 && r < 0x100)
    {
        Actor *a = Game::get_game()->get_actor_manager()->get_actor((uint8)r);
        if(!a || f4c_contained.count(r) || (m->flags[r] & 0x18) != 0 || a->get_obj_n() == 0 || u6ol_dead_proxy(*m, r, a)
           || a->get_x() != m->X(r) || a->get_y() != m->Y(r) || a->get_z() != m->Z(r))
            { stop("slime: the square's first record is not nuvie's actor there"); return -1; }
    }
    *rec = r;
    return 1;
}

/* [U6 orig] plan 109 §509: the Slime spell 0x233B4 (233B4.c:22-26) on a converted record r > 0xDF: while 0x19D00(r) >= 0,
 * 0x1AC65(that child) - each deletion spills the child's own records to r (its parent), the next turn deletes them: every
 * record under r goes. On a copy first, then the live model; nuvie deletes the actor's inventory (contents with it) inside a
 * command transaction. 0x1AC65's 0x1AC7D-0x1AC9A (033A for a shown inventory) and 0x1A081 (word 0x177 only) do not apply
 * to an actor's things beyond the model's own del. 1 done (0 records too), -1 inactive / stopped. */
int U6ObjListBridge::slime_strip(Actor *a)
{
    if(!shadow || !a)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("slime: inside another operation"); return -1; }
    const int r = a->get_actor_num();
    if(r <= 0xDF || r >= 0x100 || f4c_contained.count(r))
        { stop("slime: the converted actor is not a map record above 0xDF"); return -1; }
    door_flush();   // (codex) txn_begin must not bring a pending door's 0x27D71 in between the model's deletion and nuvie's
    sync_payload(); verify();
    if(!shadow) return -1;
    std::vector<int> recs;                               // every record under r, the model's order
    std::vector<int> st(1, r);
    while(!st.empty())
    {
        int p = st.back(); st.pop_back();
        for(int c = m->first_child(p); c >= 0; c = m->next_child(p, c))
            { recs.push_back(c); st.push_back(c); }
        if(recs.size() > (size_t)U6ObjList::N)
            { stop("slime: the records under the actor do not end"); return -1; }
    }
    std::set<Obj *> mine;                                // nuvie: the inventory with everything inside
    std::vector<Obj *> top;
    U6LList *inv = a->get_inventory_list();
    std::vector<Obj *> q;
    for(U6Link *l = inv ? inv->start() : NULL; l; l = l->next) { top.push_back((Obj *)l->data); q.push_back((Obj *)l->data); }
    while(!q.empty())
    {
        Obj *o = q.back(); q.pop_back();
        if(!mine.insert(o).second) continue;
        if(o->container)
            for(U6Link *l = o->container->start(); l; l = l->next) q.push_back((Obj *)l->data);
    }
    std::set<Obj *> bound;
    for(size_t i = 0; i < recs.size(); i++)
    {
        Obj *o = rec_obj[recs[i]];
        if(!o || obj_record(o) != recs[i] || destroyed_bound.count(o))
            { stop("slime: a record under the actor has no object"); return -1; }
        bound.insert(o);
    }
    if(bound != mine)
        { stop("slime: nuvie's inventory differs from the records under the actor"); return -1; }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    const char *why = NULL;
    size_t n = 0;
    for(int c = t->first_child(r); c >= 0 && !why; c = t->first_child(r))
        if(!t->del(c) || ++n > recs.size()) why = "slime: deleting the actor's records does not end in the model";
    if(!why && (t->pred_fail || t->ub_events || t->uninit || t->hang))
        why = "slime: undefined behaviour deleting the actor's records in the model";
    for(size_t i = 0; i < recs.size() && !why; i++)
        if(t->objw[recs[i]] != 0) why = "slime: a record under the actor is left in the model";
    delete t;
    if(why)
        { stop(why); return -1; }
    for(int c = m->first_child(r); c >= 0; c = m->first_child(r))
        m->del(c);
    ObjManager *om = Game::get_game()->get_obj_manager();
    txn_begin(U6OL_COMMAND);
    for(size_t i = 0; i < top.size(); i++)
    {
        om->unlink_from_engine(top[i], false);   // (codex: 0x1AC65 runs no unready use code - a ring's / cloak's effect stays)
        delete_obj(top[i]);
    }
    txn_end();
    bind_events();
    for(std::set<Obj *>::iterator it = mine.begin(); it != mine.end(); it++)
        destroyed_bound.erase(*it);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST slime: actor %d's %d records deleted\n", r, (int)recs.size());
    verify();
    return shadow ? 1 : -1;
}

// ---- plan 110b: the torch Use 0x32661 ----------------------------------------------------------------------------

/* [U6 orig] plan 110b: 0x32661 (U6Torch.h) on a copy, then on the live model; nuvie's handling follows inside a command
 * transaction and torch_use_end binds the split-off record and compares. viewed_slot: nuvie's inventory view party
 * member (ds:04B3), shown: that view is on screen (ds:04C0 == 0x92), arm / arm2: its two hands (the cached
 * ds:E6E8 / ds:E6EE; a two-handed object holds both). A single unlit torch is readied in place whatever its holder's
 * hands hold - without a slot when they are full (plan 109i-42 §153). Returns the U6Torch kind, or -1 (no shadow /
 * stopped before anything is changed). */
int U6ObjListBridge::torch_use(Obj *o, int viewed_slot, bool shown, bool arm, bool arm2)
{
    torch_kind = -1; torch_made = -1; torch_lit = -1; torch_src = NULL;
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("torch: inside another operation"); return -1; }
    int r = obj_record(o);
    if(r < 0)
        { stop("torch: the torch has no record"); return -1; }
    sync_payload();
    char b[200];
    Party *party = Game::get_game()->get_party();
    if(viewed_slot < 0 || viewed_slot >= party->get_party_size() || viewed_slot >= 16)
        { stop("torch: the viewed party member is outside the party"); return -1; }
    int viewed = party->get_actor(viewed_slot)->get_actor_num();
    bool lit = (m->flags[r] & 0x80) != 0;
    if(lit != o->is_lit() || (m->objw[r] & 0x3FF) != 0x5A)
        { snprintf(b, sizeof(b), "torch: record %d flags %x word %x / nuvie lit %d", r, m->flags[r], m->objw[r], (int)o->is_lit()); stop(b); return -1; }
    int q = m->qty[r] & 0xFF, st = m->flags[r] & 0x18;
    if(!lit && (q != (o->qty & 0xFF) || (m->qty[r] >> 8) != o->quality))
        { snprintf(b, sizeof(b), "torch: record %d count %d quality %d / nuvie %d %d", r, q, m->qty[r] >> 8, o->qty, o->quality); stop(b); return -1; }
    bool full = arm && arm2;
    if(!lit && !full)
    {
        // [U6 orig] 0x13305(0) after lighting deletes a lit torch with count byte 0 among the party's direct records
        // (state != 0x10, 0x133E5-0x13477) - not translated here
        for(int i = 0; i < party->get_party_size(); i++)
        {
            int a = party->get_actor(i)->get_actor_num();
            for(int c = m->first_child(a); c >= 0; c = m->next_child(a, c))
                if((m->flags[c] & 0x18) != 0x10 && (m->objw[c] & 0x3FF) == 0x5A && (m->objw[c] >> 10) == 1 && (m->qty[c] & 0xFF) == 0)
                    { stop("torch: 0x13305(0) would burn out a party member's spent torch (not translated)"); return -1; }
        }
        // [U6 orig] plan 109i-42 §198: a single torch in a container (st == 8) becomes state 0x18 inside it - the model
        // does so; nuvie lights it in place (torch_use_end compares)
        if(q > 1 && st == 0 && o->z != m->level)
            { stop("torch: a torch stack on another level than ds:2C5A"); return -1; }
    }
    int b3 = m->dat04b3, c0 = m->dat04c0;
    m->dat04b3 = viewed_slot; m->dat04c0 = shown ? 0x92 : 0;
    uint16_t h1 = arm ? 1 : 0, h2 = arm2 ? 1 : 0;
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Torch::Result tr = U6Torch::use(*t, r, h1, h2, viewed, m->level);
    bool bad = tr.kind < 0 || t->pred_fail || t->ub_events || t->uninit || t->hang;
    delete t;
    if(bad)
        { m->dat04b3 = b3; m->dat04c0 = c0; stop("torch: undefined behaviour in the model (no free record / broken order)"); return -1; }
    h1 = arm ? 1 : 0; h2 = arm2 ? 1 : 0;
    U6Torch::Result res = U6Torch::use(*m, r, h1, h2, viewed, m->level);
    m->dat04b3 = b3; m->dat04c0 = c0;
    bind_events();                                       // the burnt-out torch's 'D'
    torch_kind = res.kind; torch_made = res.made; torch_lit = res.lit; torch_src = o;
    txn_begin(U6OL_COMMAND);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST torch: record %d kind %d lit %d made %d hand %d\n", r, res.kind, res.lit, res.made, res.hand);
    return res.kind;
}

void U6ObjListBridge::torch_use_end(Obj *lit_obj)
{
    if(torch_kind < 0 || !in_txn(U6OL_COMMAND))
        return;
    txn_end();
    int kind = torch_kind;
    torch_kind = -1;
    if(!shadow)
        return;
    char b[240];
    if(kind == U6Torch::TORCH_LIT)
    {
        if(!lit_obj)
            { stop("torch: nuvie did not light a torch"); return; }
        if(torch_made >= 0)
        {
            if(lit_obj == torch_src || obj_record(lit_obj) >= 0)
                { stop("torch: nuvie's lit torch is not a new object"); return; }
            bind(torch_made, lit_obj);
        }
        else if(lit_obj != torch_src)
            { stop("torch: nuvie lit another object than the used one"); return; }
        int n = torch_lit;
        int st = m->flags[n] & 0x18;
        bool where = st == 0 ? lit_obj->is_on_map() && lit_obj->x == m->X(n) && lit_obj->y == m->Y(n) && lit_obj->z == m->Z(n)
                   : st == 0x18 && m->parent(n) < 0x100 ? lit_obj->is_readied()
                                  && Game::get_game()->get_actor_manager()->get_actor_holding_obj(lit_obj)->get_actor_num() == m->parent(n)
                   // plan 109i-42 §198: 0x32661's single torch in a container keeps its parent (nuvie: still contained)
                   : st == 0x18 ? lit_obj == torch_src && lit_obj->is_in_container() && lit_obj->get_container_obj()
                                  && obj_record(lit_obj->get_container_obj()) == m->parent(n)
                   : false;
        if(!where || lit_obj->frame_n != 1 || (m->objw[n] >> 10) != 1 || lit_obj->qty != 0xC8 || (m->qty[n] & 0xFF) != 0xC8
           || lit_obj->quality != (m->qty[n] >> 8) || (lit_obj->status & 0xE6) != (m->flags[n] & 0xE6))   // see U6_STATUS_CMP
            { snprintf(b, sizeof(b), "torch: the lit torch differs (model record %d flags %x parent %d qty %x; nuvie status %x frame %d qty %d quality %d)", n, m->flags[n], m->parent(n), m->qty[n], lit_obj->status, lit_obj->frame_n, lit_obj->qty, lit_obj->quality); stop(b); return; }
        if(torch_made >= 0)
        {
            int r = obj_record(torch_src);
            if(r < 0 || (m->qty[r] & 0xFF) != (torch_src->qty & 0xFF))
                { stop("torch: the stack's count differs after the split"); return; }
        }
    }
    else if(!destroyed_bound.empty())
        { stop("torch: nuvie destroyed a bound object"); return; }
    verify();
}

// ---- plan 110d-1: the moonstone's two relocations (0x32AB5) -------------------------------------------------

bool U6ObjListBridge::moonstone_bury_begin(Obj *o, Actor *a)
{
    if(!shadow) return false;
    if(cmd_on || !txns.empty())
        { stop("moonstone: inside another operation"); return false; }
    int r = obj_record(o), A = a->get_actor_num();
    if(r < 0 || A == 0 || (m->flags[A] & 0x18) != 0 || Game::get_game()->get_party()->is_in_vehicle())
        { stop("moonstone: missing stone record / actor contained or aboard"); return false; }
    if(o->frame_n >= 8 || o->obj_n != 0x49)
        { stop("moonstone: frame outside the eight-position table"); return false; }
    sync_payload();
    verify();                                           // ownership / source square must match before any mutation
    if(!shadow) return false;
    if(m->qty[r] != u6_qword(o) || (m->flags[r] & 0xE6) != (o->status & 0xE6))
        { stop("moonstone: source quantity / quality / status differs"); return false; }
    if(m->X(A) != a->get_x() || m->Y(A) != a->get_y() || m->Z(A) != a->get_z() || m->level != a->get_z())
        { stop("moonstone: selected actor and current layer differ"); return false; }
    int type = m->objw[A] & 0x3FF;
    // [U6 orig] 0x1B26F dispatches body helpers even on a same-square move; these need a separate translation
    if(type == 0x165 || type == 0x177 || type == 0x176 || type == 0x19B || type == 0x19C || type == 0x19D || type > 0x1A9)
        { stop("moonstone: selected actor has a relocation body helper"); return false; }
    uint16_t spots[8][3] = {{0}};
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    bool ok = U6Moonstone::bury(*t, r, A, m->level, spots);
    // [U6 orig] 0x1B578 -> 0x12F9B also on this same square (06E6=1, the normal command path).
    // Test on the copy after both relocations; unsupported damage must stop before the live lists change.
    bool damage = ok && gather_damaging(*t, A);
    ok = ok && !damage && !t->pred_fail && !t->ub_events && !t->uninit && !t->hang;
    delete t;
    if(!ok)
        { stop(damage ? "moonstone: tile damage at the buried stone" : "moonstone: undefined relocation"); return false; }
    U6Moonstone::bury(*m, r, A, m->level, spots);
    bind_events();
    txn_begin(U6OL_COMMAND);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST moonstone: record %d actor %d at %d,%d,%d\n", r, A, m->X(A), m->Y(A), m->Z(A));
    return true;
}

void U6ObjListBridge::moonstone_bury_end(Obj *o, Actor *a)
{
    txn_end();
    if(!shadow) return;
    int r = obj_record(o);
    MapCoord p = Game::get_game()->get_weather()->get_moonstone(o->frame_n);
    if(r < 0 || o->get_engine_loc() != OBJ_LOC_MAP || (m->flags[r] & 0x18) != 0 || m->X(r) != o->x
       || m->Y(r) != o->y || m->Z(r) != o->z || m->objw[r] != u6_objw(o) || m->qty[r] != u6_qword(o)
       || (m->flags[r] & 0xE6) != (o->status & 0xE6) || p.x != o->x || p.y != o->y || p.z != o->z)
        { stop("moonstone: buried object / location table differs"); return; }
    if((a->get_movement_flags() & 8) != 0)
        { stop("moonstone: selected actor kept the movement flag bit 3"); return; }
    verify();
}

// ---- plan 110d-2: rune / shrine eggs (0x34228 / 0x3419B) --------------------------------------------------

int U6ObjListBridge::rune_use(Obj *o, int spoken)
{
    if(!shadow) return -1;
    int rune = o->obj_n - 0xF2;
    if(rune < 0 || rune >= 8 || spoken != rune) return U6Rune::WRONG;
    if(cmd_on || !txns.empty())
        { stop("rune: inside another operation"); return -1; }
    Actor *a = Game::get_game()->get_player()->get_actor();
    int r = obj_record(o), A = a->get_actor_num();
    if(r < 0 || A == 0 || (m->flags[A] & 0x18) || Game::get_game()->get_party()->is_in_vehicle())
        { stop("rune: missing rune record / selected actor contained or aboard"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if(m->X(A) != a->get_x() || m->Y(A) != a->get_y() || m->Z(A) != a->get_z() || m->level != a->get_z())
        { stop("rune: selected actor and current layer differ"); return -1; }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Rune::State ts; ts.m = t; ts.flags2 = &tf[0x800]; ts.basetile = &basetile[0];
    U6Rune::use(ts, rune, spoken, A, t->level);
    const char *why = NULL;
    if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "rune: undefined egg / list operation";
    else if(ts.complex) why = "rune: a deleted object spills children";
    std::vector<int> seen;
    for(size_t i = 0; i < ts.acts.size() && !why; ++i)
    {
        int d = ts.acts[i].r;
        if(d < 0x100 || d >= U6ObjList::N || !rec_obj[d] || std::find(seen.begin(), seen.end(), d) != seen.end())
            why = "rune: actor / duplicate / unbound deletion";
        else if((m->objw[d] & 0x3FF) == 0x177)
            why = "rune: deleting slime also changes actor frames";
        seen.push_back(d);
    }
    delete t;
    if(why) { stop(why); return -1; }
    U6Rune::State s; s.m = m; s.flags2 = &tf[0x800]; s.basetile = &basetile[0];
    int result = U6Rune::use(s, rune, spoken, A, m->level);
    attack_apply(s.acts, "rune");
    return result;
}

// ---- plan 110d-4: balloon plans ---------------------------------------------------------------------------
/* [U6 orig] 0x34053 / 0x34E19 object-mover 0x25D7F query: the fresh object may reuse the old folded balloon's record, so use model
 * words/positions for every object, including the mover. Actor state is sampled once for the command. */
bool U6ObjListBridge::object_can_move(U6ObjList::Mem &s, int a, int x, int y, int leader,
                                      const uint8 *status, const uint8 *mf, bool *fail)
{
    int z = s.level, mask = z == 0 ? 0x3FF : 0xFF;
    if(a < 0x100 || a >= U6ObjList::N || x < 0 || y < 0 || x >= mask || y >= mask || !square_loaded_in(s,x,y,z))
        { *fail = true; return false; }
    int terrain = terrain_tile(s, z, y, x);
    std::vector<U6CanMoveTo::Item> items;
    int guard = 0;
    for(int r = s.first_at(z,y,x,&tf[0x800],&basetile[0]); r >= 0; r = s.next_at())
    {
        if(r >= U6ObjList::N || ++guard > U6ObjList::N || (r >= 0x100 && r != a && !rec_obj[r]))
            { *fail = true; return false; }
        int dx = (s.X(r)-x)&mask, dy = (s.Y(r)-y)&mask;
        uint8 anchor = dx == 0 && dy == 0 ? 0 : dx == 1 && dy == 0 ? 1 : dx == 0 && dy == 1 ? 2 : 3;
        U6CanMoveTo::Item it = { r, (uint16)(s.objw[r]&0x3FF), (uint8)(s.objw[r]>>10), anchor,
                                (uint8)(r < 0x100 ? status[r] : 0), (uint8)(r < 0x100 ? mf[r] : 0),
                                (uint8)(s.qty[r]>>8) };
        items.push_back(it);
    }
    U6CanMoveTo::Mover mover = { a, (uint16)(s.objw[a]&0x3FF), (uint8)(s.objw[a]>>10),
                                (int16_t)s.X(a), (int16_t)s.Y(a), U6Balloon::mover_status(s,a), (uint8)(s.qty[a]>>8) };
    bool result = U6Actor::u6_can_move_items(mover,leader,x,y,z,items,false,false,NULL,terrain);
    if(getenv("U6_OBJLIST_TRACE"))
    {
        std::string its; char b[48];
        for(size_t i = 0; i < items.size(); ++i) { snprintf(b, sizeof(b), " %d:%x/%d", items[i].idx, items[i].obj_n, items[i].anchor); its += b; }
        fprintf(stderr, "U6OBJLIST object can_move %d (%x) to %d,%d,%d terrain %d items%s: %d %d %d %d\n", a, mover.obj_n, x, y, z, terrain, its.c_str(),
                (int)result, (int)U6Actor::u6_can_move_items(mover,leader,x,y,z,items,true,false,NULL,terrain),
                (int)U6Actor::u6_can_move_items(mover,leader,x,y,z,items,false,true,NULL,terrain),
                (int)U6Actor::u6_can_move_items(mover,leader,x,y,z,items,true,true,NULL,terrain));
    }
    // [U6 orig] ds:17B4 (avoid danger) is 0 here: only the walks 0x29046 / 0x291E0 set it and both clear it before they
    // return (plan 109i-42 §114-k). ds:17B2 (party swap) is left by the last mover (0x29317 / 0x2E0FE leave 1, 0x291E0
    // 0) and the live bridge does not keep it: refuse when it would change the answer (an object's status alias 0x80).
    if(U6Actor::u6_can_move_items(mover,leader,x,y,z,items,false,true,NULL,terrain) != result)
        { *fail = true; return false; }
    return result;
}

// [U6 orig] 0x3525F: the wrapper's three eggs each have one serpent embryo (at most nine body records).
// Smaller free lists include valid original failure paths, but are outside this engine connection's initial support.
bool U6ObjListBridge::horn_prepare(int cx, int cy, int z)
{
    if(!shadow) return false;
    if(cmd_on || !txns.empty()) { stop("horn: inside another operation"); return false; }
    sync_payload(); verify();
    if(!shadow) return false;
    if(m->obj_free_n < 34) { stop("horn: fewer than 34 free object records (unsupported)"); return false; }
    if(m->level < 0 || m->level > 5) { stop("horn: unsupported layer"); return false; }
    std::vector<bool> free_seen(U6ObjList::N,false);
    int free_record = m->obj_free;
    for(int i = 0; i < 34; ++i)
    {
        if(free_record < 0x100 || free_record >= U6ObjList::N || free_seen[free_record] || rec_obj[free_record])
            { stop("horn: invalid / bound object free prefix"); return false; }
        free_seen[free_record] = true; free_record = m->nxt[free_record];
    }
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    int leader = game->get_player()->get_actor()->get_actor_num();
    // The live bridge does not maintain Mem::ctr_x/y. Use the same explicit command centre as vortex/orb.
    if(m->level != z || (m->flags[leader]&0x18) || m->X(leader) != cx || m->Y(leader) != cy || m->Z(leader) != z)
        { stop("horn: selected actor / command centre differs"); return false; }
    std::vector<int> ids;
    const std::list<uint8> &free = am->u6_free_actor_ids();
    for(std::list<uint8>::const_iterator i = free.begin(); i != free.end() && ids.size() < 3; ++i)
        if(am->get_actor(*i)->get_obj_n() == 0 || arma_ghost(*i)) ids.push_back(*i);   // (plan 112e: 0x1AA00 reads no word)
    // (plan 109 §513 C2a-3b: after an E6E2 write the count is no chain length - the native list is compared with the chain;
    // the creations themselves follow the count, 0x1AA00's gate in find_free_temp_actor)
    int r = m->actor_free, n = std::min(3, m->e6e2_written ? m->actor_free_len() : m->actor_free_n);
    if((int)ids.size() != n) { stop("horn: free actor counts differ"); return false; }
    for(int i = 0; i < n; ++i)
    {
        if(r < 0xE0 || r >= 0x100 || ids[i] != r) { stop("horn: free actor order differs"); return false; }
        Actor *a = am->get_actor((uint8)r);
        U6LList *inv = a->get_inventory_list();
        std::list<Obj *> *body = a->get_surrounding_obj_list();
        if((inv && inv->start()) || (body && !body->empty()))
            { stop("horn: free actor retains inventory / body links"); return false; }
        r = m->nxt[r];
    }
    uint8 status[256], mf[256];
    for(int i = 0; i < 256; ++i) { status[i] = am->get_actor((uint8)i)->get_status_flags(); mf[i] = am->get_actor((uint8)i)->get_movement_flags(); }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    uint8 pos[3] = { 0,0,(uint8)(m->level<<4) };
    int probe = t->create_dispatch(1,0,0x19D,pos,0);
    bool fail = probe < 0;
    const char *stage = fail ? "probe allocation" : "candidate bounds";
    int alias = probe < 0 ? 0 : t->flags[probe-0x100];
    static const int dx[6] = { 0,-1,0,-1,1,0 }, dy[6] = { 0,0,1,1,0,-1 };
    for(int direction = 0; !fail && direction < 4; ++direction)
        for(int offset = 0; !fail && offset <= 10; ++offset)
        {
            int x,y; U6SilverHorn::candidate(cx,cy,direction,offset,x,y);
            int mask = m->level == 0 ? 0x3FF : 0xFF;
            for(int k = 0; !fail && k < 6; ++k)
                if(x+dx[k] < 0 || y+dy[k] < 0 || x+dx[k] >= mask || y+dy[k] >= mask) fail = true;
            // init_silver_serpent must not gather an old segment when the egg creates a new head.
            for(size_t i = 0; !fail && i < ids.size(); ++i)
                if(game->get_obj_manager()->get_obj_of_type_from_location(0x19D,1,ids[i],x,y+1,m->level)) { fail = true; stage = "old serpent segment"; }
            for(int k = 0; !fail && k < 6; ++k)
                for(int party_bit = 0; !fail && party_bit < 2; ++party_bit)
                {
                    t->flags[probe-0x100] = (alias&0x7F)|(party_bit ? 0x80 : 0);
                    object_can_move(*t,probe,U6SilverHorn::word(x+dx[k]),U6SilverHorn::word(y+dy[k]),leader,status,mf,&fail);
                    if(fail && getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr,"U6OBJLIST horn: preflight query %d,%d dir %d offset %d step %d alias %d\n",x+dx[k],y+dy[k],direction,offset,k,party_bit);
                    if(fail) stage = "candidate query";
                }
        }
    if(t->pred_fail || t->ub_events || t->uninit || t->hang)
    {
        if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST horn: preflight model pred %d ub %d uninit %d hang %d\n",t->pred_fail,t->ub_events,t->uninit,t->hang);
        fail = true; stage = "candidate model";
    }
    delete t;
    if(fail) { stop(std::string("horn: unsupported ")+stage); return false; }
    txn_begin(U6OL_HORN);
    return true;
}

bool U6ObjListBridge::horn_can_move(Obj *probe, int x, int y)
{
    if(!shadow) return false;
    Game *game = Game::get_game(); ActorManager *am = game->get_actor_manager();
    uint8 status[256], mf[256];
    for(int i = 0; i < 256; ++i) { status[i] = am->get_actor((uint8)i)->get_status_flags(); mf[i] = am->get_actor((uint8)i)->get_movement_flags(); }
    bool fail = false;
    bool result = object_can_move(*m,obj_record(probe),x,y,game->get_player()->get_actor()->get_actor_num(),status,mf,&fail);
    if(fail || model_broken()) { stop("horn: live probe query unsupported"); return false; }
    return result;
}

void U6ObjListBridge::mirror_create_in(Obj *o, Obj *parent, int q, int flags, int word)
{
    if(!shadow) return;
    int p = obj_record(parent);
    if(p < 0) { stop("contained creation: parent has no record"); return; }
    int r = m->create_1a968(p,q,flags,word);
    if(r < 0) { stop("contained creation: no free record"); return; }
    if(m->free_collide)
        { stop("model: a creation took a live record (the free chain runs through record 0 since the switch's free L: not translated)"); return; }
    bind(r,o);
}

void U6ObjListBridge::horn_end()
{
    txn_end();
    if(shadow) verify();
}

// [U6 orig] 0x339CD: first drawbridge of the crank's quality in the shared area iterator; q0 is a real match.
int U6ObjListBridge::crank_find(Obj *crank, Obj **bridge)
{
    *bridge = NULL;
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("crank: inside another operation"); return -1; }
    int r = obj_record(crank);
    if(r < 0x100) { stop("crank: missing source record"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if((m->objw[r]&0x3FF) != 0x120) { stop("crank: source type differs"); return -1; }
    U6Drawbridge::State s; s.m = m; s.flags2 = &tf[0x800]; s.basetile = &basetile[0];
    int b = U6Drawbridge::matching(s,r);
    if(s.undefined || m->hang || m->uninit) { stop("crank: undefined area search"); return -1; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST crank: record %d target %d quality %d\n",r,b,m->qty[r]>>8);
    if(b < 0) return 0;
    if(b < 0x100 || !rec_obj[b]) { stop("crank: bridge record has no object"); return -1; }
    *bridge = rec_obj[b];
    return 1;
}

int U6ObjListBridge::drawbridge_toggle(Obj *bridge)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("drawbridge: inside another operation"); return -1; }
    Game *game = Game::get_game();
    int r = obj_record(bridge);
    if(r < 0x100 || game->get_party()->is_in_vehicle()) { stop("drawbridge: missing target / aboard"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if((m->objw[r]&0x3FF) != 0x10D || m->level != game->get_player()->get_actor()->get_z())
        { stop("drawbridge: target / current layer differs after display"); return -1; }
    struct BridgeCB : U6Drawbridge::Callbacks
    {
        U6ObjListBridge *b; U6ObjList::Mem &mem; bool fail;
        BridgeCB(U6ObjListBridge *bridge, U6ObjList::Mem &s) : b(bridge), mem(s), fail(false) {}
        int terrain(int z, int y, int x)
        {
            int mask = z == 0 ? 0x3FF : 0xFF;
            if(z < 0 || z > 5 || x < 0 || y < 0 || x >= mask || y >= mask)
                { fail = true; return 0xD6; }
            return b->terrain_tile(mem,z,y,x);
        }
    };
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    BridgeCB cb(this,*t);
    U6Drawbridge::State ts; ts.m = t; ts.flags2 = &tf[0x800]; ts.basetile = &basetile[0];
    int result = U6Drawbridge::toggle(ts,r,m->level,cb);
    const char *why = NULL;
    if(cb.fail || ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang || ts.relocation_failed)
        why = "drawbridge: undefined geometry / allocation / relocation";
    else if(ts.complex) why = "drawbridge: deleted part spills children";
    for(size_t i = 0; !why && i < ts.queries.size(); ++i)
    {
        const U6Drawbridge::State::Query &q = ts.queries[i];
        int mask = q.z == 0 ? 0x3FF : 0xFF;
        if(q.x < 0 || q.y < 0 || q.x >= mask || q.y >= mask || !square_loaded(q.x,q.y,q.z))
            why = "drawbridge: boundary / unloaded query";
    }
    // Track generations, not just record numbers: a frame7 may reuse an old part, be deleted, then become frame8.
    std::vector<bool> old_alive(U6ObjList::N), new_alive(U6ObjList::N,false);
    std::vector<int> last_create(U6ObjList::N,-1);
    std::vector<U6Combat::Act> acts;
    for(int i = 0; i < U6ObjList::N; ++i) old_alive[i] = rec_obj[i] != NULL;
    for(size_t i = 0; !why && i < ts.changes.size(); ++i)
    {
        const U6Drawbridge::State::Change &c = ts.changes[i];
        if(c.r < 0 || c.r >= U6ObjList::N) { why = "drawbridge: bad changed record"; break; }
        if(c.kind == 'C')
        {
            if(c.r < 0x100 || old_alive[c.r] || new_alive[c.r]) { why = "drawbridge: allocator took a live record"; break; }
            new_alive[c.r] = true; last_create[c.r] = (int)i;
        }
        else if(c.kind == 'D')
        {
            if(c.r < 0x100) { why = "drawbridge: deleting an actor"; break; }
            if(!old_alive[c.r] && !new_alive[c.r]) { why = "drawbridge: deleting an unbound old record"; break; }
            if(old_alive[c.r])
            {
                Obj *o = rec_obj[c.r];
                if(o->container && o->container->start()) { why = "drawbridge: engine part holds children"; break; }
                U6Combat::Act a = { U6Combat::ACT_DEL,c.r,0,0,0,0 }; acts.push_back(a);
                old_alive[c.r] = false;
            }
            new_alive[c.r] = false;
        }
    }
    for(size_t i = 0; !why && i < ts.changes.size(); ++i)
    {
        const U6Drawbridge::State::Change &c = ts.changes[i];
        if(c.kind == 'C' && new_alive[c.r] && last_create[c.r] == (int)i)
        {
            if((t->objw[c.r]&0x3FF) != 0x10D) { why = "drawbridge: final generation is not a bridge"; break; }
            U6Combat::Act a = { U6Combat::ACT_CREATE,c.r,t->Z(c.r),t->Y(c.r),t->X(c.r),t->objw[c.r] };
            acts.push_back(a); // preserve the last generation's ORIGINAL creation order
        }
    }
    for(size_t i = 0; !why && i < ts.reinserted.size(); ++i)
    {
        int a = ts.reinserted[i], tp = m->objw[a]&0x3FF;
        int tile = basetile[tp]+(m->objw[a]>>10);
        if(tp == 0x165 || tp == 0x177 || tp == 0x176 || tp == 0x19B || tp == 0x19C || tp == 0x19D
           || (a < 0x100 && tp > 0x1A9) || tile >= 0x800 || (tf[0x800+tile]&0xC0)
           || (a >= 0x100 && (!rec_obj[a] || !old_alive[a])))
            why = "drawbridge: complex shore object / actor body";
        else if(a < 0x100 && gather_damaging(*t,a)) why = "drawbridge: shore actor tile damage";
        else
        {
            U6Combat::Act act = { U6Combat::ACT_RELOC,a,t->Z(a),t->Y(a),t->X(a),0 }; acts.push_back(act);
        }
    }
    delete t;
    if(why) { stop(why); return -1; }
    BridgeCB live_cb(this,*m);
    U6Drawbridge::State s; s.m = m; s.flags2 = &tf[0x800]; s.basetile = &basetile[0];
    result = U6Drawbridge::toggle(s,r,m->level,live_cb);
    attack_apply(acts,"drawbridge");
    if(!shadow) return -1;
    if(s.a0aa_clear)
    {
        // [U6 orig] plan 109i-40d2d: 0x335C9 flags[-1] &= 0xDF - actor 0xFF's status byte
        Actor *a255 = game->get_actor_manager()->get_actor(0xFF);
        a255->u6_set_status_byte(a255->u6_status_byte() & 0xDF);
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST drawbridge: the pool is empty - parts missing, actor 0xFF status %x, ds:4EE2 %x\n", a255->u6_status_byte(), m->qty_neg);
    }
    for(size_t i = 0; i < s.reinserted.size(); ++i)
        if(s.reinserted[i] < 0x100)
        {
            Actor *a = game->get_actor_manager()->get_actor((uint8)s.reinserted[i]);
            int before = a->get_movement_flags();
            a->set_movement_flags(before&0xF7);
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr,"U6OBJLIST drawbridge: shore actor %d flags %d -> %d\n",s.reinserted[i],before,(int)a->get_movement_flags());
        }
    verify();
    if(shadow && getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST drawbridge: result %d source %d created %d reinserted %d\n",result,r,(int)s.created.size(),(int)s.reinserted.size());
    return result;
}

// [U6 orig] 0x34E19's continuation after target input. Failure still creates then deletes a model record.
int U6ObjListBridge::orb_gate(Obj *orb, int x, int y)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("orb: inside another operation"); return -1; }
    Game *game = Game::get_game();
    Actor *actor = game->get_player()->get_actor();
    int A = actor->get_actor_num(), r = obj_record(orb);
    if(r < 0x100 || A == 0 || game->get_party()->is_in_vehicle() || (m->flags[A]&0x18))
        { stop("orb: missing source record / contained actor / aboard"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if((m->objw[r]&0x3FF) != 0x57 || !(m->flags[r]&0x18) || m->X(A) != actor->get_x() || m->Y(A) != actor->get_y()
       || m->Z(A) != actor->get_z() || m->level != actor->get_z())
        { stop("orb: source / selected actor / layer differs"); return -1; }
    struct OrbCB : U6Orb::Callbacks
    {
        U6ObjListBridge *b; U6ObjList::Mem *m; int leader;
        uint8 status[256], mf[256]; bool fail;
        bool can_move(int r, int x, int y) { return b->object_can_move(*m,r,x,y,leader,status,mf,&fail); }
    } cb;
    cb.b = this; cb.leader = A; cb.fail = false;
    for(int i = 0; i < 256; ++i)
    {
        Actor *a = game->get_actor_manager()->get_actor((uint8)i);
        cb.status[i] = a ? a->get_status_flags() : 0;
        cb.mf[i] = a ? a->get_movement_flags() : 0;
    }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m); cb.m = t;
    U6Orb::State ts; ts.m = t; ts.flags2 = &tf[0x800]; ts.basetile = &basetile[0];
    int result = U6Orb::place(ts,m->X(A),m->Y(A),m->level,x,y,cb);
    const char *why = NULL;
    if(cb.fail) why = "orb: unknown placement globals / boundary / unloaded square";
    else if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang || (result == U6Orb::MADE && !ts.relocated))
        why = "orb: undefined creation / relocation";
    else if(ts.made >= 0 && rec_obj[ts.made]) why = "orb: allocator record already bound";
    delete t;
    if(why) { stop(why); return -1; }
    cb.m = m; cb.fail = false;
    U6Orb::State s; s.m = m; s.flags2 = &tf[0x800]; s.basetile = &basetile[0];
    result = U6Orb::place(s,m->X(A),m->Y(A),m->level,x,y,cb);
    // Failed in-range creation has only an unbound D event; attack_apply's empty Act list consumes it safely.
    attack_apply(s.acts,"orb");
    return shadow ? result : -1;
}

/* [U6 orig] the field spells' 0x2386F (plan 109i-42 §174): 0x1A80C(1, 0, type) = create_on_map(z, y, x, 1, 0, type) (the
 * temporary bit 0x20 at 0x1A8BC, before the square's records), then 0x25D7F(y, x, the new record) with the selected
 * actor (0x25DD5) - the record itself is skipped (0x25F21) - true -> made (ds:2A48 = 1, the redraw, "Success" with no
 * sound), false -> 0x1AC65 deletes it ("Not possible"). A trial copy first, as orb_gate. */
int U6ObjListBridge::spell_field(int type, int x, int y, int z, Obj **made)
{
    return spell_place(type, false, x, y, z, made, "field");
}

/* [U6 orig] Reappear's 0x234B2 (plan 109i-42 §177): 0x1A80C(1, word >> 10, word & 0x3FF, flags 0) at the target, 0x2F82E
 * (the take bit) and 0x25D7F(y, x, it): true -> made, false -> 0x1AC65 deletes it (the caller keeps ds:2C6C) */
int U6ObjListBridge::spell_reappear(int word, int x, int y, int z, Obj **made)
{
    return spell_place(word & 0xFFFF, true, x, y, z, made, "reappear");
}

// 0x1A80C at (x, y, z) with the word, 0x2F82E when take, then 0x25D7F: 1 made, 0 refused (deleted), -1 inactive / stopped
int U6ObjListBridge::spell_place(int word, bool take, int x, int y, int z, Obj **made, const char *what)
{
    *made = NULL;
    char b[160];
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { snprintf(b, sizeof(b), "%s: inside another operation", what); stop(b); return -1; }
    Game *game = Game::get_game();
    Actor *actor = game->get_player()->get_actor();
    int A = actor->get_actor_num();
    if(A == 0 || (m->flags[A]&0x18))
        { snprintf(b, sizeof(b), "%s: contained selected actor", what); stop(b); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if(m->level != z || !square_loaded(x, y, z))
        { snprintf(b, sizeof(b), "%s: layer differs / the square is not loaded", what); stop(b); return -1; }
    struct FieldCB { U6ObjListBridge *b; int leader; uint8 status[256], mf[256]; bool fail; } cb;
    cb.b = this; cb.leader = A; cb.fail = false;
    for(int i = 0; i < 256; ++i)
    {
        Actor *a = game->get_actor_manager()->get_actor((uint8)i);
        cb.status[i] = a ? a->get_status_flags() : 0;
        cb.mf[i] = a ? a->get_movement_flags() : 0;
    }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    int tr = t->create_on_map(z, y, x, 1, 0, word);
    if(tr >= 0 && take) t->mark_ok(tr);
    bool tok = tr >= 0 && object_can_move(*t, tr, x, y, A, cb.status, cb.mf, &cb.fail);
    if(tr >= 0 && !tok && !cb.fail && !t->del(tr)) cb.fail = true;
    const char *why = NULL;
    if(tr < 0) why = "no free record (0x1A80C's negative record)";
    else if(cb.fail) why = "unknown placement globals / boundary / unloaded square";
    else if(t->pred_fail || t->ub_events || t->uninit || t->hang) why = "undefined creation / deletion";
    else if(tok && rec_obj[tr]) why = "allocator record already bound";
    delete t;
    if(why) { snprintf(b, sizeof(b), "%s: %s", what, why); stop(b); return -1; }
    int r = m->create_on_map(z, y, x, 1, 0, word);
    if(take) m->mark_ok(r);
    cb.fail = false;
    bool ok = object_can_move(*m, r, x, y, A, cb.status, cb.mf, &cb.fail);
    std::vector<U6Combat::Act> acts;
    if(ok)
    {
        U6Combat::Act a = { U6Combat::ACT_CREATE, r, m->Z(r), m->Y(r), m->X(r), m->objw[r] };
        acts.push_back(a);
    }
    else if(!m->del(r))
        { snprintf(b, sizeof(b), "%s: the original would hang deleting the new record", what); stop(b); return -1; }
    attack_apply(acts, what);               // the failed creation leaves only an unbound D event: an empty list consumes it
    if(!shadow) return -1;
    if(ok)
        *made = rec_obj[r];
    return ok ? 1 : 0;
}

/* [U6 orig] 0x1AC65(r) of a map object straight from a spell handler (Vanish's 0x225D6, plan 109i-42 §177; Animate's
 * 0x227EC, §183) - each direct child moved to the square in chain order, then the record freed - as the object damage
 * deletion (the same checks and act list, U6ObjectDamage::erase; no damage / trap path). 1 deleted, -1 inactive / stopped. */
int U6ObjListBridge::spell_map_delete(Obj *o, const char *what)
{
    char b[160];
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { snprintf(b, sizeof(b), "%s: inside another operation", what); stop(b); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    int r = obj_record(o);
    if(r < 0x100 || u6_objw(o) != m->objw[r] || (m->flags[r]&0x18) || !o->is_on_map())
        { snprintf(b, sizeof(b), "%s: the target is not a bound map object of the same word", what); stop(b); return -1; }
    bool deleted = false;
    if(!object_damage_delete(o, &deleted) || !shadow)
        return -1;
    object_damage_end();
    if(!shadow) return -1;
    if(!deleted) { snprintf(b, sizeof(b), "%s: 0x1AC65 kept the record", what); stop(b); return -1; }
    return 1;
}

/* [U6 orig] Vanish's 0x225D6 (plan 109i-42 §177), after the caller's flag test and ds:2C6C: 0x1AC65(r) */
int U6ObjListBridge::spell_vanish(Obj *o)
{
    return spell_map_delete(o, "vanish");
}

/* [U6 orig] Animate's 0x22780 (plan 109i-42 §183), after 0x1D766 found a slot and nuvie's Actor.new made the actor through
 * the constructor translation (construct_begin / construct_end = 0x363E9(ds:2C5A, y, x, type): the object's square, the
 * frame dropped, the generic stats, no equipment - list -1 is ds:0192's four empty lists): 0x227CE-0x227E4 write
 * status[r] = status[r] & 0x9F | status[ds:3533[ds:2C54]] & 0x60 (the controlled actor's alignment; nuvie's actor_init
 * took leader's) and worktype[r] = 8, then 0x227EC: 0x1AC65(the object), its children onto the square. The actor is
 * checked against that before any payload sync (sync_payload takes nuvie's words). 0x363E9's -1 (no free actor) is not
 * checked by the original: it writes status[-1] (ds:9FAA) and worktype[-1] - unsupported, stopped. 1 deleted, -1
 * inactive / stopped. */
int U6ObjListBridge::spell_animate(Obj *o, Actor *a, Actor *leader)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("animate: inside another operation"); return -1; }
    if(!a)
        { stop("animate: no new actor (0x363E9's -1 writes status[-1] / worktype[-1]: unsupported, or nuvie's pool differs)"); return -1; }
    int n = a->get_actor_num();
    if(!leader || !a->is_temp() || a->get_obj_n() != o->obj_n || a->get_frame_n() != 0 || !o->is_on_map()
       || a->get_x() != o->x || a->get_y() != o->y || a->get_z() != o->z || o->z != m->level
       || m->objw[n] != (o->obj_n & 0x3FF) || m->X(n) != o->x || m->Y(n) != o->y || m->Z(n) != o->z)
        { stop("animate: the new actor is not 0x363E9's at the object's square"); return -1; }
    if(a->get_worktype() != 8 || a->get_alignment() != leader->get_alignment() || (a->u6_status_byte() & 0x9F))
        { stop("animate: the new actor's status / worktype differ from 0x227CE-0x227E4"); return -1; }
    status_sync(a);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST animate: object record %d actor %d type %x status %x\n", obj_record(o), n, m->objw[n], m->astat[n]);
    return spell_map_delete(o, "animate");
}

/* [U6 orig] plan 109 §513 2b EBB2 E4b-2a: a spell's own 0x1AC65 of its object (Douse on a lit torch, 0x21F47) - as
 * spell_dispel_field's tail: the bound record of the same word, object_damage_delete (the model's 0x1AC65, nuvie's spill /
 * delete), object_damage_end. Not limited to the map (0x1AC65 is not); no 0x2C20F (Douse has no hit) */
int U6ObjListBridge::spell_delete_obj(Obj *o, const char *what)
{
    if(!shadow) return -1;
    std::string w = std::string(what) + ": ";
    if(cmd_on || !txns.empty()) { stop(w + "inside another operation"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    int r = o ? obj_record(o) : -1;
    if(r < 0x100 || r >= U6ObjList::N || rec_obj[r] != o || u6_objw(o) != m->objw[r])
        { stop(w + "the object has no bound record of the same word"); return -1; }
    bool deleted = false;
    if(!object_damage_delete(o, &deleted) || !shadow)
        return -1;
    object_damage_end();
    if(!shadow) return -1;
    if(!deleted) { stop(w + "0x1AC65 kept the record"); return -1; }
    return 1;
}

/* [U6 orig] Dispel Field's 0x229AD (plan 109i-42 §178): 0x19C1A(ds:2C5A, y, x) / 0x199FF over the records covering the
 * square (the right / below / diagonal neighbours' double tiles too) - on the live model, as the original's global
 * iterator - and the first of type 0x13D-0x140 goes to 0x1AC65 (as the object damage deletion), then 0x2C20F(it):
 * its status alias 9FAB[r] = flags[r - 0x100] bit 4 would write a far 8C30 word into the freed record (not supported,
 * stopped as object_damage_prepare). 1 deleted, 0 no field (EBB2 2), -1 inactive / stopped. */
int U6ObjListBridge::spell_dispel_field(int x, int y, int z)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("dispel field: inside another operation"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if(m->level != z || !square_loaded(x, y, z) || !m->tf2tab || !m->bttab)
        { stop("dispel field: layer differs / the square is not loaded"); return -1; }
    const int u0 = m->uninit, p0 = m->pred_fail, e0 = m->ub_events, h0 = m->hang;
    int r = -1;
    for(int c = m->first_at(z, y, x, m->tf2tab, m->bttab); c >= 0; c = m->next_at())
    {
        int t = m->objw[c] & 0x3FF;
        if(t >= 0x13D && t <= 0x140) { r = c; break; }
    }
    if(m->uninit != u0 || m->pred_fail != p0 || m->ub_events != e0 || m->hang != h0)
        { stop("dispel field: undefined behaviour in the square walk (0x199FF)"); return -1; }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST dispel field at %d,%d,%d: record %d\n", x, y, z, r);
    if(r < 0) return 0;
    Obj *o = r >= 0x100 ? rec_obj[r] : NULL;
    if(!o || obj_record(o) != r || u6_objw(o) != m->objw[r] || !o->is_on_map())
        { stop("dispel field: the field record has no bound map object of the same word"); return -1; }
    if(m->flags[r - 0x100] & 4)
        { stop("dispel field: 0x2C20F's status alias has bit4 (unsupported)"); return -1; }
    bool deleted = false;
    if(!object_damage_delete(o, &deleted) || !shadow)
        return -1;
    object_damage_end();
    if(!shadow) return -1;
    if(!deleted) { stop("dispel field: 0x1AC65 kept the record"); return -1; }
    return 1;
}

/* [U6 orig] one try of Replicate's 0x227F4 (plan 109i-42 §178): 0x1A80C(1, frame, type, the square, 0), 0x2F82E (take),
 * 0x25D7F(y, x, it) - true -> made, false -> 0x1AC65 deletes it (the caller tries again, at most 8 times) */
int U6ObjListBridge::spell_replicate(int word, int x, int y, int z, Obj **made)
{
    return spell_place(word & 0xFFFF, true, x, y, z, made, "replicate");
}

/* [U6 orig] Web's 0x246AC after the path 0x38BAE (plan 109i-42 §176): x = centre -1..+1 (outer), y = -1..+1 (inner):
 * 0x1A80C(1, 0, 0x35) with the position words 0 / z << 4 - a temporary web record at (0, 0, z) - then 0x25D7F(y, x, it)
 * with the selected actor: true -> 0x1B26F(z, y, x, it), false -> 0x1AC65 deletes it (the next square reuses the record).
 * A trial copy first, as spell_field; the webs that stay are made in nuvie at their final squares. */
int U6ObjListBridge::spell_web(int cx, int cy, int z, int *count)
{
    *count = 0;
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("web: inside another operation"); return -1; }
    Game *game = Game::get_game();
    Actor *actor = game->get_player()->get_actor();
    int A = actor->get_actor_num();
    if(A == 0 || (m->flags[A]&0x18))
        { stop("web: contained selected actor"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if(m->level != z)
        { stop("web: layer differs"); return -1; }
    uint8 status[256], mf[256];
    for(int i = 0; i < 256; ++i)
    {
        Actor *a = game->get_actor_manager()->get_actor((uint8)i);
        status[i] = a ? a->get_status_flags() : 0;
        mf[i] = a ? a->get_movement_flags() : 0;
    }
    std::vector<int> kept;
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    bool fail = false, neg = false;
    for(int x = cx - 1; x <= cx + 1 && !fail && !neg; ++x)
        for(int y = cy - 1; y <= cy + 1 && !fail && !neg; ++y)
        {
            int r = t->create_on_map(z, 0, 0, 1, 0, 0x35);
            if(r < 0) { neg = true; break; }
            if(object_can_move(*t, r, x, y, A, status, mf, &fail))
            {
                if(t->relocate(r, z, y, x) != r) fail = true;
                else kept.push_back(r);
            }
            else if(!fail && !t->del(r)) fail = true;
        }
    const char *why = NULL;
    if(neg) why = "web: no free record (0x1A80C's negative record)";
    else if(fail) why = "web: unknown placement globals / boundary / unloaded square";
    else if(t->pred_fail || t->ub_events || t->uninit || t->hang) why = "web: undefined creation / relocation / deletion";
    for(size_t i = 0; !why && i < kept.size(); ++i)
        if(rec_obj[kept[i]]) why = "web: allocator record already bound";
    delete t;
    if(why) { stop(why); return -1; }
    std::vector<U6Combat::Act> acts;
    for(int x = cx - 1; x <= cx + 1; ++x)
        for(int y = cy - 1; y <= cy + 1; ++y)
        {
            int r = m->create_on_map(z, 0, 0, 1, 0, 0x35);
            fail = false;
            if(object_can_move(*m, r, x, y, A, status, mf, &fail))
            {
                m->relocate(r, z, y, x);
                U6Combat::Act a = { U6Combat::ACT_CREATE, r, m->Z(r), m->Y(r), m->X(r), m->objw[r] };
                acts.push_back(a);
            }
            else if(!m->del(r))
                { stop("web: the original would hang deleting the web record"); return -1; }
        }
    attack_apply(acts, "web");              // the refused squares leave only unbound D events: the list consumes them
    if(!shadow) return -1;
    *count = (int)acts.size();
    return 1;
}

int U6ObjListBridge::balloon_inflate(Obj *folded)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("inflate: inside another operation"); return -1; }
    Game *game = Game::get_game();
    Actor *actor = game->get_player()->get_actor();
    int A = actor->get_actor_num(), r = obj_record(folded);
    if(r < 0x100 || A == 0 || game->get_party()->is_in_vehicle() || (m->flags[A]&0x18))
        { stop("inflate: missing folded record / contained actor / aboard"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if((m->objw[r]&0x3FF) != 0x1A4 || m->X(A) != actor->get_x() || m->Y(A) != actor->get_y()
       || m->Z(A) != actor->get_z() || m->level != actor->get_z())
        { stop("inflate: folded object / selected actor / layer differs"); return -1; }
    struct InflateCB : U6Balloon::InflateCallbacks
    {
        U6ObjListBridge *b; U6ObjList::Mem *m; int leader;
        uint8 status[256], mf[256]; bool fail;
        bool can_move(int r, int x, int y) { return b->object_can_move(*m,r,x,y,leader,status,mf,&fail); }
    } cb;
    cb.b = this; cb.leader = A; cb.fail = false;
    for(int i = 0; i < 256; ++i)
    {
        Actor *a = game->get_actor_manager()->get_actor((uint8)i);
        cb.status[i] = a ? a->get_status_flags() : 0;
        cb.mf[i] = a ? a->get_movement_flags() : 0;
    }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m); cb.m = t;
    U6Balloon::State ts; ts.m = t;
    bool placed = U6Balloon::inflate(ts,r,A,m->level,cb);
    const char *why = NULL;
    if(cb.fail) why = "inflate: unknown placement globals / boundary / unloaded square";
    else if(ts.made < 0 && ts.undefined)
        why = "inflate: no record for the balloon - 0x34128 -> 0x25D97 reads objw[-1] = ds:3546 (a far pointer; plan 109i-40d2d)";
    else if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang || (placed && !ts.relocated))
        why = "inflate: undefined creation / relocation";
    else if(ts.complex) why = "inflate: folded balloon spills contents";
    delete t;
    if(why) { stop(why); return -1; }
    cb.m = m; cb.fail = false;
    U6Balloon::State s; s.m = m;
    placed = U6Balloon::inflate(s,r,A,m->level,cb);
    attack_apply(s.acts,"inflate"); // DEL then final-position CREATE; never reuse a deleted Obj* for a RELOC
    return shadow ? (placed ? 1 : 0) : -1;
}

int U6ObjListBridge::balloon_plans()
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("balloon plans: inside another operation"); return -1; }
    Game *game = Game::get_game();
    Party *party = game->get_party();
    Actor *actor = game->get_player()->get_actor();
    int A = actor->get_actor_num(), n = party->get_party_size();
    if(n < 1 || n > 16 || A == 0 || party->is_in_vehicle() || (m->flags[A] & 0x18))
        { stop("balloon plans: invalid party / contained actor / aboard"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    if(m->X(A) != actor->get_x() || m->Y(A) != actor->get_y() || m->Z(A) != actor->get_z() || m->level != actor->get_z())
        { stop("balloon plans: selected actor / layer differs"); return -1; }
    int type = m->objw[A] & 0x3FF;
    if(type == 0x165 || type == 0x177 || type == 0x176 || type == 0x19B || type == 0x19C || type == 0x19D || type > 0x1A9)
        { stop("balloon plans: selected actor has a relocation body helper"); return -1; }
    struct PartsCallbacks : U6Balloon::Callbacks
    {
        uint8 present[256];
        PartsCallbacks() { memset(present, 0, sizeof(present)); }
        bool available(int a) { return present[a] != 0; }
    } cb;
    uint8 roster[16] = {0};
    for(int i = 0; i < n; ++i)
    {
        Actor *a = party->get_actor(i);
        roster[i] = a->get_actor_num();
        cb.present[roster[i]] = game->get_event()->u6_actor_available(a, "balloon") ? 1 : 0;
    }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Balloon::State ts; ts.m = t;
    U6Balloon::plans(ts, roster, n, A, m->level, cb);
    bool damage = !ts.missing && !ts.undefined && gather_damaging(*t, A);
    const char *why = NULL;
    if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang || (!ts.missing && !ts.relocated))
        why = "balloon plans: undefined creation / relocation";
    else if(ts.complex) why = "balloon plans: a material spills contents";
    else if(damage) why = "balloon plans: tile damage at the leader";
    for(size_t i = 0; i < ts.acts.size() && !why; ++i)
        if(ts.acts[i].kind != U6Combat::ACT_CREATE && (ts.acts[i].r < 0x100 || !rec_obj[ts.acts[i].r]))
            why = "balloon plans: actor / unbound material deletion";
    int missing = ts.missing;
    delete t;
    if(why) { stop(why); return -1; }
    if(missing) return missing;
    U6Balloon::State s; s.m = m;
    U6Balloon::plans(s, roster, n, A, m->level, cb);
    actor->set_movement_flags(actor->get_movement_flags() & 0xF7); // 0x1B578 on the same square
    attack_apply(s.acts, "balloon plans");
    return shadow ? 0 : -1;
}

// ---- plan 110d-3: vortex cube ------------------------------------------------------------------------------

int U6ObjListBridge::vortex_use(Obj *cube, Obj **codex, bool apply)
{
    if(!shadow) return -1;
    if(cmd_on || !txns.empty()) { stop("vortex: inside another operation"); return -1; }
    int r = obj_record(cube);
    if(r < 0) { stop("vortex: cube has no record"); return -1; }
    sync_payload(); verify();
    if(!shadow) return -1;
    Actor *a = Game::get_game()->get_player()->get_actor();
    int A = a->get_actor_num();
    // ds:2C56/58 is the current command/view centre (the player, as in the original shovel command).
    // Mem::ctr_x/y is not maintained by this live bridge: pass this engine centre explicitly.
    if((m->flags[A] & 0x18) || m->X(A) != a->get_x() || m->Y(A) != a->get_y() || m->Z(A) != a->get_z())
        { stop("vortex: selected actor position differs / is contained"); return -1; }
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Vortex::State ts; ts.m = t; ts.flags2 = &tf[0x800]; ts.basetile = &basetile[0];
    bool ready = U6Vortex::use(ts, r, a->get_x(), a->get_y());
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST vortex: %s cube %d first %d codex %d result %d centre %d,%d\n",
                apply ? "apply" : "prepare", r, m->first_child(r), ts.codex, (int)ready, a->get_x(), a->get_y());
    const char *why = NULL;
    if(ts.undefined || t->pred_fail || t->ub_events || t->uninit || t->hang)
        why = "vortex: undefined child frame / deletion";
    else if(ts.complex) why = "vortex: the book spills contents";
    for(size_t i = 0; i < ts.acts.size() && !why; ++i)
        if(ts.acts[i].r < 0x100 || !rec_obj[ts.acts[i].r]) why = "vortex: actor / unbound deletion";
    Obj *target = ready && ts.codex >= 0 ? rec_obj[ts.codex] : NULL;
    delete t;
    if(why) { stop(why); return -1; }
    if(!ready) return 0;
    if(apply && *codex != target) { stop("vortex: book changed after capture"); return -1; }
    *codex = target;
    if(apply)
    {
        U6Vortex::State s; s.m = m; s.flags2 = &tf[0x800]; s.basetile = &basetile[0];
        U6Vortex::use(s, r, a->get_x(), a->get_y());
        attack_apply(s.acts, "vortex");
        if(!shadow) return -1; // a failed engine application must not start the effect/ending
    }
    return 1;
}

// ---- plan 110c-1: well / cow / churn / beehive --------------------------------------------------------------
/* [U6 orig] plan 110c-1: 0x32CF1 / 0x32D77 / 0x32DFD / 0x32E63 (U6Make.h) on a copy, then on the live model. a: the actor
 * 0x2F698 gives, heavy: nuvie's weight test (strength * 20 < the integer load + 0x20). *found: nuvie's object for the
 * record 0x19FA2 found (NULL none). On "Done" a command transaction is open for nuvie's handling and make_use_end binds
 * the made records in creation order. Returns the U6Make result, or -1 (no shadow / stopped before any change).
 * [U6 orig] plan 109i10c: 0x1AC65 (call 0x32D50 / 0x32DD6 / 0x32E2E) first moves each direct record of the ingredient
 * to the actor with the ingredient's state (0x1B59D: flags (f & 0xE7) | state, grandchildren stay inside); on "Done"
 * those objects are already moved here, so nuvie's destroy_obj deletes an empty ingredient. */
int U6ObjListBridge::make_use(int kind, Actor *a, bool heavy, Obj **found)
{
    make_result = -1; make_kind = kind; make_n = 0;
    make_kids.clear();
    *found = NULL;
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("make: inside another operation"); return -1; }
    int A = a->get_actor_num();
    if(A == 0 || (m->flags[A] & 0x18) != 0)
        { stop("make: the actor's record is not on the map"); return -1; }
    sync_payload();
    // [U6 orig] 32D27..32D3F / 32DAD..32DC5 use word sums and signed CMP/JGE, with no quantity / high-load guard.
    // Actor::u6_inventory_load_int already supplies the original low-byte stack weights and word wrapping.
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    U6Make::Out to = U6Make::use(*t, kind, A, heavy);
    bool bad = to.result < 0 || t->pred_fail || t->ub_events || t->uninit || t->hang;
    const char *why = NULL;
    std::vector<int> kids;
    if(!bad && to.found >= 0)
    {
        *found = rec_obj[to.found];
        if(!*found)
            why = "make: the record 0x19FA2 found has no object";
        else if(to.result == U6Make::MAKE_DONE && kind != U6Make::MAKE_BEEHIVE)
        {
            // plan 109i10c: the ingredient is deleted - its direct records, read before the live run (bind_events
            // unbinds it and the made records may reuse its number), must be nuvie's whole container list
            int r = to.found, state = m->flags[r] & 0x18;
            for(int c = m->first_child(r); c >= 0; c = m->next_child(r, c))
                kids.push_back(c);
            size_t nuvie_n = 0;
            for(U6Link *l = (*found)->container ? (*found)->container->start() : NULL; l; l = l->next)
                nuvie_n++;
            if(nuvie_n != kids.size())
                why = "make: the ingredient's nuvie contents differ from its records";
            for(size_t i = 0; i < kids.size() && !why; i++)
            {
                Obj *o = rec_obj[kids[i]];
                if(!o || obj_record(o) != kids[i] || o->get_engine_loc() != OBJ_LOC_CONT || o->get_container_obj() != *found)
                    why = "make: a record inside the ingredient is not bound to an object inside it";
                else if(t->parent(kids[i]) != A || (t->flags[kids[i]] & 0x18) != state)
                    why = "make: a record inside the ingredient does not go to the actor";
            }
            // a readied ingredient's records become readied without a slot (0x18; 0x1DA30 weighs them as readied)
            if(!why && state == 0x18 && !kids.empty())
                why = "make: records inside a readied ingredient would become readied (not translated)";
        }
    }
    delete t;
    if(bad)
        { stop("make: undefined behaviour in the model (no free record / broken order)"); return -1; }
    if(why)
        { stop(why); return -1; }
    if(to.result != U6Make::MAKE_DONE)
        return to.result;
    std::vector<Obj *> kobj;
    for(size_t i = 0; i < kids.size(); i++)
        kobj.push_back(rec_obj[kids[i]]);
    U6Make::Out o = U6Make::use(*m, kind, A, heavy);
    bind_events();                                       // the deleted bucket's / milk's 'D'
    make_result = o.result; make_n = o.nmade;
    for(int i = 0; i < o.nmade; i++) make_made[i] = o.made[i];
    make_found = o.found;
    make_kids = kids;
    txn_begin(U6OL_COMMAND);
    for(size_t i = 0; i < kobj.size(); i++)              // in the model's order; each lands at the head of nuvie's list
    {                                                    // (list_add_obj pos 0), as 0x1B59D puts each right after the
                                                         // actor: both reversed (plan 109i-42 §151, measured equal)
        Obj *k = kobj[i];
        // [U6 orig] 0x1B59D keeps the flags outside the location bits: no stacking, take / temporary bits kept
        uint8 keep = k->status & (OBJ_STATUS_OK_TO_TAKE | OBJ_STATUS_TEMPORARY);
        a->inventory_add_object_nostack(k);
        k->status = (k->status & ~(OBJ_STATUS_OK_TO_TAKE | OBJ_STATUS_TEMPORARY)) | keep;
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST make %d: actor %d found %d made %d %d spilled %d\n", kind, A, o.found, o.nmade > 0 ? o.made[0] : -1, o.nmade > 1 ? o.made[1] : -1, (int)kids.size());
    return o.result;
}

/* [U6 orig] plan 110c-2: the fishing pole's catch 0x1A968(A, 1, 0x10, 0x109) (U6Make::fish) on a copy, then live; nuvie
 * adds its fish inside the transaction and make_use_end binds it. No free record: the original makes nothing (the
 * shadow stops before nuvie's fish). */
/* [U6 orig] plan 110c-3: the shovel / pickaxe 0x34656 after the direction (U6Make::dig) on a copy, then live, with the
 * random numbers nuvie drew; a map creation opens a command transaction and dig_end binds nuvie's object. */
int U6ObjListBridge::shovel_dig(int x, int y, int z, int tile, int r1, int r2)
{
    dig_made = -1; dig_res = -1;
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("shovel: inside another operation"); return -1; }
    if(z != m->level)
        { stop("shovel: the digger's level is not ds:2C5A"); return -1; }
    sync_payload();
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    int made;
    int res = U6Make::dig(*t, x, y, z, tile, &tf[0x800], &basetile[0], r1, r2, &made);
    bool bad = res < 0 || t->pred_fail || t->ub_events || t->uninit || t->hang
               || ((res == U6Make::DIG_FOUNTAIN || res == U6Make::DIG_NUGGET) && made < 0);
    delete t;
    if(bad)
        { stop("shovel: no free record / undefined behaviour in the model"); return -1; }
    res = U6Make::dig(*m, x, y, z, tile, &tf[0x800], &basetile[0], r1, r2, &made);
    dig_res = res; dig_made = made;
    if(made >= 0)
        txn_begin(U6OL_COMMAND);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST shovel: %d,%d,%d tile %x result %d record %d\n", x, y, z, tile, res, made);
    return res;
}

/* plan 109i-40d2d: the original's hole creation found the pool empty - no hole, the message as usual */
bool U6ObjListBridge::dig_no_record() const
{
    return shadow && dig_res == U6Make::DIG_HOLE && dig_made < 0;
}

void U6ObjListBridge::dig_end(Obj *o)
{
    if(dig_res < 0)
        return;
    int r = dig_made;
    dig_res = -1;
    if(r < 0)
    {
        if(o)
            stop("shovel: nuvie made an object the model did not");
        return;
    }
    if(!in_txn(U6OL_COMMAND))
        return;
    txn_end();
    if(!shadow)
        return;
    char b[240];
    if(!o || obj_record(o) >= 0)
        { stop("shovel: nuvie's object is missing or already bound"); return; }
    bind(r, o);
    if(!o->is_on_map() || o->x != m->X(r) || o->y != m->Y(r) || o->z != m->Z(r) || u6_objw(o) != m->objw[r]
       || (o->qty & 0xFF) != (m->qty[r] & 0xFF) || o->quality != (m->qty[r] >> 8) || (o->status & 0xE6) != (m->flags[r] & 0xE6))
        { snprintf(b, sizeof(b), "shovel: record %d (word %x qty %x flags %x at %d,%d,%d) differs from nuvie's object (word %x qty %d quality %d status %x at %d,%d,%d)", r, m->objw[r], m->qty[r], m->flags[r], m->X(r), m->Y(r), m->Z(r), u6_objw(o), o->qty, o->quality, o->status, o->x, o->y, o->z); stop(b); return; }
    verify();
}

/* [U6 orig] plan 110c-4: the fountain's food 0x1B701(1, 0x81, A) (model add_stack; 0x345E1, 109i-42 §175) on a copy, then live. *into: nuvie's
 * object of the record it merged into (NULL: a new record). meat_add_end compares the merged count or binds the new. */
int U6ObjListBridge::meat_add(Actor *a, Obj **into, int slot, bool shown, int count)
{
    meat_rec = -1; meat_new = false;
    *into = NULL;
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("meat: inside another operation"); return -1; }
    int A = a->get_actor_num();
    sync_payload();
    m->dat0656 = 1;
    int r0 = m->find_stack(0, 0x81, A);                 // the record 0x1B701's search finds (unreadied only)
    m->dat0656 = 0;
    if(count < 1 || count > 0x90)
        { stop("meat: unsupported count"); return -1; }
    // [U6 orig] 0x1B82B: a sum over 0x90 fills that stack and puts the rest in a new record - two records; only a full
    // stack (all of the count in the new one) is translated (plan 109i-42 §175)
    if(r0 >= 0 && (m->qty[r0] & 0xFF) < 0x90 && (m->qty[r0] & 0xFF) + count > 0x90)
        { stop("meat: a partly filled stack would spill (two records, not translated)"); return -1; }
    int b3, c0;
    view_state_begin(slot, shown, b3, c0);
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    int n = t->add_stack(count, 0x81, A);
    bool bad = n < 0 || t->pred_fail || t->ub_events || t->uninit || t->hang;
    bool empty = n < 0 && pool_empty_only(*t);
    delete t;
    if(empty)
    {
        // [U6 orig] plan 109i-40d2b: 0x345EA's 0x1B701 needs a new record and the pool is empty - no meat; the fountain
        // goes on (0x345EF ".\n")
        n = m->add_stack(count, 0x81, A);
        view_state_end(b3, c0);
        if(n >= 0 || !pool_empty_only(*m))
            { stop("meat: the live model differs from its copy (pool empty)"); return -1; }
        bind_events();
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST meat: actor %d - the pool is empty, no meat (033A %d)\n", A, m->dat033a);
        return -2;
    }
    if(bad)
        { view_state_end(b3, c0); stop("meat: no free record / undefined behaviour in the model"); return -1; }
    if(n == r0 && !rec_obj[r0])
        { view_state_end(b3, c0); stop("meat: the stack's record has no object"); return -1; }
    // [U6 orig] 0x1A970: the displayed parent's ds:033A is set during the live call too (plan 109i-42 §175)
    n = m->add_stack(count, 0x81, A);
    view_state_end(b3, c0);
    meat_rec = n; meat_new = n != r0;
    if(!meat_new)
        *into = rec_obj[n];
    txn_begin(U6OL_COMMAND);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST meat: actor %d record %d %s\n", A, n, meat_new ? "new" : "merged");
    return n;
}

void U6ObjListBridge::meat_add_end(Obj *into, Obj *made)
{
    if(meat_rec < 0 || !in_txn(U6OL_COMMAND))
        return;
    txn_end();
    int r = meat_rec;
    meat_rec = -1;
    if(!shadow)
        return;
    char b[200];
    if(meat_new)
    {
        if(!made || into || obj_record(made) >= 0)
            { stop("meat: nuvie did not make the new meat portion"); return; }
        bind(r, made);
    }
    else if(made || !into || into != rec_obj[r])
        { stop("meat: nuvie did not merge into the model's record"); return; }
    Obj *o = meat_new ? made : into;
    if(u6_objw(o) != m->objw[r] || (o->qty & 0xFF) != (m->qty[r] & 0xFF) || o->quality != (m->qty[r] >> 8)
       || (meat_new && (o->status & 0xE6) != (m->flags[r] & 0xE6)))
        { snprintf(b, sizeof(b), "meat: record %d (word %x qty %x flags %x) differs from nuvie's object (word %x qty %d status %x)", r, m->objw[r], m->qty[r], m->flags[r], u6_objw(o), o->qty, o->status); stop(b); return; }
    verify();
}

void U6ObjListBridge::view_state_begin(int slot, bool shown, int &b3, int &c0)
{
    Party *party = Game::get_game()->get_party();
    party->u6_raw_sync();
    for(int i = 0; i < 16; i++)
        m->roster[i] = party->u6_raw_roster()[i]; // plan 109 S15a: the raw bytes, the tail included
    b3 = m->dat04b3; c0 = m->dat04c0;
    m->dat04b3 = slot; m->dat04c0 = shown ? 0x92 : 0;
}

void U6ObjListBridge::view_state_sync(int slot, int c0)
{
    if(!shadow || !m)
        return;
    Party *party = Game::get_game()->get_party();
    for(int i = 0; i < 16; i++)
        m->roster[i] = party->u6_raw_roster()[i]; // the raw bytes (read only: u6_raw_sync rewrites them)
    if(slot < 0 || slot >= 16)
        { slot = 0; if(c0 == 0x92) c0 = 0; }     // U6ObjList.h's 033A tests count a slot >= 16 as uninitialised
    m->dat04b3 = slot; m->dat04c0 = c0;
}

int U6ObjListBridge::fish_catch(Actor *a, int slot, bool shown)
{
    make_result = -1; make_kind = 4; make_n = 0;
    make_kids.clear();
    if(!shadow)
        return -1;
    if(cmd_on || !txns.empty())
        { stop("fish: inside another operation"); return -1; }
    int A = a->get_actor_num();
    sync_payload();
    int b3, c0;
    view_state_begin(slot, shown, b3, c0);
    U6ObjList::Mem *t = new U6ObjList::Mem(*m);
    int n = U6Make::fish(*t, A);
    bool bad = n < 0 || t->pred_fail || t->ub_events || t->uninit || t->hang;
    bool empty = n < 0 && pool_empty_only(*t);
    delete t;
    if(empty)
    {
        // [U6 orig] plan 109i-40d2b: 0x344A0's 0x1A968 finds the pool empty (after its ds:033A test) - no fish; 0x344A5
        // still sets ds:2C6F (nuvie: u6_fished)
        n = U6Make::fish(*m, A);
        view_state_end(b3, c0);
        if(n >= 0 || !pool_empty_only(*m))
            { stop("fish: the live model differs from its copy (pool empty)"); return -1; }
        bind_events();
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST fish: actor %d - the pool is empty, no fish (033A %d)\n", A, m->dat033a);
        return -2;
    }
    view_state_end(b3, c0);
    if(bad)
        { stop("fish: no free record / undefined behaviour in the model (the original makes no fish)"); return -1; }
    n = U6Make::fish(*m, A);
    bind_events();
    make_result = U6Make::MAKE_DONE; make_n = 1; make_made[0] = n; make_found = -1;
    txn_begin(U6OL_COMMAND);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST fish: actor %d record %d\n", A, n);
    return n;
}

void U6ObjListBridge::make_use_end(Obj *const *made, int n)
{
    if(make_result < 0 || !in_txn(U6OL_COMMAND))
        return;
    txn_end();
    make_result = -1;
    if(!shadow)
        return;
    char b[240];
    if(make_kind == U6Make::MAKE_BEEHIVE)
    {
        Obj *j = rec_obj[make_found];
        if(!j || u6_objw(j) != m->objw[make_found])
            { stop("make: the honey jar's word differs from the model's"); return; }
    }
    if(n != make_n)
        { snprintf(b, sizeof(b), "make: nuvie made %d objects, the model %d", n, make_n); stop(b); return; }
    for(int i = 0; i < n; i++)
    {
        int r = make_made[i];
        Obj *o = made[i];
        if(!o || obj_record(o) >= 0)
            { stop("make: a made object is missing or already bound"); return; }
        bind(r, o);
        Actor *h = o->get_actor_holding_obj();
        if(u6_objw(o) != m->objw[r] || o->qty != (m->qty[r] & 0xFF) || o->quality != (m->qty[r] >> 8) || (m->flags[r] & 0x18) != 0x10
           || o->get_engine_loc() != OBJ_LOC_INV || !h || h->get_actor_num() != m->parent(r) || (o->status & 0xE6) != (m->flags[r] & 0xE6))
            { snprintf(b, sizeof(b), "make: made record %d (word %x qty %x flags %x parent %d) differs from nuvie's object (word %x qty %d quality %d status %x)", r, m->objw[r], m->qty[r], m->flags[r], m->parent(r), u6_objw(o), o->qty, o->quality, o->status); stop(b); return; }
    }
    if(!destroyed_bound.empty())
        { stop("make: nuvie destroyed a bound object the model kept"); return; }
    for(size_t i = 0; i < make_kids.size(); i++)     // plan 109i10c: the spilled records are in the actor's inventory
    {
        int r = make_kids[i];
        Obj *o = rec_obj[r];
        Actor *h = o ? o->get_actor_holding_obj() : NULL;
        if(!o || o->get_engine_loc() != OBJ_LOC_INV || !h || h->get_actor_num() != m->parent(r) || m->parent(r) >= 0x100)
            { snprintf(b, sizeof(b), "make: spilled record %d (parent %d flags %x) is not in its actor's inventory", r, m->parent(r), m->flags[r]); stop(b); return; }
    }
    make_kids.clear();
    verify();
}

// ---- plan 102a: the facing 0x263D4 ------------------------------------------------------------------------------


static bool u6ol_in_list(std::list<Obj *> *l, Obj *o)
{
    if(l)
        for(std::list<Obj *>::iterator it = l->begin(); it != l->end(); it++)
            if(*it == o)
                return true;
    return false;
}

/* [U6 orig] 0x263D4 (plan 102a): the model decides with nuvie's words (sync_payload: the actor, its body, the chair or
 * throne below it, the covered squares 0x26348 reads), nuvie's status bytes (ds:9FAB) and movement flags (ds:4D4C), and
 * ds:17A3 = stepped. Only changes to this actor's word and its own body objects are applied: the actor itself moved
 * (no other half: the original moves the head), another actor's record taken as a body part (0x19613 / 0x1A5B1 do not
 * skip actor records) or a record bound to another actor's body stop the shadow before anything is changed. */
bool U6ObjListBridge::selected_in_record0(Actor *a, int *x, int *y, int *z) const
{
    Game *game = Game::get_game();
    if(!shadow || !m || !a || a != game->get_player()->get_actor() || !game->get_player()->u6_aboard())
        return false;
    int n = a->get_actor_num();
    if(n <= 0 || n >= 0x100 || (m->flags[n] & 0x18) != 0x10 || m->parent(n) != 0)
        return false;
    if(x) *x = m->X(n);
    if(y) *y = m->Y(n);
    if(z) *z = m->Z(n);
    return true;
}

bool U6ObjListBridge::actor_on_map(Actor *a) const
{
    if(!a)
        return false;
    int n = a->get_actor_num();
    if(shadow && m && n >= 0 && n < 0x100)
        return (m->flags[n] & 0x18) == 0;
    // nuvie: boarding (0x2722E) and the alias load (0x14EAD) put the roster into record 0; actor 0 (the vehicle record,
    // also given the party bit by 0x2740D) stays on the map
    return !(Game::get_game()->get_party()->is_in_vehicle() && a->is_in_party() && n != 0);
}

bool U6ObjListBridge::record_free(int r) const
{
    if(!shadow || !m || r < 0x100 || r >= U6ObjList::N)
        return false;
    int n = 0;
    for(int a = m->obj_free; a >= 0x100 && a < U6ObjList::N && n < U6ObjList::N; a = m->nxt[a], n++)
        if(a == r)
            return m->alloc_kind(r, NULL) == 0;
    return false;
}

bool U6ObjListBridge::record_xy(int r, int &x, int &y) const
{
    x = y = 0;
    if(!shadow || !m || r < 0 || r >= U6ObjList::N)
        return false;
    x = m->X(r);
    y = m->Y(r);
    return true;
}

bool U6ObjListBridge::actor_record_xy(Actor *a, int &x, int &y) const
{
    x = a ? a->get_x() : 0;
    y = a ? a->get_y() : 0;
    if(!a || !shadow || !m)
        return false;
    int n = a->get_actor_num();
    if(n < 0 || n >= 0x100 || (m->flags[n] & 0x18) == 0)
        return false;
    x = m->X(n);
    y = m->Y(n);
    return true;
}

int U6ObjListBridge::actor_at_record(int x, int y) const
{
    if(shadow && m)
    {
        for(int i = 1; i < 0x100; i++)
            if(m->objw[i] != 0 && (m->astat[i] & 0x10) == 0 && m->X(i) == x && m->Y(i) == y && m->Z(i) == m->level)
                return i;
        return -1;
    }
    Game *game = Game::get_game();
    ActorManager *am = game->get_actor_manager();
    uint8 level = game->get_player()->get_actor()->get_z();
    for(int i = 1; i < 0x100; i++)
    {
        Actor *a = am->get_actor((uint8)i);
        if(a && (a->get_obj_n() != 0 || a->get_frame_n() != 0) && a->is_alive() && a->get_x() == x && a->get_y() == y && a->get_z() == level)
            return i;
    }
    return -1;
}

int U6ObjListBridge::actor_face(Actor *actor, int dir8, bool stepped, int *frame, int *move_flags, int *shake, bool player_commit)
{
    face_touched.clear();
    *shake = 0;
    if(!shadow)
        return 0;
    int a = actor->get_actor_num();
    if(f4c_slime.count(a))
        { stop("free L: a slime split off a contained member record turns (not translated)"); return 0; }
    if(a == 0 && ghost0)
        { stop("vehicle: record 0 left on the map as the vehicle the party left turns (plan 107d: not translated)"); return 0; }
    if(a == 0 && !vehicle_aboard_model() && !(player_commit && Game::get_game()->get_player()->get_actor() == actor && word0_aboard()))
        return 0;                                        // the vehicle actor when it carries no vehicle (plan 109 S4b(d): or any word aboard)
    char b[200];
    if(cmd_on)
        { stop("facing: inside a command"); return 0; }
    // [U6 orig] plan 109i-42 §217: Talk / Look / Use turn roster[2C54] - in the selector alias the selected member inside
    // record 0: 0x263D4 runs on its record as it is (25D7:056E tests its location bytes against the window; a human
    // turns by its word) - a command's turn of a human type with no body only
    const int ft = m->objw[a] & 0x3FF;                  // the human types of 0x263D4's first branch
    bool contained = !stepped && ((ft > 0x177 && ft < 0x184) || ft == 0x199 || ft == 0x19A) && !actor->get_surrounding_obj_list()
                     && selected_in_record0(actor);
    if(actor->get_obj_n() == 0 || m->objw[a] == 0 || (!contained && ((m->flags[a] & 0x18) != 0 || m->X(a) != actor->get_x()
       || m->Y(a) != actor->get_y() || m->Z(a) != actor->get_z())))
        { snprintf(b, sizeof(b), "facing: actor %d is not where the model has its record", a); stop(b); return 0; }
    sync_payload();
    if((m->objw[a] & 0x3FF) == 0x1AF)
    {
        int rear = rear_other_part(a);
        if(!player_commit || rear != a) rear_adopt(actor, rear); // a seam miss retains the existing owned rear
        if(!shadow)
            return 0;
    }
    std::list<Obj *> *l = actor->get_surrounding_obj_list();
    if(l)
        for(std::list<Obj *>::iterator it = l->begin(); it != l->end(); it++)
            if(obj_record(*it) < 0)
                { stop("facing: a body object has no record"); return 0; }
    ActorManager *am = Game::get_game()->get_actor_manager();
    uint8 status[0x100], mf[0x100], mf0[0x100];
    for(int i = 0; i < 0x100; i++)
    {
        Actor *o = am->get_actor((uint8)i);
        status[i] = o ? o->get_status_flags() : 0;
        mf[i] = o ? o->get_movement_flags() : 0;
    }
    memcpy(mf0, mf, sizeof(mf));
    std::vector<uint16> w0(m->objw, m->objw + U6ObjList::N);
    std::vector<uint8> p0(m->pos, m->pos + 3 * U6ObjList::N);
    uint16_t f17a3 = stepped ? 1 : 0;
    uint8_t f033c = 0;                                   // the cyclops' shake request for 0x12C6C (plan 102c: to the caller)
    FaceCallbacks cb(*m);
    U6Facing::State s;
    s.ol = m; s.tf1 = &tf[0]; s.tf2 = &tf[0x800]; s.base = &basetile[0]; s.move_flags = mf; s.status = status;
    s.f17a3 = &f17a3; s.f033c = &f033c; s.cz = m->level; s.cb = &cb; s.uninit = 0;
    size_t ev0 = m->events.size();
    if(player_commit && stepped && (m->objw[a] & 0x3FF) >= 0x1AA)
    {
        // 26848..26891 may pick the head even though a native rear still exists. The
        // relocation's damage belongs here, before set_frame(a, si), not after face.
        if(!txns.empty() || m->dat06e6 || m->move_flags || m->tile_damage || m->tile_damage_ctx
           || gd_fn || gd_pre || gd_ctx)
            { stop("Player facing: another operation owns relocation callbacks"); return 0; }
        const unsigned gen = model_generation;
        U6ObjList::Mem *const live = m;
        const unsigned long long life = actor_lifetimes[a];
        std::map<int, Obj *> own;
        if(l) for(std::list<Obj *>::iterator it = l->begin(); it != l->end(); ++it)
        {
            int r = obj_record(*it);
            if(r < 0x100 || r >= U6ObjList::N || own.count(r))
                { stop("Player facing: invalid or duplicate body binding"); return 0; }
            own[r] = *it;
        }
        auto owned = [&](int r) -> bool {
            std::map<int, Obj *>::const_iterator it = own.find(r);
            if(it == own.end() || !it->second || destroyed_bound.count(it->second)
               || rec_obj[r] != it->second || obj_record(it->second) != r) return false;
            Obj *o = it->second;
            if(!o->is_actor_obj() || !o->is_on_map() || !u6ol_in_list(actor->get_surrounding_obj_list(), o)) return false;
            for(int i = 0; i < 0x100; ++i)
            {
                Actor *other = am->get_actor((uint8)i);
                if(i != a && other && u6ol_in_list(other->get_surrounding_obj_list(), o)) return false;
            }
            return (m->flags[r] & 0x18) == 0 && (m->objw[r] & 0x3FF) == o->obj_n;
        };
        for(std::map<int, Obj *>::const_iterator it = own.begin(); it != own.end(); ++it)
            if(!owned(it->first)) { stop("Player facing: a body is not exclusively owned"); return 0; }
        std::unique_ptr<U6ObjList::Mem> base(new U6ObjList::Mem(*m));
        auto changes_ok = [&](const U6ObjList::Mem &now) -> bool {
            if(now.pred_fail || now.ub_events || now.uninit || now.hang || now.events.size() != base->events.size()) return false;
            for(int r = 0; r < U6ObjList::N; ++r)
            {
                if(now.qty[r] != base->qty[r] || now.flags[r] != base->flags[r]) return false;
                if(now.objw[r] == base->objw[r] && !memcmp(now.pos + 3*r, base->pos + 3*r, 3)) continue;
                if(r != a && !owned(r)) return false;
                if((now.objw[r] & 0x3FF) != (base->objw[r] & 0x3FF)) return false;
            }
            return true; // predecessor links may change when an owned record is removed/reinserted
        };
        auto abort = [&](const char *why) { stop(why); throw PlayerFaceAbort(); };
        // Preflight has its own Mem, MF and terrain host. No live RNG occurs for this
        // stepped >=1AA branch. Validate every direct target, including foreign no-ops.
        std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
        trial->dat06e6 = 0; trial->move_flags = NULL; trial->tile_damage = NULL; trial->tile_damage_ctx = NULL;
        uint8 tmf[0x100]; memcpy(tmf, mf, sizeof(tmf));
        uint16_t ts17 = f17a3; uint8_t ts33 = 0;
        PlayerFaceCallbacks tcb(*trial);
        tcb.move = [&](U6ObjList::Mem &mem, int r, int z, int y, int x) -> int {
            if(r != a && !owned(r)) abort("Player facing: the original picked a foreign body record");
            return mem.relocate(r, z, y, x);
        };
        U6Facing::State ts = s;
        ts.ol = trial.get(); ts.move_flags = tmf; ts.f17a3 = &ts17; ts.f033c = &ts33; ts.cb = &tcb;
        try { U6Facing::Facing(ts).face(dir8 & 0xFFFF, a); }
        catch(const PlayerFaceAbort &) { return 0; }
        if(ts.uninit || !changes_ok(*trial))
            { stop("Player facing: preflight changes records outside the actor and its bodies"); return 0; }
        PlayerFaceCallbacks pcb(*m);
        pcb.move = [&](U6ObjList::Mem &mem, int r, int z, int y, int x) -> int {
            if(r != a && !owned(r)) abort("Player facing: the original picked a foreign body record");
            int ret = mem.relocate(r, z, y, x);
            if(!changes_ok(mem)) abort("Player facing: invalid relocation prefix");
            if(r != a || ret < 0) return ret; // original face writes its final frame even after an ordinary refusal
            if(!step_damage_suppressed()) mf[a] &= 0xF7;
            // Apply the exact temporary word/position and all own body deltas first.
            // ObjManager::move only updates native lists; it must not replay Mem::relocate.
            txn_begin(U6OL_FACE, actor);
            bool placed = true;
            for(std::map<int, Obj *>::const_iterator it = own.begin(); it != own.end(); ++it)
            {
                int q = it->first; Obj *o = it->second;
                o->frame_n = m->objw[q] >> 10;
                if(o->x != m->X(q) || o->y != m->Y(q) || o->z != m->Z(q))
                    placed = Game::get_game()->get_obj_manager()->move(o, m->X(q), m->Y(q), m->Z(q)) && placed;
            }
            if(gen != model_generation) throw PlayerFaceAbort();
            txn_end();
            if(!shadow || !placed) abort("Player facing: could not place the relocation prefix");
            actor->u6_place(m->X(a), m->Y(a), m->Z(a));
            static_cast<U6Actor *>(actor)->u6_take_frame(m->objw[a] >> 10);
            actor->set_movement_flags(mf[a]);
            const int px = m->X(a), py = m->Y(a), pz = m->Z(a), type = m->objw[a] & 0x3FF;
            if(!step_damage_suppressed())
            {
                selftest_player_phase("facing-hazard-before");
                int rec, tile;
                int k = search_hazard(a, &rec, &tile); // current temporary word; no first-step or mounting gate
                bool ok = !k || hazard_apply(actor, k, rec, tile);
                selftest_player_phase("facing-hazard-after");
                // Throw only after Lua returned. Nothing may resume Facing with stale slot/stack hooks.
                if(gen != model_generation || m != live) throw PlayerFaceAbort(); // leave a new game's shadow alone
                if(!ok || !shadow) abort("Player facing: damage refused");
            }
            Actor *fresh = am->get_actor((uint8)a);
            if(fresh != actor || actor_lifetimes[a] != life || !fresh->is_alive()
               || Game::get_game()->get_player()->get_actor() != fresh || fresh->get_obj_n() != type
               || m->objw[a] == 0 || (m->objw[a] & 0x3FF) != type || (m->flags[a] & 0x18)
               || m->X(a) != px || m->Y(a) != py || m->Z(a) != pz
               || fresh->get_x() != px || fresh->get_y() != py || fresh->get_z() != pz)
                abort("Player facing: damage changed the selected actor's lifetime or placement (not translated)");
            std::list<Obj *> *parts = fresh->get_surrounding_obj_list();
            if((parts ? parts->size() : 0) != own.size()) abort("Player facing: damage changed body ownership");
            for(std::map<int, Obj *>::const_iterator it = own.begin(); it != own.end(); ++it)
            {
                int q = it->first;
                if(!owned(q) || u6_objw(it->second) != m->objw[q] || it->second->x != m->X(q)
                   || it->second->y != m->Y(q) || it->second->z != m->Z(q))
                    abort("Player facing: damage left a stale body binding");
            }
            if(model_broken() || m->dat06e6 || m->move_flags || m->tile_damage || m->tile_damage_ctx)
                abort("Player facing: damage left an invalid model or relocation hook");
            // Damage legitimately writes records and MF. The validated prefix was committed
            // before the hit; only now establish the baseline for face's remaining frame write.
            for(int i = 0; i < 0x100; ++i)
            {
                Actor *other = am->get_actor((uint8)i);
                status[i] = other ? other->get_status_flags() : 0;
                mf[i] = other ? other->get_movement_flags() : 0;
            }
            memcpy(mf0, mf, sizeof(mf));
            w0.assign(m->objw, m->objw + U6ObjList::N);
            p0.assign(m->pos, m->pos + 3 * U6ObjList::N);
            ev0 = m->events.size(); *base = *m;
            return ret;
        };
        s.cb = &pcb;
        try { U6Facing::Facing(s).face(dir8 & 0xFFFF, a); }
        catch(const PlayerFaceAbort &) { return 0; }
        s.cb = &cb;
    }
    else
    {
        // [U6 orig] plan 109 §489: a cut head without a list predecessor - the facing's self move (0x26848..0x26891) is a
        // relocation that fails before any write (0x1B38A-0x1B399), the original's stationary result (as §481)
        const bool cut_head = cut_no_pred(actor);
        m->reloc_cut_ok = cut_head; m->reloc_cut_miss.clear(); m->reloc_cut_only.clear();
        if(cut_head)
        {   // (codex: only the actor's own records - its head and its body records)
            m->reloc_cut_only.push_back(a);
            std::list<Obj *> *bl = actor->get_surrounding_obj_list();
            for(std::list<Obj *>::iterator it = bl ? bl->begin() : std::list<Obj *>::iterator(); bl && it != bl->end(); ++it)
                if(obj_record(*it) >= 0) m->reloc_cut_only.push_back(obj_record(*it));
        }
        U6Facing::Facing(s).face(dir8 & 0xFFFF, a);
        m->reloc_cut_ok = false; m->reloc_cut_only.clear();
        if(cut_head && !m->reloc_cut_miss.empty() && getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST face %d: the cut head's relocation found no predecessor - it stays\n", a);
        m->reloc_cut_miss.clear();
    }
    if(model_broken() || s.uninit)
        { stop("facing: undefined behaviour in the model"); return 0; }
    if(m->events.size() != ev0)
        { stop("facing: list events in the model"); return 0; }
    std::vector<int> touched;
    for(int r = 0; r < U6ObjList::N; r++)
        if(m->objw[r] != w0[r] || memcmp(&m->pos[3 * r], &p0[3 * r], 3) != 0)
            touched.push_back(r);
    bool self_moved = false;
    // [U6 orig] plan 109 S3f: 0x263D4:138-186 takes the first fore / aft hull on the ship's sides by type, frame and the
    // ds:17DE link bits - nobody's ownership is tested, so after section 223's chain a left-behind hull or another
    // ship's hull can turn with record 0; such a record is taken as the ship's for the move, then the body list is
    // 0x1A62D's pick at the new pose
    const bool ship_face = a == 0 && (m->objw[a] & 0x3FF) == 0x19C;
    std::vector<Obj *> foreign;
    ActorManager *fam = Game::get_game()->get_actor_manager();
    for(size_t i = 0; i < touched.size(); i++)
    {
        int r = touched[i];
        if(r == a)
        {
            if(memcmp(&m->pos[3 * a], &p0[3 * a], 3) != 0)
            {
                // [U6 orig] plan 109i-40e-2b: a two-tile creature (>= 0x1AA) whose rear was never made (an empty pool at
                // 0x363E9): 0x19613 gives a itself and 0x26848..0x26891 moves it one square behind (0x1B26F) - the
                // original's head steps back; any other self-move is still refused
                // [U6 orig] plan 109 §488: or every body record cut out of the main list and unreachable (free L F4a) -
                // the same miss: the head steps back, the cut rear stays (its record and nuvie's object)
                bool cut_rear = l && !l->empty() && !m->dropped.empty();
                for(std::list<Obj *>::iterator it = l ? l->begin() : std::list<Obj *>::iterator(); cut_rear && it != l->end(); ++it)
                {
                    const int br = obj_record(*it);
                    cut_rear = br >= 0x100 && br < U6ObjList::N && m->dropped[br] && !m->reachable(br) && memcmp(&m->pos[3 * br], &p0[3 * br], 3) == 0;
                }
                if((l && !l->empty() && !cut_rear) || (m->objw[a] & 0x3FF) < 0x1AA)
                    { stop("facing: the original moves the actor itself (no other half found)"); return 0; }
                self_moved = true;
            }
            continue;
        }
        if(r < 0x100)
            { snprintf(b, sizeof(b), "facing: actor %d's record changed (taken as a body part of actor %d)", r, a); stop(b); return 0; }
        if(!u6ol_in_list(l, rec_obj[r]))
        {
            Obj *o = rec_obj[r];
            bool ok = ship_face && o && !destroyed_bound.count(o) && o->is_on_map() && o->obj_n == OBJ_U6_SHIP
                      && (m->objw[r] & 0x3FF) == 0x19C && (m->flags[r] & 0x18) == 0;
            for(int k = 1; ok && k < 0x100; k++)
            {
                std::list<Obj *> *pl = fam->get_actor((uint8)k)->get_surrounding_obj_list();
                if(pl && std::find(pl->begin(), pl->end(), o) != pl->end()) ok = false;
            }
            if(!ok)
                { snprintf(b, sizeof(b), "facing: record %d (type %x) changed but is not a body object of actor %d", r, m->objw[r] & 0x3FF, a); stop(b); return 0; }
            foreign.push_back(o);
        }
    }
    for(size_t i = 0; i < foreign.size(); i++)
        actor->add_surrounding_obj(foreign[i]);          // allowed(): the move below may lift it
    for(int i = 0; i < 0x100; i++)
        if(i != a && mf[i] != mf0[i])
            { stop("facing: another actor's movement flags changed"); return 0; }
    ObjManager *om = Game::get_game()->get_obj_manager();
    txn_begin(U6OL_FACE, actor);
    for(size_t i = 0; i < touched.size(); i++)
    {
        int r = touched[i];
        if(r < 0x100)
            continue;
        Obj *o = rec_obj[r];
        o->frame_n = m->objw[r] >> 10;
        if(memcmp(&m->pos[3 * r], &p0[3 * r], 3) != 0)
        {
            if(!om->remove_obj_from_map(o))
                { stop("facing: a body object to move is not on the map"); continue; }
            o->x = m->X(r); o->y = m->Y(r); o->z = m->Z(r);
            om->add_obj(o, OBJ_ADD_TOP);
        }
    }
    txn_end();
    if(!foreign.empty())
    {
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST ship facing: %d hull record(s) not the ship's turned with record 0\n", (int)foreign.size());
        if(!ship_adopt(actor, ship_picks_here(), false, "ship facing") || !shadow)
            return 0;
    }
    if(self_moved)
    {
        actor->u6_place(m->X(a), m->Y(a), m->Z(a));
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST face %d: no rear - the head moved to %d,%d,%d\n", a, m->X(a), m->Y(a), m->Z(a));
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST face %d dir %d stepped %d: frame %d -> %d, %d records changed\n", a, dir8, stepped ? 1 : 0,
                w0[a] >> 10, m->objw[a] >> 10, (int)touched.size());
    *frame = m->objw[a] >> 10;
    *move_flags = mf[a];
    *shake = f033c;
    face_touched = touched;
    face_mf = mf[a];
    if(door_pending == a)
        door_flush();                                    // [U6 orig] plan 109b: 0x27D71(a, 0) after 0x263D4
    return 1;
}

/* after the caller set the actor's frame and movement flags: every changed record must be nuvie's now */
void U6ObjListBridge::actor_face_check(Actor *actor)
{
    std::vector<int> t;
    t.swap(face_touched);
    if(!shadow)
        return;
    int a = actor->get_actor_num();
    char b[200];
    if((m->objw[a] >> 10) != (actor->get_frame_n() & 0x3F) || actor->get_movement_flags() != face_mf)
        { snprintf(b, sizeof(b), "facing: actor %d frame %d / flags %x in nuvie, %d / %x in the model", a, actor->get_frame_n(), actor->get_movement_flags(), m->objw[a] >> 10, face_mf); stop(b); return; }
    for(size_t i = 0; i < t.size(); i++)
    {
        int r = t[i];
        if(r < 0x100)
            continue;
        Obj *o = rec_obj[r];
        if(!o || o->frame_n != (m->objw[r] >> 10) || o->x != m->X(r) || o->y != m->Y(r) || o->z != m->Z(r))
            { snprintf(b, sizeof(b), "facing: body record %d of actor %d differs from nuvie's object after the facing", r, a); stop(b); return; }
    }
    verify();
}

// ---- plan 102c: the idle animation 0x12023 ------------------------------------------------------------------

namespace {
struct IdleCallbacks : public U6Idle::Callbacks
{
    FaceCallbacks fc;
    bool render_requested;
    explicit IdleCallbacks(U6ObjList::Mem &s) : fc(s), render_requested(false) {}
    int random(int a, int b)
    {
        if(getenv("U6_IDLE_RNG_TRACE"))
        {
            TileManager *tm=Game::get_game()->get_tile_manager();
            unsigned tile=tm->get_number_of_animations() ? tm->get_tile_index(tm->get_anim_tile(0)) : 0xFFFF;
            fprintf(stderr,"U6OBJLIST idle-rng counter=%u tile=%u high=%d low=%d\n",
                    (unsigned)U6ObjListBridge::get()->effect_idle_counter(),tile,a,b);
        }
        return fc.random(a,b);
    }
    void redraw() { render_requested=true; } // last action of 0x12023; applied after the idle prefix validates
};

struct RenderHost : public U6Render::Host
{
    NativeRandom fc;
    int random(uint16_t high, uint16_t low) { return fc.random(high,low); }
};

struct AmbientHost : public U6Ambient::Host
{
    NativeRandom fc;
    std::unique_ptr<U6AmbientPcm::Program> pcm;
    std::vector<uint16> &trace;
    uint32 &wait_mark;
    unsigned &samples;
    bool &complete;
    int failure;
    AmbientHost(std::vector<uint16> &t, uint32 &w, unsigned &s, bool &c, int f)
        : trace(t), wait_mark(w), samples(s), complete(c), failure(f)
    {
        trace.clear(); samples=0; complete=false;
        // Reserve before any gameplay RNG. Diagnostic allocation failure disables the trace only.
        if(getenv("U6_SELFTEST")) try { trace.reserve(8192); } catch(const std::bad_alloc &) {}
        SoundManager *sm=Game::get_game()->get_sound_manager();
        if(failure!=1) pcm.reset(new(std::nothrow) U6AmbientPcm::Program(sm->is_audio_enabled() && sm->is_sfx_enabled()));
    }
    int random(uint16 high, uint16 low)
    {
        int value=fc.random(high,low);
        event(U6Ambient::RANDOM,high,low,value);
        return value;
    }
    void event(U6Ambient::Event kind, uint16 a=0, uint16 b=0, uint16 c=0, uint16 d=0, uint16 e=0)
    {
        if(trace.capacity()>=trace.size()+6)
        { trace.push_back(kind); trace.push_back(a); trace.push_back(b); trace.push_back(c); trace.push_back(d); trace.push_back(e); }
        if(getenv("U6_AMBIENT_TRACE"))
            fprintf(stderr,"U6AMBIENT event %u %u %u %u %u %u\n",(unsigned)kind,a,b,c,d,e);
        if(kind==U6Ambient::TILE) Game::get_game()->get_tile_manager()->u6_set_anim_flag(a,b);
        else if(kind==U6Ambient::WAIT)
        {
            if(pcm) {
                samples=pcm->samples();
                if(failure!=2) complete=Game::get_game()->get_sound_manager()->playU6AmbientProgram(pcm.release());
                else pcm.reset();
            }
            // Native INT1C boundary, no Event/Game/GUI reentry. CPU/interrupt phase is an output policy.
            uint32 now=SDL_GetTicks(), elapsed=now-wait_mark;
            if(elapsed<55) SDL_Delay(55-elapsed);
            wait_mark=SDL_GetTicks();
        }
        else if(pcm) pcm->event(kind,a,b,c,d,e);
    }
};

struct EffectsHost : public U6Effects::Host
{
    U6ObjListBridge *b;
    unsigned gen;
    NativeRandom fc;
    bool snapshot_attempted;
    std::vector<unsigned char> pixels;
    SDL_Rect image_rect;
    bool checked_frame;
    explicit EffectsHost(U6ObjListBridge *bridge,bool checked=false) : b(bridge),gen(bridge->generation()),snapshot_attempted(false),checked_frame(checked) {}
    bool alive() const { return b->active() && b->generation()==gen && (!checked_frame || !b->effects_frame_refused()); }
    bool done(int phase, bool ok)
    {
        if(ok && alive()) b->selftest_effects_after(phase);
        return ok && alive();
    }
    void trace(const char *name)
    { if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS %s counter=%u pending=%u gate=%u quake=%u\n",name,b->effect_idle_counter(),b->effect_pending(),b->effect_enabled(),b->effect_quake()); }
    uint16 pending() { return b->effect_pending(); }
    void pending(uint16 n) { b->effect_pending(n); }
    uint16 enabled() { return b->effect_enabled(); }
    uint8 quake() { return b->effect_quake(); }
    void quake(uint8 n) { b->effect_quake(n); }
    bool redraw()
    {
        trace("redraw");
        Game::get_game()->get_map_window()->updateBlacking(); // native LOS/pixel backend; availability projection is a separate 109 gap
        return done(1,b->effect_render(true)); // [U6 orig] 0x12C74 / 0x12CBD -> 0x18F86 (plan 109i-29a)
    }
    bool idle()
    {
        trace("idle");
        uint16 x,y; Game::get_game()->get_map_window()->u6_effect_centre(x,y);
        b->idle_step(x,y);
        return done(2,true);
    }
    bool screen(uint16 n)
    {
        trace(n ? "screen1" : "screen0");
        return done(3,Game::get_game()->get_map_window()->u6_effect_screen(n));
    }
    bool sound() { trace("sound"); return done(4,b->effect_sound()); }
    bool shake(uint16 magnitude,uint16 count)
    {
        trace("quake");
        EffectsHost child(b,checked_frame);
        return U6Effects::shake(child,magnitude,count) && alive();
    }
    int random(uint16 high,uint16 low)
    {
        int n=fc.random(high,low);
        if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS random %u %u %u\n",high,low,n);
        return n;
    }
    bool pixel(uint16 a,uint16 c,uint16 d,uint16 e,uint16 y,uint16 x)
    {
        if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS pixel %u %u %u %u %u %u\n",a,c,d,e,y,x);
        MapWindow *map=Game::get_game()->get_map_window();
        if(!snapshot_attempted) { snapshot_attempted=true; map->u6_quake_snapshot(pixels,image_rect); }
        map->u6_quake_offset(pixels,image_rect,x,y);
        return alive();
    }
    /* [U6 orig] plan 109 §513 F1: 36E85(a, 5) (0x36EFD..0x36F57) - sound off (ds:2C72; nuvie: audio disabled): nothing;
     * else di = 0x7D0 - (a << 4) and 40 x { random(3, 0) == 0 ? { f = random(200, 0) + di - 100 (16-bit); signed f > 0x13
     * -> ON(f) } : OFF; DELAY(1, 8) }, then mode 0 (0x370A1) OFF. pcm: the flight's program (output only) */
    /* [U6 orig] plan 109 §513 F4: 36E85(a, 0x10) (0x36F5A..0x36FB6, the flags & 4 flights): sound off: nothing; else
     * di = 0x3E8 - (a << 3) and 40 x { R(1, 0) != 0 && (int16)di > 0x14 ? ON(R(R(di, 0x14), 0x13)) : OFF; DELAY(1, 8) },
     * then OFF (0x370A1). R = 0x3B8F9: inclusive, order-free. */
    bool flight_sound(uint16 a, U6AmbientPcm::Program *pcm, uint16 mode=5)
    {
        const bool audio=b->selftest_flight_audio>=0 ? b->selftest_flight_audio!=0 : Game::get_game()->get_sound_manager()->is_audio_enabled();
        if(mode==7) {
            // [U6 orig] plan 109 §513 F8a: 36E85(v, 7) (0x37016): v < 0 -> the noise 0x3BA34 (its own LFSR ds:3098, no R);
            // v >= 0 -> 40 x { v > 0x13: R(0, 7) == 0 ? ON R(0, 0x28) + v : OFF; DELAY(1, 8) }, then OFF (0x370A1)
            if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS hail7 %u\n",a);
            if(!audio) return alive();
            if((sint16)a<0) {
                if(Game::get_game()->get_sound_manager()->is_audio_enabled())
                    Game::get_game()->get_sound_manager()->playSfx(NUVIE_SFX_HAIL_HIT_ACTOR);   // output only
                return alive();
            }
            for(int i=0;i<40;++i) {
                if((sint16)a>0x13) {
                    if(b->hail_random(7,0)==0) {                  // NativeRandom's formula, traced (hailR)
                        const uint16 f=(uint16)(b->hail_random(0x28,0)+a);
                        if(pcm) pcm->event(U6Ambient::ON,f,0,0,0,0);
                    } else if(pcm) pcm->event(U6Ambient::OFF,0,0,0,0,0);
                }
                if(pcm && (sint16)a>0x13) pcm->event(U6Ambient::DELAY,1,8,0,0,0);
            }
            if(pcm) pcm->event(U6Ambient::OFF,0,0,0,0,0);
            return alive();
        }
        if(mode==0x10) {
            const uint16 di=(uint16)(0x3E8-(uint16)(a<<3));
            if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS flight16 %u %u 0\n",a,di);
            if(!audio) return alive();
            for(int i=0;i<40;++i) {
                if(random(1,0)!=0 && (sint16)di>0x14) {
                    const int r1=random(di,0x14);
                    const uint16 f=(uint16)random((uint16)r1,0x13);
                    if(pcm) pcm->event(U6Ambient::ON,f,0,0,0,0);
                } else if(pcm) pcm->event(U6Ambient::OFF,0,0,0,0,0);
                if(pcm) pcm->event(U6Ambient::DELAY,1,8,0,0,0);
            }
            if(pcm) pcm->event(U6Ambient::OFF,0,0,0,0,0);
            return alive();
        }
        const uint16 base=(uint16)(0x7D0-(uint16)(a<<4));
        if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS flight5 %u %u 0\n",a,base);
        if(!audio) return alive();
        const uint16 di=base;
        for(int i=0;i<40;++i) {
            if(random(3,0)==0) {
                const uint16 f=(uint16)(random(200,0)+di-100);
                if((sint16)f>0x13 && pcm) pcm->event(U6Ambient::ON,f,0,0,0,0);
            } else if(pcm) pcm->event(U6Ambient::OFF,0,0,0,0,0);
            if(pcm) pcm->event(U6Ambient::DELAY,1,8,0,0,0);
        }
        if(pcm) pcm->event(U6Ambient::OFF,0,0,0,0,0);
        return alive();
    }
    bool sound8()
    {
        trace("sound8");
        SoundManager *sm=Game::get_game()->get_sound_manager();
        // 36E85's original sound flag gates these gameplay draws. Native SFX volume/enable is output only.
        if(!sm->is_audio_enabled()) return alive();
        std::unique_ptr<U6AmbientPcm::Program> pcm(new(std::nothrow) U6AmbientPcm::Program(sm->is_sfx_enabled()));
        for(int i=0;i<40;++i) {
            uint16 freq=random(200,19);
            if(pcm) { pcm->event(U6Ambient::ON,freq,0,0,0,0); pcm->event(U6Ambient::DELAY,1,8,0,0,0); }
        }
        if(pcm) {
            pcm->event(U6Ambient::OFF,0,0,0,0,0);
            sm->playU6AmbientProgram(pcm.release());
        }
        return alive();
    }
};
}

void U6ObjListBridge::selftest_effects_callback(int phase, int action, uint16 pending, uint16 gate, uint8 quake)
{
    if(!getenv("U6_SELFTEST")) return;
    effects_test_phase=phase; effects_test_action=action;
    effects_test_pending=pending; effects_test_gate=gate; effects_test_quake=quake;
}

void U6ObjListBridge::selftest_effects_after(int phase)
{
    if(!getenv("U6_SELFTEST") || phase!=effects_test_phase) return;
    effects_test_phase=0;
    if(effects_test_action==1) {
        effect_pending(effects_test_pending); effect_enabled(effects_test_gate); effect_quake(effects_test_quake);
    }
    else if(effects_test_action==2) reset();
    else if(effects_test_action==3) hook_unsupported("109i-10 intentional phase refusal");
    else if(effects_test_action==4) effects_note_refused();
}

/* [U6 orig] 0x30031's 0x18F86 + 0x12C6C (plan 109i-11), as the explosion chain calls them, inside an effects phase */
bool U6ObjListBridge::search_effects()
{
    if(!shadow || cmd_on || !txns.empty())
        { hook_unsupported("search: explicit effects inside an open command/transaction"); effects_note_refused(); return false; }
    struct Phase {
        U6ObjListBridge *b; unsigned &depth;
        Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
        ~Phase() { --depth; b->effect_end(); }
    } phase(this,effects_phase_depth);
    EffectsHost host(this,true);
    if(!host.redraw() || !U6Effects::dispatch(host) || !host.alive())
        { effects_note_refused(); return false; }
    return true;
}

/* [U6 orig] plan 109 §513 F1: a drawn 37CBD flight's own effects (tile != 0, flags & 0xA == 0), after nuvie's path query
 * (the flight's pixels are nuvie's ProjectileAnim, output only): 0x37CD2 1297E(0) (screen 0, its rain RNG); per drawn step
 * u of ray 0 36E85(u, 5) (0x3833D) and, u % 4 == 0, 0x114D0 (0x3867B, the palette count); 0x38818 36E85(0, 0) (OFF); 0x3882F
 * 0x12C6C (effect_dispatch, its actor / level check). An undrawn (tile 0) los: 1297E(0) and the OFF only (no step draws; 0x3881D
 * skips 12C6C - F1b). Consumes U6DirtyRect::flight (none: true). No shadow: nothing. A refusal
 * is a named stop (the next frame would clear a mere frame refusal; the magic guard sees the stop after its resume). */
bool U6ObjListBridge::flight_effects(const char *what)
{
    U6DirtyRect::Flight &f=U6DirtyRect::flight();
    if(!f.on) return true;
    const std::vector<int32_t> steps=f.steps,sound=f.sound;
    const bool drawn=f.drawn,dispatch=f.dispatch;
    const uint16 mode=f.mode;
    const int32_t rev=f.rev;   // F11: flag 1 (the boomerang's return) - the sound value local_256 - u, the palette tick keeps u
    f.on=false; f.steps.clear(); f.sound.clear(); f.rev=0;
    if(!shadow) return true;
    if(cmd_on || !txns.empty())
        { hook_unsupported((std::string("flight effects (")+what+"): inside an open command/transaction").c_str()); effects_note_refused(); return false; }
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST flight effects %s steps %u drawn %d\n",what,(unsigned)steps.size(),drawn ? 1 : 0);
    bool ok;
    {
        struct Phase {
            U6ObjListBridge *b; unsigned &depth;
            Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
            ~Phase() { --depth; b->effect_end(); }
        } phase(this,effects_phase_depth);
        EffectsHost host(this,true);
        SoundManager *sm=Game::get_game()->get_sound_manager();
        std::unique_ptr<U6AmbientPcm::Program> pcm;
        if(sm->is_audio_enabled()) pcm.reset(new(std::nothrow) U6AmbientPcm::Program(sm->is_sfx_enabled()));
        ok=host.screen(0);
        for(size_t i=0,j=0;ok && i<steps.size();++i) {
            // F2b: 36E85(u, 5) only when ray 0 drew on u (0x38307), the palette tick when any ray did (0x3866B)
            if(j<sound.size() && sound[j]==steps[i]) { ++j; ok=host.flight_sound((uint16)(rev ? rev-steps[i] : steps[i]),pcm.get(),mode); }
            if(ok && (steps[i]&3)==0) { palette_tick(); if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS palette\n"); }
        }
        if(ok && pcm) { pcm->event(U6Ambient::OFF,0,0,0,0,0); sm->playU6AmbientProgram(pcm.release()); }
        ok=ok && host.alive();
    }
    if(!ok) { effects_note_refused(); if(shadow) stop(std::string("flight effects (")+what+"): refused"); return false; }
    if(!dispatch) return true;                                // 0x3881D / 0x38823 / 0x38829: tile 0, flags & 2 / 8 -> no 0x12C6C
    if(getenv("U6_EFFECTS_TRACE"))
        fprintf(stderr,"U6EFFECTS 12c6c counter=%u pending=%u gate=%u quake=%u\n",effect_idle_counter(),effect_pending(),effect_enabled(),effect_quake());
    if(effect_dispatch(false,true)!=EFFECTS_DONE)
        { if(shadow) stop(std::string("flight effects (")+what+"): 0x12C6C refused"); return false; }
    return true;
}

/* [U6 orig] plan 109 §513 F8a: Hail Storm 0x38C40's model calls (U6HailStorm::State is driven by HailstormAnim).
 * hail_random: 0x3B8F9. hail_first / hail_next: map_objects_first_at / next_at at the landing square on the current level
 * (the model's live iterator, kept across the hits as the original's); r < 0x100 has its binding checked (-2: a named
 * stop). hail_sound: 36E85(v, 7) inside an effects phase. hail_finish: the 0x12C6C after the loop. */
int U6ObjListBridge::hail_random(int a,int b)
{
    const int lo=a<b ? a : b,hi=a<b ? b : a;
    const int r=lo+NUVIE_RAND()%(hi-lo+1);
    if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS hailR %d %d %d\n",a,b,r);
    return r;
}
int U6ObjListBridge::hail_first(int tx,int ty)
{
    if(!shadow) return -2;
    if(cmd_on || !txns.empty()) { stop("hail storm: inside another operation");return -2; }
    sync_payload();
    if(!shadow) return -2;
    const int z=m->level,limit=z==0 ? 0x400 : 0x100;
    if(tx<0 || ty<0 || tx>=limit || ty>=limit || !square_loaded(tx,ty,z)) { stop("hail storm: a landing square outside the loaded map");return -2; }
    if(tf.size()<0x1000 || basetile.size()<0x400) { stop("hail storm: tileflag / basetile not loaded");return -2; }
    return hail_check(m->first_at(z,ty,tx,&tf[0x800],&basetile[0]));
}
int U6ObjListBridge::hail_next()
{
    if(!shadow) return -2;
    return hail_check(m->next_at());
}
int U6ObjListBridge::hail_check(int r)
{
    if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr,"U6EFFECTS hailobj %d\n",r);
    if(r<0 || r>=0x100) return r;
    Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)r);
    if(!a || u6_objw_actor(a)!=m->objw[r] || a->get_x()!=m->X(r) || a->get_y()!=m->Y(r) || a->get_z()!=m->Z(r))
        { stop("hail storm: the hit actor's binding differs");return -2; }
    return r;
}
/* [U6 orig] plan 112b: the summoning spells' 0x25D7F(y, x, mover) - Conjure / Summon 0x23D95, Insect Swarm 0x24613 (the new
 * creature moves), Clone 0x22939 (the target moves). ds:17B4 = 0; ds:17B2 = 1: only 0x29317 and 0x2E0FE clear it and both
 * set it again before they return (0x291E0 leaves 0, but only 0x29317 calls it). 1 / 0, -1 no shadow list / stopped. */
int U6ObjListBridge::spell_can_place(Actor *mover,int x,int y)
{
    if(!shadow || !mover) return -1;
    if(cmd_on || !txns.empty()) { stop("summoning spell: inside another operation");return -1; }
    sync_payload();
    if(!shadow) return -1;
    bool fail=false;
    const int ok=res_can_move(*m,mover->get_actor_num(),x,y,&fail,Game::get_game()->get_player()->u6_selected_num(),true);
    if(fail || model_broken()) { stop("summoning spell: a tried square holds a record without an object / model query");return -1; }
    return ok ? 1 : 0;
}

/* [U6 orig] plan 112b: 0x1AC65 of the new creature after eight blocked tries (0x23E4E, 0x24676): its things go to the front
 * of its square's list one by one, the record to the head of the free chain (EggManager's destroy in the hatch) */
bool U6ObjListBridge::spell_unmake(Actor *a)
{
    ActorManager *am=Game::get_game()->get_actor_manager();
    if(!shadow) { am->u6_delete_temp_actor(a);return false; }
    if(cmd_on || !txns.empty()) { stop("summoning spell: inside another operation");return false; }
    sync_payload();
    if(!shadow) return false;
    txn_begin(U6OL_COMMAND);
    mirror_delete(a->get_actor_num(),NULL);
    if(shadow)
    {
        U6LList *inv=a->get_inventory_list();
        while(inv && inv->start())
        {
            Obj *c=(Obj *)inv->start()->data;
            if(!a->inventory_remove_obj(c,false)) { stop("summoning spell: a creature's thing could not be taken out");break; }
            c->x=a->get_x();c->y=a->get_y();c->z=a->get_z();
            c->status&=OBJ_STATUS_MASK_SET;
            Game::get_game()->get_obj_manager()->add_obj(c,OBJ_ADD_TOP);
        }
        am->clear_actor(a);
    }
    txn_end();
    if(shadow) verify();
    return shadow;
}

/* [U6 orig] plan 112a: the area spells 0x23AD5 (Repel Undead, Reveal, Confuse, Fear) - map_objects_first_at (0x19C1A) at one
 * square of the current level: the record, -1 none, -2 a named stop (or no shadow list). */
int U6ObjListBridge::area_first(int x,int y)
{
    if(!shadow) return -2;
    if(cmd_on || !txns.empty()) { stop("area spell: inside another operation");return -2; }
    sync_payload();
    if(!shadow) return -2;
    const int z=m->level;
    if(z!=0) { x&=0xFF;y&=0xFF; }
    else if(x<0 || y<0 || x>=0x400 || y>=0x400) return -1;
    if(!square_loaded(x,y,z)) { stop("area spell: a square outside the loaded map");return -2; }
    if(tf.size()<0x1000 || basetile.size()<0x400) { stop("area spell: tileflag / basetile not loaded");return -2; }
    const int r=m->first_at(z,y,x,&tf[0x800],&basetile[0]);
    if(model_broken()) { stop("area spell: model query");return -2; }
    if(r<0) return -1;
    Actor *a=r<0x100 ? Game::get_game()->get_actor_manager()->get_actor((uint8)r) : NULL;
    if(r<0x100 ? (!a || u6_objw_actor(a)!=m->objw[r] || a->get_x()!=m->X(r) || a->get_y()!=m->Y(r) || a->get_z()!=m->Z(r)) : (!rec_obj[r] || obj_record(rec_obj[r])!=r))
        { stop("area spell: the square's record has no matching binding");return -2; }
    return r;
}

/* [U6 orig] 0x23B9B-0x23BD8 (Reveal) on the square's first record: flags & 0xFD (an object's too), then 0x19FA2(0, 0x102, r) -
 * its first direct quality-0 invisibility ring; a readied one becomes state 0x10 where it is (no 0x1E937 / 0x1E272).
 * -2: a named stop. */
int U6ObjListBridge::area_reveal(int r)
{
    if(!shadow || r<0) return -2;
    Actor *a=r<0x100 ? Game::get_game()->get_actor_manager()->get_actor((uint8)r) : NULL;
    if(m->flags[r]&2 || (a && a->is_invisible()) || (!a && rec_obj[r] && rec_obj[r]->is_invisible()))
    {
        if(a) a->set_invisible(false);
        else if(rec_obj[r]) rec_obj[r]->set_invisible(false);
        m->flags[r]&=0xFD;
    }
    const int q=m->find_stack(0,OBJ_U6_INVISIBILITY_RING,r);
    if(!a || q<0 || (m->flags[q]&0x18)!=0x18) return r;
    Obj *ring=rec_obj[q];
    if(!ring) { stop("reveal: the readied ring has no object");return -2; }
    if(!cmd_unready_check(ring,a)) return -2;
    a->remove_readied_object(ring,false);
    cmd_unready_end(ring);
    return shadow ? r : -2;
}

bool U6ObjListBridge::hail_sound(uint16 v)
{
    if(!shadow) return true;
    if(cmd_on || !txns.empty()) { stop("hail storm sound: inside another operation");effects_note_refused();return false; }
    bool ok;
    {
        struct Phase {
            U6ObjListBridge *b; unsigned &depth;
            Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
            ~Phase() { --depth; b->effect_end(); }
        } phase(this,effects_phase_depth);
        EffectsHost host(this,true);
        SoundManager *sm=Game::get_game()->get_sound_manager();
        std::unique_ptr<U6AmbientPcm::Program> pcm;
        if(sm->is_audio_enabled() && (sint16)v>0x13) pcm.reset(new(std::nothrow) U6AmbientPcm::Program(sm->is_sfx_enabled()));
        ok=host.flight_sound(v,pcm.get(),7);
        if(ok && pcm) sm->playU6AmbientProgram(pcm.release());
        ok=ok && host.alive();
    }
    if(!ok) { effects_note_refused();if(shadow) stop("hail storm sound: refused");return false; }
    return true;
}
bool U6ObjListBridge::hail_finish()
{
    if(!shadow) return true;
    if(getenv("U6_EFFECTS_TRACE"))
        fprintf(stderr,"U6EFFECTS 12c6c counter=%u pending=%u gate=%u quake=%u\n",effect_idle_counter(),effect_pending(),effect_enabled(),effect_quake());
    if(effect_dispatch(false,true)!=EFFECTS_DONE) { if(shadow) stop("hail storm: 0x12C6C refused");return false; }
    return true;
}

/* [U6 orig] plan 109i-42 §179: the spells' explicit view work - mode 0 a 0x18F86 (Dispel Field 0x229F0, Web 0x247C7,
 * Telekinesis 0x240DF), mode 1 0x18F86 + 0x12C6C (the spell routine 0x25495's common tail 0x259D6), mode 2 ds:2A48 = 1
 * first (the fields 0x23A09, Vanish 0x22623, Replicate 0x228C9, Reappear 0x235C7). As search_effects, inside an effects
 * phase; no shadow: nothing (nuvie draws by itself). */
bool U6ObjListBridge::spell_effects(int mode, const char *what)
{
    if(!shadow) return true;
    if(cmd_on || !txns.empty())
        { hook_unsupported((std::string("spell effects (")+what+"): inside an open command/transaction").c_str()); effects_note_refused(); return false; }
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST spell effects %s mode %d begin\n",what,mode);
    bool ok;
    {
        struct Phase {
            U6ObjListBridge *b; unsigned &depth;
            Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
            ~Phase() { --depth; b->effect_end(); }
        } phase(this,effects_phase_depth);
        if(mode == 2) effect_exchange(1);
        EffectsHost host(this,true);
        ok = host.redraw() && (mode == 0 || U6Effects::dispatch(host)) && host.alive();
    }
    if(!ok) effects_note_refused();
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST spell effects %s mode %d end %s\n",what,mode,ok ? "ok" : "refused");
    return ok;
}

/* [U6 orig] plan 109 §513 F-fade-a: the fade 0x37940(mode, rec) (capstone 0x37940-0x37A0C) - A0AB[rec] & 0x18 -> nothing;
 * col = (X - 2C56 + 5) & 0x3FF, row = (Y - 2C58 + 5) & 0x3FF, either >= 0xB -> nothing; else 0x1C93C(2, row, col,
 * basetile[objw & 0x3FF] + (objw >> 10) + (mode ? 0x1800 : 0x1000)), 2A48 = 1, 0x1297E(1), 0x1CB82, 2A48 = 1, 0x1297E(1).
 * No RNG of its own. The first screen shows the word as a one-square overlay (output only). -1: refused (stopped),
 * 0: no shadow model, 1: done. */
// the square's layer on the view image (trace): " cell W list A B .." (E567 head chain through E5E0, words D5DC)
std::string U6ObjListBridge::fade_square(uint16 row, uint16 col)
{
    const uint8 *v=&view_ds[0];
    char b[32]; std::string s;
    snprintf(b,sizeof b," cell %u list",U6Layer::rw(v,(uint16)(0xD7F5+row*0x16+col*2))); s+=b;
    uint16 n=v[(uint16)(0xE567+row*0xB+col)];
    for(int guard=0; n!=0 && guard<0x100; guard++)
        { snprintf(b,sizeof b," %u",U6Layer::rw(v,(uint16)(0xD5DC+(n<<1)))); s+=b; n=v[(uint16)(0xE5E0+n)]; }
    return s;
}

int U6ObjListBridge::fade(uint16 mode, int rec)
{
    if(!shadow) return 0;
    if(rec < 0 || rec >= U6ObjList::N) { stop("fade 0x37940: record out of range"); return -1; }
    if(cmd_on || !txns.empty())
        { hook_unsupported("fade 0x37940: inside an open command/transaction"); effects_note_refused(); return -1; }
    const unsigned gen=model_generation;
    sync_payload();
    if(!shadow || gen!=model_generation) return -1;
    const bool trace=getenv("U6_OBJLIST_TRACE")!=NULL;
    const uint8 flags=m->flags[rec];
    if(flags & 0x18)
        { if(trace) fprintf(stderr,"U6OBJLIST fade mode %u rec %d flags %u: held / contained\n",mode,rec,flags); return 1; }
    MapWindow *map=Game::get_game()->get_map_window();
    uint16 cx,cy; map->u6_effect_centre(cx,cy);
    const uint16 col=(uint16)((m->X(rec)-cx+5)&0x3FF),row=(uint16)((m->Y(rec)-cy+5)&0x3FF);
    if(col>=0xB || row>=0xB)
        { if(trace) fprintf(stderr,"U6OBJLIST fade mode %u rec %d flags %u col %u row %u: off view\n",mode,rec,flags,col,row); return 1; }
    const uint16 objw=(uint16)m->objw[rec];
    int word=-1;
    if(view_ds.size() >= 0x10000) {                    // the DS image (16-bit offsets, as full_redraw requires)
        U6Layer::Mem lm={&view_ds[0],view_seg,this};
        word=(uint16)(U6Layer::far_w(lm,0x6824,(uint16)((objw&0x3FF)<<1))+(objw>>10)+(mode ? 0x1800 : 0x1000));
        const unsigned free_head=view_ds[0xE5E0];
        std::string before=trace ? fade_square(row,col) : std::string();
        U6Layer::insert(lm,2,row,col,(uint16)word);     // row, col <= 10: no cache alias (U6View::may_alias)
        if(trace) fprintf(stderr,"U6OBJLIST fade layer free %u before%s after%s\n",free_head,before.c_str(),fade_square(row,col).c_str());
    }
    if(trace) fprintf(stderr,"U6OBJLIST fade mode %u rec %d flags %u col %u row %u objw %u word %d\n",mode,rec,flags,col,row,objw,word);
    struct Phase {
        U6ObjListBridge *b; unsigned &depth;
        Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
        ~Phase() { --depth; b->effect_end(); }
    } phase(this,effects_phase_depth);
    effect_exchange(1);
    Game *game=Game::get_game();
    const uint16 tile=(uint16)(game->get_obj_manager()->get_obj_tile_num(objw&0x3FF)+(objw>>10));
    map->u6_fade_overlay(true,(uint16)(cx-5+col),(uint16)(cy-5+row),tile,mode ? 0x09 : 0x0C);
    bool ok=map->u6_effect_screen(1);
    map->u6_fade_overlay(false,0,0,0,0);
    ok=ok && shadow && gen==model_generation && effect_render(false) && shadow && gen==model_generation;
    if(ok) { effect_exchange(1); ok=map->u6_effect_screen(1) && shadow && gen==model_generation; }
    if(!ok) { effects_note_refused(); if(trace) fprintf(stderr,"U6OBJLIST fade rec %d refused\n",rec); return -1; }
    return 1;
}

/* [U6 orig] plan 109i-43-1: the rest's 0x1CB82 then 0x12C6C (U6Effects::dispatch: pending redraw, idle, ambient sound) */
bool U6ObjListBridge::rest_frame()
{
    if(!shadow)
        return false;
    if(!effect_render(false) || !shadow)
        { if(shadow) stop("rest: 0x1CB82 refused"); return false; }
    struct Phase {
        U6ObjListBridge *b; unsigned &depth;
        Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
        ~Phase() { --depth; b->effect_end(); }
    } phase(this,effects_phase_depth);
    EffectsHost host(this,true);
    if(!U6Effects::dispatch(host) || !host.alive())
        { effects_note_refused(); if(shadow) stop("rest: 0x12C6C refused"); return false; }
    return shadow;
}

/* [U6 orig] plan 109i-43-2: a meal / rest step's 0x3A5E0 033E = 1 and 0x12C6C (0x114D0 and the cursor are screen only)
 * plan 109 S6-0: then 0x114D0 (0x3A5EB meal step, 0x3A71F rest step) - its ds:01D2 count; the rest's end (0x3A896)
 * has 0x12C6C without it (palette false) */
bool U6ObjListBridge::rest_tick(bool palette)
{
    if(!shadow)
        return false;
    if(palette) palette_tick();
    idle_enable = 1;
    struct Phase {
        U6ObjListBridge *b; unsigned &depth;
        Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
        ~Phase() { --depth; b->effect_end(); }
    } phase(this,effects_phase_depth);
    EffectsHost host(this,true);
    if(!U6Effects::dispatch(host) || !host.alive())
        { effects_note_refused(); if(shadow) stop("rest: 0x12C6C refused"); return false; }
    return shadow;
}

U6ObjListBridge::EffectsResult U6ObjListBridge::effect_dispatch(bool only_pending, bool explicit_call)
{
    if(only_pending && !effect_pending()) return EFFECTS_DONE; // 12CB6's complete no-op, including inside a transaction
    if(!effect_pending() && !effects_enabled && !effects_quake) return EFFECTS_DONE;
    if(!shadow || cmd_on || !txns.empty() || (effect_depth && !explicit_call)) return EFFECTS_NOT_READY;
    effects_frame_owned=true;
    Game *g=Game::get_game(); Actor *p=g->get_player()->get_actor();
    uint16 level=0; g->get_map_window()->get_word_level(&level);
    int a=p ? p->get_actor_num() : -1;
    bool word_avatar=p && a>=0 && a<0x100 && m->level==0xFFFF && p->get_z()==0xF
        && g->get_party()->get_actor(0)==p
        && g->get_actor_manager()->get_actor((uint8)a)==p && m->Z(a)==p->get_z()
        && m->X(a)==p->get_x() && m->Y(a)==p->get_y();
    if(!p || (p->get_z()!=m->level && !word_avatar && !(tele_parking && p->get_z()==0xF)) || level!=m->level)
        { stop("effects: no matching selected actor/map level before RNG"); effects_note_refused(); return EFFECTS_REFUSED; }
    struct Phase {
        U6ObjListBridge *b; unsigned &depth;
        Phase(U6ObjListBridge *bridge,unsigned &d) : b(bridge),depth(d) { b->effect_begin(); ++depth; }
        ~Phase() { --depth; b->effect_end(); }
    } phase(this,effects_phase_depth);
    EffectsHost host(this);
    bool done=U6Effects::dispatch(host,only_pending);
    if(done && host.alive()) return EFFECTS_DONE;
    effects_note_refused(); return EFFECTS_REFUSED;
}

bool U6ObjListBridge::volcano_turn(unsigned gen)
{
    if(effects_frame_refused() || !shadow || gen!=model_generation)
        { effects_note_refused(); return false; }
    if(cmd_on || !txns.empty())
        { stop("volcano turn: inside another operation"); effects_note_refused(); return false; }
    struct Host : U6Volcano::Host {
        NativeRandom fc;
        int random(uint16 high,uint16 low) override { return fc.random(high,low); }
        bool quake(uint16,uint16) override { return false; }
        bool erupt(uint16,uint16,uint16) override { return false; }
    } host;
    U6Volcano::turn(render_state.selection,host);
    return true; // this RNG host has no callbacks
}

bool U6ObjListBridge::volcano_update(unsigned gen)
{
    if(effects_frame_refused() || !shadow || gen!=model_generation)
        { effects_note_refused(); return false; }
    if(U6ObjList::Mem::s16(render_state.selection)<=1) return true;
    auto refuse=[&](const char *why)->bool { stop(why); effects_note_refused(); return false; };
    const unsigned r=render_state.selection;
    if(r>=U6ObjList::N || cmd_on || !txns.empty())
        return refuse("volcano: unsupported selected record / operation");
    sync_payload();
    const uint16 type=m->objw[r]&0x3FF;
    if(type==0x133 || type==0xAB)
    {
        bool valid=false;
        if(r<0x100) {
            Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)r);
            valid=a && u6_objw_actor(a)==m->objw[r] && a->get_x()==m->X(r)
                && a->get_y()==m->Y(r) && a->get_z()==m->Z(r);
        } else {
            Obj *o=record_obj(r);
            valid=o && obj_record(o)==(int)r && !destroyed_bound.count(o) && o->is_on_map()
                && u6_objw(o)==m->objw[r] && o->x==m->X(r) && o->y==m->Y(r) && o->z==m->Z(r);
        }
        uint16 view_z=0;Game::get_game()->get_map_window()->get_word_level(&view_z);
        if(!valid || m->Z(r)!=m->level || view_z!=m->level || !square_loaded(m->X(r),m->Y(r),m->Z(r)))
            return refuse("volcano: selected binding / position / level differs before RNG");
    }
    struct Phase {
        U6ObjListBridge *b;unsigned &depth;
        Phase(U6ObjListBridge *p,unsigned &d):b(p),depth(d) { b->effect_begin();++depth; }
        ~Phase() { --depth;b->effect_end(); }
    } phase(this,effects_phase_depth);
    struct Host : U6Volcano::Host {
        U6ObjListBridge *b;unsigned gen;NativeRandom fc;
        Host(U6ObjListBridge *p,unsigned g):b(p),gen(g) {}
        bool valid() const { return b->active() && b->generation()==gen && !b->effects_frame_refused(); }
        int random(uint16 high,uint16 low) override { return fc.random(high,low); }
        bool quake(uint16 magnitude,uint16 count) override {
            EffectsHost host(b,true);
            return U6Effects::shake(host,magnitude,count) && valid();
        }
        // [U6 orig] 0x1316F..0x131BC (plan 109i-42 §130): sub_1A867(z,y,x,0,0,0xAB) = Mem::create_on_map makes a
        // [U6 orig] temporary fumarole (flags 0x20) at the head of the selected record's square, then explode_obj(di)
        // [U6 orig] 0x333BB - the translated active Lua explode_obj (own XY, 1AC65 delete, 38962, chain, redraw)
        bool erupt(uint16 z,uint16 y,uint16 x) override {
            if(!valid()) return false;
            auto fail=[&](const char *why)->bool { b->stop(why);b->effects_note_refused();return false; };
            if(b->cmd_on || !b->txns.empty()) return fail("volcano eruption: inside another operation");
            b->sync_payload();
            // [U6 orig] no free record: sub_1A867 returns -1 and 0x333BB reads flags[-1] (undefined)
            if(b->m->obj_free_n<1) return fail("volcano eruption: no free record - 0x333BB would read record -1");
            const int r=b->m->create_on_map(z,y,x,0,0,0xAB);
            if(r<0x100) return fail("volcano eruption: creation differs");
            std::vector<U6Combat::Act> acts;
            U6Combat::Act a={ U6Combat::ACT_CREATE,r,b->m->Z(r),b->m->Y(r),b->m->X(r),b->m->objw[r] };
            acts.push_back(a);
            b->attack_apply(acts,"volcano eruption");
            if(!valid()) return false;
            Obj *source=b->record_obj(r);
            if(!source || b->obj_record(source)!=r || !source->is_on_map() || source->obj_n!=0xAB)
                return fail("volcano eruption: created fumarole binding differs");
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr,"U6OBJLIST volcano eruption: record %d at %d,%d,%d\n",r,(int)x,(int)y,(int)z);
            // source can be gone after the call; never read it again
            return Game::get_game()->get_script()->call_explode_obj(source) && valid();
        }
    } host(this,gen);
    if(!U6Volcano::consume(*m,render_state.selection,host)) { effects_note_refused();return false; }
    return true;
}

// [U6 orig] 37CBD's terrain / record queries on the shadow model (first_at / next_at), the bindings checked
bool U6ObjListBridge::ModelFootprintHost::terrain(int x,int y,uint8 &flags)
{
    if(!b->square_loaded_in(*m,x,y,z)) return false;
    flags=b->tf[0x800+b->terrain_tile(*m,z,y,x)];return true;
}
bool U6ObjListBridge::ModelFootprintHost::first(int x,int y,int &r)
{
    count=0;r=m->first_at(z,y,x,&b->tf[0x800],&b->basetile[0]);return true;
}
bool U6ObjListBridge::ModelFootprintHost::next(int &r) { r=m->next_at();return true; }
bool U6ObjListBridge::ModelFootprintHost::item(int r,uint16 &word,uint8 &movement,uint8 &flags)
{
    if(++count>U6ObjList::N || r<0 || r>=U6ObjList::N) return false;
    word=m->objw[r];movement=0;
    if(r<0x100) {
        Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)r);
        if(!a || u6_objw_actor(a)!=word || a->get_x()!=m->X(r) || a->get_y()!=m->Y(r) || a->get_z()!=m->Z(r)) return false;
        movement=a->get_movement_flags();
    } else {
        Obj *o=b->record_obj(r);
        if(!o || b->obj_record(o)!=r || b->destroyed_bound.count(o) || !o->is_on_map() || u6_objw(o)!=word
           || o->x!=m->X(r) || o->y!=m->Y(r) || o->z!=m->Z(r)) return false;
    }
    uint16 tile=(uint16)(b->basetile[word&0x3FF]+(word>>10)-m->dat0658);
    if(tile>=0x800) return false;
    flags=b->tf[0x800+tile];return true;
}

// [U6 orig] 38962/37CBD logical footprint. Visual preflight is read-only; commit repeats real queries after the wait.
bool U6ObjListBridge::explosion_footprint(unsigned gen,uint16 x,uint16 y,uint8 z,U6ExplosionFootprint::State &out,
                                        const U6ExplosionFootprint::State *expected,const char *flight,uint16 tile)
{
    U6DirtyRect::unknown();   // plan 109 §513 E2c-a: 38962's 16 rays (flags 6) draw into the dirty rect
    if(effects_frame_refused() || !shadow || gen!=model_generation) { effects_note_refused();return false; }
    auto fail=[&](const char *why)->bool { stop(why);effects_note_refused();return false; };
    uint16 level=0;Game::get_game()->get_map_window()->get_word_level(&level);
    int limit=z==0?0x400:0x100;
    if(cmd_on || !txns.empty() || level!=z || m->level!=z || tf.size()<0x1000 || basetile.size()<0x400
       || x<2 || y<2 || x+2>=limit || y+2>=limit || model_broken())
        return fail("explosion footprint: unsupported context / bounds / level");
    for(int a=-2;a<=2;++a) for(int b=-2;b<=2;++b)
        if(!square_loaded(x+a,y+b,z)) return fail("explosion footprint: rectangle outside loaded map");
    sync_payload();
    std::unique_ptr<U6ObjList::Mem> copy(expected?NULL:new U6ObjList::Mem(*m));
    U6ObjList::Mem *state=expected?m:copy.get();
    U6ObjListBridge::ModelFootprintHost host(this,state,z);
    U6ExplosionFootprint::State result=explosion_state;
    int32_t stops[16];
    if(!U6ExplosionFootprint::run(host,x,y,result,stops) || state->uninit || state->pred_fail || state->ub_events || state->hang)
        return fail("explosion footprint: query / binding / tile differs");
    if(expected && !result.same(*expected)) return fail("explosion footprint: world changed during visual wait");
    if(expected) explosion_state=result;
    out=result;
    if(!expected || !flight) return true;
    /* [U6 orig] plan 109 §513 F4: the commit's 37CBD(6, tile, 3, .., 16) effects - 1297E(0), 36E85(u, 0x10) on ray 0's draw
     * steps, the palette tick on u % 4 == 0 of any draw, OFF, no 0x12C6C (flags & 2). Its rect stays UNKNOWN: rays 3 / 5 / 7
     * / 14 are 16 pixels of L = 32, so from u = 16 they extend never-written slots (residue) on every pixel. The effects run
     * after the list here; the original's list (0x389BB..) has no RNG / effects. */
    if(tile==0) return fail("explosion footprint: an undrawn (tile 0) explosion");
    uint16 ccx=0,ccy=0;Game::get_game()->get_map_window()->u6_effect_centre(ccx,ccy);
    int tx[16],ty[16];
    for(int i=0;i<16;++i) { tx[i]=x+U6ExplosionFootprint::dx[i];ty[i]=y+U6ExplosionFootprint::dy[i]; }
    uint16 w4[4];
    U6DirtyRect::token().on=false;
    U6DirtyRect::Flight &f=U6DirtyRect::flight();f.begin(true,6);
    const int code=U6DirtyRect::drawn_rays(16,x,y,tx,ty,tile,ccx,ccy,stops,w4,&f.steps,&f.sound,true);
    U6DirtyRect::unknown();
    if(getenv("U6_OBJLIST_TRACE")) {
        fprintf(stderr,"U6OBJLIST explosion flight: at %u,%u,%u tile 0x%x centre %u,%u code %d state %u token %d stops",x,y,z,
                (unsigned)tile,ccx,ccy,code,(unsigned)U6DirtyRect::state(),U6DirtyRect::token().on ? 1 : 0);
        for(int i=0;i<16;++i) fprintf(stderr,"%s%d",i ? "," : " ",(int)stops[i]);
        fprintf(stderr,"\n");
    }
    if(code!=2) { f.on=false;return fail("explosion footprint: the trail rect is not residue (analysis says it always is)"); }
    return flight_effects(flight);
}

bool U6ObjListBridge::explosion_target(unsigned gen,int slot,int &actor,uint16 *word)
{
    actor=-1;
    if(!shadow || gen!=model_generation || effects_frame_refused() || slot<0 || slot>=64)
        { effects_note_refused();return false; }
    int r=explosion_state.hits[slot];if(r<0) return true;
    if(r>=0x100) { stop("explosion footprint: invalid shared actor slot");effects_note_refused();return false; }
    sync_payload();Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)r);
    // 1AFFA keeps the death word/old XY on level F; the engine retains the old appearance hidden at zero.
    // A freed numeric slot is likewise still a legitimate repeated EC1E value, not a filtered-out actor.
    bool corpse=a && r>0 && m->Z(r)==0xF && !a->is_alive();
    bool empty=a && m->objw[r]==0 && a->get_obj_n()==0 && !a->is_visible()
        && a->get_x()==0 && a->get_y()==0 && a->get_z()==0;
    if(!a || (!corpse && !empty && (u6_objw_actor(a)!=m->objw[r] || a->get_x()!=m->X(r)
                                  || a->get_y()!=m->Y(r) || a->get_z()!=m->Z(r))))
        { stop("explosion footprint: current shared actor binding differs");effects_note_refused();return false; }
    actor=r;if(word) *word=m->objw[r];
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr,"U6OBJLIST explosion target slot %d actor %d\n",slot,r);   // (§513 F12 order check)
    return true;
}

// [U6 orig] 13389/333BB consume the current numeric slot, even if save/window reload changed its type.
bool U6ObjListBridge::keg_object(unsigned gen,int r,Obj *&source)
{
    source=NULL;
    if(!shadow || gen!=model_generation || effects_frame_refused()) { effects_note_refused();return false; }
    auto fail=[&](const char *why)->bool { stop(why);effects_note_refused();return false; };
    if(cmd_on || !txns.empty() || r<0x100 || r>=U6ObjList::N || model_broken())
        return fail("keg reservation: unsupported context / numeric record");
    sync_payload();Obj *o=record_obj(r);
    if(!o || obj_record(o)!=r || destroyed_bound.count(o) || m->objw[r]==0 || u6_objw(o)!=m->objw[r])
        return fail("keg reservation: current source binding / type differs");
    source=o;return true;
}

bool U6ObjListBridge::keg_record(unsigned gen,Obj *obj,int &record,bool &held)
{
    record=-1;held=false;Obj *current=NULL;int r=obj_record(obj);
    if(!keg_object(gen,r,current)) return false;
    if(current!=obj) { stop("keg reservation: source identity differs");effects_note_refused();return false; }
    // [U6 orig] The Use/Ignite writer selects a DF; the later numeric consumer does not repeat this test.
    if((m->objw[r]&0x3FF)!=0xDF) { stop("keg reservation: ignition source is not a keg");effects_note_refused();return false; }
    record=r;held=(m->flags[r]&0x18)!=0;return true;
}

bool U6ObjListBridge::keg_redraw(unsigned gen)
{
    if(!shadow || gen!=model_generation || effects_frame_refused()) { effects_note_refused();return false; }
    struct Phase {
        U6ObjListBridge *b;unsigned &depth;
        Phase(U6ObjListBridge *p,unsigned &d):b(p),depth(d) { b->effect_begin();++depth; }
        ~Phase() { --depth;b->effect_end(); }
    } phase(this,effects_phase_depth);
    EffectsHost host(this,true);
    if(!host.redraw()) { effects_note_refused();return false; }
    return true;
}

// [U6 orig] 333BB retains top-owner XY, deletes the original source, then starts the footprint.
bool U6ObjListBridge::explosion_source(unsigned gen,Obj *source,uint16 &x,uint16 &y,uint8 &z)
{
    if(!shadow || gen!=model_generation || effects_frame_refused()) { effects_note_refused();return false; }
    auto fail=[&](const char *why)->bool { stop(why);effects_note_refused();return false; };
    if(!source || cmd_on || !txns.empty() || model_broken()) return fail("explosion source: unsupported context");
    sync_payload();int r=obj_record(source);
    if(r<0x100 || r>=U6ObjList::N || record_obj(r)!=source || destroyed_bound.count(source)
       || m->objw[r]==0) return fail("explosion source: unsupported source binding");
    int top=r;std::set<int> seen;
    for(;;) {
        if(top<0 || top>=U6ObjList::N || !seen.insert(top).second) return fail("explosion source: invalid owner chain");
        if(top<0x100) {
            Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)top);
            if(!a || u6_objw_actor(a)!=m->objw[top] || a->get_x()!=m->X(top)
               || a->get_y()!=m->Y(top) || a->get_z()!=m->Z(top) || (m->flags[top]&0x18))
                return fail("explosion source: actor owner differs");
            break;
        }
        Obj *o=record_obj(top);
        if(!o || obj_record(o)!=top || destroyed_bound.count(o) || u6_objw(o)!=m->objw[top])
            return fail("explosion source: owner word / binding differs");
        int state=m->flags[top]&0x18;
        if(!state) {
            if(!o->is_on_map() || o->x!=m->X(top) || o->y!=m->Y(top) || o->z!=m->Z(top))
                return fail("explosion source: map owner differs");
            break;
        }
        int parent=m->parent(top);
        if(parent<0 || parent>=U6ObjList::N) return fail("explosion source: invalid parent");
        if(parent<0x100) {
            if((state!=0x10 && state!=0x18) || !o->is_in_inventory(false) || o->is_readied()!=(state==0x18)
               || o->parent!=Game::get_game()->get_actor_manager()->get_actor((uint8)parent))
                return fail("explosion source: inventory owner differs");
        } else if(state!=8 || !o->is_in_container() || o->get_container_obj()!=record_obj(parent))
            return fail("explosion source: container owner differs");
        top=parent;
    }
    x=m->X(top);y=m->Y(top);z=m->level;
    uint16 level=0;Game::get_game()->get_map_window()->get_word_level(&level);int limit=z==0?0x400:0x100;
    if(m->Z(top)!=z || level!=z || x<2 || y<2 || x+2>=limit || y+2>=limit)
        return fail("explosion source: owner level / bounds unsupported");
    for(int a=-2;a<=2;++a) for(int b=-2;b<=2;++b)
        if(!square_loaded(x+a,y+b,z)) return fail("explosion source: footprint outside loaded map");
    const int source_word=m->objw[r];
    const bool kept_ship=(source_word&0x3FF)==0x19C;
    bool deleted=false;
    if(!object_damage_delete(source,&deleted) || !shadow || gen!=model_generation || effects_frame_refused())
        { effects_note_refused();return false; }
    // [U6 orig] 1AC65 returns before deleting 19C; 333BB still proceeds to the footprint.
    if(deleted==kept_ship) return fail("explosion source: deletion result differs");
    if(kept_ship && (record_obj(r)!=source || obj_record(source)!=r || destroyed_bound.count(source)
                     || m->objw[r]!=source_word || u6_objw(source)!=source_word))
        return fail("explosion source: retained ship binding / word differs");
    return true; // source can be gone; never dereference it after deletion.
}

bool U6ObjListBridge::explosion_finish(unsigned gen)
{
    if(!shadow || gen!=model_generation || effects_frame_refused()) { effects_note_refused();return false; }
    struct Phase {
        U6ObjListBridge *b;unsigned &depth;
        Phase(U6ObjListBridge *p,unsigned &d):b(p),depth(d) { b->effect_begin();++depth; }
        ~Phase() { --depth;b->effect_end(); }
    } phase(this,effects_phase_depth);
    EffectsHost host(this,true);
    if(!host.redraw() || !U6Effects::dispatch(host)) { effects_note_refused();return false; }
    return true;
}

bool U6ObjListBridge::explosion_chain(unsigned gen,uint16 x,uint16 y,uint8 z)
{
    if(effects_frame_refused() || !shadow || gen!=model_generation)
        { effects_note_refused();return false; }
    auto refuse=[&](const char *why)->bool { stop(why);effects_note_refused();return false; };
    uint16 view_z=0;Game::get_game()->get_map_window()->get_word_level(&view_z);
    int limit=z==0 ? 0x400 : 0x100;
    if(cmd_on || !txns.empty() || z!=m->level || view_z!=m->level || tf.size()<0x1000 || basetile.size()<0x400
       || x<2 || y<2 || x+2>=limit || y+1>=limit)
        return refuse("explosion chain: unsupported operation / level / map bounds");
    for(int dx=-2;dx<=2;++dx) for(int dy=-2;dy<2;++dy)
        if(!square_loaded(x+dx,y+dy,z)) return refuse("explosion chain: rectangle outside loaded map");
    struct Phase {
        U6ObjListBridge *b;unsigned &depth;
        Phase(U6ObjListBridge *p,unsigned &d):b(p),depth(d) { b->effect_begin();++depth; }
        ~Phase() { --depth;b->effect_end(); }
    } phase(this,effects_phase_depth);
    struct Host : U6ExplosionChain::Host {
        U6ObjListBridge *b;unsigned gen;uint8 z;
        Host(U6ObjListBridge *p,unsigned g,uint8 level):b(p),gen(g),z(level) {}
        bool valid() const {
            if(!b->active() || b->generation()!=gen || b->effects_frame_refused()) return false;
            uint16 level=0;Game::get_game()->get_map_window()->get_word_level(&level);
            return b->m->level==z && level==z;
        }
        bool fail(const char *why) { b->stop(why);b->effects_note_refused();return false; }
        uint16 level() override { return valid() ? b->m->level : z; }
        bool bound(int r) {
            if(r<0 || r>=U6ObjList::N) return false;
            if(r<0x100) {
                Actor *a=Game::get_game()->get_actor_manager()->get_actor((uint8)r);
                return a && u6_objw_actor(a)==b->m->objw[r] && a->get_x()==b->m->X(r)
                    && a->get_y()==b->m->Y(r) && a->get_z()==b->m->Z(r);
            }
            Obj *o=b->record_obj(r);
            return o && b->obj_record(o)==r && !b->destroyed_bound.count(o) && o->is_on_map()
                && u6_objw(o)==b->m->objw[r] && o->x==b->m->X(r) && o->y==b->m->Y(r) && o->z==b->m->Z(r);
        }
        bool find(uint16 type,uint16 level,uint16 y,uint16 x,int &r) override {
            if(!valid()) return false;
            if(level!=z || !b->square_loaded(x,y,z)) return fail("explosion chain: query level / load changed");
            b->sync_payload();
            // 334B1 is NOT 19C67/find_type: it includes covered tiles and numeric actors.
            r=b->m->first_at(level,y,x,&b->tf[0x800],&b->basetile[0]);
            int count=0;
            for(;r>=0;r=b->m->next_at()) {
                if(++count>U6ObjList::N || !bound(r)) return fail("explosion chain: query binding differs");
                if((b->m->objw[r]&0x3FF)==type) break;
            }
            if(b->model_broken()) return fail("explosion chain: undefined model query");
            return true;
        }
        bool word(int r,uint16 &out) override {
            if(!valid()) return false;
            if(!bound(r)) return fail("explosion chain: selected word binding differs");
            out=b->m->objw[r];return true;
        }
        bool ignite(int r) override {
            if(!valid()) return false;
            if(r<0x100 || !bound(r) || (b->m->objw[r]&0x3FF)!=0xDF)
                return fail("explosion chain: selected keg ignition unsupported");
            b->m->objw[r]=(b->m->objw[r]&0x3FF)+0x400;b->record_obj(r)->frame_n=1;return true;
        }
        bool explode(int r) override {
            if(!valid()) return false;
            // Redraw/dispatch can replace this numeric slot. Reacquire its current binding before the call.
            if(r<0x100 || !bound(r)) return fail("explosion chain: recursive source binding differs");
            Obj *source=b->record_obj(r);
            return Game::get_game()->get_script()->call_explode_obj(source) && valid();
        }
        bool erase(int r) override {
            if(!valid()) return false;
            if(r<0x100 || !bound(r)) return fail("explosion chain: selected door deletion unsupported");
            Obj *o=b->record_obj(r);bool deleted=false;
            bool ok=b->object_damage_delete(o,&deleted);
            // o can be gone now; never keep it across redraw/dispatch.
            return ok && deleted && valid();
        }
        bool redraw() override {
            if(!valid()) return false;
            EffectsHost host(b,true);return host.redraw() && valid();
        }
        bool dispatch() override {
            if(!valid()) return false;
            EffectsHost host(b,true);return U6Effects::dispatch(host) && valid();
        }
        bool blown_up() override {
            if(!valid()) return false;
            Game::get_game()->get_scroll()->display_string("\nThe door is blown up!\n");
            return valid();
        }
    } host(this,gen,z);
    if(!U6ExplosionChain::run(host,y,x)) { effects_note_refused();return false; }
    return true;
}

/* [U6 orig] 0x2F3C2 (plan 109i-42 §138): once 0x32D6(1, dir, vine) has moved the vine, sub_1A867(leader z, old y, old x,
 * qword = vine << 8, flags 0x20, 0x16E | frame << 10) leaves a temporary trail at the square it left - its quantity byte
 * is 0 and its quality byte the vine's actor number (0x2C2E5's vine branch reads it). With the shadow model the record
 * is made as the original makes it and nuvie's object comes from it; without it (or after a stop) nuvie's object alone.
 * Not translated (stop): no free record, where 1A867 returns -1 and 0x2F3C2 moves the vine back (0x1DAF). */
void U6ObjListBridge::vine_trail(Actor *vine,uint16 x,uint16 y,uint8 z,uint8 frame)
{
    if(!vine) return;
    const int id=vine->get_actor_num(),word=0x16E|((frame&0x3F)<<10);
    ObjManager *om=Game::get_game()->get_obj_manager();
    auto trails=[&]()->int {
        int n=0;U6LList *l=om->get_obj_list(x,y,z);
        if(l) for(U6Link *k=l->start();k;k=k->next) {
            Obj *o=(Obj *)k->data;
            if(o->obj_n==0x16E && o->frame_n==(frame&0x3F) && o->quality==id) ++n;
        }
        return n;
    };
    const int before=trails();
    if(shadow) {
        if(cmd_on || !txns.empty()) stop("vine trail: inside another operation");
        else {
            sync_payload();
            if(shadow && m->obj_free_n<1) stop("vine trail: no free record - 0x2F3C2 moves the vine back (not translated)");
            else if(shadow) {
                const int r=m->create_on_map(z,y,x,id<<8,0x20,word);
                if(r<0x100) stop("vine trail: creation differs");
                else {
                    std::vector<U6Combat::Act> acts;
                    U6Combat::Act c={ U6Combat::ACT_CREATE,r,m->Z(r),m->Y(r),m->X(r),m->objw[r] };
                    acts.push_back(c);
                    attack_apply(acts,"vine trail");
                    Obj *o=shadow ? record_obj(r) : NULL;
                    if(shadow && (!o || obj_record(o)!=r || !o->is_on_map() || o->obj_n!=0x16E || o->frame_n!=(frame&0x3F)
                                  || o->quality!=id || o->qty!=0 || !(o->status&OBJ_STATUS_TEMPORARY)))
                        stop("vine trail: created trail binding differs");
                    else if(shadow && getenv("U6_OBJLIST_TRACE"))
                        fprintf(stderr,"U6OBJLIST vine trail: record %d actor %d at %d,%d,%d\n",r,id,(int)x,(int)y,(int)z);
                }
            }
        }
    }
    if(trails()>before) return; // attack_apply made nuvie's object (even if a later check stopped); never make another
    Obj *o=new_obj(0x16E,frame&0x3F,x,y,z);
    o->qty=0;o->quality=id;o->status|=OBJ_STATUS_TEMPORARY;
    om->add_obj(o,true);
}

/* [U6 orig] 0x2B8E1(y, x, attacker) (plan 109i-42 §139): the records of the square on the leader's level (ds:2C5A) in
 * first_at / next_at order (0x19C1A / 0x199FF: covered tiles and actors included). F = the first record 0x2B827 accepts
 * (N = the first one it refuses before or after); from F on, the first accepted actor (< 0x100) that is not DEAD wins;
 * else F, else N, else -1. 0x2B827(r, a): not invisible (flags & 2), or both party actors; an actor not in a corpser's
 * grip (movement flags & 0x10); not the whole word 0x165 (an underground corpser); tileflag3[basetile + frame] & 0x10
 * (Ignore) clear; the same level as a. An actor's status / flags / movement flags are nuvie's (the model's status
 * bytes are refreshed only at save / render); an object's flags are the model's. Every visited record's binding is
 * checked; a difference stops the model (the caller falls back to its compatibility lookup). */
int U6ObjListBridge::combat_obj_at(uint16 x,uint16 y,Actor *attacker,bool &ok,bool cursor)
{
    ok=false;
    if(!shadow || !attacker) return -1;
    ActorManager *am=Game::get_game()->get_actor_manager();
    const int a=attacker->get_actor_num();
    if(cmd_on || !txns.empty()) { stop("combat target query: inside another operation");return -1; }
    if(tf.size()<0x1C00 || basetile.size()<0x400) { stop("combat target query: tileflag / basetile not loaded");return -1; }
    sync_payload();
    if(!shadow) return -1;
    // plan 109i-42 §142: aboard, the vehicle actor 0 attacks (a ship's cannons) - record 0 is the boarded vehicle
    // plan 109i-42 §217: in the selector alias roster[2C54] is inside record 0 - 0x2B827 reads only its party bit and the
    // level byte of its location (x / y unused), so its record serves as it is
    const bool contained=selected_in_record0(attacker);
    // [U6 orig] plan 109 §429: aboard a record 0 of any word (S4b(d)) 0x15747 passes roster[2C54] = 0 (0x157BA-0x157C7;
    // boarding wrote 2C54 = the count, 0x27463) and 0x2B827 reads only its status bit 0x80 and its level - the cursor's
    // query only (an attack aboard is refused before, 0x2DAAA); boarding set status[0] |= 0x80 (0x2740D)
    const bool word0_cursor=cursor && a==0 && !vehicle_aboard_model() && word0_aboard() && Game::get_game()->get_player()->get_actor()==attacker;
    // [U6 orig] plan 109 §432: 0x2B827 reads ds:9FAB[a]. Aboard, record 0's status is the model's - boarding wrote
    // (leader & 0x9F) | 0xC0 (U6Vehicle.h, 0x27401-0x2740D) and nuvie's vehicle actor has no party bit: its bit 0x80
    // (the only attacker bit 0x2B827 reads) comes from the model's record (loaded from / saved to OBJLIST 0x800)
    const bool rec0_status=a==0 && (vehicle_aboard_model() || word0_cursor);
    const uint8 att_status=rec0_status ? (uint8)((attacker->u6_status_byte()&~0x80)|(m->astat[0]&0x80)) : attacker->u6_status_byte();
    if(a<0 || a>=0x100 || (a==0 && !vehicle_aboard_model() && !word0_cursor) || m->objw[a]==0
       || (!contained && ((m->flags[a]&0x18) || m->X(a)!=attacker->get_x() || m->Y(a)!=attacker->get_y() || m->Z(a)!=attacker->get_z())))
        {
            if(getenv("U6_OBJLIST_TRACE") && a>=0 && a<0x100) // plan 109 §429: which attacker, and how it differs
                fprintf(stderr,"U6OBJLIST combat target query: attacker %d at %d,%d,%d obj %d; record word %04x flags %02x at %d,%d,%d; contained %d aboard %d\n",
                        a,attacker->get_x(),attacker->get_y(),attacker->get_z(),attacker->get_obj_n(),m->objw[a],m->flags[a],m->X(a),m->Y(a),m->Z(a),(int)contained,(int)vehicle_aboard_model());
            stop("combat target query: the attacker is not where the model has its record");return -1; }
    bool bad=false;
    auto bound=[&](int r)->bool {
        if(r<0 || r>=U6ObjList::N) return false;
        if(r<0x100) {
            Actor *t=am->get_actor((uint8)r);
            return t && u6_objw_actor(t)==m->objw[r] && t->get_x()==m->X(r) && t->get_y()==m->Y(r) && t->get_z()==m->Z(r);
        }
        Obj *o=record_obj(r);
        return o && obj_record(o)==r && !destroyed_bound.count(o) && o->is_on_map()
            && u6_objw(o)==m->objw[r] && o->x==m->X(r) && o->y==m->Y(r) && o->z==m->Z(r);
    };
    auto can=[&](int r)->bool {                                      // 0x2B827(r, a)
        if(!bound(r)) { bad=true;return false; }
        Actor *t=r<0x100 ? am->get_actor((uint8)r) : NULL;
        const int w=m->objw[r];
        int v=((t ? t->u6_obj_flags_byte() : m->flags[r])&2) ? 0 : 1;
        if((att_status&0x80) && v==0 && t && (t->u6_status_byte()&0x80)) v=1;
        if(t && (t->get_movement_flags()&0x10)) v=0;
        if(w==0x165) v=0;
        const int tile=basetile[w&0x3FF]+(w>>10);
        if(tile>=0x800) { bad=true;return false; }                   // past the 2048-entry table: outside the model
        if(tf[0x1400+tile]&0x10) v=0;
        if(m->Z(a)!=m->Z(r)) v=0;
        return v!=0;
    };
    int n=-1,count=0;
    int r=m->first_at(m->level,y,x,&tf[0x800],&basetile[0]);
    while(r>=0 && !can(r) && !bad) { if(n<0) n=r;if(++count>U6ObjList::N) { bad=true;break; } r=m->next_at(); }
    const int f=bad ? -1 : r;
    int t=f;
    while(!bad && t>=0) {
        if(!can(t)) { if(bad) break;if(n<0) n=t; }
        else if(t<0x100 && am->get_actor((uint8)t)->is_alive()) break;
        if(++count>U6ObjList::N) { bad=true;break; }
        t=m->next_at();
    }
    if(bad || model_broken()) { stop("combat target query: a record's binding / table differs");return -1; }
    if(t<0) { t=f;if(n>=0 && f<0) t=n; }
    ok=true;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST combat target: attacker %d at %d,%d -> record %d\n",a,(int)x,(int)y,t);
    return t;
}

/* [U6 orig] plan 109i-42 §143b: the original bytes 0x2BB89 reads for the triple crossbow's side bolts (game.exe, Python
 * dump: runtime/work/109i42/s141/triple_arrays.txt) - ds:1988..1A48 (the ds:19AC table and its neighbours: the tail of the
 * ds:196C range table, the counters ds:1A25 / ds:1A27, a word table), ds:1A2..1B9 (the direction bytes 1A2[k] / 1AA[k],
 * k up to 15), and ds:1B0B (0x2C0D4's 37 weapon types). A capstone sweep of the code finds writes only to ds:1A25 / 1A27
 * (0x2D7C8, 0x2D7CB, 0x2D7F9, 0x2DA1A). */
static const uint8 u6_ds1988[193]={
    0x05,0x06,0x07,0x07,0x04,0x04,0x04,0x05,0x06,0x07,0x07,0x08,0x05,0x05,0x05,0x06,
    0x07,0x07,0x08,0x08,0x06,0x06,0x06,0x07,0x07,0x08,0x08,0x08,0x07,0x07,0x07,0x07,
    0x08,0x08,0x08,0x08,0x42,0x52,0x52,0x52,0x52,0x62,0x63,0x63,0x63,0x63,0x64,0x41,
    0x42,0x52,0x52,0x52,0x62,0x63,0x63,0x63,0x64,0x74,0x41,0x41,0x42,0x52,0x52,0x62,
    0x63,0x63,0x64,0x74,0x74,0x41,0x41,0x41,0x42,0x52,0x62,0x63,0x64,0x74,0x74,0x74,
    0x41,0x41,0x41,0x41,0x42,0x62,0x64,0x74,0x74,0x74,0x74,0x40,0x40,0x40,0x40,0x40,
    0x00,0x04,0x04,0x04,0x04,0x04,0x30,0x30,0x30,0x30,0x20,0x26,0x06,0x05,0x05,0x05,
    0x05,0x30,0x30,0x30,0x20,0x27,0x26,0x16,0x06,0x05,0x05,0x05,0x30,0x30,0x20,0x27,
    0x27,0x26,0x16,0x16,0x06,0x05,0x05,0x30,0x20,0x27,0x27,0x27,0x26,0x16,0x16,0x16,
    0x06,0x05,0x20,0x27,0x27,0x27,0x27,0x26,0x16,0x16,0x16,0x16,0x06,0x00,0x00,0x00,
    0x00,0xAE,0x01,0x86,0x04,0x6F,0x01,0x53,0x01,0x6B,0x01,0x53,0x01,0x73,0x01,0x53,
    0x01,0x72,0x01,0x53,0x05,0xA8,0x01,0x54,0x0D,0x7C,0x01,0x53,0x09,0x7B,0x01,0x53,
    0x09
};
static const uint8 u6_ds01a2[24]={
    0x00,0x01,0x01,0x01,0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0x00,0x01,0x01,0x01,0x00,0xFF,
    0x26,0x02,0x2C,0x02,0x36,0x02,0x3B,0x02
};
static const uint16 u6_ds1b0b[37]={0x004,0x021,0x022,0x023,0x024,0x025,0x026,0x027,0x028,0x029,0x02A,0x02B,0x02C,0x02D,0x02E,0x02F,0x031,0x032,0x030,0x00D,0x0DD,0x053,0x036,0x06D,0x064,0x065,0x067,0x068,0x069,0x071,0x072,0x08D,0x19C,0x05B,0x04E,0x04F,0x050};

/* [U6 orig] plan 109i-42 §143b: ds:1A25 / ds:1A27 - 0x2DA99 (Attack) calls 0x2D7B5 once: index 0, count = the controlled
 * actor's direct records readied (flags & 0x18 == 0x18) whose type is in ds:1B0B (0x2C0D4 >= 0), at most 8; each attempt
 * 0x2D865 ends with index + 1. Kept across NPC attacks; not saved (0 when the program starts). */
void U6ObjListBridge::player_attack_begin(Actor *a)
{
    std::vector<Obj *> w;
    player_attack_weapons(a,w);
    atk_index=0;atk_count=(uint16)w.size();
}
/* [U6 orig] plan 109i-42 §154: 0x2D7B5's list ds:EC0E - the actor's direct records in chain order (nuvie's list order:
 * Ready relinks at the head as 0x1B59D, §154 A) that are readied (flags & 0x18 == 0x18) and whose type 0x2C0D4 finds in
 * ds:1B0B (any damage byte, 0 included), at most 8; readied without a slot too (§153) */
void U6ObjListBridge::player_attack_weapons(Actor *a,std::vector<Obj *> &out)
{
    out.clear();
    U6LList *inv=a ? a->get_inventory_list() : NULL;
    for(U6Link *k=inv ? inv->start() : NULL;k && out.size()<8;k=k->next) {
        Obj *o=(Obj *)k->data;
        if(!o || !o->is_readied()) continue;
        for(int i=0;i<37;++i) if(o->obj_n==u6_ds1b0b[i]) { out.push_back(o);break; }
    }
}
void U6ObjListBridge::player_attack_step() { atk_index=(uint16)(atk_index+1); }

/* [U6 orig] 0x2BC54-0x2BD02 (plan 109i-42 §143b): the triple crossbow's three squares - path 0 the target, paths 1 / 2 the
 * target + (ds:1A2[k], ds:1AA[k]) for k = v >> 4 / v & 0xF, v = ds:19B1[(dy + 5) * 11 + dx], d = target - attacker in
 * 16-bit words. false: |dx| or |dy| > 8 (outside the bytes kept - the range gate and the scatter keep d within 8) */
bool U6ObjListBridge::triple_squares(int ax,int ay,uint16 tx,uint16 ty,uint16 *xs,uint16 *ys)
{
    const int dx=(sint16)(uint16)(tx-ax),dy=(sint16)(uint16)(ty-ay);
    if(dx<-8 || dx>8 || dy<-8 || dy>8) return false;
    const int a=0x19B1+(dy+5)*11+dx;                                   // ds offset, 0x1988..0x1A48
    int v;
    if(a>=0x1A25 && a<=0x1A28) {
        const uint16 w=a<0x1A27 ? atk_count : atk_index;
        v=((a-0x1A25)&1) ? (w>>8) : (w&0xFF);
    } else
        v=u6_ds1988[a-0x1988];
    const int k1=v>>4,k2=v&0xF;
    xs[0]=tx;ys[0]=ty;
    xs[1]=(uint16)(tx+(sint8)u6_ds01a2[k1]);ys[1]=(uint16)(ty+(sint8)u6_ds01a2[8+k1]);
    xs[2]=(uint16)(tx+(sint8)u6_ds01a2[k2]);ys[2]=(uint16)(ty+(sint8)u6_ds01a2[8+k2]);
    return true;
}

/* [U6 orig] plan 109 §513 F5: the web's flight 0x38BAE (from 0x246AC @0x2473E) - 37CBD(0xC, basetile[0x35], 7, .., 9) from
 * the caster to the target's eight neighbours (ds:1A2 / 1AA order: N, NE, E, SE, S, SW, W, NW) and then the target, jointly
 * (U6ExplosionFootprint::lines on a copy of the model, committed with EC1E / EBFE / EC00 as attack_flight; ds:196A is
 * FFFF: no EC9E re-target). reached: 37CBD's return - every ray's last tile is its target (0x3883D..0x38879). The rect:
 * flags 0xC draws like flags 0 (no flags 2: the tile's interval, the normal slot writes) -> drawn_rays; the pending Flight
 * begin(true, 0xC): 36E85(u, 0x10) on ray 0's steps, no 0x12C6C (flags 8). Returns 1 done, 0 no shadow model (the
 * caller keeps nuvie's checks), -1 refused (a named stop; the rect UNKNOWN). */
int U6ObjListBridge::web_flight(Actor *caster,uint16 x,uint16 y,bool &reached)
{
    reached=false;
    U6DirtyRect::token().on=false;U6DirtyRect::flight().on=false;
    struct RectGuard { bool done; RectGuard() : done(false) {} ~RectGuard() { if(!done) U6DirtyRect::unknown(); } } rect_guard;
    if(!shadow) return 0;
    if(!caster) { stop("web flight: no caster");return -1; }
    if(cmd_on || !txns.empty()) { stop("web flight: inside another operation");return -1; }
    if(tf.size()<0x1C00 || basetile.size()<0x400) { stop("web flight: tileflag / basetile not loaded");return -1; }
    sync_payload();
    if(!shadow) return 0;
    const int a=caster->get_actor_num();
    if(a<0 || a>=0x100 || (a==0 && !vehicle_aboard_model()) || m->objw[a]==0 || (m->flags[a]&0x18) || m->X(a)!=caster->get_x()
       || m->Y(a)!=caster->get_y() || m->Z(a)!=caster->get_z() || m->Z(a)!=m->level)
        { stop("web flight: the caster is not where the model has its record");return -1; }
    const int fx=m->X(a),fy=m->Y(a),z=m->level,limit=z==0 ? 0x400 : 0x100;
    uint16 tx[9],ty[9];
    for(int i=0;i<8;++i) { tx[i]=(uint16)(x+(sint8)u6_ds01a2[i]);ty[i]=(uint16)(y+(sint8)u6_ds01a2[8+i]); }
    tx[8]=x;ty[8]=y;
    for(int i=0;i<9;++i) {   // the tiles a ray tests lie in the box from the start to its end, cut at the range table's 8
        const int ux=fx+(sint16)(uint16)(tx[i]-fx),uy=fy+(sint16)(uint16)(ty[i]-fy);
        const int x0=std::max(std::min(fx,ux),fx-8),x1=std::min(std::max(fx,ux),fx+8);
        const int y0=std::max(std::min(fy,uy),fy-8),y1=std::min(std::max(fy,uy),fy+8);
        for(int cx=x0;cx<=x1;++cx)
            for(int cy=y0;cy<=y1;++cy)
                if(cx<0 || cy<0 || cx>=limit || cy>=limit || !square_loaded(cx,cy,z))
                    { stop("web flight: the path box leaves the loaded map");return -1; }
    }
    static const uint8 range_tbl[64]={0,1,2,3,4,5,6,7, 1,1,2,3,4,5,6,7, 2,2,2,3,4,5,6,7, 3,3,3,4,5,6,7,7,
                                      4,4,4,5,6,7,7,8, 5,5,5,6,7,7,8,8, 6,6,6,7,7,8,8,8, 7,7,7,7,8,8,8,8};   // ds:196C (0x325DC)
    std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
    U6ExplosionFootprint::State shared=explosion_state;
    U6ExplosionFootprint::Lines paths;
    {
        ModelFootprintHost lh(this,trial.get(),(uint8)z);
        const bool good=U6ExplosionFootprint::lines(lh,(uint16)fx,(uint16)fy,9,tx,ty,7,range_tbl,paths,shared);
        if(!good || model_broken() || trial->uninit!=m->uninit || trial->pred_fail || trial->ub_events || trial->hang)
            { stop("web flight: path query / binding / tile differs");return -1; }
    }
    *m=*trial;
    std::copy(shared.hits,shared.hits+64,explosion_state.hits);                               // EC1E: the rays' actors
    explosion_state.last_x=shared.last_x; explosion_state.last_y=shared.last_y;              // ds:EBFE/EC00
    reached=true;
    for(int i=0;i<9;++i) if(!paths.reached[i]) reached=false;
    const uint16 tile=basetile[0x35];
    uint16 ccx=0,ccy=0;Game::get_game()->get_map_window()->u6_effect_centre(ccx,ccy);   // ds:2C56 / 2C58 at the call
    int rx[9],ry[9];
    for(int i=0;i<9;++i) { rx[i]=fx+(sint16)(uint16)(tx[i]-fx);ry[i]=fy+(sint16)(uint16)(ty[i]-fy); }
    uint16 w4[4];
    U6DirtyRect::Flight &f=U6DirtyRect::flight();f.begin(tile!=0,0xC);
    int code=0;
    if(tile!=0) {
        code=U6DirtyRect::drawn_rays(9,fx,fy,rx,ry,tile,ccx,ccy,paths.stop_step,w4,&f.steps,&f.sound);
        switch(code) {
        case 0: break;
        case 1: U6DirtyRect::state()=U6DirtyRect::KNOWN;for(int i=0;i<4;++i) U6DirtyRect::known_words()[i]=w4[i];break;
        default: U6DirtyRect::state()=U6DirtyRect::UNKNOWN;break;
        }
    } else { f.on=false;stop("web flight: basetile[0x35] is 0 (an undrawn web flight is not modelled)");return -1; }
    rect_guard.done=true;
    if(getenv("U6_OBJLIST_TRACE")) {
        uint16 ww[4]={0,0,0,0};const bool known=U6DirtyRect::words(ww);
        fprintf(stderr,"U6OBJLIST web flight: from %d,%d,%d to %u,%u tile 0x%x centre %u,%u code %d state %u words %d,%d,%d,%d reached %d stops",
                fx,fy,z,x,y,(unsigned)tile,ccx,ccy,code,(unsigned)U6DirtyRect::state(),known ? (int)ww[0] : -1,known ? (int)ww[1] : -1,
                known ? (int)ww[2] : -1,known ? (int)ww[3] : -1,reached ? 1 : 0);
        for(int i=0;i<9;++i) fprintf(stderr,"%s%d",i ? "," : " ",(int)paths.stop_step[i]);
        fprintf(stderr," ends");
        for(int i=0;i<9;++i) fprintf(stderr," %u,%u",paths.end_x[i],paths.end_y[i]);
        fprintf(stderr,"\n");
    }
    return 1;
}

/* [U6 orig] plan 109 §513 F7: the wind cone 0x38A7B (from 0x24E78 @0x24F53) - v = ds:19B1[(ty - cy + 5) * 11 + (tx - cx)],
 * h = v >> 4, l = v & 0xF, 37CBD(6, tile, 7, ..) from the caster to [t, t + d[h], t + d[l], t + 2d[h], t + 2d[l]] (ds:1A2 /
 * 1AA; the triple crossbow's lookup triple_squares, |d| <= 8). Jointly on a copy of the model (U6ExplosionFootprint::lines,
 * range 7), committed with EC1E / EBFE / EC00 as web_flight; ds:196A is FFFF there (its only setters 0x2BB37 / 0x2BD1A are
 * reset straight after their 37CBD), so no EC9E re-target. The rect: flags 2 -> drawn_rays(trail): 1 KNOWN, else UNKNOWN;
 * the pending Flight begin(true, 6): 36E85(u, 0x10) on ray 0's steps, no 0x12C6C. ex / ey: the rays' ends. Returns 1 done,
 * 0 no shadow model (the caller keeps nuvie's own hits), -1 refused (a named stop; the rect UNKNOWN). */
int U6ObjListBridge::wind_flight(Actor *caster,uint16 x,uint16 y,uint16 tile,uint16 *ex,uint16 *ey)
{
    U6DirtyRect::token().on=false;U6DirtyRect::flight().on=false;
    struct RectGuard { bool done; RectGuard() : done(false) {} ~RectGuard() { if(!done) U6DirtyRect::unknown(); } } rect_guard;
    if(!shadow) return 0;
    if(!caster) { stop("wind flight: no caster");return -1; }
    if(cmd_on || !txns.empty()) { stop("wind flight: inside another operation");return -1; }
    if(tf.size()<0x1C00 || basetile.size()<0x400) { stop("wind flight: tileflag / basetile not loaded");return -1; }
    if(tile==0) { stop("wind flight: tile 0 (an undrawn wind flight is not modelled)");return -1; }
    sync_payload();
    if(!shadow) return 0;
    const int a=caster->get_actor_num();
    if(a<0 || a>=0x100 || (a==0 && !vehicle_aboard_model()) || m->objw[a]==0 || (m->flags[a]&0x18) || m->X(a)!=caster->get_x()
       || m->Y(a)!=caster->get_y() || m->Z(a)!=caster->get_z() || m->Z(a)!=m->level)
        { stop("wind flight: the caster is not where the model has its record");return -1; }
    const int fx=m->X(a),fy=m->Y(a),z=m->level,limit=z==0 ? 0x400 : 0x100;
    uint16 sx[3],sy[3],tx[5],ty[5];
    if(!triple_squares(fx,fy,x,y,sx,sy)) { stop("wind flight: the target is more than 8 squares away (ds:19B1 outside the bytes kept)");return -1; }
    tx[0]=x;ty[0]=y;tx[1]=sx[1];ty[1]=sy[1];tx[2]=sx[2];ty[2]=sy[2];
    tx[3]=(uint16)(sx[1]+(uint16)(sx[1]-x));ty[3]=(uint16)(sy[1]+(uint16)(sy[1]-y));
    tx[4]=(uint16)(sx[2]+(uint16)(sx[2]-x));ty[4]=(uint16)(sy[2]+(uint16)(sy[2]-y));
    for(int i=0;i<5;++i) {   // the tiles a ray tests lie in the box from the start to its end, cut at the range table's 8
        const int ux=fx+(sint16)(uint16)(tx[i]-fx),uy=fy+(sint16)(uint16)(ty[i]-fy);
        const int x0=std::max(std::min(fx,ux),fx-8),x1=std::min(std::max(fx,ux),fx+8);
        const int y0=std::max(std::min(fy,uy),fy-8),y1=std::min(std::max(fy,uy),fy+8);
        for(int cx=x0;cx<=x1;++cx)
            for(int cy=y0;cy<=y1;++cy)
                if(cx<0 || cy<0 || cx>=limit || cy>=limit || !square_loaded(cx,cy,z))
                    { stop("wind flight: the path box leaves the loaded map");return -1; }
    }
    static const uint8 range_tbl[64]={0,1,2,3,4,5,6,7, 1,1,2,3,4,5,6,7, 2,2,2,3,4,5,6,7, 3,3,3,4,5,6,7,7,
                                      4,4,4,5,6,7,7,8, 5,5,5,6,7,7,8,8, 6,6,6,7,7,8,8,8, 7,7,7,7,8,8,8,8};   // ds:196C (0x325DC)
    std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
    U6ExplosionFootprint::State shared=explosion_state;
    U6ExplosionFootprint::Lines paths;
    {
        ModelFootprintHost lh(this,trial.get(),(uint8)z);
        const bool good=U6ExplosionFootprint::lines(lh,(uint16)fx,(uint16)fy,5,tx,ty,7,range_tbl,paths,shared);
        if(!good || model_broken() || trial->uninit!=m->uninit || trial->pred_fail || trial->ub_events || trial->hang)
            { stop("wind flight: path query / binding / tile differs");return -1; }
    }
    *m=*trial;
    std::copy(shared.hits,shared.hits+64,explosion_state.hits);                               // EC1E: the rays' actors
    explosion_state.last_x=shared.last_x; explosion_state.last_y=shared.last_y;              // ds:EBFE/EC00
    for(int i=0;i<5;++i) { if(ex) ex[i]=paths.end_x[i];if(ey) ey[i]=paths.end_y[i]; }
    uint16 ccx=0,ccy=0;Game::get_game()->get_map_window()->u6_effect_centre(ccx,ccy);   // ds:2C56 / 2C58 at the call
    int rx[5],ry[5];
    for(int i=0;i<5;++i) { rx[i]=fx+(sint16)(uint16)(tx[i]-fx);ry[i]=fy+(sint16)(uint16)(ty[i]-fy); }
    uint16 w4[4];
    U6DirtyRect::Flight &f=U6DirtyRect::flight();f.begin(true,6);
    const int code=U6DirtyRect::drawn_rays(5,fx,fy,rx,ry,tile,ccx,ccy,paths.stop_step,w4,&f.steps,&f.sound,true);
    switch(code) {
    case 0: break;
    case 1: U6DirtyRect::state()=U6DirtyRect::KNOWN;for(int i=0;i<4;++i) U6DirtyRect::known_words()[i]=w4[i];break;
    default: U6DirtyRect::state()=U6DirtyRect::UNKNOWN;break;
    }
    rect_guard.done=true;
    if(getenv("U6_OBJLIST_TRACE")) {
        uint16 ww[4]={0,0,0,0};const bool known=U6DirtyRect::words(ww);
        fprintf(stderr,"U6OBJLIST wind flight: from %d,%d,%d to %u,%u tile 0x%x centre %u,%u code %d state %u words %d,%d,%d,%d targets",
                fx,fy,z,x,y,(unsigned)tile,ccx,ccy,code,(unsigned)U6DirtyRect::state(),known ? (int)ww[0] : -1,known ? (int)ww[1] : -1,
                known ? (int)ww[2] : -1,known ? (int)ww[3] : -1);
        for(int i=0;i<5;++i) fprintf(stderr," %d,%d",rx[i],ry[i]);
        fprintf(stderr," stops");
        for(int i=0;i<5;++i) fprintf(stderr,"%s%d",i ? "," : " ",(int)paths.stop_step[i]);
        fprintf(stderr," ends");
        for(int i=0;i<5;++i) fprintf(stderr," %u,%u",paths.end_x[i],paths.end_y[i]);
        fprintf(stderr," hits");
        for(int i=0;i<64 && explosion_state.hits[i]>=0;++i) fprintf(stderr," %d",(int)explosion_state.hits[i]);
        fprintf(stderr,"\n");
    }
    return 1;
}

/* [U6 orig] plan 109i-42 §142 / §143b: a ranged attack's flight - 0x2BB89 -> 0x37CBD flags 0, ds:196A (linear 3F1BA) = a:
 * one path (los_range_check 0x2BB2F), or for the triple crossbow n = its bolts (at most 3) paths to triple_squares. The
 * paths run on a copy of the model (U6ExplosionFootprint::line / lines: the start tile is not tested, an adjacent
 * terrain window passes, the ds:196C range cut, a boundary tile can be the end, 16-bit word deltas); a zero-length path
 * reaches. After it the copy (its iterator scratch), EC1E (the paths' actors) and EBFE / EC00 (path 0's last square
 * passed) are committed, as the cannon's aim does; then, when path 0's end differs from the request (blocked or cut,
 * 0x37CBD:293-301), ec9e = 0x2B8E1(end, a) on the live model and 0x2D615 its owner 0x2D04C. ex / ey: every path's end.
 * Returns that record (-1 when the request was reached or nothing is there); ok false: no shadow model or refused.
 * weapon_rec: 0x2BB89's weapon record (param_1); -2: no weapon object given (a test fixture's Lua table: UNKNOWN as
 * before F2, no flight); -1: an Obj without a record (named stop). [U6 orig] plan 109 §513 F2: one path leaves 37CBD's dirty rect by
 * 0x2BB89's tile rule (0x2BBAB-0x2BC47: 29/36 -> basetile[0x37], 2A/32 -> basetile[0x38], 4F -> 188, 50 -> 189, 19C -> 18F,
 * 21 or (range > 1 and weapon == attacker) -> 18E, weapon == attacker -> 0, else basetile[t] + (objw >> 10)) and the
 * pending U6DirtyRect::flight (the caller runs flight_effects); a refusal leaves UNKNOWN, n > 1 (F2b) UNKNOWN. */
int U6ObjListBridge::attack_flight(Actor *attacker,uint16 x,uint16 y,int range,int n,int weapon_rec,uint16 *ex,uint16 *ey,bool &reached,bool &ok,uint16 &lx,uint16 &ly,int &raw)
{
    ok=false;reached=true;lx=x;ly=y;raw=-1;
    for(int i=0;i<3;++i) { ex[i]=x;ey[i]=y; }
    U6DirtyRect::token().on=false;U6DirtyRect::flight().on=false;
    // a refused or unmodelled flight: UNKNOWN (a successful zero-length one leaves the rect unchanged - b3 review)
    struct RectGuard { bool done; RectGuard() : done(false) {} ~RectGuard() { if(!done) U6DirtyRect::unknown(); } } rect_guard;
    if(!shadow || !attacker) return -1;
    if(cmd_on || !txns.empty()) { stop("attack flight: inside another operation");return -1; }
    if(tf.size()<0x1C00 || basetile.size()<0x400) { stop("attack flight: tileflag / basetile not loaded");return -1; }
    sync_payload();
    if(!shadow) return -1;
    const int a=attacker->get_actor_num();
    if(a<0 || a>=0x100 || (a==0 && !vehicle_aboard_model()) || m->objw[a]==0 || (m->flags[a]&0x18) || m->X(a)!=attacker->get_x()
       || m->Y(a)!=attacker->get_y() || m->Z(a)!=attacker->get_z() || m->Z(a)!=m->level)
        { stop("attack flight: the attacker is not where the model has its record");return -1; }
    const int fx=m->X(a),fy=m->Y(a),z=m->level,limit=z==0 ? 0x400 : 0x100;
    if(range<0 || range>8 || n<1 || n>3) { stop("attack flight: the range / path count is outside the model");return -1; }
    if(weapon_rec!=-2 && (weapon_rec<0 || weapon_rec>=U6ObjList::N || m->objw[weapon_rec]==0))
        { stop("attack flight: the weapon has no model record");return -1; }
    if(n>1 && weapon_rec>=0 && (m->objw[weapon_rec]&0x3FF)!=0x32)   // 0x2BC4C: n paths only for the triple crossbow
        { stop("attack flight: several paths for a weapon other than the triple crossbow");return -1; }
    uint16 tx[3]={x,x,x},ty[3]={y,y,y};
    if(n>1 && !triple_squares(fx,fy,x,y,tx,ty))
        { stop("attack flight: the triple crossbow's target is more than 8 squares away");return -1; }
    // the tiles a path tests lie in the box from the start to its end, cut at the range table's 8 (the ds:196C cut)
    for(int i=0;i<n;++i) {
        const int ux=fx+(sint16)(uint16)(tx[i]-fx),uy=fy+(sint16)(uint16)(ty[i]-fy);
        const int x0=std::max(std::min(fx,ux),fx-8),x1=std::min(std::max(fx,ux),fx+8);
        const int y0=std::max(std::min(fy,uy),fy-8),y1=std::min(std::max(fy,uy),fy+8);
        for(int cx=x0;cx<=x1;++cx)
            for(int cy=y0;cy<=y1;++cy)
                if(cx<0 || cy<0 || cx>=limit || cy>=limit || !square_loaded(cx,cy,z))
                    { stop("attack flight: the path box leaves the loaded map");return -1; }
    }
    static const uint8 range_tbl[64]={0,1,2,3,4,5,6,7, 1,1,2,3,4,5,6,7, 2,2,2,3,4,5,6,7, 3,3,3,4,5,6,7,7,
                                      4,4,4,5,6,7,7,8, 5,5,5,6,7,7,8,8, 6,6,6,7,7,8,8,8, 7,7,7,7,8,8,8,8};   // ds:196C (0x325DC)
    std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
    U6ExplosionFootprint::State shared=explosion_state;
    int32_t stop0=-1,len0=0,stops[3]={-1,-1,-1};
    {
        ModelFootprintHost lh(this,trial.get(),(uint8)z);
        bool good;
        if(n==1) {
            U6ExplosionFootprint::Line path;
            good=U6ExplosionFootprint::line(lh,(uint16)fx,(uint16)fy,x,y,range,range_tbl,path,shared);
            ex[0]=path.end_x;ey[0]=path.end_y;reached=path.reached;
            stop0=path.stop_step;len0=path.length;
        } else {
            U6ExplosionFootprint::Lines paths;
            good=U6ExplosionFootprint::lines(lh,(uint16)fx,(uint16)fy,n,tx,ty,range,range_tbl,paths,shared);
            for(int i=0;i<n;++i) { ex[i]=paths.end_x[i];ey[i]=paths.end_y[i];stops[i]=paths.stop_step[i]; }
            reached=paths.reached[0];
        }
        if(!good || model_broken() || trial->uninit!=m->uninit || trial->pred_fail || trial->ub_events || trial->hang)
            { stop("attack flight: path query / binding / tile differs");return -1; }
    }
    *m=*trial;
    std::copy(shared.hits,shared.hits+64,explosion_state.hits);                               // EC1E: the paths' actors
    explosion_state.last_x=shared.last_x; explosion_state.last_y=shared.last_y;              // ds:EBFE/EC00
    lx=shared.last_x;ly=shared.last_y;
    int rec=-1;
    if(!reached) {
        bool q=false;
        rec=combat_obj_at(ex[0],ey[0],attacker,q);
        if(!q) return -1;
        raw=rec;                                                    // ds:EC9E keeps the raw record (0x37CBD:300)
        rec=combat_resolve(rec,q);
        if(!q) return -1;
    }
    ok=true;
    uint16 tile=0;
    if(weapon_rec!=-2) {
        // [U6 orig] 0x2BB89's tile (0x2BBAB-0x2BC47; plan_e2c_b3 Q1): t = objw[weapon] & 0x3FF, frame = objw >> 10
        const uint16 w=m->objw[weapon_rec];const int t=w&0x3FF;
        if(t==0x29 || t==0x36) tile=basetile[0x37];
        else if(t==0x2A || t==0x32) tile=basetile[0x38];
        else if(t==0x4F) tile=0x188;
        else if(t==0x50) tile=0x189;
        else if(t==0x19C) tile=0x18F;
        else if(t==0x21 || (range>1 && weapon_rec==a)) tile=0x18E;
        else if(weapon_rec==a) tile=0;
        else tile=(uint16)(basetile[t]+(w>>10));
        if(n>1) {                                                   // F2b: the triple crossbow (tile = basetile[0x38])
            uint16 cx=0,cy=0;
            Game::get_game()->get_map_window()->u6_effect_centre(cx,cy);
            int rx[3],ry[3];
            for(int i=0;i<n;++i) { rx[i]=fx+(sint16)(uint16)(tx[i]-fx);ry[i]=fy+(sint16)(uint16)(ty[i]-fy); }
            uint16 w4[4];
            U6DirtyRect::Flight &f=U6DirtyRect::flight();f.begin(true,0);
            switch(U6DirtyRect::drawn_rays(n,fx,fy,rx,ry,tile,cx,cy,stops,w4,&f.steps,&f.sound)) {
            case 0: break;
            case 1: U6DirtyRect::state()=U6DirtyRect::KNOWN;for(int i=0;i<4;++i) U6DirtyRect::known_words()[i]=w4[i];break;
            default: U6DirtyRect::state()=U6DirtyRect::UNKNOWN;break;
            }
            U6DirtyRect::rays_token(tile,(uint16)fx,(uint16)fy,n,ex,ey);   // F2c: projectile_anim_multi to triple_ends
        } else if(tile==0) {
            U6DirtyRect::undrawn_path(len0,stop0);
            U6DirtyRect::Flight &f=U6DirtyRect::flight();f.begin(false,0);   // F1b: 1297E(0) / OFF
        } else {
            uint16 cx=0,cy=0;                                        // ds:2C56 / 2C58 at the call
            Game::get_game()->get_map_window()->u6_effect_centre(cx,cy);
            U6DirtyRect::drawn_path(fx,fy,fx+(sint16)(uint16)(x-fx),fy+(sint16)(uint16)(y-fy),ex[0],ey[0],tile,cx,cy,stop0);
        }
        rect_guard.done=true;
    }                                                               // no weapon given: UNKNOWN, no flight
    if(getenv("U6_OBJLIST_TRACE")) {
        fprintf(stderr,"U6OBJLIST attack flight tile: weapon %d tile 0x%x len %d stop %d",weapon_rec,(unsigned)tile,(int)len0,(int)stop0);
        for(int i=0;n>1 && i<n;++i) fprintf(stderr," | ray %d stop %d",i,(int)stops[i]);
        fprintf(stderr,"\n");
        fprintf(stderr,"U6OBJLIST attack flight: attacker %d %d,%d -> %d,%d range %d paths %d: end %d,%d reached %d record %d",
                a,fx,fy,(int)x,(int)y,range,n,(int)ex[0],(int)ey[0],reached ? 1 : 0,rec);
        for(int i=1;i<n;++i) fprintf(stderr," | path %d %d,%d -> %d,%d",i,(int)tx[i],(int)ty[i],(int)ex[i],(int)ey[i]);
        fprintf(stderr," (counters %d %d)\n",(int)atk_count,(int)atk_index);
    }
    return rec;
}

/* [U6 orig] 0x2D04C(r) (plan 109i-42 §141; IDA 0x2D04C-0x2D13A): r < 0 gives -1. Type t = word & 0x3FF:
 * - t >= 0x1AA or 0x19B / 0x19C / 0x19D: a record >= 0x100 goes through 0x19613 - a silver serpent segment (0x19D) to the
 *   head in its qty low byte (ds:4EE4) when that is a 0x19D, a two-tile half to the record of its type on the square
 *   tileflag1's direction nibble names (rear_other_part_in), else itself; an actor stays itself;
 * - t == 0x1A9 (a hydra body): the first record < 0x100 of type 0x176 on (X - ds:1A2[word >> 12], Y - ds:1AA[word >> 12])
 *   of the leader's level in first_at order (DEAD included), else the body itself;
 * - anything else itself.
 * The result may still be a body record (an unboarded ship's centre): the caller takes it as an object, as 0x2CD10's
 * object branch does. Its binding is checked; a difference stops the model. */
/* [U6 orig] plan 109i-42 §184: the record a spell's Enter key picks - 0x16A06 -> 0x15747's map branch: the cursor cell
 * (col, row) = (x - (2C56 - 5), y - (2C58 - 5)); E567[row * 11 + col] != 0 or the signed D7F5 word >= 0x200 (0x157B8 jl) of
 * the last view -> b6b3 = 0x2B8E1(y, x, ds:3533[ds:2C54]) (combat_obj_at, the controlled actor / boarded vehicle), else -1.
 * The view image is the committed one (read before the fade 0x37940 rebuilds E567). kind -1 (0x223BC's object spells):
 * a record 0x2D04C would turn into another (a body's owner) is not supported - stopped. ok false: no shadow / view image,
 * another level or a square outside the 11x11 cursor area (nuvie's larger window): the caller keeps nuvie's lookup. */
int U6ObjListBridge::spell_target(int x, int y, int z, int kind, bool &ok, int *dark, bool quiet)
{
    ok = false;
    if(dark) *dark = 0;                                   // [U6 orig] 0x15748: b6df = 0 first (plan 109i-42 §195)
    if(!shadow || view_ds.empty()) return -1;
    if(cmd_on || !txns.empty()) { stop("spell target: inside another operation"); return -1; }
    Game *game = Game::get_game();
    uint16 cx, cy;
    game->get_map_window()->u6_effect_centre(cx, cy);
    const int col = x - ((int)cx - 5), row = y - ((int)cy - 5);
    if(z != m->level || col < 0 || col > 10 || row < 0 || row > 10)
    {
        if(!quiet && getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST spell target %d,%d,%d: outside the 11x11 cursor area of %d,%d,%d - nuvie's lookup\n", x, y, z, cx, cy, m->level);
        return -1;
    }
    const uint8 e = view_ds[(uint16)(0xE567 + row * 11 + col)];
    const int16_t w = (int16_t)U6Layer::rw(&view_ds[0], (uint16)(0xD7F5 + row * 0x16 + col * 2));
    int r = -1;
    if(e != 0 || w >= 0x200)
    {
        r = combat_obj_at((uint16)x, (uint16)y, game->get_player()->get_actor(), ok, true);
        if(!ok) return -1;
    }
    else
    {
        ok = true;
        if(dark) *dark = (w == 0xFF || w == 0x1BC) ? 1 : 0;   // [U6 orig] 0x157FD-0x15814: a black view tile (plan 109i-42 §195)
    }
    if(kind < 0 && r >= 0x100)
    {
        bool rok = false;
        int o = combat_resolve(r, rok);
        if(!rok) { ok = false; return -1; }
        if(o != r)
            { stop("spell target: an object spell on a record 0x2D04C turns into another (a body's owner) - unsupported"); ok = false; return -1; }
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, quiet ? "U6OBJLIST pick record %d,%d: e %d w %x record %d\n" : "U6OBJLIST spell target %d,%d: e %d w %x record %d\n", x, y, e, (uint16)w, r);
    return r;
}

/* [U6 orig] plan 109i-42 §246: the commands' B6B3 changes after the pick - read only on the model.
 *   Get 0x30F85:18-23: (r < 0x100 && B6AF != -1) || Ignore(r) -> r = 0x2FFA9(r)
 *   Use 0x35809:14-28: r = 0x2D04C(r); (r < 0x100 && B6AF != -1 && type not 1AE / 1AF / 1AC && !aboard) || Ignore(r) ->
 *                      r = 0x2FFA9(r); r != -1 -> r = 0x2D04C(r)
 *   Look 0x302F7:32-85: B6DF or r == -1 or flags & 2: none; r < 0x100 || type 1AE -> 0x2D04C; not an actor (types 18D-18F
 *                      or r < 0x100): tile 0x4DC -> the first record at (B6AF, B6B1 - 1), 0x4DD -> (B6AF - 1, B6B1)
 * 0x2FFA9(r): the first record on r's square that is not r, not Ignore and not an actor (2FFA9:9-18). A negative r read as
 * a record (the original reads 6828[-3]) is not said: ok false. */
int U6ObjListBridge::pick_transform(char cmd, int r, int b6af, int b6b1, bool aboard, bool dark, bool &ok)
{
    ok = false;
    if(!shadow || tf.size() < 0x1C00 || basetile.size() < 0x400) return r;
    auto valid = [&](int q) { return q >= 0 && q < U6ObjList::N && m->objw[q] != 0; };
    auto ignore = [&](int q) {
        int t = basetile[m->objw[q] & 0x3FF] + (m->objw[q] >> 10);
        return t >= 0 && t < 0x800 && (tf[0x1400 + t] & 0x10) != 0;
    };
    auto under = [&](int q) {
        int c = m->first_at(m->level, m->Y(q), m->X(q), m->tf2tab, m->bttab);
        while(c >= 0 && (c == q || ignore(c) || c < 0x100))
            c = m->next_at();
        return c;
    };
    // [U6 orig] plan 109 §513 W6-1b-6a-2c-4: 0x2D04C only reads the record's word - a contained record (a latched Use's
    // stale B6B3) is resolved without nuvie's map binding test
    auto resolve = [&](int q, bool &rok) { rok = true; if(q < 0) return q;
        return combat_resolve(q, rok, !(q < U6ObjList::N && (m->flags[q] & 0x18) != 0)); };
    bool rok = true;
    if(cmd == 'G')
    {
        if(r == -1 && b6af != -1)
        {
            // [U6 orig] plan 109 §513 W6-1b-6a-2c-1: 0x2FFA9(-1) reads pos[-1] = ds:6825..6827 - the high byte of the offset
            // and the segment of the basetile far pointer ds:6824 (set once by main 0x1190E: 10cb_0001(0x800, &6824)).
            // Reference environment (user decision 2026-11-22; runtime/dumps/dbx_objlist2 DS_*.BIN): 4B1E:0000 -> bytes
            // 00 1E 4B -> x 512, y 711 (z not read: the current level 404AA); the first record there passing under's filter
            int c = m->first_at(m->level, 711, 512, m->tf2tab, m->bttab);
            while(c >= 0 && (ignore(c) || c < 0x100))
                c = m->next_at();
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST get: 0x2FFA9(-1) alias square 512,711 level %d -> %d\n", (int)m->level, c);
            ok = true;
            return c;
        }
        if(r < 0x100 && b6af != -1)
            { if(!valid(r)) return r; r = under(r); }
        else if(valid(r) && ignore(r))
            r = under(r);
        else if(r >= 0 && !valid(r))
            return r;
    }
    else if(cmd == 'U')
    {
        if(r == -1 && b6af != -1 && !aboard)
        {
            // [U6 orig] plan 109 §513 W6-1b-6a-2c-4: 35809.c 14-23 - 0x2D04C(-1) = -1, 3548[-1] = ds:3546's type 0xA9 is none of
            // 1AE / 1AF / 1AC -> 0x2FFA9(-1): pos[-1]'s alias square (reference environment 512,711, as 'G'), then 0x2D04C again
            int c = m->first_at(m->level, 711, 512, m->tf2tab, m->bttab);
            while(c >= 0 && (ignore(c) || c < 0x100))
                c = m->next_at();
            if(getenv("U6_OBJLIST_TRACE"))
                fprintf(stderr, "U6OBJLIST use: 0x2FFA9(-1) alias square 512,711 level %d -> %d\n", (int)m->level, c);
            if(c >= 0) { c = resolve(c, rok); if(!rok) return c; }
            ok = true;
            return c;
        }
        if(r < 0) { if(b6af != -1) return r; ok = true; return r; }   // 0x2D04C(-1) = -1, then 3548[-1] read: not said
        if(!valid(r)) return r;
        r = resolve(r, rok); if(!rok || !valid(r)) return r;
        int t = m->objw[r] & 0x3FF;
        if((r < 0x100 && b6af != -1 && t != 0x1AE && t != 0x1AF && t != 0x1AC && !aboard) || ignore(r))
            r = under(r);
        if(r != -1) { r = resolve(r, rok); if(!rok) return r; }
    }
    else if(cmd == 'L')
    {
        if(dark || r == -1) { ok = true; return r; }
        if(!valid(r)) return r;
        if(m->flags[r] & 2) { ok = true; return r; }
        int t = m->objw[r] & 0x3FF;
        if(r < 0x100 || t == 0x1AE) { r = resolve(r, rok); if(!rok || !valid(r)) return r; }
        if(!(t == 0x18D || t == 0x18E || t == 0x18F || r < 0x100))
        {
            int tile = basetile[m->objw[r] & 0x3FF] + (m->objw[r] >> 10);
            if(tile == 0x4DC) r = m->first_at(m->level, b6b1 - 1, b6af, m->tf2tab, m->bttab);
            else if(tile == 0x4DD) r = m->first_at(m->level, b6b1, b6af - 1, m->tf2tab, m->bttab);
        }
    }
    else
        return r;
    ok = true;
    return r;
}

int U6ObjListBridge::combat_resolve(int r,bool &ok,bool bind)
{
    ok=false;
    if(!shadow) return -1;
    if(r<0) { ok=true;return -1; }
    // [U6 orig] plan 109i-42 §255: bind false (0x2D13D:130 on the B6B3 mirror, any stale value) - 0x2D04C only reads the
    // record's word: a free record (word 0, type 0) is itself; nothing is stopped, nuvie's objects are not compared
    if(!bind && r<U6ObjList::N && m->objw[r]==0) { ok=true;return r; }
    if(!bind && r>=U6ObjList::N) return -1;                                  // past the tables: the caller keeps its value
    if(r>=U6ObjList::N || m->objw[r]==0) { stop("combat target resolve: no such record");return -1; }
    const int t=m->objw[r]&0x3FF;
    int res=r;
    if(t>=0x1AA || t==0x19B || t==0x19C || t==0x19D) {
        if(r>=0x100) {
            if(t==0x19D) { const int h=m->qty[r]&0xFF;if((m->objw[h]&0x3FF)==0x19D) res=h; }
            else res=rear_other_part_in(*m,r);
        }
    }
    else if(t==0x1A9) {
        static const int dx[8]={0,1,1,1,0,-1,-1,-1},dy[8]={-1,-1,0,1,1,1,0,-1};   // ds:1A2 / ds:1AA (game.exe 0x30E12)
        const int k=(m->objw[r]>>12)&0xF;
        if(k>=8) { stop("combat target resolve: a hydra body's frame is past the 8-entry table");return -1; }
        int count=0;
        for(int c=m->first_at(m->level,(m->Y(r)-dy[k])&0xFFFF,(m->X(r)-dx[k])&0xFFFF,m->tf2tab,m->bttab);c>=0;c=m->next_at()) {
            if(++count>U6ObjList::N) { stop("combat target resolve: the square's list does not end");return -1; }
            if(c<0x100 && (m->objw[c]&0x3FF)==0x176) { res=c;break; }
        }
    }
    if(!bind) { ok=!model_broken();return ok ? res : -1; }
    bool bound=false;
    if(res<0x100) {
        Actor *o=Game::get_game()->get_actor_manager()->get_actor((uint8)res);
        bound=o && u6_objw_actor(o)==m->objw[res] && o->get_x()==m->X(res) && o->get_y()==m->Y(res) && o->get_z()==m->Z(res);
    } else {
        Obj *o=record_obj(res);
        bound=o && obj_record(o)==res && !destroyed_bound.count(o) && o->is_on_map()
            && u6_objw(o)==m->objw[res] && o->x==m->X(res) && o->y==m->Y(res) && o->z==m->Z(res);
    }
    if(!bound || model_broken()) { stop("combat target resolve: the owner record's binding differs");return -1; }
    ok=true;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST combat resolve: record %d -> %d\n",r,res);
    return res;
}

/* [U6 orig] 0x2C2E5's vine branch (2C2E5:24-35, plan 109i-42 §138): for a record > 0xFF of type 0x16E, q = its quality
 * byte; HP[q] (ds:66E4) = 0, status[q] (ds:9FAB) |= 0x10, flags[q] (ds:A0AB) &= 0xFD, worktype[q] (ds:3544) = 0, then
 * "Tangle vine killed!\n" (3D32:208), 033B = 1 (not modelled), result 0 (no experience). No corpse, no deletion, no hit
 * animation: the vine stays where it is, dead (drawn, blocking, skipped by the turn / target searches). The trail stays.
 * The caller has already passed 0x2C2F0's signed test. Nuvie's exception: q == 0 (a trail an older nuvie made, the
 * original never makes one) only prints - the original would write actor 0, nuvie's vehicle slot. */
bool U6ObjListBridge::vine_damage(Obj *trail)
{
    if(!trail || trail->obj_n!=0x16E) return false;
    const bool was=shadow;const unsigned gen=model_generation;
    if(effects_frame_refused()) { effects_note_refused();return false; }
    if(shadow) {
        const int r=obj_record(trail);
        if(cmd_on || !txns.empty()) { stop("vine damage: inside another operation");effects_note_refused();return false; }
        if(r<0x100 || record_obj(r)!=trail || (m->objw[r]&0x3FF)!=0x16E || ((m->qty[r]>>8)&0xFF)!=trail->quality)
            { stop("vine damage: the trail's record differs");effects_note_refused();return false; }
    }
    const int q=trail->quality;
    Actor *a=q ? Game::get_game()->get_actor_manager()->get_actor((uint8)q) : NULL;
    if(a) {
        a->set_hp(0);
        a->u6_set_status_byte(a->u6_status_byte()|ACTOR_STATUS_DEAD);
        a->set_invisible(false);        // flags &= 0xFD; nuvie draws by visible_flag, and the vine stays on the map
        a->u6_set_worktype_byte(0);
        if(shadow) { m->astat[q]|=0x10;m->flags[q]&=0xFD; }
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr,"U6OBJLIST vine damage: actor %d killed in place active %d\n",q,(int)shadow);
    }
    Game::get_game()->get_scroll()->display_string("Tangle vine killed!\n");
    if(gen!=model_generation || (was && !shadow) || effects_frame_refused()) { effects_note_refused();return false; }
    return true;
}

void U6ObjListBridge::ambient_config()
{
    if(sound_config_loaded) return;
    sound_config_loaded=true;
    std::string path;
    config_get_path(Game::get_game()->get_config(),"config.u6",path);
    NuvieIOFileRead file;
    if(file.open(path)) {
        uint8 buf[6]={0};
        uint32 n=std::min((uint32)6,file.get_size());
        if(n && file.readToBuf(buf,n)) U6Ambient::config(sound_state,buf,n);
    }
    // [U6 orig] plan 109 S6-0: the shipped start ultima6 -> u.exe -> game.exe: u.exe appends '$' for Tandy (its video
    // mode 9 = index 2, u.exe 0x6E66 / 0x1E35..0x1E9D) - nuvie plays as that start
    if(sound_state.video==2) sound_state.dollar=1;
}

void U6ObjListBridge::ambient_turn()
{
    if(!shadow) return;
    GameClock *clock=Game::get_game()->get_clock();
    uint8 flag=clock->get_u6_hour_flag();
    U6Ambient::turn(sound_state,clock->get_hour(),flag);
    clock->set_u6_hour_flag(flag);
}

bool U6ObjListBridge::ambient_bell()
{
    if(!shadow) return false;
    GameClock *clock=Game::get_game()->get_clock();
    uint8 flag=clock->get_u6_hour_flag();
    bool start=U6Ambient::bell(sound_state,clock->get_hour(),flag);
    clock->set_u6_hour_flag(flag);
    if(start && basetile.size()>0xEC) Game::get_game()->get_tile_manager()->u6_set_anim_flag(1,basetile[0xEC]);
    return true; // active model owns this WT98 even if the flag was zero
}

void U6ObjListBridge::selftest_ambient(uint16 limit, uint16 driver, uint8 clock, uint8 bell, uint8 previous)
{
    if(!getenv("U6_SELFTEST")) return;
    ambient_config();
    sound_state.limit=limit; sound_state.driver=driver; sound_state.clock_strikes=clock;
    sound_state.bell_strikes=bell; sound_state.previous_hour=previous;
}

/* [U6 orig] plan 109 §513 E1: the ambient-sound list as the original lays it out - ECA2[4] the types, ECAA the count, ECAC[4] the
 * distances (3725B / 37345, little-endian words) - for the out-of-range byte write ds:E6F9 + N (N 0x5A9..0x5BA, off = N - 0x5A9).
 * The written list is what 37345 plays until the next render rebuilds it (3733E + 3725B); a distance >= 0x100 plays with the
 * original's 16-bit forms (E1b), a count past 4 plays when every RNG outcome ends inside the list (E2a) or the dirty rect holds no type (E2c-a), else a
 * named stop */
int U6ObjListBridge::ambient_list_byte(int off, int v)
{
    if(off < 0 || off > 17) return -1;
    U6Render::List &l = render_state.list;
    uint16_t *w = off < 8 ? &l.type[off >> 1] : off < 10 ? &l.count : &l.distance[(off - 10) >> 1];
    const int sh = (off & 1) ? 8 : 0;
    if(v >= 0) *w = (uint16_t)((*w & ~(0xFF << sh)) | ((v & 0xFF) << sh));
    return (*w >> sh) & 0xFF;
}

/* [U6 orig] plan 109 §513 R1: Ready / Unready's byte E6F9 + N (the gate u6_e6f9_n_modelled) into the words 37345 reads past the
 * list (E2: type[i] = ECA2 + 2i, distance[i] = ECAC + 2i): the dirty rect ECBC..ECC3 (N 0x5C3..0x5CA), the past distance words
 * ECC8..ECCD (N 0x5CF..0x5D4), ECB8's high byte 1 (N 0x5C0) and EDF8's high byte (N 0x700) -> unknown; the other accepted N
 * (ECA0, ECB4, ECB8's low byte / high byte 0, the atexit table, SEARCHPATH's buffers, EDF8's low byte) never make a type word
 * and have no reader in play (plan_r1_runtime_noeffect.md) */
void U6ObjListBridge::ambient_past_byte(int n, uint8 v)
{
    if(n >= 0x5C3 && n <= 0x5CA) U6DirtyRect::write_byte(n - 0x5C3, v);
    else if(n >= 0x5CF && n <= 0x5D4)
    {
        uint16_t &w = U6Ambient::past_distance()[1 + ((n - 0x5CF) >> 1)];
        w = ((n - 0x5CF) & 1) ? (uint16_t)((w & 0x00FF) | (v << 8)) : (uint16_t)((w & 0xFF00) | v);
    }
    else if(n >= 0x5D5 && n <= 0x6FE) U6PastDS::write((uint16)(0xE6F9 + n), v); // (PB-4b-5c-5d-3a: read by Enchant's EBB6[record])
    else if(n == 0x5C0 && v) U6Ambient::past_unknown() |= 1;
    else if(n == 0x700) U6Ambient::past_unknown() |= 2;
    if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST past byte N %d v %d unknown %d\n", n, v, U6Ambient::past_unknown());
}

bool U6ObjListBridge::effect_sound()
{
    if(!ambient_ready()) return false;
    if(render_state.list.count>0x104 || !U6Ambient::valid_tune(render_state) || basetile.size()<=0xEC)
        { stop("ambient: unsupported list/tune/table before RNG"); return false; }
    // [U6 orig] plan 109 §513 E1b: no distance bound - 37345's handlers compute in 16 bits and the port's event / random
    // arguments are uint16 the same way (a distance >= 0x100 from the out-of-range byte write included); U6AmbientPcm follows
    // 3BA34's signed length and 3B8AA's 0 = 65536 count
    ambient_config();
    const uint8 time_stop=Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_U6_TIME_STOP);
    // [U6 orig] plan 109 §513 E2a: a count 0x100..0x104 (ECAB written 1) - played when every RNG outcome ends inside the list
    // (U6Ambient::ends_in_list, after the driver config it reads); else 37345 reads past it (the dirty rect E2c, the driver
    // table / heap E2b): a named stop before RNG
    // E2c: entries 4..count-1 are ECAA.. (E2): only 13..16, the dirty rect ECBC..ECC2 (U6DirtyRect.h), can hold a type in
    // the reference environment (E2b: ECC4 0x52, the heap / env words of the dosbox-x data-segment dumps); its BSS / reset
    // words 0 / A8 / 7 are none, nor are drawn words without 9F / A4 (E2c-b1), so then 37345 scans entries 4..count-1
    // without an event; a 9F / A4 among the entries the loop reaches (13 + i < count) plays with its distance word (E2c-b2,
    // sound()'s `past`); words not modelled: stop. Entry 4 is the count word ECAA itself (0x3736D, i = 4): the writes
    // store 0 / 1 and List::add stops at 4, so the counts are 0..4 / 0x100..0x104, none a type - refused otherwise
    uint16 past_words[4];
    const uint16 *past=NULL;
    if(render_state.list.count>4 && !U6Ambient::ends_in_list(sound_state,render_state,idle_counter,time_stop))
    {
        if(U6Ambient::is_type(render_state.list.count))
            { stop("ambient E2: the count word (entry 4) is a sound type before RNG"); return false; }
        // plan 109 §513 R1: a past word written to a value nuvie does not know, among the entries the loop reaches
        if((U6Ambient::past_unknown() & 1) && render_state.list.count>11)
            { stop("ambient E2: ECB8's high byte written 1 (entry 11: a driver offset | 0x100) before RNG"); return false; }
        if((U6Ambient::past_unknown() & 2) && render_state.list.count>171)
            { stop("ambient E2: EDF8's high byte written (entry 171: strtok's pointer) before RNG"); return false; }
        if(render_state.list.count>13) {
            if(!U6DirtyRect::words(past_words))
                { stop("ambient E2: the dirty rect (E2c) holds drawn pixels / stack residue before RNG"); return false; }
            past=past_words;
        }
    }
    AmbientHost host(sound_events,sound_wait_mark,sound_samples,sound_complete,ambient_failure);
    U6Ambient::sound(sound_state,render_state,idle_counter,time_stop,basetile[0xEC],host,past);
    if(getenv("U6_AMBIENT_TRACE"))
        fprintf(stderr,"U6AMBIENT done tick=%u position=%u clock=%u bell=%u samples=%u complete=%u\n",
                idle_counter,render_state.position,sound_state.clock_strikes,sound_state.bell_strikes,
                sound_samples,(unsigned)sound_complete);
    return true; // physical output failure never repeats logical RNG or invokes native fallback
}

void U6ObjListBridge::selftest_render_state(uint16 selection, uint16 musician, uint8 position, uint8 song)
{
    if(!getenv("U6_SELFTEST")) return;
    render_state.selection=selection; render_state.musician=musician;
    render_state.position=position; render_state.song=song;
}

bool U6ObjListBridge::selftest_render_binding(Obj *o, bool bound)
{
    if(!getenv("U6_SELFTEST")) return false;
    int r=obj_record(o);
    if(r<0x100 || r>=U6ObjList::N || (bound ? rec_obj[r]!=NULL : rec_obj[r]!=o)) return false;
    rec_obj[r]=bound ? o : NULL;
    return true;
}

/* [U6 orig] plan 109i-29c: the load's end - 0x14ED7's unconditional 0x18F86 after the update, then the start / reload
 * 0x13305(0) (0x11F64 / 0x14A5E), whose light part is skipped while time is stopped (2C6A > 0 turns). Its zero-turn
 * actor loop is reduced to "a party member has a readied lit torch with fuel" (the original rolls 0x3B8F9 for each and
 * deletes one without fuel on a nonzero roll - not made). False: the frame was refused. */
bool U6ObjListBridge::view_load()
{
    if(!shadow || view_ds.empty() || cmd_on || !txns.empty())
        return shadow;
    if(!effect_render(true))
        return false;
    if(Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_U6_TIME_STOP) != 0)
        return true;
    return view_light_turn(party_lit_torch());
}

/* view_load's reduced 0x13305 actor loop: a party member has a readied lit torch with fuel */
bool U6ObjListBridge::party_lit_torch()
{
    Party *party = Game::get_game()->get_party();
    bool torch = false;
    // [U6 orig] 0x13305 walks the members' direct records (13305_FUN_11fb_1355.c:59-65), not the slot cache: a readied
    // torch without a slot counts too (plan 109i-42 §153)
    for(int p = 0; p < party->get_party_size() && !torch; p++)
    {
        Actor *a = party->get_actor(p);
        U6LList *inv = a ? a->get_inventory_list() : NULL;
        for(U6Link *k = inv ? inv->start() : NULL; k && !torch; k = k->next)
        {
            Obj *o = (Obj *)k->data;
            if(o->is_readied() && o->obj_n == 0x5A && o->frame_n == 1 && (o->qty & 0xFF) > 0)
                torch = true;
        }
    }
    return torch;
}

/* [U6 orig] plan 109i-30: 0x1EE03(a) on the committed view image (the last 0x18F86 / 0x1CB82's E567 / D7F5) with the
 * query-time inputs: aboard = 2C54 == 8E50 (the party in a vehicle, as the roster's 2C54 above), the actor's status
 * byte (the live value effect_render copies into the model), its model position fields and the current centre
 * (2C56 / 2C58: u6_effect_centre, as effect_render). -1 without the shadow or a view image: the caller's fallback.
 * U6_SELFTEST + U6_AVAIL_LOG=<file> appends each query for tools/compare/u6_avail_check.py. */
int U6ObjListBridge::view_available(uint8 a, const char *site)
{
    if(!shadow || view_ds.empty())
        return -1;
    Game *game = Game::get_game();
    Actor *o = game->get_actor_manager()->get_actor(a);
    uint8 st = o ? o->u6_status_byte() : m->astat[a];
    uint16 cx, cy;
    game->get_map_window()->u6_effect_centre(cx, cy);
    bool aboard = game->get_player()->u6_aboard(); // plan 109 S15b-2b: 0x1EE0E's 2C54 == 8E50 (the runtime alias too)
    bool r = U6View::available(aboard, st, (uint16)m->X(a), (uint16)m->Y(a), cx, cy, &view_ds[0]);
    const char *log = getenv("U6_AVAIL_LOG");
    if(log && getenv("U6_SELFTEST"))
    {
        FILE *f = fopen(log, "a");
        if(f)
        {
            fprintf(f, "%s %d %d %d %d %d %d %d %d %d ", site, a, aboard ? 1 : 0, st, m->pos[3 * a], m->pos[3 * a + 1],
                    m->pos[3 * a + 2], cx, cy, r ? 1 : 0);
            for(int i = 0; i < 121; i++) fprintf(f, "%02x", view_ds[0xE567 + i]);
            fputc(' ', f);
            for(int i = 0; i < 242; i++) fprintf(f, "%02x", view_ds[0xD7F5 + i]);
            fputc('\n', f);
            fclose(f);
        }
    }
    return r ? 1 : 0;
}

/* [U6 orig] plan 109i-29b: the turn's light level (0x13959..0x13A05) from the clock, the current level, the eclipse
 * (timer 15) and light spell (timer 0) timers and the lit torch the actor loop kept; when it differs from the old
 * value the original calls 0x18F86 straight away (0x13A0E, outside the effects dispatcher). */
bool U6ObjListBridge::view_light_turn(bool torch)
{
    if(!shadow || view_ds.empty())
        return true;
    GameClock *c = Game::get_game()->get_clock();
    uint8 l = U6View::light_level(c->get_minute(), c->get_hour(), c->get_day(), c->get_month(), (uint16)m->level,
                                  (uint8)c->get_timer(GAMECLOCK_TIMER_U6_ECLIPSE), (uint8)c->get_timer(GAMECLOCK_TIMER_U6_LIGHT), torch);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST light level: %d -> %d (torch %d)\n", (int)(sint8)view_light, (int)(sint8)l, (int)torch);
    if(l == view_light)
        return true;
    view_light = l;
    if(cmd_on || !txns.empty())
        { stop("light level: changed inside another operation (its 0x18F86 is not translated there)"); return false; }
    return effect_render(true);
}

/* [U6 orig] plan 109i-29a: the view caches' DS image (process lifetime, made once) - the original's constant tables
 * 05EA (distance), 062C / 0634 / 063C (the neighbour walk), 0644 (wall edges) as game.exe has them (checked by
 * tools/compare/u6_view_consts_check.py), the far pointers 6824 / B3EB / 8C46 / B3EF to basetile and tileflag 1 / 2 / 3
 * (each in a segment of its own, offset 0), 05E4 / 05E6 as 0x18146 leaves them at the start position. */
void U6ObjListBridge::view_init()
{
    if(!view_ds.empty() || tf.size() < 0x1C00 || bt_raw.size() < 0x800)
        return;
    static const uint8 d5ea[64] = { 0,1,2,3,4,5,6,7, 1,1,2,3,4,5,6,7, 2,2,3,4,5,6,6,7, 3,3,4,4,5,6,7,8,
                                    4,4,5,5,6,7,7,8, 5,5,6,6,7,7,8,9, 6,6,6,7,7,8,8,9, 7,7,7,8,8,9,9,10 };
    static const uint8 d62c[24] = { 0x00,0x01,0x00,0x00,0xFF,0xFF,0x00,0x00, 0xFF,0x00,0x01,0x01,0x00,0x00,0xFF,0xFF,
                                    0xD8,0x01,0x28,0x28,0xFF,0xFF,0xD8,0xD8 };
    static const uint8 d644[16] = { 0x00,0x00,0x01,0x0A,0x00,0x00,0x02,0x02,0x01,0x05,0x01,0x01,0x0B,0x00,0x02,0x02 };
    view_ds.assign(0x10000, 0);
    view_far.assign(0x40000, 0);
    memcpy(&view_ds[0x5EA], d5ea, 64);
    memcpy(&view_ds[0x62C], d62c, 24);
    memcpy(&view_ds[0x644], d644, 16);
    memcpy(&view_far[0x00000], &bt_raw[0], 0x800);                // paragraph 0x1000: basetile
    memcpy(&view_far[0x10000], &tf[0x0000], 0x800);               // 0x2000: tileflag1
    memcpy(&view_far[0x20000], &tf[0x0800], 0x800);               // 0x3000: tileflag2
    memcpy(&view_far[0x30000], &tf[0x1400], 0x800);               // 0x4000: tileflag3
    static const uint16 ptr[4] = { 0x6824, 0xB3EB, 0x8C46, 0xB3EF };
    for(int i = 0; i < 4; i++)
        { U6Layer::ww(&view_ds[0], ptr[i], 0); U6Layer::ww(&view_ds[0], (uint16)(ptr[i] + 2), (uint16)(0x1000 * (i + 1))); }
    U6Layer::ww(&view_ds[0], 0x5E4, 11); U6Layer::ww(&view_ds[0], 0x5E6, 11);
}

/* plan 109i-29a self-test (U6_SELFTEST and U6_VIEW_DUMP=<prefix>): the view image with the model's object-list
 * bytes at their DS addresses (objw 3548, pos 6828, astat 9FAB, flags A0AB, chain BDDA, cell index D8E7, window /
 * iterator globals, renderer state) and the movement flags, for tools/compare/u6_view_live_check.py */
void U6ObjListBridge::view_dump(const char *suffix, const std::vector<uint8> &img, const U6ObjList::Mem &mm, const uint8 *mf,
                                 const char *env, int n)
{
    const char *pre = getenv(env);
    if(!getenv("U6_SELFTEST") || !pre || img.size() != 0x10000)
        return;
    std::vector<uint8> d(img);
    uint8 *p = &d[0];
    for(int r = 0; r < U6ObjList::N; r++)
    {
        U6Layer::ww(p, (uint16)(0x3548 + 2 * r), mm.objw[r]);
        U6Layer::ww(p, (uint16)(0xBDDA + 2 * r), (uint16)mm.nxt[r]);
        p[(uint16)(0x6828 + 3 * r)] = mm.pos[3 * r]; p[(uint16)(0x6829 + 3 * r)] = mm.pos[3 * r + 1]; p[(uint16)(0x682A + 3 * r)] = mm.pos[3 * r + 2];
        p[(uint16)(0xA0AB + r)] = mm.flags[r];
    }
    for(int i = 0; i < 0x100; i++) p[0x9FAB + i] = mm.astat[i];
    for(int i = 0; i < 1600; i++) U6Layer::ww(p, (uint16)(0xD8E7 + 2 * i), (uint16)mm.cache[i]);
    U6Layer::ww(p, 0xBBC8, (uint16)mm.bbc8); U6Layer::ww(p, 0xBBCA, (uint16)mm.bbca);
    U6Layer::ww(p, 0x05CA, (uint16)mm.coord_mask); U6Layer::ww(p, 0x2C5A, (uint16)mm.level);
    U6Layer::ww(p, 0x0658, (uint16)mm.dat0658); U6Layer::ww(p, 0x06F4, (uint16)mm.it_cur); U6Layer::ww(p, 0x06F6, (uint16)mm.it_second);
    p[0x06F8] = mm.it_key & 0xFF; p[0x06F9] = (mm.it_key >> 8) & 0xFF; p[0x06FA] = (mm.it_key >> 16) & 0xFF;
    U6Layer::ww(p, 0x0703, (uint16)mm.a_cur); U6Layer::ww(p, 0x0705, (uint16)mm.a_stop);
    for(int i = 0; i < 4; i++) U6Layer::ww(p, (uint16)(0xBDCE + 2 * i), (uint16)mm.a_box[i]);
    U6Layer::ww(p, 0xBDD8, (uint16)mm.bdd8);
    U6Layer::ww(p, 0x0342, render_state.selection); U6Layer::ww(p, 0x0654, render_state.musician);
    p[0x28BA] = render_state.position; p[0x28BB] = render_state.song;
    U6Layer::ww(p, 0xECAA, render_state.list.count);
    for(int i = 0; i < 4; i++) { U6Layer::ww(p, (uint16)(0xECA2 + 2 * i), render_state.list.type[i]); U6Layer::ww(p, (uint16)(0xECAC + 2 * i), render_state.list.distance[i]); }
    char name[512];
    snprintf(name, sizeof(name), "%s-%d.%s", pre, n, suffix);
    FILE *f = fopen(name, "wb");
    if(!f) return;
    fwrite(p, 1, 0x10000, f);
    if(mf) fwrite(mf, 1, 0x100, f);
    fclose(f);
}

// U6_VIEW_DUMP_MAX (plan 109i-32): more dumps than the default for a long special view
int U6ObjListBridge::view_dump_max(int dflt)
{
    const char *e = getenv("U6_VIEW_DUMP_MAX");
    return e ? atoi(e) : dflt;
}

uint8_t *U6ObjListBridge::view_seg(void *ctx, uint16_t para)
{
    U6ObjListBridge *b = (U6ObjListBridge *)ctx;
    static uint8_t empty[0x10000];
    if(para >= 0x1000 && para <= 0x4000 && (para & 0xFFF) == 0)
        return &b->view_far[(size_t)(para / 0x1000 - 1) * 0x10000];
    return empty;
}

bool U6ObjListBridge::effect_render(bool full)
{
    if(!shadow || cmd_on || !txns.empty()) return false;
    const unsigned gen=model_generation;
    sync_payload();
    if(!shadow || gen!=model_generation) return false;
    ActorManager *am=Game::get_game()->get_actor_manager();
    std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
    uint8 mf[0x100];
    for(int a=0; a<0x100; ++a)
    {
        Actor *o=am->get_actor((uint8)a);
        mf[a]=o ? o->get_movement_flags() : 0;
        // Original object flags of map records remain authoritative; refresh live actor payload only.
        if(o && o->get_obj_n() && trial->objw[a] && !u6ol_dead_proxy(*trial,a,o))
        {
            trial->astat[a]=o->u6_status_byte();
            // (plan 109 §393: an F4c-1 A record's flags byte is the block object's, not the hidden member's)
            if(!f4c_contained.count(a))
            trial->flags[a]=(trial->flags[a]&0x18)|(o->u6_obj_flags_byte()&~0x18);
        }
    }
    uint16 cx,cy;
    Game::get_game()->get_map_window()->u6_effect_centre(cx,cy);
    U6Render::State next=render_state;
    U6Render::Scan out;
    std::vector<uint8> vtrial;
    if(view_ds.empty())
        out=U6Render::scan(*trial,next,mf,cx,cy);
    else
    {
        // [U6 orig] plan 109i-29a: the whole pass on the view image - 0x18F86 (full) or 0x1CB82 - with this pass's inputs:
        // the centre, 05E8 (0 but for the special views, plan 109i-31), the light level, the infravision timer byte and
        // the terrain of the model's window
        vtrial=view_ds;
        uint8 *v=&vtrial[0];
        U6Layer::ww(v,0x2C56,cx); U6Layer::ww(v,0x2C58,cy); U6Layer::ww(v,0x5E8,view_special);
        v[0x2C55]=view_light;
        v[0x2C5D]=(uint8)Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_U6_INFRAVISION);
        memcpy(v+0x8E51,trial->terrain.tiles,sizeof(trial->terrain.tiles));
        U6Layer::ww(v,0x5E4,trial->terrain.offset_x); U6Layer::ww(v,0x5E6,trial->terrain.offset_y);
        U6Layer::Mem lm={v,view_seg,this};
        if(full && view_dumps < view_dump_max(6)) view_dump("pre",vtrial,*trial,mf,"U6_VIEW_DUMP",view_dumps);
        if(!full && view_special && view_rdumps < view_dump_max(4)) view_dump("pre",vtrial,*trial,mf,"U6_VIEW_DUMP_RENDER",view_rdumps);
        RenderHost none;
        out=full ? U6View::frame(*trial,next,mf,none,lm,false) : U6View::render(*trial,next,mf,none,lm,false);
    }
    if(trial->area_hang)
        u6_hang("redraw", "0x19DCD");   // [U6 orig] plan 109 F4a-1a: the frame's area walk (18F86 -> 19E9E / 19DCD) round the cycle
    if(trial->uninit || trial->pred_fail || trial->hang || trial->ub_events)
        { stop("renderer: undefined model query"); return false; }
    for(size_t i=0; i<out.writes.size(); ++i)
    {
        int r=out.writes[i];
        bool valid=(m->objw[r]&0x3FF)==0x7B && (m->objw[r]>>10)<2 && !(m->flags[r]&0x18);
        if(r<0x100)
        {
            Actor *a=am->get_actor((uint8)r);
            valid=valid && a && u6_objw_actor(a)==m->objw[r]
                  && a->get_x()==m->X(r) && a->get_y()==m->Y(r) && a->get_z()==m->Z(r);
        }
        else
        {
            Obj *o=rec_obj[r];
            valid=valid && o && obj_record(o)==r && destroyed_bound.find(o)==destroyed_bound.end()
                  && o->is_on_map() && u6_objw(o)==m->objw[r]
                  && o->x==m->X(r) && o->y==m->Y(r) && o->z==m->Z(r);
        }
        if(!valid) { stop("renderer: 0x7B word has no matching live map binding before RNG"); return false; }
    }
    // No GUI callbacks in this prefix. Apply validated words/query/list before the original final RNG call.
    if(!shadow || gen!=model_generation) return false;
    *m=*trial;
    render_state=next;
    if(!vtrial.empty()) view_ds.swap(vtrial);
    for(size_t i=0; i<out.writes.size(); ++i)
    {
        int r=out.writes[i];
        if(r<0x100) static_cast<U6Actor *>(am->get_actor((uint8)r))->u6_take_frame(m->objw[r]>>10);
        else rec_obj[r]->frame_n=m->objw[r]>>10;
    }
    for(size_t i=0; i<out.writes.size(); ++i)
    {
        int r=out.writes[i];
        int actual=r<0x100 ? u6_objw_actor(am->get_actor((uint8)r)) : u6_objw(rec_obj[r]);
        if(actual!=m->objw[r]) { stop("renderer: applied frame differs before RNG"); return false; }
    }
    if(full && !view_ds.empty() && view_dumps < view_dump_max(6)) { view_dump("post",view_ds,*m,NULL,"U6_VIEW_DUMP",view_dumps); view_dumps++; }
    if(!full && !view_ds.empty() && U6Layer::rw(&view_ds[0],0x5E8) && view_rdumps < view_dump_max(4))
        { view_dump("post",view_ds,*m,NULL,"U6_VIEW_DUMP_RENDER",view_rdumps); view_rdumps++; }
    RenderHost host;
    U6Render::finish(render_state,out,host);
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr,"U6OBJLIST renderer: list %u musician %u song %u selection %u writes %u\n",
                (unsigned)render_state.list.count,(unsigned)render_state.musician,(unsigned)render_state.song,
                (unsigned)render_state.selection,(unsigned)out.writes.size());
    return shadow && gen==model_generation;
}

/* [U6 orig] plan 109i-42 §81: 0x39231 - the full redraw of the Avatar's death 0x2A86A (0x2A8B6) and the arrest 0x298D0
 * (0x29931): 0x391CC (the view's layer tables: ds:D7F5 11x11 words 0x00FF, ds:E5E0[i] = i + 1, ds:E567 11x11 zero), 17B0 = 0,
 * 2A48 = 1, 0x1297E(1), 0x18146 and 0x18F86. Supported when the cache origin and level are unchanged (0x181A9..0x181BE
 * skip the rebuild - its cleanup and eggs are nuvie's update's): then 0x18146 is 05E4 / 05E6, 0x131CA (the moongates,
 * mirrored by Weather's U6OL_MOONGATE transaction; its own 0x18F86 after a change is not made - as on every update) and
 * 17B0 = 1. Everything is checked before the first write; false: stopped or the shadow is off. */
bool U6ObjListBridge::full_redraw()
{
    if(!shadow)
        return false;
    if(cmd_on || !txns.empty())
        { stop("full redraw 0x39231: inside another operation"); return false; }
    if(view_ds.size() < 0x10000)
        { stop("full redraw 0x39231: no view image (0x18F86 needs it)"); return false; }
    Game *game = Game::get_game();
    uint16 cx, cy;
    game->get_map_window()->u6_effect_centre(cx, cy);
    int z = m->level;
    if(m->needs_cache_refresh(z, cy, cx, true))
        { stop("full redraw 0x39231: its 0x18146 would rebuild the cache (another origin or level) - not translated"); return false; }
    const unsigned gen = model_generation;
    uint8 *v = &view_ds[0];
    for(int row = 0; row < 11; row++)                    // 0x391CC
        for(int col = 0; col < 11; col++)
            U6Layer::ww(v, (uint16)(0xD7F5 + row * 0x16 + col * 2), 0x00FF);
    for(int i = 0; i < 0x100; i++)
        v[(uint16)(0xE5E0 + i)] = (uint8)(i + 1);
    for(int row = 0; row < 11; row++)
        for(int col = 0; col < 11; col++)
            v[(uint16)(0xE567 + row * 0xB + col)] = 0;
    m->dat17b0 = 0;                                      // 0x39235
    effect_exchange(1);                                  // 0x3923B: ds:2A48
    if(!game->get_map_window()->u6_effect_screen(1) || !shadow || gen != model_generation)   // 0x39245 0x1297E(1)
        return false;
    // 0x3924A 0x18146 with the origin unchanged
    U6Layer::ww(v, 0x5E4, (uint16)((cx - ((cx - 0x10) & 0x3F8) - 5) & 0x1F));
    U6Layer::ww(v, 0x5E6, (uint16)((cy - ((cy - 0x10) & 0x3F8) - 5) & 0x1F));
    ModelTerrainSource terrain_source(terrain_map, terrain_chunks, *m);
    m->cache_refresh(z, cy, cx, &terrain_source); // direct 18146: no additional 17F17
    if(!m->events.empty() || model_broken())
        { stop("full redraw 0x39231: the model's 0x18146 changed the list with its origin unchanged"); return false; }
    m->dat17b0 = 0;                                      // (cache_refresh wrote 0x18361's 17B0 = 1; 0x131CA comes first)
    game->get_weather()->update_moongates();             // 0x1835C 0x131CA
    if(!shadow || gen != model_generation)
        return false;
    m->dat17b0 = 1;                                      // 0x18361
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST full redraw 0x39231 at %d,%d,%d\n", cx, cy, z);
    return effect_render(true);                          // 0x3924F 0x18F86
}

// Native pause refreshes its current mapping/hour; an explicit effect/transaction freezes ambient tile work.
void U6ObjListBridge::selftest_idle_query(std::vector<uint32> &out) const
{
    if(!getenv("U6_SELFTEST") || !shadow) return;
    out.push_back(m->it_cur); out.push_back(m->it_second); out.push_back(m->dat0658); out.push_back(m->it_key);
    out.push_back(m->a_cur); out.push_back(m->a_stop);
    for(int i=0; i<4; ++i) out.push_back(m->a_box[i]);
    out.push_back(m->bdd8); out.push_back(m->it_flags2!=NULL); out.push_back(m->it_base!=NULL);
}

void U6ObjListBridge::selftest_idle_query_seed(int x, int y)
{
    if(getenv("U6_SELFTEST") && shadow) m->first_at(m->level,y,x,&tf[0x800],&basetile[0]);
}

bool U6ObjListBridge::tiles_before_idle()
{
    if(effects_frame_owned && (!shadow || effects_frame_failed)) return true;
    if(effect_depth) return true;
    if(!shadow) return false;
    if(cmd_on || !txns.empty()) return true;
    if(Game::get_game()->anims_paused()
       && !Game::get_game()->get_tile_manager()->u6_update_at_counter(idle_counter))
        stop("idle: invalid paused animation tile mapping");
    return true;
}

/* [U6 orig] 0x12023 (109i-7): persistent 0338/033E and the actual time-stop byte. The model decides with
 * nuvie's words/status/movement flags/worktypes. Body preflight uses a discarded query copy, then idle uses a fresh
 * execution copy so queries behind untaken RNG gates do not leak into the live model. Every
 * actor/body word change is checked before it is applied: no position or list change, an actor word written only by its own rule,
 * a body record written only by the rule of the actor whose body object it is (the original finds parts by square,
 * type and frame: overlapping same-type monsters stop the shadow). Then the words, movement flags and body frames
 * are put on nuvie and compared. */
bool U6ObjListBridge::idle_step(int cx, int cy)
{
    if(effect_depth && !effects_phase_depth) return true; // only authorised dispatcher phases can bypass the display freeze
    if(!shadow)
        return false;
    // the original never animates in the middle of an operation; nuvie's effect loops pump the game update inside one
    // (a move's terrain damage, a command's animation): skip this call, nuvie and the model may be between steps
    if(cmd_on || !txns.empty())
        return true;
    sync_payload();
    if(!shadow) return true;
    ActorManager *am = Game::get_game()->get_actor_manager();
    uint8 status[0x100], mf[0x100], mf0[0x100], wt[0x100];
    for(int i = 0; i < 0x100; i++)
    {
        Actor *o = am->get_actor((uint8)i);
        status[i] = o ? o->get_status_flags() : 0;
        mf[i] = o ? o->get_movement_flags() : 0;
        wt[i] = o ? o->get_worktype() : 0;
    }
    const uint8 time_stop = Game::get_game()->get_clock()->get_timer(GAMECLOCK_TIMER_U6_TIME_STOP);
    if(!time_stop && idle_enable)
    {
        std::unique_ptr<U6ObjList::Mem> probe(new U6ObjList::Mem(*m));
        U6Facing::State ps;
        uint16_t p17a3=0; uint8_t p033c=0; FaceCallbacks pcb(*probe);
        ps.ol=probe.get(); ps.tf1=&tf[0]; ps.tf2=&tf[0x800]; ps.base=&basetile[0];
        ps.move_flags=mf; ps.status=status;
        ps.f17a3=&p17a3; ps.f033c=&p033c; ps.cz=m->level; ps.cb=&pcb; ps.uninit=0;
        U6Facing::Facing pf(ps);
        // plan 109i-42 §70: the idle's 0x19613 picks a rider's back by its square - a back nobody rides first
        if(!orphan_backs.empty())
            for(int a=1; a<0x100; ++a)
            {
                Actor *o=am->get_actor((uint8)a);
                if(o && o->get_obj_n()==OBJ_U6_HORSE_WITH_RIDER && (m->objw[a]&0x3FF)==0x1AF && m->Z(a)==m->level)
                    { rear_adopt(o, rear_other_part(a)); if(!shadow) return true; }
            }
        std::map<Obj *,int> body_owner;
        std::set<Obj *> shared_body;
        for(int a=0; a<0x100; ++a)
        {
            Actor *o=am->get_actor((uint8)a);
            std::list<Obj *> *parts=o ? o->get_surrounding_obj_list() : NULL;
            if(!parts) continue;
            for(std::list<Obj *>::iterator i=parts->begin(); i!=parts->end(); ++i)
                if(body_owner.find(*i)!=body_owner.end()) shared_body.insert(*i);
                else body_owner[*i]=a;
        }
        bool valid=true;
        for(int a=0; a<0x100 && valid; ++a)
        {
            if(!probe->objw[a] || probe->Z(a)!=m->level || (status[a]&0x16)
               || U6Idle::abs16(probe->X(a)-cx)>=6 || U6Idle::abs16(probe->Y(a)-cy)>=6) continue;
            Actor *owner=am->get_actor((uint8)a);
            if(!owner || !owner->get_obj_n()) { stop("idle preflight: an animated actor slot is empty"); return true; }
            std::vector<int> bodies;
            int t=probe->objw[a]&0x3FF;
            if(t==0x176)
            {
                for(int k=0; k<8; ++k)
                {
                    int c=probe->first_at(probe->level,(probe->Y(a)+U6ObjList::DS_1A2[8+k])&0xFFFF,
                                         (probe->X(a)+U6ObjList::DS_1A2[k])&0xFFFF,&tf[0x800],&basetile[0]);
                    while(U6Idle::s16(c)>=0)
                    {
                        if((probe->objw[c]&0x3FF)==0x1A9 && (probe->objw[c]>>12)==k) { bodies.push_back(c); break; }
                        c=probe->next_at();
                    }
                }
            }
            else if(t==0x19B)
                for(int k=0; k<8; k+=2) bodies.push_back(probe->dragon_find(probe->objw[a]>>10,k,probe->level,probe->Y(a),probe->X(a)));
            else if(t==0x15C || t==0x15D || t==0x15E || t==0x156 || t==0x166 || t==0x169 || t>=0x1AA || t==0x15F || t==0x15A)
                bodies.push_back(pf.other_part(a));
            for(size_t k=0; k<bodies.size(); ++k)
            {
                int c=bodies[k];
                if(U6Idle::s16(c)<0 || c==a) continue;
                // [U6 orig] plan 109 §421: 0x19613 does not skip actor records - a party member's record that became a map
                // object (representation B: a body part's or a map create's cut record) can be the part it finds; nuvie's
                // actor for that record stands there with the record's word
                // (both ways: the member's own record, a part's word now, runs the rule too and finds the monster's head)
                if(c<0x100 && (f4c_actors.count(c) || f4c_actors.count(a)))
                {
                    Actor *bc=am->get_actor((uint8)c);
                    if(bc && (probe->flags[c]&0x18)==0 && u6_objw_actor(bc)==probe->objw[c] && bc->get_x()==probe->X(c) && bc->get_y()==probe->Y(c) && bc->get_z()==probe->Z(c))
                        continue;
                }
                Obj *o=c>=0x100 && c<U6ObjList::N ? rec_obj[c] : NULL;
                if(!o || obj_record(o)!=c || shared_body.count(o) || body_owner.find(o)==body_owner.end()
                   || body_owner[o]!=a || !u6ol_in_list(owner->get_surrounding_obj_list(),o)
                   || u6_objw(o)!=probe->objw[c] || o->x!=probe->X(c) || o->y!=probe->Y(c) || o->z!=probe->Z(c))
                {
                    if(getenv("U6_OBJLIST_TRACE"))   // (plan 109 §421, measurement)
                    {
                        Actor *bc=c>=0 && c<0x100 ? am->get_actor((uint8)c) : NULL;
                        fprintf(stderr, "U6OBJLIST idle preflight: actor %d (word %04x) queried body record %d (flags %02x word %04x at %d,%d,%d; B %d; nuvie actor word %04x at %d,%d,%d; object %d)\n",
                                a, probe->objw[a], c, c>=0 && c<U6ObjList::N ? probe->flags[c] : 0, c>=0 && c<U6ObjList::N ? probe->objw[c] : 0, c>=0 && c<U6ObjList::N ? probe->X(c) : -1,
                                c>=0 && c<U6ObjList::N ? probe->Y(c) : -1, c>=0 && c<U6ObjList::N ? probe->Z(c) : -1, (int)(c>=0 && c<0x100 && f4c_actors.count(c)),
                                bc ? u6_objw_actor(bc) : 0, bc ? bc->get_x() : -1, bc ? bc->get_y() : -1, bc ? bc->get_z() : -1, (int)(o != NULL));
                    }
                    valid=false; break;
                }
            }
        }
        if(!valid || probe->uninit || probe->pred_fail || probe->hang || ps.uninit)
        { stop("idle preflight: a queried body is not the actor's bound body"); return true; }
    }
    const uint16 counter_before=idle_counter;
    if(!time_stop)
    {
        uint16 next=(uint16)(counter_before+1);
        if(!Game::get_game()->get_tile_manager()->u6_update_at_counter(next))
            { stop("idle: invalid animation tile mapping before RNG"); return true; }
        idle_counter=next; // original counter/tile prefix precedes every actor RNG draw
    }
    // Discard all preflight query scratch. Only queries actually taken by idle may become live state.
    std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
    memcpy(mf0, mf, sizeof(mf));
    std::vector<uint16> w0(trial->objw, trial->objw + U6ObjList::N);
    std::vector<uint8> p0(trial->pos, trial->pos + 3 * U6ObjList::N);
    uint16_t f17a3 = 0;
    uint8_t f033c = 0;
    IdleCallbacks icb(*trial);
    U6Facing::State fs;
    fs.ol = trial.get(); fs.tf1 = &tf[0]; fs.tf2 = &tf[0x800]; fs.base = &basetile[0]; fs.move_flags = mf; fs.status = status;
    fs.f17a3 = &f17a3; fs.f033c = &f033c; fs.cz = trial->level; fs.cb = &icb.fc; fs.uninit = 0;
    U6Facing::Facing face(fs);
    U6Idle::State is;
    is.ol = trial.get(); is.face = &face; is.move_flags = mf; is.status = status; is.wt = wt; is.time_stop = time_stop;
    is.d0338 = counter_before; is.d033e = idle_enable; is.cx = cx; is.cy = cy; is.cz = trial->level; is.cb = &icb; is.uninit = 0;
    size_t ev0 = trial->events.size();
    U6Idle::idle(is);
    char b[200];
    if(trial->uninit || trial->pred_fail || trial->hang || trial->ub_events || is.uninit || fs.uninit)
        { stop("idle: undefined behaviour in the model"); return true; }
    if(trial->events.size() != ev0 || memcmp(trial->pos, &p0[0], 3 * U6ObjList::N) != 0)
        { stop("idle: the model changed a position or the list"); return true; }
    std::map<int, std::set<int> > by;                    // record -> the actors whose rules wrote it
    for(size_t i = 0; i < is.writes.size(); i++)
        by[is.writes[i].r].insert(is.writes[i].by);
    for(std::map<int, std::set<int> >::iterator it = by.begin(); it != by.end(); it++)
    {
        int r = it->first;
        for(std::set<int>::iterator w = it->second.begin(); w != it->second.end(); w++)
        {
            int a = *w;
            Actor *owner = (a >= 0 && a < 0x100) ? am->get_actor((uint8)a) : NULL;
            if(r < 0x100)
            {
                Actor *o = am->get_actor((uint8)r);
                // (plan 109 §421: a member record that is a map object is written as the body part another actor's rule finds)
                if((a != r && !f4c_actors.count(r) && !f4c_actors.count(a)) || !o || o->get_obj_n() == 0)
                    { snprintf(b, sizeof(b), "idle: actor %d's word written by the rule of %d", r, a); stop(b); return true; }
            }
            else if(!owner || !rec_obj[r] || !u6ol_in_list(owner->get_surrounding_obj_list(), rec_obj[r]))
                { snprintf(b, sizeof(b), "idle: record %d (type %x) written by the rule of actor %d is not its body object", r, trial->objw[r] & 0x3FF, a); stop(b); return true; }
        }
    }
    std::vector<int> touched;
    for(int r = 0; r < U6ObjList::N; r++)
    {
        if(trial->objw[r] == w0[r])
            continue;
        if(by.find(r) == by.end() || (r >= 0x100 && rec_obj[r]->obj_n != (trial->objw[r] & 0x3FF)))
            { snprintf(b, sizeof(b), "idle: record %d changed outside the rules' writes or changed type", r); stop(b); return true; }
        touched.push_back(r);
    }
    for(int i = 0; i < 0x100; i++)
        if(mf[i] != mf0[i] && (!am->get_actor((uint8)i) || am->get_actor((uint8)i)->get_obj_n() == 0))
            { stop("idle: movement flags of an empty actor slot"); return true; }
    if(is.d0338!=idle_counter) { stop("idle: counter differs from the applied tile prefix"); return true; }
    idle_enable=is.d033e;
    *m=*trial; // validated pure word/query phase, no GUI callback has run
    for(size_t k = 0; k < touched.size(); k++)
    {
        int r = touched[k];
        if(r < 0x100 && f4c_contained.count(r))
        {
            // [U6 orig] plan 109 §384 (F4c-1 A): 0x12023 animates the record by number - a member's record a block read
            // made a contained object: the word written is that object's (its frame, a 0x181 <-> 0x187 type too), the
            // hidden member's actor keeps its own
            Obj *co = f4c_contained[r];
            co->obj_n = trial->objw[r] & 0x3FF;
            co->frame_n = trial->objw[r] >> 10;
        }
        else if(r < 0x100)
        {
            U6Actor *o = static_cast<U6Actor *>(am->get_actor((uint8)r));
            if((trial->objw[r] & 0x3FF) != o->get_obj_n())
                o->u6_set_type_keep_frame(trial->objw[r] & 0x3FF);   // [U6 orig] 0x181 <-> 0x187
            o->u6_take_frame(trial->objw[r] >> 10);
        }
        else
            rec_obj[r]->frame_n = trial->objw[r] >> 10;
    }
    for(int i = 0; i < 0x100; i++)
        if(mf[i] != mf0[i])
            static_cast<U6Actor *>(am->get_actor((uint8)i))->u6_set_move_flags(mf[i]);
    for(size_t k = 0; k < touched.size(); k++)
    {
        int r = touched[k];
        int nw = r >= 0x100 ? u6_objw(rec_obj[r]) : f4c_contained.count(r) ? u6_objw(f4c_contained[r]) : u6_objw_actor(am->get_actor((uint8)r));
        if(nw != trial->objw[r])
            { snprintf(b, sizeof(b), "idle: record %d word %x in the model, %x in nuvie", r, trial->objw[r], nw); stop(b); return true; }
    }
    for(int i = 0; i < 0x100; i++)
        if(mf[i] != mf0[i] && am->get_actor((uint8)i)->get_movement_flags() != mf[i])
            { stop("idle: movement flags differ after the idle animation"); return true; }
    if(getenv("U6_OBJLIST_TRACE") && !touched.empty())
    {
        std::string tl;                                  // (plan 109 §384: which records, their words)
        for(size_t k = 0; k < touched.size() && k < 6; k++) { char e[32]; snprintf(e, sizeof(e), " %d=%04x", touched[k], m->objw[touched[k]]); tl += e; }
        fprintf(stderr, "U6OBJLIST idle %d,%d: %d records changed%s\n", cx, cy, (int)touched.size(), tl.c_str());
    }
    verify();
    if(shadow && icb.render_requested) effect_render(); // keep idle_step's handled=true even if this phase refuses
    return true;
}

/* [U6 orig] plan 109 schedule S6a: 0x13305's hourly 0x2AED5 (0x137CA) live - the port's hourly_select on a copy of the
 * model with the original facing 0x263D4 on that copy, every write validated, then committed like idle_step: the model,
 * the store's index, raw worktypes, the changed words (actors' type / frame, body records' frames) and movement flags.
 * Status, movement points and combat targets are not written by 0x2AED5 (checked). A refusal changes nothing. */
struct SchedLiveCb : public U6Schedule::Callbacks
{
    U6Facing::Facing *face_ = 0; int bad = 0, lies = 0; std::vector<int> faced, moved;
    U6ObjList::Mem *t = 0; U6Schedule::State *st = 0; bool pass = false;
    U6ObjListBridge *br = 0; int leader = 0; bool fail = false; std::vector<int> door_changed;
    void teleport(int) { bad++; }
    void adopt(int) { bad++; }
    // S6c: the walk step's 0x25D7F (17B2 = 1, 17B4 = the step's avoid), 0x27D71 and 0x18C09, all on the copy
    int can_move(int a, int x, int y)
    {
        if(!br || !t || !st) { bad++; return 0; }
        return br->gather_can_move(*t, a, x, y, 1, st->avoid, leader, t->move_flags, &fail, 0);
    }
    void door(int a, int flag)
    {
        if(!t) { bad++; return; }
        U6Door::State ds; ds.m = t; ds.cz = t->level;
        U6Door::npc_door(ds, a, flag);
        if(ds.undefined) { bad++; return; }
        door_changed.insert(door_changed.end(), ds.changed.begin(), ds.changed.end());
    }
    int map_tile(int x, int y, int z) { return br && t ? br->terrain_tile(*t, z, y, x) : 0; }
    // S6b: 0x2868C's 0x1B26F on the copy (06E6 as the port sets it - 0 for a teleport); S6c: the walk's 06E6 = 1 step
    void relocate(int a, int x, int y, int z)
    {
        if(!pass || !t || !st) { bad++; return; }
        t->dat06e6 = st->no_damage; t->relocate(a, z & 0xFFFF, y & 0xFFFF, x & 0xFFFF); moved.push_back(a);
    }
    // S6b-2: 0x2B5A4 for a living, non-rider sleeper (adoption's wt 0x91 without a bed) on the copy - Look to DONE with at
    // most the actor's own ACT_WORD; any request or other act is refused
    void lie_down(int a) { lies++; if(!br || !t || !st || !br->sched_lie_trial(*t, *st, a)) bad_lie++; }
    int bad_lie = 0;
    void face(int a, int dir) { faced.push_back(a); if(face_) face_->face(dir, a); else bad++; }
};

int U6ObjListBridge::actor_word(Actor *a) { return u6_objw_actor(a); }

/* [U6 orig] plan 109 schedule S6c-2: the actor's current entry as the original reads it - 8C28 + (9491[a] + B421[a]) * 5:
 * byte 1 the worktype, bytes 2..4 the square (x = word & 0x3FF, y = (signed word >> 2) & 0x3FF, z = byte 4 >> 4; 0x29BDA
 * / 0x2868C). False when the bytes lie past the 0xBB8 buffer (not modelled) */
bool U6ObjListBridge::sched_entry(int a, int &x, int &y, int &z, int &w)
{
    std::vector<uint8> sb;
    if(a < 0 || a >= 0x100 || !sched_store.loaded || !bb_schedule(sb) || bb_sched.size() < 0x202) return false;
    int n = (sched_store.index[a] + (bb_sched[2 * a] | bb_sched[2 * a + 1] << 8)) & 0xFFFF, e = (n * 5) & 0xFFFF;
    if(e + 4 >= 0xBB8) return false;
    w = sb[e + 1];
    x = (sb[e + 2] | sb[e + 3] << 8) & 0x3FF;
    y = (U6Schedule::s16(sb[e + 3] | sb[e + 4] << 8) >> 2) & 0x3FF;
    z = sb[e + 4] >> 4;
    return true;
}

/* plan 109 schedule S6b-2: 0x2B5A4 inside the schedule run's copy (codex: a living sleeper - no death bit, no rider - gets
 * only DONE with zero or one ACT_WORD; RENDER / SCREEN / RANDOM / DISMOUNT / SPAWN / OTHER_PART are refused) */
bool U6ObjListBridge::sched_lie_trial(U6ObjList::Mem &t, U6Schedule::State &st, int a)
{
    if(a < 1 || a >= 0x100 || (st.status[a] & 0x10)) return false;
    memcpy(t.astat, st.status, 0x100);                   // the adoption has set the sleep bit in the run's array
    U6Death::State s; s.m = &t; s.base_obj = st.base_obj; s.wt = st.wt; s.move_flags = st.move_flags;
    uint8 hp[0x100]; ActorManager *am = Game::get_game()->get_actor_manager();
    for(int i = 0; i < 0x100; i++) { Actor *ac = am->get_actor((uint8)i); hp[i] = ac ? ac->get_hp() : 0; }
    s.hp = hp; s.z = t.level; s.cx = t.ctr_x; s.cy = t.ctr_y; s.d2a48 = screen_exchange;
    U6Death::Look look(a, false, -1);
    for(int n = 0; n < 16; n++)
    {
        U6Death::LookRequest q = look.next(s, 0);
        if(q.kind != U6Death::LookRequest::DONE) return false;
        break;
    }
    if(s.complex || s.aborted || !s.bodies.empty()) return false;
    for(size_t i = 0; i < s.acts.size(); i++)
        if(s.acts[i].kind != U6Death::ACT_WORD || s.acts[i].r != a) return false;
    if(t.uninit || t.pred_fail || t.hang || t.ub_events) return false;
    memcpy(st.status, t.astat, 0x100);
    return true;
}

bool U6ObjListBridge::sched_hourly_live() { return sched_live_run(1); }
bool U6ObjListBridge::sched_pass_live() { return sched_live_run(0); }
bool U6ObjListBridge::sched_outside_live(int a) { return sched_live_run(2, a); }
bool U6ObjListBridge::sched_adopt_live(int a) { return sched_live_run(3, a); }
bool U6ObjListBridge::sched_dispatch_live(int a) { return sched_live_run(4, a); }

/* [U6 orig] plan 109 schedule S6b: what 1 = 0x2AED5 (S6a), what 0 = 0x2A3BA (teleports, path searches, adoption). The
 * pass also writes positions (projected raw with u6_place: 0x1B26F's result, the model being the authority), status,
 * movement points, combat targets / path slots, the store's path and slots and the planner's globals; an actor with a
 * multi-tile body that moves, and 0x2B5A4 (lie down), are refused before anything changes (S6b-1) */
bool U6ObjListBridge::sched_live_run(int what, int act, int fill, std::vector<uint8_t> *probe_ws)
{
    if(!sched_live_on()) return true;
    char b[200];
    if(!shadow || !m) return true;                       // nothing to run on (the store keeps the index)
    if(!sched_store.loaded) { stop("schedule: no store"); return false; }
    if(cmd_on || !txns.empty()) { stop("schedule: hourly inside a command"); return false; }
    std::vector<uint8> sb;
    if(!bb_schedule(sb) || bb_sched.size() < 0x202) { stop("schedule: no schedule file"); return false; }
    sync_payload();
    ActorManager *am = Game::get_game()->get_actor_manager();
    GameClock *clock = Game::get_game()->get_clock();
    // an entry read past the 0xBB8 buffer reads the far tables / heap after it - not modelled: refused
    for(int a = 2; a < 0xE0; a++)
    {
        int s0 = (sint16)(bb_sched[2 * a] | bb_sched[2 * a + 1] << 8), s1 = (sint16)(bb_sched[2 * a + 2] | bb_sched[2 * a + 3] << 8) - 1;
        if(s1 >= s0 && (s0 < 0 || 5 * s1 + 1 >= 0xBB8)) { snprintf(b, sizeof(b), "schedule: actor %d's entries past the buffer", a); stop(b); return false; }
    }
    std::unique_ptr<U6ObjList::Mem> trial(new U6ObjList::Mem(*m));
    uint8_t wt[0x100], status[0x100], mpts[0x100], index[0x100], mf[0x100], mf0[0x100], bo[0x200], p2f[0x100], path[0x100];
    for(int a = 0; a < 0x100; a++)
    {
        Actor *ac = am->get_actor((uint8)a);
        wt[a] = ac ? ac->get_worktype() : 0; status[a] = trial->astat[a];
        mpts[a] = ac ? (uint8_t)ac->get_moves_left() : 0; mf[a] = ac ? ac->get_movement_flags() : 0;
        bo[2 * a] = ac ? ac->get_u6_saved_word() & 0xFF : 0; bo[2 * a + 1] = ac ? ac->get_u6_saved_word() >> 8 : 0;
        p2f[a] = ac ? ac->get_combat_target() : 0;
    }
    memcpy(mf0, mf, 0x100); memcpy(index, sched_store.index, 0x100); memcpy(path, sched_store.path, 0x100);
    uint8_t wt0[0x100], st0[0x100], mp0[0x100], p2f0[0x100]; memcpy(wt0, wt, 0x100); memcpy(st0, status, 0x100); memcpy(mp0, mpts, 0x100); memcpy(p2f0, p2f, 0x100);
    trial->move_flags = mf; trial->tile_damage = 0; trial->tile_damage_ctx = 0; trial->reloc_log = 0; trial->win_fill = 0; trial->win_fill_ctx = 0;
    trial->reloc_cut_ok = true; trial->reloc_cut_miss.clear();   // plan 109 §481: the pass's stationary relocations of cut records
    std::vector<uint16> w0(trial->objw, trial->objw + U6ObjList::N);
    std::vector<uint8> pp0(trial->pos, trial->pos + 3 * U6ObjList::N);
    size_t ev0 = trial->events.size();
    std::vector<uint8_t> sched(0x10000, 0), ws(0x10000, (uint8_t)fill);   // S6e-1/2: a fill the planner (which reads only what it
    std::copy(sb.begin(), sb.end(), sched.begin());              // wrote, codex) leaves where it did not write
    uint8_t ds1a2[0x108]; sched_ds1a2(ds1a2);
    uint16_t f17a3 = 0; uint8_t f033c = 0;
    FaceCallbacks fcb(*trial);
    U6Facing::State fs;
    fs.ol = trial.get(); fs.tf1 = &tf[0]; fs.tf2 = &tf[0x800]; fs.base = &basetile[0]; fs.move_flags = mf; fs.status = status;
    fs.f17a3 = &f17a3; fs.f033c = &f033c; fs.cz = trial->level; fs.cb = &fcb; fs.uninit = 0;
    U6Facing::Facing face(fs);
    SchedLiveCb cb; cb.face_ = &face;
    U6Schedule::State st; memset(&st, 0, sizeof(st));
    st.ol = trial.get(); st.tf1 = &tf[0]; st.tf2 = &tf[0x800]; st.base = &basetile[0]; st.window = trial->terrain.tiles;
    st.wt = wt; st.p2f = p2f; st.path = path; memcpy(st.slots, sched_store.slots, 24);
    st.cx = trial->ctr_x; st.cy = trial->ctr_y; st.cz = trial->level; st.no_damage = trial->dat06e6;
    st.ws = &ws[0]; st.status = status; st.mpts = mpts; st.index = index; st.move_flags = mf; st.base_obj = bo;
    st.b421 = &bb_sched[0]; st.sched = &sched[0]; st.ds1a2 = ds1a2;
    st.hour = clock->get_hour(); st.day = clock->get_day(); st.cb = &cb;
    st.f2c63 = clock->get_timer(7); st.f2c66 = clock->get_timer(10); st.f2cc2 = Game::get_game()->get_party()->is_in_combat_mode() ? 1 : 0;
    memcpy(st.g, sched_proc.g, sizeof(st.g)); st.tele_budget = sched_proc.tele_budget; st.search_count = sched_proc.search_count;
    // [U6 orig] plan 112e: the pass goes on with a pending record Armageddon deleted (0x2A3BA looks at the worktype only): its
    // relocation fails (Mem::ghost_ok), 0x27FE6 writes its word back and it lives on as a record on the actor free chain -
    // not drawn, not found by its square, found by every loop over the numbers
    auto freed = [&](int a) { return trial->ghost_ok && trial->actor_on_free(a); };
    cb.t = trial.get(); cb.st = &st; cb.pass = what != 1; cb.br = this;
    { Actor *p = Game::get_game()->get_player()->get_actor(); cb.leader = p ? p->get_actor_num() : 1; }
    st.f17a1 = sched_f17a1 & 0xFFFF; st.avoid = 0;        // S6d-2: ds:17A1 = 1 only in the +60 key / resurrection pass
    static const char *const names[] = { "pass", "hourly", "outside", "adopt", "dispatch" };
    U6Schedule::Walker w(st);
    if((what >= 2) && (act < 2 || act >= 0xE0)) { snprintf(b, sizeof(b), "schedule: %s for actor %d", names[what], act); stop(b); return false; }
    if(what == 1) w.hourly_select();
    else if(what == 0) w.schedule_pass();
    else if(what == 2)
    {
        // [U6 orig] 0x2AB7A's out-of-window branch (0x2ACE4..0x2AD26): 0x2868C for wt 0x83..0x86, then (the wt read
        // again) for 0x83..0x85 2CAA[342F[a]] = 0 and wt 0x81; mpts 0 for every out-of-window candidate
        if(wt[act] > 0x82 && wt[act] < 0x87) w.teleport(act);
        if(wt[act] > 0x82 && wt[act] < 0x86)
        {
            if(p2f[act] >= 24) { snprintf(b, sizeof(b), "schedule: actor %d's path slot %d past 2CAA..2CC1", act, p2f[act]); stop(b); return false; }
            st.slots[p2f[act]] = 0; wt[act] = 0x81;
        }
        mpts[act] = 0;
    }
    else if(what == 3) w.adopt(act);                      // 0x2AB7A: an in-window candidate with wt 0x80 (0x27FE6)
    else
    {
        // [U6 orig] 0x29BDA for wt 0x81..0x86: the party pre-call 2AFF:005E (status & 0x80, !(A0AB & 4)) is not ported
        // (refused); mpts saved after it; time stop (2C6A) or z != 2C5A: mpts 0; 0x83..0x85 -> 0x29E82 0x295ED(entry y,
        // x, a) then 0x29FBA; no handler (0x81, 0x86): 0x29FB1 0x26CC4(5) then 0x29FBA: 0x26CC4(10) if mpts is unchanged
        if(wt[act] < 0x81 || wt[act] > 0x86) { snprintf(b, sizeof(b), "schedule: dispatch of wt %x", wt[act]); stop(b); return false; }
        if((status[act] & 0x80) && !(trial->flags[act] & 4)) { stop("schedule: the dispatcher's party pre-call (2AFF:005E) - not ported"); return false; }
        int c0 = mpts[act];
        if(clock->get_timer(GAMECLOCK_TIMER_U6_TIME_STOP) != 0 || trial->Z(act) != (trial->level & 0xF))
            mpts[act] = 0;
        else
        {
            if(wt[act] >= 0x83 && wt[act] <= 0x85)
            {
                uint8_t lb[3]; w.entry_loc(w.entry(act), lb);
                int ex = (lb[0] | (lb[1] << 8)) & 0x3FF, ey = (U6Schedule::s16(lb[1] | (lb[2] << 8)) >> 2) & 0x3FF;
                w.path_step(ey, ex, act);
            }
            else if(wt[act] == 0x82)
            {
                // [U6 orig] S6d-1: 0x29E90 - EBC9 = 0x29B97; below 8: 0x28AA7(ds:1799[342F[a]], -1, a) (object mode)
                // then 0x29FB1's 5; else mpts 0 and 0x29FBA. ds:1799 + 2k for k >= 4 reads 17A1 / 17A3 / 17A5 / 17A7
                int sl = w.free_slot(); w.gbset(0xEBC9, sl);
                if(w.gb(0xEBC9) < 8)
                {
                    int k = p2f[act], want;
                    if(k < 4) want = U6Schedule::DS_1799[k];
                    else if(k == 4) want = st.f17a1; else if(k == 5) want = st.f17a3;
                    else if(k == 6) want = st.tele_budget; else if(k == 7) want = st.search_count;
                    else { snprintf(b, sizeof(b), "schedule: 0x29E90's ds:1799 index %d not modelled", k); stop(b); return false; }
                    w.plan(want & 0xFFFF, 0xFFFF, act);
                    w.sub_mpts(5, act);
                }
                else
                    mpts[act] = 0;
            }
            else
                w.sub_mpts(5, act);
            if(mpts[act] == c0) w.sub_mpts(10, act);
        }
    }
    if(cb.bad || cb.fail || st.uninit || st.runaway || fs.uninit || trial->uninit || trial->pred_fail || trial->hang || trial->ub_events)
        { snprintf(b, sizeof(b), "schedule: %s undefined (%d %d %d %d %s; runaway %d, model uninit %d pred %d hang %d ub %d)", names[what], cb.bad, (int)cb.fail, st.uninit, fs.uninit,
                   st.why ? st.why : "-", (int)st.runaway, trial->uninit, trial->pred_fail, (int)trial->hang, trial->ub_events); stop(b); return false; }
    if(cb.bad_lie) { stop("schedule: 0x2B5A4 (lie down) not a living sleeper's (S6b-2)"); return false; }
    if(trial->events.size() != ev0) { stop("schedule: the list changed"); return false; }
    if(what == 1 && memcmp(trial->pos, &pp0[0], 3 * U6ObjList::N) != 0) { stop("schedule: hourly changed a position"); return false; }
    if(what == 1 && (memcmp(st0, status, 0x100) || memcmp(mp0, mpts, 0x100) || memcmp(p2f0, p2f, 0x100) || memcmp(path, sched_store.path, 0x100) || memcmp(st.slots, sched_store.slots, 24)))
        { stop("schedule: hourly wrote status / mpts / target / path / slots"); return false; }
    // S6b: only actors 2..0xDF move, and none with a body of more than one square (its body records are not relocated)
    std::vector<int> moved_actors;
    for(int r = 0; r < U6ObjList::N; r++)
    {
        if(memcmp(trial->pos + 3 * r, &pp0[3 * r], 3) == 0) continue;
        Actor *o = r < 0x100 ? am->get_actor((uint8)r) : NULL;
        if(r >= 0x100 && std::find(cb.door_changed.begin(), cb.door_changed.end(), r) != cb.door_changed.end() && rec_obj[r]) continue; // S6c: a passthrough 0x35482 moved
        // an empty actor slot (word 0, e.g. 189 on diag2 with wt 0x81) moves in the original as well: its record's square
        if(r < 2 || r >= 0xE0 || !o) { snprintf(b, sizeof(b), "schedule: record %d moved", r); stop(b); return false; }
        std::list<Obj *> *sl = o->get_surrounding_obj_list();
        if(sl && !sl->empty()) { snprintf(b, sizeof(b), "schedule: actor %d with a multi-square body moved (S6b-1)", r); stop(b); return false; }
        moved_actors.push_back(r);
    }
    for(int a = 0; a < 0x100; a++)
        if((status[a] != st0[a] || mpts[a] != mp0[a] || p2f[a] != p2f0[a]) && (a < 2 || a >= 0xE0 || !am->get_actor((uint8)a)))
            { snprintf(b, sizeof(b), "schedule: actor slot %d's bytes written", a); stop(b); return false; }
    // every changed record: an actor 2..0xDF (its own word) or a body record of an actor the facing ran for
    std::vector<int> touched;
    for(int r = 0; r < U6ObjList::N; r++)
    {
        if(trial->objw[r] == w0[r]) continue;
        if(r < 0x100)
        {
            Actor *o = am->get_actor((uint8)r);
            if(r < 2 || r >= 0xE0 || !o || (o->get_obj_n() == 0 && !freed(r))) { snprintf(b, sizeof(b), "schedule: actor %d's word changed", r); stop(b); return false; }
        }
        else
        {
            bool body = false;
            for(size_t k = 0; k < cb.faced.size() && !body; k++)
            {
                Actor *ow = am->get_actor((uint8)cb.faced[k]);
                body = ow && rec_obj[r] && u6ol_in_list(ow->get_surrounding_obj_list(), rec_obj[r]) && rec_obj[r]->obj_n == (trial->objw[r] & 0x3FF);
            }
            // S6b: the adoption's set_ow on a chair / instrument / plate / bed (frame only, a map object)
            if(!body && what != 1)
                body = rec_obj[r] && rec_obj[r]->obj_n == (trial->objw[r] & 0x3FF) && (trial->flags[r] & 0x18) == 0 && rec_obj[r]->is_on_map();
            if(!body) { snprintf(b, sizeof(b), "schedule: record %d changed outside a faced actor's body", r); stop(b); return false; }
        }
        touched.push_back(r);
    }
    for(int i = 0; i < 0x100; i++)
        if(mf[i] != mf0[i] && (!am->get_actor((uint8)i) || (am->get_actor((uint8)i)->get_obj_n() == 0 && !freed(i))))
            { stop("schedule: movement flags of an empty actor slot"); return false; }
    // commit (codex: the port and the facing write the separate status array - into the model's astat first)
    // S6e-2: the planner's writes - the same run again with another fill (nothing committed): written bytes agree (codex:
    // unwritten reads never change a committed result), unwritten ones keep the two fills
    bool wrote = false;
    for(int i = 0; i < 0x1280 && !wrote; i++) wrote = ws[i] != fill;
    std::vector<uint8_t> ws2;
    if(probe_ws) { probe_ws->assign(ws.begin(), ws.begin() + 0x1280); return true; }
    if(wrote)
    {
        if(!sched_live_run(what, act, 0x5A, &ws2) || ws2.size() != 0x1280) { stop("schedule: the planner probe differs"); return false; }
        for(int i = 0; i < 0x1280; i++)
            if(ws[i] == ws2[i]) { planner_ws[i] = ws[i]; planner_known[i] = 1; }
    }
    memcpy(trial->astat, status, 0x100);
    // plan 109 §418: the trial ran without the window fill (its own writes only); the live model keeps its hook - the
    // commit used to carry the cleared one over, so every later save's window was unfilled (its searches "undecided")
    trial->win_fill = m->win_fill; trial->win_fill_ctx = m->win_fill_ctx;
    trial->reloc_cut_ok = false;
    if(!trial->reloc_cut_miss.empty() && getenv("U6_OBJLIST_TRACE"))
    {
        std::string l; for(size_t q = 0; q < trial->reloc_cut_miss.size() && l.size() < 120; q++) { char e[12]; snprintf(e, sizeof(e), " %d", trial->reloc_cut_miss[q]); l += e; }
        fprintf(stderr, "U6OBJLIST schedule: cut records whose relocation found no predecessor stay in place:%s\n", l.c_str());
    }
    trial->reloc_cut_miss.clear();
    *m = *trial;
    m->move_flags = 0;
    memcpy(sched_store.index, index, 0x100);
    memcpy(sched_store.path, path, 0x100); memcpy(sched_store.slots, st.slots, 24);
    memcpy(sched_proc.g, st.g, sizeof(sched_proc.g)); sched_proc.tele_budget = st.tele_budget; sched_proc.search_count = st.search_count;
    for(size_t k = 0; k < moved_actors.size(); k++)
    {
        int r = moved_actors[k];
        am->get_actor((uint8)r)->u6_place((uint16)m->X(r), (uint16)m->Y(r), (uint8)m->Z(r));   // 0x1B26F's result
    }
    if(!cb.door_changed.empty())
    {
        // [U6 orig] S6c: 0x27D71's door frames / passthrough squares, projected as door_apply does
        ObjManager *om = Game::get_game()->get_obj_manager();
        txn_begin(U6OL_COMMAND);
        for(size_t i = 0; i < cb.door_changed.size() && shadow; i++)
        {
            int r = cb.door_changed[i]; Obj *o = rec_obj[r];
            if(!o) { stop("schedule: a door record has no object"); break; }
            if(o->x != m->X(r) || o->y != m->Y(r) || o->z != m->Z(r)) om->move(o, m->X(r), m->Y(r), m->Z(r));
            o->frame_n = m->objw[r] >> 10;
        }
        txn_end();
        bind_events();
        if(!shadow) return false;
    }
    for(int a = 2; a < 0xE0; a++)
    {
        Actor *ac = am->get_actor((uint8)a);
        if(!ac) continue;
        if(status[a] != st0[a]) ac->u6_set_status_byte(status[a]);
        uint16 sw = bo[2 * a] | bo[2 * a + 1] << 8;
        if(sw != ac->get_u6_saved_word()) ac->u6_set_saved_word(sw);   // S6b-2: 0x2B5A4's saved word
        if(mpts[a] != mp0[a]) ac->u6_set_mpts(mpts[a]);
        if(p2f[a] != p2f0[a]) ac->set_combat_target(p2f[a]);
    }
    for(int a = 2; a < 0xE0; a++)
        if(wt[a] != wt0[a] && am->get_actor((uint8)a)) am->get_actor((uint8)a)->u6_set_worktype_byte(wt[a]);
    for(size_t k = 0; k < touched.size(); k++)
    {
        int r = touched[k];
        if(r < 0x100)
        {
            U6Actor *o = static_cast<U6Actor *>(am->get_actor((uint8)r));
            if((m->objw[r] & 0x3FF) != o->get_obj_n()) o->u6_set_type_keep_frame(m->objw[r] & 0x3FF);
            o->u6_take_frame(m->objw[r] >> 10);
        }
        else
            rec_obj[r]->frame_n = m->objw[r] >> 10;
    }
    for(int i = 0; i < 0x100; i++)
        if(mf[i] != mf0[i]) static_cast<U6Actor *>(am->get_actor((uint8)i))->u6_set_move_flags(mf[i]);
    for(size_t k = 0; k < touched.size(); k++)
    {
        int r = touched[k];
        int nw = r < 0x100 ? u6_objw_actor(am->get_actor((uint8)r)) : u6_objw(rec_obj[r]);
        if(nw != m->objw[r]) { snprintf(b, sizeof(b), "schedule: record %d word %x in the model, %x in nuvie", r, m->objw[r], nw); stop(b); return false; }
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST schedule %s %d %d day %d: %d words, faced %d, moved %d, budget %d searches %d lies %d\n", names[what], act, st.hour, st.day,
                (int)touched.size(), (int)cb.faced.size(), (int)moved_actors.size(), st.tele_budget, st.search_count, cb.lies);
    verify();
    return true;
}

int U6ObjListBridge::txn_mover() const
{
    return (!txns.empty() && txns.back().actor) ? txns.back().actor->get_actor_num() : -1;
}
