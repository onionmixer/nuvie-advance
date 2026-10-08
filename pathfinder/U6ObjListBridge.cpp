/* [U6 orig] Shadow bridge between nuvie and the original object-list model - see U6ObjListBridge.h and
 * docs/plan/28 §12.3. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "nuvieDefs.h"
#include "Configuration.h"
#include "Game.h"
#include "Obj.h"
#include "NuvieIO.h"
#include "NuvieIOFile.h"
#include "U6misc.h"
#include "U6ObjListBridge.h"
#include <algorithm>

U6ObjListBridge *U6ObjListBridge::get()
{
    static U6ObjListBridge *b = NULL;
    if(b == NULL)
        b = new U6ObjListBridge();
    return b;
}

U6ObjListBridge::U6ObjListBridge() : m(NULL), capture_on(false), shadow(false), cur_blk(-1), updates(0)
{
    rec_obj.assign(U6ObjList::N, (Obj *)NULL);
}

void U6ObjListBridge::reset()
{
    shadow = false; capture_on = false; cur_blk = -1; updates = 0;
    reason.clear();
    engine_del_actors.clear(); engine_del_objs.clear(); model_del_actors.clear(); model_del_objs.clear();
    raw_blocks.clear(); blk_objs.clear(); obj_rec.clear();
    rec_obj.assign(U6ObjList::N, (Obj *)NULL);
}

void U6ObjListBridge::begin_original_load()
{
    reset();
    capture_on = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
}

void U6ObjListBridge::stop(const std::string &why)
{
    if(!shadow)
        return;
    shadow = false;
    reason = why;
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

/* [U6 orig] 0x14A6A after the files are read: actor records (OBJLIST raw values - nuvie normalises its own copy,
 * e.g. it clears actor 0's obj word 0x1A0), 0x1D03D insert_actors, then the first window 0x1C636 (merge + 0x1BFE7)
 * around the leader = checkpoint A. The following 0x1838C is the load's ObjManager::u6_update. */
void U6ObjListBridge::init_model(NuvieIO *objlist, uint16 lx, uint16 ly, uint8 lz)
{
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
    delete m;
    m = new U6ObjList::Mem();
    m->set_tables(&tf[0], &tf[0x800], &basetile[0]);
    uint32 save_pos = objlist->position();
    uint8 raw[0x900];
    objlist->seek(0);
    for(int i = 0; i < 0x900; i++)
        raw[i] = objlist->read1();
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
    shadow = true;
    bind_events();
    dump("A");
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST init leader %d,%d,%d slots %d %d %d %d records bound %d\n", lx, ly, lz,
                m->slots[0], m->slots[1], m->slots[2], m->slots[3], (int)obj_rec.size());
}

/* model events -> Obj* bindings: 'L' block merged (file ordinal k -> record), 'U' block written out (ordinal k <-
 * record; the Obj* list of the block is kept for the next load), 'D' record freed */
void U6ObjListBridge::bind_events()
{
    for(size_t e = 0; e < m->events.size(); e++)
    {
        const U6ObjList::Event &ev = m->events[e];
        if(ev.kind == 'L')
        {
            std::vector<Obj *> &objs = blk_objs[ev.blk];
            for(size_t k = 0; k < ev.recs.size(); k++)
            {
                int r = ev.recs[k];
                if(k >= objs.size() || r < 0x100) { stop("block load: record without an object"); continue; }
                rec_obj[r] = objs[k];
                if(objs[k]) obj_rec[objs[k]] = r;
            }
        }
        else if(ev.kind == 'U')
        {
            std::vector<Obj *> objs;
            for(size_t k = 0; k < ev.recs.size(); k++)
            {
                int r = ev.recs[k];
                Obj *o = (r >= 0 && r < U6ObjList::N) ? rec_obj[r] : NULL;
                objs.push_back(o);
                if(o) obj_rec.erase(o);
                if(r >= 0 && r < U6ObjList::N) rec_obj[r] = NULL;
            }
            blk_objs[ev.blk] = objs;
        }
        else if(ev.kind == 'D')
        {
            int r = ev.recs[0];
            if(r >= 0 && r < 0x100) model_del_actors.push_back(r);
            int t = ev.recs.size() > 1 ? ev.recs[1] : 0;
            bool body = r >= 0x100 && (t == 0x19B || t == 0x1A9 || t == 0x19D || t > 0x1A9);   // large-body parts
            if(r >= 0 && r < U6ObjList::N && rec_obj[r])
            {
                if(!body) model_del_objs.push_back(rec_obj[r]);   // (nuvie's U6Actor::clear deletes the bodies)
                obj_rec.erase(rec_obj[r]); rec_obj[r] = NULL;
            }
        }
    }
    m->events.clear();
}

void U6ObjListBridge::leader_update(uint16 x, uint16 y, uint8 z)
{
    if(!shadow)
    {
        engine_del_actors.clear(); engine_del_objs.clear();
        return;
    }
    model_del_actors.clear(); model_del_objs.clear();
    m->level = z;
    m->window(*this, z, y, x);
    m->cache_refresh(z, y, x);
    bind_events();
    if(updates++ == 0)
        dump("B");
    if(m->ub_events || m->pred_fail || m->uninit)
        { stop("model: undefined behaviour / broken order in the window or cache refresh"); return; }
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
    if(getenv("U6_OBJLIST_TRACE") && (ea.size() || eo.size()))
        fprintf(stderr, "U6OBJLIST update %d,%d,%d: both deleted %d actors, %d objects\n", x, y, z, (int)ea.size(), (int)eo.size());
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
