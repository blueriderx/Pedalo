#include "Session.h"
#include "Language.h"
#include "engine/PluginReaper.h"

static const char* const typeIds[] { "gate", "nam", "eq", "ir", "plugin" };

static void copySettings (const Block& from, Block& to)
{
    for (auto& p : from.params)
        if (auto* target = to.param (p->id))
            target->set (p->get());
    to.bypassed = from.bypassed.load();
    to.midi = from.midi;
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
        case BlockType::nam:    return std::make_shared<NamBlock>();
        case BlockType::eq:     return std::make_shared<EqBlock>();
        case BlockType::ir:     return std::make_shared<IrBlock>();
        case BlockType::plugin: break;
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
    changed (true);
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
    }
    if (structure && ! switching)
        engine.setChain (chain);
    sendChangeMessage();
}

bool Session::isLoading() const
{
    return std::any_of (chain.begin(), chain.end(), [] (auto& b) { return b->loading; });
}

int Session::chainLatencySamples() const
{
    int total = 0;
    for (auto& b : chain)
        if (! b->bypassed)
            total += b->latencySamples();
    return total;
}

//==============================================================================
int Session::add (BlockType type, int index)
{
    auto b = makeBlock (type);
    const auto uid = b->uid;
    insert (std::move (b), index);
    return uid;
}

int Session::addPlugin (const juce::PluginDescription& d, int index)
{
    auto b = makePluginPlaceholder (d, {});
    const auto uid = b->uid;
    insert (std::move (b), index);
    instantiate (uid);
    return uid;
}

int Session::addFile (const juce::File& f, int index)
{
    if (! isModelFile (f) && ! isImpulseFile (f))
        return 0;
    const auto uid = add (isModelFile (f) ? BlockType::nam : BlockType::ir, index);
    loadFile (uid, f);
    return uid;
}

void Session::remove (int uid)
{
    if (const auto i = indexOf (uid); i >= 0)
    {
        chain.erase (chain.begin() + i);
        requests.erase (uid);
        changed (true);
    }
}

void Session::move (int uid, int newIndex)
{
    const auto from = indexOf (uid);
    if (from < 0)
        return;
    auto b = chain[(size_t) from];
    chain.erase (chain.begin() + from);
    newIndex = juce::jlimit (0, (int) chain.size(), newIndex);
    chain.insert (chain.begin() + newIndex, std::move (b));
    if (newIndex != from)
        changed (true);
}

void Session::setBypassed (int uid, bool shouldBypass)
{
    if (auto b = find (uid))
    {
        if (b->faulted)
        {
            reload (uid);
            return;
        }
        b->bypassed = shouldBypass;
        sendChangeMessage();
    }
}

//==============================================================================
void Session::loadFile (int uid, const juce::File& f)
{
    auto block = find (uid);
    if (block == nullptr || block->type == BlockType::plugin)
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

void Session::stepFile (int uid, int direction)
{
    auto block = find (uid);
    if (block == nullptr || block->file == juce::File())
        return;

    auto files = block->file.getParentDirectory().findChildFiles (juce::File::findFiles, false, block->type == BlockType::nam ? "*.nam" : "*.wav;*.aif;*.aiff;*.flac");
    if (files.isEmpty())
        return;

    struct Natural
    {
        static int compareElements (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()); }
    } order;
    files.sort (order);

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

void Session::instantiate (int uid)
{
    // Creating a plug-in can block the message thread for seconds: let "loading" be drawn first.
    juce::Timer::callAfterDelay (40, [weak = juce::WeakReference<Session> (this), uid]
    {
        if (weak != nullptr)
            weak->instantiateNow (uid);
    });
}

void Session::instantiateNow (int uid)
{
    auto block = std::dynamic_pointer_cast<PluginBlock> (find (uid));
    if (block == nullptr)
        return;

    const auto request = requests[uid] = ++nextRequest;
    const auto spec = engine.getSpec();
    formats.createPluginInstanceAsync (block->description, spec.sampleRate, spec.maxBlock,
        [weak = juce::WeakReference<Session> (this), uid, request] (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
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
                s.changed (false);
                return;
            }
            auto next = std::make_shared<PluginBlock> (old->description, old->currentState(), std::move (instance));
            copySettings (*old, *next);
            s.replace (uid, std::move (next));
        });
}

//==============================================================================
juce::ValueTree Session::toTree()
{
    juce::ValueTree tree ("PEDALO");
    tree.setProperty ("version", 1, nullptr);
    tree.setProperty ("inputGain", engine.inputGainDb.load(), nullptr);
    tree.setProperty ("outputGain", engine.outputGainDb.load(), nullptr);
    tree.setProperty ("bpm", engine.bpm.load(), nullptr);

    for (auto& b : chain)
    {
        juce::ValueTree t ("BLOCK");
        t.setProperty ("type", typeIds[(int) b->type], nullptr);
        t.setProperty ("bypassed", b->bypassed.load(), nullptr);
        if (b->file != juce::File())
            t.setProperty ("file", b->file.getFullPathName(), nullptr);
        for (auto& p : b->params)
            t.setProperty (p->id, p->get(), nullptr);
        if (b->midi)
            t.setProperty ("midi", b->midi.toString(), nullptr);
        b->saveExtra (t);
        tree.appendChild (t, nullptr);
    }
    return tree;
}

bool Session::fromTree (const juce::ValueTree& tree)
{
    if (! tree.hasType ("PEDALO") || (int) tree["version"] > 1)
        return false;

    const auto number = [&tree] (const char* id, float lo, float hi, float def)
    {
        const auto v = (float) tree.getProperty (id, def);
        return std::isfinite (v) ? juce::jlimit (lo, hi, v) : def;
    };
    engine.inputGainDb = number ("inputGain", -24, 24, 0);
    engine.outputGainDb = number ("outputGain", -60, 12, 0);
    engine.bpm = number ("bpm", 30, 300, 120);

    chain.clear();
    requests.clear();
    std::vector<int> files, plugins;

    for (const auto t : tree)
    {
        const auto typeName = t["type"].toString();
        int type = 0;
        while (type < 5 && typeName != typeIds[type])
            ++type;
        if (type == 5)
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
                b->loading = true;
                files.push_back (b->uid);
            }
        }
        for (auto& p : b->params)
            if (t.hasProperty (p->id))
                p->set ((float) t[juce::Identifier (p->id)]);
        b->bypassed = (bool) t["bypassed"];
        b->midi = MidiTrigger::fromString (t["midi"].toString());
        chain.push_back (std::move (b));
    }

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
    chain.clear();
    requests.clear();
    for (auto type : { BlockType::gate, BlockType::nam, BlockType::eq, BlockType::ir })
        chain.push_back (makeBlock (type));
    changed (true);
}

void Session::timerCallback()
{
    engine.collectGarbage();
    PluginReaper::collect();
    for (auto& b : chain)
        if (b->faulted && b->error.isEmpty())
        {
            b->error = tr (u8"잘못된 신호(NaN)가 나와 우회했습니다. 전원 버튼을 누르면 다시 불러옵니다.", u8"Bypassed after producing an invalid signal (NaN). Press the power button to load it again.");
            sendChangeMessage();
        }
}
