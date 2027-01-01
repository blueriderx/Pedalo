// The pictures of docs/ for the README: PedaloTests screenshots docs
// Drawn off screen with a made-up song, so nothing of this computer (devices, paths, names) gets into them.
#include "Harness.h"
#include "session/FactoryPresets.h"
#include "ui/MainComponent.h"
#include "Platform.h" // last: windows.h defines "small"

namespace
{
void pump (int ms)
{
    for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end; juce::Thread::sleep (2))
        dispatchPendingMessages();
}

bool write (const juce::File& f, const juce::AudioBuffer<float>& b)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = f.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

// shortcut: a copy of the one in Tests.cpp, which is static there.
std::vector<float> run (Engine& e, const std::vector<float>& in, int block)
{
    std::vector<float> l (in.size()), r (in.size());
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const float* i[] { in.data() + pos };
        float* o[] { l.data() + pos, r.data() + pos };
        e.process (i, 1, o, 2, (int) juce::jmin ((size_t) block, in.size() - pos));
    }
    return l;
}

/** Plucked notes, one per `every` seconds, louder and softer as a player would. */
juce::AudioBuffer<float> notes (double seconds, double every, double lowest, int seed)
{
    juce::AudioBuffer<float> b (2, (int) (seconds * 48000));
    b.clear();
    juce::Random r (seed);
    const int scale[] { 0, 3, 5, 7, 10, 12, 15 };
    for (double at = 0; at < seconds - 0.1; at += every * (r.nextFloat() < 0.25f ? 0.5 : 1))
    {
        if (r.nextFloat() < 0.12f)
            continue;
        const auto f = lowest * std::pow (2.0, scale[r.nextInt (7)] / 12.0);
        const auto level = 0.2f + 0.5f * r.nextFloat();
        for (int i = 0, from = (int) (at * 48000); from + i < b.getNumSamples() && i < 48000; ++i)
            for (int ch = 0; ch < 2; ++ch)
                b.addSample (ch, from + i, level * std::exp (-i / 9000.0f) * (float) std::sin (juce::MathConstants<double>::twoPi * f * i / 48000));
    }
    return b;
}
}

int screenshotsCommand (const juce::File& folder)
{
    folder.createDirectory();
    const auto data = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Pedalo " + juce::Uuid().toString());
    data.createDirectory();
    style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    auto good = true;
    {
        const AppFolders folders { data };
        factory::writePresets (folders.factoryPresets());
        const auto song = data.getChildFile ("Blues in A.wav"), one = data.getChildFile ("Take 1/Guitar.wav"), two = data.getChildFile ("Take 2/Guitar.wav"); // named after the folder
        one.getParentDirectory().createDirectory();
        two.getParentDirectory().createDirectory();
        write (song, notes (32, 0.25, 55, 3));
        write (one, notes (13, 0.25, 220, 5));
        write (two, notes (11, 0.5, 110, 8));

        Engine e;
        e.start ({ 48000, 64 });
        juce::AudioDeviceManager devices;
        juce::KnownPluginList list;
        PluginScanner scanner (list, {});
        Session s (e);
        s.loadDefault();
        MidiController midi (s);
        MainComponent m (s, devices, list, scanner, midi, folders);
        m.setSize (1320, 780);
        m.setToolsVisible (true);
        m.practice().newTake = [] { return juce::File ("C:\\Music\\Pedalo\\take"); }; // the recording view tells the folder
        const auto save = [&] (juce::Component& c, const juce::String& name)
        {
            m.notify (" "); // instead of the audio device
            pump (120);
            const auto f = folder.getChildFile (name + ".png");
            f.deleteFile();
            juce::FileOutputStream stream (f);
            good = juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.25f), stream) && good;
        };
        auto& p = e.practice;
        const auto names = factory::presetNames();
        m.selectPresetNumber (names.indexOf ("Plexi Rock"));
        pump (300);
        for (const auto& pattern : Rhythm::builtIn())
            if (pattern.stepsPerBeat == 4 && pattern.hits[(size_t) Drum::snare][4] > 0)
            {
                p.rhythm.setPattern (pattern);
                break;
            }
        e.bpm = 96;
        m.practice().load ({ song });
        for (int i = 0; i < 200 && ! p.player.isLoaded(); ++i)
            pump (50);
        for (auto [lane, file, at] : { std::tuple { 0, one, 2.0 }, { 1, two, 16.5 } })
        {
            auto arrived = false;
            p.player.loadTake (lane, file, at, 1, [&] (juce::String error) { arrived = true; good = good && error.isEmpty(); });
            for (int i = 0; i < 200 && ! arrived; ++i)
                pump (50);
        }
        p.player.seek (9.5);
        run (e, sine (110, 48000, 48000, 0.2f), 64); // an A for the tuner

        for (auto [lang, tag] : { std::pair { language::Choice::korean, "ko" }, { language::Choice::english, "en" } })
        {
            language::choose (lang);
            m.retranslate();
            pump (200);
            save (m, juce::String ("main-") + tag);
            m.showPractice (PracticePanel::recording);
            save (m, juce::String ("recording-") + tag);
            m.showPractice ({});
            PracticePanel rhythm (m.practice(), PracticePanel::rhythm);
            rhythm.setSize (760, 640);
            save (rhythm, juce::String ("rhythm-") + tag);
        }
        e.stop();
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    data.deleteRecursively();
    return good ? 0 : 1;
}
