#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <vector>
#include "MidiTrigger.h"

// Presets store these by name (typeIds in Session.cpp, same order).
enum class BlockType { gate, nam, eq, ir, plugin, mix,
                       compressor, wah, fuzz, overdrive, distortion, sustainer, phaser, chorus, tremolo, delay, reverb,
                       amp, cabinet,
                       studioCompressor, highGain, flanger, digitalDelay,
                       trebleBoost, transparentDrive, goldDrive, bluesDrive, orangeDistortion, opAmpFuzz, cleanBoost,
                       graphicEq, acoustic, vibrato, octaver, pitch, volume,
                       noiseReducer };

/** What plays the part of the amp, or of the cabinet: a file, or one that is built in. */
inline bool isAmp (BlockType t) noexcept { return t == BlockType::nam || t == BlockType::amp; }
inline bool isCabinet (BlockType t) noexcept { return t == BlockType::ir || t == BlockType::cabinet; }

/** Where a block sits: on the shared path, or on one of the two paths that a MixBlock joins again. */
enum class Lane { main, a, b };

struct AudioSpec
{
    double sampleRate = 48000.0;
    int maxBlock = 512;
    bool operator== (const AudioSpec&) const = default;
};

/** One value the user can turn. Written by the UI, read by the audio thread. */
struct BlockParam
{
    BlockParam (juce::String i, juce::String n, float lo, float hi, float def, juce::String u, float mid = 0, bool t = false)
        : id (std::move (i)), name (std::move (n)), unit (std::move (u)), min (lo), max (hi), defaultValue (def), skewMidPoint (mid), toggle (t), value (def) {}

    const juce::String id, name, unit;
    const float min, max, defaultValue, skewMidPoint;
    const bool toggle;
    juce::StringArray choices; // names of the values 0, 1, 2..., for a knob that clicks from one to the next
    std::atomic<float> value;

    /** Where its knob stands, 0 to 1, and back. */
    float position() const { return range().convertTo0to1 (get()); }
    void setPosition (float p) { set (toggle || ! choices.isEmpty() ? std::round (range().convertFrom0to1 (juce::jlimit (0.0f, 1.0f, p))) : range().convertFrom0to1 (juce::jlimit (0.0f, 1.0f, p))); }

    float get() const noexcept { return value.load (std::memory_order_relaxed); }
    void set (float v) noexcept { value.store (std::isfinite (v) ? juce::jlimit (min, max, v) : defaultValue, std::memory_order_relaxed); }

private:
    juce::NormalisableRange<float> range() const
    {
        juce::NormalisableRange<float> r (min, max);
        if (skewMidPoint > 0)
            r.setSkewForCentre (skewMidPoint);
        return r;
    }
};

/** How a block was set when a scene was stored. Plug-in knobs are kept by position (0 to 1), our own by value. */
struct BlockScene
{
    bool bypassed = false;
    std::map<juce::String, float> values;
    bool operator== (const BlockScene&) const = default;
};

/** A processor in the signal chain. Always stereo in, stereo out.

    Anything heavy (a new model, IR or plug-in) is done by building a *new* Block off the audio
    thread and swapping the chain, so a Block that is running never has its internals replaced. */
class Block
{
public:
    explicit Block (BlockType t) : type (t), uid (++nextUid()) {}
    virtual ~Block() = default;

    const BlockType type;
    int uid; // identity as seen by the UI; a replacement block takes over its predecessor's

    std::atomic<bool> bypassed { false };
    std::atomic<bool> faulted { false }; // produced NaN/Inf and was taken out of the signal path

    // Message thread only
    juce::File file;      // the .nam or IR in use (or wanted, if it couldn't be loaded)
    juce::String error;
    bool loading = false;
    Lane lane = Lane::main;   // the engine takes a copy along with the chain
    MidiTrigger midi;         // the footswitch that turns this block on and off
    std::map<juce::String, MidiTrigger> knobMidi; // the controllers that turn its knobs, by the knob's id
    static constexpr int numScenes = 4;
    std::array<std::optional<BlockScene>, numScenes> scenes;

    std::atomic<bool> rested { false }; // back in the chain after a while out of it, with echoes from before

    std::atomic<float> trimDb { 0 };   // at the output, set by AutoLevel
    std::atomic<float> peak { 0 };     // the loudest there since the last reset, while *metering
    const std::atomic<bool>* metering = nullptr;
    std::atomic<std::atomic<bool>*> wakeWanted { nullptr }; // the engine's, which outlives its blocks
    std::atomic<const std::atomic<bool>*> standingBy { nullptr };

    // ---- Knobs by id: our own, and those a plug-in shows on its card. Positions are 0 to 1.
    virtual bool hasKnob (const juce::String& id) const { return param (id) != nullptr; }
    virtual juce::String knobName (const juce::String& id) const { const auto* p = param (id); return p != nullptr ? p->name : id; }
    virtual void turnKnob (const juce::String& id, float position) { if (auto* p = param (id)) p->setPosition (position); }

    virtual BlockScene capture() const
    {
        BlockScene s { bypassed, {} };
        for (auto& p : params)
            s.values[p->id] = p->get();
        return s;
    }
    virtual void recall (const BlockScene& s)
    {
        bypassed = s.bypassed;
        for (auto& p : params)
            if (const auto it = s.values.find (p->id); it != s.values.end())
                p->set (it->second);
    }

    std::vector<std::unique_ptr<BlockParam>> params;

    BlockParam* param (juce::StringRef id) const
    {
        for (auto& p : params)
            if (p->id == id)
                return p.get();
        return nullptr;
    }

    virtual juce::String displayName() const = 0;
    virtual int latencySamples() const { return 0; }

    /** Loads `file`; runs on a background thread, before the block joins a chain. */
    virtual bool loadFile (const juce::File&, juce::String&) { return true; }

    virtual void saveExtra (juce::ValueTree&) {}

    const std::atomic<float>* tempo = nullptr; // beats per minute; set by the engine before the block plays

    const AudioSpec& spec() const noexcept { return currentSpec; }
    bool isPrepared() const noexcept { return prepared; }

    /** Never called while the audio thread can reach this block. */
    void prepareBlock (AudioSpec s)
    {
        currentSpec = s;
        dry.setSize (2, s.maxBlock);
        wet = bypassed ? 0.0f : 1.0f;
        trim = juce::Decibels::decibelsToGain (trimDb.load());
        prepare();
        prepared = true;
    }

    /** Audio thread. Handles click-free bypass and contains blocks that blow up. */
    void processBlock (juce::AudioBuffer<float>& buffer) noexcept
    {
        const auto n = buffer.getNumSamples();
        const auto target = bypassed.load (std::memory_order_relaxed) ? 0.0f : 1.0f;
        if (faulted.load (std::memory_order_relaxed) || (wet == 0.0f && target == 0.0f))
            return;
        if (const auto back = rested.load (std::memory_order_relaxed) && rested.exchange (false); back || wet == 0.0f)
            wake();

        for (int ch = 0; ch < 2; ++ch)
            dry.copyFrom (ch, 0, buffer, ch, 0, n);

        process (buffer);

        // Summing propagates NaN and Inf, so one check covers the whole buffer.
        float sum = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (auto* x = buffer.getReadPointer (ch), *end = x + n; x != end; ++x)
                sum += *x * 0.0f;
        if (! (sum == 0.0f))
        {
            faulted = true;
            for (int ch = 0; ch < 2; ++ch)
                buffer.copyFrom (ch, 0, dry, ch, 0, n);
            return;
        }

        if (const auto wanted = juce::Decibels::decibelsToGain (trimDb.load (std::memory_order_relaxed)); wanted != 1.0f || trim != 1.0f)
        {
            for (int ch = 0; ch < 2; ++ch)
                buffer.applyGainRamp (ch, 0, n, trim, wanted);
            trim = wanted;
        }
        if (metering != nullptr && metering->load (std::memory_order_relaxed))
            peak.store (juce::jmax (peak.load (std::memory_order_relaxed), buffer.getMagnitude (0, n)), std::memory_order_relaxed);

        if (wet != target)
        {
            const auto step = (float) (1.0 / (0.01 * currentSpec.sampleRate)) * (target > wet ? 1.0f : -1.0f);
            for (int i = 0; i < n; ++i)
            {
                wet = juce::jlimit (0.0f, 1.0f, wet + step);
                for (int ch = 0; ch < 2; ++ch)
                {
                    auto& s = buffer.getWritePointer (ch)[i];
                    const auto d = dry.getReadPointer (ch)[i];
                    s = d + wet * (s - d);
                }
            }
        }
    }

protected:
    virtual void prepare() = 0;
    virtual void process (juce::AudioBuffer<float>&) noexcept = 0;
    virtual void wake() noexcept {} // audio thread: switched on again after a pause; drop echoes from before it

    BlockParam& add (const char* id, const char* name, float lo, float hi, float def, const char* unit, float mid = 0)
    {
        return *params.emplace_back (std::make_unique<BlockParam> (id, name, lo, hi, def, unit, mid));
    }
    BlockParam& addToggle (const char* id, const char* name, bool def)
    {
        return *params.emplace_back (std::make_unique<BlockParam> (id, name, 0.0f, 1.0f, def ? 1.0f : 0.0f, "", 0.0f, true));
    }

    AudioSpec currentSpec;

private:
    static std::atomic<int>& nextUid() { static std::atomic<int> n { 0 }; return n; }
    juce::AudioBuffer<float> dry;
    float wet = 1.0f, trim = 1.0f;
    bool prepared = false;
};

using BlockPtr = std::shared_ptr<Block>;
