#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "AboutPanel.h"
#include "AudioPanel.h"
#include "BlockPicker.h"
#include "FlowView.h"
#include "InputPitch.h"
#include "MidiPanel.h"
#include "KnobPicker.h"
#include "PackagesPanel.h"
#include "Tone3000Panel.h"
#include "PracticePanel.h"
#include "SetlistPanel.h"
#include "ToolsPanel.h"
#include "session/AutoLevel.h"
#include "session/PluginScanner.h"
#include "session/Updater.h"

/** Everything that lives in the app's data folder. */
struct AppFolders
{
    juce::File root;
    juce::File session() const { return root.getChildFile ("session.pedalo"); }
    juce::File plugins() const { return root.getChildFile ("plugins.xml"); }
    juce::File midi() const { return root.getChildFile ("midi.xml"); }
    juce::File audio() const { return root.getChildFile ("audio.xml"); }
    juce::File settings() const { return root.getChildFile ("settings.xml"); }
    juce::File practice() const { return root.getChildFile ("practice.xml"); }
    juce::File setlists() const { return root.getChildFile ("setlists.xml"); }
    juce::File packages() const { return root.getChildFile ("Plugins"); }
    juce::File loadingMarker() const { return root.getChildFile ("loading.marker"); }
    juce::File presets() const { return root.getChildFile ("Presets"); }
    juce::File factoryPresets() const { return root.getChildFile ("Factory Presets"); }
};

class LevelMeter : public juce::Component
{
public:
    void update (float peak);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { clipped = false; repaint(); }

private:
    float level = -100;
    bool clipped = false;
};

/** One of the scenes: a press plays it, or stores the present sound in an empty one. A right click or a long touch has the rest. */
class SceneButton : public juce::TextButton
{
public:
    std::function<void()> onPress, onMenu;
    void mouseDown (const juce::MouseEvent& e) override { pressed = e.eventTime; TextButton::mouseDown (e); }

private:
    void clicked (const juce::ModifierKeys& mods) override
    {
        const auto held = juce::Desktop::getInstance().getMainMouseSource().isTouch() && (juce::Time::getCurrentTime() - pressed).inMilliseconds() >= 500;
        if (const auto& f = mods.isPopupMenu() || held ? onMenu : onPress; f != nullptr)
            f();
    }
    juce::Time pressed;
};

class MainComponent : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      private juce::ChangeListener,
                      private juce::Timer,
                      private BlockCard::Listener
{
public:
    MainComponent (Session&, juce::AudioDeviceManager&, juce::KnownPluginList&, PluginScanner&, MidiController&, AppFolders);
    ~MainComponent() override;

    void showAudioSettings();
    void showMidiSettings();
    void showAbout();
    void showPractice (std::optional<PracticePanel::Kind>); // backing track, jam tracks, looper or recording in place of the chain; nothing brings that back
    std::vector<BlockPicker::Group> blockGroups (Lane, std::optional<int> at = {}); // what can be added, by kind; without an index, where players usually put it
    void showRhythm(); // in a window of its own
    /** The small tuner, rhythm and song around the chain (not on phones). */
    void setToolsVisible (bool);
    bool areToolsVisible() const { return toolsWanted; }
    /** The chain as a diagram with the knobs of one block below it, instead of pictures of the gear. */
    void setFlowVisible (bool);
    bool isFlowVisible() const { return flowWanted; }
    FlowView* flowView() const { return flow.get(); }
    BlockCard::Listener& cardListener() { return *this; }
    PracticeHost& practice() { return practiceHost; }
    PracticePanel* practicePanel() const { return practiceView.get(); } // null while closed
    PracticePanel* rhythmPanel() const;
    void finishRecording (std::function<void()> then) { practiceHost.stopRecording (std::move (then)); }
    bool closeSheet(); // the one in front, or else the practice view, if any (phones)
    void retranslate();
    std::function<void()> onLanguageChanged; // after everything has been translated
    void stepPreset (int direction);
    void selectPresetNumber (int index); // 0-based
    juce::File getCurrentPreset() const { return currentPreset; }
    void setTunerVisible (bool);
    void undo(); // of what was done to the chain
    void redo();
    void pressScene (int index); // plays it, or stores the present sound if it is empty
    void storeScene (int index);
    void toggleAutoLevel(); // listens to some playing and evens out the levels; pressed again, it stops
    AutoLevel& levels() { return autoLevel; }
    void showSetlists();
    Setlists& getSetlists() { return setlists; }
    void setlistChanged();
    void playSong (int index); // of the active setlist
    void showPackages();
    void chooseKnobs (int uid) override;
    void showKnobMenu (BlockCard&, const juce::String& id, juce::Component& knob) override;
    /** Plug-ins that came with the app or are downloaded from it. */
    void setPackages (Packages* p) { packages = p; }
    std::function<void()> onSaveAll, onQuitWanted; // writes session and settings, for a backup; closes the app, for a restored one
    void backUp();
    void restoreBackup();
    void goHome(); // the chain, from its start; what plays or records goes on
    void setMuted (bool);
    void openEditor (int uid) override;
    void choosePlugin (BlockCard&) override;
    void browseTones (BlockCard&) override;
    bool canBrowseTones() const override;
    /** uid: the block that takes the file; 0 for a new one at this place. */
    void showTones (int uid, Lane, std::optional<int> at);
    void closeEditors();
    /** The size of the chain, 1 being the usual one. What is at the anchor (in this component) stays there; without one, the left edge does. */
    void setZoom (float, std::optional<juce::Point<int>> anchor = {});
    float getZoom() const { return zoom; }
    void zoomToFit(); // the whole chain in view
    static constexpr float minZoom = 0.5f, maxZoom = 2.0f;

    /** Looks for a new version now if `automatic`; a button in the bottom bar appears when there is one. */
    void setUpdater (Updater*, bool automatic);
    bool checksForUpdates() const { return automaticUpdates; }
    std::function<void()> onUpdateSettingChanged, onUpdateStarted; // the installer waits for the app to quit
    void askToUpdate();

    void notify (const juce::String& message); // shown in the status bar for a while

    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float factor) override;

private:
    struct ChainStrip : juce::Component
    {
        void paint (juce::Graphics&) override;
        juce::Rectangle<int> dropMark;

        // Where the path splits in two; nothing to draw if laneLeft is 0
        int splitX = 0, laneLeft = 0, laneRight = 0;
        // Rows are as high as what is in them; markHeight is that of the shared path
        int rowB = 0, markHeight = 0;
        std::array<int, 2> laneHeights {};
        std::array<bool, 2> laneEmpty {};
        int laneTop (Lane l) const { return l == Lane::b ? rowB : 0; }
        int laneHeight (Lane l) const { return laneHeights[l == Lane::b ? 1 : 0]; }
    };
    struct Spot { int index; Lane lane; };
    struct EditorWindow;
    struct RhythmWindow;
    struct Sheet;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void cardDragged (BlockCard&, const juce::MouseEvent&, bool finished) override;

    void rebuildCards();
    void layoutCards();
    Spot spotAt (juce::Point<int> inStrip, const BlockCard* ignore) const;
    juce::Rectangle<int> markFor (Spot, const BlockCard* ignore) const;
    void showBlocks (Lane, juce::Rectangle<int> besideOnScreen, int kind = -1, std::optional<int> at = {}); // pictures of one kind, or of all with tabs
    bool hasRoomForName() const { return getWidth() >= 900; } // of the app, in the top bar
    /** The scanned effects by maker, and how many there are. */
    std::pair<juce::PopupMenu, int> pluginMenu (const juce::PluginDescription* current, std::function<void (const juce::PluginDescription&)> chosen) const;
    void addScanItems (juce::PopupMenu&);
    void stepZoom (int direction, std::optional<juce::Point<int>> anchor = {});
    void showZoomMenu();
    void scanPlugins (bool all);
    void refreshPresets();
    void savePresetAs();
    bool selectPreset (const juce::File&);
    void refreshInputChannels();
    void updateStatus();
    juce::Component* present (juce::Component* content, const juce::String& title);
    static juce::BorderSize<int> safeInsets();
    bool isNarrow() const { return insets.subtractedFrom (getLocalBounds()).getWidth() < 700; }

    Session& session;
    juce::AudioDeviceManager& devices;
    juce::KnownPluginList& plugins;
    PluginScanner& scanner;
    MidiController& midi;
    const AppFolders folders;
    PracticeHost practiceHost; // lives on when the view and the window close

    juce::TextButton tunerButton, audioButton, midiButton, aboutButton, saveButton, muteButton, rhythmButton, backingButton, jamButton, looperButton, recordingButton, toolsButton, flowButton, homeButton; // texts: retranslate()
    juce::TextButton undoButton, redoButton; // beside the shelf
    void stepHistory (bool back);
    juce::TextButton updateButton;
    Updater* updater = nullptr;
    bool automaticUpdates = true, updateStarted = false;
    juce::String updateError; // the last one shown
    void refreshUpdate();
    juce::ComboBox presetBox, inputBox;
    std::array<SceneButton, Block::numScenes> sceneButtons;
    juce::TextButton levelButton;
    AutoLevel autoLevel { session };
    void refreshScenes();
    void showSceneMenu (int index);
    Setlists setlists;
    int pendingScene = -1; // of the song that is still loading
    void showPresetInBox();
    Packages* packages = nullptr;
    void packageInstalled (const juce::String& id, const juce::String& error);
    std::weak_ptr<Block> knobBlock; // whose knobs are being chosen
    std::unique_ptr<juce::FileChooser> chooser;
    style::Knob inputKnob, outputKnob, bpmKnob;
    InputPitch inputPitch;
    LevelMeter inputMeter, outputMeter;
    TunerPanel tuner; // covers the practice view while it is on
    std::unique_ptr<PracticePanel> practiceView;
    bool isShowing (PracticePanel::Kind k) const { return practiceView != nullptr && practiceView->isVisible() && practiceView->kind == k; }
    std::array<std::pair<juce::TextButton*, PracticePanel::Kind>, 4> practiceButtons() { return { { { &backingButton, PracticePanel::backing }, { &jamButton, PracticePanel::jam }, { &looperButton, PracticePanel::looper }, { &recordingButton, PracticePanel::recording } } }; }
    std::unique_ptr<SideTools> sideTools;
    std::unique_ptr<SongStrip> songStrip;
    bool toolsWanted = false, flowWanted = false;
    std::unique_ptr<FlowView> flow;
    void makeTools();
    void showWhatFits(); // either the chain and its tools, or what covers them
    BlockShelf shelf; // at the top of the panel with the chain
    juce::Rectangle<int> board; // that panel
    void layoutBoard (juce::Rectangle<int>);
    juce::Viewport viewport;
    juce::Component canvas; // what the viewport scrolls: as large as the strip looks at the present zoom
    ChainStrip strip;
    float zoom = 1;
    juce::TextButton zoomOut { juce::String (u8"−") }, zoomIn { "+" }, zoomButton;
    juce::TextButton previousPreset { juce::String (u8"◀") }, nextPreset { juce::String (u8"▶") };
    juce::TextButton addToA { "+" }, addToB { "+" };
    juce::OwnedArray<BlockCard> cards;
    std::map<int, std::unique_ptr<EditorWindow>> editors;
    std::vector<std::unique_ptr<EditorWindow>> closingEditors; // hidden, waiting for a safe moment to be deleted
    void closeEditor (int uid);
    juce::Array<juce::File> presetFiles; // those that come with the app, then the player's
    juce::File currentPreset;
    std::unique_ptr<juce::AlertWindow> dialog;
    juce::Component::SafePointer<AudioPanel> audioPanel;
    juce::Component::SafePointer<PackagesPanel> packagesPanel;
    std::unique_ptr<Tone3000> tone3000; // made when it is first wanted
    juce::Component::SafePointer<Tone3000Panel> tonesPanel;
    juce::Component::SafePointer<juce::Component> audioWindow, midiWindow, aboutWindow, rhythmWindow, setlistWindow, packagesWindow, knobWindow, tonesWindow; // windows, or Sheets on phones
    juce::Rectangle<int> rhythmBounds; // where its window was last
    juce::Image stage; // the backdrop
    juce::Rectangle<int> dock; // the plate behind the controls of the whole rig
    juce::BorderSize<int> insets; // what the notch and the home indicator cover
    juce::TooltipWindow tooltips { this };

    std::vector<float> tunerWindow;
    juce::String status, message;
    juce::uint32 messageUntil = 0;
    int ticks = 0;
};
