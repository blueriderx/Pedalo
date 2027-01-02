#include "Packages.h"
#include "Language.h"
#include <PedaloData.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_cryptography/juce_cryptography.h>

static constexpr juce::int64 largestArchive = 200 * 1024 * 1024, largestUnpacked = 400 * 1024 * 1024;

struct Packages::Job : juce::Thread
{
    explicit Job (std::function<void()> f) : Thread ("Packages"), work (std::move (f)) {}
    void run() override { work(); }
    std::function<void()> work;
};

Packages::Packages (juce::File a, juce::File b) : comesWithApp (std::move (a)), own (std::move (b))
{
    packages = parse (juce::String::fromUTF8 (PedaloData::packages_json, PedaloData::packages_jsonSize), pages);
    own.getChildFile ("Unfinished").deleteRecursively();
    open = [] (const juce::String& url, int& status) -> std::unique_ptr<juce::InputStream>
    {
        // As in the updater: nothing about the user or this computer goes out.
        return juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                      .withExtraHeaders ("User-Agent: Pedalo")
                                                      .withConnectionTimeoutMs (8000)
                                                      .withStatusCode (&status));
    };
}

Packages::~Packages()
{
    cancelled = true;
    if (job != nullptr)
        job->stopThread (-1);
}

bool Packages::isSupported()
{
   #if JUCE_WINDOWS && JUCE_INTEL
    return true;
   #else
    return false;
   #endif
}

juce::FileSearchPath Packages::searchPath() const
{
    juce::FileSearchPath p;
    for (auto& f : { comesWithApp, own })
        if (f.isDirectory())
            p.add (f);
    return p;
}

std::vector<Packages::Package> Packages::parse (const juce::String& json, std::vector<Link>& links)
{
    std::vector<Package> result;
    const auto all = juce::JSON::parse (json);
    if (const auto* list = all["packages"].getArray())
        for (const auto& v : *list)
        {
            Package p { v["id"].toString(), v["name"].toString(), v["version"].toString(), v["licence"].toString(), v["project"].toString(), v["source"].toString(),
                        v["url"].toString(), v["sha256"].toString().toLowerCase(), v["ko"].toString(), v["en"].toString(), (juce::int64) v["size"], (bool) v["bundled"], (bool) v["firmware"], {} };
            auto sound = p.id.isNotEmpty() && p.url.startsWith ("https://") && p.sha256.length() == 64 && p.size > 0 && p.size <= largestArchive;
            if (const auto* folders = v["folders"].getArray())
                for (const auto& f : *folders)
                {
                    p.folders.add (f.toString());
                    sound = sound && f.toString().isNotEmpty() && f.toString() == juce::File::createLegalFileName (f.toString()) && ! f.toString().startsWithChar ('.');
                }
            if (sound && ! p.folders.isEmpty())
                result.push_back (std::move (p));
        }
    if (const auto* list = all["links"].getArray())
        for (const auto& v : *list)
            if (v["url"].toString().startsWith ("https://"))
                links.push_back ({ v["name"].toString(), v["url"].toString(), v["ko"].toString(), v["en"].toString() });
    return result;
}

const Packages::Package* Packages::find (const juce::String& id) const
{
    for (auto& p : packages)
        if (p.id == id)
            return &p;
    return nullptr;
}

Packages::Place Packages::placeOf (const Package& p) const
{
    const auto isIn = [&p] (const juce::File& folder) { return std::all_of (p.folders.begin(), p.folders.end(), [&] (auto& f) { return folder.getChildFile (f + ".vst3").exists(); }); };
    return isIn (comesWithApp) ? Place::withApp : isIn (own) ? Place::downloaded : Place::none;
}

void Packages::install (const juce::String& id)
{
    const auto* p = find (id);
    if (p == nullptr || busy.isNotEmpty())
        return;
    if (job != nullptr)
        job->stopThread (-1); // already past its last step
    busy = id;
    done = 0;
    cancelled = false;
    job = std::make_unique<Job> ([this, self = juce::WeakReference<Packages> (this), package = *p]
    {
        const auto error = fetch (package);
        juce::MessageManager::callAsync ([self, error, id = package.id]
        {
            if (auto* s = self.get())
            {
                s->busy.clear();
                if (s->onInstalled != nullptr)
                    s->onInstalled (id, error);
            }
        });
    });
    job->startThread (juce::Thread::Priority::low); // live playing comes first
}

juce::String Packages::fetch (const Package& p)
{
    const auto offline = tr (u8"내려받지 못했습니다. 인터넷 연결을 확인해 주세요.", u8"Couldn't download it. Please check the internet connection.");
    const auto disk = tr (u8"파일을 쓸 수 없습니다. 디스크 공간과 권한을 확인해 주세요.", u8"Couldn't write the file. Please check the free disk space and permissions.");
    const auto work = own.getChildFile ("Unfinished");
    work.deleteRecursively();
    if (! work.createDirectory())
        return disk;
    const auto zip = work.getChildFile ("package.zip");
    const auto result = [&]() -> juce::String
    {
        int status = 0;
        const auto in = open (p.url, status);
        if (in == nullptr || status != 200)
            return status == 0 || status == 200 ? offline : offline + " (HTTP " + juce::String (status) + ")";
        {
            juce::FileOutputStream out (zip);
            if (! out.openedOk())
                return disk;
            juce::HeapBlock<char> buffer (1 << 16);
            juce::int64 got = 0;
            while (got <= p.size) // one byte too many is enough to know
            {
                if (cancelled)
                    return {};
                const auto n = in->read (buffer, 1 << 16);
                if (n <= 0)
                    break;
                if (! out.write (buffer, (size_t) n))
                    return disk;
                got += n;
                done = juce::jmin (1.0f, (float) got / (float) p.size);
            }
            out.flush();
            if (out.getStatus().failed())
                return disk;
            if (got < p.size)
                return offline;
        }
        if (zip.getSize() != p.size || juce::SHA256 (zip).toHexString() != p.sha256)
            return tr (u8"내려받은 파일이 확인된 것과 달라 지웠습니다.", u8"The download differs from the file that was checked, and was deleted.");
        return cancelled ? juce::String() : unpack (zip, p);
    }();
    work.deleteRecursively();
    return result;
}

juce::String Packages::unpack (const juce::File& file, const Package& p)
{
    const auto disk = tr (u8"압축을 풀 수 없습니다. 디스크 공간과 권한을 확인해 주세요.", u8"Couldn't unpack it. Please check the free disk space and permissions.");
    const auto work = file.getSiblingFile ("new");
    juce::ZipFile zip (file);
    juce::int64 total = 0;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto* entry = zip.getEntry (i);
        const auto path = "/" + entry->filename.replaceCharacter ('\\', '/');
        for (auto& f : p.folders)
        {
            const auto inside = path.fromFirstOccurrenceOf ("/" + f + ".vst3/", false, false);
            if (inside.isEmpty() || inside.endsWithChar ('/'))
                continue;
            total += entry->uncompressedSize;
            const auto root = work.getChildFile (f + ".vst3"), target = root.getChildFile (inside);
            if (inside.contains ("..") || inside.containsChar (':') || entry->isSymbolicLink || ! target.isAChildOf (root) || total > largestUnpacked)
                return disk;
            const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            if (in == nullptr || ! target.getParentDirectory().createDirectory())
                return disk;
            juce::FileOutputStream out (target);
            if (! out.openedOk() || out.writeFromInputStream (*in, -1) != entry->uncompressedSize)
                return disk;
            break;
        }
    }
    for (auto& f : p.folders)
        if (! work.getChildFile (f + ".vst3").isDirectory())
            return disk;
    for (auto& f : p.folders)
    {
        const auto target = own.getChildFile (f + ".vst3");
        target.deleteRecursively();
        if (! work.getChildFile (f + ".vst3").moveFileTo (target))
            return disk;
    }
    return {};
}

bool Packages::remove (const juce::String& id)
{
    const auto* p = find (id);
    if (p == nullptr || busy.isNotEmpty() || placeOf (*p) != Place::downloaded)
        return false;
    // Moved aside first: that fails as a whole while the plug-in is loaded, instead of deleting half of it
    const auto aside = own.getChildFile ("Unfinished");
    aside.createDirectory();
    juce::StringArray moved;
    for (auto& f : p->folders)
    {
        if (! own.getChildFile (f + ".vst3").moveFileTo (aside.getChildFile (f + ".vst3")))
        {
            for (auto& m : moved)
                aside.getChildFile (m + ".vst3").moveFileTo (own.getChildFile (m + ".vst3"));
            return false;
        }
        moved.add (f);
    }
    aside.deleteRecursively();
    return true;
}
