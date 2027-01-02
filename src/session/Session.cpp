#include "Session.h"
#include "Language.h"
#include "engine/PluginReaper.h"

static const char* const typeIds[] { "gate", "nam", "eq", "ir", "plugin", "mix",
                                       "compressor", "wah", "fuzz", "overdrive", "distortion", "sustainer", "phaser", "chorus", "tremolo", "delay", "reverb",
                                       "amp", "cabinet",
                                       "studioCompressor", "highGain", "flanger", "digitalDelay",
                                       "trebleBoost", "transparentDrive", "goldDrive", "bluesDrive", "orangeDistortion", "opAmpFuzz", "cleanBoost",
                                       "graphicEq", "acoustic", "vibrato", "octaver", "pitch", "volume",
                                       "noiseReducer" };
static constexpr int numTypes = (int) std::size (typeIds);
static const char* const laneIds[] { "", "a", "b" };

static void copySettings (const Block& from, Block& to)
{
    for (auto& p : from.params)
        if (auto* target = to.param (p->id))
            target->set (p->get());
    to.bypassed = from.bypassed.load();
    to.midi = from.midi;
    to.lane = from.lane;
    to.trimDb = from.trimDb.load();
    to.knobMidi = from.knobMidi;
    to.scenes = from.scenes;
    const auto* was = dynamic_cast<const PluginBlock*> (&from);
    auto* is = dynamic_cast<PluginBlock*> (&to);
    if (was == nullptr || is == nullptr)
        return;
    if (was->description.isDuplicateOf (is->description))
    {
        is->shown = was->shown;
        return;
    }
    // Another plug-in: its knobs are other knobs
    is->trimDb = 0.0f;
    is->knobMidi.clear();
    for (auto& s : is->scenes)
        if (s)
            s->values.clear();
}

Session::Session (Engine& e) : engine (e)
{
    juce::addDefaultFormatsToManager (formats);
    startTimerHz (20);
}

Session::~Session()
{
    stopTimer();
    loader.removeAllJobs (true, 20000);
}

//==============================================================================
BlockPtr Session::find (int uid) const
{
    const auto i = indexOf (uid);
    return i >= 0 ? chain[(size_t) i] : nullptr;
}

int Session::indexOf (int uid) const
{
    for (size_t i = 0; i < chain.size(); ++i)
        if (chain[i]->uid == uid)
            return (int) i;
    return -1;
}

BlockPtr Session::makeBlock (BlockType type) const
{
    switch (type)
    {
        case BlockType::gate:   return std::make_shared<GateBlock>();
        case BlockType::nam:
        {
            auto b = std::make_shared<NamBlock>();
            b->light = lightNam;
            return b;
        }
        case BlockType::eq:     return std::make_shared<EqBlock>();
        case BlockType::ir:     return std::make_shared<IrBlock>();
        case BlockType::mix:    return std::make_shared<MixBlock>();
        case BlockType::plugin: break;
        case BlockType::compressor: return std::make_shared<CompressorBlock>();
        case BlockType::wah:        return std::make_shared<WahBlock>();
        case BlockType::fuzz:       return std::make_shared<FuzzBlock>();
        case BlockType::overdrive:  return std::make_shared<OverdriveBlock>();
        case BlockType::distortion: return std::make_shared<DistortionBlock>();
        case BlockType::sustainer:  return std::make_shared<SustainerBlock>();
        case BlockType::phaser:     return std::make_shared<PhaserBlock>();
        case BlockType::chorus:     return std::make_shared<ChorusBlock>();
        case BlockType::tremolo:    return std::make_shared<TremoloBlock>();
        case BlockType::delay:      return std::make_shared<DelayBlock>();
        case BlockType::reverb:     return std::make_shared<ReverbBlock>();
        case BlockType::amp:        return std::make_shared<AmpBlock>();
        case BlockType::cabinet:    return std::make_shared<CabinetBlock>();
        case BlockType::studioCompressor: return std::make_shared<StudioCompressorBlock>();
        case BlockType::highGain:         return std::make_shared<HighGainBlock>();
        case BlockType::flanger:          return std::make_shared<FlangerBlock>();
        case BlockType::digitalDelay:     return std::make_shared<DigitalDelayBlock>();
        case BlockType::trebleBoost:      return std::make_shared<TrebleBoostBlock>();
        case BlockType::transparentDrive: return std::make_shared<TransparentDriveBlock>();
        case BlockType::goldDrive:        return std::make_shared<GoldDriveBlock>();
        case BlockType::bluesDrive:       return std::make_shared<BluesDriveBlock>();
        case BlockType::orangeDistortion: return std::make_shared<OrangeDistortionBlock>();
        case BlockType::opAmpFuzz:        return std::make_shared<OpAmpFuzzBlock>();
        case BlockType::cleanBoost:       return std::make_shared<CleanBoostBlock>();
        case BlockType::graphicEq:        return std::make_shared<GraphicEqBlock>();
        case BlockType::acoustic:         return std::make_shared<AcousticBlock>();
        case BlockType::vibrato:          return std::make_shared<VibratoBlock>();
        case BlockType::octaver:          return std::make_shared<OctaverBlock>();
        case BlockType::pitch:            return std::make_shared<PitchBlock>();
        case BlockType::volume:           return std::make_shared<VolumeBlock>();
        case BlockType::noiseReducer:     return std::make_shared<NoiseReducerBlock>();
    }
    jassertfalse;
    return std::make_shared<EqBlock>();
}

BlockPtr Session::makePluginPlaceholder (const juce::PluginDescription& d, juce::MemoryBlock state) const
{
    auto b = std::make_shared<PluginBlock> (d, std::move (state));
    b->loading = true;
    return b;
}

void Session::insert (BlockPtr b, int index)
{
    const auto at = index < 0 ? chain.size() : juce::jmin (chain.size(), (size_t) index);
    chain.insert (chain.begin() + (std::ptrdiff_t) at, std::move (b));
    tidy();
    changed (true);
}

/** Restores the order that the engine relies on: shared, lane A, lane B, mix, shared. */
void Session::tidy()
{
    const auto mix = std::find_if (chain.begin(), chain.end(), [] (auto& b) { return b->type == BlockType::mix; });
    if (mix == chain.end())
    {
        for (auto& b : chain)
            b->lane = Lane::main;
        return;
    }
    (*mix)->lane = Lane::main;
    const auto rank = [&, at = mix->get()] (const Block& b, bool after) { return b.lane == Lane::a ? 1 : b.lane == Lane::b ? 2 : &b == at ? 3 : after ? 4 : 0; };
    std::vector<std::pair<int, BlockPtr>> ranked;
    auto after = false;
    for (auto& b : chain)
    {
        if (b->type == BlockType::mix && b != *mix)
            continue; // one is all we do
        ranked.emplace_back (rank (*b, after), b);
        after = after || b == *mix;
    }
    std::stable_sort (ranked.begin(), ranked.end(), [] (auto& x, auto& y) { return x.first < y.first; });
    chain.clear();
    for (auto& r : ranked)
        chain.push_back (std::move (r.second));
}

void Session::replace (int uid, BlockPtr next)
{
    const auto i = indexOf (uid);
    if (i < 0)
        return;
    next->uid = uid;
    chain[(size_t) i] = std::move (next);
    changed (true);
}

void Session::changed (bool structure)
{
    if (switching && ! isLoading())
    {
        switching = false;
        structure = true;
        markStep(); // where the history of this preset begins
    }
    if (structure && ! switching)
        engine.setChain (chain);
    engine.wake();
    alignLanes(); // last: a plug-in only knows its latency once setChain has prepared it
    sendChangeMessage();
}

bool Session::isLoading() const
{
    return std::any_of (chain.begin(), chain.end(), [] (auto& b) { return b->loading; });
}

int Session::chainLatencySamples() const
{
    const auto m = mixer();
    const auto lanes = m == nullptr ? 0 : m->bypassed ? laneLatency (Lane::a) : juce::jmax (laneLatency (Lane::a), laneLatency (Lane::b));
    return laneLatency (Lane::main) + lanes;
}

int Session::laneLatency (Lane lane) const
{
    int total = 0;
    for (auto& b : chain)
        if (b->lane == lane && ! b->bypassed && ! b->faulted)
            total += b->latencySamples();
    return total;
}

void Session::alignLanes()
{
    if (const auto m = mixer())
    {
        const auto a = laneLatency (Lane::a), b = laneLatency (Lane::b), slowest = juce::jmax (a, b);
        if (m->delayOf (0) != slowest - a || m->delayOf (1) != slowest - b)
        {
            m->setDelays (slowest - a, slowest - b);
            sendChangeMessage();
        }
    }
}

std::shared_ptr<MixBlock> Session::mixer() const
{
    for (auto& b : chain)
        if (b->type == BlockType::mix)
            return std::static_pointer_cast<MixBlock> (b);
    return nullptr;
}

int Session::split()
{
    if (const auto m = mixer())
        return m->uid;
    markStep();
    const juce::ScopedValueSetter<int> still (quiet, quiet + 1); // one step, with the block that is added
    int first = -1, last = -1;
    for (int i = 0; i < (int) chain.size(); ++i)
        if (isAmp (chain[(size_t) i]->type))
            first = last = i;
    for (int i = juce::jmax (0, first); i < (int) chain.size(); ++i)
        if (isCabinet (chain[(size_t) i]->type))
            last = i;
    if (first < 0)
        first = last;
    for (int i = first; i >= 0 && i <= last; ++i)
        chain[(size_t) i]->lane = Lane::a;
    return add (BlockType::mix, last < 0 ? -1 : last + 1);
}

void Session::unsplit (Lane keep)
{
    if (mixer() == nullptr)
        return;
    markStep();
    const auto dropped = [keep] (auto& b) { return b->type == BlockType::mix || (keep != Lane::main && b->lane != Lane::main && b->lane != keep); };
    for (auto& b : chain)
        if (dropped (b))
            requests.erase (b->uid);
    chain.erase (std::remove_if (chain.begin(), chain.end(), dropped), chain.end());
    tidy();
    changed (true);
}

int Session::usualPlace (BlockType type, Lane lane) const
{
    switch (type)
    {
        case BlockType::gate: case BlockType::noiseReducer: // in front of a gate: after one there would be silence to learn from
            return 0;
        case BlockType::compressor: case BlockType::wah: case BlockType::fuzz: case BlockType::overdrive: case BlockType::distortion: case BlockType::sustainer:
        case BlockType::studioCompressor: case BlockType::highGain:
        case BlockType::trebleBoost: case BlockType::transparentDrive: case BlockType::goldDrive: case BlockType::bluesDrive: case BlockType::orangeDistortion:
        case BlockType::opAmpFuzz: case BlockType::cleanBoost: case BlockType::acoustic: case BlockType::octaver: case BlockType::pitch:
        case BlockType::volume:
            // In front of the amp. From the shared path, that is in front of an amp in a lane as well.
            for (auto matches : { isAmp, isCabinet })
                for (size_t i = 0; i < chain.size(); ++i)
                    if (matches (chain[i]->type) && (lane == Lane::main || chain[i]->lane == lane))
                        return (int) i;
            return -1;
        case BlockType::amp:
            for (size_t i = 0; i < chain.size(); ++i)
                if (isCabinet (chain[i]->type) && chain[i]->lane == lane)
                    return (int) i;
            return -1;
        case BlockType::cabinet:
            for (size_t i = chain.size(); i-- > 0;)
                if (isAmp (chain[i]->type) && chain[i]->lane == lane)
                    return (int) i + 1;
            return -1;
        default:
            return -1;
    }
}

//==============================================================================
int Session::add (BlockType type, int index, Lane lane)
{
    markStep();
    auto b = makeBlock (type);
    b->lane = lane;
    const auto uid = b->uid;
    insert (std::move (b), index);
    return uid;
}

int Session::addPlugin (const juce::PluginDescription& d, int index, Lane lane)
{
    markStep();
    auto b = makePluginPlaceholder (d, {});
    b->lane = lane;
    const auto uid = b->uid;
    insert (std::move (b), index);
    instantiate (uid);
    return uid;
}

int Session::addFile (const juce::File& f, int index, Lane lane)
{
    if (! isModelFile (f) && ! isImpulseFile (f))
        return 0;
    const auto uid = add (isModelFile (f) ? BlockType::nam : BlockType::ir, index, lane);
    loadFile (uid, f);
    return uid;
}

void Session::remove (int uid)
{
    if (const auto i = indexOf (uid); i >= 0)
    {
        if (chain[(size_t) i]->type == BlockType::mix)
        {
            unsplit (Lane::main);
            return;
        }
        markStep();
        chain.erase (chain.begin() + i);
        requests.erase (uid);
        changed (true);
    }
}

void Session::move (int uid, int newIndex, Lane lane)
{
    const auto from = indexOf (uid);
    if (from < 0 || chain[(size_t) from]->type == BlockType::mix)
        return;
    markStep();
    const auto before = chain;
    auto b = chain[(size_t) from];
    const auto oldLane = std::exchange (b->lane, lane);
    chain.erase (chain.begin() + from);
    newIndex = juce::jlimit (0, (int) chain.size(), newIndex);
    chain.insert (chain.begin() + newIndex, b);
    tidy();
    if (chain != before || b->lane != oldLane)
        changed (true);
}

bool Session::canStep (int uid, int direction) const
{
    const auto b = find (uid);
    if (b == nullptr || b->type == BlockType::mix)
        return false;
    return b->lane != Lane::main || (direction < 0 ? chain.front() != b : chain.back() != b);
}

void Session::step (int uid, int direction)
{
    if (! canStep (uid, direction))
        return;
    const auto b = find (uid);
    const auto i = indexOf (uid), next = i + direction, size = (int) chain.size();
    if (juce::isPositiveAndBelow (next, size) && chain[(size_t) next]->lane == b->lane && chain[(size_t) next]->type != BlockType::mix)
    {
        move (uid, next, b->lane);
        return;
    }
    // Out of a lane, or over both of them: before the first block of the split, or after the mix.
    int first = 0;
    while (chain[(size_t) first]->lane == Lane::main && chain[(size_t) first]->type != BlockType::mix)
        ++first;
    const auto mix = indexOf (mixer()->uid);
    if (direction < 0)
        move (uid, first);
    else
        move (uid, mix); // the block itself comes before the mix, so among the others this is just after it
}

void Session::setBypassed (int uid, bool shouldBypass)
{
    if (auto b = find (uid))
    {
        markStep();
        if (b->faulted)
        {
            reload (uid);
            return;
        }
        b->bypassed = shouldBypass;
        engine.wake();
        alignLanes();
        sendChangeMessage();
    }
}

void Session::setShown (int uid, std::vector<PluginBlock::Shown> shown)
{
    const auto b = std::dynamic_pointer_cast<PluginBlock> (find (uid));
    if (b == nullptr)
        return;
    markStep();
    shown.resize (juce::jmin (shown.size(), (size_t) PluginBlock::maxShown));
    b->shown = std::move (shown);
    std::erase_if (b->knobMidi, [&] (auto& k) { return ! b->hasKnob (k.first); });
    for (auto& s : b->scenes)
        if (s)
            std::erase_if (s->values, [&] (auto& v) { return ! b->hasKnob (v.first); });
    sendChangeMessage();
}

//==============================================================================
bool Session::hasScene (int i) const
{
    return juce::isPositiveAndBelow (i, Block::numScenes) && std::any_of (chain.begin(), chain.end(), [i] (auto& b) { return b->scenes[(size_t) i].has_value(); });
}

void Session::storeScene (int i)
{
    if (! juce::isPositiveAndBelow (i, Block::numScenes))
        return;
    markStep();
    for (auto& b : chain)
        b->scenes[(size_t) i] = b->capture();
    scene = i;
    sendChangeMessage();
}

void Session::recallScene (int i)
{
    if (! hasScene (i))
        return;
    markStep();
    for (auto& b : chain) // blocks added since it was stored stay as they are
        if (const auto& s = b->scenes[(size_t) i])
            b->recall (*s);
    scene = i;
    engine.wake();
    alignLanes();
    sendChangeMessage();
}

void Session::clearScene (int i)
{
    if (! hasScene (i))
        return;
    markStep();
    for (auto& b : chain)
        b->scenes[(size_t) i].reset();
    if (scene == i)
        scene = -1;
    sendChangeMessage();
}

bool Session::isSceneChanged() const
{
    return scene >= 0 && std::any_of (chain.begin(), chain.end(), [this] (auto& b)
    {
        const auto& s = b->scenes[(size_t) scene];
        if (! s)
            return true;
        const auto now = b->capture();
        if (now.bypassed != s->bypassed)
            return true;
        return std::any_of (now.values.begin(), now.values.end(), [&] (auto& v) // a plug-in may round what it is given
        {
            const auto it = s->values.find (v.first);
            return it != s->values.end() && std::abs (it->second - v.second) > 1e-3f;
        });
    });
}

//==============================================================================
void Session::loadFile (int uid, const juce::File& f)
{
    auto block = find (uid);
    if (block == nullptr || (block->type != BlockType::nam && block->type != BlockType::ir))
        return;

    const auto request = requests[uid] = ++nextRequest;
    block->loading = true;
    block->error.clear();
    sendChangeMessage();

    // Everything slow happens on the loader thread: parsing, resampling, prewarming.
    loader.addJob ([weak = juce::WeakReference<Session> (this), next = makeBlock (block->type), spec = engine.getSpec(), uid, request, f]() mutable
    {
        juce::String error;
        const auto ok = f.existsAsFile() ? next->loadFile (f, error) : (error = tr (u8"파일을 찾을 수 없습니다", u8"File not found"), false);
        if (ok)
            next->prepareBlock (spec);

        juce::MessageManager::callAsync ([weak, next = std::move (next), ok, error, uid, request, f]
        {
            if (weak == nullptr)
                return;
            auto& s = *weak;
            auto old = s.find (uid);
            if (old == nullptr || s.requests[uid] != request)
                return;

            if (ok)
            {
                copySettings (*old, *next);
                next->file = f;
                s.replace (uid, next);
                if (auto* nam = dynamic_cast<NamBlock*> (next.get()); nam != nullptr && nam->light != s.lightNam && nam->getModel()->info().hasLight)
                    s.loadFile (uid, f); // the setting was changed meanwhile
                return;
            }

            old->loading = false;
            old->error = f.getFileName() + ": " + error;
            if (old->file == juce::File())
                old->file = f; // nothing else to show, and saving the preset must not forget it
            s.changed (false);
        });
    });
}

void Session::setLightNam (bool light)
{
    if (std::exchange (lightNam, light) == light)
        return;
    for (auto& b : Engine::Blocks (chain))
        if (auto* nam = dynamic_cast<NamBlock*> (b.get()); nam != nullptr && ! nam->loading && nam->getModel() != nullptr && nam->getModel()->info().hasLight)
            loadFile (b->uid, b->file);
}

juce::Array<juce::File> Session::filesBeside (const Block& block)
{
    if (block.file == juce::File())
        return {};
    auto files = block.file.getParentDirectory().findChildFiles (juce::File::findFiles, false, block.type == BlockType::nam ? "*.nam" : "*.wav;*.aif;*.aiff;*.flac");
    struct Natural
    {
        static int compareElements (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()); }
    } order;
    files.sort (order);
    return files;
}

void Session::stepFile (int uid, int direction)
{
    auto block = find (uid);
    if (block == nullptr)
        return;
    const auto files = filesBeside (*block);
    if (files.isEmpty())
        return;

    // While stepping quickly, continue from the newest request rather than from what's playing.
    const auto wanted = stepping.first == uid && block->loading ? stepping.second : block->file;
    const auto i = files.indexOf (wanted);
    const auto next = files[i < 0 ? 0 : (i + direction + files.size()) % files.size()];
    stepping = { uid, next };
    loadFile (uid, next);
}

void Session::reload (int uid)
{
    auto old = find (uid);
    if (old == nullptr)
        return;

    if (auto* p = dynamic_cast<PluginBlock*> (old.get()))
    {
        auto next = makePluginPlaceholder (p->description, p->currentState());
        copySettings (*old, *next);
        next->bypassed = false; // reloading is asking for it to work
        replace (uid, std::move (next));
        instantiate (uid);
        return;
    }

    auto next = makeBlock (old->type);
    copySettings (*old, *next);
    next->file = old->file;
    replace (uid, next);
    if (next->file != juce::File())
        loadFile (uid, next->file);
}

void Session::changePlugin (int uid, const juce::PluginDescription& d)
{
    const auto old = std::dynamic_pointer_cast<PluginBlock> (find (uid));
    if (old == nullptr)
        return;
    if (d.isDuplicateOf (old->description))
    {
        if (old->getInstance() == nullptr && ! old->loading) // choosing the one that failed is asking for another try
            reload (uid);
        return;
    }
    old->loading = true;
    old->error.clear();
    sendChangeMessage();
    instantiate (uid, d);
}

void Session::instantiate (int uid, std::optional<juce::PluginDescription> other)
{
    // Creating a plug-in can block the message thread for seconds: let "loading" be drawn first.
    juce::Timer::callAfterDelay (40, [weak = juce::WeakReference<Session> (this), uid, other = std::move (other)]
    {
        if (weak != nullptr)
            weak->instantiateNow (uid, other);
    });
}

void Session::instantiateNow (int uid, const std::optional<juce::PluginDescription>& other)
{
    auto block = std::dynamic_pointer_cast<PluginBlock> (find (uid));
    if (block == nullptr || ! block->loading) // not wanted any more
        return;

    const auto request = requests[uid] = ++nextRequest;
    const auto spec = engine.getSpec();
    formats.createPluginInstanceAsync (other.value_or (block->description), spec.sampleRate, spec.maxBlock,
        [weak = juce::WeakReference<Session> (this), uid, request, other] (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
        {
            if (weak == nullptr)
                return;
            auto& s = *weak;
            auto old = std::dynamic_pointer_cast<PluginBlock> (s.find (uid));
            if (old == nullptr || s.requests[uid] != request)
                return;

            auto problem = error;
            if (instance != nullptr && ! PluginBlock::configureLayout (*instance))
            {
                problem = tr (u8"오디오 이펙트가 아닙니다", u8"Not an audio effect");
                instance.reset();
            }
            if (instance == nullptr)
            {
                old->loading = false;
                old->error = problem.isNotEmpty() ? problem : tr (u8"플러그인을 불러올 수 없습니다", u8"The plug-in couldn't be loaded");
                if (other.has_value())
                    old->error = other->name + ": " + old->error; // the card still has the old name
                s.changed (false);
                return;
            }
            auto next = other.has_value() ? std::make_shared<PluginBlock> (*other, juce::MemoryBlock(), std::move (instance))
                                          : std::make_shared<PluginBlock> (old->description, old->currentState(), std::move (instance));
            copySettings (*old, *next);
            s.replace (uid, std::move (next));
        });
}

//==============================================================================
juce::ValueTree Session::toTree()
{
    juce::ValueTree tree ("PEDALO");
    // Older versions would play both lanes one after the other, so don't let them try.
    tree.setProperty ("version", mixer() != nullptr ? 2 : 1, nullptr);
    tree.setProperty ("inputGain", engine.inputGainDb.load(), nullptr);
    tree.setProperty ("outputGain", engine.outputGainDb.load(), nullptr);
    tree.setProperty ("bpm", engine.bpm.load(), nullptr);
    if (engine.chainLevelDb != 0.0f)
        tree.setProperty ("chainLevel", engine.chainLevelDb.load(), nullptr);
    if (scene >= 0)
        tree.setProperty ("scene", scene, nullptr);

    for (auto& b : chain)
    {
        juce::ValueTree t ("BLOCK");
        t.setProperty ("type", typeIds[(int) b->type], nullptr);
        t.setProperty ("bypassed", b->bypassed.load(), nullptr);
        if (b->lane != Lane::main)
            t.setProperty ("lane", laneIds[(int) b->lane], nullptr);
        if (b->file != juce::File())
            t.setProperty ("file", b->file.getFullPathName(), nullptr);
        for (auto& p : b->params)
            t.setProperty (p->id, p->get(), nullptr);
        if (b->midi)
            t.setProperty ("midi", b->midi.toString(), nullptr);
        if (b->trimDb != 0.0f)
            t.setProperty ("autoTrim", b->trimDb.load(), nullptr);
        for (auto& [id, trigger] : b->knobMidi)
            t.appendChild (juce::ValueTree ("KNOB", { { "id", id }, { "midi", trigger.toString() } }), nullptr);
        for (size_t i = 0; i < b->scenes.size(); ++i)
            if (const auto& s = b->scenes[i])
            {
                juce::ValueTree st ("SCENE", { { "index", (int) i }, { "bypassed", s->bypassed } });
                for (auto& [id, value] : s->values)
                    st.appendChild (juce::ValueTree ("VALUE", { { "id", id }, { "value", value } }), nullptr);
                t.appendChild (st, nullptr);
            }
        b->saveExtra (t);
        tree.appendChild (t, nullptr);
    }
    return tree;
}

bool Session::fromTree (const juce::ValueTree& tree)
{
    if (! tree.hasType ("PEDALO") || (int) tree["version"] > 2)
        return false;

    const auto number = [&tree] (const char* id, float lo, float hi, float def)
    {
        const auto v = (float) tree.getProperty (id, def);
        return std::isfinite (v) ? juce::jlimit (lo, hi, v) : def;
    };
    // The presets that come with the app have no gains: the player's stay as they are.
    engine.inputGainDb = number ("inputGain", -24, 24, engine.inputGainDb);
    engine.outputGainDb = number ("outputGain", -60, 12, engine.outputGainDb);
    engine.bpm = number ("bpm", 30, 300, 120);
    engine.chainLevelDb = number ("chainLevel", -40, 24, 0);
    scene = juce::jlimit (-1, Block::numScenes - 1, (int) tree.getProperty ("scene", -1));

    forgetSteps();
    chain.clear();
    requests.clear();
    std::vector<int> files, plugins;

    for (const auto t : tree)
    {
        const auto typeName = t["type"].toString();
        int type = 0;
        while (type < numTypes && typeName != typeIds[type])
            ++type;
        if (type == numTypes)
            continue; // from a newer version

        BlockPtr b;
        if ((BlockType) type == BlockType::plugin)
        {
            juce::PluginDescription d;
            if (const auto xml = juce::parseXML (t["plugin"].toString()); xml == nullptr || ! d.loadFromXml (*xml))
                continue;
            juce::MemoryBlock state;
            state.fromBase64Encoding (t["state"].toString());
            b = makePluginPlaceholder (d, std::move (state));
            plugins.push_back (b->uid);
        }
        else
        {
            b = makeBlock ((BlockType) type);
            if (const auto path = t["file"].toString(); juce::File::isAbsolutePath (path))
            {
                b->file = juce::File (path);
               #if JUCE_IOS
                // The app's container moves with every update: find files from Documents in today's one.
                if (const auto i = path.indexOf ("/Documents/"); ! b->file.exists() && i >= 0)
                    b->file = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (path.substring (i + 11));
               #endif
                b->loading = true;
                files.push_back (b->uid);
            }
        }
        for (auto& p : b->params)
            if (t.hasProperty (p->id))
                p->set ((float) t[juce::Identifier (p->id)]);
        b->bypassed = (bool) t["bypassed"];
        b->lane = t["lane"].toString() == "a" ? Lane::a : t["lane"].toString() == "b" ? Lane::b : Lane::main;
        b->midi = MidiTrigger::fromString (t["midi"].toString());
        if (const auto trim = (float) t["autoTrim"]; std::isfinite (trim))
            b->trimDb = juce::jlimit (-40.0f, 0.0f, trim);
        if (auto* p = dynamic_cast<PluginBlock*> (b.get()))
            p->loadExtra (t);
        for (const auto c : t)
        {
            if (c.hasType ("KNOB"))
            {
                const auto id = c["id"].toString();
                if (const auto trigger = MidiTrigger::fromString (c["midi"].toString()); trigger.kind == MidiTrigger::Kind::cc && b->hasKnob (id))
                    b->knobMidi[id] = trigger;
            }
            else if (const auto i = (int) c["index"]; c.hasType ("SCENE") && juce::isPositiveAndBelow (i, Block::numScenes))
            {
                BlockScene s { (bool) c["bypassed"], {} };
                for (const auto v : c)
                    if (const auto value = (float) v["value"]; std::isfinite (value) && b->hasKnob (v["id"].toString()))
                        s.values[v["id"].toString()] = value;
                b->scenes[(size_t) i] = std::move (s);
            }
        }
        chain.push_back (std::move (b));
    }

    if (! hasScene (scene))
        scene = -1;
    tidy();
    switching = true;
    for (auto uid : files)
        loadFile (uid, find (uid)->file);
    for (auto uid : plugins)
        instantiate (uid);
    changed (true); // publishes straight away if there was nothing to load
    return true;
}

bool Session::savePreset (const juce::File& f)
{
    const auto xml = toTree().createXml();
    return xml != nullptr && f.getParentDirectory().createDirectory() && xml->writeTo (f); // writes via a temporary file
}

bool Session::loadPreset (const juce::File& f)
{
    const auto xml = juce::parseXML (f);
    return xml != nullptr && fromTree (juce::ValueTree::fromXml (*xml));
}

void Session::loadDefault()
{
    forgetSteps();
    chain.clear();
    requests.clear();
    for (auto type : { BlockType::gate, BlockType::amp, BlockType::cabinet })
        chain.push_back (makeBlock (type));
    scene = -1;
    engine.chainLevelDb = 0.0f;
    changed (true);
}

void Session::timerCallback()
{
    engine.collectGarbage();
    PluginReaper::collect();
    if (++ticks % 2 == 0)
        watchSteps();
    alignLanes(); // plug-ins may change their latency at any time
    for (auto& b : chain)
        if (b->faulted && b->error.isEmpty())
        {
            b->error = tr (u8"잘못된 신호(NaN)가 나와 우회했습니다. 전원 버튼을 누르면 다시 불러옵니다.", u8"Bypassed after producing an invalid signal (NaN). Press the power button to load it again.");
            sendChangeMessage();
        }
}
