#pragma once
#include <mutex>
#include <optional>
#include "Session.h"

/** Footswitch control. Messages arrive on MIDI threads and are acted on from the message thread.

    Blocks carry their own trigger, saved with the preset; the actions here are the same for all
    presets. Broadcasts when an assignment, option or device changes. */
class MidiController : public juce::ChangeBroadcaster,
                       public juce::MidiInputCallback,
                       private juce::AsyncUpdater
{
public:
    enum Action { nextPreset, previousPreset, tuner, mute, looperPress, looperStop, backingPlay, rhythmPlay, record, scene1, scene2, scene3, scene4, numActions }; // new ones go last: saved by name, shown in this order

    explicit MidiController (Session&);
    ~MidiController() override;

    // ---- What to do; set by the UI. `state` is only given by latching switches.
    std::function<void (Action, std::optional<bool> state)> onAction;
    std::function<void (int program)> onProgram;

    // ---- Assignments
    MidiTrigger getTrigger (Action a) const { return actions[(size_t) a]; }
    void setTrigger (Action, MidiTrigger);
    void setBlockTrigger (int uid, MidiTrigger);

    struct Target { bool isBlock = false; int id = 0; juce::String knob = {}; bool operator== (const Target&) const = default; };
    /** A controller for a knob of a block: an expression pedal, say. It may turn several knobs, but not be a switch as well. */
    void setKnobTrigger (int uid, const juce::String& knob, MidiTrigger);
    /** The next switch that is pressed gets assigned to `t`; for a knob, the next controller that moves. */
    void learn (Target t);
    void cancelLearn();
    std::optional<Target> learning() const { return learnTarget; }

    bool latching = false;               // switches alternate between 127 and 0, instead of sending 127 on each press
    bool programSelectsPreset = true;
    void optionsChanged() { sendChangeMessage(); }

    // ---- Devices. We manage ports ourselves: AudioDeviceManager doesn't recover one that was unplugged.
    struct Device { juce::MidiDeviceInfo info; bool wanted = false, connected = false, present = false; };
    std::vector<Device> getDevices() const;
    void setDeviceWanted (const juce::MidiDeviceInfo&, bool);
    void reopenDevices();
    /** Which available ports to open for the wanted ones: by identifier, else by name (Windows renumbers ports). */
    static juce::Array<juce::MidiDeviceInfo> match (const juce::Array<juce::MidiDeviceInfo>& wanted, const juce::Array<juce::MidiDeviceInfo>& available);

    juce::String lastMessage() const { return last; }

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement&);

    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override; // any thread

private:
    struct Event { MidiTrigger trigger; bool pressed; juce::uint32 time; int value = 0; };
    void handleAsyncUpdate() override;
    void process (const Event&);
    void clearTrigger (const MidiTrigger&, bool knobsToo = true);
    std::map<juce::String, int> learnFrom; // where controllers stood when learning a knob began

    Session& session;
    std::array<MidiTrigger, numActions> actions;
    std::optional<Target> learnTarget;
    std::map<juce::String, juce::uint32> lastPress; // for debouncing
    juce::String last;

    std::mutex mutex;
    std::vector<Event> queue;

    juce::Array<juce::MidiDeviceInfo> wantedDevices;
    std::vector<std::unique_ptr<juce::MidiInput>> open;
    juce::MidiDeviceListConnection deviceList;
};
