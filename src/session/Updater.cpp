#include "Updater.h"
#include "Language.h"
#include <juce_cryptography/juce_cryptography.h>
#include <array>

static constexpr juce::int64 largestInstaller = 300 * 1024 * 1024;
static constexpr int largestAnswer = 1024 * 1024;

struct Updater::Job : juce::Thread
{
    explicit Job (std::function<void()> f) : Thread ("Updater"), work (std::move (f)) {}
    void run() override { work(); }
    std::function<void()> work;
};

Updater::Updater (juce::File f, juce::String v) : folder (std::move (f)), currentVersion (std::move (v))
{
    folder.deleteRecursively(); // the installer that brought this version, or half a download
    open = [] (const juce::String& url, int& status) -> std::unique_ptr<juce::InputStream>
    {
        // Nothing about the user or this computer goes out: a generic agent and no parameters.
        return juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                      .withExtraHeaders ("User-Agent: Pedalo")
                                                      .withConnectionTimeoutMs (8000)
                                                      .withStatusCode (&status));
    };
    launch = [] (const juce::File& installer, const juce::String& arguments) { return installer.startAsProcess (arguments); };
}

Updater::~Updater()
{
    cancelled = true;
    if (job != nullptr)
        job->stopThread (-1); // at most until the connection times out; a quitting app has exitWithin()
}

bool Updater::isInstalledCopy()
{
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("unins000.exe").existsAsFile();
   #else
    return false;
   #endif
}

/** "1.2.3" and nothing else: the version becomes part of a file name. */
static std::optional<std::array<int, 3>> numbers (const juce::String& version)
{
    const auto parts = juce::StringArray::fromTokens (version, ".", {});
    if (parts.size() != 3)
        return {};
    std::array<int, 3> n {};
    for (int i = 0; i < 3; ++i)
    {
        if (parts[i].isEmpty() || parts[i].length() > 5 || ! parts[i].containsOnly ("0123456789"))
            return {};
        n[(size_t) i] = parts[i].getIntValue();
    }
    return n;
}

bool Updater::isNewer (const juce::String& version, const juce::String& than)
{
    const auto a = numbers (version), b = numbers (than);
    return a && b && *a > *b;
}

std::optional<Updater::Release> Updater::parse (const juce::String& json, const juce::String& than, bool& valid)
{
    const auto answer = juce::JSON::parse (json);
    const auto tag = answer["tag_name"].toString();
    Release r;
    r.version = tag.substring (1);
    valid = tag.startsWithChar ('v') && numbers (r.version).has_value();
    if (! valid || (bool) answer["draft"] || (bool) answer["prerelease"] || ! isNewer (r.version, than))
        return {};
    if (const auto* assets = answer["assets"].getArray())
        for (const auto& a : *assets)
        {
            if (a["name"].toString() != r.fileName())
                continue;
            r.url = a["browser_download_url"].toString();
            r.size = (juce::int64) a["size"];
            const auto digest = a["digest"].toString();
            r.sha256 = digest.fromFirstOccurrenceOf ("sha256:", false, false).toLowerCase();
            if (r.url == juce::String (repository) + "/releases/download/" + tag + "/" + r.fileName() && r.size > 0 && r.size <= largestInstaller
                && digest.startsWith ("sha256:") && r.sha256.length() == 64 && r.sha256.containsOnly ("0123456789abcdef"))
                return r;
        }
    return {}; // a release for other systems only, or one this app can't check
}

void Updater::start (State s, std::function<void()> work)
{
    if (job != nullptr)
        job->stopThread (-1); // already past its last step
    cancelled = false;
    done = 0;
    lastError.clear();
    current = s;
    job = std::make_unique<Job> (std::move (work));
    job->startThread (juce::Thread::Priority::low); // live playing comes first
}

static juce::String withStatus (const juce::String& message, int status) { return status == 0 || status == 200 ? message : message + " (HTTP " + juce::String (status) + ")"; }

void Updater::check()
{
    if (current != State::idle)
        return;
    start (State::checking, [this, self = juce::WeakReference<Updater> (this)]
    {
        int status = 0;
        juce::String json;
        if (const auto in = open (latestUrl, status); in != nullptr && status == 200)
        {
            juce::MemoryOutputStream all;
            all.writeFromInputStream (*in, largestAnswer);
            json = all.toUTF8();
        }
        bool valid = false;
        const auto found = parse (json, currentVersion, valid);
        juce::MessageManager::callAsync ([self, found, valid, status]
        {
            if (auto* u = self.get())
            {
                u->current = State::idle;
                if (valid)
                {
                    u->release = found;
                    u->checked = true;
                }
                else
                    u->lastError = withStatus (tr (u8"새 버전을 확인하지 못했습니다. 인터넷 연결을 확인해 주세요.", u8"Couldn't check for a new version. Please check the internet connection."), status);
            }
        });
    });
}

void Updater::download()
{
    if (current != State::idle || ! release)
        return;
    start (State::downloading, [this, self = juce::WeakReference<Updater> (this), r = *release]
    {
        const auto error = fetch (r);
        const auto good = error.isEmpty() && ! cancelled;
        juce::MessageManager::callAsync ([self, error, good]
        {
            if (auto* u = self.get())
            {
                u->current = good ? State::ready : State::idle;
                u->lastError = error;
            }
        });
    });
}

bool Updater::isIntact (const juce::File& f, const Release& r)
{
    return f.getSize() == r.size && juce::SHA256 (f).toHexString() == r.sha256;
}

juce::String Updater::fetch (const Release& r)
{
    const auto offline = tr (u8"업데이트를 내려받지 못했습니다. 인터넷 연결을 확인해 주세요.", u8"Couldn't download the update. Please check the internet connection.");
    const auto disk = tr (u8"파일을 쓸 수 없습니다. 디스크 공간과 권한을 확인해 주세요.", u8"Couldn't write the file. Please check the free disk space and permissions.");
    if (! folder.createDirectory())
        return disk;
    int status = 0;
    const auto in = open (r.url, status);
    if (in == nullptr || status != 200)
        return withStatus (offline, status);

    const auto target = fileFor (r);
    const juce::TemporaryFile temp (target);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk())
            return disk;
        juce::HeapBlock<char> buffer (1 << 16);
        juce::int64 got = 0;
        while (got <= r.size) // one byte too many is enough to know
        {
            if (cancelled)
                return {};
            const auto n = in->read (buffer, 1 << 16);
            if (n <= 0)
                break;
            if (! out.write (buffer, (size_t) n))
                return disk;
            got += n;
            done = juce::jmin (1.0f, (float) got / (float) r.size);
        }
        out.flush();
        if (out.getStatus().failed())
            return disk;
        if (got < r.size)
            return offline;
    }
    if (! isIntact (temp.getFile(), r))
        return tr (u8"내려받은 설치 파일이 올바르지 않아 지웠습니다. 다시 시도해 주세요.", u8"The downloaded installer isn't right and was deleted. Please try again.");
    return temp.overwriteTargetFileWithTemporary() ? juce::String() : disk;
}

bool Updater::install()
{
    if (current != State::ready || ! release)
        return false;
    const auto file = fileFor (*release);
    // /relaunch is ours: see installer/Pedalo.iss
    if (isIntact (file, *release) && launch (file, "/SILENT /SUPPRESSMSGBOXES /NORESTART /relaunch=1"))
        return true;
    file.deleteFile();
    current = State::idle;
    lastError = tr (u8"설치 프로그램을 시작하지 못했습니다. 다시 시도해 주세요.", u8"Couldn't start the installer. Please try again.");
    return false;
}
