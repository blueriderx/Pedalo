#pragma once
#include "Session.h"

/** Listens while the player plays, then evens out the levels. First each block from the amp on that runs far over full scale
    is turned down at its output, then the whole chain is brought to one loudness, so that presets match. What comes before
    the amp is left alone: how hard it is driven is part of the tone. Message thread; call update() a few times a second. */
class AutoLevel
{
public:
    explicit AutoLevel (Session& s) : session (s) {}
    ~AutoLevel() { cancel(); }

    static constexpr double secondsPerStep = 4;
    static constexpr float targetLoudness = -20, highestPeak = -3; // dBFS

    enum class State { idle, blocks, chain };
    State state() const { return current; }
    float progress() const; // 0..1 of the playing needed
    void start();
    void cancel(); // and puts the levels back
    /** Returns true at the moment it finishes. */
    bool update();

    bool canUndo() const { return ! before.empty() && current == State::idle; }
    void undo();
    void forget() { before.clear(); } // another preset came

private:
    void measure (State);
    void trimBlocks();
    void setChainLevel();

    Session& session;
    State current = State::idle;
    std::map<int, float> before; // uid -> trim; the chain's under 0
};
