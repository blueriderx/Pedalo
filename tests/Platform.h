#pragma once
#include <juce_core/juce_core.h>
#include <cstdlib>
#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
#elif JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

/** Handles the messages that are waiting, on the main thread. */
inline void dispatchPendingMessages()
{
   #if JUCE_WINDOWS
    for (MSG m; PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE);)
    {
        TranslateMessage (&m);
        DispatchMessageW (&m);
    }
   #elif JUCE_MAC
    while (CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0, true) == kCFRunLoopRunHandledSource) {}
   #endif
}

/** A null value removes the variable. */
inline void setEnvironment (const char* name, const char* value)
{
   #if JUCE_WINDOWS
    SetEnvironmentVariableA (name, value);
   #else
    if (value != nullptr)
        setenv (name, value, 1);
    else
        unsetenv (name);
   #endif
}
