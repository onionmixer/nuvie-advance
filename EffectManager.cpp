#include "nuvieDefs.h"
#include "Map.h"
#include "TimedEvent.h"
#include "Effect.h"
#include "EffectManager.h"
#include <algorithm>


EffectManager::EffectManager()
{
    shutting_down=false;
    watch_generation=0;
}

EffectManager::~EffectManager()
{
    while(!effects.empty())
        delete_effect(effects.front());
}

/* Delete an effect and remove it from the list.
 */
void EffectManager::delete_effect(Effect *eff)
{
    EffectIterator ei = effects.begin();
    while(ei != effects.end())
    {
        if(*ei == eff)
        {
            signal_watch(eff);
            delete eff;
            effects.erase(ei);
            return;
        }
        ++ei;
    }
}

/* Add an (already existant) effect to the list.
 */
void EffectManager::add_effect(Effect *eff)
{
    assert(!shutting_down);
    effects.push_back(eff);
}

/* Delete completed effects.
 */
void EffectManager::update_effects()
{
    EffectIterator ei = effects.begin();
    while(ei != effects.end())
    {
        if((*ei)->is_defunct()/* && !has_message(*ei)*/)
        {
            signal_watch(*ei);
            if((*ei)->is_retained() == false) //if no longer needed by other objects we can delete.
            {
				delete(*ei);
				ei = effects.erase(ei);
            }
            else ++ei;
        }
        else ++ei;
    }
}

/* Returns true if there are any effects still active.
 */
bool EffectManager::has_effects()
{
    if(!effects.empty())
    {
        EffectIterator i = effects.begin();
        while(i != effects.end())
            if(!(*i)->is_defunct()) // effect is still active
                return(true);
    }
    return(false); // no effects, or all effects are complete
}

/* Add a watched effect. This will send effect completion message to the
 * target when the effect is deleted.
 */
void EffectManager::watch_effect(CallBack *callback_target, Effect *watch, bool notify_cancel)
{
    EffectWatch new_watch;
    new_watch.watcher = callback_target;
    new_watch.effect = watch;
    new_watch.id = ++watch_generation;
    new_watch.notify_cancel = notify_cancel;
    watched.push_back(new_watch);
}

/* Remove a watched effect, or all watched effects for target.
 */
void EffectManager::unwatch_effect(CallBack *callback_target, Effect *watch)
{
    if(!watched.empty())
    {
        WatchIterator i = watched.begin();
        while(i != watched.end())
            if((*i).watcher == callback_target
               && ((*i).effect == watch || watch == NULL))
            {
                i = watched.erase(i); // resume from next element
            }
            else ++i;
    }
}

/* Signal effect completion if it is being watched, and stop watching it.
 */
void EffectManager::signal_watch(Effect *effect)
{
    if(shutting_down) return;
    if(effect->is_wait_cancelled())
    {
        // Re-find registrations after every callback: another watcher may have unwatched/died.
        std::vector<unsigned long long> initial;
        for(WatchIterator i=watched.begin(); i!=watched.end(); ++i)
            if(i->effect==effect) initial.push_back(i->id);
        for(unsigned n=0; n<initial.size() && !shutting_down; ++n)
        {
            EffectWatch cancelled;
            bool found=false;
            for(WatchIterator i=watched.begin(); i!=watched.end(); ++i)
                if(i->id==initial[n]) { cancelled=*i; found=true; break; }
            if(!found) continue;
            bool notify=false;
            // Mixed opt-in registrations of the same pair produce one cancellation.
            for(WatchIterator i=watched.begin(); i!=watched.end(); ++i)
                if(i->effect==effect && i->watcher==cancelled.watcher && i->notify_cancel
                   && std::find(initial.begin(),initial.end(),i->id)!=initial.end()) notify=true;
            unwatch_effect(cancelled.watcher,effect);
            if(notify && cancelled.watcher)
                cancelled.watcher->callback(EFFECT_CB_CANCELLED,NULL,effect);
        }
        // A callback must not leave a fresh watch pointing at this terminal effect.
        for(WatchIterator i=watched.begin(); i!=watched.end();)
            if(i->effect==effect) i=watched.erase(i); else ++i;
        return;
    }
    EffectWatch *watch = find_effect_watch(effect);
    if(watch)
    {
        // A callback can append another watch and reallocate the vector.
        // Consume this notification before calling it, retaining the existing one-watch policy.
        EffectWatch completed=*watch;
        unwatch_effect(completed.watcher, effect);
        if(completed.watcher)
            completed.watcher->callback(EFFECT_CB_COMPLETE, NULL, effect);
    }
}

/* Returns watch for an effect. (or NULL)
 */
EffectManager::EffectWatch *EffectManager::find_effect_watch(Effect *effect)
{
    if(!watched.empty())
    {
        WatchIterator i = watched.begin();
        while(i != watched.end())
            if((*i).effect == effect)
                return(&(*i));
            else ++i;
    }
    return(NULL);
}
