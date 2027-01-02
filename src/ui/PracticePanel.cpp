#include "PracticePanel.h"
#include "BlockCard.h"
#include "PracticeParts.h"
#include <PedaloData.h>

using namespace style;
using namespace parts;

//==============================================================================
PracticeHost::PracticeHost (Session& s, const juce::File& data)
    : session (s), practice (s.engine.practice), songs (data == juce::File() ? data : data.getChildFile ("songs.xml")), dataFolder (data)
   #if PEDALO_SEPARATION
    , separator (data)
   #endif
{
   #if PEDALO_SEPARATION
    separator.onDownloaded = [this] (juce::String error)
    {
        if (error.isNotEmpty())
            say (error, true);
        else if (separator.hasModel())
            split (false);
    };
    separator.onFinished = [this] (juce::Array<juce::File> stems, juce::String error)
    {
        if (error.isNotEmpty())
            say (error, true);
        else if (! stems.isEmpty())
        {
            const auto guitar = std::find_if (Separator::stemNames.begin(), Separator::stemNames.end(), [] (auto* n) { return juce::String (n) == "Guitar"; });
            load (stems, (int) (guitar - Separator::stemNames.begin()));
            say (tr (u8"트랙을 나눴습니다. 기타는 꺼 두었습니다.", u8"Split into tracks. The guitar is muted."), false);
        }
    };
   #endif
}

PracticeHost::~PracticeHost()
{
    renderStop = true;
    if (renderer.joinable())
        renderer.join();
}

JamTracks& PracticeHost::jam()
{
    if (jamTracks == nullptr)
        jamTracks = std::make_unique<JamTracks> (dataFolder == juce::File() ? dataFolder : dataFolder.getChildFile ("jamtracks.xml"));
    return *jamTracks;
}

bool PracticeHost::startRecording()
{
    auto& e = session.engine;
    juce::String error;
    if (isRendering() || stopping)
        return false;
    if (! e.isRunning())
        error = tr (u8"오디오 장치가 꺼져 있어 녹음할 수 없습니다. ‘오디오 설정’에서 장치를 고르세요.", u8"Can't record: no audio device is running. Choose one in ‘Audio settings’.");
    else if (practice.player.isLoading())
        error = tr (u8"곡을 여는 중입니다. 잠시 뒤에 녹음하세요.", u8"The song is still opening. Record in a moment.");
    else if (punching && punchProblem().isNotEmpty())
        error = punchProblem();
    else
    {
        const auto chain = session.chainLatencySamples();
        const auto count = practice.countInBars > 0;
        const auto tempo = countTempo();
        practice.cancelCount (Practice::songLoop);
        practice.player.stopReamp(); // it is the guitar that is recorded
        takeLane = armedGuitar;
        takeSpeed = practice.player.pace();
        livePeaks.clear();
        auto& p = practice.player;
        practice.takeStart = p.position();
        auto folder = newTake();
        punch.reset();
        p.clearPunch();
        if (punching)
        {
            folder = folder.getNonexistentSibling (false);
            punch = Punch { p.loopStartSeconds(), p.loopEndSeconds(), (e.deviceLatencySamples + chain) / e.getSpec().sampleRate, *p.take (takeLane), diOf (takeLane), folder };
            // On a frame of the take, so that what stays of it also stays where it is
            const auto frame = takeSpeed / e.getSpec().sampleRate;
            punch->from = juce::jmax (0.0, punch->old.start + std::round ((punch->from - punch->old.start) / frame) * frame);
            folder = folder.getChildFile ("Punch-in"); // what is played now; beside it comes the whole take
            p.setPunch (punch->from, punch->to);
            p.pause();
            practice.takeStart = count ? punch->from : juce::jmax (0.0, punch->from - 2.0 * takeSpeed);
            p.seek (practice.takeStart);
        }
        p.beginTake (takeLane, count || punch);
        if (practice.recorder.start (folder, e.deviceLatencySamples + chain, chain, error, count || punch))
        {
            if (punch && ! count) // now that the files are open, nothing of the part is missed
            {
                p.play();
                practice.recorder.begin();
            }
            if (count)
                practice.countIn (Practice::recorderTake, tempo);
            takeBefore = lastTake;
            mixWasReady = mixReady;
            lastTake = punch ? punch->folder : practice.recorder.folder();
            mixReady = false;
            if (e.muted) // also how the app starts, so easily overlooked
                say (tr (u8"음소거가 켜져 있어 Guitar.wav에는 소리가 없습니다. 기타를 녹음하려면 음소거를 끄세요.", u8"Mute is on, so Guitar.wav will be silent. Turn it off to record the guitar."), true);
            else
                say ({}, false);
            return true;
        }
        practice.player.endTake();
        punch.reset();
    }
    say (error, true);
    return false;
}

void PracticeHost::stopRecording (std::function<void()> then)
{
    if (! practice.recorder.isRecording())
    {
        if (then)
            then();
        return;
    }
    practice.cancelCount (Practice::recorderTake);
    if (practice.recorder.isWaiting()) // still counting: there is no take, and the lane keeps the one it has
    {
        const auto deviceStopped = practice.recorder.interrupted();
        practice.player.endTake();
        practice.recorder.stop ({});
        if (punch)
        {
            if (punch->folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
                punch->folder.deleteFile();
            punch.reset();
        }
        lastTake = takeBefore;
        mixReady = mixWasReady;
        if (deviceStopped)
            say (tr (u8"오디오 장치가 바뀌어 카운트인을 멈췄습니다.", u8"The audio device changed, so the count-in stopped."), true);
        if (then)
            then();
        return;
    }
    stopping = true;
    practice.player.endTake();
    practice.recorder.stop ([this, weak = std::weak_ptr<bool> (alive), then, lane = takeLane, speed = takeSpeed] (juce::String error)
    {
        if (! weak.expired() && punch)
            return joinPunch (error, then);
        if (! weak.expired())
        {
            stopping = false;
            mixReady = lastTake.getChildFile ("Mix.wav").existsAsFile();
            say (error.isNotEmpty() ? error : tr (u8"녹음을 저장했습니다: ", u8"Recording saved: ") + lastTake.getFileName(), error.isNotEmpty());
            if (then == nullptr) // else the app is closing
            {
                const auto start = practice.takeStart.load();
                practice.player.seek (start); // the next press of Play lets it be heard
                practice.player.loadTake (lane, lastTake.getChildFile ("Guitar.wav"), start, speed, [this, weak] (juce::String problem)
                {
                    if (! weak.expired() && problem.isNotEmpty())
                        say (problem, true);
                });
            }
        }
        if (then)
            then();
    });
}

juce::String PracticeHost::punchProblem() const
{
    const auto& p = practice.player;
    const auto t = p.take (armedGuitar);
    if (! t)
        return tr (u8"펀치 인: 테이크가 있는 기타 레인을 고르세요.", u8"Punch-in: choose a guitar lane that has a take.");
    if (std::abs (t->speed - p.pace()) > 1.0e-4f)
        return tr (u8"펀치 인: 이 테이크를 녹음한 빠르기(%1%)로 맞추세요.", u8"Punch-in: set the speed this take was recorded at (%1%).").replace ("%1", juce::String (juce::roundToInt (t->speed * 100)));
    if (! p.hasLoop())
        return tr (u8"펀치 인: 타임라인을 끌어 다시 녹음할 구간을 고르세요.", u8"Punch-in: drag over the time line to mark the part to record again.");
    return {};
}

/** The recording has ended: its part goes into a copy of the old take, guitar and DI alike. */
void PracticeHost::joinPunch (juce::String error, std::function<void()> then)
{
    juce::Thread::launch ([this, weak = std::weak_ptr<bool> (alive), error, then, x = *punch, lane = takeLane, began = practice.takeStart.load()]
    {
        const auto fresh = x.folder.getChildFile ("Punch-in"), guitar = x.folder.getChildFile ("Guitar.wav"), di = x.folder.getChildFile ("DI.wav");
        const auto played = [&x] (double seconds) { return (seconds - x.old.start) / x.old.speed; }; // seconds of the take
        auto to = played (x.to);
        auto problem = Recorder::punch (x.old.file, fresh.getChildFile ("Guitar.wav"), guitar, 2, played (began), played (x.from), to);
        const auto nothing = problem.isEmpty() && ! guitar.existsAsFile();
        if (problem.isEmpty() && ! nothing && x.oldDi.existsAsFile())
            problem = Recorder::punch (x.oldDi, fresh.getChildFile ("DI.wav"), di, 1, played (began), played (x.from), to);
        if (nothing) // stopped before the part: only what led up to it was recorded
            x.folder.deleteRecursively();
        juce::MessageManager::callAsync ([=, this]
        {
            if (! weak.expired())
            {
                stopping = false;
                punch.reset();
                practice.player.seek (juce::jmax (0.0, x.from - 2.0 * x.old.speed));
                if (nothing)
                {
                    lastTake = takeBefore;
                    mixReady = mixWasReady;
                    say (error.isNotEmpty() ? error : tr (u8"구간 전에 멈춰서 테이크는 그대로입니다.", u8"Stopped before the part, so the take is as it was."), error.isNotEmpty());
                }
                else if (problem.isNotEmpty())
                    say (problem, true);
                else
                {
                    say (error.isNotEmpty() ? error : tr (u8"고른 구간만 바꿨습니다: ", u8"Only the marked part was replaced: ") + x.folder.getFileName(), error.isNotEmpty());
                    undo = Undo { lane, x.old, guitar };
                    putOnLane (lane, guitar, juce::jmin (x.old.start, x.from), x.old.speed);
                }
            }
            if (then)
                then();
        });
    });
}

void PracticeHost::putOnLane (int lane, const juce::File& file, double start, float speed)
{
    practice.player.loadTake (lane, file, start, speed, [this, weak = std::weak_ptr<bool> (alive)] (juce::String problem)
    {
        if (! weak.expired() && problem.isNotEmpty())
            say (problem, true);
    });
}

bool PracticeHost::canUndoPunch() const
{
    const auto t = practice.player.take (armedGuitar);
    return undo && undo->lane == armedGuitar && t && t->file == undo->after && ! practice.recorder.isRecording() && ! stopping && ! isRendering();
}

void PracticeHost::undoPunch()
{
    if (! canUndoPunch())
        return;
    if (practice.player.laneReamped() == undo->lane)
        practice.player.stopReamp(); // its DI is another
    putOnLane (undo->lane, undo->before.file, undo->before.start, undo->before.speed);
    say (tr (u8"펀치 인 전의 테이크로 되돌렸습니다. 새로 녹음한 파일은 남아 있습니다.", u8"Back to the take before the punch-in. The files of the new one stay."), false);
    undo.reset();
}

juce::File PracticeHost::diOf (int lane) const
{
    const auto t = practice.player.take (lane);
    if (! t)
        return {};
    if (const auto di = t->file.getSiblingFile ("DI.wav"); di.existsAsFile())
        return di;
    return t->file.getFileName().startsWith ("Guitar") ? juce::File() : t->file; // with its effects it can't go through them again
}

void PracticeHost::listenThroughChain (bool on)
{
    auto& p = practice.player;
    if (! on)
        return p.stopReamp();
    const auto di = diOf (armedGuitar);
    if (isRendering() || practice.recorder.isRecording() || ! di.existsAsFile())
        return;
    p.reamp (armedGuitar, di, [this, weak = std::weak_ptr<bool> (alive)] (juce::String error)
    {
        if (weak.expired())
            return;
        if (error.isNotEmpty())
            say (error, true);
        else if (session.engine.muted)
            say (tr (u8"음소거가 켜져 있어 들리지 않습니다. 음소거를 끄세요.", u8"Mute is on, so nothing is heard. Turn it off."), true);
        else
            say (tr (u8"재생하면 녹음한 원음이 지금 체인을 지나 들립니다. 홈에서 톤을 바꿔 보세요.", u8"Press Play: the recorded guitar goes through the chain as it is now. Change the tone on the home view."), false);
    });
}

void PracticeHost::renderTake()
{
    auto& p = practice.player;
    const auto lane = armedGuitar;
    const auto di = diOf (lane);
    if (isRendering() || practice.recorder.isRecording() || ! di.existsAsFile())
        return;
    if (! session.engine.isRunning())
        return say (tr (u8"오디오 장치가 꺼져 있습니다. ‘오디오 설정’에서 장치를 고르세요.", u8"No audio device is running. Choose one in ‘Audio settings’."), true);
    if (session.isLoading())
        return say (tr (u8"체인을 여는 중입니다. 잠시 뒤에 다시 누르세요.", u8"The chain is still loading. Try again in a moment."), true);
    practice.cancelCount (Practice::songLoop);
    p.pause();
    say ({}, false);
    renderStop = false;
    progress = 0;
    const auto ours = di.getFileName() == "DI.wav";
    renderer = std::thread ([this, weak = std::weak_ptr<bool> (alive), lane, di, folder = ours ? di.getParentDirectory() : newTake(), ours,
                             sr = session.engine.getSpec().sampleRate, latency = session.chainLatencySamples()]
    {
        std::vector<float> input;
        auto error = Player::readMono (di, sr, input);
        const auto file = folder.getNonexistentChildFile ("Guitar re-amp", ".wav");
        const auto cantWrite = tr (u8"파일을 쓸 수 없습니다: ", u8"Can't write the file: ") + file.getFullPathName();
        if (error.isEmpty() && ! ours && (folder.createDirectory().failed() || ! di.copyFileTo (folder.getChildFile ("DI.wav")))) // kept beside it, as with our own takes
            error = cantWrite;
        if (error.isEmpty())
        {
            std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
            auto writer = stream == nullptr ? nullptr
                        : juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
            auto wrote = writer != nullptr;
            if (! wrote)
                error = cantWrite;
            else if (! session.engine.render (input, latency, [&] (const float* l, const float* r, int n)
                     {
                         const float* both[] { l, r };
                         return (wrote = writer->writeFromFloatArrays (both, 2, n)) && ! renderStop;
                     }, progress))
                error = ! wrote ? tr (u8"파일을 쓰다 실패했습니다. 디스크 공간을 확인하세요.", u8"Writing the file failed. Check the free disk space.")
                      : renderStop ? juce::String ("cancelled")
                      : tr (u8"오디오 장치가 멈추거나 바뀌어 소리를 만들지 못했습니다.", u8"The audio device stopped or changed, so the take wasn't made.");
            writer.reset();
            if (error.isNotEmpty())
                file.deleteFile();
        }
        juce::MessageManager::callAsync ([this, weak, lane, file, error] { if (! weak.expired()) rendered (lane, file, error); });
    });
}

void PracticeHost::rendered (int lane, juce::File file, juce::String error)
{
    renderer.join();
    const auto t = practice.player.take (lane);
    if (error.isNotEmpty() || ! t)
        return say (error == "cancelled" ? tr (u8"취소했습니다. 테이크는 그대로입니다.", u8"Cancelled. The take is as it was.") : error, error != "cancelled");
    practice.player.stopReamp();
    practice.player.loadTake (lane, file, t->start, t->speed, [this, weak = std::weak_ptr<bool> (alive), lane, file] (juce::String problem)
    {
        if (! weak.expired())
            say (problem.isNotEmpty() ? problem : tr (u8"기타 %1을 지금 소리로 바꿨습니다: ", u8"Guitar %1 now has this tone: ").replace ("%1", juce::String (lane + 1)) + file.getFileName(), problem.isNotEmpty());
    });
}

void PracticeHost::openTake()
{
    chooser = std::make_unique<juce::FileChooser> (tr (u8"녹음 불러오기 (Guitar.wav나 기타 원음)", u8"Open a recording (Guitar.wav, or any dry guitar)"), newTake().getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
       #if JUCE_ANDROID
        const auto file = fc.getURLResult().isEmpty() ? juce::File() : importCopy (fc.getURLResult());
       #else
        const auto file = fc.getResult();
       #endif
        if (file != juce::File())
            openTake (file);
    });
}

void PracticeHost::openTake (const juce::File& file)
{
    auto& p = practice.player;
    if (isRendering() || practice.recorder.isRecording())
        return;
    if (p.laneReamped() == armedGuitar)
        p.stopReamp();
    p.loadTake (armedGuitar, file, p.position(), p.pace(), [this, weak = std::weak_ptr<bool> (alive)] (juce::String error)
    {
        if (! weak.expired() && error.isNotEmpty())
            say (error, true);
    });
}

double PracticeHost::countTempo() const
{
    const auto& p = practice.player;
    const auto song = p.isLoaded() && ! p.isAnalysing() ? p.analysis().bpm * p.pace() : 0.0;
    return song > 0 ? song : (double) session.engine.bpm.load();
}

juce::String PracticeHost::countedBeat (int what) const
{
    if (! practice.isCounting (what))
        return {};
    const auto beat = practice.countedBeat();
    return beat > 0 ? juce::String (beat) : juce::String (u8"…");
}

void PracticeHost::togglePlay()
{
    auto& p = practice.player;
    if (isRendering())
        return;
    if (practice.recorder.isRecording())
        stopRecording();
    else if (practice.cancelCount (Practice::songLoop))
        return;
    else if (p.isPlaying())
        p.pause();
    else if (p.totalLength() > 0 && p.hasLoop() && practice.countInBars > 0)
    {
        p.seek (p.loopStartSeconds()); // one counts to where the part begins
        practice.countIn (Practice::songLoop, countTempo());
    }
    else if (p.totalLength() > 0)
        p.play();
    else
        say (tr (u8"불러온 백킹트랙이 없습니다.", u8"No backing track is loaded."), false);
}

void PracticeHost::stopPlaying()
{
    if (practice.recorder.isRecording())
        return stopRecording();
    practice.cancelCount (Practice::songLoop);
    practice.player.pause();
    practice.player.seek (0);
}

void PracticeHost::unload()
{
    if (practice.recorder.isRecording())
        return;
    practice.cancelCount (Practice::songLoop);
    practice.player.unload();
}

void PracticeHost::openSongs()
{
    if (practice.recorder.isRecording())
        return;
    chooser = std::make_unique<juce::FileChooser> (tr (u8"백킹트랙 열기 (트랙 1~6개)", u8"Open a backing track (one to six tracks)"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              juce::Array<juce::File> files;
                             #if JUCE_ANDROID
                              for (auto& url : fc.getURLResults())
                                  if (const auto f = importCopy (url); f != juce::File())
                                      files.add (f);
                             #else
                              files = fc.getResults();
                             #endif
                              if (! files.isEmpty())
                                  load (files);
                          });
}

void PracticeHost::exportTo (const juce::String& name, std::function<void (const juce::File&, std::function<void (juce::String)>)> how)
{
    const auto write = [this, how] (const juce::File& f)
    {
        how (f, [this, weak = std::weak_ptr<bool> (alive), f] (juce::String error)
        {
            if (! weak.expired())
                say (error.isNotEmpty() ? error : tr (u8"내보냈습니다: ", u8"Exported: ") + f.getFullPathName(), error.isNotEmpty());
        });
    };
   #if JUCE_IOS || JUCE_ANDROID
    // Next to the recordings, where the Files app finds it
    const auto f = Recorder::newTakeFolder().getParentDirectory().getChildFile (name);
    f.getParentDirectory().createDirectory();
    write (f);
   #else
    chooser = std::make_unique<juce::FileChooser> (tr (u8"믹스 내보내기", u8"Export mix"), juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (name), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [write] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) write (fc.getResult().withFileExtension ("wav")); });
   #endif
}

void PracticeHost::load (const juce::Array<juce::File>& files, int muted)
{
    if (practice.recorder.isRecording()) // it would pull the song from under the take
    {
        waiting = files;
        waitingMuted = muted;
        return;
    }
    practice.cancelCount (Practice::songLoop);
    // The player calls again after each reload (a new sample rate); the mute is only for the first time.
    practice.player.load (files, [this, weak = std::weak_ptr<bool> (alive), muted, first = std::make_shared<bool> (true)] (juce::String error)
    {
        if (weak.expired())
            return;
        if (error.isNotEmpty())
            say (error, true);
        else if (std::exchange (*first, false))
        {
            if (juce::isPositiveAndBelow (muted, Player::maxTracks))
                practice.player.tracks[(size_t) muted].muted = true;
            songs.opened (practice.player.files());
            speedUp.on = false; // it was for the song before
        }
    });
}

void PracticeHost::poll()
{
    auto& p = practice.player;
    p.diAhead = session.chainLatencySamples(); // what the chain holds back
    if (const auto passes = p.loopPasses(); speedUp.on && p.hasLoop() && passes != speedUp.seen)
    {
        if (passes > speedUp.seen && passes % juce::jmax (1, speedUp.every) == 0 && p.speed * 100 < speedUp.target)
            p.speed = juce::jmin (speedUp.target, std::round (p.speed * 100) + speedUp.add) / 100;
        speedUp.seen = passes;
    }
    if (practice.recorder.isRecording())
    {
        if (const auto peak = practice.recorder.takePeak(); ! practice.recorder.isWaiting() && (! punch || (p.position() >= punch->from && p.position() < punch->to)))
            livePeaks.push_back (peak);
        // A little past the part, to hear how it goes on
        if (punch && ! stopping && ! practice.recorder.isWaiting() && practice.recorder.seconds() >= (punch->to - practice.takeStart) / takeSpeed + punch->latency + 0.3)
            stopRecording();
        if (! stopping && (practice.recorder.failed() || practice.recorder.interrupted()))
            stopRecording();
    }
    else if (! stopping && ! waiting.isEmpty())
        load (std::exchange (waiting, {}), waitingMuted);
}

void PracticeHost::say (const juce::String& text, bool isError)
{
    message = text;
    messageIsError = isError;
    if (notify != nullptr && text.isNotEmpty())
        notify (text);
}

#if PEDALO_SEPARATION
void PracticeHost::split (bool download)
{
    if (practice.player.numTracks() == 1)
        songToSplit = practice.player.files()[0];
    if (songToSplit == juce::File())
        return;
    if (separator.hasModel())
        separator.separate (songToSplit);
    else if (download)
        separator.downloadModel();
}
#endif

//==============================================================================
namespace
{
const Pattern* original (const Pattern& p)
{
    for (auto& b : Rhythm::builtIn())
        if (b.id == p.id)
            return &b;
    return nullptr;
}

bool edited (const Pattern& p)
{
    const auto* o = original (p);
    return o != nullptr && (o->hits != p.hits || o->steps != p.steps);
}

juce::String drumName (Drum d)
{
    switch (d)
    {
        case Drum::kick:      return tr (u8"킥", u8"Kick");
        case Drum::snare:     return tr (u8"스네어", u8"Snare");
        case Drum::closedHat: return tr (u8"하이햇", u8"Hi-hat");
        case Drum::openHat:   return tr (u8"오픈 햇", u8"Open hat");
        case Drum::ride:      return tr (u8"라이드", u8"Ride");
        case Drum::tom:       return tr (u8"탐", u8"Tom");
        case Drum::crash:     return tr (u8"크래시", u8"Crash");
        case Drum::click:
        case Drum::numDrums:  break;
    }
    return tr (u8"클릭", u8"Click");
}

/** The hits of the pattern: a press steps a cell through none, soft, normal and accent. */
struct Grid : juce::Component
{
    static constexpr int cell = 36;
    explicit Grid (Rhythm& r) : rhythm (r) { update(); }

    void update()
    {
        const auto p = rhythm.pattern();
        rows.clear();
        if (p.id.startsWith ("click")) // a metronome
            rows.push_back (Drum::click);
        else
            for (int d = 0; d < (int) Drum::click; ++d)
                rows.push_back ((Drum) d);
        steps = p.steps;
        perBeat = p.stepsPerBeat;
        setSize (steps * cell, (int) rows.size() * cell);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        const auto p = rhythm.pattern();
        for (int s = 0; s < steps; ++s)
        {
            const auto column = juce::Rectangle<int> (s * cell, 0, cell, getHeight());
            g.setColour (s == playing ? accent.withAlpha (0.3f) : (s / juce::jmax (1, perBeat)) % 2 == 0 ? raised : raised.darker (0.35f));
            g.fillRect (column);
            for (size_t row = 0; row < rows.size(); ++row)
            {
                const auto v = p.hits[(size_t) rows[row]][(size_t) s];
                const auto r = column.withHeight (cell).withY ((int) row * cell).toFloat().reduced (4);
                g.setColour (v == 0 ? background : accent.withAlpha (v == 1 ? 0.35f : v == 2 ? 0.65f : 1.0f));
                g.fillRoundedRectangle (r, 4);
            }
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown()) // scrolled, on a phone
            return;
        const auto s = e.x / cell;
        const auto row = (size_t) (e.y / cell);
        if (! juce::isPositiveAndBelow (s, steps) || row >= rows.size())
            return;
        const auto p = rhythm.pattern();
        rhythm.setHit (rows[row], s, (p.hits[(size_t) rows[row]][(size_t) s] + 1) % 4);
        repaint();
    }

    Rhythm& rhythm;
    std::vector<Drum> rows;
    int steps = 4, perBeat = 1, playing = -1;
};

struct GridNames : juce::Component
{
    explicit GridNames (Grid& g) : grid (g) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (dim);
        g.setFont (font (13));
        for (size_t row = 0; row < grid.rows.size(); ++row)
            g.drawText (drumName (grid.rows[row]), 0, (int) row * Grid::cell, getWidth() - 6, Grid::cell, juce::Justification::centredLeft);
    }
    Grid& grid;
};

}

namespace
{
using Page = PracticePanel::Page;

struct RhythmPage : Page
{
    explicit RhythmPage (PracticeHost& h) : Page (h), rhythm (h.practice.rhythm), bpm (h.session.engine.bpm), grid (rhythm)
    {
        start.onClick = [this] { rhythm.isRunning() ? rhythm.stop() : host.startRhythm(); };
        for (int bars = 0; bars <= 2; ++bars)
            countIn.addItem (bars == 0 ? tr (u8"카운트인 없음", u8"No count-in") : bars == 1 ? tr (u8"카운트인 1마디", u8"Count-in: 1 bar") : tr (u8"카운트인 2마디", u8"Count-in: 2 bars"), bars + 1);
        countIn.setSelectedId (host.countInBars + 1, juce::dontSendNotification);
        countIn.setTitle (tr (u8"카운트인", u8"Count-in"));
        countIn.onChange = [this] { host.countInBars = countIn.getSelectedId() - 1; };

        patterns.onPattern = [this]
        {
            grid.update();
            if (relayout)
                relayout();
        };
        reset.setButtonText (tr (u8"되돌리기", u8"Reset"));
        reset.setTooltip (tr (u8"고친 칸을 처음 패턴대로", u8"Undo the edits to this pattern"));
        reset.onClick = [this]
        {
            if (const auto* o = original (rhythm.pattern()))
                rhythm.setPattern (*o);
            grid.update();
        };

        tempo.setCaption (tr (u8"빠르기", u8"Tempo"));
        tempo.slider.setValue (bpm.load(), juce::dontSendNotification);
        tempo.slider.onValueChange = [this] { bpm = (float) tempo.slider.getValue(); };

        level.setCaption (tr (u8"볼륨", u8"Level"));
        setLevel (level, rhythm.gainDb);

        heading.setText (tr (u8"빠르기 연습", u8"Speed trainer"));
        const auto t = rhythm.trainer();
        trainerOn.setButtonText (tr (u8"마디마다 빠르기 올리기", u8"Speed up every few bars"));
        trainerOn.setToggleState (t.on, juce::dontSendNotification);
        trainerOn.setColour (juce::ToggleButton::tickColourId, accent);
        add.setCaption (tr (u8"올릴 만큼", u8"Add"));
        every.setCaption (tr (u8"마디마다", u8"Every"));
        target.setCaption (tr (u8"목표", u8"Target"));
        add.slider.setValue (t.addBpm, juce::dontSendNotification);
        every.slider.setValue (t.everyBars, juce::dontSendNotification);
        target.slider.setValue (t.targetBpm, juce::dontSendNotification);
        for (auto* c : { &add.slider, &every.slider, &target.slider })
            c->onValueChange = [this] { applyTrainer(); };
        trainerOn.onClick = [this] { applyTrainer(); };

        gridView.setViewedComponent (&grid, false);
        gridView.setScrollBarsShown (false, true);
        gridView.setScrollBarThickness (8);
        show (start, countIn, patterns, reset, tempo, tap, names, gridView, level, heading, trainerOn, add, every, target);
    }

    void applyTrainer() { rhythm.setTrainer (trainerOn.getToggleState(), (float) add.slider.getValue(), (int) every.slider.getValue(), (float) target.slider.getValue()); }

    int layout (int width) override
    {
        Cursor c (width, 760);
        auto row = c.take (40);
        start.setBounds (row.removeFromLeft (120));
        row.removeFromLeft (8);
        countIn.setBounds (row);
        row = c.take (40);
        reset.setBounds (row.removeFromRight (104));
        row.removeFromRight (8);
        patterns.setBounds (row);
        row = c.take (40);
        tap.setBounds (row.removeFromRight (80));
        row.removeFromRight (8);
        tempo.setBounds (row);
        const auto labels = 76;
        row = c.take (grid.getHeight() + (grid.getWidth() > c.w - labels ? 10 : 0), 12);
        names.setBounds (row.removeFromLeft (labels));
        gridView.setBounds (row);
        level.setBounds (c.take (40, 18));
        heading.setBounds (c.take (22, 4));
        trainerOn.setBounds (c.take (34, 4));
        for (auto* r : { &add, &every, &target })
            r->setBounds (c.take (40));
        return c.y + 6;
    }

    void refresh() override
    {
        start.setButtonText (rhythm.isRunning() ? tr (u8"정지", u8"Stop") : tr (u8"시작", u8"Start"));
        start.setToggleState (rhythm.isRunning(), juce::dontSendNotification);
        follow (tempo.slider, bpm.load()); // the trainer, or the other tempo knobs
        follow (level.slider, rhythm.gainDb.load());
        if (patterns.refresh())
            patterns.onPattern();
        reset.setEnabled (edited (rhythm.pattern()));
        if (rhythm.currentStep() != grid.playing)
        {
            grid.playing = rhythm.currentStep();
            grid.repaint();
        }
    }

    Rhythm& rhythm;
    std::atomic<float>& bpm;
    juce::TextButton start, reset;
    TapButton tap { bpm };
    juce::ComboBox countIn;
    PatternBox patterns { rhythm };
    SliderRow tempo { 30, 300, 1, " BPM" }, level { -60, 12, 0.1, " dB", -12 };
    SliderRow add { 1, 20, 1, " BPM" }, every { 1, 16, 1, tr (u8"마디", u8" bars") }, target { 30, 300, 1, " BPM" };
    Note heading { 15.0f, text, true };
    juce::ToggleButton trainerOn;
    Grid grid;
    GridNames names { grid };
    juce::Viewport gridView;
};

}

//==============================================================================
PracticePanel::PracticePanel (PracticeHost& h, Kind k) : kind (k), host (h)
{
    page = kind == rhythm ? std::unique_ptr<Page> (std::make_unique<RhythmPage> (h))
         : kind == backing ? makeBackingPage (h)
         : kind == looper ? makeLooperPage (h)
         : kind == jam ? makeJamPage (h)
         : makeRecordingPage (h);
    page->relayout = [this] { resized(); };
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    footer = std::make_unique<Note> (13.5f, dim);
    addAndMakeVisible (*footer);
    page->refresh();
    viewport.setViewedComponent (page.get(), false);
    setSize (620, 700);
    startTimerHz (30);
}

juce::PopupMenu PracticePanel::menu() const { return page->menu(); }

PracticePanel::~PracticePanel() { viewport.setViewedComponent (nullptr, false); }

void PracticePanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    if (footer->isVisible())
    {
        g.setColour (background);
        g.fillRect (getLocalBounds().withTop (footer->getY() - 8));
    }
}

void PracticePanel::resized()
{
    auto r = getLocalBounds();
    auto* note = static_cast<Note*> (footer.get());
    const auto footerHeight = kind != rhythm ? note->heightFor (r.getWidth() - 36) : 0; // it is never about the rhythm
    note->setVisible (footerHeight > 0);
    if (footerHeight > 0)
        note->setBounds (r.removeFromBottom (footerHeight + 16).reduced (18, 8));
    viewport.setBounds (r);
    page->viewHeight = viewport.getHeight();
    auto width = viewport.getWidth();
    if (page->layout (width) > viewport.getHeight())
        width -= viewport.getScrollBarThickness();
    page->setSize (width, page->layout (width));
    repaint();
}

bool PracticePanel::isSong (const juce::File& f) { return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a;caf"); }

bool PracticePanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (kind == jam)
        return std::any_of (files.begin(), files.end(), [] (auto& f) { return JamTracks::isMedia (juce::File (f)); });
    return (kind == backing || kind == recording) && std::any_of (files.begin(), files.end(), [] (auto& f) { return isSong (juce::File (f)); });
}

void PracticePanel::filesDropped (const juce::StringArray& paths, int, int)
{
    juce::Array<juce::File> songs, all;
    for (auto& p : paths)
        all.add (juce::File (p));
    if (page->drop (all) || kind == jam)
        return;
    for (auto& p : paths)
        if (isSong (juce::File (p)))
            songs.add (juce::File (p));
    host.load (songs);
}

void PracticePanel::timerCallback()
{
    page->refresh();
    auto* note = static_cast<Note*> (footer.get());
    note->setInk (host.messageIsError ? danger : dim);
    if (host.message != note->text)
    {
        note->setText (host.message);
        resized();
    }
}

juce::StringArray PracticePanel::cutOff (juce::Component& c)
{
    juce::StringArray found;
    if (! c.isVisible())
        return found;
    const auto wide = [] (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidthInt (f, t); };
    if (auto* n = dynamic_cast<Note*> (&c); n != nullptr && n->heightFor (n->getWidth()) > n->getHeight() + 1)
        found.add (n->text);
    if (auto* b = dynamic_cast<juce::TextButton*> (&c); b != nullptr && ! b->getProperties().contains ("icon")
        && wide (b->getLookAndFeel().getTextButtonFont (*b, b->getHeight()), b->getButtonText()) > b->getWidth() - 8)
        found.add (b->getButtonText());
    if (auto* b = dynamic_cast<BigButton*> (&c); b != nullptr && wide (font (22, true), b->getButtonText()) > b->getWidth() - 24)
        found.add (b->getButtonText());
    if (auto* t = dynamic_cast<juce::ToggleButton*> (&c))
    {
        const auto size = juce::jmin (15.0f, (float) t->getHeight() * 0.75f); // as LookAndFeel_V4 draws it
        if (wide (juce::Font (juce::FontOptions (size)), t->getButtonText()) > t->getWidth() - (int) (size * 1.1f) - 14)
            found.add (t->getButtonText());
    }
    if (auto* x = dynamic_cast<juce::ComboBox*> (&c); x != nullptr && wide (font (15), x->getText()) > x->getWidth() - 34)
        found.add (x->getText());
    for (auto* child : c.getChildren())
        found.addArray (cutOff (*child));
    return found;
}
