#include <juce_audio_utils/juce_audio_utils.h>
#include "engine/PluginReaper.h"
#include "session/Backup.h"
#include "session/FactoryPresets.h"
#include "session/Updater.h"
#include "ui/MainComponent.h"

#if JUCE_WINDOWS
extern "C" __declspec (dllimport) int __stdcall AllowSetForegroundWindow (unsigned long);
#endif

class PedaloApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Pedalo"; }
    const juce::String getApplicationVersion() override { return PEDALO_VERSION; }
    /** One at a time: two would fight over the audio device and overwrite each other's session. But the plug-in scanner
        starts more, and a copy with a data folder of its own disturbs nobody. */
    bool moreThanOneInstanceAllowed() override
    {
        if (getCommandLineParameterArray().contains (PluginScanner::childFlag) || hasOwnDataFolder())
            return true;
       #if JUCE_WINDOWS
        AllowSetForegroundWindow (0xffffffff); // only the program just started may let the running one come to the front
       #endif
        return false;
    }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (rig == nullptr || rig->window == nullptr)
            return;
        if (rig->window->isMinimised())
            rig->window->setMinimised (false);
        rig->window->toFront (true);
    }

    void initialise (const juce::String&) override
    {
        const auto args = getCommandLineParameterArray();
        if (args.size() >= 3 && args[0] == PluginScanner::childFlag)
        {
            setApplicationReturnValue (PluginScanner::runChild (args[1].unquoted(), juce::File (args[2].unquoted())));
            quit();
            return;
        }

       #if JUCE_INTEL
        if (! juce::SystemStats::hasAVX2())
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Pedalo").withMessage (tr (u8"이 앱은 AVX2를 지원하는 CPU가 필요합니다.", u8"This app needs a CPU that supports AVX2.")).withButton ("OK", 0),
                                          [] (int) { quit(); });
            return;
        }
       #endif
       #if JUCE_ANDROID
        // Like the iPhone: phones stay upright, tablets (shorter side 600 dp or more) turn freely.
        if (const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay(); d != nullptr && juce::jmin (d->totalArea.getWidth(), d->totalArea.getHeight()) < 600)
            juce::Desktop::getInstance().setOrientationsEnabled (juce::Desktop::upright);
       #endif
        rig = std::make_unique<Rig>();
    }

    void shutdown() override
    {
        rig.reset();
        PluginReaper::collectAll();
        if (PluginReaper::anyPluginUsed())
            exitImmediately (getApplicationReturnValue());
    }

    void systemRequestedQuit() override
    {
        // Save first: from here on a misbehaving plug-in can only cost us its own clean-up.
        if (rig != nullptr)
            rig->save();
        exitWithin (10000);
        if (rig != nullptr)
            rig->main->finishRecording ([] { quit(); }); // the take's files closed and its Mix.wav written
        else
            quit();
    }

    void suspended() override
    {
        // Phones end background apps without asking: this is the last chance to save.
        if (rig != nullptr)
        {
            rig->save();
           #if JUCE_IOS || JUCE_ANDROID
            if (auto* d = rig->devices.getCurrentAudioDevice(); d == nullptr || ! d->isPlaying() || ! rig->engine.isRunning())
                rig->main->finishRecording ({});
           #endif
        }
    }

    void resumed() override
    {
        if (rig != nullptr)
            rig->saved = false; // so that what changes from now on is saved at the next suspend
    }

    bool backButtonPressed() override { return rig != nullptr && rig->main->closeSheet(); } // Android

private:
    struct Window : juce::DocumentWindow
    {
        explicit Window (juce::Component& content) : DocumentWindow ("Pedalo", style::background, allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentNonOwned (&content, true);
           #if JUCE_IOS || JUCE_ANDROID
            setFullScreen (true);
           #else
            setResizable (true, true);
            setResizeLimits (820, 560, 4000, 2000);
            // Room for the tools around the chain, if the screen has it
            auto width = 1320, height = 780;
            if (const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            {
                width = juce::jmin (width, d->userArea.getWidth() - 20);
                height = juce::jmin (height, d->userArea.getHeight() - 50);
            }
            centreWithSize (juce::jmax (820, width), juce::jmax (560, height));
           #endif
            setVisible (true);
            content.grabKeyboardFocus();
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

    static juce::String customDataFolder() { return juce::SystemStats::getEnvironmentVariable ("PEDALO_DATA_DIR", {}); }
    static bool hasOwnDataFolder() { return juce::File::isAbsolutePath (customDataFolder()); }
    static juce::File dataFolder()
    {
        if (hasOwnDataFolder())
            return juce::File (customDataFolder());
        const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        return base.getChildFile ("Application Support/Pedalo"); // base is ~/Library
       #else
        return base.getChildFile ("Pedalo");
       #endif
    }

    /** The running app. Members are destroyed bottom-up: window first, engine last. */
    struct Rig : private juce::Timer
    {
        Rig()
        {
            juce::LookAndFeel::setDefaultLookAndFeel (&look);
            const auto restored = backup::applyPending (folders.root); // before anything is read
            folders.presets().createDirectory();
            factory::writePresets (folders.factoryPresets());
           #if JUCE_IOS
            // The Files app hides an app's folder while it is empty, and that folder is how models and IRs get in.
            if (const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory); docs.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
                for (auto name : { "NAM", "IR" })
                    docs.getChildFile (name).createDirectory();
           #endif
            if (const auto xml = juce::parseXML (folders.plugins()))
                plugins.recreateFromXml (*xml);

            const auto audioState = juce::parseXML (folders.audio());
            const auto settings = juce::parseXML (folders.settings());
            const auto firstRun = settings == nullptr;
            language::choose (language::fromString (firstRun ? juce::String() : settings->getStringAttribute ("language")));
            session.setLightNam (! firstRun && settings->getBoolAttribute ("lightNam")); // before anything is loaded
            engine.limiterOn = firstRun || settings->getBoolAttribute ("limiter", true);
            engine.standbyMinutes = firstRun ? 10.0f : (float) juce::jlimit (0, 120, settings->getIntAttribute ("standbyMinutes", 10));
            engine.inputSemitones = firstRun ? 0.0f : (float) juce::jlimit (-12, 12, settings->getIntAttribute ("inputSemitones"));
            session.loadDefault();
            // Nobody wants a surprise feedback loop between a laptop's microphone and its speakers.
            engine.muted = firstRun || settings->getBoolAttribute ("muted");
            engine.inputChannel = firstRun ? 0 : juce::jmax (0, settings->getIntAttribute ("inputChannel"));
            const auto audioError = devices.initialise (2, 2, audioState.get(), true);
            devices.addAudioCallback (&engine);
           #if JUCE_ANDROID
            if (audioState == nullptr)
                shortenBuffer();
            // Without the microphone no device opens: ask, then open it again.
            if (! juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio))
                juce::RuntimePermissions::request (juce::RuntimePermissions::recordAudio, [this] (bool granted)
                {
                    if (! granted)
                        return;
                    const auto state = juce::parseXML (folders.audio());
                    devices.initialise (2, 2, state.get(), true);
                    if (state == nullptr)
                        shortenBuffer();
                });
           #endif

            // If the marker is still there, the last start died while restoring: don't walk into it again.
            const auto crashed = folders.loadingMarker().existsAsFile();
            if (crashed)
            {
                folders.session().copyFileTo (folders.root.getChildFile ("session-crashed.pedalo"));
                folders.loadingMarker().deleteFile();
            }
            else if (folders.session().existsAsFile())
            {
                folders.loadingMarker().create();
                restoring = true;
                session.loadPreset (folders.session());
            }

            if (const auto xml = juce::parseXML (folders.midi()))
                midi.fromXml (*xml);
            if (const auto xml = juce::parseXML (folders.practice()))
                engine.practice.fromTree (juce::ValueTree::fromXml (*xml));
            main = std::make_unique<MainComponent> (session, devices, plugins, scanner, midi, folders);
            main->setMuted (engine.muted);
            main->setZoom (firstRun ? 1.0f : (float) settings->getDoubleAttribute ("zoom", 1));
            main->setToolsVisible (firstRun || settings->getBoolAttribute ("tools", true));
            main->setFlowVisible (settings != nullptr && settings->getBoolAttribute ("flow", false));
            main->onLanguageChanged = [this] { saveSettings(); };
            main->onSaveAll = [this] { write(); };
            main->onQuitWanted = [] { JUCEApplication::getInstance()->systemRequestedQuit(); };
            if (Packages::isSupported())
            {
                packages = std::make_unique<Packages> (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("Plugins"), folders.packages());
                scanner.ownFolders = packages->searchPath();
                main->setPackages (packages.get());
                scanner.startOwn(); // does nothing unless there are new ones
            }
            if (Updater::isInstalledCopy())
            {
                updater = std::make_unique<Updater> (folders.root.getChildFile ("Updates"), PEDALO_VERSION);
                main->setUpdater (updater.get(), firstRun || settings->getBoolAttribute ("checkForUpdates", true));
                main->onUpdateSettingChanged = [this] { saveSettings(); };
                main->onUpdateStarted = [] { JUCEApplication::getInstance()->systemRequestedQuit(); };
            }
            window = std::make_unique<Window> (*main);

            if (crashed)
                main->notify (tr (u8"지난번에 플러그인을 불러오다 종료되어 기본 체인으로 시작했습니다. 이전 세션은 session-crashed.pedalo에 있습니다.", u8"Pedalo closed while loading a plug-in last time, so it started with the default chain. The previous session is in session-crashed.pedalo."));
            else if (audioError.isNotEmpty())
                main->notify (audioError);
            else if (restored)
                main->notify (tr (u8"백업에서 복원했습니다. 이전 상태는 Backups 폴더에 있습니다.", u8"The backup is restored. What was there before is in the folder Backups."));
            if (firstRun)
                main->showAudioSettings();
            startTimer (500);
        }

        ~Rig() override
        {
            stopTimer();
            save();
            main->closeEditors();
            devices.removeAudioCallback (&engine);
            devices.closeAudioDevice();
            window.reset();
            main.reset();
            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        }

       #if JUCE_ANDROID
        // JUCE opens Android devices with 40 or 100 ms, too long to play through. Until the player chooses, use the
        // smallest size of at least 256 samples and two of the device's bursts (the sizes offered are multiples of
        // one burst, and a stream that holds a single burst drops out all the time).
        // shortcut: 256 is a starting guess, not measured on a phone; tune it once real devices have been heard.
        void shortenBuffer()
        {
            if (auto* device = devices.getCurrentAudioDevice())
                for (const auto sizes = device->getAvailableBufferSizes(); const auto size : sizes)
                    if (size >= juce::jmax (256, 2 * sizes.getFirst()))
                    {
                        auto setup = devices.getAudioDeviceSetup();
                        setup.bufferSize = size;
                        devices.setAudioDeviceSetup (setup, true);
                        break;
                    }
        }
       #endif

        void save()
        {
            if (! std::exchange (saved, true))
            {
                folders.loadingMarker().deleteFile(); // not in write(), which also runs while a start may still fail
                write();
            }
        }

        void write()
        {
            // Still loading means the session file holds more than the chain does.
            if (! restoring)
                session.savePreset (folders.session());
            saveSettings();
            if (const auto xml = engine.practice.toTree().createXml())
                xml->writeTo (folders.practice());
        }

        void saveSettings()
        {
            juce::XmlElement settings ("SETTINGS");
            settings.setAttribute ("muted", engine.muted.load());
            settings.setAttribute ("inputChannel", engine.inputChannel.load());
            settings.setAttribute ("inputSemitones", juce::roundToInt (engine.inputSemitones.load()));
            settings.setAttribute ("lightNam", session.isNamLight());
            settings.setAttribute ("limiter", engine.limiterOn.load());
            settings.setAttribute ("standbyMinutes", juce::roundToInt (engine.standbyMinutes.load()));
            settings.setAttribute ("zoom", main != nullptr ? main->getZoom() : 1.0f);
            settings.setAttribute ("tools", main == nullptr || main->areToolsVisible());
            settings.setAttribute ("flow", main != nullptr && main->isFlowVisible());
            settings.setAttribute ("checkForUpdates", main == nullptr || main->checksForUpdates());
            settings.setAttribute ("language", language::toString (language::choice()));
            settings.writeTo (folders.settings());
        }

        void timerCallback() override
        {
            if (restoring && ! session.isLoading())
            {
                restoring = false;
                folders.loadingMarker().deleteFile();
            }
        }

        style::LookAndFeel look;
        const AppFolders folders { dataFolder() };
        juce::AudioDeviceManager devices;
        Engine engine;
        juce::KnownPluginList plugins;
        PluginScanner scanner { plugins, juce::File::getSpecialLocation (juce::File::currentExecutableFile) };
        Session session { engine };
        MidiController midi { session };
        std::unique_ptr<Updater> updater; // none in copies that weren't installed
        std::unique_ptr<Packages> packages;
        std::unique_ptr<MainComponent> main;
        std::unique_ptr<Window> window;
        bool restoring = false, saved = false;
    };

    std::unique_ptr<Rig> rig;
};

START_JUCE_APPLICATION (PedaloApplication)
