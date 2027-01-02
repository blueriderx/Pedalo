#include "MidiController.h"

static const char* const actionIds[] { "next", "previous", "tuner", "mute", "looperPress", "looperStop", "backingPlay", "rhythmPlay", "record", "scene1", "scene2", "scene3", "scene4" };
static_assert (std::size (actionIds) == MidiController::numActions);

MidiController::MidiController (Session& s) : session (s)
{
    deviceList = juce::MidiDeviceListConnection::make ([this] { reopenDevices(); });
}

MidiController::~MidiController()
{
    deviceList.reset();
    open.clear(); // stops the MIDI threads
    cancelPendingUpdate();
}

//==============================================================================
void MidiController::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    using Kind = MidiTrigger::Kind;
    Event e { {}, true, juce::Time::getMillisecondCounter() };
    if (m.isController())
    {
        e.trigger = { Kind::cc, m.getChannel(), m.getControllerNumber() };
        e.pressed = m.getControllerValue() >= 64;
        e.value = m.getControllerValue();
    }
    else if (m.isNoteOnOrOff())
    {
        e.trigger = { Kind::note, m.getChannel(), m.getNoteNumber() };
        e.pressed = m.isNoteOn();
    }
    else if (m.isProgramChange())
        e.trigger = { Kind::program, m.getChannel(), m.getProgramChangeNumber() };
    else
        return; // clock, active sensing...

    {
        const std::lock_guard lock (mutex);
        if (queue.size() > 1000)
            return; // the app is stuck; don't pile up
        queue.push_back (e);
    }
    triggerAsyncUpdate();
}

void MidiController::handleAsyncUpdate()
{
    std::vector<Event> events;
    {
        const std::lock_guard lock (mutex);
        events.swap (queue);
    }
    for (auto& e : events)
        process (e);
}

void MidiController::process (const Event& e)
{
    const auto isController = e.trigger.kind == MidiTrigger::Kind::cc;
    last = e.trigger.describe() + (isController ? " = " + juce::String (e.value) : e.trigger.kind == MidiTrigger::Kind::program ? "" : e.pressed ? " (on)" : " (off)");

    if (learnTarget && learnTarget->knob.isNotEmpty())
    {
        // A pedal at rest may send its place now and then: wait until one really moves
        if (isController && std::abs (learnFrom.try_emplace (e.trigger.toString(), e.value).first->second - e.value) >= 10)
        {
            const auto target = *std::exchange (learnTarget, std::nullopt);
            setKnobTrigger (target.id, target.knob, e.trigger);
        }
        return;
    }
    if (isController && ! learnTarget)
    {
        auto turned = false;
        for (auto& b : session.blocks())
            for (auto& [id, trigger] : b->knobMidi)
                if (trigger == e.trigger)
                {
                    b->turnKnob (id, (float) e.value / 127.0f);
                    turned = true;
                }
        if (turned)
            return;
    }

    // A program change has no "off", so it can't latch, and it comes from a pedal's logic, not from a bare contact.
    const auto isProgram = e.trigger.kind == MidiTrigger::Kind::program;
    const auto latch = latching && ! isProgram;

    // Worn switches bounce (on, off, on, off within milliseconds): that is one press.
    auto bounced = false;
    if (! isProgram && (e.pressed || latch))
    {
        const auto [it, isNew] = lastPress.try_emplace (e.trigger.toString(), e.time);
        bounced = ! isNew && e.time - it->second < 40;
        if (! bounced)
            it->second = e.time;
    }

    if (learnTarget)
    {
        if (! e.pressed && ! latch)
            return; // a release, or a pedal at rest
        const auto target = *std::exchange (learnTarget, std::nullopt);
        if (target.isBlock)
            setBlockTrigger (target.id, e.trigger);
        else
            setTrigger ((Action) target.id, e.trigger);
        return;
    }

    // Latching switches state what they want, so there the last word counts, bounced or not.
    if (! latch && (! e.pressed || bounced))
        return;

    for (int a = 0; a < numActions; ++a)
        if (actions[(size_t) a] == e.trigger)
        {
            // Each press of these does something again, so a bounce must not count twice; toggles get a state to settle on.
            const auto isStep = a == nextPreset || a == previousPreset || a == looperPress || a == looperStop || (a >= scene1 && a <= scene4);
            if (onAction && ! (isStep && bounced))
                onAction ((Action) a, latch ? std::optional (e.pressed) : std::nullopt);
            return;
        }

    std::vector<int> hits; // toggling may replace blocks, so don't hold on to the list
    for (auto& b : session.blocks())
        if (b->midi == e.trigger)
            hits.push_back (b->uid);
    for (auto uid : hits)
        if (auto b = session.find (uid))
        {
            const auto off = b->bypassed || b->faulted;
            const auto shouldBeOff = latch ? ! e.pressed : ! off;
            if (off != shouldBeOff)
                session.setBypassed (uid, shouldBeOff);
        }

    if (hits.empty() && e.trigger.kind == MidiTrigger::Kind::program && programSelectsPreset && onProgram)
        onProgram (e.trigger.number);
}

//==============================================================================
void MidiController::clearTrigger (const MidiTrigger& t, bool knobsToo)
{
    if (! t)
        return;
    for (auto& a : actions)
        if (a == t)
            a = {};
    for (auto& b : session.blocks())
    {
        if (b->midi == t)
            b->midi = {};
        if (knobsToo)
            std::erase_if (b->knobMidi, [&t] (auto& k) { return k.second == t; });
    }
}

void MidiController::setKnobTrigger (int uid, const juce::String& knob, MidiTrigger t)
{
    clearTrigger (t, false);
    if (auto b = session.find (uid); b != nullptr && b->hasKnob (knob))
    {
        if (t)
            b->knobMidi[knob] = t;
        else
            b->knobMidi.erase (knob);
    }
    session.sendChangeMessage();
    sendChangeMessage();
}

void MidiController::setTrigger (Action a, MidiTrigger t)
{
    clearTrigger (t); // one switch, one job
    actions[(size_t) a] = t;
    session.sendChangeMessage();
    sendChangeMessage();
}

void MidiController::setBlockTrigger (int uid, MidiTrigger t)
{
    clearTrigger (t);
    if (auto b = session.find (uid))
        b->midi = t;
    session.sendChangeMessage();
    sendChangeMessage();
}

void MidiController::learn (Target t)
{
    learnTarget = t;
    learnFrom.clear();
    sendChangeMessage();
}

void MidiController::cancelLearn()
{
    if (learnTarget)
    {
        learnTarget.reset();
        sendChangeMessage();
    }
}

//==============================================================================
juce::Array<juce::MidiDeviceInfo> MidiController::match (const juce::Array<juce::MidiDeviceInfo>& wanted, const juce::Array<juce::MidiDeviceInfo>& available)
{
    juce::Array<juce::MidiDeviceInfo> result;
    const auto take = [&] (auto&& matches)
    {
        for (auto& a : available)
            if (! result.contains (a) && matches (a))
            {
                result.add (a);
                return true;
            }
        return false;
    };
    for (auto& w : wanted)
        if (! take ([&] (auto& a) { return a.identifier == w.identifier; }))
            take ([&] (auto& a) { return a.name == w.name; });
    return result;
}

void MidiController::reopenDevices()
{
    // Reopen everything: after a cable was pulled, an old handle may look fine and yet be dead.
    open.clear();
    for (auto& d : match (wantedDevices, juce::MidiInput::getAvailableDevices()))
        if (auto in = juce::MidiInput::openDevice (d.identifier, this))
        {
            in->start();
            open.push_back (std::move (in));
        }
    sendChangeMessage();
}

std::vector<MidiController::Device> MidiController::getDevices() const
{
    std::vector<Device> result;
    const auto available = juce::MidiInput::getAvailableDevices();
    const auto wanted = match (wantedDevices, available);
    for (auto& a : available)
        result.push_back ({ a, wanted.contains (a), std::any_of (open.begin(), open.end(), [&] (auto& o) { return o->getIdentifier() == a.identifier; }), true });
    for (auto& w : wantedDevices)
        if (std::none_of (available.begin(), available.end(), [&] (auto& a) { return a.identifier == w.identifier || a.name == w.name; }))
            result.push_back ({ w, true, false, false });
    return result;
}

void MidiController::setDeviceWanted (const juce::MidiDeviceInfo& d, bool want)
{
    wantedDevices.removeIf ([&] (auto& w) { return w.identifier == d.identifier || w.name == d.name; });
    if (want)
        wantedDevices.add (d);
    reopenDevices();
}

//==============================================================================
std::unique_ptr<juce::XmlElement> MidiController::toXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("MIDI");
    xml->setAttribute ("latching", latching);
    xml->setAttribute ("programSelectsPreset", programSelectsPreset);
    for (size_t a = 0; a < actions.size(); ++a)
        if (actions[a])
            xml->setAttribute (actionIds[a], actions[a].toString());
    for (auto& d : wantedDevices)
    {
        auto* e = xml->createNewChildElement ("DEVICE");
        e->setAttribute ("name", d.name);
        e->setAttribute ("id", d.identifier);
    }
    return xml;
}

void MidiController::fromXml (const juce::XmlElement& xml)
{
    latching = xml.getBoolAttribute ("latching", false);
    programSelectsPreset = xml.getBoolAttribute ("programSelectsPreset", true);
    for (size_t a = 0; a < actions.size(); ++a)
        actions[a] = MidiTrigger::fromString (xml.getStringAttribute (actionIds[a]));
    wantedDevices.clear();
    for (auto* e : xml.getChildWithTagNameIterator ("DEVICE"))
        wantedDevices.add ({ e->getStringAttribute ("name"), e->getStringAttribute ("id") });
    reopenDevices();
}
