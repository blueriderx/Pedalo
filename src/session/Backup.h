#pragma once
#include <juce_core/juce_core.h>

/** The player's settings and presets in one zip. Not in it: NAM and IR files, recordings, songs, and plug-ins,
    which are large and lie elsewhere; presets only know where they are.

    Restoring happens at the next start, before anything is read, so that the running app can't write over it. */
namespace backup
{
/** Returns what went wrong, or nothing. */
juce::String create (const juce::File& dataFolder, const juce::File& zip);
/** Checks a backup and puts it aside for applyPending(). Returns what is wrong with it, or nothing. */
juce::String prepareRestore (const juce::File& zip, const juce::File& dataFolder);
void cancelRestore (const juce::File& dataFolder);
/** At the start of the app. Saves what is there to "Backups" first; files of the same name are replaced, others stay. True if something was restored. */
bool applyPending (const juce::File& dataFolder);
/** Is this the path, inside the data folder, of a file that belongs in a backup? Anything else in a zip is refused. */
bool belongs (const juce::String& path);
}
