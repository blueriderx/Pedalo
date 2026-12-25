#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

/** Where plug-in instances go to die, at a moment that is safe for them.

    Some plug-ins run their own modal loops (licence or error dialogs) from inside a callback.
    Our timers keep firing in there, so deleting the plug-in at that point would pull the code out
    from under itself. Others need a moment to wind down their threads after their editor closes.
    Message thread only. */
struct PluginReaper
{
    static void add (std::unique_ptr<juce::AudioPluginInstance>);

    /** Deletes what has waited long enough, unless plug-in code is running further up the stack. */
    static void collect();

    /** For shutdown: doesn't wait. Instances that still can't be deleted safely are abandoned. */
    static void collectAll();

    static int numWaiting();
    static bool isPluginOnStack();
    static bool anyPluginUsed(); // since the process started

    static inline int graceMs = 3000;
};

/** Ends the process without running DLL exit code, where some plug-ins hang. Save everything first. */
[[noreturn]] void exitImmediately (int code);

/** Makes sure the process ends within `ms`, even if the message thread is stuck in a plug-in. */
void exitWithin (int ms);
