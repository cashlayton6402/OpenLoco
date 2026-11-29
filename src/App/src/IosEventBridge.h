#pragma once

#include <SDL3/SDL_events.h>
#include <stdexcept>

namespace OpenLoco::Ios
{
    // SDL 3.4 dispatches lifecycle events synchronously from its event watch,
    // but queues ordinary input until the next callback iteration. Legacy game
    // dialogs can block that iteration, so drain and forward queued input here.
    // Never redeliver lifecycle events which SDL_AppEvent already received.
    template<typename Handler>
    void dispatchQueuedEvents(Handler&& handler)
    {
        SDL_Event event;
        int count;
        while ((count = SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST)) > 0)
        {
            switch (event.type)
            {
                case SDL_EVENT_TERMINATING:
                case SDL_EVENT_LOW_MEMORY:
                case SDL_EVENT_WILL_ENTER_BACKGROUND:
                case SDL_EVENT_DID_ENTER_BACKGROUND:
                case SDL_EVENT_WILL_ENTER_FOREGROUND:
                case SDL_EVENT_DID_ENTER_FOREGROUND:
                    break;
                default:
                    handler(event);
                    break;
            }
        }
        if (count < 0)
        {
            throw std::runtime_error("Could not drain SDL dialog input.");
        }
    }
}
