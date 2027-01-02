// Scenes, knobs on cards and by MIDI, levels, standby, setlists, backups and the plug-in packages. No network.
#include "Harness.h"
#include "session/Backup.h"
#include "session/FactoryPresets.h"
#include "ui/MainComponent.h"
#include <juce_cryptography/juce_cryptography.h>
#include "Platform.h" // last: windows.h

namespace
{
// shortcut: copies of the helpers in Tests.cpp, which are static there.
bool pumpUntil (std::function<bool()> done, int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (! done())
    {
        dispatchPendingMessages();
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        juce::Thread::sleep (2);
    }
    return true;
}
void pump (int ms) { pumpUntil ([] { return false; }, ms); }
struct TempFolder
{
    TempFolder() { folder.createDirectory(); }
    ~TempFolder() { folder.deleteRecursively(); }
    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (u8"Pedalo 테스트 ") + juce::Uuid().toString());
};
std::vector<float> run (Engine& e, const std::vector<float>& in, int block = 64)
{
    std::vector<float> l (in.size()), r (in.size());
    for (size_t pos = 0; pos + (size_t) block <= in.size(); pos += (size_t) block)
    {
        const float* i[] { in.data() + pos };
        float* o[] { l.data() + pos, r.data() + pos };
        e.process (i, 1, o, 2, block);
    }
    return l;
}
void settle (Engine& e)
{
    for (int i = 0; i < 4; ++i)
    {
        run (e, std::vector<float> (4800));
        pump (70);
    }
}
float peakOf (const std::vector<float>& v, size_t from = 0)
{
    float p = 0;
    for (size_t i = from; i < v.size(); ++i)
        p = juce::jmax (p, std::abs (v[i]));
    return p;
}
float db (float gain) { return juce::Decibels::gainToDecibels (gain, -150.0f); }

juce::PluginDescription fixtureDescription()
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, juce::String (TEST_FIXTURE_VST3));
    return found.isEmpty() ? juce::PluginDescription() : *found[0];
}

template <typename T>
T* findChild (juce::Component& c, std::function<bool (T&)> wanted)
{
    if (auto* t = dynamic_cast<T*> (&c); t != nullptr && wanted (*t))
        return t;
    for (auto* child : c.getChildren())
        if (auto* t = findChild<T> (*child, wanted))
            return t;
    return nullptr;
}

void savePicture (juce::Component& c, const juce::File& folder, const juce::String& name)
{
    if (folder == juce::File())
        return;
    folder.createDirectory();
    const auto f = folder.getChildFile (name + ".png");
    f.deleteFile();
    juce::FileOutputStream stream (f);
    juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), stream);
}
}

static void testLevels()
{
    Engine e;
    e.start ({ 48000, 64 });
    {
        // The limiter: nothing below the ceiling changes, nothing above gets through, and no clipping distortion
        const auto quiet = sine (200, 48000, 48000, 0.5f);
        run (e, quiet); // the chain fades in
        const auto same = run (e, quiet);
        checkNear (maxDifference (same, quiet), 0, 1e-5, "The limiter leaves ordinary levels alone");
        e.inputGainDb = 12;
        run (e, quiet);
        const auto limited = run (e, quiet);
        check (peakOf (limited) <= 0.97f, "A sound far too loud stays below the ceiling: " + juce::String (peakOf (limited), 3));
        const auto third = amplitude (limited, 600, 48000, 24000) / amplitude (limited, 200, 48000, 24000);
        e.limiterOn = false;
        run (e, quiet);
        const auto clipped = run (e, quiet);
        const auto harsh = amplitude (clipped, 600, 48000, 24000) / amplitude (clipped, 200, 48000, 24000);
        check (third < 0.05 && harsh > 4 * third, "... with far less distortion than clipping: " + juce::String (100 * third, 2) + " % third harmonic instead of " + juce::String (100 * harsh, 2) + " %");
        e.limiterOn = true;
        e.inputGainDb = 0;
        run (e, std::vector<float> (48000));
    }
    {
        Session s (e);
        const auto uid = s.add (BlockType::eq);
        s.find (uid)->param ("level")->set (-6.0206f);
        settle (e);
        // Standby
        e.standbyMinutes = 0.05f; // 3 s
        const auto played = sine (200, 48000, 48000, 0.3f);
        run (e, played);
        check (! e.isStandingBy(), "Awake while playing");
        run (e, std::vector<float> (48000 * 2));
        check (! e.isStandingBy(), "A pause shorter than that changes nothing");
        run (e, noise (48000 * 2, 0.0005f));
        check (e.isStandingBy(), "Standby after the time without playing, hiss or not");
        const auto back = run (e, played);
        check (! e.isStandingBy(), "Playing wakes it");
        checkNear (amplitude (back, 200, 48000, 24000), 0.15, 1e-3, "... and the blocks work again");
        check (peakOf ({ back.begin(), back.begin() + 480 }) > 0.1f, "... within the first 10 ms: " + juce::String (peakOf ({ back.begin(), back.begin() + 480 }), 3));
        run (e, std::vector<float> (48000 * 4));
        const auto asleep = e.isStandingBy();
        s.setBypassed (uid, true);
        run (e, std::vector<float> (640));
        check (asleep && ! e.isStandingBy(), "So does a change to the chain");
        e.standbyMinutes = 0;
        run (e, std::vector<float> (48000 * 5));
        check (! e.isStandingBy(), "Off means never");
        s.remove (uid);

        // Auto level: an amp that is far too loud, and a quiet pedal in front of it that must stay as it is
        const auto pedal = s.add (BlockType::overdrive), amp = s.add (BlockType::amp);
        const auto after = s.add (BlockType::eq);
        s.find (after)->param ("level")->set (12);
        settle (e);
        AutoLevel a (s);
        const auto guitar = [] (float level) { auto v = sine (110, 48000, 48000, level); const auto o = sine (330, 48000, 48000, level / 2); for (size_t i = 0; i < v.size(); ++i) v[i] = (v[i] + o[i]) * std::exp (-(float) (i % 24000) / 9000.0f); return v; };
        const auto measure = [&]
        {
            a.start();
            auto finished = false;
            for (int i = 0; i < 30 && ! finished; ++i)
            {
                run (e, guitar (0.3f));
                finished = a.update();
            }
            return finished;
        };
        a.start();
        run (e, std::vector<float> (48000 * 6));
        check (! a.update() && a.progress() < 0.05f, "Silence isn't measured");
        a.cancel();
        check (measure(), "It finishes after some playing");
        check (s.find (pedal)->trimDb == 0.0f, "What drives the amp is left alone");
        const auto loudness = [&] { run (e, guitar (0.3f)); const auto out = run (e, guitar (0.3f)); double sum = 0; for (auto x : out) sum += x * x; return 10 * std::log10 (sum / (double) out.size()); };
        const auto first = loudness();
        s.find (amp)->param ("master")->set (s.find (amp)->param ("master")->min + 0.4f * (s.find (amp)->param ("master")->max - s.find (amp)->param ("master")->min));
        s.find (after)->param ("level")->set (-12);
        settle (e);
        check (measure(), "... also for a quieter sound");
        const auto second = loudness();
        check (std::abs (first - second) < 2.5, "Loud and quiet presets come out alike: " + juce::String (first, 1) + " and " + juce::String (second, 1) + " dBFS");
        const auto level = e.chainLevelDb.load();
        const auto saved = s.toTree();
        e.chainLevelDb = 0;
        check (s.fromTree (saved) && pumpUntil ([&] { return ! s.isLoading(); }, 5000), "Saved with the preset");
        checkNear (e.chainLevelDb, level, 1e-3, "... including the level");
        a.undo();
        check (! a.canUndo(), "Undone");
    }
    e.stop();
}

static void testScenes (const juce::File& snapshots)
{
    using Kind = MidiTrigger::Kind;
    using M = juce::MidiMessage;
    TempFolder t;
    language::choose (language::Choice::korean);
    style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    const auto description = fixtureDescription();
    Engine e;
    e.start ({ 48000, 64 });
    {
        juce::AudioDeviceManager devices;
        juce::KnownPluginList list;
        list.addType (description);
        PluginScanner scanner (list, {});
        Session s (e);
        MidiController midi (s);
        const AppFolders folders { t.folder };
        folders.presets().createDirectory();
        const auto drive = s.add (BlockType::overdrive), delay = s.add (BlockType::delay), vst = s.addPlugin (description);
        check (pumpUntil ([&] { return ! s.isLoading(); }, 10000), "Everything is loaded");
        const auto plug = [&] { return std::dynamic_pointer_cast<PluginBlock> (s.find (vst)); };
        if (plug()->getInstance() == nullptr)
            return check (false, "The fixture plug-in loads");
        juce::AudioProcessorParameter* gain = nullptr;
        for (auto* p : plug()->getInstance()->getParameters())
            if (p->getName (20) == "Gain")
                gain = p;
        const auto gainId = PluginBlock::idOf (*gain);

        MainComponent m (s, devices, list, scanner, midi, folders);
        m.setSize (1240, 720);
        const auto card = [&] (int uid) { return findChild<BlockCard> (m, [&] (auto& c) { return c.block->uid == uid; }); };
        const auto knob = [&] (int uid, const juce::String& id) { return card (uid) == nullptr ? nullptr : findChild<style::Knob> (*card (uid), [&] (auto& k) { return k.getComponentID() == id; }); };

        // ---- Knobs of a plug-in on its card
        KnobPicker picker (s, vst);
        check (picker.numListed() >= 2, "The plug-in's parameters are offered: " + juce::String (picker.numListed()));
        picker.setFilter ("gai");
        check (picker.numListed() == 1, "... and found by name");
        const auto before = BlockCard::heightFor (*plug());
        picker.toggle (0);
        pump (60);
        check (plug()->shown.size() == 1 && knob (vst, gainId) != nullptr && BlockCard::heightFor (*plug()) > before, "The chosen one gets a knob on the card");
        if (knob (vst, gainId) == nullptr)
            return;
        knob (vst, gainId)->slider.setValue (0.8, juce::sendNotificationSync);
        checkNear (gain->getValue(), 0.8, 1e-4, "Turning it turns the plug-in");
        settle (e);
        gain->setValueNotifyingHost (0.25f);
        pump (400);
        checkNear (knob (vst, gainId)->slider.getValue(), 0.25, 1e-4, "... and it follows what the plug-in does");
        check (knob (vst, gainId)->slider.getTextFromValue (0.25).contains ("0.25"), "It shows the plug-in's own words: " + knob (vst, gainId)->slider.getTextFromValue (0.25));
        savePicture (picker, snapshots, "knob-picker");

        // ---- MIDI for knobs
        const auto send = [&] (int cc, int value) { midi.handleIncomingMidiMessage (nullptr, M::controllerEvent (1, cc, value)); pump (30); };
        midi.learn ({ true, drive, "drive" });
        send (11, 60);
        check (midi.learning().has_value(), "A single value of a controller isn't a move yet");
        send (11, 90);
        check (! midi.learning() && s.find (drive)->knobMidi["drive"] == MidiTrigger { Kind::cc, 1, 11 }, "An expression pedal is learned by moving it");
        const auto* p = s.find (drive)->param ("drive");
        send (11, 127);
        checkNear (p->get(), p->max, 1e-3, "Pedal down: the knob is at its end");
        send (11, 0);
        checkNear (p->get(), p->min, 1e-3, "Pedal up: at its start");
        send (11, 64);
        pump (100);
        checkNear (knob (drive, "drive")->slider.getValue(), p->get(), 0.06, "The knob on the card follows");
        midi.setKnobTrigger (vst, gainId, { Kind::cc, 1, 11 });
        send (11, 127);
        check (gain->getValue() > 0.99f && p->get() > p->max - 0.01f, "One pedal may turn several knobs, also of a plug-in");
        midi.setKnobTrigger (vst, gainId, {});

        // ---- Scenes
        s.find (drive)->param ("drive")->setPosition (0.2f);
        gain->setValueNotifyingHost (0.3f);
        s.setBypassed (delay, true);
        m.pressScene (0);
        check (s.hasScene (0) && ! s.hasScene (1) && s.currentScene() == 0, "A press on an empty scene stores the sound");
        s.find (drive)->param ("drive")->setPosition (0.9f);
        check (s.isSceneChanged(), "A turned knob is noticed");
        gain->setValueNotifyingHost (0.7f);
        s.setBypassed (delay, false);
        m.pressScene (1);
        m.pressScene (0);
        check (std::abs (s.find (drive)->param ("drive")->position() - 0.2f) < 0.01f && std::abs (gain->getValue() - 0.3f) < 0.01f && s.find (delay)->bypassed, "Back to the first: knobs, plug-in and switches");
        midi.setTrigger (MidiController::scene2, { Kind::cc, 1, 30 });
        send (30, 127);
        check (s.currentScene() == 1 && std::abs (gain->getValue() - 0.7f) < 0.01f && ! s.find (delay)->bypassed, "A footswitch changes the scene");
        midi.setTrigger (MidiController::scene3, { Kind::cc, 1, 31 });
        send (31, 127);
        check (! s.hasScene (2), "... but never stores one");
        pump (600);
        savePicture (m, snapshots, "scenes");
        {
            MidiPanel panel (midi, s);
            panel.setSize (560, 1500);
            savePicture (panel, snapshots, "midi-knobs");
        }
        {
            e.standbyMinutes = 0.01f;
            run (e, std::vector<float> (48000));
            check (e.isStandingBy(), "Standby with a plug-in");
            gain->setValueNotifyingHost (0.55f); // in its window, say, while nobody plays
            run (e, std::vector<float> (640));
            float saved = 0;
            if (const auto state = plug()->currentState(); state.getSize() > 0)
            {
                juce::AudioPluginFormatManager formats;
                formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
                juce::String error;
                if (const auto other = formats.createPluginInstance (description, 48000, 64, error))
                {
                    other->setStateInformation (state.getData(), (int) state.getSize());
                    for (auto* q : other->getParameters())
                        if (q->getName (20) == "Gain")
                            saved = q->getValue();
                }
            }
            checkNear (saved, 0.55, 1e-3, "A plug-in turned during standby is saved as it is");
            e.standbyMinutes = 0;
            gain->setValueNotifyingHost (0.7f);
            settle (e);
        }
        const auto one = folders.presets().getChildFile ("One.pedalo"), two = folders.presets().getChildFile ("Two.pedalo");
        check (s.savePreset (one), "Saved");
        m.pressScene (0);
        settle (e);
        s.clearScene (1);
        check (! s.hasScene (1) && s.savePreset (two), "Cleared");
        check (s.loadPreset (one) && pumpUntil ([&] { return ! s.isLoading(); }, 10000) && s.hasScene (0) && s.hasScene (1), "Scenes come back with the preset");
        {
            auto now = std::dynamic_pointer_cast<PluginBlock> (s.blocks()[2]);
            check (now != nullptr && now->shown.size() == 1 && s.blocks()[0]->knobMidi.size() == 1, "... and so do the plug-in's knobs and the MIDI for knobs");
            s.recallScene (0);
            check (now != nullptr && now->parameter (gainId) != nullptr && std::abs (now->parameter (gainId)->getValue() - 0.3f) < 0.01f, "... and they work");
        }

        // ---- Setlist
        auto& lists = m.getSetlists();
        lists.lists = { { juce::String (u8"공연"), { { "Opener", Setlists::pathFor (two, t.folder), -1 }, { "Solo & <song>", Setlists::pathFor (one, t.folder), 1 }, { "Gone", "Presets/Gone.pedalo", -1 } } } };
        lists.active = 0;
        m.setlistChanged();
        Setlists read;
        check (read.load (folders.setlists()) && read.active == 0 && read.lists.size() == 1 && read.lists[0].songs.size() == 3 && read.lists[0].songs[1].title == "Solo & <song>" && read.lists[0].songs[1].scene == 1, "Setlists are saved and read");
        m.stepPreset (1);
        check (lists.position == 0 && m.getCurrentPreset() == two, "Next starts with the first song");
        m.stepPreset (1);
        check (pumpUntil ([&] { return ! s.isLoading() && s.currentScene() == 1; }, 10000) && m.getCurrentPreset() == one, "... then the second, with its scene");
        check (std::abs (std::dynamic_pointer_cast<PluginBlock> (s.blocks()[2])->parameter (gainId)->getValue() - 0.7f) < 0.01f, "... which also reaches the plug-in that was still loading");
        m.stepPreset (1);
        check (m.getCurrentPreset() == one, "A missing preset leaves the sound as it is");
        m.stepPreset (1);
        check (lists.position == 0, "After the last comes the first");
        midi.handleIncomingMidiMessage (nullptr, M::programChange (1, 1));
        pump (50);
        check (lists.position == 1, "Program changes choose songs");
        {
            auto played = -1;
            SetlistPanel panel (lists, t.folder, { one, two }, [&] { return std::pair { one, 0 }; });
            panel.onPlay = [&] (int i) { played = i; };
            savePicture (panel, snapshots, "setlist");
            panel.addSong();
            check (lists.lists[0].songs.size() == 4 && lists.lists[0].songs[3].title == "One" && lists.lists[0].songs[3].scene == 0, "The present preset is added as a song");
            panel.setSize (360, 600);
            savePicture (panel, snapshots, "setlist-phone");
        }
        lists.active = -1;
        m.setlistChanged();
        m.stepPreset (1);
        check (m.getCurrentPreset() == one || m.getCurrentPreset() == two, "Without a list, presets as before");

        // ---- Sizes of the window
        for (auto width : { 820, 1240 })
        {
            m.setSize (width, 560);
            auto* last = findChild<SceneButton> (m, [] (auto& b) { return b.getButtonText().startsWith ("4"); });
            auto* tempo = findChild<style::Knob> (m, [] (auto& k) { return k.slider.getTitle() == "Output"; });
            check (last != nullptr && tempo != nullptr && tempo->getRight() <= last->getX() - 3 * 31 && tempo->getWidth() >= 105, "Scenes and knobs have room in a window " + juce::String (width) + " wide");
        }
        pump (100);
        m.setSize (820, 560);
        savePicture (m, snapshots, "scenes-small");
        m.setSize (390, 844);
        pump (50);
        savePicture (m, snapshots, "scenes-phone");
    }
    e.stop();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

static void testBackup()
{
    for (auto* good : { "settings.xml", "session.pedalo", "setlists.xml", "Presets/A.pedalo", "Presets/Band/B.pedalo" })
        check (backup::belongs (good), juce::String ("Belongs in a backup: ") + good);
    for (auto* bad : { "", "x.exe", "../settings.xml", "Presets/../../x.pedalo", "Presets\\..\\x.pedalo", "/settings.xml", "C:/x.pedalo", "Presets/a:b.pedalo", "Presets//x.pedalo", "plugins.xml", "Plugins/a.vst3", "Presets/x.pedalo/..", "Presets/.pedalo/x.exe" })
        check (! backup::belongs (bad), juce::String ("Refused: ") + bad);

    TempFolder a, b;
    const auto write = [] (const juce::File& f, const juce::String& s) { f.getParentDirectory().createDirectory(); f.replaceWithText (s); };
    write (a.folder.getChildFile ("settings.xml"), "<SETTINGS v=\"a\"/>");
    write (a.folder.getChildFile ("session.pedalo"), "<PEDALO/>");
    write (a.folder.getChildFile (juce::String (u8"Presets/한글 이름.pedalo")), "<PEDALO n=\"a\"/>");
    write (a.folder.getChildFile ("plugins.xml"), "<X/>");
    const auto zip = a.folder.getChildFile ("out.zip");
    check (backup::create (a.folder, zip).isEmpty() && zip.existsAsFile(), "A backup is written");

    write (b.folder.getChildFile ("settings.xml"), "<SETTINGS v=\"b\"/>");
    write (b.folder.getChildFile ("Presets/Mine.pedalo"), "<PEDALO n=\"b\"/>");
    check (! backup::applyPending (b.folder), "Nothing to restore");
    check (backup::prepareRestore (zip, b.folder).isEmpty(), "It is accepted on another computer");
    check (b.folder.getChildFile ("settings.xml").loadFileAsString().contains ("\"b\""), "... and changes nothing yet");
    backup::cancelRestore (b.folder);
    check (! backup::applyPending (b.folder), "Cancelled is cancelled");
    check (backup::prepareRestore (zip, b.folder).isEmpty() && backup::applyPending (b.folder), "Restored at the next start");
    check (b.folder.getChildFile ("settings.xml").loadFileAsString().contains ("\"a\"") && b.folder.getChildFile (juce::String (u8"Presets/한글 이름.pedalo")).existsAsFile()
               && b.folder.getChildFile ("Presets/Mine.pedalo").existsAsFile() && ! b.folder.getChildFile ("plugins.xml").exists(), "Settings and presets are there, the player's others stay");
    const auto safety = b.folder.getChildFile ("Backups").findChildFiles (juce::File::findFiles, false, "*.zip");
    check (safety.size() == 1 && ! backup::applyPending (b.folder), "What was there before is kept, and it happens once");
    check (safety.size() == 1 && backup::prepareRestore (safety[0], b.folder).isEmpty() && backup::applyPending (b.folder) && b.folder.getChildFile ("settings.xml").loadFileAsString().contains ("\"b\""), "... and can be restored itself");

    const auto evil = [&] (const juce::String& name, const juce::String& content, bool marked)
    {
        juce::ZipFile::Builder z;
        if (marked)
            z.addEntry (new juce::MemoryInputStream ("x", 1, true), 0, "pedalo-backup.txt", {});
        z.addEntry (new juce::MemoryInputStream (content.toRawUTF8(), content.getNumBytesAsUTF8(), true), 0, name, {});
        const auto f = a.folder.getChildFile ("evil.zip");
        f.deleteFile();
        juce::FileOutputStream out (f);
        z.writeToStream (out, nullptr);
        out.flush();
        return backup::prepareRestore (f, b.folder).isNotEmpty() && ! b.folder.getChildFile ("Restore").exists();
    };
    check (evil ("settings.xml", "<A/>", false), "A zip that isn't a backup is refused");
    check (evil ("../escape.pedalo", "<A/>", true) && ! b.folder.getSiblingFile ("escape.pedalo").exists(), "... and one that wants to write elsewhere");
    check (evil ("settings.xml", "not xml", true), "... and a damaged one");
    a.folder.getChildFile ("bad.zip").replaceWithText ("PK no");
    check (backup::prepareRestore (a.folder.getChildFile ("bad.zip"), b.folder).isNotEmpty(), "... and something that is no zip");
}

static void testPackages (const juce::File& snapshots)
{
    TempFolder t;
    const auto app = t.folder.getChildFile ("App"), own = t.folder.getChildFile ("Own");
    Packages p (app, own);
    juce::StringArray ids;
    int bundled = 0;
    for (auto& x : p.all())
    {
        ids.addIfNotAlreadyThere (x.id);
        bundled += x.bundled;
        check (x.url.startsWith ("https://github.com/") && x.project.startsWith ("https://") && x.source.startsWith ("https://") && x.licence.isNotEmpty() && x.korean.isNotEmpty() && x.english.isNotEmpty(), "Complete: " + x.name);
        check (! x.bundled || x.licence == "GPL-3.0" || x.licence == "AGPL-3.0", "Comes along only under a licence that allows it: " + x.name);
    }
    check (ids.size() == 20 && p.all().size() == 20 && bundled == 13 && p.links().size() == 10, "The list is complete: " + juce::String (p.all().size()));

    // A made-up package
    const auto zipOf = [] (std::initializer_list<std::pair<const char*, const char*>> files)
    {
        juce::ZipFile::Builder z;
        for (auto [name, text] : files)
            z.addEntry (new juce::MemoryInputStream (text, std::strlen (text), true), 5, name, {});
        juce::MemoryOutputStream out;
        z.writeToStream (out, nullptr);
        return out.getMemoryBlock();
    };
    auto served = zipOf ({ { "Thing-1.0/Thing.vst3/Contents/x86_64-win/Thing.vst3", "dll" }, { "Thing-1.0/Thing.vst3/Contents/Resources/a.txt", "a" }, { "Thing-1.0/setup.exe", "no" }, { "Other.vst3/Contents/x", "no" } });
    const auto describe = [&] { p.packages = { { "thing", "Thing", "1.0", "MIT", "https://x", "https://x", "https://github.com/x", juce::SHA256 (served).toHexString(), "k", "e", (juce::int64) served.getSize(), false, false, { "Thing" } } }; };
    describe();
    int status = 200;
    juce::String error = "-";
    p.onInstalled = [&] (const juce::String&, const juce::String& e) { error = e; };
    p.open = [&] (const juce::String&, int& s) -> std::unique_ptr<juce::InputStream> { s = status; return std::make_unique<juce::MemoryInputStream> (served, false); };
    const auto install = [&] { error = "-"; p.install ("thing"); return pumpUntil ([&] { return error != "-"; }, 10000); };
    const auto leftovers = [&] { return own.getNumberOfChildFiles (juce::File::findFilesAndDirectories); };

    check (install() && error.isEmpty() && p.placeOf (p.packages[0]) == Packages::Place::downloaded, "Downloaded, checked and unpacked " + error);
    check (own.getChildFile ("Thing.vst3/Contents/x86_64-win/Thing.vst3").loadFileAsString() == "dll" && leftovers() == 1, "Only the plug-in itself is kept");
    check (p.searchPath().toString().contains ("Own"), "Its folder is scanned");
    check (p.remove ("thing") && leftovers() == 0, "Removed");

    status = 404;
    check (install() && error.contains ("404") && leftovers() == 0, "A failed download says so");
    status = 200;
    served[40] = (char) (served[40] ^ 1);
    check (install() && error.isNotEmpty() && leftovers() == 0, "A file that differs by one bit is thrown away");
    served.append ("x", 1);
    check (install() && error.isNotEmpty() && leftovers() == 0, "... as is a longer one");
    served = zipOf ({ { "Thing.vst3/../../escape.txt", "no" }, { "Thing.vst3/Contents/a", "a" } });
    describe();
    check (install() && error.isNotEmpty() && leftovers() == 0 && ! t.folder.getChildFile ("escape.txt").exists(), "Nothing is written outside of the folder");
    served = zipOf ({ { "Readme.txt", "a" } });
    describe();
    check (install() && error.isNotEmpty() && leftovers() == 0, "An archive without the plug-in is an error");

    std::vector<Packages::Link> none;
    check (Packages::parse ("{\"packages\":[{\"id\":\"a\",\"url\":\"http://x\",\"sha256\":\"" + juce::String::repeatedString ("a", 64) + "\",\"size\":5,\"folders\":[\"A\"]}]}", none).empty()
               && Packages::parse ("{\"packages\":[{\"id\":\"a\",\"url\":\"https://x\",\"sha256\":\"" + juce::String::repeatedString ("a", 64) + "\",\"size\":5,\"folders\":[\"../A\"]}]}", none).empty(), "Unsafe entries of the list are ignored");

    if (snapshots != juce::File())
    {
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel (&look);
        for (auto choice : { language::Choice::korean, language::Choice::english })
        {
            language::choose (choice);
            Packages real (app, own);
            for (auto& x : real.all())
                if (x.bundled)
                    for (auto& f : x.folders)
                        app.getChildFile (f + ".vst3").createDirectory();
            PackagesPanel panel (real);
            panel.setSize (700, 1900);
            savePicture (panel, snapshots, "packages-" + language::toString (choice));
        }
        language::choose (language::Choice::korean);
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
}

/** Everything of the chain that undo looks after, as a preset has it. */
static juce::String written (Session& s)
{
    auto tree = s.toTree();
    tree.removeProperty ("scene", nullptr);
    return tree.toXmlString();
}

static void testUndo (const juce::File& snapshots)
{
    TempFolder t;
    language::choose (language::Choice::english);
    style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    const auto description = fixtureDescription();
    const auto models = juce::File (TEST_MODEL_DIR);
    Engine e;
    e.start ({ 48000, 64 });
    {
        Session s (e);
        s.loadDefault();
        const auto loaded = [&] { return pumpUntil ([&] { return ! s.isLoading(); }, 10000); };
        pump (150);
        check (! s.canUndo() && ! s.canRedo() && s.undo().isEmpty() && s.redo().isEmpty(), "Undo: nothing to undo in a fresh chain");

        // Every kind of change, and back through all of them and forward again
        std::vector<juce::String> was { written (s) }, words;
        const auto playOn = [&] { for (int i = 0; i < 10; ++i) run (e, std::vector<float> (640)), pump (3); }; // a plug-in takes a value in while it runs
        const auto did = [&] { loaded(); s.markStep(); was.push_back (written (s)); };
        const auto amp = s.blocks()[1]->uid, cab = s.blocks()[2]->uid;
        const auto drive = s.add (BlockType::overdrive, 1);      did();
        s.find (drive)->param ("drive")->set (s.find (drive)->param ("drive")->max); did();
        s.setBypassed (amp, true);                               did();
        s.move (drive, 3);                                       did();
        const auto plug = s.addPlugin (description, 1);          did();
        auto* loadedPlugin = dynamic_cast<PluginBlock*> (s.find (plug).get())->getInstance();
        if (loadedPlugin == nullptr)
            return check (false, "Undo: the fixture plug-in loads");
        juce::AudioProcessorParameter* gain = nullptr;
        for (auto* p : loadedPlugin->getParameters())
            if (p->getName (20) == "Gain")
                gain = p;
        s.setShown (plug, { { PluginBlock::idOf (*gain), "Gain" } }); did();
        gain->setValueNotifyingHost (0.25f);
        playOn();
        did();
        const auto nam = s.addFile (models.getChildFile ("wavenet.nam"), 1); did();
        s.loadFile (nam, models.getChildFile ("lstm.nam"));      did();
        s.storeScene (0);                                        did();
        s.remove (plug);                                         did();
        s.split();                                               did();
        s.move (drive, 99, Lane::b);                             did();
        s.unsplit (Lane::a);                                     did();
        s.remove (cab);                                          did();
        const auto n = was.size();
        auto right = true;
        for (size_t i = n - 1; i-- > 0;)
        {
            words.push_back (s.undo());
            playOn();
            pump (i % 3 == 0 ? 120 : 5); // what is seen in between mustn't become a step
            if (written (s) != was[i] || words.back().isEmpty() || s.isLoading())
            {
                right = false;
                std::cout << "  differs after undoing step " << i + 1 << ": " << words.back() << std::endl;
            }
        }
        check (right && ! s.canUndo() && s.undo().isEmpty(), "Undo: " + juce::String (n - 1) + " changes of every kind, one by one, at once");
        std::cout << "        " << juce::StringArray (words.data(), (int) words.size()).joinIntoString (" | ") << std::endl;
        right = true;
        for (size_t i = 1; i < n; ++i)
        {
            s.redo();
            playOn();
            pump (i % 3 == 0 ? 120 : 5);
            right = right && written (s) == was[i];
        }
        check (right && ! s.canRedo(), "Redo: all of them again");
        for (int i = 0; i < 5; ++i)
            s.undo();
        check (dynamic_cast<PluginBlock*> (s.find (plug).get())->getInstance() == loadedPlugin && std::abs (gain->getValue() - 0.25f) < 1e-3f, "Undo: a deleted plug-in is the same one again, not loaded anew");

        // A new change ends the redo
        s.setBypassed (drive, ! s.find (drive)->bypassed);
        s.markStep();
        check (! s.canRedo() && s.redo().isEmpty() && s.canUndo(), "Undo: after a new change there is nothing to redo");
    }
    {
        Session s (e);
        s.loadDefault();
        pump (150);
        const auto uid = s.add (BlockType::overdrive, 1);
        auto* p = s.find (uid)->param ("drive");
        const auto first = p->get();
        s.markStep();
        // Found by looking: one turn of a knob is one step
        for (int i = 1; i <= 8; ++i)
        {
            p->setPosition (0.1f * (float) i);
            pump (60);
        }
        pump (900);
        const auto last = p->get();
        s.undo();
        const auto once = p->get();
        s.redo();
        check (once == first && p->get() == last, "Undo: one turn of a knob is one step");
        s.undo();
        // A knob that follows a pedal stays where the foot is
        s.find (uid)->knobMidi["drive"] = MidiTrigger { MidiTrigger::Kind::cc, 1, 11 };
        pump (300);
        p->setPosition (0.9f);
        pump (900);
        check (s.canRedo(), "Undo: a knob moved by a pedal is no step");
        s.undo(); // the block
        s.redo();
        check (std::abs (p->position() - 0.9f) < 1e-3f, "... and isn't moved by undo");

        // While something loads
        const auto before = written (s);
        const auto added = s.addFile (models.getChildFile ("wavenet_a1_standard.nam"));
        check (s.isLoading() && s.canUndo(), "Undo: possible while a file is loading");
        pump (1);
        s.undo();
        pumpUntil ([] { return false; }, 1500);
        check (s.find (added) == nullptr && written (s) == before && ! s.isLoading(), "Undo: what was being loaded doesn't turn up later");

        // No more than so many, and none from another preset
        for (int i = 0; i < (int) Session::maxSteps + 20; ++i)
        {
            s.setBypassed (uid, i % 2 == 0);
            s.markStep();
        }
        int steps = 0;
        while (s.undo().isNotEmpty())
            ++steps;
        check (steps == (int) Session::maxSteps - 1, "Undo: " + juce::String (steps) + " steps are kept");
        const auto f = t.folder.getChildFile ("x.pedalo");
        s.savePreset (f);
        s.redo();
        s.loadPreset (f);
        pumpUntil ([&] { return ! s.isLoading(); }, 5000);
        pump (200);
        check (! s.canUndo() && ! s.canRedo(), "Undo: a preset begins a new history");
    }
    {
        // No click, and no echo from before
        Session s (e);
        const auto uid = s.add (BlockType::delay);
        s.markStep();
        settle (e);
        run (e, sine (200, 48000, 9600, 0.5f));
        s.remove (uid);
        settle (e);
        s.undo();
        pump (30);
        check (peakOf (run (e, std::vector<float> (96000))) < 1e-4f, "Undo: a delay comes back without the echoes of before");
    }
    {
        juce::AudioDeviceManager devices;
        juce::KnownPluginList list;
        PluginScanner scanner (list, {});
        Session s (e);
        s.loadDefault();
        MidiController midi (s);
        const AppFolders folders { t.folder };
        folders.presets().createDirectory();
        MainComponent m (s, devices, list, scanner, midi, folders);
        m.setSize (1240, 720);
        pump (200);
        const auto button = [&] (const juce::String& name) { return findChild<juce::TextButton> (m, [&] (auto& b) { return b.getTitle() == name; }); };
        auto *undo = button ("Undo"), *redo = button ("Redo");
        if (undo == nullptr || redo == nullptr)
            return check (false, "Undo: the buttons are there");
        check (undo->isVisible() && ! undo->isEnabled() && ! redo->isEnabled(), "Undo: the buttons are off while there is nothing to do");
        const auto uid = s.blocks()[1]->uid;
        s.remove (uid);
        pumpUntil ([&] { return undo->isEnabled(); }, 2000);
        check (undo->isEnabled() && findChild<BlockCard> (m, [&] (auto& c) { return c.block->uid == uid; }) == nullptr, "Undo: on after a block was deleted");
        undo->onClick();
        pump (120);
        check (s.find (uid) != nullptr && findChild<BlockCard> (m, [&] (auto& c) { return c.block->uid == uid; }) != nullptr && redo->isEnabled(), "Undo: the button brings its card back");
        const auto command = juce::ModifierKeys::commandModifier;
        m.keyPressed ({ 'y', command, 0 });
        const auto gone = s.find (uid) == nullptr;
        m.keyPressed ({ 'z', command, 0 });
        const auto there = s.find (uid) != nullptr;
        m.keyPressed ({ 'z', command | juce::ModifierKeys::shiftModifier, 0 });
        check (gone && there && s.find (uid) == nullptr, "Undo: Ctrl+Y, Ctrl+Z and Ctrl+Shift+Z");
        m.showPractice (PracticePanel::looper);
        pump (60);
        m.keyPressed ({ 'z', command, 0 });
        check (! undo->isVisible() && s.find (uid) == nullptr, "Undo: nothing changes while the chain is out of sight");
        m.goHome();
        pump (60);
        for (auto flowing : { false, true })
        {
            m.setFlowVisible (flowing);
            for (auto [w, h] : { std::pair { 820, 560 }, { 1240, 720 }, { 390, 800 } })
            {
                m.setSize (w, h);
                pump (80);
                auto clear = undo->isVisible() && redo->isVisible() && m.getLocalBounds().contains (redo->getBounds());
                for (auto* c : m.getChildren())
                    if (c != undo && c != redo && c->isVisible() && c != m.flowView())
                        clear = clear && ! c->getBounds().intersects (undo->getBounds().getUnion (redo->getBounds()));
                check (clear, juce::String ("Undo: the buttons have their place, ") + (flowing ? "diagram " : "cards ") + juce::String (w));
                savePicture (m, snapshots, juce::String ("undo-") + (flowing ? "flow-" : "cards-") + juce::String (w));
            }
        }
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void testRig (const juce::File& snapshots)
{
    testUndo (snapshots);
    testLevels();
    testScenes (snapshots);
    testBackup();
    testPackages (snapshots);
}
