#ifndef __EffectManager_h__
#define __EffectManager_h__

#include <vector>
#include <list>

class Effect;

/* This just keeps a list of Effect pointers, and deletes them when requested.
 */
class EffectManager
{
friend class Effect;
    typedef std::list<Effect *>::iterator EffectIterator;
    /* For each EffectWatch, a message will be sent to "watcher" when
       "effect" is deleted. */
    typedef struct
    {
        CallBack *watcher;
        Effect *effect;
        unsigned long long id;
        bool notify_cancel;
    } EffectWatch;
    typedef std::vector<EffectWatch>::iterator WatchIterator;

    // Completion callbacks may append effects while update/delete holds an iterator.
    std::list<Effect *> effects;
    std::vector<EffectWatch> watched;
    bool shutting_down;
    unsigned long long watch_generation;

    void add_effect(Effect *eff); // only effects can add themselves
    void signal_watch(Effect *effect);
    EffectWatch *find_effect_watch(Effect *effect);

public:
    EffectManager();
    ~EffectManager();
    void begin_shutdown() { shutting_down=true; watched.clear(); }
    bool is_shutting_down() const { return shutting_down; }

    void delete_effect(Effect *eff); // anyone may delete an effect
    void update_effects(); // check and delete

    bool has_effects();
    unsigned selftest_size() const { return effects.size(); }
    unsigned selftest_watches() const { return watched.size(); }
    void watch_effect(CallBack *callback_target, Effect *watch, bool notify_cancel = false);
    void unwatch_effect(CallBack *callback_target, Effect *watch = NULL);
};

#endif /* __EffectManager_h__ */
