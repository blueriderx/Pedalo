#include "PluginScanner.h"
#include "engine/PluginReaper.h"

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
#elif JUCE_MAC
 #include <csignal>
 #include <unistd.h>
#endif

static std::vector<std::unique_ptr<juce::AudioPluginFormat>> makeFormats()
{
    std::vector<std::unique_ptr<juce::AudioPluginFormat>> formats;
    // shortcut: no plug-ins on iOS and Android (no VST3 there, and scanning needs a child process); host AUv3 in-process to add them on iOS.
   #if ! (JUCE_IOS || JUCE_ANDROID)
    formats.push_back (std::make_unique<juce::VST3PluginFormat>());
   #endif
   #if JUCE_MAC && JUCE_PLUGINHOST_AU
    formats.push_back (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif
    return formats;
}

PluginScanner::PluginScanner (juce::KnownPluginList& l, juce::File exe) : list (l), executable (std::move (exe)) {}
PluginScanner::~PluginScanner() { cancel(); }

void PluginScanner::start (bool rescanAll) { startIn (true, rescanAll); }
void PluginScanner::startOwn() { startIn (false, false); }

void PluginScanner::startIn (bool everywhere, bool rescanAll)
{
    if (isScanning() || (! everywhere && ownFolders.getNumPaths() == 0)) // Audio Units are found without any folder
        return;

    if (rescanAll)
        list.clearBlacklistedFiles();

    juce::StringArray files;
    for (auto& format : makeFormats())
    {
        // Drop entries whose plug-in has been uninstalled.
        for (auto& type : list.getTypes())
            if (type.pluginFormatName == format->getName() && ! format->doesPluginStillExist (type))
                list.removeType (type);

        auto folders = everywhere ? format->getDefaultLocationsToSearch() : juce::FileSearchPath();
        folders.addPath (ownFolders);
        for (auto& f : format->searchPathsForPlugins (folders, true, false))
            if (rescanAll || (! list.isListingUpToDate (f, *format) && ! list.getBlacklistedFiles().contains (f)))
                files.add (f);
    }
    if (everywhere || ! files.isEmpty())
        startFiles (files);
}

void PluginScanner::startFiles (const juce::StringArray& files)
{
    if (isScanning())
        return;
    cancelled = false;
    failures.clear();
    done = 0;
    total = files.size();
    pool = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions {}.withNumberOfThreads (3));
    for (auto& f : files)
        pool->addJob ([this, f] { scanOne (f); });
    startTimer (50);
}

void PluginScanner::cancel()
{
    cancelled = true;
    stopTimer();
    if (pool != nullptr)
        pool->removeAllJobs (true, 10000);
    pool.reset();
    results.clear();
}

void PluginScanner::scanOne (const juce::String& path)
{
    if (cancelled)
        return;

    auto result = std::make_unique<Result>();
    result->path = path;
    const juce::TemporaryFile output (".xml");
    juce::ChildProcess child;

    if (! child.start (juce::StringArray { executable.getFullPathName(), childFlag, path, output.getFile().getFullPathName() }, 0))
    {
        result->error = "Couldn't start the scanner";
    }
    else
    {
        const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (child.isRunning() && ! cancelled && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (15);

        if (child.isRunning())
        {
            child.kill();
            result->error = "Timed out";
        }
        else if (const auto xml = juce::parseXML (output.getFile()); xml != nullptr && xml->hasTagName ("SCAN"))
        {
            for (auto* e : xml->getChildIterator())
                if (auto d = std::make_unique<juce::PluginDescription>(); d->loadFromXml (*e))
                    result->types.add (d.release());
            if (result->types.isEmpty())
                result->error = xml->getStringAttribute ("error", "No plug-in found");
        }
        else
        {
            result->error = "Crashed";
        }
    }

    if (! cancelled)
    {
        const std::lock_guard lock (mutex);
        results.push_back (std::move (result));
    }
}

void PluginScanner::timerCallback()
{
    std::vector<std::unique_ptr<Result>> batch;
    {
        const std::lock_guard lock (mutex);
        batch.swap (results);
    }

    for (auto& r : batch)
    {
        ++done;
        if (r->error.isNotEmpty())
        {
            failures.add ({ r->path, r->error });
            list.addToBlacklist (r->path);
            continue;
        }
        for (auto& old : list.getTypes())
            if (old.fileOrIdentifier == r->path)
                list.removeType (old);
        list.removeFromBlacklist (r->path);
        for (auto* t : r->types)
            list.addType (*t);
    }

    if (! batch.empty() && onProgress)
        onProgress();

    if (done >= total)
    {
        stopTimer();
        pool.reset();
        if (onFinished)
            onFinished (failures);
    }
}

int PluginScanner::runChild (const juce::String& plugin, const juce::File& output)
{
   #if JUCE_WINDOWS
    // Fail quietly: no crash dialogs that would wait for a click nobody can make.
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
   #elif JUCE_MAC
    juce::Process::setDockIconVisible (false);
    for (auto s : { SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGFPE, SIGTRAP })
        std::signal (s, [] (int code) { _exit (128 + code); });
   #endif

    juce::XmlElement xml ("SCAN");
    for (auto& format : makeFormats())
    {
        if (! format->fileMightContainThisPluginType (plugin))
            continue;
        juce::OwnedArray<juce::PluginDescription> found;
        format->findAllTypesForFile (found, plugin);
        for (auto* d : found)
        {
            // Many plug-ins describe themselves in a file, so finding them proves nothing about loading
            // them. Do that here too, where a crash is harmless. (We don't offer instruments.)
            if (! d->isInstrument)
            {
                juce::String error;
                auto instance = format->createInstanceFromDescription (*d, 48000.0, 512, error);
                if (instance == nullptr)
                {
                    xml.setAttribute ("error", error.isNotEmpty() ? error : "Couldn't be opened");
                    continue;
                }
                instance.release(); // the process ends right here; no need to risk a hang in its destructor
            }
            xml.addChildElement (d->createXml().release());
        }
    }
    exitImmediately (xml.writeTo (output) ? 0 : 1);
}
